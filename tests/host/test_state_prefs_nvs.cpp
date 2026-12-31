#include "test_harness.h"

namespace latter_test {

namespace {

void test_device_prefs_v2_and_event_timer_sync() {
  static_assert(std::is_standard_layout_v<latter_core::PersistedDevicePrefs>);
  LATTER_CHECK(latter_core::kPersistedPrefsVersion == 1U);
  LATTER_CHECK(sizeof(latter_core::PrefMask) == 32U);
  LATTER_CHECK(static_cast<size_t>(latter_core::PrefKey::COUNT) == 90U);
  LATTER_CHECK(latter_core::kProtocolRev == 2 && latter_core::kMinProtocolRev == 2);
  LATTER_CHECK((latter_core::kFirmwareProtoCapsMask & latter_core::kProtoCapJsonV1) != 0U);
  LATTER_CHECK((latter_core::kFirmwareProtoCapsMask & latter_core::kProtoCapHkdfPin) != 0U);
  LATTER_CHECK((latter_core::kFirmwareProtoCapsMask & latter_core::kProtoCapTwoWayAudio) != 0U);
  LATTER_CHECK(static_cast<size_t>(latter_core::DevicePrefsField::COUNT) == 94U);
  LATTER_CHECK(static_cast<size_t>(latter_core::DevicePrefsPatchField::COUNT) == 4U);
  LATTER_CHECK(static_cast<size_t>(latter_core::AreaTelemetryField::COUNT) == 11U);
  LATTER_CHECK(static_cast<size_t>(latter_core::DeviceMediaUrlsField::COUNT) == 2U);
  LATTER_CHECK(static_cast<size_t>(latter_core::DeviceRuntimeConfigField::COUNT) == 7U);
  LATTER_CHECK(static_cast<size_t>(latter_core::HomeHubCatalogField::COUNT) == 8U);
  LATTER_CHECK(static_cast<size_t>(latter_core::HomeHubLiveField::COUNT) == 6U);
  LATTER_CHECK(static_cast<size_t>(latter_core::CamerasCatalogField::COUNT) == 7U);
  LATTER_CHECK(static_cast<size_t>(latter_core::IntercomCallField::COUNT) == 12U);
  LATTER_CHECK(static_cast<size_t>(latter_core::IntercomPeersField::COUNT) == 1U);
  LATTER_CHECK(static_cast<size_t>(latter_core::RemoteCatalogField::COUNT) == 4U);
  LATTER_CHECK(static_cast<size_t>(latter_core::RemoteLiveField::COUNT) == 10U);
  LATTER_CHECK(static_cast<size_t>(latter_core::ShortcutsField::COUNT) == 6U);

  LATTER_CHECK(latter_core::PageId::HOME_HUB == 9);
  LATTER_CHECK(latter_core::PageId::TIME == 10);
  LATTER_CHECK(latter_core::PageId::PINNED == 11);
  LATTER_CHECK(latter_core::PageId::CALENDAR == 12);
  LATTER_CHECK(latter_core::PageId::CAMERAS == 13);
  LATTER_CHECK(latter_core::find_shortcut_route("app:pinned") != nullptr);
  LATTER_CHECK(latter_core::find_shortcut_route("app:calendar") != nullptr);
  LATTER_CHECK(latter_core::find_shortcut_route("calendar:month") != nullptr);
  LATTER_CHECK(latter_core::find_shortcut_route("tools:calendar") == nullptr);
  LATTER_CHECK(latter_core::find_shortcut_route("weather:moon") != nullptr);
  LATTER_CHECK(latter_core::find_shortcut_route("app:cameras") != nullptr);
  LATTER_CHECK(latter_core::find_shortcut_route("cameras:grid") != nullptr);
  LATTER_CHECK(latter_core::find_shortcut_route("home_hub:cameras") == nullptr);

  latter_core::PersistedDevicePrefs cam_prefs{};
  cam_prefs.start_screen = static_cast<uint8_t>(latter_core::find_pref_option_index(latter_core::kPrefOptsStartScreen, "Pinned"));
  LATTER_CHECK(latter_core::resolve_start_screen_page(cam_prefs) == latter_core::PageId::PINNED);
  cam_prefs.start_screen = static_cast<uint8_t>(latter_core::find_pref_option_index(latter_core::kPrefOptsStartScreen, "Calendar"));
  LATTER_CHECK(latter_core::resolve_start_screen_page(cam_prefs) == latter_core::PageId::CALENDAR);
  cam_prefs.start_screen = static_cast<uint8_t>(latter_core::find_pref_option_index(latter_core::kPrefOptsStartScreen, "Cameras"));
  LATTER_CHECK(latter_core::resolve_start_screen_page(cam_prefs) == latter_core::PageId::CAMERAS);
  LATTER_CHECK(latter_core::is_cameras_start_screen(cam_prefs));
  cam_prefs.start_screen = static_cast<uint8_t>(latter_core::find_pref_option_index(latter_core::kPrefOptsStartScreen, "Tools"));
  LATTER_CHECK(latter_core::resolve_start_screen_page(cam_prefs) == 8);

  LATTER_CHECK(latter_core::is_sensitive_perimeter_action_impl("home_hub.garage", "turn_on", 100) == true);
  LATTER_CHECK(latter_core::is_sensitive_perimeter_action_impl("home_hub.garage", "turn_on") == true);
  const std::string retired_target = std::string("whole") + "_home.garage";
  LATTER_CHECK(latter_core::is_sensitive_perimeter_action_impl(retired_target, "turn_on", 100) == false);
  LATTER_CHECK(latter_core::is_sensitive_perimeter_action_impl("lock", "open") == true);
  LATTER_CHECK(latter_core::is_sensitive_perimeter_action_impl("cover.garage_door", "open") == true);
  LATTER_CHECK(!latter_core::is_sensitive_perimeter_action_impl("light.porch", "turn_on"));

  latter_core::home_hub_tab() = 2;
  LATTER_CHECK(latter_core::home_hub_tab() == 2);
  latter_core::home_hub_state().thermostats.resize(1U);
  latter_core::home_hub_state().thermostats[0].mode = "heat";
  LATTER_CHECK(latter_core::home_hub_state().thermostats[0].mode == "heat");

  LATTER_CHECK(latter_core::is_configured_remote_slot("remote.living_room"));
  LATTER_CHECK(!latter_core::is_configured_remote_slot(""));

  int hh_tabs[latter_core::kMaxHomeHubTabs] = {-1, -1, -1, -1, -1};
  latter_core::HomeHubState uninit_hh{};
  LATTER_CHECK(uninit_hh.catalog_epoch == 0U && uninit_hh.home_categories.empty());
  LATTER_CHECK(latter_core::collect_home_hub_tabs(hh_tabs, uninit_hh) == 0);
  uninit_hh.home_categories = latter_core::kDefaultHomeCategories;
  LATTER_CHECK(latter_core::collect_home_hub_tabs(hh_tabs, uninit_hh) == 0);
  uninit_hh.catalog_epoch = 1U;
  LATTER_CHECK(latter_core::collect_home_hub_tabs(hh_tabs, uninit_hh) == 5);
  LATTER_CHECK(hh_tabs[0] == 0 && hh_tabs[1] == 1 && hh_tabs[2] == 2 &&
               hh_tabs[3] == 3 && hh_tabs[4] == 4);
  uninit_hh.catalog_epoch = 10U;
  uninit_hh.home_categories = "vacuum,thermostat,unknown,vacuum,intercom";
  LATTER_CHECK(latter_core::collect_home_hub_tabs(hh_tabs, uninit_hh) == 3);
  LATTER_CHECK(hh_tabs[0] == latter_core::HomeHubTab::VACUUM &&
               hh_tabs[1] == latter_core::HomeHubTab::THERMOSTAT &&
               hh_tabs[2] == latter_core::HomeHubTab::INTERCOM);
  uninit_hh.home_categories.clear();
  LATTER_CHECK(latter_core::collect_home_hub_tabs(hh_tabs, uninit_hh) == 0);

  const std::string full_manifest = latter_core::build_hardware_manifest_json();
  LATTER_CHECK(full_manifest.find("\"slot_count\":" + std::to_string(LATTER_SLOT_COUNT)) != std::string::npos);
  LATTER_CHECK(full_manifest.find("\"card_slot_count\":" +
                                  std::to_string(latter_core::effective_card_slot_count())) != std::string::npos);
  const int exp_gcols = latter_core::tile_grid_cols_for(
      LATTER_SCREEN_W, LATTER_SCREEN_H, LATTER_ROUND_DISPLAY != 0,
      LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  const int exp_grows = latter_core::tile_grid_rows_for(
      LATTER_SCREEN_W, LATTER_SCREEN_H, LATTER_ROUND_DISPLAY != 0,
      LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  LATTER_CHECK(full_manifest.find("\"grid_cols\":" + std::to_string(exp_gcols)) != std::string::npos);
  LATTER_CHECK(full_manifest.find("\"grid_rows\":" + std::to_string(exp_grows)) != std::string::npos);
  LATTER_CHECK(full_manifest.find("\"has_rtc\":") != std::string::npos);
  LATTER_CHECK(full_manifest.find("\"ppi\":" + std::to_string(LATTER_PANEL_PPI)) != std::string::npos);
  LATTER_CHECK(full_manifest.find("\"corner_r\":" + std::to_string(LATTER_CORNER_R)) != std::string::npos);
  const int exp_art_edge = (LATTER_SCREEN_W < LATTER_SCREEN_H) ? LATTER_SCREEN_W : LATTER_SCREEN_H;
  LATTER_CHECK(full_manifest.find("\"art_edge\":" + std::to_string(exp_art_edge)) != std::string::npos);
  const char *exp_shape = (LATTER_ROUND_DISPLAY != 0)
                              ? "\"shape\":\"circle\""
                              : ((LATTER_SCREEN_W == LATTER_SCREEN_H) ? "\"shape\":\"square\"" : "\"shape\":\"rect\"");
  LATTER_CHECK(full_manifest.find(exp_shape) != std::string::npos);
  LATTER_CHECK(full_manifest.find("\"v\":1,") != std::string::npos);
  LATTER_CHECK(full_manifest.find("\"proto_rev\":2") != std::string::npos);
  LATTER_CHECK(full_manifest.find("\"aec\":" + std::to_string(LATTER_HAS_AEC ? 1 : 0)) !=
               std::string::npos);
  const uint32_t exp_proto_caps =
      latter_core::kFirmwareProtoCapsMask | (LATTER_HAS_GAMES ? latter_core::kProtoCapGames : 0U);
  LATTER_CHECK(full_manifest.find("\"proto_caps\":" + std::to_string(exp_proto_caps)) !=
               std::string::npos);
  LATTER_CHECK(full_manifest.find("\"games\":" + std::to_string(LATTER_HAS_GAMES ? 1 : 0)) !=
               std::string::npos);
  LATTER_CHECK(full_manifest.find("\"core_rev\":2026123008") != std::string::npos);
  LATTER_CHECK(full_manifest.find("\"contract\":") == std::string::npos);
  LATTER_CHECK(full_manifest.find("\"display\":") == std::string::npos);
  LATTER_CHECK(full_manifest.find("\"sdk\":") == std::string::npos);
  LATTER_CHECK(full_manifest.find("\"max_payload_bytes\"") == std::string::npos);
  LATTER_CHECK(full_manifest.find("\"beacon\":null") != std::string::npos);
  latter_core::set_manifest_beacon_uuid("F7826DA6-4FA2-4E98-8024-BC5B71E0893E");
  LATTER_CHECK(std::string_view(latter_core::manifest_beacon_uuid_cstr()) == "F7826DA6-4FA2-4E98-8024-BC5B71E0893E");
  latter_core::set_manifest_beacon_uuid("invalid");
  LATTER_CHECK(std::string_view(latter_core::manifest_beacon_uuid_cstr()) == "F7826DA6-4FA2-4E98-8024-BC5B71E0893E");
  latter_core::set_manifest_beacon_uuid("4C415454-4552-434F-5245-000000000220");

  std::string parsed_cats[8];
  const int parsed_n = latter_core::parse_area_categories_csv("media,light,unknown,media,pinned,all", parsed_cats, 8);
  LATTER_CHECK(parsed_n == 3 && parsed_cats[0] == "media" && parsed_cats[1] == "light" && parsed_cats[2] == "pinned");
  LATTER_CHECK(latter_core::parse_area_categories_csv("", parsed_cats, 8) == 0);
  const int def_n = latter_core::parse_area_categories_csv(latter_core::kDefaultAreaCategories, parsed_cats, 8);
  LATTER_CHECK(def_n == 8 && parsed_cats[0] == "pinned" && parsed_cats[1] == "scene" && parsed_cats[7] == "media");

  auto &p = latter_core::persisted_prefs();
  p = latter_core::PersistedDevicePrefs{};
  latter_core::device_prefs_state() = latter_core::DevicePrefsState{};
  latter_core::seed_default_prefs_if_needed();
  const char *expected_ww_default = (LATTER_IS_STATIONARY != 0) ? "Always On" : "Docked Only";
  LATTER_CHECK(std::string_view(latter_core::pref_wake_word_mode_cstr()) == expected_ww_default);
  LATTER_CHECK(std::string_view(latter_core::pref_clock_face_cstr()) == "Minimal Digital");
  LATTER_CHECK(std::string_view(latter_core::pref_start_screen_cstr()) == "Home");
  LATTER_CHECK(std::string_view(latter_core::pref_screensaver_style_cstr()) == "Clock Face");
  LATTER_CHECK(std::string_view(latter_core::pref_screensaver_clock_face_cstr()) == "Match Clock Face");
  LATTER_CHECK(p.clock_show_weather && p.clock_show_alarm);
  LATTER_CHECK(std::string_view(latter_core::pref_nav_bar_overflow_cstr()) == "Scrollable");
  LATTER_CHECK(p.nav_bar_overflow_enum() == latter_core::NavBarOverflowMode::Scrollable);
  {
    latter_core::PrefMask cm{};
    uint32_t eff = 0U;
    LATTER_CHECK(latter_core::set_pref_by_key_str(p, latter_core::PrefKey::NAV_BAR_OVERFLOW, "More Menu", cm, eff));
    LATTER_CHECK(p.nav_bar_overflow_enum() == latter_core::NavBarOverflowMode::MoreMenu);
    LATTER_CHECK(latter_core::get_pref_value_str(latter_core::PrefKey::NAV_BAR_OVERFLOW, p) == "More Menu");
    LATTER_CHECK(latter_core::set_pref_by_key_str(p, latter_core::PrefKey::NAV_BAR_OVERFLOW, "Scrollable", cm, eff));
    LATTER_CHECK(p.nav_bar_overflow_enum() == latter_core::NavBarOverflowMode::Scrollable);
  }
  LATTER_CHECK(std::string_view(latter_core::pref_album_art_style_cstr()) == "Full Screen");
  LATTER_CHECK(std::string_view(latter_core::pref_album_sort_order_cstr()) == "Alphabetical");
  LATTER_CHECK(std::string_view(latter_core::pref_artist_album_sort_order_cstr()) == "Oldest on Top");
  LATTER_CHECK(std::string_view(latter_core::pref_podcast_sort_order_cstr()) == "Newest on Top");
  LATTER_CHECK(p.prefs_seq == 0U && p.dirty_mask == 0ULL);

  // Clean boot (prefs_seq == 0 && dirty_mask empty) emits empty dirty_prefs (never dumps unchanged defaults)
  const std::string seed_dirty = latter_core::build_hello_dirty_prefs(p);
  LATTER_CHECK(seed_dirty.empty());

  latter_core::reset_all_proto_rev_guards();
  const std::string boot_id_str = std::to_string(latter_core::device_boot_id());
  p.dirty_mask = (1ULL << static_cast<uint8_t>(latter_core::PrefKey::ALERT_VOLUME));
  latter_core::device_prefs_state().key_edit_seq[static_cast<size_t>(latter_core::PrefKey::ALERT_VOLUME)] = 1U;
  uint32_t eff = 0;
  LATTER_CHECK(latter_core::parse_proto_device_prefs_payload(
      build_proto_kv_packet(300, 1,
                            {{"prefs_seq", "7"},
                             {"wake_word_mode", "Disabled"},
                             {"alert_volume", "65"},
                             {"accent_color", "Custom"},
                             {"theme_color_hex", "#2288FF"},
                             {"weather_sim_condition", "Thunderstorm (Day)"},
                             {"acked_boot_id", boot_id_str},
                             {"acked_client_seq", "1"}}),
      eff));
  LATTER_CHECK(p.prefs_seq == 7U);
  LATTER_CHECK(p.dirty_mask == 0ULL);
  LATTER_CHECK(p.alert_volume == 65U);
  LATTER_CHECK(std::string_view(latter_core::pref_accent_color_cstr()) == "Custom");
  LATTER_CHECK(p.custom_theme_rgb == 0x2288FFU);
  LATTER_CHECK(std::string_view(latter_core::pref_weather_sim_cstr()) == "Thunderstorm (Day)");
  LATTER_CHECK((eff & latter_core::kPrefEffectThemePreset) != 0U);
  LATTER_CHECK((eff & latter_core::kPrefEffectWakeWordSync) != 0U);
  LATTER_CHECK((eff & latter_core::kPrefEffectRedraw) != 0U);

  MockRpcOutbox outbox{};
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);
  latter_core::link_state().ha_connected = true;
  uint32_t local_eff = 0;
  LATTER_CHECK(latter_core::record_local_pref_edit(
      latter_core::PrefKey::WAKE_WORD_MODE, "Always On", 1000U, local_eff));
  LATTER_CHECK(std::string_view(latter_core::pref_wake_word_mode_cstr()) == "Always On");
  LATTER_CHECK(!outbox.published.empty());
  LATTER_CHECK(outbox.published.back().find("set_device_prefs") != std::string::npos);
  LATTER_CHECK(outbox.published.back().find("\\\"wake_word_mode\\\":\\\"Always On\\\"") != std::string::npos);

  p.dirty_mask = 0ULL;
  outbox.published.clear();
  latter_core::link_state().ha_connected = false;
  LATTER_CHECK(latter_core::record_local_pref_edit(
      latter_core::PrefKey::TIME_FORMAT, "24-Hour", 2000U, local_eff));
  LATTER_CHECK(outbox.published.empty());
  LATTER_CHECK(p.is_24h());
  const std::string offline_dirty = latter_core::build_hello_dirty_prefs(p);
  LATTER_CHECK(offline_dirty == R"({"time_format":"24-Hour"})");

  latter_core::timer_alarm_sync_tracker() = latter_core::TimerAlarmSyncTracker{};
  auto &rs = latter_core::runtime_state();
  rs.timers.running = false;
  rs.timers.paused = false;
  rs.timers.ringing = false;
  rs.alarms.ringing = false;
  latter_core::link_state().ha_connected = true;
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);
  outbox.published.clear();

  LATTER_CHECK(!latter_core::check_and_emit_timer_alarm_state(5000U, false));
  rs.timers.running = true;
  rs.timers.remaining_sec = 120;
  LATTER_CHECK(latter_core::check_and_emit_timer_alarm_state(5250U, false));
  LATTER_CHECK(outbox.published.size() == 1U && outbox.published.back().find("timer_alarm_state") != std::string::npos);

  rs.timers.remaining_sec = 119;
  LATTER_CHECK(!latter_core::check_and_emit_timer_alarm_state(6250U, false));

  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);
  rs.timers.remaining_sec = 179;
  LATTER_CHECK(latter_core::check_and_emit_timer_alarm_state(7250U, false));
  LATTER_CHECK(outbox.published.size() == 2U);

  p = latter_core::PersistedDevicePrefs{};
  LATTER_CHECK(p.home_screen_enabled);
  LATTER_CHECK(std::string_view(latter_core::pref_start_screen_cstr(p)) == "Home");
  LATTER_CHECK(std::string_view(latter_core::pref_return_to_home_timeout_cstr(p)) == "30s");
  LATTER_CHECK(latter_core::return_to_home_timeout_ms(p) == 30000U);

  latter_core::PrefMask nav_chg{};
  uint32_t nav_eff = 0;
  LATTER_CHECK(latter_core::set_pref_by_key_str(
      p, latter_core::PrefKey::HOME_SCREEN_ENABLED, "0", nav_chg, nav_eff));
  LATTER_CHECK(!p.home_screen_enabled);
  LATTER_CHECK(std::string_view(latter_core::pref_start_screen_cstr(p)) == "Time App");
  LATTER_CHECK(latter_core::resolve_anchor_dock_app(p) == 10);
  LATTER_CHECK((nav_eff & latter_core::kPrefEffectNavPolicy) != 0U);
  LATTER_CHECK(latter_core::set_pref_by_key_str(
      p, latter_core::PrefKey::START_SCREEN, "Clock Face", nav_chg, nav_eff));
  LATTER_CHECK(latter_core::resolve_anchor_dock_app(p) == 0);

  LATTER_CHECK(latter_core::set_pref_by_key_str(
      p, latter_core::PrefKey::START_SCREEN, "Area Controls", nav_chg, nav_eff));
  LATTER_CHECK(latter_core::resolve_anchor_dock_app(p) == 6);
  LATTER_CHECK(!latter_core::should_return_to_home_on_idle(rs, p, false));

  LATTER_CHECK(latter_core::set_pref_by_key_str(
      p, latter_core::PrefKey::HOME_SCREEN_ENABLED, "1", nav_chg, nav_eff));
  rs = latter_core::DeviceRuntimeState{};
  rs.nav.gui_page = 6;
  LATTER_CHECK(latter_core::should_return_to_home_on_idle(rs, p, false));
  rs.nav.gui_page = 1;
  rs.nav.home_subpage = 0;
  LATTER_CHECK(!latter_core::should_return_to_home_on_idle(rs, p, false));
  rs.nav.gui_page = 2;
  rs.music.view = latter_core::MusicView::NOW_PLAYING;
  LATTER_CHECK(!latter_core::should_return_to_home_on_idle(rs, p, true));
  LATTER_CHECK(latter_core::should_return_to_home_on_idle(rs, p, false));
  rs.music.view = latter_core::MusicView::LIBRARY;
  LATTER_CHECK(latter_core::should_return_to_home_on_idle(rs, p, true));
  {
    latter_core::MusicView rv = latter_core::MusicView::NOW_PLAYING;
    latter_core::MusicDrilldown rd = latter_core::MusicDrilldown::NONE;
    LATTER_CHECK(latter_core::resolve_music_route_target(latter_core::RouteId::MUSIC_SPEAKERS, rv, rd) &&
                 rv == latter_core::MusicView::SPEAKERS && rd == latter_core::MusicDrilldown::NONE);
    LATTER_CHECK(latter_core::resolve_music_route_target(latter_core::RouteId::MUSIC_QUEUE, rv, rd) &&
                 rv == latter_core::MusicView::TRACK && rd == latter_core::MusicDrilldown::TRACK_QUEUE);
    LATTER_CHECK(latter_core::resolve_music_route_target(latter_core::RouteId::MUSIC_ALBUM_TRACKS, rv, rd) &&
                 rv == latter_core::MusicView::TRACK && rd == latter_core::MusicDrilldown::TRACK_ALBUM);
    LATTER_CHECK(latter_core::resolve_music_route_target(latter_core::RouteId::MUSIC_INFO, rv, rd) &&
                 rv == latter_core::MusicView::TRACK && rd == latter_core::MusicDrilldown::TRACK_INFO);
  }
  rs.nav.gui_page = 10;
  rs.nav.time_subpage = 1;
  rs.timers.running = true;
  LATTER_CHECK(!latter_core::should_return_to_home_on_idle(rs, p, false));
  rs.timers.running = false;
  LATTER_CHECK(latter_core::should_return_to_home_on_idle(rs, p, false));
  rs.nav.time_subpage = 3;
  rs.stopwatch.running = true;
  LATTER_CHECK(!latter_core::should_return_to_home_on_idle(rs, p, false));
  rs.stopwatch.running = false;
  rs.nav.gui_page = 8;
  rs.nav.tools_subpage = latter_core::ToolsSubpage::FLASHLIGHT;
  LATTER_CHECK(!latter_core::should_return_to_home_on_idle(rs, p, false));
  // Remote Control app stays active and never auto-returns to Home (D-079)
  rs.nav.gui_page = latter_core::PageId::REMOTE;
  rs.nav.remote_subpage = 0;
  LATTER_CHECK(!latter_core::should_return_to_home_on_idle(rs, p, false, false, false));
  LATTER_CHECK(!latter_core::should_return_to_home_on_idle(rs, p, false, false, true));
  rs.nav.remote_subpage = 1;
  LATTER_CHECK(!latter_core::should_return_to_home_on_idle(rs, p, false, false, false));
  LATTER_CHECK(!latter_core::should_return_to_home_on_idle(rs, p, false, false, true));
  rs.nav.remote_subpage = 0;
  LATTER_CHECK(latter_core::set_pref_by_key_str(
      p, latter_core::PrefKey::RETURN_TO_HOME_TIMEOUT, "Never", nav_chg, nav_eff));
  rs.nav.gui_page = 6;
  LATTER_CHECK(!latter_core::should_return_to_home_on_idle(rs, p, false));
}

void test_universal_shortcuts_and_pinned_app() {
  using namespace latter_ui;
  using namespace latter_core;
  reset_runtime_state();

  ShortcutItem dock_eff[kMaxEffectiveDockItems]{};
  int cnt = collect_effective_dock_items(dock_eff, kMaxEffectiveDockItems);
  LATTER_CHECK(cnt == 6);
  LATTER_CHECK(dock_eff[0].route_id == RouteId::APP_MUSIC);
  LATTER_CHECK(dock_eff[cnt - 1].route_id == RouteId::SETTINGS_ROOT);

  auto build_sc_chunk = [](uint32_t ep, uint32_t rv, int c_idx, int c_cnt,
                           const std::string &dock_json, int p_tot, const std::string &pin_json) {
    std::string d;
    JsonWriter jw(d);
    jw.begin_object();
    jw.kv_int("chunk_index", c_idx);
    jw.kv_int("chunk_count", c_cnt);
    jw.key("dock_items");
    jw.val_raw(dock_json.empty() ? "[]" : dock_json);
    jw.kv_int("pinned_total", p_tot);
    jw.key("pinned_items");
    jw.val_raw(pin_json.empty() ? "[]" : pin_json);
    jw.end_object();
    return build_proto_json_packet(ep, rv, d);
  };

  auto make_pin_slice = [](int start_i, int count_i) {
    std::string out;
    JsonWriter jw(out);
    jw.begin_array();
    for (int i = 0; i < count_i; ++i) {
      const int idx = start_i + i;
      jw.begin_object();
      if (idx == 0) {
        jw.kv_str("k", "route");
        jw.kv_str("t", "weather:moon");
        jw.kv_str("l", "Moon Phase");
      } else if (idx == 1) {
        jw.kv_str("k", "entity");
        jw.kv_str("t", "light.nursery");
        jw.kv_str("a", "toggle");
        jw.kv_str("l", "Nursery Light");
        jw.kv_str("i", "mdi:ceiling-light");
        jw.kv_int("s", 1);
      } else {
        jw.kv_str("k", "entity");
        jw.kv_str("t", "script.helper_" + std::to_string(idx));
        jw.kv_str("a", "turn_on");
        jw.kv_str("l", "Helper " + std::to_string(idx));
        jw.kv_str("i", "mdi:bell-ring");
        jw.kv_int("cf", 1);
      }
      jw.end_object();
    }
    jw.end_array();
    return out;
  };

  const std::string dock_blob =
      R"([{"k":"route","t":"app:pinned","l":"Pinned"},)"
      R"({"k":"entity","t":"script.call_jordan","a":"turn_on","l":"Call Jordan","i":"mdi:bell-ring","cf":1},)"
      R"({"k":"route","t":"weather:moon","l":"Moon Phase"}])";

  LATTER_CHECK(!parse_proto_shortcuts_payload(build_sc_chunk(7, 1, 0, 4, dock_blob, 60, make_pin_slice(0, 16))));
  LATTER_CHECK(shortcuts_state().pinned_items.empty());
  LATTER_CHECK(!parse_proto_shortcuts_payload(build_sc_chunk(7, 1, 1, 4, "", 60, make_pin_slice(16, 16))));
  LATTER_CHECK(shortcuts_state().pinned_items.empty());
  LATTER_CHECK(!parse_proto_shortcuts_payload(build_sc_chunk(7, 1, 2, 4, "", 60, make_pin_slice(32, 16))));
  LATTER_CHECK(shortcuts_state().pinned_items.empty());
  LATTER_CHECK(parse_proto_shortcuts_payload(build_sc_chunk(7, 1, 3, 4, "", 60, make_pin_slice(48, 12))));
  LATTER_CHECK(shortcuts_state().epoch == 7U && shortcuts_state().rev == 1U);
  const int per_pg = tile_grid_cols_for(LATTER_SCREEN_W, LATTER_SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                        LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT,
                                        LATTER_IS_STATIONARY != 0) *
                     tile_grid_rows_for(LATTER_SCREEN_W, LATTER_SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                        LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT,
                                        LATTER_IS_STATIONARY != 0);
  const int expected_pages = (60 + per_pg - 1) / per_pg;
  LATTER_CHECK(shortcuts_state().pinned_items.size() == 60U);
  LATTER_CHECK(pinned_total_pages() == expected_pages);
  LATTER_CHECK(!parse_proto_shortcuts_payload(build_sc_chunk(7, 1, 0, 1, dock_blob, 0, "")));

  cnt = collect_effective_dock_items(dock_eff, kMaxEffectiveDockItems);
  LATTER_CHECK(cnt == 4);
  LATTER_CHECK(count_effective_dock_items(kMaxEffectiveDockItems) == cnt);
  LATTER_CHECK(dock_eff[0].route_id == RouteId::APP_PINNED);
  LATTER_CHECK(dock_eff[1].kind == ShortcutKind::ENTITY && dock_eff[1].confirm);
  LATTER_CHECK(dock_eff[2].route_id == RouteId::WEATHER_MOON);
  LATTER_CHECK(dock_eff[3].route_id == RouteId::SETTINGS_ROOT);

  // Zero-allocation count_effective_dock_items() exact parity with collect_effective_dock_items()
  // across default dock, custom dock with duplicates/SETTINGS_ROOT/PAGE/empty entity, and max_items truncation.
  {
    ShortcutsState edge{};
    for (int lim : {0, 1, 2, 4, kMaxEffectiveDockItems}) {
      ShortcutItem tmp[kMaxEffectiveDockItems]{};
      const int want = collect_effective_dock_items(tmp, lim, edge);
      LATTER_CHECK(count_effective_dock_items(lim, edge) == want);
    }
    edge.dock_configured = true;
    edge.live_received = true;
    edge.pinned_items.push_back(ShortcutItem{ShortcutKind::ROUTE, RouteId::WEATHER_MOON, "weather:moon", "", "Moon", "", false, -1});
    edge.dock_items = {
        ShortcutItem{ShortcutKind::ROUTE, RouteId::APP_MUSIC, "app:music", "", "Music", "", false, -1},
        ShortcutItem{ShortcutKind::ROUTE, RouteId::APP_MUSIC, "app:music", "", "Dup Music", "", false, -1},
        ShortcutItem{ShortcutKind::ROUTE, RouteId::SETTINGS_ROOT, "app:settings", "", "Settings", "", false, -1},
        ShortcutItem{ShortcutKind::PAGE, RouteId::NONE, "home", "", "Legacy Page", "", false, -1},
        ShortcutItem{ShortcutKind::ENTITY, RouteId::NONE, "light.kitchen", "", "Missing Action", "", false, -1},
        ShortcutItem{ShortcutKind::ENTITY, RouteId::NONE, "light.kitchen", "toggle", "Kitchen", "mdi:lightbulb", false, 1},
        ShortcutItem{ShortcutKind::ROUTE, RouteId::APP_PINNED, "app:pinned", "", "Pinned", "", false, -1},
        ShortcutItem{ShortcutKind::ROUTE, RouteId::APP_CAMERAS, "app:cameras", "", "Cameras", "", false, -1},
        ShortcutItem{ShortcutKind::ROUTE, RouteId::APP_REMOTE, "app:remote", "", "Remote", "", false, -1},
    };
    for (int lim : {0, 1, 2, 3, 4, kMaxEffectiveDockItems}) {
      ShortcutItem tmp[kMaxEffectiveDockItems]{};
      const int want = collect_effective_dock_items(tmp, lim, edge);
      LATTER_CHECK(count_effective_dock_items(lim, edge) == want);
    }
  }

  auto &rt = runtime_state();
  rt.nav.gui_page = PageId::PINNED;
  rt.nav.pinned_menu_page = 25;
  reset_test_spies();
  proto_domain_reducer().reduce("shortcuts", 9000U);
  LATTER_CHECK(rt.nav.pinned_menu_page == expected_pages - 1);
  LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls > 0 && spy_ui_bridge().schedule_disp_calls > 0);

  std::string title, l1, l2, verb;
  bool danger = false;
  build_shortcut_confirm_copy(shortcuts_state().pinned_items[1], title, l1, l2, verb, danger);
  LATTER_CHECK(verb == "Turn Off" && !danger);
  ShortcutItem lock_it{ShortcutKind::ENTITY, RouteId::NONE, "lock.front_door", "unlock", "Front Door", "mdi:lock-open", true, 0};
  build_shortcut_confirm_copy(lock_it, title, l1, l2, verb, danger);
  LATTER_CHECK(verb == "Unlock" && danger);

  struct FakeOutbox {
    std::vector<std::string> frames;
    void publish_state(const std::string &s) { frames.push_back(s); }
  } outbox;
  const std::string sc_kid = derive_test_pin_session_key(0x23U, "7001");
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);
  latter_core::emit_shortcut_action("script.call_jordan", "turn_on", "123456789012");
  LATTER_CHECK(!outbox.frames.empty());
  std::string sc_joined;
  for (const auto &f : outbox.frames) sc_joined += f;
  LATTER_CHECK(sc_joined.find("\"s\":\"shortcut_action\"") != std::string::npos);
  LATTER_CHECK(sc_joined.find("\"entity_id\":\"script.call_jordan\"") != std::string::npos);
  LATTER_CHECK(sc_joined.find("\"code\":\"v1:" + sc_kid + ":") != std::string::npos);
  LATTER_CHECK(sc_joined.find("123456789012") == std::string::npos);
  latter_rpc::clear_pin_session_key();
}

void test_tools_games_launcher_prefs_and_stopwatch_commands() {
  using namespace latter_ui;
  using namespace latter_core;
  reset_runtime_state();

  static_assert(kPersistedPrefsVersion == 1U, "PersistedDevicePrefs NVS TLV format version == 1");
  static_assert(static_cast<size_t>(DevicePrefsField::COUNT) == 94U);
  static_assert(static_cast<uint8_t>(PrefKey::TOOLS_ITEMS) == 44U);
  static_assert(static_cast<uint8_t>(PrefKey::GAMES_ITEMS) == 45U);
  static_assert(static_cast<uint8_t>(PrefKey::DO_NOT_DISTURB) == 62U);
  static_assert(static_cast<uint8_t>(PrefKey::MUSIC_AUTO_OPEN) == 63U);
  static_assert(static_cast<uint8_t>(PrefKey::GLASS_STYLE) == 64U);
  static_assert(static_cast<uint8_t>(PrefKey::HOME_SHOW_BATTERY) == 69U);
  static_assert(static_cast<uint8_t>(PrefKey::SETTINGS_ACCESS_POLICY) == 70U);
  static_assert(static_cast<uint8_t>(PrefKey::SHOW_CLOCK_SECONDS) == 79U);
  static_assert(static_cast<uint8_t>(PrefKey::THEME_COLOR_HEX) == 80U);
  static_assert(static_cast<uint8_t>(PrefKey::WW_CUTOFF_OKAY_NABU) == 81U);
  static_assert(static_cast<uint8_t>(PrefKey::WW_CUTOFF_HEY_JARVIS) == 82U);
  static_assert(static_cast<uint8_t>(PrefKey::WW_CUTOFF_HEY_MYCROFT) == 83U);
  static_assert(static_cast<uint8_t>(PrefKey::SCREENSAVER_CLOCK_FACE) == 84U);
  static_assert(static_cast<uint8_t>(PrefKey::CLOCK_SHOW_WEATHER) == 85U);
  static_assert(static_cast<uint8_t>(PrefKey::CLOCK_SHOW_ALARM) == 86U);
  static_assert(static_cast<uint8_t>(PrefKey::NAV_BAR_OVERFLOW) == 87U);
  static_assert(static_cast<uint8_t>(PrefKey::COUNT) == 90U);

  LATTER_CHECK(std::string_view(kDefaultToolsItems) ==
               "stopwatch,level,flashlight,calculator,dice,coin_flip");
  LATTER_CHECK(std::string_view(kDefaultGamesItems) ==
               "blocks,drop_four,marbles,archery,bricks");
  LATTER_CHECK(std::string_view(persisted_prefs().tools_items) == kDefaultToolsItems);
  LATTER_CHECK(std::string_view(persisted_prefs().games_items) == kDefaultGamesItems);
  LATTER_CHECK(persisted_prefs().home_date_tap_action == 1U);
  LATTER_CHECK(std::string_view(pref_home_date_tap_cstr()) == "Overview");

  LATTER_CHECK(normalize_tools_items_csv(" coin_flip , flashlight , calendar , dice , coin_flip , bogus ") ==
               "coin_flip,flashlight,dice");
  LATTER_CHECK(normalize_tools_items_csv("") == kDefaultToolsItems);
  LATTER_CHECK(normalize_tools_items_csv("calendar,unknown") == kDefaultToolsItems);

  LATTER_CHECK(normalize_games_items_csv(" drop_four , blocks , snake , chomp , drop_four , 2048 , memory ") ==
               "drop_four,blocks");
  LATTER_CHECK(normalize_games_items_csv("") == kDefaultGamesItems);
  LATTER_CHECK(normalize_games_items_csv("2048,memory,chess") == kDefaultGamesItems);

  // ShortcutRouteCap::NO_IMU vs IMU vs universal (NONE) route capability gating
  const ShortcutRouteSpec *r_blocks = find_shortcut_route("games:blocks");
  const ShortcutRouteSpec *r_drop4 = find_shortcut_route("games:drop_four");
  const ShortcutRouteSpec *r_archery = find_shortcut_route("games:archery");
  const ShortcutRouteSpec *r_marbles = find_shortcut_route("games:marbles");
  const ShortcutRouteSpec *r_bricks = find_shortcut_route("games:bricks");
  LATTER_CHECK(r_blocks != nullptr && r_blocks->cap == ShortcutRouteCap::NO_IMU);
  LATTER_CHECK(r_drop4 != nullptr && r_drop4->cap == ShortcutRouteCap::NO_IMU);
  LATTER_CHECK(r_archery != nullptr && r_archery->cap == ShortcutRouteCap::IMU);
  LATTER_CHECK(r_marbles != nullptr && r_marbles->cap == ShortcutRouteCap::IMU);
  LATTER_CHECK(r_bricks != nullptr && r_bricks->cap == ShortcutRouteCap::NONE);
  LATTER_CHECK(find_shortcut_route("games:snake") == nullptr);
  LATTER_CHECK(find_shortcut_route("games:chomp") == nullptr);
  LATTER_CHECK(find_shortcut_route("games:2048") == nullptr);
  LATTER_CHECK(find_shortcut_route("games:memory") == nullptr);
  LATTER_CHECK(is_route_supported_on_board(RouteId::GAMES_BLOCKS) == (LATTER_HAS_IMU == 0));
  LATTER_CHECK(is_route_supported_on_board(RouteId::GAMES_DROP_FOUR) == (LATTER_HAS_IMU == 0));
  LATTER_CHECK(is_route_supported_on_board(RouteId::GAMES_ARCHERY) == (LATTER_HAS_IMU != 0));
  LATTER_CHECK(is_route_supported_on_board(RouteId::GAMES_MARBLES) == (LATTER_HAS_IMU != 0));
  LATTER_CHECK(is_route_supported_on_board(RouteId::GAMES_BRICKS));

  {
    PersistedDevicePrefs cold{};
    const std::string seed = build_hello_dirty_prefs(cold);
    LATTER_CHECK(seed.find("tools_items=") == std::string::npos);
    LATTER_CHECK(seed.find("games_items=") == std::string::npos);
  }

  reset_all_proto_rev_guards();
  auto &rt = runtime_state();
  rt.nav.gui_page = PageId::GAMES;
  rt.nav.game_carousel_idx = 5;
  rt.nav.tools_menu_page = 1;

  uint32_t eff = 0U;
  LATTER_CHECK(parse_proto_device_prefs_payload(
      build_proto_kv_packet(90, 1,
                            {{"prefs_seq", "21"},
                             {"tools_items", "dice,flashlight"},
                             {"games_items", "blocks,bricks,marbles,archery"}}),
      eff, 1200U));
  LATTER_CHECK((eff & kPrefEffectNavPolicy) != 0U && (eff & kPrefEffectRedraw) != 0U);
  LATTER_CHECK(std::string_view(persisted_prefs().tools_items) == "dice,flashlight");
  LATTER_CHECK(std::string_view(persisted_prefs().games_items) == "blocks,bricks,marbles,archery");
  LATTER_CHECK(device_prefs_state().nvs_save_pending);

  reset_test_spies();
  proto_domain_reducer().reduce("device_prefs", 1200U);
  LATTER_CHECK(spy_runtime().apply_device_prefs_effects_calls > 0);
  LATTER_CHECK(rt.nav.game_carousel_idx == (LATTER_HAS_IMU ? 2 : 1));
  LATTER_CHECK(rt.nav.tools_menu_page == 0);

  // Private latter_games CRC-32 TLV NVS high scores (decoupled from PersistedDevicePrefs)
  latter_ui::reset_game_high_scores_for_test();
  nvs_clear_private_blobs_for_test();
  latter_ui::set_game_high_score(GameId::BLOCKS, 12400);
  latter_ui::set_game_high_score(GameId::BRICKS, 320);
  latter_ui::set_game_high_score(GameId::DROP_FOUR, 740);
  LATTER_CHECK(latter_ui::get_game_high_score(GameId::BLOCKS) == 12400);
  LATTER_CHECK(latter_ui::get_game_high_score(GameId::BRICKS) == 320);
  LATTER_CHECK(latter_ui::get_game_high_score(GameId::DROP_FOUR) == 740);
  latter_ui::set_game_high_score(GameId::DROP_FOUR, 890);
  LATTER_CHECK(latter_ui::get_game_high_score(GameId::DROP_FOUR) == 890);
  LATTER_CHECK(latter_ui::flush_game_high_scores_if_dirty());
  latter_ui::reset_game_high_scores_for_test();
  LATTER_CHECK(latter_ui::get_game_high_score(GameId::BLOCKS) == 12400);
  LATTER_CHECK(latter_ui::get_game_high_score(GameId::BRICKS) == 320);
  LATTER_CHECK(latter_ui::get_game_high_score(GameId::DROP_FOUR) == 890);

  // Scoped kPrefEffectWeatherSky fires only on weather sky / sim preferences, not unrelated toggles.
  {
    PersistedDevicePrefs wx_p{};
    PrefMask wx_chg{};
    uint32_t wx_eff = 0U;
    LATTER_CHECK(set_pref_by_key_str(wx_p, PrefKey::HOME_SHOW_TIME, "0", wx_chg, wx_eff));
    LATTER_CHECK((wx_eff & kPrefEffectRedraw) != 0U && (wx_eff & kPrefEffectWeatherSky) == 0U);
    wx_eff = 0U;
    LATTER_CHECK(set_pref_by_key_str(wx_p, PrefKey::WEATHER_BACKGROUND, "0", wx_chg, wx_eff));
    LATTER_CHECK((wx_eff & kPrefEffectWeatherSky) != 0U && (wx_eff & kPrefEffectRedraw) != 0U);
    wx_eff = 0U;
    LATTER_CHECK(set_pref_by_key_str(wx_p, PrefKey::WEATHER_APP_BACKGROUND, "0", wx_chg, wx_eff));
    LATTER_CHECK((wx_eff & kPrefEffectWeatherSky) != 0U && (wx_eff & kPrefEffectRedraw) != 0U);
  }

  LATTER_CHECK(save_persisted_prefs());
  const std::vector<uint8_t> raw_nvs = encode_persisted_prefs_tlv(persisted_prefs());
  PersistedDevicePrefs restored{};
  LATTER_CHECK(decode_persisted_prefs_tlv(raw_nvs.data(), raw_nvs.size(), restored));
  LATTER_CHECK(std::string_view(restored.tools_items) == "dice,flashlight");
  LATTER_CHECK(std::string_view(restored.games_items) == "blocks,bricks,marbles,archery");

  // Truncated TLV blob is cleanly rejected; full TLV blob restores intact
  PersistedDevicePrefs prefix_dst{};
  prefix_dst.manual_brightness = 99U;
  LATTER_CHECK(!load_persisted_prefs_from_buffer(raw_nvs.data(), raw_nvs.size() / 2U, prefix_dst));
  LATTER_CHECK(prefix_dst.manual_brightness == 99U);
  LATTER_CHECK(load_persisted_prefs_from_buffer(raw_nvs.data(), raw_nvs.size(), prefix_dst));
  LATTER_CHECK(std::string_view(prefix_dst.tools_items) == "dice,flashlight");
  LATTER_CHECK(std::string_view(prefix_dst.games_items) == "blocks,bricks,marbles,archery");

  PersistedDevicePrefs empty_nvs{};
  empty_nvs.tools_items[0] = '\0';
  empty_nvs.games_items[0] = '\0';
  clamp_prefs_to_capabilities(empty_nvs);
  LATTER_CHECK(std::string_view(empty_nvs.tools_items) == kDefaultToolsItems);
  LATTER_CHECK(std::string_view(empty_nvs.games_items) == kDefaultGamesItems);

  eff = 0U;
  LATTER_CHECK(parse_proto_device_prefs_payload(
      build_proto_kv_packet(90, 2, {{"prefs_seq", "22"}, {"tools_items", ""}, {"games_items", ""}}),
      eff, 1500U));
  LATTER_CHECK(std::string_view(persisted_prefs().tools_items) == kDefaultToolsItems);
  LATTER_CHECK(std::string_view(persisted_prefs().games_items) == kDefaultGamesItems);

  // Wake-word Custom sensitivity & per-model quantized cutoffs (77..254) clamp, emit kPrefEffectWakeWordSens,
  // and round-trip cleanly through Protocol v1 device_prefs payloads.
  {
    PersistedDevicePrefs ww_p{};
    PrefMask ww_chg{};
    uint32_t ww_eff = 0U;
    LATTER_CHECK(std::string_view(pref_ww_sens_cstr(ww_p.ww_sens_okay_nabu)) == "Slightly sensitive");
    LATTER_CHECK(ww_p.ww_cutoff_okay_nabu == 230U);
    LATTER_CHECK(ww_p.ww_cutoff_hey_jarvis == 251U);
    LATTER_CHECK(ww_p.ww_cutoff_hey_mycroft == 254U);

    LATTER_CHECK(set_pref_by_key_str(ww_p, PrefKey::WW_SENS_OKAY_NABU, "Custom", ww_chg, ww_eff));
    LATTER_CHECK((ww_eff & kPrefEffectWakeWordSens) != 0U);
    LATTER_CHECK(get_pref_value_str(PrefKey::WW_SENS_OKAY_NABU, ww_p) == "Custom");

    ww_eff = 0U;
    LATTER_CHECK(set_pref_by_key_str(ww_p, PrefKey::WW_CUTOFF_OKAY_NABU, "50", ww_chg, ww_eff));
    LATTER_CHECK(ww_p.ww_cutoff_okay_nabu == 77U && (ww_eff & kPrefEffectWakeWordSens) != 0U);

    ww_eff = 0U;
    LATTER_CHECK(set_pref_by_key_str(ww_p, PrefKey::WW_CUTOFF_OKAY_NABU, "255", ww_chg, ww_eff));
    LATTER_CHECK(ww_p.ww_cutoff_okay_nabu == 254U && (ww_eff & kPrefEffectWakeWordSens) != 0U);
    LATTER_CHECK(get_pref_value_str(PrefKey::WW_CUTOFF_OKAY_NABU, ww_p) == "254");

    uint32_t parse_eff = 0U;
    LATTER_CHECK(parse_proto_device_prefs_payload(
        build_proto_kv_packet(90, 3,
                              {{"prefs_seq", "23"},
                               {"ww_sens_hey_jarvis", "Custom"},
                               {"ww_cutoff_hey_jarvis", "252"},
                               {"ww_cutoff_hey_mycroft", "240"}}),
        parse_eff, 1600U));
    LATTER_CHECK((parse_eff & kPrefEffectWakeWordSens) != 0U);
    LATTER_CHECK(std::string_view(pref_ww_sens_cstr(persisted_prefs().ww_sens_hey_jarvis)) == "Custom");
    LATTER_CHECK(persisted_prefs().ww_cutoff_hey_jarvis == 252U);
    LATTER_CHECK(persisted_prefs().ww_cutoff_hey_mycroft == 240U);
  }

  {
    ToolsLauncherItemSpec items[kMaxToolsLauncherItems]{};
    int n = collect_tools_launcher_items_for("level,stopwatch,coin_flip", true, true, items);
    LATTER_CHECK(n == 3);
    LATTER_CHECK(items[0].id == ToolsSubpage::LEVEL && std::string_view(items[0].label) == "Level");
    LATTER_CHECK(items[1].id == ToolsSubpage::STOPWATCH && std::string_view(items[1].label) == "Chronograph");
    LATTER_CHECK(items[2].id == ToolsSubpage::COIN_FLIP && std::string_view(items[2].label) == "Coin Flip");

    n = collect_tools_launcher_items_for("stopwatch,level", false, false, items, kMaxToolsLauncherItems);
    LATTER_CHECK(n == 0);

    n = collect_tools_launcher_items_for(kDefaultToolsItems, true, true, items);
    LATTER_CHECK(n == 6);
    n = collect_tools_launcher_items_for(kDefaultToolsItems, false, false, items);
    LATTER_CHECK(n == 4);
    const int per_pg = std::max(
        1,
        tile_grid_cols_for(LATTER_SCREEN_W, LATTER_SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                           LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT,
                           LATTER_IS_STATIONARY != 0) *
            tile_grid_rows_for(LATTER_SCREEN_W, LATTER_SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                               LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT,
                               LATTER_IS_STATIONARY != 0));
    const int active_cnt = active_tools_launcher_item_count(persisted_prefs());
    LATTER_CHECK(active_tools_launcher_page_count(persisted_prefs()) ==
                 std::max(1, (active_cnt + per_pg - 1) / per_pg));

    int g_ids[kMaxGamesLauncherItems]{};
    const int gc_no_imu = collect_enabled_games_for(kDefaultGamesItems, false, g_ids);
    LATTER_CHECK(gc_no_imu == 3 && g_ids[0] == GameId::BLOCKS &&
                 g_ids[1] == GameId::DROP_FOUR && g_ids[2] == GameId::BRICKS);
    const int gc_imu = collect_enabled_games_for(kDefaultGamesItems, true, g_ids);
    LATTER_CHECK(gc_imu == 3 && g_ids[0] == GameId::MARBLES &&
                 g_ids[1] == GameId::ARCHERY && g_ids[2] == GameId::BRICKS);
    const int gc_custom = collect_enabled_games_for("drop_four,bricks,chomp,marbles", true, g_ids);
    LATTER_CHECK(gc_custom == 2 && g_ids[0] == GameId::BRICKS && g_ids[1] == GameId::MARBLES);
    LATTER_CHECK(collect_enabled_games_for("unknown,2048,memory,chomp", false, g_ids) == 0);
  }

  reset_runtime_state();
  MockRpcOutbox sw_box{};
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&sw_box);
  link_state().ha_connected = true;
  auto &rs = runtime_state();

  LATTER_CHECK(!latter_core::check_and_emit_timer_alarm_state(1000U, false));
  LATTER_CHECK(sw_box.published.empty());

  rs.stopwatch.running = true;
  rs.stopwatch.start_time_ms = 1000U;
  rs.stopwatch.elapsed_ms = 0U;
  LATTER_CHECK(latter_core::check_and_emit_timer_alarm_state(1000U, false));
  LATTER_CHECK(sw_box.published.size() == 1U);
  LATTER_CHECK(sw_box.published.back().find("\"stopwatch_running\":\"1\"") != std::string::npos);

  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&sw_box);
  LATTER_CHECK(!latter_core::check_and_emit_timer_alarm_state(4000U, false));
  LATTER_CHECK(sw_box.published.size() == 1U);

  rs.timers.running = true;
  rs.timers.remaining_sec = 60;
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&sw_box);
  LATTER_CHECK(latter_core::check_and_emit_timer_alarm_state(5000U, false));
  LATTER_CHECK(sw_box.published.size() == 2U);

  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&sw_box);
  rs.timers.remaining_sec = 58;
  rs.stopwatch.start_time_ms = 1000U;
  LATTER_CHECK(!latter_core::check_and_emit_timer_alarm_state(7000U, false));
  rs.stopwatch.start_time_ms = 0U;
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&sw_box);
  LATTER_CHECK(latter_core::check_and_emit_timer_alarm_state(25000U, false));
  LATTER_CHECK(sw_box.published.size() == 3U);
  LATTER_CHECK(sw_box.published.back().find("\"stopwatch_elapsed_sec\":\"25\"") != std::string::npos);

  rs.timers.running = false;
  rs.stopwatch.running = false;
  rs.stopwatch.elapsed_ms = 27400U;
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&sw_box);
  LATTER_CHECK(latter_core::check_and_emit_timer_alarm_state(27400U, false));
  LATTER_CHECK(sw_box.published.size() == 4U);

  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&sw_box);
  LATTER_CHECK(latter_core::check_and_emit_timer_alarm_state(28000U, /*force_if_active=*/true));
  LATTER_CHECK(sw_box.published.size() == 5U);

  rs.stopwatch.elapsed_ms = 42000U;
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&sw_box);
  LATTER_CHECK(latter_core::check_and_emit_timer_alarm_state(28500U, false));
  LATTER_CHECK(sw_box.published.size() == 6U);

  dirty_band() = DirtyBandTracker{};
  dirty_band().begin_frame(PageId::TIME, 3, 0U, false);
  mark_dirty_band(10, 30);
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&sw_box);
  sw_box.published.clear();
  const auto rst_sw_eff = latter_core::handle_device_cmd_reset_stopwatch(29000U);
  LATTER_CHECK(rst_sw_eff.apply_power && !rst_sw_eff.stop_sound);
  LATTER_CHECK(!rs.stopwatch.running && rs.stopwatch.elapsed_ms == 0U && rs.stopwatch.lap_count == 0U);
  dirty_band().begin_frame(PageId::TIME, 3, 0U, false);
  LATTER_CHECK(dirty_band().is_full());
  LATTER_CHECK(!sw_box.published.empty());

  timer_slots()[0].duration_sec = 300;
  timer_slots()[0].remaining_sec = 95;
  timer_slots()[0].running = true;
  timer_slots()[0].target_ms = 125000U;
  timer_slots()[1].duration_sec = 600;
  timer_slots()[1].remaining_sec = 210;
  timer_slots()[1].paused = true;
  rs.timers.ringing = true;
  rs.timers.va_timer_name = "Tea";
  rs.nav.home_subpage = 2;
  sync_multi_timer_state();
  mark_dirty_band(20, 40);
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&sw_box);
  sw_box.published.clear();

  const auto can_tmr_eff = latter_core::handle_device_cmd_cancel_timer(30000U);
  LATTER_CHECK(can_tmr_eff.stop_sound && can_tmr_eff.sync_brightness && can_tmr_eff.apply_power);
  LATTER_CHECK(!rs.timers.running && !rs.timers.paused && !rs.timers.ringing);
  LATTER_CHECK(timer_slots()[0].remaining_sec == 300 && !timer_slots()[0].running);
  LATTER_CHECK(timer_slots()[1].remaining_sec == 600 && !timer_slots()[1].paused);
  LATTER_CHECK(rs.timers.va_timer_name.empty() && rs.nav.home_subpage == 0);
  dirty_band().begin_frame(PageId::TIME, 1, 0U, false);
  LATTER_CHECK(dirty_band().is_full());

  auto &prefs = persisted_prefs();
  prefs.alarms[1].hour = 6;
  prefs.alarms[1].minute = 45;
  prefs.alarms[1].enabled = true;
  prefs.alarms[1].recurrence = 3;
  rs.alarms.ringing = true;
  rs.alarms.ringing_idx = 2;
  rs.alarms.snooze_until = 99999U;
  rs.timers.ringing = true;
  mark_dirty_band(10, 40);
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&sw_box);
  sw_box.published.clear();

  const auto dis_eff = latter_core::handle_device_cmd_dismiss_ringing(35000U);
  LATTER_CHECK(dis_eff.stop_sound && dis_eff.sync_brightness && dis_eff.apply_power);
  LATTER_CHECK(!rs.alarms.ringing && !rs.timers.ringing && rs.alarms.snooze_until == 0U);
  LATTER_CHECK(!prefs.alarms[1].enabled);
  dirty_band().begin_frame(PageId::TIME, 2, 0U, false);
  LATTER_CHECK(dirty_band().is_full());

  std::string all_frames;
  for (const auto &fr : sw_box.published) all_frames += fr;
  LATTER_CHECK(all_frames.find("set_device_prefs") != std::string::npos);
  LATTER_CHECK(all_frames.find("timer_alarm_state") != std::string::npos);
  LATTER_CHECK(all_frames.find("\"ringing\":\"0\"") != std::string::npos);

  const std::string sys_yaml = read_repo_files({
      "../../modules/system_core.yaml",
      "../../components/latter_core/latter_runtime.cpp",
      "../../components/latter_core/latter_runtime_audio.cpp",
      "../../components/latter_core/latter_runtime_media.cpp",
      "../../components/latter_core/latter_runtime_power.cpp",
      "../../components/latter_core/device_sync_controllers.cpp",
  });
  const std::string tools_cpp = read_repo_file("../../components/latter_ui/page_tools.cpp");
  const std::string games_cpp = read_repo_file("../../components/latter_ui/page_games.cpp");
  const std::string ui_doc = read_repo_file("../../docs/device-ui-design.md");
  const std::string ui_archive = read_repo_file("../../docs/archive/device-ui-decisions-v0.9.md");
  LATTER_CHECK(sys_yaml.find("sv_cmd == \"dismiss_ringing\"") != std::string::npos);
  LATTER_CHECK(sys_yaml.find("sv_cmd == \"cancel_timer\"") != std::string::npos);
  LATTER_CHECK(sys_yaml.find("sv_cmd == \"reset_stopwatch\"") != std::string::npos);
  LATTER_CHECK(tools_cpp.find("collect_tools_launcher_items(") != std::string::npos);
  LATTER_CHECK(games_cpp.find("collect_enabled_games(") != std::string::npos);
  LATTER_CHECK(ui_doc.find("| D-057 |") != std::string::npos);
  LATTER_CHECK(ui_archive.find("### D-057:") != std::string::npos);
}

void test_bedtime_mode_d063() {
  using namespace latter_ui;
  using namespace latter_core;
  reset_runtime_state();

  static_assert(is_hour_in_bedtime_window(22, 22U, 7U));
  static_assert(is_hour_in_bedtime_window(2, 22U, 7U));
  static_assert(!is_hour_in_bedtime_window(7, 22U, 7U));
  static_assert(!is_hour_in_bedtime_window(21, 22U, 7U));
  static_assert(is_hour_in_bedtime_window(1, 1U, 6U));
  static_assert(!is_hour_in_bedtime_window(0, 1U, 6U));
  static_assert(!is_hour_in_bedtime_window(6, 1U, 6U));
  static_assert(!is_hour_in_bedtime_window(22, 22U, 22U));

  BedtimeScheduleTracker tr{};
  LATTER_CHECK(tr.evaluate_hour(false, 22U, 7U, 23) == -1);
  LATTER_CHECK(tr.evaluate_hour(true, 22U, 7U, 23) == 1);
  LATTER_CHECK(tr.evaluate_hour(true, 22U, 7U, 23) == -1);
  LATTER_CHECK(tr.evaluate_hour(true, 22U, 7U, 0) == -1);
  LATTER_CHECK(tr.evaluate_hour(true, 22U, 7U, 6) == -1);
  LATTER_CHECK(tr.evaluate_hour(true, 22U, 7U, 7) == 0);
  LATTER_CHECK(tr.evaluate_hour(true, 22U, 7U, 12) == -1);
  LATTER_CHECK(tr.evaluate_hour(true, 22U, 7U, 22) == 1);

  LATTER_CHECK(clamp_idle_timeout_for_bedtime(0U, false) == 0U);
  LATTER_CHECK(clamp_idle_timeout_for_bedtime(0U, true) == kBedtimeIdleTimeoutMs);

  DisplayLifecycleController dlc{};
  int nav_ps = 0;
  uint32_t sleep_ts = 1000U;
  uint32_t sb_ts = 1000U;
  bool greet = false;
  DisplaySupervisorInputs d_in{};
  d_in.wake_greeting_enabled = true;
  d_in.bedtime_active = true;
  d_in.panel_brightness_on = true;
  (void)dlc.evaluate_1s(2000000U, d_in, nav_ps, sleep_ts, sb_ts, greet);
  LATTER_CHECK(!greet);

  static_assert(should_suppress_alert_in_bedtime(true, AlertPriority::Normal));
  static_assert(should_suppress_alert_in_bedtime(true, parse_alert_priority("warning")));
  static_assert(!should_suppress_alert_in_bedtime(true, AlertPriority::Critical));
  static_assert(!should_suppress_alert_in_bedtime(false, AlertPriority::Normal));

  {
    PersistedDevicePrefs cold{};
    const std::string seed = build_hello_dirty_prefs(cold);
    LATTER_CHECK(seed.find("bedtime_active=") == std::string::npos);
  }
  reset_all_proto_rev_guards();
  uint32_t eff = 0U;
  LATTER_CHECK(parse_proto_device_prefs_payload(
      build_proto_kv_packet(95, 1,
                            {{"prefs_seq", "55"},
                             {"bedtime_active", "1"},
                             {"bedtime_display", "Ambient Clock"},
                             {"bedtime_schedule", "1"},
                             {"bedtime_start_hour", "21"},
                             {"bedtime_end_hour", "6"}}),
      eff, 3000U));
  LATTER_CHECK((eff & kPrefEffectBedtime) != 0U && (eff & kPrefEffectBrightness) != 0U);
  const auto &p = persisted_prefs();
  LATTER_CHECK(p.bedtime_active && p.bedtime_schedule);
  LATTER_CHECK(std::string_view(pref_bedtime_display_cstr(p)) == "Ambient Clock");
  LATTER_CHECK(p.bedtime_start_hour == 21U && p.bedtime_end_hour == 6U);
  {
    PersistedDevicePrefs fp = p;
    fp.screensaver_style = static_cast<uint8_t>(ScreensaverStyle::Fireworks);
    fp.clock_face = static_cast<uint8_t>(ClockFaceStyle::Chronograph);
    fp.screensaver_clock_face = 8U;  // Live Weather
    LATTER_CHECK(std::string_view(effective_screensaver_style_cstr(fp)) == "Clock Face");
    // D-063: Bedtime Mode forces dim 0-FPS Minimal Digital even when Live Weather is selected
    LATTER_CHECK(effective_screensaver_clock_face(fp, runtime_state(), 3000U) ==
                 static_cast<uint8_t>(ClockFaceStyle::MinimalDigital));
    fp.bedtime_active = false;
    LATTER_CHECK(std::string_view(effective_screensaver_style_cstr(fp)) == "Fireworks");
    LATTER_CHECK(effective_screensaver_clock_face(fp, runtime_state(), 3000U) ==
                 static_cast<uint8_t>(ClockFaceStyle::LiveWeather));
    // D-090 lifted: Chronograph persists cleanly on every display geometry
    clamp_prefs_to_capabilities(fp);
    LATTER_CHECK(fp.clock_face == static_cast<uint8_t>(ClockFaceStyle::Chronograph));
    // New tail prefs round-trip via get/set string helpers
    PrefMask ch{};
    uint32_t fx = 0U;
    LATTER_CHECK(set_pref_by_key_str(fp, PrefKey::SCREENSAVER_CLOCK_FACE, "Nixie Tube", ch, fx));
    LATTER_CHECK(get_pref_value_str(PrefKey::SCREENSAVER_CLOCK_FACE, fp) == "Nixie Tube");
    LATTER_CHECK(set_pref_by_key_str(fp, PrefKey::SCREENSAVER_STYLE, "Camera View", ch, fx));
    LATTER_CHECK(fp.screensaver_style_enum() == ScreensaverStyle::CameraView);
    LATTER_CHECK((fx & kPrefEffectScreensaverChange) != 0U);
    LATTER_CHECK(set_pref_by_key_str(fp, PrefKey::SCREENSAVER_CAMERA_LAYOUT, "Single", ch, fx));
    LATTER_CHECK(get_pref_value_str(PrefKey::SCREENSAVER_CAMERA_LAYOUT, fp) == "Single");
    LATTER_CHECK(fp.screensaver_camera_layout_enum() == ScreensaverCameraLayout::Single);
    LATTER_CHECK((fx & kPrefEffectScreensaverChange) != 0U);
    LATTER_CHECK(set_pref_by_key_str(fp, PrefKey::SCREENSAVER_CAMERA_CLOCK, "1", ch, fx));
    LATTER_CHECK(get_pref_value_str(PrefKey::SCREENSAVER_CAMERA_CLOCK, fp) == "1");
    LATTER_CHECK(fp.screensaver_camera_clock);
    LATTER_CHECK((fx & kPrefEffectScreensaverChange) != 0U);

    // D-119: resolve_screensaver_camera_targets() unit tests
    {
      const std::vector<CameraRecord> cams_empty{};
      const std::vector<CameraRecord> cams5 = {
          CameraRecord{"camera.front", "Front", "yard", 1U, ""},
          CameraRecord{"camera.driveway", "Driveway", "yard", 65U, ""},  // bit 6 = pinned (64) | rtsp (1)
          CameraRecord{"camera.back", "Back", "yard", 1U, ""},
          CameraRecord{"camera.garage", "Garage", "garage", 1U, ""},
          CameraRecord{"camera.side", "Side", "yard", 1U, ""},
      };
      const std::vector<CameraRecord> cams1 = {
          CameraRecord{"camera.front", "Front", "yard", 1U, ""},
      };
      const std::vector<CameraRecord> cams2 = {
          CameraRecord{"camera.front", "Front", "yard", 1U, ""},
          CameraRecord{"camera.back", "Back", "yard", 1U, ""},
      };

      // 0 cameras -> empty
      const auto s_empty = resolve_screensaver_camera_targets(cams_empty, "", 0U);
      LATTER_CHECK(!s_empty.is_grid && s_empty.count == 0);

      // Auto Grid -> first 4 visible
      const auto s_grid_auto = resolve_screensaver_camera_targets(cams5, "", 0U);
      LATTER_CHECK(s_grid_auto.is_grid && s_grid_auto.count == 4);
      LATTER_CHECK(s_grid_auto.entity_ids[0] == "camera.front");
      LATTER_CHECK(s_grid_auto.entity_ids[3] == "camera.garage");

      // Custom Grid -> deduplicates, filters stale, preserves custom order
      const auto s_grid_custom = resolve_screensaver_camera_targets(
          cams5, "camera.back|camera.side,camera.missing,camera.front,camera.side,camera.garage", 0U);
      LATTER_CHECK(s_grid_custom.is_grid && s_grid_custom.count == 3);
      LATTER_CHECK(s_grid_custom.entity_ids[0] == "camera.side");
      LATTER_CHECK(s_grid_custom.entity_ids[1] == "camera.front");
      LATTER_CHECK(s_grid_custom.entity_ids[2] == "camera.garage");

      // Single-camera Grid degrades cleanly to non-grid full-screen single
      const auto s_grid_one = resolve_screensaver_camera_targets(cams1, "", 0U);
      LATTER_CHECK(!s_grid_one.is_grid && s_grid_one.count == 1 &&
                   s_grid_one.entity_ids[0] == "camera.front");

      // Auto Single -> prefers pinned camera, else first visible
      const auto s_single_pin = resolve_screensaver_camera_targets(cams5, "", 1U);
      LATTER_CHECK(!s_single_pin.is_grid && s_single_pin.count == 1 &&
                   s_single_pin.entity_ids[0] == "camera.driveway");
      const auto s_single_first = resolve_screensaver_camera_targets(cams2, "", 1U);
      LATTER_CHECK(!s_single_first.is_grid && s_single_first.count == 1 &&
                   s_single_first.entity_ids[0] == "camera.front");

      // Custom Single -> honors explicit pick and falls back to pinned when stale
      const auto s_single_custom = resolve_screensaver_camera_targets(
          cams5, "camera.garage|camera.side,camera.back", 1U);
      LATTER_CHECK(!s_single_custom.is_grid && s_single_custom.count == 1 &&
                   s_single_custom.entity_ids[0] == "camera.garage");
      const auto s_single_stale = resolve_screensaver_camera_targets(
          cams5, "camera.deleted|", 1U);
      LATTER_CHECK(!s_single_stale.is_grid && s_single_stale.count == 1 &&
                   s_single_stale.entity_ids[0] == "camera.driveway");
    }
    LATTER_CHECK(set_pref_by_key_str(fp, PrefKey::CLOCK_SHOW_WEATHER, "0", ch, fx));
    LATTER_CHECK(get_pref_value_str(PrefKey::CLOCK_SHOW_WEATHER, fp) == "0");
    LATTER_CHECK(set_pref_by_key_str(fp, PrefKey::CLOCK_SHOW_ALARM, "0", ch, fx));
    LATTER_CHECK(get_pref_value_str(PrefKey::CLOCK_SHOW_ALARM, fp) == "0");
  }
  LATTER_CHECK(format_agenda_time_label("TODAY 14:30", false) == "TODAY 2:30 PM");
  LATTER_CHECK(format_agenda_time_label("TODAY 14:30", true) == "TODAY 14:30");
  LATTER_CHECK(format_agenda_time_label("TODAY 00:05", false) == "TODAY 12:05 AM");
  LATTER_CHECK(format_agenda_time_label("TOM 12:00", false) == "TOM 12:00 PM");
  LATTER_CHECK(format_agenda_time_label("NOV 08 09:15", false) == "NOV 08 9:15 AM");
  LATTER_CHECK(format_agenda_time_label("TODAY ALL DAY", false) == "TODAY ALL DAY");
  LATTER_CHECK(format_agenda_time_label("NOV 08", false) == "NOV 08");

  char sched_buf[36]{};
  format_schedule_range_label(7, 20, false, sched_buf, sizeof(sched_buf));
  LATTER_CHECK(std::string_view(sched_buf) == "Schedule: 7AM-8PM");
  format_schedule_range_label(7, 20, true, sched_buf, sizeof(sched_buf));
  LATTER_CHECK(std::string_view(sched_buf) == "Schedule: 07:00-20:00");
  format_schedule_range_label(0, 12, false, sched_buf, sizeof(sched_buf));
  LATTER_CHECK(std::string_view(sched_buf) == "Schedule: 12AM-12PM");
}

void test_full_spectrum_brightness_d065() {
  using namespace latter_ui;
  using namespace latter_core;

  LATTER_CHECK(hal_map_perceptual_u32(0.0f, 10U, 255U, 2.20f) == 0U);
  LATTER_CHECK(hal_map_perceptual_u32(0.00005f, 10U, 255U, 2.20f) == 0U);

  LATTER_CHECK(hal_map_dcs_brightness(0.0f) == 0U);
  LATTER_CHECK(hal_map_dcs_brightness(0.01f) == 2U);
  LATTER_CHECK(hal_map_dcs_brightness(0.02f) > hal_map_dcs_brightness(0.01f));
  LATTER_CHECK(hal_map_dcs_brightness(0.03f) > hal_map_dcs_brightness(0.02f));
  LATTER_CHECK(hal_map_dcs_brightness(1.00f) == 255U);
  const uint8_t dcs_35 = hal_map_dcs_brightness(0.35f);
  const uint8_t dcs_50 = hal_map_dcs_brightness(0.50f);
  LATTER_CHECK(dcs_35 >= 55U && dcs_35 <= 65U);
  LATTER_CHECK(dcs_50 > dcs_35 && dcs_50 < 128U);
  uint8_t prev_dcs = 0U;
  for (int pct = 1; pct <= 100; ++pct) {
    const uint8_t cur = hal_map_dcs_brightness(static_cast<float>(pct) * 0.01f);
    LATTER_CHECK(cur >= 2U && cur > prev_dcs);
    prev_dcs = cur;
  }

  LATTER_CHECK(hal_backlight_max_duty(12U) == 4095U);
  LATTER_CHECK(hal_map_pwm_on_duty(0.0f, 12U, 1U, 1000U) == 0U);
  const uint32_t pwm_fet_1 = hal_map_pwm_on_duty(0.01f, 12U, 1U, 1000U);
  const uint32_t pwm_fet_2 = hal_map_pwm_on_duty(0.02f, 12U, 1U, 1000U);
  const uint32_t pwm_fet_3 = hal_map_pwm_on_duty(0.03f, 12U, 1U, 1000U);
  const uint32_t pwm_fet_35 = hal_map_pwm_on_duty(0.35f, 12U, 1U, 1000U);
  const uint32_t pwm_fet_50 = hal_map_pwm_on_duty(0.50f, 12U, 1U, 1000U);
  const uint32_t pwm_fet_100 = hal_map_pwm_on_duty(1.00f, 12U, 1U, 1000U);
  LATTER_CHECK(pwm_fet_1 == 4U);
  LATTER_CHECK(pwm_fet_2 > pwm_fet_1 && pwm_fet_3 > pwm_fet_2);
  LATTER_CHECK(pwm_fet_35 > 500U && pwm_fet_35 < 650U);
  LATTER_CHECK(pwm_fet_50 > pwm_fet_35 && pwm_fet_50 < 2048U);
  LATTER_CHECK(pwm_fet_100 == 4095U);

  LATTER_CHECK(hal_map_pwm_on_duty(0.0f, 12U, 478U, 1000U) == 0U);
  const uint32_t pwm_rc_1 = hal_map_pwm_on_duty(0.01f, 12U, 478U, 1000U);
  const uint32_t pwm_rc_2 = hal_map_pwm_on_duty(0.02f, 12U, 478U, 1000U);
  const uint32_t pwm_rc_3 = hal_map_pwm_on_duty(0.03f, 12U, 478U, 1000U);
  const uint32_t pwm_rc_5 = hal_map_pwm_on_duty(0.05f, 12U, 478U, 1000U);
  const uint32_t pwm_rc_35 = hal_map_pwm_on_duty(0.35f, 12U, 478U, 1000U);
  const uint32_t pwm_rc_50 = hal_map_pwm_on_duty(0.50f, 12U, 478U, 1000U);
  const uint32_t pwm_rc_100 = hal_map_pwm_on_duty(1.00f, 12U, 478U, 1000U);
  LATTER_CHECK(pwm_rc_1 == 1957U);
  LATTER_CHECK(pwm_rc_2 > pwm_rc_1 && pwm_rc_3 > pwm_rc_2 && pwm_rc_5 > pwm_rc_3);
  LATTER_CHECK(pwm_rc_35 > 2200U && pwm_rc_35 < 2350U);
  LATTER_CHECK(pwm_rc_50 > pwm_rc_35 && pwm_rc_50 < 3030U);
  LATTER_CHECK(pwm_rc_100 == 4095U);

  LATTER_CHECK(std::fabs(resolve_screensaver_brightness(1.00f) - 0.45f) < 1e-4f);
  LATTER_CHECK(std::fabs(resolve_screensaver_brightness(0.80f) - 0.36f) < 1e-4f);
  LATTER_CHECK(std::fabs(resolve_screensaver_brightness(0.10f) - 0.045f) < 1e-4f);
  LATTER_CHECK(std::fabs(resolve_screensaver_brightness(0.02f) - 0.01f) < 1e-4f);
  LATTER_CHECK(std::fabs(resolve_screensaver_brightness(0.01f) - 0.01f) < 1e-4f);
  LATTER_CHECK(std::fabs(resolve_screensaver_brightness(0.08f, true) - 0.056f) < 1e-4f);
  LATTER_CHECK(std::fabs(resolve_bedtime_ambient_brightness(0.15f) - 0.0525f) < 1e-4f);
  LATTER_CHECK(std::fabs(resolve_bedtime_ambient_brightness(0.05f) - 0.0175f) < 1e-4f);
  LATTER_CHECK(std::fabs(resolve_bedtime_ambient_brightness(0.02f) - 0.01f) < 1e-4f);
  LATTER_CHECK(std::fabs(resolve_bedtime_ambient_brightness(0.01f) - 0.01f) < 1e-4f);

  // Hybrid hardware backlight + Bayer-dithered RGB565 sub-floor luma toe (D-137)
  // Non-subfloor boards (subfloor_toe_pct = 0) keep unity 256/256 gain and unchanged hardware duty
  LATTER_CHECK(hal_map_subfloor_gain_q8(0.0f, 0U, 42U) == 256U);
  LATTER_CHECK(hal_map_subfloor_gain_q8(0.01f, 0U, 42U) == 256U);
  LATTER_CHECK(hal_map_subfloor_gain_q8(0.10f, 0U, 42U) == 256U);
  LATTER_CHECK(hal_map_pwm_on_duty_with_subfloor(0.05f, 12U, 1U, 1000U, 0U) ==
               hal_map_pwm_on_duty(0.05f, 12U, 1U, 1000U));

  // Desk analog boost profile: duty_min_pm=478 (1957/4095), subfloor_toe_pct=15, subfloor_min_q8=42
  LATTER_CHECK(hal_map_subfloor_gain_q8(0.0f, 15U, 42U) == 256U);
  LATTER_CHECK(hal_map_pwm_on_duty_with_subfloor(0.0f, 12U, 478U, 1000U, 15U) == 0U);
  uint16_t prev_gain = 0U;
  for (int pct = 1; pct <= 14; ++pct) {
    const float f = static_cast<float>(pct) * 0.01f;
    const uint32_t duty = hal_map_pwm_on_duty_with_subfloor(f, 12U, 478U, 1000U, 15U);
    const uint16_t gain = hal_map_subfloor_gain_q8(f, 15U, 42U);
    LATTER_CHECK(duty == 1957U);
    LATTER_CHECK(gain >= 42U && gain < 256U && gain > prev_gain);
    prev_gain = gain;
  }
  LATTER_CHECK(hal_map_subfloor_gain_q8(0.01f, 15U, 42U) == 42U);
  LATTER_CHECK(hal_map_subfloor_gain_q8(0.14f, 15U, 42U) == 241U);
  LATTER_CHECK(hal_map_subfloor_gain_q8(0.15f, 15U, 42U) == 256U);
  LATTER_CHECK(hal_map_pwm_on_duty_with_subfloor(0.15f, 12U, 478U, 1000U, 15U) == 1957U);
  uint32_t prev_hw = 1957U;
  for (int pct = 16; pct <= 100; ++pct) {
    const float f = static_cast<float>(pct) * 0.01f;
    const uint32_t duty = hal_map_pwm_on_duty_with_subfloor(f, 12U, 478U, 1000U, 15U);
    const uint16_t gain = hal_map_subfloor_gain_q8(f, 15U, 42U);
    LATTER_CHECK(gain == 256U);
    LATTER_CHECK(duty > prev_hw && duty <= 4095U);
    prev_hw = duty;
  }
  LATTER_CHECK(prev_hw == 4095U);

  // 4x4 Bayer-dithered SWAR RGB565 scanline scaling: exact black preservation, zero channel bleed,
  // unbiased spatial mean, and byte-swap endianness parity
  {
    std::vector<uint16_t> fb(static_cast<size_t>(SCREEN_W) * 8U, 0x0000U);
    for (int mode : {1, 2, 3, 4}) {
      std::fill(fb.begin(), fb.end(), uint16_t{0x0000U});
      apply_subfloor_gain_rgb565_band(fb.data(), 0, 7, 42U, mode);
      for (uint16_t px : fb) LATTER_CHECK(px == 0x0000U);
    }

    auto bswap16 = [](uint16_t v) -> uint16_t { return static_cast<uint16_t>((v << 8) | (v >> 8)); };
    for (uint16_t gain : {uint16_t{1U}, uint16_t{42U}, uint16_t{128U}, uint16_t{255U}}) {
      for (uint16_t pure_ch : {uint16_t{0xF800U}, uint16_t{0x07E0U}, uint16_t{0x001FU}}) {
        std::fill(fb.begin(), fb.end(), pure_ch);
        apply_subfloor_gain_rgb565_band(fb.data(), 0, 3, gain, 1);
        for (int y = 0; y < 4; ++y) {
          for (int x = 0; x < 16; ++x) {
            const uint16_t out = fb[static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x)];
            LATTER_CHECK((out & static_cast<uint16_t>(~pure_ch)) == 0U);
          }
        }
      }
    }

    // 4x4 Bayer spatial mean on white (0xFFFF) at gain_q8 = 42 in native (1) & swapped (2) modes
    std::fill(fb.begin(), fb.end(), uint16_t{0xFFFFU});
    apply_subfloor_gain_rgb565_band(fb.data(), 0, 3, 42U, 1);
    int sum_r = 0, sum_g = 0, sum_b = 0;
    for (int y = 0; y < 4; ++y) {
      for (int x = 0; x < 4; ++x) {
        const uint16_t p = fb[static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x)];
        sum_r += (p >> 11) & 0x1F;
        sum_g += (p >> 5) & 0x3F;
        sum_b += p & 0x1F;
      }
    }
    LATTER_CHECK(std::fabs(static_cast<float>(sum_r) / 16.0f - (31.0f * 42.0f / 256.0f)) <= 0.25f);
    LATTER_CHECK(std::fabs(static_cast<float>(sum_g) / 16.0f - (63.0f * 42.0f / 256.0f)) <= 0.25f);
    LATTER_CHECK(std::fabs(static_cast<float>(sum_b) / 16.0f - (31.0f * 42.0f / 256.0f)) <= 0.25f);
    // Rows outside [y0, y1] must remain untouched
    LATTER_CHECK(fb[static_cast<size_t>(4) * static_cast<size_t>(SCREEN_W)] == 0xFFFFU);

    std::vector<uint16_t> fb_sw(static_cast<size_t>(SCREEN_W) * 4U, 0xFFFFU);
    apply_subfloor_gain_rgb565_band(fb_sw.data(), 0, 3, 42U, 2);
    for (int y = 0; y < 4; ++y) {
      for (int x = 0; x < 16; ++x) {
        const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x);
        LATTER_CHECK(bswap16(fb_sw[idx]) == fb[idx]);
      }
    }

    // Sub-width clip rect: subfloor scaling must only touch [clip_x0..clip_x1] with exact Bayer phase
    std::vector<uint16_t> fb_clip(static_cast<size_t>(SCREEN_W) * 4U, 0xFFFFU);
    set_clip_rect(17, 0, 49, 3);
    apply_subfloor_gain_rgb565_band(fb_clip.data(), 0, 3, 42U, 1);
    reset_clip_rect();
    for (int y = 0; y < 4; ++y) {
      for (int x = 0; x < SCREEN_W; ++x) {
        const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x);
        if (x < 17 || x > 49) {
          LATTER_CHECK(fb_clip[idx] == 0xFFFFU);
        } else {
          LATTER_CHECK(fb_clip[idx] == fb[idx]);
        }
      }
    }

    // set_clip_y_band preserves active X-clip; ScopedClipRect restores all four coordinates
    set_clip_rect(20, 10, 80, 90);
    set_clip_y_band(30, 50);
    LATTER_CHECK(clip_x0() == 20 && clip_x1() == 80 && clip_y0() == 30 && clip_y1() == 50);
    {
      ScopedClipRect guard;
      reset_clip_rect();
      LATTER_CHECK(clip_x0() == 0 && clip_x1() == SCREEN_W - 1 && clip_y0() == 0 && clip_y1() == SCREEN_H - 1);
    }
    LATTER_CHECK(clip_x0() == 20 && clip_x1() == 80 && clip_y0() == 30 && clip_y1() == 50);
    reset_clip_rect();

    // Frozen FrameHitTable ignores clear() during multi-rect pass 1+, reset via clear_for_new_frame()
    FrameHitTable fht{};
    fht.add_rect(10, 10, 40, 40, WidgetId::MUSIC_VOL_MUTE_BTN, kHitTap);
    fht.set_frozen(true);
    fht.clear();
    LATTER_CHECK(fht.frozen && fht.count == 1U && fht.find_by_id(WidgetId::MUSIC_VOL_MUTE_BTN) != nullptr);
    fht.clear_for_new_frame();
    LATTER_CHECK(!fht.frozen && fht.count == 0U);

    // DirtyBandTracker promotes partial band to full frame whenever subfloor_gain_q8 changes
    DirtyBandTracker dbt{};
    runtime_state().nav.subfloor_gain_q8 = 256U;
    runtime_state().nav.ui_dirty_full = false;
    LATTER_CHECK(dbt.begin_frame(1, 0, 0U, false, 1200, 77U, 100, false));
    LATTER_CHECK(dbt.is_full());
    dbt.mark_band(40, 80);
    LATTER_CHECK(dbt.begin_frame(1, 0, 0U, false, 1200, 77U, 100, false));
    LATTER_CHECK(!dbt.is_full() && dbt.band_y0() == 40 && dbt.band_y1() == 81);
    runtime_state().nav.subfloor_gain_q8 = 42U;
    dbt.mark_band(40, 80);
    LATTER_CHECK(dbt.begin_frame(1, 0, 0U, false, 1200, 77U, 100, false));
    LATTER_CHECK(dbt.is_full() && dbt.band_y0() == 0 && dbt.band_y1() == SCREEN_H - 1);
    dbt.mark_band(40, 80);
    LATTER_CHECK(dbt.begin_frame(1, 0, 0U, false, 1200, 77U, 100, false));
    LATTER_CHECK(!dbt.is_full() && dbt.band_y0() == 40 && dbt.band_y1() == 81);
    runtime_state().nav.subfloor_gain_q8 = 256U;
  }

  // Volatile raw-duty bench command (`bri_raw:`) & pure-C++ sync plan
  persisted_prefs() = PersistedDevicePrefs{};
  persisted_prefs().auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::Disabled);
  persisted_prefs().manual_brightness = 1U;
  runtime_state().nav.display_power_state = 0;
  runtime_state().nav.bench_raw_bri = -1;
  runtime_state().nav.last_applied_bench_raw_bri = -1;
  runtime_state().nav.subfloor_gain_q8 = 256U;
  reset_test_spies();
  spy_runtime().panel_on = true;
  execute_device_command("bri_raw:480", 1000U);
  LATTER_CHECK(runtime_state().nav.bench_raw_bri == 480 &&
               spy_runtime().sync_display_brightness_calls > 0 &&
               spy_runtime().wake_to_active_calls == 0);
  const auto plan_bench_apply = evaluate_display_brightness_sync(1000U, true, 12, false, true, 0.01f);
  LATTER_CHECK(!plan_bench_apply.apply_call && plan_bench_apply.apply_hal_direct);
  const auto plan_bench_noop = evaluate_display_brightness_sync(1000U, true, 12, false, true, 0.01f);
  LATTER_CHECK(!plan_bench_noop.apply_call && !plan_bench_noop.apply_hal_direct);
  // Sub-percent low-end transition (0.014f -> 0.010f, delta=0.004f) must not be swallowed
  const auto plan_subpct = evaluate_display_brightness_sync(1000U, true, 12, false, true, 0.014f);
  LATTER_CHECK(plan_subpct.apply_call && std::fabs(plan_subpct.target_bri - 0.01f) < 1e-4f);
  // Non-canonical `bri_raw:clear` and retired `bri_ctrl:` / `bri_hz:` are rejected; `bri_raw:off` clears cleanly
  reset_test_spies();
  spy_runtime().panel_on = true;
  execute_device_command("bri_raw:clear", 1000U);
  LATTER_CHECK(runtime_state().nav.bench_raw_bri == 480);
  reset_test_spies();
  spy_runtime().panel_on = true;
  execute_device_command("bri_ctrl:50:25000", 1000U);
  LATTER_CHECK(spy_runtime().sync_display_brightness_calls == 0 && spy_runtime().wake_to_active_calls == 0);
  reset_test_spies();
  spy_runtime().panel_on = true;
  execute_device_command("bri_hz:200", 1000U);
  LATTER_CHECK(spy_runtime().sync_display_brightness_calls == 0 && spy_runtime().wake_to_active_calls == 0);
  runtime_state().nav.display_power_state = 2;
  reset_test_spies();
  spy_runtime().panel_on = false;
  execute_device_command("bri_raw:478", 1000U);
  LATTER_CHECK(runtime_state().nav.bench_raw_bri == 478 && spy_runtime().wake_to_active_calls > 0);
  runtime_state().nav.display_power_state = 0;
  reset_test_spies();
  spy_runtime().panel_on = true;
  execute_device_command("bri_raw:off", 1000U);
  LATTER_CHECK(runtime_state().nav.bench_raw_bri == -1 && spy_runtime().sync_display_brightness_calls > 0);
  const auto plan_bench_clear = evaluate_display_brightness_sync(1000U, true, 12, false, true, 0.01f);
  LATTER_CHECK(!plan_bench_clear.apply_call && plan_bench_clear.apply_hal_direct);
  // Studio / HA preference brightness update also clears volatile bri_raw override
  runtime_state().nav.bench_raw_bri = 480;
  device_prefs_state().last_effects = kPrefEffectBrightness;
  reset_test_spies();
  spy_runtime().panel_on = true;
  apply_device_prefs_effects_now(1100U);
  LATTER_CHECK(spy_runtime().sync_display_brightness_calls > 0 && runtime_state().nav.bench_raw_bri == -1);
  runtime_state().nav.last_applied_bench_raw_bri = -1;
  runtime_state().nav.subfloor_gain_q8 = 256U;

  PersistedDevicePrefs p{};
  PrefMask chg{};
  uint32_t eff = 0U;
  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::MANUAL_BRIGHTNESS, "42", chg, eff));
  LATTER_CHECK(p.manual_brightness == 42U && get_pref_value_str(PrefKey::MANUAL_BRIGHTNESS, p) == "42");
  LATTER_CHECK((eff & kPrefEffectBrightness) != 0U);
  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::DAY_BRIGHTNESS, "150", chg, eff));
  LATTER_CHECK(p.day_brightness == 100U);
  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::NIGHT_BRIGHTNESS, "0", chg, eff));
  LATTER_CHECK(p.night_brightness == 1U);
  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::BEDTIME_BRIGHTNESS, "12", chg, eff));
  LATTER_CHECK(p.bedtime_brightness == 12U && get_pref_value_str(PrefKey::BEDTIME_BRIGHTNESS, p) == "12");
  const std::string encoded = encode_prefs_mask(
      pref_key_bit(PrefKey::MANUAL_BRIGHTNESS) | pref_key_bit(PrefKey::BEDTIME_BRIGHTNESS), p);
  LATTER_CHECK(encoded.find("\"manual_brightness\":\"42\"") != std::string::npos);
  LATTER_CHECK(encoded.find("\"bedtime_brightness\":\"12\"") != std::string::npos);

  device_prefs_state() = DevicePrefsState{};
  persisted_prefs() = PersistedDevicePrefs{};
  uint32_t p_eff = 0U;
  LATTER_CHECK(parse_proto_device_prefs_payload(
      build_proto_kv_packet(96, 1,
                            {{"prefs_seq", "61"},
                             {"manual_brightness", "27"},
                             {"day_brightness", "85"},
                             {"night_brightness", "18"},
                             {"bedtime_brightness", "9"}}),
      p_eff, 4000U));
  LATTER_CHECK((p_eff & kPrefEffectBrightness) != 0U);
  LATTER_CHECK(persisted_prefs().manual_brightness_pct() == 27U);
  LATTER_CHECK(persisted_prefs().day_brightness_pct() == 85U);
  LATTER_CHECK(persisted_prefs().night_brightness_pct() == 18U);
  LATTER_CHECK(persisted_prefs().bedtime_brightness_pct() == 9U);
}

void test_ambient_light_brightness_d075() {
  using namespace latter_ui;
  using namespace latter_core;

  int8_t pct = -1;
  LATTER_CHECK(parse_area_ambient_light("57|5.6", pct));
  LATTER_CHECK(pct == 57);
  LATTER_CHECK(parse_area_ambient_light("0|0", pct));
  LATTER_CHECK(pct == 0);
  LATTER_CHECK(parse_area_ambient_light("100|250", pct));
  LATTER_CHECK(pct == 100);
  LATTER_CHECK(!parse_area_ambient_light("", pct));
  LATTER_CHECK(pct == -1);
  LATTER_CHECK(!parse_area_ambient_light("101|999", pct));
  LATTER_CHECK(pct == -1);
  LATTER_CHECK(!parse_area_ambient_light("abc|10", pct));
  LATTER_CHECK(pct == -1);

  PersistedDevicePrefs p{};
  p.auto_brightness_mode = 3;
  p.day_brightness = 90;
  p.night_brightness = 20;
  p.bedtime_brightness = 12;
  p.bedtime_active = false;
  LATTER_CHECK(std::string_view(pref_auto_brightness_mode_cstr(p)) == "Ambient Light");

  const auto b_dark = resolve_active_brightness_target(p, "below_horizon", true, 22, 0, -1);
  LATTER_CHECK(b_dark.kind == ActiveBrightnessTargetKind::AMBIENT && b_dark.pct == 20U);

  const auto b_mid = resolve_active_brightness_target(p, "below_horizon", true, 22, 50, -1);
  LATTER_CHECK(b_mid.kind == ActiveBrightnessTargetKind::AMBIENT && b_mid.pct == 55U);

  const auto b_bright = resolve_active_brightness_target(p, "below_horizon", true, 22, 100, -1);
  LATTER_CHECK(b_bright.kind == ActiveBrightnessTargetKind::AMBIENT && b_bright.pct == 90U);

  const auto b_ovr = resolve_active_brightness_target(p, "below_horizon", true, 22, 50, 77);
  LATTER_CHECK(b_ovr.kind == ActiveBrightnessTargetKind::AMBIENT_OVERRIDE && b_ovr.pct == 77U);

  p.bedtime_active = true;
  const auto b_bed = resolve_active_brightness_target(p, "above_horizon", true, 12, 100, 88);
  LATTER_CHECK(b_bed.kind == ActiveBrightnessTargetKind::BEDTIME && b_bed.pct == 12U);

  p.bedtime_active = false;
  const auto b_fb_night = resolve_active_brightness_target(p, "below_horizon", true, 22, -1, -1);
  LATTER_CHECK(b_fb_night.kind == ActiveBrightnessTargetKind::NIGHT && b_fb_night.pct == 20U);

  const auto b_fb_day = resolve_active_brightness_target(p, "above_horizon", true, 12, -1, -1);
  LATTER_CHECK(b_fb_day.kind == ActiveBrightnessTargetKind::DAY && b_fb_day.pct == 90U);

  // Cold-boot empty sun_state falls back to local RTC clock (D-085) instead of blinding daytime brightness at night.
  const auto b_cold_night = resolve_active_brightness_target(p, "", true, 23, -1, -1);
  LATTER_CHECK(b_cold_night.kind == ActiveBrightnessTargetKind::NIGHT && b_cold_night.pct == 20U);
  const auto b_cold_day = resolve_active_brightness_target(p, "", true, 14, -1, -1);
  LATTER_CHECK(b_cold_day.kind == ActiveBrightnessTargetKind::DAY && b_cold_day.pct == 90U);
  p.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::SunSynchronized);
  LATTER_CHECK(resolve_active_brightness_target(p, "", true, 2).kind == ActiveBrightnessTargetKind::NIGHT);
  LATTER_CHECK(resolve_active_brightness_target(p, "", true, 12).kind == ActiveBrightnessTargetKind::DAY);
  p.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::AmbientLight);

  // Inverted night_brightness > day_brightness configuration never inverts or underflows.
  PersistedDevicePrefs inv{};
  inv.day_brightness = 25;
  inv.night_brightness = 85;
  inv.day_start_hour = 7;
  inv.night_start_hour = 21;
  inv.bedtime_active = false;
  inv.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::AmbientLight);
  LATTER_CHECK(resolve_active_brightness_target(inv, "below_horizon", true, 23, 0, -1).pct == 25U);
  LATTER_CHECK(resolve_active_brightness_target(inv, "below_horizon", true, 23, 50, -1).pct == 55U);
  LATTER_CHECK(resolve_active_brightness_target(inv, "above_horizon", true, 12, 100, -1).pct == 85U);
  LATTER_CHECK(resolve_active_brightness_target(inv, "below_horizon", true, 23, -1, -1).pct == 25U);
  LATTER_CHECK(resolve_active_brightness_target(inv, "above_horizon", true, 12, -1, -1).pct == 85U);
  inv.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::SunSynchronized);
  LATTER_CHECK(resolve_active_brightness_target(inv, "below_horizon", true, 23).pct == 25U);
  LATTER_CHECK(resolve_active_brightness_target(inv, "above_horizon", true, 12).pct == 85U);
  inv.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::TimeSchedule);
  LATTER_CHECK(resolve_active_brightness_target(inv, "above_horizon", true, 2).pct == 25U);
  LATTER_CHECK(resolve_active_brightness_target(inv, "below_horizon", true, 14).pct == 85U);

  reset_runtime_state();
  proto_domain_reducer().reset();
  persisted_prefs() = p;
  runtime_state().nav.display_power_state = 0;
  runtime_state().nav.ambient_bri_override_pct = 75;

  auto make_area_payload = [](uint32_t rev, std::string_view area_id, std::string_view amb) {
    return build_proto_kv_packet(1U, rev, {{"area_id", area_id}, {"area_ambient_light", amb}});
  };

  LATTER_CHECK(parse_proto_area_telemetry_payload(make_area_payload(1U, "living_room", "58|5.6"),
                                                  area_ctx_state(), home_hub_state()));
  LATTER_CHECK(area_ctx_state().area_ambient_pct == 58);
  reset_test_spies();
  proto_domain_reducer().reduce("area_telemetry", 5000U);
  LATTER_CHECK(spy_runtime().sync_display_brightness_calls > 0 && runtime_state().nav.ambient_bri_ramp_pending);
  LATTER_CHECK(runtime_state().area.active_area_id == "living_room");
  LATTER_CHECK(runtime_state().nav.ambient_bri_override_pct == -1);

  runtime_state().nav.ambient_bri_ramp_pending = false;
  LATTER_CHECK(parse_proto_area_telemetry_payload(make_area_payload(2U, "living_room", "58|5.6"),
                                                  area_ctx_state(), home_hub_state()));
  reset_test_spies();
  proto_domain_reducer().reduce("area_telemetry", 5000U);
  LATTER_CHECK(spy_runtime().sync_display_brightness_calls == 0);

  LATTER_CHECK(parse_proto_area_telemetry_payload(make_area_payload(3U, "living_room", "82|18"),
                                                  area_ctx_state(), home_hub_state()));
  reset_test_spies();
  proto_domain_reducer().reduce("area_telemetry", 5000U);
  LATTER_CHECK(spy_runtime().sync_display_brightness_calls > 0 && runtime_state().nav.ambient_bri_ramp_pending);
  LATTER_CHECK(area_ctx_state().area_ambient_pct == 82);
}

void test_music_auto_open_and_lyrics_fallback_d080() {
  using namespace latter_ui;
  using namespace latter_core;
  reset_runtime_state();
  proto_domain_reducer().reset();

  // 1. Versioned TLV NVS rejects truncated prefixes and restores full TLV blobs cleanly
  {
    PersistedDevicePrefs legacy{};
    legacy.do_not_disturb = true;
    legacy.music_auto_open = 2U;
    const std::vector<uint8_t> tlv_blob = encode_persisted_prefs_tlv(legacy);
    PersistedDevicePrefs restored{};
    restored.music_auto_open = 1U;
    LATTER_CHECK(!load_persisted_prefs_from_buffer(
        tlv_blob.data(), tlv_blob.size() / 2U, restored));
    LATTER_CHECK(restored.music_auto_open == 1U);
    LATTER_CHECK(load_persisted_prefs_from_buffer(
        tlv_blob.data(), tlv_blob.size(), restored));
    LATTER_CHECK(restored.do_not_disturb);
    LATTER_CHECK(restored.music_auto_open == 2U);
    LATTER_CHECK(std::string_view(pref_music_auto_open_cstr(restored)) == "Off");
  }

  // Round-trip PrefKey::MUSIC_AUTO_OPEN via set_pref_by_key_str
  {
    PersistedDevicePrefs p{};
    PrefMask chg{};
    uint32_t eff = 0U;
    LATTER_CHECK(set_pref_by_key_str(p, PrefKey::MUSIC_AUTO_OPEN, "Lyrics", chg, eff));
    LATTER_CHECK(p.music_auto_open == 1U && p.music_auto_open_enum() == MusicAutoOpenMode::Lyrics);
    LATTER_CHECK(get_pref_value_str(PrefKey::MUSIC_AUTO_OPEN, p) == "Lyrics");
    LATTER_CHECK(set_pref_by_key_str(p, PrefKey::MUSIC_AUTO_OPEN, "Off", chg, eff));
    LATTER_CHECK(p.music_auto_open == 2U && p.music_auto_open_enum() == MusicAutoOpenMode::Off);
    LATTER_CHECK(set_pref_by_key_str(p, PrefKey::MUSIC_AUTO_OPEN, "Now Playing", chg, eff));
    LATTER_CHECK(p.music_auto_open == 0U && p.music_auto_open_enum() == MusicAutoOpenMode::NowPlaying);
  }

  struct MediaReduceObs {
    bool mark_dirty_full{false};
    bool fetch_remote_art{false};
    bool wake_from_screensaver{false};
    bool fetch_music_lyrics{false};
  };
  auto push_media = [](uint32_t rev, std::string_view st, std::string_view title,
                       std::string_view artist, std::string_view mtype, std::string_view spk,
                       bool is_def, std::string_view art_url, uint32_t now_ms,
                       bool pin_open = false) -> MediaReduceObs {
    LATTER_CHECK(parse_proto_media_payload(
        build_proto_kv_packet(100U, rev,
                              {{"state", st},
                               {"title", title},
                               {"artist", artist},
                               {"media_type", mtype},
                               {"art_url", art_url},
                               {"active_speaker", spk},
                               {"speaker_name", "Office Sonos"},
                               {"is_local", "0"},
                               {"is_default_speaker", is_def ? "1" : "0"}}),
        media_state(), now_ms));
    reset_test_spies();
    spy_ui_bridge().pin_pad_open_override = pin_open;
    MockRpcOutbox lyr_box{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&lyr_box);
    proto_domain_reducer().reduce("active_media", now_ms);
    reset_test_rpc_outbox();
    bool saw_lyrics_rpc = false;
    for (const auto &f : lyr_box.published) {
      if (f.find("lyrics_fetch") != std::string::npos) saw_lyrics_rpc = true;
    }
    return MediaReduceObs{
        spy_ui_bridge().mark_dirty_full_calls > 0,
        spy_runtime().fetch_remote_art_debounced_calls > 0,
        spy_runtime().wake_to_active_calls > 0,
        saw_lyrics_rpc,
    };
  };

  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs.home_screen_enabled = true;
  prefs.music_auto_open = 0U;  // Now Playing
  rs.nav.gui_page = PageId::HOME;
  rs.nav.display_power_state = 0;

  // 2. Cold boot prime: initial idle snapshot does not auto-open
  (void)push_media(1U, "idle", "", "", "music", "media_player.office_sonos", true, "", 1000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  // Non-default speaker starting to play MUST NOT auto-open
  (void)push_media(2U, "playing", "Kitchen Song", "Chef", "music", "media_player.kitchen", false,
                   "http://ha/art/k", 2000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  // 3. External default speaker starts playing -> auto-opens Music Now Playing & fetches art
  const auto eff_np = push_media(3U, "playing", "Time", "Pink Floyd", "music",
                                 "media_player.office_sonos", true, "http://ha/art/1", 3000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::MUSIC);
  LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING);
  LATTER_CHECK(!rs.music.lyrics_auto_managed);
  LATTER_CHECK(eff_np.mark_dirty_full && eff_np.fetch_remote_art && !eff_np.wake_from_screensaver);

  // User swipes back to Home mid-session -> next track while still playing must NOT re-hijack
  rs.nav.gui_page = PageId::HOME;
  (void)push_media(4U, "playing", "Money", "Pink Floyd", "music",
                   "media_player.office_sonos", true, "http://ha/art/2", 4000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  // 4. Pause then resume with music_auto_open == "Off" stays on Home
  prefs.music_auto_open = 2U;  // Off
  (void)push_media(5U, "paused", "Money", "Pink Floyd", "music",
                   "media_player.office_sonos", true, "http://ha/art/2", 5000U);
  (void)push_media(6U, "playing", "Money", "Pink Floyd", "music",
                   "media_player.office_sonos", true, "http://ha/art/2", 6000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  // 5. Screensaver wake vs Bedtime / Screen Off silent switching
  prefs.music_auto_open = 1U;  // Lyrics
  prefs.bedtime_active = false;
  (void)push_media(7U, "idle", "", "", "music", "media_player.office_sonos", true, "", 7000U);
  rs.nav.gui_page = PageId::HOME;
  rs.nav.display_power_state = 1;  // Screensaver
  const auto eff_wake = push_media(8U, "playing", "Bohemian Rhapsody", "Queen", "music",
                                   "media_player.office_sonos", true, "http://ha/art/3", 8000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::MUSIC);
  LATTER_CHECK(rs.music.view == MusicView::LYRICS);
  LATTER_CHECK(rs.music.lyrics_auto_managed && !rs.music.lyrics_auto_fallback);
  // wake_to_active() owns the remote art fetch on screensaver wake (no redundant double-fetch).
  LATTER_CHECK(eff_wake.wake_from_screensaver && eff_wake.fetch_music_lyrics && !eff_wake.fetch_remote_art);

  // 6. Lyrics -> Now Playing auto-fallback when empty lyrics arrive, then auto-return on next track with lyrics
  rs.nav.display_power_state = 0;  // Awake after wake_to_active_state
  LATTER_CHECK(apply_music_lyrics_action(
      1, 1, 0, 1, build_music_track_key("Bohemian Rhapsody", "Queen"), false, "[]"));
  const auto fb_res = reconcile_lyrics_auto_view(rs, media_state(), prefs);
  LATTER_CHECK(fb_res.view_changed);
  LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING);
  LATTER_CHECK(rs.music.lyrics_auto_managed && rs.music.lyrics_auto_fallback);

  // Next track starts -> stays silently on Now Playing (no loading flash) while checking lyrics in background
  const auto eff_t2 = push_media(9U, "playing", "Somebody To Love", "Queen", "music",
                                 "media_player.office_sonos", true, "http://ha/art/4", 9000U);
  LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING);
  LATTER_CHECK(eff_t2.fetch_music_lyrics);

  // Non-empty lyrics arrive -> auto-returns straight to Lyrics!
  LATTER_CHECK(apply_music_lyrics_action(
      2, 2, 0, 1, build_music_track_key("Somebody To Love", "Queen"), true,
      R"([[1000,"Can anybody find me"]])"));
  const auto ret_res = reconcile_lyrics_auto_view(rs, media_state(), prefs);
  LATTER_CHECK(ret_res.view_changed);
  LATTER_CHECK(rs.music.view == MusicView::LYRICS);
  LATTER_CHECK(rs.music.lyrics_auto_managed && !rs.music.lyrics_auto_fallback);

  // Podcast track while auto-managed falls back to Now Playing immediately
  (void)push_media(10U, "playing", "Ep 1", "Podcaster", "podcast",
                   "media_player.office_sonos", true, "http://ha/art/5", 10000U);
  LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING);
  LATTER_CHECK(rs.music.lyrics_auto_managed && rs.music.lyrics_auto_fallback);

  // Manual user override clears lyrics_auto_managed so future tracks stay on user's chosen view
  rs.music.clear_lyrics_auto_state();
  LATTER_CHECK(apply_music_lyrics_action(
      3, 3, 0, 1, build_music_track_key("Next Song", "Band"), true, R"([[500,"Line one"]])"));
  (void)push_media(11U, "playing", "Next Song", "Band", "music",
                   "media_player.office_sonos", true, "http://ha/art/6", 11000U);
  LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING);

  // 7. Bedtime Mode on Screensaver stays dark/quiet, switches page silently in background
  (void)push_media(12U, "idle", "", "", "music", "media_player.office_sonos", true, "", 12000U);
  rs.nav.gui_page = PageId::HOME;
  rs.nav.display_power_state = 1;
  prefs.bedtime_active = true;
  const auto eff_bt = push_media(13U, "playing", "Lullaby", "Calm", "music",
                                 "media_player.office_sonos", true, "http://ha/art/7", 13000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::MUSIC);
  LATTER_CHECK(rs.music.view == MusicView::LYRICS);
  LATTER_CHECK(!eff_bt.wake_from_screensaver && !eff_bt.fetch_remote_art && !eff_bt.fetch_music_lyrics);

  // 8. Screen Off (display_power_state == 2) outside Bedtime stays dark, switches page silently
  prefs.bedtime_active = false;
  (void)push_media(14U, "idle", "", "", "music", "media_player.office_sonos", true, "", 14000U);
  rs.nav.gui_page = PageId::HOME;
  rs.nav.display_power_state = 2;
  const auto eff_off = push_media(15U, "playing", "Dawn", "Calm", "music",
                                  "media_player.office_sonos", true, "http://ha/art/8", 15000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::MUSIC);
  LATTER_CHECK(!eff_off.wake_from_screensaver && !eff_off.fetch_remote_art && !eff_off.fetch_music_lyrics);

  // 9. Protected contexts (PIN pad, active Game, Single-App Mode) are never interrupted
  (void)push_media(16U, "idle", "", "", "music", "media_player.office_sonos", true, "", 16000U);
  rs.nav.display_power_state = 0;
  rs.nav.gui_page = PageId::HOME;
  (void)push_media(17U, "playing", "Locked", "Artist", "music",
                   "media_player.office_sonos", true, "", 17000U, /*pin_open=*/true);
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  (void)push_media(18U, "idle", "", "", "music", "media_player.office_sonos", true, "", 18000U);
  rs.nav.gui_page = PageId::GAMES;
  rs.nav.active_game = 1;
  (void)push_media(19U, "playing", "Gaming", "Artist", "music",
                   "media_player.office_sonos", true, "", 19000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::GAMES);
  rs.nav.active_game = 0;

  (void)push_media(20U, "idle", "", "", "music", "media_player.office_sonos", true, "", 20000U);
  prefs.home_screen_enabled = false;
  prefs.start_screen = kStartScreenTimeAppIdx;
  rs.nav.gui_page = PageId::TIME;
  (void)push_media(21U, "playing", "Kiosk", "Artist", "music",
                   "media_player.office_sonos", true, "", 21000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::TIME);

  // 10. D-127: While awake inside PageId::MUSIC, resuming playback preserves the active Music view
  // (LYRICS stays LYRICS even if music_auto_open==NowPlaying; NOW_PLAYING stays NOW_PLAYING even if
  // music_auto_open==Lyrics) and does not wipe hud_active; Return-to-Home still closes paused Music.
  prefs.home_screen_enabled = true;
  prefs.return_to_home_timeout = 1U;  // non-Never (e.g. 1 min)
  rs.nav.display_power_state = 0;
  rs.nav.gui_page = PageId::MUSIC;
  rs.music.drilldown = MusicDrilldown::NONE;
  rs.music.takeover = MusicTakeover::NONE;

  prefs.music_auto_open = 0U;  // Now Playing
  rs.music.view = MusicView::LYRICS;
  rs.music.hud_active = true;
  (void)push_media(22U, "paused", "Stay Lyrics", "Artist", "music",
                   "media_player.office_sonos", true, "", 22000U);
  LATTER_CHECK(should_return_to_home_on_idle(rs, prefs, /*media_playing=*/false));
  (void)push_media(23U, "playing", "Stay Lyrics", "Artist", "music",
                   "media_player.office_sonos", true, "", 23000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::MUSIC);
  LATTER_CHECK(rs.music.view == MusicView::LYRICS);
  LATTER_CHECK(rs.music.hud_active);

  prefs.music_auto_open = 1U;  // Lyrics
  rs.music.view = MusicView::NOW_PLAYING;
  rs.music.clear_lyrics_auto_state();
  rs.music.hud_active = true;
  (void)push_media(24U, "paused", "Stay Now Playing", "Artist", "music",
                   "media_player.office_sonos", true, "", 24000U);
  LATTER_CHECK(should_return_to_home_on_idle(rs, prefs, /*media_playing=*/false));
  (void)push_media(25U, "playing", "Stay Now Playing", "Artist", "music",
                   "media_player.office_sonos", true, "", 25000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::MUSIC);
  LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING);
  LATTER_CHECK(rs.music.hud_active);
}

static int g_custom_psram_evictor_calls = 0;
static void test_custom_psram_evictor() noexcept { ++g_custom_psram_evictor_calls; }

void test_manifest_and_sync_contracts() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Static schema & limit invariants
  static_assert(latter_rpc::kMaxRpcPayloadBytes == 16384U);
  static_assert(FrameHitTable::kMaxRegions == 128U);
  static_assert(static_cast<size_t>(DevicePrefsField::COUNT) == 94U);
  static_assert(static_cast<size_t>(PrefKey::COUNT) == 90U);
  static_assert(static_cast<uint8_t>(PrefKey::GLASS_STYLE) == 64U);
  static_assert(static_cast<uint8_t>(PrefKey::HOME_SHOW_BATTERY) == 69U);
  static_assert(static_cast<uint8_t>(PrefKey::SHOW_CLOCK_SECONDS) == 79U);
  static_assert(static_cast<uint8_t>(PrefKey::THEME_COLOR_HEX) == 80U);
  static_assert(kHibernateSnapshotVersion == 2U);

  // 2. device_hello clean-boot byte ceiling (zero unchanged defaults dumped; compact RPC payload)
  {
    auto &p = persisted_prefs();
    p = PersistedDevicePrefs{};
    device_prefs_state() = DevicePrefsState{};
    seed_default_prefs_if_needed();
    LATTER_CHECK(p.prefs_seq == 0U && p.dirty_mask.empty());
    LATTER_CHECK(build_hello_dirty_prefs(p).empty());

    MockRpcOutbox outbox{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&outbox);
    emit_device_hello();
    LATTER_CHECK(outbox.published.size() == 1U);
    size_t total_bytes = 0U;
    std::string combined;
    for (const auto &fr : outbox.published) {
      total_bytes += fr.size();
      const size_t sep = fr.find('|');
      combined += (sep != std::string::npos) ? fr.substr(sep + 1U) : fr;
    }
    LATTER_CHECK(total_bytes < 1024U);
    LATTER_CHECK(combined.find("core_rev") != std::string::npos);
    LATTER_CHECK(combined.find("grid_cols") != std::string::npos);
    LATTER_CHECK(combined.find("grid_rows") != std::string::npos);
    LATTER_CHECK(combined.find("max_payload_bytes") == std::string::npos);
    LATTER_CHECK(combined.find("wake_word_mode=") == std::string::npos);

    // Editing a single local pref emits ONLY that key in build_hello_dirty_prefs()
    PrefMask chg{};
    uint32_t eff = 0U;
    LATTER_CHECK(set_pref_by_key_str(p, PrefKey::GLASS_STYLE, "Dark", chg, eff));
    p.dirty_mask |= chg;
    LATTER_CHECK(build_hello_dirty_prefs(p) == R"({"glass_style":"Dark"})");
  }

  // 3. RFC 8259 JsonWriter / JsonCursor round-trip for quotes, backslashes, pipes, semicolons & UTF-8
  {
    const std::string raw = "Caf\xC3\xA9|Live;2026\\OK\"quoted\"\n\t";
    std::string encoded;
    encoded.push_back('"');
    append_json_escaped(encoded, raw);
    encoded.push_back('"');
    JsonCursor cur(encoded);
    std::string decoded;
    LATTER_CHECK(cur.read_string(decoded) && decoded == raw);
  }

  // 4. load_persisted_prefs_from_buffer() versioned CRC-32 TLV validation
  {
    PersistedDevicePrefs src{};
    src.prefs_seq = 42U;
    src.glass_style = 2U;
    src.do_not_disturb = true;
    const std::vector<uint8_t> src_blob = encode_persisted_prefs_tlv(src);

    PersistedDevicePrefs dst{};
    // Reject null/empty/truncated/corrupt buffers, bad magic, wrong version
    LATTER_CHECK(!load_persisted_prefs_from_buffer(nullptr, src_blob.size(), dst));
    LATTER_CHECK(!load_persisted_prefs_from_buffer(src_blob.data(), 0U, dst));
    LATTER_CHECK(!load_persisted_prefs_from_buffer(src_blob.data(), 8U, dst));
    LATTER_CHECK(!load_persisted_prefs_from_buffer(src_blob.data(), src_blob.size() - 1U, dst));

    std::vector<uint8_t> bad_magic = src_blob;
    bad_magic[0] ^= 0xFFU;
    LATTER_CHECK(!load_persisted_prefs_from_buffer(bad_magic.data(), bad_magic.size(), dst));

    std::vector<uint8_t> bad_ver = src_blob;
    bad_ver[4] = static_cast<uint8_t>((kPersistedPrefsVersion + 1U) & 0xFFU);
    LATTER_CHECK(!load_persisted_prefs_from_buffer(bad_ver.data(), bad_ver.size(), dst));
    bad_ver[4] = 0U;  // mismatched version rejects cleanly without mutating dst
    dst.prefs_seq = 999U;
    LATTER_CHECK(!load_persisted_prefs_from_buffer(bad_ver.data(), bad_ver.size(), dst));
    LATTER_CHECK(dst.prefs_seq == 999U);

    // D-114 6-alarm round-trip + corrupt alarm_count / hour / minute / recurrence sanitization
    PersistedDevicePrefs six_a = src;
    six_a.alarm_count = kMaxAlarms;
    six_a.alarms[5] = {22, 45, true, 2};
    const std::vector<uint8_t> six_blob = encode_persisted_prefs_tlv(six_a);
    LATTER_CHECK(load_persisted_prefs_from_buffer(six_blob.data(), six_blob.size(), dst));
    LATTER_CHECK(dst.alarm_count == kMaxAlarms && dst.alarms[5].hour == 22 &&
                 dst.alarms[5].minute == 45 && dst.alarms[5].enabled && dst.alarms[5].recurrence == 2);

    PersistedDevicePrefs bad_alarms = src;
    bad_alarms.alarm_count = 5U;
    bad_alarms.alarms[4] = {29, 75, true, 9};
    const std::vector<uint8_t> bad_a_blob = encode_persisted_prefs_tlv(bad_alarms);
    LATTER_CHECK(load_persisted_prefs_from_buffer(bad_a_blob.data(), bad_a_blob.size(), dst));
    LATTER_CHECK(dst.alarm_count == 5U);
    LATTER_CHECK(dst.alarms[4].hour == 7U && dst.alarms[4].minute == 0U && dst.alarms[4].recurrence == 0U);

    // Debounced flush & UINT32_MAX rollover + flush_persisted_prefs_if_dirty()
    device_prefs_state().nvs_save_pending = false;
    LATTER_CHECK(!flush_persisted_prefs_if_dirty());
    schedule_persisted_prefs_save(UINT32_MAX - 500U);
    LATTER_CHECK(device_prefs_state().nvs_save_pending);
    LATTER_CHECK(!tick_persisted_prefs_flush(998U, 1500U));  // 501 + 998 = 1499 ms elapsed
    LATTER_CHECK(device_prefs_state().nvs_save_pending);
    LATTER_CHECK(tick_persisted_prefs_flush(999U, 1500U));   // 501 + 999 = 1500 ms elapsed
    LATTER_CHECK(!device_prefs_state().nvs_save_pending);
    LATTER_CHECK(!flush_persisted_prefs_if_dirty());

    // HibernateSnapshot TLV version mismatch rejection & magic/CRC validation
    for (uint16_t bad_v : {uint16_t{0U}, uint16_t{1U}, uint16_t{3U}, uint16_t{4U}}) {
      reset_hibernate_snapshot_for_test();
      auto &hblob = host_hibernate_snapshot_blob();
      hblob = encode_hibernate_snapshot_tlv();
      hblob[4] = static_cast<uint8_t>(bad_v & 0xFFU);
      hblob[5] = static_cast<uint8_t>((bad_v >> 8U) & 0xFFU);
      LATTER_CHECK(!load_hibernate_snapshot_if_cold());
    }
    reset_hibernate_snapshot_for_test();
    host_hibernate_snapshot_blob() = encode_hibernate_snapshot_tlv();
    host_hibernate_snapshot_blob()[0] ^= 0xFFU;
    LATTER_CHECK(!load_hibernate_snapshot_if_cold());
    reset_hibernate_snapshot_for_test();

    // HibernateSnapshot TLV roundtrip preserves ShortcutAccent::CUSTOM RGB on dock & pinned slots
    {
      reset_hibernate_snapshot_for_test();
      auto &sc = shortcuts_state();
      sc.clear();
      sc.epoch = 33U;
      sc.rev = 1U;
      sc.dock_configured = true;
      sc.live_received = true;
      ShortcutItem d_custom{};
      LATTER_CHECK(parse_shortcut_record(
          R"({"k":"route","t":"app:music","l":"Music","bs":"inverted","ac":"#1E1B4B"})", d_custom));
      LATTER_CHECK(d_custom.accent == ShortcutAccent::CUSTOM && d_custom.custom_accent_rgb == 0x1E1B4BU);
      sc.dock_items.push_back(d_custom);

      ShortcutItem p_custom{};
      LATTER_CHECK(parse_shortcut_record(
          R"({"k":"entity","t":"light.accent_bar","a":"toggle","l":"Accent","i":"mdi:led-strip","s":1,"bs":"glass","ac":"#38BDF8","p":0,"c":0,"r":0,"cs":1,"rs":1,"v":"80%"})",
          p_custom));
      LATTER_CHECK(p_custom.accent == ShortcutAccent::CUSTOM && p_custom.custom_accent_rgb == 0x38BDF8U);
      sc.pinned_items.push_back(p_custom);

      LATTER_CHECK(save_hibernate_snapshot());
      sc.clear();
      LATTER_CHECK(load_hibernate_snapshot_if_cold());
      LATTER_CHECK(sc.dock_items.size() == 1U);
      LATTER_CHECK(sc.dock_items[0].badge_style == ShortcutBadgeStyle::INVERTED);
      LATTER_CHECK(sc.dock_items[0].accent == ShortcutAccent::CUSTOM);
      LATTER_CHECK(sc.dock_items[0].custom_accent_rgb == 0x1E1B4BU);
      LATTER_CHECK(sc.pinned_items.size() == 1U);
      LATTER_CHECK(sc.pinned_items[0].accent == ShortcutAccent::CUSTOM);
      LATTER_CHECK(sc.pinned_items[0].custom_accent_rgb == 0x38BDF8U);
      reset_hibernate_snapshot_for_test();
    }

    src.home_show_date = false;
    src.home_show_time = false;
    src.home_show_weather = false;
    src.home_weather_tap_action = 2U;
    src.home_show_battery = false;

    const std::vector<uint8_t> home_blob = encode_persisted_prefs_tlv(src);
    dst = PersistedDevicePrefs{};
    LATTER_CHECK(load_persisted_prefs_from_buffer(home_blob.data(), home_blob.size(), dst));
    LATTER_CHECK(dst.prefs_seq == 42U && dst.glass_style == 2U && dst.do_not_disturb);
    LATTER_CHECK(!dst.home_show_date && !dst.home_show_time && !dst.home_show_weather &&
                 dst.home_weather_tap_action == 2U && !dst.home_show_battery);

    // Reject oversized blob (> kNvsPrefsMaxBlobBytes)
    std::vector<uint8_t> oversized_blob(2100U, 0xA5U);
    std::memcpy(oversized_blob.data(), home_blob.data(), home_blob.size());
    dst = PersistedDevicePrefs{};
    LATTER_CHECK(!load_persisted_prefs_from_buffer(oversized_blob.data(), oversized_blob.size(), dst));
  }

  // 5. PrefKey::GLASS_STYLE wire round-trip, validation & clamping
  {
    PersistedDevicePrefs p{};
    LATTER_CHECK(p.glass_style == 0U && p.glass_style_enum() == GlassStyle::Auto);
    LATTER_CHECK(std::string_view(pref_glass_style_cstr(p)) == "Auto");

    PrefMask chg{};
    uint32_t eff = 0U;
    LATTER_CHECK(set_pref_by_key_str(p, PrefKey::GLASS_STYLE, "Clear", chg, eff));
    LATTER_CHECK(p.glass_style == 1U && p.glass_style_enum() == GlassStyle::Clear);
    LATTER_CHECK((eff & kPrefEffectRedraw) != 0U);
    LATTER_CHECK(get_pref_value_str(PrefKey::GLASS_STYLE, p) == "Clear");

    LATTER_CHECK(set_pref_by_key_str(p, PrefKey::GLASS_STYLE, "Dark", chg, eff));
    LATTER_CHECK(p.glass_style == 2U && p.glass_style_enum() == GlassStyle::Dark);
    LATTER_CHECK(get_pref_value_str(PrefKey::GLASS_STYLE, p) == "Dark");

    LATTER_CHECK(!set_pref_by_key_str(p, PrefKey::GLASS_STYLE, "FrostedInvalid", chg, eff));
    LATTER_CHECK(p.glass_style == 2U);

    // Out-of-range byte clamps safely via pref_glass_style_cstr
    p.glass_style = 99U;
    LATTER_CHECK(std::string_view(pref_glass_style_cstr(p)) == "Auto");

    // Compact JSON DevicePrefs v1 wire parse sets glass_style and Home screen visibility/tap prefs cleanly
    reset_all_proto_rev_guards();
    persisted_prefs() = PersistedDevicePrefs{};
    device_prefs_state() = DevicePrefsState{};
    uint32_t p_eff = 0U;
    LATTER_CHECK(parse_proto_device_prefs_payload(
        build_proto_kv_packet(99, 1,
                              {{"prefs_seq", "88"},
                               {"glass_style", "Clear"},
                               {"home_clock_tap_action", "None"},
                               {"home_date_tap_action", "None"},
                               {"home_show_date", "0"},
                               {"home_show_time", "0"},
                               {"home_show_weather", "0"},
                               {"home_weather_tap_action", "5-Day Forecast"},
                               {"home_show_battery", "0"}}),
        p_eff, 5000U));
    LATTER_CHECK(persisted_prefs().glass_style == 1U);
    LATTER_CHECK(persisted_prefs().home_clock_tap_action == 2U &&
                 std::string_view(pref_home_clock_tap_cstr(persisted_prefs())) == "None");
    LATTER_CHECK(persisted_prefs().home_date_tap_action == 2U &&
                 std::string_view(pref_home_date_tap_cstr(persisted_prefs())) == "None");
    LATTER_CHECK(!persisted_prefs().home_show_date && !persisted_prefs().home_show_time &&
                 !persisted_prefs().home_show_weather && !persisted_prefs().home_show_battery);
    LATTER_CHECK(persisted_prefs().home_weather_tap_action == 1U &&
                 std::string_view(pref_home_weather_tap_cstr(persisted_prefs())) == "5-Day Forecast");
    LATTER_CHECK(get_pref_value_str(PrefKey::HOME_WEATHER_TAP_ACTION, persisted_prefs()) == "5-Day Forecast");
    LATTER_CHECK((p_eff & kPrefEffectRedraw) != 0U);
  }

  // 6. PSRAM cache evictor registry (breaks ui_gfx -> page_weather link inversion)
  {
    g_custom_psram_evictor_calls = 0;
    LATTER_CHECK(register_psram_cache_evictor(&test_custom_psram_evictor));
    LATTER_CHECK(register_psram_cache_evictor(&test_custom_psram_evictor));  // idempotent deduplication
    evict_registered_psram_caches();
    LATTER_CHECK(g_custom_psram_evictor_calls == 1);
    evict_registered_psram_caches();
    LATTER_CHECK(g_custom_psram_evictor_calls == 2);
  }
}

void test_reconnect_dirty_prefs_and_contract_wiring() {
  using namespace latter_core;

  // 1. Pref contract wiring: pref_key_name() covers all 72 PrefKey values and matches kPrefContractSpecs.
  size_t contract_matched = 0U;
  for (uint8_t k = 0; k < static_cast<uint8_t>(PrefKey::COUNT); ++k) {
    const auto pk = static_cast<PrefKey>(k);
    const std::string_view nm = pref_key_name(pk);
    LATTER_CHECK(!nm.empty());
    if (pk == PrefKey::BLE_BEACON_ENABLED || pk == PrefKey::TOOLS_ITEMS ||
        pk == PrefKey::GAMES_ITEMS || pk == PrefKey::THEME_COLOR_HEX) {
      LATTER_CHECK(find_pref_contract(nm) == nullptr);
    } else {
      const PrefContractSpec *spec = find_pref_contract(nm);
      LATTER_CHECK(spec != nullptr && spec->key == nm);
      ++contract_matched;
    }
  }
  LATTER_CHECK(contract_matched == 86U);
  LATTER_CHECK(std::string_view(pref_key_name(PrefKey::THEME_COLOR_HEX)) == "theme_color_hex");
  LATTER_CHECK(std::string_view(pref_key_name(PrefKey::BLE_BEACON_ENABLED)) == "ble_beacon_enabled");
  LATTER_CHECK(std::string_view(pref_key_name(PrefKey::TOOLS_ITEMS)) == "tools_items");
  LATTER_CHECK(std::string_view(pref_key_name(PrefKey::GAMES_ITEMS)) == "games_items");
  LATTER_CHECK(std::string_view(pref_key_name(PrefKey::MANUAL_BRIGHTNESS)) == "manual_brightness");
  LATTER_CHECK(std::string_view(pref_key_name(PrefKey::GLASS_STYLE)) == "glass_style");
  LATTER_CHECK(std::string_view(pref_key_name(PrefKey::HOME_SHOW_DATE)) == "home_show_date");
  LATTER_CHECK(std::string_view(pref_key_name(PrefKey::HOME_SHOW_TIME)) == "home_show_time");
  LATTER_CHECK(std::string_view(pref_key_name(PrefKey::HOME_SHOW_WEATHER)) == "home_show_weather");
  LATTER_CHECK(std::string_view(pref_key_name(PrefKey::HOME_WEATHER_TAP_ACTION)) == "home_weather_tap_action");
  LATTER_CHECK(std::string_view(pref_key_name(PrefKey::HOME_SHOW_BATTERY)) == "home_show_battery");
  LATTER_CHECK(std::string_view(pref_key_name(PrefKey::SETTINGS_ACCESS_POLICY)) == "settings_access_policy");
  LATTER_CHECK(std::string_view(pref_key_name(PrefKey::SHOW_CLOCK_SECONDS)) == "show_clock_seconds");
  LATTER_CHECK(std::string_view(pref_key_name(PrefKey::NAV_BAR_OVERFLOW)) == "nav_bar_overflow");
  // The single non-PersistedDevicePrefs contract spec is volatile weather_sim_condition.
  LATTER_CHECK(kPrefContractSpecs.size() == 87U);
  LATTER_CHECK(find_pref_contract("weather_sim_condition") != nullptr);

  // Generated default & clamp wiring on PersistedDevicePrefs.
  {
    PersistedDevicePrefs def{};
    LATTER_CHECK(def.manual_brightness == static_cast<uint8_t>(kPrefDefaultManualBrightness));
    LATTER_CHECK(def.day_brightness == static_cast<uint8_t>(kPrefDefaultDayBrightness));
    LATTER_CHECK(def.night_brightness == static_cast<uint8_t>(kPrefDefaultNightBrightness));
    LATTER_CHECK(def.bedtime_brightness == static_cast<uint8_t>(kPrefDefaultBedtimeBrightness));
    LATTER_CHECK(def.alert_volume == static_cast<uint8_t>(kPrefDefaultAlertVolume));
    LATTER_CHECK(def.album_art_style == kPrefDefaultAlbumArtStyleIdx);
    LATTER_CHECK(def.glass_style == kPrefDefaultGlassStyleIdx);
    LATTER_CHECK(def.music_auto_open == kPrefDefaultMusicAutoOpenIdx);
    LATTER_CHECK(def.do_not_disturb == kPrefDefaultDoNotDisturb);
    def.manual_brightness = 250U;
    def.day_brightness = 0U;
    def.alert_volume = 1U;
    clamp_prefs_to_capabilities(def);
    LATTER_CHECK(def.manual_brightness == static_cast<uint8_t>(kPrefMaxManualBrightness));
    LATTER_CHECK(def.day_brightness == static_cast<uint8_t>(kPrefMinDayBrightness));
    LATTER_CHECK(def.alert_volume == static_cast<uint8_t>(kPrefMinAlertVolume));
  }

  // 2. P0 Reconnect Pref-Loss Fix: offline dirty prefs survive pre-hello pushes (even with in_seq > prefs_seq)
  //    and stale post-hello pushes (in_seq <= prefs_seq), and only clear after hello completes with newer in_seq.
  reset_all_proto_rev_guards();
  auto &p = persisted_prefs();
  p = PersistedDevicePrefs{};
  device_prefs_state() = DevicePrefsState{};
  hello_sync_state() = HelloSyncState{};

  p.prefs_seq = 10U;
  p.manual_brightness = 80U;
  p.day_brightness = 70U;
  p.time_format = 0U;  // 12-hour
  p.dirty_mask.clear();

  // Simulate offline on-device pref edits prior to reconnect.
  p.manual_brightness = 35U;
  p.time_format = 1U;  // 24-hour
  const uint32_t off_seq = stamp_local_pref_dirty(
      pref_key_bit(PrefKey::MANUAL_BRIGHTNESS) | pref_key_bit(PrefKey::TIME_FORMAT),
      p, device_prefs_state());

  // Case A: device_hello is in-flight; HA pushes a pre-hello snapshot with higher in_seq=12.
  hello_sync_state().in_flight = true;
  {
    uint32_t eff = 0U;
    LATTER_CHECK(parse_proto_device_prefs_payload(
        build_proto_kv_packet(201, 1,
                              {{"prefs_seq", "12"},
                               {"manual_brightness", "90"},
                               {"time_format", "12-hour"},
                               {"day_brightness", "60"}}),
        eff, 1000U));
    LATTER_CHECK(p.manual_brightness == 35U);
    LATTER_CHECK(p.time_format == 1U);
    LATTER_CHECK(p.day_brightness == 60U);
    LATTER_CHECK((p.dirty_mask & pref_key_bit(PrefKey::MANUAL_BRIGHTNESS)).any());
    LATTER_CHECK((p.dirty_mask & pref_key_bit(PrefKey::TIME_FORMAT)).any());
    LATTER_CHECK(p.prefs_seq == 10U);
  }

  // Case B: device_hello is still in-flight; HA pushes an older in_seq=8 snapshot.
  {
    uint32_t eff = 0U;
    LATTER_CHECK(parse_proto_device_prefs_payload(
        build_proto_kv_packet(201, 2,
                              {{"prefs_seq", "8"},
                               {"manual_brightness", "95"},
                               {"time_format", "12-hour"},
                               {"day_brightness", "55"}}),
        eff, 1100U));
    LATTER_CHECK(p.manual_brightness == 35U);
    LATTER_CHECK(p.time_format == 1U);
    LATTER_CHECK(p.day_brightness == 55U);
    LATTER_CHECK((p.dirty_mask & pref_key_bit(PrefKey::MANUAL_BRIGHTNESS)).any());
    LATTER_CHECK((p.dirty_mask & pref_key_bit(PrefKey::TIME_FORMAT)).any());
    LATTER_CHECK(p.prefs_seq == 10U);
  }

  // Case C: hello finishes, but a stale push arrives with in_seq=10 <= p.prefs_seq.
  hello_sync_state().in_flight = false;
  {
    uint32_t eff = 0U;
    LATTER_CHECK(parse_proto_device_prefs_payload(
        build_proto_kv_packet(201, 3,
                              {{"prefs_seq", "10"},
                               {"manual_brightness", "88"},
                               {"time_format", "12-hour"},
                               {"day_brightness", "50"}}),
        eff, 1200U));
    LATTER_CHECK(p.manual_brightness == 35U);
    LATTER_CHECK(p.time_format == 1U);
    LATTER_CHECK(p.day_brightness == 50U);
    LATTER_CHECK((p.dirty_mask & pref_key_bit(PrefKey::MANUAL_BRIGHTNESS)).any());
    LATTER_CHECK((p.dirty_mask & pref_key_bit(PrefKey::TIME_FORMAT)).any());
    LATTER_CHECK(p.prefs_seq == 10U);
  }

  // Case D: post-hello authoritative push arrives with cumulative ACK (acked_boot_id + acked_client_seq).
  {
    const std::string bid = std::to_string(device_boot_id());
    const std::string oseq = std::to_string(off_seq);
    uint32_t eff = 0U;
    LATTER_CHECK(parse_proto_device_prefs_payload(
        build_proto_kv_packet(201, 4,
                              {{"prefs_seq", "12"},
                               {"manual_brightness", "35"},
                               {"time_format", "24-hour"},
                               {"day_brightness", "65"},
                               {"acked_boot_id", bid},
                               {"acked_client_seq", oseq}}),
        eff, 1300U));
    LATTER_CHECK(p.manual_brightness == 35U);
    LATTER_CHECK(p.time_format == 1U);
    LATTER_CHECK(p.day_brightness == 65U);
    LATTER_CHECK(p.dirty_mask.empty());
    LATTER_CHECK(p.prefs_seq == 12U);
  }

  // Case E: clean device (empty dirty_mask) during hello in_flight still accepts HA prefs and advances prefs_seq.
  hello_sync_state().in_flight = true;
  {
    uint32_t eff = 0U;
    LATTER_CHECK(parse_proto_device_prefs_payload(
        build_proto_kv_packet(201, 5, {{"prefs_seq", "15"}, {"manual_brightness", "75"}}),
        eff, 1400U));
    LATTER_CHECK(p.manual_brightness == 75U);
    LATTER_CHECK(p.dirty_mask.empty());
    LATTER_CHECK(p.prefs_seq == 15U);
  }
  hello_sync_state() = HelloSyncState{};
}

void test_core_store_consolidation() {
  LATTER_CHECK(&latter_core::link_state() == &latter_core::g_link_state);
  LATTER_CHECK(&latter_core::proto_mismatch_warn_count() == &latter_core::g_proto_mismatch_warn_count);
  LATTER_CHECK(&latter_core::device_prefs_state() == &latter_core::g_device_prefs_state);
  LATTER_CHECK(&latter_core::persisted_prefs() == &latter_core::g_persisted_prefs);
  LATTER_CHECK(&latter_core::bedtime_schedule_tracker() == &latter_core::g_bedtime_schedule_tracker);
  LATTER_CHECK(&latter_core::runtime_state() == &latter_core::g_runtime_state);
  LATTER_CHECK(&latter_core::media_state() == &latter_core::g_media_state);
  LATTER_CHECK(&latter_core::home_hub_state() == &latter_core::g_home_hub_state);
  LATTER_CHECK(&latter_core::area_ctx_state() == &latter_core::g_area_ctx_state);
  LATTER_CHECK(&latter_core::remote_state() == &latter_core::g_remote_state);
  LATTER_CHECK(&latter_core::weather_state() == &latter_core::g_weather_state);
  LATTER_CHECK(&latter_core::calendar_state() == &latter_core::g_calendar_state);
  LATTER_CHECK(&latter_core::shortcuts_state() == &latter_core::g_shortcuts_state);

  const latter_core::CoreStoreFootprint fp = latter_core::core_store_footprint();
  LATTER_CHECK(fp.pod_bytes > 0U);
  LATTER_CHECK(fp.dynamic_bytes > 0U);
  LATTER_CHECK(fp.total_bytes == fp.pod_bytes + fp.dynamic_bytes);

  const uint32_t prev_seq = latter_core::g_persisted_prefs.prefs_seq;
  latter_core::g_persisted_prefs.prefs_seq = 777U;
  LATTER_CHECK(latter_core::persisted_prefs().prefs_seq == 777U);
  latter_core::g_persisted_prefs.prefs_seq = prev_seq;

  latter_core::reset_runtime_state(true);
  LATTER_CHECK(&latter_core::runtime_state() == &latter_core::g_runtime_state);
}

void test_settings_audit_prefs_policies_and_ui() {
  using namespace latter_core;
  using namespace latter_ui;

  reset_runtime_state();
  reset_all_proto_rev_guards();

  // 1. All 10 new prefs parse, clamp, and serialize cleanly
  auto &p = persisted_prefs();
  p = PersistedDevicePrefs{};
  PrefMask chg{};
  uint32_t eff = 0U;

  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::SETTINGS_ACCESS_POLICY, "Require PIN", chg, eff));
  LATTER_CHECK(p.settings_access_policy_enum() == SettingsAccessPolicy::RequirePin);
  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::SETTINGS_ACCESS_POLICY, "Studio Only", chg, eff));
  LATTER_CHECK(p.settings_access_policy_enum() == SettingsAccessPolicy::StudioOnly);

  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::BEDTIME_MUTE_WAKE_WORD, "true", chg, eff));
  LATTER_CHECK(p.bedtime_mute_wake_word);

  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::NOTIFY_WAKE_POLICY, "Critical Only", chg, eff));
  LATTER_CHECK(p.notify_wake_policy_enum() == NotifyWakePolicy::CriticalOnly);

  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::DND_ALLOW_CRITICAL, "false", chg, eff));
  LATTER_CHECK(!p.dnd_allow_critical);

  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::SCREENSAVER_BRIGHTNESS, "3", chg, eff));
  LATTER_CHECK(p.screensaver_brightness == 3U);
  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::SCREENSAVER_BRIGHTNESS, "25", chg, eff));
  LATTER_CHECK(p.screensaver_brightness == 25U);
  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::SCREENSAVER_BRIGHTNESS, "0", chg, eff));
  LATTER_CHECK(p.screensaver_brightness == 0U);

  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::WALLPAPER_SCRIM, "Dark", chg, eff));
  LATTER_CHECK(p.wallpaper_scrim_enum() == WallpaperScrim::Dark);

  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::CALENDAR_DEFAULT_TAB, "Week", chg, eff));
  LATTER_CHECK(p.calendar_default_tab_enum() == CalendarDefaultTab::Week);

  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::MUSIC_DEFAULT_TAB, "Queue", chg, eff));
  LATTER_CHECK(p.music_default_tab_enum() == MusicDefaultTab::Queue);

  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::CAMERA_HUD_TIMEOUT, "Always On", chg, eff));
  LATTER_CHECK(p.camera_hud_timeout_ms() == 0U);
  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::CAMERA_HUD_TIMEOUT, "10s", chg, eff));
  LATTER_CHECK(p.camera_hud_timeout_ms() == 10000U);

  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::SHOW_CLOCK_SECONDS, "false", chg, eff));
  LATTER_CHECK(!p.show_clock_seconds);

  // 2. Stationary display idle screen-off when docked_idle_timeout != Never
  {
    PersistedDevicePrefs stp{};
    stp.docked_idle_timeout = 3U;  // "1 min"
    LATTER_CHECK(stp.docked_idle_timeout_ms() == 60000U);
    stp.docked_idle_timeout = 6U;  // "Never"
    LATTER_CHECK(stp.docked_idle_timeout_ms() == 0U);
  }

  // 3. Notify wake policy & DND critical bypass policy
  p = PersistedDevicePrefs{};
  p.do_not_disturb = true;
  p.dnd_allow_critical = false;
  LATTER_CHECK(should_suppress_alert_in_dnd(p.do_not_disturb, AlertPriority::Normal, false, p.dnd_allow_critical));
  LATTER_CHECK(should_suppress_alert_in_dnd(p.do_not_disturb, AlertPriority::Warning, false, p.dnd_allow_critical));
  LATTER_CHECK(should_suppress_alert_in_dnd(p.do_not_disturb, AlertPriority::Critical, false, p.dnd_allow_critical));
  p.dnd_allow_critical = true;
  LATTER_CHECK(!should_suppress_alert_in_dnd(p.do_not_disturb, AlertPriority::Critical, false, p.dnd_allow_critical));
  LATTER_CHECK(should_suppress_alert_in_dnd(p.do_not_disturb, AlertPriority::Warning, false, p.dnd_allow_critical));

  p.do_not_disturb = false;
  p.notify_wake_policy = static_cast<uint8_t>(NotifyWakePolicy::WarningAndCritical);
  LATTER_CHECK(!should_wake_display_for_alert(p.notify_wake_policy, AlertPriority::Normal, false));
  LATTER_CHECK(should_wake_display_for_alert(p.notify_wake_policy, AlertPriority::Warning, false));
  LATTER_CHECK(should_wake_display_for_alert(p.notify_wake_policy, AlertPriority::Critical, false));
  p.notify_wake_policy = static_cast<uint8_t>(NotifyWakePolicy::CriticalOnly);
  LATTER_CHECK(!should_wake_display_for_alert(p.notify_wake_policy, AlertPriority::Warning, false));
  LATTER_CHECK(should_wake_display_for_alert(p.notify_wake_policy, AlertPriority::Critical, false));
  p.notify_wake_policy = static_cast<uint8_t>(NotifyWakePolicy::Never);
  LATTER_CHECK(!should_wake_display_for_alert(p.notify_wake_policy, AlertPriority::Critical, false));

  // 4. Settings dashboard tile count across hardware trait combinations
  static_assert(system_dashboard_item_count_for(true, false) == 6);
  static_assert(system_dashboard_item_count_for(true, true) == 5);
  static_assert(system_dashboard_item_count_for(false, true) == 5);

  // 5. Doorbell reply phrases unpacked from cameras_catalog.doorbell_reply_phrases
  LATTER_CHECK(parse_proto_cameras_catalog_payload(build_proto_json_packet(
      77, 1,
      R"({"chunk_index":0,"chunk_count":1,"doorbell_reply_phrases":["Coming out!","Leave at door"]})")));
  LATTER_CHECK(!cameras_state().reply_phrases.empty() &&
               cameras_state().reply_phrases[0] == "Coming out!");

  // 6. Settings access policy: StudioOnly routes to SYSTEM_INFO; RequirePin unlocks on settings_unlock:ok
  auto &rs = runtime_state();
  auto &eng = touch_engine();
  p = PersistedDevicePrefs{};
  p.settings_access_policy = static_cast<uint8_t>(SettingsAccessPolicy::StudioOnly);
  rs.nav.gui_page = PageId::HOME;
  rs.nav.system_menu_mode = SystemMenuMode::DASHBOARD;
  (void)eng.execute_device_ui_command("nav:app:settings", 50000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::SYSTEM && rs.nav.system_menu_mode == SystemMenuMode::SYSTEM_INFO);

  p.settings_access_policy = static_cast<uint8_t>(SettingsAccessPolicy::RequirePin);
  rs.nav.settings_pin_unlocked = false;
  link_state().ha_connected = true;
  (void)eng.execute_device_ui_command("nav:settings:power", 50100U);
  LATTER_CHECK(ui::pin_pad_state().open);
  (void)eng.execute_device_ui_command("settings_unlock:ok", 50200U);
  LATTER_CHECK(rs.nav.settings_pin_unlocked);
  LATTER_CHECK(rs.nav.gui_page == PageId::SYSTEM && rs.nav.system_menu_mode == SystemMenuMode::POWER);
  ui::pin_pad_scrub();
  home_dock_anim() = {};
  mode_bar_anim() = {};
  edge_bounce().clear();
  reset_runtime_state(true);
}

void test_wave3_nvs_coalescing_and_zero_padding() {
  using namespace latter_core;
  reset_runtime_state(true);

  // 1. A12: Rapid custom-color & local pref key edits coalesce via schedule_persisted_prefs_save
  uint32_t eff = 0U;
  LATTER_CHECK(!device_prefs_state().nvs_save_pending);
  LATTER_CHECK(record_local_custom_color_save(0x112233UL, 1000U, eff));
  LATTER_CHECK(device_prefs_state().nvs_save_pending);
  LATTER_CHECK(device_prefs_state().nvs_dirty_since_ms == 1000U);
  LATTER_CHECK((eff & kPrefEffectThemePreset) != 0U);

  // Unchanged custom color save is a no-op (returns false, no effects)
  LATTER_CHECK(!record_local_custom_color_save(0x112233UL, 1050U, eff));
  LATTER_CHECK(eff == kPrefEffectNone);

  // 10 rapid local pref edits stay coalesced under the same pending dirty timestamp
  for (uint32_t i = 0; i < 10U; ++i) {
    LATTER_CHECK(record_local_custom_color_save(0x200000UL + i, 1100U + i * 20U, eff));
    sync_local_pref_key_edit(PrefKey::ALARMS_SUMMARY);
    LATTER_CHECK(device_prefs_state().nvs_save_pending);
  }
  LATTER_CHECK(!tick_persisted_prefs_flush(2000U, 1500U));
  LATTER_CHECK(device_prefs_state().nvs_save_pending);
  LATTER_CHECK(tick_persisted_prefs_flush(2600U, 1500U));
  LATTER_CHECK(!device_prefs_state().nvs_save_pending);

  // 2. A12: Deterministic TLV hash across differently-poisoned stack memory (zero padding sensitivity)
  alignas(PersistedDevicePrefs) unsigned char raw_a[sizeof(PersistedDevicePrefs)];
  alignas(PersistedDevicePrefs) unsigned char raw_b[sizeof(PersistedDevicePrefs)];
  std::memset(raw_a, 0xAA, sizeof(raw_a));
  std::memset(raw_b, 0x55, sizeof(raw_b));
  auto *pa = new (raw_a) PersistedDevicePrefs{};
  auto *pb = new (raw_b) PersistedDevicePrefs{};
  LATTER_CHECK(hash_persisted_prefs(*pa) == hash_persisted_prefs(*pb));
  const PersistedDevicePrefs def_val{};
  LATTER_CHECK(hash_persisted_prefs(def_val) == hash_persisted_prefs(*pa));

  reset_runtime_state(true);
}

}  // namespace

void run_state_prefs_nvs_tests() {
  test_device_prefs_v2_and_event_timer_sync();
  test_universal_shortcuts_and_pinned_app();
  test_tools_games_launcher_prefs_and_stopwatch_commands();
  test_bedtime_mode_d063();
  test_full_spectrum_brightness_d065();
  test_ambient_light_brightness_d075();
  test_music_auto_open_and_lyrics_fallback_d080();
  test_manifest_and_sync_contracts();
  test_reconnect_dirty_prefs_and_contract_wiring();
  test_core_store_consolidation();
  test_settings_audit_prefs_policies_and_ui();
  test_wave3_nvs_coalescing_and_zero_padding();
}

}  // namespace latter_test
