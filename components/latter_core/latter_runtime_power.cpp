// ==============================================================================
// Latter Runtime — Display, Power Policy, Sleep, Battery & Motion Subsystem
// (components/latter_core/latter_runtime_power.cpp)
// ==============================================================================

#include "latter_runtime.h"

#ifdef USE_ESP32

#include "esphome/core/application.h"
#include "esphome/core/log.h"
#include "esphome/core/preferences.h"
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
  const size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  const size_t psram_largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
  const bool psram_tight = (psram_free < 1024U * 1024U) || (psram_largest < 512U * 1024U);
  if (psram_tight) {
    ui.evict_heavy_psram_caches();
    ui.art_canvas_trim_to_one();
  }
  const bool keep_remote_art =
      !psram_tight && (rs.nav.gui_page == PageId::MUSIC) &&
      rs.music.inflight_art_url.empty() && !rs.music.loaded_art_url.empty();
  this->stop_and_release_fetchers_impl_(true, keep_remote_art);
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


}  // namespace latter_core

#endif  // USE_ESP32
