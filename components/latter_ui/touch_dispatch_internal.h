#pragma once

// ==============================================================================
// Latter Touch Dispatch Internal Cross-TU Declarations
// (components/latter_ui/touch_dispatch_internal.h)
// Component-local internal header; NOT part of staged include/ public API.
// ==============================================================================

#include "ui_touch_engine.h"
#include "ui_touch_recognizer.h"
#include "audio_router.h"
#include "hal_panel_power.h"
#include "latter_actions.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

namespace latter_ui::touch_detail {

inline bool is_thumb_roll_eligible_button(const latter_core::DeviceRuntimeState &rs,
                                          const HitRegion *h) noexcept {
  if (h == nullptr || h->widget_id == WidgetId::NONE) return false;
  if ((h->flags & (kHitHorizSlider | kHitVertSlider)) != 0U) return false;
  switch (h->widget_id) {
    case WidgetId::VA_CANCEL_BTN:
    case WidgetId::MUSIC_TAKEOVER_BACKDROP:
    case WidgetId::REMOTE_VOL_BACKDROP:
    case WidgetId::CAM_VIDEO_TAP:
    case WidgetId::GAME_BOARD_TAP:
    case WidgetId::COLOR_WHEEL_RING:
    case WidgetId::QUICK_HIBERNATE_BTN:
      return false;
    default:
      break;
  }
  if (rs.nav.gui_page == latter_core::PageId::GAMES && rs.nav.active_game > 0 &&
      h->widget_id != WidgetId::BACK_BUTTON && h->widget_id != WidgetId::GAME_OVER_CTA) {
    return false;
  }
  if (h->width() >= (SCREEN_W * 4) / 5 && h->height() >= (SCREEN_H * 3) / 5) {
    return false;
  }
  return true;
}

inline bool hit_region_contains_with_halo(const HitRegion &reg, int tx, int ty, int halo_px) noexcept {
  if ((reg.flags & kHitCircle) != 0U) {
    const int dx = tx - reg.cx();
    const int dy = ty - reg.cy();
    const int r = reg.radius() + std::max(4, static_cast<int>(reg.hit_pad)) + halo_px;
    return (dx * dx + dy * dy) <= (r * r);
  }
  const int pad = static_cast<int>(reg.hit_pad) + halo_px;
  return tx >= (static_cast<int>(reg.x0) - pad) && tx <= (static_cast<int>(reg.x1) + pad) &&
         ty >= (static_cast<int>(reg.y0) - pad) && ty <= (static_cast<int>(reg.y1) + pad);
}

inline const HitRegion *try_recover_thumb_roll_tap(const latter_core::DeviceRuntimeState &rs,
                                                    const TouchGestureState &gest,
                                                    int tx, int ty,
                                                    uint32_t now_rel,
                                                    int eff_tap_max,
                                                    bool extra_blocked) noexcept {
  if (extra_blocked || gest.swipe_committed || gest.long_press_fired ||
      gest.axis_lock == GestureAxisLock::Slider) {
    return nullptr;
  }
  const auto &ly = layout();
  const int dx = tx - gest.start_x;
  const int dy = ty - gest.start_y;
  const uint32_t dur_ms = (now_rel >= gest.start_ms) ? (now_rel - gest.start_ms) : 0U;
  const int roll_max_px = std::max(eff_tap_max, ly.mm_to_px(kinematics::kButtonRollMaxMm));
  const int rev_tol_px = std::max(2, ly.mm_to_px(kinematics::kButtonRollReversalTolMm));
  const int net_major = std::max(std::abs(dx), std::abs(dy));
  if (dur_ms > kinematics::kButtonRollMaxMs ||
      gest.max_travel > roll_max_px ||
      (net_major + rev_tol_px) < gest.max_travel) {
    return nullptr;
  }
  const HitRegion *start_hit = frame_hits().hit_test(gest.start_x, gest.start_y, kHitTap);
  if (!is_thumb_roll_eligible_button(rs, start_hit)) {
    return nullptr;
  }
  const HitRegion *end_hit = frame_hits().hit_test(tx, ty, kHitTap);
  const int halo_px = std::max(4, ly.mm_to_px(kinematics::kButtonRollReleaseHaloMm));
  if (end_hit == start_hit ||
      (end_hit == nullptr && hit_region_contains_with_halo(*start_hit, tx, ty, halo_px))) {
    return start_hit;
  }
  return nullptr;
}

// Unified app-exit teardown & mode-bar/tile-grid archetype controllers (D-101)
void leave_active_app(latter_core::DeviceRuntimeState &rs,
                      const UiTouchRuntime &rt,
                      uint32_t now_ms,
                      int next_page,
                      bool force_stop_intercom = false);

inline void quick_actions_hib_thumb_span(
    const HitRegion &sl, int &out_thumb_r, int &out_min_x, int &out_max_x) noexcept {
  const int hib_inset = std::max(3, dp_px(4));
  out_thumb_r = std::max(12, sl.height() / 2 - hib_inset);
  out_min_x = static_cast<int>(sl.x0) + hib_inset + out_thumb_r;
  out_max_x = std::max(out_min_x + 1, static_cast<int>(sl.x1) + 1 - hib_inset - out_thumb_r);
}

inline void snap_mode_bar_entry(int win_start, int active_idx) noexcept {
  mode_bar_anim().snap(win_start, active_idx);
}

template <typename OnWinStepFn>
inline HitOutcome handle_mode_bar_window_tap(const HitEvent &ev,
                                             int tab_count,
                                             int &win_start,
                                             OnWinStepFn &&on_win_step) {
  if (ev.widget_id != WidgetId::MODE_BAR_LEFT && ev.widget_id != WidgetId::MODE_BAR_RIGHT) {
    return HitOutcome::Ignored;
  }
  const int vis_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
  if (latter_core::step_mode_bar_window_page(
          win_start, (ev.widget_id == WidgetId::MODE_BAR_RIGHT) ? 1 : -1, tab_count, vis_cap)) {
    on_win_step();
    return HitOutcome::Schedule;
  }
  return HitOutcome::NoRedraw;
}

template <typename OnSelectFn>
inline HitOutcome handle_mode_bar_tap(const HitEvent &ev,
                                      int tab_count,
                                      int cur_slot,
                                      int *win_start_ptr,
                                      OnSelectFn &&on_select) {
  if (win_start_ptr != nullptr) {
    const HitOutcome wout = handle_mode_bar_window_tap(ev, tab_count, *win_start_ptr, []() {});
    if (wout != HitOutcome::Ignored) return wout;
  }
  if (ev.widget_id == WidgetId::MODE_BAR_SLOT) {
    if (tab_count > 0) {
      const int target_slot = std::clamp(static_cast<int>(ev.param), 0, tab_count - 1);
      if (target_slot != cur_slot) {
        if (win_start_ptr != nullptr) {
          const int vis_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
          latter_core::sync_mode_bar_window(*win_start_ptr, target_slot, tab_count, vis_cap);
        }
        on_select(target_slot);
        return HitOutcome::DirtyFull;
      }
    }
    return HitOutcome::NoRedraw;
  }
  return HitOutcome::Ignored;
}

template <typename CommitFn>
inline bool handle_mode_bar_scroll_swipe(int h_dir,
                                         int start_y,
                                         int tab_count,
                                         int *win_start_ptr,
                                         const UiTouchRuntime &rt,
                                         CommitFn &&commit_swipe) {
  if (h_dir == 0 || win_start_ptr == nullptr) return false;
  const auto &ly = layout();
  const int vis_cap = std::clamp(ly.dock_slot_count, 1, kMaxDockSlots);
  if (tab_count <= vis_cap || start_y < ly.mode_bar_zone_top()) return false;
  commit_swipe();
  latter_core::step_mode_bar_window_page(*win_start_ptr, h_dir, tab_count, vis_cap);
  rt.schedule_disp();
  return true;
}

inline HitOutcome handle_tile_grid_chevron_tap(const HitEvent &ev,
                                               int &cur_page_ref,
                                               int total_pages,
                                               latter_core::DeviceRuntimeState &rs) {
  if (ev.widget_id != WidgetId::PAGER_CHEVRON) {
    return HitOutcome::Ignored;
  }
  if (total_pages > 1) {
    const int cur_pg = std::clamp(cur_page_ref, 0, total_pages - 1);
    cur_page_ref = cur_pg;
    const int dir = (ev.part == WidgetPart::Increment || ev.param > 0) ? 1 : -1;
    const int target_pg = std::clamp(cur_pg + dir, 0, total_pages - 1);
    if (target_pg != cur_pg) {
      rs.nav.menu_scroll_active = true;
      rs.nav.menu_scroll_dir = (target_pg > cur_pg) ? 1 : -1;
      rs.nav.menu_scroll_target_page = target_pg;
      latter_core::latter_runtime().menu_scroll_transition(ev.now_ms);
    }
  }
  return HitOutcome::NoRedraw;
}

inline void stop_dictation_common_(latter_core::DeviceRuntimeState &rs,
                                   const UiTouchRuntime &rt) {
  (void)rs;
  latter_core::audio_arbitrator().cancel_echo_gate();
  latter_core::latter_runtime().va_op(latter_core::VaRuntimeOp::Abort);
  rt.apply_power_policy();
  latter_core::latter_runtime().sync_audio_hw(latter_core::kHwHintNone);
}

inline uint32_t now_or_hal_ms(uint32_t fallback_ms = 0U) noexcept {
  const uint32_t h = latter_core::hal_millis_now();
  return (h != 0U) ? h : fallback_ms;
}

inline latter_core::PrefKey brightness_pref_key_for_kind(
    latter_core::ActiveBrightnessTargetKind kind) noexcept {
  switch (kind) {
    case latter_core::ActiveBrightnessTargetKind::DAY:     return latter_core::PrefKey::DAY_BRIGHTNESS;
    case latter_core::ActiveBrightnessTargetKind::NIGHT:   return latter_core::PrefKey::NIGHT_BRIGHTNESS;
    case latter_core::ActiveBrightnessTargetKind::BEDTIME: return latter_core::PrefKey::BEDTIME_BRIGHTNESS;
    case latter_core::ActiveBrightnessTargetKind::MANUAL:
    default:                                               return latter_core::PrefKey::MANUAL_BRIGHTNESS;
  }
}

// Settings deep-link route -> System menu mode (DASHBOARD when the route has no dedicated menu).
inline int settings_route_mode(latter_core::RouteId route) noexcept {
  using latter_core::RouteId;
  static constexpr struct {
    RouteId route;
    int mode;
  } kSettingsRouteModes[] = {
      {RouteId::SETTINGS_DISPLAY,   SystemMenuMode::DISPLAY},
      {RouteId::SETTINGS_INTERFACE, SystemMenuMode::INTERFACE},
      {RouteId::SETTINGS_AUDIO,     SystemMenuMode::AUDIO},
      {RouteId::SETTINGS_POWER,     SystemMenuMode::POWER},
      {RouteId::SETTINGS_PRESENCE,  SystemMenuMode::PRESENCE},
      {RouteId::SETTINGS_SYSTEM,    SystemMenuMode::SYSTEM},
      {RouteId::SETTINGS_UPDATE,    SystemMenuMode::UPDATE},
      {RouteId::SETTINGS_INFO,      SystemMenuMode::SYSTEM_INFO},
  };
  for (const auto &entry : kSettingsRouteModes) {
    if (entry.route == route) return entry.mode;
  }
  return SystemMenuMode::DASHBOARD;
}

// Commits a brightness slider position to the active target (ambient override or brightness pref).
// Returns true when the commit entered a fresh ambient override (caller repaints the full frame).
bool commit_active_brightness_pct(latter_core::DeviceRuntimeState &rs,
                                  const latter_core::PersistedDevicePrefs &prefs,
                                  const UiTouchRuntime &rt, const HitRegion &sl, int tx);

// Locks the gesture to the colour wheel and previews the pick as the custom theme accent.
void apply_color_wheel_pick(latter_core::PersistedDevicePrefs &prefs, const UiTouchRuntime &rt,
                            float hue, float sat) noexcept;

// Targets the open light/entity inspector with one area action and dispatches it immediately.
void dispatch_light_insp_action(const char *action, int level, uint32_t now_ms);

void arm_remote_dpad_repeat_timeout() noexcept;

void step_quick_actions_volume(int dir,
                               const UiTouchRuntime &rt,
                               uint32_t now_ms,
                               bool from_render_frame = false);
inline void stop_remote_dictation_if_active(latter_core::DeviceRuntimeState &rs,
                                            const UiTouchRuntime &rt,
                                            uint32_t now_ms,
                                            const char *msg = "") {
  if (!latter_core::remote_dictation_active(rs)) return;
  latter_core::cancel_remote_dictation(msg, now_ms, rs);
  stop_dictation_common_(rs, rt);
}

// Remote helpers (page_remote.cpp)
int remote_key_for_widget(uint16_t wid) noexcept;
void send_remote_key(int key_idx, int target_slot, bool long_press = false,
                     uint32_t now_override_ms = 0U);
void step_remote_volume(int dir, int act_slot, const UiTouchRuntime &rt,
                        uint32_t now_ms, bool from_render_frame = false);

// Time & Calendar helpers (page_calendar.cpp)
inline void record_stopwatch_lap(latter_core::StopwatchRuntimeState &sw, uint32_t cur_ms) noexcept {
  sw.record_lap_elapsed(cur_ms);
}
inline void stop_calendar_dictation_if_active(latter_core::DeviceRuntimeState &rs,
                                              const UiTouchRuntime &rt,
                                              uint32_t now_ms,
                                              const char *msg = "") {
  if (!latter_core::cal_dictation_active(rs)) return;
  latter_core::cancel_calendar_dictation(msg, now_ms, rs);
  stop_dictation_common_(rs, rt);
}

// Area & Home Hub helpers (page_area_hub.cpp / page_home_hub.cpp)
void enter_home_hub_tab(int target_tab,
                        latter_core::DeviceRuntimeState &rs,
                        const UiTouchRuntime &rt,
                        uint32_t now_ms,
                        bool already_left = false);
inline void stop_broadcast_dictation_if_active(latter_core::DeviceRuntimeState &rs,
                                               const UiTouchRuntime &rt,
                                               uint32_t now_ms,
                                               const char *msg = "") {
  if (!latter_core::broadcast_dictation_active(rs)) return;
  latter_core::cancel_broadcast_dictation(msg, now_ms, rs);
  stop_dictation_common_(rs, rt);
}

// Music helpers (page_music.cpp)
void reset_music_loading_slots(latter_core::DeviceRuntimeState &rs, const char *msg);
void reset_music_to_now_playing(latter_core::DeviceRuntimeState &rs,
                                uint32_t now_ms,
                                bool show_hud = true);
std::string resolve_music_speaker_entity(const latter_core::DeviceRuntimeState &rs);
void step_music_volume(int dir, const UiTouchRuntime &rt,
                       uint32_t now_ms, bool from_render_frame = false);

// Cameras helpers (page_cameras.cpp)
void leave_home_hub_cameras_if_active(latter_core::DeviceRuntimeState &rs,
                                      const UiTouchRuntime &rt,
                                      uint32_t now_ms);
void enter_cameras_app(int target_tab,
                       std::string_view focus_entity,
                       bool start_listen,
                       latter_core::DeviceRuntimeState &rs,
                       const UiTouchRuntime &rt,
                       uint32_t now_ms,
                       bool already_left = false);

// Shared IApp swipe/pager & browse fetch helpers (used by page_*.cpp on_swipe / on_hit)
inline void commit_swipe_gesture(uint32_t now_ms) noexcept {
  auto &gest = touch_gesture();
  gest.swipe_committed = true;
  gest.tap_cancelled = true;
  gest.last_swipe_ms = now_ms;
}

inline int step_v_pager_swipe(int cur, int lo, int hi, int v_dir, bool wrap,
                              int page_id, uint32_t now_ms, bool &changed) noexcept {
  commit_swipe_gesture(now_ms);
  return step_pager_index(cur, lo, hi, v_dir, wrap, GestureAxisLock::Vertical, page_id, now_ms, changed);
}

inline int step_h_pager_swipe(int cur, int lo, int hi, int h_dir, bool wrap,
                              int page_id, uint32_t now_ms, bool &changed) noexcept {
  commit_swipe_gesture(now_ms);
  return step_pager_index(cur, lo, hi, h_dir, wrap, GestureAxisLock::Horizontal, page_id, now_ms, changed);
}

inline bool step_anim_pager_swipe(GestureAxisLock axis, int cur, int lo, int hi,
                                  int dir, int page_id, uint32_t now_ms,
                                  const UiTouchRuntime &rt) {
  commit_swipe_gesture(now_ms);
  bool changed = false;
  const int target_pg = step_pager_index(cur, lo, hi, dir, false, axis, page_id, now_ms, changed);
  auto &rs = latter_core::runtime_state();
  if (changed) {
    rs.nav.menu_scroll_active = true;
    rs.nav.menu_scroll_dir = (target_pg > cur) ? 1 : -1;
    rs.nav.menu_scroll_target_page = target_pg;
    latter_core::latter_runtime().menu_scroll_transition(now_ms);
  } else {
    rt.schedule_disp();
  }
  return true;
}

inline constexpr uint32_t kTimeoutRemoteDpadRepeatId = 0x4C410007U;

inline latter_core::BrowseSlotItem *find_area_entity_slot_by_id(
    latter_core::DeviceRuntimeState &rs, std::string_view entity_id) {
  if (entity_id.empty()) return nullptr;
  latter_core::BrowseSlotItem *slots = rs.area_entity_slots();
  for (size_t i = 0; i < latter_core::DeviceRuntimeState::kCardSlotsPerPage; ++i) {
    if (slots[i].id == entity_id) return &slots[i];
  }
  return nullptr;
}

int fetch_music_browse_for_current_view(const latter_core::DeviceRuntimeState &rs, uint32_t now_ms);
void fetch_area_entities_browse();
void fetch_area_list_browse();

}  // namespace latter_ui::touch_detail
