#include "test_harness.h"

namespace latter_test {

namespace {

void test_music_remote_override_and_volume_feedback() {
  latter_core::clear_remote_play_override();

  LATTER_CHECK(latter_core::is_music_playing_effective(true, false, "playing", 1000U));
  LATTER_CHECK(latter_core::is_music_playing_effective(true, false, "buffering", 1000U));
  LATTER_CHECK(!latter_core::is_music_playing_effective(true, true, "idle", 1000U));
  LATTER_CHECK(latter_core::is_music_playing_effective(false, true, "idle", 1000U));

  latter_core::set_remote_play_override(false, 2000U);
  LATTER_CHECK(!latter_core::is_music_playing_effective(true, false, "playing", 3500U));
  LATTER_CHECK(latter_core::is_music_playing_effective(true, false, "playing", 4600U));

  const std::string touch_cpp = read_repo_glob("../../components/latter_ui", "touch_", ".cpp");
  LATTER_CHECK(touch_cpp.find("set_remote_play_override(") == std::string::npos);
  LATTER_CHECK(touch_cpp.find("media_step_volume(") != std::string::npos);
  LATTER_CHECK(touch_cpp.find("touch_router().note_tap(") == std::string::npos);
  LATTER_CHECK(touch_cpp.find(".last_tap_ms") == std::string::npos);
  LATTER_CHECK(touch_cpp.find("QUICK_VOL_MUTE_BTN") != std::string::npos);

  const std::string music_cpp = read_repo_file("../../components/latter_ui/page_music.cpp");
  const std::string remote_cpp = read_repo_file("../../components/latter_ui/page_remote.cpp");
  const std::string gui_yaml = read_repo_files({
      "../../modules/gui.yaml",
      "../../components/latter_ui/ui_compositor.cpp",
  });
  const std::string state_h = read_repo_glob("../../include/state", "", ".h");
  LATTER_CHECK(music_cpp.find("art_mode == \"None\"") != std::string::npos);
  LATTER_CHECK(music_cpp.find("ui::render_non_art_backdrop(") != std::string::npos);
  LATTER_CHECK(music_cpp.find("ui::render_volume_popover(") != std::string::npos);
  LATTER_CHECK(remote_cpp.find("render_page_wallpaper_base(") == std::string::npos);
  LATTER_CHECK(remote_cpp.find("ui::mode_bar(") != std::string::npos);
  LATTER_CHECK(remote_cpp.find("compute_remote_dpad_geom(current_display_spec())") != std::string::npos);
  LATTER_CHECK(remote_cpp.find("remote_target_vol_pct()") != std::string::npos);
  LATTER_CHECK(gui_yaml.find("render_page_wallpaper_base(") != std::string::npos);
  LATTER_CHECK(latter_ui::resolve_backdrop_mode(
                   latter_core::PageId::REMOTE, 0, true, true, false, true) ==
               latter_ui::BackdropMode::CustomWallpaper);
  LATTER_CHECK(state_h.find("kPrefOptsAlbumArtStyle") != std::string::npos);
  LATTER_CHECK(latter_core::kPrefOptsAlbumArtStyle.size() == 4U &&
               latter_core::kPrefOptsAlbumArtStyle[0] == "Full Screen" &&
               latter_core::kPrefOptsAlbumArtStyle[1] == "Letterbox" &&
               latter_core::kPrefOptsAlbumArtStyle[2] == "Standard" &&
               latter_core::kPrefOptsAlbumArtStyle[3] == "None");

  latter_ui::touch_router().note_tap(10000U);
  LATTER_CHECK(!latter_ui::touch_router().allow_tap(10080U, latter_ui::TOUCH_DEBOUNCE_BUTTON));
  LATTER_CHECK(latter_ui::touch_router().allow_tap(10200U, latter_ui::TOUCH_DEBOUNCE_BUTTON));

  latter_core::reset_runtime_state();
  latter_core::persisted_prefs() = latter_core::PersistedDevicePrefs{};
  latter_core::persisted_prefs().volume_step_size = 5U;
  latter_core::media_state().is_local = true;
  auto &rs_vol = latter_core::runtime_state();
  LATTER_CHECK(std::fabs(latter_core::media_step_volume(1, 0.55f, 5000U) - 0.60f) < 0.01f);
  LATTER_CHECK(rs_vol.music.action_feedback == "Volume: 60%" && rs_vol.music.feedback_timer == 5000U &&
               rs_vol.music.has_local_vol_tap);
  LATTER_CHECK(std::fabs(latter_core::media_step_volume(-1, 0.12f, 5200U) - 0.07f) < 0.01f);
  LATTER_CHECK(rs_vol.music.action_feedback == "Volume: 7%");
  LATTER_CHECK(std::fabs(latter_core::media_step_volume(-1, 0.03f, 5300U) - 0.0f) < 0.01f);
  LATTER_CHECK(rs_vol.music.action_feedback == "Volume: Muted");

  latter_core::media_state().is_local = false;
  rs_vol.music.active_speaker_entity = "media_player.office";
  rs_vol.music.remote_vol_pct = 55;
  rs_vol.music.has_local_vol_tap = false;
  LATTER_CHECK(latter_core::media_step_volume(1, 0.55f, 6000U) < 0.0f);
  LATTER_CHECK(rs_vol.music.remote_vol_pct == 55 && !rs_vol.music.has_local_vol_tap &&
               latter_core::last_local_vol_tap_ms() == 5300U &&
               rs_vol.music.action_feedback == "Volume +" && rs_vol.music.feedback_timer == 6000U);
  LATTER_CHECK(latter_core::media_step_volume(-1, 0.55f, 6200U) < 0.0f);
  LATTER_CHECK(rs_vol.music.remote_vol_pct == 55 &&
               latter_core::last_local_vol_tap_ms() == 5300U &&
               rs_vol.music.action_feedback == "Volume -" && rs_vol.music.feedback_timer == 6200U);

  // FW-08: set_speaker_vol_pct() arms has_local_vol_tap alongside last_local_vol_tap_ms()
  rs_vol.music.has_local_vol_tap = false;
  latter_ui::touch_engine().runtime().set_speaker_vol_pct(42);
  LATTER_CHECK(rs_vol.music.has_local_vol_tap && latter_core::persisted_prefs().speaker_volume_pct == 42U);
  latter_core::reset_runtime_state();
}

void test_phase3_weather_sky_backdrop_and_home_scene() {
  using latter_ui::BackdropMode;
  using latter_ui::resolve_backdrop_mode;

  LATTER_CHECK(resolve_backdrop_mode(1, 0, true, true, false, true) == BackdropMode::LiveWeatherSky);
  LATTER_CHECK(resolve_backdrop_mode(5, 0, true, true, false, true) == BackdropMode::LiveWeatherSky);
  LATTER_CHECK(resolve_backdrop_mode(1, 0, false, true, false, true) == BackdropMode::CustomWallpaper);
  LATTER_CHECK(resolve_backdrop_mode(5, 0, false, true, false, true) == BackdropMode::LiveWeatherSky);
  LATTER_CHECK(resolve_backdrop_mode(1, 0, false, false, false, false, true) == BackdropMode::DayNightSky);
  LATTER_CHECK(resolve_backdrop_mode(0, 0, true, true, false, true, true) == BackdropMode::SolidBlack);
  LATTER_CHECK(resolve_backdrop_mode(3, 0, true, true, false, true, true) == BackdropMode::SolidBlack);

  static_assert(!std::is_constructible_v<latter_ui::UiStrView, std::string &&>);
  static_assert(std::is_trivially_copyable_v<latter_ui::UiStrView>);
  const std::string live_s = "Thunderstorm (Night)";
  const latter_ui::UiStrView v_str{live_s};
  LATTER_CHECK(v_str == live_s && v_str.find("Night") != std::string_view::npos);

  latter_ui::FrameHitTable ht{};
  ht.clear();
  latter_ui::register_home_activity_hit_regions(ht, 233, 270, 380, 68, false, true, 3, -1, 56, 52);
  LATTER_CHECK(ht.count == 3);
  LATTER_CHECK(ht.hit_test(140, 270, latter_ui::kHitTap)->widget_id == latter_ui::WidgetId::HOME_ACT_ROW_0);
  LATTER_CHECK(ht.hit_test(423 - 80, 270, latter_ui::kHitTap)->widget_id == latter_ui::WidgetId::HOME_ACT_ACTION_0);
  LATTER_CHECK(ht.hit_test(423 - 20, 270, latter_ui::kHitTap)->widget_id == latter_ui::WidgetId::HOME_ACT_EXPAND);

  latter_core::reset_all_proto_rev_guards();
  latter_core::area_ctx_state() = latter_core::AreaContextState{};
  std::vector<std::string> ac_tok(static_cast<size_t>(latter_core::AreaTelemetryField::COUNT), "");
  ac_tok[static_cast<size_t>(latter_core::AreaTelemetryField::AREA_ID)] = "kitchen";
  ac_tok[static_cast<size_t>(latter_core::AreaTelemetryField::AREA_NAME)] = "Kitchen";
  ac_tok[static_cast<size_t>(latter_core::AreaTelemetryField::AREA_ICON)] = "mdi:countertop";
  LATTER_CHECK(latter_core::parse_proto_area_telemetry_payload(build_proto_packet(500, 1, ac_tok)));
  LATTER_CHECK(std::string_view(latter_core::resolve_area_dock_icon(latter_core::area_ctx_state())) == "mdi:countertop");

  auto &prefs = latter_core::persisted_prefs();
  auto &rs = latter_core::runtime_state();
  auto &dl_app = latter_core::display_lifecycle();
  dl_app.reset();
  prefs.wake_greeting = true;
  rs.nav.wake_greeting_pending = false;
  rs.nav.display_power_state = 2;
  rs.nav.standby_entered_ms = 1000U;
  dl_app.on_wake_active(60000U, rs.nav.display_power_state, rs.nav.sleep_start_time,
                        rs.nav.standby_entered_ms, prefs.wake_greeting, rs.nav.wake_greeting_pending);
  LATTER_CHECK(!rs.nav.wake_greeting_pending);
  rs.nav.display_power_state = 2;
  rs.nav.standby_entered_ms = 1000U;
  dl_app.on_wake_active(1000U + latter_core::DisplayLifecycleController::kStandbyGreetingMinMs,
                        rs.nav.display_power_state, rs.nav.sleep_start_time,
                        rs.nav.standby_entered_ms, prefs.wake_greeting, rs.nav.wake_greeting_pending);
  LATTER_CHECK(rs.nav.wake_greeting_pending);

  const std::string comp_h = read_repo_files({
      "../../include/ui_frame_context.h",
      "../../include/ui_compositor.h",
  });
  const std::string comp_cpp = read_repo_file("../../components/latter_ui/ui_compositor.cpp");
  const std::string weather_cpp = read_repo_files({
      "../../components/latter_ui/page_weather.cpp",
      "../../components/latter_ui/weather_sky_fx.cpp",
  });
  const std::string home_cpp = read_repo_file("../../components/latter_ui/page_home.cpp");
  const std::string gui_yaml = read_repo_files({
      "../../modules/gui.yaml",
      "../../components/latter_ui/ui_compositor.cpp",
  });

  LATTER_CHECK(comp_h.find("struct UiStrView") != std::string::npos);
  LATTER_CHECK(comp_h.find("resolve_backdrop_mode(") != std::string::npos);
  LATTER_CHECK(weather_cpp.find("SkyBaseCache") != std::string::npos);
  LATTER_CHECK(weather_cpp.find("WeatherSkyFadeState") != std::string::npos);
  LATTER_CHECK(home_cpp.find("register_home_activity_hit_regions(") != std::string::npos);
  LATTER_CHECK(gui_yaml.find("resolve_backdrop_mode(") != std::string::npos);
  LATTER_CHECK(comp_cpp.find("weather_sky_motion_stepping(") != std::string::npos);
  LATTER_CHECK(latter_ui::mdi_catalog_count() == 7447U);
}

void test_home_activity_card_d045() {
  using namespace latter_ui;
  using namespace latter_core;

  LATTER_CHECK(next_alarm_minutes_until(23, 30, true, 0, 22, 0, 3) == 90);
  LATTER_CHECK(next_alarm_minutes_until(3, 0, true, 3, 22, 0, 3) == 300);
  LATTER_CHECK(next_alarm_minutes_until(4, 0, true, 1, 23, 0, 1) == 300);
  LATTER_CHECK(next_alarm_minutes_until(4, 0, true, 2, 23, 0, 6) == 300);

  const HomeActivityItem off_only[2] = {
      {4, 1, false, false, false, "Alarm • 7:00 AM"},
      {5, 0, false, false, false, "FRI 10:00 • Dentist"},
  };
  LATTER_CHECK(resolve_home_activity_view(off_only, 2, 0U, true).visible_rows == 0);

  const HomeActivityItem multi_pin[4] = {
      {4, 1, false, true, true, "Alarm • 7:00 AM"},
      {2, 0, true, true, true, "Stopwatch • 01:12.4"},
      {4, 0, true, true, true, "Alarm • Snoozed"},
      {1, 1, true, true, true, "Timer 2 • 08:00"},
  };
  const HomeActivityView mp0 = resolve_home_activity_view(multi_pin, 4, 0U, true);
  const HomeActivityView mp1 = resolve_home_activity_view(multi_pin, 4, kHomeActivityRotateMs, true);
  LATTER_CHECK(mp0.pinned && mp0.top == 3 && mp0.bottom == 0);
  LATTER_CHECK(mp1.pinned && mp1.top == 3 && mp1.bottom == 1);

  const HomeActivityItem db_vs_timer[2] = {
      {1, 0, true, true, true, "Timer 1 • 00:15"},
      {6, 0, true, true, true, "Doorbell • Ringing"},
  };
  LATTER_CHECK(resolve_home_activity_view(db_vs_timer, 2, 0U, true).top == 1);
}

void test_home_hub_v6_alarm_caps_and_tools_pagination() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  int tabs[kMaxHomeHubTabs]{};
  LATTER_CHECK(parse_home_categories_csv(kDefaultHomeCategories, tabs, kMaxHomeHubTabs) == 5);

  const uint16_t caps_disarm_only = kAlarmCapCodeDisarm | kAlarmCapArmHome | kAlarmCapArmAway;
  LATTER_CHECK(evaluate_perimeter_pin_prompt("allow", "home_hub.alarm", "disarm", 0, caps_disarm_only, false));
  LATTER_CHECK(!evaluate_perimeter_pin_prompt("require_pin", "home_hub.alarm", "arm_away", 0, caps_disarm_only, false));
  LATTER_CHECK(evaluate_perimeter_action_blocked("block", "home_hub.alarm", "disarm", 0));

  MockRpcOutbox rpc_box{};
  latter_rpc::clear_pin_session_key();
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&rpc_box);
  latter_core::link_state().ha_connected = true;
  latter_core::emit_alarm_action("disarm", "2468");
  for (const auto &f : rpc_box.published) LATTER_CHECK(f.find("2468") == std::string::npos);

  LATTER_CHECK(latter_rpc::set_pin_session_key(
      "01020304", "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"));
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&rpc_box);
  rpc_box.published.clear();
  latter_core::emit_alarm_action("disarm", "2468");
  std::string alarm_joined;
  for (const auto &f : rpc_box.published) alarm_joined += f;
  LATTER_CHECK(alarm_joined.find("\"code\":\"v1:01020304:") != std::string::npos);
  LATTER_CHECK(alarm_joined.find("\"2468\"") == std::string::npos);
  reset_test_rpc_outbox();
  latter_rpc::clear_pin_session_key();

  static_assert(tile_grid_cols_for(466, 466, true, 266, 0, false) == 2 &&
                tile_grid_rows_for(466, 466, true, 266, 0, false) == 3);
  static_assert(tile_grid_cols_for(720, 720, false, 254, 145, true) == 3 &&
                tile_grid_rows_for(720, 720, false, 254, 145, true) == 3);
  const int per_pg = std::max(1, effective_tile_grid_cols() * effective_tile_grid_rows());
  const int active_cnt = active_tools_launcher_item_count(persisted_prefs());
  LATTER_CHECK(active_tools_launcher_page_count(persisted_prefs()) ==
               std::max(1, (active_cnt + per_pg - 1) / per_pg));

  const std::string wx_src = read_repo_files({
      "../../components/latter_ui/page_weather.cpp",
      "../../components/latter_ui/weather_sky_fx.cpp",
  });
  LATTER_CHECK(wx_src.find("enum class RainTier") != std::string::npos);
  LATTER_CHECK(wx_src.find("draw_soft_snowflake_q8(") != std::string::npos);
}

void test_calendar_app_d058() {
  using namespace latter_ui;
  using namespace latter_core;
  reset_runtime_state();
  reset_all_proto_rev_guards();

  static_assert(FrameHitTable::kMaxRegions == 128U);
  static_assert(is_leap_year(2028) && !is_leap_year(2027));
  LATTER_CHECK(parse_ymd_iso("2026-11-17") == 20261117);
  LATTER_CHECK(weekday_sun0_from_ymd(20261117) == 2);
  LATTER_CHECK(add_months_ymd(20280131, 1) == 20280229);

  std::vector<std::string> cal_tok(static_cast<size_t>(CalendarField::COUNT), "");
  cal_tok[static_cast<size_t>(CalendarField::SUMMARY)] = "TODAY 14:00|Design Review|Example HQ|0";
  cal_tok[static_cast<size_t>(CalendarField::EVENT_COUNT)] = "1";
  cal_tok[static_cast<size_t>(CalendarField::CALENDARS_META)] =
      std::string("calendar.family|Family|0|1|1") + kProtocolRecordSep + "calendar.holidays|US Holidays|3|0|0";
  LATTER_CHECK(parse_proto_calendar_payload(build_proto_packet(12, 1, cal_tok)));

  auto make_ev_rec = [](const char *s_ymd, const char *e_ymd, int s_min, int e_min,
                        int all_day, int cal_i, const char *uid, const char *rec_id,
                        const char *title, const char *loc, const char *desc) {
    std::string r;
    r += s_ymd; r.push_back(kProtocolFieldSep);
    r += e_ymd; r.push_back(kProtocolFieldSep);
    r += std::to_string(s_min); r.push_back(kProtocolFieldSep);
    r += std::to_string(e_min); r.push_back(kProtocolFieldSep);
    r += std::to_string(all_day); r.push_back(kProtocolFieldSep);
    r += std::to_string(cal_i); r.push_back(kProtocolFieldSep);
    r += uid; r.push_back(kProtocolFieldSep);
    r += rec_id; r.push_back(kProtocolFieldSep);
    r += title; r.push_back(kProtocolFieldSep);
    r += loc; r.push_back(kProtocolFieldSep);
    r += desc;
    return r;
  };

  const std::string chunk0 =
      make_ev_rec("2026-11-17", "2026-11-17", -1, -1, 1, 1, "u1", "", "Release Cut", "", "Lockstep") +
      kProtocolRecordSep +
      make_ev_rec("2026-11-17", "2026-11-17", 540, 600, 0, 0, "u2", "", "Morning Sync | Eng", "Lab", "");
  const std::string chunk1 =
      make_ev_rec("2026-11-17", "2026-11-17", 840, 900, 0, 0, "u3", "r3", "Design Review", "Example HQ", "Bring prototype");

  auto &store = calendar_window_store();
  reset_calendar_window_store();
  LATTER_CHECK(!apply_calendar_view_action(8, 1, 0, 2, "2026-10-15", "2027-01-20", chunk0));
  LATTER_CHECK(apply_calendar_view_action(8, 1, 1, 2, "2026-10-15", "2027-01-20", chunk1));
  LATTER_CHECK(store.count == 3);
  LATTER_CHECK(std::string_view(store.events[1].title) == "Morning Sync | Eng");

  auto &rt = runtime_state();
  rt.nav.gui_page = PageId::CALENDAR;
  rt.cal.drilldown = CalDrilldown::ADD_STEP1;
  start_calendar_dictation(1U, 5000U, rt);
  LATTER_CHECK(cal_dictation_active(rt));
  LATTER_CHECK(!should_va_takeover_preempt(true, true, true, PageId::CALENDAR, false));
  LATTER_CHECK(finish_calendar_dictation("  dentist appointment. ", 5800U, rt));
  LATTER_CHECK(rt.cal.draft_title == "Dentist appointment");

  // Alert preemption cancels active calendar dictation cleanly (D-100).
  start_calendar_dictation(2U, 6000U, rt);
  LATTER_CHECK(cal_dictation_active(rt));
  (void)preempt_va_for_alert_state(6500U, true);
  LATTER_CHECK(!cal_dictation_active(rt));

  // 128-event PSRAM window across 11 chunks of 12 events (D-100).
  static_assert(kMaxCalendarWindowEvents == 128);
  reset_calendar_window_store();
  constexpr int kChunkSize = 12;
  constexpr int kTotalEv = 128;
  constexpr int kNumChunks = (kTotalEv + kChunkSize - 1) / kChunkSize;
  for (int ci = 0; ci < kNumChunks; ++ci) {
    std::string chunk;
    const int base = ci * kChunkSize;
    const int end = std::min(kTotalEv, base + kChunkSize);
    for (int ei = base; ei < end; ++ei) {
      if (ei > base) chunk.push_back(kProtocolRecordSep);
      const std::string uid = "u" + std::to_string(ei);
      const std::string ttl = "Event " + std::to_string(ei);
      chunk += make_ev_rec("2026-11-21", "2026-11-21", 480 + (ei % 12) * 30, 510 + (ei % 12) * 30,
                           0, ei % 2, uid.c_str(), "", ttl.c_str(), "", "");
    }
    const bool committed = apply_calendar_view_action(20, 2, ci, kNumChunks, "2026-10-15", "2027-01-20", chunk);
    LATTER_CHECK(committed == (ci + 1 == kNumChunks));
  }
  LATTER_CHECK(store.count == kMaxCalendarWindowEvents);
  LATTER_CHECK(!store.loading && store.loading_started_ms == 0U);

  // Summary preview parses relative dates, weekdays, month/day, and HH:MM cleanly.
  CalendarWindowEvent prev_buf[kMaxCalendarSummaryPreviewEvents]{};
  const std::string summary_sample =
      std::string("TODAY 14:30|Standup|HQ|0") + kProtocolRecordSep +
      "TOM ALL DAY|Offsite||1" + kProtocolRecordSep +
      "FRI 09:15|Review||0" + kProtocolRecordSep +
      "DEC 05 18:00|Dinner|Downtown|0";
  // 2026-11-17 is Tuesday (wd=2); FRI (wd=5) is +3 days -> 2026-11-20.
  const int pcnt = populate_calendar_summary_preview(summary_sample, 20261117, prev_buf, kMaxCalendarSummaryPreviewEvents);
  LATTER_CHECK(pcnt == 4);
  LATTER_CHECK(prev_buf[0].start_ymd == 20261117 && prev_buf[0].start_min == 14 * 60 + 30 && prev_buf[0].all_day == 0U);
  LATTER_CHECK(prev_buf[1].start_ymd == 20261118 && prev_buf[1].all_day == 1U && prev_buf[1].start_min == -1);
  LATTER_CHECK(prev_buf[2].start_ymd == 20261120 && prev_buf[2].start_min == 9 * 60 + 15);
  LATTER_CHECK(prev_buf[3].start_ymd == 20261205 && prev_buf[3].start_min == 18 * 60);

  // sync_calendar_today_anchor handles cold-boot NTP sync, midnight rollover, and explicit browse preservation.
  CalendarUiState anchor_cal{};
  sync_calendar_today_anchor(anchor_cal, 20260101, false);
  LATTER_CHECK(anchor_cal.selected_ymd == 20260101 && anchor_cal.last_today_ymd == 0);
  sync_calendar_today_anchor(anchor_cal, 20261117, true);
  LATTER_CHECK(anchor_cal.selected_ymd == 20261117 && anchor_cal.draft_ymd == 20261117 && anchor_cal.last_today_ymd == 20261117);
  // Midnight rollover advances when anchored on yesterday.
  sync_calendar_today_anchor(anchor_cal, 20261118, true);
  LATTER_CHECK(anchor_cal.selected_ymd == 20261118 && anchor_cal.draft_ymd == 20261118);
  // Explicit user-browsed date + active composer draft are preserved across midnight.
  anchor_cal.selected_ymd = 20261225;
  anchor_cal.drilldown = CalDrilldown::ADD_STEP1;
  anchor_cal.draft_ymd = 20261118;
  sync_calendar_today_anchor(anchor_cal, 20261119, true);
  LATTER_CHECK(anchor_cal.selected_ymd == 20261225 && anchor_cal.draft_ymd == 20261118);

  // RouteId::CALENDAR_OVERVIEW overrides calendar_default_tab=Month, and read-only blocks CAL_ADD_BTN.
  auto &prefs = persisted_prefs();
  prefs.calendar_default_tab = static_cast<uint8_t>(CalendarDefaultTab::Month);
  TouchGestureEngine engine;
  auto &touch_rt = engine.runtime();
  touch_rt.time_valid = true;
  touch_rt.time_year = 2026;
  touch_rt.time_month = 11;
  touch_rt.time_day = 21;
  touch_rt.time_hour = 23;
  touch_rt.time_minute = 15;
  LATTER_CHECK(engine.navigate_route("calendar:overview", 10000U));
  LATTER_CHECK(rt.nav.gui_page == PageId::CALENDAR && rt.cal.subpage == CalendarSubpage::OVERVIEW);

  // Composer fresh reset + 23:xx time clamp on CAL_ADD_BTN tap.
  rt.cal.draft_title = "Stale Title";
  rt.cal.draft_location = "Stale Place";
  rt.cal.draft_rrule_idx = 3U;
  rt.cal.draft_all_day = true;
  frame_hits().clear();
  frame_hits().add_circle(300, 300, 24, WidgetId::CAL_ADD_BTN, kHitTap | kHitCircle);
  engine.on_touch_down(300, 300, 11000U);
  engine.on_touch_up(11050U);
  LATTER_CHECK(rt.cal.drilldown == CalDrilldown::ADD_STEP1);
  LATTER_CHECK(rt.cal.draft_title == "Reminder" && rt.cal.draft_location.empty());
  LATTER_CHECK(rt.cal.draft_rrule_idx == 0U && !rt.cal.draft_all_day);
  LATTER_CHECK(rt.cal.draft_start_min == 23 * 60 && rt.cal.draft_end_min == 24 * 60);

  // Read-only calendars ignore CAL_ADD_BTN tap.
  rt.cal.drilldown = CalDrilldown::NONE;
  calendar_state().calendars_meta = "calendar.holidays|US Holidays|3|0|0";
  frame_hits().clear();
  frame_hits().add_circle(300, 300, 24, WidgetId::CAL_ADD_BTN, kHitTap | kHitCircle);
  engine.on_touch_down(300, 300, 12000U);
  engine.on_touch_up(12050U);
  LATTER_CHECK(rt.cal.drilldown == CalDrilldown::NONE);

  // CHEVRON_DOWN clamps to filtered per-tab event count (0 events on selected day -> stays page 0).
  rt.cal.subpage = CalendarSubpage::DAY;
  rt.cal.selected_ymd = 20261230;
  rt.cal.day_page = 0;
  frame_hits().clear();
  frame_hits().add_rect(320, 200, 40, 40, WidgetId::CHEVRON_DOWN, kHitTap);
  engine.on_touch_down(340, 220, 13000U);
  engine.on_touch_up(13050U);
  LATTER_CHECK(rt.cal.day_page == 0);
}

void test_cameras_app_and_live_video_d066() {
  using namespace latter_ui;
  using namespace latter_core;
  reset_runtime_state();

  {
    MjpegFrameParser parser(64U);
    parser.set_boundary("multipart/x-mixed-replace; boundary=latterframe");
    std::vector<uint8_t> jpeg1 = {0xFF, 0xD8, 0x11, 0x22, 0x33, 0xFF, 0xD9};
    std::string stream = "--latterframe\r\nContent-Type: image/jpeg\r\nContent-Length: 7\r\n\r\n";
    stream.append(reinterpret_cast<const char *>(jpeg1.data()), jpeg1.size());
    stream.append("\r\n--latterframe\r\nContent-Length: 200\r\n\r\n");
    stream.append(200, 'X');
    stream.append("\r\n--latterframe--\r\n");

    size_t count = 0;
    for (char ch : stream) {
      const uint8_t b = static_cast<uint8_t>(ch);
      parser.feed(&b, 1U, [&](const uint8_t *, size_t len) {
        LATTER_CHECK(len == 7U);
        ++count;
      });
    }
    LATTER_CHECK(count == 1U && parser.frames_oversized() == 1U);
  }

  {
    auto &vc = video_client();
    vc.reset_for_test();
    vc.start("http://ha.local/api/latter/camera_stream/desk?sig=abc", 384U, 224U);
    const uint16_t px[4] = {0xF800U, 0x07E0U, 0x001FU, 0xFFFFU};
    vc.inject_host_frame_for_test(px, 2, 2);
    LATTER_CHECK(vc.has_frame() && vc.state() == VideoStreamState::STREAMING);
    vc.stop();
    LATTER_CHECK(vc.state() == VideoStreamState::IDLE);
  }

  {
    uint16_t rw = 0, rh = 0;
    // Round Uncropped (inscribed) vs Fill (square) vs Grid (square)
    resolve_camera_stream_dims(466, 466, true, false, false, false, rw, rh);
    LATTER_CHECK(rw == 384U && rh == 224U);
    resolve_camera_stream_dims(466, 466, true, false, false, false, rw, rh, false, true);
    LATTER_CHECK(rw == 384U && rh == 384U);
    resolve_camera_stream_dims(466, 466, true, false, true, false, rw, rh, false, true);
    LATTER_CHECK(rw == 464U && rh == 464U);
    resolve_camera_stream_dims(466, 466, true, true, false, false, rw, rh);
    LATTER_CHECK(rw == 304U && rh == 304U);
    resolve_camera_stream_dims(360, 360, true, false, false, false, rw, rh);
    LATTER_CHECK(rw == 288U && rh == 160U);
    resolve_camera_stream_dims(360, 360, true, true, false, false, rw, rh);
    LATTER_CHECK(rw == 240U && rh == 240U);
    // Non-round proportional bounding boxes (1280x800 P4 -> 768x480 default, 1280x800 when board overrides video_max_dim=1280)
    resolve_camera_stream_dims(1280, 800, false, false, true, false, rw, rh);
    LATTER_CHECK(rw == 768U && rh == 480U);
    resolve_camera_stream_dims(1280, 800, false, false, true, false, rw, rh, false, false, 0, 0, 1280);
    LATTER_CHECK(rw == 1280U && rh == 800U);
    resolve_camera_stream_dims(800, 480, false, false, false, false, rw, rh);
    LATTER_CHECK(rw == 480U && rh == 288U);
    resolve_camera_stream_dims(320, 480, false, false, false, false, rw, rh, true);
    LATTER_CHECK(rw == 320U && rh == 480U);
    LATTER_CHECK(resolve_camera_stream_fps(false, false, false, true) == 2U);
    LATTER_CHECK(resolve_camera_stream_fps(true, false, false, true) == 12U);
    LATTER_CHECK(resolve_camera_stream_fps(true, true, false, false) == 6U);
    LATTER_CHECK(resolve_camera_stream_fps(true, false, false, false, /*on_battery=*/true) == 10U);
    LATTER_CHECK(resolve_camera_stream_fps(true, true, false, false, /*on_battery=*/true) == 5U);

    // Grid URL includes &fit=fill / &fit=contain
    const std::string ents[2] = {"camera.front", "camera.back"};
    const std::string grid_fill = build_camera_grid_stream_url(
        "http://ha.local/api/latter/camera_stream/dev?sig=x", ents, 2, 480, 288, 6, true);
    LATTER_CHECK(grid_fill.find("/camera_grid/") != std::string::npos);
    LATTER_CHECK(grid_fill.find("&fit=fill") != std::string::npos);
    const std::string grid_contain = build_camera_grid_stream_url(
        "http://ha.local/api/latter/camera_stream/dev?sig=x", ents, 2, 480, 288, 6, false);
    LATTER_CHECK(grid_contain.find("&fit=contain") != std::string::npos);

    // kCamCapPinned & find_pinned_camera_index + stationary RTH exemptions (PINNED & 1-camera SINGLE)
    std::vector<CameraRecord> recs;
    const std::string wire =
        "camera.front|Front||9|\x1e"
        "camera.nursery|Nursery||72|";
    const int n = parse_cameras_records(wire, recs);
    LATTER_CHECK(n == 2);
    LATTER_CHECK(!recs[0].is_pinned() && recs[1].is_pinned());
    LATTER_CHECK(find_pinned_camera_index(recs.data(), n) == 1);

    // Universal Cameras RTH exemptions (GRID, SINGLE, CAROUSEL, PINNED stay active on both stationary and mobile)
    DeviceRuntimeState rth_rs{};
    PersistedDevicePrefs rth_p{};
    rth_p.home_screen_enabled = true;
    rth_p.return_to_home_timeout = 1U;
    rth_rs.nav.gui_page = PageId::CAMERAS;
    rth_rs.cameras.selected_idx = 1;
    cameras_state().records = recs;
    for (int cam_tab : {CamerasTab::GRID, CamerasTab::SINGLE, CamerasTab::CAROUSEL, CamerasTab::PINNED}) {
      rth_rs.cameras.tab = cam_tab;
      LATTER_CHECK(!should_return_to_home_on_idle(rth_rs, rth_p, false, false, /*is_stationary=*/true));
      LATTER_CHECK(!should_return_to_home_on_idle(rth_rs, rth_p, false, false, /*is_stationary=*/false));
    }
    cameras_state().records = {CameraRecord{"camera.front", "Front", "", 9U, ""}};
    rth_rs.cameras.tab = CamerasTab::SINGLE;
    LATTER_CHECK(!should_return_to_home_on_idle(rth_rs, rth_p, false, false, /*is_stationary=*/true));
    LATTER_CHECK(!should_return_to_home_on_idle(rth_rs, rth_p, false, false, /*is_stationary=*/false));

    // Screen-off transient reset clears quick_reply_open while preserving camera spot (page, tab, selection)
    rth_rs.cameras.tab = CamerasTab::SINGLE;
    rth_rs.cameras.selected_idx = 1;
    rth_rs.cameras.quick_reply_open = true;
    reset_transient_display_ui_state(rth_rs);
    LATTER_CHECK(!rth_rs.cameras.quick_reply_open);
    LATTER_CHECK(rth_rs.nav.gui_page == PageId::CAMERAS);
    LATTER_CHECK(rth_rs.cameras.tab == CamerasTab::SINGLE);
    LATTER_CHECK(rth_rs.cameras.selected_idx == 1);
  }

  LATTER_CHECK(!should_va_takeover_preempt(true, true, true, PageId::CAMERAS, false));
  LATTER_CHECK(should_va_takeover_preempt(true, true, false, PageId::CAMERAS, false));
}

void test_compiled_compositor_and_frame_ctx() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = 0;
  rs.nav.display_power_state = 0;
  rs.music.last_sendspin_title = "Compiled Track";

  HostSurfaceFixture fix{};
  LATTER_CHECK(&fix.ctx.state() == &rs);
  LATTER_CHECK(&fix.ctx.prefs() == &prefs);

  populate_frame_context_state(fix.ctx);
  LATTER_CHECK(fix.ctx.rs_ptr == &rs && fix.ctx.prefs_ptr == &prefs);
  LATTER_CHECK(fix.ctx.track_title == "Compiled Track");

  DeviceRuntimeState ro_rs{};
  ro_rs.nav.gui_page = PageId::CLOCK;
  PersistedDevicePrefs ro_prefs{};
  ro_prefs.time_format = 1U;
  fix.ctx.rs_ptr = &ro_rs;
  fix.ctx.prefs_ptr = &ro_prefs;
  LATTER_CHECK(fix.ctx.state().nav.gui_page == PageId::CLOCK);
  LATTER_CHECK(fix.ctx.prefs().is_24h());

  fix.ctx.rs_ptr = &rs;
  fix.ctx.prefs_ptr = &prefs;
  FrameRenderPlan plan{};
  dirty_band().mark_full();
  LATTER_CHECK(prepare_frame_plan(fix.ctx, plan));
  fix.fill();
  render_composed_frame(fix.surf, fix.ctx, plan);
  const auto sched = compute_post_frame_schedule(fix.ctx, plan);
  LATTER_CHECK(!sched.anim_full);
}

void test_9geom_hittable_and_gestures_d112_d116() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};
  HostSurfaceFixture fix{};
  touch_engine().runtime() = UiTouchRuntime{};
  TouchGestureEngine &eng = touch_engine();

  auto check_render = [&](const char * /*tag*/) {
    frame_hits().clear();
    populate_frame_context_state(fix.ctx);
    FrameRenderPlan plan{};
    dirty_band().mark_full();
    LATTER_CHECK(prepare_frame_plan(fix.ctx, plan));
    fix.fill();
    render_composed_frame(fix.surf, fix.ctx, plan);
    LATTER_CHECK(frame_hits().dropped_count == 0U);
    LATTER_CHECK(frame_hits().count <= FrameHitTable::kMaxRegions);
    LATTER_CHECK(frame_hits().count > 0U);
  };

  // 1. Worst-case FrameHitTable headroom across ControlTileGrid + complex pages (all 9 geometries)
  {
    auto &ac = area_ctx_state();
    ac.telemetry_epoch = 1U;
    ac.area_name = "Living Room";
    ac.area_id = "living_room";
    ac.available_domains = "pinned,light,climate,cover,switch,fan,scene,media_player";
    rs.area.active_area_name = "Living Room";
    rs.area.active_area_id = "living_room";
    rs.area.available_domains_csv = ac.available_domains;
    rs.area.domain_filter = "pinned";
    const size_t n_slots = std::min<size_t>(9U, DeviceRuntimeState::kCardSlotsPerPage);
    for (size_t i = 0; i < n_slots; ++i) {
      rs.area_entity_slots()[i].id = "light.l" + std::to_string(i);
      rs.area_entity_slots()[i].name = "Light " + std::to_string(i);
      rs.area_entity_slots()[i].type = "light";
      rs.area_entity_slots()[i].active = (i % 2U == 0U);
      rs.area_entity_slots()[i].level = (i % 2U == 0U) ? 80 : 0;
      rs.area_entity_slots()[i].caps = kLightCapBrightness | kLightCapColor;

      rs.area_list_slots()[i].id = "area_" + std::to_string(i);
      rs.area_list_slots()[i].name = "Area " + std::to_string(i);
      rs.area_list_slots()[i].type = "area";
    }
    rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 0;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 3;
    rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) = 0;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_LIST) = 2;

    rs.nav.gui_page = PageId::AREA;
    rs.nav.area_subpage = AreaSubpage::OVERVIEW;
    rs.area.browse_mode = "entities";
    check_render("area_overview");

    rs.nav.area_subpage = AreaSubpage::PICKER;
    rs.area.browse_mode = "areas";
    check_render("area_picker");

    // D-112 Gesture separation: horizontal swipe in canvas pages AREA_ENTITIES, never area_cat_dock_page
    rs.nav.area_subpage = AreaSubpage::OVERVIEW;
    rs.area.browse_mode = "entities";
    rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 0;
    rs.area.cat_dock_page = 0;
    check_render("area_d112");
    const int canvas_y = std::min(SCREEN_CY, layout().mode_bar_zone_top() - 24);
    const int drag_dx = std::max(60, SCREEN_W / 3);
    eng.on_touch_down(SCREEN_CX + drag_dx / 2, canvas_y, 1000U);
    eng.on_touch_move(SCREEN_CX - drag_dx / 2, canvas_y, 1060U);
    eng.on_touch_up(1100U);
    LATTER_CHECK(rs.area.cat_dock_page == 0);
  }

  // 2. Dynamic 1..6 timers & 0..6 alarms (D-114)
  {
    rs.nav.gui_page = PageId::TIME;
    rs.timers.active_count = kMaxTimers;
    for (int i = 0; i < kMaxTimers; ++i) {
      timer_slots()[i].running = (i % 2 == 0);
      timer_slots()[i].paused = (i % 2 == 1);
      timer_slots()[i].remaining_sec = 60 + i * 30;
      timer_slots()[i].target_ms = 60000U;
    }
    rs.nav.time_subpage = TimeSubpage::TIMERS;
    check_render("time_timers");

    prefs.alarm_count = kMaxAlarms;
    for (int i = 0; i < kMaxAlarms; ++i) {
      prefs.alarms[i].enabled = true;
      prefs.alarms[i].hour = static_cast<uint8_t>(6 + i);
      prefs.alarms[i].minute = 15U;
    }
    rs.nav.time_subpage = TimeSubpage::ALARMS;
    check_render("time_alarms");
  }

  // 3. Home Hub Entry & More Menu context + leave_active_app teardown
  {
    auto &hub = home_hub_state();
    hub.catalog_epoch = 1U;
    hub.home_categories = "alarm,intercom,thermostat,entry,vacuum";
    hub.alarms = {AlarmPanelItem{"alarm_control_panel.home", "Home Alarm", "", "disarmed", kAlarmCapDefault}};
    hub.entries.resize(9U);
    for (int i = 0; i < 9; ++i) {
      hub.entries[static_cast<size_t>(i)].entity_id = "lock.door_" + std::to_string(i);
      hub.entries[static_cast<size_t>(i)].name = "Door " + std::to_string(i);
      hub.entries[static_cast<size_t>(i)].is_lock = true;
      hub.entries[static_cast<size_t>(i)].lock_state = LockState::LOCKED;
    }
    rs.nav.gui_page = PageId::HOME_HUB;
    home_hub_tab() = HomeHubTab::ENTRY;
    hub.more_open = false;
    check_render("home_hub_entry");
    const int ctx_closed = compute_touch_context(rs);
    hub.more_open = true;
    const int ctx_open = compute_touch_context(rs);
    LATTER_CHECK(ctx_closed != ctx_open);
    eng.navigate_home(2000U);
    LATTER_CHECK(!hub.more_open);
  }

  // 4. Remote D-PAD & Devices (9 slots, D-115), Calendar Month (42 day cells), Calculator, PIN Pad
  {
    auto &rem = remote_state();
    rem.catalog_slots.clear();
    for (int i = 0; i < 9; ++i) {
      rem.catalog_slots.push_back(RemoteSlotItem{
          "media_player.tv" + std::to_string(i), "TV " + std::to_string(i), true});
    }
    remote_slots() = rem.catalog_slots;
    rs.nav.gui_page = PageId::REMOTE;
    rs.nav.remote_subpage = RemoteSubpage::DPAD;
    check_render("remote_dpad");
    rs.nav.remote_subpage = RemoteSubpage::DEVICES;
    check_render("remote_devices");

    rs.nav.gui_page = PageId::CALENDAR;
    rs.cal.subpage = CalendarSubpage::MONTH;
    check_render("cal_month");
    LATTER_CHECK(frame_hits().count < FrameHitTable::kMaxRegions);

    rs.nav.gui_page = PageId::TOOLS;
    rs.nav.tools_subpage = ToolsSubpage::CALCULATOR;
    check_render("tools_calc");

    ui::pin_pad_open(ui::PinPadTargetKind::ALARM_ACTION, "ALARM PIN", 3000U);
    check_render("pin_pad");
    ui::pin_pad_scrub();
  }
}

void test_timer_rollover_parity_fw05() {
  using namespace latter_ui;
  using namespace latter_core;

  auto render_timer_view = [](int v_slot, uint32_t now_ms, uint32_t target_ms,
                              std::vector<uint16_t> &out_buf, uint8_t &out_hits) {
    reset_runtime_state();
    HostSurfaceFixture fix{};
    auto &rs = runtime_state();
    rs.nav.gui_page = PageId::TIME;
    rs.nav.time_subpage = TimeSubpage::TIMERS;
    rs.nav.timer_page = 0;
    rs.timers.active_count = 1;
    timer_view_slot() = v_slot;
    auto &t0 = timer_slots()[0];
    t0 = MultiTimerSlot{};
    t0.running = true;
    t0.duration_sec = 120;
    t0.target_ms = target_ms;

    fix.ctx.now_ms = now_ms;
    fix.fill(0U);
    frame_hits().clear();
    frame_base_begin();
    render_active_page(fix.surf, fix.ctx);
    out_buf = fix.pixels;
    out_hits = frame_hits().count;
  };

  for (int v_slot : {0, 1}) {
    std::vector<uint16_t> base_buf;
    std::vector<uint16_t> wrapped_buf;
    uint8_t base_hits = 0U;
    uint8_t wrapped_hits = 0U;
    render_timer_view(v_slot, 1000U, 61000U, base_buf, base_hits);
    render_timer_view(v_slot, 0xFFFFFF00U, 59744U, wrapped_buf, wrapped_hits);
    LATTER_CHECK(base_hits == wrapped_hits);
    LATTER_CHECK(base_buf == wrapped_buf);
  }
}

}  // namespace

void run_pages_apps_tests() {
  test_music_remote_override_and_volume_feedback();
  test_phase3_weather_sky_backdrop_and_home_scene();
  test_home_activity_card_d045();
  test_home_hub_v6_alarm_caps_and_tools_pagination();
  test_calendar_app_d058();
  test_cameras_app_and_live_video_d066();
  test_compiled_compositor_and_frame_ctx();
  test_9geom_hittable_and_gestures_d112_d116();
  test_timer_rollover_parity_fw05();
}

}  // namespace latter_test
