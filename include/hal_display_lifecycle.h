#pragma once

// ==============================================================================
// Latter Core Display Power Lifecycle, Standby/Poller State, Voice Display
// Restore & Battery Motion Render Budget (include/hal_display_lifecycle.h)
// ==============================================================================

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif

#include "hal_manifest.h"
#include "latter_prof.h"

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace latter_core {

enum class DisplayPowerState : uint8_t {
  Active = 0,
  Screensaver = 1,
  OffStandby = 2,
  Hibernating = 3,
  Ota = 4,
};

static constexpr uint32_t kBedtimeIdleTimeoutMs = 15000U;

// Advances a periodic loop() tick anchor without cumulative drift when a prior frame
// overruns the tick boundary, while clamping catch-up bursts after stalls >= 2*period.
inline constexpr bool poll_anchored_tick(uint32_t &anchor_ms, uint32_t now_ms,
                                         uint32_t period_ms) noexcept {
  if (period_ms == 0U) return false;
  const uint32_t elapsed = monotonic_elapsed_ms(now_ms, anchor_ms);
  if (elapsed < period_ms) return false;
  if (anchor_ms == 0U || elapsed >= (period_ms * 2U)) {
    anchor_ms = now_ms;
  } else {
    anchor_ms += period_ms;
  }
  return true;
}

// Guards ESPHome OnlineImage downloads: while a download is active (< timeout_ms), callers
// must not overwrite inflight_url or invoke update() (which OnlineImage drops while busy,
// corrupting loaded_url on completion). When the active download completes, its callback
// compares desired_url != loaded_url and schedules the new URL cleanly.
inline constexpr bool is_inflight_download_busy(std::string_view inflight_url,
                                                uint32_t started_ms, uint32_t now_ms,
                                                uint32_t timeout_ms = 15000U) noexcept {
  if (inflight_url.empty()) return false;
  if (started_ms == 0U) return true;
  return monotonic_elapsed_ms(now_ms, started_ms) < timeout_ms;
}

constexpr bool screensaver_allowed_for_power(uint8_t screensaver_mode,
                                             bool is_stationary,
                                             bool usb_connected) noexcept {
  if (screensaver_mode == 1U) return true;   // "Always" (docked or on battery)
  if (screensaver_mode == 2U) return false;  // "Never"
  return is_stationary || usb_connected;     // 0 = "Docked Only"
}

enum class StandbyTrigger : uint8_t {
  Idle = 0,       // enter_screensaver_mode(false, false) (1 s idle timeout, bedtime activation, VA restore)
  Manual = 1,     // enter_screensaver_mode(true, false) (Quick Actions, HA activate_screensaver)
  Showcase = 2,   // showcase:screensaver:<style>
  UsbUnplug = 3,  // battery_service on_usb_power_changed (!vbus while in screensaver)
};

enum class StandbyOutcome : uint8_t {
  KeepCurrent = 0,
  EnterScreensaver = 1,
  TurnScreenOff = 2,
};

struct StandbyTransitionPlan {
  StandbyOutcome outcome{StandbyOutcome::TurnScreenOff};
  bool clear_non_photo_art{false};
};

constexpr StandbyTransitionPlan plan_standby_transition(
    StandbyTrigger trigger,
    bool is_stationary,
    bool usb_connected,
    uint8_t screensaver_mode,
    bool bedtime_active,
    std::string_view bedtime_display_opt,
    std::string_view effective_ss_style) noexcept {
  if (trigger == StandbyTrigger::Showcase) {
    if (effective_ss_style == "screen_off") {
      return StandbyTransitionPlan{StandbyOutcome::TurnScreenOff, false};
    }
    return StandbyTransitionPlan{StandbyOutcome::EnterScreensaver, effective_ss_style != "photo_frame"};
  }
  if (trigger == StandbyTrigger::UsbUnplug) {
    if (bedtime_active) {
      const bool bt_clock = is_stationary && (bedtime_display_opt == "ambient_clock");
      return StandbyTransitionPlan{
          bt_clock ? StandbyOutcome::KeepCurrent : StandbyOutcome::TurnScreenOff, false};
    }
    if (screensaver_allowed_for_power(screensaver_mode, is_stationary, false)) {
      return StandbyTransitionPlan{StandbyOutcome::KeepCurrent, false};
    }
    return StandbyTransitionPlan{StandbyOutcome::TurnScreenOff, false};
  }
  if (trigger == StandbyTrigger::Manual) {
    if (effective_ss_style == "screen_off") {
      return StandbyTransitionPlan{StandbyOutcome::TurnScreenOff, false};
    }
    return StandbyTransitionPlan{StandbyOutcome::EnterScreensaver, effective_ss_style != "photo_frame"};
  }
  if (bedtime_active) {
    const bool bt_clock = (is_stationary || usb_connected) && (bedtime_display_opt == "ambient_clock");
    if (bt_clock) {
      return StandbyTransitionPlan{StandbyOutcome::EnterScreensaver, true};
    }
    return StandbyTransitionPlan{StandbyOutcome::TurnScreenOff, false};
  }
  // StandbyTrigger::Idle
  if (screensaver_allowed_for_power(screensaver_mode, is_stationary, usb_connected)) {
    return StandbyTransitionPlan{StandbyOutcome::EnterScreensaver, effective_ss_style != "photo_frame"};
  }
  return StandbyTransitionPlan{StandbyOutcome::TurnScreenOff, false};
}

constexpr uint32_t clamp_idle_timeout_for_bedtime(uint32_t normal_ms, bool bedtime_active) noexcept {
  if (!bedtime_active) return normal_ms;
  return (normal_ms > 0U && normal_ms < kBedtimeIdleTimeoutMs) ? normal_ms : kBedtimeIdleTimeoutMs;
}

struct DisplaySupervisorInputs {
  bool is_stationary{false};
  bool has_battery{false};
  bool usb_connected{true};
  uint8_t screensaver_mode{2U};  // 0 = "Docked Only", 1 = "Always", 2 = "Never"
  bool bedtime_active{false};
  uint32_t screensaver_timeout_ms{60000U};
  uint32_t screen_off_timeout_ms{0U};
  uint32_t hibernate_timeout_ms{900000U};
  bool wake_greeting_enabled{true};
  bool panel_brightness_on{true};
  bool is_hibernating{false};
  bool ota_in_progress{false};
  bool voice_or_announce_busy{false};
  bool alert_or_stopwatch_busy{false};
  bool in_hand_hold{false};
  bool active_tool_awake{false};
  bool active_game_running{false};
  bool hibernate_blocked{false};
  bool showcase_active{false};
};

struct DisplaySupervisorActions {
  bool turn_screen_off_now{false};
  bool enter_standby_now{false};
  bool start_hibernate_countdown_now{false};
};

struct DisplayLifecycleController {
  static constexpr uint32_t kStandbyGreetingMinMs = 1800000U;

  DisplayPowerState state{DisplayPowerState::Active};
  bool screen_off_standby{false};
  bool poller_held{false};
  bool anim_suppressed{false};
  bool disp_poller_running{true};
  bool hibernate_prepared{false};
  bool manual_screensaver{false};
  uint32_t last_wake_ms{0U};
  uint32_t last_touch_ms{0U};
  uint32_t idle_anchor_ms{1U};
  uint32_t idle_retry_after_ms{0U};

  void reset() noexcept { *this = DisplayLifecycleController{}; }

  constexpr bool want_disp_poller() const noexcept {
    return !screen_off_standby && !poller_held && !anim_suppressed;
  }

  void note_activity(uint32_t now_ms) noexcept {
    idle_anchor_ms = (now_ms != 0U) ? now_ms : 1U;
    idle_retry_after_ms = 0U;
  }

  void disarm_idle() noexcept {
    idle_anchor_ms = 0U;
    idle_retry_after_ms = 0U;
  }

  static void resolve_standby_wake_greeting(uint32_t now_ms, uint32_t sleep_start_time,
                                            uint32_t &standby_entered_ms,
                                            bool wake_greeting_enabled,
                                            bool &wake_greeting_pending) noexcept;

  void on_boot_active(uint32_t now_ms, int &nav_power_state, uint32_t &sleep_start_time,
                      uint32_t &standby_entered_ms) noexcept;

  void on_usb_unplugged_standby(uint32_t now_ms, int nav_power_state,
                                uint32_t &sleep_start_time) noexcept;

  void on_standby_idle_anchor(uint32_t now_ms, int nav_power_state, bool usb_connected,
                              uint32_t &sleep_start_time) noexcept;

  void refresh_standby_entered_ms(uint32_t now_ms, uint32_t &standby_entered_ms) noexcept;

  void on_wake_active(uint32_t now_ms, int &nav_power_state, uint32_t &sleep_start_time,
                      uint32_t &standby_entered_ms, bool wake_greeting_enabled,
                      bool &wake_greeting_pending) noexcept;

  void on_enter_screensaver(uint32_t now_ms, int &nav_power_state, uint32_t &sleep_start_time,
                            uint32_t &standby_entered_ms, bool manual = false) noexcept;

  void on_enter_standby_off(uint32_t now_ms, int &nav_power_state, uint32_t &sleep_start_time,
                            uint32_t &standby_entered_ms) noexcept;

  void on_prepare_hibernate(int &nav_power_state, uint32_t &sleep_start_time) noexcept;

  void on_ota_begin(int &nav_power_state, uint32_t &sleep_start_time) noexcept;

  void on_ota_end(uint32_t now_ms, int &nav_power_state, uint32_t &sleep_start_time) noexcept;

  DisplaySupervisorActions evaluate_1s(uint32_t now_ms, const DisplaySupervisorInputs &in,
                                       int &nav_power_state, uint32_t &sleep_start_time,
                                       uint32_t &standby_entered_ms,
                                       bool &wake_greeting_pending) noexcept;
};

DisplayLifecycleController &display_lifecycle() noexcept;

inline uint32_t &last_screen_wake_ms() { return display_lifecycle().last_wake_ms; }

inline uint32_t &last_user_touch_ms() { return display_lifecycle().last_touch_ms; }

inline bool &screen_is_off_standby() { return display_lifecycle().screen_off_standby; }

inline bool &disp_poller_held() { return display_lifecycle().poller_held; }

inline bool &anim_poller_suppressed() { return display_lifecycle().anim_suppressed; }

inline bool &hibernate_ui_prepared() { return display_lifecycle().hibernate_prepared; }

struct VaDisplayRestore {
  bool armed = false;
  int prior_state = 0;  // 0 active, 1 screensaver, 2 off
  uint32_t session_start_ms = 0;

  void capture(int display_power_state, bool brightness_on, uint32_t now_ms, bool force) {
    if (armed && !force) return;
    armed = true;
    prior_state = brightness_on ? display_power_state : 2;
    session_start_ms = (now_ms == 0) ? 1U : now_ms;
  }
  bool touched_since_start(uint32_t last_touch_ms) const {
    return armed && last_touch_ms != 0 && static_cast<int32_t>(last_touch_ms - session_start_ms) > 0;
  }
};

inline VaDisplayRestore &va_display_restore() {
  static VaDisplayRestore r;
  return r;
}

inline constexpr uint32_t kBatteryMotionWindowMs = 35000U;

inline bool battery_motion_allowed(bool usb_on, uint32_t now_ms, uint32_t last_touch_ms = 0) {
#if LATTER_IS_STATIONARY
  (void)usb_on;
  (void)now_ms;
  (void)last_touch_ms;
  return true;
#else
  if (usb_on) return true;
  const uint32_t last_wt = latest_monotonic_ts(last_screen_wake_ms(), last_user_touch_ms(), now_ms);
  const uint32_t last = latest_monotonic_ts(last_wt, last_touch_ms, now_ms);
  return (last != 0U) && (monotonic_elapsed_ms(now_ms, last) < kBatteryMotionWindowMs);
#endif
}

}  // namespace latter_core
