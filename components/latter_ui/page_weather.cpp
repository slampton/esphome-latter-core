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

bool resolve_iso_local_hm(const std::string &iso_str, ParsedIsoTimestamp &out_ts,
                          int &out_h, int &out_m) noexcept {
  if (!parse_iso_timestamp_components(iso_str, out_ts)) return false;
  if (!out_ts.has_tz) {
    out_h = out_ts.hour;
    out_m = out_ts.minute;
    return true;
  }
  const LocalTzInfo &tz = area_ctx_state().local_tz;
  if (tz.valid) {
    const int64_t loc_sec = out_ts.utc_epoch_sec + static_cast<int64_t>(tz.utc_offset_min) * 60LL;
    const int rem = static_cast<int>(((loc_sec % 86400LL) + 86400LL) % 86400LL);
    out_h = rem / 3600;
    out_m = (rem % 3600) / 60;
    return true;
  }
  const time_t t = static_cast<time_t>(out_ts.utc_epoch_sec);
  struct tm tm_loc = {};
  portable_localtime(&t, &tm_loc);
  out_h = tm_loc.tm_hour;
  out_m = tm_loc.tm_min;
  return true;
}

// Extract local-day minutes [0..1439] from an ISO-8601 timestamp string.
bool parse_iso_local_minutes(const std::string &iso_str, int &out_min) noexcept {
  ParsedIsoTimestamp ts{};
  int h = 0, m = 0;
  if (!resolve_iso_local_hm(iso_str, ts, h, m)) return false;
  out_min = h * 60 + m;
  return true;
}

void format_iso_time_to(const std::string &iso_str, bool is_24h, char *out, size_t out_sz) {
  if (out == nullptr || out_sz == 0U) return;
  ParsedIsoTimestamp ts{};
  int h = 0, m = 0;
  if (!resolve_iso_local_hm(iso_str, ts, h, m)) {
    std::snprintf(out, out_sz, "%s", kUnknownGlyph);
    return;
  }
  if (ts.has_tz && area_ctx_state().local_tz.valid) {
    (void)format_iso_time_with_offset(iso_str, is_24h, area_ctx_state().local_tz.utc_offset_min, out, out_sz);
    return;
  }
  format_hhmm_clock_to(h, m, is_24h, out, out_sz);
}

const char *wind_bearing_to_cardinal(float deg) {
  if (std::isnan(deg)) return "";
  static constexpr const char *kDirs[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  const float norm = std::fmod(deg + 360.0f, 360.0f);
  const int idx = static_cast<int>(std::floor((norm + 22.5f) / 45.0f)) & 7;
  return kDirs[idx];
}

enum class WxGlyphKind : uint8_t {
  Clear = 0,
  PartlyCloudy,
  Rain,
  Snow,
  Storm,
  Wind,
  Fog,
  Cloud,
};

struct WeatherCondInfo {
  std::string_view key;
  const char *short_lbl;
  const char *day_title;
  const char *night_title;
  WxGlyphKind glyph;
};

const WeatherCondInfo *find_weather_cond_info(std::string_view key) noexcept {
  static constexpr WeatherCondInfo kTable[] = {
      {"partlycloudy",    "P.Cloudy",    "Partly Cloudy", "Partly Cloudy", WxGlyphKind::PartlyCloudy},
      {"partly-cloudy",   "P.Cloudy",    "Partly Cloudy", "Partly Cloudy", WxGlyphKind::PartlyCloudy},
      {"mostlycloudy",    "M.Cloudy",    "Mostly Cloudy", "Mostly Cloudy", WxGlyphKind::PartlyCloudy},
      {"mostly-cloudy",   "M.Cloudy",    "Mostly Cloudy", "Mostly Cloudy", WxGlyphKind::Cloud},
      {"mostlysunny",     "M.Sunny",     "Mostly Sunny",  "Mostly Clear",  WxGlyphKind::PartlyCloudy},
      {"mostly-sunny",    "M.Sunny",     "Mostly Sunny",  "Mostly Clear",  WxGlyphKind::Cloud},
      {"partlysunny",     "P.Sunny",     "Partly Sunny",  "Partly Cloudy", WxGlyphKind::PartlyCloudy},
      {"partly-sunny",    "P.Sunny",     "Partly Sunny",  "Partly Cloudy", WxGlyphKind::Cloud},
      {"clear-night",     "Clear",       "Sunny",         "Clear Night",   WxGlyphKind::Clear},
      {"clearnight",      "Clear",       "Sunny",         "Clear Night",   WxGlyphKind::Clear},
      {"sunny",           "Sunny",       "Sunny",         "Clear Night",   WxGlyphKind::Clear},
      {"clear-day",       "Sunny",       "Sunny",         "Clear Night",   WxGlyphKind::Clear},
      {"clearday",        "Sunny",       "Sunny",         "Clear Night",   WxGlyphKind::Clear},
      {"clear",           "Sunny",       "Sunny",         "Clear Night",   WxGlyphKind::Clear},
      {"rainy",           "Rain",        "Rainy",         "Rainy",         WxGlyphKind::Rain},
      {"drizzle",         "Rain",        "Rainy",         "Rainy",         WxGlyphKind::Rain},
      {"pouring",         "Rain",        "Heavy Rain",    "Heavy Rain",    WxGlyphKind::Rain},
      {"heavy-rain",      "Rain",        "Heavy Rain",    "Heavy Rain",    WxGlyphKind::Rain},
      {"cloudy",          "Cloudy",      "Cloudy",        "Cloudy",        WxGlyphKind::Cloud},
      {"overcast",        "Cloudy",      "Cloudy",        "Cloudy",        WxGlyphKind::Cloud},
      {"snowy",           "Snow",        "Snowy",         "Snowy",         WxGlyphKind::Snow},
      {"hail",            "Hail",        "Hail",          "Hail",          WxGlyphKind::Snow},
      {"lightning",       "Storm",       "Lightning",     "Lightning",     WxGlyphKind::Storm},
      {"lightning-rainy", "Storm",       "Thunderstorm",  "Thunderstorm",  WxGlyphKind::Storm},
      {"thunderstorm",    "Storm",       "Thunderstorm",  "Thunderstorm",  WxGlyphKind::Storm},
      {"snowy-rainy",     "Sleet",       "Sleet & Mix",   "Sleet & Mix",   WxGlyphKind::Snow},
      {"sleet",           "Sleet",       "Sleet & Mix",   "Sleet & Mix",   WxGlyphKind::Snow},
      {"windy",           "Windy",       "Windy",         "Windy",         WxGlyphKind::Wind},
      {"windy-variant",   "Windy",       "Windy",         "Windy",         WxGlyphKind::Wind},
      {"breezy",          "Windy",       "Windy",         "Windy",         WxGlyphKind::Wind},
      {"fog",             "Fog",         "Fog & Mist",    "Fog & Mist",    WxGlyphKind::Fog},
      {"foggy",           "Fog",         "Fog & Mist",    "Fog & Mist",    WxGlyphKind::Fog},
      {"mist",            "Mist",        "Mist & Haze",   "Mist & Haze",   WxGlyphKind::Fog},
      {"misty",           "Mist",        "Mist & Haze",   "Mist & Haze",   WxGlyphKind::Fog},
      {"haze",            "Mist",        "Mist & Haze",   "Mist & Haze",   WxGlyphKind::Fog},
      {"exceptional",     "Exceptional", "Severe Alert",  "Severe Alert",  WxGlyphKind::Cloud},
  };
  for (const auto &entry : kTable) {
    if (entry.key == key) return &entry;
  }
  return nullptr;
}

inline WxGlyphKind classify_wx_glyph(std::string_view key) noexcept {
  const auto *info = find_weather_cond_info(key);
  return (info != nullptr) ? info->glyph : WxGlyphKind::Cloud;
}

std::string humanize_wx_slug(std::string s, bool title_case_words) {
  bool cap_next = true;
  for (char &c : s) {
    if (c == '-' || c == '_') {
      c = ' ';
      cap_next = title_case_words;
    } else if (cap_next) {
      c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
      cap_next = false;
    } else if (title_case_words) {
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
  }
  return s;
}

std::string format_forecast_short_name(const std::string &c) {
  if (c.empty()) return kUnknownGlyph;
  if (const auto *info = find_weather_cond_info(c)) return info->short_lbl;
  return humanize_wx_slug(c, false);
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
  const WxGlyphKind kind = classify_wx_glyph(c_name);
  if (kind == WxGlyphKind::Clear) {
    out_left_r = S(night_glyph ? 8.2f : 11.6f);
    out_right_r = S(night_glyph ? 6.2f : 11.6f);
  } else if (kind == WxGlyphKind::PartlyCloudy) {
    out_left_r = S(night_glyph ? 10.1f : 11.2f);
    out_right_r = S(10.8f);
  } else {
    const float r = (kind == WxGlyphKind::Wind) ? 9.0f
                    : (kind == WxGlyphKind::Fog) ? 9.5f
                    : (kind == WxGlyphKind::Cloud) ? 9.9f
                                                   : 9.1f;
    out_left_r = out_right_r = S(r);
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
  const int bot_pad = std::max(dp_px(10), (kAutoFonts.small + 1) / 2);
  const int base_rp = std::max(dp_px(24), kAutoFonts.small + dp_px(10));
  const int base_hor_gap = std::max(dp_px(24), kAutoFonts.small / 2 + dp_px(18));
  const int dome_top_pad = dp_px(16);
  const int ew_margin = dp_px(24);
  const int side_inset = dp_px(10);
  const int base_arc_cy = (band.bot - bot_pad) - 2 * base_rp - base_hor_gap;
  const int max_ry = std::max(44, base_arc_cy - (band.top + dome_top_pad));
  const int max_rx0 = std::max(
      44, std::min(ly.safe_span(base_arc_cy, side_inset),
                   ly.safe_span(std::max(band.top, base_arc_cy - max_ry / 2), side_inset)) / 2 - ew_margin);
  const int raw_arc_r = std::max(44, std::min(max_rx0, max_ry));
  const int extra_h = std::max(0, max_ry - raw_arc_r);
  const int row_pitch = base_rp + std::min(dp_px(4), std::max(0, extra_h - dp_px(32)) / 12);
  const int hor_gap = base_hor_gap + std::min(dp_px(8), std::max(0, extra_h - dp_px(24)) / 5);
  const int used_h = dome_top_pad + raw_arc_r + hor_gap + 2 * row_pitch + bot_pad;
  const int shift_up = (std::max(0, band.h - used_h) * 55) / 100;
  const int rise_set_y = band.bot - bot_pad - shift_up;
  const int tele_y = rise_set_y - row_pitch;
  const int status_y = tele_y - row_pitch;
  const int arc_cy = status_y - hor_gap;
  const int max_rx_lifted = std::max(
      44, std::min(ly.safe_span(arc_cy, side_inset),
                   ly.safe_span(std::max(band.top, arc_cy - (raw_arc_r * 707) / 1000), side_inset)) / 2 - ew_margin);
  const int arc_r = std::min(raw_arc_r, max_rx_lifted);
  const int ew_off = std::max(dp_px(16), std::max(3, dp_px(4)) + dp_px(11));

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

}  // namespace

std::string format_weather_title(const std::string &c_in, bool is_night) {
  if (c_in.empty()) return "Unavailable";
  if (const auto *info = find_weather_cond_info(c_in)) {
    return is_night ? info->night_title : info->day_title;
  }
  return humanize_wx_slug(c_in, true);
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

  switch (classify_wx_glyph(c_name)) {
    case WxGlyphKind::Clear:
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
      break;
    case WxGlyphKind::PartlyCloudy:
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
      break;
    case WxGlyphKind::Rain:
      draw_layered_cloud(gx, gy - S(2.8f), 0.96f, kChromeWxCloudTop, kChromeWxCloudShade);
      for (int d = -1; d <= 1; ++d) {
        const float x0 = static_cast<float>(gx + d * S(4.5f));
        const float y0 = static_cast<float>(gy + S(4.5f));
        ui::draw_aa_line(it, x0 + 1.0f, y0 + 1.0f, x0 - SF(1.8f) + 1.0f, y0 + SF(5.0f) + 1.0f,
                         stroke, kChromeShadow, 160);
        ui::draw_aa_line(it, x0, y0, x0 - SF(1.8f), y0 + SF(5.0f), stroke, kChromeWxRain, 245);
      }
      break;
    case WxGlyphKind::Snow: {
      draw_layered_cloud(gx, gy - S(2.8f), 0.96f, kChromeWxCloudTop, kChromeWxCloudShade);
      const float fr = std::max(1.6f, SF(2.0f));
      ui::draw_aa_disc(it, static_cast<float>(gx - S(4.5f)), static_cast<float>(gy + S(6.5f)), fr, kChromeWxSnow, 245);
      ui::draw_aa_disc(it, static_cast<float>(gx + S(4.5f)), static_cast<float>(gy + S(6.5f)), fr, kChromeWxSnow, 245);
      ui::draw_aa_disc(it, static_cast<float>(gx), static_cast<float>(gy + S(9.2f)), fr, kChromeWxSnow, 245);
      break;
    }
    case WxGlyphKind::Storm:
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
      break;
    case WxGlyphKind::Wind:
      ui::draw_aa_line(it, static_cast<float>(gx - S(9.0f)), static_cast<float>(gy - S(3.5f)),
                       static_cast<float>(gx + S(6.0f)), static_cast<float>(gy - S(3.5f)),
                       stroke, kChromeWxCloudTop, 235);
      ui::draw_aa_line(it, static_cast<float>(gx - S(6.5f)), static_cast<float>(gy + S(1.0f)),
                       static_cast<float>(gx + S(9.0f)), static_cast<float>(gy + S(1.0f)),
                       stroke, kChromeWxRain, 235);
      ui::draw_aa_line(it, static_cast<float>(gx - S(5.0f)), static_cast<float>(gy + S(5.5f)),
                       static_cast<float>(gx + S(4.5f)), static_cast<float>(gy + S(5.5f)),
                       stroke, kChromeWxCloudShade, 215);
      break;
    case WxGlyphKind::Fog:
      draw_layered_cloud(gx, gy - S(3.8f), 0.78f, kChromeWxFog, kChromeWxCloudShade);
      for (int l = 0; l < 3; ++l) {
        const float ly_f = static_cast<float>(gy + S(2.0f + l * 3.4f));
        const float hw_f = SF((l == 1) ? 9.5f : 7.5f);
        ui::draw_aa_line(it, static_cast<float>(gx) - hw_f, ly_f, static_cast<float>(gx) + hw_f, ly_f,
                         stroke, kChromeWxFog, 215 - l * 28);
      }
      break;
    case WxGlyphKind::Cloud:
    default:
      draw_layered_cloud(gx, gy, 1.05f, kChromeWxCloudTop, kChromeWxCloudShade);
      break;
  }
}

void draw_weather_mode_icon(Rgb565Surface &it, int i, int bx, int by, int ir,
                            UiColor fg_c, bool shadow, void *) {
  static constexpr const char *kIcons[4][2] = {
      {"mdi:weather-partly-cloudy", "mdi:cloud"},
      {"mdi:calendar-week", "mdi:chart-line"},
      {"mdi:white-balance-sunny", "mdi:weather-sunny"},
      {"mdi:moon-waning-crescent", "mdi:weather-night"},
  };
  const int idx = std::clamp(i, 0, 3);
  render_mdi_icon(it, kIcons[idx][0], bx, by, std::max(16, 2 * ir), fg_c, shadow, kIcons[idx][1]);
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
  const bool large_cur = (!ly.is_round && ly.frame.w_dp >= 360 && ly.frame.h_dp >= 400);
  const int tele_fh = large_cur ? kAutoFonts.btn_bold : kAutoFonts.small;
  const int hh0 = (kAutoFonts.time * 37) / 100;
  const int hh1 = (kAutoFonts.date * 37) / 100;
  const int hh2 = hh1;
  const int hh3 = (tele_fh * 37) / 100;
  const int ink_sum = 2 * (hh0 + hh1 + hh2 + hh3);
  const int ideal_tc = dp_px(30);
  const int ideal_ch = dp_px(32);
  const int ideal_ht = dp_px(29);
  const int ideal_sum = ideal_tc + ideal_ch + ideal_ht;
  const int avail_gaps = std::max(dp_px(24), band.h - ink_sum - dp_px(32));
  int gap_tc = ideal_tc, gap_ch = ideal_ch, gap_ht = ideal_ht;
  if (avail_gaps < ideal_sum && ideal_sum > 0) {
    gap_tc = (ideal_tc * avail_gaps) / ideal_sum;
    gap_ch = (ideal_ch * avail_gaps) / ideal_sum;
    gap_ht = std::max(4, avail_gaps - gap_tc - gap_ch);
  } else {
    const int boost = std::min(dp_px(4), ((avail_gaps - ideal_sum) * 10) / 300);
    gap_tc += boost;
    gap_ch += boost;
    gap_ht += boost;
  }
  const int top_ink = band.top + (band.h - (ink_sum + gap_tc + gap_ch + gap_ht)) / 2;
  const int temp_y = top_ink + hh0;
  const int cond_y = temp_y + hh0 + gap_tc + hh1;
  const int hilo_y = cond_y + hh1 + gap_ch + hh2;
  const int tele_y = hilo_y + hh2 + gap_ht + hh3;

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

  const UiColor icon_c = kChromeTeleIce;
  const bool has_bd_shadow = backdrop_active();

  auto draw_fitted_pair_row = [&](int y, const char *l_mdi, int l_sz, UiColor l_ic_col, const char *l_txt,
                                  const char *r_mdi, int r_sz, UiColor r_ic_col, std::string r_txt,
                                  UiFontView f0, int g0, UiFontView f1, int g1,
                                  UiFontView f2, int g2, bool fit_rhs) {
    int lx0 = 0, lx1 = l_sz, rx0 = 0, rx1 = r_sz;
    measure_mdi_ink_x(l_mdi, l_sz, lx0, lx1);
    measure_mdi_ink_x(r_mdi, r_sz, rx0, rx1);
    const int lw = std::max(1, lx1 - lx0);
    const int rw = std::max(1, rx1 - rx0);
    const int max_w = std::min(ly.max_content_w(), ly.safe_span(y, dp_px(14)));
    const int ic_gap = dp_px(7);
    const UiFontView fonts[3] = {f0, f1, f2};
    const int gaps[3] = {g0, g1, g2};
    UiFontView font = f0;
    int mid_gap = g0, l_tx0 = 0, r_tx0 = 0, l_tw = 0, r_tw = 0, tot_w = 0;
    for (int step = 0; step < 3; ++step) {
      if (fonts[step] == nullptr || (step > 0 && fonts[step].handle == font.handle)) continue;
      font = fonts[step];
      mid_gap = gaps[step];
      l_tw = measure_text_ink_w(font, l_txt, l_tx0);
      r_tw = measure_text_ink_w(font, r_txt.c_str(), r_tx0);
      tot_w = lw + ic_gap + l_tw + mid_gap + rw + ic_gap + r_tw;
      if (tot_w <= max_w) break;
    }
    if (tot_w > max_w) {
      mid_gap = std::max(dp_px(8), mid_gap - (tot_w - max_w));
      if (fit_rhs) {
        const int avail_r = std::max(24, max_w - (lw + ic_gap + l_tw + mid_gap + rw + ic_gap));
        r_txt = fit_text_to_width_font(r_txt, avail_r, font);
        r_tw = measure_text_ink_w(font, r_txt.c_str(), r_tx0);
      }
      tot_w = lw + ic_gap + l_tw + mid_gap + rw + ic_gap + r_tw;
    }
    const int left = cx - (tot_w / 2);
    const int l_txt_x = left + lw + ic_gap;
    const int r_left = l_txt_x + l_tw + mid_gap;
    render_mdi_icon(it, l_mdi, left + (l_sz / 2) - lx0, y, l_sz, l_ic_col, has_bd_shadow);
    ui::shadow_print(it, l_txt_x - l_tx0, y, font, col_white, UiTextAlign::CENTER_LEFT, l_txt, true);
    render_mdi_icon(it, r_mdi, r_left + (r_sz / 2) - rx0, y, r_sz, r_ic_col, has_bd_shadow);
    ui::shadow_print(it, r_left + rw + ic_gap - r_tx0, y, font, col_white, UiTextAlign::CENTER_LEFT, r_txt.c_str(), true);
  };

  if (!std::isnan(ws.high) || !std::isnan(ws.low)) {
    char hi_str[16], lo_str[16];
    if (!std::isnan(ws.high)) std::snprintf(hi_str, sizeof(hi_str), "%.0f°", ws.high);
    else std::snprintf(hi_str, sizeof(hi_str), "%s°", kUnknownGlyph);
    if (!std::isnan(ws.low)) std::snprintf(lo_str, sizeof(lo_str), "%.0f°", ws.low);
    else std::snprintf(lo_str, sizeof(lo_str), "%s°", kUnknownGlyph);
    const int arr_size = std::max(12, 2 * std::max(7, dp_px(10)));
    draw_fitted_pair_row(hilo_y, "mdi:arrow-up", arr_size, kChromeDayGold, hi_str,
                         "mdi:arrow-down", arr_size, icon_c, lo_str,
                         font_date, dp_px(26), font_small, dp_px(16), nullptr, 0, false);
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
  const int drop_size = std::max(12, 2 * std::max(7, dp_px(10)));
  const int wind_size = std::max(12, 2 * std::max(9, dp_px(12)));
  draw_fitted_pair_row(tele_y, "mdi:water", drop_size, icon_c, hum_str,
                       "mdi:weather-windy", wind_size, icon_c, wind_str,
                       large_cur ? ctx.font_btn_bold : font_small, dp_px(24),
                       font_small, dp_px(16), ctx.font_micro, dp_px(12), true);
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
  const int lim = std::min<int>(std::max(0, max_days),
                                std::min<int>(ws.forecast_5d_count, static_cast<int>(ws.forecast_5d.size())));
  int fc_count = 0;
  for (int i = 0; i < lim; ++i) {
    const auto &rec = ws.forecast_5d[static_cast<size_t>(i)];
    ForecastDayView &df = fc_days[fc_count++];
    copy_trunc(df.day, sizeof(df.day), rec.day);
    df.cond = rec.cond;
    copy_trunc_temp(df.hi_str, sizeof(df.hi_str), rec.high);
    copy_trunc_temp(df.lo_str, sizeof(df.lo_str), rec.low);
    df.has_hi = parse_forecast_temp_f(rec.high, is_metric, df.hi_f);
    df.has_lo = parse_forecast_temp_f(rec.low, is_metric, df.lo_f);
    if (df.has_lo) week_min_f = std::min(week_min_f, df.lo_f);
    if (df.has_hi) week_max_f = std::max(week_max_f, df.hi_f);
  }
  return fc_count;
}

LATTER_NOINLINE void render_weather_forecast_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                     const WeatherState &ws) {
  const auto ly = layout();
  const int cx = ctx.cx;
  const UiFontView font_small = ctx.font_small;
  const UiFontView row_font = font_small;
  const UiColor col_white = ctx.col_white;
  const UiColor col_slate = ctx.col_slate;
  render_page_header(it, cx, "FORECAST", font_small);

  ForecastDayView fc_days[5];
  float week_min_f = 999.0f;
  float week_max_f = -999.0f;
  const int fc_count = load_weather_forecast_days(ws, fc_days, 5, week_min_f, week_max_f);
  if (fc_count == 0) {
    render_empty_state(it, cx, SCREEN_CY, "Forecast not available yet", row_font, col_slate);
  } else {
    bool dummy_night = false;
    apply_weather_sim_override(ctx.weather_sim_opt, fc_days[0].cond, dummy_night);
  }
  const float week_span = std::max(1.0f, week_max_f - week_min_f);

  const int content_top = ly.hdr_y + dp_px(26);
  const int content_bot = ly.mode_bar_zone_top() - dp_px(10);
  const int avail_h = std::max(120, content_bot - content_top);
  const int fc_step_y = std::clamp(avail_h / 5, dp_px(34), std::max(dp_px(56), kAutoFonts.small + dp_px(34)));
  const int fc_top_y = content_top + (avail_h - 4 * fc_step_y) / 2;
  const int margin = dp_px(14);
  const int max_col = std::max(dp_px(440), std::min(SCREEN_W - 2 * margin, dp_px(620)));
  int row_w = std::max(180, std::min({max_col,
                                      ly.safe_span(fc_top_y, margin),
                                      ly.safe_span(fc_top_y + 4 * fc_step_y, margin)}));
  const bool show_cond = (!ly.is_round && (row_w >= 560 || row_w >= dp_px(430)));
  if (show_cond) {
    const int wide_cap = std::min(SCREEN_W - 2 * dp_px(28), dp_px(560));
    if (wide_cap < row_w) row_w = std::max(180, wide_cap);
  }
  const int row_hw = row_w / 2;
  const int left = cx - row_hw;
  const int right = cx + row_hw;
  const int day_w = std::clamp((kAutoFonts.small * 22) / 10, dp_px(46), (row_w * 19) / 100);
  const int glyph_w = std::clamp(dp_px(34), 26, (row_w * 13) / 100);
  const int temp_col_w = std::clamp((kAutoFonts.small * 20) / 10, dp_px(40), (row_w * 16) / 100);
  const int cond_max_w = show_cond ? std::clamp((row_w * 19) / 100, dp_px(78), dp_px(116)) : 0;
  const int day_gap = dp_px(show_cond ? 28 : 12);
  const int bpad = dp_px(show_cond ? 10 : 8);
  int x_day = left + day_w / 2;
  int x_glyph = left + day_w + day_gap + glyph_w / 2;
  int x_cond = left + day_w + day_gap + glyph_w + dp_px(show_cond ? 22 : 10);
  int x_hi = right;
  int x_lo = (show_cond ? (x_cond + cond_max_w + dp_px(18))
                        : (left + day_w + day_gap + glyph_w + dp_px(6))) + temp_col_w;
  int bar_x0 = x_lo + bpad;
  int bar_w = std::max(dp_px(28), (x_hi - temp_col_w - bpad) - bar_x0);
  const int bar_h = std::clamp(dp_px(7), 6, 12);
  const int icon_r = std::clamp(fc_step_y / 3, dp_px(11), dp_px(17));
  const float bar_r = 0.5f * static_cast<float>(bar_h);

  int cond_x0s[5]{};
  if (show_cond && cond_max_w > 0) {
    for (int i = 0; i < fc_count && i < 5; i++) {
      const std::string fitted =
          fit_text_to_width_font(format_forecast_short_name(fc_days[i].cond), cond_max_w, row_font);
      copy_trunc(fc_days[i].cond_txt, sizeof(fc_days[i].cond_txt), fitted);
    }
  }

  // On wide panels showing condition words, measure the visible 5-day ink extents once so
  // Day / Icon / Condition / Lo-Bar-Hi distribute evenly without crowding the left three columns (D-128).
  if (show_cond && cond_max_w > 0 && fc_count > 0) {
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
    max_cond_w = std::clamp(max_cond_w, std::min(cond_max_w, dp_px(44)), cond_max_w);
    const int icon_vis_w = std::max(16, (icon_r * 176) / 100);
    const int bar_pad = dp_px(10);
    const int span_w = right - left;
    const int target_bar = std::clamp((span_w * 28) / 100, dp_px(80), dp_px(160));
    const int raw_slack = span_w - (max_day_w + icon_vis_w + max_cond_w + max_lo_w + 2 * bar_pad + target_bar + max_hi_w);
    if (raw_slack >= dp_px(30)) {
      const int slack = std::min(raw_slack, dp_px(84));
      const int g_day_icon = (slack * 38) / 100;
      const int g_icon_cond = (slack * 32) / 100;
      const int g_cond_lo = slack - g_day_icon - g_icon_cond;
      x_day = left + max_day_w / 2;
      x_glyph = left + max_day_w + g_day_icon + icon_vis_w / 2;
      x_cond = left + max_day_w + g_day_icon + icon_vis_w + g_icon_cond;
      x_lo = x_cond + max_cond_w + g_cond_lo + max_lo_w;
      bar_x0 = x_lo + bar_pad;
      x_hi = right;
      bar_w = std::max(dp_px(28), (x_hi - max_hi_w - bar_pad) - bar_x0);
    }
  }

  for (int i = 0; i < fc_count && i < 5; i++) {
    const int ry = fc_top_y + i * fc_step_y;
    const auto &d = fc_days[i];
    if (i > 0) {
      const int div_y = ry - fc_step_y / 2;
      const int div_hw = std::min(row_hw, ly.safe_span(div_y, dp_px(16)) / 2);
      fast_hline(it, cx - div_hw, div_y, 2 * div_hw, kChromeCardBorder);
    }
    if (!d.cond.empty()) render_forecast_glyph(it, x_glyph, ry, d.cond, icon_r);

    ui::shadow_print(it, x_day, ry, row_font, col_white,
                     UiTextAlign::CENTER, d.day, true);
    if (show_cond && cond_max_w > 0) {
      ui::shadow_print(it, x_cond - cond_x0s[i], ry, row_font, col_white,
                       UiTextAlign::CENTER_LEFT, d.cond_txt, true);
    }
    ui::shadow_print(it, x_lo, ry, row_font, col_white, UiTextAlign::CENTER_RIGHT, d.lo_str, true);
    ui::shadow_print(it, x_hi, ry, row_font, col_white, UiTextAlign::CENTER_RIGHT, d.hi_str, true);

    // Adaptive 5-day Thermal Range Bar.
    const int bar_y0 = ry - bar_h / 2;
    fill_round_rect_aa(it, bar_x0, bar_y0, bar_w, bar_h, bar_r, kChromeThermalTrack);
    if (d.has_lo && d.has_hi && week_max_f > week_min_f - 0.5f) {
      const float t_lo = std::clamp((d.lo_f - week_min_f) / week_span, 0.0f, 1.0f);
      const float t_hi = std::clamp((d.hi_f - week_min_f) / week_span, t_lo, 1.0f);
      const int seg_x0 = bar_x0 + static_cast<int>(std::lround(t_lo * static_cast<float>(bar_w)));
      const int seg_x1 = bar_x0 + static_cast<int>(std::lround(t_hi * static_cast<float>(bar_w)));
      const int seg_w = std::max(bar_h, seg_x1 - seg_x0);
      const int cl_x0 = std::min(seg_x0, bar_x0 + bar_w - seg_w);
      const int cap_r = bar_h / 2;
      const float rf = static_cast<float>(cap_r);
      const float r2 = rf * rf;
      for (int dx = 0; dx < seg_w; ++dx) {
        const float u = (seg_w > 1) ? (static_cast<float>(dx) / static_cast<float>(seg_w - 1)) : 0.5f;
        const UiColor col = thermal_temp_color(d.lo_f + u * (d.hi_f - d.lo_f));
        int col_y0 = bar_y0;
        int col_h = bar_h;
        const int edge_dx = std::min(dx, seg_w - 1 - dx);
        if (edge_dx < cap_r) {
          const float cdx = rf - (static_cast<float>(edge_dx) + 0.5f);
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
  const int sub = rs.nav.sky_weather_subpage;
  const auto &now = ctx.now;

  // Authoritative backdrop precedence (resolve_backdrop_mode, D-067)
  std::string sky_cond = ws.condition;
  bool sky_night = resolve_weather_is_night(sky_cond, ws.sun_state);
  apply_weather_sim_override(ctx.weather_sim_opt, sky_cond, sky_night);
  const bool sim_override_on = (!ctx.weather_sim_opt.empty() && ctx.weather_sim_opt != "live");
  const bool sun_ready = (!ws.sun_state.empty() && ws.sun_state != "unknown" && ws.sun_state != "unavailable");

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

  const bool live_sky_ready = (bd_mode == BackdropMode::LiveWeatherSky) &&
                              ((!std::isnan(ws.temperature) && sun_ready) || sim_override_on) &&
                              (format_weather_title(sky_cond, sky_night) != "Unavailable");
  if (live_sky_ready) {
    double sky_moon_cycle = 0.5;
    compute_synodic_moon_phase(now.is_valid(), now.is_valid() ? now.timestamp : 0LL,
                               ws.moon_phase, sky_moon_cycle);
    backdrop_active() = true;
    render_weather_motion_wallpaper(it, cx, ctx.cy, ctx.now_ms, sky_cond, sky_night,
                                    sky_moon_cycle, 0, 0,
                                    rs.hw_accel_x, rs.hw_accel_y, false);
  } else if (!backdrop_active()) {
    if (bd_mode == BackdropMode::LiveWeatherSky && dns_known) {
      render_neutral_day_night_sky_base(it, cx, ctx.cy, dns_night);
    } else if (bd_mode == BackdropMode::DayNightSky && dns_known) {
      render_static_day_night_sky_base(it, cx, ctx.cy, dns_night);
    } else if ((bd_mode == BackdropMode::LiveWeatherSky || bd_mode == BackdropMode::CustomWallpaper) &&
               has_custom_wallpaper) {
      render_page_wallpaper_base(it, ctx.home_wallpaper_art, true, cx, ctx.col_bg);
    } else {
      frame_base(it, ctx.col_bg);
    }
  }

  if (sub == 0) {
    render_weather_current_subpage(it, ctx, ws, sky_cond, sky_night, sim_override_on, sun_ready);
  } else if (sub == 1) {
    render_weather_forecast_subpage(it, ctx, ws);
  } else if (sub == 2) {
    render_page_header(it, cx, "SUN", ctx.font_small);
    render_weather_sun_subpage(it, ctx);
  } else if (sub == 3) {
    render_page_header(it, cx, "MOON", ctx.font_small);
    render_weather_moon_subpage(it, ctx);
  }

  ui::mode_bar(it, SCREEN_CX, 4, sub, 0, ctx.theme_primary, ctx.col_white,
               draw_weather_mode_icon, nullptr);
}

namespace {

class WeatherAppModule final : public IApp {
 public:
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
  HitOutcome on_hit(const HitEvent &ev) override {
    auto &rs = runtime_state();
    return touch_detail::handle_mode_bar_tap(
        ev, 4, rs.nav.sky_weather_subpage, nullptr,
        [&](int target_sub) { rs.nav.sky_weather_subpage = target_sub; });
  }
};

}  // namespace

IApp &weather_app_module() noexcept {
  static WeatherAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
