#pragma once

// ==============================================================================
// Latter Touch Dispatch Internal Cross-TU Declarations
// (components/latter_ui/touch_dispatch_internal.h)
// Component-local internal header; NOT part of staged include/ public API.
// ==============================================================================

#include "ui_touch_engine.h"
#include "ui_touch_recognizer.h"
#include "audio_router.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace latter_ui::touch_detail {

inline bool is_thumb_roll_eligible_button(const latter_core::DeviceRuntimeState &rs,
                                          const HitRegion *h) noexcept {
  if (h == nullptr || h->widget_id == WidgetId::NONE) return false;
  if ((h->flags & (kHitHorizSlider | kHitVertSlider)) != 0U) return false;
  switch (h->widget_id) {
    case WidgetId::VA_CANCEL_BTN:
    case WidgetId::MUSIC_ART_TAP:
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

inline void snap_mode_bar_entry(int win_start, int active_idx) noexcept {
  mode_bar_anim().snap(win_start, active_idx);
}

template <typename OnWinStepFn>
inline bool handle_mode_bar_window_tap(uint16_t wid,
                                       const HitRegion *hit,
                                       uint32_t now_ms,
                                       int page_id,
                                       int tab_count,
                                       int &win_start,
                                       const UiTouchRuntime &rt,
                                       OnWinStepFn &&on_win_step) {
  if (wid != WidgetId::MODE_BAR_LEFT && wid != WidgetId::MODE_BAR_RIGHT) {
    return false;
  }
  const uint32_t tkey = make_tap_target_key(page_id, wid, (hit != nullptr) ? hit->param : 0);
  if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
    const int vis_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
    if (latter_core::step_mode_bar_window_page(
            win_start, (wid == WidgetId::MODE_BAR_RIGHT) ? 1 : -1, tab_count, vis_cap)) {
      on_win_step();
      rt.schedule_disp();
    }
  }
  return true;
}

template <typename OnSelectFn>
inline bool handle_mode_bar_tap(uint16_t wid,
                                const HitRegion *hit,
                                uint32_t now_ms,
                                int page_id,
                                int tab_count,
                                int cur_slot,
                                int *win_start_ptr,
                                const UiTouchRuntime &rt,
                                OnSelectFn &&on_select) {
  if (win_start_ptr != nullptr &&
      handle_mode_bar_window_tap(wid, hit, now_ms, page_id, tab_count, *win_start_ptr, rt, []() {})) {
    return true;
  }
  if (wid >= WidgetId::MODE_BAR_SLOT_BASE &&
      wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots) {
    const uint32_t tkey = make_tap_target_key(page_id, wid, (hit != nullptr) ? hit->param : 0);
    if (tab_count > 0 && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      const int target_slot = std::clamp((hit != nullptr) ? static_cast<int>(hit->param) : 0, 0, tab_count - 1);
      if (target_slot != cur_slot) {
        if (win_start_ptr != nullptr) {
          const int vis_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
          latter_core::sync_mode_bar_window(*win_start_ptr, target_slot, tab_count, vis_cap);
        }
        on_select(target_slot);
      }
    }
    return true;
  }
  return false;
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

inline bool handle_tile_grid_chevron_tap(uint16_t wid,
                                         const HitRegion *hit,
                                         uint32_t now_ms,
                                         int page_id,
                                         int &cur_page_ref,
                                         int total_pages,
                                         latter_core::DeviceRuntimeState &rs,
                                         const UiTouchRuntime &) {
  if (wid != WidgetId::CHEVRON_LEFT && wid != WidgetId::CHEVRON_RIGHT) {
    return false;
  }
  const uint32_t tkey = make_tap_target_key(page_id, wid, (hit != nullptr) ? hit->param : 0);
  if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey) && total_pages > 1) {
    const int cur_pg = std::clamp(cur_page_ref, 0, total_pages - 1);
    cur_page_ref = cur_pg;
    const int target_pg =
        std::clamp(cur_pg + ((wid == WidgetId::CHEVRON_RIGHT) ? 1 : -1), 0, total_pages - 1);
    if (target_pg != cur_pg) {
      rs.nav.menu_scroll_active = true;
      rs.nav.menu_scroll_dir = (target_pg > cur_pg) ? 1 : -1;
      rs.nav.menu_scroll_target_page = target_pg;
      latter_core::latter_runtime().menu_scroll_transition(now_ms);
    }
  }
  return true;
}

inline void stop_dictation_common_(latter_core::DeviceRuntimeState &rs,
                                   const UiTouchRuntime &rt) {
  (void)rs;
  latter_core::audio_arbitrator().cancel_echo_gate();
  latter_core::latter_runtime().abort_va();
  rt.apply_power_policy();
  latter_core::latter_runtime().sync_audio_hw(latter_core::kHwHintNone);
}

// System & Tools helpers (touch_dispatch_system_tools.cpp)
// Unified non-scrolling 3/4-slot Remote mode bar (D-117):
//   With Mic:    0: Back | 1: Home | 2: Mic | 3: Volume (bottom-right)
//   Without Mic: 0: Back | 1: Home | 2: Volume (bottom-right)
// Devices (Power, Menu, switcher) opens exclusively from bottom REMOTE_SLOT_PILL.
enum class RemModeSlot : uint8_t {
  BACK = 0,
  HOME = 1,
  MIC = 2,
  VOLUME = 3,
};

inline constexpr RemModeSlot map_remote_mode_bar_slot(int global_idx, bool has_mic) noexcept {
  if (global_idx <= 0) return RemModeSlot::BACK;
  if (global_idx == 1) return RemModeSlot::HOME;
  if (has_mic && global_idx == 2) return RemModeSlot::MIC;
  return RemModeSlot::VOLUME;
}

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

// Time & Calendar helpers (touch_dispatch_time_cal.cpp)
void record_stopwatch_lap(latter_core::StopwatchRuntimeState &sw, uint32_t cur_ms) noexcept;
void ensure_calendar_window_for_ymd(int32_t anchor_ymd,
                                    const latter_core::PersistedDevicePrefs &prefs,
                                    bool force = false);
bool step_calendar_period(latter_core::DeviceRuntimeState &rs,
                          const latter_core::PersistedDevicePrefs &prefs,
                          int32_t today_ymd,
                          int dir,
                          bool include_overview);
inline void stop_calendar_dictation_if_active(latter_core::DeviceRuntimeState &rs,
                                              const UiTouchRuntime &rt,
                                              uint32_t now_ms,
                                              const char *msg = "") {
  if (!latter_core::cal_dictation_active(rs)) return;
  latter_core::cancel_calendar_dictation(msg, now_ms, rs);
  stop_dictation_common_(rs, rt);
}

// Home & Area helpers (touch_dispatch_home_area.cpp)
void do_select_active_area_latter();
inline void stop_broadcast_dictation_if_active(latter_core::DeviceRuntimeState &rs,
                                               const UiTouchRuntime &rt,
                                               uint32_t now_ms,
                                               const char *msg = "") {
  if (!latter_core::broadcast_dictation_active(rs)) return;
  latter_core::cancel_broadcast_dictation(msg, now_ms, rs);
  stop_dictation_common_(rs, rt);
}

// Music helpers (touch_dispatch_music.cpp)
void reset_music_loading_slots(latter_core::DeviceRuntimeState &rs, const char *msg);
void resolve_music_track_strings(const latter_core::DeviceRuntimeState &rs,
                                 const UiTouchRuntime &rt,
                                 std::string &out_title,
                                 std::string &out_artist,
                                 std::string &out_album,
                                 bool &out_speech);
void reset_music_to_now_playing(latter_core::DeviceRuntimeState &rs,
                                uint32_t now_ms,
                                bool show_hud = true);

// Cameras & Games helpers (touch_dispatch_cameras_games.cpp)
void leave_home_hub_cameras_if_active(latter_core::DeviceRuntimeState &rs,
                                      const UiTouchRuntime &rt,
                                      uint32_t now_ms);
void enter_cameras_app(int target_tab,
                       std::string_view focus_entity,
                       bool start_listen,
                       latter_core::DeviceRuntimeState &rs,
                       const UiTouchRuntime &rt,
                       uint32_t now_ms);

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

inline bool step_anim_v_pager_swipe(int cur, int lo, int hi, int v_dir, int page_id,
                                    uint32_t now_ms, const UiTouchRuntime &rt) {
  bool changed = false;
  const int target_pg = step_v_pager_swipe(cur, lo, hi, v_dir, false, page_id, now_ms, changed);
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

inline int step_h_pager_swipe(int cur, int lo, int hi, int h_dir, bool wrap,
                              int page_id, uint32_t now_ms, bool &changed) noexcept {
  commit_swipe_gesture(now_ms);
  return step_pager_index(cur, lo, hi, h_dir, wrap, GestureAxisLock::Horizontal, page_id, now_ms, changed);
}

inline bool step_anim_h_pager_swipe(int cur, int lo, int hi, int h_dir, int page_id,
                                    uint32_t now_ms, const UiTouchRuntime &rt) {
  bool changed = false;
  const int target_pg = step_h_pager_swipe(cur, lo, hi, h_dir, false, page_id, now_ms, changed);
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

inline int32_t resolve_touch_today_ymd(const UiTouchRuntime &rt) noexcept {
  if (rt.time_valid && rt.time_year >= 2020) {
    return latter_core::make_ymd(rt.time_year, rt.time_month, rt.time_day);
  }
  return 20260101;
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
