#pragma once

// ==============================================================================
// Latter Touch Dispatch Internal Cross-TU Declarations
// (components/latter_ui/touch_dispatch_internal.h)
// Component-local internal header; NOT part of staged include/ public API.
// ==============================================================================

#include "ui_touch_engine.h"
#include "audio_router.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace latter_ui::touch_detail {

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

template <typename CommitFn, typename OnSelectFn>
inline bool handle_mode_bar_h_swipe(int h_dir,
                                    int start_y,
                                    int tab_count,
                                    int cur_slot,
                                    int *win_start_ptr,
                                    const UiTouchRuntime &rt,
                                    CommitFn &&commit_swipe,
                                    OnSelectFn &&on_select) {
  if (h_dir == 0) return false;
  commit_swipe();
  const auto &ly = layout();
  const int vis_cap = std::clamp(ly.dock_slot_count, 1, kMaxDockSlots);
  if (win_start_ptr != nullptr && tab_count > vis_cap && start_y >= ly.mode_bar_zone_top()) {
    latter_core::step_mode_bar_window_page(*win_start_ptr, h_dir, tab_count, vis_cap);
    rt.schedule_disp();
    return true;
  }
  if (tab_count > 1) {
    const int next_slot = step_wrap(std::clamp(cur_slot, 0, tab_count - 1), h_dir, tab_count);
    if (win_start_ptr != nullptr) {
      latter_core::sync_mode_bar_window(*win_start_ptr, next_slot, tab_count, vis_cap);
    }
    on_select(next_slot);
  }
  return true;
}

inline bool handle_tile_grid_chevron_tap(uint16_t wid,
                                         const HitRegion *hit,
                                         uint32_t now_ms,
                                         int page_id,
                                         int &cur_page_ref,
                                         int total_pages,
                                         latter_core::DeviceRuntimeState &rs,
                                         const UiTouchRuntime &rt) {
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
      rt.cmd(UiHostCmd::MENU_SCROLL_TRANSITION);
    }
  }
  return true;
}

inline void stop_dictation_common_(latter_core::DeviceRuntimeState &rs,
                                   const UiTouchRuntime &rt) {
  latter_core::audio_arbitrator().cancel_echo_gate();
  rs.voice.intercom_turn = false;
  rt.cmd(UiHostCmd::ABORT_VOICE_ASSISTANT);
  rt.apply_power_policy();
  rt.cmd(UiHostCmd::SYNC_AUDIO_HW_STATE);
}

// System & Tools helpers (touch_dispatch_system_tools.cpp)
enum class RemModeSlot : uint8_t {
  BACK = 0,
  HOME = 1,
  MENU = 2,
  DEVICES = 3,
  VOLUME = 4,
  MIC = 5,
};

inline constexpr RemModeSlot map_remote_mode_bar_slot(int global_idx, int dock_slot_count) noexcept {
  if (global_idx == 5) return RemModeSlot::MIC;
  if (dock_slot_count >= 5) {
    switch (global_idx) {
      case 0: return RemModeSlot::BACK;
      case 1: return RemModeSlot::HOME;
      case 2: return RemModeSlot::MENU;
      case 3: return RemModeSlot::DEVICES;
      case 4:
      default: return RemModeSlot::VOLUME;
    }
  }
  switch (global_idx) {
    case 0: return RemModeSlot::BACK;
    case 1: return RemModeSlot::HOME;
    case 2: return RemModeSlot::DEVICES;
    case 3: return RemModeSlot::VOLUME;
    case 4:
    default: return RemModeSlot::MENU;
  }
}

int step_brightness_tap_10pct(int cur_pct) noexcept;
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

}  // namespace latter_ui::touch_detail
