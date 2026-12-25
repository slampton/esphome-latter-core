#include "ui_widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace latter_ui {
using namespace latter_core;

namespace ui {

// ==============================================================================
// 3. Universal Material Design Icon Dispatch (D-051 / D-071)
// ==============================================================================
namespace {

inline void draw_mdi_r(Rgb565Surface &it, const char *slug, int cx, int cy, int r,
                       UiColor col, bool shadow, const char *fallback = "mdi:apps") {
  if (r <= 1) return;
  render_mdi_icon(it, slug, cx, cy, std::max(12, 2 * r), col, shadow, fallback);
}

}  // namespace

void draw_icon_power(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:power", cx, cy, r, col, shadow, "mdi:power");
}
void draw_icon_clock_solid(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:clock", cx, cy, r, col, shadow, "mdi:clock");
}
void draw_icon_hourglass(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:timer-sand", cx, cy, r, col, shadow, "mdi:clock");
}
void draw_icon_alarm_clock(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:alarm", cx, cy, r, col, shadow, "mdi:clock");
}
void draw_icon_stopwatch(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:timer", cx, cy, r, col, shadow, "mdi:clock");
}
void draw_icon_shield_home(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow, bool is_armed) {
  draw_mdi_r(it, is_armed ? "mdi:shield-home" : "mdi:shield-home-outline", cx, cy, r, col, shadow, "mdi:home");
}
void draw_icon_camera(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:video", cx, cy, r, col, shadow, "mdi:cctv");
}
void draw_icon_speaker(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool waves, bool shadow, bool muted) {
  const char *slug = muted ? "mdi:volume-off" : (waves ? "mdi:volume-high" : "mdi:volume-medium");
  draw_mdi_r(it, slug, cx, cy, r, col, shadow, "mdi:volume-high");
}
void draw_icon_thermometer(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:thermometer", cx, cy, r, col, shadow, "mdi:thermostat");
}
void draw_icon_lock(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool is_locked, bool shadow) {
  draw_mdi_r(it, is_locked ? "mdi:lock" : "mdi:lock-open-variant", cx, cy, r, col, shadow, "mdi:lock");
}
void draw_icon_garage_door(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool is_open, bool shadow) {
  draw_mdi_r(it, is_open ? "mdi:garage-open" : "mdi:garage", cx, cy, r, col, shadow, "mdi:garage");
}
void draw_icon_robot_vacuum(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:robot-vacuum", cx, cy, r, col, shadow, "mdi:home");
}
void draw_icon_eighth_notes(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:music", cx, cy, r, col, shadow, "mdi:music");
}
void draw_icon_calendar(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:calendar", cx, cy, r, col, shadow, "mdi:calendar");
}
void draw_icon_cal_agenda(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:calendar-text", cx, cy, r, col, shadow, "mdi:calendar");
}
void draw_icon_cal_day(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:calendar-today", cx, cy, r, col, shadow, "mdi:calendar");
}
void draw_icon_cal_week(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:calendar-week", cx, cy, r, col, shadow, "mdi:calendar");
}
void draw_icon_mic(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:microphone", cx, cy, r, col, shadow, "mdi:microphone");
}
void draw_icon_lightbulb(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow, bool is_on) {
  draw_mdi_r(it, is_on ? "mdi:lightbulb" : "mdi:lightbulb-outline", cx, cy, r, col, shadow, "mdi:lightbulb");
}
void draw_icon_ceiling_fan(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:fan", cx, cy, r, col, shadow, "mdi:fan");
}
void draw_icon_blinds_slats(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool is_open, bool shadow) {
  draw_mdi_r(it, is_open ? "mdi:blinds-horizontal" : "mdi:blinds-horizontal-closed",
             cx, cy, r, col, shadow, "mdi:blinds-horizontal");
}
void draw_icon_switch_pill(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool is_on, bool shadow) {
  draw_mdi_r(it, is_on ? "mdi:toggle-switch" : "mdi:toggle-switch-off-outline",
             cx, cy, r, col, shadow, "mdi:toggle-switch");
}
void draw_icon_sparkle(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:shimmer", cx, cy, r, col, shadow, "mdi:shimmer");
}
void draw_icon_bento_grid(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:view-grid", cx, cy, r, col, shadow, "mdi:apps");
}
void draw_icon_droplet(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:water", cx, cy, r, col, shadow, "mdi:water");
}
void draw_icon_intercom_handset(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:bullhorn", cx, cy, r, col, shadow, "mdi:bullhorn");
}
void draw_icon_bell(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:bell-ring", cx, cy, r, col, shadow, "mdi:bell-ring");
}
void draw_icon_play_pause(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:play-pause", cx, cy, r, col, shadow, "mdi:play-pause");
}
void draw_icon_hamburger(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:menu", cx, cy, r, col, shadow, "mdi:menu");
}
void draw_icon_grid_2x2(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:view-grid", cx, cy, r, col, shadow, "mdi:view-grid");
}
void draw_icon_carousel(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:view-carousel", cx, cy, r, col, shadow, "mdi:view-carousel");
}
void draw_icon_chevron(Rgb565Surface &it, int cx, int cy, int r, bool is_right, UiColor col, bool shadow) {
  draw_mdi_r(it, is_right ? "mdi:chevron-right" : "mdi:chevron-left", cx, cy, r, col, shadow, "mdi:chevron-right");
}
void draw_icon_plus(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:plus", cx, cy, r, col, shadow, "mdi:plus");
}
void draw_icon_minus(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:minus", cx, cy, r, col, shadow, "mdi:minus");
}
void draw_icon_forecast_chart(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:calendar-week", cx, cy, r, col, shadow, "mdi:calendar-week");
}
void draw_icon_sun(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:white-balance-sunny", cx, cy, r, col, shadow, "mdi:white-balance-sunny");
}
void draw_icon_crescent_moon(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:moon-waning-crescent", cx, cy, r, col, shadow, "mdi:moon-waning-crescent");
}
void draw_icon_wind(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow) {
  draw_mdi_r(it, "mdi:weather-windy", cx, cy, r, col, shadow, "mdi:weather-windy");
}
void draw_icon_arrow_v(Rgb565Surface &it, int cx, int cy, int r, bool is_up, UiColor col, bool shadow) {
  draw_mdi_r(it, is_up ? "mdi:arrow-up" : "mdi:arrow-down", cx, cy, r, col, shadow, "mdi:arrow-up");
}

const char *route_icon_slug(RouteId route) noexcept {
  switch (route) {
    case RouteId::APP_AREA:            return "mdi:sofa";
    case RouteId::APP_PINNED:          return "mdi:pin";
    case RouteId::APP_MUSIC:           return "mdi:music";
    case RouteId::MUSIC_LIBRARY:       return "mdi:music-box";
    case RouteId::MUSIC_SPEAKERS:      return "mdi:speaker-multiple";
    case RouteId::MUSIC_FAVORITES:     return "mdi:heart";
    case RouteId::MUSIC_PLAYLISTS:     return "mdi:playlist-music";
    case RouteId::MUSIC_QUEUE:         return "mdi:playlist-play";
    case RouteId::MUSIC_ALBUM_TRACKS:  return "mdi:album";
    case RouteId::MUSIC_LYRICS:        return "mdi:script-text";
    case RouteId::MUSIC_INFO:          return "mdi:information";
    case RouteId::APP_HOME_HUB:        return "mdi:home";
    case RouteId::HOME_HUB_ALARM:      return "mdi:shield-home";
    case RouteId::APP_CAMERAS:         return "mdi:cctv";
    case RouteId::CAMERAS_GRID:        return "mdi:view-grid";
    case RouteId::CAMERAS_SINGLE:      return "mdi:video";
    case RouteId::CAMERAS_CAROUSEL:    return "mdi:view-carousel";
    case RouteId::CAMERAS_PINNED:      return "mdi:pin";
    case RouteId::HOME_HUB_INTERCOM:   return "mdi:bullhorn";
    case RouteId::HOME_HUB_THERMOSTAT: return "mdi:thermostat";
    case RouteId::AREA_CLIMATE:        return "mdi:thermometer";
    case RouteId::HOME_HUB_ENTRY:      return "mdi:lock";
    case RouteId::HOME_HUB_VACUUM:     return "mdi:robot-vacuum";
    case RouteId::AREA_PICKER:         return "mdi:floor-plan";
    case RouteId::AREA_PINNED:         return "mdi:pin";
    case RouteId::AREA_SCENE:          return "mdi:shimmer";
    case RouteId::AREA_LIGHT:          return "mdi:lightbulb";
    case RouteId::AREA_COVER:          return "mdi:blinds-horizontal";
    case RouteId::AREA_FAN:            return "mdi:fan";
    case RouteId::AREA_SWITCH:         return "mdi:toggle-switch";
    case RouteId::AREA_MEDIA:          return "mdi:television-speaker";
    case RouteId::APP_REMOTE:          return "mdi:remote-tv";
    case RouteId::REMOTE_DEVICES:      return "mdi:remote";
    case RouteId::APP_WEATHER:
    case RouteId::WEATHER_CURRENT:     return "mdi:weather-partly-cloudy";
    case RouteId::WEATHER_FORECAST:    return "mdi:calendar-week";
    case RouteId::WEATHER_SUN:         return "mdi:white-balance-sunny";
    case RouteId::WEATHER_MOON:        return "mdi:moon-waning-crescent";
    case RouteId::APP_TIME:
    case RouteId::APP_CLOCK:
    case RouteId::TIME_CLOCK:          return "mdi:clock";
    case RouteId::TIME_TIMERS:         return "mdi:timer-sand";
    case RouteId::TIME_ALARMS:         return "mdi:alarm";
    case RouteId::TIME_STOPWATCH:
    case RouteId::TOOLS_STOPWATCH:     return "mdi:timer";
    case RouteId::APP_TOOLS:           return "mdi:view-grid";
    case RouteId::TOOLS_LEVEL:         return "mdi:spirit-level";
    case RouteId::TOOLS_FLASHLIGHT:    return "mdi:flashlight";
    case RouteId::TOOLS_CALCULATOR:    return "mdi:calculator-variant";
    case RouteId::APP_CALENDAR:        return "mdi:calendar";
    case RouteId::CALENDAR_OVERVIEW:   return "mdi:calendar-text";
    case RouteId::CALENDAR_DAY:        return "mdi:calendar-today";
    case RouteId::CALENDAR_WEEK:       return "mdi:calendar-week";
    case RouteId::CALENDAR_MONTH:      return "mdi:calendar-month";
    case RouteId::TOOLS_DICE:          return "mdi:dice-5";
    case RouteId::TOOLS_COIN_FLIP:     return "mdi:alpha-c-circle";
    case RouteId::APP_GAMES:           return "mdi:controller";
    case RouteId::GAMES_MARBLES:       return "mdi:billiards";
    case RouteId::GAMES_ARCHERY:       return "mdi:bullseye-arrow";
    case RouteId::GAMES_BRICKS:        return "mdi:wall";
    case RouteId::GAMES_BLOCKS:        return "mdi:toy-brick";
    case RouteId::GAMES_DROP_FOUR:     return "mdi:dots-grid";
    case RouteId::SETTINGS_DISPLAY:    return "mdi:brightness-6";
    case RouteId::SETTINGS_INTERFACE:  return "mdi:apps";
    case RouteId::SETTINGS_AUDIO:      return "mdi:volume-high";
    case RouteId::SETTINGS_POWER:      return "mdi:power-sleep";
    case RouteId::SETTINGS_PRESENCE:   return "mdi:bluetooth-connect";
    case RouteId::SETTINGS_SYSTEM:     return "mdi:cog";
    case RouteId::SETTINGS_UPDATE:     return "mdi:cellphone-arrow-down";
    case RouteId::SETTINGS_INFO:       return "mdi:information";
    case RouteId::SETTINGS_ROOT:
    case RouteId::NONE:
    default:                           return "mdi:cog";
  }
}

void draw_route_icon(Rgb565Surface &it, RouteId route, int cx, int cy, int r,
                     UiColor col, bool shadow) {
  const int mdi_px = std::max(14, 2 * r);
  if (route == RouteId::APP_AREA) {
    render_mdi_icon(it, resolve_area_dock_icon(area_ctx_state()), cx, cy, mdi_px, col, shadow, "mdi:sofa");
    return;
  }
  const char *slug = route_icon_slug(route);
  const char *fb = "mdi:cog";
  switch (route) {
    case RouteId::APP_PINNED:          fb = "mdi:pin"; break;
    case RouteId::APP_MUSIC:
    case RouteId::MUSIC_LIBRARY:
    case RouteId::MUSIC_SPEAKERS:
    case RouteId::MUSIC_FAVORITES:
    case RouteId::MUSIC_PLAYLISTS:
    case RouteId::MUSIC_QUEUE:
    case RouteId::MUSIC_ALBUM_TRACKS:
    case RouteId::MUSIC_LYRICS:
    case RouteId::MUSIC_INFO:          fb = "mdi:music"; break;
    case RouteId::APP_HOME_HUB:
    case RouteId::HOME_HUB_ALARM:
    case RouteId::HOME_HUB_INTERCOM:
    case RouteId::HOME_HUB_ENTRY:
    case RouteId::HOME_HUB_VACUUM:     fb = "mdi:home"; break;
    case RouteId::APP_CAMERAS:         fb = "mdi:video"; break;
    case RouteId::CAMERAS_GRID:
    case RouteId::CAMERAS_SINGLE:
    case RouteId::CAMERAS_CAROUSEL:
    case RouteId::CAMERAS_PINNED:      fb = "mdi:cctv"; break;
    case RouteId::HOME_HUB_THERMOSTAT: fb = "mdi:thermometer"; break;
    case RouteId::AREA_CLIMATE:        fb = "mdi:thermostat"; break;
    case RouteId::AREA_PICKER:         fb = "mdi:map-marker"; break;
    case RouteId::AREA_PINNED:         fb = "mdi:pin"; break;
    case RouteId::AREA_SCENE:
    case RouteId::AREA_LIGHT:
    case RouteId::AREA_COVER:
    case RouteId::AREA_FAN:
    case RouteId::AREA_SWITCH:         fb = "mdi:sofa"; break;
    case RouteId::AREA_MEDIA:          fb = "mdi:speaker"; break;
    case RouteId::APP_TOOLS:           fb = "mdi:apps"; break;
    case RouteId::APP_REMOTE:          fb = "mdi:remote"; break;
    case RouteId::REMOTE_DEVICES:      fb = "mdi:remote-tv"; break;
    case RouteId::APP_WEATHER:
    case RouteId::WEATHER_CURRENT:
    case RouteId::WEATHER_FORECAST:    fb = "mdi:cloud"; break;
    case RouteId::WEATHER_SUN:         fb = "mdi:weather-sunny"; break;
    case RouteId::WEATHER_MOON:        fb = "mdi:weather-night"; break;
    case RouteId::APP_TIME:
    case RouteId::APP_CLOCK:
    case RouteId::TIME_CLOCK:
    case RouteId::TIME_TIMERS:
    case RouteId::TIME_ALARMS:
    case RouteId::TIME_STOPWATCH:
    case RouteId::TOOLS_STOPWATCH:     fb = "mdi:clock"; break;
    case RouteId::TOOLS_LEVEL:         fb = "mdi:compass"; break;
    case RouteId::TOOLS_FLASHLIGHT:    fb = "mdi:lightbulb"; break;
    case RouteId::TOOLS_CALCULATOR:    fb = "mdi:calculator"; break;
    case RouteId::APP_CALENDAR:
    case RouteId::CALENDAR_OVERVIEW:
    case RouteId::CALENDAR_DAY:
    case RouteId::CALENDAR_WEEK:
    case RouteId::CALENDAR_MONTH:      fb = "mdi:calendar"; break;
    case RouteId::TOOLS_DICE:          fb = "mdi:dice-multiple"; break;
    case RouteId::TOOLS_COIN_FLIP:     fb = "mdi:circle-double"; break;
    case RouteId::APP_GAMES:           fb = "mdi:gamepad-variant"; break;
    case RouteId::GAMES_MARBLES:       fb = "mdi:circle-multiple"; break;
    case RouteId::GAMES_ARCHERY:       fb = "mdi:target"; break;
    case RouteId::GAMES_BRICKS:        fb = "mdi:view-grid"; break;
    case RouteId::GAMES_BLOCKS:        fb = "mdi:view-grid"; break;
    case RouteId::GAMES_DROP_FOUR:     fb = "mdi:circle-multiple"; break;
    default:                           fb = "mdi:cog"; break;
  }
  render_mdi_icon(it, slug, cx, cy, mdi_px, col, shadow, fb);
}

}  // namespace ui

// ==============================================================================
// 1. Scrollbars, Page Pips, Mode Bar Track & Progress Arc
// ==============================================================================
void render_viewport_scrollbar(Rgb565Surface &it, int cx, int y_pos, int total_items,
                               float cur_start_idx, UiColor col_thumb, bool is_dim) {
  const int vis_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
  if (total_items <= vis_cap) return;
  const int track_w = std::min(layout().safe_span(y_pos, dp_px(20)), std::max(84, dp_px(112)));
  const int track_h = std::max(4, dp_px(4));
  const int r_cap = track_h / 2;
  const int track_x0 = cx - (track_w / 2);
  const int track_y0 = y_pos - r_cap;

  const float cap = static_cast<float>(r_cap);
  GlassBackdrop bd{};
  UiColor eff_tint{}, rim_col{};
  int a_top = 0, a_bot = 0, rim_top = 0, rim_bot = 0;
  resolve_styled_glass(track_x0, track_y0, track_w, track_h,
                       kChromeGlassTint, kChromeCardBorder,
                       GlassVariant::Clear, kChromeGlassSheen, is_dim ? 72 : -1, false,
                       bd, eff_tint, rim_col, a_top, a_bot, rim_top, rim_bot);
  if (is_dim) {
    rim_top = (rim_top * 2) / 3;
    rim_bot = (rim_bot * 2) / 3;
  }
  fill_round_rect_glass_rimmed(it, track_x0, track_y0, track_w, track_h, cap,
                               rim_col, rim_top, rim_bot, eff_tint, a_top, a_bot,
                               std::max(0.5f, cap - 1.0f));

  const int min_thumb_w = std::max(20, dp_px(20));
  const int thumb_w = std::max(min_thumb_w, std::min(track_w, (track_w * vis_cap) / total_items));
  const float max_start = static_cast<float>(std::max(1, total_items - vis_cap));
  const float clamped_start = std::max(0.0f, std::min(max_start, cur_start_idx));
  const float frac = clamped_start / max_start;
  const int thumb_x0 = track_x0 + static_cast<int>(std::round(frac * static_cast<float>(track_w - thumb_w)));

  const UiColor thumb_tint =
      mix_color_q8(kChromeGlassSheen, col_thumb, is_semantic_glass_color(col_thumb) ? 96 : 48);
  fill_round_rect_glass(it, thumb_x0, track_y0, thumb_w, track_h, cap,
                        thumb_tint, is_dim ? 136 : 216, is_dim ? 120 : 196);
}

void render_dock_page_pips(Rgb565Surface &it, int cx, int y_pos, int total_pages,
                           int active_page, UiColor col_active, UiColor col_inactive) {
  if (total_pages <= 1) return;
  const int dot_r = std::max(2, dp_px(2));
  const int max_span = std::max(40, layout().safe_span(y_pos, dp_px(24)));
  const int base_spacing = std::max(10, dp_px(14));
  int vis_count = total_pages;
  int win_start = 0;
  int spacing = base_spacing;
  if ((vis_count - 1) * spacing > max_span) {
    spacing = std::max(8, max_span / std::max(1, vis_count - 1));
    if ((vis_count - 1) * spacing > max_span) {
      vis_count = std::max(3, (max_span / spacing) + 1);
      win_start = std::clamp(active_page - vis_count / 2, 0, total_pages - vis_count);
    }
  }
  const int total_w = (vis_count - 1) * spacing;
  const int start_x = cx - (total_w / 2);
  for (int i = 0; i < vis_count; i++) {
    const int p = win_start + i;
    const int px = start_x + i * spacing;
    if (p == active_page) {
      const int pw = std::min(dp_px(7), std::max(3, spacing - 2 * dot_r - 2));
      const int ph = dot_r * 2 + 1;
      const int sx0 = px - pw / 2 - dot_r;
      const int sw = pw + 2 * dot_r + 1;
      const float cap = static_cast<float>(dot_r) + 0.5f;
      fill_round_rect_aa(it, sx0 + 1, y_pos - dot_r + 1, sw, ph, cap, kChromeShadow);
      fill_round_rect_aa(it, sx0, y_pos - dot_r, sw, ph, cap, col_active);
    } else {
      fast_filled_circle_aa(it, px + 1, y_pos + 1, dot_r, kChromeShadow);
      fast_filled_circle_aa(it, px, y_pos, dot_r, col_inactive);
    }
  }
}

void render_vertical_page_pips(Rgb565Surface &it, bool show_up, bool show_down,
                               UiColor col_bg, UiColor col_active,
                               int bottom_limit_y) {
  if (!show_up && !show_down) return;
  const auto ly = layout();
  int mask_x = 0, chev_x = 0, hit_x0 = 0, hit_w = 0, min_hit_h = 0;
  compute_vertical_page_pips_x(SCREEN_W, LATTER_ROUND_DISPLAY != 0, LATTER_PANEL_PPI,
                               mask_x, chev_x, hit_x0, hit_w, min_hit_h,
                               LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0, SCREEN_H);
  const bool above_bar = (bottom_limit_y < SCREEN_H - dp_px(40));
  const int vp_top = ly.hdr_y + dp_px(30);
  const int vp_bot = std::min(bottom_limit_y, above_bar ? bottom_limit_y : (ly.back_y - dp_px(20)));
  const int mid_y = (vp_top + vp_bot) / 2;
  const int sep = std::min(dp_px(56), std::max(dp_px(32), (vp_bot - vp_top) / 4));
  const int up_y = mid_y - sep;
  const int dn_y = mid_y + sep;
  const int split_y = mid_y;
  const int max_dn_y1 = std::min(vp_bot, bottom_limit_y);
  if (!backdrop_active() && mask_x < SCREEN_W) {
    const int mask_y0 = std::max(0, up_y - dp_px(22));
    const int mask_y1 = std::min(bottom_limit_y, dn_y + dp_px(22));
    if (mask_y1 > mask_y0) {
      fill_rect_row_major(it, mask_x, mask_y0, SCREEN_W - mask_x, mask_y1 - mask_y0, col_bg);
    }
  }
  if (show_up) {
    render_scroll_chevron(it, chev_x, up_y, true, col_active, kChromeShadow, backdrop_active());
    const int up_y0 = std::min(vp_top, std::max(0, split_y - min_hit_h));
    const int up_h = std::max(min_hit_h, split_y - up_y0);
    frame_hits().add_rect(hit_x0, up_y0, hit_w, std::min(bottom_limit_y - up_y0, up_h),
                          WidgetId::CHEVRON_UP, kHitTap);
  }
  if (show_down) {
    render_scroll_chevron(it, chev_x, dn_y, false, col_active, kChromeShadow, backdrop_active());
    const int dn_avail = std::max(0, max_dn_y1 - split_y);
    if (dn_avail > 0) {
      frame_hits().add_rect(hit_x0, split_y, hit_w, dn_avail,
                            WidgetId::CHEVRON_DOWN, kHitTap);
    }
  }
}

void render_in_app_mode_bar_track(Rgb565Surface &it, int cx, const int *win_xs,
                                  int vis_count, int active_vis_idx, bool has_left_arrow,
                                  bool has_right_arrow, int total_count, int active_global_idx,
                                  UiColor theme_primary, UiColor col_white,
                                  int explicit_win_start, uint32_t long_press_mask,
                                  uint32_t now_ms) {
  if (vis_count <= 0 || win_xs == nullptr) return;

  const uint32_t eff_now = (now_ms != 0U) ? now_ms : hal_millis_now();
  const int win_start_idx = (explicit_win_start >= 0)
                                ? explicit_win_start
                                : ((active_vis_idx >= 0) ? (active_global_idx - active_vis_idx) : 0);
  mode_bar_anim().sync_page(latter_core::runtime_state().nav.gui_page, win_start_idx, active_global_idx);
  if (total_count <= 1) {
    mode_bar_anim().snap(win_start_idx, active_global_idx);
  }
  const float anim_start = mode_bar_anim().step_window(win_start_idx, eff_now);
  const float anim_active = mode_bar_anim().step_active(active_global_idx, eff_now);

  const int by = layout().app_dock_y;
  const int dr = layout().dock_r;
  const int r_track = dr + std::max(2, dp_px(3));
  const int left_cx = win_xs[0];
  const int right_cx = win_xs[vis_count - 1];
  const int stride = get_dock_slot_stride(win_xs, vis_count);

  const int tx0 = left_cx - r_track;
  const int tw = (right_cx - left_cx) + 2 * r_track + 1;
  const int th = 2 * r_track + 1;
  render_glass_card(it, tx0, by - r_track, tw, th, r_track, kChromeGlassTint, -1, GlassVariant::Clear);

  const float rel_active = anim_active - anim_start;
  if (anim_active >= 0.0f &&
      rel_active >= -0.55f &&
      rel_active <= static_cast<float>(vis_count - 1) + 0.55f) {
    const int abx = left_cx + static_cast<int>(std::round(rel_active * static_cast<float>(stride)));
    if (abx >= left_cx - dp_px(16) && abx <= right_cx + dp_px(16)) {
      float ring_alpha = 1.0f;
      if (rel_active < 0.0f) {
        ring_alpha = std::max(0.20f, 1.0f + rel_active * 1.6f);
      } else if (rel_active > static_cast<float>(vis_count - 1)) {
        ring_alpha = std::max(0.20f, 1.0f - (rel_active - static_cast<float>(vis_count - 1)) * 1.6f);
      }
      const UiColor slot_rim = mix_color_q8(kChromeGlassSheen, theme_primary, kGlassSemanticRimMaxQ8);
      const int slot_rim_top = static_cast<int>(std::round(132.0f * ring_alpha));
      const int slot_rim_bot = static_cast<int>(std::round(64.0f * ring_alpha));
      const int slot_wash_top = static_cast<int>(std::round(static_cast<float>(kGlassSemanticWashMaxQ8) * ring_alpha));
      const int slot_wash_bot = static_cast<int>(std::round(24.0f * ring_alpha));
      fill_round_rect_glass_rimmed(it, abx - dr, by - dr, 2 * dr + 1, 2 * dr + 1,
                                   static_cast<float>(dr) + 0.5f,
                                   slot_rim, slot_rim_top, slot_rim_bot,
                                   theme_primary, slot_wash_top, slot_wash_bot,
                                   static_cast<float>(dr) - 0.5f);
    }
  }

  const int mode_pad = std::max(dp_px(8), layout().dock_hit_r() - dr);
  for (int i = 0; i < vis_count && i < kMaxDockSlots; i++) {
    const int g_idx = win_start_idx + i;
    uint8_t flags = kHitTap | kHitCircle;
    if (g_idx >= 0 && g_idx < 32 && (long_press_mask & (1U << g_idx)) != 0U) {
      flags |= kHitLongPress;
    }
    frame_hits().add_circle(win_xs[i], by, dr,
                            static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + i),
                            flags,
                            static_cast<int16_t>(g_idx),
                            mode_pad);
  }

  const int chev_off = dr + std::max(9, dp_px(12));
  const int ch_s = std::max(4, dp_px(5));
  if (has_left_arrow) {
    const int lx = left_cx - chev_off;
    fast_line(it, lx + ch_s / 2, by - ch_s, lx - ch_s / 2, by, col_white);
    fast_line(it, lx - ch_s / 2, by, lx + ch_s / 2, by + ch_s, col_white);
    fast_line(it, lx + ch_s / 2 + 1, by - ch_s, lx - ch_s / 2 + 1, by, theme_primary);
    fast_line(it, lx - ch_s / 2 + 1, by, lx + ch_s / 2 + 1, by + ch_s, theme_primary);
    const int lw = left_cx - dr;
    if (lw >= 8) {
      const int hit_x0 = LATTER_ROUND_DISPLAY ? std::max(0, lx - dr / 2 - dp_px(6)) : 0;
      const int hit_w = std::max(8, (left_cx - dr) - hit_x0);
      frame_hits().add_rect(hit_x0, by - dr - dp_px(12), hit_w,
                            2 * (dr + dp_px(12)), WidgetId::MODE_BAR_LEFT, kHitTap);
    }
  }
  if (has_right_arrow) {
    const int rx = right_cx + chev_off;
    fast_line(it, rx - ch_s / 2, by - ch_s, rx + ch_s / 2, by, col_white);
    fast_line(it, rx + ch_s / 2, by, rx - ch_s / 2, by + ch_s, col_white);
    fast_line(it, rx - ch_s / 2 - 1, by - ch_s, rx + ch_s / 2 - 1, by, theme_primary);
    fast_line(it, rx + ch_s / 2 - 1, by, rx - ch_s / 2 - 1, by + ch_s, theme_primary);
    const int rx0 = right_cx + dr + 1;
    if (SCREEN_W - rx0 >= 8) {
      const int max_rx1 = LATTER_ROUND_DISPLAY ? std::min(SCREEN_W, rx + dr / 2 + dp_px(6)) : SCREEN_W;
      const int hit_w = std::max(8, max_rx1 - rx0);
      frame_hits().add_rect(rx0, by - dr - dp_px(12), hit_w,
                            2 * (dr + dp_px(12)), WidgetId::MODE_BAR_RIGHT, kHitTap);
    }
  }

  if (total_count > std::clamp(layout().dock_slot_count, 1, kMaxDockSlots)) {
    render_viewport_scrollbar(it, cx, layout().app_dock_pips_y, total_count, anim_start,
                              theme_primary, false);
  }
}

void render_progress_arc_r224(Rgb565Surface &it, int cx, int cy, float prog, UiColor col) {
#if !LATTER_ROUND_DISPLAY
  if (prog <= 0.001f) return;
  if (prog > 1.0f) prog = 1.0f;
  (void)cx;
  (void)cy;
  const int bar_h = std::clamp(dp_px(5), 4, 8);
  const int bar_y = std::max(5, dp_px(6));
  const int bar_x0 = std::max(dp_px(32), bezel_x_inset_for(bar_y, SCREEN_W, SCREEN_H, LATTER_CORNER_R, false, dp_px(10)));
  const int bar_w = std::max(32, SCREEN_W - 2 * bar_x0);
  const int fill_w = static_cast<int>(prog * static_cast<float>(bar_w));
  const float bar_r = 0.5f * static_cast<float>(bar_h);
  fill_round_rect_aa(it, bar_x0, bar_y, bar_w, bar_h, bar_r, kChromeTrack);
  if (fill_w >= bar_h) {
    fill_round_rect_aa(it, bar_x0, bar_y, fill_w, bar_h, bar_r, col);
  } else if (fill_w > 0) {
    fill_round_rect_aa(it, bar_x0, bar_y, std::min(bar_w, bar_h), bar_h, bar_r, col);
  }
  return;
#else
  if (prog <= 0.003f) return;
  if (prog > 1.0f) prog = 1.0f;

  static constexpr int R_BORDER = SCREEN_MIN_R - 7;
  static constexpr int R_IN = SCREEN_MIN_R - 6;
  static constexpr int R_OUT = SCREEN_MIN_R - 1;
  static constexpr int R_MID = SCREEN_MIN_R - 4;
  static constexpr int R_BORDER_SQ = R_BORDER * R_BORDER;
  static constexpr int R_IN_SQ = R_IN * R_IN;

  const float theta = prog * (2.0f * PI_F);
  float sin_t = 0.0f, cos_t = 1.0f;
  fast_sincos(theta, sin_t, cos_t);
  const float ux = sin_t;
  const float uy = -cos_t;
  const bool past_half = (prog >= 0.5f);

  const UiColor col_hi{
      static_cast<uint8_t>(col.r + ((255 - col.r) >> 2)),
      static_cast<uint8_t>(col.g + ((255 - col.g) >> 2)),
      static_cast<uint8_t>(col.b + ((255 - col.b) >> 2)),
  };

  auto in_sweep = [&](int dx, int dy) -> bool {
    if (dx >= 0) {
      if (past_half) return true;
      return (static_cast<float>(dx) * uy - static_cast<float>(dy) * ux) >= 0.0f;
    }
    if (!past_half) return false;
    return (static_cast<float>(dx) * uy - static_cast<float>(dy) * ux) >= 0.0f;
  };

  int cur_dx_in = 0;
  int cur_dx_brd = 0;
  for (int dy = -R_OUT; dy <= R_OUT; dy++) {
    const int y = cy + dy;
    if (y < 0 || y >= SCREEN_H) continue;
    const int dy2 = dy * dy;
    const int dx_out = circle_half_span(y, 0);
    if (dy2 < R_IN_SQ) {
      while ((cur_dx_in + 1) * (cur_dx_in + 1) + dy2 <= R_IN_SQ) cur_dx_in++;
      while (cur_dx_in * cur_dx_in + dy2 > R_IN_SQ) cur_dx_in--;
    } else {
      cur_dx_in = 0;
    }
    if (dy2 < R_BORDER_SQ) {
      while ((cur_dx_brd + 1) * (cur_dx_brd + 1) + dy2 <= R_BORDER_SQ) cur_dx_brd++;
      while (cur_dx_brd * cur_dx_brd + dy2 > R_BORDER_SQ) cur_dx_brd--;
    } else {
      cur_dx_brd = 0;
    }
    const int dx_in = cur_dx_in;
    const int dx_brd = cur_dx_brd;

    if (past_half) {
      const int span = dx_out - dx_in + 1;
      if (dx_brd > 0 && dx_in > dx_brd) {
        fast_hline(it, cx + dx_brd, y, dx_in - dx_brd, kChromeShadow);
      }
      if (span > 0) {
        fast_hline(it, cx + dx_in, y, span, col);
        if (span >= 3) {
          fast_pixel(it, cx + dx_in + (span >> 1), y, col_hi);
        }
      }
    } else if (in_sweep(dx_in, dy) || in_sweep(dx_out, dy)) {
      int x0 = -1, x1 = -1;
      for (int dx = dx_in; dx <= dx_out; dx++) {
        if (in_sweep(dx, dy)) {
          if (x0 < 0) x0 = dx;
          x1 = dx;
        }
      }
      if (x0 >= 0) {
        if (dx_brd > 0 && x0 == dx_in && dx_in > dx_brd) {
          fast_hline(it, cx + dx_brd, y, dx_in - dx_brd, kChromeShadow);
        }
        const int span = x1 - x0 + 1;
        fast_hline(it, cx + x0, y, span, col);
        if (span >= 3) {
          fast_pixel(it, cx + x0 + (span >> 1), y, col_hi);
        }
      }
    }

    if (past_half && dx_out > 0) {
      const int left_max_dx = (dx_in > 0) ? -dx_in : -1;
      if (in_sweep(-dx_out, dy) && in_sweep(left_max_dx, dy)) {
        const int span = left_max_dx - (-dx_out) + 1;
        if (span > 0) {
          fast_hline(it, cx - dx_out, y, span, col);
          if (span >= 3) {
            fast_pixel(it, cx - dx_out + (span >> 1), y, col_hi);
          }
        }
        if (dx_brd > 0 && dx_in > dx_brd) {
          fast_hline(it, cx - dx_in + 1, y, dx_in - dx_brd, kChromeShadow);
        }
      } else if (in_sweep(-dx_out, dy) || in_sweep(left_max_dx, dy)) {
        int x0 = 1, x1 = 0;
        for (int dx = -dx_out; dx <= left_max_dx; dx++) {
          if (in_sweep(dx, dy)) {
            if (x0 > 0) x0 = dx;
            x1 = dx;
          }
        }
        if (x0 <= 0) {
          const int span = x1 - x0 + 1;
          fast_hline(it, cx + x0, y, span, col);
          if (span >= 3) {
            fast_pixel(it, cx + x0 + (span >> 1), y, col_hi);
          }
        }
      }
    }
  }

  fast_filled_circle(it, cx, cy - R_MID, 2, col);
  const int tip_x = cx + static_cast<int>(std::round(static_cast<float>(R_MID) * ux));
  const int tip_y = cy + static_cast<int>(std::round(static_cast<float>(R_MID) * uy));
  fast_filled_circle(it, tip_x, tip_y, 2, col);
#endif
}

namespace ui {

// ==============================================================================
// 2. Canonical Mode Bar & Header Pager Bar (D-070)
// ==============================================================================
void mode_bar(Rgb565Surface &it, int cx,
              int total_count, int active_global_idx, int win_start,
              UiColor theme_primary, UiColor col_white,
              ModeBarDrawIconFn draw_icon_fn, void *user_ctx,
              uint32_t long_press_mask, uint32_t now_ms) {
  if (total_count <= 0) return;
  const int vis_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
  const int start_idx = get_mode_bar_start_index(total_count, win_start, vis_cap);
  const int vis_count = std::min(vis_cap, total_count - start_idx);
  if (vis_count <= 0) return;

  int win_xs[kMaxDockSlots] = {};
  bool has_l = false;
  bool has_r = false;
  get_mode_bar_window_xs(total_count, start_idx, cx, win_xs, has_l, has_r);

  const int active_vis_idx =
      (active_global_idx >= start_idx && active_global_idx < start_idx + vis_count)
          ? (active_global_idx - start_idx)
          : -1;
  render_in_app_mode_bar_track(it, cx, win_xs, vis_count, active_vis_idx,
                               has_l, has_r, total_count, active_global_idx,
                               theme_primary, col_white, start_idx,
                               long_press_mask, now_ms);

  if (draw_icon_fn == nullptr) return;
  const int by = layout().app_dock_y;
  const int dr = layout().dock_r;
  const int ir = dock_icon_r(dr);
  const int left_cx = win_xs[0];
  const int right_cx = win_xs[vis_count - 1];
  const int stride = get_dock_slot_stride(win_xs, vis_count);
  const float anim_start = mode_bar_anim().cur_start;
  const auto &gest = touch_gesture();
  const uint32_t hold_now =
      (now_ms != 0U) ? now_ms
                     : ((hal_millis_now() != 0U) ? hal_millis_now() : gest.last_touch_ms);

  for (int g_idx = 0; g_idx < total_count; ++g_idx) {
    const float rel_slot = static_cast<float>(g_idx) - anim_start;
    if (rel_slot < -0.55f || rel_slot > static_cast<float>(vis_count - 1) + 0.55f) continue;
    const int bx = left_cx + static_cast<int>(std::lround(rel_slot * static_cast<float>(stride)));
    if (bx < left_cx - dp_px(16) || bx > right_cx + dp_px(16)) continue;

    const bool is_act = (active_global_idx >= 0 && g_idx == active_global_idx);
    const UiColor raw_c = is_act ? theme_primary : col_white;
    float alpha = 1.0f;
    if (rel_slot < 0.0f) {
      alpha = std::max(0.25f, 1.0f + rel_slot * 1.4f);
    } else if (rel_slot > static_cast<float>(vis_count - 1)) {
      alpha = std::max(0.25f, 1.0f - (rel_slot - static_cast<float>(vis_count - 1)) * 1.4f);
    }
    const int alpha_q8 = std::clamp(static_cast<int>(std::lround(alpha * 256.0f)), 0, 256);
    const UiColor fg_c = mix_color_q8(kChromeBarTrack, raw_c, alpha_q8);
    draw_icon_fn(it, g_idx, bx, by, ir, fg_c, (alpha > 0.65f), user_ctx);

    const bool slot_held =
        gest.active &&
        gest.long_press_wid >= WidgetId::MODE_BAR_SLOT_BASE &&
        gest.long_press_wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots &&
        gest.long_press_param == g_idx &&
        (gest.long_press_armed || gest.long_press_fired);
    if (slot_held) {
      const float rim_thick = std::max(2.0f, dp_f(2.5f));
      const int base_alpha = std::clamp(static_cast<int>(std::lround(96.0f * alpha)), 0, 255);
      draw_aa_ring(it, static_cast<float>(bx), static_cast<float>(by),
                   static_cast<float>(dr), rim_thick, theme_primary, base_alpha);
      const uint32_t diff = static_cast<uint32_t>(hold_now - gest.start_ms);
      const uint32_t elapsed = (diff < 0x80000000U) ? diff : 0U;
      const float prog = gest.long_press_fired
                             ? 1.0f
                             : std::clamp(static_cast<float>(elapsed) /
                                              static_cast<float>(kinematics::kLongPressHoldMs),
                                          0.0f, 1.0f);
      const int arc_alpha = std::clamp(static_cast<int>(std::lround(240.0f * alpha)), 0, 255);
      const UiColor arc_col = gest.long_press_fired ? col_white : theme_primary;
      draw_aa_arc(it, static_cast<float>(bx), static_cast<float>(by),
                  static_cast<float>(dr), rim_thick, prog, arc_col, arc_alpha);
    }
  }
}

int header_pager_bar(Rgb565Surface &it, int cx, int cy,
                     const std::string &title, UiFontView font,
                     UiColor col_white, bool show_arrows,
                     uint16_t prev_wid, uint16_t next_wid,
                     int16_t prev_param, int16_t next_param,
                     bool prev_enabled, bool next_enabled,
                     const char *page_badge) {
  if (font == nullptr) return cy;
  const auto &ly = layout();
  const int font_hh = std::max(10, font.get_height() / 2);
  if (!show_arrows) {
    const int max_w = std::min(ly.max_content_w(), std::max(80, ly.safe_span(cy, dp_px(16))));
    const std::string fit = fit_text_to_width_font(title, max_w, font);
    shadow_print(it, cx, cy, font, col_white, UiTextAlign::CENTER, fit.c_str());
    return cy + font_hh;
  }

  const int btn_r = std::max(14, dp_px(17));
  const int top_span = std::min(ly.max_content_w(), ly.band_safe_span(cy, 2 * btn_r, dp_px(14)));
  const int min_r = (ly.min_hit_px() + 1) / 2;
  const int hit_pad = std::max(dp_px(6), min_r - btn_r);
  const int ir = dock_icon_r(btn_r);

  // Adaptive curved-chord header pager (D-108 Q12): on narrow/curved top chords where the
  // title span between pager arrows would be < 180 dp (Pocket/Wrist/Mini), render the full
  // uppercase title cleanly at cy and move [‹] badge [›] down to sub_hdr_y (+100 px chord).
  const int single_line_title_span = top_span - 4 * btn_r - dp_px(24);
  const bool use_two_row = (ly.is_round || ly.spec.corner_r >= dp_px(48)) &&
                           (single_line_title_span < dp_px(180));
  if (use_two_row) {
    const int title_w = std::min(ly.max_content_w(), std::max(80, ly.safe_span(cy, dp_px(14))));
    const std::string fit = fit_text_to_width_font(title, title_w, font);
    shadow_print(it, cx, cy, font, col_white, UiTextAlign::CENTER, fit.c_str());

    const int sub_y = std::max(ly.sub_hdr_y + dp_px(6), cy + font_hh + btn_r + dp_px(6));
    const int sub_safe = std::min(ly.max_content_w(), ly.band_safe_span(sub_y, 2 * btn_r, dp_px(14)));
    const int span_w = std::min(sub_safe, dp_px(210));
    const int lx = cx - span_w / 2 + btn_r;
    const int rx = cx + span_w / 2 - btn_r;

    render_glass_circle(it, lx, sub_y, btn_r, chrome_card_bg_off(),
                        prev_enabled ? chrome_card_brd_on() : chrome_card_brd_off());
    draw_icon_chevron(it, lx, sub_y, ir, false,
                      prev_enabled ? col_white : kChromePipInactive, prev_enabled);
    if (prev_enabled && prev_wid != WidgetId::NONE) {
      frame_hits().add_circle(lx, sub_y, btn_r, prev_wid,
                              kHitTap | kHitCircle, prev_param, hit_pad);
    }

    render_glass_circle(it, rx, sub_y, btn_r, chrome_card_bg_off(),
                        next_enabled ? chrome_card_brd_on() : chrome_card_brd_off());
    draw_icon_chevron(it, rx, sub_y, ir, true,
                      next_enabled ? col_white : kChromePipInactive, next_enabled);
    if (next_enabled && next_wid != WidgetId::NONE) {
      frame_hits().add_circle(rx, sub_y, btn_r, next_wid,
                              kHitTap | kHitCircle, next_param, hit_pad);
    }

    if (page_badge != nullptr && page_badge[0] != '\0') {
      shadow_print(it, cx, sub_y, font, kChromeMuted, UiTextAlign::CENTER, page_badge);
    }
    return sub_y + btn_r + hit_pad;
  }

  const int span_w = std::min(top_span, dp_px(300));
  const int lx = cx - span_w / 2 + btn_r;
  const int rx = cx + span_w / 2 - btn_r;
  const int gap = dp_px(10);
  const int title_max_w = std::max(48, (rx - btn_r) - (lx + btn_r) - 2 * gap);

  render_glass_circle(it, lx, cy, btn_r, chrome_card_bg_off(),
                      prev_enabled ? chrome_card_brd_on() : chrome_card_brd_off());
  draw_icon_chevron(it, lx, cy, ir, false,
                    prev_enabled ? col_white : kChromePipInactive, prev_enabled);
  if (prev_enabled && prev_wid != WidgetId::NONE) {
    frame_hits().add_circle(lx, cy, btn_r, prev_wid,
                            kHitTap | kHitCircle, prev_param, hit_pad);
  }

  render_glass_circle(it, rx, cy, btn_r, chrome_card_bg_off(),
                      next_enabled ? chrome_card_brd_on() : chrome_card_brd_off());
  draw_icon_chevron(it, rx, cy, ir, true,
                    next_enabled ? col_white : kChromePipInactive, next_enabled);
  if (next_enabled && next_wid != WidgetId::NONE) {
    frame_hits().add_circle(rx, cy, btn_r, next_wid,
                            kHitTap | kHitCircle, next_param, hit_pad);
  }

  const std::string fit = fit_text_to_width_font(title, title_max_w, font);
  shadow_print(it, cx, cy, font, col_white, UiTextAlign::CENTER, fit.c_str());
  return cy + std::max(font_hh, btn_r + hit_pad);
}

void arcade_carousel_stepper(Rgb565Surface &it, int cx, int y_mid,
                             int total_pages, int active_page,
                             UiColor theme_primary, UiColor col_white,
                             UiColor col_inactive,
                             uint16_t prev_wid, uint16_t next_wid) {
  if (total_pages <= 1) return;
  const auto &ly = layout();
  const int hit_h = std::max(22, dp_px(28));
  const int dot_r = std::max(3, dp_px(4));
  const int dot_h = 2 * dot_r + 1;
  const int act_w = std::max(18, dp_px(24));
  const int pip_gap = std::max(8, dp_px(12));
  const int chev_r = std::max(4, dp_px(6));
  const int side_gap = std::max(10, dp_px(14));

  const int vis_count = std::clamp(total_pages, 2, 6);
  const int clamped_act = std::clamp(active_page, 0, vis_count - 1);
  const int pips_span = act_w + (vis_count - 1) * dot_h + (vis_count - 1) * pip_gap;
  const int max_w = std::max(dp_px(96), ly.band_safe_span(y_mid, hit_h + 2, dp_px(16)));
  const int cluster_w = std::min(max_w, pips_span + 2 * (side_gap + 2 * chev_r));

  // Open arcade-style stepper (zero frosted-glass pill backdrop — D-043 / D-048)
  const int lx = cx - cluster_w / 2 + chev_r;
  const int rx = cx + cluster_w / 2 - chev_r;
  const UiColor chev_col = mix_color_q8(kChromeMuted, col_white, 150);
  draw_icon_chevron(it, lx, y_mid, chev_r, false, chev_col, true);
  draw_icon_chevron(it, rx, y_mid, chev_r, true, chev_col, true);

  int cur_x = cx - pips_span / 2;
  const float rad = std::max(2.0f, dp_f(2.5f));
  const UiColor act_hi = mix_color_q8(theme_primary, col_white, 135);
  const UiColor act_lo = scale_color(theme_primary, 0.58f);
  for (int i = 0; i < vis_count; ++i) {
    if (i == clamped_act) {
      fill_round_rect_aa(it, cur_x + 1, y_mid - dot_r + 1, act_w, dot_h, rad, kChromeShadow);
      fill_round_rect_aa(it, cur_x, y_mid - dot_r, act_w, dot_h, rad, theme_primary);
      fast_hline(it, cur_x + 2, y_mid - dot_r + 1, std::max(2, act_w - 4), act_hi);
      fast_hline(it, cur_x + 2, y_mid + dot_r - 1, std::max(2, act_w - 4), act_lo);
      cur_x += act_w + pip_gap;
    } else {
      fill_round_rect_aa(it, cur_x + 1, y_mid - dot_r + 1, dot_h, dot_h, rad, kChromeShadow);
      fill_round_rect_aa(it, cur_x, y_mid - dot_r, dot_h, dot_h, rad, kChromeTrack);
      stroke_round_rect_aa(it, cur_x, y_mid - dot_r, dot_h, dot_h, rad, col_inactive, kChromeTrackBorder, 1);
      cur_x += dot_h + pip_gap;
    }
  }

  const int hit_w = std::min(max_w, cluster_w + 2 * dp_px(10));
  const int hit_x0 = cx - hit_w / 2;
  const int hit_y0 = y_mid - hit_h / 2;
  const int half_w = hit_w / 2;
  if (prev_wid != WidgetId::NONE) {
    frame_hits().add_rect(hit_x0, hit_y0, half_w, hit_h, prev_wid, kHitTap, -1);
  }
  if (next_wid != WidgetId::NONE) {
    frame_hits().add_rect(hit_x0 + half_w, hit_y0, hit_w - half_w, hit_h, next_wid, kHitTap, 1);
  }
}

// ==============================================================================
// 3. Shared Sub-Pixel SDF Horology Primitives
// ==============================================================================
void draw_aa_line(Rgb565Surface &it, float x0, float y0, float x1, float y1,
                  float width, UiColor col, int alpha_max) {
  if (width <= 0.05f || alpha_max <= 0) return;
  const float r = 0.5f * width;
  const float pad = r + 1.25f;
  const int min_y = std::max(clip_y0(), static_cast<int>(std::floor(std::min(y0, y1) - pad)));
  const int max_y = std::min(clip_y1(), static_cast<int>(std::ceil(std::max(y0, y1) + pad)));
  if (min_y > max_y) return;

  const int bbox_x0 = std::max(0, static_cast<int>(std::floor(std::min(x0, x1) - pad)));
  const int bbox_x1 = std::min(SCREEN_W - 1, static_cast<int>(std::ceil(std::max(x0, x1) + pad)));
  if (bbox_x0 > bbox_x1) return;

  const float vx = x1 - x0;
  const float vy = y1 - y0;
  const float len2 = vx * vx + vy * vy;
  const float inv_len2 = (len2 > 1e-4f) ? (1.0f / len2) : 0.0f;
  const bool steep_enough = (std::fabs(vy) > 0.75f);
  const float slope_xy = steep_enough ? (vx / vy) : 0.0f;
  const float row_half_span = steep_enough
                                  ? (pad * std::sqrt(1.0f + slope_xy * slope_xy) + 1.5f)
                                  : 0.0f;

  for (int py = min_y; py <= max_y; ++py) {
    const float yc = static_cast<float>(py) + 0.5f;
    int rx0 = bbox_x0;
    int rx1 = bbox_x1;
    if (steep_enough) {
      const float x_cross = x0 + (yc - y0) * slope_xy;
      rx0 = std::max(bbox_x0, static_cast<int>(std::floor(x_cross - row_half_span)));
      rx1 = std::min(bbox_x1, static_cast<int>(std::ceil(x_cross + row_half_span)));
    }
    for (int px = rx0; px <= rx1; ++px) {
      const float xc = static_cast<float>(px) + 0.5f;
      const float t = (inv_len2 > 0.0f)
                          ? std::clamp(((xc - x0) * vx + (yc - y0) * vy) * inv_len2, 0.0f, 1.0f)
                          : 0.0f;
      const float dx = xc - (x0 + t * vx);
      const float dy = yc - (y0 + t * vy);
      const float dist = std::sqrt(dx * dx + dy * dy);
      const float cov = r + 0.5f - dist;
      if (cov > 0.0f) {
        const int a = (cov >= 1.0f) ? alpha_max
                                    : ((static_cast<int>(cov * 255.0f + 0.5f) * alpha_max) / 255);
        fast_pixel_blend(it, px, py, col, a);
      }
    }
  }
}

void draw_aa_disc(Rgb565Surface &it, float cx, float cy, float r, UiColor col, int alpha_max) {
  if (r <= 0.05f || alpha_max <= 0) return;
  const float pad = r + 1.0f;
  const int min_y = std::max(clip_y0(), static_cast<int>(std::floor(cy - pad)));
  const int max_y = std::min(clip_y1(), static_cast<int>(std::ceil(cy + pad)));
  if (min_y > max_y) return;
  const int min_x = std::max(0, static_cast<int>(std::floor(cx - pad)));
  const int max_x = std::min(SCREEN_W - 1, static_cast<int>(std::ceil(cx + pad)));
  if (min_x > max_x) return;

  for (int py = min_y; py <= max_y; ++py) {
    const float dy = (static_cast<float>(py) + 0.5f) - cy;
    const float dy2 = dy * dy;
    for (int px = min_x; px <= max_x; ++px) {
      const float dx = (static_cast<float>(px) + 0.5f) - cx;
      const float dist = std::sqrt(dx * dx + dy2);
      const float cov = r + 0.5f - dist;
      if (cov > 0.0f) {
        const int a = (cov >= 1.0f) ? alpha_max
                                    : ((static_cast<int>(cov * 255.0f + 0.5f) * alpha_max) / 255);
        fast_pixel_blend(it, px, py, col, a);
      }
    }
  }
}

void draw_aa_ring(Rgb565Surface &it, float cx, float cy, float r, float thick, UiColor col, int alpha_max) {
  if (r <= 0.25f || thick <= 0.05f || alpha_max <= 0) return;
  const float half_t = 0.5f * thick;
  const float pad = r + half_t + 1.0f;
  const int min_y = std::max(clip_y0(), static_cast<int>(std::floor(cy - pad)));
  const int max_y = std::min(clip_y1(), static_cast<int>(std::ceil(cy + pad)));
  if (min_y > max_y) return;
  const int min_x = std::max(0, static_cast<int>(std::floor(cx - pad)));
  const int max_x = std::min(SCREEN_W - 1, static_cast<int>(std::ceil(cx + pad)));
  if (min_x > max_x) return;

  const float r_out = r + half_t + 0.75f;
  const float r_in = std::max<float>(0.0f, r - half_t - 0.75f);
  const float r_out2 = r_out * r_out;
  const float r_in2 = r_in * r_in;

  auto scan_span = [&](int py, float dy2, int sx0, int sx1) {
    for (int px = sx0; px <= sx1; ++px) {
      const float dx = (static_cast<float>(px) + 0.5f) - cx;
      const float dist = std::sqrt(dx * dx + dy2);
      const float cov = half_t + 0.5f - std::fabs(dist - r);
      if (cov > 0.0f) {
        const int a = (cov >= 1.0f) ? alpha_max
                                    : ((static_cast<int>(cov * 255.0f + 0.5f) * alpha_max) / 255);
        fast_pixel_blend(it, px, py, col, a);
      }
    }
  };

  for (int py = min_y; py <= max_y; ++py) {
    const float dy = (static_cast<float>(py) + 0.5f) - cy;
    const float dy2 = dy * dy;
    if (dy2 >= r_out2) continue;
    const float x_out = std::sqrt(r_out2 - dy2);
    const int lx0 = std::max(min_x, static_cast<int>(std::floor(cx - x_out - 0.5f)));
    const int rx1 = std::min(max_x, static_cast<int>(std::ceil(cx + x_out - 0.5f)));
    if (lx0 > rx1) continue;
    if (r_in > 0.0f && dy2 < r_in2) {
      const float x_in = std::sqrt(r_in2 - dy2);
      const int lx1 = std::min(rx1, static_cast<int>(std::ceil(cx - x_in - 0.5f)));
      const int rx0 = std::max(lx0, static_cast<int>(std::floor(cx + x_in - 0.5f)));
      if (lx0 <= lx1) scan_span(py, dy2, lx0, lx1);
      const int right_start = std::max(lx1 + 1, rx0);
      if (right_start <= rx1) scan_span(py, dy2, right_start, rx1);
    } else {
      scan_span(py, dy2, lx0, rx1);
    }
  }
}

void draw_aa_arc(Rgb565Surface &it, float cx, float cy, float r, float thick,
                 float prog, UiColor col, int alpha_max) {
  if (!(r > 0.25f) || !(thick > 0.05f) || !(prog > 0.002f) || alpha_max <= 0 ||
      std::isnan(cx) || std::isnan(cy)) {
    return;
  }
  if (prog >= 0.995f) {
    draw_aa_ring(it, cx, cy, r, thick, col, alpha_max);
    return;
  }
  const float half_t = 0.5f * thick;
  const float pad = r + half_t + 1.0f;
  const int min_y = std::max(clip_y0(), static_cast<int>(std::floor(cy - pad)));
  const int max_y = std::min(clip_y1(), static_cast<int>(std::ceil(cy + pad)));
  if (min_y > max_y) return;
  const int min_x = std::max(0, static_cast<int>(std::floor(cx - pad)));
  const int max_x = std::min(SCREEN_W - 1, static_cast<int>(std::ceil(cx + pad)));
  if (min_x > max_x) return;

  const float theta = std::clamp(prog, 0.0f, 1.0f) * (2.0f * PI_F);
  float sin_t = 0.0f, cos_t = 1.0f;
  fast_sincos(theta, sin_t, cos_t);
  const float ux = sin_t;
  const float uy = -cos_t;
  const bool past_half = (prog >= 0.5f);
  const float r_out = r + half_t + 0.75f;
  const float r_in = std::max<float>(0.0f, r - half_t - 0.75f);
  const float r_out2 = r_out * r_out;
  const float r_in2 = r_in * r_in;

  auto scan_arc_span = [&](int py, float dy, float dy2, int sx0, int sx1) {
    for (int px = sx0; px <= sx1; ++px) {
      const float dx = (static_cast<float>(px) + 0.5f) - cx;
      const bool in_sweep = (dx >= 0.0f)
                                ? (past_half || ((dx * uy - dy * ux) >= 0.0f))
                                : (past_half && ((dx * uy - dy * ux) >= 0.0f));
      if (!in_sweep) continue;
      const float dist = std::sqrt(dx * dx + dy2);
      const float cov = half_t + 0.5f - std::fabs(dist - r);
      if (cov > 0.0f) {
        const int a = (cov >= 1.0f) ? alpha_max
                                    : ((static_cast<int>(cov * 255.0f + 0.5f) * alpha_max) / 255);
        fast_pixel_blend(it, px, py, col, a);
      }
    }
  };

  for (int py = min_y; py <= max_y; ++py) {
    const float dy = (static_cast<float>(py) + 0.5f) - cy;
    const float dy2 = dy * dy;
    if (dy2 >= r_out2) continue;
    const float x_out = std::sqrt(r_out2 - dy2);
    const int lx0 = std::max(min_x, static_cast<int>(std::floor(cx - x_out - 0.5f)));
    const int rx1 = std::min(max_x, static_cast<int>(std::ceil(cx + x_out - 0.5f)));
    if (lx0 > rx1) continue;
    if (r_in > 0.0f && dy2 < r_in2) {
      const float x_in = std::sqrt(r_in2 - dy2);
      const int lx1 = std::min(rx1, static_cast<int>(std::ceil(cx - x_in - 0.5f)));
      const int rx0 = std::max(lx0, static_cast<int>(std::floor(cx + x_in - 0.5f)));
      if (lx0 <= lx1) scan_arc_span(py, dy, dy2, lx0, lx1);
      const int right_start = std::max(lx1 + 1, rx0);
      if (right_start <= rx1) scan_arc_span(py, dy, dy2, right_start, rx1);
    } else {
      scan_arc_span(py, dy, dy2, lx0, rx1);
    }
  }
}

void draw_aa_solar_arc(Rgb565Surface &it, float cx, float cy, float r,
                       float prog, float thick_trav, float thick_rem,
                       UiColor col_trav, UiColor col_rem, UiColor col_glow,
                       bool draw_horizon_glow) {
  if (!(r > 8.0f) || std::isnan(cx) || std::isnan(cy)) return;
  const float p = std::clamp(prog, 0.0f, 1.0f);
  // Upper-hemisphere solar arc: left (East, angle pi) -> zenith (pi/2) -> right (West, 0).
  const float split_ang = PI_F * (1.0f - p);
  float sin_s = 0.0f, cos_s = 1.0f;
  fast_sincos(split_ang, sin_s, cos_s);
  const float sx = cos_s;   // ray from center to sun position
  const float sy = -sin_s;  // screen Y is down

  const float max_t = std::max(thick_trav, thick_rem) + std::max(2.0f, dp_f(2.5f));
  const float half_max = 0.5f * max_t;
  const int min_y = std::max(clip_y0(), static_cast<int>(std::floor(cy - r - half_max - 1.5f)));
  const int max_y = std::min(clip_y1(), static_cast<int>(std::ceil(cy + 1.0f)));
  const int min_x = std::max(0, static_cast<int>(std::floor(cx - r - half_max - 1.5f)));
  const int max_x = std::min(SCREEN_W - 1, static_cast<int>(std::ceil(cx + r + half_max + 1.5f)));
  if (min_y > max_y || min_x > max_x) return;

  // Pass 1: Subtle warm golden horizon glow fade inside the traversed portion of the dome.
  if (draw_horizon_glow && p > 0.01f) {
    const float r_glow = std::max(2.0f, r - 0.5f * thick_trav);
    const float r_glow2 = r_glow * r_glow;
    const float inv_r = 1.0f / std::max(1.0f, r_glow);
    for (int py = min_y; py <= max_y; ++py) {
      const float dy = (static_cast<float>(py) + 0.5f) - cy;
      if (dy > 0.0f) continue;
      const float dy2 = dy * dy;
      if (dy2 >= r_glow2) continue;
      const float x_span = std::sqrt(r_glow2 - dy2);
      const int gx0 = std::max(min_x, static_cast<int>(std::floor(cx - x_span)));
      const int gx1 = std::min(max_x, static_cast<int>(std::ceil(cx + x_span)));
      const float horiz_k = 1.0f - std::clamp((-dy) * inv_r, 0.0f, 1.0f);
      const int base_a = static_cast<int>(horiz_k * horiz_k * 44.0f + 6.0f);
      for (int px = gx0; px <= gx1; ++px) {
        const float dx = (static_cast<float>(px) + 0.5f) - cx;
        // Traversed region (East..Sun on upper hemisphere): (sx * dy - sy * dx) <= 0.
        if ((p < 0.999f) && ((sx * dy - sy * dx) > 0.0f)) continue;
        fast_pixel_blend(it, px, py, col_glow, base_a);
      }
    }
  }

  // Pass 2: Shadow casing + dual-state AA arc (thick glowing gold traversed, dashed silver remaining).
  const float r_out = r + half_max + 0.75f;
  const float r_in = std::max(0.0f, r - half_max - 0.75f);
  const float r_out2 = r_out * r_out;
  const float r_in2 = r_in * r_in;
  const float half_trav = 0.5f * thick_trav;
  const float half_rem = 0.5f * thick_rem;
  const float casing_pad = std::max(1.25f, dp_f(1.5f));
  const float dash_period_px = std::max(10.0f, dp_f(12.0f));

  auto scan_solar_span = [&](int py, float dy, float dy2, int sx0, int sx1) {
    for (int px = sx0; px <= sx1; ++px) {
      const float dx = (static_cast<float>(px) + 0.5f) - cx;
      const float dist = std::sqrt(dx * dx + dy2);
      const float radial = std::fabs(dist - r);
      const bool is_trav = (p >= 0.999f) || ((p > 0.001f) && ((sx * dy - sy * dx) <= 0.0f));
      if (!is_trav) {
        // Crisp dashed pattern along arc length using fast chord approximation (no atan2).
        const float chord_u = std::acos(std::clamp(dx / std::max(1.0f, dist), -1.0f, 1.0f)) * r;
        const float phase = std::fmod(chord_u, dash_period_px);
        if (phase > dash_period_px * 0.56f) continue;
      }
      const float ht = is_trav ? half_trav : half_rem;
      const float cov_case = (ht + casing_pad) + 0.5f - radial;
      if (cov_case <= 0.0f) continue;
      const float cov_core = ht + 0.5f - radial;
      if (cov_core > 0.0f) {
        const int a_core = (cov_core >= 1.0f) ? (is_trav ? 255 : 220)
                                              : static_cast<int>(cov_core * (is_trav ? 255.0f : 220.0f));
        fast_pixel_blend(it, px, py, is_trav ? col_trav : col_rem, a_core);
      } else {
        const int a_case = static_cast<int>(std::clamp(cov_case, 0.0f, 1.0f) * 168.0f);
        if (a_case > 0) fast_pixel_blend(it, px, py, kChromeShadow, a_case);
      }
    }
  };

  for (int py = min_y; py <= max_y; ++py) {
    const float dy = (static_cast<float>(py) + 0.5f) - cy;
    if (dy > 0.5f) continue;
    const float dy2 = dy * dy;
    if (dy2 >= r_out2) continue;
    const float x_out = std::sqrt(r_out2 - dy2);
    const int lx0 = std::max(min_x, static_cast<int>(std::floor(cx - x_out - 0.5f)));
    const int rx1 = std::min(max_x, static_cast<int>(std::ceil(cx + x_out - 0.5f)));
    if (lx0 > rx1) continue;
    if (r_in > 0.0f && dy2 < r_in2) {
      const float x_in = std::sqrt(r_in2 - dy2);
      const int lx1 = std::min(rx1, static_cast<int>(std::ceil(cx - x_in - 0.5f)));
      const int rx0 = std::max(lx0, static_cast<int>(std::floor(cx + x_in - 0.5f)));
      if (lx0 <= lx1) scan_solar_span(py, dy, dy2, lx0, lx1);
      const int right_start = std::max(lx1 + 1, rx0);
      if (right_start <= rx1) scan_solar_span(py, dy, dy2, right_start, rx1);
    } else {
      scan_solar_span(py, dy, dy2, lx0, rx1);
    }
  }
}

void draw_aa_tapered_hand(Rgb565Surface &it, float cx, float cy, float angle_rad,
                          float tail_len, float tip_len, float root_w, float tip_w,
                          UiColor body_col, UiColor lume_col,
                          bool draw_lume, bool draw_shadow) {
  const float s_ang = std::sin(angle_rad);
  const float c_ang = std::cos(angle_rad);
  const float ux = s_ang;
  const float uy = -c_ang;

  const float x0 = cx - tail_len * ux;
  const float y0 = cy - tail_len * uy;
  const float x1 = cx + tip_len * ux;
  const float y1 = cy + tip_len * uy;
  const float total_len = tail_len + tip_len;
  if (total_len <= 0.5f) return;

  if (draw_shadow) {
    const float sh_off = std::max(1.0f, dp_f(2.0f));
    draw_aa_line(it, x0 + sh_off, y0 + sh_off + 0.5f, x1 + sh_off, y1 + sh_off + 0.5f,
                 0.55f * (root_w + tip_w), kChromeShadow, 92);
  }

  const float max_r = 0.5f * std::max(root_w, tip_w);
  const float pad = max_r + 1.5f;
  const int min_y = std::max(clip_y0(), static_cast<int>(std::floor(std::min(y0, y1) - pad)));
  const int max_y = std::min(clip_y1(), static_cast<int>(std::ceil(std::max(y0, y1) + pad)));
  const int bbox_x0 = std::max(0, static_cast<int>(std::floor(std::min(x0, x1) - pad)));
  const int bbox_x1 = std::min(SCREEN_W - 1, static_cast<int>(std::ceil(std::max(x0, x1) + pad)));
  if (min_y <= max_y && bbox_x0 <= bbox_x1) {
    const float vx = x1 - x0;
    const float vy = y1 - y0;
    const float inv_len2 = 1.0f / (total_len * total_len);
    const bool steep_enough = (std::fabs(vy) > 0.75f);
    const float slope_xy = steep_enough ? (vx / vy) : 0.0f;
    const float row_half_span = steep_enough
                                    ? (pad * std::sqrt(1.0f + slope_xy * slope_xy) + 1.5f)
                                    : 0.0f;

    for (int py = min_y; py <= max_y; ++py) {
      const float yc = static_cast<float>(py) + 0.5f;
      int rx0 = bbox_x0;
      int rx1 = bbox_x1;
      if (steep_enough) {
        const float x_cross = x0 + (yc - y0) * slope_xy;
        rx0 = std::max(bbox_x0, static_cast<int>(std::floor(x_cross - row_half_span)));
        rx1 = std::min(bbox_x1, static_cast<int>(std::ceil(x_cross + row_half_span)));
      }
      for (int px = rx0; px <= rx1; ++px) {
        const float xc = static_cast<float>(px) + 0.5f;
        const float t = std::clamp(((xc - x0) * vx + (yc - y0) * vy) * inv_len2, 0.0f, 1.0f);
        const float hw = 0.5f * (root_w + (tip_w - root_w) * t);
        const float dx = xc - (x0 + t * vx);
        const float dy = yc - (y0 + t * vy);
        const float dist = std::sqrt(dx * dx + dy * dy);
        const float cov = hw + 0.5f - dist;
        if (cov > 0.0f) {
          fast_pixel_blend(it, px, py, body_col, aa_coverage_8(cov));
        }
      }
    }
  }

  if (draw_lume && tip_len > 18.0f) {
    const float l0 = 0.28f * tip_len;
    const float l1 = 0.86f * tip_len;
    const float lw = std::max(1.4f, 0.34f * (root_w + tip_w));
    draw_aa_line(it, cx + l0 * ux, cy + l0 * uy, cx + l1 * ux, cy + l1 * uy, lw, lume_col, 245);
  }
}

void render_analog_chapter_ring(Rgb565Surface &it, int cx, int cy, int r_dial,
                                UiColor cardinal_col, UiColor major_col,
                                UiColor minor_col, bool double_twelve) {
  const float fcx = static_cast<float>(cx) + 0.5f;
  const float fcy = static_cast<float>(cy) + 0.5f;
  const float r_out = static_cast<float>(r_dial);
  const float ds = r_out / 224.0f;
  const float w_card = std::max(2.6f, 3.6f * ds);
  const float w_maj = std::max(2.0f, 2.6f * ds);
  const float w_min = std::max(1.1f, 1.4f * ds);
  const float len_card = 22.0f * ds;
  const float len_maj = 16.0f * ds;
  const float len_min = 8.5f * ds;

  for (int i = 0; i < 60; ++i) {
    // 60-step chapter ring: angle = i * 2*PI/60 - PI/2 -> cos = DIAL_SIN[i], sin = -DIAL_COS[i]
    const float c = DIAL_SIN[i];
    const float s = -DIAL_COS[i];
    if (i == 0 && double_twelve) {
      const float sep = 3.4f * ds;
      const float nx = -s;
      const float ny = c;
      const float r_in = r_out - len_card;
      draw_aa_line(it, fcx + r_in * c - sep * nx, fcy + r_in * s - sep * ny,
                   fcx + r_out * c - sep * nx, fcy + r_out * s - sep * ny,
                   w_maj, cardinal_col, 255);
      draw_aa_line(it, fcx + r_in * c + sep * nx, fcy + r_in * s + sep * ny,
                   fcx + r_out * c + sep * nx, fcy + r_out * s + sep * ny,
                   w_maj, cardinal_col, 255);
    } else if (i % 15 == 0) {
      const float r_in = r_out - len_card;
      draw_aa_line(it, fcx + r_in * c, fcy + r_in * s, fcx + r_out * c, fcy + r_out * s,
                   w_card, cardinal_col, 255);
    } else if (i % 5 == 0) {
      const float r_in = r_out - len_maj;
      draw_aa_line(it, fcx + r_in * c, fcy + r_in * s, fcx + r_out * c, fcy + r_out * s,
                   w_maj, major_col, 235);
    } else {
      const float r_in = r_out - len_min;
      draw_aa_line(it, fcx + r_in * c, fcy + r_in * s, fcx + r_out * c, fcy + r_out * s,
                   w_min, minor_col, 175);
    }
  }
}

void render_center_arbor_aa(Rgb565Surface &it, int cx, int cy,
                            UiColor outer_col, UiColor cap_col, UiColor jewel_col) {
  const float ds = static_cast<float>(SCREEN_MIN_DIM) / 466.0f;
  const int r_outer = std::max(6, static_cast<int>(std::lround(8.0f * ds)));
  const int r_cap = std::max(4, static_cast<int>(std::lround(5.0f * ds)));
  const int r_jewel = std::max(2, static_cast<int>(std::lround(2.0f * ds)));
  fast_filled_circle_aa(it, cx + 1, cy + 1, r_outer + 1, kChromeShadow);
  fast_filled_circle_aa(it, cx, cy, r_outer, outer_col);
  fast_filled_circle_aa(it, cx, cy, r_cap, cap_col);
  fast_filled_circle_aa(it, cx, cy, r_jewel, jewel_col);
}

}  // namespace ui

}  // namespace latter_ui
