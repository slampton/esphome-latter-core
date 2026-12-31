#include "latter_runtime.h"

#ifdef USE_ESP32

#include "esphome/core/application.h"
#include "esphome/core/log.h"
#include "esphome/core/preferences.h"

#if __has_include("esphome/components/logger/logger.h")
#include "esphome/components/logger/logger.h"
#endif
#ifdef USE_API
#include "esphome/components/api/api_server.h"
#endif
#ifdef USE_WIFI
#include "esphome/components/wifi/wifi_component.h"
#endif

#include "latter_actions.h"
#include "state/state_nvs_snapshot.h"

#include <esp_heap_caps.h>
#include <esp_random.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace latter_core {

static_assert(
    requires(BleBeaconAdapter *b) {
      b->pause();
      b->is_paused();
      b->is_transport_up();
    },
    "BleBeaconAdapter must expose pause(), is_paused(), and is_transport_up() so "
    "evaluate_radio_policy() preserves warm BLE pause and battery burst duty-cycling");

namespace {
constexpr int kMpIdle = 1;
constexpr int kMpPlaying = 2;
constexpr int kMpPaused = 3;
constexpr int kMpAnnouncing = 4;

constexpr uint8_t kMpCmdPlay = 0U;
constexpr uint8_t kMpCmdPause = 1U;
constexpr uint8_t kMpCmdStop = 2U;

struct AlarmTimeAdapter {
  bool valid{false};
  int hour{0};
  int minute{0};
  int second{0};
  int day_of_week{1};
  uint32_t timestamp{0U};

  bool is_valid() const noexcept { return valid; }
};

void log_chime_prof_(const char *event, int id, int hw_st, int snd_st, uint32_t dt_ms, int sp_st,
                     const SpeakerAdapter &snd_mix, const SpeakerAdapter &phys_spk,
                     int extra = 0) noexcept {
  if (!profiler_enabled()) return;
  const int m_run = (snd_mix.ctx != nullptr && snd_mix.is_running_fn != nullptr &&
                     snd_mix.is_running_fn(snd_mix.ctx))
                        ? 1
                        : 0;
  const int m_stop = (snd_mix.ctx != nullptr && snd_mix.is_stopped_fn != nullptr &&
                      snd_mix.is_stopped_fn(snd_mix.ctx))
                         ? 1
                         : 0;
  const int m_pl = (snd_mix.ctx != nullptr && snd_mix.is_played_out_fn != nullptr &&
                    snd_mix.is_played_out_fn(snd_mix.ctx))
                       ? 1
                       : 0;
  const int m_buf = (snd_mix.ctx != nullptr && snd_mix.has_buffered_fn != nullptr &&
                     snd_mix.has_buffered_fn(snd_mix.ctx))
                        ? 1
                        : 0;
  const int p_run = (phys_spk.ctx != nullptr && phys_spk.is_running_fn != nullptr &&
                     phys_spk.is_running_fn(phys_spk.ctx))
                        ? 1
                        : 0;
  const int p_pl = (phys_spk.ctx != nullptr && phys_spk.is_played_out_fn != nullptr &&
                    phys_spk.is_played_out_fn(phys_spk.ctx))
                       ? 1
                       : 0;
  const int p_buf = (phys_spk.ctx != nullptr && phys_spk.has_buffered_fn != nullptr &&
                     phys_spk.has_buffered_fn(phys_spk.ctx))
                        ? 1
                        : 0;
  LATTER_PROF_LOGI(
      "[PROF:AUDIO] event=%s id=%d hw=%d snd=%d dt=%lums sp=%d mix=%d/%d/%d/%d phys=%d/%d/%d x=%d",
      event, id, hw_st, snd_st, static_cast<unsigned long>(dt_ms), sp_st, m_run, m_stop, m_pl,
      m_buf, p_run, p_pl, p_buf, extra);
}

}  // namespace

LatterRuntime *&global_latter_runtime_ptr() noexcept {
  static LatterRuntime *s_ptr = nullptr;
  return s_ptr;
}

LatterRuntime::LatterRuntime() {
  global_latter_runtime_ptr() = this;
  set_latter_runtime(this);
  register_esp32_power_sleep_hal();
  this->bind_timeout_bridge_();
}

void LatterRuntime::bind_timeout_bridge_() noexcept {
  core_timeout_bridge().bind(
      this,
      +[](void *ctx, uint32_t id, uint32_t delay_ms, std::function<void()> &&fn) {
        static_cast<LatterRuntime *>(ctx)->schedule_timeout(id, delay_ms, std::move(fn));
      },
      +[](void *ctx, uint32_t id) {
        static_cast<LatterRuntime *>(ctx)->cancel_scheduled_timeout(id);
      });
}

bool LatterRuntime::spk_unplayed_(const SpeakerAdapter &s) noexcept {
  if (s.ctx == nullptr) return false;
  const bool has_buf = s.has_buffered_fn != nullptr && s.has_buffered_fn(s.ctx);
  const bool run = s.is_running_fn != nullptr && s.is_running_fn(s.ctx);
  const bool played = s.is_played_out_fn != nullptr && s.is_played_out_fn(s.ctx);
  return has_buf || (run && !played);
}

bool LatterRuntime::spk_running_unplayed_(const SpeakerAdapter &s) noexcept {
  if (s.ctx == nullptr) return false;
  const bool run = s.is_running_fn != nullptr && s.is_running_fn(s.ctx);
  const bool played = s.is_played_out_fn != nullptr && s.is_played_out_fn(s.ctx);
  return run && !played;
}

void LatterRuntime::setup() {
  global_latter_runtime_ptr() = this;
  set_latter_runtime(this);
  register_esp32_power_sleep_hal();
  this->bind_timeout_bridge_();

  if (::latter_rpc::rpc_state().sink_fn == nullptr) {
    ::latter_rpc::bind_sink(nullptr, &emit_api_rpc_event_sink);
  }
#if defined(USE_WIFI) && defined(USE_WIFI_POWER_SAVE_LISTENERS)
  if (!this->ps_listener_registered_ && ::esphome::wifi::global_wifi_component != nullptr) {
    ::esphome::wifi::global_wifi_component->add_power_save_listener(this);
    this->ps_listener_registered_ = true;
  }
#endif

  audio_arbitrator().bind_host_driver(+[](uint32_t now_ms) {
    if (auto *rt = global_latter_runtime_ptr(); rt != nullptr) {
      rt->tick_audio_arbitrator_(now_ms);
    }
  });
  intercom_session().bind_host_stop_hw(+[](uint32_t now_ms) {
    if (auto *rt = global_latter_runtime_ptr(); rt != nullptr) {
      rt->stop_doorbell_audio_and_hw_(now_ms);
    }
  });
}

void LatterRuntime::loop() {
  const uint32_t now = ::esphome::millis();

  // Loop-gap probe telemetry ([PROF:WAKE])
  LoopProbeStats &s = loop_probe_stats();
  ota_handshake_wake().poll(now);
  hal::hal_power_sleep().poll_loop(now);
  if (s.last_ms != 0U) {
    const uint32_t gap = monotonic_elapsed_ms(now, s.last_ms);
    const int b = gap < 20U ? 0 : gap < 50U ? 1 : gap < 200U ? 2 : gap < 1000U ? 3 : 4;
    s.gaps[b]++;
  }
  s.last_ms = now;
  s.passes++;
  if (::esphome::HighFrequencyLoopRequester::is_high_frequency()) s.hf_passes++;

  // Fast non-blocking audio & power FSMs — each stepper reads a fresh millis() so an
  // earlier FSM continuation (e.g., I2C codec unmute -> StartChimeClip) never hands a
  // downstream stepper a stale timestamp older than the stage_ms_ it just stamped.
  audio_arbitrator().poll_loop(::esphome::millis());
  if (this->audio_hw_stage_ != AudioHwStage::Idle) this->step_audio_hw_fsm_(::esphome::millis());
  if (this->va_drain_stage_ != VaDrainStage::Idle) this->step_va_drain_fsm_(::esphome::millis());
  if (this->has_active_va_flow_()) this->step_va_flow_fsm_(::esphome::millis());
  if (this->sound_stage_ != SoundStage::Idle) this->step_sound_fsm_(::esphome::millis());
  if (this->power_stage_ != PowerStage::Idle) this->step_power_fsm_(::esphome::millis());
  if (this->remote_art_wait_stage_ != 0U) this->step_remote_art_wait_(::esphome::millis());

  // High-frequency loop requester while fast audio/power FSMs or VA wake-word/mic streaming
  // need sub-16ms stepping (keeps ESPHome VoiceAssistant & APIServer draining audio cleanly).
  const auto &v_hf = runtime_state().voice;
  const bool va_stream_hf =
      v_hf.wake_word_verifying ||
      (this->is_va_running() && !v_hf.tts_received);
  const bool need_hf =
      audio_arbitrator().needs_fast_loop() ||
      va_stream_hf ||
      (this->audio_hw_stage_ != AudioHwStage::Idle) ||
      (this->va_drain_stage_ != VaDrainStage::Idle) ||
      this->has_active_va_flow_() ||
      (this->sound_stage_ != SoundStage::Idle &&
       this->sound_stage_ != SoundStage::ChimeIntercomGap) ||
      (this->power_stage_ == PowerStage::RestartDelay) ||
      (this->power_stage_ == PowerStage::FactoryResetDelay) ||
      (this->power_stage_ == PowerStage::HibPreDisconnectDelay) ||
      (this->power_stage_ == PowerStage::HibPostDisconnectDelay);
  if (need_hf && !this->audio_hf_held_) {
    this->audio_hf_.start();
    this->audio_hf_held_ = true;
  } else if (!need_hf && this->audio_hf_held_) {
    this->audio_hf_.stop();
    this->audio_hf_held_ = false;
  }

  const uint32_t tick_now = ::esphome::millis();

  // UI animation & live video frame consumer (15 ms gate aligns cleanly with ESPHome's 16 ms
  // Phase-B loop tick without 2x aliasing to 32/64 ms; FrameCadenceController enforces exact gaps)
  if (ui_anim_poller_running() && (monotonic_elapsed_ms(tick_now, this->last_anim_20ms_) >= 15U)) {
    this->last_anim_20ms_ = tick_now;
    auto &ui = ui_bridge();
    ui.step_cadence_20ms(tick_now);
    if (!ui.should_defer_video_frame_for_touch(tick_now) && video_client().consume_frame_dirty()) {
      const auto &rs = runtime_state();
      if (is_camera_stream_visible(rs, ui.is_pin_pad_open(), tick_now)) {
        ui.schedule_video_band_disp_update(rs.cameras.video_y0, rs.cameras.video_y1);
      }
    }
  }

  // Screensaver animation cadence (15 ms gate matches ESPHome 16 ms Phase-B cadence)
  if (this->ss_anim_on_ && (monotonic_elapsed_ms(tick_now, this->last_ss_anim_20ms_) >= 15U)) {
    this->last_ss_anim_20ms_ = tick_now;
    ui_bridge().step_cadence_screensaver_20ms(tick_now);
  }

  // 200 ms IMU motion / raise-to-wake / shake tool detector
#if LATTER_HAS_IMU
  if (this->motion_poller_active_ && poll_anchored_tick(this->last_motion_200ms_, tick_now, 200U)) {
    this->tick_motion_200ms_(tick_now);
  }
#endif

  // 250 ms / 1000 ms adaptive fast UI supervisor
  if (this->fast_tick_interval_ms_ > 0U &&
      poll_anchored_tick(this->last_fast_tick_ms_, tick_now, this->fast_tick_interval_ms_)) {
    this->tick_250ms_(tick_now);
  }

  // 1 s universal power, PMU, alarm & audio supervisor
  if (poll_anchored_tick(this->last_1s_ms_, tick_now, 1000U)) {
    this->tick_1s_(tick_now);
  }

  // 60 s link report & telemetry heartbeat
  if (poll_anchored_tick(this->last_60s_ms_, tick_now, 60000U)) {
    this->tick_60s_(tick_now);
  }

  // 5 min periodic display brightness sync (sun/schedule drift guard)
  if (poll_anchored_tick(this->last_5min_ms_, tick_now, 300000U)) {
    if (runtime_state().nav.display_power_state != 2) {
      this->sync_display_brightness(false);
    }
  }
}

// ==============================================================================
// Boot Lifecycle (on_boot priority 800 & priority -100)
// ==============================================================================

void LatterRuntime::on_boot_early() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  boot_timing_note(BootMilestone::BOOT_EARLY, now_ms);
  auto &rs = runtime_state();
#if LATTER_HAS_BATTERY
  rs.hw_usb_connected = false;
  rs.hw_batt_charging = false;
  rs.hw_batt_level = NAN;
  rs.hw_batt_voltage = NAN;
#endif
  hal::hal_battery_pmu().boot_battery_check();
  load_persisted_prefs();
  seed_default_prefs_if_needed();
  hal::hal_power_sleep().init();
  hal::hal_power_sleep().release_deep_sleep_holds();
  touch_wake_bridge().bind(
      +[]() -> bool { return runtime_state().nav.display_power_state != 0; },
      +[](uint32_t t_ms) { hal::hal_power_sleep().arm_wake_grace(t_ms); },
      &pm_wake_loop_from_isr,
      +[]() -> bool {
        const auto &r = runtime_state();
        return is_screen_off_touch_wake_blocked(
            r.nav.display_power_state,
            pref_tap_to_wake_cstr(persisted_prefs()),
            r.hw_usb_connected);
      });
  hal::hal_power_sleep().release_pwr_key_wake_pad();
  display_lifecycle().on_boot_active(
      now_ms, rs.nav.display_power_state, rs.nav.sleep_start_time, rs.nav.standby_entered_ms);
  rs.nav.wake_greeting_pending = true;
  rs.nav.is_hibernating = false;
  rs.nav.is_restarting = false;
  rs.music.active_speaker_name = this->friendly_name_;
  rs.music_slots()[0].name = this->friendly_name_;
}

void LatterRuntime::on_boot_late() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  boot_timing_note(BootMilestone::BOOT_LATE, now_ms);
  ensure_persisted_prefs_loaded();
  ::latter_rpc::bind_sink(nullptr, &emit_api_rpc_event_sink);
  refresh_pin_session_key_from_api();
  if (this->ble_.format_uuid_fn != nullptr) {
    char beacon_uuid_buf[37] = {};
    this->ble_.format_uuid_fn(this->ble_.ctx, beacon_uuid_buf);
    set_manifest_beacon_uuid(beacon_uuid_buf);
  }
  ESP_LOGI("latter", "Latter v%s ready (core_rev %ld, reset: %s)", this->fw_version_,
           static_cast<long>(LATTER_CORE_REV), last_reset_reason());
  start_stall_guard();
  link_report_init();
  if (this->ota_esphome_in_loop_fn_ != nullptr) {
    ota_handshake_wake().bind(
        +[]() -> bool {
          auto *rt = global_latter_runtime_ptr();
          return rt != nullptr && rt->ota_esphome_in_loop_fn_ != nullptr &&
                 rt->ota_esphome_in_loop_fn_(rt->ota_esphome_ctx_);
        },
        +[]() { latter_runtime().apply_power_policy(); });
  }
  if (this->i2s_init_low_emi_fn_ != nullptr) {
    this->i2s_init_low_emi_fn_(this->i2s_bus_ctx_);
  }
  auto &rs = runtime_state();
  hal::hal_battery_pmu().init();
  if (load_hibernate_snapshot_if_cold()) {
    const auto &ac = area_ctx_state();
    if (!ac.area_name.empty()) {
      latter_area_label() = ac.area_name;
    }
  }
  (void)hal::hal_rtc().restore_system_clock();
  {
    const auto now_boot = this->current_time();
    (void)reconcile_bedtime_schedule_hour(
        now_boot.valid, now_boot.valid ? now_boot.hour : 0, now_ms, false);
    if (persisted_prefs().bedtime_active) {
      rs.nav.wake_greeting_pending = false;
    }
  }
  rs.remote.active_slot = resolve_active_remote_slot(rs.remote.active_slot);

  // Audio boot initialization (replaces audio_scripts.yaml on_boot_init)
  if (this->mic_i2s_.add_echo_cb_fn != nullptr) {
    this->mic_i2s_.add_echo_cb_fn(this->mic_i2s_.ctx);
  }
  if (this->mic_resampled_.add_intercom_cb_fn != nullptr) {
    this->mic_resampled_.add_intercom_cb_fn(this->mic_resampled_.ctx);
  }
  {
    auto &ic_mix = this->mixers_[static_cast<size_t>(MixerSlot::Intercom)];
    if (ic_mix.add_output_cb_fn != nullptr) {
      ic_mix.add_output_cb_fn(ic_mix.ctx);
    }
    if (ic_mix.play_fn != nullptr) {
      intercom_audio_client().bind_speaker_sink(
          +[](void *ctx, const uint8_t *data, size_t len, uint32_t timeout_ms) -> size_t {
            auto *spk = static_cast<SpeakerAdapter *>(ctx);
            return (spk != nullptr && spk->play_fn != nullptr)
                       ? spk->play_fn(spk->ctx, data, len, timeout_ms)
                       : 0U;
          },
          &ic_mix, static_cast<uint8_t>(LATTER_AUDIO_OUT_CH));
    }
  }
  this->pause_local_mp();
  {
    const float sv = static_cast<float>(persisted_prefs().speaker_volume_pct);
    if (sv >= 0.0f && sv <= 100.0f) {
      const float target_v = std::clamp(sv / 100.0f, 0.0f, 1.00f);
      auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
      if (mp.set_volume_fn != nullptr) {
        mp.set_volume_fn(mp.ctx, target_v, true);
      }
    }
  }
  speaker_volume_boot_synced() = true;
  this->apply_wake_word_sensitivities();
  this->sync_audio_hw(kHwHintNone);

  // Clear initial art placeholder allocations
  auto &ui = ui_bridge();
  ui.release_remote_album_art();
  ui.release_home_wallpaper_art();
  ui.release_screensaver_photo_art_buf();
  ui.release_camera_snapshot_art();
  rs.music.loaded_art_url.clear();
  rs.music.loaded_wallpaper_url.clear();
  rs.music.loaded_screensaver_photo_url.clear();
  rs.alert.loaded_camera_url.clear();

  ui.sync_touch_runtime(false);
  ui.navigate_to_start_screen(now_ms);
  ui.apply_theme_preset(now_ms);
  this->update_battery_level_sensor();
  this->sync_display_brightness(false);
  display_lifecycle().note_activity(now_ms);
  this->apply_power_policy();
}

// ==============================================================================
// API, OTA, Time & Boot Button Entry Points
// ==============================================================================

void LatterRuntime::on_api_client_connected_sv_(std::string_view client_info,
                                                std::string_view client_address) noexcept {
  const uint32_t now_ms = ::esphome::millis();
  const bool is_ha = client_info.find("Home Assistant") != std::string_view::npos;
  if (is_ha) {
    apply_api_ha_connected_state(now_ms);
    reset_ephemeral_action_seq_guards();
    refresh_pin_session_key_from_api();
  }
  link_report_api_connected(is_ha, now_ms);
  if (this->va_.on_client_auth_fn != nullptr) {
    this->va_.on_client_auth_fn(this->va_.ctx, client_info, client_address);
  }
  const auto &r = runtime_state();
  if (r.nav.display_power_state == 0 && !r.nav.is_hibernating) {
    ui_bridge().schedule_disp_update();
  }
  this->apply_power_policy();
  if (!is_ha) {
    this->schedule_timeout(kTimeoutLogBootReplayId, 3000U, []() {
#if __has_include("esphome/components/logger/logger.h")
      if (::esphome::logger::global_logger != nullptr) {
        ::esphome::logger::global_logger->replay_boot_logs();
      }
#endif
      log_boot_summary();
      clear_persisted_fault_breadcrumbs();
    });
  }
}

void LatterRuntime::on_api_client_synced_sv_(std::string_view client_info) noexcept {
  if (client_info.find("Home Assistant") == std::string_view::npos) return;
  mark_api_ha_actions_ready();
  refresh_pin_session_key_from_api();
  this->send_device_hello_();
}

void LatterRuntime::on_api_client_disconnected_sv_(std::string_view client_info) noexcept {
  const uint32_t now_ms = ::esphome::millis();
  const bool is_ha = client_info.find("Home Assistant") != std::string_view::npos;
  apply_api_ha_disconnected_state(is_ha, now_ms);
  const auto &r = runtime_state();
  if (!link_state().ha_connected) {
    ui_bridge().scrub_security_modals(false);
    if (intercom_call_busy()) {
      this->stop_alert_chime();
      intercom_session().stop_call_with_hw(now_ms);
    }
    if (r.voice.active || r.voice.wake_word_verifying || r.voice.tts_received ||
        is_any_dictation_or_ptt_active()) {
      this->cancel_va();
    }
  }
  if (r.nav.display_power_state == 0 && !r.nav.is_hibernating) {
    ui_bridge().schedule_disp_update();
  }
  this->apply_power_policy();
}

void LatterRuntime::on_api_ping() noexcept {
  ESP_LOGD("latter", "Latter companion connected");
  mark_api_ha_actions_ready();
  const uint32_t now_ms = ::esphome::millis();
  if (!should_trigger_hello_on_ping(
          now_ms, persisted_prefs().dirty_mask, device_prefs_state().local_edit_seq)) {
    return;
  }
  mark_hello_in_flight(true, now_ms);
  this->send_device_hello_();
}

void LatterRuntime::send_device_hello_() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  mark_hello_in_flight(true, now_ms);
  if (!this->api_connected_with_state_sub()) {
    mark_hello_in_flight(false);
    return;
  }
  mark_api_ha_actions_ready();
  invalidate_published_display_state(runtime_state());
  const uint32_t hello_seq = emit_device_hello();
  check_and_emit_timer_alarm_state(now_ms, true);
  this->publish_device_telemetry();
  this->publish_display_state();
  mark_hello_sent(now_ms, persisted_prefs().dirty_mask, hello_seq);
  if (try_settle_boot_sync(now_ms)) {
    this->on_boot_sync_settled(now_ms);
  }
}

void LatterRuntime::on_api_push_v1_sv_(std::string_view domain, std::string_view payload) noexcept {
  const uint32_t now_ms = ::esphome::millis();
  if (dispatch_proto_domain_push(domain, payload, now_ms)) {
    proto_domain_reducer().reduce(domain, now_ms);
  }
}

void LatterRuntime::on_api_device_command_sv_(std::string_view cmd) noexcept {
  execute_device_command(cmd, ::esphome::millis());
}

void LatterRuntime::on_api_set_beacon_uuid_sv_(std::string_view uuid) noexcept {
  if (this->ble_.set_uuid_hex_fn != nullptr && this->ble_.set_uuid_hex_fn(this->ble_.ctx, uuid)) {
    char beacon_uuid_buf[37] = {};
    if (this->ble_.format_uuid_fn != nullptr) {
      this->ble_.format_uuid_fn(this->ble_.ctx, beacon_uuid_buf);
      set_manifest_beacon_uuid(beacon_uuid_buf);
    }
  }
}

void LatterRuntime::on_api_set_slots_sv_(bool is_area_slots, int req_id, int push_seq,
                                         std::string_view area_id, std::string_view mode, int page,
                                         int total_pages, std::string_view slots) noexcept {
  bool slots_changed = false;
  if (apply_slots_action(req_id, push_seq, area_id, mode, page, total_pages, slots,
                         ::esphome::millis(), is_area_slots, runtime_state(), &slots_changed)) {
    const auto &rs = runtime_state();
    if (slots_changed && rs.nav.display_power_state == 0 && !rs.nav.is_hibernating) {
      ui_bridge().schedule_disp_update();
    }
  }
}

void LatterRuntime::on_api_set_music_lyrics_sv_(int req_id, int push_seq, int chunk_index,
                                                int chunk_count, std::string_view track_key,
                                                bool synced, std::string_view lines) noexcept {
  if (apply_music_lyrics_action(req_id, push_seq, chunk_index, chunk_count, track_key, synced,
                                lines)) {
    const auto auto_res = reconcile_lyrics_auto_view();
    const auto &rs = runtime_state();
    if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating) {
      if (auto_res.fetch_remote_art &&
          (!media_state().is_local || this->local_album_art_w() == 0)) {
        this->fetch_remote_art_debounced();
      }
      if (rs.nav.gui_page == PageId::MUSIC && rs.music.view == MusicView::LYRICS) {
        this->ensure_ui_anim_poller();
      }
      ui_bridge().mark_dirty_full();
      ui_bridge().schedule_disp_update();
    }
  }
}

void LatterRuntime::on_api_set_calendar_view_sv_(int req_id, int push_seq, int chunk_index,
                                                 int chunk_count, std::string_view window_start,
                                                 std::string_view window_end,
                                                 std::string_view events) noexcept {
  if (apply_calendar_view_action(req_id, push_seq, chunk_index, chunk_count, window_start,
                                 window_end, events)) {
    const auto &rs = runtime_state();
    if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating) {
      ui_bridge().mark_dirty_full();
      ui_bridge().schedule_disp_update();
    }
  }
}

void LatterRuntime::on_api_show_notification_sv_(std::string_view title, std::string_view message,
                                                 std::string_view priority, int duration, bool chime,
                                                 std::string_view camera_url,
                                                 std::string_view camera_entity,
                                                 int alert_id) noexcept {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const uint32_t now_ms = ::esphome::millis();
  const auto prio_lvl = parse_alert_priority(priority);
  const bool is_doorbell = !camera_entity.empty() || !camera_url.empty();
  const bool dnd_suppress = should_suppress_alert_in_dnd(
      prefs.do_not_disturb, static_cast<int>(prio_lvl), is_doorbell, prefs.dnd_allow_critical);
  const bool bt_suppress = should_suppress_alert_in_bedtime(prefs.bedtime_active, prio_lvl);
  const bool wake_blocked =
      (rs.nav.display_power_state != 0) &&
      !should_wake_display_for_alert(prefs.notify_wake_policy, prio_lvl, is_doorbell);
  if (dnd_suppress || wake_blocked || (bt_suppress && rs.nav.display_power_state != 0)) {
    LATTER_PROF_LOGI("[PROF:ALERT] event=NOTIFY_RX id=%d prio=%d dur=%d chime=%d cam=%d pwr=%d "
                     "res=suppressed(%d/%d/%d)",
                     alert_id, static_cast<int>(prio_lvl), duration, chime ? 1 : 0,
                     is_doorbell ? 1 : 0, rs.nav.display_power_state,
                     dnd_suppress ? 1 : 0, wake_blocked ? 1 : 0, bt_suppress ? 1 : 0);
    if (alert_id > rs.alert.last_seen_alert_id) rs.alert.last_seen_alert_id = alert_id;
    return;
  }
  bool activated = false;
  if (!trigger_alert_banner(title, message, priority, duration, camera_url, alert_id,
                            now_ms, false, rs.alert, camera_entity, chime,
                            &activated)) {
    LATTER_PROF_LOGI("[PROF:ALERT] event=NOTIFY_RX id=%d prio=%d dur=%d chime=%d cam=%d pwr=%d "
                     "res=dedup",
                     alert_id, static_cast<int>(prio_lvl), duration, chime ? 1 : 0,
                     is_doorbell ? 1 : 0, rs.nav.display_power_state);
    return;
  }
  if (!activated) {
    LATTER_PROF_LOGI("[PROF:ALERT] event=NOTIFY_RX id=%d prio=%d dur=%d chime=%d cam=%d pwr=%d "
                     "res=queued q=%d",
                     alert_id, static_cast<int>(prio_lvl), duration, chime ? 1 : 0,
                     is_doorbell ? 1 : 0, rs.nav.display_power_state, rs.alert.queued_count());
    ui_bridge().mark_dirty_full();
    ui_bridge().schedule_disp_update();
    return;
  }
  const bool va_or_ann_active =
      rs.voice.active || !rs.voice.status_text.empty() || this->is_va_running() ||
      this->is_local_mp_announcing() || this->va_drain_stage_ != VaDrainStage::Idle ||
      this->has_active_va_flow_() || this->va_restore_pending_;
  if (va_or_ann_active) {
    this->preempt_va_for_alert();
  }
  if (rs.nav.display_power_state != 0 || !this->panel_is_on()) {
    note_wake_reason(WakeReason::NOTIFY);
    this->wake_to_active();
  } else {
    display_lifecycle().note_activity(now_ms);
    this->ensure_ui_anim_poller();
    this->sync_display_brightness(false);
    this->apply_power_policy();
  }
  const bool dnd_chime_suppress = should_suppress_alert_chime_in_dnd(
      prefs.do_not_disturb, static_cast<int>(rs.alert.priority_level), is_doorbell,
      prefs.dnd_allow_critical);
  const bool play_chime =
      chime && !bt_suppress && !dnd_chime_suppress && !rs.voice.active && !rs.voice.tts_received;
  if (play_chime) {
    const auto chime_id = resolve_alert_chime(is_doorbell, rs.alert.priority);
    if (chime_id != AlertChimeId::None) {
      this->play_alert_chime(chime_id);
    }
  }
  const bool was_live_popup = rs.cameras.doorbell_live_popup_active;
  const bool live_popup = is_p4_live_doorbell_popup_enabled(persisted_prefs(), cameras_state(), rs.alert);
  if (live_popup) {
    rs.cameras.doorbell_live_popup_active = true;
    this->sync_camera_stream();
  } else {
    rs.cameras.doorbell_live_popup_active = false;
    if (was_live_popup) {
      this->sync_camera_stream();
    }
    if (!rs.alert.camera_url.empty()) {
      this->fetch_camera_snapshot();
    } else {
      rs.alert.loaded_camera_url.clear();
      ui_bridge().release_camera_snapshot_art();
    }
  }
  LATTER_PROF_LOGI("[PROF:ALERT] event=NOTIFY_RX id=%d prio=%d dur=%d chime=%d cam=%d live=%d "
                   "pwr=%d res=active",
                   rs.alert.active_alert_id, static_cast<int>(rs.alert.priority_level),
                   static_cast<int>(rs.alert.duration_ms / 1000U), play_chime ? 1 : 0,
                   is_doorbell ? 1 : 0, live_popup ? 1 : 0, rs.nav.display_power_state);
  ui_bridge().mark_dirty_full();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::on_ota_begin() noexcept {
  auto &rs = runtime_state();
  auto &ui = ui_bridge();
  rs.nav.ota_in_progress = true;
  reset_transient_display_ui_state(rs);
  ui.scrub_security_modals(false);
  ui.teardown_active_app_for_sleep();
  if (intercom_call_busy() || intercom_audio_client().is_running()) {
    intercom_session().stop_call_with_hw(::esphome::millis());
  }
  this->stop_doorbell_audio_blocking_(300U);
  (void)video_client().stop_and_wait();
  this->stop_and_release_all_fetchers(false);
  ui.art_canvas_drop_all();
  ui.evict_registered_psram_caches();
  flush_persisted_prefs_if_dirty();
  save_hibernate_snapshot();
  if (this->disp_.ota_begin_fn != nullptr) this->disp_.ota_begin_fn(this->disp_.ctx);
  this->sync_display_brightness(false);
  this->apply_power_policy();
  if (this->disp_.update_fn != nullptr) this->disp_.update_fn(this->disp_.ctx);
}

void LatterRuntime::on_ota_progress(float pct) noexcept {
  if (this->disp_.ota_progress_fn != nullptr) {
    this->disp_.ota_progress_fn(this->disp_.ctx, pct, ::esphome::millis());
  }
}

void LatterRuntime::on_ota_end() noexcept {
  if (this->disp_.ota_end_fn != nullptr) {
    this->disp_.ota_end_fn(this->disp_.ctx);
  }
}

void LatterRuntime::on_ota_error_or_abort() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  if (this->disp_.ota_error_fn != nullptr) {
    this->disp_.ota_error_fn(this->disp_.ctx, now_ms);
  }
  this->sync_display_brightness(false);
  this->apply_power_policy();
  display_lifecycle().note_activity(now_ms);
}

void LatterRuntime::on_time_sync(bool from_ha) noexcept {
  const uint32_t now_ms = ::esphome::millis();
  (void)hal::hal_rtc().sync_from_system_clock();
  if (from_ha) {
    note_global_tz_synced(now_ms);
  }
  const auto now_ts = this->current_time();
  if (reconcile_bedtime_schedule_hour(now_ts.valid, now_ts.valid ? now_ts.hour : 0, now_ms)) {
    this->apply_device_prefs_effects(now_ms);
  }
  auto &n = runtime_state().nav;
  n.ambient_bri_ramp_pending = (n.display_power_state == 0);
  this->sync_display_brightness(false);
  if (n.display_power_state != 2 && !n.is_hibernating) {
    auto &ui = ui_bridge();
    ui.record_ambient_frame_ms(0U);
    ui.mark_dirty_full();
    ui.schedule_disp_update();
  }
}

void LatterRuntime::on_boot_button_press() noexcept {
  const uint32_t now = ::esphome::millis();
  if (now - this->last_boot_btn_ms_ < 150U) return;
  this->last_boot_btn_ms_ = now;
  auto &rs = runtime_state();
  if (rs.alarms.find_my_active || rs.timers.ringing || rs.alarms.ringing || rs.alert.active) {
    if (rs.alert.active) {
      if (alert_dismiss_grace_active(now, rs.alert.start_ms)) return;
      this->dismiss_notification(now, AlertDismissReason::Button);
      return;
    }
    (void)handle_device_cmd_dismiss_ringing(now);
    this->stop_alarm_sound();
    this->sync_display_brightness(false);
    ui_bridge().mark_dirty_full();
    ui_bridge().schedule_disp_update();
    display_lifecycle().note_activity(now);
    return;
  }
  if (ui_bridge().on_hardware_button(HardwareButtonKind::Action, now)) {
    return;
  }
  this->toggle_va();
}

// ==============================================================================
// Online Image / Album Art Callbacks
// ==============================================================================

void LatterRuntime::on_remote_album_art_finished() noexcept {
  auto &rs = runtime_state();
  const auto &ms = media_state();
  this->inflight_art_started_ms_ = 0U;
  if (!can_fetch_online_art_now(rs, true)) {
    rs.music.inflight_art_url.clear();
    rs.music.loaded_art_url.clear();
    ui_bridge().release_remote_album_art();
    return;
  }
  if (!rs.music.inflight_art_url.empty()) {
    rs.music.loaded_art_url = rs.music.inflight_art_url;
    rs.music.inflight_art_url.clear();
  } else {
    rs.music.loaded_art_url = ms.art_url;
  }
  if (!ms.art_url.empty() && ms.art_url != rs.music.loaded_art_url) {
    this->fetch_remote_art_debounced();
  }
  if (rs.nav.gui_page == PageId::MUSIC && rs.nav.display_power_state == 0 && !rs.voice.active) {
    ui_bridge().mark_dirty_full();
    ui_bridge().schedule_anim_disp_update();
  }
}

void LatterRuntime::on_remote_album_art_error() noexcept {
  auto &rs = runtime_state();
  this->inflight_art_started_ms_ = 0U;
  rs.music.inflight_art_url.clear();
  rs.music.loaded_art_url.clear();
}

void LatterRuntime::on_home_wallpaper_finished() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  auto &rs = runtime_state();
  this->inflight_wp_started_ms_ = 0U;
  if (!can_fetch_online_art_now(rs, false)) {
    rs.music.inflight_wallpaper_url.clear();
    rs.music.loaded_wallpaper_url.clear();
    ui_bridge().release_home_wallpaper_art();
    if (clear_boot_sync_wallpaper_pending(now_ms)) {
      this->on_boot_sync_settled(now_ms);
    }
    return;
  }
  rs.music.loaded_wallpaper_url = !rs.music.inflight_wallpaper_url.empty()
                                      ? rs.music.inflight_wallpaper_url
                                      : area_ctx_state().wallpaper_url;
  rs.music.inflight_wallpaper_url.clear();
  boot_timing_note(BootMilestone::WALLPAPER_DONE, now_ms);
  const auto &ac = area_ctx_state();
  if (!ac.wallpaper_url.empty() && !is_day_night_sky_wallpaper_url(ac.wallpaper_url) &&
      ac.wallpaper_url != rs.music.loaded_wallpaper_url) {
    this->fetch_wallpaper_debounced();
  }
  if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating) {
    ui_bridge().mark_dirty_full();
    ui_bridge().schedule_disp_update();
  }
  if (clear_boot_sync_wallpaper_pending(now_ms)) {
    this->on_boot_sync_settled(now_ms);
  }
}

void LatterRuntime::on_home_wallpaper_error() noexcept {
  auto &rs = runtime_state();
  this->inflight_wp_started_ms_ = 0U;
  rs.music.inflight_wallpaper_url.clear();
  rs.music.loaded_wallpaper_url.clear();
  const uint32_t now_ms = ::esphome::millis();
  if (clear_boot_sync_wallpaper_pending(now_ms)) {
    this->on_boot_sync_settled(now_ms);
  }
}

void LatterRuntime::on_screensaver_photo_finished() noexcept {
  auto &rs = runtime_state();
  this->inflight_ss_started_ms_ = 0U;
  if (!can_fetch_online_art_now(rs, false)) {
    rs.music.inflight_screensaver_photo_url.clear();
    rs.music.loaded_screensaver_photo_url.clear();
    ui_bridge().release_screensaver_photo_art_buf();
    return;
  }
  rs.music.loaded_screensaver_photo_url = !rs.music.inflight_screensaver_photo_url.empty()
                                             ? rs.music.inflight_screensaver_photo_url
                                             : area_ctx_state().screensaver_photo_url;
  rs.music.inflight_screensaver_photo_url.clear();
  rs.music.screensaver_photo_failed = false;
  const auto &ac = area_ctx_state();
  if (rs.nav.display_power_state == 1 && !ac.screensaver_photo_url.empty() &&
      ac.screensaver_photo_url != rs.music.loaded_screensaver_photo_url) {
    this->fetch_screensaver_photo_debounced();
  }
  if (rs.nav.display_power_state == 1 && !rs.nav.is_hibernating) {
    this->sync_display_brightness(false);
    ui_bridge().mark_dirty_full();
    ui_bridge().schedule_disp_update();
  }
  this->schedule_timeout(kTimeoutReleaseHiddenSsId, 1U, []() {
    auto &r = runtime_state();
    if (r.nav.display_power_state != 1) {
      r.music.inflight_screensaver_photo_url.clear();
      r.music.loaded_screensaver_photo_url.clear();
      ui_bridge().release_screensaver_photo_art_buf();
    }
  });
}

void LatterRuntime::on_screensaver_photo_error() noexcept {
  auto &rs = runtime_state();
  this->inflight_ss_started_ms_ = 0U;
  rs.music.inflight_screensaver_photo_url.clear();
  rs.music.loaded_screensaver_photo_url.clear();
  rs.music.screensaver_photo_failed = true;
  if (rs.nav.display_power_state == 1 && !rs.nav.is_hibernating) {
    this->sync_display_brightness(false);
    ui_bridge().mark_dirty_full();
    ui_bridge().schedule_disp_update();
  }
}

void LatterRuntime::on_camera_snapshot_finished() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  auto &rs = runtime_state();
  cam_download_in_progress() = false;
  const bool ss_cam_now =
      is_screensaver_camera_active(rs, persisted_prefs(), cameras_state(), now_ms);
  if (!can_fetch_online_art_now(rs, !ss_cam_now)) {
    rs.alert.loaded_camera_url.clear();
    rs.cameras.inflight_snapshot_url.clear();
    rs.cameras.inflight_snapshot_entity.clear();
    rs.cameras.loaded_snapshot_entity.clear();
    rs.cameras.loaded_snapshot_is_grid = false;
    ui_bridge().release_camera_snapshot_art();
    return;
  }
  cam_error_backoff_until_ms() = 0U;
  last_cam_live_fetch_ms() = now_ms;
  if (!rs.cameras.inflight_snapshot_url.empty()) {
    rs.cameras.loaded_snapshot_entity = rs.cameras.inflight_snapshot_entity;
    rs.cameras.loaded_snapshot_fill = rs.cameras.inflight_snapshot_fill;
    rs.cameras.loaded_snapshot_rot90 = rs.cameras.inflight_snapshot_rot90;
    rs.cameras.loaded_snapshot_is_grid = rs.cameras.inflight_snapshot_is_grid;
    rs.cameras.loaded_snapshot_grid_page = rs.cameras.inflight_snapshot_grid_page;
    rs.cameras.inflight_snapshot_url.clear();
  } else {
    rs.alert.loaded_camera_url = rs.alert.camera_url;
    rs.cameras.loaded_snapshot_is_grid = false;
  }
  if ((rs.nav.display_power_state == 0 &&
       (rs.alert.active || is_camera_view_active(rs))) ||
      ss_cam_now) {
    ui_bridge().mark_dirty_full();
    ui_bridge().schedule_disp_update();
  }
  this->release_hidden_camera();
}

void LatterRuntime::on_camera_snapshot_error() noexcept {
  const uint32_t now_err_ms = ::esphome::millis();
  cam_download_in_progress() = false;
  last_cam_live_fetch_ms() = now_err_ms;
  cam_error_backoff_until_ms() = now_err_ms + 3000U;
  auto &rs = runtime_state();
  rs.alert.loaded_camera_url.clear();
  rs.cameras.inflight_snapshot_url.clear();
  rs.cameras.inflight_snapshot_entity.clear();
  rs.cameras.loaded_snapshot_entity.clear();
  rs.cameras.loaded_snapshot_is_grid = false;
}

void LatterRuntime::on_local_album_art_display() noexcept {
  auto &rs = runtime_state();
  auto &rem = this->online_imgs_[static_cast<size_t>(OnlineImgSlot::RemoteAlbum)];
  const bool rem_loaded = (rem.width_fn != nullptr && rem.width_fn(rem.ctx) > 0);
  if (media_state().is_local && rem_loaded) {
    ui_bridge().release_remote_album_art();
    rs.music.loaded_art_url.clear();
  }
  if (rs.nav.gui_page == PageId::MUSIC) {
    ui_bridge().mark_dirty_full();
    this->schedule_throttled_disp_update();
  }
}

// ==============================================================================
// Media Player / Sendspin Callbacks
// ==============================================================================

void LatterRuntime::on_sound_player_play() noexcept {
  const bool chime_running =
      runtime_state().alert.chime_active || (this->sound_stage_ != SoundStage::Idle) ||
      (this->audio_hw_cont_ == AudioHwCont::StartChimeClip);
  if (chime_running) {
    const auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
    const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
    log_chime_prof_("CHIME_SP_PLAY", static_cast<int>(this->pending_chime_),
                    static_cast<int>(this->audio_hw_stage_), static_cast<int>(this->sound_stage_),
                    monotonic_elapsed_ms(::esphome::millis(), this->sound_stage_ms_), sp_st,
                    this->mixers_[static_cast<size_t>(MixerSlot::Sound)], this->phys_spk_);
  }
  this->sync_output_volume(0);
}

void LatterRuntime::on_sound_player_idle() noexcept {
  const bool chime_running =
      (this->sound_stage_ == SoundStage::ChimePreBoostMute) ||
      (this->sound_stage_ == SoundStage::ChimeWaitPlayStart) ||
      (this->sound_stage_ == SoundStage::ChimeWaitClipEnd) ||
      (this->sound_stage_ == SoundStage::ChimeIntercomGap) ||
      (this->sound_stage_ == SoundStage::ChimeWaitMixerDrain) ||
      (this->sound_stage_ == SoundStage::ChimeTailDrain) ||
      (this->audio_hw_cont_ == AudioHwCont::StartChimeClip);
  if (chime_running || runtime_state().alert.chime_active) {
    const auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
    const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
    log_chime_prof_("CHIME_SP_IDLE", static_cast<int>(this->pending_chime_),
                    static_cast<int>(this->audio_hw_stage_), static_cast<int>(this->sound_stage_),
                    monotonic_elapsed_ms(::esphome::millis(), this->sound_stage_ms_), sp_st,
                    this->mixers_[static_cast<size_t>(MixerSlot::Sound)], this->phys_spk_,
                    chime_running ? 1 : 0);
  }
  if (!chime_running) {
    runtime_state().alert.chime_active = false;
  }
  this->sync_output_volume(0);
}

void LatterRuntime::on_sendspin_group_state() noexcept {
  const auto &ss = this->media_players_[static_cast<size_t>(MediaPlayerSlot::SendspinGroup)];
  const int cur_ss = (ss.state_fn != nullptr) ? ss.state_fn(ss.ctx) : kMpIdle;
  if (cur_ss == kMpPlaying) {
    if (this->last_ss_state_ != cur_ss) {
      audio_arbitrator().cancel_media_idle_debounce();
      this->sync_audio_hw(kHwHintNone);
    }
  } else if (this->last_ss_state_ == kMpPlaying) {
    const auto &v = runtime_state().voice;
    if (!v.active && !v.tts_received) {
      audio_arbitrator().arm_media_idle_debounce(::esphome::millis());
    }
  }
  this->last_ss_state_ = cur_ss;
}

void LatterRuntime::on_local_mp_state() noexcept {
  auto &rs = runtime_state();
  const auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
  const int cur_st = (mp.state_fn != nullptr) ? mp.state_fn(mp.ctx) : kMpIdle;
  const float v = (mp.volume_fn != nullptr) ? mp.volume_fn(mp.ctx) : NAN;
  const bool vol_valid = !std::isnan(v) && v >= 0.0f;
  const bool state_changed = (cur_st != this->last_mp_state_);
  const bool vol_changed =
      vol_valid && (this->last_mp_vol_ < 0.0f || std::fabs(v - this->last_mp_vol_) >= 0.005f);
  if (vol_valid) {
    this->sync_output_volume(0);
  }
  const uint32_t now_ms = ::esphome::millis();
  if (vol_changed && speaker_volume_boot_synced()) {
    const float pct = std::clamp(std::round(v * 100.0f), 0.0f, 100.0f);
    const uint8_t pct_u8 = static_cast<uint8_t>(std::lround(pct));
    if (persisted_prefs().speaker_volume_pct != pct_u8) {
      persisted_prefs().speaker_volume_pct = pct_u8;
      schedule_persisted_prefs_save(now_ms);
    }
    if (pct_u8 > 0U) {
      rs.nav.pre_mute_volume_pct = pct_u8;
    }
    if (this->last_mp_vol_ >= 0.0f && media_state().is_local &&
        (now_ms - rs.music.feedback_timer > 150U)) {
      rs.music.action_feedback = (pct_u8 == 0U)
                                     ? std::string("Volume: Muted")
                                     : ("Volume: " + std::to_string(static_cast<int>(pct_u8)) + "%");
      rs.music.feedback_timer = now_ms;
    }
  }
  if (state_changed) {
    sync_audio_session_media_observation(cur_st == kMpPlaying, cur_st == kMpPaused, now_ms);
  }
  if (state_changed || vol_changed) {
    this->last_mp_state_ = cur_st;
    if (vol_valid) this->last_mp_vol_ = v;
    if ((rs.nav.gui_page == PageId::MUSIC || rs.nav.quick_actions_open ||
         (state_changed && rs.nav.gui_page == PageId::HOME)) &&
        rs.nav.display_power_state == 0 && !rs.voice.active) {
      if (!state_changed && vol_changed && rs.nav.quick_actions_open) {
        if (!quick_actions_controls_remote_volume(rs, media_state(), now_ms)) {
          ui_bridge().schedule_quick_actions_vol_band(now_ms, true);
        }
      } else if (!state_changed && vol_changed && !rs.nav.quick_actions_open &&
                 rs.nav.gui_page == PageId::MUSIC && rs.music.takeover == MusicTakeover::VOLUME) {
        ui_bridge().schedule_music_vol_band(true);
      } else {
        this->schedule_throttled_disp_update();
      }
    }
  }
}

void LatterRuntime::on_local_mp_announcement() noexcept {
  if (is_any_dictation_or_ptt_active()) {
    auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
    if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdStop, true);
    return;
  }
  const uint32_t now_ms = ::esphome::millis();
  audio_arbitrator().cancel_media_idle_debounce();
  audio_arbitrator().cancel_echo_gate();
  display_lifecycle().disarm_idle();
  if (!runtime_state().voice.active &&
      spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Media)]) &&
      needs_pre_boost_dma_drain_mute(this->local_mp_volume(), 80.0f, false)) {
    audio_arbitrator().arm_dma_drain_mute(now_ms);
    this->start_sync_audio_hw_(kHwHintForceSpeaker | kHwHintVoiceVol, AudioHwCont::None);
    this->ann_pre_boost_mute_ = true;
    this->ann_pre_boost_mute_ms_ = now_ms;
    return;
  }
  this->finish_announcement_after_mute_(now_ms);
}

void LatterRuntime::finish_announcement_after_mute_(uint32_t now_ms) noexcept {
  auto &rs = runtime_state();
  if (!cam_call_active() && !cam_listen_active()) {
    rs.voice.tts_received = true;
  }
  if (rs.voice.active) {
    rs.voice.vad_active = false;
    rs.voice.status_text = "Responding...";
  }
  audio_arbitrator().arm_announce_stall_check(now_ms);
  this->start_sync_audio_hw_(kHwHintForceSpeaker | kHwHintVoiceVol, AudioHwCont::FinishAnnouncement);
}

void LatterRuntime::on_local_mp_play() noexcept {
  const auto &v = runtime_state().voice;
  if (v.active || v.tts_received) return;
  auto &rs = runtime_state();
  const uint32_t now_play_ms = ::esphome::millis();
  rs.music.pos_sync_time = now_play_ms;
  if (media_state().is_local) {
    media_state().state = "playing";
  }
  sync_audio_session_media_observation(true, false, now_play_ms);
  const auto ao = try_auto_open_music_on_playback_start(
      rs, media_state(), persisted_prefs(), now_play_ms, ui_bridge().is_pin_pad_open(),
      this->local_album_art_w(), /*is_local_play_event=*/true, ui_bridge().last_touch_ms());
  if (ao.wake_from_screensaver) {
    note_wake_reason(WakeReason::MEDIA);
    this->wake_to_active();
  }
  if (ao.fetch_remote_art && !ao.wake_from_screensaver) {
    this->fetch_remote_art_debounced();
  }
  if (ao.fetch_music_lyrics) {
    emit_music_lyrics_fetch("", "", now_play_ms);
  }
  if (ao.mark_dirty_full) {
    ui_bridge().mark_dirty_full();
  }
  audio_arbitrator().cancel_media_idle_debounce();
  audio_arbitrator().cancel_echo_gate();
  this->start_sync_audio_hw_(kHwHintForceSpeaker, AudioHwCont::FinishLocalPlay);
}

void LatterRuntime::on_local_mp_pause() noexcept {
  auto &rs = runtime_state();
  const uint32_t now_pause_ms = ::esphome::millis();
  audio_session().note_local_playback_stopped();
  if (media_state().is_local &&
      (media_state().state == "playing" || media_state().state == "buffering")) {
    media_state().state = "paused";
  }
  sync_audio_session_media_observation(false, true, now_pause_ms);
  if (rs.music.pos_sync_time > 0U) {
    rs.music.pos_base += static_cast<float>(now_pause_ms - rs.music.pos_sync_time) / 1000.0f;
    rs.music.pos_sync_time = 0U;
  }
  if (rs.nav.display_power_state == 0) {
    display_lifecycle().note_activity(now_pause_ms);
  }
  audio_arbitrator().arm_media_pause_settle(now_pause_ms);
  auto &mm = this->mixers_[static_cast<size_t>(MixerSlot::Media)];
  if (mm.stop_fn != nullptr) mm.stop_fn(mm.ctx);
}

void LatterRuntime::on_local_mp_idle() noexcept {
  const uint32_t now_idle_ms = ::esphome::millis();
  const auto &ss = this->media_players_[static_cast<size_t>(MediaPlayerSlot::SendspinGroup)];
  const bool ss_playing = (ss.state_fn != nullptr && ss.state_fn(ss.ctx) == kMpPlaying);
  if (should_drain_va_on_media_idle()) {
    this->start_va_tts_drain_();
    const auto &ms = media_state();
    if (!ms.is_local || (ms.state != "playing" && ms.state != "buffering" && !ss_playing)) {
      audio_session().note_local_playback_stopped();
    }
    sync_audio_session_media_observation(false, false, now_idle_ms);
    return;
  }
  if (audio_arbitrator().in_explicit_pause_window(now_idle_ms)) {
    auto &mm = this->mixers_[static_cast<size_t>(MixerSlot::Media)];
    if (mm.stop_fn != nullptr) mm.stop_fn(mm.ctx);
  }
  const auto &ms = media_state();
  if (!ms.is_local || (ms.state != "playing" && ms.state != "buffering" && !ss_playing)) {
    audio_session().note_local_playback_stopped();
  }
  sync_audio_session_media_observation(false, false, now_idle_ms);
  const auto &rs = runtime_state();
  if (!rs.voice.active && !rs.voice.wake_word_verifying) {
    if (rs.nav.display_power_state == 0) {
      display_lifecycle().note_activity(now_idle_ms);
    }
    audio_arbitrator().arm_media_idle_debounce(now_idle_ms);
  }
}

void LatterRuntime::on_track_meta_changed_sv_(TrackMetaSlot slot, std::string_view value) noexcept {
  auto &rs = runtime_state();
  std::string *target = nullptr;
  if (slot == TrackMetaSlot::Title) target = &rs.music.last_sendspin_title;
  else if (slot == TrackMetaSlot::Artist) target = &rs.music.last_sendspin_artist;
  else target = &rs.music.last_sendspin_album;
  if (*target == value) return;
  target->assign(value.data(), value.size());
  if (slot == TrackMetaSlot::Title && !value.empty()) {
    music_queue_cleared() = false;
  }
  const auto &ms = media_state();
  if (!ms.is_local) return;
  if (!value.empty() && rs.nav.display_power_state == 0 && rs.nav.gui_page == PageId::MUSIC &&
      this->local_album_art_w() == 0 && !ms.art_url.empty() &&
      ms.art_url != rs.music.loaded_art_url) {
    this->fetch_remote_art_debounced();
  }
  if (rs.nav.gui_page == PageId::MUSIC) {
    this->schedule_throttled_disp_update();
  } else if (slot != TrackMetaSlot::Album && rs.nav.display_power_state == 0 &&
             !rs.voice.active && rs.nav.gui_page == PageId::HOME && rs.nav.home_subpage == 0) {
    const bool allow_band = (slot == TrackMetaSlot::Artist) || !value.empty();
    if (!allow_band || !ui_bridge().schedule_home_activity_band(true, true)) {
      this->schedule_throttled_disp_update();
    }
  }
}

// ==============================================================================
// Wake Word & Voice Assistant Event Handlers
// ==============================================================================

void LatterRuntime::on_mww_detected_sv_(std::string_view wake_word) noexcept {
  auto &rs = runtime_state();
  rs.voice.last_detected_wake_word.assign(wake_word.data(), wake_word.size());
  ESP_LOGI("mww", "On-board wake word detected: %s", rs.voice.last_detected_wake_word.c_str());

  this->mww_start_guard_.clear();
  ui_bridge().cancel_ambient_weather_step();
  this->cancel_va_subflows_();
  const uint32_t now_ms = ::esphome::millis();
  const bool ww_audio =
      this->va_.is_ww_audio_active_fn != nullptr && this->va_.is_ww_audio_active_fn(this->va_.ctx);
  if (ww_audio) {
    log_audio_profile("WW_VERIFY_START", rs.voice.last_detected_wake_word.c_str());
    begin_va_wake_word_verify_state(now_ms);
    this->apply_power_policy();
    if (this->va_.start_fn != nullptr) {
      this->va_.start_fn(this->va_.ctx, &rs.voice.last_detected_wake_word);
    }
    return;
  }
  const bool wake = begin_va_session_state(now_ms, this->panel_is_on(), false);
  this->apply_power_policy();
  this->va_restore_pending_ = false;
  if (wake) this->wake_to_active();
  if (should_pause_music_for_va(this->is_local_mp_playing())) {
    this->begin_pause_music_then_(AudioHwCont::StartVaWakeWord, now_ms);
  } else {
    this->start_sync_audio_hw_(kHwHintCaptureMute, AudioHwCont::StartVaWakeWord);
  }
}

void LatterRuntime::on_va_client_connected() noexcept {
  this->apply_wake_word_sensitivities();
  this->sync_audio_hw(kHwHintNone);
}

void LatterRuntime::on_va_client_disconnected() noexcept {
  this->apply_wake_word_sensitivities();
  const auto &v = runtime_state().voice;
  if (v.active || v.wake_word_verifying || v.tts_received || is_any_dictation_or_ptt_active()) {
    this->cancel_va();
    return;
  }
  this->sync_audio_hw(kHwHintNone);
}

void LatterRuntime::on_va_wake_word_detected() noexcept {
  auto &rs = runtime_state();
  if (!rs.voice.wake_word_verifying) return;
  log_audio_profile("VA_WW_VERIFIED");
  const bool wake = begin_va_session_state(::esphome::millis(), this->panel_is_on(), true);
  rs.voice.status_text = "Listening...";
  this->apply_power_policy();
  this->va_restore_pending_ = false;
  if (wake) this->wake_to_active();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::on_va_wake_word_rejected() noexcept {
  ESP_LOGI("va", "Wake word rejected by Home Assistant — staying silent");
  log_audio_profile("VA_WW_REJECTED");
  finish_va_wake_word_rejected_state();
  this->apply_power_policy();
  this->sync_audio_hw(kHwHintNone);
}

void LatterRuntime::on_va_listening() noexcept {
  this->cancel_va_subflows_();
  auto &rs = runtime_state();
  rs.voice.wake_word_verifying = false;
  if (rs.showcase.va_stage != 0U || rs.showcase.reel_active) {
    rs.showcase.va_stage = 0U;
    rs.showcase.reel_active = false;
  }
  log_audio_profile("VA_LISTEN_START");
  ui_bridge().trim_psram_for_va_session();
  this->apply_power_policy();
  if (!is_any_dictation_or_ptt_active()) {
    if (!rs.voice.active) {
      rs.voice.return_page = rs.nav.gui_page;
      rs.voice.active = true;
    }
  }
  const uint32_t now_ms = ::esphome::millis();
  if (should_pause_music_for_va(this->is_local_mp_playing())) {
    this->listening_after_pause_pending_ = true;
    this->begin_pause_music_then_(AudioHwCont::None, now_ms);
    return;
  }
  this->finish_va_listening_after_pause_();
}

void LatterRuntime::finish_va_listening_after_pause_() noexcept {
  this->listening_after_pause_pending_ = false;
  const uint32_t now_ms = ::esphome::millis();
  audio_arbitrator().cancel_media_idle_debounce();
  display_lifecycle().disarm_idle();
  const bool mic_muted =
      this->mic_resampled_.get_mute_fn != nullptr &&
      this->mic_resampled_.get_mute_fn(this->mic_resampled_.ctx);
  if (mic_muted ||
      spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Announcement)]) ||
      spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Sound)]) ||
      spk_unplayed_(this->phys_spk_)) {
    audio_arbitrator().arm_echo_gate(now_ms, this->announcement_buffer_s_ * 1000U + 500U);
  }
  this->sync_audio_hw(kHwHintCaptureMute);
  if (!this->is_mww_running()) {
    hal::hal_audio_codec().latch_adc_csm();
  }
  auto &rs = runtime_state();
  rs.voice.was_cancelled = false;
  rs.voice.vad_active = false;
  rs.voice.tts_received = false;
  const auto dict = handle_va_listening_dictation_ui(now_ms);
  if (dict.handled) {
    if (dict.sync_camera) this->sync_camera_stream();
    ui_bridge().schedule_disp_update();
    return;
  }
  audio_session().note_va_phase(AudioSessionPhase::VaListening);
  this->va_restore_pending_ = false;
  const bool wake_scr = persisted_prefs().wake_screen_on_assist;
  const bool panel_on = this->panel_is_on();
  va_display_restore().capture(rs.nav.display_power_state, panel_on, now_ms, false);
  if ((rs.nav.display_power_state != 0 || !panel_on) && wake_scr) {
    note_wake_reason(WakeReason::VOICE);
    this->wake_to_active();
  }
  rs.voice.status_text = "Listening...";
  ESP_LOGD("va", "Status: Listening...");
  if (rs.nav.display_power_state == 0 || wake_scr) {
    ui_bridge().schedule_disp_update();
  }
}

void LatterRuntime::on_va_vad_changed(bool vad_start) noexcept {
  display_lifecycle().disarm_idle();
  log_audio_profile(vad_start ? "VA_VAD_START" : "VA_VAD_END");
  (void)handle_va_vad_dictation_ui(vad_start, ::esphome::millis());
  ESP_LOGD("va", "%s", vad_start ? "Status: Listening (VAD active)..." : "Status: Thinking...");
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::on_va_stt_end_sv_(std::string_view stt_text) noexcept {
  display_lifecycle().disarm_idle();
  const uint32_t now_stt_ms = ::esphome::millis();
  const std::string stt_s(stt_text);
  log_audio_profile("VA_STT_END", stt_s.c_str());
  const auto dict = handle_va_stt_end_dictation(stt_text, now_stt_ms);
  if (dict.handled) {
    this->abort_va();
    if (dict.sync_camera) this->sync_camera_stream();
    this->sync_audio_hw(kHwHintNone);
    this->apply_power_policy();
    ui_bridge().schedule_disp_update();
    return;
  }
  auto &rs = runtime_state();
  rs.voice.status_text = "Thinking...";
  if (match_local_media_voice_cmd(stt_text) == LocalVoiceMediaCmd::PauseOrStop) {
    rs.voice.resume_music_after = false;
    audio_session().set_paused_for_va(false, now_stt_ms);
    ESP_LOGD("va", "Stop/Pause media intent detected: clearing va_resume_music_after");
  }
  this->sync_audio_hw(kHwHintForceSpeaker | kHwHintVoiceVol | kHwHintDmaMute);
  ESP_LOGD("va", "STT End (hidden): %s", stt_s.c_str());
}

void LatterRuntime::on_va_intent_progress_sv_(std::string_view text) noexcept {
  if (text.empty()) return;
  if (is_any_dictation_or_ptt_active()) {
    auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
    if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdStop, true);
    return;
  }
  this->begin_va_tts_response_();
}

void LatterRuntime::on_va_tts_start() noexcept {
  if (is_any_dictation_or_ptt_active()) return;
  log_audio_profile("VA_TTS_START");
  this->begin_va_tts_response_();
}

void LatterRuntime::on_va_tts_end_sv_(std::string_view url) noexcept {
  if (is_any_dictation_or_ptt_active()) {
    auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
    if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdStop, true);
    return;
  }
  ESP_LOGD("va", "TTS URL ready: %.*s", static_cast<int>(url.size()), url.data());
  this->begin_va_tts_response_();
}

void LatterRuntime::on_va_error_sv_(std::string_view code, std::string_view message) noexcept {
  this->va_drain_stage_ = VaDrainStage::Idle;
  if (this->audio_hw_cont_ == AudioHwCont::FinishBeginVaTts ||
      this->audio_hw_cont_ == AudioHwCont::FinishAnnouncement) {
    this->audio_hw_cont_ = AudioHwCont::None;
  }
  const uint32_t now_ms = ::esphome::millis();
  const auto &v = runtime_state().voice;
  if (v.wake_word_verifying && !v.active && !is_any_dictation_or_ptt_active()) {
    ESP_LOGW("va", "Wake word verification failed (%.*s): %.*s",
             static_cast<int>(code.size()), code.data(),
             static_cast<int>(message.size()), message.data());
    const std::string code_s(code);
    log_audio_profile("VA_WW_VERIFY_ERR", code_s.c_str());
    this->abort_va();
    finish_va_wake_word_rejected_state();
    this->sync_audio_hw(kHwHintNone);
    this->apply_power_policy();
    return;
  }
  if (is_any_dictation_or_ptt_active()) {
    this->abort_va();
    const auto err_out = handle_va_error_state(now_ms);
    if (err_out.sync_camera) {
      ESP_LOGW("va", "Intercom turn error: %.*s - %.*s",
               static_cast<int>(code.size()), code.data(),
               static_cast<int>(message.size()), message.data());
      this->sync_camera_stream();
    }
    this->sync_audio_hw(kHwHintNone);
    this->apply_power_policy();
    ui_bridge().schedule_disp_update();
    return;
  }
  if (this->is_local_mp_announcing() && !cam_call_active() && !cam_listen_active()) {
    auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
    if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdStop, true);
    auto &ann = this->mixers_[static_cast<size_t>(MixerSlot::Announcement)];
    if (ann.stop_fn != nullptr) ann.stop_fn(ann.ctx);
  }
  this->abort_va();
  (void)handle_va_error_state(now_ms);
  this->sync_audio_hw(kHwHintNone);
  this->apply_power_policy();
  ESP_LOGE("va", "Error: %.*s - %.*s",
           static_cast<int>(code.size()), code.data(),
           static_cast<int>(message.size()), message.data());
  this->resume_music_after_va();
  ui_bridge().schedule_disp_update();
  this->arm_va_restore_display_(now_ms);
}

void LatterRuntime::on_va_timer_started(const std::string &id, const std::string &name,
                                        uint32_t total_sec, uint32_t left_sec,
                                        bool is_active) noexcept {
  ESP_LOGI("va_timer", "Timer started via Assist: %s (%lu sec)", name.c_str(),
           static_cast<unsigned long>(total_sec));
  timer_alarm_controller().on_va_timer_started(
      id, name, static_cast<int>(total_sec), static_cast<int>(left_sec), is_active,
      ::esphome::millis());
}

void LatterRuntime::on_va_timer_updated(const std::string &id, const std::string &name,
                                        uint32_t total_sec, uint32_t left_sec,
                                        bool is_active) noexcept {
  ESP_LOGD("va_timer", "Timer updated via Assist: %s (left: %lu sec, active: %d)", name.c_str(),
           static_cast<unsigned long>(left_sec), is_active ? 1 : 0);
  timer_alarm_controller().on_va_timer_updated(
      id, name, static_cast<int>(total_sec), static_cast<int>(left_sec), is_active,
      ::esphome::millis());
}

void LatterRuntime::on_va_timer_cancelled(const std::string &id,
                                          const std::string &name) noexcept {
  ESP_LOGI("va_timer", "Timer cancelled via Assist: %s", name.c_str());
  timer_alarm_controller().on_va_timer_cancelled(id, name, ::esphome::millis());
}

void LatterRuntime::on_va_timer_finished(const std::string &id,
                                         const std::string &name) noexcept {
  ESP_LOGD("va_timer", "Timer finished via Assist (pre-filter): %s", name.c_str());
  timer_alarm_controller().on_va_timer_finished(id, name, ::esphome::millis());
}

void LatterRuntime::on_va_end() noexcept {
  // Never let HA's VOICE_ASSISTANT_RUN_END acknowledgement clobber an active CancelWaitIdle
  // flow (which owns restoring paused music and clearing resume_music_after).
  if (this->va_lifecycle_stage_ == VaLifecycleStage::CancelWaitIdle) {
    return;
  }
  this->va_lifecycle_stage_ = VaLifecycleStage::VaEndWaitStop;
  this->va_lifecycle_stage_ms_ = ::esphome::millis();
  this->step_va_flow_fsm_(this->va_lifecycle_stage_ms_);
}

// ==============================================================================
// ILatterRuntime Live Queries
// ==============================================================================

std::string LatterRuntime::fw_latest_version() const {
  return (this->fw_upd_.latest_ver_fn != nullptr) ? this->fw_upd_.latest_ver_fn(this->fw_upd_.ctx)
                                                  : std::string{};
}

std::string LatterRuntime::fw_release_summary() const {
  return (this->fw_upd_.summary_fn != nullptr) ? this->fw_upd_.summary_fn(this->fw_upd_.ctx)
                                               : std::string{};
}

RuntimeTimeSnapshot LatterRuntime::current_time() const noexcept {
  if (this->ha_time_.now_fn != nullptr) {
    const auto t = this->ha_time_.now_fn(this->ha_time_.ctx);
    if (t.valid) return t;
  }
  if (this->sntp_time_.now_fn != nullptr) {
    return this->sntp_time_.now_fn(this->sntp_time_.ctx);
  }
  return RuntimeTimeSnapshot{};
}

bool LatterRuntime::panel_is_on() const noexcept {
  return this->light_.is_on_fn != nullptr && this->light_.is_on_fn(this->light_.ctx);
}

float LatterRuntime::panel_brightness() const noexcept {
  return (this->light_.brightness_fn != nullptr) ? this->light_.brightness_fn(this->light_.ctx)
                                                 : 0.8f;
}

bool LatterRuntime::wifi_connected() const noexcept {
#ifdef USE_WIFI
  return ::esphome::wifi::global_wifi_component != nullptr &&
         ::esphome::wifi::global_wifi_component->is_connected();
#else
  return link_state().ha_connected;
#endif
}

float LatterRuntime::wifi_rssi() const noexcept {
  return (this->wifi_signal_.state_fn != nullptr) ? this->wifi_signal_.state_fn(this->wifi_signal_.ctx)
                                                  : NAN;
}

std::string_view LatterRuntime::wifi_ip_addr() const noexcept {
  return (this->wifi_ip_.state_fn != nullptr) ? this->wifi_ip_.state_fn(this->wifi_ip_.ctx)
                                              : std::string_view{};
}

bool LatterRuntime::ble_active() const noexcept { return this->ble_.is_active(); }

bool LatterRuntime::api_connected_with_state_sub() const noexcept {
#ifdef USE_API
  return ::esphome::api::global_api_server != nullptr &&
         ::esphome::api::global_api_server->is_connected_with_state_subscription();
#else
  return false;
#endif
}

bool LatterRuntime::va_has_api_connection() const noexcept {
  return this->va_.has_api_conn_fn != nullptr && this->va_.has_api_conn_fn(this->va_.ctx);
}

bool LatterRuntime::is_mww_running() const noexcept {
  return this->mww_.is_running_fn != nullptr && this->mww_.is_running_fn(this->mww_.ctx);
}

bool LatterRuntime::is_va_running() const noexcept {
  return this->va_.is_running_fn != nullptr && this->va_.is_running_fn(this->va_.ctx);
}

bool LatterRuntime::is_local_mp_playing() const noexcept {
  const auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
  return mp.state_fn != nullptr && mp.state_fn(mp.ctx) == kMpPlaying;
}

bool LatterRuntime::is_local_mp_paused() const noexcept {
  const auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
  return mp.state_fn != nullptr && mp.state_fn(mp.ctx) == kMpPaused;
}

bool LatterRuntime::is_local_mp_announcing() const noexcept {
  const auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
  return mp.state_fn != nullptr && mp.state_fn(mp.ctx) == kMpAnnouncing;
}

bool LatterRuntime::is_local_mp_not_idle() const noexcept {
  const auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
  return mp.state_fn != nullptr && mp.state_fn(mp.ctx) != kMpIdle;
}

float LatterRuntime::local_mp_volume() const noexcept {
  const auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
  return (mp.volume_fn != nullptr) ? mp.volume_fn(mp.ctx) : NAN;
}

bool LatterRuntime::is_speaker_enabled() const noexcept {
  return this->spk_en_.state_fn != nullptr && this->spk_en_.state_fn(this->spk_en_.ctx);
}

bool LatterRuntime::is_speaker_busy() const noexcept {
  const auto &ss = this->media_players_[static_cast<size_t>(MediaPlayerSlot::SendspinGroup)];
  const bool ss_play = ss.state_fn != nullptr && ss.state_fn(ss.ctx) == kMpPlaying;
  return this->is_local_mp_playing() || this->is_local_mp_announcing() || ss_play ||
         spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Media)]) ||
         spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Announcement)]) ||
         spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Sound)]) ||
         spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Intercom)]) ||
         intercom_audio_client().is_running();
}

bool LatterRuntime::is_tts_active() const noexcept {
  return this->is_local_mp_announcing() ||
         spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Announcement)]);
}

bool LatterRuntime::is_announcement_running() const noexcept {
  return spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Announcement)]);
}

bool LatterRuntime::is_audio_busy_for_pm() const noexcept {
  return this->is_speaker_enabled() || this->is_mww_running() || this->is_announcement_running() ||
         audio_arbitrator().has_pending_work() ||
         (this->audio_hw_stage_ != AudioHwStage::Idle) ||
         (this->va_drain_stage_ != VaDrainStage::Idle) ||
         this->has_active_va_flow_() ||
         (this->sound_stage_ != SoundStage::Idle) ||
         this->is_local_mp_playing() || this->is_local_mp_announcing() ||
         intercom_call_busy() || intercom_audio_client().is_running();
}

bool LatterRuntime::is_resume_music_running() const noexcept { return this->resume_music_active_; }

std::string LatterRuntime::primary_wake_word() const {
  return (this->mww_.primary_name_fn != nullptr) ? this->mww_.primary_name_fn(this->mww_.ctx)
                                                 : std::string("None");
}

bool LatterRuntime::read_local_album_art(const uint16_t *&data, int &w, int &h) const noexcept {
  if (this->local_art_.read_fn == nullptr) {
    data = nullptr;
    w = 0;
    h = 0;
    return false;
  }
  return this->local_art_.read_fn(this->local_art_.ctx, data, w, h);
}

int LatterRuntime::local_album_art_w() const noexcept {
  const uint16_t *d = nullptr;
  int w = 0, h = 0;
  return this->read_local_album_art(d, w, h) ? w : 0;
}

bool LatterRuntime::home_wallpaper_loaded() const noexcept {
  const auto &a = this->online_imgs_[static_cast<size_t>(OnlineImgSlot::HomeWallpaper)];
  return a.width_fn != nullptr && a.width_fn(a.ctx) > 0;
}

bool LatterRuntime::screensaver_photo_loaded() const noexcept {
  const auto &a = this->online_imgs_[static_cast<size_t>(OnlineImgSlot::ScreensaverPhoto)];
  return a.width_fn != nullptr && a.width_fn(a.ctx) > 0;
}

bool LatterRuntime::camera_snapshot_loaded() const noexcept {
  const auto &a = this->online_imgs_[static_cast<size_t>(OnlineImgSlot::CameraSnapshot)];
  return a.width_fn != nullptr && a.width_fn(a.ctx) > 0;
}

void LatterRuntime::fill_audio_hw_snapshot(AudioHwSnapshot &hw) const noexcept {
  hw.va_running = this->is_va_running();
  hw.mww_running = this->is_mww_running();
  hw.mp_playing = this->is_local_mp_playing();
  hw.mp_announcing = this->is_local_mp_announcing();
  const auto &ss = this->media_players_[static_cast<size_t>(MediaPlayerSlot::SendspinGroup)];
  hw.sendspin_playing = ss.state_fn != nullptr && ss.state_fn(ss.ctx) == kMpPlaying;
  hw.media_mix_running = spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Media)]);
  hw.ann_mix_running =
      spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Announcement)]);
  hw.snd_mix_running = spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Sound)]);
  hw.intercom_mix_running =
      spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Intercom)]) ||
      intercom_audio_client().is_running();
  const auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
  hw.sound_player_playing = sp.state_fn != nullptr && sp.state_fn(sp.ctx) == kMpPlaying;
  hw.phys_spk_running =
      this->phys_spk_.is_stopped_fn != nullptr && !this->phys_spk_.is_stopped_fn(this->phys_spk_.ctx);
  hw.phys_spk_buffered =
      (this->phys_spk_.has_buffered_fn != nullptr &&
       this->phys_spk_.has_buffered_fn(this->phys_spk_.ctx)) ||
      (hw.phys_spk_running &&
       !(this->phys_spk_.is_played_out_fn != nullptr &&
         this->phys_spk_.is_played_out_fn(this->phys_spk_.ctx)));
  const bool mic1 = this->mic_resampled_.is_stopped_fn != nullptr &&
                    !this->mic_resampled_.is_stopped_fn(this->mic_resampled_.ctx);
  const bool mic2 =
      this->mic_i2s_.is_stopped_fn != nullptr && !this->mic_i2s_.is_stopped_fn(this->mic_i2s_.ctx);
  hw.mic_running = mic1 || mic2;
  hw.speaker_enabled = this->is_speaker_enabled();
  hw.wifi_connected = this->wifi_connected();
}

// ==============================================================================
// Display, Power, Sleep & Device Lifecycle
// ==============================================================================

void LatterRuntime::panel_prepare_power_down_(bool update_lifecycle, bool wait_dcs_sleep) noexcept {
  auto &rs = runtime_state();
  if (update_lifecycle) {
    display_lifecycle().on_enter_standby_off(
        ::esphome::millis(), rs.nav.display_power_state, rs.nav.sleep_start_time,
        rs.nav.standby_entered_ms);
  } else {
    disp_poller_held() = true;
  }
  if (this->disp_.sync_poller_fn != nullptr) this->disp_.sync_poller_fn(this->disp_.ctx, true);
  if (this->disp_.cut_off_fn != nullptr) this->disp_.cut_off_fn(this->disp_.ctx, wait_dcs_sleep);
  if (this->light_.turn_off_fn != nullptr) this->light_.turn_off_fn(this->light_.ctx);
}

void LatterRuntime::wake_to_active() noexcept {
  auto &rs = runtime_state();
  auto &ui = ui_bridge();
  const uint32_t wake_now_ms = ::esphome::millis();
  const uint32_t prev_user_act_ms =
      latest_monotonic_ts(last_screen_wake_ms(), ui.last_touch_ms(), wake_now_ms);
  const uint32_t rth_ms = return_to_home_timeout_ms(persisted_prefs());
  const bool media_playing_wake =
      this->is_local_mp_playing() || (media_state().state == "playing");
  const bool cam_busy_wake = intercom_call_busy();
  if (rth_ms > 0U && prev_user_act_ms != 0U &&
      (monotonic_elapsed_ms(wake_now_ms, prev_user_act_ms) >= rth_ms) &&
      should_return_to_home_on_idle(rs, persisted_prefs(), media_playing_wake, cam_busy_wake)) {
    ui.navigate_home(wake_now_ms);
  }
  if (rs.nav.display_power_state != 0 || !this->panel_is_on()) {
    record_screen_wake();
  }
  this->release_screensaver_photo_art();
  ui.release_screensaver_heavy_buffers();
  display_lifecycle().on_wake_active(
      wake_now_ms, rs.nav.display_power_state, rs.nav.sleep_start_time, rs.nav.standby_entered_ms,
      persisted_prefs().wake_greeting && !persisted_prefs().bedtime_active,
      rs.nav.wake_greeting_pending);
  raise_to_wake().reset();
  if (this->disp_.sync_poller_fn != nullptr) this->disp_.sync_poller_fn(this->disp_.ctx, true);
  this->ensure_ui_anim_poller();

  // Pixel wake runs BEFORE radio/IMU I2C work in apply_power_policy so Frame #1 lights up immediately.
  this->sync_display_brightness(false);
  ui.schedule_disp_update();
  this->apply_power_policy();

  this->sync_audio_hw(kHwHintNone);
  const auto &ms = media_state();
  const std::string &art_u = ms.art_url;
  if (rs.nav.gui_page == PageId::MUSIC &&
      (!ms.is_local || this->local_album_art_w() == 0) &&
      !art_u.empty() && art_u != rs.music.loaded_art_url) {
    this->fetch_remote_art_debounced();
  }
  if (rs.nav.gui_page == PageId::MUSIC && !ms.title.empty() &&
      !is_speech_media_type(ms.media_type) &&
      (rs.music.view == MusicView::LYRICS ||
       (rs.music.view == MusicView::NOW_PLAYING && rs.music.lyrics_auto_managed &&
        rs.music.lyrics_auto_fallback))) {
    const std::string cur_key = build_music_track_key(ms.title, ms.artist);
    if (!cur_key.empty() && rs.music.lyrics.track_key != cur_key) {
      if (rs.music.view == MusicView::LYRICS) {
        rs.music.lyrics.track_key = cur_key;
        rs.music.lyrics.lines.clear();
        rs.music.lyrics.active_line_idx = -1;
      }
      emit_music_lyrics_fetch(cur_key, "", wake_now_ms);
    }
  }
  const std::string &wp_u = area_ctx_state().wallpaper_url;
  if (!wp_u.empty() && !is_day_night_sky_wallpaper_url(wp_u) &&
      wp_u != rs.music.loaded_wallpaper_url) {
    this->fetch_wallpaper_debounced();
  }
  if (is_camera_view_active(rs) || (rs.alert.active && rs.cameras.doorbell_live_popup_active)) {
    if (is_camera_view_active(rs)) {
      const uint32_t cam_wake_ms = ::esphome::millis();
      rs.cameras.hud_timer = cam_wake_ms;
      rs.cameras.carousel_last_advance_ms = cam_wake_ms;
    }
    this->sync_camera_stream();
    if (is_camera_view_active(rs) &&
        (persisted_prefs().camera_stream_mode == 2U || cameras_state().camera_stream_url.empty())) {
      this->fetch_on_demand_camera();
    }
  } else {
    video_client().stop();
    this->release_hidden_camera();
  }
}

void LatterRuntime::turn_screen_off() noexcept {
  auto &rs = runtime_state();
  auto &ui = ui_bridge();
  const uint32_t now_off_ms = ::esphome::millis();
  this->va_restore_pending_ = false;
  reset_transient_display_ui_state(rs);
  ui.scrub_security_modals(false);
  ui.teardown_active_app_for_sleep();
  rs.nav.ambient_bri_override_pct = -1;
  rs.nav.bench_raw_bri = -1;
  rs.nav.last_applied_bench_raw_bri = -1;
  rs.nav.ambient_bri_ramp_pending = false;

  ui.mark_dirty_full();
  this->panel_prepare_power_down_(true, false);
  this->publish_display_state();

  if (intercom_call_busy()) {
    intercom_session().stop_call_with_hw(now_off_ms);
  }
  video_client().stop();
  ui.release_screensaver_heavy_buffers();
  ui.evict_heavy_psram_caches();
  ui.art_canvas_trim_to_one();
  this->stop_and_release_all_fetchers(true);
  this->sync_audio_hw(kHwHintNone);
  this->apply_power_policy();
}

void LatterRuntime::enter_screensaver(bool manual, bool refresh_only) noexcept {
  auto &rs = runtime_state();
  auto &ui = ui_bridge();
  const uint32_t now_ss_ms = ::esphome::millis();
  const auto &prefs = persisted_prefs();
  const bool eff_manual_ss = !refresh_only ? manual : display_lifecycle().manual_screensaver;
  const std::string_view ss_style =
      effective_screensaver_style_cstr(prefs, rs, now_ss_ms, eff_manual_ss);
  if (!refresh_only) {
    this->va_restore_pending_ = false;
    reset_transient_display_ui_state(rs);
    ui.scrub_security_modals(false);
    const bool sc_ss_override =
        rs.showcase.is_active(now_ss_ms) && rs.showcase.screensaver_style_override >= 0;
    const auto trig = sc_ss_override
                          ? StandbyTrigger::Showcase
                          : (manual ? StandbyTrigger::Manual : StandbyTrigger::Idle);
    const auto plan = plan_standby_transition(
        trig, LATTER_IS_STATIONARY != 0, rs.hw_usb_connected, prefs.screensaver_mode,
        prefs.bedtime_active, pref_bedtime_display_cstr(prefs), ss_style);
    if (plan.outcome == StandbyOutcome::TurnScreenOff) {
      this->turn_screen_off();
      return;
    }
    if (plan.outcome == StandbyOutcome::KeepCurrent) return;
    if (ui.active_app_keeps_awake() || ui.active_app_needs_audio_path()) {
      ui.teardown_active_app_for_sleep();
      this->sync_audio_hw(kHwHintNone);
    }
    if (intercom_call_busy()) {
      intercom_session().stop_call_with_hw(now_ss_ms);
    }
    video_client().stop();
    ui.release_camera_snapshot_art();
    rs.alert.loaded_camera_url.clear();
    rs.cameras.loaded_snapshot_entity.clear();
    rs.cameras.loaded_snapshot_is_grid = false;
    if (plan.clear_non_photo_art) {
      this->release_screensaver_photo_art();
    }
    display_lifecycle().on_enter_screensaver(
        now_ss_ms, rs.nav.display_power_state, rs.nav.sleep_start_time, rs.nav.standby_entered_ms,
        manual || sc_ss_override);
    if (this->disp_.sync_poller_fn != nullptr) this->disp_.sync_poller_fn(this->disp_.ctx, true);
    ui.record_ambient_frame_ms(now_ss_ms);
    this->apply_power_policy();
  } else {
    if (ss_style != "Photo Frame") {
      this->release_screensaver_photo_art();
    }
    if (!is_screensaver_camera_active(rs, prefs, cameras_state(), now_ss_ms)) {
      video_client().stop();
      this->release_hidden_camera();
    }
    this->apply_power_policy();
  }

  const auto &ac_ss = area_ctx_state();
  const auto &cs_ss = cameras_state();
  if (is_screensaver_camera_active(rs, prefs, cs_ss, now_ss_ms)) {
    if (screensaver_camera_uses_snapshots(rs, prefs, cs_ss)) {
      video_client().stop();
      rs.cameras.loaded_snapshot_entity.clear();
      rs.cameras.loaded_snapshot_is_grid = false;
      this->fetch_on_demand_camera();
    } else {
      this->sync_camera_stream();
    }
  }
  const bool ss_has_art = ui.has_screensaver_photo_frame_art(
      this->screensaver_photo_loaded(), this->home_wallpaper_loaded());
  const bool defer_photo_frame =
      (ss_style == "Photo Frame") && !ac_ss.screensaver_photo_url.empty() && !ss_has_art;
  rs.music.screensaver_photo_failed = false;
  if (defer_photo_frame) {
    this->publish_display_state();
    this->fetch_screensaver_photo_now();
  } else {
    this->sync_display_brightness(false);
    if (ss_style == "Photo Frame" && !ac_ss.screensaver_photo_url.empty()) {
      this->fetch_screensaver_photo_now();
    }
    ui.schedule_disp_update();
  }
}

void LatterRuntime::apply_power_policy() noexcept {
  const uint32_t now_p = ::esphome::millis();
  const auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  auto &link = link_state();
  auto &ui = ui_bridge();

#ifdef USE_WIFI
  auto *const wifi_ptr = ::esphome::wifi::global_wifi_component;
  const bool wifi_up = (wifi_ptr != nullptr) && wifi_ptr->is_connected();
#else
  struct NoWifiCtrl {};
  NoWifiCtrl no_wifi{};
  auto *const wifi_ptr = &no_wifi;
  const bool wifi_up = false;
#endif
  if (wifi_up != link.wifi_connected) {
    link.wifi_connected = wifi_up;
    if (wifi_up) {
      link.last_wifi_connect_ms = (now_p == 0U) ? 1U : now_p;
      boot_timing_note(BootMilestone::WIFI_UP, now_p);
    } else {
#if defined(CONFIG_PM_ENABLE) && defined(CONFIG_FREERTOS_USE_TICKLESS_IDLE)
      weak_link_note_disconnect(now_p);
#endif
    }
  }
  const bool api_connected = this->api_connected_with_state_sub();
  auto &hs = hello_sync_state();
  const uint32_t ble_settle_stagger_ms = (!LATTER_CHIP_P4) ? kBleColdBootStaggerMs : 0U;
  if (hs.post_hello_settled && hs.post_hello_settled_ms != 0U &&
      monotonic_elapsed_ms(now_p, hs.post_hello_settled_ms) >=
          std::max<uint32_t>(kHaPostHelloSettleHoldMs, ble_settle_stagger_ms)) {
    hs.post_hello_settled_ms = 0U;
  }
  if (!hs.in_flight && hs.last_sent_ms != 0U &&
      monotonic_elapsed_ms(now_p, hs.last_sent_ms) >= kBeaconPostHelloSettleMs) {
    hs.last_sent_ms = 0U;
  }
  const bool hello_sync_active =
      wifi_up && hello_sync_in_progress(hs.in_flight, hs.started_ms, now_p);
  const bool ha_link_settling = ha_link_settling_active(
      wifi_up, rs.nav.ota_in_progress, api_connected, link.last_wifi_connect_ms,
      link.last_ha_connect_ms, link.last_ha_disconnect_ms, now_p, hs.post_hello_settled,
      hs.post_hello_settled_ms);
  const bool ota_hs_wake = ota_handshake_wake().active(now_p);
  const bool ble_link_yield = ota_hs_wake || beacon_yield_for_ha_sync(
      wifi_up, api_connected, link.ha_connected, link.last_wifi_connect_ms,
      link.last_ha_disconnect_ms, hs.in_flight, hs.started_ms, hs.last_sent_ms, now_p,
      hs.post_hello_settled, hs.post_hello_settled_ms, ble_settle_stagger_ms);
#if defined(CONFIG_PM_ENABLE) && defined(CONFIG_FREERTOS_USE_TICKLESS_IDLE)
  const bool weak_link = wifi_up && weak_link_update(now_p, link.last_wifi_connect_ms);
#else
  const bool weak_link = false;
#endif

  const bool sc_active_p = rs.showcase.is_active(now_p);
  const bool va_running = this->is_va_running();
  const bool va_radio_priority =
      radio_boost_active(now_p) || rs.voice.active || rs.voice.wake_word_verifying ||
      va_running || rs.voice.tts_received || intercom_call_busy();
  const bool high_tput_needed =
      ota_hs_wake || rs.hw_usb_connected || sc_active_p || va_radio_priority ||
      ha_link_settling || hello_sync_active || weak_link || (rs.nav.display_power_state == 0) ||
      this->is_announcement_running() || this->is_local_mp_playing() ||
      this->is_local_mp_announcing() || intercom_call_busy();

  const bool ble_sw = (this->ble_.ctx != nullptr) && prefs.ble_beacon_enabled;
  evaluate_radio_policy(
      &this->ble_, wifi_ptr, wifi_up, ble_sw,
      beacon_mode_index(pref_ble_beacon_mode_cstr(prefs)), rs.hw_usb_connected,
      rs.nav.is_hibernating || rs.nav.is_restarting, rs.nav.ota_in_progress || ota_hs_wake,
      rs.nav.display_power_state, high_tput_needed, now_p, link.ha_connected, va_radio_priority,
      ble_link_yield, weak_link);
  if (this->ble_.ctx != nullptr) {
    const bool ble_on = this->ble_.is_active();
    if (ble_on) {
      boot_timing_note(BootMilestone::BLE_STARTED, now_p);
    }
    const int8_t cur_ble_active = ble_beacon_logically_active(ble_on) ? 1 : 0;
    if (this->prev_ble_active_ != cur_ble_active && link.ha_rpc_ready() && !ota_hs_wake) {
      this->prev_ble_active_ = cur_ble_active;
      this->publish_device_telemetry();
    }
  }

  // IMU mode via pluggable IImuDriver
#if LATTER_HAS_IMU
  if (!rs.nav.is_hibernating && !rs.nav.is_restarting && !rs.nav.ota_in_progress &&
      (now_p > 6000U)) {
    const std::string_view pw_mode = pref_pickup_to_wake_cstr(prefs);
    const bool pw_allowed =
        (pw_mode == "Always On") || (pw_mode == "Docked Only" && rs.hw_usb_connected);
    ImuPowerMode want_imu = ImuPowerMode::Off;
    if (rs.nav.display_power_state != 0) {
      want_imu = !pw_allowed
                     ? ImuPowerMode::Off
                     : (imu_wom_qualifying(now_p) ? ImuPowerMode::AccelOnly
                                                  : ImuPowerMode::WakeOnMotion);
    } else {
      const bool need_gyro = ui.active_app_needs_imu_gyro();
      const bool need_accel =
          pw_allowed ||
          (rs.nav.gui_page == PageId::HOME && rs.nav.home_subpage == 0) ||
          (rs.nav.gui_page == PageId::WEATHER) ||
          is_camera_view_active(rs) ||
          (rs.nav.gui_page == PageId::TOOLS &&
           (rs.nav.tools_subpage == ToolsSubpage::DICE ||
            rs.nav.tools_subpage == ToolsSubpage::LEVEL ||
            rs.nav.tools_subpage == ToolsSubpage::COIN_FLIP));
      want_imu = need_gyro ? ImuPowerMode::AccelAndGyro
                           : (need_accel ? ImuPowerMode::AccelOnly : ImuPowerMode::Off);
    }
    hal::hal_imu().set_power_mode(want_imu, now_p, this->is_speaker_enabled());
  }
#endif

  // Tick gating: zero fast ticks when screen-off quiet
  const bool sc_silent_alert_p = rs.showcase.has_silent_alert(now_p);
  const bool sc_va_preview_p = rs.showcase.has_va_preview(now_p);
  const bool alerts_pending = rs.timers.running || rs.stopwatch.running ||
                              rs.alarms.find_my_active || rs.alert.active ||
                              rs.alarms.ringing || rs.timers.ringing || sc_silent_alert_p;
  const bool va_ui_busy = rs.voice.active || !rs.voice.status_text.empty() ||
                          rs.voice.tts_received || (va_running && !rs.voice.wake_word_verifying);

  const auto &cs_p = cameras_state();
  const std::string_view eff_ss_style = effective_screensaver_style_cstr(prefs, rs, now_p);
  const bool ss_cam_active = is_screensaver_camera_active(rs, prefs, cs_p, now_p);
  const bool ss_cam_live =
      ss_cam_active && !screensaver_camera_uses_snapshots(rs, prefs, cs_p);
  const bool want_ss_anim =
      (rs.nav.display_power_state == 1) && !eff_ss_style.empty() &&
      (eff_ss_style != "Photo Frame") && !ss_cam_active &&
      (((eff_ss_style != "Clock Face") && (eff_ss_style != "Camera View")) ||
       ui.screensaver_clock_needs_anim_tick(now_p));
  this->ss_anim_on_ = want_ss_anim;
  if (!want_ss_anim && !ss_cam_live && (rs.nav.display_power_state == 1)) {
    ui.sync_disp_poller_for_anim(false);
  }

  if (va_ui_busy || sc_va_preview_p || ss_cam_live) {
    this->ensure_ui_anim_poller();
  } else if (rs.nav.display_power_state != 0) {
    this->set_ui_anim_poller(false);
  } else if (rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active ||
             rs.alert.active || sc_silent_alert_p ||
             ui.active_app_needs_anim(now_p) ||
             (rs.stopwatch.running &&
              ((rs.nav.gui_page == PageId::TIME && rs.nav.time_subpage == 3) ||
               (rs.nav.gui_page == PageId::TOOLS &&
                rs.nav.tools_subpage == ToolsSubpage::STOPWATCH))) ||
             ui.any_dock_or_bounce_anim_active(now_p) || rs.nav.menu_scroll_active) {
    this->ensure_ui_anim_poller();
  }

  const bool static_ss_quiet =
      (rs.nav.display_power_state == 1) && !want_ss_anim && !ss_cam_active && !va_ui_busy &&
      !sc_active_p && !rs.showcase.active && !alerts_pending;
  this->fast_tick_interval_ms_ =
      static_ss_quiet
          ? 1000U
          : ((rs.nav.display_power_state != 2 || va_ui_busy || sc_active_p || rs.showcase.active)
                 ? 250U
                 : (alerts_pending ? 1000U : 0U));

  // Single awake-lock owner: hal::hal_power_sleep().apply(stay_awake, wake_mask) -> pm_apply()
  const bool audio_busy = this->is_audio_busy_for_pm();
  const bool stay_awake =
      ota_hs_wake || ha_link_settling || hello_sync_active || weak_link || sc_active_p ||
      imu_wom_qualifying(now_p) || rs.nav.display_power_state != 2 || rs.hw_usb_connected ||
      rs.nav.is_hibernating || rs.nav.is_restarting || rs.nav.ota_in_progress || audio_busy ||
      va_ui_busy || rs.voice.wake_word_verifying || va_running || rs.voice.tts_received ||
      radio_boost_active(now_p) || ui.active_app_keeps_awake() || rs.alarms.ringing ||
      rs.timers.ringing || rs.alarms.find_my_active || rs.alert.active || cam_call_active() ||
      cam_listen_active() || !video_client().is_quiesced();

  uint32_t wake_mask = pm_wake_bit(PM_WAKE_PWR_KEY) | pm_wake_bit(PM_WAKE_ACTION_BTN);
  const std::string_view tw_mode = pref_tap_to_wake_cstr(prefs);
  if (tw_mode == "Single Tap" || tw_mode == "Double Tap") {
    wake_mask |= pm_wake_bit(PM_WAKE_TOUCH);
  }
#if LATTER_HAS_IMU
  if (imu_wom().armed) wake_mask |= pm_wake_bit(PM_WAKE_IMU);
  hal::hal_power_sleep().note_imu(imu_wom().armed, imu_wom().events);
#endif
#if LATTER_HAS_BATTERY && !LATTER_IS_STATIONARY
  hal_touch_set_sleep_mode(rs.nav.display_power_state == 2 && !rs.hw_usb_connected);
#endif
  hal::hal_power_sleep().apply(stay_awake, wake_mask);
}

void LatterRuntime::sync_display_brightness(bool preview_skip_publish) noexcept {
  auto &rs = runtime_state();
  const bool skip_pub = preview_skip_publish || rs.nav.brightness_preview_skip_publish;
  rs.nav.brightness_preview_skip_publish = false;
  const uint32_t now_ms = ::esphome::millis();
  const auto now = this->current_time();
  const bool art_active = ui_bridge().has_screensaver_photo_frame_art(
      this->screensaver_photo_loaded(), this->home_wallpaper_loaded());
  const auto plan = evaluate_display_brightness_sync(
      now_ms, now.valid, now.valid ? now.hour : 12, art_active,
      this->panel_is_on(), this->panel_brightness());

  if (plan.apply_call && this->light_.turn_on_fn != nullptr) {
    this->light_.turn_on_fn(this->light_.ctx, plan.target_bri, plan.transition_ms);
  } else if (plan.apply_hal_direct) {
    this->apply_panel_brightness_output(plan.target_bri);
  }
  if (!skip_pub) {
    this->publish_display_state();
  }
}

void LatterRuntime::apply_panel_brightness_output(float state) noexcept {
  if (this->disp_.set_bri_f_fn != nullptr && this->disp_.set_bri_f_fn(this->disp_.ctx, state)) {
    ui_bridge().schedule_disp_update();
  }
}

void LatterRuntime::publish_display_state() noexcept {
  const auto now = this->current_time();
  (void)publish_display_state_if_changed(now.valid, now.valid ? now.hour : 12);
}

void LatterRuntime::publish_device_telemetry() noexcept {
  if (!link_state().ha_rpc_ready()) return;
  link_report_init();
  const std::string link_j = link_report_json(
      ::esphome::millis(), last_reset_reason(), runtime_state().nav.is_hibernating);
  const int int_free_kb = static_cast<int>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024U);
  const int int_min_kb =
      static_cast<int>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024U);
  const int int_largest_kb =
      static_cast<int>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024U);
  const int psram_min_kb =
      static_cast<int>(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM) / 1024U);
  const bool ble_on = (this->ble_.ctx != nullptr) &&
                      ble_beacon_logically_active(this->ble_.is_active());
  emit_device_telemetry(link_j, int_free_kb, int_min_kb, int_largest_kb, psram_min_kb, ble_on,
                        profiler_enabled());
}

void LatterRuntime::prepare_hibernation_teardown_(int countdown_sec) noexcept {
  auto &rs = runtime_state();
  auto &ui = ui_bridge();
  reset_transient_display_ui_state(rs);
  ui.scrub_security_modals(false);
  ui.teardown_active_app_for_sleep();
  display_lifecycle().on_prepare_hibernate(rs.nav.display_power_state, rs.nav.sleep_start_time);
  this->set_ui_anim_poller(false);
  if (this->disp_.sync_poller_fn != nullptr) this->disp_.sync_poller_fn(this->disp_.ctx, true);
  rs.nav.hibernate_countdown_val = countdown_sec;
  rs.nav.is_hibernating = true;
  (void)video_client().stop_and_wait();
  ui.release_screensaver_heavy_buffers();
  ui.art_canvas_drop_all();
  ui.evict_registered_psram_caches();
  this->stop_and_release_all_fetchers(false);

  // Audio hibernate preparation
  this->sound_stage_ = SoundStage::Idle;
  this->va_drain_stage_ = VaDrainStage::Idle;
  this->va_pause_stage_ = VaPauseStage::Idle;
  this->va_lifecycle_stage_ = VaLifecycleStage::Idle;
  this->resume_music_wait_drain_ = false;
  this->va_restore_stage_ = VaRestoreStage::Idle;
  this->ann_pre_boost_mute_ = false;
  this->va_restore_pending_ = false;
  this->resume_music_active_ = false;
  this->stop_mww();
  this->abort_va();
  this->stop_doorbell_audio_blocking_(300U);
  intercom_session().reset();
  (void)handle_device_cmd_dismiss_ringing(::esphome::millis());
  audio_arbitrator().clear_dma_drain_mute();
  cancel_va_session_state(true);
  auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
  if (sp.command_fn != nullptr) sp.command_fn(sp.ctx, kMpCmdStop, false);
  auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
  if (mp.command_fn != nullptr) {
    mp.command_fn(mp.ctx, kMpCmdStop, true);
    mp.command_fn(mp.ctx, kMpCmdPause, false);
  }
  this->sync_audio_hw(kHwHintForceMute);

  this->sync_display_brightness(false);
  if (countdown_sec > 0) {
    ui.schedule_disp_update();
  } else if (this->disp_.update_fn != nullptr) {
    this->disp_.update_fn(this->disp_.ctx);
  }
}

void LatterRuntime::start_instant_hibernation(HibernateReason reason) noexcept {
#if LATTER_HAS_BATTERY
  battery_model().hib_reason = reason;
  this->prepare_hibernation_teardown_(0);
  this->power_stage_ = PowerStage::HibPreSleepDelay;
  this->power_stage_ms_ = ::esphome::millis();
  this->power_stage_dur_ms_ = 1000U;
#else
  (void)reason;
#endif
}

void LatterRuntime::start_hibernation_countdown() noexcept {
#if LATTER_HAS_BATTERY
  this->prepare_hibernation_teardown_(5);
  this->power_stage_ = PowerStage::HibCountdown;
  this->power_stage_ms_ = ::esphome::millis();
  this->power_stage_dur_ms_ = 1000U;
#endif
}

void LatterRuntime::enter_deep_sleep() noexcept {
#if LATTER_HAS_BATTERY
  if (!hibernate_ui_prepared()) {
    this->prepare_hibernation_teardown_(0);
    this->power_stage_ = PowerStage::HibPreSleepDelay;
    this->power_stage_ms_ = ::esphome::millis();
    this->power_stage_dur_ms_ = 600U;
    return;
  }
  hibernate_ui_prepared() = false;
  this->power_stage_ = PowerStage::HibWaitPwrKeyRelease;
  this->power_stage_ms_ = ::esphome::millis();
  this->step_power_fsm_(this->power_stage_ms_);
#endif
}

void LatterRuntime::enter_hardware_hibernate_() noexcept {
  hal::hal_audio_codec().hibernate();
  hal::hal_imu().hibernate();
#if defined(LATTER_BACKLIGHT_PIN) || (defined(LATTER_BACKLIGHT_CUSTOM) && LATTER_BACKLIGHT_CUSTOM)
  this->apply_panel_brightness_output(0.0f);
#endif
  hal::hal_power_sleep().apply_deep_sleep_holds();
  if (::esphome::global_preferences != nullptr) {
    ::esphome::global_preferences->sync();
  }
  const auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto snap = this->current_time();
  AlarmTimeAdapter ta{snap.valid, snap.hour, snap.minute, snap.second, snap.day_of_week,
                      snap.epoch};
  int32_t sec_to_alarm = seconds_until_next_armed_alarm(
      ta, rs.alarms.snooze_until, prefs.alarms,
      std::min<size_t>(prefs.alarm_count, kMaxAlarms));
  hal::hal_power_sleep().prepare_for_deep_sleep();
  if (!hal::hal_battery_pmu().power_off_for_hibernate(sec_to_alarm)) {
    hal::hal_power_sleep().enter_deep_sleep(sec_to_alarm);
  }
}

void LatterRuntime::restart_device() noexcept {
  runtime_state().nav.is_restarting = true;
  this->stop_doorbell_audio_blocking_(150U);
  video_client().stop();
  flush_persisted_prefs_if_dirty();
  save_hibernate_snapshot();
  (void)hal::hal_rtc().sync_from_system_clock();
  this->apply_power_policy();
  this->panel_prepare_power_down_(false, true);
  hal_touch_prepare_for_restart();
  this->power_stage_ = PowerStage::RestartDelay;
  this->power_stage_ms_ = ::esphome::millis();
}

void LatterRuntime::factory_reset_device() noexcept {
  ESP_LOGW("latter", "Reset to defaults requested by Latter: erasing saved settings and rebooting");
  runtime_state().nav.is_restarting = true;
  this->stop_doorbell_audio_blocking_(150U);
  video_client().stop();
  this->apply_power_policy();
  this->panel_prepare_power_down_(false, true);
  hal_touch_prepare_for_restart();
  this->power_stage_ = PowerStage::FactoryResetDelay;
  this->power_stage_ms_ = ::esphome::millis();
}

void LatterRuntime::check_firmware_update() noexcept {
  if (this->fw_upd_.check_fn != nullptr) this->fw_upd_.check_fn(this->fw_upd_.ctx);
}

void LatterRuntime::trigger_firmware_update() noexcept {
  if (this->fw_upd_.perform_fn != nullptr) this->fw_upd_.perform_fn(this->fw_upd_.ctx);
  runtime_state().nav.system_menu_mode = 5;
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::set_ble_profile_logging(bool enabled) noexcept {
  if (this->ble_.set_prof_fn != nullptr) this->ble_.set_prof_fn(this->ble_.ctx, enabled);
}

void LatterRuntime::apply_device_prefs_effects(uint32_t now_ms) noexcept {
  apply_device_prefs_effects_now(now_ms);
}

void LatterRuntime::dismiss_notification(uint32_t now_ms, AlertDismissReason reason) noexcept {
  this->cancel_scheduled_timeout(kTimeoutFetchCamSnapId);
  dismiss_active_alert_banner(now_ms, reason);
}

void LatterRuntime::toggle_find_my(uint32_t now_ms) noexcept {
  auto &rs = runtime_state();
  if (!rs.alarms.find_my_active) {
    ui_bridge().scrub_security_modals(false);
    this->preempt_va_for_alert();
    rs.alarms.find_my_active = true;
    rs.alarms.find_my_start_ms = now_ms;
    note_wake_reason(WakeReason::ALERT);
    this->wake_to_active();
    this->play_alarm_sound();
    ui_bridge().schedule_disp_update();
  } else {
    rs.alarms.find_my_active = false;
    this->stop_alarm_sound();
    this->sync_display_brightness(false);
    ui_bridge().schedule_disp_update();
    display_lifecycle().note_activity(now_ms);
  }
}

void LatterRuntime::menu_scroll_transition(uint32_t now_ms) noexcept {
  menu_scroll_start_ms() = now_ms;
  this->ensure_ui_anim_poller();
  ui_bridge().schedule_anim_disp_update();
  this->schedule_timeout(kTimeoutMenuScrollId, ui_bridge().motion_ms(), []() {
    commit_menu_scroll_target();
    ui_bridge().schedule_disp_update();
  });
}

void LatterRuntime::ensure_ui_anim_poller() noexcept { this->set_ui_anim_poller(true); }

void LatterRuntime::set_ui_anim_poller(bool want) noexcept { ui_anim_poller_running() = want; }

void LatterRuntime::schedule_throttled_disp_update() noexcept {
  this->schedule_timeout(kTimeoutThrottledDispId, 150U, []() {
    const auto &rs = runtime_state();
    if (rs.nav.display_power_state == 0 &&
        (rs.nav.gui_page == PageId::HOME || rs.nav.gui_page == PageId::MUSIC) &&
        !rs.voice.active) {
      if (rs.nav.gui_page == PageId::HOME && rs.nav.home_subpage == 0) {
        latter_runtime().ensure_ui_anim_poller();
      }
      ui_bridge().request_anim_disp_update();
    }
  });
}

void LatterRuntime::on_boot_sync_settled(uint32_t /*now_ms*/) noexcept {
  audio_1s_supervisor().mark_ww_initialized();
  this->apply_wake_word_sensitivities();
  this->sync_audio_hw(kHwHintNone);
  this->apply_power_policy();
}

// ==============================================================================
// Audio, Voice Assistant, Media & Intercom Actions
// ==============================================================================

void LatterRuntime::sync_output_volume(int mode_hint) noexcept {
  if (this->phys_spk_.set_volume_fn == nullptr) return;
  const auto &rs = runtime_state();
  const bool mp_announcing = this->is_local_mp_announcing();
  const bool cam_listen = cam_call_active() || cam_listen_active();
  const bool ic_active = intercom_call_state().is_active();
  const bool media_draining_for_unsolicited_ann =
      !rs.voice.active && mp_announcing && !rs.voice.tts_received && !cam_listen &&
      spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Media)]);
  AudioOutputVolumeInputs in{};
  in.media_volume = this->local_mp_volume();
  in.alert_volume_pct = static_cast<float>(persisted_prefs().alert_volume);
  in.find_my_active = rs.alarms.find_my_active;
  in.alarm_or_timer_ringing = rs.alarms.ringing || rs.timers.ringing;
  in.alert_chime_active = (mode_hint == 2) || rs.alert.chime_active;
  in.voice_output_active =
      (mode_hint == 1) || ic_active ||
      (!cam_listen && !media_draining_for_unsolicited_ann &&
       (rs.voice.tts_received || mp_announcing || this->is_announcement_running()));
  this->phys_spk_.set_volume_fn(this->phys_spk_.ctx, resolve_output_dac_volume(in));
}

void LatterRuntime::sync_audio_hw(int hint_flags) noexcept {
  this->start_sync_audio_hw_(hint_flags, AudioHwCont::None);
}

void LatterRuntime::start_sync_audio_hw_(int hint_flags, AudioHwCont cont) noexcept {
  const uint32_t now_ms = ::esphome::millis();
  const AudioHwSnapshot hw = capture_audio_hw_snapshot();
  const AudioHwDesiredState d = resolve_audio_hw_state(now_ms, hw, hint_flags);
  this->audio_hw_desired_ = d;
  this->audio_hw_flags_ = hint_flags;
  const AudioHwCont prev_cont = this->audio_hw_cont_;
  this->audio_hw_cont_ = merge_audio_hw_cont(this->audio_hw_cont_, cont, AudioHwCont::None);
  if (prev_cont == AudioHwCont::StartChimeClip &&
      this->audio_hw_cont_ != AudioHwCont::StartChimeClip &&
      this->sound_stage_ == SoundStage::Idle) {
    runtime_state().alert.chime_active = false;
  }
  if (cont == AudioHwCont::None &&
      (this->audio_hw_stage_ == AudioHwStage::WaitSpeakerStart ||
       this->audio_hw_stage_ == AudioHwStage::WaitPaBiasSettle ||
       this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicReady ||
       this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicRunning) &&
      d.speaker_path_on) {
    return;
  }
  this->audio_hw_stage_ = AudioHwStage::Idle;

  const int8_t want_duck = d.media_ducked ? 1 : 0;
  if (this->last_ducked_ != want_duck ||
      (!d.media_ducked && (hint_flags & kHwHintSlowUnduck) != 0)) {
    this->last_ducked_ = want_duck;
    auto &mm = this->mixers_[static_cast<size_t>(MixerSlot::Media)];
    if (mm.duck_fn != nullptr) {
      if (d.media_ducked) {
        mm.duck_fn(mm.ctx, 50U, (d.duck_duration_ms <= 50U) ? 50U : 100U);
      } else {
        mm.duck_fn(mm.ctx, 0U, (d.duck_duration_ms >= 1000U) ? 1000U : 200U);
      }
    }
  }

  if (this->mic_resampled_.set_mute_fn != nullptr) {
    this->mic_resampled_.set_mute_fn(this->mic_resampled_.ctx, d.mic_muted);
  }
  if (!d.mww_should_run && this->is_mww_running()) {
    this->stop_mww();
    ESP_LOGD("mww", "Wake word detection PAUSED (mode='%s', usb=%d)",
             pref_wake_word_mode_cstr(), runtime_state().hw_usb_connected ? 1 : 0);
  }
  if (d.dac_muted) {
    hal::hal_audio_codec().set_dac_mute(true);
  }
  if (!d.speaker_path_on && this->spk_en_.turn_off_fn != nullptr) {
    this->spk_en_.turn_off_fn(this->spk_en_.ctx);
  }
  hal::hal_audio_codec().set_standby(d.codecs_standby);

  if (!audio_codec_wake_retry_pending() && d.speaker_path_on) {
    const bool spk_run =
        this->phys_spk_.is_running_fn != nullptr && this->phys_spk_.is_running_fn(this->phys_spk_.ctx);
    if (!spk_run) {
      if (this->spk_en_.turn_off_fn != nullptr) this->spk_en_.turn_off_fn(this->spk_en_.ctx);
      if (this->phys_spk_.start_with_info_fn != nullptr) {
        this->phys_spk_.start_with_info_fn(
            this->phys_spk_.ctx, static_cast<uint8_t>(LATTER_AUDIO_OUT_BITS),
            static_cast<uint8_t>(LATTER_AUDIO_OUT_CH),
            static_cast<uint32_t>(LATTER_AUDIO_OUT_RATE));
      }
      this->audio_hw_stage_ = AudioHwStage::WaitSpeakerStart;
      this->audio_hw_stage_ms_ = now_ms;
      return;
    }
    if (this->spk_en_.turn_on_fn != nullptr) this->spk_en_.turn_on_fn(this->spk_en_.ctx);
    if (!d.dac_muted) {
      this->sync_output_volume(d.volume_mode_hint);
      hal::hal_audio_codec().set_dac_mute(false);
    }
  }
  this->finish_audio_hw_mww_stage_(now_ms);
}

void LatterRuntime::finish_audio_hw_mww_stage_(uint32_t now_ms) noexcept {
  if (this->audio_hw_desired_.mww_should_run &&
      this->mww_start_guard_.can_start(this->is_mww_running(), now_ms)) {
    if (audio_codecs_just_woke()) {
      audio_codecs_just_woke() = false;
      this->audio_hw_stage_ = AudioHwStage::WaitMwwAdcSettle;
      this->audio_hw_stage_ms_ = now_ms;
      return;
    }
    this->apply_wake_word_sensitivities();
    if (this->mww_start_guard_.can_start(this->is_mww_running(), now_ms) &&
        should_wake_word_run(now_ms, capture_audio_hw_snapshot())) {
      if (this->mww_.start_fn != nullptr) {
        this->mww_.start_fn(this->mww_.ctx);
        this->mww_start_guard_.note_started(now_ms);
      }
      this->audio_hw_stage_ = AudioHwStage::WaitMicRunning;
      this->audio_hw_stage_ms_ = now_ms;
      return;
    }
  }
  this->audio_hw_stage_ = AudioHwStage::Idle;
  const AudioHwCont c = this->audio_hw_cont_;
  this->audio_hw_cont_ = AudioHwCont::None;
  this->run_audio_hw_cont_(c);
}

void LatterRuntime::run_audio_hw_cont_(AudioHwCont cont) noexcept {
  const uint32_t now_ms = ::esphome::millis();
  switch (cont) {
    case AudioHwCont::None:
      break;
    case AudioHwCont::StartVaNow:
    case AudioHwCont::StartDictationVa:
      if (this->va_.start_fn != nullptr) this->va_.start_fn(this->va_.ctx, nullptr);
      break;
    case AudioHwCont::StartVaWakeWord:
      if (this->va_.start_fn != nullptr) {
        this->va_.start_fn(this->va_.ctx, &runtime_state().voice.last_detected_wake_word);
      }
      break;
    case AudioHwCont::FinishBeginVaTts:
      ui_bridge().schedule_disp_update();
      break;
    case AudioHwCont::FinishLocalPlay: {
      const auto &rs = runtime_state();
      if (rs.nav.display_power_state == 0) {
        const std::string &art_u = media_state().art_url;
        if (rs.nav.gui_page == PageId::MUSIC &&
            (!media_state().is_local || this->local_album_art_w() == 0) &&
            !art_u.empty() && art_u != rs.music.loaded_art_url) {
          this->fetch_remote_art_debounced();
        }
        display_lifecycle().note_activity(now_ms);
        this->schedule_throttled_disp_update();
      }
      break;
    }
    case AudioHwCont::FinishAnnouncement:
      this->schedule_throttled_disp_update();
      if (!runtime_state().voice.active && !cam_call_active() && !cam_listen_active()) {
        this->va_drain_stage_ = VaDrainStage::WaitAnnounceStart;
        this->va_drain_stage_ms_ = now_ms;
      }
      break;
    case AudioHwCont::StartAlarmClip: {
      const auto &rs = runtime_state();
      if (!(rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active)) {
        this->sound_stage_ = SoundStage::Idle;
        break;
      }
      auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
      const bool sp_playing = sp.state_fn != nullptr && sp.state_fn(sp.ctx) == kMpPlaying;
      if (!sp_playing && sp.play_media_fn != nullptr) {
        std::string url = rs.alarms.find_my_active
                              ? "audio-file://sound_find_my"
                              : (rs.alarms.ringing ? "audio-file://sound_alarm"
                                                   : "audio-file://sound_timer");
        sp.play_media_fn(sp.ctx, url);
      }
      this->sound_stage_ = SoundStage::AlarmWaitPlayStart;
      this->sound_stage_ms_ = now_ms;
      break;
    }
    case AudioHwCont::StartChimeClip: {
      if (this->pending_chime_ == AlertChimeId::Intercom &&
          !intercom_call_state().is_ringing_in()) {
        this->stop_alert_chime();
        break;
      }
      auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
      const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
      log_chime_prof_("CHIME_START", static_cast<int>(this->pending_chime_),
                      static_cast<int>(this->audio_hw_stage_), static_cast<int>(this->sound_stage_),
                      0U, sp_st, this->mixers_[static_cast<size_t>(MixerSlot::Sound)],
                      this->phys_spk_, this->is_speaker_enabled() ? 1 : 0);
      if (sp.play_media_fn != nullptr) {
        std::string url = "audio-file://sound_notify";
        if (this->pending_chime_ == AlertChimeId::Doorbell) {
          url = "audio-file://sound_doorbell";
        } else if (this->pending_chime_ == AlertChimeId::Intercom) {
          url = "audio-file://sound_intercom";
        } else if (this->pending_chime_ == AlertChimeId::NotifyUrgent) {
          url = "audio-file://sound_notify_urgent";
        }
        sp.play_media_fn(sp.ctx, url);
      }
      this->sound_stage_ = SoundStage::ChimeWaitPlayStart;
      this->sound_stage_ms_ = now_ms;
      break;
    }
    case AudioHwCont::StartGameSfxClip: {
#if LATTER_HAS_GAMES
      auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
      if (sp.play_media_fn != nullptr) {
        const int n = (this->pending_sfx_id_ >= 1 && this->pending_sfx_id_ <= 10)
                          ? this->pending_sfx_id_
                          : 1;
        sp.play_media_fn(sp.ctx, "audio-file://sound_sfx_" + std::to_string(n));
      }
      if (!ui_bridge().active_app_needs_audio_path()) {
        audio_arbitrator().arm_media_idle_debounce(now_ms);
      }
#endif
      break;
    }
    case AudioHwCont::ResumeMusicAfterDrain:
      this->resume_music_after_va();
      this->arm_va_restore_display_(now_ms);
      break;
    case AudioHwCont::StartIntercomMic: {
      const auto &ic = intercom_call_state();
      const IntercomDuplexMode mode = parse_intercom_duplex_mode(ic.duplex);
      if (ic.is_active() && !ic.ws_url.empty() &&
          mode != IntercomDuplexMode::Listen && mode != IntercomDuplexMode::Idle) {
        this->audio_hw_stage_ = AudioHwStage::WaitIntercomMicReady;
        this->audio_hw_stage_ms_ = now_ms;
      }
      break;
    }
  }
}

void LatterRuntime::apply_wake_word_sensitivities() noexcept {
  if (this->mww_.apply_cutoffs_fn == nullptr) return;
  const bool verified =
      this->va_.is_ww_audio_active_fn != nullptr && this->va_.is_ww_audio_active_fn(this->va_.ctx);
  const auto c = resolve_wake_word_cutoffs(verified);
  this->mww_.apply_cutoffs_fn(this->mww_.ctx, c.okay_nabu, c.hey_jarvis, c.hey_mycroft);
}

void LatterRuntime::stop_mww() noexcept {
  const bool was_pending = this->mww_start_guard_.pending;
  this->mww_start_guard_.clear();
  if ((this->is_mww_running() || was_pending) && this->mww_.stop_fn != nullptr) {
    this->mww_.stop_fn(this->mww_.ctx);
  }
  if (audio_session().phase() == AudioSessionPhase::WakeWordArmed) {
    audio_session().note_va_phase(AudioSessionPhase::Idle);
  }
}

void LatterRuntime::cycle_primary_wake_word() noexcept {
  if (this->va_.cycle_primary_ww_fn != nullptr) {
    this->va_.cycle_primary_ww_fn(this->va_.ctx, this->mww_.ctx);
  }
}

void LatterRuntime::cancel_va_subflows_() noexcept {
  this->va_drain_stage_ = VaDrainStage::Idle;
  this->va_pause_stage_ = VaPauseStage::Idle;
  this->va_lifecycle_stage_ = VaLifecycleStage::Idle;
  this->resume_music_wait_drain_ = false;
  this->va_restore_stage_ = VaRestoreStage::Idle;
  this->ann_pre_boost_mute_ = false;
  this->va_pause_cont_ = AudioHwCont::None;
  this->listening_after_pause_pending_ = false;
  this->resume_music_active_ = false;
  if (this->audio_hw_cont_ == AudioHwCont::StartChimeClip &&
      this->sound_stage_ == SoundStage::Idle) {
    runtime_state().alert.chime_active = false;
  }
  this->audio_hw_cont_ = AudioHwCont::None;
}

void LatterRuntime::begin_pause_music_then_(AudioHwCont next_cont, uint32_t now_ms) noexcept {
  this->va_pause_cont_ = next_cont;
  if (!prepare_pause_all_music_for_va(this->is_local_mp_playing(), now_ms)) {
    this->va_pause_cont_ = AudioHwCont::None;
    if (this->listening_after_pause_pending_) {
      this->finish_va_listening_after_pause_();
    } else if (next_cont != AudioHwCont::None) {
      this->start_sync_audio_hw_(kHwHintCaptureMute, next_cont);
    }
    return;
  }
  this->pause_local_mp();
  auto &mm = this->mixers_[static_cast<size_t>(MixerSlot::Media)];
  if (mm.stop_fn != nullptr) mm.stop_fn(mm.ctx);
  this->sync_audio_hw(kHwHintCaptureMute);
  emit_media_command("pause");
  if (spk_running_unplayed_(mm)) {
    this->va_pause_stage_ = VaPauseStage::PauseWaitMixer;
    this->va_pause_stage_ms_ = now_ms;
  } else if (!media_state().is_local && media_state().state == "playing") {
    this->va_pause_stage_ = VaPauseStage::PauseWaitRemoteEcho;
    this->va_pause_stage_ms_ = now_ms;
  } else {
    this->va_pause_cont_ = AudioHwCont::None;
    if (this->listening_after_pause_pending_) {
      this->finish_va_listening_after_pause_();
    } else if (next_cont != AudioHwCont::None) {
      this->start_sync_audio_hw_(kHwHintCaptureMute, next_cont);
    }
  }
}

void LatterRuntime::begin_va_tts_response_() noexcept {
  ui_bridge().trim_psram_for_va_session();
  if (begin_va_tts_response_state(::esphome::millis(), this->panel_is_on())) {
    this->va_restore_pending_ = false;
    this->wake_to_active();
  }
  this->start_sync_audio_hw_(kHwHintForceSpeaker | kHwHintVoiceVol, AudioHwCont::FinishBeginVaTts);
}

void LatterRuntime::start_va_tts_drain_() noexcept {
  this->va_drain_stage_ = VaDrainStage::WaitNotAnnouncing;
  this->va_drain_stage_ms_ = ::esphome::millis();
}

void LatterRuntime::arm_va_restore_display_(uint32_t now_ms) noexcept {
  this->va_restore_pending_ = true;
  if (this->va_restore_stage_ == VaRestoreStage::Idle) {
    this->va_restore_stage_ =
        this->resume_music_active_ ? VaRestoreStage::WaitResume : VaRestoreStage::Delay;
    this->va_restore_stage_ms_ = now_ms;
  }
}

void LatterRuntime::start_va() noexcept {
  const auto &v = runtime_state().voice;
  if (v.active || !v.status_text.empty() || this->is_va_running()) return;
  if (!this->va_has_api_connection()) {
    ESP_LOGW("va", "Assist pipeline not connected to Home Assistant yet; ignoring VA start");
    return;
  }
  this->cancel_va_subflows_();
  const uint32_t now_ms = ::esphome::millis();
  const bool wake = begin_va_session_state(now_ms, this->panel_is_on(), true);
  this->apply_power_policy();
  this->va_restore_pending_ = false;
  if (wake) this->wake_to_active();
  if (should_pause_music_for_va(this->is_local_mp_playing())) {
    this->begin_pause_music_then_(AudioHwCont::StartVaNow, now_ms);
  } else {
    this->start_sync_audio_hw_(kHwHintCaptureMute, AudioHwCont::StartVaNow);
  }
}

void LatterRuntime::toggle_va() noexcept {
  const auto &v = runtime_state().voice;
  if (v.active || !v.status_text.empty() || this->is_va_running()) {
    this->cancel_va();
  } else {
    this->start_va();
  }
}

void LatterRuntime::cancel_va() noexcept {
  this->cancel_va_subflows_();
  this->abort_va();
  cancel_va_session_state(false);
  ui_bridge().schedule_disp_update();
  this->sync_audio_hw(kHwHintForceMute);
  if (this->is_local_mp_announcing() || this->is_local_mp_playing()) {
    auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
    if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdStop, true);
  }
  auto &ann = this->mixers_[static_cast<size_t>(MixerSlot::Announcement)];
  if (ann.stop_fn != nullptr) ann.stop_fn(ann.ctx);
  if (this->va_.stop_fn != nullptr) this->va_.stop_fn(this->va_.ctx);
  this->va_lifecycle_stage_ = VaLifecycleStage::CancelWaitIdle;
  this->va_lifecycle_stage_ms_ = ::esphome::millis();
}

void LatterRuntime::abort_va() noexcept {
  if (this->va_.abort_fn != nullptr) this->va_.abort_fn(this->va_.ctx);
}

void LatterRuntime::preempt_va_for_alert() noexcept {
  this->cancel_va_subflows_();
  this->va_restore_pending_ = false;
  audio_arbitrator().clear_dma_drain_mute();
  if (preempt_va_for_alert_state(::esphome::millis(), this->is_va_running())) {
    this->abort_va();
  }
  if (this->is_local_mp_announcing()) {
    auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
    if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdStop, true);
  }
  auto &ann = this->mixers_[static_cast<size_t>(MixerSlot::Announcement)];
  if (ann.stop_fn != nullptr) ann.stop_fn(ann.ctx);
  this->sync_audio_hw(kHwHintNone);
}

void LatterRuntime::play_alarm_sound() noexcept {
  this->preempt_va_for_alert();
  this->sound_stage_ = SoundStage::Idle;
  runtime_state().alert.chime_active = false;
  audio_arbitrator().clear_dma_drain_mute();
  const auto &rs = runtime_state();
  const uint32_t now_ms = ::esphome::millis();
  if (this->is_local_mp_playing() &&
      (rs.alarms.find_my_active ||
       needs_pre_boost_dma_drain_mute(
           this->local_mp_volume(), static_cast<float>(persisted_prefs().alert_volume), true))) {
    audio_arbitrator().arm_dma_drain_mute(now_ms);
    this->sync_audio_hw(kHwHintForceSpeaker);
    this->sound_stage_ = SoundStage::AlarmPreBoostMute;
    this->sound_stage_ms_ = now_ms;
    return;
  }
  this->start_sync_audio_hw_(kHwHintForceSpeaker, AudioHwCont::StartAlarmClip);
}

void LatterRuntime::stop_alarm_sound() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  const bool mp_playing = this->is_local_mp_playing();
  if (mp_playing) {
    audio_arbitrator().arm_dma_drain_mute(now_ms);
    this->sync_audio_hw(kHwHintNone);
  }
  auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
  if (sp.command_fn != nullptr) sp.command_fn(sp.ctx, kMpCmdStop, false);
  runtime_state().alert.chime_active = false;
  this->sound_stage_ = SoundStage::Idle;
  if (this->audio_hw_cont_ == AudioHwCont::StartAlarmClip ||
      this->audio_hw_cont_ == AudioHwCont::StartChimeClip) {
    this->audio_hw_cont_ = AudioHwCont::None;
  }
  finish_alarm_sound_state(mp_playing);
  if (mp_playing) {
    this->sound_stage_ = SoundStage::StopAlarmWaitMixer;
    this->sound_stage_ms_ = now_ms;
    return;
  }
  audio_arbitrator().clear_dma_drain_mute();
  const auto &v = runtime_state().voice;
  if (v.resume_music_after && !v.active && !v.tts_received) {
    this->resume_music_after_va();
  } else {
    this->sync_audio_hw(kHwHintNone);
  }
}

void LatterRuntime::play_alert_chime(AlertChimeId chime_id) noexcept {
  const auto &rs = runtime_state();
  if (chime_id == AlertChimeId::None || rs.alarms.ringing || rs.timers.ringing ||
      rs.alarms.find_my_active) {
    return;
  }
  const auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
  const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
  log_chime_prof_("CHIME_REQ", static_cast<int>(chime_id), static_cast<int>(this->audio_hw_stage_),
                  static_cast<int>(this->sound_stage_), 0U, sp_st,
                  this->mixers_[static_cast<size_t>(MixerSlot::Sound)], this->phys_spk_,
                  this->is_mww_running() ? 1 : 0);
  this->pending_chime_ = chime_id;
  runtime_state().alert.chime_active = true;
  audio_arbitrator().clear_dma_drain_mute();
  audio_arbitrator().cancel_media_idle_debounce();
  const uint32_t now_ms = ::esphome::millis();
  if (this->is_local_mp_playing() &&
      needs_pre_boost_dma_drain_mute(
          this->local_mp_volume(), static_cast<float>(persisted_prefs().alert_volume), true)) {
    audio_arbitrator().arm_dma_drain_mute(now_ms);
    this->sync_audio_hw(kHwHintForceSpeaker | kHwHintAlertChimeVol);
    this->sound_stage_ = SoundStage::ChimePreBoostMute;
    this->sound_stage_ms_ = now_ms;
    return;
  }
  this->start_sync_audio_hw_(kHwHintForceSpeaker | kHwHintAlertChimeVol,
                             AudioHwCont::StartChimeClip);
}

void LatterRuntime::stop_alert_chime() noexcept {
  const bool in_chime_stage =
      (this->sound_stage_ == SoundStage::ChimePreBoostMute) ||
      (this->sound_stage_ == SoundStage::ChimeWaitPlayStart) ||
      (this->sound_stage_ == SoundStage::ChimeWaitClipEnd) ||
      (this->sound_stage_ == SoundStage::ChimeIntercomGap) ||
      (this->sound_stage_ == SoundStage::ChimeWaitMixerDrain) ||
      (this->sound_stage_ == SoundStage::ChimeTailDrain);
  const bool pending_chime_cont = (this->audio_hw_cont_ == AudioHwCont::StartChimeClip);
  if (!in_chime_stage && !pending_chime_cont && !runtime_state().alert.chime_active) {
    return;
  }
  const uint32_t now_ms = ::esphome::millis();
  auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
  const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
  log_chime_prof_("CHIME_STOP", static_cast<int>(this->pending_chime_),
                  static_cast<int>(this->audio_hw_stage_), static_cast<int>(this->sound_stage_),
                  monotonic_elapsed_ms(now_ms, this->sound_stage_ms_), sp_st,
                  this->mixers_[static_cast<size_t>(MixerSlot::Sound)], this->phys_spk_,
                  pending_chime_cont ? 1 : 0);
  if (sp.command_fn != nullptr) sp.command_fn(sp.ctx, kMpCmdStop, false);
  if (in_chime_stage) this->sound_stage_ = SoundStage::Idle;
  if (pending_chime_cont) this->audio_hw_cont_ = AudioHwCont::None;
  this->pending_chime_ = AlertChimeId::None;
  runtime_state().alert.chime_active = false;
  if (this->sound_stage_ == SoundStage::Idle) {
    audio_arbitrator().clear_dma_drain_mute();
  }
  this->sync_audio_hw(kHwHintNone);
  if (!intercom_call_state().is_active() && !ui_bridge().active_app_needs_audio_path()) {
    audio_arbitrator().arm_media_idle_debounce(now_ms);
  }
}

void LatterRuntime::play_game_sfx(int sfx_id) noexcept {
  const auto &rs = runtime_state();
  if (rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active || rs.alert.chime_active) {
    return;
  }
  this->pending_sfx_id_ = sfx_id;
  audio_arbitrator().cancel_media_idle_debounce();
  const bool spk_run =
      this->phys_spk_.is_running_fn != nullptr && this->phys_spk_.is_running_fn(this->phys_spk_.ctx);
  if (!spk_run || !this->is_speaker_enabled()) {
    this->start_sync_audio_hw_(kHwHintForceSpeaker, AudioHwCont::StartGameSfxClip);
    return;
  }
  this->run_audio_hw_cont_(AudioHwCont::StartGameSfxClip);
}

void LatterRuntime::resume_music_after_va() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  const auto branch = prepare_resume_music_after_va(this->is_local_mp_playing(), now_ms);
  this->resume_music_active_ = false;
  switch (branch) {
    case ResumeMusicBranch::RingingAbort:
      return;
    case ResumeMusicBranch::ResumeRemote:
      this->apply_power_policy();
      this->sync_audio_hw(kHwHintNone);
      return;
    case ResumeMusicBranch::ResumeLocal:
      if (runtime_state().voice.was_cancelled) {
        runtime_state().voice.was_cancelled = false;
        this->resume_music_active_ = true;
        this->resume_music_wait_drain_ = true;
        this->resume_music_wait_ms_ = now_ms;
        return;
      }
      emit_media_command("play");
      this->sync_audio_hw(kHwHintForceSpeaker);
      return;
    case ResumeMusicBranch::RestoreActiveLocal:
      this->apply_power_policy();
      this->sync_audio_hw(kHwHintSlowUnduck);
      return;
    case ResumeMusicBranch::IdleMute:
      this->apply_power_policy();
      this->sync_audio_hw(kHwHintNone);
      return;
    case ResumeMusicBranch::IdleNoMute:
      this->apply_power_policy();
      return;
  }
}

void LatterRuntime::media_idle_finish() noexcept {
  if (can_finish_media_idle(capture_audio_hw_snapshot())) {
    apply_media_idle_finish_state(::esphome::millis());
  }
}

void LatterRuntime::set_local_volume(float vol_0_to_1, bool update_player, bool un_duck) noexcept {
  auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
  if (mp.set_volume_fn != nullptr) mp.set_volume_fn(mp.ctx, vol_0_to_1, update_player);
  this->sync_output_volume(0);
  if (un_duck) {
    this->sync_audio_hw(kHwHintNone);
  }
}

void LatterRuntime::set_local_speaker_vol_pct(int pct) noexcept {
  const float target_v = static_cast<float>(std::clamp(pct, 0, 100)) * 0.01f;
  this->set_local_volume(target_v, /*update_player=*/true, /*un_duck=*/false);
  const auto &rs_v = runtime_state();
  if (rs_v.nav.display_power_state == 0) {
    if (rs_v.nav.quick_actions_open) {
      ui_bridge().schedule_quick_actions_vol_band(::esphome::millis(), false);
    } else if (rs_v.nav.gui_page == PageId::MUSIC && rs_v.music.takeover == MusicTakeover::VOLUME) {
      ui_bridge().schedule_music_vol_band(false);
    } else {
      ui_bridge().schedule_disp_update();
    }
  }
}

void LatterRuntime::pause_local_mp() noexcept {
  auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
  if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdPause, false);
}

void LatterRuntime::stop_local_mp() noexcept {
  auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
  if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdStop, false);
}

void LatterRuntime::clear_local_track_meta() noexcept {
  auto &m = runtime_state().music;
  m.last_sendspin_title.clear();
  m.last_sendspin_artist.clear();
  m.last_sendspin_album.clear();
  for (size_t i = 0; i < static_cast<size_t>(TrackMetaSlot::COUNT); ++i) {
    if (this->track_meta_[i].publish_fn != nullptr) {
      this->track_meta_[i].publish_fn(this->track_meta_[i].ctx, "");
    }
  }
}

void LatterRuntime::toggle_ha_music(uint32_t now_ms) noexcept {
  const auto hw_act = media_toggle_playback(this->is_local_mp_playing(), now_ms);
  if (hw_act == LocalMediaHwAction::PauseLocalPlayer) {
    this->pause_local_mp();
  } else if (hw_act == LocalMediaHwAction::StopLocalMww && this->is_mww_running()) {
    this->stop_mww();
  }
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::clear_ha_music_queue(uint32_t now_ms) noexcept {
  const bool stop_loc = media_clear_queue(now_ms);
  this->clear_local_track_meta();
  if (stop_loc) this->stop_local_mp();
  ui_bridge().release_remote_album_art();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::step_music_local_volume_pct(int vol_pct) noexcept {
  if (vol_pct < 0) return;
  const float new_vol = static_cast<float>(std::clamp(vol_pct, 0, 100)) * 0.01f;
  this->set_local_volume(new_vol, /*update_player=*/true, /*un_duck=*/true);
}

void LatterRuntime::play_music_slot(int slot_1based, uint32_t now_ms) noexcept {
  if (media_play_slot(slot_1based, now_ms) && this->is_mww_running()) {
    this->stop_mww();
  }
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::speaker_activate_target(bool transfer_queue, uint32_t now_ms) noexcept {
  auto &m_spk = runtime_state().music;
  const std::string &cur_spk =
      !m_spk.active_speaker_entity.empty() ? m_spk.active_speaker_entity : media_state().active_speaker;
  const bool spk_changed =
      !m_spk.target_speaker_id.empty() && (m_spk.target_speaker_id != cur_spk);
  if (speaker_activate_selected(transfer_queue, this->is_local_mp_playing(),
                                this->is_local_mp_paused(), now_ms)) {
    this->sync_audio_hw(kHwHintForceMute);
  }
  if (spk_changed) {
    this->stop_remote_art_fetch();
    if (!transfer_queue) {
      ui_bridge().release_remote_album_art();
      m_spk.loaded_art_url.clear();
    }
  } else {
    this->fetch_remote_art_debounced();
  }
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::speaker_join_target(uint32_t now_ms) noexcept {
  if (::latter_core::speaker_join_target(now_ms) && this->is_mww_running()) {
    this->stop_mww();
  }
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::speaker_unjoin_target(uint32_t now_ms) noexcept {
  ::latter_core::speaker_unjoin_target(this->friendly_name_, now_ms);
  ui_bridge().release_remote_album_art();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::stop_doorbell_audio() noexcept {
  if (this->audio_hw_cont_ == AudioHwCont::StartIntercomMic) {
    this->audio_hw_cont_ = AudioHwCont::None;
  }
  if (this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicReady ||
      this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicRunning) {
    this->audio_hw_stage_ = AudioHwStage::Idle;
  }
  intercom_audio_client().stop();
  auto &ic_mix = this->mixers_[static_cast<size_t>(MixerSlot::Intercom)];
  if (ic_mix.stop_fn != nullptr) ic_mix.stop_fn(ic_mix.ctx);
  if (this->intercom_mic_owned_) {
    this->intercom_mic_owned_ = false;
    if (!this->is_mww_running() && !this->is_va_running() && this->mic_resampled_.stop_fn != nullptr) {
      this->mic_resampled_.stop_fn(this->mic_resampled_.ctx);
    }
  }
  if (this->intercom_paused_music_) {
    this->intercom_paused_music_ = false;
    const auto &rs = runtime_state();
    if (!rs.nav.is_hibernating && !rs.nav.ota_in_progress && !rs.nav.is_restarting &&
        !this->is_local_mp_playing()) {
      auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
      if (mp.command_fn != nullptr) {
        mp.command_fn(mp.ctx, kMpCmdPlay, false);
      }
    }
  }
}

void LatterRuntime::stop_doorbell_audio_blocking_(uint32_t wait_ms) noexcept {
  this->stop_doorbell_audio();
  intercom_audio_client().stop_and_wait(wait_ms);
}

void LatterRuntime::intercom_call_device(std::string_view target_slug, uint32_t now_ms) noexcept {
  const bool aec_ok = LatterIntercomClient::aec_runtime_available();
  intercom_session().call_device(target_slug, now_ms, aec_ok);
  this->apply_power_policy();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::intercom_call_area(std::string_view area_id, uint32_t now_ms) noexcept {
  const bool aec_ok = LatterIntercomClient::aec_runtime_available();
  intercom_session().call_area(area_id, now_ms, aec_ok);
  this->apply_power_policy();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::intercom_call_doorbell(bool listen_only, uint32_t now_ms) noexcept {
  if (listen_only) {
    intercom_session().start_listen(now_ms);
  } else {
    intercom_session().start_call(now_ms, LatterIntercomClient::aec_runtime_available());
  }
  this->sync_camera_stream();
  this->apply_power_policy();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::intercom_answer_call(uint32_t now_ms) noexcept {
  this->stop_alert_chime();
  intercom_session().answer_call(now_ms, LatterIntercomClient::aec_runtime_available());
  this->apply_power_policy();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::intercom_decline_call(uint32_t now_ms) noexcept {
  this->stop_alert_chime();
  intercom_session().decline_call(now_ms);
  this->sync_intercom_call_audio(now_ms);
  this->apply_power_policy();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::intercom_hangup_call(uint32_t now_ms) noexcept {
  this->stop_alert_chime();
  intercom_session().stop_call_with_hw(now_ms);
}

void LatterRuntime::intercom_toggle_mute(uint32_t now_ms) noexcept {
  intercom_session().toggle_mute(now_ms);
  const auto &ic = intercom_call_state();
  intercom_audio_client().update_controls(
      parse_intercom_duplex_mode(ic.duplex), ic.muted, ic.talking);
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::intercom_set_ptt(bool talking, uint32_t now_ms) noexcept {
  intercom_session().set_ptt(talking, now_ms);
  const auto &ic = intercom_call_state();
  intercom_audio_client().update_controls(
      parse_intercom_duplex_mode(ic.duplex), ic.muted, ic.talking);
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::intercom_quick_reply(std::string_view message, uint32_t now_ms) noexcept {
  intercom_session().send_quick_reply(message, now_ms);
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::sync_intercom_call_audio(uint32_t /*now_ms*/) noexcept {
  const auto &ic = intercom_call_state();
  if (!ic.is_active() || ic.ws_url.empty()) {
    const bool mic_starting =
        this->audio_hw_cont_ == AudioHwCont::StartIntercomMic ||
        this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicReady ||
        this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicRunning;
    if (intercom_audio_client().is_running() || this->intercom_mic_owned_ || mic_starting) {
      this->stop_doorbell_audio();
      this->sync_audio_hw(kHwHintNone);
      this->apply_power_policy();
    }
    return;
  }

  // Active call: silence any lingering intercom ring, stop MWW, abort any VA turn, pause local music cleanly
  if (this->pending_chime_ == AlertChimeId::Intercom) this->stop_alert_chime();
  if (this->is_mww_running()) this->stop_mww();
  if (this->is_va_running()) {
    this->abort_va();
    cancel_va_session_state(true);
  }
  if (this->is_local_mp_playing()) {
    this->pause_local_mp();
    this->intercom_paused_music_ = true;
  }

  auto &ic_mix = this->mixers_[static_cast<size_t>(MixerSlot::Intercom)];
  if (ic_mix.start_with_info_fn != nullptr) {
    ic_mix.start_with_info_fn(ic_mix.ctx, static_cast<uint8_t>(LATTER_AUDIO_OUT_BITS),
                              static_cast<uint8_t>(LATTER_AUDIO_OUT_CH),
                              static_cast<uint32_t>(LATTER_AUDIO_OUT_RATE));
  }
  const IntercomDuplexMode mode = parse_intercom_duplex_mode(ic.duplex);
  if (mode != IntercomDuplexMode::Listen && mode != IntercomDuplexMode::Idle) {
    const bool mic_run = this->mic_resampled_.is_running_fn != nullptr &&
                         this->mic_resampled_.is_running_fn(this->mic_resampled_.ctx);
    if (this->intercom_mic_owned_ && mic_run && !this->is_mww_running() && !this->is_va_running()) {
      this->sync_audio_hw(kHwHintForceSpeaker | kHwHintVoiceVol);
    } else {
      // Wait for async MWW/VA teardown and ES7210 settle via AudioHwFSM before starting mic
      this->start_sync_audio_hw_(kHwHintForceSpeaker | kHwHintVoiceVol, AudioHwCont::StartIntercomMic);
    }
  } else {
    if (this->audio_hw_cont_ == AudioHwCont::StartIntercomMic) {
      this->audio_hw_cont_ = AudioHwCont::None;
    }
    if (this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicReady ||
        this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicRunning) {
      this->audio_hw_stage_ = AudioHwStage::Idle;
    }
    if (this->intercom_mic_owned_) {
      this->intercom_mic_owned_ = false;
      if (!this->is_mww_running() && !this->is_va_running() &&
          this->mic_resampled_.stop_fn != nullptr) {
        this->mic_resampled_.stop_fn(this->mic_resampled_.ctx);
      }
    }
    this->sync_audio_hw(kHwHintForceSpeaker | kHwHintVoiceVol);
  }
  intercom_audio_client().start(ic.ws_url, mode, ic.muted, ic.talking);
  this->apply_power_policy();
}

void LatterRuntime::start_dictation(DictationTarget target) noexcept {
  const bool ready = this->va_has_api_connection() && !this->is_va_running();
  if (!begin_dictation_session_state(target, ready, ::esphome::millis())) {
    ui_bridge().schedule_disp_update();
    return;
  }
  this->apply_power_policy();
  this->start_sync_audio_hw_(kHwHintCaptureMute, AudioHwCont::StartDictationVa);
}

// ==============================================================================
// Online Art & Camera Fetchers
// ==============================================================================

void LatterRuntime::fetch_remote_art_debounced() noexcept {
  this->cancel_scheduled_timeout(kTimeoutFetchRemoteArtId);
  this->remote_art_wait_stage_ = 0U;
  this->fetch_remote_art_pending_ = true;
  const auto &rem = this->online_imgs_[static_cast<size_t>(OnlineImgSlot::RemoteAlbum)];
  const int rem_w = (rem.width_fn != nullptr) ? rem.width_fn(rem.ctx) : 0;
  const bool cold = (rem_w == 0) && runtime_state().music.loaded_art_url.empty();
  const uint32_t delay_ms = cold ? 0U : 650U;
  if (delay_ms == 0U) {
    this->execute_remote_art_fetch_check_();
  } else {
    this->schedule_timeout(kTimeoutFetchRemoteArtId, delay_ms, [this]() {
      this->execute_remote_art_fetch_check_();
    });
  }
}

void LatterRuntime::execute_remote_art_fetch_check_() noexcept {
  if (media_state().is_local && this->is_local_mp_playing()) {
    this->remote_art_wait_stage_ = 1U;
    this->remote_art_wait_ms_ = ::esphome::millis();
    return;
  }
  this->fetch_remote_art_pending_ = false;
  const uint32_t now_ms = ::esphome::millis();
  const auto &rs = runtime_state();
  const auto &ms = media_state();
  if (is_inflight_download_busy(rs.music.inflight_art_url, this->inflight_art_started_ms_, now_ms)) {
    return;
  }
  const auto &rem = this->online_imgs_[static_cast<size_t>(OnlineImgSlot::RemoteAlbum)];
  const bool loaded = rem.width_fn != nullptr && rem.width_fn(rem.ctx) > 0;
  if (!can_fetch_online_art_now(rs, true) || (rs.nav.gui_page != PageId::MUSIC) ||
      (std::string_view(pref_album_art_style_cstr()) == "None") || rs.voice.active ||
      !rs.voice.status_text.empty() || (ms.is_local && this->local_album_art_w() > 0) ||
      ms.art_url.empty() || (ms.art_url == rs.music.loaded_art_url)) {
    return;
  }
  ui_bridge().prepare_online_art_psram_if_cold(loaded);
  if (!can_start_online_art_fetch(loaded)) return;
  runtime_state().music.inflight_art_url = ms.art_url;
  this->inflight_art_started_ms_ = (now_ms != 0U) ? now_ms : 1U;
  if (rem.set_url_and_update_fn != nullptr) {
    rem.set_url_and_update_fn(rem.ctx, runtime_state().music.inflight_art_url);
  }
}

void LatterRuntime::step_remote_art_wait_(uint32_t now_ms) noexcept {
  if (this->remote_art_wait_stage_ == 1U) {
    if (!this->is_local_mp_playing() ||
        (monotonic_elapsed_ms(now_ms, this->remote_art_wait_ms_) >= 2500U)) {
      this->remote_art_wait_stage_ = 2U;
      this->remote_art_wait_ms_ = now_ms;
    }
  } else if (this->remote_art_wait_stage_ == 2U) {
    if (monotonic_elapsed_ms(now_ms, this->remote_art_wait_ms_) >= 250U) {
      this->remote_art_wait_stage_ = 0U;
      this->fetch_remote_art_pending_ = false;
      const auto &rs = runtime_state();
      const auto &ms = media_state();
      if (is_inflight_download_busy(
              rs.music.inflight_art_url, this->inflight_art_started_ms_, now_ms)) {
        return;
      }
      const auto &rem = this->online_imgs_[static_cast<size_t>(OnlineImgSlot::RemoteAlbum)];
      const bool loaded = rem.width_fn != nullptr && rem.width_fn(rem.ctx) > 0;
      if (!can_fetch_online_art_now(rs, true) || (rs.nav.gui_page != PageId::MUSIC) ||
          (std::string_view(pref_album_art_style_cstr()) == "None") || rs.voice.active ||
          !rs.voice.status_text.empty() || (ms.is_local && this->local_album_art_w() > 0) ||
          ms.art_url.empty() || (ms.art_url == rs.music.loaded_art_url)) {
        return;
      }
      ui_bridge().prepare_online_art_psram_if_cold(loaded);
      if (!can_start_online_art_fetch(loaded)) return;
      runtime_state().music.inflight_art_url = ms.art_url;
      this->inflight_art_started_ms_ = (now_ms != 0U) ? now_ms : 1U;
      if (rem.set_url_and_update_fn != nullptr) {
        rem.set_url_and_update_fn(rem.ctx, runtime_state().music.inflight_art_url);
      }
    }
  }
}

void LatterRuntime::stop_remote_art_fetch() noexcept {
  this->cancel_scheduled_timeout(kTimeoutFetchRemoteArtId);
  this->fetch_remote_art_pending_ = false;
  this->remote_art_wait_stage_ = 0U;
}

void LatterRuntime::fetch_wallpaper_debounced() noexcept {
  this->cancel_scheduled_timeout(kTimeoutFetchWallpaperId);
  const bool cold =
      !this->home_wallpaper_loaded() && runtime_state().music.loaded_wallpaper_url.empty();
  if (cold) {
    this->execute_wallpaper_fetch_check_();
  } else {
    this->schedule_timeout(kTimeoutFetchWallpaperId, 500U, [this]() {
      this->execute_wallpaper_fetch_check_();
    });
  }
}

void LatterRuntime::execute_wallpaper_fetch_check_() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  const auto &rs = runtime_state();
  const auto &ac = area_ctx_state();
  if (is_inflight_download_busy(
          rs.music.inflight_wallpaper_url, this->inflight_wp_started_ms_, now_ms)) {
    return;
  }
  const bool loaded = this->home_wallpaper_loaded();
  bool can_go = can_fetch_online_art_now(rs, true) && !rs.voice.active &&
                rs.voice.status_text.empty() && !this->is_local_mp_playing() &&
                !ac.wallpaper_url.empty() && !is_day_night_sky_wallpaper_url(ac.wallpaper_url) &&
                (ac.wallpaper_url != rs.music.loaded_wallpaper_url);
  if (can_go) {
    ui_bridge().prepare_online_art_psram_if_cold(loaded);
    can_go = can_start_online_art_fetch(loaded);
  }
  if (!can_go) {
    if (clear_boot_sync_wallpaper_pending(now_ms)) {
      this->on_boot_sync_settled(now_ms);
    }
    return;
  }
  runtime_state().music.inflight_wallpaper_url = ac.wallpaper_url;
  this->inflight_wp_started_ms_ = (now_ms != 0U) ? now_ms : 1U;
  const auto &wp = this->online_imgs_[static_cast<size_t>(OnlineImgSlot::HomeWallpaper)];
  if (wp.set_url_and_update_fn != nullptr) {
    wp.set_url_and_update_fn(wp.ctx, runtime_state().music.inflight_wallpaper_url);
  }
}

void LatterRuntime::stop_wallpaper_fetch() noexcept {
  this->cancel_scheduled_timeout(kTimeoutFetchWallpaperId);
}

void LatterRuntime::fetch_screensaver_photo_now() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  auto &rs = runtime_state();
  const auto &ac = area_ctx_state();
  if (is_inflight_download_busy(
          rs.music.inflight_screensaver_photo_url, this->inflight_ss_started_ms_, now_ms)) {
    return;
  }
  const bool ss_loaded = this->screensaver_photo_loaded();
  const bool wp_loaded = this->home_wallpaper_loaded();
  if (!can_fetch_online_art_now(rs, false) || (rs.nav.display_power_state != 1) ||
      rs.voice.active || !rs.voice.status_text.empty() || this->is_local_mp_playing() ||
      (std::string_view(effective_screensaver_style_cstr(
           persisted_prefs(), rs, now_ms)) != "Photo Frame") ||
      ac.screensaver_photo_url.empty() ||
      (ac.screensaver_photo_url == rs.music.loaded_screensaver_photo_url && ss_loaded) ||
      ui_bridge().can_reuse_wallpaper_for_photo_frame(
          ac.screensaver_photo_url, rs.music.loaded_wallpaper_url, wp_loaded)) {
    return;
  }
  ui_bridge().prepare_online_art_psram_if_cold(ss_loaded);
  if (!can_start_online_art_fetch(ss_loaded)) {
    if (!ss_loaded) {
      rs.music.screensaver_photo_failed = true;
      this->sync_display_brightness(false);
      ui_bridge().mark_dirty_full();
      ui_bridge().schedule_disp_update();
    }
    return;
  }
  rs.music.inflight_screensaver_photo_url = ac.screensaver_photo_url;
  this->inflight_ss_started_ms_ = (now_ms != 0U) ? now_ms : 1U;
  const auto &ss = this->online_imgs_[static_cast<size_t>(OnlineImgSlot::ScreensaverPhoto)];
  if (ss.set_url_and_update_fn != nullptr) {
    ss.set_url_and_update_fn(ss.ctx, rs.music.inflight_screensaver_photo_url);
  }
}

void LatterRuntime::fetch_screensaver_photo_debounced() noexcept {
  this->schedule_timeout(kTimeoutFetchSsPhotoId, 250U, [this]() {
    this->fetch_screensaver_photo_now();
  });
}

void LatterRuntime::release_screensaver_photo_art() noexcept {
  this->cancel_scheduled_timeout(kTimeoutFetchSsPhotoId);
  ui_bridge().release_screensaver_photo_art_buf();
  auto &rs = runtime_state();
  rs.music.loaded_screensaver_photo_url.clear();
  rs.music.screensaver_photo_failed = false;
}

void LatterRuntime::fetch_camera_snapshot() noexcept {
  this->schedule_camera_snapshot_fetch_(80U);
}

void LatterRuntime::schedule_camera_snapshot_fetch_(uint32_t delay_ms) noexcept {
  this->schedule_timeout(kTimeoutFetchCamSnapId, delay_ms, [this]() {
    auto &rs = runtime_state();
    const auto &ab = rs.alert;
    if (!can_fetch_online_art_now(rs, true) || !ab.active || ab.camera_url.empty()) return;
    if (alert_snapshot_fetch_should_defer(
            this->audio_hw_stage_ != AudioHwStage::Idle,
            this->sound_stage_ == SoundStage::ChimeWaitPlayStart,
            ::esphome::millis(), ab.start_ms)) {
      this->schedule_camera_snapshot_fetch_(60U);
      return;
    }
    const bool loaded = this->camera_snapshot_loaded();
    ui_bridge().prepare_online_art_psram_if_cold(loaded);
    if (!can_start_online_art_fetch(loaded)) return;
    rs.cameras.inflight_snapshot_url.clear();
    rs.cameras.inflight_snapshot_entity.clear();
    rs.cameras.inflight_snapshot_is_grid = false;
    const auto &cam = this->online_imgs_[static_cast<size_t>(OnlineImgSlot::CameraSnapshot)];
    if (cam.set_url_and_update_fn != nullptr) {
      cam.set_url_and_update_fn(cam.ctx, ab.camera_url);
    }
  });
}

void LatterRuntime::fetch_on_demand_camera() noexcept {
  this->schedule_timeout(kTimeoutFetchOnDemandCamId, 15U, [this]() {
    auto &rs = runtime_state();
    const uint32_t now_snap_ms = ::esphome::millis();
    last_cam_live_fetch_ms() = now_snap_ms;
    const auto &cs = cameras_state();
    const auto &prefs = persisted_prefs();
    rs.cameras.inflight_snapshot_url.clear();
    rs.cameras.inflight_snapshot_entity.clear();
    rs.cameras.inflight_snapshot_is_grid = false;
    const bool ss_cam = is_screensaver_camera_active(rs, prefs, cs, now_snap_ms);
    if (!can_fetch_online_art_now(rs, !ss_cam) || (!is_camera_view_active(rs) && !ss_cam)) return;
    auto &ui = ui_bridge();
    const int sw = ui.screen_w();
    const int sh = ui.screen_h();
    if (ss_cam) {
      const auto sel = resolve_screensaver_camera_targets(
          cs.records, cs.screensaver_cameras, prefs.screensaver_camera_layout);
      if (sel.count <= 0) return;
      if (sel.is_grid && !cs.camera_stream_url.empty()) {
        uint16_t req_w = 0, req_h = 0;
        resolve_camera_stream_dims(sw, sh, LATTER_ROUND_DISPLAY != 0, /*is_grid=*/true,
                                   LATTER_HAS_HW_JPEG != 0, /*low_bw=*/false, req_w, req_h,
                                   /*rot90=*/false, /*fill=*/true, sw, sh);
        rs.cameras.inflight_snapshot_is_grid = true;
        rs.cameras.inflight_snapshot_grid_page = -1;
        rs.cameras.inflight_snapshot_fill = true;
        rs.cameras.inflight_snapshot_rot90 = false;
        rs.cameras.inflight_snapshot_url = build_camera_grid_snapshot_url(
            cs.camera_stream_url, sel.entity_ids, sel.count, req_w, req_h, /*fill=*/true,
            now_snap_ms);
      } else {
        const bool eff_fill = (prefs.camera_framing == 1U);
        rs.cameras.inflight_snapshot_is_grid = false;
        rs.cameras.inflight_snapshot_entity = sel.entity_ids[0];
        rs.cameras.inflight_snapshot_fill = eff_fill;
        rs.cameras.inflight_snapshot_rot90 = false;
        rs.cameras.inflight_snapshot_url = build_camera_snapshot_url(
            cs.camera_snapshot_url, sel.entity_ids[0], eff_fill, false, now_snap_ms);
      }
    } else {
      const auto &cams = resolved_camera_records(cs);
      const int cam_cnt = static_cast<int>(cams.size());
      if (rs.cameras.tab == CamerasTab::GRID && cam_cnt > 1 && !cs.camera_stream_url.empty()) {
        const int total_pg = std::max(1, (cam_cnt + 3) / 4);
        rs.cameras.grid_page = std::clamp(rs.cameras.grid_page, 0, total_pg - 1);
        int fw = sw, fh = sh;
        ui.compute_camera_grid_frame_dims(total_pg > 1, fw, fh);
        uint16_t req_w = 0, req_h = 0;
        resolve_camera_stream_dims(sw, sh, LATTER_ROUND_DISPLAY != 0, /*is_grid=*/true,
                                   LATTER_HAS_HW_JPEG != 0, /*low_bw=*/false, req_w, req_h,
                                   /*rot90=*/false, /*fill=*/true, fw, fh);
        const int pg_start = rs.cameras.grid_page * 4;
        std::string ents[4];
        int vis_cnt = 0;
        for (int q = 0; q < 4 && (pg_start + q) < cam_cnt; ++q) {
          ents[vis_cnt++] = cams[static_cast<size_t>(pg_start + q)].entity_id;
        }
        rs.cameras.inflight_snapshot_is_grid = true;
        rs.cameras.inflight_snapshot_grid_page = rs.cameras.grid_page;
        rs.cameras.inflight_snapshot_fill = true;
        rs.cameras.inflight_snapshot_rot90 = false;
        rs.cameras.inflight_snapshot_url = build_camera_grid_snapshot_url(
            cs.camera_stream_url, ents, vis_cnt, req_w, req_h, /*fill=*/true, now_snap_ms);
      } else {
        const bool eff_rot90 =
            (rs.cameras.tab == CamerasTab::CAROUSEL) ? false : cam_landscape_mode();
        rs.cameras.inflight_snapshot_entity =
            resolve_active_carousel_camera_id(cs.records, cs.camera_snapshot_url);
        rs.cameras.inflight_snapshot_fill = rs.cameras.effective_fill(prefs);
        rs.cameras.inflight_snapshot_rot90 = eff_rot90;
        rs.cameras.inflight_snapshot_url =
            build_carousel_camera_url(cs.camera_snapshot_url, cs.records, now_snap_ms);
      }
    }
    if (rs.cameras.inflight_snapshot_url.empty()) return;
    const bool loaded = this->camera_snapshot_loaded();
    ui.prepare_online_art_psram_if_cold(loaded);
    if (!can_start_online_art_fetch(loaded)) {
      cam_download_in_progress() = false;
      cam_error_backoff_until_ms() = ::esphome::millis() + 3000U;
      return;
    }
    cam_download_in_progress() = true;
    const auto &cam = this->online_imgs_[static_cast<size_t>(OnlineImgSlot::CameraSnapshot)];
    if (cam.set_url_and_update_fn != nullptr) {
      cam.set_url_and_update_fn(cam.ctx, rs.cameras.inflight_snapshot_url);
    }
  });
}

void LatterRuntime::release_hidden_camera() noexcept {
  this->schedule_timeout(kTimeoutReleaseHiddenCamId, 1U, []() {
    auto &rs = runtime_state();
    const auto &prefs = persisted_prefs();
    const auto &cs = cameras_state();
    const bool ss_cam = is_screensaver_camera_active(rs, prefs, cs, ::esphome::millis());
    const bool ss_snap_ok = ss_cam && screensaver_camera_uses_snapshots(rs, prefs, cs);
    const bool live_superseded = video_client().has_frame() && !ss_snap_ok &&
                                 prefs.camera_stream_mode != 2U && !cs.camera_stream_url.empty();
    if ((!rs.alert.active && !is_camera_view_active(rs) && !ss_snap_ok) || live_superseded) {
      cam_download_in_progress() = false;
      rs.alert.loaded_camera_url.clear();
      rs.cameras.inflight_snapshot_url.clear();
      rs.cameras.inflight_snapshot_entity.clear();
      rs.cameras.loaded_snapshot_entity.clear();
      rs.cameras.loaded_snapshot_is_grid = false;
      ui_bridge().release_camera_snapshot_art();
    }
  });
}

void LatterRuntime::sync_camera_stream() noexcept {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &cs = cameras_state();
  auto &ui = ui_bridge();
  const uint32_t now_sync_ms = ::esphome::millis();
  rs.cameras.last_stream_sync_ms = now_sync_ms;

  const bool stream_vis = is_camera_stream_visible(rs, ui.is_pin_pad_open(), now_sync_ms);
  const bool live_popup = rs.alert.active && rs.cameras.doorbell_live_popup_active;
  const bool app_live = is_camera_view_active(rs) && !rs.cameras.quick_reply_open &&
                        (prefs.camera_stream_mode != 2U);
  const bool ss_live = is_screensaver_camera_active(rs, prefs, cs, now_sync_ms) &&
                       !screensaver_camera_uses_snapshots(rs, prefs, cs);
  if (!stream_vis || (!live_popup && !app_live && !ss_live) || cs.camera_stream_url.empty()) {
    video_client().stop();
    return;
  }

  const bool is_hw_jpeg = (LATTER_HAS_HW_JPEG != 0);
  const bool is_round = (LATTER_ROUND_DISPLAY != 0);
  const bool low_bw = (prefs.camera_stream_mode == 1U);
  const bool on_battery = (LATTER_HAS_BATTERY != 0) && !rs.hw_usb_connected;
  const bool audio_busy = intercom_call_busy();
  const int sw = ui.screen_w();
  const int sh = ui.screen_h();
  uint16_t req_w = 0, req_h = 0;
  std::string url;

  if (live_popup) {
    resolve_camera_stream_dims(sw, sh, is_round, false, is_hw_jpeg, low_bw, req_w, req_h);
    const uint8_t fps =
        resolve_camera_stream_fps(is_hw_jpeg, false, low_bw, audio_busy, on_battery);
    const std::string ent = !rs.alert.camera_entity.empty()
                                ? rs.alert.camera_entity
                                : resolve_active_carousel_camera_id(cs.records, rs.alert.camera_url);
    url = build_camera_single_stream_url(cs.camera_stream_url, ent, req_w, req_h, fps, false, false);
  } else if (ss_live) {
    const auto sel = resolve_screensaver_camera_targets(
        cs.records, cs.screensaver_cameras, prefs.screensaver_camera_layout);
    if (sel.count > 0) {
      if (sel.is_grid) {
        resolve_camera_stream_dims(sw, sh, is_round, true, is_hw_jpeg, low_bw, req_w, req_h, false,
                                   true, sw, sh);
        const uint8_t fps =
            resolve_camera_stream_fps(is_hw_jpeg, true, low_bw, audio_busy, on_battery);
        url = build_camera_grid_stream_url(cs.camera_stream_url, sel.entity_ids, sel.count, req_w,
                                           req_h, fps, true);
      } else {
        const bool eff_fill = (prefs.camera_framing == 1U);
        resolve_camera_stream_dims(sw, sh, is_round, false, is_hw_jpeg, low_bw, req_w, req_h, false,
                                   eff_fill);
        const uint8_t fps =
            resolve_camera_stream_fps(is_hw_jpeg, false, low_bw, audio_busy, on_battery);
        url = build_camera_single_stream_url(cs.camera_stream_url, sel.entity_ids[0], req_w, req_h,
                                             fps, eff_fill, false);
      }
    }
  } else if (rs.cameras.tab == CamerasTab::GRID && count_configured_cameras(cs) > 1) {
    const auto &cams = resolved_camera_records(cs);
    const int cam_cnt = static_cast<int>(cams.size());
    if (cam_cnt > 1) {
      const int total_pg = std::max(1, (cam_cnt + 3) / 4);
      rs.cameras.grid_page = std::clamp(rs.cameras.grid_page, 0, total_pg - 1);
      int fw = sw, fh = sh;
      ui.compute_camera_grid_frame_dims(total_pg > 1, fw, fh);
      resolve_camera_stream_dims(sw, sh, is_round, true, is_hw_jpeg, low_bw, req_w, req_h, false,
                                 true, fw, fh);
      const uint8_t fps =
          resolve_camera_stream_fps(is_hw_jpeg, true, low_bw, audio_busy, on_battery);
      const int pg_start = rs.cameras.grid_page * 4;
      std::string ents[4];
      int vis_cnt = 0;
      for (int q = 0; q < 4 && (pg_start + q) < cam_cnt; ++q) {
        ents[vis_cnt++] = cams[static_cast<size_t>(pg_start + q)].entity_id;
      }
      url = build_camera_grid_stream_url(cs.camera_stream_url, ents, vis_cnt, req_w, req_h, fps,
                                         true);
    }
  } else {
    const bool eff_fill = rs.cameras.effective_fill(prefs);
    const bool eff_rot90 =
        (rs.cameras.tab == CamerasTab::CAROUSEL) ? false : rs.cameras.landscape_mode;
    resolve_camera_stream_dims(sw, sh, is_round, false, is_hw_jpeg, low_bw, req_w, req_h, eff_rot90,
                               eff_fill);
    const uint8_t fps =
        resolve_camera_stream_fps(is_hw_jpeg, false, low_bw, audio_busy, on_battery);
    const std::string ent = resolve_active_carousel_camera_id(cs.records, cs.camera_snapshot_url);
    url = build_camera_single_stream_url(cs.camera_stream_url, ent, req_w, req_h, fps, eff_fill,
                                         eff_rot90);
  }

  if (url.empty()) {
    video_client().stop();
    return;
  }
  if (this->camera_snapshot_loaded()) ui.release_camera_snapshot_art();
  rs.alert.loaded_camera_url.clear();
  rs.cameras.loaded_snapshot_entity.clear();
  rs.cameras.loaded_snapshot_is_grid = false;
  ui.prepare_camera_stream_psram(req_w, req_h);
  this->ensure_ui_anim_poller();
  video_client().start(url, req_w, req_h);
}

void LatterRuntime::stop_camera_stream() noexcept { video_client().stop(); }

void LatterRuntime::stop_and_release_all_fetchers(bool keep_wallpaper) noexcept {
  this->stop_remote_art_fetch();
  this->stop_wallpaper_fetch();
  this->cancel_scheduled_timeout(kTimeoutFetchSsPhotoId);
  this->cancel_scheduled_timeout(kTimeoutFetchCamSnapId);
  this->cancel_scheduled_timeout(kTimeoutFetchOnDemandCamId);
  auto &rs = runtime_state();
  cam_download_in_progress() = false;
  this->inflight_art_started_ms_ = 0U;
  this->inflight_ss_started_ms_ = 0U;
  rs.music.inflight_art_url.clear();
  rs.music.loaded_art_url.clear();
  rs.music.inflight_screensaver_photo_url.clear();
  rs.music.loaded_screensaver_photo_url.clear();
  rs.alert.loaded_camera_url.clear();
  rs.cameras.inflight_snapshot_url.clear();
  rs.cameras.inflight_snapshot_entity.clear();
  rs.cameras.loaded_snapshot_entity.clear();
  rs.cameras.loaded_snapshot_is_grid = false;
  auto &ui = ui_bridge();
  ui.release_remote_album_art();
  this->release_screensaver_photo_art();
  ui.release_camera_snapshot_art();
  if (!keep_wallpaper) {
    this->inflight_wp_started_ms_ = 0U;
    rs.music.inflight_wallpaper_url.clear();
    rs.music.loaded_wallpaper_url.clear();
    ui.release_home_wallpaper_art();
  }
}

// ==============================================================================
// HAL Hardware Event Callbacks (PMU, PWR Key, IMU)
// ==============================================================================

void LatterRuntime::on_pwr_key_press(uint32_t now_ms) noexcept {
  auto &s = runtime_state();
  if (s.nav.ota_in_progress) {
    pwr_key_wake_consumed() = true;
    return;
  }
  if (s.nav.is_hibernating) {
    pwr_key_wake_consumed() = true;
    if (s.nav.hibernate_countdown_val > 0) {
      s.nav.is_hibernating = false;
      s.nav.hibernate_countdown_val = 0;
      this->power_stage_ = PowerStage::Idle;
      hibernate_ui_prepared() = false;
      battery_model().hib_reason = HibernateReason::OTHER;
      note_wake_reason(WakeReason::CROWN);
      this->wake_to_active();
    }
    return;
  }
  const bool dcs_not_awake = panel_dcs_state().phase != PanelDcsState::AWAKE;
  const bool wake_guard_active =
      (last_screen_wake_ms() != 0U) && ((now_ms - last_screen_wake_ms()) < 300U);
  if (s.nav.display_power_state != 0 || !this->panel_is_on() || dcs_not_awake) {
    pwr_key_wake_consumed() = true;
    note_wake_reason(WakeReason::CROWN);
    this->wake_to_active();
  } else if (wake_guard_active) {
    pwr_key_wake_consumed() = true;
  } else {
    pwr_key_wake_consumed() = false;
  }
  this->pwr_key_watch_active_ = true;
  this->schedule_timeout(kTimeoutPwrKeyLongPressId, 1000U, [this]() {
    this->pwr_key_watch_active_ = false;
    this->handle_crown_button_press_(true, ::esphome::millis());
  });
}

void LatterRuntime::on_pwr_key_release(uint32_t now_ms) noexcept {
  if (this->pwr_key_watch_active_) {
    this->pwr_key_watch_active_ = false;
    this->cancel_scheduled_timeout(kTimeoutPwrKeyLongPressId);
    if (pwr_key_wake_consumed()) {
      pwr_key_wake_consumed() = false;
      return;
    }
    this->handle_crown_button_press_(false, now_ms);
  } else {
    pwr_key_wake_consumed() = false;
  }
}

void LatterRuntime::handle_crown_button_press_(bool is_long, uint32_t now_c) noexcept {
  if (now_c - this->last_crown_press_ms_ < 150U) return;
  this->last_crown_press_ms_ = now_c;
  auto &rs = runtime_state();
  auto &ui = ui_bridge();

  if (rs.nav.is_hibernating) {
    if (rs.nav.hibernate_countdown_val > 0) {
      rs.nav.is_hibernating = false;
      rs.nav.hibernate_countdown_val = 0;
      this->power_stage_ = PowerStage::Idle;
      hibernate_ui_prepared() = false;
      battery_model().hib_reason = HibernateReason::OTHER;
      note_wake_reason(WakeReason::CROWN);
      this->wake_to_active();
    }
    return;
  }

  if (is_long) {
    pwr_key_wake_consumed() = false;
    if (rs.nav.ota_in_progress || rs.nav.is_hibernating || rs.alarms.ringing ||
        rs.timers.ringing || rs.alarms.find_my_active || rs.alert.active ||
        ui.is_pin_pad_open() || shortcut_confirm_state().open) {
      return;
    }
    if (rs.voice.active || !rs.voice.status_text.empty()) {
      this->cancel_va();
    }
    if (!this->panel_is_on() || rs.nav.display_power_state != 0) {
      note_wake_reason(WakeReason::CROWN);
      this->wake_to_active();
    }
    rs.nav.open_quick_actions();
    ui.set_last_touch_ms((now_c != 0U) ? now_c : 1U);
    display_lifecycle().note_activity(now_c);
    ui.mark_dirty_full();
    ui.schedule_disp_update();
    return;
  }

  if (rs.alarms.ringing) {
    const auto now = this->current_time();
    timer_alarm_controller().snooze_active_alarm(now.valid, now.valid ? now.epoch : 0U, now_c);
    this->stop_alarm_sound();
    ui.schedule_disp_update();
    display_lifecycle().note_activity(now_c);
    return;
  }
  if (rs.timers.ringing || rs.alarms.find_my_active || rs.alert.active) {
    if (rs.alert.active) {
      if (alert_dismiss_grace_active(now_c, rs.alert.start_ms)) return;
      this->dismiss_notification(now_c, AlertDismissReason::Button);
      return;
    }
    (void)handle_device_cmd_dismiss_ringing(now_c);
    this->stop_alarm_sound();
    this->sync_display_brightness(false);
    ui.schedule_disp_update();
    display_lifecycle().note_activity(now_c);
    return;
  }
  if (!this->panel_is_on() || rs.nav.display_power_state != 0) {
    note_wake_reason(WakeReason::CROWN);
    this->wake_to_active();
    return;
  }
  if (rs.voice.active || !rs.voice.status_text.empty()) {
    this->cancel_va();
    return;
  }
  if (rs.nav.quick_actions_open) {
    rs.nav.clear_quick_actions();
    ui.set_last_touch_ms((now_c != 0U) ? now_c : 1U);
    display_lifecycle().note_activity(now_c);
    ui.mark_dirty_full();
    ui.schedule_disp_update();
    return;
  }
  if (ui.on_hardware_button(HardwareButtonKind::CrownShort, now_c)) {
    return;
  }
  this->turn_screen_off();
}

void LatterRuntime::on_usb_power_changed(bool vbus, uint32_t now_ms) noexcept {
  auto &s = runtime_state();
  auto &usb = this->batt_bs_[0];
  if (usb.publish_fn != nullptr) {
    const bool has_st = usb.has_state_fn != nullptr && usb.has_state_fn(usb.ctx);
    const bool cur = usb.state_fn != nullptr && usb.state_fn(usb.ctx);
    if (!has_st || cur != vbus) usb.publish_fn(usb.ctx, vbus);
  }
  if (s.nav.display_power_state == 0) {
    display_lifecycle().note_activity(now_ms);
  }
  if (s.nav.display_power_state == 1) {
    const auto &p_usb = persisted_prefs();
    const auto &cs_usb = cameras_state();
    bool turned_off = false;
    if (!vbus) {
      const auto usb_plan = plan_standby_transition(
          StandbyTrigger::UsbUnplug, LATTER_IS_STATIONARY != 0, false, p_usb.screensaver_mode,
          p_usb.bedtime_active, pref_bedtime_display_cstr(p_usb),
          effective_screensaver_style_cstr(p_usb, s, now_ms));
      if (usb_plan.outcome == StandbyOutcome::TurnScreenOff) {
        this->turn_screen_off();
        turned_off = true;
      }
    }
    if (!turned_off && is_screensaver_camera_active(s, p_usb, cs_usb, now_ms)) {
      if (!vbus) {
        this->sync_camera_stream();
        this->fetch_on_demand_camera();
      } else if (!screensaver_camera_uses_snapshots(s, p_usb, cs_usb)) {
        this->sync_camera_stream();
      }
    }
  } else if (s.nav.display_power_state == 2) {
    if (!vbus) {
      display_lifecycle().on_usb_unplugged_standby(
          now_ms, s.nav.display_power_state, s.nav.sleep_start_time);
    }
    this->sync_audio_hw(kHwHintNone);
  }
  this->apply_power_policy();
}

void LatterRuntime::on_battery_status_updated(bool charging, const char *charge_state_text,
                                              uint32_t now_ms) noexcept {
  auto &chg = this->batt_bs_[1];
  if (chg.publish_fn != nullptr) {
    const bool has_st = chg.has_state_fn != nullptr && chg.has_state_fn(chg.ctx);
    const bool cur = chg.state_fn != nullptr && chg.state_fn(chg.ctx);
    if (!has_st || cur != charging) chg.publish_fn(chg.ctx, charging);
  }
  if (charge_state_text != nullptr && std::strcmp(charge_state_text, this->last_chg_text_) != 0) {
    std::snprintf(this->last_chg_text_, sizeof(this->last_chg_text_), "%s", charge_state_text);
    if (this->batt_chg_text_.publish_fn != nullptr) {
      this->batt_chg_text_.publish_fn(this->batt_chg_text_.ctx, charge_state_text);
    }
  }
  auto &s = runtime_state();
  auto &bm = battery_model();
  if (bm.low_notice_pending && s.nav.display_power_state == 0 && !s.alert.active &&
      !s.nav.is_hibernating && !s.voice.active && !s.alarms.ringing && !s.timers.ringing &&
      !is_camera_view_active(s)) {
    bm.low_notice_pending = false;
    char msg[48];
    std::snprintf(msg, sizeof(msg), "%.0f%% left. Charge soon.", bm.soc_display);
    trigger_alert_banner("Battery Low", msg, "warning", 10, "", 0, now_ms, false, s.alert);
    s.alert.loaded_camera_url.clear();
    ui_bridge().release_camera_snapshot_art();
    display_lifecycle().note_activity(now_ms);
    ui_bridge().schedule_disp_update();
  }
}

void LatterRuntime::on_battery_sample_updated(bool cutoff, uint32_t /*now_ms*/) noexcept {
  auto &s = runtime_state();
  auto &bm = battery_model();
  this->update_battery_level_sensor();
  if (bm.vraw_mv > 0) {
    const float volts = static_cast<float>(bm.vraw_mv) / 1000.0f;
    s.hw_batt_voltage = volts;
    auto &bv = this->batt_fs_[1];
    if (bv.publish_fn != nullptr) bv.publish_fn(bv.ctx, volts);
  }
  auto &bl = this->batt_bs_[2];
  if (bl.publish_fn != nullptr) {
    const bool has_st = bl.has_state_fn != nullptr && bl.has_state_fn(bl.ctx);
    const bool cur = bl.state_fn != nullptr && bl.state_fn(bl.ctx);
    if (!has_st || cur != bm.low) bl.publish_fn(bl.ctx, bm.low);
  }
  if (bm.low && !this->low_batt_logged_) {
    ESP_LOGW("PROF", "[PROF:POWER] trig=LOW_BATT vraw=%dmV vrest=%dmV soc=%.0f%%", bm.vraw_mv,
             bm.vrest_mv, bm.soc_display);
  }
  this->low_batt_logged_ = bm.low;
  if (cutoff && !s.nav.ota_in_progress &&
      !(s.nav.is_hibernating && s.nav.hibernate_countdown_val == 0)) {
    ESP_LOGW("PROF", "[PROF:POWER] trig=CRITICAL_BATT vraw=%dmV vrest=%dmV soc=%.0f%% -> hibernate",
             bm.vraw_mv, bm.vrest_mv, bm.soc_display);
    this->start_instant_hibernation(HibernateReason::CRITICAL);
  }
}

void LatterRuntime::update_battery_level_sensor() noexcept {
  const auto &bm = battery_model();
  auto &bl = this->batt_fs_[0];
  if (!std::isnan(bm.soc_display)) {
    const float lvl = std::round(bm.soc_display);
    runtime_state().hw_batt_level = lvl;
    if (bl.publish_fn != nullptr) bl.publish_fn(bl.ctx, lvl);
  } else {
    runtime_state().hw_batt_level = NAN;
    if (bl.publish_fn != nullptr && bl.has_state_fn != nullptr && bl.has_state_fn(bl.ctx) &&
        bl.state_fn != nullptr && !std::isnan(bl.state_fn(bl.ctx))) {
      bl.publish_fn(bl.ctx, NAN);
    }
  }
}

void LatterRuntime::on_imu_wom_wake(uint32_t now_ms) noexcept {
  if (runtime_state().nav.display_power_state == 2) {
    raise_to_wake().arm_from_wom(now_ms);
  }
  this->apply_power_policy();
}

void LatterRuntime::on_motion_poller_changed(bool active) noexcept {
  this->motion_poller_active_ = active;
}

// ==============================================================================
// Non-Blocking FSM Steppers & Periodic Ticks
// ==============================================================================

void LatterRuntime::step_audio_hw_fsm_(uint32_t now_ms) noexcept {
  switch (this->audio_hw_stage_) {
    case AudioHwStage::Idle:
      return;
    case AudioHwStage::WaitSpeakerStart: {
      const bool spk_run =
          this->phys_spk_.is_running_fn != nullptr &&
          this->phys_spk_.is_running_fn(this->phys_spk_.ctx);
      if (spk_run || (monotonic_elapsed_ms(now_ms, this->audio_hw_stage_ms_) >= 200U)) {
        this->audio_hw_stage_ = AudioHwStage::WaitPaBiasSettle;
        this->audio_hw_stage_ms_ = now_ms;
      }
      return;
    }
    case AudioHwStage::WaitPaBiasSettle:
      if (monotonic_elapsed_ms(now_ms, this->audio_hw_stage_ms_) < 30U) return;
      this->audio_hw_desired_ =
          resolve_audio_hw_state(now_ms, capture_audio_hw_snapshot(), this->audio_hw_flags_);
      if (!audio_codec_wake_retry_pending() && this->audio_hw_desired_.speaker_path_on) {
        if (this->spk_en_.turn_on_fn != nullptr) this->spk_en_.turn_on_fn(this->spk_en_.ctx);
        if (!this->audio_hw_desired_.dac_muted) {
          this->sync_output_volume(this->audio_hw_desired_.volume_mode_hint);
          hal::hal_audio_codec().set_dac_mute(false);
        }
      }
      this->finish_audio_hw_mww_stage_(now_ms);
      return;
    case AudioHwStage::WaitMwwAdcSettle:
      if (monotonic_elapsed_ms(now_ms, this->audio_hw_stage_ms_) < 25U) return;
      this->apply_wake_word_sensitivities();
      if (this->mww_start_guard_.can_start(this->is_mww_running(), now_ms) &&
          should_wake_word_run(now_ms, capture_audio_hw_snapshot())) {
        if (this->mww_.start_fn != nullptr) {
          this->mww_.start_fn(this->mww_.ctx);
          this->mww_start_guard_.note_started(now_ms);
        }
        this->audio_hw_stage_ = AudioHwStage::WaitMicRunning;
        this->audio_hw_stage_ms_ = now_ms;
        return;
      }
      this->audio_hw_stage_ = AudioHwStage::Idle;
      {
        const AudioHwCont c = this->audio_hw_cont_;
        this->audio_hw_cont_ = AudioHwCont::None;
        this->run_audio_hw_cont_(c);
      }
      return;
    case AudioHwStage::WaitMicRunning: {
      const bool mic_run = this->mic_resampled_.is_running_fn != nullptr &&
                           this->mic_resampled_.is_running_fn(this->mic_resampled_.ctx);
      if (!mic_run && (monotonic_elapsed_ms(now_ms, this->audio_hw_stage_ms_) < 100U)) return;
      hal::hal_audio_codec().latch_adc_csm();
      boot_timing_note(BootMilestone::MWW_ARMED, now_ms);
      if (audio_session().phase() == AudioSessionPhase::Idle) {
        audio_session().note_va_phase(AudioSessionPhase::WakeWordArmed);
      }
      ESP_LOGD("mww", "Wake word detection ARMED (primary='%s', mode='%s')",
               this->primary_wake_word().c_str(), pref_wake_word_mode_cstr());
      this->audio_hw_stage_ = AudioHwStage::Idle;
      {
        const AudioHwCont c = this->audio_hw_cont_;
        this->audio_hw_cont_ = AudioHwCont::None;
        this->run_audio_hw_cont_(c);
      }
      return;
    }
    case AudioHwStage::WaitIntercomMicReady: {
      const auto &ic = intercom_call_state();
      const IntercomDuplexMode mode = parse_intercom_duplex_mode(ic.duplex);
      if (!ic.is_active() || ic.ws_url.empty() ||
          mode == IntercomDuplexMode::Listen || mode == IntercomDuplexMode::Idle) {
        this->audio_hw_stage_ = AudioHwStage::Idle;
        return;
      }
      const uint32_t elapsed = monotonic_elapsed_ms(now_ms, this->audio_hw_stage_ms_);
      if ((this->is_mww_running() || this->is_va_running()) && elapsed < 300U) {
        return;
      }
      if (audio_codecs_just_woke() && elapsed < 25U) {
        return;
      }
      audio_codecs_just_woke() = false;
      if (this->mic_resampled_.set_mute_fn != nullptr) {
        this->mic_resampled_.set_mute_fn(this->mic_resampled_.ctx, false);
      }
      const bool mic_run = this->mic_resampled_.is_running_fn != nullptr &&
                           this->mic_resampled_.is_running_fn(this->mic_resampled_.ctx);
      if (!mic_run && this->mic_resampled_.start_fn != nullptr) {
        this->mic_resampled_.start_fn(this->mic_resampled_.ctx);
      }
      this->intercom_mic_owned_ = true;
      this->audio_hw_stage_ = AudioHwStage::WaitIntercomMicRunning;
      this->audio_hw_stage_ms_ = now_ms;
      return;
    }
    case AudioHwStage::WaitIntercomMicRunning: {
      const auto &ic = intercom_call_state();
      const IntercomDuplexMode mode = parse_intercom_duplex_mode(ic.duplex);
      if (!ic.is_active() || ic.ws_url.empty() ||
          mode == IntercomDuplexMode::Listen || mode == IntercomDuplexMode::Idle) {
        this->audio_hw_stage_ = AudioHwStage::Idle;
        return;
      }
      const bool mic_run = this->mic_resampled_.is_running_fn != nullptr &&
                           this->mic_resampled_.is_running_fn(this->mic_resampled_.ctx);
      if (!mic_run && (monotonic_elapsed_ms(now_ms, this->audio_hw_stage_ms_) < 100U)) return;
      hal::hal_audio_codec().latch_adc_csm();
      this->audio_hw_stage_ = AudioHwStage::Idle;
      return;
    }
  }
}

void LatterRuntime::step_va_drain_fsm_(uint32_t now_ms) noexcept {
  const auto &v = runtime_state().voice;
  switch (this->va_drain_stage_) {
    case VaDrainStage::Idle:
      return;
    case VaDrainStage::WaitAnnounceStart:
      if (this->is_local_mp_announcing() ||
          (monotonic_elapsed_ms(now_ms, this->va_drain_stage_ms_) >= 3000U)) {
        if (!v.active && !cam_call_active() && !cam_listen_active()) {
          this->va_drain_stage_ = VaDrainStage::WaitNotAnnouncing;
          this->va_drain_stage_ms_ = now_ms;
        } else {
          this->va_drain_stage_ = VaDrainStage::Idle;
        }
      }
      return;
    case VaDrainStage::WaitNotAnnouncing:
      if (!this->is_local_mp_announcing() || (!v.active && !v.tts_received) ||
          (monotonic_elapsed_ms(now_ms, this->va_drain_stage_ms_) >= 60000U)) {
        this->va_drain_stage_ = VaDrainStage::WaitAnnMixerDrain;
        this->va_drain_stage_ms_ = now_ms;
      }
      return;
    case VaDrainStage::WaitAnnMixerDrain: {
      const uint32_t timeout_ms = (this->announcement_buffer_s_ + 2U) * 1000U;
      if (!spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Announcement)]) ||
          (!v.active && !v.tts_received) ||
          (monotonic_elapsed_ms(now_ms, this->va_drain_stage_ms_) >= timeout_ms)) {
        this->va_drain_stage_ = VaDrainStage::WaitPhysSpkDrain;
        this->va_drain_stage_ms_ = now_ms;
      }
      return;
    }
    case VaDrainStage::WaitPhysSpkDrain:
      if (spk_unplayed_(this->phys_spk_) &&
          (monotonic_elapsed_ms(now_ms, this->va_drain_stage_ms_) < 350U)) {
        return;
      }
      this->va_drain_stage_ = VaDrainStage::Idle;
      {
        const bool start_pending =
            (this->audio_hw_cont_ == AudioHwCont::StartVaNow) ||
            (this->audio_hw_cont_ == AudioHwCont::StartVaWakeWord) ||
            (this->va_pause_cont_ == AudioHwCont::StartVaNow) ||
            (this->va_pause_cont_ == AudioHwCont::StartVaWakeWord);
        if (should_abort_va_drain_teardown(this->is_va_running(), start_pending)) {
          this->sync_audio_hw(kHwHintCaptureMute);
          return;
        }
        if (finish_va_tts_drain_state()) this->fetch_remote_art_debounced();
        this->sync_output_volume(0);
        this->apply_power_policy();
        ui_bridge().schedule_disp_update();
        this->start_sync_audio_hw_(kHwHintNone, AudioHwCont::ResumeMusicAfterDrain);
      }
      return;
  }
}

void LatterRuntime::step_va_flow_fsm_(uint32_t now_ms) noexcept {
  // 1. Pre-VA music pause drain
  switch (this->va_pause_stage_) {
    case VaPauseStage::Idle:
      break;
    case VaPauseStage::PauseWaitMixer: {
      const auto &mm = this->mixers_[static_cast<size_t>(MixerSlot::Media)];
      if (!spk_running_unplayed_(mm) ||
          (monotonic_elapsed_ms(now_ms, this->va_pause_stage_ms_) >= 200U)) {
        if (!media_state().is_local && media_state().state == "playing") {
          this->va_pause_stage_ = VaPauseStage::PauseWaitRemoteEcho;
          this->va_pause_stage_ms_ = now_ms;
        } else {
          this->va_pause_stage_ = VaPauseStage::Idle;
          const AudioHwCont c = this->va_pause_cont_;
          this->va_pause_cont_ = AudioHwCont::None;
          if (this->listening_after_pause_pending_) {
            this->finish_va_listening_after_pause_();
          } else if (c != AudioHwCont::None) {
            this->start_sync_audio_hw_(kHwHintCaptureMute, c);
          }
        }
      }
      break;
    }
    case VaPauseStage::PauseWaitRemoteEcho:
      if (monotonic_elapsed_ms(now_ms, this->va_pause_stage_ms_) >= 150U) {
        this->va_pause_stage_ = VaPauseStage::Idle;
        const AudioHwCont c = this->va_pause_cont_;
        this->va_pause_cont_ = AudioHwCont::None;
        if (this->listening_after_pause_pending_) {
          this->finish_va_listening_after_pause_();
        } else if (c != AudioHwCont::None) {
          this->start_sync_audio_hw_(kHwHintCaptureMute, c);
        }
      }
      break;
  }

  // 2. VA cancel / end lifecycle
  switch (this->va_lifecycle_stage_) {
    case VaLifecycleStage::Idle:
      break;
    case VaLifecycleStage::CancelWaitIdle:
      if (!this->is_local_mp_not_idle() ||
          (monotonic_elapsed_ms(now_ms, this->va_lifecycle_stage_ms_) >= 450U)) {
        this->va_lifecycle_stage_ = VaLifecycleStage::Idle;
        this->abort_va();
        cancel_va_session_state(true);
        this->sync_output_volume(0);
        this->apply_power_policy();
        ui_bridge().schedule_disp_update();
        this->start_sync_audio_hw_(kHwHintNone, AudioHwCont::ResumeMusicAfterDrain);
      }
      break;
    case VaLifecycleStage::VaEndWaitStop:
      if (!this->is_va_running() ||
          (monotonic_elapsed_ms(now_ms, this->va_lifecycle_stage_ms_) >= 25000U)) {
        this->va_lifecycle_stage_ = VaLifecycleStage::Idle;
        if (!this->is_va_running()) {
          if (handle_va_end_dictation_cleanup(now_ms)) {
            this->apply_power_policy();
            this->sync_audio_hw(kHwHintNone);
            ui_bridge().schedule_disp_update();
          }
        }
        const auto &v = runtime_state().voice;
        if (v.active || v.tts_received || !v.status_text.empty()) {
          this->start_va_tts_drain_();
        } else {
          if (v.wake_word_verifying) finish_va_wake_word_rejected_state();
          this->apply_power_policy();
          this->sync_audio_hw(kHwHintNone);
        }
      }
      break;
  }

  // 3. Post-VA cancelled music resume drain
  if (this->resume_music_wait_drain_ &&
      (!spk_unplayed_(this->phys_spk_) ||
       monotonic_elapsed_ms(now_ms, this->resume_music_wait_ms_) >= 350U)) {
    this->resume_music_wait_drain_ = false;
    this->resume_music_active_ = false;
    if (this->va_restore_pending_ && this->va_restore_stage_ != VaRestoreStage::Delay) {
      this->va_restore_stage_ = VaRestoreStage::Delay;
      this->va_restore_stage_ms_ = now_ms;
    }
    emit_media_command("play");
    this->sync_audio_hw(kHwHintForceSpeaker);
  }

  // 4. Post-VA display sleep/screensaver restore delay
  switch (this->va_restore_stage_) {
    case VaRestoreStage::Idle:
      break;
    case VaRestoreStage::WaitResume:
      if (!this->va_restore_pending_) {
        this->va_restore_stage_ = VaRestoreStage::Idle;
      } else if (!this->resume_music_active_ ||
                 (monotonic_elapsed_ms(now_ms, this->va_restore_stage_ms_) >= 4000U)) {
        this->va_restore_stage_ = VaRestoreStage::Delay;
        this->va_restore_stage_ms_ = now_ms;
      }
      break;
    case VaRestoreStage::Delay:
      if (!this->va_restore_pending_) {
        this->va_restore_stage_ = VaRestoreStage::Idle;
      } else if (monotonic_elapsed_ms(now_ms, this->va_restore_stage_ms_) >= 1500U) {
        this->va_restore_pending_ = false;
        this->va_restore_stage_ = VaRestoreStage::Idle;
        const auto &rs = runtime_state();
        auto &r = va_display_restore();
        const int prior = r.armed ? r.prior_state : 0;
        const bool touched = r.touched_since_start(ui_bridge().last_touch_ms());
        r.armed = false;
        const bool alert_up =
            rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active || rs.alert.active;
        if (alert_up || touched || prior == 0 || rs.nav.display_power_state != 0 ||
            rs.nav.is_hibernating) {
          display_lifecycle().note_activity(now_ms);
        } else if (prior == 1) {
          this->enter_screensaver(false, false);
        } else {
          this->turn_screen_off();
        }
      }
      break;
  }

  // 5. Announcement pre-boost DMA drain mute (orthogonal to VA flows)
  if (this->ann_pre_boost_mute_ &&
      monotonic_elapsed_ms(now_ms, this->ann_pre_boost_mute_ms_) >= 300U) {
    this->ann_pre_boost_mute_ = false;
    audio_arbitrator().clear_dma_drain_mute();
    this->finish_announcement_after_mute_(now_ms);
  }
}

void LatterRuntime::step_sound_fsm_(uint32_t now_ms) noexcept {
  const auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
  const bool sp_playing = sp.state_fn != nullptr && sp.state_fn(sp.ctx) == kMpPlaying;
  switch (this->sound_stage_) {
    case SoundStage::Idle:
      return;
    case SoundStage::AlarmPreBoostMute:
      if (monotonic_elapsed_ms(now_ms, this->sound_stage_ms_) < 300U) return;
      this->sound_stage_ = SoundStage::Idle;
      audio_arbitrator().clear_dma_drain_mute();
      this->start_sync_audio_hw_(kHwHintForceSpeaker, AudioHwCont::StartAlarmClip);
      return;
    case SoundStage::AlarmWaitPlayStart:
      if (sp_playing || (monotonic_elapsed_ms(now_ms, this->sound_stage_ms_) >= 500U)) {
        this->sound_stage_ = SoundStage::AlarmWaitClipEnd;
        this->sound_stage_ms_ = now_ms;
      }
      return;
    case SoundStage::AlarmWaitClipEnd:
      if (!sp_playing || (monotonic_elapsed_ms(now_ms, this->sound_stage_ms_) >= 8000U)) {
        this->sound_stage_ = SoundStage::AlarmInterClipGap;
        this->sound_stage_ms_ = now_ms;
      }
      return;
    case SoundStage::AlarmInterClipGap:
      if (monotonic_elapsed_ms(now_ms, this->sound_stage_ms_) < 800U) return;
      {
        const auto &rs = runtime_state();
        if (rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active) {
          this->run_audio_hw_cont_(AudioHwCont::StartAlarmClip);
        } else {
          this->sound_stage_ = SoundStage::Idle;
        }
      }
      return;
    case SoundStage::ChimePreBoostMute:
      if (this->pending_chime_ == AlertChimeId::Intercom &&
          !intercom_call_state().is_ringing_in()) {
        this->stop_alert_chime();
        return;
      }
      if (monotonic_elapsed_ms(now_ms, this->sound_stage_ms_) < 300U) return;
      this->sound_stage_ = SoundStage::Idle;
      audio_arbitrator().clear_dma_drain_mute();
      this->start_sync_audio_hw_(kHwHintForceSpeaker | kHwHintAlertChimeVol,
                                 AudioHwCont::StartChimeClip);
      return;
    case SoundStage::ChimeWaitPlayStart: {
      if (this->pending_chime_ == AlertChimeId::Intercom &&
          !intercom_call_state().is_ringing_in()) {
        this->stop_alert_chime();
        return;
      }
      const auto &snd_mix = this->mixers_[static_cast<size_t>(MixerSlot::Sound)];
      const bool sound_active = sp_playing || spk_running_unplayed_(snd_mix);
      const uint32_t dt = monotonic_elapsed_ms(now_ms, this->sound_stage_ms_);
      if (sound_active || (dt >= 1500U)) {
        const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
        log_chime_prof_("CHIME_WAIT_START_DONE", static_cast<int>(this->pending_chime_),
                        static_cast<int>(this->audio_hw_stage_),
                        static_cast<int>(this->sound_stage_), dt, sp_st, snd_mix, this->phys_spk_,
                        sound_active ? 0 : 1);
        this->sound_stage_ = SoundStage::ChimeWaitClipEnd;
        this->sound_stage_ms_ = now_ms;
      }
      return;
    }
    case SoundStage::ChimeWaitClipEnd: {
      if (this->pending_chime_ == AlertChimeId::Intercom &&
          !intercom_call_state().is_ringing_in()) {
        this->stop_alert_chime();
        return;
      }
      const uint32_t dt = monotonic_elapsed_ms(now_ms, this->sound_stage_ms_);
      if (!sp_playing || (dt >= 5000U)) {
        const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
        log_chime_prof_("CHIME_CLIP_END", static_cast<int>(this->pending_chime_),
                        static_cast<int>(this->audio_hw_stage_),
                        static_cast<int>(this->sound_stage_), dt, sp_st,
                        this->mixers_[static_cast<size_t>(MixerSlot::Sound)], this->phys_spk_,
                        sp_playing ? 1 : 0);
        this->sound_stage_ = SoundStage::ChimeWaitMixerDrain;
        this->sound_stage_ms_ = now_ms;
      }
      return;
    }
    case SoundStage::ChimeWaitMixerDrain: {
      if (this->pending_chime_ == AlertChimeId::Intercom &&
          !intercom_call_state().is_ringing_in()) {
        this->stop_alert_chime();
        return;
      }
      const auto &snd_mix = this->mixers_[static_cast<size_t>(MixerSlot::Sound)];
      const bool mix_busy = spk_running_unplayed_(snd_mix);
      const uint32_t dt = monotonic_elapsed_ms(now_ms, this->sound_stage_ms_);
      if (!mix_busy || (dt >= 2500U)) {
        const auto &prefs = persisted_prefs();
        const auto &rs = runtime_state();
        const bool repeat_ic =
            (this->pending_chime_ == AlertChimeId::Intercom) &&
            intercom_call_state().is_ringing_in() && !prefs.do_not_disturb &&
            !prefs.bedtime_active && !rs.alarms.ringing && !rs.timers.ringing &&
            !rs.alarms.find_my_active;
        const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
        log_chime_prof_("CHIME_DRAIN_DONE", static_cast<int>(this->pending_chime_),
                        static_cast<int>(this->audio_hw_stage_),
                        static_cast<int>(this->sound_stage_), dt, sp_st, snd_mix, this->phys_spk_,
                        (mix_busy ? 2 : 0) | (repeat_ic ? 1 : 0));
        if (repeat_ic) {
          this->sound_stage_ = SoundStage::ChimeIntercomGap;
          this->sound_stage_ms_ = now_ms;
          return;
        }
        this->sound_stage_ = SoundStage::ChimeTailDrain;
        this->sound_stage_ms_ = now_ms;
      }
      return;
    }
    case SoundStage::ChimeIntercomGap: {
      const auto &prefs = persisted_prefs();
      const auto &rs = runtime_state();
      if (this->pending_chime_ != AlertChimeId::Intercom ||
          !intercom_call_state().is_ringing_in() ||
          prefs.do_not_disturb || prefs.bedtime_active ||
          rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active) {
        this->sound_stage_ = SoundStage::ChimeTailDrain;
        this->sound_stage_ms_ = now_ms;
        return;
      }
      // 1.42 s intercom chime (fully drained out of mixer) + 2.4 s quiet pause between rings
      const uint32_t dt = monotonic_elapsed_ms(now_ms, this->sound_stage_ms_);
      if (dt < 2400U) return;
      const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
      log_chime_prof_("CHIME_GAP_FIRE", static_cast<int>(this->pending_chime_),
                      static_cast<int>(this->audio_hw_stage_),
                      static_cast<int>(this->sound_stage_), dt, sp_st,
                      this->mixers_[static_cast<size_t>(MixerSlot::Sound)], this->phys_spk_);
      this->run_audio_hw_cont_(AudioHwCont::StartChimeClip);
      return;
    }
    case SoundStage::ChimeTailDrain: {
      const uint32_t dt = monotonic_elapsed_ms(now_ms, this->sound_stage_ms_);
      if (this->is_local_mp_playing()) {
        if (dt < 260U) return;
      } else {
        if (spk_unplayed_(this->phys_spk_) && (dt < 300U)) return;
      }
      const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
      log_chime_prof_("CHIME_TAIL_DONE", static_cast<int>(this->pending_chime_),
                      static_cast<int>(this->audio_hw_stage_),
                      static_cast<int>(this->sound_stage_), dt, sp_st,
                      this->mixers_[static_cast<size_t>(MixerSlot::Sound)], this->phys_spk_);
      this->sound_stage_ = SoundStage::Idle;
      runtime_state().alert.chime_active = false;
      this->sync_audio_hw(kHwHintNone);
      if (!ui_bridge().active_app_needs_audio_path()) {
        audio_arbitrator().arm_media_idle_debounce(now_ms);
      }
      return;
    }
    case SoundStage::StopAlarmWaitMixer:
      if (!spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Sound)]) ||
          (monotonic_elapsed_ms(now_ms, this->sound_stage_ms_) >= 1500U)) {
        this->sound_stage_ = SoundStage::StopAlarmDmaFlush;
        this->sound_stage_ms_ = now_ms;
      }
      return;
    case SoundStage::StopAlarmDmaFlush:
      if (monotonic_elapsed_ms(now_ms, this->sound_stage_ms_) < 300U) return;
      this->sound_stage_ = SoundStage::Idle;
      audio_arbitrator().clear_dma_drain_mute();
      this->sync_audio_hw(kHwHintNone);
      return;
  }
}

void LatterRuntime::step_power_fsm_(uint32_t now_ms) noexcept {
  auto &rs = runtime_state();
  switch (this->power_stage_) {
    case PowerStage::Idle:
      return;
    case PowerStage::HibCountdown:
      if (!rs.nav.is_hibernating) {
        hibernate_ui_prepared() = false;
        this->power_stage_ = PowerStage::Idle;
        return;
      }
      if (monotonic_elapsed_ms(now_ms, this->power_stage_ms_) < 1000U) return;
      this->power_stage_ms_ = now_ms;
      if (rs.nav.hibernate_countdown_val > 1) {
        rs.nav.hibernate_countdown_val--;
        ui_bridge().schedule_disp_update();
        return;
      }
      rs.nav.hibernate_countdown_val = 0;
      this->enter_deep_sleep();
      return;
    case PowerStage::HibPreSleepDelay:
      if (monotonic_elapsed_ms(now_ms, this->power_stage_ms_) < this->power_stage_dur_ms_) return;
      hibernate_ui_prepared() = false;
      this->power_stage_ = PowerStage::HibWaitPwrKeyRelease;
      this->power_stage_ms_ = now_ms;
      return;
    case PowerStage::HibWaitPwrKeyRelease: {
      const auto &pk = this->batt_bs_[3];
      const bool pk_pressed = pk.state_fn != nullptr && pk.state_fn(pk.ctx);
      if (pk_pressed && (monotonic_elapsed_ms(now_ms, this->power_stage_ms_) < 3000U)) return;
      rs.nav.is_hibernating = true;
      this->panel_prepare_power_down_(true, true);
      flush_persisted_prefs_if_dirty();
      save_hibernate_snapshot();
      (void)hal::hal_rtc().sync_from_system_clock();
      this->publish_device_telemetry();
      const auto &bm = battery_model();
      const char *hib_reason = hibernate_reason_name(static_cast<uint8_t>(bm.hib_reason));
      const float batt_pct = !std::isnan(rs.hw_batt_level) ? rs.hw_batt_level : bm.soc_display;
      if (!std::isnan(batt_pct)) {
        const unsigned pct =
            static_cast<unsigned>(std::clamp(std::lround(batt_pct), 0L, 100L));
        ESP_LOGI("power", "Entering hibernate (reason=%s, battery=%u%%)", hib_reason, pct);
      } else {
        ESP_LOGI("power", "Entering hibernate (reason=%s, battery=unknown)", hib_reason);
      }
      this->power_stage_ = PowerStage::HibPreDisconnectDelay;
      this->power_stage_ms_ = now_ms;
      return;
    }
    case PowerStage::HibPreDisconnectDelay:
      if (monotonic_elapsed_ms(now_ms, this->power_stage_ms_) < 60U) return;
      if (this->va_.clean_disconnect_fn != nullptr) {
        this->va_.clean_disconnect_fn(this->va_.ctx);
      } else {
#ifdef USE_API
        if (::esphome::api::global_api_server != nullptr) {
          ESP_LOGD("power", "Sending clean API DisconnectRequest to Home Assistant before Hibernate rail cut");
          ::esphome::api::global_api_server->on_shutdown();
        }
#endif
      }
      this->power_stage_ = PowerStage::HibPostDisconnectDelay;
      this->power_stage_ms_ = now_ms;
      return;
    case PowerStage::HibPostDisconnectDelay:
      if (monotonic_elapsed_ms(now_ms, this->power_stage_ms_) < 200U) return;
      this->power_stage_ = PowerStage::Idle;
      if (this->safe_mode_mark_ok_fn_ != nullptr) {
        this->safe_mode_mark_ok_fn_(this->safe_mode_ctx_);
      }
      this->enter_hardware_hibernate_();
      return;
    case PowerStage::RestartDelay:
      if (monotonic_elapsed_ms(now_ms, this->power_stage_ms_) < 20U) return;
      this->power_stage_ = PowerStage::Idle;
      if (this->btn_restart_.press_fn != nullptr) this->btn_restart_.press_fn(this->btn_restart_.ctx);
      return;
    case PowerStage::FactoryResetDelay:
      if (monotonic_elapsed_ms(now_ms, this->power_stage_ms_) < 20U) return;
      this->power_stage_ = PowerStage::Idle;
      if (this->btn_factory_reset_.press_fn != nullptr) {
        this->btn_factory_reset_.press_fn(this->btn_factory_reset_.ctx);
      }
      return;
  }
}

void LatterRuntime::tick_audio_arbitrator_(uint32_t now_ms) noexcept {
  AudioArbitratorInputs in{};
  in.ann_has_buffered = spk_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Announcement)]);
  in.snd_has_buffered = spk_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Sound)]);
  in.phys_spk_has_buffered = spk_unplayed_(this->phys_spk_);
  in.media_mixer_running = spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Media)]);
  in.mp_announcing = this->is_local_mp_announcing();
  const auto out = audio_arbitrator().step(now_ms, in);
  if (out.mute_speaker_path || out.unmute_mic) {
    this->sync_audio_hw(kHwHintCaptureMute);
  } else if (out.clear_expired_dma_mute) {
    this->sync_audio_hw(kHwHintNone);
  }
  if (out.run_media_idle_finish) {
    this->media_idle_finish();
  }
  if (out.log_announce_stall) {
    auto st = [](const SpeakerAdapter &s) -> const char * {
      if (s.ctx == nullptr) return "none";
      if (s.is_running_fn != nullptr && s.is_running_fn(s.ctx)) return "run";
      if (s.is_stopped_fn != nullptr && s.is_stopped_fn(s.ctx)) return "stop";
      return "trans";
    };
    const bool spk_buf = this->phys_spk_.has_buffered_fn != nullptr &&
                         this->phys_spk_.has_buffered_fn(this->phys_spk_.ctx);
    const float spk_vol = this->phys_spk_.get_volume_fn != nullptr
                              ? this->phys_spk_.get_volume_fn(this->phys_spk_.ctx)
                              : 0.0f;
    const bool mic_mute = this->mic_resampled_.get_mute_fn != nullptr &&
                          this->mic_resampled_.get_mute_fn(this->mic_resampled_.ctx);
    ESP_LOGW("PROF",
             "[PROF:AUDIO_STALL] announcing 6s, no buffered audio: ann=%s snd=%s media=%s "
             "spk=%s spk_buf=%d vol=%.2f va=%d mic_mute=%d",
             st(this->mixers_[static_cast<size_t>(MixerSlot::Announcement)]),
             st(this->mixers_[static_cast<size_t>(MixerSlot::Sound)]),
             st(this->mixers_[static_cast<size_t>(MixerSlot::Media)]), st(this->phys_spk_),
             spk_buf ? 1 : 0, spk_vol, this->is_va_running() ? 1 : 0, mic_mute ? 1 : 0);
  }
}

void LatterRuntime::stop_doorbell_audio_and_hw_(uint32_t /*now_ms*/) noexcept {
  this->stop_doorbell_audio();
  this->sync_audio_hw(kHwHintNone);
  this->apply_power_policy();
  if (is_camera_stream_visible(runtime_state(), ui_bridge().is_pin_pad_open())) {
    this->sync_camera_stream();
  }
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::tick_motion_200ms_(uint32_t now_m) noexcept {
#if LATTER_HAS_IMU
  auto &rs = runtime_state();
  const std::string_view pw_mode = pref_pickup_to_wake_cstr();
  const bool pw_disabled =
      (pw_mode == "Disabled") || (pw_mode == "Docked Only" && !rs.hw_usb_connected);
  if (rs.nav.display_power_state != 0 && pw_disabled) {
    rs.hw_motion_mag = 0.0f;
  } else {
    const float x = rs.hw_accel_x;
    const float y = rs.hw_accel_y;
    const float z = rs.hw_accel_z;
    if (std::isnan(x) || std::isnan(y) || std::isnan(z)) {
      rs.hw_motion_mag = NAN;
    } else {
      if (this->last_grav_ms_ == 0U || (now_m - this->last_grav_ms_ > 600U)) {
        this->grav_x_ = x;
        this->grav_y_ = y;
        this->grav_z_ = z;
      } else {
        constexpr float alpha = 0.20f;
        this->grav_x_ = (1.0f - alpha) * this->grav_x_ + alpha * x;
        this->grav_y_ = (1.0f - alpha) * this->grav_y_ + alpha * y;
        this->grav_z_ = (1.0f - alpha) * this->grav_z_ + alpha * z;
      }
      this->last_grav_ms_ = now_m;
      const float dx = x - this->grav_x_;
      const float dy = y - this->grav_y_;
      const float dz = z - this->grav_z_;
      const float delta = std::sqrt(dx * dx + dy * dy + dz * dz);
      const float planar_dyn = std::sqrt(dx * dx + dy * dy);
      if (rs.nav.gui_page == PageId::TOOLS && rs.nav.display_power_state == 0) {
        const bool is_deliberate_shake = (planar_dyn >= 0.46f || delta >= 0.49f);
        if (is_deliberate_shake && (now_m - this->last_shake_ms_ > 1200U)) {
          this->last_shake_ms_ = now_m;
          ui_bridge().trigger_shake_tool(now_m, esp_random(), esp_random());
        }
      }
      rs.hw_motion_mag = delta;
    }
  }

  // Evaluate pickup_detected rising/falling edge
  const bool prev_pickup = this->pickup_active_;
  if (pw_disabled || imu_wom().armed) {
    this->pickup_active_ = false;
    rs.hw_pickup_detected = false;
    if (imu_wom().armed) raise_to_wake().reset();
  } else if (std::isnan(rs.hw_motion_mag)) {
    rs.hw_pickup_detected = false;
  } else {
    float thresh = get_pickup_motion_threshold(rs.nav.display_power_state == 0);
    if (rs.nav.display_power_state != 0 && this->is_speaker_enabled() && thresh < 0.22f) {
      thresh = 0.22f;
    }
    const uint32_t active_ms = (rs.nav.display_power_state == 0) ? 3000U : 2000U;
    const bool triggered =
        (rs.nav.display_power_state != 0)
            ? raise_to_wake().update(rs.hw_motion_mag, thresh, rs.hw_accel_x, rs.hw_accel_y,
                                     rs.hw_accel_z, now_m)
            : (rs.hw_motion_mag > thresh);
    if (triggered) {
      this->pickup_active_ = true;
      this->pickup_last_active_ms_ = now_m;
    } else if (this->pickup_active_ && (now_m - this->pickup_last_active_ms_ >= active_ms)) {
      this->pickup_active_ = false;
    }
    rs.hw_pickup_detected = this->pickup_active_;
  }

  if (!prev_pickup && this->pickup_active_ && !pw_disabled) {
    if (rs.nav.display_power_state != 0 || !this->panel_is_on()) {
      note_wake_reason(WakeReason::RAISE);
      this->wake_to_active();
    } else if (!rs.hw_usb_connected && !this->is_speaker_enabled()) {
      display_lifecycle().note_activity(now_m);
    }
  } else if (prev_pickup && !this->pickup_active_) {
    if (rs.nav.display_power_state == 0 && !rs.hw_usb_connected && !this->is_speaker_enabled()) {
      display_lifecycle().note_activity(now_m);
    }
  }
#else
  (void)now_m;
#endif
}

void LatterRuntime::tick_250ms_(uint32_t now_ms) noexcept {
  auto &rs = runtime_state();
  auto &ui = ui_bridge();

  ui.step_cadence_250ms(now_ms);
  timer_alarm_controller().tick_timers_250ms(now_ms);

  // 60-second safety auto-stop for Find My Device beacon
  if (rs.alarms.find_my_active && (now_ms - rs.alarms.find_my_start_ms >= 60000U)) {
    rs.alarms.find_my_active = false;
    this->stop_alarm_sound();
    this->sync_display_brightness(false);
    ui.schedule_disp_update();
    display_lifecycle().note_activity(now_ms);
  }

  // Slow 1 Hz active-field blink in Time App -> Alarms Editor
  if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating &&
      rs.nav.gui_page == PageId::TIME && rs.nav.time_subpage == 2 /* TimeSubpage::ALARMS */ &&
      rs.alarms.edit_idx > 0 && !rs.voice.active && rs.voice.status_text.empty()) {
    const bool cur_blink = alarm_editor_blink_dim(now_ms, last_user_touch_ms());
    if (cur_blink != this->prev_alarm_blink_) {
      this->prev_alarm_blink_ = cur_blink;
      ui.schedule_alarm_blink_band();
    }
  } else {
    this->prev_alarm_blink_ = false;
  }

  camera_supervisor_controller().step_250ms(now_ms);

  if (rs.alert.active) {
    const bool doorbell_talk_busy = intercom_call_busy();
    if (!doorbell_talk_busy &&
        (monotonic_elapsed_ms(now_ms, rs.alert.start_ms) >= rs.alert.duration_ms)) {
      this->dismiss_notification(now_ms, AlertDismissReason::Timeout);
    }
  }

  if (rs.showcase.active) {
    ui.tick_showcase(now_ms);
  }

  if (rs.nav.gui_page == PageId::SYSTEM && rs.nav.system_menu_mode == 5 &&
      rs.nav.update_check_state > 0 && !rs.voice.active && rs.voice.status_text.empty()) {
    const uint32_t dt_upd = monotonic_elapsed_ms(now_ms, rs.nav.update_check_timer);
    if ((rs.nav.update_check_state == 1 && dt_upd > 1500U) ||
        (rs.nav.update_check_state == 2 && dt_upd > 3500U)) {
      ui.schedule_disp_update();
    }
  }

  check_and_emit_timer_alarm_state(now_ms);
}

void LatterRuntime::tick_1s_(uint32_t now_1s_ms) noexcept {
  auto &rs = runtime_state();

  // 0. Alarm engine, NVS prefs flush, hibernate snapshot flush, timer/alarm RPC sync
  timer_alarm_controller().tick_alarms_1s(now_1s_ms);
  tick_persisted_prefs_flush(now_1s_ms);
  if (!this->is_local_mp_playing() && !rs.voice.active) {
    tick_hibernate_snapshot_flush(now_1s_ms);
  }
  check_and_emit_timer_alarm_state(now_1s_ms);

  // 1. Poll PMU telemetry & low-water heap watch
  const bool audio_load =
      this->is_speaker_enabled() || this->is_local_mp_playing() || this->is_local_mp_announcing();
  hal::hal_battery_pmu().poll_1s(now_1s_ms, rs.voice.active || rs.voice.tts_received, audio_load,
                                 rs.nav.display_power_state);
  const bool ble_active_1s = this->ble_active();
  watch_internal_low_water(ble_active_1s, this->is_mww_running(), this->is_va_running(),
                           this->is_local_mp_not_idle(), rs.nav.gui_page);

  // 2-3. Audio / Wake-Word / VA 1s supervisor
  const bool wifi_conn_1s = this->wifi_connected();
  AudioHwSnapshot hw = capture_audio_hw_snapshot();
  hw.wifi_connected = wifi_conn_1s;
  audio_1s_supervisor().step_1s(now_1s_ms, hw);

  // 4. Touch recovery & Flight Recorder
  if (!rs.nav.is_hibernating && !rs.nav.is_restarting && !rs.nav.ota_in_progress) {
    hal_touch_recover_if_failed(now_1s_ms);
  }
  if (profiler_enabled() && profiler_is_expired(now_1s_ms)) {
    LATTER_PROF_LOGI("[PROF:STOP] Telemetry Profiler auto-disabled after 24h");
    profiler_stop();
    this->set_ble_profile_logging(false);
    this->publish_device_telemetry();
  }
  const auto &pt = profiler_timer_state();
  if (profiler_enabled() && (rs.nav.display_power_state != pt.last_logged_pwr_state ||
                             (monotonic_elapsed_ms(now_1s_ms, pt.last_10s_log_ms) >= 9950U))) {
    const char *trig =
        (rs.nav.display_power_state != pt.last_logged_pwr_state) ? "STATE_CHG" : "10S_TICK";
    profiler_mark_power_logged(now_1s_ms, rs.nav.display_power_state);
    log_power_and_mem_profile(trig, rs.nav.display_power_state, rs.hw_usb_connected,
                              rs.hw_batt_charging, rs.hw_batt_level, rs.hw_batt_voltage,
                              this->is_speaker_enabled(), this->is_mww_running(), rs.voice.active,
                              this->is_local_mp_playing(), ble_active_1s, rs.nav.active_game,
                              rs.nav.sleep_start_time);
  }

  // 6-7. Single power-policy owner
  this->apply_power_policy();

  // 8. Safe Docked-Idle Background Firmware Update Check (after 3 min uptime, every 6h)
  if (now_1s_ms > 180000U && rs.hw_usb_connected && wifi_conn_1s &&
      (rs.nav.display_power_state != 0) && !rs.voice.active && !rs.voice.tts_received &&
      !rs.nav.ota_in_progress && !this->is_local_mp_playing() &&
      (this->last_fw_check_ms_ == 0U ||
       (monotonic_elapsed_ms(now_1s_ms, this->last_fw_check_ms_) >= 21600000U))) {
    this->last_fw_check_ms_ = now_1s_ms;
    this->check_firmware_update();
  }

  // 9. Self-heal any settled pending DCS transition
  if (this->disp_.dcs_poll_fn != nullptr) this->disp_.dcs_poll_fn(this->disp_.ctx);

  // 10. Bedtime schedule edge evaluation & 1s Power/DisplayLifecycle supervisor
  const auto now_bt = this->current_time();
  if (reconcile_bedtime_schedule_hour(now_bt.valid, now_bt.valid ? now_bt.hour : 0, now_1s_ms)) {
    this->apply_device_prefs_effects(now_1s_ms);
  }
  run_power_supervisor_1s(now_1s_ms);

  const int want_rem_pub =
      (rs.nav.gui_page == PageId::REMOTE && !rs.nav.is_hibernating) ? 1 : 0;
  if (link_state().ha_rpc_ready() && want_rem_pub != rs.nav.last_pub_remote_active) {
    this->publish_display_state();
  }
}

void LatterRuntime::tick_60s_(uint32_t now_60s_ms) noexcept {
  link_report_init();
  link_report_sample();
  if (profiler_enabled()) {
    (void)link_report_log_line(now_60s_ms, last_reset_reason());
  }
  if (!link_state().ha_rpc_ready()) return;
  const auto &rs = runtime_state();
  const uint32_t ha_conn_ms = link_state().last_ha_connect_ms;
  if (this->last_tel_pub_ms_ == 0U ||
      (ha_conn_ms != 0U && ha_conn_ms != this->last_seen_ha_conn_ms_)) {
    this->last_seen_ha_conn_ms_ = ha_conn_ms;
    this->last_tel_pub_ms_ =
        (ha_conn_ms != 0U) ? ha_conn_ms : ((now_60s_ms != 0U) ? now_60s_ms : 1U);
  }
  const bool batt_quiet =
      (LATTER_HAS_BATTERY != 0) && !rs.hw_usb_connected && (rs.nav.display_power_state == 2);
  if (profiler_enabled()) {
    this->last_tel_pub_ms_ = (now_60s_ms != 0U) ? now_60s_ms : 1U;
    this->publish_device_telemetry();
  } else if (!batt_quiet &&
             (monotonic_elapsed_ms(now_60s_ms, this->last_tel_pub_ms_) >= 900000U)) {
    this->last_tel_pub_ms_ = (now_60s_ms != 0U) ? now_60s_ms : 1U;
    this->publish_device_telemetry();
  }
}

}  // namespace latter_core

#endif  // USE_ESP32
