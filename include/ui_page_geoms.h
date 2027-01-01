#pragma once

// ==============================================================================
// Latter UI Pure-C++20 Page & Modal Hit Geometries (include/ui_page_geoms.h)
// Pure C++20 UI leaf (Home Activity, Home Hub, Music, Remote D-Pad, Cameras)
// — zero ESPHome, HAL, or runtime-state includes.
// ==============================================================================

#include "ui_hit_table.h"

#include <algorithm>
#include <cstdint>

namespace latter_ui {

inline constexpr int action_pill_std_h(int scale_milli) noexcept {
  const int h = dp_px_for(50, scale_milli);
  return (h > 36) ? h : 36;
}

inline constexpr int action_pill_std_w(int scale_milli) noexcept {
  return dp_px_for(168, scale_milli);
}

// Canonical vertical rhythm tokens in dp (D-132).
inline constexpr int kGapTightDp   = 8;   // tight text-to-text (sublabel under headline)
inline constexpr int kGapRelatedDp = 14;  // related siblings (icon -> title, stacked pills)
inline constexpr int kGapSectionDp = 24;  // distinct logical sections (hero -> status -> deck)
inline constexpr int kGapActionDp  = 30;  // hero / content -> primary CTA pill

// Canonical vertical centering weights (% of remaining slack placed above the stack):
//   - kVStackCenterTopPct  (50%): exact geometric centering.
//   - kVStackOpticalTopPct (47%): subtle museum-mat optical poise (47/53 top/bottom) so
//     full-screen takeovers & modals feel lifted and balanced rather than sagging below center.
inline constexpr int kVStackCenterTopPct  = 50;
inline constexpr int kVStackOpticalTopPct = 47;

struct VStackItem {
  int h{0};           // item visual height in px
  int gap_before{0};  // preferred gap above this item in px (ignored for index 0)
  int min_gap{-1};    // -1 = auto floor (min(pref, 2)); >= 0 = explicit floor in px
};

struct VStackLayout {
  static constexpr int kMaxItems = 8;
  int cy[kMaxItems]{};
  int top[kMaxItems]{};
  int bot[kMaxItems]{};
  int total_h{0};
  int count{0};
  bool compressed{false};
};

// Pure-constexpr metric vertical stack solver (D-132).
// Computes centered (or top-anchored) vertical positions for up to kMaxItems elements
// inside [band_top, band_bot] using fixed dp gaps, compressing only gaps proportionally
// above their per-item min_gap floor when the band is tighter than the natural height.
// `top_weight_pct` controls the slack split above vs. below when `center == true`
// (50 = geometric center; kVStackOpticalTopPct = 47 for optical gallery-mat poise).
inline constexpr VStackLayout solve_vstack(
    int band_top, int band_bot, const VStackItem *items, int count,
    bool center = true, int top_weight_pct = kVStackCenterTopPct) noexcept {
  VStackLayout out{};
  if (items == nullptr || count <= 0) return out;
  const int n = (count > VStackLayout::kMaxItems) ? VStackLayout::kMaxItems : count;
  out.count = n;
  const int band_h = (band_bot > band_top) ? (band_bot - band_top) : 0;

  int sum_h = 0;
  int sum_gap = 0;
  int sum_min_gap = 0;
  for (int i = 0; i < n; ++i) {
    const int ih = (items[i].h > 0) ? items[i].h : 0;
    sum_h += ih;
    if (i > 0) {
      const int pref = (items[i].gap_before > 0) ? items[i].gap_before : 0;
      const int eff_min = (items[i].min_gap >= 0)
                              ? ((items[i].min_gap > pref) ? pref : items[i].min_gap)
                              : ((pref > 2) ? 2 : pref);
      sum_gap += pref;
      sum_min_gap += eff_min;
    }
  }

  const int natural_h = sum_h + sum_gap;
  int gaps[VStackLayout::kMaxItems]{};
  int eff_sum_gap = 0;
  if (natural_h <= band_h || sum_gap <= sum_min_gap) {
    for (int i = 1; i < n; ++i) {
      gaps[i] = (items[i].gap_before > 0) ? items[i].gap_before : 0;
      eff_sum_gap += gaps[i];
    }
  } else {
    out.compressed = true;
    const int flex_budget = band_h - sum_h - sum_min_gap;
    const int flex_total = sum_gap - sum_min_gap;
    for (int i = 1; i < n; ++i) {
      const int pref = (items[i].gap_before > 0) ? items[i].gap_before : 0;
      const int eff_min = (items[i].min_gap >= 0)
                              ? ((items[i].min_gap > pref) ? pref : items[i].min_gap)
                              : ((pref > 2) ? 2 : pref);
      if (flex_budget <= 0) {
        gaps[i] = eff_min;
      } else {
        const int flex_i = pref - eff_min;
        gaps[i] = eff_min + (flex_i * flex_budget) / flex_total;
      }
      eff_sum_gap += gaps[i];
    }
  }

  out.total_h = sum_h + eff_sum_gap;
  int y = band_top;
  if (center && band_h > out.total_h) {
    const int pct = (top_weight_pct < 0) ? 0 : ((top_weight_pct > 100) ? 100 : top_weight_pct);
    y = band_top + ((band_h - out.total_h) * pct) / 100;
  }
  for (int i = 0; i < n; ++i) {
    if (i > 0) y += gaps[i];
    const int ih = (items[i].h > 0) ? items[i].h : 0;
    out.top[i] = y;
    out.cy[i] = y + ih / 2;
    out.bot[i] = y + ih;
    y += ih;
  }
  return out;
}

// ==============================================================================
// Anchored Vertical Volume HUD Popover Geometry (D-120 / D-121)
// Pure C++20 solver shared by Remote Control and Music across all 9 canonical
// panels: floats frameless frosted-glass circular orbs (Mute, +, -) directly
// above the bottom-right mode-bar Speaker slot over a dimmed canvas, with
// generous ergonomic spacing on roomy panels and bezel-adaptive % / "Muted" readout.
// ==============================================================================
struct VolumePopoverGeom {
  int w{466};
  int h{466};
  int scale_milli{1000};
  int anchor_x{359};
  int pop_cx{345};
  int pop_x0{307};
  int pop_y0{46};
  int pop_w{77};
  int pop_h{277};
  int scrim_y1{338};
  int backdrop_y1{330};
  int hdr_x{293};
  int hdr_cy{190};
  bool hdr_beside{false};
  int orb_r{38};
  int orb_pad{0};
  int mute_r{31};
  int mute_pad{0};
  int mute_cy{84};
  int up_cy{190};
  int down_cy{284};
  bool has_hdr{false};
  bool has_mute{false};
  bool has_step{false};
};

struct VolumePopoverWidgetIds {
  uint16_t backdrop{WidgetId::NONE};
  uint16_t mute{WidgetId::NONE};
  uint16_t vol_up{WidgetId::NONE};
  uint16_t vol_down{WidgetId::NONE};
};

inline constexpr VolumePopoverGeom compute_volume_popover_geom(
    int w, int h, bool round, bool wearable, int ppi,
    int bar_count, bool has_step, bool has_mute, bool has_hdr,
    int corner_r = -1, int view_scale_pct = 0, int is_stationary_override = -1) noexcept {
  VolumePopoverGeom g{};
  g.w = w;
  g.h = h;
  g.has_hdr = has_hdr;
  g.has_mute = has_mute;
  g.has_step = has_step;

  const auto ly = compute_panel_layout(
      w, h, round, wearable, ppi, corner_r, view_scale_pct, is_stationary_override);
  const int s = ly.scale_milli;
  g.scale_milli = s;

  const bool eff_stat = resolve_is_stationary_for(w, h, ppi, round, is_stationary_override);
  const int eff_vs = resolve_view_scale_pct_for(w, h, ppi, round, view_scale_pct, eff_stat);
  const int eff_bar = std::clamp(bar_count, 3, 4);
  int slot_xs[kMaxDockSlots]{};
  compute_mode_bar_slot_xs(eff_bar, w, round, slot_xs, h, ppi, ly.corner_r, eff_vs, eff_stat);
  g.anchor_x = slot_xs[eff_bar - 1];

  const int min_hit = mm_to_px_for(kHitFloorPrimaryMm, ppi);
  const int min_row = std::min(min_row_hit_px_for(ppi), ly.slot5_h);

  g.scrim_y1 = std::max(0, ly.app_dock_y - ly.dock_r - dp_px_for(4, s));
  g.backdrop_y1 = std::max(0, ly.app_dock_y - ly.dock_hit_r - 2);
  const int bot_lim = std::min(g.backdrop_y1 - 1, ly.app_dock_y - ly.dock_r - dp_px_for(10, s));
  const int top_min = round ? std::max(dp_px_for(12, s), (h * 5) / 100) : dp_px_for(16, s);

  const int btn_cnt = (has_mute ? 1 : 0) + (has_step ? 2 : 0);
  if (btn_cnt == 0) {
    return g;
  }

  const int hdr_h = std::max(16, dp_px_for(22, s));
  const int base_hdr_gap = std::max(6, dp_px_for(10, s));
  const int ideal_d = std::max(min_hit, dp_px_for(76, s));
  const auto calc_mute_d = [&](int d) -> int {
    if (!has_step) return d;
    return std::clamp((d * 82 + 50) / 100, std::min(min_row, d), d);
  };
  const int ideal_step_gap = std::max(8, dp_px_for(18, s));
  const int ideal_mute_gap = std::max(ideal_step_gap + dp_px_for(8, s), dp_px_for(30, s));
  const int min_gap = (round && h < 400) ? std::max(6, dp_px_for(8, s)) : std::max(8, dp_px_for(10, s));
  const int ideal_lift = round ? dp_px_for(6, s) : dp_px_for(20, s);
  const int min_lift = dp_px_for(4, s);
  const int avail = std::max(36, bot_lim - top_min);

  const auto solve = [&](bool beside) -> VolumePopoverGeom {
    VolumePopoverGeom r = g;
    r.hdr_beside = beside;
    int hdr_gap = base_hdr_gap;
    int hdr_block = (has_hdr && !beside) ? (hdr_h + hdr_gap) : 0;
    int lift = ideal_lift;
    int step_gap = ideal_step_gap;
    int mute_gap = ideal_mute_gap;
    int orb_d = ideal_d;
    int mute_d = calc_mute_d(orb_d);

    const auto total_h = [&]() -> int {
      const int sg = has_step ? step_gap : 0;
      const int mg = (has_mute && has_step) ? mute_gap : 0;
      const int btns_h = (has_step ? (2 * orb_d) : 0) + (has_mute ? mute_d : 0);
      return hdr_block + btns_h + sg + mg + lift;
    };

    int over = total_h() - avail;
    if (over > 0) {
      const int cut_lift = std::min(over, std::max(0, lift - min_lift));
      lift -= cut_lift;
      over -= cut_lift;
    }
    if (over > 0 && has_mute && has_step) {
      const int cut_mute = std::min(over, std::max(0, mute_gap - step_gap));
      mute_gap -= cut_mute;
      over -= cut_mute;
    }
    if (over > 0 && btn_cnt > 1) {
      const int gap_cnt = btn_cnt - 1;
      const int cut_each = std::min((over + gap_cnt - 1) / gap_cnt, std::max(0, step_gap - min_gap));
      if (has_step) step_gap -= cut_each;
      if (has_mute && has_step) mute_gap -= cut_each;
      over = total_h() - avail;
    }
    if (over > 0 && has_hdr && !beside) {
      const int cut_hg = std::min(over, std::max(0, hdr_gap - dp_px_for(4, s)));
      hdr_gap -= cut_hg;
      hdr_block = hdr_h + hdr_gap;
      over = total_h() - avail;
    }
    if (over > 0) {
      const int sg = has_step ? step_gap : 0;
      const int mg = (has_mute && has_step) ? mute_gap : 0;
      const int avail_btns = std::max(24 * btn_cnt, avail - hdr_block - sg - mg - lift);
      if (has_step && has_mute) {
        orb_d = std::clamp((avail_btns * 100) / 282, std::min(min_row, ideal_d), ideal_d);
      } else {
        orb_d = std::clamp(avail_btns / btn_cnt, std::min(min_row, ideal_d), ideal_d);
      }
      mute_d = calc_mute_d(orb_d);
    }

    r.orb_r = std::max(12, orb_d / 2);
    orb_d = 2 * r.orb_r;
    r.mute_r = has_mute ? std::max(10, mute_d / 2) : r.orb_r;
    if (has_step && has_mute && r.mute_r >= r.orb_r && r.orb_r > 12) {
      r.mute_r = r.orb_r - 1;
    }

    if (has_step) {
      r.down_cy = bot_lim - lift - r.orb_r;
      r.up_cy = r.down_cy - orb_d - step_gap;
      r.mute_cy = r.up_cy - r.orb_r - mute_gap - r.mute_r;
    } else {
      r.mute_cy = bot_lim - lift - r.mute_r;
      r.up_cy = r.mute_cy;
      r.down_cy = r.mute_cy;
    }

    const int top_orb_cy = has_mute ? r.mute_cy : r.up_cy;
    const int top_r = has_mute ? r.mute_r : r.orb_r;
    const int bot_orb_cy = has_step ? r.down_cy : r.mute_cy;
    const int bot_r = has_step ? r.orb_r : r.mute_r;
    const int col_r = has_step ? r.orb_r : r.mute_r;
    const int margin = dp_px_for(8, s);

    const auto max_cx_for = [&](int cy, int rad) -> int {
      if (round) {
        const int r_safe = w / 2 - margin - rad;
        const int dy = (cy > h / 2) ? (cy - h / 2) : (h / 2 - cy);
        if (dy >= r_safe) return w / 2;
        return w / 2 + isqrt_floor_int(r_safe * r_safe - dy * dy);
      }
      const int bspan = band_safe_span_for(cy, 2 * rad, w, h, false, wearable, margin, ly.corner_r);
      return (w + bspan) / 2 - rad;
    };

    int lim_r = std::min(max_cx_for(top_orb_cy, top_r), max_cx_for(bot_orb_cy, bot_r));
    if (has_step && has_mute) {
      lim_r = std::min(lim_r, max_cx_for(r.up_cy, r.orb_r));
    }
    const int lim_l = w - lim_r;
    r.pop_cx = (lim_l <= lim_r) ? std::clamp(r.anchor_x, lim_l, lim_r) : (w / 2);

    if (beside) {
      r.hdr_cy = has_step ? r.up_cy : r.mute_cy;
      r.hdr_x = r.pop_cx - col_r - dp_px_for(14, s);
    } else {
      r.hdr_cy = top_orb_cy - top_r - hdr_gap - hdr_h / 2;
      r.hdr_x = r.pop_cx;
    }

    int max_orb_pad = has_step ? std::min(dp_px_for(4, s), std::max(0, (step_gap - 1) / 2)) : dp_px_for(4, s);
    max_orb_pad = std::min(max_orb_pad, std::max(0, (r.backdrop_y1 - 1) - (bot_orb_cy + bot_r)));
    if (!has_mute) {
      max_orb_pad = std::min(max_orb_pad, std::max(0, r.up_cy - r.orb_r));
    }
    max_orb_pad = std::min(max_orb_pad, std::max(0, r.pop_cx - r.orb_r));
    max_orb_pad = std::min(max_orb_pad, std::max(0, (w - 1) - (r.pop_cx + r.orb_r)));
    const int raw_od = 2 * r.orb_r + 1;
    const int need_op = (raw_od < min_hit) ? ((min_hit - raw_od + 1) / 2) : 0;
    const int pref_op = (step_gap >= 10) ? dp_px_for(2, s) : 0;
    r.orb_pad = std::min(max_orb_pad, std::max(need_op, pref_op));

    int max_mp = has_step ? std::max(0, mute_gap - r.orb_pad - 1) : dp_px_for(4, s);
    max_mp = std::min(max_mp, std::max(0, r.mute_cy - r.mute_r));
    max_mp = std::min(max_mp, std::max(0, r.pop_cx - r.mute_r));
    max_mp = std::min(max_mp, std::max(0, (w - 1) - (r.pop_cx + r.mute_r)));
    if (!has_step) {
      max_mp = std::min(max_mp, std::max(0, (r.backdrop_y1 - 1) - (r.mute_cy + r.mute_r)));
    }
    const int raw_md = 2 * r.mute_r + 1;
    const int need_mp = (raw_md < min_hit) ? ((min_hit - raw_md + 1) / 2) : 0;
    const int pref_mp = std::min(dp_px_for(4, s), (mute_gap >= 10) ? dp_px_for(2, s) : 0);
    r.mute_pad = std::min(max_mp, std::max(need_mp, pref_mp));

    r.pop_x0 = r.pop_cx - col_r;
    r.pop_w = 2 * col_r + 1;
    const int top_vis = (has_hdr && !beside)
                            ? std::min(top_orb_cy - top_r, r.hdr_cy - hdr_h / 2 - dp_px_for(2, s))
                            : (top_orb_cy - top_r);
    r.pop_y0 = std::max(0, top_vis);
    r.pop_h = (bot_orb_cy + bot_r + 1) - r.pop_y0;
    return r;
  };

  VolumePopoverGeom res = solve(false);
  if (has_hdr) {
    const int hdr_hw = dp_px_for(30, s);
    const int hdr_hh = hdr_h / 2;
    const int hy_top = res.hdr_cy - hdr_hh;
    const bool top_ok =
        (hy_top >= dp_px_for(8, s)) &&
        is_inside_bezel_for(res.hdr_x - hdr_hw, hy_top, w, h, round, wearable, 6, ly.corner_r) &&
        is_inside_bezel_for(res.hdr_x + hdr_hw, hy_top, w, h, round, wearable, 6, ly.corner_r) &&
        is_inside_bezel_for(res.hdr_x - hdr_hw, res.hdr_cy + hdr_hh, w, h, round, wearable, 6, ly.corner_r) &&
        is_inside_bezel_for(res.hdr_x + hdr_hw, res.hdr_cy + hdr_hh, w, h, round, wearable, 6, ly.corner_r);
    if (!top_ok || (round && res.pop_y0 < top_min)) {
      res = solve(true);
    }
  }
  return res;
}

inline constexpr void compute_volume_popover_dirty_band(
    const VolumePopoverGeom &g, int &out_y0, int &out_y1) noexcept {
  const int pad = dp_px_for(4, g.scale_milli);
  out_y0 = std::max(0, g.pop_y0 - pad);
  out_y1 = std::min(g.h - 1, std::min(g.scrim_y1 - 1, g.pop_y0 + g.pop_h + pad));
  if (out_y1 < out_y0) {
    out_y0 = 0;
    out_y1 = std::max(0, g.h - 1);
  }
}

inline void register_volume_popover_hits(
    FrameHitTable &ht, const VolumePopoverGeom &g, const VolumePopoverWidgetIds &wids) {
  // Carve dismiss backdrop rects outside the padded interactive envelope so Pass-1
  // backdrop hits never swallow Pass-2 >= 7.0 mm (D-019) hit_pad halos.
  const int top_cy = g.has_mute ? g.mute_cy : g.up_cy;
  const int top_r = g.has_mute ? (g.mute_r + g.mute_pad) : (g.orb_r + g.orb_pad);
  const int bot_cy = g.has_step ? g.down_cy : g.mute_cy;
  const int bot_r = g.has_step ? (g.orb_r + g.orb_pad) : (g.mute_r + g.mute_pad);
  const int col_r = g.has_step
                        ? std::max(g.orb_r + g.orb_pad, g.has_mute ? (g.mute_r + g.mute_pad) : 0)
                        : (g.mute_r + g.mute_pad);
  const int x0 = std::max(0, g.pop_cx - col_r);
  const int x1 = std::min(g.w, g.pop_cx + col_r + 1);
  const int y0 = std::max(0, top_cy - top_r);
  const int y1 = std::min(g.backdrop_y1, bot_cy + bot_r + 1);
  const int by1 = std::max(y1, g.backdrop_y1);

  if (wids.backdrop != WidgetId::NONE) {
    if (y0 > 0) {
      ht.add_rect(0, 0, g.w, y0, wids.backdrop, kHitTap, 0);
    }
    if (by1 > y1) {
      ht.add_rect(0, y1, g.w, by1 - y1, wids.backdrop, kHitTap, 1);
    }
    if (x0 > 0 && y1 > y0) {
      ht.add_rect(0, y0, x0, y1 - y0, wids.backdrop, kHitTap, 2);
    }
    if (g.w > x1 && y1 > y0) {
      ht.add_rect(x1, y0, g.w - x1, y1 - y0, wids.backdrop, kHitTap, 3);
    }
  }
  if (g.has_mute && g.mute_r > 0 && wids.mute != WidgetId::NONE) {
    ht.add_circle(g.pop_cx, g.mute_cy, g.mute_r,
                  wids.mute, kHitTap | kHitCircle, 0, g.mute_pad);
  }
  if (g.has_step && g.orb_r > 0) {
    if (wids.vol_up != WidgetId::NONE) {
      ht.add_circle(g.pop_cx, g.up_cy, g.orb_r,
                    wids.vol_up, kHitTap | kHitCircle, 0, g.orb_pad);
    }
    if (wids.vol_down != WidgetId::NONE) {
      ht.add_circle(g.pop_cx, g.down_cy, g.orb_r,
                    wids.vol_down, kHitTap | kHitCircle, 0, g.orb_pad);
    }
  }
}

struct RemoteDpadGeom {
  int cx{233};
  int cy{167};
  int r_in{51};
  int r_out{147};
  int ok_r{43};
  int arr_mid{99};
  int hit_radial{86};
  int hit_tangent{71};
  int outer_pad{10};
  int mode_bar_top{328};
  int spare_top_px{20};
  int hdr_y{48};
  bool show_header{false};
};

inline constexpr RemoteDpadGeom compute_remote_dpad_geom(
    int w, int h, bool round, int ppi = LATTER_PANEL_PPI,
    int corner_r = -1, int view_scale_pct = 0, bool is_stationary = false) noexcept {
  RemoteDpadGeom g{};
  const auto ly = compute_panel_layout(w, h, round, false, ppi, corner_r, view_scale_pct, is_stationary);
  const int s = ly.scale_milli;
  const int eff_vs = resolve_view_scale_pct_for(w, h, ppi, round, view_scale_pct, is_stationary);
  const int eff_cr = (corner_r >= 0) ? corner_r : default_corner_r_for(w, round, false);
  const UiDisplaySpec spec{w, h, ppi, round, eff_cr, eff_vs, is_stationary};
  const AutoFontSizes fonts = compute_auto_font_sizes(spec);

  const int mode_bar_zone_top = ly.app_dock_y - ly.dock_r - dp_px_for(14, s);
  g.mode_bar_top = std::min(ly.app_dock_y - ly.dock_hit_r, mode_bar_zone_top);

  const int margin = dp_px_for(10, s);
  const int sw_vis_h = std::max(
      std::max(dp_px_for(20, s), fonts.small + dp_px_for(6, s)),
      inline_icon_px_for(fonts.small));
  // Bottom selector pill [mdi:power] Device Name ▾ right above the mode bar (D-115 / D-120; Area/Music parity).
  g.show_header = true;
  g.hdr_y = compute_context_switcher_y(g.mode_bar_top, h, round, fonts.small, s);
  const int pill_half_span = (sw_vis_h + 1) / 2 + dp_px_for(4, s);
  const int top_bound = dp_px_for(10, s);
  const int bot_bound = std::max(top_bound + 24, g.hdr_y - pill_half_span - 2);

  g.cx = w / 2;
  g.outer_pad = round ? std::max(6, dp_px_for(8, s)) : std::max(8, dp_px_for(10, s));
  g.cy = (top_bound + bot_bound) / 2;

  const int max_r_v = ((bot_bound - top_bound) / 2) - g.outer_pad;
  const int max_r_h = (w / 2) - margin - g.outer_pad;
  int max_r = std::max(1, std::min(max_r_v, max_r_h));
  if (round) {
    const int dy_c = (g.cy > h / 2) ? (g.cy - h / 2) : (h / 2 - g.cy);
    const int max_r_round = (w / 2) - 6 - dy_c;
    if (max_r_round < max_r) max_r = std::max(1, max_r_round);
  }
  const int min_r = std::min(64, max_r);
  const int cap_r = dp_px_for(200, s);
  g.r_out = std::clamp(max_r, min_r, std::max(min_r, cap_r));
  while (g.r_out > 1) {
    const int dr = (g.r_out * 707 + 500) / 1000;
    const bool ok =
        is_inside_bezel_for(g.cx, g.cy - g.r_out, w, h, round, false, 4, eff_cr) &&
        is_inside_bezel_for(g.cx + dr, g.cy - dr, w, h, round, false, 4, eff_cr) &&
        is_inside_bezel_for(g.cx - dr, g.cy - dr, w, h, round, false, 4, eff_cr) &&
        is_inside_bezel_for(g.cx + dr, g.cy + dr, w, h, round, false, 4, eff_cr) &&
        is_inside_bezel_for(g.cx - dr, g.cy + dr, w, h, round, false, 4, eff_cr);
    if (ok) break;
    --g.r_out;
  }

  const int min_r_in = std::min(34, std::max(1, g.r_out / 2));
  g.r_in = std::clamp((g.r_out * 35 + 50) / 100, min_r_in, dp_px_for(68, s));
  const int min_ok_r = std::min(26, std::max(1, g.r_in - 2));
  g.ok_r = std::max(min_ok_r, g.r_in - dp_px_for(8, s));
  g.arr_mid = (g.r_in + g.r_out) / 2;
  const int ring_t = g.r_out - g.r_in;
  g.hit_radial = (ring_t > 20) ? (ring_t - 10) : ring_t;
  g.hit_tangent = (g.r_in * 14) / 10;

  g.spare_top_px = g.cy - g.r_out;
  return g;
}

inline constexpr RemoteDpadGeom compute_remote_dpad_geom(const UiDisplaySpec &spec) noexcept {
  return compute_remote_dpad_geom(spec.w, spec.h, spec.is_round, spec.ppi,
                                  spec.corner_r, spec.view_scale_pct, spec.is_stationary);
}

inline constexpr uint16_t resolve_remote_dpad_widget(int tx, int ty, const RemoteDpadGeom &g) noexcept {
  const int dx = tx - g.cx;
  const int dy = ty - g.cy;
  const int d2 = dx * dx + dy * dy;
  const int r_min = g.r_in;
  const int r_max = g.r_out + g.outer_pad;
  if (d2 < r_min * r_min || d2 > r_max * r_max) return WidgetId::NONE;
  const int adx = (dx < 0) ? -dx : dx;
  const int ady = (dy < 0) ? -dy : dy;
  if (adx >= ady) {
    return (dx < 0) ? WidgetId::REMOTE_DPAD_LEFT : WidgetId::REMOTE_DPAD_RIGHT;
  }
  return (dy < 0) ? WidgetId::REMOTE_DPAD_UP : WidgetId::REMOTE_DPAD_DOWN;
}

// ==============================================================================
// Dedicated Cameras App Layout & Uncropped Video Geometry (D-066)
// ==============================================================================
struct CameraRect {
  int x0{0};
  int y0{0};
  int w{0};
  int h{0};
  constexpr int x1() const noexcept { return x0 + w - 1; }
  constexpr int y1() const noexcept { return y0 + h - 1; }
  constexpr int cx() const noexcept { return x0 + w / 2; }
  constexpr int cy() const noexcept { return y0 + h / 2; }
};

struct CameraGridGeom {
  CameraRect frame{};
  CameraRect tiles[4]{};
  int title_y{34};
  int pager_y{34};
  int mode_bar_cy{398};
  int mode_bar_r{28};
};

inline constexpr CameraRect compute_video_display_rect(
    const CameraRect &bounds, int src_w, int src_h, bool fill) noexcept {
  if (bounds.w <= 0 || bounds.h <= 0) return bounds;
  if (src_w <= 0 || src_h <= 0) return bounds;
  if (fill) return bounds;
  const int64_t lhs = static_cast<int64_t>(bounds.w) * static_cast<int64_t>(src_h);
  const int64_t rhs = static_cast<int64_t>(bounds.h) * static_cast<int64_t>(src_w);
  int dst_w = bounds.w;
  int dst_h = bounds.h;
  if (lhs > rhs) {
    dst_w = static_cast<int>((rhs + (src_h / 2)) / src_h);
  } else {
    dst_h = static_cast<int>((lhs + (src_w / 2)) / src_w);
  }
  if (dst_w < 1) dst_w = 1;
  if (dst_h < 1) dst_h = 1;
  CameraRect r{};
  r.w = dst_w;
  r.h = dst_h;
  r.x0 = bounds.x0 + (bounds.w - dst_w) / 2;
  r.y0 = bounds.y0 + (bounds.h - dst_h) / 2;
  return r;
}

inline constexpr CameraRect compute_uncropped_video_viewport(
    int panel_w, int panel_h, bool round, bool fill) noexcept {
  if (round && !fill) {
    const int r_safe = (panel_w < panel_h ? panel_w : panel_h) / 2 - 8;
    int w = (r_safe * 171) / 100;
    if (w > panel_w - 16) w = panel_w - 16;
    w = (w > 16) ? (w & ~15) : 16;
    int h = (w * 9) / 16;
    h = (h > 16) ? ((h + 15) & ~15) : 16;
    if (h > panel_h - 32) h = panel_h - 32;
    return CameraRect{(panel_w - w) / 2, (panel_h - h) / 2, w, h};
  }
  return CameraRect{0, 0, panel_w, panel_h};
}

inline constexpr CameraGridGeom compute_camera_grid_geom(
    int w, int h, bool round, bool wearable, int ppi,
    int corner_r = -1, int view_scale_pct = 0, int is_stationary_override = -1,
    bool has_pager = false) noexcept {
  (void)has_pager;
  CameraGridGeom g{};
  const auto ly = compute_panel_layout(
      w, h, round, wearable, ppi, corner_r, view_scale_pct, is_stationary_override);
  g.title_y = ly.hdr_y;
  g.mode_bar_cy = ly.app_dock_y;
  g.mode_bar_r = ly.dock_r;

  const int s = ly.scale_milli;
  // D-116: Aspect-ratio-preserving zero-frame 2x2 video grid ("happy medium"):
  // - Always sits strictly above the bottom mode bar (`bot_lim`) across all 9 geometries.
  // - Round panels (Pocket 466R, Mini 360R): full-width near-16:9 equator band (`h = 58.5% * w`,
  //   ~1.71:1) bottom-aligned to `bot_lim`, preserving ~97% of 16:9 FOV with zero mode-bar occlusion
  //   and a clean upper crescent for the floating `[‹ 1/2 ›]` pager.
  // - Rect/square panels: cap height to `75% * w` (4:3, ~1.33:1) on portrait panels (`w < h`:
  //   Remote 320x480 -> 320x240 centered, Wrist 410x502 -> 410x306 centered clearing R=116 corners)
  //   and `80% * w` (>= 1.25:1) on square/landscape panels, aligning `frame_h` to a 16 px MCU
  //   boundary on 16-aligned rect panels (Desk 720x560, Mobile 480x352, Remote 320x240) so
  //   MJPEG grid frames match `resolve_camera_stream_dims()` 1:1 with zero scaling/edge-rep stall.
  const int bot_lim = std::clamp(ly.app_dock_y - ly.dock_r - dp_px_for(8, s), 80, h);
  int frame_h = bot_lim;
  int frame_y0 = 0;
  if (round) {
    const int max_rnd_h = std::max(80, bot_lim - dp_px_for(12, s));
    const int target_h = (w * 585) / 1000;
    frame_h = std::max(80, std::min(max_rnd_h, target_h) & ~1);
    frame_y0 = std::max(0, bot_lim - frame_h);
  } else {
    const int max_h = (w < h) ? ((w * 75) / 100) : ((w * 80) / 100);
    if (bot_lim > max_h) {
      frame_h = std::max(80, max_h & ~1);
    }
    if ((w & 15) == 0 && frame_h >= 128) {
      frame_h = std::max(80, frame_h & ~15);
    }
    if (w < h && bot_lim > frame_h) {
      frame_y0 = (bot_lim - frame_h) / 2;
    }
  }
  g.frame = CameraRect{0, frame_y0, w, frame_h};

  const int half_w = w / 2;
  const int half_h = frame_h / 2;
  g.tiles[0] = CameraRect{0, frame_y0, half_w, half_h};
  g.tiles[1] = CameraRect{half_w, frame_y0, w - half_w, half_h};
  g.tiles[2] = CameraRect{0, frame_y0 + half_h, half_w, frame_h - half_h};
  g.tiles[3] = CameraRect{half_w, frame_y0 + half_h, w - half_w, frame_h - half_h};
  g.pager_y = g.title_y;
  return g;
}

}  // namespace latter_ui
