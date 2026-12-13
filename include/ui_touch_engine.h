#pragma once

// ==============================================================================
// Latter Compiled On-Device Touch, Rotary & Hit-Table Input Engine
// (include/ui_touch_engine.h)
// Pure C++20 UI touch engine header — zero ESPHome or HAL includes; compiles standalone on
// both ESP32 and 9-geometry host tests. Absorbs compute_touch_context().
// ==============================================================================

#include "state/device_runtime_state.h"
#include "ui_cadence.h"
#include "ui_compositor.h"
#include "ui_hit_table.h"
#include "ui_layout.h"
#include "ui_types.h"
#include "ui_widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace latter_ui {

// ==============================================================================
// 1. Canonical Touch Context Fingerprint (kept in UI headers, out of core state PODs)
// ==============================================================================
int compute_touch_context(
    const latter_core::DeviceRuntimeState &rs = latter_core::runtime_state()) noexcept;

// ==============================================================================
// 2. Music App v3 Multi-Geometry Layout & Synced LRC Smooth-Scroll Engine
// ==============================================================================
struct MusicNowPlayingGeom {
  int w{466};
  int h{466};
  int cx{233};
  int min_hit{73};

  int title_y{38};
  int sub_y{66};
  int prog_x0{93};
  int prog_y{88};
  int prog_w{280};
  int prog_h{4};
  int time_y{102};
  int scrub_open_x0{46};
  int scrub_open_y0{26};
  int scrub_open_w{374};
  int scrub_open_h{92};

  int transport_cy{228};
  int prev_cx{135};
  int play_cx{233};
  int next_cx{331};
  int play_r{38};
  int side_r{28};
  int play_hit_r{38};
  int side_hit_r{37};

  int spk_caption_y{352};
  int spk_btn_x0{93};
  int spk_btn_y0{338};
  int spk_btn_w{280};
  int spk_btn_h{28};
  int spk_btn_pad{22};
  int mode_bar_cy{398};
  int mode_bar_r{28};
  int mode_bar_pad{10};
  int mode_slot_count{4};
  int mode_slot_xs[kMaxDockSlots]{143, 203, 263, 323, 0, 0};
};

inline constexpr MusicNowPlayingGeom compute_music_now_playing_geom(
    int w, int h, bool round, bool wearable, int ppi,
    int corner_r = -1, int view_scale_pct = 0,
    int is_stationary_override = -1) noexcept {
  MusicNowPlayingGeom g{};
  g.w = w;
  g.h = h;
  g.cx = w / 2;
  g.min_hit = mm_to_px_for(7.0f, ppi);
  const auto ly = compute_panel_layout(
      w, h, round, wearable, ppi, corner_r, view_scale_pct, is_stationary_override);
  const int s = ly.scale_milli;
  const bool eff_stat = resolve_is_stationary_for(w, h, ppi, round, is_stationary_override);
  const int eff_vs = resolve_view_scale_pct_for(w, h, ppi, round, view_scale_pct, eff_stat);
  const AutoFontSizes fonts = compute_auto_font_sizes(
      UiDisplaySpec{w, h, ppi, round, ly.corner_r, eff_vs, eff_stat});

  g.title_y = round ? ly.hdr_y : (ly.hdr_y + dp_px_for(6, s));
  g.sub_y = g.title_y + std::max(fonts.small + dp_px_for(3, s), dp_px_for(24, s));
  g.prog_y = g.sub_y + std::max((fonts.small / 2) + dp_px_for(10, s), dp_px_for(18, s));
  g.prog_h = std::max(4, dp_px_for(4, s));
  g.time_y = g.prog_y + g.prog_h + std::max((fonts.small / 2) + dp_px_for(6, s), dp_px_for(14, s));

  const int prog_margin = std::max(16, dp_px_for(20, s));
  const int prog_safe = safe_span_for(g.prog_y, w, h, round, wearable, prog_margin, ly.corner_r);
  const int max_prog_w = std::min(std::max(96, w - 32), dp_px_for(520, s));
  g.prog_w = std::clamp(prog_safe, 96, max_prog_w);
  g.prog_x0 = g.cx - g.prog_w / 2;

  g.scrub_open_y0 = std::max(8, g.title_y - dp_px_for(12, s));
  const int raw_y1 = std::max(g.scrub_open_y0 + g.min_hit, g.time_y + dp_px_for(14, s));
  const int meta_band_max_y1 = std::max(raw_y1, dp_px_for(136, s) - 2);
  const int clamped_y1 = std::max(g.scrub_open_y0 + g.min_hit, std::min(meta_band_max_y1, raw_y1));
  g.scrub_open_h = clamped_y1 - g.scrub_open_y0;
  const int scrub_safe = band_safe_span_for(
      g.scrub_open_y0 + g.scrub_open_h / 2, g.scrub_open_h, w, h, round, wearable, 14, ly.corner_r);
  g.scrub_open_w = std::max(g.min_hit, std::min(scrub_safe, w - 8));
  g.scrub_open_x0 = g.cx - g.scrub_open_w / 2;

  g.mode_bar_cy = ly.app_dock_y;
  g.mode_bar_r = ly.dock_r;
  const int min_r = (g.min_hit + 1) / 2;
  g.mode_bar_pad = std::max(dp_px_for(8, s), min_r - g.mode_bar_r);
  const int mode_bar_zone_top = ly.app_dock_y - ly.dock_r - dp_px_for(14, s);
  const int mode_bar_top = std::min(ly.app_dock_y - ly.dock_hit_r, mode_bar_zone_top);
  const int sw_bottom_gap = (!round && h >= 480) ? dp_px_for(10, s) : dp_px_for(6, s);
  const int sw_vis_h = std::max(dp_px_for(20, s), fonts.small + dp_px_for(6, s));
  g.spk_caption_y = mode_bar_top - std::max(dp_px_for(18, s), (sw_vis_h + 1) / 2 + sw_bottom_gap);

  g.play_r = std::clamp(dp_px_for(38, s), 28, 62);
  g.side_r = std::clamp(dp_px_for(28, s), 22, 46);
  g.play_hit_r = std::max(g.play_r, min_r);
  g.side_hit_r = std::max(g.side_r, min_r);

  g.transport_cy = (g.scrub_open_y0 + g.scrub_open_h + (g.spk_caption_y - (sw_vis_h + 1) / 2)) / 2;
  const int min_dx = g.play_hit_r + g.side_hit_r + std::max(6, dp_px_for(10, s));
  const int max_dx = std::max(min_dx, (w / 2) - g.side_hit_r - 6);
  g.play_cx = g.cx;
  const int dx = std::clamp(std::max(min_dx, dp_px_for(100, s)), min_dx, max_dx);
  g.prev_cx = g.cx - dx;
  g.next_cx = g.cx + dx;

  g.mode_slot_count = std::clamp(ly.dock_slot_count, 1, kMaxDockSlots);
  compute_mode_bar_slot_xs(
      g.mode_slot_count, w, round, g.mode_slot_xs, h, ppi, ly.corner_r, eff_vs, eff_stat);

  const int spk_top_min = g.transport_cy + g.play_hit_r + 2;
  const int spk_bot_max = std::min(mode_bar_top, g.mode_bar_cy - g.mode_bar_r - dp_px_for(8, s)) - 2;
  g.spk_btn_h = std::clamp(dp_px_for(28, s), 0, std::max(0, spk_bot_max - spk_top_min));
  g.spk_btn_y0 = std::clamp(g.spk_caption_y - g.spk_btn_h / 2, spk_top_min,
                            std::max(spk_top_min, spk_bot_max - g.spk_btn_h));
  const int spk_cy = g.spk_btn_y0 + g.spk_btn_h / 2;
  const int spk_safe = band_safe_span_for(spk_cy, g.spk_btn_h, w, h, round, wearable, 14, ly.corner_r);
  g.spk_btn_w = std::max(0, std::min(dp_px_for(280, s), std::min(spk_safe, w - 16)));
  g.spk_btn_x0 = g.cx - g.spk_btn_w / 2;
  g.spk_btn_pad = std::max(0, (g.min_hit - g.spk_btn_h + 1) / 2);
  return g;
}

inline void register_music_now_playing_hits(
    FrameHitTable &ht, const MusicNowPlayingGeom &g,
    bool show_metadata, bool show_controls,
    latter_core::MusicTakeover takeover,
    bool allow_speaker_picker = true) {
  if (takeover != latter_core::MusicTakeover::NONE) return;
  if (!show_metadata && !show_controls) {
    ht.add_rect(0, 0, g.w, g.h, WidgetId::MUSIC_ART_TAP, kHitTap);
    return;
  }
  if (show_metadata) {
    ht.add_rect(g.scrub_open_x0, g.scrub_open_y0, g.scrub_open_w, g.scrub_open_h,
                WidgetId::MUSIC_SCRUB_OPEN_BTN, kHitTap | kHitFocusSlot);
  }
  if (show_controls) {
    if (allow_speaker_picker && g.spk_btn_h >= 16 && g.spk_btn_w >= g.min_hit &&
        g.spk_btn_y0 >= (g.transport_cy + g.play_hit_r + 1) &&
        (g.spk_btn_y0 + g.spk_btn_h) <= (g.mode_bar_cy - g.mode_bar_r - 1)) {
      ht.add_rect(g.spk_btn_x0, g.spk_btn_y0, g.spk_btn_w, g.spk_btn_h,
                  WidgetId::MUSIC_SPEAKER_PICKER_BTN, kHitTap | kHitFocusSlot, 0, g.spk_btn_pad);
    }
    ht.add_circle(g.prev_cx, g.transport_cy, g.side_hit_r,
                  WidgetId::MUSIC_PREV_BTN, kHitTap | kHitFocusSlot | kHitFocusCircle);
    ht.add_circle(g.play_cx, g.transport_cy, g.play_hit_r,
                  WidgetId::MUSIC_PLAY_PAUSE, kHitTap | kHitFocusSlot | kHitFocusCircle);
    ht.add_circle(g.next_cx, g.transport_cy, g.side_hit_r,
                  WidgetId::MUSIC_NEXT_BTN, kHitTap | kHitFocusSlot | kHitFocusCircle);
  }
}

inline constexpr int music_browse_page_size_for(
    latter_core::MusicView view, latter_core::MusicDrilldown drilldown,
    std::string_view mode = {},
    const UiPanelLayout &ly = compute_panel_layout(
        LATTER_SCREEN_W, LATTER_SCREEN_H, LATTER_ROUND_DISPLAY != 0,
        LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI, LATTER_CORNER_R,
        LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0)) noexcept {
  if (view == latter_core::MusicView::SPEAKERS &&
      drilldown == latter_core::MusicDrilldown::NONE) {
    return std::min(kMaxListSlots,
                    latter_core::area_card_slot_count_for(
                        ly.w, ly.h, ly.is_round, ly.corner_r,
                        LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0));
  }
  if (mode == "bio" || mode == "track_info" ||
      drilldown == latter_core::MusicDrilldown::LIB_LIST ||
      drilldown == latter_core::MusicDrilldown::TRACK_ALBUM ||
      drilldown == latter_core::MusicDrilldown::TRACK_INFO) {
    return std::clamp(ly.list_rows, 4, kMaxListSlots);
  }
  if (drilldown == latter_core::MusicDrilldown::TRACK_QUEUE) {
    return std::clamp(ly.queue_list_rows, 3, kMaxListSlots);
  }
  return std::clamp(ly.peer_list_rows, 4, kMaxListSlots);
}

inline constexpr latter_core::MusicView step_music_peer_tab(
    latter_core::MusicView cur, int h_dir, int dock_slot_count = 4) noexcept {
  constexpr int kNavTabs = latter_core::kMusicPeerTabCount - 1;
  const int slot = latter_core::mode_bar_slot_for_music_view(cur, dock_slot_count);
  if (slot < 0 || slot >= kNavTabs) return cur;
  int next = (slot + h_dir) % kNavTabs;
  if (next < 0) next += kNavTabs;
  return latter_core::music_view_for_mode_bar_slot(next, dock_slot_count);
}

inline constexpr bool is_music_playable_container_type(std::string_view media_type) noexcept {
  return media_type == "album" || media_type == "artist" || media_type == "playlist";
}

struct MusicListRowGeom {
  int card_x0{0};
  int card_y0{0};
  int card_w{340};
  int card_h{48};
  int cy_row{200};
  int play_vis_w{0};
  int play_hit_w{0};
  int min_hit{73};
};

inline constexpr MusicListRowGeom compute_music_list_row_geom(
    int row_idx, int visible_rows, int content_top, int content_bot,
    bool has_leading_play,
    int w, int h, bool round, bool wearable, int ppi) noexcept {
  MusicListRowGeom g{};
  const auto ly = compute_panel_layout(w, h, round, wearable, ppi);
  g.min_hit = mm_to_px_for(7.0f, ppi);
  const int rows = std::clamp(visible_rows, 1, kMaxListSlots);
  const int idx = std::clamp(row_idx, 0, rows - 1);

  g.card_w = ly.list_card_w;
  g.card_h = ly.list_h;
  g.card_x0 = ly.cx - (g.card_w / 2);

  // Pack rows symmetrically inside [content_top .. content_bot], expanding gaps naturally up to
  // compute_list_row_max_gap() so peer-tab and full-height lists stay airy and aligned on every geometry.
  const bool eff_stat = resolve_is_stationary_for(w, h, ppi, round, -1);
  const UiDisplaySpec spec{
      w, h, ppi, round, ly.corner_r,
      resolve_view_scale_pct_for(w, h, ppi, round, 0, eff_stat), eff_stat};
  const int avail_h = std::max(rows * g.card_h, content_bot - content_top);
  const int max_gap = compute_list_row_max_gap(spec);
  const int gap = (rows > 1) ? std::clamp((avail_h - rows * g.card_h) / (rows - 1), 4, max_gap) : 0;
  const int block_h = rows * g.card_h + (rows - 1) * gap;
  const int start_y0 = content_top + std::max(0, (avail_h - block_h) / 2);
  g.cy_row = start_y0 + idx * (g.card_h + gap) + g.card_h / 2;
  g.card_y0 = g.cy_row - g.card_h / 2;

  if (has_leading_play) {
    g.play_vis_w = std::clamp(dp_px_for(44, ly.scale_milli), 34, g.card_w / 3);
    g.play_hit_w = std::clamp(std::max(g.play_vis_w, g.min_hit), g.play_vis_w, g.card_w / 2);
  }
  return g;
}

inline void register_music_list_row_hits(
    FrameHitTable &ht, const MusicListRowGeom &g, int row_idx, bool enable_long_press) {
  const uint8_t flags = static_cast<uint8_t>(
      kHitTap | kHitFocusSlot | (enable_long_press ? kHitLongPress : 0U));
  if (g.play_hit_w > 0 && g.card_w > g.play_hit_w + 24) {
    ht.add_rect(g.card_x0, g.card_y0, g.play_hit_w, g.card_h,
                static_cast<uint16_t>(WidgetId::MUSIC_ROW_PLAY_BASE + row_idx),
                flags, static_cast<int16_t>(row_idx));
    ht.add_rect(g.card_x0 + g.play_hit_w, g.card_y0, g.card_w - g.play_hit_w, g.card_h,
                static_cast<uint16_t>(WidgetId::LIST_SLOT_BASE + row_idx),
                flags, static_cast<int16_t>(row_idx));
  } else {
    ht.add_rect(g.card_x0, g.card_y0, g.card_w, g.card_h,
                static_cast<uint16_t>(WidgetId::LIST_SLOT_BASE + row_idx),
                flags, static_cast<int16_t>(row_idx));
  }
}

struct MusicInfoGeom {
  int vp_top{72};
  int vp_bot_hud{320};
  int vp_bot_ambient{442};
};

inline constexpr MusicInfoGeom compute_music_info_geom(
    int w, int h, bool round, bool wearable, int ppi,
    int corner_r = -1, int view_scale_pct = 0, int is_stationary_override = -1) noexcept {
  MusicInfoGeom g{};
  const auto ly = compute_panel_layout(
      w, h, round, wearable, ppi, corner_r, view_scale_pct, is_stationary_override);
  const int s = ly.scale_milli;
  g.vp_top = ly.hdr_y + dp_px_for(24, s);
  const int mode_bar_top = ly.app_dock_y - ly.dock_r - dp_px_for(14, s);
  g.vp_bot_hud = std::max(g.vp_top + 60, mode_bar_top - dp_px_for(8, s));
  g.vp_bot_ambient = std::max(g.vp_top + 80, h - (round ? dp_px_for(28, s) : dp_px_for(20, s)));
  return g;
}

struct MusicLyricsTransportGeom {
  int cx{233};
  int min_hit{73};
  int transport_cy{288};
  int prev_cx{137};
  int play_cx{233};
  int next_cx{329};
  int play_r{28};
  int side_r{22};
  int play_hit_pad{8};
  int side_hit_pad{14};
  int play_hit_r{36};
  int side_hit_r{36};
  int vp_bot{248};
  int menu_cx{417};
  int menu_cy{289};
  int menu_vis_r{22};
  int menu_hit_r{37};
  int menu_hit_pad{15};
};

inline constexpr MusicLyricsTransportGeom compute_music_lyrics_transport_geom(
    int w, int h, bool round, bool wearable, int ppi,
    int corner_r = -1, int view_scale_pct = 0,
    int is_stationary_override = -1) noexcept {
  MusicLyricsTransportGeom g{};
  const auto ly = compute_panel_layout(
      w, h, round, wearable, ppi, corner_r, view_scale_pct, is_stationary_override);
  const auto np = compute_music_now_playing_geom(
      w, h, round, wearable, ppi, corner_r, view_scale_pct, is_stationary_override);
  const int s = ly.scale_milli;
  g.cx = np.cx;
  g.min_hit = np.min_hit;
  g.transport_cy = np.transport_cy;
  g.prev_cx = np.prev_cx;
  g.play_cx = np.play_cx;
  g.next_cx = np.next_cx;
  g.play_r = np.play_r;
  g.side_r = np.side_r;
  g.play_hit_r = np.play_hit_r;
  g.side_hit_r = np.side_hit_r;
  g.play_hit_pad = std::max(0, np.play_hit_r - np.play_r);
  g.side_hit_pad = std::max(0, np.side_hit_r - np.side_r);

  const int mode_bar_top = ly.app_dock_y - ly.dock_r - dp_px_for(14, s);
  g.vp_bot = std::max(ly.hdr_y + dp_px_for(84, s), mode_bar_top - dp_px_for(8, s));

  const int min_hit_r = (np.min_hit + 1) / 2;
  g.menu_vis_r = std::clamp(dp_px_for(22, s), 18, 34);
  g.menu_hit_r = std::max(g.menu_vis_r, min_hit_r);
  g.menu_hit_pad = std::max(0, g.menu_hit_r - g.menu_vis_r);

  auto chk_circle_bezel = [&](int cx, int cy, int r, int margin) constexpr -> bool {
    const int rad = std::max(1, r);
    const int diag = (rad * 707) / 1000;
    if (!is_inside_bezel_for(cx, cy, w, h, round, wearable, margin + 1, ly.corner_r)) return false;
    const int pts[8][2] = {
        {cx - rad, cy}, {cx + rad, cy},
        {cx, cy - rad}, {cx, cy + rad},
        {cx - diag, cy - diag}, {cx + diag, cy - diag},
        {cx - diag, cy + diag}, {cx + diag, cy + diag},
    };
    for (int k = 0; k < 8; ++k) {
      if (!is_inside_bezel_for(pts[k][0], pts[k][1], w, h, round, wearable, margin, ly.corner_r)) {
        return false;
      }
    }
    return true;
  };

  const int margin = std::max(10, dp_px_for(12, s));
  const int vis_cap = std::clamp(ly.dock_slot_count, 1, kMaxDockSlots);
  const int right_slot_edge = np.mode_slot_xs[vis_cap - 1] + np.mode_bar_r + np.mode_bar_pad;

  bool placed_beside = false;
  {
    const int cy_d = ly.app_dock_y;
    const int span_d = band_safe_span_for(
        cy_d, 2 * g.menu_vis_r, w, h, round, wearable, margin, ly.corner_r);
    const int cx_d = (w / 2) + (span_d / 2) - g.menu_vis_r;
    if ((cx_d - g.menu_hit_r) >= right_slot_edge + std::max(8, dp_px_for(10, s)) &&
        chk_circle_bezel(cx_d, cy_d, g.menu_vis_r, 4)) {
      g.menu_cx = cx_d;
      g.menu_cy = cy_d;
      placed_beside = true;
    }
  }
  if (!placed_beside) {
    const int mb_hit_top = std::min(ly.app_dock_y - ly.dock_r - np.mode_bar_pad,
                                    ly.app_dock_y - ly.dock_r - dp_px_for(12, s));
    g.menu_cy = mb_hit_top - g.menu_hit_r - std::max(2, dp_px_for(4, s));
    const int span_a = band_safe_span_for(
        g.menu_cy, 2 * g.menu_vis_r, w, h, round, wearable, margin, ly.corner_r);
    g.menu_cx = (w / 2) + (span_a / 2) - g.menu_vis_r;
    while (g.menu_cx > w / 2 && !chk_circle_bezel(g.menu_cx, g.menu_cy, g.menu_vis_r, 4)) {
      --g.menu_cx;
    }
  }

  const int req_dist = g.menu_hit_r + g.side_hit_r + 6;
  const int req_dist_sq = req_dist * req_dist;
  const int min_tr_cy = ly.hdr_y + dp_px_for(34, s) + g.play_hit_r;
  while (g.transport_cy > min_tr_cy) {
    const int dx = g.menu_cx - g.next_cx;
    const int dy = g.menu_cy - g.transport_cy;
    const bool dist_ok = (dx * dx + dy * dy) >= req_dist_sq;
    const bool aabb_ok = ((g.menu_cx - g.menu_vis_r) > (g.next_cx + g.side_hit_r + 2)) ||
                         ((g.menu_cy - g.menu_vis_r) > (g.transport_cy + g.side_hit_r + 2));
    if (dist_ok && aabb_ok) break;
    --g.transport_cy;
  }
  return g;
}

inline void register_music_lyrics_transport_hits(
    FrameHitTable &ht, const MusicLyricsTransportGeom &g) {
  ht.add_circle(g.prev_cx, g.transport_cy, g.side_hit_r,
                WidgetId::MUSIC_PREV_BTN, kHitTap | kHitFocusSlot | kHitFocusCircle);
  ht.add_circle(g.play_cx, g.transport_cy, g.play_hit_r,
                WidgetId::MUSIC_PLAY_PAUSE, kHitTap | kHitFocusSlot | kHitFocusCircle);
  ht.add_circle(g.next_cx, g.transport_cy, g.side_hit_r,
                WidgetId::MUSIC_NEXT_BTN, kHitTap | kHitFocusSlot | kHitFocusCircle);
}

// Floating "+" Add Event FAB geometry for PageId::CALENDAR (D-100).
// Always placed bottom-right strictly above the in-app mode bar on every panel geometry,
// with 8-point bezel containment and a >= 7.0 mm padded circular hit target.
struct CalendarAddFabGeom {
  int cx{0};
  int cy{0};
  int vis_r{22};
  int hit_r{34};
  int hit_pad{12};
};

inline constexpr CalendarAddFabGeom compute_calendar_add_fab_geom(
    int w, int h, bool round, bool wearable, int ppi,
    int corner_r = -1, int view_scale_pct = 0,
    int is_stationary_override = -1) noexcept {
  CalendarAddFabGeom g{};
  const auto ly = compute_panel_layout(
      w, h, round, wearable, ppi, corner_r, view_scale_pct, is_stationary_override);
  const int s = ly.scale_milli;
  const int min_hit = mm_to_px_for(kHitFloorPrimaryMm, ppi);
  const int min_hit_r = (min_hit + 1) / 2;

  g.vis_r = std::clamp(dp_px_for(22, s), 18, 34);
  g.hit_r = std::max(g.vis_r, min_hit_r);
  g.hit_pad = std::max(0, g.hit_r - g.vis_r);

  const int mode_bar_pad = std::max(dp_px_for(8, s), ly.dock_hit_r - ly.dock_r);
  const int mb_hit_top = std::min(ly.app_dock_y - ly.dock_r - mode_bar_pad,
                                  ly.app_dock_y - ly.dock_r - dp_px_for(12, s));
  g.cy = mb_hit_top - g.hit_r - std::max(2, dp_px_for(4, s));

  auto chk_circle_bezel = [&](int cx, int cy, int r, int margin) constexpr -> bool {
    const int rad = std::max(1, r);
    const int diag = (rad * 707) / 1000;
    if (!is_inside_bezel_for(cx, cy, w, h, round, wearable, margin + 1, ly.corner_r)) return false;
    const int pts[8][2] = {
        {cx - rad, cy}, {cx + rad, cy},
        {cx, cy - rad}, {cx, cy + rad},
        {cx - diag, cy - diag}, {cx + diag, cy - diag},
        {cx - diag, cy + diag}, {cx + diag, cy + diag},
    };
    for (int k = 0; k < 8; ++k) {
      if (!is_inside_bezel_for(pts[k][0], pts[k][1], w, h, round, wearable, margin, ly.corner_r)) {
        return false;
      }
    }
    return true;
  };

  const int margin = std::max(10, dp_px_for(12, s));
  const int span_a = band_safe_span_for(
      g.cy, 2 * g.vis_r, w, h, round, wearable, margin, ly.corner_r);
  g.cx = (w / 2) + (span_a / 2) - g.vis_r;
  while (g.cx > w / 2 && !chk_circle_bezel(g.cx, g.cy, g.vis_r, 4)) {
    --g.cx;
  }
  return g;
}

inline void register_music_lyrics_menu_btn_hit(
    FrameHitTable &ht, const MusicLyricsTransportGeom &g) {
  ht.add_circle(g.menu_cx, g.menu_cy, g.menu_vis_r,
                WidgetId::MUSIC_LYRICS_HUD_BTN,
                kHitTap | kHitFocusSlot | kHitFocusCircle, 0, g.menu_hit_pad);
}

inline void step_music_lyrics_auto_scroll(
    latter_core::MusicLyricsState &lyr, uint32_t pos_ms, uint32_t now_ms,
    int anchor_y_in_viewport, const int *line_doc_cys, int line_count, int max_scroll_px) noexcept {
  const int clamped_max = std::max(0, max_scroll_px);
  if (!lyr.synced || line_count <= 0 || line_doc_cys == nullptr) {
    lyr.scroll_px = std::clamp(lyr.scroll_px, 0, clamped_max);
    lyr.target_scroll_px = lyr.scroll_px;
    lyr.scroll_anim_start_ms = 0U;
    return;
  }

  const int act = lyr.find_active_line(pos_ms);
  const bool manual_override = (now_ms < lyr.manual_override_until_ms);
  if (manual_override) {
    lyr.active_line_idx = act;
    lyr.scroll_px = std::clamp(lyr.scroll_px, 0, clamped_max);
    lyr.target_scroll_px = lyr.scroll_px;
    lyr.scroll_anim_start_ms = 0U;
    return;
  }

  const int desired = (act >= 0 && act < line_count)
                          ? std::clamp(line_doc_cys[act] - anchor_y_in_viewport, 0, clamped_max)
                          : 0;
  if (lyr.active_line_idx < 0 && act >= 0) {
    lyr.active_line_idx = act;
    lyr.scroll_px = desired;
    lyr.from_scroll_px = desired;
    lyr.target_scroll_px = desired;
    lyr.scroll_anim_start_ms = 0U;
    return;
  }

  if (act != lyr.active_line_idx || desired != lyr.target_scroll_px) {
    lyr.active_line_idx = act;
    lyr.from_scroll_px = std::clamp(lyr.scroll_px, 0, clamped_max);
    lyr.target_scroll_px = desired;
    lyr.scroll_anim_start_ms = (lyr.from_scroll_px == desired) ? 0U : ((now_ms == 0U) ? 1U : now_ms);
  }

  if (lyr.scroll_anim_start_ms != 0U) {
    static constexpr uint32_t kLyricsEaseMs = 240U;
    const uint32_t elapsed = (now_ms >= lyr.scroll_anim_start_ms) ? (now_ms - lyr.scroll_anim_start_ms) : kLyricsEaseMs;
    if (elapsed >= kLyricsEaseMs) {
      lyr.scroll_px = lyr.target_scroll_px;
      lyr.scroll_anim_start_ms = 0U;
    } else {
      const float t = static_cast<float>(elapsed) * (1.0f / static_cast<float>(kLyricsEaseMs));
      const float u = 1.0f - t;
      const float eased = 1.0f - (u * u * u);
      const float cur = static_cast<float>(lyr.from_scroll_px) +
                        static_cast<float>(lyr.target_scroll_px - lyr.from_scroll_px) * eased;
      lyr.scroll_px = std::clamp(static_cast<int>(std::lround(cur)), 0, clamped_max);
    }
  } else {
    lyr.scroll_px = std::clamp(lyr.target_scroll_px, 0, clamped_max);
  }
}

// ==============================================================================
// 3. Host Hardware / Entity Bridge Enums & TouchGestureEngine
// ==============================================================================
enum class UiHostCmd : uint8_t {
  SCHEDULE_DISP_UPDATE = 0,
  SCHEDULE_BAND_DISP_UPDATE,
  WAKE_TO_ACTIVE,
  APPLY_POWER_POLICY,
  CANCEL_VOICE_ASSISTANT,
  ABORT_VOICE_ASSISTANT,
  CYCLE_PRIMARY_WAKE_WORD,
  SYNC_AUDIO_HW_STATE,
  DISMISS_NOTIFICATION,
  STOP_ALARM_SOUND,
  SYNC_DISPLAY_BRIGHTNESS,
  PAUSE_LOCAL_MEDIA_PLAYER,
  TOGGLE_HA_MUSIC,
  CLEAR_HA_MUSIC_QUEUE,
  MUSIC_STEP_VOLUME,
  PLAY_MUSIC_SLOT,
  FETCH_REMOTE_ART_DEBOUNCED,
  SPEAKER_TRANSFER_TO_TARGET,
  SPEAKER_CONTROL_TARGET,
  SPEAKER_JOIN_TARGET,
  SPEAKER_UNJOIN_TARGET,
  TRIGGER_SCREENSAVER_NOW,
  START_HIBERNATION_COUNTDOWN,
  START_INSTANT_HIBERNATION,
  TURN_SCREEN_OFF,
  RESTART_DEVICE,
  CHECK_FIRMWARE_UPDATE,
  TRIGGER_FIRMWARE_UPDATE,
  APPLY_THEME_PRESET,
  MENU_SCROLL_TRANSITION,
  FETCH_ON_DEMAND_CAMERA,
  RELEASE_CAMERA_ART,
  SYNC_CAMERA_STREAM,
  STOP_CAMERA_STREAM,
  STOP_DOORBELL_AUDIO,
  START_DOORBELL_PTT,
  START_CALENDAR_DICTATION,
  START_BROADCAST_DICTATION,
  START_REMOTE_DICTATION,
  APPLY_DEVICE_PREFS_EFFECTS,
  SET_LOCAL_SPEAKER_VOL_PCT,
  ENSURE_UI_ANIM_POLLER,
};

enum class UiSelectId : uint8_t {
  TAP_WAKE_MODE = 0,
  MUSIC_OVERLAY_STYLE,
  MUSIC_AUTO_OPEN,
  NAV_BAR_OVERFLOW,
  MUSIC_FULLSCREEN_ART_MODE,
  MUSIC_ALBUM_SORT_ORDER,
  MUSIC_ARTIST_ALBUM_SORT_ORDER,
  MUSIC_PODCAST_SORT_ORDER,
  VA_WAKE_WORD_MODE,
  VA_VISUAL_PROFILE,
  WW_SENS_OKAY_NABU,
  WW_SENS_HEY_LUNA,
  WW_SENS_HEY_JARVIS,
  WW_SENS_HEY_MYCROFT,
  WW_SENS_ALEXA,
  THEME_PALETTE,
  GLASS_STYLE,
  PICKUP_WAKE_MODE,
  DISPLAY_OFF_TIMEOUT,
  SCREENSAVER_MODE,
  SCREENSAVER_STYLE,
  SCREENSAVER_DOCKED_TIMEOUT,
  HIBERNATE_TIMEOUT_MODE,
  DEFAULT_START_APP,
  CLOCK_FACE_STYLE,
  TIME_FORMAT,
  HOME_CLOCK_TAP_ACTION,
  HOME_DATE_TAP_ACTION,
  HOME_WEATHER_TAP_ACTION,
  AUTO_BRIGHTNESS_MODE,
  BEDTIME_DISPLAY,
  CAMERA_DEFAULT_VIEW,
  CAMERA_CAROUSEL_INTERVAL,
  CAMERA_FRAMING,
  CAMERA_STREAM_MODE,
  CAMERA_DOORBELL_POPUP,
  BLE_BEACON_MODE,
};

enum class UiSwitchId : uint8_t {
  HOME_WEATHER_BG = 0,
  WEATHER_APP_BG,
  HOME_WAKE_GREETING,
  HOME_SHOW_DATE,
  HOME_SHOW_TIME,
  HOME_SHOW_WEATHER,
  HOME_SHOW_BATTERY,
  BLE_AREA_BEACON,
  GAME_SOUND,
  VA_WAKE_SCREEN,
  SCREENSAVER_PHOTO_CLOCK,
  BEDTIME_MODE,
  DO_NOT_DISTURB,
};

enum class UiNumberId : uint8_t {
  VOLUME_STEP_SIZE = 0,
  SPEAKER_VOLUME,
  ALERT_VOLUME,
  MANUAL_BRIGHTNESS,
  DAY_BRIGHTNESS,
  NIGHT_BRIGHTNESS,
  BEDTIME_BRIGHTNESS,
  DAY_START_HOUR,
  NIGHT_START_HOUR,
};

struct UiTouchRuntime {
  using ExecCmdFn = void (*)(UiHostCmd cmd, int arg0, int arg1);

  ExecCmdFn exec_cmd{nullptr};

  const char *friendly_name{""};
  const char *fw_version{""};
  std::string fw_latest_version{};
  bool usb_connected{false};
  bool panel_is_on{true};
  bool local_mp_playing{false};
  mutable float local_mp_volume{0.6f};
  int album_art_w{0};
  std::string track_title{};
  std::string track_artist{};
  std::string track_album{};
  bool time_valid{false};
  int time_year{2026};
  int time_month{1};
  int time_day{1};
  int time_hour{-1};
  int time_minute{-1};
  int time_day_of_week{-1};
  uint32_t time_epoch{0};

  UiThemeSlot theme_primary{};
  UiThemeSlot theme_secondary{};

  void cmd(UiHostCmd c, int a = 0, int b = 0) const {
    if (exec_cmd != nullptr) exec_cmd(c, a, b);
  }
  void schedule_disp() const { cmd(UiHostCmd::SCHEDULE_DISP_UPDATE); }
  void schedule_band_disp(int y0, int y1) const { cmd(UiHostCmd::SCHEDULE_BAND_DISP_UPDATE, y0, y1); }
  void schedule_slider_band_disp(const HitRegion &sl) const {
    const int by0 = std::max(0, static_cast<int>(sl.y0) - 2);
    const int by1 = std::min(SCREEN_H - 1, static_cast<int>(sl.y1) + 2);
    schedule_band_disp(by0, by1);
  }
  void apply_power_policy() const { cmd(UiHostCmd::APPLY_POWER_POLICY); }

  std::string_view select_opt(UiSelectId id) const noexcept;
  void set_select_opt(UiSelectId id, std::string_view opt, bool pub = false) const;
  bool sw_state(UiSwitchId id) const noexcept;
  void sw_toggle(UiSwitchId id) const;
  float num_val(UiNumberId id) const noexcept;
  void set_num_val(UiNumberId id, float v) const;
};

template <typename ColorT>
inline void apply_effective_theme_preset(const latter_core::DeviceRuntimeState &rs,
                                         const latter_core::PersistedDevicePrefs &prefs,
                                         uint32_t now_ms,
                                         ColorT &out_primary,
                                         ColorT &out_secondary) noexcept {
  out_secondary = ColorT{192, 192, 192};
  if (rs.showcase.is_active(now_ms) && rs.showcase.theme_override_mode != 0U) {
    switch (static_cast<latter_core::ShowcaseThemeMode>(rs.showcase.theme_override_mode)) {
      case latter_core::ShowcaseThemeMode::CUSTOM_RGB:
        apply_custom_rgb_harmony(rs.showcase.theme_override_rgb, out_primary, out_secondary);
        return;
      case latter_core::ShowcaseThemeMode::PINK:
        out_primary = ColorT{168, 120, 132};
        return;
      case latter_core::ShowcaseThemeMode::GREEN:
        out_primary = ColorT{66, 116, 83};
        return;
      case latter_core::ShowcaseThemeMode::BLUE:
        out_primary = ColorT{69, 110, 138};
        return;
      case latter_core::ShowcaseThemeMode::STEEL_BLUE:
      default:
        out_primary = ColorT{107, 142, 158};
        return;
    }
  }
  const std::string_view p(latter_core::pref_color_profile_cstr(prefs));
  if (p == "Custom") {
    apply_custom_rgb_harmony(prefs.custom_theme_rgb, out_primary, out_secondary);
  } else if (p == "Pink") {
    out_primary = ColorT{168, 120, 132};
  } else if (p == "Green") {
    out_primary = ColorT{66, 116, 83};
  } else if (p == "Blue") {
    out_primary = ColorT{69, 110, 138};
  } else {
    out_primary = ColorT{107, 142, 158};
  }
}

inline void apply_effective_theme_slots(const latter_core::DeviceRuntimeState &rs,
                                        const latter_core::PersistedDevicePrefs &prefs,
                                        uint32_t now_ms,
                                        UiThemeSlot out_primary,
                                        UiThemeSlot out_secondary) noexcept {
  UiColor p{};
  UiColor s{};
  apply_effective_theme_preset(rs, prefs, now_ms, p, s);
  out_primary.assign(p);
  out_secondary.assign(s);
}

struct DeviceUiCommandEffects {
  bool handled{false};
  bool wake_display{false};
  bool turn_screen_off{false};
  bool apply_theme{false};
  bool sync_brightness{false};
  bool apply_power{false};
  bool enter_screensaver{false};
  bool refresh_screensaver_in_place{false};
  bool fetch_screensaver_photo{false};
  bool dismiss_notification{false};
  bool ensure_anim_poller{false};
  bool schedule_disp{false};
  bool mark_dirty_full{false};
};

void activate_music_peer_tab(latter_core::MusicView target, uint32_t now_ms, bool immediate_fetch = false);
void enter_music_drilldown(latter_core::MusicView tab, latter_core::MusicDrilldown drill, uint32_t now_ms);

class TouchGestureEngine {
 public:
  UiTouchRuntime &runtime() { return rt_; }
  const UiTouchRuntime &runtime() const { return rt_; }

  void on_touch_down(int tx, int ty, uint32_t now_ms);
  void on_touch_move(int tx, int ty, uint32_t now_ms);
  void on_touch_up(uint32_t now_ms);
  void tick(uint32_t now_ms, bool from_render_frame = false);
  void on_input_event(const std::string &action, int delta, uint32_t now_ms);
  void navigate_home(uint32_t now_ms);
  void navigate_to_start_screen(uint32_t now_ms);
  bool navigate_route(std::string_view token, uint32_t now_ms);
  DeviceUiCommandEffects execute_device_ui_command(std::string_view cmd, uint32_t now_ms);
  DeviceUiCommandEffects clear_showcase(uint32_t now_ms);
  DeviceUiCommandEffects tick_showcase(uint32_t now_ms);

  // Internal cross-TU helpers (implemented in touch_engine.cpp / touch_dispatch_*.cpp / showcase_engine.cpp)
  void teardown_before_remote_nav_(latter_core::DeviceRuntimeState &rs, uint32_t now_ms, bool target_is_camera);
  DeviceUiCommandEffects execute_device_ui_command_impl_(std::string_view cmd, uint32_t now_ms, bool from_reel);
  bool try_commit_long_press_(uint32_t now_ms);
  bool try_commit_home_swipe_only_(bool is_release, uint32_t now_ms);
  bool try_commit_kinematic_swipe_(bool is_release, uint32_t now_ms);
  bool handle_pin_pad_tap(int tx, int ty, uint32_t now_ms);
  bool gate_or_dispatch_area_action(const std::string &domain_or_entity,
                                    const std::string &action, int level,
                                    const char *pin_prompt, uint32_t now_ms,
                                    std::string_view success_feedback = "");
  bool gate_or_dispatch_alarm_action(const std::string &action, uint32_t now_ms,
                                     std::string_view success_feedback = "");
  bool gate_or_dispatch_doorbell_unlock(uint32_t now_ms);

  bool handle_tap_nav_and_takeovers_(int tx, int ty, uint32_t now_ms, const HitRegion *hit, uint16_t hit_wid);
  bool handle_tap_music_(int tx, int ty, uint32_t now_ms, const HitRegion *hit, uint16_t hit_wid);
  bool handle_tap_home_area_(int tx, int ty, uint32_t now_ms, const HitRegion *hit, uint16_t hit_wid);
  bool handle_tap_time_cal_(int tx, int ty, uint32_t now_ms, const HitRegion *hit, uint16_t hit_wid);
  bool handle_tap_system_tools_(int tx, int ty, uint32_t now_ms, const HitRegion *hit, uint16_t hit_wid);
  bool handle_tap_cameras_games_(int tx, int ty, uint32_t now_ms, const HitRegion *hit, uint16_t hit_wid);

 private:
  friend struct UiTouchRuntime;
  friend void activate_music_peer_tab(latter_core::MusicView target, uint32_t now_ms, bool immediate_fetch);
  friend void enter_music_drilldown(latter_core::MusicView tab, latter_core::MusicDrilldown drill, uint32_t now_ms);

  static uint32_t now_or_hal_ms_(uint32_t fallback_ms = 0U) noexcept {
    const uint32_t h = latter_core::hal_millis_now();
    return (h != 0U) ? h : fallback_ms;
  }

  static UiNumberId brightness_number_id_for_kind_(latter_core::ActiveBrightnessTargetKind kind) noexcept {
    switch (kind) {
      case latter_core::ActiveBrightnessTargetKind::DAY:     return UiNumberId::DAY_BRIGHTNESS;
      case latter_core::ActiveBrightnessTargetKind::NIGHT:   return UiNumberId::NIGHT_BRIGHTNESS;
      case latter_core::ActiveBrightnessTargetKind::BEDTIME: return UiNumberId::BEDTIME_BRIGHTNESS;
      case latter_core::ActiveBrightnessTargetKind::MANUAL:
      default:                                               return UiNumberId::MANUAL_BRIGHTNESS;
    }
  }

  static int32_t resolve_touch_today_ymd_(const UiTouchRuntime &rt) noexcept {
    if (rt.time_valid && rt.time_year >= 2020) {
      return latter_core::make_ymd(rt.time_year, rt.time_month, rt.time_day);
    }
    return 20260101;
  }

  static void scrub_pin_and_pending_(TouchGestureEngine &eng, latter_core::DeviceRuntimeState &rs,
                                     bool clear_feedback_and_shortcut = true);
  static bool allow_active_touch_down_(TouchGestureEngine &eng, int tx, int ty, uint32_t now_ms);
  static bool handle_down_takeovers_(TouchGestureEngine &eng, int tx, int ty, uint32_t now_ms);
  static void handle_quick_actions_release_(TouchGestureEngine &eng, uint32_t now_ms,
                                            const HitRegion *start_slider);
  static void handle_down_alert_overlay_(TouchGestureEngine &eng, int tx, int ty, uint32_t now_ms);
  static bool handle_down_cameras_games_(TouchGestureEngine &eng, int tx, int ty, uint32_t now_ms,
                                         uint16_t wid);
  static bool handle_down_system_tools_(TouchGestureEngine &eng, int tx, int ty, uint32_t now_ms,
                                        const HitRegion *hit, uint16_t wid, uint32_t tkey);
  static bool handle_down_time_cal_(TouchGestureEngine &eng, int tx, int ty, uint32_t now_ms,
                                    const HitRegion *hit, uint16_t wid, uint32_t tkey);

  static void do_execute_area_action_();
  static void apply_optimistic_shortcut_feedback_(const std::string &entity_id,
                                                  const std::string &action,
                                                  const std::string &label,
                                                  latter_core::DeviceRuntimeState &rs,
                                                  uint32_t now_ms);
  static void activate_shortcut_item_(const latter_core::ShortcutItem &item,
                                      latter_core::ShortcutOrigin origin,
                                      latter_core::DeviceRuntimeState &rs,
                                      const UiTouchRuntime &rt,
                                      uint32_t now_ms);
  static void launch_dock_app_(int chosen_app, latter_core::DeviceRuntimeState &rs,
                               const UiTouchRuntime &rt, uint32_t now_ms);
  static void enter_settings_route_(latter_core::RouteId route_id,
                                    latter_core::ShortcutOrigin origin,
                                    latter_core::DeviceRuntimeState &rs,
                                    const UiTouchRuntime &rt,
                                    uint32_t now_ms);
  static void launch_shortcut_route_(latter_core::RouteId route_id,
                                     latter_core::ShortcutOrigin origin,
                                     latter_core::DeviceRuntimeState &rs,
                                     const UiTouchRuntime &rt,
                                     uint32_t now_ms);
  static bool return_from_shortcut_origin_(latter_core::DeviceRuntimeState &rs,
                                           const UiTouchRuntime &rt,
                                           uint32_t now_ms);
  static void handle_home_activity_action_(const HomeActivityItem *items, int count, int item_idx,
                                           bool quick_btn_tap, uint32_t now_ms,
                                           latter_core::DeviceRuntimeState &rs,
                                           latter_core::PersistedDevicePrefs &prefs,
                                           const UiTouchRuntime &rt);
  static void dispatch_music_play_item_(const std::string &media_id, const std::string &media_type,
                                        const std::string &item_name, std::string_view enqueue,
                                        bool radio_mode, latter_core::DeviceRuntimeState &rs,
                                        uint32_t now_ms);
  static std::string resolve_music_speaker_entity_(const latter_core::DeviceRuntimeState &rs);
  static int fetch_music_browse_for_current_view_(const latter_core::DeviceRuntimeState &rs, uint32_t now_ms);
  static bool open_music_row_action_sheet_(int slot_idx, latter_core::DeviceRuntimeState &rs, uint32_t now_ms);
  static bool handle_music_back_step_(latter_core::DeviceRuntimeState &rs, const UiTouchRuntime &rt,
                                      uint32_t now_ms);
  static void do_music_step_volume_(int dir, const UiTouchRuntime &rt,
                                    uint32_t now_ms, bool from_render_frame = false);
  static void do_music_toggle_mute_(const UiTouchRuntime &rt,
                                    uint32_t now_ms, bool from_popover);
  static void do_fetch_area_browse_();
  static void do_fetch_area_list_browse_();
  static void enter_home_hub_tab_(int target_tab, latter_core::DeviceRuntimeState &rs,
                                  const UiTouchRuntime &rt, uint32_t now_ms);
  static const HomeActivityItem *resolve_home_activities_(
      uint32_t now_ms, const latter_core::DeviceRuntimeState &rs,
      const latter_core::PersistedDevicePrefs &prefs,
      const UiTouchRuntime &rt, int &out_count,
      std::vector<HomeActivityItem> &fallback_buf);
  static int remote_key_for_widget_(uint16_t wid) noexcept;
  static void do_remote_send_key_(int key_idx, int target_slot, bool long_press = false,
                                  uint32_t now_override_ms = 0U);
  static void do_remote_step_volume_(int dir, int act_slot, const UiTouchRuntime &rt,
                                     uint32_t now_ms, bool from_render_frame = false);
  static void do_remote_toggle_mute_(int act_slot, const UiTouchRuntime &rt,
                                     uint32_t now_ms, bool from_popover);

  UiTouchRuntime rt_{};
  uint32_t last_touch_activity_ms_{0};
  uint32_t last_drag_sleep_rst_ms_{0};
  uint32_t hud_just_woken_ms_{0};
  bool wheel_drag_dirty_{false};
  bool pending_doorbell_unlock_{false};
  int music_scroll_last_y_{0};
  int snake_drag_x_{0};
  int snake_drag_y_{0};
  bool snake_drag_active_{false};
  std::string pending_pin_feedback_{};
};

TouchGestureEngine &touch_engine();
void activate_music_peer_tab(latter_core::MusicView target, uint32_t now_ms, bool immediate_fetch);
void enter_music_drilldown(latter_core::MusicView tab, latter_core::MusicDrilldown drill, uint32_t now_ms);
void request_music_lyrics_refresh(const std::string &track_key, const std::string &speaker_entity,
                                  uint32_t now_ms);

}  // namespace latter_ui
