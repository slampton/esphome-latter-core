#pragma once

// ==============================================================================
// Latter UI Pure-C++20 Page & Modal Hit Geometries (include/ui_page_geoms.h)
// Pure C++20 UI leaf (Home Activity, Home Hub, Music v3, Remote D-Pad, Cameras)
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
  constexpr uint8_t kFlags = kHitTap | kHitFocusSlot;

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
  const int min_ph = (count == 1) ? 40 : 36;
  const int max_ph = dp_px_for((count == 1) ? 54 : 50, s);
  if (pill_h < min_ph) pill_h = min_ph;
  if (pill_h > max_ph) pill_h = max_ph;
  const int cap_hit_h = (min_hit < deck_h) ? min_hit : deck_h;
  const int hit_h = (pill_h > cap_hit_h) ? pill_h : cap_hit_h;
  const int safe_w = band_safe_span_for(row_cy, pill_h, screen_w, screen_h, is_round, is_wearable, 12, corner_r);
  if (count == 1) {
    const int max_single_w = dp_px_for(204, s);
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
                           kHitTap | kHitFocusSlot, static_cast<int16_t>(codes[i]));
  }
}

inline void register_thermostat_stepper_hits(
    FrameHitTable &hits, bool show_setpoint_btns,
    int minus_cx, int plus_cx, int hero_cy, int btn_r, int btn_hit_r) {
  if (!show_setpoint_btns || btn_r <= 0) return;
  const int pad = (btn_hit_r > btn_r) ? (btn_hit_r - btn_r) : 0;
  hits.add_circle(minus_cx, hero_cy, btn_r, WidgetId::CLIMATE_MINUS_BTN,
                  kHitTap | kHitFocusCircle, -1, pad);
  hits.add_circle(plus_cx, hero_cy, btn_r, WidgetId::CLIMATE_PLUS_BTN,
                  kHitTap | kHitFocusCircle, 1, pad);
}

// ==============================================================================
// Music App v3 Zero-Container Geometries (D-043 / D-048 / D-059 / D-072)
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

struct VolumeControlGeom {
  int w{466};
  int h{466};
  int cx{233};
  int min_hit{73};
  int hdr_title_y{44};
  int hdr_pct_y{66};
  int hdr_max_w{258};
  int spk_hdr_x0{93};
  int spk_hdr_y0{20};
  int spk_hdr_w{280};
  int spk_hdr_h{28};
  int spk_hdr_pad{22};
  int mode_bar_top{328};
  int slider_x0{325};
  int slider_y0{85};
  int slider_w{73};
  int slider_h{231};
  int btn_x0{68};
  int btn_w{243};
  int btn_h{73};
  int btn_vis_h{48};
  int up_y0{85};
  int down_y0{164};
  int mute_y0{243};
  bool has_slider{true};
  bool has_mute{true};
  int btn_hit_pad{0};
};

using MusicVolumeGeom = VolumeControlGeom;

inline constexpr VolumeControlGeom compute_volume_control_geom(
    int w, int h, bool round, bool wearable, int ppi,
    bool has_slider = true, bool has_mute = true,
    int corner_r = -1, int view_scale_pct = 0,
    int is_stationary_override = -1, bool has_mode_bar = true) noexcept {
  VolumeControlGeom g{};
  const auto ly = compute_panel_layout(
      w, h, round, wearable, ppi, corner_r, view_scale_pct, is_stationary_override);
  const int s = ly.scale_milli;
  g.w = w;
  g.h = h;
  g.cx = ly.cx;
  g.min_hit = mm_to_px_for(7.0f, ppi);
  g.mode_bar_top = has_mode_bar
                       ? std::min(ly.app_dock_y - ly.dock_hit_r,
                                  ly.app_dock_y - ly.dock_r - dp_px_for(14, s))
                       : (ly.back_y - dp_px_for(22, s));
  g.has_slider = has_slider;
  g.has_mute = has_mute;

  g.hdr_title_y = std::max(18, ly.hdr_y - dp_px_for(4, s));
  g.hdr_pct_y = g.hdr_title_y + dp_px_for(23, s);
  g.hdr_max_w = std::max(120, safe_span_for(g.hdr_title_y, w, h, round, wearable, 18, ly.corner_r));

  const int base_top_limit = ly.hdr_y + dp_px_for(36, s);
  const int bot_limit = g.mode_bar_top - dp_px_for(10, s);
  const int base_avail_h = bot_limit - base_top_limit;
  const int max_btn_h = std::max(g.min_hit, dp_px_for(68, s));
  const int dense_min_hit = min_row_hit_px_for(ppi);

  if (has_slider) {
    if (base_avail_h >= 3 * g.min_hit + 12) {
      const int avail_h = base_avail_h;
      const int gap_y = std::clamp((avail_h - 3 * g.min_hit) / 4, 6, dp_px_for(14, s));
      g.btn_h = std::clamp((avail_h - 2 * gap_y) / 3, g.min_hit, max_btn_h);
      g.btn_vis_h = std::clamp(dp_px_for(48, s), 34, g.btn_h);
      g.btn_hit_pad = 0;

      const int stack_h = 3 * g.btn_h + 2 * gap_y;
      const int body_y0 = base_top_limit + std::max(0, (avail_h - stack_h) / 2);
      g.slider_y0 = body_y0;
      g.slider_h = stack_h;
      if (has_mute) {
        g.up_y0 = body_y0;
        g.down_y0 = g.up_y0 + g.btn_h + gap_y;
        g.mute_y0 = g.down_y0 + g.btn_h + gap_y;
      } else {
        const int two_h = 2 * g.btn_h + gap_y;
        const int two_y0 = body_y0 + std::max(0, (stack_h - two_h) / 2);
        g.up_y0 = two_y0;
        g.down_y0 = g.up_y0 + g.btn_h + gap_y;
        g.mute_y0 = g.down_y0;
      }
    } else if (!has_mute && base_avail_h >= 2 * g.min_hit + 6) {
      const int avail_h = base_avail_h;
      const int gap_y = std::clamp((avail_h - 2 * g.min_hit) / 3, 6, dp_px_for(14, s));
      g.btn_h = std::clamp((avail_h - gap_y) / 2, g.min_hit, max_btn_h);
      g.btn_vis_h = std::clamp(dp_px_for(48, s), 34, g.btn_h);
      g.btn_hit_pad = 0;

      const int two_h = 2 * g.btn_h + gap_y;
      const int body_y0 = base_top_limit;
      g.slider_y0 = body_y0;
      g.slider_h = avail_h;
      const int two_y0 = body_y0 + std::max(0, (avail_h - two_h) / 2);
      g.up_y0 = two_y0;
      g.down_y0 = g.up_y0 + g.btn_h + gap_y;
      g.mute_y0 = g.down_y0;
    } else {
      const int btn_cnt = has_mute ? 3 : 2;
      const int tight_top = std::min(base_top_limit, g.hdr_pct_y + dp_px_for(14, s));
      const int tight_bot = std::max(bot_limit, g.mode_bar_top - 8);
      const int avail_h = std::max(btn_cnt * 34 + (btn_cnt - 1) * 3, tight_bot - tight_top);
      const int gap_y = std::clamp((avail_h - btn_cnt * dense_min_hit) / (btn_cnt + 1), 3, dp_px_for(14, s));
      const int floor_h = std::min(dense_min_hit, std::max(28, (avail_h - (btn_cnt - 1) * gap_y) / btn_cnt));
      g.btn_h = std::clamp((avail_h - (btn_cnt - 1) * gap_y) / btn_cnt, floor_h, max_btn_h);
      g.btn_vis_h = std::clamp(dp_px_for(48, s), 28, g.btn_h);
      g.btn_hit_pad = (g.min_hit > g.btn_h) ? ((g.min_hit - g.btn_h + 1) / 2) : 0;

      const int stack_h = btn_cnt * g.btn_h + (btn_cnt - 1) * gap_y;
      const int body_y0 = tight_top + std::max(0, (avail_h - stack_h) / 2);
      g.slider_y0 = body_y0;
      g.slider_h = stack_h;
      g.up_y0 = body_y0;
      g.down_y0 = g.up_y0 + g.btn_h + gap_y;
      g.mute_y0 = has_mute ? (g.down_y0 + g.btn_h + gap_y) : g.down_y0;
    }

    const int body_cy = g.slider_y0 + g.slider_h / 2;
    const int safe_w = band_safe_span_for(body_cy, g.slider_h, w, h, round, wearable, 14, ly.corner_r);
    const int max_vol_w = dp_px_for(360, s);
    const int span_w = std::clamp(std::min(max_vol_w, safe_w), 200, w - 20);
    const int span_x0 = g.cx - span_w / 2;
    const int col_gap = std::max(10, dp_px_for(14, s));
    g.slider_w = std::max(dp_px_for(68, s), g.min_hit);
    g.slider_x0 = span_x0 + span_w - g.slider_w;
    g.btn_x0 = span_x0;
    g.btn_w = std::max(g.min_hit, g.slider_x0 - col_gap - g.btn_x0);
  } else {
    const int btn_cnt = has_mute ? 3 : 2;
    int body_y0 = base_top_limit;
    int stack_h = 0;
    int gap_y = 6;
    if (base_avail_h >= btn_cnt * g.min_hit + (btn_cnt - 1) * 6) {
      const int avail_h = base_avail_h;
      gap_y = std::clamp((avail_h - btn_cnt * g.min_hit) / (btn_cnt + 1), 6, dp_px_for(14, s));
      g.btn_h = std::clamp((avail_h - (btn_cnt - 1) * gap_y) / btn_cnt, g.min_hit, max_btn_h);
      g.btn_vis_h = std::clamp(dp_px_for(48, s), 34, g.btn_h);
      g.btn_hit_pad = 0;
      stack_h = btn_cnt * g.btn_h + (btn_cnt - 1) * gap_y;
      body_y0 = base_top_limit + std::max(0, (avail_h - stack_h) / 2);
    } else {
      const int tight_top = std::min(base_top_limit, g.hdr_pct_y + dp_px_for(14, s));
      const int tight_bot = std::max(bot_limit, g.mode_bar_top - 8);
      const int avail_h = std::max(btn_cnt * 34 + (btn_cnt - 1) * 3, tight_bot - tight_top);
      gap_y = std::clamp((avail_h - btn_cnt * dense_min_hit) / (btn_cnt + 1), 3, dp_px_for(14, s));
      const int floor_h = std::min(dense_min_hit, std::max(28, (avail_h - (btn_cnt - 1) * gap_y) / btn_cnt));
      g.btn_h = std::clamp((avail_h - (btn_cnt - 1) * gap_y) / btn_cnt, floor_h, max_btn_h);
      g.btn_vis_h = std::clamp(dp_px_for(48, s), 28, g.btn_h);
      g.btn_hit_pad = (g.min_hit > g.btn_h) ? ((g.min_hit - g.btn_h + 1) / 2) : 0;
      stack_h = btn_cnt * g.btn_h + (btn_cnt - 1) * gap_y;
      body_y0 = tight_top + std::max(0, (avail_h - stack_h) / 2);
    }

    g.slider_x0 = 0;
    g.slider_y0 = body_y0;
    g.slider_w = 0;
    g.slider_h = stack_h;
    g.up_y0 = body_y0;
    g.down_y0 = g.up_y0 + g.btn_h + gap_y;
    g.mute_y0 = has_mute ? (g.down_y0 + g.btn_h + gap_y) : g.down_y0;

    const int body_cy = body_y0 + stack_h / 2;
    const int safe_w = band_safe_span_for(body_cy, stack_h, w, h, round, wearable, 14, ly.corner_r);
    const int max_btn_w = dp_px_for(280, s);
    const int min_btn_w = std::min(std::max(g.min_hit, 140), safe_w);
    g.btn_w = std::clamp(std::min(max_btn_w, safe_w), min_btn_w, std::max(min_btn_w, w - 20));
    g.btn_x0 = g.cx - g.btn_w / 2;
  }

  const int spk_bot_max = g.slider_y0 - 2;
  const int spk_top_min = std::max(6, ly.hdr_y - dp_px_for(18, s));
  g.spk_hdr_h = std::clamp(dp_px_for(28, s), 20, std::max(20, spk_bot_max - spk_top_min));
  g.spk_hdr_y0 = std::clamp(g.hdr_title_y - g.spk_hdr_h / 2, spk_top_min, std::max(spk_top_min, spk_bot_max - g.spk_hdr_h));
  const int spk_cy = g.spk_hdr_y0 + g.spk_hdr_h / 2;
  const int spk_safe = band_safe_span_for(spk_cy, g.spk_hdr_h, w, h, round, wearable, 14, ly.corner_r);
  g.spk_hdr_w = std::max(g.min_hit, std::min(dp_px_for(300, s), spk_safe));
  if (g.spk_hdr_w > w - 8) g.spk_hdr_w = w - 8;
  g.spk_hdr_x0 = g.cx - g.spk_hdr_w / 2;
  g.spk_hdr_pad = std::max(0, (g.min_hit - g.spk_hdr_h + 1) / 2);
  return g;
}

inline constexpr void compute_volume_control_dirty_band(
    const VolumeControlGeom &g, int scale_milli, int &out_y0, int &out_y1) noexcept {
  // Start safely below speaker-name descenders (between hdr_title_y and hdr_pct_y) so fast
  // volume band redraws never clip the speaker name on any panel (D-108).
  const int title_safe_top = g.hdr_title_y + dp_px_for(12, scale_milli);
  const int pct_top = std::max(title_safe_top, g.hdr_pct_y - dp_px_for(14, scale_milli));
  const int btn_bot = (g.has_mute ? g.mute_y0 : g.down_y0) + g.btn_h;
  const int sl_bot = g.has_slider ? (g.slider_y0 + g.slider_h) : 0;
  const int content_bot = std::max(sl_bot, btn_bot) + dp_px_for(6, scale_milli);
  out_y0 = std::max(0, pct_top);
  out_y1 = std::min(g.h - 1, std::min(g.mode_bar_top - 1, content_bot));
  if (out_y1 < out_y0) {
    out_y0 = 0;
    out_y1 = std::max(0, g.h - 1);
  }
}

struct VolumeControlWidgetIds {
  uint16_t target_hdr{WidgetId::NONE};
  uint16_t slider{WidgetId::NONE};
  uint16_t vol_up{WidgetId::NONE};
  uint16_t vol_down{WidgetId::NONE};
  uint16_t mute{WidgetId::NONE};
};

inline void register_volume_control_hits(
    FrameHitTable &ht, const VolumeControlGeom &g, const VolumeControlWidgetIds &wids) {
  if (wids.target_hdr != WidgetId::NONE) {
    ht.add_rect(g.spk_hdr_x0, g.spk_hdr_y0, g.spk_hdr_w, g.spk_hdr_h,
                wids.target_hdr, kHitTap | kHitFocusSlot, 0, g.spk_hdr_pad);
  }
  if (g.has_slider && wids.slider != WidgetId::NONE) {
    ht.add_rect(g.slider_x0, g.slider_y0, g.slider_w, g.slider_h,
                wids.slider, kHitTap | kHitVertSlider | kHitFocusSlot);
  }
  if (wids.vol_up != WidgetId::NONE) {
    ht.add_rect(g.btn_x0, g.up_y0, g.btn_w, g.btn_h,
                wids.vol_up, kHitTap | kHitFocusSlot, 0, g.btn_hit_pad);
  }
  if (wids.vol_down != WidgetId::NONE) {
    ht.add_rect(g.btn_x0, g.down_y0, g.btn_w, g.btn_h,
                wids.vol_down, kHitTap | kHitFocusSlot, 0, g.btn_hit_pad);
  }
  if (g.has_mute && wids.mute != WidgetId::NONE) {
    ht.add_rect(g.btn_x0, g.mute_y0, g.btn_w, g.btn_h,
                wids.mute, kHitTap | kHitFocusSlot, 0, g.btn_hit_pad);
  }
}

// ==============================================================================
// Remote Anchored Vertical Volume HUD Popover Geometry (D-120)
// Pure C++20 solver across all 9 canonical panels: floats frameless frosted-glass
// circular orbs (Mute, +, -) directly above the bottom-right mode-bar Speaker
// slot over a dimmed D-pad, with generous ergonomic spacing on roomy panels and
// bezel-adaptive live % / "Muted" readout placement.
// ==============================================================================
struct RemoteVolumePopoverGeom {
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

inline constexpr RemoteVolumePopoverGeom compute_remote_volume_popover_geom(
    int w, int h, bool round, bool wearable, int ppi,
    int bar_count, bool has_step, bool has_mute, bool has_hdr,
    int corner_r = -1, int view_scale_pct = 0, int is_stationary_override = -1) noexcept {
  RemoteVolumePopoverGeom g{};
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

  const auto solve = [&](bool beside) -> RemoteVolumePopoverGeom {
    RemoteVolumePopoverGeom r = g;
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

  RemoteVolumePopoverGeom res = solve(false);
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

inline void register_remote_volume_popover_hits(
    FrameHitTable &ht, const RemoteVolumePopoverGeom &g) {
  const int top_cy = g.has_mute ? g.mute_cy : g.up_cy;
  const int top_r = g.has_mute ? g.mute_r : g.orb_r;
  const int bot_cy = g.has_step ? g.down_cy : g.mute_cy;
  const int bot_r = g.has_step ? g.orb_r : g.mute_r;
  const int col_r = g.has_step ? g.orb_r : g.mute_r;
  const int x0 = std::max(0, g.pop_cx - col_r);
  const int x1 = std::min(g.w, g.pop_cx + col_r + 1);
  const int y0 = std::max(0, top_cy - top_r);
  const int y1 = std::min(g.backdrop_y1, bot_cy + bot_r + 1);
  const int by1 = std::max(y1, g.backdrop_y1);

  if (y0 > 0) {
    ht.add_rect(0, 0, g.w, y0, WidgetId::REMOTE_VOL_BACKDROP, kHitTap, 0);
  }
  if (by1 > y1) {
    ht.add_rect(0, y1, g.w, by1 - y1, WidgetId::REMOTE_VOL_BACKDROP, kHitTap, 1);
  }
  if (x0 > 0 && y1 > y0) {
    ht.add_rect(0, y0, x0, y1 - y0, WidgetId::REMOTE_VOL_BACKDROP, kHitTap, 2);
  }
  if (g.w > x1 && y1 > y0) {
    ht.add_rect(x1, y0, g.w - x1, y1 - y0, WidgetId::REMOTE_VOL_BACKDROP, kHitTap, 3);
  }
  if (g.has_mute && g.mute_r > 0) {
    ht.add_circle(g.pop_cx, g.mute_cy, g.mute_r,
                  WidgetId::REMOTE_VOL_MUTE, kHitTap | kHitFocusSlot | kHitFocusCircle, 0, g.mute_pad);
  }
  if (g.has_step && g.orb_r > 0) {
    ht.add_circle(g.pop_cx, g.up_cy, g.orb_r,
                  WidgetId::REMOTE_VOL_UP, kHitTap | kHitFocusSlot | kHitFocusCircle, 0, g.orb_pad);
    ht.add_circle(g.pop_cx, g.down_cy, g.orb_r,
                  WidgetId::REMOTE_VOL_DOWN, kHitTap | kHitFocusSlot | kHitFocusCircle, 0, g.orb_pad);
  }
}

inline constexpr VolumeControlGeom compute_music_volume_geom(
    int w, int h, bool round, bool wearable, int ppi,
    int corner_r = -1, int view_scale_pct = 0, int is_stationary_override = -1) noexcept {
  return compute_volume_control_geom(
      w, h, round, wearable, ppi, true, true, corner_r, view_scale_pct, is_stationary_override);
}

inline constexpr void compute_music_volume_dirty_band(
    const VolumeControlGeom &g, int scale_milli, int &out_y0, int &out_y1) noexcept {
  compute_volume_control_dirty_band(g, scale_milli, out_y0, out_y1);
}

inline void register_music_volume_hits(FrameHitTable &ht, const VolumeControlGeom &g) {
  register_volume_control_hits(
      ht, g,
      VolumeControlWidgetIds{
          WidgetId::MUSIC_SPEAKER_PICKER_BTN,
          WidgetId::MUSIC_VOL_SLIDER,
          WidgetId::MUSIC_VOL_UP_STEP,
          WidgetId::MUSIC_VOL_DOWN_STEP,
          WidgetId::MUSIC_VOL_MUTE_BTN,
      });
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
              WidgetId::MUSIC_SCRUB_BAR, kHitTap | kHitHorizSlider | kHitFocusSlot);
  ht.add_rect(g.step_back_x0, g.step_y0, g.step_btn_w, g.step_h,
              WidgetId::MUSIC_SCRUB_STEP_BACK, kHitTap | kHitFocusSlot);
  ht.add_rect(g.step_fwd_x0, g.step_y0, g.step_btn_w, g.step_h,
              WidgetId::MUSIC_SCRUB_STEP_FWD, kHitTap | kHitFocusSlot);
  if (can_shuffle) {
    ht.add_rect(g.shuf_x0, g.mode_y0, g.mode_btn_w, g.mode_h,
                WidgetId::MUSIC_SHUFFLE_BTN, kHitTap | kHitFocusSlot);
  }
  if (can_repeat) {
    ht.add_rect(g.rep_x0, g.mode_y0, g.mode_btn_w, g.mode_h,
                WidgetId::MUSIC_REPEAT_BTN, kHitTap | kHitFocusSlot);
  }
  ht.add_rect(g.fav_x0, g.mode_y0, g.mode_btn_w, g.mode_h,
              WidgetId::MUSIC_FAVORITE_BTN, kHitTap | kHitFocusSlot);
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
  if (g.bounds_y0 > 0) {
    ht.add_rect(0, 0, g.w, g.bounds_y0, WidgetId::MUSIC_TAKEOVER_BACKDROP, kHitTap, 0);
  }
  for (int i = 0; i < g.item_count; ++i) {
    ht.add_rect(g.item_x0[i], g.item_y0[i], g.item_w[i], g.item_h[i],
                wids[i], kHitTap | kHitFocusSlot, static_cast<int16_t>(i), g.item_hit_pad[i]);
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
  const int sw_bottom_gap = (!round && h >= 480) ? dp_px_for(10, s) : dp_px_for(6, s);
  const int sw_vis_h = std::max(dp_px_for(20, s), fonts.small + dp_px_for(6, s));
  // Bottom selector pill [mdi:power] Device Name ▾ right above the mode bar (D-115 / D-120; Area/Music parity).
  g.show_header = true;
  g.hdr_y = g.mode_bar_top - std::max(dp_px_for(18, s), (sw_vis_h + 1) / 2 + sw_bottom_gap);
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
  //   and `80% * w` (>= 1.25:1) on square/landscape panels (keeping Desk 720x575, Mobile 480x366,
  //   and Wide/Wall/Tablet 100% untouched).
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
  const int max_step = std::max(dp_px_for(78, s), fonts.date + dp_px_for(34, s));
  g.fc_step_y = std::clamp(avail_h / 5, dp_px_for(34, s), max_step);
  g.fc_top_y = content_top + (avail_h - 4 * g.fc_step_y) / 2;
  const int bot_row_y = g.fc_top_y + 4 * g.fc_step_y;

  // Always use font_small (scaled via s_ui: 14 px Remote, 21 px Pocket, 29 px Desk, 32 px Tablet)
  // so 5-day rows remain airy and uncrowded on Desk and large stationary displays.
  g.large_font = false;
  const int row_fh = fonts.small;

  const int margin = dp_px_for(14, s);
  const int span_top = safe_span_for(g.fc_top_y, w, h, round, false, margin, eff_cr);
  const int span_bot = safe_span_for(bot_row_y, w, h, round, false, margin, eff_cr);
  const int max_col = std::max(dp_px_for(440, s), std::min(w - 2 * margin, dp_px_for(620, s)));
  const int row_w = std::max(180, std::min({max_col, span_top, span_bot}));
  g.row_hw = row_w / 2;

  const int left = cx - g.row_hw;
  const int right = cx + g.row_hw;
  const int day_w = std::clamp((row_fh * 22) / 10, dp_px_for(46, s), (row_w * 19) / 100);
  const int glyph_w = std::clamp(dp_px_for(34, s), 26, (row_w * 13) / 100);
  const int temp_col_w = std::clamp((row_fh * 20) / 10, dp_px_for(40, s), (row_w * 16) / 100);
  g.temp_half_w = temp_col_w;
  g.slash_gap = std::max(5, dp_px_for(8, s));

  const int day_gap = dp_px_for(12, s);
  g.x_day = left + day_w / 2;
  g.x_glyph = left + day_w + day_gap + glyph_w / 2;
  // Adaptive columns (D-108 Q7): show short condition label on Desk & wide panels (row_w >= 560 px or >= 420 dp);
  // drop cramped condition text on compact/round panels so Thermal Bar has generous breathing room.
  g.show_cond = (!round && (row_w >= 560 || row_w >= dp_px_for(430, s)));
  const int cond_gap = dp_px_for(10, s);
  const int bar_pad = dp_px_for(8, s);
  g.x_cond = left + day_w + day_gap + glyph_w + cond_gap;
  g.x_hi = right;

  if (g.show_cond) {
    g.cond_max_w = std::clamp((row_w * 20) / 100, dp_px_for(78, s), dp_px_for(136, s));
    const int thermal_left = g.x_cond + g.cond_max_w + cond_gap;
    g.x_lo = thermal_left + temp_col_w;
    g.bar_x0 = g.x_lo + bar_pad;
    const int bar_x1 = (g.x_hi - temp_col_w) - bar_pad;
    g.bar_w = std::max(dp_px_for(28, s), bar_x1 - g.bar_x0);
  } else {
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

}  // namespace latter_ui
