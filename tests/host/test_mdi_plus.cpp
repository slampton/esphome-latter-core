#include "test_harness.h"

#include <cstring>

namespace latter_test {

namespace {

bool ends_with(std::string_view sv, std::string_view suffix) noexcept {
  return sv.size() >= suffix.size() && sv.substr(sv.size() - suffix.size()) == suffix;
}

size_t count_nonzero_pixels(const std::vector<uint16_t> &px) noexcept {
  size_t cnt = 0;
  for (uint16_t v : px) {
    if (v != 0U) ++cnt;
  }
  return cnt;
}

void test_icon_provider_contract_and_state_resolver() {
  using namespace latter_ui;
  using namespace latter_core;

  // Item 5 Foundation: Provider-agnostic dispatch seam in ui_mdi.h
  static_assert(mdi_icon_hash("mdi:lightbulb") == mdi_icon_hash("lightbulb"));
  static_assert(mdi_icon_hash("MDI:light-bulb") == mdi_icon_hash("lightbulb"));
  static_assert(mdi_icon_hash("mdi-lightbulb") != mdi_icon_hash("lightbulb"));
  LATTER_CHECK(has_icon("mdi:lightbulb"));
  LATTER_CHECK(has_icon("mdi:lightbulb-outline"));
  LATTER_CHECK(!has_icon("mdi:definitely-not-a-real-icon-xyz"));

  int span_count = 0;
  LATTER_CHECK(rasterize_icon_fn("mdi:home", 32, 32, 24,
                                 [&](int x0, int x1, int, uint8_t a) {
                                   if (x1 > x0 && a > 0) ++span_count;
                                 }));
  LATTER_CHECK(span_count > 0);

  auto raw_emit = [](void *u, int x0, int x1, int, uint8_t a) {
    if (x1 > x0 && a > 0) ++(*static_cast<int *>(u));
  };
  int raw_spans = 0;
  LATTER_CHECK(rasterize_icon("mdi:cog", 32, 32, 24, raw_emit, &raw_spans));
  LATTER_CHECK(raw_spans > 0);
  LATTER_CHECK(!rasterize_icon("mdi:nonexistent-icon-xyz", 32, 32, 24, raw_emit, &raw_spans));

  // Large tablet/wall-panel MDI icon (> 128 px ceiling) + PSRAM cache eviction drop/rebuild
  int large_spans = 0;
  LATTER_CHECK(rasterize_icon("mdi:weather-sunny", 100, 100, 180, raw_emit, &large_spans));
  LATTER_CHECK(large_spans > 20);
  mdi_raster_cache_drop();
  int rebuilt_spans = 0;
  LATTER_CHECK(rasterize_icon("mdi:weather-sunny", 100, 100, 180, raw_emit, &rebuilt_spans));
  LATTER_CHECK(rebuilt_spans == large_spans);

  // Direct span-list view hit/miss/eviction + render_mdi_icon parity across endian modes 1..4
  const MdiSpanListView sv_miss = get_mdi_raster_spans("mdi:weather-sunny", 36);
  LATTER_CHECK(sv_miss.spans != nullptr && sv_miss.count > 0);
  const MdiSpanListView sv_hit = get_mdi_raster_spans("mdi:weather-sunny", 36);
  LATTER_CHECK(sv_hit.spans == sv_miss.spans && sv_hit.count == sv_miss.count);
  const MdiSpanListView sv_bad = get_mdi_raster_spans("mdi:nonexistent-icon-xyz", 36);
  LATTER_CHECK(sv_bad.spans == nullptr && sv_bad.count == 0);
  mdi_raster_cache_drop();
  const MdiSpanListView sv_rebuilt = get_mdi_raster_spans("mdi:weather-sunny", 36);
  LATTER_CHECK(sv_rebuilt.spans != nullptr && sv_rebuilt.count == sv_miss.count);
  {
    HostSurfaceFixture fix{};
    const int saved_endian = active_frame_endian_mode();
    for (int mode : {1, 2, 3, 4}) {
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
      fix.fill(0U);
      render_mdi_icon(fix.surf, "mdi:weather-sunny", SCREEN_CX, SCREEN_CY, 36, UiColor{255, 220, 100}, true);
      LATTER_CHECK(count_nonzero_pixels(fix.pixels) > 20U);
      const std::vector<uint16_t> first_draw = fix.pixels;
      fix.fill(0U);
      render_mdi_icon(fix.surf, "mdi:weather-sunny", SCREEN_CX, SCREEN_CY, 36, UiColor{255, 220, 100}, true);
      LATTER_CHECK(fix.pixels == first_draw);
    }
    active_frame_endian_mode() = saved_endian;
  }

  // Item 2: resolve_state_mdi_slug() across all states and edge cases
  char buf[96]{};

  // state == 1 (on/active): upgrades "-outline" -> solid base when pair exists
  LATTER_CHECK(resolve_state_mdi_slug("mdi:lightbulb-outline", 1, buf, sizeof(buf)) == "mdi:lightbulb");
  LATTER_CHECK(resolve_state_mdi_slug("mdi:shield-home-outline", 1, buf, sizeof(buf)) == "mdi:shield-home");
  LATTER_CHECK(resolve_state_mdi_slug("mdi:lightbulb", 1, buf, sizeof(buf)) == "mdi:lightbulb");
  LATTER_CHECK(resolve_state_mdi_slug("mdi:fan", 1, buf, sizeof(buf)) == "mdi:fan");
  LATTER_CHECK(resolve_state_mdi_slug("mdi:nonexistent-outline", 1, buf, sizeof(buf)) == "mdi:nonexistent-outline");

  // state == 0 (off/inactive): downgrades solid -> "-outline" when pair exists
  LATTER_CHECK(resolve_state_mdi_slug("mdi:lightbulb", 0, buf, sizeof(buf)) == "mdi:lightbulb-outline");
  LATTER_CHECK(resolve_state_mdi_slug("mdi:shield-home", 0, buf, sizeof(buf)) == "mdi:shield-home-outline");
  LATTER_CHECK(resolve_state_mdi_slug("mdi:lightbulb-outline", 0, buf, sizeof(buf)) == "mdi:lightbulb-outline");
  // No outline pair for mdi:fan -> preserved unchanged
  LATTER_CHECK(!has_mdi_icon("mdi:fan-outline"));
  LATTER_CHECK(resolve_state_mdi_slug("mdi:fan", 0, buf, sizeof(buf)) == "mdi:fan");
  // Buffer safety: nullptr or undersized capacity falls back cleanly to original slug
  LATTER_CHECK(resolve_state_mdi_slug("mdi:lightbulb", 0, nullptr, 0U) == "mdi:lightbulb");
  LATTER_CHECK(resolve_state_mdi_slug("mdi:lightbulb", 0, buf, 10U) == "mdi:lightbulb");

  // state == -1 (stateless/route) and state == 2 (unavailable): unchanged
  LATTER_CHECK(resolve_state_mdi_slug("mdi:lightbulb", -1, buf, sizeof(buf)) == "mdi:lightbulb");
  LATTER_CHECK(resolve_state_mdi_slug("mdi:lightbulb-outline", -1, buf, sizeof(buf)) == "mdi:lightbulb-outline");
  LATTER_CHECK(resolve_state_mdi_slug("mdi:lightbulb", 2, buf, sizeof(buf)) == "mdi:lightbulb");
  LATTER_CHECK(resolve_state_mdi_slug("mdi:lightbulb-outline", 2, buf, sizeof(buf)) == "mdi:lightbulb-outline");

  // Empty slug
  LATTER_CHECK(resolve_state_mdi_slug("", 0, buf, sizeof(buf)).empty());
  LATTER_CHECK(resolve_state_mdi_slug("", 1, buf, sizeof(buf)).empty());
}

void test_all_builtin_route_icons_solid() {
  using namespace latter_ui;
  using namespace latter_core;

  // Verify every canonical route in kShortcutRoutes plus SETTINGS_ROOT resolves to a valid solid icon.
  size_t route_count = 0;
  for (const auto &spec : kShortcutRoutes) {
    const std::string_view slug(ui::route_icon_slug(spec.id));
    LATTER_CHECK(!slug.empty());
    LATTER_CHECK(has_mdi_icon(slug));
    LATTER_CHECK(!ends_with(slug, "-outline"));
    ++route_count;
  }
  LATTER_CHECK(route_count >= 63U);
  {
    const std::string_view settings_slug(ui::route_icon_slug(RouteId::SETTINGS_ROOT));
    LATTER_CHECK(settings_slug == "mdi:cog");
    LATTER_CHECK(has_mdi_icon(settings_slug));
  }

  // Verify exact Studio ROUTE_PREVIEW_ICONS 1:1 solid parity for all unified routes.
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::MUSIC_LIBRARY)) == "mdi:music-box");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::MUSIC_INFO)) == "mdi:information");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::CAMERAS_GRID)) == "mdi:view-grid");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::APP_TIME)) == "mdi:clock");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::APP_CLOCK)) == "mdi:clock");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::TIME_CLOCK)) == "mdi:clock");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::TIME_STOPWATCH)) == "mdi:timer");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::TOOLS_STOPWATCH)) == "mdi:timer");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::APP_TOOLS)) == "mdi:view-grid");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::SETTINGS_DISPLAY)) == "mdi:brightness-6");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::SETTINGS_INTERFACE)) == "mdi:apps");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::SETTINGS_AUDIO)) == "mdi:volume-high");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::SETTINGS_POWER)) == "mdi:power-sleep");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::SETTINGS_PRESENCE)) == "mdi:bluetooth-connect");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::SETTINGS_SYSTEM)) == "mdi:cog");
  LATTER_CHECK(std::string_view(ui::route_icon_slug(RouteId::SETTINGS_INFO)) == "mdi:information");

  // Verify solid fallback icons exist in the baked catalog.
  LATTER_CHECK(has_mdi_icon("mdi:map-marker"));
  LATTER_CHECK(has_mdi_icon("mdi:compass"));
  LATTER_CHECK(has_mdi_icon("mdi:clock"));
  LATTER_CHECK(has_mdi_icon("mdi:timer"));
  LATTER_CHECK(has_mdi_icon("mdi:cog"));
  LATTER_CHECK(has_mdi_icon("mdi:skip-next-circle"));
}

void test_shortcut_record_parsing_and_ui_sig() {
  using namespace latter_ui;
  using namespace latter_core;

  // Compact JSON shortcut record parsing: reject legacy pipe-delimited records; minimal JSON defaults to GLASS + DEFAULT
  {
    ShortcutItem bad{};
    LATTER_CHECK(!parse_shortcut_record("route|app:music||Music||0|-1", bad));
    LATTER_CHECK(!parse_shortcut_record("entity|light.desk|toggle|Desk Lamp|mdi:lightbulb|1|1", bad));
    LATTER_CHECK(!parse_shortcut_record("route|app:music||Music||0|-1|glass|default", bad));
    LATTER_CHECK(!parse_shortcut_record("route|app:music||Music||0|-1||||||||", bad));

    ShortcutItem r15{};
    LATTER_CHECK(parse_shortcut_record(R"({"k":"route","t":"app:music","l":"Music"})", r15));
    LATTER_CHECK(r15.kind == ShortcutKind::ROUTE && r15.route_id == RouteId::APP_MUSIC);
    LATTER_CHECK(r15.badge_style == ShortcutBadgeStyle::GLASS);
    LATTER_CHECK(r15.accent == ShortcutAccent::DEFAULT);

    ShortcutItem e15{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"entity","t":"light.desk","a":"toggle","l":"Desk Lamp","i":"mdi:lightbulb","cf":1,"s":1})",
        e15));
    LATTER_CHECK(e15.kind == ShortcutKind::ENTITY && e15.confirm && e15.state == 1);
    LATTER_CHECK(e15.badge_style == ShortcutBadgeStyle::GLASS);
    LATTER_CHECK(e15.accent == ShortcutAccent::DEFAULT);
  }

  // JSON route & entity records across all badge_style & accent combinations
  struct AccentCase {
    const char *token;
    ShortcutAccent expected;
  };
  static constexpr AccentCase kAccents[] = {
      {"", ShortcutAccent::DEFAULT},
      {"default", ShortcutAccent::DEFAULT},
      {"primary", ShortcutAccent::PRIMARY},
      {"gold", ShortcutAccent::GOLD},
      {"green", ShortcutAccent::GREEN},
      {"red", ShortcutAccent::RED},
      {"orange", ShortcutAccent::ORANGE},
      {"GOLD", ShortcutAccent::GOLD},
      {"unknown_color", ShortcutAccent::DEFAULT},
  };
  for (const auto &tc : kAccents) {
    ShortcutItem r9{};
    const std::string rec =
        std::string(R"({"k":"route","t":"weather:moon","l":"Moon","bs":"inverted","ac":")") + tc.token + "\"}";
    LATTER_CHECK(parse_shortcut_record(rec, r9));
    LATTER_CHECK(r9.kind == ShortcutKind::ROUTE && r9.route_id == RouteId::WEATHER_MOON);
    LATTER_CHECK(r9.badge_style == ShortcutBadgeStyle::INVERTED);
    LATTER_CHECK(r9.accent == tc.expected);

    ShortcutItem e9{};
    const std::string erec =
        std::string(R"({"k":"entity","t":"script.sos","a":"turn_on","l":"Emergency","i":"mdi:bell-ring","cf":1,"s":0,"bs":"glass","ac":")") +
        tc.token + "\"}";
    LATTER_CHECK(parse_shortcut_record(erec, e9));
    LATTER_CHECK(e9.kind == ShortcutKind::ENTITY && e9.confirm && e9.state == 0);
    LATTER_CHECK(e9.badge_style == ShortcutBadgeStyle::GLASS);
    LATTER_CHECK(e9.accent == tc.expected);
  }

  // Case-insensitive inverted & entity state = 2 (unavailable)
  {
    ShortcutItem e_inv{};
    LATTER_CHECK(parse_shortcut_record(
        R"({"k":"entity","t":"light.porch","a":"toggle","l":"Porch","i":"mdi:lightbulb","s":2,"bs":"INVERTED","ac":"orange"})",
        e_inv));
    LATTER_CHECK(e_inv.state == 2);
    LATTER_CHECK(e_inv.badge_style == ShortcutBadgeStyle::INVERTED);
    LATTER_CHECK(e_inv.accent == ShortcutAccent::ORANGE);
  }

  // compute_shortcuts_ui_sig() must change whenever badge_style or accent mutates
  {
    ShortcutsState st{};
    st.epoch = 10U;
    st.rev = 2U;
    ShortcutItem d0{};
    d0.kind = ShortcutKind::ROUTE;
    d0.route_id = RouteId::APP_MUSIC;
    d0.target = "app:music";
    d0.label = "Music";
    st.dock_items.push_back(d0);

    ShortcutItem p0{};
    p0.kind = ShortcutKind::ENTITY;
    p0.target = "light.desk";
    p0.action = "toggle";
    p0.label = "Desk";
    p0.icon = "mdi:lightbulb";
    p0.state = 1;
    st.pinned_items.push_back(p0);

    const uint32_t sig_base = compute_shortcuts_ui_sig(st);

    st.dock_items[0].badge_style = ShortcutBadgeStyle::INVERTED;
    const uint32_t sig_dock_inv = compute_shortcuts_ui_sig(st);
    LATTER_CHECK(sig_dock_inv != sig_base);

    st.dock_items[0].accent = ShortcutAccent::GOLD;
    const uint32_t sig_dock_gold = compute_shortcuts_ui_sig(st);
    LATTER_CHECK(sig_dock_gold != sig_dock_inv && sig_dock_gold != sig_base);

    st.dock_items[0].badge_style = ShortcutBadgeStyle::GLASS;
    st.dock_items[0].accent = ShortcutAccent::DEFAULT;
    LATTER_CHECK(compute_shortcuts_ui_sig(st) == sig_base);

    st.pinned_items[0].badge_style = ShortcutBadgeStyle::INVERTED;
    const uint32_t sig_pin_inv = compute_shortcuts_ui_sig(st);
    LATTER_CHECK(sig_pin_inv != sig_base);

    st.pinned_items[0].accent = ShortcutAccent::RED;
    const uint32_t sig_pin_red = compute_shortcuts_ui_sig(st);
    LATTER_CHECK(sig_pin_red != sig_pin_inv && sig_pin_red != sig_base);
  }

  // HibernateSnapshot TLV cold-boot slot round-trip preserves badge_style & accent
  {
    reset_hibernate_snapshot_for_test();
    auto &sc = shortcuts_state();
    sc.clear();
    sc.epoch = 50U;
    sc.rev = 1U;
    sc.dock_configured = true;
    sc.live_received = true;

    ShortcutItem src_route{};
    src_route.kind = ShortcutKind::ROUTE;
    src_route.route_id = RouteId::APP_WEATHER;
    src_route.target = "app:weather";
    src_route.label = "Weather";
    src_route.badge_style = ShortcutBadgeStyle::INVERTED;
    src_route.accent = ShortcutAccent::GOLD;
    sc.dock_items.push_back(src_route);

    ShortcutItem src_ent{};
    src_ent.kind = ShortcutKind::ENTITY;
    src_ent.target = "script.goodnight";
    src_ent.action = "turn_on";
    src_ent.label = "Goodnight";
    src_ent.icon = "mdi:weather-night";
    src_ent.confirm = true;
    src_ent.state = 1;
    src_ent.badge_style = ShortcutBadgeStyle::INVERTED;
    src_ent.accent = ShortcutAccent::ORANGE;
    sc.dock_items.push_back(src_ent);

    LATTER_CHECK(save_hibernate_snapshot());
    sc.clear();
    LATTER_CHECK(load_hibernate_snapshot_if_cold());
    LATTER_CHECK(sc.dock_items.size() == 2U);
    const auto &out_r = sc.dock_items[0];
    LATTER_CHECK(out_r.badge_style == ShortcutBadgeStyle::INVERTED);
    LATTER_CHECK(out_r.accent == ShortcutAccent::GOLD);
    LATTER_CHECK(!out_r.confirm);

    const auto &out_e = sc.dock_items[1];
    LATTER_CHECK(out_e.confirm);
    LATTER_CHECK(out_e.badge_style == ShortcutBadgeStyle::INVERTED);
    LATTER_CHECK(out_e.accent == ShortcutAccent::ORANGE);
    // D-085: snapshot unpacks entity shortcuts neutral (-1) until live HA shortcuts arrive.
    LATTER_CHECK(out_e.state == -1);
    reset_hibernate_snapshot_for_test();
  }
}

void test_outline_solid_helpers_and_5geom_shortcut_rendering() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};

  // 1. Verify resolve_state_mdi_slug("mdi:lightbulb", 1 vs 0) renders distinct solid vs outline glyphs
  {
    char slug_buf[64]{};
    fix.fill(0U);
    render_mdi_icon(
        fix.surf, resolve_state_mdi_slug("mdi:lightbulb", 1, slug_buf, sizeof(slug_buf)),
        fix.ctx.cx, fix.ctx.cy, 40, fix.ctx.col_gold, false);
    const std::vector<uint16_t> px_on = fix.pixels;
    const size_t cnt_on = count_nonzero_pixels(px_on);

    fix.fill(0U);
    render_mdi_icon(
        fix.surf, resolve_state_mdi_slug("mdi:lightbulb", 0, slug_buf, sizeof(slug_buf)),
        fix.ctx.cx, fix.ctx.cy, 40, fix.ctx.col_gold, false);
    const size_t cnt_off = count_nonzero_pixels(fix.pixels);

    LATTER_CHECK(cnt_on > 0U && cnt_off > 0U);
    LATTER_CHECK(px_on != fix.pixels);
    LATTER_CHECK(cnt_on > cnt_off);  // Solid silhouette fills more pixels than outline
  }

  // 2. Verify resolve_state_mdi_slug("mdi:shield-home", 1 vs 0) renders distinct solid vs outline glyphs
  {
    char slug_buf[64]{};
    fix.fill(0U);
    render_mdi_icon(
        fix.surf, resolve_state_mdi_slug("mdi:shield-home", 1, slug_buf, sizeof(slug_buf)),
        fix.ctx.cx, fix.ctx.cy, 40, fix.ctx.col_red, false);
    const std::vector<uint16_t> px_armed = fix.pixels;
    const size_t cnt_armed = count_nonzero_pixels(px_armed);

    fix.fill(0U);
    render_mdi_icon(
        fix.surf, resolve_state_mdi_slug("mdi:shield-home", 0, slug_buf, sizeof(slug_buf)),
        fix.ctx.cx, fix.ctx.cy, 40, fix.ctx.col_red, false);
    const size_t cnt_disarmed = count_nonzero_pixels(fix.pixels);

    LATTER_CHECK(cnt_armed > 0U && cnt_disarmed > 0U);
    LATTER_CHECK(px_armed != fix.pixels);
    LATTER_CHECK(cnt_armed > cnt_disarmed);
  }

  // 3. Render Home Dock across all 5 geometries with GLASS, INVERTED, accents, and On/Off state feedback
  {
    reset_runtime_state();
    reset_all_proto_rev_guards();
    home_dock_anim().snap(0);
    auto &rs = runtime_state();
    auto &sc = shortcuts_state();
    rs.nav.gui_page = PageId::HOME;
    rs.nav.home_subpage = HomeSubpage::MAIN;
    rs.nav.home_dock_page = 0;

    sc = ShortcutsState{};
    sc.dock_configured = true;
    sc.live_received = true;

    ShortcutItem d0{};
    LATTER_CHECK(parse_shortcut_record(R"({"k":"route","t":"app:music","l":"Music","bs":"glass","ac":"default"})", d0));
    ShortcutItem d1{};
    LATTER_CHECK(parse_shortcut_record(R"({"k":"route","t":"app:tools","l":"Tools","bs":"glass","ac":"gold"})", d1));
    ShortcutItem d2{};
    LATTER_CHECK(parse_shortcut_record(R"({"k":"entity","t":"light.desk","a":"toggle","l":"Desk","i":"mdi:lightbulb-outline","s":1,"bs":"inverted","ac":"primary"})", d2));
    ShortcutItem d3{};
    LATTER_CHECK(parse_shortcut_record(R"({"k":"entity","t":"script.sos","a":"turn_on","l":"Alert","i":"mdi:bell-ring","cf":1,"s":0,"bs":"inverted","ac":"red"})", d3));
    ShortcutItem d4{};
    LATTER_CHECK(parse_shortcut_record(R"({"k":"entity","t":"light.porch","a":"toggle","l":"Porch","i":"mdi:lightbulb","s":2,"bs":"inverted","ac":"green"})", d4));
    ShortcutItem d5{};
    LATTER_CHECK(parse_shortcut_record(R"({"k":"route","t":"app:weather","l":"Weather","bs":"glass","ac":"default"})", d5));
    ShortcutItem d6{};
    LATTER_CHECK(parse_shortcut_record(R"({"k":"route","t":"app:tools","l":"Tools","bs":"glass","ac":"default"})", d6));
    sc.dock_items = {d0, d1, d2, d3, d4, d5, d6};

    fix.ctx.home_weather_bg = false;
    fix.ctx.home_wake_greeting = false;

    // Frame A: inverted + accents at rest
    fix.fill(0U);
    frame_hits().clear();
    render_home_page(fix.surf, fix.ctx);
    const std::vector<uint16_t> home_inv_px = fix.pixels;
    LATTER_CHECK(count_nonzero_pixels(home_inv_px) > 100U);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::DOCK_SLOT_BASE + 0) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::DOCK_SLOT_BASE + 3) != nullptr);

    // Frame B: flip dock slot 2 from INVERTED to GLASS (state=1) -> pixels must differ
    sc.dock_items[2].badge_style = ShortcutBadgeStyle::GLASS;
    fix.fill(0U);
    frame_hits().clear();
    render_home_page(fix.surf, fix.ctx);
    const std::vector<uint16_t> home_glass_on_px = fix.pixels;
    LATTER_CHECK(home_glass_on_px != home_inv_px);

    // Frame B2: flip dock slot 2 state 1 -> 0 (solid -> outline + off tint) -> pixels must differ
    sc.dock_items[2].state = 0;
    fix.fill(0U);
    frame_hits().clear();
    render_home_page(fix.surf, fix.ctx);
    LATTER_CHECK(fix.pixels != home_glass_on_px);

    // Frame C: mid-slide dock animation (alpha < 0.99f) with inverted orb must render cleanly
    sc.dock_items[2].badge_style = ShortcutBadgeStyle::INVERTED;
    sc.dock_items[2].state = 1;
    rs.nav.home_dock_page = 1;
    fix.fill(0U);
    frame_hits().clear();
    render_home_page(fix.surf, fix.ctx);
    LATTER_CHECK(home_dock_anim().is_animating());
    fix.ctx.now_ms += 80U;
    fix.fill(0U);
    frame_hits().clear();
    render_home_page(fix.surf, fix.ctx);
    LATTER_CHECK(count_nonzero_pixels(fix.pixels) > 100U);
  }

  // 4. Render Pinned 2x3 Grid across all 5 geometries with GLASS, INVERTED, accents, and On/Off state
  {
    reset_runtime_state();
    auto &rs = runtime_state();
    auto &sc = shortcuts_state();
    rs.nav.gui_page = PageId::PINNED;
    rs.nav.pinned_menu_page = 0;

    sc = ShortcutsState{};
    sc.live_received = true;
    const char *const kPinRecs[6] = {
        R"({"k":"route","t":"app:music","l":"Music","bs":"glass","ac":"default"})",
        R"({"k":"route","t":"weather:sun","l":"Sun","bs":"glass","ac":"gold"})",
        R"({"k":"entity","t":"light.lamp","a":"toggle","l":"Lamp On","i":"mdi:lightbulb-outline","s":1,"bs":"inverted","ac":"default"})",
        R"({"k":"entity","t":"light.hall","a":"toggle","l":"Hall Off","i":"mdi:lightbulb","s":0,"bs":"inverted","ac":"primary"})",
        R"({"k":"entity","t":"script.sos","a":"turn_on","l":"Emergency","i":"mdi:bell-ring","cf":1,"s":-1,"bs":"inverted","ac":"red"})",
        R"({"k":"entity","t":"switch.shed","a":"toggle","l":"Shed","i":"mdi:power","s":2,"bs":"inverted","ac":"orange"})",
    };
    for (const char *rec : kPinRecs) {
      ShortcutItem item{};
      LATTER_CHECK(parse_shortcut_record(rec, item));
      sc.pinned_items.push_back(std::move(item));
    }

    fix.fill(0U);
    frame_hits().clear();
    render_pinned_page(fix.surf, fix.ctx);
    const std::vector<uint16_t> pin_inv_px = fix.pixels;
    LATTER_CHECK(count_nonzero_pixels(pin_inv_px) > 200U);
    // Interactive slots on page 0 (capped by per_pg = 4 on 2x2 mini-round, 5 on >= 2x3); slot 5 is unavailable.
    const int per_pg = tile_grid_cols_for(SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                          LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0) *
                       tile_grid_rows_for(SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                          LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
    const uint16_t exp_interactive = static_cast<uint16_t>(std::min(5, per_pg));
    for (uint16_t s = 0; s < exp_interactive; ++s) {
      LATTER_CHECK(frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::PINNED_CARD_BASE + s)) != nullptr);
    }
    LATTER_CHECK(frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::PINNED_CARD_BASE + 5)) == nullptr);

    // Switch all tiles to GLASS/DEFAULT and verify visual output changes
    for (auto &it : sc.pinned_items) {
      it.badge_style = ShortcutBadgeStyle::GLASS;
      it.accent = ShortcutAccent::DEFAULT;
    }
    fix.fill(0U);
    frame_hits().clear();
    render_pinned_page(fix.surf, fix.ctx);
    LATTER_CHECK(fix.pixels != pin_inv_px);
  }

  // 5. Render Area Control light card (On vs Off) and Home Hub Alarm (Armed vs Disarmed)
  {
    reset_runtime_state();
    auto &rs = runtime_state();
    auto &ac = area_ctx_state();
    ac.area_id = "office";
    ac.area_name = "Office";
    ac.available_domains = "light";
    rs.nav.gui_page = PageId::AREA;
    rs.nav.area_subpage = AreaSubpage::OVERVIEW;
    rs.area.domain_filter = "light";
    auto *slots = rs.area_entity_slots();
    slots[0] = BrowseSlotItem{"Desk Lamp", "light.desk", "light", true, 80, "", false};

    fix.fill(0U);
    frame_hits().clear();
    render_area_control_page(fix.surf, fix.ctx);
    const std::vector<uint16_t> area_on = fix.pixels;

    slots[0].active = false;
    slots[0].level = 0;
    fix.fill(0U);
    frame_hits().clear();
    render_area_control_page(fix.surf, fix.ctx);
    LATTER_CHECK(fix.pixels != area_on);

    auto &hh = home_hub_state();
    hh.catalog_epoch = 1U;
    hh.home_categories = "alarm";
    hh.alarms = {AlarmPanelItem{"alarm_control_panel.home", "Home Alarm", "", "armed_away", kAlarmCapDefault}};
    rs.nav.gui_page = PageId::HOME_HUB;
    home_hub_tab() = HomeHubTab::ALARM;
    fix.fill(0U);
    frame_hits().clear();
    render_home_hub_page(fix.surf, fix.ctx);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::ALARM_MODE_BASE + 0) != nullptr);
    const std::vector<uint16_t> hub_armed = fix.pixels;

    hh.alarms[0].state = "disarmed";
    fix.fill(0U);
    frame_hits().clear();
    render_home_hub_page(fix.surf, fix.ctx);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::ALARM_MODE_BASE + 1) != nullptr);
    LATTER_CHECK(fix.pixels != hub_armed);
  }

  home_dock_anim().reset();
  reset_runtime_state();
  reset_all_proto_rev_guards();
}

void test_home_dock_custom_shortcut_adaptive_glass() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  const uint8_t saved_gs = persisted_prefs().glass_style;

  reset_runtime_state();
  reset_all_proto_rev_guards();
  home_dock_anim().snap(0);

  auto &rs = runtime_state();
  auto &sc = shortcuts_state();
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  rs.nav.home_dock_page = 0;

  sc = ShortcutsState{};
  sc.dock_configured = true;
  sc.live_received = true;

  ShortcutItem d0{};
  LATTER_CHECK(parse_shortcut_record(R"({"k":"route","t":"app:music","l":"Music","bs":"glass","ac":"default"})", d0));
  ShortcutItem d1{};
  LATTER_CHECK(parse_shortcut_record(R"({"k":"entity","t":"automation.bear","a":"trigger","l":"Bear","i":"mdi:teddy-bear","cf":1,"s":1,"bs":"glass","ac":"default"})", d1));
  ShortcutItem d2{};
  LATTER_CHECK(parse_shortcut_record(R"({"k":"entity","t":"light.desk","a":"toggle","l":"Desk","i":"mdi:lightbulb","s":1,"bs":"glass","ac":"primary"})", d2));
  ShortcutItem d3{};
  LATTER_CHECK(parse_shortcut_record(R"({"k":"entity","t":"automation.bear","a":"trigger","l":"Bear","i":"mdi:teddy-bear","cf":1,"s":-1,"bs":"glass","ac":"default"})", d3));
  sc.dock_items = {d0, d1, d2, d3};

  fix.ctx.home_weather_bg = false;
  fix.ctx.home_wake_greeting = false;

  auto decode_px = [](uint16_t hw) -> UiColor {
    const uint16_t p = decode_hw_rgb565_raw(hw);
    const uint8_t r5 = static_cast<uint8_t>((p >> 11) & 0x1FU);
    const uint8_t g6 = static_cast<uint8_t>((p >> 5) & 0x3FU);
    const uint8_t b5 = static_cast<uint8_t>(p & 0x1FU);
    return UiColor{
        static_cast<uint8_t>((r5 << 3) | (r5 >> 2)),
        static_cast<uint8_t>((g6 << 2) | (g6 >> 4)),
        static_cast<uint8_t>((b5 << 3) | (b5 >> 2)),
    };
  };
  auto avg_luma = [](UiColor c) -> int {
    return (static_cast<int>(c.r) + static_cast<int>(c.g) + static_cast<int>(c.b)) / 3;
  };
  auto render_and_sample = [&](UiColor wall_bg, GlassStyle style, int out_luma[4]) {
    persisted_prefs().glass_style = static_cast<uint8_t>(style);
    fix.fill(encode_hw_rgb565(wall_bg));
    frame_base_claim();
    backdrop_active() = true;
    frame_hits().clear();
    render_home_page(fix.surf, fix.ctx);
    const int r = layout().dock_r;
    const int off = std::max(6, r - 3);
    for (int i = 0; i < 4; ++i) {
      const HitRegion *hit = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::DOCK_SLOT_BASE + i));
      LATTER_CHECK(hit != nullptr);
      // Average a 4x4 Bayer tile inside the clear glass margin (outside icon, inside rim)
      // so non-mod-4 dock strides do not alias single-pixel Bayer dither phase.
      int sum_luma = 0;
      for (int dy = -1; dy <= 2; ++dy) {
        const int sy = std::clamp(hit->cy() + dy, 0, SCREEN_H - 1);
        for (int dx = 0; dx < 4; ++dx) {
          const int sx = std::clamp(hit->cx() - off + dx, 0, SCREEN_W - 1);
          sum_luma += avg_luma(decode_px(fix.pixels[static_cast<size_t>(sy) * SCREEN_W + sx]));
        }
      }
      out_luma[i] = (sum_luma + 8) / 16;
    }
  };

  // Medium wallpaper + GlassStyle::Auto: active & accented GLASS custom shortcuts must stay
  // translucent frosted glass matching built-in route buttons (never collapsing to opaque black).
  int med_auto[4]{};
  render_and_sample(UiColor(88, 108, 132), GlassStyle::Auto, med_auto);
  LATTER_CHECK(med_auto[0] >= 55);
  LATTER_CHECK(med_auto[1] >= 55);
  LATTER_CHECK(med_auto[2] >= 55);
  LATTER_CHECK(med_auto[3] >= 55);
  LATTER_CHECK(std::abs(med_auto[1] - med_auto[0]) <= 12);
  LATTER_CHECK(std::abs(med_auto[2] - med_auto[0]) <= 12);
  LATTER_CHECK(std::abs(med_auto[3] - med_auto[0]) <= 4);

  // Bright wallpaper: Auto darkens all glass dock buttons uniformly for contrast,
  // Clear keeps them airy, and Dark switches all of them to ReadableDark.
  int bright_auto[4]{};
  int bright_clear[4]{};
  int bright_dark[4]{};
  render_and_sample(UiColor(235, 245, 255), GlassStyle::Auto, bright_auto);
  render_and_sample(UiColor(235, 245, 255), GlassStyle::Clear, bright_clear);
  render_and_sample(UiColor(235, 245, 255), GlassStyle::Dark, bright_dark);
  for (int i = 0; i < 4; ++i) {
    LATTER_CHECK(bright_clear[i] >= 130);
    LATTER_CHECK(bright_auto[i] < bright_clear[i] - 25);
    LATTER_CHECK(bright_dark[i] <= 75);
  }
  LATTER_CHECK(std::abs(bright_auto[1] - bright_auto[0]) <= 14);
  LATTER_CHECK(std::abs(bright_auto[2] - bright_auto[0]) <= 14);
  LATTER_CHECK(std::abs(bright_auto[3] - bright_auto[0]) <= 4);
  LATTER_CHECK(std::abs(bright_clear[1] - bright_clear[0]) <= 12);
  LATTER_CHECK(std::abs(bright_dark[1] - bright_dark[0]) <= 12);

  persisted_prefs().glass_style = saved_gs;
  home_dock_anim().reset();
  reset_runtime_state();
  reset_all_proto_rev_guards();
}

void test_dynamic_mdi_cache_and_icon_pack_protocol() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_test_spies();
  reset_runtime_state();
  mdi_dynamic_cache_clear();

  // Core vs exotic icon distinction
  LATTER_CHECK(has_core_mdi_icon("mdi:lightbulb"));
  LATTER_CHECK(has_core_mdi_icon("mdi:lightbulb-outline"));
  LATTER_CHECK(!has_core_mdi_icon("mdi:abacus"));
  LATTER_CHECK(!has_mdi_icon("mdi:abacus"));

  // Valid minimal square bytecode on 24x24 canvas (10x scale):
  // kOpMove(251) 40 40, kOpHLine(252) 200, kOpVLine(253) 200, kOpHLine(252) 40, kOpClose(255)
  static constexpr uint8_t kSquareBc[] = {
      251, 40, 40,
      252, 200,
      253, 200,
      252, 40,
      255,
  };
  LATTER_CHECK(mdi_validate_bytecode(kSquareBc, sizeof(kSquareBc)));
  // Malformed bytecodes must be rejected strictly
  LATTER_CHECK(!mdi_validate_bytecode(nullptr, 0U));
  static constexpr uint8_t kOutOfRangeCoord[] = {251, 255, 10};
  LATTER_CHECK(!mdi_validate_bytecode(kOutOfRangeCoord, sizeof(kOutOfRangeCoord)));
  static constexpr uint8_t kTruncMove[] = {251, 40};
  LATTER_CHECK(!mdi_validate_bytecode(kTruncMove, sizeof(kTruncMove)));
  static constexpr uint8_t kTruncCubic[] = {254, 1, 2, 3, 4};
  LATTER_CHECK(!mdi_validate_bytecode(kTruncCubic, sizeof(kTruncCubic)));

  // Direct dynamic install -> lookup + rasterization + pixel render
  const uint32_t abacus_h = mdi_icon_hash("mdi:abacus");
  LATTER_CHECK(abacus_h != 0U);
  const uint32_t rev0 = mdi_dynamic_cache_rev();
  LATTER_CHECK(mdi_install_dynamic_icon(abacus_h, kSquareBc, sizeof(kSquareBc)));
  LATTER_CHECK(mdi_dynamic_cache_rev() == rev0 + 1U);
  LATTER_CHECK(mdi_dynamic_cache_count() == 1U);
  LATTER_CHECK(has_mdi_icon("mdi:abacus"));
  LATTER_CHECK(!has_core_mdi_icon("mdi:abacus"));
  {
    HostSurfaceFixture fix{};
    fix.fill(0U);
    render_mdi_icon(fix.surf, "mdi:abacus", SCREEN_CX, SCREEN_CY, 36, UiColor{255, 255, 255}, true);
    LATTER_CHECK(count_nonzero_pixels(fix.pixels) > 100U);
  }

  // Idempotent re-install of identical bytecode succeeds cleanly without duplicating slots
  LATTER_CHECK(mdi_install_dynamic_icon(abacus_h, kSquareBc, sizeof(kSquareBc)));
  LATTER_CHECK(mdi_dynamic_cache_count() == 1U);

  // Bounded 64-slot LRU eviction: install 70 synthetic hashes -> count capped at 64, oldest evicted, newest present
  for (uint32_t i = 1U; i <= 70U; ++i) {
    const uint32_t syn_h = 0x90000000U + i;
    LATTER_CHECK(mdi_install_dynamic_icon(syn_h, kSquareBc, sizeof(kSquareBc)));
  }
  LATTER_CHECK(mdi_dynamic_cache_count() <= kDynamicMdiSlots);
  LATTER_CHECK(!has_mdi_icon("mdi:abacus"));  // Evicted by 70 newer installs
  LATTER_CHECK(mdi_install_dynamic_icon(0x90000046U, kSquareBc, sizeof(kSquareBc)));  // Still valid

  // End-to-end Protocol v1 `icon_pack` JSON frame -> base64 decode -> IUiBridge -> PSRAM cache
  mdi_dynamic_cache_clear();
  LATTER_CHECK(mdi_dynamic_cache_count() == 0U);
  LATTER_CHECK(!has_mdi_icon("mdi:abacus"));

  // Exact base64 of kSquareBc (fb 28 28 fc c8 fd c8 fc 28 ff) = "+ygo/Mj9yPwo/w=="
  char hex_key[16]{};
  std::snprintf(hex_key, sizeof(hex_key), "%08x", static_cast<unsigned>(abacus_h));
  const std::string data_json =
      std::string(R"({"icons":{")") + hex_key + R"(":"+ygo/Mj9yPwo/w==","deadbeef":"!!!invalid!!!","nothex":"ACgo"}})";
  const std::string frame = build_proto_json_packet(1U, 2U, data_json);
  uint32_t installed_cnt = 0U;
  LATTER_CHECK(parse_proto_icon_pack_payload(frame, &installed_cnt));
  LATTER_CHECK(installed_cnt == 1U);
  LATTER_CHECK(has_mdi_icon("mdi:abacus"));
  LATTER_CHECK(spy_ui_bridge().install_dynamic_mdi_icon_calls >= 1);

  // Dispatch through canonical router + reducer triggers coalesced redraw when awake
  runtime_state().nav.display_power_state = 0;
  runtime_state().nav.is_hibernating = false;
  runtime_state().nav.quick_actions_open = false;
  const int prev_disp = spy_ui_bridge().schedule_coalesced_disp_calls;
  LATTER_CHECK(dispatch_proto_domain_push("icon_pack", frame, 5000U));
  proto_domain_reducer().reduce("icon_pack", 5000U);
  LATTER_CHECK(spy_ui_bridge().schedule_coalesced_disp_calls == prev_disp + 1);

  mdi_dynamic_cache_clear();
  reset_runtime_state();
}

}  // namespace

void run_mdi_plus_tests() {
  test_icon_provider_contract_and_state_resolver();
  test_all_builtin_route_icons_solid();
  test_shortcut_record_parsing_and_ui_sig();
  test_outline_solid_helpers_and_5geom_shortcut_rendering();
  test_home_dock_custom_shortcut_adaptive_glass();
  test_dynamic_mdi_cache_and_icon_pack_protocol();
}

}  // namespace latter_test
