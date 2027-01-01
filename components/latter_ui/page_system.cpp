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

namespace latter_ui {
using namespace latter_core;

namespace {

void draw_system_tile_icon(Rgb565Surface &it, int ix, int iy, int ir,
                           UiColor col, bool shadow, void *user_ctx) {
  const auto route = static_cast<RouteId>(static_cast<uint8_t>(reinterpret_cast<uintptr_t>(user_ctx)));
  ui::draw_route_icon(it, route, ix, iy, ir, col, shadow);
}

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
                                SysDisplayRowId out[6]) noexcept {
  int n = 0;
  out[n++] = SysDisplayRowId::AUTO_BRIGHT;
  out[n++] = SysDisplayRowId::BRIGHTNESS;
  out[n++] = SysDisplayRowId::COLOR;
  out[n++] = SysDisplayRowId::GLASS_STYLE;
  out[n++] = SysDisplayRowId::SAVER_MODE;
  if (prefs.screensaver_mode != static_cast<uint8_t>(ScreensaverMode::Never)) {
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

void render_system_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &ac = area_ctx_state();

  if (!frame_base_state().painted) {
    ui::render_non_art_backdrop(it, ctx);
  }

  const int cx = ctx.cx;
  const uint32_t now_ms = ctx.now_ms;
  const char *version_str = (ctx.fw_version != nullptr) ? ctx.fw_version : "0.0.0";
  const int system_menu_mode = rs.nav.system_menu_mode;
  const int system_dashboard_page = rs.nav.system_dashboard_page;
  const int power_menu_page = rs.nav.power_menu_page;
  const int display_menu_page = rs.nav.display_menu_page;
  const int interface_menu_page = rs.nav.interface_menu_page;
  const bool menu_scroll_active = rs.nav.menu_scroll_active;
  const int menu_scroll_target_page = rs.nav.menu_scroll_target_page;

  const UiFontView font_small = ctx.font_small;
  const UiColor theme_primary = ctx.theme_primary;
  const UiColor col_silver = ctx.col_silver;
  const UiColor col_bg = ctx.col_bg;
  const UiColor col_white = ctx.col_white;
  const UiColor col_slate = ctx.col_slate;
  const UiColor col_gold = ctx.col_gold;
  const UiColor col_red = ctx.col_red;

  const UiColor card_bg_on = kChromeGlassTint;
  const UiColor card_brd_on = kChromeCardBrdOn;

  const auto &ly = layout();
  const int row_w = ly.list_card_w;
  const int row_h = ly.list_h;
  const int per_pg = std::clamp(ly.list_rows, 4, kMaxListSlots);

  auto draw_back = [&]() {
    render_back_button(it, cx, font_small, ly.back_y, "< Back");
  };

  auto draw_cycle_card_y = [&](int y_mid, const char *label, bool enabled = true,
                               uint16_t wid = WidgetId::NONE,
                               uint8_t flags = kHitTap,
                               int16_t param = 0) {
    ui::setting_cycle_row(it, cx, y_mid, row_w, row_h, label, enabled,
                          font_small, col_white, col_slate, col_silver,
                          menu_scroll_active ? WidgetId::NONE : wid, flags, param);
  };

  auto draw_slider_card_y = [&](int y_mid, const char *label, int pct, int min_pct, int max_pct,
                                bool enabled, uint16_t wid = WidgetId::NONE, int16_t param = 0) {
    ui::slider_card_row(it, cx, y_mid, row_w, row_h, label, pct, min_pct, max_pct, enabled,
                        theme_primary, card_brd_on, font_small,
                        enabled ? col_white : col_slate,
                        menu_scroll_active ? WidgetId::NONE : wid, param);
  };

  auto draw_toggle_card_y = [&](int y_mid, const char *label, bool is_on, int row_slot = -1, int item_param = -1) {
    const uint16_t wid = (!menu_scroll_active && row_slot >= 0 && row_slot < kMaxListSlots)
                             ? static_cast<uint16_t>(WidgetId::SYS_TOGGLE_ROW + row_slot)
                             : WidgetId::NONE;
    const int16_t p = static_cast<int16_t>((item_param >= 0) ? item_param : row_slot);
    ui::toggle_card_row(it, cx, y_mid, row_w, row_h, label, is_on, font_small,
                        theme_primary, col_white, col_slate, wid, p);
  };

  auto draw_action_card_y = [&](int y_mid, const char *label, UiColor brd_c,
                                UiColor txt_c, UiColor bg_c,
                                uint16_t wid = WidgetId::NONE,
                                int16_t param = 0) {
    ui::list_row(it, cx, y_mid, row_w, row_h, label != nullptr ? label : "", nullptr,
                 bg_c, brd_c, txt_c, col_slate, font_small,
                 menu_scroll_active ? WidgetId::NONE : wid, kHitTap, param);
  };

  auto draw_right_chevrons = [&](bool show_up, bool show_down) {
    render_vertical_page_pips(it, show_up, show_down, col_bg, col_silver);
  };

  const int row0_y = ly.list_row_y(0);
  const int row_s = ly.list_stride;
  const int row_last_y = ly.list_row_y(per_pg - 1);
  const int mask_top_h = std::max(ly.hdr_y + dp_px(18), row0_y - row_h / 2 - dp_px(4));
  const int mask_btm_y = std::min(ly.back_y - dp_px(16), row_last_y + row_h / 2 + dp_px(4));
  const int min_vis_y = mask_top_h - row_h / 2;
  const int max_vis_y = mask_btm_y + row_h / 2;

  auto compute_scroll_offset = [&](int cur_page, int step_rows) -> int {
    const int step_shift = step_rows * row_s;
    const int from_off = std::max(0, cur_page - 1) * step_shift;
    if (menu_scroll_active) {
      const int to_off = std::max(0, menu_scroll_target_page - 1) * step_shift;
      const int delta = to_off - from_off;
      const int shift = menu_scroll_shift(std::abs(delta), now_ms);
      return (delta >= 0) ? (from_off + shift) : (from_off - shift);
    }
    const int bounce_y = edge_bounce().offset_px(
        PageId::SYSTEM, GestureAxisLock::Vertical, now_ms, LATTER_PANEL_PPI);
    return from_off - bounce_y;
  };

  char buf[64];

  if (system_menu_mode == SystemMenuMode::DASHBOARD) {
    const int cols = effective_tile_grid_cols();
    const int rows = effective_tile_grid_rows();
    const int per_page = std::max(1, cols * rows);
    SysDashboardTileSpec tiles[kMaxSystemDashboardItems]{};
    const int tile_cnt = collect_system_dashboard_tiles(tiles);
    const int total_pages = std::max(1, (tile_cnt + per_page - 1) / per_page);
    const int cur_pg = std::clamp(system_dashboard_page, 0, total_pages - 1);
    if (rs.nav.system_dashboard_page != cur_pg) {
      rs.nav.system_dashboard_page = cur_pg;
    }

    ui::TileGridEntry entries[kMaxSystemDashboardItems]{};
    for (int i = 0; i < tile_cnt; ++i) {
      const int pg = i / per_page;
      const int local = i % per_page;
      ui::TileGridEntry e{};
      e.label = tiles[i].label;
      e.active = false;
      e.disabled = false;
      e.state = -1;
      e.inverted_badge = false;
      e.has_accent = false;
      e.accent_c = theme_primary;
      e.text_c = col_white;
      e.draw_icon_fn = draw_system_tile_icon;
      e.icon_ctx = reinterpret_cast<void *>(static_cast<uintptr_t>(static_cast<uint8_t>(tiles[i].route)));
      e.widget_param = static_cast<int16_t>(static_cast<uint8_t>(tiles[i].route));
      e.col_span = 1U;
      e.row_span = 1U;
      e.col = static_cast<int8_t>(local % cols);
      e.row = static_cast<int8_t>(local / cols);
      e.visual_page = static_cast<int8_t>(pg);
      entries[i] = e;
    }

    ui::TileGridPageSpec spec{};
    spec.page_id = PageId::SYSTEM;
    spec.card_widget_base = WidgetId::SYSTEM_CARD_BASE;
    spec.cur_page = cur_pg;
    spec.total_pages = total_pages;
    spec.page_title_upper = "SETTINGS";
    spec.entries = entries;
    spec.entry_count = tile_cnt;
    ui::render_tile_grid_page(it, ctx, spec);

  } else if (system_menu_mode == SystemMenuMode::DISPLAY) {
    SysDisplayRowId d_rows[6]{};
    const int row_cnt = collect_system_display_rows(prefs, d_rows);
    const int total_pages = std::max(1, (row_cnt + per_pg - 1) / per_pg);
    const int clamped_pg = std::clamp(display_menu_page, 1, total_pages);
    rs.nav.display_menu_page = clamped_pg;
    const int current_offset = compute_scroll_offset(clamped_pg, per_pg);

    const auto bri = resolve_active_brightness_target(
        prefs, weather_state().sun_state, ctx.now.is_valid(),
        ctx.now.is_valid() ? ctx.now.hour : 12,
        ac.area_ambient_pct, rs.nav.ambient_bri_override_pct);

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
        const int row_slot = (!menu_scroll_active && i >= page_base && i < page_base + per_pg) ? (i - page_base) : -1;
        const uint16_t cycle_wid = (row_slot >= 0)
                                       ? static_cast<uint16_t>(WidgetId::SYS_TOGGLE_ROW + row_slot)
                                       : WidgetId::NONE;
        const SysDisplayRowId rid = d_rows[i];
        const int16_t rparam = static_cast<int16_t>(rid);
        switch (rid) {
          case SysDisplayRowId::AUTO_BRIGHT: {
            const std::string_view ab_opt(pref_auto_brightness_mode_cstr(prefs));
            const char *ab_s = (ab_opt == "sun_synchronized") ? "Sun"
                               : ((ab_opt == "time_schedule") ? "Sched"
                               : ((ab_opt == "ambient_light") ? "Ambient" : "Off"));
            std::snprintf(buf, sizeof(buf), "Auto Bright: %s", ab_s);
            draw_cycle_card_y(y, buf, true, cycle_wid, kHitTap, rparam);
            break;
          }
          case SysDisplayRowId::BRIGHTNESS: {
            if (bri.kind == ActiveBrightnessTargetKind::BEDTIME) {
              std::snprintf(buf, sizeof(buf), "Bedtime Bri: %d%%", static_cast<int>(bri.pct));
            } else {
              std::snprintf(buf, sizeof(buf), "Brightness: %d%%", static_cast<int>(bri.pct));
            }
            const uint16_t sl_wid = (row_slot >= 0) ? WidgetId::SYS_BRI_SLIDER : WidgetId::NONE;
            draw_slider_card_y(y, buf, static_cast<int>(bri.pct), 1, 100, true, sl_wid,
                               static_cast<int16_t>(bri.kind));
            break;
          }
          case SysDisplayRowId::COLOR: {
            std::snprintf(buf, sizeof(buf), "Color: %s",
                          pref_option_label_cstr(PrefKey::ACCENT_COLOR, pref_accent_color_cstr(prefs)));
            draw_cycle_card_y(y, buf, true, cycle_wid, kHitTap, rparam);
            const int swatch_x = ly.sys_color_swatch_x();
            const int sw_r = dp_px(9);
            fast_filled_circle(it, swatch_x, y, sw_r, theme_primary);
            fast_circle(it, swatch_x, y, sw_r, col_white);
            if (!menu_scroll_active && row_slot >= 0) {
              frame_hits().add_circle(swatch_x, y, sw_r + dp_px(8),
                                      static_cast<uint16_t>(WidgetId::COLOR_SWATCH_BASE + 0),
                                      kHitTap, 0);
            }
            break;
          }
          case SysDisplayRowId::GLASS_STYLE: {
            const char *glass_lbl = pref_option_label_cstr(PrefKey::GLASS_STYLE, pref_glass_style_cstr(prefs));
            std::snprintf(buf, sizeof(buf), "Glass Style: %s", glass_lbl);
            draw_cycle_card_y(y, buf, true, cycle_wid, kHitTap, rparam);
            break;
          }
          case SysDisplayRowId::SAVER_MODE: {
            const std::string_view sm_opt(pref_screensaver_mode_cstr(prefs));
            const char *short_m = (sm_opt == "docked_only")
                                      ? "Docked"
                                      : pref_option_label_cstr(PrefKey::SCREENSAVER_MODE,
                                                               pref_screensaver_mode_cstr(prefs));
            std::snprintf(buf, sizeof(buf), "Saver: %s", short_m);
            draw_cycle_card_y(y, buf, true, cycle_wid, kHitTap, rparam);
            break;
          }
          case SysDisplayRowId::SAVER_STYLE: {
            const char *ss_cstr = effective_screensaver_style_cstr(prefs, rs, now_ms);
            const std::string_view ss_opt(ss_cstr);
            const char *short_s = pref_option_label_cstr(PrefKey::SCREENSAVER_STYLE, ss_cstr);
            if (ss_opt == "clock_face") short_s = "Clock";
            else if (ss_opt == "photo_frame") short_s = "Photo";
            else if (ss_opt == "camera_view") short_s = "Camera";
            else if (ss_opt == "digital_rain") short_s = "Matrix";
            else if (ss_opt == "bioluminescent_reef") short_s = "Reef";
            else if (ss_opt == "orbital_orrery") short_s = "Orrery";
            else if (ss_opt == "prism_silk") short_s = "Silk";
            else if (ss_opt == "rain_on_glass") short_s = "Glass";
            std::snprintf(buf, sizeof(buf), "Saver Style: %s", short_s);
            draw_cycle_card_y(y, buf, true, cycle_wid, kHitTap, rparam);
            break;
          }
        }
      }
      if (menu_scroll_active) set_clip_y_band(prev_clip_y0, prev_clip_y1);
    }

    render_page_header(it, cx, "DISPLAY", font_small);
    draw_back();
    if (total_pages > 1) {
      const int active_page = menu_scroll_active ? std::clamp(menu_scroll_target_page, 1, total_pages) : clamped_pg;
      draw_right_chevrons(active_page > 1, active_page < total_pages);
    }

  } else if (system_menu_mode == SystemMenuMode::INTERFACE) {
    SysInterfaceRowId i_rows[5]{};
    const int row_cnt = collect_system_interface_rows(i_rows);
    const int total_pages = std::max(1, (row_cnt + per_pg - 1) / per_pg);
    const int clamped_pg = std::clamp(interface_menu_page, 1, total_pages);
    rs.nav.interface_menu_page = clamped_pg;
    const int current_offset = compute_scroll_offset(clamped_pg, per_pg);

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
        const int row_slot = (!menu_scroll_active && i >= page_base && i < page_base + per_pg) ? (i - page_base) : -1;
        const uint16_t cycle_wid = (row_slot >= 0)
                                       ? static_cast<uint16_t>(WidgetId::SYS_TOGGLE_ROW + row_slot)
                                       : WidgetId::NONE;
        const SysInterfaceRowId rid = i_rows[i];
        const int16_t rparam = static_cast<int16_t>(rid);
        switch (rid) {
          case SysInterfaceRowId::FORMAT:
            std::snprintf(buf, sizeof(buf), "Format: %s", prefs.is_24h() ? "24-Hour" : "12-Hour");
            draw_cycle_card_y(y, buf, true, cycle_wid, kHitTap, rparam);
            break;
          case SysInterfaceRowId::CLOCK_FACE: {
            const char *face_lbl = "Minimal";
            if (ctx.clock_face_style_opt == "split_flap") face_lbl = "Flap";
            else if (ctx.clock_face_style_opt == "hybrid_ring") face_lbl = "Hybrid";
            else if (ctx.clock_face_style_opt == "chronograph") face_lbl = "Chrono";
            else if (ctx.clock_face_style_opt == "poster_stack") face_lbl = "Poster";
            else if (ctx.clock_face_style_opt == "nixie_tube") face_lbl = "Nixie";
            else if (ctx.clock_face_style_opt == "word_clock") face_lbl = "Words";
            else if (ctx.clock_face_style_opt == "live_weather") face_lbl = "Weather";
            std::snprintf(buf, sizeof(buf), "Clock Face: %s", face_lbl);
            draw_cycle_card_y(y, buf, true, cycle_wid, kHitTap, rparam);
            break;
          }
          case SysInterfaceRowId::WEATHER_SKY:
            draw_toggle_card_y(y, "Weather Sky", ctx.home_weather_bg, row_slot, static_cast<int>(rid));
            break;
          case SysInterfaceRowId::MUSIC_AUTO_OPEN:
            std::snprintf(buf, sizeof(buf), "Music Auto-Open: %s",
                          pref_option_label_cstr(PrefKey::MUSIC_AUTO_OPEN, pref_music_auto_open_cstr(prefs)));
            draw_cycle_card_y(y, buf, true, cycle_wid, kHitTap, rparam);
            break;
          case SysInterfaceRowId::NAV_BAR_OVERFLOW: {
            const bool is_more = (prefs.nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
            std::snprintf(buf, sizeof(buf), "Menu Bar: %s", is_more ? "More" : "Scroll");
            draw_cycle_card_y(y, buf, true, cycle_wid, kHitTap, rparam);
            break;
          }
        }
      }
      if (menu_scroll_active) set_clip_y_band(prev_clip_y0, prev_clip_y1);
    }

    render_page_header(it, cx, "INTERFACE", font_small);
    draw_back();
    if (total_pages > 1) {
      const int active_page = menu_scroll_active ? std::clamp(menu_scroll_target_page, 1, total_pages) : clamped_pg;
      draw_right_chevrons(active_page > 1, active_page < total_pages);
    }

  } else if (system_menu_mode == SystemMenuMode::AUDIO) {
    render_page_header(it, cx, "AUDIO", font_small);
    SysAudioRowId a_rows[4]{};
    const int row_cnt = collect_system_audio_rows(a_rows);
    const char *ww_mode_cstr = pref_wake_word_mode_cstr(prefs);
    const bool ww_en = (std::string_view(ww_mode_cstr) != "disabled");
    for (int i = 0; i < row_cnt; ++i) {
      const int y = ly.list_row_y(i);
      const SysAudioRowId rid = a_rows[i];
      const int16_t rparam = static_cast<int16_t>(rid);
      const uint16_t wid = static_cast<uint16_t>(WidgetId::SYS_TOGGLE_ROW + i);
      switch (rid) {
        case SysAudioRowId::WAKE_MODE:
          std::snprintf(buf, sizeof(buf), "Wake Mode: %s",
                        pref_option_label_cstr(PrefKey::WAKE_WORD_MODE, ww_mode_cstr));
          draw_cycle_card_y(y, buf, true, wid, kHitTap, rparam);
          break;
        case SysAudioRowId::WAKE_WORD:
          std::snprintf(buf, sizeof(buf), "Wake Word: %s", ctx.primary_wake_word.c_str());
          draw_cycle_card_y(y, buf, ww_en, ww_en ? wid : WidgetId::NONE, kHitTap, rparam);
          break;
        case SysAudioRowId::ALERT_VOL: {
          const int av = std::clamp<int>(prefs.alert_volume, 20, 100);
          std::snprintf(buf, sizeof(buf), "Alert Vol: %d%%", av);
          draw_slider_card_y(y, buf, av, 20, 100, true, WidgetId::SYS_ALERT_VOL_SLIDER, 0);
          break;
        }
        case SysAudioRowId::WAKE_SCREEN:
          draw_toggle_card_y(y, "Wake Screen", prefs.wake_screen_on_assist, i, rparam);
          break;
      }
    }
    draw_back();

  } else if (system_menu_mode == SystemMenuMode::POWER) {
    SysPowerRowId p_rows[6]{};
    const int row_cnt = collect_system_power_rows(p_rows);
    const int total_pages = std::max(1, (row_cnt + per_pg - 1) / per_pg);
    const int clamped_pg = std::clamp(power_menu_page, 1, total_pages);
    rs.nav.power_menu_page = clamped_pg;
    const int current_offset = compute_scroll_offset(clamped_pg, per_pg);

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
        const int row_slot = (!menu_scroll_active && i >= page_base && i < page_base + per_pg) ? (i - page_base) : -1;
        const uint16_t wid = (row_slot >= 0)
                                 ? static_cast<uint16_t>(WidgetId::SYS_TOGGLE_ROW + row_slot)
                                 : WidgetId::NONE;
        const SysPowerRowId rid = p_rows[i];
        const int16_t rparam = static_cast<int16_t>(rid);
        switch (rid) {
          case SysPowerRowId::PICKUP_WAKE:
            std::snprintf(buf, sizeof(buf), "Pickup Wake: %s",
                          pref_option_label_cstr(PrefKey::PICKUP_TO_WAKE, pref_pickup_to_wake_cstr(prefs)));
            break;
          case SysPowerRowId::TAP_WAKE:
            std::snprintf(buf, sizeof(buf), "Tap Wake: %s",
                          pref_option_label_cstr(PrefKey::TAP_TO_WAKE, pref_tap_to_wake_cstr(prefs)));
            break;
          case SysPowerRowId::BATTERY_TIMEOUT:
            std::snprintf(buf, sizeof(buf), "Battery Timeout: %s",
                          pref_option_label_cstr(PrefKey::BATTERY_SCREEN_TIMEOUT,
                                                 pref_battery_screen_timeout_cstr(prefs)));
            break;
          case SysPowerRowId::DOCKED_TIMEOUT: {
            const char *dt_lbl = pref_option_label_cstr(PrefKey::DOCKED_IDLE_TIMEOUT,
                                                        pref_docked_idle_timeout_cstr(prefs));
#if LATTER_IS_STATIONARY
            std::snprintf(buf, sizeof(buf), "Idle Timeout: %s", dt_lbl);
#else
            std::snprintf(buf, sizeof(buf), "Docked Timeout: %s", dt_lbl);
#endif
            break;
          }
          case SysPowerRowId::HIBERNATE:
            std::snprintf(buf, sizeof(buf), "Hibernate: %s",
                          pref_option_label_cstr(PrefKey::BATTERY_HIBERNATE_TIMEOUT,
                                                 pref_battery_hibernate_timeout_cstr(prefs)));
            break;
          case SysPowerRowId::BEDTIME_SCREEN: {
            const char *short_bt =
                (std::string_view(pref_bedtime_display_cstr(prefs)) == "ambient_clock") ? "Clock" : "Off";
            std::snprintf(buf, sizeof(buf), "Bedtime Screen: %s", short_bt);
            break;
          }
        }
        draw_cycle_card_y(y, buf, true, wid, kHitTap, rparam);
      }
      if (menu_scroll_active) set_clip_y_band(prev_clip_y0, prev_clip_y1);
    }

    render_page_header(it, cx, "POWER", font_small);
    draw_back();
    if (total_pages > 1) {
      const int active_page = menu_scroll_active ? std::clamp(menu_scroll_target_page, 1, total_pages) : clamped_pg;
      draw_right_chevrons(active_page > 1, active_page < total_pages);
    }

  } else if (system_menu_mode == SystemMenuMode::PRESENCE) {
    render_page_header(it, cx, "PRESENCE", font_small);
    draw_toggle_card_y(ly.list_row_y(0), "BLE Tracking", ctx.ble_active, 0, 0);
#if LATTER_HAS_BATTERY
    std::snprintf(buf, sizeof(buf), "Beacon Mode: %s",
                  pref_option_label_cstr(PrefKey::BLE_BEACON_MODE, pref_ble_beacon_mode_cstr(prefs)));
    draw_cycle_card_y(ly.list_row_y(1), buf, ctx.ble_active,
                      ctx.ble_active ? static_cast<uint16_t>(WidgetId::SYS_TOGGLE_ROW + 1) : WidgetId::NONE,
                      kHitTap, 1);
#endif
    draw_back();

  } else if (system_menu_mode == SystemMenuMode::SYSTEM) {
    render_page_header(it, cx, "SYSTEM", font_small);
    draw_action_card_y(ly.list_row_y(0), "Device Info >", card_brd_on, col_white, card_bg_on,
                       static_cast<uint16_t>(WidgetId::SYS_TOGGLE_ROW + 0), 0);
    draw_action_card_y(ly.list_row_y(1), "Software Update >", card_brd_on, col_white, card_bg_on,
                       static_cast<uint16_t>(WidgetId::SYS_TOGGLE_ROW + 1), 1);
    draw_action_card_y(ly.list_row_y(2), "Restart Device", col_red, col_white, card_bg_on,
                       WidgetId::SYS_SECONDARY_BTN, 2);
    draw_back();

  } else if (system_menu_mode == SystemMenuMode::CONFIRM_RESTART) {
    ui::confirm_modal(it, cx, "RESTART DEVICE?", "Reboot firmware now", "",
                      "Cancel", "Restart", col_red, ui::chrome_danger_bg(),
                      font_small, font_small, col_white, col_slate);

  } else if (system_menu_mode == SystemMenuMode::UPDATE) {
    render_page_header(it, cx, "UPDATE", font_small);
    const ContentBand band = ly.content_band(false, false, true);
    const int cta_h = action_pill_std_h(kUiScaleMilli);
    const int line_h = std::max(dp_px(20), kAutoFonts.small);
    const VStackItem items[4] = {
        {line_h, 0, -1},
        {line_h, dp_px(kGapTightDp), dp_px(4)},
        {line_h, dp_px(kGapRelatedDp), dp_px(4)},
        {cta_h, dp_px(kGapActionDp), dp_px(kGapRelatedDp)},
    };
    const VStackLayout vs = solve_vstack(band.top, band.bot, items, 4, true, kVStackOpticalTopPct);
    const int y_inst = vs.cy[0];
    const int y_avail = vs.cy[1];
    const int y_summ = vs.cy[2];
    const int y_cta = vs.cy[3];
    std::snprintf(buf, sizeof(buf), "Installed: v%s", version_str);
    ui::shadow_print(it, cx, y_inst, font_small, col_slate, TextAlign::CENTER, buf);

    const bool has_update = is_newer_semver(ctx.fw_latest_ver.sv(), version_str);

    const int max_cta_w = std::min({ly.max_content_w(), row_w, ly.band_safe_span(y_cta, cta_h, dp_px(18))});
    if (has_update) {
      if (ctx.fw_latest_ver.empty()) {
        std::snprintf(buf, sizeof(buf), "Update available");
      } else {
        std::snprintf(buf, sizeof(buf), "Available: v%s", ctx.fw_latest_ver.c_str());
      }
      ui::shadow_print(it, cx, y_avail, font_small, col_silver, TextAlign::CENTER, buf);
      std::string summ = ctx.fw_release_summary.str();
      if (summ.empty() || summ == "unavailable" || summ == "unknown") {
        summ = "Firmware update ready.";
      }
      summ = fit_text_to_width_font(summ, std::min(ly.max_content_w(), ly.safe_span(y_summ, dp_px(20))), font_small);
      ui::shadow_print(it, cx, y_summ, font_small, col_white, TextAlign::CENTER, summ.c_str());
      const int cta_w = ui::action_pill_fit_w("Update Now", font_small, max_cta_w);
      ui::action_pill_centered(it, cx, cta_w, y_cta, cta_h,
                               theme_primary, ui::chrome_card_bg_off(), "Update Now", col_white,
                               font_small, WidgetId::SYS_PRIMARY_BTN, kHitTap);
    } else {
      std::snprintf(buf, sizeof(buf), "Latest: v%s", version_str);
      ui::shadow_print(it, cx, y_avail, font_small, col_silver, TextAlign::CENTER, buf);
      if (rs.nav.update_check_state == 1) {
        ui::shadow_print(it, cx, y_summ, font_small, col_silver, TextAlign::CENTER,
                         "Checking Home Assistant...");
        const int cta_w = ui::action_pill_fit_w("Checking...", font_small, max_cta_w);
        ui::action_pill_centered(it, cx, cta_w, y_cta, cta_h,
                                 theme_primary, ui::chrome_card_bg_off(), "Checking...", col_white,
                                 font_small, WidgetId::SYS_PRIMARY_BTN, kHitTap);
      } else if (rs.nav.update_check_state == 2) {
        ui::shadow_print(it, cx, y_summ, font_small, col_slate, TextAlign::CENTER,
                         "No updates available");
        const int cta_w = ui::action_pill_fit_w("Up to date", font_small, max_cta_w);
        ui::action_pill_centered(it, cx, cta_w, y_cta, cta_h,
                                 card_brd_on, ui::chrome_card_bg_off(), "Up to date", col_white,
                                 font_small, WidgetId::SYS_PRIMARY_BTN, kHitTap);
      } else {
        ui::shadow_print(it, cx, y_summ, font_small, col_slate, TextAlign::CENTER,
                         "Firmware is up to date");
        const int cta_w = ui::action_pill_fit_w("Check for Updates", font_small, max_cta_w);
        ui::action_pill_centered(it, cx, cta_w, y_cta, cta_h,
                                 theme_primary, ui::chrome_card_bg_off(), "Check for Updates", col_white,
                                 font_small, WidgetId::SYS_PRIMARY_BTN, kHitTap);
      }
    }
    draw_back();

  } else if (system_menu_mode == SystemMenuMode::CONFIRM_UPDATE) {
    ui::confirm_modal(it, cx, "INSTALL UPDATE?", "Download & flash firmware", "Keep device powered on",
                      "Cancel", "Install", theme_primary, ui::chrome_card_bg_off(),
                      font_small, font_small, col_white, col_silver);

  } else if (system_menu_mode == SystemMenuMode::SYSTEM_INFO) {
    // D-048 / D-070: Passive read-only telemetry renders cleanly on canvas with shadow (ZERO passive glass card!).
    render_page_header(it, cx, "DEVICE INFO", font_small);
    const bool studio_only = (prefs.settings_access_policy_enum() == SettingsAccessPolicy::StudioOnly);
    const int info_x = ly.sys_info_x();
    const int info_right = SCREEN_W - info_x;
    const int info_top = ly.hdr_y + dp_px(32);
    const int info_bot = ly.back_y - dp_px(studio_only ? 46 : 30);
    const int row_step = safe_clamp((info_bot - info_top) / 8, dp_px(20), dp_px(34));
    const int start_y = info_top + std::max(0, (info_bot - info_top - row_step * 8) / 2);
    auto print_info_row = [&](int row_idx, const char *lbl, const char *val, UiColor val_col) {
      const int ey = start_y + row_idx * row_step;
      const int row_safe_right = std::min(info_right, cx + ly.safe_span(ey + row_step / 2, dp_px(14)) / 2);
      int w_lbl = 0, x_off = 0, base = 0, th = 0;
      font_small->measure(lbl, &w_lbl, &x_off, &base, &th);
      const int val_x = info_x + w_lbl + dp_px(8);
      const int max_val_w = std::max(dp_px(60), row_safe_right - val_x);
      const std::string fit_val = fit_text_to_width_font(val != nullptr ? val : "", max_val_w, font_small);
      ui::shadow_print(it, info_x, ey, font_small, col_white, TextAlign::TOP_LEFT, lbl);
      ui::shadow_print(it, val_x, ey, font_small, val_col, TextAlign::TOP_LEFT, fit_val.c_str());
    };

    const bool has_update = is_newer_semver(ctx.fw_latest_ver.sv(), version_str);
    if (has_update) {
      std::snprintf(buf, sizeof(buf), "v%s (Update: v%s)", version_str, ctx.fw_latest_ver.c_str());
      print_info_row(0, "Version:", buf, col_gold);
    } else {
      std::snprintf(buf, sizeof(buf), "v%s (Up to date)", version_str);
      print_info_row(0, "Version:", buf, col_slate);
    }

    const uint32_t up_sec = now_ms / 1000U;
    const uint32_t up_d = up_sec / 86400U;
    const uint32_t up_h = (up_sec % 86400U) / 3600U;
    const uint32_t up_m = (up_sec % 3600U) / 60U;
    std::snprintf(buf, sizeof(buf), "%lud %02luh %02lum",
                  static_cast<unsigned long>(up_d),
                  static_cast<unsigned long>(up_h),
                  static_cast<unsigned long>(up_m));
    print_info_row(1, "Uptime:", buf, col_slate);

    if (!latter_site_id().empty() && latter_site_id() != "primary") {
      std::snprintf(buf, sizeof(buf), "Site: %s", latter_site_id().c_str());
      print_info_row(2, "Latter:", buf, col_silver);
    } else {
      print_info_row(2, "Home Assistant:", ctx.now.is_valid() ? "Connected" : "Syncing...", col_slate);
    }

    if (std::isnan(ctx.wifi_rssi)) {
      std::snprintf(buf, sizeof(buf), "%s dBm  •  BLE: %s", kUnknownGlyph, ctx.ble_active ? "Active" : "Off");
    } else {
      std::snprintf(buf, sizeof(buf), "%.0f dBm  •  BLE: %s", ctx.wifi_rssi, ctx.ble_active ? "Active" : "Off");
    }
    print_info_row(3, "Wi-Fi:", buf, col_slate);

    print_info_row(4, "IP:", ctx.ip_addr.empty() ? "Connecting..." : ctx.ip_addr.c_str(), col_slate);

    std::string area_str = latter_area_label().empty() ? std::string(kUnknownGlyph) : latter_area_label();
    if (!latter_ble_proxy().empty()) {
      area_str += " (" + latter_ble_proxy() + ")";
    }
    print_info_row(5, "Area:", area_str.c_str(), col_slate);

#if LATTER_HAS_BATTERY
    if (std::isnan(rs.hw_batt_level) || std::isnan(rs.hw_batt_voltage)) {
      std::snprintf(buf, sizeof(buf), "%s", kUnknownGlyph);
    } else {
      std::snprintf(buf, sizeof(buf), "%.0f%% (%.2fV)%s",
                    rs.hw_batt_level, rs.hw_batt_voltage, rs.hw_batt_charging ? " • Chg" : "");
    }
    print_info_row(6, "Battery:", buf, col_slate);
#else
    print_info_row(6, "Power:", "Plugged in", col_slate);
#endif

    if (std::isnan(rs.hw_imu_temp)) {
      std::snprintf(buf, sizeof(buf), "%s • %dKB", kUnknownGlyph, ctx.free_heap_kb);
    } else {
      const float temp_c = rs.hw_imu_temp;
      const float temp_f = temp_c * 1.8f + 32.0f;
      std::snprintf(buf, sizeof(buf), "%.1fC (%.1fF) • %dKB", temp_c, temp_f, ctx.free_heap_kb);
    }
    print_info_row(7, "HW / RAM:", buf, col_slate);

    if (studio_only) {
      const UiFontView foot_font = (ctx.font_micro != nullptr) ? ctx.font_micro : font_small;
      ui::shadow_print(it, cx, ly.back_y - dp_px(24), foot_font, col_slate, TextAlign::CENTER,
                       "Settings managed in Studio");
    }

    draw_back();

  } else if (system_menu_mode == SystemMenuMode::COLOR_WHEEL) {
    ui::hsv_color_wheel(it, ui::system_color_wheel_geom(), color_wheel_hue_deg(), color_wheel_sat(),
                        col_bg, col_white, WidgetId::COLOR_WHEEL_RING);
    const int save_h = action_pill_std_h(kUiScaleMilli);
    const int save_y = ly.back_y - dp_px(26) - save_h / 2;
    const int save_max_w = std::min(ly.max_content_w(), ly.band_safe_span(save_y, save_h, dp_px(18)));
    const int save_w = ui::action_pill_fit_w("Save Custom Color", font_small, save_max_w);
    ui::action_pill_centered(it, cx, save_w, save_y, save_h,
                             theme_primary, ui::chrome_card_bg_off(), "Save Custom Color", col_white, font_small,
                             WidgetId::COLOR_WHEEL_SAVE, kHitTap);
    draw_back();
  }
}

namespace {

class SystemAppModule final : public IApp {
 public:
  int id() const noexcept override { return PageId::SYSTEM; }
  const char *route() const noexcept override { return "app:settings"; }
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
    const auto &ly = layout();
    if (ev.rt == nullptr) return false;
    if (!rs.nav.menu_scroll_active &&
        rs.nav.system_menu_mode == SystemMenuMode::DASHBOARD && ev.h_dir != 0) {
      const int total_pages = std::max(1, system_dashboard_page_count());
      rs.nav.system_dashboard_page = std::clamp(rs.nav.system_dashboard_page, 0, total_pages - 1);
      return touch_detail::step_anim_h_pager_swipe(
          rs.nav.system_dashboard_page, 0, total_pages - 1, ev.h_dir, PageId::SYSTEM, ev.now_ms, *ev.rt);
    }
    if (!rs.nav.menu_scroll_active &&
        (rs.nav.system_menu_mode == SystemMenuMode::DISPLAY ||
         rs.nav.system_menu_mode == SystemMenuMode::INTERFACE ||
         rs.nav.system_menu_mode == SystemMenuMode::POWER) &&
        ev.v_dir != 0 && ev.start_y < ly.chin_guard_y()) {
      const int per_pg = std::clamp(ly.list_rows, 4, kMaxListSlots);
      int total_rows = 0;
      if (rs.nav.system_menu_mode == SystemMenuMode::POWER) {
        SysPowerRowId p_rows[6]{};
        total_rows = collect_system_power_rows(p_rows);
      } else if (rs.nav.system_menu_mode == SystemMenuMode::INTERFACE) {
        SysInterfaceRowId i_rows[5]{};
        total_rows = collect_system_interface_rows(i_rows);
      } else {
        SysDisplayRowId d_rows[6]{};
        total_rows = collect_system_display_rows(prefs, d_rows);
      }
      const int cur_pg = (rs.nav.system_menu_mode == SystemMenuMode::POWER)
                             ? rs.nav.power_menu_page
                             : ((rs.nav.system_menu_mode == SystemMenuMode::INTERFACE)
                                    ? rs.nav.interface_menu_page
                                    : rs.nav.display_menu_page);
      const int max_pg = std::max(1, (total_rows + per_pg - 1) / per_pg);
      return touch_detail::step_anim_v_pager_swipe(
          cur_pg, 1, max_pg, ev.v_dir, PageId::SYSTEM, ev.now_ms, *ev.rt);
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
  bool on_touch_down(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    auto &prefs = persisted_prefs();
    const auto &rt = ev.engine->runtime();
    auto &gest = touch_gesture();
    const uint16_t wid = ev.widget_id;
    const uint32_t tkey = make_tap_target_key(PageId::SYSTEM, wid, ev.param);

    auto back_to_sys_root = [&]() {
      rs.nav.system_menu_mode = 0;
      rs.nav.menu_scroll_active = false;
      if (ev.engine->return_from_shortcut_origin(ev.now_ms)) return;
      mark_dirty_full();
      rt.schedule_disp();
    };

    const int mode = rs.nav.system_menu_mode;
    const auto pol = prefs.settings_access_policy_enum();
    const bool locked_settings =
        (pol == SettingsAccessPolicy::StudioOnly) ||
        (pol == SettingsAccessPolicy::RequirePin && !rs.nav.settings_pin_unlocked);
    if (locked_settings && mode != SystemMenuMode::SYSTEM_INFO) {
      ui::pin_pad_scrub();
      rs.nav.system_menu_mode = SystemMenuMode::DASHBOARD;
      rs.nav.pending_settings_route = RouteId::NONE;
      rs.nav.pending_settings_origin = ShortcutOrigin::NONE;
      ev.engine->navigate_home(ev.now_ms);
      return true;
    }
    if (mode == SystemMenuMode::DISPLAY || mode == SystemMenuMode::INTERFACE ||
        mode == SystemMenuMode::AUDIO || mode == SystemMenuMode::POWER ||
        mode == SystemMenuMode::PRESENCE || mode == SystemMenuMode::SYSTEM) {
      if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        back_to_sys_root();
      }
      return true;
    }
    if (mode == SystemMenuMode::SYSTEM_INFO) {
      if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        if (locked_settings) {
          rs.nav.system_menu_mode = SystemMenuMode::DASHBOARD;
          if (!ev.engine->return_from_shortcut_origin(ev.now_ms)) {
            ev.engine->navigate_home(ev.now_ms);
          }
          return true;
        }
        if (ev.engine->return_from_shortcut_origin(ev.now_ms)) return true;
        rs.nav.system_menu_mode = SystemMenuMode::SYSTEM;
        mark_dirty_full();
        rt.schedule_disp();
      }
      return true;
    }
    if (mode == SystemMenuMode::CONFIRM_RESTART || mode == SystemMenuMode::CONFIRM_UPDATE) {
      return true;
    }
    if (mode == SystemMenuMode::UPDATE) {
      if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rs.nav.update_check_state = 0;
        if (ev.engine->return_from_shortcut_origin(ev.now_ms)) return true;
        rs.nav.system_menu_mode = SystemMenuMode::SYSTEM;
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
      if (wid == WidgetId::SYS_PRIMARY_BTN && touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const bool has_update = is_newer_semver(
            rt.fw_latest_version, (rt.fw_version != nullptr) ? rt.fw_version : "0.0.0");
        if (has_update) {
          rs.nav.system_menu_mode = SystemMenuMode::CONFIRM_UPDATE;
          mark_dirty_full();
          rt.schedule_disp();
        } else if (rs.nav.update_check_state == 0) {
          rs.nav.update_check_state = 1;
          rs.nav.update_check_timer = ev.now_ms;
          latter_runtime().check_firmware_update();
          rt.schedule_disp();
        }
      }
      return true;
    }
    if (mode == SystemMenuMode::COLOR_WHEEL) {
      if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rs.nav.system_menu_mode = SystemMenuMode::DISPLAY;
        ui_bridge().apply_theme_preset(ev.now_ms);
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
      if (wid == WidgetId::COLOR_WHEEL_SAVE && touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        uint32_t color_effects = 0;
        latter_core::record_local_custom_color_save(prefs.custom_theme_rgb, ev.now_ms, color_effects);
        ui_bridge().apply_theme_preset(ev.now_ms);
        rs.nav.system_menu_mode = SystemMenuMode::DISPLAY;
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
      if (wid == WidgetId::COLOR_WHEEL_RING) {
        float hue = 0.0f, sat = 1.0f;
        if (ui::hsv_wheel_pick(ev.tx, ev.ty, ui::system_color_wheel_geom(), hue, sat)) {
          gest.axis_lock = GestureAxisLock::Slider;
          gest.tap_cancelled = true;
          color_wheel_hue_deg() = hue;
          color_wheel_sat() = sat;
          const UiColor c = hsv_to_rgb(hue / 360.0f, sat, 1.0f);
          prefs.custom_theme_rgb = (static_cast<uint32_t>(c.r) << 16) |
                                   (static_cast<uint32_t>(c.g) << 8) |
                                   static_cast<uint32_t>(c.b);
          if (rt.theme_primary != nullptr) {
            apply_custom_rgb_slot(prefs.custom_theme_rgb, rt.theme_primary);
          }
          rt.schedule_disp();
        }
      }
      return true;
    }
    return true;
  }
  bool on_hit(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &prefs = persisted_prefs();
    const auto &rt = ev.engine->runtime();
    const uint16_t wid = ev.widget_id;
    const uint32_t now_rel = ev.now_ms;
    const uint32_t tkey = make_tap_target_key(PageId::SYSTEM, wid, ev.param);

    const int mode = rs.nav.system_menu_mode;
    const auto pol = prefs.settings_access_policy_enum();
    const bool locked_settings =
        (pol == SettingsAccessPolicy::StudioOnly) ||
        (pol == SettingsAccessPolicy::RequirePin && !rs.nav.settings_pin_unlocked);
    if (locked_settings && mode != SystemMenuMode::SYSTEM_INFO) {
      ui::pin_pad_scrub();
      rs.nav.system_menu_mode = SystemMenuMode::DASHBOARD;
      rs.nav.pending_settings_route = RouteId::NONE;
      rs.nav.pending_settings_origin = ShortcutOrigin::NONE;
      ev.engine->navigate_home(now_rel);
      return true;
    }
    if (!rs.nav.menu_scroll_active && mode == SystemMenuMode::DASHBOARD) {
      const int total_pages = std::max(1, system_dashboard_page_count());
      if (touch_detail::handle_tile_grid_chevron_tap(
              wid, ev.hit, now_rel, PageId::SYSTEM,
              rs.nav.system_dashboard_page, total_pages, rs, rt)) {
        return true;
      }
      if (wid >= WidgetId::SYSTEM_CARD_BASE && wid < WidgetId::SYSTEM_CARD_BASE + 16 &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const auto route = static_cast<RouteId>(static_cast<uint8_t>(ev.param));
        switch (route) {
          case RouteId::SETTINGS_DISPLAY:
            rs.nav.system_menu_mode = SystemMenuMode::DISPLAY;
            rs.nav.display_menu_page = 1;
            break;
          case RouteId::SETTINGS_INTERFACE:
            rs.nav.system_menu_mode = SystemMenuMode::INTERFACE;
            rs.nav.interface_menu_page = 1;
            break;
          case RouteId::SETTINGS_AUDIO:
            rs.nav.system_menu_mode = SystemMenuMode::AUDIO;
            break;
          case RouteId::SETTINGS_POWER:
            rs.nav.system_menu_mode = SystemMenuMode::POWER;
            rs.nav.power_menu_page = 1;
            break;
          case RouteId::SETTINGS_PRESENCE:
            rs.nav.system_menu_mode = SystemMenuMode::PRESENCE;
            break;
          case RouteId::SETTINGS_SYSTEM:
            rs.nav.system_menu_mode = SystemMenuMode::SYSTEM;
            break;
          default:
            break;
        }
        mark_dirty_full();
        rt.schedule_disp();
      }
    } else if (!rs.nav.menu_scroll_active &&
               (mode == SystemMenuMode::DISPLAY || mode == SystemMenuMode::INTERFACE ||
                mode == SystemMenuMode::POWER)) {
      const int per_pg = std::clamp(layout().list_rows, 4, kMaxListSlots);
      const int cur_pg = (mode == SystemMenuMode::POWER)
                             ? rs.nav.power_menu_page
                             : ((mode == SystemMenuMode::INTERFACE) ? rs.nav.interface_menu_page
                                                                    : rs.nav.display_menu_page);
      if ((wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN) &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        int total_rows = 0;
        if (mode == SystemMenuMode::POWER) {
          SysPowerRowId p_rows[6]{};
          total_rows = collect_system_power_rows(p_rows);
        } else if (mode == SystemMenuMode::INTERFACE) {
          SysInterfaceRowId i_rows[5]{};
          total_rows = collect_system_interface_rows(i_rows);
        } else {
          SysDisplayRowId d_rows[6]{};
          total_rows = collect_system_display_rows(prefs, d_rows);
        }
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
      } else if (mode == SystemMenuMode::POWER &&
                 wid >= WidgetId::SYS_TOGGLE_ROW && wid < WidgetId::SYS_TOGGLE_ROW + kMaxListSlots &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const auto row_id = static_cast<SysPowerRowId>(ev.param);
        switch (row_id) {
          case SysPowerRowId::PICKUP_WAKE:
#if LATTER_HAS_IMU
            rt.set_select_opt(PrefKey::PICKUP_TO_WAKE,
                              cycle_option(rt.select_opt(PrefKey::PICKUP_TO_WAKE),
                                           {"always_on", "docked_only", "disabled"}));
#endif
            break;
          case SysPowerRowId::TAP_WAKE:
            rt.set_select_opt(PrefKey::TAP_TO_WAKE,
                              cycle_option(rt.select_opt(PrefKey::TAP_TO_WAKE),
                                           {"single_tap", "double_tap", "docked_only", "disabled"}));
            break;
          case SysPowerRowId::BATTERY_TIMEOUT:
#if LATTER_HAS_BATTERY
            rt.set_select_opt(PrefKey::BATTERY_SCREEN_TIMEOUT,
                              cycle_option(rt.select_opt(PrefKey::BATTERY_SCREEN_TIMEOUT),
                                           {"10s", "15s", "30s", "1_min", "2_min", "never"}));
#endif
            break;
          case SysPowerRowId::DOCKED_TIMEOUT:
            rt.set_select_opt(PrefKey::DOCKED_IDLE_TIMEOUT,
                              cycle_option(rt.select_opt(PrefKey::DOCKED_IDLE_TIMEOUT),
                                           {"10s", "15s", "30s", "1_min", "2_min", "5_min", "never"}));
            break;
          case SysPowerRowId::HIBERNATE:
#if LATTER_HAS_BATTERY
            rt.set_select_opt(PrefKey::BATTERY_HIBERNATE_TIMEOUT,
                              cycle_option(rt.select_opt(PrefKey::BATTERY_HIBERNATE_TIMEOUT),
                                           {"5_min", "10_min", "15_min", "30_min", "disabled"}));
#endif
            break;
          case SysPowerRowId::BEDTIME_SCREEN:
            rt.set_select_opt(PrefKey::BEDTIME_DISPLAY,
                              cycle_option(rt.select_opt(PrefKey::BEDTIME_DISPLAY),
                                           {"screen_off", "ambient_clock"}));
            break;
        }
        rt.schedule_disp();
      } else if (mode == SystemMenuMode::DISPLAY && touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        if (wid >= WidgetId::COLOR_SWATCH_BASE && wid < WidgetId::COLOR_SWATCH_BASE + 10) {
          rs.nav.system_menu_mode = SystemMenuMode::COLOR_WHEEL;
          mark_dirty_full();
          rt.schedule_disp();
        } else if (wid == WidgetId::SYS_BRI_SLIDER && ev.hit != nullptr) {
          const auto bri = resolve_active_brightness_target(
              prefs, weather_state().sun_state, rt.time_valid,
              rt.time_valid ? rt.time_hour : 12,
              area_ctx_state().area_ambient_pct, rs.nav.ambient_bri_override_pct);
          const int next_pct = std::clamp(
              1 + static_cast<int>(std::lround(ev.hit->norm_x(ev.tx) * 99.0f)), 1, 100);
          if (bri.kind == ActiveBrightnessTargetKind::AMBIENT ||
              bri.kind == ActiveBrightnessTargetKind::AMBIENT_OVERRIDE) {
            rs.nav.ambient_bri_override_pct = static_cast<int8_t>(next_pct);
          } else {
            const PrefKey pk = touch_detail::brightness_pref_key_for_kind(bri.kind);
            rt.set_num_val(pk, static_cast<float>(next_pct), /*force_emit=*/true);
          }
          rt.sync_display_brightness();
          rt.schedule_disp();
        } else if (wid >= WidgetId::SYS_TOGGLE_ROW && wid < WidgetId::SYS_TOGGLE_ROW + kMaxListSlots) {
          const auto row_id = static_cast<SysDisplayRowId>(ev.param);
          switch (row_id) {
            case SysDisplayRowId::AUTO_BRIGHT: {
              const std::string next_m = cycle_option(
                  rt.select_opt(PrefKey::AUTO_BRIGHTNESS_MODE),
                  {"disabled", "sun_synchronized", "time_schedule", "ambient_light"});
              rs.nav.ambient_bri_override_pct = -1;
              rt.set_select_opt(PrefKey::AUTO_BRIGHTNESS_MODE, next_m);
              rt.sync_display_brightness();
              break;
            }
            case SysDisplayRowId::BRIGHTNESS:
              break;
            case SysDisplayRowId::COLOR: {
              const std::string next_pal = cycle_option(
                  rt.select_opt(PrefKey::ACCENT_COLOR),
                  {"steel_blue", "pink", "blue", "green", "custom"});
              rt.set_select_opt(PrefKey::ACCENT_COLOR, next_pal);
              if (next_pal == "custom") {
                rs.nav.system_menu_mode = SystemMenuMode::COLOR_WHEEL;
                mark_dirty_full();
              }
              break;
            }
            case SysDisplayRowId::GLASS_STYLE: {
              const std::string next_gs = cycle_option(
                  rt.select_opt(PrefKey::GLASS_STYLE),
                  {"auto", "clear", "dark"});
              rt.set_select_opt(PrefKey::GLASS_STYLE, next_gs);
              mark_dirty_full();
              break;
            }
            case SysDisplayRowId::SAVER_MODE: {
              rt.set_select_opt(PrefKey::SCREENSAVER_MODE,
                                cycle_option(rt.select_opt(PrefKey::SCREENSAVER_MODE),
                                             {"docked_only", "always", "never"}));
              SysDisplayRowId d_rows[6]{};
              const int new_rows = collect_system_display_rows(persisted_prefs(), d_rows);
              const int new_max_pg = std::max(1, (new_rows + per_pg - 1) / per_pg);
              rs.nav.display_menu_page = std::clamp(rs.nav.display_menu_page, 1, new_max_pg);
              mark_dirty_full();
              break;
            }
            case SysDisplayRowId::SAVER_STYLE:
              if (rt.select_opt(PrefKey::SCREENSAVER_MODE) != "never") {
                const int cur_i = find_pref_option_index(
                    std::span<const std::string_view>{kPrefOptsScreensaverStyle},
                    rt.select_opt(PrefKey::SCREENSAVER_STYLE));
                const size_t nxt_i = (cur_i >= 0)
                                         ? ((static_cast<size_t>(cur_i) + 1U) % kPrefOptsScreensaverStyle.size())
                                         : 0U;
                rt.set_select_opt(PrefKey::SCREENSAVER_STYLE,
                                  std::string(kPrefOptsScreensaverStyle[nxt_i]));
              }
              break;
          }
          rt.schedule_disp();
        }
      } else if (mode == SystemMenuMode::INTERFACE &&
                 wid >= WidgetId::SYS_TOGGLE_ROW && wid < WidgetId::SYS_TOGGLE_ROW + kMaxListSlots &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const auto row_id = static_cast<SysInterfaceRowId>(ev.param);
        switch (row_id) {
          case SysInterfaceRowId::FORMAT:
            rt.set_select_opt(PrefKey::TIME_FORMAT, prefs.is_24h() ? "12h" : "24h");
            break;
          case SysInterfaceRowId::CLOCK_FACE: {
            const int cur_i = find_pref_option_index(
                std::span<const std::string_view>{kPrefOptsClockFace},
                rt.select_opt(PrefKey::CLOCK_FACE));
            const size_t nxt_i = (cur_i >= 0)
                                     ? ((static_cast<size_t>(cur_i) + 1U) % kPrefOptsClockFace.size())
                                     : 0U;
            rt.set_select_opt(PrefKey::CLOCK_FACE, std::string(kPrefOptsClockFace[nxt_i]));
            break;
          }
          case SysInterfaceRowId::WEATHER_SKY:
            rt.sw_toggle(PrefKey::WEATHER_BACKGROUND);
            break;
          case SysInterfaceRowId::MUSIC_AUTO_OPEN:
            rt.set_select_opt(PrefKey::MUSIC_AUTO_OPEN,
                              cycle_option(rt.select_opt(PrefKey::MUSIC_AUTO_OPEN),
                                           {"now_playing", "lyrics", "off"}));
            break;
          case SysInterfaceRowId::NAV_BAR_OVERFLOW:
            rt.set_select_opt(PrefKey::NAV_BAR_OVERFLOW,
                              cycle_option(rt.select_opt(PrefKey::NAV_BAR_OVERFLOW),
                                           {"scrollable", "more_menu"}));
            mark_dirty_full();
            break;
        }
        rt.schedule_disp();
      }
    } else if (!rs.nav.menu_scroll_active && mode == SystemMenuMode::AUDIO) {
      if (wid == WidgetId::SYS_ALERT_VOL_SLIDER && ev.hit != nullptr &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        const int raw = static_cast<int>(std::lround(ev.hit->norm_x(ev.tx) * 80.0f));
        const int nxt_a = std::clamp(20 + ((raw + 2) / 5) * 5, 20, 100);
        rt.set_num_val(PrefKey::ALERT_VOLUME, static_cast<float>(nxt_a), /*force_emit=*/true);
        rt.schedule_disp();
      } else if (wid >= WidgetId::SYS_TOGGLE_ROW && wid < WidgetId::SYS_TOGGLE_ROW + kMaxListSlots &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const auto row_id = static_cast<SysAudioRowId>(ev.param);
        switch (row_id) {
          case SysAudioRowId::WAKE_MODE:
            rt.set_select_opt(PrefKey::WAKE_WORD_MODE,
                              cycle_option(rt.select_opt(PrefKey::WAKE_WORD_MODE),
                                           {"docked_only", "always_on", "disabled"}));
            break;
          case SysAudioRowId::WAKE_WORD:
            if (rt.select_opt(PrefKey::WAKE_WORD_MODE) != "disabled") {
              latter_runtime().cycle_primary_wake_word();
            }
            break;
          case SysAudioRowId::ALERT_VOL:
            break;
          case SysAudioRowId::WAKE_SCREEN:
            rt.sw_toggle(PrefKey::WAKE_SCREEN_ON_ASSIST);
            break;
        }
        rt.schedule_disp();
      }
    } else if (!rs.nav.menu_scroll_active && mode == SystemMenuMode::PRESENCE &&
               wid >= WidgetId::SYS_TOGGLE_ROW && wid < WidgetId::SYS_TOGGLE_ROW + kMaxListSlots &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      const int slot = static_cast<int>(ev.param);
      if (slot == 0) {
        rt.sw_toggle(PrefKey::BLE_BEACON_ENABLED);
      } else if (slot == 1 && rt.sw_state(PrefKey::BLE_BEACON_ENABLED)) {
#if LATTER_HAS_BATTERY
        const size_t next_i = (static_cast<size_t>(prefs.ble_beacon_mode) + 1U) % kPrefOptsBleBeaconMode.size();
        rt.set_select_opt(PrefKey::BLE_BEACON_MODE, kPrefOptsBleBeaconMode[next_i]);
#endif
      }
      rt.schedule_disp();
    } else if (!rs.nav.menu_scroll_active && mode == SystemMenuMode::SYSTEM) {
      if (wid == WidgetId::SYS_SECONDARY_BTN &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rs.nav.system_menu_mode = SystemMenuMode::CONFIRM_RESTART;
        mark_dirty_full();
        rt.schedule_disp();
      } else if (wid >= WidgetId::SYS_TOGGLE_ROW && wid < WidgetId::SYS_TOGGLE_ROW + kMaxListSlots &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int slot = static_cast<int>(ev.param);
        if (slot == 0) {
          rs.nav.system_menu_mode = SystemMenuMode::SYSTEM_INFO;
          mark_dirty_full();
          rt.schedule_disp();
        } else if (slot == 1) {
          rs.nav.system_menu_mode = SystemMenuMode::UPDATE;
          rs.nav.update_check_state = 0;
          mark_dirty_full();
          rt.schedule_disp();
        }
      }
    } else if (!rs.nav.menu_scroll_active &&
               (mode == SystemMenuMode::CONFIRM_RESTART || mode == SystemMenuMode::CONFIRM_UPDATE)) {
      if (wid == WidgetId::CONFIRM_CANCEL && touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rs.nav.system_menu_mode = (mode == SystemMenuMode::CONFIRM_RESTART)
                                      ? SystemMenuMode::SYSTEM
                                      : SystemMenuMode::UPDATE;
        mark_dirty_full();
        rt.schedule_disp();
      } else if (wid == WidgetId::CONFIRM_ACCEPT && touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        if (mode == SystemMenuMode::CONFIRM_RESTART) {
          latter_runtime().restart_device();
        } else {
          latter_runtime().trigger_firmware_update();
        }
      }
    }
    return true;
  }
};

}  // namespace

IApp &system_app_module() noexcept {
  static SystemAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
