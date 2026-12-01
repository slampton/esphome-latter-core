#include "ui_pages.h"
#include "ui_touch_engine.h"
#include "ui_touch_recognizer.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace latter_ui {
using namespace latter_core;

int &remote_mode_bar_win_start() noexcept {
  static int s_win_start = 0;
  if (runtime_state().nav.gui_page != PageId::REMOTE) {
    s_win_start = 0;
  }
  return s_win_start;
}

void remote_dpad_feedback_dirty_band(int &out_y0, int &out_y1) noexcept {
  const UiDisplaySpec spec = current_display_spec();
  const RemoteDpadGeom dp = compute_remote_dpad_geom(spec);
  const AutoFontSizes fonts = compute_auto_font_sizes(spec);
  if (dp.show_header) {
    const int half_h = std::max(dp_px(14), (fonts.small + 1) / 2 + dp_px(6));
    out_y0 = std::max(0, dp.hdr_y - half_h);
    out_y1 = std::min(SCREEN_H - 1, std::max(out_y0, std::min(dp.cy - dp.r_out - 1, dp.hdr_y + half_h)));
  } else {
    const int pill_h = std::max(dp_px(26), fonts.small + dp_px(10));
    const int pill_cy = pill_h / 2 + dp_px(6);
    out_y0 = std::max(0, pill_cy - pill_h / 2 - dp_px(4));
    out_y1 = std::min(SCREEN_H - 1, pill_cy + pill_h / 2 + dp_px(4));
  }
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
      has_set, has_mute, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  compute_volume_control_dirty_band(g, layout().base.scale_milli, out_y0, out_y1);
}

namespace {

inline constexpr uint32_t kRemoteFeedbackDurationMs = 1800U;

struct RemoteModeBarIconCtx {
  bool wide{false};
  bool muted{false};
};

void draw_rem_power_icon(Rgb565Surface &it, int cx, int cy, int r,
                         UiColor col, bool shadow, void *) {
  ui::draw_icon_power(it, cx, cy, r, col, shadow);
}

void draw_remote_mode_icon(Rgb565Surface &it, int g_idx, int bx, int by, int ir,
                           UiColor fg_c, bool sh, void *user_ctx) {
  const auto *mc = static_cast<const RemoteModeBarIconCtx *>(user_ctx);
  const bool wide = (mc != nullptr) && mc->wide;
  const bool muted = (mc != nullptr) && mc->muted;
  const int mdi_sz = std::max(16, 2 * ir);
  const char *vol_slug = muted ? "mdi:volume-off" : "mdi:volume-high";
  const char *slug = "mdi:arrow-left";
  if (g_idx == 5) {
    slug = "mdi:microphone";
  } else if (wide) {
    switch (g_idx) {
      case 0: slug = "mdi:arrow-left"; break;
      case 1: slug = "mdi:home"; break;
      case 2: slug = "mdi:menu"; break;
      case 3: slug = "mdi:power"; break;
      case 4:
      default: slug = vol_slug; break;
    }
  } else {
    switch (g_idx) {
      case 0: slug = "mdi:arrow-left"; break;
      case 1: slug = "mdi:home"; break;
      case 2: slug = "mdi:power"; break;
      case 3: slug = vol_slug; break;
      case 4:
      default: slug = "mdi:menu"; break;
    }
  }
  render_mdi_icon(it, slug, bx, by, mdi_sz, fg_c, sh);
}

void render_remote_mode_bar(Rgb565Surface &it, const UiFrameContext &ctx,
                            int active_global_idx, int remote_subpage) {
  const auto &rs = runtime_state();
  const auto ly = layout();
  const bool wide = (ly.dock_slot_count >= 5);
  const int bar_count = remote_mode_bar_count(rs);
  int &win_start = remote_mode_bar_win_start();
  win_start = get_mode_bar_start_index(bar_count, win_start, ly.dock_slot_count);
  if (active_global_idx < 0 && mode_bar_anim().target_active != -1) {
    mode_bar_anim().snap(win_start, -1);
  }
  const uint32_t base_lp_mask = wide
                                    ? ((1U << 0) | (1U << 1) | (1U << 2) | (1U << 3))
                                    : ((1U << 0) | (1U << 1) | (1U << 2) | (1U << 4));
  const uint32_t eff_lp_mask = (remote_subpage == RemoteSubpage::DPAD && !remote_dictation_active(rs))
                                   ? base_lp_mask
                                   : (base_lp_mask & ~1U);
  const uint16_t caps = remote_vol_caps();
  RemoteModeBarIconCtx ic{wide, ((caps & kRemVolMute) != 0U) && remote_vol_muted()};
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

}  // namespace

void render_tv_remote_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  auto &rs = runtime_state();
  const auto ly = layout();
  const int cx = ctx.cx;
  const uint32_t now_ms = ctx.now_ms;
  const int remote_subpage = rs.nav.remote_subpage;
  const std::string &remote_action_feedback = rs.remote.action_feedback;
  const uint32_t remote_feedback_timer = rs.remote.feedback_timer;

  const UiFontView font_btn_bold = ctx.font_btn_bold;
  const UiFontView font_small = ctx.font_small;
  const Color &theme_primary = ctx.theme_primary;
  const Color &theme_secondary = ctx.theme_secondary;
  const Color &col_white = ctx.col_white;
  const Color &col_slate = ctx.col_slate;
  const Color &col_red = ctx.col_red;
  const Color &col_gold = ctx.col_gold;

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
  const bool wide_mode_bar = (ly.dock_slot_count >= 5);

  const UiDisplaySpec spec = current_display_spec();
  const AutoFontSizes auto_f = compute_auto_font_sizes(spec);

  if (remote_subpage == RemoteSubpage::DEVICES) {
    // -------------------------------------------------------------------------
    // SUBPAGE 1: DEVICES & POWER (PINNED POWER TOGGLE + SCROLLABLE DEVICES)
    // -------------------------------------------------------------------------
    int valid_slots[MAX_REMOTE_SLOTS] = {0};
    const int valid_count = collect_configured_remote_slots(valid_slots);
    const int per_pg = std::clamp(ly.peer_list_rows - 1, 3, 4);
    const int total_pages = std::max(1, (valid_count + per_pg - 1) / per_pg);
    if (remote_control_page() < 0 || remote_control_page() >= total_pages) {
      remote_control_page() = 0;
    }
    const int cur_page = remote_control_page();

    const int mode_pad = std::max(dp_px(8), ly.dock_hit_r() - ly.dock_r);
    const int mode_bar_hit_top = std::min(ly.app_dock_y - ly.dock_r - mode_pad,
                                          ly.app_dock_y - ly.dock_r - dp_px(12));

    const Color card_bg = ui::chrome_card_bg_off();
    const Color card_brd = ui::chrome_card_brd_on();
    int full_w = ly.list_card_w;
    const int row_h = std::min(ly.list_h, ly.slot5_h);
    const int row_hit_pad = std::max(0, (std::min(ly.min_row_hit_px(), ly.slot5_h) - row_h + 1) / 2);
    const int p_r = std::clamp(dp_px(18), 14, row_h / 2);
    const int min_hit_r = (ly.min_hit_px() + 1) / 2;
    const int p_pad = std::max(dp_px(8), std::max(0, min_hit_r - p_r));
    const int p_gap = dp_px(8);

    const int max_rows = 1 + per_pg;
    const int y0_min = ly.hdr_y + auto_f.small / 2 + dp_px(4) + row_h / 2 + row_hit_pad;
    const int bot_ext = std::max((row_h - row_h / 2 - 1) + row_hit_pad, p_r + p_pad);
    const int y_last_max = mode_bar_hit_top - 1 - bot_ext;
    int row_ys[5] = {};
    if (ly.peer_list_row_y(max_rows - 1) <= y_last_max) {
      for (int i = 0; i < max_rows; ++i) {
        row_ys[i] = ly.peer_list_row_y(i);
      }
    } else {
      const int avail_span = std::max(max_rows - 1, y_last_max - y0_min);
      const int st = avail_span / (max_rows - 1);
      for (int i = 0; i < max_rows; ++i) {
        row_ys[i] = y0_min + i * st;
      }
    }

    int row_x0 = cx - full_w / 2;
    if (total_pages > 1) {
      int mask_x = 0, chev_x = 0, chev_hit_x0 = SCREEN_W, chev_hit_w = 0, chev_min_h = 0;
      compute_vertical_page_pips_x(SCREEN_W, LATTER_ROUND_DISPLAY != 0, LATTER_PANEL_PPI,
                                   mask_x, chev_x, chev_hit_x0, chev_hit_w, chev_min_h,
                                   LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
      const int max_r_pad = std::max(row_hit_pad, p_pad);
      const int right_limit = chev_hit_x0 - 1 - max_r_pad;
      int left_bez = dp_px(10);
      for (int i = 0; i < max_rows; ++i) {
        const int y_top = row_ys[i] - row_h / 2;
        const int y_bot = row_ys[i] + row_h / 2;
        left_bez = std::max({left_bez,
                             bezel_x_inset_for(y_top, SCREEN_W, SCREEN_H, LATTER_CORNER_R,
                                               LATTER_ROUND_DISPLAY != 0, dp_px(10)),
                             bezel_x_inset_for(y_bot, SCREEN_W, SCREEN_H, LATTER_CORNER_R,
                                               LATTER_ROUND_DISPLAY != 0, dp_px(10))});
      }
      if (row_x0 + full_w > right_limit) {
        const int shift = (row_x0 + full_w) - right_limit;
        row_x0 = std::max(left_bez, row_x0 - shift);
        full_w = std::max(100, std::min(full_w, right_limit - row_x0));
      }
    }

    const bool fb_fits_sub = (row_ys[0] - row_h / 2) > (ly.sub_hdr_y + auto_f.small / 2 + 2);
    if (is_fb && !fb_fits_sub) {
      const std::string fit_fb = fit_text_to_width_font(remote_action_feedback, safe_span(ly.hdr_y, 18), font_small);
      render_page_header(it, cx, fit_fb, font_small);
    } else if (total_pages > 1) {
      char hdr_buf[32];
      std::snprintf(hdr_buf, sizeof(hdr_buf), "DEVICES  %d/%d", cur_page + 1, total_pages);
      render_page_header(it, cx, hdr_buf, font_small);
    } else {
      render_page_header(it, cx, "DEVICES", font_small);
    }
    if (is_fb && fb_fits_sub) {
      const std::string fit_fb = fit_text_to_width_font(remote_action_feedback, safe_span(ly.sub_hdr_y, 18), font_small);
      render_sub_header(it, cx, fit_fb.c_str(), font_small, theme_secondary);
    }

    const int bounce_y = edge_bounce().offset_px(
        PageId::REMOTE, GestureAxisLock::Vertical, now_ms, LATTER_PANEL_PPI);
    const int y0_pwr = row_ys[0] + bounce_y;
    render_card_box(it, row_x0, y0_pwr - row_h / 2, full_w, row_h, card_bg, col_red, kRadiusCardPx());
    ui::shadow_print(it, row_x0 + full_w / 2, y0_pwr, font_small, col_white, TextAlign::CENTER, "Toggle Power");
    frame_hits().add_rect(row_x0, y0_pwr - row_h / 2, full_w, row_h,
                          WidgetId::REMOTE_PRIMARY_PWR, kHitTap | kHitFocusSlot, 0, row_hit_pad);

    const int start_idx = cur_page * per_pg;
    const int vis_count = std::min(per_pg, std::max(0, valid_count - start_idx));
    for (int row = 0; row < vis_count; row++) {
      const int s_idx = valid_slots[start_idx + row];
      const int y_mid = row_ys[row + 1] + bounce_y;
      const bool is_sel = (s_idx == slot);
      const bool is_primary_slot = (s_idx == valid_slots[0]);

      std::string d_name = t_names[s_idx];
      if (d_name.empty()) d_name = format_remote_entity_fallback(t_ents[s_idx]);

      const Color border_c = is_sel ? theme_primary : card_brd;
      const Color text_c = is_sel ? theme_primary : col_white;

      const int eff_w = is_primary_slot ? full_w : std::max(80, full_w - (2 * p_r + 1 + p_gap));
      const int dot_x = row_x0 + dp_px(19);
      const int txt_x = row_x0 + dp_px(35);
      const int max_txt = std::max(60, (row_x0 + eff_w - dp_px(12)) - txt_x);

      render_card_box(it, row_x0, y_mid - row_h / 2, eff_w, row_h,
                      is_sel ? ui::chrome_card_bg_on() : card_bg, border_c, kRadiusCardPx());
      frame_hits().add_rect(row_x0, y_mid - row_h / 2, eff_w, row_h,
                            static_cast<uint16_t>(WidgetId::REMOTE_SLOT_CARD + row),
                            kHitTap | kHitFocusSlot, static_cast<int16_t>(s_idx), row_hit_pad);
      if (is_sel) {
        fast_filled_circle_aa(it, dot_x, y_mid, std::max(4, dp_px(6)), theme_primary);
      } else {
        fast_circle_aa(it, dot_x, y_mid, static_cast<float>(std::max(4, dp_px(5))), col_slate, 1.5f);
      }
      std::string fit_lbl = fit_text_to_width_font(d_name, max_txt, font_small);
      ui::shadow_print(it, txt_x, y_mid, font_small, text_c, TextAlign::CENTER_LEFT, fit_lbl.c_str());

      if (!is_primary_slot) {
        const int p_cx = row_x0 + eff_w + p_gap + p_r;
        const bool is_dev_on = remote_slot_states_on()[s_idx];
        ui::icon_circle_button(it, p_cx, y_mid, p_r, card_bg,
                               is_dev_on ? theme_secondary : col_red, col_white,
                               draw_rem_power_icon, nullptr,
                               static_cast<uint16_t>(WidgetId::REMOTE_SEC_PWR + row),
                               kHitTap | kHitFocusSlot | kHitFocusCircle,
                               static_cast<int16_t>(s_idx), p_pad);
      }
    }

    if (total_pages > 1) {
      const int mode_bar_guard_y = std::min(ly.mode_bar_zone_top(), mode_bar_hit_top);
      render_vertical_page_pips(it, cur_page > 0, cur_page + 1 < total_pages,
                                ctx.col_bg, col_white, mode_bar_guard_y);
    }

    render_remote_mode_bar(it, ctx, wide_mode_bar ? 3 : 2, remote_subpage);
    return;
  }

  if (remote_subpage == RemoteSubpage::VOLUME) {
    // -------------------------------------------------------------------------
    // SUBPAGE 2: CAPABILITY-AWARE REMOTE VOLUME (MUSIC PARITY)
    // -------------------------------------------------------------------------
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
        has_set, has_mute, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);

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
      render_remote_mode_bar(it, ctx, wide_mode_bar ? 4 : 3, remote_subpage);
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

    // Always draw target header & side pills (let ui_gfx scissor clip scanlines on banded redraws).
    render_volume_target_header(it, ctx, g, target_name);

    if (has_set || muted || has_pct) {
      char pct_buf[28];
      if (muted) {
        if (has_pct) {
          std::snprintf(pct_buf, sizeof(pct_buf), "Muted (%d%%)", vol_pct);
        } else {
          std::snprintf(pct_buf, sizeof(pct_buf), "Muted");
        }
      } else if (has_pct) {
        std::snprintf(pct_buf, sizeof(pct_buf), "Volume %d%%", vol_pct);
      } else {
        std::snprintf(pct_buf, sizeof(pct_buf), "Volume");
      }
      ui::shadow_print(it, g.cx, g.hdr_pct_y, font_small,
                       muted ? col_gold : col_white, TextAlign::CENTER, pct_buf, true);
    }

    if (has_set) {
      const int sl_r = std::min(g.slider_w / 2, dp_px(24));
      render_card_box(it, g.slider_x0, g.slider_y0, g.slider_w, g.slider_h,
                      kChromeTrack, kChromeTrackBorder, sl_r, GlassVariant::Clear, col_white);
      const float frac = (muted || !has_pct) ? 0.0f : (static_cast<float>(vol_pct) * 0.01f);
      const int fill_h = static_cast<int>(std::lround(frac * static_cast<float>(g.slider_h - 8)));
      if (fill_h >= 6) {
        const int fy0 = g.slider_y0 + g.slider_h - 4 - fill_h;
        const UiColor fill_c = mix_color_q8(theme_primary, col_white, 48);
        fill_round_rect_aa(it, g.slider_x0 + 4, fy0, g.slider_w - 8, fill_h,
                           static_cast<float>(std::min((g.slider_w - 8) / 2, sl_r - 2)),
                           fill_c, theme_primary);
      }
      const int thumb_y = std::clamp(
          g.slider_y0 + g.slider_h - 6 - static_cast<int>(std::lround(frac * static_cast<float>(g.slider_h - 12))),
          g.slider_y0 + 8, g.slider_y0 + g.slider_h - 8);
      fill_round_rect_aa(it, g.slider_x0 + 8, thumb_y - 3, g.slider_w - 16, 6, 3.0f,
                         col_white, col_white);
      ui::draw_icon_speaker(it, g.slider_x0 + g.slider_w / 2, g.slider_y0 + g.slider_h - dp_px(20),
                            std::max(7, dp_px(9)), col_white, !muted, true, muted);
    }

    const int btn_eh = std::clamp(g.btn_vis_h, 26, g.btn_h);
    if (has_set || has_step) {
      ui::action_pill(it, g.btn_x0, g.btn_w, g.up_y0 + g.btn_h / 2, btn_eh,
                      ui::chrome_card_brd_off(), ui::chrome_card_bg_off(),
                      "Vol +", col_white, font_small, WidgetId::NONE, 0, 0, -1, "mdi:volume-plus");
      ui::action_pill(it, g.btn_x0, g.btn_w, g.down_y0 + g.btn_h / 2, btn_eh,
                      ui::chrome_card_brd_off(), ui::chrome_card_bg_off(),
                      "Vol -", col_white, font_small, WidgetId::NONE, 0, 0, -1, "mdi:volume-minus");
    }
    if (has_mute) {
      ui::action_pill(it, g.btn_x0, g.btn_w, g.mute_y0 + g.btn_h / 2, btn_eh,
                      muted ? col_gold : ui::chrome_card_brd_off(),
                      muted ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                      muted ? "Unmute" : "Mute", muted ? col_gold : col_white,
                      font_small, WidgetId::NONE, 0, 0, -1,
                      muted ? "mdi:volume-off" : "mdi:volume-mute");
    }

    render_remote_mode_bar(it, ctx, wide_mode_bar ? 4 : 3, remote_subpage);
    return;
  }

  // ---------------------------------------------------------------------------
  // SUBPAGE 0: MAXIMIZED D-PAD + TRAIT-DRIVEN HEADER / FLOATING TOAST + MODE BAR
  // ---------------------------------------------------------------------------
  const RemoteDpadGeom dp = compute_remote_dpad_geom(spec);

  if (dp.show_header) {
    const std::string &hdr_src = is_fb ? remote_action_feedback : rem_name;
    const std::string fit_hdr = fit_text_to_width_font(hdr_src, ly.safe_span(dp.hdr_y, dp_px(20)), font_small);
    ui::shadow_print(it, cx, dp.hdr_y, font_small, is_fb ? theme_secondary : col_white,
                     TextAlign::CENTER, fit_hdr.c_str());
    const int dpad_outer_top = dp.cy - (dp.r_out + dp.outer_pad);
    const int max_h_fit = std::max(20, dpad_outer_top - 1);
    int slot_hit_h = std::min(dp_px(36), max_h_fit);
    int slot_hit_pad = std::max(0, (ly.min_hit_px() - slot_hit_h + 1) / 2);
    if (dpad_outer_top > 0 && (slot_hit_h + slot_hit_pad) > dpad_outer_top) {
      slot_hit_h = std::max(20, 2 * dpad_outer_top - ly.min_hit_px() - 1);
      slot_hit_pad = std::max(0, (ly.min_hit_px() - slot_hit_h + 1) / 2);
    }
    const int max_y0 = std::max(0, dpad_outer_top - slot_hit_h - slot_hit_pad);
    const int slot_y0 = std::min(std::max(0, dp.hdr_y - slot_hit_h / 2), max_y0);
    const int slot_hit_w = std::min(ly.band_safe_span(slot_y0 + slot_hit_h / 2, slot_hit_h, dp_px(12)),
                                    std::max(dp_px(200), ly.min_hit_px() * 2));
    frame_hits().add_rect(cx - slot_hit_w / 2, slot_y0, slot_hit_w, slot_hit_h,
                          WidgetId::REMOTE_SLOT_PILL, kHitTap | kHitFocusSlot, 0, slot_hit_pad);
  }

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
  const int arr_px = std::max(18, dp_px(26));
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
  const Color ok_brd = hold_brd(WidgetId::REMOTE_DPAD_OK, ok_pressed ? theme_primary : theme_primary);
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

  if (!dp.show_header && is_fb) {
    const int pill_h = std::max(dp_px(26), auto_f.small + dp_px(10));
    const int pill_cy = pill_h / 2 + dp_px(6);
    const int max_pill_w = std::max(dp_px(64), ly.band_safe_span(pill_cy, pill_h, dp_px(8)));
    const int txt_pad = dp_px(22);
    const std::string fit_fb = fit_text_to_width_font(
        remote_action_feedback, std::max(32, max_pill_w - txt_pad), font_small);
    int tw = 0, xo = 0, tb = 0, th = 0;
    if (font_small != nullptr) font_small->measure(fit_fb.c_str(), &tw, &xo, &tb, &th);
    const int pill_w = std::min(max_pill_w, std::max(dp_px(64), tw + txt_pad));
    render_card_box(it, cx - pill_w / 2, pill_cy - pill_h / 2, pill_w, pill_h,
                    ui::chrome_card_bg_on(), theme_secondary, kRadiusCardPx(),
                    GlassVariant::Clear, col_white);
    ui::shadow_print(it, cx, pill_cy, font_small, col_white, TextAlign::CENTER, fit_fb.c_str());
  }

  const int dpad_active_idx = (is_dictating && remote_has_mic_slot(rs)) ? 5 : -1;
  render_remote_mode_bar(it, ctx, dpad_active_idx, remote_subpage);
}

}  // namespace latter_ui
