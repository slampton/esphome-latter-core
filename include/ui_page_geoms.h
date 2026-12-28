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

// Registers pixel-exact non-overlapping sub-regions for the Home Activity Card
inline void register_home_activity_hit_regions(FrameHitTable &hits, int cx, int card_cy,
                                               int card_w, int card_h,
                                               bool two_rows_rendered, bool has_drop,
                                               int top_slot, int bot_slot,
                                               int act_col_w, int drop_col_w) {
  if (card_w <= 0 || card_h <= 0 || top_slot < 0) return;
  const int card_x0 = cx - (card_w / 2);
  const int card_y0 = card_cy - (card_h / 2);
  const int eff_drop_w = (has_drop && drop_col_w > 0) ? drop_col_w : 0;
  const int eff_act_w = (act_col_w > 0) ? act_col_w : 0;
  const int body_w = (card_w - eff_drop_w - eff_act_w > 1) ? (card_w - eff_drop_w - eff_act_w) : 1;
  const int act_x0 = card_x0 + body_w;
  const int drop_x0 = card_x0 + card_w - eff_drop_w;
  constexpr uint8_t kFlags = kHitTap;

  if (two_rows_rendered && bot_slot >= 0) {
    const int row0_h = card_h / 2;
    const int row1_y0 = card_y0 + row0_h;
    const int row1_h = card_h - row0_h;
    hits.add_rect(card_x0, card_y0, body_w, row0_h, WidgetId::HOME_ACT_ROW_0, kFlags,
                  static_cast<int16_t>(top_slot));
    if (eff_act_w > 0) {
      hits.add_rect(act_x0, card_y0, eff_act_w, row0_h, WidgetId::HOME_ACT_ACTION_0, kFlags,
                    static_cast<int16_t>(top_slot));
    }
    hits.add_rect(card_x0, row1_y0, body_w, row1_h, WidgetId::HOME_ACT_ROW_1, kFlags,
                  static_cast<int16_t>(bot_slot));
    if (eff_act_w > 0) {
      hits.add_rect(act_x0, row1_y0, eff_act_w, row1_h, WidgetId::HOME_ACT_ACTION_1, kFlags,
                    static_cast<int16_t>(bot_slot));
    }
  } else {
    hits.add_rect(card_x0, card_y0, body_w, card_h, WidgetId::HOME_ACT_ROW_0, kFlags,
                  static_cast<int16_t>(top_slot));
    if (eff_act_w > 0) {
      hits.add_rect(act_x0, card_y0, eff_act_w, card_h, WidgetId::HOME_ACT_ACTION_0, kFlags,
                    static_cast<int16_t>(top_slot));
    }
  }
  if (eff_drop_w > 0) {
    hits.add_rect(drop_x0, card_y0, eff_drop_w, card_h, WidgetId::HOME_ACT_EXPAND, kFlags, 0);
  }
}

struct HomeHubPillGeom {
  int cx{0};
  int cy{0};
  int w{0};
  int h{0};
  int hit_w{0};
  int hit_h{0};
};

inline constexpr int compute_action_pill_row(
    int count, int cy, int pill_h, int max_row_w, int max_btn_w, int gap,
    int screen_w, int screen_h, bool is_round, bool is_wearable, int ppi,
    HomeHubPillGeom *out_geoms, int inset = 14, int corner_r = -1,
    int view_scale_pct = 0, bool is_stationary = false) noexcept {
  if (count <= 0 || out_geoms == nullptr) return 0;
  const int cx = screen_w / 2;
  const int eff_vs = resolve_view_scale_pct_for(screen_w, screen_h, ppi, is_round, view_scale_pct, is_stationary);
  const int s = compute_ui_scale_milli(ppi, eff_vs, is_stationary, screen_w, screen_h);
  const int col_cap = dp_px_for(460, s);
  const int min_hit = mm_to_px_for(7.0f, ppi);
  const int eff_h = (pill_h > 24) ? pill_h : 24;
  const int hit_h = (eff_h > min_hit) ? eff_h : min_hit;
  const int safe_w = band_safe_span_for(cy, eff_h, screen_w, screen_h, is_round, is_wearable, inset, corner_r);
  const int desk_cap = (max_row_w > col_cap && screen_w > col_cap) ? col_cap : max_row_w;
  const int avail_w = (desk_cap < safe_w) ? desk_cap : safe_w;
  int eff_gap = (gap > 2) ? gap : 4;
  int bw = (avail_w - (count - 1) * eff_gap) / count;
  if (bw < 48 && count > 1) {
    eff_gap = 4;
    bw = (avail_w - (count - 1) * eff_gap) / count;
  }
  if (bw < 40) bw = 40;
  if (max_btn_w > 0 && bw > max_btn_w) bw = max_btn_w;
  const int total_w = count * bw + (count - 1) * eff_gap;
  const int x0 = cx - total_w / 2;
  const int hit_w = (count == 1 && bw < min_hit) ? ((min_hit < safe_w) ? min_hit : safe_w) : bw;
  for (int i = 0; i < count; ++i) {
    const int bcx = x0 + i * (bw + eff_gap) + bw / 2;
    out_geoms[i] = HomeHubPillGeom{bcx, cy, bw, eff_h, hit_w, hit_h};
  }
  return count;
}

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

inline constexpr bool home_hub_uses_two_rows(
    int count, int content_top, int content_bot,
    int screen_w, int screen_h, bool is_round, bool is_wearable, int ppi,
    int corner_r = -1, int view_scale_pct = 0, bool is_stationary = false) noexcept {
  if (count > 4) return true;
  if (count < 4) return false;
  const int eff_vs = resolve_view_scale_pct_for(screen_w, screen_h, ppi, is_round, view_scale_pct, is_stationary);
  const int s = compute_ui_scale_milli(ppi, eff_vs, is_stationary, screen_w, screen_h);
  const int avail_h = (content_bot - content_top > 140) ? (content_bot - content_top) : 140;
  const int min_hit = mm_to_px_for(7.0f, ppi);
  const int gap = std::max(6, dp_px_for(8, s));
  const int est_row_y = content_bot - avail_h / 4;
  const int est_h = std::max(38, dp_px_for(46, s));
  const int single_safe = band_safe_span_for(est_row_y, est_h, screen_w, screen_h, is_round, is_wearable, 14, corner_r);
  const int thr = (min_hit < 72) ? min_hit : 72;
  return ((single_safe - 3 * gap) / 4) < thr;
}

inline constexpr int compute_home_hub_pill_deck(
    int count, int deck_top, int content_bot,
    int screen_w, int screen_h, bool is_round, bool is_wearable, int ppi,
    bool two_rows, HomeHubPillGeom *out_geoms, int corner_r = -1,
    int view_scale_pct = 0, bool is_stationary = false) noexcept {
  if (count <= 0 || out_geoms == nullptr) return 0;
  const int cx = screen_w / 2;
  const int eff_vs = resolve_view_scale_pct_for(screen_w, screen_h, ppi, is_round, view_scale_pct, is_stationary);
  const int s = compute_ui_scale_milli(ppi, eff_vs, is_stationary, screen_w, screen_h);
  const int col_cap = dp_px_for(460, s);
  const int deck_h = (content_bot - deck_top > 40) ? (content_bot - deck_top) : 40;
  const int min_hit = mm_to_px_for(7.0f, ppi);
  const int gap = std::max(6, dp_px_for(8, s));

  if (two_rows && count >= 4) {
    const int row_stride = deck_h / 2;
    int pill_h = row_stride - 5;
    if (pill_h < 30) pill_h = 30;
    const int max_ph = dp_px_for(46, s);
    if (pill_h > max_ph) pill_h = max_ph;
    const int cap_hit_h = (min_hit < row_stride) ? min_hit : row_stride;
    const int hit_h = (pill_h > cap_hit_h) ? pill_h : cap_hit_h;
    const int top_cnt = (count + 1) / 2;
    const int bot_cnt = count - top_cnt;
    const int row_cnts[2] = {top_cnt, bot_cnt};
    int idx = 0;
    for (int r = 0; r < 2; ++r) {
      const int rc = row_cnts[r];
      if (rc <= 0) continue;
      const int row_cy = deck_top + r * row_stride + row_stride / 2;
      const int safe_w = band_safe_span_for(row_cy, pill_h, screen_w, screen_h, is_round, is_wearable, 14, corner_r);
      const int max_rw = std::min(col_cap, dp_px_for(340, s));
      const int row_w = (max_rw < safe_w) ? max_rw : safe_w;
      const int raw_pw = (row_w - (rc - 1) * gap) / rc;
      const int pill_w = (raw_pw > 44) ? raw_pw : 44;
      const int total_w = rc * pill_w + (rc - 1) * gap;
      const int x_left = cx - total_w / 2;
      const int hit_w = (rc == 1 && pill_w < min_hit) ? min_hit : pill_w;
      for (int c = 0; c < rc; ++c) {
        const int pcx = x_left + c * (pill_w + gap) + pill_w / 2;
        out_geoms[idx++] = HomeHubPillGeom{pcx, row_cy, pill_w, pill_h, hit_w, hit_h};
      }
    }
    return idx;
  }

  const int row_cy = deck_top + deck_h / 2;
  int pill_h = deck_h - 8;
  const int min_ph = 36;
  const int max_ph = action_pill_std_h(s);
  if (pill_h < min_ph) pill_h = min_ph;
  if (pill_h > max_ph) pill_h = max_ph;
  const int cap_hit_h = (min_hit < deck_h) ? min_hit : deck_h;
  const int hit_h = (pill_h > cap_hit_h) ? pill_h : cap_hit_h;
  const int safe_w = band_safe_span_for(row_cy, pill_h, screen_w, screen_h, is_round, is_wearable, 12, corner_r);
  if (count == 1) {
    const int max_single_w = action_pill_std_w(s);
    int pill_w = (max_single_w < safe_w) ? max_single_w : safe_w;
    if (pill_w < 64) pill_w = 64;
    const int hit_w = (pill_w > min_hit) ? pill_w : ((min_hit < safe_w) ? min_hit : pill_w);
    out_geoms[0] = HomeHubPillGeom{cx, row_cy, pill_w, pill_h, hit_w, hit_h};
    return 1;
  }

  const int max_rw = std::min(col_cap, dp_px_for(344, s));
  const int row_w = (max_rw < safe_w) ? max_rw : safe_w;
  const int raw_pw = (row_w - (count - 1) * gap) / count;
  const int pill_w = (raw_pw > 44) ? raw_pw : 44;
  const int total_w = count * pill_w + (count - 1) * gap;
  const int x_left = cx - total_w / 2;
  for (int i = 0; i < count; ++i) {
    const int pcx = x_left + i * (pill_w + gap) + pill_w / 2;
    out_geoms[i] = HomeHubPillGeom{pcx, row_cy, pill_w, pill_h, pill_w, hit_h};
  }
  return count;
}

inline void register_home_hub_pill_deck_hits(
    FrameHitTable &hits, uint16_t base_widget_id,
    const int *codes, const HomeHubPillGeom *geoms, int count) {
  if (codes == nullptr || geoms == nullptr || count <= 0) return;
  for (int i = 0; i < count; ++i) {
    const int hw = (geoms[i].hit_w > geoms[i].w) ? geoms[i].hit_w : geoms[i].w;
    const int hh = (geoms[i].hit_h > geoms[i].h) ? geoms[i].hit_h : geoms[i].h;
    hits.add_centered_rect(geoms[i].cx, geoms[i].cy, hw, hh,
                           static_cast<uint16_t>(base_widget_id + codes[i]),
                           kHitTap, static_cast<int16_t>(codes[i]));
  }
}

inline void register_thermostat_stepper_hits(
    FrameHitTable &hits, bool show_setpoint_btns,
    int minus_cx, int plus_cx, int hero_cy, int btn_r, int btn_hit_r) {
  if (!show_setpoint_btns || btn_r <= 0) return;
  const int pad = (btn_hit_r > btn_r) ? (btn_hit_r - btn_r) : 0;
  hits.add_circle(minus_cx, hero_cy, btn_r, WidgetId::CLIMATE_MINUS_BTN,
                  kHitTap | kHitCircle, -1, pad);
  hits.add_circle(plus_cx, hero_cy, btn_r, WidgetId::CLIMATE_PLUS_BTN,
                  kHitTap | kHitCircle, 1, pad);
}

// ==============================================================================
// Music App Zero-Container Geometries (D-043 / D-048 / D-059 / D-072)
// ==============================================================================

inline void register_music_modal_backdrop_hits(
    FrameHitTable &ht, int w, int h, int bounds_x0, int bounds_y0, int bounds_w, int bounds_h) {
  const int x0 = std::clamp(bounds_x0, 0, w);
  const int y0 = std::clamp(bounds_y0, 0, h);
  const int x1 = std::clamp(bounds_x0 + bounds_w, x0, w);
  const int y1 = std::clamp(bounds_y0 + bounds_h, y0, h);
  if (y0 > 0) {
    ht.add_rect(0, 0, w, y0, WidgetId::MUSIC_TAKEOVER_BACKDROP, kHitTap, 0);
  }
  if (y1 < h) {
    ht.add_rect(0, y1, w, h - y1, WidgetId::MUSIC_TAKEOVER_BACKDROP, kHitTap, 1);
  }
  if (x0 > 0 && y1 > y0) {
    ht.add_rect(0, y0, x0, y1 - y0, WidgetId::MUSIC_TAKEOVER_BACKDROP, kHitTap, 2);
  }
  if (x1 < w && y1 > y0) {
    ht.add_rect(x1, y0, w - x1, y1 - y0, WidgetId::MUSIC_TAKEOVER_BACKDROP, kHitTap, 3);
  }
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

  const auto isqrt_i = [](int v) constexpr noexcept -> int {
    if (v <= 0) return 0;
    int lo = 0;
    int hi = (v < 46340) ? v : 46340;
    while (lo < hi) {
      const int mid = lo + ((hi - lo + 1) / 2);
      if (mid * mid <= v) {
        lo = mid;
      } else {
        hi = mid - 1;
      }
    }
    return lo;
  };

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
        return w / 2 + isqrt_i(r_safe * r_safe - dy * dy);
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

struct MusicScrubGeom {
  int w{466};
  int h{466};
  int cx{233};
  int min_hit{73};
  int bounds_x0{53};
  int bounds_y0{127};
  int bounds_w{360};
  int bounds_h{235};
  int hdr_title_y{52};
  int hdr_time_y{76};
  int hdr_max_w{272};
  int slider_x0{53};
  int slider_y0{127};
  int slider_w{360};
  int slider_h{73};
  int step_y0{208};
  int step_h{73};
  int step_vis_h{44};
  int step_back_x0{53};
  int step_fwd_x0{237};
  int step_btn_w{176};
  int mode_y0{289};
  int mode_h{73};
  int mode_vis_h{44};
  int shuf_x0{53};
  int rep_x0{176};
  int fav_x0{299};
  int mode_btn_w{114};
};

inline constexpr MusicScrubGeom compute_music_scrub_geom(
    int w, int h, bool round, bool wearable, int ppi,
    int corner_r = -1, int view_scale_pct = 0, int is_stationary_override = -1) noexcept {
  MusicScrubGeom g{};
  const auto ly = compute_panel_layout(
      w, h, round, wearable, ppi, corner_r, view_scale_pct, is_stationary_override);
  const int s = ly.scale_milli;
  g.w = w;
  g.h = h;
  g.cx = ly.cx;
  g.min_hit = mm_to_px_for(7.0f, ppi);

  g.hdr_title_y = ly.hdr_y;
  g.hdr_time_y = g.hdr_title_y + dp_px_for(24, s);
  g.hdr_max_w = std::max(120, safe_span_for(g.hdr_title_y, w, h, round, wearable, 18, ly.corner_r));

  const int gap_y = std::max(6, dp_px_for(8, s));
  const int gap_x = std::max(6, dp_px_for(8, s));
  const int row_h = std::max(g.min_hit, dp_px_for(64, s));
  const int body_h = 3 * row_h + 2 * gap_y;
  const int min_top = g.hdr_time_y + dp_px_for((round && h < 400) ? 14 : 22, s);
  const int max_top = std::max(min_top, h - body_h - dp_px_for((round && h < 400) ? 18 : 24, s));
  const int centered_top = (h - body_h) / 2 + ((round && h < 400) ? 0 : dp_px_for(12, s));
  const int body_y0 = std::clamp(centered_top, min_top, max_top);

  const int safe_w = band_safe_span_for(body_y0 + body_h / 2, body_h, w, h, round, wearable, 14, ly.corner_r);
  const int max_scrub_w = dp_px_for(376, s);
  const int min_span_w = std::min(safe_w, 3 * g.min_hit + 2 * gap_x);
  const int span_w = std::clamp(
      std::min(max_scrub_w, safe_w),
      std::max(160, min_span_w), std::max(160, std::min(safe_w, w - 16)));
  const int span_x0 = g.cx - span_w / 2;

  g.slider_x0 = span_x0;
  g.slider_y0 = body_y0;
  g.slider_w = span_w;
  g.slider_h = row_h;

  g.step_y0 = g.slider_y0 + row_h + gap_y;
  g.step_h = row_h;
  g.step_vis_h = std::clamp(dp_px_for(44, s), 34, row_h);
  g.step_btn_w = std::max(1, (span_w - gap_x) / 2);
  g.step_back_x0 = span_x0;
  g.step_fwd_x0 = span_x0 + span_w - g.step_btn_w;

  g.mode_y0 = g.step_y0 + row_h + gap_y;
  g.mode_h = row_h;
  g.mode_vis_h = std::clamp(dp_px_for(44, s), 34, row_h);
  g.mode_btn_w = std::max(1, (span_w - 2 * gap_x) / 3);
  g.shuf_x0 = span_x0;
  g.rep_x0 = span_x0 + (span_w - g.mode_btn_w) / 2;
  g.fav_x0 = span_x0 + span_w - g.mode_btn_w;

  g.bounds_x0 = span_x0;
  g.bounds_y0 = g.slider_y0;
  g.bounds_w = span_w;
  g.bounds_h = (g.mode_y0 + g.mode_h) - g.slider_y0;
  return g;
}

inline void register_music_scrub_hits(
    FrameHitTable &ht, const MusicScrubGeom &g, bool can_shuffle = true, bool can_repeat = true) {
  register_music_modal_backdrop_hits(ht, g.w, g.h, g.bounds_x0, g.bounds_y0, g.bounds_w, g.bounds_h);
  ht.add_rect(g.slider_x0, g.slider_y0, g.slider_w, g.slider_h,
              WidgetId::MUSIC_SCRUB_BAR, kHitTap | kHitHorizSlider);
  ht.add_rect(g.step_back_x0, g.step_y0, g.step_btn_w, g.step_h,
              WidgetId::MUSIC_SCRUB_STEP_BACK, kHitTap);
  ht.add_rect(g.step_fwd_x0, g.step_y0, g.step_btn_w, g.step_h,
              WidgetId::MUSIC_SCRUB_STEP_FWD, kHitTap);
  if (can_shuffle) {
    ht.add_rect(g.shuf_x0, g.mode_y0, g.mode_btn_w, g.mode_h,
                WidgetId::MUSIC_SHUFFLE_BTN, kHitTap);
  }
  if (can_repeat) {
    ht.add_rect(g.rep_x0, g.mode_y0, g.mode_btn_w, g.mode_h,
                WidgetId::MUSIC_REPEAT_BTN, kHitTap);
  }
  ht.add_rect(g.fav_x0, g.mode_y0, g.mode_btn_w, g.mode_h,
              WidgetId::MUSIC_FAVORITE_BTN, kHitTap);
}

struct MusicActionSheetGeom {
  int w{466};
  int h{466};
  int cx{233};
  int min_hit{73};
  int hdr_title_y{48};
  int hdr_max_w{258};
  int bounds_y0{72};
  int back_y{426};
  int back_hit_y0{404};
  int item_x0[5]{};
  int item_y0[5]{};
  int item_w[5]{};
  int item_h[5]{};
  int item_hit_pad[5]{};
  int item_vis_h{46};
  int item_count{5};
};

inline constexpr MusicActionSheetGeom compute_music_action_sheet_geom(
    int w, int h, bool round, bool wearable, int ppi, int count = 5,
    int corner_r = -1, int view_scale_pct = 0, int is_stationary_override = -1) noexcept {
  MusicActionSheetGeom g{};
  const auto ly = compute_panel_layout(
      w, h, round, wearable, ppi, corner_r, view_scale_pct, is_stationary_override);
  g.w = w;
  g.h = h;
  g.cx = ly.cx;
  g.min_hit = mm_to_px_for(7.0f, ppi);
  g.item_count = std::clamp(count, 1, 5);

  g.hdr_title_y = ly.hdr_y;
  g.hdr_max_w = std::max(120, safe_span_for(g.hdr_title_y, w, h, round, wearable, 18, ly.corner_r));
  g.back_y = ly.back_y;
  g.back_hit_y0 = std::max(0, ly.back_y - dp_px_for(24, ly.scale_milli));

  const int row_h = ly.slot5_h;
  const int uniform_w = ly.list_card_w;
  const int uniform_x0 = g.cx - uniform_w / 2;
  g.item_vis_h = row_h;
  g.bounds_y0 = ly.slot5_y(0) - row_h / 2;

  const int max_gap_pad = std::max(0, (ly.slot5_stride - row_h - 1) / 2);
  for (int i = 0; i < g.item_count; ++i) {
    const int cy = ly.slot5_y(i);
    g.item_y0[i] = cy - row_h / 2;
    g.item_h[i] = row_h;
    g.item_hit_pad[i] = (g.min_hit > row_h) ? std::min(max_gap_pad, (g.min_hit - row_h + 1) / 2) : 0;
    g.item_w[i] = uniform_w;
    g.item_x0[i] = uniform_x0;
  }
  return g;
}

inline void register_music_action_sheet_hits(
    FrameHitTable &ht, const MusicActionSheetGeom &g, const uint16_t *wids) {
  const int top_pad = (g.item_count > 0) ? g.item_hit_pad[0] : 0;
  const int top_bd_h = std::max(0, g.bounds_y0 - top_pad);
  if (top_bd_h > 0) {
    ht.add_rect(0, 0, g.w, top_bd_h, WidgetId::MUSIC_TAKEOVER_BACKDROP, kHitTap, 0);
  }
  for (int i = 0; i < g.item_count; ++i) {
    ht.add_rect(g.item_x0[i], g.item_y0[i], g.item_w[i], g.item_h[i],
                wids[i], kHitTap, static_cast<int16_t>(i), g.item_hit_pad[i]);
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

struct WeatherForecastGeom {
  int fc_top_y{88};
  int fc_step_y{47};
  int row_hw{154};
  int x_day{113};
  int x_glyph{171};
  int x_cond{193};
  int x_lo{240};
  int bar_x0{268};
  int bar_w{76};
  int bar_h{8};
  int x_hi{376};
  int x_slash{353};
  int slash_gap{8};
  int cond_max_w{110};
  int temp_half_w{42};
  bool show_cond{false};
  bool large_font{false};
};

inline constexpr WeatherForecastGeom compute_weather_forecast_geom(
    int w, int h, bool round, int ppi, int corner_r = -1,
    int view_scale_pct = 0, bool is_stationary = false) noexcept {
  WeatherForecastGeom g{};
  const auto ly = compute_panel_layout(w, h, round, false, ppi, corner_r, view_scale_pct, is_stationary);
  const int eff_cr = (corner_r >= 0) ? corner_r : ly.corner_r;
  const int eff_vs = resolve_view_scale_pct_for(w, h, ppi, round, view_scale_pct, is_stationary);
  const AutoFontSizes fonts = compute_auto_font_sizes(
      UiDisplaySpec{w, h, ppi, round, eff_cr, eff_vs, is_stationary});
  const int s = ly.scale_milli;
  const int cx = w / 2;
  const int content_top = ly.hdr_y + dp_px_for(26, s);
  const int content_bot = (ly.app_dock_y - ly.dock_r - dp_px_for(14, s)) - dp_px_for(10, s);
  const int avail_h = std::max(120, content_bot - content_top);
  const int max_step = std::max(dp_px_for(56, s), fonts.small + dp_px_for(34, s));
  g.fc_step_y = std::clamp(avail_h / 5, dp_px_for(34, s), max_step);
  g.fc_top_y = content_top + (avail_h - 4 * g.fc_step_y) / 2;
  const int bot_row_y = g.fc_top_y + 4 * g.fc_step_y;

  // Always use font_small (scaled via s_ui) so 5-day rows remain airy and uncrowded on large displays.
  g.large_font = false;
  const int row_fh = fonts.small;

  const int margin = dp_px_for(14, s);
  const int span_top = safe_span_for(g.fc_top_y, w, h, round, false, margin, eff_cr);
  const int span_bot = safe_span_for(bot_row_y, w, h, round, false, margin, eff_cr);
  const int max_col = std::max(dp_px_for(440, s), std::min(w - 2 * margin, dp_px_for(620, s)));
  int row_w = std::max(180, std::min({max_col, span_top, span_bot}));

  // Adaptive columns (D-108 Q7 / D-128): show short condition label on wide non-round panels;
  // drop cramped condition text on compact/round panels so Thermal Bar has generous breathing room.
  g.show_cond = (!round && (row_w >= 560 || row_w >= dp_px_for(430, s)));
  if (g.show_cond) {
    const int wide_margin = dp_px_for(28, s);
    const int wide_cap = std::min(w - 2 * wide_margin, dp_px_for(560, s));
    if (wide_cap < row_w) row_w = std::max(180, wide_cap);
  }
  g.row_hw = row_w / 2;

  const int left = cx - g.row_hw;
  const int right = cx + g.row_hw;
  const int day_w = std::clamp((row_fh * 22) / 10, dp_px_for(46, s), (row_w * 19) / 100);
  const int glyph_w = std::clamp(dp_px_for(34, s), 26, (row_w * 13) / 100);
  const int temp_col_w = std::clamp((row_fh * 20) / 10, dp_px_for(40, s), (row_w * 16) / 100);
  g.temp_half_w = temp_col_w;
  g.slash_gap = std::max(5, dp_px_for(8, s));

  g.x_day = left + day_w / 2;
  g.x_hi = right;

  if (g.show_cond) {
    const int day_gap = dp_px_for(28, s);
    const int icon_cond_gap = dp_px_for(22, s);
    const int cond_to_lo_gap = dp_px_for(18, s);
    const int wide_bar_pad = dp_px_for(10, s);
    g.x_glyph = left + day_w + day_gap + glyph_w / 2;
    g.x_cond = left + day_w + day_gap + glyph_w + icon_cond_gap;
    g.cond_max_w = std::clamp((row_w * 19) / 100, dp_px_for(78, s), dp_px_for(116, s));
    const int thermal_left = g.x_cond + g.cond_max_w + cond_to_lo_gap;
    g.x_lo = thermal_left + temp_col_w;
    g.bar_x0 = g.x_lo + wide_bar_pad;
    const int bar_x1 = (g.x_hi - temp_col_w) - wide_bar_pad;
    g.bar_w = std::max(dp_px_for(28, s), bar_x1 - g.bar_x0);
  } else {
    const int day_gap = dp_px_for(12, s);
    const int cond_gap = dp_px_for(10, s);
    const int bar_pad = dp_px_for(8, s);
    g.x_glyph = left + day_w + day_gap + glyph_w / 2;
    g.x_cond = left + day_w + day_gap + glyph_w + cond_gap;
    g.cond_max_w = 0;
    const int thermal_left = left + day_w + day_gap + glyph_w + dp_px_for(6, s);
    g.x_lo = thermal_left + temp_col_w;
    g.bar_x0 = g.x_lo + bar_pad;
    const int bar_x1 = (g.x_hi - temp_col_w) - bar_pad;
    g.bar_w = std::max(dp_px_for(28, s), bar_x1 - g.bar_x0);
  }
  g.bar_h = std::clamp(dp_px_for(7, s), 6, 12);
  g.x_slash = g.bar_x0 + g.bar_w / 2;
  return g;
}

struct WeatherCurrentYGeom {
  int temp_y{123};
  int cond_y{191};
  int hilo_y{243};
  int tele_y{289};
  int gap_tc{30};
  int gap_ch{32};
  int gap_ht{29};
  int band_top{69};
  int band_bot{322};
  bool large_tele{false};
};

inline constexpr WeatherCurrentYGeom compute_weather_current_y_geom(
    int w, int h, bool round, bool wearable, int ppi, int corner_r = -1,
    int view_scale_pct = 0, bool is_stationary = false) noexcept {
  WeatherCurrentYGeom g{};
  const auto ly = compute_panel_layout(
      w, h, round, wearable, ppi, corner_r, view_scale_pct, is_stationary);
  const int eff_cr = (corner_r >= 0) ? corner_r : ly.corner_r;
  const int eff_vs = resolve_view_scale_pct_for(w, h, ppi, round, view_scale_pct, is_stationary);
  const UiDisplaySpec spec{w, h, ppi, round, eff_cr, eff_vs, is_stationary};
  const SafeFrame sf = SafeFrame::for_spec(spec);
  const AutoFontSizes fonts = compute_auto_font_sizes(spec);
  const int s = ly.scale_milli;

  const int band_top = ly.hdr_y + dp_px_for(22, s);
  const int mode_bar_top = ly.app_dock_y - ly.dock_r - dp_px_for(14, s);
  const int band_bot_raw = mode_bar_top - dp_px_for(6, s);
  const int band_h = (band_bot_raw > band_top + 40) ? (band_bot_raw - band_top) : 40;
  g.band_top = band_top;
  g.band_bot = band_top + band_h;

  g.large_tele = (!round && sf.w_dp >= 360 && sf.h_dp >= 400);
  const int tele_fh = g.large_tele ? fonts.btn_bold : fonts.small;

  // Roboto 400 visible cap half-heights (~0.37x font em).
  const int hh0 = (fonts.time * 37) / 100;
  const int hh1 = (fonts.date * 37) / 100;
  const int hh2 = (fonts.date * 37) / 100;
  const int hh3 = (tele_fh * 37) / 100;
  const int ink_sum = 2 * (hh0 + hh1 + hh2 + hh3);

  const int ideal_tc = dp_px_for(30, s);
  const int ideal_ch = dp_px_for(32, s);
  const int ideal_ht = dp_px_for(29, s);
  const int ideal_sum = ideal_tc + ideal_ch + ideal_ht;
  const int min_margins = dp_px_for(32, s);
  const int avail_gaps = std::max(dp_px_for(24, s), band_h - ink_sum - min_margins);

  if (avail_gaps < ideal_sum && ideal_sum > 0) {
    g.gap_tc = (ideal_tc * avail_gaps) / ideal_sum;
    g.gap_ch = (ideal_ch * avail_gaps) / ideal_sum;
    g.gap_ht = std::max(4, avail_gaps - g.gap_tc - g.gap_ch);
  } else {
    const int extra = avail_gaps - ideal_sum;
    const int boost = std::min(dp_px_for(4, s), (extra * 10) / 300);
    g.gap_tc = ideal_tc + boost;
    g.gap_ch = ideal_ch + boost;
    g.gap_ht = ideal_ht + boost;
  }

  const int stack_h = ink_sum + g.gap_tc + g.gap_ch + g.gap_ht;
  const int top_ink = band_top + (band_h - stack_h) / 2;
  g.temp_y = top_ink + hh0;
  g.cond_y = g.temp_y + hh0 + g.gap_tc + hh1;
  g.hilo_y = g.cond_y + hh1 + g.gap_ch + hh2;
  g.tele_y = g.hilo_y + hh2 + g.gap_ht + hh3;
  return g;
}

struct WeatherSunGeom {
  int arc_cy{221};
  int arc_r{136};
  int status_y{249};
  int tele_y{280};
  int rise_set_y{311};
  int ew_off{16};
  int band_top{69};
  int band_bot{322};
};

inline constexpr WeatherSunGeom compute_weather_sun_geom(
    int w, int h, bool round, bool wearable, int ppi, int corner_r = -1,
    int view_scale_pct = 0, bool is_stationary = false) noexcept {
  WeatherSunGeom g{};
  const auto ly = compute_panel_layout(
      w, h, round, wearable, ppi, corner_r, view_scale_pct, is_stationary);
  const int eff_cr = (corner_r >= 0) ? corner_r : ly.corner_r;
  const int eff_vs = resolve_view_scale_pct_for(w, h, ppi, round, view_scale_pct, is_stationary);
  const AutoFontSizes fonts = compute_auto_font_sizes(
      UiDisplaySpec{w, h, ppi, round, eff_cr, eff_vs, is_stationary});
  const int s = ly.scale_milli;

  const int band_top = ly.hdr_y + dp_px_for(22, s);
  const int band_bot_raw = (ly.app_dock_y - ly.dock_r - dp_px_for(14, s)) - dp_px_for(6, s);
  const int band_h = (band_bot_raw > band_top + 40) ? (band_bot_raw - band_top) : 40;
  const int band_bot = band_top + band_h;
  g.band_top = band_top;
  g.band_bot = band_bot;

  const int bot_pad = std::max(dp_px_for(10, s), (fonts.small + 1) / 2);
  const int base_rp = std::max(dp_px_for(24, s), fonts.small + dp_px_for(10, s));
  const int base_hor_gap = std::max(dp_px_for(24, s), fonts.small / 2 + dp_px_for(18, s));
  const int dome_top_pad = dp_px_for(16, s);
  const int ew_margin = dp_px_for(24, s);
  const int side_inset = dp_px_for(10, s);

  const int base_rise_y = band_bot - bot_pad;
  const int base_arc_cy = base_rise_y - 2 * base_rp - base_hor_gap;
  const int max_ry = std::max(44, base_arc_cy - (band_top + dome_top_pad));
  const int safe_horiz0 = safe_span_for(base_arc_cy, w, h, round, wearable, side_inset, eff_cr);
  const int safe_mid0 = safe_span_for(
      std::max(band_top, base_arc_cy - max_ry / 2), w, h, round, wearable, side_inset, eff_cr);
  const int max_rx0 = std::max(44, std::min(safe_horiz0, safe_mid0) / 2 - ew_margin);
  const int arc_r = std::max(44, std::min(max_rx0, max_ry));

  // On tall portrait panels where horizontal span bounds arc_r < max_ry, lift and vertically
  // balance the Solar Dome + telemetry block instead of anchoring everything at the bottom.
  const int extra_h = std::max(0, max_ry - arc_r);
  const int boost_hor = std::min(dp_px_for(8, s), std::max(0, extra_h - dp_px_for(24, s)) / 5);
  const int boost_rp = std::min(dp_px_for(4, s), std::max(0, extra_h - dp_px_for(32, s)) / 12);
  const int row_pitch = base_rp + boost_rp;
  const int hor_gap = base_hor_gap + boost_hor;
  const int used_h = dome_top_pad + arc_r + hor_gap + 2 * row_pitch + bot_pad;
  const int slack = std::max(0, band_h - used_h);
  const int shift_up = (slack * 55) / 100;

  g.rise_set_y = band_bot - bot_pad - shift_up;
  g.tele_y = g.rise_set_y - row_pitch;
  g.status_y = g.tele_y - row_pitch;
  g.arc_cy = g.status_y - hor_gap;

  // Re-verify horizontal & 45-degree upper-shoulder bezel clearance at lifted arc_cy.
  const int safe_horiz = safe_span_for(g.arc_cy, w, h, round, wearable, side_inset, eff_cr);
  const int safe_shld = safe_span_for(
      std::max(band_top, g.arc_cy - (arc_r * 707) / 1000), w, h, round, wearable, side_inset, eff_cr);
  const int max_rx_lifted = std::max(44, std::min(safe_horiz, safe_shld) / 2 - ew_margin);
  g.arc_r = std::min(arc_r, max_rx_lifted);

  const int anchor_r_i = std::max(3, dp_px_for(4, s));
  g.ew_off = std::max(dp_px_for(16, s), anchor_r_i + dp_px_for(11, s));
  return g;
}

// ==============================================================================
// Quick Actions Control Shade Geometry & Slide-to-Hibernate Helpers (D-134 / D-141)
// ==============================================================================
struct QuickActionsGeom {
  int cx{SCREEN_CX};
  int min_hit{73};
  int row_cy[4]{};
  int row_h[4]{};
  int row_w[4]{};
  int gap_levels{14};
  int gap_section{22};
  // Zone 0: Brightness tactile thumb capsule (clean % readout, zero mode-text clutter)
  int bri_x0{0};
  int bri_y0{0};
  int bri_ic_cx{0};
  int bri_ic_sz{24};
  int bri_track_x0{0};
  int bri_track_w{120};
  int bri_bar_h{12};
  int bri_thumb_r{10};
  // Zone 1a: Optional contextual Volume Target Switcher (D-142: shown only when
  // a controllable remote speaker is actively playing)
  bool has_vol_switcher{false};
  int vol_sw_cy{0};
  int vol_sw_h{0};
  int vol_sw_max_w{160};
  // Zone 1: Volume stepper deck (Mute orb + [- | % + level bar | +] rocker)
  int vol_mute_cx{0};
  int vol_mute_r{22};
  int vol_card_x0{0};
  int vol_card_w{160};
  int vol_btn_w{48};
  int vol_bar_x0{0};
  int vol_bar_w{64};
  int vol_bar_h{6};
  // Zone 2: 3-Up Quick Action tiles (Bedtime, Do Not Disturb, Assist)
  int tile_gap{14};
  int bento_tile_w{100};
  int tile_cx[3]{};
  // Zone 3: Power stage (Battery: Screen Off pill + safety gap + Slide to Hibernate;
  //                       Mains: 2-Up Screensaver / Screen Off pills or centered Screen Off)
  int pwr_gap{18};
  int scr_x0{0};
  int scr_w{120};
  int hib_x0{0};
  int hib_w{140};
  int hib_thumb_r{18};
  int hib_thumb_min_x{0};
  int hib_thumb_max_x{0};
  int pwr_tile_w{120};
  int pwr_left_cx{0};
  int pwr_right_cx{0};
  int pwr_single_w{200};
  // Bottom Pull-Shade dismiss handle
  int handle_y{426};
  int handle_hit_w{120};
  int handle_hit_h{24};
};

inline constexpr QuickActionsGeom compute_quick_actions_geom(bool show_vol_switcher = false) noexcept {
  QuickActionsGeom g{};
  constexpr int w = LATTER_SCREEN_W;
  constexpr int h = LATTER_SCREEN_H;
  constexpr bool round = (LATTER_ROUND_DISPLAY != 0);
  constexpr bool wearable = (LATTER_IS_WEARABLE != 0);
  constexpr int ppi = LATTER_PANEL_PPI;
  constexpr int corner_r = LATTER_CORNER_R;
  constexpr int view_scale_pct = LATTER_VIEW_SCALE_PCT;
  constexpr bool is_stationary = (LATTER_IS_STATIONARY != 0);
  constexpr bool compact_round = round && (h < 400);
  const UiPanelLayout ly = compute_panel_layout(
      w, h, round, wearable, ppi, corner_r, view_scale_pct, is_stationary);
  const int s = ly.scale_milli;
  g.cx = ly.cx;
  g.min_hit = mm_to_px_for(7.0f, ppi);
  g.has_vol_switcher = show_vol_switcher;

  const int band_top = ly.hdr_y + std::max(dp_px_for(18, s), kAutoFonts.small / 2 + dp_px_for(10, s));
  const int band_bot = ly.back_y - dp_px_for(18, s);
  const int avail_h = std::max(140, band_bot - band_top);

  // Tiered ergonomic vertical rhythm: sibling level rows (Brightness / Volume) stay paired
  // while distinct functional groups (Modes & Assist, Power Stage) get generous section breaks.
  const int min_g_lvl = show_vol_switcher
                            ? std::max(5, dp_px_for(6, s))
                            : std::max(6, dp_px_for(8, s));
  const int min_g_sec = show_vol_switcher
                            ? std::max(min_g_lvl + 3, dp_px_for(10, s))
                            : std::max(9, dp_px_for(12, s));
  const int pref_g_lvl = show_vol_switcher
                             ? std::max(min_g_lvl + 2, dp_px_for(is_stationary ? 20 : (round ? 11 : 14), s))
                             : std::max(min_g_lvl + 2, dp_px_for(is_stationary ? 24 : (round ? 15 : 18), s));
  const int pref_g_sec = show_vol_switcher
                             ? std::max(min_g_sec + 4, dp_px_for(is_stationary ? 36 : (round ? 20 : 24), s))
                             : std::max(min_g_sec + 4, dp_px_for(is_stationary ? 40 : (round ? 23 : 28), s));
  const int vol_sw_h = show_vol_switcher
                           ? std::clamp(kAutoFonts.small + dp_px_for(4, s),
                                        dp_px_for(20, s), dp_px_for(34, s))
                           : 0;
  const int min_g_sw_vol = show_vol_switcher ? std::max(2, dp_px_for(2, s)) : 0;
  const int pref_g_sw_vol = show_vol_switcher
                                ? std::max(min_g_sw_vol + 1, dp_px_for(is_stationary ? 6 : 4, s))
                                : 0;
  const int min_gaps_sum = min_g_lvl + min_g_sw_vol + 2 * min_g_sec;

  int bri_h = compact_round
                  ? std::clamp(dp_px_for(44, s), 36, dp_px_for(48, s))
                  : std::clamp(dp_px_for(is_stationary ? 56 : 50, s), 38, dp_px_for(64, s));
  int vol_h = bri_h;
  int pwr_h = (LATTER_HAS_BATTERY != 0)
                  ? bri_h
                  : std::clamp(dp_px_for(is_stationary ? 60 : 50, s), 38, dp_px_for(66, s));
  const int pref_bento = compact_round
                             ? dp_px_for(56, s)
                             : dp_px_for(is_stationary ? 78 : 66, s);
  const int max_bento_budget = avail_h - (bri_h + vol_sw_h + vol_h + pwr_h + min_gaps_sum);
  int bento_h = std::clamp(pref_bento, std::min(bri_h, std::max(36, max_bento_budget)),
                           std::max(36, std::min(dp_px_for(88, s), max_bento_budget)));

  const int min_total = bri_h + vol_sw_h + vol_h + bento_h + pwr_h + min_gaps_sum;
  if (min_total > avail_h) {
    const int row_budget = std::max(120, avail_h - vol_sw_h - min_gaps_sum);
    const int base_row = std::max(30, row_budget / 4);
    bri_h = base_row;
    vol_h = base_row;
    pwr_h = base_row;
    bento_h = std::max(base_row, row_budget - 3 * base_row);
  }

  int solved_cy[4]{};
  if (show_vol_switcher) {
    const VStackItem items[5] = {
        {bri_h, 0, -1},
        {vol_sw_h, pref_g_lvl, min_g_lvl},
        {vol_h, pref_g_sw_vol, min_g_sw_vol},
        {bento_h, pref_g_sec, min_g_sec},
        {pwr_h, pref_g_sec, min_g_sec},
    };
    const VStackLayout vs = solve_vstack(band_top, band_bot, items, 5, true);
    solved_cy[0] = vs.cy[0];
    solved_cy[1] = vs.cy[2];
    solved_cy[2] = vs.cy[3];
    solved_cy[3] = vs.cy[4];
    g.vol_sw_cy = vs.cy[1];
    g.vol_sw_h = vol_sw_h;
    g.gap_levels = std::max(0, vs.top[1] - vs.bot[0]);
    g.gap_section = std::max(0, vs.top[3] - vs.bot[2]);
  } else {
    const VStackItem items[4] = {
        {bri_h, 0, -1},
        {vol_h, pref_g_lvl, min_g_lvl},
        {bento_h, pref_g_sec, min_g_sec},
        {pwr_h, pref_g_sec, min_g_sec},
    };
    const VStackLayout vs = solve_vstack(band_top, band_bot, items, 4, true);
    for (int i = 0; i < 4; ++i) solved_cy[i] = vs.cy[i];
    g.gap_levels = std::max(0, vs.top[1] - vs.bot[0]);
    g.gap_section = std::max(0, vs.top[2] - vs.bot[1]);
  }

  const int hs[4] = {bri_h, vol_h, bento_h, pwr_h};
  const int side_inset = dp_px_for(14, s);
  const int col_cap = std::min(ly.w - 2 * side_inset, dp_px_for(460, s));

  for (int i = 0; i < 4; ++i) {
    g.row_cy[i] = solved_cy[i];
    g.row_h[i] = hs[i];
    const int safe_w = band_safe_span_for(solved_cy[i], hs[i], w, h, round, wearable, side_inset, ly.corner_r);
    int rw = std::min(col_cap, safe_w);
    if (rw < 160) rw = std::min(ly.w - 16, 160);
    g.row_w[i] = rw & ~1;
  }
  if (show_vol_switcher) {
    const int sw_safe = band_safe_span_for(g.vol_sw_cy, g.vol_sw_h, w, h, round, wearable, side_inset, ly.corner_r);
    int sw_w = std::min(col_cap, sw_safe);
    if (sw_w < 120) sw_w = std::min(ly.w - 16, 120);
    g.vol_sw_max_w = sw_w & ~1;
  }

  // Zone 0: Brightness capsule (clean % readout reserved strictly for "100%" — never cut off)
  g.bri_x0 = g.cx - g.row_w[0] / 2;
  g.bri_y0 = g.row_cy[0] - g.row_h[0] / 2;
  g.bri_bar_h = std::clamp(dp_px_for(12, s), 8, 18);
  g.bri_thumb_r = std::clamp(g.bri_bar_h / 2 + dp_px_for(4, s), 8, 16);
  const int bri_pad_l = dp_px_for(12, s);
  const int bri_ic_cap = std::max(20, g.row_h[0] - dp_px_for(14, s));
  g.bri_ic_sz = std::clamp(std::min(inline_icon_px_for(kAutoFonts.small), bri_ic_cap), 20, dp_px_for(32, s));
  g.bri_ic_cx = g.bri_x0 + bri_pad_l + g.bri_ic_sz / 2;
  const int bri_lbl_space = std::max(dp_px_for(56, s), (kAutoFonts.small * 28) / 10 + dp_px_for(18, s));
  g.bri_track_x0 = g.bri_x0 + bri_pad_l + g.bri_ic_sz + dp_px_for(12, s);
  g.bri_track_w = std::max(dp_px_for(72, s), (g.bri_x0 + g.row_w[0] - bri_lbl_space) - g.bri_track_x0);

  // Zone 1: Volume Stepper Deck (Mute orb + [- | % + visual level bar | +] rocker)
  g.tile_gap = std::max(10, dp_px_for(is_stationary ? 18 : (compact_round ? 10 : 13), s));
  g.vol_mute_r = std::max(16, g.row_h[1] / 2);
  const int mute_d = 2 * g.vol_mute_r + 1;
  const int vol_x0 = g.cx - g.row_w[1] / 2;
  g.vol_mute_cx = vol_x0 + g.vol_mute_r;
  g.vol_card_x0 = vol_x0 + mute_d + g.tile_gap;
  g.vol_card_w = std::max(dp_px_for(120, s), g.row_w[1] - mute_d - g.tile_gap);
  const int min_vol_btn = std::max(g.row_h[1], std::max(g.min_hit, is_stationary ? dp_px_for(64, s) : 0));
  const int max_vol_btn = std::max(g.row_h[1], (g.vol_card_w * 34) / 100);
  g.vol_btn_w = std::clamp(min_vol_btn, g.row_h[1], max_vol_btn);
  const int vol_well_x0 = g.vol_card_x0 + g.vol_btn_w;
  const int vol_well_w = std::max(24, g.vol_card_w - 2 * g.vol_btn_w);
  const int vol_bar_pad = std::clamp(dp_px_for(12, s), 6, std::max(6, vol_well_w / 6));
  g.vol_bar_x0 = vol_well_x0 + vol_bar_pad;
  g.vol_bar_w = std::max(24, vol_well_w - 2 * vol_bar_pad);
  g.vol_bar_h = std::clamp(dp_px_for(8, s), 6, 12);

  // Zone 2: 3-Up Quick Action Tiles (Bedtime, Do Not Disturb, Assist)
  g.bento_tile_w = std::max(dp_px_for(64, s), (g.row_w[2] - 2 * g.tile_gap) / 3);
  const int bento_span = 3 * g.bento_tile_w + 2 * g.tile_gap;
  const int bento_x0 = g.cx - bento_span / 2;
  g.tile_cx[0] = bento_x0 + g.bento_tile_w / 2;
  g.tile_cx[1] = g.cx;
  g.tile_cx[2] = bento_x0 + bento_span - g.bento_tile_w / 2;

  // Zone 3: Power Stage (Battery: labeled Screen Off pill + safety gap + compact Slide to Hibernate;
  //                       Mains: 2-Up Screensaver / Screen Off pills or centered Screen Off)
  g.pwr_gap = std::max(g.tile_gap + dp_px_for(4, s),
                       dp_px_for(is_stationary ? 24 : (compact_round ? 14 : 18), s));
  const int pwr_x0 = g.cx - g.row_w[3] / 2;
  const int avail_pwr = std::max(120, g.row_w[3] - g.pwr_gap);
  const int min_hib = std::min(avail_pwr / 2, dp_px_for(110, s));
  const int max_scr = std::max(g.min_hit, avail_pwr - min_hib);
  g.scr_w = std::clamp((avail_pwr * 49) / 100, std::min(g.min_hit, max_scr), max_scr);
  g.scr_x0 = pwr_x0;
  g.hib_x0 = pwr_x0 + g.scr_w + g.pwr_gap;
  g.hib_w = std::max(dp_px_for(96, s), (pwr_x0 + g.row_w[3]) - g.hib_x0);
  const int hib_inset = std::max(3, dp_px_for(4, s));
  g.hib_thumb_r = std::max(12, g.row_h[3] / 2 - hib_inset);
  g.hib_thumb_min_x = g.hib_x0 + hib_inset + g.hib_thumb_r;
  g.hib_thumb_max_x = std::max(g.hib_thumb_min_x + 1, g.hib_x0 + g.hib_w - hib_inset - g.hib_thumb_r);

  g.pwr_tile_w = std::max(dp_px_for(84, s), (g.row_w[3] - g.pwr_gap) / 2);
  const int pwr_span = 2 * g.pwr_tile_w + g.pwr_gap;
  g.pwr_left_cx = g.cx - pwr_span / 2 + g.pwr_tile_w / 2;
  g.pwr_right_cx = g.cx + pwr_span / 2 - g.pwr_tile_w / 2;
  g.pwr_single_w = std::min(g.row_w[3], std::max(dp_px_for(220, s), g.min_hit * 2));

  // Bottom Pull-Shade Handle
  g.handle_y = ly.back_y;
  g.handle_hit_h = std::max(18, dp_px_for(24, s));
  const int handle_safe = band_safe_span_for(
      g.handle_y, g.handle_hit_h, w, h, round, wearable, dp_px_for(12, s), ly.corner_r);
  g.handle_hit_w = std::min(handle_safe, std::max(g.min_hit, dp_px_for(110, s)));
  if (g.handle_hit_w < 44) g.handle_hit_w = std::min(ly.w - 16, 44);

  return g;
}

}  // namespace latter_ui
