#include "ui_pages.h"
#include "ui_app_module.h"
#include "ui_control_grid.h"
#include "ui_touch_engine.h"
#include "ui_touch_recognizer.h"
#include "touch_dispatch_internal.h"
#include "latter_actions.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace latter_ui {
using namespace latter_core;

void remote_dpad_feedback_dirty_band(int &out_y0, int &out_y1) noexcept {
  const UiDisplaySpec spec = current_display_spec();
  const RemoteDpadGeom dp = compute_remote_dpad_geom(spec);
  const AutoFontSizes fonts = compute_auto_font_sizes(spec);
  const int half_h = std::max({dp_px(16), (fonts.small + 1) / 2 + dp_px(6),
                               (inline_icon_px_for(fonts.small) + 1) / 2 + 2});
  const int lo = std::max(0, std::max(dp.cy + dp.r_out + 1, dp.hdr_y - half_h));
  const int hi = std::min(SCREEN_H - 1, std::min(dp.mode_bar_top - 1, dp.hdr_y + half_h));
  out_y0 = lo;
  out_y1 = std::max(out_y0, hi);
}

void remote_dpad_ring_dirty_band(int &out_y0, int &out_y1) noexcept {
  const RemoteDpadGeom dp = compute_remote_dpad_geom(current_display_spec());
  out_y0 = std::max(0, dp.cy - dp.r_out - dp_px(4));
  out_y1 = std::min(SCREEN_H - 1, dp.cy + dp.r_out + dp_px(4));
}

void remote_volume_dirty_band(int &out_y0, int &out_y1) noexcept {
  const auto &rs = runtime_state();
  const uint16_t caps = remote_vol_caps();
  const bool has_step = ((caps & (kRemVolSet | kRemVolStep)) != 0U);
  const bool has_mute = ((caps & kRemVolMute) != 0U);
  const bool has_hdr = ((caps & kRemVolHasLevel) != 0U) || (remote_target_vol_pct() >= 0) ||
                       (has_mute && remote_vol_muted());
  const VolumePopoverGeom g = compute_volume_popover_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      remote_mode_bar_count(rs), has_step, has_mute, has_hdr,
      LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  compute_volume_popover_dirty_band(g, out_y0, out_y1);
}

namespace {

struct RemoteModeBarIconCtx {
  bool has_mic{false};
  bool muted{false};
};

void draw_remote_mode_icon(Rgb565Surface &it, int g_idx, int bx, int by, int ir,
                           UiColor fg_c, bool sh, void *user_ctx) {
  const auto *mc = static_cast<const RemoteModeBarIconCtx *>(user_ctx);
  const bool has_mic = (mc != nullptr) && mc->has_mic;
  const bool muted = (mc != nullptr) && mc->muted;
  const int mdi_sz = std::max(16, 2 * ir);
  const char *vol_slug = muted ? "mdi:volume-off" : "mdi:volume-high";
  const char *slug = "mdi:arrow-left";
  if (g_idx == 0) {
    slug = "mdi:arrow-left";
  } else if (g_idx == 1) {
    slug = "mdi:home";
  } else if (has_mic && g_idx == 2) {
    slug = "mdi:microphone";
  } else {
    slug = vol_slug;
  }
  render_mdi_icon(it, slug, bx, by, mdi_sz, fg_c, sh);
}

void render_remote_mode_bar(Rgb565Surface &it, const UiFrameContext &ctx,
                            int active_global_idx, int remote_subpage) {
  auto &rs = runtime_state();
  const auto ly = layout();
  const bool has_mic = remote_has_mic_slot(rs);
  const int bar_count = remote_mode_bar_count(rs);
  int &win_start = rs.remote.mode_bar_win_start;
  win_start = get_mode_bar_start_index(bar_count, win_start, ly.dock_slot_count);
  if (active_global_idx < 0 && mode_bar_anim().target_active != -1) {
    mode_bar_anim().snap(win_start, -1);
  }
  const uint16_t caps = remote_vol_caps();
  const int vol_slot = remote_vol_slot_index(rs);
  const uint32_t vol_lp_bit = ((caps & kRemVolMute) != 0U) ? (1U << vol_slot) : 0U;
  const uint32_t dpad_lp_bits =
      (remote_subpage == RemoteSubpage::DPAD && !remote_dictation_active(rs))
          ? ((1U << 0) | (1U << 1))
          : 0U;
  const uint32_t eff_lp_mask = dpad_lp_bits | vol_lp_bit;
  RemoteModeBarIconCtx ic{has_mic, ((caps & kRemVolMute) != 0U) && remote_vol_muted()};
  ui::mode_bar(it, ctx.cx, bar_count, active_global_idx, win_start,
               ctx.theme_primary, ctx.col_white, draw_remote_mode_icon, &ic,
               eff_lp_mask, ctx.now_ms);
}

LATTER_NOINLINE void render_remote_devices_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                   int slot, const std::string &rem_name, bool is_fb,
                                                   const std::string &remote_action_feedback) {
  const auto ly = layout();
  const int cx = ctx.cx;
  const UiFontView font_small = ctx.font_small;
  const Color &col_silver = ctx.col_silver;
  const Color &col_white = ctx.col_white;
  const Color &col_slate = ctx.col_slate;
  const Color &col_red = ctx.col_red;
  const auto &slots = remote_slots();

  const int other_count = touch_detail::count_other_remote_slots(slot);
  const int max_rows = remote_devices_grid_rows();
  const int per_pg = remote_devices_grid_per_page();
  const int total_pages = std::max(1, (other_count + per_pg - 1) / per_pg);
  if (remote_control_page() < 0 || remote_control_page() >= total_pages) {
    remote_control_page() = 0;
  }
  const int cur_page = remote_control_page();

  std::string hdr_str = is_fb ? remote_action_feedback : to_ascii_upper(rem_name);
  hdr_str = fit_text_to_width_font(hdr_str, safe_span(ly.hdr_y, 18), font_small);
  int grid_top = ui::render_control_grid_header(
      it, ctx, hdr_str.c_str(), cur_page, total_pages, /*show_pips=*/false);
  const int grid_bot = ly.back_y - dp_px(24);

  // Compact [ Power | Menu ] hero strip wired directly to active device `slot`
  const int strip_h = std::clamp(dp_px(38), 32, dp_px(44));
  const int strip_hit_h = std::max(strip_h, ly.min_hit_px());
  const int strip_cy = (other_count == 0)
                           ? std::max(grid_top + strip_hit_h / 2 + dp_px(2), (grid_top + grid_bot) / 2)
                           : (grid_top + strip_hit_h / 2 + dp_px(2));
  const int side_inset = (!LATTER_ROUND_DISPLAY && ly.frame.w_dp >= 420) ? 24 : 14;
  const int strip_max_w = std::min(ly.max_content_w(520), ly.band_safe_span(strip_cy, strip_h, dp_px(side_inset)));
  HomeHubPillGeom strip_geoms[2]{};
  const int gn = compute_action_pill_row(
      2, strip_cy, strip_h, strip_max_w, dp_px(180), std::max(8, dp_px(12)),
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0,
      LATTER_PANEL_PPI, strip_geoms, dp_px(side_inset), LATTER_CORNER_R,
      LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  if (gn >= 1) {
    const auto &pg = strip_geoms[0];
    ui::action_pill(it, pg.cx - pg.w / 2, pg.w, pg.cy, pg.h,
                    col_red, ui::chrome_danger_bg(),
                    "Power", col_white, font_small, WidgetId::REMOTE_PRIMARY_PWR,
                    kHitTap, 0, pg.hit_h, "mdi:power");
  }
  if (gn >= 2) {
    const auto &mg = strip_geoms[1];
    ui::action_pill(it, mg.cx - mg.w / 2, mg.w, mg.cy, mg.h,
                    ui::chrome_card_brd_on(), ui::chrome_card_bg_off(),
                    "Menu", col_white, font_small, WidgetId::REMOTE_MENU_BTN,
                    kHitTap, 0, mg.hit_h, "mdi:menu");
  }
  grid_top = strip_cy + strip_hit_h / 2 + dp_px(8);

  if (other_count > 0) {
    const int start_idx = cur_page * per_pg;
    int vis_slots[9]{};
    const int vis_count = touch_detail::collect_other_remote_slots_window(
        slot, start_idx, vis_slots, std::min<int>(per_pg, 9));
    ui::ControlTileItem *tiles = ui::control_tile_scratch();
    char fallback_names[9][48]{};
    for (int row = 0; row < vis_count && row < 9; ++row) {
      const int s_idx = vis_slots[row];
      const auto &slot_item = slots[static_cast<size_t>(s_idx)];
      const bool is_dev_on = slot_item.is_on;

      const char *dev_title = slot_item.name.c_str();
      if (slot_item.name.empty()) {
        touch_detail::format_remote_entity_fallback_cstr(
            slot_item.entity_id, fallback_names[row], sizeof(fallback_names[row]));
        dev_title = fallback_names[row];
      }

      tiles[row] = ui::ControlTileItem{};
      ui::ControlTileItem &t = tiles[row];
      t.title = dev_title;
      t.subtitle = is_dev_on ? "On" : "Standby";
      t.active = false;
      t.is_two_zone = true;
      t.medallion_lit = is_dev_on;
      t.show_chevron = false;
      t.accent_c = is_dev_on ? col_silver : col_slate;
      t.title_c = col_white;
      t.subtitle_c = is_dev_on ? col_white : col_slate;
      t.mdi_icon = "mdi:power";
      t.medallion_wid = static_cast<uint16_t>(WidgetId::REMOTE_SEC_PWR + row);
      t.primary_wid = static_cast<uint16_t>(WidgetId::REMOTE_SLOT_CARD + row);
      t.param = static_cast<int16_t>(s_idx);
    }

    ui::ControlTileGridSpec gspec{};
    gspec.page_id = PageId::REMOTE;
    gspec.cur_page = cur_page;
    gspec.total_pages = total_pages;
    gspec.grid_top = grid_top;
    gspec.grid_bot = grid_bot;
    gspec.max_rows_override = max_rows;
    gspec.items = tiles;
    gspec.item_count = vis_count;
    ui::render_control_tile_grid(it, ctx, gspec);
  }

  render_back_button(it, cx, font_small, ly.back_y);
}

LATTER_NOINLINE void render_remote_volume_popover(Rgb565Surface &it, const UiFrameContext &ctx,
                                                 const DeviceRuntimeState &rs,
                                                 const VolumePopoverGeom &g) {
  const uint16_t caps = remote_vol_caps();
  const bool has_mute = (caps & kRemVolMute) != 0U;
  const bool muted = has_mute && remote_vol_muted();
  const int raw_pct = remote_target_vol_pct();

  const auto &gest = touch_gesture();
  const int cur_ctx = compute_touch_context(rs);
  uint16_t pressed_wid = WidgetId::NONE;
  if (gest.active && !gest.swipe_committed && !gest.tap_cancelled &&
      gest.start_page == PageId::REMOTE && gest.start_context == cur_ctx) {
    if (gest.pressed_wid == WidgetId::REMOTE_VOL_UP ||
        gest.pressed_wid == WidgetId::REMOTE_VOL_DOWN ||
        gest.pressed_wid == WidgetId::REMOTE_VOL_MUTE) {
      pressed_wid = gest.pressed_wid;
    }
  }

  ui::VolumePopoverViewSpec spec{};
  spec.vol_pct = (raw_pct >= 0) ? std::clamp(raw_pct, 0, 100) : 0;
  spec.half_step = (caps & kRemVolHalfStep) != 0U;
  const int raw_half = remote_target_vol_half_pct();
  spec.vol_half_pct = (raw_half >= 0) ? std::clamp(raw_half, 0, 200) : (spec.vol_pct * 2);
  spec.has_pct = (raw_pct >= 0) || ((caps & kRemVolHasLevel) != 0U);
  spec.muted = muted;
  spec.pressed_wid = pressed_wid;
  spec.wids = VolumePopoverWidgetIds{
      WidgetId::REMOTE_VOL_BACKDROP,
      WidgetId::REMOTE_VOL_MUTE,
      WidgetId::REMOTE_VOL_UP,
      WidgetId::REMOTE_VOL_DOWN,
  };
  ui::render_volume_popover(it, ctx, g, spec);
}

LATTER_NOINLINE void render_remote_dpad_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                const DeviceRuntimeState &rs, const UiDisplaySpec &spec,
                                                const std::string &rem_name, bool is_fb, bool is_dictating,
                                                const std::string &remote_action_feedback, int remote_subpage,
                                                bool register_hits, bool draw_mode_bar) {
  const auto ly = layout();
  const int cx = ctx.cx;
  const uint32_t now_ms = ctx.now_ms;
  const UiFontView font_btn_bold = ctx.font_btn_bold;
  const UiFontView font_small = ctx.font_small;
  const Color &theme_primary = ctx.theme_primary;
  const Color &col_silver = ctx.col_silver;
  const Color &col_white = ctx.col_white;
  const Color &col_slate = ctx.col_slate;

  const RemoteDpadGeom dp = compute_remote_dpad_geom(spec);

  const auto &gest = touch_gesture();
  const int cur_ctx = compute_touch_context(rs);
  uint16_t pressed_wid = WidgetId::NONE;
  if (register_hits && gest.active && !gest.swipe_committed && !gest.tap_cancelled &&
      gest.start_page == PageId::REMOTE && gest.start_context == cur_ctx) {
    if (gest.pressed_wid >= WidgetId::REMOTE_DPAD_UP &&
        gest.pressed_wid <= WidgetId::REMOTE_DPAD_OK) {
      pressed_wid = gest.pressed_wid;
    } else if (gest.long_press_wid >= WidgetId::REMOTE_DPAD_UP &&
               gest.long_press_wid <= WidgetId::REMOTE_DPAD_OK) {
      pressed_wid = gest.long_press_wid;
    }
  }

  const auto hold_brd = [&](uint16_t wid, Color base_brd) -> Color {
    if (!gest.active || gest.long_press_wid != wid) return base_brd;
    if (gest.long_press_fired) return col_silver;
    return gest.long_press_armed ? theme_primary : base_brd;
  };

  // Adaptive Frosted-Glass Concentric D-Pad (inner_hole_r avoids double-blending under center OK orb)
  const int dpad_cy = dp.cy;
  const int dpad_r_out = dp.r_out;
  const int dpad_r_in = dp.r_in;
  const int ok_r = dp.ok_r;
  render_glass_circle(it, cx, dpad_cy, dpad_r_out, kChromeGlassTint, kChromeCardBorder, dpad_r_in);
  fast_circle_aa(it, cx, dpad_cy, static_cast<float>(dpad_r_in), kChromeCardBorder, 1.5f);

  const int d_in = (dpad_r_in * 707) / 1000;
  const int d_out = ((dpad_r_out - 1) * 707) / 1000;
  fast_line(it, cx + d_in, dpad_cy + d_in, cx + d_out, dpad_cy + d_out, kChromeCardBorder);
  fast_line(it, cx - d_in, dpad_cy + d_in, cx - d_out, dpad_cy + d_out, kChromeCardBorder);
  fast_line(it, cx + d_in, dpad_cy - d_in, cx + d_out, dpad_cy - d_out, kChromeCardBorder);
  fast_line(it, cx - d_in, dpad_cy - d_in, cx - d_out, dpad_cy - d_out, kChromeCardBorder);

  const int arr_mid = dp.arr_mid;
  const int arr_px = std::clamp((dpad_r_out - dpad_r_in) / 3, std::max(18, dp_px(24)), dp_px(40));
  const float sector_hl_r = static_cast<float>(std::max(dp_px(16), (dpad_r_out - dpad_r_in) / 2 - dp_px(4)));
  struct DpadSector {
    uint16_t wid;
    const char *slug;
    int ax;
    int ay;
    int hw;
    int hh;
  };
  const DpadSector sectors[4] = {
      {WidgetId::REMOTE_DPAD_UP, "mdi:chevron-up", cx, dpad_cy - arr_mid, dp.hit_tangent, dp.hit_radial},
      {WidgetId::REMOTE_DPAD_DOWN, "mdi:chevron-down", cx, dpad_cy + arr_mid, dp.hit_tangent, dp.hit_radial},
      {WidgetId::REMOTE_DPAD_LEFT, "mdi:chevron-left", cx - arr_mid, dpad_cy, dp.hit_radial, dp.hit_tangent},
      {WidgetId::REMOTE_DPAD_RIGHT, "mdi:chevron-right", cx + arr_mid, dpad_cy, dp.hit_radial, dp.hit_tangent},
  };
  for (const auto &sec : sectors) {
    const bool is_hl = (pressed_wid == sec.wid);
    if (is_hl) {
      ui::draw_aa_disc(it, static_cast<float>(sec.ax), static_cast<float>(sec.ay),
                       sector_hl_r, theme_primary, 72);
      ui::draw_aa_ring(it, static_cast<float>(sec.ax), static_cast<float>(sec.ay),
                       sector_hl_r, 1.5f, theme_primary, 185);
    }
    const UiColor ic_col = is_hl ? mix_color_q8(theme_primary, col_white, 140) : col_white;
    render_mdi_icon(it, sec.slug, sec.ax, sec.ay, arr_px, ic_col, true);
    if (register_hits) {
      frame_hits().add_centered_rect(sec.ax, sec.ay, sec.hw, sec.hh, sec.wid, kHitTap);
    }
  }

  const bool ok_pressed = (pressed_wid == WidgetId::REMOTE_DPAD_OK);
  const Color ok_bg = ok_pressed ? ui::chrome_card_bg_on() : kChromeGlassTint;
  const Color ok_brd = register_hits ? hold_brd(WidgetId::REMOTE_DPAD_OK, theme_primary) : theme_primary;
  render_glass_circle(it, cx, dpad_cy, ok_r, ok_bg, ok_brd);
  if (register_hits && gest.active && gest.long_press_wid == WidgetId::REMOTE_DPAD_OK &&
      (gest.long_press_armed || gest.long_press_fired)) {
    const uint32_t hold_now =
        (now_ms != 0U) ? now_ms
                       : ((hal_millis_now() != 0U) ? hal_millis_now() : gest.last_touch_ms);
    const uint32_t diff = static_cast<uint32_t>(hold_now - gest.start_ms);
    const uint32_t elapsed = (diff < 0x80000000U) ? diff : 0U;
    const float prog = gest.long_press_fired
                           ? 1.0f
                           : std::clamp(static_cast<float>(elapsed) /
                                            static_cast<float>(kinematics::kLongPressHoldMs),
                                        0.0f, 1.0f);
    ui::draw_aa_arc(it, static_cast<float>(cx), static_cast<float>(dpad_cy),
                    static_cast<float>(ok_r), std::max(2.0f, dp_f(2.5f)), prog,
                    gest.long_press_fired ? col_white : col_silver, 220);
  }
  ui::shadow_print(it, cx, dpad_cy, font_btn_bold, ok_pressed ? col_silver : col_white,
                   TextAlign::CENTER, "OK");
  if (register_hits) {
    frame_hits().add_circle(cx, dpad_cy, ok_r, WidgetId::REMOTE_DPAD_OK,
                            kHitTap | kHitLongPress | kHitCircle);
  }

  if (dp.show_header) {
    const int sw_y = dp.hdr_y;
    const int sw_span = ly.safe_span(sw_y, dp_px(16));
    int sw_vis_w = dp_px(140);
    if (is_fb) {
      const std::string fit_fb = fit_text_to_width_font(remote_action_feedback, sw_span, font_small);
      ui::shadow_print(it, cx, sw_y, font_small, col_silver, TextAlign::CENTER, fit_fb.c_str());
    } else {
      sw_vis_w = ui::context_switcher_row(it, cx, sw_y, sw_span, "mdi:power", rem_name,
                                          font_small, kAutoFonts.small, col_silver, col_slate,
                                          "mdi:power");
    }
    if (register_hits) {
      const int dpad_outer_bot = dp.cy + dp.r_out + dp.outer_pad;
      const int mode_raw_top = ly.app_dock_y - ly.dock_r - 1;
      const int max_half = std::max(10, std::min(mode_raw_top - sw_y, sw_y - (dpad_outer_bot + 1)));
      const int slot_hit_h = std::min(dp_px(32), std::max(20, 2 * max_half));
      const int slot_hit_pad = std::max(0, (ly.min_hit_px() - slot_hit_h + 1) / 2);
      const int safe_pill_w = ly.band_safe_span(sw_y, slot_hit_h, dp_px(12));
      const int slot_hit_w = std::max(
          ly.min_hit_px(),
          std::min(safe_pill_w, std::max(std::max(dp_px(160), ly.min_hit_px() * 2), sw_vis_w + dp_px(28))));
      frame_hits().add_centered_rect(cx, sw_y, slot_hit_w, slot_hit_h,
                                     WidgetId::REMOTE_SLOT_PILL, kHitTap, 0, slot_hit_pad);
    }
  }

  if (draw_mode_bar) {
    const int dpad_active_idx = (is_dictating && remote_has_mic_slot(rs)) ? 2 : -1;
    render_remote_mode_bar(it, ctx, dpad_active_idx, remote_subpage);
  }
}

}  // namespace

void render_tv_remote_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  auto &rs = runtime_state();
  const uint32_t now_ms = ctx.now_ms;
  const int remote_subpage = rs.nav.remote_subpage;
  const std::string &remote_action_feedback = rs.remote.action_feedback;
  const uint32_t remote_feedback_timer = rs.remote.feedback_timer;

  const int slot = resolve_active_remote_slot(rs.remote.active_slot);
  rs.remote.active_slot = slot;

  const auto *active_item = remote_slot_at(slot);
  std::string rem_name = (active_item != nullptr) ? active_item->name : std::string{};
  if (rem_name.empty()) {
    rem_name = (active_item != nullptr) ? format_remote_entity_fallback(active_item->entity_id) : std::string{};
    if (rem_name.empty()) rem_name = "TV Remote";
  }

  const bool is_dictating = remote_dictation_active(rs);
  const bool is_fb = !remote_action_feedback.empty() &&
                     (is_dictating ||
                      is_feedback_active(now_ms, remote_feedback_timer,
                                         kRemoteFeedbackDurationMs, remote_action_feedback));

  if (remote_subpage == RemoteSubpage::DEVICES) {
    render_remote_devices_subpage(it, ctx, slot, rem_name, is_fb, remote_action_feedback);
    return;
  }

  const UiDisplaySpec spec = current_display_spec();
  const uint16_t vol_caps = remote_vol_caps();
  const bool has_step = (vol_caps & (kRemVolSet | kRemVolStep)) != 0U;
  const bool has_mute = (vol_caps & kRemVolMute) != 0U;
  const bool vol_open = (remote_subpage == RemoteSubpage::VOLUME) && (has_step || has_mute);

  if (vol_open) {
    render_remote_dpad_subpage(it, ctx, rs, spec, rem_name, false, false, remote_action_feedback,
                               remote_subpage, /*register_hits=*/false, /*draw_mode_bar=*/false);
    const bool has_hdr = ((vol_caps & kRemVolHasLevel) != 0U) || (remote_target_vol_pct() >= 0) ||
                         (has_mute && remote_vol_muted());
    const VolumePopoverGeom g = compute_volume_popover_geom(
        SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
        remote_mode_bar_count(rs), has_step, has_mute, has_hdr,
        LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
    render_remote_volume_popover(it, ctx, rs, g);
    render_remote_mode_bar(it, ctx, remote_vol_slot_index(rs), remote_subpage);
    return;
  }

  render_remote_dpad_subpage(it, ctx, rs, spec, rem_name, is_fb, is_dictating, remote_action_feedback,
                             RemoteSubpage::DPAD, /*register_hits=*/true, /*draw_mode_bar=*/true);
}

namespace touch_detail {

int remote_key_for_widget(uint16_t wid) noexcept {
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

void send_remote_key(int key_idx, int target_slot, bool long_press, uint32_t now_override_ms) {
  auto &rs = runtime_state();
  const uint32_t now_ms = now_or_hal_ms(now_override_ms);
  stop_remote_dictation_if_active(rs, touch_engine().runtime(), now_ms);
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
  const auto *slot_item = remote_slot_at(res_slot);
  if (k == 9 && slot_item != nullptr && !slot_item->name.empty()) {
    rs.remote.action_feedback = "Power: " + slot_item->name;
  } else {
    rs.remote.action_feedback = long_press ? kHoldFeedback[k] : kFeedback[k];
  }
  rs.remote.feedback_timer = now_ms;
  if (!remote_slots().empty()) {
    latter_core::emit_remote_action(slot_1based, act, cmd);
  }
}

void step_remote_volume(int dir, int act_slot, const UiTouchRuntime &rt,
                        uint32_t now_ms, bool from_render_frame) {
  auto &rs = runtime_state();
  rs.remote.vol_subpage_enter_ms = (now_ms == 0U) ? 1U : now_ms;
  const uint16_t caps = remote_vol_caps();
  const bool was_muted = remote_vol_muted();
  bool unmuted = false;
  if ((caps & kRemVolStep) != 0U) {
    send_remote_key((dir > 0) ? 7 : 8, act_slot, false, now_ms);
  } else if ((caps & kRemVolSet) != 0U && remote_target_vol_pct() >= 0) {
    constexpr int kRemoteSetOnlyStepPct = 5;
    const int next_pct = std::clamp(remote_target_vol_pct() + dir * kRemoteSetOnlyStepPct, 0, 100);
    set_remote_local_volume(next_pct, now_ms);
    if (was_muted && dir > 0 && next_pct > 0) {
      set_remote_local_mute(false, now_ms);
      unmuted = true;
    }
    if (!remote_slots().empty()) {
      latter_core::emit_remote_action(act_slot + 1, "volume_set", "", 0.0f, next_pct);
    }
  } else {
    send_remote_key((dir > 0) ? 7 : 8, act_slot, false, now_ms);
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

void toggle_remote_mute(int act_slot, const UiTouchRuntime &rt,
                        uint32_t now_ms, bool from_popover) {
  auto &rs = runtime_state();
  const bool next_m = !remote_vol_muted();
  set_remote_local_mute(next_m, now_ms);
  if (!remote_slots().empty()) {
    latter_core::emit_remote_action(act_slot + 1, "volume_mute");
  }
  if (from_popover) {
    rs.remote.vol_subpage_enter_ms = (now_ms == 0U) ? 1U : now_ms;
  } else {
    rs.remote.action_feedback = next_m ? "Muted" : "Unmuted";
    rs.remote.feedback_timer = now_or_hal_ms(now_ms);
  }
  mark_dirty_full();
  rt.schedule_disp();
}

}  // namespace touch_detail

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
  if (!remote_slots().empty()) {
    latter_core::emit_remote_action(slot_num, "select_slot");
  }
}

class RemoteAppModule final : public IApp {
 public:
  int id() const noexcept override { return PageId::REMOTE; }
  const char *route() const noexcept override { return "app:remote"; }
  bool has_mode_bar() const noexcept override { return true; }
  bool uses_wallpaper_backdrop() const noexcept override { return true; }
  bool is_at_root(const DeviceRuntimeState &rs, const PersistedDevicePrefs &) const noexcept override {
    return rs.nav.remote_subpage == RemoteSubpage::DPAD ||
           rs.nav.remote_subpage == RemoteSubpage::VOLUME;
  }
  void on_enter(uint32_t) noexcept override {
    runtime_state().remote.mode_bar_win_start = 0;
    touch_detail::snap_mode_bar_entry(0, -1);
  }
  void on_exit(uint32_t now_ms) noexcept override {
    auto &rs = runtime_state();
    touch_detail::stop_remote_dictation_if_active(rs, touch_engine().runtime(), now_ms);
    reconcile_deferred_remote_config_on_exit(now_ms);
    rs.remote.mode_bar_win_start = 0;
    rs.remote.vol_subpage_enter_ms = 0U;
  }
  uint32_t state_rev(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const auto &rem = remote_state();
    const auto &tg = touch_gesture();
    Fnv1a32 h;
    h.add_i32(rs.nav.remote_subpage);
    h.add_i32(rs.remote.active_slot);
    h.add_i32(rs.remote.control_page);
    if (!mode_bar_anim().is_animating()) {
      h.add_i32(rs.remote.mode_bar_win_start);
    }
    h.add_u32((rem.catalog_rev ^ rem.live_rev) ^ static_cast<uint32_t>(rem.configured_count));
    const int rem_vol_sig_src = ((rs.remote.vol_caps & kRemVolHalfStep) != 0U)
                                    ? remote_target_vol_half_pct()
                                    : remote_target_vol_pct();
    const uint32_t vol_sig_val = (rs.nav.remote_subpage == RemoteSubpage::VOLUME)
                                     ? ((remote_target_vol_pct() >= 0) ? 1U : 0U)
                                     : static_cast<uint32_t>(rem_vol_sig_src);
    h.add_u32(vol_sig_val);
    h.add_bool(rs.remote.vol_muted);
    h.add_u32(rs.remote.vol_caps);
    h.add_u32(rs.remote.remote_caps);
    h.add_bool(rs.remote.dictation_active);
    if (rs.nav.remote_subpage == RemoteSubpage::DEVICES || rs.remote.dictation_active) {
      h.add_u32(tg.pressed_wid);
      h.add_u32(tg.long_press_wid);
      const bool fb_vis = !rs.remote.action_feedback.empty() &&
                          (rs.remote.dictation_active ||
                           is_feedback_active(ctx.now_ms, rs.remote.feedback_timer,
                                              kRemoteFeedbackDurationMs, rs.remote.action_feedback));
      h.add_bool(fb_vis);
      if (fb_vis) h.add_str(rs.remote.action_feedback);
    }
    h.add_str(rs.remote.vol_target_name);
    h.add_u32(static_cast<uint32_t>(rs.remote.slots.size()));
    for (const auto &slot : rs.remote.slots) {
      h.add_str(slot.entity_id);
      h.add_str(slot.name);
      h.add_bool(slot.is_on);
    }
    return h.finish_non_zero();
  }
  void render(Rgb565Surface &it, const UiFrameContext &ctx) override {
    render_tv_remote_page(it, ctx);
  }
  bool on_swipe(const SwipeEvent &ev) override {
    auto &rs = runtime_state();
    const auto &ly = layout();
    const int vis_cap = std::clamp(ly.dock_slot_count, 1, kMaxDockSlots);
    const int bar_count = remote_mode_bar_count(rs);
    if (ev.h_dir != 0 && bar_count > vis_cap && ev.start_y >= ly.mode_bar_zone_top()) {
      touch_detail::commit_swipe_gesture(ev.now_ms);
      step_mode_bar_window_page(rs.remote.mode_bar_win_start, ev.h_dir, bar_count, vis_cap);
      if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
        rs.remote.vol_subpage_enter_ms = (ev.now_ms == 0U) ? 1U : ev.now_ms;
      }
      if (ev.rt != nullptr) ev.rt->schedule_disp();
      return true;
    }
    if (rs.nav.remote_subpage == RemoteSubpage::DEVICES &&
        ev.h_dir != 0 && ev.start_y < ly.back_y - dp_px(20)) {
      const int act_slot = resolve_active_remote_slot(rs.remote.active_slot);
      const int other_count = touch_detail::count_other_remote_slots(act_slot);
      const int per_pg = remote_devices_grid_per_page();
      bool changed = false;
      remote_control_page() = touch_detail::step_h_pager_swipe(
          remote_control_page(), 0, std::max(1, (other_count + per_pg - 1) / per_pg) - 1,
          ev.h_dir, false, PageId::REMOTE, ev.now_ms, changed);
      if (changed) mark_dirty_full();
      if (ev.rt != nullptr) ev.rt->schedule_disp();
      return true;
    }
    return false;
  }
  void touch_context_bits(const DeviceRuntimeState &rs, int &out_sub, int &out_drill) const noexcept override {
    out_sub = rs.nav.remote_subpage;
    out_drill = 0;
  }
  bool live_sec_active(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    if (dirty_band().last_page != PageId::REMOTE) {
      last_vol_pct_ = -1;
      has_vol_pct_ = false;
      last_fb_vis_ = false;
    }
    if (rs.remote.dictation_active) return true;
    const int cur_sub = compute_active_subpage_id(rs);
    if (rs.nav.remote_subpage == RemoteSubpage::DPAD) {
      last_vol_pct_ = -1;
      has_vol_pct_ = false;
      const bool fb_vis = !rs.remote.action_feedback.empty() &&
                          (rs.remote.dictation_active ||
                           is_feedback_active(ctx.now_ms, rs.remote.feedback_timer,
                                              kRemoteFeedbackDurationMs, rs.remote.action_feedback));
      if (dirty_band().last_page != PageId::REMOTE || dirty_band().last_subpage != cur_sub) {
        last_fb_vis_ = fb_vis;
      } else if (fb_vis != last_fb_vis_) {
        last_fb_vis_ = fb_vis;
        if (!fb_vis) {
          int fy0 = 0, fy1 = SCREEN_H - 1;
          remote_dpad_feedback_dirty_band(fy0, fy1);
          mark_dirty_band(fy0, fy1);
        }
      }
      return false;
    }
    last_fb_vis_ = false;
    if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
      const int cur_vol = ((remote_vol_caps() & kRemVolHalfStep) != 0U)
                              ? std::clamp(remote_target_vol_half_pct(), -1, 200)
                              : ((remote_target_vol_pct() >= 0)
                                     ? (std::clamp(remote_target_vol_pct(), 0, 100) * 2)
                                     : -1);
      if (dirty_band().last_page != PageId::REMOTE || dirty_band().last_subpage != cur_sub ||
          !has_vol_pct_) {
        last_vol_pct_ = cur_vol;
        has_vol_pct_ = true;
        return false;
      }
      if (cur_vol != last_vol_pct_) {
        last_vol_pct_ = cur_vol;
        const bool dock_or_scroll =
            rs.nav.menu_scroll_active ||
            any_dock_anim_active(PageId::REMOTE, 0, ctx.now_ms) ||
            any_vert_bounce_active(PageId::REMOTE, ctx.now_ms);
        if (dock_or_scroll) return true;
        int vy0 = 0, vy1 = SCREEN_H - 1;
        remote_volume_dirty_band(vy0, vy1);
        mark_dirty_band(vy0, vy1);
      }
      return false;
    }
    last_vol_pct_ = -1;
    has_vol_pct_ = false;
    return false;
  }
  bool on_touch_down(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    auto &gest = touch_gesture();
    const auto &ly = layout();
    const uint16_t wid = ev.widget_id;
    const uint32_t now_ms = ev.now_ms;
    const uint32_t tkey = make_tap_target_key(PageId::REMOTE, wid, ev.param);

    const int act_slot = resolve_active_remote_slot(rs.remote.active_slot);
    rs.remote.active_slot = act_slot;

    if (ev.hit != nullptr && (ev.hit->flags & kHitLongPress) != 0U) {
      gest.arm_long_press(wid, ev.param);
      gest.pressed_wid = wid;
      schedule_core_timeout(kTimeoutTouchLongPressId, kinematics::kLongPressHoldMs, []() {
        touch_engine().tick(touch_detail::now_or_hal_ms(last_user_touch_ms()));
      });
      if (wid == WidgetId::REMOTE_DPAD_OK) {
        int ry0 = 0, ry1 = SCREEN_H - 1;
        remote_dpad_ring_dirty_band(ry0, ry1);
        rt.schedule_band_disp(ry0, ry1);
      } else {
        rt.schedule_band_disp(std::max(0, static_cast<int>(ev.hit->y0) - 6),
                              std::min(SCREEN_H - 1, static_cast<int>(ev.hit->y1) + 6));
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
        touch_detail::arm_remote_dpad_repeat_timeout();
        if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
          touch_detail::step_remote_volume(
              (wid == WidgetId::REMOTE_VOL_UP) ? 1 : -1, act_slot, rt, now_ms);
        } else {
          int vy0 = 0, vy1 = SCREEN_H - 1;
          remote_volume_dirty_band(vy0, vy1);
          rt.schedule_band_disp(vy0, vy1);
        }
      }
      return true;
    }

    uint16_t eff_wid = wid;
    uint32_t eff_tkey = tkey;
    if (eff_wid == WidgetId::NONE ||
        (eff_wid == WidgetId::REMOTE_SLOT_PILL && (ev.hit == nullptr || !ev.hit->contains(ev.tx, ev.ty)))) {
      const RemoteDpadGeom dp = compute_remote_dpad_geom(current_display_spec());
      const uint16_t dpad_wid = resolve_remote_dpad_widget(ev.tx, ev.ty, dp);
      if (dpad_wid != WidgetId::NONE) {
        eff_wid = dpad_wid;
        eff_tkey = make_tap_target_key(PageId::REMOTE, eff_wid, 0);
      }
    }

    if (eff_wid >= WidgetId::REMOTE_DPAD_UP && eff_wid <= WidgetId::REMOTE_DPAD_RIGHT) {
      const int remote_key = touch_detail::remote_key_for_widget(eff_wid);
      gest.pressed_wid = eff_wid;
      gest.arm_repeat(eff_wid);
      touch_detail::arm_remote_dpad_repeat_timeout();
      if (remote_key >= 0 && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, eff_tkey)) {
        touch_detail::send_remote_key(remote_key, act_slot, false, now_ms);
      }
      schedule_remote_dpad_and_feedback_band(rt);
    }
    return true;
  }
  bool on_hit(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    const uint16_t wid = ev.widget_id;
    const uint32_t now_rel = ev.now_ms;
    const uint32_t tkey = make_tap_target_key(PageId::REMOTE, wid, ev.param);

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
      rt.schedule_disp();
    };

    if (touch_detail::handle_mode_bar_window_tap(
            wid, ev.hit, now_rel, PageId::REMOTE, bar_count,
            rs.remote.mode_bar_win_start, rt,
            [&]() {
              if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
                rs.remote.vol_subpage_enter_ms = (now_rel == 0U) ? 1U : now_rel;
              }
            })) {
      return true;
    }

    if (ev.hit != nullptr &&
        wid >= WidgetId::MODE_BAR_SLOT_BASE &&
        wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots) {
      const auto slot_kind = touch_detail::map_remote_mode_bar_slot(
          static_cast<int>(ev.param), remote_has_mic_slot(rs));
      switch (slot_kind) {
        case touch_detail::RemModeSlot::BACK:
          if (remote_dictation_active(rs)) {
            if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
              touch_detail::stop_remote_dictation_if_active(rs, rt, now_rel, "Cancelled");
              mode_bar_anim().snap(rs.remote.mode_bar_win_start, -1);
              mark_dirty_full();
              rt.schedule_disp();
            }
          } else if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
            if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
              rs.nav.remote_subpage = RemoteSubpage::DPAD;
              rs.remote.vol_subpage_enter_ms = 0U;
              mode_bar_anim().snap(0, -1);
              touch_detail::send_remote_key(5, act_slot, false, now_rel);
              mark_dirty_full();
              rt.schedule_disp();
            }
          } else if (rs.nav.remote_subpage != RemoteSubpage::DPAD) {
            if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
              return_to_dpad();
            }
          } else if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
            touch_detail::send_remote_key(5, act_slot, false, now_rel);
            schedule_remote_feedback_band(rt);
          }
          break;
        case touch_detail::RemModeSlot::HOME:
          if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
            const bool was_vol = (rs.nav.remote_subpage == RemoteSubpage::VOLUME);
            if (was_vol) {
              rs.nav.remote_subpage = RemoteSubpage::DPAD;
              rs.remote.vol_subpage_enter_ms = 0U;
              mode_bar_anim().snap(0, -1);
            }
            touch_detail::send_remote_key(6, act_slot, false, now_rel);
            if (was_vol) {
              mark_dirty_full();
              rt.schedule_disp();
            } else if (rs.nav.remote_subpage == RemoteSubpage::DPAD) {
              schedule_remote_feedback_band(rt);
            } else {
              rt.schedule_disp();
            }
          }
          break;
        case touch_detail::RemModeSlot::MIC:
          if (remote_has_mic_slot(rs) &&
              touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
            if (remote_dictation_active(rs)) {
              touch_detail::stop_remote_dictation_if_active(rs, rt, now_rel, "Cancelled");
              mode_bar_anim().snap(rs.remote.mode_bar_win_start, -1);
              mark_dirty_full();
              rt.schedule_disp();
            } else {
              rs.nav.remote_subpage = RemoteSubpage::DPAD;
              rs.remote.vol_subpage_enter_ms = 0U;
              start_remote_dictation(now_rel, rs);
              latter_runtime().start_dictation(DictationTarget::Remote);
              mark_dirty_full();
              rt.schedule_disp();
            }
          }
          break;
        case touch_detail::RemModeSlot::VOLUME:
          if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
            touch_detail::stop_remote_dictation_if_active(rs, rt, now_rel);
            if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
              return_to_dpad();
            } else if ((remote_vol_caps() & (kRemVolSet | kRemVolStep | kRemVolMute)) == 0U) {
              rs.remote.action_feedback = "No volume control";
              rs.remote.feedback_timer = touch_detail::now_or_hal_ms(now_rel);
              schedule_remote_feedback_band(rt);
            } else {
              rs.nav.remote_subpage = RemoteSubpage::VOLUME;
              rs.remote.vol_subpage_enter_ms = (now_rel == 0U) ? 1U : now_rel;
              rs.remote.action_feedback.clear();
              mark_dirty_full();
              rt.schedule_disp();
            }
          }
          break;
      }
      return true;
    }

    if (rs.nav.remote_subpage == RemoteSubpage::DPAD) {
      if (wid == WidgetId::REMOTE_SLOT_PILL &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        touch_detail::stop_remote_dictation_if_active(rs, rt, now_rel);
        rs.nav.remote_subpage = RemoteSubpage::DEVICES;
        rs.remote.vol_subpage_enter_ms = 0U;
        rs.remote.action_feedback.clear();
        mark_dirty_full();
        rt.schedule_disp();
      } else if (wid == WidgetId::REMOTE_DPAD_OK &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        touch_detail::send_remote_key(4, act_slot, false, now_rel);
        schedule_remote_feedback_band(rt);
      }
    } else if (rs.nav.remote_subpage == RemoteSubpage::DEVICES) {
      if ((wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_RIGHT) &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        const int other_count = touch_detail::count_other_remote_slots(act_slot);
        const int per_pg = remote_devices_grid_per_page();
        const int max_pg = std::max(0, (other_count - 1) / per_pg);
        remote_control_page() = std::clamp(
            remote_control_page() + ((wid == WidgetId::CHEVRON_LEFT) ? -1 : 1), 0, max_pg);
        mark_dirty_full();
        rt.schedule_disp();
      } else if (wid == WidgetId::REMOTE_PRIMARY_PWR &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        touch_detail::send_remote_key(9, act_slot, false, now_rel);
        rt.schedule_disp();
      } else if (wid == WidgetId::REMOTE_MENU_BTN &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        touch_detail::send_remote_key(10, act_slot, false, now_rel);
        rt.schedule_disp();
      } else if (ev.hit != nullptr &&
                 wid >= WidgetId::REMOTE_SEC_PWR && wid < WidgetId::REMOTE_SEC_PWR + 9 &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        touch_detail::send_remote_key(9, static_cast<int>(ev.param), false, now_rel);
        rt.schedule_disp();
      } else if (ev.hit != nullptr &&
                 wid >= WidgetId::REMOTE_SLOT_CARD && wid < WidgetId::REMOTE_SLOT_CARD + 9 &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        touch_detail::stop_remote_dictation_if_active(rs, rt, now_rel);
        rs.remote.active_slot = static_cast<int>(ev.param);
        remote_control_page() = 0;
        rs.remote.action_feedback.clear();
        do_remote_select_slot(static_cast<int>(ev.param) + 1);
        return_to_dpad();
      }
    } else if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
      if (wid == WidgetId::REMOTE_VOL_BACKDROP &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_DISMISS, tkey)) {
        return_to_dpad();
      } else if (wid == WidgetId::REMOTE_VOL_MUTE &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        touch_detail::toggle_remote_mute(act_slot, rt, now_rel, /*from_popover=*/true);
      }
    }
    return true;
  }
  bool on_long_press(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    const int act_slot = resolve_active_remote_slot(rs.remote.active_slot);
    rs.remote.active_slot = act_slot;
    if (ev.widget_id >= WidgetId::MODE_BAR_SLOT_BASE &&
        ev.widget_id < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots) {
      const auto slot_kind = touch_detail::map_remote_mode_bar_slot(
          static_cast<int>(ev.param), remote_has_mic_slot(rs));
      if (slot_kind == touch_detail::RemModeSlot::VOLUME) {
        if ((remote_vol_caps() & kRemVolMute) != 0U) {
          const uint32_t tkey = make_tap_target_key(PageId::REMOTE, ev.widget_id, ev.param);
          if (touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
            touch_detail::toggle_remote_mute(
                act_slot, rt, ev.now_ms, rs.nav.remote_subpage == RemoteSubpage::VOLUME);
            return true;
          }
        }
        rt.schedule_disp();
        return true;
      }
      int remote_key = -1;
      switch (slot_kind) {
        case touch_detail::RemModeSlot::BACK:
          if (rs.nav.remote_subpage == RemoteSubpage::DPAD) remote_key = 5;
          break;
        case touch_detail::RemModeSlot::HOME:
          remote_key = 6;
          break;
        case touch_detail::RemModeSlot::MIC:
        default:
          break;
      }
      if (remote_key >= 0) {
        const uint32_t tkey = make_tap_target_key(PageId::REMOTE, ev.widget_id, ev.param);
        if (touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          touch_detail::send_remote_key(remote_key, act_slot, true, ev.now_ms);
          if (rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
            rs.remote.vol_subpage_enter_ms = (ev.now_ms == 0U) ? 1U : ev.now_ms;
          }
          rt.schedule_disp();
          return true;
        }
      }
    } else if (rs.nav.remote_subpage == RemoteSubpage::DPAD) {
      const int remote_key = touch_detail::remote_key_for_widget(ev.widget_id);
      if (remote_key >= 0) {
        const uint32_t tkey = make_tap_target_key(PageId::REMOTE, ev.widget_id, ev.param);
        if (touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          touch_detail::send_remote_key(remote_key, act_slot, true, ev.now_ms);
          rt.schedule_disp();
          return true;
        }
      }
    }
    return false;
  }

 private:
  mutable int last_vol_pct_{-1};
  mutable bool has_vol_pct_{false};
  mutable bool last_fb_vis_{false};
};

}  // namespace

IApp &remote_app_module() noexcept {
  static RemoteAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
