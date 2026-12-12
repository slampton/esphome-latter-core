#include "ui_pages.h"
#include "ui_control_grid.h"
#include "ui_touch_engine.h"
#include "ui_touch_recognizer.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace latter_ui {
using namespace latter_core;

void remote_dpad_feedback_dirty_band(int &out_y0, int &out_y1) noexcept {
  const UiDisplaySpec spec = current_display_spec();
  const RemoteDpadGeom dp = compute_remote_dpad_geom(spec);
  const AutoFontSizes fonts = compute_auto_font_sizes(spec);
  const int half_h = std::max(dp_px(16), (fonts.small + 1) / 2 + dp_px(6));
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
  const uint16_t caps = remote_vol_caps();
  const bool has_set = (caps & kRemVolSet) != 0U;
  const bool has_mute = (caps & kRemVolMute) != 0U;
  const VolumeControlGeom g = compute_volume_control_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      has_set, has_mute, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0,
      /*has_mode_bar=*/false);
  compute_volume_control_dirty_band(g, layout().base.scale_milli, out_y0, out_y1);
}

namespace {

inline constexpr uint32_t kRemoteFeedbackDurationMs = 1800U;

struct RemoteModeBarIconCtx {
  bool wide{false};
  bool muted{false};
};

void draw_remote_mode_icon(Rgb565Surface &it, int g_idx, int bx, int by, int ir,
                           UiColor fg_c, bool sh, void *user_ctx) {
  const auto *mc = static_cast<const RemoteModeBarIconCtx *>(user_ctx);
  const bool muted = (mc != nullptr) && mc->muted;
  const int mdi_sz = std::max(16, 2 * ir);
  const char *vol_slug = muted ? "mdi:volume-off" : "mdi:volume-high";
  const char *slug = "mdi:arrow-left";
  switch (g_idx) {
    case 0: slug = "mdi:arrow-left"; break;
    case 1: slug = "mdi:home"; break;
    case 2: slug = "mdi:power"; break;
    case 3: slug = vol_slug; break;
    case 4:
    default: slug = "mdi:microphone"; break;
  }
  render_mdi_icon(it, slug, bx, by, mdi_sz, fg_c, sh);
}

void render_remote_mode_bar(Rgb565Surface &it, const UiFrameContext &ctx,
                            int active_global_idx, int remote_subpage) {
  auto &rs = runtime_state();
  const auto ly = layout();
  const int bar_count = remote_mode_bar_count(rs);
  int &win_start = rs.remote.mode_bar_win_start;
  win_start = get_mode_bar_start_index(bar_count, win_start, ly.dock_slot_count);
  if (active_global_idx < 0 && mode_bar_anim().target_active != -1) {
    mode_bar_anim().snap(win_start, -1);
  }
  const uint32_t base_lp_mask = (1U << 0) | (1U << 1) | (1U << 2);
  const uint32_t eff_lp_mask = (remote_subpage == RemoteSubpage::DPAD && !remote_dictation_active(rs))
                                   ? base_lp_mask
                                   : (base_lp_mask & ~1U);
  const uint16_t caps = remote_vol_caps();
  RemoteModeBarIconCtx ic{ly.dock_slot_count >= 5, ((caps & kRemVolMute) != 0U) && remote_vol_muted()};
  ui::mode_bar(it, ctx.cx, bar_count, active_global_idx, win_start,
               ctx.theme_primary, ctx.col_white, draw_remote_mode_icon, &ic,
               eff_lp_mask, ctx.now_ms);
}

void render_volume_target_header(Rgb565Surface &it, const UiFrameContext &ctx,
                                 const VolumeControlGeom &g,
                                 const std::string &target_name) {
  const int spk_ic = std::clamp(dp_px(16), 14, 24);
  const int ic_gap = dp_px(6);
  const int chev_gap = dp_px(6);
  int chev_w = 0, cxo = 0, cb = 0, cth = 0;
  if (ctx.font_small != nullptr) ctx.font_small->measure(">", &chev_w, &cxo, &cb, &cth);
  const int name_max_w = std::max(40, g.spk_hdr_w - spk_ic - ic_gap - chev_gap - chev_w - dp_px(8));
  const std::string fit_name = fit_text_to_width_font(target_name, name_max_w, ctx.font_small);
  int tw = 0, txo = 0, tb = 0, th = 0;
  if (ctx.font_small != nullptr) ctx.font_small->measure(fit_name.c_str(), &tw, &txo, &tb, &th);
  const int tot_w = spk_ic + ic_gap + tw + chev_gap + chev_w;
  const int sx0 = g.cx - tot_w / 2;
  render_mdi_icon(it, "mdi:speaker-wireless", sx0 + spk_ic / 2, g.hdr_title_y, spk_ic,
                  ctx.theme_secondary, true);
  ui::shadow_print(it, sx0 + spk_ic + ic_gap, g.hdr_title_y, ctx.font_small, ctx.col_white,
                   TextAlign::CENTER_LEFT, fit_name.c_str(), true);
  ui::shadow_print(it, sx0 + spk_ic + ic_gap + tw + chev_gap, g.hdr_title_y, ctx.font_small,
                   ctx.theme_secondary, TextAlign::CENTER_LEFT, ">", true);
}

LATTER_NOINLINE void render_remote_devices_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                   int slot, const std::string &rem_name, bool is_fb,
                                                   const std::string &remote_action_feedback) {
  const auto ly = layout();
  const int cx = ctx.cx;
  const UiFontView font_small = ctx.font_small;
  const Color &theme_secondary = ctx.theme_secondary;
  const Color &col_white = ctx.col_white;
  const Color &col_slate = ctx.col_slate;
  const Color &col_red = ctx.col_red;
  const std::string *t_ents = remote_slots_ent();
  const std::string *t_names = remote_slots_name();

  int other_slots[MAX_REMOTE_SLOTS] = {0};
  const int other_count = collect_other_remote_slots(slot, other_slots);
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
  const bool active_is_on = remote_slot_states_on()[slot];
  const int strip_h = std::clamp(dp_px(38), 32, dp_px(44));
  const int strip_hit_h = std::max(strip_h, ly.min_hit_px());
  const int strip_cy = (other_count == 0)
                           ? std::max(grid_top + strip_hit_h / 2 + dp_px(2), (grid_top + grid_bot) / 2)
                           : (grid_top + strip_hit_h / 2 + dp_px(2));
  const ui::ActionPillSpec top_specs[2] = {
      {"Power", WidgetId::REMOTE_PRIMARY_PWR, col_red,
       active_is_on ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
       col_white, 0, "mdi:power"},
      {"Menu", WidgetId::REMOTE_MENU_BTN, ui::chrome_card_brd_on(), ui::chrome_card_bg_off(), col_white, 0, "mdi:menu"},
  };
  const int side_inset = (!LATTER_ROUND_DISPLAY && ly.frame.w_dp >= 420) ? 24 : 14;
  const int strip_max_w = std::min(ly.max_content_w(520), ly.band_safe_span(strip_cy, strip_h, dp_px(side_inset)));
  ui::action_pill_row(it, strip_cy, strip_h, strip_max_w, dp_px(180), std::max(8, dp_px(12)),
                      top_specs, 2, font_small, dp_px(side_inset));
  grid_top = strip_cy + strip_hit_h / 2 + dp_px(8);

  if (other_count > 0) {
    const int start_idx = cur_page * per_pg;
    const int vis_count = std::min(per_pg, std::max(0, other_count - start_idx));
    ui::ControlTileItem *tiles = ui::control_tile_scratch();
    std::string dev_names[9]{};
    for (int row = 0; row < vis_count && row < 9; ++row) {
      const int s_idx = other_slots[start_idx + row];
      const bool is_dev_on = remote_slot_states_on()[s_idx];

      dev_names[row] = t_names[s_idx];
      if (dev_names[row].empty()) dev_names[row] = format_remote_entity_fallback(t_ents[s_idx]);

      tiles[row] = ui::ControlTileItem{};
      ui::ControlTileItem &t = tiles[row];
      t.title = dev_names[row].c_str();
      t.subtitle = is_dev_on ? "On" : "Standby";
      t.active = false;
      t.is_two_zone = true;
      t.medallion_lit = is_dev_on;
      t.show_chevron = false;
      t.accent_c = is_dev_on ? theme_secondary : col_slate;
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

LATTER_NOINLINE void render_remote_volume_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                  const std::string &rem_name) {
  const auto ly = layout();
  const int cx = ctx.cx;
  const UiFontView font_small = ctx.font_small;
  const Color &col_slate = ctx.col_slate;

  const uint16_t caps = remote_vol_caps();
  const bool has_set = (caps & kRemVolSet) != 0U;
  const bool has_step = (caps & kRemVolStep) != 0U;
  const bool has_mute = (caps & kRemVolMute) != 0U;
  const bool has_level = (caps & kRemVolHasLevel) != 0U;
  const int raw_pct = remote_target_vol_pct();
  const bool has_pct = has_level || (raw_pct >= 0);
  const int vol_pct = (raw_pct >= 0) ? std::clamp(raw_pct, 0, 100) : 0;
  const bool muted = has_mute && remote_vol_muted();
  const std::string target_name = !remote_vol_target_name().empty() ? remote_vol_target_name() : rem_name;

  const VolumeControlGeom g = compute_volume_control_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      has_set, has_mute, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0,
      /*has_mode_bar=*/false);

  if (!has_set && !has_step && !has_mute) {
    frame_hits().add_rect(g.spk_hdr_x0, g.spk_hdr_y0, g.spk_hdr_w, g.spk_hdr_h,
                          WidgetId::REMOTE_VOL_TARGET_HDR, kHitTap | kHitFocusSlot, 0, g.spk_hdr_pad);
    render_volume_target_header(it, ctx, g, target_name);

    const int mid_y = (g.hdr_pct_y + g.mode_bar_top) / 2;
    const int max_msg_w = std::max(100, ly.band_safe_span(mid_y, dp_px(64), dp_px(16)));
    std::string lines[3]{};
    const int line_cnt = ui::wrap_text_lines(
        "Configure in Studio -> Volume Overrides", max_msg_w, font_small, lines, 3);
    const int line_h = std::max(dp_px(20), kAutoFonts.small + dp_px(4));
    const int y0_txt = mid_y - ((line_cnt - 1) * line_h) / 2;
    for (int li = 0; li < line_cnt; ++li) {
      ui::shadow_print(it, g.cx, y0_txt + li * line_h, font_small, col_slate,
                       TextAlign::CENTER, lines[li].c_str());
    }
    render_back_button(it, cx, font_small, ly.back_y);
    return;
  }

  register_volume_control_hits(
      frame_hits(), g,
      VolumeControlWidgetIds{
          WidgetId::REMOTE_VOL_TARGET_HDR,
          has_set ? WidgetId::REMOTE_VOL_SLIDER : WidgetId::NONE,
          (has_set || has_step) ? WidgetId::REMOTE_VOL_UP : WidgetId::NONE,
          (has_set || has_step) ? WidgetId::REMOTE_VOL_DOWN : WidgetId::NONE,
          has_mute ? WidgetId::REMOTE_VOL_MUTE : WidgetId::NONE,
      });

  render_volume_target_header(it, ctx, g, target_name);

  ui::VolumeControlViewSpec vol_spec{};
  vol_spec.vol_pct = vol_pct;
  vol_spec.has_pct = has_pct;
  vol_spec.muted = muted;
  vol_spec.has_set = has_set;
  vol_spec.has_step = has_step;
  vol_spec.has_mute = has_mute;
  vol_spec.fast_vol_redraw = false;
  vol_spec.up_label = "Vol +";
  vol_spec.down_label = "Vol -";
  ui::render_volume_control_body(it, ctx, g, vol_spec);

  render_back_button(it, cx, font_small, ly.back_y);
}

LATTER_NOINLINE void render_remote_dpad_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                const DeviceRuntimeState &rs, const UiDisplaySpec &spec,
                                                const std::string &rem_name, bool is_fb, bool is_dictating,
                                                const std::string &remote_action_feedback, int remote_subpage) {
  const auto ly = layout();
  const int cx = ctx.cx;
  const uint32_t now_ms = ctx.now_ms;
  const UiFontView font_btn_bold = ctx.font_btn_bold;
  const UiFontView font_small = ctx.font_small;
  const Color &theme_primary = ctx.theme_primary;
  const Color &theme_secondary = ctx.theme_secondary;
  const Color &col_white = ctx.col_white;
  const Color &col_slate = ctx.col_slate;

  const RemoteDpadGeom dp = compute_remote_dpad_geom(spec);

  const auto &gest = touch_gesture();
  const int cur_ctx = compute_touch_context(rs);
  uint16_t pressed_wid = WidgetId::NONE;
  if (gest.active && !gest.swipe_committed && !gest.tap_cancelled &&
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
    if (gest.long_press_fired) return theme_secondary;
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
    frame_hits().add_centered_rect(sec.ax, sec.ay, sec.hw, sec.hh, sec.wid, kHitTap | kHitFocusSlot);
  }

  const bool ok_pressed = (pressed_wid == WidgetId::REMOTE_DPAD_OK);
  const Color ok_bg = ok_pressed ? ui::chrome_card_bg_on() : kChromeGlassTint;
  const Color ok_brd = hold_brd(WidgetId::REMOTE_DPAD_OK, theme_primary);
  render_glass_circle(it, cx, dpad_cy, ok_r, ok_bg, ok_brd);
  if (gest.active && gest.long_press_wid == WidgetId::REMOTE_DPAD_OK &&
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
                    gest.long_press_fired ? col_white : theme_secondary, 220);
  }
  ui::shadow_print(it, cx, dpad_cy, font_btn_bold, ok_pressed ? theme_secondary : col_white,
                   TextAlign::CENTER, "OK");
  frame_hits().add_circle(cx, dpad_cy, ok_r, WidgetId::REMOTE_DPAD_OK,
                          kHitTap | kHitLongPress | kHitFocusSlot | kHitFocusCircle);

  if (dp.show_header) {
    const int sw_y = dp.hdr_y;
    const int sw_span = ly.safe_span(sw_y, dp_px(16));
    int sw_vis_w = dp_px(140);
    if (is_fb) {
      const std::string fit_fb = fit_text_to_width_font(remote_action_feedback, sw_span, font_small);
      ui::shadow_print(it, cx, sw_y, font_small, theme_secondary, TextAlign::CENTER, fit_fb.c_str());
    } else {
      const int ic_sz = std::clamp(dp_px(17), 14, 26);
      const int ic_gap = dp_px(6);
      const int cs = std::max(3, dp_px(4));
      const int caret_gap = dp_px(8);
      const std::string fit_name = fit_text_to_width_font(
          rem_name, std::max(48, sw_span - ic_sz - ic_gap - caret_gap - 2 * cs), font_small);
      int tw = 0, xo = 0, bl = 0, nth = 0;
      if (font_small != nullptr) font_small->measure(fit_name.c_str(), &tw, &xo, &bl, &nth);
      sw_vis_w = ic_sz + ic_gap + tw + caret_gap + 2 * cs;
      const int sx0 = cx - sw_vis_w / 2;
      render_mdi_icon(it, "mdi:remote-tv", sx0 + ic_sz / 2, sw_y, ic_sz, theme_secondary, true, "mdi:television");
      ui::shadow_print(it, sx0 + ic_sz + ic_gap, sw_y, font_small, theme_secondary,
                       TextAlign::CENTER_LEFT, fit_name.c_str());
      const int caret_x = sx0 + ic_sz + ic_gap + tw + caret_gap + cs;
      const int caret_y = sw_y + dp_px(1);
      fast_line(it, caret_x - cs, caret_y - cs / 2, caret_x, caret_y + cs / 2, col_slate);
      fast_line(it, caret_x, caret_y + cs / 2, caret_x + cs, caret_y - cs / 2, col_slate);
    }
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
                                   WidgetId::REMOTE_SLOT_PILL, kHitTap | kHitFocusSlot, 0, slot_hit_pad);
  }

  const int dpad_active_idx = (is_dictating && remote_has_mic_slot(rs)) ? 4 : -1;
  render_remote_mode_bar(it, ctx, dpad_active_idx, remote_subpage);
}

}  // namespace

void render_tv_remote_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  auto &rs = runtime_state();
  const uint32_t now_ms = ctx.now_ms;
  const int remote_subpage = rs.nav.remote_subpage;
  const std::string &remote_action_feedback = rs.remote.action_feedback;
  const uint32_t remote_feedback_timer = rs.remote.feedback_timer;

  const std::string *t_ents = remote_slots_ent();
  const std::string *t_names = remote_slots_name();

  const int slot = resolve_active_remote_slot(rs.remote.active_slot);
  rs.remote.active_slot = slot;

  std::string rem_name = t_names[slot];
  if (rem_name.empty()) {
    rem_name = format_remote_entity_fallback(t_ents[slot]);
    if (rem_name.empty()) rem_name = "TV Remote";
  }

  const bool is_dictating = remote_dictation_active(rs);
  const bool is_fb = !remote_action_feedback.empty() &&
                     (is_dictating ||
                      (static_cast<uint32_t>(now_ms - remote_feedback_timer) < kRemoteFeedbackDurationMs));

  if (remote_subpage == RemoteSubpage::DEVICES) {
    render_remote_devices_subpage(it, ctx, slot, rem_name, is_fb, remote_action_feedback);
    return;
  }
  if (remote_subpage == RemoteSubpage::VOLUME) {
    render_remote_volume_subpage(it, ctx, rem_name);
    return;
  }
  const UiDisplaySpec spec = current_display_spec();
  render_remote_dpad_subpage(it, ctx, rs, spec, rem_name, is_fb, is_dictating, remote_action_feedback, remote_subpage);
}

}  // namespace latter_ui
