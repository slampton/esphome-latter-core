#include "test_harness.h"
#include "ui_control_grid.h"
#include "../../components/latter_ui/clock_nixie_internal.h"
#include "../../components/latter_ui/weather_sky_internal.h"

namespace latter_test {

const std::vector<uint8_t> &synthetic_jazzy_lpk2_pack();

namespace {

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
  using namespace latter_ui;
  using namespace latter_core;
  auto &rs = runtime_state();
  rs.nav.gui_page = page_id;
  fix.fill(0U);
  reset_clip_y_band();
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(page_id, compute_active_subpage_id(), 0U, true);
  frame_hits().clear();
  render_active_page(fix.surf, fix.ctx);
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

void test_all_14_pages_and_system_takeovers_rgb565_5geom() {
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

void test_wcag_palette_and_surface_contrast_5geom() {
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

void test_art_canvas_lut_and_dual_sink_parity_5geom() {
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

void test_va_8_profiles_stages_rim_aura_and_psram_eviction() {
  using namespace latter_ui;
  using namespace latter_core;

  const auto &jazzy_pack = latter_test::synthetic_jazzy_lpk2_pack();
  struct ScopedJazzySeed {
    ScopedJazzySeed(const uint8_t *d, size_t n) noexcept {
      runtime_state().voice.dynamic_lpk2_data = d;
      runtime_state().voice.dynamic_lpk2_len = static_cast<uint32_t>(n);
    }
    ~ScopedJazzySeed() noexcept {
      runtime_state().voice.dynamic_lpk2_data = nullptr;
      runtime_state().voice.dynamic_lpk2_len = 0U;
    }
  } jazzy_seed(jazzy_pack.data(), jazzy_pack.size());

  HostSurfaceFixture fix{};
  static constexpr const char *kProfiles[9] = {
      "nebula", "solaris", "reticle",
      "filament", "mirage", "ridge", "bloom", "rim_aura", "jazzy",
  };
  struct StageSpec {
    bool vad;
    bool tts;
    const char *status;
  };
  static constexpr StageSpec kStages[4] = {
      {false, false, "Listening..."},
      {true, false, "Listening..."},
      {false, false, "Thinking..."},
      {false, true, "Responding..."},
  };

  auto count_non_zero = [&]() -> size_t {
    size_t nz = 0U;
    for (uint16_t px : fix.pixels) {
      if (px != 0U) ++nz;
    }
    return nz;
  };

  uint32_t now_ms = 50000U;
  for (const char *prof : kProfiles) {
    now_ms += 1000U;  // Trigger clean gap_reset between profiles
    for (const auto &stg : kStages) {
      for (int f = 0; f < 4; ++f) {
        now_ms += 60U;
        fix.fill(0U);
        dirty_band() = DirtyBandTracker{};
        (void)dirty_band().begin_frame(PageId::HOME, 0, (1U << 5), true);
        frame_base_begin();
        frame_hits().clear();
        SystemTakeoverState st{};
        st.cx = SCREEN_CX;
        st.cy = SCREEN_CY;
        st.now_ms = now_ms;
        st.va_active = true;
        st.va_vad_active = stg.vad;
        st.va_tts_received = stg.tts;
        st.va_status_text = stg.status;
        st.va_visual_profile_opt = prof;
        st.theme_primary = UiColor{66, 116, 83};
        st.col_white = UiColor{255, 255, 255};
        st.col_solaris_gold = UiColor{255, 220, 30};
        render_voice_assistant_overlay(fix.surf, st);
      }
      LATTER_CHECK(count_non_zero() > 0U);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::VA_CANCEL_BTN) != nullptr);
      if (std::string_view(prof) == "rim_aura") {
        // Universal HAL Perimeter SDF center-skip invariant across all 9 geometries
        const size_t center_idx = static_cast<size_t>(SCREEN_CY) * static_cast<size_t>(SCREEN_W) +
                                  static_cast<size_t>(SCREEN_CX);
        LATTER_CHECK(fix.pixels[center_idx] == 0x0000U);
      }
    }
  }

  // Verify D-106 steady-state visual invariants across all 9 geometries:
  // (1) Reticle Speaking preserves subtle crimson-ruby center orb (zero cyan+red white cancellation),
  // (2) Promoted Nebula Speaking avoids flat white blowout at center,
  // (3) Solaris Ready/Listening is calmer than Speaking and Speaking center stays fiery non-white.
  auto render_steady_va = [&](const char *prof, bool tts, const char *status, int frames) {
    now_ms += 1000U;  // Clean gap_reset
    for (int f = 0; f < frames; ++f) {
      now_ms += 60U;
      fix.fill(0U);
      dirty_band() = DirtyBandTracker{};
      (void)dirty_band().begin_frame(PageId::HOME, 0, (1U << 5), true);
      frame_base_begin();
      frame_hits().clear();
      SystemTakeoverState st{};
      st.cx = SCREEN_CX;
      st.cy = SCREEN_CY;
      st.now_ms = now_ms;
      st.va_active = true;
      st.va_vad_active = false;
      st.va_tts_received = tts;
      st.va_status_text = status;
      st.va_visual_profile_opt = prof;
      st.theme_primary = UiColor{66, 116, 83};
      st.col_white = UiColor{255, 255, 255};
      st.col_solaris_gold = UiColor{255, 220, 30};
      render_voice_assistant_overlay(fix.surf, st);
    }
  };
  auto decode_px = [](uint16_t hw, int &r8, int &g8, int &b8) {
    const uint16_t raw = decode_hw_rgb565_raw(hw);
    const int r5 = static_cast<int>((raw >> 11) & 0x1FU);
    const int g6 = static_cast<int>((raw >> 5) & 0x3FU);
    const int b5 = static_cast<int>(raw & 0x1FU);
    r8 = (r5 << 3) | (r5 >> 2);
    g8 = (g6 << 2) | (g6 >> 4);
    b8 = (b5 << 3) | (b5 >> 2);
  };
  auto frame_luma_sum = [&]() -> uint64_t {
    uint64_t sum = 0U;
    for (uint16_t hw : fix.pixels) {
      if (hw == 0U) continue;
      int r = 0, g = 0, b = 0;
      decode_px(hw, r, g, b);
      sum += static_cast<uint64_t>(r + g + b);
    }
    return sum;
  };
  const size_t center_px_idx = static_cast<size_t>(SCREEN_CY) * static_cast<size_t>(SCREEN_W) +
                               static_cast<size_t>(SCREEN_CX);

  render_steady_va("reticle", true, "Responding...", 12);
  {
    int r = 0, g = 0, b = 0;
    decode_px(fix.pixels[center_px_idx], r, g, b);
    LATTER_CHECK(r >= 120 && r > g + 40 && r > b + 40 && g <= 155);
  }

  render_steady_va("nebula", true, "Responding...", 12);
  {
    int r = 0, g = 0, b = 0;
    decode_px(fix.pixels[center_px_idx], r, g, b);
    LATTER_CHECK((r + g + b) > 40);
    LATTER_CHECK(!(r >= 245 && g >= 240 && b >= 240));
  }

  render_steady_va("solaris", false, "Listening...", 12);
  const uint64_t solaris_idle_luma = frame_luma_sum();
  render_steady_va("solaris", true, "Responding...", 12);
  const uint64_t solaris_speak_luma = frame_luma_sum();
  {
    int r = 0, g = 0, b = 0;
    decode_px(fix.pixels[center_px_idx], r, g, b);
    LATTER_CHECK(r >= 120);
    LATTER_CHECK(!(r >= 248 && g >= 240 && b >= 200));
    LATTER_CHECK(solaris_idle_luma > 0U && solaris_idle_luma < solaris_speak_luma);
  }

  render_steady_va("filament", false, "Listening...", 12);
  {
    uint64_t lit_count = 0U, sum_r = 0U, sum_b = 0U, white_clip = 0U;
    for (uint16_t hw : fix.pixels) {
      if (hw == 0U) continue;
      int r = 0, g = 0, b = 0;
      decode_px(hw, r, g, b);
      ++lit_count;
      sum_r += static_cast<uint64_t>(r);
      sum_b += static_cast<uint64_t>(b);
      if (r >= 248 && g >= 248 && b >= 248) ++white_clip;
    }
    LATTER_CHECK(lit_count > 0U);
    LATTER_CHECK(sum_b > sum_r + lit_count * 45U);
    LATTER_CHECK(white_clip == 0U);
  }

  // Verify D-109 Jazzy dynamic theme_primary collar recoloring across all 9 geometries
  {
    auto render_jazzy_with_theme = [&](UiColor theme_c) -> std::vector<uint16_t> {
      now_ms += 1000U;  // Clean gap_reset so animation phase matches identically
      fix.fill(0U);
      dirty_band() = DirtyBandTracker{};
      (void)dirty_band().begin_frame(PageId::HOME, 0, (1U << 5), true);
      frame_base_begin();
      frame_hits().clear();
      SystemTakeoverState st{};
      st.cx = SCREEN_CX;
      st.cy = SCREEN_CY;
      st.now_ms = now_ms;
      st.va_active = true;
      st.va_status_text = "Listening...";
      st.va_visual_profile_opt = "jazzy";
      st.theme_primary = theme_c;
      st.col_white = UiColor{255, 255, 255};
      st.col_solaris_gold = UiColor{255, 220, 30};
      render_voice_assistant_overlay(fix.surf, st);
      return fix.pixels;
    };
    const std::vector<uint16_t> steel_px = render_jazzy_with_theme(UiColor{107, 142, 158});
    const std::vector<uint16_t> coral_px = render_jazzy_with_theme(UiColor{224, 106, 94});
    size_t diff_cnt = 0U;
    for (size_t i = 0U; i < steel_px.size(); ++i) {
      if (steel_px[i] != coral_px[i]) ++diff_cnt;
    }
    LATTER_CHECK(diff_cnt > 100U);
  }

  // Verify PSRAM eviction & lazy rebuild for wave, perimeter, volumetric & character VA caches
  evict_registered_psram_caches();
  for (const char *prof : {"rim_aura", "filament", "mirage", "ridge", "nebula", "solaris", "jazzy"}) {
    now_ms += 60U;
    fix.fill(0U);
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::HOME, 0, (1U << 5), true);
    frame_base_begin();
    SystemTakeoverState st{};
    st.cx = SCREEN_CX;
    st.cy = SCREEN_CY;
    st.now_ms = now_ms;
    st.va_active = true;
    st.va_tts_received = true;
    st.va_status_text = "Responding...";
    st.va_visual_profile_opt = prof;
    st.theme_primary = UiColor{107, 142, 158};
    st.col_white = UiColor{255, 255, 255};
    st.col_solaris_gold = UiColor{255, 220, 30};
    render_voice_assistant_overlay(fix.surf, st);
    LATTER_CHECK(count_non_zero() > 0U);
  }
  evict_registered_psram_caches();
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

void test_nixie_physical_clock_d118_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  populate_rich_host_state(fix.ctx);
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();

  // 1. Adaptive 4-tube vs 6-tube layout & bezel-safe separation across all 9 geometries
  const bool expect_six = (!LATTER_ROUND_DISPLAY && (SCREEN_W >= 600));
  const NixieClockLayout ly_sec = compute_nixie_clock_layout(SCREEN_CX, SCREEN_CY, true);
  const NixieClockLayout ly_min = compute_nixie_clock_layout(SCREEN_CX, SCREEN_CY, false);
  LATTER_CHECK(ly_sec.six_tube == expect_six);
  LATTER_CHECK(ly_sec.tube_count == (expect_six ? 6 : 4));
  LATTER_CHECK(ly_sec.colon_count == (expect_six ? 2 : 1));
  LATTER_CHECK(!ly_min.six_tube && ly_min.tube_count == 4 && ly_min.colon_count == 1);

  auto check_layout_bounds = [](const NixieClockLayout &ly) {
    LATTER_CHECK(ly.top_y0 >= 0 && ly.bot_y1 <= SCREEN_H);
    const int date_gap = LATTER_ROUND_DISPLAY ? dp_px(16) : dp_px(24);
    const int min_hdr_y = LATTER_ROUND_DISPLAY
                              ? std::max(dp_px(36), kAutoFonts.date / 2 + dp_px(24))
                              : std::max(dp_px(28), kAutoFonts.date / 2 + dp_px(18));
    const int hdr_y = std::max(min_hdr_y, ly.top_y0 - (kAutoFonts.date / 2) - date_gap);
    LATTER_CHECK(ly.top_y0 - (hdr_y + kAutoFonts.date / 2) >= dp_px(12));
    for (int i = 0; i < ly.tube_count; ++i) {
      const auto &tr = ly.tubes[i];
      LATTER_CHECK(tr.x0 >= 0 && tr.x0 + tr.w <= SCREEN_W);
      LATTER_CHECK(tr.base_h >= 6 && tr.y0 - tr.pip_h >= 0 && tr.y0 + tr.h + tr.base_h <= SCREEN_H);
      if (i > 0) {
        LATTER_CHECK(tr.x0 > ly.tubes[i - 1].x0 + ly.tubes[i - 1].w);
      }
      if (LATTER_ROUND_DISPLAY) {
        const int r_top = (tr.w * 44) / 100;
        const int y_sh = tr.y0 + r_top;
        const int y_sb = tr.y0 + tr.h + tr.base_h - 1;
        LATTER_CHECK(is_inside_bezel_for(tr.x0, y_sh, SCREEN_W, SCREEN_H, true, LATTER_IS_WEARABLE != 0, 2, LATTER_CORNER_R));
        LATTER_CHECK(is_inside_bezel_for(tr.x0 + tr.w - 1, y_sh, SCREEN_W, SCREEN_H, true, LATTER_IS_WEARABLE != 0, 2, LATTER_CORNER_R));
        LATTER_CHECK(is_inside_bezel_for(tr.x0, y_sb, SCREEN_W, SCREEN_H, true, LATTER_IS_WEARABLE != 0, 2, LATTER_CORNER_R));
        LATTER_CHECK(is_inside_bezel_for(tr.x0 + tr.w - 1, y_sb, SCREEN_W, SCREEN_H, true, LATTER_IS_WEARABLE != 0, 2, LATTER_CORNER_R));
      }
    }
  };
  check_layout_bounds(ly_sec);
  check_layout_bounds(ly_min);

  auto count_warm_neon_pixels = [&](const std::vector<uint16_t> &px) -> int {
    int warm = 0;
    for (uint16_t raw : px) {
      const uint8_t r = static_cast<uint8_t>(((raw >> 11) & 0x1FU) << 3);
      const uint8_t g = static_cast<uint8_t>(((raw >> 5) & 0x3FU) << 2);
      const uint8_t b = static_cast<uint8_t>((raw & 0x1FU) << 3);
      if (r >= 176U && r > g && g > b) ++warm;
    }
    return warm;
  };

  // 2. Pure OLED #000000 corners, warm neon pixels & dirty-band scissor isolation
  reset_nixie_anim_state();
  prefs.clock_face = static_cast<uint8_t>(ClockFaceStyle::NixieTube);
  prefs.screensaver_style = 0U;        // "Clock Face"
  prefs.screensaver_clock_face = 0U;   // "Match Clock Face"
  prefs.time_format = 1U;
  fix.ctx.clock_face_style_opt = "nixie_tube";
  fix.ctx.now.hour = 9;
  fix.ctx.now.minute = 58;
  fix.ctx.now.second = 0;
  fix.ctx.now_ms = 50000U;

  for (bool show_sec : {true, false}) {
    prefs.show_clock_seconds = show_sec;
    reset_nixie_anim_state();
    fix.fill(0U);
    render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                      ClockRenderMode::ActiveApp);
    LATTER_CHECK(fix.pixels[0] == 0U);
    LATTER_CHECK(fix.pixels[static_cast<size_t>(SCREEN_W) * static_cast<size_t>(SCREEN_H) - 1U] == 0U);
    LATTER_CHECK(count_warm_neon_pixels(fix.pixels) > 200);
    LATTER_CHECK(!is_nixie_animating(fix.ctx.now_ms));
    LATTER_CHECK(!clock_face_needs_live_anim(static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                                             prefs, rs, fix.ctx.now_ms, false));
  }
  // Minimal 3D-curved cylindrical base collar renders cleanly above bot_y1, with pure #000000 below bot_y1
  {
    const bool prev_wx = prefs.clock_show_weather;
    const bool prev_al = prefs.clock_show_alarm;
    prefs.clock_show_weather = false;
    prefs.clock_show_alarm = false;
    prefs.show_clock_seconds = false;
    reset_nixie_anim_state();
    fix.fill(0U);
    render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                      ClockRenderMode::ActiveApp);
    int collar_lit = 0;
    const auto &t0 = ly_min.tubes[0];
    for (int y = t0.y0 + t0.h; y < t0.y0 + t0.h + t0.base_h; ++y) {
      const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
      for (int x = t0.x0; x < t0.x0 + t0.w; ++x) {
        if (fix.pixels[row + static_cast<size_t>(x)] != 0U) ++collar_lit;
      }
    }
    LATTER_CHECK(collar_lit > t0.w * 2);
    for (int y = ly_min.bot_y1; y < SCREEN_H; ++y) {
      const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
      for (int x = 0; x < SCREEN_W; ++x) {
        LATTER_CHECK(fix.pixels[row + static_cast<size_t>(x)] == 0U);
      }
    }
    prefs.clock_show_weather = prev_wx;
    prefs.clock_show_alarm = prev_al;
  }
  verify_scissor_band_isolation(fix, PageId::CLOCK, 110, 249);

  // 3. CrossFade (~280 ms) & HourlyRoll (> 900 ms) transitions + strict 0-FPS idle settle
  prefs.show_clock_seconds = false;
  reset_nixie_anim_state();
  fix.ctx.now.hour = 9;
  fix.ctx.now.minute = 58;
  fix.ctx.now.second = 0;
  fix.ctx.now_ms = 50000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(!is_nixie_animating(50000U));

  // Minute change 09:58 -> 09:59 triggers 280 ms incandescent CrossFade
  fix.ctx.now.minute = 59;
  fix.ctx.now_ms = 110000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(is_nixie_animating(110000U));

  fix.ctx.now_ms = 110120U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(is_nixie_animating(110120U));
  LATTER_CHECK(count_warm_neon_pixels(fix.pixels) > 200);

  fix.ctx.now_ms = 110300U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(!is_nixie_animating(110300U));

  // Genuine top-of-hour rollover 09:59 -> 10:00 triggers staggered HourlyRoll (> 900 ms)
  fix.ctx.now.hour = 10;
  fix.ctx.now.minute = 0;
  fix.ctx.now.second = 0;
  fix.ctx.now_ms = 170000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(is_nixie_animating(170000U));

  fix.ctx.now_ms = 170500U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(is_nixie_animating(170500U));
  LATTER_CHECK(count_warm_neon_pixels(fix.pixels) > 200);

  fix.ctx.now_ms = 171500U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(!is_nixie_animating(171500U));

  // Safety auto-expiry without re-rendering
  fix.ctx.now.minute = 1;
  fix.ctx.now_ms = 230000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(is_nixie_animating(230000U));
  LATTER_CHECK(!is_nixie_animating(230600U));

  // 4. Screensaver finite transition scheduling via compute_post_frame_schedule()
  rs.nav.display_power_state = 1;
  reset_nixie_anim_state();
  fix.ctx.now.hour = 10;
  fix.ctx.now.minute = 1;
  fix.ctx.now.second = 0;
  fix.ctx.now_ms = 260000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::Screensaver);
  FrameRenderPlan ss_plan{};
  ss_plan.takeover_sig = (1U << 3);
  ss_plan.takeover_st.screensaver_style_opt = "clock_face";
  LATTER_CHECK(!compute_post_frame_schedule(fix.ctx, ss_plan).anim_full);

  fix.ctx.now.minute = 2;
  fix.ctx.now_ms = 320000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::Screensaver);
  LATTER_CHECK(compute_post_frame_schedule(fix.ctx, ss_plan).anim_full);

  fix.ctx.now_ms = 320320U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::Screensaver);
  LATTER_CHECK(!compute_post_frame_schedule(fix.ctx, ss_plan).anim_full);

  // 5. Evictable PSRAM cache drop & clean re-bake
  nixie_cache_drop();
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::Screensaver);
  LATTER_CHECK(count_warm_neon_pixels(fix.pixels) > 200);

  reset_nixie_anim_state();
  nixie_cache_drop();
}

void test_clock_faces_tabular_centering_and_single_twelve_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  populate_rich_host_state(fix.ctx);
  dirty_band() = DirtyBandTracker{};
  auto &prefs = persisted_prefs();
  auto &ws = weather_state();

  // 1. Minimal Digital: zero-jitter 8:50 -> 8:51 (12h, inline AM/PM & :SS lockup)
  prefs.time_format = 0U;
  prefs.clock_show_weather = false;
  prefs.clock_show_alarm = false;
  fix.ctx.now.hour = 8;
  fix.ctx.now.second = 42;
  fix.ctx.now_ms = 80000U;

  for (bool show_sec : {false, true}) {
    prefs.show_clock_seconds = show_sec;
    fix.ctx.now.minute = 50;
    fix.fill(0U);
    render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::MinimalDigital),
                      ClockRenderMode::ActiveApp);
    const std::vector<uint16_t> px_50 = fix.pixels;

    fix.ctx.now.minute = 51;
    fix.fill(0U);
    render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::MinimalDigital),
                      ClockRenderMode::ActiveApp);
    const std::vector<uint16_t> &px_51 = fix.pixels;

    LATTER_CHECK(px_50 != px_51);
    // Left portion of the time band (hour '8' and ':' — well left of the changing '0'/'1' ones digit)
    // must remain 100% bit-identical across 8:50 -> 8:51.
    const int ty0 = std::max(0, SCREEN_CY - dp_px(10) - kAutoFonts.time / 2);
    const int ty1 = std::min(SCREEN_H - 1, SCREEN_CY - dp_px(10) + kAutoFonts.time / 2);
    const int split_x = std::max(1, SCREEN_CX - dp_px(12));
    int lit_left = 0;
    for (int y = ty0; y <= ty1; ++y) {
      const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
      for (int x = 0; x < split_x; ++x) {
        LATTER_CHECK(px_50[row + static_cast<size_t>(x)] == px_51[row + static_cast<size_t>(x)]);
        if (px_50[row + static_cast<size_t>(x)] != 0U) ++lit_left;
      }
    }
    LATTER_CHECK(lit_left > 20);
  }

  // 2. Minimal Digital complication centering: "[sun] 43°  Sunny" centered within <= 4 px of SCREEN_CX
  prefs.clock_show_weather = true;
  prefs.clock_show_alarm = false;
  prefs.show_clock_seconds = false;
  ws.condition = "sunny";
  ws.sun_state = "above_horizon";
  ws.temperature = 43.0f;
  fix.ctx.now.hour = 8;
  fix.ctx.now.minute = 48;  // (8*60+48)%16 == 0 -> micro-orbit ox == 0 for exact centering check
  fix.ctx.now.second = 0;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::MinimalDigital),
                    ClockRenderMode::Screensaver);
  const int comp_y0 = std::min(SCREEN_H - 1, SCREEN_CY - dp_px(10) + kAutoFonts.ambient_time / 2 + dp_px(4));
  int min_x = SCREEN_W, max_x = -1;
  for (int y = comp_y0; y < SCREEN_H; ++y) {
    const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
    for (int x = 0; x < SCREEN_W; ++x) {
      if (fix.pixels[row + static_cast<size_t>(x)] != 0U) {
        if (x < min_x) min_x = x;
        if (x > max_x) max_x = x;
      }
    }
  }
  LATTER_CHECK(min_x < max_x);
  const int comp_mid = (min_x + max_x) / 2;
  LATTER_CHECK(std::abs(comp_mid - SCREEN_CX) <= 4);

  // 3. Poster Stack: zero-jitter 08:50 -> 08:51 preserves upper HH block identically
  prefs.clock_show_weather = false;
  prefs.clock_show_alarm = false;
  prefs.show_clock_seconds = false;
  fix.ctx.now.hour = 8;
  fix.ctx.now.minute = 50;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::PosterStack),
                    ClockRenderMode::ActiveApp);
  const std::vector<uint16_t> ps_50 = fix.pixels;
  fix.ctx.now.minute = 51;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::PosterStack),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(ps_50 != fix.pixels);
  const int ps_hh_bot = std::max(1, SCREEN_CY - dp_px(18));
  for (int y = 0; y < ps_hh_bot; ++y) {
    const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
    for (int x = 0; x < SCREEN_W; ++x) {
      LATTER_CHECK(ps_50[row + static_cast<size_t>(x)] == fix.pixels[row + static_cast<size_t>(x)]);
    }
  }

  // 4. Hybrid Ring & Chronograph: single 12:00 cardinal baton (centerline lit at 12 o'clock)
  for (ClockFaceStyle dial_face : {ClockFaceStyle::HybridRing, ClockFaceStyle::Chronograph}) {
    prefs.show_clock_seconds = true;
    prefs.clock_show_weather = true;
    fix.ctx.now.hour = 8;
    fix.ctx.now.minute = 51;
    fix.ctx.now.second = 25;  // Keep seconds hand/tip away from 12:00
    fix.fill(0U);
    render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(dial_face), ClockRenderMode::ActiveApp);

    const bool is_wide = (SCREEN_W * 100 >= SCREEN_H * 135);
    const int dial_cx = is_wide ? ((SCREEN_W * 34) / 100) : SCREEN_CX;
    const int r_dial = is_wide
                           ? std::min((SCREEN_H * 44) / 100, (SCREEN_W * 28) / 100)
                           : canvas_px((dial_face == ClockFaceStyle::HybridRing) ? 220 : 222);
    int twelve_lit = 0;
    const int y_top = std::max(0, SCREEN_CY - r_dial + 2);
    const int y_bot = std::min(SCREEN_H - 1, SCREEN_CY - r_dial + std::max(6, (r_dial * 8) / 100));
    for (int y = y_top; y <= y_bot; ++y) {
      const uint16_t raw = fix.pixels[static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(dial_cx)];
      const uint8_t r = static_cast<uint8_t>(((raw >> 11) & 0x1FU) << 3);
      const uint8_t g = static_cast<uint8_t>(((raw >> 5) & 0x3FU) << 2);
      const uint8_t b = static_cast<uint8_t>((raw & 0x1FU) << 3);
      if (r >= 200U && g >= 200U && b >= 200U) ++twelve_lit;
    }
    LATTER_CHECK(twelve_lit >= 3);
  }
}

}  // namespace

void test_split_flap_mechanical_flip_d118_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  populate_rich_host_state(fix.ctx);
  auto &prefs = persisted_prefs();
  prefs.clock_face = static_cast<uint8_t>(ClockFaceStyle::SplitFlap);
  prefs.time_format = 0U;
  prefs.show_clock_seconds = true;
  prefs.clock_show_weather = true;
  prefs.clock_show_alarm = false;
  fix.ctx.clock_face_style_opt = "split_flap";

  auto count_diff = [](const std::vector<uint16_t> &a, const std::vector<uint16_t> &b) -> int {
    int diff = 0;
    const size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
      if (a[i] != b[i]) ++diff;
    }
    return diff;
  };

  reset_split_flap_state();
  split_flap_cache_drop();

  // 1. Initial settled 08:50 frame -> 0 FPS idle
  fix.ctx.now.hour = 8;
  fix.ctx.now.minute = 50;
  fix.ctx.now.second = 59;
  fix.ctx.now_ms = 50000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(!is_split_flap_animating(50000U));
  const std::vector<uint16_t> prev_px = fix.pixels;

  // 2. Minute change 08:50 -> 08:51 starts 540 ms mechanical flip
  fix.ctx.now.minute = 51;
  fix.ctx.now.second = 0;
  fix.ctx.now_ms = 60000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(is_split_flap_animating(60000U));

  // Phase 1 (t = 140 ms): falling upper leaf
  fix.ctx.now_ms = 60140U;
  LATTER_CHECK(is_split_flap_animating(60140U));
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  const std::vector<uint16_t> p1_px = fix.pixels;

  // Dirty-band scissor isolation during an active mid-flip frame
  verify_scissor_band_isolation(fix, PageId::CLOCK, 110, 249);

  // Phase 2 (t = 390 ms): unfolding lower leaf
  fix.ctx.now_ms = 60390U;
  LATTER_CHECK(is_split_flap_animating(60390U));
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  const std::vector<uint16_t> p2_px = fix.pixels;

  // Safety margin keeps is_split_flap_animating() true at t = 550 ms so prepare_frame_plan() runs the settle frame
  fix.ctx.now_ms = 60550U;
  LATTER_CHECK(is_split_flap_animating(60550U));
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  const std::vector<uint16_t> cur_px = fix.pixels;
  // Settle frame clears anim_start_ms -> strictly 0 FPS idle
  LATTER_CHECK(!is_split_flap_animating(60550U));

  LATTER_CHECK(count_diff(prev_px, p1_px) > 100);
  LATTER_CHECK(count_diff(p1_px, p2_px) > 100);
  LATTER_CHECK(count_diff(p2_px, cur_px) > 100);
  LATTER_CHECK(count_diff(prev_px, cur_px) > 50);

  // 3. PSRAM eviction & re-bake safety on subsequent minute flip (08:51 -> 08:52)
  split_flap_cache_drop();
  fix.ctx.now.minute = 52;
  fix.ctx.now_ms = 120000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  fix.ctx.now_ms = 120200U;
  LATTER_CHECK(is_split_flap_animating(120200U));
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(count_diff(cur_px, fix.pixels) > 100);
  fix.ctx.now_ms = 120600U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(!is_split_flap_animating(120600U));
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

void test_wave4_ui_regressions_9geom() {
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

void test_p4_telemetry_perf_fixes_9geom() {
  using namespace latter_core;
  using namespace latter_ui;

  // 1. Power-of-2 256-entry fast_sin/fast_cos/fast_sincos accuracy, negative wrap & large-angle fmod fallback.
  {
    float max_sin_err = 0.0f;
    float max_cos_err = 0.0f;
    for (int i = -500; i <= 500; ++i) {
      const float rad = static_cast<float>(i) * (40.0f * PI_F / 1000.0f);
      const float fs = fast_sin(rad);
      const float fc = fast_cos(rad);
      float sc_s = 0.0f, sc_c = 0.0f;
      fast_sincos(rad, sc_s, sc_c);
      LATTER_CHECK(std::fabs(fs - sc_s) < 1e-6f);
      LATTER_CHECK(std::fabs(fc - sc_c) < 1e-6f);
      max_sin_err = std::max(max_sin_err, std::fabs(fs - std::sin(rad)));
      max_cos_err = std::max(max_cos_err, std::fabs(fc - std::cos(rad)));
    }
    LATTER_CHECK(max_sin_err < 2.5e-4f);
    LATTER_CHECK(max_cos_err < 2.5e-4f);
    for (float edge : {-1e-4f, -PI_F, -1.5f * PI_F, 1e6f, -1e6f}) {
      float s = 0.0f, c = 0.0f;
      fast_sincos(edge, s, c);
      LATTER_CHECK(std::isfinite(s) && std::isfinite(c));
      LATTER_CHECK(std::fabs(s - std::sin(edge)) < 5e-3f);
      LATTER_CHECK(std::fabs(c - std::cos(edge)) < 5e-3f);
    }
  }

  // 2. Cached render_lunar_halo bit-for-bit parity across endian modes 1..4, clip-band preservation,
  //    phase/fog invalidation, and clean rebuild after PSRAM cache eviction.
  {
    HostSurfaceFixture fix{};
    const int saved_endian = active_frame_endian_mode();
    const int moon_r = std::max(28, std::min(SCREEN_W, SCREEN_H) / 6);
    for (int mode : {1, 2, 3, 4}) {
      evict_registered_psram_caches();
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
      const uint16_t bg_hw = encode_hw_rgb565(UiColor{10, 18, 36});
      fix.fill(bg_hw);
      reset_clip_y_band();
      render_lunar_halo(fix.surf, SCREEN_CX, SCREEN_CY, moon_r, false, 0.5);
      const std::vector<uint16_t> cold_px = fix.pixels;
      bool changed = false;
      for (uint16_t px : cold_px) {
        if (px != bg_hw) {
          changed = true;
          break;
        }
      }
      LATTER_CHECK(changed);

      // Warm cache hit must match cold bake bit-for-bit.
      fix.fill(bg_hw);
      render_lunar_halo(fix.surf, SCREEN_CX, SCREEN_CY, moon_r, false, 0.5);
      LATTER_CHECK(fix.pixels == cold_px);

      if (mode == 1) {
        // Clip-band preservation on cached hit.
        const int cy0 = std::max(0, SCREEN_CY - 8);
        const int cy1 = std::min(SCREEN_H - 1, SCREEN_CY + 8);
        const uint16_t kSent = 0x1357U;
        fix.fill(kSent);
        set_clip_y_band(cy0, cy1);
        render_lunar_halo(fix.surf, SCREEN_CX, SCREEN_CY, moon_r, false, 0.5);
        reset_clip_y_band();
        bool in_band_changed = false;
        for (int y = 0; y < SCREEN_H; ++y) {
          const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
          if (y < cy0 || y > cy1) {
            for (int x = 0; x < SCREEN_W; ++x) {
              LATTER_CHECK(fix.pixels[row + static_cast<size_t>(x)] == kSent);
            }
          } else {
            for (int x = 0; x < SCREEN_W; ++x) {
              if (fix.pixels[row + static_cast<size_t>(x)] != kSent) in_band_changed = true;
            }
          }
        }
        LATTER_CHECK(in_band_changed);

        // Phase bucket & fog/mist change invalidates cached halo cleanly.
        fix.fill(bg_hw);
        render_lunar_halo(fix.surf, SCREEN_CX, SCREEN_CY, moon_r, false, 0.12);
        LATTER_CHECK(fix.pixels != cold_px);

        fix.fill(bg_hw);
        render_lunar_halo(fix.surf, SCREEN_CX, SCREEN_CY, moon_r, true, 0.5);
        LATTER_CHECK(fix.pixels != cold_px);

        // Full PSRAM cache eviction rebuilds identically to cold bake.
        evict_registered_psram_caches();
        fix.fill(bg_hw);
        render_lunar_halo(fix.surf, SCREEN_CX, SCREEN_CY, moon_r, false, 0.5);
        LATTER_CHECK(fix.pixels == cold_px);
      }
    }
    active_frame_endian_mode() = saved_endian;
    evict_registered_psram_caches();
  }

  // 3. Mid-download remote_album_art suppression: inflight_art_url non-empty hides half-decoded art
  //    buffer on PageId::MUSIC and resumes cleanly once download completes.
  {
    HostSurfaceFixture fix{};
    populate_rich_host_state(fix.ctx);
    auto &rs = runtime_state();
    auto &ms = media_state();
    ms.is_local = false;
    ms.playing = true;
    rs.nav.gui_page = PageId::MUSIC;
    rs.music.view = MusicView::NOW_PLAYING;
    fix.ctx.music_fullscreen_art_opt = "Full";

    const int aw = 64, ah = 64;
    std::vector<uint16_t> red_art(static_cast<size_t>(aw * ah),
                                  encode_hw_rgb565_unmapped(UiColor{220, 40, 40}));
    fix.ctx.album_art = ArtImageView{};
    fix.ctx.remote_album_art = ArtImageView{red_art.data(), aw, ah};

    art_canvas_drop_all();
    rs.music.inflight_art_url = "http://ha.local/api/latter/art/track_42";
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_music_page(fix.surf, fix.ctx);
    LATTER_CHECK(!backdrop_active());

    rs.music.inflight_art_url.clear();
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_music_page(fix.surf, fix.ctx);
    LATTER_CHECK(backdrop_active());
    art_canvas_drop_all();
  }

  // 4. Baked rain/storm horizon mist + 3-way cloud blitter & merged ray+cloud band tiling parity
  //    across endian modes 1..4 (including daytime partlycloudy & sunny crepuscular rays).
  {
    HostSurfaceFixture fix{};
    const int saved_endian = active_frame_endian_mode();
    for (int mode : {1, 2, 3, 4}) {
      evict_registered_psram_caches();
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
      for (const char *cond : {"lightning-rainy", "pouring", "rainy", "partlycloudy", "sunny"}) {
        for (uint32_t t_ms : {12000U, 12060U}) {
          fix.fill(0U);
          frame_base_begin();
          render_weather_motion_wallpaper(fix.surf, SCREEN_CX, SCREEN_CY, t_ms, cond, false, 0.5,
                                          layout().celestial_x, layout().celestial_y, 0.0f, 0.0f, true);
          size_t lit = 0U;
          for (size_t i = 0U; i < fix.pixels.size(); i += 13U) {
            if (fix.pixels[i] != 0U) ++lit;
          }
          LATTER_CHECK(lit > 64U);
        }
      }
    }
    // Partial calm-sky band strictly above Home dock preserves dock sentinel rows (zero dock draw/alloc).
    fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, 1);
    populate_rich_host_state(fix.ctx);
    runtime_state().nav.gui_page = PageId::HOME;
    runtime_state().nav.home_subpage = HomeSubpage::MAIN;
    const int dock_top = std::max(8, layout().dock_y - layout().dock_r - 12);
    verify_scissor_band_isolation(fix, PageId::HOME, 0, dock_top - 4);
    active_frame_endian_mode() = saved_endian;
    evict_registered_psram_caches();
  }

  // 5. Volumetric VA (Nebula & Solaris) 8-byte L2-resident polar grid, LUT glow discs & bounded trig
  //    across all VA stages, endian modes 1 & 3, and PSRAM cache eviction.
  {
    HostSurfaceFixture fix{};
    const int saved_endian = active_frame_endian_mode();
    SystemTakeoverState st{};
    st.cx = SCREEN_CX;
    st.cy = SCREEN_CY;
    st.now_ms = 50000U;
    st.va_active = true;
    st.theme_primary = UiColor{0x5A, 0x9C, 0xC8};
    st.col_white = UiColor{255, 255, 255};
    st.col_solaris_gold = UiColor{255, 220, 30};

    for (int mode : {1, 3}) {
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
      for (const char *prof : {"nebula", "solaris"}) {
        st.va_visual_profile_opt = prof;
        for (int stage = 0; stage < 4; ++stage) {
          st.va_vad_active = (stage == 1);
          st.va_status_text = (stage == 2) ? "Thinking..." : ((stage == 3) ? "Responding..." : "Listening...");
          st.va_tts_received = (stage == 3);
          st.now_ms += 40U;
          fix.fill(0U);
          frame_base_begin();
          render_voice_assistant_overlay(fix.surf, st);
          size_t non_black = 0U;
          for (size_t i = 0U; i < fix.pixels.size(); i += 11U) {
            if (fix.pixels[i] != 0U) ++non_black;
          }
          LATTER_CHECK(non_black > 32U);
        }
      }
    }
    active_frame_endian_mode() = saved_endian;
    evict_registered_psram_caches();
    fix.fill(0U);
    frame_base_begin();
    st.va_visual_profile_opt = "solaris";
    st.now_ms += 40U;
    render_voice_assistant_overlay(fix.surf, st);
    evict_registered_psram_caches();
  }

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

    // Non-staggered reference at t0
    set_cloud_bake_stagger_for_test(false);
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

void run_lpk2_fuzz_tests();

void run_ui_rgb565_5geom_tests() {
  test_all_14_pages_and_system_takeovers_rgb565_5geom();
  test_home_hub_d048_button_only_glass_and_conditional_controls();
  test_wcag_palette_and_surface_contrast_5geom();
  test_art_canvas_lut_and_dual_sink_parity_5geom();
  test_rotated_fallback_print_and_adaptive_glass_style();
  test_additive_cold_boot_sky_and_celestial_d085();
  test_weather_forecast_and_music_lyrics_invariants_9geom();
  test_rodata_lut_spans_blend_glass_and_clipped_pill();
  test_tiered_psram_evictor_and_lunar_disc_shading();
  test_ips_color_compensation_and_bake_lut_d091();
  test_va_8_profiles_stages_rim_aura_and_psram_eviction();
  test_volumetric_weather_sky_engine_d107_9geom();
  test_d114_control_tile_grid_and_time_overhaul_9geom();
  test_nixie_physical_clock_d118_9geom();
  test_clock_faces_tabular_centering_and_single_twelve_9geom();
  test_split_flap_mechanical_flip_d118_9geom();
  test_d122_home_hub_broadcast_bottom_speak_9geom();
  test_d125_home_hub_pill_parity_and_pin_pad_9geom();
  test_d127_action_pill_semantic_glass_9geom();
  test_d128_weather_polish_9geom();
  test_d130_wake_greeting_9geom();
  test_d132_vstack_autofit_and_proportion_9geom();
  test_wave4_ui_regressions_9geom();
  test_weather_sky_psram_eviction_uaf_guard_9geom();
  test_inline_icon_standard_and_context_switchers_9geom();
  test_p4_telemetry_perf_fixes_9geom();
  test_pocket_s3_perf_and_stagger_regressions_9geom();
  run_lpk2_fuzz_tests();
}

}  // namespace latter_test
