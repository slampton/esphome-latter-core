#pragma once

// ==============================================================================
// Latter Core UI Layout, Geometry, Navigation Predicates & Dock Engine (ui_layout.h)
// Pure C++20 UI header — zero ESPHome or HAL includes.
// ==============================================================================

#include "state/device_runtime_state.h"
#include "ui_app_module.h"
#include "ui_gfx.h"
#include "ui_hit_table.h"
#include "ui_touch_recognizer.h"
#include "ui_types.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace latter_ui {

inline int menu_scroll_shift(int span_px, uint32_t now_ms) {
  const uint32_t start = latter_core::menu_scroll_start_ms();
  const uint32_t elapsed = (now_ms >= start) ? (now_ms - start) : 0U;
  return menu_scroll_shift_elapsed(span_px, elapsed);
}

struct ContentBand {
  int top{64};
  int bot{340};
  int h{276};
  int cy{202};
  constexpr int height() const noexcept { return h; }
  constexpr int mid_y() const noexcept { return cy; }
};

// 2-pane Master/Detail layout solver for Expanded (>= 800 dp) tablets (1024x600 & 1280x800).
// Gracefully collapses to a single centered max_content_w(460) column on Compact/Regular/Round panels.
struct ExpandedSplitLayout {
  bool split_active{false};
  int master_x0{0};
  int master_w{0};
  int master_cx{0};
  int detail_x0{0};
  int detail_w{0};
  int detail_cx{0};
  int content_top{0};
  int content_bot{0};
  int content_h{0};
  int gutter_px{0};
};

inline constexpr ExpandedSplitLayout compute_expanded_split_layout(
    const UiDisplaySpec &spec, int content_top, int content_bot,
    int master_ratio_pct = 38, int edge_inset_dp = 20, int gutter_dp = 18) noexcept {
  const SafeFrame sf = SafeFrame::for_spec(spec);
  const int s = sf.scale_milli;
  const int eff_h = (content_bot > content_top + 40) ? (content_bot - content_top) : 40;
  const int eff_bot = content_top + eff_h;
  const int cy_band = content_top + eff_h / 2;
  const int inset_px = dp_px_for(edge_inset_dp, s);
  const int total_span = sf.band_safe_span(cy_band, eff_h, inset_px);
  const int left_x = spec.w / 2 - total_span / 2;
  if (sf.size_class != SizeClass::Expanded || spec.is_round || sf.w_dp < 800) {
    const int single_w = std::min(total_span, sf.max_content_w(460));
    const int single_x0 = spec.w / 2 - single_w / 2;
    return ExpandedSplitLayout{
        false,
        single_x0, single_w, spec.w / 2,
        single_x0, single_w, spec.w / 2,
        content_top, eff_bot, eff_h, 0};
  }
  const int gutter = std::max(12, dp_px_for(gutter_dp, s));
  const int avail_w = std::max(160, total_span - gutter);
  const int clamped_pct = safe_clamp(master_ratio_pct, 28, 50);
  const int min_master = dp_px_for(240, s);
  const int max_master = std::min(dp_px_for(460, s), avail_w - dp_px_for(280, s));
  const int master_w = (max_master >= min_master)
                           ? safe_clamp((avail_w * clamped_pct + 50) / 100, min_master, max_master)
                           : ((avail_w * clamped_pct + 50) / 100);
  const int detail_w = std::max(80, avail_w - master_w);
  const int master_x0 = left_x;
  const int detail_x0 = master_x0 + master_w + gutter;
  return ExpandedSplitLayout{
      true,
      master_x0, master_w, master_x0 + master_w / 2,
      detail_x0, detail_w, detail_x0 + detail_w / 2,
      content_top, eff_bot, eff_h, gutter};
}

// ==============================================================================
// 1. Unified Adaptive Panel Geometry (delegates to pure-C++20 compute_panel_layout)
// ==============================================================================
struct UiLayout {
  UiDisplaySpec spec = current_display_spec();
  SafeFrame frame = SafeFrame::for_spec(spec);
  PanelLayoutMetrics base = compute_panel_layout(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0,
      LATTER_PANEL_PPI, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT,
      LATTER_IS_STATIONARY != 0, LATTER_HAS_BATTERY != 0);
  HomeActivityMetrics home_act = compute_home_activity_metrics(
      spec, base.home_weather_y, base.dock_y - base.dock_r, kAutoFonts.small, kAutoFonts.home_weather);

  static constexpr int mm_to_px(float mm, int ppi = LATTER_PANEL_PPI) {
    return mm_to_px_for(mm, ppi);
  }
  constexpr int min_hit_px() const {
    return std::max(dp_px(36), mm_to_px(kHitFloorPrimaryMm));
  }
  constexpr int min_row_hit_px() const {
    return min_row_hit_px_for(LATTER_PANEL_PPI);
  }
  constexpr int safe_span(int y, int inset = 12) const {
    return frame.safe_span(y, inset);
  }
  constexpr int band_safe_span(int cy_band, int band_h, int inset = 12) const {
    return frame.band_safe_span(cy_band, band_h, inset);
  }
  constexpr int max_content_w(int max_dp = 460) const {
    return frame.max_content_w(max_dp);
  }

  int w = base.w;
  int h = base.h;
  int cx = base.cx;
  int cy = base.cy;
  bool is_round = base.is_round;
  SizeClass size_class = base.size_class;

  int hdr_y = base.hdr_y;
  int sub_hdr_y = base.sub_hdr_y;
  int back_y = base.back_y;
  int home_bar_y = base.home_bar_y;
  int dock_y = base.dock_y;
  int app_dock_y = base.app_dock_y;
  int dock_pips_y = base.dock_pips_y;
  int app_dock_pips_y = base.app_dock_pips_y;
  int dock_r = base.dock_r;
  int dock_stride = base.dock_stride;
  int dock_slot_count = base.dock_slot_count;

  int celestial_x = base.celestial_x;
  int celestial_y = base.celestial_y;
  int celestial_r = base.celestial_r;
  int celestial_inner_r = base.celestial_inner_r;
  int lunar_r = base.lunar_r;
  int celestial_hit_r = base.celestial_hit_r;
  int celestial_star_excl_r = base.celestial_star_excl_r;
  int battery_cx = base.battery_cx;
  int battery_right_x = base.battery_right_x;
  int battery_y = base.battery_y;

  int list_card_w = base.list_card_w;
  int list_card_left = base.list_card_left;
  int list_rows = base.list_rows;
  int peer_list_rows = base.peer_list_rows;
  int queue_list_rows = base.queue_list_rows;
  int list_h = base.list_h;
  int list_stride = base.list_stride;
  int peer_list_stride = base.peer_list_stride;
  int list_top_cy = base.list_top_cy;
  int peer_list_top_cy = base.peer_list_top_cy;
  constexpr int list_row_y(int idx) const { return base.list_row_y(idx); }
  constexpr int peer_list_row_y(int idx) const { return base.peer_list_row_y(idx); }

  int slot5_stride = base.slot5_stride;
  int slot5_h = base.slot5_h;
  int slot5_cy = base.slot5_cy;
  constexpr int slot5_y(int idx_0_to_4) const { return base.slot5_y(idx_0_to_4); }

  int home_date_y = base.home_date_y;
  int home_clock_y = base.home_clock_y;
  int home_weather_y = base.home_weather_y;
  constexpr bool home_activity_two_line() const { return home_act.max_rows >= 2; }
  constexpr int home_activity_max_rows() const { return home_act.max_rows; }
  constexpr int home_activity_w() const { return home_act.card_w; }
  constexpr int home_activity_pitch() const { return home_act.pitch; }
  constexpr int home_activity_h_for_rows(int rows) const {
    return (rows >= 2 && home_act.max_rows >= 2) ? home_act.row2_h : home_act.row1_h;
  }
  constexpr int home_activity_h() const { return home_activity_h_for_rows(home_activity_max_rows()); }
  constexpr int home_activity_dock_gap() const { return home_act.dock_gap; }
  constexpr int home_activity_bottom() const { return dock_y - dock_r - home_activity_dock_gap(); }
  constexpr int home_activity_cy_for_h(int weather_h, int card_h) const {
    return is_round ? ((home_weather_y + weather_h / 2) + (dock_y - dock_r)) / 2
                    : (home_activity_bottom() - card_h / 2);
  }
  constexpr int home_activity_cy_for_rows(int weather_h, int rows) const {
    return home_activity_cy_for_h(weather_h, home_activity_h_for_rows(rows));
  }
  constexpr int home_activity_cy(int weather_h) const {
    return home_activity_cy_for_rows(weather_h, home_activity_max_rows());
  }
  constexpr bool home_activity_has_drop(int front_count) const {
    return front_count > home_activity_max_rows();
  }

  constexpr int light_slider_card_w() const {
    return std::min(max_content_w(380), frame.safe_span(cy, dp_px(12)));
  }

  constexpr int sys_color_swatch_x() const { return cx + (list_card_w / 2) - dp_px(34); }
  constexpr int sys_info_x() const {
    return is_round ? (cx - list_card_w / 2) : std::max(dp_px(20), frame.x_inset(cy, dp_px(18)));
  }

  constexpr int drag_start() const { return KinematicMetrics::for_ppi(LATTER_PANEL_PPI).slider_start_px; }
  constexpr int flick_min() const { return KinematicMetrics::for_ppi(LATTER_PANEL_PPI).swipe_flick_px; }
  constexpr int tap_max() const { return KinematicMetrics::for_ppi(LATTER_PANEL_PPI).tap_slop_px; }
  constexpr int axis_lock() const { return KinematicMetrics::for_ppi(LATTER_PANEL_PPI).axis_lock_px; }
  constexpr int swipe_min() const { return KinematicMetrics::for_ppi(LATTER_PANEL_PPI).swipe_live_px; }
  constexpr int top_edge_zone_y() const {
    return compute_top_edge_zone_y(w, h, is_round, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI, LATTER_CORNER_R);
  }
  constexpr int home_zone_y() const {
    if (is_round) return (h * 884) / 1000;
    const int zone_h = std::max(mm_to_px(5.2f), dp_px(52));
    return std::max(app_dock_y + dp_px(4), h - zone_h);
  }
  constexpr int chin_guard_y() const { return is_round ? ((h * 884) / 1000) : (h - mm_to_px(2.7f)); }
  constexpr int mode_bar_zone_top() const { return app_dock_y - dock_r - dp_px(14); }
  constexpr int dock_hit_r() const { return base.dock_hit_r; }

  constexpr ContentBand content_band(bool has_mode_bar, bool has_sub_hdr = false,
                                     bool has_back_btn = false) const {
    const int top = has_sub_hdr ? (sub_hdr_y + dp_px(14)) : (hdr_y + dp_px(22));
    int bot = home_bar_y - dp_px(14);
    if (has_mode_bar) {
      bot = mode_bar_zone_top() - dp_px(6);
    } else if (has_back_btn) {
      bot = back_y - dp_px(22);
    }
    const int avail = (bot > top + 40) ? (bot - top) : 40;
    return ContentBand{top, top + avail, avail, top + avail / 2};
  }

  constexpr ExpandedSplitLayout expanded_split(bool has_mode_bar, bool has_sub_hdr = false,
                                               bool has_back_btn = false,
                                               int master_ratio_pct = 38) const noexcept {
    const ContentBand cb = content_band(has_mode_bar, has_sub_hdr, has_back_btn);
    return compute_expanded_split_layout(spec, cb.top, cb.bot, master_ratio_pct);
  }

  // Symmetric safe band for full-screen takeovers and modals (no Home pill or mode bar):
  // mirrors top bezel/header clearance symmetrically at the bottom so centered stacks
  // sit on SCREEN_CY (and pair cleanly with kVStackOpticalTopPct) instead of sagging low.
  constexpr ContentBand takeover_band(bool has_header = true) const {
    const int top = has_header
                        ? (hdr_y + dp_px(22))
                        : dp_px(is_round ? 26 : 22);
    const int sym_bot = h - top;
    const int avail = (sym_bot > top + 40) ? (sym_bot - top) : 40;
    return ContentBand{top, top + avail, avail, top + avail / 2};
  }

  constexpr bool cal_wide_layout() const {
    return (frame.w_dp >= 500) && !is_round && (spec.corner_r <= dp_px(32));
  }
  constexpr int cal_sub_y() const { return sub_hdr_y + dp_px(is_round ? 8 : 10); }
  constexpr int cal_nav_btn_r() const { return dp_px(size_class == SizeClass::Compact ? 15 : 17); }
  constexpr int cal_events_per_page_for_avail(int avail_h) const {
    const int gap = dp_px(6);
    const int pref_h = std::max(dp_px(62), min_row_hit_px() + dp_px(4));
    return safe_clamp((avail_h + gap) / (pref_h + gap), 1, 5);
  }
  constexpr int cal_events_per_page(bool with_week_strip = false) const {
    const int strip_extra = with_week_strip
        ? (std::max(dp_px(48), min_row_hit_px()) + dp_px(8))
        : 0;
    const int content_top = cal_sub_y() + cal_nav_btn_r() + dp_px(10) + strip_extra;
    const int content_bot = mode_bar_zone_top() - dp_px(8);
    return cal_events_per_page_for_avail(std::max(dp_px(80), content_bot - content_top));
  }
};

inline constexpr UiLayout layout() {
  return UiLayout{};
}

inline bool &home_activity_card_shown() {
  static bool shown = false;
  return shown;
}

inline int &home_activity_rendered_rows() {
  static int rows = 0;
  return rows;
}

inline int &home_weather_text_h() {
  static int h = kAutoFonts.date;
  return h;
}

inline bool is_on_anchor_root(const latter_core::DeviceRuntimeState &rt = latter_core::runtime_state(),
                              const latter_core::PersistedDevicePrefs &p = latter_core::persisted_prefs()) {
  const int anchor = latter_core::resolve_anchor_dock_app(p);
  if (rt.nav.gui_page != anchor || !is_valid_page_id(anchor)) return false;
  return app_module(anchor).is_at_root(rt, p);
}

// Single go-home predicate shared by compositor and TouchGestureEngine ([HOME PREDICATE]).
inline bool can_go_home(const latter_core::DeviceRuntimeState &rt = latter_core::runtime_state(),
                        const latter_core::PersistedDevicePrefs &p = latter_core::persisted_prefs(),
                        bool extra_alert_ringing = false) {
  if (rt.nav.gui_page == latter_core::PageId::HOME ||
      rt.nav.gui_page == latter_core::PageId::CLOCK ||
      extra_alert_ringing || rt.alarms.ringing || rt.timers.ringing ||
      rt.alarms.find_my_active || latter_core::intercom_call_takeover_active()) {
    return false;
  }
  if (rt.nav.shortcut_confirm.open || rt.nav.quick_actions_open) return false;
  if (!is_valid_page_id(rt.nav.gui_page)) return false;
  if (!app_module(rt.nav.gui_page).is_at_root(rt, p)) return false;
  if (!p.home_screen_enabled && is_on_anchor_root(rt, p)) return false;
  return true;
}

// Effective bottom-edge swipe-up start threshold for returning Home (D-122):
// Full-canvas HUD-hidden Music Lyrics scrolls vertically down to home_zone_y();
// every other root screen has zero competing vertical swipe in the bottom mode-bar band,
// so accepting upward home swipes starting at or below mode_bar_zone_top() absorbs both
// natural thumb starts on the mode bar and 15-50 ms first-sample drift during busy frames.
inline int home_swipe_start_y(const latter_core::DeviceRuntimeState &rt = latter_core::runtime_state(),
                              const UiLayout &ly = layout()) noexcept {
  if (rt.nav.gui_page == latter_core::PageId::MUSIC &&
      rt.music.view == latter_core::MusicView::LYRICS &&
      rt.music.drilldown == latter_core::MusicDrilldown::NONE &&
      rt.music.takeover == latter_core::MusicTakeover::NONE &&
      !rt.music.hud_active) {
    return ly.home_zone_y();
  }
  return std::min(ly.home_zone_y(), ly.mode_bar_zone_top());
}

inline bool music_art_only(int gui_page, bool overlay_always_visible, bool hud_active) {
  const auto &m = latter_core::runtime_state().music;
  if (gui_page != latter_core::PageId::MUSIC ||
      m.drilldown != latter_core::MusicDrilldown::NONE ||
      m.takeover != latter_core::MusicTakeover::NONE ||
      hud_active) {
    return false;
  }
  if (m.view == latter_core::MusicView::NOW_PLAYING) return !overlay_always_visible;
  return m.view == latter_core::MusicView::LYRICS;
}

inline int get_home_dock_start_index(int total_count, int page) {
  const int vis_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
  if (total_count <= vis_cap || page <= 0) return 0;
  const int total_pages = (total_count + vis_cap - 1) / vis_cap;
  const int eff_page = (page >= total_pages) ? (total_pages - 1) : page;
  int raw_start = eff_page * vis_cap;
  if (raw_start + vis_cap > total_count) {
    raw_start = total_count - vis_cap;
  }
  return std::max(0, raw_start);
}

inline void get_home_dock_window_xs(int total_count, int page, int out_xs[kMaxDockSlots]) {
  if (total_count <= 0) return;
  const int vis_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
  const int start_idx = get_home_dock_start_index(total_count, page);
  const int vis_count = std::min(vis_cap, total_count - start_idx);
  compute_mode_bar_slot_xs(vis_count, SCREEN_W, LATTER_ROUND_DISPLAY != 0, out_xs);
}

inline void get_mode_bar_window_xs(int total_count, int win_start, int cx, int out_xs[kMaxDockSlots],
                                   bool &out_has_left_arrow, bool &out_has_right_arrow) {
  (void)cx;
  out_has_left_arrow = false;
  out_has_right_arrow = false;
  if (total_count <= 0) return;
  const int vis_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
  const int start_idx = latter_core::get_mode_bar_start_index(total_count, win_start, vis_cap);
  const int vis_count = std::min(vis_cap, total_count - start_idx);
  compute_mode_bar_slot_xs(vis_count, SCREEN_W, LATTER_ROUND_DISPLAY != 0, out_xs);
  out_has_left_arrow  = (start_idx > 0);
  out_has_right_arrow = (start_idx + vis_cap < total_count);
}

struct DockSlideAnimator {
  float cur_start = 0.0f;
  float from_start = 0.0f;
  int target_start = -1;
  uint32_t win_start_ms = 0;
  bool win_animating = false;

  float cur_active = 0.0f;
  float from_active = 0.0f;
  int target_active = -1;
  uint32_t act_start_ms = 0;
  bool act_animating = false;

  int last_gui_page = -1;

  void reset() {
    target_start = -1;
    target_active = -1;
    win_animating = false;
    act_animating = false;
    last_gui_page = -1;
  }

  void sync_page(int gui_page, int win_start = 0, int active_idx = -2) noexcept {
    if (gui_page >= 0 && last_gui_page != gui_page) {
      last_gui_page = gui_page;
      snap(win_start, active_idx);
    }
  }

  void snap(int win_start = 0, int active_idx = -2) noexcept {
    target_start = win_start;
    from_start = static_cast<float>(win_start);
    cur_start = from_start;
    win_animating = false;
    const int eff_active = (active_idx == -2) ? win_start : ((active_idx < 0) ? -1 : active_idx);
    target_active = eff_active;
    from_active = static_cast<float>(eff_active);
    cur_active = from_active;
    act_animating = false;
  }

  float step_window(int new_start, uint32_t now_ms) {
    if (target_start < 0 || std::abs(new_start - target_start) > 9) {
      target_start = new_start;
      from_start = static_cast<float>(new_start);
      cur_start = from_start;
      win_animating = false;
      return cur_start;
    }
    if (new_start != target_start) {
      from_start = cur_start;
      target_start = new_start;
      win_start_ms = now_ms;
      win_animating = true;
    }
    if (win_animating) {
      const uint32_t dt = now_ms - win_start_ms;
      if (dt >= kMotionMs) {
        cur_start = static_cast<float>(target_start);
        win_animating = false;
      } else {
        const float e = ease_out_cubic(static_cast<float>(dt) / static_cast<float>(kMotionMs));
        cur_start = from_start + (static_cast<float>(target_start) - from_start) * e;
      }
    } else {
      cur_start = static_cast<float>(target_start);
    }
    return cur_start;
  }

  float step_active(int new_active, uint32_t now_ms) {
    if (new_active < 0) {
      target_active = -1;
      from_active = -1.0f;
      cur_active = -1.0f;
      act_animating = false;
      return cur_active;
    }
    if (target_active < 0 || std::abs(new_active - target_active) > 9) {
      target_active = new_active;
      from_active = static_cast<float>(new_active);
      cur_active = from_active;
      act_animating = false;
      return cur_active;
    }
    if (new_active != target_active) {
      from_active = cur_active;
      target_active = new_active;
      act_start_ms = now_ms;
      act_animating = true;
    }
    if (act_animating) {
      const uint32_t dt = now_ms - act_start_ms;
      if (dt >= kMotionMs) {
        cur_active = static_cast<float>(target_active);
        act_animating = false;
      } else {
        const float e = ease_out_cubic(static_cast<float>(dt) / static_cast<float>(kMotionMs));
        cur_active = from_active + (static_cast<float>(target_active) - from_active) * e;
      }
    } else {
      cur_active = static_cast<float>(target_active);
    }
    return cur_active;
  }

  bool is_animating() const { return win_animating || act_animating; }
};

inline DockSlideAnimator &home_dock_anim() {
  static DockSlideAnimator anim;
  return anim;
}

inline DockSlideAnimator &mode_bar_anim() {
  static DockSlideAnimator anim;
  return anim;
}

inline int dock_dirty_band_y0() {
  const auto ly = layout();
  return std::max(0, std::min(ly.dock_y, ly.app_dock_y) - ly.dock_r - dp_px(16));
}

inline bool any_dock_anim_active(int gui_page = -1, int home_subpage = 0, uint32_t now_ms = 0U) {
  if (gui_page >= 0) {
    if (gui_page != latter_core::PageId::HOME || home_subpage != HomeSubpage::MAIN) {
      home_dock_anim().win_animating = false;
      home_dock_anim().act_animating = false;
    }
    if (!is_valid_page_id(gui_page) || !app_module(gui_page).has_mode_bar()) {
      mode_bar_anim().win_animating = false;
      mode_bar_anim().act_animating = false;
    }
  }
  const bool dock_horiz_bounce = (now_ms != 0U && gui_page == latter_core::PageId::HOME &&
                                  home_subpage == HomeSubpage::MAIN) &&
                                 edge_bounce().is_active(gui_page, GestureAxisLock::Horizontal, now_ms);
  return home_dock_anim().is_animating() || mode_bar_anim().is_animating() || dock_horiz_bounce;
}

inline bool any_page_horiz_bounce_active(int gui_page, int home_subpage, uint32_t now_ms) {
  return (now_ms != 0U && gui_page >= 0 &&
          !(gui_page == latter_core::PageId::HOME && home_subpage == HomeSubpage::MAIN)) &&
         edge_bounce().is_active(gui_page, GestureAxisLock::Horizontal, now_ms);
}

inline bool any_vert_bounce_active(int gui_page, uint32_t now_ms) {
  return (now_ms != 0U && gui_page >= 0) &&
         edge_bounce().is_active(gui_page, GestureAxisLock::Vertical, now_ms);
}

inline int get_dock_slot_stride(const int *win_xs, int vis_count) {
  if (vis_count >= 2) return win_xs[1] - win_xs[0];
  return layout().dock_stride;
}

}  // namespace latter_ui
