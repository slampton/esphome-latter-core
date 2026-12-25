#pragma once

// ==============================================================================
// Latter UI Multi-Geometry Scaling, Physical Kinematics & Safe-Canvas Metrics
// (include/ui_panel_metrics.h)
// Pure C++20 UI leaf (320x480 .. 1280x800, 9-geometry) — zero ESPHome, HAL, or state includes.
// ==============================================================================

#include "ui_panel_traits.h"
#include "ui_scale.h"

#include <algorithm>
#include <cstdint>

namespace latter_ui {

namespace kinematics {
inline constexpr float kSliderStartMm = 0.65f;
inline constexpr float kSwipeFlickMm = 1.55f;
inline constexpr float kTapSlopMm = 1.65f;
inline constexpr float kAxisLockMm = 1.80f;
inline constexpr float kSwipeLiveMm = 2.35f;
inline constexpr float kFlickMinVelMmPerSec = 38.0f;
inline constexpr float kEdgeBouncePeakMm = 1.35f;
inline constexpr uint32_t kEdgeBounceDurationMs = 135U;
inline constexpr uint32_t kLongPressHoldMs = 480U;
inline constexpr float kButtonRollMaxMm = 3.80f;
inline constexpr float kButtonRollReleaseHaloMm = 1.50f;
inline constexpr float kButtonRollReversalTolMm = 0.60f;
inline constexpr uint32_t kButtonRollMaxMs = 360U;
}  // namespace kinematics

enum class GestureAxisLock : uint8_t {
  None = 0,
  Horizontal = 1,
  Vertical = 2,
  Slider = 3,
};

struct KinematicMetrics {
  int tap_slop_px{17};
  int axis_lock_px{19};
  int swipe_live_px{25};
  int swipe_flick_px{16};
  int slider_start_px{7};
  int edge_bounce_px{14};
  int ppi{266};

  static constexpr int mm_px(float mm, int panel_ppi) noexcept {
    const int v = static_cast<int>((mm * static_cast<float>(panel_ppi)) / 25.4f + 0.5f);
    return (v > 1) ? v : 1;
  }

  static constexpr KinematicMetrics for_ppi(int panel_ppi) noexcept {
    KinematicMetrics m{};
    m.ppi = (panel_ppi > 50) ? panel_ppi : 266;
    m.slider_start_px = mm_px(kinematics::kSliderStartMm, m.ppi);
    m.swipe_flick_px = mm_px(kinematics::kSwipeFlickMm, m.ppi);
    m.tap_slop_px = mm_px(kinematics::kTapSlopMm, m.ppi);
    if (m.tap_slop_px <= m.slider_start_px) m.tap_slop_px = m.slider_start_px + 2;
    m.axis_lock_px = mm_px(kinematics::kAxisLockMm, m.ppi);
    m.swipe_live_px = mm_px(kinematics::kSwipeLiveMm, m.ppi);
    if (m.swipe_live_px <= m.tap_slop_px + 2) m.swipe_live_px = m.tap_slop_px + 3;
    if (m.swipe_flick_px >= m.swipe_live_px) m.swipe_flick_px = m.swipe_live_px - 2;
    m.edge_bounce_px = mm_px(kinematics::kEdgeBouncePeakMm, m.ppi);
    return m;
  }
};

// Strict 1.25:1 directional dominance check (4 * |major| >= 5 * |minor|) in pure integer math.
inline constexpr bool is_axis_dominant(int major_delta, int minor_delta) noexcept {
  const int maj = (major_delta < 0) ? -major_delta : major_delta;
  const int min = (minor_delta < 0) ? -minor_delta : minor_delta;
  return (maj * 4) >= (min * 5);
}

inline constexpr int safe_clamp(int v, int lo, int hi) noexcept {
  if (lo >= hi) return lo;
  return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline constexpr int mm_to_px_for(float mm, int ppi) {
  return static_cast<int>((mm * static_cast<float>(ppi)) / 25.4f + 0.5f);
}

// Honest two-tier ergonomic hit-target floors (D-019):
//   - Primary/isolated buttons & full cards: 7.0 mm
//   - Dense paged/scrollable single-line rows: 5.5 mm (guaranteed via stride + Pass-2 halo)
inline constexpr float kHitFloorPrimaryMm = 7.0f;
inline constexpr float kHitFloorDenseRowMm = 5.5f;

inline constexpr int min_row_hit_px_for(int ppi) noexcept {
  return mm_to_px_for(kHitFloorDenseRowMm, ppi);
}

// Canonical container-proportional custom icon half-size tiers (D-051):
inline constexpr int dock_icon_r_for(int dock_r) {
  const int r = (dock_r * 15 + 13) / 27;
  return (r < 8) ? 8 : r;
}

inline constexpr int card_icon_r_for(int card_h) {
  const int r = (card_h * 22 + 50) / 100;
  return (r < 10) ? 10 : r;
}

inline constexpr int hero_icon_r_for(int hero_h, int scale_milli = kUiScaleMilli) {
  const int lo = dp_px_for(13, scale_milli);
  const int hi = dp_px_for(24, scale_milli);
  const int raw = (hero_h * 20 + 50) / 100;
  return (raw < lo) ? lo : ((raw > hi) ? hi : raw);
}

// Canonical inline-with-text MDI icon box size (1.25x paired font em-size, min 16 px, no fixed-px ceiling).
// Compensates for Material Design 24x24 viewBox padding (~62-83% live vertical fill, e.g. mdi:garage = 15/24)
// so even compact/wide icons match or slightly exceed Roboto cap height ("G") while tall icons stay cleanly
// inside the 1.17x em line box across all geometries.
inline constexpr int inline_icon_px_for(int font_em_px = kAutoFonts.small) noexcept {
  const int eff = (font_em_px > 12) ? font_em_px : 12;
  const int px = (eff * 5 + 2) / 4;
  return (px < 16) ? 16 : px;
}

// Single-source vertical anchor for inline context switcher rows above an app's bottom mode bar
// (shared by Area Control, Music Now Playing, and Remote D-Pad).
inline constexpr int compute_context_switcher_y(
    int mode_bar_top, int screen_h, bool is_round,
    int font_small_px, int scale_milli) noexcept {
  const int sw_bottom_gap = (!is_round && screen_h >= 480)
                                ? dp_px_for(10, scale_milli)
                                : dp_px_for(6, scale_milli);
  const int sw_text_h = std::max(dp_px_for(20, scale_milli), font_small_px + dp_px_for(6, scale_milli));
  const int sw_vis_h = std::max(sw_text_h, inline_icon_px_for(font_small_px));
  return mode_bar_top - std::max(dp_px_for(18, scale_milli), (sw_vis_h + 1) / 2 + sw_bottom_gap);
}

inline constexpr int chord_half_span_constexpr(int r, int dy, bool round_nearest = false) {
  return scale_chord_half_span(r, dy, round_nearest);
}

inline constexpr int default_corner_r_for(int screen_w, bool is_round, bool is_wearable) noexcept {
#if defined(LATTER_CORNER_R) && defined(LATTER_SCREEN_W) && defined(LATTER_ROUND_DISPLAY) && defined(LATTER_IS_WEARABLE)
  if (screen_w == LATTER_SCREEN_W && is_round == (LATTER_ROUND_DISPLAY != 0) &&
      is_wearable == (LATTER_IS_WEARABLE != 0)) {
    return LATTER_CORNER_R;
  }
#endif
  return is_round ? (screen_w / 2) : (is_wearable ? 116 : 0);
}

inline constexpr int safe_span_for(int y, int screen_w, int screen_h, bool is_round,
                                   bool is_wearable = false, int inset = 12,
                                   int corner_r = -1) {
  if (y < 0 || y >= screen_h || screen_w <= 0) return 0;
  const int cr = (corner_r >= 0) ? corner_r : default_corner_r_for(screen_w, is_round, is_wearable);
  const int x_in = bezel_x_inset_for(y, screen_w, screen_h, cr, is_round, inset);
  const int span = screen_w - 2 * x_in;
  return (span > 0) ? span : 0;
}

inline constexpr bool is_inside_bezel_for(int x, int y, int screen_w, int screen_h,
                                          bool is_round, bool is_wearable = false,
                                          int inset = 5, int corner_r = -1) noexcept {
  if (x < inset || x >= screen_w - inset || y < inset || y >= screen_h - inset) return false;
  if (is_round) {
    const int min_d = (screen_w < screen_h) ? screen_w : screen_h;
    const int r = (min_d / 2) - inset;
    if (r <= 0) return false;
    const int dx = x - (screen_w / 2);
    const int dy = y - (screen_h / 2);
    return (dx * dx + dy * dy) <= (r * r);
  }
  const int cr = (corner_r >= 0) ? corner_r : default_corner_r_for(screen_w, false, is_wearable);
  if (cr <= inset) return true;
  int dx = 0;
  if (x < cr) dx = cr - x;
  else if (x >= screen_w - cr) dx = x - (screen_w - 1 - cr);
  int dy = 0;
  if (y < cr) dy = cr - y;
  else if (y >= screen_h - cr) dy = y - (screen_h - 1 - cr);
  if (dx > 0 && dy > 0) {
    const int r_eff = cr - inset;
    return (dx * dx + dy * dy) <= (r_eff * r_eff);
  }
  return true;
}

inline constexpr int isqrt_floor_int(int n) noexcept {
  if (n <= 0) return 0;
  int x = n;
  int y = (x + 1) >> 1;
  while (y < x) {
    x = y;
    y = (x + n / x) >> 1;
  }
  return x;
}

inline constexpr int isqrt_ceil_int(int n) noexcept {
  if (n <= 0) return 0;
  const int f = isqrt_floor_int(n);
  return (f * f < n) ? (f + 1) : f;
}

// Exact minimum pixel clearance between circle (cx_o, cy_o, r_o) and the active bezel edge.
inline constexpr int circle_bezel_margin_px(int cx_o, int cy_o, int r_o,
                                            int w, int h, int corner_r,
                                            bool is_round) noexcept {
  if (is_round) {
    const int min_d = (w < h) ? w : h;
    const int dx = cx_o - (w / 2);
    const int dy = cy_o - (h / 2);
    return (min_d / 2) - isqrt_ceil_int(dx * dx + dy * dy) - r_o;
  }
  int edge_min = cx_o - r_o;
  const int r_edge = (w - 1) - (cx_o + r_o);
  const int t_edge = cy_o - r_o;
  const int b_edge = (h - 1) - (cy_o + r_o);
  if (r_edge < edge_min) edge_min = r_edge;
  if (t_edge < edge_min) edge_min = t_edge;
  if (b_edge < edge_min) edge_min = b_edge;
  const int cr = (corner_r > 0) ? corner_r : 0;
  if (cr <= 0) return edge_min;
  int dx = 0;
  if (cx_o < cr) dx = cr - cx_o;
  else if (cx_o > (w - 1 - cr)) dx = cx_o - (w - 1 - cr);
  int dy = 0;
  if (cy_o < cr) dy = cr - cy_o;
  else if (cy_o > (h - 1 - cr)) dy = cy_o - (h - 1 - cr);
  if (dx > 0 && dy > 0) {
    const int corner_m = cr - isqrt_ceil_int(dx * dx + dy * dy) - r_o;
    if (corner_m < edge_min) edge_min = corner_m;
  }
  return edge_min;
}

// Exact minimum pixel clearance between circle (cx_o, cy_o, r_o) and axis-aligned box [x0..x1] x [y0..y1].
inline constexpr int circle_box_clearance_px(int cx_o, int cy_o, int r_o,
                                             int x0, int y0, int x1, int y1) noexcept {
  int dx = 0;
  if (cx_o < x0) dx = x0 - cx_o;
  else if (cx_o > x1) dx = cx_o - x1;
  int dy = 0;
  if (cy_o < y0) dy = y0 - cy_o;
  else if (cy_o > y1) dy = cy_o - y1;
  return isqrt_floor_int(dx * dx + dy * dy) - r_o;
}

struct UiPanelLayout {
  int w{466};
  int h{466};
  int cx{233};
  int cy{233};
  bool is_round{true};
  int hdr_y{48};
  int sub_hdr_y{76};
  int back_y{426};
  int home_bar_y{434};
  int dock_y{359};
  int app_dock_y{369};
  int dock_pips_y{404};
  int app_dock_pips_y{408};
  int dock_r{27};
  int celestial_x{93};
  int celestial_y{102};
  int celestial_r{32};
  int celestial_inner_r{29};
  int lunar_r{29};
  int celestial_hit_r{36};
  int celestial_star_excl_r{38};
  int battery_cx{233};
  int battery_right_x{0};
  int battery_y{435};
  int list_card_w{276};
  int list_card_left{95};
  int slot5_stride{63};
  int slot5_h{44};
  int slot5_cy{236};
  int area_card3_stride{76};
  int area_card3_h{64};
  int area_card3_w{316};
  int area_card3_cy{208};
  int tool_card3_stride{100};
  int home_date_y{52};
  int home_clock_y{116};
  int home_weather_y{174};
  int dock_hit_r{41};
  int dock_stride{84};
  int dock_slot_count{4};
  int list_rows{5};
  int peer_list_rows{4};
  int queue_list_rows{3};
  int list_h{48};
  int list_stride{64};
  int peer_list_stride{64};
  int list_top_cy{110};
  int peer_list_top_cy{96};
  int scale_milli{1000};
  int corner_r{233};
  SizeClass size_class{SizeClass::Regular};

  constexpr int slot5_y(int idx_0_to_4) const {
    return slot5_cy + (idx_0_to_4 - 2) * slot5_stride;
  }
  constexpr int list_row_y(int idx) const {
    return list_top_cy + idx * list_stride;
  }
  constexpr int peer_list_row_y(int idx) const {
    return peer_list_top_cy + idx * peer_list_stride;
  }
  constexpr int area_card3_y(int idx_0_to_2) const {
    return area_card3_cy + (idx_0_to_2 - 1) * area_card3_stride;
  }
};

using PanelLayoutMetrics = UiPanelLayout;

inline constexpr bool resolve_is_stationary_for(int w, int h, int ppi, bool is_round,
                                                int is_stationary_override) noexcept {
  if (is_stationary_override >= 0) return is_stationary_override != 0;
#if defined(LATTER_IS_STATIONARY) && defined(LATTER_SCREEN_W) && defined(LATTER_SCREEN_H) && defined(LATTER_PANEL_PPI)
  if (w == LATTER_SCREEN_W && h == LATTER_SCREEN_H && ppi == LATTER_PANEL_PPI) {
    return LATTER_IS_STATIONARY != 0;
  }
#endif
  return !is_round && (w >= 600 && h >= 400);
}

inline constexpr bool resolve_has_battery_for(int w, int h, int ppi, bool is_stationary,
                                              int has_battery_override) noexcept {
  if (has_battery_override >= 0) return has_battery_override != 0;
#if defined(LATTER_HAS_BATTERY) && defined(LATTER_SCREEN_W) && defined(LATTER_SCREEN_H) && defined(LATTER_PANEL_PPI)
  if (w == LATTER_SCREEN_W && h == LATTER_SCREEN_H && ppi == LATTER_PANEL_PPI) {
    return LATTER_HAS_BATTERY != 0;
  }
#endif
  return !is_stationary;
}

inline constexpr int resolve_view_scale_pct_for(int w, int h, int ppi, bool is_round,
                                                int view_scale_pct, bool is_stationary) noexcept {
  if (view_scale_pct > 0) return effective_view_scale_pct(view_scale_pct, is_stationary);
#if defined(LATTER_VIEW_SCALE_PCT) && defined(LATTER_SCREEN_W) && defined(LATTER_SCREEN_H) && defined(LATTER_PANEL_PPI)
  if (w == LATTER_SCREEN_W && h == LATTER_SCREEN_H && ppi == LATTER_PANEL_PPI) {
    return LATTER_VIEW_SCALE_PCT;
  }
#endif
  if (!is_round && (is_stationary || w >= 600 || h >= 600 || (ppi > 0 && ppi <= 190))) {
    if (w >= 1200) return 150;
    if (w >= 800 && h <= 500) return 135;
    return 145;
  }
  return is_stationary ? 145 : 100;
}

inline constexpr UiPanelLayout compute_panel_layout(int w, int h, bool is_round,
                                                    bool is_wearable, int ppi,
                                                    int corner_r = -1,
                                                    int view_scale_pct = 0,
                                                    int is_stationary_override = -1,
                                                    int has_battery_override = -1) {
  UiPanelLayout L{};
  const int cr = (corner_r >= 0) ? corner_r : default_corner_r_for(w, is_round, is_wearable);
  const bool is_stationary = resolve_is_stationary_for(w, h, ppi, is_round, is_stationary_override);
  const bool has_battery = resolve_has_battery_for(w, h, ppi, is_stationary, has_battery_override);
  const int eff_vs = resolve_view_scale_pct_for(w, h, ppi, is_round, view_scale_pct, is_stationary);
  const UiDisplaySpec spec{w, h, ppi, is_round, cr, eff_vs, is_stationary};
  const SafeFrame sf = SafeFrame::for_spec(spec);
  const int s = sf.scale_milli;
  const AutoFontSizes fonts = compute_auto_font_sizes(spec);
  const DockMetrics dm = compute_dock_metrics(spec);

  L.w = w;
  L.h = h;
  L.cx = w / 2;
  L.cy = h / 2;
  L.is_round = is_round;
  L.scale_milli = s;
  L.corner_r = cr;
  L.size_class = sf.size_class;

  // Header & sub-header: derived from corner geometry + real auto font_small height
  if (is_round) {
    L.hdr_y = std::max(28, (h * 103) / 1000);
  } else if (cr >= 84) {
    L.hdr_y = std::max(30, dp_px_for(30, s));
  } else {
    const int by_h = (h * 66) / 1000;
    L.hdr_y = std::clamp(by_h, dp_px_for(26, s), dp_px_for(35, s));
  }
  L.sub_hdr_y = L.hdr_y + std::max(fonts.small + dp_px_for(5, s), dp_px_for(25, s));

  // Dock & bottom chrome (Remote-proportioned solver taking extra radius downward)
  L.back_y = dm.back_y;
  L.home_bar_y = dm.home_bar_y;
  L.dock_y = dm.dock_y;
  L.app_dock_y = dm.app_dock_y;
  L.dock_pips_y = dm.dock_pips_y;
  L.app_dock_pips_y = dm.app_dock_pips_y;
  L.dock_r = dm.dock_r;
  L.dock_hit_r = dm.dock_hit_r;
  L.dock_stride = dm.slot_stride;
  L.dock_slot_count = dm.slot_count;

  // Home Dashboard hero typography, top-right battery, and single-source celestial orb (D-092):
  // - Vertical rhythm uses actual Roboto 400 ink bounds (cap/baseline/descender) rather than full
  //   em/2 so enlarged glanceable clocks preserve generous middle-zone clearance for the Activity
  //   Card and a future 2nd dock row.
  // - Celestial orb targets R_sun = 0.45 * font_time and runs an exact pure-integer 2D bezel SDF
  //   + Date + 4-digit "12:34" clearance solver so curved/narrow panels never collide.
  const int est_date_hw = (fonts.date * 34) / 10;    // "Wed, Nov 25" half-width (~3.4x font_date)
  const int est_time_hw = (fonts.time * 126) / 100;  // "12:34" half-width (~1.26x font_time)
  const int time_cap_hh = (fonts.time * 37) / 100;   // visible digit half cap-height (~0.37x font_time)
  const int date_cap_hh = (fonts.date * 38) / 100;   // visible date cap half-height
  const int date_desc_h = (fonts.date * 52) / 100;   // bottom including descenders (p, y, g)
  const int home_w_cap_hh = (fonts.home_weather * 38) / 100;

  if (is_round) {
    L.home_date_y = std::max(36, (h * 106) / 1000);
    // Larger round panels (h >= 420) get roomier clickable hero row buffers while ultra-compact
    // round displays preserve guaranteed >= 1 Activity Card row.
    const int gap_dt = (h >= 420) ? dp_px_for(30, s) : dp_px_for(22, s);
    const int gap_tw = (h >= 420) ? dp_px_for(30, s) : dp_px_for(20, s);
    L.home_clock_y = L.home_date_y + date_desc_h + time_cap_hh + gap_dt;
    L.home_weather_y = L.home_clock_y + time_cap_hh + home_w_cap_hh + gap_tw;
    L.battery_cx = L.cx;
    L.battery_right_x = 0;
    L.battery_y = std::min(h - std::max(20, dp_px_for(24, s)),
                           std::max(L.dock_pips_y + dp_px_for(22, s), (h * 935) / 1000));
  } else {
    const int batt_fh = fonts.micro;
    const int batt_half_h = std::max(6, (batt_fh + 1) / 2);
    const int batt_half_w = std::max(20, (batt_fh * 155) / 100);
    const int pad_edge = std::max(6, dp_px_for(8, s));
    const int batt_top = std::max(pad_edge, (cr * 22) / 100);
    L.battery_y = batt_top + batt_half_h;
    // Sample curved-corner x-inset at the actual visible cap-top of the "%" glyph (not the taller
    // em-box top) so curved corners tuck cleanly to the right without moving battery_y vertically.
    const int batt_ink_top = L.battery_y - std::max(4, (batt_fh * 36) / 100);
    const int pad_x = (cr > 0) ? std::max(5, dp_px_for(5, s)) : pad_edge;
    const int b_in = bezel_x_inset_for(batt_ink_top, w, h, cr, false, pad_x);
    L.battery_right_x = w - b_in;
    L.battery_cx = L.battery_right_x - batt_half_w;

    const int base_date_y = std::max(32, (h * 84) / 1000);
    const int batt_left = L.battery_cx - batt_half_w;
    const int batt_bot = L.battery_y + batt_half_h;
    const bool batt_crowds_date = has_battery && ((L.cx + est_date_hw + dp_px_for(10, s)) > batt_left);
    // Symmetric visual & touch separation above and below the clock keeps Date, Time, and Weather
    // effortless to tap without accidental cross-row hits while preserving 2 Activity rows on large panels.
    const int hero_gap = is_stationary
                             ? std::max(dp_px_for(33, s), (h * 58) / 1000)
                             : dp_px_for(31, s);
    L.home_date_y = batt_crowds_date
                        ? std::max(base_date_y, batt_bot + dp_px_for(14, s) + date_cap_hh)
                        : base_date_y;
    L.home_clock_y = L.home_date_y + date_desc_h + time_cap_hh + hero_gap;
    L.home_weather_y = L.home_clock_y + time_cap_hh + home_w_cap_hh + hero_gap;
  }

  // Exact 2D bezel + Date + 4-digit Time clearance solver for the upper-left celestial orb.
  // Portrait canvases (w < h) target 45% of font_time; square/landscape canvases (w >= h) trim ~5%
  // (42.5%) so the orb stays balanced in visual weight next to the clock, Date, and Weather lines.
  const int sun_ratio_pm = (w >= h) ? 425 : 450;
  const int target_sun_r = std::max(18, (fonts.time * sun_ratio_pm + 500) / 1000);
  const int cel_bez_pad = is_round ? std::max(7, dp_px_for(9, s)) : std::max(8, dp_px_for(10, s));
  const int cel_min_gap = std::max(8, dp_px_for(10, s));
  const int t_x0 = L.cx - est_time_hw;
  const int t_x1 = L.cx + est_time_hw;
  const int t_y0 = L.home_clock_y - time_cap_hh;
  const int t_y1 = L.home_clock_y + time_cap_hh;
  const int d_x0 = L.cx - est_date_hw;
  const int d_x1 = L.cx + est_date_hw;
  const int d_y0 = L.home_date_y - date_cap_hh;
  const int d_y1 = L.home_date_y + date_desc_h;

  int solved_r = 16;
  int solved_x = is_round ? ((w * 215) / 1000) : (cel_bez_pad + 18);
  int solved_y = is_round ? ((h * 197) / 1000) : (cel_bez_pad + 18);

  if (is_round) {
    // Upper-left sky arc 122..140 deg (cos_milli, sin_milli): stays cleanly in upper-left sky wedge.
    constexpr int kArcCos[19] = {
        -530, -545, -559, -574, -588, -602, -616, -629, -643, -656,
        -669, -682, -695, -707, -719, -731, -743, -755, -766};
    constexpr int kArcSin[19] = {
        848, 839, 829, 819, 809, 799, 788, 777, 766, 755,
        743, 731, 719, 707, 695, 682, 669, 656, 643};
    const int r_bez = ((w < h) ? w : h) / 2;
    const int max_cel_y = L.home_clock_y - (time_cap_hh / 2);
    for (int cand_r = target_sun_r; cand_r >= 16; --cand_r) {
      const int r_orbit = r_bez - cel_bez_pad - cand_r;
      if (r_orbit <= 0) continue;
      int best_gap = -9999;
      int best_px = solved_x;
      int best_py = solved_y;
      bool found = false;
      for (int i = 0; i < 19; ++i) {
        const int px = L.cx + (r_orbit * kArcCos[i] - 500) / 1000;
        const int py = L.cy - (r_orbit * kArcSin[i] + 500) / 1000;
        if (py > max_cel_y) continue;
        if (circle_bezel_margin_px(px, py, cand_r, w, h, cr, true) < cel_bez_pad - 1) continue;
        const int gt = circle_box_clearance_px(px, py, cand_r, t_x0, t_y0, t_x1, t_y1);
        const int gd = circle_box_clearance_px(px, py, cand_r, d_x0, d_y0, d_x1, d_y1);
        const int gm = (gt < gd) ? gt : gd;
        if (gm > best_gap) {
          best_gap = gm;
          best_px = px;
          best_py = py;
          found = true;
        }
      }
      if (found && best_gap >= cel_min_gap) {
        solved_r = cand_r;
        solved_x = best_px;
        solved_y = best_py;
        break;
      }
    }
  } else {
    int pref_y = std::max(cel_bez_pad + target_sun_r,
                          (L.home_date_y + t_y0) / 2 + dp_px_for(12, s));
    if (cr > 0) pref_y = std::max(pref_y, L.home_date_y + dp_px_for(18, s));
    for (int cand_r = target_sun_r; cand_r >= 16; --cand_r) {
      const int y_lo = std::max(cel_bez_pad + cand_r, L.home_date_y);
      const int y_hi = std::min(L.home_clock_y - dp_px_for(8, s),
                                std::max(y_lo, (L.home_date_y + L.home_clock_y) / 2 + dp_px_for(4, s)));
      int best_score = -999999;
      int best_px = solved_x;
      int best_py = solved_y;
      bool found = false;
      for (int py = y_lo; py <= y_hi; py += 2) {
        const int in_top = bezel_x_inset_for(py - cand_r, w, h, cr, false, cel_bez_pad);
        const int in_mid = bezel_x_inset_for(py, w, h, cr, false, cel_bez_pad);
        const int left_in = (in_top > in_mid) ? in_top : in_mid;
        const int x_min = left_in + cand_r;
        const int x_max = std::max(x_min, (w * 170) / 1000);
        const int ideal_x = std::min(x_max, (left_in + t_x0) / 2);
        for (int px = x_min; px <= x_max; px += 2) {
          if (circle_bezel_margin_px(px, py, cand_r, w, h, cr, false) < cel_bez_pad - 1) continue;
          const int gt = circle_box_clearance_px(px, py, cand_r, t_x0, t_y0, t_x1, t_y1);
          const int gd = circle_box_clearance_px(px, py, cand_r, d_x0, d_y0, d_x1, d_y1);
          const int gm = (gt < gd) ? gt : gd;
          if (gm >= cel_min_gap) {
            const int dy_p = (py >= pref_y) ? (py - pref_y) : (pref_y - py);
            const int dx_i = (px >= ideal_x) ? (px - ideal_x) : (ideal_x - px);
            const int score = 10000 - dy_p * 2 - dx_i;
            if (score > best_score) {
              best_score = score;
              best_px = px;
              best_py = py;
              found = true;
            }
          }
        }
      }
      if (found) {
        solved_r = cand_r;
        solved_x = best_px;
        solved_y = best_py;
        break;
      }
    }
  }

  L.celestial_x = solved_x;
  L.celestial_y = solved_y;
  L.celestial_r = solved_r;
  L.celestial_inner_r = std::max(14, (solved_r * 90 + 50) / 100);
  L.lunar_r = std::max(14, (solved_r * 92 + 50) / 100);
  L.celestial_hit_r = std::max(solved_r + dp_px_for(4, s), mm_to_px_for(kHitFloorPrimaryMm, ppi) / 2);
  L.celestial_star_excl_r = solved_r + dp_px_for(6, s);

  // Dynamic viewport-solved list geometry (full-height hdr..back, mode-bar hdr..mode_bar, and Queue w/ control strip)
  const int dyn_list_top = L.hdr_y + dp_px_for(24, s);
  const int dyn_list_bot = L.back_y - dp_px_for(24, s);
  const int dyn_list_avail_h = std::max(140, dyn_list_bot - dyn_list_top);
  const int peer_zone_top = L.app_dock_y - L.dock_r - dp_px_for(14, s);
  const int peer_list_bot = peer_zone_top - dp_px_for(8, s);
  const int peer_avail_h = std::max(120, peer_list_bot - dyn_list_top);
  const int q_strip_h = std::clamp(dp_px_for(32, s), 28, 46);
  const int q_top = L.hdr_y + dp_px_for(22, s) + q_strip_h + dp_px_for(6, s);
  const int q_avail_h = std::max(100, dyn_list_bot - q_top);

  L.list_h = compute_list_row_h(spec, fonts.small);
  const int max_gap = compute_list_row_max_gap(spec);
  L.list_rows = compute_viewport_list_rows(spec, dyn_list_avail_h, fonts.small, 4);
  L.peer_list_rows = compute_viewport_list_rows(spec, peer_avail_h, fonts.small, (h < 400) ? 3 : 4);
  L.queue_list_rows = compute_viewport_list_rows(spec, q_avail_h, fonts.small, 3);

  const int full_gap = (L.list_rows > 1)
                           ? std::clamp((dyn_list_avail_h - L.list_rows * L.list_h) / (L.list_rows - 1), 4, max_gap)
                           : 0;
  const int peer_gap = (L.peer_list_rows > 1)
                           ? std::clamp((peer_avail_h - L.peer_list_rows * L.list_h) / (L.peer_list_rows - 1), 4, max_gap)
                           : 0;
  L.list_stride = L.list_h + full_gap;
  L.peer_list_stride = L.list_h + peer_gap;

  const int full_block_h = L.list_rows * L.list_h + (L.list_rows - 1) * full_gap;
  const int full_y0 = dyn_list_top + std::max(0, (dyn_list_avail_h - full_block_h) / 2);
  L.list_top_cy = full_y0 + L.list_h / 2;

  const int peer_block_h = L.peer_list_rows * L.list_h + (L.peer_list_rows - 1) * peer_gap;
  const int peer_y0 = dyn_list_top + std::max(0, (peer_avail_h - peer_block_h) / 2);
  L.peer_list_top_cy = peer_y0 + L.list_h / 2;

  // Fixed 5-slot geometry (kept for fixed 3..5 row overlays like Quick Actions with sub_hdr_y)
  const int list_top = L.hdr_y + dp_px_for(28, s);
  const int list_bot = L.back_y - dp_px_for(18, s);
  const int list_avail_h = std::max(160, list_bot - list_top);
  const int target_stride = std::max({dp_px_for(58, s), fonts.small + dp_px_for(30, s),
                                      L.list_h + compute_list_row_gap(spec)});
  L.slot5_stride = std::min(target_stride, list_avail_h / 5);
  if (L.slot5_stride < 36) L.slot5_stride = 36;
  const int target_slot_h = std::max(L.list_h, fonts.small + dp_px_for(18, s));
  L.slot5_h = std::clamp(target_slot_h, 30, std::max(30, L.slot5_stride - std::max(6, dp_px_for(8, s))));
  L.slot5_cy = list_top + list_avail_h / 2;

  const int stack_span_w = sf.band_safe_span(L.slot5_cy, 4 * L.slot5_stride + L.slot5_h, dp_px_for(12, s));
  const int full_dyn_span_w = sf.band_safe_span(full_y0 + full_block_h / 2, full_block_h, dp_px_for(12, s));
  const int peer_dyn_span_w = sf.band_safe_span(peer_y0 + peer_block_h / 2, peer_block_h, dp_px_for(12, s));
  const int min_stack_span_w = std::min({stack_span_w, full_dyn_span_w, peer_dyn_span_w});
  const int chev_reserve = dp_px_for(44, s);
  const int chev_safe_w = (w > 2 * chev_reserve + 120) ? (w - 2 * chev_reserve) : (w - 24);
  const int target_list_w = dp_px_for(is_round ? 304 : 380, s);
  L.list_card_w = std::min({target_list_w, min_stack_span_w, chev_safe_w, sf.max_content_w(460)});
  if (L.list_card_w < 160) L.list_card_w = std::min(w - 16, 160);
  L.list_card_left = L.cx - (L.list_card_w / 2);

  // 3-card Area & Tool stack geometry (strictly >= 7.0 mm hit height when space permits)
  const int min_7mm = mm_to_px_for(kHitFloorPrimaryMm, ppi);
  const int area_top = L.sub_hdr_y + dp_px_for(14, s);
  const int area_bot = (L.app_dock_y - L.dock_r) - dp_px_for(14, s);
  const int area_avail_h = std::max(120, area_bot - area_top);
  L.area_card3_stride = std::min(std::max(dp_px_for(76, s), min_7mm + dp_px_for(8, s)), area_avail_h / 3);
  if (L.area_card3_stride < 44) L.area_card3_stride = 44;
  const int max_area_h = std::max(34, L.area_card3_stride - std::max(6, dp_px_for(10, s)));
  L.area_card3_h = std::clamp(std::max(dp_px_for(62, s), min_7mm), 34, max_area_h);
  L.area_card3_cy = area_top + area_avail_h / 2;
  const int area_safe_w = sf.band_safe_span(L.area_card3_cy, 2 * L.area_card3_stride + L.area_card3_h, dp_px_for(12, s));
  L.area_card3_w = std::min({dp_px_for(is_round ? 326 : 400, s), area_safe_w, chev_safe_w, sf.max_content_w(460)});
  if (L.area_card3_w < 160) L.area_card3_w = std::min(w - 16, 160);

  const int tool_avail_h = std::max(140, (L.back_y - dp_px_for(20, s)) - (L.hdr_y + dp_px_for(26, s)));
  L.tool_card3_stride = std::min(std::max(dp_px_for(96, s), min_7mm + dp_px_for(14, s)), tool_avail_h / 3);
  if (L.tool_card3_stride < 48) L.tool_card3_stride = 48;
  return L;
}

inline constexpr int compute_top_edge_zone_y(int w, int h, bool is_round,
                                             bool is_wearable, int ppi,
                                             int corner_r = -1) noexcept {
  const auto L = compute_panel_layout(w, h, is_round, is_wearable, ppi, corner_r);
  if (is_round) return std::max(dp_px_for(44, L.scale_milli), (h * 116) / 1000);
  return std::min(mm_to_px_for(5.2f, ppi), std::max(16, L.sub_hdr_y - 8));
}

inline constexpr int compute_area_card_div_offset(int ppi, int view_scale_pct = 0,
                                                  bool is_stationary = false,
                                                  int w = 0, int h = 0) noexcept {
  const int eff_w = (w > 0) ? w : LATTER_SCREEN_W;
  const int eff_h = (h > 0) ? h : LATTER_SCREEN_H;
  const int eff_vs = resolve_view_scale_pct_for(eff_w, eff_h, ppi, LATTER_ROUND_DISPLAY != 0,
                                                view_scale_pct, is_stationary);
  const int s = compute_ui_scale_milli(ppi, eff_vs, is_stationary, eff_w, eff_h);
  const int min_hit = std::max(dp_px_for(36, s), mm_to_px_for(kHitFloorPrimaryMm, ppi));
  return std::max(dp_px_for(64, s), min_hit);
}

inline constexpr void compute_vertical_page_pips_x(
    int screen_w, bool is_round, int ppi,
    int &out_mask_x, int &out_chev_x, int &out_hit_x0, int &out_hit_w, int &out_min_hit_h,
    int view_scale_pct = 0, bool is_stationary = false, int screen_h = 0) noexcept {
  const int eff_h = (screen_h > 0) ? screen_h : screen_w;
  const int eff_vs = resolve_view_scale_pct_for(screen_w, eff_h, ppi, is_round, view_scale_pct, is_stationary);
  const int s = compute_ui_scale_milli(ppi, eff_vs, is_stationary, screen_w, eff_h);
  if (is_round) {
    out_mask_x = (screen_w * 848) / 1000;
    out_chev_x = (screen_w * 891) / 1000;
  } else {
    const int mask_in = std::clamp(dp_px_for(42, s), 28, std::max(28, screen_w / 6));
    const int chev_in = std::max(14, mask_in / 2);
    out_mask_x = screen_w - mask_in;
    out_chev_x = screen_w - chev_in;
  }
  const int min_hit = mm_to_px_for(kHitFloorPrimaryMm, ppi);
  const int raw_x0 = out_mask_x - dp_px_for(12, s);
  const int raw_w = screen_w - raw_x0;
  out_hit_w = (raw_w >= min_hit) ? raw_w : ((min_hit <= screen_w) ? min_hit : screen_w);
  out_hit_x0 = screen_w - out_hit_w;
  if (out_hit_x0 < 0) out_hit_x0 = 0;
  out_min_hit_h = min_hit;
}

inline constexpr int radius_card_for() noexcept {
  const int r = dp_px(12);
  return (r > 6) ? r : 6;
}

inline constexpr int radius_key_for() noexcept {
  const int r = dp_px(10);
  return (r > 5) ? r : 5;
}

inline constexpr void compute_mode_bar_slot_xs(int vis_count, int w, bool is_round,
                                               int out_xs[kMaxDockSlots],
                                               int h = -1, int ppi = LATTER_PANEL_PPI,
                                               int corner_r = -1,
                                               int view_scale_pct = 0,
                                               bool is_stationary = false) noexcept {
  const int cx = w / 2;
  if (vis_count <= 0) return;
  const int eff_h = (h > 0) ? h : ((w == LATTER_SCREEN_W) ? LATTER_SCREEN_H : w);
  const int eff_cr = (corner_r >= 0)
                         ? corner_r
                         : ((w == LATTER_SCREEN_W && eff_h == LATTER_SCREEN_H)
                                ? LATTER_CORNER_R
                                : (is_round ? (w / 2) : 0));
  const int eff_vs = resolve_view_scale_pct_for(w, eff_h, ppi, is_round, view_scale_pct, is_stationary);
  const DockMetrics dm = compute_dock_metrics(
      UiDisplaySpec{w, eff_h, ppi, is_round, eff_cr, eff_vs, is_stationary});
  const int n = std::clamp(vis_count, 1, kMaxDockSlots);
  const int stride = dm.slot_stride;
  const int total_span = (n - 1) * stride;
  const int start_x = cx - (total_span / 2);
  for (int i = 0; i < n; ++i) {
    out_xs[i] = start_x + i * stride;
  }
}

inline constexpr int band_safe_span_for(
    int cy_band, int h_band, int screen_w, int screen_h, bool is_round,
    bool is_wearable = false, int inset = 14, int corner_r = -1) noexcept {
  const int half_h = (h_band / 2 > 1) ? (h_band / 2) : 1;
  int y_top = cy_band - half_h;
  if (y_top < 0) y_top = 0;
  if (y_top >= screen_h) y_top = screen_h - 1;
  int y_bot = cy_band + half_h;
  if (y_bot < 0) y_bot = 0;
  if (y_bot >= screen_h) y_bot = screen_h - 1;
  const int s_top = safe_span_for(y_top, screen_w, screen_h, is_round, is_wearable, inset, corner_r);
  const int s_bot = safe_span_for(y_bot, screen_w, screen_h, is_round, is_wearable, inset, corner_r);
  return (s_top < s_bot) ? s_top : s_bot;
}

inline constexpr int compute_uniform_stack_w_for(
    int top_cy, int bot_cy, int row_h, int max_w,
    int screen_w, int screen_h, bool is_round, bool is_wearable = false,
    int inset = 14, int corner_r = -1, int scale_milli = kUiScaleMilli) noexcept {
  const int s_top = band_safe_span_for(top_cy, row_h, screen_w, screen_h, is_round, is_wearable, inset, corner_r);
  const int s_bot = band_safe_span_for(bot_cy, row_h, screen_w, screen_h, is_round, is_wearable, inset, corner_r);
  const int safe_w = (s_top < s_bot) ? s_top : s_bot;
  const int col_cap = dp_px_for(460, scale_milli);
  const int eff_max = (max_w > col_cap && screen_w > col_cap) ? col_cap : max_w;
  const int screen_cap = (screen_w > 2 * inset) ? (screen_w - 2 * inset) : screen_w;
  int w = safe_w;
  if (eff_max < w) w = eff_max;
  if (screen_cap < w) w = screen_cap;
  return (w > 64) ? w : 64;
}

}  // namespace latter_ui
