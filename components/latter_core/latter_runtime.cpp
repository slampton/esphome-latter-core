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

namespace {

void emit_runtime_api_rpc_sink_(void *, const std::string &frame) {
#if defined(USE_API) && defined(USE_API_HOMEASSISTANT_SERVICES)
  if (link_state().ha_actions_pending ||
      ::esphome::api::global_api_server == nullptr ||
      !::esphome::api::global_api_server->is_connected()) {
    return;
  }
  ::esphome::api::HomeassistantActionRequest req;
  req.service = ::esphome::ProgmemStringRef::from_lit("esphome.latter_rpc");
  req.is_event = true;
  req.data.init(1);
  auto &kv = req.data.emplace_back();
  kv.key = ::esphome::ProgmemStringRef::from_lit("p");
  kv.value = ::esphome::ProgmemStringRef(frame.data(), frame.size());
  (void)::esphome::api::global_api_server->send_homeassistant_action(req);
#else
  (void)frame;
#endif
}

}  // namespace

#if LATTER_HAS_BEACON_HDR
static_assert(
    requires(::esphome::latter_beacon::LatterBeacon *b) {
      b->pause();
      b->is_paused();
      b->is_transport_up();
    },
    "LatterBeacon must expose pause(), is_paused(), and is_transport_up() so "
    "evaluate_radio_policy() preserves warm BLE pause and battery burst duty-cycling");
#endif

LatterRuntime *&global_latter_runtime_ptr() noexcept {
  static LatterRuntime *s_ptr = nullptr;
  return s_ptr;
}

LatterRuntime::LatterRuntime() {
  global_latter_runtime_ptr() = this;
  set_latter_runtime(this);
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

void LatterRuntime::setup() {
  global_latter_runtime_ptr() = this;
  set_latter_runtime(this);
  this->bind_timeout_bridge_();

  if (::latter_rpc::rpc_state().sink_fn == nullptr) {
    ::latter_rpc::bind_sink(nullptr, &emit_runtime_api_rpc_sink_);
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
  if (art_loader().has_pending_events()) this->harvest_art_loader_events_();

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
    ui.step_cadence(UiCadenceKind::Active20ms, tick_now);
    if (!ui.query_flag(UiQueryFlag::DeferVideoFrameForTouch, tick_now) &&
        video_client().consume_frame_dirty()) {
      const auto &rs = runtime_state();
      if (is_camera_stream_visible(rs, ui.query_flag(UiQueryFlag::PinPadOpen), tick_now)) {
        (void)ui.invalidate_band(UiBandTarget::VideoBand, false, rs.cameras.video_y0, rs.cameras.video_y1);
      }
    }
  }

  // Screensaver animation cadence (15 ms gate matches ESPHome 16 ms Phase-B cadence)
  if (this->ss_anim_on_ && (monotonic_elapsed_ms(tick_now, this->last_ss_anim_20ms_) >= 15U)) {
    this->last_ss_anim_20ms_ = tick_now;
    ui_bridge().step_cadence(UiCadenceKind::Screensaver20ms, tick_now);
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
    va_asset_loader().poll_loop(tick_now);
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
  if (media_state().speaker_name.empty()) {
    media_state().speaker_name = this->friendly_name_;
  }
  rs.music_slots()[0].name = this->friendly_name_;
}

void LatterRuntime::on_boot_late() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  boot_timing_note(BootMilestone::BOOT_LATE, now_ms);
  ensure_persisted_prefs_loaded();
  ::latter_rpc::bind_sink(nullptr, &emit_runtime_api_rpc_sink_);
  refresh_pin_session_key_from_api();
#if LATTER_HAS_BEACON_HDR
  if (this->ble_ != nullptr) {
    const auto restored = restore_provisioned_beacon_identity(
        &this->ble_->uuid_bytes(), this->ble_->major(), this->ble_->minor());
    if (restored.has_uuid) this->ble_->set_uuid_bytes(restored.uuid);
    if (restored.major > 0U) this->ble_->set_major(restored.major);
    if (restored.minor > 0U) this->ble_->set_minor(restored.minor);
    char beacon_uuid_buf[37] = {};
    this->ble_->format_uuid_cstr(beacon_uuid_buf);
    set_manifest_beacon_uuid(beacon_uuid_buf);
    set_manifest_beacon_major(this->ble_->major());
    set_manifest_beacon_minor(this->ble_->minor());
  } else {
    (void)restore_provisioned_beacon_identity();
  }
#else
  (void)restore_provisioned_beacon_identity();
#endif
  ESP_LOGI("latter", "Latter v%s ready (core_rev %ld, reset: %s)", this->fw_version_,
           static_cast<long>(LATTER_CORE_REV), last_reset_reason());
  start_stall_guard();
  link_report_init();
  if (this->ota_esphome_ != nullptr) {
    ota_handshake_wake().bind(
        +[]() -> bool {
          auto *rt = global_latter_runtime_ptr();
          return rt != nullptr && rt->ota_esphome_ != nullptr &&
                 rt->ota_esphome_->is_in_loop_state();
        },
        +[]() { latter_runtime().apply_power_policy(); });
  }
#if LATTER_HAS_I2S_AUDIO_HDR
  if (this->i2s_bus_ != nullptr) {
    const auto pins = this->i2s_bus_->get_pin_config();
    hal::hal_audio_codec().init_low_emi(
        static_cast<int>(pins.mclk), static_cast<int>(pins.bclk),
        static_cast<int>(pins.ws), static_cast<int>(this->i2s_bus_->get_port()));
    hal::hal_audio_codec().configure_soft_ramp();
  }
#endif
  auto &rs = runtime_state();
  hal::hal_battery_pmu().init();
  (void)load_hibernate_snapshot_if_cold();
  (void)hal::hal_rtc().restore_system_clock();
  {
    const auto now_boot = this->current_time();
    (void)reconcile_bedtime_schedule_hour(
        now_boot.valid, now_boot.valid ? now_boot.hour : 0, now_ms, false);
    if (persisted_prefs().bedtime_active) {
      rs.nav.wake_greeting_pending = false;
    }
  }
  remote_active_slot() = resolve_active_remote_slot(remote_active_slot());

  // Audio boot initialization
  if (this->mic_i2s_ != nullptr) {
    this->mic_i2s_->add_data_callback([](const auto &cap) {
      if (cap.stream_info.get_bits_per_sample() == 16) {
        echo_meter_feed(cap.data.data(), cap.data.size());
      }
    });
  }
  if (this->mic_resampled_ != nullptr) {
    this->mic_resampled_->add_data_callback([](const auto &cap) {
      if (cap.stream_info.get_bits_per_sample() == 16 &&
          cap.stream_info.get_channels() == 1 && !cap.data.empty()) {
        int64_t cap_ts_us = 0;
        if constexpr (requires { cap.capture_time_us; }) {
          cap_ts_us = cap.capture_time_us;
        }
        latter_afe_microphone().on_raw_mic_pcm16(
            reinterpret_cast<const int16_t *>(cap.data.data()),
            cap.data.size() / sizeof(int16_t), cap_ts_us);
      }
    });
  }
  if (auto *ic_mix = this->mixers_[static_cast<size_t>(MixerSlot::Intercom)]; ic_mix != nullptr) {
    ic_mix->add_audio_output_callback([](uint32_t frames, int64_t end_ts_us) {
      latter_afe_microphone().on_speaker_dma_played(frames, end_ts_us);
    });
    intercom_audio_client().bind_speaker_sink(
        +[](void *ctx, const uint8_t *data, size_t len, uint32_t timeout_ms) -> size_t {
          auto *spk = static_cast<::esphome::mixer_speaker::SourceSpeaker *>(ctx);
          if (spk == nullptr) return 0U;
#ifdef pdMS_TO_TICKS
          return spk->play(data, len, pdMS_TO_TICKS(timeout_ms));
#else
          (void)timeout_ms;
          return spk->play(data, len);
#endif
        },
        ic_mix, static_cast<uint8_t>(LATTER_AUDIO_OUT_CH));
  }
  this->pause_local_mp();
  {
    const float sv = static_cast<float>(persisted_prefs().speaker_volume_pct);
    if (sv >= 0.0f && sv <= 100.0f) {
      const float target_v = std::clamp(sv / 100.0f, 0.0f, 1.00f);
      this->mp_set_vol_(MediaPlayerSlot::Local, target_v, true);
    }
  }
  speaker_volume_boot_synced() = true;
  this->apply_wake_word_sensitivities();
  this->sync_audio_hw(kHwHintNone);

  // Clear initial art placeholder allocations
  auto &ui = ui_bridge();
  ui.trim_psram(UiPsramTrimOp::ReleaseRemoteAlbumArt);
  ui.trim_psram(UiPsramTrimOp::ReleaseHomeWallpaperArt);
  ui.trim_psram(UiPsramTrimOp::ReleaseScreensaverPhotoArt);
  ui.trim_psram(UiPsramTrimOp::ReleaseCameraSnapshotArt);
  rs.music.loaded_art_url.clear();
  rs.music.loaded_wallpaper_url.clear();
  rs.music.loaded_screensaver_photo_url.clear();
  rs.alert.loaded_camera_url.clear();

  ui.sync_touch_runtime(false);
  ui.navigate_root(true, now_ms);
  ui.apply_theme_preset(now_ms);
  this->update_battery_level_sensor();
  this->sync_display_brightness(false);
  display_lifecycle().note_activity(now_ms);
  this->apply_power_policy();
}

// ==============================================================================
// API, OTA, Time & Boot Button Entry Points
// ==============================================================================

void LatterRuntime::on_api_client_connected(StringViewArg info_arg,
                                            StringViewArg addr_arg) noexcept {
  const std::string_view client_info = info_arg.sv;
  const std::string_view client_address = addr_arg.sv;
  const uint32_t now_ms = ::esphome::millis();
  const bool is_ha = client_info.find("Home Assistant") != std::string_view::npos;
  if (is_ha) {
    apply_api_ha_connected_state(now_ms);
    reset_ephemeral_action_seq_guards();
    refresh_pin_session_key_from_api();
  }
  link_report_api_connected(is_ha, now_ms);
#if LATTER_HAS_VA_HDR
  if (this->va_ != nullptr) {
    on_api_client_authenticated(this->va_, client_info, client_address);
  }
#else
  (void)client_address;
#endif
  const auto &r = runtime_state();
  if (r.nav.display_power_state == 0 && !r.nav.is_hibernating) {
    (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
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

void LatterRuntime::on_api_client_synced(StringViewArg info_arg) noexcept {
  if (info_arg.sv.find("Home Assistant") == std::string_view::npos) return;
  mark_api_ha_actions_ready();
  refresh_pin_session_key_from_api();
  this->send_device_hello_();
}

void LatterRuntime::on_api_client_disconnected(StringViewArg info_arg) noexcept {
  const uint32_t now_ms = ::esphome::millis();
  const bool is_ha = info_arg.sv.find("Home Assistant") != std::string_view::npos;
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
    (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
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

void LatterRuntime::on_api_push_v1(StringViewArg domain, StringViewArg payload) noexcept {
  const uint32_t now_ms = ::esphome::millis();
  if (dispatch_proto_domain_push(domain.sv, payload.sv, now_ms)) {
    proto_domain_reducer().reduce(domain.sv, now_ms);
  }
}

void LatterRuntime::on_api_device_command(StringViewArg cmd) noexcept {
  execute_device_command(cmd.sv, ::esphome::millis());
}

void LatterRuntime::on_api_set_beacon_uuid(StringViewArg uuid, int major, int minor) noexcept {
  ProvisionedBeaconIdentity applied{};
  if (!persist_provisioned_beacon_identity(uuid.sv, major, minor, &applied)) {
    return;
  }
#if LATTER_HAS_BEACON_HDR
  if (this->ble_ != nullptr) {
    if (applied.has_uuid) {
      this->ble_->set_uuid_bytes(applied.uuid);
    }
    if (applied.major > 0U) {
      this->ble_->set_major(applied.major);
    }
    if (applied.minor > 0U) {
      this->ble_->set_minor(applied.minor);
    }
    char beacon_uuid_buf[37] = {};
    this->ble_->format_uuid_cstr(beacon_uuid_buf);
    set_manifest_beacon_uuid(beacon_uuid_buf);
    set_manifest_beacon_major(this->ble_->major());
    set_manifest_beacon_minor(this->ble_->minor());
  }
#endif
}

void LatterRuntime::on_api_set_slots(bool is_area_slots, int req_id, int push_seq,
                                     StringViewArg area_id, StringViewArg mode, int page,
                                     int total_pages, StringViewArg slots) noexcept {
  bool slots_changed = false;
  if (apply_slots_action(req_id, push_seq, area_id.sv, mode.sv, page, total_pages, slots.sv,
                         ::esphome::millis(), is_area_slots, runtime_state(), &slots_changed)) {
    const auto &rs = runtime_state();
    if (slots_changed && rs.nav.display_power_state == 0 && !rs.nav.is_hibernating) {
      (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
    }
  }
}

void LatterRuntime::on_api_set_music_lyrics(int req_id, int push_seq, int chunk_index,
                                            int chunk_count, StringViewArg track_key,
                                            bool synced, StringViewArg lines) noexcept {
  if (apply_music_lyrics_action(req_id, push_seq, chunk_index, chunk_count, track_key.sv, synced,
                                lines.sv)) {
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
      (void)ui_bridge().invalidate_band(UiBandTarget::DirtyFullOnly);
      (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
    }
  }
}

void LatterRuntime::on_api_set_calendar_view(int req_id, int push_seq, int chunk_index,
                                             int chunk_count, StringViewArg window_start,
                                             StringViewArg window_end,
                                             StringViewArg events) noexcept {
  if (apply_calendar_view_action(req_id, push_seq, chunk_index, chunk_count, window_start.sv,
                                 window_end.sv, events.sv)) {
    const auto &rs = runtime_state();
    if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating) {
      (void)ui_bridge().invalidate_band(UiBandTarget::DirtyFullOnly);
      (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
    }
  }
}

void LatterRuntime::on_api_show_notification(StringViewArg title_arg, StringViewArg msg_arg,
                                             StringViewArg prio_arg, int duration, bool chime,
                                             StringViewArg cam_url_arg, StringViewArg cam_ent_arg,
                                             int alert_id) noexcept {
  const std::string_view title = title_arg.sv;
  const std::string_view message = msg_arg.sv;
  const std::string_view priority = prio_arg.sv;
  const std::string_view camera_url = cam_url_arg.sv;
  const std::string_view camera_entity = cam_ent_arg.sv;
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
    (void)ui_bridge().invalidate_band(UiBandTarget::DirtyFullOnly);
    (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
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
      this->schedule_camera_snapshot_fetch_(80U);
    } else {
      rs.alert.loaded_camera_url.clear();
      ui_bridge().trim_psram(UiPsramTrimOp::ReleaseCameraSnapshotArt);
    }
  }
  LATTER_PROF_LOGI("[PROF:ALERT] event=NOTIFY_RX id=%d prio=%d dur=%d chime=%d cam=%d live=%d "
                   "pwr=%d res=active",
                   rs.alert.active_alert_id, static_cast<int>(rs.alert.priority_level),
                   static_cast<int>(rs.alert.duration_ms / 1000U), play_chime ? 1 : 0,
                   is_doorbell ? 1 : 0, live_popup ? 1 : 0, rs.nav.display_power_state);
  (void)ui_bridge().invalidate_band(UiBandTarget::DirtyFullOnly);
  (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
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
  (void)art_loader().pause_and_wait();
  this->stop_and_release_all_fetchers(false);
  evict_calendar_window_store();
  va_asset_loader().evict();
  ui.trim_psram(UiPsramTrimOp::ArtCanvasDropAll);
  ui.trim_psram(UiPsramTrimOp::RegisteredCaches);
  flush_persisted_prefs_if_dirty();
  save_hibernate_snapshot();
  if (this->disp_ != nullptr && this->disp_panel_op_ != nullptr) {
    (void)this->disp_panel_op_(this->disp_, DispPanelOp::OtaBegin, 0.0f);
  }
  this->sync_display_brightness(false);
  this->apply_power_policy();
  if (this->disp_ != nullptr) this->disp_->update();
}

void LatterRuntime::on_ota_progress(float pct) noexcept {
  if (this->disp_ != nullptr) {
    handle_ota_progress(this->disp_, pct, ::esphome::millis(), runtime_state());
  }
}

void LatterRuntime::on_ota_end() noexcept {
  if (this->disp_ != nullptr && this->disp_panel_op_ != nullptr) {
    (void)this->disp_panel_op_(this->disp_, DispPanelOp::OtaEnd, 0.0f);
  }
}

void LatterRuntime::on_ota_error_or_abort() noexcept {
  art_loader().resume();
  const uint32_t now_ms = ::esphome::millis();
  if (this->disp_ != nullptr) {
    handle_ota_error(this->disp_, now_ms, runtime_state());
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
    ui.ambient_sky_op(UiSkyOp::RecordAmbientFrameMs, 0U);
    (void)ui.invalidate_band(UiBandTarget::DirtyFullOnly);
    (void)ui.invalidate_band(UiBandTarget::FullNow);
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
    (void)ui_bridge().invalidate_band(UiBandTarget::DirtyFullOnly);
    (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
    display_lifecycle().note_activity(now);
    return;
  }
  if (ui_bridge().on_hardware_button(HardwareButtonKind::Action, now)) return;
  if (rs.voice.active || !rs.voice.status_text.empty() || this->is_va_running()) this->cancel_va();
  else this->start_va();
}

// ==============================================================================
// ILatterRuntime Live Queries
// ==============================================================================

RuntimeLiveStatus LatterRuntime::live_status() const noexcept {
  RuntimeLiveStatus st{};
  st.panel_is_on = this->panel_is_on();
  st.ble_active = this->ble_active();
  st.mww_running = this->is_mww_running();
  st.va_running = this->is_va_running();
  st.local_mp_playing = this->is_local_mp_playing();
  st.local_mp_paused = this->is_local_mp_paused();
  st.speaker_enabled = this->is_speaker_enabled();
  st.speaker_busy = this->is_speaker_busy();
  st.announcement_running = this->is_announcement_running();
  st.tts_active = this->is_local_mp_announcing() || st.announcement_running;
  st.remote_art_fetch_running = this->fetch_remote_art_pending_;
  st.home_wallpaper_loaded = this->home_wallpaper_loaded();
  st.wifi_rssi = (this->wifi_signal_ != nullptr) ? this->wifi_signal_->state : NAN;
  st.local_mp_volume = this->local_mp_volume();
  st.wifi_ip_addr = (this->wifi_ip_ != nullptr) ? std::string_view(this->wifi_ip_->state) : std::string_view{};
  const auto &nav = runtime_state().nav;
  st.wifi_ap_active = nav.wifi_ap_active;
  st.wifi_ap_ssid = std::string_view(nav.wifi_ap_ssid);
  st.wifi_ap_password = std::string_view(nav.wifi_ap_password);
  return st;
}

void LatterRuntime::query_system_strings(std::string &fw_latest, std::string &fw_summary,
                                         std::string &wake_word) const {
  fw_latest = (this->fw_upd_ != nullptr) ? this->fw_upd_->update_info.latest_version : std::string{};
  fw_summary = (this->fw_upd_ != nullptr) ? this->fw_upd_->update_info.summary : std::string{};
  wake_word = this->primary_wake_word();
}

RuntimeTimeSnapshot LatterRuntime::current_time() const noexcept {
  auto read_clk = [](::esphome::time::RealTimeClock *c) noexcept -> RuntimeTimeSnapshot {
    RuntimeTimeSnapshot s{};
    if (c == nullptr) return s;
    const auto t = c->now();
    s.valid = t.is_valid();
    if (s.valid) {
      s.year = t.year;
      s.month = t.month;
      s.day = t.day_of_month;
      s.hour = t.hour;
      s.minute = t.minute;
      s.second = t.second;
      s.day_of_week = t.day_of_week;
      s.epoch = static_cast<uint32_t>(t.timestamp);
    }
    return s;
  };
  const auto t = read_clk(this->ha_time_);
  return t.valid ? t : read_clk(this->sntp_time_);
}

bool LatterRuntime::wifi_connected() const noexcept {
#ifdef USE_WIFI
  return ::esphome::wifi::global_wifi_component != nullptr &&
         ::esphome::wifi::global_wifi_component->is_connected();
#else
  return link_state().ha_connected;
#endif
}

bool LatterRuntime::api_connected_with_state_sub() const noexcept {
#ifdef USE_API
  return ::esphome::api::global_api_server != nullptr &&
         ::esphome::api::global_api_server->is_connected_with_state_subscription();
#else
  return false;
#endif
}

bool LatterRuntime::is_speaker_busy() const noexcept {
  return this->is_local_mp_playing() || this->is_local_mp_announcing() ||
         (this->mp_state_(MediaPlayerSlot::SendspinGroup) == kMpPlaying) ||
         spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Media)]) ||
         spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Announcement)]) ||
         spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Sound)]) ||
         spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Intercom)]) ||
         intercom_audio_client().is_running();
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

bool LatterRuntime::read_local_album_art(const uint16_t *&data, int &w, int &h) const noexcept {
  if (this->local_art_.img == nullptr || this->local_art_.data_fn == nullptr) {
    data = nullptr;
    w = 0;
    h = 0;
    return false;
  }
  data = reinterpret_cast<const uint16_t *>(this->local_art_.data_fn(this->local_art_.img));
  w = this->local_art_.img->get_width();
  h = this->local_art_.img->get_height();
  return data != nullptr && w > 0 && h > 0;
}

void LatterRuntime::fill_audio_hw_snapshot(AudioHwSnapshot &hw) const noexcept {
  hw.va_running = this->is_va_running();
  hw.mww_running = this->is_mww_running();
  hw.mp_playing = this->is_local_mp_playing();
  hw.mp_announcing = this->is_local_mp_announcing();
  hw.sendspin_playing = this->mp_state_(MediaPlayerSlot::SendspinGroup) == kMpPlaying;
  hw.media_mix_running = spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Media)]);
  hw.ann_mix_running = spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Announcement)]);
  hw.snd_mix_running = spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Sound)]);
  hw.intercom_mix_running =
      spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Intercom)]) ||
      intercom_audio_client().is_running();
  hw.sound_player_playing = this->mp_state_(MediaPlayerSlot::Sound) == kMpPlaying;
  hw.phys_spk_running = this->phys_spk_ != nullptr && !this->phys_spk_->is_stopped();
  hw.phys_spk_buffered =
      this->phys_spk_ != nullptr &&
      (this->phys_spk_->has_buffered_data() || (hw.phys_spk_running && !this->phys_spk_->is_played_out()));
  hw.mic_running = (this->mic_resampled_ != nullptr && !this->mic_resampled_->is_stopped()) ||
                   (this->mic_i2s_ != nullptr && !this->mic_i2s_->is_stopped());
  hw.speaker_enabled = this->is_speaker_enabled();
  hw.wifi_connected = this->wifi_connected();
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
    (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
  } else {
    rs.alarms.find_my_active = false;
    this->stop_alarm_sound();
    this->sync_display_brightness(false);
    (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
    display_lifecycle().note_activity(now_ms);
  }
}

void LatterRuntime::menu_scroll_transition(uint32_t now_ms) noexcept {
  menu_scroll_start_ms() = now_ms;
  this->ensure_ui_anim_poller();
  (void)ui_bridge().invalidate_band(UiBandTarget::FullNow, true);
  this->schedule_timeout(kTimeoutMenuScrollId, ui_bridge().metrics().motion_ms, []() {
    commit_menu_scroll_target();
    (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
  });
}

void LatterRuntime::set_ui_anim_poller(bool want) noexcept { ui_anim_poller_running() = want; }

void LatterRuntime::schedule_throttled_disp_update() noexcept {
  this->schedule_timeout(kTimeoutThrottledDispId, 150U, []() {
    const auto &rs = runtime_state();
    if (rs.nav.display_power_state == 0 &&
        (rs.nav.gui_page == PageId::HOME || rs.nav.gui_page == PageId::MUSIC) &&
        !rs.voice.active) {
      if (rs.nav.gui_page == PageId::HOME && rs.nav.home_subpage == 0) {
        latter_runtime().set_ui_anim_poller(true);
      }
      (void)ui_bridge().invalidate_band(UiBandTarget::RequestAnim);
    }
  });
}

void LatterRuntime::device_power_op(DevicePowerOp op, HibernateReason reason) noexcept {
  switch (op) {
    case DevicePowerOp::InstantHibernate: this->start_instant_hibernation(reason); break;
    case DevicePowerOp::HibernateCountdown:
#if LATTER_HAS_BATTERY
      this->prepare_hibernation_teardown_(5);
      this->power_stage_ = PowerStage::HibCountdown;
      this->power_stage_ms_ = ::esphome::millis();
      this->power_stage_dur_ms_ = 1000U;
#endif
      break;
    case DevicePowerOp::Restart: this->restart_device(); break;
    case DevicePowerOp::CheckFwUpdate: this->check_firmware_update(); break;
    case DevicePowerOp::TriggerFwUpdate:
      if (this->fw_upd_ != nullptr) this->fw_upd_->perform(false);
      runtime_state().nav.system_menu_mode = 5;
      (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
      break;
    case DevicePowerOp::PublishTelemetry: this->publish_device_telemetry(); break;
    case DevicePowerOp::EnableBleProfLog: this->set_ble_profile_logging(true); break;
    case DevicePowerOp::DisableBleProfLog: this->set_ble_profile_logging(false); break;
    case DevicePowerOp::BootSyncSettled: this->on_boot_sync_settled(::esphome::millis()); break;
    case DevicePowerOp::ScheduleThrottledDispUpdate: this->schedule_throttled_disp_update(); break;
  }
}

void LatterRuntime::on_boot_sync_settled(uint32_t /*now_ms*/) noexcept {
  audio_1s_supervisor().mark_ww_initialized();
  this->apply_wake_word_sensitivities();
  this->sync_audio_hw(kHwHintNone);
  this->apply_power_policy();
}

void LatterRuntime::tick_250ms_(uint32_t now_ms) noexcept {
  auto &rs = runtime_state();
  auto &ui = ui_bridge();

  ui.step_cadence(UiCadenceKind::Active250ms, now_ms);
  timer_alarm_controller().tick_timers_250ms(now_ms);

  // 60-second safety auto-stop for Find My Device beacon
  if (rs.alarms.find_my_active && (now_ms - rs.alarms.find_my_start_ms >= 60000U)) {
    rs.alarms.find_my_active = false;
    this->stop_alarm_sound();
    this->sync_display_brightness(false);
    (void)ui.invalidate_band(UiBandTarget::FullNow);
    display_lifecycle().note_activity(now_ms);
  }

  // Slow 1 Hz active-field blink in Time App -> Alarms Editor
  if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating &&
      rs.nav.gui_page == PageId::TIME && rs.nav.time_subpage == 2 /* TimeSubpage::ALARMS */ &&
      rs.alarms.edit_idx > 0 && !rs.voice.active && rs.voice.status_text.empty()) {
    const bool cur_blink = alarm_editor_blink_dim(now_ms, last_user_touch_ms());
    if (cur_blink != this->prev_alarm_blink_) {
      this->prev_alarm_blink_ = cur_blink;
      (void)ui.invalidate_band(UiBandTarget::AlarmBlink);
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
      (void)ui.invalidate_band(UiBandTarget::FullNow);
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

  // 6-7. Single power-policy owner & Wi-Fi AP fallback state sync
  this->apply_power_policy();
  this->sync_wifi_ap_fallback_state_();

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
  if (this->disp_ != nullptr && this->disp_panel_op_ != nullptr) {
    (void)this->disp_panel_op_(this->disp_, DispPanelOp::DcsPoll, 0.0f);
  }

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
