#include "test_harness.h"
#include "ui_control_grid.h"

namespace latter_test {

void populate_rich_host_state(latter_ui::UiFrameContext &ctx) {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  reset_all_proto_rev_guards();
  reset_calendar_window_store();

  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};
  seed_hardware_sleep_defaults(prefs);
  prefs.alarms[0].enabled = true;
  prefs.alarms[0].hour = 7;
  prefs.alarms[0].minute = 30;
  prefs.alarms[0].recurrence = 0;

  auto &ac = area_ctx_state();
  ac = AreaContextState{};
  ac.telemetry_epoch = 1U;
  ac.telemetry_rev = 1U;
  ac.media_epoch = 1U;
  ac.media_rev = 1U;
  ac.config_epoch = 1U;
  ac.config_rev = 1U;
  ac.area_id = "living_room";
  ac.area_name = "Living Room";
  ac.area_icon = "mdi:sofa";
  ac.area_temp = 71.5f;
  ac.lights_on = 2;
  ac.covers_open = 1;
  ac.available_domains = "scene,light,cover,climate,fan,switch,media";
  ac.world_clocks_summary =
      R"([{"z":"Asia/Tokyo","l":"Kyoto","a":"JST","o":540,"d":0},{"z":"Europe/London","l":"London","a":"GMT","o":0,"d":0}])";

  auto &cs = cameras_state();
  cs = CamerasState{};
  cs.catalog_epoch = 1U;
  cs.catalog_rev = 1U;
  cs.records = {
      CameraRecord{"camera.front_door", "Front Door", "porch", 63U, "lock.front_door"},
      CameraRecord{"camera.patio", "Patio", "backyard", 40U, ""},
  };
  cs.camera_stream_url = "http://ha.local/api/latter/camera_stream/dev?sig=test";
  cs.camera_grid_url = "http://ha.local/api/latter/camera_grid/dev?sig=test";

  auto &hh = home_hub_state();
  hh = HomeHubState{};
  hh.catalog_epoch = 1U;
  hh.catalog_rev = 1U;
  hh.live_epoch = 1U;
  hh.live_rev = 1U;
  hh.home_categories = kDefaultHomeCategories;
  hh.alarms = {AlarmPanelItem{"alarm_control_panel.home", "Home Alarm", "", "disarmed",
                              kAlarmCapDefault | kAlarmCapArmNight}};
  hh.thermostats.resize(1U);
  hh.thermostats[0].entity_id = "climate.living_room";
  hh.thermostats[0].name = "Living Room";
  hh.thermostats[0].area_id = "living_room";
  hh.thermostats[0].mode = "heat";
  hh.thermostats[0].target_temp = 71;
  hh.thermostats[0].current_temp = 69.5f;
  hh.thermostats[0].caps = kClimateCapDefault;
  hh.entries.resize(2U);
  hh.entries[0].is_lock = true;
  hh.entries[0].entity_id = "lock.front_door";
  hh.entries[0].name = "Front Door";
  hh.entries[0].lock_state = LockState::LOCKED;
  hh.entries[1].is_lock = false;
  hh.entries[1].entity_id = "cover.garage";
  hh.entries[1].name = "Main Garage";
  hh.entries[1].garage_state = GarageState::CLOSED;
  hh.vacuums.resize(1U);
  hh.vacuums[0].entity_id = "vacuum.main_floor";
  hh.vacuums[0].name = "Main Floor";
  hh.vacuums[0].state = "Docked";
  hh.vacuums[0].caps = kVacuumCapDefault;

  auto &ms = media_state();
  ms = MediaState{};
  ms.epoch = 1U;
  ms.rev = 1U;
  ms.state = "playing";
  ms.playing = true;
  ms.title = "Midnight City";
  ms.artist = "M83";
  ms.album = "Hurry Up, We're Dreaming";
  ms.speaker_name = "Living Room";
  ms.active_speaker = "media_player.living_room";
  ms.has_volume = true;
  ms.volume = 0.65f;
  ms.duration = 244.0f;
  ms.position = 48.0f;
  ms.position_updated_ms = 20000U;
  ms.media_caps = kMediaCapDefault | kMediaCapShuffleSet | kMediaCapRepeatSet;
  {
    const std::string tkey = build_music_track_key(ms.title, ms.artist);
    const std::string lrc_blob =
        R"([[0,"Waiting in a car"],[45000,"Waiting for a ride in the dark"],[90000,"The night city grows"]])";
    (void)apply_music_lyrics_action(1, 1, 0, 1, tkey, true, lrc_blob, runtime_state().music.lyrics);
  }

  auto &wx = weather_state();
  wx = WeatherState{};
  wx.epoch = 1U;
  wx.rev = 1U;
  wx.condition = "partlycloudy";
  wx.temperature = 68.0f;
  wx.humidity = 52.0f;
  wx.wind_speed = 8.5f;
  wx.wind_bearing = 245.0f;
  wx.high = 72.0f;
  wx.low = 54.0f;
  wx.sun_state = "above_horizon";
  wx.sun_next_rising = "2026-11-21T06:52:00";
  wx.sun_next_setting = "2026-11-21T16:56:00";
  wx.moon_phase = "waxing_gibbous";
  wx.temp_unit = "F";
  wx.forecast_5d =
      R"([{"d":"Sat","h":70,"l":54,"c":"partlycloudy"},{"d":"Sun","h":72,"l":55,"c":"sunny"},{"d":"Mon","h":66,"l":51,"c":"rainy"}])";

  auto &rem = remote_state();
  rem = RemoteState{};
  rem.catalog_epoch = 1U;
  rem.catalog_rev = 1U;
  rem.live_epoch = 1U;
  rem.live_rev = 1U;
  rem.active_slot = 0;
  rem.configured_count = 3;
  rem.catalog_slots = {
      {"remote.apple_tv", "Apple TV", true},
      {"media_player.living_tv", "Living Area TV", false},
      {"media_player.shield_tv", "Shield TV", true},
  };
  rem.vol_target_name = "Sonos Arc";
  rem.vol_pct = 55;
  rem.vol_caps = kRemVolSet | kRemVolStep | kRemVolMute;
  rem.vol_muted = false;
  auto &rs_rem = runtime_state().remote;
  rs_rem.active_slot = 0;
  rs_rem.slots = rem.catalog_slots;
  rs_rem.vol_target_name = "Sonos Arc";
  rs_rem.vol_pct = 55;
  rs_rem.vol_caps = rem.vol_caps;
  rs_rem.vol_muted = false;

  auto &sc = shortcuts_state();
  sc = ShortcutsState{};
  sc.epoch = 1U;
  sc.rev = 1U;
  sc.live_received = true;
  sc.pinned_items.push_back(ShortcutItem{
      ShortcutKind::ROUTE, RouteId::WEATHER_MOON, "weather:moon", "", "Moon Phase", "mdi:moon-waning-crescent", false, -1});
  sc.pinned_items.push_back(ShortcutItem{
      ShortcutKind::ENTITY, RouteId::NONE, "light.living_lamp", "toggle", "Reading Lamp", "mdi:lamp", false, 1});

  auto &cal = calendar_state();
  cal = CalendarState{};
  cal.epoch = 1U;
  cal.rev = 1U;
  cal.count = 1;
  cal.summary = R"([{"t":"15:00","ti":"Design Review","l":"Lab","ad":0}])";
  cal.calendars_meta = R"([{"id":"calendar.family","l":"Family","ci":0,"cc":1,"cd":1}])";
  const std::string ev_chunk =
      R"([{"s":"2026-11-21","e":"2026-11-21","sm":900,"em":960,"ad":0,"ci":0,"u":"u1","r":"","t":"Design Review","l":"Lab","d":"Phase 5"}])";
  (void)apply_calendar_view_action(1, 1, 0, 1, "2026-11-01", "2026-12-31", ev_chunk);

  auto &rs = runtime_state();
  rs.area.active_area_id = "living_room";
  rs.area.active_area_name = "Living Room";
  rs.area.domain_filter = "light";
  BrowseSlotItem *area_slots = rs.area_entity_slots();
  area_slots[0].id = "light.sofa";
  area_slots[0].name = "Sofa Lights";
  area_slots[0].type = "light";
  area_slots[0].active = true;
  area_slots[0].level = 80;

  BrowseSlotItem *music_slots = rs.music_slots();
  music_slots[0].id = "library://album/1";
  music_slots[0].name = "Hurry Up, We're Dreaming";
  music_slots[0].type = "album";

  timer_slots()[0].duration_sec = 300;
  timer_slots()[0].remaining_sec = 180;
  timer_slots()[0].running = true;
  timer_slots()[0].target_ms = ctx.now_ms + 180000U;
  sync_multi_timer_state();
}

namespace {

bool is_d019_slot5_row_widget(uint16_t wid) noexcept {
  using namespace latter_ui;
  using namespace latter_core;
  return (wid >= WidgetId::LIST_SLOT_BASE && wid < WidgetId::LIST_SLOT_BASE + kMaxListSlots) ||
         (wid >= WidgetId::SYS_TOGGLE_ROW && wid < WidgetId::SYS_TOGGLE_ROW + kMaxListSlots) ||
         wid == WidgetId::SYS_BRI_SLIDER ||
         wid == WidgetId::SYS_ALERT_VOL_SLIDER ||
         wid == WidgetId::SYS_SECONDARY_BTN ||
         wid == WidgetId::QUICK_VOL_TARGET_BTN ||
         wid == WidgetId::QUICK_VOL_DOWN_BTN ||
         wid == WidgetId::QUICK_VOL_UP_BTN ||
         wid == WidgetId::QUICK_VOL_MUTE_BTN ||
         wid == WidgetId::QUICK_BRI_SLIDER ||
         wid == WidgetId::QUICK_BEDTIME_TOGGLE ||
         wid == WidgetId::QUICK_DND_TOGGLE ||
         wid == WidgetId::QUICK_ASSIST_BTN ||
         wid == WidgetId::QUICK_SCREEN_OFF_BTN ||
         wid == WidgetId::QUICK_SCREENSAVER_BTN ||
         wid == WidgetId::QUICK_HIBERNATE_BTN ||
         (wid >= WidgetId::INTERCOM_ROW_BASE && wid < WidgetId::INTERCOM_ROW_BASE + kMaxIntercomRowHitSlots) ||
         (wid >= WidgetId::INTERCOM_PEER_BASE && wid < WidgetId::INTERCOM_PEER_BASE + kMaxIntercomRowHitSlots) ||
         wid == WidgetId::INTERCOM_SPEAK_BTN ||
         wid == WidgetId::HUB_INTERCOM_TAB_CALL ||
         wid == WidgetId::HUB_INTERCOM_TAB_BROADCAST ||
         wid == WidgetId::REMOTE_PRIMARY_PWR ||
         wid == WidgetId::REMOTE_MENU_BTN ||
         (wid >= WidgetId::AREA_CARD_TAP && wid < WidgetId::AREA_CARD_TAP + 9) ||
         (wid >= WidgetId::AREA_CARD_TOGGLE && wid < WidgetId::AREA_CARD_TOGGLE + 9) ||
         (wid >= WidgetId::AREA_PICKER_TILE_BASE && wid < WidgetId::AREA_PICKER_TILE_BASE + 12) ||
         (wid >= WidgetId::ENTRY_ACTION_BASE && wid < WidgetId::ENTRY_ACTION_BASE + 9) ||
         (wid >= WidgetId::TIMER_TAB_BASE && wid < WidgetId::TIMER_TAB_BASE + 9) ||
         (wid >= WidgetId::TIMER_PRESET_BASE && wid < WidgetId::TIMER_PRESET_BASE + 9) ||
         wid == WidgetId::TIMER_ADD_BTN ||
         wid == WidgetId::TIMER_DELETE_BTN ||
         (wid >= WidgetId::ALARM_CARD_BASE && wid < WidgetId::ALARM_CARD_BASE + 9) ||
         (wid >= WidgetId::ALARM_TOGGLE_BASE && wid < WidgetId::ALARM_TOGGLE_BASE + 9) ||
         wid == WidgetId::ALARM_ADD_BTN ||
         wid == WidgetId::ALARM_DELETE_BTN ||
         (wid >= WidgetId::REMOTE_SLOT_CARD && wid < WidgetId::REMOTE_SLOT_CARD + 9) ||
         (wid >= WidgetId::REMOTE_SEC_PWR && wid < WidgetId::REMOTE_SEC_PWR + 9) ||
         (wid >= WidgetId::LIST_SLOT_BASE && wid < WidgetId::LIST_SLOT_BASE + 9) ||
         (wid >= WidgetId::CAL_EVENT_BASE && wid < WidgetId::CAL_EVENT_BASE + 5) ||
         (wid >= WidgetId::CAL_PICKER_SLOT_BASE && wid < WidgetId::CAL_PICKER_SLOT_BASE + 5) ||
         (wid >= WidgetId::CAL_ADD_TITLE_BTN && wid <= WidgetId::CAL_ADD_REPEAT_BTN) ||
         (wid >= WidgetId::CAL_ADD_ALLDAY_BTN && wid <= WidgetId::CAL_ADD_END_BTN) ||
         (wid >= WidgetId::MUSIC_ROW_PLAY_BASE && wid < WidgetId::MUSIC_ROW_PLAY_BASE + kMaxListSlots) ||
         (wid >= WidgetId::HOME_ACT_OVERLAY_ACTION_BASE && wid < WidgetId::HOME_ACT_OVERLAY_ACTION_BASE + kMaxListSlots) ||
         (wid >= WidgetId::MUSIC_ACTION_PLAY_NOW && wid <= WidgetId::MUSIC_ACTION_PLAY_SHUFFLED) ||
         (wid >= WidgetId::MUSIC_SPK_CONTROL_BTN && wid <= WidgetId::MUSIC_SPK_GROUP_BTN) ||
         wid == WidgetId::MUSIC_QUEUE_CLEAR ||
         wid == WidgetId::MUSIC_SHUFFLE_BTN ||
         wid == WidgetId::MUSIC_REPEAT_BTN ||
         wid == WidgetId::LIGHT_COLOR_BTN ||
         wid == WidgetId::ALERT_DISMISS_BTN;
}

bool is_dense_grid_or_gutter_widget(uint16_t wid) noexcept {
  using namespace latter_ui;
  using namespace latter_core;
  return wid == WidgetId::CHEVRON_UP ||
         wid == WidgetId::CHEVRON_DOWN ||
         wid == WidgetId::MODE_BAR_LEFT ||
         wid == WidgetId::MODE_BAR_RIGHT ||
         wid == WidgetId::MUSIC_TAKEOVER_BACKDROP ||
         wid == WidgetId::REMOTE_VOL_BACKDROP ||
         wid == WidgetId::CAM_VIDEO_TAP ||
         wid == WidgetId::GAMES_PREV_BTN ||
         wid == WidgetId::GAMES_NEXT_BTN ||
         wid == WidgetId::GAMES_HERO_CARD ||
         (wid >= WidgetId::STEPPER_BASE && wid < WidgetId::STEPPER_BASE + 4) ||
         (wid >= WidgetId::COLOR_SWATCH_BASE && wid < WidgetId::COLOR_SWATCH_BASE + 10) ||
         wid == WidgetId::COLOR_WHEEL_RING ||
         (wid >= WidgetId::REMOTE_DPAD_UP && wid <= WidgetId::REMOTE_DPAD_OK) ||
         wid == WidgetId::HOME_WEATHER_HERO ||
         wid == WidgetId::HOME_TIME_READOUT ||
         wid == WidgetId::HOME_QUICK_BTN ||
         wid == WidgetId::HOME_DATE_HERO ||
         (wid >= WidgetId::HOME_ACT_ROW_0 && wid <= WidgetId::HOME_ACT_EXPAND) ||
         (wid >= WidgetId::CLIMATE_MODE_BASE && wid < WidgetId::CLIMATE_MODE_BASE + 6) ||
         (wid >= WidgetId::TOOLS_CARD_BASE && wid < WidgetId::TOOLS_CARD_BASE + 16) ||
         (wid >= WidgetId::PINNED_CARD_BASE && wid < WidgetId::PINNED_CARD_BASE + 16) ||
         (wid >= WidgetId::SYSTEM_CARD_BASE && wid < WidgetId::SYSTEM_CARD_BASE + 16) ||
         (wid >= WidgetId::AREA_PICKER_TILE_BASE && wid < WidgetId::AREA_PICKER_TILE_BASE + 12) ||
         (wid >= WidgetId::AREA_MORE_CAT_BASE && wid < WidgetId::AREA_MORE_CAT_BASE + 8) ||
         (wid >= WidgetId::HOME_HUB_MORE_CAT_BASE && wid < WidgetId::HOME_HUB_MORE_CAT_BASE + 8) ||
         (wid >= WidgetId::CAL_WEEK_DAY_BASE && wid < WidgetId::CAL_WEEK_DAY_BASE + 7) ||
         (wid >= WidgetId::CAL_MONTH_WEEK_BASE && wid < WidgetId::CAL_MONTH_WEEK_BASE + 6) ||
         (wid >= WidgetId::CAL_MONTH_CELL_BASE && wid < WidgetId::CAL_MONTH_CELL_BASE + 42) ||
         (wid >= WidgetId::MUSIC_LYRIC_LINE_BASE && wid < WidgetId::MUSIC_LYRIC_LINE_BASE + kMaxMusicLyricHitSlots);
}

int sibling_family_key(uint16_t wid) noexcept {
  using namespace latter_ui;
  using namespace latter_core;
  if (wid >= WidgetId::LIST_SLOT_BASE && wid < WidgetId::LIST_SLOT_BASE + kMaxListSlots) return 1;
  if (wid >= WidgetId::DOCK_SLOT_BASE && wid < WidgetId::DOCK_SLOT_BASE + kMaxDockSlots) return 2;
  if (wid >= WidgetId::MODE_BAR_SLOT_BASE && wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots) return 3;
  if (wid >= WidgetId::PIN_PAD_KEY_BASE && wid <= WidgetId::PIN_PAD_CANCEL) return 4;
  if (wid >= WidgetId::SYS_TOGGLE_ROW && wid < WidgetId::SYS_TOGGLE_ROW + kMaxListSlots) return 5;
  if (wid >= WidgetId::AREA_CARD_TAP && wid < WidgetId::AREA_CARD_TAP + 9) return 6;
  if (wid >= WidgetId::AREA_CARD_TOGGLE && wid < WidgetId::AREA_CARD_TOGGLE + 9) return 7;
  if (wid >= WidgetId::ALARM_MODE_BASE && wid < WidgetId::ALARM_MODE_BASE + 5) return 8;
  if (wid >= WidgetId::VACUUM_ACTION_BASE && wid < WidgetId::VACUUM_ACTION_BASE + 6) return 9;
  if (wid >= WidgetId::CLIMATE_MODE_BASE && wid < WidgetId::CLIMATE_MODE_BASE + 6) return 10;
  if (wid >= WidgetId::TOOLS_CARD_BASE && wid < WidgetId::TOOLS_CARD_BASE + 16) return 11;
  if (wid >= WidgetId::CALC_KEY_BASE && wid < WidgetId::CALC_KEY_BASE + 20) return 12;
  if (wid >= WidgetId::PINNED_CARD_BASE && wid < WidgetId::PINNED_CARD_BASE + 16) return 13;
  if (wid >= WidgetId::MUSIC_ACTION_PLAY_NOW && wid <= WidgetId::MUSIC_ACTION_PLAY_SHUFFLED) return 14;
  if (wid >= WidgetId::SYSTEM_CARD_BASE && wid < WidgetId::SYSTEM_CARD_BASE + 16) return 15;
  if (wid >= WidgetId::TIMER_TAB_BASE && wid < WidgetId::TIMER_TAB_BASE + 9) return 16;
  if (wid >= WidgetId::TIMER_PRESET_BASE && wid < WidgetId::TIMER_PRESET_BASE + 9) return 22;
  if (wid >= WidgetId::ALARM_CARD_BASE && wid < WidgetId::ALARM_CARD_BASE + 9) return 17;
  if (wid >= WidgetId::ALARM_TOGGLE_BASE && wid < WidgetId::ALARM_TOGGLE_BASE + 9) return 23;
  if (wid >= WidgetId::ENTRY_ACTION_BASE && wid < WidgetId::ENTRY_ACTION_BASE + 9) return 18;
  if (wid >= WidgetId::AREA_PICKER_TILE_BASE && wid < WidgetId::AREA_PICKER_TILE_BASE + 12) return 19;
  if (wid >= WidgetId::AREA_MORE_CAT_BASE && wid < WidgetId::AREA_MORE_CAT_BASE + 8) return 20;
  if (wid >= WidgetId::HOME_HUB_MORE_CAT_BASE && wid < WidgetId::HOME_HUB_MORE_CAT_BASE + 8) return 21;
  if (wid >= WidgetId::REMOTE_SLOT_CARD && wid < WidgetId::REMOTE_SLOT_CARD + 9) return 24;
  if (wid >= WidgetId::REMOTE_SEC_PWR && wid < WidgetId::REMOTE_SEC_PWR + 9) return 25;
  if (wid >= WidgetId::INTERCOM_ROW_BASE && wid < WidgetId::INTERCOM_ROW_BASE + kMaxIntercomRowHitSlots) return 26;
  if (wid >= WidgetId::INTERCOM_PEER_BASE && wid < WidgetId::INTERCOM_PEER_BASE + kMaxIntercomRowHitSlots) return 27;
  return 0;
}

bool is_full_bleed_or_gutter_bezel_exempt(uint16_t wid) noexcept {
  using namespace latter_ui;
  using namespace latter_core;
  return wid == WidgetId::MUSIC_TAKEOVER_BACKDROP ||
         wid == WidgetId::REMOTE_VOL_BACKDROP ||
         wid == WidgetId::CAM_VIDEO_TAP ||
         (wid >= WidgetId::CAM_GRID_TILE_BASE && wid < WidgetId::CAM_GRID_TILE_BASE + 4) ||
         wid == WidgetId::VA_CANCEL_BTN ||
         wid == WidgetId::NOTIF_EXPAND_BTN ||
         wid == WidgetId::DICE_ROLL_BTN ||
         wid == WidgetId::COIN_FLIP_BTN ||
         wid == WidgetId::SW_PRIMARY_BTN ||
         wid == WidgetId::CHEVRON_UP ||
         wid == WidgetId::CHEVRON_DOWN ||
         wid == WidgetId::MODE_BAR_LEFT ||
         wid == WidgetId::MODE_BAR_RIGHT ||
         wid == WidgetId::GAMES_PREV_BTN ||
         wid == WidgetId::GAMES_NEXT_BTN ||
         wid == WidgetId::GAMES_HERO_CARD ||
         wid == WidgetId::GAME_BOARD_TAP ||
         wid == WidgetId::BACK_BUTTON ||
         wid == WidgetId::PIN_PAD_CANCEL ||
         wid == WidgetId::COLOR_WHEEL_RING ||
         (wid >= WidgetId::REMOTE_DPAD_UP && wid <= WidgetId::REMOTE_DPAD_OK) ||
         wid == WidgetId::HOME_WEATHER_HERO ||
         wid == WidgetId::HOME_TIME_READOUT ||
         wid == WidgetId::HOME_DATE_HERO;
}

}  // namespace

void assert_rendered_frame_invariants(const HostSurfaceFixture &fix, const char *label) {
  using namespace latter_ui;
  using namespace latter_core;
  const auto &ht = frame_hits();
  if (ht.dropped_count != 0U || ht.count > FrameHitTable::kMaxRegions) {
    std::fprintf(stderr, "[HOST TEST FAIL] %s dropped=%u count=%u\n",
                 label, static_cast<unsigned>(ht.dropped_count), static_cast<unsigned>(ht.count));
    std::exit(1);
  }
  const int min_7mm = mm_to_px(kHitFloorPrimaryMm);
  const int min_5_5mm = mm_to_px(kHitFloorDenseRowMm);
  const auto &ly = layout();
  for (uint8_t i = 0; i < ht.count; ++i) {
    const auto &r = ht.regions[i];
    LATTER_CHECK(r.x0 >= 0 && r.y0 >= 0 && r.x1 < SCREEN_W && r.y1 < SCREEN_H);
    LATTER_CHECK(r.x0 <= r.x1 && r.y0 <= r.y1);

    // Bezel check across all 9 canonical geometries (round R=180/233 & rounded-rect R=0/76/116).
    if (r.widget_id == WidgetId::MODE_BAR_LEFT) {
      LATTER_CHECK(is_inside_bezel_for(r.x1, r.y0, SCREEN_W, SCREEN_H,
                                       LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, 1, LATTER_CORNER_R));
    } else if (r.widget_id == WidgetId::MODE_BAR_RIGHT) {
      LATTER_CHECK(is_inside_bezel_for(r.x0, r.y0, SCREEN_W, SCREEN_H,
                                       LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, 1, LATTER_CORNER_R));
    } else if (r.widget_id != WidgetId::MUSIC_TAKEOVER_BACKDROP &&
               r.widget_id != WidgetId::REMOTE_VOL_BACKDROP) {
      if (!is_inside_bezel_for(r.cx(), r.cy(), SCREEN_W, SCREEN_H,
                               LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, 1, LATTER_CORNER_R)) {
        std::fprintf(stderr, "[HOST TEST FAIL] %s widget %u center (%d,%d) clipped by bezel R=%d\n",
                     label, static_cast<unsigned>(r.widget_id), r.cx(), r.cy(), LATTER_CORNER_R);
        std::exit(1);
      }
      if (!is_full_bleed_or_gutter_bezel_exempt(r.widget_id)) {
        if ((r.flags & kHitCircle) != 0U) {
          // Circular button: check cardinal + 45-degree perimeter points (not circumscribed square corners).
          const int rad = std::max(1, r.radius() - 2);
          const int diag = (rad * 707) / 1000;
          const int pts[8][2] = {
              {r.cx() - rad, r.cy()}, {r.cx() + rad, r.cy()},
              {r.cx(), r.cy() - rad}, {r.cx(), r.cy() + rad},
              {r.cx() - diag, r.cy() - diag}, {r.cx() + diag, r.cy() - diag},
              {r.cx() - diag, r.cy() + diag}, {r.cx() + diag, r.cy() + diag},
          };
          for (const auto &pt : pts) {
            if (!is_inside_bezel_for(pt[0], pt[1], SCREEN_W, SCREEN_H,
                                     LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, 0, LATTER_CORNER_R)) {
              std::fprintf(stderr, "[HOST TEST FAIL] %s circle widget %u rim (%d,%d) clipped by bezel R=%d\n",
                           label, static_cast<unsigned>(r.widget_id), pt[0], pt[1], LATTER_CORNER_R);
              std::exit(1);
            }
          }
        } else {
          // Rectangular card/pill/button: check all 4 inset corners (accounting for rounded card radius).
          const int c_in = std::min(6, std::min(r.width(), r.height()) / 4);
          const int corners[4][2] = {
              {r.x0 + c_in, r.y0 + c_in},
              {r.x1 - c_in, r.y0 + c_in},
              {r.x0 + c_in, r.y1 - c_in},
              {r.x1 - c_in, r.y1 - c_in},
          };
          for (const auto &pt : corners) {
            if (!is_inside_bezel_for(pt[0], pt[1], SCREEN_W, SCREEN_H,
                                     LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, 0, LATTER_CORNER_R)) {
              std::fprintf(stderr, "[HOST TEST FAIL] %s rect widget %u corner (%d,%d) box=[%d,%d..%d,%d] clipped by bezel R=%d\n",
                           label, static_cast<unsigned>(r.widget_id), pt[0], pt[1],
                           static_cast<int>(r.x0), static_cast<int>(r.y0),
                           static_cast<int>(r.x1), static_cast<int>(r.y1), LATTER_CORNER_R);
              std::exit(1);
            }
          }
        }
      }
    }

    const int pw = r.width() + 2 * static_cast<int>(r.hit_pad);
    const int ph = r.height() + 2 * static_cast<int>(r.hit_pad);
    if (is_d019_slot5_row_widget(r.widget_id)) {
      // Tier-2 dense single-line rows (D-019 / D-087): >= 5.5 mm where panel height permits,
      // capped by slot5_h on ultra-compact panels (e.g. 360x360R / 410x502 @ 315 PPI).
      const int min_slot5_h = std::min(min_5_5mm, ly.slot5_h);
      if (pw < min_7mm || ph < min_slot5_h) {
        std::fprintf(stderr, "[HOST TEST FAIL] %s slot5 widget %u padded=%dx%d < %dx%d\n",
                     label, static_cast<unsigned>(r.widget_id), pw, ph, min_7mm, min_slot5_h);
        std::exit(1);
      }
    } else if (r.widget_id >= WidgetId::CALC_KEY_BASE && r.widget_id < WidgetId::CALC_KEY_BASE + 20) {
      // Tier-2 dense 5x4 keypad (D-087): strictly >= 5.5 mm padded hit target in both axes.
      if (pw < min_5_5mm || ph < min_5_5mm) {
        std::fprintf(stderr, "[HOST TEST FAIL] %s calc key %u padded=%dx%d < 5.5mm (%dpx)\n",
                     label, static_cast<unsigned>(r.widget_id), pw, ph, min_5_5mm);
        std::exit(1);
      }
    } else if ((r.widget_id >= WidgetId::TOOLS_CARD_BASE && r.widget_id < WidgetId::TOOLS_CARD_BASE + 16) ||
               (r.widget_id >= WidgetId::PINNED_CARD_BASE && r.widget_id < WidgetId::PINNED_CARD_BASE + 16) ||
               (r.widget_id >= WidgetId::SYSTEM_CARD_BASE && r.widget_id < WidgetId::SYSTEM_CARD_BASE + 16) ||
               (r.widget_id >= WidgetId::AREA_PICKER_TILE_BASE && r.widget_id < WidgetId::AREA_PICKER_TILE_BASE + 12) ||
               (r.widget_id >= WidgetId::AREA_MORE_CAT_BASE && r.widget_id < WidgetId::AREA_MORE_CAT_BASE + 8) ||
               (r.widget_id >= WidgetId::HOME_HUB_MORE_CAT_BASE && r.widget_id < WidgetId::HOME_HUB_MORE_CAT_BASE + 8)) {
      // Adaptive 2x2 / 2x3 / 3x3 / 4x2 / 4x3 variable-span tile-grid cards strictly >= 7.0 mm (D-086 / D-087).
      LATTER_CHECK(pw >= min_7mm && ph >= min_7mm);
    } else if (!is_dense_grid_or_gutter_widget(r.widget_id)) {
      if (pw < min_7mm || ph < min_7mm) {
        std::fprintf(stderr, "[HOST TEST FAIL] %s widget %u padded=%dx%d < 7.0mm (%dpx)\n",
                     label, static_cast<unsigned>(r.widget_id), pw, ph, min_7mm);
        std::exit(1);
      }
    }

    // Zero sibling-family AABB overlaps across docks, mode bars, lists, grids, keypads & Home Hub pills.
    const int fam_i = sibling_family_key(r.widget_id);
    if (fam_i != 0) {
      for (uint8_t j = static_cast<uint8_t>(i + 1U); j < ht.count; ++j) {
        const auto &b = ht.regions[j];
        if (sibling_family_key(b.widget_id) != fam_i) continue;
        const bool overlap = (r.x0 <= b.x1) && (b.x0 <= r.x1) && (r.y0 <= b.y1) && (b.y0 <= r.y1);
        if (overlap) {
          std::fprintf(stderr, "[HOST TEST FAIL] %s sibling overlap (%u vs %u)\n",
                       label, static_cast<unsigned>(r.widget_id), static_cast<unsigned>(b.widget_id));
          std::exit(1);
        }
      }
    }
  }

  size_t non_zero = 0;
  for (uint16_t px : fix.pixels) {
    if (px != 0U) ++non_zero;
  }
  if (non_zero == 0U) {
    std::fprintf(stderr, "[HOST TEST FAIL] %s rendered 0 lit pixels\n", label);
    std::exit(1);
  }
}

void render_page_full_and_check(HostSurfaceFixture &fix, int page_id, const char *label) {
  fix.render_page_full(page_id);
  assert_rendered_frame_invariants(fix, label);
}

void verify_scissor_band_isolation(HostSurfaceFixture &fix, int page_id, int y0, int y1) {
  using namespace latter_ui;
  using namespace latter_core;
  constexpr uint16_t kSentinel = 0x5A5AU;
  auto &rs = runtime_state();
  rs.nav.gui_page = page_id;
  fix.fill(kSentinel);

  const int sub = compute_active_subpage_id();
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(page_id, sub, 0U, false);
  mark_dirty_band(y0, y1);
  (void)dirty_band().begin_frame(page_id, sub, 0U, false);
  LATTER_CHECK(!dirty_band().is_full());
  const int by0 = dirty_band().band_y0();
  const int by1 = dirty_band().band_y1();
  set_clip_y_band(by0, by1);
  frame_hits().clear();

  render_active_page(fix.surf, fix.ctx);
  reset_clip_y_band();
  dirty_band() = DirtyBandTracker{};

  for (int y = 0; y < SCREEN_H; ++y) {
    if (y >= by0 && y <= by1) continue;
    const size_t row_off = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
    for (int x = 0; x < SCREEN_W; ++x) {
      if (fix.pixels[row_off + static_cast<size_t>(x)] != kSentinel) {
        std::fprintf(stderr, "[HOST TEST FAIL] Scissor leak on page %d at (%d,%d) outside [%d,%d]\n",
                     page_id, x, y, by0, by1);
        std::exit(1);
      }
    }
  }
}

namespace {

void test_all_14_pages_and_system_takeovers_rgb565_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  populate_rich_host_state(fix.ctx);
  auto &rs = runtime_state();

  // 0. PageId::CLOCK (all 8 unified clock faces across all geometries; D-090 lifted)
  for (const char *face : {"minimal_digital", "split_flap", "hybrid_ring", "chronograph",
                           "poster_stack", "nixie_tube", "word_clock", "live_weather"}) {
    fix.ctx.clock_face_style_opt = face;
    render_page_full_and_check(fix, PageId::CLOCK, face);
  }
  verify_scissor_band_isolation(fix, PageId::CLOCK, 110, 249);

  // 1. PageId::HOME (Main, Activity Overlay — Home Settings retired in D-096)
  for (int sub : {HomeSubpage::MAIN, HomeSubpage::ACTIVITY_OVERLAY}) {
    rs.nav.home_subpage = sub;
    render_page_full_and_check(fix, PageId::HOME, "PageId::HOME");
  }
  rs.nav.home_subpage = HomeSubpage::MAIN;
  verify_scissor_band_isolation(fix, PageId::HOME, 80, 219);

  // 2. PageId::MUSIC (Peer Tabs + Lyrics ambient/HUD + Speakers/Track/Library Drilldowns + Scrub, Action Sheet & Volume Popover)
  rs.music.hud_active = true;
  rs.music.hud_timer = fix.ctx.now_ms;
  rs.music.takeover = MusicTakeover::NONE;
  for (MusicView v : {MusicView::NOW_PLAYING, MusicView::LIBRARY, MusicView::TRACK,
                      MusicView::SPEAKERS, MusicView::LYRICS}) {
    rs.music.view = v;
    rs.music.drilldown = MusicDrilldown::NONE;
    render_page_full_and_check(fix, PageId::MUSIC, "PageId::MUSIC");
  }
  rs.music.takeover = MusicTakeover::VOLUME;
  rs.music.takeover_interacted_ms = fix.ctx.now_ms;
  for (MusicView v : {MusicView::NOW_PLAYING, MusicView::LIBRARY, MusicView::TRACK, MusicView::LYRICS}) {
    rs.music.view = v;
    rs.music.drilldown = MusicDrilldown::NONE;
    render_page_full_and_check(fix, PageId::MUSIC, "MusicTakeover::VOLUME");
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_VOL_UP_STEP) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_VOL_DOWN_STEP) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_VOL_MUTE_BTN) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_TAKEOVER_BACKDROP) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE) != nullptr);
  }
  {
    const uint16_t saved_caps = media_state().media_caps;
    const bool saved_local = media_state().is_local;
    const int saved_vol = rs.music.remote_vol_pct;
    const int saved_half = rs.music.remote_vol_half_pct;
    media_state().is_local = false;
    media_state().has_volume = true;
    media_state().media_caps = static_cast<uint16_t>(saved_caps | kMediaCapVolumeHalfStep);
    rs.music.remote_vol_pct = 62;
    rs.music.remote_vol_half_pct = 123;  // 61.5%
    rs.music.view = MusicView::NOW_PLAYING;
    rs.music.drilldown = MusicDrilldown::NONE;
    render_page_full_and_check(fix, PageId::MUSIC, "MusicTakeover::VOLUME half-step 61.5%");
    rs.music.remote_vol_half_pct = 122;  // 61.0%
    render_page_full_and_check(fix, PageId::MUSIC, "MusicTakeover::VOLUME half-step 61.0%");
    media_state().media_caps = static_cast<uint16_t>(saved_caps & ~kMediaCapVolumeMute);
    render_page_full_and_check(fix, PageId::MUSIC, "MusicTakeover::VOLUME no-mute");
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_VOL_MUTE_BTN) == nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_VOL_UP_STEP) != nullptr);
    media_state().media_caps = saved_caps;
    media_state().is_local = saved_local;
    rs.music.remote_vol_pct = saved_vol;
    rs.music.remote_vol_half_pct = saved_half;
  }
  rs.music.takeover = MusicTakeover::NONE;

  // D-121 grid layout parity: SPEAKERS & SELECT AREA match LIBRARY tile positions & dimensions on all geometries.
  {
    std::array<BrowseSlotItem, DeviceRuntimeState::kSlotsPerPage> saved_music_slots{};
    std::copy_n(rs.slots[static_cast<size_t>(latter_rpc::SlotChannel::MUSIC)],
                DeviceRuntimeState::kSlotsPerPage, saved_music_slots.begin());
    const int saved_music_pg = rs.slot_page_for(latter_rpc::SlotChannel::MUSIC);
    const int saved_music_tot = rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC);
    std::array<BrowseSlotItem, DeviceRuntimeState::kSlotsPerPage> saved_area_slots{};
    std::copy_n(rs.slots[static_cast<size_t>(latter_rpc::SlotChannel::AREA_LIST)],
                DeviceRuntimeState::kSlotsPerPage, saved_area_slots.begin());
    const int saved_area_pg = rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST);
    const int saved_area_tot = rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_LIST);
    const auto saved_area = rs.area;
    const auto saved_area_sub = rs.nav.area_subpage;

    const int per_pg = control_tile_grid_per_page();
    const int lib_total_pages = std::max(1, (8 + per_pg - 1) / per_pg);
    const int lib_page_cnt = std::min(per_pg, 8);
    rs.music.view = MusicView::LIBRARY;
    rs.music.drilldown = MusicDrilldown::NONE;
    rs.music.category_page = 1;
    render_page_full_and_check(fix, PageId::MUSIC, "LIBRARY grid parity");
    const HitRegion *lib0 = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::LIST_SLOT_BASE + 0));
    LATTER_CHECK(lib0 != nullptr);
    const HitRegion lib0_copy = *lib0;

    rs.slot_page_for(latter_rpc::SlotChannel::MUSIC) = 1;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC) = lib_total_pages;
    auto *mslots = rs.music_slots();
    for (int i = 0; i < static_cast<int>(DeviceRuntimeState::kSlotsPerPage); ++i) {
      mslots[i] = BrowseSlotItem{};
    }
    for (int i = 0; i < lib_page_cnt && i < static_cast<int>(DeviceRuntimeState::kSlotsPerPage); ++i) {
      mslots[i].id = "media_player.spk_" + std::to_string(i);
      mslots[i].name = "Speaker " + std::to_string(i + 1);
      mslots[i].type = "speaker";
      mslots[i].level = 45;
    }
    rs.music.view = MusicView::SPEAKERS;
    rs.music.drilldown = MusicDrilldown::NONE;
    render_page_full_and_check(fix, PageId::MUSIC, "SPEAKERS grid parity");
    const HitRegion *spk0 = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::LIST_SLOT_BASE + 0));
    LATTER_CHECK(spk0 != nullptr);
    LATTER_CHECK(spk0->x0 == lib0_copy.x0 && spk0->y0 == lib0_copy.y0 &&
                 spk0->x1 == lib0_copy.x1 && spk0->y1 == lib0_copy.y1);

    rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) = 1;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_LIST) = lib_total_pages;
    auto *aslots = rs.slots_for(latter_rpc::SlotChannel::AREA_LIST);
    for (int i = 0; i < static_cast<int>(DeviceRuntimeState::kListSlotsPerPage); ++i) {
      aslots[i] = BrowseSlotItem{};
    }
    for (int i = 0; i < lib_page_cnt && i < static_cast<int>(DeviceRuntimeState::kListSlotsPerPage); ++i) {
      aslots[i].id = "area_" + std::to_string(i);
      aslots[i].name = "Area " + std::to_string(i + 1);
      aslots[i].type = "area";
    }
    rs.nav.area_subpage = AreaSubpage::PICKER;
    rs.area.browse_mode = "areas";
    rs.area.active_area_id = "area_0";
    render_page_full_and_check(fix, PageId::AREA, "SELECT AREA grid parity");
    const HitRegion *area0 = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::AREA_PICKER_TILE_BASE + 0));
    LATTER_CHECK(area0 != nullptr);
    LATTER_CHECK(area0->x0 == lib0_copy.x0 && area0->y0 == lib0_copy.y0 &&
                 area0->x1 == lib0_copy.x1 && area0->y1 == lib0_copy.y1);

    std::copy_n(saved_music_slots.begin(), DeviceRuntimeState::kSlotsPerPage,
                rs.slots[static_cast<size_t>(latter_rpc::SlotChannel::MUSIC)]);
    rs.slot_page_for(latter_rpc::SlotChannel::MUSIC) = saved_music_pg;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC) = saved_music_tot;
    std::copy_n(saved_area_slots.begin(), DeviceRuntimeState::kSlotsPerPage,
                rs.slots[static_cast<size_t>(latter_rpc::SlotChannel::AREA_LIST)]);
    rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) = saved_area_pg;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_LIST) = saved_area_tot;
    rs.area = saved_area;
    rs.nav.area_subpage = saved_area_sub;
  }
  rs.music.view = MusicView::LYRICS;
  rs.music.drilldown = MusicDrilldown::NONE;
  rs.music.hud_active = false;
  render_page_full_and_check(fix, PageId::MUSIC, "PageId::MUSIC lyrics ambient");
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_LYRICS_HUD_BTN) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_PLAY_PAUSE) == nullptr);
  rs.music.hud_active = true;
  render_page_full_and_check(fix, PageId::MUSIC, "PageId::MUSIC lyrics hud");
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_LYRICS_HUD_BTN) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_PLAY_PAUSE) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_LYRIC_LINE_BASE) == nullptr);
  rs.music.view = MusicView::SPEAKERS;
  rs.music.drilldown = MusicDrilldown::SPEAKER_ACTIONS;
  rs.music.target_speaker_id = "media_player.office";
  render_page_full_and_check(fix, PageId::MUSIC, "PageId::MUSIC speaker actions");
  rs.music.view = MusicView::TRACK;
  for (MusicDrilldown dd : {MusicDrilldown::TRACK_QUEUE, MusicDrilldown::TRACK_ALBUM, MusicDrilldown::TRACK_INFO}) {
    rs.music.drilldown = dd;
    render_page_full_and_check(fix, PageId::MUSIC, "PageId::MUSIC track drilldown");
  }
  rs.music.view = MusicView::NOW_PLAYING;
  rs.music.drilldown = MusicDrilldown::NONE;
  rs.music.takeover = MusicTakeover::SCRUB;
  render_page_full_and_check(fix, PageId::MUSIC, "MusicTakeover::SCRUB");
  rs.music.takeover = MusicTakeover::ACTION_SHEET;
  render_page_full_and_check(fix, PageId::MUSIC, "MusicTakeover::ACTION_SHEET");
  rs.music.takeover = MusicTakeover::NONE;
  verify_scissor_band_isolation(fix, PageId::MUSIC, 100, 259);

  // 3. PageId::GAMES (Launcher + all 7 game IDs + graceful unsupported fallback + game_arena_drop)
  rs.nav.active_game = 0;
  render_page_full_and_check(fix, PageId::GAMES, "PageId::GAMES launcher");
  for (int gid : {1, 2, 3, 4, 5, 6, 7}) {
    rs.nav.active_game = gid;
    render_page_full_and_check(fix, PageId::GAMES, "PageId::GAMES active");
  }
  rs.nav.active_game = 0;
  game_arena_drop();
  verify_scissor_band_isolation(fix, PageId::GAMES, 120, 279);

  // 4. PageId::SYSTEM (Dashboard + 6 aligned categories + Update, Info, Confirm Restart, Color Wheel)
  for (int mode : {SystemMenuMode::DASHBOARD, SystemMenuMode::DISPLAY, SystemMenuMode::INTERFACE,
                   SystemMenuMode::AUDIO, SystemMenuMode::POWER, SystemMenuMode::PRESENCE,
                   SystemMenuMode::SYSTEM, SystemMenuMode::UPDATE, SystemMenuMode::SYSTEM_INFO,
                   SystemMenuMode::CONFIRM_RESTART, SystemMenuMode::COLOR_WHEEL}) {
    rs.nav.system_menu_mode = mode;
    render_page_full_and_check(fix, PageId::SYSTEM, "PageId::SYSTEM");
  }
  rs.nav.system_menu_mode = SystemMenuMode::DASHBOARD;
  verify_scissor_band_isolation(fix, PageId::SYSTEM, 120, 279);

  // 5. PageId::WEATHER (all 4 tabs + cache drop verification)
  for (int sub = 0; sub < 4; ++sub) {
    rs.nav.sky_weather_subpage = sub;
    render_page_full_and_check(fix, PageId::WEATHER, "PageId::WEATHER");
  }
  rs.nav.sky_weather_subpage = 0;
  verify_scissor_band_isolation(fix, PageId::WEATHER, 96, 239);
  weather_cloud_cache_drop();
  sky_base_cache_drop();

  // 6. PageId::AREA (Overview, Picker, Light Detail + D-112 horizontal pager & smart sparse centering)
  for (int sub : {AreaSubpage::OVERVIEW, AreaSubpage::PICKER, AreaSubpage::LIGHT_DETAIL}) {
    rs.nav.area_subpage = sub;
    render_page_full_and_check(fix, PageId::AREA, "PageId::AREA");
  }
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  {
    const auto saved_pg = rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES);
    const auto saved_tot = rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES);
    BrowseSlotItem saved_slots[DeviceRuntimeState::kCardSlotsPerPage]{};
    for (size_t i = 0; i < DeviceRuntimeState::kCardSlotsPerPage; ++i) {
      saved_slots[i] = rs.area_entity_slots()[i];
    }

    // (a) Multi-page Area Page 1: header CHEVRON_RIGHT present, legacy CHEVRON_UP/DOWN absent
    rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 2;
    render_page_full_and_check(fix, PageId::AREA, "PageId::AREA multi-page P1");
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_RIGHT) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_UP) == nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_DOWN) == nullptr);

    // (b) Multi-page Area Page 2 with 1 scene card: stays top-left anchored (not horizontally centered)
    for (size_t i = 0; i < DeviceRuntimeState::kCardSlotsPerPage; ++i) {
      rs.area_entity_slots()[i] = BrowseSlotItem{};
    }
    rs.area_entity_slots()[0].name = "Movie Night";
    rs.area_entity_slots()[0].id = "scene.movie_night";
    rs.area_entity_slots()[0].type = "scene";
    rs.area_entity_slots()[0].active = true;
    rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 2;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 2;
    render_page_full_and_check(fix, PageId::AREA, "PageId::AREA multi-page P2 sparse");
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_LEFT) != nullptr);
    const int area_cols = area_card_grid_cols_for(
        SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_CORNER_R,
        LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
    const HitRegion *p2_card0 = frame_hits().find_by_id(WidgetId::AREA_CARD_TOGGLE);
    LATTER_CHECK(p2_card0 != nullptr);
    if (area_cols >= 2) {
      LATTER_CHECK(p2_card0->cx() < (SCREEN_W / 2));
    }

    // (c) Single-page sparse Area with 1 scene card: horizontally centered around cx
    rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
    render_page_full_and_check(fix, PageId::AREA, "PageId::AREA single-page sparse");
    const HitRegion *p1_card0 = frame_hits().find_by_id(WidgetId::AREA_CARD_TOGGLE);
    LATTER_CHECK(p1_card0 != nullptr);
    LATTER_CHECK(std::abs(p1_card0->cx() - (SCREEN_W / 2)) <= 2);

    // (d) D-113: Switch tile exposes disjoint 2-zone AREA_CARD_TOGGLE + AREA_CARD_TAP, and
    //     Switch Detail view renders full multi-line name + Power Hub Orb cleanly across all 9 geometries.
    rs.area_entity_slots()[0].name = "Smart Plug - Left Side Media Cabinet Outlet";
    rs.area_entity_slots()[0].id = "switch.media_cabinet_left";
    rs.area_entity_slots()[0].type = "switch";
    rs.area_entity_slots()[0].active = true;
    rs.area_entity_slots()[0].level = -1;
    rs.area_entity_slots()[0].caps = 0U;
    render_page_full_and_check(fix, PageId::AREA, "PageId::AREA switch 2-zone");
    const HitRegion *sw_tog = frame_hits().find_by_id(WidgetId::AREA_CARD_TOGGLE);
    const HitRegion *sw_tap = frame_hits().find_by_id(WidgetId::AREA_CARD_TAP);
    LATTER_CHECK(sw_tog != nullptr && sw_tap != nullptr);
    LATTER_CHECK(sw_tog->x1 < sw_tap->x0 || sw_tog->y1 < sw_tap->y0);

    const auto saved_area = rs.area;
    rs.nav.area_subpage = AreaSubpage::LIGHT_DETAIL;
    rs.area.light_insp_domain = "switch";
    rs.area.light_insp_entity_id = "switch.media_cabinet_left";
    rs.area.light_insp_name = "Smart Plug - Left Side Media Cabinet Outlet";
    rs.area.light_insp_active = true;
    rs.area.light_insp_bri_pct = -1;
    rs.area.light_insp_caps = 0U;
    render_page_full_and_check(fix, PageId::AREA, "PageId::AREA switch detail");
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::LIGHT_POWER_BTN) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::BACK_BUTTON) != nullptr);

    // (e) D-113: Tier-3 Light Inspector (Color & White tabs) passes all 9-geom invariants with
    //     [ Color | White ] anchored cleanly at the bottom below LIGHT_BRI_SLIDER and above < Back.
    rs.area.light_insp_domain = "light";
    rs.area.light_insp_entity_id = "light.lr_lamp_1";
    rs.area.light_insp_name = "Lamp 1";
    rs.area.light_insp_active = true;
    rs.area.light_insp_bri_pct = 70;
    rs.area.light_insp_kelvin = 2700;
    rs.area.light_insp_caps = kLightCapBrightness | kLightCapColorTemp | kLightCapColor | kLightCapModeColor;
    for (int lmode : {0, 1}) {
      rs.area.light_insp_mode = lmode;
      render_page_full_and_check(fix, PageId::AREA,
                                 (lmode == 0) ? "PageId::AREA light detail Color"
                                              : "PageId::AREA light detail White");
      if (layout().size_class != SizeClass::Expanded) {
        const HitRegion *seg_hit = frame_hits().find_by_id(WidgetId::LIGHT_COLOR_BTN);
        const HitRegion *bri_hit = frame_hits().find_by_id(WidgetId::LIGHT_BRI_SLIDER);
        const HitRegion *back_hit = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
        LATTER_CHECK(seg_hit != nullptr && bri_hit != nullptr && back_hit != nullptr);
        LATTER_CHECK(seg_hit->cy() > bri_hit->cy());
        LATTER_CHECK(seg_hit->y1 < back_hit->y0);
      }
    }

    rs.area = saved_area;
    rs.nav.area_subpage = AreaSubpage::OVERVIEW;
    rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = saved_pg;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES) = saved_tot;
    for (size_t i = 0; i < DeviceRuntimeState::kCardSlotsPerPage; ++i) {
      rs.area_entity_slots()[i] = saved_slots[i];
    }
  }
  verify_scissor_band_isolation(fix, PageId::AREA, 110, 269);

  // 7. PageId::REMOTE (DPAD, DEVICES, VOLUME across all 9 geometries & vol_caps modes)
  for (int sub : {RemoteSubpage::DPAD, RemoteSubpage::DEVICES, RemoteSubpage::VOLUME}) {
    rs.nav.remote_subpage = sub;
    render_page_full_and_check(fix, PageId::REMOTE, "PageId::REMOTE");
  }
  {
    rs.nav.remote_subpage = RemoteSubpage::DPAD;
    const auto dp = compute_remote_dpad_geom(current_display_spec());
    LATTER_CHECK(dp.show_header);
    const int diag = (dp.r_out * 707) / 1000;
    const int ring_pts[8][2] = {
        {dp.cx - dp.r_out, dp.cy}, {dp.cx + dp.r_out, dp.cy},
        {dp.cx, dp.cy - dp.r_out}, {dp.cx, dp.cy + dp.r_out},
        {dp.cx - diag, dp.cy - diag}, {dp.cx + diag, dp.cy - diag},
        {dp.cx - diag, dp.cy + diag}, {dp.cx + diag, dp.cy + diag},
    };
    for (const auto &pt : ring_pts) {
      LATTER_CHECK(is_inside_bezel_for(pt[0], pt[1], SCREEN_W, SCREEN_H,
                                       LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, 0, LATTER_CORNER_R));
    }
    touch_gesture() = TouchGestureState{};
    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    reset_clip_y_band();
    render_active_page(fix.surf, fix.ctx);
    const std::vector<uint16_t> idle_fb = fix.pixels;

    touch_gesture() = TouchGestureState{};
    touch_gesture().active = true;
    touch_gesture().start_page = PageId::REMOTE;
    touch_gesture().start_context = compute_touch_context(rs);
    touch_gesture().pressed_wid = WidgetId::REMOTE_DPAD_UP;
    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    reset_clip_y_band();
    render_active_page(fix.surf, fix.ctx);
    bool pressed_delta = false;
    for (size_t i = 0; i < fix.pixels.size(); ++i) {
      if (fix.pixels[i] != idle_fb[i]) {
        pressed_delta = true;
        break;
      }
    }
    LATTER_CHECK(pressed_delta);
    touch_gesture() = TouchGestureState{};

    if (dp.show_header) {
      const HitRegion *pill = frame_hits().find_by_id(WidgetId::REMOTE_SLOT_PILL);
      LATTER_CHECK(pill != nullptr);
      const int dpad_outer_bot = dp.cy + dp.r_out + dp.outer_pad;
      // Raw switcher pill stays strictly between D-pad outer rim and mode-bar icons;
      // touch_dispatch_system_tools.cpp:363 arbitrates Pass-2 hit_pad overlap in favor of D-pad.
      LATTER_CHECK(static_cast<int>(pill->y0) > dpad_outer_bot);
      LATTER_CHECK(pill->y1 < layout().app_dock_y - layout().dock_r);
      for (int py = static_cast<int>(pill->y0); py <= static_cast<int>(pill->y1); ++py) {
        for (int px = static_cast<int>(pill->x0); px <= static_cast<int>(pill->x1); ++px) {
          LATTER_CHECK(resolve_remote_dpad_widget(px, py, dp) == WidgetId::NONE);
        }
      }
    }
  }
  {
    // DEVICES regression across configured_count = 1, 3, 5, 8, 15 (all pages, incl. >10 slots):
    // zero raw AABB overlap among all regions and zero Pass-2 hit_pad overlap
    // between row/power regions and CHEVRON_UP/CHEVRON_DOWN/MODE_BAR_*.
    auto &rem_cfg = remote_state();
    const RemoteState orig_rem = rem_cfg;
    const auto orig_slots = rs.remote.slots;
    const int orig_slot = rs.remote.active_slot;
    const int orig_cpage = rs.remote.control_page;

    auto is_dev_row_or_pwr = [](uint16_t wid) -> bool {
      return wid == WidgetId::REMOTE_PRIMARY_PWR ||
             wid == WidgetId::REMOTE_MENU_BTN ||
             (wid >= WidgetId::REMOTE_SLOT_CARD && wid < WidgetId::REMOTE_SLOT_CARD + 9) ||
             (wid >= WidgetId::REMOTE_SEC_PWR && wid < WidgetId::REMOTE_SEC_PWR + 9);
    };
    auto is_chev_or_mode = [](uint16_t wid) -> bool {
      return wid == WidgetId::CHEVRON_LEFT ||
             wid == WidgetId::CHEVRON_RIGHT ||
             wid == WidgetId::MODE_BAR_LEFT ||
             wid == WidgetId::MODE_BAR_RIGHT ||
             (wid >= WidgetId::MODE_BAR_SLOT_BASE && wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots);
    };

    rs.nav.remote_subpage = RemoteSubpage::DEVICES;
    const int per_pg = remote_devices_grid_per_page();
    for (int cnt : {1, 3, 5, 8, 15}) {
      rem_cfg.configured_count = cnt;
      rem_cfg.catalog_slots.clear();
      rs.remote.slots.clear();
      rs.remote.slots.reserve(static_cast<size_t>(cnt));
      for (int i = 0; i < cnt; ++i) {
        RemoteSlotItem item{};
        item.entity_id = "media_player.tv_" + std::to_string(i + 1);
        item.name = "TV " + std::to_string(i + 1);
        item.is_on = ((i % 2) == 0);
        rem_cfg.catalog_slots.push_back(item);
        rs.remote.slots.push_back(std::move(item));
      }
      rs.remote.active_slot = 0;
      const int other_cnt = std::max(0, cnt - 1);
      const int total_pages = std::max(1, (other_cnt + per_pg - 1) / per_pg);
      for (int pg = 0; pg < total_pages; ++pg) {
        rs.remote.control_page = pg;
        render_page_full_and_check(fix, PageId::REMOTE, "PageId::REMOTE DEVICES 9-geom");
        const auto &ht = frame_hits();
        if (cnt == 1) {
          LATTER_CHECK(ht.find_by_id(WidgetId::REMOTE_PRIMARY_PWR) != nullptr);
          LATTER_CHECK(ht.find_by_id(WidgetId::REMOTE_MENU_BTN) != nullptr);
          LATTER_CHECK(ht.find_by_id(WidgetId::REMOTE_SLOT_CARD) == nullptr);
        }
        for (uint8_t i = 0; i < ht.count; ++i) {
          const auto &a = ht.regions[i];
          for (uint8_t j = static_cast<uint8_t>(i + 1U); j < ht.count; ++j) {
            const auto &b = ht.regions[j];
            const bool xo = (a.x0 <= b.x1) && (b.x0 <= a.x1);
            const bool yo = (a.y0 <= b.y1) && (b.y0 <= a.y1);
            LATTER_CHECK(!(xo && yo));
            const bool dev_vs_chrome =
                (is_dev_row_or_pwr(a.widget_id) && is_chev_or_mode(b.widget_id)) ||
                (is_dev_row_or_pwr(b.widget_id) && is_chev_or_mode(a.widget_id));
            const bool chev_vs_mode =
                ((a.widget_id == WidgetId::CHEVRON_UP || a.widget_id == WidgetId::CHEVRON_DOWN) &&
                 is_chev_or_mode(b.widget_id) &&
                 b.widget_id != WidgetId::CHEVRON_UP && b.widget_id != WidgetId::CHEVRON_DOWN) ||
                ((b.widget_id == WidgetId::CHEVRON_UP || b.widget_id == WidgetId::CHEVRON_DOWN) &&
                 is_chev_or_mode(a.widget_id) &&
                 a.widget_id != WidgetId::CHEVRON_UP && a.widget_id != WidgetId::CHEVRON_DOWN);
            if (dev_vs_chrome || chev_vs_mode) {
              const int ap = static_cast<int>(a.hit_pad);
              const int bp = static_cast<int>(b.hit_pad);
              const bool pxo = (a.x0 - ap <= b.x1 + bp) && (b.x0 - bp <= a.x1 + ap);
              const bool pyo = (a.y0 - ap <= b.y1 + bp) && (b.y0 - bp <= a.y1 + ap);
              LATTER_CHECK(!(pxo && pyo));
            }
          }
        }
      }
    }

    rem_cfg = orig_rem;
    rs.remote.slots = orig_slots;
    rs.remote.active_slot = orig_slot;
    rs.remote.control_page = orig_cpage;
  }
  {
    auto &rem_mut = rs.remote;
    const uint16_t orig_caps = rem_mut.vol_caps;
    rs.nav.remote_subpage = RemoteSubpage::VOLUME;
    for (uint16_t caps : {static_cast<uint16_t>(kRemVolSet | kRemVolStep | kRemVolMute),
                          static_cast<uint16_t>(kRemVolStep | kRemVolMute),
                          static_cast<uint16_t>(kRemVolMute),
                          static_cast<uint16_t>(0U)}) {
      rem_mut.vol_caps = caps;
      render_page_full_and_check(fix, PageId::REMOTE, "PageId::REMOTE volume caps");
      const bool has_step = ((caps & (kRemVolSet | kRemVolStep)) != 0U);
      const bool has_mute = ((caps & kRemVolMute) != 0U);
      const bool pop_open = has_step || has_mute;
      LATTER_CHECK((frame_hits().find_by_id(WidgetId::REMOTE_VOL_MUTE) != nullptr) == has_mute);
      LATTER_CHECK((frame_hits().find_by_id(WidgetId::REMOTE_VOL_UP) != nullptr) == has_step);
      LATTER_CHECK((frame_hits().find_by_id(WidgetId::REMOTE_VOL_DOWN) != nullptr) == has_step);
      LATTER_CHECK((frame_hits().find_by_id(WidgetId::REMOTE_VOL_BACKDROP) != nullptr) == pop_open);
      LATTER_CHECK((frame_hits().find_by_id(WidgetId::REMOTE_DPAD_OK) != nullptr) == !pop_open);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE) != nullptr);
    }
    rem_mut.vol_caps = orig_caps;
  }
  rs.nav.remote_subpage = RemoteSubpage::DPAD;
  verify_scissor_band_isolation(fix, PageId::REMOTE, 110, 269);

  // 8. PageId::TOOLS (Launcher + Stopwatch, Level, Flashlight, Calculator, Dice, Coin Flip)
  for (int sub : {0, ToolsSubpage::STOPWATCH, ToolsSubpage::LEVEL, ToolsSubpage::FLASHLIGHT,
                  ToolsSubpage::CALCULATOR, ToolsSubpage::DICE, ToolsSubpage::COIN_FLIP}) {
    rs.nav.tools_subpage = sub;
    render_page_full_and_check(fix, PageId::TOOLS, "PageId::TOOLS");
  }
  rs.nav.tools_subpage = 0;
  verify_scissor_band_isolation(fix, PageId::TOOLS, 110, 269);

  // 9. PageId::HOME_HUB (Alarm, Broadcast, Thermostat, Entry, Vacuum)
  for (int tab = 0; tab < kMaxHomeHubTabs; ++tab) {
    home_hub_tab() = tab;
    render_page_full_and_check(fix, PageId::HOME_HUB, "PageId::HOME_HUB");
  }
  home_hub_tab() = HomeHubTab::ALARM;
  verify_scissor_band_isolation(fix, PageId::HOME_HUB, 110, 269);

  // 10. PageId::TIME (World Clock, Timers, Alarms, Stopwatch)
  for (int sub = 0; sub < 4; ++sub) {
    rs.nav.time_subpage = sub;
    render_page_full_and_check(fix, PageId::TIME, "PageId::TIME");
  }
  rs.nav.time_subpage = 0;
  verify_scissor_band_isolation(fix, PageId::TIME, 110, 269);

  // 11. PageId::PINNED
  render_page_full_and_check(fix, PageId::PINNED, "PageId::PINNED");
  verify_scissor_band_isolation(fix, PageId::PINNED, 110, 269);

  // 12. PageId::CALENDAR (Overview, Day, Week, Month, Detail, Add Step 1 & 2, D-100 floating + FAB)
  {
    const auto &ly_cal = layout();
    const std::string saved_cal_meta = calendar_state().calendars_meta;
    // Populate 9 events on today + upcoming days to exercise multi-page chevrons & Wide Week "+N more".
    std::string bulk_ev;
    {
      JsonWriter jw(bulk_ev);
      jw.begin_array();
      for (int i = 0; i < 9; ++i) {
        jw.begin_object();
        jw.kv_str("s", "2026-11-21");
        jw.kv_str("e", "2026-11-21");
        jw.kv_int("sm", 540 + i * 30);
        jw.kv_int("em", 570 + i * 30);
        jw.kv_int("ad", 0);
        jw.kv_int("ci", 0);
        jw.kv_str("u", "u" + std::to_string(i));
        jw.kv_str("r", "");
        jw.kv_str("t", "Standup " + std::to_string(i + 1));
        jw.kv_str("l", "Main");
        jw.kv_str("d", "Notes");
        jw.end_object();
      }
      jw.end_array();
    }
    reset_calendar_window_store();
    LATTER_CHECK(apply_calendar_view_action(2, 1, 0, 1, "2026-11-01", "2026-12-31", bulk_ev));

    for (int sub : {CalendarSubpage::OVERVIEW, CalendarSubpage::DAY,
                    CalendarSubpage::WEEK, CalendarSubpage::MONTH}) {
      rs.cal.subpage = sub;
      rs.cal.selected_ymd = 20261121;
      rs.cal.overview_page = 0;
      rs.cal.day_page = 0;
      rs.cal.week_page = 0;
      rs.cal.drilldown = CalDrilldown::NONE;
      render_page_full_and_check(fix, PageId::CALENDAR, "PageId::CALENDAR");

      const auto &ht = frame_hits();
      const HitRegion *prev_r = nullptr;
      const HitRegion *next_r = nullptr;
      const HitRegion *fab_r = nullptr;
      for (uint8_t hi = 0; hi < ht.count; ++hi) {
        const auto &r = ht.regions[hi];
        if (r.widget_id == WidgetId::CAL_NAV_PREV) prev_r = &r;
        else if (r.widget_id == WidgetId::CAL_NAV_NEXT) next_r = &r;
        else if (r.widget_id == WidgetId::CAL_ADD_BTN) fab_r = &r;
      }
      LATTER_CHECK(prev_r != nullptr && next_r != nullptr && fab_r != nullptr);
      // Symmetric subheader arrows around screen center.
      LATTER_CHECK(std::abs(((prev_r->cx() + next_r->cx()) / 2) - (SCREEN_W / 2)) <= 1);
      // Floating "+" FAB always sits bottom-right strictly above the mode bar across all 4 tabs & 9 geometries (D-100 / D-140).
      const CalendarAddFabGeom exp_fab = compute_calendar_add_fab_geom(
          SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0,
          LATTER_PANEL_PPI, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY);
      LATTER_CHECK(fab_r->cx() == exp_fab.cx);
      LATTER_CHECK(fab_r->cy() == exp_fab.cy);
      LATTER_CHECK(fab_r->cx() > (SCREEN_W / 2));
      LATTER_CHECK(fab_r->cy() > ly_cal.cal_sub_y());
      LATTER_CHECK((fab_r->y1 + static_cast<int>(fab_r->hit_pad)) < ly_cal.mode_bar_zone_top());
      // Zero padded AABB overlap between FAB and CHEVRON_DOWN / underlying list/week/month hits.
      const int fx0 = fab_r->x0 - static_cast<int>(fab_r->hit_pad);
      const int fx1 = fab_r->x1 + static_cast<int>(fab_r->hit_pad);
      const int fy0 = fab_r->y0 - static_cast<int>(fab_r->hit_pad);
      const int fy1 = fab_r->y1 + static_cast<int>(fab_r->hit_pad);
      for (uint8_t hi = 0; hi < ht.count; ++hi) {
        const auto &r = ht.regions[hi];
        if (r.widget_id == WidgetId::CAL_ADD_BTN) continue;
        const bool check_ov =
            (r.widget_id == WidgetId::CHEVRON_DOWN) ||
            (r.widget_id >= WidgetId::CAL_EVENT_BASE && r.widget_id < WidgetId::CAL_EVENT_BASE + 5) ||
            (r.widget_id >= WidgetId::CAL_WEEK_DAY_BASE && r.widget_id < WidgetId::CAL_WEEK_DAY_BASE + 7) ||
            (r.widget_id >= WidgetId::CAL_MONTH_WEEK_BASE && r.widget_id < WidgetId::CAL_MONTH_WEEK_BASE + 6) ||
            (r.widget_id >= WidgetId::CAL_MONTH_CELL_BASE && r.widget_id < WidgetId::CAL_MONTH_CELL_BASE + 42);
        if (!check_ov) continue;
        const int rx0 = r.x0 - static_cast<int>(r.hit_pad);
        const int rx1 = r.x1 + static_cast<int>(r.hit_pad);
        const int ry0 = r.y0 - static_cast<int>(r.hit_pad);
        const int ry1 = r.y1 + static_cast<int>(r.hit_pad);
        const bool ov = (rx0 <= fx1) && (fx0 <= rx1) && (ry0 <= fy1) && (fy0 <= ry1);
        LATTER_CHECK(!ov);
      }
    }

    // Read-only calendars hide CAL_ADD_BTN completely.
    calendar_state().calendars_meta = "calendar.holidays|Holidays|3|0|0";
    rs.cal.subpage = CalendarSubpage::OVERVIEW;
    rs.cal.drilldown = CalDrilldown::NONE;
    render_page_full_and_check(fix, PageId::CALENDAR, "PageId::CALENDAR_READONLY");
    for (uint8_t hi = 0; hi < frame_hits().count; ++hi) {
      LATTER_CHECK(frame_hits().regions[hi].widget_id != WidgetId::CAL_ADD_BTN);
    }
    calendar_state().calendars_meta = saved_cal_meta;
  }
  rs.cal.selected_ymd = 20261121;
  rs.cal.selected_event_idx = 0;
  rs.cal.drilldown = CalDrilldown::DETAIL;
  render_page_full_and_check(fix, PageId::CALENDAR, "CalDrilldown::DETAIL");
  rs.cal.drilldown = CalDrilldown::ADD_STEP1;
  render_page_full_and_check(fix, PageId::CALENDAR, "CalDrilldown::ADD_STEP1");
  rs.cal.drilldown = CalDrilldown::ADD_STEP2;
  render_page_full_and_check(fix, PageId::CALENDAR, "CalDrilldown::ADD_STEP2");
  rs.cal.drilldown = CalDrilldown::NONE;
  verify_scissor_band_isolation(fix, PageId::CALENDAR, 110, 269);

  // 13. PageId::CAMERAS (Single, Grid, Carousel, Pinned, Paused hidden-HUD Carousel, and 1-camera Single)
  const uint16_t cam_px[16] = {
      0xF800U, 0xF800U, 0x07E0U, 0x07E0U,
      0xF800U, 0xF800U, 0x07E0U, 0x07E0U,
      0x001FU, 0x001FU, 0xFFFFU, 0xFFFFU,
      0x001FU, 0x001FU, 0xFFFFU, 0xFFFFU,
  };
  video_client().reset_for_test();
  video_client().start("http://ha.local/api/latter/camera_stream/dev?sig=test", 384U, 224U);
  video_client().inject_host_frame_for_test(cam_px, 4, 4);
  const auto saved_cams_records = cameras_state().records;
  cameras_state().records = {
      CameraRecord{"camera.front", "Front Door", "entry", 63U, "lock.front_door"},
      CameraRecord{"camera.nursery", "Nursery", "bedroom", 73U, ""},
  };
  rs.cameras.hud_active = true;
  for (int tab : {CamerasTab::SINGLE, CamerasTab::GRID, CamerasTab::CAROUSEL, CamerasTab::PINNED}) {
    rs.cameras.tab = tab;
    render_page_full_and_check(fix, PageId::CAMERAS, "PageId::CAMERAS");
  }
  // Multi-page 2x2 Grid (>4 cameras) floating compact [‹ 1/2 ›] pager + zero-overlap D-019 tile targets (D-115)
  cameras_state().records = {
      CameraRecord{"camera.front", "Front Door", "entry", 63U, "lock.front_door"},
      CameraRecord{"camera.nursery", "Nursery", "bedroom", 73U, ""},
      CameraRecord{"camera.driveway", "Driveway", "exterior", 8U, ""},
      CameraRecord{"camera.patio", "Patio", "backyard", 8U, ""},
      CameraRecord{"camera.garage", "Garage", "garage", 8U, ""},
      CameraRecord{"camera.side", "Side Yard", "exterior", 8U, ""},
  };
  rs.cameras.tab = CamerasTab::GRID;
  rs.cameras.grid_page = 0;
  render_page_full_and_check(fix, PageId::CAMERAS, "PageId::CAMERAS::GridMultiPage");
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::CAM_GRID_PREV_BTN) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::CAM_GRID_NEXT_BTN) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::CAM_GRID_TILE_BASE + 0) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::CAM_GRID_TILE_BASE + 3) != nullptr);
  cameras_state().records = {
      CameraRecord{"camera.front", "Front Door", "entry", 63U, "lock.front_door"},
      CameraRecord{"camera.nursery", "Nursery", "bedroom", 73U, ""},
  };
  // Paused Carousel with hidden HUD (no live dot, "• Paused" caption, dwell track hidden)
  rs.cameras.tab = CamerasTab::CAROUSEL;
  rs.cameras.carousel_paused = true;
  rs.cameras.hud_active = false;
  render_page_full_and_check(fix, PageId::CAMERAS, "PageId::CAMERAS::CarouselPausedHidden");
  rs.cameras.carousel_paused = false;
  rs.cameras.hud_active = true;

  // 1-camera setup hides mode bar completely and positions action pills cleanly
  cameras_state().records = {CameraRecord{"camera.front", "Front Door", "entry", 63U, "lock.front_door"}};
  rs.cameras.tab = CamerasTab::SINGLE;
  render_page_full_and_check(fix, PageId::CAMERAS, "PageId::CAMERAS::SingleCamOnly");
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE) == nullptr);
  cameras_state().records = saved_cams_records;
  video_client().stop();
  verify_scissor_band_isolation(fix, PageId::CAMERAS, 110, 269);

  // 14. All System Takeovers (OTA, Hibernating, Alert Ringing, VA x5, PIN Pad, Notification, Shortcut Confirm, Quick Actions, Screensavers x6)
  auto run_takeover = [&](const char *t_label, auto configure_fn) {
    fix.fill(0U);
    reset_clip_y_band();
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::HOME, 0, 1U, true);
    frame_hits().clear();
    SystemTakeoverState st = SystemTakeoverState::from_context(fix.ctx);
    configure_fn(st);
    LATTER_CHECK(render_system_takeovers(fix.surf, fix.ctx, st));
    assert_rendered_frame_invariants(fix, t_label);
  };

  run_takeover("Takeover::OTA", [](SystemTakeoverState &st) {
    st.ota_in_progress = true;
    st.ota_progress_pct = 42;
  });
  run_takeover("Takeover::Hibernating", [](SystemTakeoverState &st) {
    st.is_hibernating = true;
    st.hibernate_countdown_val = 3;
  });
  run_takeover("Takeover::AlertRinging", [](SystemTakeoverState &st) {
    st.timer_ringing = true;
    st.va_timer_name = "Pasta";
  });
  {
    const auto &jazzy_pack = latter_test::synthetic_jazzy_lpk2_pack();
    runtime_state().voice.dynamic_lpk2_data = jazzy_pack.data();
    runtime_state().voice.dynamic_lpk2_len = static_cast<uint32_t>(jazzy_pack.size());
    for (const char *va_style : {"nebula", "solaris", "reticle",
                                 "filament", "mirage", "ridge", "bloom", "rim_aura", "jazzy"}) {
      run_takeover(va_style, [&](SystemTakeoverState &st) {
        st.va_active = true;
        st.va_vad_active = true;
        st.va_status_text = "Listening...";
        st.va_visual_profile_opt = va_style;
      });
    }
    runtime_state().voice.dynamic_lpk2_data = nullptr;
    runtime_state().voice.dynamic_lpk2_len = 0U;
  }
  ui::pin_pad_open(ui::PinPadTargetKind::ALARM_ACTION, "Enter Security PIN", fix.ctx.now_ms);
  run_takeover("Takeover::PinPad", [](SystemTakeoverState &) {});
  ui::pin_pad_scrub();

  run_takeover("Takeover::Notification", [](SystemTakeoverState &st) {
    st.notif_active = true;
    st.notif_title = "Front Door";
    st.notif_message = "Motion detected";
    st.notif_priority = "critical";
  });
  run_takeover("Takeover::NotificationQueued", [](SystemTakeoverState &st) {
    st.notif_active = true;
    st.notif_title = "Front Door";
    st.notif_message = "Motion detected";
    st.notif_priority = "critical";
    st.notif_queue_total = 3;
  });

  shortcut_confirm_state().open = true;
  shortcut_confirm_state().title = "Unlock Door?";
  shortcut_confirm_state().line1 = "Front Door";
  shortcut_confirm_state().verb_btn = "Unlock";
  run_takeover("Takeover::ShortcutConfirm", [](SystemTakeoverState &) {});
  shortcut_confirm_state().clear();

  run_takeover("Takeover::QuickActions", [](SystemTakeoverState &st) {
    st.quick_actions_open = true;
  });

  for (const char *ss_style : {"clock_face", "photo_frame", "camera_view", "aurora", "starfield",
                               "digital_rain", "fireworks", "bioluminescent_reef",
                               "orbital_orrery", "prism_silk", "rain_on_glass"}) {
    run_takeover(ss_style, [&](SystemTakeoverState &st) {
      st.display_power_state = 1;
      st.screensaver_style_opt = ss_style;
    });
  }

  // D-119: Camera View screensaver pixel checks across all 9 geometries
  // (2x2 Grid crosshair + corner clock toggle + Single Uncropped/Fill + 0-camera fallback + Bedtime override).
  {
    auto &rs_cv = runtime_state();
    auto &prefs_cv = persisted_prefs();
    auto &cs_cv = cameras_state();
    const auto saved_prefs = prefs_cv;
    const auto saved_cs = cs_cv;

    cs_cv.records = {
        CameraRecord{"camera.front", "Front", "yard", 1U, ""},
        CameraRecord{"camera.back", "Back", "yard", 1U, ""},
    };
    cs_cv.camera_stream_url = "http://ha.local/api/latter/camera_stream/dev?sig=1";
    cs_cv.camera_snapshot_url = "http://ha.local/api/latter/camera/dev?sig=1";
    cs_cv.camera_grid_url = "http://ha.local/api/latter/camera_grid/dev?sig=1";
    cs_cv.screensaver_cameras.clear();

    std::vector<uint16_t> snap_art(32U * 32U, encode_hw_rgb565(UiColor{48, 128, 210}));
    prefs_cv.screensaver_style = static_cast<uint8_t>(ScreensaverStyle::CameraView);
    prefs_cv.screensaver_camera_layout = static_cast<uint8_t>(ScreensaverCameraLayout::Grid);
    prefs_cv.screensaver_camera_clock = false;
    prefs_cv.camera_stream_mode = 2U;  // Snapshots mode exercises deterministic host RGB565 blit
    prefs_cv.bedtime_active = false;
    rs_cv.nav.display_power_state = 1;
    rs_cv.cameras.loaded_snapshot_is_grid = true;
    rs_cv.cameras.loaded_snapshot_grid_page = -1;
    rs_cv.cameras.loaded_snapshot_entity.clear();

    auto render_cv = [&](bool with_clock, uint8_t layout_idx, uint8_t framing_idx,
                         bool bedtime, bool with_cams) {
      HostSurfaceFixture fx{};
      fx.ctx.camera_snapshot_art = ArtImageView{snap_art.data(), 32, 32};
      fx.ctx.now.year = 2026;
      fx.ctx.now.month = 12;
      fx.ctx.now.day_of_month = 12;
      fx.ctx.now.hour = 9;
      fx.ctx.now.minute = 42;
      fx.ctx.now.second = 0;
      fx.ctx.now.timestamp = 1797097320LL;
      fx.ctx.now_ms = 420000U;
      prefs_cv.screensaver_camera_clock = with_clock;
      prefs_cv.screensaver_camera_layout = layout_idx;
      prefs_cv.camera_framing = framing_idx;
      prefs_cv.bedtime_active = bedtime;
      if (with_cams) {
        cs_cv.records = {
            CameraRecord{"camera.front", "Front", "yard", 1U, ""},
            CameraRecord{"camera.back", "Back", "yard", 1U, ""},
        };
      } else {
        cs_cv.records.clear();
      }
      populate_frame_context_state(fx.ctx);
      SystemTakeoverState st = SystemTakeoverState::from_context(fx.ctx);
      st.display_power_state = 1;
      set_clip_y_band(0, SCREEN_H - 1);
      LATTER_CHECK(render_system_takeovers(fx.surf, fx.ctx, st));
      reset_clip_y_band();
      return fx.pixels;
    };

    // Grid without clock: 2 px black center crosshair must be pure black at center
    const auto grid_no_clk = render_cv(false, 0U, 0U, false, true);
    const uint16_t black_px = encode_hw_rgb565(UiColor{0, 0, 0});
    LATTER_CHECK(grid_no_clk[static_cast<size_t>(SCREEN_H / 2) * SCREEN_W + (SCREEN_W / 2)] == black_px);
    LATTER_CHECK(rs_cv.cameras.video_y0 == 0 && rs_cv.cameras.video_y1 == SCREEN_H - 1);

    // Grid with clock: corner clock changes pixels relative to no-clock grid
    const auto grid_with_clk = render_cv(true, 0U, 0U, false, true);
    LATTER_CHECK(grid_with_clk != grid_no_clk);

    // Single camera (Uncropped vs Fill)
    rs_cv.cameras.loaded_snapshot_is_grid = false;
    rs_cv.cameras.loaded_snapshot_entity = "camera.front";
    const auto single_uncropped = render_cv(true, 1U, 0U, false, true);
    const auto single_fill = render_cv(true, 1U, 1U, false, true);
    LATTER_CHECK(single_uncropped.size() == static_cast<size_t>(SCREEN_W) * SCREEN_H);
    LATTER_CHECK(single_fill.size() == static_cast<size_t>(SCREEN_W) * SCREEN_H);

    // Zero cameras falls back cleanly to Clock Face (differs from video grid)
    const auto zero_cam_fallback = render_cv(false, 0U, 0U, false, false);
    LATTER_CHECK(zero_cam_fallback != grid_no_clk);

    // Bedtime override renders dim Minimal Digital Clock Face instead of camera video
    const auto bedtime_override = render_cv(true, 0U, 0U, true, true);
    LATTER_CHECK(bedtime_override != grid_with_clk);

    prefs_cv = saved_prefs;
    cs_cv = saved_cs;
    rs_cv.nav.display_power_state = 0;
    rs_cv.cameras.loaded_snapshot_is_grid = false;
    rs_cv.cameras.loaded_snapshot_grid_page = 0;
    rs_cv.cameras.loaded_snapshot_entity.clear();
  }

  release_screensaver_heavy_buffers();
  art_canvas_drop_all();
  weather_cloud_cache_drop();
  sky_base_cache_drop();
  game_arena_drop();
}

void test_home_hub_d048_button_only_glass_and_conditional_controls() {
  using namespace latter_ui;
  using namespace latter_core;

  static_assert(LATTER_CORE_REV == 2026123101L, "LATTER_CORE_REV must match 2026123101L");
  static_assert(kProtocolRev == 3 && kMinProtocolRev == 3);

  reset_runtime_state();

  auto push_hub_caps = [](HomeHubState &hub_dst, const AreaContextState &ac_ref,
                          uint32_t rev, std::string_view alarm_caps,
                          std::string_view climate_caps, std::string_view vacuum_caps,
                          std::string_view t_temp, std::string_view t_mode,
                          std::string_view vac_st, bool with_entities = true) {
    std::string cat_d;
    {
      JsonWriter jw(cat_d);
      jw.begin_object();
      jw.kv_int("chunk_index", 0);
      jw.kv_int("chunk_count", 1);
      if (with_entities) {
        jw.key("alarms_meta");
        jw.begin_array();
        jw.begin_object();
        jw.kv_str("id", "alarm_control_panel.home");
        jw.kv_str("n", "Home Alarm");
        jw.kv_str("a", "downstairs");
        jw.kv_int("c", proto_parse_int(alarm_caps, 0));
        jw.end_object();
        jw.end_array();

        jw.key("thermostats_meta");
        jw.begin_array();
        jw.begin_object();
        jw.kv_str("id", "climate.downstairs");
        jw.kv_str("n", "Downstairs");
        jw.kv_str("a", "downstairs");
        jw.kv_int("c", proto_parse_int(climate_caps, 0));
        jw.end_object();
        jw.begin_object();
        jw.kv_str("id", "climate.upstairs");
        jw.kv_str("n", "Upstairs");
        jw.kv_str("a", "upstairs");
        jw.kv_int("c", 127);
        jw.end_object();
        jw.end_array();

        jw.key("locks_meta");
        jw.val_raw(R"([{"id":"lock.front_door","n":"Front Door","a":"foyer"},{"id":"lock.back_door","n":"Back Door","a":"patio"}])");
        jw.key("garages_meta");
        jw.val_raw(R"([{"id":"cover.main_garage","n":"Main Garage","a":"garage"},{"id":"cover.workshop_garage","n":"Workshop Bay","a":"garage"}])");

        jw.key("vacuums_meta");
        jw.begin_array();
        jw.begin_object();
        jw.kv_str("id", "vacuum.main_floor");
        jw.kv_str("n", "Main Floor");
        jw.kv_str("a", "downstairs");
        jw.kv_int("c", proto_parse_int(vacuum_caps, 0));
        jw.end_object();
        jw.begin_object();
        jw.kv_str("id", "vacuum.upstairs");
        jw.kv_str("n", "Upstairs Vac");
        jw.kv_str("a", "upstairs");
        jw.kv_int("c", 11);
        jw.end_object();
        jw.end_array();
      }
      jw.end_object();
    }
    if (!parse_proto_home_hub_catalog_payload(build_proto_json_packet(1U, rev, cat_d), hub_dst, ac_ref)) {
      return false;
    }
    hub_dst.home_categories = kDefaultHomeCategories;
    std::string live_d;
    {
      JsonWriter jw(live_d);
      jw.begin_object();
      jw.kv_u32("catalog_rev", rev);
      if (with_entities) {
        jw.key("alarms_state");
        jw.val_raw(R"(["disarmed"])");
        jw.key("thermostats_state");
        jw.begin_array();
        jw.begin_object();
        jw.kv_str("s", t_mode);
        jw.kv_str("t", t_temp);
        jw.kv_str("c", "68.5");
        jw.end_object();
        jw.begin_object();
        jw.kv_str("s", "cool");
        jw.kv_str("t", "74");
        jw.kv_str("c", "75.0");
        jw.end_object();
        jw.end_array();
        jw.key("locks_state");
        jw.val_raw(R"(["locked","unlocked"])");
        jw.key("garages_state");
        jw.val_raw(R"(["closed","open"])");
        jw.key("vacuums_state");
        jw.begin_array();
        jw.val_str(vac_st);
        jw.val_str("docked");
        jw.end_array();
      }
      jw.end_object();
    }
    return parse_proto_home_hub_live_payload(build_proto_json_packet(1U, rev, live_d), hub_dst);
  };

  auto &ac = area_ctx_state();
  ac.area_id = "downstairs";
  HomeHubState hub{};
  LATTER_CHECK(push_hub_caps(hub, ac, 1U, "0", "0", "0", "72", "heat", "idle", true));
  LATTER_CHECK(effective_alarm_caps(hub) == kAlarmCapDefault);
  LATTER_CHECK(hub.thermostat_count() == 2 && hub.entry_count() == 4 && hub.vacuum_count() == 2);
  LATTER_CHECK(effective_climate_caps(hub) == kClimateCapDefault);
  LATTER_CHECK(effective_vacuum_caps(hub) == kVacuumCapDefault);

  ac.area_id = "upstairs";
  LATTER_CHECK(push_hub_caps(hub, ac, 2U, "63", "255", "63", "21.5", "heat_cool", "returning", true));
  LATTER_CHECK(hub.thermostat_idx == 1 && hub.vacuum_idx == 1);

  HomeHubState empty_ent_hub{};
  LATTER_CHECK(push_hub_caps(empty_ent_hub, ac, 3U, "63", "255", "63", "72", "heat", "cleaning", false));
  LATTER_CHECK(effective_alarm_caps(empty_ent_hub) == 0U);
  LATTER_CHECK(effective_climate_caps(empty_ent_hub) == 0U);
  LATTER_CHECK(effective_vacuum_caps(empty_ent_hub) == 0U);

  LATTER_CHECK(!thermostat_shows_setpoint_buttons("off", kClimateCapDefault));
  LATTER_CHECK(thermostat_shows_setpoint_buttons("heat", kClimateCapDefault));
  LATTER_CHECK(step_thermostat_setpoint(50, -1, kClimateCapDefault) == 50);
  LATTER_CHECK(step_thermostat_setpoint(90, +1, kClimateCapDefault) == 90);
  const uint16_t caps_celsius = kClimateCapDefault | kClimateCapCelsius;
  LATTER_CHECK(step_thermostat_setpoint(10, -1, caps_celsius) == 10);
  LATTER_CHECK(step_thermostat_setpoint(35, +1, caps_celsius) == 35);
}

void test_wcag_palette_and_surface_contrast_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  auto srgb_lin = [](uint8_t c) noexcept -> double {
    const double x = static_cast<double>(c) / 255.0;
    return (x <= 0.04045) ? (x / 12.92) : std::pow((x + 0.055) / 1.055, 2.4);
  };
  auto rel_lum = [&](UiColor c) noexcept -> double {
    return 0.2126 * srgb_lin(c.r) + 0.7152 * srgb_lin(c.g) + 0.0722 * srgb_lin(c.b);
  };
  auto quantize_rgb565 = [](UiColor c) noexcept -> UiColor {
    const uint16_t px = static_cast<uint16_t>(
        ((static_cast<uint16_t>(c.r >> 3) & 0x1FU) << 11) |
        ((static_cast<uint16_t>(c.g >> 2) & 0x3FU) << 5) |
        (static_cast<uint16_t>(c.b >> 3) & 0x1FU));
    const uint8_t r5 = static_cast<uint8_t>((px >> 11) & 0x1FU);
    const uint8_t g6 = static_cast<uint8_t>((px >> 5) & 0x3FU);
    const uint8_t b5 = static_cast<uint8_t>(px & 0x1FU);
    return UiColor(static_cast<uint8_t>((r5 << 3) | (r5 >> 2)),
                   static_cast<uint8_t>((g6 << 2) | (g6 >> 4)),
                   static_cast<uint8_t>((b5 << 3) | (b5 >> 2)));
  };
  auto contrast_ratio = [&](UiColor fg, UiColor bg) noexcept -> double {
    const double l1 = rel_lum(fg);
    const double l2 = rel_lum(bg);
    return (l1 > l2) ? ((l1 + 0.05) / (l2 + 0.05)) : ((l2 + 0.05) / (l1 + 0.05));
  };

  const UiFrameContext ctx{};
  const UiColor surfaces[] = {
      ctx.col_bg,
      kChromeCardBgOff,
      kChromeCardBgOn,
      kChromeModalBg,
      kChromeKeyBg,
      kChromeGridBg,
  };
  const UiColor text_tokens[] = {
      ctx.col_white,
      ctx.col_silver,
      ctx.col_slate,
      ctx.theme_primary,
      ctx.col_gold,
      ctx.col_warm_gold,
      ctx.col_solaris_gold,
      ctx.col_accent_cyan,
      ctx.col_green,
      ctx.col_red,
      kChromeMuted,
      kChromeSubtle,
      kPalSilver,
      kPalSlate,
      kChromeDegSilver,
      kChromeTeleIce,
      kChromeDayGold,
      kChromeNightBlue,
      kChromeFanAccent,
  };

  for (UiColor bg : surfaces) {
    const UiColor bg565 = quantize_rgb565(bg);
    const UiColor bg_ips = map_panel_color_ips(bg);
    const UiColor bg_ips565 = quantize_rgb565(bg_ips);
    for (UiColor fg : text_tokens) {
      LATTER_CHECK(contrast_ratio(fg, bg) >= 4.5);
      LATTER_CHECK(contrast_ratio(quantize_rgb565(fg), bg565) >= 4.5);
      const UiColor fg_ips = map_panel_color_ips(fg);
      LATTER_CHECK(contrast_ratio(fg_ips, bg_ips) >= 4.5);
      LATTER_CHECK(contrast_ratio(quantize_rgb565(fg_ips), bg_ips565) >= 4.5);
    }
  }

  // D-124: Single-accent apply_effective_theme_preset verifies all 5 accent_color options + showcase override
  {
    latter_core::DeviceRuntimeState rs_th{};
    latter_core::PersistedDevicePrefs pr_th{};
    UiColor out_pri{};
    pr_th.accent_color = 0U;  // Steel Blue
    apply_effective_theme_preset(rs_th, pr_th, 1000U, out_pri);
    LATTER_CHECK(out_pri == UiColor(107, 142, 158));
    pr_th.accent_color = 1U;  // Pink
    apply_effective_theme_preset(rs_th, pr_th, 1000U, out_pri);
    LATTER_CHECK(out_pri == UiColor(168, 120, 132));
    pr_th.accent_color = 2U;  // Blue
    apply_effective_theme_preset(rs_th, pr_th, 1000U, out_pri);
    LATTER_CHECK(out_pri == UiColor(69, 110, 138));
    pr_th.accent_color = 3U;  // Green
    apply_effective_theme_preset(rs_th, pr_th, 1000U, out_pri);
    LATTER_CHECK(out_pri == UiColor(66, 116, 83));
    pr_th.accent_color = 4U;  // Custom
    pr_th.custom_theme_rgb = 0x123456U;
    apply_effective_theme_preset(rs_th, pr_th, 1000U, out_pri);
    LATTER_CHECK(out_pri == UiColor(0x12, 0x34, 0x56));
    rs_th.showcase.active = true;
    rs_th.showcase.expires_at_ms = 5000U;
    rs_th.showcase.theme_override_mode = static_cast<uint8_t>(latter_core::ShowcaseThemeMode::CUSTOM_RGB);
    rs_th.showcase.theme_override_rgb = 0xAABBCCU;
    apply_effective_theme_preset(rs_th, pr_th, 1000U, out_pri);
    LATTER_CHECK(out_pri == UiColor(0xAA, 0xBB, 0xCC));
  }
  LATTER_CHECK(contrast_ratio(ctx.col_white, kChromeDangerBg) >= 4.5);
  LATTER_CHECK(contrast_ratio(ctx.col_red, kChromeDangerBg) >= 4.5);
  LATTER_CHECK(contrast_ratio(quantize_rgb565(ctx.col_red), quantize_rgb565(kChromeDangerBg)) >= 4.5);
  LATTER_CHECK(contrast_ratio(map_panel_color_ips(ctx.col_red), map_panel_color_ips(kChromeDangerBg)) >= 4.5);
  LATTER_CHECK(contrast_ratio(quantize_rgb565(map_panel_color_ips(ctx.col_red)),
                              quantize_rgb565(map_panel_color_ips(kChromeDangerBg))) >= 4.5);
}

void test_art_canvas_lut_and_dual_sink_parity_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  // Enforce exact ui_panel_traits.h <-> hal_manifest.h parity on ArtCanvasCache slot cap.
#if LATTER_CHIP_P4
  static_assert(kArtCacheEntries == 6, "P4 builds must configure 6 ArtCanvasCache entries");
#elif LATTER_PSRAM_MB >= 8
  static_assert(kArtCacheEntries == 2, "8 MB PSRAM XIP S3 builds allow 2 ArtCanvasCache entries");
#else
  static_assert(kArtCacheEntries == 1, "<8 MB PSRAM builds must cap ArtCanvasCache to 1 entry");
#endif

  static constexpr uint8_t kRefBayer4[4][4] = {
      {0, 8, 2, 10},
      {12, 4, 14, 6},
      {3, 11, 1, 9},
      {15, 7, 13, 5},
  };
  auto ref_dim_px = [](uint16_t p, int mul_q8, int x, int y, int endian_mode) -> uint16_t {
    uint16_t out = p;
    if (mul_q8 < 256) {
      const uint32_t m = static_cast<uint32_t>(mul_q8 < 0 ? 0 : mul_q8);
      const uint32_t t = static_cast<uint32_t>(kRefBayer4[y & 3][x & 3]) * 16U + 8U;
      const uint32_t r = (((static_cast<uint32_t>(p) >> 11) & 0x1FU) * m + t) >> 8;
      const uint32_t g = (((static_cast<uint32_t>(p) >> 5) & 0x3FU) * m + t) >> 8;
      const uint32_t b = ((static_cast<uint32_t>(p) & 0x1FU) * m + t) >> 8;
      out = static_cast<uint16_t>((r << 11) | (g << 5) | b);
    }
    out = map_panel_rgb565(out);
    if (endian_mode == 2) {
      out = static_cast<uint16_t>((out >> 8) | (out << 8));
    }
    return out;
  };

  std::vector<uint16_t> src(static_cast<size_t>(SCREEN_W) * static_cast<size_t>(SCREEN_H));
  for (int y = 0; y < SCREEN_H; ++y) {
    for (int x = 0; x < SCREEN_W; ++x) {
      const uint16_t r = static_cast<uint16_t>((x * 31) / std::max(1, SCREEN_W - 1));
      const uint16_t g = static_cast<uint16_t>((y * 63) / std::max(1, SCREEN_H - 1));
      const uint16_t b = static_cast<uint16_t>(((x + y) * 31) / std::max(1, SCREEN_W + SCREEN_H - 2));
      src[static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x)] =
          static_cast<uint16_t>((r << 11) | (g << 5) | b);
    }
  }
  const ArtImageView art_view{src.data(), SCREEN_W, SCREEN_H};

  struct Case {
    bool scrim;
    bool meta;
    int dim;
  };
  const Case cases[] = {
      {false, false, 0},
      {true, true, 0},
      {false, true, 0},
      {true, true, kArtDimMusicHud},
      {false, true, kArtDimMusicHud},
      {true, true, kArtDimMenu},
      {true, false, kArtDimLyrics},
      {true, false, kArtDimLyricsHud},
  };

  HostSurfaceFixture fix{};
  for (int endian_mode : {1, 2}) {
    fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, endian_mode);
    art_canvas_drop_all();
    for (const Case &c : cases) {
      // Pass 0 = cache miss (dual-sink L1 mirror), Pass 1 = cache hit (span memcpy).
      for (int pass = 0; pass < 2; ++pass) {
        fix.fill(0U);
        dirty_band() = DirtyBandTracker{};
        (void)dirty_band().begin_frame(PageId::MUSIC, pass, 0U, true);
        LATTER_CHECK(render_album_art_canvas_view(
            fix.surf, art_view, SCREEN_CX, /*is_standard=*/false, /*is_letterbox=*/false,
            c.scrim, c.meta, c.dim));
        // Spot-check every 17th row and every 13th column inside active art span (including ramp rows & edges).
        for (int y = 0; y < SCREEN_H; y += 17) {
          const int mul_q8 = compute_art_row_scale_q8(y, c.scrim, c.meta, c.dim);
          int x0 = 0;
          int x1 = SCREEN_W - 1;
#if LATTER_ROUND_DISPLAY
          const int hw = circle_half_span(y, 0);
          x0 = std::max(0, SCREEN_CX - hw);
          x1 = std::min(SCREEN_W - 1, SCREEN_CX + hw);
#endif
          for (int x = x0; x <= x1; x += 13) {
            const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x);
            const uint16_t want = ref_dim_px(src[idx], mul_q8, x, y, endian_mode);
            LATTER_CHECK(fix.pixels[idx] == want);
          }
          // Always verify span endpoints too (catches tail loop bugs when span_w % 4 != 0).
          for (int x : {x0, x1}) {
            if (x < x0 || x > x1) continue;
            const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x);
            const uint16_t want = ref_dim_px(src[idx], mul_q8, x, y, endian_mode);
            LATTER_CHECK(fix.pixels[idx] == want);
          }
        }
      }
    }
  }
  // Exact 2x upscale fast-path parity across endian modes (240x240->480x480, 233x233->466x466, etc.)
  if constexpr ((SCREEN_W % 2 == 0) && (SCREEN_H % 2 == 0)) {
    constexpr int kHw = SCREEN_W / 2;
    constexpr int kHh = SCREEN_H / 2;
    std::vector<uint16_t> src_half(static_cast<size_t>(kHw) * static_cast<size_t>(kHh));
    for (int y = 0; y < kHh; ++y) {
      for (int x = 0; x < kHw; ++x) {
        const uint16_t r = static_cast<uint16_t>((x * 31) / std::max(1, kHw - 1));
        const uint16_t g = static_cast<uint16_t>((y * 63) / std::max(1, kHh - 1));
        const uint16_t b = static_cast<uint16_t>(((x + y) * 31) / std::max(1, kHw + kHh - 2));
        src_half[static_cast<size_t>(y) * static_cast<size_t>(kHw) + static_cast<size_t>(x)] =
            static_cast<uint16_t>((r << 11) | (g << 5) | b);
      }
    }
    const ArtImageView half_view{src_half.data(), kHw, kHh};
    const Case half_cases[] = {
        {false, false, 0},
        {true, true, kArtDimMusicHud},
        {true, true, kArtDimMenu},
        {true, true, kArtDimLyricsHud},
        {false, true, 0},
    };
    std::vector<uint16_t> menu_capture;
    for (int endian_mode : {1, 2}) {
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, endian_mode);
      art_canvas_drop_all();
      for (const Case &c : half_cases) {
        for (int pass = 0; pass < 2; ++pass) {
          fix.fill(0U);
          dirty_band() = DirtyBandTracker{};
          (void)dirty_band().begin_frame(PageId::MUSIC, pass, 0U, true);
          frame_base_begin();
          LATTER_CHECK(render_album_art_canvas_view(
              fix.surf, half_view, SCREEN_CX, /*is_standard=*/false, /*is_letterbox=*/false,
              c.scrim, c.meta, c.dim));
          if (c.dim == kArtDimMenu || c.dim == kArtDimLyricsHud) {
            LATTER_CHECK(backdrop_max_lum_q8() == 64);
          } else if (c.dim == kArtDimMusicHud) {
            LATTER_CHECK(backdrop_max_lum_q8() < 256);
          } else {
            LATTER_CHECK(backdrop_max_lum_q8() == 256);
          }
          for (int y = 0; y < SCREEN_H; y += 13) {
            for (int ry : {y, y + 1}) {
              if (ry >= SCREEN_H) continue;
              const int mul_q8 = compute_art_row_scale_q8(ry, c.scrim, c.meta, c.dim);
              int x0 = 0;
              int x1 = SCREEN_W - 1;
#if LATTER_ROUND_DISPLAY
              const int hw = circle_half_span(ry, 0);
              x0 = std::max(0, SCREEN_CX - hw);
              x1 = std::min(SCREEN_W - 1, SCREEN_CX + hw);
#endif
              for (int x = x0; x <= x1; x += 7) {
                const size_t dst_idx = static_cast<size_t>(ry) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x);
                const size_t src_idx = static_cast<size_t>(ry >> 1) * static_cast<size_t>(kHw) + static_cast<size_t>(x >> 1);
                const uint16_t want = ref_dim_px(src_half[src_idx], mul_q8, x, ry, endian_mode);
                LATTER_CHECK(fix.pixels[dst_idx] == want);
              }
              for (int x : {x0, x0 + 1, x1 - 1, x1}) {
                if (x < x0 || x > x1) continue;
                const size_t dst_idx = static_cast<size_t>(ry) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x);
                const size_t src_idx = static_cast<size_t>(ry >> 1) * static_cast<size_t>(kHw) + static_cast<size_t>(x >> 1);
                const uint16_t want = ref_dim_px(src_half[src_idx], mul_q8, x, ry, endian_mode);
                LATTER_CHECK(fix.pixels[dst_idx] == want);
              }
            }
          }
          if (endian_mode == 2 && pass == 0 && c.dim == kArtDimMenu) {
            menu_capture = fix.pixels;
          } else if (endian_mode == 2 && pass == 0 && c.dim == kArtDimLyricsHud) {
            LATTER_CHECK(fix.pixels == menu_capture);
          }
        }
      }
    }
  }
  // Verify art_canvas_trim_to_one retains MRU slot without corruption
  art_canvas_trim_to_one();
  {
    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::MUSIC, 2, 0U, true);
    LATTER_CHECK(render_album_art_canvas_view(
        fix.surf, art_view, SCREEN_CX, /*is_standard=*/false, /*is_letterbox=*/false,
        /*apply_scrim=*/true, /*show_metadata=*/false, kArtDimLyricsHud));
  }
  art_canvas_drop_all();

  // Verify non-2x generic art scaling (180x180, PSRAM scratch sx_lut/scaled_row)
  // across endian modes 1 & 2, plus blit_album_art_cached_rect_view & partial-band Audio volume redraw.
  {
    constexpr int kGw = 180;
    constexpr int kGh = 180;
    std::vector<uint16_t> src_gen(static_cast<size_t>(kGw) * static_cast<size_t>(kGh));
    for (int y = 0; y < kGh; ++y) {
      for (int x = 0; x < kGw; ++x) {
        const uint16_t r = static_cast<uint16_t>((x * 31) / (kGw - 1));
        const uint16_t g = static_cast<uint16_t>((y * 63) / (kGh - 1));
        const uint16_t b = static_cast<uint16_t>((((x ^ y) & 0x3F) * 31) / 63);
        src_gen[static_cast<size_t>(y) * static_cast<size_t>(kGw) + static_cast<size_t>(x)] =
            static_cast<uint16_t>((r << 11) | (g << 5) | b);
      }
    }
    const ArtImageView gen_view{src_gen.data(), kGw, kGh};
    for (int endian_mode : {1, 2}) {
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, endian_mode);
      art_canvas_drop_all();
      fix.fill(0U);
      dirty_band() = DirtyBandTracker{};
      (void)dirty_band().begin_frame(PageId::MUSIC, 0, 0U, true);
      frame_base_begin();
      LATTER_CHECK(render_album_art_canvas_view(
          fix.surf, gen_view, SCREEN_CX, /*is_standard=*/false, /*is_letterbox=*/false,
          /*apply_scrim=*/true, /*show_metadata=*/true, kArtDimMenu));
      const std::vector<uint16_t> pass0 = fix.pixels;

      // Verify generic scaled row at SCREEN_CY has active dimmed variation.
      const size_t cy_off = static_cast<size_t>(SCREEN_CY) * static_cast<size_t>(SCREEN_W);
      uint16_t min_raw = 0xFFFFU, max_raw = 0U;
      for (int x = SCREEN_CX / 2; x < SCREEN_CX + SCREEN_CX / 2; ++x) {
        const uint16_t raw = decode_hw_rgb565_raw(pass0[cy_off + static_cast<size_t>(x)]);
        if (raw < min_raw) min_raw = raw;
        if (raw > max_raw) max_raw = raw;
      }
      LATTER_CHECK(max_raw > min_raw);

      // Pass 1 cache hit matches pass 0 byte-for-byte.
      fix.fill(0U);
      dirty_band() = DirtyBandTracker{};
      (void)dirty_band().begin_frame(PageId::MUSIC, 1, 0U, true);
      frame_base_begin();
      LATTER_CHECK(render_album_art_canvas_view(
          fix.surf, gen_view, SCREEN_CX, /*is_standard=*/false, /*is_letterbox=*/false,
          /*apply_scrim=*/true, /*show_metadata=*/true, kArtDimMenu));
      LATTER_CHECK(fix.pixels == pass0);

      // blit_album_art_cached_rect_view restores only the clipped rect and leaves surrounding sentinel pixels untouched.
      const int rx0 = SCREEN_W / 4;
      const int ry0 = SCREEN_H / 4;
      const int rw = std::max(16, SCREEN_W / 3);
      const int rh = std::max(16, SCREEN_H / 3);
      const uint16_t kSentinel = 0xA55AU;
      fix.fill(kSentinel);
      set_clip_y_band(ry0 + 2, ry0 + rh - 3);
      LATTER_CHECK(blit_album_art_cached_rect_view(
          fix.surf, gen_view, SCREEN_CX, /*is_standard=*/false, /*is_letterbox=*/false,
          /*apply_scrim=*/true, /*show_metadata=*/true, kArtDimMenu, rx0, ry0, rw, rh));
      reset_clip_y_band();
      LATTER_CHECK(fix.pixels[static_cast<size_t>(ry0) * SCREEN_W + static_cast<size_t>(rx0)] == kSentinel);
      LATTER_CHECK(fix.pixels[static_cast<size_t>(ry0 + 4) * SCREEN_W + static_cast<size_t>(rx0 - 1)] == kSentinel);
      const size_t mid_idx = static_cast<size_t>(SCREEN_CY) * SCREEN_W + static_cast<size_t>(SCREEN_CX);
      if (SCREEN_CY >= ry0 + 2 && SCREEN_CY <= ry0 + rh - 3 && SCREEN_CX >= rx0 && SCREEN_CX < rx0 + rw) {
        LATTER_CHECK(fix.pixels[mid_idx] == pass0[mid_idx]);
      }
    }

    // End-to-end MusicTakeover::VOLUME partial-band volume update via render_music_page():
    // preserves bottom mode bar pixel-for-pixel while updating the popover % readout cleanly.
    art_canvas_drop_all();
    fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, 1);
    auto &rs = runtime_state();
    auto &ms = media_state();
    const auto saved_nav = rs.nav;
    const auto saved_music = rs.music;
    const auto saved_ms = ms;
    const auto saved_mode_anim = mode_bar_anim();

    mode_bar_anim() = DockSlideAnimator{};
    rs.nav.gui_page = PageId::MUSIC;
    rs.nav.quick_actions_open = false;
    rs.nav.menu_scroll_active = false;
    rs.music = std::decay_t<decltype(rs.music)>{};
    rs.music.view = MusicView::NOW_PLAYING;
    rs.music.drilldown = MusicDrilldown::NONE;
    rs.music.takeover = MusicTakeover::VOLUME;
    rs.music.takeover_interacted_ms = 9000U;
    rs.music.hud_active = true;
    rs.music.hud_timer = 9000U;
    ms = MediaState{};
    ms.is_local = true;
    ms.muted = false;
    ms.speaker_name = "Test Speaker";
    fix.ctx.now_ms = 9000U;
    fix.ctx.spk_vol_pct = 35;
    fix.ctx.album_art = gen_view;
    fix.ctx.music_fullscreen_art_opt = UiStrView{};

    const int sub_audio = compute_active_subpage_id(rs);
    const uint32_t sig35 = compute_idle_state_signature(fix.ctx);
    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    LATTER_CHECK(dirty_band().begin_frame(PageId::MUSIC, sub_audio, 0U, true, 1200, sig35, 100,
                                          compute_live_sec_active(fix.ctx)));
    reset_clip_y_band();
    frame_base_begin();
    frame_hits().clear();
    render_music_page(fix.surf, fix.ctx);
    const std::vector<uint16_t> full35 = fix.pixels;

    const VolumePopoverGeom g = compute_volume_popover_geom(
        SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
        kMusicPeerTabCount, true, true, true, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_TAKEOVER_BACKDROP) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_VOL_UP_STEP) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_VOL_DOWN_STEP) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_VOL_MUTE_BTN) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE) != nullptr);

    // Partial-band update to 75% (no mark_dirty_full).
    fix.ctx.now_ms += 500U;
    fix.ctx.spk_vol_pct = 75;
    LATTER_CHECK(dirty_band().begin_frame(PageId::MUSIC, sub_audio, 0U, false, 1200, sig35, 100,
                                          compute_live_sec_active(fix.ctx)));
    LATTER_CHECK(!dirty_band().is_full());
    set_clip_y_band(dirty_band().band_y0(), dirty_band().band_y1());
    frame_base_begin();
    frame_hits().clear();
    render_music_page(fix.surf, fix.ctx);
    LATTER_CHECK(frame_base_state().painted);
    reset_clip_y_band();

    // Bottom mode bar & all rows outside dirty band stay pixel-identical to full35.
    const int mode_bar_pill_top = layout().app_dock_y - (layout().dock_r + std::max(2, dp_px(3)));
    LATTER_CHECK(dirty_band().band_y1() < mode_bar_pill_top);
    for (int y = dirty_band().band_y1() + 1; y < SCREEN_H; ++y) {
      for (int x = 0; x < SCREEN_W; ++x) {
        const size_t idx = static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x);
        LATTER_CHECK(fix.pixels[idx] == full35[idx]);
      }
    }

    // Popover percentage readout visibly updated.
    const int hdr_w = dp_px(72);
    const int hdr_x0 = std::max(0, g.hdr_beside ? (g.hdr_x - hdr_w) : (g.hdr_x - hdr_w / 2));
    const int hdr_x1 = std::min(SCREEN_W - 1, g.hdr_beside ? (g.hdr_x + 4) : (g.hdr_x + hdr_w / 2));
    const int hdr_y0 = std::max(0, g.hdr_cy - dp_px(16));
    const int hdr_y1 = std::min(SCREEN_H - 1, g.hdr_cy + dp_px(16));
    int pct_diff = 0;
    for (int y = hdr_y0; y <= hdr_y1; ++y) {
      for (int x = hdr_x0; x <= hdr_x1; ++x) {
        const size_t idx = static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x);
        if (fix.pixels[idx] != full35[idx]) ++pct_diff;
      }
    }
    LATTER_CHECK(pct_diff > 5);

    // Hit table remains complete after partial redraw.
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_TAKEOVER_BACKDROP) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_VOL_UP_STEP) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_VOL_DOWN_STEP) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_VOL_MUTE_BTN) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE) != nullptr);

    rs.nav.gui_page = PageId::HOME;
    (void)compute_live_sec_active(fix.ctx);
    mode_bar_anim() = saved_mode_anim;
    ms = saved_ms;
    rs.music = saved_music;
    rs.nav = saved_nav;
    dirty_band() = DirtyBandTracker{};
    art_canvas_drop_all();
  }

  // End-to-end Quick Actions & Light Inspector single-row dirty-band pixel parity across all geometries:
  // partial-band redraws must produce bit-identical framebuffers to full-frame renders while leaving
  // every row outside [band_y0, band_y1] untouched and keeping full-screen hit tables registered.
  {
    auto &rs = runtime_state();
    auto &prefs = persisted_prefs();
    auto &ac = area_ctx_state();
    const auto saved_nav = rs.nav;
    const auto saved_area = rs.area;
    const auto saved_prefs = prefs;
    const auto saved_ac = ac;

    // A. Quick Actions Volume (Row 0) & Brightness (Row 1)
    rs.nav = std::decay_t<decltype(rs.nav)>{};
    rs.nav.gui_page = PageId::HOME;
    rs.nav.quick_actions_open = true;
    rs.nav.ambient_bri_override_pct = -1;
    prefs = PersistedDevicePrefs{};
    prefs.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::Disabled);
    prefs.manual_brightness = 40U;
    ac = AreaContextState{};
    fix.ctx.now_ms = 12000U;
    fix.ctx.spk_vol_pct = 35;

    auto render_qa_pass = [&](bool force_full_pass) {
      const uint32_t sig = compute_idle_state_signature(fix.ctx);
      LATTER_CHECK(dirty_band().begin_frame(PageId::HOME, 0, (1U << 11), force_full_pass, -1, sig, 100,
                                            compute_live_sec_active(fix.ctx)));
      set_clip_y_band(dirty_band().band_y0(), dirty_band().band_y1());
      frame_base_begin();
      const SystemTakeoverState st = SystemTakeoverState::from_context(fix.ctx);
      LATTER_CHECK(render_system_takeovers(fix.surf, fix.ctx, st));
      reset_clip_y_band();
    };

    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    render_qa_pass(true);
    const std::vector<uint16_t> qa_base = fix.pixels;

    // Partial-band Volume 35 -> 80
    fix.ctx.spk_vol_pct = 80;
    render_qa_pass(false);
    LATTER_CHECK(!dirty_band().is_full());
    const int vol_by0 = dirty_band().band_y0();
    const int vol_by1 = dirty_band().band_y1();
    for (int y = 0; y < SCREEN_H; ++y) {
      if (y >= vol_by0 && y <= vol_by1) continue;
      for (int x = 0; x < SCREEN_W; ++x) {
        LATTER_CHECK(fix.pixels[static_cast<size_t>(y) * SCREEN_W + x] ==
                     qa_base[static_cast<size_t>(y) * SCREEN_W + x]);
      }
    }
    const HitRegion *qa_vol_dn = frame_hits().find_by_id(WidgetId::QUICK_VOL_DOWN_BTN);
    const HitRegion *qa_vol_up = frame_hits().find_by_id(WidgetId::QUICK_VOL_UP_BTN);
    const HitRegion *qa_vol_mute = frame_hits().find_by_id(WidgetId::QUICK_VOL_MUTE_BTN);
    const HitRegion *qa_bri_hit = frame_hits().find_by_id(WidgetId::QUICK_BRI_SLIDER);
    const HitRegion *qa_bed_hit = frame_hits().find_by_id(WidgetId::QUICK_BEDTIME_TOGGLE);
    LATTER_CHECK(qa_vol_dn != nullptr && qa_vol_up != nullptr && qa_vol_mute != nullptr);
    LATTER_CHECK(qa_bri_hit != nullptr);
    LATTER_CHECK(qa_bed_hit != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::QUICK_DND_TOGGLE) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::QUICK_ASSIST_BTN) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::QUICK_SCREEN_OFF_BTN) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::BACK_BUTTON) != nullptr);
    // Tiered vertical section spacing & volume visual level bar geometry (D-141).
    const auto qag_check = compute_quick_actions_geom();
    LATTER_CHECK(qag_check.gap_section > qag_check.gap_levels);
    LATTER_CHECK(qag_check.vol_bar_w >= 24 && qag_check.vol_bar_h >= 5);
    LATTER_CHECK(qag_check.pwr_gap > qag_check.tile_gap);
    // Brightness slider catches drags near its lower rail edge without stealing Volume/Bento taps.
    const HitRegion *bri_exact = frame_hits().hit_test(qa_bri_hit->cx(), qa_bri_hit->y1 - 1, kHitHorizSlider);
    LATTER_CHECK(bri_exact != nullptr && bri_exact->widget_id == WidgetId::QUICK_BRI_SLIDER);
    const HitRegion *bed_exact = frame_hits().hit_test(qa_bed_hit->cx(), qa_bed_hit->y0 + 1, kHitTap);
    LATTER_CHECK(bed_exact != nullptr && bed_exact->widget_id == WidgetId::QUICK_BEDTIME_TOGGLE);
    const std::vector<uint16_t> qa_vol_band = fix.pixels;
    LATTER_CHECK(qa_vol_band != qa_base);

    // Compare against a clean full-frame render at vol=80, bri=40
    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    render_qa_pass(true);
    LATTER_CHECK(qa_vol_band == fix.pixels);

    // Partial-band Brightness 40 -> 85
    const std::vector<uint16_t> qa_pre_bri = fix.pixels;
    prefs.manual_brightness = 85U;
    render_qa_pass(false);
    LATTER_CHECK(!dirty_band().is_full());
    const int bri_by0 = dirty_band().band_y0();
    const int bri_by1 = dirty_band().band_y1();
    for (int y = 0; y < SCREEN_H; ++y) {
      if (y >= bri_by0 && y <= bri_by1) continue;
      for (int x = 0; x < SCREEN_W; ++x) {
        LATTER_CHECK(fix.pixels[static_cast<size_t>(y) * SCREEN_W + x] ==
                     qa_pre_bri[static_cast<size_t>(y) * SCREEN_W + x]);
      }
    }
    const std::vector<uint16_t> qa_bri_band = fix.pixels;
    LATTER_CHECK(qa_bri_band != qa_pre_bri);
    // Compare against a clean full-frame render at vol=80, bri=85
    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    render_qa_pass(true);
    LATTER_CHECK(qa_bri_band == fix.pixels);

    // A2. Quick Actions with actively playing remote speaker (D-142 Option 1A):
    // verifies switcher layout, non-overlap, half-step remote partial-band echo, local flip, and blind target.
    {
      auto &ms_qa = media_state();
      const MediaState saved_ms_qa = ms_qa;
      const auto saved_music_qa = rs.music;

      ms_qa = MediaState{};
      ms_qa.is_local = false;
      ms_qa.state = "playing";
      ms_qa.playing = true;
      ms_qa.playback_state = MediaPlaybackState::Playing;
      ms_qa.active_speaker = "media_player.lounge_speaker";
      ms_qa.speaker_name = "Lounge Speaker";
      ms_qa.has_volume = true;
      ms_qa.volume = 0.425f;
      ms_qa.muted = false;
      ms_qa.media_caps = kMediaCapDefault | kMediaCapVolumeHalfStep;
      rs.music.active_speaker_entity = "media_player.lounge_speaker";
      rs.music.active_speaker_name = "Lounge Speaker";
      rs.music.remote_vol_pct = 42;
      rs.music.remote_vol_half_pct = 85;
      rs.nav.qa_vol_force_local = false;

      fix.fill(0U);
      dirty_band() = DirtyBandTracker{};
      render_qa_pass(true);
      const std::vector<uint16_t> qa_rem_base = fix.pixels;

      const auto qag_sw = compute_quick_actions_geom(true);
      LATTER_CHECK(qag_sw.has_vol_switcher);
      LATTER_CHECK(qag_sw.gap_section > qag_sw.gap_levels);
      const HitRegion *sw_r = frame_hits().find_by_id(WidgetId::QUICK_VOL_TARGET_BTN);
      const HitRegion *bri_r = frame_hits().find_by_id(WidgetId::QUICK_BRI_SLIDER);
      const HitRegion *vup_r = frame_hits().find_by_id(WidgetId::QUICK_VOL_UP_BTN);
      LATTER_CHECK(sw_r != nullptr && bri_r != nullptr && vup_r != nullptr);
      LATTER_CHECK(bri_r->y1 < sw_r->y0);
      LATTER_CHECK(sw_r->y1 < vup_r->y0);

      // Partial-band remote half-step volume echo (42.5% -> 65.5%) touches ONLY Volume row band
      rs.music.remote_vol_pct = 65;
      rs.music.remote_vol_half_pct = 131;
      ms_qa.volume = 0.655f;
      render_qa_pass(false);
      LATTER_CHECK(!dirty_band().is_full());
      const int rv_by0 = dirty_band().band_y0();
      const int rv_by1 = dirty_band().band_y1();
      for (int y = 0; y < SCREEN_H; ++y) {
        if (y >= rv_by0 && y <= rv_by1) continue;
        for (int x = 0; x < SCREEN_W; ++x) {
          LATTER_CHECK(fix.pixels[static_cast<size_t>(y) * SCREEN_W + x] ==
                       qa_rem_base[static_cast<size_t>(y) * SCREEN_W + x]);
        }
      }
      const std::vector<uint16_t> qa_rem_band = fix.pixels;
      LATTER_CHECK(qa_rem_band != qa_rem_base);
      fix.fill(0U);
      dirty_band() = DirtyBandTracker{};
      render_qa_pass(true);
      LATTER_CHECK(qa_rem_band == fix.pixels);

      // Flipping to This Device triggers a full redraw cleanly
      rs.nav.qa_vol_force_local = true;
      render_qa_pass(false);
      LATTER_CHECK(dirty_band().is_full());
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::QUICK_VOL_TARGET_BTN) != nullptr);

      // Blind remote speaker (has_volume=false) renders cleanly with kUnknownGlyph
      rs.nav.qa_vol_force_local = false;
      ms_qa.has_volume = false;
      render_qa_pass(false);
      LATTER_CHECK(dirty_band().is_full());
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::QUICK_VOL_UP_BTN) != nullptr);

      rs.nav.qa_vol_force_local = false;
      ms_qa = saved_ms_qa;
      rs.music = saved_music_qa;
    }

    // B. Light Inspector White Temp & Brightness sliders (light domain, mode 1)
    rs.nav.quick_actions_open = false;
    (void)compute_live_sec_active(fix.ctx);
    rs.nav.gui_page = PageId::AREA;
    rs.nav.area_subpage = AreaSubpage::LIGHT_DETAIL;
    rs.area.light_insp_domain = "light";
    rs.area.light_insp_entity_id = "light.lamp";
    rs.area.light_insp_name = "Desk Lamp";
    rs.area.light_insp_caps = kLightCapBrightness | kLightCapColorTemp | kLightCapColor;
    rs.area.light_insp_min_kelvin = 2000;
    rs.area.light_insp_max_kelvin = 6500;
    rs.area.light_insp_mode = 1;
    rs.area.light_insp_active = true;
    rs.area.light_insp_kelvin = 3200;
    rs.area.light_insp_bri_pct = 40;
    const int sub_ld = compute_active_subpage_id(rs);

    auto render_ld_pass = [&](bool force_full_pass) {
      const uint32_t sig = compute_idle_state_signature(fix.ctx);
      LATTER_CHECK(dirty_band().begin_frame(PageId::AREA, sub_ld, 0U, force_full_pass, 1200, sig, 100,
                                            compute_live_sec_active(fix.ctx)));
      set_clip_y_band(dirty_band().band_y0(), dirty_band().band_y1());
      frame_base_begin();
      frame_base(fix.surf, fix.ctx.col_bg);
      render_active_page(fix.surf, fix.ctx);
      reset_clip_y_band();
    };

    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    render_ld_pass(true);
    const std::vector<uint16_t> ld_base = fix.pixels;

    // Partial-band Kelvin 3200 -> 5500
    rs.area.light_insp_kelvin = 5500;
    render_ld_pass(false);
    LATTER_CHECK(!dirty_band().is_full());
    const std::vector<uint16_t> ld_k_band = fix.pixels;
    LATTER_CHECK(ld_k_band != ld_base);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::LIGHT_TEMP_SLIDER) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::LIGHT_BRI_SLIDER) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::BACK_BUTTON) != nullptr);
    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    render_ld_pass(true);
    LATTER_CHECK(ld_k_band == fix.pixels);

    // Partial-band Brightness 40 -> 85
    const std::vector<uint16_t> ld_pre_b = fix.pixels;
    rs.area.light_insp_bri_pct = 85;
    render_ld_pass(false);
    LATTER_CHECK(!dirty_band().is_full());
    const std::vector<uint16_t> ld_b_band = fix.pixels;
    LATTER_CHECK(ld_b_band != ld_pre_b);
    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    render_ld_pass(true);
    LATTER_CHECK(ld_b_band == fix.pixels);

    ac = saved_ac;
    prefs = saved_prefs;
    rs.area = saved_area;
    rs.nav = saved_nav;
    rs.nav.gui_page = PageId::HOME;
    rs.nav.quick_actions_open = false;
    (void)compute_live_sec_active(fix.ctx);
    rs.nav = saved_nav;
    dirty_band() = DirtyBandTracker{};
  }

  // Verify hsv_color_wheel() optimized 4-quadrant cache & endian parity plus stack-buffered
  // fill_round_rect_glass() bit-exact parity (including period-4 hit & non-repeating noisy inputs).
  {
    auto decode_px = [](uint16_t hw, int mode) -> UiColor {
      const uint16_t raw = (mode == 2) ? static_cast<uint16_t>((hw >> 8) | (hw << 8)) : decode_hw_rgb565_raw(hw);
      const uint8_t r5 = static_cast<uint8_t>((raw >> 11) & 0x1FU);
      const uint8_t g6 = static_cast<uint8_t>((raw >> 5) & 0x3FU);
      const uint8_t b5 = static_cast<uint8_t>(raw & 0x1FU);
      return UiColor{static_cast<uint8_t>((r5 << 3) | (r5 >> 2)),
                     static_cast<uint8_t>((g6 << 2) | (g6 >> 4)),
                     static_cast<uint8_t>((b5 << 3) | (b5 >> 2))};
    };

    const ui::ColorWheelGeom cw = ui::area_color_wheel_geom();
    int d_lo = -1, d_hi = -1;
    for (int d = 1; d < SCREEN_W / 2; ++d) {
      float h_tmp = 0.0f, s_tmp = 0.0f;
      if (ui::hsv_wheel_pick(cw.cx + d, cw.cy, cw, h_tmp, s_tmp)) {
        if (d_lo < 0) d_lo = d;
        d_hi = d;
      }
    }
    LATTER_CHECK(d_lo > 0 && d_hi > d_lo + 4);
    const int r_mid = (d_lo + d_hi) / 2;

    for (int endian_mode : {1, 2}) {
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, endian_mode);
      const UiColor bg{16, 24, 32};
      const uint16_t bg_hw = encode_hw_rgb565(bg);
      fix.fill(bg_hw);
      dirty_band() = DirtyBandTracker{};
      (void)dirty_band().begin_frame(PageId::AREA, 2, 0U, true);
      frame_base_begin();
      ui::hsv_color_wheel(fix.surf, cw, 0.0f, 1.0f, bg, UiColor{255, 255, 255}, WidgetId::COLOR_WHEEL_RING);

      const UiColor c_east = decode_px(fix.pixels[static_cast<size_t>(cw.cy) * SCREEN_W + static_cast<size_t>(cw.cx + r_mid)], endian_mode);
      const UiColor c_south = decode_px(fix.pixels[static_cast<size_t>(cw.cy + r_mid) * SCREEN_W + static_cast<size_t>(cw.cx)], endian_mode);
      const UiColor c_west = decode_px(fix.pixels[static_cast<size_t>(cw.cy) * SCREEN_W + static_cast<size_t>(cw.cx - r_mid)], endian_mode);
      const UiColor c_north = decode_px(fix.pixels[static_cast<size_t>(cw.cy - r_mid) * SCREEN_W + static_cast<size_t>(cw.cx)], endian_mode);
      LATTER_CHECK(c_east.r > 200 && c_east.r > c_east.g + 60 && c_east.r > c_east.b + 60);
      LATTER_CHECK(c_south.g > 180 && c_south.b < 140);
      LATTER_CHECK(c_west.g > 180 && c_west.b > 180 && c_west.r < 140);
      LATTER_CHECK(c_north.b > 180 && c_north.r > 60 && c_north.g < 140);
      LATTER_CHECK(fix.pixels[0] == bg_hw);

      // Verify fill_round_rect_glass over both a repeating background (period-4 cache hit) and noisy pixels (miss)
      const int gx = 16;
      const int gy = SCREEN_CY - 20;
      const int gw = std::min(220, SCREEN_W - 32);
      const int gh = 40;
      const UiColor tint{22, 30, 44};
      const UiColor mtint = map_panel_color(tint);
      const int alpha_q8 = 128;
      std::vector<uint16_t> orig(static_cast<size_t>(SCREEN_W) * SCREEN_H);
      for (int y = 0; y < SCREEN_H; ++y) {
        for (int x = 0; x < SCREEN_W; ++x) {
          const bool noisy_band = (y >= gy + 16 && y <= gy + 24);
          const UiColor px_c = noisy_band
              ? UiColor{static_cast<uint8_t>((x * 29 + y * 13) & 255),
                        static_cast<uint8_t>((x * 17 + y * 37) & 255),
                        static_cast<uint8_t>((x * 43 + y * 7) & 255)}
              : UiColor{40, 80, 120};
          orig[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)] = encode_hw_rgb565(px_c);
        }
      }
      fix.pixels = orig;
      fill_round_rect_glass(fix.surf, gx, gy, gw, gh, 8.0f, tint, alpha_q8, alpha_q8);
      for (int py = gy + 10; py <= gy + 26; ++py) {
        for (int px = gx + 10; px < gx + gw - 10; px += 5) {
          const size_t idx = static_cast<size_t>(py) * SCREEN_W + static_cast<size_t>(px);
          const uint16_t bg_raw = (endian_mode == 2)
                                      ? static_cast<uint16_t>((orig[idx] >> 8) | (orig[idx] << 8))
                                      : orig[idx];
          const uint32_t tr = (static_cast<uint32_t>(mtint.r) * 31U * 256U + 127U) / 255U;
          const uint32_t tg = (static_cast<uint32_t>(mtint.g) * 63U * 256U + 127U) / 255U;
          const uint32_t tb = (static_cast<uint32_t>(mtint.b) * 31U * 256U + 127U) / 255U;
          const uint32_t tr_a = (tr * static_cast<uint32_t>(alpha_q8)) >> 8;
          const uint32_t tg_a = (tg * static_cast<uint32_t>(alpha_q8)) >> 8;
          const uint32_t tb_a = (tb * static_cast<uint32_t>(alpha_q8)) >> 8;
          const uint32_t tk = static_cast<uint32_t>(kBayer4[py & 3][px & 3]) * 16U + 8U;
          const uint32_t ia = static_cast<uint32_t>(256 - alpha_q8);
          const uint32_t r = (tr_a + ((bg_raw >> 11) & 0x1FU) * ia + tk) >> 8;
          const uint32_t g = (tg_a + ((bg_raw >> 5) & 0x3FU) * ia + tk) >> 8;
          const uint32_t b = (tb_a + (bg_raw & 0x1FU) * ia + tk) >> 8;
          const uint16_t exp_le = static_cast<uint16_t>((r << 11) | (g << 5) | b);
          const uint16_t exp_hw = (endian_mode == 2) ? static_cast<uint16_t>((exp_le >> 8) | (exp_le << 8)) : exp_le;
          LATTER_CHECK(fix.pixels[idx] == exp_hw);
        }
      }
    }
    evict_registered_psram_caches();
    dirty_band() = DirtyBandTracker{};
  }

  // Verify static day/night sky and lyrics fallback gradient propagate provable backdrop_max_lum_q8() ceilings
  {
    fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, 1);
    sky_base_cache_drop();
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::TIME, 0, 0U, true);
    frame_base_begin();
    render_static_day_night_sky_base(fix.surf, SCREEN_CX, SCREEN_CY, true);
    LATTER_CHECK(backdrop_active() && backdrop_max_lum_q8() <= 44);

    frame_base_begin();
    render_static_day_night_sky_base(fix.surf, SCREEN_CX, SCREEN_CY, false);
    LATTER_CHECK(backdrop_active() && backdrop_max_lum_q8() <= 124);  // D-107 glare-free sapphire day ceiling

    frame_base_begin();
    render_neutral_day_night_sky_base(fix.surf, SCREEN_CX, SCREEN_CY, true);
    LATTER_CHECK(backdrop_active() && backdrop_max_lum_q8() == 40);

    frame_base_begin();
    render_neutral_day_night_sky_base(fix.surf, SCREEN_CX, SCREEN_CY, false);
    LATTER_CHECK(backdrop_active() && backdrop_max_lum_q8() == 112);

    frame_base_begin();
    LATTER_CHECK(!render_lyrics_art_backdrop_view(
        fix.surf, ArtImageView{}, SCREEN_CX, UiColor{96, 160, 255}, UiColor{0, 0, 0}, kArtDimLyrics));
    LATTER_CHECK(backdrop_active() && backdrop_max_lum_q8() < 256);

    sky_base_cache_drop();
    backdrop_max_lum_q8() = 256;
    backdrop_active() = false;
  }

  // Verify fast_hline_blend Q8 SWAR span blender matches color interpolation closely across endian modes & clipping
  {
    const UiColor bg_c{40, 80, 120};
    const UiColor fg_c{220, 140, 60};
    for (int mode : {1, 2, 3, 4}) {
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
      dirty_band() = DirtyBandTracker{};
      (void)dirty_band().begin_frame(PageId::HOME, 0, 0U, true);
      frame_base_begin();
      const uint16_t bg_hw = encode_hw_rgb565(bg_c);
      fix.fill(bg_hw);
      const int y = SCREEN_H / 2;
      fast_hline_blend(fix.surf, -4, 16, y, fg_c, 160);
      for (int x = 0; x < 12; ++x) {
        const uint16_t raw = decode_hw_rgb565_raw(fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)]);
        const uint8_t r5 = static_cast<uint8_t>((raw >> 11) & 0x1FU);
        const uint8_t g6 = static_cast<uint8_t>((raw >> 5) & 0x3FU);
        const uint8_t b5 = static_cast<uint8_t>(raw & 0x1FU);
        const UiColor got{static_cast<uint8_t>((r5 << 3) | (r5 >> 2)),
                          static_cast<uint8_t>((g6 << 2) | (g6 >> 4)),
                          static_cast<uint8_t>((b5 << 3) | (b5 >> 2))};
        LATTER_CHECK(got.r > bg_c.r && got.r < fg_c.r);
        LATTER_CHECK(got.g > bg_c.g && got.g < fg_c.g);
        LATTER_CHECK(got.b < bg_c.b && got.b > fg_c.b);
      }
      LATTER_CHECK(fix.pixels[static_cast<size_t>(y) * SCREEN_W + 12U] == bg_hw);
      // Full opacity fast path matches fast_hline exact output
      fast_hline_blend(fix.surf, 20, 10, y, fg_c, 255);
      for (int x = 20; x < 30; ++x) {
        LATTER_CHECK(fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)] == encode_hw_rgb565(fg_c));
      }
    }
  }
}

void test_rotated_fallback_print_and_adaptive_glass_style() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Rotated display (active_frame_buf16() == nullptr) text rendering via fallback_print_fn
  struct MockRotatedDisplay {
    int w{SCREEN_W};
    int h{SCREEN_H};
    int pixel_calls{0};
    int hline_calls{0};
    int min_y{99999};
    int max_y{-1};

    int get_width() const noexcept { return w; }
    int get_height() const noexcept { return h; }
    void draw_pixel_at(int x, int y, UiColor) noexcept {
      if (x >= 0 && x < w && y >= 0 && y < h) {
        ++pixel_calls;
        if (y < min_y) min_y = y;
        if (y > max_y) max_y = y;
      }
    }
    void horizontal_line(int x, int y, int len, UiColor) noexcept {
      if (len > 0 && x >= 0 && x + len <= w && y >= 0 && y < h) {
        ++hline_calls;
        pixel_calls += len;
        if (y < min_y) min_y = y;
        if (y > max_y) max_y = y;
      }
    }
    void vertical_line(int, int, int, UiColor) noexcept {}
  };

  {
    uint16_t *saved_fb = active_frame_buf16();
    active_frame_buf16() = nullptr;
    reset_clip_y_band();
    MockRotatedDisplay rot_disp{};
    Rgb565Surface surf(rot_disp);
    LATTER_CHECK(surf.data == nullptr);
    LATTER_CHECK(surf.fallback_print_fn != nullptr);

    const UiFontView fnt = UiFontView::make_host_font(20);
    fast_print(surf, SCREEN_CX, 60, fnt, UiColor(255, 255, 255), UiTextAlign::CENTER, "Rotated OK");
    LATTER_CHECK(rot_disp.pixel_calls > 0);
    LATTER_CHECK(rot_disp.hline_calls > 0);

    // Clip band enforcement on fallback print
    MockRotatedDisplay clipped_disp{};
    Rgb565Surface clipped_surf(clipped_disp);
    set_clip_y_band(100, 110);
    fast_print(clipped_surf, SCREEN_CX, 105, fnt, UiColor(255, 255, 255), UiTextAlign::CENTER, "Clipped");
    LATTER_CHECK(clipped_disp.pixel_calls > 0);
    LATTER_CHECK(clipped_disp.min_y >= 100 && clipped_disp.max_y <= 110);

    // Fully outside clip band -> zero pixels emitted
    MockRotatedDisplay out_disp{};
    Rgb565Surface out_surf(out_disp);
    fast_print(out_surf, SCREEN_CX, 20, fnt, UiColor(255, 255, 255), UiTextAlign::CENTER, "Offband");
    LATTER_CHECK(out_disp.pixel_calls == 0);

    reset_clip_y_band();
    active_frame_buf16() = saved_fb;
  }

  // 2. 3-way adaptive glass_style (Auto | Clear | Dark) over dark vs bright backdrops
  {
    HostSurfaceFixture fix{};
    const uint8_t saved_gs = persisted_prefs().glass_style;
    const UiColor white_fg(255, 255, 255);
    const UiColor dark_bg(10, 14, 20);
    const UiColor bright_bg(235, 245, 255);
    const uint16_t dark_hw = encode_hw_rgb565(dark_bg);
    const uint16_t bright_hw = encode_hw_rgb565(bright_bg);
    const int bx = std::max(8, SCREEN_CX - 80);
    const int by = std::max(8, SCREEN_CY - 24);
    const int bw = std::min(160, SCREEN_W - 16);
    const int bh = 48;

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

    // Auto with !backdrop_active() -> short-circuits with zero PSRAM scan even over bright pixels
    persisted_prefs().glass_style = static_cast<uint8_t>(GlassStyle::Auto);
    fix.fill(bright_hw);
    LATTER_CHECK(!backdrop_active());
    GlassBackdrop bd{};
    UiColor eff_tint{}, rim_col{};
    int a_top = 0, a_bot = 0, rim_top = 0, rim_bot = 0;
    resolve_styled_glass(bx, by, bw, bh, kChromeGlassTint, kChromeCardBorder,
                         GlassVariant::Clear, white_fg, -1, false,
                         bd, eff_tint, rim_col, a_top, a_bot, rim_top, rim_bot);
    LATTER_CHECK(!bd.valid && bd.sample_count == 0U);
    LATTER_CHECK(a_top == kGlassClearAlphaMaxQ8 && a_bot == kGlassAlphaMinQ8);
    const GlassBackdrop mean_off = sample_glass_mean(bx, by, bw, bh);
    LATTER_CHECK(!mean_off.valid && mean_off.sample_count == 0U);

    // Auto over active dark backdrop -> samples bounded pixels and stays crisp airy Clear
    fix.fill(dark_hw);
    backdrop_active() = true;
    resolve_styled_glass(bx, by, bw, bh, kChromeGlassTint, kChromeCardBorder,
                         GlassVariant::Clear, white_fg, -1, false,
                         bd, eff_tint, rim_col, a_top, a_bot, rim_top, rim_bot);
    LATTER_CHECK(bd.valid && bd.sample_count > 0U && bd.sample_count <= 200U);
    LATTER_CHECK(a_top == kGlassClearAlphaMaxQ8 && a_bot == kGlassAlphaMinQ8);

    // Wide card sample budget check (independent step_x / step_y keeps S3 PSRAM reads <= 192)
    const int wide_w = std::min(layout().max_content_w(), SCREEN_W - 8);
    const GlassBackdrop wide_bd = sample_glass_backdrop((SCREEN_W - wide_w) / 2, by, wide_w, 44);
    LATTER_CHECK(wide_bd.valid && wide_bd.sample_count > 0U && wide_bd.sample_count <= 192U);

    // Auto over active bright backdrop -> smoothly darkens and achieves >= 4.5:1 WCAG AA contrast
    fix.fill(bright_hw);
    backdrop_active() = true;
    resolve_styled_glass(bx, by, bw, bh, kChromeGlassTint, kChromeCardBorder,
                         GlassVariant::Clear, white_fg, -1, false,
                         bd, eff_tint, rim_col, a_top, a_bot, rim_top, rim_bot);
    LATTER_CHECK(bd.valid && bd.sample_count > 0U && bd.sample_count <= 200U);
    LATTER_CHECK(a_top > kGlassClearAlphaMaxQ8 && a_bot > kGlassClearAlphaQ8);
    const float fg_lum = relative_luminance(white_fg);
    LATTER_CHECK(contrast_ratio(fg_lum, relative_luminance(mix_color_q8(bright_bg, eff_tint, a_top))) >= 4.5f);
    LATTER_CHECK(contrast_ratio(fg_lum, relative_luminance(mix_color_q8(bright_bg, eff_tint, a_bot))) >= 4.5f);
    render_card_box(fix.surf, bx, by, bw, bh, kChromeGlassTint, kChromeCardBorder, kRadiusCardPx(),
                    GlassVariant::Clear, white_fg);
    const UiColor auto_rendered = decode_px(fix.pixels[static_cast<size_t>(by + bh / 2) * SCREEN_W + (bx + bw / 2)]);
    LATTER_CHECK(contrast_ratio(fg_lum, relative_luminance(auto_rendered)) >= 4.5f);

    // Clear over active bright backdrop -> stays airy Clear (zero darkening)
    persisted_prefs().glass_style = static_cast<uint8_t>(GlassStyle::Clear);
    fix.fill(bright_hw);
    backdrop_active() = true;
    resolve_styled_glass(bx, by, bw, bh, kChromeGlassTint, kChromeCardBorder,
                         GlassVariant::Clear, white_fg, -1, false,
                         bd, eff_tint, rim_col, a_top, a_bot, rim_top, rim_bot);
    LATTER_CHECK(a_top == kGlassClearAlphaMaxQ8 && a_bot == kGlassAlphaMinQ8);

    // Dark over active bright backdrop -> ReadableDark with >= 4.5:1 WCAG AA contrast
    persisted_prefs().glass_style = static_cast<uint8_t>(GlassStyle::Dark);
    fix.fill(bright_hw);
    backdrop_active() = true;
    resolve_styled_glass(bx, by, bw, bh, kChromeGlassTint, kChromeCardBorder,
                         GlassVariant::Clear, white_fg, -1, false,
                         bd, eff_tint, rim_col, a_top, a_bot, rim_top, rim_bot);
    LATTER_CHECK(a_top >= kGlassReadableAlphaMinQ8 && a_bot >= 200);
    render_card_box(fix.surf, bx, by, bw, bh, kChromeGlassTint, kChromeCardBorder, kRadiusCardPx(),
                    GlassVariant::Clear, white_fg);
    const UiColor dark_rendered = decode_px(fix.pixels[static_cast<size_t>(by + bh / 2) * SCREEN_W + (bx + bw / 2)]);
    LATTER_CHECK(contrast_ratio(fg_lum, relative_luminance(dark_rendered)) >= 4.5f);

    persisted_prefs().glass_style = saved_gs;
  }

  // 3. Camera scanline blitter scales cleanly across wide landscape widths and marks backdrop_active()
  {
    HostSurfaceFixture fix{};
    fix.fill(0U);
    LATTER_CHECK(!backdrop_active());
    const uint16_t src_px[4] = {0xF800U, 0x07E0U, 0x001FU, 0xFFFFU};
    const CameraRect vp{0, 0, SCREEN_W, SCREEN_H};
    LATTER_CHECK(blit_rgb565_fitted_frame(fix.surf, src_px, 2, 2, vp, /*fill=*/true, /*clip_round_bezel=*/false));
    LATTER_CHECK(backdrop_active());
    const uint16_t right_px = fix.pixels[static_cast<size_t>(SCREEN_CY) * SCREEN_W + static_cast<size_t>(SCREEN_W - 2)];
    LATTER_CHECK(right_px != 0U);

    // Non-round displays must ignore clip_round_bezel and still fill corners cleanly.
    fix.fill(0U);
    backdrop_active() = false;
    LATTER_CHECK(blit_rgb565_fitted_frame(fix.surf, src_px, 2, 2, vp, /*fill=*/true, /*clip_round_bezel=*/true));
    LATTER_CHECK(backdrop_active());
#if !LATTER_ROUND_DISPLAY
    LATTER_CHECK(fix.pixels[0] != 0U);
    LATTER_CHECK(fix.pixels[static_cast<size_t>(SCREEN_H - 1) * SCREEN_W + static_cast<size_t>(SCREEN_W - 1)] != 0U);
#endif
    evict_registered_psram_caches();
  }

  // 4. Rendered Home Activity Card & Camera Single Action Pills hit-rect alignment (zero landscape crush)
  {
    HostSurfaceFixture fix{};
    populate_rich_host_state(fix.ctx);
    auto &rs = runtime_state();
    // Add 3+ active items so the Activity Card renders with the [v] expand column.
    rs.stopwatch.running = true;
    rs.stopwatch.start_time_ms = 10000U;
    rs.timers.slots[0].running = true;
    rs.timers.slots[0].remaining_sec = 95;
    rs.timers.slots[0].duration_sec = 120;
    rs.timers.slots[0].target_ms = fix.ctx.now_ms + 95000U;
    rs.timers.slots[1].running = true;
    rs.timers.slots[1].remaining_sec = 240;
    rs.timers.slots[1].duration_sec = 300;
    rs.timers.slots[1].target_ms = fix.ctx.now_ms + 240000U;
    rs.nav.gui_page = PageId::HOME;
    rs.nav.home_subpage = 0;

    fix.fill(0U);
    frame_hits().clear();
    render_home_page(fix.surf, fix.ctx);
    const HitRegion *row0 = frame_hits().find_by_id(WidgetId::HOME_ACT_ROW_0);
    const HitRegion *act0 = frame_hits().find_by_id(WidgetId::HOME_ACT_ACTION_0);
    const HitRegion *exp = frame_hits().find_by_id(WidgetId::HOME_ACT_EXPAND);
    LATTER_CHECK(row0 != nullptr && act0 != nullptr && exp != nullptr);
    const int row0_w = row0->x1 - row0->x0 + 1;
    const int act0_w = act0->x1 - act0->x0 + 1;
    const int exp_w = exp->x1 - exp->x0 + 1;
    LATTER_CHECK(act0_w == dp_px(56) && exp_w == dp_px(52));
    LATTER_CHECK(row0->x1 + 1 == act0->x0 && act0->x1 + 1 == exp->x0);
    LATTER_CHECK(row0_w + act0_w + exp_w == layout().home_activity_w());
    const int text_avail = row0_w - dp_px(48) - dp_px(8);
    LATTER_CHECK(text_avail >= ((SCREEN_W >= 466) ? dp_px(148) : 100));

    // Camera Single HUD with 4 configured actions (Listen / Talk / Reply / Unlock)
    rs.nav.gui_page = PageId::CAMERAS;
    rs.cameras.tab = CamerasTab::SINGLE;
    rs.cameras.hud_active = true;
    rs.cameras.quick_reply_open = false;
    fix.fill(0U);
    frame_hits().clear();
    render_cameras_page(fix.surf, fix.ctx);
    const uint16_t cam_wids[4] = {
        WidgetId::CAM_LISTEN_BTN, WidgetId::CAM_PTT_BTN,
        WidgetId::CAM_REPLY_MENU_BTN, WidgetId::CAM_UNLOCK_BTN,
    };
    const HitRegion *prev_pill = nullptr;
    int pill_found = 0;
    for (uint16_t wid : cam_wids) {
      const HitRegion *reg = frame_hits().find_by_id(wid);
      if (reg == nullptr) continue;
      ++pill_found;
      const int pw = reg->x1 - reg->x0 + 1;
      const int ph_padded = (reg->y1 - reg->y0 + 1) + 2 * static_cast<int>(reg->hit_pad);
      LATTER_CHECK(reg->x0 >= 0 && reg->x1 < SCREEN_W);
      LATTER_CHECK(pw >= std::max(64, dp_px(64)));
      LATTER_CHECK(ph_padded >= layout().min_hit_px());
      if (prev_pill != nullptr) {
        LATTER_CHECK(prev_pill->x1 < reg->x0);
      }
      prev_pill = reg;
    }
    LATTER_CHECK(pill_found >= 2);
    evict_registered_psram_caches();
  }
}

void test_rodata_lut_spans_blend_glass_and_clipped_pill() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Flash .rodata srgb_linear_lut() matches exact IEC 61966-2-1 formula across [0..255].
  {
    const float *lut = srgb_linear_lut();
    LATTER_CHECK(lut != nullptr);
    for (int i = 0; i < 256; ++i) {
      const float c = static_cast<float>(i) / 255.0f;
      const float ref = (c <= 0.04045f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
      LATTER_CHECK(std::fabs(lut[i] - ref) <= 1e-5f);
    }
  }

  HostSurfaceFixture fix{};
  auto decode_ch = [](uint16_t raw, int &r, int &g, int &b) {
    const int r5 = (raw >> 11) & 0x1F;
    const int g6 = (raw >> 5) & 0x3F;
    const int b5 = raw & 0x1F;
    r = (r5 << 3) | (r5 >> 2);
    g = (g6 << 2) | (g6 >> 4);
    b = (b5 << 3) | (b5 >> 2);
  };

  // 2. Unrolled fast_hline / fast_hline_dither alignment + sentinel safety across widths 1..33.
  {
    const uint16_t bg_hw = encode_hw_rgb565(UiColor{12, 24, 36});
    const UiColor fg{210, 130, 50};
    const uint16_t fg_hw = encode_hw_rgb565(fg);
    for (int x0 : {1, 2, 3, 4}) {
      for (int w = 1; w <= 33; ++w) {
        fix.fill(bg_hw);
        const int y = 20;
        fast_hline(fix.surf, x0, y, w, fg);
        const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
        LATTER_CHECK(fix.pixels[row + static_cast<size_t>(x0 - 1)] == bg_hw);
        LATTER_CHECK(fix.pixels[row + static_cast<size_t>(x0 + w)] == bg_hw);
        for (int x = x0; x < x0 + w; ++x) {
          LATTER_CHECK(fix.pixels[row + static_cast<size_t>(x)] == fg_hw);
        }

        fix.fill(bg_hw);
        fast_hline_dither(fix.surf, x0, y, w, 180U << 8, 90U << 8, 220U << 8);
        LATTER_CHECK(fix.pixels[row + static_cast<size_t>(x0 - 1)] == bg_hw);
        LATTER_CHECK(fix.pixels[row + static_cast<size_t>(x0 + w)] == bg_hw);
        const uint8_t *th = kBayer4[y & 3];
        uint32_t mr88 = 180U << 8, mg88 = 90U << 8, mb88 = 220U << 8;
        map_panel_color_q88(mr88, mg88, mb88);
        for (int x = x0; x < x0 + w; ++x) {
          const uint16_t ref_px = encode_hw_rgb565_raw(dither_rgb565(mr88, mg88, mb88, th[x & 3]));
          LATTER_CHECK(fix.pixels[row + static_cast<size_t>(x)] == ref_px);
        }
      }
    }
  }

  // 3. fast_pixel_blend Q8 shift matches exact /255 reference within +/-1 RGB565 quantization step.
  {
    const UiColor bg{40, 100, 200};
    const UiColor fg{220, 40, 90};
    const UiColor mfg = map_panel_color(fg);
    const uint16_t bg_hw = encode_hw_rgb565(bg);
    const int saved_endian = active_frame_endian_mode();
    active_frame_endian_mode() = 1;
    fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, 1);
    for (int a : {0, 1, 64, 128, 192, 254, 255}) {
      fix.fill(bg_hw);
      fast_pixel_blend(fix.surf, 16, 16, fg, a);
      const uint16_t got_raw = decode_hw_rgb565_raw(
          fix.pixels[16U * static_cast<size_t>(SCREEN_W) + 16U]);
      int gr = 0, gg = 0, gb = 0;
      decode_ch(got_raw, gr, gg, gb);
      int bdr = 0, bdg = 0, bdb = 0;
      decode_ch(decode_hw_rgb565_raw(bg_hw), bdr, bdg, bdb);
      const UiColor ref{
          static_cast<uint8_t>(bdr + (((static_cast<int>(mfg.r) - bdr) * a + 127) / 255)),
          static_cast<uint8_t>(bdg + (((static_cast<int>(mfg.g) - bdg) * a + 127) / 255)),
          static_cast<uint8_t>(bdb + (((static_cast<int>(mfg.b) - bdb) * a + 127) / 255)),
      };
      int rr = 0, rg = 0, rb = 0;
      decode_ch(decode_hw_rgb565_raw(encode_hw_rgb565_unmapped(ref)), rr, rg, rb);
      LATTER_CHECK(std::abs(gr - rr) <= 8);
      LATTER_CHECK(std::abs(gg - rg) <= 4);
      LATTER_CHECK(std::abs(gb - rb) <= 8);
    }
    active_frame_endian_mode() = saved_endian;
  }

  // 4. fill_round_rect_glass(hole=1) renders vertical rim pixels on straight middle rows & leaves interior untouched.
  {
    const uint16_t bg_hw = encode_hw_rgb565(UiColor{18, 24, 34});
    const UiColor rim_c{240, 245, 255};
    const int rx = 40, ry = 40, rw = 64, rh = 44;
    const int saved_endian = active_frame_endian_mode();
    for (int mode : {1, 2, 3, 4}) {
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
      fix.fill(bg_hw);
      dirty_band() = DirtyBandTracker{};
      (void)dirty_band().begin_frame(PageId::HOME, 0, 0U, true);
      frame_base_begin();
      fill_round_rect_glass(fix.surf, rx, ry, rw, rh, 10.0f, rim_c, 160, 120, 1);
      const int mid_y = ry + rh / 2;
      const size_t row = static_cast<size_t>(mid_y) * static_cast<size_t>(SCREEN_W);
      LATTER_CHECK(fix.pixels[row + static_cast<size_t>(rx)] != bg_hw);
      LATTER_CHECK(fix.pixels[row + static_cast<size_t>(rx + rw - 1)] != bg_hw);
      LATTER_CHECK(fix.pixels[row + static_cast<size_t>(rx + 2)] == bg_hw);
      LATTER_CHECK(fix.pixels[row + static_cast<size_t>(rx + rw / 2)] == bg_hw);
      LATTER_CHECK(fix.pixels[row + static_cast<size_t>(rx + rw - 3)] == bg_hw);
    }
    active_frame_endian_mode() = saved_endian;
    fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, 1);
  }

  // 4b. Wide fill_round_rect_glass(hole=0) vertical gradient parity across endian modes & host PPA stub guard.
  {
    const uint16_t bg_hw = encode_hw_rgb565(UiColor{30, 50, 80});
    const UiColor tint_c{18, 22, 30};
    const int rw = std::min(SCREEN_W - 40, 600);
    const int rx = (SCREEN_W - rw) / 2;
    const int ry = 48;
    const int rh = 76;
    const int saved_endian = active_frame_endian_mode();
    for (int mode : {1, 2, 3, 4}) {
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
      const uint16_t m_bg = encode_hw_rgb565(UiColor{30, 50, 80});
      fix.fill(m_bg);
      dirty_band() = DirtyBandTracker{};
      (void)dirty_band().begin_frame(PageId::HOME, 0, 0U, true);
      frame_base_begin();
      fill_round_rect_glass(fix.surf, rx, ry, rw, rh, 18.0f, tint_c, 116, 96, 0);
      const uint16_t top_px = fix.pixels[static_cast<size_t>(ry + 2) * SCREEN_W + static_cast<size_t>(SCREEN_CX)];
      const uint16_t mid_px = fix.pixels[static_cast<size_t>(ry + rh / 2) * SCREEN_W + static_cast<size_t>(SCREEN_CX)];
      const uint16_t bot_px = fix.pixels[static_cast<size_t>(ry + rh - 3) * SCREEN_W + static_cast<size_t>(SCREEN_CX)];
      LATTER_CHECK(top_px != m_bg && mid_px != m_bg && bot_px != m_bg);
      LATTER_CHECK(fix.pixels[static_cast<size_t>(ry) * SCREEN_W + static_cast<size_t>(rx)] == m_bg);
    }
    LATTER_CHECK(!ppa_blend_uniform_dim_rgb565(fix.pixels.data(), fix.pixels.data(), SCREEN_W, SCREEN_H, 96));
    active_frame_endian_mode() = saved_endian;
    fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, 1);
    fix.fill(bg_hw);
  }

  // 5. Clipped-out ui::action_pill skips drawing while still registering its FrameHitTable region.
  {
    const uint16_t bg_hw = encode_hw_rgb565(UiColor{10, 12, 16});
    fix.fill(bg_hw);
    frame_hits().clear();
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::MUSIC, 3, 0U, false);
    frame_base_begin();
    set_clip_y_band(0, 60);
    const int pill_y_mid = SCREEN_H - 48;
    ui::action_pill(fix.surf, 40, 120, pill_y_mid, 36, ui::chrome_card_brd_off(), ui::chrome_card_bg_off(),
                    "Test", fix.ctx.col_white, fix.ctx.font_small, WidgetId::MUSIC_VOL_MUTE_BTN,
                    kHitTap, 0, 48, "mdi:volume-mute");
    const HitRegion *hit = frame_hits().hit_test(100, pill_y_mid, kHitTap);
    LATTER_CHECK(hit != nullptr && hit->widget_id == WidgetId::MUSIC_VOL_MUTE_BTN);
    LATTER_CHECK(fix.pixels[static_cast<size_t>(pill_y_mid) * static_cast<size_t>(SCREEN_W) + 100U] == bg_hw);
    reset_clip_y_band();
  }

  // 6. Rimmed glass 1-pass parity, smart backdrop sample skip, shadow_print/fast_print_alpha, wrap_text_lines.
  {
    const UiColor bg_c{24, 38, 62};
    const UiColor rim_c{210, 224, 248};
    const UiColor fill_c{18, 22, 32};
    const int saved_endian = active_frame_endian_mode();
    for (int mode : {1, 2, 3, 4}) {
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
      const uint16_t bg_hw = encode_hw_rgb565(bg_c);
      struct Shape {
        int x, y, w, h;
        float rad, rad_in;
      };
      const Shape shapes[] = {
          {36, 40, 140, 56, 14.0f, 12.6f},
          {60, 110, 52, 52, 26.0f, 24.6f},
      };
      for (const Shape &sh : shapes) {
        fix.fill(bg_hw);
        dirty_band() = DirtyBandTracker{};
        (void)dirty_band().begin_frame(PageId::HOME, 0, 0U, true);
        frame_base_begin();
        fill_round_rect_glass(fix.surf, sh.x, sh.y, sh.w, sh.h, sh.rad, rim_c, 150, 90, 1);
        fill_round_rect_glass(fix.surf, sh.x + 1, sh.y + 1, sh.w - 2, sh.h - 2, sh.rad_in, fill_c, 116, 84, 0);
        const std::vector<uint16_t> two_pass = fix.pixels;

        fix.fill(bg_hw);
        frame_base_begin();
        fill_round_rect_glass_rimmed(fix.surf, sh.x, sh.y, sh.w, sh.h, sh.rad, rim_c, 150, 90, fill_c, 116, 84, sh.rad_in);
        LATTER_CHECK(fix.pixels == two_pass);
      }

      // shadow_print (single + double_shadow) & fast_print_alpha miss->hit parity across endian modes
      fix.fill(bg_hw);
      ui::shadow_print(fix.surf, SCREEN_CX, 64, fix.ctx.font_small, fix.ctx.col_white, UiTextAlign::CENTER,
                       "Living Room Audio S3", true);
      const std::vector<uint16_t> shadow_miss = fix.pixels;
      LATTER_CHECK(shadow_miss != std::vector<uint16_t>(shadow_miss.size(), bg_hw));
      fix.fill(bg_hw);
      ui::shadow_print(fix.surf, SCREEN_CX, 64, fix.ctx.font_small, fix.ctx.col_white, UiTextAlign::CENTER,
                       "Living Room Audio S3", true);
      LATTER_CHECK(fix.pixels == shadow_miss);

      fix.fill(bg_hw);
      fast_print_alpha(fix.surf, SCREEN_CX, 96, fix.ctx.font_small, fix.ctx.col_white, UiTextAlign::CENTER,
                       "Dimmed Subline S3", 180);
      const std::vector<uint16_t> alpha_miss = fix.pixels;
      LATTER_CHECK(alpha_miss != std::vector<uint16_t>(alpha_miss.size(), bg_hw));
      fix.fill(bg_hw);
      fast_print_alpha(fix.surf, SCREEN_CX, 96, fix.ctx.font_small, fix.ctx.col_white, UiTextAlign::CENTER,
                       "Dimmed Subline S3", 180);
      LATTER_CHECK(fix.pixels == alpha_miss);

      // glow_print (symmetrical flat lunar halo + backdrop shadow) miss->hit parity across endian modes
      fix.fill(bg_hw);
      ui::glow_print(fix.surf, SCREEN_CX, 128, fix.ctx.font_small, kChromeNightBlue, kChromeNightGlow, 72,
                     UiTextAlign::CENTER, "54 Clear Night", true);
      const std::vector<uint16_t> glow_miss = fix.pixels;
      LATTER_CHECK(glow_miss != std::vector<uint16_t>(glow_miss.size(), bg_hw));
      fix.fill(bg_hw);
      ui::glow_print(fix.surf, SCREEN_CX, 128, fix.ctx.font_small, kChromeNightBlue, kChromeNightGlow, 72,
                     UiTextAlign::CENTER, "54 Clear Night", true);
      LATTER_CHECK(fix.pixels == glow_miss);

      // On solid black, glow_print illuminates surrounding halo pixels beyond shadow_print.
      fix.fill(0U);
      ui::shadow_print(fix.surf, SCREEN_CX, 128, fix.ctx.font_small, kChromeNightBlue, UiTextAlign::CENTER,
                       "54 Clear Night", false);
      const std::vector<uint16_t> black_shadow = fix.pixels;
      fix.fill(0U);
      ui::glow_print(fix.surf, SCREEN_CX, 128, fix.ctx.font_small, kChromeNightBlue, kChromeNightGlow, 72,
                     UiTextAlign::CENTER, "54 Clear Night", false);
      LATTER_CHECK(fix.pixels != black_shadow);
    }
    active_frame_endian_mode() = saved_endian;
    fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, 1);

    // Smart backdrop sample skip when dimmed art already guarantees >= 5.0:1 WCAG contrast
    const uint8_t saved_gs = persisted_prefs().glass_style;
    persisted_prefs().glass_style = static_cast<uint8_t>(GlassStyle::Auto);
    fix.fill(encode_hw_rgb565(UiColor{230, 235, 240}));
    frame_base_begin();
    backdrop_active() = true;
    backdrop_max_lum_q8() = 64;
    GlassBackdrop bd{};
    UiColor eff_tint{}, rim_col{};
    int a_top = 0, a_bot = 0, rim_top = 0, rim_bot = 0;
    resolve_styled_glass(30, 40, 120, 48, kChromeGlassTint, kChromeCardBorder,
                         GlassVariant::Clear, fix.ctx.col_white, -1, false,
                         bd, eff_tint, rim_col, a_top, a_bot, rim_top, rim_bot);
    LATTER_CHECK(!bd.valid && bd.sample_count == 0U);
    LATTER_CHECK(a_top == kGlassClearAlphaMaxQ8 && a_bot == kGlassAlphaMinQ8);

    backdrop_max_lum_q8() = 256;
    resolve_styled_glass(30, 40, 120, 48, kChromeGlassTint, kChromeCardBorder,
                         GlassVariant::Clear, fix.ctx.col_white, -1, false,
                         bd, eff_tint, rim_col, a_top, a_bot, rim_top, rim_bot);
    LATTER_CHECK(bd.valid && bd.sample_count > 0U && bd.sample_count <= 48U);
    LATTER_CHECK(a_top > kGlassClearAlphaMaxQ8);
    persisted_prefs().glass_style = saved_gs;

    // O(N) wrap_text_lines: single-line fast path, word wrap, explicit newline, max_lines ellipsis
    std::string lines[4];
    LATTER_CHECK(ui::wrap_text_lines("Short", 240, fix.ctx.font_small, lines, 4) == 1);
    LATTER_CHECK(lines[0] == "Short");
    LATTER_CHECK(ui::wrap_text_lines("Line one\nLine two", 240, fix.ctx.font_small, lines, 4) == 2);
    LATTER_CHECK(lines[0] == "Line one" && lines[1] == "Line two");
    LATTER_CHECK(ui::wrap_text_lines("Alpha Beta Gamma Delta Epsilon Zeta Eta Theta", 110, fix.ctx.font_small, lines, 2) == 2);
    LATTER_CHECK(lines[1].size() >= 2U && lines[1].substr(lines[1].size() - 2U) == "..");
    int w0 = 0, w1 = 0, xo = 0, b = 0, h = 0;
    fix.ctx.font_small->measure(lines[0].c_str(), &w0, &xo, &b, &h);
    fix.ctx.font_small->measure(lines[1].c_str(), &w1, &xo, &b, &h);
    LATTER_CHECK(w0 <= 110 && w1 <= 110);
  }
}

void test_ips_color_compensation_and_bake_lut_d091() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Neutral invariance across all 256 8-bit grays and all 32 RGB565 gray levels.
  for (int v = 0; v < 256; ++v) {
    const UiColor g{static_cast<uint8_t>(v), static_cast<uint8_t>(v), static_cast<uint8_t>(v)};
    LATTER_CHECK(map_panel_color_ips(g) == g);
    uint32_t r88 = static_cast<uint32_t>(v) << 8;
    uint32_t g88 = static_cast<uint32_t>(v) << 8;
    uint32_t b88 = static_cast<uint32_t>(v) << 8;
    map_panel_color_ips_q88(r88, g88, b88);
    LATTER_CHECK(r88 == (static_cast<uint32_t>(v) << 8));
    LATTER_CHECK(g88 == (static_cast<uint32_t>(v) << 8));
    LATTER_CHECK(b88 == (static_cast<uint32_t>(v) << 8));
  }
  for (int k = 0; k < 32; ++k) {
    const uint16_t raw_a = static_cast<uint16_t>((k << 11) | ((k * 2) << 5) | k);
    const uint16_t raw_b = static_cast<uint16_t>((k << 11) | (std::min(63, k * 2 + (k >= 16 ? 1 : 0)) << 5) | k);
    LATTER_CHECK(map_panel_rgb565_ips(raw_a) == raw_a);
    LATTER_CHECK(map_panel_rgb565_ips(raw_b) == raw_b);
  }
  LATTER_CHECK(map_panel_rgb565_ips(0x0000U) == 0x0000U);
  LATTER_CHECK(map_panel_rgb565_ips(0xFFFFU) == 0xFFFFU);
  LATTER_CHECK(map_panel_rgb565_ips(0xF800U) == 0xF800U);
  LATTER_CHECK(map_panel_rgb565_ips(0x07E0U) == 0x07E0U);
  LATTER_CHECK(map_panel_rgb565_ips(0x001FU) == 0x001FU);

  // 2. Low-chroma IPS dark glass/card surfaces stay within +/-2 LSB (no backlight-bleed crush).
  for (UiColor surf : {UiColor{27, 33, 44}, UiColor{26, 33, 42}, UiColor{19, 24, 31}}) {
    const UiColor m = map_panel_color_ips(surf);
    LATTER_CHECK(std::abs(static_cast<int>(m.r) - static_cast<int>(surf.r)) <= 2);
    LATTER_CHECK(std::abs(static_cast<int>(m.g) - static_cast<int>(surf.g)) <= 2);
    LATTER_CHECK(std::abs(static_cast<int>(m.b) - static_cast<int>(surf.b)) <= 2);
  }

  // 3. Daytime gold gains chroma and trims pale-lemon green/blue on IPS; AMOLED build is exact identity.
  const UiColor day_gold_ips = map_panel_color_ips(kChromeDayGold);
  LATTER_CHECK(day_gold_ips.r == 255U);
  LATTER_CHECK(day_gold_ips.g < kChromeDayGold.g);
  LATTER_CHECK(day_gold_ips.b < kChromeDayGold.b);
  const UiColor night_blue_ips = map_panel_color_ips(kChromeNightBlue);
  LATTER_CHECK(night_blue_ips.b == 255U);
  LATTER_CHECK(night_blue_ips.r < kChromeNightBlue.r);
  LATTER_CHECK((static_cast<int>(night_blue_ips.b) - static_cast<int>(night_blue_ips.r)) >
               (static_cast<int>(kChromeNightBlue.b) - static_cast<int>(kChromeNightBlue.r)));
  {
    uint32_t r88 = static_cast<uint32_t>(kChromeDayGold.r) << 8;
    uint32_t g88 = static_cast<uint32_t>(kChromeDayGold.g) << 8;
    uint32_t b88 = static_cast<uint32_t>(kChromeDayGold.b) << 8;
    map_panel_color_ips_q88(r88, g88, b88);
    LATTER_CHECK(static_cast<int>(r88 >> 8) == static_cast<int>(day_gold_ips.r));
    LATTER_CHECK(std::abs(static_cast<int>(g88 >> 8) - static_cast<int>(day_gold_ips.g)) <= 1);
    LATTER_CHECK(std::abs(static_cast<int>(b88 >> 8) - static_cast<int>(day_gold_ips.b)) <= 1);
  }
#if LATTER_PANEL_IPS
  LATTER_CHECK(map_panel_color(kChromeDayGold) == day_gold_ips);
  LATTER_CHECK(map_panel_rgb565(0xFDA7U) == map_panel_rgb565_ips(0xFDA7U));
#else
  LATTER_CHECK(map_panel_color(kChromeDayGold) == kChromeDayGold);
  LATTER_CHECK(map_panel_rgb565(0xFDA7U) == 0xFDA7U);
#endif

  // 4. AA-edge / solid-fill parity across fast_hline, fast_pixel_blend(a=255), and fast_print.
  {
    HostSurfaceFixture fix{};
    const UiColor fg = kChromeDayGold;
    const uint16_t want_hw = encode_hw_rgb565(fg);
    fix.fill(0U);
    fast_hline(fix.surf, 20, 20, 8, fg);
    fast_pixel_blend(fix.surf, 20, 21, fg, 255);
    static constexpr uint8_t kSolid2x2[1] = {0xFFU};
    static int kDummyFont = 0;
    UiFontView fv{};
    fv.handle = &kDummyFont;
    fv.bpp = 2U;
    fv.height = 2;
    fv.baseline = 2;
    fv.find_glyph_fn = +[](const void *, uint32_t, UiGlyphData &g) -> bool {
      g = {kSolid2x2, 0, 0, 2, 2, 2};
      return true;
    };
    fast_print(fix.surf, 20, 22, fv, fg, UiTextAlign::TOP_LEFT, "X");
    LATTER_CHECK(fix.pixels[20U * static_cast<size_t>(SCREEN_W) + 20U] == want_hw);
    LATTER_CHECK(fix.pixels[21U * static_cast<size_t>(SCREEN_W) + 20U] == want_hw);
    LATTER_CHECK(fix.pixels[22U * static_cast<size_t>(SCREEN_W) + 20U] == want_hw);
  }

  // 5. Standard-framed album art grades interior via bake-time LUT without double-mapping 1 px borders,
  //    and survives PSRAM eviction + lazy LUT rebuild cleanly across endian modes.
  {
    HostSurfaceFixture fix{};
    const uint16_t raw_gold = static_cast<uint16_t>(((255U & 0xF8U) << 8) | ((198U & 0xFCU) << 3) | (58U >> 3));
    std::vector<uint16_t> src(64U * 64U, raw_gold);
    const ArtImageView view{src.data(), 64, 64};
    const ArtRect r = art_standard_rect(SCREEN_CX, 64, 64, false, false);
    for (int mode : {1, 2, 3, 4}) {
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
      art_canvas_drop_all();
      evict_registered_psram_caches();
      fix.fill(0U);
      dirty_band() = DirtyBandTracker{};
      (void)dirty_band().begin_frame(PageId::MUSIC, 0, 0U, true);
      frame_base_begin();
      LATTER_CHECK(render_album_art_canvas_view(
          fix.surf, view, SCREEN_CX, /*is_standard=*/true, /*is_letterbox=*/false,
          /*apply_scrim=*/false, /*show_metadata=*/false, /*dim_level=*/0));
      const size_t mid_idx = static_cast<size_t>(r.y0 + r.h / 2) * static_cast<size_t>(SCREEN_W) +
                             static_cast<size_t>(r.x0 + r.w / 2);
      const uint16_t want_art = encode_hw_rgb565_raw(map_panel_rgb565(raw_gold));
      LATTER_CHECK(fix.pixels[mid_idx] == want_art);
      const size_t top_brd_idx = static_cast<size_t>(r.y0 - 1) * static_cast<size_t>(SCREEN_W) +
                                 static_cast<size_t>(r.x0 + r.w / 2);
      LATTER_CHECK(fix.pixels[top_brd_idx] == encode_hw_rgb565(UiColor{88, 102, 124}));
    }
    art_canvas_drop_all();
    evict_registered_psram_caches();
  }

  // 6. Ambient Clock screensaver renders enlarged digits in col_slate and date line in active
  //    theme_primary (not hardcoded steel blue), and invalidates idle signature on theme change.
  {
    HostSurfaceFixture fix{};
    static constexpr uint8_t kSolid2x2[1] = {0xFFU};
    static int kAmbDummyFont = 0;
    UiFontView fv{};
    fv.handle = &kAmbDummyFont;
    fv.bpp = 2U;
    fv.height = 2;
    fv.baseline = 2;
    fv.find_glyph_fn = +[](const void *, uint32_t, UiGlyphData &g) -> bool {
      g = {kSolid2x2, 0, 0, 2, 2, 2};
      return true;
    };
    fix.ctx.font_ambient_time = fv;
    fix.ctx.font_ambient_date = fv;
    const UiColor custom_green{66, 116, 83};
    const UiColor custom_amber{232, 130, 58};
    fix.ctx.theme_primary = custom_green;

    auto &rs = runtime_state();
    const int prev_pwr = rs.nav.display_power_state;
    const uint8_t prev_ss_style = persisted_prefs().screensaver_style;
    rs.nav.display_power_state = 1;
    persisted_prefs().screensaver_style = 0U;  // "clock_face"
    const uint32_t sig_green = compute_idle_state_signature(fix.ctx);
    fix.ctx.theme_primary = custom_amber;
    const uint32_t sig_amber = compute_idle_state_signature(fix.ctx);
    persisted_prefs().screensaver_style = prev_ss_style;
    LATTER_CHECK(sig_green != sig_amber);

    SystemTakeoverState st{};
    st.cx = fix.ctx.cx;
    st.cy = fix.ctx.cy;
    st.now_ms = fix.ctx.now_ms;
    st.col_white = fix.ctx.col_white;
    st.col_slate = fix.ctx.col_slate;
    st.theme_primary = custom_amber;
    st.screensaver_style_opt = "clock_face";
    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::HOME, 0, (1U << 3), true);
    frame_base_begin();
    render_docked_screensaver(fix.surf, fix.ctx, st);

    const uint16_t want_time = encode_hw_rgb565(st.col_slate);
    const uint16_t want_date = encode_hw_rgb565(custom_amber);
    const uint16_t banned_steel = encode_hw_rgb565(kChromePipInactive);
    int time_px_cnt = 0, date_px_cnt = 0, steel_px_cnt = 0;
    for (uint16_t px : fix.pixels) {
      if (px == want_time) ++time_px_cnt;
      if (px == want_date) ++date_px_cnt;
      if (px == banned_steel) ++steel_px_cnt;
    }
    LATTER_CHECK(time_px_cnt > 0 && date_px_cnt > 0 && steel_px_cnt == 0);
    rs.nav.display_power_state = prev_pwr;
  }
}

void test_d114_control_tile_grid_and_time_overhaul_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  populate_rich_host_state(fix.ctx);
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();

  // 1. Time Clock: custom label replaces TIME header, local-only omits Date, tabular :SS zero-jitter across 09->10->21
  copy_bounded_cstr(prefs.local_clock_label, "Home Studio");
  prefs.show_utc_clock = false;
  prefs.world_clocks_spec[0] = '\0';
  rs.nav.gui_page = PageId::TIME;
  rs.nav.time_subpage = TimeSubpage::CLOCK;
  auto measure_main_time_x0 = [&](int sec) -> int {
    fix.ctx.now.hour = 14;
    fix.ctx.now.minute = 25;
    fix.ctx.now.second = static_cast<uint8_t>(sec);
    render_page_full_and_check(fix, PageId::TIME, "Time Clock tabular seconds");
    const int y0 = SCREEN_H / 4;
    const int y1 = (SCREEN_H * 65) / 100;
    for (int x = 16; x < SCREEN_W / 2; ++x) {
      for (int y = y0; y < y1; ++y) {
        if (fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)] == 0xFFFFU) {
          return x;
        }
      }
    }
    return -1;
  };
  const int x_09 = measure_main_time_x0(9);
  const int x_10 = measure_main_time_x0(10);
  const int x_21 = measure_main_time_x0(21);
  LATTER_CHECK(x_09 > 0 && x_09 == x_10 && x_10 == x_21);

  // 2. Dynamic Timers (default 2 + bottom Add Timer pill, 4 timers + Add Timer on Page 1, 6 timers paginated, idle Delete in detail)
  rs.nav.time_subpage = TimeSubpage::TIMERS;
  rs.timers.active_count = 2U;
  rs.timers.view_slot = 0;
  rs.nav.timer_page = 0;
  render_page_full_and_check(fix, PageId::TIME, "Timers 2+Add ControlTileGrid");
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::TIMER_TAB_BASE) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::TIMER_ADD_BTN) != nullptr);
  if (time_tile_grid_per_page() >= 4) {
    rs.timers.active_count = 4U;
    rs.nav.timer_page = 0;
    render_page_full_and_check(fix, PageId::TIME, "Timers 4+Add Page 1 ControlTileGrid");
    const HitRegion *t3 = frame_hits().find_by_id(WidgetId::TIMER_TAB_BASE + 3);
    const HitRegion *t_add = frame_hits().find_by_id(WidgetId::TIMER_ADD_BTN);
    const HitRegion *mb0 = frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE + 0);
    LATTER_CHECK(t3 != nullptr && t_add != nullptr && mb0 != nullptr);
    LATTER_CHECK(t3->y1 < t_add->y0 && t_add->y1 < mb0->y0);
  }
  rs.timers.active_count = 5U;
  const int t5_pages = std::max(1, (5 + time_tile_grid_per_page() - 1) / time_tile_grid_per_page());
  for (int p = 0; p < t5_pages; ++p) {
    rs.nav.timer_page = p;
    render_page_full_and_check(fix, PageId::TIME, "Timers 5-slot paginated ControlTileGrid");
    if (p == t5_pages - 1) {
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::TIMER_ADD_BTN) != nullptr);
    }
  }
  rs.timers.active_count = static_cast<uint8_t>(kMaxTimers);
  const int t_pages = std::max(1, (kMaxTimers + time_tile_grid_per_page() - 1) / time_tile_grid_per_page());
  for (int p = 0; p < t_pages; ++p) {
    rs.nav.timer_page = p;
    render_page_full_and_check(fix, PageId::TIME, "Timers 6-slot paginated ControlTileGrid");
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::TIMER_ADD_BTN) == nullptr);
  }
  rs.timers.view_slot = 2;
  rs.timers.slots[1].running = false;
  rs.timers.slots[1].paused = false;
  render_page_full_and_check(fix, PageId::TIME, "Timer Detail Idle with Delete");
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::TIMER_DELETE_BTN) != nullptr);

  // 3. Dynamic Alarms (0 alarms -> empty state + bottom Add Alarm pill, 4 alarms + Add Alarm on Page 1, 6 alarms paginated, editor Delete pill)
  rs.nav.time_subpage = TimeSubpage::ALARMS;
  rs.alarms.edit_idx = 0;
  rs.nav.alarm_page = 0;
  prefs.alarm_count = 0U;
  render_page_full_and_check(fix, PageId::TIME, "Alarms 0+Add ControlTileGrid");
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::ALARM_ADD_BTN) != nullptr);
  if (time_tile_grid_per_page() >= 4) {
    prefs.alarm_count = 4U;
    rs.nav.alarm_page = 0;
    render_page_full_and_check(fix, PageId::TIME, "Alarms 4+Add Page 1 ControlTileGrid");
    const HitRegion *a3 = frame_hits().find_by_id(WidgetId::ALARM_CARD_BASE + 3);
    const HitRegion *a_add = frame_hits().find_by_id(WidgetId::ALARM_ADD_BTN);
    const HitRegion *mb0 = frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE + 0);
    LATTER_CHECK(a3 != nullptr && a_add != nullptr && mb0 != nullptr);
    LATTER_CHECK(a3->y1 < a_add->y0 && a_add->y1 < mb0->y0);
  }
  prefs.alarm_count = 5U;
  const int a5_pages = std::max(1, (5 + time_tile_grid_per_page() - 1) / time_tile_grid_per_page());
  for (int p = 0; p < a5_pages; ++p) {
    rs.nav.alarm_page = p;
    render_page_full_and_check(fix, PageId::TIME, "Alarms 5-slot paginated ControlTileGrid");
    if (p == a5_pages - 1) {
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::ALARM_ADD_BTN) != nullptr);
    }
  }
  prefs.alarm_count = kMaxAlarms;
  const int a_pages = std::max(1, (static_cast<int>(kMaxAlarms) + time_tile_grid_per_page() - 1) / time_tile_grid_per_page());
  for (int p = 0; p < a_pages; ++p) {
    rs.nav.alarm_page = p;
    render_page_full_and_check(fix, PageId::TIME, "Alarms 6-slot paginated ControlTileGrid");
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::ALARM_ADD_BTN) == nullptr);
  }
  rs.alarms.edit_idx = 1;
  render_page_full_and_check(fix, PageId::TIME, "Alarm Editor with Repeat+Delete");
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::ALARM_RECUR_BTN) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::ALARM_DELETE_BTN) != nullptr);

  // 4. Select Area, Home Hub Entry, and Music Library/Speakers on unified ControlTileGrid
  rs.area_list_slots()[0] = BrowseSlotItem{};
  rs.area_list_slots()[0].name = "Living Room";
  rs.area_list_slots()[0].id = "living_room";
  rs.area_list_slots()[0].type = "area";
  rs.area_list_slots()[0].active = true;
  rs.area_list_slots()[0].icon = "mdi:sofa";
  rs.area_list_slots()[0].subtitle = "71°";
  rs.area_list_slots()[1] = BrowseSlotItem{};
  rs.area_list_slots()[1].name = "Kitchen";
  rs.area_list_slots()[1].id = "kitchen";
  rs.area_list_slots()[1].type = "area";
  rs.area_list_slots()[1].icon = "mdi:silverware-fork-knife";
  rs.area_list_slots()[1].subtitle = "69°";
  rs.slot_page[static_cast<size_t>(latter_rpc::SlotChannel::AREA_LIST)] = 1;
  rs.slot_total_pages[static_cast<size_t>(latter_rpc::SlotChannel::AREA_LIST)] = 1;
  rs.nav.gui_page = PageId::AREA;
  rs.nav.area_subpage = AreaSubpage::PICKER;
  render_page_full_and_check(fix, PageId::AREA, "Select Area ControlTileGrid");
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::AREA_PICKER_TILE_BASE) != nullptr);

  rs.nav.gui_page = PageId::HOME_HUB;
  home_hub_tab() = HomeHubTab::ENTRY;
  render_page_full_and_check(fix, PageId::HOME_HUB, "Home Hub Entry ControlTileGrid");
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::ENTRY_ACTION_BASE) != nullptr);

  rs.nav.gui_page = PageId::MUSIC;
  rs.music.view = MusicView::LIBRARY;
  rs.music.drilldown = MusicDrilldown::NONE;
  render_page_full_and_check(fix, PageId::MUSIC, "Music Library ControlTileGrid");
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::LIST_SLOT_BASE) != nullptr);

  rs.music.view = MusicView::SPEAKERS;
  rs.music.drilldown = MusicDrilldown::NONE;
  render_page_full_and_check(fix, PageId::MUSIC, "Music Speakers ControlTileGrid");
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::LIST_SLOT_BASE) != nullptr);
}

void test_d122_home_hub_broadcast_bottom_speak_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  populate_rich_host_state(fix.ctx);
  auto &rs = runtime_state();
  auto &hh = home_hub_state();
  rs.nav.gui_page = PageId::HOME_HUB;
  home_hub_tab() = HomeHubTab::INTERCOM;
  hh.more_open = false;
  home_hub_broadcast_page() = 0;
  hh.home_categories = "alarm,intercom,thermostat,entry";

  auto render_bcast = [&](const char *phrases, const char *label) {
    hh.broadcast_phrase_list.clear();
    parse_broadcast_phrases(phrases, hh.broadcast_phrase_list);
    home_hub_broadcast_page() = 0;
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_home_hub_page(fix.surf, fix.ctx);
    assert_rendered_frame_invariants(fix, label);
  };

  // (a) 0 phrases: Speak stays anchored at bottom thumb position above mode bar (when mic present)
  render_bcast("", "D122_BCAST_EMPTY");
  const HitRegion *mb0 = frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE + 0);
  LATTER_CHECK(mb0 != nullptr);
  const HitRegion *sp_empty = frame_hits().find_by_id(WidgetId::INTERCOM_SPEAK_BTN);
  LATTER_CHECK(sp_empty != nullptr);
  LATTER_CHECK(sp_empty->y1 < mb0->y0);
  LATTER_CHECK(sp_empty->cy() > layout().cy);

  // (b) 2 phrases: ControlTileGrid cards on top, Speak strictly below last tile and above mode bar
  intercom_peers_state().peers.clear();
  rs.intercom.subtab = 1;
  render_bcast(R"(["Dinner is ready","Time for bed"])", "D122_BCAST_2PHRASES");
  const HitRegion *r0 = frame_hits().find_by_id(WidgetId::INTERCOM_ROW_BASE + 0);
  const HitRegion *r1 = frame_hits().find_by_id(WidgetId::INTERCOM_ROW_BASE + 1);
  mb0 = frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE + 0);
  LATTER_CHECK(r0 != nullptr && mb0 != nullptr);
  if (intercom_broadcast_grid_per_page(false) >= 2) {
    LATTER_CHECK(r1 != nullptr);
    if (control_tile_grid_cols() >= 2) {
      LATTER_CHECK(r0->x1 < r1->x0);
    } else {
      LATTER_CHECK(r0->y1 < r1->y0);
    }
  }
  const HitRegion *sp2 = frame_hits().find_by_id(WidgetId::INTERCOM_SPEAK_BTN);
  const int last_row2_y1 = (r1 != nullptr) ? std::max(static_cast<int>(r0->y1), static_cast<int>(r1->y1))
                                           : static_cast<int>(r0->y1);
  LATTER_CHECK(sp2 != nullptr);
  LATTER_CHECK(sp2->y0 > last_row2_y1);
  LATTER_CHECK(sp2->y1 < mb0->y0);

  // (c) 10 phrases (multi-page horizontal ControlTileGrid + bottom Speak pill)
  render_bcast(R"(["Dinner is ready","Time for bed","Heading out","Come downstairs","Package arrived","Movie night","Lunch time","Door unlocked","Call me","All done"])",
               "D122_BCAST_10PHRASES");
  int last_row_y1 = -1;
  for (int i = 0; i < kMaxIntercomRowHitSlots; ++i) {
    const HitRegion *ri = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::INTERCOM_ROW_BASE + i));
    if (ri != nullptr) last_row_y1 = std::max(last_row_y1, static_cast<int>(ri->y1));
  }
  mb0 = frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE + 0);
  LATTER_CHECK(last_row_y1 > 0 && mb0 != nullptr);
  const HitRegion *sp6 = frame_hits().find_by_id(WidgetId::INTERCOM_SPEAK_BTN);
  LATTER_CHECK(sp6 != nullptr);
  LATTER_CHECK(sp6->y0 > last_row_y1);
  LATTER_CHECK(sp6->y1 < mb0->y0);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_RIGHT) != nullptr);

  // (d) With peers present: Call ControlTileGrid (10 peers, multi-page + segmented toggle)
  //     and Broadcast ControlTileGrid (segmented toggle + phrases + Speak pill)
  intercom_peers_state().peers.clear();
  for (int pi = 0; pi < 10; ++pi) {
    intercom_peers_state().peers.push_back(IntercomPeerRecord{
        "peer_" + std::to_string(pi), "Panel " + std::to_string(pi + 1),
        (pi % 2 == 0) ? "Office" : "Garage", (pi == 9) ? 'a' : 'd', (pi == 8) ? 'o' : 'r'});
  }
  intercom_peers_state().state_rev = 77U;
  rs.intercom.subtab = 0;
  rs.intercom.peer_page = 0;
  fix.fill(0U);
  frame_base_begin();
  frame_hits().clear();
  render_home_hub_page(fix.surf, fix.ctx);
  assert_rendered_frame_invariants(fix, "D122_INTERCOM_CALL_10PEERS");
  const HitRegion *seg_call = frame_hits().find_by_id(WidgetId::HUB_INTERCOM_TAB_CALL);
  const HitRegion *peer0 = frame_hits().find_by_id(WidgetId::INTERCOM_PEER_BASE + 0);
  LATTER_CHECK(seg_call != nullptr && peer0 != nullptr && peer0->y0 > seg_call->y1);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_RIGHT) != nullptr);

  rs.intercom.subtab = 1;
  render_bcast(R"(["Dinner is ready","Time for bed","Heading out","Come downstairs","Package arrived","Movie night","Lunch time","Door unlocked","Call me","All done"])",
               "D122_BCAST_WITH_PEERS_10PHRASES");
  const HitRegion *seg_bc = frame_hits().find_by_id(WidgetId::HUB_INTERCOM_TAB_BROADCAST);
  const HitRegion *bc0 = frame_hits().find_by_id(WidgetId::INTERCOM_ROW_BASE + 0);
  const HitRegion *sp_wp = frame_hits().find_by_id(WidgetId::INTERCOM_SPEAK_BTN);
  LATTER_CHECK(seg_bc != nullptr && bc0 != nullptr && sp_wp != nullptr);
  LATTER_CHECK(bc0->y0 > seg_bc->y1 && sp_wp->y0 > bc0->y1);
  if (!(LATTER_ROUND_DISPLAY && SCREEN_H < 400)) {
    LATTER_CHECK(sp_wp->height() + 2 * static_cast<int>(sp_wp->hit_pad) >= layout().min_hit_px());
  }
  intercom_peers_state().peers.clear();
}

void test_d125_home_hub_pill_parity_and_pin_pad_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  reset_runtime_state();
  populate_rich_host_state(fix.ctx);
  auto &rs = runtime_state();
  auto &hub = home_hub_state();
  rs.nav.gui_page = PageId::HOME_HUB;
  hub.more_open = false;
  hub.home_categories = "alarm,intercom,thermostat,entry,vacuum";
  hub.alarms = {AlarmPanelItem{"alarm_control_panel.home", "Home Alarm", "", "disarmed", 3U}};  // Home + Away (2 buttons when disarmed, 1 Disarm button when armed)
  hub.alarm_idx = 0;
  hub.vacuums.resize(1U);
  hub.vacuum_idx = 0;
  hub.vacuums[0].entity_id = "vacuum.roborock";
  hub.vacuums[0].name = "Roborock";
  hub.vacuums[0].state = "docked";
  hub.vacuums[0].caps = kVacuumCapDefault;

  // 1. Canonical Home Hub pill deck parity: 1-pill height matches 2-pill height & single-pill width matches 168dp standard
  const auto ly = layout();
  const ContentBand cb = ly.content_band(/*has_mode_bar=*/true, /*has_sub_hdr=*/false, /*has_back_btn=*/false);
  const int deck_top = cb.bot - std::max(dp_px(64), ly.min_hit_px() + 4) - dp_px(12);
  HomeHubPillGeom g1[4]{}, g2[4]{};
  LATTER_CHECK(compute_home_hub_pill_deck(
                   1, deck_top, cb.bot, SCREEN_W, SCREEN_H,
                   LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
                   false, g1, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0) == 1);
  LATTER_CHECK(compute_home_hub_pill_deck(
                   2, deck_top, cb.bot, SCREEN_W, SCREEN_H,
                   LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
                   false, g2, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0) == 2);
  LATTER_CHECK(g1[0].h == g2[0].h);
  LATTER_CHECK(g1[0].h == action_pill_std_h(kUiScaleMilli));
  LATTER_CHECK(g1[0].w <= action_pill_std_w(kUiScaleMilli));

  auto render_hub = [&](int tab_id, const char *label) {
    home_hub_tab() = tab_id;
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_home_hub_page(fix.surf, fix.ctx);
    assert_rendered_frame_invariants(fix, label);
  };

  // 2. Rendered Alarm (disarmed 2-btn + armed 1-btn Disarm), Multi-Panel Switcher (2 alarms), Vacuum (docked 1-btn Clean), Broadcast (Speak)
  hub.alarms[0].state = "disarmed";
  render_hub(HomeHubTab::ALARM, "D125_ALARM_DISARMED");
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::ALARM_PREV_BTN) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::ALARM_NEXT_BTN) == nullptr);
  const HitRegion *arm_home = frame_hits().find_by_id(WidgetId::ALARM_MODE_BASE + 1);
  const HitRegion *arm_away = frame_hits().find_by_id(WidgetId::ALARM_MODE_BASE + 2);
  LATTER_CHECK(arm_home != nullptr && arm_away != nullptr);
  LATTER_CHECK(arm_home->height() == arm_away->height());

  hub.alarms[0].state = "armed_home";
  render_hub(HomeHubTab::ALARM, "D125_ALARM_ARMED");
  const HitRegion *disarm = frame_hits().find_by_id(WidgetId::ALARM_MODE_BASE + 0);
  LATTER_CHECK(disarm != nullptr);
  const int disarm_w = disarm->width();
  const int disarm_h = disarm->height();

  // Multi-panel Security Alarms (2 panels): shows canonical header pager pill with prev/next buttons
  hub.alarms.push_back(AlarmPanelItem{"alarm_control_panel.garage", "Garage Partition", "garage", "disarmed", kAlarmCapDefault});
  hub.alarm_idx = 1;
  render_hub(HomeHubTab::ALARM, "D125_ALARM_MULTI_PANEL");
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::ALARM_PREV_BTN) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::ALARM_NEXT_BTN) != nullptr);
  hub.alarms.pop_back();
  hub.alarm_idx = 0;

  render_hub(HomeHubTab::VACUUM, "D125_VACUUM_CLEAN");
  const HitRegion *clean_btn = frame_hits().find_by_id(WidgetId::VACUUM_ACTION_BASE + 0);
  LATTER_CHECK(clean_btn != nullptr);
  LATTER_CHECK(clean_btn->width() == disarm_w);
  LATTER_CHECK(clean_btn->height() == disarm_h);

  hub.broadcast_phrase_list = {"Dinner is ready", "Time for bed"};
  home_hub_broadcast_page() = 0;
  render_hub(HomeHubTab::INTERCOM, "D125_BROADCAST_SPEAK");
  const HitRegion *speak_btn = frame_hits().find_by_id(WidgetId::INTERCOM_SPEAK_BTN);
  LATTER_CHECK(speak_btn != nullptr);
  LATTER_CHECK(speak_btn->width() == disarm_w);
  LATTER_CHECK(speak_btn->width() <= action_pill_std_w(kUiScaleMilli));

  // 3. PIN keypad modal ergonomics across all 9 geometries + spacious Desk/Tablet scaling
  ui::pin_pad_open(ui::PinPadTargetKind::AREA_ACTION, "UNLOCK DOOR PIN", 1000U);
  ui::pin_pad_press_digit(1U, 1020U);
  ui::pin_pad_press_digit(2U, 1040U);
  ui::pin_pad_press_digit(3U, 1060U);
  ui::pin_pad_press_digit(4U, 1080U);
  fix.fill(0U);
  frame_base_begin();
  frame_hits().clear();
  fix.ctx.now_ms = 1100U;
  const SystemTakeoverState pin_st = SystemTakeoverState::from_context(fix.ctx);
  LATTER_CHECK(render_system_takeovers(fix.surf, fix.ctx, pin_st));
  assert_rendered_frame_invariants(fix, "D125_PIN_PAD_MODAL");

  const HitRegion *k1 = frame_hits().find_by_id(WidgetId::PIN_PAD_KEY_BASE + 1);
  const HitRegion *k3 = frame_hits().find_by_id(WidgetId::PIN_PAD_KEY_BASE + 3);
  const HitRegion *kdel = frame_hits().find_by_id(WidgetId::PIN_PAD_BACKSPACE);
  const HitRegion *kok = frame_hits().find_by_id(WidgetId::PIN_PAD_SUBMIT);
  const HitRegion *kcan = frame_hits().find_by_id(WidgetId::PIN_PAD_CANCEL);
  LATTER_CHECK(k1 != nullptr && k3 != nullptr && kdel != nullptr && kok != nullptr && kcan != nullptr);
  LATTER_CHECK(kdel->y1 < kcan->y0 && kok->y1 < kcan->y0);
  if (!LATTER_ROUND_DISPLAY && SCREEN_W >= 720 && SCREEN_H >= 720) {
    LATTER_CHECK(k1->width() >= dp_px(100));
    LATTER_CHECK(k1->height() >= dp_px(58));
    const int grid_span_w = static_cast<int>(k3->x1) - static_cast<int>(k1->x0) + 1;
    LATTER_CHECK(grid_span_w < (SCREEN_W * 82) / 100);
  }
  ui::pin_pad_scrub();

  // 4. Tools -> Calculator rectangular keypad scaling across all 9 geometries
  rs.nav.gui_page = PageId::TOOLS;
  rs.nav.tools_subpage = ToolsSubpage::CALCULATOR;
  render_page_full_and_check(fix, PageId::TOOLS, "D125_CALCULATOR_KEYPAD");
  const HitRegion *ck0 = frame_hits().find_by_id(WidgetId::CALC_KEY_BASE + 0);
  const HitRegion *ck19 = frame_hits().find_by_id(WidgetId::CALC_KEY_BASE + 19);
  const HitRegion *cback = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
  LATTER_CHECK(ck0 != nullptr && ck19 != nullptr && cback != nullptr);
  LATTER_CHECK(ck19->y1 < cback->y0);
  if (!LATTER_ROUND_DISPLAY && SCREEN_W >= 720 && SCREEN_H >= 720) {
    LATTER_CHECK(ck0->width() >= dp_px(86));
    LATTER_CHECK(ck0->height() >= dp_px(52));
  }

  // 5. Centered confirm_modal (Settings -> Confirm Update) + Settings Update & Stopwatch canonical pills
  rs.nav.gui_page = PageId::SYSTEM;
  rs.nav.system_menu_mode = SystemMenuMode::CONFIRM_UPDATE;
  render_page_full_and_check(fix, PageId::SYSTEM, "D125_CONFIRM_MODAL_UPDATE");
  const HitRegion *cm_can = frame_hits().find_by_id(WidgetId::CONFIRM_CANCEL);
  const HitRegion *cm_acc = frame_hits().find_by_id(WidgetId::CONFIRM_ACCEPT);
  LATTER_CHECK(cm_can != nullptr && cm_acc != nullptr);
  LATTER_CHECK(cm_can->height() == cm_acc->height());
  if (!LATTER_ROUND_DISPLAY && SCREEN_W >= 720 && SCREEN_H >= 720) {
    LATTER_CHECK(cm_can->cy() > SCREEN_H / 2);
  }

  rs.nav.system_menu_mode = SystemMenuMode::UPDATE;
  rs.nav.update_check_state = 0;
  render_page_full_and_check(fix, PageId::SYSTEM, "D125_SYSTEM_UPDATE_CTA");
  const HitRegion *upd_cta = frame_hits().find_by_id(WidgetId::SYS_PRIMARY_BTN);
  LATTER_CHECK(upd_cta != nullptr);
  LATTER_CHECK(upd_cta->height() >= action_pill_std_h(kUiScaleMilli));

  rs.nav.gui_page = PageId::TIME;
  rs.nav.time_subpage = TimeSubpage::STOPWATCH;
  rs.stopwatch.running = false;
  rs.stopwatch.elapsed_ms = 0U;
  render_page_full_and_check(fix, PageId::TIME, "D125_STOPWATCH_START_PILL");
  const HitRegion *sw_start = frame_hits().find_by_id(WidgetId::SW_PRIMARY_BTN);
  LATTER_CHECK(sw_start != nullptr);
  LATTER_CHECK(sw_start->width() <= action_pill_std_w(kUiScaleMilli));

  reset_runtime_state();
}

void test_d127_action_pill_semantic_glass_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  populate_rich_host_state(fix.ctx);
  auto &prefs = persisted_prefs();
  const uint8_t saved_gs = prefs.glass_style;
  const UiColor white_fg(255, 255, 255);
  const UiColor dark_bg(10, 14, 20);
  const UiColor bright_bg(235, 245, 255);
  const uint16_t dark_hw = encode_hw_rgb565(dark_bg);
  const uint16_t bright_hw = encode_hw_rgb565(bright_bg);
  const int bx = std::max(8, SCREEN_CX - 80);
  const int by = std::max(8, SCREEN_CY - 24);
  const int bw = std::min(160, SCREEN_W - 16);
  const int bh = 48;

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

  // 1. Tier 0 neutral pill matches resolve_styled_glass identically (zero semantic hue shift)
  prefs.glass_style = static_cast<uint8_t>(GlassStyle::Auto);
  fix.fill(dark_hw);
  backdrop_active() = true;
  {
    GlassBackdrop bd_p{}, bd_s{};
    UiColor t_p{}, r_p{}, t_s{}, r_s{};
    int at_p = 0, ab_p = 0, rt_p = 0, rb_p = 0;
    int at_s = 0, ab_s = 0, rt_s = 0, rb_s = 0;
    resolve_action_pill_glass(bx, by, bw, bh, kChromeCardBgOff, kChromeCardBrdOn,
                              GlassVariant::Clear, white_fg,
                              bd_p, t_p, r_p, at_p, ab_p, rt_p, rb_p);
    resolve_styled_glass(bx, by, bw, bh, kChromeCardBgOff, kChromeCardBrdOn,
                         GlassVariant::Clear, white_fg, -1, false,
                         bd_s, t_s, r_s, at_s, ab_s, rt_s, rb_s);
    LATTER_CHECK(t_p == t_s && r_p == r_s);
    LATTER_CHECK(at_p == at_s && ab_p == ab_s && rt_p == rt_s && rb_p == rb_s);
  }

  // 2. Tier 1 semantic action pills have unmistakable chromatic fill + rim, strictly calmer than Tier 2 danger
  {
    GlassBackdrop bd1{}, bd2{};
    UiColor t_red1{}, r_red1{}, t_red2{}, r_red2{};
    int at1 = 0, ab1 = 0, rt1 = 0, rb1 = 0;
    int at2 = 0, ab2 = 0, rt2 = 0, rb2 = 0;
    resolve_action_pill_glass(bx, by, bw, bh, kChromeCardBgOff, kPalRed,
                              GlassVariant::Clear, white_fg,
                              bd1, t_red1, r_red1, at1, ab1, rt1, rb1);
    resolve_action_pill_glass(bx, by, bw, bh, kChromeDangerBg, kPalRed,
                              GlassVariant::Clear, white_fg,
                              bd2, t_red2, r_red2, at2, ab2, rt2, rb2);
    LATTER_CHECK(static_cast<int>(t_red1.r) > static_cast<int>(t_red1.b) + 20);
    LATTER_CHECK(static_cast<int>(r_red1.r) > static_cast<int>(r_red1.b) + 60);
    LATTER_CHECK(static_cast<int>(t_red2.r) > static_cast<int>(t_red1.r) + 15);
    LATTER_CHECK(at2 > at1 && ab2 > ab1 && rt2 > rt1 && rb2 > rb1);

    UiColor t_grn{}, r_grn{}, t_gld{}, r_gld{}, t_org{}, r_org{}, t_cyn{}, r_cyn{};
    int at = 0, ab = 0, rt = 0, rb = 0;
    resolve_action_pill_glass(bx, by, bw, bh, kChromeCardBgOff, kPalGreen,
                              GlassVariant::Clear, white_fg, bd1, t_grn, r_grn, at, ab, rt, rb);
    resolve_action_pill_glass(bx, by, bw, bh, kChromeCardBgOff, kPalWarmGold,
                              GlassVariant::Clear, white_fg, bd1, t_gld, r_gld, at, ab, rt, rb);
    resolve_action_pill_glass(bx, by, bw, bh, kChromeCardBgOff, kPalOrange,
                              GlassVariant::Clear, white_fg, bd1, t_org, r_org, at, ab, rt, rb);
    resolve_action_pill_glass(bx, by, bw, bh, kChromeCardBgOff, kPalAccentCyan,
                              GlassVariant::Clear, white_fg, bd1, t_cyn, r_cyn, at, ab, rt, rb);
    LATTER_CHECK(static_cast<int>(t_grn.g) > static_cast<int>(t_grn.r) + 16);
    LATTER_CHECK(static_cast<int>(t_gld.r) > static_cast<int>(t_gld.b) + 28);
    LATTER_CHECK(static_cast<int>(t_org.r) > static_cast<int>(t_org.b) + 32);
    LATTER_CHECK(static_cast<int>(t_cyn.b) > static_cast<int>(t_cyn.r) + 60);
  }

  // 3. Rendered action_pill pixels: Tier 2 Power vs Tier 1 Arm Away vs Tier 0 Menu cleanly distinct
  {
    const int pw = std::min(140, SCREEN_W - 24);
    const int ph = 44;
    const int pcx = SCREEN_CX;
    const int pcy = SCREEN_CY;
    auto sample_box4 = [&](int x0, int y0) -> UiColor {
      int sr = 0, sg = 0, sb = 0;
      for (int dy = 0; dy < 4; ++dy) {
        for (int dx = 0; dx < 4; ++dx) {
          const UiColor c = decode_px(
              fix.pixels[static_cast<size_t>(y0 + dy) * SCREEN_W + static_cast<size_t>(x0 + dx)]);
          sr += c.r;
          sg += c.g;
          sb += c.b;
        }
      }
      return UiColor(static_cast<uint8_t>((sr + 8) / 16),
                     static_cast<uint8_t>((sg + 8) / 16),
                     static_cast<uint8_t>((sb + 8) / 16));
    };

    fix.fill(dark_hw);
    backdrop_active() = true;
    ui::action_pill_centered(fix.surf, pcx, pw, pcy, ph, kChromeCardBrdOn, kChromeCardBgOff,
                             nullptr, white_fg, nullptr, WidgetId::NONE);
    const UiColor px_neu = sample_box4(pcx - 2, pcy - 2);

    fix.fill(dark_hw);
    backdrop_active() = true;
    ui::action_pill_centered(fix.surf, pcx, pw, pcy, ph, kPalRed, kChromeCardBgOff,
                             nullptr, white_fg, nullptr, WidgetId::NONE);
    const UiColor px_t1 = sample_box4(pcx - 2, pcy - 2);

    fix.fill(dark_hw);
    backdrop_active() = true;
    ui::action_pill_centered(fix.surf, pcx, pw, pcy, ph, kPalRed, kChromeDangerBg,
                             nullptr, white_fg, nullptr, WidgetId::NONE);
    const UiColor px_t2 = sample_box4(pcx - 2, pcy - 2);

    LATTER_CHECK(static_cast<int>(px_t1.r) > static_cast<int>(px_neu.r) + 12);
    LATTER_CHECK(static_cast<int>(px_t1.r) > static_cast<int>(px_t1.b) + 12);
    LATTER_CHECK(static_cast<int>(px_t2.r) > static_cast<int>(px_t1.r) + 12);
    LATTER_CHECK(static_cast<int>(px_t2.r) > static_cast<int>(px_t2.b) + 25);
  }

  // 4. WCAG AA >= 4.5:1 for white text across all palette tokens + extreme neon-yellow custom accent
  // under Auto, Clear (over dark), and Dark over both dark and bright daytime sky backdrops.
  const UiColor test_accents[] = {
      kPalRed, kPalGreen, kPalWarmGold, kPalGold, kPalOrange, kPalAccentCyan,
      UiColor(107, 142, 158), UiColor(69, 110, 138), UiColor(66, 116, 83),
      UiColor(168, 120, 132), UiColor(255, 255, 0),
  };
  const float fg_lum = relative_luminance(white_fg);
  for (UiColor acc : test_accents) {
    for (bool strong : {false, true}) {
      const UiColor bg_arg = strong ? kChromeDangerBg : kChromeCardBgOff;
      for (uint8_t gs : {static_cast<uint8_t>(GlassStyle::Auto),
                         static_cast<uint8_t>(GlassStyle::Dark)}) {
        prefs.glass_style = gs;
        for (bool is_bright : {false, true}) {
          fix.fill(is_bright ? bright_hw : dark_hw);
          backdrop_active() = true;
          GlassBackdrop bd{};
          UiColor tint{}, rim{};
          int at = 0, ab = 0, rt = 0, rb = 0;
          resolve_action_pill_glass(bx, by, bw, bh, bg_arg, acc,
                                    GlassVariant::Clear, white_fg,
                                    bd, tint, rim, at, ab, rt, rb);
          const UiColor under = is_bright ? bright_bg : dark_bg;
          LATTER_CHECK(contrast_ratio(fg_lum, relative_luminance(mix_color_q8(under, tint, at))) >= 4.5f);
          LATTER_CHECK(contrast_ratio(fg_lum, relative_luminance(mix_color_q8(under, tint, ab))) >= 4.5f);
        }
      }
    }
  }

  // 5. D-131: Stopwatch metric-centered layout & hero font_time sizing across idle/running/paused + laps
  {
    auto &rs = runtime_state();
    prefs.glass_style = static_cast<uint8_t>(GlassStyle::Auto);
    backdrop_active() = false;
    rs.nav.gui_page = PageId::TIME;
    rs.nav.time_subpage = TimeSubpage::STOPWATCH;

    // 5a. Idle 0-lap state (START pill centered below hero readout with clear gap & mode bar clearance)
    rs.stopwatch.running = false;
    rs.stopwatch.elapsed_ms = 0U;
    rs.stopwatch.lap_count = 0U;
    render_page_full_and_check(fix, PageId::TIME, "D131_STOPWATCH_IDLE");
    const HitRegion *sw_start = frame_hits().find_by_id(WidgetId::SW_PRIMARY_BTN);
    const HitRegion *mb0 = frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE + 0);
    LATTER_CHECK(sw_start != nullptr && mb0 != nullptr);
    LATTER_CHECK(sw_start->y1 < mb0->y0);

    // 5b. Running with 2 laps (PAUSE + LAP pills)
    rs.stopwatch.running = true;
    rs.stopwatch.start_time_ms = 1000U;
    fix.ctx.now_ms = 65400U;
    rs.stopwatch.lap_count = 2U;
    rs.stopwatch.lap_splits_ms[0] = 31200U;
    rs.stopwatch.lap_splits_ms[1] = 64400U;
    render_page_full_and_check(fix, PageId::TIME, "D131_STOPWATCH_RUNNING_LAPS");
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::SW_PRIMARY_BTN) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::SW_LAP_BTN) != nullptr);

    // 5c. Paused with 2 laps (RESUME + RESET pills)
    rs.stopwatch.running = false;
    rs.stopwatch.elapsed_ms = 64400U;
    render_page_full_and_check(fix, PageId::TIME, "D131_STOPWATCH_PAUSED_LAPS");
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::SW_PRIMARY_BTN) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::SW_RESET_BTN) != nullptr);
  }

  prefs.glass_style = saved_gs;
  backdrop_active() = false;
  reset_runtime_state();
}

void test_d130_wake_greeting_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  const auto &ly = layout();
  const int act_card_cy = ly.home_activity_cy(kAutoFonts.home_weather);
  const int greet_y = act_card_cy - 2;
  const int max_greet_w = std::min(ly.max_content_w(480), safe_span(greet_y, dp_px(16)));

  static constexpr const char *const kConds[] = {
      "", "lightning", "rainy", "snowy", "windy", "fog", "sunny", "clear-night"};
  static constexpr float kTemps[] = {32.0f, 72.0f, 95.0f};
  static constexpr const char *const kBanned[] = {
      "Hope your day is going well", "Don't forget an umbrella", "Fresh morning",
      "Make today count", "Cruising along", "Nice afternoon", "Night owl mode"};

  std::vector<std::string> seen;
  for (int hr = 0; hr < 24; ++hr) {
    for (int dow = 1; dow <= 7; ++dow) {
      for (const char *cond : kConds) {
        for (float tf : kTemps) {
          for (uint32_t seq = 0U; seq < 6U; ++seq) {
            const char *msg = resolve_wake_greeting(hr, 15, 180 + dow, dow, cond, tf, seq);
            LATTER_CHECK(msg != nullptr && msg[0] != '\0');
            const std::string s(msg);
            LATTER_CHECK(s.size() <= 20U);
            for (const char *b : kBanned) {
              LATTER_CHECK(s != b);
            }
            if (hr == 2) {
              LATTER_CHECK(s != "Grab an umbrella" && s != "Hold onto your hat");
            }
            if (std::find(seen.begin(), seen.end(), s) == seen.end()) {
              seen.push_back(s);
            }
          }
        }
      }
    }
  }
  LATTER_CHECK(seen.size() >= 30U);

  // Consecutive wakes at fixed time/condition rotate cleanly.
  const std::string g0 = resolve_wake_greeting(14, 15, 200, 3, "", 72.0f, 0U);
  const std::string g1 = resolve_wake_greeting(14, 15, 200, 3, "", 72.0f, 1U);
  const std::string g2 = resolve_wake_greeting(14, 15, 200, 3, "", 72.0f, 2U);
  LATTER_CHECK(g0 != g1 && g1 != g2);

  // Zero ellipsis truncation across every unique greeting on all 9 build geometries.
  for (const std::string &msg : seen) {
    UiFontView gf = fix.ctx.font_date;
    int tw = 0, xo = 0, bl = 0, th = 0;
    gf->measure(msg.c_str(), &tw, &xo, &bl, &th);
    if (tw > max_greet_w) gf = fix.ctx.font_small;
    const std::string fitted = fit_text_to_width_font(msg, max_greet_w, gf);
    if (fitted != msg) {
      std::fprintf(stderr, "[D-130 GREET TRUNC FAIL] (%dx%d) max_w=%d msg='%s' fitted='%s'\n",
                   SCREEN_W, SCREEN_H, max_greet_w, msg.c_str(), fitted.c_str());
    }
    LATTER_CHECK(fitted == msg);
  }
}

void test_d132_vstack_autofit_and_proportion_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Pure solve_vstack() unit invariants (centering, top-anchor, proportional compression, min_gap floor).
  {
    const VStackItem items[3] = {
        {40, 0, -1},
        {20, 14, 4},
        {50, 30, 14},
    };
    // Natural height = 40 + 14 + 20 + 30 + 50 = 154 inside [100..400] (band_h = 300)
    const VStackLayout vs = solve_vstack(100, 400, items, 3, true);
    LATTER_CHECK(!vs.compressed);
    LATTER_CHECK(vs.count == 3);
    LATTER_CHECK(vs.total_h == 154);
    LATTER_CHECK(vs.top[0] == 173 && vs.bot[0] == 213);
    LATTER_CHECK(vs.top[1] == 227 && vs.bot[1] == 247);
    LATTER_CHECK(vs.top[2] == 277 && vs.bot[2] == 327);

    // Top-anchored mode starts flush at band_top.
    const VStackLayout top_vs = solve_vstack(100, 400, items, 3, false);
    LATTER_CHECK(top_vs.top[0] == 100 && top_vs.top[1] == 154 && top_vs.top[2] == 204);

    // Tight band (band_h = 136 < 154): compresses gaps proportionally above min_gap.
    const VStackLayout tight = solve_vstack(0, 136, items, 3, true);
    LATTER_CHECK(tight.compressed);
    LATTER_CHECK(tight.total_h <= 136);
    LATTER_CHECK((tight.top[1] - tight.bot[0]) >= 4);
    LATTER_CHECK((tight.top[2] - tight.bot[1]) >= 14);

    // Locked min_gap == gap_before is never compressed even in an ultra-tight band.
    const VStackItem locked[2] = {{50, 0, -1}, {50, 32, 32}};
    const VStackLayout lvs = solve_vstack(0, 110, locked, 2, true);
    LATTER_CHECK((lvs.top[1] - lvs.bot[0]) == 32);
  }

  // 2. ui::pick_fitting_font() measurement-driven auto-fit.
  HostSurfaceFixture fix{};
  populate_rich_host_state(fix.ctx);
  {
    const UiFontView wide_pick = ui::pick_fitting_font(
        "Disarmed", 400, fix.ctx.font_date, fix.ctx.font_btn_bold, fix.ctx.font_small);
    LATTER_CHECK(wide_pick.handle == fix.ctx.font_date.handle);

    const UiFontView tight_pick = ui::pick_fitting_font(
        "Armed Vacation Mode Extended", 12, fix.ctx.font_date, fix.ctx.font_small, fix.ctx.font_micro);
    LATTER_CHECK(tight_pick.handle == fix.ctx.font_micro.handle);
  }

  auto find_hit = [](uint16_t wid) -> const HitRegion * {
    const auto &ht = frame_hits();
    for (uint8_t i = 0; i < ht.count; ++i) {
      if (ht.regions[i].widget_id == wid) return &ht.regions[i];
    }
    return nullptr;
  };

  const auto ly = layout();
  auto &rs = runtime_state();
  auto count_nz = [&]() -> size_t {
    size_t nz = 0U;
    for (uint16_t px : fix.pixels) {
      if (px != 0U) ++nz;
    }
    return nz;
  };

  // 3. Home Hub Security Alarm, Vacuum, and Thermostat render cleanly with D-125 pill parity.
  home_hub_tab() = HomeHubTab::ALARM;
  render_page_full_and_check(fix, PageId::HOME_HUB, "D-132 HomeHub::ALARM");
  const HitRegion *alarm_btn = nullptr;
  for (uint8_t i = 0; i < frame_hits().count; ++i) {
    const auto &r = frame_hits().regions[i];
    if (r.widget_id >= WidgetId::ALARM_MODE_BASE && r.widget_id < WidgetId::ALARM_MODE_BASE + 5) {
      alarm_btn = &r;
      break;
    }
  }
  LATTER_CHECK(alarm_btn != nullptr);

  home_hub_tab() = HomeHubTab::VACUUM;
  render_page_full_and_check(fix, PageId::HOME_HUB, "D-132 HomeHub::VACUUM");
  const HitRegion *vac_btn = nullptr;
  for (uint8_t i = 0; i < frame_hits().count; ++i) {
    const auto &r = frame_hits().regions[i];
    if (r.widget_id >= WidgetId::VACUUM_ACTION_BASE && r.widget_id < WidgetId::VACUUM_ACTION_BASE + 6) {
      vac_btn = &r;
      break;
    }
  }
  LATTER_CHECK(vac_btn != nullptr);

  home_hub_tab() = HomeHubTab::THERMOSTAT;
  render_page_full_and_check(fix, PageId::HOME_HUB, "D-132 HomeHub::THERMOSTAT");

  // 4. Takeover overlays (Find My, Alarm Ringing with strict non-overlapping Snooze/Dismiss, Timer Expired).
  auto run_takeover_check = [&](bool find_my, bool alarm_ring, bool timer_ring, const char *label) {
    fix.fill(0U);
    backdrop_active() = false;
    frame_hits().clear();
    SystemTakeoverState st = SystemTakeoverState::from_context(fix.ctx);
    st.find_my_active = find_my;
    st.alarm_ringing = alarm_ring;
    st.timer_ringing = timer_ring;
    set_clip_y_band(0, SCREEN_H - 1);
    render_alert_ringing_overlay(fix.surf, fix.ctx, st);
    reset_clip_y_band();
    LATTER_CHECK(count_nz() > 150U);
    const HitRegion *dis = find_hit(WidgetId::ALERT_DISMISS_BTN);
    LATTER_CHECK(dis != nullptr);
    LATTER_CHECK(dis->y0 >= 0 && dis->y1 <= SCREEN_H);
    LATTER_CHECK((dis->y1 - dis->y0) >= ly.min_hit_px() - 1);
    if (alarm_ring) {
      const HitRegion *snz = find_hit(WidgetId::ALERT_SNOOZE_BTN);
      LATTER_CHECK(snz != nullptr);
      if (snz != nullptr && dis != nullptr && !(snz->y1 < dis->y0)) {
        std::fprintf(stderr,
                     "[D-132 OVERLAP FAIL] %s (%dx%d): snz=[%d,%d] dis=[%d,%d]\n",
                     label, SCREEN_W, SCREEN_H, snz->y0, snz->y1, dis->y0, dis->y1);
      }
      LATTER_CHECK(snz != nullptr && dis != nullptr && snz->y1 < dis->y0);
    }
  };
  run_takeover_check(true, false, false, "FindMy");
  run_takeover_check(false, true, false, "AlarmRinging");
  run_takeover_check(false, false, true, "TimerExpired");

  // 5. Non-camera push notification overlay.
  {
    fix.fill(0U);
    backdrop_active() = false;
    frame_hits().clear();
    SystemTakeoverState st = SystemTakeoverState::from_context(fix.ctx);
    st.notif_active = true;
    st.notif_title = UiStrView("Front Gate");
    st.notif_message = UiStrView("Gate opened while away");
    st.notif_priority = UiStrView("warning");
    st.notif_camera_url = UiStrView("");
    st.notif_camera_entity = UiStrView("");
    set_clip_y_band(0, SCREEN_H - 1);
    render_notification_overlay(fix.surf, fix.ctx, st);
    reset_clip_y_band();
    const HitRegion *dis = find_hit(WidgetId::NOTIF_DISMISS_BTN);
    LATTER_CHECK(dis != nullptr && dis->y0 >= 0 && dis->y1 <= SCREEN_H);
    LATTER_CHECK(dis != nullptr && (dis->y1 - dis->y0) >= ly.min_hit_px() - 1);
    LATTER_CHECK(count_nz() > 150U);
  }

  // 6. Settings -> Update vertically centered on all geometries (no dead lower half on Desk).
  rs.nav.system_menu_mode = SystemMenuMode::UPDATE;
  render_page_full_and_check(fix, PageId::SYSTEM, "D-132 System::UPDATE");
  const HitRegion *upd_cta = find_hit(WidgetId::SYS_PRIMARY_BTN);
  LATTER_CHECK(upd_cta != nullptr);
  LATTER_CHECK(upd_cta != nullptr && (upd_cta->y1 - upd_cta->y0) >= ly.min_hit_px() - 1);
  if (SCREEN_H >= 600 && upd_cta != nullptr) {
    LATTER_CHECK(upd_cta->cy() > SCREEN_H / 2);
  }
  rs.nav.system_menu_mode = SystemMenuMode::DASHBOARD;

  // 7. ui::game_over_sheet renders cleanly inside scrim with CTA below center.
  {
    fix.fill(0U);
    frame_hits().clear();
    ui::game_over_sheet(fix.surf, SCREEN_CX, SCREEN_CY,
                        "GAME OVER", fix.ctx.col_red,
                        "Score: 42", "Best: 100", false,
                        "Play Again", fix.ctx.font_date, fix.ctx.font_small,
                        fix.ctx.theme_primary, fix.ctx.col_white,
                        fix.ctx.col_gold, fix.ctx.col_slate, WidgetId::GAME_BOARD_TAP);
    const HitRegion *cta = find_hit(WidgetId::GAME_BOARD_TAP);
    LATTER_CHECK(cta != nullptr && cta->cy() > SCREEN_CY && cta->y1 <= SCREEN_H);
  }

  // 8. Time -> Clock (both local-only and with World Clocks) renders cleanly without % splits.
  {
    auto &prefs = persisted_prefs();
    const auto saved_prefs = prefs;
    const std::string saved_wc_summary = area_ctx_state().world_clocks_summary;
    rs.nav.time_subpage = TimeSubpage::CLOCK;
    prefs.show_utc_clock = false;
    prefs.world_clocks_spec[0] = '\0';
    area_ctx_state().world_clocks_summary.clear();
    render_page_full_and_check(fix, PageId::TIME, "D-132 Time::CLOCK local_only");

    prefs.show_utc_clock = true;
    render_page_full_and_check(fix, PageId::TIME, "D-132 Time::CLOCK world_clocks");

    prefs = saved_prefs;
    area_ctx_state().world_clocks_summary = saved_wc_summary;
  }

  // 9. Symmetric takeover_band(), optical centering (kVStackOpticalTopPct), OTA round/rect
  //    theme_primary parity & optical vertical balance across all 9 geometries.
  {
    const ContentBand tb_hdr = ly.takeover_band(/*has_header=*/true);
    const ContentBand tb_raw = ly.takeover_band(/*has_header=*/false);
    LATTER_CHECK(std::abs((tb_hdr.top + tb_hdr.bot) - SCREEN_H) <= 1);
    LATTER_CHECK(std::abs((tb_raw.top + tb_raw.bot) - SCREEN_H) <= 1);
    {
      const VStackItem opt_items[2] = {{40, 0, -1}, {40, 20, 4}};
      const VStackLayout opt_vs = solve_vstack(0, 400, opt_items, 2, true, kVStackOpticalTopPct);
      const int top_gap = opt_vs.top[0];
      const int bot_gap = 400 - opt_vs.bot[1];
      LATTER_CHECK(top_gap < bot_gap);
    }

    const UiColor custom_accent(0x20, 0xD8, 0x70);
    const uint16_t accent_hw = encode_hw_rgb565(custom_accent);
    const uint16_t track_hw = encode_hw_rgb565(kChromeTrack);
    const UiColor saved_accent = fix.ctx.theme_primary;
    fix.ctx.theme_primary = custom_accent;

    // 9a. OTA Firmware Update at 50%: theme_primary progress on BOTH round & non-round + optical balance.
    {
      fix.fill(0U);
      backdrop_active() = false;
      frame_hits().clear();
      frame_base_begin();
      SystemTakeoverState st = SystemTakeoverState::from_context(fix.ctx);
      st.ota_in_progress = true;
      st.ota_progress_pct = 50;
      set_clip_y_band(0, SCREEN_H - 1);
      LATTER_CHECK(render_system_takeovers(fix.surf, fix.ctx, st));
      reset_clip_y_band();

      if constexpr (LATTER_ROUND_DISPLAY != 0) {
        const int r_in = std::max(24, SCREEN_MIN_R - dp_px(13));
        const int r_in_sq = (r_in - 3) * (r_in - 3);
        const int r_text_sq = (r_in - 6) * (r_in - 6);
        int right_accent_px = 0;
        int left_accent_px = 0;
        int left_track_px = 0;
        int text_min_y = SCREEN_H;
        int text_max_y = -1;
        for (int y = 0; y < SCREEN_H; ++y) {
          const int dy = y - SCREEN_CY;
          for (int x = 0; x < SCREEN_W; ++x) {
            const uint16_t px = fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)];
            if (px == 0U) continue;
            const int dx = x - SCREEN_CX;
            const int d2 = dx * dx + dy * dy;
            if (d2 >= r_in_sq) {
              if (dx > dp_px(8)) {
                if (px == accent_hw) ++right_accent_px;
              } else if (dx < -dp_px(8)) {
                if (px == accent_hw) ++left_accent_px;
                if (px == track_hw) ++left_track_px;
              }
            } else if (d2 < r_text_sq) {
              if (y < text_min_y) text_min_y = y;
              if (y > text_max_y) text_max_y = y;
            }
          }
        }
        LATTER_CHECK(right_accent_px > 40);
        LATTER_CHECK(left_accent_px == 0);
        LATTER_CHECK(left_track_px > 40);
        LATTER_CHECK(text_min_y < text_max_y);
        LATTER_CHECK(((text_min_y + text_max_y) / 2) <= SCREEN_CY);
      } else {
        int accent_px = 0;
        int track_px = 0;
        int min_y = SCREEN_H;
        int max_y = -1;
        for (int y = 0; y < SCREEN_H; ++y) {
          for (int x = 0; x < SCREEN_W; ++x) {
            const uint16_t px = fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)];
            if (px == 0U) continue;
            if (y < min_y) min_y = y;
            if (y > max_y) max_y = y;
            if (px == accent_hw) ++accent_px;
            if (px == track_hw) ++track_px;
          }
        }
        LATTER_CHECK(accent_px > 50);
        LATTER_CHECK(track_px > 50);
        LATTER_CHECK(min_y < max_y);
        LATTER_CHECK(((min_y + max_y) / 2) <= SCREEN_CY);
        LATTER_CHECK(min_y <= (SCREEN_H - 1 - max_y));
      }
    }

    // 9b. Hibernation countdown & shutdown: optically centered at or above SCREEN_CY.
    for (int cd : {3, 0}) {
      fix.fill(0U);
      backdrop_active() = false;
      frame_hits().clear();
      frame_base_begin();
      SystemTakeoverState st = SystemTakeoverState::from_context(fix.ctx);
      st.is_hibernating = true;
      st.hibernate_countdown_val = cd;
      set_clip_y_band(0, SCREEN_H - 1);
      LATTER_CHECK(render_system_takeovers(fix.surf, fix.ctx, st));
      reset_clip_y_band();
      int min_y = SCREEN_H;
      int max_y = -1;
      int accent_px = 0;
      for (int y = 0; y < SCREEN_H; ++y) {
        for (int x = 0; x < SCREEN_W; ++x) {
          const uint16_t px = fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)];
          if (px == 0U) continue;
          if (y < min_y) min_y = y;
          if (y > max_y) max_y = y;
          if (px == accent_hw) ++accent_px;
        }
      }
      LATTER_CHECK(min_y < max_y);
      LATTER_CHECK(((min_y + max_y) / 2) <= SCREEN_CY);
      if (cd > 0) LATTER_CHECK(accent_px > 10);
    }

    fix.ctx.theme_primary = saved_accent;
  }

  reset_runtime_state();
}

void test_page_chrome_and_layout_regressions_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};
  HostSurfaceFixture fix{};

  // 1. A2: Climate "Off"/"Auto"/"Fan"/"Dry" render non-empty visible pixels under real gui.yaml subset fonts
  {
    for (const char *hvac_mode : {"off", "auto", "fan_only", "dry"}) {
      auto &hh = home_hub_state();
      hh = HomeHubState{};
      hh.catalog_epoch = 1U;
      hh.home_categories = kDefaultHomeCategories;
      hh.thermostats.resize(1U);
      hh.thermostats[0].entity_id = "climate.hall";
      hh.thermostats[0].name = "Hallway";
      hh.thermostats[0].area_id = "hall";
      hh.thermostats[0].mode = hvac_mode;
      hh.thermostats[0].target_temp = 68;
      hh.thermostats[0].current_temp = 70.0f;
      hh.thermostats[0].caps = 127U;
      hh.thermostat_idx = 0;
      rs.nav.gui_page = PageId::HOME_HUB;
      home_hub_tab() = HomeHubTab::THERMOSTAT;
      fix.fill(0U);
      render_page_full_and_check(fix, PageId::HOME_HUB, "WAVE4_CLIMATE_SUBSET_FONT");
      // Verify pick_fitting_font rejects font_time for text-only labels and falls back to a full font
      const UiFontView picked = ui::pick_fitting_font(
          "Off", layout().max_content_w(), fix.ctx.font_time, fix.ctx.font_date, fix.ctx.font_small);
      LATTER_CHECK(picked.handle != fix.ctx.font_time.handle);
      LATTER_CHECK(font_supports_all_glyphs(picked, "Off"));
      LATTER_CHECK(!font_supports_all_glyphs(fix.ctx.font_time, "Off"));
      LATTER_CHECK(!font_supports_all_glyphs(fix.ctx.font_time, "Fan"));
      LATTER_CHECK(!font_supports_all_glyphs(fix.ctx.font_time, "Dry"));
    }
  }

  // 2. A3: Volume popover & Music Action Sheet Pass-1 backdrop carving never steals padded control taps
  {
    FrameHitTable ht{};
    const VolumePopoverGeom vg = compute_volume_popover_geom(
        SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
        kMusicPeerTabCount, true, true, true, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
    const VolumePopoverWidgetIds vwids{
        WidgetId::MUSIC_TAKEOVER_BACKDROP,
        WidgetId::MUSIC_VOL_MUTE_BTN,
        WidgetId::MUSIC_VOL_UP_STEP,
        WidgetId::MUSIC_VOL_DOWN_STEP,
    };
    register_volume_popover_hits(ht, vg, vwids);
    if (vg.has_step && vg.orb_pad > 0) {
      const int tx = vg.pop_cx;
      const int ty = std::min(SCREEN_H - 1, vg.down_cy + vg.orb_r + vg.orb_pad - 1);
      const HitRegion *h = ht.hit_test(tx, ty);
      LATTER_CHECK(h != nullptr && h->widget_id == WidgetId::MUSIC_VOL_DOWN_STEP);
    }
    if (vg.has_mute && vg.mute_pad > 0) {
      const int tx = vg.pop_cx;
      const int ty = std::max(0, vg.mute_cy - vg.mute_r - vg.mute_pad + 1);
      const HitRegion *h = ht.hit_test(tx, ty);
      LATTER_CHECK(h != nullptr && h->widget_id == WidgetId::MUSIC_VOL_MUTE_BTN);
    }

    ht.clear();
    const MusicActionSheetGeom ag = compute_music_action_sheet_geom(
        SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
        3, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
    const uint16_t act_ids[3] = {
        WidgetId::MUSIC_ACTION_PLAY_NOW,
        WidgetId::MUSIC_ACTION_PLAY_NEXT,
        WidgetId::MUSIC_ACTION_ADD_QUEUE,
    };
    register_music_action_sheet_hits(ht, ag, act_ids);
    if (ag.item_hit_pad[0] > 0) {
      const int tx = ag.cx;
      const int ty = std::max(0, ag.item_y0[0] - ag.item_hit_pad[0] + 1);
      const HitRegion *h = ht.hit_test(tx, ty);
      LATTER_CHECK(h != nullptr && h->widget_id == WidgetId::MUSIC_ACTION_PLAY_NOW);
    }
  }

  // 3. A4: Multi-page Pinned 2-row header_pager_bar vs top-row tile AABB strictly disjoint across all 9 geometries
  {
    auto &sc = shortcuts_state();
    sc.clear();
    for (int i = 0; i < 16; ++i) {
      ShortcutItem item{};
      item.kind = ShortcutKind::ENTITY;
      item.label = "Pin " + std::to_string(i + 1);
      item.target = "light.pin_" + std::to_string(i);
      item.action = "toggle";
      item.icon = "mdi:lightbulb";
      sc.pinned_items.push_back(item);
    }
    rs.nav.gui_page = PageId::PINNED;
    rs.nav.pinned_menu_page = 0;
    render_page_full_and_check(fix, PageId::PINNED, "WAVE4_PINNED_2ROW_HEADER_PAGER");
    const HitRegion *left_chev = frame_hits().find_by_id(WidgetId::CHEVRON_LEFT);
    const HitRegion *right_chev = frame_hits().find_by_id(WidgetId::CHEVRON_RIGHT);
    const HitRegion *tile0 = frame_hits().find_by_id(WidgetId::PINNED_CARD_BASE);
    LATTER_CHECK(tile0 != nullptr);
    if (left_chev != nullptr) {
      LATTER_CHECK(left_chev->y1 <= tile0->y0);
    }
    if (right_chev != nullptr) {
      LATTER_CHECK(right_chev->y1 <= tile0->y0);
    }
    sc.clear();
  }

  // 4. A12: MultiTimerSlot::name renders in Timer grid + >= 1h timer detail auto-fits readout
  {
    rs.timers.active_count = 2;
    rs.timers.slots[0] = MultiTimerSlot{};
    rs.timers.slots[0].duration_sec = 4500;  // 1:15:00
    rs.timers.slots[0].remaining_sec = 4500;
    rs.timers.slots[0].name = "Sourdough";
    rs.timers.slots[1] = MultiTimerSlot{};
    rs.timers.slots[1].duration_sec = 300;
    rs.timers.slots[1].remaining_sec = 300;
    rs.nav.gui_page = PageId::TIME;
    rs.nav.time_subpage = TimeSubpage::TIMERS;
    rs.timers.view_slot = 0;
    render_page_full_and_check(fix, PageId::TIME, "WAVE4_TIMER_NAMED_GRID");
    rs.timers.view_slot = 1;
    render_page_full_and_check(fix, PageId::TIME, "WAVE4_TIMER_1HR_DETAIL");
  }

  reset_runtime_state();
}

void test_inline_icon_standard_and_context_switchers_9geom() {
  using namespace latter_core;
  using namespace latter_ui;

  // 1. Canonical inline_icon_px_for() standard: 1.25x paired font em-size, >= 16 px floor,
  //    zero fixed-pixel ceiling across all 9 geometries.
  const int small_ic = ui::inline_icon_px(kAutoFonts.small);
  const int micro_ic = ui::inline_icon_px(kAutoFonts.micro);
  LATTER_CHECK(small_ic >= 16);
  LATTER_CHECK(micro_ic >= 16);
  LATTER_CHECK(small_ic == std::max(16, (kAutoFonts.small * 5 + 2) / 4));
  LATTER_CHECK(inline_icon_px_for(29) == 36);
  LATTER_CHECK(inline_icon_px_for(32) == 40);

  // 2. Real MDI raster ink height check: even wide/compact icons like mdi:garage (15/24 viewBox)
  //    must render at least as tall as Roboto capital "G" (~0.71 * font_em) at inline_icon_px(),
  //    while mdi:power and mdi:speaker stay cleanly within the switcher band.
  auto measure_mdi_ink_h = [](std::string_view slug, int sz) -> int {
    const MdiSpanListView sv = get_mdi_raster_spans(slug, sz);
    LATTER_CHECK(sv.count > 0U && sv.spans != nullptr);
    int min_y = 255;
    int max_y = -1;
    for (uint16_t i = 0; i < sv.count; ++i) {
      if (sv.spans[i].alpha >= 64U) {
        if (static_cast<int>(sv.spans[i].y) < min_y) min_y = static_cast<int>(sv.spans[i].y);
        if (static_cast<int>(sv.spans[i].y) > max_y) max_y = static_cast<int>(sv.spans[i].y);
      }
    }
    return (max_y >= min_y) ? (max_y - min_y + 1) : 0;
  };

  const int cap_h_px = (kAutoFonts.small * 71) / 100;
  const int garage_ink_h = measure_mdi_ink_h("mdi:garage", small_ic);
  const int power_ink_h = measure_mdi_ink_h("mdi:power", small_ic);
  const int speaker_ink_h = measure_mdi_ink_h("mdi:speaker", small_ic);
  const int spk_wl_ink_h = measure_mdi_ink_h("mdi:speaker-wireless", small_ic);
  LATTER_CHECK(garage_ink_h >= cap_h_px);
  LATTER_CHECK(power_ink_h >= cap_h_px);
  LATTER_CHECK(speaker_ink_h >= cap_h_px);
  LATTER_CHECK(spk_wl_ink_h >= cap_h_px);

  // 3. Canonical ui::context_switcher_row renders non-zero pixels for leading icon, label, and
  //    AA mdi:chevron-down caret, and Area / Music / Remote share the exact same switcher Y anchor.
  const auto ly = layout();
  const int mode_top = std::min(ly.app_dock_y - ly.dock_hit_r(), ly.mode_bar_zone_top());
  const int sw_y = compute_context_switcher_y(
      mode_top, SCREEN_H, LATTER_ROUND_DISPLAY != 0, kAutoFonts.small, kUiScaleMilli);
  const MusicNowPlayingGeom np = compute_music_now_playing_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  const RemoteDpadGeom dp = compute_remote_dpad_geom(current_display_spec());
  LATTER_CHECK(np.spk_caption_y == sw_y);
  LATTER_CHECK(dp.hdr_y == sw_y);

  HostSurfaceFixture fix{};
  fix.fill(0U);
  frame_base_begin();
  const int vis_w = ui::context_switcher_row(
      fix.surf, fix.ctx.cx, sw_y, ly.safe_span(sw_y, dp_px(16)),
      "mdi:garage", "Garage", fix.ctx.font_small, kAutoFonts.small,
      fix.ctx.col_silver, fix.ctx.col_slate, "mdi:map-marker");
  LATTER_CHECK(vis_w > small_ic + dp_px(20));

  const int sx0 = fix.ctx.cx - vis_w / 2;
  const int sx1 = sx0 + vis_w;
  const int y0 = std::max(0, sw_y - small_ic / 2 - 2);
  const int y1 = std::min(SCREEN_H - 1, sw_y + small_ic / 2 + 2);
  int icon_px = 0;
  int caret_px = 0;
  for (int py = y0; py <= y1; ++py) {
    const size_t row_off = static_cast<size_t>(py) * static_cast<size_t>(SCREEN_W);
    for (int px = std::max(0, sx0); px < std::min(SCREEN_W, sx0 + small_ic); ++px) {
      if (fix.pixels[row_off + static_cast<size_t>(px)] != 0U) ++icon_px;
    }
    for (int px = std::max(0, sx1 - small_ic); px < std::min(SCREEN_W, sx1 + 4); ++px) {
      if (fix.pixels[row_off + static_cast<size_t>(px)] != 0U) ++caret_px;
    }
  }
  LATTER_CHECK(icon_px > 20);
  LATTER_CHECK(caret_px > 6);
}

}  // namespace

void run_ui_pages_9geom_tests() {
  test_all_14_pages_and_system_takeovers_rgb565_9geom();
  test_home_hub_d048_button_only_glass_and_conditional_controls();
  test_wcag_palette_and_surface_contrast_9geom();
  test_art_canvas_lut_and_dual_sink_parity_9geom();
  test_rotated_fallback_print_and_adaptive_glass_style();
  test_rodata_lut_spans_blend_glass_and_clipped_pill();
  test_ips_color_compensation_and_bake_lut_d091();
  test_d114_control_tile_grid_and_time_overhaul_9geom();
  test_d122_home_hub_broadcast_bottom_speak_9geom();
  test_d125_home_hub_pill_parity_and_pin_pad_9geom();
  test_d127_action_pill_semantic_glass_9geom();
  test_d130_wake_greeting_9geom();
  test_d132_vstack_autofit_and_proportion_9geom();
  test_page_chrome_and_layout_regressions_9geom();
  test_inline_icon_standard_and_context_switchers_9geom();
}

}  // namespace latter_test
