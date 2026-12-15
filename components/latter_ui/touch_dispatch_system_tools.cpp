// ==============================================================================
// Latter Compiled On-Device System, Remote & Tools Touch Dispatch
// (components/latter_ui/touch_dispatch_system_tools.cpp)
// ==============================================================================

#include "touch_dispatch_internal.h"
#include "ui_control_grid.h"
#include "ui_pages.h"
#include "ui_touch_recognizer.h"
#include "hal_display_lifecycle.h"
#include "hal_panel_power.h"
#include "latter_actions.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#ifdef USE_ESP32
#include <esp_random.h>
#endif

namespace latter_ui {
using namespace latter_core;
using namespace touch_detail;

void remote_dpad_feedback_dirty_band(int &out_y0, int &out_y1) noexcept;
void remote_dpad_ring_dirty_band(int &out_y0, int &out_y1) noexcept;
void remote_volume_dirty_band(int &out_y0, int &out_y1) noexcept;
void arm_remote_dpad_repeat_timeout() noexcept;

namespace {

inline void schedule_remote_feedback_band(const UiTouchRuntime &rt) noexcept {
  int fy0 = 0, fy1 = SCREEN_H - 1;
  remote_dpad_feedback_dirty_band(fy0, fy1);
  rt.schedule_band_disp(fy0, fy1);
}

inline void schedule_remote_dpad_and_feedback_band(const UiTouchRuntime &rt) noexcept {
  int fy0 = 0, fy1 = SCREEN_H - 1;
  int ry0 = 0, ry1 = SCREEN_H - 1;
  remote_dpad_feedback_dirty_band(fy0, fy1);
  remote_dpad_ring_dirty_band(ry0, ry1);
  rt.schedule_band_disp(std::min(fy0, ry0), std::max(fy1, ry1));
}

inline void do_remote_select_slot(int slot_num) {
  if (!remote_state().slots_summary.empty()) {
    latter_core::emit_remote_action(slot_num, "select_slot");
  }
}

inline uint32_t next_rng_u32() {
#ifdef USE_ESP32
  return esp_random();
#else
  return static_cast<uint32_t>(std::rand());
#endif
}

}  // namespace

namespace touch_detail {

int step_brightness_tap_10pct(int cur_pct) noexcept {
  if (cur_pct < 10 || cur_pct >= 100) return 10;
  return std::min(100, ((cur_pct / 10) + 1) * 10);
}

}  // namespace touch_detail

int TouchGestureEngine::remote_key_for_widget_(uint16_t wid) noexcept {
  switch (wid) {
    case WidgetId::REMOTE_DPAD_UP:    return 0;
    case WidgetId::REMOTE_DPAD_DOWN:  return 1;
    case WidgetId::REMOTE_DPAD_LEFT:  return 2;
    case WidgetId::REMOTE_DPAD_RIGHT: return 3;
    case WidgetId::REMOTE_DPAD_OK:    return 4;
    case WidgetId::REMOTE_VOL_UP:     return 7;
    case WidgetId::REMOTE_VOL_DOWN:   return 8;
    default: return -1;
  }
}

void TouchGestureEngine::do_remote_send_key_(int key_idx, int target_slot, bool long_press, uint32_t now_override_ms) {
  auto &rs = runtime_state();
  const uint32_t now_ms = TouchGestureEngine::now_or_hal_ms_(now_override_ms);
  stop_remote_dictation_if_active(rs, touch_engine().rt_, now_ms);
  const int res_slot = (target_slot == -1) ? resolve_active_remote_slot(0)
                                           : resolve_active_remote_slot(target_slot);
  const int slot_1based = res_slot + 1;

  static constexpr const char *kCanonicalCmds[11] = {
      "up", "down", "left", "right", "select",
      "back", "home", "volume_up", "volume_down", "toggle", "menu"};
  static constexpr const char *kFeedback[11] = {
      "Up", "Down", "Left", "Right", "Select",
      "Back", "Home", "Vol +", "Vol -", "Toggle Power", "Menu"};
  static constexpr const char *kHoldFeedback[11] = {
      "Hold Up", "Hold Down", "Hold Left", "Hold Right", "Hold OK",
      "Hold Back", "Hold Home", "Vol +", "Vol -", "Toggle Power", "Hold Menu"};
  const int k = (key_idx >= 0 && key_idx < 11) ? key_idx : 0;
  const char *act = long_press
                        ? "long_press"
                        : ((k == 7) ? "volume_up"
                                    : ((k == 8) ? "volume_down"
                                                : ((k == 9) ? "toggle" : "command")));
  const char *cmd = kCanonicalCmds[k];
  const std::string *t_names = remote_slots_name();
  if (k == 9 && !t_names[res_slot].empty()) {
    rs.remote.action_feedback = "Power: " + t_names[res_slot];
  } else {
    rs.remote.action_feedback = long_press ? kHoldFeedback[k] : kFeedback[k];
  }
  rs.remote.feedback_timer = TouchGestureEngine::now_or_hal_ms_(now_override_ms);
  if (!remote_state().slots_summary.empty()) {
    latter_core::emit_remote_action(slot_1based, act, cmd);
  }
}

void TouchGestureEngine::do_remote_step_volume_(int dir, int act_slot, const UiTouchRuntime &rt,
                                                uint32_t now_ms, bool from_render_frame) {
  auto &rs = runtime_state();
  rs.remote.vol_subpage_enter_ms = (now_ms == 0U) ? 1U : now_ms;
  const uint16_t caps = remote_vol_caps();
  const bool was_muted = remote_vol_muted();
  bool unmuted = false;
  if ((caps & kRemVolSet) != 0U && remote_target_vol_pct() >= 0) {
    const int step_sz = std::clamp(
        static_cast<int>(std::round(rt.num_val(UiNumberId::VOLUME_STEP_SIZE))), 1, 10);
    const int next_pct = std::clamp(remote_target_vol_pct() + dir * step_sz, 0, 100);
    set_remote_local_volume(next_pct, now_ms);
    if (was_muted && dir > 0 && next_pct > 0) {
      set_remote_local_mute(false, now_ms);
      unmuted = true;
    }
    if (!remote_state().slots_summary.empty()) {
      latter_core::emit_remote_action(act_slot + 1, "volume_set", "", nullptr, 0.0f, next_pct);
    }
  } else {
    TouchGestureEngine::do_remote_send_key_((dir > 0) ? 7 : 8, act_slot, false, now_ms);
  }
  if (unmuted) {
    mark_dirty_full();
    if (!from_render_frame) rt.schedule_disp();
  } else {
    int vy0 = 0, vy1 = SCREEN_H - 1;
    remote_volume_dirty_band(vy0, vy1);
    if (from_render_frame) {
      mark_dirty_band(vy0, vy1);
    } else {
      rt.schedule_band_disp(vy0, vy1);
    }
  }
}

void TouchGestureEngine::do_remote_toggle_mute_(int act_slot, const UiTouchRuntime &rt,
                                                uint32_t now_ms, bool from_popover) {
  auto &rs = runtime_state();
  const bool next_m = !remote_vol_muted();
  set_remote_local_mute(next_m, now_ms);
  if (!remote_state().slots_summary.empty()) {
    latter_core::emit_remote_action(act_slot + 1, "volume_mute");
  }
  if (from_popover) {
    rs.remote.vol_subpage_enter_ms = (now_ms == 0U) ? 1U : now_ms;
  } else {
    rs.remote.action_feedback = next_m ? "Muted" : "Unmuted";
    rs.remote.feedback_timer = TouchGestureEngine::now_or_hal_ms_(now_ms);
  }
  mark_dirty_full();
  rt.schedule_disp();
}

bool TouchGestureEngine::handle_down_system_tools_(TouchGestureEngine &eng, int tx, int ty,
                                                 uint32_t now_ms, const HitRegion *hit,
                                                 uint16_t wid, uint32_t tkey) {
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  auto &rt = eng.rt_;
  auto &gest = touch_gesture();
  const auto &ly = layout();

  auto back_to_sys_root = [&]() {
    rs.nav.system_menu_mode = 0;
    rs.nav.menu_scroll_active = false;
    if (TouchGestureEngine::return_from_shortcut_origin_(rs, rt, now_ms)) return;
    mark_dirty_full();
    rt.schedule_disp();
  };

  if (rs.nav.gui_page == PageId::SYSTEM) {
    const int mode = rs.nav.system_menu_mode;
    const auto pol = prefs.settings_access_policy_enum();
    const bool locked_settings =
        (pol == SettingsAccessPolicy::StudioOnly) ||
        (pol == SettingsAccessPolicy::RequirePin && !rs.nav.settings_pin_unlocked);
    if (locked_settings && mode != SystemMenuMode::SYSTEM_INFO) {
      ui::pin_pad_scrub();
      rs.nav.system_menu_mode = SystemMenuMode::DASHBOARD;
      rs.nav.pending_settings_route = RouteId::NONE;
      rs.nav.pending_settings_origin = ShortcutOrigin::NONE;
      eng.navigate_home(now_ms);
      return true;
    }
    if (mode == SystemMenuMode::DISPLAY || mode == SystemMenuMode::INTERFACE ||
        mode == SystemMenuMode::AUDIO || mode == SystemMenuMode::POWER ||
        mode == SystemMenuMode::PRESENCE || mode == SystemMenuMode::SYSTEM) {
      if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        back_to_sys_root();
      }
      return true;
    }
    if (mode == SystemMenuMode::SYSTEM_INFO) {
      if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        if (locked_settings) {
          rs.nav.system_menu_mode = SystemMenuMode::DASHBOARD;
          if (!TouchGestureEngine::return_from_shortcut_origin_(rs, rt, now_ms)) {
            touch_engine().navigate_home(now_ms);
          }
          return true;
        }
        if (TouchGestureEngine::return_from_shortcut_origin_(rs, rt, now_ms)) return true;
        rs.nav.system_menu_mode = SystemMenuMode::SYSTEM;
        mark_dirty_full();
        rt.schedule_disp();
      }
      return true;
    }
    if (mode == SystemMenuMode::CONFIRM_RESTART || mode == SystemMenuMode::CONFIRM_UPDATE) {
      return true;
    }
    if (mode == SystemMenuMode::UPDATE) {
      if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rs.nav.update_check_state = 0;
        if (TouchGestureEngine::return_from_shortcut_origin_(rs, rt, now_ms)) return true;
        rs.nav.system_menu_mode = SystemMenuMode::SYSTEM;
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
      if (wid == WidgetId::SYS_PRIMARY_BTN && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const bool has_update = is_newer_semver(
            rt.fw_latest_version, (rt.fw_version != nullptr) ? rt.fw_version : "0.0.0");
        if (has_update) {
          rs.nav.system_menu_mode = SystemMenuMode::CONFIRM_UPDATE;
          mark_dirty_full();
          rt.schedule_disp();
        } else if (rs.nav.update_check_state == 0) {
          rs.nav.update_check_state = 1;
          rs.nav.update_check_timer = now_ms;
          rt.cmd(UiHostCmd::CHECK_FIRMWARE_UPDATE);
          rt.schedule_disp();
        }
      }
      return true;
    }
    if (mode == SystemMenuMode::COLOR_WHEEL) {
      if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rs.nav.system_menu_mode = SystemMenuMode::DISPLAY;
        rt.cmd(UiHostCmd::APPLY_THEME_PRESET);
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
      if (wid == WidgetId::COLOR_WHEEL_SAVE && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        uint32_t color_effects = 0;
        latter_core::record_local_custom_color_save(prefs.custom_theme_rgb, now_ms, color_effects);
        rt.cmd(UiHostCmd::APPLY_THEME_PRESET);
        rs.nav.system_menu_mode = SystemMenuMode::DISPLAY;
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
      if (wid == WidgetId::COLOR_WHEEL_RING) {
        float hue = 0.0f, sat = 1.0f;
        if (ui::hsv_wheel_pick(tx, ty, ui::system_color_wheel_geom(), hue, sat)) {
          gest.axis_lock = GestureAxisLock::Slider;
          gest.tap_cancelled = true;
          color_wheel_hue_deg() = hue;
          color_wheel_sat() = sat;
          const UiColor c = hsv_to_rgb(hue / 360.0f, sat, 1.0f);
          prefs.custom_theme_rgb = (static_cast<uint32_t>(c.r) << 16) |
                                   (static_cast<uint32_t>(c.g) << 8) |
                                   static_cast<uint32_t>(c.b);
          if (rt.theme_primary != nullptr) {
            apply_custom_rgb_slot(prefs.custom_theme_rgb, rt.theme_primary);
          }
          rt.schedule_disp();
        }
      }
      return true;
    }
    return true;
  }

  if (rs.nav.gui_page == PageId::REMOTE) {
    const int act_slot = resolve_active_remote_slot(rs.remote.active_slot);
    rs.remote.active_slot = act_slot;

    if (hit != nullptr && (hit->flags & kHitLongPress) != 0U) {
      gest.arm_long_press(wid, hit->param);
      gest.pressed_wid = wid;
      schedule_core_timeout(kTimeoutTouchLongPressId, kinematics::kLongPressHoldMs, []() {
        touch_engine().tick(TouchGestureEngine::now_or_hal_ms_(last_user_touch_ms()));
      });
      if (wid == WidgetId::REMOTE_DPAD_OK) {
        int ry0 = 0, ry1 = SCREEN_H - 1;
        remote_dpad_ring_dirty_band(ry0, ry1);
        rt.schedule_band_disp(ry0, ry1);
      } else {
        rt.schedule_band_disp(std::max(0, static_cast<int>(hit->y0) - 6),
                              std::min(SCREEN_H - 1, static_cast<int>(hit->y1) + 6));
      }
      return true;
    }

    if (wid == WidgetId::BACK_BUTTON && rs.nav.remote_subpage != RemoteSubpage::DPAD) {
      if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rs.nav.remote_subpage = RemoteSubpage::DPAD;
        rs.remote.vol_subpage_enter_ms = 0U;
        const int bar_count = remote_mode_bar_count(rs);
        const int vis_cap = std::clamp(ly.dock_slot_count, 1, kMaxDockSlots);
        rs.remote.mode_bar_win_start =
            (vis_cap < bar_count)
                ? 0
                : get_mode_bar_start_index(bar_count, rs.remote.mode_bar_win_start, vis_cap);
        mode_bar_anim().snap(rs.remote.mode_bar_win_start, -1);
        mark_dirty_full();
        rt.schedule_disp();
      }
      return true;
    }

    if (rs.nav.remote_subpage == RemoteSubpage::DEVICES) {
      return true;
    }

    if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
      if (wid == WidgetId::REMOTE_VOL_UP || wid == WidgetId::REMOTE_VOL_DOWN) {
        gest.pressed_wid = wid;
        gest.arm_repeat(wid);
        arm_remote_dpad_repeat_timeout();
        if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
          TouchGestureEngine::do_remote_step_volume_(
              (wid == WidgetId::REMOTE_VOL_UP) ? 1 : -1, act_slot, rt, now_ms);
        } else {
          int vy0 = 0, vy1 = SCREEN_H - 1;
          remote_volume_dirty_band(vy0, vy1);
          rt.schedule_band_disp(vy0, vy1);
        }
      }
      return true;
    }

    // RemoteSubpage::DPAD — 0 ms arrow press + pressed highlight + 320/140 ms repeat
    uint16_t eff_wid = wid;
    uint32_t eff_tkey = tkey;
    if (eff_wid == WidgetId::NONE ||
        (eff_wid == WidgetId::REMOTE_SLOT_PILL && (hit == nullptr || !hit->contains(tx, ty)))) {
      const RemoteDpadGeom dp = compute_remote_dpad_geom(current_display_spec());
      const uint16_t dpad_wid = resolve_remote_dpad_widget(tx, ty, dp);
      if (dpad_wid != WidgetId::NONE) {
        eff_wid = dpad_wid;
        eff_tkey = make_tap_target_key(rs.nav.gui_page, eff_wid, 0);
      }
    }

    if (eff_wid >= WidgetId::REMOTE_DPAD_UP && eff_wid <= WidgetId::REMOTE_DPAD_RIGHT) {
      const int remote_key = TouchGestureEngine::remote_key_for_widget_(eff_wid);
      gest.pressed_wid = eff_wid;
      gest.arm_repeat(eff_wid);
      arm_remote_dpad_repeat_timeout();
      if (remote_key >= 0 && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, eff_tkey)) {
        TouchGestureEngine::do_remote_send_key_(remote_key, act_slot, false, now_ms);
      }
      schedule_remote_dpad_and_feedback_band(rt);
    }
    return true;
  }

  if (rs.nav.gui_page != PageId::TOOLS) return false;

  const int sub = rs.nav.tools_subpage;
  if (sub == ToolsSubpage::LAUNCHER) return true;

  auto exit_tool_subpage = [&](bool sync_policy) {
    rs.nav.tools_subpage = 0;
    if (sync_policy) rt.apply_power_policy();
    if (TouchGestureEngine::return_from_shortcut_origin_(rs, rt, now_ms)) return;
    mark_dirty_full();
    rt.schedule_disp();
  };

#if LATTER_ROUND_DISPLAY
  if (sub == ToolsSubpage::STOPWATCH) {
    if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      exit_tool_subpage(false);
      return true;
    }
    if (wid == WidgetId::SW_PRIMARY_BTN && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      if (!rs.stopwatch.running) {
        rs.stopwatch.running = true;
        rs.stopwatch.started_in_analog = true;
        rs.stopwatch.start_time_ms = now_ms - rs.stopwatch.elapsed_ms;
      } else {
        rs.stopwatch.running = false;
        rs.stopwatch.elapsed_ms = now_ms - rs.stopwatch.start_time_ms;
      }
      latter_core::check_and_emit_timer_alarm_state(now_ms);
      rt.schedule_disp();
      return true;
    }
    if (wid == WidgetId::SW_LAP_BTN && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      if (rs.stopwatch.running) {
        record_stopwatch_lap(rs.stopwatch, now_ms - rs.stopwatch.start_time_ms);
      } else if (rs.stopwatch.elapsed_ms > 0) {
        rs.stopwatch.lap_ms = rs.stopwatch.elapsed_ms;
      }
      rt.schedule_disp();
      return true;
    }
    if (wid == WidgetId::SW_RESET_BTN && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.stopwatch.reset();
      latter_core::check_and_emit_timer_alarm_state(now_ms);
      rt.schedule_disp();
    }
    return true;
  }
#endif

  if (sub == ToolsSubpage::DICE) {
    if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      exit_tool_subpage(true);
    } else if (wid == WidgetId::DICE_ROLL_BTN && !dice_state().anim_active &&
               touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      trigger_dice_roll(now_ms, next_rng_u32(), next_rng_u32());
      rt.schedule_disp();
    }
    return true;
  }

  if (sub == ToolsSubpage::FLASHLIGHT) {
    if (ty <= ly.top_edge_zone_y()) return true;
    if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.nav.tools_subpage = 0;
      rt.cmd(UiHostCmd::SYNC_DISPLAY_BRIGHTNESS);
      if (!TouchGestureEngine::return_from_shortcut_origin_(rs, rt, now_ms)) {
        mark_dirty_full();
        rt.schedule_disp();
      }
    }
    return true;
  }

  if (sub == ToolsSubpage::CALCULATOR) {
    if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      reset_calculator_state();
      exit_tool_subpage(false);
    } else if (wid >= WidgetId::CALC_KEY_BASE && wid < WidgetId::CALC_KEY_BASE + 20 &&
               touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
      handle_calculator_key_index(static_cast<int>(wid - WidgetId::CALC_KEY_BASE));
      rt.schedule_disp();
    }
    return true;
  }

  if (sub == ToolsSubpage::LEVEL) {
    if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      exit_tool_subpage(true);
    }
    return true;
  }

  if (sub == ToolsSubpage::COIN_FLIP) {
    if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      exit_tool_subpage(true);
    } else if (wid == WidgetId::COIN_FLIP_BTN && !coin_state().anim_active &&
               touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      trigger_coin_flip(now_ms, next_rng_u32());
      rt.schedule_disp();
    }
  }
  return true;
}

bool TouchGestureEngine::handle_tap_system_tools_(
    int /*tx*/, int /*ty*/, uint32_t now_rel, const HitRegion *hit, uint16_t wid) {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const uint32_t tkey = make_tap_target_key(rs.nav.gui_page, wid, (hit != nullptr) ? hit->param : 0);

  if (rs.nav.gui_page == PageId::SYSTEM) {
    const int mode = rs.nav.system_menu_mode;
    const auto pol = prefs.settings_access_policy_enum();
    const bool locked_settings =
        (pol == SettingsAccessPolicy::StudioOnly) ||
        (pol == SettingsAccessPolicy::RequirePin && !rs.nav.settings_pin_unlocked);
    if (locked_settings && mode != SystemMenuMode::SYSTEM_INFO) {
      ui::pin_pad_scrub();
      rs.nav.system_menu_mode = SystemMenuMode::DASHBOARD;
      rs.nav.pending_settings_route = RouteId::NONE;
      rs.nav.pending_settings_origin = ShortcutOrigin::NONE;
      navigate_home(now_rel);
      return true;
    }
    if (!rs.nav.menu_scroll_active && mode == SystemMenuMode::DASHBOARD) {
      const int total_pages = std::max(1, system_dashboard_page_count());
      if (handle_tile_grid_chevron_tap(wid, hit, now_rel, PageId::SYSTEM,
                                       rs.nav.system_dashboard_page, total_pages, rs, rt_)) {
        return true;
      }
      if (wid >= WidgetId::SYSTEM_CARD_BASE && wid < WidgetId::SYSTEM_CARD_BASE + 16 &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const auto route = static_cast<RouteId>(static_cast<uint8_t>(hit->param));
        switch (route) {
          case RouteId::SETTINGS_DISPLAY:
            rs.nav.system_menu_mode = SystemMenuMode::DISPLAY;
            rs.nav.display_menu_page = 1;
            break;
          case RouteId::SETTINGS_INTERFACE:
            rs.nav.system_menu_mode = SystemMenuMode::INTERFACE;
            rs.nav.interface_menu_page = 1;
            break;
          case RouteId::SETTINGS_AUDIO:
            rs.nav.system_menu_mode = SystemMenuMode::AUDIO;
            break;
          case RouteId::SETTINGS_POWER:
            rs.nav.system_menu_mode = SystemMenuMode::POWER;
            rs.nav.power_menu_page = 1;
            break;
          case RouteId::SETTINGS_PRESENCE:
            rs.nav.system_menu_mode = SystemMenuMode::PRESENCE;
            break;
          case RouteId::SETTINGS_SYSTEM:
            rs.nav.system_menu_mode = SystemMenuMode::SYSTEM;
            break;
          default:
            break;
        }
        mark_dirty_full();
        rt_.schedule_disp();
      }
    } else if (!rs.nav.menu_scroll_active &&
               (mode == SystemMenuMode::DISPLAY || mode == SystemMenuMode::INTERFACE ||
                mode == SystemMenuMode::POWER)) {
      const int per_pg = std::clamp(layout().list_rows, 4, kMaxListSlots);
      const int cur_pg = (mode == SystemMenuMode::POWER)
                             ? rs.nav.power_menu_page
                             : ((mode == SystemMenuMode::INTERFACE) ? rs.nav.interface_menu_page
                                                                    : rs.nav.display_menu_page);
      if ((wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN) &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        int total_rows = 0;
        if (mode == SystemMenuMode::POWER) {
          SysPowerRowId p_rows[6]{};
          total_rows = collect_system_power_rows(p_rows);
        } else if (mode == SystemMenuMode::INTERFACE) {
          SysInterfaceRowId i_rows[5]{};
          total_rows = collect_system_interface_rows(i_rows);
        } else {
          SysDisplayRowId d_rows[6]{};
          total_rows = collect_system_display_rows(prefs, d_rows);
        }
        const int max_pg = std::max(1, (total_rows + per_pg - 1) / per_pg);
        const int target_pg = (wid == WidgetId::CHEVRON_DOWN)
                                  ? std::min(max_pg, cur_pg + 1)
                                  : std::max(1, cur_pg - 1);
        if (target_pg != cur_pg) {
          rs.nav.menu_scroll_active = true;
          rs.nav.menu_scroll_dir = (target_pg > cur_pg) ? 1 : -1;
          rs.nav.menu_scroll_target_page = target_pg;
          rt_.cmd(UiHostCmd::MENU_SCROLL_TRANSITION);
        }
      } else if (mode == SystemMenuMode::POWER &&
                 wid >= WidgetId::SYS_TOGGLE_ROW && wid < WidgetId::SYS_TOGGLE_ROW + kMaxListSlots &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const auto row_id = static_cast<SysPowerRowId>(hit->param);
        switch (row_id) {
          case SysPowerRowId::PICKUP_WAKE:
#if LATTER_HAS_IMU
            rt_.set_select_opt(UiSelectId::PICKUP_WAKE_MODE,
                               cycle_option(rt_.select_opt(UiSelectId::PICKUP_WAKE_MODE),
                                            {"Always On", "Docked Only", "Disabled"}));
#endif
            break;
          case SysPowerRowId::TAP_WAKE:
            rt_.set_select_opt(UiSelectId::TAP_WAKE_MODE,
                               cycle_option(rt_.select_opt(UiSelectId::TAP_WAKE_MODE),
                                            {"Single Tap", "Double Tap", "Docked Only", "Disabled"}));
            break;
          case SysPowerRowId::BATTERY_TIMEOUT:
#if LATTER_HAS_BATTERY
            rt_.set_select_opt(UiSelectId::DISPLAY_OFF_TIMEOUT,
                               cycle_option(rt_.select_opt(UiSelectId::DISPLAY_OFF_TIMEOUT),
                                            {"10s", "15s", "30s", "1 min", "2 min", "Never"}));
#endif
            break;
          case SysPowerRowId::DOCKED_TIMEOUT:
            rt_.set_select_opt(UiSelectId::SCREENSAVER_DOCKED_TIMEOUT,
                               cycle_option(rt_.select_opt(UiSelectId::SCREENSAVER_DOCKED_TIMEOUT),
                                            {"10s", "15s", "30s", "1 min", "2 min", "5 min", "Never"}));
            break;
          case SysPowerRowId::HIBERNATE:
#if LATTER_HAS_BATTERY
            rt_.set_select_opt(UiSelectId::HIBERNATE_TIMEOUT_MODE,
                               cycle_option(rt_.select_opt(UiSelectId::HIBERNATE_TIMEOUT_MODE),
                                            {"5 min", "10 min", "15 min", "30 min", "Disabled"}));
#endif
            break;
          case SysPowerRowId::BEDTIME_SCREEN:
            rt_.set_select_opt(UiSelectId::BEDTIME_DISPLAY,
                               cycle_option(rt_.select_opt(UiSelectId::BEDTIME_DISPLAY),
                                            {"Screen Off", "Ambient Clock"}));
            break;
        }
        rt_.schedule_disp();
      } else if (mode == SystemMenuMode::DISPLAY && touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        if (wid >= WidgetId::COLOR_SWATCH_BASE && wid < WidgetId::COLOR_SWATCH_BASE + 10) {
          rs.nav.system_menu_mode = SystemMenuMode::COLOR_WHEEL;
          mark_dirty_full();
          rt_.schedule_disp();
        } else if (wid == WidgetId::SYS_BRI_SLIDER) {
          const auto bri = resolve_active_brightness_target(
              prefs, weather_state().sun_state, rt_.time_valid,
              rt_.time_valid ? rt_.time_hour : 12,
              area_ctx_state().area_ambient_pct, rs.nav.ambient_bri_override_pct);
          if (bri.kind == ActiveBrightnessTargetKind::AMBIENT ||
              bri.kind == ActiveBrightnessTargetKind::AMBIENT_OVERRIDE) {
            rs.nav.ambient_bri_override_pct = static_cast<int8_t>(
                step_brightness_tap_10pct(static_cast<int>(bri.pct)));
          } else {
            const UiNumberId nid = TouchGestureEngine::brightness_number_id_for_kind_(bri.kind);
            const int cur_pct = static_cast<int>(std::lround(rt_.num_val(nid)));
            rt_.set_num_val(nid, static_cast<float>(step_brightness_tap_10pct(cur_pct)));
          }
          rt_.cmd(UiHostCmd::SYNC_DISPLAY_BRIGHTNESS);
          rt_.schedule_disp();
        } else if (wid >= WidgetId::SYS_TOGGLE_ROW && wid < WidgetId::SYS_TOGGLE_ROW + kMaxListSlots) {
          const auto row_id = static_cast<SysDisplayRowId>(hit->param);
          switch (row_id) {
            case SysDisplayRowId::AUTO_BRIGHT: {
              const std::string next_m = cycle_option(
                  rt_.select_opt(UiSelectId::AUTO_BRIGHTNESS_MODE),
                  {"Disabled", "Sun Synchronized", "Time Schedule", "Ambient Light"});
              rs.nav.ambient_bri_override_pct = -1;
              rt_.set_select_opt(UiSelectId::AUTO_BRIGHTNESS_MODE, next_m, true);
              rt_.cmd(UiHostCmd::SYNC_DISPLAY_BRIGHTNESS);
              break;
            }
            case SysDisplayRowId::BRIGHTNESS:
              break;
            case SysDisplayRowId::COLOR: {
              const std::string next_pal = cycle_option(
                  rt_.select_opt(UiSelectId::ACCENT_COLOR),
                  {"Steel Blue", "Pink", "Blue", "Green", "Custom"});
              rt_.set_select_opt(UiSelectId::ACCENT_COLOR, next_pal);
              if (next_pal == "Custom") {
                rs.nav.system_menu_mode = SystemMenuMode::COLOR_WHEEL;
                mark_dirty_full();
              }
              break;
            }
            case SysDisplayRowId::GLASS_STYLE: {
              const std::string next_gs = cycle_option(
                  rt_.select_opt(UiSelectId::GLASS_STYLE),
                  {"Auto", "Clear", "Dark"});
              rt_.set_select_opt(UiSelectId::GLASS_STYLE, next_gs);
              mark_dirty_full();
              break;
            }
            case SysDisplayRowId::SAVER_MODE: {
              rt_.set_select_opt(UiSelectId::SCREENSAVER_MODE,
                                 cycle_option(rt_.select_opt(UiSelectId::SCREENSAVER_MODE),
                                              {"Docked Only", "Always", "Never"}));
              SysDisplayRowId d_rows[6]{};
              const int new_rows = collect_system_display_rows(persisted_prefs(), d_rows);
              const int new_max_pg = std::max(1, (new_rows + per_pg - 1) / per_pg);
              rs.nav.display_menu_page = std::clamp(rs.nav.display_menu_page, 1, new_max_pg);
              mark_dirty_full();
              break;
            }
            case SysDisplayRowId::SAVER_STYLE:
              if (rt_.select_opt(UiSelectId::SCREENSAVER_MODE) != "Never") {
                const int cur_i = find_pref_option_index(
                    std::span<const std::string_view>{kPrefOptsScreensaverStyle},
                    rt_.select_opt(UiSelectId::SCREENSAVER_STYLE));
                const size_t nxt_i = (cur_i >= 0)
                                         ? ((static_cast<size_t>(cur_i) + 1U) % kPrefOptsScreensaverStyle.size())
                                         : 0U;
                rt_.set_select_opt(UiSelectId::SCREENSAVER_STYLE,
                                   std::string(kPrefOptsScreensaverStyle[nxt_i]));
              }
              break;
          }
          rt_.schedule_disp();
        }
      } else if (mode == SystemMenuMode::INTERFACE &&
                 wid >= WidgetId::SYS_TOGGLE_ROW && wid < WidgetId::SYS_TOGGLE_ROW + kMaxListSlots &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const auto row_id = static_cast<SysInterfaceRowId>(hit->param);
        switch (row_id) {
          case SysInterfaceRowId::FORMAT:
            rt_.set_select_opt(UiSelectId::TIME_FORMAT,
                               prefs.is_24h_format ? "12-Hour (AM/PM)" : "24-Hour");
            break;
          case SysInterfaceRowId::CLOCK_FACE: {
            const int cur_i = find_pref_option_index(
                std::span<const std::string_view>{kPrefOptsClockFace},
                rt_.select_opt(UiSelectId::CLOCK_FACE_STYLE));
            const size_t nxt_i = (cur_i >= 0)
                                     ? ((static_cast<size_t>(cur_i) + 1U) % kPrefOptsClockFace.size())
                                     : 0U;
            rt_.set_select_opt(UiSelectId::CLOCK_FACE_STYLE,
                               std::string(kPrefOptsClockFace[nxt_i]));
            break;
          }
          case SysInterfaceRowId::WEATHER_SKY:
            rt_.sw_toggle(UiSwitchId::HOME_WEATHER_BG);
            break;
          case SysInterfaceRowId::MUSIC_AUTO_OPEN:
            rt_.set_select_opt(UiSelectId::MUSIC_AUTO_OPEN,
                               cycle_option(rt_.select_opt(UiSelectId::MUSIC_AUTO_OPEN),
                                            {"Now Playing", "Lyrics", "Off"}));
            break;
          case SysInterfaceRowId::NAV_BAR_OVERFLOW:
            rt_.set_select_opt(UiSelectId::NAV_BAR_OVERFLOW,
                               cycle_option(rt_.select_opt(UiSelectId::NAV_BAR_OVERFLOW),
                                            {"Scrollable", "More Menu"}));
            mark_dirty_full();
            break;
        }
        rt_.schedule_disp();
      }
    } else if (!rs.nav.menu_scroll_active && mode == SystemMenuMode::AUDIO) {
      if (wid == WidgetId::SYS_ALERT_VOL_SLIDER &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        const float cur_a_f = rt_.num_val(UiNumberId::ALERT_VOLUME);
        const int cur_a = (std::isnan(cur_a_f) || cur_a_f < 20.0f)
                              ? latter_core::kPrefDefaultAlertVolume
                              : static_cast<int>(std::round(cur_a_f));
        const int nxt_a = static_cast<int>(step_wrap_range(static_cast<float>(cur_a), 10.0f, 20.0f, 100.0f));
        rt_.set_num_val(UiNumberId::ALERT_VOLUME, static_cast<float>(nxt_a));
        rt_.schedule_disp();
      } else if (wid >= WidgetId::SYS_TOGGLE_ROW && wid < WidgetId::SYS_TOGGLE_ROW + kMaxListSlots &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const auto row_id = static_cast<SysAudioRowId>(hit->param);
        switch (row_id) {
          case SysAudioRowId::WAKE_MODE:
            rt_.set_select_opt(UiSelectId::VA_WAKE_WORD_MODE,
                               cycle_option(rt_.select_opt(UiSelectId::VA_WAKE_WORD_MODE),
                                            {"Docked Only", "Always On", "Disabled"}));
            break;
          case SysAudioRowId::WAKE_WORD:
            if (rt_.select_opt(UiSelectId::VA_WAKE_WORD_MODE) != "Disabled") {
              rt_.cmd(UiHostCmd::CYCLE_PRIMARY_WAKE_WORD);
            }
            break;
          case SysAudioRowId::ALERT_VOL:
            break;
          case SysAudioRowId::WAKE_SCREEN:
            rt_.sw_toggle(UiSwitchId::VA_WAKE_SCREEN);
            break;
        }
        rt_.schedule_disp();
      }
    } else if (!rs.nav.menu_scroll_active && mode == SystemMenuMode::PRESENCE &&
               wid >= WidgetId::SYS_TOGGLE_ROW && wid < WidgetId::SYS_TOGGLE_ROW + kMaxListSlots &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      const int slot = hit->param;
      if (slot == 0) {
        rt_.sw_toggle(UiSwitchId::BLE_AREA_BEACON);
      } else if (slot == 1 && rt_.sw_state(UiSwitchId::BLE_AREA_BEACON)) {
#if LATTER_HAS_BATTERY
        const size_t next_i = (static_cast<size_t>(prefs.ble_beacon_mode) + 1U) % kPrefOptsBleBeaconMode.size();
        rt_.set_select_opt(UiSelectId::BLE_BEACON_MODE, kPrefOptsBleBeaconMode[next_i]);
#endif
      }
      rt_.schedule_disp();
    } else if (!rs.nav.menu_scroll_active && mode == SystemMenuMode::SYSTEM) {
      if (wid == WidgetId::SYS_SECONDARY_BTN &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rs.nav.system_menu_mode = SystemMenuMode::CONFIRM_RESTART;
        mark_dirty_full();
        rt_.schedule_disp();
      } else if (wid >= WidgetId::SYS_TOGGLE_ROW && wid < WidgetId::SYS_TOGGLE_ROW + kMaxListSlots &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int slot = hit->param;
        if (slot == 0) {
          rs.nav.system_menu_mode = SystemMenuMode::SYSTEM_INFO;
          mark_dirty_full();
          rt_.schedule_disp();
        } else if (slot == 1) {
          rs.nav.system_menu_mode = SystemMenuMode::UPDATE;
          rs.nav.update_check_state = 0;
          mark_dirty_full();
          rt_.schedule_disp();
        }
      }
    } else if (!rs.nav.menu_scroll_active &&
               (mode == SystemMenuMode::CONFIRM_RESTART || mode == SystemMenuMode::CONFIRM_UPDATE)) {
      if (wid == WidgetId::CONFIRM_CANCEL && touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rs.nav.system_menu_mode = (mode == SystemMenuMode::CONFIRM_RESTART)
                                      ? SystemMenuMode::SYSTEM
                                      : SystemMenuMode::UPDATE;
        mark_dirty_full();
        rt_.schedule_disp();
      } else if (wid == WidgetId::CONFIRM_ACCEPT && touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rt_.cmd((mode == SystemMenuMode::CONFIRM_RESTART)
                    ? UiHostCmd::RESTART_DEVICE
                    : UiHostCmd::TRIGGER_FIRMWARE_UPDATE);
      }
    }
    return true;
  }

  if (rs.nav.gui_page == PageId::REMOTE) {
    const int act_slot = resolve_active_remote_slot(rs.remote.active_slot);
    rs.remote.active_slot = act_slot;
    const int bar_count = remote_mode_bar_count(rs);
    const auto return_to_dpad = [&]() {
      rs.nav.remote_subpage = RemoteSubpage::DPAD;
      rs.remote.vol_subpage_enter_ms = 0U;
      const int vis_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
      if (vis_cap < bar_count) {
        rs.remote.mode_bar_win_start = 0;
      } else {
        rs.remote.mode_bar_win_start =
            get_mode_bar_start_index(bar_count, rs.remote.mode_bar_win_start, vis_cap);
      }
      mode_bar_anim().snap(rs.remote.mode_bar_win_start, -1);
      mark_dirty_full();
      rt_.schedule_disp();
    };

    if (handle_mode_bar_window_tap(wid, hit, now_rel, PageId::REMOTE, bar_count,
                                   rs.remote.mode_bar_win_start, rt_,
                                   [&]() {
                                     if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
                                       rs.remote.vol_subpage_enter_ms = (now_rel == 0U) ? 1U : now_rel;
                                     }
                                   })) {
      return true;
    }

    if (hit != nullptr &&
        wid >= WidgetId::MODE_BAR_SLOT_BASE &&
        wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots) {
      const RemModeSlot slot_kind = map_remote_mode_bar_slot(hit->param, remote_has_mic_slot(rs));
      switch (slot_kind) {
        case RemModeSlot::BACK:
          if (remote_dictation_active(rs)) {
            if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
              stop_remote_dictation_if_active(rs, rt_, now_rel, "Cancelled");
              mode_bar_anim().snap(rs.remote.mode_bar_win_start, -1);
              mark_dirty_full();
              rt_.schedule_disp();
            }
          } else if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
            if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
              rs.nav.remote_subpage = RemoteSubpage::DPAD;
              rs.remote.vol_subpage_enter_ms = 0U;
              mode_bar_anim().snap(0, -1);
              TouchGestureEngine::do_remote_send_key_(5, act_slot, false, now_rel);
              mark_dirty_full();
              rt_.schedule_disp();
            }
          } else if (rs.nav.remote_subpage != RemoteSubpage::DPAD) {
            if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
              return_to_dpad();
            }
          } else if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
            TouchGestureEngine::do_remote_send_key_(5, act_slot, false, now_rel);
            schedule_remote_feedback_band(rt_);
          }
          break;
        case RemModeSlot::HOME:
          if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
            const bool was_vol = (rs.nav.remote_subpage == RemoteSubpage::VOLUME);
            if (was_vol) {
              rs.nav.remote_subpage = RemoteSubpage::DPAD;
              rs.remote.vol_subpage_enter_ms = 0U;
              mode_bar_anim().snap(0, -1);
            }
            TouchGestureEngine::do_remote_send_key_(6, act_slot, false, now_rel);
            if (was_vol) {
              mark_dirty_full();
              rt_.schedule_disp();
            } else if (rs.nav.remote_subpage == RemoteSubpage::DPAD) {
              schedule_remote_feedback_band(rt_);
            } else {
              rt_.schedule_disp();
            }
          }
          break;
        case RemModeSlot::MIC:
          if (remote_has_mic_slot(rs) &&
              touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
            if (remote_dictation_active(rs)) {
              stop_remote_dictation_if_active(rs, rt_, now_rel, "Cancelled");
              mode_bar_anim().snap(rs.remote.mode_bar_win_start, -1);
              mark_dirty_full();
              rt_.schedule_disp();
            } else {
              rs.nav.remote_subpage = RemoteSubpage::DPAD;
              rs.remote.vol_subpage_enter_ms = 0U;
              start_remote_dictation(now_rel, rs);
              rt_.cmd(UiHostCmd::START_REMOTE_DICTATION);
              mark_dirty_full();
              rt_.schedule_disp();
            }
          }
          break;
        case RemModeSlot::VOLUME:
          if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
            stop_remote_dictation_if_active(rs, rt_, now_rel);
            if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
              return_to_dpad();
            } else if ((remote_vol_caps() & (kRemVolSet | kRemVolStep | kRemVolMute)) == 0U) {
              rs.remote.action_feedback = "No volume control";
              rs.remote.feedback_timer = TouchGestureEngine::now_or_hal_ms_(now_rel);
              schedule_remote_feedback_band(rt_);
            } else {
              rs.nav.remote_subpage = RemoteSubpage::VOLUME;
              rs.remote.vol_subpage_enter_ms = (now_rel == 0U) ? 1U : now_rel;
              rs.remote.action_feedback.clear();
              mark_dirty_full();
              rt_.schedule_disp();
            }
          }
          break;
      }
      return true;
    }

    if (rs.nav.remote_subpage == RemoteSubpage::DPAD) {
      if (wid == WidgetId::REMOTE_SLOT_PILL &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        stop_remote_dictation_if_active(rs, rt_, now_rel);
        rs.nav.remote_subpage = RemoteSubpage::DEVICES;
        rs.remote.vol_subpage_enter_ms = 0U;
        rs.remote.action_feedback.clear();
        mark_dirty_full();
        rt_.schedule_disp();
      } else if (wid == WidgetId::REMOTE_DPAD_OK &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        TouchGestureEngine::do_remote_send_key_(4, act_slot, false, now_rel);
        schedule_remote_feedback_band(rt_);
      }
    } else if (rs.nav.remote_subpage == RemoteSubpage::DEVICES) {
      if ((wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_RIGHT) &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        int other_slots[MAX_REMOTE_SLOTS] = {0};
        const int other_count = collect_other_remote_slots(act_slot, other_slots);
        const int per_pg = remote_devices_grid_per_page();
        const int max_pg = std::max(0, (other_count - 1) / per_pg);
        remote_control_page() = std::clamp(
            remote_control_page() + ((wid == WidgetId::CHEVRON_LEFT) ? -1 : 1), 0, max_pg);
        mark_dirty_full();
        rt_.schedule_disp();
      } else if (wid == WidgetId::REMOTE_PRIMARY_PWR &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        TouchGestureEngine::do_remote_send_key_(9, act_slot, false, now_rel);
        rt_.schedule_disp();
      } else if (wid == WidgetId::REMOTE_MENU_BTN &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        TouchGestureEngine::do_remote_send_key_(10, act_slot, false, now_rel);
        rt_.schedule_disp();
      } else if (hit != nullptr &&
                 wid >= WidgetId::REMOTE_SEC_PWR && wid < WidgetId::REMOTE_SEC_PWR + 9 &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        TouchGestureEngine::do_remote_send_key_(9, hit->param, false, now_rel);
        rt_.schedule_disp();
      } else if (hit != nullptr &&
                 wid >= WidgetId::REMOTE_SLOT_CARD && wid < WidgetId::REMOTE_SLOT_CARD + 9 &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        stop_remote_dictation_if_active(rs, rt_, now_rel);
        rs.remote.active_slot = hit->param;
        remote_control_page() = 0;
        rs.remote.action_feedback.clear();
        do_remote_select_slot(hit->param + 1);
        return_to_dpad();
      }
    } else if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
      if (wid == WidgetId::REMOTE_VOL_BACKDROP &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_DISMISS, tkey)) {
        return_to_dpad();
      } else if (wid == WidgetId::REMOTE_VOL_MUTE &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        TouchGestureEngine::do_remote_toggle_mute_(act_slot, rt_, now_rel, /*from_popover=*/true);
      }
      // REMOTE_VOL_UP / REMOTE_VOL_DOWN fire at 0 ms on touch-down and repeat on hold.
    }
    return true;
  }

  if (rs.nav.gui_page != PageId::TOOLS) return false;

  if (rs.nav.tools_subpage == ToolsSubpage::LAUNCHER && !rs.nav.menu_scroll_active) {
    const int total_pages = active_tools_launcher_page_count(persisted_prefs());
    if (handle_tile_grid_chevron_tap(wid, hit, now_rel, PageId::TOOLS,
                                     rs.nav.tools_menu_page, total_pages, rs, rt_)) {
      return true;
    }
    if (wid >= WidgetId::TOOLS_CARD_BASE && wid < WidgetId::TOOLS_CARD_BASE + 16 &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      const int target_sub = hit->param;
      if (target_sub > 0) {
        rs.nav.tools_subpage = target_sub;
        if (target_sub == ToolsSubpage::FLASHLIGHT) rt_.cmd(UiHostCmd::SYNC_DISPLAY_BRIGHTNESS);
        else if (target_sub == ToolsSubpage::CALCULATOR) reset_calculator_state();
        rt_.apply_power_policy();
        mark_dirty_full();
        rt_.schedule_disp();
      }
    }
  } else if (rs.nav.tools_subpage == ToolsSubpage::FLASHLIGHT &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    rs.nav.tools_subpage = 0;
    rt_.cmd(UiHostCmd::SYNC_DISPLAY_BRIGHTNESS);
    if (!TouchGestureEngine::return_from_shortcut_origin_(rs, rt_, now_rel)) {
      mark_dirty_full();
      rt_.schedule_disp();
    }
  }
  return true;
}

}  // namespace latter_ui
