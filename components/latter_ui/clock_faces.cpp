#include "hal_display_lifecycle.h"
#include "ui_cadence.h"
#include "ui_pages.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace latter_ui {
using namespace latter_core;

// ==============================================================================
// Unified 8-Face Clock Engine (components/latter_ui/clock_faces.cpp)
// Shared by Page 0 (Clock App) and the "Clock Face" Screensaver (including
// D-063 Bedtime Mode). Pure C++20 — compiles cleanly across all 9 geometries.
// ==============================================================================

namespace {

#if defined(__GNUC__) || defined(__clang__)
#define LATTER_CF_NOINLINE __attribute__((noinline))
#else
#define LATTER_CF_NOINLINE
#endif

constexpr uint32_t kSplitFlapFlipMs = 340U;

struct SplitFlapState {
  int last_hhmm{-1};
  int prev_h{0};
  int prev_m{0};
  uint32_t anim_start_ms{0U};
  bool valid{false};
};

SplitFlapState &split_flap_state() noexcept {
  static SplitFlapState st{};
  return st;
}

inline void compute_micro_orbit(const UiFrameContext &ctx, ClockRenderMode mode,
                                int &out_ox, int &out_oy) noexcept {
  if (mode == ClockRenderMode::ActiveApp) {
    out_ox = 0;
    out_oy = 0;
    return;
  }
  // Minute-stepped +-3 px elliptical micro-orbit: zero animation wakeups, burn-in safe.
  const int step = ctx.now.is_valid()
                       ? ((ctx.now.hour * 60 + ctx.now.minute) % 16)
                       : static_cast<int>((ctx.now_ms / 60000U) % 16U);
  static constexpr int8_t kOx[16] = {0, 1, 2, 3, 3, 2, 1, 0, -1, -2, -3, -3, -2, -1, 0, 1};
  static constexpr int8_t kOy[16] = {-3, -3, -2, -1, 0, 1, 2, 3, 3, 2, 1, 0, -1, -2, -3, -2};
  out_ox = static_cast<int>(kOx[step]);
  out_oy = static_cast<int>(kOy[step]);
}

struct ClockComplicationData {
  bool has_weather{false};
  char weather_text[40]{};
  const char *weather_mdi{"mdi:weather-partly-cloudy"};
  bool has_alarm{false};
  char alarm_text[24]{};
};

inline const char *weather_mdi_for_cond(std::string_view cond, bool is_night) noexcept {
  if (cond.find("lightning") != std::string_view::npos ||
      cond.find("thunder") != std::string_view::npos) {
    return "mdi:weather-lightning";
  }
  if (cond.find("snow") != std::string_view::npos ||
      cond.find("sleet") != std::string_view::npos) {
    return "mdi:weather-snowy";
  }
  if (cond.find("pouring") != std::string_view::npos) {
    return "mdi:weather-pouring";
  }
  if (cond.find("rain") != std::string_view::npos ||
      cond.find("drizzle") != std::string_view::npos) {
    return "mdi:weather-rainy";
  }
  if (cond.find("fog") != std::string_view::npos ||
      cond.find("mist") != std::string_view::npos ||
      cond.find("haze") != std::string_view::npos) {
    return "mdi:weather-fog";
  }
  if (cond.find("wind") != std::string_view::npos) {
    return "mdi:weather-windy";
  }
  if (cond.find("partly") != std::string_view::npos) {
    return is_night ? "mdi:weather-night-partly-cloudy" : "mdi:weather-partly-cloudy";
  }
  if (cond.find("cloud") != std::string_view::npos) {
    return "mdi:weather-cloudy";
  }
  return is_night ? "mdi:weather-night" : "mdi:weather-sunny";
}

ClockComplicationData collect_complications(const UiFrameContext &ctx,
                                            ClockRenderMode mode) {
  ClockComplicationData out{};
  const auto &prefs = ctx.prefs();
  const auto &ws = weather_state();

  if (mode != ClockRenderMode::Bedtime && prefs.clock_show_weather) {
    const bool sim_on = (!ctx.weather_sim_opt.empty() &&
                         ctx.weather_sim_opt != "Live (Home Assistant)");
    std::string cond = ws.condition;
    bool is_night = (ws.sun_state == "below_horizon" || cond == "clear-night" ||
                     cond == "clearnight" || cond.find("night") != std::string::npos);
    apply_weather_sim_override(ctx.weather_sim_opt, cond, is_night);
    const std::string cond_title = format_weather_title(cond);
    const bool has_temp = !std::isnan(ws.temperature);
    if ((has_temp || sim_on) && cond_title != "Unavailable") {
      out.has_weather = true;
      out.weather_mdi = weather_mdi_for_cond(cond, is_night);
      const int temp_i = has_temp ? static_cast<int>(std::lround(ws.temperature)) : 72;
      std::snprintf(out.weather_text, sizeof(out.weather_text), "%d°  %s",
                    temp_i, cond_title.c_str());
    }
  }

  if (prefs.clock_show_alarm) {
    const int cur_h = ctx.now.is_valid() ? ctx.now.hour : -1;
    const int cur_m = ctx.now.is_valid() ? ctx.now.minute : -1;
    const int cur_dow = ctx.now.is_valid() ? ctx.now.day_of_week : -1;
    int best_mins = 100000;
    int best_idx = -1;
    for (int i = 0; i < 3; ++i) {
      const auto &a = prefs.alarms[i];
      if (!a.enabled) continue;
      if (cur_h >= 0) {
        const int m_until = next_alarm_minutes_until(
            a.hour, a.minute, a.enabled, a.recurrence, cur_h, cur_m, cur_dow);
        if (m_until >= 0 && m_until < best_mins) {
          best_mins = m_until;
          best_idx = i;
        }
      } else if (best_idx < 0) {
        best_idx = i;
      }
    }
    if (best_idx >= 0) {
      out.has_alarm = true;
      format_hhmm_clock_to(prefs.alarms[best_idx].hour, prefs.alarms[best_idx].minute,
                           prefs.is_24h_format, out.alarm_text, sizeof(out.alarm_text));
    }
  }
  return out;
}

inline void draw_complication_strip(Rgb565Surface &it, const UiFrameContext &ctx,
                                    int cx, int cy, const ClockComplicationData &comp,
                                    UiColor weather_col, UiColor alarm_col,
                                    bool with_shadow = false) {
  if (!comp.has_weather && !comp.has_alarm) return;
  const int icon_sz = std::max(14, dp_px(18));
  auto print_lbl = [&](int x, int y, UiColor c, UiTextAlign align, const char *txt) {
    if (with_shadow) {
      fast_print(it, x + 1, y + 1, ctx.font_small, UiColor(0, 0, 0), align, txt);
    }
    fast_print(it, x, y, ctx.font_small, c, align, txt);
  };

  if (comp.has_weather && comp.has_alarm) {
    // Two compact lines if narrow, or single tidy row if wide enough.
    const int avail_w = SCREEN_W - 2 * bezel_x_inset_for(cy, SCREEN_W, SCREEN_H,
                                                         LATTER_CORNER_R, LATTER_ROUND_DISPLAY) - dp_px(24);
    const int w_len = static_cast<int>(std::strlen(comp.weather_text));
    const int a_len = static_cast<int>(std::strlen(comp.alarm_text));
    const int est_w = (w_len + a_len) * std::max(7, kAutoFonts.small / 2) + icon_sz * 2 + dp_px(32);
    if (est_w <= avail_w) {
      const int wx = cx - dp_px(46);
      render_mdi_icon(it, comp.weather_mdi, wx - dp_px(36), cy, icon_sz, weather_col, with_shadow);
      print_lbl(wx - dp_px(22), cy, weather_col, UiTextAlign::CENTER_LEFT, comp.weather_text);
      const int ax = cx + dp_px(56);
      render_mdi_icon(it, "mdi:alarm", ax - dp_px(22), cy, icon_sz, alarm_col, with_shadow);
      print_lbl(ax - dp_px(8), cy, alarm_col, UiTextAlign::CENTER_LEFT, comp.alarm_text);
    } else {
      const int y1 = cy - dp_px(12);
      const int y2 = cy + dp_px(14);
      const int w_px = w_len * std::max(6, (kAutoFonts.small * 54) / 100);
      const int wx0 = cx - (w_px + icon_sz + dp_px(6)) / 2;
      render_mdi_icon(it, comp.weather_mdi, wx0 + icon_sz / 2, y1, icon_sz, weather_col, with_shadow);
      print_lbl(wx0 + icon_sz + dp_px(6), y1, weather_col, UiTextAlign::CENTER_LEFT, comp.weather_text);
      const int a_px = a_len * std::max(6, (kAutoFonts.small * 54) / 100);
      const int ax0 = cx - (a_px + icon_sz + dp_px(6)) / 2;
      render_mdi_icon(it, "mdi:alarm", ax0 + icon_sz / 2, y2, icon_sz, alarm_col, with_shadow);
      print_lbl(ax0 + icon_sz + dp_px(6), y2, alarm_col, UiTextAlign::CENTER_LEFT, comp.alarm_text);
    }
    return;
  }

  const char *txt = comp.has_weather ? comp.weather_text : comp.alarm_text;
  const char *mdi = comp.has_weather ? comp.weather_mdi : "mdi:alarm";
  const UiColor col = comp.has_weather ? weather_col : alarm_col;
  const int txt_px = static_cast<int>(std::strlen(txt)) * std::max(6, (kAutoFonts.small * 54) / 100);
  const int x0 = cx - (txt_px + icon_sz + dp_px(6)) / 2;
  render_mdi_icon(it, mdi, x0 + icon_sz / 2, cy, icon_sz, col, with_shadow);
  print_lbl(x0 + icon_sz + dp_px(6), cy, col, UiTextAlign::CENTER_LEFT, txt);
}

inline void draw_complication_side_stack(Rgb565Surface &it, const UiFrameContext &ctx,
                                         int col_cx, int base_y,
                                         const char *date_buf, const char *sub_buf,
                                         const ClockComplicationData &comp,
                                         UiColor accent_col) {
  fast_print(it, col_cx, base_y - dp_px(44), ctx.font_date, accent_col,
             UiTextAlign::CENTER, date_buf);
  if (sub_buf != nullptr && sub_buf[0] != '\0') {
    fast_print(it, col_cx, base_y - dp_px(10), ctx.font_small, ctx.theme_secondary,
               UiTextAlign::CENTER, sub_buf);
  }
  int comp_y = base_y + dp_px(26);
  const int icon_sz = std::max(16, dp_px(20));
  if (comp.has_weather) {
    const int txt_px = static_cast<int>(std::strlen(comp.weather_text)) * std::max(7, (kAutoFonts.small * 54) / 100);
    const int x0 = col_cx - (txt_px + icon_sz + dp_px(6)) / 2;
    render_mdi_icon(it, comp.weather_mdi, x0 + icon_sz / 2, comp_y, icon_sz, ctx.col_white, false);
    fast_print(it, x0 + icon_sz + dp_px(6), comp_y, ctx.font_small, ctx.col_white,
               UiTextAlign::CENTER_LEFT, comp.weather_text);
    comp_y += dp_px(30);
  }
  if (comp.has_alarm) {
    const int txt_px = static_cast<int>(std::strlen(comp.alarm_text)) * std::max(7, (kAutoFonts.small * 54) / 100);
    const int x0 = col_cx - (txt_px + icon_sz + dp_px(6)) / 2;
    render_mdi_icon(it, "mdi:alarm", x0 + icon_sz / 2, comp_y, icon_sz, ctx.col_gold, false);
    fast_print(it, x0 + icon_sz + dp_px(6), comp_y, ctx.font_small, ctx.col_gold,
               UiTextAlign::CENTER_LEFT, comp.alarm_text);
  }
}

inline void format_clock_sec_subline(int sec, bool is_24h, bool show_seconds,
                                     const char *ap_str, char *out, size_t out_sz) noexcept {
  if (show_seconds) {
    if (is_24h) {
      std::snprintf(out, out_sz, "SEC  •  %02ds", sec);
    } else {
      std::snprintf(out, out_sz, "%s  •  %02ds", ap_str, sec);
    }
  } else if (!is_24h && ap_str[0] != '\0') {
    std::snprintf(out, out_sz, "%s", ap_str);
  } else {
    out[0] = '\0';
  }
}

// ==============================================================================
// FACE 0: Minimal Digital (also serves D-063 Bedtime Mode at 0 FPS)
// ==============================================================================
LATTER_CF_NOINLINE void render_face_minimal_digital(Rgb565Surface &it, const UiFrameContext &ctx,
                                 ClockRenderMode mode, int ox, int oy,
                                 const ClockComplicationData &comp) {
  frame_base(it, ctx.col_bg);
  const auto &prefs = ctx.prefs();
  const int cx = ctx.cx + ox;
  const int cy = ctx.cy + oy;
  const bool is_bedtime = (mode == ClockRenderMode::Bedtime);
  const bool is_ss = (mode != ClockRenderMode::ActiveApp);
  const UiFontView time_font = is_ss ? ctx.font_ambient_time : ctx.font_time;
  const UiFontView date_font = is_ss ? ctx.font_ambient_date : ctx.font_date;
  const int time_h = is_ss ? kAutoFonts.ambient_time : kAutoFonts.time;
  const int date_h = is_ss ? kAutoFonts.ambient_date : kAutoFonts.date;

  if (!ctx.now.is_valid()) {
    fast_print(it, cx, cy, time_font, is_bedtime ? UiColor(92, 100, 108) : ctx.col_slate,
               UiTextAlign::CENTER, kUnknownGlyph);
    return;
  }

  const UiColor time_col = is_bedtime ? UiColor(112, 118, 126) : (is_ss ? ctx.col_slate : ctx.col_white);
  const UiColor date_col = is_bedtime ? UiColor(64, 72, 80) : ctx.theme_primary;
  const int time_cy = cy - (is_bedtime ? dp_px(4) : dp_px(10));
  const int date_cy = time_cy - (time_h / 2) - (date_h / 2) - dp_px(16);

  char date_buf[32];
  ctx.now.strftime(date_buf, sizeof(date_buf), "%a, %b %d");
  fast_print(it, cx, date_cy, date_font, date_col, UiTextAlign::CENTER, date_buf);

  char dig_buf[16], ap_str[8] = "";
  format_time_hhmm(ctx.now.hour, ctx.now.minute, prefs.is_24h_format,
                   dig_buf, sizeof(dig_buf), ap_str);
  fast_print(it, cx, time_cy, time_font, time_col, UiTextAlign::CENTER, dig_buf);

  if (is_bedtime) {
    // D-063: Zero animated/bright widgets in Bedtime; only tiny muted armed-alarm indicator.
    if (comp.has_alarm) {
      const int alarm_y = time_cy + (time_h / 2) + dp_px(26);
      const UiColor dim_gold(112, 92, 46);
      const int icon_sz = std::max(12, dp_px(15));
      const int txt_px = static_cast<int>(std::strlen(comp.alarm_text)) * std::max(6, (kAutoFonts.micro * 54) / 100);
      const int x0 = cx - (txt_px + icon_sz + dp_px(5)) / 2;
      render_mdi_icon(it, "mdi:alarm", x0 + icon_sz / 2, alarm_y, icon_sz, dim_gold, false);
      fast_print(it, x0 + icon_sz + dp_px(5), alarm_y, ctx.font_micro, dim_gold,
                 UiTextAlign::CENTER_LEFT, comp.alarm_text);
    }
    return;
  }

  char sub_buf[32];
  format_clock_sec_subline(ctx.now.second, prefs.is_24h_format,
                           prefs.show_clock_seconds && !is_ss, ap_str, sub_buf, sizeof(sub_buf));
  int next_y = time_cy + (time_h / 2) + (kAutoFonts.small / 2) + dp_px(16);
  if (sub_buf[0] != '\0') {
    fast_print(it, cx, next_y, ctx.font_small, ctx.theme_secondary,
               UiTextAlign::CENTER, sub_buf);
    next_y += dp_px(28);
  }
  draw_complication_strip(it, ctx, cx, next_y, comp, ctx.col_slate, ctx.col_gold, false);
}

// ==============================================================================
// FACE 1: Split-Flap (Solari departure board; 340 ms mechanical fold on minute change)
// ==============================================================================
LATTER_CF_NOINLINE void render_face_split_flap(Rgb565Surface &it, const UiFrameContext &ctx,
                            ClockRenderMode mode, int ox, int oy,
                            const ClockComplicationData &comp) {
  frame_base(it, UiColor(8, 10, 14));
  const auto &prefs = ctx.prefs();
  const int cx = ctx.cx + ox;
  const int cy = ctx.cy + oy;

  if (!ctx.now.is_valid()) {
    fast_print(it, cx, cy, ctx.font_time, ctx.col_slate, UiTextAlign::CENTER, kUnknownGlyph);
    return;
  }

  const int hhmm = ctx.now.hour * 60 + ctx.now.minute;
  auto &fs = split_flap_state();
  if (!fs.valid) {
    fs.valid = true;
    fs.last_hhmm = hhmm;
    fs.prev_h = ctx.now.hour;
    fs.prev_m = ctx.now.minute;
    fs.anim_start_ms = 0U;
  } else if (fs.last_hhmm != hhmm) {
    fs.prev_h = fs.last_hhmm / 60;
    fs.prev_m = fs.last_hhmm % 60;
    fs.last_hhmm = hhmm;
    fs.anim_start_ms = (ctx.now_ms == 0U) ? 1U : ctx.now_ms;
  }

  float flip_p = 1.0f;
  if (fs.anim_start_ms != 0U) {
    const uint32_t el = ctx.now_ms - fs.anim_start_ms;
    if (el < kSplitFlapFlipMs) {
      flip_p = static_cast<float>(el) / static_cast<float>(kSplitFlapFlipMs);
    } else {
      fs.anim_start_ms = 0U;
    }
  }

  const int disp_h = prefs.is_24h_format ? ctx.now.hour : ((ctx.now.hour % 12 == 0) ? 12 : (ctx.now.hour % 12));
  const int prev_disp_h = prefs.is_24h_format ? fs.prev_h : ((fs.prev_h % 12 == 0) ? 12 : (fs.prev_h % 12));
  const bool hour_flipping = (flip_p < 1.0f) && (disp_h != prev_disp_h);
  const bool min_flipping = (flip_p < 1.0f) && (ctx.now.minute != fs.prev_m);

  const int safe_w = SCREEN_W - 2 * bezel_x_inset_for(cy, SCREEN_W, SCREEN_H,
                                                      LATTER_CORNER_R, LATTER_ROUND_DISPLAY) - dp_px(24);
  const int gap = std::max(8, dp_px(14));
  const int card_w = std::clamp<int>((safe_w - gap) / 2, dp_px(94), dp_px(220));
  const int card_h = std::clamp<int>((card_w * 92) / 100, dp_px(96), std::min(dp_px(206), (SCREEN_H * 46) / 100));
  const float card_r = static_cast<float>(std::max(8, card_h / 10));
  const int card_y0 = cy - card_h / 2;
  const int left_x0 = cx - gap / 2 - card_w;
  const int right_x0 = cx + gap / 2;

  const UiFontView flap_font = (card_h >= kAutoFonts.ambient_time + dp_px(28))
                                   ? ctx.font_ambient_time
                                   : ctx.font_time;

  auto draw_flap_card = [&](int x0, const char *txt, bool flipping) {
    // Drop shadow
    fill_round_rect_aa(it, x0 + 2, card_y0 + 4, card_w, card_h, card_r, UiColor(2, 3, 5));
    // Upper half (lighter anodized charcoal) & lower half (deeper slate)
    const int half_h = card_h / 2;
    fill_round_rect_aa(it, x0, card_y0, card_w, card_h, card_r, UiColor(34, 38, 46), UiColor(22, 25, 31));
    stroke_round_rect_aa(it, x0, card_y0, card_w, card_h, card_r, UiColor(64, 72, 84), UiColor(28, 32, 40), 1);

    // Subtle top sheen
    fast_hline_blend(it, x0 + static_cast<int>(card_r), card_w - 2 * static_cast<int>(card_r),
                     card_y0 + 1, UiColor(255, 255, 255), 32);

    // Digits
    const UiColor digit_col = (mode == ClockRenderMode::Screensaver) ? UiColor(228, 232, 238) : ctx.col_white;
    fast_print(it, x0 + card_w / 2, card_y0 + half_h, flap_font, digit_col,
               UiTextAlign::CENTER, txt);

    // Mechanical fold animation veil on the changing card
    if (flipping) {
      const float fold_cos = std::fabs(std::cos(flip_p * PI_F));
      const int fold_h = std::max(2, static_cast<int>(static_cast<float>(half_h) * fold_cos));
      const int fold_y0 = (flip_p < 0.5f) ? (card_y0 + half_h - fold_h) : (card_y0 + half_h);
      const int veil_a = static_cast<int>(std::clamp<float>((1.0f - fold_cos) * 140.0f, 18.0f, 150.0f));
      for (int y = fold_y0; y < fold_y0 + fold_h; ++y) {
        fast_hline_blend(it, x0 + 2, card_w - 4, y, UiColor(4, 6, 10), veil_a);
      }
      fast_hline(it, x0 + 2, (flip_p < 0.5f) ? fold_y0 : (fold_y0 + fold_h - 1),
                 card_w - 4, UiColor(110, 120, 134));
    }

    // Center mechanical split hinge gap + side rivets
    const int split_y = card_y0 + half_h;
    fill_rect_row_major(it, x0 + 1, split_y - 1, card_w - 2, 3, UiColor(6, 8, 12));
    fast_hline_blend(it, x0 + 4, card_w - 8, split_y + 2, UiColor(255, 255, 255), 20);
    const int riv_w = std::max(3, dp_px(4));
    const int riv_h = std::max(8, dp_px(12));
    fill_rect_row_major(it, x0 + 2, split_y - riv_h / 2, riv_w, riv_h, UiColor(58, 64, 74));
    fill_rect_row_major(it, x0 + card_w - 2 - riv_w, split_y - riv_h / 2, riv_w, riv_h, UiColor(58, 64, 74));
  };

  char h_buf[8], m_buf[8];
  std::snprintf(h_buf, sizeof(h_buf), "%02d", disp_h);
  std::snprintf(m_buf, sizeof(m_buf), "%02d", ctx.now.minute);
  draw_flap_card(left_x0, h_buf, hour_flipping);
  draw_flap_card(right_x0, m_buf, min_flipping);

  // Subtle AM/PM corner tag inside hour card when 12h
  if (!prefs.is_24h_format) {
    fast_print(it, left_x0 + dp_px(12), card_y0 + card_h - dp_px(14), ctx.font_micro,
               ctx.theme_primary, UiTextAlign::CENTER_LEFT, (ctx.now.hour >= 12) ? "PM" : "AM");
  }
  // Subtle seconds tag inside minute card when enabled in ActiveApp (0 FPS in Screensaver)
  if (prefs.show_clock_seconds && mode == ClockRenderMode::ActiveApp) {
    char s_buf[8];
    std::snprintf(s_buf, sizeof(s_buf), "%02d", ctx.now.second);
    fast_print(it, right_x0 + card_w - dp_px(12), card_y0 + card_h - dp_px(14), ctx.font_micro,
               ctx.theme_secondary, UiTextAlign::CENTER_RIGHT, s_buf);
  }

  // Date header above flaps + complications below flaps
  char date_buf[32];
  ctx.now.strftime(date_buf, sizeof(date_buf), "%a, %b %d");
  const int hdr_y = std::max(dp_px(26), card_y0 - dp_px(24));
  fast_print(it, cx, hdr_y, ctx.font_date, ctx.theme_primary, UiTextAlign::CENTER, date_buf);

  const int bot_y = std::min(SCREEN_H - dp_px(28), card_y0 + card_h + dp_px(26));
  draw_complication_strip(it, ctx, cx, bot_y, comp, ctx.col_slate, ctx.col_gold, false);
}

// ==============================================================================
// FACE 2: Hybrid Ring (Chapter ring + smooth sweeping seconds arc + digital readout)
// ==============================================================================
LATTER_CF_NOINLINE void render_face_hybrid_ring(Rgb565Surface &it, const UiFrameContext &ctx,
                             ClockRenderMode mode, int ox, int oy,
                             const ClockComplicationData &comp) {
  frame_base(it, ctx.col_bg);
  const auto &rs = ctx.state();
  const auto &prefs = ctx.prefs();
  const bool is_wide = (SCREEN_W * 100 >= SCREEN_H * 135);
  const int dial_cx = (is_wide ? ((SCREEN_W * 34) / 100) : ctx.cx) + ox;
  const int dial_cy = ctx.cy + oy;
  const int r_dial = is_wide ? std::min((SCREEN_H * 44) / 100, (SCREEN_W * 28) / 100)
                             : canvas_px(220);

  ui::render_analog_chapter_ring(it, dial_cx, dial_cy, r_dial,
                                 ctx.col_white, ctx.col_slate, ctx.col_gray, true);

  if (!ctx.now.is_valid()) {
    fast_print(it, dial_cx, dial_cy, ctx.font_time, ctx.col_slate,
               UiTextAlign::CENTER, kUnknownGlyph);
    return;
  }

  const uint32_t latest_in = std::max(last_user_touch_ms(), last_screen_wake_ms());
  const bool motion_power = rs.hw_usb_connected || rs.showcase.is_active(ctx.now_ms) ||
                            (LATTER_IS_STATIONARY != 0) || !LATTER_HAS_BATTERY;
  const bool smooth_on =
      clock_smooth_sweep_active(motion_power, ctx.now_ms, latest_in,
                                static_cast<uint8_t>(ClockFaceStyle::HybridRing),
                                prefs.show_clock_seconds);
  const float sec_f = smooth_second_with_frac(ctx.now.second, ctx.now_ms, smooth_on);
  const float sec_prog = std::clamp<float>(sec_f / 60.0f, 0.0f, 1.0f);

  if (prefs.show_clock_seconds) {
    const float r_arc = static_cast<float>(r_dial) - std::max(6.0f, canvas_f(9.0f));
    ui::draw_aa_ring(it, static_cast<float>(dial_cx), static_cast<float>(dial_cy),
                     r_arc, std::max(2.0f, canvas_f(3.0f)), UiColor(26, 32, 42), 180);
    ui::draw_aa_arc(it, static_cast<float>(dial_cx), static_cast<float>(dial_cy),
                    r_arc, std::max(2.6f, canvas_f(4.0f)), sec_prog, ctx.theme_primary, 240);
    const float s_angle = sec_prog * (2.0f * PI_F);
    const float tip_x = static_cast<float>(dial_cx) + r_arc * std::sin(s_angle);
    const float tip_y = static_cast<float>(dial_cy) - r_arc * std::cos(s_angle);
    ui::draw_aa_disc(it, tip_x, tip_y, std::max(3.2f, canvas_f(4.6f)), ctx.col_white, 245);
  }

  char date_buf[32];
  ctx.now.strftime(date_buf, sizeof(date_buf), "%a, %b %d");
  char dig_buf[16], ap_str[8] = "";
  format_time_hhmm(ctx.now.hour, ctx.now.minute, prefs.is_24h_format,
                   dig_buf, sizeof(dig_buf), ap_str);
  char sub_buf[32];
  format_clock_sec_subline(ctx.now.second, prefs.is_24h_format,
                           prefs.show_clock_seconds, ap_str, sub_buf, sizeof(sub_buf));

  const UiColor time_col = (mode == ClockRenderMode::Screensaver) ? UiColor(232, 236, 242) : ctx.col_white;
  if (is_wide) {
    fast_print(it, dial_cx, dial_cy - dp_px(6), ctx.font_time, time_col, UiTextAlign::CENTER, dig_buf);
    if (sub_buf[0] != '\0') {
      fast_print(it, dial_cx, dial_cy + dp_px(44), ctx.font_small, ctx.theme_secondary,
                 UiTextAlign::CENTER, sub_buf);
    }
    const int right_cx = (SCREEN_W * 74) / 100 + ox;
    draw_complication_side_stack(it, ctx, right_cx, dial_cy, date_buf, nullptr, comp, ctx.theme_primary);
  } else {
    fast_print(it, dial_cx, dial_cy - (r_dial * 38) / 100, ctx.font_date, ctx.theme_primary,
               UiTextAlign::CENTER, date_buf);
    fast_print(it, dial_cx, dial_cy - dp_px(6), ctx.font_time, time_col,
               UiTextAlign::CENTER, dig_buf);
    int bot_y = dial_cy + (r_dial * 24) / 100;
    if (sub_buf[0] != '\0') {
      fast_print(it, dial_cx, bot_y, ctx.font_small, ctx.theme_secondary,
                 UiTextAlign::CENTER, sub_buf);
      bot_y += dp_px(24);
    }
    draw_complication_strip(it, ctx, dial_cx, bot_y, comp, ctx.col_slate, ctx.col_gold, false);
  }
}

// ==============================================================================
// FACE 3: Chronograph (Precision SDF horology on ALL panel shapes; D-090 lifted)
// ==============================================================================
LATTER_CF_NOINLINE void render_face_chronograph(Rgb565Surface &it, const UiFrameContext &ctx,
                             ClockRenderMode /*mode*/, int ox, int oy,
                             const ClockComplicationData &comp) {
  frame_base(it, ctx.col_bg);
  const auto &rs = ctx.state();
  const auto &prefs = ctx.prefs();
  const bool is_wide = (SCREEN_W * 100 >= SCREEN_H * 135);
  const int dial_cx = (is_wide ? ((SCREEN_W * 34) / 100) : ctx.cx) + ox;
  const int dial_cy = ctx.cy + oy;
  const int r_dial = is_wide ? std::min((SCREEN_H * 44) / 100, (SCREEN_W * 28) / 100)
                             : canvas_px(222);
  const float r_scale = static_cast<float>(r_dial) / 224.0f;

  // Recessed outer bezel rim + subtle inner track
  ui::draw_aa_ring(it, static_cast<float>(dial_cx), static_cast<float>(dial_cy),
                   static_cast<float>(r_dial) - 1.5f, 1.8f, UiColor(46, 54, 66), 210);
  ui::draw_aa_ring(it, static_cast<float>(dial_cx), static_cast<float>(dial_cy),
                   static_cast<float>(r_dial) * 0.72f, 1.0f, UiColor(26, 30, 38), 160);

  ui::render_analog_chapter_ring(it, dial_cx, dial_cy, r_dial,
                                 ctx.col_white, ctx.col_slate, ctx.col_gray, true);

  if (!ctx.now.is_valid()) {
    fast_print(it, dial_cx, dial_cy + static_cast<int>(76.0f * r_scale), ctx.font_date,
               ctx.col_slate, UiTextAlign::CENTER, kUnknownGlyph);
    ui::render_center_arbor_aa(it, dial_cx, dial_cy, ctx.col_white, ctx.col_red, ctx.col_dark_gray);
    return;
  }

  const int hour = ctx.now.hour;
  const int min = ctx.now.minute;
  const int sec = ctx.now.second;
  const uint32_t latest_in = std::max(last_user_touch_ms(), last_screen_wake_ms());
  const bool motion_power = rs.hw_usb_connected || rs.showcase.is_active(ctx.now_ms) ||
                            (LATTER_IS_STATIONARY != 0) || !LATTER_HAS_BATTERY;
  const bool smooth_on =
      clock_smooth_sweep_active(motion_power, ctx.now_ms, latest_in,
                                static_cast<uint8_t>(ClockFaceStyle::Chronograph),
                                prefs.show_clock_seconds);
  const float sec_f = smooth_second_with_frac(sec, ctx.now_ms, smooth_on);

  char date_buf[32];
  ctx.now.strftime(date_buf, sizeof(date_buf), "%a, %b %d");
  char time_buf[24];
  format_hhmm_clock_to(hour, min, prefs.is_24h_format, time_buf, sizeof(time_buf));

  if (is_wide) {
    // Sub-dial date aperture at 6 o'clock + full right-hand complication column
    char day_badge[16];
    ctx.now.strftime(day_badge, sizeof(day_badge), "%a %d");
    fast_print(it, dial_cx, dial_cy + static_cast<int>(84.0f * r_scale), ctx.font_small,
               ctx.theme_primary, UiTextAlign::CENTER, day_badge);
    const int right_cx = (SCREEN_W * 74) / 100 + ox;
    draw_complication_side_stack(it, ctx, right_cx, dial_cy, date_buf, time_buf, comp, ctx.theme_primary);
  } else {
    fast_print(it, dial_cx, dial_cy - static_cast<int>(108.0f * r_scale), ctx.font_small,
               ctx.theme_primary, UiTextAlign::CENTER, date_buf);
    fast_print(it, dial_cx, dial_cy + static_cast<int>(74.0f * r_scale), ctx.font_small,
               ctx.col_slate, UiTextAlign::CENTER, time_buf);
    if (comp.has_weather || comp.has_alarm) {
      const int comp_y = dial_cy + static_cast<int>(112.0f * r_scale);
      if (comp.has_alarm && !comp.has_weather) {
        draw_complication_strip(it, ctx, dial_cx, comp_y, comp, ctx.col_slate, ctx.col_gold, false);
      } else if (comp.has_weather) {
        ClockComplicationData w_only{};
        w_only.has_weather = true;
        w_only.weather_mdi = comp.weather_mdi;
        std::snprintf(w_only.weather_text, sizeof(w_only.weather_text), "%s", comp.weather_text);
        draw_complication_strip(it, ctx, dial_cx, comp_y, w_only, ctx.col_slate, ctx.col_gold, false);
      }
    }
  }

  // Hands
  const float h_angle = (static_cast<float>(hour % 12) + static_cast<float>(min) / 60.0f + sec_f / 3600.0f) *
                        (2.0f * PI_F / 12.0f);
  const float m_angle = (static_cast<float>(min) + sec_f / 60.0f) * (2.0f * PI_F / 60.0f);
  const float s_angle = (sec_f / 60.0f) * (2.0f * PI_F);
  const float cx_f = static_cast<float>(dial_cx) + 0.5f;
  const float cy_f = static_cast<float>(dial_cy) + 0.5f;

  ui::draw_aa_tapered_hand(it, cx_f, cy_f, h_angle,
                           16.0f * r_scale, 94.0f * r_scale,
                           std::max(5.5f, 8.2f * r_scale), std::max(2.2f, 3.4f * r_scale),
                           ctx.col_white, ctx.theme_primary, true, true);

  ui::draw_aa_tapered_hand(it, cx_f, cy_f, m_angle,
                           20.0f * r_scale, 152.0f * r_scale,
                           std::max(4.4f, 6.2f * r_scale), std::max(1.8f, 2.5f * r_scale),
                           ctx.col_slate, ctx.col_white, true, true);

  if (prefs.show_clock_seconds) {
    const float sin_s = std::sin(s_angle);
    const float cos_s = std::cos(s_angle);
    const float tip_x  = cx_f + 172.0f * r_scale * sin_s;
    const float tip_y  = cy_f - 172.0f * r_scale * cos_s;
    const float tail_x = cx_f - 32.0f * r_scale * sin_s;
    const float tail_y = cy_f + 32.0f * r_scale * cos_s;
    const float tail_r = std::max(2.8f, 4.0f * r_scale);
    ui::draw_aa_line(it, tail_x + 1.0f, tail_y + 1.5f, tip_x + 1.0f, tip_y + 1.5f,
                     std::max(1.5f, 2.0f * r_scale), kChromeShadow, 128);
    ui::draw_aa_disc(it, tail_x + 1.0f, tail_y + 1.5f, tail_r, kChromeShadow, 128);
    ui::draw_aa_line(it, tail_x, tail_y, tip_x, tip_y,
                     std::max(1.8f, 2.1f * r_scale), ctx.col_red);
    ui::draw_aa_disc(it, tail_x, tail_y, tail_r, ctx.col_red);
  }

  ui::render_center_arbor_aa(it, dial_cx, dial_cy, ctx.col_white, ctx.col_red, ctx.col_dark_gray);
}

// ==============================================================================
// FACE 4: Poster Stack (Editorial two-line stacked HH / MM with accent rule)
// ==============================================================================
LATTER_CF_NOINLINE void render_face_poster_stack(Rgb565Surface &it, const UiFrameContext &ctx,
                              ClockRenderMode mode, int ox, int oy,
                              const ClockComplicationData &comp) {
  frame_base(it, UiColor(6, 8, 12));
  const auto &prefs = ctx.prefs();
  const bool is_wide = (SCREEN_W * 100 >= SCREEN_H * 135);
  const int cx = ctx.cx + ox;
  const int cy = ctx.cy + oy;

  if (!ctx.now.is_valid()) {
    fast_print(it, cx, cy, ctx.font_ambient_time, ctx.col_slate, UiTextAlign::CENTER, kUnknownGlyph);
    return;
  }

  const int disp_h = prefs.is_24h_format ? ctx.now.hour : ((ctx.now.hour % 12 == 0) ? 12 : (ctx.now.hour % 12));
  char h_buf[8], m_buf[8], date_buf[32], sub_buf[32];
  std::snprintf(h_buf, sizeof(h_buf), "%02d", disp_h);
  std::snprintf(m_buf, sizeof(m_buf), "%02d", ctx.now.minute);
  ctx.now.strftime(date_buf, sizeof(date_buf), "%A, %b %d");
  const char *ap_str = prefs.is_24h_format ? "" : ((ctx.now.hour >= 12) ? "PM" : "AM");
  format_clock_sec_subline(ctx.now.second, prefs.is_24h_format,
                           prefs.show_clock_seconds && (mode == ClockRenderMode::ActiveApp),
                           ap_str, sub_buf, sizeof(sub_buf));

  const int stack_cx = is_wide ? ((SCREEN_W * 35) / 100 + ox) : cx;
  const int line_gap = std::max(dp_px(54), (kAutoFonts.ambient_time * 88) / 100);
  const int h_y = cy - line_gap / 2 - (is_wide ? 0 : dp_px(10));
  const int m_y = cy + line_gap / 2 - (is_wide ? 0 : dp_px(10));

  // Editorial vertical accent bar beside the stacked numerals
  const int bar_h = line_gap + (kAutoFonts.ambient_time * 68) / 100;
  const int bar_w = std::max(3, dp_px(5));
  const int bar_x = stack_cx - std::max(dp_px(64), (kAutoFonts.ambient_time * 74) / 100);
  fill_round_rect_aa(it, bar_x, (h_y + m_y) / 2 - bar_h / 2, bar_w, bar_h,
                     static_cast<float>(bar_w) * 0.5f, ctx.theme_primary);

  fast_print(it, stack_cx + dp_px(6), h_y, ctx.font_ambient_time, ctx.col_white,
             UiTextAlign::CENTER, h_buf);
  fast_print(it, stack_cx + dp_px(6), m_y, ctx.font_ambient_time, ctx.theme_primary,
             UiTextAlign::CENTER, m_buf);

  if (is_wide) {
    const int right_cx = (SCREEN_W * 72) / 100 + ox;
    draw_complication_side_stack(it, ctx, right_cx, cy, date_buf, sub_buf, comp, ctx.col_white);
  } else {
    const int top_y = std::max(dp_px(30), h_y - kAutoFonts.ambient_time / 2 - dp_px(24));
    fast_print(it, cx, top_y, ctx.font_small, ctx.col_slate, UiTextAlign::CENTER, date_buf);
    int bot_y = m_y + kAutoFonts.ambient_time / 2 + dp_px(22);
    if (sub_buf[0] != '\0') {
      fast_print(it, cx, bot_y, ctx.font_small, ctx.theme_secondary, UiTextAlign::CENTER, sub_buf);
      bot_y += dp_px(24);
    }
    if (bot_y < SCREEN_H - dp_px(22)) {
      draw_complication_strip(it, ctx, cx, bot_y, comp, ctx.col_slate, ctx.col_gold, false);
    }
  }
}

// ==============================================================================
// FACE 5: Nixie Glow (Warm amber vacuum-tube cathodes + glass capsule highlights)
// ==============================================================================
LATTER_CF_NOINLINE void render_face_nixie_glow(Rgb565Surface &it, const UiFrameContext &ctx,
                            ClockRenderMode mode, int ox, int oy,
                            const ClockComplicationData &comp) {
  frame_base(it, UiColor(9, 6, 4));
  const auto &prefs = ctx.prefs();
  const int cx = ctx.cx + ox;
  const int cy = ctx.cy + oy;

  if (!ctx.now.is_valid()) {
    fast_print(it, cx, cy, ctx.font_time, UiColor(255, 140, 48), UiTextAlign::CENTER, kUnknownGlyph);
    return;
  }

  const int disp_h = prefs.is_24h_format ? ctx.now.hour : ((ctx.now.hour % 12 == 0) ? 12 : (ctx.now.hour % 12));
  const char d[4] = {
      static_cast<char>('0' + (disp_h / 10)),
      static_cast<char>('0' + (disp_h % 10)),
      static_cast<char>('0' + (ctx.now.minute / 10)),
      static_cast<char>('0' + (ctx.now.minute % 10)),
  };

  const int safe_w = SCREEN_W - 2 * bezel_x_inset_for(cy, SCREEN_W, SCREEN_H,
                                                      LATTER_CORNER_R, LATTER_ROUND_DISPLAY) - dp_px(20);
  const int colon_gap = std::max(14, dp_px(22));
  const int tube_gap = std::max(5, dp_px(8));
  const int tube_w = std::clamp<int>((safe_w - colon_gap - tube_gap * 2) / 4, dp_px(48), dp_px(116));
  const int tube_h = std::clamp<int>((tube_w * 155) / 100, dp_px(82), std::min(dp_px(192), (SCREEN_H * 46) / 100));
  const float tube_r = static_cast<float>(tube_w) * 0.44f;
  const int total_w = tube_w * 4 + tube_gap * 2 + colon_gap;
  const int start_x = cx - total_w / 2;
  const int tube_y0 = cy - tube_h / 2 - dp_px(4);

  const UiFontView tube_font = (tube_w >= (kAutoFonts.ambient_time * 72) / 100 &&
                                tube_h >= kAutoFonts.ambient_time + dp_px(24))
                                   ? ctx.font_ambient_time
                                   : ctx.font_time;

  const UiColor glass_top(26, 18, 13);
  const UiColor glass_bot(14, 9, 6);
  const UiColor rim_col(94, 62, 38);
  const UiColor halo_col(160, 56, 8);
  const UiColor glow_col(255, 136, 36);
  const UiColor hot_col(255, 224, 152);
  const UiColor mesh_col(42, 24, 14);

  const int xs[4] = {
      start_x,
      start_x + tube_w + tube_gap,
      start_x + tube_w * 2 + tube_gap + colon_gap,
      start_x + tube_w * 3 + tube_gap * 2 + colon_gap,
  };

  // Brass base plinth beneath all 4 tubes
  const int plinth_y = tube_y0 + tube_h + dp_px(4);
  const int plinth_h = std::max(6, dp_px(9));
  fill_round_rect_aa(it, start_x - dp_px(6), plinth_y, total_w + dp_px(12), plinth_h,
                     3.0f, UiColor(78, 56, 30), UiColor(36, 24, 12));

  for (int i = 0; i < 4; ++i) {
    const int tx = xs[i];
    const int tcx = tx + tube_w / 2;
    const int tcy = tube_y0 + tube_h / 2;
    fill_round_rect_aa(it, tx, tube_y0, tube_w, tube_h, tube_r, glass_top, glass_bot);

    // Subtle cathode mesh lines inside the glass envelope
    for (int my = tube_y0 + dp_px(16); my < tube_y0 + tube_h - dp_px(14); my += dp_px(9)) {
      fast_hline_blend(it, tx + dp_px(8), tube_w - dp_px(16), my, mesh_col, 96);
    }

    // Warm orange radial discharge glow behind the filament digit
    ui::draw_aa_disc(it, static_cast<float>(tcx), static_cast<float>(tcy),
                     static_cast<float>(tube_w) * 0.46f, halo_col, 68);
    ui::draw_aa_disc(it, static_cast<float>(tcx), static_cast<float>(tcy),
                     static_cast<float>(tube_w) * 0.28f, glow_col, 72);

    // Multi-pass glowing Nixie numeral (amber halo + hot filament core)
    char ch_s[2] = {d[i], '\0'};
    fast_print(it, tcx - 1, tcy, tube_font, halo_col, UiTextAlign::CENTER, ch_s);
    fast_print(it, tcx + 1, tcy, tube_font, halo_col, UiTextAlign::CENTER, ch_s);
    fast_print(it, tcx, tcy + 1, tube_font, glow_col, UiTextAlign::CENTER, ch_s);
    fast_print(it, tcx, tcy, tube_font, hot_col, UiTextAlign::CENTER, ch_s);

    // Glass dome specular highlight + rim
    fast_vline(it, tx + std::max(4, tube_w / 6), tube_y0 + static_cast<int>(tube_r),
               std::max(8, tube_h - 2 * static_cast<int>(tube_r)), UiColor(72, 54, 42));
    stroke_round_rect_aa(it, tx, tube_y0, tube_w, tube_h, tube_r, rim_col, UiColor(42, 26, 16), 1);
  }

  // Glowing neon colon bulbs between hours and minutes
  const int col_x = xs[1] + tube_w + colon_gap / 2;
  const int dot_dy = std::max(10, tube_h / 6);
  const float dot_r = std::max(2.6f, dp_f(3.6f));
  const bool show_live_sec = prefs.show_clock_seconds && (mode == ClockRenderMode::ActiveApp);
  const bool blink_hi = !show_live_sec || ((ctx.now.second & 1) == 0);
  const int bulb_a = blink_hi ? 240 : 120;
  ui::draw_aa_disc(it, static_cast<float>(col_x), static_cast<float>(cy - dot_dy - dp_px(4)), dot_r * 2.1f, halo_col, bulb_a / 3);
  ui::draw_aa_disc(it, static_cast<float>(col_x), static_cast<float>(cy - dot_dy - dp_px(4)), dot_r, hot_col, bulb_a);
  ui::draw_aa_disc(it, static_cast<float>(col_x), static_cast<float>(cy + dot_dy - dp_px(4)), dot_r * 2.1f, halo_col, bulb_a / 3);
  ui::draw_aa_disc(it, static_cast<float>(col_x), static_cast<float>(cy + dot_dy - dp_px(4)), dot_r, hot_col, bulb_a);

  // Date above & complications/seconds below in warm amber-copper palette
  char date_buf[32];
  ctx.now.strftime(date_buf, sizeof(date_buf), "%a, %b %d");
  const int hdr_y = std::max(dp_px(26), tube_y0 - dp_px(24));
  fast_print(it, cx, hdr_y, ctx.font_date, UiColor(220, 150, 84), UiTextAlign::CENTER, date_buf);

  int bot_y = plinth_y + plinth_h + dp_px(22);
  if (show_live_sec || !prefs.is_24h_format) {
    char sub_buf[32];
    const char *ap_str = prefs.is_24h_format ? "" : ((ctx.now.hour >= 12) ? "PM" : "AM");
    format_clock_sec_subline(ctx.now.second, prefs.is_24h_format,
                             show_live_sec, ap_str, sub_buf, sizeof(sub_buf));
    if (sub_buf[0] != '\0') {
      fast_print(it, cx, bot_y, ctx.font_small, UiColor(186, 128, 76), UiTextAlign::CENTER, sub_buf);
      bot_y += dp_px(24);
    }
  }
  if (bot_y < SCREEN_H - dp_px(20)) {
    draw_complication_strip(it, ctx, cx, bot_y, comp, UiColor(214, 168, 122), UiColor(255, 178, 72), false);
  }
}

// ==============================================================================
// FACE 6: Word Clock (11x10 illuminated letter matrix + 4 minute pips; 0 FPS)
// ==============================================================================
LATTER_CF_NOINLINE void render_face_word_clock(Rgb565Surface &it, const UiFrameContext &ctx,
                            ClockRenderMode /*mode*/, int ox, int oy,
                            const ClockComplicationData &comp) {
  frame_base(it, UiColor(7, 9, 13));
  static constexpr const char *kRows[10] = {
      "ITLISASAMPM",
      "ACQUARTERDC",
      "TWENTYFIVEX",
      "HALFSTENFTO",
      "PASTERUNINE",
      "ONESIXTHREE",
      "FOURFIVETWO",
      "EIGHTELEVEN",
      "SEVENTWELVE",
      "TENSEOCLOCK",
  };

  uint16_t lit[10]{};
  auto mark = [&](int r, int c0, int len) {
    if (r < 0 || r >= 10) return;
    for (int i = 0; i < len; ++i) {
      const int c = c0 + i;
      if (c >= 0 && c < 11) lit[r] |= static_cast<uint16_t>(1U << c);
    }
  };

  int rem_min = 0;
  if (ctx.now.is_valid()) {
    mark(0, 0, 2);  // IT
    mark(0, 3, 2);  // IS
    const int m = ctx.now.minute;
    const int m5 = (m / 5) * 5;
    rem_min = m % 5;
    int disp_h = ctx.now.hour % 12;
    if (m5 >= 35) disp_h = (disp_h + 1) % 12;
    if (disp_h == 0) disp_h = 12;

    switch (m5) {
      case 5:  mark(2, 6, 4); mark(4, 0, 4); break;                    // FIVE PAST
      case 10: mark(3, 5, 3); mark(4, 0, 4); break;                    // TEN PAST
      case 15: mark(1, 2, 7); mark(4, 0, 4); break;                    // QUARTER PAST
      case 20: mark(2, 0, 6); mark(4, 0, 4); break;                    // TWENTY PAST
      case 25: mark(2, 0, 10); mark(4, 0, 4); break;                   // TWENTYFIVE PAST
      case 30: mark(3, 0, 4); mark(4, 0, 4); break;                    // HALF PAST
      case 35: mark(2, 0, 10); mark(3, 9, 2); break;                   // TWENTYFIVE TO
      case 40: mark(2, 0, 6); mark(3, 9, 2); break;                    // TWENTY TO
      case 45: mark(1, 2, 7); mark(3, 9, 2); break;                    // QUARTER TO
      case 50: mark(3, 5, 3); mark(3, 9, 2); break;                    // TEN TO
      case 55: mark(2, 6, 4); mark(3, 9, 2); break;                    // FIVE TO
      default: mark(9, 5, 6); break;                                   // OCLOCK
    }
    switch (disp_h) {
      case 1:  mark(5, 0, 3); break;
      case 2:  mark(6, 8, 3); break;
      case 3:  mark(5, 6, 5); break;
      case 4:  mark(6, 0, 4); break;
      case 5:  mark(6, 4, 4); break;
      case 6:  mark(5, 3, 3); break;
      case 7:  mark(8, 0, 5); break;
      case 8:  mark(7, 0, 5); break;
      case 9:  mark(4, 7, 4); break;
      case 10: mark(9, 0, 3); break;
      case 11: mark(7, 5, 6); break;
      case 12: mark(8, 5, 6); break;
      default: break;
    }
  }

  const bool is_wide = (SCREEN_W * 100 >= SCREEN_H * 135);
  const int grid_cx = (is_wide ? ((SCREEN_W * 35) / 100) : ctx.cx) + ox;
  const int grid_cy = ctx.cy + oy - (is_wide ? 0 : dp_px(6));
  const int max_grid = is_wide
                           ? std::min((SCREEN_H * 78) / 100, (SCREEN_W * 52) / 100)
                           : (LATTER_ROUND_DISPLAY ? ((SCREEN_MIN_DIM * 62) / 100)
                                                   : ((SCREEN_MIN_DIM * 76) / 100));
  const int cell_w = std::max(16, max_grid / 11);
  const int cell_h = std::max(16, max_grid / 10);
  const int grid_w = cell_w * 11;
  const int grid_h = cell_h * 10;
  const int x0 = grid_cx - grid_w / 2;
  const int y0 = grid_cy - grid_h / 2;

  const UiFontView cell_font = (cell_h >= kAutoFonts.small + 4) ? ctx.font_small : ctx.font_micro;
  const UiColor off_col(36, 42, 50);
  const UiColor on_col = ctx.col_white;
  const UiColor glow_col = ctx.theme_primary;

  for (int r = 0; r < 10; ++r) {
    const int py = y0 + r * cell_h + cell_h / 2;
    for (int c = 0; c < 11; ++c) {
      const int px = x0 + c * cell_w + cell_w / 2;
      const bool active = ((lit[r] & static_cast<uint16_t>(1U << c)) != 0U);
      char ch[2] = {kRows[r][c], '\0'};
      if (active) {
        ui::draw_aa_disc(it, static_cast<float>(px), static_cast<float>(py),
                         static_cast<float>(cell_w) * 0.44f, glow_col, 42);
      }
      fast_print(it, px, py, cell_font, active ? on_col : off_col, UiTextAlign::CENTER, ch);
    }
  }

  // 4 minute-remainder indicator pips centered below the matrix
  const int pip_y = y0 + grid_h + dp_px(12);
  const int pip_sp = std::max(10, dp_px(14));
  const float pip_r = std::max(2.2f, dp_f(3.0f));
  for (int i = 0; i < 4; ++i) {
    const float px = static_cast<float>(grid_cx) + (static_cast<float>(i) - 1.5f) * static_cast<float>(pip_sp);
    ui::draw_aa_disc(it, px, static_cast<float>(pip_y), pip_r,
                     (i < rem_min) ? ctx.theme_primary : UiColor(40, 46, 54), 240);
  }

  char date_buf[32] = "";
  if (ctx.now.is_valid()) ctx.now.strftime(date_buf, sizeof(date_buf), "%a, %b %d");

  if (is_wide) {
    const int right_cx = (SCREEN_W * 76) / 100 + ox;
    draw_complication_side_stack(it, ctx, right_cx, grid_cy, date_buf, nullptr, comp, ctx.theme_primary);
  } else if (pip_y + dp_px(22) < SCREEN_H - dp_px(12)) {
    draw_complication_strip(it, ctx, grid_cx, pip_y + dp_px(22), comp, ctx.col_slate, ctx.col_gold, false);
  }
}

// ==============================================================================
// FACE 7: Live Weather (Menu-less Home Screen with real weather_sky_fx wallpaper)
// ==============================================================================
LATTER_CF_NOINLINE void render_face_live_weather(Rgb565Surface &it, const UiFrameContext &ctx,
                              ClockRenderMode mode, int ox, int oy,
                              const ClockComplicationData &comp) {
  const auto &rs = ctx.state();
  const auto &prefs = ctx.prefs();
  const auto &ws = weather_state();

  const bool sim_on = (!ctx.weather_sim_opt.empty() && ctx.weather_sim_opt != "Live (Home Assistant)");
  std::string cond = ws.condition;
  bool is_night = (ws.sun_state == "below_horizon" || cond == "clear-night" ||
                   cond == "clearnight" || cond.find("night") != std::string::npos);
  apply_weather_sim_override(ctx.weather_sim_opt, cond, is_night);
  const std::string cond_title = format_weather_title(cond);
  const bool sun_ready = (!ws.sun_state.empty() && ws.sun_state != "unknown" && ws.sun_state != "unavailable");
  const bool weather_ready = ((!std::isnan(ws.temperature) && sun_ready) || sim_on) && (cond_title != "Unavailable");

  if (weather_ready) {
    double moon_cycle = 0.5;
    bool moon_known = true;
    if (is_night) {
      moon_known = compute_synodic_moon_phase(
          ctx.now.is_valid(), ctx.now.is_valid() ? ctx.now.timestamp : 0LL,
          ws.moon_phase, moon_cycle, nullptr, nullptr);
    }
    const bool show_cel = (is_night ? ctx.home_moon_phase : ctx.home_sun_arc) &&
                          weather_condition_shows_celestial(cond, is_night) &&
                          (!is_night || moon_known);
    backdrop_active() = true;
    render_weather_motion_wallpaper(it, ctx.cx, ctx.cy, ctx.now_ms, cond, is_night,
                                    moon_cycle, layout().celestial_x, layout().celestial_y,
                                    rs.hw_accel_x, rs.hw_accel_y, show_cel);
  } else {
    const bool dns_known = has_known_day_night_phase(ws.sun_state, ctx.now.is_valid(), ctx.now.hour);
    const bool dns_night = dns_known && resolve_day_night_sky_is_night(ws.sun_state, ctx.now.is_valid(), ctx.now.hour);
    if (dns_known) {
      render_neutral_day_night_sky_base(it, ctx.cx, ctx.cy, dns_night);
    } else {
      frame_base(it, ctx.col_bg);
    }
  }

  const int cx = ctx.cx + ox;
  const int cy = ctx.cy + oy;
  const UiFontView time_font = (mode == ClockRenderMode::Screensaver) ? ctx.font_ambient_time : ctx.font_time;
  const int time_h = (mode == ClockRenderMode::Screensaver) ? kAutoFonts.ambient_time : kAutoFonts.time;

  const bool has_bd = backdrop_active();
  if (!ctx.now.is_valid()) {
    ui::shadow_print(it, cx, cy, time_font, ctx.col_white, UiTextAlign::CENTER, kUnknownGlyph, has_bd);
    return;
  }

  const int time_cy = cy - dp_px(10);
  const int date_cy = time_cy - (time_h / 2) - (kAutoFonts.date / 2) - dp_px(14);
  char date_buf[32];
  ctx.now.strftime(date_buf, sizeof(date_buf), "%a, %b %d");
  ui::shadow_print(it, cx, date_cy, ctx.font_date, UiColor(236, 242, 248), UiTextAlign::CENTER, date_buf, has_bd);

  char dig_buf[16], ap_str[8] = "";
  format_time_hhmm(ctx.now.hour, ctx.now.minute, prefs.is_24h_format,
                   dig_buf, sizeof(dig_buf), ap_str);
  ui::shadow_print(it, cx, time_cy, time_font, ctx.col_white, UiTextAlign::CENTER, dig_buf, has_bd);

  // Weather readout below time (unified Home Day gold / Night Ice Blue D-107 / D-093)
  int next_y = time_cy + (time_h / 2) + dp_px(26);
  if (weather_ready) {
    char w_buf[48];
    const int temp_i = !std::isnan(ws.temperature) ? static_cast<int>(std::lround(ws.temperature)) : 72;
    std::snprintf(w_buf, sizeof(w_buf), "%d°  •  %s", temp_i, cond_title.c_str());
    const UiColor fg_wx = is_night ? kChromeNightBlue : kChromeDayGold;
    if (is_night) {
      ui::glow_print(it, cx, next_y, ctx.font_date, fg_wx,
                     kChromeNightGlow, 48, UiTextAlign::CENTER, w_buf,
                     /*backdrop_shadow=*/has_bd);
    } else {
      ui::shadow_print(it, cx, next_y, ctx.font_date, fg_wx,
                       UiTextAlign::CENTER, w_buf, /*double_shadow=*/has_bd);
    }
    next_y += dp_px(30);
  }

  // Optional subtle armed-alarm pill
  if (comp.has_alarm && next_y < SCREEN_H - dp_px(24)) {
    ClockComplicationData a_only{};
    a_only.has_alarm = true;
    std::snprintf(a_only.alarm_text, sizeof(a_only.alarm_text), "%s", comp.alarm_text);
    draw_complication_strip(it, ctx, cx, next_y, a_only, ctx.col_white, ctx.col_gold, true);
  }
}

#undef LATTER_CF_NOINLINE

}  // namespace

bool is_split_flap_animating(uint32_t now_ms) noexcept {
  const auto &fs = split_flap_state();
  if (!fs.valid || fs.anim_start_ms == 0U) return false;
  return static_cast<uint32_t>(now_ms - fs.anim_start_ms) < kSplitFlapFlipMs;
}

bool clock_face_needs_live_anim(uint8_t face_idx,
                                const PersistedDevicePrefs &prefs,
                                const DeviceRuntimeState &rs,
                                uint32_t now_ms,
                                bool in_screensaver) noexcept {
  const bool sc_ss_override =
      rs.showcase.is_active(now_ms) &&
      rs.showcase.screensaver_style_override >= 0 &&
      rs.showcase.screensaver_style_override < static_cast<int>(kPrefOptsScreensaverStyle.size());
  if (in_screensaver && prefs.bedtime_active && !sc_ss_override) {
    return false;  // D-063: Bedtime Mode is strictly 0 FPS
  }
  const bool motion_power =
      rs.hw_usb_connected || rs.showcase.is_active(now_ms) ||
      (LATTER_IS_STATIONARY != 0) || !LATTER_HAS_BATTERY;
  const uint32_t latest_in = std::max(last_user_touch_ms(), last_screen_wake_ms());

  switch (static_cast<ClockFaceStyle>(face_idx)) {
    case ClockFaceStyle::SplitFlap:
      return is_split_flap_animating(now_ms);
    case ClockFaceStyle::HybridRing:
    case ClockFaceStyle::Chronograph:
      return clock_smooth_sweep_active(motion_power, now_ms, latest_in,
                                       face_idx, prefs.show_clock_seconds);
    case ClockFaceStyle::LiveWeather: {
      const std::string_view sim_opt(effective_weather_sim_cstr(device_prefs_state(), rs, now_ms));
      const auto &ws = weather_state();
      const bool has_motion = evaluate_sky_has_motion(sim_opt, ws.condition, ws.sun_state, now_ms);
      return weather_sky_motion_stepping(motion_power, now_ms, latest_in, has_motion);
    }
    case ClockFaceStyle::MinimalDigital:
    case ClockFaceStyle::PosterStack:
    case ClockFaceStyle::NixieGlow:
    case ClockFaceStyle::WordClock:
    default:
      return false;
  }
}

bool screensaver_clock_needs_anim_tick(const PersistedDevicePrefs &prefs,
                                       const DeviceRuntimeState &rs,
                                       uint32_t now_ms) noexcept {
  const uint8_t ss_face = effective_screensaver_clock_face(prefs, rs, now_ms);
  return clock_face_needs_live_anim(ss_face, prefs, rs, now_ms, true);
}

void render_clock_face(Rgb565Surface &it, const UiFrameContext &ctx,
                       uint8_t face_idx, ClockRenderMode mode) {
  // D-063: Bedtime Mode always renders dim 0-FPS Minimal Digital regardless of chosen face.
  const uint8_t eff_idx = (mode == ClockRenderMode::Bedtime)
                              ? static_cast<uint8_t>(ClockFaceStyle::MinimalDigital)
                              : ((face_idx < kPrefOptsClockFace.size()) ? face_idx : 0U);
  int ox = 0, oy = 0;
  compute_micro_orbit(ctx, mode, ox, oy);
  const ClockComplicationData comp = collect_complications(ctx, mode);

  switch (static_cast<ClockFaceStyle>(eff_idx)) {
    case ClockFaceStyle::SplitFlap:
      render_face_split_flap(it, ctx, mode, ox, oy, comp);
      break;
    case ClockFaceStyle::HybridRing:
      render_face_hybrid_ring(it, ctx, mode, ox, oy, comp);
      break;
    case ClockFaceStyle::Chronograph:
      render_face_chronograph(it, ctx, mode, ox, oy, comp);
      break;
    case ClockFaceStyle::PosterStack:
      render_face_poster_stack(it, ctx, mode, ox, oy, comp);
      break;
    case ClockFaceStyle::NixieGlow:
      render_face_nixie_glow(it, ctx, mode, ox, oy, comp);
      break;
    case ClockFaceStyle::WordClock:
      render_face_word_clock(it, ctx, mode, ox, oy, comp);
      break;
    case ClockFaceStyle::LiveWeather:
      render_face_live_weather(it, ctx, mode, ox, oy, comp);
      break;
    case ClockFaceStyle::MinimalDigital:
    default:
      render_face_minimal_digital(it, ctx, mode, ox, oy, comp);
      break;
  }
}

}  // namespace latter_ui
