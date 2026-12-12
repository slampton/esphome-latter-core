#include "ui_control_grid.h"
#include "ui_mdi.h"
#include "ui_touch_recognizer.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace latter_ui {
namespace ui {

namespace {

int measure_font_lh(UiFontView f, int fallback) {
  if (f == nullptr) return std::max(12, fallback);
  int tw = 0, xo = 0, bl = 0, th = 0;
  f->measure("Ag", &tw, &xo, &bl, &th);
  return std::max(12, th);
}

void draw_tile_medallion(Rgb565Surface &it, int mx, int my, int med_r,
                         const ControlTileItem &item, const UiFrameContext &ctx) {
  const UiColor card_bg_off = chrome_card_bg_off();
  const UiColor card_bg_on = chrome_card_bg_on();
  const UiColor card_brd_off = chrome_card_brd_off();
  const bool lit = item.active || item.medallion_lit;

  if (item.is_add_tile) {
    const UiColor add_bg = mix_color_q8(ctx.theme_primary, card_bg_off, 36);
    const UiColor add_brd = mix_color_q8(ctx.theme_primary, card_brd_off, 148);
    render_glass_circle(it, mx, my, med_r, add_bg, add_brd);
    const char *ic = (item.mdi_icon != nullptr && item.mdi_icon[0] != '\0') ? item.mdi_icon : "mdi:plus";
    render_mdi_icon(it, ic, mx, my, std::max(14, (med_r * 116) / 100), ctx.theme_primary, true);
    return;
  }

  const UiColor med_bg = lit ? mix_color_q8(item.accent_c, card_bg_on, 84) : card_bg_off;
  const UiColor med_brd = lit ? item.accent_c : card_brd_off;
  render_glass_circle(it, mx, my, med_r, med_bg, med_brd);
  if (lit) {
    draw_aa_ring(it, static_cast<float>(mx), static_cast<float>(my),
                 static_cast<float>(med_r - 1), 1.5f, item.accent_c, 235);
  }
  const UiColor glyph_col = item.use_custom_glyph_c
                                ? item.glyph_c
                                : (lit ? ctx.col_white : ctx.col_slate);
  const int icon_r = std::max(8, (med_r * 58) / 100);
  if (item.draw_icon_fn != nullptr) {
    item.draw_icon_fn(it, mx, my, icon_r, glyph_col, true, item.icon_ctx);
  } else if (item.mdi_icon != nullptr && item.mdi_icon[0] != '\0') {
    const char *fb = (item.mdi_fallback != nullptr && item.mdi_fallback[0] != '\0')
                         ? item.mdi_fallback
                         : "mdi:circle-outline";
    render_mdi_icon(it, item.mdi_icon, mx, my, std::max(14, 2 * icon_r), glyph_col, true, fb);
  }
}

}  // namespace

int render_control_grid_header(Rgb565Surface &it, const UiFrameContext &ctx,
                               const char *title_upper, int cur_page_0,
                               int total_pages, bool show_pips,
                               bool *out_two_row) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  const int font_lh = measure_font_lh(ctx.font_small, kAutoFonts.small);
  const int eff_tot = std::max(1, total_pages);
  const int eff_pg = std::clamp(cur_page_0, 0, eff_tot - 1);
  const char *safe_title = (title_upper != nullptr) ? title_upper : "";

  int pager_bot = ly.hdr_y + std::max(10, font_lh / 2);
  bool pager_two_row = false;
  if (eff_tot > 1) {
    char pg_badge[32];
    std::snprintf(pg_badge, sizeof(pg_badge), "%d / %d", eff_pg + 1, eff_tot);
    pager_bot = header_pager_bar(
        it, cx, ly.hdr_y, safe_title, ctx.font_small, ctx.col_white, true,
        WidgetId::CHEVRON_LEFT, WidgetId::CHEVRON_RIGHT, -1, 1,
        eff_pg > 0, (eff_pg + 1) < eff_tot, pg_badge);
    pager_two_row = (pager_bot > ly.sub_hdr_y + dp_px(4));
  } else {
    render_page_header(it, cx, safe_title, ctx.font_small);
  }

  const int hdr_clear = (!LATTER_ROUND_DISPLAY && SCREEN_H >= 480) ? dp_px(22) : dp_px(14);
  int grid_top = ly.hdr_y + std::max(dp_px(24), kAutoFonts.small / 2 + hdr_clear);

  if (eff_tot > 1) {
    if (pager_two_row) {
      const int btn_r = std::max(14, dp_px(17));
      const int font_hh = std::max(10, font_lh / 2);
      const int sub_y = std::max(ly.sub_hdr_y + dp_px(6), ly.hdr_y + font_hh + btn_r + dp_px(6));
      const int pager_vis_bot = sub_y + btn_r;
      grid_top = std::max(grid_top, std::max(pager_bot + dp_px(4),
                                             std::max(ly.sub_hdr_y + dp_px(16), pager_vis_bot + dp_px(8))));
    } else {
      grid_top = std::max(grid_top, pager_bot + dp_px(6));
      if (show_pips) {
        const int pip_y = std::max(ly.sub_hdr_y, pager_bot + dp_px(4));
        render_dock_page_pips(it, cx, pip_y, eff_tot, eff_pg,
                              ctx.theme_primary, kChromePipInactive);
        grid_top = std::max(grid_top, pip_y + dp_px(16));
      }
    }
  }
  if (out_two_row != nullptr) *out_two_row = pager_two_row;
  return grid_top;
}

void render_control_tile_grid(Rgb565Surface &it, const UiFrameContext &ctx,
                              const ControlTileGridSpec &spec) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  const int grid_cols = control_tile_grid_cols();
  const int base_rows = control_tile_grid_rows();
  const int grid_rows = (spec.max_rows_override > 0)
                            ? std::clamp(spec.max_rows_override, 1, base_rows)
                            : base_rows;
  const int card_slots = std::clamp(grid_cols * grid_rows, 1, 9);

  const int count = (spec.items != nullptr && spec.item_count > 0)
                        ? std::min(spec.item_count, card_slots)
                        : 0;
  int valid_cnt = 0;
  bool has_text_only = false;
  for (int i = 0; i < count; ++i) {
    if (spec.items[i].is_text_only) {
      has_text_only = true;
    } else {
      ++valid_cnt;
    }
  }

  if (count == 0 || (valid_cnt == 0 && !has_text_only)) {
    const char *msg = (spec.empty_message != nullptr && spec.empty_message[0] != '\0')
                          ? spec.empty_message
                          : "No items available";
    render_empty_state(it, cx, (spec.grid_top + spec.grid_bot) / 2,
                       msg, ctx.font_small, ctx.col_slate);
    return;
  }

  const bool center_sparse = (spec.total_pages <= 1) && (spec.cur_page <= 0) &&
                             (valid_cnt > 0) && (valid_cnt < card_slots) && !has_text_only;

  const int avail_h = std::max(72, spec.grid_bot - spec.grid_top);
  const int row_gap = (!LATTER_ROUND_DISPLAY && SCREEN_H >= 480)
                          ? std::clamp(dp_px(14), 10, 22)
                          : std::clamp(dp_px(10), 6, 14);
  const int col_gap = (!LATTER_ROUND_DISPLAY && ly.frame.w_dp >= 420)
                          ? std::clamp(dp_px(16), 10, 24)
                          : std::clamp(dp_px(12), 8, 16);
  const int max_card_h = (!LATTER_ROUND_DISPLAY) ? dp_px(84) : dp_px(136);
  const int raw_card_h = (avail_h - (grid_rows - 1) * row_gap) / grid_rows;
  const int min_card_h = std::min(std::max(48, dp_px(60)), std::max(36, raw_card_h));
  const int r_card_h = std::clamp(raw_card_h, min_card_h, std::max(min_card_h, max_card_h));
  const int r_stride = r_card_h + row_gap;
  const int used_rows = center_sparse ? std::max(1, (valid_cnt + grid_cols - 1) / grid_cols) : grid_rows;
  const int used_stack_h = used_rows * r_card_h + (used_rows - 1) * row_gap;
  const int grid_y0 = spec.grid_top + std::max(0, (avail_h - used_stack_h) / 2);

  const int side_inset = (!LATTER_ROUND_DISPLAY && ly.frame.w_dp >= 420) ? 24 : 14;
  const int max_grid_dp = (grid_cols >= 3) ? 920 : 620;
  const int top_span = ly.band_safe_span(grid_y0 + r_card_h / 2, r_card_h, dp_px(side_inset));
  const int mid_span = ly.band_safe_span(grid_y0 + used_stack_h / 2, used_stack_h, dp_px(side_inset));
  const int bot_span = ly.band_safe_span(grid_y0 + (used_rows - 1) * r_stride + r_card_h / 2,
                                         r_card_h, dp_px(side_inset));
  const int total_grid_w = std::min({ly.max_content_w(max_grid_dp), top_span, mid_span, bot_span});
  const int cell_w = std::max(64, (total_grid_w - (grid_cols - 1) * col_gap) / grid_cols);
  const int eff_grid_w = cell_w * grid_cols + (grid_cols - 1) * col_gap;
  const int grid_x0 = cx - eff_grid_w / 2;
  const bool wide_tile = (cell_w >= dp_px(205));

  const int font_lh = measure_font_lh(ctx.font_small, kAutoFonts.small);
  const int sub_lh = measure_font_lh(ctx.font_micro, kAutoFonts.micro);
  const UiColor card_bg_off = chrome_card_bg_off();
  const UiColor card_bg_on = chrome_card_bg_on();
  const UiColor card_brd_off = chrome_card_brd_off();

  const int card_bounce_x = edge_bounce().offset_px(
      spec.page_id, GestureAxisLock::Horizontal, ctx.now_ms, LATTER_PANEL_PPI);
  const int card_max_pad = std::max(0, (r_stride - r_card_h - 1) / 2);
  const int card_hit_pad = std::min(card_max_pad, std::max(0, (ly.min_hit_px() - r_card_h + 1) / 2));

  int vis_idx = 0;
  for (int idx = 0; idx < count; ++idx) {
    const ControlTileItem &item = spec.items[idx];
    const int slot_pos = center_sparse ? vis_idx : idx;
    const int row_i = slot_pos / grid_cols;
    const int col_i = slot_pos % grid_cols;
    if (row_i >= grid_rows) break;

    const int y_mid = grid_y0 + row_i * r_stride + r_card_h / 2;
    const int y0 = y_mid - r_card_h / 2;
    int card_w = cell_w;
    int r_left = grid_x0 + col_i * (cell_w + col_gap) + card_bounce_x;
    if (center_sparse && used_rows == 1 && valid_cnt < grid_cols) {
      if (valid_cnt == 1 && !LATTER_ROUND_DISPLAY && wide_tile) {
        card_w = std::min(eff_grid_w, (cell_w * 5) / 4);
        r_left = cx - card_w / 2 + card_bounce_x;
      } else {
        const int row_w = valid_cnt * cell_w + (valid_cnt - 1) * col_gap;
        r_left = cx - row_w / 2 + col_i * (cell_w + col_gap) + card_bounce_x;
      }
    }
    const int r_right = r_left + card_w;

    if (item.is_text_only) {
      const char *safe_t = (item.title != nullptr) ? item.title : "";
      const std::string fit_msg = fit_text_to_width_font(
          safe_t, std::min(ly.max_content_w(), safe_span(y_mid, 24)), ctx.font_small);
      shadow_print(it, cx, y_mid, ctx.font_small, ctx.col_slate, TextAlign::CENTER, fit_msg.c_str());
      continue;
    }
    ++vis_idx;

    const bool has_sub = (item.subtitle != nullptr && item.subtitle[0] != '\0');
    const std::string title_str = (item.title != nullptr) ? std::string(item.title) : std::string();
    const UiColor bg_c = item.is_add_tile
                             ? mix_color_q8(ctx.theme_primary, card_bg_off, 18)
                             : (item.active ? card_bg_on : card_bg_off);
    const UiColor brd_c = item.is_add_tile
                              ? mix_color_q8(ctx.theme_primary, card_brd_off, 120)
                              : (item.active ? item.accent_c : card_brd_off);
    render_card_box(it, r_left, y0, card_w, r_card_h, bg_c, brd_c, kRadiusCardPx());

    const bool two_zone = item.is_two_zone && !item.is_add_tile &&
                          (item.medallion_wid != WidgetId::NONE) &&
                          (item.primary_wid != WidgetId::NONE);

    if (wide_tile) {
      const int left_lo = std::max(ly.min_hit_px(), dp_px(54));
      const int max_left_for_right = two_zone ? std::max(left_lo, card_w - ly.min_hit_px() - 2) : dp_px(82);
      const int left_hi = std::max(left_lo, std::min(dp_px(82), max_left_for_right));
      const int left_w = std::clamp((r_card_h * 58) / 100, left_lo, left_hi);
      const int med_cx = r_left + left_w / 2;
      const int med_r = std::clamp(r_card_h / 4, 14, std::max(14, dp_px(25)));
      draw_tile_medallion(it, med_cx, y_mid, med_r, item, ctx);

      const int r_div_x = r_left + left_w;
      if (two_zone) {
        const int div_h = std::min(r_card_h / 2 - dp_px(8), dp_px(26));
        fast_vline(it, r_div_x, y_mid - div_h, 2 * div_h,
                   item.active ? mix_color_q8(item.accent_c, card_brd_off, 140) : card_brd_off);
      }

      const int tx0 = r_div_x + dp_px(12);
      const int chev_x = r_right - dp_px(16);
      const int right_lim = item.show_chevron ? (chev_x - dp_px(10)) : (r_right - dp_px(12));
      const int max_tw = std::max(44, right_lim - tx0);

      const int rail_h = std::clamp(dp_px(4), 3, 5);
      const int rail_y = y0 + r_card_h - rail_h - dp_px(6);
      const int content_bot = item.has_rail ? (rail_y - dp_px(3)) : (y0 + r_card_h - dp_px(6));
      const int content_top = y0 + dp_px(6);
      const int content_cy = (content_top + content_bot) / 2;
      const int content_h = std::max(20, content_bot - content_top);

      std::string lines[2];
      const bool can_wrap = (!has_sub && content_h >= 2 * font_lh + 4) ||
                            (has_sub && content_h >= 2 * font_lh + sub_lh + 4);
      int line_cnt = can_wrap ? wrap_text_lines(title_str, max_tw, ctx.font_small, lines, 2) : 1;
      if (line_cnt <= 1) {
        lines[0] = fit_text_to_width_font(title_str, max_tw, ctx.font_small);
        line_cnt = 1;
      }

      if (!has_sub) {
        if (line_cnt == 1) {
          shadow_print(it, tx0, content_cy, ctx.font_small, item.title_c, TextAlign::CENTER_LEFT, lines[0].c_str());
        } else {
          const int half_step = (font_lh + dp_px(2)) / 2;
          shadow_print(it, tx0, content_cy - half_step, ctx.font_small, item.title_c, TextAlign::CENTER_LEFT, lines[0].c_str());
          shadow_print(it, tx0, content_cy + half_step, ctx.font_small, item.title_c, TextAlign::CENTER_LEFT, lines[1].c_str());
        }
      } else {
        const std::string fit_sub = fit_text_to_width_font(item.subtitle, max_tw, ctx.font_micro);
        const int gap_title = dp_px(2);
        const int gap_sub = dp_px(3);
        const int total_txt_h = line_cnt * font_lh + (line_cnt - 1) * gap_title + gap_sub + sub_lh;
        int y_cur = content_cy - total_txt_h / 2;
        for (int li = 0; li < line_cnt; ++li) {
          shadow_print(it, tx0, y_cur + font_lh / 2, ctx.font_small, item.title_c, TextAlign::CENTER_LEFT, lines[li].c_str());
          y_cur += font_lh + ((li + 1 < line_cnt) ? gap_title : 0);
        }
        shadow_print(it, tx0, y_cur + gap_sub + sub_lh / 2, ctx.font_micro, item.subtitle_c,
                     TextAlign::CENTER_LEFT, fit_sub.c_str());
      }

      if (item.show_chevron) {
        draw_icon_chevron(it, chev_x, content_cy, std::max(5, dp_px(7)),
                          true, item.active ? ctx.col_white : ctx.col_slate, true);
      }

      if (item.has_rail) {
        const int rail_w = std::max(24, (r_right - dp_px(12)) - tx0);
        fill_round_rect_aa(it, tx0, rail_y, rail_w, rail_h, static_cast<float>(rail_h) * 0.5f, kChromeLightRailTrack);
        if (item.active && item.rail_pct > 0) {
          const int fill_w = std::max(rail_h, (rail_w * std::clamp(item.rail_pct, 0, 100)) / 100);
          fill_round_rect_aa(it, tx0, rail_y, fill_w, rail_h, static_cast<float>(rail_h) * 0.5f, item.accent_c);
        }
      }

      if (two_zone) {
        frame_hits().add_rect(r_left, y0, left_w, r_card_h,
                              item.medallion_wid, kHitTap | kHitFocusSlot, item.param, card_hit_pad);
        frame_hits().add_rect(r_div_x + 1, y0, std::max(8, r_right - (r_div_x + 1)), r_card_h,
                              item.primary_wid, kHitTap | kHitFocusSlot, item.param, card_hit_pad);
      } else if (item.primary_wid != WidgetId::NONE) {
        frame_hits().add_rect(r_left, y0, card_w, r_card_h,
                              item.primary_wid, kHitTap | kHitFocusSlot, item.param, card_hit_pad);
      }
    } else {
      // Compact / Square Tile (Pocket 2x2, Wrist 2x2, Mobile 2x2..2x3, Remote 2x2)
      const int pad_x = std::max(6, dp_px(8));
      const int tile_cx = r_left + card_w / 2;
      const int max_tw = std::max(40, card_w - 2 * pad_x);

      if (!two_zone) {
        const int med_r = std::clamp(r_card_h / 5, 11, dp_px(18));
        const int med_cy = y0 + (has_sub ? ((r_card_h * 27) / 100) : ((r_card_h * 33) / 100));
        draw_tile_medallion(it, tile_cx, med_cy, med_r, item, ctx);

        const int rail_h = std::clamp(dp_px(3), 3, 4);
        const int rail_y = y0 + r_card_h - rail_h - dp_px(5);
        const int bot_lim = item.has_rail ? (rail_y - dp_px(3)) : (y0 + r_card_h - dp_px(4));

        if (!has_sub) {
          std::string lines[2];
          const int rem_h = bot_lim - (med_cy + med_r + dp_px(4));
          int line_cnt = (rem_h >= 2 * font_lh + 2) ? wrap_text_lines(title_str, max_tw, ctx.font_small, lines, 2) : 1;
          if (line_cnt <= 1) {
            lines[0] = fit_text_to_width_font(title_str, max_tw, ctx.font_small);
            line_cnt = 1;
          }
          const int lbl_cy = (med_cy + med_r + bot_lim) / 2;
          if (line_cnt == 1) {
            shadow_print(it, tile_cx, lbl_cy, ctx.font_small, item.title_c, TextAlign::CENTER, lines[0].c_str());
          } else {
            const int half_step = (font_lh + 2) / 2;
            shadow_print(it, tile_cx, lbl_cy - half_step, ctx.font_small, item.title_c, TextAlign::CENTER, lines[0].c_str());
            shadow_print(it, tile_cx, lbl_cy + half_step, ctx.font_small, item.title_c, TextAlign::CENTER, lines[1].c_str());
          }
        } else {
          const UiFontView compact_sub_font = (r_card_h < dp_px(68)) ? ctx.font_micro : ctx.font_small;
          const std::string fit_t = fit_text_to_width_font(title_str, max_tw, ctx.font_small);
          const std::string fit_s = fit_text_to_width_font(item.subtitle, max_tw, compact_sub_font);
          const int rem_top = med_cy + med_r + dp_px(3);
          const int rem_h = std::max(24, bot_lim - rem_top);
          shadow_print(it, tile_cx, rem_top + (rem_h * 30) / 100, ctx.font_small, item.title_c, TextAlign::CENTER, fit_t.c_str());
          shadow_print(it, tile_cx, rem_top + (rem_h * 76) / 100, compact_sub_font, item.subtitle_c, TextAlign::CENTER, fit_s.c_str());
        }

        if (item.has_rail) {
          const int rail_w = std::max(20, card_w - 2 * pad_x);
          fill_round_rect_aa(it, r_left + pad_x, rail_y, rail_w, rail_h,
                             static_cast<float>(rail_h) * 0.5f, kChromeLightRailTrack);
          if (item.active && item.rail_pct > 0) {
            const int fill_w = std::max(rail_h, (rail_w * std::clamp(item.rail_pct, 0, 100)) / 100);
            fill_round_rect_aa(it, r_left + pad_x, rail_y, fill_w, rail_h,
                               static_cast<float>(rail_h) * 0.5f, item.accent_c);
          }
        }

        if (item.primary_wid != WidgetId::NONE) {
          frame_hits().add_rect(r_left, y0, card_w, r_card_h,
                                item.primary_wid, kHitTap | kHitFocusSlot, item.param, card_hit_pad);
        }
      } else {
        // 2-Zone Compact Tile (D-116): compact top toggle strip (~38% height) with explicit
        // horizontal divider (medallion_wid), leaving ~62% lower body (owning tile vertical center,
        // title, chevron & progress rail) for primary_wid (open detail / color controls).
        const int min_s5_h = std::min(ly.min_row_hit_px(), ly.slot5_h);
        const int req_top_h = std::max(24, min_s5_h - 2 * card_max_pad);
        const int target_top_h = (r_card_h * 38) / 100;
        const int max_top_h = std::min(std::max(req_top_h, (r_card_h * 42) / 100),
                                       std::max(req_top_h, r_card_h - std::max(24, req_top_h)));
        const int top_h = std::clamp(target_top_h, req_top_h, std::max(req_top_h, max_top_h));
        const int bot_y0 = y0 + top_h;
        const int bot_h = std::max(20, (y0 + r_card_h) - bot_y0);

        const int med_r = std::clamp((top_h - dp_px(6)) / 2, 10, std::min(dp_px(16), r_card_h / 5));
        const int top_cy = y0 + top_h / 2;
        const int med_cx = r_left + pad_x + med_r;
        draw_tile_medallion(it, med_cx, top_cy, med_r, item, ctx);

        if (has_sub) {
          const UiFontView sub_f = (top_h < dp_px(36)) ? ctx.font_micro : ctx.font_small;
          const int sub_max_w = std::max(24, (r_right - pad_x) - (med_cx + med_r + dp_px(4)));
          const std::string fit_s = fit_text_to_width_font(item.subtitle, sub_max_w, sub_f);
          shadow_print(it, r_right - pad_x, top_cy, sub_f, item.subtitle_c,
                       TextAlign::CENTER_RIGHT, fit_s.c_str());
        }

        const UiColor div_c = item.active ? mix_color_q8(item.accent_c, card_brd_off, 140) : card_brd_off;
        fast_hline(it, r_left + pad_x, bot_y0, std::max(8, card_w - 2 * pad_x), div_c);

        const int rail_h = std::clamp(dp_px(3), 3, 4);
        const int rail_y = y0 + r_card_h - rail_h - dp_px(5);
        const int txt_top = bot_y0 + dp_px(3);
        const int txt_bot = item.has_rail ? (rail_y - dp_px(3)) : (y0 + r_card_h - dp_px(4));
        const int txt_cy = (txt_top + txt_bot) / 2;
        const int txt_avail_h = std::max(12, txt_bot - txt_top);
        const int chev_r = std::max(4, dp_px(5));
        const int chev_x = r_right - pad_x - chev_r;
        if (item.show_chevron) {
          draw_icon_chevron(it, chev_x, txt_cy, chev_r, true,
                            item.active ? ctx.col_white : ctx.col_slate, true);
        }
        const int name_right = item.show_chevron ? (chev_x - chev_r - dp_px(4)) : (r_right - pad_x);
        const int name_max_w = std::max(32, name_right - (r_left + pad_x));
        std::string lines[2];
        int line_cnt = (txt_avail_h >= 2 * font_lh + 2) ? wrap_text_lines(title_str, name_max_w, ctx.font_small, lines, 2) : 1;
        if (line_cnt <= 1) {
          lines[0] = fit_text_to_width_font(title_str, name_max_w, ctx.font_small);
          line_cnt = 1;
        }
        if (line_cnt == 1) {
          shadow_print(it, r_left + pad_x, txt_cy, ctx.font_small, item.title_c, TextAlign::CENTER_LEFT, lines[0].c_str());
        } else {
          const int half_step = (font_lh + 2) / 2;
          shadow_print(it, r_left + pad_x, txt_cy - half_step, ctx.font_small, item.title_c, TextAlign::CENTER_LEFT, lines[0].c_str());
          shadow_print(it, r_left + pad_x, txt_cy + half_step, ctx.font_small, item.title_c, TextAlign::CENTER_LEFT, lines[1].c_str());
        }

        if (item.has_rail) {
          const int rail_w = std::max(20, card_w - 2 * pad_x);
          fill_round_rect_aa(it, r_left + pad_x, rail_y, rail_w, rail_h,
                             static_cast<float>(rail_h) * 0.5f, kChromeLightRailTrack);
          if (item.active && item.rail_pct > 0) {
            const int fill_w = std::max(rail_h, (rail_w * std::clamp(item.rail_pct, 0, 100)) / 100);
            fill_round_rect_aa(it, r_left + pad_x, rail_y, fill_w, rail_h,
                               static_cast<float>(rail_h) * 0.5f, item.accent_c);
          }
        }

        const int sub_pad_top = std::min(card_max_pad, std::max(0, (min_s5_h - top_h + 1) / 2));
        const int sub_pad_bot = std::min(card_max_pad, std::max(0, (min_s5_h - bot_h + 1) / 2));
        frame_hits().add_rect(r_left, y0, card_w, top_h,
                              item.medallion_wid, kHitTap | kHitFocusSlot, item.param, sub_pad_top);
        frame_hits().add_rect(r_left, bot_y0, card_w, bot_h,
                              item.primary_wid, kHitTap | kHitFocusSlot, item.param, sub_pad_bot);
      }
    }
  }
}

}  // namespace ui
}  // namespace latter_ui
