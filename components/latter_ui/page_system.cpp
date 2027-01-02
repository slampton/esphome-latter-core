#include "ui_pages.h"
#include "ui_app_module.h"
#include "ui_tile_grid.h"
#include "touch_dispatch_internal.h"
#include "latter_actions.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <span>

namespace latter_ui {
using namespace latter_core;

namespace {

void draw_system_tile_icon(Rgb565Surface &it, int ix, int iy, int ir,
                           UiColor col, bool shadow, void *user_ctx) {
  const auto route = static_cast<RouteId>(static_cast<uint8_t>(reinterpret_cast<uintptr_t>(user_ctx)));
  ui::draw_route_icon(it, route, ix, iy, ir, col, shadow);
}

struct SysPowerRowSpec {
  SysPowerRowId id;
  const char *label;
  PrefKey pk;
  std::span<const std::string_view> opts;
  const char *(*value_fn)(const PersistedDevicePrefs &);
};

// Power rows: card label prefix + the generated option ring each row cycles through on tap.
constexpr SysPowerRowSpec kSysPowerRows[] = {
    {SysPowerRowId::PICKUP_WAKE, "Pickup Wake", PrefKey::PICKUP_TO_WAKE,
     kPrefOptsPickupToWake, &pref_pickup_to_wake_cstr},
    {SysPowerRowId::TAP_WAKE, "Tap Wake", PrefKey::TAP_TO_WAKE,
     kPrefOptsTapToWake, &pref_tap_to_wake_cstr},
    {SysPowerRowId::BATTERY_TIMEOUT, "Battery Timeout", PrefKey::BATTERY_SCREEN_TIMEOUT,
     kPrefOptsBatteryScreenTimeout, &pref_battery_screen_timeout_cstr},
    {SysPowerRowId::DOCKED_TIMEOUT,
     (LATTER_IS_STATIONARY || !LATTER_HAS_BATTERY) ? "Screen Timeout" : "Docked Timeout",
     PrefKey::DOCKED_SCREEN_TIMEOUT, kPrefOptsDockedScreenTimeout,
     &pref_docked_screen_timeout_cstr},
    {SysPowerRowId::HIBERNATE, "Hibernate", PrefKey::BATTERY_HIBERNATE_TIMEOUT,
     kPrefOptsBatteryHibernateTimeout, &pref_battery_hibernate_timeout_cstr},
    {SysPowerRowId::BEDTIME_SCREEN, "Bedtime Screen", PrefKey::BEDTIME_DISPLAY,
     kPrefOptsBedtimeDisplay, &pref_bedtime_display_cstr},
};

const SysPowerRowSpec &sys_power_row_spec(SysPowerRowId id) noexcept {
  for (const SysPowerRowSpec &row : kSysPowerRows) {
    if (row.id == id) return row;
  }
  return kSysPowerRows[0];
}

constexpr UiLayout kSysLayout = layout();

}  // namespace

int collect_system_dashboard_tiles(SysDashboardTileSpec out[kMaxSystemDashboardItems]) noexcept {
  int n = 0;
  out[n++] = {"Display", RouteId::SETTINGS_DISPLAY};
  out[n++] = {"Interface", RouteId::SETTINGS_INTERFACE};
  out[n++] = {"Audio", RouteId::SETTINGS_AUDIO};
  out[n++] = {"Power", RouteId::SETTINGS_POWER};
#if LATTER_HAS_BLE_BEACON && !LATTER_IS_STATIONARY
  out[n++] = {"Presence", RouteId::SETTINGS_PRESENCE};
#endif
  out[n++] = {"System", RouteId::SETTINGS_SYSTEM};
  return n;
}

int collect_system_display_rows(const PersistedDevicePrefs &prefs,
                                SysDisplayRowId out[7]) noexcept {
  int n = 0;
  out[n++] = SysDisplayRowId::AUTO_BRIGHT;
  out[n++] = SysDisplayRowId::BRIGHTNESS;
  out[n++] = SysDisplayRowId::COLOR;
  out[n++] = SysDisplayRowId::GLASS_STYLE;
  out[n++] = SysDisplayRowId::SAVER_MODE;
  if (prefs.screensaver_mode != static_cast<uint8_t>(ScreensaverMode::Never)) {
    out[n++] = SysDisplayRowId::SAVER_TIMEOUT;
    out[n++] = SysDisplayRowId::SAVER_STYLE;
  }
  return n;
}

int collect_system_interface_rows(SysInterfaceRowId out[5]) noexcept {
  int n = 0;
  out[n++] = SysInterfaceRowId::FORMAT;
  out[n++] = SysInterfaceRowId::CLOCK_FACE;
  out[n++] = SysInterfaceRowId::WEATHER_SKY;
  out[n++] = SysInterfaceRowId::MUSIC_AUTO_OPEN;
  out[n++] = SysInterfaceRowId::NAV_BAR_OVERFLOW;
  return n;
}

int collect_system_audio_rows(SysAudioRowId out[4]) noexcept {
  int n = 0;
  out[n++] = SysAudioRowId::WAKE_MODE;
  out[n++] = SysAudioRowId::WAKE_WORD;
  out[n++] = SysAudioRowId::ALERT_VOL;
  out[n++] = SysAudioRowId::WAKE_SCREEN;
  return n;
}

int collect_system_power_rows(SysPowerRowId out[6]) noexcept {
  int n = 0;
#if LATTER_HAS_IMU
  out[n++] = SysPowerRowId::PICKUP_WAKE;
#endif
  out[n++] = SysPowerRowId::TAP_WAKE;
#if LATTER_HAS_BATTERY
  out[n++] = SysPowerRowId::BATTERY_TIMEOUT;
#endif
  out[n++] = SysPowerRowId::DOCKED_TIMEOUT;
#if LATTER_HAS_BATTERY
  out[n++] = SysPowerRowId::HIBERNATE;
#endif
  out[n++] = SysPowerRowId::BEDTIME_SCREEN;
  return n;
}

namespace {

inline void draw_sys_back(Rgb565Surface &it, const UiFrameContext &ctx) {
  render_back_button(it, ctx.cx, ctx.font_small, kSysLayout.back_y, "< Back");
}

inline void draw_sys_cycle_card_y(Rgb565Surface &it, const UiFrameContext &ctx,
                                  bool menu_scroll_active, int y_mid, const char *label,
                                  int row_slot, int16_t param, bool enabled = true) {
  const uint16_t wid = (!menu_scroll_active && enabled && row_slot >= 0)
                           ? WidgetId::LIST_ROW
                           : WidgetId::NONE;
  ui::setting_cycle_row(it, ctx.cx, y_mid, kSysLayout.list_card_w, kSysLayout.list_h,
                        label, enabled, ctx.font_small, ctx.col_white, ctx.col_slate,
                        ctx.col_silver, wid, kHitTap, param, static_cast<int8_t>(row_slot));
}

inline void draw_sys_slider_card_y(Rgb565Surface &it, const UiFrameContext &ctx,
                                   bool menu_scroll_active, int y_mid, const char *label,
                                   int pct, int min_pct, int max_pct,
                                   uint16_t wid, int16_t param, int row_slot) {
  ui::slider_card_row(it, ctx.cx, y_mid, kSysLayout.list_card_w, kSysLayout.list_h,
                      label, pct, min_pct, max_pct, true,
                      ctx.theme_primary, kChromeCardBrdOn, ctx.font_small, ctx.col_white,
                      (!menu_scroll_active && row_slot >= 0) ? wid : WidgetId::NONE,
                      param, static_cast<int8_t>(row_slot));
}

inline void draw_sys_toggle_card_y(Rgb565Surface &it, const UiFrameContext &ctx,
                                   bool menu_scroll_active, int y_mid, const char *label,
                                   bool is_on, int row_slot, int16_t param) {
  const uint16_t wid = (!menu_scroll_active && row_slot >= 0 && row_slot < kMaxListSlots)
                           ? WidgetId::LIST_ROW
                           : WidgetId::NONE;
  ui::toggle_card_row(it, ctx.cx, y_mid, kSysLayout.list_card_w, kSysLayout.list_h,
                      label, is_on, ctx.font_small, ctx.theme_primary,
                      ctx.col_white, ctx.col_slate, wid, param, static_cast<int8_t>(row_slot));
}

inline void draw_sys_action_card_y(Rgb565Surface &it, const UiFrameContext &ctx,
                                   bool menu_scroll_active, int y_mid, const char *label,
                                   UiColor brd_c, uint16_t wid, int16_t param, int8_t slot_idx) {
  ui::list_row(it, ctx.cx, y_mid, kSysLayout.list_card_w, kSysLayout.list_h,
               label != nullptr ? label : "", nullptr,
               kChromeGlassTint, brd_c, ctx.col_white, ctx.col_slate, ctx.font_small,
               menu_scroll_active ? WidgetId::NONE : wid, kHitTap, param,
               nullptr, nullptr, kPalSlate, slot_idx);
}

inline int compute_sys_scroll_offset(const DeviceRuntimeState &rs, uint32_t now_ms,
                                     int cur_page, int step_rows) {
  const int step_shift = step_rows * kSysLayout.list_stride;
  const int from_off = std::max(0, cur_page - 1) * step_shift;
  if (rs.nav.menu_scroll_active) {
    const int to_off = std::max(0, rs.nav.menu_scroll_target_page - 1) * step_shift;
    const int delta = to_off - from_off;
    const int shift = menu_scroll_shift(std::abs(delta), now_ms);
    return (delta >= 0) ? (from_off + shift) : (from_off - shift);
  }
  const int bounce_y = edge_bounce().offset_px(
      PageId::SYSTEM, GestureAxisLock::Vertical, now_ms, LATTER_PANEL_PPI);
  return from_off - bounce_y;
}

template <typename DrawRowFn>
void render_sys_paged_list(Rgb565Surface &it, const UiFrameContext &ctx,
                           const DeviceRuntimeState &rs, const char *title,
                           int &page_ref, int row_cnt, DrawRowFn &&draw_row_fn) {
  constexpr int per_pg = std::clamp(kSysLayout.list_rows, 4, kMaxListSlots);
  constexpr int row_h = kSysLayout.list_h;
  constexpr int row0_y = kSysLayout.list_row_y(0);
  constexpr int row_s = kSysLayout.list_stride;
  constexpr int row_last_y = kSysLayout.list_row_y(per_pg - 1);
  constexpr int mask_top_h = std::max(kSysLayout.hdr_y + dp_px(18), row0_y - row_h / 2 - dp_px(4));
  constexpr int mask_btm_y = std::min(kSysLayout.back_y - dp_px(16), row_last_y + row_h / 2 + dp_px(4));
  constexpr int min_vis_y = mask_top_h - row_h / 2;
  constexpr int max_vis_y = mask_btm_y + row_h / 2;

  const bool menu_scroll_active = rs.nav.menu_scroll_active;
  const int total_pages = std::max(1, (row_cnt + per_pg - 1) / per_pg);
  const int clamped_pg = std::clamp(page_ref, 1, total_pages);
  page_ref = clamped_pg;
  const int current_offset = compute_sys_scroll_offset(rs, ctx.now_ms, clamped_pg, per_pg);
  const int page_base = (clamped_pg - 1) * per_pg;
  const int prev_clip_y0 = clip_y0();
  const int prev_clip_y1 = clip_y1();
  const int row_clip_y0 = menu_scroll_active ? std::max(prev_clip_y0, mask_top_h) : prev_clip_y0;
  const int row_clip_y1 = menu_scroll_active ? std::min(prev_clip_y1, mask_btm_y - 1) : prev_clip_y1;
  if (row_clip_y0 <= row_clip_y1) {
    if (menu_scroll_active) set_clip_y_band(row_clip_y0, row_clip_y1);
    for (int i = 0; i < row_cnt; ++i) {
      const int y = row0_y + i * row_s - current_offset;
      if (y < min_vis_y || y > max_vis_y) continue;
      const int row_slot =
          (!menu_scroll_active && i >= page_base && i < page_base + per_pg) ? (i - page_base) : -1;
      draw_row_fn(i, y, row_slot);
    }
    if (menu_scroll_active) set_clip_y_band(prev_clip_y0, prev_clip_y1);
  }
  render_page_header(it, ctx.cx, title, ctx.font_small);
  draw_sys_back(it, ctx);
  if (total_pages > 1) {
    const int active_page =
        menu_scroll_active ? std::clamp(rs.nav.menu_scroll_target_page, 1, total_pages) : clamped_pg;
    render_vertical_page_pips(it, active_page > 1, active_page < total_pages,
                              ctx.col_bg, ctx.col_silver);
  }
}

LATTER_NOINLINE void render_system_dashboard_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                     DeviceRuntimeState &rs) {
  const int cols = effective_tile_grid_cols();
  const int rows = effective_tile_grid_rows();
  const int per_page = std::max(1, cols * rows);
  SysDashboardTileSpec tiles[kMaxSystemDashboardItems]{};
  const int tile_cnt = collect_system_dashboard_tiles(tiles);
  const int total_pages = std::max(1, (tile_cnt + per_page - 1) / per_page);
  const int cur_pg = std::clamp(rs.nav.system_dashboard_page, 0, total_pages - 1);
  rs.nav.system_dashboard_page = cur_pg;

  ui::TileGridEntry entries[kMaxSystemDashboardItems]{};
  for (int i = 0; i < tile_cnt; ++i) {
    const int pg = i / per_page;
    const int local = i % per_page;
    ui::TileGridEntry &e = entries[i];
    e.label = tiles[i].label;
    e.accent_c = ctx.theme_primary;
    e.text_c = ctx.col_white;
    e.draw_icon_fn = draw_system_tile_icon;
    e.icon_ctx = reinterpret_cast<void *>(static_cast<uintptr_t>(static_cast<uint8_t>(tiles[i].route)));
    e.widget_param = static_cast<int16_t>(static_cast<uint8_t>(tiles[i].route));
    e.col = static_cast<int8_t>(local % cols);
    e.row = static_cast<int8_t>(local / cols);
    e.visual_page = static_cast<int8_t>(pg);
  }

  ui::TileGridPageSpec spec{};
  spec.page_id = PageId::SYSTEM;
  spec.cur_page = cur_pg;
  spec.total_pages = total_pages;
  spec.page_title_upper = "SETTINGS";
  spec.entries = entries;
  spec.entry_count = tile_cnt;
  ui::render_tile_grid_page(it, ctx, spec);
}

LATTER_NOINLINE void render_system_display_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                   DeviceRuntimeState &rs,
                                                   const PersistedDevicePrefs &prefs) {
  SysDisplayRowId d_rows[7]{};
  const int row_cnt = collect_system_display_rows(prefs, d_rows);
  const auto bri = resolve_active_brightness_target(
      prefs, weather_state().sun_state, ctx.now.is_valid(),
      ctx.now.is_valid() ? ctx.now.hour : 12,
      area_ctx_state().area_ambient_pct, rs.nav.ambient_bri_override_pct);
  const bool scroll_active = rs.nav.menu_scroll_active;
  char buf[64];
  render_sys_paged_list(it, ctx, rs, "DISPLAY", rs.nav.display_menu_page, row_cnt,
                        [&](int i, int y, int row_slot) {
    const SysDisplayRowId rid = d_rows[i];
    const int16_t rparam = static_cast<int16_t>(rid);
    switch (rid) {
      case SysDisplayRowId::AUTO_BRIGHT: {
        const std::string_view ab_opt(pref_auto_brightness_mode_cstr(prefs));
        const char *ab_s = (ab_opt == "sun_synchronized") ? "Sun"
                           : ((ab_opt == "time_schedule") ? "Sched"
                           : ((ab_opt == "ambient_light") ? "Ambient" : "Off"));
        std::snprintf(buf, sizeof(buf), "Auto Bright: %s", ab_s);
        draw_sys_cycle_card_y(it, ctx, scroll_active, y, buf, row_slot, rparam);
        break;
      }
      case SysDisplayRowId::BRIGHTNESS:
        std::snprintf(buf, sizeof(buf),
                      (bri.kind == ActiveBrightnessTargetKind::BEDTIME) ? "Bedtime Bri: %d%%" : "Brightness: %d%%",
                      static_cast<int>(bri.pct));
        draw_sys_slider_card_y(it, ctx, scroll_active, y, buf, static_cast<int>(bri.pct), 1, 100,
                               WidgetId::SYS_BRI_SLIDER, static_cast<int16_t>(bri.kind), row_slot);
        break;
      case SysDisplayRowId::COLOR: {
        std::snprintf(buf, sizeof(buf), "Color: %s",
                      pref_option_label_cstr(PrefKey::ACCENT_COLOR, pref_accent_color_cstr(prefs)));
        draw_sys_cycle_card_y(it, ctx, scroll_active, y, buf, row_slot, rparam);
        constexpr int swatch_x = kSysLayout.sys_color_swatch_x();
        constexpr int sw_r = dp_px(9);
        fast_filled_circle(it, swatch_x, y, sw_r, ctx.theme_primary);
        fast_circle(it, swatch_x, y, sw_r, ctx.col_white);
        if (!scroll_active && row_slot >= 0) {
          frame_hits().add_circle(swatch_x, y, sw_r + dp_px(8),
                                  WidgetId::SWATCH_BTN, kHitTap, 0, 0, 0);
        }
        break;
      }
      case SysDisplayRowId::GLASS_STYLE:
        std::snprintf(buf, sizeof(buf), "Glass Style: %s",
                      pref_option_label_cstr(PrefKey::GLASS_STYLE, pref_glass_style_cstr(prefs)));
        draw_sys_cycle_card_y(it, ctx, scroll_active, y, buf, row_slot, rparam);
        break;
      case SysDisplayRowId::SAVER_MODE: {
        const std::string_view sm_opt(pref_screensaver_mode_cstr(prefs));
#if LATTER_HAS_BATTERY
        const char *short_m = (sm_opt == "docked_only")
                                  ? "Docked"
                                  : pref_option_label_cstr(PrefKey::SCREENSAVER_MODE,
                                                           pref_screensaver_mode_cstr(prefs));
#else
        const char *short_m = (sm_opt == "never") ? "Never" : "Enabled";
#endif
        std::snprintf(buf, sizeof(buf), "Saver: %s", short_m);
        draw_sys_cycle_card_y(it, ctx, scroll_active, y, buf, row_slot, rparam);
        break;
      }
      case SysDisplayRowId::SAVER_TIMEOUT:
        std::snprintf(buf, sizeof(buf), "Saver Timeout: %s",
                      pref_option_label_cstr(PrefKey::SCREENSAVER_TIMEOUT,
                                             pref_screensaver_timeout_cstr(prefs)));
        draw_sys_cycle_card_y(it, ctx, scroll_active, y, buf, row_slot, rparam);
        break;
      case SysDisplayRowId::SAVER_STYLE: {
        const char *ss_cstr = effective_screensaver_style_cstr(prefs, rs, ctx.now_ms);
        const std::string_view ss_opt(ss_cstr);
        const char *short_s = pref_option_label_cstr(PrefKey::SCREENSAVER_STYLE, ss_cstr);
        static constexpr std::pair<std::string_view, const char *> kSaverShort[] = {
            {"clock_face", "Clock"}, {"photo_frame", "Photo"}, {"camera_view", "Camera"},
            {"digital_rain", "Matrix"}, {"bioluminescent_reef", "Reef"}, {"orbital_orrery", "Orrery"},
            {"prism_silk", "Silk"}, {"rain_on_glass", "Glass"},
        };
        for (const auto &kv : kSaverShort) {
          if (ss_opt == kv.first) {
            short_s = kv.second;
            break;
          }
        }
        std::snprintf(buf, sizeof(buf), "Saver Style: %s", short_s);
        draw_sys_cycle_card_y(it, ctx, scroll_active, y, buf, row_slot, rparam);
        break;
      }
    }
  });
}

LATTER_NOINLINE void render_system_interface_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                     DeviceRuntimeState &rs,
                                                     const PersistedDevicePrefs &prefs) {
  SysInterfaceRowId i_rows[5]{};
  const int row_cnt = collect_system_interface_rows(i_rows);
  const bool scroll_active = rs.nav.menu_scroll_active;
  char buf[64];
  render_sys_paged_list(it, ctx, rs, "INTERFACE", rs.nav.interface_menu_page, row_cnt,
                        [&](int i, int y, int row_slot) {
    const SysInterfaceRowId rid = i_rows[i];
    const int16_t rparam = static_cast<int16_t>(rid);
    switch (rid) {
      case SysInterfaceRowId::FORMAT:
        std::snprintf(buf, sizeof(buf), "Format: %s", prefs.is_24h() ? "24-Hour" : "12-Hour");
        draw_sys_cycle_card_y(it, ctx, scroll_active, y, buf, row_slot, rparam);
        break;
      case SysInterfaceRowId::CLOCK_FACE: {
        const char *face_lbl = "Minimal";
        static constexpr std::pair<std::string_view, const char *> kFaceShort[] = {
            {"split_flap", "Flap"}, {"hybrid_ring", "Hybrid"}, {"chronograph", "Chrono"},
            {"poster_stack", "Poster"}, {"nixie_tube", "Nixie"}, {"word_clock", "Words"},
            {"live_weather", "Weather"},
        };
        for (const auto &kv : kFaceShort) {
          if (ctx.clock_face_style_opt == kv.first) {
            face_lbl = kv.second;
            break;
          }
        }
        std::snprintf(buf, sizeof(buf), "Clock Face: %s", face_lbl);
        draw_sys_cycle_card_y(it, ctx, scroll_active, y, buf, row_slot, rparam);
        break;
      }
      case SysInterfaceRowId::WEATHER_SKY:
        draw_sys_toggle_card_y(it, ctx, scroll_active, y, "Weather Sky",
                               ctx.home_weather_bg, row_slot, rparam);
        break;
      case SysInterfaceRowId::MUSIC_AUTO_OPEN:
        std::snprintf(buf, sizeof(buf), "Music Auto-Open: %s",
                      pref_option_label_cstr(PrefKey::MUSIC_AUTO_OPEN, pref_music_auto_open_cstr(prefs)));
        draw_sys_cycle_card_y(it, ctx, scroll_active, y, buf, row_slot, rparam);
        break;
      case SysInterfaceRowId::NAV_BAR_OVERFLOW: {
        const bool is_more = (prefs.nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
        std::snprintf(buf, sizeof(buf), "Menu Bar: %s", is_more ? "More" : "Scroll");
        draw_sys_cycle_card_y(it, ctx, scroll_active, y, buf, row_slot, rparam);
        break;
      }
    }
  });
}

LATTER_NOINLINE void render_system_audio_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                 const DeviceRuntimeState &rs,
                                                 const PersistedDevicePrefs &prefs) {
  render_page_header(it, ctx.cx, "AUDIO", ctx.font_small);
  SysAudioRowId a_rows[4]{};
  const int row_cnt = collect_system_audio_rows(a_rows);
  const char *ww_mode_cstr = pref_wake_word_mode_cstr(prefs);
  const bool ww_en = (std::string_view(ww_mode_cstr) != "disabled");
  const bool scroll_active = rs.nav.menu_scroll_active;
  char buf[64];
  for (int i = 0; i < row_cnt; ++i) {
    const int y = kSysLayout.list_row_y(i);
    const SysAudioRowId rid = a_rows[i];
    const int16_t rparam = static_cast<int16_t>(rid);
    switch (rid) {
      case SysAudioRowId::WAKE_MODE:
        std::snprintf(buf, sizeof(buf), "Wake Mode: %s",
                      pref_option_label_cstr(PrefKey::WAKE_WORD_MODE, ww_mode_cstr));
        draw_sys_cycle_card_y(it, ctx, scroll_active, y, buf, i, rparam);
        break;
      case SysAudioRowId::WAKE_WORD:
        std::snprintf(buf, sizeof(buf), "Wake Word: %s", ctx.primary_wake_word.c_str());
        draw_sys_cycle_card_y(it, ctx, scroll_active, y, buf, i, rparam, ww_en);
        break;
      case SysAudioRowId::ALERT_VOL: {
        const int av = std::clamp<int>(prefs.alert_volume, 20, 100);
        std::snprintf(buf, sizeof(buf), "Alert Vol: %d%%", av);
        draw_sys_slider_card_y(it, ctx, scroll_active, y, buf, av, 20, 100,
                               WidgetId::SYS_ALERT_VOL_SLIDER, 0, i);
        break;
      }
      case SysAudioRowId::WAKE_SCREEN:
        draw_sys_toggle_card_y(it, ctx, scroll_active, y, "Wake Screen",
                               prefs.wake_screen_on_assist, i, rparam);
        break;
    }
  }
  draw_sys_back(it, ctx);
}

LATTER_NOINLINE void render_system_power_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                 DeviceRuntimeState &rs,
                                                 const PersistedDevicePrefs &prefs) {
  SysPowerRowId p_rows[6]{};
  const int row_cnt = collect_system_power_rows(p_rows);
  const bool scroll_active = rs.nav.menu_scroll_active;
  char buf[64];
  render_sys_paged_list(it, ctx, rs, "POWER", rs.nav.power_menu_page, row_cnt,
                        [&](int i, int y, int row_slot) {
    const SysPowerRowSpec &row = sys_power_row_spec(p_rows[i]);
    const char *val = row.value_fn(prefs);
    if (row.id == SysPowerRowId::BEDTIME_SCREEN) {
      val = (std::string_view(val) == "ambient_clock") ? "Clock" : "Off";
    } else {
      val = pref_option_label_cstr(row.pk, val);
    }
    std::snprintf(buf, sizeof(buf), "%s: %s", row.label, val);
    draw_sys_cycle_card_y(it, ctx, scroll_active, y, buf, row_slot, static_cast<int16_t>(row.id));
  });
}

LATTER_NOINLINE void render_system_presence_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                    const DeviceRuntimeState &rs,
                                                    const PersistedDevicePrefs &prefs) {
  render_page_header(it, ctx.cx, "PRESENCE", ctx.font_small);
  const bool scroll_active = rs.nav.menu_scroll_active;
  draw_sys_toggle_card_y(it, ctx, scroll_active, kSysLayout.list_row_y(0),
                         "BLE Tracking", ctx.ble_active, 0, 0);
#if LATTER_HAS_BATTERY
  char buf[64];
  std::snprintf(buf, sizeof(buf), "Beacon Mode: %s",
                pref_option_label_cstr(PrefKey::BLE_BEACON_MODE, pref_ble_beacon_mode_cstr(prefs)));
  draw_sys_cycle_card_y(it, ctx, scroll_active, kSysLayout.list_row_y(1),
                        buf, 1, 1, ctx.ble_active);
#else
  (void)prefs;
#endif
  draw_sys_back(it, ctx);
}

LATTER_NOINLINE void render_system_actions_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                   const DeviceRuntimeState &rs) {
  render_page_header(it, ctx.cx, "SYSTEM", ctx.font_small);
  const bool scroll_active = rs.nav.menu_scroll_active;
  draw_sys_action_card_y(it, ctx, scroll_active, kSysLayout.list_row_y(0),
                         "Device Info >", kChromeCardBrdOn, WidgetId::LIST_ROW, 0, 0);
  draw_sys_action_card_y(it, ctx, scroll_active, kSysLayout.list_row_y(1),
                         "Software Update >", kChromeCardBrdOn, WidgetId::LIST_ROW, 1, 1);
  draw_sys_action_card_y(it, ctx, scroll_active, kSysLayout.list_row_y(2),
                         "Restart Device", ctx.col_red, WidgetId::SYS_SECONDARY_BTN, 2, 2);
  draw_sys_back(it, ctx);
}

LATTER_NOINLINE void render_system_confirm_restart_subpage(Rgb565Surface &it,
                                                           const UiFrameContext &ctx) {
  ui::confirm_modal(it, ctx.cx, "RESTART DEVICE?", "Reboot firmware now", "",
                    "Cancel", "Restart", ctx.col_red, ui::chrome_danger_bg(),
                    ctx.font_small, ctx.font_small, ctx.col_white, ctx.col_slate);
}

LATTER_NOINLINE void render_system_update_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                  const DeviceRuntimeState &rs,
                                                  const char *version_str) {
  const int cx = ctx.cx;
  const UiFontView font_small = ctx.font_small;
  render_page_header(it, cx, "UPDATE", font_small);
  constexpr ContentBand band = kSysLayout.content_band(false, false, true);
  constexpr int cta_h = action_pill_std_h(kUiScaleMilli);
  constexpr int line_h = std::max(dp_px(20), kAutoFonts.small);
  constexpr VStackItem items[4] = {
      {line_h, 0, -1},
      {line_h, dp_px(kGapTightDp), dp_px(4)},
      {line_h, dp_px(kGapRelatedDp), dp_px(4)},
      {cta_h, dp_px(kGapActionDp), dp_px(kGapRelatedDp)},
  };
  constexpr VStackLayout vs = solve_vstack(band.top, band.bot, items, 4, true, kVStackOpticalTopPct);
  constexpr int y_inst = vs.cy[0];
  constexpr int y_avail = vs.cy[1];
  constexpr int y_summ = vs.cy[2];
  constexpr int y_cta = vs.cy[3];
  char buf[64];
  std::snprintf(buf, sizeof(buf), "Installed: v%s", version_str);
  ui::shadow_print(it, cx, y_inst, font_small, ctx.col_slate, TextAlign::CENTER, buf);

  const bool has_update = is_newer_semver(ctx.fw_latest_ver.sv(), version_str);

  constexpr int max_cta_w = std::min(
      {kSysLayout.max_content_w(), kSysLayout.list_card_w, kSysLayout.band_safe_span(y_cta, cta_h, dp_px(18))});
  std::string summ = "Firmware is up to date";
  const char *cta_lbl = "Update Now";
  UiColor summ_col = ctx.col_white;
  UiColor cta_brd = ctx.theme_primary;
  if (has_update) {
    if (ctx.fw_latest_ver.empty()) {
      std::snprintf(buf, sizeof(buf), "Update available");
    } else {
      std::snprintf(buf, sizeof(buf), "Available: v%s", ctx.fw_latest_ver.c_str());
    }
    summ = ctx.fw_release_summary.str();
    if (summ.empty() || summ == "unavailable" || summ == "unknown") {
      summ = "Firmware update ready.";
    }
  } else {
    std::snprintf(buf, sizeof(buf), "Latest: v%s", version_str);
    cta_lbl = "Check for Updates";
    summ_col = ctx.col_slate;
    if (rs.nav.update_check_state == 1) {
      summ = "Checking Home Assistant...";
      cta_lbl = "Checking...";
      summ_col = ctx.col_silver;
    } else if (rs.nav.update_check_state == 2) {
      summ = "No updates available";
      cta_lbl = "Up to date";
      cta_brd = kChromeCardBrdOn;
    }
  }
  ui::shadow_print(it, cx, y_avail, font_small, ctx.col_silver, TextAlign::CENTER, buf);
  constexpr int summ_max_w = std::min(kSysLayout.max_content_w(), kSysLayout.safe_span(y_summ, dp_px(20)));
  summ = fit_text_to_width_font(summ, summ_max_w, font_small);
  ui::shadow_print(it, cx, y_summ, font_small, summ_col, TextAlign::CENTER, summ.c_str());
  const int cta_w = ui::action_pill_fit_w(cta_lbl, font_small, max_cta_w);
  ui::action_pill_centered(it, cx, cta_w, y_cta, cta_h,
                           cta_brd, ui::chrome_card_bg_off(), cta_lbl, ctx.col_white,
                           font_small, WidgetId::SYS_PRIMARY_BTN, kHitTap);
  draw_sys_back(it, ctx);
}

LATTER_NOINLINE void render_system_confirm_update_subpage(Rgb565Surface &it,
                                                          const UiFrameContext &ctx) {
  ui::confirm_modal(it, ctx.cx, "INSTALL UPDATE?", "Download & flash firmware", "Keep device powered on",
                    "Cancel", "Install", ctx.theme_primary, ui::chrome_card_bg_off(),
                    ctx.font_small, ctx.font_small, ctx.col_white, ctx.col_silver);
}

LATTER_NOINLINE void draw_sys_info_row(Rgb565Surface &it, const UiFrameContext &ctx,
                                       int info_x, int info_right, int start_y, int row_step,
                                       int row_idx, const char *lbl, const char *val,
                                       UiColor val_col) {
  const int ey = start_y + row_idx * row_step;
  const int row_safe_right =
      std::min(info_right, ctx.cx + kSysLayout.safe_span(ey + row_step / 2, dp_px(14)) / 2);
  int w_lbl = 0, x_off = 0, base = 0, th = 0;
  ctx.font_small->measure(lbl, &w_lbl, &x_off, &base, &th);
  const int val_x = info_x + w_lbl + dp_px(8);
  const int max_val_w = std::max(dp_px(60), row_safe_right - val_x);
  const std::string fit_val =
      fit_text_to_width_font(val != nullptr ? val : "", max_val_w, ctx.font_small);
  ui::shadow_print(it, info_x, ey, ctx.font_small, ctx.col_white, TextAlign::TOP_LEFT, lbl);
  ui::shadow_print(it, val_x, ey, ctx.font_small, val_col, TextAlign::TOP_LEFT, fit_val.c_str());
}

LATTER_NOINLINE void render_system_info_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                const DeviceRuntimeState &rs,
                                                const PersistedDevicePrefs &prefs,
                                                const char *version_str) {
  // D-048 / D-070: Passive read-only telemetry renders cleanly on canvas with shadow (ZERO passive glass card!).
  render_page_header(it, ctx.cx, "DEVICE INFO", ctx.font_small);
  const bool studio_only = (prefs.settings_access_policy_enum() == SettingsAccessPolicy::StudioOnly);
  constexpr int info_x = kSysLayout.sys_info_x();
  constexpr int info_right = SCREEN_W - info_x;
  constexpr int info_top = kSysLayout.hdr_y + dp_px(32);
  const int info_bot = kSysLayout.back_y - dp_px(studio_only ? 46 : 30);
  const int row_step = safe_clamp((info_bot - info_top) / 8, dp_px(20), dp_px(34));
  const int start_y = info_top + std::max(0, (info_bot - info_top - row_step * 8) / 2);

  char buf[64];
  const bool has_update = is_newer_semver(ctx.fw_latest_ver.sv(), version_str);
  if (has_update) {
    std::snprintf(buf, sizeof(buf), "v%s (Update: v%s)", version_str, ctx.fw_latest_ver.c_str());
    draw_sys_info_row(it, ctx, info_x, info_right, start_y, row_step, 0, "Version:", buf, ctx.col_gold);
  } else {
    std::snprintf(buf, sizeof(buf), "v%s (Up to date)", version_str);
    draw_sys_info_row(it, ctx, info_x, info_right, start_y, row_step, 0, "Version:", buf, ctx.col_slate);
  }

  const uint32_t up_sec = ctx.now_ms / 1000U;
  const uint32_t up_d = up_sec / 86400U;
  const uint32_t up_h = (up_sec % 86400U) / 3600U;
  const uint32_t up_m = (up_sec % 3600U) / 60U;
  std::snprintf(buf, sizeof(buf), "%lud %02luh %02lum",
                static_cast<unsigned long>(up_d),
                static_cast<unsigned long>(up_h),
                static_cast<unsigned long>(up_m));
  draw_sys_info_row(it, ctx, info_x, info_right, start_y, row_step, 1, "Uptime:", buf, ctx.col_slate);

  if (!latter_site_id().empty() && latter_site_id() != "primary") {
    std::snprintf(buf, sizeof(buf), "Site: %s", latter_site_id().c_str());
    draw_sys_info_row(it, ctx, info_x, info_right, start_y, row_step, 2, "Latter:", buf, ctx.col_silver);
  } else {
    draw_sys_info_row(it, ctx, info_x, info_right, start_y, row_step, 2,
                      "Home Assistant:", ctx.now.is_valid() ? "Connected" : "Syncing...", ctx.col_slate);
  }

  if (rs.nav.wifi_ap_active) {
    std::snprintf(buf, sizeof(buf), "Setup AP (%s)",
                  rs.nav.wifi_ap_ssid[0] != '\0' ? rs.nav.wifi_ap_ssid : "latter-device");
    draw_sys_info_row(it, ctx, info_x, info_right, start_y, row_step, 3, "Wi-Fi:", buf, ctx.col_gold);
    draw_sys_info_row(it, ctx, info_x, info_right, start_y, row_step, 4,
                      "IP:", "192.168.4.1 (Captive Portal)", ctx.col_silver);
  } else {
    if (std::isnan(ctx.wifi_rssi)) {
      std::snprintf(buf, sizeof(buf), "%s dBm  •  BLE: %s", kUnknownGlyph, ctx.ble_active ? "Active" : "Off");
    } else {
      std::snprintf(buf, sizeof(buf), "%.0f dBm  •  BLE: %s", ctx.wifi_rssi, ctx.ble_active ? "Active" : "Off");
    }
    draw_sys_info_row(it, ctx, info_x, info_right, start_y, row_step, 3, "Wi-Fi:", buf, ctx.col_slate);

    draw_sys_info_row(it, ctx, info_x, info_right, start_y, row_step, 4,
                      "IP:", ctx.ip_addr.empty() ? "Connecting..." : ctx.ip_addr.c_str(), ctx.col_slate);
  }

  std::string area_str = latter_area_label().empty() ? std::string(kUnknownGlyph) : latter_area_label();
  if (!latter_ble_proxy().empty()) {
    area_str.append(" (");
    area_str.append(latter_ble_proxy());
    area_str.push_back(')');
  }
  draw_sys_info_row(it, ctx, info_x, info_right, start_y, row_step, 5, "Area:", area_str.c_str(), ctx.col_slate);

#if LATTER_HAS_BATTERY
  if (std::isnan(rs.hw_batt_level) || std::isnan(rs.hw_batt_voltage)) {
    std::snprintf(buf, sizeof(buf), "%s", kUnknownGlyph);
  } else {
    std::snprintf(buf, sizeof(buf), "%.0f%% (%.2fV)%s",
                  rs.hw_batt_level, rs.hw_batt_voltage, rs.hw_batt_charging ? " • Chg" : "");
  }
  draw_sys_info_row(it, ctx, info_x, info_right, start_y, row_step, 6, "Battery:", buf, ctx.col_slate);
#else
  draw_sys_info_row(it, ctx, info_x, info_right, start_y, row_step, 6, "Power:", "Plugged in", ctx.col_slate);
#endif

  if (std::isnan(rs.hw_imu_temp)) {
    std::snprintf(buf, sizeof(buf), "%s • %dKB", kUnknownGlyph, ctx.free_heap_kb);
  } else {
    const float temp_c = rs.hw_imu_temp;
    const float temp_f = temp_c * 1.8f + 32.0f;
    std::snprintf(buf, sizeof(buf), "%.1fC (%.1fF) • %dKB", temp_c, temp_f, ctx.free_heap_kb);
  }
  draw_sys_info_row(it, ctx, info_x, info_right, start_y, row_step, 7, "HW / RAM:", buf, ctx.col_slate);

  if (studio_only) {
    const UiFontView foot_font = (ctx.font_micro != nullptr) ? ctx.font_micro : ctx.font_small;
    ui::shadow_print(it, ctx.cx, kSysLayout.back_y - dp_px(24), foot_font, ctx.col_slate,
                     TextAlign::CENTER, "Settings managed in Studio");
  }

  draw_sys_back(it, ctx);
}

LATTER_NOINLINE void render_system_color_wheel_subpage(Rgb565Surface &it,
                                                       const UiFrameContext &ctx) {
  constexpr ui::ColorWheelGeom wheel_geom = ui::system_color_wheel_geom();
  ui::hsv_color_wheel(it, wheel_geom, color_wheel_hue_deg(), color_wheel_sat(),
                      ctx.col_bg, ctx.col_white, WidgetId::COLOR_WHEEL_RING);
  constexpr int save_h = action_pill_std_h(kUiScaleMilli);
  constexpr int save_y = kSysLayout.back_y - dp_px(26) - save_h / 2;
  constexpr int save_max_w =
      std::min(kSysLayout.max_content_w(), kSysLayout.band_safe_span(save_y, save_h, dp_px(18)));
  const int save_w = ui::action_pill_fit_w("Save Custom Color", ctx.font_small, save_max_w);
  ui::action_pill_centered(it, ctx.cx, save_w, save_y, save_h,
                           ctx.theme_primary, ui::chrome_card_bg_off(), "Save Custom Color",
                           ctx.col_white, ctx.font_small, WidgetId::COLOR_WHEEL_SAVE, kHitTap);
  draw_sys_back(it, ctx);
}

}  // namespace

void render_system_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();

  if (!frame_base_state().painted) {
    ui::render_non_art_backdrop(it, ctx);
  }

  const char *version_str = (ctx.fw_version != nullptr) ? ctx.fw_version : "0.0.0";
  switch (rs.nav.system_menu_mode) {
    case SystemMenuMode::DASHBOARD:
      render_system_dashboard_subpage(it, ctx, rs);
      break;
    case SystemMenuMode::DISPLAY:
      render_system_display_subpage(it, ctx, rs, prefs);
      break;
    case SystemMenuMode::INTERFACE:
      render_system_interface_subpage(it, ctx, rs, prefs);
      break;
    case SystemMenuMode::AUDIO:
      render_system_audio_subpage(it, ctx, rs, prefs);
      break;
    case SystemMenuMode::POWER:
      render_system_power_subpage(it, ctx, rs, prefs);
      break;
    case SystemMenuMode::PRESENCE:
      render_system_presence_subpage(it, ctx, rs, prefs);
      break;
    case SystemMenuMode::SYSTEM:
      render_system_actions_subpage(it, ctx, rs);
      break;
    case SystemMenuMode::CONFIRM_RESTART:
      render_system_confirm_restart_subpage(it, ctx);
      break;
    case SystemMenuMode::UPDATE:
      render_system_update_subpage(it, ctx, rs, version_str);
      break;
    case SystemMenuMode::CONFIRM_UPDATE:
      render_system_confirm_update_subpage(it, ctx);
      break;
    case SystemMenuMode::SYSTEM_INFO:
      render_system_info_subpage(it, ctx, rs, prefs, version_str);
      break;
    case SystemMenuMode::COLOR_WHEEL:
      render_system_color_wheel_subpage(it, ctx);
      break;
    default:
      break;
  }
}

namespace {

int resolve_paged_system_rows(int mode, const PersistedDevicePrefs &prefs,
                              const DeviceRuntimeState &rs, int &out_cur_pg) noexcept {
  if (mode == SystemMenuMode::POWER) {
    SysPowerRowId p_rows[6]{};
    out_cur_pg = rs.nav.power_menu_page;
    return collect_system_power_rows(p_rows);
  }
  if (mode == SystemMenuMode::INTERFACE) {
    SysInterfaceRowId i_rows[5]{};
    out_cur_pg = rs.nav.interface_menu_page;
    return collect_system_interface_rows(i_rows);
  }
  SysDisplayRowId d_rows[7]{};
  out_cur_pg = rs.nav.display_menu_page;
  return collect_system_display_rows(prefs, d_rows);
}

bool is_settings_locked(const DeviceRuntimeState &rs, const PersistedDevicePrefs &prefs) noexcept {
  const auto pol = prefs.settings_access_policy_enum();
  return (pol == SettingsAccessPolicy::StudioOnly) ||
         (pol == SettingsAccessPolicy::RequirePin && !rs.nav.settings_pin_unlocked);
}

bool redirect_if_settings_locked(DeviceRuntimeState &rs, const PersistedDevicePrefs &prefs,
                                 TouchGestureEngine &eng, uint32_t now_ms) {
  if (!is_settings_locked(rs, prefs) || rs.nav.system_menu_mode == SystemMenuMode::SYSTEM_INFO) {
    return false;
  }
  ui::pin_pad_scrub();
  rs.nav.system_menu_mode = SystemMenuMode::DASHBOARD;
  rs.nav.pending_settings_route = RouteId::NONE;
  rs.nav.pending_settings_origin = ShortcutOrigin::NONE;
  eng.navigate_home(now_ms);
  return true;
}

class SystemAppModule final : public IApp {
 public:
  bool uses_wallpaper_backdrop() const noexcept override { return true; }
  bool is_at_root(const DeviceRuntimeState &rs, const PersistedDevicePrefs &) const noexcept override {
    return rs.nav.system_menu_mode == SystemMenuMode::DASHBOARD;
  }
  bool shows_hhmm(int) const noexcept override { return true; }
  void on_exit(uint32_t) noexcept override {
    auto &rs = runtime_state();
    rs.nav.settings_pin_unlocked = false;
    rs.nav.pending_settings_route = RouteId::NONE;
    rs.nav.pending_settings_origin = ShortcutOrigin::NONE;
  }
  uint32_t state_rev(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const auto &prefs = ctx.prefs();
    const auto &tg_sys = touch_gesture();
    const bool sys_slider_drag =
        tg_sys.active && (tg_sys.axis_lock == GestureAxisLock::Slider) &&
        (rs.nav.system_menu_mode == SystemMenuMode::DISPLAY ||
         rs.nav.system_menu_mode == SystemMenuMode::AUDIO);
    Fnv1a32 h;
    h.add_bool(prefs.bedtime_active);
    h.add_bool(prefs.do_not_disturb);
    h.add_u32(prefs.nav_bar_overflow & 1U);
    h.add_i32(rs.nav.interface_menu_page + 1);
    h.add_u32(device_prefs_state().rev);
    if (!sys_slider_drag) {
      h.add_u32(prefs.prefs_seq);
    }
    if (rs.nav.system_menu_mode == SystemMenuMode::DISPLAY) {
      const auto &ac_sys = area_ctx_state();
      const auto bri = resolve_active_brightness_target(
          prefs, weather_state().sun_state, ctx.now.is_valid(),
          ctx.now.is_valid() ? ctx.now.hour : 12,
          ac_sys.area_ambient_pct, rs.nav.ambient_bri_override_pct);
      h.add_i32(ac_sys.area_ambient_pct + 2);
      if (!sys_slider_drag) {
        h.add_i32(rs.nav.ambient_bri_override_pct + 2);
        h.add_u32(bri.pct);
      }
      h.add_u32(static_cast<uint32_t>(bri.kind));
    } else if (rs.nav.system_menu_mode == SystemMenuMode::UPDATE ||
               rs.nav.system_menu_mode == SystemMenuMode::SYSTEM_INFO) {
      h.add_bytes(ctx.fw_latest_ver.sv());
      h.add_bytes(ctx.fw_release_summary.sv());
      h.add_i32(rs.nav.update_check_state + 1);
      if (rs.nav.system_menu_mode == SystemMenuMode::SYSTEM_INFO) {
        const int rssi_i = std::isnan(ctx.wifi_rssi) ? 0 : static_cast<int>(std::round(ctx.wifi_rssi));
        const int mv_c = std::isnan(rs.hw_batt_voltage) ? 0 : static_cast<int>(std::round(rs.hw_batt_voltage * 100.0f));
        const int imu_t = std::isnan(rs.hw_imu_temp) ? 0 : static_cast<int>(std::round(rs.hw_imu_temp * 10.0f));
        h.add_u32(static_cast<uint32_t>((ctx.free_heap_kb << 16) ^ (rssi_i & 0xFFFF)));
        h.add_u32(static_cast<uint32_t>((mv_c & 0xFFFF) ^ ((imu_t & 0xFFF) << 16) ^
                                        (static_cast<int>(ctx.ip_addr.size() & 0x0FU) << 28)));
        h.add_bool(rs.nav.wifi_ap_active);
        h.add_bytes(std::string_view(rs.nav.wifi_ap_ssid));
      }
    }
    return h.finish_non_zero();
  }
  void render(Rgb565Surface &it, const UiFrameContext &ctx) override {
    render_system_page(it, ctx);
  }
  bool on_swipe(const SwipeEvent &ev) override {
    auto &rs = runtime_state();
    const auto &prefs = persisted_prefs();
    if (ev.rt == nullptr || rs.nav.menu_scroll_active) return false;
    if (rs.nav.system_menu_mode == SystemMenuMode::DASHBOARD && ev.h_dir != 0) {
      const int total_pages = std::max(1, system_dashboard_page_count());
      rs.nav.system_dashboard_page = std::clamp(rs.nav.system_dashboard_page, 0, total_pages - 1);
      return touch_detail::step_anim_pager_swipe(
          GestureAxisLock::Horizontal, rs.nav.system_dashboard_page, 0, total_pages - 1,
          ev.h_dir, PageId::SYSTEM, ev.now_ms, *ev.rt);
    }
    if ((rs.nav.system_menu_mode == SystemMenuMode::DISPLAY ||
         rs.nav.system_menu_mode == SystemMenuMode::INTERFACE ||
         rs.nav.system_menu_mode == SystemMenuMode::POWER) &&
        ev.v_dir != 0 && ev.start_y < kSysLayout.chin_guard_y()) {
      constexpr int per_pg = std::clamp(kSysLayout.list_rows, 4, kMaxListSlots);
      int cur_pg = 1;
      const int total_rows = resolve_paged_system_rows(rs.nav.system_menu_mode, prefs, rs, cur_pg);
      const int max_pg = std::max(1, (total_rows + per_pg - 1) / per_pg);
      return touch_detail::step_anim_pager_swipe(
          GestureAxisLock::Vertical, cur_pg, 1, max_pg,
          ev.v_dir, PageId::SYSTEM, ev.now_ms, *ev.rt);
    }
    return false;
  }
  void touch_context_bits(const DeviceRuntimeState &rs, int &out_sub, int &out_drill) const noexcept override {
    out_sub = rs.nav.system_menu_mode;
    out_drill = 0;
  }
  bool live_sec_active(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    return rs.nav.system_menu_mode == SystemMenuMode::UPDATE &&
           rs.nav.update_check_state != static_cast<int>(UpdateCheckState::Idle);
  }
  HitOutcome on_touch_down(const HitEvent &ev) override {
    if (ev.engine == nullptr) return HitOutcome::Ignored;
    auto &rs = runtime_state();
    auto &prefs = persisted_prefs();
    const auto &rt = ev.engine->runtime();
    const uint16_t wid = ev.widget_id;
    const int mode = rs.nav.system_menu_mode;

    if (redirect_if_settings_locked(rs, prefs, *ev.engine, ev.now_ms)) {
      return HitOutcome::NoRedraw;
    }
    if (mode == SystemMenuMode::DISPLAY || mode == SystemMenuMode::INTERFACE ||
        mode == SystemMenuMode::AUDIO || mode == SystemMenuMode::POWER ||
        mode == SystemMenuMode::PRESENCE || mode == SystemMenuMode::SYSTEM) {
      if (wid != WidgetId::BACK_BUTTON) return HitOutcome::Ignored;
      if (!ev.allow()) return HitOutcome::NoRedraw;
      rs.nav.system_menu_mode = 0;
      rs.nav.menu_scroll_active = false;
      return ev.engine->return_from_shortcut_origin(ev.now_ms)
                 ? HitOutcome::NoRedraw
                 : HitOutcome::DirtyFull;
    }
    if (mode == SystemMenuMode::SYSTEM_INFO) {
      if (wid != WidgetId::BACK_BUTTON) return HitOutcome::Ignored;
      if (!ev.allow()) return HitOutcome::NoRedraw;
      if (is_settings_locked(rs, prefs)) {
        rs.nav.system_menu_mode = SystemMenuMode::DASHBOARD;
        if (!ev.engine->return_from_shortcut_origin(ev.now_ms)) {
          ev.engine->navigate_home(ev.now_ms);
        }
        return HitOutcome::NoRedraw;
      }
      if (ev.engine->return_from_shortcut_origin(ev.now_ms)) return HitOutcome::NoRedraw;
      rs.nav.system_menu_mode = SystemMenuMode::SYSTEM;
      return HitOutcome::DirtyFull;
    }
    if (mode == SystemMenuMode::UPDATE) {
      if (wid == WidgetId::BACK_BUTTON) {
        if (!ev.allow()) return HitOutcome::NoRedraw;
        rs.nav.update_check_state = 0;
        if (ev.engine->return_from_shortcut_origin(ev.now_ms)) return HitOutcome::NoRedraw;
        rs.nav.system_menu_mode = SystemMenuMode::SYSTEM;
        return HitOutcome::DirtyFull;
      }
      if (wid == WidgetId::SYS_PRIMARY_BTN) {
        if (!ev.allow()) return HitOutcome::NoRedraw;
        const bool has_update = is_newer_semver(
            rt.fw_latest_version, (rt.fw_version != nullptr) ? rt.fw_version : "0.0.0");
        if (has_update) {
          rs.nav.system_menu_mode = SystemMenuMode::CONFIRM_UPDATE;
          return HitOutcome::DirtyFull;
        }
        if (rs.nav.update_check_state == 0) {
          rs.nav.update_check_state = 1;
          rs.nav.update_check_timer = ev.now_ms;
          latter_runtime().device_power_op(latter_core::DevicePowerOp::CheckFwUpdate);
          return HitOutcome::Schedule;
        }
        return HitOutcome::NoRedraw;
      }
      return HitOutcome::Ignored;
    }
    if (mode == SystemMenuMode::COLOR_WHEEL) {
      if (wid == WidgetId::BACK_BUTTON) {
        if (!ev.allow()) return HitOutcome::NoRedraw;
        rs.nav.system_menu_mode = SystemMenuMode::DISPLAY;
        ui_bridge().apply_theme_preset(ev.now_ms);
        return HitOutcome::DirtyFull;
      }
      if (wid == WidgetId::COLOR_WHEEL_SAVE) {
        if (!ev.allow()) return HitOutcome::NoRedraw;
        uint32_t color_effects = 0;
        latter_core::record_local_custom_color_save(prefs.custom_theme_rgb, ev.now_ms, color_effects);
        ui_bridge().apply_theme_preset(ev.now_ms);
        rs.nav.system_menu_mode = SystemMenuMode::DISPLAY;
        return HitOutcome::DirtyFull;
      }
      if (wid == WidgetId::COLOR_WHEEL_RING) {
        float hue = 0.0f, sat = 1.0f;
        if (ui::hsv_wheel_pick(ev.tx, ev.ty, ui::system_color_wheel_geom(), hue, sat)) {
          touch_detail::apply_color_wheel_pick(prefs, rt, hue, sat);
          rt.schedule_disp();
          return HitOutcome::KeepGesture;
        }
      }
    }
    return HitOutcome::Ignored;
  }
  HitOutcome on_hit(const HitEvent &ev) override {
    if (ev.engine == nullptr) return HitOutcome::Ignored;
    auto &rs = runtime_state();
    const auto &prefs = persisted_prefs();
    const auto &rt = ev.engine->runtime();
    const uint16_t wid = ev.widget_id;
    const uint32_t now_rel = ev.now_ms;
    const int mode = rs.nav.system_menu_mode;

    if (redirect_if_settings_locked(rs, prefs, *ev.engine, now_rel)) {
      return HitOutcome::NoRedraw;
    }
    if (rs.nav.menu_scroll_active) return HitOutcome::Ignored;

    auto cycle_pref = [&](PrefKey pk, std::initializer_list<const char *> opts) -> std::string {
      std::string next_v = cycle_option(rt.select_opt(pk), opts);
      rt.set_select_opt(pk, next_v);
      return next_v;
    };
    auto cycle_pref_span = [&](PrefKey pk, std::span<const std::string_view> opts) {
      const int cur_i = find_pref_option_index(opts, rt.select_opt(pk));
      const size_t nxt_i = (cur_i >= 0) ? ((static_cast<size_t>(cur_i) + 1U) % opts.size()) : 0U;
      rt.set_select_opt(pk, opts[nxt_i]);
    };

    if (mode == SystemMenuMode::DASHBOARD) {
      const int total_pages = std::max(1, system_dashboard_page_count());
      const HitOutcome chev = touch_detail::handle_tile_grid_chevron_tap(
          ev, rs.nav.system_dashboard_page, total_pages, rs);
      if (chev != HitOutcome::Ignored) return chev;
      if (wid == WidgetId::TILE_GRID_CARD) {
        const auto route = static_cast<RouteId>(static_cast<uint8_t>(ev.param));
        rs.nav.system_menu_mode = touch_detail::settings_route_mode(route);
        rs.nav.display_menu_page = 1;
        rs.nav.interface_menu_page = 1;
        rs.nav.power_menu_page = 1;
        return HitOutcome::DirtyFull;
      }
      return HitOutcome::Ignored;
    }

    if (mode == SystemMenuMode::DISPLAY || mode == SystemMenuMode::INTERFACE ||
        mode == SystemMenuMode::POWER) {
      constexpr int per_pg = std::clamp(kSysLayout.list_rows, 4, kMaxListSlots);
      if (wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN) {
        int cur_pg = 1;
        const int total_rows = resolve_paged_system_rows(mode, prefs, rs, cur_pg);
        const int max_pg = std::max(1, (total_rows + per_pg - 1) / per_pg);
        const int target_pg = (wid == WidgetId::CHEVRON_DOWN)
                                  ? std::min(max_pg, cur_pg + 1)
                                  : std::max(1, cur_pg - 1);
        if (target_pg != cur_pg) {
          rs.nav.menu_scroll_active = true;
          rs.nav.menu_scroll_dir = (target_pg > cur_pg) ? 1 : -1;
          rs.nav.menu_scroll_target_page = target_pg;
          latter_runtime().menu_scroll_transition(now_rel);
        }
        return HitOutcome::NoRedraw;
      }
      if (mode == SystemMenuMode::POWER && wid == WidgetId::LIST_ROW) {
        const SysPowerRowSpec &row = sys_power_row_spec(static_cast<SysPowerRowId>(ev.param));
        cycle_pref_span(row.pk, row.opts);
        return HitOutcome::Schedule;
      }
      if (mode == SystemMenuMode::DISPLAY) {
        if (wid == WidgetId::SWATCH_BTN) {
          rs.nav.system_menu_mode = SystemMenuMode::COLOR_WHEEL;
          return HitOutcome::DirtyFull;
        }
        if (wid == WidgetId::SYS_BRI_SLIDER && ev.hit != nullptr) {
          (void)touch_detail::commit_active_brightness_pct(rs, prefs, rt, *ev.hit, ev.tx);
          return HitOutcome::Schedule;
        }
        if (wid == WidgetId::LIST_ROW) {
          switch (static_cast<SysDisplayRowId>(ev.param)) {
            case SysDisplayRowId::AUTO_BRIGHT:
              rs.nav.ambient_bri_override_pct = -1;
              (void)cycle_pref(PrefKey::AUTO_BRIGHTNESS_MODE,
                               {"disabled", "sun_synchronized", "time_schedule", "ambient_light"});
              rt.sync_display_brightness();
              return HitOutcome::Schedule;
            case SysDisplayRowId::BRIGHTNESS:
              return HitOutcome::Schedule;
            case SysDisplayRowId::COLOR:
              if (cycle_pref(PrefKey::ACCENT_COLOR,
                             {"steel_blue", "pink", "blue", "green", "custom"}) == "custom") {
                rs.nav.system_menu_mode = SystemMenuMode::COLOR_WHEEL;
                return HitOutcome::DirtyFull;
              }
              return HitOutcome::Schedule;
            case SysDisplayRowId::GLASS_STYLE:
              (void)cycle_pref(PrefKey::GLASS_STYLE, {"auto", "clear", "dark"});
              return HitOutcome::DirtyFull;
            case SysDisplayRowId::SAVER_MODE: {
#if LATTER_HAS_BATTERY
              (void)cycle_pref(PrefKey::SCREENSAVER_MODE, {"docked_only", "always", "never"});
#else
              const bool was_never = (rt.select_opt(PrefKey::SCREENSAVER_MODE) == "never");
              rt.set_select_opt(PrefKey::SCREENSAVER_MODE, was_never ? "always" : "never");
#endif
              SysDisplayRowId d_rows[7]{};
              const int new_rows = collect_system_display_rows(persisted_prefs(), d_rows);
              rs.nav.display_menu_page =
                  std::clamp(rs.nav.display_menu_page, 1, std::max(1, (new_rows + per_pg - 1) / per_pg));
              return HitOutcome::DirtyFull;
            }
            case SysDisplayRowId::SAVER_TIMEOUT:
              if (rt.select_opt(PrefKey::SCREENSAVER_MODE) != "never") {
                cycle_pref_span(PrefKey::SCREENSAVER_TIMEOUT, kPrefOptsScreensaverTimeout);
              }
              return HitOutcome::Schedule;
            case SysDisplayRowId::SAVER_STYLE:
              if (rt.select_opt(PrefKey::SCREENSAVER_MODE) != "never") {
                cycle_pref_span(PrefKey::SCREENSAVER_STYLE, kPrefOptsScreensaverStyle);
              }
              return HitOutcome::Schedule;
          }
        }
        return HitOutcome::Ignored;
      }
      if (mode == SystemMenuMode::INTERFACE && wid == WidgetId::LIST_ROW) {
        switch (static_cast<SysInterfaceRowId>(ev.param)) {
          case SysInterfaceRowId::FORMAT:
            rt.set_select_opt(PrefKey::TIME_FORMAT, prefs.is_24h() ? "12h" : "24h");
            return HitOutcome::Schedule;
          case SysInterfaceRowId::CLOCK_FACE:
            cycle_pref_span(PrefKey::CLOCK_FACE, kPrefOptsClockFace);
            return HitOutcome::Schedule;
          case SysInterfaceRowId::WEATHER_SKY:
            rt.sw_toggle(PrefKey::WEATHER_BACKGROUND);
            return HitOutcome::Schedule;
          case SysInterfaceRowId::MUSIC_AUTO_OPEN:
            (void)cycle_pref(PrefKey::MUSIC_AUTO_OPEN, {"now_playing", "lyrics", "off"});
            return HitOutcome::Schedule;
          case SysInterfaceRowId::NAV_BAR_OVERFLOW:
            (void)cycle_pref(PrefKey::NAV_BAR_OVERFLOW, {"scrollable", "more_menu"});
            return HitOutcome::DirtyFull;
        }
      }
      return HitOutcome::Ignored;
    }

    if (mode == SystemMenuMode::AUDIO) {
      if (wid == WidgetId::SYS_ALERT_VOL_SLIDER && ev.hit != nullptr) {
        const int raw = static_cast<int>(std::lround(ev.hit->norm_x(ev.tx) * 80.0f));
        const int nxt_a = std::clamp(20 + ((raw + 2) / 5) * 5, 20, 100);
        rt.set_num_val(PrefKey::ALERT_VOLUME, static_cast<float>(nxt_a), /*force_emit=*/true);
        return HitOutcome::Schedule;
      }
      if (wid == WidgetId::LIST_ROW) {
        switch (static_cast<SysAudioRowId>(ev.param)) {
          case SysAudioRowId::WAKE_MODE:
            (void)cycle_pref(PrefKey::WAKE_WORD_MODE, {"docked_only", "always_on", "disabled"});
            break;
          case SysAudioRowId::WAKE_WORD:
            if (rt.select_opt(PrefKey::WAKE_WORD_MODE) != "disabled") {
              latter_runtime().va_op(latter_core::VaRuntimeOp::CyclePrimaryWakeWord);
            }
            break;
          case SysAudioRowId::ALERT_VOL:
            break;
          case SysAudioRowId::WAKE_SCREEN:
            rt.sw_toggle(PrefKey::WAKE_SCREEN_ON_ASSIST);
            break;
        }
        return HitOutcome::Schedule;
      }
      return HitOutcome::Ignored;
    }

    if (mode == SystemMenuMode::PRESENCE && wid == WidgetId::LIST_ROW) {
      const int slot = (ev.slot_idx >= 0) ? static_cast<int>(ev.slot_idx) : static_cast<int>(ev.param);
      if (slot == 0) {
        rt.sw_toggle(PrefKey::BLE_BEACON_ENABLED);
      } else if (slot == 1 && rt.sw_state(PrefKey::BLE_BEACON_ENABLED)) {
#if LATTER_HAS_BATTERY
        const size_t next_i = (static_cast<size_t>(prefs.ble_beacon_mode) + 1U) % kPrefOptsBleBeaconMode.size();
        rt.set_select_opt(PrefKey::BLE_BEACON_MODE, kPrefOptsBleBeaconMode[next_i]);
#endif
      }
      return HitOutcome::Schedule;
    }

    if (mode == SystemMenuMode::SYSTEM) {
      if (wid == WidgetId::SYS_SECONDARY_BTN) {
        rs.nav.system_menu_mode = SystemMenuMode::CONFIRM_RESTART;
        return HitOutcome::DirtyFull;
      }
      if (wid == WidgetId::LIST_ROW) {
        const int slot = (ev.slot_idx >= 0) ? static_cast<int>(ev.slot_idx) : static_cast<int>(ev.param);
        if (slot == 0) {
          rs.nav.system_menu_mode = SystemMenuMode::SYSTEM_INFO;
          return HitOutcome::DirtyFull;
        }
        if (slot == 1) {
          rs.nav.system_menu_mode = SystemMenuMode::UPDATE;
          rs.nav.update_check_state = 0;
          return HitOutcome::DirtyFull;
        }
      }
      return HitOutcome::Ignored;
    }

    if (mode == SystemMenuMode::CONFIRM_RESTART || mode == SystemMenuMode::CONFIRM_UPDATE) {
      if (wid == WidgetId::CONFIRM_CANCEL) {
        rs.nav.system_menu_mode = (mode == SystemMenuMode::CONFIRM_RESTART)
                                      ? SystemMenuMode::SYSTEM
                                      : SystemMenuMode::UPDATE;
        return HitOutcome::DirtyFull;
      }
      if (wid == WidgetId::CONFIRM_ACCEPT) {
        latter_runtime().device_power_op(
            (mode == SystemMenuMode::CONFIRM_RESTART)
                ? latter_core::DevicePowerOp::Restart
                : latter_core::DevicePowerOp::TriggerFwUpdate);
        return HitOutcome::NoRedraw;
      }
    }
    return HitOutcome::Ignored;
  }
};

}  // namespace

IApp &system_app_module() noexcept {
  static SystemAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
