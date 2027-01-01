#include "weather_sky_internal.h"
#include "ui_pages.h"
#include "ui_app_module.h"
#include "touch_dispatch_internal.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <string_view>

namespace latter_ui {
using namespace latter_core;

namespace {

void format_iso_time_to(const std::string &iso_str, bool is_24h, char *out, size_t out_sz);
const char *wind_bearing_to_cardinal(float deg);
std::string format_forecast_short_name(const std::string &c);
LATTER_NOINLINE void render_weather_sun_subpage(Rgb565Surface &it, const UiFrameContext &ctx);
LATTER_NOINLINE void render_weather_moon_subpage(Rgb565Surface &it, const UiFrameContext &ctx);

void portable_localtime(const time_t *t, struct tm *out) {
#if defined(_WIN32)
  localtime_s(out, t);
#else
  localtime_r(t, out);
#endif
}

void copy_trunc(char *dst, size_t dst_sz, std::string_view src) noexcept {
  if (dst == nullptr || dst_sz == 0U) return;
  const size_t n = std::min(src.size(), dst_sz - 1U);
  if (n > 0U) std::memcpy(dst, src.data(), n);
  dst[n] = '\0';
}

void copy_trunc_temp(char *dst, size_t dst_sz, std::string_view raw) noexcept {
  if (dst == nullptr || dst_sz == 0U) return;
  if (raw.empty() || raw == kUnknownGlyph) {
    copy_trunc(dst, dst_sz, kUnknownGlyph);
    return;
  }
  if (dst_sz <= 3U) {
    copy_trunc(dst, dst_sz, raw);
    return;
  }
  const size_t n = std::min(raw.size(), dst_sz - 3U);
  if (n > 0U) std::memcpy(dst, raw.data(), n);
  dst[n] = '\xC2';
  dst[n + 1U] = '\xB0';
  dst[n + 2U] = '\0';
}

// Parse integer temperature from forecast string (returns false if unavailable).
bool parse_forecast_temp_f(std::string_view s, bool is_celsius, float &out_f) noexcept {
  if (s.empty() || s == kUnknownGlyph) return false;
  char buf[16];
  copy_trunc(buf, sizeof(buf), s);
  char *endp = nullptr;
  const float v = std::strtof(buf, &endp);
  if (endp == buf || std::isnan(v)) return false;
  out_f = is_celsius ? (v * 1.8f + 32.0f) : v;
  return true;
}

// Extract local-day minutes [0..1439] from an ISO-8601 timestamp string.
bool parse_iso_local_minutes(const std::string &iso_str, int &out_min) noexcept {
  ParsedIsoTimestamp ts{};
  if (!parse_iso_timestamp_components(iso_str, ts)) return false;
  if (!ts.has_tz) {
    out_min = ts.hour * 60 + ts.minute;
    return true;
  }
  const LocalTzInfo tz = parse_local_tz_info(area_ctx_state().local_tz_info);
  if (tz.valid) {
    const int64_t loc_sec = ts.utc_epoch_sec + static_cast<int64_t>(tz.utc_offset_min) * 60LL;
    const int rem = static_cast<int>(((loc_sec % 86400LL) + 86400LL) % 86400LL);
    out_min = rem / 60;
    return true;
  }
  const time_t t = static_cast<time_t>(ts.utc_epoch_sec);
  struct tm tm_loc = {};
  portable_localtime(&t, &tm_loc);
  out_min = tm_loc.tm_hour * 60 + tm_loc.tm_min;
  return true;
}

void format_duration_hm(int mins, char *out, size_t out_sz) noexcept {
  const int m = std::max(0, mins);
  const int h = m / 60;
  const int rem = m % 60;
  if (h > 0) std::snprintf(out, out_sz, "%dh %02dm", h, rem);
  else std::snprintf(out, out_sz, "%dm", rem);
}

int measure_text_ink_w(UiFontView font, const char *txt, int &out_x0) {
  out_x0 = 0;
  if (font == nullptr || txt == nullptr || txt[0] == '\0') return 0;
  int ink_x0 = 0, ink_x1 = 0, th = 0, bl = 0;
  measure_text_ink_span(font, txt, ink_x0, ink_x1, th, bl);
  out_x0 = ink_x0;
  return std::max(0, ink_x1 - ink_x0);
}

void measure_mdi_ink_x(std::string_view slug, int size_px, int &out_x0, int &out_x1) noexcept {
  const MdiSpanListView sv = get_mdi_raster_spans(slug, size_px);
  if (sv.spans != nullptr && sv.count > 0U) {
    int mn = size_px;
    int mx = 0;
    for (uint16_t i = 0U; i < sv.count; ++i) {
      const int s0 = static_cast<int>(sv.spans[i].x0);
      const int s1 = static_cast<int>(sv.spans[i].x1);
      if (s0 < mn) mn = s0;
      if (s1 > mx) mx = s1;
    }
    if (mx > mn) {
      out_x0 = mn;
      out_x1 = mx;
      return;
    }
  }
  out_x0 = 0;
  out_x1 = size_px;
}

void forecast_glyph_ink_span(const std::string &c_name, int icon_r, bool night_glyph,
                             int &out_left_r, int &out_right_r) noexcept {
  const float sc = (icon_r > 0) ? (static_cast<float>(icon_r) / 13.0f) : dp_f(1.0f);
  auto S = [sc](float v) -> int { return std::max(2, static_cast<int>(std::lround(v * sc))); };
  if (c_name == "sunny" || c_name == "clear-day" || c_name == "clear" || c_name == "clearday" ||
      c_name == "clear-night" || c_name == "clearnight") {
    if (night_glyph) {
      out_left_r = S(8.2f);
      out_right_r = S(6.2f);
    } else {
      out_left_r = S(11.6f);
      out_right_r = S(11.6f);
    }
  } else if (c_name == "partlycloudy" || c_name == "partly-cloudy" || c_name == "mostlycloudy" ||
             c_name == "mostlysunny" || c_name == "partlysunny") {
    out_left_r = S(night_glyph ? 10.1f : 11.2f);
    out_right_r = S(10.8f);
  } else if (c_name == "windy" || c_name == "windy-variant" || c_name == "breezy") {
    out_left_r = S(9.0f);
    out_right_r = S(9.0f);
  } else if (c_name == "fog" || c_name == "foggy" || c_name == "mist" || c_name == "misty" || c_name == "haze") {
    out_left_r = S(9.5f);
    out_right_r = S(9.5f);
  } else if (c_name == "rainy" || c_name == "pouring" || c_name == "drizzle" || c_name == "heavy-rain" ||
             c_name == "snowy" || c_name == "snowy-rainy" || c_name == "sleet" || c_name == "hail" ||
             c_name == "lightning" || c_name == "lightning-rainy" || c_name == "thunderstorm") {
    out_left_r = S(9.1f);
    out_right_r = S(9.1f);
  } else {
    out_left_r = S(9.9f);
    out_right_r = S(9.9f);
  }
}

LATTER_NOINLINE void render_weather_sun_subpage(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &ws = weather_state();
  const auto &prefs = persisted_prefs();
  const auto ly = layout();
  const int cx = ctx.cx;
  const ContentBand band = ly.content_band(/*has_mode_bar=*/true);
  const bool has_bd_shadow = backdrop_active();
  const bool is_bright_sky = has_bd_shadow && (backdrop_strip_luma_at(band.cy) >= 96U);
  const UiColor col_sun_gold = has_bd_shadow ? kChromeDayGold : ctx.col_warm_gold;

  // Viewport-balanced Solar Dome & telemetry geometry (D-108 / D-128).
  const WeatherSunGeom sg = compute_weather_sun_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0,
      LATTER_PANEL_PPI, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  const int rise_set_y = sg.rise_set_y;
  const int tele_y = sg.tele_y;
  const int status_y = sg.status_y;
  const int arc_cy = sg.arc_cy;
  const int arc_r = sg.arc_r;

  // Timestamp-accurate solar progress (fallback to azimuth/elevation when timestamps absent).
  const bool above_horizon = !std::isnan(ws.sun_elevation)
                                 ? (ws.sun_elevation >= 0.0f)
                                 : (ws.sun_state == "above_horizon");
  int rise_min = -1, set_min = -1;
  const bool has_rise = parse_iso_local_minutes(ws.sun_next_rising, rise_min);
  const bool has_set = parse_iso_local_minutes(ws.sun_next_setting, set_min);
  const int now_min = ctx.now.is_valid() ? (ctx.now.hour * 60 + ctx.now.minute) : -1;

  float day_prog = 0.5f;
  int daylight_min = -1;
  if (has_rise && has_set) {
    daylight_min = (set_min >= rise_min) ? (set_min - rise_min) : (1440 - rise_min + set_min);
  }
  if (above_horizon) {
    if (has_rise && has_set && now_min >= 0 && daylight_min > 30) {
      const int elapsed = (now_min >= rise_min) ? (now_min - rise_min) : (1440 - rise_min + now_min);
      day_prog = std::clamp(static_cast<float>(elapsed) / static_cast<float>(daylight_min), 0.0f, 1.0f);
    } else if (!std::isnan(ws.sun_azimuth)) {
      day_prog = std::clamp((ws.sun_azimuth - 60.0f) / 240.0f, 0.04f, 0.96f);
    }
  } else {
    if (has_rise && has_set && now_min >= 0) {
      const int night_len = std::max(60, 1440 - std::max(60, daylight_min));
      const int since_set = (now_min >= set_min) ? (now_min - set_min) : (1440 - set_min + now_min);
      day_prog = std::clamp(static_cast<float>(since_set) / static_cast<float>(night_len), 0.0f, 1.0f);
    } else {
      day_prog = 0.0f;
    }
  }

  // Bold shadowed horizon line + AA E/W anchor dots + bold font_small E / W markers.
  const int hx0 = cx - arc_r;
  const int hx1 = cx + arc_r;
  const float hz_thick = std::max(2.0f, dp_f(2.2f));
  ui::draw_aa_line(it, static_cast<float>(hx0), static_cast<float>(arc_cy + 1),
                   static_cast<float>(hx1), static_cast<float>(arc_cy + 1),
                   hz_thick + 2.0f, kChromeShadow, 175);
  ui::draw_aa_line(it, static_cast<float>(hx0), static_cast<float>(arc_cy),
                   static_cast<float>(hx1), static_cast<float>(arc_cy),
                   hz_thick, kChromeSunHorizon, 235);
  const float anchor_r = std::max(3.5f, dp_f(4.0f));
  ui::draw_aa_disc(it, static_cast<float>(hx0), static_cast<float>(arc_cy), anchor_r + 1.5f, kChromeShadow, 180);
  ui::draw_aa_disc(it, static_cast<float>(hx0), static_cast<float>(arc_cy), anchor_r,
                   above_horizon ? kChromeSunArcGold : kChromeSunHorizon, 255);
  ui::draw_aa_disc(it, static_cast<float>(hx1), static_cast<float>(arc_cy), anchor_r + 1.5f, kChromeShadow, 180);
  ui::draw_aa_disc(it, static_cast<float>(hx1), static_cast<float>(arc_cy), anchor_r, kChromeSunHorizon, 240);

  const int ew_off = sg.ew_off;
  ui::shadow_print(it, hx0 - ew_off, arc_cy, ctx.font_small, ctx.col_white, UiTextAlign::CENTER, "E", true);
  ui::shadow_print(it, hx1 + ew_off, arc_cy, ctx.font_small, ctx.col_white, UiTextAlign::CENTER, "W", true);

  // Dual-state shadowed AA Solar Arc (thick glowing gold traversed + dashed silver remaining + subtle horizon glow).
  const float thick_trav = std::max(4.0f, dp_f(4.6f));
  const float thick_rem = std::max(2.4f, dp_f(2.8f));
  ui::draw_aa_solar_arc(it, static_cast<float>(cx), static_cast<float>(arc_cy),
                        static_cast<float>(arc_r),
                        above_horizon ? day_prog : 0.0f,
                        thick_trav, thick_rem,
                        kChromeSunArcGold, kChromeSunArcTrack, kChromeSunArcGlow,
                        /*draw_horizon_glow=*/above_horizon);

  // Scaled D-107 Radiant Sun Orb during daylight, or twilight/nadir beacon along horizon at night.
  if (above_horizon) {
    float s_th = 0.0f, c_th = 1.0f;
    fast_sincos(day_prog * PI_F, s_th, c_th);
    const int sx = cx - static_cast<int>(std::lround(static_cast<float>(arc_r) * c_th));
    const int sy = arc_cy - static_cast<int>(std::lround(static_cast<float>(arc_r) * s_th));
    const int orb_r = std::clamp(arc_r / 10, std::max(9, dp_px(10)), dp_px(22));
    render_radiant_sun_orb(it, sx, sy, orb_r, is_bright_sky);
  } else {
    const int bx = hx0 + static_cast<int>(std::lround(static_cast<float>(2 * arc_r) * day_prog));
    const int br = std::max(6, dp_px(7));
    ui::draw_aa_disc(it, static_cast<float>(bx), static_cast<float>(arc_cy), static_cast<float>(br + 3), kChromeShadow, 170);
    ui::draw_aa_ring(it, static_cast<float>(bx), static_cast<float>(arc_cy), static_cast<float>(br), 2.2f, kChromeSunNadir, 240);
    ui::draw_aa_disc(it, static_cast<float>(bx), static_cast<float>(arc_cy), static_cast<float>(std::max(2, br / 2)), ctx.col_white, 235);
  }

  // Elevation status + concise Daylight duration telemetry above Sunrise & Sunset (D-128).
  char status_buf[40];
  if (!std::isnan(ws.sun_elevation)) {
    std::snprintf(status_buf, sizeof(status_buf), "%s • %.0f°",
                  above_horizon ? "Above Horizon" : "Below Horizon",
                  std::roundf(ws.sun_elevation));
  } else {
    std::snprintf(status_buf, sizeof(status_buf), "%s", above_horizon ? "Above Horizon" : "Below Horizon");
  }
  ui::shadow_print(it, cx, status_y, ctx.font_small,
                   above_horizon ? col_sun_gold : kChromeSunNadir,
                   UiTextAlign::CENTER, status_buf, true);

  char tele_buf[40] = "";
  if (daylight_min > 0) {
    char d_hm[16];
    format_duration_hm(daylight_min, d_hm, sizeof(d_hm));
    std::snprintf(tele_buf, sizeof(tele_buf), "Daylight %s", d_hm);
  }
  if (tele_buf[0] != '\0') {
    const std::string fit_t = fit_text_to_width_font(tele_buf, ly.safe_span(tele_y, dp_px(16)), ctx.font_small);
    ui::shadow_print(it, cx, tele_y, ctx.font_small, ctx.col_white, UiTextAlign::CENTER, fit_t.c_str(), true);
  }

  char s_rise[24], s_set[24];
  format_iso_time_to(ws.sun_next_rising, prefs.is_24h(), s_rise, sizeof(s_rise));
  format_iso_time_to(ws.sun_next_setting, prefs.is_24h(), s_set, sizeof(s_set));

  const int avail_w = std::min(ly.max_content_w(480), ly.safe_span(rise_set_y, dp_px(16)));
  const int lbl_val_gap = dp_px(6);
  const int pair_gap = std::clamp(avail_w / 14, dp_px(14), dp_px(36));
  const char *rise_lbl = "Sunrise";
  const char *set_lbl = "Sunset";
  int rl_x0 = 0, rv_x0 = 0, sl_x0 = 0, sv_x0 = 0;
  int w_rl = measure_text_ink_w(ctx.font_small, rise_lbl, rl_x0);
  int w_rv = measure_text_ink_w(ctx.font_small, s_rise, rv_x0);
  int w_sl = measure_text_ink_w(ctx.font_small, set_lbl, sl_x0);
  int w_sv = measure_text_ink_w(ctx.font_small, s_set, sv_x0);
  int total_w = w_rl + lbl_val_gap + w_rv + pair_gap + w_sl + lbl_val_gap + w_sv;
  if (total_w > avail_w) {
    rise_lbl = "Rise";
    set_lbl = "Set";
    w_rl = measure_text_ink_w(ctx.font_small, rise_lbl, rl_x0);
    w_sl = measure_text_ink_w(ctx.font_small, set_lbl, sl_x0);
    total_w = w_rl + lbl_val_gap + w_rv + pair_gap + w_sl + lbl_val_gap + w_sv;
  }
  if (total_w > avail_w) {
    char combined[72];
    std::snprintf(combined, sizeof(combined), "Rise %s • Set %s", s_rise, s_set);
    const std::string fit_rs = fit_text_to_width_font(combined, avail_w, ctx.font_small);
    ui::shadow_print(it, cx, rise_set_y, ctx.font_small, col_sun_gold,
                     UiTextAlign::CENTER, fit_rs.c_str(), true);
  } else {
    const int x0 = cx - total_w / 2;
    const int x_rv = x0 + w_rl + lbl_val_gap;
    const int x_sl = x_rv + w_rv + pair_gap;
    const int x_sv = x_sl + w_sl + lbl_val_gap;
    ui::shadow_print(it, x0 - rl_x0,   rise_set_y, ctx.font_small, ctx.col_white, UiTextAlign::CENTER_LEFT, rise_lbl, true);
    ui::shadow_print(it, x_rv - rv_x0, rise_set_y, ctx.font_small, col_sun_gold,  UiTextAlign::CENTER_LEFT, s_rise,   true);
    ui::shadow_print(it, x_sl - sl_x0, rise_set_y, ctx.font_small, ctx.col_white, UiTextAlign::CENTER_LEFT, set_lbl,  true);
    ui::shadow_print(it, x_sv - sv_x0, rise_set_y, ctx.font_small, col_sun_gold,  UiTextAlign::CENTER_LEFT, s_set,    true);
  }
}

LATTER_NOINLINE void render_weather_moon_subpage(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &ws = weather_state();
  const auto ly = layout();
  const int cx = ctx.cx;
  double cycle = 0.5;
  int illum_pct = 0;
  std::string mp_label;
  const bool moon_known = compute_synodic_moon_phase(
      ctx.now.is_valid(), ctx.now.is_valid() ? ctx.now.timestamp : 0LL,
      ws.moon_phase, cycle, &illum_pct, &mp_label);
  if (!moon_known) {
    render_empty_state(it, cx, SCREEN_CY, "Waiting for the time or moon phase...", ctx.font_small, ctx.col_slate);
    return;
  }

  const ContentBand band = ly.content_band(/*has_mode_bar=*/true);
  const int tele_y = band.bot - std::max(dp_px(10), (kAutoFonts.small + 1) / 2);
  const int phase_y = tele_y - std::max(dp_px(26), (kAutoFonts.btn_bold + kAutoFonts.small) / 2 + dp_px(6));
  const int text_gap = std::max(dp_px(16), (kAutoFonts.btn_bold / 2) + dp_px(10));
  const int disc_top = band.top + dp_px(8);
  const int disc_span = std::max(64, (phase_y - text_gap) - disc_top);
  const int moon_cy = disc_top + disc_span / 2;
  const int max_moon_r = std::min(ly.safe_span(moon_cy, dp_px(20)) / 2, disc_span / 2);
  const int moon_r = std::clamp(max_moon_r, 34, std::max(dp_px(110), disc_span / 2));

  render_lunar_halo(it, cx, moon_cy, moon_r, false, cycle);
  render_lunar_disc(it, cx, moon_cy, moon_r, cycle);

  // Illumination & next Full/New Moon countdown (D-128: concise quick-glance telemetry).
  constexpr double kSynodicMonth = 29.530588853;
  const bool next_is_full = (cycle < 0.5);
  const double days_to_next = next_is_full ? ((0.5 - cycle) * kSynodicMonth) : ((1.0 - cycle) * kSynodicMonth);
  const int d_rem = std::max(0, static_cast<int>(std::lround(days_to_next)));

  char lit_buf[20];
  char next_buf[24];
  std::snprintf(lit_buf, sizeof(lit_buf), "%d%% Lit", illum_pct);
  if (d_rem == 0) {
    std::snprintf(next_buf, sizeof(next_buf), "%s Tonight", next_is_full ? "Full" : "New");
  } else {
    std::snprintf(next_buf, sizeof(next_buf), "%s in %dd", next_is_full ? "Full" : "New", d_rem);
  }

  const bool has_bd_shadow = backdrop_active();
  // Always use font_btn_bold (full Latin-1 glyph set; D-129 step down from font_date);
  // font_chrono_time is numeric-only and drops letters in "New Moon".
  const std::string fit_phase = fit_text_to_width_font(mp_label, ly.safe_span(phase_y, dp_px(16)), ctx.font_btn_bold);
  ui::glow_print(it, cx, phase_y, ctx.font_btn_bold, kChromeNightBlue,
                 kChromeNightGlow, 48, UiTextAlign::CENTER, fit_phase.c_str(),
                 /*backdrop_shadow=*/has_bd_shadow);

  const int avail_w = std::min(ly.max_content_w(480), ly.safe_span(tele_y, dp_px(16)));
  const int pair_gap = std::clamp(avail_w / 14, dp_px(14), dp_px(36));
  int lit_x0 = 0, nxt_x0 = 0;
  const int w_lit = measure_text_ink_w(ctx.font_small, lit_buf, lit_x0);
  const int w_nxt = measure_text_ink_w(ctx.font_small, next_buf, nxt_x0);
  const int total_w = w_lit + pair_gap + w_nxt;
  if (total_w > avail_w) {
    char combined[48];
    std::snprintf(combined, sizeof(combined), "%s  %s", lit_buf, next_buf);
    const std::string fit_tele = fit_text_to_width_font(combined, avail_w, ctx.font_small);
    ui::shadow_print(it, cx, tele_y, ctx.font_small, ctx.col_white, UiTextAlign::CENTER, fit_tele.c_str(), true);
  } else {
    const int x0 = cx - total_w / 2;
    const int x_nxt = x0 + w_lit + pair_gap;
    ui::shadow_print(it, x0 - lit_x0, tele_y, ctx.font_small, ctx.col_white,
                     UiTextAlign::CENTER_LEFT, lit_buf, true);
    ui::shadow_print(it, x_nxt - nxt_x0, tele_y, ctx.font_small, ctx.col_white,
                     UiTextAlign::CENTER_LEFT, next_buf, true);
  }
}

// ==============================================================================
// Weather Suite Formatters & Simulation Override
// ==============================================================================

void format_iso_time_to(const std::string &iso_str, bool is_24h, char *out, size_t out_sz) {
  if (out == nullptr || out_sz == 0U) return;
  ParsedIsoTimestamp ts{};
  if (!parse_iso_timestamp_components(iso_str, ts)) {
    std::snprintf(out, out_sz, "%s", kUnknownGlyph);
    return;
  }
  if (!ts.has_tz) {
    format_hhmm_clock_to(ts.hour, ts.minute, is_24h, out, out_sz);
    return;
  }
  const LocalTzInfo tz = parse_local_tz_info(area_ctx_state().local_tz_info);
  if (tz.valid) {
    (void)format_iso_time_with_offset(iso_str, is_24h, tz.utc_offset_min, out, out_sz);
    return;
  }
  const time_t t = static_cast<time_t>(ts.utc_epoch_sec);
  struct tm tm_loc = {};
  portable_localtime(&t, &tm_loc);
  format_hhmm_clock_to(tm_loc.tm_hour, tm_loc.tm_min, is_24h, out, out_sz);
}

const char *wind_bearing_to_cardinal(float deg) {
  if (std::isnan(deg)) return "";
  static constexpr const char *DIRS[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  const float norm = std::fmod(deg + 360.0f, 360.0f);
  const int idx = static_cast<int>(std::floor((norm + 22.5f) / 45.0f)) & 7;
  return DIRS[idx];
}

std::string format_forecast_short_name(const std::string &c) {
  if (c == "partlycloudy" || c == "partly-cloudy") return "P.Cloudy";
  if (c == "mostlycloudy" || c == "mostly-cloudy") return "M.Cloudy";
  if (c == "mostlysunny" || c == "mostly-sunny") return "M.Sunny";
  if (c == "partlysunny" || c == "partly-sunny") return "P.Sunny";
  if (c == "clear-night" || c == "clearnight") return "Clear";
  if (c == "sunny" || c == "clear-day" || c == "clearday" || c == "clear") return "Sunny";
  if (c == "rainy" || c == "pouring" || c == "heavy-rain" || c == "drizzle") return "Rain";
  if (c == "cloudy" || c == "overcast") return "Cloudy";
  if (c == "snowy") return "Snow";
  if (c == "lightning" || c == "lightning-rainy" || c == "thunderstorm") return "Storm";
  if (c == "snowy-rainy" || c == "sleet") return "Sleet";
  if (c == "windy" || c == "windy-variant" || c == "breezy") return "Windy";
  if (c == "fog" || c == "foggy") return "Fog";
  if (c == "mist" || c == "misty" || c == "haze") return "Mist";
  if (c == "hail") return "Hail";
  if (c.empty()) return kUnknownGlyph;
  std::string s = c;
  for (char &ch : s) {
    if (ch == '-' || ch == '_') ch = ' ';
  }
  s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
  return s;
}

}  // namespace

std::string format_weather_title(const std::string &c_in, bool is_night) {
  if (c_in.empty()) return "Unavailable";
  if (c_in == "partlycloudy" || c_in == "partly-cloudy") return "Partly Cloudy";
  if (c_in == "mostlycloudy" || c_in == "mostly-cloudy") return "Mostly Cloudy";
  if (c_in == "mostlysunny" || c_in == "mostly-sunny") return is_night ? "Mostly Clear" : "Mostly Sunny";
  if (c_in == "partlysunny" || c_in == "partly-sunny") return is_night ? "Partly Cloudy" : "Partly Sunny";
  if (c_in == "clear-night" || c_in == "clearnight" ||
      c_in == "clear-day" || c_in == "clearday" || c_in == "sunny" || c_in == "clear") {
    return is_night ? "Clear Night" : "Sunny";
  }
  if (c_in == "cloudy" || c_in == "overcast") return "Cloudy";
  if (c_in == "rainy" || c_in == "drizzle") return "Rainy";
  if (c_in == "snowy") return "Snowy";
  if (c_in == "fog" || c_in == "foggy") return "Fog & Mist";
  if (c_in == "mist" || c_in == "misty" || c_in == "haze") return "Mist & Haze";
  if (c_in == "lightning-rainy" || c_in == "thunderstorm") return "Thunderstorm";
  if (c_in == "lightning") return "Lightning";
  if (c_in == "snowy-rainy" || c_in == "sleet") return "Sleet & Mix";
  if (c_in == "windy-variant" || c_in == "windy" || c_in == "breezy") return "Windy";
  if (c_in == "pouring" || c_in == "heavy-rain") return "Heavy Rain";
  if (c_in == "exceptional") return "Severe Alert";
  std::string s = c_in;
  bool cap_next = true;
  for (char &c : s) {
    if (c == '-' || c == '_') {
      c = ' ';
      cap_next = true;
    } else if (cap_next) {
      c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
      cap_next = false;
    } else {
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
  }
  return s;
}

namespace {

enum class WxGlyphPhase : uint8_t { Auto = 0, Day = 1, Night = 2 };

// 3-pass layered multi-tone shadowed weather icons (D-108 Q7):
// Pass 1: offset dark drop shadow; Pass 2: multi-tone sky/cloud/precip shapes; Pass 3: crisp highlight rim.
void render_forecast_glyph(Rgb565Surface &it, int gx, int gy, const std::string &c_name,
                           int icon_r = 0, WxGlyphPhase phase = WxGlyphPhase::Auto) {
  const float sc = (icon_r > 0) ? (static_cast<float>(icon_r) / 13.0f) : dp_f(1.0f);
  auto S = [sc](float v) -> int { return static_cast<int>(std::lround(v * sc)); };
  auto SF = [sc](float v) -> float { return v * sc; };
  auto SR = [sc](float v) -> int { return std::max<int>(2, static_cast<int>(std::lround(v * sc))); };
  const float stroke = std::max(1.6f, SF(2.0f));
  const int sh_off = std::max<int>(1, S(1.5f));

  auto draw_crescent_moon = [&](int mx, int my, float m_sc) {
    const int ro = SR(8.2f * m_sc);
    const int rc = SR(6.8f * m_sc);
    const int cut_dx = S(3.5f * m_sc);
    const int cut_dy = S(-2.5f * m_sc);
    for (int dy = -ro; dy <= ro; ++dy) {
      for (int dx = -ro; dx <= ro; ++dx) {
        if (dx * dx + dy * dy <= ro * ro) {
          const int cdx = dx - cut_dx;
          const int cdy = dy - cut_dy;
          if (cdx * cdx + cdy * cdy > rc * rc) {
            fast_pixel_blend(it, mx + dx + sh_off, my + dy + sh_off, kChromeShadow, 140);
            fast_pixel(it, mx + dx, my + dy, kChromeWxMoon);
          }
        }
      }
    }
  };

  auto draw_layered_cloud = [&](int cx_c, int cy_c, float c_sc, UiColor top_c, UiColor shade_c) {
    const int r1 = std::max<int>(3, static_cast<int>(std::lround(6.2f * sc * c_sc)));
    const int r2 = std::max<int>(2, static_cast<int>(std::lround(4.8f * sc * c_sc)));
    const int r3 = std::max<int>(2, static_cast<int>(std::lround(4.4f * sc * c_sc)));
    const int ox_l = static_cast<int>(std::lround(-4.6f * sc * c_sc));
    const int ox_r = static_cast<int>(std::lround(5.0f * sc * c_sc));
    const int oy_b = static_cast<int>(std::lround(1.8f * sc * c_sc));
    // Pass 1: shadow
    fast_filled_circle_aa(it, cx_c + sh_off, cy_c - static_cast<int>(sc * c_sc) + sh_off, r1, kChromeShadow);
    fast_filled_circle_aa(it, cx_c + ox_l + sh_off, cy_c + oy_b + sh_off, r2, kChromeShadow);
    fast_filled_circle_aa(it, cx_c + ox_r + sh_off, cy_c + oy_b + sh_off, r3, kChromeShadow);
    // Pass 2: shaded base
    fast_filled_circle_aa(it, cx_c + ox_l, cy_c + oy_b, r2, shade_c);
    fast_filled_circle_aa(it, cx_c + ox_r, cy_c + oy_b, r3, shade_c);
    fast_filled_circle_aa(it, cx_c, cy_c + oy_b, r2, shade_c);
    // Pass 3: bright top puffs
    fast_filled_circle_aa(it, cx_c, cy_c - static_cast<int>(sc * c_sc), r1, top_c);
    fast_filled_circle_aa(it, cx_c + ox_l, cy_c + oy_b - 1, std::max<int>(2, r2 - 1), top_c);
  };

  const bool night_glyph = (phase == WxGlyphPhase::Night) ||
                           (phase == WxGlyphPhase::Auto && (c_name == "clear-night" || c_name == "clearnight"));

  if (c_name == "sunny" || c_name == "clear-day" || c_name == "clear" || c_name == "clearday" ||
      c_name == "clear-night" || c_name == "clearnight") {
    if (night_glyph) {
      draw_crescent_moon(gx, gy, 1.0f);
    } else {
      ui::draw_aa_disc(it, static_cast<float>(gx + sh_off), static_cast<float>(gy + sh_off), SF(7.5f), kChromeShadow, 150);
      ui::draw_aa_disc(it, static_cast<float>(gx), static_cast<float>(gy), SF(10.5f), kChromeWxSunHalo, 76);
      fast_filled_circle_aa(it, gx, gy, SR(6.8f), kChromeWxSun);
      fast_filled_circle_aa(it, gx - 1, gy - 1, SR(4.2f), kChromeSunGlowCore);
      for (int i = 0; i < 8; ++i) {
        const float ang = static_cast<float>(i) * (PI_F * 0.25f);
        float sa = 0.0f, ca = 1.0f;
        fast_sincos(ang, sa, ca);
        ui::draw_aa_line(it, static_cast<float>(gx) + ca * SF(8.5f), static_cast<float>(gy) + sa * SF(8.5f),
                         static_cast<float>(gx) + ca * SF(11.6f), static_cast<float>(gy) + sa * SF(11.6f),
                         stroke, kChromeWxSun, 235);
      }
    }
  } else if (c_name == "partlycloudy" || c_name == "partly-cloudy" || c_name == "mostlycloudy" ||
             c_name == "mostlysunny" || c_name == "partlysunny") {
    if (night_glyph) {
      draw_crescent_moon(gx - S(4.2f), gy - S(4.2f), 0.72f);
    } else {
      const int sun_x = gx - S(4.0f);
      const int sun_y = gy - S(4.2f);
      ui::draw_aa_disc(it, static_cast<float>(sun_x), static_cast<float>(sun_y), SF(7.5f), kChromeWxSunHalo, 82);
      fast_filled_circle_aa(it, sun_x, sun_y, SR(5.2f), kChromeWxSun);
      fast_filled_circle_aa(it, sun_x - 1, sun_y - 1, SR(3.0f), kChromeSunGlowCore);
    }
    draw_layered_cloud(gx + S(1.8f), gy + S(1.8f), 0.96f, kChromeWxCloudTop, kChromeWxCloudShade);
  } else if (c_name == "rainy" || c_name == "pouring" || c_name == "drizzle" || c_name == "heavy-rain") {
    draw_layered_cloud(gx, gy - S(2.8f), 0.96f, kChromeWxCloudTop, kChromeWxCloudShade);
    for (int d = -1; d <= 1; ++d) {
      const float x0 = static_cast<float>(gx + d * S(4.5f));
      const float y0 = static_cast<float>(gy + S(4.5f));
      ui::draw_aa_line(it, x0 + 1.0f, y0 + 1.0f, x0 - SF(1.8f) + 1.0f, y0 + SF(5.0f) + 1.0f,
                       stroke, kChromeShadow, 160);
      ui::draw_aa_line(it, x0, y0, x0 - SF(1.8f), y0 + SF(5.0f), stroke, kChromeWxRain, 245);
    }
  } else if (c_name == "snowy" || c_name == "snowy-rainy" || c_name == "sleet" || c_name == "hail") {
    draw_layered_cloud(gx, gy - S(2.8f), 0.96f, kChromeWxCloudTop, kChromeWxCloudShade);
    const float fr = std::max(1.6f, SF(2.0f));
    ui::draw_aa_disc(it, static_cast<float>(gx - S(4.5f)), static_cast<float>(gy + S(6.5f)), fr, kChromeWxSnow, 245);
    ui::draw_aa_disc(it, static_cast<float>(gx + S(4.5f)), static_cast<float>(gy + S(6.5f)), fr, kChromeWxSnow, 245);
    ui::draw_aa_disc(it, static_cast<float>(gx), static_cast<float>(gy + S(9.2f)), fr, kChromeWxSnow, 245);
  } else if (c_name == "lightning" || c_name == "lightning-rainy" || c_name == "thunderstorm") {
    draw_layered_cloud(gx, gy - S(3.2f), 0.95f, kChromeWxCloudShade, kChromeCardBorder);
    ui::draw_aa_line(it, static_cast<float>(gx + S(0.5f)), static_cast<float>(gy + S(2.2f)),
                     static_cast<float>(gx - S(2.5f)), static_cast<float>(gy + S(6.5f)),
                     stroke + 0.5f, kChromeWxBolt, 255);
    ui::draw_aa_line(it, static_cast<float>(gx - S(2.5f)), static_cast<float>(gy + S(6.5f)),
                     static_cast<float>(gx + S(1.8f)), static_cast<float>(gy + S(6.5f)),
                     stroke + 0.5f, kChromeWxBolt, 255);
    ui::draw_aa_line(it, static_cast<float>(gx + S(1.8f)), static_cast<float>(gy + S(6.5f)),
                     static_cast<float>(gx - S(1.2f)), static_cast<float>(gy + S(11.2f)),
                     stroke + 0.5f, kChromeWxBolt, 255);
  } else if (c_name == "windy" || c_name == "windy-variant" || c_name == "breezy") {
    ui::draw_aa_line(it, static_cast<float>(gx - S(9.0f)), static_cast<float>(gy - S(3.5f)),
                     static_cast<float>(gx + S(6.0f)), static_cast<float>(gy - S(3.5f)),
                     stroke, kChromeWxCloudTop, 235);
    ui::draw_aa_line(it, static_cast<float>(gx - S(6.5f)), static_cast<float>(gy + S(1.0f)),
                     static_cast<float>(gx + S(9.0f)), static_cast<float>(gy + S(1.0f)),
                     stroke, kChromeWxRain, 235);
    ui::draw_aa_line(it, static_cast<float>(gx - S(5.0f)), static_cast<float>(gy + S(5.5f)),
                     static_cast<float>(gx + S(4.5f)), static_cast<float>(gy + S(5.5f)),
                     stroke, kChromeWxCloudShade, 215);
  } else if (c_name == "fog" || c_name == "foggy" || c_name == "mist" || c_name == "misty" || c_name == "haze") {
    draw_layered_cloud(gx, gy - S(3.8f), 0.78f, kChromeWxFog, kChromeWxCloudShade);
    for (int l = 0; l < 3; ++l) {
      const float ly_f = static_cast<float>(gy + S(2.0f + l * 3.4f));
      const float hw_f = SF((l == 1) ? 9.5f : 7.5f);
      ui::draw_aa_line(it, static_cast<float>(gx) - hw_f, ly_f, static_cast<float>(gx) + hw_f, ly_f,
                       stroke, kChromeWxFog, 215 - l * 28);
    }
  } else {
    draw_layered_cloud(gx, gy, 1.05f, kChromeWxCloudTop, kChromeWxCloudShade);
  }
}

void draw_weather_mode_icon(Rgb565Surface &it, int i, int bx, int by, int ir,
                            UiColor fg_c, bool shadow, void *) {
  const int icon_px = std::max(16, 2 * ir);
  if (i == 0) {
    render_mdi_icon(it, "mdi:weather-partly-cloudy", bx, by, icon_px, fg_c, shadow, "mdi:cloud");
  } else if (i == 1) {
    render_mdi_icon(it, "mdi:calendar-week", bx, by, icon_px, fg_c, shadow, "mdi:chart-line");
  } else if (i == 2) {
    render_mdi_icon(it, "mdi:white-balance-sunny", bx, by, icon_px, fg_c, shadow, "mdi:weather-sunny");
  } else {
    render_mdi_icon(it, "mdi:moon-waning-crescent", bx, by, icon_px, fg_c, shadow, "mdi:weather-night");
  }
}

void render_weather_subpage_icons(Rgb565Surface &it, int active_subpage,
                                  UiColor col_active, UiColor col_inactive) {
  ui::mode_bar(it, SCREEN_CX, 4, active_subpage, 0, col_active, col_inactive,
               draw_weather_mode_icon, nullptr);
}

LATTER_NOINLINE void render_weather_current_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                    const WeatherState &ws, const std::string &sky_cond,
                                                    bool sky_night, bool sim_override_on, bool sun_ready) {
  const int cx = ctx.cx;
  const UiFontView font_time = ctx.font_time;
  const UiFontView font_date = ctx.font_date;
  const UiFontView font_small = ctx.font_small;
  const UiColor col_white = ctx.col_white;
  const auto ly = layout();
  const std::string cond = (!sim_override_on && !sun_ready) ? std::string{} : sky_cond;

  render_page_header(it, cx, "CURRENT", font_small);

  const WeatherCurrentYGeom cyg = compute_weather_current_y_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0,
      LATTER_PANEL_PPI, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  const int temp_y = cyg.temp_y;
  const int cond_y = cyg.cond_y;
  const int hilo_y = cyg.hilo_y;
  const int tele_y = cyg.tele_y;

  // Hero temperature + degree ring centered as one exact visual ink lockup (D-128).
  char temp_num[16];
  if (!std::isnan(ws.temperature)) std::snprintf(temp_num, sizeof(temp_num), "%.0f", ws.temperature);
  else std::snprintf(temp_num, sizeof(temp_num), "%s", kUnknownGlyph);
  int num_x0 = 0;
  const int num_ink_w = measure_text_ink_w(font_time, temp_num, num_x0);
  const float deg_r = std::max(5.0f, static_cast<float>(kAutoFonts.time) * 0.092f);
  const float deg_th = std::max(2.0f, deg_r * 0.34f);
  const float deg_outer_r = deg_r + 0.5f * deg_th;
  const float deg_gap = std::max(2.5f, deg_r * 0.48f);
  // Optical centering (D-128): lightweight superscript degree ring carries 45% horizontal
  // weight so the heavy digits feel anchored under CURRENT while ° tucks off the shoulder.
  const int deg_ext = static_cast<int>(std::lround(deg_gap + 2.0f * deg_outer_r));
  const int optical_temp_w = num_ink_w + (deg_ext * 45) / 100;
  const int temp_left = cx - (optical_temp_w / 2);
  const int num_pen_x = temp_left - num_x0;
  const int deg_cx = temp_left + num_ink_w + static_cast<int>(std::lround(deg_gap + deg_outer_r));
  const int deg_cy = temp_y - (kAutoFonts.time * 26) / 100;

  if (backdrop_active()) {
    fast_print(it, num_pen_x + 2, temp_y + 2, font_time, kChromeShadow, UiTextAlign::CENTER_LEFT, temp_num);
  }
  fast_print(it, num_pen_x, temp_y, font_time, col_white, UiTextAlign::CENTER_LEFT, temp_num);
  if (backdrop_active()) fast_circle_aa(it, deg_cx + 1, deg_cy + 1, deg_r, kChromeShadow, deg_th);
  fast_circle_aa(it, deg_cx, deg_cy, deg_r, kChromeDegSilver, deg_th);

  const int cond_icon_r = std::clamp(kAutoFonts.date / 2, dp_px(12), dp_px(20));
  const int cond_icon_gap = dp_px(10);
  int icon_left_r = 0, icon_right_r = 0;
  if (!cond.empty()) {
    forecast_glyph_ink_span(cond, cond_icon_r, sky_night, icon_left_r, icon_right_r);
  }
  const int icon_ink_w = icon_left_r + icon_right_r;
  const int cond_max_w = std::min({ly.max_content_w(), ly.safe_span(cond_y, dp_px(16)), dp_px(360)}) -
                         (cond.empty() ? 0 : (icon_ink_w + cond_icon_gap));
  const bool weather_syncing = (!sim_override_on && ws.rev == 0U && ws.epoch == 0U && cond.empty());
  const std::string raw_cond_title = weather_syncing ? std::string("Syncing...") : format_weather_title(cond, sky_night);
  const std::string cond_title = fit_text_to_width_font(raw_cond_title, std::max(60, cond_max_w), font_date);
  const UiColor cond_col = sky_night ? kChromeNightBlue : kChromeDayGold;
  if (!cond.empty() && !weather_syncing) {
    int cw_x0 = 0;
    const int cw = measure_text_ink_w(font_date, cond_title.c_str(), cw_x0);
    const int tot_cw = icon_ink_w + cond_icon_gap + cw;
    const int start_x = cx - (tot_cw / 2);
    render_forecast_glyph(it, start_x + icon_left_r, cond_y, cond, cond_icon_r,
                          sky_night ? WxGlyphPhase::Night : WxGlyphPhase::Day);
    ui::shadow_print(it, start_x + icon_ink_w + cond_icon_gap - cw_x0, cond_y, font_date,
                     cond_col, UiTextAlign::CENTER_LEFT, cond_title.c_str(), true);
  } else {
    ui::shadow_print(it, cx, cond_y, font_date, cond_col, UiTextAlign::CENTER, cond_title.c_str(), true);
  }

  const bool large_cur = cyg.large_tele;
  const UiColor icon_c = kChromeTeleIce;
  const bool has_bd_shadow = backdrop_active();

  if (!std::isnan(ws.high) || !std::isnan(ws.low)) {
    char hi_str[16], lo_str[16];
    if (!std::isnan(ws.high)) std::snprintf(hi_str, sizeof(hi_str), "%.0f°", ws.high);
    else std::snprintf(hi_str, sizeof(hi_str), "%s°", kUnknownGlyph);
    if (!std::isnan(ws.low)) std::snprintf(lo_str, sizeof(lo_str), "%.0f°", ws.low);
    else std::snprintf(lo_str, sizeof(lo_str), "%s°", kUnknownGlyph);

    UiFontView hilo_font = font_date;
    const int arr_r = std::max(7, dp_px(10));
    const int arr_size = std::max(12, 2 * arr_r);
    int up_x0 = 0, up_x1 = arr_size, dn_x0 = 0, dn_x1 = arr_size;
    measure_mdi_ink_x("mdi:arrow-up", arr_size, up_x0, up_x1);
    measure_mdi_ink_x("mdi:arrow-down", arr_size, dn_x0, dn_x1);
    const int up_w = std::max(1, up_x1 - up_x0);
    const int dn_w = std::max(1, dn_x1 - dn_x0);

    const int max_hilo_w = std::min(ly.max_content_w(), ly.safe_span(hilo_y, dp_px(14)));
    int hi_x0 = 0, lo_x0 = 0;
    int w_hi = measure_text_ink_w(hilo_font, hi_str, hi_x0);
    int w_lo = measure_text_ink_w(hilo_font, lo_str, lo_x0);
    const int arr_pad = dp_px(7);
    int pair_gap = dp_px(26);
    int total_hilo_w = up_w + arr_pad + w_hi + pair_gap + dn_w + arr_pad + w_lo;
    if (total_hilo_w > max_hilo_w) {
      hilo_font = font_small;
      pair_gap = dp_px(16);
      w_hi = measure_text_ink_w(hilo_font, hi_str, hi_x0);
      w_lo = measure_text_ink_w(hilo_font, lo_str, lo_x0);
      total_hilo_w = up_w + arr_pad + w_hi + pair_gap + dn_w + arr_pad + w_lo;
      if (total_hilo_w > max_hilo_w) {
        pair_gap = std::max(dp_px(8), pair_gap - (total_hilo_w - max_hilo_w));
        total_hilo_w = up_w + arr_pad + w_hi + pair_gap + dn_w + arr_pad + w_lo;
      }
    }
    const int hilo_left = cx - (total_hilo_w / 2);
    const int up_arr_x = hilo_left + (arr_size / 2) - up_x0;
    const int hi_ink_x = hilo_left + up_w + arr_pad;
    const int dn_left = hi_ink_x + w_hi + pair_gap;
    const int dn_arr_x = dn_left + (arr_size / 2) - dn_x0;
    const int lo_ink_x = dn_left + dn_w + arr_pad;

    render_mdi_icon(it, "mdi:arrow-up", up_arr_x, hilo_y, arr_size, kChromeDayGold, has_bd_shadow);
    ui::shadow_print(it, hi_ink_x - hi_x0, hilo_y, hilo_font, col_white, UiTextAlign::CENTER_LEFT, hi_str, true);
    render_mdi_icon(it, "mdi:arrow-down", dn_arr_x, hilo_y, arr_size, icon_c, has_bd_shadow);
    ui::shadow_print(it, lo_ink_x - lo_x0, hilo_y, hilo_font, col_white, UiTextAlign::CENTER_LEFT, lo_str, true);
  }

  char hum_str[20];
  if (!std::isnan(ws.humidity)) std::snprintf(hum_str, sizeof(hum_str), "%.0f%%", ws.humidity);
  else std::snprintf(hum_str, sizeof(hum_str), "%s%%", kUnknownGlyph);
  const bool is_metric = (!ws.temp_unit.empty() && (ws.temp_unit.find('C') != std::string::npos ||
                                                    ws.temp_unit.find('c') != std::string::npos));
  const char *wind_unit = is_metric ? "km/h" : "mph";
  char wind_str[32];
  const char *w_dir = wind_bearing_to_cardinal(ws.wind_bearing);
  if (!std::isnan(ws.wind_speed)) {
    if (w_dir[0] != '\0') std::snprintf(wind_str, sizeof(wind_str), "%.0f %s %s", std::roundf(ws.wind_speed), wind_unit, w_dir);
    else std::snprintf(wind_str, sizeof(wind_str), "%.0f %s", std::roundf(ws.wind_speed), wind_unit);
  } else {
    std::snprintf(wind_str, sizeof(wind_str), "%s %s", kUnknownGlyph, wind_unit);
  }
  UiFontView tele_font = large_cur ? ctx.font_btn_bold : font_small;
  const int drop_r = std::max(7, dp_px(10));
  const int drop_size = std::max(12, 2 * drop_r);
  const int wind_r = std::max(9, dp_px(12));
  const int wind_size = std::max(12, 2 * wind_r);
  int dr_x0 = 0, dr_x1 = drop_size, wi_x0 = 0, wi_x1 = wind_size;
  measure_mdi_ink_x("mdi:water", drop_size, dr_x0, dr_x1);
  measure_mdi_ink_x("mdi:weather-windy", wind_size, wi_x0, wi_x1);
  const int dr_w = std::max(1, dr_x1 - dr_x0);
  const int wi_w = std::max(1, wi_x1 - wi_x0);

  const int max_tele_w = std::min(ly.max_content_w(), ly.safe_span(tele_y, dp_px(14)));
  std::string wind_draw = wind_str;
  int hum_x0 = 0, wnd_x0 = 0;
  int w_hum = measure_text_ink_w(tele_font, hum_str, hum_x0);
  int w_wind = measure_text_ink_w(tele_font, wind_draw.c_str(), wnd_x0);
  const int ic_gap = dp_px(7);
  int mid_gap = dp_px(24);
  int tele_w = dr_w + ic_gap + w_hum + mid_gap + wi_w + ic_gap + w_wind;
  if (tele_w > max_tele_w && tele_font.handle != font_small.handle) {
    tele_font = font_small;
    mid_gap = dp_px(16);
    w_hum = measure_text_ink_w(tele_font, hum_str, hum_x0);
    w_wind = measure_text_ink_w(tele_font, wind_draw.c_str(), wnd_x0);
    tele_w = dr_w + ic_gap + w_hum + mid_gap + wi_w + ic_gap + w_wind;
  }
  if (tele_w > max_tele_w && ctx.font_micro != nullptr) {
    tele_font = ctx.font_micro;
    mid_gap = dp_px(12);
    w_hum = measure_text_ink_w(tele_font, hum_str, hum_x0);
    w_wind = measure_text_ink_w(tele_font, wind_draw.c_str(), wnd_x0);
    tele_w = dr_w + ic_gap + w_hum + mid_gap + wi_w + ic_gap + w_wind;
  }
  if (tele_w > max_tele_w) {
    mid_gap = std::max(dp_px(8), mid_gap - (tele_w - max_tele_w));
    const int avail_wind = std::max(24, max_tele_w - (dr_w + ic_gap + w_hum + mid_gap + wi_w + ic_gap));
    wind_draw = fit_text_to_width_font(wind_draw, avail_wind, tele_font);
    w_wind = measure_text_ink_w(tele_font, wind_draw.c_str(), wnd_x0);
    tele_w = dr_w + ic_gap + w_hum + mid_gap + wi_w + ic_gap + w_wind;
  }
  const int tele_left = cx - (tele_w / 2);
  const int drop_x = tele_left + (drop_size / 2) - dr_x0;
  const int hum_ink_x = tele_left + dr_w + ic_gap;
  const int w_icon_left = hum_ink_x + w_hum + mid_gap;
  const int w_icon_x = w_icon_left + (wind_size / 2) - wi_x0;
  const int wnd_ink_x = w_icon_left + wi_w + ic_gap;
  render_mdi_icon(it, "mdi:water", drop_x, tele_y, drop_size, icon_c, has_bd_shadow);
  ui::shadow_print(it, hum_ink_x - hum_x0, tele_y, tele_font, col_white, UiTextAlign::CENTER_LEFT, hum_str, true);
  render_mdi_icon(it, "mdi:weather-windy", w_icon_x, tele_y, wind_size, icon_c, has_bd_shadow);
  ui::shadow_print(it, wnd_ink_x - wnd_x0, tele_y, tele_font, col_white, UiTextAlign::CENTER_LEFT, wind_draw.c_str(), true);
}

struct ForecastDayView {
  char day[12]{};
  char hi_str[12]{};
  char lo_str[12]{};
  char cond_txt[32]{};
  std::string cond;
  float hi_f{0.0f};
  float lo_f{0.0f};
  bool has_hi{false};
  bool has_lo{false};
};

LATTER_NOINLINE int load_weather_forecast_days(const WeatherState &ws, ForecastDayView *fc_days,
                                               int max_days, float &week_min_f, float &week_max_f) {
  const bool is_metric = (!ws.temp_unit.empty() && (ws.temp_unit.find('C') != std::string::npos ||
                                                    ws.temp_unit.find('c') != std::string::npos));
  int fc_count = 0;
  for_each_weather_forecast_5d(ws.forecast_5d, static_cast<size_t>(max_days), [&](ForecastDayRecord &rec) {
    ForecastDayView &df = fc_days[fc_count++];
    copy_trunc(df.day, sizeof(df.day), rec.day);
    df.cond = std::move(rec.cond);
    copy_trunc_temp(df.hi_str, sizeof(df.hi_str), rec.high);
    copy_trunc_temp(df.lo_str, sizeof(df.lo_str), rec.low);
    df.has_hi = parse_forecast_temp_f(rec.high, is_metric, df.hi_f);
    df.has_lo = parse_forecast_temp_f(rec.low, is_metric, df.lo_f);
    if (df.has_lo) week_min_f = std::min(week_min_f, df.lo_f);
    if (df.has_hi) week_max_f = std::max(week_max_f, df.hi_f);
  });
  return fc_count;
}

LATTER_NOINLINE void render_weather_forecast_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                     const WeatherState &ws) {
  const int cx = ctx.cx;
  const UiFontView font_date = ctx.font_date;
  const UiFontView font_small = ctx.font_small;
  const UiColor col_white = ctx.col_white;
  const UiColor col_slate = ctx.col_slate;
  render_page_header(it, cx, "FORECAST", font_small);

  ForecastDayView fc_days[5];
  float week_min_f = 999.0f;
  float week_max_f = -999.0f;
  const int fc_count = load_weather_forecast_days(ws, fc_days, 5, week_min_f, week_max_f);
  if (fc_count == 0) {
    render_empty_state(it, cx, SCREEN_CY, "Forecast not available yet", font_small, col_slate);
  } else {
    bool dummy_night = false;
    apply_weather_sim_override(ctx.weather_sim_opt, fc_days[0].cond, dummy_night);
  }
  const float week_span = std::max(1.0f, week_max_f - week_min_f);

  const WeatherForecastGeom fg = compute_weather_forecast_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_PANEL_PPI,
      LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  const UiFontView row_font = fg.large_font ? font_date : font_small;
  const int icon_r = std::clamp(fg.fc_step_y / 3, dp_px(11), dp_px(17));
  const float bar_r = 0.5f * static_cast<float>(fg.bar_h);

  int cond_x0s[5]{};
  if (fg.show_cond && fg.cond_max_w > 0) {
    for (int i = 0; i < fc_count && i < 5; i++) {
      const std::string fitted =
          fit_text_to_width_font(format_forecast_short_name(fc_days[i].cond), fg.cond_max_w, row_font);
      copy_trunc(fc_days[i].cond_txt, sizeof(fc_days[i].cond_txt), fitted);
    }
  }

  int x_day = fg.x_day;
  int x_glyph = fg.x_glyph;
  int x_cond = fg.x_cond;
  int x_lo = fg.x_lo;
  int bar_x0 = fg.bar_x0;
  int bar_w = fg.bar_w;
  int x_hi = fg.x_hi;

  // On wide panels showing condition words, measure the visible 5-day ink extents once so
  // Day / Icon / Condition / Lo-Bar-Hi distribute evenly without crowding the left three columns (D-128).
  if (fg.show_cond && fg.cond_max_w > 0 && fc_count > 0) {
    int max_day_w = dp_px(36);
    int max_cond_w = 0;
    int max_lo_w = dp_px(28);
    int max_hi_w = dp_px(28);
    for (int i = 0; i < fc_count && i < 5; i++) {
      int tmp_x0 = 0;
      max_day_w = std::max(max_day_w, measure_text_ink_w(row_font, fc_days[i].day, tmp_x0));
      max_cond_w = std::max(max_cond_w, measure_text_ink_w(row_font, fc_days[i].cond_txt, cond_x0s[i]));
      max_lo_w = std::max(max_lo_w, measure_text_ink_w(row_font, fc_days[i].lo_str, tmp_x0));
      max_hi_w = std::max(max_hi_w, measure_text_ink_w(row_font, fc_days[i].hi_str, tmp_x0));
    }
    const int min_cond_w = std::min(fg.cond_max_w, dp_px(44));
    max_cond_w = std::clamp(max_cond_w, min_cond_w, fg.cond_max_w);
    const int icon_vis_w = std::max(16, (icon_r * 176) / 100);
    const int bar_pad = dp_px(10);
    const int row_left = cx - fg.row_hw;
    const int row_right = cx + fg.row_hw;
    const int row_w = row_right - row_left;
    const int target_bar = std::clamp((row_w * 28) / 100, dp_px(80), dp_px(160));
    const int fixed_w = max_day_w + icon_vis_w + max_cond_w + max_lo_w + 2 * bar_pad + target_bar + max_hi_w;
    const int raw_slack = row_w - fixed_w;
    if (raw_slack >= dp_px(30)) {
      const int max_slack = dp_px(84);
      const int slack = std::min(raw_slack, max_slack);
      const int g_day_icon = (slack * 38) / 100;
      const int g_icon_cond = (slack * 32) / 100;
      const int g_cond_lo = slack - g_day_icon - g_icon_cond;
      x_day = row_left + max_day_w / 2;
      x_glyph = row_left + max_day_w + g_day_icon + icon_vis_w / 2;
      x_cond = row_left + max_day_w + g_day_icon + icon_vis_w + g_icon_cond;
      x_lo = x_cond + max_cond_w + g_cond_lo + max_lo_w;
      bar_x0 = x_lo + bar_pad;
      x_hi = row_right;
      bar_w = std::max(dp_px(28), (x_hi - max_hi_w - bar_pad) - bar_x0);
    }
  }

  for (int i = 0; i < fc_count && i < 5; i++) {
    const int ry = fg.fc_top_y + i * fg.fc_step_y;
    const auto &d = fc_days[i];
    if (i > 0) {
      const int div_y = ry - fg.fc_step_y / 2;
      const int div_hw = std::min(fg.row_hw, layout().safe_span(div_y, dp_px(16)) / 2);
      fast_hline(it, cx - div_hw, div_y, 2 * div_hw, kChromeCardBorder);
    }
    if (!d.cond.empty()) render_forecast_glyph(it, x_glyph, ry, d.cond, icon_r);

    ui::shadow_print(it, x_day, ry, row_font, col_white,
                     UiTextAlign::CENTER, d.day, true);
    if (fg.show_cond && fg.cond_max_w > 0) {
      ui::shadow_print(it, x_cond - cond_x0s[i], ry, row_font, col_white,
                       UiTextAlign::CENTER_LEFT, d.cond_txt, true);
    }
    ui::shadow_print(it, x_lo, ry, row_font, col_white, UiTextAlign::CENTER_RIGHT, d.lo_str, true);
    ui::shadow_print(it, x_hi, ry, row_font, col_white, UiTextAlign::CENTER_RIGHT, d.hi_str, true);

    // Adaptive 5-day Thermal Range Bar.
    const int bar_y0 = ry - fg.bar_h / 2;
    fill_round_rect_aa(it, bar_x0, bar_y0, bar_w, fg.bar_h, bar_r, kChromeThermalTrack);
    if (d.has_lo && d.has_hi && week_max_f > week_min_f - 0.5f) {
      const float t_lo = std::clamp((d.lo_f - week_min_f) / week_span, 0.0f, 1.0f);
      const float t_hi = std::clamp((d.hi_f - week_min_f) / week_span, t_lo, 1.0f);
      const int seg_x0 = bar_x0 + static_cast<int>(std::lround(t_lo * static_cast<float>(bar_w)));
      const int seg_x1 = bar_x0 + static_cast<int>(std::lround(t_hi * static_cast<float>(bar_w)));
      const int seg_w = std::max(fg.bar_h, seg_x1 - seg_x0);
      const int cl_x0 = std::min(seg_x0, bar_x0 + bar_w - seg_w);
      const int cap_r = fg.bar_h / 2;
      const float rf = static_cast<float>(cap_r);
      const float r2 = rf * rf;
      for (int dx = 0; dx < seg_w; ++dx) {
        const float u = (seg_w > 1) ? (static_cast<float>(dx) / static_cast<float>(seg_w - 1)) : 0.5f;
        const UiColor col = thermal_temp_color(d.lo_f + u * (d.hi_f - d.lo_f));
        int col_y0 = bar_y0;
        int col_h = fg.bar_h;
        if (dx < cap_r) {
          const float cdx = rf - (static_cast<float>(dx) + 0.5f);
          const int hh = std::max(1, static_cast<int>(std::lround(std::sqrt(std::max(0.0f, r2 - cdx * cdx)))));
          col_y0 = ry - hh;
          col_h = 2 * hh + 1;
        } else if (dx >= seg_w - cap_r) {
          const float cdx = (static_cast<float>(dx) + 0.5f) - static_cast<float>(seg_w - cap_r);
          const int hh = std::max(1, static_cast<int>(std::lround(std::sqrt(std::max(0.0f, r2 - cdx * cdx)))));
          col_y0 = ry - hh;
          col_h = 2 * hh + 1;
        }
        fast_vline(it, cl_x0 + dx, col_y0, col_h, col);
      }
    }
  }
}

}  // namespace

void render_weather_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &rs = runtime_state();
  const auto &ws = weather_state();
  const auto &prefs = persisted_prefs();

  const int cx = ctx.cx;
  const int cy = ctx.cy;
  const int sky_weather_subpage = rs.nav.sky_weather_subpage;
  const auto &now = ctx.now;
  const UiStrView weather_sim_opt = ctx.weather_sim_opt;

  const UiFontView font_small = ctx.font_small;
  const UiColor theme_primary = ctx.theme_primary;
  const UiColor col_white = ctx.col_white;

  // Authoritative backdrop precedence (resolve_backdrop_mode, D-067)
  std::string sky_cond = ws.condition;
  bool sky_night = resolve_weather_is_night(sky_cond, ws.sun_state);
  apply_weather_sim_override(weather_sim_opt, sky_cond, sky_night);
  const bool sim_override_on = (!weather_sim_opt.empty() && weather_sim_opt != "live");
  const bool sun_ready = (!ws.sun_state.empty() && ws.sun_state != "unknown" && ws.sun_state != "unavailable");
  {
    const auto &ac = area_ctx_state();
    const bool has_day_night_sky = is_day_night_sky_wallpaper_url(ac.wallpaper_url);
    const bool has_custom_wallpaper =
        (!ac.wallpaper_url.empty() && !has_day_night_sky &&
         ac.wallpaper_url == rs.music.loaded_wallpaper_url &&
         ctx.home_wallpaper_art.valid());
    const bool dns_known = has_known_day_night_phase(ws.sun_state, now.is_valid(), now.hour);
    const bool dns_night = dns_known && resolve_day_night_sky_is_night(ws.sun_state, now.is_valid(), now.hour);
    const BackdropMode bd_mode = resolve_backdrop_mode(
        PageId::WEATHER, 0, prefs.weather_background, prefs.weather_app_background,
        sim_override_on, has_custom_wallpaper, has_day_night_sky);

    if (bd_mode == BackdropMode::LiveWeatherSky) {
      if (((!std::isnan(ws.temperature) && sun_ready) || sim_override_on) &&
          format_weather_title(sky_cond, sky_night) != "Unavailable") {
        double sky_moon_cycle = 0.5;
        compute_synodic_moon_phase(now.is_valid(), now.is_valid() ? now.timestamp : 0LL,
                                   ws.moon_phase, sky_moon_cycle);
        backdrop_active() = true;
        render_weather_motion_wallpaper(it, cx, cy, ctx.now_ms, sky_cond, sky_night,
                                        sky_moon_cycle, 0, 0,
                                        rs.hw_accel_x, rs.hw_accel_y, false);
      } else if (!backdrop_active()) {
        if (dns_known) {
          render_neutral_day_night_sky_base(it, cx, cy, dns_night);
        } else if (has_custom_wallpaper) {
          render_page_wallpaper_base(it, ctx.home_wallpaper_art, true, cx, ctx.col_bg);
        } else {
          frame_base(it, ctx.col_bg);
        }
      }
    } else if (bd_mode == BackdropMode::DayNightSky) {
      if (!backdrop_active()) {
        if (dns_known) render_static_day_night_sky_base(it, cx, cy, dns_night);
        else frame_base(it, ctx.col_bg);
      }
    } else if (bd_mode == BackdropMode::CustomWallpaper) {
      if (!backdrop_active()) render_page_wallpaper_base(it, ctx.home_wallpaper_art, true, cx, ctx.col_bg);
    } else if (!backdrop_active()) {
      frame_base(it, ctx.col_bg);
    }
  }

  if (sky_weather_subpage == 0) {
    render_weather_current_subpage(it, ctx, ws, sky_cond, sky_night, sim_override_on, sun_ready);
  } else if (sky_weather_subpage == 1) {
    render_weather_forecast_subpage(it, ctx, ws);
  } else if (sky_weather_subpage == 2) {
    render_page_header(it, cx, "SUN", font_small);
    render_weather_sun_subpage(it, ctx);
  } else if (sky_weather_subpage == 3) {
    render_page_header(it, cx, "MOON", font_small);
    render_weather_moon_subpage(it, ctx);
  }

  render_weather_subpage_icons(it, sky_weather_subpage, theme_primary, col_white);
}

namespace {

class WeatherAppModule final : public IApp {
 public:
  int id() const noexcept override { return PageId::WEATHER; }
  const char *route() const noexcept override { return "app:weather"; }
  bool has_mode_bar() const noexcept override { return true; }
  bool owns_live_backdrop() const noexcept override { return true; }
  void on_enter(uint32_t) noexcept override {
    runtime_state().nav.sky_weather_subpage = 0;
    touch_detail::snap_mode_bar_entry(0, 0);
  }
  void evict_psram() noexcept override {
    sky_base_cache_drop();
    weather_cloud_cache_drop();
  }
  uint32_t state_rev(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    Fnv1a32 h;
    h.add_u32(weather_state().rev);
    h.add_i32(rs.nav.sky_weather_subpage + 1);
    h.add_str(effective_weather_sim_cstr(device_prefs_state(), rs, ctx.now_ms));
    return h.finish_non_zero();
  }
  void render(Rgb565Surface &it, const UiFrameContext &ctx) override {
    render_weather_page(it, ctx);
  }
  void touch_context_bits(const DeviceRuntimeState &rs, int &out_sub, int &out_drill) const noexcept override {
    out_sub = rs.nav.sky_weather_subpage;
    out_drill = 0;
  }
  bool on_hit(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    (void)touch_detail::handle_mode_bar_tap(
        ev.widget_id, ev.hit, ev.now_ms, PageId::WEATHER, 4,
        rs.nav.sky_weather_subpage, nullptr, rt,
        [&](int target_sub) {
          rs.nav.sky_weather_subpage = target_sub;
          mark_dirty_full();
          rt.schedule_disp();
        });
    return true;
  }
};

}  // namespace

IApp &weather_app_module() noexcept {
  static WeatherAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
