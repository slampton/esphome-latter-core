#include "test_harness.h"
#include "../../include/ui_control_grid.h"
#include "../../components/latter_ui/weather_sky_internal.h"

namespace latter_test {
namespace {

void test_additive_cold_boot_sky_and_celestial_d085() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Consistent Sun & Moon visibility across weather conditions (both hidden under overcast/rain/snow/storm)
  LATTER_CHECK(weather_condition_shows_celestial("sunny", false));
  LATTER_CHECK(weather_condition_shows_celestial("partlycloudy", false));
  LATTER_CHECK(weather_condition_shows_celestial("windy", false));
  LATTER_CHECK(weather_condition_shows_celestial("fog", false));
  LATTER_CHECK(!weather_condition_shows_celestial("cloudy", false));
  LATTER_CHECK(!weather_condition_shows_celestial("overcast", false));
  LATTER_CHECK(!weather_condition_shows_celestial("rainy", false));
  LATTER_CHECK(!weather_condition_shows_celestial("pouring", false));
  LATTER_CHECK(!weather_condition_shows_celestial("snowy", false));
  LATTER_CHECK(!weather_condition_shows_celestial("lightning-rainy", false));
  LATTER_CHECK(!weather_condition_shows_celestial("neutral", false));

  LATTER_CHECK(weather_condition_shows_celestial("clear-night", true));
  LATTER_CHECK(weather_condition_shows_celestial("partlycloudy", true));
  LATTER_CHECK(weather_condition_shows_celestial("windy", true));
  LATTER_CHECK(weather_condition_shows_celestial("fog", true));
  LATTER_CHECK(!weather_condition_shows_celestial("cloudy", true));
  LATTER_CHECK(!weather_condition_shows_celestial("overcast", true));
  LATTER_CHECK(!weather_condition_shows_celestial("rainy", true));
  LATTER_CHECK(!weather_condition_shows_celestial("pouring", true));
  LATTER_CHECK(!weather_condition_shows_celestial("snowy", true));
  LATTER_CHECK(!weather_condition_shows_celestial("lightning-rainy", true));
  LATTER_CHECK(!weather_condition_shows_celestial("neutral", true));

  // 2. Pure-gradient pre-sync Home sky (no wisps, no stars, no Sun/Moon, no weather text/hitboxes)
  {
    HostSurfaceFixture fix{};
    populate_rich_host_state(fix.ctx);
    auto &rs = runtime_state();
    auto &prefs = persisted_prefs();
    auto &ws = weather_state();
    auto &ac = area_ctx_state();
    prefs.weather_background = true;
    prefs.home_sun = true;
    prefs.home_moon = true;
    prefs.home_show_weather = true;
    prefs.wake_greeting = true;
    fix.ctx.home_weather_bg = true;
    fix.ctx.home_sun_arc = true;
    fix.ctx.home_moon_phase = true;
    fix.ctx.home_wake_greeting = true;
    timer_slots()[0].running = false;
    sync_multi_timer_state();
    media_state() = MediaState{};
    ws = WeatherState{};
    ac.wallpaper_url.clear();
    rs.nav.gui_page = PageId::HOME;
    rs.nav.home_subpage = 0;

    // 2a. Non-RTC cold boot (!now.is_valid()): solid black backdrop (never flashes daytime blue at midnight)
    //     and wake_greeting_pending stays armed during the 15 s boot grace window.
    auto make_wall_time = [](uint16_t yr, uint8_t mo, uint8_t dom, uint8_t hr, uint8_t min, int64_t ts) {
      UiWallTime wt{};
      wt.year = yr;
      wt.month = mo;
      wt.day_of_month = dom;
      wt.day_of_week = 3;
      wt.day_of_year = 328;
      wt.hour = hr;
      wt.minute = min;
      wt.second = 0;
      wt.timestamp = ts;
      return wt;
    };
    dismiss_wake_greeting();
    rs.nav.wake_greeting_pending = true;
    fix.ctx.now = UiWallTime{};
    fix.ctx.now_ms = 2000U;
    fix.fill(0x1234U);
    frame_base_begin();
    frame_hits().clear();
    render_home_page(fix.surf, fix.ctx);
    LATTER_CHECK(!backdrop_active());
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_QUICK_BTN) == nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_WEATHER_HERO) == nullptr);
    LATTER_CHECK(rs.nav.wake_greeting_pending);

    // 2b. RTC / synced daytime cold boot (hour = 12, ws empty): pure day blue gradient, no celestial/weather hitboxes,
    //     and wake greeting latches once (surviving live weather push without mutating mid-display).
    fix.ctx.now = make_wall_time(2026, 11, 24, 12, 15, 1795551300LL);
    fix.ctx.now_ms = 2500U;
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_home_page(fix.surf, fix.ctx);
    LATTER_CHECK(backdrop_active());
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_QUICK_BTN) == nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_WEATHER_HERO) == nullptr);
    LATTER_CHECK(!rs.nav.wake_greeting_pending);
    LATTER_CHECK(is_wake_greeting_visible(2500U, true));

    // 2c. Pure-gradient pre-sync night sky (hour = 23, ws empty): zero bright star pixels vs static Day & Night Sky.
    auto decode_px_rgb = [](uint16_t hw_px, uint8_t &r, uint8_t &g, uint8_t &b) {
      const uint16_t raw = decode_hw_rgb565_raw(hw_px);
      r = static_cast<uint8_t>(((raw >> 11) & 0x1FU) << 3);
      g = static_cast<uint8_t>(((raw >> 5) & 0x3FU) << 2);
      b = static_cast<uint8_t>((raw & 0x1FU) << 3);
    };
    fix.ctx.now = make_wall_time(2026, 11, 24, 23, 5, 1795590300LL);
    fix.fill(0U);
    frame_base_begin();
    render_neutral_day_night_sky_base(fix.surf, fix.ctx.cx, fix.ctx.cy, true);
    int neutral_bright_px = 0;
    for (uint16_t raw : fix.pixels) {
      uint8_t r = 0, g = 0, b = 0;
      decode_px_rgb(raw, r, g, b);
      if (r > 40 || g > 55 || b > 75) ++neutral_bright_px;
    }
    LATTER_CHECK(neutral_bright_px == 0);

    fix.fill(0U);
    frame_base_begin();
    render_static_day_night_sky_base(fix.surf, fix.ctx.cx, fix.ctx.cy, true);
    int static_star_px = 0;
    for (uint16_t raw : fix.pixels) {
      uint8_t r = 0, g = 0, b = 0;
      decode_px_rgb(raw, r, g, b);
      if (r > 80 && g > 80 && b > 80) ++static_star_px;
    }
    LATTER_CHECK(static_star_px > 20);

    // 2d. Live night overcast/rain hides Moon & omits HOME_QUICK_BTN; live clear-night with valid time shows Moon.
    ws.epoch = 1U;
    ws.rev = 1U;
    ws.condition = "rainy";
    ws.temperature = 58.0f;
    ws.sun_state = "below_horizon";
    ws.moon_phase = "first_quarter";
    fix.ctx.now_ms = 3200U;
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_home_page(fix.surf, fix.ctx);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_QUICK_BTN) == nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_WEATHER_HERO) != nullptr);
    LATTER_CHECK(is_wake_greeting_visible(3200U, true));

    // Clear night with unknown time & empty moon_phase -> never renders a bogus Full Moon or hitbox.
    ws.condition = "clear-night";
    ws.moon_phase.clear();
    fix.ctx.now = UiWallTime{};
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_home_page(fix.surf, fix.ctx);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_QUICK_BTN) == nullptr);

    // Clear night with valid time -> Moon renders and registers HOME_QUICK_BTN.
    fix.ctx.now = make_wall_time(2026, 11, 24, 23, 5, 1795590300LL);
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_home_page(fix.surf, fix.ctx);
    const HitRegion *orb_h = frame_hits().find_by_id(WidgetId::HOME_QUICK_BTN);
    const HitRegion *date_h = frame_hits().find_by_id(WidgetId::HOME_DATE_HERO);
    const HitRegion *time_h = frame_hits().find_by_id(WidgetId::HOME_TIME_READOUT);
    const HitRegion *weath_h = frame_hits().find_by_id(WidgetId::HOME_WEATHER_HERO);
    LATTER_CHECK(orb_h != nullptr && date_h != nullptr && time_h != nullptr && weath_h != nullptr);
    {
      const auto &ly_h = layout();
      const HitRegion *h_orb_c = frame_hits().hit_test(ly_h.celestial_x, ly_h.celestial_y, kHitTap);
      const HitRegion *h_orb_r = frame_hits().hit_test(ly_h.celestial_x + ly_h.celestial_r - 2, ly_h.celestial_y, kHitTap);
      const HitRegion *h_orb_br = frame_hits().hit_test(
          ly_h.celestial_x + (ly_h.celestial_r * 6) / 10, ly_h.celestial_y + (ly_h.celestial_r * 6) / 10, kHitTap);
      const HitRegion *h_date = frame_hits().hit_test(fix.ctx.cx, ly_h.home_date_y, kHitTap);
      const HitRegion *h_time = frame_hits().hit_test(fix.ctx.cx, ly_h.home_clock_y, kHitTap);
      const HitRegion *h_weath = frame_hits().hit_test(fix.ctx.cx, ly_h.home_weather_y, kHitTap);
      LATTER_CHECK(h_orb_c != nullptr && h_orb_c->widget_id == WidgetId::HOME_QUICK_BTN);
      LATTER_CHECK(h_orb_r != nullptr && h_orb_r->widget_id == WidgetId::HOME_QUICK_BTN);
      LATTER_CHECK(h_orb_br != nullptr && h_orb_br->widget_id == WidgetId::HOME_QUICK_BTN);
      LATTER_CHECK(h_date != nullptr && h_date->widget_id == WidgetId::HOME_DATE_HERO);
      LATTER_CHECK(h_time != nullptr && h_time->widget_id == WidgetId::HOME_TIME_READOUT);
      LATTER_CHECK(h_weath != nullptr && h_weath->widget_id == WidgetId::HOME_WEATHER_HERO);
      auto rect_clears_orb = [&](const HitRegion *r) {
        const int nx = std::clamp(ly_h.celestial_x, static_cast<int>(r->x0), static_cast<int>(r->x1));
        const int ny = std::clamp(ly_h.celestial_y, static_cast<int>(r->y0), static_cast<int>(r->y1));
        const int dx = nx - ly_h.celestial_x;
        const int dy = ny - ly_h.celestial_y;
        return (dx * dx + dy * dy) > (ly_h.celestial_r * ly_h.celestial_r);
      };
      LATTER_CHECK(rect_clears_orb(date_h) && rect_clears_orb(time_h) && rect_clears_orb(weath_h));
    }

    // 3. Weather App pre-sync parity: neutral day/night base + Syncing... state with zero live weather.
    ws = WeatherState{};
    rs.nav.gui_page = PageId::WEATHER;
    rs.nav.sky_weather_subpage = 0;
    prefs.weather_app_background = true;
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_weather_page(fix.surf, fix.ctx);
    LATTER_CHECK(backdrop_active());

    // 4. Windy (Night) starfield + Pouring Day vs Night separation + Aurora fast-path clip-band safety
    {
      std::string_view sim_cond = "sunny";
      bool sim_night = false;
      resolve_weather_sim_view("windy_night", sim_cond, sim_night);
      LATTER_CHECK(sim_cond == "windy" && sim_night);
      resolve_weather_sim_view("windy_day", sim_cond, sim_night);
      LATTER_CHECK(sim_cond == "windy" && !sim_night);
      resolve_weather_sim_view("pouring_night", sim_cond, sim_night);
      LATTER_CHECK(sim_cond == "pouring" && sim_night);
      resolve_weather_sim_view("pouring_day", sim_cond, sim_night);
      LATTER_CHECK(sim_cond == "pouring" && !sim_night);

      // Windy Night sky renders bright star pixels (not empty dark sky)
      sky_base_cache_drop();
      fix.fill(0U);
      frame_base_begin();
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 5000U, "windy", true,
                                      0.5, layout().celestial_x, layout().celestial_y, false, 0.0f, 0.0f);
      int windy_night_stars = 0;
      for (uint16_t raw : fix.pixels) {
        uint8_t r = 0, g = 0, b = 0;
        decode_px_rgb(raw, r, g, b);
        if (r > 120 && g > 120 && b > 120) ++windy_night_stars;
      }
      LATTER_CHECK(windy_night_stars > 15);

      // Pouring Day base sky is visibly brighter than Pouring Night base sky
      auto mean_luma = [&](const char *c, bool night) -> uint64_t {
        sky_base_cache_drop();
        fix.fill(0U);
        frame_base_begin();
        render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 5000U, c, night,
                                        0.5, 0, 0, false, 0.0f, 0.0f);
        uint64_t sum = 0;
        for (uint16_t raw : fix.pixels) {
          uint8_t r = 0, g = 0, b = 0;
          decode_px_rgb(raw, r, g, b);
          sum += static_cast<uint64_t>(r) + static_cast<uint64_t>(g) + static_cast<uint64_t>(b);
        }
        return sum;
      };
      const uint64_t pour_day_luma = mean_luma("pouring", false);
      const uint64_t pour_night_luma = mean_luma("pouring", true);
      LATTER_CHECK(pour_day_luma > pour_night_luma + (static_cast<uint64_t>(SCREEN_W) * SCREEN_H * 12ULL));

      // Aurora fast path: renders luminous ribbons inside partial odd/even clip band while leaving outside sentinel intact
      constexpr uint16_t kSentinel = 0x5A3CU;
      const int band_y0 = (SCREEN_H / 3) | 1;        // intentionally odd
      const int band_y1 = ((SCREEN_H * 2) / 3) & ~1; // intentionally even
      fix.fill(kSentinel);
      frame_base_begin();
      set_clip_y_band(band_y0, band_y1);
      SystemTakeoverState ss_st = SystemTakeoverState::from_context(fix.ctx);
      ss_st.panel_is_on = true;
      ss_st.display_power_state = 1;
      ss_st.screensaver_style_opt = "aurora";
      // Paint black base inside band then render Aurora
      (void)render_system_takeovers(fix.surf, fix.ctx, ss_st);
      reset_clip_y_band();

      int aurora_lit = 0;
      for (int y = 0; y < SCREEN_H; ++y) {
        const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
        for (int x = 0; x < SCREEN_W; ++x) {
          const uint16_t px = fix.pixels[row + static_cast<size_t>(x)];
          if (y < band_y0 || y > band_y1) {
            LATTER_CHECK(px == kSentinel);
          } else if (px != 0U && px != kSentinel) {
            ++aurora_lit;
          }
        }
      }
      LATTER_CHECK(aurora_lit > 200);
    }

    dismiss_wake_greeting();
    evict_registered_psram_caches();
  }
}

void test_weather_forecast_and_music_lyrics_invariants_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Weather 5-Day Forecast column monotonicity & bezel safety across all 9 geometries.
  for (const auto &p : kAllNinePanels) {
    const auto ly = compute_panel_layout(
        p.w, p.h, p.round, p.wearable, p.ppi, p.corner_r, p.view_scale_pct, p.stationary);
    const int top_y = ly.hdr_y + dp_px_for(20, ly.scale_milli);
    const int bot_y = (ly.app_dock_y - ly.dock_r - dp_px_for(14, ly.scale_milli));
    const auto fg = compute_weather_forecast_geom(
        p.w, p.h, p.round, p.ppi, p.corner_r, p.view_scale_pct, p.stationary);
    const auto af = compute_auto_font_sizes(
        UiDisplaySpec{p.w, p.h, p.ppi, p.round, p.corner_r, p.view_scale_pct, p.stationary});
    const int row_fh = fg.large_font ? af.date : af.small;
    const int x_left = p.w / 2 - fg.row_hw;
    const int x_right = p.w / 2 + fg.row_hw;
    LATTER_CHECK(!fg.large_font);
    LATTER_CHECK(fg.fc_step_y >= row_fh + 4 && fg.row_hw > 60 && fg.bar_w >= 24);
    LATTER_CHECK(x_left <= fg.x_day && fg.x_day < fg.x_glyph);
    LATTER_CHECK(fg.x_glyph - fg.x_day >= dp_px_for(30, ly.scale_milli));
    LATTER_CHECK(fg.x_glyph < fg.x_lo);
    LATTER_CHECK(fg.x_lo < fg.bar_x0 && fg.bar_w >= 24 && (fg.bar_x0 + fg.bar_w) < fg.x_hi);
    LATTER_CHECK(fg.x_hi <= x_right);
    if (fg.show_cond) {
      LATTER_CHECK(fg.x_glyph < fg.x_cond && fg.cond_max_w >= 48);
    }
    for (int i = 0; i < 5; ++i) {
      const int ry = fg.fc_top_y + i * fg.fc_step_y;
      LATTER_CHECK(ry >= top_y && ry <= bot_y);
      LATTER_CHECK(is_inside_bezel_for(x_left, ry, p.w, p.h, p.round, p.wearable, 1, p.corner_r));
      LATTER_CHECK(is_inside_bezel_for(x_right, ry, p.w, p.h, p.round, p.wearable, 1, p.corner_r));
    }
  }

  // 1b. D-108 Stationary viewport-coupled scale floor, SizeClass::Expanded preservation, and dynamic card_slot_count (3/4/6/8)
  {
    const int s_desk = compute_ui_scale_milli(UiDisplaySpec{720, 720, 254, false, 0, 145, true});
    const int s_wide = compute_ui_scale_milli(UiDisplaySpec{800, 480, 133, false, 0, 145, true});
    const int s_wall = compute_ui_scale_milli(UiDisplaySpec{1024, 600, 170, false, 0, 145, true});
    const int s_tab = compute_ui_scale_milli(UiDisplaySpec{1280, 800, 149, false, 0, 145, true});
    LATTER_CHECK(s_desk == 1385);
    LATTER_CHECK(s_wide == 923);
    LATTER_CHECK(s_wall == 1154);
    LATTER_CHECK(s_tab == 1538);
    LATTER_CHECK(s_wide < s_wall && s_wall < s_desk && s_desk < s_tab);

    const auto ly_wide = compute_panel_layout(800, 480, false, false, 133, 0, 145, 1);
    const auto ly_wall = compute_panel_layout(1024, 600, false, false, 170, 0, 145, 1);
    const auto ly_tab = compute_panel_layout(1280, 800, false, false, 149, 0, 145, 1);
    LATTER_CHECK(ly_wide.size_class == SizeClass::Expanded);
    LATTER_CHECK(ly_wall.size_class == SizeClass::Expanded);
    LATTER_CHECK(ly_tab.size_class == SizeClass::Expanded);

    LATTER_CHECK(area_card_slot_count_for(466, 466, true, 233, 266, 100, false) == 4);
    LATTER_CHECK(area_card_slot_count_for(360, 360, true, 180, 260, 100, false) == 2);
    LATTER_CHECK(area_card_slot_count_for(410, 502, false, 116, 315, 100, false) == 4);
    LATTER_CHECK(area_card_slot_count_for(480, 480, false, 0, 224, 100, false) == 6);
    LATTER_CHECK(area_card_slot_count_for(320, 480, false, 0, 165, 100, false) == 6);
    LATTER_CHECK(area_card_slot_count_for(720, 720, false, 0, 254, 145, true) == 6);
    LATTER_CHECK(area_card_slot_count_for(800, 480, false, 0, 133, 145, true) == 6);
    LATTER_CHECK(area_card_slot_count_for(1024, 600, false, 0, 170, 145, true) == 9);
    LATTER_CHECK(area_card_slot_count_for(1280, 800, false, 0, 149, 145, true) == 9);

    static_assert(kMusicPeerTabCount == 4, "D-108 Music mode bar has 4 peer tabs");
  }

  // 1c. D-110 Area Control multi-column tiles, bottom Area Switcher, Select Area TileGrid & separated Color|White toggle
  {
    HostSurfaceFixture fix{};
    populate_rich_host_state(fix.ctx);
    auto &rs = runtime_state();
    auto &ac = area_ctx_state();
    ac.area_icon = "mdi:garage";
    ac.area_temp = 71.0f;
    ac.area_humidity = 48.0f;
    ac.available_domains = "scene,light,fan,switch";
    area_available_domains_csv() = ac.available_domains;
    rs.area.active_area_id = "garage";
    rs.area.active_area_name = "Garage";
    rs.area.browse_mode = "entities";
    rs.area.domain_filter = "light";
    rs.nav.gui_page = PageId::AREA;
    rs.nav.area_subpage = AreaSubpage::OVERVIEW;

    const int card_cap = static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage);
    for (int i = 0; i < card_cap; ++i) {
      auto &sl = rs.area_entity_slots()[i];
      sl = BrowseSlotItem{};
      sl.name = "Light " + std::to_string(i + 1);
      sl.id = "light.garage_" + std::to_string(i + 1);
      sl.type = "light";
      sl.active = (i % 2 == 0);
      sl.level = (i % 2 == 0) ? 75 : 0;
      sl.caps = kLightCapBrightness | kLightCapColorTemp | kLightCapColor;
      sl.kelvin = 2700;
      sl.min_kelvin = 2200;
      sl.max_kelvin = 6500;
    }

    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_area_control_page(fix.surf, fix.ctx);

    const HitRegion *sw_hit = frame_hits().find_by_id(WidgetId::AREA_PICKER_PILL);
    LATTER_CHECK(sw_hit != nullptr);
    LATTER_CHECK(sw_hit->cy() < layout().mode_bar_zone_top());
    // D-116: Universal bottom Area flanking Temp (left) & Humidity (right) across all 9 geometries.
    const int sw_cy = sw_hit->cy();
    const int tele_y0 = std::max(0, sw_cy - dp_px(12));
    const int tele_y1 = std::min(SCREEN_H - 1, sw_cy + dp_px(12));
    int left_tele_px = 0;
    int right_tele_px = 0;
    for (int ty = tele_y0; ty <= tele_y1; ++ty) {
      const size_t row_off = static_cast<size_t>(ty) * static_cast<size_t>(SCREEN_W);
      for (int tx = 0; tx < sw_hit->x0; ++tx) {
        if (fix.pixels[row_off + static_cast<size_t>(tx)] != 0U) ++left_tele_px;
      }
      for (int tx = sw_hit->x1 + 1; tx < SCREEN_W; ++tx) {
        if (fix.pixels[row_off + static_cast<size_t>(tx)] != 0U) ++right_tele_px;
      }
    }
    LATTER_CHECK(left_tele_px > 0 && right_tele_px > 0);
    for (int i = 0; i < card_cap; ++i) {
      const HitRegion *t_hit = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::AREA_CARD_TOGGLE + i));
      const HitRegion *b_hit = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::AREA_CARD_TAP + i));
      LATTER_CHECK(t_hit != nullptr && b_hit != nullptr);
      LATTER_CHECK(t_hit->x1 < b_hit->x0 || t_hit->y1 < b_hit->y0);  // Strictly disjoint toggle/inspect zones
      LATTER_CHECK(b_hit->y1 < sw_hit->y0 + 2);  // Bottom Area switcher sits cleanly below tiles
      // D-116: Tapping the geometric center of any 2-zone tile resolves to AREA_CARD_TAP (never accidental toggle).
      const int full_cx = (std::min(t_hit->x0, b_hit->x0) + std::max(t_hit->x1, b_hit->x1)) / 2;
      const int full_cy = (std::min(t_hit->y0, b_hit->y0) + std::max(t_hit->y1, b_hit->y1)) / 2;
      const HitRegion *mid_hit = frame_hits().hit_test(full_cx, full_cy, kHitTap);
      LATTER_CHECK(mid_hit != nullptr &&
                   mid_hit->widget_id == static_cast<uint16_t>(WidgetId::AREA_CARD_TAP + i));
    }

    // Single-category Area keeps a 1-slot centered bottom mode bar and pixel-locked AREA_PICKER_PILL
    {
      const uint32_t saved_epoch = ac.telemetry_epoch;
      const std::string saved_doms = ac.available_domains;
      const std::string saved_filter = rs.area.domain_filter;
      ac.telemetry_epoch = 1U;
      ac.available_domains = "switch";
      area_available_domains_csv() = ac.available_domains;
      rs.area.domain_filter = "switch";
      fix.fill(0U);
      frame_base_begin();
      frame_hits().clear();
      render_area_control_page(fix.surf, fix.ctx);
      const HitRegion *sw1_hit = frame_hits().find_by_id(WidgetId::AREA_PICKER_PILL);
      const HitRegion *mb0_hit = frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE);
      const HitRegion *mb1_hit = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + 1));
      LATTER_CHECK(sw1_hit != nullptr && sw1_hit->cy() == sw_cy);
      LATTER_CHECK(mb0_hit != nullptr && mb0_hit->cx() == fix.ctx.cx && mb0_hit->cy() == layout().app_dock_y);
      LATTER_CHECK(mb1_hit == nullptr);
      LATTER_CHECK(!mode_bar_anim().is_animating());

      // Truly empty Area (0 categories) hides the mode bar but preserves the exact same switcher thumb position
      ac.available_domains.clear();
      area_available_domains_csv().clear();
      rs.area.domain_filter.clear();
      fix.fill(0U);
      frame_base_begin();
      frame_hits().clear();
      render_area_control_page(fix.surf, fix.ctx);
      const HitRegion *sw0_hit = frame_hits().find_by_id(WidgetId::AREA_PICKER_PILL);
      LATTER_CHECK(sw0_hit != nullptr && sw0_hit->cy() == sw_cy);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE) == nullptr);

      ac.telemetry_epoch = saved_epoch;
      ac.available_domains = saved_doms;
      area_available_domains_csv() = saved_doms;
      rs.area.domain_filter = saved_filter;
    }

    // Select Area ControlTileGrid renders up to control_tile_grid_per_page() Area tiles cleanly above < Back (D-114)
    rs.nav.area_subpage = AreaSubpage::PICKER;
    const int p_cap = std::min(static_cast<int>(DeviceRuntimeState::kListSlotsPerPage),
                               control_tile_grid_per_page());
    for (int i = 0; i < p_cap; ++i) {
      auto &as = rs.area_list_slots()[i];
      as = BrowseSlotItem{};
      as.name = "Area " + std::to_string(i + 1);
      as.id = "area_" + std::to_string(i + 1);
      as.type = "area";
      as.active = (i == 0);
      as.icon = (i == 0) ? "mdi:garage" : "mdi:sofa";
      as.subtitle = "71°";
    }
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_area_control_page(fix.surf, fix.ctx);
    const HitRegion *p_back = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
    LATTER_CHECK(p_back != nullptr);
    for (int i = 0; i < p_cap; ++i) {
      const HitRegion *at_hit = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::AREA_PICKER_TILE_BASE + i));
      LATTER_CHECK(at_hit != nullptr);
      LATTER_CHECK(at_hit->y1 < p_back->y0);
    }

    // Separated Color | White segmented toggle has strictly disjoint left & right hit boxes (zero center overlap)
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    ui::segmented_toggle(fix.surf, fix.ctx.cx, layout().sub_hdr_y + dp_px(8), dp_px(280), dp_px(38),
                         "Color", "White", false, fix.ctx.font_small,
                         fix.ctx.theme_primary, fix.ctx.col_white, fix.ctx.col_slate,
                         WidgetId::GAME_MODE_AI, WidgetId::GAME_MODE_2P);
    const HitRegion *seg_l = frame_hits().find_by_id(WidgetId::GAME_MODE_AI);
    const HitRegion *seg_r = frame_hits().find_by_id(WidgetId::GAME_MODE_2P);
    LATTER_CHECK(seg_l != nullptr && seg_r != nullptr && seg_l->x1 < seg_r->x0);

    // D-111: Pinned category + More Menu TileGrid sheets (Area & Home Hub) + 5-row Settings -> Interface
    persisted_prefs().nav_bar_overflow = 1U;  // More Menu
    area_available_domains_csv() = "pinned,scene,light,cover,fan,switch,climate,media";
    rs.area.domain_filter = "pinned";
    rs.nav.gui_page = PageId::AREA;
    rs.nav.area_subpage = AreaSubpage::OVERVIEW;
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_area_control_page(fix.surf, fix.ctx);
    assert_rendered_frame_invariants(fix, "D111_AREA_PINNED_MORE");

    rs.nav.area_subpage = AreaSubpage::MORE_CATEGORIES;
    rs.area.more_cat_page = 0;
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_area_control_page(fix.surf, fix.ctx);
    assert_rendered_frame_invariants(fix, "D111_AREA_MORE_TILEGRID");
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::AREA_MORE_CAT_BASE) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::BACK_BUTTON) != nullptr);

    home_hub_state().catalog_epoch = 1U;
    home_hub_state().home_categories = "alarm,intercom,thermostat,entry,vacuum";
    rs.nav.gui_page = PageId::HOME_HUB;
    home_hub_tab() = HomeHubTab::ALARM;
    if (5 > std::clamp(layout().dock_slot_count, 4, kMaxDockSlots)) {
      home_hub_state().more_open = true;
      fix.fill(0U);
      frame_base_begin();
      frame_hits().clear();
      render_home_hub_page(fix.surf, fix.ctx);
      assert_rendered_frame_invariants(fix, "D111_HOME_HUB_MORE_TILEGRID");
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_HUB_MORE_CAT_BASE) != nullptr);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::BACK_BUTTON) != nullptr);
      home_hub_state().more_open = false;
    }
    persisted_prefs().nav_bar_overflow = 0U;

    rs.nav.gui_page = PageId::SYSTEM;
    rs.nav.system_menu_mode = SystemMenuMode::INTERFACE;
    rs.nav.interface_menu_page = 1;
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_system_page(fix.surf, fix.ctx);
    assert_rendered_frame_invariants(fix, "D111_SYSTEM_INTERFACE_P1");
    if (std::clamp(layout().list_rows, 4, kMaxListSlots) < 5) {
      rs.nav.interface_menu_page = 2;
      fix.fill(0U);
      frame_base_begin();
      frame_hits().clear();
      render_system_page(fix.surf, fix.ctx);
      assert_rendered_frame_invariants(fix, "D111_SYSTEM_INTERFACE_P2");
    }
  }

  // 2. Music Lyrics rendered line spacing strictly clears active & body font heights (zero vertical overlap).
  {
    HostSurfaceFixture fix{};
    populate_rich_host_state(fix.ctx);
    auto &rs = runtime_state();
    rs.nav.gui_page = PageId::MUSIC;
    rs.music.view = MusicView::LYRICS;
    rs.music.drilldown = MusicDrilldown::NONE;
    rs.music.takeover = MusicTakeover::NONE;
    for (bool hud_on : {false, true}) {
      rs.music.hud_active = hud_on;
      fix.fill(0U);
      frame_base_begin();
      frame_hits().clear();
      render_music_page(fix.surf, fix.ctx);
      int prev_y1 = -1;
      int lyric_cnt = 0;
      for (uint8_t i = 0; i < frame_hits().count; ++i) {
        const auto &r = frame_hits().regions[i];
        if (r.widget_id >= WidgetId::MUSIC_LYRIC_LINE_BASE &&
            r.widget_id < WidgetId::MUSIC_LYRIC_LINE_BASE + kMaxMusicLyricHitSlots) {
          LATTER_CHECK(r.height() >= fix.ctx.font_small->height);
          if (prev_y1 >= 0) {
            LATTER_CHECK(r.y0 > prev_y1);
          }
          prev_y1 = r.y1;
          ++lyric_cnt;
        }
      }
      if (!hud_on) {
        LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_LYRICS_HUD_BTN) != nullptr);
        LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_PLAY_PAUSE) == nullptr);
        LATTER_CHECK(lyric_cnt >= 2);
      } else {
        LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_LYRICS_HUD_BTN) == nullptr);
        LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_PLAY_PAUSE) != nullptr);
        LATTER_CHECK(lyric_cnt == 0);
      }
    }
  }
}

void test_tiered_psram_evictor_and_lunar_disc_shading() {
  using namespace latter_ui;
  using namespace latter_core;

  // Tiered evictors: heavy eviction leaves lightweight glyph/MDI caches untouched; full eviction clears all.
  static int s_heavy_hits = 0;
  static int s_light_hits = 0;
  auto on_heavy = +[]() noexcept { ++s_heavy_hits; };
  auto on_light = +[]() noexcept { ++s_light_hits; };
  s_heavy_hits = 0;
  s_light_hits = 0;
  LATTER_CHECK(register_psram_cache_evictor(on_heavy, true));
  LATTER_CHECK(register_psram_cache_evictor(on_light, false));
  evict_heavy_psram_caches();
  LATTER_CHECK(s_heavy_hits == 1 && s_light_hits == 0);
  evict_registered_psram_caches();
  LATTER_CHECK(s_heavy_hits == 2 && s_light_hits == 1);

  // Fast lunar disc shading via PageId::WEATHER subpage 3 (moon): hemisphere lighting symmetry across phases.
  HostSurfaceFixture fix{};
  populate_rich_host_state(fix.ctx);
  fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, 1);
  auto &rs = runtime_state();
  auto &ws = weather_state();
  auto &prefs = persisted_prefs();
  area_ctx_state().wallpaper_url.clear();
  prefs.weather_app_background = false;
  prefs.weather_background = false;
  fix.ctx.now = UiWallTime{};
  fix.ctx.weather_sim_opt = UiStrView{};
  fix.ctx.col_bg = UiColor(0, 0, 0);
  rs.nav.gui_page = PageId::WEATHER;
  rs.nav.sky_weather_subpage = 3;

  const auto ly = layout();
  const int moon_top_y = ly.hdr_y + dp_px(30);
  const int illum_y = ly.mode_bar_zone_top() - dp_px(22);
  const int phase_y = illum_y - std::max(dp_px(26), kAutoFonts.date + dp_px(4));
  const int text_gap = std::max(dp_px(18), (kAutoFonts.date / 2) + dp_px(12));
  const int disc_span = std::max(64, (phase_y - text_gap) - moon_top_y);
  const int moon_cy = moon_top_y + disc_span / 2;
  const int moon_r = std::clamp(
      std::min({dp_px(110), ly.safe_span(moon_cy, dp_px(24)) / 2, disc_span / 2}),
      34, dp_px(110));
  const int cx = fix.ctx.cx;

  auto avg_half_lum = [&](int x_lo, int x_hi) -> uint64_t {
    uint64_t sum = 0ULL;
    uint64_t cnt = 0ULL;
    for (int x = x_lo; x <= x_hi; ++x) {
      const uint16_t raw =
          decode_hw_rgb565_raw(fix.pixels[static_cast<size_t>(moon_cy) * SCREEN_W + static_cast<size_t>(x)]);
      const uint64_t pr = ((raw >> 11) & 0x1FU) << 3;
      const uint64_t pg = ((raw >> 5) & 0x3FU) << 2;
      const uint64_t pb = (raw & 0x1FU) << 3;
      sum += pr + pg + pb;
      ++cnt;
    }
    return (cnt > 0ULL) ? (sum / cnt) : 0ULL;
  };
  auto render_phase = [&](const char *phase_name) {
    ws.moon_phase = phase_name;
    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::WEATHER, 3, 0U, true);
    reset_clip_y_band();
    frame_base_begin();
    frame_hits().clear();
    render_weather_page(fix.surf, fix.ctx);
  };

  render_phase("first_quarter");
  const uint64_t wax_left = avg_half_lum(cx - moon_r / 2, cx - 4);
  const uint64_t wax_right = avg_half_lum(cx + 4, cx + moon_r / 2);
  LATTER_CHECK(wax_right > wax_left * 2ULL && wax_left >= 4ULL);

  render_phase("full_moon");
  const uint64_t full_left = avg_half_lum(cx - moon_r / 2, cx - 4);
  const uint64_t full_right = avg_half_lum(cx + 4, cx + moon_r / 2);
  LATTER_CHECK(full_left > wax_left * 2ULL && full_right > wax_left * 2ULL);

  render_phase("last_quarter");
  const uint64_t wane_left = avg_half_lum(cx - moon_r / 2, cx - 4);
  const uint64_t wane_right = avg_half_lum(cx + 4, cx + moon_r / 2);
  LATTER_CHECK(wane_left > wane_right * 2ULL && wane_right >= 4ULL);

  // New Moon renders full "New Moon" phase label with font_btn_bold (never numeric-only font_chrono_time).
  {
    const UiFontView saved_chrono = fix.ctx.font_chrono_time;
    fix.ctx.font_chrono_time = nullptr;
    render_phase("new_moon");
    fix.ctx.font_chrono_time = saved_chrono;
    const ContentBand mb = layout().content_band(true);
    const int nm_tele_y = mb.bot - std::max(dp_px(10), (kAutoFonts.small + 1) / 2);
    const int nm_phase_y = nm_tele_y - std::max(dp_px(26), (kAutoFonts.btn_bold + kAutoFonts.small) / 2 + dp_px(6));
    int phase_px = 0;
    const int py0 = std::max(0, nm_phase_y - 6);
    const int py1 = std::min(SCREEN_H - 1, nm_phase_y + 6);
    const int px0 = std::max(0, cx - 64);
    const int px1 = std::min(SCREEN_W - 1, cx + 64);
    for (int y = py0; y <= py1; ++y) {
      for (int x = px0; x <= px1; ++x) {
        const uint16_t raw = decode_hw_rgb565_raw(fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)]);
        const int pr = ((raw >> 11) & 0x1F) << 3;
        const int pb = (raw & 0x1F) << 3;
        if (pb > pr + 20 && pb > 60) ++phase_px;
      }
    }
    LATTER_CHECK(phase_px >= 8);
  }
}

void test_volumetric_weather_sky_engine_d107_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  reset_runtime_state();
  auto &rs = runtime_state();
  const bool prev_usb = rs.hw_usb_connected;
  rs.hw_usb_connected = true;

  auto decode_px = [](uint16_t raw_hw, int &r, int &g, int &b) {
    const uint16_t raw = decode_hw_rgb565_raw(raw_hw);
    const int r5 = (raw >> 11) & 0x1F;
    const int g6 = (raw >> 5) & 0x3F;
    const int b5 = raw & 0x1F;
    r = (r5 << 3) | (r5 >> 2);
    g = (g6 << 2) | (g6 >> 4);
    b = (b5 << 3) | (b5 >> 2);
  };

  // 1. All 10 weather conditions x Day & Night render cleanly, preserve partial odd/even clip sentinel,
  //    and survive PSRAM eviction + lazy re-bake.
  constexpr const char *kConds[10] = {
      "sunny", "partlycloudy", "cloudy", "fog", "rainy",
      "pouring", "lightning-rainy", "snowy", "hail", "windy",
  };
  constexpr uint16_t kSentinel = 0x5A3CU;
  const int band_y0 = (SCREEN_H / 4) | 1;
  const int band_y1 = ((SCREEN_H * 3) / 4) & ~1;

  for (const char *c : kConds) {
    for (bool night : {false, true}) {
      fix.fill(kSentinel);
      frame_base_begin();
      set_clip_y_band(band_y0, band_y1);
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 6000U, c, night,
                                      0.5, layout().celestial_x, layout().celestial_y, 0.0f, 0.0f, true);
      reset_clip_y_band();
      // Sentinel outside clip band must remain completely intact
      LATTER_CHECK(fix.pixels[static_cast<size_t>(SCREEN_CX)] == kSentinel);
      LATTER_CHECK(fix.pixels[static_cast<size_t>(SCREEN_H - 1) * SCREEN_W + static_cast<size_t>(SCREEN_CX)] == kSentinel);
      // Inside clip band must be rendered
      size_t changed = 0U;
      for (int y = band_y0; y <= band_y1; ++y) {
        if (fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(SCREEN_CX)] != kSentinel) ++changed;
      }
      LATTER_CHECK(changed > 10U);
    }
  }

  // Survive full PSRAM eviction and lazy cloud/sky re-bake, and verify D-123 two-pass cloud baker
  // + lazy per-sprite baking + heavy vs full eviction determinism across Clear Night, Sunny, Partly, Cloudy.
  {
    weather_cloud_cache_drop();
    fix.fill(0U);
    reset_clip_y_band();
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 6400U, "clear-night", true,
                                    0.5, layout().celestial_x, layout().celestial_y, 0.0f, 0.0f, true);
    LATTER_CHECK(fix.pixels[static_cast<size_t>(SCREEN_CY) * SCREEN_W + static_cast<size_t>(SCREEN_CX)] != 0U);

    fix.fill(0U);
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 6400U, "sunny", false,
                                    0.5, layout().celestial_x, layout().celestial_y, 0.0f, 0.0f, true);
    LATTER_CHECK(fix.pixels[static_cast<size_t>(SCREEN_CY) * SCREEN_W + static_cast<size_t>(SCREEN_CX)] != 0U);

    // Baseline daytime sky without clouds vs partlycloudy / cloudy two-pass Beer-Lambert volumetric clouds
    fix.fill(0U);
    frame_base_begin();
    render_static_day_night_sky_base(fix.surf, fix.ctx.cx, fix.ctx.cy, false);
    const std::vector<uint16_t> bare_day = fix.pixels;

    auto render_fixed_cond = [&](const char *cond_name) {
      fix.fill(0U);
      reset_clip_y_band();
      frame_base_begin();
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 6500U, cond_name, false,
                                      0.5, layout().celestial_x, layout().celestial_y, 0.0f, 0.0f, false);
      return fix.pixels;
    };

    const std::vector<uint16_t> partly_warm = render_fixed_cond("partlycloudy");
    const std::vector<uint16_t> cloudy_warm = render_fixed_cond("cloudy");
    size_t partly_lit = 0U;
    size_t cloudy_lit = 0U;
    const int canopy_y1 = (SCREEN_H * 45) / 100;
    for (int y = 0; y <= canopy_y1; ++y) {
      for (int x = 0; x < SCREEN_W; x += 2) {
        const size_t idx = static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x);
        if (partly_warm[idx] != bare_day[idx]) ++partly_lit;
        if (cloudy_warm[idx] != bare_day[idx]) ++cloudy_lit;
      }
    }
    LATTER_CHECK(partly_lit > 120U);
    LATTER_CHECK(cloudy_lit > 200U);

    // Heavy eviction keeps cloud slab warm; full eviction drops & re-bakes deterministically bit-for-bit
    evict_heavy_psram_caches();
    const std::vector<uint16_t> partly_after_heavy = render_fixed_cond("partlycloudy");
    LATTER_CHECK(partly_after_heavy == partly_warm);

    evict_registered_psram_caches();
    const std::vector<uint16_t> partly_after_full = render_fixed_cond("partlycloudy");
    LATTER_CHECK(partly_after_full == partly_warm);
  }

  // 2. Volumetric clouds drift smoothly across frames inside [0, calm_y1] AND remain visible at 0 FPS battery settled.
  {
    const int calm_y1 = calm_home_sky_band_y1(dock_dirty_band_y0());
    auto render_cloud_snap = [&](const char *c, uint32_t t_ms) {
      fix.fill(0U);
      reset_clip_y_band();
      frame_base_begin();
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, t_ms, c, false,
                                      0.5, layout().celestial_x, layout().celestial_y, 0.0f, 0.0f, true);
      return fix.pixels;
    };
    const auto p0 = render_cloud_snap("partlycloudy", 10000U);
    // Advance in 250 ms steps so clamped dt moves clouds visibly
    std::vector<uint16_t> p1;
    for (uint32_t t = 10250U; t <= 12500U; t += 250U) {
      p1 = render_cloud_snap("partlycloudy", t);
    }
    size_t upper_diffs = 0U;
    for (int y = 0; y <= calm_y1; ++y) {
      for (int x = 0; x < SCREEN_W; x += 2) {
        const size_t idx = static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x);
        if (p0[idx] != p1[idx]) ++upper_diffs;
      }
    }
    LATTER_CHECK(upper_diffs > 80U);

    // Battery-settled 0 FPS (D-085): clouds MUST still render over bare sky (not vanish!)
    rs.hw_usb_connected = false;
    touch_gesture().last_touch_ms = 1U;
    // Step fade-out to exact 0.0
    for (uint32_t t = 90000U; t <= 92000U; t += 150U) {
      fix.fill(0U);
      frame_base_begin();
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, t, "cloudy", false,
                                      0.5, layout().celestial_x, layout().celestial_y, 0.0f, 0.0f, false);
    }
    const auto settled_cloudy = fix.pixels;
    // Compare against neutral bare sky gradient (no clouds): settled cloudy must have distinct volumetric cloud pixels
    fix.fill(0U);
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 92200U, "neutral", false,
                                    0.5, 0, 0, 0.0f, 0.0f, false);
    size_t cloud_vs_neutral = 0U;
    for (int y = 6; y <= calm_y1; ++y) {
      for (int x = 6; x < SCREEN_W - 6; x += 3) {
        const size_t idx = static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x);
        if (settled_cloudy[idx] != fix.pixels[idx]) ++cloud_vs_neutral;
      }
    }
    LATTER_CHECK(cloud_vs_neutral > 200U);
    rs.hw_usb_connected = true;
    // Re-warm fade back to 1.0
    for (uint32_t t = 92400U; t <= 93600U; t += 150U) {
      fix.fill(0U);
      frame_base_begin();
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, t, "sunny", false,
                                      0.5, layout().celestial_x, layout().celestial_y, 0.0f, 0.0f, true);
    }
  }

  // 3. Seamless Mie-scattered Sun: luminous warm-white core fading smoothly outward with zero hard brown-ring dip
  {
    sky_base_cache_drop();
    fix.fill(0U);
    frame_base_begin();
    const int sx = layout().celestial_x;
    const int sy = layout().celestial_y;
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 94000U, "sunny", false,
                                    0.5, sx, sy, 0.0f, 0.0f, true);
    int r0 = 0, g0 = 0, b0 = 0;
    decode_px(fix.pixels[static_cast<size_t>(sy) * SCREEN_W + static_cast<size_t>(sx)], r0, g0, b0);
    // Warm-white photosphere center
    LATTER_CHECK(r0 >= 245 && g0 >= 235 && b0 >= 190);
    // Smooth continuous downward luminance across core -> 0.6*r_in -> 1.0*r_in -> 1.5*r_in -> outer corona
    // (verifies borderless C-infinity radiating falloff without a hard disc plateau/cliff at r_in)
    const int r_in = layout().celestial_inner_r;
    const int r_out = layout().celestial_r * 2;
    const int px_q1 = std::min(SCREEN_W - 8, sx + (r_in * 6) / 10);
    const int px_mid = std::min(SCREEN_W - 8, sx + r_in);
    const int px_q3 = std::min(SCREEN_W - 8, sx + (r_in * 15) / 10);
    const int px_far = std::min(SCREEN_W - 8, sx + r_out);
    int r1 = 0, g1 = 0, b1 = 0, rm = 0, gm = 0, bm = 0, r3 = 0, g3 = 0, b3 = 0, rf = 0, gf = 0, bf = 0;
    decode_px(fix.pixels[static_cast<size_t>(sy) * SCREEN_W + static_cast<size_t>(px_q1)], r1, g1, b1);
    decode_px(fix.pixels[static_cast<size_t>(sy) * SCREEN_W + static_cast<size_t>(px_mid)], rm, gm, bm);
    decode_px(fix.pixels[static_cast<size_t>(sy) * SCREEN_W + static_cast<size_t>(px_q3)], r3, g3, b3);
    decode_px(fix.pixels[static_cast<size_t>(sy) * SCREEN_W + static_cast<size_t>(px_far)], rf, gf, bf);
    const int luma0 = r0 + g0 + b0;
    const int luma1 = r1 + g1 + b1;
    const int lumam = rm + gm + bm;
    const int luma3 = r3 + g3 + b3;
    const int lumaf = rf + gf + bf;
    LATTER_CHECK(luma0 > luma1 && luma1 > lumam && lumam >= luma3 && luma3 >= lumaf);
  }

  // 3b. Crisp Alpine Clear Night starfield: visible optical pinpoints without crowded 5x5 cross over-bloom
  {
    sky_base_cache_drop();
    fix.fill(0U);
    frame_base_begin();
    render_static_day_night_sky_base(fix.surf, fix.ctx.cx, fix.ctx.cy, true);
    int bright_star_px = 0;
    for (uint16_t raw : fix.pixels) {
      int r = 0, g = 0, b = 0;
      decode_px(raw, r, g, b);
      if (r > 110 && g > 110 && b > 110) ++bright_star_px;
    }
    LATTER_CHECK(bright_star_px >= 12 && bright_star_px <= 160);
  }

  // 3c. Annular 4x4 Bayer-dithered lunar halo: skips opaque Moon interior, fades smoothly with zero outer ring
  {
    const int hero_r = std::min<int>(80, SCREEN_MIN_DIM / 4);
    const int halo_reach = std::min<int>(std::max<int>(18, (hero_r * 16) / 10),
                                         std::max<int>(44, (SCREEN_MIN_DIM * 12) / 100));
    fix.fill(0U);
    frame_base_begin();
    render_lunar_halo(fix.surf, fix.ctx.cx, fix.ctx.cy, hero_r, false);
    // Opaque disc interior must remain untouched by annular halo skip
    LATTER_CHECK(fix.pixels[static_cast<size_t>(fix.ctx.cy) * SCREEN_W + static_cast<size_t>(fix.ctx.cx)] == 0U);
    auto block_rgb = [&](int bx, int by, int &sum_r, int &sum_g, int &sum_b) {
      sum_r = 0; sum_g = 0; sum_b = 0;
      for (int oy = 0; oy < 4; ++oy) {
        for (int ox = 0; ox < 4; ++ox) {
          int r = 0, g = 0, b = 0;
          decode_px(fix.pixels[static_cast<size_t>(by + oy) * SCREEN_W + static_cast<size_t>(bx + ox)], r, g, b);
          sum_r += r; sum_g += g; sum_b += b;
        }
      }
    };
    int nr = 0, ng = 0, nb = 0, flr = 0, flg = 0, flb = 0, mr = 0, mg = 0, mb = 0, or_ = 0, og = 0, ob = 0;
    block_rgb(fix.ctx.cx + hero_r + 2, fix.ctx.cy - 2, nr, ng, nb);
    block_rgb(fix.ctx.cx - hero_r - 5, fix.ctx.cy - 2, flr, flg, flb);
    block_rgb(fix.ctx.cx + hero_r + halo_reach / 2, fix.ctx.cy - 2, mr, mg, mb);
    block_rgb(fix.ctx.cx + hero_r + halo_reach + 4, fix.ctx.cy - 2, or_, og, ob);
    LATTER_CHECK(nb > nr && nb >= 16 * 24);
    LATTER_CHECK((nr + ng + nb) > (mr + mg + mb) && (mr + mg + mb) > 0);
    LATTER_CHECK((or_ + og + ob) == 0);

    // Full Moon stays restrained (never glaring at max backlight) and symmetric left-vs-right.
    const int full_luma = nr + ng + nb;
    const int full_l_luma = flr + flg + flb;
    LATTER_CHECK(full_luma <= 16 * 155);
    LATTER_CHECK(std::abs(full_l_luma - full_luma) * 100 <= full_luma * 10);

    // New Moon (cycle = 0.0) renders a subtle whisper halo strictly dimmer (< 35%) than Full Moon (cycle = 0.5).
    fix.fill(0U);
    frame_base_begin();
    render_lunar_halo(fix.surf, fix.ctx.cx, fix.ctx.cy, hero_r, false, 0.0);
    int nm_r = 0, nm_g = 0, nm_b = 0;
    block_rgb(fix.ctx.cx + hero_r + 2, fix.ctx.cy - 2, nm_r, nm_g, nm_b);
    const int new_luma = nm_r + nm_g + nm_b;
    LATTER_CHECK(new_luma > 0 && new_luma * 100 < full_luma * 35);

    // 96% Waxing Gibbous (dark left sliver) spatially absorbs glow on the unlit left side (>= 58% dimmer
    // than the sunlit right limb), and 96% Waning Gibbous mirrors cleanly onto the unlit right side.
    fix.fill(0U);
    frame_base_begin();
    render_lunar_halo(fix.surf, fix.ctx.cx, fix.ctx.cy, hero_r, false, 0.436);
    int wxl_r = 0, wxl_g = 0, wxl_b = 0, wxr_r = 0, wxr_g = 0, wxr_b = 0;
    block_rgb(fix.ctx.cx - hero_r - 5, fix.ctx.cy - 2, wxl_r, wxl_g, wxl_b);
    block_rgb(fix.ctx.cx + hero_r + 2, fix.ctx.cy - 2, wxr_r, wxr_g, wxr_b);
    const int wax_l_luma = wxl_r + wxl_g + wxl_b;
    const int wax_r_luma = wxr_r + wxr_g + wxr_b;
    LATTER_CHECK(wax_r_luma > 0 && wax_l_luma > 0 && wax_l_luma * 100 <= wax_r_luma * 42);

    fix.fill(0U);
    frame_base_begin();
    render_lunar_halo(fix.surf, fix.ctx.cx, fix.ctx.cy, hero_r, false, 0.564);
    int wnl_r = 0, wnl_g = 0, wnl_b = 0, wnr_r = 0, wnr_g = 0, wnr_b = 0;
    block_rgb(fix.ctx.cx - hero_r - 5, fix.ctx.cy - 2, wnl_r, wnl_g, wnl_b);
    block_rgb(fix.ctx.cx + hero_r + 2, fix.ctx.cy - 2, wnr_r, wnr_g, wnr_b);
    const int wan_l_luma = wnl_r + wnl_g + wnl_b;
    const int wan_r_luma = wnr_r + wnr_g + wnr_b;
    LATTER_CHECK(wan_l_luma > 0 && wan_r_luma > 0 && wan_r_luma * 100 <= wan_l_luma * 42);

#if LATTER_ROUND_DISPLAY
    // Round-bezel edge feathering prevents corner Moon halo from touching curved bezel rim (zero bounce-back).
    {
      fix.fill(0U);
      frame_base_begin();
      render_lunar_halo(fix.surf, layout().celestial_x, layout().celestial_y, layout().lunar_r, false, 0.5);
      const int cut_r = std::max(1, SCREEN_MIN_R - 8);
      const int cut_r2 = cut_r * cut_r;
      int rim_leak_px = 0;
      for (int y = 0; y < SCREEN_H; ++y) {
        const int sy = y - SCREEN_CY;
        for (int x = 0; x < SCREEN_W; ++x) {
          const int sx = x - SCREEN_CX;
          if (sx * sx + sy * sy >= cut_r2 &&
              fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)] != 0U) {
            ++rim_leak_px;
          }
        }
      }
      LATTER_CHECK(rim_leak_px == 0);
    }
#endif

    // Clip-band sentinel preservation outside [band_y0, band_y1]
    fix.fill(kSentinel);
    frame_base_begin();
    set_clip_y_band(band_y0, band_y1);
    render_lunar_halo(fix.surf, fix.ctx.cx, fix.ctx.cy, hero_r, false);
    reset_clip_y_band();
    LATTER_CHECK(fix.pixels[static_cast<size_t>(SCREEN_CX)] == kSentinel);
    LATTER_CHECK(fix.pixels[static_cast<size_t>(SCREEN_H - 1) * SCREEN_W + static_cast<size_t>(SCREEN_CX)] == kSentinel);
  }

  // 4. Live Weather Clock Face renders unified Day gold (kChromeDayGold) & Night Ice Blue (kChromeNightBlue)
  {
    auto &ws = weather_state();
    ws.temperature = 64.0f;
    ws.condition = "clear-night";
    ws.sun_state = "below_horizon";
    fix.ctx.weather_sim_opt = "clear_night";
    fix.ctx.now.year = 2026;
    fix.ctx.now.month = 12;
    fix.ctx.now.day_of_month = 8;
    fix.ctx.now.hour = 21;
    fix.ctx.now.minute = 42;
    fix.ctx.now.timestamp = 1796794920LL;
    fix.ctx.now_ms = 95000U;

    const UiColor want_night = map_panel_color(kChromeNightBlue);
    const UiColor want_day = map_panel_color(kChromeDayGold);

    fix.fill(0U);
    frame_base_begin();
    render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::LiveWeather), ClockRenderMode::ActiveApp);
    int night_ice_hits = 0;
    for (int y = SCREEN_CY; y < SCREEN_H - 12; ++y) {
      for (int x = SCREEN_CX - SCREEN_W / 3; x <= SCREEN_CX + SCREEN_W / 3; ++x) {
        if (x < 0 || x >= SCREEN_W) continue;
        int r = 0, g = 0, b = 0;
        decode_px(fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)], r, g, b);
        if (std::abs(r - static_cast<int>(want_night.r)) <= 18 &&
            std::abs(g - static_cast<int>(want_night.g)) <= 18 &&
            std::abs(b - static_cast<int>(want_night.b)) <= 18) {
          ++night_ice_hits;
        }
      }
    }
    LATTER_CHECK(night_ice_hits > 12);

    ws.condition = "sunny";
    ws.sun_state = "above_horizon";
    fix.ctx.weather_sim_opt = "sunny_day";
    fix.fill(0U);
    frame_base_begin();
    render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::LiveWeather), ClockRenderMode::ActiveApp);
    int day_gold_hits = 0;
    for (int y = SCREEN_CY; y < SCREEN_H - 12; ++y) {
      for (int x = SCREEN_CX - SCREEN_W / 3; x <= SCREEN_CX + SCREEN_W / 3; ++x) {
        if (x < 0 || x >= SCREEN_W) continue;
        int r = 0, g = 0, b = 0;
        decode_px(fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)], r, g, b);
        if (std::abs(r - static_cast<int>(want_day.r)) <= 18 &&
            std::abs(g - static_cast<int>(want_day.g)) <= 18 &&
            std::abs(b - static_cast<int>(want_day.b)) <= 22) {
          ++day_gold_hits;
        }
      }
    }
    LATTER_CHECK(day_gold_hits > 12);
    fix.ctx.weather_sim_opt = "live";

    // 4b. Sunset stale-provider lag: cond stays "sunny" while sun_state flips above_horizon -> below_horizon.
    // Home memoization must invalidate on is_night change and both Home & Weather -> Current must render night accent.
    ws.condition = "sunny";
    ws.sun_state = "above_horizon";
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_home_page(fix.surf, fix.ctx);
    const auto home_day_snap = fix.pixels;

    ws.sun_state = "below_horizon";
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_home_page(fix.surf, fix.ctx);
    int home_sunset_ice = 0;
    const int wy_lo = std::max<int>(0, layout().home_weather_y - 24);
    const int wy_hi = std::min<int>(SCREEN_H - 1, layout().home_weather_y + 24);
    for (int y = wy_lo; y <= wy_hi; ++y) {
      for (int x = SCREEN_CX - SCREEN_W / 3; x <= SCREEN_CX + SCREEN_W / 3; ++x) {
        if (x < 0 || x >= SCREEN_W) continue;
        int r = 0, g = 0, b = 0;
        decode_px(fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)], r, g, b);
        if (std::abs(r - static_cast<int>(want_night.r)) <= 18 &&
            std::abs(g - static_cast<int>(want_night.g)) <= 18 &&
            std::abs(b - static_cast<int>(want_night.b)) <= 18) {
          ++home_sunset_ice;
        }
      }
    }
    LATTER_CHECK(home_sunset_ice > 12);
    LATTER_CHECK(fix.pixels != home_day_snap);

    rs.nav.sky_weather_subpage = 0;
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_weather_page(fix.surf, fix.ctx);
    int wx_sunset_ice = 0;
    for (int y = SCREEN_H / 4; y < (SCREEN_H * 3) / 4; ++y) {
      for (int x = SCREEN_CX - SCREEN_W / 3; x <= SCREEN_CX + SCREEN_W / 3; ++x) {
        if (x < 0 || x >= SCREEN_W) continue;
        int r = 0, g = 0, b = 0;
        decode_px(fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)], r, g, b);
        if (std::abs(r - static_cast<int>(want_night.r)) <= 18 &&
            std::abs(g - static_cast<int>(want_night.g)) <= 18 &&
            std::abs(b - static_cast<int>(want_night.b)) <= 18) {
          ++wx_sunset_ice;
        }
      }
    }
    LATTER_CHECK(wx_sunset_ice > 12);
  }

  // 5. Dedicated Hail/Sleet renders crisp specular ice pellets & Thunderstorm flash brightens storm clouds
  {
    fix.fill(0U);
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 96000U, "hail", true,
                                    0.5, 0, 0, 0.0f, 0.0f, false);
    int hail_bright = 0;
    for (uint16_t raw : fix.pixels) {
      int r = 0, g = 0, b = 0;
      decode_px(raw, r, g, b);
      if (r >= 200 && g >= 220 && b >= 240) ++hail_bright;
    }
    LATTER_CHECK(hail_bright > 20);

    // Thunderstorm: sample calm non-flash frame then advance across first flash window (next_flash_ms = t0 + 850 + 260)
    auto sum_upper_luma = [&]() -> uint64_t {
      uint64_t s = 0U;
      const int y_lim = SCREEN_H / 3;
      for (int y = 8; y < y_lim; ++y) {
        for (int x = 8; x < SCREEN_W - 8; x += 2) {
          int r = 0, g = 0, b = 0;
          decode_px(fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)], r, g, b);
          s += static_cast<uint64_t>(r + g + b);
        }
      }
      return s;
    };
    evict_registered_psram_caches();
    fix.fill(0U);
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 120000U, "lightning-rainy", true,
                                    0.5, 0, 0, 0.0f, 0.0f, false);
    const uint64_t storm_dark = sum_upper_luma();
    uint64_t storm_peak = storm_dark;
    for (uint32_t t = 120850U; t <= 121450U; t += 40U) {
      fix.fill(0U);
      frame_base_begin();
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, t, "lightning-rainy", true,
                                      0.5, 0, 0, 0.0f, 0.0f, false);
      storm_peak = std::max(storm_peak, sum_upper_luma());
    }
    LATTER_CHECK(storm_peak > storm_dark + (static_cast<uint64_t>(SCREEN_W) * SCREEN_H));
  }

  // 6. D-133 opaque fluffy-bottom clouds: visible night body, scalloped non-flat bottoms & Moon/Sun occlusion
  {
    const int cel_x = layout().celestial_x;
    const int cel_y = layout().celestial_y;
    const int canopy_y1 = (SCREEN_H * 45) / 100;

    // 6a. Night Partly Cloudy renders a clearly visible cloud body well above the dark night sky
    // with non-flat scalloped lower puff relief (zero flat LCL bottom cut).
    fix.fill(0U);
    reset_clip_y_band();
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 122000U, "partlycloudy", true,
                                    0.5, cel_x, cel_y, 0.0f, 0.0f, false);
    auto px_luma = [&](int x, int y) -> int {
      int r = 0, g = 0, b = 0;
      decode_px(fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)], r, g, b);
      return r + g + b;
    };
    size_t night_body_px = 0U;
    for (int y = 0; y <= canopy_y1; ++y) {
      for (int x = 0; x < SCREEN_W; ++x) {
        const int lum = px_luma(x, y);
        if (lum >= 55 && lum <= 320) ++night_body_px;
      }
    }
    LATTER_CHECK(night_body_px >= static_cast<size_t>(SCREEN_W * SCREEN_H) / 45U);

    int min_bot_y = SCREEN_H;
    int max_bot_y = -1;
    int cloud_cols = 0;
    for (int x = 8; x < SCREEN_W - 8; ++x) {
      for (int y = canopy_y1; y >= 4; --y) {
        const int l0 = px_luma(x, y);
        const int l1 = px_luma(x, y - 1);
        const int l2 = px_luma(x, y - 2);
        if (l0 >= 55 && l0 <= 320 && l1 >= 55 && l1 <= 320 && l2 >= 55 && l2 <= 320) {
          min_bot_y = std::min(min_bot_y, y);
          max_bot_y = std::max(max_bot_y, y);
          ++cloud_cols;
          break;
        }
      }
    }
    LATTER_CHECK(cloud_cols >= SCREEN_W / 4);
    LATTER_CHECK(max_bot_y - min_bot_y >= std::max<int>(6, SCREEN_H / 40));

    // 6b. Banded 155 s transit sweeps verify opaque clouds periodically occlude both Moon and Sun
    // while cleanly revealing them again in clear sky gaps.
    auto patch_luma_3x3 = [&](int cx_p, int cy_p) -> int {
      int sum = 0;
      for (int oy = -1; oy <= 1; ++oy) {
        const int py = std::clamp(cy_p + oy, 0, SCREEN_H - 1);
        for (int ox = -1; ox <= 1; ++ox) {
          const int px = std::clamp(cx_p + ox, 0, SCREEN_W - 1);
          sum += px_luma(px, py);
        }
      }
      return sum;
    };

    const int band_lo = std::max<int>(0, cel_y - 4);
    const int band_hi = std::min<int>(SCREEN_H - 1, cel_y + 4);
    uint32_t sweep_ms = 123000U;
    int min_moon_luma = 1000000;
    int max_moon_luma = 0;
    for (int step = 0; step < 450; ++step) {
      sweep_ms += 350U;
      set_clip_y_band(band_lo, band_hi);
      frame_base_begin();
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, sweep_ms, "partlycloudy", true,
                                      0.5, cel_x, cel_y, 0.0f, 0.0f, true);
      const int lum = patch_luma_3x3(cel_x, cel_y);
      min_moon_luma = std::min(min_moon_luma, lum);
      max_moon_luma = std::max(max_moon_luma, lum);
    }
    reset_clip_y_band();
    LATTER_CHECK(max_moon_luma >= 9 * 380);
    LATTER_CHECK(min_moon_luma * 100 <= max_moon_luma * 52);

    int min_sun_luma = 1000000;
    int max_sun_luma = 0;
    for (int step = 0; step < 450; ++step) {
      sweep_ms += 350U;
      set_clip_y_band(band_lo, band_hi);
      frame_base_begin();
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, sweep_ms, "partlycloudy", false,
                                      0.5, cel_x, cel_y, 0.0f, 0.0f, true);
      const int lum = patch_luma_3x3(cel_x, cel_y);
      min_sun_luma = std::min(min_sun_luma, lum);
      max_sun_luma = std::max(max_sun_luma, lum);
    }
    reset_clip_y_band();
    LATTER_CHECK(max_sun_luma >= 9 * 640);
    LATTER_CHECK(min_sun_luma * 100 <= max_sun_luma * 72);

    // 6c. Full 150 s wind-cycle check: single-belt staggered cumulus clouds never stack vertically into
    // two co-moving upper/lower rows (every column's opaque cumulus body span stays <= 26% SCREEN_H;
    // luma >= 150 isolates opaque cumulus bodies >= 183 from faint <= 136 high-altitude cirrus wisps).
    const int max_single_cloud_span = (SCREEN_H * 26) / 100;
    size_t checked_cloud_cols = 0U;
    for (int step = 0; step < 450; ++step) {
      sweep_ms += 350U;
      if ((step % 30) != 0) {
        set_clip_y_band(0, 1);
        frame_base_begin();
        render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, sweep_ms, "partlycloudy", true,
                                        0.5, cel_x, cel_y, 0.0f, 0.0f, false);
        continue;
      }
      reset_clip_y_band();
      fix.fill(0U);
      frame_base_begin();
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, sweep_ms, "partlycloudy", true,
                                      0.5, cel_x, cel_y, 0.0f, 0.0f, false);
      for (int x = 8; x < SCREEN_W - 8; ++x) {
        int col_min_y = SCREEN_H;
        int col_max_y = -1;
        for (int y = 4; y <= canopy_y1; ++y) {
          const int l0 = px_luma(x, y);
          const int l1 = px_luma(x, y - 1);
          const int l2 = px_luma(x, y - 2);
          if (l0 >= 150 && l0 <= 360 && l1 >= 150 && l1 <= 360 && l2 >= 150 && l2 <= 360) {
            col_min_y = std::min(col_min_y, y - 2);
            col_max_y = std::max(col_max_y, y);
          }
        }
        if (col_max_y >= col_min_y) {
          ++checked_cloud_cols;
          LATTER_CHECK((col_max_y - col_min_y) <= max_single_cloud_span);
        }
      }
    }
    LATTER_CHECK(checked_cloud_cols >= static_cast<size_t>(SCREEN_W) * 4U);
    reset_clip_y_band();
  }

  // 7. Cloud-composite cache sub-pixel hit + banded clip isolation + sub-pixel AA snowfall
  {
    evict_registered_psram_caches();
    fix.fill(0U);
    reset_clip_y_band();
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 290000U, "rainy", false,
                                    0.5, 0, 0, 0.0f, 0.0f, false);
    const std::vector<uint16_t> rain_t0 = fix.pixels;

    // 20 ms later: cloud integer pose stays cached while rain streaks advance smoothly
    fix.fill(0U);
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 290020U, "rainy", false,
                                    0.5, 0, 0, 0.0f, 0.0f, false);
    LATTER_CHECK(fix.pixels != rain_t0);

    // Banded render from cached cloud composite preserves out-of-band sentinels
    fix.fill(kSentinel);
    frame_base_begin();
    set_clip_y_band(band_y0, band_y1);
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 290035U, "rainy", false,
                                    0.5, 0, 0, 0.0f, 0.0f, false);
    reset_clip_y_band();
    LATTER_CHECK(fix.pixels[static_cast<size_t>(SCREEN_CX)] == kSentinel);
    LATTER_CHECK(fix.pixels[static_cast<size_t>(SCREEN_H - 1) * SCREEN_W + static_cast<size_t>(SCREEN_CX)] == kSentinel);

    // Sub-pixel AA snowfall updates anti-aliased edge weights cleanly across a 12 ms fractional step
    fix.fill(0U);
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 291000U, "snowy", true,
                                    0.5, 0, 0, 0.0f, 0.0f, false);
    const std::vector<uint16_t> snow_t0 = fix.pixels;

    fix.fill(0U);
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 291012U, "snowy", true,
                                    0.5, 0, 0, 0.0f, 0.0f, false);
    LATTER_CHECK(fix.pixels != snow_t0);

    // 8. D-135: Wu AA clip-band isolation, live sub-pixel per-frame cloud motion, celestial lighting & canopy ceilings
    const int cel_x = layout().celestial_x;
    const int cel_y = layout().celestial_y;
    for (const char *cond_aa : {"pouring", "hail", "windy"}) {
      fix.fill(kSentinel);
      frame_base_begin();
      set_clip_y_band(band_y0, band_y1);
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 292000U, cond_aa, false,
                                      0.5, cel_x, cel_y, 0.0f, 0.0f, true);
      reset_clip_y_band();
      LATTER_CHECK(fix.pixels[static_cast<size_t>(SCREEN_CX)] == kSentinel);
      LATTER_CHECK(fix.pixels[static_cast<size_t>(SCREEN_H - 1) * SCREEN_W + static_cast<size_t>(SCREEN_CX)] == kSentinel);
    }

    // Live sub-pixel Q4 cloud motion: every consecutive 34 ms step advances smoothly (zero 8 Hz freezing
    // or integer-pixel stalls) while preserving lower sky rows below the cloud belt.
    evict_registered_psram_caches();
    fix.fill(0U);
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 293000U, "cloudy", false,
                                    0.5, 0, 0, 0.0f, 0.0f, false);
    std::vector<uint16_t> cl_prev = fix.pixels;
    const std::vector<uint16_t> cl_t0 = cl_prev;
    int cl_moved = 0;
    for (int step = 1; step <= 3; ++step) {
      fix.fill(0U);
      frame_base_begin();
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy,
                                      293000U + static_cast<uint32_t>(step) * 34U, "cloudy", false,
                                      0.5, 0, 0, 0.0f, 0.0f, false);
      if (fix.pixels != cl_prev) ++cl_moved;
      cl_prev = fix.pixels;
    }
    LATTER_CHECK(cl_moved == 3);
    const size_t bot_probe = static_cast<size_t>((SCREEN_H * 82) / 100) * SCREEN_W + static_cast<size_t>(SCREEN_CX);
    LATTER_CHECK(fix.pixels[bot_probe] == cl_t0[bot_probe]);

    fix.fill(0U);
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 293500U, "partlycloudy", false,
                                    0.5, cel_x, cel_y, 0.0f, 0.0f, true);
    std::vector<uint16_t> pc_prev = fix.pixels;
    const std::vector<uint16_t> pc_t0 = pc_prev;
    int pc_moved = 0;
    for (int step = 1; step <= 3; ++step) {
      fix.fill(0U);
      frame_base_begin();
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy,
                                      293500U + static_cast<uint32_t>(step) * 34U, "partlycloudy", false,
                                      0.5, cel_x, cel_y, 0.0f, 0.0f, true);
      if (fix.pixels != pc_prev) ++pc_moved;
      pc_prev = fix.pixels;
    }
    LATTER_CHECK(pc_moved == 3);
    LATTER_CHECK(fix.pixels[bot_probe] == pc_t0[bot_probe]);

    // Celestial-aware dual-ray cloud lighting (D-135):
    // At the exact same cloud pose (same timestamp, New Moon so halo stays tiny), shifting the
    // celestial light source from far-left to far-right shifts cloud billow illumination in the
    // center sky cleanly from left-lit to right-lit, while canonical non-celestial clouds match
    // left-side lighting on the far-right sky (zero flipped right-lit clouds).
    {
      const int left_cel_x = std::max<int>(16, SCREEN_W / 10);
      const int right_cel_x = SCREEN_W - left_cel_x;
      const int probe_y0 = 4;
      const int probe_y1 = (SCREEN_H * 36) / 100;
      const int mid_x0 = (SCREEN_W * 32) / 100;
      const int mid_x1 = (SCREEN_W * 68) / 100;
      const int mid_split = SCREEN_W / 2;

      auto measure_lr_bias = [&](int lx, bool show_cel, int x_lo, int x_hi, int x_mid,
                                 std::vector<uint16_t> *out_snap = nullptr) -> int64_t {
        fix.fill(0U);
        frame_base_begin();
        render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 293900U, "partlycloudy", true,
                                        0.0, lx, cel_y, 0.0f, 0.0f, show_cel);
        if (out_snap != nullptr) *out_snap = fix.pixels;
        int64_t sum_l = 0, sum_r = 0;
        for (int y = probe_y0; y <= probe_y1; ++y) {
          for (int x = x_lo; x <= x_hi; ++x) {
            int r = 0, g = 0, b = 0;
            decode_px(fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)], r, g, b);
            const int lum = r + g + b;
            if (x < x_mid) sum_l += lum;
            else sum_r += lum;
          }
        }
        return sum_l - sum_r;
      };

      std::vector<uint16_t> left_lit_px, no_cel_px;
      const int64_t bias_left_src = measure_lr_bias(left_cel_x, true, mid_x0, mid_x1, mid_split, &left_lit_px);
      const int64_t bias_right_src = measure_lr_bias(right_cel_x, true, mid_x0, mid_x1, mid_split);
      (void)measure_lr_bias(0, false, mid_x0, mid_x1, mid_split, &no_cel_px);
      // Shifting the light source from left to right must shift illumination rightward (bias_left_src > bias_right_src)
      LATTER_CHECK(bias_left_src > bias_right_src);
      // Far to the right of a left celestial orb (x >= 55% W), celestial lighting settles to canonical upper-left
      int right_zone_diffs = 0;
      const int rx_lo = (SCREEN_W * 55) / 100;
      for (int y = probe_y0; y <= probe_y1; ++y) {
        for (int x = rx_lo; x < SCREEN_W - 16; ++x) {
          if (left_lit_px[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)] !=
              no_cel_px[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)]) {
            ++right_zone_diffs;
          }
        }
      }
      LATTER_CHECK(right_zone_diffs == 0);
    }

    // Night rain propagates provable dark canopy ceiling (<= 140) even with show_celestial=true; sunny day stays 256
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 294000U, "rainy", true,
                                    0.5, cel_x, cel_y, 0.0f, 0.0f, true);
    LATTER_CHECK(backdrop_max_lum_q8() <= 140);
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 294032U, "sunny", false,
                                    0.5, cel_x, cel_y, 0.0f, 0.0f, true);
    LATTER_CHECK(backdrop_max_lum_q8() == 256);

    // Trajectory-aware blue-noise rain anti-wave & anti-clumping regression (D-135):
    // stepping pouring rain across 48 frames (34 ms = 1.63 s, past full drop wrap/respawn cycles)
    // must keep drops distributed across all vertical thirds and horizontal quarters without dense
    // vertical-strip pile-ups while preserving the dark-night backdrop ceiling.
    evict_registered_psram_caches();
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 295000U, "pouring", true,
                                    0.5, cel_x, cel_y, 0.0f, 0.0f, false);
    const std::vector<uint16_t> pour_base = fix.pixels;
    int all_thirds_frames = 0;
    int balanced_horiz_frames = 0;
    int unclumped_frames = 0;
    const int rain_y0 = (SCREEN_H * 44) / 100;
    const int rain_y1 = (SCREEN_H * 76) / 100;
    const int rain_x0 = 16;
    const int rain_x1 = SCREEN_W - 16;
    const int rain_w = std::max<int>(16, rain_x1 - rain_x0);
    for (int f_i = 1; f_i <= 48; ++f_i) {
      fix.fill(0U);
      frame_base_begin();
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy,
                                      295000U + static_cast<uint32_t>(f_i) * 34U, "pouring", true,
                                      0.5, cel_x, cel_y, 0.0f, 0.0f, false);
      LATTER_CHECK(backdrop_max_lum_q8() <= 140);
      int third_diffs[3] = {0, 0, 0};
      const int y_t1 = SCREEN_H / 3;
      const int y_t2 = (SCREEN_H * 2) / 3;
      for (int y = 8; y < SCREEN_H - 8; y += 2) {
        const int t = (y < y_t1) ? 0 : ((y < y_t2) ? 1 : 2);
        const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
        for (int x = 8; x < SCREEN_W - 8; x += 2) {
          if (fix.pixels[row + static_cast<size_t>(x)] != pour_base[row + static_cast<size_t>(x)]) {
            third_diffs[t]++;
          }
        }
      }
      if (third_diffs[0] > 0 && third_diffs[1] > 0 && third_diffs[2] > 0) {
        ++all_thirds_frames;
      }

      // Isolate pure rain streak pixels in the cloud-free / mist-free middle band [44%..76% H]
      int q_hits[4] = {0, 0, 0, 0};
      int strip_hits[128]{};
      const int strip_cnt = std::clamp<int>(rain_w / 12, 4, 128);
      int total_rain_px = 0;
      for (int y = rain_y0; y <= rain_y1; y += 2) {
        const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
        for (int x = rain_x0; x < rain_x1; ++x) {
          int r = 0, g = 0, b = 0;
          decode_px(fix.pixels[row + static_cast<size_t>(x)], r, g, b);
          if (r + g + b >= 84) {
            ++total_rain_px;
            const int rel_x = x - rain_x0;
            const int q = std::clamp<int>((rel_x * 4) / rain_w, 0, 3);
            q_hits[q]++;
            const int sb = std::clamp<int>((rel_x * strip_cnt) / rain_w, 0, strip_cnt - 1);
            strip_hits[sb]++;
          }
        }
      }
      if (q_hits[0] > 0 && q_hits[1] > 0 && q_hits[2] > 0 && q_hits[3] > 0) {
        ++balanced_horiz_frames;
      }
      int max_strip = 0;
      for (int sb = 0; sb < strip_cnt; ++sb) max_strip = std::max(max_strip, strip_hits[sb]);
      if (total_rain_px < 40 || max_strip * 100 <= total_rain_px * 40) {
        ++unclumped_frames;
      }
    }
    LATTER_CHECK(all_thirds_frames >= 42);
    LATTER_CHECK(balanced_horiz_frames >= 38);
    LATTER_CHECK(unclumped_frames >= 44);

#if LATTER_FB_PPA
    if constexpr (kSkyCacheActiveSlots >= 2) {
      evict_registered_psram_caches();
      const size_t px_count = static_cast<size_t>(SCREEN_W) * static_cast<size_t>(SCREEN_H);
      auto *raw_fb = static_cast<uint16_t *>(ui_psram_aligned_calloc(px_count + 32U, sizeof(uint16_t)));
      LATTER_CHECK(raw_fb != nullptr);
      uint16_t *unaligned_fb = raw_fb + 8;  // +16 B TLSF-like offset
      uint16_t *saved_fb = active_frame_buf16();
      active_frame_buf16() = unaligned_fb;
      ppa_host_mock_reset();
      frame_base_begin();
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 297000U, "cloudy", false,
                                      0.5, 0, 0, 0.0f, 0.0f, false);
      LATTER_CHECK(ppa_host_mock_stats().blend_calls > 0U);
      const uint16_t bot_ref = unaligned_fb[bot_probe];
      // Subsequent 34 ms frames reuse the phase-matched static sky base via hardware PPA Blend
      // while blitting sub-pixel clouds cleanly above bot_probe.
      for (int s = 1; s <= 4; ++s) {
        ppa_host_mock_reset();
        frame_base_begin();
        render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy,
                                        297000U + static_cast<uint32_t>(s) * 34U, "cloudy", false,
                                        0.5, 0, 0, 0.0f, 0.0f, false);
        LATTER_CHECK(ppa_host_mock_stats().blend_calls > 0U);
        LATTER_CHECK(unaligned_fb[bot_probe] == bot_ref);
      }
      active_frame_buf16() = saved_fb;
      ui_psram_free(raw_fb);
    }
#endif

    // 9. Centered-cloud Moon occlusion zero-bleed regression (D-133, D-135):
    // Comparing Full Moon (moon_cycle=0.5) vs New Moon (moon_cycle=0.0) at identical timestamps
    // with show_celestial=true keeps cloud poses, w_right_u8 lighting, and perimeter fringe
    // bit-identical so any pixel difference inside an opaque cumulus core proves lunar bleed-through.
    {
      const int lr = layout().lunar_r;
      const int disc_r = std::max<int>(6, lr - 3);
      const int disc_r2 = disc_r * disc_r;
      const int bx0 = std::max<int>(0, cel_x - disc_r - 2);
      const int bx1 = std::min<int>(SCREEN_W - 1, cel_x + disc_r + 2);
      const int by0 = std::max<int>(0, cel_y - disc_r - 2);
      const int by1 = std::min<int>(SCREEN_H - 1, cel_y + disc_r + 2);
      const int bw = bx1 - bx0 + 1;
      const int bh = by1 - by0 + 1;
      std::vector<uint16_t> full_patch(static_cast<size_t>(bw) * static_cast<size_t>(bh), 0U);
      std::vector<uint16_t> new_patch(static_cast<size_t>(bw) * static_cast<size_t>(bh), 0U);
      auto px_lum = [&](uint16_t raw) -> int {
        int r = 0, g = 0, b = 0;
        decode_px(raw, r, g, b);
        return r + g + b;
      };

      uint32_t occ_ms = 300000U;
      auto verify_night_moon_occlusion = [&](const char *cond_name, int steps, int sample_stride, int min_heavy_pct) {
        int clear_frames = 0;
        int heavy_eclipse_frames = 0;
        int checked_eclipse_frames = 0;
        int bad_eclipse_frames = 0;
        for (int step = 0; step < steps; ++step) {
          occ_ms += 500U;
          if ((step % sample_stride) != 0) {
            set_clip_y_band(0, 1);
            frame_base_begin();
            render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, occ_ms, cond_name, true,
                                            0.5, cel_x, cel_y, 0.0f, 0.0f, true);
            continue;
          }
          set_clip_y_band(by0, by1);
          frame_base_begin();
          render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, occ_ms, cond_name, true,
                                          0.5, cel_x, cel_y, 0.0f, 0.0f, true);
          for (int y = by0; y <= by1; ++y) {
            std::memcpy(full_patch.data() + static_cast<size_t>(y - by0) * static_cast<size_t>(bw),
                        fix.pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(bx0),
                        static_cast<size_t>(bw) * sizeof(uint16_t));
          }

          // Re-render at identical occ_ms with New Moon (0.0) so s_sky_phase_s and cloud pose stay frozen
          frame_base_begin();
          render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, occ_ms, cond_name, true,
                                          0.0, cel_x, cel_y, 0.0f, 0.0f, true);
          for (int y = by0; y <= by1; ++y) {
            std::memcpy(new_patch.data() + static_cast<size_t>(y - by0) * static_cast<size_t>(bw),
                        fix.pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(bx0),
                        static_cast<size_t>(bw) * sizeof(uint16_t));
          }

          int total_disc_px = 0;
          int uncovered_px = 0;
          int occluded_px = 0;
          int exact_zero_bleed_px = 0;
          for (int y = by0 + 2; y <= by1 - 2; ++y) {
            const int dy = y - cel_y;
            for (int x = bx0 + 2; x <= bx1 - 2; ++x) {
              const int dx = x - cel_x;
              if (dx * dx + dy * dy > disc_r2) continue;
              ++total_disc_px;
              const size_t idx = static_cast<size_t>(y - by0) * static_cast<size_t>(bw) + static_cast<size_t>(x - bx0);
              const int lf = px_lum(full_patch[idx]);
              const int ln = px_lum(new_patch[idx]);
              if (lf >= 260 && (lf - ln) >= 120) ++uncovered_px;
              // Cumulus-occluded pixel (excludes uncovered Moon & cirrus wisps which keep lf - ln >= 140,
              // while catching both 0-bleed opaque cores and any semi-transparent opacity_q8 < 250 cloud).
              if (lf < 340 && (lf - ln) <= 72) {
                ++occluded_px;
                if (full_patch[idx] == new_patch[idx]) ++exact_zero_bleed_px;
              }
            }
          }
          if (total_disc_px > 0 && uncovered_px * 100 >= total_disc_px * 70) ++clear_frames;
          if (total_disc_px > 0 && occluded_px * 100 >= total_disc_px * min_heavy_pct) ++heavy_eclipse_frames;
          if (total_disc_px > 0 && occluded_px * 100 >= total_disc_px * 45) {
            ++checked_eclipse_frames;
            if (exact_zero_bleed_px * 100 < occluded_px * 70) ++bad_eclipse_frames;
          }
        }
        reset_clip_y_band();
        LATTER_CHECK(clear_frames > 0);
        LATTER_CHECK(heavy_eclipse_frames > 0);
        LATTER_CHECK(checked_eclipse_frames > 0);
        LATTER_CHECK(bad_eclipse_frames == 0);
      };

      verify_night_moon_occlusion("partlycloudy", 310, 2, 85);
      verify_night_moon_occlusion("windy", 68, 1, 45);
    }

    // 10. Multi-endian SWAR parity (modes 1..4) across band-tiled clouds, rain streaks, and horizon mist.
    {
      const int saved_mode = active_frame_endian_mode();
      std::vector<uint16_t> ref_rgb565(static_cast<size_t>(SCREEN_W) * static_cast<size_t>(SCREEN_H), 0U);
      auto render_rain_decoded = [&](int mode, std::vector<uint16_t> &out_raw) {
        evict_registered_psram_caches();
        fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
        fix.fill(0U);
        reset_clip_y_band();
        dirty_band().mark_full();
        (void)dirty_band().begin_frame(PageId::HOME, 0, 0xFFFFU, true);
        frame_base_begin();
        render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, 72000U, "pouring", false,
                                        0.5, 0, 0, 0.0f, 0.0f, false);
        for (size_t i = 0U; i < fix.pixels.size(); ++i) {
          out_raw[i] = decode_hw_rgb565_raw(fix.pixels[i]);
        }
      };
      render_rain_decoded(1, ref_rgb565);
      std::vector<uint16_t> cmp_rgb565(ref_rgb565.size(), 0U);
      for (int mode : {2, 3, 4}) {
        render_rain_decoded(mode, cmp_rgb565);
        int mismatches = 0;
        for (size_t i = 0U; i < ref_rgb565.size(); ++i) {
          if (ref_rgb565[i] != cmp_rgb565[i]) ++mismatches;
        }
        LATTER_CHECK(mismatches == 0);
      }
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, saved_mode > 0 ? saved_mode : 1);
      sky_base_cache_drop();
    }
  }

  rs.hw_usb_connected = prev_usb;
  evict_registered_psram_caches();
}

void test_d128_weather_polish_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Current Conditions vertical geometry across all 9 canonical panels.
  for (const auto &p : kAllNinePanels) {
    const auto ly = compute_panel_layout(
        p.w, p.h, p.round, p.wearable, p.ppi, p.corner_r, p.view_scale_pct, p.stationary);
    const auto cyg = compute_weather_current_y_geom(
        p.w, p.h, p.round, p.wearable, p.ppi, p.corner_r, p.view_scale_pct, p.stationary);
    LATTER_CHECK(cyg.band_top < cyg.temp_y && cyg.temp_y < cyg.cond_y &&
                 cyg.cond_y < cyg.hilo_y && cyg.hilo_y < cyg.tele_y &&
                 cyg.tele_y < cyg.band_bot);
    LATTER_CHECK(cyg.gap_tc >= 4 && cyg.gap_ch >= 4 && cyg.gap_ht >= 4);
    const int max_gap = dp_px_for(36, ly.scale_milli);
    LATTER_CHECK(cyg.gap_tc <= max_gap && cyg.gap_ch <= max_gap && cyg.gap_ht <= max_gap);
    if (p.w == 360 && p.h == 360) {
      LATTER_CHECK(cyg.gap_tc >= 8 && cyg.gap_ch >= 8 && cyg.gap_ht >= 6);
    }
  }

  // 2. Forecast vertical tightening & wide-column balance across all 9 canonical panels.
  for (const auto &p : kAllNinePanels) {
    const auto ly = compute_panel_layout(
        p.w, p.h, p.round, p.wearable, p.ppi, p.corner_r, p.view_scale_pct, p.stationary);
    const auto fg = compute_weather_forecast_geom(
        p.w, p.h, p.round, p.ppi, p.corner_r, p.view_scale_pct, p.stationary);
    if ((p.w == 320 && p.h == 480) || (p.w == 720 && p.h == 720)) {
      LATTER_CHECK(fg.fc_step_y <= dp_px_for(58, ly.scale_milli));
    }
    if (p.w == 410 && p.h == 502) LATTER_CHECK(fg.fc_step_y == 62);
    if (p.w == 466 && p.h == 466) LATTER_CHECK(fg.fc_step_y == 49);
    if (p.w == 480 && p.h == 480) LATTER_CHECK(fg.fc_step_y == 57);
    if (fg.show_cond) {
      LATTER_CHECK(fg.cond_max_w >= dp_px_for(78, ly.scale_milli) &&
                   fg.cond_max_w <= dp_px_for(116, ly.scale_milli));
      LATTER_CHECK(fg.bar_w >= dp_px_for(28, ly.scale_milli));
    }
  }

  // 3. Sun Arc vertical lift & bezel safety across all 9 canonical panels.
  for (const auto &p : kAllNinePanels) {
    const auto ly = compute_panel_layout(
        p.w, p.h, p.round, p.wearable, p.ppi, p.corner_r, p.view_scale_pct, p.stationary);
    const auto sg = compute_weather_sun_geom(
        p.w, p.h, p.round, p.wearable, p.ppi, p.corner_r, p.view_scale_pct, p.stationary);
    LATTER_CHECK(sg.arc_cy - sg.arc_r >= sg.band_top + dp_px_for(12, ly.scale_milli));
    LATTER_CHECK(sg.rise_set_y <= sg.band_bot);
    LATTER_CHECK(sg.arc_cy < sg.status_y && sg.status_y < sg.tele_y && sg.tele_y < sg.rise_set_y);
    LATTER_CHECK(is_inside_bezel_for(
        p.w / 2 - sg.arc_r - sg.ew_off, sg.arc_cy, p.w, p.h, p.round, p.wearable, 4, p.corner_r));
    LATTER_CHECK(is_inside_bezel_for(
        p.w / 2 + sg.arc_r + sg.ew_off, sg.arc_cy, p.w, p.h, p.round, p.wearable, 4, p.corner_r));
    const int d45 = (sg.arc_r * 707) / 1000;
    LATTER_CHECK(is_inside_bezel_for(
        p.w / 2 - d45, sg.arc_cy - d45, p.w, p.h, p.round, p.wearable, 4, p.corner_r));
    LATTER_CHECK(is_inside_bezel_for(
        p.w / 2 + d45, sg.arc_cy - d45, p.w, p.h, p.round, p.wearable, 4, p.corner_r));
    if (p.w == 320 && p.h == 480) {
      LATTER_CHECK((sg.arc_cy - sg.arc_r - sg.band_top) <= 56);
    }
  }

  // 4. Rendered Current Conditions horizontal pixel-centering & subpage smoke checks.
  HostSurfaceFixture fix{};
  populate_rich_host_state(fix.ctx);
  auto &rs = runtime_state();
  auto &ws = weather_state();
  auto &prefs = persisted_prefs();
  auto &ac = area_ctx_state();

  prefs.weather_app_background = false;
  prefs.weather_background = false;
  ac.wallpaper_url.clear();
  ws.epoch = 1U;
  ws.rev = 1U;
  ws.temperature = 48.0f;
  ws.condition = "sunny";
  ws.high = 62.0f;
  ws.low = 41.0f;
  ws.humidity = 55.0f;
  ws.wind_speed = 8.0f;
  ws.wind_bearing = 315.0f;
  ws.sun_state = "above_horizon";
  ws.moon_phase = "waxing_gibbous";
  ws.forecast_5d =
      R"([{"d":"Sun","c":"sunny","h":62,"l":41},{"d":"Mon","c":"sunny","h":64,"l":43},)"
      R"({"d":"Tue","c":"sunny","h":61,"l":40},{"d":"Wed","c":"sunny","h":65,"l":44},)"
      R"({"d":"Fri","c":"sunny","h":63,"l":42}])";

  auto render_subpage = [&](int sub) {
    rs.nav.gui_page = PageId::WEATHER;
    rs.nav.sky_weather_subpage = sub;
    fix.fill(0U);
    backdrop_active() = false;
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::WEATHER, sub, 0xFFFFU, true);
    frame_base_begin();
    frame_hits().clear();
    render_active_page(fix.surf, fix.ctx);
  };

  auto check_band_centered = [&](const char *label, int y0, int y1, int expected_dx = 0) {
    const int cy0 = std::max(0, y0);
    const int cy1 = std::min(SCREEN_H - 1, y1);
    int min_x = SCREEN_W;
    int max_x = -1;
    for (int y = cy0; y <= cy1; ++y) {
      const size_t row_off = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
      for (int x = 0; x < SCREEN_W; ++x) {
        if (fix.pixels[row_off + static_cast<size_t>(x)] != 0U) {
          if (x < min_x) min_x = x;
          if (x > max_x) max_x = x;
        }
      }
    }
    const int mid_x = (min_x + max_x) / 2;
    const int err = std::abs((mid_x - SCREEN_CX) - expected_dx);
    if (!(min_x < max_x && err <= 3)) {
      std::fprintf(stderr,
                   "[D-128 CENTER FAIL] %s (%dx%d): y=[%d,%d] x=[%d,%d] mid=%d cx=%d exp_dx=%d err=%d\n",
                   label, SCREEN_W, SCREEN_H, cy0, cy1, min_x, max_x, mid_x, SCREEN_CX, expected_dx, err);
    }
    LATTER_CHECK(min_x < max_x && err <= 3);
  };

  render_subpage(0);
  const auto ly = layout();
  const auto cyg = compute_weather_current_y_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0,
      LATTER_PANEL_PPI, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  const int mid_tc = (cyg.temp_y + cyg.cond_y) / 2;
  const int mid_ch = (cyg.cond_y + cyg.hilo_y) / 2;
  const int mid_ht = (cyg.hilo_y + cyg.tele_y) / 2;
  const float deg_r = std::max(5.0f, static_cast<float>(kAutoFonts.time) * 0.092f);
  const float deg_th = std::max(2.0f, deg_r * 0.34f);
  const float deg_outer_r = deg_r + 0.5f * deg_th;
  const float deg_gap = std::max(2.5f, deg_r * 0.48f);
  const int deg_ext = static_cast<int>(std::lround(deg_gap + 2.0f * deg_outer_r));
  const int expected_temp_dx = (deg_ext - (deg_ext * 45) / 100) / 2;
  check_band_centered("header", ly.hdr_y - kAutoFonts.small / 2 - 2,
                      std::min(cyg.band_top - 1, ly.hdr_y + kAutoFonts.small / 2 + 2));
  check_band_centered("temp", cyg.band_top, mid_tc - 1, expected_temp_dx);
  check_band_centered("cond", mid_tc + 1, mid_ch - 1);
  check_band_centered("hilo", mid_ch + 1, mid_ht - 1);
  check_band_centered("tele", mid_ht + 1, cyg.band_bot);

  auto count_band_nz = [&](int y0, int y1) -> size_t {
    size_t nz = 0U;
    const int cy0 = std::max(0, y0);
    const int cy1 = std::min(SCREEN_H - 1, y1);
    for (int y = cy0; y <= cy1; ++y) {
      const size_t row_off = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
      for (int x = 0; x < SCREEN_W; ++x) {
        if (fix.pixels[row_off + static_cast<size_t>(x)] != 0U) ++nz;
      }
    }
    return nz;
  };

  render_subpage(1);
  LATTER_CHECK(count_band_nz(cyg.band_top, cyg.band_bot) > 200U);
  render_subpage(2);
  LATTER_CHECK(count_band_nz(cyg.band_top, cyg.band_bot) > 200U);
  render_subpage(3);
  LATTER_CHECK(count_band_nz(cyg.band_top, cyg.band_bot) > 200U);

  // 5. D-129 lunar LUT & font invariants.
  LATTER_CHECK(kLunarAlbedo256[0][0] >= 80U && kLunarAlbedo256[0][255] >= 80U &&
               kLunarAlbedo256[255][0] >= 80U && kLunarAlbedo256[255][255] >= 80U);
  uint8_t lut_min = 255U, lut_max = 0U;
  for (int y = 48; y < 208; ++y) {
    for (int x = 48; x < 208; ++x) {
      const uint8_t v = kLunarAlbedo256[y][x];
      if (v < lut_min) lut_min = v;
      if (v > lut_max) lut_max = v;
    }
  }
  LATTER_CHECK(lut_min >= 80U && lut_max <= 250U && (static_cast<int>(lut_max) - static_cast<int>(lut_min)) >= 120);
  for (const auto &p : kAllNinePanels) {
    const auto af = compute_auto_font_sizes(
        UiDisplaySpec{p.w, p.h, p.ppi, p.round, p.corner_r, p.view_scale_pct, p.stationary});
    LATTER_CHECK(af.home_weather > af.date && af.home_weather <= af.ambient_date);
  }

  reset_runtime_state();
}

void test_weather_sky_psram_eviction_uaf_guard_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  struct ScopedHostPsramSim {
    ~ScopedHostPsramSim() {
      set_host_psram_low_headroom_for_test(false);
      set_host_psram_fail_allocs_for_test(0);
      flush_host_psram_quarantine_for_test();
    }
  } sim_guard{};

  HostSurfaceFixture fix{};
  populate_rich_host_state(fix.ctx);
  fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, 1);
  auto &rs = runtime_state();
  rs.hw_usb_connected = true;
  rs.nav.display_power_state = 0;

  auto render_sky_frame = [&](const std::string &cond, bool is_night, uint32_t now_ms) {
    fix.fill(0U);
    reset_clip_y_band();
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, now_ms, cond, is_night,
                                    0.45, layout().celestial_x, layout().celestial_y,
                                    0.05f, -0.04f, true);
    size_t non_black = 0U;
    for (size_t i = 0U; i < fix.pixels.size(); i += 7U) {
      if (fix.pixels[i] != 0U) ++non_black;
    }
    LATTER_CHECK(non_black > 64U);
  };

  // 1. Standby wake + low PSRAM headroom: ensures ensure_sky_cache_slot_buf_() heavy eviction
  //    never frees a WeatherParticleEngine pointer held across blit_or_bake_sky_base().
  const char *const kConds[] = {
      "rainy", "pouring", "lightning-rainy", "snowy", "hail", "windy", "clear-night",
  };
  uint32_t t_ms = 626000U;
  for (const char *cond_c : kConds) {
    const std::string cond(cond_c);
    evict_registered_psram_caches();
    flush_host_psram_quarantine_for_test();
    set_host_psram_low_headroom_for_test(true);

    // Frame 1 (cold sky base under low headroom) + Frame 2 (warm sky base)
    render_sky_frame(cond, true, t_ms);
    flush_host_psram_quarantine_for_test();
    t_ms += 52U;
    render_sky_frame(cond, true, t_ms);
    flush_host_psram_quarantine_for_test();
    t_ms += 52U;
  }

  // Step lightning-rainy through pre-glow and active bolt strike under low headroom
  set_host_psram_low_headroom_for_test(true);
  evict_registered_psram_caches();
  flush_host_psram_quarantine_for_test();
  render_sky_frame("lightning-rainy", true, 1000U);
  flush_host_psram_quarantine_for_test();
  render_sky_frame("lightning-rainy", true, 1900U);
  flush_host_psram_quarantine_for_test();
  render_sky_frame("lightning-rainy", true, 2200U);
  flush_host_psram_quarantine_for_test();
  set_host_psram_low_headroom_for_test(false);

  // 2. Transient OOM full-eviction retry (exercises both evict_heavy_psram_caches() AND
  //    evict_registered_psram_caches() inside ensure_sky_cache_slot_buf_() on all 9 geometries,
  //    including 32 MB P4 where LATTER_PSRAM_MB >= 16).
  evict_registered_psram_caches();
  render_sky_frame("lightning-rainy", true, 5000U);
  render_sky_frame("lightning-rainy", true, 5900U);
  sky_base_cache_drop();
  flush_host_psram_quarantine_for_test();

  set_host_psram_fail_allocs_for_test(2);
  render_sky_frame("lightning-rainy", true, 6200U);
  set_host_psram_fail_allocs_for_test(0);
  flush_host_psram_quarantine_for_test();

  render_sky_frame("lightning-rainy", true, 6252U);
  flush_host_psram_quarantine_for_test();

  evict_registered_psram_caches();
  reset_runtime_state();
}

void test_pocket_s3_perf_and_stagger_regressions_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Headroom-gated prepare_online_art_psram_if_cold():
  //    Under healthy PSRAM headroom, cold art fetch must NOT evict heavy or light caches (e.g. cloud bank).
  //    Under low headroom, the 3-tier ladder runs and reclaims both heavy and light caches.
  {
    static int s_probe_heavy = 0;
    static int s_probe_light = 0;
    auto probe_heavy = +[]() noexcept { ++s_probe_heavy; };
    auto probe_light = +[]() noexcept { ++s_probe_light; };
    (void)register_psram_cache_evictor(probe_heavy, true);
    (void)register_psram_cache_evictor(probe_light, false);

    s_probe_heavy = 0;
    s_probe_light = 0;
    set_host_psram_low_headroom_for_test(false);
    prepare_online_art_psram_if_cold(false);
    LATTER_CHECK(s_probe_heavy == 0 && s_probe_light == 0);

    set_host_psram_low_headroom_for_test(true);
    prepare_online_art_psram_if_cold(false);
#if LATTER_PSRAM_MB < 16
    LATTER_CHECK(s_probe_heavy >= 1 && s_probe_light >= 1);
#else
    LATTER_CHECK(s_probe_heavy == 0 && s_probe_light == 0);
#endif
    set_host_psram_low_headroom_for_test(false);
  }

  // 2. Volumetric VA (Nebula & Solaris) angular LUT + separable CPU upscale + Mode-2 big-endian S3 parity.
  {
    HostSurfaceFixture fix{};
    const int saved_endian = active_frame_endian_mode();
    SystemTakeoverState st{};
    st.cx = SCREEN_CX;
    st.cy = SCREEN_CY;
    st.now_ms = 80000U;
    st.va_active = true;
    st.theme_primary = UiColor{0x5A, 0x9C, 0xC8};
    st.col_white = UiColor{255, 255, 255};
    st.col_solaris_gold = UiColor{255, 220, 30};

    auto decode_frame = [&](int mode, std::vector<uint16_t> &out) {
      out.resize(fix.pixels.size());
      for (size_t i = 0U; i < fix.pixels.size(); ++i) {
        out[i] = (mode == 2) ? decode_hw_rgb565_mode<2>(fix.pixels[i])
                             : ((mode == 3) ? decode_hw_rgb565_mode<3>(fix.pixels[i])
                                            : decode_hw_rgb565_mode<1>(fix.pixels[i]));
      }
    };

    uint32_t seq_base_ms = 200000U;
    for (const char *prof : {"nebula", "solaris"}) {
      st.va_visual_profile_opt = prof;
      for (int stage = 0; stage < 4; ++stage) {
        st.va_vad_active = (stage == 1);
        st.va_status_text = (stage == 2) ? "Thinking..." : ((stage == 3) ? "Responding..." : "Listening...");
        st.va_tts_received = (stage == 3);

        auto render_mode_sequence = [&](int mode, std::vector<uint16_t> &out) {
          release_va_overlay_buffers();
          fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
          // Jump > 350 ms so gap_reset zeroes static VA accumulators deterministically, then step 4 frames
          seq_base_ms += 1000U;
          for (int step = 0; step < 4; ++step) {
            st.now_ms = seq_base_ms + static_cast<uint32_t>(step) * 60U;
            fix.fill(0U);
            frame_base_begin();
            render_voice_assistant_overlay(fix.surf, st);
          }
          decode_frame(mode, out);
        };

        std::vector<uint16_t> ref_m1;
        render_mode_sequence(1, ref_m1);
        size_t lit = 0U;
        for (size_t i = 0U; i < ref_m1.size(); i += 7U) {
          if (ref_m1[i] != 0U) ++lit;
        }
        LATTER_CHECK(lit > 64U);

        // Render Mode 2 (big-endian SPI S3) and Mode 3 (BR-swapped) and verify bit-exact decoded parity
        for (int mode : {2, 3}) {
          std::vector<uint16_t> cmp;
          render_mode_sequence(mode, cmp);
#if !LATTER_FB_PPA
          LATTER_CHECK(cmp == ref_m1);
#else
          size_t cmp_lit = 0U;
          for (size_t i = 0U; i < cmp.size(); i += 7U) {
            if (cmp[i] != 0U) ++cmp_lit;
          }
          LATTER_CHECK(cmp_lit > 64U);
#endif
        }
      }
    }
    active_frame_endian_mode() = saved_endian;
    release_va_overlay_buffers();
  }

  // 3. Cross-call relative-x0 glass corner cache & narrow-rim inline blend parity across shifted orbs and size switches.
  {
    HostSurfaceFixture fix{};
    const int saved_endian = active_frame_endian_mode();
    const UiColor bg_c{28, 44, 70};
    const UiColor rim_c{214, 228, 250};
    const UiColor fill_c{16, 22, 34};

    for (int mode : {1, 2, 3}) {
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
      const uint16_t bg_hw = encode_hw_rgb565(bg_c);
      struct Box { int x, y, w, h; float rad, rad_in; };
      const Box seq[] = {
          {24, 30, 55, 55, 27.5f, 26.5f},   // Orb 1 (populates 55x55 corner cache)
          {92, 30, 55, 55, 27.5f, 26.5f},   // Orb 2 (cross-call x0-shifted cache hit)
          {160, 44, 55, 55, 27.5f, 26.5f},  // Orb 3 (cross-call x0+y0-shifted cache hit)
          {40, 120, 160, 44, 22.0f, 21.0f}, // Wide pill (invalidates cache key cleanly)
          {220, 30, 55, 55, 27.5f, 26.5f},  // Back to 55x55 orb (re-populates cleanly)
      };
      for (const Box &b : seq) {
        if (b.x + b.w > SCREEN_W || b.y + b.h > SCREEN_H) continue;
        fix.fill(bg_hw);
        dirty_band() = DirtyBandTracker{};
        (void)dirty_band().begin_frame(PageId::HOME, 0, 0U, true);
        frame_base_begin();
        fill_round_rect_glass(fix.surf, b.x, b.y, b.w, b.h, b.rad, rim_c, 148, 86, 1);
        fill_round_rect_glass(fix.surf, b.x + 1, b.y + 1, b.w - 2, b.h - 2, b.rad_in, fill_c, 118, 82, 0);
        const std::vector<uint16_t> ref_two_pass = fix.pixels;

        fix.fill(bg_hw);
        frame_base_begin();
        fill_round_rect_glass_rimmed(fix.surf, b.x, b.y, b.w, b.h, b.rad, rim_c, 148, 86, fill_c, 118, 82, b.rad_in);
        LATTER_CHECK(fix.pixels == ref_two_pass);
      }
    }
    active_frame_endian_mode() = saved_endian;
  }

  // 4. Staggered cold cloud baking: Frame 1 draws complete sky & flags pending, dock-only clipped
  //    band preserves pending flag, and Frames 2..4 settle bit-exact with non-staggered full bake.
  {
    HostSurfaceFixture fix{};
    populate_rich_host_state(fix.ctx);
    auto &rs = runtime_state();
    const bool prev_usb = rs.hw_usb_connected;
    rs.hw_usb_connected = true;
    fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, 1);
    const int cel_x = layout().celestial_x;
    const int cel_y = layout().celestial_y;
    const uint32_t t0 = 412000U;

    // Settle battery-fade & parallax EMA state so this suite is 100% order-independent.
    set_cloud_bake_stagger_for_test(false);
    reset_clip_y_band();
    for (uint32_t warm = 0U; warm < 32U; ++warm) {
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy,
                                      t0 - 4000U + warm * 60U, "sunny", false,
                                      0.5, cel_x, cel_y, 0.0f, 0.0f, true);
    }

    // Non-staggered reference at t0
    weather_cloud_cache_drop();
    sky_base_cache_drop();
    reset_clip_y_band();
    fix.fill(0U);
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, t0, "partlycloudy", false,
                                    0.5, cel_x, cel_y, 0.0f, 0.0f, true);
    LATTER_CHECK(!weather_cloud_bake_pending());
    const std::vector<uint16_t> full_ref = fix.pixels;

    // Cold staggered sequence at identical t0 (frozen sky phase)
    weather_cloud_cache_drop();
    set_cloud_bake_stagger_for_test(true);
    fix.fill(0U);
    frame_base_begin();
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, t0, "partlycloudy", false,
                                    0.5, cel_x, cel_y, 0.0f, 0.0f, true);
    LATTER_CHECK(weather_cloud_bake_pending());
    size_t f1_lit = 0U;
    for (size_t i = 0U; i < fix.pixels.size(); i += 13U) {
      if (fix.pixels[i] != 0U) ++f1_lit;
    }
    LATTER_CHECK(f1_lit > 64U);

    // Dock-only clipped band below calm clouds must NOT bake sprites or clear weather_cloud_bake_pending()
    frame_base_begin();
    set_clip_y_band(SCREEN_H - 36, SCREEN_H - 1);
    render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, t0, "partlycloudy", false,
                                    0.5, cel_x, cel_y, 0.0f, 0.0f, true);
    LATTER_CHECK(weather_cloud_bake_pending());
    reset_clip_y_band();

    // Frames 2..4 finish baking remaining 3 cumulus + 1 cirrus archetypes and converge bit-exact
    int settled_frame = 0;
    for (int f = 2; f <= 5; ++f) {
      fix.fill(0U);
      frame_base_begin();
      render_weather_motion_wallpaper(fix.surf, fix.ctx.cx, fix.ctx.cy, t0, "partlycloudy", false,
                                      0.5, cel_x, cel_y, 0.0f, 0.0f, true);
      if (!weather_cloud_bake_pending()) {
        settled_frame = f;
        break;
      }
    }
    LATTER_CHECK(settled_frame == 4);
    LATTER_CHECK(fix.pixels == full_ref);

    // Dropping cloud cache clears pending flag cleanly
    weather_cloud_cache_drop();
    LATTER_CHECK(!weather_cloud_bake_pending());
    set_cloud_bake_stagger_for_test(false);
    rs.hw_usb_connected = prev_usb;
    sky_base_cache_drop();
  }

  // 4. Camera sub-ROI (zoom_q8, pan_x_q8, pan_y_q8) blitter crop across all 9 geometries
  {
    HostSurfaceFixture fix{};
    reset_clip_rect();
    constexpr int kSrcW = 64;
    constexpr int kSrcH = 64;
    auto pack565 = [](uint8_t r, uint8_t g, uint8_t b) constexpr noexcept -> uint16_t {
      return static_cast<uint16_t>(((r & 0xF8U) << 8) | ((g & 0xFCU) << 3) | (b >> 3));
    };
    const uint16_t c_tl = pack565(240, 32, 32);
    const uint16_t c_tr = pack565(32, 220, 48);
    const uint16_t c_bl = pack565(32, 64, 240);
    const uint16_t c_br = pack565(240, 220, 32);
    std::vector<uint16_t> src(static_cast<size_t>(kSrcW * kSrcH), 0U);
    for (int y = 0; y < kSrcH; ++y) {
      for (int x = 0; x < kSrcW; ++x) {
        const bool right = (x >= kSrcW / 2);
        const bool bottom = (y >= kSrcH / 2);
        src[static_cast<size_t>(y * kSrcW + x)] =
            bottom ? (right ? c_br : c_bl) : (right ? c_tr : c_tl);
      }
    }
    const CameraRect dst{SCREEN_CX - 32, SCREEN_CY - 32, 64, 64};

    // 2.0x zoom (zoom_q8 = 512) panned hard top-left -> center pixel comes from top-left red quadrant
    fix.fill(0U);
    LATTER_CHECK(blit_rgb565_fitted_frame(
        fix.surf, src.data(), kSrcW, kSrcH, dst, /*fill=*/true, /*clip_round_bezel=*/false,
        /*zoom_q8=*/512U, /*pan_x_q8=*/-32768, /*pan_y_q8=*/-32768));
    const uint16_t got_tl = fix.pixels[static_cast<size_t>(SCREEN_CY) * SCREEN_W + SCREEN_CX];
    LATTER_CHECK(got_tl == encode_hw_rgb565_raw(c_tl));

    // 2.0x zoom (zoom_q8 = 512) panned hard bottom-right -> center pixel comes from bottom-right yellow quadrant
    fix.fill(0U);
    LATTER_CHECK(blit_rgb565_fitted_frame(
        fix.surf, src.data(), kSrcW, kSrcH, dst, /*fill=*/true, /*clip_round_bezel=*/false,
        /*zoom_q8=*/512U, /*pan_x_q8=*/32768, /*pan_y_q8=*/32768));
    const uint16_t got_br = fix.pixels[static_cast<size_t>(SCREEN_CY) * SCREEN_W + SCREEN_CX];
    LATTER_CHECK(got_br == encode_hw_rgb565_raw(c_br));
    LATTER_CHECK(got_tl != got_br);
  }

  reset_runtime_state();
}

}  // namespace

void run_ui_weather_sky_tests() {
  test_additive_cold_boot_sky_and_celestial_d085();
  test_weather_forecast_and_music_lyrics_invariants_9geom();
  test_tiered_psram_evictor_and_lunar_disc_shading();
  test_volumetric_weather_sky_engine_d107_9geom();
  test_d128_weather_polish_9geom();
  test_weather_sky_psram_eviction_uaf_guard_9geom();
  test_pocket_s3_perf_and_stagger_regressions_9geom();
}

}  // namespace latter_test
