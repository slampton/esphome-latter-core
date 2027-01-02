#include "ui_widgets.h"
#include "ui_pages.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace latter_ui {
using namespace latter_core;

// ==============================================================================
// 1. Shared Frosted-Glass Chrome & Navigation Primitives
// ==============================================================================
UiColor render_card_box(Rgb565Surface &it, int x0, int y0, int w, int h,
                        UiColor bg_c, UiColor border_c, int r,
                        GlassVariant variant, UiColor ref_text,
                        bool sample_surface) {
  if (w <= 4 || h <= 4 || !clip_intersects_y(y0, y0 + h - 1)) return bg_c;
  if (r > h / 2) r = h / 2;
  if (r > w / 2) r = w / 2;
  if (r < 2) r = 2;

  GlassBackdrop bd{};
  UiColor eff_tint{}, rim_col{};
  int a_top = 0, a_bot = 0, rim_top = 0, rim_bot = 0;
  resolve_styled_glass(x0, y0, w, h, bg_c, border_c, variant, ref_text, -1, sample_surface,
                       bd, eff_tint, rim_col, a_top, a_bot, rim_top, rim_bot);

  fill_round_rect_glass_rimmed(it, x0, y0, w, h, static_cast<float>(r),
                               rim_col, rim_top, rim_bot, eff_tint, a_top, a_bot,
                               std::max(0.5f, static_cast<float>(r) - 1.0f));
  return bd.valid ? mix_color_q8(bd.mean, eff_tint, (a_top + a_bot) / 2) : eff_tint;
}

UiColor render_glass_circle(Rgb565Surface &it, int cx_btn, int cy_btn, int r,
                            UiColor bg_c, UiColor border_c,
                            int inner_hole_r, GlassVariant variant,
                            UiColor ref_text,
                            bool sample_surface) {
  if (r <= 1 || !clip_intersects_y(cy_btn - r, cy_btn + r)) return bg_c;
  const int d = 2 * r + 1;
  GlassBackdrop bd{};
  UiColor eff_tint{}, rim_col{};
  int a_top = 0, a_bot = 0, rim_top = 0, rim_bot = 0;
  resolve_styled_glass(cx_btn - r, cy_btn - r, d, d, bg_c, border_c, variant, ref_text, -1, sample_surface,
                       bd, eff_tint, rim_col, a_top, a_bot, rim_top, rim_bot);

  if (inner_hole_r <= 0) {
    fill_round_rect_glass_rimmed(it, cx_btn - r, cy_btn - r, d, d, static_cast<float>(r) + 0.5f,
                                 rim_col, rim_top, rim_bot, eff_tint, a_top, a_bot,
                                 static_cast<float>(r) - 0.5f);
  } else {
    fill_round_rect_glass(it, cx_btn - r, cy_btn - r, d, d, static_cast<float>(r) + 0.5f,
                          rim_col, rim_top, rim_bot, 1);
    const int hr = std::min(inner_hole_r, r - 2);
    if (hr > 0) {
      const int fill_r = r - 1;
      const int ir = hr + 1;
      const int ring_thick = fill_r - ir;
      if (ring_thick > 0) {
        fill_round_rect_glass(it, cx_btn - fill_r, cy_btn - fill_r, 2 * fill_r + 1, 2 * fill_r + 1,
                              static_cast<float>(fill_r) + 0.5f, eff_tint, a_top, a_bot, ring_thick);
      }
      fill_round_rect_glass(it, cx_btn - ir, cy_btn - ir, 2 * ir + 1, 2 * ir + 1,
                            static_cast<float>(ir) + 0.5f, rim_col, rim_bot, rim_top, 1);
    }
  }
  return bd.valid ? mix_color_q8(bd.mean, eff_tint, (a_top + a_bot) / 2) : eff_tint;
}

void render_scroll_chevron(Rgb565Surface &it, int x, int y, bool is_up,
                           UiColor c, UiColor shadow_c, bool shadow) {
  const int dx = std::max(5, dp_px(7));
  const int dy_hi = std::max(4, dp_px(5));
  const int dy_lo = std::max(3, dp_px(4));
  const int thick = std::max(2, dp_px(2));
  if (shadow) {
    for (int t = 0; t < thick; t++) {
      if (is_up) {
        fast_line(it, x - dx, y + dy_lo + 1 + t, x, y - dy_hi + 1 + t, shadow_c);
        fast_line(it, x + dx, y + dy_lo + 1 + t, x, y - dy_hi + 1 + t, shadow_c);
      } else {
        fast_line(it, x - dx, y - dy_hi + 1 + t, x, y + dy_lo + 1 + t, shadow_c);
        fast_line(it, x + dx, y - dy_hi + 1 + t, x, y + dy_lo + 1 + t, shadow_c);
      }
    }
  }
  for (int t = 0; t < thick; t++) {
    if (is_up) {
      fast_line(it, x - dx, y + dy_lo + t, x, y - dy_hi + t, c);
      fast_line(it, x + dx, y + dy_lo + t, x, y - dy_hi + t, c);
    } else {
      fast_line(it, x - dx, y - dy_hi + t, x, y + dy_lo + t, c);
      fast_line(it, x + dx, y - dy_hi + t, x, y + dy_lo + t, c);
    }
  }
}

void render_bezel_alert_border(Rgb565Surface &it, int cx, int cy, UiColor ring_c) {
#if LATTER_ROUND_DISPLAY
  for (int r = SCREEN_MIN_R - 10; r <= SCREEN_MIN_R - 7; r++) {
    fast_circle(it, cx, cy, r, ring_c);
  }
#else
  (void)cx;
  (void)cy;
  const int pad = (LATTER_CORNER_R >= 64) ? 5 : 3;
  const int thick = 5;
  const int cr_out = std::max(8, LATTER_CORNER_R - pad);
  stroke_round_rect_aa(it, pad, pad, SCREEN_W - 2 * pad, SCREEN_H - 2 * pad,
                       static_cast<float>(cr_out), ring_c, ring_c, thick);
#endif
}

void render_home_indicator_bar(Rgb565Surface &it, int cx, int y_pos, UiColor bar_col) {
  const int half_w = std::min(SCREEN_W / 4, std::max(32, dp_px(54)));
  const int bar_h = std::max(5, dp_px(5));
  const int cap_r = bar_h / 2;
  const float cap = 0.5f * static_cast<float>(bar_h);
  fill_round_rect_aa(it, cx - half_w, y_pos - cap_r + 1, 2 * half_w + 1, bar_h, cap, kChromeShadow);
  fill_round_rect_aa(it, cx - half_w, y_pos - cap_r, 2 * half_w + 1, bar_h, cap, bar_col);
}

void render_back_button(Rgb565Surface &it, int cx, UiFontView font,
                        int y_pos, const char *label, UiColor text_col) {
  const auto ly = layout();
  const int back_lbl_y = (y_pos > 0) ? std::clamp(y_pos, 0, ly.h - 1) : ly.back_y;
  if (label == nullptr) return;
  if (std::strcmp(label, "Home") == 0) {
    render_home_indicator_bar(it, cx, ly.home_bar_y);
    return;
  }
  fast_print(it, cx + 1, back_lbl_y + 1, font, kChromeShadow, UiTextAlign::CENTER, label);
  fast_print(it, cx, back_lbl_y, font, text_col, UiTextAlign::CENTER, label);
  const int hit_y0 = std::clamp(back_lbl_y - dp_px(22), 0, ly.h - 1);
  const int hit_h = std::max(1, ly.h - hit_y0);
  const int max_span = std::max(ly.min_hit_px(), ly.safe_span(back_lbl_y, 8));
  const int hit_w = std::min(max_span, std::max(dp_px(220), ly.min_hit_px() * 2));
  const int hit_pad = std::max(0, (ly.min_hit_px() - hit_h + 1) / 2);
  frame_hits().add_rect(cx - hit_w / 2, hit_y0, hit_w, hit_h,
                        WidgetId::BACK_BUTTON, kHitTap, 0, hit_pad);
}

void render_offline_pill(Rgb565Surface &it, int cx, uint32_t now_ms,
                         UiFontView font, UiColor text_c,
                         bool ha_connected, uint32_t ha_disconnect_ms) {
  const bool ap_active = runtime_state().nav.wifi_ap_active;
  if (font == nullptr || (!ap_active && !offline_pill_due(ha_connected, ha_disconnect_ms, now_ms))) {
    return;
  }
  const char *const label = ap_active ? "Wi-Fi Setup" : "Offline";
  int text_w = 0, x_off = 0, base = 0, text_h = 0;
  font->measure(label, &text_w, &x_off, &base, &text_h);
  const int em = (text_h * 2048 + 1200) / 2400;
  const int glyph_h = (em * 3 + 2) / 4;
  const auto ly = layout();
  const int pad_y = std::max(2, ly.mm_to_px(0.2f));
  const int pad_x = ly.mm_to_px(1.4f);
  const int pill_h = glyph_h + 2 * pad_y;
  const int pill_w = text_w + 2 * pad_x;
  const int r = pill_h / 2;
  const int x0 = cx - pill_w / 2;
#if LATTER_ROUND_DISPLAY
  const int margin = ly.mm_to_px(0.6f);
  const int y0 = (SCREEN_MIN_R - chord_half_span_int(SCREEN_MIN_R, pill_w / 2 + margin)) + margin;
  const bool round_top = true;
#else
  const int y0 = 0;
  const bool round_top = false;
#endif
  const float rad = 0.5f * static_cast<float>(pill_h);
  const int sy0 = round_top ? y0 : (y0 - r);
  const int sh = round_top ? pill_h : (pill_h + r);
  GlassBackdrop bd{};
  UiColor eff_tint{}, rim_col{};
  int a_top = 0, a_bot = 0, rim_top = 0, rim_bot = 0;
  resolve_styled_glass(x0, sy0, pill_w, sh, kChromeGlassTint, kChromeCardBorder,
                       GlassVariant::Clear, text_c, -1, false,
                       bd, eff_tint, rim_col, a_top, a_bot, rim_top, rim_bot);
  fill_round_rect_glass(it, x0 - 1, sy0 - 1, pill_w + 2, sh + 2, rad + 1.0f, rim_col, rim_top, rim_bot, 1);
  fill_round_rect_glass(it, x0, sy0, pill_w, sh, rad, eff_tint, a_top, a_bot);
  const int text_top = y0 + pad_y - (base - glyph_h);
  fast_print(it, cx + 1, text_top + 1, font, kChromeShadow, UiTextAlign::TOP_CENTER, label);
  fast_print(it, cx, text_top, font, text_c, UiTextAlign::TOP_CENTER, label);
  if (ap_active) {
    const int hit_w = std::max(pill_w, ly.min_hit_px());
    const int hit_h = std::max(pill_h, ly.min_hit_px());
    frame_hits().add_rect(cx - hit_w / 2, std::max(0, y0), hit_w, hit_h,
                          WidgetId::WIFI_AP_OPEN_BTN, kHitTap);
  }
}

namespace ui {

// ==============================================================================
// 2. Semantic Chrome Surface Tokens
// ==============================================================================
UiColor chrome_card_bg_on() { return kChromeCardBgOn; }
UiColor chrome_card_bg_off() { return kChromeCardBgOff; }
UiColor chrome_card_brd_on() { return kChromeCardBrdOn; }
UiColor chrome_card_brd_off() { return kChromeCardBrdOff; }
UiColor chrome_danger_bg() { return kChromeDangerBg; }
UiColor chrome_key_bg() { return kChromeKeyBg; }
UiColor chrome_key_brd() { return kChromeKeyBrd; }
UiColor chrome_wheel_inner_ring() { return kChromeWheelInnerRing; }
UiColor chrome_wheel_outer_ring() { return kChromeWheelOuterRing; }

}  // namespace ui

namespace ui {

namespace {

PinPadModalState g_pin_pad{};

float color_wheel_scale(const ColorWheelGeom &geom) noexcept {
  if (geom.max_r_px > 0) {
    const float fit_s = static_cast<float>(geom.max_r_px) / std::max(1.0f, static_cast<float>(geom.outer_r_466));
    return std::max(0.42f, std::min(dp_f(1.35f), fit_s));
  }
  const auto ly = layout();
  const int top_lim = ly.sub_hdr_y + dp_px(14);
  const int bot_lim = ly.back_y - dp_px(26);
  const int max_h = std::max(44, std::min(geom.cy - top_lim, bot_lim - geom.cy) - dp_px(6));
  const int max_w = std::max(44, ly.safe_span(geom.cy, dp_px(14)) / 2 - dp_px(6));
  const int max_r = std::min(max_h, max_w);
  const float fit_s = static_cast<float>(max_r) / std::max(1.0f, static_cast<float>(geom.outer_r_466));
  return std::max(0.45f, std::min(dp_f(1.0f), fit_s));
}

void draw_slider_thumb_disc(Rgb565Surface &it, int track_x0, int track_w, int cy,
                            int bar_h, float cl_f, UiColor dot_col, int thumb_r_override = 0) {
  const int thumb_r = (thumb_r_override > 0)
                          ? thumb_r_override
                          : std::clamp(bar_h / 2 + dp_px(4), 9, 18);
  const int thumb_min_x = track_x0 + thumb_r;
  const int thumb_max_x = std::max(thumb_min_x, track_x0 + track_w - thumb_r);
  const int thumb_x =
      thumb_min_x + static_cast<int>(std::lround(cl_f * static_cast<float>(thumb_max_x - thumb_min_x)));
  fast_filled_circle_aa(it, thumb_x + 1, cy + 1, thumb_r + 1, kChromeShadow);
  fast_filled_circle_aa(it, thumb_x, cy, thumb_r + 1, kChromeSliderThumbRing);
  fast_filled_circle_aa(it, thumb_x, cy, thumb_r - 1, kChromeSliderThumb);
  fast_filled_circle_aa(it, thumb_x, cy, std::max(3, thumb_r - 4), dot_col);
}

void print_wrapped_up_to_2_lines(Rgb565Surface &it, int x, int cy, int max_w,
                                 const char *text, UiFontView font, UiColor col,
                                 UiTextAlign align, int half_step, bool allow_wrap = true) {
  std::string lines[2];
  const int n = allow_wrap ? wrap_text_lines(std::string(text), max_w, font, lines, 2) : 1;
  if (n <= 1) {
    shadow_print_fit(it, x, cy, font, col, align, text, max_w);
  } else {
    shadow_print(it, x, cy - half_step, font, col, align, lines[0].c_str());
    shadow_print(it, x, cy + half_step, font, col, align, lines[1].c_str());
  }
}

}  // namespace

// ==============================================================================
// 1. Functional Action Pills, Toggles, Sliders, Lists, Grids & Keypads (D-070)
// ==============================================================================
int context_switcher_row(Rgb565Surface &it, int cx, int cy, int max_span,
                         std::string_view leading_mdi,
                         const std::string &label,
                         UiFontView font, int font_em_px,
                         UiColor text_col, UiColor caret_col,
                         std::string_view mdi_fallback,
                         std::string_view trailing_mdi) {
  const int ic_sz = inline_icon_px(font_em_px);
  const int ic_gap = dp_px(5);
  const bool is_chevron = (trailing_mdi == "mdi:chevron-down");
  const int caret_sz = is_chevron ? std::max(14, (ic_sz * 8 + 5) / 10)
                                  : std::max(14, (ic_sz * 9 + 5) / 10);
  const int caret_vis_w = is_chevron ? std::max(8, (caret_sz + 1) / 2) : caret_sz;
  const int caret_gap = dp_px(5);
  const int max_lbl_w = std::max(40, max_span - ic_sz - ic_gap - caret_gap - caret_vis_w);
  const std::string fit_lbl = fit_text_to_width_font(label, max_lbl_w, font);
  int tw = 0, xo = 0, bl = 0, th = 0;
  if (font != nullptr) font->measure(fit_lbl.c_str(), &tw, &xo, &bl, &th);
  const int vis_w = ic_sz + ic_gap + tw + caret_gap + caret_vis_w;
  const int sx0 = cx - vis_w / 2;
  render_mdi_icon(it, leading_mdi, sx0 + ic_sz / 2, cy, ic_sz, text_col, true, mdi_fallback);
  shadow_print(it, sx0 + ic_sz + ic_gap, cy, font, text_col, UiTextAlign::CENTER_LEFT, fit_lbl.c_str());
  const int caret_cx = sx0 + ic_sz + ic_gap + tw + caret_gap + caret_vis_w / 2;
  render_mdi_icon(it, trailing_mdi, caret_cx, cy + (is_chevron ? dp_px(1) : 0), caret_sz, caret_col, true);
  return vis_w;
}

void toggle_switch(Rgb565Surface &it, int cx_sw, int cy_sw, bool is_on, UiColor active_col) {
  const int sw_h = std::max(18, dp_px(22));
  const int sw_w = (sw_h * 40 + 11) / 22;
  const int x0 = cx_sw - sw_w / 2;
  const int y0 = cy_sw - sw_h / 2;
  const float rad = 0.5f * static_cast<float>(sw_h);

  GlassBackdrop bd{};
  UiColor eff_tint{}, rim_col{};
  int a_top = 0, a_bot = 0, rim_top = 0, rim_bot = 0;
  resolve_styled_glass(x0, y0, sw_w, sw_h,
                       is_on ? active_col : kChromeGlassTint,
                       is_on ? active_col : kChromeTrackBorder,
                       GlassVariant::Clear, kChromeGlassSheen, -1, false,
                       bd, eff_tint, rim_col, a_top, a_bot, rim_top, rim_bot);

  fill_round_rect_glass_rimmed(it, x0, y0, sw_w, sw_h, rad,
                               rim_col, is_on ? std::min(256, rim_top + 24) : rim_top, rim_bot,
                               eff_tint, a_top, a_bot, std::max(0.5f, rad - 1.0f));
  const int thumb_r = std::max(5, sw_h / 2 - 3);
  const int thumb_cx = is_on ? (cx_sw + sw_w / 2 - thumb_r - 3) : (cx_sw - sw_w / 2 + thumb_r + 3);
  fast_filled_circle_aa(it, thumb_cx + 1, cy_sw + 1, thumb_r, kChromeShadow);
  fast_filled_circle_aa(it, thumb_cx, cy_sw, thumb_r, is_on ? kChromeGlassSheen : kChromeHomePill);
}

void mini_transport(Rgb565Surface &it, int cx, int cy, int dx,
                    int play_r, int side_r,
                    bool is_playing, bool is_speech_skip,
                    UiColor theme_primary, UiColor col_white,
                    bool register_hits) {
  const UiColor play_bg = mix_color_q8(kChromeGlassTint, theme_primary, 70);
  render_glass_circle(it, cx, cy, play_r, play_bg, theme_primary);
  render_glass_circle(it, cx - dx, cy, side_r, chrome_card_bg_off(), chrome_card_brd_on());
  render_glass_circle(it, cx + dx, cy, side_r, chrome_card_bg_off(), chrome_card_brd_on());

  const int play_px = std::max(24, (play_r * 105) / 100);
  const int side_px = std::max(18, side_r);
  const char *prev_mdi = is_speech_skip ? "mdi:rewind-10" : "mdi:skip-previous";
  const char *next_mdi = is_speech_skip ? "mdi:fast-forward-30" : "mdi:skip-next";
  render_mdi_icon(it, is_playing ? "mdi:pause" : "mdi:play",
                  cx + (is_playing ? 0 : dp_px(2)), cy, play_px, col_white, true);
  render_mdi_icon(it, prev_mdi, cx - dx, cy, side_px, col_white, true, "mdi:skip-previous");
  render_mdi_icon(it, next_mdi, cx + dx, cy, side_px, col_white, true, "mdi:skip-next");

  if (register_hits) {
    const int min_r = (layout().min_hit_px() + 1) / 2;
    const int side_pad = std::max(0, min_r - side_r);
    const int play_pad = std::max(0, min_r - play_r);
    frame_hits().add_circle(cx - dx, cy, side_r, WidgetId::MUSIC_PREV_BTN,
                            kHitTap | kHitCircle | kHitRapid, -1, side_pad, -1, WidgetPart::Decrement);
    frame_hits().add_circle(cx, cy, play_r, WidgetId::MUSIC_PLAY_PAUSE,
                            kHitTap | kHitCircle, 0, play_pad, -1, WidgetPart::Primary);
    frame_hits().add_circle(cx + dx, cy, side_r, WidgetId::MUSIC_NEXT_BTN,
                            kHitTap | kHitCircle | kHitRapid, 1, side_pad, -1, WidgetPart::Increment);
  }
}

void inline_slider(Rgb565Surface &it, int track_x0, int track_w, int cy,
                   int bar_h, int hit_y0, int hit_h,
                   float frac, UiColor fill_col,
                   uint16_t widget_id, int16_t param, int hit_pad,
                   int thumb_r_override) {
  const int eff_w = std::max(32, track_w);
  const int eff_bh = std::max(6, bar_h);
  const int bar_y0 = cy - eff_bh / 2;
  const float bar_r = 0.5f * static_cast<float>(eff_bh);
  const float cl_f = std::clamp(frac, 0.0f, 1.0f);

  if (clip_intersects_y(hit_y0, hit_y0 + hit_h)) {
    fill_round_rect_aa(it, track_x0, bar_y0, eff_w, eff_bh, bar_r, kChromeLightRailTrack);
    stroke_round_rect_aa(it, track_x0, bar_y0, eff_w, eff_bh, bar_r,
                         chrome_card_brd_off(), kChromeLightRailTrack, 1);
    const int fill_w = static_cast<int>(std::lround(cl_f * static_cast<float>(eff_w)));
    if (fill_w >= eff_bh) {
      fill_round_rect_aa(it, track_x0, bar_y0, fill_w, eff_bh, bar_r, fill_col);
    } else if (fill_w > 2) {
      fill_round_rect_aa(it, track_x0, bar_y0, std::min(eff_w, eff_bh), eff_bh, bar_r, fill_col);
    }
    draw_slider_thumb_disc(it, track_x0, eff_w, cy, eff_bh, cl_f, fill_col, thumb_r_override);
  }

  if (widget_id != WidgetId::NONE) {
    frame_hits().add_rect(track_x0, hit_y0, eff_w, hit_h, widget_id,
                          kHitTap | kHitHorizSlider | kHitRapid,
                          param, hit_pad, -1, WidgetPart::Slider);
  }
}

void stepper_pair(Rgb565Surface &it, int left_cx, int right_cx, int cy, int r,
                  UiColor bg_c, UiColor brd_c,
                  UiColor left_icon_c, UiColor right_icon_c,
                  const char *left_mdi, const char *right_mdi,
                  uint16_t widget_id, bool left_enabled, bool right_enabled,
                  int hit_pad) {
  const int eff_r = std::max(10, r);
  const int ic_px = std::max(12, 2 * dock_icon_r(eff_r));
  const int min_r = (layout().min_hit_px() + 1) / 2;
  const int req_pad = std::max(0, min_r - eff_r);
  const int pad = (hit_pad >= 0) ? std::max(hit_pad, req_pad) : std::max(dp_px(6), req_pad);

  render_glass_circle(it, left_cx, cy, eff_r, bg_c, left_enabled ? brd_c : chrome_card_brd_off());
  if (left_mdi != nullptr && left_mdi[0] != '\0') {
    render_mdi_icon(it, left_mdi, left_cx, cy, ic_px,
                    left_enabled ? left_icon_c : kChromePipInactive, left_enabled, "mdi:chevron-right");
  }
  if (left_enabled && widget_id != WidgetId::NONE) {
    frame_hits().add_circle(left_cx, cy, eff_r, widget_id,
                            kHitTap | kHitCircle | kHitRapid,
                            -1, pad, -1, WidgetPart::Decrement);
  }

  render_glass_circle(it, right_cx, cy, eff_r, bg_c, right_enabled ? brd_c : chrome_card_brd_off());
  if (right_mdi != nullptr && right_mdi[0] != '\0') {
    render_mdi_icon(it, right_mdi, right_cx, cy, ic_px,
                    right_enabled ? right_icon_c : kChromePipInactive, right_enabled, "mdi:chevron-right");
  }
  if (right_enabled && widget_id != WidgetId::NONE) {
    frame_hits().add_circle(right_cx, cy, eff_r, widget_id,
                            kHitTap | kHitCircle | kHitRapid,
                            1, pad, -1, WidgetPart::Increment);
  }
}

void action_pill(Rgb565Surface &it, int x0, int w, int y_mid, int h,
                 UiColor border_c, UiColor bg_c,
                 const char *label, UiColor text_c, UiFontView font,
                 uint16_t widget_id, uint8_t flags, int16_t param,
                 int hit_h_min, const char *leading_mdi,
                 int8_t slot_idx, WidgetPart part) {
  const int eff_w = std::max(24, w);
  const int eff_h = std::max(24, h);
  const int r = std::min(eff_h / 2, eff_w / 2);
  const int y0 = y_mid - eff_h / 2;
  const int cx = x0 + eff_w / 2;

  if (clip_intersects_y(y0, y0 + eff_h - 1)) {
    GlassBackdrop bd{};
    UiColor eff_tint{}, rim_col{};
    int a_top = 0, a_bot = 0, rim_top = 0, rim_bot = 0;
    resolve_action_pill_glass(x0, y0, eff_w, eff_h, bg_c, border_c,
                              GlassVariant::Clear, text_c,
                              bd, eff_tint, rim_col, a_top, a_bot, rim_top, rim_bot);
    fill_round_rect_glass_rimmed(it, x0, y0, eff_w, eff_h, static_cast<float>(r),
                                 rim_col, rim_top, rim_bot, eff_tint, a_top, a_bot,
                                 std::max(0.5f, static_cast<float>(r) - 1.0f));

    const bool has_lbl = (label != nullptr && label[0] != '\0' && font != nullptr);
    const bool has_mdi = (leading_mdi != nullptr && leading_mdi[0] != '\0');
    if (has_mdi && has_lbl) {
      const int icon_px = std::min(inline_icon_px(kAutoFonts.small), std::max(14, eff_h - dp_px(10)));
      const int icon_gap = dp_px(5);
      const int max_txt_w = std::max(24, eff_w - icon_px - icon_gap - dp_px(18));
      const std::string fit = fit_text_to_width_font(std::string(label), max_txt_w, font);
      int tw = 0, x_off = 0, base = 0, th = 0;
      font->measure(fit.c_str(), &tw, &x_off, &base, &th);
      const int total_w = icon_px + icon_gap + tw;
      const int start_x = cx - total_w / 2;
      render_mdi_icon(it, leading_mdi, start_x + icon_px / 2, y_mid, icon_px, text_c, true);
      shadow_print(it, start_x + icon_px + icon_gap, y_mid, font, text_c, UiTextAlign::CENTER_LEFT, fit.c_str());
    } else if (has_mdi) {
      const int icon_px = std::min(inline_icon_px(kAutoFonts.small), std::max(14, eff_h - dp_px(10)));
      render_mdi_icon(it, leading_mdi, cx, y_mid, icon_px, text_c, true);
    } else if (has_lbl) {
      const int max_txt_w = std::max(24, eff_w - dp_px(14));
      shadow_print_fit(it, cx, y_mid, font, text_c, UiTextAlign::CENTER, label, max_txt_w);
    }
  }

  if (widget_id != WidgetId::NONE) {
    const int min_h = (hit_h_min >= 0) ? hit_h_min : layout().min_hit_px();
    const int hit_h = std::max(eff_h, min_h);
    const int hit_w = std::max(eff_w, std::min(min_h, eff_w + dp_px(12)));
    frame_hits().add_centered_rect(cx, y_mid, hit_w, hit_h, widget_id, flags, param, 0, slot_idx, part);
  }
}

void action_pill_centered(Rgb565Surface &it, int cx, int w, int y_mid, int h,
                          UiColor border_c, UiColor bg_c,
                          const char *label, UiColor text_c, UiFontView font,
                          uint16_t widget_id, uint8_t flags, int16_t param,
                          int hit_h_min, const char *leading_mdi,
                          int8_t slot_idx, WidgetPart part) {
  action_pill(it, cx - w / 2, w, y_mid, h, border_c, bg_c, label, text_c, font,
              widget_id, flags, param, hit_h_min, leading_mdi, slot_idx, part);
}

int action_pill_fit_w(const char *label, UiFontView font, int max_w, bool has_leading_mdi) {
  const int eff_max = std::max(24, max_w);
  const int base_w = action_pill_std_w(kUiScaleMilli);
  int want_w = base_w;
  if (label != nullptr && label[0] != '\0' && font != nullptr) {
    int tw = 0, x_off = 0, base = 0, th = 0;
    font->measure(label, &tw, &x_off, &base, &th);
    const int need_w = tw + dp_px(has_leading_mdi ? 58 : 28);
    if (need_w > want_w) want_w = need_w;
  }
  return std::min(eff_max, std::max(std::min(eff_max, 64), want_w));
}

UiFontView pick_fitting_font(const char *text, int max_w,
                             UiFontView preferred, UiFontView fallback1,
                             UiFontView fallback2) {
  const UiFontView chain[3] = {preferred, fallback1, fallback2};
  UiFontView last_valid = nullptr;
  UiFontView last_supported = nullptr;
  const bool has_text = (text != nullptr && text[0] != '\0');
  for (int i = 0; i < 3; ++i) {
    if (chain[i] != nullptr) {
      last_valid = chain[i];
      if (!has_text || font_supports_all_glyphs(chain[i], text)) {
        last_supported = chain[i];
      }
    }
  }
  if (last_valid == nullptr) return nullptr;
  if (!has_text || max_w <= 0) {
    for (int i = 0; i < 3; ++i) {
      if (chain[i] != nullptr && (!has_text || font_supports_all_glyphs(chain[i], text))) {
        return chain[i];
      }
    }
    return (preferred != nullptr) ? preferred : last_valid;
  }
  for (int i = 0; i < 3; ++i) {
    UiFontView f = chain[i];
    if (f == nullptr) continue;
    if (!font_supports_all_glyphs(f, text)) continue;
    int tw = 0, xo = 0, bl = 0, th = 0;
    f->measure(text, &tw, &xo, &bl, &th);
    const int eff_w = std::max(tw, xo + tw);
    if (eff_w <= max_w) return f;
  }
  return (last_supported != nullptr) ? last_supported : last_valid;
}

void action_pill_row(Rgb565Surface &it, int cy, int h,
                     int max_row_w, int max_btn_w, int gap,
                     const ActionPillSpec *items, int count,
                     UiFontView font, int inset) {
  if (items == nullptr || count <= 0) return;
  const auto ly = layout();
  const int n = std::min(count, 6);
  const int eff_h = std::max(24, h);
  const int hit_h = std::max(eff_h, ly.min_hit_px());
  const int safe_w = ly.band_safe_span(cy, eff_h, inset);
  const int col_cap = dp_px(460);
  const int desk_cap = (max_row_w > col_cap && SCREEN_W > col_cap) ? col_cap : max_row_w;
  const int avail_w = std::min(desk_cap, safe_w);
  int eff_gap = (gap > 2) ? gap : 4;
  int bw = (avail_w - (n - 1) * eff_gap) / n;
  if (bw < 48 && n > 1) {
    eff_gap = 4;
    bw = (avail_w - (n - 1) * eff_gap) / n;
  }
  bw = std::max(40, bw);
  if (max_btn_w > 0 && bw > max_btn_w) bw = max_btn_w;
  const int x0 = ly.cx - (n * bw + (n - 1) * eff_gap) / 2;
  for (int i = 0; i < n; ++i) {
    action_pill(it, x0 + i * (bw + eff_gap), bw, cy, eff_h,
                items[i].border_c, items[i].bg_c, items[i].label, items[i].text_c, font,
                items[i].widget_id, kHitTap, items[i].param,
                hit_h, items[i].leading_mdi, static_cast<int8_t>(i));
  }
}

void pill_deck(Rgb565Surface &it, int content_top, int deck_top, int content_bot,
               const PillDeckItem *items, int count,
               UiFontView font_pref, UiFontView font_fallback,
               UiColor theme_primary, UiColor col_white, UiColor col_red,
               uint16_t widget_id, bool register_hits) {
  if (items == nullptr || count <= 0) return;
  const auto &ly = layout();
  const int n = std::min(count, 6);
  const int cx = ly.cx;
  const int min_hit = ly.min_hit_px();
  const int gap = std::max(6, dp_px(8));
  const int col_cap = dp_px(460);
  const int avail_h = std::max(140, content_bot - content_top);
  const int est_safe = ly.band_safe_span(content_bot - avail_h / 4, std::max(38, dp_px(46)), 14);
  const bool two_rows = (n > 4) || (n == 4 && ((est_safe - 3 * gap) / 4) < std::min(min_hit, 72));
  const int deck_h = std::max(40, content_bot - deck_top);

  struct PillSlot {
    int cx;
    int cy;
    int w;
    int h;
    int hit_w;
    int hit_h;
  };
  PillSlot geoms[6]{};
  int gn = 0;
  if (two_rows && n >= 4) {
    const int row_stride = deck_h / 2;
    const int pill_h = std::clamp(row_stride - 5, 30, dp_px(46));
    const int hit_h = std::max(pill_h, std::min(min_hit, row_stride));
    const int top_cnt = (n + 1) / 2;
    const int row_cnts[2] = {top_cnt, n - top_cnt};
    for (int r = 0; r < 2; ++r) {
      const int rc = row_cnts[r];
      if (rc <= 0) continue;
      const int row_cy = deck_top + r * row_stride + row_stride / 2;
      const int safe_w = ly.band_safe_span(row_cy, pill_h, 14);
      const int row_w = std::min({col_cap, dp_px(340), safe_w});
      const int pill_w = std::max(44, (row_w - (rc - 1) * gap) / rc);
      const int total_w = rc * pill_w + (rc - 1) * gap;
      const int x_left = cx - total_w / 2;
      const int hit_w = (rc == 1 && pill_w < min_hit) ? min_hit : pill_w;
      for (int c = 0; c < rc; ++c) {
        geoms[gn++] = PillSlot{x_left + c * (pill_w + gap) + pill_w / 2,
                               row_cy, pill_w, pill_h, hit_w, hit_h};
      }
    }
  } else {
    const int row_cy = deck_top + deck_h / 2;
    const int pill_h = std::clamp(deck_h - 8, 36, action_pill_std_h(kUiScaleMilli));
    const int hit_h = std::max(pill_h, std::min(min_hit, deck_h));
    const int safe_w = ly.band_safe_span(row_cy, pill_h, 12);
    if (n == 1) {
      const int pill_w = std::max(64, std::min(action_pill_std_w(kUiScaleMilli), safe_w));
      const int hit_w = std::max(pill_w, std::min(min_hit, safe_w));
      geoms[gn++] = PillSlot{cx, row_cy, pill_w, pill_h, hit_w, hit_h};
    } else {
      const int row_w = std::min({col_cap, dp_px(344), safe_w});
      const int pill_w = std::max(44, (row_w - (n - 1) * gap) / n);
      const int total_w = n * pill_w + (n - 1) * gap;
      const int x_left = cx - total_w / 2;
      for (int i = 0; i < n; ++i) {
        geoms[gn++] = PillSlot{x_left + i * (pill_w + gap) + pill_w / 2,
                               row_cy, pill_w, pill_h, pill_w, hit_h};
      }
    }
  }

  for (int i = 0; i < gn; ++i) {
    const auto &it_spec = items[i];
    const auto &gm = geoms[i];
    const UiColor brd = it_spec.danger ? col_red
                                       : (it_spec.active ? theme_primary : chrome_card_brd_on());
    const UiColor bg = it_spec.danger ? chrome_danger_bg()
                                      : (it_spec.active ? chrome_card_bg_on() : chrome_card_bg_off());
    const UiFontView f = pick_fitting_font(
        it_spec.label, std::max(24, gm.w - dp_px(14)), font_pref, font_fallback);
    action_pill_centered(it, gm.cx, gm.w, gm.cy, gm.h, brd, bg,
                         it_spec.label, col_white, f, WidgetId::NONE,
                         kHitTap, 0, -1, it_spec.leading_mdi);
    if (register_hits && widget_id != WidgetId::NONE) {
      frame_hits().add_centered_rect(gm.cx, gm.cy, std::max(gm.hit_w, gm.w), std::max(gm.hit_h, gm.h),
                                     widget_id, kHitTap, it_spec.code, 0,
                                     static_cast<int8_t>(i), WidgetPart::Primary);
    }
  }
}

void segmented_toggle(Rgb565Surface &it, int cx, int cy, int total_w, int h,
                      const char *left_label, const char *right_label, bool right_active,
                      UiFontView font,
                      UiColor theme_primary, UiColor col_white, UiColor col_slate,
                      uint16_t left_wid, uint16_t right_wid,
                      bool row_hit_tier) {
  const auto ly = layout();
  const int eff_total = std::max(120, std::min(ly.max_content_w(), total_w));
  const int eff_h = std::max(32, h);
  const int gap = std::max(6, dp_px(8));
  const int seg_w = std::max(52, (eff_total - gap) / 2);
  const int left_x0 = cx - (gap / 2) - seg_w;
  const int right_x0 = cx + (gap - gap / 2);
  const int left_cx = left_x0 + seg_w / 2;
  const int right_cx = right_x0 + seg_w / 2;
  const int y0 = cy - eff_h / 2;
  const int pill_r = eff_h / 2;

  // Two distinct side-by-side frosted glass pills with an explicit center gap (D-110).
  if (clip_intersects_y(y0, y0 + eff_h - 1)) {
    const int max_txt_w = std::max(24, seg_w - dp_px(12));
    render_card_box(it, left_x0, y0, seg_w, eff_h,
                    !right_active ? chrome_card_bg_on() : chrome_card_bg_off(),
                    !right_active ? theme_primary : chrome_card_brd_off(),
                    pill_r, GlassVariant::Clear, col_white);
    render_card_box(it, right_x0, y0, seg_w, eff_h,
                    right_active ? chrome_card_bg_on() : chrome_card_bg_off(),
                    right_active ? theme_primary : chrome_card_brd_off(),
                    pill_r, GlassVariant::Clear, col_white);
    if (left_label != nullptr && left_label[0] != '\0' && font != nullptr) {
      shadow_print_fit(it, left_cx, cy, font, !right_active ? col_white : col_slate, UiTextAlign::CENTER,
                       left_label, max_txt_w);
    }
    if (right_label != nullptr && right_label[0] != '\0' && font != nullptr) {
      shadow_print_fit(it, right_cx, cy, font, right_active ? col_white : col_slate, UiTextAlign::CENTER,
                       right_label, max_txt_w);
    }
  }

  const int hit_h = row_hit_tier
      ? std::max(eff_h, std::min(ly.min_row_hit_px(), ly.slot5_h))
      : (ly.is_round
             ? std::max(eff_h, std::min(ly.min_hit_px(), std::max(ly.slot5_h, eff_h + dp_px(10))))
             : std::max(eff_h, ly.min_hit_px()));
  if (left_wid != WidgetId::NONE) {
    frame_hits().add_rect(left_x0, cy - hit_h / 2, seg_w, hit_h, left_wid, kHitTap, 0);
  }
  if (right_wid != WidgetId::NONE) {
    frame_hits().add_rect(right_x0, cy - hit_h / 2, seg_w, hit_h, right_wid, kHitTap, 1);
  }
}

void setting_cycle_row(Rgb565Surface &it, int cx, int cy, int w, int h,
                       const char *label, bool enabled, UiFontView font,
                       UiColor col_white, UiColor col_slate, UiColor chevron_col,
                       uint16_t widget_id, uint8_t flags, int16_t param, int8_t slot_idx) {
  const int eff_w = std::max(80, w);
  const int eff_h = std::max(28, h);
  const int x0 = cx - eff_w / 2;
  const int y0 = cy - eff_h / 2;
  const UiColor bg_c = enabled ? chrome_card_bg_on() : chrome_card_bg_off();
  const UiColor brd_c = enabled ? chrome_card_brd_on() : chrome_card_brd_off();
  const UiColor txt_c = enabled ? col_white : col_slate;

  render_card_box(it, x0, y0, eff_w, eff_h, bg_c, brd_c, kRadiusCardPx(), GlassVariant::Clear, txt_c);

  const int chv_inset = dp_px(16);
  const int max_txt_w = std::max(40, eff_w - (enabled ? (2 * chv_inset + dp_px(24)) : dp_px(20)));
  if (label != nullptr && label[0] != '\0' && font != nullptr) {
    shadow_print_fit(it, cx, cy, font, txt_c, UiTextAlign::CENTER, label, max_txt_w);
  }

  if (enabled) {
    const int chv_r = std::max(5, dp_px(7));
    const int chv_px = std::max(12, 2 * chv_r);
    render_mdi_icon(it, "mdi:chevron-left", x0 + chv_inset, cy, chv_px, chevron_col, true, "mdi:chevron-right");
    render_mdi_icon(it, "mdi:chevron-right", x0 + eff_w - chv_inset, cy, chv_px, chevron_col, true, "mdi:chevron-right");
    if (widget_id != WidgetId::NONE) {
      const int row_pad = std::clamp((layout().min_row_hit_px() - eff_h + 1) / 2, 0, std::max(0, dp_px(6)));
      frame_hits().add_centered_rect(cx, cy, eff_w, eff_h, widget_id, flags, param, row_pad, slot_idx);
    }
  }
}

void slider_card_row(Rgb565Surface &it, int cx, int cy, int w, int h,
                     const char *label, int pct, int min_pct, int max_pct, bool enabled,
                     UiColor fill_c, UiColor brd_c, UiFontView font, UiColor text_c,
                     uint16_t widget_id, int16_t param, int8_t slot_idx) {
  const int eff_w = std::max(80, w);
  const int eff_h = std::max(28, h);
  const int x0 = cx - eff_w / 2;
  const int y0 = cy - eff_h / 2;
  const int card_r = kRadiusCardPx();
  const UiColor bg_c = enabled ? chrome_card_bg_on() : chrome_card_bg_off();
  const UiColor eff_brd = enabled ? brd_c : chrome_card_brd_off();

  render_card_box(it, x0, y0, eff_w, eff_h, bg_c, eff_brd, card_r, GlassVariant::Clear, text_c);

  if (enabled && max_pct > min_pct) {
    const int inner_x0 = x0 + 2;
    const int inner_y0 = y0 + 2;
    const int inner_w = eff_w - 4;
    const int inner_h = eff_h - 4;
    const float inner_r = static_cast<float>(std::max(2, card_r - 2));
    const int cl_pct = std::clamp(pct, min_pct, max_pct);
    const float frac = static_cast<float>(cl_pct - min_pct) / static_cast<float>(max_pct - min_pct);
    const int min_fill_w = std::min(inner_w, static_cast<int>(inner_r * 2.0f));
    const int fill_w = std::clamp(
        static_cast<int>(std::lround(frac * static_cast<float>(inner_w))),
        (cl_pct > min_pct) ? min_fill_w : 0, inner_w);
    if (fill_w > 0) {
      fill_round_rect_glass(it, inner_x0, inner_y0, fill_w, inner_h, inner_r, fill_c, 96, 68);
    }
    const int knob_w = std::max(4, dp_px(4));
    const int knob_h = std::max(12, inner_h - dp_px(12));
    const int knob_x = std::clamp(inner_x0 + fill_w - knob_w - dp_px(3),
                                  inner_x0 + dp_px(3),
                                  inner_x0 + inner_w - knob_w - dp_px(3));
    fill_round_rect_aa(it, knob_x, cy - knob_h / 2, knob_w, knob_h,
                       static_cast<float>(knob_w) * 0.5f, kChromeSliderThumb);
    if (widget_id != WidgetId::NONE) {
      const int sl_pad = std::clamp(dp_px(6), 4, 8);
      frame_hits().add_centered_rect(cx, cy, eff_w, eff_h, widget_id,
                                     kHitTap | kHitHorizSlider | kHitRapid, param, sl_pad,
                                     slot_idx, WidgetPart::Slider);
    }
  }

  if (label != nullptr && label[0] != '\0' && font != nullptr) {
    shadow_print_fit(it, cx, cy, font, text_c, UiTextAlign::CENTER, label, std::max(40, eff_w - dp_px(20)));
  }
}

void light_slider_bar(Rgb565Surface &it, int cx, int cy, int w, int hit_h,
                      float frac, bool is_kelvin, int min_kelvin, int max_kelvin,
                      UiColor fill_col, const char *left_mdi, const char *right_text,
                      UiFontView font, UiColor text_col,
                      uint16_t widget_id, int16_t param) {
  const auto ly = layout();
  const int eff_w = std::max(120, w);
  const int eff_hit_h = std::max(hit_h, ly.min_hit_px());
  const int x0 = cx - eff_w / 2;
  const int ic_px = inline_icon_px(kAutoFonts.small);
  const int left_ic_w = (left_mdi != nullptr && left_mdi[0] != '\0') ? (ic_px + dp_px(2)) : 0;
  int right_txt_w = 0;
  if (right_text != nullptr && right_text[0] != '\0' && font != nullptr) {
    right_txt_w = dp_px(is_kelvin ? 54 : 42);
  }
  const int track_x0 = x0 + left_ic_w + (left_ic_w > 0 ? dp_px(4) : 0);
  const int track_x1 = (x0 + eff_w) - right_txt_w - (right_txt_w > 0 ? dp_px(6) : 0);
  const int track_w = std::max(64, track_x1 - track_x0);
  const int bar_h = std::clamp(dp_px(14), 10, 22);
  const int bar_y0 = cy - bar_h / 2;
  const float bar_r = 0.5f * static_cast<float>(bar_h);
  const float cl_f = std::clamp(frac, 0.0f, 1.0f);

  if (!is_kelvin) {
    if (clip_intersects_y(cy - eff_hit_h / 2, cy + eff_hit_h / 2)) {
      if (left_ic_w > 0) {
        render_mdi_icon(it, left_mdi, x0 + left_ic_w / 2, cy, ic_px, text_col, true);
      }
      if (right_txt_w > 0) {
        shadow_print(it, x0 + eff_w, cy, font, text_col, UiTextAlign::CENTER_RIGHT, right_text);
      }
    }
    inline_slider(it, track_x0, track_w, cy, bar_h, cy - eff_hit_h / 2, eff_hit_h,
                  cl_f, fill_col, widget_id, param);
    return;
  }

  if (clip_intersects_y(cy - eff_hit_h / 2, cy + eff_hit_h / 2)) {
    if (left_ic_w > 0) {
      render_mdi_icon(it, left_mdi, x0 + left_ic_w / 2, cy, ic_px, text_col, true);
    }

    // Smooth per-column 3-stop Planckian gradient clipped to rounded capsule.
    const int lo_k = std::clamp(min_kelvin > 0 ? min_kelvin : kLightKelvinMin, 1500, 9000);
    const int hi_k = std::max(lo_k + 200, std::clamp(max_kelvin > 0 ? max_kelvin : kLightKelvinMax, 1800, 10000));
    const int cap_r = bar_h / 2;
    const float r_f = static_cast<float>(cap_r);
    const float r2 = r_f * r_f;
    for (int dx = 0; dx < track_w; ++dx) {
      const float t = (track_w > 1) ? (static_cast<float>(dx) / static_cast<float>(track_w - 1)) : 0.5f;
      const int cur_k = lo_k + static_cast<int>(std::lround(t * static_cast<float>(hi_k - lo_k)));
      const UiColor col = kelvin_to_planckian_color(cur_k);
      int col_y0 = bar_y0;
      int col_h = bar_h;
      if (dx < cap_r) {
        const float cdx = r_f - (static_cast<float>(dx) + 0.5f);
        const float dy = std::sqrt(std::max(0.0f, r2 - cdx * cdx));
        const int half_h = std::max(1, static_cast<int>(std::lround(dy)));
        col_y0 = cy - half_h;
        col_h = 2 * half_h + 1;
      } else if (dx >= track_w - cap_r) {
        const float cdx = (static_cast<float>(dx) + 0.5f) - static_cast<float>(track_w - cap_r);
        const float dy = std::sqrt(std::max(0.0f, r2 - cdx * cdx));
        const int half_h = std::max(1, static_cast<int>(std::lround(dy)));
        col_y0 = cy - half_h;
        col_h = 2 * half_h + 1;
      }
      fast_vline(it, track_x0 + dx, col_y0, col_h, col);
    }
    stroke_round_rect_aa(it, track_x0, bar_y0, track_w, bar_h, bar_r, chrome_card_brd_on(), kChromeGlassTint, 1);

    const UiColor inner_dot = kelvin_to_planckian_color(
        lo_k + static_cast<int>(std::lround(cl_f * static_cast<float>(std::max(200, hi_k - lo_k)))));
    draw_slider_thumb_disc(it, track_x0, track_w, cy, bar_h, cl_f, inner_dot);

    if (right_txt_w > 0) {
      shadow_print(it, x0 + eff_w, cy, font, text_col, UiTextAlign::CENTER_RIGHT, right_text);
    }
  }

  if (widget_id != WidgetId::NONE) {
    frame_hits().add_rect(track_x0, cy - eff_hit_h / 2, track_w, eff_hit_h,
                          widget_id, kHitTap | kHitHorizSlider | kHitRapid,
                          param, 0, -1, WidgetPart::Slider);
  }
}

void color_swatch_strip(Rgb565Surface &it, int cx, int cy, int max_w,
                        const UiColor *colors, int count, int active_idx,
                        uint16_t widget_id) {
  if (colors == nullptr || count <= 0) return;
  const auto ly = layout();
  const int n = std::min(count, 4);
  const int min_hit = ly.min_hit_px();
  const int min_r = std::max(13, dp_px(16));
  const int max_r = std::max(min_r, std::min(dp_px(22), (max_w / std::max(1, n) - dp_px(8)) / 2));
  const int r = std::clamp(dp_px(18), min_r, max_r);
  const int target_stride = std::max(dp_px(64), min_hit + 2);
  const int stride = (n > 1) ? std::max(2 * r + dp_px(10), std::min(target_stride, (max_w - 2 * r) / (n - 1))) : 0;
  const int start_x = cx - ((n - 1) * stride) / 2;
  const int hit_pad = std::max(0, (min_hit - 2 * r + 1) / 2);
  const int max_safe_pad = (n > 1) ? std::max(0, (stride - 2 * r - 2) / 2) : hit_pad;
  const int eff_pad = std::min(hit_pad, max_safe_pad);

  for (int i = 0; i < n; ++i) {
    const int sx = start_x + i * stride;
    const bool act = (i == active_idx);
    if (clip_intersects_y(cy - r - 4, cy + r + 4)) {
      fast_filled_circle_aa(it, sx + 1, cy + 1, r + 1, kChromeShadow);
      fast_filled_circle_aa(it, sx, cy, r, colors[i]);
      fast_circle_aa(it, sx, cy, static_cast<float>(r),
                     act ? kChromeGlassSheen : chrome_card_brd_on(), act ? 2.5f : 1.5f);
      if (act) {
        fast_circle_aa(it, sx, cy, static_cast<float>(r + 3), kChromeSliderThumbRing, 1.5f);
      }
    }
    if (widget_id != WidgetId::NONE) {
      frame_hits().add_circle(sx, cy, r, widget_id,
                              kHitTap | kHitCircle, static_cast<int16_t>(i), eff_pad,
                              static_cast<int8_t>(i), WidgetPart::Primary);
    }
  }
}

void list_row(Rgb565Surface &it, int cx, int cy, int w, int h,
              const char *label, const char *sub_label,
              UiColor bg_c, UiColor brd_c,
              UiColor text_c, UiColor sub_c, UiFontView font,
              uint16_t widget_id, uint8_t flags, int16_t param,
              const char *leading_mdi, const char *right_badge,
              UiColor right_badge_c, int8_t slot_idx,
              const ListRowSplitSpec *split) {
  const int eff_w = std::max(80, w);
  const int eff_h = std::max(28, h);
  const int x0 = cx - eff_w / 2;
  const int y0 = cy - eff_h / 2;

  if (widget_id == WidgetId::NONE) {
    if (label != nullptr && label[0] != '\0' && font != nullptr) {
      shadow_print_fit(it, cx, cy, font, text_c, UiTextAlign::CENTER, label, std::max(40, eff_w - dp_px(16)));
    }
    return;
  }

  render_card_box(it, x0, y0, eff_w, eff_h, bg_c, brd_c, kRadiusCardPx(), GlassVariant::Clear, text_c);

  const bool has_split_act =
      (split != nullptr && split->action_mdi != nullptr && split->action_mdi[0] != '\0');
  const int split_vis_w = has_split_act ? std::clamp(dp_px(44), 34, eff_w / 3) : 0;
  const int split_hit_w = has_split_act
                              ? std::clamp(std::max(split_vis_w, layout().min_hit_px()), split_vis_w, eff_w / 2)
                              : 0;
  const bool split_active_ok = (split_hit_w > 0 && eff_w > split_hit_w + 24);

  const bool has_mdi = (leading_mdi != nullptr && leading_mdi[0] != '\0');
  const bool has_sub = (sub_label != nullptr && sub_label[0] != '\0');
  const bool has_badge = (right_badge != nullptr && right_badge[0] != '\0');
  int pad_l = dp_px(14);
  int pad_r = dp_px(14);

  if (split_active_ok) {
    const int div_h = std::max(14, eff_h - dp_px(16));
    const int act_ic = std::clamp(dp_px(20), 15, 28);
    const char *fb = (split->action_fallback != nullptr && split->action_fallback[0] != '\0')
                         ? split->action_fallback
                         : "mdi:play";
    if (split->leading) {
      fast_vline(it, x0 + split_vis_w, cy - div_h / 2, div_h, chrome_card_brd_off());
      render_mdi_icon(it, split->action_mdi, x0 + split_vis_w / 2, cy, act_ic, split->action_c, true, fb);
      pad_l = split_vis_w + dp_px(12);
    } else {
      fast_vline(it, x0 + eff_w - split_vis_w, cy - div_h / 2, div_h, chrome_card_brd_off());
      render_mdi_icon(it, split->action_mdi, x0 + eff_w - split_vis_w / 2, cy, act_ic, split->action_c, true, fb);
      pad_r = split_vis_w + dp_px(12);
    }
  }

  if (has_mdi) {
    const int icon_px = std::min(inline_icon_px(kAutoFonts.small), std::max(16, eff_h - dp_px(12)));
    render_mdi_icon(it, leading_mdi, x0 + pad_l + icon_px / 2, cy, icon_px, text_c, true);
    pad_l += icon_px + dp_px(10);
  }
  if (split != nullptr && split->active_dot && (!split_active_ok || split->leading)) {
    const int dot_r = std::clamp(dp_px(4), 3, 5);
    const int dot_cx = x0 + eff_w - pad_r - dot_r;
    fast_filled_circle_aa(it, dot_cx + 1, cy + 1, dot_r, kChromeShadow);
    fast_filled_circle_aa(it, dot_cx, cy, dot_r, split->active_dot_c);
    pad_r += 2 * dot_r + dp_px(8);
  } else if (has_badge && font != nullptr) {
    int bw = 0, bx_off = 0, bbase = 0, bh = 0;
    font->measure(right_badge, &bw, &bx_off, &bbase, &bh);
    shadow_print(it, x0 + eff_w - pad_r, cy, font, right_badge_c, UiTextAlign::CENTER_RIGHT, right_badge);
    pad_r += bw + dp_px(10);
  }

  if (label != nullptr && label[0] != '\0' && font != nullptr) {
    const int max_txt_w = std::max(36, eff_w - pad_l - pad_r);
    int tw = 0, x_off = 0, base = 0, th = 0;
    font->measure("Ag", &tw, &x_off, &base, &th);
    const int line_h = std::max(12, th);
    if (has_sub) {
      const int half_step = std::min(eff_h / 4, std::max(dp_px(10), (line_h + 2) / 2));
      const std::string fit1 = fit_text_to_width_font(std::string(label), max_txt_w, font);
      const std::string fit2 = fit_text_to_width_font(std::string(sub_label), max_txt_w, font);
      shadow_print(it, x0 + pad_l, cy - half_step, font, text_c, UiTextAlign::CENTER_LEFT, fit1.c_str());
      shadow_print(it, x0 + pad_l, cy + half_step, font, sub_c, UiTextAlign::CENTER_LEFT, fit2.c_str());
    } else if (has_mdi || has_badge || split != nullptr) {
      print_wrapped_up_to_2_lines(
          it, x0 + pad_l, cy, max_txt_w, label, font, text_c,
          UiTextAlign::CENTER_LEFT, (line_h + 2) / 2,
          split != nullptr && eff_h >= 2 * line_h + 10);
    } else {
      shadow_print_fit(it, cx, cy, font, text_c, UiTextAlign::CENTER, label, max_txt_w);
    }
  }

  const int default_pad = std::clamp((layout().min_row_hit_px() - eff_h + 1) / 2, 0, std::max(0, dp_px(6)));
  const int row_pad = (split != nullptr && split->row_hit_pad >= 0) ? split->row_hit_pad : default_pad;
  if (split_active_ok) {
    if (split->leading) {
      frame_hits().add_rect(x0, y0, split_hit_w, eff_h, widget_id, flags, param,
                            row_pad, slot_idx, WidgetPart::Medallion);
      frame_hits().add_rect(x0 + split_hit_w, y0, eff_w - split_hit_w, eff_h, widget_id, flags, param,
                            row_pad, slot_idx, WidgetPart::Primary);
    } else {
      frame_hits().add_rect(x0, y0, eff_w - split_hit_w, eff_h, widget_id, flags, param,
                            row_pad, slot_idx, WidgetPart::Primary);
      frame_hits().add_rect(x0 + eff_w - split_hit_w, y0, split_hit_w, eff_h, widget_id, flags, param,
                            row_pad, slot_idx, WidgetPart::Action0);
    }
  } else {
    frame_hits().add_centered_rect(cx, cy, eff_w, eff_h, widget_id, flags, param,
                                   row_pad, slot_idx, WidgetPart::Primary);
  }
}

void grid_tile(Rgb565Surface &it, int cx, int cy, int w, int h,
               const char *label, bool active, bool disabled,
               UiColor accent_c, UiColor text_c, UiFontView font,
               TileDrawIconFn draw_icon_fn, void *user_ctx,
               uint16_t widget_id, int16_t param,
               bool inverted_badge, bool has_accent,
               uint8_t col_span, uint8_t row_span,
               int8_t entity_state, UiFontView hero_font,
               const char *subtitle, bool enable_long_press,
               int8_t slot_idx) {
  const int eff_w = std::max(48, w);
  const int eff_h = std::max(48, h);
  const int x0 = cx - eff_w / 2;
  const int y0 = cy - eff_h / 2;
  const UiColor bg_c = active ? chrome_card_bg_on() : chrome_card_bg_off();
  const UiColor brd_c = disabled
                            ? chrome_card_brd_off()
                            : ((active || has_accent) ? accent_c : chrome_card_brd_on());

  render_card_box(it, x0, y0, eff_w, eff_h, bg_c, brd_c, kRadiusCardPx(), GlassVariant::Clear, text_c);

  const bool is_hero = (col_span >= 2U && row_span >= 2U);
  const bool is_wide = !is_hero && ((col_span >= 2U && row_span == 1U) || (eff_w * 10 >= eff_h * 16));
  const bool is_tall = !is_hero && !is_wide && ((col_span == 1U && row_span >= 2U) || (eff_h * 10 >= eff_w * 14));
  const bool has_custom_sub = (subtitle != nullptr && subtitle[0] != '\0');
  const char *state_caption =
      has_custom_sub
          ? subtitle
          : ((entity_state == 1)
                 ? "On"
                 : ((entity_state == 0) ? "Off" : ((entity_state == 2) ? "Unavailable" : nullptr)));
  const UiColor state_caption_c = disabled ? kPalGray : (active ? accent_c : kPalSlate);
  const bool has_label = (label != nullptr && label[0] != '\0' && font != nullptr);

  auto draw_glyph_badge = [&](int ix, int iy, int icon_r, int max_disc_r) {
    if (inverted_badge) {
      const int clamped_max = std::max(icon_r, max_disc_r);
      const int disc_r = std::clamp(icon_r + dp_px(4), icon_r, clamped_max);
      const UiColor disc_c = disabled ? text_c : (has_accent ? accent_c : text_c);
      fast_filled_circle_aa(it, ix, iy, disc_r, disc_c);
      if (draw_icon_fn != nullptr) {
        const int inset_r = std::max(7, std::max(14, (icon_r * 16) / 10) / 2);
        draw_icon_fn(it, ix, iy, inset_r, inverted_badge_glyph_color(disc_c), false, user_ctx);
      }
    } else if (draw_icon_fn != nullptr) {
      const UiColor icon_c = disabled ? text_c : ((active || has_accent) ? accent_c : text_c);
      draw_icon_fn(it, ix, iy, icon_r, icon_c, true, user_ctx);
    }
  };

  auto measure_line_h = [](UiFontView f) -> int {
    if (f == nullptr) return 14;
    int tw = 0, x_off = 0, base = 0, th = 0;
    f->measure("Ag", &tw, &x_off, &base, &th);
    return std::max(12, th);
  };

  if (is_hero) {
    // Hero (2x2+): oversized icon + medium/bold title (falling back to font_small) + centered subtitle/state
    const int icon_r = std::clamp(std::min(eff_w, eff_h) / 5, std::max(16, dp_px(20)), dp_px(42));
    const int icon_cy = y0 + (eff_h * 34) / 100;
    const int max_disc_r = std::min((icon_cy - y0) - std::max(4, dp_px(6)), eff_w / 2 - dp_px(10));
    draw_glyph_badge(cx, icon_cy, icon_r, max_disc_r);

    const int lbl_max_w = std::max(40, eff_w - dp_px(24));
    const int lbl_cy = (state_caption != nullptr) ? (y0 + (eff_h * 66) / 100) : (y0 + (eff_h * 72) / 100);
    if (has_label) {
      bool use_hero_font = false;
      if (hero_font != nullptr) {
        int tw = 0, x_off = 0, base = 0, th = 0;
        const std::string clean = sanitize_utf8_for_font(std::string(label), hero_font);
        hero_font->measure(clean.c_str(), &tw, &x_off, &base, &th);
        use_hero_font = (tw <= lbl_max_w);
      }
      if (use_hero_font && hero_font != nullptr) {
        shadow_print_fit(it, cx, lbl_cy, hero_font, text_c, UiTextAlign::CENTER, label, lbl_max_w);
      } else {
        print_wrapped_up_to_2_lines(it, cx, lbl_cy, lbl_max_w, label, font, text_c,
                                    UiTextAlign::CENTER, (measure_line_h(font) + 4) / 2);
      }
    }
    if (state_caption != nullptr && font != nullptr) {
      const int sub_y = y0 + (eff_h * 84) / 100;
      shadow_print_fit(it, cx, sub_y, font, state_caption_c, UiTextAlign::CENTER, state_caption, lbl_max_w);
    }
  } else if (is_wide) {
    // Wide (2x1+): left-anchored icon + left-aligned label (+ live subtitle when present) + right-edge state dot
    const int pad_x = std::max(12, dp_px(14));
    const int icon_r = std::clamp(std::min(card_icon_r(eff_h), (eff_h * 26) / 100), 10, dp_px(26));
    const int disc_extra = inverted_badge ? dp_px(4) : 0;
    const int icon_cx = x0 + pad_x + icon_r + disc_extra;
    const int max_disc_r = std::min((eff_h / 2) - std::max(4, dp_px(5)), icon_r + disc_extra);
    draw_glyph_badge(icon_cx, cy, icon_r, max_disc_r);

    int right_limit = x0 + eff_w - pad_x;
    if (entity_state == 0 || entity_state == 1) {
      const int dot_r = std::max(3, dp_px(4));
      const int dot_cx = right_limit - dot_r;
      const UiColor dot_c = active ? accent_c : kChromePipInactive;
      fast_filled_circle_aa(it, dot_cx + 1, cy + 1, dot_r, kChromeShadow);
      fast_filled_circle_aa(it, dot_cx, cy, dot_r, dot_c);
      right_limit = dot_cx - dot_r - std::max(8, dp_px(10));
    }

    const int txt_x0 = icon_cx + icon_r + disc_extra + std::max(10, dp_px(12));
    const int max_txt_w = std::max(36, right_limit - txt_x0);
    const int line_h = measure_line_h(font);
    if (has_custom_sub && font != nullptr) {
      if (eff_h >= 2 * line_h + 12) {
        const int half_step = std::min(eff_h / 4, (line_h + 4) / 2);
        if (has_label) {
          shadow_print_fit(it, txt_x0, cy - half_step, font, text_c, UiTextAlign::CENTER_LEFT, label, max_txt_w);
        }
        shadow_print_fit(it, txt_x0, cy + half_step, font, state_caption_c, UiTextAlign::CENTER_LEFT,
                         subtitle, max_txt_w);
      } else {
        const int sub_max_w = std::max(24, max_txt_w / 2);
        const std::string fit_s = fit_text_to_width_font(std::string(subtitle), sub_max_w, font);
        int sw = 0, sxo = 0, sbl = 0, sh = 0;
        font->measure(fit_s.c_str(), &sw, &sxo, &sbl, &sh);
        shadow_print(it, right_limit, cy, font, state_caption_c, UiTextAlign::CENTER_RIGHT, fit_s.c_str());
        if (has_label) {
          const int lbl_w = std::max(24, max_txt_w - sw - dp_px(8));
          shadow_print_fit(it, txt_x0, cy, font, text_c, UiTextAlign::CENTER_LEFT, label, lbl_w);
        }
      }
    } else if (has_label) {
      print_wrapped_up_to_2_lines(it, txt_x0, cy, max_txt_w, label, font, text_c,
                                  UiTextAlign::CENTER_LEFT, (line_h + 4) / 2,
                                  eff_h >= 2 * line_h + 22);
    }
  } else if (is_tall) {
    // Tall (1x2+): larger upper icon + wrapped 2-line label + optional live subtitle or On/Off/Unavailable caption
    const int icon_r = std::clamp(std::min(eff_w / 4, eff_h / 6), 14, dp_px(34));
    const int icon_cy = y0 + (eff_h * 30) / 100;
    const int max_disc_r = std::min((icon_cy - y0) - std::max(4, dp_px(5)), eff_w / 2 - dp_px(8));
    draw_glyph_badge(cx, icon_cy, icon_r, max_disc_r);

    const int lbl_max_w = std::max(36, eff_w - dp_px(16));
    const int lbl_cy = (state_caption != nullptr) ? (y0 + (eff_h * 64) / 100) : (y0 + (eff_h * 70) / 100);
    if (has_label) {
      print_wrapped_up_to_2_lines(it, cx, lbl_cy, lbl_max_w, label, font, text_c,
                                  UiTextAlign::CENTER, (measure_line_h(font) + 4) / 2);
    }
    if (state_caption != nullptr && font != nullptr) {
      const int sub_y = y0 + (eff_h * 84) / 100;
      shadow_print_fit(it, cx, sub_y, font, state_caption_c, UiTextAlign::CENTER, state_caption, lbl_max_w);
    }
  } else {
    // 1x1 standard tile: centered icon above centered 1-2 line font_small label (or label + optional subtitle)
    const int line_h = measure_line_h(font);
    const int lbl_max_w = std::max(32, eff_w - dp_px(14));
    const bool show_sub = (has_custom_sub && font != nullptr &&
                           eff_h >= 2 * line_h + dp_px(22));
    if (show_sub) {
      const int icon_r = std::min(card_icon_r(eff_h), std::max(8, (eff_h * 17) / 100));
      const int icon_cy = y0 + (eff_h * 25) / 100;
      const int lbl_y = y0 + (eff_h * 59) / 100;
      const int sub_y = y0 + (eff_h * 83) / 100;
      const int max_top = (icon_cy - y0) - std::max(3, dp_px(4));
      const int max_bot = (lbl_y - icon_cy) - std::max(8, line_h / 2 + dp_px(2));
      const int max_disc_r = std::min({max_top, max_bot, eff_w / 2 - dp_px(6)});
      draw_glyph_badge(cx, icon_cy, icon_r, max_disc_r);
      if (has_label) {
        shadow_print_fit(it, cx, lbl_y, font, text_c, UiTextAlign::CENTER, label, lbl_max_w);
      }
      shadow_print_fit(it, cx, sub_y, font, state_caption_c, UiTextAlign::CENTER, subtitle, lbl_max_w);
    } else {
      const int icon_r = std::min(card_icon_r(eff_h), std::max(10, eff_h / 4));
      std::string lines[2];
      int line_cnt = 0;
      if (has_label) {
        const bool allow_two_lines = (eff_h >= 2 * line_h + 2 * icon_r + 24);
        line_cnt = allow_two_lines ? wrap_text_lines(std::string(label), lbl_max_w, font, lines, 2) : 1;
        if (line_cnt <= 1) {
          lines[0] = fit_text_to_width_font(std::string(label), lbl_max_w, font);
          line_cnt = 1;
        }
      }
      const int icon_cy = (line_cnt >= 2) ? (y0 + (eff_h * 33) / 100) : (cy - eff_h / 6);
      const int lbl_y = (line_cnt >= 2) ? (y0 + (eff_h * 74) / 100) : (cy + (eff_h * 27) / 100);
      const int max_top = (icon_cy - y0) - std::max(3, dp_px(4));
      const int max_bot = (lbl_y - icon_cy) - std::max(11, eff_h / 7);
      const int max_disc_r = std::min({max_top, max_bot, eff_w / 2 - dp_px(6)});
      draw_glyph_badge(cx, icon_cy, icon_r, max_disc_r);

      if (line_cnt == 1) {
        shadow_print(it, cx, lbl_y, font, text_c, UiTextAlign::CENTER, lines[0].c_str());
      } else if (line_cnt >= 2) {
        const int half_step = (line_h + 3) / 2;
        shadow_print(it, cx, lbl_y - half_step, font, text_c, UiTextAlign::CENTER, lines[0].c_str());
        shadow_print(it, cx, lbl_y + half_step, font, text_c, UiTextAlign::CENTER, lines[1].c_str());
      }
    }
  }

  if (widget_id != WidgetId::NONE && !disabled) {
    const uint8_t hit_flags =
        enable_long_press ? static_cast<uint8_t>(kHitTap | kHitLongPress) : kHitTap;
    frame_hits().add_centered_rect(cx, cy, eff_w, eff_h, widget_id, hit_flags, param,
                                   0, slot_idx, WidgetPart::Primary);
  }
}

void icon_circle_button(Rgb565Surface &it, int cx, int cy, int r,
                        UiColor bg_c, UiColor brd_c, UiColor icon_c,
                        TileDrawIconFn draw_icon_fn, void *user_ctx,
                        uint16_t widget_id, uint8_t flags, int16_t param, int hit_pad,
                        int8_t slot_idx, WidgetPart part) {
  const int eff_r = std::max(10, r);
  render_glass_circle(it, cx, cy, eff_r, bg_c, brd_c);
  if (draw_icon_fn != nullptr) {
    draw_icon_fn(it, cx, cy, dock_icon_r(eff_r), icon_c, true, user_ctx);
  }
  if (widget_id != WidgetId::NONE) {
    const int min_r = (layout().min_hit_px() + 1) / 2;
    const int req_pad = std::max(0, min_r - eff_r);
    const int pad = (hit_pad >= 0) ? std::max(hit_pad, req_pad) : std::max(dp_px(6), req_pad);
    frame_hits().add_circle(cx, cy, eff_r, widget_id, flags, param, pad, slot_idx, part);
  }
}

void keypad_button(Rgb565Surface &it, int cx, int cy, int w, int h,
                   const char *label, UiColor bg_c, UiColor brd_c,
                   UiColor text_c, UiFontView font,
                   uint16_t widget_id, int16_t param,
                   int8_t slot_idx, uint8_t extra_flags) {
  const int eff_w = std::max(24, w);
  const int eff_h = std::max(24, h);
  render_card_box(it, cx - eff_w / 2, cy - eff_h / 2, eff_w, eff_h,
                  bg_c, brd_c, kRadiusKeyPx(), GlassVariant::Clear, text_c);
  if (label != nullptr && label[0] != '\0' && font != nullptr) {
    shadow_print(it, cx, cy, font, text_c, UiTextAlign::CENTER, label);
  }
  if (widget_id != WidgetId::NONE) {
    const int min_px = layout().min_hit_px();
    const int req_pad = std::max(0, (std::max(min_px - eff_w, min_px - eff_h) + 1) / 2);
    frame_hits().add_centered_rect(cx, cy, eff_w, eff_h, widget_id,
                                   static_cast<uint8_t>(kHitTap | extra_flags),
                                   param, req_pad, slot_idx, WidgetPart::Primary);
  }
}

// ==============================================================================
// 2. Toggle Rows, Steppers, Color Wheel, Confirmation & PIN Pad Modals
// ==============================================================================
void toggle_card_row(Rgb565Surface &it, int cx, int y_mid, int w, int h,
                     const char *label, bool is_on, UiFontView font,
                     UiColor active_col, UiColor text_on, UiColor text_off,
                     uint16_t widget_id, int16_t param, int8_t slot_idx) {
  const int eff_w = std::min(SCREEN_W - 16, std::max(80, w));
  const int eff_h = std::max(28, h);
  const UiColor bg_c = is_on ? chrome_card_bg_on() : chrome_card_bg_off();
  const UiColor brd_c = is_on ? active_col : chrome_card_brd_off();
  const UiColor fg = is_on ? text_on : text_off;
  render_card_box(it, cx - eff_w / 2, y_mid - eff_h / 2, eff_w, eff_h,
                  bg_c, brd_c, kRadiusCardPx(), GlassVariant::Clear, fg);

  const int text_x = cx - eff_w / 2 + dp_px(14);
  const int sw_h = std::max(18, dp_px(22));
  const int sw_w = (sw_h * 40 + 11) / 22;
  const int sw_cx = cx + eff_w / 2 - (sw_w / 2 + dp_px(10));
  const int max_lbl_px = std::max(60, (sw_cx - sw_w / 2 - dp_px(8)) - text_x);
  const std::string fit_lbl = fit_text_to_width_font(
      label != nullptr ? std::string(label) : std::string(), max_lbl_px, font);
  shadow_print(it, text_x, y_mid, font, fg, UiTextAlign::CENTER_LEFT, fit_lbl.c_str());
  toggle_switch(it, sw_cx, y_mid, is_on, active_col);

  if (widget_id != WidgetId::NONE) {
    const int row_pad = std::clamp((layout().min_row_hit_px() - eff_h + 1) / 2, 0, std::max(0, dp_px(6)));
    frame_hits().add_centered_rect(cx, y_mid, eff_w, eff_h, widget_id, kHitTap, param, row_pad, slot_idx);
  }
}

void stepper_row(Rgb565Surface &it, int cx, int y_top, int h,
                 const char *const labels[4], UiFontView font,
                 UiColor col_text, uint16_t widget_id) {
  const auto ly = layout();
  const int eff_h = std::max(28, h);
  const int y_mid = y_top + eff_h / 2;
  const int avail_w = std::min(ly.max_content_w(340), ly.band_safe_span(y_mid, eff_h, dp_px(14)));
  const int gap = std::max(8, dp_px(12));
  const int btn_w = std::clamp((avail_w - 3 * gap) / 4, 46, dp_px(76));
  const int step = btn_w + gap;
  const int rad = kRadiusKeyPx();
  const UiColor bg_c = chrome_card_bg_on();
  const UiColor brd_c = chrome_card_brd_on();
  for (int i = 0; i < 4; i++) {
    const int bx = cx + static_cast<int>((static_cast<float>(i) - 1.5f) * static_cast<float>(step));
    render_card_box(it, bx - btn_w / 2, y_top, btn_w, eff_h, bg_c, brd_c, rad,
                    GlassVariant::Clear, col_text);
    if (labels[i] != nullptr && labels[i][0] != '\0' && font != nullptr) {
      shadow_print(it, bx, y_mid, font, col_text, UiTextAlign::CENTER, labels[i]);
    }
    if (widget_id != WidgetId::NONE) {
      frame_hits().add_centered_rect(
          bx, y_mid, btn_w, eff_h, widget_id,
          kHitTap | kHitRapid, static_cast<int16_t>(i), 0,
          static_cast<int8_t>(i), WidgetPart::Primary);
    }
  }
}

bool hsv_wheel_pick(int tx, int ty, const ColorWheelGeom &geom,
                    float &out_hue_deg, float &out_sat) {
  const float ws = color_wheel_scale(geom);
  const float dx = static_cast<float>(tx - geom.cx);
  const float dy = static_cast<float>(ty - geom.cy);
  const float dist_466 = std::sqrt(dx * dx + dy * dy) / ws;
  const float min_r = static_cast<float>(geom.inner_r_466) - 2.0f;
  const float max_r = static_cast<float>(geom.outer_r_466) + 12.0f;
  if (dist_466 < min_r || dist_466 > max_r) return false;

  float hue = std::atan2(dy, dx) * (180.0f / PI_F);
  if (hue < 0.0f) hue += 360.0f;
  const float span = std::max(1.0f, static_cast<float>(geom.outer_r_466 - geom.inner_r_466));
  const float norm = (dist_466 - static_cast<float>(geom.inner_r_466)) / span;
  out_hue_deg = hue;
  out_sat = std::clamp(0.05f + norm * 0.95f, 0.05f, 1.0f);
  return true;
}

namespace {
struct ColorWheelCache {
  uint16_t *rgb{nullptr};
  uint8_t *alpha{nullptr};
  int r_in{-1};
  int r_out{-1};
  int endian{-1};
  int side{0};
};

ColorWheelCache &color_wheel_cache() {
  static ColorWheelCache s_cache{};
  return s_cache;
}

void color_wheel_cache_drop() noexcept {
  auto &c = color_wheel_cache();
  if (c.rgb != nullptr) {
    ui_psram_free(c.rgb);
    c.rgb = nullptr;
  }
  if (c.alpha != nullptr) {
    ui_psram_free(c.alpha);
    c.alpha = nullptr;
  }
  c.r_in = -1;
  c.r_out = -1;
  c.endian = -1;
  c.side = 0;
}

bool color_wheel_cache_ensure(int r_in, int r_out) noexcept {
  static const bool s_wheel_evictor_reg = register_psram_cache_evictor(&color_wheel_cache_drop, true);
  (void)s_wheel_evictor_reg;
  auto &c = color_wheel_cache();
  const int endian = active_frame_endian_mode();
  const int half = r_out + 1;
  const int side = 2 * half + 1;
  if (side <= 2 || r_out <= r_in) return false;
  if (c.rgb != nullptr && c.alpha != nullptr &&
      c.r_in == r_in && c.r_out == r_out && c.endian == endian && c.side == side) {
    return true;
  }
  color_wheel_cache_drop();
  const size_t px_count = static_cast<size_t>(side) * static_cast<size_t>(side);
  if constexpr (LATTER_PSRAM_MB < 16) {
    if (psram_headroom_below(px_count * 3U + 512U * 1024U, px_count * 2U + 64U * 1024U)) {
      art_canvas_trim_to_one();
    }
  }
  c.rgb = static_cast<uint16_t *>(ui_psram_malloc(px_count * sizeof(uint16_t)));
  c.alpha = static_cast<uint8_t *>(ui_psram_malloc(px_count));
  if (c.rgb == nullptr || c.alpha == nullptr) {
    color_wheel_cache_drop();
    return false;
  }
  std::memset(c.rgb, 0, px_count * sizeof(uint16_t));
  std::memset(c.alpha, 0, px_count);

  const float f_in = static_cast<float>(r_in);
  const float f_out = static_cast<float>(r_out);
  const float inv_span = 1.0f / static_cast<float>(std::max(1, r_out - r_in));
  constexpr float kInvTwoPi = 1.0f / (2.0f * PI_F);
  const int r_in_lo = std::max(0, r_in - 1);
  const int r_out_hi = std::min(half, r_out + 1);
  const int r_in_lo2 = r_in_lo * r_in_lo;
  const int r_out_hi2 = r_out_hi * r_out_hi;

  auto fast_atan2_q1_unit = [&](int dx_i, int dy_i) noexcept -> float {
    if (dy_i == 0) return 0.0f;
    if (dx_i == 0) return 0.25f;
    const int mn = (dx_i < dy_i) ? dx_i : dy_i;
    const int mx = (dx_i < dy_i) ? dy_i : dx_i;
    const float t = static_cast<float>(mn) / static_cast<float>(mx);
    const float t2 = t * t;
    float a_rad = t * (0.9998660f +
                       t2 * (-0.3302995f +
                             t2 * (0.1801410f + t2 * (-0.0851330f + t2 * 0.0208351f))));
    if (dy_i > dx_i) a_rad = 0.5f * PI_F - a_rad;
    return a_rad * kInvTwoPi;
  };

  for (int dy_i = 0; dy_i <= r_out_hi; ++dy_i) {
    const int dy2 = dy_i * dy_i;
    const size_t off_pos = static_cast<size_t>(half + dy_i) * static_cast<size_t>(side);
    const size_t off_neg = static_cast<size_t>(half - dy_i) * static_cast<size_t>(side);
    for (int dx_i = 0; dx_i <= r_out_hi; ++dx_i) {
      const int d2 = dx_i * dx_i + dy2;
      if (d2 == 0 || d2 < r_in_lo2 || d2 > r_out_hi2) continue;
      const float d = std::sqrt(static_cast<float>(d2));
      const float cov = std::min(std::clamp(d - (f_in - 0.5f), 0.0f, 1.0f),
                                 std::clamp((f_out + 0.5f) - d, 0.0f, 1.0f));
      if (cov <= 0.004f) continue;
      const uint8_t a_u8 = static_cast<uint8_t>(std::lround(cov * 255.0f));
      const float sat = std::clamp(0.05f + 0.95f * ((d - f_in) * inv_span), 0.05f, 1.0f);
      const float h_q1 = fast_atan2_q1_unit(dx_i, dy_i);
      auto pack_wheel_px = [a_u8](UiColor col) noexcept -> uint16_t {
        if (a_u8 == 255U) return encode_hw_rgb565(col);
        return static_cast<uint16_t>(((static_cast<uint16_t>(col.r) & 0xF8U) << 8) |
                                     ((static_cast<uint16_t>(col.g) & 0xFCU) << 3) |
                                     (static_cast<uint16_t>(col.b) >> 3));
      };

      c.rgb[off_pos + static_cast<size_t>(half + dx_i)] = pack_wheel_px(hsv_to_rgb(h_q1, sat, 1.0f));
      c.alpha[off_pos + static_cast<size_t>(half + dx_i)] = a_u8;
      if (dx_i > 0) {
        c.rgb[off_pos + static_cast<size_t>(half - dx_i)] = pack_wheel_px(hsv_to_rgb(0.5f - h_q1, sat, 1.0f));
        c.alpha[off_pos + static_cast<size_t>(half - dx_i)] = a_u8;
      }
      if (dy_i > 0) {
        c.rgb[off_neg + static_cast<size_t>(half + dx_i)] = pack_wheel_px(hsv_to_rgb(1.0f - h_q1, sat, 1.0f));
        c.alpha[off_neg + static_cast<size_t>(half + dx_i)] = a_u8;
        if (dx_i > 0) {
          c.rgb[off_neg + static_cast<size_t>(half - dx_i)] = pack_wheel_px(hsv_to_rgb(0.5f + h_q1, sat, 1.0f));
          c.alpha[off_neg + static_cast<size_t>(half - dx_i)] = a_u8;
        }
      }
    }
  }
  c.r_in = r_in;
  c.r_out = r_out;
  c.endian = endian;
  c.side = side;
  return true;
}
}  // namespace

void hsv_color_wheel(Rgb565Surface &it, const ColorWheelGeom &geom,
                     float cur_hue_deg, float cur_sat,
                     UiColor col_bg, UiColor col_white, uint16_t widget_id) {
  const int cx = geom.cx;
  const int cy = geom.cy;
  const float ws = color_wheel_scale(geom);
  const int r_in = static_cast<int>(static_cast<float>(geom.inner_r_466) * ws);
  const int r_out = static_cast<int>(static_cast<float>(geom.outer_r_466) * ws);
  const int r_span = std::max(1, r_out - r_in);
  const int half = r_out + 1;
  const int x0_box = cx - half;
  const int y0_box = cy - half;
  const int cy0 = std::max(0, clip_y0());
  const int cy1 = std::min(SCREEN_H - 1, clip_y1());

  if (color_wheel_cache_ensure(r_in, r_out)) {
    const auto &c = color_wheel_cache();
    uint16_t *const fb = active_frame_buf16();
    const int side = c.side;
    const int y_lo = std::max(0, cy0 - y0_box);
    const int y_hi = std::min(side - 1, cy1 - y0_box);
    const int x_lo = std::max(0, -x0_box);
    const int x_hi = std::min(side - 1, (SCREEN_W - 1) - x0_box);
    for (int sy = y_lo; sy <= y_hi; ++sy) {
      const int dy_scr = y0_box + sy;
      if (!row_in_clip_band(dy_scr)) continue;
      const uint16_t *const rgb_row = c.rgb + static_cast<size_t>(sy) * static_cast<size_t>(side);
      const uint8_t *const alpha_row = c.alpha + static_cast<size_t>(sy) * static_cast<size_t>(side);
      uint16_t *const dst_row =
          (fb != nullptr) ? (fb + static_cast<size_t>(dy_scr) * static_cast<size_t>(SCREEN_W)) : nullptr;
      int sx = x_lo;
      while (sx <= x_hi) {
        const uint8_t a = alpha_row[sx];
        if (a == 0U) {
          ++sx;
          continue;
        }
        if (a == 255U) {
          int run = sx + 1;
          while (run <= x_hi && alpha_row[run] == 255U) ++run;
          const int len = run - sx;
          if (dst_row != nullptr) {
            std::memcpy(dst_row + x0_box + sx, rgb_row + sx, static_cast<size_t>(len) * sizeof(uint16_t));
          } else {
            blit_rgb565_scanline(it, x0_box + sx, dy_scr, len, rgb_row + sx);
          }
          sx = run;
        } else {
          const uint16_t raw = rgb_row[sx];
          const uint8_t r5 = static_cast<uint8_t>((raw >> 11) & 0x1FU);
          const uint8_t g6 = static_cast<uint8_t>((raw >> 5) & 0x3FU);
          const uint8_t b5 = static_cast<uint8_t>(raw & 0x1FU);
          const UiColor col(static_cast<uint8_t>((r5 << 3) | (r5 >> 2)),
                            static_cast<uint8_t>((g6 << 2) | (g6 >> 4)),
                            static_cast<uint8_t>((b5 << 3) | (b5 >> 2)));
          fast_pixel_blend(it, x0_box + sx, dy_scr, col, a);
          ++sx;
        }
      }
    }
  } else {
    // Transient PSRAM OOM fallback: direct scanline AA annulus without spoke gaps.
    const float f_in = static_cast<float>(r_in);
    const float f_out = static_cast<float>(r_out);
    const float inv_span = 1.0f / static_cast<float>(r_span);
    constexpr float kInvTwoPi = 1.0f / (2.0f * PI_F);
    for (int dy = -half; dy <= half; ++dy) {
      const int py = cy + dy;
      if (py < cy0 || py > cy1) continue;
      const float fdy = static_cast<float>(dy);
      for (int dx = -half; dx <= half; ++dx) {
        const int px = cx + dx;
        if (px < 0 || px >= SCREEN_W) continue;
        const float fdx = static_cast<float>(dx);
        const float d = std::sqrt(fdx * fdx + fdy * fdy);
        const float cov = std::min(std::clamp(d - (f_in - 0.5f), 0.0f, 1.0f),
                                   std::clamp((f_out + 0.5f) - d, 0.0f, 1.0f));
        if (cov <= 0.004f) continue;
        float ang = std::atan2(fdy, fdx);
        if (ang < 0.0f) ang += 2.0f * PI_F;
        const float sat = std::clamp(0.05f + 0.95f * ((d - f_in) * inv_span), 0.05f, 1.0f);
        fast_pixel_blend(it, px, py, hsv_to_rgb(ang * kInvTwoPi, sat, 1.0f),
                         static_cast<uint8_t>(std::lround(cov * 255.0f)));
      }
    }
  }

  const UiColor cur_rgb = hsv_to_rgb(cur_hue_deg / 360.0f, cur_sat, 1.0f);
  fast_filled_circle_aa(it, cx, cy, std::max(8, r_in - static_cast<int>(10.0f * ws)), cur_rgb);
  fast_circle_aa(it, cx, cy, static_cast<float>(std::max(9, r_in - static_cast<int>(9.0f * ws))),
                 chrome_wheel_inner_ring(), 1.5f);
  fast_circle_aa(it, cx, cy, static_cast<float>(r_out + 2), chrome_wheel_outer_ring(), 1.5f);

  const float sel_rad = cur_hue_deg * (PI_F / 180.0f);
  const float norm_s = std::max(0.0f, std::min(1.0f, (cur_sat - 0.05f) / 0.95f));
  const float sel_r = static_cast<float>(r_in) + norm_s * static_cast<float>(r_span);
  float ss = 0.0f, sc = 1.0f;
  fast_sincos(sel_rad, ss, sc);
  const int sx = cx + static_cast<int>(sel_r * sc);
  const int sy = cy + static_cast<int>(sel_r * ss);
  const int thumb_r = std::max(7, static_cast<int>(9.0f * ws));
  fast_filled_circle_aa(it, sx, sy, thumb_r + 2, col_bg);
  fast_filled_circle_aa(it, sx, sy, thumb_r, col_white);
  fast_filled_circle_aa(it, sx, sy, std::max(3, thumb_r - 3), cur_rgb);

  if (widget_id != WidgetId::NONE) {
    const int hit_r = r_out + std::max(8, static_cast<int>(12.0f * ws));
    frame_hits().add_circle(cx, cy, hit_r, widget_id, kHitTap | kHitCircle);
  }
}

void confirm_modal(Rgb565Surface &it, int cx, const char *title,
                   const char *line1, const char *line2,
                   const char *cancel_lbl, const char *confirm_lbl,
                   UiColor confirm_border, UiColor confirm_bg,
                   UiFontView font_hdr, UiFontView font_body,
                   UiColor col_white, UiColor col_slate,
                   uint16_t cancel_wid, uint16_t confirm_wid) {
  const auto ly = layout();
  render_page_header(it, cx, title, font_hdr);

  const bool has_l1 = (line1 != nullptr && line1[0] != '\0');
  const bool has_l2 = (line2 != nullptr && line2[0] != '\0');
  const ContentBand band = ly.takeover_band(/*has_header=*/true);
  const int btn_h = action_pill_std_h(kUiScaleMilli);
  const int line_h = std::max(dp_px(18), kAutoFonts.small);

  VStackItem items[3]{};
  int n = 0;
  int l1_idx = -1;
  int l2_idx = -1;
  if (has_l1) {
    l1_idx = n;
    items[n++] = {line_h, 0, -1};
  }
  if (has_l2) {
    l2_idx = n;
    items[n++] = {line_h, has_l1 ? dp_px(kGapTightDp) : 0, dp_px(2)};
  }
  const int btn_idx = n;
  items[n++] = {btn_h, (has_l1 || has_l2) ? dp_px(kGapActionDp) : 0, dp_px(kGapRelatedDp)};
  const VStackLayout vs = solve_vstack(band.top, band.bot, items, n, true, kVStackOpticalTopPct);

  if (l1_idx >= 0) {
    const int w1 = std::min(ly.max_content_w(), ly.safe_span(vs.cy[l1_idx], dp_px(18)));
    shadow_print_fit(it, cx, vs.cy[l1_idx], font_body, col_white, UiTextAlign::CENTER, line1, w1);
  }
  if (l2_idx >= 0) {
    const int w2 = std::min(ly.max_content_w(), ly.safe_span(vs.cy[l2_idx], dp_px(18)));
    shadow_print_fit(it, cx, vs.cy[l2_idx], font_body, col_slate, UiTextAlign::CENTER, line2, w2);
  }
  const ActionPillSpec specs[2] = {
      {cancel_lbl, cancel_wid, chrome_card_brd_on(), chrome_card_bg_off(), col_white, 0, nullptr},
      {confirm_lbl, confirm_wid, confirm_border, confirm_bg, col_white, 1, nullptr},
  };
  action_pill_row(it, vs.cy[btn_idx], btn_h, std::min(ly.max_content_w(360), dp_px(348)),
                  action_pill_std_w(kUiScaleMilli), dp_px(12), specs, 2, font_body, dp_px(16));
}

void game_over_sheet(Rgb565Surface &it, int cx, int cy,
                     const char *title, UiColor title_col,
                     const char *score_line, const char *best_line, bool is_new_best,
                     const char *cta_lbl,
                     UiFontView font_hdr, UiFontView font_body,
                     UiColor theme_primary, UiColor col_white,
                     UiColor col_gold, UiColor col_slate, uint16_t cta_wid) {
  const auto ly = layout();
  const int scrim_h = std::min(SCREEN_H - dp_px(64), dp_px(216));
  const int scrim_w = std::min(ly.max_content_w(340), ly.band_safe_span(cy, scrim_h, dp_px(12)));
  const int scrim_top = cy - scrim_h / 2;
  const int scrim_bot = scrim_top + scrim_h;
  fill_round_rect_glass(it, cx - scrim_w / 2, scrim_top, scrim_w, scrim_h,
                        static_cast<float>(kRadiusCardPx()), kChromeShadow, 176, 176);

  const int pill_h = std::min(action_pill_std_h(kUiScaleMilli), std::max(36, scrim_h / 3));
  const int pad_y = dp_px(12);
  const int hdr_h = std::max(dp_px(22), kAutoFonts.date);
  const int body_h = std::max(dp_px(16), kAutoFonts.small);
  const bool has_score = (score_line != nullptr && score_line[0] != '\0');
  const bool has_best = (best_line != nullptr && best_line[0] != '\0');

  VStackItem items[4]{};
  int n = 0;
  items[n++] = {hdr_h, 0, -1};
  int score_idx = -1;
  int best_idx = -1;
  if (has_score) {
    score_idx = n;
    items[n++] = {body_h, dp_px(kGapRelatedDp), dp_px(4)};
  }
  if (has_best) {
    best_idx = n;
    items[n++] = {body_h, dp_px(kGapTightDp), dp_px(2)};
  }
  const int cta_idx = n;
  items[n++] = {pill_h, dp_px(kGapSectionDp), dp_px(kGapTightDp)};
  const VStackLayout vs = solve_vstack(scrim_top + pad_y, scrim_bot - pad_y, items, n, true, kVStackOpticalTopPct);

  shadow_print(it, cx, vs.cy[0], font_hdr, title_col, UiTextAlign::CENTER, title, true);
  if (score_idx >= 0) {
    shadow_print(it, cx, vs.cy[score_idx], font_body, col_white, UiTextAlign::CENTER, score_line);
  }
  if (best_idx >= 0) {
    shadow_print(it, cx, vs.cy[best_idx], font_body, is_new_best ? col_gold : col_slate,
                 UiTextAlign::CENTER, best_line);
  }
  const int pill_w = action_pill_fit_w(cta_lbl, font_body, std::max(64, scrim_w - dp_px(32)));
  action_pill_centered(it, cx, pill_w, vs.cy[cta_idx], pill_h,
                       theme_primary, chrome_card_bg_on(), cta_lbl, col_white, font_body,
                       cta_wid, kHitTap, 0);
}

PinPadModalState &pin_pad_state() { return g_pin_pad; }

void pin_pad_scrub() {
  volatile char *p = g_pin_pad.digits;
  for (size_t i = 0; i < sizeof(g_pin_pad.digits); i++) {
    p[i] = '\0';
  }
  g_pin_pad.len = 0;
  g_pin_pad.open = false;
  g_pin_pad.target = PinPadTargetKind::NONE;
  g_pin_pad.error_msg[0] = '\0';
  g_pin_pad.error_ms = 0;
  g_pin_pad.last_activity_ms = 0;
}

void pin_pad_open(PinPadTargetKind kind, const char *prompt_label, uint32_t now_ms) {
  pin_pad_scrub();
  g_pin_pad.open = true;
  g_pin_pad.target = kind;
  g_pin_pad.last_activity_ms = (now_ms != 0U) ? now_ms : hal_millis_now();
  if (prompt_label != nullptr) {
    std::snprintf(g_pin_pad.prompt, sizeof(g_pin_pad.prompt), "%s", prompt_label);
  } else {
    g_pin_pad.prompt[0] = '\0';
  }
}

bool pin_pad_press_digit(uint8_t digit, uint32_t now_ms) {
  if (digit > 9 || g_pin_pad.len >= PinPadModalState::kMaxDigits) return false;
  g_pin_pad.digits[g_pin_pad.len++] = static_cast<char>('0' + digit);
  g_pin_pad.digits[g_pin_pad.len] = '\0';
  g_pin_pad.error_msg[0] = '\0';
  g_pin_pad.last_activity_ms = (now_ms != 0U) ? now_ms : hal_millis_now();
  return true;
}

void pin_pad_backspace(uint32_t now_ms) {
  if (g_pin_pad.len > 0) {
    volatile char *p = g_pin_pad.digits;
    --g_pin_pad.len;
    p[g_pin_pad.len] = '\0';
  }
  g_pin_pad.error_msg[0] = '\0';
  g_pin_pad.last_activity_ms = (now_ms != 0U) ? now_ms : hal_millis_now();
}

bool is_perimeter_action_blocked(const std::string &policy, const std::string &domain_or_entity,
                                 const std::string &action, int level) {
  return evaluate_perimeter_action_blocked(policy, domain_or_entity, action, level);
}

bool requires_perimeter_pin_prompt(const std::string &policy, const std::string &domain_or_entity,
                                   const std::string &action, int level, uint16_t alarm_caps) {
  return evaluate_perimeter_pin_prompt(
      policy, domain_or_entity, action, level, alarm_caps, LATTER_IS_STATIONARY != 0);
}

bool requires_perimeter_pin_prompt(const std::string &policy, const std::string &domain_or_entity,
                                   const std::string &action, int level) {
  return requires_perimeter_pin_prompt(
      policy, domain_or_entity, action, level,
      effective_alarm_caps(home_hub_state(), domain_or_entity));
}

void pin_pad_modal(Rgb565Surface &it, int cx, uint32_t now_ms,
                   UiFontView font_key, UiFontView font_small,
                   UiColor theme_primary, UiColor col_white, UiColor col_slate, UiColor col_red) {
  const auto ly = layout();
  auto &st = pin_pad_state();
  const char *hdr = (st.prompt[0] != '\0') ? st.prompt : "ENTER SECURITY PIN";
  render_page_header(it, cx, hdr, font_small);

  const bool is_round = (LATTER_ROUND_DISPLAY != 0);
  const int disp_y = ly.hdr_y + dp_px(32);
  const int pad_top = disp_y + dp_px(26);
  const int pad_bot = ly.back_y - dp_px(28);
  const int avail_h = std::max(140, pad_bot - pad_top);
  const int row_gap = is_round
                          ? std::max(5, dp_px(8))
                          : std::clamp(avail_h / 26, std::max(6, dp_px(9)), dp_px(14));
  const int max_key_h = is_round ? dp_px(50) : dp_px(64);
  const int key_h = std::clamp((avail_h - 3 * row_gap) / 4, 30, max_key_h);
  const int row_step = key_h + row_gap;
  const int grid_h = 3 * row_step + key_h;
  const int row_y0 = pad_top + (avail_h - grid_h) / 2 + key_h / 2;
  const int bot_row_y = row_y0 + 3 * row_step;

  const int max_grid_w = is_round ? ly.max_content_w(300) : ly.max_content_w(384);
  const int safe_grid_w = std::min(
      max_grid_w,
      std::min(ly.band_safe_span(row_y0, key_h, dp_px(12)),
               ly.band_safe_span(bot_row_y, key_h, dp_px(12))));
  const int col_gap = is_round
                          ? std::max(6, dp_px(10))
                          : std::clamp(safe_grid_w / 24, std::max(8, dp_px(10)), dp_px(16));
  const int max_key_w = is_round ? dp_px(84) : dp_px(110);
  const int key_w = std::clamp((safe_grid_w - 2 * col_gap) / 3, 54, max_key_w);
  const int col_step = key_w + col_gap;
  const int grid_w = 3 * key_w + 2 * col_gap;

  const int disp_w = std::min(
      is_round ? ly.max_content_w(260) : std::max(ly.max_content_w(260), (grid_w * 4) / 5),
      ly.safe_span(disp_y, dp_px(22)));
  const bool show_err = (st.error_msg[0] != '\0' && (now_ms - st.error_ms) < 2200U);
  if (show_err) {
    shadow_print(it, cx, disp_y, font_small, col_white, UiTextAlign::CENTER, st.error_msg);
  } else if (st.len == 0) {
    shadow_print(it, cx, disp_y, font_small, col_slate, UiTextAlign::CENTER, "4-12 Digits");
  } else {
    const int max_step = is_round ? dp_px(18) : dp_px(22);
    const int dot_step = (st.len > 1)
                             ? std::min(max_step, std::max(dp_px(12), (disp_w - dp_px(20)) / (static_cast<int>(st.len) - 1)))
                             : max_step;
    const int dot_r = (st.len > 9) ? std::max(3, dp_px(4)) : std::max(4, dp_px(is_round ? 5 : 6));
    const int start_x = cx - ((static_cast<int>(st.len) - 1) * dot_step) / 2;
    for (uint8_t i = 0; i < st.len; i++) {
      fast_filled_circle_aa(it, start_x + static_cast<int>(i) * dot_step + 1, disp_y + 1, dot_r, kChromeShadow);
      fast_filled_circle_aa(it, start_x + static_cast<int>(i) * dot_step, disp_y, dot_r, col_white);
    }
  }
  fast_hline(it, cx - disp_w / 2, disp_y + dp_px(15), disp_w, show_err ? col_red : chrome_card_brd_on());

  static constexpr const char *kLabels[12] = {
      "1", "2", "3",
      "4", "5", "6",
      "7", "8", "9",
      "DEL", "0", "OK",
  };
  static constexpr int8_t kDigits[12] = {
      1, 2, 3,
      4, 5, 6,
      7, 8, 9,
      -1, 0, -1,
  };

  for (int idx = 0; idx < 12; idx++) {
    const int r = idx / 3;
    const int c = idx % 3;
    const int kx = cx + (c - 1) * col_step;
    const int ky = row_y0 + r * row_step;
    const bool is_ok = (idx == 11);
    const bool is_del = (idx == 9);
    const bool ok_ready = (st.len >= 4);
    const UiColor brd = is_ok ? (ok_ready ? theme_primary : chrome_key_brd()) : chrome_key_brd();
    const UiColor bg = is_ok && ok_ready ? chrome_card_bg_on() : chrome_key_bg();
    const UiColor fg = (is_ok && !ok_ready) ? col_slate : col_white;
    const uint16_t wid = is_del ? WidgetId::PIN_PAD_BACKSPACE
                                : (is_ok ? WidgetId::PIN_PAD_SUBMIT : WidgetId::PIN_PAD_KEY);
    const int8_t dig = kDigits[idx];
    keypad_button(it, kx, ky, key_w, key_h, kLabels[idx], bg, brd, fg,
                  (is_ok || is_del) ? font_small : font_key,
                  wid, (dig >= 0) ? static_cast<int16_t>(dig) : static_cast<int16_t>(idx),
                  dig, is_ok ? uint8_t{0U} : kHitRapid);
  }

  const int cancel_y = ly.back_y;
  fast_print(it, cx + 1, cancel_y + 1, font_small, kChromeShadow, UiTextAlign::CENTER, "< Cancel");
  fast_print(it, cx, cancel_y, font_small, kPalSlate, UiTextAlign::CENTER, "< Cancel");
  const int cancel_y0 = std::clamp(cancel_y - dp_px(22), 0, ly.h - 1);
  const int cancel_h = std::max(1, ly.h - cancel_y0);
  const int cancel_max_w = std::max(ly.min_hit_px(), ly.safe_span(cancel_y, 8));
  const int cancel_w = std::min(cancel_max_w, std::max(dp_px(200), ly.min_hit_px() * 2));
  const int cancel_pad = std::max(0, (ly.min_hit_px() - cancel_h + 1) / 2);
  frame_hits().add_rect(cx - cancel_w / 2, cancel_y0, cancel_w, cancel_h,
                        WidgetId::PIN_PAD_CANCEL, kHitTap, 0, cancel_pad);
}

}  // namespace ui


// ==============================================================================
// 1. Page Headers, Sub-Headers, Empty States & Time Readout (D-060 / D-070)
// ==============================================================================
void render_page_header(Rgb565Surface &it, int cx, const char *title,
                        UiFontView font) {
  if (title == nullptr || title[0] == '\0' || font == nullptr) return;
  const int y = layout().hdr_y;
  fast_print(it, cx + 1, y + 1, font, kChromeShadow, UiTextAlign::CENTER, title);
  fast_print(it, cx, y, font, UiColor::WHITE, UiTextAlign::CENTER, title);
}

void render_page_header(Rgb565Surface &it, int cx, const std::string &title,
                        UiFontView font) {
  if (title.empty() || font == nullptr) return;
  const auto ly = layout();
  const int hdr_w = std::max(80, std::min(ly.max_content_w(300), ly.safe_span(ly.hdr_y, dp_px(18))));
  const std::string fitted = fit_text_to_width_font(title, hdr_w, font);
  render_page_header(it, cx, fitted.c_str(), font);
}

void render_sub_header(Rgb565Surface &it, int cx, const char *text,
                       UiFontView font, UiColor color) {
  if (text == nullptr || text[0] == '\0' || font == nullptr) return;
  if (backdrop_active()) {
    fast_print(it, cx + 1, layout().sub_hdr_y + 1, font, kChromeShadow, UiTextAlign::CENTER, text);
  }
  fast_print(it, cx, layout().sub_hdr_y, font, color, UiTextAlign::CENTER, text);
}

void render_sub_header(Rgb565Surface &it, int cx, const std::string &text,
                       UiFontView font, UiColor color) {
  render_sub_header(it, cx, text.c_str(), font, color);
}

void render_empty_state(Rgb565Surface &it, int cx, int cy, const char *text,
                        UiFontView font, UiColor text_c) {
  // D-043 / D-048 / D-070: Zero frosted glass behind passive empty-state text.
  if (text == nullptr || text[0] == '\0' || font == nullptr) return;
  const auto ly = layout();
  const int max_w = std::min(ly.max_content_w(), std::max(80, ly.band_safe_span(cy, dp_px(48), dp_px(18))));
  int tw = 0, x_off = 0, base = 0, th = 0;
  font->measure("Ag", &tw, &x_off, &base, &th);
  ui::print_wrapped_up_to_2_lines(it, cx, cy, max_w, text, font, text_c,
                                  UiTextAlign::CENTER, std::max(dp_px(13), (th + 6) / 2));
}

void render_time_readout(Rgb565Surface &it, int cx, const char *text,
                         UiFontView font_time, UiColor color, int y_pos) {
  if (text == nullptr || font_time == nullptr) return;
  if (backdrop_active()) {
    fast_print(it, cx + 1, y_pos + 1, font_time, kChromeShadow, UiTextAlign::CENTER, text);
  }
  fast_print(it, cx, y_pos, font_time, color, UiTextAlign::CENTER, text);
}

namespace ui {

// ==============================================================================
// 2. Shadowed Text, Multi-Line Wrapping & Split Action Card Row
// ==============================================================================
void shadow_print(Rgb565Surface &it, int x, int y,
                  UiFontView font, UiColor col,
                  UiTextAlign align, const char *text,
                  bool double_shadow) {
  shadow_print_impl(it, x, y, font, col, align, text, double_shadow);
}

void shadow_print_fit(Rgb565Surface &it, int x, int y,
                      UiFontView font, UiColor col, UiTextAlign align,
                      const std::string &text, int max_w) {
  const std::string fit = fit_text_to_width_font(text, max_w, font);
  shadow_print_impl(it, x, y, font, col, align, fit.c_str(), false);
}

void glow_print(Rgb565Surface &it, int x, int y,
                UiFontView font, UiColor col,
                UiColor glow_col, int glow_alpha_q8,
                UiTextAlign align, const char *text,
                bool backdrop_shadow) {
  glow_print_impl(it, x, y, font, col, glow_col, glow_alpha_q8, align, text, backdrop_shadow);
}

int wrap_text_lines(const std::string &text, int max_w, UiFontView font,
                    std::string *out_lines, int max_lines) {
  if (text.empty() || font == nullptr || out_lines == nullptr || max_lines <= 0 || max_w <= 12) {
    return 0;
  }
  std::string clean;
  if (text.find('\n') == std::string::npos) {
    clean = sanitize_utf8_for_font(text, font);
  } else {
    clean.reserve(text.size());
    size_t seg = 0;
    while (seg <= text.size()) {
      const size_t nl = text.find('\n', seg);
      const size_t end = (nl == std::string::npos) ? text.size() : nl;
      if (end > seg) {
        clean.append(sanitize_utf8_for_font(text.substr(seg, end - seg), font));
      }
      if (nl == std::string::npos) break;
      clean.push_back('\n');
      seg = nl + 1;
    }
  }
  const size_t n = clean.size();
  if (clean.find('\n') == std::string::npos) {
    size_t s = 0;
    while (s < n && (clean[s] == ' ' || clean[s] == '\t' || clean[s] == '\r')) ++s;
    size_t e = n;
    while (e > s && (clean[e - 1] == ' ' || clean[e - 1] == '\t' || clean[e - 1] == '\r')) --e;
    if (s >= e) return 0;
    const std::string trimmed = (s == 0 && e == n) ? clean : clean.substr(s, e - s);
    int tw = 0, x_off = 0, base = 0, th = 0;
    font->measure(trimmed.c_str(), &tw, &x_off, &base, &th);
    if (tw <= max_w) {
      out_lines[0] = trimmed;
      return 1;
    }
    if (max_lines == 1) {
      out_lines[0] = fit_text_to_width_font(trimmed, max_w, font);
      return 1;
    }
  }

  int space_w = 0;
  {
    UiGlyphData sp{};
    if (font.find_glyph(32U, sp) && sp.advance > 0) {
      space_w = sp.advance;
    } else {
      int sp_w = 0, xo = 0, b = 0, h = 0;
      font->measure(" ", &sp_w, &xo, &b, &h);
      space_w = (sp_w > 0) ? sp_w : std::max(3, font.get_height() / 4);
    }
  }

  std::string word;
  std::string cand;
  word.reserve(48U);
  cand.reserve(96U);

  int count = 0;
  size_t pos = 0;
  while (pos < n && count < max_lines) {
    while (pos < n && (clean[pos] == ' ' || clean[pos] == '\t' || clean[pos] == '\r')) ++pos;
    if (pos >= n) break;
    if (clean[pos] == '\n') {
      ++pos;
      continue;
    }
    std::string line;
    int cur_w = 0;
    while (pos < n && clean[pos] != '\n') {
      size_t ws_end = pos;
      while (ws_end < n && clean[ws_end] == ' ') ++ws_end;
      size_t word_end = ws_end;
      while (word_end < n && clean[word_end] != ' ' && clean[word_end] != '\n' && clean[word_end] != '\r') {
        ++word_end;
      }
      if (word_end == ws_end) {
        pos = ws_end;
        break;
      }
      word.assign(clean, ws_end, word_end - ws_end);
      int ww = 0, wxo = 0, wb = 0, wh = 0;
      font->measure(word.c_str(), &ww, &wxo, &wb, &wh);
      if (line.empty()) {
        if (ww <= max_w) {
          line = word;
          cur_w = ww;
          pos = word_end;
        } else {
          line = fit_text_to_width_font(word, max_w, font);
          pos = word_end;
          break;
        }
      } else if (cur_w + space_w + ww <= max_w - space_w) {
        line.push_back(' ');
        line.append(word);
        cur_w += space_w + ww;
        pos = word_end;
      } else {
        cand.assign(line);
        cand.push_back(' ');
        cand.append(word);
        int cw = 0, cxo = 0, cb = 0, ch = 0;
        font->measure(cand.c_str(), &cw, &cxo, &cb, &ch);
        if (cw <= max_w) {
          line.swap(cand);
          cur_w = cw;
          pos = word_end;
        } else {
          break;
        }
      }
    }
    if (count + 1 == max_lines && pos < n) {
      size_t rem = pos;
      while (rem < n && (clean[rem] == ' ' || clean[rem] == '\n' || clean[rem] == '\r')) ++rem;
      if (rem < n) {
        line = fit_text_to_width_font(line + "...", max_w, font);
      }
    }
    out_lines[count++] = std::move(line);
    if (pos < n && clean[pos] == '\n') ++pos;
  }
  return count;
}

void render_volume_popover(Rgb565Surface &it, const UiFrameContext &ctx,
                           const VolumePopoverGeom &g,
                           const VolumePopoverViewSpec &spec) {
  // Translucent dark scrim over the upper canvas (mode bar below scrim_y1 stays bright & live).
  const int cy0 = std::max(0, clip_y0());
  const int cy1 = std::min(g.scrim_y1 - 1, clip_y1());
  for (int py = cy0; py <= cy1; ++py) {
    fast_hline_blend(it, 0, SCREEN_W, py, UiColor::BLACK, 148);
  }

  // Frameless floating frosted-glass circular volume orbs directly above the bottom-right Speaker
  // slot (D-120 / D-121): no outer frame, crisp single-layer glass circles, bezel-adaptive %/Muted readout.
  const int vol_pct = (spec.vol_pct >= 0) ? std::clamp(spec.vol_pct, 0, 100) : 0;

  if (g.has_hdr) {
    char hdr_buf[16];
    if (spec.muted) {
      std::snprintf(hdr_buf, sizeof(hdr_buf), "Muted");
    } else if (spec.has_pct) {
      if (spec.half_step) {
        const int hp = (spec.vol_half_pct >= 0)
                           ? std::clamp(spec.vol_half_pct, 0, 200)
                           : (vol_pct * 2);
        std::snprintf(hdr_buf, sizeof(hdr_buf), "%d.%d%%", hp / 2, (hp & 1) ? 5 : 0);
      } else {
        std::snprintf(hdr_buf, sizeof(hdr_buf), "%d%%", vol_pct);
      }
    } else {
      hdr_buf[0] = '\0';
    }
    if (hdr_buf[0] != '\0') {
      const UiColor hdr_c = spec.muted ? ctx.col_red : ctx.col_white;
      const int max_hdr_w = g.hdr_beside
                                ? std::max(44, g.hdr_x - dp_px(12))
                                : std::max(48, 2 * g.orb_r + dp_px(16));
      const UiFontView pref_f =
          ((g.hdr_beside || g.orb_r >= dp_px(32)) && ctx.font_small != nullptr)
              ? ctx.font_small
              : ctx.font_micro;
      const UiFontView hdr_f =
          pick_fitting_font(hdr_buf, max_hdr_w, pref_f, ctx.font_micro);
      const std::string fit_hdr = fit_text_to_width_font(hdr_buf, max_hdr_w, hdr_f);
      const UiTextAlign hdr_align = g.hdr_beside ? UiTextAlign::CENTER_RIGHT : UiTextAlign::CENTER;
      shadow_print(it, g.hdr_x, g.hdr_cy, hdr_f, hdr_c, hdr_align, fit_hdr.c_str());
    }
  }

  const auto draw_vol_orb = [&](int cy, int rad, uint16_t wid, const char *slug, bool accent_red) {
    const bool is_pr = (spec.pressed_wid != WidgetId::NONE && spec.pressed_wid == wid);
    const UiColor bg = accent_red
                           ? mix_color_q8(ctx.col_red, chrome_card_bg_on(), 108)
                           : (is_pr ? mix_color_q8(ctx.theme_primary, chrome_card_bg_on(), 110)
                                    : kChromeGlassTint);
    const UiColor brd = accent_red
                            ? ctx.col_red
                            : (is_pr ? ctx.theme_primary : chrome_card_brd_on());
    const int ic_sz = std::clamp(rad, 16, dp_px(32));
    render_glass_circle(it, g.pop_cx, cy, rad, bg, brd);
    render_mdi_icon(it, slug, g.pop_cx, cy, ic_sz, ctx.col_white, true);
  };

  if (g.has_mute && spec.wids.mute != WidgetId::NONE) {
    draw_vol_orb(g.mute_cy, g.mute_r, spec.wids.mute,
                 spec.muted ? "mdi:volume-off" : "mdi:volume-high", spec.muted);
  }
  if (g.has_step) {
    if (spec.wids.vol_up != WidgetId::NONE) {
      draw_vol_orb(g.up_cy, g.orb_r, spec.wids.vol_up, "mdi:plus", false);
    }
    if (spec.wids.vol_down != WidgetId::NONE) {
      draw_vol_orb(g.down_cy, g.orb_r, spec.wids.vol_down, "mdi:minus", false);
    }
  }

  register_volume_popover_hits(frame_hits(), g, spec.wids);
}

void render_non_art_backdrop(Rgb565Surface &it, const UiFrameContext &ctx, int dim_level) {
  const auto &rs = runtime_state();
  const auto &ac = area_ctx_state();
  if (is_day_night_sky_wallpaper_url(ac.wallpaper_url)) {
    const auto &ws = weather_state();
    if (has_known_day_night_phase(ws.sun_state, ctx.now.is_valid(), ctx.now.hour)) {
      render_static_day_night_sky_base(
          it, ctx.cx, ctx.cy,
          resolve_day_night_sky_is_night(ws.sun_state, ctx.now.is_valid(), ctx.now.hour));
    } else {
      frame_base(it, ctx.col_bg);
    }
  } else {
    const bool has_wall = (!ac.wallpaper_url.empty() &&
                           ac.wallpaper_url == rs.music.loaded_wallpaper_url &&
                           ctx.home_wallpaper_art.valid());
    render_page_wallpaper_base(it, ctx.home_wallpaper_art, has_wall, ctx.cx, ctx.col_bg, dim_level);
  }
}

}  // namespace ui
}  // namespace latter_ui
