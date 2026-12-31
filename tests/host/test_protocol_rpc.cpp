#include "test_harness.h"

namespace latter_test {

namespace {

void test_protocol_v1_and_rpc() {
  static_assert(static_cast<size_t>(latter_core::RemoteLiveField::CATALOG_REV) == 0U);
  static_assert(static_cast<size_t>(latter_core::RemoteLiveField::ACTIVE_SLOT) == 1U);
  static_assert(static_cast<size_t>(latter_core::RemoteLiveField::CONFIGURED_COUNT) == 2U);
  static_assert(static_cast<size_t>(latter_core::RemoteLiveField::SLOT_STATES) == 3U);
  static_assert(static_cast<size_t>(latter_core::RemoteLiveField::VOL_TARGET_NAME) == 4U);
  static_assert(static_cast<size_t>(latter_core::RemoteLiveField::VOL_PCT) == 5U);
  static_assert(static_cast<size_t>(latter_core::RemoteLiveField::VOL_MUTED) == 6U);
  static_assert(static_cast<size_t>(latter_core::RemoteLiveField::VOL_CAPS) == 7U);
  static_assert(static_cast<size_t>(latter_core::RemoteLiveField::REMOTE_CAPS) == 8U);
  static_assert(static_cast<size_t>(latter_core::RemoteLiveField::SESSION_ACTIVE) == 9U);
  static_assert(static_cast<size_t>(latter_core::RemoteLiveField::COUNT) == 10U);

  latter_core::reset_all_proto_rev_guards();
  auto &rem = latter_core::remote_state();
  LATTER_CHECK(rem.catalog_epoch == 0 && rem.catalog_rev == 0);
  LATTER_CHECK(rem.live_epoch == 0 && rem.live_rev == 0);

  const std::string rc_data =
      R"({"chunk_index":0,"chunk_count":1,"total_count":2,"slots_meta":[)"
      R"({"i":1,"n":"Apple TV","id":"remote.apple_tv","k":"remote","a":"living"},)"
      R"({"i":2,"n":"Living TV","id":"media_player.tv","k":"media_player","a":"living"}]})";
  LATTER_CHECK(latter_core::parse_proto_remote_catalog_payload(build_proto_json_packet(100, 1, rc_data)));
  LATTER_CHECK(rem.catalog_epoch == 100 && rem.catalog_rev == 1 && rem.catalog_slots.size() == 2U);

  auto make_rl = [](int active_slot, const char *vol_pct_json, bool muted, int vol_caps,
                    int rem_caps, bool sess_active) {
    std::string d;
    latter_core::JsonWriter jw(d);
    jw.begin_object();
    jw.kv_int("catalog_rev", 1);
    jw.kv_int("active_slot", active_slot);
    jw.kv_int("configured_count", 2);
    jw.kv_str("slot_states", "10");
    jw.kv_str("vol_target_name", "Marantz AVR");
    jw.key("vol_pct");
    jw.val_raw(vol_pct_json);
    jw.kv_bool("vol_muted", muted);
    jw.kv_int("vol_caps", vol_caps);
    jw.kv_int("remote_caps", rem_caps);
    jw.kv_bool("session_active", sess_active);
    jw.end_object();
    return d;
  };

  LATTER_CHECK(latter_core::parse_proto_remote_live_payload(
      build_proto_json_packet(100, 1, make_rl(2, "42", true, 15, 1, true))));
  LATTER_CHECK(rem.live_epoch == 100 && rem.live_rev == 1 && rem.active_slot == 1 && rem.configured_count == 2);
  LATTER_CHECK(rem.catalog_slots[0].is_on && !rem.catalog_slots[1].is_on);
  LATTER_CHECK(rem.vol_target_name == "Marantz AVR" && rem.vol_pct == 42 && rem.vol_muted &&
               rem.vol_caps == 15U && rem.remote_caps == latter_core::kRemCapTextInput &&
               rem.session_active);

  // Nullable/empty vol_pct -> -1; out-of-range vol_pct clamps to 0..100
  LATTER_CHECK(latter_core::parse_proto_remote_live_payload(
      build_proto_json_packet(100, 2, make_rl(2, "null", false, 2, 0, false))));
  LATTER_CHECK(rem.vol_pct == -1 && !rem.vol_muted && rem.vol_caps == 2U && rem.remote_caps == 0U &&
               !rem.session_active);

  LATTER_CHECK(latter_core::parse_proto_remote_live_payload(
      build_proto_json_packet(100, 3, make_rl(2, "135", false, 2, 0, false))));
  LATTER_CHECK(rem.vol_pct == 100);

  LATTER_CHECK(!latter_core::parse_proto_remote_live_payload(
      build_proto_json_packet(100, 3, make_rl(9, "135", false, 2, 0, false))));
  LATTER_CHECK(rem.active_slot == 1);

  LATTER_CHECK(latter_core::parse_proto_remote_live_payload(
      build_proto_json_packet(100, 4, make_rl(3, "135", false, 2, 0, false))));
  LATTER_CHECK(rem.live_epoch == 100 && rem.live_rev == 4 && rem.active_slot == 2);

  LATTER_CHECK(!latter_core::parse_proto_remote_live_payload(
      build_proto_json_packet(100, 3, make_rl(3, "135", false, 2, 0, false))));
  LATTER_CHECK(rem.active_slot == 2);

  LATTER_CHECK(latter_core::parse_proto_remote_catalog_payload(build_proto_json_packet(200, 1, rc_data)));
  LATTER_CHECK(latter_core::parse_proto_remote_live_payload(
      build_proto_json_packet(200, 1, make_rl(1, "135", false, 2, 0, false))));
  LATTER_CHECK(rem.live_epoch == 200 && rem.live_rev == 1 && rem.active_slot == 0);

  latter_core::reset_all_proto_rev_guards();
  LATTER_CHECK(rem.live_epoch == 0 && rem.live_rev == 0);
  // Misaligned catalog_rev before catalog commits is rejected cleanly
  LATTER_CHECK(!latter_core::parse_proto_remote_live_payload(
      build_proto_json_packet(200, 1, make_rl(1, "135", false, 2, 0, false))));
  LATTER_CHECK(latter_core::parse_proto_remote_catalog_payload(build_proto_json_packet(200, 1, rc_data)));
  LATTER_CHECK(latter_core::parse_proto_remote_live_payload(
      build_proto_json_packet(200, 1, make_rl(1, "135", false, 2, 0, false))));

  const std::string bad_v2 = R"({"v":2,"e":200,"r":9,"d":{"catalog_rev":1}})";
  const std::string missing_d = R"({"v":1,"e":200,"r":9})";
  const std::string legacy_delim = std::string("v1\x1f") + "200\x1f" + "1";
  LATTER_CHECK(!latter_core::parse_proto_remote_live_payload(bad_v2));
  LATTER_CHECK(!latter_core::parse_proto_remote_live_payload(missing_d));
  LATTER_CHECK(!latter_core::parse_proto_remote_live_payload(legacy_delim));
  LATTER_CHECK(!latter_core::parse_proto_area_telemetry_payload(missing_d));
  LATTER_CHECK(!latter_core::parse_proto_media_payload(missing_d));
  LATTER_CHECK(!latter_core::parse_proto_weather_payload(missing_d));
  LATTER_CHECK(!latter_core::parse_proto_calendar_payload(missing_d));

  latter_core::reset_all_proto_rev_guards();

  LATTER_CHECK(latter_core::parse_proto_area_telemetry_payload(
      build_proto_kv_packet(10, 1,
                            {{"area_id", "office"},
                             {"area_name", "Office"},
                             {"area_temp", "71.5"},
                             {"lights_on", "2"}})));
  LATTER_CHECK(latter_core::area_ctx_state().area_id == "office");
  LATTER_CHECK(latter_core::area_ctx_state().lights_on == 2);

  LATTER_CHECK(latter_core::parse_proto_device_runtime_config_payload(
      build_proto_kv_packet(10, 1, {{"security_pin_policy", "require_pin"}})));
  LATTER_CHECK(latter_core::area_ctx_state().security_pin_policy == "require_pin");
  LATTER_CHECK(latter_core::activity_source_mask() == latter_core::kActivitySourceAll);

  LATTER_CHECK(latter_core::parse_proto_device_runtime_config_payload(
      build_proto_kv_packet(10, 2,
                            {{"security_pin_policy", "require_pin"},
                             {"activity_card", "1"},
                             {"activity_sources", "calendar,timers,future_key"}})));
  LATTER_CHECK(latter_core::activity_source_mask() == ((1U << 5) | (1U << 1)));

  LATTER_CHECK(latter_core::parse_proto_device_runtime_config_payload(
      build_proto_kv_packet(10, 3, {{"activity_card", "0"}})));
  LATTER_CHECK(latter_core::activity_source_mask() == 0);

  LATTER_CHECK(latter_core::parse_proto_device_runtime_config_payload(
      build_proto_kv_packet(10, 4, {{"activity_card", ""}, {"activity_sources", ""}})));
  LATTER_CHECK(latter_core::activity_source_mask() == latter_core::kActivitySourceAll);

  LATTER_CHECK(latter_core::parse_proto_media_payload(
      build_proto_kv_packet(10, 1,
                            {{"state", "playing"},
                             {"title", "Time"},
                             {"volume", "1"},
                             {"last_speaker", "media_player.office_speaker"},
                             {"is_local", "1"}})));
  LATTER_CHECK(latter_core::media_state().has_volume);
  LATTER_CHECK(std::fabs(latter_core::media_state().volume - 0.01f) < 0.0005f);
  LATTER_CHECK(latter_core::media_state().last_speaker == "media_player.office_speaker");
  LATTER_CHECK(latter_core::media_state().is_local);

  LATTER_CHECK(latter_core::parse_proto_media_payload(
      build_proto_kv_packet(10, 2,
                            {{"state", "playing"},
                             {"title", "Time"},
                             {"last_speaker", "media_player.office_speaker"},
                             {"is_local", "1"}},
                            {{"volume", "null"}})));
  LATTER_CHECK(!latter_core::media_state().has_volume);
  LATTER_CHECK(std::fabs(latter_core::media_state().volume - 0.01f) < 0.0005f);

  LATTER_CHECK(latter_core::parse_proto_media_payload(
      build_proto_kv_packet(10, 3,
                            {{"state", "playing"},
                             {"title", "Time"},
                             {"volume", "100"},
                             {"last_speaker", "media_player.office_speaker"},
                             {"is_local", "1"}})));
  LATTER_CHECK(latter_core::media_state().has_volume);
  LATTER_CHECK(std::fabs(latter_core::media_state().volume - 1.00f) < 0.0005f);
  static_assert(static_cast<size_t>(latter_core::MediaField::IS_DEFAULT_SPEAKER) == 20U);
  static_assert(static_cast<size_t>(latter_core::MediaField::COUNT) == 21U);
  static_assert(static_cast<size_t>(latter_core::WeatherField::TEMP_UNIT) == 14U);
  static_assert(static_cast<size_t>(latter_core::WeatherField::COUNT) == 15U);

  LATTER_CHECK(latter_core::parse_proto_weather_payload(
      build_proto_kv_packet(10, 1,
                            {{"condition", "sunny"},
                             {"temperature", "68"},
                             {"wind_bearing", "247.5"},
                             {"sun_state", "above_horizon"},
                             {"moon_phase", "waxing_gibbous"},
                             {"temp_unit", "C"}})));
  LATTER_CHECK(latter_core::weather_state().condition == "sunny");
  LATTER_CHECK(latter_core::weather_state().sun_state == "above_horizon");
  LATTER_CHECK(std::fabs(latter_core::weather_state().wind_bearing - 247.5f) < 0.01f);
  LATTER_CHECK(latter_core::weather_state().temp_unit == "C");
  LATTER_CHECK(latter_core::proto_mismatch_warn_count() == 0);

  // Sparse JSON payloads omit unchanged/empty optional keys without warning spam,
  // and forward-extended unknown keys (nested objects/arrays/scalars) are skipped silently.
  LATTER_CHECK(latter_core::parse_proto_weather_payload(
      build_proto_json_packet(10, 2, R"({"condition":"clear-night"})")));
  LATTER_CHECK(latter_core::weather_state().condition == "clear-night");
  LATTER_CHECK(latter_core::proto_mismatch_warn_count() == 0);

  LATTER_CHECK(latter_core::parse_proto_calendar_payload(build_proto_json_packet(
      10, 1,
      R"({"count":1,"summary":[{"t":"TODAY 09:00","ti":"Standup","l":"","ad":0}],)"
      R"("future_ext_obj":{"nested":[1,2,3],"ok":true},"future_ext_str":"v010"})")));
  LATTER_CHECK(latter_core::calendar_state().count == 1);
  LATTER_CHECK(latter_core::proto_mismatch_warn_count() == 0);

  struct FakeOutbox {
    std::vector<std::string> frames;
    void publish_state(const std::string &s) { frames.push_back(s); }
  } outbox;
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);

  latter_rpc::emit("set_active_area", {{"area_id", "kitchen"}});
  LATTER_CHECK(outbox.frames.size() == 1);
  LATTER_CHECK(outbox.frames[0].find("|{\"s\":\"set_active_area\"") != std::string::npos);

  std::string utf8_stress;
  for (int i = 0; i < 95; ++i) {
    utf8_stress += (i % 2 == 0) ? "\xE2\x80\x94" : "\xF0\x9F\x8E\xB5";
    utf8_stress += "ab";
  }
  latter_rpc::emit("device_hello", {
      {"contract", "1"},
      {"boot_id", "777"},
      {"manifest", utf8_stress},
  });
  LATTER_CHECK(outbox.frames.size() == 2);
  LATTER_CHECK(is_valid_utf8(outbox.frames[1]));
  const size_t bar = outbox.frames[1].find('|');
  LATTER_CHECK(bar != std::string::npos);
  LATTER_CHECK(outbox.frames[1].substr(bar + 1).find(utf8_stress) != std::string::npos);

  // Oversized payload beyond kMaxRpcPayloadBytes is rejected cleanly.
  std::string huge(latter_rpc::kMaxRpcPayloadBytes + 64U, 'x');
  latter_rpc::emit("device_hello", {{"manifest", huge}});
  LATTER_CHECK(outbox.frames.size() == 2);

  // Sequence counter advances monotonically on repeated emissions.
  for (size_t k = 0; k < 8; ++k) {
    latter_rpc::emit("area_action", {{"entity_id", "light.flood"}, {"action", "toggle"}});
  }
  reset_test_rpc_outbox();
  LATTER_CHECK(outbox.frames.size() == 10);

  LATTER_CHECK(latter_rpc::classify_browse_mode("areas") == latter_rpc::SlotChannel::AREA_LIST);
  LATTER_CHECK(latter_rpc::classify_browse_mode("entities") == latter_rpc::SlotChannel::AREA_ENTITIES);
  LATTER_CHECK(latter_rpc::classify_browse_mode("area_light") == latter_rpc::SlotChannel::AREA_ENTITIES);
  LATTER_CHECK(latter_rpc::classify_browse_mode("calendar_agenda") == latter_rpc::SlotChannel::CALENDAR);
  LATTER_CHECK(latter_rpc::classify_browse_mode("favorites") == latter_rpc::SlotChannel::MUSIC);
  const int r1 = latter_rpc::issue_req_id(latter_rpc::SlotChannel::AREA_ENTITIES);
  const int r2 = latter_rpc::issue_req_id(latter_rpc::SlotChannel::AREA_ENTITIES);
  LATTER_CHECK(!latter_rpc::accept_req_id(latter_rpc::SlotChannel::AREA_ENTITIES, r1));
  LATTER_CHECK(latter_rpc::accept_req_id(latter_rpc::SlotChannel::AREA_ENTITIES, r2));
  LATTER_CHECK(latter_rpc::accept_req_id(latter_rpc::SlotChannel::AREA_ENTITIES, 0));
  LATTER_CHECK(latter_rpc::accept_req_id(latter_rpc::SlotChannel::MUSIC, 0));
}

void test_proto_domain_reducer_and_timer_alarm() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();

  const char raw_packed[] = "123456789";
  const std::string_view slice_123(raw_packed, 3);
  LATTER_CHECK(proto_parse_int(slice_123, -1) == 123);
  LATTER_CHECK(proto_parse_u32(slice_123, 0U) == 123U);
  LATTER_CHECK(std::fabs(proto_parse_float(slice_123, -1.0f) - 123.0f) < 0.001f);

  LATTER_CHECK(proto_parse_int("  -42 ", 0) == -42);
  LATTER_CHECK(proto_parse_int("\t+85%", 0) == 85);
  LATTER_CHECK(proto_parse_int("+-5", 99) == 99);
  LATTER_CHECK(proto_parse_int("99999999999999999999", -7) == -7);
  LATTER_CHECK(proto_parse_u32(" -1", 55U) == 55U);
  LATTER_CHECK(proto_parse_u32(" +2026111306", 0U) == 2026111306U);
  LATTER_CHECK(proto_parse_u32("99999999999999999999", 77U) == 77U);
  LATTER_CHECK(std::fabs(proto_parse_float("  +72.5", 0.0f) - 72.5f) < 0.001f);
  LATTER_CHECK(std::fabs(proto_parse_float("-14.25", 0.0f) - (-14.25f)) < 0.001f);
  LATTER_CHECK(std::isnan(proto_parse_float("invalid")));

  auto &rt = runtime_state();
  auto &prefs = persisted_prefs();
  prefs.accent_color = 4;

  auto &ac = area_ctx_state();
  ac.telemetry_epoch = 1U;
  ac.telemetry_rev = 1U;
  ac.media_epoch = 1U;
  ac.media_rev = 1U;
  ac.config_epoch = 1U;
  ac.config_rev = 1U;
  ac.area_id = "kitchen";
  ac.area_name = "Kitchen";
  ac.area_icon = "kitchen";
  ac.site_id = "example_site";
  ac.ble_closest_proxy = "proxy_kitchen";
  ac.available_domains = "light,climate";
  ac.wallpaper_url = "/api/latter/wp.jpg";
  rt.nav.gui_page = 6;
  rt.nav.area_subpage = 1;

  reset_test_spies();
  spy_runtime().friendly = "Kitchen Display";
  {
    MockRpcOutbox abox{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&abox);
    proto_domain_reducer().reduce("area_telemetry", 5000U);
    reset_test_rpc_outbox();
    bool saw_area_browse = false;
    for (const auto &f : abox.published) {
      if (f.find("\"area_browse\"") != std::string::npos) saw_area_browse = true;
    }
    LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls > 0);
    LATTER_CHECK(saw_area_browse);
  }
  LATTER_CHECK(rt.area.active_area_id == "kitchen");
  LATTER_CHECK(rt.nav.area_subpage == 0);
  LATTER_CHECK(rt.area.domain_filter == "light");

  reset_test_spies();
  proto_domain_reducer().reduce("device_runtime_config", 5000U);
  LATTER_CHECK(latter_site_id() == "example_site");

  reset_test_spies();
  proto_domain_reducer().reduce("device_media_urls", 5000U);
  LATTER_CHECK(spy_runtime().fetch_wallpaper_debounced_calls > 0);

  ac.wallpaper_url.clear();
  rt.music.loaded_wallpaper_url = "/api/latter/wp.jpg";
  reset_test_spies();
  proto_domain_reducer().reduce("device_media_urls", 5000U);
  LATTER_CHECK(spy_runtime().stop_wallpaper_fetch_calls > 0 &&
               spy_ui_bridge().release_home_wallpaper_art_calls > 0);

  // Dedicated semantic alert chimes: Doorbell > NotifyUrgent > Notify
  LATTER_CHECK(resolve_alert_chime(true, "critical") == AlertChimeId::Doorbell);
  LATTER_CHECK(resolve_alert_chime(true, "normal") == AlertChimeId::Doorbell);
  LATTER_CHECK(resolve_alert_chime(false, "critical") == AlertChimeId::NotifyUrgent);
  LATTER_CHECK(resolve_alert_chime(false, "warning") == AlertChimeId::NotifyUrgent);
  LATTER_CHECK(resolve_alert_chime(false, "normal") == AlertChimeId::Notify);

  // Direct alert delivery via trigger_alert_banner (area_context alert_* retired)
  bool alert_act = false;
  LATTER_CHECK(trigger_alert_banner("Smoke Detected", "Check kitchen", "critical", 15, "", 1, 5000U,
                                    false, rt.alert, "", true, &alert_act));
  LATTER_CHECK(alert_act && rt.alert.active && rt.alert.is_critical());
  LATTER_CHECK(resolve_alert_chime(!rt.alert.camera_entity.empty(), rt.alert.priority) == AlertChimeId::NotifyUrgent);
  dismiss_active_alert_banner(5100U);

  LATTER_CHECK(trigger_alert_banner("Front Door", "Someone rang the doorbell", "critical", 15, "", 2, 5200U,
                                    false, rt.alert, "camera.front_door", true, &alert_act));
  LATTER_CHECK(alert_act && resolve_alert_chime(!rt.alert.camera_entity.empty(), rt.alert.priority) == AlertChimeId::Doorbell);
  dismiss_active_alert_banner(5300U);

  LATTER_CHECK(trigger_alert_banner("Laundry Done", "Washer finished", "normal", 15, "", 3, 5400U,
                                    false, rt.alert, "", true, &alert_act));
  LATTER_CHECK(alert_act && resolve_alert_chime(!rt.alert.camera_entity.empty(), rt.alert.priority) == AlertChimeId::Notify);
  dismiss_active_alert_banner(5500U);

  rt.nav.gui_page = 2;
  auto &ms = media_state();
  ms.state = "playing";
  ms.title = "So What";
  ms.artist = "Miles Davis";
  ms.active_speaker = "media_player.living_room_sonos";
  ms.speaker_name.clear();
  ms.is_local = false;
  ms.has_volume = true;
  ms.volume = 0.65f;
  ms.art_url = "/api/latter/art1.jpg";
  reset_test_spies();
  proto_domain_reducer().reduce("active_media", 5000U);
  LATTER_CHECK(rt.music.active_speaker_name == "Living Room Sonos");
  LATTER_CHECK(remote_vol_pct() == 65);
  LATTER_CHECK(spy_runtime().fetch_remote_art_debounced_calls > 0);
  LATTER_CHECK(spy_runtime().schedule_throttled_disp_update_calls > 0);

  // FW-08: local speakers honor the local volume tap holdoff window.
  rt.music.loaded_art_url = ms.art_url;
  ms.is_local = true;
  last_local_vol_tap_ms() = 5200U;
  rt.music.has_local_vol_tap = true;
  remote_vol_pct() = 80;
  ms.volume = 0.40f;
  ms.position = 0.5f;
  reset_test_spies();
  proto_domain_reducer().reduce("active_media", 5500U);
  LATTER_CHECK(remote_vol_pct() == 80 && rt.music.has_local_vol_tap);

  ms.position = 1.0f;
  reset_test_spies();
  proto_domain_reducer().reduce("active_media", 6000U);
  LATTER_CHECK(spy_runtime().schedule_throttled_disp_update_calls == 0);

  ms.position = 45.0f;
  reset_test_spies();
  proto_domain_reducer().reduce("active_media", 6000U);
  LATTER_CHECK(spy_runtime().schedule_throttled_disp_update_calls > 0);

  // FW-08: remote speakers accept HA volume immediately without local holdoff even if
  // local tap flags were armed.
  ms.is_local = false;
  last_local_vol_tap_ms() = 6100U;
  rt.music.has_local_vol_tap = true;
  remote_vol_pct() = 80;
  ms.volume = 0.40f;
  reset_test_spies();
  proto_domain_reducer().reduce("active_media", 6200U);
  LATTER_CHECK(remote_vol_pct() == 40 && !rt.music.has_local_vol_tap);

  weather_state().sun_state = "below_horizon";
  reset_test_spies();
  proto_domain_reducer().reduce("weather_forecast", 6200U);
  LATTER_CHECK(spy_runtime().sync_display_brightness_calls > 0 && spy_ui_bridge().set_weather_sim_dirty_calls > 0);
  reset_test_spies();
  proto_domain_reducer().reduce("weather_forecast", 6200U);
  LATTER_CHECK(spy_runtime().sync_display_brightness_calls == 0);

  reset_runtime_state();
  auto &tc = timer_alarm_controller();

  reset_test_spies();
  tc.on_va_timer_started("t1", "Pasta", 180, 2, true, 1000U);
  LATTER_CHECK(rt.timers.running);
  LATTER_CHECK(timer_slots()[0].duration_sec == 180);
  LATTER_CHECK(spy_ui_bridge().schedule_disp_calls > 0);

  reset_test_spies();
  tc.tick_timers_250ms(3100U);
  LATTER_CHECK(spy_runtime().play_alarm_sound_calls > 0);
  LATTER_CHECK(rt.timers.ringing);
  LATTER_CHECK(!timer_slots()[0].running);
  LATTER_CHECK(timer_slots()[0].remaining_sec == 180);

  reset_test_spies();
  tc.tick_timers_250ms(303099U);
  LATTER_CHECK(spy_runtime().stop_alarm_sound_calls == 0 && rt.timers.ringing);
  tc.tick_timers_250ms(303100U);
  LATTER_CHECK(spy_runtime().stop_alarm_sound_calls > 0 && !rt.timers.ringing);

  prefs.alarms[0].enabled = true;
  prefs.alarms[0].hour = 7;
  prefs.alarms[0].minute = 30;
  prefs.alarms[0].recurrence = 3;
  reset_test_spies();
  spy_runtime().now_snap = RuntimeTimeSnapshot{true, 2026, 1, 1, 7, 30, 5, 2, 1700004600U};
  tc.tick_alarms_1s(10000U);
  LATTER_CHECK(spy_runtime().play_alarm_sound_calls > 0);
  LATTER_CHECK(!prefs.alarms[0].enabled);
  LATTER_CHECK(rt.alarms.ringing);

  LATTER_CHECK(tc.snooze_active_alarm(true, 1700004600U, 12000U));
  LATTER_CHECK(!rt.alarms.ringing);
  LATTER_CHECK(rt.alarms.snooze_until == 1700004900U);

  reset_test_spies();
  spy_runtime().now_snap = RuntimeTimeSnapshot{true, 2026, 1, 1, 7, 35, 0, 2, 1700004900U};
  tc.tick_alarms_1s(310000U);
  LATTER_CHECK(spy_runtime().play_alarm_sound_calls > 0 && rt.alarms.ringing);
  reset_test_spies();
  spy_runtime().now_snap = RuntimeTimeSnapshot{true, 2026, 1, 1, 7, 40, 0, 2, 1700005200U};
  tc.tick_alarms_1s(610000U);
  LATTER_CHECK(spy_runtime().stop_alarm_sound_calls > 0 && !rt.alarms.ringing);

  remote_vol_pct() = 12;
  latter_site_id() = "mutated_site";
  home_dock_page() = 3;
  reset_runtime_state();
  LATTER_CHECK(remote_vol_pct() == 70);
  LATTER_CHECK(latter_site_id() == "primary");
  LATTER_CHECK(home_dock_page() == 0);

  // Two-way HA timer_list sync (D-138): touchscreen start -> adopt -> rapid +1m echo guard -> cancel/pause/dedupe guards
  {
    reset_runtime_state();
    MockRpcOutbox tbox{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&tbox);
    latter_core::link_state().ha_connected = true;
    (void)latter_core::check_and_emit_timer_alarm_state(1000U, false);
    tbox.published.clear();

    auto &tctrl = timer_alarm_controller();
    auto &rts = runtime_state();
    auto *ts = timer_slots();
    LATTER_CHECK(rts.timers.active_count == 2U);

    // 1. Touchscreen Start on Slot 0 emits timer_action("start") and sets pending_ha_adopt
    tctrl.toggle_slot_run(0, 10000U);
    LATTER_CHECK(ts[0].running && !ts[0].paused && ts[0].pending_ha_adopt);
    LATTER_CHECK(ts[0].duration_sec == 300 && ts[0].target_ms == 310000U);
    bool saw_start = false;
    for (const auto &frame : tbox.published) {
      if (frame.find("\"s\":\"timer_action\"") != std::string::npos &&
          frame.find("\"action\":\"start\"") != std::string::npos &&
          frame.find("\"slot\":\"0\"") != std::string::npos &&
          frame.find("\"duration_sec\":\"300\"") != std::string::npos) {
        saw_start = true;
      }
    }
    LATTER_CHECK(saw_start);

    // 2. Echoed on_va_timer_started adopts ULID into Slot 0 in place (zero duplicate Slot 1, zero target_ms jitter)
    (void)tctrl.on_va_timer_started("01J_ADOPT", "", 300, 299, true, 10050U);
    LATTER_CHECK(rts.timers.active_count == 2U);
    LATTER_CHECK(ts[0].id == "01J_ADOPT" && !ts[0].pending_ha_adopt);
    LATTER_CHECK(ts[0].running && ts[0].target_ms == 310000U);
    LATTER_CHECK(!ts[1].running && ts[1].id.empty());

    // 3. Rapid +1m x2 emits two add_time RPCs and resists stale intermediate echo while honoring external HA pause
    tbox.published.clear();
    tctrl.add_time_to_slot(0, 60, 10200U);
    tctrl.add_time_to_slot(0, 60, 10400U);
    LATTER_CHECK(ts[0].remaining_sec == 420 && ts[0].duration_sec == 420);
    int add_time_count = 0;
    for (const auto &frame : tbox.published) {
      if (frame.find("\"s\":\"timer_action\"") != std::string::npos &&
          frame.find("\"action\":\"add_time\"") != std::string::npos &&
          frame.find("\"timer_id\":\"01J_ADOPT\"") != std::string::npos &&
          frame.find("\"delta_sec\":\"60\"") != std::string::npos) {
        ++add_time_count;
      }
    }
    LATTER_CHECK(add_time_count == 2);

    // Stale +60s echo within 1200ms rapid-tap window does NOT snap remaining_sec backward from 420 to 360
    (void)tctrl.on_va_timer_updated("01J_ADOPT", "", 360, 360, true, 10600U);
    LATTER_CHECK(ts[0].remaining_sec == 420 && ts[0].running);

    // External HA Pause (state transition active -> paused) applies immediately even within 1200ms
    (void)tctrl.on_va_timer_updated("01J_ADOPT", "", 420, 419, false, 10700U);
    LATTER_CHECK(!ts[0].running && ts[0].paused && ts[0].remaining_sec == 419);

    // 4. Touchscreen Cancel emits timer_action("cancel"), clears id, and suppresses phantom ring on late finish
    tbox.published.clear();
    tctrl.reset_or_cancel_slot(0, 12000U);
    LATTER_CHECK(!ts[0].running && !ts[0].paused && ts[0].id.empty());
    bool saw_cancel = false;
    for (const auto &frame : tbox.published) {
      if (frame.find("\"s\":\"timer_action\"") != std::string::npos &&
          frame.find("\"action\":\"cancel\"") != std::string::npos &&
          frame.find("\"timer_id\":\"01J_ADOPT\"") != std::string::npos) {
        saw_cancel = true;
      }
    }
    LATTER_CHECK(saw_cancel);
    reset_test_spies();
    tctrl.on_va_timer_finished("01J_ADOPT", "", 15000U);
    LATTER_CHECK(spy_runtime().play_alarm_sound_calls == 0 && !rts.timers.ringing);

    // 5. Locally paused slot suppresses phantom ring on late on_va_timer_finished
    tctrl.on_va_timer_started("01J_PAU", "Eggs", 180, 180, true, 20000U);
    tctrl.toggle_slot_run(0, 21000U);  // Pause
    LATTER_CHECK(ts[0].paused && !ts[0].running && ts[0].id == "01J_PAU");
    reset_test_spies();
    tctrl.on_va_timer_finished("01J_PAU", "Eggs", 22000U);
    LATTER_CHECK(spy_runtime().play_alarm_sound_calls == 0 && !rts.timers.ringing && ts[0].id.empty());

    // 6. Local tick_timers_250ms expiration suppresses duplicate ring on trailing on_va_timer_finished within 5s
    tctrl.on_va_timer_started("01J_DUP", "Steep", 5, 2, true, 30000U);
    reset_test_spies();
    tctrl.tick_timers_250ms(32100U);
    LATTER_CHECK(spy_runtime().play_alarm_sound_calls > 0 && rts.timers.ringing && ts[0].id.empty());
    LATTER_CHECK(tctrl.dismiss_ringing() && !rts.timers.ringing);
    reset_test_spies();
    tctrl.on_va_timer_finished("01J_DUP", "Steep", 32500U);
    LATTER_CHECK(spy_runtime().play_alarm_sound_calls == 0 && !rts.timers.ringing);

    // 7. Two simultaneous voice timers with the same name occupy distinct slots without overwriting
    reset_runtime_state();
    tctrl.on_va_timer_started("01J_TEA1", "Tea", 180, 180, true, 40000U);
    tctrl.on_va_timer_started("01J_TEA2", "Tea", 300, 300, true, 40100U);
    LATTER_CHECK(ts[0].id == "01J_TEA1" && ts[0].duration_sec == 180 && ts[0].running);
    LATTER_CHECK(ts[1].id == "01J_TEA2" && ts[1].duration_sec == 300 && ts[1].running);

    // Cancelling TEA1 by id must NOT touch TEA2 even though both are named "Tea"
    tctrl.on_va_timer_cancelled("01J_TEA1", "Tea", 41000U);
    LATTER_CHECK(ts[0].id.empty() && !ts[0].running);
    LATTER_CHECK(ts[1].id == "01J_TEA2" && ts[1].running);

    // 8. Showcase-owned Slot 0 emits zero timer_action RPCs
    reset_runtime_state();
    latter_core::link_state().ha_connected = true;
    tbox.published.clear();
    rts.showcase.active = true;
    rts.showcase.timer_owned = true;
    tctrl.toggle_slot_run(0, 50000U);
    tctrl.add_time_to_slot(0, 60, 50200U);
    tctrl.reset_or_cancel_slot(0, 50400U);
    for (const auto &frame : tbox.published) {
      LATTER_CHECK(frame.find("\"s\":\"timer_action\"") == std::string::npos);
    }
    reset_runtime_state();
  }
}

void test_phase4_security_dnd_hit_targets_and_iso_tz() {
  using namespace latter_ui;
  using namespace latter_core;

  static_assert(static_cast<uint8_t>(AutoBrightnessMode::AmbientLight) == 3U);
  static_assert(ShortcutsState::kMaxDockItems == 24U);
  {
    PersistedDevicePrefs p{};
    p.auto_brightness_mode = 3U;
    LATTER_CHECK(p.auto_brightness_enum() == AutoBrightnessMode::AmbientLight);

    reset_all_proto_rev_guards();
    shortcuts_state() = ShortcutsState{};
    std::string dock24;
    {
      JsonWriter jw(dock24);
      jw.begin_array();
      for (int i = 0; i < 24; ++i) {
        jw.begin_object();
        jw.kv_str("k", "entity");
        jw.kv_str("t", "light.item_" + std::to_string(i));
        jw.kv_str("a", "toggle");
        jw.kv_str("l", "Light " + std::to_string(i));
        jw.kv_str("i", "mdi:lightbulb");
        jw.kv_int("s", 0);
        jw.end_object();
      }
      jw.end_array();
    }
    std::string sc_d;
    {
      JsonWriter jw(sc_d);
      jw.begin_object();
      jw.kv_int("chunk_index", 0);
      jw.kv_int("chunk_count", 1);
      jw.key("dock_items");
      jw.val_raw(dock24);
      jw.kv_int("pinned_total", 0);
      jw.end_object();
    }
    LATTER_CHECK(parse_proto_shortcuts_payload(build_proto_json_packet(24, 1, sc_d)));
    LATTER_CHECK(shortcuts_state().dock_items.size() == 24U);
  }

  {
    PersistedDevicePrefs src{};
    src.day_brightness = 77U;
    src.do_not_disturb = true;
    src.glass_style = 2U;
    const std::vector<uint8_t> src_blob = encode_persisted_prefs_tlv(src);
    PersistedDevicePrefs dst{};
    dst.do_not_disturb = false;
    LATTER_CHECK(!load_persisted_prefs_from_buffer(src_blob.data(), src_blob.size() / 2U, dst));

    dst = PersistedDevicePrefs{};
    LATTER_CHECK(!load_persisted_prefs_from_buffer(src_blob.data(), src_blob.size() - 1U, dst));
    LATTER_CHECK(load_persisted_prefs_from_buffer(src_blob.data(), src_blob.size(), dst));
    LATTER_CHECK(dst.day_brightness == 77U);
    LATTER_CHECK(dst.do_not_disturb);
    LATTER_CHECK(dst.glass_style == 2U);

    std::vector<uint8_t> bad = src_blob;
    bad[4] = 17U;
    PersistedDevicePrefs clean{};
    LATTER_CHECK(!load_persisted_prefs_from_buffer(bad.data(), bad.size(), clean));
  }

  {
    latter_rpc::clear_pin_session_key();
    LATTER_CHECK(!latter_rpc::has_pin_session_key());
    LATTER_CHECK(latter_rpc::wrap_pin_code("lock.front_door", "unlock", "123456").empty());

    // HKDF-SHA256 rejects null/all-zero PSK and empty boot_id
    const uint8_t zero_psk[latter_rpc::kPinSessionKeyBytes]{};
    LATTER_CHECK(!latter_rpc::derive_pin_session_key(nullptr, "1001"));
    LATTER_CHECK(!latter_rpc::derive_pin_session_key(zero_psk, "1001"));
    uint8_t psk[latter_rpc::kPinSessionKeyBytes]{};
    for (size_t i = 0; i < latter_rpc::kPinSessionKeyBytes; ++i) psk[i] = static_cast<uint8_t>(i + 1U);
    LATTER_CHECK(!latter_rpc::derive_pin_session_key(psk, ""));
    LATTER_CHECK(!latter_rpc::has_pin_session_key());

    // HKDF-SHA256 deterministic derivation and boot_id rotation
    LATTER_CHECK(latter_rpc::derive_pin_session_key(psk, "123456789"));
    LATTER_CHECK(latter_rpc::has_pin_session_key());
    const std::string kid1 = latter_rpc::detail::pin_session_state().key_id;
    LATTER_CHECK(kid1.size() == 8U);
    const std::string w1 = latter_rpc::wrap_pin_code("lock.front_door", "unlock", "987654321012");
    const std::string w2 = latter_rpc::wrap_pin_code("lock.front_door", "unlock", "987654321012");
    LATTER_CHECK(w1.rfind("v1:" + kid1 + ":", 0) == 0U);
    LATTER_CHECK(w2.rfind("v1:" + kid1 + ":", 0) == 0U);
    LATTER_CHECK(w1 != w2);
    LATTER_CHECK(w1.find("987654321012") == std::string::npos);

    LATTER_CHECK(latter_rpc::derive_pin_session_key_u32(psk, 123456789U));
    LATTER_CHECK(std::string(latter_rpc::detail::pin_session_state().key_id) == kid1);
    LATTER_CHECK(latter_rpc::derive_pin_session_key(psk, "987654321"));
    LATTER_CHECK(std::string(latter_rpc::detail::pin_session_state().key_id) != kid1);

    std::string secret = "123456789012";
    const char *raw_ptr = secret.data();
    const size_t raw_len = secret.size();
    latter_rpc::secure_zero_string(secret);
    for (size_t i = 0; i < raw_len; ++i) {
      LATTER_CHECK(raw_ptr[i] == '\0');
    }
    latter_rpc::clear_pin_session_key();
    LATTER_CHECK(!latter_rpc::has_pin_session_key());
  }

  {
    LATTER_CHECK(should_suppress_alert_in_dnd(true, AlertPriority::Normal, false));
    LATTER_CHECK(!should_suppress_alert_in_dnd(true, AlertPriority::Critical, false));
    LATTER_CHECK(!should_suppress_alert_in_dnd(true, AlertPriority::Normal, true));
    LATTER_CHECK(should_suppress_alert_chime_in_dnd(true, static_cast<int>(AlertPriority::Normal), true));
    LATTER_CHECK(!should_suppress_alert_chime_in_dnd(true, static_cast<int>(AlertPriority::Critical), false));
    LATTER_CHECK(!should_suppress_alert_in_dnd(false, AlertPriority::Normal, false));

    // Perceptual v^1.5 curve on calibrated ES8311 window (0.48..0.80 = -34.5..+6.5 dB) + decoupled alert_volume (Option A)
    LATTER_CHECK(std::fabs(kMediaVolumeMin - 0.48f) < 0.0001f);
    LATTER_CHECK(std::fabs(kMediaVolumeMax - 0.80f) < 0.0001f);
    LATTER_CHECK(std::fabs(kFindMyDacVolume - 0.80f) < 0.0001f);
    LATTER_CHECK(std::fabs(kVoiceFloorDacVolume - 0.69f) < 0.0001f);

    PersistedDevicePrefs vp{};
    vp.alert_volume = 20U;
    LATTER_CHECK(std::fabs(alarm_output_volume(static_cast<float>(vp.alert_volume)) - media_dac_volume(0.20f)) < 0.0005f);
    vp.alert_volume = 65U;
    LATTER_CHECK(std::fabs(alarm_output_volume(static_cast<float>(vp.alert_volume)) - media_dac_volume(0.65f)) < 0.0005f);
    vp.alert_volume = 80U;
    LATTER_CHECK(std::fabs(alarm_output_volume(static_cast<float>(vp.alert_volume)) - 0.7774f) < 0.002f);
    vp.alert_volume = 100U;
    LATTER_CHECK(std::fabs(alarm_output_volume(static_cast<float>(vp.alert_volume)) - 0.800f) < 0.0005f);
    LATTER_CHECK(std::fabs(alarm_output_volume(NAN) - alarm_output_volume(80.0f)) < 0.0005f);

    // Media DAC mute/NaN/max, strict monotonicity, perceptual v^1.5 shape & Voice (1:1 media, 0.69 floor, 0.80 ceiling)
    LATTER_CHECK(std::fabs(media_dac_volume(0.0f) - 0.0f) < 0.0001f);
    LATTER_CHECK(std::fabs(media_dac_volume(NAN) - media_dac_volume(0.60f)) < 0.0001f);
    LATTER_CHECK(std::fabs(media_dac_volume(1.00f) - kMediaVolumeMax) < 0.0001f);
    LATTER_CHECK(media_dac_volume(0.10f) < media_dac_volume(0.25f));
    LATTER_CHECK(media_dac_volume(0.25f) < media_dac_volume(0.50f));
    LATTER_CHECK(media_dac_volume(0.50f) < media_dac_volume(0.70f));
    LATTER_CHECK(media_dac_volume(0.70f) < media_dac_volume(1.00f));
    LATTER_CHECK(std::fabs(media_dac_volume(0.25f) - 0.6626f) < 0.002f);
    LATTER_CHECK(std::fabs(media_dac_volume(0.60f) - 0.7485f) < 0.002f);
    LATTER_CHECK(std::fabs(media_dac_volume(0.70f) - 0.7640f) < 0.002f);
    LATTER_CHECK(std::fabs(voice_output_volume(0.0f) - kVoiceFloorDacVolume) < 0.0001f);
    LATTER_CHECK(std::fabs(voice_output_volume(0.10f) - kVoiceFloorDacVolume) < 0.0001f);
    LATTER_CHECK(std::fabs(voice_output_volume(0.25f) - kVoiceFloorDacVolume) < 0.0001f);
    LATTER_CHECK(std::fabs(voice_output_volume(0.50f) - media_dac_volume(0.50f)) < 0.0001f);
    LATTER_CHECK(std::fabs(voice_output_volume(0.70f) - media_dac_volume(0.70f)) < 0.0001f);
    LATTER_CHECK(std::fabs(voice_output_volume(1.00f) - kMediaVolumeMax) < 0.0001f);

    // Single canonical output DAC volume priority:
    //   Find My (0.80) > Alarm/Timer/AlertChime (decoupled alert_volume) > Voice (1:1 media, 0.69 floor, cap 0.80) > Media/GameSFX/CamListen
    AudioOutputVolumeInputs v_in{};
    v_in.media_volume = 0.50f;
    v_in.alert_volume_pct = 80.0f;
    // Game SFX (alert_chime_active=false, alarm_or_timer_ringing=false) follows media_volume.
    LATTER_CHECK(std::fabs(resolve_output_dac_volume(v_in) - media_dac_volume(0.50f)) < 0.0001f);
    v_in.voice_output_active = true;
    LATTER_CHECK(std::fabs(resolve_output_dac_volume(v_in) - voice_output_volume(0.50f)) < 0.0001f);
    v_in.media_volume = 0.10f;
    LATTER_CHECK(std::fabs(resolve_output_dac_volume(v_in) - kVoiceFloorDacVolume) < 0.0001f);
    v_in.media_volume = 0.50f;
    v_in.alert_chime_active = true;
    LATTER_CHECK(std::fabs(resolve_output_dac_volume(v_in) - alarm_output_volume(80.0f)) < 0.0001f);
    v_in.alert_chime_active = false;
    v_in.alarm_or_timer_ringing = true;
    LATTER_CHECK(std::fabs(resolve_output_dac_volume(v_in) - alarm_output_volume(80.0f)) < 0.0001f);
    // Option A decoupling: high media_volume must NOT raise low alert_volume_pct
    v_in.media_volume = 0.80f;
    v_in.alert_volume_pct = 20.0f;
    LATTER_CHECK(std::fabs(resolve_output_dac_volume(v_in) - alarm_output_volume(20.0f)) < 0.0001f);
    LATTER_CHECK(resolve_output_dac_volume(v_in) < media_dac_volume(0.80f));
    v_in.find_my_active = true;
    LATTER_CHECK(std::fabs(resolve_output_dac_volume(v_in) - kFindMyDacVolume) < 0.0001f);
    LATTER_CHECK(std::fabs(kFindMyDacVolume - 0.80f) < 0.0001f);

    // ProtoDomainReducer active_media: skip redundant local volume sync when volume is unchanged
    auto saved_ms = media_state();
    const uint32_t saved_tap_ms = last_local_vol_tap_ms();
    last_local_vol_tap_ms() = 0U;
    ProtoDomainReducer vol_red{};
    auto &ms_v = media_state();
    ms_v = MediaState{};
    ms_v.is_local = true;
    ms_v.active_speaker = "media_player.test_music";
    ms_v.has_volume = true;
    ms_v.volume = 0.58f;
    reset_test_spies();
    spy_runtime().local_mp_vol = 0.58f;
    vol_red.reduce("active_media", 10000U);
    LATTER_CHECK(spy_runtime().set_local_volume_calls == 0);
    ms_v.volume = 0.72f;
    reset_test_spies();
    spy_runtime().local_mp_vol = 0.58f;
    vol_red.reduce("active_media", 10000U);
    LATTER_CHECK(spy_runtime().set_local_volume_calls == 1);
    reset_test_spies();
    spy_runtime().local_mp_vol = NAN;
    vol_red.reduce("active_media", 10000U);
    LATTER_CHECK(spy_runtime().set_local_volume_calls == 1);
    media_state() = saved_ms;
    last_local_vol_tap_ms() = saved_tap_ms;
  }

  {
    for (const auto &g : kAllNinePanels) {
      LATTER_CHECK(is_inside_bezel_for(g.w / 2, g.h / 2, g.w, g.h, g.round, g.wearable, 5, g.corner_r));
      if (g.round || g.corner_r >= 16) {
        LATTER_CHECK(!is_inside_bezel_for(6, 6, g.w, g.h, g.round, g.wearable, 5, g.corner_r));
        LATTER_CHECK(!is_inside_bezel_for(g.w - 7, g.h - 7, g.w, g.h, g.round, g.wearable, 5, g.corner_r));
      } else {
        LATTER_CHECK(!is_inside_bezel_for(4, 4, g.w, g.h, g.round, g.wearable, 5, g.corner_r));
        LATTER_CHECK(!is_inside_bezel_for(g.w - 5, g.h - 5, g.w, g.h, g.round, g.wearable, 5, g.corner_r));
        LATTER_CHECK(is_inside_bezel_for(6, 6, g.w, g.h, g.round, g.wearable, 5, g.corner_r));
        LATTER_CHECK(is_inside_bezel_for(g.w - 7, g.h - 7, g.w, g.h, g.round, g.wearable, 5, g.corner_r));
      }
      if (g.corner_r >= 76) {
        LATTER_CHECK(!is_inside_bezel_for(18, 18, g.w, g.h, g.round, g.wearable, 5, g.corner_r));
      }

      const int min_row_hit = min_row_hit_px_for(g.ppi);
      const auto ly = compute_panel_layout(g.w, g.h, g.round, g.wearable, g.ppi, g.corner_r, g.view_scale_pct,
                                           g.stationary);
      const int row_max_pad = std::max(0, (ly.list_stride - ly.list_h - 1) / 2);
      const int row_pad = std::min(row_max_pad, std::max(0, (min_row_hit - ly.list_h + 1) / 2));
      LATTER_CHECK(ly.list_h + 2 * row_pad >= min_row_hit);
      LATTER_CHECK(ly.list_stride > ly.list_h && ly.list_card_w > 0 && ly.list_card_w <= g.w);
    }

    FrameHitTable ht{};
    for (uint8_t i = 0; i < FrameHitTable::kMaxRegions; ++i) {
      ht.add_rect(i * 4, 10, 20, 20, static_cast<uint16_t>(100U + i), kHitTap, 0);
    }
    LATTER_CHECK(ht.count == FrameHitTable::kMaxRegions && ht.dropped_count == 0U);
    ht.add_rect(50, 80, 120, 44, 105U, kHitTap, 0, 8);
    const HitRegion *updated = ht.find_by_id_param(105U, 0);
    LATTER_CHECK(updated != nullptr && updated->x0 == 50 && updated->y0 == 80 && updated->hit_pad == 8);
    LATTER_CHECK(ht.dropped_count == 0U);
    ht.add_rect(10, 10, 20, 20, 999U, kHitTap, 0);
    LATTER_CHECK(ht.count == FrameHitTable::kMaxRegions && ht.dropped_count == 1U);
  }

  {
    LATTER_CHECK(std::fabs(weather_temp_to_fahrenheit(22.0f, "C") - 71.6f) < 0.05f);
    LATTER_CHECK(std::fabs(weather_temp_to_fahrenheit(22.0f, "°C") - 71.6f) < 0.05f);
    LATTER_CHECK(std::fabs(weather_temp_to_fahrenheit(72.0f, "F") - 72.0f) < 0.05f);

    char out[24]{};
    LATTER_CHECK(format_iso_time_with_offset("2026-07-15T13:45:00Z", false, -420, out, sizeof(out)));
    LATTER_CHECK(std::string_view(out) == "6:45 AM");
    LATTER_CHECK(format_iso_time_with_offset("2026-07-15T13:45:00.123456+00:00", true, -420, out, sizeof(out)));
    LATTER_CHECK(std::string_view(out) == "06:45");
    LATTER_CHECK(format_iso_time_with_offset("2026-11-21T16:30:00+02:00", true, -480, out, sizeof(out)));
    LATTER_CHECK(std::string_view(out) == "06:30");
    LATTER_CHECK(format_iso_time_with_offset("2026-11-21T06:52:00", false, -480, out, sizeof(out)));
    LATTER_CHECK(std::string_view(out) == "6:52 AM");
    LATTER_CHECK(!format_iso_time_with_offset("unavailable", true, 0, out, sizeof(out)));
  }

  {
    const std::string cal_cpp = read_repo_file("../../components/latter_ui/page_calendar.cpp");
    const std::string wth_cpp = read_repo_files({
        "../../components/latter_ui/page_weather.cpp",
        "../../components/latter_ui/weather_sky_fx.cpp",
    });
    const std::string tch_cpp = read_repo_glob("../../components/latter_ui", "touch_", ".cpp");
    const std::string gui_yml = read_repo_file("../../modules/gui.yaml");
    LATTER_CHECK(cal_cpp.find("render_map_drilldown") == std::string::npos);
    LATTER_CHECK(cal_cpp.find("CAL_VIEW_MAP_BTN") == std::string::npos);
    LATTER_CHECK(tch_cpp.find("CAL_VIEW_MAP_BTN") == std::string::npos);
    LATTER_CHECK(tch_cpp.find("FETCH_CALENDAR_MAP_SNAPSHOT") == std::string::npos);
    LATTER_CHECK(gui_yml.find("is_calendar_map_view_active") == std::string::npos);
    LATTER_CHECK(wth_cpp.find("sscanf") == std::string::npos);
  }
}

void test_sram_psram_budget_and_http_stall_guards() {
  using namespace latter_ui;
  using namespace latter_core;

#if LATTER_CHIP_P4
  static_assert(LATTER_ART_CACHE_ENTRIES == 6, "32 MB PSRAM P4 builds allow 6 ArtCanvasCache slots");
#elif LATTER_PSRAM_MB >= 8
  static_assert(LATTER_ART_CACHE_ENTRIES == 2,
                "8 MB PSRAM XIP S3 builds allow 2 ArtCanvasCache slots");
#else
  static_assert(LATTER_ART_CACHE_ENTRIES == 1, "<8 MB PSRAM builds must cap ArtCanvasCache to 1 slot");
#endif
  static_assert(compute_art_cache_slot_budget(720, 720, 32, 6) == 6);
  static_assert(compute_art_cache_slot_budget(1024, 600, 32, 6) == 5);
  static_assert(compute_art_cache_slot_budget(1280, 800, 32, 6) == 3);
  static_assert(compute_art_cache_slot_budget(466, 466, 8, 1) == 1);
  static_assert(compute_art_cache_slot_budget(466, 466, 8, 2) == 2);
  static_assert(compute_art_cache_slot_budget(480, 480, 8, 3) == 2);
  static_assert(compute_art_cache_slot_budget(800, 480, 8, 3) == 1);
  static_assert(effective_touch_poll_ms(false, true, 8U, 28U, 10000U, 0U) == 8U);
  static_assert(effective_touch_poll_ms(true, false, 8U, 28U, 10000U, 0U) == 8U);
  static_assert(effective_touch_poll_ms(false, false, 8U, 28U, 1200U, 1000U) == 8U);
  static_assert(effective_touch_poll_ms(false, false, 8U, 28U, 1450U, 1000U) == 28U);
  static_assert(effective_touch_poll_ms(false, false, 8U, 12U, 1450U, 1000U, false) == 12U);
  static_assert(effective_touch_poll_ms(false, false, 8U, 12U, 1450U, 1000U, true) == 28U);
  static_assert(!std::is_default_constructible_v<CalendarWindowStore>,
                "CalendarWindowStore (~51 KB) must never be default-constructible on the stack");
  static_assert(!std::is_copy_constructible_v<CalendarWindowStore> &&
                    !std::is_copy_assignable_v<CalendarWindowStore> &&
                    !std::is_move_constructible_v<CalendarWindowStore> &&
                    !std::is_move_assignable_v<CalendarWindowStore>,
                "CalendarWindowStore (~51 KB) must never be copied or moved by value");

  LATTER_CHECK(can_start_online_art_fetch(false));
  LATTER_CHECK(can_start_online_art_fetch(true));
  cam_error_backoff_until_ms() = 4200U;
  LATTER_CHECK(runtime_state().intercom.cam_error_backoff_until_ms == 4200U);
  cam_error_backoff_until_ms() = 0U;

  const std::string st_src = read_repo_glob("../../include/state", "", ".h");
  const std::string cal_src = read_repo_file("../../components/latter_ui/page_calendar.cpp");
  const std::string th_src = read_repo_file("../../components/latter_core/touch_hal.cpp");
  const std::string s3_yaml = read_repo_file("../../modules/hal/chip_esp32s3.yaml");
  const std::string gfx_src = read_repo_files({
      "../../components/latter_ui/ui_gfx.cpp",
      "../../components/latter_ui/ui_gfx_text_art.cpp",
      "../../include/ui_gfx.h",
  });
  const std::string wth_src = read_repo_files({
      "../../components/latter_ui/page_weather.cpp",
      "../../components/latter_ui/weather_sky_fx.cpp",
  });
  const std::string mdi_src = read_repo_file("../../components/latter_ui/ui_mdi.cpp");
  const std::string dp_yaml = read_repo_file("../../modules/display_pipeline.yaml");

  LATTER_CHECK(st_src.find("static CalendarWindowStore fallback") == std::string::npos);
  LATTER_CHECK(st_src.find("CalendarWindowStore{}") == std::string::npos);
  LATTER_CHECK(st_src.find("memset(events") == std::string::npos);
  LATTER_CHECK(st_src.find("memset(staging_events") == std::string::npos);
  LATTER_CHECK(st_src.find("memset(&dst") == std::string::npos);
  LATTER_CHECK(st_src.find("memset(&out") == std::string::npos);
  {
    CalendarWindowEvent dirty_ev{};
    dirty_ev.start_ymd = 20261118;
    dirty_ev.end_ymd = 20261119;
    dirty_ev.start_min = 540;
    dirty_ev.end_min = 600;
    dirty_ev.all_day = 1U;
    dirty_ev.cal_idx = 3U;
    copy_bounded_cstr(dirty_ev.uid, "u99");
    copy_bounded_cstr(dirty_ev.recurrence_id, "r99");
    copy_bounded_cstr(dirty_ev.title, "Dirty");
    copy_bounded_cstr(dirty_ev.location, "Lab");
    copy_bounded_cstr(dirty_ev.description, "Notes");
    dirty_ev.reset_in_place();
    LATTER_CHECK(dirty_ev.start_ymd == 0 && dirty_ev.end_ymd == 0);
    LATTER_CHECK(dirty_ev.start_min == -1 && dirty_ev.end_min == -1);
    LATTER_CHECK(dirty_ev.all_day == 0U && dirty_ev.cal_idx == 0U);
    LATTER_CHECK(dirty_ev.uid[0] == '\0' && dirty_ev.recurrence_id[0] == '\0' &&
                 dirty_ev.title[0] == '\0' && dirty_ev.location[0] == '\0' &&
                 dirty_ev.description[0] == '\0');
  }
  LATTER_CHECK(cal_src.find("temp_store") == std::string::npos);
  LATTER_CHECK(cal_src.find("populate_calendar_summary_preview(") != std::string::npos);
  LATTER_CHECK(s3_yaml.find("compiler_optimization: SIZE") != std::string::npos);
  const std::string ui_init_py = read_repo_file("../../components/latter_ui/__init__.py");
  LATTER_CHECK(ui_init_py.find("CONFIG_COMPILER_OPTIMIZATION_SIZE") != std::string::npos);
  LATTER_CHECK(ui_init_py.find("COMPILE_OPTIONS \"-O2\"") != std::string::npos);
  LATTER_CHECK(s3_yaml.find("CONFIG_SPIRAM_USE_CAPS_ALLOC: \"n\"") != std::string::npos);
  LATTER_CHECK(s3_yaml.find("CONFIG_ESP_MAIN_TASK_STACK_SIZE") == std::string::npos);
  LATTER_CHECK(th_src.find("IRAM_ATTR") != std::string::npos);
  LATTER_CHECK(mdi_src.find("DecodedMdiEntry g_mdi_cache[") == std::string::npos);
  LATTER_CHECK(mdi_src.find("uint8_t g_bucket_scratch[") == std::string::npos);
  LATTER_CHECK(mdi_src.find("MdiRuntimeScratch *mdi_scratch()") != std::string::npos);
  LATTER_CHECK(gfx_src.find("static uint16_t row_buf[") == std::string::npos);
  LATTER_CHECK(gfx_src.find("static uint16_t sx_lut[") == std::string::npos);
  LATTER_CHECK(gfx_src.find("static uint16_t scaled_row[") == std::string::npos);
  LATTER_CHECK(gfx_src.find("sky_base_cache_drop()") == std::string::npos);
  LATTER_CHECK(gfx_src.find("evict_registered_psram_caches()") != std::string::npos);
  LATTER_CHECK(gfx_src.find("blit_dimmed_rgb565_scanline(") != std::string::npos);
  LATTER_CHECK(gfx_src.find("full_rect_overwrite") != std::string::npos);
  LATTER_CHECK(gfx_src.find("sample_glass_mean(") != std::string::npos);
  const std::string wid_src = read_repo_files({
      "../../components/latter_ui/ui_widgets.cpp",
      "../../components/latter_ui/ui_widgets_icons_chrome.cpp",
  });
  const std::string pm_cpp = read_repo_glob("../../components/latter_core", "latter_runtime", ".cpp");
  const std::string sys_core_yaml = read_repo_file("../../modules/system_core.yaml");
  LATTER_CHECK(gfx_src.find("sample_surface ? sample_glass_mean(") != std::string::npos);
  LATTER_CHECK(wid_src.find("resolve_styled_glass(") != std::string::npos);
  LATTER_CHECK(pm_cpp.find("defined(CONFIG_PM_ENABLE) && defined(CONFIG_FREERTOS_USE_TICKLESS_IDLE)") != std::string::npos);
  LATTER_CHECK(sys_core_yaml.find("update_interval: 300s") == std::string::npos);
  LATTER_CHECK(wth_src.find("art_canvas_drop_all()") != std::string::npos);
  LATTER_CHECK(dp_yaml.find("timeout: 15s") == std::string::npos);
  LATTER_CHECK(dp_yaml.find("timeout: 4s") != std::string::npos);
}

void test_proto_wire_escaping_and_base_fold() {
  using namespace latter_core;

  // 1. Compact JSON escaping / unescaping exact round-trip for quotes, \, |, ;, control chars
  {
    const std::string raw = "A\\B|C;D\"E\n\t\\\\|;";
    std::string esc;
    esc.push_back('"');
    append_json_escaped(esc, raw);
    esc.push_back('"');
    JsonCursor cur(esc);
    std::string dec;
    LATTER_CHECK(cur.read_string(dec) && dec == raw);
  }

  // 2. parse_calendar_records(): decodes JSON objects preserving literal |, ;, \ and quotes
  {
    const std::string wire =
        R"([{"t":"TODAY 09:00; PDT","ti":"Q1 | Review ; Ops","l":"Suite \\A|1","ad":0},)"
        R"({"t":"TOMORROW","ti":"1:1 ; Sync","l":"HQ\\2;West","ad":1}])";
    CalendarRecord recs[4]{};
    const size_t n = parse_calendar_records(wire, recs, 4);
    LATTER_CHECK(n == 2U);
    LATTER_CHECK(recs[0].time == "TODAY 09:00; PDT");
    LATTER_CHECK(recs[0].title == "Q1 | Review ; Ops");
    LATTER_CHECK(recs[0].location == "Suite \\A|1");
    LATTER_CHECK(!recs[0].all_day);
    LATTER_CHECK(recs[1].time == "TOMORROW");
    LATTER_CHECK(recs[1].title == "1:1 ; Sync");
    LATTER_CHECK(recs[1].location == "HQ\\2;West");
    LATTER_CHECK(recs[1].all_day);
  }

  // 3. parse_broadcast_phrases(): unescapes JSON BEFORE truncating to 64 bytes
  {
    std::string wire;
    {
      JsonWriter jw(wire);
      jw.begin_array();
      jw.val_str("Dinner; kids| now \\ home");
      jw.val_str(std::string(60U, 'a') + "\"\"\"\"");
      jw.val_str(std::string(70U, 'b'));
      jw.end_array();
    }
    std::vector<std::string> phrases;
    const int n = parse_broadcast_phrases(wire, phrases);
    LATTER_CHECK(n == 3);
    LATTER_CHECK(phrases[0] == "Dinner; kids| now \\ home");
    LATTER_CHECK(phrases[1].size() == 64U);
    LATTER_CHECK(phrases[1] == std::string(60U, 'a') + "\"\"\"\"");
    LATTER_CHECK(phrases[2].size() == 64U);
    LATTER_CHECK(phrases[2] == std::string(64U, 'b'));
  }

  // 4. parse_calendar_locations_catalog(): decodes JSON string array preserving \, |, ;
  {
    const std::string wire = R"(["Office ; East","Lab | B","Home \\ HQ"])";
    std::string locs[4];
    const size_t n = parse_calendar_locations_catalog(wire, locs, 4);
    LATTER_CHECK(n == 3U);
    LATTER_CHECK(locs[0] == "Office ; East");
    LATTER_CHECK(locs[1] == "Lab | B");
    LATTER_CHECK(locs[2] == "Home \\ HQ");
  }

  // 5. build_music_track_key() & emit_music_lyrics_fetch(): compact JSON 2-element array
  {
    const std::string title = "Run | Hide; Go\\Now";
    const std::string artist = "A|B;C\\D";
    const std::string key = build_music_track_key(title, artist);
    LATTER_CHECK(key == R"(["Run | Hide; Go\\Now","A|B;C\\D"])");
    JsonCursor cur(key);
    JsonArrayIter ait{};
    LATTER_CHECK(cur.enter_array(ait));
    std::string k_title, k_artist;
    LATTER_CHECK(cur.next_elem(ait) && cur.read_string(k_title));
    LATTER_CHECK(cur.next_elem(ait) && cur.read_string(k_artist));
    LATTER_CHECK(!cur.next_elem(ait) && cur.ok());
    LATTER_CHECK(k_title == title && k_artist == artist);

    media_state() = MediaState{};
    media_state().title = title;
    media_state().artist = artist;
    MockRpcOutbox rpc_box{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&rpc_box);
    const int req_id = emit_music_lyrics_fetch("", "media_player.desk", 1500U);
    LATTER_CHECK(req_id > 0 && !rpc_box.published.empty());
    std::string joined;
    for (const auto &f : rpc_box.published) joined += f;
    LATTER_CHECK(joined.find("\"mode\":\"lyrics_fetch\"") != std::string::npos);
    LATTER_CHECK(joined.find("Run | Hide; Go") != std::string::npos);
  }

  // 6. collect_active_world_clocks(): parses world_clocks_summary JSON array & matches custom_lbl
  {
    PersistedDevicePrefs p{};
    p.show_utc_clock = false;
    std::strncpy(p.world_clocks_spec,
                 "HQ\\West|America/Los_Angeles;Other|America/Los_Angeles",
                 sizeof(p.world_clocks_spec) - 1U);
    AreaContextState ac{};
    ac.world_clocks_summary =
        R"([{"z":"America/Los_Angeles","l":"Other","a":"PST","o":-480,"d":0},)"
        R"({"z":"America/Los_Angeles","l":"HQ\\West","a":"PDT","o":-420,"d":1}])";
    WorldClockEntry entries[kMaxWorldClocks + 1]{};
    const int n = collect_active_world_clocks(p, ac, entries);
    LATTER_CHECK(n == 2);
    LATTER_CHECK(entries[0].city == "HQ\\West");
    LATTER_CHECK(entries[0].abbr == "PDT");
    LATTER_CHECK(entries[0].utc_offset_min == -420);
    LATTER_CHECK(entries[0].is_dst);
    LATTER_CHECK(entries[1].city == "Other");
    LATTER_CHECK(entries[1].abbr == "PST");
    LATTER_CHECK(entries[1].utc_offset_min == -480);
    LATTER_CHECK(!entries[1].is_dst);
  }

  // 7. parse_cameras_records(): parses JSON objects preserving \, |, ; in all fields
  {
    const std::string wire =
        R"([{"id":"camera.front;door","n":"Front | Entry","a":"area\\foyer","c":63,"u":"lock.front;door|1\\a"},)"
        R"({"id":"camera.back","n":"Back Yard","a":"backyard","c":5,"u":"lock.back_gate"}])";
    std::vector<CameraRecord> cams;
    const int n = parse_cameras_records(wire, cams);
    LATTER_CHECK(n == 2);
    LATTER_CHECK(cams[0].entity_id == "camera.front;door");
    LATTER_CHECK(cams[0].name == "Front | Entry");
    LATTER_CHECK(cams[0].area_id == "area\\foyer");
    LATTER_CHECK(cams[0].caps == 0x3FU);
    LATTER_CHECK(cams[0].unlock_entity == "lock.front;door|1\\a");
    LATTER_CHECK(cams[0].has_unlock() && cams[0].unlock_is_lock());
    LATTER_CHECK(cams[1].unlock_entity == "lock.back_gate");
  }

  // 8. Native LatterRuntime migration & zero-legacy source invariants
  {
    const std::string sys_core = read_repo_file("../../modules/system_core.yaml");
    const std::string rt_cpp = read_repo_glob("../../components/latter_core", "latter_runtime", ".cpp");
    const std::string batt_cpp = read_repo_file("../../components/latter_core/power_battery.cpp");
    LATTER_CHECK(sys_core.find("LATTER_YAML_REV = 2026123008L") != std::string::npos);
    LATTER_CHECK(sys_core.find("base.yaml") == std::string::npos);
    LATTER_CHECK(rt_cpp.find("send_device_hello") != std::string::npos);
    LATTER_CHECK(sys_core.find("homeassistant_services: true") != std::string::npos);
    LATTER_CHECK(rt_cpp.find("refresh_pin_session_key_from_api") != std::string::npos);
    LATTER_CHECK(sys_core.find("try_handle_pin_session_key_command") == std::string::npos);
    LATTER_CHECK(sys_core.find("set_pin_key") == std::string::npos);
    LATTER_CHECK(sys_core.find("latter_rpc_outbox") == std::string::npos);
    LATTER_CHECK(sys_core.find("on_ha_client_connected") == std::string::npos);
    LATTER_CHECK(sys_core.find("on_proto_domain_pushed") == std::string::npos);
    LATTER_CHECK(sys_core.find("on_device_command") == std::string::npos);
    LATTER_CHECK(sys_core.find("on_hello_sent") == std::string::npos);
    LATTER_CHECK(rt_cpp.find("STOP_HA_MUSIC") == std::string::npos);
    LATTER_CHECK(rt_cpp.find("media_stop_playback") == std::string::npos);
    LATTER_CHECK(batt_cpp.find("hw_wait_pwr_key_release") == std::string::npos);
    LATTER_CHECK(batt_cpp.find("hal_wait_pwr_key_release") == std::string::npos);
  }

  // 9. Compiled YAML-offload helpers & out-of-line RPC default sink parity
  {
    reset_runtime_state();
    reset_all_proto_rev_guards();
    auto &prefs = persisted_prefs();
    prefs = PersistedDevicePrefs{};

    // dispatch_proto_domain_push handles all 15 canonical domains
    LATTER_CHECK(dispatch_proto_domain_push(
        "weather_forecast",
        build_proto_kv_packet(700, 1, {{"condition", "rainy"}, {"temperature", "61.5"}}), 5000U));
    LATTER_CHECK(weather_state().condition == "rainy");
    LATTER_CHECK(dispatch_proto_domain_push(
        "device_runtime_config",
        build_proto_kv_packet(700, 1, {{"home_categories", "alarm,thermostat"}}), 5000U));
    LATTER_CHECK(dispatch_proto_domain_push(
        "home_hub_catalog",
        build_proto_json_packet(
            700, 1,
            R"({"chunk_index":0,"chunk_count":1,"alarms_meta":[{"id":"alarm_control_panel.home","n":"Home Alarm","a":"","c":63}]})"),
        5000U));
    LATTER_CHECK(home_hub_state().alarm_count() == 1 &&
                 home_hub_state().alarms[0].entity_id == "alarm_control_panel.home");
    LATTER_CHECK(dispatch_proto_domain_push(
        "cameras_catalog",
        build_proto_json_packet(
            700, 1,
            R"({"chunk_index":0,"chunk_count":1,"cameras_summary":[{"id":"camera.front","n":"Front","a":"entry","c":9,"u":""}]})"),
        5000U));
    LATTER_CHECK(count_configured_cameras(cameras_state()) == 1);
    LATTER_CHECK(!dispatch_proto_domain_push("unknown_domain", R"({"v":1,"e":1,"r":1,"d":{}})", 5000U));

    // Legacy set_pin_key command is never accepted; HKDF derives from Noise PSK + boot_id
    latter_rpc::clear_pin_session_key();
    LATTER_CHECK(!latter_rpc::has_pin_session_key());
    (void)derive_test_pin_session_key(0x33U, "777");
    LATTER_CHECK(latter_rpc::has_pin_session_key());
    latter_rpc::clear_pin_session_key();

    // apply_remote_screen_brightness_cmd (Decision A1: mirrors Quick Actions Brightness)
    bool need_wake = false;
    weather_state().sun_state = "above_horizon";
    LATTER_CHECK(apply_remote_screen_brightness_cmd("set_screen_bri:64", 6000U, false, need_wake, true, 12));
    LATTER_CHECK(need_wake && persisted_prefs().day_brightness == 64 &&
                 runtime_state().nav.ambient_bri_override_pct == -1);
    prefs.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::AmbientLight);
    area_ctx_state().area_ambient_pct = 50;
    LATTER_CHECK(apply_remote_screen_brightness_cmd("set_screen_bri:68", 6050U, false, need_wake, true, 12));
    LATTER_CHECK(need_wake && runtime_state().nav.ambient_bri_override_pct == 68 &&
                 persisted_prefs().day_brightness == 64);
    prefs.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::Disabled);
    LATTER_CHECK(apply_remote_screen_brightness_cmd("set_screen_bri:72", 6100U, false, need_wake, true, 12));
    LATTER_CHECK(need_wake && persisted_prefs().manual_brightness == 72 &&
                 runtime_state().nav.ambient_bri_override_pct == -1);
    LATTER_CHECK(!apply_remote_screen_brightness_cmd("set_screen_bri:abc", 6200U, true, need_wake));

    // Out-of-line latter_actions default sink after explicit bind_test_rpc_outbox
    MockRpcOutbox default_box{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&default_box);
    emit_media_command("play");
    LATTER_CHECK(!default_box.published.empty());
    LATTER_CHECK(default_box.published[0].find("\"s\":\"media_command\"") != std::string::npos);

    // Extracted device_sync_controllers helpers
    reset_runtime_state();
    bind_test_rpc_outbox(&default_box);
    auto &rs = runtime_state();
    auto &dp = persisted_prefs();
    dp = PersistedDevicePrefs{};

    reset_test_spies();
    spy_runtime().panel_on = true;
    execute_device_command("restart", 7000U);
    LATTER_CHECK(spy_runtime().restart_device_calls == 1);

    reset_test_spies();
    spy_runtime().panel_on = true;
    execute_device_command("nav:music", 7100U);
    LATTER_CHECK(spy_ui_bridge().execute_device_ui_command_calls == 1 &&
                 spy_ui_bridge().last_ui_cmd == "nav:music");

    reset_test_spies();
    spy_runtime().panel_on = true;
    spy_runtime().wifi_up = true;
    execute_device_command("set_profiler_on", 7200U);
    LATTER_CHECK(spy_runtime().set_ble_profile_logging_calls == 1 &&
                 spy_runtime().last_ble_prof_log && profiler_enabled());
    LATTER_CHECK(profiler_timer_state().last_10s_log_ms == 7200U);
    LATTER_CHECK(profiler_timer_state().last_logged_pwr_state == rs.nav.display_power_state);
    // Re-sending set_profiler_on while already active refreshes timer without duplicating startup burst
    profiler_mark_power_logged(7100U, 2);
    reset_test_spies();
    spy_runtime().panel_on = true;
    execute_device_command("set_profiler_on", 7250U);
    LATTER_CHECK(spy_runtime().publish_device_telemetry_calls == 1 && profiler_enabled());
    LATTER_CHECK(profiler_timer_state().last_10s_log_ms == 7100U);
    reset_test_spies();
    spy_runtime().panel_on = true;
    execute_device_command("set_profiler_off", 7300U);
    LATTER_CHECK(spy_runtime().set_ble_profile_logging_calls == 1 &&
                 !spy_runtime().last_ble_prof_log && !profiler_enabled());
    LATTER_CHECK(profiler_timer_state().last_logged_pwr_state == -1);

    // Atomic single-packet device_telemetry & uint32_t seq wraparound (0xFFFFFFFF -> 1)
    {
      latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
      latter_rpc::rpc_state().boot_id = 0xec1b416eU;
      latter_rpc::rpc_state().next_seq = 11U;
      bind_test_rpc_outbox(&default_box);
      default_box.published.clear();
      std::string link_p(240, 'a');
      latter_rpc::emit("device_telemetry", {
          {"link_json", link_p},
          {"int_ram_free_kb", "91"},
          {"int_ram_min_kb", "54"},
          {"int_ram_largest_kb", "50"},
          {"psram_min_kb", "1745"},
          {"ble_active", "1"},
          {"profiler_on", "0"},
      });
      LATTER_CHECK(default_box.published.size() == 1U);
      LATTER_CHECK(default_box.published[0].rfind("ec1b416e:11|{", 0) == 0);
      LATTER_CHECK(default_box.published[0].size() > 400U);

      latter_rpc::rpc_state().next_seq = 0xFFFFFFFFU;
      default_box.published.clear();
      latter_rpc::emit("set_active_area", {{"area_id", "studio"}});
      latter_rpc::emit("set_active_area", {{"area_id", "kitchen"}});
      LATTER_CHECK(default_box.published.size() == 2U);
      LATTER_CHECK(default_box.published[0].rfind("ec1b416e:4294967295|{", 0) == 0);
      LATTER_CHECK(default_box.published[1].rfind("ec1b416e:1|{", 0) == 0);

      latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
      bind_test_rpc_outbox(&default_box);
      default_box.published.clear();
    }

    rs.nav.display_power_state = 0;
    rs.nav.gui_page = PageId::HOME;
    dp.bedtime_active = true;
    device_prefs_state().last_effects = kPrefEffectBedtime | kPrefEffectThemePreset | kPrefEffectRedraw;
    reset_test_spies();
    spy_runtime().panel_on = true;
    spy_ui_bridge().last_touch_override = 5000U;
    apply_device_prefs_effects_now(25000U);
    LATTER_CHECK(spy_ui_bridge().apply_theme_preset_calls > 0 &&
                 spy_runtime().sync_display_brightness_calls > 0 &&
                 (spy_runtime().enter_screensaver_calls > 0 || spy_runtime().turn_screen_off_calls > 0) &&
                 (spy_ui_bridge().schedule_disp_calls > 0 || spy_ui_bridge().schedule_coalesced_disp_calls > 0));
    LATTER_CHECK(device_prefs_state().last_effects == 0U);

    rs.nav.ambient_bri_ramp_pending = true;
    const auto bri_plan = evaluate_display_brightness_sync(26000U, true, 12, false, false, 0.0f);
    LATTER_CHECK(bri_plan.apply_call && !rs.nav.ambient_bri_ramp_pending);

    link_state().ha_connected = true;
    rs.nav.last_pub_display_power_state = -1;
    default_box.published.clear();
    LATTER_CHECK(publish_display_state_if_changed(true, 12));
    LATTER_CHECK(!publish_display_state_if_changed(true, 12));

    rs.alert.active = true;
    rs.voice.resume_music_after = true;
    reset_test_spies();
    dismiss_active_alert_banner(27000U);
    LATTER_CHECK(spy_runtime().resume_music_after_va_calls == 1 && spy_runtime().sync_camera_stream_calls == 0);
    LATTER_CHECK(!rs.alert.active);

    rs.nav.gui_page = 4;
    rs.nav.system_menu_mode = 1;  // SystemMenuMode::DISPLAY
    rs.nav.menu_scroll_active = true;
    rs.nav.menu_scroll_target_page = 2;
    commit_menu_scroll_target();
    LATTER_CHECK(!rs.nav.menu_scroll_active && rs.nav.display_menu_page == 2);
  }
}

void test_area_light_color_slots_and_rpc() {
  using namespace latter_core;

  // 1. rgb24_to_hsv and format_hex_rgb_u24 accuracy
  float hue = -1.0f, sat = -1.0f;
  rgb24_to_hsv(0xFF0000U, hue, sat);
  LATTER_CHECK(std::fabs(hue - 0.0f) < 0.5f && std::fabs(sat - 1.0f) < 0.01f);
  rgb24_to_hsv(0x00FF00U, hue, sat);
  LATTER_CHECK(std::fabs(hue - 120.0f) < 0.5f && std::fabs(sat - 1.0f) < 0.01f);
  rgb24_to_hsv(0x0000FFU, hue, sat);
  LATTER_CHECK(std::fabs(hue - 240.0f) < 0.5f && std::fabs(sat - 1.0f) < 0.01f);
  rgb24_to_hsv(0xFF00FFU, hue, sat);
  LATTER_CHECK(std::fabs(hue - 300.0f) < 0.5f && std::fabs(sat - 1.0f) < 0.01f);
  rgb24_to_hsv(0x00AAFFU, hue, sat);
  LATTER_CHECK(std::fabs(hue - 200.0f) < 0.5f && std::fabs(sat - 1.0f) < 0.01f);
  rgb24_to_hsv(0xFFFFFFU, hue, sat);
  LATTER_CHECK(std::fabs(sat) < 0.01f);
  LATTER_CHECK(format_hex_rgb_u24(0x3388FFU) == "#3388FF");

  // 2. JSON latter_set_slots parsing & live LIGHT_DETAIL sync outside local edit guard
  reset_runtime_state();
  reset_all_proto_rev_guards();
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  auto &rt = runtime_state();
  const std::string slots_init =
      R"([{"n":"Desk Lamp","id":"light.desk_lamp","t":"light","a":1,"lv":72,"col":"#00FF80","k":3100},)"
      R"({"n":"Floor Lamp","id":"light.floor_lamp","t":"light","a":0,"lv":0}])";
  bool changed = false;
  LATTER_CHECK(apply_slots_action(
      1, 1, "", "entities", 1, 1, slots_init, 1000U, true, rt, &changed));
  LATTER_CHECK(changed);
  LATTER_CHECK(rt.area_entity_slots()[0].has_color);
  LATTER_CHECK(rt.area_entity_slots()[0].color_rgb == 0x00FF80U);
  LATTER_CHECK(rt.area_entity_slots()[0].kelvin == 3100);
  LATTER_CHECK(!rt.area_entity_slots()[1].has_color && rt.area_entity_slots()[1].kelvin == 0);

  // 2b. Area Picker slot parsing populates icon & subtitle and clears them on tail reset
  {
    const std::string rec_area =
        R"([{"n":"Garage","id":"garage","t":"area","a":1,"lv":-1,"i":"mdi:garage","sub":"71° · 2 on"}])";
    bool area_changed = false;
    LATTER_CHECK(apply_slots_action(
        10, 10, "", "areas", 1, 1, rec_area, 1200U, false, rt, &area_changed));
    LATTER_CHECK(area_changed);
    LATTER_CHECK(rt.area_list_slots()[0].name == "Garage");
    LATTER_CHECK(rt.area_list_slots()[0].icon == "mdi:garage");
    LATTER_CHECK(rt.area_list_slots()[0].subtitle == "71° · 2 on");
    LATTER_CHECK(apply_slots_action(
        11, 11, "", "areas", 1, 1, "[]", 1300U, false, rt, &area_changed));
    LATTER_CHECK(area_changed);
    LATTER_CHECK(rt.area_list_slots()[0].icon.empty() && rt.area_list_slots()[0].subtitle.empty());
  }

  // Open Light Inspector on Desk Lamp, then simulate remote HA change while outside guard (>1500 ms)
  rt.nav.gui_page = PageId::AREA;
  rt.nav.area_subpage = 2;  // AreaSubpage::LIGHT_DETAIL
  rt.area.light_insp_domain = "light";
  rt.area.light_insp_entity_id = "light.desk_lamp";
  rt.area.light_insp_local_edit_ms = 2000U;
  LATTER_CHECK(sync_light_inspector_from_slot(rt.area_entity_slots()[0], rt.area, true));

  // Push inside 1500 ms guard window (now = 2500 ms) keeps local state untouched
  const std::string rec_stale =
      R"([{"n":"Desk Lamp","id":"light.desk_lamp","t":"light","a":1,"lv":40,"col":"#FF0000","k":4200}])";
  LATTER_CHECK(apply_slots_action(2, 2, "", "entities", 1, 1, rec_stale, 2500U, true, rt, &changed));
  LATTER_CHECK(rt.area.color_hex_param == "#00FF80");
  LATTER_CHECK(rt.area.light_insp_kelvin == 3100);

  // Push outside 1500 ms guard window (now = 4000 ms) live-syncs inspector
  LATTER_CHECK(apply_slots_action(3, 3, "", "entities", 1, 1, rec_stale, 4000U, true, rt, &changed));
  LATTER_CHECK(changed);
  LATTER_CHECK(rt.area.color_hex_param == "#FF0000");
  LATTER_CHECK(std::fabs(rt.area.light_insp_hue_deg - 0.0f) < 0.5f);
  LATTER_CHECK(std::fabs(rt.area.light_insp_sat - 1.0f) < 0.01f);
  LATTER_CHECK(rt.area.light_insp_kelvin == 4200);
  LATTER_CHECK(rt.area.light_insp_bri_pct == 40);

  // Turning light off clears color/kelvin in slot
  LATTER_CHECK(apply_slots_action(
      4, 4, "", "entities", 1, 1, R"([{"n":"Desk Lamp","id":"light.desk_lamp","t":"light","a":0,"lv":0}])",
      4500U, true, rt, &changed));
  LATTER_CHECK(changed);
  LATTER_CHECK(!rt.area_entity_slots()[0].has_color && rt.area_entity_slots()[0].kelvin == 0);

  // 2b. Full-attribute slot parsing (D-108): caps, mk, xk
  const std::string rec_caps =
      R"([{"n":"Desk Lamp","id":"light.desk_lamp","t":"light","a":1,"lv":65,"col":"#22CCFF","k":3200,"caps":7,"mk":2200,"xk":6000}])";
  LATTER_CHECK(apply_slots_action(5, 5, "", "entities", 1, 1, rec_caps, 6500U, true, rt, &changed));
  LATTER_CHECK(changed);
  LATTER_CHECK(rt.area_entity_slots()[0].caps == 7U);
  LATTER_CHECK(rt.area_entity_slots()[0].min_kelvin == 2200);
  LATTER_CHECK(rt.area_entity_slots()[0].max_kelvin == 6000);
  LATTER_CHECK(rt.area.light_insp_caps == 7U);
  LATTER_CHECK(rt.area.light_insp_min_kelvin == 2200);
  LATTER_CHECK(rt.area.light_insp_max_kelvin == 6000);

  // 2c. PC-02: Signed <= 0 C current_temp hydration on type == "climate" slots
  {
    rt.nav.gui_page = PageId::AREA;
    rt.nav.area_subpage = 2;
    rt.area.light_insp_domain = "climate";
    rt.area.light_insp_entity_id = "climate.garage";
    rt.area.light_insp_local_edit_ms = 0U;
    home_hub_state().area_climates.clear();

    const std::string rec_zero =
        R"([{"n":"Garage","id":"climate.garage","t":"climate","a":1,"lv":5,"k":0,"caps":195,"sub":"heat"}])";
    LATTER_CHECK(apply_slots_action(20, 20, "", "entities", 1, 1, rec_zero, 7000U, true, rt, &changed));
    LATTER_CHECK(rt.area_entity_slots()[0].has_kelvin && rt.area_entity_slots()[0].kelvin == 0);
    const auto *z0 = find_climate_item_by_id_const("climate.garage");
    LATTER_CHECK(z0 != nullptr && std::fabs(z0->current_temp - 0.0f) < 0.01f);

    const std::string rec_neg =
        R"([{"n":"Garage","id":"climate.garage","t":"climate","a":1,"lv":5,"k":-5,"caps":195,"sub":"heat"}])";
    LATTER_CHECK(apply_slots_action(21, 21, "", "entities", 1, 1, rec_neg, 7100U, true, rt, &changed));
    LATTER_CHECK(rt.area_entity_slots()[0].has_kelvin && rt.area_entity_slots()[0].kelvin == -5);
    const auto *zneg = find_climate_item_by_id_const("climate.garage");
    LATTER_CHECK(zneg != nullptr && std::fabs(zneg->current_temp - (-5.0f)) < 0.01f);

    // Non-climate slots keep > 0 kelvin requirement
    const std::string rec_light_zero =
        R"([{"n":"Lamp","id":"light.lamp","t":"light","a":1,"lv":50,"k":0}])";
    LATTER_CHECK(apply_slots_action(22, 22, "", "entities", 1, 1, rec_light_zero, 7200U, true, rt, &changed));
    LATTER_CHECK(!rt.area_entity_slots()[0].has_kelvin && rt.area_entity_slots()[0].kelvin == 0);
    rt.nav.area_subpage = 0;
  }

  // 3. emit_area_action allows validated #RRGGBB for set_color without PIN key,
  //    rejects invalid hex for set_color, and still enforces PIN wrapping for security actions.
  struct FakeOutbox {
    std::vector<std::string> frames;
    void publish_state(const std::string &s) { frames.push_back(s); }
  } box;
  latter_rpc::clear_pin_session_key();
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  latter_rpc::rpc_state().boot_id = 0x12345678U;
  bind_test_rpc_outbox(&box);

  emit_area_action("light.desk_lamp", "set_color", -1, "office", "#3388FF");
  LATTER_CHECK(box.frames.size() == 1U);
  LATTER_CHECK(box.frames[0].find("\"action\":\"set_color\"") != std::string::npos);
  LATTER_CHECK(box.frames[0].find("\"code\":\"#3388FF\"") != std::string::npos);
  LATTER_CHECK(box.frames[0].find("\"level\":\"-1\"") != std::string::npos);

  box.frames.clear();
  emit_area_action("light.desk_lamp", "set_color", -1, "office", "123456");
  LATTER_CHECK(box.frames.empty());  // non-hex rejected

  emit_area_action("lock.front_door", "unlock", -1, "entry", "123456");
  LATTER_CHECK(box.frames.empty());  // security PIN blocked without session key

  const std::string area_kid = derive_test_pin_session_key(0x77U, "305419896");
  emit_area_action("lock.front_door", "unlock", -1, "entry", "123456");
  LATTER_CHECK(box.frames.size() == 1U);
  LATTER_CHECK(box.frames[0].find("\"code\":\"v1:" + area_kid + ":") != std::string::npos);

  latter_rpc::clear_pin_session_key();
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};

  // 4. Remote volume RPC (emit_remote_action volume_set vs command) + 3000ms optimistic drag/mute guard
  {
    static_assert(RemoteSubpage::DPAD == 0 && RemoteSubpage::DEVICES == 1 && RemoteSubpage::VOLUME == 2);
    static_assert(kRemVolSet == 0x01U && kRemVolStep == 0x02U &&
                  kRemVolMute == 0x04U && kRemVolHasLevel == 0x08U);

    box.frames.clear();
    latter_rpc::rpc_state().boot_id = 0x12345678U;
    bind_test_rpc_outbox(&box);

    emit_remote_action(2, "volume_set", "", 0.0f, 118);
    LATTER_CHECK(box.frames.size() == 1U);
    LATTER_CHECK(box.frames[0].find("\"action\":\"volume_set\"") != std::string::npos);
    LATTER_CHECK(box.frames[0].find("\"volume_level\":\"100\"") != std::string::npos);

    box.frames.clear();
    emit_remote_action(2, "command", "up");
    LATTER_CHECK(box.frames.size() == 1U);
    LATTER_CHECK(box.frames[0].find("\"command\":\"up\"") != std::string::npos);
    LATTER_CHECK(box.frames[0].find("volume_level") == std::string::npos);
    LATTER_CHECK(box.frames[0].find("\"text\"") == std::string::npos);

    // 4b. Remote voice dictation RPC (send_text) + STT trailing punctuation / UTF-8 cap + slot/cap cancellation
    box.frames.clear();
    emit_remote_action(1, "send_text", "", 0.0f, -1, "latter test");
    LATTER_CHECK(box.frames.size() == 1U);
    LATTER_CHECK(box.frames[0].find("\"action\":\"send_text\"") != std::string::npos);
    LATTER_CHECK(box.frames[0].find("\"text\":\"latter test\"") != std::string::npos);
    LATTER_CHECK(box.frames[0].find("\"command\":\"\"") != std::string::npos);
    LATTER_CHECK(box.frames[0].find("volume_level") == std::string::npos);

    reset_runtime_state();
    start_remote_dictation(1000U);
    LATTER_CHECK(remote_dictation_active() && runtime_state().remote.action_feedback == "Listening...");
    LATTER_CHECK(finish_remote_dictation("  Latter test...!? ", 1500U));
    LATTER_CHECK(!remote_dictation_active());
    LATTER_CHECK(runtime_state().remote.dictation_text == "Latter test");
    LATTER_CHECK(runtime_state().remote.action_feedback == "Sent: Latter test");
    LATTER_CHECK(runtime_state().remote.feedback_timer == 1500U);

    start_remote_dictation(2000U);
    LATTER_CHECK(!finish_remote_dictation("   ...?!  ", 2200U));
    LATTER_CHECK(!remote_dictation_active() && runtime_state().remote.dictation_text.empty());
    LATTER_CHECK(runtime_state().remote.action_feedback == "Didn't catch that");

    // 41 x 3-byte UTF-8 euro signs -> cleanly truncated to 40 (120 bytes)
    std::string utf8_long;
    for (int i = 0; i < 41; ++i) utf8_long += "\xE2\x82\xAC";
    start_remote_dictation(2500U);
    LATTER_CHECK(finish_remote_dictation(utf8_long, 2600U));
    LATTER_CHECK(runtime_state().remote.dictation_text.size() == 120U);

    start_remote_dictation(3000U);
    cancel_remote_dictation("Cancelled", 3100U);
    LATTER_CHECK(!remote_dictation_active() && runtime_state().remote.action_feedback == "Cancelled");

    reset_runtime_state();
    reset_all_proto_rev_guards();
    proto_domain_reducer().reset();

    auto &rem_st = remote_state();
    rem_st.catalog_epoch = 1U;
    rem_st.catalog_rev = 1U;
    rem_st.live_epoch = 1U;
    rem_st.live_rev = 1U;
    rem_st.active_slot = 0;
    rem_st.configured_count = 2;
    rem_st.catalog_slots = {
        {"remote.shield", "Shield TV", true},
        {"media_player.bed", "Primary Area TV", true},
    };
    rem_st.vol_target_name = "Marantz AVR";
    rem_st.vol_pct = 35;
    rem_st.vol_muted = false;
    rem_st.vol_caps = kRemVolSet | kRemVolStep | kRemVolMute | kRemVolHasLevel;
    rem_st.remote_caps = kRemCapTextInput;

    reset_test_spies();
    proto_domain_reducer().reduce("remote_live", 5000U);
    LATTER_CHECK(remote_vol_target_name() == "Marantz AVR");
    LATTER_CHECK(remote_target_vol_pct() == 35);
    LATTER_CHECK(!remote_vol_muted());
    LATTER_CHECK(remote_vol_caps() == (kRemVolSet | kRemVolStep | kRemVolMute | kRemVolHasLevel));
    LATTER_CHECK(remote_caps() == kRemCapTextInput);
    LATTER_CHECK(remote_has_mic_slot());
    LATTER_CHECK(remote_mode_bar_count() == 4);

    // Active remote dictation cancels automatically when capability drops
    start_remote_dictation(5050U);
    rem_st.remote_caps = 0U;
    proto_domain_reducer().reduce("remote_live", 5100U);
    LATTER_CHECK(!remote_dictation_active());
    LATTER_CHECK(remote_caps() == 0U && remote_mode_bar_count() == 3);
    rem_st.remote_caps = kRemCapTextInput;
    proto_domain_reducer().reduce("remote_live", 5100U);

    // now_ms == 0U is preserved faithfully and protected by has_local_vol_tap
    set_remote_local_volume(50, 0U);
    LATTER_CHECK(remote_last_local_vol_tap_ms() == 0U);
    LATTER_CHECK(remote_has_local_vol_tap());
    set_remote_local_mute(true, 0U);
    LATTER_CHECK(remote_last_local_vol_tap_ms() == 0U);
    LATTER_CHECK(remote_has_local_vol_tap());

    // Optimistic guard remains active at now_ms = 0U and up to 3000U, then syncs at 3001U
    rem_st.vol_pct = 35;
    rem_st.vol_muted = false;
    proto_domain_reducer().reduce("remote_live", 0U);
    LATTER_CHECK(remote_target_vol_pct() == 50);
    LATTER_CHECK(remote_vol_muted());
    LATTER_CHECK(remote_has_local_vol_tap());

    proto_domain_reducer().reduce("remote_live", 3000U);  // 3000 - 0 == 3000 <= 3000 -> protected
    LATTER_CHECK(remote_target_vol_pct() == 50);
    LATTER_CHECK(remote_vol_muted());
    LATTER_CHECK(remote_has_local_vol_tap());

    proto_domain_reducer().reduce("remote_live", 3001U);  // 3001 - 0 == 3001 > 3000 -> synced and guard disarmed
    LATTER_CHECK(remote_target_vol_pct() == 35);
    LATTER_CHECK(!remote_vol_muted());
    LATTER_CHECK(!remote_has_local_vol_tap());

    // Pre-rollover tap at 0xFFFFFF00U remains protected across uint32_t rollover at 0U and 2744U
    set_remote_local_volume(66, 0xFFFFFF00U);
    set_remote_local_mute(true, 0xFFFFFF00U);
    LATTER_CHECK(remote_last_local_vol_tap_ms() == 0xFFFFFF00U);
    LATTER_CHECK(remote_has_local_vol_tap());

    proto_domain_reducer().reduce("remote_live", 0U);  // 0U - 0xFFFFFF00U == 256U <= 3000U -> protected
    LATTER_CHECK(remote_target_vol_pct() == 66);
    LATTER_CHECK(remote_vol_muted());
    LATTER_CHECK(remote_has_local_vol_tap());

    proto_domain_reducer().reduce("remote_live", 2744U);  // 2744U - 0xFFFFFF00U == 3000U <= 3000U -> protected
    LATTER_CHECK(remote_target_vol_pct() == 66);
    LATTER_CHECK(remote_vol_muted());
    LATTER_CHECK(remote_has_local_vol_tap());

    proto_domain_reducer().reduce("remote_live", 2745U);  // 2745U - 0xFFFFFF00U == 3001U > 3000U -> synced and guard disarmed
    LATTER_CHECK(remote_target_vol_pct() == 35);
    LATTER_CHECK(!remote_vol_muted());
    LATTER_CHECK(!remote_has_local_vol_tap());

    // Optimistic local drag/mute protection within 3000ms window
    set_remote_local_volume(72, 5200U);
    set_remote_local_mute(true, 5200U);
    LATTER_CHECK(remote_last_local_vol_tap_ms() == 5200U);
    LATTER_CHECK(remote_has_local_vol_tap());

    rem_st.vol_pct = 35;
    rem_st.vol_muted = false;
    proto_domain_reducer().reduce("remote_live", 8200U);  // 8200 - 5200 == 3000 <= 3000 -> protected
    LATTER_CHECK(remote_target_vol_pct() == 72);
    LATTER_CHECK(remote_vol_muted());

    // After > 3000ms, server state resumes
    proto_domain_reducer().reduce("remote_live", 8201U);  // 8201 - 5200 == 3001 > 3000 -> synced
    LATTER_CHECK(remote_target_vol_pct() == 35);
    LATTER_CHECK(!remote_vol_muted());
    LATTER_CHECK(!remote_has_local_vol_tap());

    // Switching active_slot overrides the 3000ms guard immediately and clears prior slot tap timestamp
    set_remote_local_volume(88, 9000U);
    set_remote_local_mute(true, 9000U);
    rem_st.active_slot = 1;
    rem_st.vol_target_name = "Primary Area TV";
    rem_st.vol_pct = 20;
    rem_st.vol_muted = false;
    proto_domain_reducer().reduce("remote_live", 9100U);
    LATTER_CHECK(remote_vol_target_name() == "Primary Area TV");
    LATTER_CHECK(remote_target_vol_pct() == 20);
    LATTER_CHECK(!remote_vol_muted());
    LATTER_CHECK(remote_last_local_vol_tap_ms() == 0U);
    LATTER_CHECK(!remote_has_local_vol_tap());

    // Follow-up remote_live push on the new slot within 3000ms of prior slot's tap is NOT suppressed
    rem_st.vol_pct = 28;
    rem_st.vol_muted = true;
    proto_domain_reducer().reduce("remote_live", 9400U);
    LATTER_CHECK(remote_target_vol_pct() == 28);
    LATTER_CHECK(remote_vol_muted());
    LATTER_CHECK(remote_last_local_vol_tap_ms() == 0U);
    LATTER_CHECK(!remote_has_local_vol_tap());

    // reset_runtime_state() clears remote_has_local_vol_tap()
    set_remote_local_volume(44, 9500U);
    LATTER_CHECK(remote_has_local_vol_tap());
    reset_runtime_state();
    LATTER_CHECK(!remote_has_local_vol_tap());
    LATTER_CHECK(remote_last_local_vol_tap_ms() == 0U);

    // Early boot (< 3000 ms) remote_catalog arrival redraws Home immediately & steady-state
    // volume updates do not clobber home_dock_page() or force redundant Home redraws.
    reset_hibernate_snapshot_for_test();
    auto &rs_boot = runtime_state();
    rs_boot.nav.gui_page = PageId::HOME;
    rs_boot.nav.home_subpage = 0;
    rs_boot.nav.display_power_state = 0;
    auto &rem_boot = remote_state();
    rem_boot.catalog_epoch = 1U;
    rem_boot.catalog_rev = 1U;
    rem_boot.live_epoch = 1U;
    rem_boot.live_rev = 1U;
    rem_boot.active_slot = 0;
    rem_boot.configured_count = 1;
    rem_boot.catalog_slots = {{"remote.apple_tv", "Apple TV", true}};
    reset_test_spies();
    proto_domain_reducer().reduce("remote_catalog", 500U);
    LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls > 0);
    LATTER_CHECK(spy_ui_bridge().schedule_disp_calls > 0);
    LATTER_CHECK(spy_runtime().ensure_ui_anim_poller_calls > 0);
    LATTER_CHECK(hibernate_snapshot_sync_state().dirty);

    // Steady-state remote volume change on Home keeps home_dock_page intact without redundant redraw
    home_dock_page() = 1;
    rem_boot.vol_pct = 55;
    reset_test_spies();
    proto_domain_reducer().reduce("remote_live", 4500U);
    LATTER_CHECK(home_dock_page() == 1);
    LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls == 0);
    LATTER_CHECK(spy_ui_bridge().schedule_disp_calls == 0);

    // On PageId::REMOTE, steady-state updates still redraw immediately even at now_ms < 3000
    rs_boot.nav.gui_page = PageId::REMOTE;
    reset_test_spies();
    proto_domain_reducer().reduce("remote_live", 1200U);
    LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls > 0);
    LATTER_CHECK(spy_ui_bridge().schedule_disp_calls > 0);

    reset_hibernate_snapshot_for_test();
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  }
}

void test_protocol_and_optimistic_sync() {
  using namespace latter_core;

  // 1. Cumulative ACK (acked_boot_id + acked_client_seq): per-key clearing & prefs_seq gating
  {
    reset_runtime_state();
    reset_all_proto_rev_guards();
    auto &p = persisted_prefs();
    auto &dp = device_prefs_state();
    p = PersistedDevicePrefs{};
    dp = DevicePrefsState{};
    dp.loaded = true;
    MockRpcOutbox box{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    latter_rpc::rpc_state().boot_id = 0x55AA1234U;
    bind_test_rpc_outbox(&box);

    uint32_t eff = 0U;
    LATTER_CHECK(record_local_pref_edit(PrefKey::DO_NOT_DISTURB, "1", 1000U, eff));
    const uint32_t seq1 = dp.key_edit_seq[static_cast<size_t>(PrefKey::DO_NOT_DISTURB)];
    LATTER_CHECK(seq1 >= 1U && (p.dirty_mask & pref_key_bit(PrefKey::DO_NOT_DISTURB)).any());

    LATTER_CHECK(record_local_pref_edit(PrefKey::WAKE_GREETING, "0", 1100U, eff));
    const uint32_t seq2 = dp.key_edit_seq[static_cast<size_t>(PrefKey::WAKE_GREETING)];
    LATTER_CHECK(seq2 > seq1);

    // Partial ACK for seq1 clears DO_NOT_DISTURB, preserves newer WAKE_GREETING, and does NOT advance prefs_seq yet
    const std::string bid = std::to_string(device_boot_id());
    const std::string s1 = std::to_string(seq1);
    const std::string s2 = std::to_string(seq2);
    LATTER_CHECK(parse_proto_device_prefs_payload(
        build_proto_kv_packet(1U, 1U,
                              {{"prefs_seq", "10"},
                               {"do_not_disturb", "1"},
                               {"wake_greeting", "1"},
                               {"acked_boot_id", bid},
                               {"acked_client_seq", s1}}),
        eff, 1200U));
    LATTER_CHECK((p.dirty_mask & pref_key_bit(PrefKey::DO_NOT_DISTURB)).empty());
    LATTER_CHECK((p.dirty_mask & pref_key_bit(PrefKey::WAKE_GREETING)).any());
    LATTER_CHECK(!p.wake_greeting);  // preserved local edit
    LATTER_CHECK(p.prefs_seq == 0U);  // still dirty -> did not advance prefs_seq

    // Cumulative ACK for seq2 clears WAKE_GREETING and advances prefs_seq
    LATTER_CHECK(parse_proto_device_prefs_payload(
        build_proto_kv_packet(1U, 2U,
                              {{"prefs_seq", "11"},
                               {"do_not_disturb", "1"},
                               {"wake_greeting", "0"},
                               {"acked_boot_id", bid},
                               {"acked_client_seq", s2}}),
        eff, 1300U));
    LATTER_CHECK(p.dirty_mask.empty());
    LATTER_CHECK(p.prefs_seq == 11U);

    // NVS-loaded offline dirty key (key_edit_seq == 0) gets stamped by emit_device_hello
    p.dirty_mask |= pref_key_bit(PrefKey::HOME_SUN);
    dp.key_edit_seq[static_cast<size_t>(PrefKey::HOME_SUN)] = 0U;
    const uint32_t hello_seq = emit_device_hello();
    LATTER_CHECK(hello_seq > seq2);
    LATTER_CHECK(dp.key_edit_seq[static_cast<size_t>(PrefKey::HOME_SUN)] == hello_seq);

    // record_local_custom_color_save flushes sibling dirty bits first so cumulative ACK never wipes them,
    // and emits only save_custom_color when no sibling dirty bits are pending.
    box.published.clear();
    link_state().ha_connected = true;
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    latter_rpc::rpc_state().boot_id = 0x55AA1234U;
    bind_test_rpc_outbox(&box);
    record_local_custom_color_save(0x112233U, 2000U, eff);
    LATTER_CHECK(p.custom_theme_rgb == 0x112233U && p.accent_color == 4U);
    LATTER_CHECK((p.dirty_mask & pref_key_bit(PrefKey::THEME_COLOR_HEX)).any());
    LATTER_CHECK((p.dirty_mask & pref_key_bit(PrefKey::ACCENT_COLOR)).any());
    std::string joined;
    for (const auto &fr : box.published) joined += fr;
    LATTER_CHECK(joined.find("save_custom_color") != std::string::npos);
    LATTER_CHECK(joined.find("\"client_seq\":") != std::string::npos);
    LATTER_CHECK(joined.find("set_device_prefs") != std::string::npos);

    p.dirty_mask.clear();
    box.published.clear();
    record_local_custom_color_save(0x445566U, 2100U, eff);
    std::string joined2;
    for (const auto &fr : box.published) joined2 += fr;
    LATTER_CHECK(joined2.find("save_custom_color") != std::string::npos);
    LATTER_CHECK(joined2.find("set_device_prefs") == std::string::npos);
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  }

  // 2. Direct actions: (req_id, push_seq), proactive area_id filter, cover/fan guard, stale chunk non-wipe
  {
    reset_runtime_state();
    reset_all_proto_rev_guards();
    auto &rs = runtime_state();
    rs.area.active_area_id = "kitchen";
    bool changed = false;
    const std::string blob_k = R"([{"n":"Kitchen Blinds","id":"cover.k_blinds","t":"cover","a":1,"lv":50}])";
    LATTER_CHECK(apply_slots_action(0, 10, "kitchen", "entities", 1, 1, blob_k, 1000U, true, rs, &changed));
    LATTER_CHECK(changed && rs.area_entity_slots()[0].id == "cover.k_blinds");
    // Proactive push for another area is rejected
    LATTER_CHECK(!apply_slots_action(0, 11, "bedroom", "entities", 1, 1,
                                     R"([{"n":"Bed Light","id":"light.bed","t":"light","a":1,"lv":90}])",
                                     1100U, true, rs, &changed));
    // Older push_seq on same channel is rejected
    LATTER_CHECK(!apply_slots_action(0, 9, "kitchen", "entities", 1, 1, blob_k, 1200U, true, rs, &changed));
    // Cover local edit guard protects inspector inside 1500ms window
    rs.nav.gui_page = PageId::AREA;
    rs.nav.area_subpage = 2;  // LIGHT_DETAIL
    rs.area.light_insp_domain = "cover";
    rs.area.light_insp_entity_id = "cover.k_blinds";
    rs.area.light_insp_bri_pct = 80;
    rs.area.light_insp_local_edit_ms = 2000U;
    LATTER_CHECK(apply_slots_action(0, 12, "kitchen", "entities", 1, 1, blob_k, 2500U, true, rs, &changed));
    LATTER_CHECK(rs.area.light_insp_bri_pct == 80);  // preserved during guard
    LATTER_CHECK(apply_slots_action(0, 13, "kitchen", "entities", 1, 1, blob_k, 4000U, true, rs, &changed));
    LATTER_CHECK(rs.area.light_insp_bri_pct == 50);  // synced after guard

    // Calendar & Lyrics stale chunk must NOT wipe newer in-flight staging
    reset_calendar_window_store();
    const std::string ev1 =
        R"([{"s":"2026-12-01","e":"2026-12-01","sm":600,"em":660,"ad":0,"ci":0,"u":"u1","r":"","t":"New Ev","l":"","d":""}])";
    LATTER_CHECK(!apply_calendar_view_action(5, 20, 0, 2, "2026-12-01", "2026-12-31", ev1));
    LATTER_CHECK(!apply_calendar_view_action(4, 19, 0, 1, "2026-12-01", "2026-12-31", ev1));  // stale ignored
    LATTER_CHECK(apply_calendar_view_action(5, 20, 1, 2, "2026-12-01", "2026-12-31", ev1));   // chunk 1 still commits!
    LATTER_CHECK(calendar_window_store().count == 2);

    auto &lyr = rs.music.lyrics;
    lyr.clear();
    const std::string ltk = build_music_track_key("Song", "Artist");
    LATTER_CHECK(!apply_music_lyrics_action(7, 30, 0, 2, ltk, true, R"([[0,"Line 1"]])", lyr));
    LATTER_CHECK(!apply_music_lyrics_action(6, 29, 0, 1, ltk, true, R"([[0,"Stale"]])", lyr));
    LATTER_CHECK(apply_music_lyrics_action(7, 30, 1, 2, ltk, true, R"([[1000,"Line 2"]])", lyr));
    LATTER_CHECK(lyr.lines.size() == 2U);
  }

  // 3. AreaContextState::boot_synced & HomeHubState::note_local_edit 1500ms guard
  {
    reset_runtime_state();
    reset_all_proto_rev_guards();
    auto &ac = area_ctx_state();
    auto &hub = home_hub_state();
    LATTER_CHECK(parse_proto_area_telemetry_payload(
        build_proto_kv_packet(1U, 1U, {{"area_id", "office"}, {"area_name", "Office"}}), ac));
    LATTER_CHECK(ac.boot_synced);

    LATTER_CHECK(parse_proto_home_hub_catalog_payload(
        build_proto_json_packet(
            1U, 1U,
            R"({"chunk_index":0,"chunk_count":1,"thermostats_meta":[{"id":"climate.office","n":"Office","a":"office","c":0}]})"),
        hub, ac));
    const std::string hh_live_d = R"({"catalog_rev":1,"thermostats_state":[{"s":"heat","t":72,"c":70}]})";
    LATTER_CHECK(parse_proto_home_hub_live_payload(build_proto_json_packet(1U, 1U, hh_live_d), hub, 1000U));
    LATTER_CHECK(hub.thermostat_count() == 1 && hub.thermostats[0].target_temp == 72);

    // Local thermostat edit + stale HA packet within 1500ms -> preserved!
    hub.thermostats[0].target_temp = 75;
    hub.note_local_edit("climate.office", 2000U);
    LATTER_CHECK(parse_proto_home_hub_live_payload(build_proto_json_packet(1U, 2U, hh_live_d), hub, 2500U));
    LATTER_CHECK(hub.thermostats[0].target_temp == 75);
    // After 1500ms -> accepts HA canonical value
    LATTER_CHECK(parse_proto_home_hub_live_payload(build_proto_json_packet(1U, 3U, hh_live_d), hub, 4000U));
    LATTER_CHECK(hub.thermostats[0].target_temp == 72);
  }

  // 4. set_screen_bri:<pct> mirrors QA Brightness
  {
    reset_runtime_state();
    auto &p = persisted_prefs();
    auto &rs = runtime_state();
    auto &ac = area_ctx_state();
    p = PersistedDevicePrefs{};
    p.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::Disabled);
    p.manual_brightness = 50U;
    reset_test_spies();
    spy_runtime().panel_on = true;
    spy_runtime().now_snap = RuntimeTimeSnapshot{true, 2026, 1, 1, 14, 0, 0, 2, 1700000000U};
    execute_device_command("set_screen_bri:75", 1000U);
    LATTER_CHECK(spy_runtime().sync_display_brightness_calls > 0 && p.manual_brightness == 75U);
    LATTER_CHECK(rs.nav.ambient_bri_override_pct == -1);

    // Ambient Light with active lux -> volatile override only (does not corrupt manual_brightness)
    p.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::AmbientLight);
    ac.area_ambient_pct = 40;
    reset_test_spies();
    spy_runtime().panel_on = true;
    spy_runtime().now_snap = RuntimeTimeSnapshot{true, 2026, 1, 1, 14, 0, 0, 2, 1700000000U};
    execute_device_command("set_screen_bri:88", 2000U);
    LATTER_CHECK(spy_runtime().sync_display_brightness_calls > 0 && rs.nav.ambient_bri_override_pct == 88);
    LATTER_CHECK(p.manual_brightness == 75U);
  }

  // 5. Music optimistic holdoffs + revert on expiry + remote volume optimistic step
  {
    reset_runtime_state();
    reset_all_proto_rev_guards();
    auto &rs = runtime_state();
    auto &ms = media_state();
    auto make_media = [](const char *vol, bool is_local, bool muted = false, int caps = 0) {
      std::string d;
      JsonWriter jw(d);
      jw.begin_object();
      jw.kv_str("state", "playing");
      jw.kv_str("title", "Track A");
      jw.kv_str("artist", "Artist A");
      jw.kv_str("active_speaker", "media_player.office");
      jw.kv_bool("is_local", is_local);
      jw.kv_bool("shuffle", false);
      jw.kv_str("volume", vol);
      jw.kv_bool("muted", muted);
      if (caps != 0) jw.kv_int("media_caps", caps);
      jw.end_object();
      return d;
    };
    LATTER_CHECK(parse_proto_media_payload(build_proto_json_packet(1U, 1U, make_media("50", false)), ms, 1000U));
    LATTER_CHECK(!ms.shuffle);

    // Optimistic toggle -> stale HA echo within 2500ms suppressed -> reverts after 2500ms if unconfirmed
    rs.music.note_opt_shuffle(ms, true, 1200U);
    LATTER_CHECK(ms.shuffle);
    LATTER_CHECK(parse_proto_media_payload(build_proto_json_packet(1U, 2U, make_media("50", false)), ms, 2000U));
    LATTER_CHECK(ms.shuffle);
    LATTER_CHECK(rs.music.expire_optimistic_holdoffs(ms, 3800U));
    LATTER_CHECK(!ms.shuffle);

    // Remote music volume step NEVER applies local volume_step_size or fabricates remote_vol_pct;
    // it emits native "up"/"down" (volume_level="") without arming has_local_vol_tap so HA's
    // real amplifier/speaker volume updates remote_vol_pct immediately in lockstep.
    rs.music.active_speaker_entity = "media_player.office";
    rs.music.remote_vol_pct = 50;
    persisted_prefs().volume_step_size = 5U;
    MockRpcOutbox vbox{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&vbox);
    LATTER_CHECK(media_step_volume(+1, 0.5f, 4000U) < 0.0f);
    LATTER_CHECK(rs.music.remote_vol_pct == 50 && !rs.music.has_local_vol_tap);
    LATTER_CHECK(!vbox.published.empty());
    LATTER_CHECK(vbox.published.back().find("\"s\":\"media_volume\"") != std::string::npos);
    LATTER_CHECK(vbox.published.back().find("\"action\":\"up\"") != std::string::npos);
    LATTER_CHECK(vbox.published.back().find("\"volume_level\":\"\"") != std::string::npos);

    // HA echo of 1 native step (50 -> 51) is adopted immediately without 3000ms holdoff suppression
    proto_domain_reducer().reset();
    ms.volume = 0.50f;
    ms.has_volume = true;
    proto_domain_reducer().reduce("active_media", 3900U);
    LATTER_CHECK(parse_proto_media_payload(build_proto_json_packet(1U, 3U, make_media("51", false)), ms, 4200U));
    proto_domain_reducer().reduce("active_media", 4200U);
    LATTER_CHECK(rs.music.remote_vol_pct == 51 && !rs.music.has_local_vol_tap);

    // Step down emits native "down" without overriding remote_vol_pct
    vbox.published.clear();
    LATTER_CHECK(media_step_volume(-1, 0.5f, 5000U) < 0.0f);
    LATTER_CHECK(rs.music.remote_vol_pct == 51 && !rs.music.has_local_vol_tap);
    LATTER_CHECK(vbox.published.back().find("\"action\":\"down\"") != std::string::npos);
    LATTER_CHECK(vbox.published.back().find("\"volume_level\":\"\"") != std::string::npos);

    // Local speaker volume holdoff suppresses stale HA echo within 3000 ms and clears on expiry (FW-08)
    ms.is_local = true;
    rs.music.remote_vol_pct = 50;
    rs.music.has_local_vol_tap = true;
    last_local_vol_tap_ms() = 7000U;
    LATTER_CHECK(parse_proto_media_payload(build_proto_json_packet(1U, 4U, make_media("54", true)), ms, 7300U));
    proto_domain_reducer().reduce("active_media", 7300U);
    LATTER_CHECK(rs.music.remote_vol_pct == 50 && rs.music.has_local_vol_tap);
    LATTER_CHECK(!rs.music.expire_optimistic_holdoffs(ms, 10000U));
    LATTER_CHECK(rs.music.remote_vol_pct == 50 && rs.music.has_local_vol_tap);
    LATTER_CHECK(!rs.music.expire_optimistic_holdoffs(ms, 10001U));
    LATTER_CHECK(!rs.music.has_local_vol_tap);
    ms.is_local = false;

    // Remote page volume holdoff reconciles back to canonical RemoteState on expiry
    remote_state().live_epoch = 1U;
    remote_state().vol_pct = 60;
    remote_state().vol_half_pct = 120;
    remote_state().vol_muted = false;
    set_remote_local_volume(65, 11000U);
    LATTER_CHECK(rs.remote.vol_pct == 65 && rs.remote.vol_half_pct == 130 && rs.remote.has_local_vol_tap);
    LATTER_CHECK(!rs.remote.expire_vol_holdoff(remote_state(), 14000U));
    LATTER_CHECK(rs.remote.vol_pct == 65 && rs.remote.has_local_vol_tap);
    LATTER_CHECK(rs.remote.expire_vol_holdoff(remote_state(), 14001U));
    LATTER_CHECK(rs.remote.vol_pct == 60 && rs.remote.vol_half_pct == 120 && !rs.remote.has_local_vol_tap);

    // Half-step (0.5%) volume parsing & immediate Music Volume popover band redraw
    {
      proto_domain_reducer().reset();
      rs.nav.gui_page = PageId::MUSIC;
      rs.nav.display_power_state = 0;
      rs.nav.quick_actions_open = false;
      rs.music.takeover = MusicTakeover::VOLUME;
      const int hcaps = static_cast<int>(kMediaCapVolumeSet | kMediaCapVolumeMute | kMediaCapVolumeHalfStep);
      LATTER_CHECK(parse_proto_media_payload(
          build_proto_json_packet(1U, 5U, make_media("62.0", false, false, hcaps)), ms, 15000U));
      reset_test_spies();
      proto_domain_reducer().reduce("active_media", 15000U);
      LATTER_CHECK(rs.music.remote_vol_pct == 62 && rs.music.remote_vol_half_pct == 124);

      // Stepping 62.0 -> 61.5 keeps rounded int pct at 62, yet changes remote_vol_half_pct (124 -> 123)
      // and triggers an immediate volume-band redraw without waiting on throttled_disp_update.
      LATTER_CHECK(parse_proto_media_payload(
          build_proto_json_packet(1U, 6U, make_media("61.5", false, false, hcaps)), ms, 15100U));
      reset_test_spies();
      proto_domain_reducer().reduce("active_media", 15100U);
      LATTER_CHECK(rs.music.remote_vol_half_pct == 123);
      LATTER_CHECK(spy_ui_bridge().schedule_music_vol_band_calls > 0 &&
                   spy_runtime().schedule_throttled_disp_update_calls == 0);

      // Mute toggle while volume popover is open schedules immediate full redraw (not throttled)
      LATTER_CHECK(parse_proto_media_payload(
          build_proto_json_packet(1U, 7U, make_media("61.5", false, true, hcaps)), ms, 15200U));
      reset_test_spies();
      proto_domain_reducer().reduce("active_media", 15200U);
      LATTER_CHECK(ms.muted && spy_ui_bridge().schedule_disp_calls > 0 &&
                   spy_runtime().schedule_throttled_disp_update_calls == 0);
      rs.music.takeover = MusicTakeover::NONE;
    }

    // Half-step remote_live vol_pct parsing & reduction
    {
      RemoteState rem_st{};
      LATTER_CHECK(parse_proto_remote_catalog_payload(
          build_proto_json_packet(
              1U, 1U,
              R"({"chunk_index":0,"chunk_count":1,"total_count":1,"slots_meta":[{"i":1,"n":"AVR","id":"media_player.avr","k":"media_player","a":"garage"}]})"),
          rem_st));

      const std::string vcaps =
          std::to_string(kRemVolSet | kRemVolStep | kRemVolHasLevel | kRemVolHalfStep);
      LATTER_CHECK(parse_proto_remote_live_payload(
          build_proto_kv_packet(1U, 1U,
                                {{"catalog_rev", "1"},
                                 {"active_slot", "1"},
                                 {"configured_count", "1"},
                                 {"slot_states", "1"},
                                 {"vol_target_name", "AVR"},
                                 {"vol_pct", "61.5"},
                                 {"vol_muted", "0"},
                                 {"vol_caps", vcaps},
                                 {"remote_caps", "0"},
                                 {"session_active", "1"}}),
          rem_st));
      LATTER_CHECK(rem_st.vol_pct == 62 && rem_st.vol_half_pct == 123);
      LATTER_CHECK((rem_st.vol_caps & kRemVolHalfStep) != 0U);
      LATTER_CHECK(parse_proto_remote_live_payload(
          build_proto_kv_packet(1U, 2U,
                                {{"catalog_rev", "1"},
                                 {"active_slot", "1"},
                                 {"configured_count", "1"},
                                 {"slot_states", "1"},
                                 {"vol_target_name", "AVR"},
                                 {"vol_pct", "61.0"},
                                 {"vol_muted", "0"},
                                 {"vol_caps", vcaps},
                                 {"remote_caps", "0"},
                                 {"session_active", "1"}}),
          rem_st));
      LATTER_CHECK(rem_st.vol_pct == 61 && rem_st.vol_half_pct == 122);
    }

    reset_test_rpc_outbox();
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  }
}

void test_adversarial_mjpeg_and_protocol() {
  using namespace latter_core;
  using namespace std::string_literals;

  // 1. MjpegFrameParser recovers cleanly from truncated boundary frame without EOI
  {
    MjpegFrameParser parser(256U);
    parser.set_boundary("multipart/x-mixed-replace; boundary=frame");
    const std::string truncated_then_valid =
        "--frame\r\nContent-Type: image/jpeg\r\n\r\n"s +
        "\xFF\xD8\xFF\xE0\x00\x04\x11\x22"s +
        "\r\n--frame\r\nContent-Type: image/jpeg\r\n\r\n"s +
        "\xFF\xD8\xFF\xDA\x00\x04\x01\x02\x33\x44\xFF\xD9\r\n"s +
        "--frame--\r\n"s;
    std::vector<std::vector<uint8_t>> got;
    // Feed byte-by-byte to stress boundary state transitions across splits
    for (char ch : truncated_then_valid) {
      const uint8_t b = static_cast<uint8_t>(ch);
      parser.feed(&b, 1U, [&](const uint8_t *p, size_t n) { got.emplace_back(p, p + n); });
    }
    LATTER_CHECK(parser.frames_corrupt() == 1U);
    LATTER_CHECK(parser.frames_parsed() == 1U);
    LATTER_CHECK(got.size() == 1U && got[0].size() == 12U);
    LATTER_CHECK(got[0][0] == 0xFFU && got[0][1] == 0xD8U && got[0][10] == 0xFFU && got[0][11] == 0xD9U);
  }

  // 2. MjpegFrameParser handles truncated frame before closing boundary & Content-Length: 0 / negative
  {
    MjpegFrameParser parser(256U);
    parser.set_boundary("multipart/x-mixed-replace; boundary=latterframe");
    const std::string malformed =
        "--latterframe\r\nContent-Length: 0\r\n\r\n"s +
        "--latterframe\r\nContent-Length: -5\r\n\r\n"s +
        "--latterframe\r\nContent-Type: image/jpeg\r\n\r\n"s +
        "\xFF\xD8\x11\x22\r\n--latterframe--\r\n"s +
        "--latterframe\r\nContent-Length: 6\r\n\r\n"s +
        "\xFF\xD8\xAA\xBB\xFF\xD9\r\n"s;
    std::vector<size_t> sizes;
    parser.feed(reinterpret_cast<const uint8_t *>(malformed.data()), malformed.size(),
                [&](const uint8_t *, size_t n) { sizes.push_back(n); });
    LATTER_CHECK(parser.frames_corrupt() == 3U);
    LATTER_CHECK(sizes.size() == 1U && sizes[0] == 6U);
  }

  // 3. Dynamic 0..6 alarms round-trip & invalid 7-alarm rejection + doorbell reply phrase unescaping
  {
    reset_runtime_state();
    reset_all_proto_rev_guards();
    auto &p = persisted_prefs();
    p = PersistedDevicePrefs{};
    PrefMask chg{};
    uint32_t eff = 0U;

    // Empty "" -> 0 alarms (must not revert to defaults)
    LATTER_CHECK(set_pref_by_key_str(p, PrefKey::ALARMS_SUMMARY, "", chg, eff));
    LATTER_CHECK(p.alarm_count == 0U && format_alarms_summary(p).empty());

    // 6 alarms -> alarm_count == 6
    const std::string six = "06:00|1|0;07:15|0|1;08:30|1|2;09:45|0|3;10:00|1|0;22:15|1|1";
    LATTER_CHECK(set_pref_by_key_str(p, PrefKey::ALARMS_SUMMARY, six, chg, eff));
    LATTER_CHECK(p.alarm_count == 6U && format_alarms_summary(p) == six);

    // 7 alarms rejected without clobbering existing 6 alarms
    const std::string seven = six + ";23:00|1|0";
    LATTER_CHECK(!set_pref_by_key_str(p, PrefKey::ALARMS_SUMMARY, seven, chg, eff));
    LATTER_CHECK(p.alarm_count == 6U && format_alarms_summary(p) == six);

    // Doorbell reply phrases preserve special chars via cameras_catalog.doorbell_reply_phrases JSON array
    LATTER_CHECK(parse_proto_cameras_catalog_payload(build_proto_json_packet(
        88U, 1U,
        R"({"chunk_index":0,"chunk_count":1,"doorbell_reply_phrases":["One moment; please!","Drop | leave \\ side"]})")));
    LATTER_CHECK(cameras_state().reply_phrases.size() == 2U);
    LATTER_CHECK(cameras_state().reply_phrases[0] == "One moment; please!");
    LATTER_CHECK(cameras_state().reply_phrases[1] == "Drop | leave \\ side");
  }
}

void test_wave5_comm_layer_hardening() {
  using namespace latter_core;

  // [A-1] Cross-reload area_telemetry epoch change resets ephemeral push_seq & alert_id guards
  {
    reset_runtime_state();
    reset_all_proto_rev_guards();
    auto &rs = runtime_state();
    const std::string ac_d = R"({"area_id":"office","area_name":"Office"})";
    LATTER_CHECK(parse_proto_area_telemetry_payload(build_proto_json_packet(100U, 1U, ac_d)));
    rs.slot_last_push_seq[0] = 42;
    rs.music.lyrics.last_applied_push_seq = 17;
    calendar_window_store().last_applied_push_seq = 9;
    rs.alert.last_seen_alert_id = 55;

    // New non-zero epoch (HA reload while TCP stays up) resets ephemeral action guards
    LATTER_CHECK(parse_proto_area_telemetry_payload(build_proto_json_packet(200U, 1U, ac_d)));
    LATTER_CHECK(rs.slot_last_push_seq[0] == 0);
    LATTER_CHECK(rs.music.lyrics.last_applied_push_seq == 0);
    LATTER_CHECK(calendar_window_store().last_applied_push_seq == 0);
    LATTER_CHECK(rs.alert.last_seen_alert_id == -1);
  }

  // [A-2] build_music_track_key applies 96 B / 64 B UTF-8 pre-JSON truncation
  {
    const std::string long_title(120, 'A');
    const std::string long_artist(90, 'B');
    const std::string key = build_music_track_key(long_title, long_artist);
    LATTER_CHECK(key == ("[\"" + std::string(96, 'A') + "\",\"" + std::string(64, 'B') + "\"]"));
    const std::string quoted_title = std::string(95, 'X') + "\"";
    const std::string key2 = build_music_track_key(quoted_title, "Y");
    LATTER_CHECK(key2 == ("[\"" + std::string(95, 'X') + "\\\"\",\"Y\"]"));
  }

  // [A-3] CalendarWindowEvent preserves 96+ byte UID & recurrence_id + ignores unknown forward-compat keys
  {
    const std::string long_uid(96, 'u');
    const std::string long_rec(48, 'r');
    std::string rec;
    {
      JsonWriter jw(rec);
      jw.begin_object();
      jw.kv_str("s", "2026-12-20");
      jw.kv_str("e", "2026-12-20");
      jw.kv_int("sm", 540);
      jw.kv_int("em", 600);
      jw.kv_int("ad", 0);
      jw.kv_int("ci", 1);
      jw.kv_str("u", long_uid);
      jw.kv_str("r", long_rec);
      jw.kv_str("t", "Title");
      jw.kv_str("l", "Loc");
      jw.kv_str("d", "Desc");
      jw.kv_str("v010_future_col", "ignored");
      jw.end_object();
    }
    CalendarWindowEvent ev{};
    LATTER_CHECK(parse_calendar_window_event_record(rec, ev));
    LATTER_CHECK(std::string(ev.uid) == long_uid);
    LATTER_CHECK(std::string(ev.recurrence_id) == long_rec);
  }

  // [A-4] Forward-compat unknown keys tolerated on shortcut, camera, calendar sources, and alarms parsers
  {
    ShortcutItem si{};
    const std::string sc_rec =
        R"({"k":"entity","t":"light.a","a":"toggle","l":"Lamp","i":"mdi:lightbulb","cf":0,"s":1,"bs":"glass","ac":"default","p":0,"c":0,"r":0,"cs":1,"rs":1,"v":"75%","v010_extra":{"x":1}})";
    LATTER_CHECK(parse_shortcut_record(sc_rec, si));
    LATTER_CHECK(si.target == "light.a" && si.value_text == "75%");

    std::vector<CameraRecord> cams;
    const std::string cam_rec =
        R"([{"id":"camera.front","n":"Front","a":"foyer","c":15,"u":"lock.front","v010_extra":true}])";
    LATTER_CHECK(parse_cameras_records(cam_rec, cams) == 1);
    cameras_state().records = cams;
    LATTER_CHECK(count_configured_cameras() == 1);

    CalendarSourceMeta srcs[2]{};
    const std::string cal_src = R"([{"id":"calendar.work","l":"Work","ci":1,"cc":1,"cd":1,"v010_extra":42}])";
    LATTER_CHECK(parse_calendar_sources_meta(cal_src, srcs, 2) == 1);
    LATTER_CHECK(collect_writable_calendar_sources(cal_src, srcs, nullptr, 2) == 1);

    PersistedAlarmPref alarms[kMaxAlarms]{};
    uint8_t acnt = 0U;
    LATTER_CHECK(parse_alarms_summary("07:30|1|1|v010_extra", alarms, acnt));
    LATTER_CHECK(acnt == 1U && alarms[0].hour == 7U && alarms[0].minute == 30U);

    // apply_music_lyrics_action rejects chunk_count <= 0
    MusicLyricsState lyr{};
    LATTER_CHECK(!apply_music_lyrics_action(1, 1, 0, 0, R"(["A","B"])", false, R"([[0,"hi"]])", lyr));
  }

  // [A-6] Cumulative dirty_mask sent on back-to-back local pref edits (JSON object)
  {
    reset_runtime_state();
    MockRpcOutbox box{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&box);
    link_state().ha_connected = true;
    auto &p = persisted_prefs();
    p = PersistedDevicePrefs{};
    uint32_t eff = 0U;
    LATTER_CHECK(record_local_pref_edit(PrefKey::NIGHT_BRIGHTNESS, "25", 1000U, eff));
    box.published.clear();
    LATTER_CHECK(record_local_pref_edit(PrefKey::DAY_BRIGHTNESS, "88", 1100U, eff));
    LATTER_CHECK(box.published.size() == 1U);
    LATTER_CHECK(box.published[0].find("\\\"night_brightness\\\":\\\"25\\\"") != std::string::npos);
    LATTER_CHECK(box.published[0].find("\\\"day_brightness\\\":\\\"88\\\"") != std::string::npos);
  }

  // [A-8], [A-9], [A-12], [B-2], [B-3] Reconnect retention, ping rescue, PIN scrub/relock, early settle release
  {
    reset_runtime_state();
    reset_all_proto_rev_guards();
    device_prefs_state().epoch = 500U;
    device_prefs_state().rev = 3U;
    area_ctx_state().telemetry_epoch = 500U;
    shortcuts_state().epoch = 500U;
    (void)derive_test_pin_session_key(0x11U, "1001");
    runtime_state().nav.settings_pin_unlocked = true;

    // [A-12] Key derivation with a new boot_id rotates key_id cleanly; disconnect clears key
    const std::string prev_kid = latter_rpc::detail::pin_session_state().key_id;
    const std::string next_kid = derive_test_pin_session_key(0x11U, "1002");
    LATTER_CHECK(next_kid != prev_kid);

    // [A-13] wrap_pin_code rejects '|' and control characters in entity_id/action
    LATTER_CHECK(latter_rpc::wrap_pin_code("lock.a|b", "unlock", "1234").empty());
    LATTER_CHECK(latter_rpc::wrap_pin_code("lock.a", "un\nlock", "1234").empty());
    LATTER_CHECK(build_camera_single_stream_url("http://ha/api/latter/camera_stream/d?sig=1", "camera.a&x=1", 320, 240, 5, false).empty());

    // [B-2] Same-boot connect retains (epoch, rev) and pre-seeds synced_domains_mask
    apply_api_ha_connected_state(2000U);
    LATTER_CHECK(device_prefs_state().epoch == 500U && device_prefs_state().rev == 3U);
    LATTER_CHECK((hello_sync_state().synced_domains_mask & kBootSyncRequiredMask) == kBootSyncRequiredMask);

    // [A-8] Ping rescues hello before prefs hydrate even within 1500 ms of last_sent_ms
    reset_hello_sync_on_connect();
    mark_hello_sent(3000U, PrefMask{}, 0U);
    LATTER_CHECK(should_trigger_hello_on_ping(3200U, PrefMask{}, 0U));
    LATTER_CHECK(!should_trigger_hello_on_ping(3400U, PrefMask{}, 0U));  // 500 ms ping burst guard

    // [B-3] ha_link_settling_active releases 3000 ms after post_hello_settled
    LATTER_CHECK(ha_link_settling_active(true, false, true, 1000U, 2000U, 0U, 4000U, true, 2200U));
    LATTER_CHECK(!ha_link_settling_active(true, false, true, 1000U, 2000U, 0U, 5300U, true, 2200U));
    LATTER_CHECK(ha_link_settling_active(true, false, true, 1000U, 2000U, 0U, 5300U, false, 0U));

    // [A-12] Disconnect clears PIN session key when ha_clients == 0
    link_report().ha_clients = 1U;
    apply_api_ha_disconnected_state(true, 6000U);
    LATTER_CHECK(!link_state().ha_connected);
    LATTER_CHECK(!latter_rpc::has_pin_session_key());
  }

  // Active Remote session: display_state remote_active sync & causal session_active guard
  {
    reset_runtime_state();
    reset_all_proto_rev_guards();
    MockRpcOutbox box{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&box);
    link_state().ha_connected = true;

    auto &rs = runtime_state();
    rs.nav.gui_page = PageId::HOME;
    rs.nav.display_power_state = 0;

    // 1. display_state publishes remote_active=0 on Home and re-publishes remote_active=1 on PageId::REMOTE
    LATTER_CHECK(publish_display_state_if_changed(true, 12));
    LATTER_CHECK(box.published.size() == 1U);
    LATTER_CHECK(box.published.back().find("\"remote_active\":\"0\"") != std::string::npos);
    LATTER_CHECK(!publish_display_state_if_changed(true, 12));  // deduped

    rs.nav.gui_page = PageId::REMOTE;
    LATTER_CHECK(publish_display_state_if_changed(true, 12));
    LATTER_CHECK(box.published.size() == 2U);
    LATTER_CHECK(box.published.back().find("\"remote_active\":\"1\"") != std::string::npos);

    // Also publishes remote_active change even while screen is off (power_state == 2)
    rs.nav.display_power_state = 2;
    LATTER_CHECK(publish_display_state_if_changed(true, 12));
    LATTER_CHECK(box.published.back().find("\"power_state\":\"2\"") != std::string::npos);
    LATTER_CHECK(box.published.back().find("\"remote_active\":\"1\"") != std::string::npos);
    LATTER_CHECK(!publish_display_state_if_changed(true, 12));  // deduped while screen off

    rs.nav.gui_page = PageId::HOME;
    LATTER_CHECK(publish_display_state_if_changed(true, 12));
    LATTER_CHECK(box.published.back().find("\"power_state\":\"2\"") != std::string::npos);
    LATTER_CHECK(box.published.back().find("\"remote_active\":\"0\"") != std::string::npos);

    // 2. Causal session_active guard on PageId::REMOTE
    rs.nav.display_power_state = 0;
    rs.nav.gui_page = PageId::REMOTE;
    LATTER_CHECK(publish_display_state_if_changed(true, 12));
    LATTER_CHECK(parse_proto_remote_catalog_payload(build_proto_json_packet(
        10, 1,
        R"({"chunk_index":0,"chunk_count":1,"total_count":2,"slots_meta":[)"
        R"({"i":1,"n":"Shield TV","id":"remote.shield_tv","k":"remote","a":"living_room"},)"
        R"({"i":2,"n":"LG TV","id":"media_player.lg_tv","k":"media_player","a":"living_room"}]})")));
    LATTER_CHECK(parse_proto_remote_live_payload(build_proto_kv_packet(
        10, 1,
        {{"catalog_rev", "1"},
         {"active_slot", "2"},
         {"configured_count", "2"},
         {"slot_states", "11"},
         {"session_active", "1"}})));
    reset_test_spies();
    proto_domain_reducer().reduce("remote_live", 5000U);
    LATTER_CHECK(spy_ui_bridge().navigate_home_calls == 0);
    LATTER_CHECK(has_any_configured_remote());
    LATTER_CHECK(rs.remote.active_slot == 1);

    // Pre-pin un-acked empty remote_catalog + remote_live (session_active=0) must NOT evict PageId::REMOTE
    LATTER_CHECK(parse_proto_remote_catalog_payload(build_proto_json_packet(
        10, 2, R"({"chunk_index":0,"chunk_count":1,"total_count":0,"slots_meta":[]})")));
    LATTER_CHECK(parse_proto_remote_live_payload(build_proto_kv_packet(
        10, 2,
        {{"catalog_rev", "2"},
         {"active_slot", "1"},
         {"configured_count", "0"},
         {"slot_states", ""},
         {"session_active", "0"}})));
    reset_test_spies();
    proto_domain_reducer().reduce("remote_live", 6000U);
    LATTER_CHECK(spy_ui_bridge().navigate_home_calls == 0);
    LATTER_CHECK(has_any_configured_remote());
    LATTER_CHECK(rs.remote.active_slot == 1);

    // Leaving PageId::REMOTE via TouchGestureEngine::navigate_home reconciles held empty slots
    // and invokes latter_runtime().publish_display_state()
    auto &eng = latter_ui::touch_engine();
    reset_test_spies();
    spy_runtime().on_publish_display_state = []() {
      (void)publish_display_state_if_changed(true, 12);
    };
    eng.navigate_home(7000U);
    LATTER_CHECK(rs.nav.gui_page == PageId::HOME);
    LATTER_CHECK(!has_any_configured_remote());
    LATTER_CHECK(spy_runtime().publish_display_state_calls == 1);

    // Re-populate and enter PageId::REMOTE via navigate_route; Studio deletion (session_active=1 + empty) exits to Home
    LATTER_CHECK(parse_proto_remote_catalog_payload(build_proto_json_packet(
        10, 3,
        R"({"chunk_index":0,"chunk_count":1,"total_count":1,"slots_meta":[{"i":1,"n":"Shield TV","id":"remote.shield_tv","k":"remote","a":"living_room"}]})")));
    LATTER_CHECK(parse_proto_remote_live_payload(build_proto_kv_packet(
        10, 3,
        {{"catalog_rev", "3"},
         {"active_slot", "1"},
         {"configured_count", "1"},
         {"slot_states", "1"},
         {"session_active", "0"}})));
    proto_domain_reducer().reduce("remote_catalog", 6000U);
    LATTER_CHECK(has_any_configured_remote());

    spy_runtime().publish_display_state_calls = 0;
    LATTER_CHECK(eng.navigate_route("app:remote", 8000U));
    LATTER_CHECK(rs.nav.gui_page == PageId::REMOTE);
    LATTER_CHECK(spy_runtime().publish_display_state_calls == 1);

    LATTER_CHECK(parse_proto_remote_catalog_payload(build_proto_json_packet(
        10, 4, R"({"chunk_index":0,"chunk_count":1,"total_count":0,"slots_meta":[]})")));
    LATTER_CHECK(parse_proto_remote_live_payload(build_proto_kv_packet(
        10, 4,
        {{"catalog_rev", "4"},
         {"active_slot", "1"},
         {"configured_count", "0"},
         {"slot_states", ""},
         {"session_active", "1"}})));
    reset_test_spies();
    proto_domain_reducer().reduce("remote_live", 9000U);
    LATTER_CHECK(spy_ui_bridge().navigate_home_calls == 1);
    LATTER_CHECK(!has_any_configured_remote());

    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  }
}

void test_domain_split_and_dynamic_caps() {
  using namespace latter_core;

  reset_runtime_state();
  reset_all_proto_rev_guards();
  proto_domain_reducer().reset();

  // 1. Chunked remote_catalog (64 max across 4 chunks of 16) + remote_live slot_states bitstring
  {
    for (int ch = 0; ch < 4; ++ch) {
      std::string rc_d;
      {
        JsonWriter jw(rc_d);
        jw.begin_object();
        jw.kv_int("chunk_index", ch);
        jw.kv_int("chunk_count", 4);
        jw.kv_int("total_count", 64);
        jw.key("slots_meta");
        jw.begin_array();
        for (int j = 0; j < 16; ++j) {
          const int idx = ch * 16 + j + 1;
          jw.begin_object();
          jw.kv_int("i", idx);
          jw.kv_str("n", "TV " + std::to_string(idx));
          jw.kv_str("id", "media_player.tv_" + std::to_string(idx));
          jw.kv_str("k", "media_player");
          jw.kv_str("a", "living");
          jw.end_object();
        }
        jw.end_array();
        jw.end_object();
      }
      const bool committed = parse_proto_remote_catalog_payload(build_proto_json_packet(50, 1, rc_d));
      LATTER_CHECK(committed == (ch == 3));
    }
    const std::string states64(64U, '1');
    LATTER_CHECK(parse_proto_remote_live_payload(build_proto_kv_packet(
        50, 1,
        {{"catalog_rev", "1"},
         {"active_slot", "1"},
         {"configured_count", "64"},
         {"slot_states", states64}})));
    remote_slots() = remote_state().catalog_slots;
    LATTER_CHECK(remote_slot_count() == MAX_REMOTE_SLOTS);
    LATTER_CHECK(MAX_REMOTE_SLOTS == 64);
    const auto *last_slot = remote_slot_at(63);
    LATTER_CHECK(last_slot != nullptr && last_slot->entity_id == "media_player.tv_64" &&
                 last_slot->name == "TV 64" && last_slot->is_on);
    std::vector<int> cfg_slots;
    LATTER_CHECK(collect_configured_remote_slots(cfg_slots) == 64);
    std::vector<int> other_slots;
    LATTER_CHECK(collect_other_remote_slots(0, other_slots) == 63);
  }

  // 2. Chunked cameras_catalog (64 max across 6 chunks of 12) + 32 doorbell replies + intercom_call
  {
    const uint32_t trunc_before = proto_truncated_records();
    for (int ch = 0; ch < 6; ++ch) {
      std::string cam_d;
      {
        JsonWriter jw(cam_d);
        jw.begin_object();
        jw.kv_int("chunk_index", ch);
        jw.kv_int("chunk_count", 6);
        if (ch == 0) {
          jw.kv_str("camera_stream_url", "http://ha.local/stream");
          jw.key("doorbell_reply_phrases");
          jw.begin_array();
          for (int i = 1; i <= 36; ++i) jw.val_str("Reply " + std::to_string(i));
          jw.end_array();
        }
        jw.key("cameras_summary");
        jw.begin_array();
        const int start = ch * 12 + 1;
        const int end = std::min(64, start + 11);
        for (int i = start; i <= end; ++i) {
          jw.begin_object();
          jw.kv_str("id", "camera.c" + std::to_string(i));
          jw.kv_str("n", "Cam " + std::to_string(i));
          jw.kv_str("a", "yard");
          jw.kv_int("c", 9);
          jw.end_object();
        }
        jw.end_array();
        jw.end_object();
      }
      const bool committed = parse_proto_cameras_catalog_payload(build_proto_json_packet(50, 1, cam_d));
      LATTER_CHECK(committed == (ch == 5));
    }
    LATTER_CHECK(static_cast<int>(cameras_state().records.size()) == MAX_CAMERA_SLOTS);
    LATTER_CHECK(cameras_state().records.back().entity_id == "camera.c64");
    LATTER_CHECK(count_configured_cameras(cameras_state()) == 64);
    LATTER_CHECK(cameras_state().reply_phrases.size() == 32U);
    LATTER_CHECK(cameras_state().reply_phrases.back() == "Reply 32");
    LATTER_CHECK(proto_truncated_records() > trunc_before);  // 4 extra reply phrases recorded as truncated

    LATTER_CHECK(parse_proto_intercom_call_payload(
        build_proto_kv_packet(50, 1, {{"call_id", "ic_01"},
                                      {"state", "active"},
                                      {"kind", "doorbell"},
                                      {"duplex", "full"},
                                      {"peer_name", "Front Door"},
                                      {"ws_url", "ws://10.0.20.10:8123/api/latter/intercom/ws/desk?sig=1"}}),
        1000U));
    LATTER_CHECK(intercom_call_state().is_active() && intercom_call_state().is_doorbell() &&
                 intercom_call_state().is_full_duplex());
  }

  // 3. Chunked home_hub_catalog (8 alarms, 32 thermostats, 32 locks + 16 garages, 16 vacuums, 32 phrases)
  //    + home_hub_live catalog_rev alignment + area_telemetry area_climates_summary (16 climates)
  {
    auto append_meta_range = [](JsonWriter &jw, const char *key, int s, int e,
                                const char *id_pfx, const char *n_pfx, int caps) {
      jw.key(key);
      jw.begin_array();
      for (int i = s; i <= e; ++i) {
        jw.begin_object();
        jw.kv_str("id", std::string(id_pfx) + std::to_string(i));
        jw.kv_str("n", std::string(n_pfx) + std::to_string(i));
        jw.kv_str("a", "a1");
        if (caps >= 0) jw.kv_int("c", caps);
        jw.end_object();
      }
      jw.end_array();
    };
    // Push 2-chunk home_hub_catalog
    std::string c0_d;
    {
      JsonWriter jw(c0_d);
      jw.begin_object();
      jw.kv_int("chunk_index", 0);
      jw.kv_int("chunk_count", 2);
      append_meta_range(jw, "alarms_meta", 1, 8, "alarm_control_panel.p", "Zone ", 63);
      append_meta_range(jw, "thermostats_meta", 1, 16, "climate.z", "Zone ", 127);
      append_meta_range(jw, "locks_meta", 1, 16, "lock.l", "Lock ", -1);
      append_meta_range(jw, "garages_meta", 1, 8, "cover.g", "Garage ", -1);
      append_meta_range(jw, "vacuums_meta", 1, 8, "vacuum.v", "Vac ", 15);
      jw.key("broadcast_phrases");
      jw.begin_array();
      for (int i = 1; i <= 32; ++i) jw.val_str("Broadcast " + std::to_string(i));
      jw.end_array();
      jw.end_object();
    }
    LATTER_CHECK(!parse_proto_home_hub_catalog_payload(build_proto_json_packet(50, 1, c0_d)));

    std::string c1_d;
    {
      JsonWriter jw(c1_d);
      jw.begin_object();
      jw.kv_int("chunk_index", 1);
      jw.kv_int("chunk_count", 2);
      append_meta_range(jw, "thermostats_meta", 17, 32, "climate.z", "Zone ", 127);
      append_meta_range(jw, "locks_meta", 17, 32, "lock.l", "Lock ", -1);
      append_meta_range(jw, "garages_meta", 9, 16, "cover.g", "Garage ", -1);
      append_meta_range(jw, "vacuums_meta", 9, 16, "vacuum.v", "Vac ", 15);
      jw.end_object();
    }
    LATTER_CHECK(parse_proto_home_hub_catalog_payload(build_proto_json_packet(50, 1, c1_d)));
    const auto &hub = home_hub_state();
    LATTER_CHECK(hub.alarm_count() == 8);
    LATTER_CHECK(hub.thermostat_count() == 32);
    LATTER_CHECK(hub.entry_count() == 48);
    LATTER_CHECK(hub.vacuum_count() == 16);
    LATTER_CHECK(hub.broadcast_phrase_count() == 32);

    // Mismatched catalog_rev in home_hub_live is rejected cleanly
    LATTER_CHECK(!parse_proto_home_hub_live_payload(
        build_proto_json_packet(50, 1, R"({"catalog_rev":99,"alarms_state":["armed_home"]})")));

    // Matching catalog_rev updates live states across all 8 alarms & entities
    std::string hl_d;
    {
      JsonWriter jw(hl_d);
      jw.begin_object();
      jw.kv_int("catalog_rev", 1);
      jw.key("alarms_state");
      jw.begin_array();
      for (int i = 1; i <= 8; ++i) jw.val_str(i == 2 ? "armed_away" : "disarmed");
      jw.end_array();
      jw.key("thermostats_state");
      jw.begin_array();
      for (int i = 1; i <= 32; ++i) {
        jw.begin_object();
        jw.kv_str("s", "heat");
        jw.kv_int("t", 70);
        jw.kv_int("c", 69);
        jw.end_object();
      }
      jw.end_array();
      jw.key("locks_state");
      jw.begin_array();
      for (int i = 1; i <= 32; ++i) jw.val_str("locked");
      jw.end_array();
      jw.key("garages_state");
      jw.begin_array();
      for (int i = 1; i <= 16; ++i) jw.val_str("closed");
      jw.end_array();
      jw.key("vacuums_state");
      jw.begin_array();
      for (int i = 1; i <= 16; ++i) jw.val_str("docked");
      jw.end_array();
      jw.end_object();
    }
    LATTER_CHECK(parse_proto_home_hub_live_payload(build_proto_json_packet(50, 1, hl_d)));
    LATTER_CHECK(hub.alarms[0].state == "disarmed" && hub.alarms[1].state == "armed_away");
    LATTER_CHECK(hub.thermostats[31].target_temp == 70);

    // Per-panel emit_alarm_action binds target entity_id & PIN HMAC to selected panel
    MockRpcOutbox al_box{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&al_box);
    const std::string al_kid = derive_test_pin_session_key(0x99U, "5005");
    emit_alarm_action("disarm", "1234", "alarm_control_panel.p2");
    LATTER_CHECK(al_box.published.size() == 1U);
    LATTER_CHECK(al_box.published[0].find("\"entity_id\":\"alarm_control_panel.p2\"") != std::string::npos);
    LATTER_CHECK(al_box.published[0].find("\"code\":\"v1:" + al_kid + ":") != std::string::npos);
    latter_rpc::clear_pin_session_key();
    reset_test_rpc_outbox();

    std::string ac_d;
    {
      JsonWriter jw(ac_d);
      jw.begin_object();
      jw.kv_str("area_id", "a1");
      jw.kv_str("area_name", "Area 1");
      jw.key("area_climates_summary");
      jw.begin_array();
      for (int i = 1; i <= 20; ++i) {
        jw.begin_object();
        jw.kv_str("id", "climate.ac" + std::to_string(i));
        jw.kv_str("n", "Mini " + std::to_string(i));
        jw.kv_str("s", "cool");
        jw.kv_int("t", 71);
        jw.kv_int("c", 72);
        jw.kv_int("caps", 127);
        jw.end_object();
      }
      jw.end_array();
      jw.end_object();
    }
    LATTER_CHECK(parse_proto_area_telemetry_payload(build_proto_json_packet(50, 1, ac_d)));
    LATTER_CHECK(home_hub_state().area_climate_count() == 16);
  }

  // 4. Independent domain reduction: area_telemetry tick does not trigger HOME_HUB/CAMERAS redraw
  {
    auto &rs = runtime_state();
    rs.nav.display_power_state = 0;
    rs.nav.gui_page = PageId::HOME_HUB;
    reset_test_spies();
    proto_domain_reducer().reduce("area_telemetry", 10000U);
    proto_domain_reducer().reduce("home_hub_live", 10000U);
    proto_domain_reducer().reduce("cameras_catalog", 10000U);

    area_ctx_state().area_temp = 75.0f;
    area_ctx_state().telemetry_rev += 1U;
    reset_test_spies();
    proto_domain_reducer().reduce("area_telemetry", 10000U);
    LATTER_CHECK(spy_ui_bridge().schedule_disp_calls == 0 && spy_runtime().sync_camera_stream_calls == 0);

    home_hub_state().alarms[0].state = "armed_home";
    home_hub_state().live_rev += 1U;
    reset_test_spies();
    proto_domain_reducer().reduce("home_hub_live", 10000U);
    LATTER_CHECK(spy_ui_bridge().schedule_disp_calls > 0 && spy_runtime().sync_camera_stream_calls == 0);

    rs.nav.gui_page = PageId::CAMERAS;
    cameras_state().records = {CameraRecord{"camera.c1", "Cam 1", "yard", 9U, ""}};
    cameras_state().catalog_rev += 1U;
    reset_test_spies();
    proto_domain_reducer().reduce("cameras_catalog", 10000U);
    LATTER_CHECK(spy_ui_bridge().schedule_disp_calls > 0 && spy_runtime().sync_camera_stream_calls > 0);
  }

  // 5. Incremental device_prefs_patch + 256-bit PrefMask + 8-slot AlertBannerState queue
  {
    reset_runtime_state();
    reset_all_proto_rev_guards();
    auto &p = persisted_prefs();
    auto &dp = device_prefs_state();
    p = PersistedDevicePrefs{};
    dp = DevicePrefsState{};
    dp.loaded = true;

    // 256-bit PrefMask covers bits across all 4 words
    const PrefMask m_w0(1ULL, 0ULL, 0ULL, 0ULL);
    const PrefMask m_w1(0ULL, 2ULL, 0ULL, 0ULL);
    const PrefMask m_w2(0ULL, 0ULL, 4ULL, 0ULL);
    const PrefMask m_w3(0ULL, 0ULL, 0ULL, 1ULL << 63);
    PrefMask m256 = m_w0 | m_w1 | m_w2 | m_w3;
    LATTER_CHECK((m256 & m_w0).any() && (m256 & m_w1).any() && (m256 & m_w2).any() && (m256 & m_w3).any());
    LATTER_CHECK((m256 & PrefMask(0ULL, 1ULL, 0ULL, 0ULL)).empty());
    m256 &= ~m_w2;
    LATTER_CHECK((m256 & m_w2).empty() && m256.any());

    // device_prefs_patch rejected before baseline full device_prefs epoch is established
    uint32_t eff_mask = 0U;
    LATTER_CHECK(!parse_proto_device_prefs_patch_payload(
        build_proto_json_packet(10U, 2U, R"({"prefs_seq":5,"changes":{"do_not_disturb":1}})"),
        eff_mask, 1000U));

    // Establish epoch=10, rev=1 via full device_prefs snapshot
    LATTER_CHECK(parse_proto_device_prefs_payload(
        build_proto_kv_packet(10U, 1U, {{"prefs_seq", "1"}, {"do_not_disturb", "0"}, {"day_brightness", "70"}}),
        eff_mask, 1000U));
    LATTER_CHECK(!p.do_not_disturb && p.day_brightness == 70U);

    // Incremental patch advances shared rev (1 -> 2), applies 2 changed keys + weather_sim_condition
    const std::string patch_d =
        R"json({"prefs_seq":2,"changes":{"do_not_disturb":1,"day_brightness":85,"weather_sim_condition":"Rainy (Day)"}})json";
    LATTER_CHECK(parse_proto_device_prefs_patch_payload(build_proto_json_packet(10U, 2U, patch_d), eff_mask, 1200U));
    LATTER_CHECK(dp.rev == 2U && p.prefs_seq == 2U);
    LATTER_CHECK(p.do_not_disturb && p.day_brightness == 85U);
    LATTER_CHECK(std::string_view(pref_weather_sim_cstr()) == "Rainy (Day)");

    // Stale patch (rev <= 2) or wrong epoch (epoch != 10) rejected cleanly
    LATTER_CHECK(!parse_proto_device_prefs_patch_payload(build_proto_json_packet(10U, 2U, patch_d), eff_mask, 1300U));
    LATTER_CHECK(!parse_proto_device_prefs_patch_payload(build_proto_json_packet(11U, 3U, patch_d), eff_mask, 1300U));

    // 8-slot AlertBannerState queue: dedupe, critical preemption, overflow telemetry, dismiss advance
    auto &rs = runtime_state();
    bool act = false;
    LATTER_CHECK(trigger_alert_banner("Info 1", "First", "normal", 10, "", 101, 1000U, false, rs.alert, "", false, &act));
    LATTER_CHECK(act && rs.alert.active && rs.alert.title == "Info 1" && rs.alert.total_count() == 1);
    // Second normal alert queues behind active Info 1
    LATTER_CHECK(trigger_alert_banner("Info 2", "Second", "normal", 10, "", 102, 1100U, false, rs.alert, "", false, &act));
    LATTER_CHECK(!act && rs.alert.title == "Info 1" && rs.alert.total_count() == 2);
    // Dedupe same alert_id=102 updates in place without growing queue
    LATTER_CHECK(trigger_alert_banner("Info 2 Updated", "Second+", "normal", 10, "", 102, 1150U, false, rs.alert, "", false, &act));
    LATTER_CHECK(rs.alert.total_count() == 2 && rs.alert.queue[0].title == "Info 2 Updated");
    // Critical alert preempts active normal alert (demoting Info 1 to front of queue)
    LATTER_CHECK(trigger_alert_banner("Smoke", "Kitchen", "critical", 30, "", 103, 1200U, false, rs.alert, "", true, &act));
    LATTER_CHECK(act && rs.alert.title == "Smoke" && rs.alert.total_count() == 3);
    LATTER_CHECK(rs.alert.queue[0].title == "Info 1" && rs.alert.queue[1].title == "Info 2 Updated");
    // Dismiss advances Smoke -> Info 1 -> Info 2 Updated -> closed
    dismiss_active_alert_banner(1300U);
    LATTER_CHECK(rs.alert.active && rs.alert.title == "Info 1" && rs.alert.total_count() == 2);
    dismiss_active_alert_banner(1400U);
    LATTER_CHECK(rs.alert.active && rs.alert.title == "Info 2 Updated" && rs.alert.total_count() == 1);
    dismiss_active_alert_banner(1500U);
    LATTER_CHECK(!rs.alert.active && rs.alert.total_count() == 0);

    // FrameHitTable::dropped_max tracks high-water overflow across frames
    latter_ui::FrameHitTable ht{};
    ht.clear();
    for (int i = 0; i < latter_ui::FrameHitTable::kMaxRegions + 3; ++i) {
      ht.add_rect(i, 0, 2, 2, static_cast<uint16_t>(100 + i), latter_ui::kHitTap, 0);
    }
    LATTER_CHECK(ht.dropped_count == 3U && ht.dropped_max == 3U);
    ht.clear();
    LATTER_CHECK(ht.dropped_count == 0U && ht.dropped_max == 3U);
  }

  reset_runtime_state();
  reset_all_proto_rev_guards();
  proto_domain_reducer().reset();
}

}  // namespace

void run_protocol_rpc_tests() {
  test_protocol_v1_and_rpc();
  test_proto_domain_reducer_and_timer_alarm();
  test_phase4_security_dnd_hit_targets_and_iso_tz();
  test_sram_psram_budget_and_http_stall_guards();
  test_proto_wire_escaping_and_base_fold();
  test_area_light_color_slots_and_rpc();
  test_protocol_and_optimistic_sync();
  test_adversarial_mjpeg_and_protocol();
  test_wave5_comm_layer_hardening();
  test_domain_split_and_dynamic_caps();
}

}  // namespace latter_test
