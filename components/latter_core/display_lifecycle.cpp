#if __has_include("hal_display_lifecycle.h")
#include "hal_display_lifecycle.h"
#else
#include "../../include/hal_display_lifecycle.h"
#endif

namespace latter_core {

DisplayLifecycleController &display_lifecycle() noexcept {
  static DisplayLifecycleController ctrl{};
  return ctrl;
}

void DisplayLifecycleController::resolve_standby_wake_greeting(
    uint32_t now_ms, uint32_t sleep_start_time, uint32_t &standby_entered_ms,
    bool wake_greeting_enabled, bool &wake_greeting_pending) noexcept {
  const uint32_t start_ms = (sleep_start_time != 0U) ? sleep_start_time : standby_entered_ms;
  standby_entered_ms = 0U;
  if (wake_greeting_enabled && start_ms != 0U &&
      monotonic_elapsed_ms(now_ms, start_ms) >= kStandbyGreetingMinMs) {
    wake_greeting_pending = true;
  }
}

void DisplayLifecycleController::on_boot_active(uint32_t now_ms, int &nav_power_state,
                                                uint32_t &sleep_start_time,
                                                uint32_t &standby_entered_ms) noexcept {
  hibernate_prepared = false;
  manual_screensaver = false;
  screen_off_standby = false;
  poller_held = false;
  anim_suppressed = false;
  state = DisplayPowerState::Active;
  last_wake_ms = (now_ms != 0U) ? now_ms : 1U;
  sleep_start_time = 0U;
  standby_entered_ms = 0U;
  nav_power_state = 0;
  note_activity(now_ms);
}

void DisplayLifecycleController::on_usb_unplugged_standby(uint32_t now_ms, int nav_power_state,
                                                          uint32_t &sleep_start_time) noexcept {
  if (nav_power_state == 2) {
    sleep_start_time = (now_ms != 0U) ? now_ms : 1U;
  }
}

void DisplayLifecycleController::on_standby_idle_anchor(uint32_t now_ms, int nav_power_state,
                                                        bool usb_connected,
                                                        uint32_t &sleep_start_time) noexcept {
  if (nav_power_state == 2 && !usb_connected && sleep_start_time == 0U) {
    sleep_start_time = (now_ms != 0U) ? now_ms : 1U;
  }
}

void DisplayLifecycleController::refresh_standby_entered_ms(
    uint32_t now_ms, uint32_t &standby_entered_ms) noexcept {
  standby_entered_ms = (now_ms != 0U) ? now_ms : 1U;
}

void DisplayLifecycleController::on_wake_active(uint32_t now_ms, int &nav_power_state,
                                                uint32_t &sleep_start_time,
                                                uint32_t &standby_entered_ms,
                                                bool wake_greeting_enabled,
                                                bool &wake_greeting_pending) noexcept {
  resolve_standby_wake_greeting(
      now_ms, sleep_start_time, standby_entered_ms, wake_greeting_enabled, wake_greeting_pending);
  hibernate_prepared = false;
  manual_screensaver = false;
  screen_off_standby = false;
  anim_suppressed = false;
  poller_held = false;
  state = DisplayPowerState::Active;
  last_wake_ms = now_ms;
  sleep_start_time = 0U;
  nav_power_state = 0;
  note_activity(now_ms);
}

void DisplayLifecycleController::on_enter_screensaver(uint32_t now_ms, int &nav_power_state,
                                                      uint32_t &sleep_start_time,
                                                      uint32_t &standby_entered_ms,
                                                      bool manual) noexcept {
  if (manual) {
    disarm_idle();
  } else {
    idle_retry_after_ms = 0U;
  }
  screen_off_standby = false;
  anim_suppressed = false;
  manual_screensaver = manual;
  state = DisplayPowerState::Screensaver;
  nav_power_state = 1;
  sleep_start_time = 0U;
  if (standby_entered_ms == 0U) {
    standby_entered_ms = (now_ms != 0U) ? now_ms : 1U;
  }
}

void DisplayLifecycleController::on_enter_standby_off(uint32_t now_ms, int &nav_power_state,
                                                      uint32_t &sleep_start_time,
                                                      uint32_t &standby_entered_ms) noexcept {
  disarm_idle();
  screen_off_standby = true;
  anim_suppressed = false;
  manual_screensaver = false;
  state = DisplayPowerState::OffStandby;
  nav_power_state = 2;
  const uint32_t ts = (now_ms != 0U) ? now_ms : 1U;
  sleep_start_time = ts;
  if (standby_entered_ms == 0U) {
    standby_entered_ms = ts;
  }
}

void DisplayLifecycleController::on_prepare_hibernate(int &nav_power_state,
                                                      uint32_t &sleep_start_time) noexcept {
  disarm_idle();
  screen_off_standby = false;
  anim_suppressed = false;
  manual_screensaver = false;
  hibernate_prepared = true;
  state = DisplayPowerState::Hibernating;
  sleep_start_time = 0U;
  nav_power_state = 0;
}

void DisplayLifecycleController::on_ota_begin(int &nav_power_state,
                                              uint32_t &sleep_start_time) noexcept {
  disarm_idle();
  screen_off_standby = false;
  poller_held = true;
  anim_suppressed = false;
  manual_screensaver = false;
  state = DisplayPowerState::Ota;
  sleep_start_time = 0U;
  nav_power_state = 0;
}

void DisplayLifecycleController::on_ota_end(uint32_t now_ms, int &nav_power_state,
                                            uint32_t &sleep_start_time) noexcept {
  nav_power_state = 0;
  sleep_start_time = 0U;
  poller_held = false;
  anim_suppressed = false;
  state = DisplayPowerState::Active;
  note_activity(now_ms);
}

DisplaySupervisorActions DisplayLifecycleController::evaluate_1s(
    uint32_t now_ms, const DisplaySupervisorInputs &in, int &nav_power_state,
    uint32_t &sleep_start_time, uint32_t &standby_entered_ms,
    bool &wake_greeting_pending) noexcept {
  DisplaySupervisorActions out{};

  if (nav_power_state != 0) {
    if (standby_entered_ms == 0U) {
      standby_entered_ms = (sleep_start_time != 0U) ? sleep_start_time : ((now_ms != 0U) ? now_ms : 1U);
    }
  } else if (standby_entered_ms != 0U) {
    resolve_standby_wake_greeting(
        now_ms, sleep_start_time, standby_entered_ms,
        in.wake_greeting_enabled && !in.bedtime_active, wake_greeting_pending);
  }

  if (nav_power_state == 0 && !in.panel_brightness_on && !in.is_hibernating &&
      !in.ota_in_progress && now_ms > 10000U) {
    out.turn_screen_off_now = true;
  }

  if (in.ota_in_progress) {
    state = DisplayPowerState::Ota;
    disarm_idle();
  } else if (in.is_hibernating) {
    state = DisplayPowerState::Hibernating;
    disarm_idle();
  } else if (nav_power_state == 1) {
    state = DisplayPowerState::Screensaver;
    if (!out.turn_screen_off_now && !in.bedtime_active && in.screen_off_timeout_ms > 0U &&
        !in.showcase_active && !in.voice_or_announce_busy && !in.alert_or_stopwatch_busy) {
      const uint32_t off_anchor =
          (!manual_screensaver && idle_anchor_ms != 0U) ? idle_anchor_ms : standby_entered_ms;
      if (off_anchor != 0U &&
          monotonic_elapsed_ms(now_ms, off_anchor) >= in.screen_off_timeout_ms) {
        disarm_idle();
        out.turn_screen_off_now = true;
      }
    }
  } else if (nav_power_state == 2) {
    state = DisplayPowerState::OffStandby;
    disarm_idle();
  } else {
    state = DisplayPowerState::Active;
    if (!out.turn_screen_off_now) {
      if (in.bedtime_active) {
        const uint32_t bt_idle_ms = clamp_idle_timeout_for_bedtime(in.screen_off_timeout_ms, true);
        if (idle_anchor_ms == 0U || in.voice_or_announce_busy || in.showcase_active) {
          note_activity(now_ms);
        } else if (monotonic_elapsed_ms(now_ms, idle_anchor_ms) >= bt_idle_ms) {
          const bool retry_ready = (idle_retry_after_ms == 0U) ||
                                   (static_cast<int32_t>(now_ms - idle_retry_after_ms) >= 0);
          if (retry_ready) {
            const bool inhibited = in.alert_or_stopwatch_busy || in.in_hand_hold ||
                                   in.active_tool_awake || in.active_game_running;
            if (inhibited) {
              const uint32_t next_try = now_ms + 2000U;
              idle_retry_after_ms = (next_try != 0U) ? next_try : 1U;
            } else {
              disarm_idle();
              out.enter_standby_now = true;
            }
          }
        }
      } else {
        const bool mains_or_stat = in.is_stationary || !in.has_battery;
        const bool ss_allowed =
            screensaver_allowed_for_power(in.screensaver_mode, mains_or_stat, in.usb_connected);
        const uint32_t ss_ms = ss_allowed ? in.screensaver_timeout_ms : 0U;
        const uint32_t off_ms = in.screen_off_timeout_ms;
        if (ss_ms == 0U && off_ms == 0U) {
          disarm_idle();
        } else if (idle_anchor_ms == 0U || in.voice_or_announce_busy || in.showcase_active) {
          note_activity(now_ms);
        } else {
          const uint32_t elapsed = monotonic_elapsed_ms(now_ms, idle_anchor_ms);
          const bool want_off = (off_ms > 0U) && (elapsed >= off_ms);
          const bool want_ss = (!want_off) && (ss_ms > 0U) && (elapsed >= ss_ms);
          if (want_off || want_ss) {
            const bool retry_ready = (idle_retry_after_ms == 0U) ||
                                     (static_cast<int32_t>(now_ms - idle_retry_after_ms) >= 0);
            if (retry_ready) {
              const bool inhibited = in.alert_or_stopwatch_busy || in.in_hand_hold ||
                                     in.active_tool_awake || in.active_game_running;
              if (inhibited) {
                const uint32_t next_try = now_ms + 2000U;
                idle_retry_after_ms = (next_try != 0U) ? next_try : 1U;
              } else if (want_off) {
                disarm_idle();
                out.turn_screen_off_now = true;
              } else {
                idle_retry_after_ms = 0U;
                out.enter_standby_now = true;
              }
            }
          }
        }
      }
    }
  }

  if (in.has_battery) {
    const uint32_t hib_timeout_ms = in.hibernate_timeout_ms;
    const bool in_standby = (nav_power_state == 2) || (nav_power_state == 1) || !in.panel_brightness_on;
    if (in_standby && !in.hibernate_blocked && !in.showcase_active) {
      if (sleep_start_time == 0U) {
        sleep_start_time = (now_ms != 0U) ? now_ms : 1U;
      } else if (hib_timeout_ms > 0U &&
                 monotonic_elapsed_ms(now_ms, sleep_start_time) >= hib_timeout_ms) {
        sleep_start_time = 0U;
        out.start_hibernate_countdown_now = true;
      }
    } else {
      sleep_start_time = 0U;
    }
  }

  return out;
}

}  // namespace latter_core
