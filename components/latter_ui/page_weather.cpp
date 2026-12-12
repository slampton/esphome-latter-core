#include "weather_sky_internal.h"
#include "ui_pages.h"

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

// Parse integer temperature from forecast string (returns false if unavailable).
bool parse_forecast_temp_f(const std::string &s, bool is_celsius, float &out_f) noexcept {
  if (s.empty() || s == kUnknownGlyph) return false;
  char *endp = nullptr;
  const float v = std::strtof(s.c_str(), &endp);
  if (endp == s.c_str() || std::isnan(v)) return false;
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

LATTER_NOINLINE void render_weather_sun_subpage(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &ws = weather_state();
  const auto &prefs = persisted_prefs();
  const auto ly = layout();
  const int cx = ctx.cx;
  const ContentBand band = ly.content_band(/*has_mode_bar=*/true);
  const bool has_bd_shadow = backdrop_active();
  const bool is_bright_sky = has_bd_shadow && (backdrop_strip_luma_at(band.cy) >= 96U);
  const UiColor col_sun_gold = has_bd_shadow ? kChromeDayGold : ctx.col_warm_gold;

  // Viewport-filling Solar Dome (D-108 Q6): combine Sunrise/Sunset label + time on one compact
  // font_small line near band.bot so status, telemetry, and the Solar Dome have generous breathing room.
  const int rise_set_y = band.bot - std::max(dp_px(10), (kAutoFonts.small + 1) / 2);
  const int row_pitch = std::max(dp_px(24), kAutoFonts.small + dp_px(10));
  const int tele_y = rise_set_y - row_pitch;
  const int status_y = tele_y - row_pitch;
  const int arc_cy = status_y - std::max(dp_px(24), kAutoFonts.small / 2 + dp_px(18));

  const int dome_top_pad = dp_px(16);
  const int max_ry = std::max(44, arc_cy - (band.top + dome_top_pad));
  const int ew_margin = dp_px(26);
  const int safe_horiz = ly.safe_span(arc_cy, dp_px(14));
  const int safe_mid = ly.safe_span(std::max(band.top, arc_cy - max_ry / 2), dp_px(14));
  const int max_rx = std::max(44, std::min(safe_horiz, safe_mid) / 2 - ew_margin);
  const int arc_r = std::max(44, std::min(max_rx, max_ry));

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
  int next_event_min = -1;
  if (has_rise && has_set) {
    daylight_min = (set_min >= rise_min) ? (set_min - rise_min) : (1440 - rise_min + set_min);
  }
  if (above_horizon) {
    if (has_rise && has_set && now_min >= 0 && daylight_min > 30) {
      const int elapsed = (now_min >= rise_min) ? (now_min - rise_min) : (1440 - rise_min + now_min);
      day_prog = std::clamp(static_cast<float>(elapsed) / static_cast<float>(daylight_min), 0.0f, 1.0f);
      next_event_min = (set_min >= now_min) ? (set_min - now_min) : (1440 - now_min + set_min);
    } else if (!std::isnan(ws.sun_azimuth)) {
      day_prog = std::clamp((ws.sun_azimuth - 60.0f) / 240.0f, 0.04f, 0.96f);
    }
  } else {
    if (has_rise && has_set && now_min >= 0) {
      const int night_len = std::max(60, 1440 - std::max(60, daylight_min));
      const int since_set = (now_min >= set_min) ? (now_min - set_min) : (1440 - set_min + now_min);
      day_prog = std::clamp(static_cast<float>(since_set) / static_cast<float>(night_len), 0.0f, 1.0f);
      next_event_min = (rise_min >= now_min) ? (rise_min - now_min) : (1440 - now_min + rise_min);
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

  const int ew_off = std::max(dp_px(16), static_cast<int>(anchor_r) + dp_px(11));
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

  // Elevation status + Daylight / next-event telemetry above Sunrise & Sunset.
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

  char tele_buf[56] = "";
  if (daylight_min > 0 && next_event_min >= 0) {
    char d_hm[16], n_hm[16];
    format_duration_hm(daylight_min, d_hm, sizeof(d_hm));
    format_duration_hm(next_event_min, n_hm, sizeof(n_hm));
    if (ly.safe_span(tele_y, dp_px(14)) >= dp_px(320)) {
      std::snprintf(tele_buf, sizeof(tele_buf), "Daylight %s • %s in %s",
                    d_hm, above_horizon ? "Sunset" : "Sunrise", n_hm);
    } else {
      std::snprintf(tele_buf, sizeof(tele_buf), "%s in %s",
                    above_horizon ? "Sunset" : "Sunrise", n_hm);
    }
  } else if (daylight_min > 0) {
    char d_hm[16];
    format_duration_hm(daylight_min, d_hm, sizeof(d_hm));
    std::snprintf(tele_buf, sizeof(tele_buf), "Daylight %s", d_hm);
  }
  if (tele_buf[0] != '\0') {
    const std::string fit_t = fit_text_to_width_font(tele_buf, ly.safe_span(tele_y, dp_px(16)), ctx.font_small);
    ui::shadow_print(it, cx, tele_y, ctx.font_small, ctx.col_white, UiTextAlign::CENTER, fit_t.c_str(), true);
  }

  char s_rise[24], s_set[24];
  format_iso_time_to(ws.sun_next_rising, prefs.is_24h_format, s_rise, sizeof(s_rise));
  format_iso_time_to(ws.sun_next_setting, prefs.is_24h_format, s_set, sizeof(s_set));

  const int avail_w = std::min(ly.max_content_w(480), ly.safe_span(rise_set_y, dp_px(16)));
  const int pair_gap = std::clamp(avail_w / 14, dp_px(14), dp_px(36));
  auto measure_small = [&](const char *txt) -> int {
    if (ctx.font_small == nullptr || txt == nullptr) return 0;
    int mw = 0, mxo = 0, mbl = 0, mh = 0;
    ctx.font_small->measure(txt, &mw, &mxo, &mbl, &mh);
    return mw;
  };
  const char *rise_lbl = "Sunrise ";
  const char *set_lbl = "Sunset ";
  int w_rl = measure_small(rise_lbl);
  int w_rv = measure_small(s_rise);
  int w_sl = measure_small(set_lbl);
  int w_sv = measure_small(s_set);
  int total_w = w_rl + w_rv + pair_gap + w_sl + w_sv;
  if (total_w > avail_w) {
    rise_lbl = "Rise ";
    set_lbl = "Set ";
    w_rl = measure_small(rise_lbl);
    w_sl = measure_small(set_lbl);
    total_w = w_rl + w_rv + pair_gap + w_sl + w_sv;
  }
  if (total_w > avail_w) {
    char combined[72];
    std::snprintf(combined, sizeof(combined), "Rise %s • Set %s", s_rise, s_set);
    const std::string fit_rs = fit_text_to_width_font(combined, avail_w, ctx.font_small);
    ui::shadow_print(it, cx, rise_set_y, ctx.font_small, col_sun_gold,
                     UiTextAlign::CENTER, fit_rs.c_str(), true);
  } else {
    const int x0 = cx - total_w / 2;
    const int x_rv = x0 + w_rl;
    const int x_sl = x_rv + w_rv + pair_gap;
    const int x_sv = x_sl + w_sl;
    ui::shadow_print(it, x0,   rise_set_y, ctx.font_small, ctx.col_white, UiTextAlign::CENTER_LEFT, rise_lbl, true);
    ui::shadow_print(it, x_rv, rise_set_y, ctx.font_small, col_sun_gold,  UiTextAlign::CENTER_LEFT, s_rise,   true);
    ui::shadow_print(it, x_sl, rise_set_y, ctx.font_small, ctx.col_white, UiTextAlign::CENTER_LEFT, set_lbl,  true);
    ui::shadow_print(it, x_sv, rise_set_y, ctx.font_small, col_sun_gold,  UiTextAlign::CENTER_LEFT, s_set,    true);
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
  const int phase_y = tele_y - std::max(dp_px(26), (kAutoFonts.date + kAutoFonts.small) / 2 + dp_px(6));
  const int text_gap = std::max(dp_px(16), (kAutoFonts.date / 2) + dp_px(10));
  const int disc_top = band.top + dp_px(8);
  const int disc_span = std::max(64, (phase_y - text_gap) - disc_top);
  const int moon_cy = disc_top + disc_span / 2;
  const int max_moon_r = std::min(ly.safe_span(moon_cy, dp_px(20)) / 2, disc_span / 2);
  const int moon_r = std::clamp(max_moon_r, 34, std::max(dp_px(110), disc_span / 2));

  render_lunar_halo(it, cx, moon_cy, moon_r, false, cycle);
  render_lunar_disc(it, cx, moon_cy, moon_r, cycle);

  // Synodic age & next Full/New Moon countdown (D-108 Q8).
  constexpr double kSynodicMonth = 29.530588853;
  const double syn_day = cycle * kSynodicMonth;
  const bool next_is_full = (cycle < 0.5);
  const double days_to_next = next_is_full ? ((0.5 - cycle) * kSynodicMonth) : ((1.0 - cycle) * kSynodicMonth);
  const int d_rem = std::max(0, static_cast<int>(std::lround(days_to_next)));

  char tele_buf[56];
  if (d_rem == 0) {
    std::snprintf(tele_buf, sizeof(tele_buf), "%d%% Lit • Day %.1f • %s Tonight",
                  illum_pct, syn_day, next_is_full ? "Full" : "New");
  } else {
    std::snprintf(tele_buf, sizeof(tele_buf), "%d%% Lit • Day %.1f • %s in %dd",
                  illum_pct, syn_day, next_is_full ? "Full" : "New", d_rem);
  }

  const bool has_bd_shadow = backdrop_active();
  // Always use font_date (full Latin-1 glyph set); font_chrono_time is numeric-only and drops letters in "New Moon".
  const std::string fit_phase = fit_text_to_width_font(mp_label, ly.safe_span(phase_y, dp_px(16)), ctx.font_date);
  const std::string fit_tele = fit_text_to_width_font(tele_buf, ly.safe_span(tele_y, dp_px(16)), ctx.font_small);
  ui::glow_print(it, cx, phase_y, ctx.font_date, kChromeNightBlue,
                 kChromeNightGlow, 48, UiTextAlign::CENTER, fit_phase.c_str(),
                 /*backdrop_shadow=*/has_bd_shadow);
  ui::shadow_print(it, cx, tele_y, ctx.font_small, ctx.col_white, UiTextAlign::CENTER, fit_tele.c_str(), true);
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
  if (i == 0) {
    render_mdi_icon(it, "mdi:weather-partly-cloudy", bx, by, std::max(16, 2 * ir), fg_c, shadow, "mdi:cloud");
  } else if (i == 1) {
    ui::draw_icon_forecast_chart(it, bx, by, ir, fg_c, shadow);
  } else if (i == 2) {
    ui::draw_icon_sun(it, bx, by, ir, fg_c, shadow);
  } else {
    ui::draw_icon_crescent_moon(it, bx, by, ir, fg_c, shadow);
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

  const ContentBand band = ly.content_band(/*has_mode_bar=*/true);
  const int avail_h = band.h;
  const int temp_y = band.top + (avail_h * 22) / 100;
  const int cond_y = band.top + (avail_h * 49) / 100;
  const int hilo_y = band.top + (avail_h * 70) / 100;
  const int tele_y = band.top + (avail_h * 89) / 100;

  char temp_num[16];
  if (!std::isnan(ws.temperature)) std::snprintf(temp_num, sizeof(temp_num), "%.0f", ws.temperature);
  else std::snprintf(temp_num, sizeof(temp_num), "%s", kUnknownGlyph);
  int w_num = 0, x_off = 0, base = 0, th = 0;
  font_time->measure(temp_num, &w_num, &x_off, &base, &th);
  const int num_cx = cx - dp_px(5);
  const float deg_r = std::max(5.0f, static_cast<float>(kAutoFonts.time) * 0.092f);
  const float deg_th = std::max(2.0f, deg_r * 0.34f);
  const int deg_cx = num_cx + (w_num / 2) + static_cast<int>(deg_r * 1.9f);
  const int deg_cy = temp_y - (kAutoFonts.time * 26) / 100;

  if (backdrop_active()) {
    fast_print(it, num_cx + 2, temp_y + 2, font_time, kChromeShadow, UiTextAlign::CENTER, temp_num);
  }
  fast_print(it, num_cx, temp_y, font_time, col_white, UiTextAlign::CENTER, temp_num);
  if (backdrop_active()) fast_circle_aa(it, deg_cx + 1, deg_cy + 1, deg_r, kChromeShadow, deg_th);
  fast_circle_aa(it, deg_cx, deg_cy, deg_r, kChromeDegSilver, deg_th);

  const int cond_icon_r = std::clamp(kAutoFonts.date / 2, dp_px(12), dp_px(20));
  const int cond_icon_gap = dp_px(10);
  const int cond_max_w = std::min({ly.max_content_w(), ly.safe_span(cond_y, dp_px(16)), dp_px(360)}) -
                         (cond.empty() ? 0 : (2 * cond_icon_r + cond_icon_gap));
  const bool weather_syncing = (!sim_override_on && ws.rev == 0U && ws.epoch == 0U && cond.empty());
  const std::string raw_cond_title = weather_syncing ? std::string("Syncing...") : format_weather_title(cond, sky_night);
  const std::string cond_title = fit_text_to_width_font(raw_cond_title, std::max(60, cond_max_w), font_date);
  const UiColor cond_col = sky_night ? kChromeNightBlue : kChromeDayGold;
  if (!cond.empty() && !weather_syncing) {
    int cw = 0;
    font_date->measure(cond_title.c_str(), &cw, &x_off, &base, &th);
    const int tot_cw = 2 * cond_icon_r + cond_icon_gap + cw;
    const int start_cx = cx - tot_cw / 2;
    render_forecast_glyph(it, start_cx + cond_icon_r, cond_y, cond, cond_icon_r,
                          sky_night ? WxGlyphPhase::Night : WxGlyphPhase::Day);
    ui::shadow_print(it, start_cx + 2 * cond_icon_r + cond_icon_gap, cond_y, font_date,
                     cond_col, UiTextAlign::CENTER_LEFT, cond_title.c_str(), true);
  } else {
    ui::shadow_print(it, cx, cond_y, font_date, cond_col, UiTextAlign::CENTER, cond_title.c_str(), true);
  }

  const bool large_cur = (!LATTER_ROUND_DISPLAY && ly.frame.w_dp >= 360 && ly.frame.h_dp >= 400);
  const UiColor icon_c = kChromeTeleIce;
  const bool has_bd_shadow = backdrop_active();

  if (!std::isnan(ws.high) || !std::isnan(ws.low)) {
    char hi_str[16], lo_str[16];
    if (!std::isnan(ws.high)) std::snprintf(hi_str, sizeof(hi_str), "%.0f°", ws.high);
    else std::snprintf(hi_str, sizeof(hi_str), "%s°", kUnknownGlyph);
    if (!std::isnan(ws.low)) std::snprintf(lo_str, sizeof(lo_str), "%.0f°", ws.low);
    else std::snprintf(lo_str, sizeof(lo_str), "%s°", kUnknownGlyph);

    int w_hi = 0, w_lo = 0;
    const UiFontView hilo_font = font_date;
    hilo_font->measure(hi_str, &w_hi, &x_off, &base, &th);
    hilo_font->measure(lo_str, &w_lo, &x_off, &base, &th);
    const int arr_slot = dp_px(14), arr_pad = dp_px(8), pair_gap = dp_px(26);
    const int total_hilo_w = arr_slot + arr_pad + w_hi + pair_gap + arr_slot + arr_pad + w_lo;
    const int hilo_left = cx - (total_hilo_w / 2);
    const int up_arr_x = hilo_left + arr_slot / 2;
    const int hi_txt_x = hilo_left + arr_slot + arr_pad;
    const int dn_arr_x = hi_txt_x + w_hi + pair_gap + arr_slot / 2;
    const int lo_txt_x = dn_arr_x + (arr_slot - arr_slot / 2) + arr_pad;
    const int arr_r = std::max(7, dp_px(10));

    ui::draw_icon_arrow_v(it, up_arr_x, hilo_y, arr_r, true, kChromeDayGold, has_bd_shadow);
    ui::shadow_print(it, hi_txt_x, hilo_y, hilo_font, col_white, UiTextAlign::CENTER_LEFT, hi_str, true);
    ui::draw_icon_arrow_v(it, dn_arr_x, hilo_y, arr_r, false, icon_c, has_bd_shadow);
    ui::shadow_print(it, lo_txt_x, hilo_y, hilo_font, col_white, UiTextAlign::CENTER_LEFT, lo_str, true);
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
  const UiFontView tele_font = large_cur ? ctx.font_btn_bold : font_small;
  int w_hum = 0, w_wind = 0;
  tele_font->measure(hum_str, &w_hum, &x_off, &base, &th);
  tele_font->measure(wind_str, &w_wind, &x_off, &base, &th);
  const int drop_r = std::max(7, dp_px(10));
  const int wind_r = std::max(9, dp_px(12));
  const int ic_gap = dp_px(8);
  const int mid_gap = dp_px(22);
  const int tele_w = (2 * drop_r + ic_gap + w_hum) + mid_gap + (2 * wind_r + ic_gap + w_wind);
  const int tele_left = cx - tele_w / 2;
  const int drop_x = tele_left + drop_r;
  const int hum_x = drop_x + drop_r + ic_gap;
  const int w_icon_x = hum_x + w_hum + mid_gap + wind_r;
  ui::draw_icon_droplet(it, drop_x, tele_y, drop_r, icon_c, has_bd_shadow);
  ui::shadow_print(it, hum_x, tele_y, tele_font, col_white, UiTextAlign::CENTER_LEFT, hum_str, true);
  ui::draw_icon_wind(it, w_icon_x, tele_y, wind_r, icon_c, has_bd_shadow);
  ui::shadow_print(it, w_icon_x + wind_r + ic_gap, tele_y, tele_font, col_white, UiTextAlign::CENTER_LEFT, wind_str, true);
}

LATTER_NOINLINE void render_weather_forecast_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                     const WeatherState &ws) {
  const int cx = ctx.cx;
  const UiFontView font_date = ctx.font_date;
  const UiFontView font_small = ctx.font_small;
  const UiColor col_white = ctx.col_white;
  const UiColor col_slate = ctx.col_slate;
  render_page_header(it, cx, "FORECAST", font_small);

  struct DayForecast {
    std::string day, high, low, cond;
    float hi_f{0.0f};
    float lo_f{0.0f};
    bool has_hi{false};
    bool has_lo{false};
  };
  const bool is_metric = (!ws.temp_unit.empty() && (ws.temp_unit.find('C') != std::string::npos ||
                                                    ws.temp_unit.find('c') != std::string::npos));
  DayForecast fc_days[5];
  int fc_count = 0;
  float week_min_f = 999.0f;
  float week_max_f = -999.0f;
  {
    std::string_view recs[5];
    const size_t n = proto_split_fields(ws.forecast_5d, recs, 5, kProtocolRecordSep);
    for (size_t r = 0; r < n; r++) {
      std::string_view f[4];
      if (proto_split_fields(recs[r], f, 4, '|') != 4) continue;
      DayForecast &df = fc_days[fc_count++];
      df.day = std::string(f[0]);
      df.cond = std::string(f[1]);
      df.high = f[2].empty() ? std::string(kUnknownGlyph) : std::string(f[2]);
      df.low = f[3].empty() ? std::string(kUnknownGlyph) : std::string(f[3]);
      df.has_hi = parse_forecast_temp_f(df.high, is_metric, df.hi_f);
      df.has_lo = parse_forecast_temp_f(df.low, is_metric, df.lo_f);
      if (df.has_lo) week_min_f = std::min(week_min_f, df.lo_f);
      if (df.has_hi) week_max_f = std::max(week_max_f, df.hi_f);
    }
  }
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

  for (int i = 0; i < fc_count && i < 5; i++) {
    const int ry = fg.fc_top_y + i * fg.fc_step_y;
    const auto &d = fc_days[i];
    if (i > 0) {
      const int div_y = ry - fg.fc_step_y / 2;
      const int div_hw = std::min(fg.row_hw, layout().safe_span(div_y, dp_px(16)) / 2);
      fast_hline(it, cx - div_hw, div_y, 2 * div_hw, kChromeCardBorder);
    }
    if (!d.cond.empty()) render_forecast_glyph(it, fg.x_glyph, ry, d.cond, icon_r);

    const std::string hi_str = (d.high == kUnknownGlyph) ? d.high : d.high + "°";
    const std::string lo_str = (d.low == kUnknownGlyph) ? d.low : d.low + "°";
    ui::shadow_print(it, fg.x_day, ry, row_font, col_white,
                     UiTextAlign::CENTER, d.day.c_str(), true);
    if (fg.show_cond && fg.cond_max_w > 0) {
      const std::string c_txt = fit_text_to_width_font(
          format_forecast_short_name(d.cond), fg.cond_max_w, row_font);
      ui::shadow_print(it, fg.x_cond, ry, row_font, col_white, UiTextAlign::CENTER_LEFT, c_txt.c_str(), true);
    }
    ui::shadow_print(it, fg.x_lo, ry, row_font, col_white, UiTextAlign::CENTER_RIGHT, lo_str.c_str(), true);
    ui::shadow_print(it, fg.x_hi, ry, row_font, col_white, UiTextAlign::CENTER_RIGHT, hi_str.c_str(), true);

    // Adaptive 5-day Thermal Range Bar.
    const int bar_y0 = ry - fg.bar_h / 2;
    fill_round_rect_aa(it, fg.bar_x0, bar_y0, fg.bar_w, fg.bar_h, bar_r, kChromeThermalTrack);
    if (d.has_lo && d.has_hi && week_max_f > week_min_f - 0.5f) {
      const float t_lo = std::clamp((d.lo_f - week_min_f) / week_span, 0.0f, 1.0f);
      const float t_hi = std::clamp((d.hi_f - week_min_f) / week_span, t_lo, 1.0f);
      const int seg_x0 = fg.bar_x0 + static_cast<int>(std::lround(t_lo * static_cast<float>(fg.bar_w)));
      const int seg_x1 = fg.bar_x0 + static_cast<int>(std::lround(t_hi * static_cast<float>(fg.bar_w)));
      const int seg_w = std::max(fg.bar_h, seg_x1 - seg_x0);
      const int cl_x0 = std::min(seg_x0, fg.bar_x0 + fg.bar_w - seg_w);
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
  const bool sim_override_on = (!weather_sim_opt.empty() && weather_sim_opt != "Live (Home Assistant)");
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


}  // namespace latter_ui
