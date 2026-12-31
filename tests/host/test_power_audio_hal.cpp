#include "test_harness.h"
#include "../../include/esphome_bridge.h"
#include "../../include/hal_imu_qmi8658.h"

namespace latter_test {

namespace {

struct MockBleCtrl {
  bool active{false};
  bool paused{false};
  bool transport_up{false};
  bool failed{false};
  int enables{0};
  int pauses{0};
  int disables{0};
  bool is_active() const { return active; }
  bool is_paused() const { return paused; }
  bool is_transport_up() const { return transport_up; }
  bool is_failed() const { return failed; }
  void enable() {
    active = true;
    paused = false;
    transport_up = true;
    ++enables;
  }
  void pause() {
    active = false;
    paused = true;
    ++pauses;
  }
  void disable() {
    active = false;
    paused = false;
    transport_up = false;
    ++disables;
  }
};

struct MockWifiCtrl {};

struct MockAnimPoller {
  int starts{0};
  int stops{0};
  void start_poller() { ++starts; }
  void stop_poller() { ++stops; }
};

void test_battery_model_and_power_policy() {
  LATTER_CHECK(latter_core::path_mohm_for_capacity(0) == 30);
  LATTER_CHECK(latter_core::path_mohm_for_capacity(400) == 180);
  LATTER_CHECK(latter_core::path_mohm_for_capacity(500) == 150);
  LATTER_CHECK(latter_core::path_mohm_for_capacity(1000) == 90);
  LATTER_CHECK(latter_core::precharge_ma_for_capacity(0) == 50);
  LATTER_CHECK(latter_core::charge_ma_for_capacity(0) == 100);
  LATTER_CHECK(latter_core::charge_ma_for_capacity(400) == 200);
  LATTER_CHECK(latter_core::charge_ma_for_capacity(500) == 200);
  LATTER_CHECK(latter_core::charge_ma_for_capacity(1000) == 500);
  LATTER_CHECK(latter_core::charge_ma_for_capacity(2000) == 500);
  LATTER_CHECK(latter_core::axp2101_icc_code(100) == 4);
  LATTER_CHECK(latter_core::axp2101_icc_code(200) == 8);
  LATTER_CHECK(latter_core::axp2101_icc_code(500) == 11);

  {
    latter_core::BatteryModel stab;
    // AXP2101 callers pass -1 for hw_gauge_pct (uncalibrated OTP gauge stays diagnostic-only).
    stab.update(3880, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::SCREEN, 1000, -1, 500);
    const float boot_soc = stab.soc_display;
    stab.update(3891, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::QUIET, 90000, -1, 500);
    LATTER_CHECK(std::fabs(stab.soc_display - boot_soc) < 0.5f);
    stab.update(3915, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::QUIET, 120000, -1, 500);
    LATTER_CHECK(stab.soc_display <= boot_soc + 0.01f);
  }

  // Dedicated fuel-gauge IC support (0..100%) + >5000 mAh tablet battery support (up to 20000 mAh).
  {
    LATTER_CHECK(latter_core::path_mohm_for_capacity(10000) == 36);
    LATTER_CHECK(latter_core::path_mohm_for_capacity(20000) == 33);
    LATTER_CHECK(latter_core::charge_ma_for_capacity(10000) == 500);
    LATTER_CHECK(latter_core::charge_ma_for_capacity(20000) == 500);

    latter_core::BatteryModel fg_bm;
    LATTER_CHECK(!fg_bm.update(3900, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::SCREEN, 1000, 73, 10000));
    LATTER_CHECK(std::fabs(fg_bm.soc_display - 73.0f) < 0.01f);
    LATTER_CHECK(!fg_bm.update(3860, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::SCREEN, 11000, 68, 10000));
    LATTER_CHECK(std::fabs(fg_bm.soc_display - 68.0f) < 0.01f);
    // Charging CC/CV honors real fuel-gauge SoC rather than synthetic CV timer ramp.
    LATTER_CHECK(!fg_bm.update(4160, false, latter_core::ChargePhase::CV, latter_core::BattLoad::SCREEN, 21000, 91, 10000));
    LATTER_CHECK(std::fabs(fg_bm.soc_display - 91.0f) < 0.01f);
    // Low-battery notice triggers from fuel-gauge SoC on discharge.
    LATTER_CHECK(!fg_bm.update(3550, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::SCREEN, 31000, 9, 10000));
    LATTER_CHECK(fg_bm.low && fg_bm.low_notice_pending && std::fabs(fg_bm.soc_display - 9.0f) < 0.01f);

    // SoC-only fuel gauge (vbat_mv == 0) works cleanly and never falsely trips voltage cutoff.
    latter_core::BatteryModel soc_only;
    LATTER_CHECK(!soc_only.update(0, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::QUIET, 1000, 42, 8000));
    LATTER_CHECK(soc_only.has_sample && std::fabs(soc_only.soc_display - 42.0f) < 0.01f);
    LATTER_CHECK(soc_only.sample_interval_ms(true) == latter_core::BatteryModel::kSampleQuietMs);
    for (uint32_t i = 1; i <= 5; ++i) {
      LATTER_CHECK(!soc_only.update(0, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::QUIET, 1000 + i * 10000U, 40, 8000));
    }
    LATTER_CHECK(!soc_only.cutoff_tripped);
    // Out-of-range hw_gauge_pct (101) falls back to OCV model (rejecting vbat_mv == 0).
    LATTER_CHECK(!soc_only.update(0, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::QUIET, 70000, 101, 8000));
    LATTER_CHECK(std::fabs(soc_only.soc_display - 40.0f) < 0.01f);
  }

  {
    latter_core::BatteryModel reboot_bm;
    reboot_bm.seed_from_saved_soc(41, 3830);
    reboot_bm.update(3850, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::SCREEN, 1000, -1, 500);
    LATTER_CHECK(std::fabs(reboot_bm.soc_display - 41.0f) < 0.01f);

    latter_core::BatteryModel drained_bm;
    drained_bm.seed_from_saved_soc(41, 3830);
    drained_bm.update(3600, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::SCREEN, 1000, -1, 500);
    LATTER_CHECK(drained_bm.soc_display < 20.0f);

    latter_core::BatteryModel recharged_bm;
    recharged_bm.seed_from_saved_soc(41, 3830);
    recharged_bm.update(4120, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::SCREEN, 1000, -1, 500);
    LATTER_CHECK(recharged_bm.soc_display > 90.0f);
  }

  {
    latter_core::BatteryModel fault_bm;
    fault_bm.update(4064, false, latter_core::ChargePhase::DONE, latter_core::BattLoad::SCREEN, 1000, -1, 400);
    LATTER_CHECK(!fault_bm.full_latched && fault_bm.soc_display < 95.0f);

    uint32_t t_ms = 2000;
    for (int i = 0; i < 3; ++i) {
      fault_bm.note_charger_phase(true, latter_core::ChargePhase::CC, t_ms);
      t_ms += 1000;
      fault_bm.note_charger_phase(true, latter_core::ChargePhase::DONE, t_ms);
      t_ms += 3000;
    }
    LATTER_CHECK(fault_bm.fault && !fault_bm.full_latched && fault_bm.state_char() == '!');
    LATTER_CHECK(std::string(latter_core::battery_charge_state_text(false, 4, fault_bm.fault)) == "Battery Fault");

    fault_bm.update(4200, false, latter_core::ChargePhase::DONE, latter_core::BattLoad::SCREEN, t_ms, -1, 400);
    LATTER_CHECK(!fault_bm.full_latched);

    fault_bm.note_charger_phase(true, latter_core::ChargePhase::CC, t_ms + 1000);
    fault_bm.note_charger_phase(true, latter_core::ChargePhase::CC, t_ms + 32000);
    LATTER_CHECK(!fault_bm.fault);
    fault_bm.note_charger_phase(true, latter_core::ChargePhase::DONE, t_ms + 33000);
    fault_bm.update(4180, false, latter_core::ChargePhase::DONE, latter_core::BattLoad::SCREEN, t_ms + 34000, -1, 400);
    LATTER_CHECK(fault_bm.full_latched && std::fabs(fault_bm.soc_display - 100.0f) < 0.01f);
    LATTER_CHECK(fault_bm.state_char() == 'f');
    LATTER_CHECK(std::string(latter_core::battery_charge_state_text(false, 4, fault_bm.fault)) == "Full");
  }

  bool foldback_active = false;
  int active_icc_ma = 0;
  latter_core::step_thermal_foldback_policy(true, 45.0f, 500, foldback_active, active_icc_ma);
  LATTER_CHECK(!foldback_active && active_icc_ma == 500);
  latter_core::step_thermal_foldback_policy(true, 64.9f, 500, foldback_active, active_icc_ma);
  LATTER_CHECK(!foldback_active && active_icc_ma == 500);
  LATTER_CHECK(latter_core::step_thermal_foldback_policy(true, 65.0f, 500, foldback_active, active_icc_ma));
  LATTER_CHECK(foldback_active && active_icc_ma == 100);
  latter_core::step_thermal_foldback_policy(true, 60.0f, 500, foldback_active, active_icc_ma);
  LATTER_CHECK(foldback_active && active_icc_ma == 100);
  LATTER_CHECK(latter_core::step_thermal_foldback_policy(true, 58.0f, 500, foldback_active, active_icc_ma));
  LATTER_CHECK(!foldback_active && active_icc_ma == 500);
  latter_core::step_thermal_foldback_policy(true, 68.0f, 500, foldback_active, active_icc_ma);
  LATTER_CHECK(foldback_active && active_icc_ma == 100);
  latter_core::step_thermal_foldback_policy(false, 68.0f, 500, foldback_active, active_icc_ma);
  LATTER_CHECK(!foldback_active && active_icc_ma == 500);

  latter_core::BatteryModel bm;
  LATTER_CHECK(!bm.update(3280, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::QUIET, 1000, -1, 500));
  LATTER_CHECK(!bm.update(3280, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::QUIET, 11000, -1, 500));
  LATTER_CHECK(!bm.update(3280, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::QUIET, 21000, -1, 500));
  LATTER_CHECK(bm.update(3280, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::QUIET, 31000, -1, 500));
  LATTER_CHECK(bm.cutoff_tripped);
  LATTER_CHECK(!bm.update(3280, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::QUIET, 41000, -1, 500));

  // BatteryModel::update() capacity_mah vs active_chg_ma parameter order regression:
  // Passing capacity=500mAh and active_chg_ma=200mA must compute R=150mOhm (+19mV screen / +28mV audio),
  // never R=330mOhm (+42mV / +62mV) from shifting icc_ma into capacity_mah, and thermal foldback (100mA)
  // must keep R=150mOhm (-15mV CC) instead of R=630mOhm.
  {
    latter_core::BatteryModel ir_bm;
    ir_bm.update(3755, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::SCREEN, 1000, 59, 500, 200);
    LATTER_CHECK(ir_bm.vrest_mv == 3755 + (130 * 150 / 1000));
    ir_bm.update(3734, true, latter_core::ChargePhase::IDLE, latter_core::BattLoad::AUDIO, 11000, 58, 500, 200);
    LATTER_CHECK(ir_bm.vrest_mv == 3734 + (190 * 150 / 1000));
    ir_bm.update(4000, false, latter_core::ChargePhase::CC, latter_core::BattLoad::SCREEN, 21000, 58, 500, 100);
    LATTER_CHECK(ir_bm.vrest_mv == 4000 - (100 * 150 / 1000));
  }

  LATTER_CHECK(!latter_core::can_wake_for_on_battery_alarm_policy(0, 1));
  LATTER_CHECK(latter_core::can_wake_for_on_battery_alarm_policy(1, 1));
  LATTER_CHECK(latter_core::can_wake_for_on_battery_alarm_policy(0, 0));
  LATTER_CHECK(latter_core::resolve_alarm_sleep_seconds(0, 1, false, false, 3600) == -1);
  LATTER_CHECK(latter_core::resolve_alarm_sleep_seconds(0, 1, false, true, 3600) == 3600);
  LATTER_CHECK(latter_core::resolve_alarm_sleep_seconds(1, 1, true, false, 3600) == -1);

  {
    struct MockEspTime {
      bool valid{true};
      uint32_t timestamp{1000000U};
      int hour{23};
      int minute{0};
      int second{0};
      int day_of_week{6};  // Friday (1=SUN .. 7=SAT)
      bool is_valid() const { return valid; }
    };
    MockEspTime now_fri{};
    latter_core::PersistedAlarmPref alarms[latter_core::kMaxAlarms]{};
    // Slots 0..2 disabled; slot 4 (5th alarm) armed for Saturday 06:30 weekend-only; slot 3 weekday-only skipped.
    alarms[3] = {6, 0, true, 1};   // Weekdays only -> target_dow=7 (Saturday) must be skipped
    alarms[4] = {6, 30, true, 2};  // Weekends only -> 7h30m = 27000s
    alarms[5] = {25, 0, true, 0};  // Invalid hour must be ignored
    LATTER_CHECK(latter_core::seconds_until_next_armed_alarm(
                     now_fri, 0U, alarms, latter_core::kMaxAlarms) == 27000);
    // Snooze within 12h wins when earlier than slot 4.
    LATTER_CHECK(latter_core::seconds_until_next_armed_alarm(
                     now_fri, 1000600U, alarms, latter_core::kMaxAlarms) == 600);
    // >12h horizon returns -1.
    MockEspTime now_noon{true, 1000000U, 12, 0, 0, 7};
    latter_core::PersistedAlarmPref far_alarms[latter_core::kMaxAlarms]{};
    far_alarms[5] = {1, 0, true, 0};  // 13h away
    LATTER_CHECK(latter_core::seconds_until_next_armed_alarm(
                     now_noon, 0U, far_alarms, latter_core::kMaxAlarms) == -1);
    now_noon.valid = false;
    LATTER_CHECK(latter_core::seconds_until_next_armed_alarm(
                     now_noon, 0U, alarms, latter_core::kMaxAlarms) == -1);
  }

  LATTER_CHECK(!latter_core::weak_link_can_sample(4064U, 3899U));
  LATTER_CHECK(latter_core::weak_link_can_sample(8900U, 3899U));
  LATTER_CHECK(latter_core::weak_link_can_sample(1000U, 0U));

  latter_core::WeakLinkGate transient_gate{};
  LATTER_CHECK(!latter_core::weak_link_feed_rssi(-84, 10000U, transient_gate));
  LATTER_CHECK(transient_gate.below_count == 1U);
  LATTER_CHECK(!latter_core::weak_link_feed_rssi(-60, 20000U, transient_gate));
  LATTER_CHECK(transient_gate.below_count == 0U && !transient_gate.weak);

  latter_core::WeakLinkGate gate{};
  uint32_t t = 10000;
  LATTER_CHECK(!latter_core::weak_link_feed_rssi(-72, t, gate));
  t += 10000;
  LATTER_CHECK(!latter_core::weak_link_feed_rssi(-72, t, gate));
  LATTER_CHECK(!gate.weak);
  for (int i = 0; i < 6; ++i) {
    t += 10000;
    latter_core::weak_link_feed_rssi(-86, t, gate);
  }
  LATTER_CHECK(gate.weak);

  for (int i = 0; i < 5; ++i) {
    t += 10000;
    LATTER_CHECK(latter_core::weak_link_feed_rssi(-80, t, gate));
  }
  LATTER_CHECK(gate.above_since_ms == 0);

  bool saw_hold_before_clear = false;
  for (int i = 0; i < 20; ++i) {
    t += 10000;
    const bool w = latter_core::weak_link_feed_rssi(-60, t, gate);
    if (gate.above_since_ms != 0 && (t - gate.above_since_ms) < latter_core::kWeakLinkClearHoldMs) {
      LATTER_CHECK(w);
      saw_hold_before_clear = true;
    }
  }
  LATTER_CHECK(saw_hold_before_clear && !gate.weak);

  latter_core::WeakLinkGate disc_gate{};
  LATTER_CHECK(!latter_core::weak_link_feed_rssi(-84, 10000U, disc_gate));
  LATTER_CHECK(latter_core::weak_link_feed_rssi(-84, 20000U, disc_gate));
  latter_core::weak_link_note_disconnect(25000U, disc_gate);
  LATTER_CHECK(!disc_gate.weak && !disc_gate.have && disc_gate.below_count == 0U);
  LATTER_CHECK(disc_gate.weak_total_ms == 5000U);

  latter_core::last_screen_wake_ms() = 1000U;
  latter_core::last_user_touch_ms() = 1000U;
  LATTER_CHECK(latter_core::battery_motion_allowed(false, 13000U, 0U));
  LATTER_CHECK(latter_core::battery_motion_allowed(false, 35500U, 0U));
#if !LATTER_IS_STATIONARY && LATTER_HAS_BATTERY
  LATTER_CHECK(!latter_core::battery_motion_allowed(false, 36500U, 0U));
  latter_core::last_user_touch_ms() = 20000U;
  LATTER_CHECK(latter_core::battery_motion_allowed(false, 54000U, 0U));
  LATTER_CHECK(!latter_core::battery_motion_allowed(false, 55500U, 0U));
#else
  LATTER_CHECK(latter_core::battery_motion_allowed(false, 90000U, 0U));
#endif
  LATTER_CHECK(latter_core::battery_motion_allowed(true, 90000U, 0U));

  const std::string batt_h = read_repo_file("../../include/hal_battery.h");
  const std::string pmu_cpp = read_repo_file("../../components/latter_core/power_battery.cpp");
  const std::string link_h = read_repo_file("../../include/hal_link_report.h");
  const std::string gfx_cpp = read_repo_file("../../components/latter_ui/ui_gfx.cpp");
  const std::string comp_h = read_repo_files({
      "../../include/ui_cadence.h",
      "../../include/ui_compositor.h",
      "../../include/ui_esphome_display.h",
  });
  const std::string comp_cpp = read_repo_files({
      "../../components/latter_ui/ui_compositor.cpp",
      "../../components/latter_ui/ui_cadence_controller.cpp",
      "../../components/latter_ui/overlay_takeover.cpp",
  });
  const std::string ui_bridge_h = read_repo_file("../../components/latter_ui/latter_ui_bridge.h");
  const std::string ui_bridge_cpp = read_repo_file("../../components/latter_ui/latter_ui_bridge.cpp");
  const std::string rt_cpp = read_repo_glob("../../components/latter_core", "latter_runtime", ".cpp");
  const std::string weather_cpp = read_repo_files({
      "../../components/latter_ui/page_weather.cpp",
      "../../components/latter_ui/weather_sky_fx.cpp",
  });

  LATTER_CHECK(gfx_cpp.find("last_ambient_anim_ms() = start_m") != std::string::npos);
  LATTER_CHECK(comp_h.find("sync_disp_poller_for_anim(") != std::string::npos);
  LATTER_CHECK(ui_bridge_h.find("frame_cadence().step_20ms(") != std::string::npos);
  LATTER_CHECK(ui_bridge_h.find("dispatch_cadence_screensaver_20ms(") != std::string::npos);
  LATTER_CHECK(ui_bridge_h.find("rt.is_speaker_busy()") != std::string::npos);
  LATTER_CHECK(comp_cpp.find("app_weather_active") != std::string::npos);
  LATTER_CHECK(comp_cpp.find("mww_running") != std::string::npos);
  LATTER_CHECK(weather_cpp.find("ensure_cumulus_sprite(") != std::string::npos);
  LATTER_CHECK(weather_cpp.find("ensure_cirrus_sprite(") != std::string::npos);
  LATTER_CHECK(weather_cpp.find("weather_cloud_cache_drop()") != std::string::npos);
  LATTER_CHECK(weather_cpp.find("last_rain_ms") == std::string::npos);
  LATTER_CHECK(weather_cpp.find("AnimeRainDrop") == std::string::npos);

  LATTER_CHECK(batt_h.find("kChargeCapMa = 500") != std::string::npos);
  LATTER_CHECK(batt_h.find("kChargeThermalFoldbackMa = 100") != std::string::npos);
  LATTER_CHECK(batt_h.find("kAxpThermalFoldbackEnterC = 65.0f") != std::string::npos);
  LATTER_CHECK(batt_h.find("kAxpThermalFoldbackClearC = 58.0f") != std::string::npos);
  LATTER_CHECK(batt_h.find("can_wake_for_on_battery_alarm()") != std::string::npos);
  LATTER_CHECK(pmu_cpp.find("step_thermal_foldback_policy") != std::string::npos);
  LATTER_CHECK(pmu_cpp.find("!can_wake_for_on_battery_alarm()") != std::string::npos);
  LATTER_CHECK(pmu_cpp.find("kBattCapacityMah, tel.icc_ma") != std::string::npos);
  const std::string gfx_h = read_repo_file("../../include/ui_gfx.h");
  LATTER_CHECK(rt_cpp.find("trim_psram_for_va_session()") != std::string::npos);
  LATTER_CHECK(gfx_h.find("art_canvas_drop_all()") != std::string::npos);
  LATTER_CHECK(ui_bridge_cpp.find("art_canvas_drop_all()") != std::string::npos);
  LATTER_CHECK(latter_core::kWeakLinkEnterDbm == -82);
  LATTER_CHECK(latter_core::kWeakLinkClearDbm == -78);
  LATTER_CHECK(link_h.find("LATTER_WEAK_LINK_ENTER_DBM") != std::string::npos);
  LATTER_CHECK(link_h.find("kWeakLinkClearHoldMs = 120000U") != std::string::npos);
}

void test_beacon_boot_gate_and_touch_reboot_safety() {
  // HA connect-wait anchor & settling window (cold boot + mid-session HA disconnect while Wi-Fi stays up).
  LATTER_CHECK(latter_core::ha_connect_wait_anchor_ms(2000U, 0U, 5000U) == 2000U);
  LATTER_CHECK(latter_core::ha_connect_wait_anchor_ms(0U, 5000U, 6000U) == 5000U);
  LATTER_CHECK(latter_core::ha_connect_wait_anchor_ms(2000U, 600000U, 605000U) == 600000U);
  LATTER_CHECK(latter_core::ha_connect_wait_anchor_ms(650000U, 600000U, 655000U) == 650000U);
  // Beyond 24.85 days (> 0x80000000 ms) between Wi-Fi connect and HA disconnect: must still pick HA disconnect.
  LATTER_CHECK(latter_core::ha_connect_wait_anchor_ms(2000U, 2592000000U, 2592005000U) == 2592000000U);
  LATTER_CHECK(latter_core::ha_connect_wait_active(true, false, 2000U, 2592000000U, 2592005000U));
  // 49.7-day wrap: Wi-Fi connected before wrap, HA disconnected right after wrap.
  LATTER_CHECK(latter_core::ha_connect_wait_anchor_ms(0xFFFF0000U, 5000U, 6000U) == 5000U);
  // radio_boost_active clears on expiry so it never resurrects 24.85 days later.
  latter_core::request_radio_boost(1000U, 5000U);
  LATTER_CHECK(latter_core::radio_boost_active(5999U));
  LATTER_CHECK(!latter_core::radio_boost_active(6001U));
  LATTER_CHECK(!latter_core::radio_boost_active(6001U + 0x80000100U));

  LATTER_CHECK(!latter_core::ha_connect_wait_active(false, false, 2000U, 0U, 5000U));
  LATTER_CHECK(latter_core::ha_connect_wait_active(true, false, 2000U, 0U, 8000U));
  LATTER_CHECK(!latter_core::ha_connect_wait_active(true, false, 2000U, 0U, 32000U));
  LATTER_CHECK(!latter_core::ha_connect_wait_active(true, true, 2000U, 0U, 8000U));
  // Mid-session HA drop 20 min after boot re-arms the 30 s reconnect wait without a Wi-Fi drop.
  LATTER_CHECK(latter_core::ha_connect_wait_active(true, false, 2000U, 1200000U, 1215000U));
  LATTER_CHECK(!latter_core::ha_connect_wait_active(true, false, 2000U, 1200000U, 1230000U));

  LATTER_CHECK(latter_core::ha_link_settling_active(true, false, false, 2000U, 0U, 0U, 10000U));
  LATTER_CHECK(!latter_core::ha_link_settling_active(true, true, false, 2000U, 0U, 0U, 10000U));
  LATTER_CHECK(latter_core::ha_link_settling_active(true, false, true, 2000U, 6000U, 0U, 25000U));
  LATTER_CHECK(!latter_core::ha_link_settling_active(true, false, true, 2000U, 6000U, 0U, 26000U));
  LATTER_CHECK(latter_core::ha_link_settling_active(true, false, false, 2000U, 6000U, 1200000U, 1205000U));

  LATTER_CHECK(latter_core::hello_sync_in_progress(true, 6000U, 15000U));
  LATTER_CHECK(!latter_core::hello_sync_in_progress(true, 6000U, 37000U));
  LATTER_CHECK(!latter_core::hello_sync_in_progress(false, 6000U, 7000U));

  // BLE sync yield: held through HA handshake, device_hello, and 3 s post-hello v1 hydration;
  // expires cleanly after 30 s off-site when HA is unreachable, and re-yields on mid-session drops.
  LATTER_CHECK(!latter_core::beacon_yield_for_ha_sync(false, false, false, 0U, 0U, false, 0U, 0U, 5000U));
  LATTER_CHECK(latter_core::beacon_yield_for_ha_sync(true, false, false, 2000U, 0U, false, 0U, 0U, 12500U));
  LATTER_CHECK(!latter_core::beacon_yield_for_ha_sync(true, false, false, 2000U, 0U, false, 0U, 0U, 32500U));
  LATTER_CHECK(latter_core::beacon_yield_for_ha_sync(true, true, true, 2000U, 0U, true, 6000U, 0U, 8000U));
  LATTER_CHECK(latter_core::beacon_yield_for_ha_sync(true, true, true, 2000U, 0U, false, 0U, 8000U, 10500U));
  LATTER_CHECK(!latter_core::beacon_yield_for_ha_sync(true, true, true, 2000U, 0U, false, 0U, 8000U, 11000U));
  LATTER_CHECK(latter_core::beacon_yield_for_ha_sync(true, false, false, 2000U, 600000U, false, 0U, 8000U, 605000U));

  MockBleCtrl ble{};
  MockWifiCtrl wifi{};
  // Held off while ble_link_yield is true, enables once hydration settles, warm-pauses on reconnect.
  latter_core::evaluate_radio_policy(&ble, &wifi, true, true, 0, false, false, false, 0, true, 5500U, true, false, true);
  LATTER_CHECK(!ble.is_active() && ble.enables == 0);
  latter_core::evaluate_radio_policy(&ble, &wifi, true, true, 0, false, false, false, 0, true, 11000U, true, false, false);
  LATTER_CHECK(ble.is_active() && ble.enables == 1);
  latter_core::evaluate_radio_policy(&ble, &wifi, true, true, 0, false, false, false, 0, true, 605000U, false, false, true);
  LATTER_CHECK(!ble.is_active() && ble.is_paused() && ble.pauses == 1);
  latter_core::evaluate_radio_policy(&ble, &wifi, true, true, 0, false, false, false, 0, true, 610000U, true, false, false);
  LATTER_CHECK(ble.is_active() && !ble.is_paused() && ble.enables == 2);

  // Battery screen-off BLE standby burst duty-cycling (2 s ON / 4 s PAUSED in "Handheld + Screen Off"):
  // 1) Pure phase state machine (all 9 geometries, including 1 s tick jitter & UINT32_MAX rollover).
  {
    latter_core::BleBurstState st{};
    LATTER_CHECK(!latter_core::step_ble_standby_burst(true, 100000U, st));
    LATTER_CHECK(st.burst_mode && !st.burst_paused);
    LATTER_CHECK(!latter_core::step_ble_standby_burst(true, 101000U, st));
    LATTER_CHECK(latter_core::step_ble_standby_burst(true, 101990U, st));   // -10 ms jitter flips to 4 s PAUSED
    LATTER_CHECK(latter_core::step_ble_standby_burst(true, 102995U, st));
    LATTER_CHECK(latter_core::step_ble_standby_burst(true, 104000U, st));
    LATTER_CHECK(latter_core::step_ble_standby_burst(true, 105000U, st));
    LATTER_CHECK(!latter_core::step_ble_standby_burst(true, 105990U, st));  // -10 ms jitter resumes 2 s ON
    LATTER_CHECK(!latter_core::step_ble_standby_burst(true, 106995U, st));
    LATTER_CHECK(latter_core::step_ble_standby_burst(true, 107990U, st));   // pauses again after 2 s ON
    LATTER_CHECK(!latter_core::step_ble_standby_burst(false, 108500U, st));
    LATTER_CHECK(!st.burst_mode && !st.burst_paused);

    // UINT32_MAX wrap-around safety across 49.7-day millis() rollover.
    latter_core::BleBurstState wrap{};
    LATTER_CHECK(!latter_core::step_ble_standby_burst(true, UINT32_MAX - 500U, wrap));
    LATTER_CHECK(latter_core::step_ble_standby_burst(true, 1500U, wrap));
  }

  // Dock-settle / boot-locate 20 s BLE window pure state machine (all 9 geometries).
  {
    // Cold boot already docked waits for can_advertise=true before starting the 20 s countdown.
    latter_core::BleDockSettleState st{};
    LATTER_CHECK(latter_core::step_ble_dock_settle(true, true, false, 1000U, st));
    LATTER_CHECK(st.pending && st.active_start_ms == 0U);
    LATTER_CHECK(latter_core::step_ble_dock_settle(true, true, false, 25000U, st));
    LATTER_CHECK(st.pending && st.active_start_ms == 0U);
    LATTER_CHECK(latter_core::step_ble_dock_settle(true, true, true, 30000U, st));
    LATTER_CHECK(st.pending && st.active_start_ms == 30000U);
    LATTER_CHECK(latter_core::step_ble_dock_settle(true, true, true, 49000U, st));
    LATTER_CHECK(!latter_core::step_ble_dock_settle(true, true, true, 50000U, st));
    LATTER_CHECK(!st.pending && st.active_start_ms == 0U);
    // Stays off while continuously docked after expiry.
    LATTER_CHECK(!latter_core::step_ble_dock_settle(true, true, true, 60000U, st));
    // Unplugging clears state; re-docking arms a fresh 20 s window.
    LATTER_CHECK(!latter_core::step_ble_dock_settle(true, false, true, 61000U, st));
    LATTER_CHECK(latter_core::step_ble_dock_settle(true, true, true, 62000U, st));
    LATTER_CHECK(st.pending && st.active_start_ms == 62000U);
    // Unplugging mid-window cancels pending; switching to "Always" (eligible_mode=false) also clears.
    LATTER_CHECK(!latter_core::step_ble_dock_settle(true, false, true, 65000U, st));
    LATTER_CHECK(!st.pending);
    LATTER_CHECK(latter_core::step_ble_dock_settle(true, true, true, 66000U, st));
    LATTER_CHECK(!latter_core::step_ble_dock_settle(false, true, true, 67000U, st));
    LATTER_CHECK(!st.pending);

    // UINT32_MAX rollover safety.
    latter_core::BleDockSettleState wrap{};
    LATTER_CHECK(latter_core::step_ble_dock_settle(true, true, true, UINT32_MAX - 5000U, wrap));
    LATTER_CHECK(latter_core::step_ble_dock_settle(true, true, true, 10000U, wrap));
    LATTER_CHECK(!latter_core::step_ble_dock_settle(true, true, true, 15000U, wrap));
  }

  // 2) End-to-end evaluate_radio_policy() burst duty-cycling, dock-settle & logical telemetry gating.
  {
    latter_core::reset_ble_burst_state();
    latter_core::reset_ble_dock_settle_state();
    MockBleCtrl bble{};
    // Start active with screen on.
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 0, true, 99000U, true, false, false);
    LATTER_CHECK(bble.is_active() && latter_core::ble_beacon_logically_active(bble.is_active()));
#if LATTER_HAS_BATTERY && !LATTER_IS_STATIONARY
    // Enter screen-off on battery in "Handheld + Screen Off" (beacon_mode == 1): 2 s ON -> 4 s PAUSED -> 2 s ON.
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, false, 100000U, true, false, false);
    LATTER_CHECK(bble.is_active() && latter_core::ble_beacon_logically_active(bble.is_active()));
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, false, 101000U, true, false, false);
    LATTER_CHECK(bble.is_active() && latter_core::ble_beacon_logically_active(bble.is_active()));
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, false, 102000U, true, false, false);
    LATTER_CHECK(!bble.is_active() && bble.is_paused() && bble.disables == 0 && bble.pauses == 1);
    LATTER_CHECK(latter_core::ble_beacon_logically_active(bble.is_active()));
    for (uint32_t t_ms : {103000U, 104000U, 105000U}) {
      latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, false, t_ms, true, false, false);
      LATTER_CHECK(!bble.is_active() && bble.is_paused() && latter_core::ble_beacon_logically_active(bble.is_active()));
    }
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, false, 106000U, true, false, false);
    LATTER_CHECK(bble.is_active() && !bble.is_paused() && bble.disables == 0);
    LATTER_CHECK(latter_core::ble_beacon_logically_active(bble.is_active()));
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, false, 108000U, true, false, false);
    LATTER_CHECK(!bble.is_active() && bble.is_paused() && bble.pauses == 2);
    LATTER_CHECK(latter_core::ble_beacon_logically_active(bble.is_active()));

    // Immediate resume from 4 s pause trough on screen wake, USB plug-in, and "Always" mode (beacon_mode == 2).
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 0, true, 109000U, true, false, false);
    LATTER_CHECK(bble.is_active() && !latter_core::ble_burst_state().burst_mode);
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 0, true, 120000U, true, false, false);
    LATTER_CHECK(bble.is_active());

    // Re-enter pause trough, then plug in USB in "Handheld + Screen Off" (beacon_mode == 1) ->
    // wakes out of the trough for the 20 s dock-settle window so HA locks onto the docked Area,
    // then tears down the BT controller completely (disable(), not warm pause) so ESP-IDF coex
    // releases WIFI_PS_MIN_MODEM while docked, and resumes cleanly on unplug.
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, false, 121000U, true, false, false);
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, false, 123000U, true, false, false);
    LATTER_CHECK(!bble.is_active() && bble.is_paused() && bble.is_transport_up());
    const int disables_before_dock = bble.disables;
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, true, false, false, 2, true, 124000U, true, false, false);
    LATTER_CHECK(bble.is_active() && !bble.is_paused() && bble.is_transport_up() &&
                 bble.disables == disables_before_dock && !latter_core::ble_burst_state().burst_mode &&
                 latter_core::ble_beacon_logically_active(bble.is_active()));
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, true, false, false, 2, true, 143000U, true, false, false);
    LATTER_CHECK(bble.is_active() && bble.disables == disables_before_dock);
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, true, false, false, 2, true, 144000U, true, false, false);
    LATTER_CHECK(!bble.is_active() && !bble.is_paused() && !bble.is_transport_up() &&
                 bble.disables == disables_before_dock + 1 && !latter_core::ble_burst_state().burst_mode &&
                 !latter_core::ble_beacon_logically_active(bble.is_active()));
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, true, false, false, 0, true, 145000U, true, false, false);
    LATTER_CHECK(!bble.is_active() && !bble.is_transport_up() && bble.disables == disables_before_dock + 1);
    // Unplugging USB in "Handheld Only" (beacon_mode == 0) with screen on enables BLE; docking runs
    // the 20 s settle window and then disables BLE cleanly.
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 0, false, false, false, 0, true, 146000U, true, false, false);
    LATTER_CHECK(bble.is_active() && bble.is_transport_up());
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 0, true, false, false, 0, true, 147000U, true, false, false);
    LATTER_CHECK(bble.is_active() && bble.disables == disables_before_dock + 1);
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 0, true, false, false, 0, true, 167000U, true, false, false);
    LATTER_CHECK(!bble.is_active() && !bble.is_transport_up() && bble.disables == disables_before_dock + 2);
    // Switching to "Always" (beacon_mode == 2) on USB keeps BLE continuously active without burst pausing.
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 2, true, false, false, 2, true, 168000U, true, false, false);
    LATTER_CHECK(bble.is_active() && bble.is_transport_up() && !latter_core::ble_burst_state().burst_mode);
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 2, true, false, false, 2, true, 195000U, true, false, false);
    LATTER_CHECK(bble.is_active());

    // Re-enter pause trough on battery, then switch to "Always" (beacon_mode == 2) -> resumes continuously ON.
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, false, 196000U, true, false, false);
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, false, 198000U, true, false, false);
    LATTER_CHECK(!bble.is_active() && bble.is_paused());
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 2, false, false, false, 2, false, 199000U, true, false, false);
    LATTER_CHECK(bble.is_active() && !latter_core::ble_burst_state().burst_mode);
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 2, false, false, false, 2, false, 210000U, true, false, false);
    LATTER_CHECK(bble.is_active());

    // Non-burst pauses/disables while in a pause trough clear burst_paused so telemetry reflects false.
    auto enter_trough = [&](uint32_t t0) {
      latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, false, t0, true, false, false);
      latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, false, t0 + 2000U, true, false, false);
      LATTER_CHECK(!bble.is_active() && bble.is_paused() && latter_core::ble_beacon_logically_active(bble.is_active()));
    };
    enter_trough(211000U);  // Handheld Only (beacon_mode == 0)
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 0, false, false, false, 2, false, 214000U, true, false, false);
    LATTER_CHECK(!latter_core::ble_beacon_logically_active(bble.is_active()));
#if !LATTER_CHIP_P4
    LATTER_CHECK(!bble.is_paused() && !bble.is_transport_up() && !latter_core::wifi_power_state().ble_coex_active);
#else
    LATTER_CHECK(bble.is_paused() && bble.is_transport_up() && latter_core::wifi_power_state().ble_coex_active);
#endif
    enter_trough(220000U);  // VA radio priority
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, true, 223000U, true, true, false);
    LATTER_CHECK(!latter_core::ble_beacon_logically_active(bble.is_active()));
    enter_trough(230000U);  // HA sync yield
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, true, 233000U, true, false, true);
    LATTER_CHECK(!latter_core::ble_beacon_logically_active(bble.is_active()));
    enter_trough(240000U);  // Wi-Fi off-site disconnect
    latter_core::evaluate_radio_policy(&bble, &wifi, false, true, 1, false, false, false, 2, false, 243000U, false, false, false);
    LATTER_CHECK(!latter_core::ble_beacon_logically_active(bble.is_active()));
#if !LATTER_CHIP_P4
    LATTER_CHECK(!bble.is_paused() && !bble.is_transport_up() && !latter_core::wifi_power_state().ble_coex_active);
#endif
    enter_trough(245000U);  // Weak Wi-Fi link rescue disables warm-paused BT on S3 so WIFI_PS_NONE engages
    const int disables_before_weak = bble.disables;
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, true, 248000U, true, false, false, true);
    LATTER_CHECK(!latter_core::ble_beacon_logically_active(bble.is_active()));
#if !LATTER_CHIP_P4
    LATTER_CHECK(!bble.is_active() && !bble.is_paused() && !bble.is_transport_up() &&
                 bble.disables == disables_before_weak + 1 &&
                 !latter_core::wifi_power_state().ble_coex_active &&
                 latter_core::wifi_high_tput_allowed(true, latter_core::wifi_power_state().ble_coex_active));
#else
    LATTER_CHECK(!bble.is_active() && bble.is_paused() && bble.is_transport_up() &&
                 bble.disables == disables_before_weak &&
                 latter_core::wifi_power_state().ble_coex_active);
#endif
    enter_trough(250000U);  // Beacon switch off
    latter_core::evaluate_radio_policy(&bble, &wifi, true, false, 1, false, false, false, 2, false, 253000U, true, false, false);
    LATTER_CHECK(!latter_core::ble_beacon_logically_active(bble.is_active()));
    enter_trough(260000U);  // Hibernating
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, true, false, 2, false, 263000U, true, false, false);
    LATTER_CHECK(!latter_core::ble_beacon_logically_active(bble.is_active()));
    enter_trough(270000U);  // OTA in progress / pre-OTA handshake tears down warm-paused BT controller
    const int disables_before_ota = bble.disables;
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, true, 2, true, 273000U, true, false, false);
    LATTER_CHECK(!bble.is_active() && !bble.is_paused() && !bble.is_transport_up() &&
                 bble.disables == disables_before_ota + 1 &&
                 !latter_core::ble_beacon_logically_active(bble.is_active()));
    enter_trough(280000U);  // Controller failure clears burst_paused
    bble.failed = true;
    latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, false, 283000U, true, false, false);
    LATTER_CHECK(!latter_core::ble_beacon_logically_active(bble.is_active()));

    // Cold boot already docked on USB: yields during HA sync without burning the 20 s countdown,
    // advertises continuously for 20 s once HA sync clears, then tears down BT cleanly.
    latter_core::reset_ble_burst_state();
    latter_core::reset_ble_dock_settle_state();
    MockBleCtrl dble{};
    latter_core::evaluate_radio_policy(&dble, &wifi, true, true, 1, true, false, false, 0, true, 5000U, false, false, true);
    LATTER_CHECK(!dble.is_active() && dble.enables == 0 && latter_core::ble_dock_settle_state().pending);
    latter_core::evaluate_radio_policy(&dble, &wifi, true, true, 1, true, false, false, 0, true, 30000U, true, false, false);
    LATTER_CHECK(dble.is_active() && dble.enables == 1 && !latter_core::ble_burst_state().burst_mode);
    latter_core::evaluate_radio_policy(&dble, &wifi, true, true, 1, true, false, false, 0, true, 49000U, true, false, false);
    LATTER_CHECK(dble.is_active() && dble.disables == 0);
    latter_core::evaluate_radio_policy(&dble, &wifi, true, true, 1, true, false, false, 0, true, 50000U, true, false, false);
    LATTER_CHECK(!dble.is_active() && !dble.is_transport_up() && dble.disables == 1 &&
                 !latter_core::ble_dock_settle_state().pending);
#else
    // Stationary / mains boards stay continuously active without standby burst pausing.
    for (uint32_t t_ms = 100000U; t_ms <= 110000U; t_ms += 1000U) {
      latter_core::evaluate_radio_policy(&bble, &wifi, true, true, 1, false, false, false, 2, false, t_ms, true, false, false);
      LATTER_CHECK(bble.is_active() && bble.pauses == 0);
    }
#endif
    latter_core::reset_ble_burst_state();
  }

  // Structural policy invariants: active screen, HA link settling, hello sync, and weak_link request high_tput_needed
  // (which resolves to WIFI_PS_NONE when BLE is down, and WIFI_PS_MIN_MODEM while BLE is up for ESP-IDF SW Coex),
  // and apply_wifi_power_policy() is never blocked behind the 6 s off-site scan gate.
  {
    LATTER_CHECK(latter_core::wifi_high_tput_allowed(true, false));
    LATTER_CHECK(!latter_core::wifi_high_tput_allowed(true, true));
    LATTER_CHECK(!latter_core::wifi_high_tput_allowed(false, false));
    LATTER_CHECK(!latter_core::wifi_high_tput_allowed(false, true));
    LATTER_CHECK(latter_core::wifi_ps_needs_coex_clamp(true, true));
    LATTER_CHECK(!latter_core::wifi_ps_needs_coex_clamp(true, false));
    LATTER_CHECK(!latter_core::wifi_ps_needs_coex_clamp(false, true));
    LATTER_CHECK(!latter_core::wifi_ps_needs_coex_clamp(false, false));
    LATTER_CHECK(!latter_core::ble_should_disable_for_idle(true, false, true, true));
    LATTER_CHECK(!latter_core::ble_should_disable_for_idle(false, true, true, true));
    LATTER_CHECK(!latter_core::ble_should_disable_for_idle(false, false, false, false));
    LATTER_CHECK(latter_core::ble_should_disable_for_idle(false, false, true, false));
    LATTER_CHECK(latter_core::ble_should_disable_for_idle(false, false, false, true));
#ifdef USE_WIFI
    latter_core::handle_wifi_power_save_changed(esphome::wifi::WIFI_POWER_SAVE_NONE);
    latter_core::handle_wifi_power_save_changed(esphome::wifi::WIFI_POWER_SAVE_LIGHT);
#endif
    LATTER_CHECK(latter_core::pm_lpclk_is_xtal() == -1);
    const auto lp_host = latter_core::pm_lpclk_regs();
    LATTER_CHECK(lp_host.is_xtal == -1 && lp_host.div_int == 0U && lp_host.div_frac == 0U);
    LATTER_CHECK(!latter_core::runtime_state().nav.is_restarting);
    latter_core::log_wifi_ap_profile();
    {
      MockBleCtrl restart_ble{};
      restart_ble.enable();
      LATTER_CHECK(restart_ble.is_active() && restart_ble.is_transport_up());
      const int dis_before = restart_ble.disables;
      latter_core::evaluate_radio_policy(&restart_ble, &wifi, true, true, 2, false, /*is_hibernating=*/true, false, 2,
                                         false, 250000U, true, false, false);
      LATTER_CHECK(!restart_ble.is_active() && !restart_ble.is_transport_up() && restart_ble.disables == dis_before + 1);
    }
    const std::string rt_cpp_pol = read_repo_glob("../../components/latter_core", "latter_runtime", ".cpp");
    const std::string rt_h_pol = read_repo_file("../../components/latter_core/latter_runtime.h");
    const std::string radio_policy_h = read_repo_file("../../include/hal_radio_policy.h");
    LATTER_CHECK(rt_cpp_pol.find("ha_link_settling_active(") != std::string::npos);
    LATTER_CHECK(rt_cpp_pol.find("beacon_yield_for_ha_sync(") != std::string::npos);
    LATTER_CHECK(rt_cpp_pol.find("ble_beacon_logically_active(") != std::string::npos);
    LATTER_CHECK(rt_cpp_pol.find("ha_link_settling ||") != std::string::npos);
    LATTER_CHECK(rt_cpp_pol.find("hello_sync_active ||") != std::string::npos);
    LATTER_CHECK(rt_cpp_pol.find("weak_link ||") != std::string::npos);
    LATTER_CHECK(rt_cpp_pol.find("(rs.nav.display_power_state == 0) ||") != std::string::npos);
    LATTER_CHECK(radio_policy_h.find("now_ms > 6000U") == std::string::npos);
    LATTER_CHECK(radio_policy_h.find("if (now_ms > kOffsiteScanGateMs)") != std::string::npos);

    // OTA begin must drop Wi-Fi out of modem sleep synchronously (blocking OTA loops starve
    // WiFiComponent::loop()), and S3 must keep Wi-Fi MAC/RX IRAM-resident across flash sector erases.
    latter_core::wifi_power_ota_begin();
    LATTER_CHECK(latter_core::wifi_power_state().ota_active);
    latter_core::wifi_power_ota_end();
    LATTER_CHECK(!latter_core::wifi_power_state().ota_active);
    LATTER_CHECK(!latter_core::wifi_power_state().base_valid);

    const size_t ota_beg_pos = radio_policy_h.find("void wifi_power_ota_begin()");
    const size_t ota_end_pos = radio_policy_h.find("void wifi_power_ota_end()");
    LATTER_CHECK(ota_beg_pos != std::string::npos && ota_end_pos != std::string::npos && ota_end_pos > ota_beg_pos);
    const std::string ota_beg_body = radio_policy_h.substr(ota_beg_pos, ota_end_pos - ota_beg_pos);
    LATTER_CHECK(ota_beg_body.find("#if defined(USE_ESP32) && defined(USE_WIFI)") != std::string::npos);
    LATTER_CHECK(ota_beg_body.find("esp_wifi_set_ps(WIFI_PS_NONE)") != std::string::npos);

    const std::string chip_s3_yaml = read_repo_file("../../modules/hal/chip_esp32s3.yaml");
    LATTER_CHECK(chip_s3_yaml.find("CONFIG_ESP_WIFI_IRAM_OPT: \"y\"") != std::string::npos);
    LATTER_CHECK(chip_s3_yaml.find("CONFIG_ESP_WIFI_RX_IRAM_OPT: \"y\"") != std::string::npos);
    LATTER_CHECK(chip_s3_yaml.find("CONFIG_ESP_WIFI_IRAM_OPT: \"n\"") == std::string::npos);
    LATTER_CHECK(chip_s3_yaml.find("CONFIG_ESP_WIFI_RX_IRAM_OPT: \"n\"") == std::string::npos);
    LATTER_CHECK(chip_s3_yaml.find("CONFIG_ESP_PHY_MAC_BB_PD") == std::string::npos);
    LATTER_CHECK(chip_s3_yaml.find("CONFIG_PM_SLP_IRAM_OPT: \"y\"") != std::string::npos);
    LATTER_CHECK(chip_s3_yaml.find("CONFIG_ESP_WIFI_SLP_IRAM_OPT: \"y\"") != std::string::npos);
    LATTER_CHECK(chip_s3_yaml.find("CONFIG_ESP_WIFI_SLP_BEACON_LOST_OPT: \"y\"") != std::string::npos);
    LATTER_CHECK(chip_s3_yaml.find("CONFIG_ESP_WIFI_SLP_PHY_ON_DELTA_EARLY_TIME") == std::string::npos);
    LATTER_CHECK(chip_s3_yaml.find("CONFIG_ESP_WIFI_SLP_PHY_OFF_DELTA_TIMEOUT_TIME") == std::string::npos);
    LATTER_CHECK(chip_s3_yaml.find("CONFIG_MDNS_TIMER_PERIOD_MS: \"1000\"") != std::string::npos);
    const std::string latter_core_init = read_repo_file("../../components/latter_core/__init__.py");
    LATTER_CHECK(latter_core_init.find("wifi.request_wifi_power_save_listener()") != std::string::npos);
    LATTER_CHECK(latter_core_init.find("CoroPriority.WORKAROUNDS") != std::string::npos);
    LATTER_CHECK(latter_core_init.find("def _reapply_user_sdkconfig_options") != std::string::npos);
    LATTER_CHECK(latter_core_init.find("CORE.add_job(_reapply_user_sdkconfig_options)") != std::string::npos);
    LATTER_CHECK(latter_core_init.find("esp32.RawSdkconfigValue(str(value))") != std::string::npos);
    const std::string pm_light_sleep_cpp = read_repo_file("../../components/latter_core/pm_light_sleep.cpp");
    const std::string pm_tel_cpp = read_repo_file("../../components/latter_core/pm_telemetry_stall.cpp");
    LATTER_CHECK(pm_light_sleep_cpp.find("btdm_lpclk_") == std::string::npos);
    LATTER_CHECK(pm_light_sleep_cpp.find("pm_ensure_s3_xtal_lpclk") == std::string::npos);
    LATTER_CHECK(pm_light_sleep_cpp.find("ESP_PD_DOMAIN_XTAL") == std::string::npos);
    LATTER_CHECK(pm_light_sleep_cpp.find("int pm_lpclk_is_xtal() noexcept") != std::string::npos);
    LATTER_CHECK(pm_light_sleep_cpp.find("PmLpclkRegs pm_lpclk_regs() noexcept") != std::string::npos);
    LATTER_CHECK(pm_tel_cpp.find("lpclk=%d lpdiv=0x%lx/0x%lx") != std::string::npos);
    LATTER_CHECK(pm_tel_cpp.find("pm_lpclk_regs()") != std::string::npos);
    LATTER_CHECK(pm_tel_cpp.find("log_wifi_ap_profile();") != std::string::npos);
    const std::string weak_link_cpp = read_repo_file("../../components/latter_core/weak_link_policy.cpp");
    LATTER_CHECK(weak_link_cpp.find("[PROF:WIFI]") != std::string::npos);
    LATTER_CHECK(rt_cpp_pol.find("rs.nav.is_hibernating || rs.nav.is_restarting") != std::string::npos);
    LATTER_CHECK(rt_cpp_pol.find("rs.nav.is_restarting ||") != std::string::npos);
    LATTER_CHECK(rt_cpp_pol.find("nav.is_restarting = true;") != std::string::npos);

    // apply_wifi_power_policy() must never overwrite set_power_save_mode(base) while hp_held is true,
    // must synchronously re-apply WIFI_PS_NONE via wifi_sync_ps_none_now() after BT teardown / OTA,
    // must synchronously drop back to WIFI_PS_MIN_MODEM before cold BLE bring-up and while BLE is up,
    // and OtaHandshakeWakeGuard::poll() must invoke apply_policy() before wifi_power_ota_handshake_wake().
    LATTER_CHECK(radio_policy_h.find("if (base_changed && !st.hp_held)") != std::string::npos);
    LATTER_CHECK(radio_policy_h.find("else if (need_hw_sync || was_hp_held)") != std::string::npos);
    LATTER_CHECK(radio_policy_h.find("wifi_sync_ps_none_now();") != std::string::npos);
    LATTER_CHECK(radio_policy_h.find("wifi_high_tput_allowed(high_tput_needed, ble_up_now)") != std::string::npos);
    const size_t ble_en_block = radio_policy_h.find("if (want_ble && !ble_ctrl->is_active() && !ble_ctrl->is_failed())");
    const size_t drop_ps_pos = radio_policy_h.find(
        "apply_wifi_power_policy(wifi, false, display_power_state, /*force_ps_sync=*/true);", ble_en_block);
    const size_t ble_en_call = radio_policy_h.find("ble_ctrl->enable();", ble_en_block);
    LATTER_CHECK(ble_en_block != std::string::npos && drop_ps_pos != std::string::npos &&
                 ble_en_call != std::string::npos && drop_ps_pos < ble_en_call);
    const size_t poll_pos = radio_policy_h.find("if (saw_idle && !boost_active)");
    LATTER_CHECK(poll_pos != std::string::npos);
    const size_t apply_pos = radio_policy_h.find("if (apply_policy != nullptr) apply_policy();", poll_pos);
    const size_t wake_pos = radio_policy_h.find("wifi_power_ota_handshake_wake();", poll_pos);
    LATTER_CHECK(apply_pos != std::string::npos && wake_pos != std::string::npos && apply_pos < wake_pos);

    // Pre-OTA handshake wake guard: wakes modem/CPU/BLE on idle->active rising edge of ota_esphome,
    // ignores boot's initial active tick, clears + invalidates base on falling edge or 65 s cap,
    // stays safe across UINT32_MAX wrap, and hands off cleanly to wifi_power_ota_begin().
    {
      LATTER_CHECK(latter_core::kOtaHandshakeBoostCapMs >= 60000U);
      static bool s_mock_ota_loop_on = true;
      static int s_mock_policy_calls = 0;
      s_mock_ota_loop_on = true;
      s_mock_policy_calls = 0;
      auto &guard = latter_core::ota_handshake_wake();
      guard.bind(
          +[]() -> bool { return s_mock_ota_loop_on; },
          +[]() { ++s_mock_policy_calls; });

      // Boot tick while ota_esphome is active before ever disabling its loop must not false-trigger.
      LATTER_CHECK(!guard.poll(1000U));
      LATTER_CHECK(!guard.active(1000U) && s_mock_policy_calls == 0);

      // Arm once ota_esphome disables its idle loop.
      s_mock_ota_loop_on = false;
      LATTER_CHECK(!guard.poll(2000U));
      LATTER_CHECK(guard.saw_idle && !guard.active(2000U) && s_mock_policy_calls == 0);

      // Rising edge on TCP :3232 accept triggers immediate policy wake bounded by 65 s.
      s_mock_ota_loop_on = true;
      latter_core::wifi_power_state().base_valid = true;
      LATTER_CHECK(guard.poll(3000U));
      LATTER_CHECK(s_mock_policy_calls == 1);
      LATTER_CHECK(guard.active(3000U) &&
                   guard.active(3000U + latter_core::kOtaHandshakeBoostCapMs - 1U) &&
                   !guard.active(3000U + latter_core::kOtaHandshakeBoostCapMs));
      // Repeated ticks during the same handshake do not re-trigger.
      LATTER_CHECK(!guard.poll(4000U));
      LATTER_CHECK(s_mock_policy_calls == 1);

      // Falling edge (key probe / scanner disconnect): clears boost, forces base_valid=false, re-runs policy.
      s_mock_ota_loop_on = false;
      LATTER_CHECK(guard.poll(5000U));
      LATTER_CHECK(s_mock_policy_calls == 2);
      LATTER_CHECK(!guard.active(5000U) && !latter_core::wifi_power_state().base_valid && guard.saw_idle);
      LATTER_CHECK(!guard.poll(6000U));
      LATTER_CHECK(s_mock_policy_calls == 2);

      // Hard 65 s cap on a stalled half-open TCP connection: expires once and does not re-arm until idle.
      s_mock_ota_loop_on = true;
      latter_core::wifi_power_state().base_valid = true;
      LATTER_CHECK(guard.poll(10000U));
      LATTER_CHECK(s_mock_policy_calls == 3 && guard.active(10000U));
      LATTER_CHECK(guard.poll(10000U + latter_core::kOtaHandshakeBoostCapMs));
      LATTER_CHECK(s_mock_policy_calls == 4);
      LATTER_CHECK(!guard.active(10000U + latter_core::kOtaHandshakeBoostCapMs));
      LATTER_CHECK(!latter_core::wifi_power_state().base_valid);
      LATTER_CHECK(!guard.poll(10000U + latter_core::kOtaHandshakeBoostCapMs + 1000U));
      LATTER_CHECK(s_mock_policy_calls == 4);

      // UINT32_MAX rollover safety.
      s_mock_ota_loop_on = false;
      LATTER_CHECK(!guard.poll(0xFFFFE000U));
      s_mock_ota_loop_on = true;
      LATTER_CHECK(guard.poll(0xFFFFF000U));
      LATTER_CHECK(guard.active(0xFFFFFFFFU) && guard.active(0x00000000U));
      const uint32_t wrap_exp = static_cast<uint32_t>(0xFFFFF000U + latter_core::kOtaHandshakeBoostCapMs);
      LATTER_CHECK(!guard.active(wrap_exp));

      // Hand-off to wifi_power_ota_begin() clears handshake boost cleanly.
      latter_core::wifi_power_ota_begin();
      LATTER_CHECK(latter_core::wifi_power_state().ota_active && !guard.active(0xFFFFFFFFU));
      latter_core::wifi_power_ota_end();
      LATTER_CHECK(!latter_core::wifi_power_state().ota_active);
      guard.bind(nullptr, nullptr);

      // Structural wiring invariants in LatterRuntime (replaces LatterLoopProbe + power_policy.yaml).
      LATTER_CHECK(rt_cpp_pol.find("ota_handshake_wake().poll(") != std::string::npos);
      LATTER_CHECK(rt_h_pol.find("WiFiPowerSaveListener") != std::string::npos);
      LATTER_CHECK(rt_cpp_pol.find("add_power_save_listener(this)") != std::string::npos);
      LATTER_CHECK(rt_h_pol.find("handle_wifi_power_save_changed(mode)") != std::string::npos);
      LATTER_CHECK(rt_cpp_pol.find("ble_link_yield, weak_link);") != std::string::npos);
      LATTER_CHECK(rt_h_pol.find("is_in_loop_state()") != std::string::npos);
      LATTER_CHECK(rt_cpp_pol.find("const bool ota_hs_wake = ota_handshake_wake().active(now_p);") !=
                   std::string::npos);
      LATTER_CHECK(rt_cpp_pol.find("ota_hs_wake || beacon_yield_for_ha_sync(") != std::string::npos);
      LATTER_CHECK(rt_cpp_pol.find("rs.nav.ota_in_progress || ota_hs_wake") != std::string::npos);
      LATTER_CHECK(rt_cpp_pol.find("ota_hs_wake || ha_link_settling ||") != std::string::npos);
    }
  }

  // First-party LatterTouchscreen recovery policy & TouchControlBridge dispatch (replaces retired hal_panel_power touch helpers).
  {
    latter_core::TouchRecoveryPolicy pol{};
    LATTER_CHECK(!pol.should_attempt(true, 1000U));
    LATTER_CHECK(pol.should_attempt(true, 2000U));
    LATTER_CHECK(pol.attempts == 1U);
    LATTER_CHECK(!pol.should_attempt(true, 3200U));
    LATTER_CHECK(pol.should_attempt(true, 4100U));
    LATTER_CHECK(pol.attempts == 2U);
    LATTER_CHECK(!pol.should_attempt(true, 7000U));
    pol.reset();
    LATTER_CHECK(pol.attempts == 0U && !pol.should_attempt(false, 2500U));

    struct MockTouchCtrl final : public latter_core::hal::ITouchDriver {
      int slp{-1};
      uint32_t rec_ms{0U};
      int rst{0};
      const char *name() const noexcept override { return "mock_touch_ctrl"; }
      uint8_t max_points() const noexcept override { return 5U; }
      bool is_ready() const noexcept override { return true; }
      void pump() noexcept override {}
      void set_sleep_mode(bool s) noexcept override { slp = s ? 1 : 0; }
      void recover_if_failed(uint32_t ms) noexcept override { rec_ms = ms; }
      void prepare_for_restart() noexcept override { ++rst; }
      latter_core::TouchFrame last_frame() const noexcept override { return latter_core::TouchFrame{}; }
    };
    MockTouchCtrl mtc{};
    latter_core::hal::hal_registry().set_touch(&mtc);
    latter_core::hal_touch_set_sleep_mode(true);
    latter_core::hal_touch_recover_if_failed(2500U);
    latter_core::hal_touch_prepare_for_restart();
    LATTER_CHECK(mtc.slp == 1 && mtc.rec_ms == 2500U && mtc.rst == 1);
    latter_core::hal::hal_registry().set_touch(nullptr);
  }

  const std::string touch_eng_cpp = read_repo_file("../../components/latter_ui/touch_engine.cpp");
  const std::string touch_all_cpp = read_repo_glob("../../components/latter_ui", "touch_", ".cpp");
  const std::string touch_h = read_repo_file("../../include/hal_touch.h");
  const std::string touch_hal_cpp = read_repo_file("../../components/latter_core/touch_hal.cpp");
  const std::string rt_cpp = read_repo_glob("../../components/latter_core", "latter_runtime", ".cpp");
  const std::string pwr_cpp = read_repo_file("../../components/latter_core/pm_light_sleep.cpp");

  const auto on_up_pos = touch_eng_cpp.find("void TouchGestureEngine::on_touch_up(");
  LATTER_CHECK(on_up_pos != std::string::npos);
  LATTER_CHECK(touch_eng_cpp.substr(0, on_up_pos).find("restart_device()") == std::string::npos);
  LATTER_CHECK(touch_eng_cpp.substr(0, on_up_pos).find("handle_tap_system_tools_(") == std::string::npos);
  LATTER_CHECK(touch_all_cpp.find("restart_device()") != std::string::npos);

  LATTER_CHECK(touch_h.find("hal_touch_prepare_for_restart()") != std::string::npos);
  LATTER_CHECK(touch_h.find("hal_touch_recover_if_failed(") != std::string::npos);
  LATTER_CHECK(touch_h.find("hal_touch_set_sleep_mode(") != std::string::npos);
  LATTER_CHECK(touch_hal_cpp.find("is_known_focaltech_chip_id(") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("hal_touch_prepare_for_restart()") != std::string::npos);
  LATTER_CHECK(pwr_cpp.find("pm_wake_loop_from_isr") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("flush_persisted_prefs_if_dirty()") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("hal_touch_recover_if_failed(") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("hal_touch_set_sleep_mode(") != std::string::npos);
  LATTER_CHECK(touch_hal_cpp.find("ui_bridge().on_touch_frame(") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("emit_device_telemetry(") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("nav.is_hibernating") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("publish_device_telemetry") != std::string::npos);

  // Explicit driver-identity I2C guards, FocalTech 0x38 chip-ID filter, ImuPowerMode,
  // backlight en_inverted / custom callback, and #ifdef USE_WIFI guards.
  static_assert(latter_core::is_known_focaltech_chip_id(0x55));
  static_assert(latter_core::is_known_focaltech_chip_id(0x08));
  static_assert(latter_core::is_known_focaltech_chip_id(0x54));
  static_assert(latter_core::is_known_focaltech_chip_id(0x58));
  static_assert(latter_core::is_known_focaltech_chip_id(0x64));
  static_assert(!latter_core::is_known_focaltech_chip_id(0x00));  // PCA9554A
  static_assert(!latter_core::is_known_focaltech_chip_id(0xFF));  // PCA9554A / floating bus
  static_assert(!latter_core::is_known_focaltech_chip_id(0x18));  // AHT20 status
  static_assert(!latter_core::is_known_focaltech_chip_id(0x1C));  // AHT20 status
  static_assert(!latter_core::is_known_focaltech_chip_id(0xA3));

  static_assert(latter_core::qmi8658_ctrl7_for_power_mode(latter_core::ImuPowerMode::Off) == 0x00U);
  static_assert(latter_core::qmi8658_ctrl7_for_power_mode(latter_core::ImuPowerMode::AccelOnly) == 0x01U);
  static_assert(latter_core::qmi8658_ctrl7_for_power_mode(latter_core::ImuPowerMode::AccelAndGyro) == 0x03U);
  static_assert(latter_core::qmi8658_ctrl7_for_power_mode(latter_core::ImuPowerMode::WakeOnMotion) == 0x01U);

  static_assert(latter_core::hal_backlight_en_gpio_level(true, false) == 1);
  static_assert(latter_core::hal_backlight_en_gpio_level(false, false) == 0);
  static_assert(latter_core::hal_backlight_en_gpio_level(true, true) == 0);
  static_assert(latter_core::hal_backlight_en_gpio_level(false, true) == 1);
  LATTER_CHECK(latter_core::hal_backlight_float_to_pct(0.0f) == 0U);
  LATTER_CHECK(latter_core::hal_backlight_float_to_pct(0.004f) == 1U);
  LATTER_CHECK(latter_core::hal_backlight_float_to_pct(0.75f) == 75U);
  LATTER_CHECK(latter_core::hal_backlight_float_to_pct(1.0f) == 100U);

  {
    // Custom I2C-expander backlight path: must compile for display drivers without set_brightness().
    struct MockNoBrightnessDisplay {};
    MockNoBrightnessDisplay mock_disp{};
    static int s_last_custom_bl = -1;
    static int s_custom_bl_calls = 0;
    s_last_custom_bl = -1;
    s_custom_bl_calls = 0;
    auto &rs = latter_core::runtime_state();
    auto prev_cb = rs.hw_set_backlight_level;
    rs.hw_set_backlight_level = +[](uint8_t pct) {
      s_last_custom_bl = static_cast<int>(pct);
      ++s_custom_bl_calls;
    };
    latter_core::hal_set_display_brightness_impl<true>(&mock_disp, 0.75f);
    LATTER_CHECK(s_custom_bl_calls == 1 && s_last_custom_bl == 75);
    latter_core::hal_set_display_brightness_impl<true>(&mock_disp, 0.0f);
    LATTER_CHECK(s_custom_bl_calls == 2 && s_last_custom_bl == 0);
    rs.hw_set_backlight_level = prev_cb;
  }

  const std::string audio_cpp = read_repo_file("../../components/latter_core/audio_es8311.cpp");
  const std::string imu_cpp = read_repo_file("../../components/latter_core/imu_qmi8658.cpp");
  const std::string pmu_cpp = read_repo_file("../../components/latter_core/power_battery.cpp");
  const std::string radio_h = read_repo_file("../../include/hal_radio_policy.h");
  const std::string weak_cpp = read_repo_file("../../components/latter_core/weak_link_policy.cpp");
  const std::string b216_yaml = read_repo_file("../../boards/waveshare_s3_216.yaml");
  const std::string chip_p4_yaml = read_repo_file("../../modules/hal/chip_esp32p4.yaml");
  const std::string radio_c6_yaml = read_repo_file("../../modules/hal/radio_esp32c6_sdio.yaml");
  const std::string imu_yaml = read_repo_file("../../modules/hal/imu_qmi8658.yaml");

  LATTER_CHECK(audio_cpp.find("#if LATTER_DRV_CODEC_ES8311") != std::string::npos);
  LATTER_CHECK(audio_cpp.find("#if LATTER_DRV_CODEC_ES7210") != std::string::npos);
  LATTER_CHECK(audio_cpp.find("hal_power_down_audio_and_imu_for_hibernate") == std::string::npos);
  LATTER_CHECK(imu_cpp.find("#if LATTER_DRV_IMU_QMI8658") != std::string::npos);
  LATTER_CHECK(pmu_cpp.find("LATTER_DRV_PMU_AXP2101") != std::string::npos);
  LATTER_CHECK(pmu_cpp.find("LATTER_DRV_RTC_PCF85063") != std::string::npos);
  LATTER_CHECK(b216_yaml.find("touch_ft5x06") == std::string::npos);
  LATTER_CHECK(radio_h.find("#ifdef USE_WIFI") != std::string::npos);
  LATTER_CHECK(weak_cpp.find("#if defined(USE_ESP32) && defined(USE_WIFI)") != std::string::npos);
  LATTER_CHECK(chip_p4_yaml.find("esp32_hosted:") == std::string::npos);
  LATTER_CHECK(radio_c6_yaml.find("esp32_hosted:") != std::string::npos);
  LATTER_CHECK(imu_yaml.find("latter_ui::") == std::string::npos);
  LATTER_CHECK(imu_yaml.find("coin_state") == std::string::npos);
  LATTER_CHECK(rt_cpp.find("ImuPowerMode::WakeOnMotion") != std::string::npos);

  // Single-owner DAC output volume, audio hardware arbiter & zero announcement_mixing_input ducking invariants
  const std::string audio_pipe_yaml = read_repo_file("../../modules/audio_pipeline.yaml");
  const std::string va_yaml = read_repo_file("../../modules/voice_assistant.yaml");
  const std::string disp_pipe_yaml = read_repo_file("../../modules/display_pipeline.yaml");
  const std::string audio_sess_cpp = read_repo_file("../../components/latter_core/audio_session.cpp");
  auto count_substr = [](const std::string &hay, const std::string &needle) -> size_t {
    size_t count = 0;
    size_t pos = 0;
    while ((pos = hay.find(needle, pos)) != std::string::npos) {
      ++count;
      pos += needle.size();
    }
    return count;
  };
  LATTER_CHECK(count_substr(audio_pipe_yaml, "physical_speaker).set_volume(") == 0U);
  LATTER_CHECK(count_substr(va_yaml, "physical_speaker).set_volume(") == 0U);
  LATTER_CHECK(count_substr(rt_cpp, "phys_spk_.set_volume_fn(") == 1U);
  LATTER_CHECK(rt_cpp.find("resolve_output_dac_volume(") != std::string::npos);
  LATTER_CHECK(audio_pipe_yaml.find("safe_media_dac_volume") == std::string::npos);
  LATTER_CHECK(rt_cpp.find("safe_media_dac_volume") == std::string::npos);
  LATTER_CHECK(va_yaml.find("safe_media_dac_volume") == std::string::npos);
  LATTER_CHECK(rt_cpp.find("sync_output_volume") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("begin_va_tts_response") != std::string::npos);
  for (const std::string *mod : {&audio_pipe_yaml, &va_yaml}) {
    LATTER_CHECK(mod->find("mixer_speaker.apply_ducking:") == std::string::npos);
  }
  // Single-owner audio hardware invariants inside LatterRuntime
  LATTER_CHECK(rt_cpp.find("resolve_audio_hw_state(") != std::string::npos);
  LATTER_CHECK(count_substr(rt_cpp, "hal_audio_codec().set_dac_mute(") <= 3U);
  LATTER_CHECK(count_substr(audio_pipe_yaml, "hal_set_dac_mute") == 0U);
  LATTER_CHECK(count_substr(va_yaml, "hal_set_dac_mute") == 0U);
  LATTER_CHECK(count_substr(audio_pipe_yaml, "speaker_enable") == 0U);
  LATTER_CHECK(count_substr(va_yaml, "speaker_enable") == 0U);
  LATTER_CHECK(count_substr(rt_cpp, "hal_audio_codec().set_standby(") == 1U);
  LATTER_CHECK(count_substr(audio_pipe_yaml, "hal_set_audio_codecs_standby") == 0U);
  LATTER_CHECK(count_substr(va_yaml, "hal_set_audio_codecs_standby") == 0U);
  LATTER_CHECK(count_substr(audio_pipe_yaml, "latter_mic).set_mute_state(") == 0U);
  LATTER_CHECK(count_substr(va_yaml, "latter_mic).set_mute_state(") == 0U);
  LATTER_CHECK(count_substr(audio_pipe_yaml, "apply_ducking") == 0U);
  LATTER_CHECK(count_substr(va_yaml, "apply_ducking") == 0U);
  LATTER_CHECK(count_substr(va_yaml, "screen_is_off_standby() =") == 0U);
  LATTER_CHECK(count_substr(disp_pipe_yaml, "sync_wake_word") == 0U);
  LATTER_CHECK(rt_cpp.find("audio-file://sound_doorbell") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("audio-file://sound_intercom") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("SoundStage::ChimeIntercomGap") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("LatterRuntime::stop_alert_chime(") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("this->step_sound_fsm_(::esphome::millis())") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("this->step_audio_hw_fsm_(::esphome::millis())") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("this->step_va_drain_fsm_(::esphome::millis())") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("this->step_va_flow_fsm_(::esphome::millis())") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("this->step_power_fsm_(::esphome::millis())") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("monotonic_elapsed_ms(now_ms, this->sound_stage_ms_)") != std::string::npos);

  // Wrap-safe monotonic elapsed duration & stale-loop-timestamp underflow protection
  {
    static_assert(latter_core::monotonic_elapsed_ms(1050U, 1000U) == 50U);
    static_assert(latter_core::monotonic_elapsed_ms(1000U, 1000U) == 0U);
    // Stale cached loop timestamp trailing a fresher FSM continuation millis() must clamp to 0 (never 0xFFFFFFFF)
    static_assert(latter_core::monotonic_elapsed_ms(1000U, 1001U) == 0U);
    static_assert(latter_core::monotonic_elapsed_ms(1000U, 1050U) == 0U);
    // 49.7-day uint32_t wraparound stays exact in both directions
    static_assert(latter_core::monotonic_elapsed_ms(10U, 0xFFFFFFF0U) == 26U);
    static_assert(latter_core::monotonic_elapsed_ms(0xFFFFFFF0U, 10U) == 0U);

    uint32_t anchor = 1005U;
    LATTER_CHECK(!latter_core::poll_anchored_tick(anchor, 1000U, 200U));
    LATTER_CHECK(anchor == 1005U);
    LATTER_CHECK(latter_core::poll_anchored_tick(anchor, 1205U, 200U));
    LATTER_CHECK(anchor == 1205U);
    LATTER_CHECK(latter_core::is_inflight_download_busy("http://x", 1005U, 1000U, 15000U));

    latter_core::MwwStartGuard mww_g{};
    mww_g.note_started(1005U);
    LATTER_CHECK(!mww_g.can_start(false, 1000U));
    LATTER_CHECK(mww_g.can_start(false, 1505U));

    auto &arb = latter_core::audio_arbitrator();
    arb.reset();
    arb.arm_echo_gate(1005U, 1500U);
    latter_core::AudioArbitratorInputs in_busy{};
    in_busy.snd_has_buffered = true;
    const auto stale_act = arb.step(1000U, in_busy);
    LATTER_CHECK(!stale_act.mute_speaker_path && !stale_act.unmute_mic);
    LATTER_CHECK(arb.echo_stage() == latter_core::EchoGateStage::DrainSources);
    arb.reset();
  }
  LATTER_CHECK(rt_cpp.find("audio-file://sound_timer") != std::string::npos);
  LATTER_CHECK(rt_cpp.find("LatterRuntime::start_dictation(") != std::string::npos);
  const size_t step1s_pos = audio_sess_cpp.find("Audio1sSupervisorController::step_1s(");
  LATTER_CHECK(step1s_pos != std::string::npos);
  LATTER_CHECK(audio_sess_cpp.find("should_wake_word_run(now_ms, hw)", step1s_pos) != std::string::npos);
  const std::string audio_hal_es7210_yaml = read_repo_file("../../modules/hal/audio_es8311_es7210_duplex.yaml");
  const std::string audio_hal_es8311_yaml = read_repo_file("../../modules/hal/audio_es8311_duplex.yaml");
  LATTER_CHECK(audio_hal_es7210_yaml.find("id: i2s_shared_bus") != std::string::npos);
  LATTER_CHECK(audio_hal_es8311_yaml.find("id: i2s_shared_bus") != std::string::npos);
  LATTER_CHECK(audio_cpp.find("hal_set_i2s_clock_pins_low_emi(") != std::string::npos);
  LATTER_CHECK(audio_cpp.find("hal_configure_es8311_soft_ramp(") != std::string::npos);
  LATTER_CHECK(audio_pipe_yaml.find("audio_dac_vol_min: \"48%\"") != std::string::npos);
  LATTER_CHECK(audio_pipe_yaml.find("audio_dac_vol_max: \"80%\"") != std::string::npos);
  LATTER_CHECK(count_substr(audio_pipe_yaml, "volume_min: ${audio_dac_vol_min}") == 2U);
  LATTER_CHECK(count_substr(audio_pipe_yaml, "volume_max: ${audio_dac_vol_max}") == 2U);
  LATTER_CHECK(audio_pipe_yaml.find("volume_initial: 100%") == std::string::npos);
  LATTER_CHECK(rt_cpp.find("cam_listen_active()") != std::string::npos);
  LATTER_CHECK(audio_cpp.find("GPIO_DRIVE_CAP_0") != std::string::npos);
  LATTER_CHECK(audio_cpp.find("esp_rom_gpio_connect_out_signal") != std::string::npos);
  LATTER_CHECK(audio_cpp.find("SIG_GPIO_OUT_IDX") != std::string::npos);
  LATTER_CHECK(audio_cpp.find("mck_out_sig") != std::string::npos);
  LATTER_CHECK(audio_cpp.find("i2s_ll_tx_disable_clock") == std::string::npos);
  LATTER_CHECK(audio_cpp.find("i2s_ll_rx_disable_clock") == std::string::npos);
  LATTER_CHECK(rt_cpp.find("!audio_codec_wake_retry_pending()") != std::string::npos);
  const size_t ss_mp_pos = audio_pipe_yaml.find("id: sendspin_group_media_player");
  const size_t local_mp_pos = audio_pipe_yaml.find("id: latter_media_player", ss_mp_pos);
  LATTER_CHECK(ss_mp_pos != std::string::npos && local_mp_pos != std::string::npos);
  const std::string ss_block = audio_pipe_yaml.substr(ss_mp_pos, local_mp_pos - ss_mp_pos);
  LATTER_CHECK(ss_block.find("if (id(mww).is_running())") == std::string::npos);
  LATTER_CHECK(ss_block.find("on_sendspin_group_state()") != std::string::npos);
}

void test_phase1_boot_wake_hibernate_and_ble_roaming() {
  LATTER_CHECK(LATTER_CORE_REV == 2026123008L);
  LATTER_CHECK(latter_core::kHibernateSnapshotVersion == 2U);

  latter_core::reset_hibernate_snapshot_for_test();
  latter_core::reset_all_proto_rev_guards();
  latter_core::area_ctx_state() = latter_core::AreaContextState{};
  latter_core::weather_state() = latter_core::WeatherState{};
  latter_core::shortcuts_state() = latter_core::ShortcutsState{};
  latter_core::runtime_state().area = latter_core::AreaRuntimeState{};
  latter_core::persisted_prefs() = latter_core::PersistedDevicePrefs{};

  LATTER_CHECK(!latter_core::load_hibernate_snapshot_if_cold());
  LATTER_CHECK(!latter_core::shortcuts_state().dock_configured);
  LATTER_CHECK(latter_core::weather_state().condition.empty());

  latter_core::area_ctx_state().telemetry_epoch = 42U;
  latter_core::area_ctx_state().telemetry_rev = 9U;
  latter_core::area_ctx_state().media_epoch = 42U;
  latter_core::area_ctx_state().media_rev = 9U;
  latter_core::area_ctx_state().area_name = "Primary Suite";
  latter_core::area_ctx_state().wallpaper_url = std::string(latter_core::kDayNightSkyWallpaperUrl);
  latter_core::weather_state().epoch = 42U;
  latter_core::weather_state().rev = 5U;
  latter_core::weather_state().condition = "partlycloudy";
  latter_core::weather_state().temperature = 68.5f;
  latter_core::weather_state().sun_state = "below_horizon";

  auto &sc_save = latter_core::shortcuts_state();
  sc_save.epoch = 42U;
  sc_save.rev = 3U;
  sc_save.dock_configured = true;
  sc_save.live_received = true;
  sc_save.dock_items.push_back(latter_core::ShortcutItem{
      latter_core::ShortcutKind::ROUTE, latter_core::RouteId::APP_PINNED, "app:pinned", "", "Pinned", "", false, -1});
  sc_save.dock_items.push_back(latter_core::ShortcutItem{
      latter_core::ShortcutKind::ENTITY, latter_core::RouteId::NONE, "light.desk_lamp", "toggle",
      "Desk Lamp", "mdi:desk-lamp", true, 1});
  sc_save.pinned_items.push_back(latter_core::ShortcutItem{
      latter_core::ShortcutKind::ENTITY, latter_core::RouteId::NONE, "switch.fan", "toggle",
      "Fan", "mdi:fan", false, 0});
  const latter_core::SnapshotTimezoneInfo kPstTz{
      28800, 25200, {7200, 0, 1U, 3U, 2U, 0U}, {7200, 0, 1U, 11U, 1U, 0U}, "PST8PDT,M3.2.0,M11.1.0"};
  LATTER_CHECK(latter_core::save_hibernate_snapshot(&kPstTz));

  latter_core::area_ctx_state() = latter_core::AreaContextState{};
  latter_core::weather_state() = latter_core::WeatherState{};
  latter_core::shortcuts_state() = latter_core::ShortcutsState{};
  latter_core::runtime_state().area = latter_core::AreaRuntimeState{};
  latter_core::persisted_prefs() = latter_core::PersistedDevicePrefs{};
  latter_core::device_prefs_state() = latter_core::DevicePrefsState{};
  latter_core::hydrated_timezone_state() = latter_core::HydratedTimezoneState{};

  LATTER_CHECK(latter_core::load_hibernate_snapshot_if_cold());
  LATTER_CHECK(latter_core::hydrated_timezone_state().has_value);
  LATTER_CHECK(latter_core::hydrated_timezone_state().tz == kPstTz);
  LATTER_CHECK(latter_core::shortcuts_state().dock_configured);
  LATTER_CHECK(latter_core::shortcuts_state().dock_items.size() == 2U);
  LATTER_CHECK(latter_core::shortcuts_state().dock_items[1].target == "light.desk_lamp");
  LATTER_CHECK(latter_core::shortcuts_state().dock_items[1].confirm);
  // Additive-only cold boot (D-085): entity shortcuts unpack neutral (-1), never stale ON/OFF.
  LATTER_CHECK(latter_core::shortcuts_state().dock_items[1].state == -1);
  LATTER_CHECK(latter_core::shortcuts_state().pinned_items.size() == 1U);
  LATTER_CHECK(latter_core::shortcuts_state().pinned_items[0].state == -1);
  LATTER_CHECK(latter_core::area_ctx_state().area_name == "Primary Suite");
  LATTER_CHECK(latter_core::is_day_night_sky_wallpaper_url(latter_core::area_ctx_state().wallpaper_url));
  // Additive-only cold boot (D-085): volatile weather/temp/sun never hydrate from snapshot.
  LATTER_CHECK(latter_core::weather_state().condition.empty());
  LATTER_CHECK(std::isnan(latter_core::weather_state().temperature));
  LATTER_CHECK(latter_core::weather_state().sun_state.empty());
  LATTER_CHECK(latter_core::area_ctx_state().telemetry_epoch == 0U && latter_core::area_ctx_state().telemetry_rev == 0U);
  LATTER_CHECK(latter_core::weather_state().epoch == 0U && latter_core::weather_state().rev == 0U);
  LATTER_CHECK(latter_core::shortcuts_state().epoch == 0U && latter_core::shortcuts_state().rev == 0U);

  latter_core::shortcuts_state().live_received = true;
  latter_core::shortcuts_state().dock_items.clear();
  latter_core::area_ctx_state().area_name = "Office";
  latter_core::area_ctx_state().telemetry_epoch = 1U;
  latter_core::area_ctx_state().telemetry_rev = 1U;
  latter_core::area_ctx_state().media_epoch = 1U;
  latter_core::area_ctx_state().media_rev = 1U;
  latter_core::area_ctx_state().wallpaper_url.clear();
  LATTER_CHECK(latter_core::load_hibernate_snapshot_if_cold());
  LATTER_CHECK(latter_core::shortcuts_state().dock_items.empty());
  LATTER_CHECK(latter_core::area_ctx_state().area_name == "Office");
  LATTER_CHECK(latter_core::area_ctx_state().wallpaper_url.empty());

  latter_core::area_ctx_state() = latter_core::AreaContextState{};
  latter_core::weather_state() = latter_core::WeatherState{};
  latter_core::shortcuts_state() = latter_core::ShortcutsState{};
  LATTER_CHECK(latter_core::load_hibernate_snapshot_if_cold());

  LATTER_CHECK(latter_core::parse_proto_area_telemetry_payload(
      build_proto_kv_packet(1, 1, {{"area_id", "kitchen"}, {"area_name", "Kitchen"}, {"covers_open", "3"}})));
  LATTER_CHECK(latter_core::area_ctx_state().area_name == "Kitchen" && latter_core::area_ctx_state().covers_open == 3);
  LATTER_CHECK(latter_core::parse_proto_device_media_urls_payload(build_proto_json_packet(1, 1, "{}")));
  LATTER_CHECK(latter_core::area_ctx_state().wallpaper_url.empty());

  LATTER_CHECK(latter_core::parse_proto_weather_payload(
      build_proto_kv_packet(1, 1, {{"condition", "rainy"}, {"temperature", "59.0"}, {"sun_state", "above_horizon"}})));
  LATTER_CHECK(latter_core::weather_state().condition == "rainy");

  latter_core::area_ctx_state().area_name = std::string(80, 'y');
  latter_core::area_ctx_state().wallpaper_url = "http://ha.local/api/latter/wallpaper/1";
  const latter_core::SnapshotTimezoneInfo kEstTz{
      18000, 14400, {7200, 0, 1U, 3U, 2U, 0U}, {7200, 0, 1U, 11U, 1U, 0U}, "EST5EDT,M3.2.0,M11.1.0"};
  LATTER_CHECK(latter_core::save_hibernate_snapshot(&kEstTz));
  latter_core::area_ctx_state() = latter_core::AreaContextState{};
  latter_core::weather_state() = latter_core::WeatherState{};
  LATTER_CHECK(latter_core::load_hibernate_snapshot_if_cold());
  LATTER_CHECK(latter_core::area_ctx_state().area_name.size() == 47U);
  LATTER_CHECK(latter_core::area_ctx_state().wallpaper_url.empty());
  LATTER_CHECK(latter_core::weather_state().sun_state.empty());

  const std::string rt_cpp_hb = read_repo_glob("../../components/latter_core", "latter_runtime", ".cpp");
  LATTER_CHECK(rt_cpp_hb.find("save_hibernate_snapshot();") != std::string::npos);
  LATTER_CHECK(rt_cpp_hb.find("reconcile_bedtime_schedule_hour(") != std::string::npos);
  LATTER_CHECK(rt_cpp_hb.find("bedtime_schedule_tracker().evaluate_hour(") == std::string::npos);

  // HibernateSnapshot v4: cold-boot Remote & Cameras dock hydration, offline re-hibernate
  // preservation, live override, hash-deduped writes, and debounced flush.
  {
    latter_core::reset_hibernate_snapshot_for_test();
    latter_core::reset_runtime_state();
    auto &ac = latter_core::area_ctx_state();
    auto &cs = latter_core::cameras_state();
    auto &rem = latter_core::remote_state();
    auto &sc = latter_core::shortcuts_state();
    ac.telemetry_epoch = 5U;
    ac.telemetry_rev = 1U;
    cs.catalog_epoch = 5U;
    cs.catalog_rev = 1U;
    cs.records = {latter_core::CameraRecord{"camera.front_door", "Front Door", "", 1U, ""}};
    rem.catalog_epoch = 5U;
    rem.catalog_rev = 1U;
    rem.configured_count = 1;
    rem.catalog_slots = {latter_core::RemoteSlotItem{"remote.apple_tv", "Apple TV", true}};
    latter_core::remote_slots() = rem.catalog_slots;
    sc.epoch = 5U;
    sc.rev = 1U;
    sc.dock_configured = true;
    sc.live_received = true;
    sc.dock_items.push_back(latter_core::ShortcutItem{
        latter_core::ShortcutKind::ROUTE, latter_core::RouteId::APP_REMOTE, "app:remote", "", "Remote", "", false, -1});
    sc.dock_items.push_back(latter_core::ShortcutItem{
        latter_core::ShortcutKind::ROUTE, latter_core::RouteId::APP_CAMERAS, "app:cameras", "", "Cameras", "", false, -1});

    bool wrote_first = false;
    LATTER_CHECK(latter_core::save_hibernate_snapshot(&kPstTz, &wrote_first));
    LATTER_CHECK(wrote_first);
    const uint32_t writes_after_first = latter_core::hibernate_snapshot_sync_state().write_count;
    bool wrote_dup = true;
    LATTER_CHECK(latter_core::save_hibernate_snapshot(&kPstTz, &wrote_dup));
    LATTER_CHECK(!wrote_dup);
    LATTER_CHECK(latter_core::hibernate_snapshot_sync_state().write_count == writes_after_first);

    auto simulate_cold_reboot = []() {
      latter_core::area_ctx_state() = latter_core::AreaContextState{};
      latter_core::home_hub_state() = latter_core::HomeHubState{};
      latter_core::cameras_state() = latter_core::CamerasState{};
      latter_core::remote_state() = latter_core::RemoteState{};
      latter_core::shortcuts_state() = latter_core::ShortcutsState{};
      latter_core::runtime_state().area = latter_core::AreaRuntimeState{};
      latter_core::runtime_state().remote = latter_core::RemoteRuntimeState{};
      latter_core::hibernate_snapshot_sync_state() = latter_core::HibernateSnapshotSyncState{};
      latter_core::hydrated_timezone_state() = latter_core::HydratedTimezoneState{};
      latter_core::reset_all_proto_rev_guards();
    };

    // Cold boot hydrates has_remote & has_cameras immediately before HA connects
    simulate_cold_reboot();
    LATTER_CHECK(!latter_core::has_effective_remote_available());
    LATTER_CHECK(!latter_core::has_effective_cameras_available());
    LATTER_CHECK(latter_core::load_hibernate_snapshot_if_cold());
    LATTER_CHECK(latter_core::has_effective_remote_available());
    LATTER_CHECK(latter_core::has_effective_cameras_available());
    latter_core::ShortcutItem cold_dock[latter_core::kMaxEffectiveDockItems]{};
    const int cold_cnt = latter_core::collect_effective_dock_items(cold_dock, latter_core::kMaxEffectiveDockItems);
    LATTER_CHECK(cold_cnt == 3);
    LATTER_CHECK(cold_dock[0].route_id == latter_core::RouteId::APP_REMOTE);
    LATTER_CHECK(cold_dock[1].route_id == latter_core::RouteId::APP_CAMERAS);
    LATTER_CHECK(cold_dock[2].route_id == latter_core::RouteId::SETTINGS_ROOT);

    // Offline wake -> re-hibernate preserves cold hints while epoch == 0 (and dedups NVS write)
    bool wrote_offline = true;
    LATTER_CHECK(latter_core::save_hibernate_snapshot(nullptr, &wrote_offline));
    LATTER_CHECK(!wrote_offline);
    simulate_cold_reboot();
    LATTER_CHECK(latter_core::load_hibernate_snapshot_if_cold());
    LATTER_CHECK(latter_core::hydrated_timezone_state().has_value);
    LATTER_CHECK(latter_core::hydrated_timezone_state().tz == kPstTz);
    LATTER_CHECK(latter_core::has_effective_remote_available());
    LATTER_CHECK(latter_core::has_effective_cameras_available());

    // Live empty remote_catalog & cameras_catalog immediately clear cold hints
    LATTER_CHECK(latter_core::parse_proto_remote_catalog_payload(build_proto_json_packet(
        9, 1, R"({"chunk_index":0,"chunk_count":1,"total_count":0,"slots_meta":[]})")));
    latter_core::remote_slots() = latter_core::remote_state().catalog_slots;
    LATTER_CHECK(!latter_core::has_effective_remote_available());

    LATTER_CHECK(latter_core::parse_proto_cameras_catalog_payload(build_proto_json_packet(
        9, 1, R"({"chunk_index":0,"chunk_count":1,"cameras_summary":[]})")));
    LATTER_CHECK(!latter_core::has_effective_cameras_available());

    // Debounced flush writes once after 10s debounce
    latter_core::schedule_hibernate_snapshot_save(1000U);
    LATTER_CHECK(!latter_core::tick_hibernate_snapshot_flush(10999U, 10000U));
    LATTER_CHECK(latter_core::tick_hibernate_snapshot_flush(11000U, 10000U));
    LATTER_CHECK(!latter_core::tick_hibernate_snapshot_flush(25000U, 10000U));
    latter_core::reset_hibernate_snapshot_for_test();
  }

  {
    latter_core::PersistedDevicePrefs p_wall{};
    latter_core::seed_hardware_sleep_defaults_for_traits(p_wall, true, false, false, false);
    LATTER_CHECK(std::string_view(latter_core::pref_wake_word_mode_cstr(p_wall)) == "Always On");
    LATTER_CHECK(std::string_view(latter_core::pref_screensaver_mode_cstr(p_wall)) == "Never");
    LATTER_CHECK(std::string_view(latter_core::pref_ble_beacon_mode_cstr(p_wall)) == "Handheld Only");
    LATTER_CHECK(std::string_view(latter_core::pref_clock_face_cstr(p_wall)) == "Minimal Digital");
    LATTER_CHECK(p_wall.day_brightness_pct() == 80U && p_wall.night_brightness_pct() == 20U &&
                 p_wall.manual_brightness_pct() == 70U && p_wall.bedtime_brightness_pct() == 5U);

    latter_core::PersistedDevicePrefs p_pocket{};
    latter_core::seed_hardware_sleep_defaults_for_traits(p_pocket, false, false, true, true);
    LATTER_CHECK(std::string_view(latter_core::pref_wake_word_mode_cstr(p_pocket)) == "Docked Only");
    LATTER_CHECK(std::string_view(latter_core::pref_screensaver_mode_cstr(p_pocket)) == "Docked Only");
    LATTER_CHECK(std::string_view(latter_core::pref_clock_face_cstr(p_pocket)) == "Minimal Digital");

    latter_core::PersistedDevicePrefs p_wear{};
    latter_core::seed_hardware_sleep_defaults_for_traits(p_wear, false, true, false, true);
    LATTER_CHECK(std::string_view(latter_core::pref_tap_to_wake_cstr(p_wear)) == "Double Tap");
    LATTER_CHECK(p_wear.day_brightness_pct() == 70U && p_wear.night_brightness_pct() == 15U &&
                 p_wear.bedtime_brightness_pct() == 5U);
    LATTER_CHECK(std::string_view(latter_core::pref_clock_face_cstr(p_wear)) == "Minimal Digital");

    latter_core::PersistedDevicePrefs p_hand{};
    latter_core::seed_hardware_sleep_defaults_for_traits(p_hand, false, false, false, true);
    LATTER_CHECK(std::string_view(latter_core::pref_battery_hibernate_timeout_cstr(p_hand)) == "30 min");
    LATTER_CHECK(std::string_view(latter_core::pref_clock_face_cstr(p_hand)) == "Minimal Digital");
  }

  auto &prefs = latter_core::persisted_prefs();
  prefs = latter_core::PersistedDevicePrefs{};
  latter_core::seed_hardware_sleep_defaults(prefs);
#if LATTER_HAS_BATTERY && !LATTER_IS_STATIONARY
  LATTER_CHECK(prefs.ble_beacon_mode == 1U);
  LATTER_CHECK(std::string_view(latter_core::pref_ble_beacon_mode_cstr(prefs)) == "Handheld + Screen Off");
#else
  LATTER_CHECK(prefs.ble_beacon_mode == 0U);
  LATTER_CHECK(std::string_view(latter_core::pref_ble_beacon_mode_cstr(prefs)) == "Handheld Only");
#endif

  prefs.ble_beacon_mode = 1U;
  latter_core::PrefMask chg{};
  uint32_t eff = 0U;
  LATTER_CHECK(latter_core::set_pref_by_key_str(
      prefs, latter_core::PrefKey::BLE_BEACON_MODE, "Handheld Only", chg, eff));
  LATTER_CHECK(prefs.ble_beacon_mode == 0U);
  LATTER_CHECK((chg & latter_core::pref_key_bit(latter_core::PrefKey::BLE_BEACON_MODE)).any());
  LATTER_CHECK((eff & latter_core::kPrefEffectPowerPolicy) != 0U);

  MockRpcOutbox roam_outbox{};
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&roam_outbox);
  latter_core::link_state().ha_connected = true;
  prefs.dirty_mask = 0ULL;
  eff = 0U;
  LATTER_CHECK(latter_core::record_local_pref_edit(
      latter_core::PrefKey::BLE_BEACON_MODE, "Handheld + Screen Off", 3000U, eff));
  reset_test_rpc_outbox();
  std::string combined_rpc;
  for (const auto &chunk : roam_outbox.published) combined_rpc += chunk;
  LATTER_CHECK(combined_rpc.find(R"(\"ble_beacon_mode\":\"Handheld + Screen Off\")") != std::string::npos);

  MockBleCtrl ble{};
  MockWifiCtrl wifi{};

  latter_core::evaluate_radio_policy(
      &ble, &wifi, true, true, 0, false, false, false, 0, true, 7000U, true, false, false);
  LATTER_CHECK(ble.is_active() && !ble.is_paused() && ble.is_transport_up());

  latter_core::evaluate_radio_policy(
      &ble, &wifi, true, true, 0, false, false, false, 0, true, 7500U, true, true, false);
  LATTER_CHECK(!ble.is_active() && ble.is_paused() && ble.is_transport_up());

  latter_core::evaluate_radio_policy(
      &ble, &wifi, true, true, 0, false, false, false, 0, true, 8000U, true, false, false);
  LATTER_CHECK(ble.is_active() && !ble.is_paused() && ble.is_transport_up());

#if LATTER_HAS_BATTERY
  latter_core::evaluate_radio_policy(
      &ble, &wifi, true, true, 0, false, false, false, 2, false, 9000U, true, false, false);
#if LATTER_CHIP_P4
  LATTER_CHECK(!ble.is_active() && ble.is_paused() && ble.is_transport_up());
#else
  LATTER_CHECK(!ble.is_active() && !ble.is_paused() && !ble.is_transport_up());
#endif

#if !LATTER_IS_STATIONARY
  // Docked on USB in "Handheld Only" (beacon_mode == 0) runs the 20 s dock-settle window first,
  // then tears down BT so ESP-IDF coex releases WIFI_PS_MIN_MODEM; "Always" (beacon_mode == 2)
  // keeps BLE active on USB continuously.
  latter_core::evaluate_radio_policy(
      &ble, &wifi, true, true, 0, true, false, false, 2, false, 9250U, true, false, false);
  LATTER_CHECK(ble.is_active() && !ble.is_paused() && ble.is_transport_up());
  latter_core::evaluate_radio_policy(
      &ble, &wifi, true, true, 0, true, false, false, 2, false, 29250U, true, false, false);
  LATTER_CHECK(!ble.is_active() && !ble.is_paused() && !ble.is_transport_up());

  latter_core::evaluate_radio_policy(
      &ble, &wifi, true, true, 2, true, false, false, 2, false, 29325U, true, false, false);
  LATTER_CHECK(ble.is_active() && !ble.is_paused() && ble.is_transport_up());
#else
  latter_core::evaluate_radio_policy(
      &ble, &wifi, true, true, 0, true, false, false, 2, false, 29250U, true, false, false);
  LATTER_CHECK(ble.is_active() && !ble.is_paused() && ble.is_transport_up());
#endif

  latter_core::evaluate_radio_policy(
      &ble, &wifi, true, true, 0, false, false, false, 2, false, 29400U, true, false, false);
#if LATTER_CHIP_P4
  LATTER_CHECK(!ble.is_active() && ble.is_paused() && ble.is_transport_up());
#else
  LATTER_CHECK(!ble.is_active() && !ble.is_paused() && !ble.is_transport_up());
#endif

  latter_core::evaluate_radio_policy(
      &ble, &wifi, true, true, 1, false, false, false, 2, false, 29500U, true, false, false);
  LATTER_CHECK(ble.is_active() && !ble.is_paused() && ble.is_transport_up());
#endif

  latter_core::evaluate_radio_policy(
      &ble, &wifi, true, true, 2, true, false, false, 0, true, 30250U, true, true, false);
  LATTER_CHECK(!ble.is_active() && ble.is_paused());
  latter_core::evaluate_radio_policy(
      &ble, &wifi, true, false, 2, true, false, false, 0, true, 30500U, true, false, false);
  LATTER_CHECK(!ble.is_active() && !ble.is_paused() && !ble.is_transport_up());

  latter_core::evaluate_radio_policy(
      &ble, &wifi, true, true, 1, false, false, false, 2, false, 31000U, true, false, false);
  LATTER_CHECK(ble.is_active());
  latter_core::evaluate_radio_policy(
      &ble, &wifi, false, true, 1, false, false, false, 2, false, 31500U, false, false, false);
#if LATTER_CHIP_P4
  LATTER_CHECK(!ble.is_active() && ble.is_paused() && ble.is_transport_up());
#else
  LATTER_CHECK(!ble.is_active() && !ble.is_paused() && !ble.is_transport_up());
#endif
  latter_core::evaluate_radio_policy(
      &ble, &wifi, false, true, 1, false, true, false, 2, false, 32000U, false, false, false);
  LATTER_CHECK(!ble.is_active() && !ble.is_paused() && !ble.is_transport_up());

  auto &r2w = latter_core::raise_to_wake();
  r2w.reset();
  const float thresh = latter_core::get_pickup_motion_threshold(false);
  LATTER_CHECK(!r2w.update(0.0f, thresh, 0.0f, 0.25f, 0.95f, 10000U));
  r2w.arm_from_wom(10000U);
  LATTER_CHECK(r2w.armed);
  LATTER_CHECK(!r2w.update(0.0f, thresh, 0.95f, 0.0f, 0.15f, 10050U));
  LATTER_CHECK(!r2w.update(0.0f, thresh, 0.0f, 0.25f, 0.95f, 10100U));
  LATTER_CHECK(!r2w.update(0.0f, thresh, 0.0f, 0.25f, 0.95f, 10250U));
  LATTER_CHECK(r2w.update(0.0f, thresh, 0.0f, 0.25f, 0.95f, 10300U));
  LATTER_CHECK(!r2w.armed);
  r2w.arm_from_wom(20000U);
  LATTER_CHECK(!r2w.update(0.0f, thresh, 0.0f, 0.25f, 0.95f, 21600U));
  LATTER_CHECK(!r2w.armed);

  latter_core::reset_hello_sync_on_connect();
  LATTER_CHECK(latter_core::should_trigger_hello_on_ping(1000U, 0ULL));
  latter_core::mark_hello_in_flight(true, 1000U);
  LATTER_CHECK(!latter_core::should_trigger_hello_on_ping(1150U, 0ULL));
  latter_core::mark_hello_sent(1300U, 0ULL);
  // Before device_prefs hydrates, pings within 500ms burst-guard are suppressed,
  // while a later ping re-triggers hello so a pre-attach hello is never stranded.
  LATTER_CHECK(!latter_core::should_trigger_hello_on_ping(1400U, 0ULL));
  LATTER_CHECK(latter_core::should_trigger_hello_on_ping(1800U, 0ULL));
  latter_core::mark_hello_sent(1800U, 0ULL);
  latter_core::note_boot_sync_domain_pushed("device_prefs", false, 1850U);
  LATTER_CHECK(!latter_core::should_trigger_hello_on_ping(2300U, 0ULL));
  LATTER_CHECK(latter_core::should_trigger_hello_on_ping(2300U, 4ULL));
  LATTER_CHECK(latter_core::should_trigger_hello_on_ping(3400U, 0ULL));

  MockAnimPoller anim{};
  latter_core::ui_anim_poller_running() = true;
  latter_core::ensure_ui_anim_poller(&anim);
  LATTER_CHECK(anim.starts == 0 && anim.stops == 0);
  latter_core::set_ui_anim_poller(&anim, false);
  LATTER_CHECK(!latter_core::ui_anim_poller_running() && anim.stops == 1);
  latter_core::ensure_ui_anim_poller(&anim);
  LATTER_CHECK(latter_core::ui_anim_poller_running() && anim.starts == 1);
}

void test_phase4_audio_session_and_music_pause_timeout() {
  using latter_core::AudioSessionController;
  using latter_core::AudioSessionPhase;
  using latter_core::MusicPlayIntent;

  LATTER_CHECK(AudioSessionController::kRecentPausedMusicTimeoutMs == 300000U);

  AudioSessionController ctrl;
  ctrl.reset();
  LATTER_CHECK(ctrl.should_auto_open_music_page(1, true, 1, false, 1000U));
  LATTER_CHECK(ctrl.phase() == AudioSessionPhase::MusicPlaying);
  LATTER_CHECK(!ctrl.should_auto_open_music_page(1, true, 1, false, 2000U));
  LATTER_CHECK(ctrl.should_auto_open_music_page(2, true, 1, false, 2500U));

  ctrl.note_local_playback_stopped();
  LATTER_CHECK(ctrl.should_auto_open_music_page(1, true, 1, false, 3000U));

  ctrl.reset();
  ctrl.set_play_intent(MusicPlayIntent::AutoResumeAfterVa, 5000U);
  LATTER_CHECK(!ctrl.should_auto_open_music_page(1, true, 1, false, 5200U));

  ctrl.reset();
  ctrl.set_play_intent(MusicPlayIntent::HomeQuickToggle, 6000U);
  LATTER_CHECK(!ctrl.should_auto_open_music_page(1, true, 1, false, 6100U));

  ctrl.reset();
  ctrl.set_play_intent(MusicPlayIntent::TrackAdvanceOrSeek, 7000U);
  LATTER_CHECK(!ctrl.should_auto_open_music_page(1, true, 1, false, 7050U));

  ctrl.reset();
  ctrl.set_play_intent(MusicPlayIntent::HomeQuickToggle, 8000U);
  LATTER_CHECK(ctrl.should_auto_open_music_page(
      1, true, 1, false, 8000U + AudioSessionController::kPlayIntentWindowMs + 1U));

  ctrl.reset();
  LATTER_CHECK(!ctrl.should_auto_open_music_page(6, false, 6, false, 9000U));
  ctrl.reset();
  LATTER_CHECK(ctrl.should_auto_open_music_page(2, false, 2, false, 9500U));
  ctrl.reset();
  LATTER_CHECK(!ctrl.should_auto_open_music_page(1, true, 1, true, 10000U));
  ctrl.reset();
  LATTER_CHECK(!ctrl.should_auto_open_music_page(1, true, 1, false, 10100U, true));

  {
    auto &sess = latter_core::audio_session();
    sess.reset();
    latter_core::music_queue_cleared() = false;
    latter_core::clear_remote_play_override();
    auto &ms = latter_core::media_state();
    auto &ac = latter_core::area_ctx_state();
    ms = latter_core::MediaState{};
    ms.is_local = true;
    ms.state = "playing";
    ms.title = "Track 1";
    ms.active_speaker = "media_player.local_puck";
    ac.area_id = "living_room";

    latter_core::sync_audio_session_media_observation(true, false, 11000U, ms, ac);
    LATTER_CHECK(sess.should_auto_open_music_page(1, true, 1, false, 11000U));
    latter_core::sync_audio_session_media_observation(false, false, 11400U, ms, ac);
    LATTER_CHECK(sess.is_music_visible_on_home_activity(
        false, latter_core::is_music_paused_effective(false, ms.is_local, ms.state), true, 11400U));
    ms.title = "Track 2";
    latter_core::sync_audio_session_media_observation(true, false, 11800U, ms, ac);
    LATTER_CHECK(!sess.should_auto_open_music_page(1, true, 1, false, 11800U));
  }

  ctrl.reset();
  ctrl.note_media_state_observation(false, true, "media_player.kitchen", "kitchen", 1000U);
  LATTER_CHECK(!ctrl.is_music_visible_on_home_activity(false, true, true, 1000U));
  ctrl.note_media_state_observation(true, false, "media_player.kitchen", "kitchen", 5000U);
  LATTER_CHECK(ctrl.is_music_visible_on_home_activity(true, false, true, 5000U));
  ctrl.note_media_state_observation(false, true, "media_player.kitchen", "kitchen", 10000U);
  LATTER_CHECK(ctrl.is_music_visible_on_home_activity(false, true, true, 309999U));
  LATTER_CHECK(!ctrl.is_music_visible_on_home_activity(false, true, true, 310000U));

  ctrl.note_media_state_observation(true, false, "media_player.kitchen", "kitchen", 400000U);
  ctrl.note_media_state_observation(false, true, "media_player.kitchen", "kitchen", 405000U);
  ctrl.note_media_state_observation(false, true, "media_player.office", "office", 407000U);
  LATTER_CHECK(!ctrl.is_music_visible_on_home_activity(false, true, true, 407000U));

  ctrl.note_media_state_observation(true, false, "media_player.patio", "patio", 500000U);
  ctrl.set_paused_for_va(true, 502000U);
  ctrl.note_media_state_observation(false, false, "media_player.patio", "patio", 503000U);
  LATTER_CHECK(ctrl.is_music_visible_on_home_activity(false, false, true, 900000U));
  ctrl.set_paused_for_va(false, 505000U);
  LATTER_CHECK(ctrl.paused_music_expiry_due_ms(505000U) == 297000U);

  ctrl.clear_paused_music();
  LATTER_CHECK(!ctrl.is_music_visible_on_home_activity(false, true, true, 505100U));
  ctrl.preempt_for_alert(520000U);
  LATTER_CHECK(ctrl.phase() == AudioSessionPhase::AlertRinging);

  const std::string rt_cpp_av = read_repo_glob("../../components/latter_core", "latter_runtime", ".cpp");
  const std::string home_cpp = read_repo_file("../../components/latter_ui/page_home.cpp");
  const std::string touch_cpp = read_repo_glob("../../components/latter_ui", "touch_", ".cpp");
  const std::string comp_cpp = read_repo_files({
      "../../components/latter_ui/ui_compositor.cpp",
      "../../components/latter_ui/ui_cadence_controller.cpp",
  });

  LATTER_CHECK(rt_cpp_av.find("LatterRuntime::preempt_va_for_alert(") != std::string::npos);
  LATTER_CHECK(comp_cpp.find("paused_music_expiry_due_ms(") != std::string::npos);
  LATTER_CHECK(touch_cpp.find("set_play_intent(MusicPlayIntent::HomeQuickToggle") != std::string::npos);
  LATTER_CHECK(home_cpp.find("is_music_visible_on_home_activity(") != std::string::npos);
  LATTER_CHECK(home_cpp.find("has_pending_home_activity_fade_settle(") != std::string::npos);
}

void test_panel_dcs_timeout_isolation_and_wake_grace() {
  using namespace latter_ui;
  using namespace latter_core;

  static_assert(kTimeoutPanelDcsId == 0x4C410010U);
  static_assert(kTimeoutPanelDcsId != kTimeoutAsyncDrawId);
  static_assert(kTimeoutPanelDcsId != kTimeoutFbClearId);
  static_assert(kTimeoutPanelDcsId != kTimeoutWeatherStepId);
  static_assert(kTimeoutPanelDcsId != kTimeoutActivityRotateId);
  static_assert(kTimeoutPanelDcsId != kTimeoutTouchLongPressId);
  static_assert(kTimeoutPanelDcsId != kTimeoutMusicPeerBrowseId);
  static_assert(kTimeoutMusicPeerBrowseId != kTimeoutTouchLongPressId);

  PanelDcsState dcs{};
  dcs.want_bri = 0U;
  auto s_off = step_panel_dcs_state(dcs, 5000U);
  LATTER_CHECK(dcs.phase == PanelDcsState::ASLEEP && s_off.send_dispoff && s_off.send_slpin);

  dcs.want_bri = 230U;
  auto s_wake = step_panel_dcs_state(dcs, 10000U);
  LATTER_CHECK(dcs.phase == PanelDcsState::WAKING && s_wake.send_slpout && s_wake.rearm_ms == 120U);

  auto s_done = step_panel_dcs_state(dcs, 10120U);
  LATTER_CHECK(dcs.phase == PanelDcsState::AWAKE && s_done.send_dispon && s_done.hw_bri == 230U);

  static_assert(kPmWakeGraceMs == 600U);
  PmWakeGraceWindow grace{};
  grace.arm(1000U);
  LATTER_CHECK(grace.active(1000U) && grace.active(1599U) && !grace.active(1600U));
  grace.arm(0xFFFFFFFFU - 599U, 600U);
  LATTER_CHECK(grace.until_ms == 1U && grace.active(0xFFFFFFFFU) && grace.active(0U) && !grace.active(1U));

  const std::string rt_cpp_dcs = read_repo_glob("../../components/latter_core", "latter_runtime", ".cpp");
  const std::string rt_h_dcs = read_repo_file("../../components/latter_core/latter_runtime.h");
  const std::string pm_cpp = read_repo_glob("../../components/latter_core", "pm_", ".cpp");

  LATTER_CHECK(rt_h_dcs.find("hal_panel_dcs_poll(") != std::string::npos);
  LATTER_CHECK(rt_cpp_dcs.find("PanelDcsState::AWAKE") != std::string::npos);
  LATTER_CHECK(rt_cpp_dcs.find("hal::hal_power_sleep().poll_loop(now);") != std::string::npos);
  LATTER_CHECK(pm_cpp.find("PmWakeGraceWindow grace") != std::string::npos);
}

void test_display_lifecycle_controller() {
  using namespace latter_ui;
  using namespace latter_core;

  {
    PersistedDevicePrefs tp{};
    tp.docked_idle_timeout = 1U;  // "15s"
    tp.battery_screen_timeout = 4U;  // "2 min"
    tp.battery_hibernate_timeout = 0U;  // "5 min"
    LATTER_CHECK(tp.docked_idle_timeout_ms() == 15000U);
    LATTER_CHECK(tp.battery_screen_timeout_ms() == 120000U);
    LATTER_CHECK(tp.battery_hibernate_timeout_ms() == 300000U);
    tp.battery_hibernate_timeout = 4U;  // "Disabled"
    LATTER_CHECK(tp.battery_hibernate_timeout_ms() == 0U);
    static_assert(clamp_idle_timeout_for_bedtime(0U, true) == kBedtimeIdleTimeoutMs);
    static_assert(clamp_idle_timeout_for_bedtime(10000U, true) == 10000U);
  }

  struct MockBridgeSink {
    uint32_t last_id{0U};
    uint32_t last_delay{0U};
    uint32_t cancelled_id{0U};
    int fired{0};
  } sink{};

  core_timeout_bridge().bind(
      &sink,
      +[](void *ctx, uint32_t id, uint32_t delay_ms, std::function<void()> &&fn) {
        auto *s = static_cast<MockBridgeSink *>(ctx);
        s->last_id = id;
        s->last_delay = delay_ms;
        if (fn) fn();
      },
      +[](void *ctx, uint32_t id) {
        static_cast<MockBridgeSink *>(ctx)->cancelled_id = id;
      });
  schedule_core_timeout(kTimeoutAsyncDrawId, 18U, [&]() { ++sink.fired; });
  LATTER_CHECK(sink.last_id == kTimeoutAsyncDrawId && sink.last_delay == 18U && sink.fired == 1);
  cancel_core_timeout(kTimeoutWeatherStepId);
  LATTER_CHECK(sink.cancelled_id == kTimeoutWeatherStepId);
  core_timeout_bridge().reset();

  auto &dl = display_lifecycle();
  dl.reset();
  int nav_pwr = 0;
  uint32_t sleep_start = 0U, standby_entered = 0U;
  bool wake_greeting = false;

  DisplaySupervisorInputs in{};
  in.has_battery = true;
  in.usb_connected = false;
  in.idle_timeout_ms = 30000U;
  in.hibernate_timeout_ms = 300000U;
  in.panel_brightness_on = true;

  dl.note_activity(1000U);
  LATTER_CHECK(!dl.evaluate_1s(25000U, in, nav_pwr, sleep_start, standby_entered, wake_greeting).enter_standby_now);
  in.voice_or_announce_busy = true;
  (void)dl.evaluate_1s(31000U, in, nav_pwr, sleep_start, standby_entered, wake_greeting);
  in.voice_or_announce_busy = false;
  in.active_game_running = true;
  (void)dl.evaluate_1s(62000U, in, nav_pwr, sleep_start, standby_entered, wake_greeting);
  in.active_game_running = false;
  LATTER_CHECK(!dl.evaluate_1s(63000U, in, nav_pwr, sleep_start, standby_entered, wake_greeting).enter_standby_now);
  LATTER_CHECK(dl.evaluate_1s(64000U, in, nav_pwr, sleep_start, standby_entered, wake_greeting).enter_standby_now);

  dl.on_enter_standby_off(64000U, nav_pwr, sleep_start, standby_entered);
  in.panel_brightness_on = false;
  LATTER_CHECK(dl.evaluate_1s(364000U, in, nav_pwr, sleep_start, standby_entered, wake_greeting).start_hibernate_countdown_now);

  in.panel_brightness_on = true;
  dl.on_wake_active(1900000U, nav_pwr, sleep_start, standby_entered, true, wake_greeting);
  LATTER_CHECK(wake_greeting && standby_entered == 0U);
  dl.on_ota_begin(nav_pwr, sleep_start);
  LATTER_CHECK(dl.state == DisplayPowerState::Ota && disp_poller_held());
  dl.on_ota_end(1910000U, nav_pwr, sleep_start);
  LATTER_CHECK(dl.state == DisplayPowerState::Active && !disp_poller_held());
  dl.reset();

  // Single-owner standby transition planner truth-table matrix
  {
    // D-096: Stationary + screensaver_mode=Never + Daytime Idle -> TurnScreenOff
    constexpr auto p_stat_idle = plan_standby_transition(
        StandbyTrigger::Idle, /*is_stationary=*/true, /*usb_connected=*/true,
        /*screensaver_mode=*/2U, /*bedtime_active=*/false, "Screen Off", "Ambient Clock");
    static_assert(p_stat_idle.outcome == StandbyOutcome::TurnScreenOff);

    // Stationary + DockedOnly + Daytime Idle -> EnterScreensaver
    constexpr auto p_stat_docked = plan_standby_transition(
        StandbyTrigger::Idle, true, true, 0U, false, "Screen Off", "Photo Frame");
    static_assert(p_stat_docked.outcome == StandbyOutcome::EnterScreensaver && !p_stat_docked.clear_non_photo_art);

    // D-067: Portable battery + screensaver_mode=Always + Daytime UsbUnplug -> KeepCurrent
    constexpr auto p_usb_always = plan_standby_transition(
        StandbyTrigger::UsbUnplug, false, false, 1U, false, "Screen Off", "Aurora");
    static_assert(p_usb_always.outcome == StandbyOutcome::KeepCurrent);

    // Portable battery + DockedOnly + UsbUnplug -> TurnScreenOff
    constexpr auto p_usb_docked = plan_standby_transition(
        StandbyTrigger::UsbUnplug, false, false, 0U, false, "Screen Off", "Aurora");
    static_assert(p_usb_docked.outcome == StandbyOutcome::TurnScreenOff);

    // Portable battery + Always + Bedtime (Ambient Clock) + UsbUnplug -> TurnScreenOff
    constexpr auto p_usb_bt = plan_standby_transition(
        StandbyTrigger::UsbUnplug, false, false, 1U, true, "Ambient Clock", "Ambient Clock");
    static_assert(p_usb_bt.outcome == StandbyOutcome::TurnScreenOff);

    // Portable battery + Bedtime (Ambient Clock) + Idle -> TurnScreenOff (unplugged battery stays Screen Off)
    constexpr auto p_idle_bt_batt = plan_standby_transition(
        StandbyTrigger::Idle, false, false, 1U, true, "Ambient Clock", "Clock Face");
    static_assert(p_idle_bt_batt.outcome == StandbyOutcome::TurnScreenOff);

    // Stationary + Bedtime (Screen Off) + Idle -> TurnScreenOff
    constexpr auto p_idle_bt_off = plan_standby_transition(
        StandbyTrigger::Idle, true, true, 1U, true, "Screen Off", "Aurora");
    static_assert(p_idle_bt_off.outcome == StandbyOutcome::TurnScreenOff);

    // Manual preview during Bedtime (even Screen Off or portable battery) enters configured Screensaver
    constexpr auto p_man_bt_batt = plan_standby_transition(
        StandbyTrigger::Manual, false, false, 1U, true, "Screen Off", "Aurora");
    static_assert(p_man_bt_batt.outcome == StandbyOutcome::EnterScreensaver && p_man_bt_batt.clear_non_photo_art);
    constexpr auto p_man_bt_pf = plan_standby_transition(
        StandbyTrigger::Manual, true, true, 1U, true, "Screen Off", "Photo Frame");
    static_assert(p_man_bt_pf.outcome == StandbyOutcome::EnterScreensaver && !p_man_bt_pf.clear_non_photo_art);

    // Docked / Stationary + Bedtime (Ambient Clock) + Manual/Idle -> EnterScreensaver & clear non-photo art
    constexpr auto p_man_bt_dock = plan_standby_transition(
        StandbyTrigger::Manual, false, true, 0U, true, "Ambient Clock", "Ambient Clock");
    static_assert(p_man_bt_dock.outcome == StandbyOutcome::EnterScreensaver && p_man_bt_dock.clear_non_photo_art);
    constexpr auto p_idle_bt_stat = plan_standby_transition(
        StandbyTrigger::Idle, true, true, 2U, true, "Ambient Clock", "Ambient Clock");
    static_assert(p_idle_bt_stat.outcome == StandbyOutcome::EnterScreensaver && p_idle_bt_stat.clear_non_photo_art);

    // D-077: Showcase filming override enters screensaver even during Bedtime Screen Off on battery
    constexpr auto p_sc_bt = plan_standby_transition(
        StandbyTrigger::Showcase, false, false, 2U, true, "Screen Off", "Aurora");
    static_assert(p_sc_bt.outcome == StandbyOutcome::EnterScreensaver && p_sc_bt.clear_non_photo_art);

    // Photo Frame vs non-Photo Frame clear_non_photo_art accuracy
    constexpr auto p_man_pf = plan_standby_transition(
        StandbyTrigger::Manual, true, true, 2U, false, "Screen Off", "Photo Frame");
    static_assert(p_man_pf.outcome == StandbyOutcome::EnterScreensaver && !p_man_pf.clear_non_photo_art);
    constexpr auto p_man_clk = plan_standby_transition(
        StandbyTrigger::Manual, true, true, 2U, false, "Screen Off", "Ambient Clock");
    static_assert(p_man_clk.outcome == StandbyOutcome::EnterScreensaver && p_man_clk.clear_non_photo_art);
  }

  // activate_screensaver invalidates published display state & brightness purity wrt Bedtime greeting
  {
    reset_runtime_state();
    persisted_prefs() = PersistedDevicePrefs{};
    auto &rs_w2 = runtime_state();
    auto &p_w2 = persisted_prefs();
    link_state().ha_connected = true;
    rs_w2.nav.display_power_state = 2;
    rs_w2.nav.last_pub_display_power_state = 2;
    rs_w2.nav.last_pub_display_bri_pct = 80;
    reset_test_spies();
    spy_runtime().panel_on = false;
    execute_device_command("activate_screensaver", 5000U);
    LATTER_CHECK(spy_runtime().enter_screensaver_calls == 1 && spy_runtime().last_ss_manual);
    LATTER_CHECK(rs_w2.nav.last_pub_display_power_state == -1 && rs_w2.nav.last_pub_display_bri_pct == -1);
    LATTER_CHECK(publish_display_state_if_changed(true, 12));
    link_state().ha_connected = false;

    // Brightness sync is pure wrt lifecycle timestamps (never mutates standby_entered_ms or wake_greeting_pending)
    p_w2.wake_greeting = true;
    p_w2.bedtime_active = false;
    rs_w2.nav.display_power_state = 0;
    rs_w2.nav.standby_entered_ms = 1000U;
    rs_w2.nav.wake_greeting_pending = false;
    (void)evaluate_display_brightness_sync(
        1000U + DisplayLifecycleController::kStandbyGreetingMinMs + 5000U, true, 12, false, true, 0.5f);
    LATTER_CHECK(rs_w2.nav.standby_entered_ms == 1000U);
    LATTER_CHECK(!rs_w2.nav.wake_greeting_pending);

    // OTA in progress resolves to 0.90f and Tools/Flashlight resolves to 1.00f
    rs_w2.nav.ota_in_progress = true;
    const auto ota_bri = evaluate_display_brightness_sync(5000U, true, 12, false, false, 0.0f);
    LATTER_CHECK(ota_bri.apply_call && std::fabs(ota_bri.target_bri - 0.90f) < 0.001f);
    rs_w2.nav.ota_in_progress = false;
    rs_w2.nav.gui_page = PageId::TOOLS;
    rs_w2.nav.tools_subpage = ToolsSubpage::FLASHLIGHT;
    const auto fl_bri = evaluate_display_brightness_sync(5000U, true, 12, false, true, 0.5f);
    LATTER_CHECK(fl_bri.apply_call && std::fabs(fl_bri.target_bri - 1.00f) < 0.001f);

    // Bedtime suppresses wake_greeting in on_wake_active
    p_w2.wake_greeting = true;
    p_w2.bedtime_active = true;
    rs_w2.nav.display_power_state = 2;
    rs_w2.nav.sleep_start_time = 1000U;
    rs_w2.nav.standby_entered_ms = 1000U;
    rs_w2.nav.wake_greeting_pending = false;
    dl.on_wake_active(1000U + DisplayLifecycleController::kStandbyGreetingMinMs + 1000U,
                      rs_w2.nav.display_power_state, rs_w2.nav.sleep_start_time,
                      rs_w2.nav.standby_entered_ms,
                      p_w2.wake_greeting && !p_w2.bedtime_active,
                      rs_w2.nav.wake_greeting_pending);
    LATTER_CHECK(!rs_w2.nav.wake_greeting_pending);
    p_w2.bedtime_active = false;
    rs_w2.nav.display_power_state = 2;
    rs_w2.nav.sleep_start_time = 1000U;
    rs_w2.nav.standby_entered_ms = 1000U;
    dl.on_wake_active(1000U + DisplayLifecycleController::kStandbyGreetingMinMs + 1000U,
                      rs_w2.nav.display_power_state, rs_w2.nav.sleep_start_time,
                      rs_w2.nav.standby_entered_ms,
                      p_w2.wake_greeting && !p_w2.bedtime_active,
                      rs_w2.nav.wake_greeting_pending);
    LATTER_CHECK(rs_w2.nav.wake_greeting_pending);

    // Poller single-owner invariant via sync_display_poller
    dl.reset();
    MockAnimPoller mock_disp{};
    int pwr_w2 = 0;
    uint32_t slp_w2 = 0U, sb_w2 = 0U;
    dl.on_boot_active(2000U, pwr_w2, slp_w2, sb_w2);
    LATTER_CHECK(pwr_w2 == 0 && slp_w2 == 0U && sb_w2 == 0U && dl.want_disp_poller());
    dl.on_enter_standby_off(5000U, pwr_w2, slp_w2, sb_w2);
    LATTER_CHECK(!dl.want_disp_poller());
    sync_display_poller(&mock_disp);
    LATTER_CHECK(mock_disp.stops == 1 && mock_disp.starts == 0);
    dl.on_wake_active(8000U, pwr_w2, slp_w2, sb_w2, false, rs_w2.nav.wake_greeting_pending);
    LATTER_CHECK(dl.want_disp_poller());
    sync_display_poller(&mock_disp);
    LATTER_CHECK(mock_disp.starts == 1);
    anim_poller_suppressed() = true;
    sync_display_poller(&mock_disp);
    LATTER_CHECK(mock_disp.stops == 2);
    anim_poller_suppressed() = false;
    sync_display_poller(&mock_disp);
    LATTER_CHECK(mock_disp.starts == 2);
    dl.on_ota_begin(pwr_w2, slp_w2);
    sync_display_poller(&mock_disp);
    LATTER_CHECK(mock_disp.stops == 3);
    dl.on_ota_end(9000U, pwr_w2, slp_w2);
    LATTER_CHECK(pwr_w2 == 0 && slp_w2 == 0U && dl.want_disp_poller());
    sync_display_poller(&mock_disp);
    LATTER_CHECK(mock_disp.starts == 3);
    dl.reset();

    // Bedtime schedule edge reconciler
    bedtime_schedule_tracker().reset();
    p_w2 = PersistedDevicePrefs{};
    p_w2.bedtime_schedule = true;
    p_w2.bedtime_start_hour = 22U;
    p_w2.bedtime_end_hour = 7U;
    p_w2.bedtime_active = false;
    device_prefs_state().last_effects = 0U;
    LATTER_CHECK(!reconcile_bedtime_schedule_hour(false, 22, 10000U, true));
    LATTER_CHECK(!reconcile_bedtime_schedule_hour(true, 21, 11000U, true));
    LATTER_CHECK(reconcile_bedtime_schedule_hour(true, 22, 12000U, true));
    LATTER_CHECK(p_w2.bedtime_active && (device_prefs_state().last_effects != 0U));
    bedtime_schedule_tracker().reset();
    device_prefs_state().last_effects = 0U;
    reset_runtime_state();
    persisted_prefs() = PersistedDevicePrefs{};
  }

  // Permanent static YAML/C++ single-owner guardrails
  {
    auto count_substr = [](const std::string &hay, std::string_view needle) -> size_t {
      size_t cnt = 0U, pos = 0U;
      while ((pos = hay.find(needle, pos)) != std::string::npos) {
        ++cnt;
        pos += needle.size();
      }
      return cnt;
    };
    const std::string w2_sys = read_repo_file("../../modules/system_core.yaml");
    const std::string w2_batt = read_repo_file("../../modules/battery_service.yaml");
    const std::string w2_va = read_repo_file("../../modules/voice_assistant.yaml");
    const std::string w2_ap = read_repo_file("../../modules/audio_pipeline.yaml");
    const std::string w2_dp = read_repo_file("../../modules/display_pipeline.yaml");
    const std::string w2_rt_cpp = read_repo_glob("../../components/latter_core", "latter_runtime", ".cpp");
    const std::string w2_bridge = read_repo_file("../../include/esphome_bridge.h");
    const std::string w2_touch_h = read_repo_file("../../include/ui_touch_engine.h");
    const std::string w2_all_mods = w2_sys + w2_batt + w2_va + w2_ap + w2_dp;

    // Zero direct display_brightness turn_on()/turn_off() in YAML modules — owned strictly by LatterRuntime
    LATTER_CHECK(w2_all_mods.find("id(display_brightness).turn_on()") == std::string::npos);
    LATTER_CHECK(w2_all_mods.find("light.turn_on: display_brightness") == std::string::npos);
    LATTER_CHECK(w2_all_mods.find("id(display_brightness).turn_off()") == std::string::npos);
    LATTER_CHECK(w2_all_mods.find("light.turn_off: display_brightness") == std::string::npos);
    LATTER_CHECK(count_substr(w2_rt_cpp, "light_.turn_on_fn(") == 1U);
    LATTER_CHECK(count_substr(w2_rt_cpp, "light_.turn_off_fn(") == 1U);

    // Zero direct display_power_state / sleep_start_time mutations in YAML modules, esphome_bridge, or audio_session
    const std::string w2_audio_sess = read_repo_file("../../components/latter_core/audio_session.cpp");
    LATTER_CHECK(w2_all_mods.find(".display_power_state = ") == std::string::npos);
    LATTER_CHECK(w2_all_mods.find(".sleep_start_time = ") == std::string::npos);
    LATTER_CHECK(w2_bridge.find(".display_power_state = ") == std::string::npos);
    LATTER_CHECK(w2_bridge.find(".sleep_start_time = ") == std::string::npos);
    LATTER_CHECK(w2_audio_sess.find(".sleep_start_time = ") == std::string::npos);

    // FLASHLIGHT_FULL_BRIGHTNESS retired cleanly
    LATTER_CHECK(w2_touch_h.find("FLASHLIGHT_FULL_BRIGHTNESS") == std::string::npos);
    LATTER_CHECK(w2_rt_cpp.find("FLASHLIGHT_FULL_BRIGHTNESS") == std::string::npos);

    // Single bedtime schedule evaluator across all YAML modules
    LATTER_CHECK(w2_all_mods.find("bedtime_schedule_tracker().evaluate_hour(") == std::string::npos);

    // PSRAM eviction ladders consolidated to ui_bridge() helpers + headroom-gated sleep retention & MDI tier
    LATTER_CHECK(w2_rt_cpp.find("prepare_online_art_psram_if_cold(") != std::string::npos);
    LATTER_CHECK(w2_rt_cpp.find("trim_psram_for_va_session()") != std::string::npos);
    LATTER_CHECK(w2_rt_cpp.find("stop_and_release_fetchers_impl_(") != std::string::npos);
    LATTER_CHECK(w2_rt_cpp.find("psram_tight") != std::string::npos);
    const std::string w2_ui_gfx_h = read_repo_file("../../include/ui_gfx.h");
    const std::string w2_text_art = read_repo_file("../../components/latter_ui/ui_gfx_text_art.cpp");
    LATTER_CHECK(w2_ui_gfx_h.find("psram_headroom_below(") != std::string::npos);
    LATTER_CHECK(w2_text_art.find("register_psram_cache_evictor(&mdi_raster_cache_drop, false)") != std::string::npos);
    LATTER_CHECK(w2_text_art.find("prof=%u") != std::string::npos);
  }
}

void test_audio_path_and_intercom_arbitrator() {
  using namespace latter_ui;
  using namespace latter_core;

  static_assert(match_local_media_voice_cmd("stop") == LocalVoiceMediaCmd::PauseOrStop);
  static_assert(match_local_media_voice_cmd("  Pause!  ") == LocalVoiceMediaCmd::PauseOrStop);
  static_assert(match_local_media_voice_cmd("What is the next bus stop?") == LocalVoiceMediaCmd::None);
  LATTER_CHECK(match_local_media_voice_cmd("PAUSE") == LocalVoiceMediaCmd::PauseOrStop);
  LATTER_CHECK(match_local_media_voice_cmd("stop the kitchen lights") == LocalVoiceMediaCmd::None);

  alignas(8) uint8_t raw_buf[32]{};
  std::span<uint8_t> unaligned_quiet(raw_buf + 1, 16);
  echo_meter_active().store(true, std::memory_order_relaxed);
  echo_last_loud_ms().store(777U, std::memory_order_relaxed);
  echo_meter_feed(std::span<const uint8_t>(unaligned_quiet));
  LATTER_CHECK(echo_last_loud_ms().load(std::memory_order_relaxed) == 777U);
  for (size_t i = 0; i < 8; ++i) {
    const int16_t loud = 1000;
    std::memcpy(unaligned_quiet.data() + i * sizeof(int16_t), &loud, sizeof(int16_t));
  }
  echo_meter_feed(std::span<const uint8_t>(unaligned_quiet));
  LATTER_CHECK(echo_last_loud_ms().load(std::memory_order_relaxed) == 0U);
  echo_meter_active().store(false, std::memory_order_relaxed);

  auto &arb = audio_arbitrator();
  arb.reset();
  arb.arm_echo_gate(1000U, 1500U);
  AudioArbitratorInputs in{};
  in.ann_has_buffered = false;
  in.phys_spk_has_buffered = true;
  echo_last_loud_ms().store(1350U, std::memory_order_relaxed);
  (void)arb.step(1300U, in);
  in.phys_spk_has_buffered = false;
  auto act = arb.step(1460U, in);
  LATTER_CHECK(act.mute_speaker_path && arb.echo_stage() == EchoGateStage::SettleUnmute);
  act = arb.step(1495U, in);
  LATTER_CHECK(act.unmute_mic && arb.echo_stage() == EchoGateStage::Inactive);
  arb.reset();

  // AudioPathArbitrator fast explicit-pause settle vs default 1200ms track-gap debounce vs 2500ms VA resume grace vs 3000ms track-advance grace
  {
    static_assert(AudioPathArbitrator::kDefaultMediaIdleDebounceMs == 1200U);
    static_assert(AudioPathArbitrator::kTrackAdvanceGraceMs == 3000U);
    static_assert(AudioPathArbitrator::kVaResumeMusicGraceMs == 2500U);
    static_assert(AudioPathArbitrator::kExplicitPauseFastIdleWindowMs == 2000U);

    audio_session().reset();
    AudioArbitratorInputs m_in{};
    m_in.media_mixer_running = false;

    arb.arm_media_pause_settle(1000U);
    arb.arm_media_idle_debounce(1100U);  // e.g. Sendspin transitions IDLE inside explicit-pause window
    act = arb.step(1120U, m_in);
    LATTER_CHECK(act.run_media_idle_finish);
    LATTER_CHECK(!arb.media_idle_debounce_active());

    // Even if pause_settle already fired once before Sendspin reported IDLE, a follow-up default
    // idle debounce inside kExplicitPauseFastIdleWindowMs stays on the fast settle path.
    arb.arm_media_pause_settle(1000U);
    LATTER_CHECK(arb.step(1020U, m_in).run_media_idle_finish);
    arb.arm_media_idle_debounce(1110U);
    LATTER_CHECK(arb.step(1120U, m_in).run_media_idle_finish);

    // Explicit non-zero delay_ms overrides the explicit-pause window (VA music resume grace = 2500 ms).
    arb.arm_media_pause_settle(1000U);
    arb.arm_media_idle_debounce(1150U, AudioPathArbitrator::kVaResumeMusicGraceMs);
    LATTER_CHECK(!arb.in_explicit_pause_window(1150U));
    LATTER_CHECK(!arb.step(3649U, m_in).run_media_idle_finish);
    LATTER_CHECK(arb.step(3650U, m_in).run_media_idle_finish);

    // After clear_explicit_pause(), natural IDLE waits kDefaultMediaIdleDebounceMs (1200 ms).
    arb.arm_media_pause_settle(1000U);
    arb.clear_explicit_pause();
    arb.arm_media_idle_debounce(2000U);
    LATTER_CHECK(!arb.step(3199U, m_in).run_media_idle_finish);
    LATTER_CHECK(arb.step(3200U, m_in).run_media_idle_finish);

    // TrackAdvanceOrSeek (next/prev/seek) waits kTrackAdvanceGraceMs (3000 ms) on natural IDLE,
    // while an explicit user pause still preempts it immediately.
    audio_session().set_play_intent(MusicPlayIntent::TrackAdvanceOrSeek, 5000U);
    arb.arm_media_idle_debounce(5800U);
    LATTER_CHECK(!arb.step(8799U, m_in).run_media_idle_finish);
    LATTER_CHECK(arb.step(8800U, m_in).run_media_idle_finish);

    audio_session().set_play_intent(MusicPlayIntent::TrackAdvanceOrSeek, 5900U);
    arb.arm_media_pause_settle(6000U);
    arb.arm_media_idle_debounce(6100U);
    LATTER_CHECK(arb.step(6120U, m_in).run_media_idle_finish);
    arb.clear_explicit_pause();

    // finish_va_tts_drain_state() clears any lingering media_idle_debounce so MWW re-arms promptly.
    arb.arm_media_idle_debounce(4000U);
    LATTER_CHECK(arb.media_idle_debounce_active());
    (void)finish_va_tts_drain_state();
    LATTER_CHECK(!arb.media_idle_debounce_active());
    arb.reset();
    audio_session().reset();
  }

  struct FakeOutbox {
    std::vector<std::string> frames;
    void publish_state(const std::string &s) { frames.push_back(s); }
  } outbox;
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);

  auto &ic = intercom_session();
  ic.reset();
  cameras_state().records = {CameraRecord{"camera.front_door", "Front Door", "porch", 0U, ""}};
  runtime_state().cameras.selected_idx = 0;
  ic.start_call(20000U, true);
  LATTER_CHECK(ic.phase() == IntercomPhase::TwoWayActive && cam_call_active());
  LATTER_CHECK(!outbox.frames.empty() && outbox.frames.back().find("\"intercom_call\"") != std::string::npos);
  LATTER_CHECK(outbox.frames.back().find("\"call_doorbell\"") != std::string::npos);
  outbox.frames.clear();
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&outbox);
  ic.send_quick_reply("Leave it on the porch", 21500U);
  LATTER_CHECK(!outbox.frames.empty() && outbox.frames.back().find("\"quick_reply\"") != std::string::npos);
  ic.reset();
  arb.reset();

  const std::string av_yaml = read_repo_files({
      "../../modules/audio_pipeline.yaml",
      "../../modules/voice_assistant.yaml",
  });
  const std::string rt_cpp_ic = read_repo_glob("../../components/latter_core", "latter_runtime", ".cpp");
  LATTER_CHECK(av_yaml.find("id: va_echo_gate") == std::string::npos);
  LATTER_CHECK(av_yaml.find("id: send_doorbell_intercom_cmd") == std::string::npos);
  LATTER_CHECK(av_yaml.find("codecs: [FLAC, PCM]") != std::string::npos);
  LATTER_CHECK(av_yaml.find("timeout: 600ms") != std::string::npos);
  LATTER_CHECK(rt_cpp_ic.find("in_explicit_pause_window(") != std::string::npos);
  const std::string art_cpp = read_repo_file("../../components/latter_ui/ui_gfx_text_art.cpp");
  LATTER_CHECK(art_cpp.find("uni_mul == 256 && active_frame_endian_mode() == 1") != std::string::npos);
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
}

void test_profiler_timer_and_logging_policy() {
  using namespace latter_ui;
  using namespace latter_core;

  static_assert(kProfilerDefaultTimeoutMs == 24UL * 3600UL * 1000UL);

  // Clean baseline: profiler off, not expired, 0 s remaining.
  profiler_stop();
  LATTER_CHECK(!profiler_enabled());
  LATTER_CHECK(!profiler_is_expired(1000U));
  LATTER_CHECK(profiler_remaining_sec(1000U) == 0U);

  // Default 24 h timer semantics (remains enabled at expiry until caller logs [PROF:STOP] & calls profiler_stop()).
  profiler_start(1000U);
  LATTER_CHECK(profiler_enabled());
  LATTER_CHECK(!profiler_is_expired(1000U));
  LATTER_CHECK(profiler_remaining_sec(1000U) == 86400U);
  LATTER_CHECK(!profiler_is_expired(1000U + kProfilerDefaultTimeoutMs - 1U));
  LATTER_CHECK(profiler_remaining_sec(1000U + kProfilerDefaultTimeoutMs - 1U) == 1U);
  LATTER_CHECK(profiler_is_expired(1000U + kProfilerDefaultTimeoutMs));
  LATTER_CHECK(profiler_remaining_sec(1000U + kProfilerDefaultTimeoutMs) == 0U);
  LATTER_CHECK(profiler_enabled());
  profiler_stop();
  LATTER_CHECK(!profiler_enabled());
  LATTER_CHECK(!profiler_is_expired(1000U + kProfilerDefaultTimeoutMs));
  LATTER_CHECK(profiler_remaining_sec(1000U + kProfilerDefaultTimeoutMs) == 0U);

  // Custom timeout with uint32_t wrap-around across 0xFFFFFFFFU -> 0U.
  profiler_start(0xFFFFFF00U, 5000U);
  LATTER_CHECK(profiler_enabled());
  LATTER_CHECK(!profiler_is_expired(0xFFFFFF00U));
  LATTER_CHECK(profiler_remaining_sec(0xFFFFFF00U) == 5U);
  LATTER_CHECK(!profiler_is_expired(0xFFFFFFFFU));
  LATTER_CHECK(profiler_remaining_sec(0xFFFFFFFFU) == 5U);
  LATTER_CHECK(!profiler_is_expired(0U));
  LATTER_CHECK(profiler_remaining_sec(0U) == 5U);
  LATTER_CHECK(!profiler_is_expired(4743U));  // 0x100 + 4743 = 4999 ms elapsed
  LATTER_CHECK(profiler_remaining_sec(4743U) == 1U);
  LATTER_CHECK(profiler_is_expired(4744U));   // 5000 ms elapsed
  LATTER_CHECK(profiler_remaining_sec(4744U) == 0U);
  LATTER_CHECK(profiler_is_expired(10000U));

  // Starting at exactly now_ms == 0U and restarting while active to extend deadline.
  profiler_start(0U, 3000U);
  LATTER_CHECK(!profiler_is_expired(2999U));
  LATTER_CHECK(profiler_remaining_sec(2999U) == 1U);
  LATTER_CHECK(profiler_is_expired(3000U));
  profiler_start(2500U, 2000U);
  LATTER_CHECK(!profiler_is_expired(4499U));
  LATTER_CHECK(profiler_is_expired(4500U));
  profiler_stop();

  // link_report_log_line() is quiet when profiler is off while link_report_line() remains functional.
  const std::string raw_line = link_report_line(60000U, "power-on");
  LATTER_CHECK(raw_line.find("up=60") != std::string::npos);
  LATTER_CHECK(raw_line.find("rst=power-on") != std::string::npos);
  LATTER_CHECK(link_report_log_line(60000U, "power-on").empty());

  profiler_start(60000U, 10000U);
  const std::string prof_line = link_report_log_line(60000U, "power-on");
  LATTER_CHECK(prof_line.find("up=60") != std::string::npos);
  LATTER_CHECK(prof_line.find("rst=power-on") != std::string::npos);
  profiler_stop();

  // Source-level logging & battery-safe telemetry invariants.
  const std::string prof_h = read_repo_file("../../include/latter_prof.h");
  const std::string disp_fw_yaml = read_repo_file("../../modules/latter_display_firmware.yaml");
  const std::string sys_core_yaml = read_repo_file("../../modules/system_core.yaml");
  const std::string rt_cpp_prof = read_repo_glob("../../components/latter_core", "latter_runtime", ".cpp");
  const std::string dev_sync_cpp = read_repo_file("../../components/latter_core/device_sync_controllers.cpp");
  const std::string pwr_batt_cpp = read_repo_file("../../components/latter_core/power_battery.cpp");
  const std::string batt_svc_yaml = read_repo_file("../../modules/battery_service.yaml");
  const std::string s3_chip_yaml = read_repo_file("../../modules/hal/chip_esp32s3.yaml");
  const std::string c6_radio_yaml = read_repo_file("../../modules/hal/radio_esp32c6_sdio.yaml");

  LATTER_CHECK(prof_h.find("log_heap_summary()") != std::string::npos);
  LATTER_CHECK(prof_h.find("log_memory_report") == std::string::npos);
  LATTER_CHECK(prof_h.find("[PROF:TASK]") == std::string::npos);
  // Multi-turn VA session profiling resets va_elapsed at both WW_VERIFY_START and VA_LISTEN_START
  // (preventing Turn 2 wake-word verification from showing Turn 1's cumulative duration) and wraps cleanly.
  {
    FlightRecorderStats fr{};
    LATTER_CHECK(update_va_profile_elapsed_ms(fr, "VA_DRAIN_FINISH", 500U) == 0U);
    LATTER_CHECK(update_va_profile_elapsed_ms(fr, "WW_VERIFY_START", 10000U) == 0U);
    LATTER_CHECK(update_va_profile_elapsed_ms(fr, "VA_WW_VERIFIED", 10350U) == 350U);
    LATTER_CHECK(update_va_profile_elapsed_ms(fr, "VA_LISTEN_START", 10550U) == 0U);
    LATTER_CHECK(update_va_profile_elapsed_ms(fr, "VA_DRAIN_FINISH", 16830U) == 6280U);
    // Turn 2: WW_VERIFY_START must reset va_elapsed to 0 ms (not ~7826 ms from Turn 1)
    LATTER_CHECK(update_va_profile_elapsed_ms(fr, "WW_VERIFY_START", 18376U) == 0U);
    LATTER_CHECK(update_va_profile_elapsed_ms(fr, "VA_WW_VERIFIED", 18992U) == 616U);
    // Rollover across UINT32_MAX
    LATTER_CHECK(update_va_profile_elapsed_ms(fr, "VA_LISTEN_START", 0xFFFFFF00U) == 0U);
    LATTER_CHECK(update_va_profile_elapsed_ms(fr, "VA_VAD_START", 0x00000100U) == 512U);
  }
  // on_sound_player_play() filters strictly to Chime* stages (not AlarmWaitPlayStart)
  const std::string rt_audio_cpp = read_repo_file("../../components/latter_core/latter_runtime_audio.cpp");
  const size_t play_fn_pos = rt_audio_cpp.find("void LatterRuntime::on_sound_player_play()");
  const size_t idle_fn_pos = rt_audio_cpp.find("void LatterRuntime::on_sound_player_idle()");
  LATTER_CHECK(play_fn_pos != std::string::npos && idle_fn_pos != std::string::npos && play_fn_pos < idle_fn_pos);
  const std::string play_fn_body = rt_audio_cpp.substr(play_fn_pos, idle_fn_pos - play_fn_pos);
  LATTER_CHECK(play_fn_body.find("SoundStage::ChimeWaitPlayStart") != std::string::npos);
  LATTER_CHECK(play_fn_body.find("this->sound_stage_ != SoundStage::Idle") == std::string::npos);
  LATTER_CHECK(disp_fw_yaml.find("boot_log_buffer_size: 1kB") != std::string::npos);
  LATTER_CHECK(disp_fw_yaml.find("PROF: INFO") == std::string::npos);
  LATTER_CHECK(disp_fw_yaml.find("logger:") != std::string::npos);
  LATTER_CHECK(disp_fw_yaml.find("safe_mode:") != std::string::npos);
  LATTER_CHECK(disp_fw_yaml.find("!include gui.yaml") != std::string::npos);
  LATTER_CHECK(dev_sync_cpp.find("profiler_start(") != std::string::npos);
  LATTER_CHECK(dev_sync_cpp.find("log_heap_summary()") != std::string::npos);
  LATTER_CHECK(rt_cpp_prof.find("profiler_is_expired(") != std::string::npos);
  LATTER_CHECK(rt_cpp_prof.find("profiler_stop()") != std::string::npos);
  LATTER_CHECK(rt_cpp_prof.find("Entering hibernate (reason=%s") != std::string::npos);
  LATTER_CHECK(rt_cpp_prof.find("900000U") != std::string::npos);
  LATTER_CHECK(sys_core_yaml.find("platform: wifi_signal") == std::string::npos);
  LATTER_CHECK(sys_core_yaml.find("platform: wifi_info") == std::string::npos);
  LATTER_CHECK(s3_chip_yaml.find("delta: 2.0") != std::string::npos);
  LATTER_CHECK(s3_chip_yaml.find("latter_ip_address") != std::string::npos);
  LATTER_CHECK(c6_radio_yaml.find("delta: 2.0") != std::string::npos);
  LATTER_CHECK(c6_radio_yaml.find("latter_ip_address") != std::string::npos);
  LATTER_CHECK(batt_svc_yaml.find("delta: 0.01") != std::string::npos);
  LATTER_CHECK(pwr_batt_cpp.find("!bm.fault && profiler_enabled()") != std::string::npos);

  // Main-loop stall guard OTA pre-begin threshold & cross-core ordering invariants.
  static_assert(kStallAbortMs == 30000U);
  static_assert(kStallOtaAbortMs == 150000U);
  LATTER_CHECK(stall_source_is_ota("esphome.ota"));
  LATTER_CHECK(stall_source_is_ota("esphome.ota/ota_on_begin"));
  LATTER_CHECK(stall_source_is_ota("http_request.ota"));
  LATTER_CHECK(stall_source_is_ota("http_request.ota/flash"));
  LATTER_CHECK(!stall_source_is_ota("esphome.ota_other"));
  LATTER_CHECK(!stall_source_is_ota("api"));
  LATTER_CHECK(!stall_source_is_ota("wifi"));
  LATTER_CHECK(!stall_source_is_ota(""));
  LATTER_CHECK(stall_abort_threshold_ms("esphome.ota") == kStallOtaAbortMs);
  LATTER_CHECK(stall_abort_threshold_ms("esphome.ota/ota_on_begin") == kStallOtaAbortMs);
  LATTER_CHECK(stall_abort_threshold_ms("http_request.ota") == kStallOtaAbortMs);
  LATTER_CHECK(stall_abort_threshold_ms("http_request.ota/flash") == kStallOtaAbortMs);
  LATTER_CHECK(stall_abort_threshold_ms("esphome.ota_other") == kStallAbortMs);
  LATTER_CHECK(stall_abort_threshold_ms("api") == kStallAbortMs);
  LATTER_CHECK(stall_abort_threshold_ms("wifi") == kStallAbortMs);
  LATTER_CHECK(stall_abort_threshold_ms("") == kStallAbortMs);

  const std::string stall_cpp = read_repo_file("../../components/latter_core/pm_telemetry_stall.cpp");
  LATTER_CHECK(stall_cpp.find("stall_abort_threshold_ms(rec.source)") != std::string::npos);
  LATTER_CHECK(stall_cpp.find("g.paused.store(paused, std::memory_order_release)") != std::string::npos);
  LATTER_CHECK(stall_cpp.find("g.paused.load(std::memory_order_acquire)") != std::string::npos);
  const size_t start_fn_pos = stall_cpp.find("void start_stall_guard()");
  const size_t loop_task_pos = stall_cpp.find("g_stall_loop_task = xTaskGetCurrentTaskHandle();", start_fn_pos);
  const size_t boot_log_pos = stall_cpp.find("log_stall_summary();", start_fn_pos);
  LATTER_CHECK(start_fn_pos != std::string::npos && loop_task_pos != std::string::npos &&
               boot_log_pos != std::string::npos && boot_log_pos < loop_task_pos);
  LATTER_CHECK(stall_cpp.find("s_stall_rtc_record.magic != kStallLivePersistedMagic") != std::string::npos);
  LATTER_CHECK(rt_cpp_prof.find("clear_persisted_fault_breadcrumbs();") != std::string::npos);

  // Persisted TWDT / stall / light-sleep fault breadcrumbs survive soft reboots/OTA until drained by log viewer
  {
    StallRecord rtc_stall{};
    StallRecord rtc_twdt{};
    rtc_twdt.magic = kTwdtRecordMagic;
    rtc_twdt.blocked_ms = 5120U;
    std::snprintf(rtc_twdt.source, sizeof(rtc_twdt.source), "%s", "esphome.ota");
    rtc_stall.magic = kStallLiveMagic;
    rtc_stall.blocked_ms = 4900U;
    std::snprintf(rtc_stall.source, sizeof(rtc_stall.source), "%s", "wifi");

    // 1. Immediate WDT reset loads both records and promotes STLV -> STLP so it survives subsequent soft reset
    StallGuardState boot1{};
    reconcile_rtc_fault_records(false, true, rtc_stall, rtc_twdt, boot1);
    LATTER_CHECK(boot1.fault_from_immediate_boot);
    LATTER_CHECK(boot1.previous_twdt.magic == kTwdtRecordMagic &&
                 std::string(boot1.previous_twdt.source) == "esphome.ota");
    LATTER_CHECK(boot1.previous_live.magic == kStallLiveMagic &&
                 std::string(boot1.previous_live.source) == "wifi");
    LATTER_CHECK(rtc_twdt.magic == kTwdtRecordMagic);
    LATTER_CHECK(rtc_stall.magic == kStallLivePersistedMagic);

    // 2. Subsequent clean software reboot / OTA before log viewer connects preserves both with immediate=false
    StallGuardState boot2{};
    reconcile_rtc_fault_records(false, false, rtc_stall, rtc_twdt, boot2);
    LATTER_CHECK(!boot2.fault_from_immediate_boot);
    LATTER_CHECK(boot2.previous_twdt.magic == kTwdtRecordMagic &&
                 std::string(boot2.previous_twdt.source) == "esphome.ota");
    LATTER_CHECK(boot2.previous_live.magic == kStallLivePersistedMagic &&
                 std::string(boot2.previous_live.source) == "wifi");
    LATTER_CHECK(rtc_twdt.magic == kTwdtRecordMagic);
    LATTER_CHECK(rtc_stall.magic == kStallLivePersistedMagic);

    // 3. Stall-abort record survives soft reset with fault_from_immediate_boot=false (won't fake reset=stall)
    rtc_stall.magic = kStallRecordMagic;
    StallGuardState boot3{};
    reconcile_rtc_fault_records(false, false, rtc_stall, rtc_twdt, boot3);
    LATTER_CHECK(!boot3.fault_from_immediate_boot);
    LATTER_CHECK(boot3.previous_boot.magic == kStallRecordMagic);
    LATTER_CHECK(rtc_stall.magic == kStallRecordMagic);

    // 4. Non-crashing transient STLV is discarded on clean software reboot
    rtc_stall.magic = kStallLiveMagic;
    rtc_twdt.magic = 0U;
    StallGuardState boot4{};
    reconcile_rtc_fault_records(false, false, rtc_stall, rtc_twdt, boot4);
    LATTER_CHECK(boot4.previous_live.magic == 0U && rtc_stall.magic == 0U);

    // 5. Cold power-on/brownout wipes uninitialized .noinit magics
    rtc_stall.magic = kStallRecordMagic;
    rtc_twdt.magic = kTwdtRecordMagic;
    StallGuardState boot5{};
    reconcile_rtc_fault_records(true, false, rtc_stall, rtc_twdt, boot5);
    LATTER_CHECK(boot5.previous_boot.magic == 0U && boot5.previous_twdt.magic == 0U);
    LATTER_CHECK(rtc_stall.magic == 0U && rtc_twdt.magic == 0U);

    // 6. Light-sleep crash crumb persists across WDT -> warm soft reboot, wiped on cold boot
    PmCrumb pm_act{};
    PmCrumb pm_pers{};
    PmCrumb pm_prev1{};
    pm_act.magic = kPmCrumbMagic;
    pm_act.seq = 42U;
    reconcile_pm_crumb_records(false, true, pm_act, pm_pers, pm_prev1);
    LATTER_CHECK(pm_prev1.magic == kPmCrumbMagic && pm_prev1.seq == 42U);
    LATTER_CHECK(pm_pers.magic == kPmCrumbPersistedMagic && pm_act.magic == 0U);

    PmCrumb pm_prev2{};
    reconcile_pm_crumb_records(false, false, pm_act, pm_pers, pm_prev2);
    LATTER_CHECK(pm_prev2.magic == kPmCrumbMagic && pm_prev2.seq == 42U);
    LATTER_CHECK(pm_pers.magic == kPmCrumbPersistedMagic);

    PmCrumb pm_prev3{};
    reconcile_pm_crumb_records(true, false, pm_act, pm_pers, pm_prev3);
    LATTER_CHECK(pm_prev3.magic == 0U && pm_pers.magic == 0U);
  }
}

void test_compiled_camera_and_power_supervisors() {
  using namespace latter_core;

  reset_runtime_state();
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};

  // Camera supervisor: HUD auto-hide after 6 s when not talking/touching
  rs.nav.gui_page = PageId::CAMERAS;
  rs.nav.display_power_state = 0;
  rs.cameras.tab = CamerasTab::SINGLE;
  rs.cameras.hud_active = true;
  rs.cameras.hud_timer = 1000U;
  cameras_state().camera_stream_url = "http://127.0.0.1/mjpeg";
  reset_test_spies();
  camera_supervisor_controller().step_250ms(7500U);
  LATTER_CHECK(!rs.cameras.hud_active);
  LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls > 0 &&
               spy_ui_bridge().schedule_disp_calls > 0 &&
               spy_runtime().sync_camera_stream_calls > 0);

  // Power supervisor 1s: forgotten game exits after 3 min untouched
  rs.nav.gui_page = PageId::GAMES;
  rs.nav.active_game = 1;
  rs.nav.sleep_start_time = 1000U;
  last_screen_wake_ms() = 1000U;
  reset_test_spies();
  spy_runtime().panel_on = true;
  spy_ui_bridge().last_touch_override = 1000U;
  run_power_supervisor_1s(182000U);
  LATTER_CHECK(rs.nav.active_game == 0);
  LATTER_CHECK(spy_runtime().stop_alarm_sound_calls > 0 && spy_ui_bridge().teardown_active_app_calls > 0);

  // Video client connect timeout budget (D-068) decoupled from teardown wait
  LATTER_CHECK(kVideoHttpConnectTimeoutMs == 8000U);
  LATTER_CHECK(kVideoStopWaitTimeoutMs == 2500U);

  // Power supervisor 1s: Cameras stay open indefinitely on USB/stationary and sleep in-place on battery
  reset_runtime_state();
  prefs = PersistedDevicePrefs{};
  prefs.home_screen_enabled = true;
  prefs.return_to_home_timeout = 1U;  // 2 min
  prefs.battery_screen_timeout = 1U;  // 30 s
  rs.nav.display_power_state = 0;
  rs.nav.gui_page = PageId::CAMERAS;
  rs.cameras.tab = CamerasTab::SINGLE;
  rs.cameras.selected_idx = 2;
  cameras_state().records = {
      CameraRecord{"camera.front", "Front", "", 9U, ""},
      CameraRecord{"camera.back", "Back", "", 9U, ""},
      CameraRecord{"camera.driveway", "Driveway", "", 9U, ""},
  };
  last_screen_wake_ms() = 1000U;
  display_lifecycle().on_boot_active(1000U, rs.nav.display_power_state, rs.nav.sleep_start_time,
                                     rs.nav.standby_entered_ms);
  rs.hw_usb_connected = true;
  reset_test_spies();
  spy_runtime().panel_on = true;
  spy_ui_bridge().last_touch_override = 1000U;
  run_power_supervisor_1s(306000U);
  LATTER_CHECK(spy_ui_bridge().navigate_home_calls == 0 &&
               spy_runtime().enter_screensaver_calls == 0 &&
               spy_runtime().turn_screen_off_calls == 0);
  LATTER_CHECK(rs.nav.gui_page == PageId::CAMERAS && rs.cameras.tab == CamerasTab::SINGLE &&
               rs.cameras.selected_idx == 2);
#if !LATTER_IS_STATIONARY
  rs.hw_usb_connected = false;
  display_lifecycle().on_boot_active(1000U, rs.nav.display_power_state, rs.nav.sleep_start_time,
                                     rs.nav.standby_entered_ms);
  reset_test_spies();
  spy_runtime().panel_on = true;
  spy_ui_bridge().last_touch_override = 1000U;
  run_power_supervisor_1s(125000U);
  LATTER_CHECK(spy_ui_bridge().navigate_home_calls == 0 &&
               spy_runtime().enter_screensaver_calls == 0 &&
               spy_runtime().turn_screen_off_calls == 0);
  display_lifecycle().on_boot_active(1000U, rs.nav.display_power_state, rs.nav.sleep_start_time,
                                     rs.nav.standby_entered_ms);
  reset_test_spies();
  spy_runtime().panel_on = true;
  spy_ui_bridge().last_touch_override = 1000U;
  run_power_supervisor_1s(306000U);
  LATTER_CHECK(spy_ui_bridge().navigate_home_calls == 0 &&
               (spy_runtime().enter_screensaver_calls > 0 || spy_runtime().turn_screen_off_calls > 0));
  LATTER_CHECK(rs.nav.gui_page == PageId::CAMERAS && rs.cameras.tab == CamerasTab::SINGLE &&
               rs.cameras.selected_idx == 2);
#endif

  // Extracted audio lifecycle & 1s supervisor helpers
  reset_runtime_state();
  auto &r_au = runtime_state();
  auto &p_au = persisted_prefs();
  p_au = PersistedDevicePrefs{};
  // Default Slightly sensitive cutoffs (Voice PE baselines)
  const auto cutoffs_def = resolve_wake_word_cutoffs();
  LATTER_CHECK(cutoffs_def.okay_nabu == 217U && cutoffs_def.hey_jarvis == 247U &&
               cutoffs_def.hey_mycroft == 253U);
  // Moderately sensitive cutoffs
  p_au.ww_sens_okay_nabu = 1;
  p_au.ww_sens_hey_jarvis = 1;
  p_au.ww_sens_hey_mycroft = 1;
  const auto cutoffs_mod = resolve_wake_word_cutoffs();
  LATTER_CHECK(cutoffs_mod.okay_nabu == 176U && cutoffs_mod.hey_jarvis == 235U &&
               cutoffs_mod.hey_mycroft == 242U);
  // Very sensitive cutoffs
  p_au.ww_sens_okay_nabu = 2;
  p_au.ww_sens_hey_jarvis = 2;
  p_au.ww_sens_hey_mycroft = 2;
  const auto cutoffs_very = resolve_wake_word_cutoffs();
  LATTER_CHECK(cutoffs_very.okay_nabu == 143U && cutoffs_very.hey_jarvis == 212U &&
               cutoffs_very.hey_mycroft == 237U);
  // Custom cutoffs with [77..254] defensive clamping
  p_au.ww_sens_okay_nabu = 3;
  p_au.ww_cutoff_okay_nabu = 230U;
  p_au.ww_sens_hey_jarvis = 3;
  p_au.ww_cutoff_hey_jarvis = 255U;  // clamps to 254
  p_au.ww_sens_hey_mycroft = 3;
  p_au.ww_cutoff_hey_mycroft = 0U;   // clamps to 77
  const auto cutoffs_custom = resolve_wake_word_cutoffs();
  LATTER_CHECK(cutoffs_custom.okay_nabu == 230U && cutoffs_custom.hey_jarvis == 254U &&
               cutoffs_custom.hey_mycroft == 77U);
  // Server-verified wake_word_audio cutoffs (Voice PE verified presets 128/102/77 across all 3 models;
  // Custom stays clamped to [77..254])
  const auto cutoffs_custom_v = resolve_wake_word_cutoffs(true);
  LATTER_CHECK(cutoffs_custom_v.okay_nabu == 230U && cutoffs_custom_v.hey_jarvis == 254U &&
               cutoffs_custom_v.hey_mycroft == 77U);
  p_au = PersistedDevicePrefs{};
  const auto cutoffs_def_v = resolve_wake_word_cutoffs(true);
  LATTER_CHECK(cutoffs_def_v.okay_nabu == 128U && cutoffs_def_v.hey_jarvis == 128U &&
               cutoffs_def_v.hey_mycroft == 128U);
  p_au.ww_sens_okay_nabu = 1;
  p_au.ww_sens_hey_jarvis = 1;
  p_au.ww_sens_hey_mycroft = 1;
  const auto cutoffs_mod_v = resolve_wake_word_cutoffs(true);
  LATTER_CHECK(cutoffs_mod_v.okay_nabu == 102U && cutoffs_mod_v.hey_jarvis == 102U &&
               cutoffs_mod_v.hey_mycroft == 102U);
  p_au.ww_sens_okay_nabu = 2;
  p_au.ww_sens_hey_jarvis = 2;
  p_au.ww_sens_hey_mycroft = 2;
  const auto cutoffs_very_v = resolve_wake_word_cutoffs(true);
  LATTER_CHECK(cutoffs_very_v.okay_nabu == 77U && cutoffs_very_v.hey_jarvis == 77U &&
               cutoffs_very_v.hey_mycroft == 77U);
  p_au = PersistedDevicePrefs{};

  p_au.wake_word_mode = 1;  // Docked Only (opts: Disabled=0, Docked Only=1, Always On=2 -> check helper with explicit strings via pref index)
  // Verify should_audio_codecs_standby & should_wake_word_run under active wake word mode
  {
    uint32_t eff = 0U;
    PrefMask cm{};
    (void)set_pref_by_key_str(p_au, PrefKey::WAKE_WORD_MODE, "Docked Only", cm, eff);
    LATTER_CHECK(!should_audio_codecs_standby(true, false));
    LATTER_CHECK(should_audio_codecs_standby(false, false));
    LATTER_CHECK(!should_audio_codecs_standby(false, true));

    AudioHwSnapshot hw{};
    hw.wifi_connected = true;
    r_au.hw_usb_connected = true;
    LATTER_CHECK(!should_wake_word_run(11000U, hw));  // <12s boot holdoff
    LATTER_CHECK(should_wake_word_run(13000U, hw));

    reset_test_spies();
    audio_1s_supervisor().step_1s(13000U, hw);
    LATTER_CHECK(spy_runtime().apply_wake_word_sensitivities_calls == 1 && spy_runtime().cancel_va_calls == 0);
    reset_test_spies();
    audio_1s_supervisor().step_1s(14000U, hw);
    LATTER_CHECK(spy_runtime().sync_audio_hw_calls == 1 && spy_runtime().cancel_va_calls == 0);

    // Stuck VA watchdog (>35s idle with va_running == false)
    r_au.voice.active = true;
    reset_test_spies();
    audio_1s_supervisor().step_1s(15000U, hw);
    LATTER_CHECK(spy_runtime().cancel_va_calls == 0);
    audio_1s_supervisor().step_1s(51000U, hw);
    LATTER_CHECK(spy_runtime().cancel_va_calls == 1);
    r_au.voice.active = false;
  }

  // Silent wake-word verification lifecycle (ESPHome 2026.12 wake_word_audio)
  {
    r_au.nav.gui_page = PageId::WEATHER;
    r_au.nav.display_power_state = 2;
    r_au.voice.return_page = PageId::HOME;
    r_au.voice.last_detected_wake_word = "Okay Nabu";
    va_display_restore().armed = false;
    begin_va_wake_word_verify_state(58000U);
    LATTER_CHECK(r_au.voice.wake_word_verifying && !r_au.voice.active && !r_au.voice.tts_received);
    LATTER_CHECK(!va_display_restore().armed);
    AudioHwSnapshot hw_v{};
    hw_v.wifi_connected = true;
    r_au.hw_usb_connected = true;
    LATTER_CHECK(!should_wake_word_run(58500U, hw_v));
    LATTER_CHECK(!can_finish_media_idle(hw_v));
    finish_va_wake_word_rejected_state();
    LATTER_CHECK(!r_au.voice.wake_word_verifying && !r_au.voice.active &&
                 r_au.voice.last_detected_wake_word.empty() && !va_display_restore().armed);
    LATTER_CHECK(radio_boost_until_ms() == 0U && r_au.nav.gui_page == PageId::WEATHER);
    LATTER_CHECK(should_wake_word_run(59000U, hw_v));

    // Preempt / cancel / error during silent verification clear flag without jumping pages
    begin_va_wake_word_verify_state(59100U);
    LATTER_CHECK(preempt_va_for_alert_state(59200U, false));
    LATTER_CHECK(!r_au.voice.wake_word_verifying && r_au.nav.gui_page == PageId::WEATHER);

    begin_va_wake_word_verify_state(59300U);
    cancel_va_session_state(true);
    LATTER_CHECK(!r_au.voice.wake_word_verifying && r_au.nav.gui_page == PageId::WEATHER);

    begin_va_wake_word_verify_state(59400U);
    (void)handle_va_error_state(59500U);
    LATTER_CHECK(!r_au.voice.wake_word_verifying && r_au.nav.gui_page == PageId::WEATHER);

    // Confirmation transitions cleanly into active VA session and clears wake_word_verifying
    begin_va_wake_word_verify_state(59600U);
    p_au.wake_screen_on_assist = true;
    LATTER_CHECK(begin_va_session_state(59700U, false, true));
    LATTER_CHECK(!r_au.voice.wake_word_verifying && r_au.voice.active && r_au.voice.return_page == PageId::WEATHER);
    (void)finish_va_tts_drain_state();
  }

  // VA session start, TTS drain finish, preempt, cancel, pause/resume & dictation
  r_au.nav.gui_page = PageId::MUSIC;
  r_au.nav.display_power_state = 2;
  p_au.wake_screen_on_assist = true;
  LATTER_CHECK(begin_va_session_state(60000U, false, true));
  LATTER_CHECK(r_au.voice.active && r_au.voice.return_page == PageId::MUSIC);
  r_au.nav.gui_page = PageId::HOME;
  LATTER_CHECK(finish_va_tts_drain_state());  // restored return_page == MUSIC -> fetch_remote_art
  LATTER_CHECK(!r_au.voice.active && r_au.nav.gui_page == PageId::MUSIC);

  r_au.voice.status_text = "Listening";
  r_au.voice.return_page = PageId::HOME;
  LATTER_CHECK(preempt_va_for_alert_state(62000U, false));
  LATTER_CHECK(r_au.voice.was_cancelled && r_au.nav.gui_page == PageId::HOME);

  r_au.voice.active = true;
  r_au.voice.return_page = PageId::WEATHER;
  cancel_va_session_state(true);
  LATTER_CHECK(!r_au.voice.active && r_au.voice.was_cancelled && r_au.nav.gui_page == PageId::WEATHER);

  // Pause & Resume music branches
  LATTER_CHECK(prepare_pause_all_music_for_va(true, 63000U));
  LATTER_CHECK(r_au.voice.resume_music_after);
  media_state().is_local = true;
  r_au.music.active_speaker_entity.clear();
  LATTER_CHECK(prepare_resume_music_after_va(false, 64000U) == ResumeMusicBranch::ResumeLocal);
  LATTER_CHECK(audio_session().last_resume_branch() == ResumeMusicBranch::ResumeLocal);
  LATTER_CHECK(prepare_resume_music_after_va(false, 65000U) == ResumeMusicBranch::IdleMute);
  r_au.alarms.ringing = true;
  LATTER_CHECK(prepare_resume_music_after_va(false, 66000U) == ResumeMusicBranch::RingingAbort);
  r_au.alarms.ringing = false;

  // Media idle finish + dictation start
  AudioHwSnapshot idle_hw{};
  LATTER_CHECK(can_finish_media_idle(idle_hw));
  {
    AudioHwSnapshot busy = idle_hw;
    busy.phys_spk_running = true;
    LATTER_CHECK(!can_finish_media_idle(busy));
    busy = idle_hw;
    busy.phys_spk_buffered = true;
    LATTER_CHECK(!can_finish_media_idle(busy));
    busy = idle_hw;
    busy.snd_mix_running = true;
    LATTER_CHECK(!can_finish_media_idle(busy));
    busy = idle_hw;
    busy.sound_player_playing = true;
    LATTER_CHECK(!can_finish_media_idle(busy));
    r_au.alert.chime_active = true;
    LATTER_CHECK(!can_finish_media_idle(idle_hw));
    r_au.alert.chime_active = false;
  }
  r_au.nav.display_power_state = 2;
  r_au.hw_usb_connected = false;
  r_au.nav.sleep_start_time = 0U;
  (void)apply_media_idle_finish_state(67000U);
  LATTER_CHECK(r_au.nav.sleep_start_time == 67000U);
  LATTER_CHECK(!begin_dictation_session_state(DictationTarget::Broadcast, false, 68000U));
  start_broadcast_dictation(69000U, r_au);
  LATTER_CHECK(begin_dictation_session_state(DictationTarget::Broadcast, true, 69000U) &&
               r_au.intercom.broadcast_dictation_active);
  start_remote_dictation(69500U);
  LATTER_CHECK(!begin_dictation_session_state(DictationTarget::Remote, false, 69500U));
  LATTER_CHECK(!r_au.remote.dictation_active && r_au.remote.action_feedback == "Assist pipeline offline");
  start_remote_dictation(70000U);
  LATTER_CHECK(begin_dictation_session_state(DictationTarget::Remote, true, 70000U) &&
               r_au.remote.dictation_active);
  LATTER_CHECK(r_au.remote.dictation_active && r_au.remote.action_feedback == "Listening...");
  LATTER_CHECK(preempt_va_for_alert_state(70500U, true));
  LATTER_CHECK(!r_au.remote.dictation_active);

  // Single-owner resolve_audio_hw_state() matrix & regression checks
  {
    reset_runtime_state();
    audio_arbitrator().reset();
    audio_session().reset();
    audio_1s_supervisor().reset();
    auto &rs_hw = runtime_state();
    auto &p_hw = persisted_prefs();
    p_hw = PersistedDevicePrefs{};
    uint32_t eff = 0U;
    PrefMask cm{};

    // 1. Battery idle: Docked Only unplugged -> codecs standby, MWW off; plugged -> MWW on, codecs awake
    (void)set_pref_by_key_str(p_hw, PrefKey::WAKE_WORD_MODE, "Docked Only", cm, eff);
    AudioHwSnapshot hw{};
    hw.wifi_connected = true;
    rs_hw.hw_usb_connected = false;
    auto d = resolve_audio_hw_state(20000U, hw);
    LATTER_CHECK(!d.speaker_path_on && d.dac_muted && !d.mww_should_run && d.codecs_standby && !d.mic_muted);
    rs_hw.hw_usb_connected = true;
    d = resolve_audio_hw_state(20000U, hw);
    LATTER_CHECK(!d.speaker_path_on && d.dac_muted && d.mww_should_run && !d.codecs_standby);

    // 2. Bedtime + bedtime_mute_wake_word on battery with Always On -> MWW paused AND codecs standby!
    (void)set_pref_by_key_str(p_hw, PrefKey::WAKE_WORD_MODE, "Always On", cm, eff);
    rs_hw.hw_usb_connected = false;
    p_hw.bedtime_active = true;
    p_hw.bedtime_mute_wake_word = true;
    d = resolve_audio_hw_state(21000U, hw);
    LATTER_CHECK(!d.mww_should_run && d.codecs_standby);
    p_hw.bedtime_active = false;
    d = resolve_audio_hw_state(21000U, hw);
    LATTER_CHECK(d.mww_should_run && !d.codecs_standby);

    // 3. BUG-7 regression: local music playing -> inline dictation mutes speaker -> dictation ends -> music unmutes!
    hw.mp_playing = true;
    d = resolve_audio_hw_state(22000U, hw);
    LATTER_CHECK(d.speaker_path_on && !d.dac_muted && !d.media_ducked && !d.mww_should_run && !d.codecs_standby);
    start_remote_dictation(22100U);
    (void)begin_dictation_session_state(DictationTarget::Remote, true, 22100U);
    d = resolve_audio_hw_state(22100U, hw, kHwHintCaptureMute);
    LATTER_CHECK(!d.speaker_path_on && d.dac_muted && d.media_ducked && !d.mww_should_run);
    // step_1s also suppresses MWW during active dictation (BUG-5 fix)
    AudioHwSnapshot dict_hw{};
    dict_hw.wifi_connected = true;
    dict_hw.mww_running = false;
    reset_test_spies();
    audio_1s_supervisor().step_1s(22200U, dict_hw);  // init_ww
    reset_test_spies();
    audio_1s_supervisor().step_1s(23200U, dict_hw);
    LATTER_CHECK(spy_runtime().sync_audio_hw_calls == 0);
    // Finish dictation -> speaker path & DAC immediately recover for playing local music
    (void)handle_va_stt_end_dictation("hello", 23300U);
    d = resolve_audio_hw_state(23300U, hw);
    LATTER_CHECK(d.speaker_path_on && !d.dac_muted && !d.media_ducked);
    hw.mp_playing = false;

    // 4. BUG-1 regression: screen-off while announcement or sound is active keeps speaker ON & codecs awake
    rs_hw.nav.display_power_state = 2;
    (void)set_pref_by_key_str(p_hw, PrefKey::WAKE_WORD_MODE, "Disabled", cm, eff);
    hw.mp_announcing = true;
    d = resolve_audio_hw_state(24000U, hw);
    LATTER_CHECK(d.speaker_path_on && !d.dac_muted && !d.codecs_standby && d.media_ducked);
    hw.mp_announcing = false;

    // 5. D-006: Alarm ringing preempts VA/dictation and ducks music with 50ms ramp
    rs_hw.voice.active = true;
    rs_hw.alarms.ringing = true;
    d = resolve_audio_hw_state(25000U, hw);
    LATTER_CHECK(d.speaker_path_on && !d.dac_muted && d.media_ducked && d.duck_duration_ms == 50U);
    rs_hw.alarms.ringing = false;
    rs_hw.voice.active = false;

    // 5a. Alert chimes duck media + set volume_mode_hint=2 (alert_volume); game SFX stay on media_volume without ducking
    d = resolve_audio_hw_state(25020U, hw, kHwHintForceSpeaker | kHwHintAlertChimeVol);
    LATTER_CHECK(d.speaker_path_on && !d.dac_muted && d.media_ducked &&
                 d.duck_duration_ms == 50U && d.volume_mode_hint == 2);
    rs_hw.alert.chime_active = true;
    d = resolve_audio_hw_state(25030U, hw);
    LATTER_CHECK(d.speaker_path_on && !d.dac_muted && d.media_ducked &&
                 d.duck_duration_ms == 50U && d.volume_mode_hint == 2);
    rs_hw.alert.chime_active = false;
    rs_hw.nav.gui_page = PageId::GAMES;
    rs_hw.nav.active_game = 1;
    d = resolve_audio_hw_state(25040U, hw, kHwHintForceSpeaker);
    LATTER_CHECK(d.speaker_path_on && !d.dac_muted && !d.media_ducked && d.volume_mode_hint == 0);
    rs_hw.nav.active_game = 0;

    // 5b. Idle I2S MCLK gate protection: active physical_speaker DMA tail or buffered audio holds
    // codecs awake, and Audio1sSupervisorController::step_1s triggers re-sync on DMA stop edge.
    (void)set_pref_by_key_str(p_hw, PrefKey::WAKE_WORD_MODE, "Docked Only", cm, eff);
    rs_hw.hw_usb_connected = false;
    hw.phys_spk_running = true;
    d = resolve_audio_hw_state(25100U, hw);
    LATTER_CHECK(!d.codecs_standby);
    hw.phys_spk_running = false;
    hw.phys_spk_buffered = true;
    d = resolve_audio_hw_state(25200U, hw);
    LATTER_CHECK(!d.codecs_standby);
    hw.phys_spk_buffered = false;
    d = resolve_audio_hw_state(25300U, hw);
    LATTER_CHECK(d.codecs_standby);

    Audio1sSupervisorController sup_dma{};
    AudioHwSnapshot dma_hw{};
    dma_hw.wifi_connected = true;
    reset_test_spies();
    sup_dma.step_1s(13000U, dma_hw);  // init_ww
    dma_hw.phys_spk_running = true;
    reset_test_spies();
    sup_dma.step_1s(14000U, dma_hw);
    LATTER_CHECK(spy_runtime().sync_audio_hw_calls == 0);
    dma_hw.phys_spk_running = false;
    reset_test_spies();
    sup_dma.step_1s(15000U, dma_hw);
    LATTER_CHECK(spy_runtime().sync_audio_hw_calls == 1);
    reset_test_spies();
    sup_dma.step_1s(16000U, dma_hw);
    LATTER_CHECK(spy_runtime().sync_audio_hw_calls == 0);
    dma_hw.mic_running = true;
    reset_test_spies();
    sup_dma.step_1s(17000U, dma_hw);
    LATTER_CHECK(spy_runtime().sync_audio_hw_calls == 0);
    dma_hw.mic_running = false;
    reset_test_spies();
    sup_dma.step_1s(18000U, dma_hw);
    LATTER_CHECK(spy_runtime().sync_audio_hw_calls == 1);
    reset_test_spies();
    sup_dma.step_1s(19000U, dma_hw);
    LATTER_CHECK(spy_runtime().sync_audio_hw_calls == 0);

    // 6. Multi-turn echo gate mutes mic & restores AudioSessionPhase::VaListening after SettleUnmute
    rs_hw.voice.active = true;
    audio_arbitrator().arm_echo_gate(26000U, 500U);
    d = resolve_audio_hw_state(26050U, hw, kHwHintCaptureMute);
    LATTER_CHECK(d.mic_muted && !d.speaker_path_on && d.dac_muted);
    AudioArbitratorInputs a_in{};
    (void)audio_arbitrator().step(26100U, a_in);
    (void)audio_arbitrator().step(26250U, a_in);
    LATTER_CHECK(audio_session().phase() == AudioSessionPhase::VaListening);
    d = resolve_audio_hw_state(26300U, hw, kHwHintCaptureMute);
    LATTER_CHECK(!d.mic_muted);
    // Active VA TTS mutes mic to avoid self-triggering continue_conversation_
    hw.mp_announcing = true;
    d = resolve_audio_hw_state(26400U, hw);
    LATTER_CHECK(d.mic_muted && d.speaker_path_on && !d.dac_muted);
    hw.mp_announcing = false;
    rs_hw.voice.active = false;

    // 7. True two-way intercom call keeps speaker ON + ducks music + stops MWW + unmutes mic
    intercom_call_state().state = "active";
    intercom_call_state().duplex = "full";
    cam_call_active() = true;
    d = resolve_audio_hw_state(27000U, hw);
    LATTER_CHECK(d.speaker_path_on && !d.dac_muted && d.media_ducked && !d.mww_should_run && !d.mic_muted);
    intercom_call_state().state = "idle";
    intercom_call_state().duplex.clear();
    cam_call_active() = false;

    // 8. Self-expiring dma_drain_mute holds DAC muted while speaker path remains enabled
    hw.mp_playing = true;
    audio_arbitrator().arm_dma_drain_mute(28000U, 400U);
    d = resolve_audio_hw_state(28100U, hw);
    LATTER_CHECK(d.speaker_path_on && d.dac_muted);
    LATTER_CHECK(audio_arbitrator().has_pending_work());
    // Auto-expires after 400 ms even without explicit clear_dma_drain_mute()
    d = resolve_audio_hw_state(28450U, hw);
    LATTER_CHECK(d.speaker_path_on && !d.dac_muted);
    AudioArbitratorInputs arb_in{};
    const auto arb_act = audio_arbitrator().step(28450U, arb_in);
    LATTER_CHECK(arb_act.clear_expired_dma_mute);
    // Explicit clear also unmutes immediately
    audio_arbitrator().arm_dma_drain_mute(28500U, 400U);
    LATTER_CHECK(audio_arbitrator().dma_drain_mute_active(28600U));
    audio_arbitrator().clear_dma_drain_mute();
    d = resolve_audio_hw_state(28600U, hw);
    LATTER_CHECK(d.speaker_path_on && !d.dac_muted);
    // Pre-boost DMA drain mute gating: skips when music volume is already near/above target DAC level
    LATTER_CHECK(needs_pre_boost_dma_drain_mute(0.15f, 80.0f, false));   // 15% < ~38% voice floor -> boost needed
    LATTER_CHECK(!needs_pre_boost_dma_drain_mute(0.50f, 80.0f, false));  // 50% >= voice floor -> no boost jump
    LATTER_CHECK(needs_pre_boost_dma_drain_mute(0.40f, 80.0f, true));    // 40% -> 80% chime -> boost needed
    LATTER_CHECK(!needs_pre_boost_dma_drain_mute(0.85f, 80.0f, true));   // 85% >= 80% chime -> no boost jump

    // 9. Hibernation forces all audio actuators off
    rs_hw.nav.is_hibernating = true;
    d = resolve_audio_hw_state(29000U, hw);
    LATTER_CHECK(!d.speaker_path_on && d.dac_muted && !d.mww_should_run && !d.mic_muted);
    rs_hw.nav.is_hibernating = false;

    // 10. begin_va_tts_response_state & finish_alarm_sound_state
    rs_hw.nav.gui_page = PageId::WEATHER;
    rs_hw.nav.display_power_state = 2;
    p_hw.wake_screen_on_assist = true;
    LATTER_CHECK(begin_va_tts_response_state(30000U, false));
    LATTER_CHECK(rs_hw.voice.active && rs_hw.voice.tts_received && rs_hw.voice.return_page == PageId::WEATHER);
    LATTER_CHECK(audio_session().phase() == AudioSessionPhase::VaSpeaking);
    audio_session().preempt_for_alert(30100U);
    LATTER_CHECK(audio_session().phase() == AudioSessionPhase::AlertRinging);
    finish_alarm_sound_state(false);
    LATTER_CHECK(audio_session().phase() == AudioSessionPhase::Idle);

    // 11. Track 2.4: ES8311/ES7210 codec wake I2C inline retry, snapshot preservation & bounded 1s recovery
#ifdef USE_I2C
    {
      struct MockAudioI2CBus : public esphome::i2c::I2CBus {
        struct WriteRec {
          uint8_t addr{0};
          uint8_t reg{0};
          uint8_t val{0};
        };
        std::vector<WriteRec> writes{};
        int fail_next_writes{0};
        bool fail_all_writes{false};

        esphome::i2c::ErrorCode write_readv(uint8_t addr, const uint8_t *wbuf, size_t wlen,
                                            uint8_t *rbuf, size_t rlen) override {
          if (wbuf != nullptr && wlen >= 1 && rbuf != nullptr && rlen >= 1) {
            rbuf[0] = static_cast<uint8_t>((addr == 0x18 ? 0xA0U : 0x50U) ^ wbuf[0]);
          }
          return esphome::i2c::ERROR_OK;
        }
        esphome::i2c::ErrorCode write(uint8_t addr, const uint8_t *buf, size_t len, bool = true) override {
          if (fail_all_writes) return esphome::i2c::ERROR_UNKNOWN;
          if (fail_next_writes > 0) {
            --fail_next_writes;
            return esphome::i2c::ERROR_UNKNOWN;
          }
          if (buf != nullptr && len >= 2) {
            writes.push_back({addr, buf[0], buf[1]});
          }
          return esphome::i2c::ERROR_OK;
        }
      };

      hal_reset_audio_codec_standby_state();
      MockAudioI2CBus i2c_bus{};
      // Soft-ramp boot config writes ES8311 REG37 = 0x18 when codec driver is enabled.
      hal_configure_es8311_soft_ramp(&i2c_bus);
#if LATTER_DRV_CODEC_ES8311
      LATTER_CHECK(i2c_bus.writes.size() == 1U &&
                   i2c_bus.writes[0].addr == 0x18 &&
                   i2c_bus.writes[0].reg == 0x37 &&
                   i2c_bus.writes[0].val == 0x18);
#else
      LATTER_CHECK(i2c_bus.writes.empty());
#endif
      i2c_bus.writes.clear();
#if !LATTER_IS_STATIONARY && LATTER_DRV_CODEC_ES8311
      // (0) Cold boot wake (standby=false when last_stby < 0) must NOT clobber fresh codec setup registers.
      hal_reset_audio_codec_standby_state();
      hal_set_es8311_es7210_standby(&i2c_bus, false, true, 0);
      LATTER_CHECK(i2c_bus.writes.empty() && !audio_codecs_just_woke() && !audio_codec_wake_retry_pending());

      // (a) Clean standby captures snapshots (including REG37 soft-ramp and ES7210 power regs); single transient NACK on wake heals via inline retry.
      hal_set_es8311_es7210_standby(&i2c_bus, true, true, 0);
      LATTER_CHECK(!audio_codecs_just_woke() && !audio_codec_wake_retry_pending());
      i2c_bus.writes.clear();
      i2c_bus.fail_next_writes = 1;  // Transient NACK on first ES8311 restore register
      hal_set_es8311_es7210_standby(&i2c_bus, false, true, 0);
      LATTER_CHECK(audio_codecs_just_woke() && !audio_codec_wake_retry_pending());
      LATTER_CHECK(i2c_bus.fail_next_writes == 0);
      bool saw_es8311_snap_01 = false;
      bool saw_es8311_snap_37 = false;
      bool saw_es7210_snap_40 = false;
      bool saw_es7210_snap_47 = false;
      for (const auto &w : i2c_bus.writes) {
        if (w.addr == 0x18 && w.reg == 0x01 && w.val == static_cast<uint8_t>(0xA0U ^ 0x01U)) saw_es8311_snap_01 = true;
        if (w.addr == 0x18 && w.reg == 0x37 && w.val == static_cast<uint8_t>(0xA0U ^ 0x37U)) saw_es8311_snap_37 = true;
        if (w.addr == 0x40 && w.reg == 0x40 && w.val == static_cast<uint8_t>(0x50U ^ 0x40U)) saw_es7210_snap_40 = true;
        if (w.addr == 0x40 && w.reg == 0x47 && w.val == static_cast<uint8_t>(0x50U ^ 0x47U)) saw_es7210_snap_47 = true;
      }
      LATTER_CHECK(saw_es8311_snap_01 && saw_es8311_snap_37 && saw_es7210_snap_40 && saw_es7210_snap_47);

      // (b) Persistent wake I2C error retains standby state + snapshots and arms 1s supervisor retry (even during VA).
      hal_set_es8311_es7210_standby(&i2c_bus, true, true, 0);
      i2c_bus.writes.clear();
      i2c_bus.fail_all_writes = true;
      hal_set_es8311_es7210_standby(&i2c_bus, false, true, 0);  // attempt 1
      LATTER_CHECK(!audio_codecs_just_woke() && audio_codec_wake_retry_pending());

      Audio1sSupervisorController sup_retry{};
      AudioHwSnapshot retry_hw{};
      retry_hw.wifi_connected = true;
      reset_test_spies();
      sup_retry.step_1s(13000U, retry_hw);  // init_ww
      rs_hw.voice.active = true;
      reset_test_spies();
      sup_retry.step_1s(14000U, retry_hw);
      LATTER_CHECK(spy_runtime().sync_audio_hw_calls == 1);
      rs_hw.voice.active = false;

      // Subsequent standby call while failed wake retained last_stby==1 must NOT overwrite saved snapshots.
      hal_set_es8311_es7210_standby(&i2c_bus, true, true, 0);
      LATTER_CHECK(!audio_codec_wake_retry_pending() && i2c_bus.writes.empty());

      // Bus clears -> wake restores the ORIGINAL snapshotted values cleanly!
      i2c_bus.fail_all_writes = false;
      hal_set_es8311_es7210_standby(&i2c_bus, false, true, 0);
      LATTER_CHECK(audio_codecs_just_woke() && !audio_codec_wake_retry_pending());
      saw_es8311_snap_01 = false;
      saw_es7210_snap_47 = false;
      for (const auto &w : i2c_bus.writes) {
        if (w.addr == 0x18 && w.reg == 0x01 && w.val == static_cast<uint8_t>(0xA0U ^ 0x01U)) saw_es8311_snap_01 = true;
        if (w.addr == 0x40 && w.reg == 0x47 && w.val == static_cast<uint8_t>(0x50U ^ 0x47U)) saw_es7210_snap_47 = true;
      }
      LATTER_CHECK(saw_es8311_snap_01 && saw_es7210_snap_47);

      // (c) Bounded auto-retry cap: 3 consecutive failures clear pending retry flag so dead hardware won't log-spam.
      hal_set_es8311_es7210_standby(&i2c_bus, true, true, 0);
      i2c_bus.fail_all_writes = true;
      hal_set_es8311_es7210_standby(&i2c_bus, false, true, 0);  // attempt 1 -> pending
      LATTER_CHECK(audio_codec_wake_retry_pending());
      hal_set_es8311_es7210_standby(&i2c_bus, false, true, 0);  // attempt 2 -> pending
      LATTER_CHECK(audio_codec_wake_retry_pending());
      hal_set_es8311_es7210_standby(&i2c_bus, false, true, 0);  // attempt 3 -> capped
      LATTER_CHECK(!audio_codec_wake_retry_pending());
#else
      hal_set_es8311_es7210_standby(&i2c_bus, true, true, 0);
      hal_set_es8311_es7210_standby(&i2c_bus, false, true, 0);
      LATTER_CHECK(i2c_bus.writes.empty() && !audio_codecs_just_woke() && !audio_codec_wake_retry_pending());
#endif
      hal_reset_audio_codec_standby_state();
    }
#endif  // USE_I2C

    // 12. Track 3.3 + ESPHome 2026.12 platform upgrades: is_played_out(), wake_word_audio, task_core,
    // on_client_synced, api_keepalive, and single-key ESPPreferenceObject::sync()
    {
      const std::string rt_cpp_t33 = read_repo_glob("../../components/latter_core", "latter_runtime", ".cpp");
      const std::string rt_h_t33 = read_repo_file("../../components/latter_core/latter_runtime.h");
      const std::string audio_pipe_yaml_chk = read_repo_file("../../modules/audio_pipeline.yaml");
      const std::string va_yaml_chk = read_repo_file("../../modules/voice_assistant.yaml");
      const std::string sys_core_chk = read_repo_file("../../modules/system_core.yaml");
      const std::string nvs_snap_cpp = read_repo_file("../../components/latter_core/state_nvs_snapshot.cpp");
      LATTER_CHECK(rt_h_t33.find("is_played_out()") != std::string::npos);
      LATTER_CHECK(rt_h_t33.find("is_wake_word_audio_active()") != std::string::npos);
      LATTER_CHECK(audio_pipe_yaml_chk.find("on_play:") != std::string::npos);
      LATTER_CHECK(va_yaml_chk.find("delay: 150ms") == std::string::npos);
      LATTER_CHECK(va_yaml_chk.find("task_core: 1") != std::string::npos);
      LATTER_CHECK(va_yaml_chk.find("wake_word_audio:") != std::string::npos);
      LATTER_CHECK(va_yaml_chk.find("on_wake_word_detected:") != std::string::npos);
      LATTER_CHECK(va_yaml_chk.find("on_wake_word_rejected:") != std::string::npos);
      LATTER_CHECK(va_yaml_chk.find("on_client_disconnected:") != std::string::npos);
      LATTER_CHECK(sys_core_chk.find("keepalive: ${api_keepalive}") != std::string::npos);
      LATTER_CHECK(sys_core_chk.find("on_client_synced:") != std::string::npos);
      LATTER_CHECK(nvs_snap_cpp.find("nvs_commit(nvs)") != std::string::npos);
      LATTER_CHECK(nvs_snap_cpp.find("global_preferences->sync()") == std::string::npos);
      LATTER_CHECK(va_yaml_chk.find("delay: 200ms") == std::string::npos);
      LATTER_CHECK(rt_cpp_t33.find("AudioHwStage::") != std::string::npos);
    }

    // 13. Pre-v0.9.0 Batch 1A regression checks: silent wake_word_verifying, IntercomSessionController
    // single-writer cam_listen_active(), CameraRecord u16 caps, and VA timer slot ID clearing.
    {
      reset_runtime_state();
      auto &rs_reg = runtime_state();
      rs_reg.voice.wake_word_verifying = true;
      rs_reg.voice.active = false;
      AudioHwSnapshot v_hw{};
      v_hw.va_running = true;
      v_hw.mp_playing = true;
      const auto d_verify = resolve_audio_hw_state(10000U, v_hw, kHwHintNone);
      LATTER_CHECK(d_verify.speaker_path_on && !d_verify.media_ducked && !d_verify.codecs_standby);

      intercom_session().reset();
      intercom_session().start_listen(10000U);
      LATTER_CHECK(cam_listen_active());
      // Server confirms active listen_only call, then transitions to idle -> clears cleanly.
      intercom_call_state().state = "active";
      intercom_call_state().kind = "doorbell";
      intercom_call_state().duplex = "listen";
      intercom_session().sync_from_call_state(10200U);
      LATTER_CHECK(cam_listen_active() && intercom_session().phase() == IntercomPhase::LiveListenOnly);
      intercom_call_state().state = "idle";
      intercom_call_state().duplex.clear();
      intercom_session().sync_from_call_state(10500U);
      LATTER_CHECK(!cam_listen_active() && intercom_session().phase() == IntercomPhase::Idle);

      std::vector<CameraRecord> cams;
      const int cam_n = parse_cameras_records(
          R"([{"id":"camera.front","n":"Front","a":"porch","c":257,"u":"lock.front"}])", cams);
      LATTER_CHECK(cam_n == 1 && cams[0].caps == 257U && cams[0].has_audio());

      (void)upsert_voice_timer_slot("va_t1", "Pasta", 300, 300, true, 10000U);
      LATTER_CHECK(!timer_slots()[0].id.empty());
      (void)timer_alarm_controller().on_va_timer_finished("va_t1", "Pasta", 11000U);
      LATTER_CHECK(timer_slots()[0].id.empty());
      (void)handle_device_cmd_dismiss_ringing(11500U);
    }

    reset_runtime_state();
    audio_arbitrator().reset();
    audio_session().reset();
    audio_1s_supervisor().reset();
  }
}

void test_video_fetchers_and_intercom() {
  using namespace latter_core;
  using namespace latter_ui;
  reset_runtime_state();

  // 1. MjpegFrameParser boundary extraction edge cases
  LATTER_CHECK(extract_multipart_boundary("multipart/x-mixed-replace").empty());
  LATTER_CHECK(extract_multipart_boundary("multipart/x-mixed-replace; boundary=\"frame;v=1\"").compare("frame;v=1") == 0);
  LATTER_CHECK(extract_multipart_boundary("multipart/x-mixed-replace; boundary=--mybound; charset=utf-8") == "mybound");
  LATTER_CHECK(extract_multipart_boundary("--rawbound") == "rawbound");

  // 2. Oversized Content-Length (> 4x max_frame_bytes) rejected immediately as corrupt (no 1 GB skip stall)
  {
    MjpegFrameParser parser(1024U);
    parser.set_boundary("multipart/x-mixed-replace; boundary=frame");
    std::vector<size_t> got;
    const std::string bad_part =
        "--frame\r\nContent-Type: image/jpeg\r\nContent-Length: 99999999\r\n\r\n"
        "--frame\r\nContent-Type: image/jpeg\r\nContent-Length: 6\r\n\r\n"
        "\xFF\xD8\x11\x22\xFF\xD9\r\n";
    parser.feed(reinterpret_cast<const uint8_t *>(bad_part.data()), bad_part.size(),
                [&](const uint8_t *, size_t n) { got.push_back(n); });
    LATTER_CHECK(parser.frames_corrupt() == 1U);
    LATTER_CHECK(got.size() == 1U && got[0] == 6U);
  }

  // 3. Headerless SCAN_EOI skips embedded EXIF APP1 thumbnail FF D9 before SOS (0xFF 0xDA)
  {
    MjpegFrameParser parser(1024U);
    parser.set_boundary("");
    const uint8_t jpeg_with_exif[] = {
        0xFF, 0xD8,              // SOI
        0xFF, 0xE1, 0x00, 0x0A,  // APP1 length=10 (8 payload bytes)
        0x45, 0x78, 0xFF, 0xD8, 0xAA, 0xBB, 0xFF, 0xD9,  // Embedded thumbnail EOI inside APP1!
        0xFF, 0xDA, 0x00, 0x04, 0x01, 0x02,              // SOS header
        0x55, 0x66,                                      // Entropy scan bytes
        0xFF, 0xD9,                                      // Real outer EOI
    };
    std::vector<size_t> got;
    parser.feed(jpeg_with_exif, sizeof(jpeg_with_exif),
                [&](const uint8_t *, size_t n) { got.push_back(n); });
    LATTER_CHECK(got.size() == 1U && got[0] == sizeof(jpeg_with_exif));
  }

  // 4. ScopedVideoFrame RAII + is_quiesced / stop_and_wait
  {
    auto &vc = video_client();
    vc.reset_for_test();
    LATTER_CHECK(vc.is_quiesced());
    vc.start("http://192.168.1.5:8123/api/latter/camera_stream/dev?w=320&h=240", 320, 240);
    LATTER_CHECK(!vc.is_quiesced());
    static const uint16_t kPx[4] = {0xFFFF, 0x0000, 0xF800, 0x001F};
    vc.inject_host_frame_for_test(kPx, 2, 2);
    {
      ScopedVideoFrame frame;
      LATTER_CHECK(frame.valid() && frame.width() == 2 && frame.height() == 2 && frame.data() == kPx);
      ScopedVideoFrame moved(std::move(frame));
      LATTER_CHECK(!frame.valid() && moved.valid() && moved.data() == kPx);
    }
    LATTER_CHECK(vc.stop_and_wait(500U));
    LATTER_CHECK(vc.is_quiesced() && !vc.has_frame());
    vc.reset_for_test();
  }

  // 5. Single-owner online art, camera visibility, HUD visibility, Grid snapshot URL
  {
    auto &rs = runtime_state();
    auto &prefs = persisted_prefs();
    rs.nav.display_power_state = 0;
    rs.nav.ota_in_progress = false;
    rs.nav.is_hibernating = false;
    LATTER_CHECK(can_fetch_online_art_now(rs, true));
    rs.nav.ota_in_progress = true;
    LATTER_CHECK(!can_fetch_online_art_now(rs, true));
    LATTER_CHECK(!can_fetch_online_art_now(rs, false));
    rs.nav.ota_in_progress = false;

    rs.nav.gui_page = PageId::CAMERAS;
    rs.cameras.quick_reply_open = false;
    rs.nav.quick_actions_open = false;
    rs.nav.shortcut_confirm.open = false;
    LATTER_CHECK(is_camera_stream_visible(rs, false));
    LATTER_CHECK(!is_camera_stream_visible(rs, /*pin_pad_open=*/true));
    rs.nav.quick_actions_open = true;
    LATTER_CHECK(!is_camera_stream_visible(rs, false));
    rs.nav.quick_actions_open = false;
    rs.nav.shortcut_confirm.open = true;
    LATTER_CHECK(!is_camera_stream_visible(rs, false));
    rs.nav.shortcut_confirm.open = false;
    rs.cameras.quick_reply_open = true;
    LATTER_CHECK(!is_camera_stream_visible(rs, false));
    rs.cameras.quick_reply_open = false;

    // is_camera_hud_visible honors always-on HUD (timeout idx 3 -> 0 ms) & active call/listen
    rs.cameras.hud_active = false;
    prefs.camera_hud_timeout = 1U;  // 6s
    LATTER_CHECK(!is_camera_hud_visible(rs, prefs));
    prefs.camera_hud_timeout = 3U;  // Always On (0 ms)
    LATTER_CHECK(is_camera_hud_visible(rs, prefs));
    prefs.camera_hud_timeout = 1U;
    cam_listen_active() = true;
    LATTER_CHECK(is_camera_hud_visible(rs, prefs));
    cam_listen_active() = false;

    // build_camera_grid_snapshot_url
    const std::string ents[2] = {"camera.front", "camera.driveway"};
    const std::string grid_url = build_camera_grid_snapshot_url(
        "http://192.168.1.5:8123/api/latter/camera_stream/dev?sig=abc", ents, 2, 320, 320, false, 12345U);
    LATTER_CHECK(grid_url.find("/camera_grid/dev") != std::string::npos);
    LATTER_CHECK(grid_url.find("cameras=camera.front,camera.driveway") != std::string::npos);
    LATTER_CHECK(grid_url.find("single_frame=1") != std::string::npos);
    LATTER_CHECK(grid_url.find("v=12345") != std::string::npos);
  }

  // 6. dismiss_active_alert_banner invokes sync_camera_stream() when live popup closes on CAMERAS
  {
    reset_runtime_state();
    reset_test_spies();
    auto &rs = runtime_state();
    rs.nav.gui_page = PageId::CAMERAS;
    rs.alert.active = true;
    rs.cameras.doorbell_live_popup_active = true;
    dismiss_active_alert_banner(5000U);
    LATTER_CHECK(spy_runtime().sync_camera_stream_calls == 1);
    LATTER_CHECK(!rs.alert.active && !rs.cameras.doorbell_live_popup_active);
  }

  // 7. Unified two-way doorbell call + instant listen->talk upgrade + active_audio_cam_entity pinned
  {
    reset_runtime_state();
    auto &rs = runtime_state();
    auto &cs = cameras_state();
    cs.records = {
        CameraRecord{"camera.front", "Front", "entry", 0x1FU, "lock.front"},
        CameraRecord{"camera.back", "Back", "yard", 0x01U, ""},
    };
    rs.nav.gui_page = PageId::CAMERAS;
    rs.cameras.tab = CamerasTab::SINGLE;
    rs.cameras.selected_idx = 0;

    struct FakeRpcOutbox {
      std::vector<std::string> frames;
      void publish_state(const std::string &s) { frames.push_back(s); }
    } outbox;
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&outbox);

    intercom_session().start_listen(1000U);
    LATTER_CHECK(outbox.frames.size() == 1U);
    LATTER_CHECK(outbox.frames[0].find("\"intercom_call\"") != std::string::npos);
    LATTER_CHECK(outbox.frames[0].find("\"listen_doorbell\"") != std::string::npos);
    LATTER_CHECK(cam_listen_active() && !cam_call_active());
    LATTER_CHECK(rs.intercom.active_audio_cam_entity == "camera.front");

    // Upgrade to full 2-way call; active_audio_cam_entity stays pinned across camera switch
    rs.cameras.selected_idx = 1;
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&outbox);
    intercom_session().start_call(1500U, false);
    LATTER_CHECK(outbox.frames.size() == 2U);
    LATTER_CHECK(outbox.frames[1].find("\"call_doorbell\"") != std::string::npos);
    LATTER_CHECK(outbox.frames[1].find("\"aec_available\":\"0\"") != std::string::npos);
    LATTER_CHECK(cam_call_active() && cam_listen_active());

    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&outbox);
    intercom_session().stop_call(2000U);
    LATTER_CHECK(outbox.frames.size() == 3U);
    LATTER_CHECK(outbox.frames[2].find("\"hangup\"") != std::string::npos);
    LATTER_CHECK(rs.intercom.active_audio_cam_entity.empty());

    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    reset_runtime_state();
  }
}

void test_manual_screensaver_preview_and_battery_clock_sweep() {
  using namespace latter_core;
  using namespace latter_ui;

  reset_runtime_state();
  persisted_prefs() = PersistedDevicePrefs{};
  display_lifecycle().reset();

  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs.screensaver_mode = 0U;         // "Docked Only"
  prefs.screensaver_style = 0U;        // "Clock Face"
  prefs.screensaver_clock_face = 0U;   // "Match Clock Face"
  prefs.bedtime_active = false;
  prefs.show_clock_seconds = true;
  rs.hw_usb_connected = false;

  // 1. Manual screensaver preview stays active on battery when switching screensaver style or clock face
  display_lifecycle().on_enter_screensaver(
      10000U, rs.nav.display_power_state, rs.nav.sleep_start_time, rs.nav.standby_entered_ms, true);
  LATTER_CHECK(rs.nav.display_power_state == 1);
  LATTER_CHECK(display_lifecycle().manual_screensaver);

  {
    PrefMask chg{};
    uint32_t eff = 0U;
    LATTER_CHECK(set_pref_by_key_str(prefs, PrefKey::SCREENSAVER_STYLE, "Digital Rain", chg, eff));
    device_prefs_state().last_effects = eff;
    reset_test_spies();
    spy_runtime().panel_on = true;
    spy_ui_bridge().last_touch_override = 1000U;
    apply_device_prefs_effects_now(11000U);
    LATTER_CHECK(spy_runtime().turn_screen_off_calls == 0 && spy_runtime().wake_to_active_calls == 0);
    LATTER_CHECK(spy_runtime().apply_power_policy_calls > 0 &&
                 spy_ui_bridge().mark_dirty_full_calls > 0 &&
                 spy_ui_bridge().schedule_disp_calls > 0);
  }
  {
    PrefMask chg{};
    uint32_t eff = 0U;
    LATTER_CHECK(set_pref_by_key_str(prefs, PrefKey::SCREENSAVER_STYLE, "Clock Face", chg, eff));
    device_prefs_state().last_effects = eff;
    reset_test_spies();
    spy_runtime().panel_on = true;
    spy_ui_bridge().last_touch_override = 1000U;
    apply_device_prefs_effects_now(11500U);
    LATTER_CHECK(spy_runtime().turn_screen_off_calls == 0 &&
                 spy_runtime().wake_to_active_calls == 0 &&
                 spy_ui_bridge().schedule_disp_calls > 0);

    chg = PrefMask{};
    eff = 0U;
    LATTER_CHECK(set_pref_by_key_str(prefs, PrefKey::SCREENSAVER_CLOCK_FACE, "Hybrid Ring", chg, eff));
    device_prefs_state().last_effects = eff;
    reset_test_spies();
    spy_runtime().panel_on = true;
    spy_ui_bridge().last_touch_override = 1000U;
    apply_device_prefs_effects_now(12000U);
    LATTER_CHECK(spy_runtime().turn_screen_off_calls == 0 &&
                 spy_runtime().wake_to_active_calls == 0 &&
                 spy_runtime().apply_power_policy_calls > 0 &&
                 spy_ui_bridge().schedule_disp_calls > 0);
  }

  // 2. Explicitly setting screensaver_mode to "Never" exits preview cleanly on all boards
  {
    PrefMask chg{};
    uint32_t eff = 0U;
    LATTER_CHECK(set_pref_by_key_str(prefs, PrefKey::SCREENSAVER_MODE, "Never", chg, eff));
    device_prefs_state().last_effects = eff;
    reset_test_spies();
    spy_runtime().panel_on = true;
    spy_ui_bridge().last_touch_override = 1000U;
    apply_device_prefs_effects_now(13000U);
#if LATTER_IS_STATIONARY
    LATTER_CHECK(spy_runtime().wake_to_active_calls > 0);
#else
    LATTER_CHECK(spy_runtime().turn_screen_off_calls > 0);
#endif
  }

  // 3. Non-manual Idle screensaver on battery still honors screensaver_allowed_for_power
  prefs.screensaver_mode = 0U;  // "Docked Only"
  display_lifecycle().on_enter_screensaver(
      14000U, rs.nav.display_power_state, rs.nav.sleep_start_time, rs.nav.standby_entered_ms, false);
  LATTER_CHECK(!display_lifecycle().manual_screensaver);
#if !LATTER_IS_STATIONARY
  {
    PrefMask chg{};
    uint32_t eff = 0U;
    LATTER_CHECK(set_pref_by_key_str(prefs, PrefKey::SCREENSAVER_STYLE, "Orbital Orrery", chg, eff));
    device_prefs_state().last_effects = eff;
    reset_test_spies();
    spy_runtime().panel_on = true;
    spy_ui_bridge().last_touch_override = 1000U;
    apply_device_prefs_effects_now(15000U);
    LATTER_CHECK(spy_runtime().turn_screen_off_calls > 0);
  }
#endif

  // 4. Hybrid Ring, Chronograph & Live Weather animate smoothly on battery even with stale touch timestamps
  last_screen_wake_ms() = 1000U;
  last_user_touch_ms() = 1000U;
  const uint32_t stale_now = 90000U;
  LATTER_CHECK(clock_smooth_sweep_active(false, stale_now, 1000U,
                                         static_cast<uint8_t>(ClockFaceStyle::HybridRing), true));
  LATTER_CHECK(clock_smooth_sweep_active(false, stale_now, 1000U,
                                         static_cast<uint8_t>(ClockFaceStyle::Chronograph), true));
  LATTER_CHECK(!clock_smooth_sweep_active(false, stale_now, 1000U,
                                          static_cast<uint8_t>(ClockFaceStyle::HybridRing), false));
  LATTER_CHECK(!clock_smooth_sweep_active(false, stale_now, 1000U,
                                          static_cast<uint8_t>(ClockFaceStyle::MinimalDigital), true));

  prefs.screensaver_style = 0U;  // "Clock Face"
  prefs.bedtime_active = false;
  prefs.show_clock_seconds = true;
  prefs.screensaver_clock_face = static_cast<uint8_t>(ClockFaceStyle::HybridRing) + 1U;
  LATTER_CHECK(screensaver_clock_needs_anim_tick(prefs, rs, stale_now));
  prefs.screensaver_clock_face = static_cast<uint8_t>(ClockFaceStyle::Chronograph) + 1U;
  LATTER_CHECK(screensaver_clock_needs_anim_tick(prefs, rs, stale_now));
  weather_state().condition = "rainy";
  weather_state().sun_state = "above_horizon";
  prefs.screensaver_clock_face = static_cast<uint8_t>(ClockFaceStyle::LiveWeather) + 1U;
  LATTER_CHECK(screensaver_clock_needs_anim_tick(prefs, rs, stale_now));
  prefs.bedtime_active = true;
  LATTER_CHECK(!screensaver_clock_needs_anim_tick(prefs, rs, stale_now));

  // 5. Default bedtime_display is "Ambient Clock"; manual screensaver preview during Bedtime
  //    renders the configured style & screensaver_brightness and updates live on pref changes.
  {
    PersistedDevicePrefs def_prefs{};
    LATTER_CHECK(std::string_view(pref_bedtime_display_cstr(def_prefs)) == "Ambient Clock");

    prefs = PersistedDevicePrefs{};
    display_lifecycle().reset();
    prefs.bedtime_active = true;
    prefs.bedtime_display = 0U;         // "Screen Off"
    prefs.screensaver_mode = 1U;        // "Always"
    prefs.screensaver_style = static_cast<uint8_t>(ScreensaverStyle::Aurora);
    prefs.screensaver_brightness = 76U; // Explicit manual 76%
    rs.hw_usb_connected = true;

    // Automatic Idle follows Bedtime "Screen Off"
    const auto idle_plan = plan_standby_transition(
        StandbyTrigger::Idle, LATTER_IS_STATIONARY != 0, rs.hw_usb_connected,
        prefs.screensaver_mode, prefs.bedtime_active,
        pref_bedtime_display_cstr(prefs),
        effective_screensaver_style_cstr(prefs, rs, 20000U, false));
    LATTER_CHECK(idle_plan.outcome == StandbyOutcome::TurnScreenOff);

    // Manual Preview enters configured Aurora at 76% brightness even while Bedtime is active
    const std::string_view manual_style = effective_screensaver_style_cstr(prefs, rs, 20000U, true);
    LATTER_CHECK(manual_style == "Aurora");
    const auto manual_plan = plan_standby_transition(
        StandbyTrigger::Manual, LATTER_IS_STATIONARY != 0, rs.hw_usb_connected,
        prefs.screensaver_mode, prefs.bedtime_active,
        pref_bedtime_display_cstr(prefs), manual_style);
    LATTER_CHECK(manual_plan.outcome == StandbyOutcome::EnterScreensaver);
    display_lifecycle().on_enter_screensaver(
        20000U, rs.nav.display_power_state, rs.nav.sleep_start_time, rs.nav.standby_entered_ms, true);
    LATTER_CHECK(std::string_view(effective_screensaver_style_cstr(prefs, rs, 20000U)) == "Aurora");
    const float manual_bri = resolve_effective_panel_brightness(rs, prefs, 0.05f, false, 20000U);
    LATTER_CHECK(std::fabs(manual_bri - 0.76f) < 0.001f);

    // Editing screensaver style during manual preview under Bedtime updates live without turning off
    PrefMask chg{};
    uint32_t eff = 0U;
    LATTER_CHECK(set_pref_by_key_str(prefs, PrefKey::SCREENSAVER_STYLE, "Starfield", chg, eff));
    device_prefs_state().last_effects = eff;
    reset_test_spies();
    spy_runtime().panel_on = true;
    spy_ui_bridge().last_touch_override = 1000U;
    apply_device_prefs_effects_now(21000U);
    LATTER_CHECK(spy_runtime().turn_screen_off_calls == 0 && spy_runtime().wake_to_active_calls == 0);
    LATTER_CHECK(spy_runtime().apply_power_policy_calls > 0 &&
                 spy_runtime().sync_display_brightness_calls > 0 &&
                 spy_ui_bridge().schedule_disp_calls > 0);

    // Waking clears manual_screensaver; subsequent automatic Idle Bedtime uses Ambient Clock at 0.35x dim
    bool wake_greet = false;
    display_lifecycle().on_wake_active(
        22000U, rs.nav.display_power_state, rs.nav.sleep_start_time, rs.nav.standby_entered_ms, false, wake_greet);
    LATTER_CHECK(!display_lifecycle().manual_screensaver);
    prefs.bedtime_display = 1U;  // "Ambient Clock"
    display_lifecycle().on_enter_screensaver(
        23000U, rs.nav.display_power_state, rs.nav.sleep_start_time, rs.nav.standby_entered_ms, false);
    LATTER_CHECK(std::string_view(effective_screensaver_style_cstr(prefs, rs, 23000U)) == "Clock Face");
    LATTER_CHECK(effective_screensaver_clock_face(prefs, rs, 23000U) ==
                 static_cast<uint8_t>(ClockFaceStyle::MinimalDigital));
    const float bt_bri = resolve_effective_panel_brightness(rs, prefs, 0.05f, false, 23000U);
    LATTER_CHECK(std::fabs(bt_bri - resolve_bedtime_ambient_brightness(0.05f)) < 0.001f);
  }

  display_lifecycle().reset();
  reset_runtime_state();
}

void test_hibernate_wake_boot_sync_gate_and_timing() {
  using namespace latter_core;

  reset_runtime_state();
  audio_1s_supervisor().reset();
  auto &rs = runtime_state();
  auto &p = persisted_prefs();
  p = PersistedDevicePrefs{};
  PrefMask cm{};
  uint32_t eff = 0U;
  (void)set_pref_by_key_str(p, PrefKey::WAKE_WORD_MODE, "Always On", cm, eff);

  AudioHwSnapshot hw{};
  hw.wifi_connected = true;

  // 1. Cold boot with HTTP wallpaper: stays unsettled through prefs/area/shortcuts until wallpaper finishes.
  apply_api_ha_connected_state(2200U);
  LATTER_CHECK(boot_timing_state().recorded[static_cast<size_t>(BootMilestone::API_HA)]);
  LATTER_CHECK(boot_timing_state().ms[static_cast<size_t>(BootMilestone::API_HA)] == 2200U);
  LATTER_CHECK(!hello_sync_state().post_hello_settled);
  LATTER_CHECK(!should_wake_word_run(2300U, hw));

  mark_hello_sent(2300U, PrefMask{}, 1U);
  LATTER_CHECK(boot_timing_state().ms[static_cast<size_t>(BootMilestone::HELLO_SENT)] == 2300U);
  LATTER_CHECK(beacon_yield_for_ha_sync(true, true, true, 1200U, 0U, false, 0U, 2300U, 2800U,
                                        hello_sync_state().post_hello_settled));

  LATTER_CHECK(!note_boot_sync_domain_pushed("device_prefs", false, 2400U));
  LATTER_CHECK(!note_boot_sync_domain_pushed("area_telemetry", false, 2500U));
  LATTER_CHECK(boot_timing_state().ms[static_cast<size_t>(BootMilestone::AREA_CTX)] == 2500U);
  LATTER_CHECK(!note_boot_sync_domain_pushed("device_media_urls", /*starts_cold_wallpaper=*/true, 2550U));
  LATTER_CHECK(hello_sync_state().wallpaper_fetch_pending);
  LATTER_CHECK(!note_boot_sync_domain_pushed("shortcuts", false, 2600U));
  LATTER_CHECK(!hello_sync_state().post_hello_settled);
  LATTER_CHECK(!should_wake_word_run(3500U, hw));
  LATTER_CHECK(beacon_yield_for_ha_sync(true, true, true, 1200U, 0U, false, 0U, 2300U, 3500U,
                                        hello_sync_state().post_hello_settled));

  // Wallpaper completes -> immediately settles BLE sync yield AND unlocks wake word before 12 s!
  LATTER_CHECK(clear_boot_sync_wallpaper_pending(3600U));
  LATTER_CHECK(hello_sync_state().post_hello_settled);
  LATTER_CHECK(hello_sync_state().post_hello_settled_ms == 3600U);
  LATTER_CHECK(boot_timing_state().ms[static_cast<size_t>(BootMilestone::SYNC_SETTLED)] == 3600U);
  LATTER_CHECK(!beacon_yield_for_ha_sync(true, true, true, 1200U, 0U, false, 0U, 2300U, 3600U,
                                         hello_sync_state().post_hello_settled));
  // S3 cold-boot BLE stagger: yields for kBleColdBootStaggerMs after post_hello_settled_ms, then releases.
  LATTER_CHECK(beacon_yield_for_ha_sync(true, true, true, 1200U, 0U, false, 0U, 2300U, 5000U,
                                        hello_sync_state().post_hello_settled,
                                        hello_sync_state().post_hello_settled_ms,
                                        kBleColdBootStaggerMs));
  LATTER_CHECK(!beacon_yield_for_ha_sync(true, true, true, 1200U, 0U, false, 0U, 2300U, 6600U,
                                         hello_sync_state().post_hello_settled,
                                         hello_sync_state().post_hello_settled_ms,
                                         kBleColdBootStaggerMs));
  LATTER_CHECK(should_wake_word_run(3600U, hw));
  reset_test_spies();
  audio_1s_supervisor().step_1s(3600U, hw);
  LATTER_CHECK(spy_runtime().apply_wake_word_sensitivities_calls == 1);

  // 2. First-write-wins latch: a mid-session reconnect must never clobber boot milestones.
  apply_api_ha_connected_state(45000U);
  LATTER_CHECK(boot_timing_state().ms[static_cast<size_t>(BootMilestone::API_HA)] == 2200U);
  mark_hello_sent(45100U, PrefMask{}, 2U);
  LATTER_CHECK(boot_timing_state().ms[static_cast<size_t>(BootMilestone::HELLO_SENT)] == 2300U);

  // 3. No cold wallpaper (day_night_sky / already loaded): settles immediately on shortcuts!
  LATTER_CHECK(!note_boot_sync_domain_pushed("device_prefs", false, 45200U));
  LATTER_CHECK(!note_boot_sync_domain_pushed("area_telemetry", false, 45250U));
  LATTER_CHECK(!note_boot_sync_domain_pushed("device_media_urls", false, 45260U));
  LATTER_CHECK(note_boot_sync_domain_pushed("shortcuts", false, 45300U));
  LATTER_CHECK(hello_sync_state().post_hello_settled);
  LATTER_CHECK(boot_timing_state().ms[static_cast<size_t>(BootMilestone::SYNC_SETTLED)] == 3600U);

  // 4. Fallback caps when unsettled (off-site / HA dedup): BLE expires at 3 s, wake word arms after 12 s.
  reset_runtime_state();
  audio_1s_supervisor().reset();
  (void)set_pref_by_key_str(persisted_prefs(), PrefKey::WAKE_WORD_MODE, "Always On", cm, eff);
  LATTER_CHECK(!boot_timing_state().recorded[static_cast<size_t>(BootMilestone::API_HA)]);
  LATTER_CHECK(beacon_yield_for_ha_sync(true, true, true, 1000U, 0U, false, 0U, 2000U, 4999U, false));
  LATTER_CHECK(!beacon_yield_for_ha_sync(true, true, true, 1000U, 0U, false, 0U, 2000U, 5000U, false));
  LATTER_CHECK(!should_wake_word_run(11000U, hw));
  LATTER_CHECK(should_wake_word_run(12500U, hw));
  (void)rs;
  reset_runtime_state();
}

void test_wave3_audio_intercom_and_screenoff_hardening() {
  using namespace latter_core;
  reset_runtime_state();
  audio_arbitrator().reset();
  audio_1s_supervisor().reset();
  intercom_session().reset();

  // 1. A5: Multi-turn continue_conversation_ echo-gate DrainSources/QuietSpeaker keeps speaker_path_on while mic_muted
  {
    auto &rs = runtime_state();
    rs.voice.active = true;
    rs.voice.tts_received = false;
    AudioHwSnapshot hw{};
    hw.va_running = true;
    hw.phys_spk_buffered = true;
    audio_arbitrator().arm_echo_gate(1000U, 1500U);
    LATTER_CHECK(audio_arbitrator().echo_stage() == EchoGateStage::DrainSources);
    auto d = resolve_audio_hw_state(1050U, hw, kHwHintCaptureMute);
    LATTER_CHECK(d.speaker_path_on && !d.dac_muted && d.mic_muted);

    // Transition DrainSources -> QuietSpeaker: speaker still stays on while phys_spk_buffered
    AudioArbitratorInputs ain{};
    ain.phys_spk_has_buffered = true;
    echo_last_loud_ms().store(1060U, std::memory_order_relaxed);
    (void)audio_arbitrator().step(1060U, ain);
    LATTER_CHECK(audio_arbitrator().echo_stage() == EchoGateStage::QuietSpeaker);
    d = resolve_audio_hw_state(1080U, hw, kHwHintCaptureMute);
    LATTER_CHECK(d.speaker_path_on && d.mic_muted);

    // Transition QuietSpeaker -> SettleUnmute: mute_speaker_path fires, speaker turns off while mic stays muted
    ain.phys_spk_has_buffered = false;
    hw.phys_spk_buffered = false;
    const auto a2 = audio_arbitrator().step(1200U, ain);
    LATTER_CHECK(a2.mute_speaker_path);
    LATTER_CHECK(audio_arbitrator().echo_stage() == EchoGateStage::SettleUnmute);
    d = resolve_audio_hw_state(1210U, hw, kHwHintCaptureMute);
    LATTER_CHECK(!d.speaker_path_on && d.dac_muted && d.mic_muted);
    audio_arbitrator().cancel_echo_gate();
    rs.voice.active = false;
  }

  // 2. A7: active_game > 0 -> 0 falling edge triggers Audio1sSupervisorController sync_ww
  {
    auto &rs = runtime_state();
    audio_1s_supervisor().reset();
    audio_1s_supervisor().mark_ww_initialized();
    AudioHwSnapshot hw{};
    hw.wifi_connected = true;
    hw.mww_running = false;
    rs.nav.gui_page = PageId::GAMES;
    rs.nav.active_game = 1;
    reset_test_spies();
    audio_1s_supervisor().step_1s(20000U, hw);
    rs.nav.active_game = 0;
    reset_test_spies();
    audio_1s_supervisor().step_1s(21000U, hw);
    LATTER_CHECK(spy_runtime().sync_audio_hw_calls == 1);
  }

  // 3. B1: should_audio_codecs_standby works uniformly (including stationary panels) when WW is Disabled / Bedtime-muted
  {
    auto &p = persisted_prefs();
    PrefMask cm{};
    uint32_t eff = 0U;
    (void)set_pref_by_key_str(p, PrefKey::WAKE_WORD_MODE, "Disabled", cm, eff);
    LATTER_CHECK(should_audio_codecs_standby(/*usb_connected=*/true, /*local_audio_busy=*/false));
    LATTER_CHECK(!should_audio_codecs_standby(/*usb_connected=*/true, /*local_audio_busy=*/true));
    (void)set_pref_by_key_str(p, PrefKey::WAKE_WORD_MODE, "Always On", cm, eff);
    p.bedtime_active = true;
    p.bedtime_mute_wake_word = true;
    LATTER_CHECK(should_audio_codecs_standby(/*usb_connected=*/true, /*local_audio_busy=*/false));
    p.bedtime_active = false;
  }

  // 4. A6: dismiss_active_alert_banner stops orphaned popup intercom when not on Cameras page
  {
    auto &rs = runtime_state();
    int stop_hw_calls = 0;
    static int *s_stop_ptr = nullptr;
    s_stop_ptr = &stop_hw_calls;
    intercom_session().bind_host_stop_hw(+[](uint32_t) {
      if (s_stop_ptr != nullptr) (*s_stop_ptr)++;
    });
    rs.nav.gui_page = PageId::HOME;
    rs.alert.active = true;
    rs.alert.camera_entity = "camera.front_door";
    rs.cameras.doorbell_live_popup_active = true;
    intercom_session().start_listen(30000U);
    LATTER_CHECK(cam_listen_active());
    dismiss_active_alert_banner(30500U);
    LATTER_CHECK(!cam_listen_active() && !cam_call_active() && stop_hw_calls == 1);
    intercom_session().bind_host_stop_hw(nullptr);
  }

  // 5. A11: publish_display_state_if_changed suppresses redundant RPCs while screen remains off (pwr == 2)
  {
    auto &rs = runtime_state();
    auto &p = persisted_prefs();
    link_state().ha_connected = true;
    rs.nav.display_power_state = 2;
    rs.nav.last_pub_display_power_state = -1;
    rs.nav.last_pub_display_bri_pct = -1;
    p.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::TimeSchedule);
    p.day_brightness = 80U;
    p.night_brightness = 25U;
    p.day_start_hour = 7U;
    p.night_start_hour = 21U;
    // First screen-off transition publishes once
    LATTER_CHECK(publish_display_state_if_changed(/*time_valid=*/true, /*hour=*/12));
    LATTER_CHECK(rs.nav.last_pub_display_power_state == 2);
    // Subsequent day->night brightness target shift while still screen-off must NOT emit RPC
    LATTER_CHECK(!publish_display_state_if_changed(/*time_valid=*/true, /*hour=*/23));
    // Waking back to active (pwr == 0) immediately publishes
    rs.nav.display_power_state = 0;
    LATTER_CHECK(publish_display_state_if_changed(/*time_valid=*/true, /*hour=*/23));
    LATTER_CHECK(rs.nav.last_pub_display_power_state == 0 && rs.nav.last_pub_display_bri_pct == 25);
  }

  reset_runtime_state();
  audio_arbitrator().reset();
  audio_1s_supervisor().reset();
}

void test_wave4_touch_hal_stuck_and_wake_gate() {
  using namespace latter_core;

  // 1. A7: TouchStuckContactGuard synthetic release on 12 consecutive skips or >= 250 ms elapsed + 5 s reset backoff
  {
    TouchStuckContactGuard g{};
    // Inactive finger never accumulates skips
    LATTER_CHECK(!g.on_skip(false, 1000U));
    LATTER_CHECK(g.consecutive_skips == 0U);

    // 11 rapid skips do not trigger; 12th triggers synthetic release and flags runtime reset
    for (int i = 0; i < 11; ++i) {
      LATTER_CHECK(!g.on_skip(true, 2000U + static_cast<uint32_t>(i * 10)));
    }
    LATTER_CHECK(g.on_skip(true, 2110U));
    LATTER_CHECK(g.runtime_reset_needed);
    // Reset pin absent -> never attempts reset
    LATTER_CHECK(!g.should_attempt_runtime_reset(false, 2200U));
    // Reset pin present -> attempts once, then respects 5000 ms backoff
    LATTER_CHECK(g.should_attempt_runtime_reset(true, 2200U));
    LATTER_CHECK(!g.runtime_reset_needed);

    // Elapsed >= 250 ms with 2 skips also triggers synthetic release
    LATTER_CHECK(!g.on_skip(true, 3000U));
    LATTER_CHECK(g.on_skip(true, 3260U));
    LATTER_CHECK(g.runtime_reset_needed);
    // Within 5000 ms backoff -> blocked; after 5000 ms -> allowed
    LATTER_CHECK(!g.should_attempt_runtime_reset(true, 7199U));
    LATTER_CHECK(g.should_attempt_runtime_reset(true, 7200U));

    // Valid frame clears pending skip counter
    LATTER_CHECK(!g.on_skip(true, 8000U));
    g.on_valid_frame();
    LATTER_CHECK(g.consecutive_skips == 0U);
  }

  // 2. A7: is_screen_off_touch_wake_blocked() matrix
  {
    LATTER_CHECK(!is_screen_off_touch_wake_blocked(0, "Disabled", false));
    LATTER_CHECK(!is_screen_off_touch_wake_blocked(1, "Disabled", false));
    LATTER_CHECK(is_screen_off_touch_wake_blocked(2, "Disabled", false));
    LATTER_CHECK(is_screen_off_touch_wake_blocked(2, "Disabled", true));
    LATTER_CHECK(is_screen_off_touch_wake_blocked(2, "Docked Only", false));
    LATTER_CHECK(!is_screen_off_touch_wake_blocked(2, "Docked Only", true));
    LATTER_CHECK(!is_screen_off_touch_wake_blocked(2, "Single Tap", false));
    LATTER_CHECK(!is_screen_off_touch_wake_blocked(2, "Double Tap", false));
  }
}

void test_pocket_telemetry_va_rpc_and_usb_soc_slew() {
  using namespace latter_core;

  // 1. USB plug-in SoC slew anchor: transitioning from audio discharge (~23%) onto 200 mA CC charging
  //    must not jump instantaneously to 46-50% on VBUS attach, even after a 60 s quiet sleep interval.
  {
    BatteryModel bm;
    LATTER_CHECK(!bm.update(3672, true, ChargePhase::IDLE, BattLoad::AUDIO, 10000U, -1, 500, 200));
    const float pre_plug_soc = bm.soc_display;
    LATTER_CHECK(pre_plug_soc >= 20.0f && pre_plug_soc <= 26.0f);

    // Plug in USB after 3 s -> 0% jump on the battery->VBUS edge despite +235 mV terminal step
    LATTER_CHECK(!bm.update(3907, false, ChargePhase::CC, BattLoad::SCREEN, 13000U, -1, 500, 200));
    LATTER_CHECK(std::fabs(bm.soc_display - pre_plug_soc) < 0.05f);

    // 40 s of 200 mA CC charging into 500 mAh rises smoothly (< 25%), never jumping to 46-50%
    for (uint32_t t = 23000U; t <= 53000U; t += 10000U) {
      LATTER_CHECK(!bm.update(3925, false, ChargePhase::CC, BattLoad::SCREEN, t, -1, 500, 200));
    }
    LATTER_CHECK(bm.soc_display > pre_plug_soc && bm.soc_display < pre_plug_soc + 2.0f);

    // Sustained 15 min of CC charging climbs steadily toward OCV model
    const float after_40s_soc = bm.soc_display;
    for (uint32_t t = 63000U; t <= 953000U; t += 10000U) {
      LATTER_CHECK(!bm.update(3950, false, ChargePhase::CC, BattLoad::SCREEN, t, -1, 500, 200));
    }
    LATTER_CHECK(bm.soc_display > after_40s_soc + 10.0f && bm.soc_display <= bm.soc_model + 0.05f);

    // ChargePhase::DONE with valid full voltage still latches 100%
    LATTER_CHECK(!bm.update(4180, false, ChargePhase::DONE, BattLoad::SCREEN, 963000U, -1, 500, 200));
    LATTER_CHECK(bm.full_latched && std::fabs(bm.soc_display - 100.0f) < 0.01f);

    // 60 s quiet sleep on battery before USB plug-in still yields 0.0% jump on the plug-in edge,
    // and a transient ChargePhase::IDLE tick on VBUS also holds pre-plug SoC.
    BatteryModel quiet_bm;
    LATTER_CHECK(!quiet_bm.update(3672, true, ChargePhase::IDLE, BattLoad::AUDIO, 10000U, -1, 500, 200));
    const float q_soc = quiet_bm.soc_display;
    LATTER_CHECK(!quiet_bm.update(3907, false, ChargePhase::IDLE, BattLoad::SCREEN, 70000U, -1, 500, 200));
    LATTER_CHECK(std::fabs(quiet_bm.soc_display - q_soc) < 0.05f);
    LATTER_CHECK(!quiet_bm.update(3907, false, ChargePhase::CC, BattLoad::SCREEN, 71000U, -1, 500, 200));
    LATTER_CHECK(quiet_bm.soc_display < q_soc + 0.1f);
  }

  // 2. VA pre-listen media-idle drain guard & abort teardown guard
  {
    reset_runtime_state();
    (void)begin_va_session_state(1000U, true, /*mark_active=*/true);
    LATTER_CHECK(runtime_state().voice.active && !runtime_state().voice.tts_received);
    LATTER_CHECK(!should_drain_va_on_media_idle());
    LATTER_CHECK(!should_abort_va_drain_teardown(false, false));
    LATTER_CHECK(should_abort_va_drain_teardown(true, false));
    LATTER_CHECK(should_abort_va_drain_teardown(false, true));

    (void)begin_va_tts_response_state(2000U, true);
    LATTER_CHECK(should_drain_va_on_media_idle());

    begin_va_wake_word_verify_state(3000U);
    LATTER_CHECK(!should_drain_va_on_media_idle());
    LATTER_CHECK(should_abort_va_drain_teardown(false, false));
  }

  // 3. Early-boot ha_actions_pending RPC gate between on_client_connected and on_client_synced
  {
    reset_runtime_state();
    MockRpcOutbox box{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&box);

    link_report_api_connected(true, 2000U);
    apply_api_ha_connected_state(2000U);
    LATTER_CHECK(link_state().ha_connected && link_state().ha_actions_pending);
    LATTER_CHECK(!link_state().ha_rpc_ready());
    LATTER_CHECK(!publish_display_state_if_changed(/*time_valid=*/true, /*hour=*/12));
    LATTER_CHECK(box.published.empty());

    mark_api_ha_actions_ready();
    LATTER_CHECK(link_state().ha_rpc_ready());
    LATTER_CHECK(publish_display_state_if_changed(/*time_valid=*/true, /*hour=*/12));
    LATTER_CHECK(!box.published.empty());

    apply_api_ha_disconnected_state(true, 5000U);
    LATTER_CHECK(!link_state().ha_connected && !link_state().ha_actions_pending);
    reset_test_rpc_outbox();
    reset_runtime_state();
  }
}

void test_pwm_prof_log_throttle() {
  using namespace latter_core;

  constexpr uint32_t kMaxDuty = 4095U;
  int64_t last_on = -1;
  uint32_t last_ms = 0U;

  // 1. Simulate a 28-step Ambient Light ramp (2043 -> 1989 over 432 ms at 16 ms ticks):
  //    collapses 28 spam lines down to 2 (initial emit + >=350 ms cadence).
  int ramp_logs = 0;
  for (uint32_t i = 0U; i < 28U; ++i) {
    const uint32_t duty = 2043U - i * 2U;
    const uint32_t t_ms = 1000U + i * 16U;
    if (hal_pwm_prof_should_log(duty, kMaxDuty, t_ms, last_on, last_ms)) {
      ++ramp_logs;
    }
  }
  LATTER_CHECK(ramp_logs == 2);

  // 2. Small step under 350 ms stays silent; >=5% jump (>= 204 ticks) emits immediately.
  LATTER_CHECK(!hal_pwm_prof_should_log(1995U, kMaxDuty, last_ms + 16U, last_on, last_ms));
  LATTER_CHECK(hal_pwm_prof_should_log(2205U, kMaxDuty, last_ms + 32U, last_on, last_ms));
  LATTER_CHECK(last_on == 2205);

  // 3. Off<->on transitions always emit immediately regardless of step size or elapsed time.
  last_on = 1;
  LATTER_CHECK(hal_pwm_prof_should_log(0U, kMaxDuty, last_ms + 16U, last_on, last_ms));
  LATTER_CHECK(last_on == 0);
  LATTER_CHECK(hal_pwm_prof_should_log(1U, kMaxDuty, last_ms + 16U, last_on, last_ms));
  LATTER_CHECK(last_on == 1);

  // 4. Unsigned 32-bit millis() wraparound after 49.7 days triggers cleanly once >=350 ms elapsed.
  last_on = 2000;
  last_ms = 0xFFFFFFF0U;
  LATTER_CHECK(!hal_pwm_prof_should_log(2005U, kMaxDuty, 0x00000100U, last_on, last_ms));
  LATTER_CHECK(hal_pwm_prof_should_log(2005U, kMaxDuty, 0x00000160U, last_on, last_ms));
}

void test_ota_progress_redraw_cadence() {
  using namespace latter_core;

  struct MockOtaDisp {
    int updates = 0;
    int starts = 0;
    int stops = 0;
    uint8_t last_bri = 0U;
    void update() { ++updates; }
    void start_poller() { ++starts; }
    void stop_poller() { ++stops; }
    void set_brightness(uint8_t b) { last_bri = b; }
  };

  constexpr uint32_t kCadence = ota_progress_min_step_ms();
#if defined(LATTER_DSI_IRAM_SAFE) && LATTER_DSI_IRAM_SAFE
  static_assert(ota_progress_min_step_ms() == 500U);
#else
  static_assert(ota_progress_min_step_ms() == 250U);
#endif

  reset_runtime_state();
  auto &rt = runtime_state();
  MockOtaDisp disp{};

  // 1. handle_ota_begin resets progress & throttle seed; first non-zero tick draws immediately (even <10%).
  handle_ota_begin(&disp, rt);
  LATTER_CHECK(rt.nav.ota_in_progress && rt.nav.ota_progress_pct == 0 && !rt.nav.ota_draw_seeded);
  handle_ota_progress(&disp, 4.8f, 1000U, rt);
  LATTER_CHECK(rt.nav.ota_progress_pct == 4 && rt.nav.ota_draw_seeded && disp.updates == 1);

  // 2. Sub-cadence HTTP chunk burst is throttled; once kCadence elapses, even a +1% step draws.
  handle_ota_progress(&disp, 5.9f, 1000U + kCadence - 50U, rt);
  LATTER_CHECK(rt.nav.ota_progress_pct == 4 && disp.updates == 1);
  handle_ota_progress(&disp, 5.9f, 1000U + kCadence, rt);
  LATTER_CHECK(rt.nav.ota_progress_pct == 5 && disp.updates == 2);

  // 3. Duplicate integer percentage does not redraw; 1 s native OTA ticks draw every ~7% step without skipping.
  handle_ota_progress(&disp, 5.95f, 1000U + kCadence + 1000U, rt);
  LATTER_CHECK(disp.updates == 2);
  handle_ota_progress(&disp, 12.1f, 2000U + kCadence, rt);
  LATTER_CHECK(rt.nav.ota_progress_pct == 12 && disp.updates == 3);
  handle_ota_progress(&disp, 19.4f, 3000U + kCadence, rt);
  LATTER_CHECK(rt.nav.ota_progress_pct == 19 && disp.updates == 4);

  // 4. Unsigned 32-bit millis() wraparound respects cadence cleanly.
  rt.nav.ota_last_draw_ms = 0xFFFFFFF0U;
  handle_ota_progress(&disp, 25.0f, 0xFFFFFFF0U + (kCadence - 10U), rt);
  LATTER_CHECK(rt.nav.ota_progress_pct == 19 && disp.updates == 4);
  handle_ota_progress(&disp, 25.0f, 0xFFFFFFF0U + kCadence, rt);
  LATTER_CHECK(rt.nav.ota_progress_pct == 25 && disp.updates == 5);

  // 5. Out-of-range clamping and immediate 100% completion draw regardless of elapsed time.
  handle_ota_progress(&disp, 108.0f, rt.nav.ota_last_draw_ms + 10U, rt);
  LATTER_CHECK(rt.nav.ota_progress_pct == 100 && disp.updates == 6);

  // 6. Error + immediate retry resets throttle seed so retry draws its first tick immediately.
  const uint32_t err_ms = rt.nav.ota_last_draw_ms + 20U;
  handle_ota_error(&disp, err_ms, rt);
  LATTER_CHECK(!rt.nav.ota_in_progress && !rt.nav.ota_draw_seeded && rt.nav.ota_progress_pct == 0);
  const int pre_retry_updates = disp.updates;
  handle_ota_begin(&disp, rt);
  handle_ota_progress(&disp, 2.0f, err_ms + 5U, rt);
  LATTER_CHECK(rt.nav.ota_progress_pct == 2 && disp.updates == pre_retry_updates + 1);

  handle_ota_end(&disp, rt);
  LATTER_CHECK(!rt.nav.ota_in_progress && !rt.nav.ota_draw_seeded);
  reset_runtime_state();
}

void test_phase3_hal_registry_and_multitouch_decoders() {
  using namespace latter_core;
  using namespace latter_core::hal;

  // 1. HalRegistry: default Null* safety, mock virtual dispatch across all 6 HAL slots, nullptr & reset fallback.
  {
    struct MockCodec final : public IAudioCodec {
      int init_calls{0}, ramp_calls{0}, mute_calls{0}, standby_calls{0}, csm_calls{0}, hib_calls{0}, reset_calls{0};
      bool last_mute{false}, last_standby{false};
      const char *name() const noexcept override { return "mock_es8311"; }
      bool has_separate_adc() const noexcept override { return true; }
      void init_low_emi(int, int, int, int) noexcept override { ++init_calls; }
      void configure_soft_ramp() noexcept override { ++ramp_calls; }
      void set_dac_mute(bool m) noexcept override { ++mute_calls; last_mute = m; }
      void set_standby(bool s) noexcept override { ++standby_calls; last_standby = s; }
      void latch_adc_csm() noexcept override { ++csm_calls; }
      void hibernate() noexcept override { ++hib_calls; }
      void reset_standby_state() noexcept override { ++reset_calls; }
    };
    struct MockPmu final : public IBatteryPmu {
      int boot_calls{0}, init_calls{0}, poll_calls{0}, hib_calls{0};
      int32_t last_alarm_sec{-2};
      const char *name() const noexcept override { return "mock_axp2101"; }
      bool present() const noexcept override { return true; }
      void boot_battery_check() noexcept override { ++boot_calls; }
      void init() noexcept override { ++init_calls; }
      void poll_1s(uint32_t, bool, bool, int) noexcept override { ++poll_calls; }
      bool read_die_temp_c(float &out) noexcept override { out = 41.5f; return true; }
      int read_gauge_pct() noexcept override { return 83; }
      bool power_off_for_hibernate(int32_t &s) noexcept override {
        ++hib_calls;
        last_alarm_sec = s;
        return false;
      }
    };
    struct MockRtc final : public IRtcDriver {
      int restore_calls{0}, sync_calls{0};
      const char *name() const noexcept override { return "mock_pcf85063"; }
      bool present() const noexcept override { return true; }
      bool restore_system_clock() noexcept override { ++restore_calls; return true; }
      bool sync_from_system_clock() noexcept override { ++sync_calls; return true; }
    };
    struct MockImu final : public IImuDriver {
      int mode_calls{0}, wom_calls{0}, hib_calls{0};
      ImuPowerMode last_mode{ImuPowerMode::Off};
      const char *name() const noexcept override { return "mock_qmi8658"; }
      bool present() const noexcept override { return true; }
      void set_power_mode(ImuPowerMode m, uint32_t, bool) noexcept override { ++mode_calls; last_mode = m; }
      bool on_wom_interrupt(uint32_t) noexcept override { ++wom_calls; return true; }
      void hibernate() noexcept override { ++hib_calls; }
    };
    struct MockPowerSleep final : public IPowerSleepHal {
      int init_calls{0}, apply_calls{0}, poll_calls{0}, grace_calls{0}, holds_cfg_calls{0};
      int release_holds_calls{0}, apply_holds_calls{0}, release_key_calls{0}, note_imu_calls{0};
      int prep_deep_calls{0}, enter_deep_calls{0};
      int32_t last_deep_alarm_sec{-2};
      size_t last_hold_count{0};
      const char *name() const noexcept override { return "mock_esp32s3_pm"; }
      void init() noexcept override { ++init_calls; }
      void apply(bool, uint32_t) noexcept override { ++apply_calls; }
      void poll_loop(uint32_t) noexcept override { ++poll_calls; }
      void arm_wake_grace(uint32_t) noexcept override { ++grace_calls; }
      void configure_hibernate_holds(const HibernateHoldPin *, size_t n) noexcept override {
        ++holds_cfg_calls;
        last_hold_count = n;
      }
      void release_deep_sleep_holds() noexcept override { ++release_holds_calls; }
      void apply_deep_sleep_holds() noexcept override { ++apply_holds_calls; }
      void release_pwr_key_wake_pad() noexcept override { ++release_key_calls; }
      void prepare_for_deep_sleep() noexcept override { ++prep_deep_calls; }
      void enter_deep_sleep(int32_t s) noexcept override { ++enter_deep_calls; last_deep_alarm_sec = s; }
      void note_imu(bool, uint32_t) noexcept override { ++note_imu_calls; }
    };
    struct MockTouch final : public ITouchDriver {
      int pump_calls{0}, sleep_calls{0}, recover_calls{0}, restart_calls{0};
      bool last_sleep{false};
      TouchFrame frame{};
      const char *name() const noexcept override { return "mock_gt911"; }
      uint8_t max_points() const noexcept override { return 5U; }
      bool is_ready() const noexcept override { return true; }
      void pump() noexcept override { ++pump_calls; }
      void set_sleep_mode(bool s) noexcept override { ++sleep_calls; last_sleep = s; }
      void recover_if_failed(uint32_t) noexcept override { ++recover_calls; }
      void prepare_for_restart() noexcept override { ++restart_calls; }
      TouchFrame last_frame() const noexcept override { return frame; }
    };

    auto &reg = hal_registry();
    reg.reset_to_defaults();
    LATTER_CHECK(std::string_view(hal_audio_codec().name()) == "none" && !hal_audio_codec().has_separate_adc());
    LATTER_CHECK(std::string_view(hal_battery_pmu().name()) == "none" && !hal_battery_pmu().present());
    float tmp_c = 99.0f;
    LATTER_CHECK(!hal_battery_pmu().read_die_temp_c(tmp_c) && tmp_c == 0.0f && hal_battery_pmu().read_gauge_pct() == -1);
    LATTER_CHECK(std::string_view(hal_rtc().name()) == "none" && !hal_rtc().present() && !hal_rtc().restore_system_clock());
    LATTER_CHECK(std::string_view(hal_imu().name()) == "none" && !hal_imu().present() && !hal_imu().on_wom_interrupt(100U));
    LATTER_CHECK(std::string_view(hal_power_sleep().name()) == "none");
    LATTER_CHECK(std::string_view(hal_touch().name()) == "none" && hal_touch().max_points() == 0U && !hal_touch().is_ready());
    LATTER_CHECK(hal_touch().last_frame().empty());

    MockCodec codec{};
    MockPmu pmu{};
    MockRtc rtc{};
    MockImu imu{};
    MockPowerSleep pm{};
    MockTouch touch{};
    touch.frame.count = 2U;
    touch.frame.points[0] = TouchPointState{0U, 100, 120, true};
    touch.frame.points[1] = TouchPointState{1U, 200, 220, true};

    reg.set_audio_codec(&codec);
    reg.set_battery_pmu(&pmu);
    reg.set_rtc(&rtc);
    reg.set_imu(&imu);
    reg.set_power_sleep(&pm);
    reg.set_touch(&touch);

    LATTER_CHECK(std::string_view(hal_audio_codec().name()) == "mock_es8311" && hal_audio_codec().has_separate_adc());
    hal_audio_codec().init_low_emi(16, 41, 45, 0);
    hal_audio_codec().configure_soft_ramp();
    hal_audio_codec().set_dac_mute(true);
    hal_audio_codec().set_standby(true);
    hal_audio_codec().latch_adc_csm();
    hal_audio_codec().hibernate();
    hal_audio_codec().reset_standby_state();
    LATTER_CHECK(codec.init_calls == 1 && codec.ramp_calls == 1 && codec.mute_calls == 1 && codec.last_mute &&
                 codec.standby_calls == 1 && codec.last_standby && codec.csm_calls == 1 && codec.hib_calls == 1 &&
                 codec.reset_calls == 1);

    LATTER_CHECK(std::string_view(hal_battery_pmu().name()) == "mock_axp2101" && hal_battery_pmu().present());
    hal_battery_pmu().boot_battery_check();
    hal_battery_pmu().init();
    hal_battery_pmu().poll_1s(5000U, false, false, 0);
    LATTER_CHECK(hal_battery_pmu().read_die_temp_c(tmp_c) && std::fabs(tmp_c - 41.5f) < 0.01f);
    LATTER_CHECK(hal_battery_pmu().read_gauge_pct() == 83);
    int32_t alarm_sec = 900;
    LATTER_CHECK(!hal_battery_pmu().power_off_for_hibernate(alarm_sec));
    LATTER_CHECK(pmu.boot_calls == 1 && pmu.init_calls == 1 && pmu.poll_calls == 1 &&
                 pmu.hib_calls == 1 && pmu.last_alarm_sec == 900);
    hal_power_sleep().prepare_for_deep_sleep();
    hal_power_sleep().enter_deep_sleep(alarm_sec);
    LATTER_CHECK(pm.prep_deep_calls == 1 && pm.enter_deep_calls == 1 && pm.last_deep_alarm_sec == 900);

    LATTER_CHECK(hal_rtc().present() && hal_rtc().restore_system_clock() && hal_rtc().sync_from_system_clock());
    LATTER_CHECK(rtc.restore_calls == 1 && rtc.sync_calls == 1);

    LATTER_CHECK(hal_imu().present());
    hal_imu().set_power_mode(ImuPowerMode::WakeOnMotion, 6000U, false);
    LATTER_CHECK(hal_imu().on_wom_interrupt(6100U));
    hal_imu().hibernate();
    LATTER_CHECK(imu.mode_calls == 1 && imu.last_mode == ImuPowerMode::WakeOnMotion &&
                 imu.wom_calls == 1 && imu.hib_calls == 1);

    const HibernateHoldPin holds[2] = {{46, 0U}, {12, 1U}};
    hal_power_sleep().init();
    hal_power_sleep().apply(true, 1U);
    hal_power_sleep().poll_loop(7000U);
    hal_power_sleep().arm_wake_grace(7100U);
    hal_power_sleep().configure_hibernate_holds(holds, 2U);
    hal_power_sleep().release_deep_sleep_holds();
    hal_power_sleep().apply_deep_sleep_holds();
    hal_power_sleep().release_pwr_key_wake_pad();
    hal_power_sleep().note_imu(true, 3U);
    LATTER_CHECK(pm.init_calls == 1 && pm.apply_calls == 1 && pm.poll_calls == 1 && pm.grace_calls == 1 &&
                 pm.holds_cfg_calls == 1 && pm.last_hold_count == 2U && pm.release_holds_calls == 1 &&
                 pm.apply_holds_calls == 1 && pm.release_key_calls == 1 && pm.note_imu_calls == 1);

    LATTER_CHECK(hal_touch().max_points() == 5U && hal_touch().is_ready());
    hal_touch_pump();
    hal_touch_set_sleep_mode(true);
    hal_touch_recover_if_failed(8000U);
    hal_touch_prepare_for_restart();
    const TouchFrame tf = hal_touch().last_frame();
    LATTER_CHECK(tf.count == 2U && tf.find_id(1U) != nullptr && tf.find_id(1U)->x == 200 &&
                 tf.find_id(9U) == nullptr);
    LATTER_CHECK(touch.pump_calls == 1 && touch.sleep_calls == 1 && touch.last_sleep &&
                 touch.recover_calls == 1 && touch.restart_calls == 1);

    // nullptr sets revert safely to Null* defaults, and reset_to_defaults() restores every slot.
    reg.set_touch(nullptr);
    LATTER_CHECK(std::string_view(hal_touch().name()) == "none" && !hal_touch().is_ready());
    reg.reset_to_defaults();
    LATTER_CHECK(std::string_view(hal_audio_codec().name()) == "none");
    LATTER_CHECK(std::string_view(hal_battery_pmu().name()) == "none");
    LATTER_CHECK(std::string_view(hal_rtc().name()) == "none");
    LATTER_CHECK(std::string_view(hal_imu().name()) == "none");
    LATTER_CHECK(std::string_view(hal_power_sleep().name()) == "none");
  }

  // 2. Multi-touch TouchFrame[5] decoders across all 4 controller families in include/hal_touch.h
  {
    // 2a. FocalTech FT5x06 / FT6336 / FT3168 (REG 0x02: count + up to 5 x 6-byte records)
    LATTER_CHECK(decode_focaltech_multitouch(nullptr, 5U).kind == TouchSampleKind::Invalid);
    const uint8_t ft_short[4] = {0x01U, 0x00U, 0x10U, 0x00U};
    LATTER_CHECK(decode_focaltech_multitouch(ft_short, 4U).kind == TouchSampleKind::Invalid);
    const uint8_t ft_cnt0[5] = {0x00U, 0U, 0U, 0U, 0U};
    LATTER_CHECK(decode_focaltech_multitouch(ft_cnt0, 5U).kind == TouchSampleKind::Released);
    const uint8_t ft_cnt6[5] = {0x06U, 0U, 0U, 0U, 0U};
    LATTER_CHECK(decode_focaltech_multitouch(ft_cnt6, 5U).kind == TouchSampleKind::Invalid);

    // 5-point full FocalTech frame (press=0x00, contact=0x80)
    uint8_t ft5[31]{};
    ft5[0] = 0x05U;
    for (uint8_t i = 0U; i < 5U; ++i) {
      const uint16_t x = static_cast<uint16_t>(100U + i * 75U);
      const uint16_t y = static_cast<uint16_t>(50U + i * 60U);
      const uint8_t ev = (i % 2U == 0U) ? 0x00U : 0x80U;
      const size_t off = 1U + static_cast<size_t>(i) * 6U;
      ft5[off] = static_cast<uint8_t>(ev | ((x >> 8U) & 0x0FU));
      ft5[off + 1U] = static_cast<uint8_t>(x & 0xFFU);
      ft5[off + 2U] = static_cast<uint8_t>((i << 4U) | ((y >> 8U) & 0x0FU));
      ft5[off + 3U] = static_cast<uint8_t>(y & 0xFFU);
    }
    const auto r_ft5 = decode_focaltech_multitouch(ft5, sizeof(ft5));
    LATTER_CHECK(r_ft5.kind == TouchSampleKind::Contact && r_ft5.count == 5U && !r_ft5.ack_buffer);
    for (uint8_t i = 0U; i < 5U; ++i) {
      LATTER_CHECK(r_ft5.points[i].id == i &&
                   r_ft5.points[i].raw_x == static_cast<int16_t>(100 + i * 75) &&
                   r_ft5.points[i].raw_y == static_cast<int16_t>(50 + i * 60));
    }

    // 2-point FocalTech frame where pt0 is Lift (event_flag=0x01 -> 0x40) and pt1 is Contact (0x80)
    uint8_t ft_lift[13]{};
    ft_lift[0] = 0x02U;
    ft_lift[1] = 0x40U; ft_lift[2] = 0x10U; ft_lift[3] = 0x00U; ft_lift[4] = 0x20U;
    ft_lift[7] = 0x81U; ft_lift[8] = 0x2CU; ft_lift[9] = 0x30U; ft_lift[10] = 0xF0U;  // id=3, x=300, y=240
    const auto r_ft_lift = decode_focaltech_multitouch(ft_lift, sizeof(ft_lift));
    LATTER_CHECK(r_ft_lift.kind == TouchSampleKind::Contact && r_ft_lift.count == 1U &&
                 r_ft_lift.points[0].id == 3U && r_ft_lift.points[0].raw_x == 300 &&
                 r_ft_lift.points[0].raw_y == 240);
    ft_lift[7] = 0x41U;  // Both lifted -> Released
    LATTER_CHECK(decode_focaltech_multitouch(ft_lift, sizeof(ft_lift)).kind == TouchSampleKind::Released);

    // 2b. Goodix GT911 (status 0x814E + 8 bytes/point at 0x814F)
    const auto r_gt_nr = decode_gt911_multitouch(0x02U, nullptr, 0U);
    LATTER_CHECK(r_gt_nr.kind == TouchSampleKind::NotReady && !r_gt_nr.ack_buffer);
    const auto r_gt_rel = decode_gt911_multitouch(0x80U, nullptr, 0U);
    LATTER_CHECK(r_gt_rel.kind == TouchSampleKind::Released && r_gt_rel.ack_buffer);
    const auto r_gt_inv = decode_gt911_multitouch(0x86U, nullptr, 0U);
    LATTER_CHECK(r_gt_inv.kind == TouchSampleKind::Invalid && r_gt_inv.ack_buffer);

    uint8_t gt5[40]{};
    for (uint8_t i = 0U; i < 5U; ++i) {
      const uint16_t x = static_cast<uint16_t>(120U + i * 110U);
      const uint16_t y = static_cast<uint16_t>(80U + i * 95U);
      const size_t off = static_cast<size_t>(i) * 8U;
      gt5[off] = static_cast<uint8_t>(i + 1U);
      gt5[off + 1U] = static_cast<uint8_t>(x & 0xFFU);
      gt5[off + 2U] = static_cast<uint8_t>(x >> 8U);
      gt5[off + 3U] = static_cast<uint8_t>(y & 0xFFU);
      gt5[off + 4U] = static_cast<uint8_t>(y >> 8U);
    }
    const auto r_gt5 = decode_gt911_multitouch(0x85U, gt5, sizeof(gt5));
    LATTER_CHECK(r_gt5.kind == TouchSampleKind::Contact && r_gt5.ack_buffer && r_gt5.count == 5U);
    for (uint8_t i = 0U; i < 5U; ++i) {
      LATTER_CHECK(r_gt5.points[i].id == static_cast<uint8_t>(i + 1U) &&
                   r_gt5.points[i].raw_x == static_cast<int16_t>(120 + i * 110) &&
                   r_gt5.points[i].raw_y == static_cast<int16_t>(80 + i * 95));
    }

    // 2c. Hynitron CST9217 (7-byte header + optional 5 bytes/point extra_pts; sync byte 0xAB)
    auto pack_cst_pt = [](uint8_t dst[5], uint8_t id, uint8_t ev, uint16_t x, uint16_t y) {
      dst[0] = static_cast<uint8_t>((id << 4U) | (ev & 0x0FU));
      dst[1] = static_cast<uint8_t>((x >> 4U) & 0xFFU);
      dst[2] = static_cast<uint8_t>((y >> 4U) & 0xFFU);
      dst[3] = static_cast<uint8_t>(((x & 0x0FU) << 4U) | (y & 0x0FU));
      dst[4] = 0x20U;
    };
    uint8_t cst_hdr[7]{};
    cst_hdr[6] = 0x00U;  // missing 0xAB sync -> NotReady
    LATTER_CHECK(decode_cst9217_multitouch(cst_hdr).kind == TouchSampleKind::NotReady);
    cst_hdr[5] = 0x00U;
    cst_hdr[6] = 0xABU;  // 0 fingers -> Released
    LATTER_CHECK(decode_cst9217_multitouch(cst_hdr).kind == TouchSampleKind::Released);

    // 5-point CST9217 frame with num_touches=7 clamped cleanly to 5
    pack_cst_pt(cst_hdr, 0U, 0x06U, 372U, 466U);
    cst_hdr[5] = 0x07U;
    cst_hdr[6] = 0xABU;
    uint8_t cst_extra[20]{};
    for (uint8_t i = 1U; i < 5U; ++i) {
      pack_cst_pt(cst_extra + static_cast<size_t>(i - 1U) * 5U, i, 0x06U,
                  static_cast<uint16_t>(100U + i * 50U), static_cast<uint16_t>(200U + i * 40U));
    }
    const auto r_cst5 = decode_cst9217_multitouch(cst_hdr, cst_extra, sizeof(cst_extra));
    LATTER_CHECK(r_cst5.kind == TouchSampleKind::Contact && r_cst5.count == 5U);
    LATTER_CHECK(r_cst5.points[0].id == 0U && r_cst5.points[0].raw_x == 372 && r_cst5.points[0].raw_y == 466);
    LATTER_CHECK(r_cst5.points[4].id == 4U && r_cst5.points[4].raw_x == 300 && r_cst5.points[4].raw_y == 360);

    // 2d. Hynitron CST816S (1-point hardware wrapped into TouchDecodedMultiFrame)
    LATTER_CHECK(decode_cst816s_multitouch(nullptr).kind == TouchSampleKind::Invalid);
    const uint8_t c816_pt[6] = {0x00U, 0x01U, 0x80U, 0xFAU, 0x01U, 0x04U};
    const auto r_816 = decode_cst816s_multitouch(c816_pt);
    LATTER_CHECK(r_816.kind == TouchSampleKind::Contact && r_816.count == 1U &&
                 r_816.points[0].id == 0U && r_816.points[0].raw_x == 250 && r_816.points[0].raw_y == 260);
    const uint8_t c816_rel[6] = {0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU};
    LATTER_CHECK(decode_cst816s_multitouch(c816_rel).kind == TouchSampleKind::Released);
  }

  // 3. Bench Checkpoint A runtime primitives: anchored tick drift suppression,
  //    MwwStartGuard duplicate-start suppression, and AudioHwCont preservation.
  {
    using namespace latter_core;

    // 3a. poll_anchored_tick: zero cumulative drift across repeated 75 ms overruns,
    //     catch-up clamp after long stalls >= 2*period, and wrap-safe uint32_t math.
    uint32_t anchor = 0U;
    LATTER_CHECK(!poll_anchored_tick(anchor, 500U, 1000U));
    LATTER_CHECK(poll_anchored_tick(anchor, 1000U, 1000U) && anchor == 1000U);
    LATTER_CHECK(poll_anchored_tick(anchor, 2075U, 1000U) && anchor == 2000U);
    LATTER_CHECK(!poll_anchored_tick(anchor, 2999U, 1000U));
    LATTER_CHECK(poll_anchored_tick(anchor, 3000U, 1000U) && anchor == 3000U);
    // Stall >= 2*period snaps once without firing a burst of catch-up ticks.
    LATTER_CHECK(poll_anchored_tick(anchor, 10000U, 1000U) && anchor == 10000U);
    LATTER_CHECK(!poll_anchored_tick(anchor, 10999U, 1000U));
    // Wrap-around across UINT32_MAX.
    uint32_t wrap_anchor = 0xFFFFFF00U;
    LATTER_CHECK(!poll_anchored_tick(wrap_anchor, 0x00000200U, 1000U));
    LATTER_CHECK(poll_anchored_tick(wrap_anchor, 0x00000300U, 1000U) &&
                 wrap_anchor == static_cast<uint32_t>(0xFFFFFF00U + 1000U));

    // 3b. MwwStartGuard suppresses duplicate start() calls while MicroWakeWord::loop()
    //     has not yet transitioned is_running() to true.
    MwwStartGuard g{};
    LATTER_CHECK(g.can_start(false, 1000U));
    g.note_started(1000U);
    LATTER_CHECK(!g.can_start(false, 1000U));
    LATTER_CHECK(!g.can_start(false, 1499U));
    // Timeout fallback after 500 ms if MWW never started.
    LATTER_CHECK(g.can_start(false, 1500U));
    g.note_started(1500U);
    // Once hardware reports running, pending clears and start stays blocked while running.
    LATTER_CHECK(!g.can_start(true, 1510U) && !g.pending);
    // Explicit clear (stop_mww / on_mww_detected) allows immediate re-arm.
    g.note_started(1600U);
    g.clear();
    LATTER_CHECK(g.can_start(false, 1605U));

    // 3c. merge_audio_hw_cont preserves an in-flight continuation across None housekeeping calls.
    enum class MockCont : uint8_t { None = 0, StartVa = 1, StartAlarm = 2 };
    static_assert(merge_audio_hw_cont(MockCont::StartVa, MockCont::None, MockCont::None) ==
                  MockCont::StartVa);
    static_assert(merge_audio_hw_cont(MockCont::StartVa, MockCont::StartAlarm, MockCont::None) ==
                  MockCont::StartAlarm);
    static_assert(merge_audio_hw_cont(MockCont::None, MockCont::StartVa, MockCont::None) ==
                  MockCont::StartVa);

    // 3d. is_inflight_download_busy guards ESPHome OnlineImage active downloads against
    //     inflight_url overwrite (which otherwise corrupts loaded_url on completion).
    static_assert(!is_inflight_download_busy("", 1000U, 1050U));
    static_assert(is_inflight_download_busy("http://ha/art?v=1", 1000U, 1500U));
    static_assert(is_inflight_download_busy("http://ha/art?v=1", 1000U, 15999U));
    static_assert(!is_inflight_download_busy("http://ha/art?v=1", 1000U, 16000U));
    static_assert(is_inflight_download_busy("http://ha/art?v=1", 0U, 16000U));
  }
}

}  // namespace

void run_power_audio_hal_tests() {
  test_battery_model_and_power_policy();
  test_beacon_boot_gate_and_touch_reboot_safety();
  test_phase1_boot_wake_hibernate_and_ble_roaming();
  test_phase4_audio_session_and_music_pause_timeout();
  test_panel_dcs_timeout_isolation_and_wake_grace();
  test_display_lifecycle_controller();
  test_audio_path_and_intercom_arbitrator();
  test_profiler_timer_and_logging_policy();
  test_compiled_camera_and_power_supervisors();
  test_video_fetchers_and_intercom();
  test_manual_screensaver_preview_and_battery_clock_sweep();
  test_hibernate_wake_boot_sync_gate_and_timing();
  test_wave3_audio_intercom_and_screenoff_hardening();
  test_wave4_touch_hal_stuck_and_wake_gate();
  test_pocket_telemetry_va_rpc_and_usb_soc_slew();
  test_pwm_prof_log_throttle();
  test_ota_progress_redraw_cadence();
  test_phase3_hal_registry_and_multitouch_decoders();
}

}  // namespace latter_test
