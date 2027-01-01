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
    const int dot_cx = x0 + w - dot_off;
    const int dot_cy = y0 + dot_off;
    fast_filled_circle_aa(it, dot_cx + 1, dot_cy + 1, dot_r, kChromeShadow);
    fast_filled_circle_aa(it, dot_cx, dot_cy, dot_r, theme_primary);
  }

  int line_h = kAutoFonts.small;
  if (font != nullptr) {
    int tw = 0, xo = 0, base = 0, th = 0;
    font->measure("Ag", &tw, &xo, &base, &th);
    if (th > 0) line_h = th;
  }

  const int ic_px = std::clamp(std::min(h / 2 - dp_px(4), dp_px(30)), 18, dp_px(32));
  const int gap_ic_lbl = std::max(4, dp_px(6));
  const VStackItem tile_items[2] = {
      {ic_px, 0, -1},
      {line_h, gap_ic_lbl, 2},
  };
  const int v_pad = std::max(4, dp_px(6));
  const VStackLayout tv = solve_vstack(y0 + v_pad, y0 + h - v_pad, tile_items, 2, true);

  render_mdi_icon(it, mdi_slug, cx, tv.cy[0], ic_px, ic_c, true, mdi_fallback);

  if (font != nullptr && full_label != nullptr) {
    const int max_txt_w = std::max(28, w - dp_px(12));
    const char *chosen = pick_qa_label(font, max_txt_w, full_label, short_label);
    const std::string fit_lbl = fit_text_to_width_font(std::string(chosen), max_txt_w, font);
    ui::shadow_print(it, cx, tv.cy[1], font, text_c, UiTextAlign::CENTER, fit_lbl.c_str());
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
  const int icon_gap = dp_px(5);
  const int max_txt_w = std::max(24, w - icon_px - icon_gap - dp_px(18));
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

}  // namespace

void render_quick_actions_overlay(Rgb565Surface &it, const UiFrameContext &ctx,
                                  const SystemTakeoverState &st) {
  const auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &ac = area_ctx_state();
  const auto &ms = media_state();
  const auto &ly = layout();
  const bool show_vol_switcher = quick_actions_remote_vol_eligible(rs, ms, ctx.now_ms);
  const bool controls_remote = quick_actions_controls_remote_volume(rs, ms, ctx.now_ms);
  const auto g = compute_quick_actions_geom(show_vol_switcher);
  const int row_min_h = ly.min_row_hit_px();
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

  // Zone 0: Tactile Brightness Thumb Slider (1..100%) with clean uncut percentage readout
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

    render_mdi_icon(it, "mdi:white-balance-sunny", g.bri_ic_cx, y_mid, g.bri_ic_sz,
                    st.col_white, true, "mdi:brightness-6");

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

    char bri_txt[12];
    std::snprintf(bri_txt, sizeof(bri_txt), "%d%%", bri_pct);
    const int lbl_max_w = std::max(36, (x0 + row_w - dp_px(12)) - (track_x0 + track_w + dp_px(6)));
    const std::string fit_bri = fit_text_to_width_font(std::string(bri_txt), lbl_max_w, ctx.font_small);
    ui::shadow_print(it, x0 + row_w - dp_px(12), y_mid, ctx.font_small, st.col_white,
                     UiTextAlign::CENTER_RIGHT, fit_bri.c_str());

    frame_hits().add_rect(track_x0, y0, track_w, row_h,
                          WidgetId::QUICK_BRI_SLIDER, kHitTap | kHitHorizSlider,
                          static_cast<int16_t>(bri.kind),
                          qa_required_hit_pad(track_w, row_h, g.min_hit, row_min_h));
  }

  // Zone 1a: Contextual Volume Target Switcher (D-142: shown only while a controllable
  // remote speaker is actively playing; 1-tap flips between Remote Speaker and This Device).
  if (g.has_vol_switcher) {
    std::string target_lbl;
    const char *lead_mdi = "mdi:speaker";
    UiColor txt_col = st.col_silver;
    UiColor swap_col = st.col_slate;
    if (controls_remote) {
      lead_mdi = "mdi:speaker-wireless";
      txt_col = st.col_white;
      swap_col = st.theme_primary;
      if (!ms.speaker_name.empty()) {
        target_lbl = ms.speaker_name;
      } else if (!rs.music.active_speaker_name.empty()) {
        target_lbl = rs.music.active_speaker_name;
      } else {
        target_lbl = "Music Speaker";
      }
    } else {
      target_lbl = "This Device";
    }
    const int sw_vis_w = ui::context_switcher_row(
        it, cx, g.vol_sw_cy, g.vol_sw_max_w,
        lead_mdi, target_lbl, ctx.font_small, kAutoFonts.small,
        txt_col, swap_col, "mdi:speaker", "mdi:swap-horizontal");
    const int sw_hit_w = std::clamp(sw_vis_w + dp_px(24),
                                    std::min(g.vol_sw_max_w, g.min_hit), g.vol_sw_max_w);
    const int sw_y0 = g.vol_sw_cy - g.vol_sw_h / 2;
    frame_hits().add_rect(cx - sw_hit_w / 2, sw_y0, sw_hit_w, g.vol_sw_h,
                          WidgetId::QUICK_VOL_TARGET_BTN, kHitTap, 0,
                          qa_required_hit_pad(sw_hit_w, g.vol_sw_h, g.min_hit, row_min_h));
  }

  // Zone 1: Volume Stepper Deck (Mute orb + [ - | % + visual level meter | + ] rocker)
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
    const int y_mid = g.row_cy[kQuickActionsVolRowIdx];
    const int row_h = g.row_h[kQuickActionsVolRowIdx];
    const int y0 = y_mid - row_h / 2;

    ui::icon_circle_button(
        it, g.vol_mute_cx, y_mid, g.vol_mute_r,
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
    const bool down_pressed = can_step && (pressed_wid == WidgetId::QUICK_VOL_DOWN_BTN);
    const bool up_pressed = can_step && (pressed_wid == WidgetId::QUICK_VOL_UP_BTN);

    render_card_box(it, g.vol_card_x0, y0, g.vol_card_w, row_h,
                    can_step ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
                    can_step ? ui::chrome_card_brd_on() : ui::chrome_card_brd_off(),
                    kRadiusCardPx(), GlassVariant::Clear, can_step ? st.col_white : ctx.col_gray);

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
    const UiColor minus_col = !can_step ? ctx.col_gray : ((has_pct && vol_half_pct <= 0) ? st.col_slate : st.col_white);
    const UiColor plus_col = !can_step ? ctx.col_gray : ((has_pct && vol_half_pct >= 200) ? st.col_slate : st.col_white);
    render_mdi_icon(it, "mdi:minus", down_x0 + btn_w / 2, y_mid, step_ic, minus_col, true);
    render_mdi_icon(it, "mdi:plus", up_x0 + btn_w / 2, y_mid, step_ic, plus_col, true);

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

    const int mid_cx = g.vol_card_x0 + g.vol_card_w / 2;
    const int mid_max_w = std::max(36, g.vol_card_w - 2 * btn_w - dp_px(8));
    const UiFontView vol_font =
        ui::pick_fitting_font(vol_buf, mid_max_w, ctx.font_small, ctx.font_micro);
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
          {g.vol_bar_h, std::max(4, dp_px(6)), 3},
      };
      const VStackLayout vv = solve_vstack(y0 + vol_vpad, y0 + row_h - vol_vpad, vol_items, 2, true);

      ui::shadow_print(it, mid_cx, vv.cy[0], vol_font, vol_txt_col,
                       UiTextAlign::CENTER, fit_vol.c_str());

      // Visual Volume Level Gauge Bar matching Brightness track styling (no thumb knob).
      const int vb_h = g.vol_bar_h;
      const float vb_r = 0.5f * static_cast<float>(vb_h);
      fill_round_rect_aa(it, g.vol_bar_x0, vv.top[1], g.vol_bar_w, vb_h, vb_r, kChromeLightRailTrack);
      stroke_round_rect_aa(it, g.vol_bar_x0, vv.top[1], g.vol_bar_w, vb_h, vb_r,
                           ui::chrome_card_brd_off(), kChromeLightRailTrack, 1);
      if (!muted && vol_half_pct > 0) {
        const float vol_frac = static_cast<float>(vol_half_pct) * 0.005f;
        const int raw_fill = static_cast<int>(std::lround(vol_frac * static_cast<float>(g.vol_bar_w)));
        const int v_fill_w = std::clamp(std::max(vb_h, raw_fill), vb_h, g.vol_bar_w);
        fill_round_rect_aa(it, g.vol_bar_x0, vv.top[1], v_fill_w, vb_h, vb_r, st.theme_primary);
      }
    } else {
      ui::shadow_print(it, mid_cx, y_mid, vol_font, vol_txt_col,
                       UiTextAlign::CENTER, fit_vol.c_str());
    }

    if (can_step) {
      const int step_pad = qa_required_hit_pad(btn_w, row_h, g.min_hit, row_min_h);
      frame_hits().add_rect(down_x0, y0, btn_w, row_h,
                            WidgetId::QUICK_VOL_DOWN_BTN, kHitTap, -1, step_pad);
      frame_hits().add_rect(up_x0, y0, btn_w, row_h,
                            WidgetId::QUICK_VOL_UP_BTN, kHitTap, 1, step_pad);
    }
  }

  // Zone 2: 3-Up Quick Action Tiles (Bedtime, Do Not Disturb, Voice Assist)
  {
    const int y_mid = g.row_cy[2];
    const int row_h = g.row_h[2];
    draw_qa_mode_tile(
        it, g.tile_cx[0], y_mid, g.bento_tile_w, row_h,
        prefs.bedtime_active ? "mdi:weather-night" : "mdi:moon-waning-crescent",
        "mdi:weather-night",
        "Bedtime", "Bedtime",
        prefs.bedtime_active, false,
        st.theme_primary, st.col_white, st.col_slate,
        ctx.font_small, WidgetId::QUICK_BEDTIME_TOGGLE, g.min_hit, row_min_h);

    draw_qa_mode_tile(
        it, g.tile_cx[1], y_mid, g.bento_tile_w, row_h,
        prefs.do_not_disturb ? "mdi:bell-off" : "mdi:bell-off-outline",
        "mdi:bell-off",
        "Do Not Disturb", "DND",
        prefs.do_not_disturb, false,
        st.theme_primary, st.col_white, st.col_slate,
        ctx.font_small, WidgetId::QUICK_DND_TOGGLE, g.min_hit, row_min_h);

    draw_qa_mode_tile(
        it, g.tile_cx[2], y_mid, g.bento_tile_w, row_h,
        "mdi:microphone", "mdi:microphone",
        "Assist", "Assist",
        false, !ctx.ha_connected,
        st.theme_primary, st.col_white, st.col_slate,
        ctx.font_small, WidgetId::QUICK_ASSIST_BTN, g.min_hit, row_min_h);
  }

#if LATTER_HAS_BATTERY
  // Progressive dim curtain over upper shade while sliding toward Hibernate
  const uint8_t hib_q8 = effective_qa_hib_slide_q8(rs, ctx.now_ms);
  if (hib_q8 > 0U) {
    const int dim_a = (static_cast<int>(hib_q8) * 188) / 255;
    const int dim_y1 = std::min(SCREEN_H - 1, g.row_cy[3] - g.row_h[3] / 2 - dp_px(4));
    for_each_clip_y_band(0, dim_y1, [&](int cy0, int cy1) {
      for (int py = cy0; py <= cy1; ++py) {
        fast_hline_blend(it, 0, SCREEN_W, py, UiColor::BLACK, dim_a);
      }
    });
  }
#endif

  // Zone 3: Power Stage — Stadium Action Pills with Clear Safety Separation
  {
    const int y_mid = g.row_cy[3];
    const int row_h = g.row_h[3];
#if LATTER_HAS_BATTERY
    // Left: Labeled Stadium Screen Off Pill (clearly separated from Hibernate)
    draw_qa_power_pill(
        it, g.scr_x0, g.scr_w, y_mid, row_h,
        "mdi:sleep", "Screen Off", "Sleep",
        st.col_white, ctx.font_small,
        WidgetId::QUICK_SCREEN_OFF_BTN, g.min_hit, row_min_h);

    // Right: Compact Crimson Slide-to-Hibernate Track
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
        const int lbl_x0 = g.hib_thumb_min_x + g.hib_thumb_r + dp_px(4);
        const int lbl_x1 = x0 + g.hib_w - dp_px(8);
        const int lbl_max_w = std::max(28, lbl_x1 - lbl_x0);
        const int lbl_cx = (lbl_x0 + lbl_x1) / 2;

        const char *hib_lbl = "Hibernate";
        UiFontView hib_font = ui::pick_fitting_font(hib_lbl, lbl_max_w, ctx.font_small, ctx.font_micro);
        if (hib_font == nullptr) hib_font = ctx.font_small;

        int hib_lh = kAutoFonts.small;
        {
          int fw = 0, fxo = 0, fbase = 0, fh = 0;
          hib_font->measure(hib_lbl, &fw, &fxo, &fbase, &fh);
          if (fh > 0) hib_lh = fh;
        }
        const int ch_hh_i = std::clamp(dp_px(4), 3, 6);
        const int ch_h = 2 * ch_hh_i;
        const int v_pad = std::max(3, dp_px(4));
        const VStackItem hib_items[2] = {
            {hib_lh, 0, -1},
            {ch_h, std::max(2, dp_px(3)), 1},
        };
        const VStackLayout hv = solve_vstack(y0 + v_pad, y0 + row_h - v_pad, hib_items, 2, true);

        const std::string fit_hib = fit_text_to_width_font(std::string(hib_lbl), lbl_max_w, hib_font);
        const UiColor lbl_c = (hib_q8 > 110U) ? st.col_slate : st.col_white;
        ui::shadow_print(it, lbl_cx, hv.cy[0], hib_font, lbl_c,
                         UiTextAlign::CENTER, fit_hib.c_str());

        // Graduated left-to-right AA chevrons (`› › ›`) give an unmistakable slide affordance
        // on every battery geometry without truncating or dropping the directional cue.
        const int ch_alphas[3] = {105, 175, 250};
        const float ch_hh = static_cast<float>(ch_hh_i);
        const float ch_w = std::max(3.5f, ch_hh * 1.15f);
        const float ch_thick = std::max(1.6f, dp_f(1.8f));
        const int ch_step = std::clamp(dp_px(12), 10, 16);
        const float ch_cy = static_cast<float>(hv.cy[1]);
        const int fade_alpha = (hib_q8 > 110U) ? 140 : 255;
        for (int ci = 0; ci < 3; ++ci) {
          const int ccx = lbl_cx + (ci - 1) * ch_step;
          if (ccx <= thumb_x + g.hib_thumb_r + dp_px(2)) continue;
          const float x_l = static_cast<float>(ccx) - ch_w * 0.5f;
          const float x_r = static_cast<float>(ccx) + ch_w * 0.5f;
          const int eff_a = (ch_alphas[ci] * fade_alpha) / 255;
          ui::draw_aa_line(it, x_l, ch_cy - ch_hh, x_r, ch_cy, ch_thick, st.col_white, eff_a);
          ui::draw_aa_line(it, x_r, ch_cy, x_l, ch_cy + ch_hh, ch_thick, st.col_white, eff_a);
        }
      }

      fast_filled_circle_aa(it, thumb_x + 1, y_mid + 1, g.hib_thumb_r + 1, kChromeShadow);
      fast_filled_circle_aa(it, thumb_x, y_mid, g.hib_thumb_r, st.col_red);
      fast_circle_aa(it, thumb_x, y_mid, static_cast<float>(g.hib_thumb_r), kChromeGlassSheen, 1.6f);
      const int ic_sz = std::clamp((g.hib_thumb_r * 13) / 10, 14, dp_px(24));
      render_mdi_icon(it, "mdi:power", thumb_x, y_mid, ic_sz, st.col_white, true);

      frame_hits().add_rect(x0, y0, g.hib_w, row_h,
                            WidgetId::QUICK_HIBERNATE_BTN, kHitHorizSlider, 0,
                            qa_required_hit_pad(g.hib_w, row_h, g.min_hit, row_min_h));
    }
#else
    if (prefs.screensaver_mode != static_cast<uint8_t>(ScreensaverMode::Never)) {
      draw_qa_power_pill(
          it, g.pwr_left_cx - g.pwr_tile_w / 2, g.pwr_tile_w, y_mid, row_h,
          resolve_qa_screensaver_mdi(prefs), "Screensaver", "Saver",
          st.col_white, ctx.font_small,
          WidgetId::QUICK_SCREENSAVER_BTN, g.min_hit, row_min_h);

      draw_qa_power_pill(
          it, g.pwr_right_cx - g.pwr_tile_w / 2, g.pwr_tile_w, y_mid, row_h,
          "mdi:sleep", "Screen Off", "Sleep",
          st.col_white, ctx.font_small,
          WidgetId::QUICK_SCREEN_OFF_BTN, g.min_hit, row_min_h);
    } else {
      draw_qa_power_pill(
          it, cx - g.pwr_single_w / 2, g.pwr_single_w, y_mid, row_h,
          "mdi:sleep", "Screen Off", "Sleep",
          st.col_white, ctx.font_small,
          WidgetId::QUICK_SCREEN_OFF_BTN, g.min_hit, row_min_h);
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
                          qa_required_hit_pad(g.handle_hit_w, g.handle_hit_h, g.min_hit, g.min_hit));
  }
}

}  // namespace latter_ui
