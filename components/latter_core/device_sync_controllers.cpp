#if __has_include("state/device_runtime_state.h")
#include "state/device_runtime_state.h"
#include "audio_router.h"
#include "hal_display_lifecycle.h"
#include "hal_link_report.h"
#include "hal_sleep_pm.h"
#include "hal_video_stream.h"
#include "latter_actions.h"
#include "latter_prof.h"
#else
#include "../../include/state/device_runtime_state.h"
#include "../../include/audio_router.h"
#include "../../include/hal_display_lifecycle.h"
#include "../../include/hal_link_report.h"
#include "../../include/hal_sleep_pm.h"
#include "../../include/hal_video_stream.h"
#include "../../include/latter_actions.h"
#include "../../include/latter_prof.h"
#endif

#include <algorithm>
#include <cmath>
#include <string_view>

namespace latter_core {

namespace {

bool parse_bench_uint(std::string_view sv, int max_clamp, int &out_val) noexcept {
  if (sv.empty()) return false;
  int acc = 0;
  for (char ch : sv) {
    if (ch < '0' || ch > '9') return false;
    if (acc <= max_clamp) {
      acc = acc * 10 + (ch - '0');
    }
  }
  out_val = std::clamp(acc, 0, max_clamp);
  return true;
}

}  // namespace

void execute_device_command(std::string_view sv_cmd, uint32_t now_ms) {
  auto &r = runtime_state();
  auto &rt = latter_runtime();
  auto &ui = ui_bridge();

  if (sv_cmd == "restart") {
    rt.device_power_op(DevicePowerOp::Restart);
  } else if (sv_cmd == "find_my") {
    rt.toggle_find_my(now_ms);
  } else if (sv_cmd == "activate_screensaver") {
    invalidate_published_display_state(r);
    rt.enter_screensaver(true, false);
  } else if (sv_cmd == "deactivate_screensaver") {
    invalidate_published_display_state(r);
    if (r.nav.display_power_state != 0) {
      note_wake_reason(WakeReason::NOTIFY);
      rt.wake_to_active();
    } else {
      rt.publish_display_state();
    }
  } else if (sv_cmd == "wake_screen") {
    invalidate_published_display_state(r);
    if (r.nav.display_power_state != 0 || !rt.live_status().panel_is_on) {
      note_wake_reason(WakeReason::NOTIFY);
      rt.wake_to_active();
    } else {
      rt.sync_display_brightness(false);
      rt.publish_display_state();
    }
  } else if (sv_cmd == "screen_off") {
    invalidate_published_display_state(r);
    rt.turn_screen_off();
  } else if (sv_cmd.starts_with("set_screen_bri:")) {
    const auto now_t = rt.current_time();
    bool need_wake = false;
    if (apply_remote_screen_brightness_cmd(sv_cmd, now_ms, rt.live_status().panel_is_on, need_wake,
                                           now_t.valid, now_t.valid ? now_t.hour : 12)) {
      if (need_wake) {
        note_wake_reason(WakeReason::NOTIFY);
        rt.wake_to_active();
      } else {
        rt.sync_display_brightness(false);
      }
      rt.publish_display_state();
    }
  } else if (sv_cmd.size() > 8U && sv_cmd.starts_with("bri_raw:")) {
    const std::string_view arg = sv_cmd.substr(8U);
    if (arg == "off") {
      r.nav.bench_raw_bri = -1;
      rt.sync_display_brightness(false);
    } else {
      int parsed_raw = 0;
      if (parse_bench_uint(arg, 1000, parsed_raw)) {
        r.nav.bench_raw_bri = static_cast<int16_t>(parsed_raw);
        if (r.nav.display_power_state != 0 || !rt.live_status().panel_is_on) {
          note_wake_reason(WakeReason::NOTIFY);
          rt.wake_to_active();
        } else {
          rt.sync_display_brightness(false);
        }
      }
    }
  } else if (sv_cmd == "set_profiler_on") {
    const bool already_on = profiler_enabled();
    profiler_start(now_ms);
    rt.device_power_op(DevicePowerOp::EnableBleProfLog);
    if (!already_on) {
      reset_flight_recorder_window(now_ms);
      const auto m = ui.metrics();
      const auto st = rt.live_status();
      LATTER_PROF_LOGI("[PROF:START] Telemetry Profiler on for '%s' (screen=%dx%d, auto_off=24h)",
                       rt.identity().device_name, m.w, m.h);
      log_boot_summary();
      (void)link_report_log_line(now_ms, last_reset_reason());
      log_heap_summary();
      log_power_and_mem_profile(
          "PROFILER_ON", r.nav.display_power_state, r.hw_usb_connected, r.hw_batt_charging,
          r.hw_batt_level, r.hw_batt_voltage, st.speaker_enabled,
          st.mww_running, r.voice.active, st.local_mp_playing,
          st.ble_active, r.nav.active_game, r.nav.sleep_start_time);
      profiler_mark_power_logged(now_ms, r.nav.display_power_state);
    }
    rt.device_power_op(DevicePowerOp::PublishTelemetry);
  } else if (sv_cmd == "set_profiler_off") {
    LATTER_PROF_LOGI("[PROF:STOP] Telemetry Profiler off");
    profiler_stop();
    rt.device_power_op(DevicePowerOp::DisableBleProfLog);
    rt.device_power_op(DevicePowerOp::PublishTelemetry);
  } else if (sv_cmd == "request_telemetry") {
    invalidate_published_display_state(r);
    rt.device_power_op(DevicePowerOp::PublishTelemetry);
    rt.publish_display_state();
  } else if (sv_cmd == "trigger_va") {
    rt.va_op(VaRuntimeOp::Start);
  } else if (sv_cmd == "dismiss_ringing" || sv_cmd == "cancel_timer" ||
             sv_cmd == "reset_stopwatch") {
    if (sv_cmd == "dismiss_ringing" && r.alert.active) {
      rt.dismiss_notification(now_ms, AlertDismissReason::Command);
    }
    const DeviceCommandEffects eff =
        (sv_cmd == "dismiss_ringing") ? handle_device_cmd_dismiss_ringing(now_ms)
        : (sv_cmd == "cancel_timer")  ? handle_device_cmd_cancel_timer(now_ms)
                                      : handle_device_cmd_reset_stopwatch(now_ms);
    if (eff.stop_sound) rt.sound_op(SoundRuntimeOp::StopAlarm);
    if (eff.sync_brightness) rt.sync_display_brightness(false);
    if (eff.apply_power) rt.apply_power_policy();
    if (sv_cmd == "dismiss_ringing") display_lifecycle().note_activity(now_ms);
    if (r.nav.display_power_state != 2) {
      if (eff.mark_dirty_full) (void)ui.invalidate_band(UiBandTarget::DirtyFullOnly);
      (void)ui.invalidate_band(UiBandTarget::FullNow);
    }
  } else if ((sv_cmd.size() > 4U && sv_cmd.starts_with("nav:")) ||
             (sv_cmd.size() > 11U && sv_cmd.starts_with("nav_silent:")) ||
             (sv_cmd.size() > 9U && sv_cmd.starts_with("showcase:")) ||
             (sv_cmd.size() > 16U && sv_cmd.starts_with("settings_unlock:"))) {
    ui.execute_device_ui_command(sv_cmd, now_ms);
  }
}

void apply_device_prefs_effects_now(uint32_t now_ms) {
  const uint32_t eff = device_prefs_state().last_effects;
  device_prefs_state().last_effects = 0U;
  auto &rs = runtime_state();
  const auto &p = persisted_prefs();
  auto &rt = latter_runtime();
  auto &ui = ui_bridge();

  bool did_sync_ww = false;
  bool did_apply_power = false;
  bool did_sync_bri = false;
  bool did_fetch_ss_photo = false;
  bool did_sync_cam = false;
  bool did_fetch_cam = false;
  bool did_rel_cam = false;
  bool did_wake = false;
  bool did_mark_full = false;

  if (eff & kPrefEffectWakeWordSync) {
    did_sync_ww = true;
    rt.sync_audio_hw(kHwHintNone);
    if (std::string_view(pref_wake_word_mode_cstr(p)) == "disabled" &&
        !rt.live_status().local_mp_playing && !rs.voice.active) {
      rt.va_op(VaRuntimeOp::MediaIdleFinish);
    }
  }
  if (eff & kPrefEffectWakeWordSens) {
    rt.va_op(VaRuntimeOp::ApplyWakeWordSensitivities);
  }
  if (eff & kPrefEffectThemePreset) {
    ui.apply_theme_preset(now_ms);
  }
  if (eff & kPrefEffectBrightness) {
    rs.nav.ambient_bri_override_pct = -1;
    rs.nav.bench_raw_bri = -1;
    did_sync_bri = true;
  }

  bool want_turn_off = false;
  bool want_enter_standby = false;
  bool want_schedule_disp = false;

  auto sync_ss_cam_snapshot = [&](const CamerasState &cs) {
    did_sync_cam = true;
    if (screensaver_camera_uses_snapshots(rs, p, cs)) {
      rs.cameras.loaded_snapshot_entity.clear();
      rs.cameras.loaded_snapshot_is_grid = false;
      did_fetch_cam = true;
    }
  };

  if (eff & kPrefEffectScreensaverChange) {
    if (rs.nav.display_power_state == 1 && !is_bedtime_standby_screensaver(p, rs, now_ms)) {
      const bool keep_manual_preview =
          display_lifecycle().manual_screensaver && (p.screensaver_mode != 2U);
      if (!keep_manual_preview &&
          !screensaver_allowed_for_power(
              p.screensaver_mode, (LATTER_IS_STATIONARY != 0) || (LATTER_HAS_BATTERY == 0),
              rs.hw_usb_connected)) {
#if LATTER_IS_STATIONARY || !LATTER_HAS_BATTERY
        did_wake = true;
#else
        if (rs.hw_usb_connected && p.docked_screen_timeout_ms() == 0U) {
          did_wake = true;
        } else {
          want_turn_off = true;
        }
#endif
      } else {
        did_apply_power = true;
        did_sync_bri = true;
        const auto &ac = area_ctx_state();
        const auto &cs = cameras_state();
        const std::string_view eff_ss_style(effective_screensaver_style_cstr(p, rs, now_ms));
        if (eff_ss_style == "photo_frame" && !ac.screensaver_photo_url.empty()) {
          rs.music.screensaver_photo_failed = false;
          did_fetch_ss_photo = true;
        }
        if (is_screensaver_camera_active(rs, p, cs, now_ms)) {
          sync_ss_cam_snapshot(cs);
        } else {
          did_sync_cam = true;
          did_rel_cam = true;
        }
        did_mark_full = true;
        want_schedule_disp = true;
      }
    }
  }

  if (eff & kPrefEffectBedtime) {
    if (!did_sync_ww) {
      did_sync_ww = true;
      rt.sync_audio_hw(kHwHintNone);
    }
    if (p.bedtime_active) {
      if (rs.nav.display_power_state == 1) {
        const bool bt_clock_allowed =
            ((LATTER_IS_STATIONARY != 0) || rs.hw_usb_connected) &&
            (std::string_view(pref_bedtime_display_cstr(p)) == "ambient_clock");
        if (!bt_clock_allowed) {
          want_turn_off = true;
        } else {
          display_lifecycle().manual_screensaver = false;
          did_apply_power = true;
          did_sync_cam = true;
          did_rel_cam = true;
          did_sync_bri = true;
          did_mark_full = true;
          want_schedule_disp = true;
        }
      } else if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating && !rs.nav.ota_in_progress) {
        did_sync_bri = true;
        const uint32_t last_touch_ms = ui.last_touch_ms();
        const bool untouched_15s =
            (last_touch_ms == 0U) || (now_ms - last_touch_ms >= kBedtimeIdleTimeoutMs);
        const bool busy_now =
            rs.voice.active || rt.live_status().va_running || rs.voice.tts_received ||
            rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active ||
            rs.alert.active || rs.stopwatch.running || (rs.nav.active_game != 0) ||
            is_camera_view_active(rs) ||
            (rs.nav.gui_page == PageId::TOOLS &&
             (rs.nav.tools_subpage == ToolsSubpage::FLASHLIGHT ||
              rs.nav.tools_subpage == ToolsSubpage::LEVEL));
        if (untouched_15s && !busy_now) {
          want_enter_standby = true;
        } else {
          display_lifecycle().note_activity(now_ms);
        }
      }
    } else {
#if LATTER_IS_STATIONARY || !LATTER_HAS_BATTERY
      if (rs.nav.display_power_state != 0 && !rs.nav.ota_in_progress) {
        did_wake = true;
      } else {
        did_sync_bri = true;
      }
#else
      if (rs.nav.display_power_state != 2 && !rs.nav.is_hibernating) {
        if (rs.nav.display_power_state == 1 &&
            !screensaver_allowed_for_power(
                p.screensaver_mode, LATTER_IS_STATIONARY != 0, rs.hw_usb_connected)) {
          if (rs.hw_usb_connected && p.docked_screen_timeout_ms() == 0U) {
            did_wake = true;
          } else {
            want_turn_off = true;
          }
        } else {
          did_apply_power = true;
          did_sync_bri = true;
          const auto &ac = area_ctx_state();
          const auto &cs = cameras_state();
          if (rs.nav.display_power_state == 1 &&
              std::string_view(effective_screensaver_style_cstr(p, rs, now_ms)) == "photo_frame" &&
              !ac.screensaver_photo_url.empty()) {
            rs.music.screensaver_photo_failed = false;
            did_fetch_ss_photo = true;
          } else if (is_screensaver_camera_active(rs, p, cs, now_ms)) {
            sync_ss_cam_snapshot(cs);
          }
        }
      }
#endif
    }
  }

  if (eff & kPrefEffectSleepTimer) {
    if (rs.nav.display_power_state == 0) {
      display_lifecycle().note_activity(now_ms);
    }
  }
  if (eff & kPrefEffectPowerPolicy) {
    did_apply_power = true;
  }

  bool want_nav_start = false;
  if (eff & kPrefEffectNavPolicy) {
    if (p.settings_access_policy_enum() != SettingsAccessPolicy::Open) {
      rs.nav.settings_pin_unlocked = false;
    }
    const bool cam_busy = intercom_call_busy();
    if (!p.home_screen_enabled && !cam_busy && !ui.query_flag(UiQueryFlag::OnAnchorRoot)) {
      want_nav_start = true;
    } else {
      did_mark_full = true;
    }
  }

  bool want_weather_dirty = false;
  bool want_ensure_anim = false;
  bool brightness_only_redraw = false;
  if ((eff & kPrefEffectRedraw) && rs.nav.display_power_state != 2 && !rs.nav.is_hibernating) {
    const auto &cs_r = cameras_state();
    if (is_camera_view_active(rs) || (rs.alert.active && rs.cameras.doorbell_live_popup_active)) {
      did_sync_cam = true;
    } else if (is_screensaver_camera_active(rs, p, cs_r, now_ms)) {
      did_apply_power = true;
      sync_ss_cam_snapshot(cs_r);
    }
    if (eff & kPrefEffectWeatherSky) want_weather_dirty = true;
    if (rs.nav.display_power_state == 0) want_ensure_anim = true;
    brightness_only_redraw =
        ((eff & ~(kPrefEffectBrightness | kPrefEffectRedraw)) == 0U) &&
        ((eff & kPrefEffectBrightness) != 0U) && !did_mark_full;
    want_schedule_disp = true;
  }

  // Execute coalesced actuators in canonical order
  if (did_wake) rt.wake_to_active();
  if (want_turn_off) rt.turn_screen_off();
  if (want_enter_standby) rt.enter_screensaver(false, false);
  if (did_apply_power) rt.apply_power_policy();
  if (did_sync_bri) rt.sync_display_brightness(false);
  if (did_fetch_ss_photo) rt.media_fetch_op(MediaFetchOp::FetchScreensaverPhotoNow);
  if (want_nav_start) ui.navigate_root(true, now_ms);
  {
    const int rem_act_p =
        (rs.nav.gui_page == PageId::REMOTE && !rs.nav.is_hibernating) ? 1 : 0;
    if (rem_act_p != rs.nav.last_pub_remote_active) {
      rt.publish_display_state();
    }
  }
  if (did_sync_cam) rt.sync_camera_stream();
  if (did_fetch_cam) rt.media_fetch_op(MediaFetchOp::FetchOnDemandCamera);
  if (did_rel_cam) rt.media_fetch_op(MediaFetchOp::ReleaseHiddenCamera);
  if (want_weather_dirty) {
    ui.ambient_sky_op(UiSkyOp::SetWeatherSimDirty);
    ui.ambient_sky_op(UiSkyOp::RecordAmbientFrameMs, 0U);
  }
  if (want_ensure_anim) rt.set_ui_anim_poller(true);
  va_asset_loader().sync(now_ms);
  if (did_mark_full) (void)ui.invalidate_band(UiBandTarget::DirtyFullOnly);
  if (want_schedule_disp) {
    if (brightness_only_redraw && rs.nav.quick_actions_open) {
      (void)ui.invalidate_band(UiBandTarget::QuickActionsBri);
    } else if (!hello_sync_state().post_hello_settled && !did_wake) {
      (void)ui.invalidate_band(UiBandTarget::FullCoalesced);
    } else {
      (void)ui.invalidate_band(UiBandTarget::FullNow);
    }
  }
}

DisplayBrightnessSyncPlan evaluate_display_brightness_sync(
    uint32_t now_ms, bool time_valid, int hour, bool art_active,
    bool cur_panel_on, float cur_panel_bri) noexcept {
  constexpr float kPanelBriDeadband = 0.0005f;
  auto &rs = runtime_state();
  const bool smooth_ramp = rs.nav.ambient_bri_ramp_pending;
  rs.nav.ambient_bri_ramp_pending = false;
  const int16_t cur_bench = rs.nav.bench_raw_bri;
  const bool bench_changed = (cur_bench != rs.nav.last_applied_bench_raw_bri);

  DisplayBrightnessSyncPlan plan{};
  plan.target_bri = cur_panel_bri;

  if (rs.nav.ota_in_progress) {
    constexpr float kOtaPanelBri = 0.90f;
    plan.target_bri = kOtaPanelBri;
    rs.nav.last_applied_bench_raw_bri = cur_bench;
    if (!cur_panel_on || std::fabs(cur_panel_bri - kOtaPanelBri) >= kPanelBriDeadband) {
      plan.apply_call = true;
    } else if (bench_changed && cur_panel_on) {
      plan.apply_hal_direct = true;
    }
    return plan;
  }

  if (rs.nav.display_power_state == 0 || rs.nav.display_power_state == 1) {
    const auto &prefs = persisted_prefs();
    const auto bri_tgt = resolve_active_brightness_target(
        prefs, weather_state().sun_state, time_valid, time_valid ? hour : 12,
        area_ctx_state().area_ambient_pct, rs.nav.ambient_bri_override_pct);
    float b_target = static_cast<float>(bri_tgt.pct) * 0.01f;
    if ((rs.nav.gui_page == PageId::TOOLS && rs.nav.tools_subpage == ToolsSubpage::FLASHLIGHT) ||
        rs.alarms.find_my_active) {
      b_target = 1.00f;
    }
    plan.target_bri = resolve_effective_panel_brightness(
        rs, prefs, b_target, art_active, now_ms,
        is_screensaver_camera_active(rs, prefs, cameras_state(), now_ms));
    rs.nav.last_applied_bench_raw_bri = cur_bench;
    if (!cur_panel_on || std::fabs(cur_panel_bri - plan.target_bri) >= kPanelBriDeadband) {
      plan.apply_call = true;
      plan.transition_ms =
          (smooth_ramp && cur_panel_on && rs.nav.display_power_state == 0) ? 600U : 0U;
    } else if (bench_changed && cur_panel_on) {
      plan.apply_hal_direct = true;
    }
  }
  return plan;
}

bool reconcile_bedtime_schedule_hour(bool time_valid,
                                     int hour,
                                     uint32_t now_ms,
                                     bool queue_prefs_effects) {
  if (!time_valid) return false;
  const auto &p = persisted_prefs();
  const int bt_edge = bedtime_schedule_tracker().evaluate_hour(
      p.bedtime_schedule, p.bedtime_start_hour, p.bedtime_end_hour, hour);
  if (bt_edge < 0 || (bt_edge == 1) == p.bedtime_active) {
    return false;
  }
  uint32_t bt_eff = 0U;
  if (!record_local_pref_edit(
          PrefKey::BEDTIME_ACTIVE, (bt_edge == 1) ? "1" : "0", now_ms, bt_eff)) {
    return false;
  }
  if (queue_prefs_effects) {
    device_prefs_state().last_effects |= bt_eff;
    return true;
  }
  return false;
}

bool publish_display_state_if_changed(bool time_valid, int hour) {
  if (!link_state().ha_rpc_ready()) return false;
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto bri_tgt = resolve_active_brightness_target(
      prefs, weather_state().sun_state, time_valid, time_valid ? hour : 12,
      area_ctx_state().area_ambient_pct, rs.nav.ambient_bri_override_pct);
  const int pwr = std::clamp<int>(rs.nav.display_power_state, 0, 2);
  const int rem_act = (rs.nav.gui_page == PageId::REMOTE && !rs.nav.is_hibernating) ? 1 : 0;
  if (pwr == 2 && rs.nav.last_pub_display_power_state == 2 &&
      rem_act == rs.nav.last_pub_remote_active) {
    return false;
  }
  const int bri_pct = std::clamp<int>(bri_tgt.pct, 1, 100);
  if (pwr == rs.nav.last_pub_display_power_state &&
      bri_pct == rs.nav.last_pub_display_bri_pct &&
      rem_act == rs.nav.last_pub_remote_active) {
    return false;
  }
  rs.nav.last_pub_display_power_state = pwr;
  rs.nav.last_pub_display_bri_pct = bri_pct;
  rs.nav.last_pub_remote_active = rem_act;
  emit_display_state(pwr, bri_pct, rem_act != 0);
  return true;
}

void dismiss_active_alert_banner(uint32_t now_ms, AlertDismissReason reason) {
  auto &rs = runtime_state();
  auto &ab = rs.alert;
  auto &rt = latter_runtime();
  auto &ui = ui_bridge();
  const bool was_live_popup = rs.cameras.doorbell_live_popup_active;
  if (ab.active || ab.active_alert_id > 0) {
    const uint32_t age_ms = (ab.start_ms != 0U) ? monotonic_elapsed_ms(now_ms, ab.start_ms) : 0U;
    const bool has_cam = !ab.camera_url.empty() || !ab.camera_entity.empty();
    LATTER_PROF_LOGI("[PROF:ALERT] event=NOTIFY_DISMISS id=%d reason=%s age=%lums cam=%d queued=%d",
                     ab.active_alert_id, alert_dismiss_reason_name(reason),
                     static_cast<unsigned long>(age_ms), has_cam ? 1 : 0, ab.queued_count());
  }
  if (!is_camera_view_active(rs) &&
      (cam_listen_active() || cam_call_active() ||
       (intercom_call_state().is_doorbell() && intercom_call_busy()))) {
    intercom_session().stop_call_with_hw(now_ms);
  }
  if (ab.advance_next(now_ms)) {
    const bool next_live = is_p4_live_doorbell_popup_enabled(persisted_prefs(), cameras_state(), ab);
    rs.cameras.doorbell_live_popup_active = next_live;
    if (next_live) {
      rt.sync_camera_stream();
    } else {
      if (was_live_popup) video_client().stop();
      ui.trim_psram(UiPsramTrimOp::ReleaseCameraSnapshotArt);
      if (!ab.camera_url.empty()) {
        rt.media_fetch_op(MediaFetchOp::FetchCameraSnapshot);
      }
    }
    display_lifecycle().note_activity(now_ms);
    (void)ui.invalidate_band(UiBandTarget::DirtyFullOnly);
    (void)ui.invalidate_band(UiBandTarget::FullNow);
    return;
  }

  ab.priority = "normal";
  ab.priority_level = AlertPriority::Normal;
  rs.cameras.doorbell_live_popup_active = false;
  bool resync_cam = false;
  if (!is_camera_view_active(rs) &&
      !is_screensaver_camera_active(rs, persisted_prefs(), cameras_state(), now_ms)) {
    video_client().stop();
  } else if (was_live_popup ||
             is_screensaver_camera_active(rs, persisted_prefs(), cameras_state(), now_ms)) {
    resync_cam = true;
  }
  const bool resume_music =
      rs.voice.resume_music_after && !rs.voice.active && !rs.voice.tts_received &&
      !rs.alarms.ringing && !rs.timers.ringing && !rs.alarms.find_my_active;
  audio_arbitrator().arm_media_idle_debounce(now_ms);
  display_lifecycle().note_activity(now_ms);

  if (resume_music) rt.va_op(VaRuntimeOp::ResumeMusicAfter);
  ui.trim_psram(UiPsramTrimOp::ReleaseCameraSnapshotArt);
  rt.sync_audio_hw(kHwHintNone);
  if (resync_cam) rt.sync_camera_stream();
  rt.apply_power_policy();
  (void)ui.invalidate_band(UiBandTarget::DirtyFullOnly);
  (void)ui.invalidate_band(UiBandTarget::FullNow);
}

void commit_menu_scroll_target() {
  auto &rs = runtime_state();
  rs.nav.menu_scroll_active = false;
  if (rs.nav.gui_page == PageId::SYSTEM && rs.nav.system_menu_mode == 1) {
    rs.nav.display_menu_page = rs.nav.menu_scroll_target_page;
  } else if (rs.nav.gui_page == PageId::SYSTEM && rs.nav.system_menu_mode == 2) {
    rs.nav.interface_menu_page = rs.nav.menu_scroll_target_page;
  } else if (rs.nav.gui_page == PageId::SYSTEM && rs.nav.system_menu_mode == 4) {
    rs.nav.power_menu_page = rs.nav.menu_scroll_target_page;
  } else if (rs.nav.gui_page == PageId::SYSTEM && rs.nav.system_menu_mode == 0) {
    const int s_pgs = std::max(1, system_dashboard_page_count());
    rs.nav.system_dashboard_page = std::clamp(rs.nav.menu_scroll_target_page, 0, s_pgs - 1);
  } else if (rs.nav.gui_page == PageId::GAMES && rs.nav.active_game == 0) {
    const int g_cnt = active_games_launcher_count(persisted_prefs());
    rs.nav.game_carousel_idx =
        (g_cnt > 0) ? std::clamp(rs.nav.menu_scroll_target_page, 0, g_cnt - 1) : 0;
  } else if (rs.nav.gui_page == PageId::TOOLS && rs.nav.tools_subpage == ToolsSubpage::LAUNCHER) {
    const int t_pgs = std::max(1, active_tools_launcher_page_count(persisted_prefs()));
    rs.nav.tools_menu_page = std::clamp(rs.nav.menu_scroll_target_page, 0, t_pgs - 1);
  } else if (rs.nav.gui_page == PageId::PINNED) {
    const int p_pgs = std::max(1, pinned_total_pages());
    rs.nav.pinned_menu_page = std::clamp(rs.nav.menu_scroll_target_page, 0, p_pgs - 1);
  }
}

}  // namespace latter_core
