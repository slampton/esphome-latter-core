#include "ui_compositor.h"
#include "ui_page_geoms.h"
#include "ui_pages.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace latter_ui {
using namespace latter_core;

namespace {

void draw_qa_mute_icon(Rgb565Surface &it, int ix, int iy, int ir,
                       UiColor col, bool shadow, void *user_ctx) {
  const bool muted = (user_ctx != nullptr);
  render_mdi_icon(it, muted ? "mdi:volume-off" : "mdi:volume-high",
                  ix, iy, std::max(12, 2 * ir), col, shadow, "mdi:volume-high");
}

int qa_required_hit_pad(int w, int h, int min_hit_w, int min_hit_h) noexcept {
  const int req_w = std::max(0, (min_hit_w - w + 1) / 2);
  const int req_h = std::max(0, (min_hit_h - h + 1) / 2);
  return std::max(std::max(4, dp_px(4)), std::max(req_w, req_h));
}

#if !LATTER_HAS_BATTERY
const char *resolve_qa_screensaver_mdi(const PersistedDevicePrefs &prefs) noexcept {
  const std::string_view sv(pref_screensaver_style_cstr(prefs));
  if (sv == "clock_face") return "mdi:clock-outline";
  if (sv == "photo_frame") return "mdi:image-multiple-outline";
  if (sv == "camera_view") return "mdi:cctv";
  return "mdi:shimmer";
}
#endif

const char *pick_qa_label(UiFontView font, int max_w,
                          const char *full_label, const char *short_label) {
  if (font == nullptr || full_label == nullptr) return full_label;
  if (short_label != nullptr && short_label[0] != '\0') {
    int fw = 0, fxo = 0, fbase = 0, fh = 0;
    font->measure(full_label, &fw, &fxo, &fbase, &fh);
    if (fw > max_w) return short_label;
  }
  return full_label;
}

void draw_qa_mode_tile(Rgb565Surface &it, int cx, int cy, int w, int h,
                       const char *mdi_slug, const char *mdi_fallback,
                       const char *full_label, const char *short_label,
                       bool active, bool dimmed,
                       UiColor theme_primary, UiColor col_white, UiColor col_slate,
                       UiFontView font, uint16_t widget_id, int min_hit_w, int min_hit_h) {
  const int x0 = cx - w / 2;
  const int y0 = cy - h / 2;
  const UiColor bg_c = active ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off();
  const UiColor brd_c = active
                            ? theme_primary
                            : (dimmed ? ui::chrome_card_brd_off() : ui::chrome_card_brd_on());
  const UiColor ic_c = active ? theme_primary : (dimmed ? col_slate : col_white);
  const UiColor text_c = dimmed ? col_slate : col_white;

  render_card_box(it, x0, y0, w, h, bg_c, brd_c, kRadiusCardPx(), GlassVariant::Clear, text_c);

  if (active) {
    const int dot_r = std::clamp(dp_px(3), 3, 5);
    const int dot_off = std::max(8, dp_px(10));
    fast_filled_circle_aa(it, x0 + w - dot_off + 1, y0 + dot_off + 1, dot_r, kChromeShadow);
    fast_filled_circle_aa(it, x0 + w - dot_off, y0 + dot_off, dot_r, theme_primary);
  }

  int line_h = kAutoFonts.small;
  if (font != nullptr) {
    int tw = 0, xo = 0, base = 0, th = 0;
    font->measure("Ag", &tw, &xo, &base, &th);
    if (th > 0) line_h = th;
  }

  const int ic_px = std::clamp(std::min(h / 2 - dp_px(4), dp_px(30)), 18, dp_px(32));
  const VStackItem tile_items[2] = {
      {ic_px, 0, -1},
      {line_h, std::max(4, dp_px(6)), 2},
  };
  const int v_pad = std::max(4, dp_px(6));
  const VStackLayout tv = solve_vstack(y0 + v_pad, y0 + h - v_pad, tile_items, 2, true);

  render_mdi_icon(it, mdi_slug, cx, tv.cy[0], ic_px, ic_c, true, mdi_fallback);

  if (font != nullptr && full_label != nullptr) {
    const int max_txt_w = std::max(28, w - dp_px(12));
    const char *chosen = pick_qa_label(font, max_txt_w, full_label, short_label);
    ui::shadow_print_fit(it, cx, tv.cy[1], font, text_c, UiTextAlign::CENTER, chosen, max_txt_w);
  }

  if (widget_id != WidgetId::NONE) {
    frame_hits().add_centered_rect(cx, cy, w, h, widget_id, kHitTap, 0,
                                   qa_required_hit_pad(w, h, min_hit_w, min_hit_h));
  }
}

void draw_qa_power_pill(Rgb565Surface &it, int x0, int w, int cy, int h,
                        const char *mdi_slug,
                        const char *full_label, const char *short_label,
                        UiColor col_white, UiFontView font,
                        uint16_t widget_id, int min_hit_w, int min_hit_h) {
  const int icon_px = std::min(ui::inline_icon_px(kAutoFonts.small), std::max(14, h - dp_px(10)));
  const int max_txt_w = std::max(24, w - icon_px - dp_px(23));
  const char *chosen = pick_qa_label(font, max_txt_w, full_label, short_label);

  ui::action_pill(it, x0, w, cy, h,
                  ui::chrome_card_brd_on(), ui::chrome_card_bg_off(),
                  chosen, col_white, font,
                  WidgetId::NONE, kHitTap, 0, -1, mdi_slug);

  if (widget_id != WidgetId::NONE) {
    frame_hits().add_rect(x0, cy - h / 2, w, h, widget_id, kHitTap, 0,
                          qa_required_hit_pad(w, h, min_hit_w, min_hit_h));
  }
}

struct QaRowStack {
  int row_cy[4]{};
  int row_h[4]{};
  int vol_sw_cy{0};
  int vol_sw_h{0};
};

inline QaRowStack solve_qa_row_stack(bool show_vol_switcher) noexcept {
  const auto &ly = layout();
  constexpr bool kCompactRound = (LATTER_ROUND_DISPLAY != 0) && (LATTER_SCREEN_H < 400);
  constexpr bool kStationary = (LATTER_IS_STATIONARY != 0);

  const int band_top = ly.hdr_y + std::max(dp_px(18), kAutoFonts.small / 2 + dp_px(10));
  const int band_bot = ly.back_y - dp_px(18);
  const int avail_h = std::max(140, band_bot - band_top);
  const int min_g_lvl = show_vol_switcher ? std::max(5, dp_px(6)) : std::max(6, dp_px(8));
  const int min_g_sec = show_vol_switcher ? std::max(min_g_lvl + 3, dp_px(10)) : std::max(9, dp_px(12));
  const int pref_g_lvl = show_vol_switcher
                             ? std::max(min_g_lvl + 2, dp_px(kStationary ? 20 : (LATTER_ROUND_DISPLAY ? 11 : 14)))
                             : std::max(min_g_lvl + 2, dp_px(kStationary ? 24 : (LATTER_ROUND_DISPLAY ? 15 : 18)));
  const int pref_g_sec = show_vol_switcher
                             ? std::max(min_g_sec + 4, dp_px(kStationary ? 36 : (LATTER_ROUND_DISPLAY ? 20 : 24)))
                             : std::max(min_g_sec + 4, dp_px(kStationary ? 40 : (LATTER_ROUND_DISPLAY ? 23 : 28)));
  const int vol_sw_h = show_vol_switcher
                           ? std::clamp(kAutoFonts.small + dp_px(4), dp_px(20), dp_px(34))
                           : 0;
  const int min_g_sw_vol = show_vol_switcher ? std::max(2, dp_px(2)) : 0;
  const int pref_g_sw_vol = show_vol_switcher
                                ? std::max(min_g_sw_vol + 1, dp_px(kStationary ? 6 : 4))
                                : 0;
  const int min_gaps_sum = min_g_lvl + min_g_sw_vol + 2 * min_g_sec;

  int bri_h = kCompactRound ? std::clamp(dp_px(44), 36, dp_px(48))
                            : std::clamp(dp_px(kStationary ? 56 : 50), 38, dp_px(64));
  int vol_h = bri_h;
  int pwr_h = (LATTER_HAS_BATTERY != 0)
                  ? bri_h
                  : std::clamp(dp_px(kStationary ? 60 : 50), 38, dp_px(66));
  const int pref_bento = kCompactRound ? dp_px(56) : dp_px(kStationary ? 78 : 66);
  const int max_bento_budget = avail_h - (bri_h + vol_sw_h + vol_h + pwr_h + min_gaps_sum);
  int bento_h = std::clamp(pref_bento, std::min(bri_h, std::max(36, max_bento_budget)),
                           std::max(36, std::min(dp_px(88), max_bento_budget)));
  if (bri_h + vol_sw_h + vol_h + bento_h + pwr_h + min_gaps_sum > avail_h) {
    const int row_budget = std::max(120, avail_h - vol_sw_h - min_gaps_sum);
    const int base_row = std::max(30, row_budget / 4);
    bri_h = vol_h = pwr_h = base_row;
    bento_h = std::max(base_row, row_budget - 3 * base_row);
  }

  QaRowStack st{
      {0, 0, 0, 0},
      {bri_h, vol_h, bento_h, pwr_h},
      0,
      vol_sw_h,
  };
  VStackItem items[5]{};
  int n = 0;
  items[n++] = {bri_h, 0, -1};
  if (show_vol_switcher) {
    items[n++] = {vol_sw_h, pref_g_lvl, min_g_lvl};
    items[n++] = {vol_h, pref_g_sw_vol, min_g_sw_vol};
  } else {
    items[n++] = {vol_h, pref_g_lvl, min_g_lvl};
  }
  items[n++] = {bento_h, pref_g_sec, min_g_sec};
  items[n++] = {pwr_h, pref_g_sec, min_g_sec};
  const VStackLayout vs = solve_vstack(band_top, band_bot, items, n, true);
  st.row_cy[0] = vs.cy[0];
  const int off = show_vol_switcher ? 1 : 0;
  if (show_vol_switcher) st.vol_sw_cy = vs.cy[1];
  for (int i = 1; i < 4; ++i) st.row_cy[i] = vs.cy[i + off];
  return st;
}

}  // namespace

void quick_actions_row_dirty_band(int row_idx, int &out_y0, int &out_y1, uint32_t now_ms) noexcept {
  const bool show_sw = quick_actions_remote_vol_eligible(runtime_state(), media_state(), now_ms);
  const QaRowStack st = solve_qa_row_stack(show_sw);
  const int r = std::clamp(row_idx, 0, 3);
  const int pad = std::max(4, dp_px(4));
  const int y0 = st.row_cy[r] - st.row_h[r] / 2;
  const int y1 = y0 + st.row_h[r] - 1;
  out_y0 = std::max(0, y0 - pad);
  out_y1 = std::min(SCREEN_H - 1, y1 + pad);
}

void render_quick_actions_overlay(Rgb565Surface &it, const UiFrameContext &ctx,
                                  const SystemTakeoverState &st) {
  const auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &ac = area_ctx_state();
  const auto &ms = media_state();
  const auto &ly = layout();
  const bool show_vol_switcher = quick_actions_remote_vol_eligible(rs, ms, ctx.now_ms);
  const bool controls_remote = quick_actions_controls_remote_volume(rs, ms, ctx.now_ms);
  const int min_hit = ly.min_hit_px();
  const int row_min_h = ly.min_row_hit_px();
  const int cx = st.cx;
  const int cy = st.cy;
  (void)cy;
  constexpr bool kCompactRound = (LATTER_ROUND_DISPLAY != 0) && (LATTER_SCREEN_H < 400);
  constexpr bool kStationary = (LATTER_IS_STATIONARY != 0);

  const QaRowStack qst = solve_qa_row_stack(show_vol_switcher);
  const int (&row_cy)[4] = qst.row_cy;
  const int (&row_h_arr)[4] = qst.row_h;
  const int vol_sw_cy = qst.vol_sw_cy;
  const int vol_sw_h = qst.vol_sw_h;
  const int side_inset = dp_px(14);
  const int col_cap = std::min(ly.w - 2 * side_inset, dp_px(460));
  int row_w_arr[4]{};
  for (int i = 0; i < 4; ++i) {
    int rw = std::min(col_cap, ly.band_safe_span(row_cy[i], row_h_arr[i], side_inset));
    if (rw < 160) rw = std::min(ly.w - 16, 160);
    row_w_arr[i] = rw & ~1;
  }
  const int tile_gap = std::max(10, dp_px(kStationary ? 18 : (kCompactRound ? 10 : 13)));

  ui::render_non_art_backdrop(it, ctx);

  {
    char t_buf[16];
    char ampm_buf[8] = "";
    char time_full[28];
    if (ctx.now.is_valid()) {
      format_time_hhmm(ctx.now.hour, ctx.now.minute, prefs.is_24h(),
                       t_buf, sizeof(t_buf), ampm_buf);
      if (!prefs.is_24h() && ampm_buf[0] != '\0') {
        std::snprintf(time_full, sizeof(time_full), "%s %s", t_buf, ampm_buf);
      } else {
        std::snprintf(time_full, sizeof(time_full), "%s", t_buf);
      }
    } else {
      std::snprintf(time_full, sizeof(time_full), "%s", kUnknownGlyph);
    }

    char hdr_buf[72];
#if LATTER_HAS_BATTERY
    if (std::isnan(rs.hw_batt_level)) {
      std::snprintf(hdr_buf, sizeof(hdr_buf), "%s · %s", time_full, kUnknownGlyph);
    } else {
      const int batt_pct = std::clamp(static_cast<int>(std::lround(rs.hw_batt_level)), 0, 100);
      const char *sfx = rs.hw_batt_charging ? " Chg" : (rs.hw_usb_connected ? " USB" : "");
      std::snprintf(hdr_buf, sizeof(hdr_buf), "%s · %d%%%s", time_full, batt_pct, sfx);
    }
#else
    const std::string &area_lbl = !ac.area_name.empty() ? ac.area_name : latter_area_label();
    if (!area_lbl.empty()) {
      std::snprintf(hdr_buf, sizeof(hdr_buf), "%s · %s", time_full, area_lbl.c_str());
    } else {
      std::snprintf(hdr_buf, sizeof(hdr_buf), "%s", time_full);
    }
#endif
    const int hdr_max_w = std::min(ly.max_content_w(360), std::max(100, ly.safe_span(ly.hdr_y, dp_px(18))));
    const std::string fit_hdr = fit_text_to_width_font(std::string(hdr_buf), hdr_max_w, ctx.font_small);
    ui::chrome_print(it, cx, ly.hdr_y, ctx.font_small, st.col_white, UiTextAlign::CENTER, fit_hdr.c_str());
  }

  // Zone 0: Tactile Brightness Thumb Slider (1..100%)
  const auto bri = resolve_active_brightness_target(
      prefs, weather_state().sun_state, ctx.now.is_valid(),
      ctx.now.is_valid() ? ctx.now.hour : 12,
      ac.area_ambient_pct, rs.nav.ambient_bri_override_pct);
  {
    const int bri_pct = std::clamp(static_cast<int>(bri.pct), 1, 100);
    const float bri_frac = static_cast<float>(bri_pct - 1) / 99.0f;
    const int y_mid = row_cy[kQuickActionsBriRowIdx];
    const int row_h = row_h_arr[kQuickActionsBriRowIdx];
    const int row_w = row_w_arr[kQuickActionsBriRowIdx];
    const int x0 = cx - row_w / 2;
    const int y0 = y_mid - row_h / 2;
    const int bar_h = std::clamp(dp_px(12), 8, 18);
    const int thumb_r = std::clamp(bar_h / 2 + dp_px(4), 8, 16);
    const int pad_l = dp_px(12);
    const int ic_sz = std::clamp(std::min(inline_icon_px_for(kAutoFonts.small), std::max(20, row_h - dp_px(14))),
                                 20, dp_px(32));
    const int lbl_space = std::max(dp_px(56), (kAutoFonts.small * 28) / 10 + dp_px(18));
    const int track_x0 = x0 + pad_l + ic_sz + dp_px(12);
    const int track_w = std::max(dp_px(72), (x0 + row_w - lbl_space) - track_x0);

    render_card_box(it, x0, y0, row_w, row_h,
                    ui::chrome_card_bg_on(), ui::chrome_card_brd_on(),
                    kRadiusCardPx(), GlassVariant::Clear, st.col_white);
    render_mdi_icon(it, "mdi:white-balance-sunny", x0 + pad_l + ic_sz / 2, y_mid, ic_sz,
                    st.col_white, true, "mdi:brightness-6");
    ui::inline_slider(it, track_x0, track_w, y_mid, bar_h, y0, row_h,
                      bri_frac, st.theme_primary, WidgetId::QUICK_BRI_SLIDER,
                      static_cast<int16_t>(bri.kind),
                      qa_required_hit_pad(track_w, row_h, min_hit, row_min_h), thumb_r);

    char bri_txt[12];
    std::snprintf(bri_txt, sizeof(bri_txt), "%d%%", bri_pct);
    const int lbl_max_w = std::max(36, (x0 + row_w - dp_px(12)) - (track_x0 + track_w + dp_px(6)));
    const std::string fit_bri = fit_text_to_width_font(std::string(bri_txt), lbl_max_w, ctx.font_small);
    ui::shadow_print(it, x0 + row_w - dp_px(12), y_mid, ctx.font_small, st.col_white,
                     UiTextAlign::CENTER_RIGHT, fit_bri.c_str());
  }

  // Zone 1a: Contextual Volume Target Switcher
  if (show_vol_switcher) {
    int vol_sw_max_w = std::min(col_cap, ly.band_safe_span(vol_sw_cy, vol_sw_h, side_inset));
    if (vol_sw_max_w < 120) vol_sw_max_w = std::min(ly.w - 16, 120);
    vol_sw_max_w &= ~1;
    const std::string target_lbl =
        controls_remote ? (!ms.speaker_name.empty() ? ms.speaker_name : "Music Speaker") : "This Device";
    const int sw_vis_w = ui::context_switcher_row(
        it, cx, vol_sw_cy, vol_sw_max_w,
        controls_remote ? "mdi:speaker-wireless" : "mdi:speaker",
        target_lbl, ctx.font_small, kAutoFonts.small,
        controls_remote ? st.col_white : st.col_silver,
        controls_remote ? st.theme_primary : st.col_slate,
        "mdi:speaker", "mdi:swap-horizontal");
    const int sw_hit_w = std::clamp(sw_vis_w + dp_px(24),
                                    std::min(vol_sw_max_w, min_hit), vol_sw_max_w);
    frame_hits().add_rect(cx - sw_hit_w / 2, vol_sw_cy - vol_sw_h / 2, sw_hit_w, vol_sw_h,
                          WidgetId::QUICK_VOL_TARGET_BTN, kHitTap, 0,
                          qa_required_hit_pad(sw_hit_w, vol_sw_h, min_hit, row_min_h));
  }

  // Zone 1: Volume Stepper Deck
  {
    const bool can_step = !controls_remote ||
                          (ms.media_caps == 0U) ||
                          ((ms.media_caps & kMediaCapVolumeSet) != 0U);
    const bool can_mute = !controls_remote || music_has_mute_cap(ms);
    const bool has_pct = !controls_remote || ms.has_volume;
    const bool half_step = controls_remote && ((ms.media_caps & kMediaCapVolumeHalfStep) != 0U);
    const int vol_pct = std::clamp(controls_remote ? rs.music.remote_vol_pct : ctx.spk_vol_pct, 0, 100);
    const int vol_half_pct = half_step ? std::clamp(rs.music.remote_vol_half_pct, 0, 200) : (vol_pct * 2);
    const bool muted = controls_remote ? (can_mute && ms.muted) : (vol_pct == 0);
    const int y_mid = row_cy[kQuickActionsVolRowIdx];
    const int row_h = row_h_arr[kQuickActionsVolRowIdx];
    const int row_w = row_w_arr[kQuickActionsVolRowIdx];
    const int y0 = y_mid - row_h / 2;
    const int vol_mute_r = std::max(16, row_h / 2);
    const int mute_d = 2 * vol_mute_r + 1;
    const int vol_x0 = cx - row_w / 2;
    const int vol_card_x0 = vol_x0 + mute_d + tile_gap;
    const int vol_card_w = std::max(dp_px(120), row_w - mute_d - tile_gap);
    const int btn_w = std::clamp(
        std::max(row_h, std::max(min_hit, kStationary ? dp_px(64) : 0)),
        row_h, std::max(row_h, (vol_card_w * 34) / 100));
    const int vol_well_w = std::max(24, vol_card_w - 2 * btn_w);
    const int vol_bar_pad = std::clamp(dp_px(12), 6, std::max(6, vol_well_w / 6));
    const int vol_bar_x0 = vol_card_x0 + btn_w + vol_bar_pad;
    const int vol_bar_w = std::max(24, vol_well_w - 2 * vol_bar_pad);
    const int vol_bar_h = std::clamp(dp_px(8), 6, 12);

    ui::icon_circle_button(
        it, vol_x0 + vol_mute_r, y_mid, vol_mute_r,
        !can_mute ? ui::chrome_card_bg_off()
                  : (muted ? ui::chrome_danger_bg() : ui::chrome_card_bg_off()),
        !can_mute ? ui::chrome_card_brd_off()
                  : (muted ? st.col_red : ui::chrome_card_brd_on()),
        !can_mute ? ctx.col_gray : (muted ? st.col_red : st.col_white),
        draw_qa_mute_icon, (can_mute && muted) ? reinterpret_cast<void *>(1) : nullptr,
        can_mute ? WidgetId::QUICK_VOL_MUTE_BTN : WidgetId::NONE,
        can_mute ? (kHitTap | kHitCircle) : 0U, 0, -1);

    const auto &gest = touch_gesture();
    const uint16_t pressed_wid = (gest.active && !gest.swipe_committed && !gest.tap_cancelled)
                                     ? gest.pressed_wid
                                     : WidgetId::NONE;
    render_card_box(it, vol_card_x0, y0, vol_card_w, row_h,
                    can_step ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                    can_step ? ui::chrome_card_brd_on() : ui::chrome_card_brd_off(),
                    kRadiusCardPx(), GlassVariant::Clear, can_step ? st.col_white : ctx.col_gray);

    const int up_x0 = vol_card_x0 + vol_card_w - btn_w;
    const int card_r = kRadiusCardPx();
    if (can_step && pressed_wid == WidgetId::QUICK_VOL_DOWN_BTN) {
      fill_round_rect_glass(it, vol_card_x0 + 2, y0 + 2, btn_w - 4, row_h - 4,
                            static_cast<float>(std::max(2, card_r - 2)), st.theme_primary, 112, 84);
    }
    if (can_step && pressed_wid == WidgetId::QUICK_VOL_UP_BTN) {
      fill_round_rect_glass(it, up_x0 + 2, y0 + 2, btn_w - 4, row_h - 4,
                            static_cast<float>(std::max(2, card_r - 2)), st.theme_primary, 112, 84);
    }

    const int div_h = std::max(14, row_h - dp_px(18));
    fast_vline(it, vol_card_x0 + btn_w, y_mid - div_h / 2, div_h, ui::chrome_card_brd_off());
    fast_vline(it, up_x0 - 1, y_mid - div_h / 2, div_h, ui::chrome_card_brd_off());

    const int step_ic = std::clamp(dp_px(20), 15, 28);
    render_mdi_icon(it, "mdi:minus", vol_card_x0 + btn_w / 2, y_mid, step_ic,
                    !can_step ? ctx.col_gray : ((has_pct && vol_half_pct <= 0) ? st.col_slate : st.col_white), true);
    render_mdi_icon(it, "mdi:plus", up_x0 + btn_w / 2, y_mid, step_ic,
                    !can_step ? ctx.col_gray : ((has_pct && vol_half_pct >= 200) ? st.col_slate : st.col_white), true);

    char vol_buf[16];
    if (muted) {
      std::snprintf(vol_buf, sizeof(vol_buf), "Muted");
    } else if (has_pct) {
      if (half_step) {
        std::snprintf(vol_buf, sizeof(vol_buf), "%d.%d%%", vol_half_pct / 2, (vol_half_pct & 1) ? 5 : 0);
      } else {
        std::snprintf(vol_buf, sizeof(vol_buf), "%d%%", vol_pct);
      }
    } else {
      std::snprintf(vol_buf, sizeof(vol_buf), "%s", kUnknownGlyph);
    }

    const int mid_cx = vol_card_x0 + vol_card_w / 2;
    const int mid_max_w = std::max(36, vol_card_w - 2 * btn_w - dp_px(8));
    const UiFontView vol_font = ui::pick_fitting_font(vol_buf, mid_max_w, ctx.font_small, ctx.font_micro);
    const std::string fit_vol = fit_text_to_width_font(std::string(vol_buf), mid_max_w, vol_font);
    const UiColor vol_txt_col = muted ? st.col_red : (has_pct ? st.col_white : st.col_silver);

    if (has_pct) {
      int vol_lh = kAutoFonts.small;
      if (vol_font != nullptr) {
        int tw = 0, xo = 0, base = 0, th = 0;
        vol_font->measure("80%", &tw, &xo, &base, &th);
        if (th > 0) vol_lh = th;
      }
      const int vol_vpad = std::max(4, dp_px(5));
      const VStackItem vol_items[2] = {
          {vol_lh, 0, -1},
          {vol_bar_h, std::max(4, dp_px(6)), 3},
      };
      const VStackLayout vv = solve_vstack(y0 + vol_vpad, y0 + row_h - vol_vpad, vol_items, 2, true);
      ui::shadow_print(it, mid_cx, vv.cy[0], vol_font, vol_txt_col, UiTextAlign::CENTER, fit_vol.c_str());

      const float vb_r = 0.5f * static_cast<float>(vol_bar_h);
      fill_round_rect_aa(it, vol_bar_x0, vv.top[1], vol_bar_w, vol_bar_h, vb_r, kChromeLightRailTrack);
      stroke_round_rect_aa(it, vol_bar_x0, vv.top[1], vol_bar_w, vol_bar_h, vb_r,
                           ui::chrome_card_brd_off(), kChromeLightRailTrack, 1);
      if (!muted && vol_half_pct > 0) {
        const int raw_fill = static_cast<int>(std::lround(static_cast<float>(vol_half_pct) * 0.005f *
                                                          static_cast<float>(vol_bar_w)));
        fill_round_rect_aa(it, vol_bar_x0, vv.top[1],
                           std::clamp(std::max(vol_bar_h, raw_fill), vol_bar_h, vol_bar_w),
                           vol_bar_h, vb_r, st.theme_primary);
      }
    } else {
      ui::shadow_print(it, mid_cx, y_mid, vol_font, vol_txt_col, UiTextAlign::CENTER, fit_vol.c_str());
    }

    if (can_step) {
      const int step_pad = qa_required_hit_pad(btn_w, row_h, min_hit, row_min_h);
      frame_hits().add_rect(vol_card_x0, y0, btn_w, row_h,
                            WidgetId::QUICK_VOL_DOWN_BTN, kHitTap | kHitRapid, -1, step_pad);
      frame_hits().add_rect(up_x0, y0, btn_w, row_h,
                            WidgetId::QUICK_VOL_UP_BTN, kHitTap | kHitRapid, 1, step_pad);
    }
  }

  // Zone 2: 3-Up Quick Action Tiles
  {
    const int y_mid = row_cy[2];
    const int row_h = row_h_arr[2];
    const int bento_tile_w = std::max(dp_px(64), (row_w_arr[2] - 2 * tile_gap) / 3);
    const int bento_span = 3 * bento_tile_w + 2 * tile_gap;
    const int bento_x0 = cx - bento_span / 2;
    draw_qa_mode_tile(
        it, bento_x0 + bento_tile_w / 2, y_mid, bento_tile_w, row_h,
        prefs.bedtime_active ? "mdi:weather-night" : "mdi:moon-waning-crescent",
        "mdi:weather-night", "Bedtime", "Bedtime",
        prefs.bedtime_active, false, st.theme_primary, st.col_white, st.col_slate,
        ctx.font_small, WidgetId::QUICK_BEDTIME_TOGGLE, min_hit, row_min_h);
    draw_qa_mode_tile(
        it, cx, y_mid, bento_tile_w, row_h,
        prefs.do_not_disturb ? "mdi:bell-off" : "mdi:bell-off-outline",
        "mdi:bell-off", "Do Not Disturb", "DND",
        prefs.do_not_disturb, false, st.theme_primary, st.col_white, st.col_slate,
        ctx.font_small, WidgetId::QUICK_DND_TOGGLE, min_hit, row_min_h);
    draw_qa_mode_tile(
        it, bento_x0 + bento_span - bento_tile_w / 2, y_mid, bento_tile_w, row_h,
        "mdi:microphone", "mdi:microphone", "Assist", "Assist",
        false, !ctx.ha_connected, st.theme_primary, st.col_white, st.col_slate,
        ctx.font_small, WidgetId::QUICK_ASSIST_BTN, min_hit, row_min_h);
  }

#if LATTER_HAS_BATTERY
  const uint8_t hib_q8 = effective_qa_hib_slide_q8(rs, ctx.now_ms);
  if (hib_q8 > 0U) {
    const int dim_a = (static_cast<int>(hib_q8) * 188) / 255;
    const int dim_y1 = std::min(SCREEN_H - 1, row_cy[3] - row_h_arr[3] / 2 - dp_px(4));
    for_each_clip_y_band(0, dim_y1, [&](int cy0, int cy1) {
      for (int py = cy0; py <= cy1; ++py) {
        fast_hline_blend(it, 0, SCREEN_W, py, UiColor::BLACK, dim_a);
      }
    });
  }
#endif

  // Zone 3: Power Stage
  {
    const int y_mid = row_cy[3];
    const int row_h = row_h_arr[3];
    const int row_w = row_w_arr[3];
    const int pwr_gap = std::max(tile_gap + dp_px(4), dp_px(kStationary ? 24 : (kCompactRound ? 14 : 18)));
#if LATTER_HAS_BATTERY
    const int pwr_x0 = cx - row_w / 2;
    const int avail_pwr = std::max(120, row_w - pwr_gap);
    const int min_hib = std::min(avail_pwr / 2, dp_px(110));
    const int max_scr = std::max(min_hit, avail_pwr - min_hib);
    const int scr_w = std::clamp((avail_pwr * 49) / 100, std::min(min_hit, max_scr), max_scr);
    const int hib_x0 = pwr_x0 + scr_w + pwr_gap;
    const int hib_w = std::max(dp_px(96), (pwr_x0 + row_w) - hib_x0);
    const int hib_inset = std::max(3, dp_px(4));
    const int hib_thumb_r = std::max(12, row_h / 2 - hib_inset);
    const int hib_thumb_min_x = hib_x0 + hib_inset + hib_thumb_r;
    const int hib_thumb_max_x = std::max(hib_thumb_min_x + 1, hib_x0 + hib_w - hib_inset - hib_thumb_r);

    draw_qa_power_pill(it, pwr_x0, scr_w, y_mid, row_h,
                       "mdi:sleep", "Screen Off", "Sleep",
                       st.col_white, ctx.font_small,
                       WidgetId::QUICK_SCREEN_OFF_BTN, min_hit, row_min_h);

    const int y0 = y_mid - row_h / 2;
    const int track_r = row_h / 2;
    render_card_box(it, hib_x0, y0, hib_w, row_h,
                    ui::chrome_danger_bg(), st.col_red, track_r,
                    GlassVariant::Clear, st.col_white);

    const int travel = std::max(1, hib_thumb_max_x - hib_thumb_min_x);
    const int thumb_x = hib_thumb_min_x +
                        static_cast<int>(std::lround((static_cast<float>(hib_q8) / 255.0f) *
                                                     static_cast<float>(travel)));
    const int fill_w = std::clamp((thumb_x + hib_thumb_r + dp_px(2)) - (hib_x0 + 2), 0, hib_w - 4);
    if (fill_w >= row_h - 4) {
      fill_round_rect_glass(it, hib_x0 + 2, y0 + 2, fill_w, row_h - 4,
                            static_cast<float>(std::max(2, track_r - 2)), st.col_red, 118, 86);
    }

    if (hib_q8 < 200U && ctx.font_small != nullptr) {
      const int lbl_x0 = hib_thumb_min_x + hib_thumb_r + dp_px(4);
      const int lbl_x1 = hib_x0 + hib_w - dp_px(8);
      const int lbl_max_w = std::max(28, lbl_x1 - lbl_x0);
      const int lbl_cx = (lbl_x0 + lbl_x1) / 2;
      const char *hib_lbl = "Hibernate";
      UiFontView hib_font = ui::pick_fitting_font(hib_lbl, lbl_max_w, ctx.font_small, ctx.font_micro);
      if (hib_font == nullptr) hib_font = ctx.font_small;
      int fw = 0, fxo = 0, fbase = 0, fh = 0;
      hib_font->measure(hib_lbl, &fw, &fxo, &fbase, &fh);
      const int hib_lh = (fh > 0) ? fh : kAutoFonts.small;
      const int ch_hh_i = std::clamp(dp_px(4), 3, 6);
      const int v_pad = std::max(3, dp_px(4));
      const VStackItem hib_items[2] = {
          {hib_lh, 0, -1},
          {2 * ch_hh_i, std::max(2, dp_px(3)), 1},
      };
      const VStackLayout hv = solve_vstack(y0 + v_pad, y0 + row_h - v_pad, hib_items, 2, true);
      const std::string fit_hib = fit_text_to_width_font(std::string(hib_lbl), lbl_max_w, hib_font);
      ui::shadow_print(it, lbl_cx, hv.cy[0], hib_font, (hib_q8 > 110U) ? st.col_slate : st.col_white,
                       UiTextAlign::CENTER, fit_hib.c_str());

      const int ch_alphas[3] = {105, 175, 250};
      const float ch_hh = static_cast<float>(ch_hh_i);
      const float ch_w = std::max(3.5f, ch_hh * 1.15f);
      const float ch_thick = std::max(1.6f, dp_f(1.8f));
      const int ch_step = std::clamp(dp_px(12), 10, 16);
      const float ch_cy = static_cast<float>(hv.cy[1]);
      const int fade_alpha = (hib_q8 > 110U) ? 140 : 255;
      for (int ci = 0; ci < 3; ++ci) {
        const int ccx = lbl_cx + (ci - 1) * ch_step;
        if (ccx <= thumb_x + hib_thumb_r + dp_px(2)) continue;
        const float x_l = static_cast<float>(ccx) - ch_w * 0.5f;
        const float x_r = static_cast<float>(ccx) + ch_w * 0.5f;
        const int eff_a = (ch_alphas[ci] * fade_alpha) / 255;
        ui::draw_aa_line(it, x_l, ch_cy - ch_hh, x_r, ch_cy, ch_thick, st.col_white, eff_a);
        ui::draw_aa_line(it, x_r, ch_cy, x_l, ch_cy + ch_hh, ch_thick, st.col_white, eff_a);
      }
    }

    fast_filled_circle_aa(it, thumb_x + 1, y_mid + 1, hib_thumb_r + 1, kChromeShadow);
    fast_filled_circle_aa(it, thumb_x, y_mid, hib_thumb_r, st.col_red);
    fast_circle_aa(it, thumb_x, y_mid, static_cast<float>(hib_thumb_r), kChromeGlassSheen, 1.6f);
    render_mdi_icon(it, "mdi:power", thumb_x, y_mid,
                    std::clamp((hib_thumb_r * 13) / 10, 14, dp_px(24)), st.col_white, true);
    frame_hits().add_rect(hib_x0, y0, hib_w, row_h,
                          WidgetId::QUICK_HIBERNATE_BTN, kHitHorizSlider, 0,
                          qa_required_hit_pad(hib_w, row_h, min_hit, row_min_h));
#else
    const bool show_saver = (prefs.screensaver_mode != static_cast<uint8_t>(ScreensaverMode::Never));
    const int pwr_w = show_saver
                          ? std::max(dp_px(84), (row_w - pwr_gap) / 2)
                          : std::min(row_w, std::max(dp_px(220), min_hit * 2));
    const int pwr_span = 2 * pwr_w + pwr_gap;
    if (show_saver) {
      draw_qa_power_pill(it, cx - pwr_span / 2, pwr_w, y_mid, row_h,
                         resolve_qa_screensaver_mdi(prefs), "Screensaver", "Saver",
                         st.col_white, ctx.font_small,
                         WidgetId::QUICK_SCREENSAVER_BTN, min_hit, row_min_h);
    }
    draw_qa_power_pill(it, show_saver ? (cx + pwr_span / 2 - pwr_w) : (cx - pwr_w / 2),
                       pwr_w, y_mid, row_h,
                       "mdi:sleep", "Screen Off", "Sleep",
                       st.col_white, ctx.font_small,
                       WidgetId::QUICK_SCREEN_OFF_BTN, min_hit, row_min_h);
#endif
  }

  // Bottom Pull-Shade Dismiss Handle
  {
    const int hy = ly.back_y;
    const int handle_hit_h = std::max(18, dp_px(24));
    int handle_hit_w = std::min(ly.band_safe_span(hy, handle_hit_h, dp_px(12)),
                                std::max(min_hit, dp_px(110)));
    if (handle_hit_w < 44) handle_hit_w = std::min(ly.w - 16, 44);
    render_mdi_icon(it, "mdi:chevron-up", cx, hy - dp_px(3), std::clamp(dp_px(20), 14, 28), st.col_silver, true);
    const int bar_w = std::clamp(dp_px(38), 24, 56);
    const int bar_h = std::clamp(dp_px(4), 3, 6);
    fill_round_rect_aa(it, cx - bar_w / 2, hy + dp_px(6), bar_w, bar_h,
                       static_cast<float>(bar_h) * 0.5f, kChromeHomePill);
    const int h_y0 = std::clamp(hy - handle_hit_h / 2, 0, std::max(0, SCREEN_H - handle_hit_h));
    frame_hits().add_rect(cx - handle_hit_w / 2, h_y0, handle_hit_w, handle_hit_h,
                          WidgetId::BACK_BUTTON, kHitTap, 0,
                          qa_required_hit_pad(handle_hit_w, handle_hit_h, min_hit, min_hit));
  }
}

}  // namespace latter_ui
