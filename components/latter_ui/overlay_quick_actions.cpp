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
  ui::draw_icon_speaker(it, ix, iy, ir, col, !muted, shadow, muted);
}

int qa_required_hit_pad(int w, int h, int min_hit) noexcept {
  const int req_w = std::max(0, (min_hit - w + 1) / 2);
  const int req_h = std::max(0, (min_hit - h + 1) / 2);
  return std::max(std::max(4, dp_px(4)), std::max(req_w, req_h));
}

#if !LATTER_HAS_BATTERY
const char *resolve_qa_screensaver_mdi(const PersistedDevicePrefs &prefs) noexcept {
  const std::string_view sv(pref_screensaver_style_cstr(prefs));
  if (sv == "Clock Face") return "mdi:clock-outline";
  if (sv == "Photo Frame") return "mdi:image-multiple-outline";
  if (sv == "Camera View") return "mdi:cctv";
  return "mdi:shimmer";
}
#endif

void draw_qa_bento_tile(Rgb565Surface &it, int cx, int cy, int w, int h,
                        const char *mdi_slug, const char *mdi_fallback,
                        const char *full_label, const char *short_label,
                        const char *subtitle, bool active, bool inverted_medallion,
                        UiColor theme_primary, UiColor col_white, UiColor col_slate,
                        UiFontView font, uint16_t widget_id, int min_hit) {
  const int x0 = cx - w / 2;
  const int y0 = cy - h / 2;
  const UiColor bg_c = active ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off();
  const UiColor brd_c = active
                            ? theme_primary
                            : (inverted_medallion ? ui::chrome_card_brd_on() : ui::chrome_card_brd_on());
  const UiColor text_c = (active || inverted_medallion) ? col_white : col_white;
  const UiColor sub_c = active ? theme_primary : col_slate;

  render_card_box(it, x0, y0, w, h, bg_c, brd_c, kRadiusCardPx(), GlassVariant::Clear, text_c);

  const int pad_x = std::clamp(dp_px(12), 8, 18);
  const int disc_r = inverted_medallion
                         ? std::clamp(h / 2 - dp_px(8), 11, dp_px(20))
                         : 0;
  const int ic_px = inverted_medallion
                        ? std::clamp((disc_r * 14) / 10, 14, dp_px(24))
                        : std::clamp(h / 2 - dp_px(4), 16, dp_px(28));
  const int ic_half = inverted_medallion ? disc_r : (ic_px / 2);
  const int ic_cx = x0 + pad_x + ic_half;

  if (inverted_medallion) {
    fast_filled_circle_aa(it, ic_cx + 1, cy + 1, disc_r, kChromeShadow);
    fast_filled_circle_aa(it, ic_cx, cy, disc_r, col_white);
    render_mdi_icon(it, mdi_slug, ic_cx, cy, ic_px, kChromeShadow, false, mdi_fallback);
  } else {
    const UiColor ic_c = active ? theme_primary : col_white;
    render_mdi_icon(it, mdi_slug, ic_cx, cy, ic_px, ic_c, true, mdi_fallback);
  }

  const int txt_x0 = ic_cx + ic_half + std::max(8, dp_px(10));
  const int max_txt_w = std::max(32, (x0 + w - pad_x) - txt_x0);

  if (font != nullptr && full_label != nullptr) {
    int line_h = kAutoFonts.small;
    {
      int tw = 0, xo = 0, base = 0, th = 0;
      font->measure("Ag", &tw, &xo, &base, &th);
      if (th > 0) line_h = th;
    }
    const char *chosen_lbl = full_label;
    if (short_label != nullptr && short_label[0] != '\0') {
      int fw = 0, fxo = 0, fbase = 0, fh = 0;
      font->measure(full_label, &fw, &fxo, &fbase, &fh);
      if (fw > max_txt_w) {
        chosen_lbl = short_label;
      }
    }
    const std::string fit_lbl = fit_text_to_width_font(std::string(chosen_lbl), max_txt_w, font);
    const bool show_sub = (subtitle != nullptr && subtitle[0] != '\0' &&
                           h >= 2 * line_h + dp_px(12));
    if (show_sub) {
      const int half_step = std::min(h / 4, std::max(dp_px(9), (line_h + 2) / 2));
      ui::shadow_print(it, txt_x0, cy - half_step, font, text_c, UiTextAlign::CENTER_LEFT, fit_lbl.c_str());
      const std::string fit_sub = fit_text_to_width_font(std::string(subtitle), max_txt_w, font);
      ui::shadow_print(it, txt_x0, cy + half_step, font, sub_c, UiTextAlign::CENTER_LEFT, fit_sub.c_str());
    } else {
      ui::shadow_print(it, txt_x0, cy, font, text_c, UiTextAlign::CENTER_LEFT, fit_lbl.c_str());
    }
  }

  if (widget_id != WidgetId::NONE) {
    frame_hits().add_centered_rect(cx, cy, w, h, widget_id, kHitTap, 0,
                                   qa_required_hit_pad(w, h, min_hit));
  }
}

}  // namespace

void render_quick_actions_overlay(Rgb565Surface &it, const UiFrameContext &ctx,
                                  const SystemTakeoverState &st) {
  const auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &ac = area_ctx_state();
  const auto &ly = layout();
  const auto g = compute_quick_actions_geom();
  const int cx = st.cx;
  const int cy = st.cy;

  // Single backdrop paint respecting user-configured Day/Night Sky, Custom Wallpaper, or Solid Black.
  if (is_day_night_sky_wallpaper_url(ac.wallpaper_url)) {
    const auto &ws_qa = weather_state();
    if (has_known_day_night_phase(ws_qa.sun_state, ctx.now.is_valid(), ctx.now.hour)) {
      render_static_day_night_sky_base(
          it, cx, cy,
          resolve_day_night_sky_is_night(ws_qa.sun_state, ctx.now.is_valid(), ctx.now.hour));
    } else {
      frame_base(it, st.col_bg);
    }
  } else {
    const bool has_wall = (!ac.wallpaper_url.empty() &&
                           ac.wallpaper_url == rs.music.loaded_wallpaper_url &&
                           ctx.home_wallpaper_art.valid());
    render_page_wallpaper_base(it, ctx.home_wallpaper_art, has_wall, cx, st.col_bg);
  }

  // Live Context Header at ly.hdr_y: "<time> · <Area>" (mains) or "<time> · <batt%>" (battery)
  {
    char t_buf[16];
    char ampm_buf[8] = "";
    char time_full[28];
    if (ctx.now.is_valid()) {
      format_time_hhmm(ctx.now.hour, ctx.now.minute, prefs.is_24h_format,
                       t_buf, sizeof(t_buf), ampm_buf);
      if (!prefs.is_24h_format && ampm_buf[0] != '\0') {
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
      if (rs.hw_batt_charging) {
        std::snprintf(hdr_buf, sizeof(hdr_buf), "%s · %d%% Chg", time_full, batt_pct);
      } else if (rs.hw_usb_connected) {
        std::snprintf(hdr_buf, sizeof(hdr_buf), "%s · %d%% USB", time_full, batt_pct);
      } else {
        std::snprintf(hdr_buf, sizeof(hdr_buf), "%s · %d%%", time_full, batt_pct);
      }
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

  // Zone 0: Context-Aware Brightness Tactile Thumb Capsule (1..100%)
  const auto bri = resolve_active_brightness_target(
      prefs, weather_state().sun_state, ctx.now.is_valid(),
      ctx.now.is_valid() ? ctx.now.hour : 12,
      ac.area_ambient_pct, rs.nav.ambient_bri_override_pct);
  {
    const int bri_pct = std::clamp(static_cast<int>(bri.pct), 1, 100);
    const float bri_frac = static_cast<float>(bri_pct - 1) / 99.0f;
    const int y_mid = g.row_cy[kQuickActionsBriRowIdx];
    const int row_h = g.row_h[kQuickActionsBriRowIdx];
    const int row_w = g.row_w[kQuickActionsBriRowIdx];
    const int x0 = g.bri_x0;
    const int y0 = g.bri_y0;

    render_card_box(it, x0, y0, row_w, row_h,
                    ui::chrome_card_bg_on(), ui::chrome_card_brd_on(),
                    kRadiusCardPx(), GlassVariant::Clear, st.col_white);

    const char *bri_mdi = "mdi:white-balance-sunny";
    UiColor bri_ic_c = st.col_white;
    const char *mode_tag = nullptr;
    if (bri.kind == ActiveBrightnessTargetKind::BEDTIME) {
      bri_mdi = "mdi:weather-night";
      bri_ic_c = st.col_gold;
      mode_tag = "Bed";
    } else if (bri.kind == ActiveBrightnessTargetKind::AMBIENT) {
      bri_mdi = "mdi:brightness-auto";
      bri_ic_c = st.theme_primary;
      mode_tag = "Auto";
    } else if (bri.kind == ActiveBrightnessTargetKind::AMBIENT_OVERRIDE) {
      bri_mdi = "mdi:brightness-auto";
      bri_ic_c = st.col_silver;
      mode_tag = "Auto";
    } else if (bri.kind == ActiveBrightnessTargetKind::DAY) {
      bri_mdi = "mdi:brightness-auto";
      bri_ic_c = st.theme_primary;
      mode_tag = "Day";
    } else if (bri.kind == ActiveBrightnessTargetKind::NIGHT) {
      bri_mdi = "mdi:brightness-auto";
      bri_ic_c = st.theme_primary;
      mode_tag = "Night";
    }

    const int ic_sz = std::clamp(dp_px(20), 15, 28);
    const int ic_cx = x0 + dp_px(18);
    render_mdi_icon(it, bri_mdi, ic_cx, y_mid, ic_sz, bri_ic_c, true, "mdi:brightness-6");

    const int bar_h = g.bri_bar_h;
    const int bar_y0 = y_mid - bar_h / 2;
    const float bar_r = 0.5f * static_cast<float>(bar_h);
    const int track_x0 = g.bri_track_x0;
    const int track_w = g.bri_track_w;

    fill_round_rect_aa(it, track_x0, bar_y0, track_w, bar_h, bar_r, kChromeLightRailTrack);
    stroke_round_rect_aa(it, track_x0, bar_y0, track_w, bar_h, bar_r,
                         ui::chrome_card_brd_off(), kChromeLightRailTrack, 1);
    const int fill_w = static_cast<int>(std::lround(bri_frac * static_cast<float>(track_w)));
    if (fill_w >= bar_h) {
      fill_round_rect_aa(it, track_x0, bar_y0, fill_w, bar_h, bar_r, st.theme_primary);
    } else if (fill_w > 2) {
      fill_round_rect_aa(it, track_x0, bar_y0, std::min(track_w, bar_h), bar_h, bar_r, st.theme_primary);
    }

    const int thumb_r = g.bri_thumb_r;
    const int thumb_min_x = track_x0 + thumb_r;
    const int thumb_max_x = std::max(thumb_min_x, track_x0 + track_w - thumb_r);
    const int thumb_x = thumb_min_x + static_cast<int>(std::lround(bri_frac * static_cast<float>(thumb_max_x - thumb_min_x)));
    fast_filled_circle_aa(it, thumb_x + 1, y_mid + 1, thumb_r + 1, kChromeShadow);
    fast_filled_circle_aa(it, thumb_x, y_mid, thumb_r + 1, kChromeSliderThumbRing);
    fast_filled_circle_aa(it, thumb_x, y_mid, thumb_r - 1, kChromeSliderThumb);
    fast_filled_circle_aa(it, thumb_x, y_mid, std::max(3, thumb_r - 4), st.theme_primary);

    char bri_txt[24];
    if (mode_tag != nullptr && row_w >= dp_px(320)) {
      std::snprintf(bri_txt, sizeof(bri_txt), "%s · %d%%", mode_tag, bri_pct);
    } else {
      std::snprintf(bri_txt, sizeof(bri_txt), "%d%%", bri_pct);
    }
    const int lbl_max_w = std::max(36, (x0 + row_w - dp_px(12)) - (track_x0 + track_w + dp_px(6)));
    const std::string fit_bri = fit_text_to_width_font(std::string(bri_txt), lbl_max_w, ctx.font_small);
    ui::shadow_print(it, x0 + row_w - dp_px(12), y_mid, ctx.font_small, st.col_white,
                     UiTextAlign::CENTER_RIGHT, fit_bri.c_str());

    frame_hits().add_rect(track_x0, y0, track_w, row_h,
                          WidgetId::QUICK_BRI_SLIDER, kHitTap | kHitHorizSlider,
                          static_cast<int16_t>(bri.kind),
                          qa_required_hit_pad(track_w, row_h, g.min_hit));
  }

  // Zone 1: Volume Stepper Deck (Option V1: Mute orb + [ - | 60% | + ] rocker)
  {
    const int vol_pct = std::clamp(ctx.spk_vol_pct, 0, 100);
    const bool muted = (vol_pct == 0);
    const int y_mid = g.row_cy[kQuickActionsVolRowIdx];
    const int row_h = g.row_h[kQuickActionsVolRowIdx];
    const int y0 = y_mid - row_h / 2;

    ui::icon_circle_button(
        it, g.vol_mute_cx, y_mid, g.vol_mute_r,
        muted ? ui::chrome_danger_bg() : ui::chrome_card_bg_off(),
        muted ? st.col_red : ui::chrome_card_brd_on(),
        muted ? st.col_red : st.col_white,
        draw_qa_mute_icon, muted ? reinterpret_cast<void *>(1) : nullptr,
        WidgetId::QUICK_VOL_MUTE_BTN,
        kHitTap | kHitCircle, 0, -1);

    const auto &gest = touch_gesture();
    const uint16_t pressed_wid = (gest.active && !gest.swipe_committed && !gest.tap_cancelled)
                                     ? gest.pressed_wid
                                     : WidgetId::NONE;
    const bool down_pressed = (pressed_wid == WidgetId::QUICK_VOL_DOWN_BTN);
    const bool up_pressed = (pressed_wid == WidgetId::QUICK_VOL_UP_BTN);

    render_card_box(it, g.vol_card_x0, y0, g.vol_card_w, row_h,
                    ui::chrome_card_bg_on(), ui::chrome_card_brd_on(),
                    kRadiusCardPx(), GlassVariant::Clear, st.col_white);

    const int btn_w = g.vol_btn_w;
    const int down_x0 = g.vol_card_x0;
    const int up_x0 = g.vol_card_x0 + g.vol_card_w - btn_w;
    const int card_r = kRadiusCardPx();

    if (down_pressed) {
      fill_round_rect_glass(it, down_x0 + 2, y0 + 2, btn_w - 4, row_h - 4,
                            static_cast<float>(std::max(2, card_r - 2)), st.theme_primary, 112, 84);
    }
    if (up_pressed) {
      fill_round_rect_glass(it, up_x0 + 2, y0 + 2, btn_w - 4, row_h - 4,
                            static_cast<float>(std::max(2, card_r - 2)), st.theme_primary, 112, 84);
    }

    const int div_h = std::max(14, row_h - dp_px(18));
    const int div_y0 = y_mid - div_h / 2;
    fast_vline(it, down_x0 + btn_w, div_y0, div_h, ui::chrome_card_brd_off());
    fast_vline(it, up_x0 - 1, div_y0, div_h, ui::chrome_card_brd_off());

    const int step_ic = std::clamp(dp_px(20), 15, 28);
    render_mdi_icon(it, "mdi:minus", down_x0 + btn_w / 2, y_mid, step_ic,
                    (vol_pct <= 0) ? st.col_slate : st.col_white, true);
    render_mdi_icon(it, "mdi:plus", up_x0 + btn_w / 2, y_mid, step_ic,
                    (vol_pct >= 100) ? st.col_slate : st.col_white, true);

    char vol_buf[16];
    if (muted) {
      std::snprintf(vol_buf, sizeof(vol_buf), "Muted");
    } else {
      std::snprintf(vol_buf, sizeof(vol_buf), "%d%%", vol_pct);
    }
    const int mid_cx = g.vol_card_x0 + g.vol_card_w / 2;
    const int mid_max_w = std::max(36, g.vol_card_w - 2 * btn_w - dp_px(8));
    const std::string fit_vol = fit_text_to_width_font(std::string(vol_buf), mid_max_w, ctx.font_small);
    ui::shadow_print(it, mid_cx, y_mid, ctx.font_small, muted ? st.col_red : st.col_white,
                     UiTextAlign::CENTER, fit_vol.c_str());

    const int step_pad = qa_required_hit_pad(btn_w, row_h, g.min_hit);
    frame_hits().add_rect(down_x0, y0, btn_w, row_h,
                          WidgetId::QUICK_VOL_DOWN_BTN, kHitTap, -1, step_pad);
    frame_hits().add_rect(up_x0, y0, btn_w, row_h,
                          WidgetId::QUICK_VOL_UP_BTN, kHitTap, 1, step_pad);
  }

  // Zone 2: 2-Up Bento Quick-Toggle Tiles (Bedtime + Do Not Disturb)
  {
    const int y_mid = g.row_cy[2];
    const int row_h = g.row_h[2];
    draw_qa_bento_tile(
        it, g.bento_left_cx, y_mid, g.bento_tile_w, row_h,
        prefs.bedtime_active ? "mdi:weather-night" : "mdi:moon-waning-crescent",
        "mdi:weather-night",
        "Bedtime", "Bedtime",
        prefs.bedtime_active ? "On" : "Off",
        prefs.bedtime_active, false,
        st.theme_primary, st.col_white, st.col_slate,
        ctx.font_small, WidgetId::QUICK_BEDTIME_TOGGLE, g.min_hit);

    draw_qa_bento_tile(
        it, g.bento_right_cx, y_mid, g.bento_tile_w, row_h,
        prefs.do_not_disturb ? "mdi:bell-off" : "mdi:bell-off-outline",
        "mdi:bell-off",
        "Do Not Disturb", "DND",
        prefs.do_not_disturb ? "On" : "Off",
        prefs.do_not_disturb, false,
        st.theme_primary, st.col_white, st.col_slate,
        ctx.font_small, WidgetId::QUICK_DND_TOGGLE, g.min_hit);
  }

#if LATTER_HAS_BATTERY
  // Progressive dim curtain over upper shade while sliding toward Hibernate
  const uint8_t hib_q8 = effective_qa_hib_slide_q8(rs, ctx.now_ms);
  if (hib_q8 > 0U) {
    const int dim_a = (static_cast<int>(hib_q8) * 188) / 255;
    const int dim_y1 = std::min(SCREEN_H - 1, g.row_cy[3] - g.row_h[3] / 2 - dp_px(4));
    const int cy0 = std::max(0, clip_y0());
    const int cy1 = std::min(dim_y1, clip_y1());
    for (int py = cy0; py <= cy1; ++py) {
      fast_hline_blend(it, 0, SCREEN_W, py, UiColor::BLACK, dim_a);
    }
  }
#endif

  // Zone 3: Hardware Power Stage (Option P1)
  {
    const int y_mid = g.row_cy[3];
    const int row_h = g.row_h[3];
#if LATTER_HAS_BATTERY
    // Left: 1-tap circular Screen Off orb with solid inverted power medallion
    {
      render_glass_circle(it, g.pwr_orb_cx, y_mid, g.pwr_orb_r,
                          ui::chrome_card_bg_off(), ui::chrome_card_brd_on());
      const int disc_r = std::max(11, g.pwr_orb_r - dp_px(4));
      fast_filled_circle_aa(it, g.pwr_orb_cx, y_mid, disc_r, st.col_white);
      const int ic_sz = std::clamp((disc_r * 14) / 10, 14, dp_px(24));
      render_mdi_icon(it, "mdi:power", g.pwr_orb_cx, y_mid, ic_sz, kChromeShadow, false);
      const int min_r = (g.min_hit + 1) / 2;
      const int orb_pad = std::max(dp_px(4), std::max(0, min_r - g.pwr_orb_r));
      frame_hits().add_circle(g.pwr_orb_cx, y_mid, g.pwr_orb_r,
                              WidgetId::QUICK_SCREEN_OFF_BTN, kHitTap | kHitCircle, 0, orb_pad);
    }

    // Right: Crimson Slide-to-Hibernate track
    {
      const int x0 = g.hib_x0;
      const int y0 = y_mid - row_h / 2;
      const int track_r = row_h / 2;
      render_card_box(it, x0, y0, g.hib_w, row_h,
                      ui::chrome_danger_bg(), st.col_red, track_r,
                      GlassVariant::Clear, st.col_white);

      const int travel = std::max(1, g.hib_thumb_max_x - g.hib_thumb_min_x);
      const int thumb_x = g.hib_thumb_min_x +
                          static_cast<int>(std::lround((static_cast<float>(hib_q8) / 255.0f) *
                                                       static_cast<float>(travel)));

      const int fill_w = std::clamp((thumb_x + g.hib_thumb_r + dp_px(2)) - (x0 + 2), 0, g.hib_w - 4);
      if (fill_w >= row_h - 4) {
        fill_round_rect_glass(it, x0 + 2, y0 + 2, fill_w, row_h - 4,
                              static_cast<float>(std::max(2, track_r - 2)), st.col_red, 118, 86);
      }

      if (hib_q8 < 200U && ctx.font_small != nullptr) {
        const int lbl_x0 = g.hib_thumb_min_x + g.hib_thumb_r + dp_px(6);
        const int lbl_x1 = x0 + g.hib_w - dp_px(12);
        const int lbl_max_w = std::max(32, lbl_x1 - lbl_x0);
        const char *hib_lbl = "Slide to Hibernate";
        int fw = 0, fxo = 0, fbase = 0, fh = 0;
        ctx.font_small->measure(hib_lbl, &fw, &fxo, &fbase, &fh);
        if (fw > lbl_max_w) hib_lbl = "Hibernate >";
        const std::string fit_hib = fit_text_to_width_font(std::string(hib_lbl), lbl_max_w, ctx.font_small);
        const UiColor lbl_c = (hib_q8 > 110U) ? st.col_slate : st.col_white;
        ui::shadow_print(it, (lbl_x0 + lbl_x1) / 2, y_mid, ctx.font_small, lbl_c,
                         UiTextAlign::CENTER, fit_hib.c_str());
      }

      fast_filled_circle_aa(it, thumb_x + 1, y_mid + 1, g.hib_thumb_r + 1, kChromeShadow);
      fast_filled_circle_aa(it, thumb_x, y_mid, g.hib_thumb_r, st.col_red);
      fast_circle_aa(it, thumb_x, y_mid, static_cast<float>(g.hib_thumb_r), kChromeGlassSheen, 1.5f);
      const int ic_sz = std::clamp((g.hib_thumb_r * 13) / 10, 14, dp_px(24));
      render_mdi_icon(it, "mdi:power", thumb_x, y_mid, ic_sz, st.col_white, true);

      frame_hits().add_rect(x0, y0, g.hib_w, row_h,
                            WidgetId::QUICK_HIBERNATE_BTN, kHitTap | kHitHorizSlider, 0,
                            qa_required_hit_pad(g.hib_w, row_h, g.min_hit));
    }
#else
    if (prefs.screensaver_mode != static_cast<uint8_t>(ScreensaverMode::Never)) {
      draw_qa_bento_tile(
          it, g.pwr_left_cx, y_mid, g.pwr_tile_w, row_h,
          resolve_qa_screensaver_mdi(prefs), "mdi:creation",
          "Screensaver", "Saver",
          nullptr, false, false,
          st.theme_primary, st.col_white, st.col_slate,
          ctx.font_small, WidgetId::QUICK_SCREENSAVER_BTN, g.min_hit);

      draw_qa_bento_tile(
          it, g.pwr_right_cx, y_mid, g.pwr_tile_w, row_h,
          "mdi:power", "mdi:power",
          "Screen Off", "Off",
          nullptr, false, true,
          st.theme_primary, st.col_white, st.col_slate,
          ctx.font_small, WidgetId::QUICK_SCREEN_OFF_BTN, g.min_hit);
    } else {
      draw_qa_bento_tile(
          it, cx, y_mid, g.pwr_single_w, row_h,
          "mdi:power", "mdi:power",
          "Screen Off", "Off",
          nullptr, false, true,
          st.theme_primary, st.col_white, st.col_slate,
          ctx.font_small, WidgetId::QUICK_SCREEN_OFF_BTN, g.min_hit);
    }
#endif
  }

  // Bottom Pull-Shade Dismiss Handle at ly.back_y (registered as BACK_BUTTON)
  {
    const int hy = g.handle_y;
    const int chv_sz = std::clamp(dp_px(20), 14, 28);
    render_mdi_icon(it, "mdi:chevron-up", cx, hy - dp_px(3), chv_sz, st.col_silver, true);
    const int bar_w = std::clamp(dp_px(38), 24, 56);
    const int bar_h = std::clamp(dp_px(4), 3, 6);
    fill_round_rect_aa(it, cx - bar_w / 2, hy + dp_px(6), bar_w, bar_h,
                       static_cast<float>(bar_h) * 0.5f, kChromeHomePill);

    const int h_y0 = std::clamp(hy - g.handle_hit_h / 2, 0, std::max(0, SCREEN_H - g.handle_hit_h));
    frame_hits().add_rect(cx - g.handle_hit_w / 2, h_y0, g.handle_hit_w, g.handle_hit_h,
                          WidgetId::BACK_BUTTON, kHitTap, 0,
                          qa_required_hit_pad(g.handle_hit_w, g.handle_hit_h, g.min_hit));
  }
}

}  // namespace latter_ui
