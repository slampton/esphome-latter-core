#include "test_harness.h"

namespace latter_test {

namespace {

void render_active_hit_frame(HostSurfaceFixture &fix, uint32_t now_ms = 0U) {
  if (now_ms != 0U) {
    fix.ctx.now_ms = now_ms;
  }
  fix.prime_full_frame(latter_core::runtime_state().nav.gui_page);
  latter_ui::render_active_page(fix.surf, fix.ctx);
}

void render_takeover_hit_frame(HostSurfaceFixture &fix, int page_id, uint32_t sig,
                               const latter_ui::SystemTakeoverState &st) {
  fix.prime_full_frame(page_id, sig);
  LATTER_CHECK(latter_ui::render_system_takeovers(fix.surf, fix.ctx, st));
}

void run_pinch_gesture(latter_ui::TouchGestureEngine &eng, int16_t cx, int16_t cy,
                       int16_t half_d0, int16_t half_d1, uint32_t t0,
                       bool single_finger_lead = true) {
  if (single_finger_lead) {
    eng.on_touch_frame(make_touch_frame(
        t0, {{0U, static_cast<int16_t>(cx - half_d0), cy, true}}));
  }
  eng.on_touch_frame(make_touch_frame(t0 + 20U, {
      {0U, static_cast<int16_t>(cx - half_d0), cy, true},
      {1U, static_cast<int16_t>(cx + half_d0), cy, true},
  }));
  eng.on_touch_frame(make_touch_frame(t0 + 60U, {
      {0U, static_cast<int16_t>(cx - half_d1), cy, true},
      {1U, static_cast<int16_t>(cx + half_d1), cy, true},
  }));
}

void test_touch_hal_kinematic_gestures_and_d049_d050() {
  using namespace latter_ui;
  using namespace latter_core;

  LATTER_CHECK(layout().home_zone_y() > layout().app_dock_y);
  if (SCREEN_W == 720 && SCREEN_H == 720) {
    LATTER_CHECK(layout().home_zone_y() == 648);
  }

  for (int ppi : {165, 254, 266, 313, 315}) {
    const KinematicMetrics km = KinematicMetrics::for_ppi(ppi);
    LATTER_CHECK(km.swipe_flick_px <= km.tap_slop_px && km.tap_slop_px < km.swipe_live_px);

    TouchGestureState g{};
    g.begin(160, 240, 1000U, PageId::HOME, 101);
    const int roll_px = std::max(1, mm_to_px_for(1.20f, ppi));
    g.record_move(160 + roll_px, 240, 1025U, ppi);
    LATTER_CHECK(!g.tap_cancelled && !g.swipe_committed);

    g.begin(160, 240, 3000U, PageId::HOME, 101);
    const int fast_px = std::max(km.swipe_flick_px, km.tap_slop_px + 1);
    g.record_move(160 - fast_px, 240, 3035U, ppi);
    LATTER_CHECK(g.tap_cancelled);
    LATTER_CHECK(eval_kinematic_horiz_swipe(-fast_px, 0, 35U, true, ppi, g.axis_lock) == +1);

    g.begin(160, 240, 4000U, PageId::HOME, 101);
    const int full_px = km.swipe_live_px + 2;
    g.record_move(160 + full_px, 242, 4090U, ppi);
    LATTER_CHECK(g.axis_lock == GestureAxisLock::Horizontal);
    LATTER_CHECK(eval_kinematic_horiz_swipe(full_px, 2, 90U, false, ppi, g.axis_lock) == -1);

    // Sticky early Vertical jitter lock near curved bezel / mode bar must recover to Horizontal
    // once displacement reaches >= 2x swipe_live_px with >= 2:1 dominance, without breaking Slider locks.
    g.begin(320, 395, 5000U, PageId::MUSIC, 139264);
    g.record_move(318, 395 - km.axis_lock_px - 2, 5020U, ppi);
    LATTER_CHECK(g.axis_lock == GestureAxisLock::Vertical);
    g.record_move(320 - km.swipe_live_px * 3, 395, 5140U, ppi);
    LATTER_CHECK(g.axis_lock == GestureAxisLock::Horizontal);
    LATTER_CHECK(eval_kinematic_horiz_swipe(-km.swipe_live_px * 3, 0, 140U, true, ppi, GestureAxisLock::Vertical) == +1);
    LATTER_CHECK(eval_kinematic_horiz_swipe(-km.swipe_live_px * 3, 0, 140U, true, ppi, GestureAxisLock::Slider) == 0);
  }

  edge_bounce().clear();
  bool changed = true;
  const int p0 = step_pager_index(0, 0, 2, -1, false, GestureAxisLock::Horizontal, PageId::HOME, 5000U, changed);
  LATTER_CHECK(p0 == 0 && !changed && edge_bounce().is_active(PageId::HOME, GestureAxisLock::Horizontal, 5040U));

  touch_router() = TouchRouter{};
  const uint32_t key_vol_up = make_tap_target_key(PageId::REMOTE, WidgetId::REMOTE_VOL_UP, 0);
  const uint32_t key_vol_dn = make_tap_target_key(PageId::REMOTE, WidgetId::REMOTE_VOL_DOWN, 0);
  LATTER_CHECK(touch_router().allow_tap(1000U, TOUCH_DEBOUNCE_RAPID, key_vol_up));
  LATTER_CHECK(!touch_router().allow_tap(1040U, TOUCH_DEBOUNCE_RAPID, key_vol_up));
  LATTER_CHECK(touch_router().allow_tap(1025U, TOUCH_DEBOUNCE_RAPID, key_vol_dn));

  (void)accept_screen_off_tap("disabled", false, 900U);
  LATTER_CHECK(accept_screen_off_tap("single_tap", false, 1000U));
  (void)accept_screen_off_tap("disabled", false, 1900U);
  LATTER_CHECK(!accept_screen_off_tap("double_tap", false, 2000U));
  LATTER_CHECK(!accept_screen_off_tap("double_tap", false, 2020U));
  LATTER_CHECK(accept_screen_off_tap("double_tap", false, 2240U));
  LATTER_CHECK(!accept_screen_off_tap("docked_only", false, 5000U));
  LATTER_CHECK(accept_screen_off_tap("docked_only", true, 5100U));
}

void test_quick_actions_d074() {
  using namespace latter_ui;
  using namespace latter_core;

  PersistedDevicePrefs p{};
  p.manual_brightness = 62U;
  p.day_brightness = 84U;
  p.night_brightness = 28U;
  p.bedtime_brightness = 11U;
  p.day_start_hour = 7U;
  p.night_start_hour = 20U;

  struct BriTargetCase {
    bool bedtime;
    const char *mode;
    const char *sun;
    int hour;
    bool check_kind;
    ActiveBrightnessTargetKind expected_kind;
    uint8_t expected_pct;
  };
  static constexpr BriTargetCase kBriCases[] = {
      {true, "sun_synchronized", "above_horizon", 12, true, ActiveBrightnessTargetKind::BEDTIME, 11U},
      {false, "disabled", "above_horizon", 12, false, ActiveBrightnessTargetKind::DAY, 62U},
      {false, "sun_synchronized", "above_horizon", 22, false, ActiveBrightnessTargetKind::DAY, 84U},
      {false, "sun_synchronized", "below_horizon", 13, false, ActiveBrightnessTargetKind::NIGHT, 28U},
      {false, "time_schedule", "above_horizon", 6, true, ActiveBrightnessTargetKind::NIGHT, 28U},
      {false, "time_schedule", "below_horizon", 12, true, ActiveBrightnessTargetKind::DAY, 84U},
  };
  for (const auto &tc : kBriCases) {
    p.bedtime_active = tc.bedtime;
    p.auto_brightness_mode = static_cast<uint8_t>(find_pref_option_index(kPrefOptsAutoBrightnessMode, tc.mode));
    const auto res = resolve_active_brightness_target(p, tc.sun, true, tc.hour);
    if (tc.check_kind) {
      LATTER_CHECK(res.kind == tc.expected_kind);
    }
    LATTER_CHECK(res.pct == tc.expected_pct);
  }

  const uint32_t sig_qa = compute_takeover_signature(false, false, true, 0, false, false, false, false, false, true);
  LATTER_CHECK(sig_qa == (1U << 11));

  DeviceRuntimeState rs{};
  rs.nav.gui_page = PageId::AREA;
  p = PersistedDevicePrefs{};
  p.home_screen_enabled = true;
  p.return_to_home_timeout = 1U;  // 30s default
  const int ctx_closed = compute_touch_context(rs);
  rs.nav.quick_actions_open = true;
  LATTER_CHECK(should_return_to_home_on_idle(rs, p, false));
  LATTER_CHECK(compute_touch_context(rs) != ctx_closed);
  LATTER_CHECK(quick_actions_idle_timeout_ms(p) == 30000U);

  // Power supervisor 1s idle auto-close matrix (D-134):
  auto &rt_g = runtime_state();
  auto &pr_g = persisted_prefs();
  const auto saved_rt = rt_g;
  const auto saved_pr = pr_g;
  const uint32_t saved_wake_ms = last_screen_wake_ms();

  // 1. On AREA with Quick Actions open -> RTH fires after 30s (unless touch_active).
  rt_g = DeviceRuntimeState{};
  pr_g = PersistedDevicePrefs{};
  pr_g.home_screen_enabled = true;
  pr_g.return_to_home_timeout = 1U;
  rt_g.nav.gui_page = PageId::AREA;
  rt_g.nav.quick_actions_open = true;
  last_screen_wake_ms() = 10000U;
  reset_test_spies();
  spy_runtime().panel_on = true;
  spy_ui_bridge().last_touch_override = 10000U;
  spy_ui_bridge().touch_active_override = true;
  run_power_supervisor_1s(50000U);
  LATTER_CHECK(spy_ui_bridge().navigate_home_calls == 0 && rt_g.nav.quick_actions_open);

  reset_test_spies();
  spy_runtime().panel_on = true;
  spy_ui_bridge().last_touch_override = 10000U;
  spy_ui_bridge().touch_active_override = false;
  run_power_supervisor_1s(50000U);
  LATTER_CHECK(spy_ui_bridge().navigate_home_calls == 1 && spy_runtime().apply_power_policy_calls == 1);

  // 2. On HOME, CAMERAS, REMOTE (RTH=30s) or AREA (RTH=Never) -> dismiss_quick_actions closes overlay after 30s.
  struct QaDismissCase {
    int page;
    uint8_t rth_timeout;
  };
  static constexpr QaDismissCase kDismissCases[] = {
      {PageId::HOME, 1U},
      {PageId::CAMERAS, 1U},
      {PageId::REMOTE, 1U},
      {PageId::AREA, 6U},
  };
  for (const auto &dc : kDismissCases) {
    pr_g.return_to_home_timeout = dc.rth_timeout;
    LATTER_CHECK(quick_actions_idle_timeout_ms(pr_g) == 30000U);
    rt_g = DeviceRuntimeState{};
    rt_g.nav.gui_page = dc.page;
    rt_g.nav.quick_actions_open = true;
    reset_test_spies();
    spy_runtime().panel_on = true;
    spy_ui_bridge().last_touch_override = 10000U;
    run_power_supervisor_1s(39000U);  // 29s idle -> still open
    LATTER_CHECK(spy_ui_bridge().navigate_home_calls == 0 && rt_g.nav.quick_actions_open);
    run_power_supervisor_1s(41000U);  // 31s idle -> auto-dismissed
    LATTER_CHECK(spy_ui_bridge().navigate_home_calls == 0 &&
                 spy_ui_bridge().schedule_disp_calls >= 1 && !rt_g.nav.quick_actions_open);
  }

  reset_test_spies();
  last_screen_wake_ms() = saved_wake_ms;
  rt_g = saved_rt;
  pr_g = saved_pr;
}

void test_time_app_world_clocks_alarms_and_horology() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  auto &p = persisted_prefs();
  p = PersistedDevicePrefs{};

  LATTER_CHECK(std::string_view(pref_home_clock_tap_cstr(p)) == "time_app");
  LATTER_CHECK(!p.show_utc_clock);
  LATTER_CHECK(resolve_backdrop_mode(10, 0, true, true, false, true) == BackdropMode::CustomWallpaper);
  LATTER_CHECK(resolve_backdrop_mode(0, 0, true, true, false, true) == BackdropMode::SolidBlack);

  LATTER_CHECK(sanitize_clock_label("  San  Francisco | Bay ; Home  ") == "San Francisco Bay Home");
  LATTER_CHECK(normalize_world_clocks_spec(
                   " Kyoto | Asia/Tokyo ; UTC|UTC ; |Europe/London ; kyoto|Asia/Tokyo ; "
                   "Bengaluru|Asia/Kolkata ; Hanoi|Asia/Bangkok ; Bangkok|Asia/Bangkok ")
               == "Kyoto|Asia/Tokyo;London|Europe/London;Bengaluru|Asia/Kolkata;Hanoi|Asia/Bangkok");

  const LocalTzInfo tz =
      parse_local_tz_info(R"({"z":"America/Los_Angeles","c":"Example City","a":"PDT","o":-420,"d":1})");
  LATTER_CHECK(tz.valid && tz.utc_offset_min == -420 && tz.is_dst);

  PrefMask chg{};
  uint32_t eff = 0U;
  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::SHOW_UTC_CLOCK, "1", chg, eff));
  LATTER_CHECK(set_pref_by_key_str(
      p, PrefKey::WORLD_CLOCKS,
      "Kyoto|Asia/Tokyo;Bengaluru|Asia/Kolkata;Hanoi|Asia/Bangkok;Bangkok|Asia/Bangkok",
      chg, eff));
  auto &ac = area_ctx_state();
  ac = AreaContextState{};
  ac.set_world_clocks_json(
      R"([{"z":"Asia/Tokyo","l":"Kyoto","a":"JST","o":540,"d":0},)"
      R"({"z":"Asia/Bangkok","l":"Hanoi","a":"ICT","o":420,"d":0},)"
      R"({"z":"Asia/Bangkok","l":"Bangkok","a":"ICT","o":420,"d":0}])");

  WorldClockEntry entries[kMaxWorldClocks + 1]{};
  LATTER_CHECK(collect_active_world_clocks(p, ac, entries) == 5);
  LATTER_CHECK(entries[0].is_pinned_utc && entries[2].city == "Bengaluru" && entries[2].utc_offset_min == 330);

  int h24 = 0, mm = 0, day_delta = 0;
  compute_world_clock_wall_time(86400U * 10U + 2U * 3600U, -420, 540, h24, mm, day_delta);
  LATTER_CHECK(h24 == 11 && mm == 0 && day_delta == 1);

  chg = 0ULL;
  LATTER_CHECK(format_alarms_summary(p) == "07:00|0|1;08:30|0|2");
  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::ALARMS_SUMMARY, "06:47|1|1;08:15|0|2;21:05|1|3", chg, eff));
  LATTER_CHECK(p.alarm_count == 3U && format_alarms_summary(p) == "06:47|1|1;08:15|0|2;21:05|1|3");
  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::ALARMS_SUMMARY, "", chg, eff));
  LATTER_CHECK(p.alarm_count == 0U && format_alarms_summary(p).empty());
  const char *six_alarms = "06:00|1|1;07:00|0|1;08:00|1|2;09:00|0|0;10:00|1|3;11:00|0|0";
  LATTER_CHECK(set_pref_by_key_str(p, PrefKey::ALARMS_SUMMARY, six_alarms, chg, eff));
  LATTER_CHECK(p.alarm_count == 6U && format_alarms_summary(p) == six_alarms);
  LATTER_CHECK(!set_pref_by_key_str(
      p, PrefKey::ALARMS_SUMMARY,
      "06:00|1|1;07:00|0|1;08:00|1|2;09:00|0|0;10:00|1|3;11:00|0|0;12:00|0|0", chg, eff));
  LATTER_CHECK(p.alarm_count == 6U);

  TimerRuntimeState dyn_ts{};
  LATTER_CHECK(dyn_ts.active_count == 2U);
  LATTER_CHECK(add_timer_slot(dyn_ts, 420) == 2 && dyn_ts.active_count == 3U && dyn_ts.slots[2].duration_sec == 420);
  LATTER_CHECK(delete_timer_slot(dyn_ts, 2) && dyn_ts.active_count == 2U);
  LATTER_CHECK(delete_timer_slot(dyn_ts, 1) && dyn_ts.active_count == 1U);
  LATTER_CHECK(!delete_timer_slot(dyn_ts, 0) && dyn_ts.active_count == 1U);

  StopwatchRuntimeState sw{};
  sw.running = true;
  sw.record_lap_elapsed(12450U);
  sw.record_lap_elapsed(27900U);
  LATTER_CHECK(sw.lap_count == 2 && sw.lap_splits_ms[0] == 12450U && sw.lap_splits_ms[1] == 15450U);

  LATTER_CHECK(!alarm_editor_blink_dim(1000U, 1000U) && alarm_editor_blink_dim(1500U, 1000U));
}

void test_live_touch_engine_end_to_end_5geom() {
  using namespace latter_ui;
  using namespace latter_core;

  auto &fix = shared_ui_fixture();
  reset_runtime_state();
  reset_all_proto_rev_guards();
  touch_router() = TouchRouter{};

  auto &eng = touch_engine();
  reset_test_spies();
  eng.runtime() = UiTouchRuntime{};
  eng.runtime().panel_is_on = true;
  eng.runtime().time_valid = true;
  eng.runtime().time_year = 2026;
  eng.runtime().time_month = 11;
  eng.runtime().time_day = 21;
  eng.runtime().time_hour = 14;
  eng.runtime().time_minute = 35;

  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};
  prefs.home_screen_enabled = true;
  prefs.do_not_disturb = false;

  // 1. Render Home, then swipe down from top bezel to open Quick Actions (D-074)
  rs.nav.home_subpage = HomeSubpage::MAIN;
  rs.nav.quick_actions_open = false;
  fix.render_page_full(PageId::HOME);

  const int top_y = std::max(2, layout().top_edge_zone_y() / 2);
  const int swipe_dy = KinematicMetrics::for_ppi(LATTER_PANEL_PPI).swipe_live_px + 12;
  drag_points(eng, SCREEN_CX, top_y, SCREEN_CX, top_y + swipe_dy, 5000U, 45U, 60U);
  LATTER_CHECK(rs.nav.quick_actions_open);

  // 2. Render Quick Actions Control Shade (D-134) and exercise every zone end-to-end!
  prefs.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::Disabled);
  prefs.manual_brightness = 30U;
  prefs.volume_step_size = 5U;
  prefs.bedtime_active = false;
  prefs.do_not_disturb = false;
  eng.runtime().local_mp_volume = 0.50f;
  fix.ctx.spk_vol_pct = 50;

  SystemTakeoverState qa_st = SystemTakeoverState::from_context(fix.ctx);
  qa_st.quick_actions_open = true;
  render_takeover_hit_frame(fix, PageId::HOME, (1U << 11), qa_st);

  // 2a. Direct tap-to-position on Brightness slider (right quarter -> ~80%, not +10% step)
  const HitRegion *bri_hit = frame_hits().find_by_id(WidgetId::QUICK_BRI_SLIDER);
  LATTER_CHECK(bri_hit != nullptr);
  tap_point(eng, bri_hit->x0 + ((bri_hit->x1 - bri_hit->x0) * 4) / 5, bri_hit->cy(), 5500U, 40U);
  LATTER_CHECK(prefs.manual_brightness >= 75U && prefs.manual_brightness <= 85U);

  // 2b. Volume Stepper Deck: 0 ms touch-down step + press-and-hold repeat + Mute toggle + 0% clamp
  const HitRegion *vol_up = frame_hits().find_by_id(WidgetId::QUICK_VOL_UP_BTN);
  const HitRegion *vol_dn = frame_hits().find_by_id(WidgetId::QUICK_VOL_DOWN_BTN);
  const HitRegion *vol_mute = frame_hits().find_by_id(WidgetId::QUICK_VOL_MUTE_BTN);
  LATTER_CHECK(vol_up != nullptr && vol_dn != nullptr && vol_mute != nullptr);
  eng.on_touch_down(vol_up->cx(), vol_up->cy(), 5600U);
  LATTER_CHECK(eng.runtime().speaker_vol_pct() == 55);
  eng.tick(5600U + 320U + 10U);
  LATTER_CHECK(eng.runtime().speaker_vol_pct() == 60);
  eng.tick(5600U + 320U + 10U + 140U + 10U);
  LATTER_CHECK(eng.runtime().speaker_vol_pct() == 65);
  eng.on_touch_up(6120U);
  LATTER_CHECK(eng.runtime().speaker_vol_pct() == 65);

  eng.runtime().local_mp_volume = 0.03f;
  tap_hit(eng, vol_dn, 6250U, 40U);
  LATTER_CHECK(eng.runtime().speaker_vol_pct() == 0);

  tap_hit(eng, vol_mute, 6450U, 40U);
  LATTER_CHECK(eng.runtime().speaker_vol_pct() == 65);

  // 2c. 3-up Quick Action tiles (Bedtime + Do Not Disturb + Voice Assist)
  tap_wid(eng, WidgetId::QUICK_BEDTIME_TOGGLE, 6650U, 40U);
  LATTER_CHECK(prefs.bedtime_active);
  tap_wid(eng, WidgetId::QUICK_DND_TOGGLE, 6850U, 40U);
  LATTER_CHECK(prefs.do_not_disturb);

  reset_test_spies();
  tap_wid(eng, WidgetId::QUICK_ASSIST_BTN, 6940U, 30U);
  LATTER_CHECK(!rs.nav.quick_actions_open && spy_runtime().start_va_calls == 1);
  rs.nav.quick_actions_open = true;

  // 2d. Power Stage (D-141: labeled Screen Off pill + safety gap + compact Slide-to-Hibernate)
  const HitRegion *scr_off_hit = frame_hits().find_by_id(WidgetId::QUICK_SCREEN_OFF_BTN);
  LATTER_CHECK(scr_off_hit != nullptr);
#if LATTER_HAS_BATTERY
  {
    const HitRegion *hib_hit = frame_hits().find_by_id(WidgetId::QUICK_HIBERNATE_BTN);
    LATTER_CHECK(hib_hit != nullptr);
    LATTER_CHECK((hib_hit->x0 - scr_off_hit->x1) > dp_px(8) && scr_off_hit->x1 < hib_hit->x0);
    const int hib_inset = std::max(3, dp_px(4));
    const int hib_thumb_r = std::max(12, hib_hit->height() / 2 - hib_inset);
    const int hib_thumb_min_x = hib_hit->x0 + hib_inset + hib_thumb_r;
    const int hib_thumb_max_x = std::max(hib_thumb_min_x + 1, hib_hit->x1 + 1 - hib_inset - hib_thumb_r);

    // Tapping near the right edge of Screen Off must NOT arm Hibernate and must fire turn_screen_off()
    reset_test_spies();
    eng.on_touch_down(scr_off_hit->x1 - 2, scr_off_hit->cy(), 7100U);
    LATTER_CHECK(!rs.nav.qa_hib_drag_armed);
    eng.on_touch_up(7140U);
    LATTER_CHECK(!rs.nav.quick_actions_open);
    LATTER_CHECK(spy_runtime().turn_screen_off_calls == 1 && spy_runtime().start_instant_hibernation_calls == 0);
    rs.nav.quick_actions_open = true;

    // Right-side tap on Hibernate track must NOT arm or trigger hibernate
    reset_test_spies();
    eng.on_touch_down(hib_thumb_max_x, hib_hit->cy(), 7260U);
    LATTER_CHECK(!rs.nav.qa_hib_drag_armed);
    eng.on_touch_up(7300U);
    LATTER_CHECK(rs.nav.quick_actions_open && spy_runtime().start_instant_hibernation_calls == 0);

    // Partial slide (< 210/255) snaps back without hibernating
    eng.on_touch_down(hib_thumb_min_x, hib_hit->cy(), 7400U);
    LATTER_CHECK(rs.nav.qa_hib_drag_armed);
    eng.on_touch_move((hib_thumb_min_x + hib_thumb_max_x) / 2, hib_hit->cy(), 7440U);
    LATTER_CHECK(rs.nav.qa_hib_slide_q8 > 0U && rs.nav.qa_hib_slide_q8 < 210U);
    eng.on_touch_up(7480U);
    LATTER_CHECK(rs.nav.quick_actions_open);
    LATTER_CHECK(is_qa_hib_snapback_active(rs, 7520U) && !is_qa_hib_snapback_active(rs, 7750U));
    LATTER_CHECK(spy_runtime().start_instant_hibernation_calls == 0);

    // Full slide (>= 210/255) commits start_instant_hibernation(KEY) and clears Quick Actions
    eng.on_touch_down(hib_thumb_min_x, hib_hit->cy(), 7800U);
    eng.on_touch_move(hib_thumb_max_x, hib_hit->cy(), 7860U);
    LATTER_CHECK(rs.nav.qa_hib_slide_q8 >= 210U);
    eng.on_touch_up(7880U);
    LATTER_CHECK(!rs.nav.quick_actions_open);
    LATTER_CHECK(spy_runtime().start_instant_hibernation_calls == 1 &&
                 spy_runtime().last_hibernate_reason == HibernateReason::KEY);
    rs.nav.quick_actions_open = true;
  }
#endif

  // Close Quick Actions via bottom Pull-Shade Handle (BACK_BUTTON)
  tap_wid(eng, WidgetId::BACK_BUTTON, 8020U, 40U);
  LATTER_CHECK(!rs.nav.quick_actions_open);

  // 2e. Contextual Remote-Volume Target Switcher (D-142, Option 1A)
  {
    ScopedRpcOutbox qa_rpc{};
    auto &ms = media_state();
    const MediaState saved_ms = ms;
    const auto saved_music = rs.music;

    ms = MediaState{};
    ms.is_local = false;
    ms.state = "playing";
    ms.playing = true;
    ms.playback_state = MediaPlaybackState::Playing;
    ms.active_speaker = "media_player.lounge_speaker";
    ms.speaker_name = "Lounge Speaker";
    ms.has_volume = true;
    ms.volume = 0.425f;
    ms.muted = false;
    ms.media_caps = kMediaCapDefault | kMediaCapVolumeHalfStep;
    rs.music.remote_vol_pct = 42;
    rs.music.remote_vol_half_pct = 85;
    eng.runtime().local_mp_volume = 0.50f;
    fix.ctx.spk_vol_pct = 50;

    rs.nav.open_quick_actions();
    LATTER_CHECK(quick_actions_remote_vol_eligible(rs, ms, 8200U));
    LATTER_CHECK(quick_actions_controls_remote_volume(rs, ms, 8200U));

    auto render_qa_remote = [&](uint32_t t_ms) {
      fix.ctx.now_ms = t_ms;
      SystemTakeoverState st_r = SystemTakeoverState::from_context(fix.ctx);
      st_r.quick_actions_open = true;
      render_takeover_hit_frame(fix, PageId::HOME, (1U << 11), st_r);
    };

    render_qa_remote(8200U);
    const HitRegion *sw_hit = frame_hits().find_by_id(WidgetId::QUICK_VOL_TARGET_BTN);
    const HitRegion *r_bri = frame_hits().find_by_id(WidgetId::QUICK_BRI_SLIDER);
    const HitRegion *r_vup = frame_hits().find_by_id(WidgetId::QUICK_VOL_UP_BTN);
    const HitRegion *r_vmute = frame_hits().find_by_id(WidgetId::QUICK_VOL_MUTE_BTN);
    LATTER_CHECK(sw_hit != nullptr && r_bri != nullptr && r_vup != nullptr && r_vmute != nullptr);
    LATTER_CHECK(r_bri->y1 < sw_hit->y0 && sw_hit->y1 < r_vup->y0);

    // Step + hold-repeat targets remote speaker via media_volume RPC without altering built-in volume
    qa_rpc.clear();
    eng.on_touch_down(r_vup->cx(), r_vup->cy(), 8300U);
    LATTER_CHECK(eng.runtime().speaker_vol_pct() == 50 && qa_rpc.size() == 1U);
    LATTER_CHECK(qa_rpc.contains("media_volume") &&
                 qa_rpc.contains("media_player.lounge_speaker") &&
                 qa_rpc.contains("\"up\""));
    eng.tick(8300U + 320U + 10U);
    LATTER_CHECK(qa_rpc.size() == 2U && eng.runtime().speaker_vol_pct() == 50);
    eng.on_touch_up(8680U);

    // Mute button targets remote speaker & optimistically sets ms.muted; Vol+ optimistically unmutes
    qa_rpc.clear();
    tap_hit(eng, r_vmute, 8800U, 40U);
    LATTER_CHECK(ms.muted && eng.runtime().speaker_vol_pct() == 50);
    LATTER_CHECK(qa_rpc.size() == 1U && qa_rpc.contains("media_command") && qa_rpc.contains("mute_toggle"));
    qa_rpc.clear();
    tap_hit(eng, r_vup, 9000U, 40U);
    LATTER_CHECK(!ms.muted && qa_rpc.size() == 1U && qa_rpc.contains("media_volume"));

    // 1-tap on QUICK_VOL_TARGET_BTN flips to This Device -> steps & mutes built-in speaker only
    tap_hit(eng, sw_hit, 9200U, 40U);
    LATTER_CHECK(rs.nav.qa_vol_force_local && !quick_actions_controls_remote_volume(rs, ms, 9250U));
    render_qa_remote(9260U);
    qa_rpc.clear();
    tap_wid(eng, WidgetId::QUICK_VOL_UP_BTN, 9350U, 40U);
    LATTER_CHECK(eng.runtime().speaker_vol_pct() == 55 && qa_rpc.empty());

    // Second tap flips back to remote; closing resets qa_vol_force_local to Auto (remote-first)
    tap_wid(eng, WidgetId::QUICK_VOL_TARGET_BTN, 9550U, 40U);
    LATTER_CHECK(!rs.nav.qa_vol_force_local && quick_actions_controls_remote_volume(rs, ms, 9600U));
    rs.nav.qa_vol_force_local = true;
    rs.nav.clear_quick_actions();
    LATTER_CHECK(!rs.nav.qa_vol_force_local);

    // Paused remote playback or fixed-volume remote speaker hides switcher and falls back to local
    rs.nav.open_quick_actions();
    struct IneligibleCase {
      const char *state;
      bool playing;
      MediaPlaybackState pb;
      uint16_t caps;
      uint32_t ts;
    };
    static constexpr IneligibleCase kIneligible[] = {
        {"paused", false, MediaPlaybackState::Paused, kMediaCapDefault, 9700U},
        {"playing", true, MediaPlaybackState::Playing, kMediaCapPause, 9800U},
    };
    for (const auto &ic : kIneligible) {
      ms.state = ic.state;
      ms.playing = ic.playing;
      ms.playback_state = ic.pb;
      ms.media_caps = ic.caps;
      LATTER_CHECK(!quick_actions_remote_vol_eligible(rs, ms, ic.ts));
      render_qa_remote(ic.ts);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::QUICK_VOL_TARGET_BTN) == nullptr);
    }

    // ProtoDomainReducer refreshes Quick Actions cleanly on remote media volume & playback changes
    {
      ProtoDomainReducer red{};
      auto push_media = [&](const char *st_str, float vol_0_1, uint32_t t_ms) {
        ms.state = st_str;
        ms.playing = (std::string_view(st_str) == "playing");
        ms.playback_state = ms.playing ? MediaPlaybackState::Playing : MediaPlaybackState::Paused;
        ms.is_local = false;
        ms.active_speaker = "media_player.lounge_speaker";
        ms.speaker_name = "Lounge Speaker";
        ms.has_volume = true;
        ms.volume = vol_0_1;
        ms.media_caps = kMediaCapDefault;
        reset_test_spies();
        red.reduce("active_media", t_ms);
      };
      push_media("playing", 0.45f, 9900U);
      LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls > 0 && spy_ui_bridge().schedule_disp_calls > 0);
      push_media("playing", 0.55f, 9950U);
      LATTER_CHECK(spy_ui_bridge().schedule_quick_actions_vol_band_calls > 0 &&
                   spy_ui_bridge().mark_dirty_full_calls == 0);
      push_media("paused", 0.55f, 10000U);
      LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls > 0 && spy_ui_bridge().schedule_disp_calls > 0);
    }

    rs.nav.clear_quick_actions();
    ms = saved_ms;
    rs.music = saved_music;
  }

  // 3. Live PIN Gate entry (6-digit PIN + v1: session-key wrapping + zero plaintext leak)
  {
    ScopedRpcOutbox pin_rpc{};
    link_state().ha_connected = true;
    const std::string pin_kid = derive_test_pin_session_key(0x55U, "5001");

    area_ctx_state().security_pin_policy = "require_pin";
    rs.area.target_entity_id = "lock.front_door";
    LATTER_CHECK(!eng.gate_or_dispatch_area_action("lock.front_door", "unlock", 0, "Unlock Front Door", 8000U));
    LATTER_CHECK(ui::pin_pad_state().open);

    render_takeover_hit_frame(fix, PageId::HOME, (1U << 8), SystemTakeoverState::from_context(fix.ctx));
    uint32_t tap_t = 8200U;
    for (int d : {2, 4, 6, 8, 1, 0}) {
      tap_param(eng, WidgetId::PIN_PAD_KEY, static_cast<int16_t>(d), tap_t, 25U);
      tap_t += 120U;
    }
    LATTER_CHECK(ui::pin_pad_state().len == 6U);

    tap_wid(eng, WidgetId::PIN_PAD_SUBMIT, tap_t, 25U);
    LATTER_CHECK(!ui::pin_pad_state().open && ui::pin_pad_state().len == 0U);
    LATTER_CHECK(pin_rpc.contains("v1:" + pin_kid + ":") && !pin_rpc.contains("246810"));
    latter_rpc::clear_pin_session_key();
  }

  // 4. Home Dock renders interactive touch targets
  rs.nav.home_subpage = HomeSubpage::MAIN;
  fix.render_page_full(PageId::HOME);
  LATTER_CHECK(frame_hits().count > 0);

  // 5. Music Lyrics tap-to-wake transport overlay (Play/Pause, Prev, Next) & scroll guard (D-079)
  {
    reset_test_spies();
    ScopedRpcOutbox lyr_rpc{};
    link_state().ha_connected = true;

    auto &ms = media_state();
    ms = MediaState{};
    ms.playing = true;
    ms.state = "playing";
    ms.title = "Midnight City";
    ms.artist = "M83";
    ms.active_speaker = "media_player.office";
    ms.speaker_name = "Office";
    ms.duration = 244.0f;
    ms.position = 12.0f;
    ms.position_updated_ms = 13000U;

    rs.nav.gui_page = PageId::MUSIC;
    rs.music.view = MusicView::LYRICS;
    rs.music.drilldown = MusicDrilldown::NONE;
    rs.music.takeover = MusicTakeover::NONE;
    rs.music.hud_active = false;
    rs.music.hud_timer = 0U;
    const std::string tkey = build_music_track_key(ms.title, ms.artist);
    std::string lrc_blob;
    {
      JsonWriter jw(lrc_blob);
      jw.begin_array();
      for (int i = 0; i < 16; ++i) {
        jw.begin_array();
        jw.val_int(i * 10000);
        jw.val_str("Lyric line " + std::to_string(i + 1) + " shining through the night");
        jw.end_array();
      }
      jw.end_array();
    }
    (void)apply_music_lyrics_action(2, 1, 0, 1, tkey, true, lrc_blob, rs.music.lyrics);
    rs.music.lyrics.scroll_px = 0;
    rs.music.lyrics.target_scroll_px = 0;

    // Ambient mode (D-126): no transport yet, bottom-right menu circle + direct tap-to-seek lyrics active
    render_active_hit_frame(fix, 13000U);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_PLAY_PAUSE) == nullptr);
    const HitRegion *hud_btn = frame_hits().find_by_id(WidgetId::MUSIC_LYRICS_HUD_BTN);
    const HitRegion *lyric_hit = frame_hits().find_by_slot_part(WidgetId::MUSIC_LYRIC_LINE, 0);
    LATTER_CHECK(hud_btn != nullptr && lyric_hit != nullptr);
    const int hud_cx = hud_btn->cx();
    const int hud_cy = hud_btn->cy();
    const int hud_vis_r = hud_btn->radius();
    std::vector<std::pair<int, int>> ambient_lyric_pts;
    for (uint8_t i = 0; i < frame_hits().count; ++i) {
      const auto &hr = frame_hits().regions[i];
      if (hr.widget_id == WidgetId::MUSIC_LYRIC_LINE) {
        ambient_lyric_pts.emplace_back(hr.cx(), hr.cy());
      }
    }
    LATTER_CHECK(ambient_lyric_pts.size() >= 2U);

    // Tapping a synced lyric line while !hud_active seeks directly WITHOUT waking the HUD
    tap_hit(eng, lyric_hit, 13000U, 20U);
    LATTER_CHECK(!rs.music.hud_active && lyr_rpc.contains("\"command\":\"seek\""));
    lyr_rpc.clear();

    // Tapping blank space while !hud_active must NOT wake the HUD
    tap_point(eng, 4, 4, 13040U, 15U);
    LATTER_CHECK(!rs.music.hud_active);

    // Vertical drag in ambient lyrics viewport scrolls lyrics cleanly
    {
      const int drag_start_y = std::max(layout().top_edge_zone_y() + 12, SCREEN_CY);
      const int pre_scroll = rs.music.lyrics.scroll_px;
      drag_points(eng, SCREEN_CX, drag_start_y, SCREEN_CX, drag_start_y - (layout().drag_start() + 24),
                  13080U, 30U, 50U);
      LATTER_CHECK(rs.music.lyrics.scroll_px > pre_scroll);
    }

    // Tap bottom-right menu circle inside its expanded touch halo with a small vertical finger wobble
    const int wobble_dy = std::min(layout().tap_max() - 1, layout().drag_start() + 2);
    {
      const int halo_x = hud_cx - (hud_vis_r + 3);
      const HitRegion *halo_hit = frame_hits().hit_test(halo_x, hud_cy, kHitTap);
      LATTER_CHECK(halo_hit != nullptr && halo_hit->widget_id == WidgetId::MUSIC_LYRICS_HUD_BTN);
      const int scroll_before_open = rs.music.lyrics.scroll_px;
      drag_points(eng, halo_x, hud_cy, halo_x, hud_cy + wobble_dy, 13180U, 15U, 30U);
      LATTER_CHECK(rs.music.hud_active && rs.music.lyrics.scroll_px == scroll_before_open);
      LATTER_CHECK(mode_bar_anim().target_active == -1);
    }

    // HUD-open mode (D-126): transport + mode bar visible; menu orb (no X) and lyric seek hits hidden
    render_active_hit_frame(fix, 13220U);
    const HitRegion *prev_r = frame_hits().find_by_id(WidgetId::MUSIC_PREV_BTN);
    const HitRegion *play_r = frame_hits().find_by_id(WidgetId::MUSIC_PLAY_PAUSE);
    const HitRegion *next_r = frame_hits().find_by_id(WidgetId::MUSIC_NEXT_BTN);
    LATTER_CHECK(prev_r != nullptr && play_r != nullptr && next_r != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_LYRICS_HUD_BTN) == nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_LYRIC_LINE) == nullptr);
    LATTER_CHECK(play_r->cx() == SCREEN_CX && prev_r->cy() == play_r->cy() && next_r->cy() == play_r->cy());
    LATTER_CHECK(prev_r->cx() < play_r->cx() && play_r->cx() < next_r->cx());

    // Tap Play/Pause with vertical finger wobble: must NOT scroll lyrics and must fire toggle_ha_music()
    const int scroll_before = rs.music.lyrics.scroll_px;
    reset_test_spies();
    drag_points(eng, play_r->cx(), play_r->cy(), play_r->cx(), play_r->cy() + wobble_dy, 13260U, 20U, 40U);
    LATTER_CHECK(rs.music.hud_active && rs.music.lyrics.scroll_px == scroll_before);
    LATTER_CHECK(spy_runtime().toggle_ha_music_calls == 1);

    // Tap Next Track and Previous Track -> emit canonical media_command RPCs
    tap_hit(eng, next_r, 13440U, 20U);
    tap_hit(eng, prev_r, 13600U, 20U);
    LATTER_CHECK(lyr_rpc.contains("\"command\":\"next\"") && lyr_rpc.contains("\"command\":\"previous\""));
    lyr_rpc.clear();

    // Tap dimmed lyric coordinates after TOUCH_GUARD_DISMISS with mid-tap step_250ms() and micro-wobble
    {
      int dismiss_x = -1;
      int dismiss_y = -1;
      for (const auto &pt : ambient_lyric_pts) {
        if (pt.second > layout().top_edge_zone_y() &&
            pt.second < layout().home_zone_y() &&
            frame_hits().hit_test(pt.first, pt.second, kHitTap) == nullptr) {
          dismiss_x = pt.first;
          dismiss_y = pt.second;
          break;
        }
      }
      LATTER_CHECK(dismiss_x >= 0 && dismiss_y >= 0);
      const int scroll_before_dismiss = rs.music.lyrics.scroll_px;
      eng.on_touch_down(dismiss_x, dismiss_y, 13900U);
      (void)step_ui_cadence_250ms(13920U, false, false, "", 10000U);
      eng.on_touch_move(dismiss_x, dismiss_y + wobble_dy, 13935U);
      eng.on_touch_up(13960U);
      LATTER_CHECK(!rs.music.hud_active && rs.music.lyrics.scroll_px == scroll_before_dismiss);
      LATTER_CHECK(!lyr_rpc.contains("\"command\":\"seek\""));
      lyr_rpc.clear();
    }

    // Reopen HUD and verify Lyrics view remains active
    render_active_hit_frame(fix, 14080U);
    tap_point(eng, hud_cx, hud_cy, 14180U, 20U);
    LATTER_CHECK(rs.music.hud_active);
    rs.music.hud_active = false;

    // D-127: Paused HUD stays up on Lyrics & Now Playing, external pause edge-wakes ambient HUD,
    // and resuming playback while awake inside Music preserves the active view before fading at 6 s.
    {
      const uint8_t saved_auto_open = prefs.music_auto_open;
      const uint8_t saved_ov_style = prefs.music_overlay_style;
      const MediaState saved_ms = ms;

      reset_ui_cadence();
      touch_gesture() = TouchGestureState{};
      clear_remote_play_override();
      prefs.music_overlay_style = 0U;  // "Art Only"
      ms.is_local = false;
      ms.is_default_speaker = true;
      rs.nav.display_power_state = 0;
      rs.nav.gui_page = PageId::MUSIC;
      rs.music.drilldown = MusicDrilldown::NONE;
      rs.music.takeover = MusicTakeover::NONE;

      auto verify_paused_retention_and_resume_fade = [&](MusicView view, uint8_t auto_open_pref, uint32_t t0) {
        prefs.music_auto_open = auto_open_pref;
        rs.music.view = view;
        if (view == MusicView::NOW_PLAYING) {
          rs.music.clear_lyrics_auto_state();
        }
        rs.music.hud_active = true;
        rs.music.hud_timer = t0;
        ms.state = "paused";
        ms.playing = false;
        (void)step_ui_cadence_250ms(t0 + 250U, false, false, "", 10000U);
        (void)step_ui_cadence_250ms(t0 + 25000U, false, false, "", 10000U);
        LATTER_CHECK(rs.music.hud_active && rs.music.view == view);

        ms.state = "playing";
        ms.playing = true;
        const uint32_t resume_t = t0 + 25200U;
        const auto ao = try_auto_open_music_on_playback_start(rs, ms, prefs, resume_t, false, 0, false, 0U);
        LATTER_CHECK(!ao.opened && rs.music.view == view && rs.music.hud_active);
        (void)step_ui_cadence_250ms(resume_t + 50U, false, false, "", 10000U);
        LATTER_CHECK(rs.music.hud_active);
        (void)step_ui_cadence_250ms(resume_t + 5800U, false, false, "", 10000U);
        LATTER_CHECK(rs.music.hud_active);
        (void)step_ui_cadence_250ms(resume_t + 6100U, false, false, "", 10000U);
        LATTER_CHECK(!rs.music.hud_active);
      };

      verify_paused_retention_and_resume_fade(MusicView::LYRICS, /*Now Playing*/ 0U, 20000U);

      // External playing -> paused while on ambient LYRICS edge-wakes HUD and keeps it up
      ms.state = "paused";
      ms.playing = false;
      const auto wake_act = step_ui_cadence_250ms(51600U, false, false, "", 10000U);
      LATTER_CHECK(rs.music.hud_active && wake_act.schedule_disp_now);
      (void)step_ui_cadence_250ms(70000U, false, false, "", 10000U);
      LATTER_CHECK(rs.music.hud_active);

      verify_paused_retention_and_resume_fade(MusicView::NOW_PLAYING, /*Lyrics*/ 1U, 70000U);

      reset_ui_cadence();
      touch_gesture() = TouchGestureState{};
      clear_remote_play_override();
      prefs.music_auto_open = saved_auto_open;
      prefs.music_overlay_style = saved_ov_style;
      ms = saved_ms;
    }

    // 6. Mode-bar horizontal swipe vs canvas swipe + MODE_BAR_RIGHT/LEFT chevrons across Music, Area & Home Hub
    {
      const KinematicMetrics km_cur = KinematicMetrics::for_ppi(LATTER_PANEL_PPI);
      const int mb_y = std::min(layout().home_zone_y() - 6, layout().app_dock_y + layout().dock_r / 2);
      const int canvas_y = std::max(layout().hdr_y + 40, layout().mode_bar_zone_top() - 40);
      const int start_x = std::min(SCREEN_W - 24, SCREEN_CX + km_cur.swipe_live_px * 2);
      const int end_x = std::max(12, start_x - km_cur.swipe_live_px * 3);
      auto swipe_canvas_left = [&](uint32_t ts) {
        drag_points(eng, start_x, canvas_y, end_x, canvas_y, ts, 15U, 20U);
      };

      // Music: canvas swipe does NOT switch peer tabs (D-112 strict gesture separation)
      rs.nav.gui_page = PageId::MUSIC;
      rs.music.view = MusicView::NOW_PLAYING;
      rs.music.drilldown = MusicDrilldown::NONE;
      rs.music.takeover = MusicTakeover::NONE;
      rs.music.hud_active = true;
      rs.music.hud_timer = 15000U;
      rs.music.mode_bar_win_start = 0;
      render_active_hit_frame(fix);

      eng.on_touch_down(start_x, canvas_y, 15000U);
      eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 2), canvas_y, 15055U);
      eng.on_touch_move(end_x, canvas_y, 15110U);
      eng.on_touch_up(15140U);
      LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING);

      // D-121: Music 4-slot mode bar [Now Playing, Library, Track, Volume Popover] & speaker switcher
      rs.music.hud_active = true;
      rs.music.hud_timer = 15250U;
      rs.music.action_feedback.clear();
      render_active_hit_frame(fix);
      tap_wid(eng, WidgetId::MUSIC_SPEAKER_PICKER_BTN, 15300U, 20U);
      LATTER_CHECK(rs.music.view == MusicView::SPEAKERS && rs.music.drilldown == MusicDrilldown::NONE);
      render_active_hit_frame(fix);
      tap_wid(eng, WidgetId::BACK_BUTTON, 15460U, 20U);
      LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING && rs.music.drilldown == MusicDrilldown::NONE);

      // Re-tapping Now Playing while HUD is open (non-Always-Visible) dismisses HUD immediately
      rs.music.hud_active = true;
      rs.music.hud_timer = 15560U;
      rs.music.action_feedback.clear();
      render_active_hit_frame(fix);
      tap_param(eng, WidgetId::MODE_BAR_SLOT, 0, 15620U, 20U);
      LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING && !rs.music.hud_active);

      // Tap Volume slot 3 -> opens MusicTakeover::VOLUME over NOW_PLAYING
      rs.music.hud_active = true;
      rs.music.hud_timer = 15700U;
      rs.music.action_feedback.clear();
      render_active_hit_frame(fix);
      const HitRegion *vol_mb = tap_param(
          eng, WidgetId::MODE_BAR_SLOT, static_cast<int16_t>(kMusicVolumeModeSlot), 15720U, 20U);
      LATTER_CHECK((vol_mb->flags & kHitLongPress) != 0U);
      LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING && rs.music.takeover == MusicTakeover::VOLUME);
      render_active_hit_frame(fix);
      for (uint16_t wid : {WidgetId::MUSIC_VOL_UP_STEP, WidgetId::MUSIC_VOL_DOWN_STEP,
                           WidgetId::MUSIC_VOL_MUTE_BTN, WidgetId::MUSIC_TAKEOVER_BACKDROP}) {
        LATTER_CHECK(frame_hits().find_by_id(wid) != nullptr);
      }

      // 1-tap live mode bar: tapping TRACK while Volume popover is open dismisses HUD AND switches to TRACK
      tap_param(eng, WidgetId::MODE_BAR_SLOT, 2, 15860U, 20U);
      LATTER_CHECK(rs.music.view == MusicView::TRACK && rs.music.takeover == MusicTakeover::NONE);

      // TRACK hub -> TRACK_INFO -> Back -> TRACK -> LYRICS -> Volume popover -> backdrop dismiss
      render_active_hit_frame(fix);
      LATTER_CHECK(frame_hits().find_by_slot_part(WidgetId::LIST_ROW, 3) != nullptr);
      tap_slot(eng, WidgetId::LIST_ROW, 2, 15950U, WidgetPart::Primary, 20U);
      LATTER_CHECK(rs.music.view == MusicView::TRACK && rs.music.drilldown == MusicDrilldown::TRACK_INFO);
      render_active_hit_frame(fix);
      tap_wid(eng, WidgetId::BACK_BUTTON, 16020U, 20U);
      LATTER_CHECK(rs.music.view == MusicView::TRACK && rs.music.drilldown == MusicDrilldown::NONE);

      render_active_hit_frame(fix);
      tap_slot(eng, WidgetId::LIST_ROW, 3, 16080U, WidgetPart::Primary, 20U);
      LATTER_CHECK(rs.music.view == MusicView::LYRICS && !rs.music.hud_active);

      rs.music.hud_active = true;
      rs.music.hud_timer = 16110U;
      render_active_hit_frame(fix);
      tap_param(eng, WidgetId::MODE_BAR_SLOT, static_cast<int16_t>(kMusicVolumeModeSlot), 16120U, 10U);
      LATTER_CHECK(rs.music.view == MusicView::LYRICS && rs.music.takeover == MusicTakeover::VOLUME);
      render_active_hit_frame(fix);
      tap_param(eng, WidgetId::MODE_BAR_SLOT, static_cast<int16_t>(kMusicVolumeModeSlot), 16145U, 10U);
      // Debounce guard holds (<110ms); verify backdrop tap cleanly dismisses back to LYRICS
      tap_wid(eng, WidgetId::MUSIC_TAKEOVER_BACKDROP, 16160U, 10U);
      LATTER_CHECK(rs.music.view == MusicView::LYRICS && rs.music.takeover == MusicTakeover::NONE);

      // Area Control (D-111): Scrollable default shows all category icons with mode-bar swipe paging
      const int vis_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
      persisted_prefs().nav_bar_overflow = 0U;
      area_ctx_state().telemetry_epoch = 1U;
      area_available_domains_csv() = "pinned,scene,light,cover,fan,switch,climate,media";
      rs.nav.gui_page = PageId::AREA;
      rs.nav.area_subpage = AreaSubpage::OVERVIEW;
      rs.area.browse_mode = "entities";
      rs.area.domain_filter = "pinned";
      area_cat_dock_page() = 0;
      render_active_hit_frame(fix);
      if (8 > vis_cap) {
        LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_RIGHT) != nullptr);
        drag_points(eng, start_x, mb_y, end_x, mb_y, 16260U, 60U, 70U);
        LATTER_CHECK(rs.area.domain_filter == "pinned" && area_cat_dock_page() > 0);
      }

      // Area Control (D-112): canvas horizontal swipe pages AREA_ENTITIES (1 -> 2), chevron pages back (2 -> 1)
      area_cat_dock_page() = 0;
      rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
      rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 2;
      render_active_hit_frame(fix);
      LATTER_CHECK(frame_hits().find_by_slot_part(WidgetId::PAGER_CHEVRON, -1, WidgetPart::Increment) != nullptr);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_UP) == nullptr);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_DOWN) == nullptr);
      drag_points(eng, start_x, canvas_y, end_x, canvas_y, 16350U, 50U, 60U);
      LATTER_CHECK(rs.area.domain_filter == "pinned" &&
                   rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) == 2);
      render_active_hit_frame(fix);
      tap_slot(eng, WidgetId::PAGER_CHEVRON, -1, 16425U, WidgetPart::Decrement, 5U);
      LATTER_CHECK(rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) == 1);
      // Vertical swipe on Area canvas does not page entities
      drag_points(eng, SCREEN_CX, canvas_y, SCREEN_CX, std::max(12, canvas_y - km_cur.swipe_live_px * 3),
                  16440U, 15U, 20U);
      LATTER_CHECK(rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) == 1);
      rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;

      // Area Control & Home Hub (More Menu mode): More slot opens TileGrid overflow sheet
      persisted_prefs().nav_bar_overflow = 1U;
      rs.area.domain_filter = "pinned";
      area_cat_dock_page() = 0;
      render_active_hit_frame(fix);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_RIGHT) == nullptr);
      const int area_max_bar = std::clamp(layout().dock_slot_count, 4, kMaxDockSlots);
      if (8 > area_max_bar) {
        tap_slot(eng, WidgetId::MODE_BAR_SLOT, static_cast<int8_t>(area_max_bar - 1), 16470U,
                 WidgetPart::Primary, 5U);
        LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::MORE_CATEGORIES);
        render_active_hit_frame(fix);
        tap_slot(eng, WidgetId::TILE_GRID_CARD, 0, 16485U, WidgetPart::Primary, 5U);
        LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::OVERVIEW && rs.area.domain_filter != "pinned");
      }

      home_hub_state().catalog_epoch = 1U;
      home_hub_state().home_categories = "alarm,intercom,thermostat,entry,vacuum";
      rs.nav.gui_page = PageId::HOME_HUB;
      home_hub_tab() = HomeHubTab::ALARM;
      home_hub_state().more_open = false;
      home_hub_mode_bar_page() = 0;
      if (5 > area_max_bar) {
        render_active_hit_frame(fix);
        LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_RIGHT) == nullptr);
        tap_slot(eng, WidgetId::MODE_BAR_SLOT, static_cast<int8_t>(area_max_bar - 1), 16500U,
                 WidgetPart::Primary, 5U);
        LATTER_CHECK(home_hub_state().more_open);
        render_active_hit_frame(fix);
        tap_slot(eng, WidgetId::TILE_GRID_CARD, 0, 16515U, WidgetPart::Primary, 5U);
        LATTER_CHECK(!home_hub_state().more_open && home_hub_tab() == HomeHubTab::ENTRY);
      }
      persisted_prefs().nav_bar_overflow = 0U;

      // Home Hub (Scrollable default): mode-bar swipe pages window without changing tab
      home_hub_tab() = HomeHubTab::ALARM;
      home_hub_state().more_open = false;
      home_hub_mode_bar_page() = 0;
      if (5 > vis_cap) {
        render_active_hit_frame(fix);
        drag_points(eng, start_x, mb_y, end_x, mb_y, 16540U, 80U, 100U);
        LATTER_CHECK(home_hub_tab() == HomeHubTab::ALARM && home_hub_mode_bar_page() > 0);
      }

      // D-112 canvas horizontal swipe separation across Home Hub, Weather, Time & Calendar
      swipe_canvas_left(16660U);
      LATTER_CHECK(home_hub_tab() == HomeHubTab::ALARM);
      {
        auto &hub = home_hub_state();
        const auto saved_thermostats = hub.thermostats;
        const int saved_tidx = hub.thermostat_idx;
        const auto saved_vacuums = hub.vacuums;
        const int saved_vidx = hub.vacuum_idx;
        hub.thermostats.resize(2U);
        hub.thermostat_idx = 0;
        home_hub_tab() = HomeHubTab::THERMOSTAT;
        swipe_canvas_left(16705U);
        LATTER_CHECK(home_hub_tab() == HomeHubTab::THERMOSTAT && hub.thermostat_idx == 1);

        hub.vacuums.resize(2U);
        hub.vacuum_idx = 0;
        home_hub_tab() = HomeHubTab::VACUUM;
        swipe_canvas_left(16730U);
        LATTER_CHECK(home_hub_tab() == HomeHubTab::VACUUM && hub.vacuum_idx == 1);
        hub.thermostats = saved_thermostats;
        hub.thermostat_idx = saved_tidx;
        hub.vacuums = saved_vacuums;
        hub.vacuum_idx = saved_vidx;
        home_hub_tab() = HomeHubTab::ALARM;
      }

      rs.nav.gui_page = PageId::WEATHER;
      rs.nav.sky_weather_subpage = 0;
      swipe_canvas_left(16755U);
      LATTER_CHECK(rs.nav.sky_weather_subpage == 0);

      rs.nav.gui_page = PageId::TIME;
      rs.nav.time_subpage = TimeSubpage::CLOCK;
      swipe_canvas_left(16772U);
      LATTER_CHECK(rs.nav.time_subpage == TimeSubpage::CLOCK);

      rs.nav.gui_page = PageId::CALENDAR;
      rs.cal.drilldown = CalDrilldown::NONE;
      rs.cal.delete_confirm_open = false;
      struct CalSwipeCase {
        int subpage;
        int expected_ymd;
        uint32_t ts;
      };
      static constexpr CalSwipeCase kCalSwipes[] = {
          {CalendarSubpage::OVERVIEW, 20261121, 16786U},
          {CalendarSubpage::DAY, 20261122, 16796U},
          {CalendarSubpage::WEEK, 20261128, 16804U},
          {CalendarSubpage::MONTH, 20261221, 16812U},
      };
      for (const auto &cs : kCalSwipes) {
        rs.cal.subpage = cs.subpage;
        rs.cal.selected_ymd = 20261121;
        drag_points(eng, start_x, canvas_y, end_x, canvas_y, cs.ts, 4U, 6U);
        LATTER_CHECK(rs.cal.subpage == cs.subpage && rs.cal.selected_ymd == cs.expected_ymd);
      }

      // Settings -> Interface 5th row cycles Menu Bar overflow style (Scrollable <-> More Menu)
      rs.nav.gui_page = PageId::SYSTEM;
      rs.nav.system_menu_mode = SystemMenuMode::INTERFACE;
      rs.nav.interface_menu_page = (std::clamp(layout().list_rows, 4, kMaxListSlots) < 5) ? 2 : 1;
      render_active_hit_frame(fix);
      const HitRegion *ov_row = tap_param(
          eng, WidgetId::LIST_ROW, static_cast<int16_t>(SysInterfaceRowId::NAV_BAR_OVERFLOW), 16820U, 20U);
      LATTER_CHECK(persisted_prefs().nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
      tap_hit(eng, ov_row, 17020U, 20U);
      LATTER_CHECK(persisted_prefs().nav_bar_overflow_enum() == NavBarOverflowMode::Scrollable);
    }

    // 7. Peer-tab browse debouncing & D-121 Music Volume HUD Popover
    {
      struct DebounceSink {
        uint32_t armed_id{0};
        uint32_t armed_delay{0};
        uint32_t cancels{0};
        std::function<void()> pending{};
      } d_sink{};
      core_timeout_bridge().bind(
          &d_sink,
          +[](void *ctx, uint32_t id, uint32_t delay_ms, std::function<void()> &&fn) {
            auto *s = static_cast<DebounceSink *>(ctx);
            if (id == kTimeoutMusicPeerBrowseId) {
              s->armed_id = id;
              s->armed_delay = delay_ms;
              s->pending = std::move(fn);
            }
          },
          +[](void *ctx, uint32_t id) {
            auto *s = static_cast<DebounceSink *>(ctx);
            if (id == kTimeoutMusicPeerBrowseId) {
              s->cancels++;
              s->pending = nullptr;
            }
          });

      ScopedRpcOutbox deb_rpc{};
      rs.nav.gui_page = PageId::MUSIC;
      rs.music.drilldown = MusicDrilldown::NONE;
      rs.music.takeover = MusicTakeover::NONE;
      rs.music.lyrics = MusicLyricsState{};
      media_state().title = "Waiting Room";
      media_state().artist = "Fugazi";
      media_state().album = "13 Songs";
      media_state().active_speaker = "media_player.pocket_assistant_music";

      uint32_t tab_ts = 16500U;
      for (MusicView mv : {MusicView::NOW_PLAYING, MusicView::LIBRARY, MusicView::TRACK,
                           MusicView::SPEAKERS, MusicView::NOW_PLAYING}) {
        activate_music_peer_tab(mv, tab_ts);
        tab_ts += 50U;
      }
      LATTER_CHECK(deb_rpc.empty() && !d_sink.pending);

      activate_music_peer_tab(MusicView::SPEAKERS, 16900U);
      LATTER_CHECK(d_sink.armed_id == kTimeoutMusicPeerBrowseId && d_sink.armed_delay == 380U && d_sink.pending);
      auto cb = std::move(d_sink.pending);
      cb();
      LATTER_CHECK(deb_rpc.size() == 1U && deb_rpc.contains("|{\"s\":") &&
                   deb_rpc.contains("\"mode\":\"speakers\""));

      // D-121 Music Volume HUD Popover: 480 ms long-press quick mute, 0/320/140 ms repeat, 5000 ms auto-dismiss
      core_timeout_bridge().reset();
      rs.nav.gui_page = PageId::MUSIC;
      rs.music.view = MusicView::NOW_PLAYING;
      rs.music.drilldown = MusicDrilldown::NONE;
      rs.music.takeover = MusicTakeover::NONE;
      rs.music.hud_active = true;
      rs.music.hud_timer = 25000U;
      media_state().is_local = true;
      media_state().muted = false;
      media_state().media_caps = kMediaCapDefault;
      render_active_hit_frame(fix);

      const HitRegion *spk_lp = frame_hits().find_by_id_param(
          WidgetId::MODE_BAR_SLOT, static_cast<int16_t>(kMusicVolumeModeSlot));
      LATTER_CHECK(spk_lp != nullptr && (spk_lp->flags & kHitLongPress) != 0U);
      eng.on_touch_down(spk_lp->cx(), spk_lp->cy(), 25100U);
      eng.tick(25100U + kinematics::kLongPressHoldMs);
      eng.on_touch_up(25100U + kinematics::kLongPressHoldMs + 20U);
      LATTER_CHECK(media_state().muted && rs.music.takeover == MusicTakeover::NONE);
      LATTER_CHECK(rs.music.action_feedback == "Muted");

      tap_hit(eng, spk_lp, 26000U, 20U);
      LATTER_CHECK(rs.music.takeover == MusicTakeover::VOLUME);
      render_active_hit_frame(fix);
      const HitRegion *pop_vol_up = frame_hits().find_by_id(WidgetId::MUSIC_VOL_UP_STEP);
      const HitRegion *pop_vol_dn = frame_hits().find_by_id(WidgetId::MUSIC_VOL_DOWN_STEP);
      const HitRegion *vol_mt = frame_hits().find_by_id(WidgetId::MUSIC_VOL_MUTE_BTN);
      LATTER_CHECK(pop_vol_up != nullptr && pop_vol_dn != nullptr && vol_mt != nullptr);

      reset_test_spies();
      eng.on_touch_down(pop_vol_up->cx(), pop_vol_up->cy(), 26200U);
      LATTER_CHECK(spy_runtime().step_music_local_volume_pct_calls == 1 && !media_state().muted);
      eng.tick(26200U + 320U);
      LATTER_CHECK(spy_runtime().step_music_local_volume_pct_calls == 2);
      eng.tick(26200U + 320U + 140U);
      LATTER_CHECK(spy_runtime().step_music_local_volume_pct_calls == 3);
      eng.on_touch_up(26200U + 500U);

      tap_hit(eng, vol_mt, 27000U, 20U);
      LATTER_CHECK(media_state().muted && rs.music.takeover == MusicTakeover::VOLUME);

      rs.music.takeover = MusicTakeover::NONE;
      render_active_hit_frame(fix);
      tap_param(eng, WidgetId::MODE_BAR_SLOT, static_cast<int16_t>(kMusicVolumeModeSlot), 27600U, 20U);
      LATTER_CHECK(rs.music.takeover == MusicTakeover::VOLUME);
      eng.tick(27620U + 4999U);
      LATTER_CHECK(rs.music.takeover == MusicTakeover::VOLUME);
      eng.tick(27620U + 5000U);
      LATTER_CHECK(rs.music.takeover == MusicTakeover::NONE);

      core_timeout_bridge().reset();
    }
  }
}

void test_rotary_navigation_and_glass_style_display_setting() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  reset_all_proto_rev_guards();
  reset_test_spies();
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};
  prefs.home_screen_enabled = true;
  prefs.glass_style = static_cast<uint8_t>(GlassStyle::Auto);

  auto &eng = touch_engine();
  auto &fix = shared_ui_fixture();
  fix.ctx.now_ms = 5000U;
  fix.ctx.now.day_of_month = 22;
  fix.ctx.now.minute = 30;

  // 1. Home Dock multi-page MODE_BAR_RIGHT / MODE_BAR_LEFT & VA cancel pill
  shortcuts_state().dock_configured = true;
  shortcuts_state().dock_items.clear();
  static constexpr RouteId kTestDockRoutes[8] = {
      RouteId::MUSIC_LIBRARY, RouteId::CALENDAR_OVERVIEW, RouteId::TIME_ALARMS,
      RouteId::TIME_STOPWATCH, RouteId::TOOLS_CALCULATOR, RouteId::TOOLS_DICE,
      RouteId::SETTINGS_POWER, RouteId::SETTINGS_DISPLAY,
  };
  for (int i = 0; i < 8; ++i) {
    ShortcutItem it{};
    it.kind = ShortcutKind::ROUTE;
    it.route_id = kTestDockRoutes[i];
    it.label = "App " + std::to_string(i);
    shortcuts_state().dock_items.push_back(it);
  }
  home_dock_page() = 0;
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  render_active_hit_frame(fix);
  const HitRegion *dock_right = tap_wid(eng, WidgetId::MODE_BAR_RIGHT, 5100U, 60U);
  LATTER_CHECK((dock_right->flags & kHitTap) != 0U && home_dock_page() == 1);

  render_active_hit_frame(fix);
  const HitRegion *dock_left = tap_wid(eng, WidgetId::MODE_BAR_LEFT, 5600U, 60U);
  LATTER_CHECK((dock_left->flags & kHitTap) != 0U && home_dock_page() == 0);

  frame_hits().clear();
  frame_base_begin();
  SystemTakeoverState va_st{};
  va_st.va_active = true;
  va_st.now_ms = 5700U;
  render_voice_assistant_overlay(fix.surf, va_st);
  const HitRegion *va_cancel = frame_hits().find_by_id(WidgetId::VA_CANCEL_BTN);
  LATTER_CHECK(va_cancel != nullptr && (va_cancel->flags & kHitTap) != 0U);

  // 2. Settings -> Display: BACK_BUTTON & CHEVRON_DOWN tappable, pagination, and "Glass Style" cycling
  ScopedRpcOutbox pref_rpc{};
  link_state().ha_connected = true;

  rs.nav.gui_page = PageId::SYSTEM;
  rs.nav.system_menu_mode = SystemMenuMode::DISPLAY;
  const int disp_per_pg = std::clamp(layout().list_rows, 4, kMaxListSlots);
  rs.nav.display_menu_page = 1 + (3 / disp_per_pg);
  rs.nav.menu_scroll_active = false;
  render_active_hit_frame(fix);

  const HitRegion *back_btn = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
  const HitRegion *glass_row = frame_hits().find_by_slot_part(WidgetId::LIST_ROW, static_cast<int8_t>(3 % disp_per_pg));
  LATTER_CHECK(back_btn != nullptr && (back_btn->flags & kHitTap) != 0U);
  LATTER_CHECK(glass_row != nullptr && (glass_row->flags & kHitTap) != 0U && glass_row->param == 3);

  struct GlassCycleStep {
    uint32_t ts;
    GlassStyle style;
    const char *label;
    const char *json_needle;
  };
  static constexpr GlassCycleStep kGlassCycle[] = {
      {6200U, GlassStyle::Clear, "Clear", R"("glass_style":"clear")"},
      {6800U, GlassStyle::Dark, "Dark", R"("glass_style":"dark")"},
      {7400U, GlassStyle::Auto, "Auto", R"("glass_style":"auto")"},
  };
  for (const auto &st : kGlassCycle) {
    tap_hit(eng, glass_row, st.ts, 50U);
    LATTER_CHECK(prefs.glass_style_enum() == st.style);
    LATTER_CHECK(std::string_view(pref_option_label_cstr(PrefKey::GLASS_STYLE, pref_glass_style_cstr(prefs))) ==
                 st.label);
    LATTER_CHECK(build_hello_dirty_prefs(prefs).find(st.json_needle) != std::string::npos);
  }

  // Chevron pagination reaches every viewport-solved Display page cleanly (7 rows total when Saver Mode != Never)
  rs.nav.display_menu_page = 1;
  rs.nav.menu_scroll_active = false;
  render_active_hit_frame(fix);
  SysDisplayRowId disp_rows_chk[7]{};
  const int disp_row_cnt = collect_system_display_rows(prefs, disp_rows_chk);
  const int disp_total_pages = std::max(1, (disp_row_cnt + disp_per_pg - 1) / disp_per_pg);
  const HitRegion *chev_dn = frame_hits().find_by_id(WidgetId::CHEVRON_DOWN);
  if (disp_total_pages >= 2) {
    LATTER_CHECK(chev_dn != nullptr && (chev_dn->flags & kHitTap) != 0U);
    tap_hit(eng, chev_dn, 8000U, 50U);
    LATTER_CHECK(rs.nav.menu_scroll_active && rs.nav.menu_scroll_target_page == 2);
    rs.nav.menu_scroll_active = false;
    rs.nav.display_menu_page = 2;

    render_active_hit_frame(fix);
    const HitRegion *chev_up2 = frame_hits().find_by_id(WidgetId::CHEVRON_UP);
    LATTER_CHECK(chev_up2 != nullptr && (chev_up2->flags & kHitTap) != 0U);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_DOWN) == nullptr);
  } else {
    LATTER_CHECK(chev_dn == nullptr);
  }

  reset_test_spies();
}

void test_area_media_player_switches_active_speaker() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  reset_all_proto_rev_guards();
  auto &rs = runtime_state();
  auto &ms = media_state();
  ms = MediaState{};
  ms.local_speaker = "media_player.pocket_assistant_music";
  ms.active_speaker = "media_player.pocket_assistant_music";
  ms.speaker_name = "Pocket Assistant";
  ms.is_local = true;
  ms.state = "playing";
  ms.playback_state = MediaPlaybackState::Playing;
  ms.playing = true;
  ms.title = "Old Local Track";
  ms.artist = "Old Artist";
  ms.art_url = "http://ha/old_art.jpg";
  rs.music.loaded_art_url = ms.art_url;

  reset_test_spies();
  ScopedRpcOutbox rpc{};
  link_state().ha_connected = true;

  auto &eng = touch_engine();
  eng.runtime().local_mp_playing = false;
  spy_runtime().on_speaker_activate_target = [](bool transfer) {
    (void)latter_core::speaker_activate_selected(transfer, false, false, 1500U);
  };

  rs.nav.gui_page = PageId::AREA;
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  rs.area.browse_mode = "entities";
  area_ctx_state().area_id = "living_room";
  area_ctx_state().area_name = "Living Room";
  rs.area.domain_filter = "media";
  area_ctx_state().available_domains = "light,media";
  auto &sl0 = rs.area_entity_slots()[0];
  sl0.id = "media_player.living_room_tv";
  sl0.name = "Speaker: Living Room TV";
  sl0.type = "media_player";
  sl0.active = false;
  sl0.level = -1;

  auto &fix = shared_ui_fixture();

  // 1. Tap media_player card body -> switches to Music AND activates Living Room TV speaker
  render_active_hit_frame(fix, 1000U);
  tap_slot(eng, WidgetId::CONTROL_TILE, 0, 1500U, WidgetPart::Primary, 40U);

  LATTER_CHECK(rs.nav.gui_page == PageId::MUSIC && rs.music.view == MusicView::NOW_PLAYING);
  LATTER_CHECK(ms.active_speaker == "media_player.living_room_tv");
  LATTER_CHECK(ms.speaker_name == "Living Room TV");
  LATTER_CHECK(ms.last_speaker == "media_player.pocket_assistant_music");
  LATTER_CHECK(!ms.is_local && ms.title.empty() && ms.state == "idle");
  LATTER_CHECK(rs.music.action_feedback == "Controlling: Living Room TV");
  LATTER_CHECK(spy_runtime().speaker_activate_target_calls == 1 && !spy_runtime().last_speaker_transfer);
  LATTER_CHECK(rpc.contains("\"s\":\"set_active_speaker\"") &&
               rpc.contains("\"entity_id\":\"media_player.living_room_tv\"") &&
               rpc.contains("\"transfer_queue\":false"));

  // 2. Tapping the already-active media_player opens Music without re-issuing speaker_activate_target
  spy_runtime().speaker_activate_target_calls = 0;
  rpc.clear();
  ms.title = "TV Movie Audio";
  ms.state = "playing";
  rs.nav.gui_page = PageId::AREA;
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  render_active_hit_frame(fix);
  tap_slot(eng, WidgetId::CONTROL_TILE, 0, 2200U, WidgetPart::Primary, 40U);
  LATTER_CHECK(rs.nav.gui_page == PageId::MUSIC);
  LATTER_CHECK(spy_runtime().speaker_activate_target_calls == 0 && rpc.empty());
  LATTER_CHECK(ms.title == "TV Movie Audio");

  // 3. Tapping the left icon (Medallion) on a media_player emits area_action "toggle" (play/pause)
  rpc.clear();
  rs.nav.gui_page = PageId::AREA;
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  render_active_hit_frame(fix);
  tap_slot(eng, WidgetId::CONTROL_TILE, 0, 3000U, WidgetPart::Medallion, 40U);
  LATTER_CHECK(rpc.contains("\"s\":\"area_action\"") &&
               rpc.contains("\"entity_id\":\"media_player.living_room_tv\"") &&
               rpc.contains("\"action\":\"toggle\""));

  // 4. Control-only switch does not request local DAC mute while local playback is active; transfer does
  ms.active_speaker = ms.local_speaker;
  ms.is_local = true;
  rs.music.target_speaker_id = "media_player.living_room_tv";
  rs.music.target_speaker_name = "Living Room TV";
  LATTER_CHECK(!speaker_activate_selected(/*transfer_queue=*/false, /*local_mp_playing=*/true, false, 4000U));
  ms.active_speaker = ms.local_speaker;
  ms.is_local = true;
  rs.music.target_speaker_id = "media_player.living_room_tv";
  LATTER_CHECK(speaker_activate_selected(/*transfer_queue=*/true, /*local_mp_playing=*/true, false, 4100U));

  reset_test_spies();
}

void test_home_screen_customizability_and_settings() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  auto &ws = weather_state();
  auto &eng = touch_engine();

  prefs = PersistedDevicePrefs{};
  ws.condition = "sunny";
  ws.temperature = 72.0f;
  ws.sun_state = "above_horizon";
  ws.temp_unit = "F";

  rs.nav.display_power_state = 0;
  eng.runtime().panel_is_on = true;
  eng.runtime().time_valid = true;
  eng.runtime().time_year = 2026;
  eng.runtime().time_month = 11;
  eng.runtime().time_day = 24;
  eng.runtime().time_hour = 10;
  eng.runtime().time_minute = 30;
  eng.runtime().time_day_of_week = 3;

  auto &fix = shared_ui_fixture();
  auto render_home = [&](uint32_t now_ms, const char *sim_opt = "live") {
    rs.nav.gui_page = PageId::HOME;
    rs.nav.home_subpage = HomeSubpage::MAIN;
    fix.ctx.home_weather_bg = prefs.weather_background;
    fix.ctx.home_wake_greeting = false;
    fix.ctx.home_sun_arc = prefs.home_sun;
    fix.ctx.home_moon_phase = prefs.home_moon;
    fix.ctx.weather_sim_opt = sim_opt;
    fix.ctx.now.year = 2026;
    fix.ctx.now.month = 11;
    fix.ctx.now.day_of_month = 24;
    fix.ctx.now.hour = 10;
    fix.ctx.now.minute = 30;
    fix.ctx.now.day_of_week = 3;
    fix.ctx.now.timestamp = 1795551300LL;
    render_active_hit_frame(fix, now_ms);
  };
  auto check_home_heroes_present = [&](bool present) {
    for (uint16_t wid : {WidgetId::HOME_DATE_HERO, WidgetId::HOME_TIME_READOUT, WidgetId::HOME_WEATHER_HERO}) {
      LATTER_CHECK((frame_hits().find_by_id(wid) != nullptr) == present);
    }
  };

  // 1-3. Default Home registers heroes; hiding or setting tap action "None" omits them cleanly
  render_home(1000U);
  check_home_heroes_present(true);

  prefs.home_show_date = false;
  prefs.home_show_time = false;
  prefs.home_show_weather = false;
  render_home(1100U);
  check_home_heroes_present(false);

  prefs.home_show_date = true;
  prefs.home_show_time = true;
  prefs.home_show_weather = true;
  prefs.home_date_tap_action = 2U;
  prefs.home_clock_tap_action = 2U;
  prefs.home_weather_tap_action = 2U;
  render_home(1200U);
  check_home_heroes_present(false);

  // 4. Weather tap "5-Day Forecast" (1) -> Forecast subpage (1); "Current Weather" (0) -> Current (0)
  for (int act : {1, 0}) {
    prefs.home_weather_tap_action = static_cast<uint8_t>(act);
    render_home(act == 1 ? 1300U : 2000U);
    tap_wid(eng, WidgetId::HOME_WEATHER_HERO, act == 1 ? 1400U : 2100U, 40U);
    LATTER_CHECK(rs.nav.gui_page == PageId::WEATHER && rs.nav.sky_weather_subpage == act);
  }

  // 4b. HOME_QUICK_BTN routes strictly from rendered celestial orb (Day=Sun subpage 2, Night=Moon subpage 3)
  ws.moon_phase = "full_moon";
  prefs.weather_background = true;
  prefs.home_sun = true;
  prefs.home_moon = true;
  struct OrbSimCase {
    const char *real_sun;
    const char *sim_opt;
    int16_t expected_param;
    int expected_subpage;
    uint32_t ts;
  };
  static constexpr OrbSimCase kOrbCases[] = {
      {"below_horizon", "windy_day", 0, 2, 2300U},
      {"above_horizon", "windy_night", 1, 3, 2600U},
  };
  for (const auto &oc : kOrbCases) {
    ws.sun_state = oc.real_sun;
    render_home(oc.ts, oc.sim_opt);
    const HitRegion *orb_hit = tap_wid(eng, WidgetId::HOME_QUICK_BTN, oc.ts + 100U, 40U);
    LATTER_CHECK(orb_hit->param == oc.expected_param);
    LATTER_CHECK(rs.nav.gui_page == PageId::WEATHER && rs.nav.sky_weather_subpage == oc.expected_subpage);
  }

  // Right-edge tap on Moon orb still routes to Weather -> Moon, never leaking into HOME_TIME_READOUT
  render_home(3100U, "windy_night");
  const HitRegion *orb_hit = frame_hits().find_by_id(WidgetId::HOME_QUICK_BTN);
  LATTER_CHECK(orb_hit != nullptr && orb_hit->param == 1);
  tap_point(eng, orb_hit->cx() + layout().celestial_r - 3, orb_hit->cy(), 3200U, 40U);
  LATTER_CHECK(rs.nav.gui_page == PageId::WEATHER && rs.nav.sky_weather_subpage == 3);

  // Pouring / Heavy Rain (Day & Night) hide celestial orb and omit HOME_QUICK_BTN
  for (const char *pour_opt : {"pouring_day", "pouring_night"}) {
    render_home(3400U, pour_opt);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_QUICK_BTN) == nullptr);
  }

  // 5. Restored default prefs keep all three Home heroes active (D-096)
  prefs = PersistedDevicePrefs{};
  render_home(3600U);
  check_home_heroes_present(true);
}

void test_phase1_touch_unification_and_bugfixes() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  reset_all_proto_rev_guards();
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};
  auto &eng = touch_engine();

  reset_test_spies();
  eng.runtime().panel_is_on = true;
  eng.runtime().usb_connected = false;

  // 1. Visible Screensaver (== 1) ALWAYS wakes on single tap; Screen Off (== 2) stays gated
  prefs.tap_to_wake = 3U;  // Disabled
  rs.nav.display_power_state = 1;
  tap_point(eng, SCREEN_CX, SCREEN_H / 2, 1000U, 40U);
  LATTER_CHECK(spy_runtime().wake_to_active_calls == 1);

  spy_runtime().wake_to_active_calls = 0;
  rs.nav.display_power_state = 2;
  tap_point(eng, SCREEN_CX, SCREEN_H / 2, 1500U, 40U);
  LATTER_CHECK(spy_runtime().wake_to_active_calls == 0);

  // 2. Calculator Pass-2 halo hit dispatches cleanly
  reset_calculator_state();
  rs.nav.display_power_state = 0;
  rs.nav.gui_page = PageId::TOOLS;
  rs.nav.tools_subpage = ToolsSubpage::CALCULATOR;
  auto &fix = shared_ui_fixture();
  render_active_hit_frame(fix, 2000U);
  const HitRegion *calc_k7 = frame_hits().find_by_slot_part(WidgetId::CALC_KEY, 4);  // '7'
  LATTER_CHECK(calc_k7 != nullptr);
  const int halo_x = (calc_k7->hit_pad >= 2 && calc_k7->x0 >= 2) ? (static_cast<int>(calc_k7->x0) - 2) : calc_k7->cx();
  tap_point(eng, halo_x, calc_k7->cy(), 2100U, 40U);
  LATTER_CHECK(std::string_view(calculator_display_text()) == "7");

  // 3. Home Activity Overlay two-zone hit regions (body opens app; right pill fires action)
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::ACTIVITY_OVERLAY;
  home_activity_overlay_page() = 0;
  media_state().playing = true;
  media_state().state = "playing";
  media_state().title = "Blue in Green";
  media_state().artist = "Miles Davis";
  media_state().active_speaker = "media_player.living_room";
  media_state().is_local = false;
  fix.ctx.local_media_playing = true;
  render_active_hit_frame(fix);
  const HitRegion *act_body = frame_hits().find_by_slot_part(WidgetId::LIST_ROW, 0, WidgetPart::Primary);
  const HitRegion *act_btn = frame_hits().find_by_slot_part(WidgetId::LIST_ROW, 0, WidgetPart::Action0);
  LATTER_CHECK(act_body != nullptr && act_btn != nullptr && act_body->x1 <= act_btn->x0);
  tap_hit(eng, act_body, 2600U, 40U);
  LATTER_CHECK(rs.nav.gui_page == PageId::MUSIC);

  // 4. Blocks kinematic swipes & release-flick fallback through eval_kinematic_*_swipe
  rs.nav.gui_page = PageId::GAMES;
  rs.nav.active_game = GameId::BLOCKS;
  frame_hits().clear();
  game_input().clear();
  const int sw_px = layout().swipe_min() + 14;
  GameInputEvent gev{};
  drag_points(eng, SCREEN_CX, SCREEN_H / 2, SCREEN_CX + sw_px, SCREEN_H / 2, 3000U, 40U, 80U);
  LATTER_CHECK(game_input().pop(gev) && gev.cmd == GameInputCmd::RIGHT);

  drag_points(eng, SCREEN_CX, SCREEN_H / 2, SCREEN_CX, SCREEN_H / 2 + sw_px, 3300U, 40U, 80U);
  LATTER_CHECK(game_input().pop(gev) && gev.cmd == GameInputCmd::HARD_DROP);

  game_input().clear();
  const int flick_px = std::max(layout().flick_min(), layout().swipe_min() - 2);
  eng.on_touch_down(SCREEN_CX, SCREEN_H / 2, 3900U);
  touch_gesture().record_move(SCREEN_CX - flick_px, SCREEN_H / 2, 3915U, LATTER_PANEL_PPI);
  eng.on_touch_up(3920U);
  LATTER_CHECK(game_input().pop(gev) && gev.cmd == GameInputCmd::LEFT);

  // 5. System Display rows (7 when screensaver enabled, 5 when Never) & vertical swipe paging
  {
    SysDisplayRowId rows_on[7]{};
    persisted_prefs().screensaver_mode = static_cast<uint8_t>(ScreensaverMode::Always);
    LATTER_CHECK(collect_system_display_rows(persisted_prefs(), rows_on) == 7 &&
                 rows_on[4] == SysDisplayRowId::SAVER_MODE &&
                 rows_on[5] == SysDisplayRowId::SAVER_TIMEOUT &&
                 rows_on[6] == SysDisplayRowId::SAVER_STYLE);
    SysDisplayRowId rows_off[7]{};
    persisted_prefs().screensaver_mode = static_cast<uint8_t>(ScreensaverMode::Never);
    LATTER_CHECK(collect_system_display_rows(persisted_prefs(), rows_off) == 5);
  }
  rs.nav.gui_page = PageId::SYSTEM;
  rs.nav.system_menu_mode = SystemMenuMode::DISPLAY;
  rs.nav.display_menu_page = 1;
  rs.nav.menu_scroll_active = false;
  persisted_prefs().screensaver_mode = static_cast<uint8_t>(ScreensaverMode::DockedOnly);
  frame_hits().clear();
  drag_points(eng, SCREEN_CX, SCREEN_H / 2, SCREEN_CX, SCREEN_H / 2 - sw_px, 4200U, 40U, 80U);
  if (std::clamp(layout().list_rows, 4, kMaxListSlots) >= 7) {
    LATTER_CHECK(!rs.nav.menu_scroll_active);
  } else {
    LATTER_CHECK(rs.nav.menu_scroll_active && rs.nav.menu_scroll_target_page == 2);
  }
  rs.nav.menu_scroll_active = false;
}

void test_area_light_inspector_color_sync_and_wheel_dispatch() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  reset_all_proto_rev_guards();
  latter_rpc::clear_pin_session_key();
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};
  auto &eng = touch_engine();
  eng.runtime().panel_is_on = true;
  eng.runtime().usb_connected = true;

  ScopedRpcOutbox rpc{};
  latter_rpc::rpc_state().boot_id = 0xCAFEBABEU;

  rs.nav.display_power_state = 0;
  rs.nav.gui_page = PageId::AREA;
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  area_ctx_state().area_id = "office";
  area_ctx_state().area_name = "Office";
  rs.area.domain_filter = "light";

  const std::string slots_blob =
      R"([{"n":"Office Lamp","id":"light.office_lamp","t":"light","a":1,"lv":65,"col":"#00AAFF","k":2700,"caps":15,"mk":2200,"xk":5000},)"
      R"({"n":"Accent Light","id":"light.accent_light","t":"light","a":0,"lv":0,"caps":1}])";
  LATTER_CHECK(apply_slots_action(1, 1, "", "entities", 1, 1, slots_blob, 1000U, true, rs, nullptr));

  auto &fix = shared_ui_fixture();

  // 1. Tapping 2-Zone True-Color Light Tile body hydrates Light Inspector with caps/kelvin/color
  render_active_hit_frame(fix, 1100U);
  tap_slot(eng, WidgetId::CONTROL_TILE, 0, 1200U, WidgetPart::Primary, 40U);
  LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL && rs.area.light_insp_mode == 0);
  LATTER_CHECK(rs.area.light_insp_entity_id == "light.office_lamp");
  LATTER_CHECK(rs.area.light_insp_caps == 15U &&
               rs.area.light_insp_min_kelvin == 2200U &&
               rs.area.light_insp_max_kelvin == 5000U);
  LATTER_CHECK(std::fabs(rs.area.light_insp_hue_deg - 200.0f) < 0.5f &&
               std::fabs(rs.area.light_insp_sat - 1.0f) < 0.01f);
  LATTER_CHECK(rs.area.color_hex_param == "#00AAFF" &&
               rs.area.light_insp_kelvin == 2700 &&
               rs.area.light_insp_bri_pct == 65);

  // 2. Picking on the color wheel ring dispatches set_color; LIGHT_POWER_BTN meets >= 7.0 mm hit floor
  render_active_hit_frame(fix, 1300U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::COLOR_WHEEL_RING) != nullptr);
  const HitRegion *pwr_hit = frame_hits().find_by_id(WidgetId::LIGHT_POWER_BTN);
  LATTER_CHECK(pwr_hit != nullptr);
  LATTER_CHECK(pwr_hit->width() + 2 * static_cast<int>(pwr_hit->hit_pad) >= layout().min_hit_px());
  LATTER_CHECK(pwr_hit->height() + 2 * static_cast<int>(pwr_hit->hit_pad) >= layout().min_hit_px());
  const auto wg = area_light_insp_wheel_geom(rs.area.light_insp_caps);
  int first_dy = -1;
  int last_dy = -1;
  for (int dy = 10; dy <= SCREEN_H / 2; ++dy) {
    float h_p = 0.0f, s_p = 0.0f;
    if (ui::hsv_wheel_pick(wg.cx, wg.cy + dy, wg, h_p, s_p)) {
      if (first_dy < 0) first_dy = dy;
      last_dy = dy;
    }
  }
  const int pick_y = (first_dy >= 0) ? (wg.cy + (first_dy + last_dy) / 2) : -1;
  LATTER_CHECK(pick_y >= 0);
  rpc.clear();
  tap_point(eng, wg.cx, pick_y, 1400U, 50U);
  LATTER_CHECK(rpc.size() == 1U &&
               rpc.contains("\"s\":\"area_action\"") &&
               rpc.contains("\"entity_id\":\"light.office_lamp\"") &&
               rpc.contains("\"action\":\"set_color\"") &&
               rpc.contains("\"level\":-1") &&
               rpc.contains("\"code\":\"" + rs.area.color_hex_param + "\""));
  LATTER_CHECK(rs.area.color_hex_param != "#00AAFF" && rs.area_entity_slots()[0].has_color);
  LATTER_CHECK(format_hex_rgb_u24(rs.area_entity_slots()[0].color_rgb) == rs.area.color_hex_param);

  // 2b. Dim-to-off: dragging persistent Brightness slider to 0% sends turn_off cleanly
  const HitRegion *bri_hit = frame_hits().find_by_id(WidgetId::LIGHT_BRI_SLIDER);
  LATTER_CHECK(bri_hit != nullptr);
  rpc.clear();
  tap_point(eng, bri_hit->x0 + 2, bri_hit->cy(), 1600U, 40U);
  LATTER_CHECK(rs.area.light_insp_bri_pct == 0 && !rs.area.light_insp_active);
  LATTER_CHECK(rpc.size() == 1U && rpc.contains("\"action\":\"turn_off\""));

  // 2c. D-113: Bottom [ Color | White ] segmented toggle switches Color <-> White cleanly
  render_active_hit_frame(fix, 1660U);
  if (layout().size_class != SizeClass::Expanded) {
    const HitRegion *seg_btn = frame_hits().find_by_id(WidgetId::LIGHT_COLOR_BTN);
    const HitRegion *bri_btn = frame_hits().find_by_id(WidgetId::LIGHT_BRI_SLIDER);
    LATTER_CHECK(seg_btn != nullptr && bri_btn != nullptr && seg_btn->cy() > bri_btn->cy());
    tap_hit(eng, seg_btn, 1670U, 15U);
    LATTER_CHECK(rs.area.light_insp_mode == 1);
  }

  // 3. Back -> open off light resets inspector instead of leaking first bulb's color/kelvin/brightness
  render_active_hit_frame(fix, 1700U);
  tap_wid(eng, WidgetId::BACK_BUTTON, 1800U, 40U);
  LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::OVERVIEW);

  render_active_hit_frame(fix, 1900U);
  tap_slot(eng, WidgetId::CONTROL_TILE, 1, 2000U, WidgetPart::Primary, 40U);
  LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL);
  LATTER_CHECK(rs.area.light_insp_entity_id == "light.accent_light" && !rs.area.light_insp_active);
  LATTER_CHECK(rs.area.light_insp_caps == 1U && rs.area.color_hex_param == "#FFAA55");
  LATTER_CHECK(rs.area.light_insp_kelvin == 3500 && rs.area.light_insp_bri_pct == 0);

  // 3b. D-116: Garage 3-light fixture: full-tile center of idx=2 opens LIGHT_DETAIL; medallion toggles in place
  if (DeviceRuntimeState::kCardSlotsPerPage >= 3U) {
    rs.nav.area_subpage = AreaSubpage::OVERVIEW;
    rs.area.domain_filter = "light";
    const std::string garage_blob =
        R"([{"n":"Garage Ceiling Light","id":"light.garage_ceiling","t":"light","a":1,"lv":20,"col":"FFA758","k":2702,"caps":7,"mk":2000,"xk":9009},)"
        R"({"n":"Garage Spotlight 1","id":"light.garage_spotlight_1","t":"light","a":1,"lv":100,"col":"FF0060","k":0,"caps":15,"mk":2000,"xk":9009},)"
        R"({"n":"Garage Spotlight 2","id":"light.garage_spotlight_2","t":"light","a":1,"lv":100,"col":"3A00FF","k":0,"caps":15,"mk":2000,"xk":9009}])";
    LATTER_CHECK(apply_slots_action(2, 2, "", "entities", 1, 1, garage_blob, 2050U, true, rs, nullptr));
    render_active_hit_frame(fix, 2060U);
    const HitRegion *sp2_tog = frame_hits().find_by_slot_part(WidgetId::CONTROL_TILE, 2, WidgetPart::Medallion);
    const HitRegion *sp2_body = frame_hits().find_by_slot_part(WidgetId::CONTROL_TILE, 2, WidgetPart::Primary);
    LATTER_CHECK(sp2_tog != nullptr && sp2_body != nullptr);
    const int sp2_cx = (std::min(sp2_tog->x0, sp2_body->x0) + std::max(sp2_tog->x1, sp2_body->x1)) / 2;
    const int sp2_cy = (std::min(sp2_tog->y0, sp2_body->y0) + std::max(sp2_tog->y1, sp2_body->y1)) / 2;
    tap_point(eng, sp2_cx, sp2_cy, 2070U, 15U);
    LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL);
    LATTER_CHECK(rs.area.light_insp_entity_id == "light.garage_spotlight_2");
    LATTER_CHECK((rs.area.light_insp_caps & kLightCapColor) != 0U);

    rs.nav.area_subpage = AreaSubpage::OVERVIEW;
    render_active_hit_frame(fix, 2090U);
    rpc.clear();
    tap_slot(eng, WidgetId::CONTROL_TILE, 2, 2095U, WidgetPart::Medallion, 5U);
    LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::OVERVIEW && !rs.area_entity_slots()[2].active);
    LATTER_CHECK(rpc.size() == 1U && rpc.contains("\"action\":\"turn_off\""));
  }

  // 4. D-113: Switch tile 2-zone behavior: medallion toggles in place, body opens Switch Detail
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  rs.area.domain_filter = "switch";
  const std::string sw_blob =
      R"([{"n":"Smart Plug - Left Side Media Cabinet","id":"switch.media_left","t":"switch","a":0,"lv":-1}])";
  LATTER_CHECK(apply_slots_action(3, 3, "", "entities", 1, 1, sw_blob, 2150U, true, rs, nullptr));
  render_active_hit_frame(fix, 2150U);
  LATTER_CHECK(frame_hits().find_by_slot_part(WidgetId::CONTROL_TILE, 0, WidgetPart::Primary) != nullptr);
  rpc.clear();
  tap_slot(eng, WidgetId::CONTROL_TILE, 0, 2200U, WidgetPart::Medallion, 30U);
  LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::OVERVIEW && rs.area_entity_slots()[0].active);
  LATTER_CHECK(rpc.size() == 1U && rpc.contains("\"action\":\"turn_on\""));

  render_active_hit_frame(fix, 2300U);
  tap_slot(eng, WidgetId::CONTROL_TILE, 0, 2350U, WidgetPart::Primary, 30U);
  LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL);
  LATTER_CHECK(rs.area.light_insp_domain == "switch" && rs.area.light_insp_active && rs.area.light_insp_bri_pct == -1);

  render_active_hit_frame(fix, 2420U);
  rpc.clear();
  tap_wid(eng, WidgetId::LIGHT_POWER_BTN, 2460U, 30U);
  LATTER_CHECK(!rs.area.light_insp_active && rs.area.light_insp_bri_pct == -1);
  LATTER_CHECK(!rs.area_entity_slots()[0].active && rs.area_entity_slots()[0].level == -1);
  LATTER_CHECK(rpc.size() == 1U && rpc.contains("\"action\":\"turn_off\""));
}

void test_remote_overhaul_m3_touch_and_mode_bar() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  reset_all_proto_rev_guards();
  latter_rpc::clear_pin_session_key();
  auto &rs = runtime_state();
  auto &rem = remote_state();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};
  auto &eng = touch_engine();
  eng.runtime().panel_is_on = true;
  eng.runtime().usb_connected = true;
  touch_router().clear_tap();

  ScopedRpcOutbox rpc{};
  latter_rpc::rpc_state().boot_id = 0xCAFEBABEU;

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
  rem.vol_pct = 40;
  rem.vol_caps = kRemVolSet | kRemVolStep | kRemVolMute;
  rem.vol_muted = false;
  rs.remote.vol_pct = 40;
  rs.remote.vol_muted = false;

  // 1. uint32_t wraparound safety in TouchGestureState::should_fire_long_press
  {
    TouchGestureState wrap_g{};
    wrap_g.active = true;
    wrap_g.long_press_armed = true;
    wrap_g.start_ms = 0xFFFFFF00U;
    LATTER_CHECK(!wrap_g.should_fire_long_press(0xFFFFFFFFU));
    LATTER_CHECK(wrap_g.should_fire_long_press(0x00000100U));
  }

  auto &fix = shared_ui_fixture();
  rs.nav.display_power_state = 0;
  rs.nav.gui_page = PageId::REMOTE;
  rs.nav.remote_subpage = RemoteSubpage::DPAD;
  remote_active_slot() = 0;

  // 2. Bottom mode-bar slot arms kHitLongPress, then upward swipe cancels it and returns Home (D-122)
  render_active_hit_frame(fix, 1000U);
  const HitRegion *back_slot = frame_hits().find_by_slot_part(WidgetId::MODE_BAR_SLOT, 0);
  LATTER_CHECK(back_slot != nullptr);
  const int sw_up_px = std::max(layout().swipe_min(), layout().flick_min()) + 12;
  eng.on_touch_down(back_slot->cx(), back_slot->cy(), 1100U);
  LATTER_CHECK(touch_gesture().long_press_armed && touch_gesture().pressed_wid == WidgetId::MODE_BAR_SLOT);
  eng.on_touch_move(back_slot->cx(), back_slot->cy() - sw_up_px, 1140U);
  LATTER_CHECK(!touch_gesture().long_press_armed && touch_gesture().pressed_wid == WidgetId::NONE);
  eng.on_touch_up(1170U);
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  rs.nav.gui_page = PageId::REMOTE;
  rs.nav.remote_subpage = RemoteSubpage::DPAD;
  render_active_hit_frame(fix, 2000U);

  // 3. D-pad 0ms touch-down + 320ms/140ms hold-to-repeat + pressed_wid highlight clear + no duplicate up-tap
  const RemoteDpadGeom dp = compute_remote_dpad_geom(current_display_spec());
  rpc.clear();
  eng.on_touch_down(dp.cx, dp.cy - dp.arr_mid, 3000U);
  LATTER_CHECK(rpc.size() == 1U && rpc.contains("\"remote_action\"") && rpc.contains("\"up\""));
  LATTER_CHECK(touch_gesture().active &&
               touch_gesture().pressed_wid == WidgetId::REMOTE_DPAD_UP &&
               touch_gesture().repeat_armed);

  eng.tick(3319U);
  LATTER_CHECK(rpc.size() == 1U);
  eng.tick(3320U);
  LATTER_CHECK(rpc.size() == 2U);
  eng.tick(3459U);
  LATTER_CHECK(rpc.size() == 2U);
  eng.tick(3460U);
  LATTER_CHECK(rpc.size() == 3U);

  eng.on_touch_up(3490U);
  LATTER_CHECK(rpc.size() == 3U);
  LATTER_CHECK(touch_gesture().pressed_wid == WidgetId::NONE && !touch_gesture().repeat_armed);

  // Dragging off D-pad arrow cancels repeat and clears pressed_wid without duplicate up-fire
  rpc.clear();
  eng.on_touch_down(dp.cx + dp.arr_mid, dp.cy, 4000U);
  LATTER_CHECK(rpc.size() == 1U && touch_gesture().pressed_wid == WidgetId::REMOTE_DPAD_RIGHT);
  eng.on_touch_move(dp.cx + dp.arr_mid + KinematicMetrics::for_ppi(LATTER_PANEL_PPI).tap_slop_px + 8, dp.cy, 4030U);
  LATTER_CHECK(touch_gesture().pressed_wid == WidgetId::NONE && !touch_gesture().repeat_armed);
  eng.on_touch_up(4060U);
  LATTER_CHECK(rpc.size() == 1U);

  // 4. D-120 simplified 3/4-slot non-scrolling bar & DEVICES sheet
  const int16_t vol_slot_idx = static_cast<int16_t>(remote_vol_slot_index(rs));
  LATTER_CHECK(remote_mode_bar_count(rs) == 3 && vol_slot_idx == 2);

  render_active_hit_frame(fix, 5000U);
  const HitRegion *vol_hit = frame_hits().find_by_id_param(WidgetId::MODE_BAR_SLOT, vol_slot_idx);
  LATTER_CHECK(vol_hit != nullptr && ((vol_hit->flags & kHitLongPress) != 0U));
  rpc.clear();
  eng.on_touch_down(vol_hit->cx(), vol_hit->cy(), 6000U);
  eng.tick(6490U);
  eng.on_touch_up(6520U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);
  LATTER_CHECK(rpc.size() == 1U && rpc.contains("\"action\":\"volume_mute\""));
  LATTER_CHECK(remote_vol_muted() && rs.remote.action_feedback == "Muted");
  set_remote_local_mute(false, 6600U);

  // Tapping bottom REMOTE_SLOT_PILL -> DEVICES; REMOTE_MENU_BTN emits "menu"; < Back closes locally
  render_active_hit_frame(fix, 6900U);
  const HitRegion *bot_pill = tap_wid(eng, WidgetId::REMOTE_SLOT_PILL, 7000U, 40U);
  LATTER_CHECK(((bot_pill->flags & kHitLongPress) == 0U) && rs.nav.remote_subpage == RemoteSubpage::DEVICES);
  render_active_hit_frame(fix, 7100U);
  rpc.clear();
  tap_wid(eng, WidgetId::REMOTE_MENU_BTN, 7200U, 40U);
  LATTER_CHECK(rpc.size() == 1U && rpc.contains("\"menu\"") && rs.nav.remote_subpage == RemoteSubpage::DEVICES);

  rpc.clear();
  tap_wid(eng, WidgetId::BACK_BUTTON, 7500U, 40U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD && rpc.empty());

  // DEVICES (D-115): Medallion toggles secondary device & stays; Primary switches active slot & returns to DPAD;
  // REMOTE_PRIMARY_PWR toggles the currently active slot.
  render_active_hit_frame(fix, 7900U);
  tap_wid(eng, WidgetId::REMOTE_SLOT_PILL, 8000U, 40U);
  render_active_hit_frame(fix, 8100U);
  rpc.clear();
  const HitRegion *sec_pwr_0 = tap_slot(eng, WidgetId::CONTROL_TILE, 0, 8200U, WidgetPart::Medallion, 40U);
  LATTER_CHECK(sec_pwr_0->param == 1 && rs.nav.remote_subpage == RemoteSubpage::DEVICES);
  LATTER_CHECK(rpc.size() == 1U && rpc.contains("\"toggle\""));

  rpc.clear();
  const HitRegion *card_0 = tap_slot(eng, WidgetId::CONTROL_TILE, 0, 8500U, WidgetPart::Primary, 40U);
  LATTER_CHECK(card_0->param == 1 && remote_active_slot() == 1 && rs.nav.remote_subpage == RemoteSubpage::DPAD);
  LATTER_CHECK(rpc.size() == 1U && rpc.contains("\"select_slot\""));

  render_active_hit_frame(fix, 8600U);
  tap_wid(eng, WidgetId::REMOTE_SLOT_PILL, 8700U, 40U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DEVICES);
  render_active_hit_frame(fix, 8800U);
  rpc.clear();
  tap_wid(eng, WidgetId::REMOTE_PRIMARY_PWR, 8850U, 40U);
  LATTER_CHECK(rpc.size() == 1U && rpc.contains("\"toggle\"") && rpc.contains("\"slot\":2"));
  rs.nav.remote_subpage = RemoteSubpage::DPAD;

  // 5. D-120 Anchored Volume HUD Popover
  render_active_hit_frame(fix, 9000U);
  tap_param(eng, WidgetId::MODE_BAR_SLOT, vol_slot_idx, 9100U, 40U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::VOLUME);
  render_active_hit_frame(fix, 9200U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::BACK_BUTTON) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::REMOTE_DPAD_OK) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::REMOTE_VOL_BACKDROP) != nullptr);

  // 5a. Press-and-hold Vol+ on kRemVolStep fires native volume_up at 0ms, 320ms, +140ms
  const HitRegion *vup_hit = frame_hits().find_by_id(WidgetId::REMOTE_VOL_UP);
  const HitRegion *vdn_hit = frame_hits().find_by_id(WidgetId::REMOTE_VOL_DOWN);
  LATTER_CHECK(vup_hit != nullptr && vdn_hit != nullptr);
  remote_target_vol_pct() = 50;
  remote_has_local_vol_tap() = false;
  rpc.clear();
  eng.on_touch_down(vup_hit->cx(), vup_hit->cy(), 9300U);
  LATTER_CHECK(rpc.size() == 1U && rpc.box.published[0].find("\"volume_up\"") != std::string::npos);
  LATTER_CHECK(touch_gesture().repeat_armed && touch_gesture().pressed_wid == WidgetId::REMOTE_VOL_UP);
  LATTER_CHECK(remote_target_vol_pct() == 50 && !remote_has_local_vol_tap());

  eng.tick(9619U);
  LATTER_CHECK(rpc.size() == 1U);
  eng.tick(9620U);
  LATTER_CHECK(rpc.size() == 2U && rpc.box.published[1].find("\"volume_up\"") != std::string::npos);
  eng.tick(9760U);
  LATTER_CHECK(rpc.size() == 3U && rpc.box.published[2].find("\"volume_up\"") != std::string::npos);
  eng.on_touch_up(9780U);
  LATTER_CHECK(!touch_gesture().repeat_armed && touch_gesture().pressed_wid == WidgetId::NONE);

  // 5b. Tap Vol- fires native volume_down immediately on touch-down (no double fire on release)
  rpc.clear();
  eng.on_touch_down(vdn_hit->cx(), vdn_hit->cy(), 9900U);
  LATTER_CHECK(rpc.size() == 1U && rpc.contains("\"volume_down\""));
  eng.on_touch_up(9940U);
  LATTER_CHECK(rpc.size() == 1U);

  // 5b2. kRemVolSet-only target falls back to volume_set by +/-5% independent of local volume_step_size
  {
    const uint16_t saved_caps = remote_vol_caps();
    const uint8_t saved_local_step = persisted_prefs().volume_step_size;
    persisted_prefs().volume_step_size = 2U;
    remote_vol_caps() = kRemVolSet | kRemVolMute;
    remote_target_vol_pct() = 50;
    remote_has_local_vol_tap() = false;
    rpc.clear();
    eng.on_touch_down(vup_hit->cx(), vup_hit->cy(), 9960U);
    LATTER_CHECK(rpc.size() == 1U && rpc.contains("\"volume_set\""));
    LATTER_CHECK(remote_target_vol_pct() == 55 && remote_has_local_vol_tap());
    eng.on_touch_up(9980U);
    remote_vol_caps() = saved_caps;
    remote_has_local_vol_tap() = false;
    persisted_prefs().volume_step_size = saved_local_step;
  }

  // 5c. DPAD top & bottom rim touch-down fire UP/DOWN and are never stolen by bottom REMOTE_SLOT_PILL
  rs.nav.remote_subpage = RemoteSubpage::DPAD;
  render_active_hit_frame(fix, 10000U);
  struct RimTapCase {
    int y;
    uint16_t wid;
    const char *dir;
    uint32_t ts;
  };
  const RimTapCase kRimCases[] = {
      {dp.cy - (dp.r_out + dp.outer_pad), WidgetId::REMOTE_DPAD_UP, "\"up\"", 10100U},
      {dp.cy + (dp.r_out + dp.outer_pad), WidgetId::REMOTE_DPAD_DOWN, "\"down\"", 10300U},
  };
  for (const auto &rc : kRimCases) {
    rpc.clear();
    eng.on_touch_down(dp.cx, rc.y, rc.ts);
    LATTER_CHECK(touch_gesture().pressed_wid == rc.wid);
    LATTER_CHECK(rpc.size() == 1U && rpc.contains(rc.dir));
    eng.on_touch_up(rc.ts + 30U);
    LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);
  }

  // 5d. Popover Mute button + 5000ms inactivity auto-dismiss
  rs.nav.remote_subpage = RemoteSubpage::VOLUME;
  rs.remote.vol_subpage_enter_ms = 10500U;
  render_active_hit_frame(fix, 10510U);
  rpc.clear();
  tap_wid(eng, WidgetId::REMOTE_VOL_MUTE, 10700U, 30U);
  LATTER_CHECK(rpc.size() == 1U &&
               rpc.contains("\"action\":\"volume_mute\"") &&
               !rpc.contains("\"command\":\"mute\""));

  const uint32_t enter_t = rs.remote.vol_subpage_enter_ms;
  eng.tick(enter_t + 4999U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::VOLUME);
  eng.tick(enter_t + 5000U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);

  // 5e. Click-away on dimmed backdrop dismisses popover WITHOUT firing D-pad underneath
  render_active_hit_frame(fix, enter_t + 5100U);
  tap_param(eng, WidgetId::MODE_BAR_SLOT, vol_slot_idx, enter_t + 5200U, 30U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::VOLUME);
  render_active_hit_frame(fix, enter_t + 5250U);
  rpc.clear();
  tap_wid(eng, WidgetId::REMOTE_VOL_BACKDROP, enter_t + 5300U, 30U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD && rpc.empty());

  // 5f. Live mode bar while Volume HUD open: Speaker toggles closed; Home dismisses AND sends Home in 1 tap
  render_active_hit_frame(fix, enter_t + 5400U);
  tap_param(eng, WidgetId::MODE_BAR_SLOT, vol_slot_idx, enter_t + 5450U, 30U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::VOLUME);
  render_active_hit_frame(fix, enter_t + 5500U);
  rpc.clear();
  tap_param(eng, WidgetId::MODE_BAR_SLOT, vol_slot_idx, enter_t + 5700U, 30U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD && rpc.empty());

  render_active_hit_frame(fix, enter_t + 5950U);
  tap_param(eng, WidgetId::MODE_BAR_SLOT, vol_slot_idx, enter_t + 6000U, 30U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::VOLUME);
  render_active_hit_frame(fix, enter_t + 6050U);
  rpc.clear();
  tap_param(eng, WidgetId::MODE_BAR_SLOT, 1, enter_t + 6100U, 30U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD && rpc.size() == 1U && rpc.contains("\"home\""));

  // 5g. Unconfigured volume target (vol_caps == 0) stays on DPAD with "No volume control" toast
  {
    const uint16_t saved_caps = remote_vol_caps();
    remote_vol_caps() = 0U;
    render_active_hit_frame(fix, enter_t + 6300U);
    tap_param(eng, WidgetId::MODE_BAR_SLOT, vol_slot_idx, enter_t + 6350U, 30U);
    LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD &&
                 rs.remote.action_feedback == "No volume control");
    remote_vol_caps() = saved_caps;
  }

  // 5h. DEVICES drilldown guard (!can_go_home), VOLUME HUD swipe-up-to-Home, and DEVICES < Back
  {
    rs.nav.gui_page = PageId::REMOTE;
    rs.nav.remote_subpage = RemoteSubpage::DPAD;
    LATTER_CHECK(can_go_home(rs));
    rs.nav.remote_subpage = RemoteSubpage::DEVICES;
    LATTER_CHECK(!can_go_home(rs));
    render_active_hit_frame(fix, enter_t + 6500U);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::BACK_BUTTON) != nullptr);

    rs.nav.remote_subpage = RemoteSubpage::VOLUME;
    rs.remote.vol_subpage_enter_ms = enter_t + 6530U;
    render_active_hit_frame(fix, enter_t + 6530U);
    eng.on_touch_down(SCREEN_CX, SCREEN_H - 6, enter_t + 6540U);
    eng.on_touch_move(SCREEN_CX + 12, (SCREEN_H * 3) / 4, enter_t + 6600U);
    eng.on_touch_move(SCREEN_CX + 20, SCREEN_H / 2, enter_t + 6680U);
    eng.on_touch_up(enter_t + 6720U);
    LATTER_CHECK(rs.nav.gui_page == PageId::HOME && rs.nav.remote_subpage == RemoteSubpage::DPAD);

    rs.nav.gui_page = PageId::REMOTE;
    rs.nav.remote_subpage = RemoteSubpage::DEVICES;
    render_active_hit_frame(fix, enter_t + 6735U);
    tap_wid(eng, WidgetId::BACK_BUTTON, enter_t + 6740U, 20U);
    LATTER_CHECK(rs.nav.gui_page == PageId::REMOTE && rs.nav.remote_subpage == RemoteSubpage::DPAD);
  }

  // 6. Dynamic 4th Mic mode-bar slot [Back(0), Home(1), Mic(2), Volume(3)], dictation start/cancel, VA preemption
  {
    reset_test_spies();
    rs.nav.gui_page = PageId::REMOTE;
    rs.nav.remote_subpage = RemoteSubpage::DPAD;
    remote_caps() = 0U;
    LATTER_CHECK(remote_mode_bar_count(rs) == 3 && remote_vol_slot_index(rs) == 2);
    LATTER_CHECK(!should_va_takeover_preempt(true, true, true, PageId::REMOTE));
    LATTER_CHECK(should_va_takeover_preempt(true, true, false, PageId::REMOTE));

    remote_caps() = kRemCapTextInput;
    LATTER_CHECK(remote_has_mic_slot(rs) && remote_mode_bar_count(rs) == 4 && remote_vol_slot_index(rs) == 3);

    render_active_hit_frame(fix, enter_t + 6700U);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_RIGHT) == nullptr);
    LATTER_CHECK(frame_hits().find_by_id_param(WidgetId::MODE_BAR_SLOT, 3) != nullptr);

    reset_test_spies();
    rpc.clear();
    const HitRegion *mic_hit = tap_param(eng, WidgetId::MODE_BAR_SLOT, 2, enter_t + 7000U, 40U);
    LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD && rs.remote.dictation_active);
    LATTER_CHECK(rs.remote.action_feedback == "Listening...");
    LATTER_CHECK(spy_runtime().start_dictation_calls == 1 &&
                 spy_runtime().last_dictation_target == DictationTarget::Remote);

    // Re-tapping Mic cancels dictation locally (no RPC) and invokes abort_va()
    render_active_hit_frame(fix, enter_t + 7100U);
    reset_test_spies();
    rpc.clear();
    mic_hit = tap_param(eng, WidgetId::MODE_BAR_SLOT, 2, enter_t + 7200U, 40U);
    LATTER_CHECK(!rs.remote.dictation_active && rs.remote.action_feedback == "Cancelled");
    LATTER_CHECK(rpc.empty() && spy_runtime().abort_va_calls == 1);

    // Tapping Back while dictating cancels dictation locally without sending TV-Back RPC
    tap_hit(eng, mic_hit, enter_t + 7500U, 40U);
    LATTER_CHECK(rs.remote.dictation_active);
    render_active_hit_frame(fix, enter_t + 7600U);
    rpc.clear();
    reset_test_spies();
    tap_param(eng, WidgetId::MODE_BAR_SLOT, 0, enter_t + 7900U, 40U);
    LATTER_CHECK(!rs.remote.dictation_active && rs.remote.action_feedback == "Cancelled");
    LATTER_CHECK(rpc.empty() && spy_runtime().abort_va_calls == 1);

    // Navigating Home while dictating stops dictation cleanly
    start_remote_dictation(enter_t + 8000U);
    reset_test_spies();
    eng.navigate_home(enter_t + 8100U);
    LATTER_CHECK(!rs.remote.dictation_active && spy_runtime().abort_va_calls == 1);
  }

  reset_runtime_state();
  touch_gesture() = TouchGestureState{};
}

void test_music_assistant_audit_behaviors() {
  using namespace latter_ui;
  using namespace latter_core;

  auto &fix = shared_ui_fixture();
  reset_runtime_state();
  auto &rs = runtime_state();
  auto &ms = media_state();
  auto &prefs = persisted_prefs();
  auto &eng = touch_engine();
  prefs = PersistedDevicePrefs{};
  ScopedRpcOutbox rpc{};
  latter_rpc::rpc_state().boot_id = 0xCAFEBABEU;
  touch_router().clear_tap();
  touch_gesture() = TouchGestureState{};

  ms.local_speaker = "media_player.office_assistant_music";
  ms.active_speaker = ms.local_speaker;
  ms.speaker_name = "Office";
  ms.is_local = true;
  ms.is_default_speaker = true;
  ms.media_caps = kMediaCapDefault;
  ms.title = "Song | Part 1";
  ms.artist = "Artist | Live";
  ms.album = "Album | Deluxe";
  rs.nav.gui_page = PageId::MUSIC;
  rs.nav.display_power_state = 0;

  // 1. TRACK_INFO encodes title/artist/album as a compact JSON array in drilldown_album_id
  enter_music_drilldown(MusicView::TRACK, MusicDrilldown::TRACK_INFO, 100U);
  LATTER_CHECK(rs.music.drilldown_album_id == R"(["Song | Part 1","Artist | Live","Album | Deluxe"])");

  // 2. album_art_style == "None" skips remote art fetch even when auto-opening into MusicView::LYRICS
  ms.art_url = "https://ha.local/api/latter/art/1";
  ms.is_local = false;
  ms.playing = true;
  rs.music.loaded_art_url.clear();
  prefs.album_art_style = 3U;  // "None"
  prefs.music_auto_open = 1U;  // "Lyrics"
  LATTER_CHECK(std::string_view(pref_album_art_style_cstr(prefs)) == "none");
  rs.nav.gui_page = PageId::HOME;
  const auto ao_res = try_auto_open_music_on_playback_start(rs, ms, prefs, 200U, false, 0, false, 0U);
  LATTER_CHECK(ao_res.opened && rs.music.view == MusicView::LYRICS && !ao_res.fetch_remote_art);
  rs.nav.gui_page = PageId::MUSIC;

  // 3. Recently Played sits at index 1 in the 8-category Library root
  rs.music.view = MusicView::LIBRARY;
  rs.music.drilldown = MusicDrilldown::NONE;
  rs.music.takeover = MusicTakeover::NONE;
  rs.music.category_page = 1;
  render_active_hit_frame(fix, 500U);
  rpc.clear();
  const HitRegion *recent_hit = tap_slot(eng, WidgetId::CONTROL_TILE, 1, 600U, WidgetPart::Primary, 40U);
  LATTER_CHECK(recent_hit->param == 1 && rs.music.drilldown == MusicDrilldown::LIB_LIST);
  LATTER_CHECK(rs.music.selected_category_mode == "recently_played" &&
               rs.music.selected_category_title == "RECENTLY PLAYED");

  // 4. Type-aware 5-slot Action Sheet: Play Shuffled on containers, Replace Queue on single tracks
  rs.music.takeover = MusicTakeover::ACTION_SHEET;
  rs.music.action_sheet_is_queue = false;
  rs.music.action_sheet_id = "library://playlist/4";
  rs.music.action_sheet_name = "500 Random Tracks";
  rs.music.action_sheet_type = "playlist";
  render_active_hit_frame(fix, 900U);
  LATTER_CHECK(frame_hits().find_by_id_param(WidgetId::MUSIC_ACTION_ITEM, kMusicActReplaceQueue) == nullptr);
  rpc.clear();
  tap_param(eng, WidgetId::MUSIC_ACTION_ITEM, kMusicActPlayShuffled, 1000U, 40U);
  LATTER_CHECK(rpc.contains("\"enqueue\":\"shuffle\""));

  rs.music.takeover = MusicTakeover::ACTION_SHEET;
  rs.music.action_sheet_is_queue = false;
  rs.music.action_sheet_id = "library://track/99";
  rs.music.action_sheet_name = "Single Track";
  rs.music.action_sheet_type = "track";
  render_active_hit_frame(fix, 1300U);
  LATTER_CHECK(frame_hits().find_by_id_param(WidgetId::MUSIC_ACTION_ITEM, kMusicActPlayShuffled) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id_param(WidgetId::MUSIC_ACTION_ITEM, kMusicActReplaceQueue) != nullptr);

  // 5. SPEAKER_ACTIONS respects target_speaker_grouped/can_group and peer unjoin keeps active speaker
  rs.music.takeover = MusicTakeover::NONE;
  rs.music.view = MusicView::SPEAKERS;
  rs.music.drilldown = MusicDrilldown::SPEAKER_ACTIONS;
  ms.active_speaker = ms.local_speaker;
  ms.is_local = true;
  rs.music.target_speaker_id = "media_player.kitchen";
  rs.music.target_speaker_name = "Kitchen";
  rs.music.target_speaker_grouped = true;
  rs.music.target_speaker_can_group = true;
  render_active_hit_frame(fix, 1600U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_SPK_GROUP_BTN) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_SPK_TRANSFER_BTN) != nullptr);

  rs.music.target_speaker_grouped = false;
  rs.music.target_speaker_can_group = false;
  render_active_hit_frame(fix, 1700U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_SPK_GROUP_BTN) == nullptr);

  rpc.clear();
  rs.music.target_speaker_grouped = true;
  speaker_unjoin_target("Office", 1800U);
  LATTER_CHECK(rpc.contains("\"command\":\"unjoin\"") && !rpc.contains("\"s\":\"set_active_speaker\""));
  LATTER_CHECK(ms.active_speaker == ms.local_speaker);

  reset_runtime_state();
  touch_gesture() = TouchGestureState{};
}

void test_cameras_overhaul_d097() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  auto &cs = cameras_state();
  prefs = PersistedDevicePrefs{};
  cs = CamerasState{};
  cs.catalog_epoch = 1U;
  cs.records = {
      CameraRecord{"camera.front", "Front Door", "entry", 63U, "lock.front_door"},
      CameraRecord{"camera.nursery", "Nursery", "bedroom", 73U, ""},
  };
  cs.camera_stream_url = "http://ha.local/api/latter/camera_stream/dev?sig=abc";
  cs.camera_snapshot_url = "http://ha.local/api/latter/camera_snapshot/dev?sig=abc";
  rs.nav.display_power_state = 0;

  TouchGestureEngine eng{};
  reset_test_spies();

  // 1. cameras:pinned route enters CamerasTab::PINNED without mutating selected_idx
  rs.cameras.selected_idx = 0;
  LATTER_CHECK(eng.navigate_route("cameras:pinned", 1000U));
  LATTER_CHECK(rs.nav.gui_page == PageId::CAMERAS && rs.cameras.tab == CamerasTab::PINNED);
  LATTER_CHECK(rs.cameras.selected_idx == 0 && spy_runtime().sync_camera_stream_calls >= 1);
  LATTER_CHECK(resolve_active_carousel_camera_id(cs.records, cs.camera_snapshot_url) == "camera.nursery");

  // 2. Horizontal swipe on PINNED is locked (both hidden-HUD and visible-HUD — D-112)
  touch_gesture() = TouchGestureState{};
  frame_hits().clear();
  for (bool hud_on : {false, true}) {
    rs.cameras.hud_active = hud_on;
    rs.cameras.hud_timer = hud_on ? 1270U : 0U;
    drag_points(eng, SCREEN_W / 2, SCREEN_H / 2, SCREEN_W / 2 - 120, SCREEN_H / 2,
                hud_on ? 1280U : 1200U, 20U, 30U);
    LATTER_CHECK(rs.cameras.tab == CamerasTab::PINNED);
  }

  // 2b. D-112: Visible-HUD canvas horizontal swipe steps SINGLE & CAROUSEL, and GRID paginates horizontally
  rs.cameras.tab = CamerasTab::SINGLE;
  rs.cameras.selected_idx = 0;
  rs.cameras.hud_active = true;
  rs.cameras.hud_timer = 1315U;
  drag_points(eng, SCREEN_W / 2, SCREEN_H / 2, SCREEN_W / 2 - 120, SCREEN_H / 2, 1320U, 20U, 30U);
  LATTER_CHECK(rs.cameras.tab == CamerasTab::SINGLE && rs.cameras.selected_idx == 1);

  rs.cameras.tab = CamerasTab::CAROUSEL;
  rs.cameras.carousel_idx = 0;
  rs.cameras.hud_active = true;
  rs.cameras.hud_timer = 1355U;
  drag_points(eng, SCREEN_W / 2, SCREEN_H / 2, SCREEN_W / 2 - 120, SCREEN_H / 2, 1360U, 20U, 30U);
  LATTER_CHECK(rs.cameras.tab == CamerasTab::CAROUSEL && rs.cameras.carousel_idx == 1);

  {
    const auto saved_cams = cs.records;
    cs.records = {
        CameraRecord{"camera.c1", "Cam 1", "entry", 9U, ""},
        CameraRecord{"camera.c2", "Cam 2", "yard", 9U, ""},
        CameraRecord{"camera.c3", "Cam 3", "drive", 9U, ""},
        CameraRecord{"camera.c4", "Cam 4", "porch", 9U, ""},
        CameraRecord{"camera.c5", "Cam 5", "side", 9U, ""},
    };
    rs.cameras.tab = CamerasTab::GRID;
    rs.cameras.grid_page = 0;
    drag_points(eng, SCREEN_W / 2, SCREEN_H / 2, SCREEN_W / 2 - 120, SCREEN_H / 2, 1400U, 20U, 30U);
    LATTER_CHECK(rs.cameras.tab == CamerasTab::GRID && rs.cameras.grid_page == 1);
    drag_points(eng, SCREEN_W / 2, SCREEN_H / 2, SCREEN_W / 2, SCREEN_H / 2 + 120, 1440U, 20U, 30U);
    LATTER_CHECK(rs.cameras.grid_page == 1);
    cs.records = saved_cams;
    rs.cameras.tab = CamerasTab::PINNED;
    rs.cameras.hud_active = false;
  }

  // 3. CameraSupervisorController wakes hidden HUD when camera_hud_timeout switches to Always On (3)
  rs.cameras.hud_active = false;
  prefs.camera_hud_timeout = 3U;
  reset_test_spies();
  camera_supervisor_controller().step_250ms(2000U);
  LATTER_CHECK(rs.cameras.hud_active);
  LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls > 0 && spy_ui_bridge().schedule_disp_calls > 0);

  // 4. ProtoDomainReducer::reduce("cameras_catalog") triggers sync_camera_stream & clamps removed pin
  proto_domain_reducer().reset();
  reset_test_spies();
  proto_domain_reducer().reduce("cameras_catalog", 2500U);
  cs.records[1].caps = 9U;
  reset_test_spies();
  proto_domain_reducer().reduce("cameras_catalog", 2500U);
  LATTER_CHECK(spy_runtime().sync_camera_stream_calls > 0 && spy_ui_bridge().mark_dirty_full_calls > 0);
  LATTER_CHECK(rs.cameras.tab == CamerasTab::SINGLE);

  reset_runtime_state();
  touch_gesture() = TouchGestureState{};
}

void test_app_architecture_unification_d101() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  reset_all_proto_rev_guards();
  reset_test_spies();
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  auto &ac = area_ctx_state();
  prefs = PersistedDevicePrefs{};
  ac = AreaContextState{};
  remote_state() = RemoteState{};
  shortcuts_state() = ShortcutsState{};
  touch_gesture() = TouchGestureState{};
  touch_router() = TouchRouter{};
  auto &eng = touch_engine();

  // 1. kAppModules covers every PageId 0..13 with unique routes & consistent traits
  LATTER_CHECK(kAppModuleCount == 14U);
  for (int p = 0; p < 14; ++p) {
    LATTER_CHECK(is_valid_page_id(p));
    LATTER_CHECK(app_module_route(p)[0] != '\0');
    for (int j = p + 1; j < 14; ++j) {
      LATTER_CHECK(std::string_view(app_module_route(p)) != std::string_view(app_module_route(j)));
    }
  }
  LATTER_CHECK(!is_valid_page_id(-1) && !is_valid_page_id(14));
  for (int pg : {PageId::WEATHER, PageId::TIME, PageId::CALENDAR, PageId::AREA,
                 PageId::HOME_HUB, PageId::MUSIC, PageId::CAMERAS, PageId::REMOTE}) {
    LATTER_CHECK(app_module(pg).has_mode_bar());
  }
  for (int pg : {PageId::HOME, PageId::PINNED, PageId::TOOLS, PageId::SYSTEM}) {
    LATTER_CHECK(!app_module(pg).has_mode_bar());
  }
  LATTER_CHECK(!app_module(PageId::HOME).compositor_paints_backdrop());
  LATTER_CHECK(!app_module(PageId::MUSIC).compositor_paints_backdrop());
  LATTER_CHECK(app_module(PageId::WEATHER).owns_live_backdrop());

  // AREA unassigned anchor-root picker edge case
  prefs.home_screen_enabled = false;
  prefs.start_screen = static_cast<uint8_t>(
      find_pref_option_index(std::span<const std::string_view>{kPrefOptsStartScreen}, "area_controls"));
  rs.nav.gui_page = PageId::AREA;
  area_ctx_state().area_id.clear();
  rs.nav.area_subpage = AreaSubpage::PICKER;
  LATTER_CHECK(is_on_anchor_root(rs, prefs) && !can_go_home(rs, prefs));

  prefs.home_screen_enabled = true;
  LATTER_CHECK(!can_go_home(rs, prefs));
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  rs.area.browse_mode = "entities";
  LATTER_CHECK(can_go_home(rs, prefs) && !can_go_home(rs, prefs, /*extra_alert_ringing=*/true));

  // 2. mode_bar_anim().snap() runs cleanly on entry for Weather, Time, Area, Home Hub, and Remote
  ac.telemetry_epoch = 1U;
  ac.area_id = "office";
  ac.available_domains = "scene,light,switch";
  area_available_domains_csv() = ac.available_domains;
  auto &hh = home_hub_state();
  hh.catalog_epoch = 1U;
  hh.home_categories = kDefaultHomeCategories;
  hh.alarms = {AlarmPanelItem{"alarm_control_panel.home", "Home Alarm", "", "disarmed", kAlarmCapDefault}};
  hh.thermostats = {ThermostatZoneItem{"climate.main", "Main", "", "heat", 70, 72.0f, 1U}};
  auto &cs_nav = cameras_state();
  cs_nav.catalog_epoch = 1U;
  cs_nav.records = {
      CameraRecord{"camera.front", "Front", "entry", 31U, ""},
      CameraRecord{"camera.back", "Back", "yard", 9U, ""},
  };
  remote_state().catalog_epoch = 1U;
  remote_state().catalog_slots = {RemoteSlotItem{"remote.tv", "TV", true}};
  remote_state().configured_count = 1;
  remote_slots() = remote_state().catalog_slots;

  const auto saved_anim = mode_bar_anim();
  struct ModeBarSnapCase {
    const char *route;
    int expected_page;
    int expected_target;
    bool check_target;
    uint32_t ts;
  };
  static constexpr ModeBarSnapCase kSnapCases[] = {
      {"weather:forecast", PageId::WEATHER, 1, true, 1000U},
      {"time:timers", PageId::TIME, TimeSubpage::TIMERS, true, 1200U},
      {"area:light", PageId::AREA, 1, true, 1400U},
      {"home_hub:thermostat", PageId::HOME_HUB, 0, false, 1600U},
      {"app:remote", PageId::REMOTE, -1, true, 1800U},
  };
  for (const auto &sc : kSnapCases) {
    mode_bar_anim().snap(0, 3);
    LATTER_CHECK(eng.navigate_route(sc.route, sc.ts));
    LATTER_CHECK(rs.nav.gui_page == sc.expected_page && !mode_bar_anim().act_animating);
    if (sc.check_target) {
      LATTER_CHECK(mode_bar_anim().target_active == sc.expected_target);
    }
  }
  LATTER_CHECK(rs.remote.mode_bar_win_start == 0);
  mode_bar_anim() = saved_anim;

  // 3. leave_active_app() stops active dictations and cancels music peer browse timeout across routes
  static bool s_saw_music_timeout_cancel = false;
  CoreTimeoutBridge saved_tb = core_timeout_bridge();
  core_timeout_bridge().cancel_fn = [](void *, uint32_t id) {
    if (id == kTimeoutMusicPeerBrowseId) s_saw_music_timeout_cancel = true;
  };
  uint32_t dict_ts = 2000U;
  for (std::string_view route : {"app:clock", "area:picker", "area:light", "cameras:single", "home_hub:alarm"}) {
    start_calendar_dictation(1U, dict_ts, rs);
    start_broadcast_dictation(dict_ts, rs);
    start_remote_dictation(dict_ts, rs);
    s_saw_music_timeout_cancel = false;
    LATTER_CHECK(eng.navigate_route(route, dict_ts + 50U));
    LATTER_CHECK(!cal_dictation_active(rs) && !broadcast_dictation_active(rs) && !remote_dictation_active(rs));
    LATTER_CHECK(s_saw_music_timeout_cancel);
    dict_ts += 400U;
  }
  core_timeout_bridge() = saved_tb;

  // 4. Calendar & Cameras root shortcuts from Pinned clear shortcut_origin; drilldowns keep PINNED_APP
  struct PinnedRouteCase {
    RouteId route_id;
    const char *label;
    int expected_page;
    ShortcutOrigin expected_origin;
    uint32_t ts;
  };
  static constexpr PinnedRouteCase kPinnedCases[] = {
      {RouteId::CALENDAR_MONTH, "Month", PageId::CALENDAR, ShortcutOrigin::NONE, 5200U},
      {RouteId::CAMERAS_GRID, "Grid", PageId::CAMERAS, ShortcutOrigin::NONE, 5600U},
      {RouteId::TOOLS_CALCULATOR, "Calc", PageId::TOOLS, ShortcutOrigin::PINNED_APP, 6000U},
      {RouteId::AREA_PICKER, "Areas", PageId::AREA, ShortcutOrigin::PINNED_APP, 6400U},
  };
  shortcuts_state().pinned_items.clear();
  for (const auto &pc : kPinnedCases) {
    ShortcutItem it{};
    it.kind = ShortcutKind::ROUTE;
    it.route_id = pc.route_id;
    it.label = pc.label;
    shortcuts_state().pinned_items.push_back(it);
  }

  auto &fix = shared_ui_fixture();
  fix.ctx.now_ms = 5000U;
  fix.ctx.now.month = 12;
  fix.ctx.now.day_of_month = 1;
  fix.ctx.now.hour = 10;
  fix.ctx.now.minute = 15;

  for (int i = 0; i < 4; ++i) {
    rs.nav.gui_page = PageId::PINNED;
    rs.nav.pinned_menu_page = 0;
    rs.nav.menu_scroll_active = false;
    render_active_hit_frame(fix);
    tap_slot(eng, WidgetId::TILE_GRID_CARD, static_cast<int8_t>(i), kPinnedCases[i].ts, WidgetPart::Primary, 40U);
    LATTER_CHECK(rs.nav.gui_page == kPinnedCases[i].expected_page);
    LATTER_CHECK(rs.nav.shortcut_origin == kPinnedCases[i].expected_origin);
    if (i == 0) LATTER_CHECK(rs.cal.subpage == CalendarSubpage::MONTH);
    if (i == 1) LATTER_CHECK(rs.cameras.tab == CamerasTab::GRID);
    if (i == 2) LATTER_CHECK(rs.nav.tools_subpage == ToolsSubpage::CALCULATOR);
    if (i == 3) LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::PICKER);
  }

  // 5. Weather renders >= 4 hit regions (mode-bar slots)
  rs.nav.gui_page = PageId::WEATHER;
  rs.nav.sky_weather_subpage = 0;
  render_active_hit_frame(fix);
  LATTER_CHECK(frame_hits().count >= 4);

  // 6. Area Control mode bar: 0 categories hides bar, 1 category renders 1-slot bar; >dock_slot_count opens More sheet
  {
    rs.nav.gui_page = PageId::AREA;
    rs.nav.area_subpage = AreaSubpage::OVERVIEW;
    area_ctx_state().area_id = "office";
    rs.area.browse_mode = "entities";
    rs.area.domain_filter = "light";
    ac.telemetry_epoch = 1U;
    ac.available_domains = "light";
    area_available_domains_csv() = ac.available_domains;
    render_active_hit_frame(fix);
    LATTER_CHECK(frame_hits().find_by_slot_part(WidgetId::MODE_BAR_SLOT, 0) != nullptr);
    LATTER_CHECK(frame_hits().find_by_slot_part(WidgetId::MODE_BAR_SLOT, 1) == nullptr);

    ac.available_domains.clear();
    area_available_domains_csv().clear();
    rs.area.domain_filter.clear();
    render_active_hit_frame(fix);
    LATTER_CHECK(frame_hits().find_by_slot_part(WidgetId::MODE_BAR_SLOT, 0) == nullptr);
    rs.area.domain_filter = "light";

    prefs.nav_bar_overflow = static_cast<uint8_t>(NavBarOverflowMode::MoreMenu);
    ac.available_domains = "scene,light,switch,cover,fan,climate,media";
    area_available_domains_csv() = ac.available_domains;
    render_active_hit_frame(fix);
    const int cap = std::clamp(layout().dock_slot_count, 4, kMaxDockSlots);
    tap_slot(eng, WidgetId::MODE_BAR_SLOT, static_cast<int8_t>(cap - 1), 7500U, WidgetPart::Primary, 30U);
    LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::MORE_CATEGORIES);
    render_active_hit_frame(fix);
    LATTER_CHECK(frame_hits().find_by_slot_part(WidgetId::TILE_GRID_CARD, 0) != nullptr);
    tap_wid(eng, WidgetId::BACK_BUTTON, 7700U, 30U);
    LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::OVERVIEW);
    prefs.nav_bar_overflow = static_cast<uint8_t>(NavBarOverflowMode::Scrollable);
  }

  // 7. D-108 Q5 Calendar: re-tapping active Day/Week/Month mode-bar tab jumps back to Today
  {
    eng.runtime().time_valid = true;
    eng.runtime().time_year = 2026;
    eng.runtime().time_month = 12;
    eng.runtime().time_day = 9;
    rs.nav.gui_page = PageId::CALENDAR;
    rs.cal.drilldown = CalDrilldown::NONE;
    for (int sub : {CalendarSubpage::DAY, CalendarSubpage::WEEK, CalendarSubpage::MONTH}) {
      rs.cal.subpage = sub;
      rs.cal.selected_ymd = 20261225;
      rs.cal.day_page = 2;
      rs.cal.week_page = 1;
      render_active_hit_frame(fix);
      tap_slot(eng, WidgetId::MODE_BAR_SLOT, static_cast<int8_t>(sub),
               8000U + static_cast<uint32_t>(sub) * 300U, WidgetPart::Primary, 30U);
      LATTER_CHECK(rs.cal.selected_ymd == 20261209 && rs.cal.day_page == 0 && rs.cal.week_page == 0);
    }
  }

  // 8. D-110 Area Control: bottom AREA_PICKER_PILL opens picker, h-swipe pages, tile selects Area
  {
    rs.nav.gui_page = PageId::AREA;
    rs.nav.area_subpage = AreaSubpage::OVERVIEW;
    area_ctx_state().area_id = "office";
    area_ctx_state().area_name = "Office";
    rs.area.browse_mode = "entities";
    rs.area.domain_filter = "light";
    ac.available_domains = "scene,light";
    area_available_domains_csv() = ac.available_domains;
    render_active_hit_frame(fix);
    const HitRegion *sw_pill = tap_wid(eng, WidgetId::AREA_PICKER_PILL, 9000U, 30U);
    LATTER_CHECK(sw_pill->cy() < layout().mode_bar_zone_top());
    const int multi_sw_cy = sw_pill->cy();
    LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::PICKER);

    rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) = 1;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_LIST) = 2;
    auto &a0 = rs.area_list_slots()[0];
    a0 = BrowseSlotItem{};
    a0.name = "Office";
    a0.id = "office";
    a0.type = "area";
    a0.active = true;
    a0.icon = "mdi:desk";
    auto &a1 = rs.area_list_slots()[1];
    a1 = BrowseSlotItem{};
    a1.name = "Garage";
    a1.id = "garage";
    a1.type = "area";
    a1.icon = "mdi:garage";
    a1.subtitle = "71° · 2 on";

    render_active_hit_frame(fix);
    drag_points(eng, SCREEN_W * 3 / 4, SCREEN_CY, SCREEN_W / 4, SCREEN_CY, 9300U, 40U, 60U);
    LATTER_CHECK(rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) == 2);

    render_active_hit_frame(fix);
    tap_slot(eng, WidgetId::CONTROL_TILE, 1, 9700U, WidgetPart::Primary, 30U);
    LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::OVERVIEW);
    LATTER_CHECK(area_ctx_state().area_id == "garage" && area_ctx_state().area_name == "Garage");

    // Single-category Area renders 1-slot mode bar (no-op tap) & enforces mode_bar_zone_top() swipe separation
    ac.telemetry_epoch = 1U;
    ac.available_domains = "switch";
    area_available_domains_csv() = ac.available_domains;
    rs.area.domain_filter = "switch";
    rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 2;
    render_active_hit_frame(fix);
    const HitRegion *single_sw = frame_hits().find_by_id(WidgetId::AREA_PICKER_PILL);
    LATTER_CHECK(single_sw != nullptr && single_sw->cy() == multi_sw_cy);
    tap_slot(eng, WidgetId::MODE_BAR_SLOT, 0, 10000U, WidgetPart::Primary, 30U);
    LATTER_CHECK(rs.area.domain_filter == "switch" && rs.nav.area_subpage == AreaSubpage::OVERVIEW);

    drag_points(eng, SCREEN_W * 3 / 4, layout().app_dock_y, SCREEN_W / 4, layout().app_dock_y, 10200U, 40U, 60U);
    LATTER_CHECK(rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) == 1);
    drag_points(eng, SCREEN_W * 3 / 4, SCREEN_CY, SCREEN_W / 4, SCREEN_CY, 10500U, 40U, 60U);
    LATTER_CHECK(rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) == 2);
  }

  reset_runtime_state();
  touch_gesture() = TouchGestureState{};
  touch_router() = TouchRouter{};
}

void test_security_touch_and_compositor() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Standby reset & remote policy lock exit Settings, while SYSTEM_INFO remains allowed
  {
    reset_runtime_state();
    reset_all_proto_rev_guards();
    auto &rs = runtime_state();
    auto &p = persisted_prefs();
    p = PersistedDevicePrefs{};
    p.home_screen_enabled = true;
    p.settings_access_policy = static_cast<uint8_t>(SettingsAccessPolicy::RequirePin);
    rs.nav.gui_page = PageId::SYSTEM;
    rs.nav.system_menu_mode = SystemMenuMode::DISPLAY;
    rs.nav.settings_pin_unlocked = true;
    reset_transient_display_ui_state(rs);
    LATTER_CHECK(!rs.nav.settings_pin_unlocked);
    LATTER_CHECK(rs.nav.gui_page == PageId::HOME && rs.nav.system_menu_mode == SystemMenuMode::DASHBOARD);

    p.settings_access_policy = static_cast<uint8_t>(SettingsAccessPolicy::Open);
    rs.nav.gui_page = PageId::SYSTEM;
    rs.nav.system_menu_mode = SystemMenuMode::DISPLAY;
    uint32_t eff = 0U;
    LATTER_CHECK(parse_proto_device_prefs_payload(
        build_proto_kv_packet(1U, 1U, {{"prefs_seq", "5"}, {"settings_access_policy", "studio_only"}}),
        eff, 1000U));
    LATTER_CHECK(rs.nav.gui_page == PageId::HOME && rs.nav.system_menu_mode == SystemMenuMode::DASHBOARD);
    LATTER_CHECK(rs.nav.ui_dirty_full);
  }

  // 2. compute_touch_context encodes takeover bits distinctly
  {
    reset_runtime_state();
    auto &rs = runtime_state();
    rs.nav.gui_page = PageId::HOME;
    const int base_ctx = compute_touch_context(rs);
    rs.nav.quick_actions_open = true;
    LATTER_CHECK(compute_touch_context(rs) != base_ctx);
    rs.nav.quick_actions_open = false;
    rs.alert.active = true;
    LATTER_CHECK(compute_touch_context(rs) != base_ctx);
    rs.alert.active = false;
    ui::pin_pad_open(ui::PinPadTargetKind::SETTINGS_UNLOCK, "PIN", 1000U);
    LATTER_CHECK(compute_touch_context(rs) != base_ctx);
    ui::pin_pad_scrub();
  }

  // 3. Offline settings PIN verify keeps pad open & late settings_unlock:ok is ignored
  {
    reset_runtime_state();
    auto &rs = runtime_state();
    auto &eng = touch_engine();
    link_state().ha_connected = false;
    rs.nav.pending_settings_route = RouteId::SETTINGS_DISPLAY;
    ui::pin_pad_open(ui::PinPadTargetKind::SETTINGS_UNLOCK, "SETTINGS PIN", 1000U);
    auto &pp = ui::pin_pad_state();
    std::memcpy(pp.digits, "1234", 5U);
    pp.len = 4;
    frame_hits().clear();
    frame_hits().add_centered_rect(100, 100, 60, 40, WidgetId::PIN_PAD_SUBMIT, kHitTap, 0);
    LATTER_CHECK(eng.handle_pin_pad_tap(100, 100, 1500U));
    LATTER_CHECK(pp.open && std::string_view(pp.error_msg) == "HA offline");

    ui::pin_pad_scrub();
    rs.nav.pending_settings_route = RouteId::NONE;
    rs.nav.settings_pin_unlocked = false;
    rs.nav.gui_page = PageId::HOME;
    (void)eng.execute_device_ui_command("settings_unlock:ok", 2000U);
    LATTER_CHECK(!rs.nav.settings_pin_unlocked && rs.nav.gui_page == PageId::HOME);
  }

  // 4. Remote Back tap cancels active remote dictation
  {
    reset_runtime_state();
    reset_test_spies();
    auto &rs = runtime_state();
    auto &eng = touch_engine();
    eng.runtime().panel_is_on = true;
    rs.nav.gui_page = PageId::REMOTE;
    rs.nav.remote_subpage = RemoteSubpage::DPAD;
    start_remote_dictation(1000U, rs);
    LATTER_CHECK(remote_dictation_active(rs));
    frame_hits().clear();
    frame_hits().add_circle(120, 120, 24, WidgetId::MODE_BAR_SLOT, kHitTap | kHitCircle, 0);
    tap_point(eng, 120, 120, 1500U, 20U);
    LATTER_CHECK(!remote_dictation_active(rs) && spy_runtime().abort_va_calls == 1);
  }

  // 5. Remote DPAD keeps idle_state_sig stable, ALARMS snooze >86400s guard, PIN pad priority over alert
  {
    static_assert(kQuickActionsBriRowIdx == 0);
    static_assert(kQuickActionsVolRowIdx == 1);

    reset_runtime_state();
    auto &rs = runtime_state();
    auto &fix = shared_ui_fixture();
    fix.ctx.now_ms = 5000U;
    rs.nav.gui_page = PageId::REMOTE;
    rs.nav.remote_subpage = RemoteSubpage::DPAD;
    rs.remote.dictation_active = false;
    const uint32_t sig_before = compute_idle_state_signature(fix.ctx);
    touch_gesture().pressed_wid = WidgetId::REMOTE_DPAD_UP;
    rs.remote.action_feedback = "Up";
    rs.remote.feedback_timer = 5000U;
    LATTER_CHECK(compute_idle_state_signature(fix.ctx) == sig_before);
    touch_gesture().pressed_wid = WidgetId::NONE;

    rs.nav.gui_page = PageId::TIME;
    rs.nav.time_subpage = TimeSubpage::ALARMS;
    fix.ctx.now.timestamp = 1700000000;
    fix.ctx.now.year = 2026;
    rs.alarms.snooze_until = 1700000200U;
    LATTER_CHECK(compute_live_sec_active(fix.ctx));
    fix.ctx.now.year = 0;
    LATTER_CHECK(!compute_live_sec_active(fix.ctx));

    auto &eng = touch_engine();
    reset_test_spies();
    eng.runtime().panel_is_on = true;
    rs.alert.active = true;
    ui::pin_pad_open(ui::PinPadTargetKind::SETTINGS_UNLOCK, "PIN", 6000U);
    frame_hits().clear();
    frame_hits().add_centered_rect(120, 120, 48, 48, WidgetId::PIN_PAD_KEY, kHitTap, 5, 0, 5);
    tap_point(eng, 120, 120, 6200U, 40U);
    LATTER_CHECK(spy_runtime().dismiss_notification_calls == 0);
    LATTER_CHECK(ui::pin_pad_state().len == 1 && ui::pin_pad_state().digits[0] == '5');
    ui::pin_pad_scrub();
    reset_runtime_state();
  }
}

void test_d122_home_swipe_reliability() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  reset_test_spies();
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs.home_screen_enabled = true;
  prefs.nav_bar_overflow = 0U;

  auto &fix = shared_ui_fixture();
  auto &ac = area_ctx_state();
  ac = AreaContextState{};
  ac.available_domains = "scene,light,fan,switch,cover,climate,media_player";
  area_available_domains_csv() = ac.available_domains;
  cameras_state().records = {
      CameraRecord{"camera.front", "Front Door", "entry", 31U, ""},
      CameraRecord{"camera.back", "Backyard", "yard", 9U, ""},
  };
  auto &ms = media_state();
  ms = MediaState{};
  ms.title = "Test Track";
  ms.artist = "Test Artist";
  ms.state = "playing";
  ms.playing = true;
  auto &eng = touch_engine();
  eng.runtime().panel_is_on = true;
  last_screen_wake_ms() = 0U;
  touch_gesture().last_swipe_ms = 0U;

  const auto &ly = layout();
  const KinematicMetrics km = KinematicMetrics::for_ppi(LATTER_PANEL_PPI);
  const int sw_up = std::max(km.swipe_live_px, km.swipe_flick_px) + 14;
  const int mb_top = ly.mode_bar_zone_top();
  uint32_t t = 5000U;

  auto swipe_up_from = [&](int sx, int sy) {
    drag_points(eng, sx, sy, sx, std::max(4, sy - sw_up), t, 36U, 64U);
    t += 400U;
  };

  // 1. Mode-bar-top swipe-up returns Home across Music, Cameras, and Area Control
  for (MusicView mv : {MusicView::NOW_PLAYING, MusicView::LIBRARY, MusicView::TRACK, MusicView::LYRICS}) {
    rs.nav.gui_page = PageId::MUSIC;
    rs.music.view = mv;
    rs.music.drilldown = MusicDrilldown::NONE;
    rs.music.takeover = MusicTakeover::NONE;
    rs.music.hud_active = true;
    rs.music.hud_timer = t;
    render_active_hit_frame(fix, t);
    LATTER_CHECK(home_swipe_start_y(rs, ly) == std::min(ly.home_zone_y(), mb_top));
    swipe_up_from(SCREEN_CX, mb_top);
    LATTER_CHECK(rs.nav.gui_page == PageId::HOME);
  }

  for (int tab : {CamerasTab::GRID, CamerasTab::SINGLE, CamerasTab::CAROUSEL}) {
    rs.nav.gui_page = PageId::CAMERAS;
    rs.cameras.tab = tab;
    rs.cameras.quick_reply_open = false;
    rs.cameras.hud_active = true;
    rs.cameras.hud_timer = t;
    render_active_hit_frame(fix, t);
    swipe_up_from(SCREEN_CX, mb_top);
    LATTER_CHECK(rs.nav.gui_page == PageId::HOME);
  }

  rs.nav.gui_page = PageId::AREA;
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  rs.area.browse_mode = "entities";
  render_active_hit_frame(fix, t);
  swipe_up_from(SCREEN_CX, mb_top);
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  // 2. Music LYRICS with HUD hidden keeps vertical scroll above home_zone_y(), and returns Home from home_zone_y()
  rs.nav.gui_page = PageId::MUSIC;
  rs.music.view = MusicView::LYRICS;
  rs.music.drilldown = MusicDrilldown::NONE;
  rs.music.takeover = MusicTakeover::NONE;
  rs.music.hud_active = false;
  rs.music.lyrics.scroll_px = 0;
  rs.music.lyrics.target_scroll_px = 0;
  render_active_hit_frame(fix, t);
  LATTER_CHECK(home_swipe_start_y(rs, ly) == ly.home_zone_y());
  if (mb_top < ly.home_zone_y()) {
    drag_points(eng, SCREEN_CX, mb_top, SCREEN_CX, mb_top - (ly.drag_start() + 24), t, 36U, 64U);
    t += 400U;
    LATTER_CHECK(rs.nav.gui_page == PageId::MUSIC && rs.music.lyrics.scroll_px > 0);
  }
  swipe_up_from(SCREEN_CX, ly.home_zone_y());
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  // 3. Horizontal mode-bar swipe & mode-bar tap remain intact (do not falsely trigger Home)
  rs.nav.gui_page = PageId::AREA;
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  rs.area.browse_mode = "entities";
  ac.available_domains = "scene,light,fan,switch,cover,climate,media_player";
  area_available_domains_csv() = ac.available_domains;
  area_cat_dock_page() = 0;
  render_active_hit_frame(fix, t);
  const int horiz_dx = km.swipe_live_px + 20;
  const int hx0 = std::min(SCREEN_W - 20, SCREEN_CX + horiz_dx / 2);
  drag_points(eng, hx0, ly.app_dock_y, std::max(12, hx0 - horiz_dx), ly.app_dock_y, t, 40U, 70U);
  t += 400U;
  LATTER_CHECK(rs.nav.gui_page == PageId::AREA);
  if (7 > std::clamp(ly.dock_slot_count, 4, kMaxDockSlots)) {
    LATTER_CHECK(area_cat_dock_page() > 0);
  }
  tap_slot(eng, WidgetId::MODE_BAR_SLOT, 1, t, WidgetPart::Primary, 30U);
  t += 400U;
  LATTER_CHECK(rs.nav.gui_page == PageId::AREA);

  // 4. Curved-bezel thumb arc: initial horizontal roll latches Horizontal, steep upward continuation commits Home
  rs.nav.gui_page = PageId::MUSIC;
  rs.music.view = MusicView::NOW_PLAYING;
  rs.music.drilldown = MusicDrilldown::NONE;
  rs.music.takeover = MusicTakeover::NONE;
  rs.music.hud_active = true;
  render_active_hit_frame(fix, t);
  const int arc_sy = ly.app_dock_y;
  const int roll_dx = km.axis_lock_px + 2;
  const int roll_dy = (roll_dx * 3) / 5;
  const int final_dy = std::max(sw_up, (roll_dx * 3) / 2 + 6);
  eng.on_touch_down(SCREEN_CX, arc_sy, t);
  eng.on_touch_move(SCREEN_CX + roll_dx, arc_sy - roll_dy, t + 18U);
  LATTER_CHECK(touch_gesture().axis_lock == GestureAxisLock::Horizontal);
  eng.on_touch_move(SCREEN_CX + roll_dx, std::max(4, arc_sy - final_dy), t + 55U);
  eng.on_touch_up(t + 80U);
  t += 400U;
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  // 5. Cameras touch-down refreshes hud_timer; mid-gesture HUD fade permits swipe-up-to-Home while blocking taps
  rs.nav.gui_page = PageId::CAMERAS;
  rs.cameras.tab = CamerasTab::SINGLE;
  rs.cameras.quick_reply_open = false;
  rs.cameras.hud_active = true;
  rs.cameras.hud_timer = 1000U;
  render_active_hit_frame(fix, t);
  eng.on_touch_down(SCREEN_CX, mb_top, t);
  LATTER_CHECK(rs.cameras.hud_timer == t);
  rs.cameras.hud_active = false;
  eng.on_touch_move(SCREEN_CX, std::max(4, mb_top - sw_up), t + 36U);
  eng.on_touch_up(t + 64U);
  t += 400U;
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  rs.nav.gui_page = PageId::CAMERAS;
  rs.cameras.tab = CamerasTab::SINGLE;
  rs.cameras.hud_active = true;
  rs.cameras.hud_timer = t;
  render_active_hit_frame(fix, t);
  const HitRegion *cam_mb0 = frame_hits().find_by_slot_part(WidgetId::MODE_BAR_SLOT, 0);
  LATTER_CHECK(cam_mb0 != nullptr);
  eng.on_touch_down(cam_mb0->cx(), cam_mb0->cy(), t);
  rs.cameras.hud_active = false;
  eng.on_touch_up(t + 30U);
  LATTER_CHECK(rs.nav.gui_page == PageId::CAMERAS && rs.cameras.tab == CamerasTab::SINGLE);

  reset_runtime_state();
}

void test_d123_cameras_swipe_and_video_holdoff() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  auto &eng = touch_engine();
  prefs = PersistedDevicePrefs{};
  prefs.home_screen_enabled = true;
  prefs.camera_hud_timeout = 0U;
  eng.runtime().panel_is_on = true;
  last_screen_wake_ms() = 0U;
  touch_gesture().last_swipe_ms = 0U;
  rs.nav.display_power_state = 0;

  cameras_state().records = {
      CameraRecord{"camera.front", "Front", "yard", 1U, ""},
      CameraRecord{"camera.driveway", "Driveway", "yard", 65U, ""},
      CameraRecord{"camera.patio", "Patio", "yard", 1U, ""},
  };

  auto &fix = shared_ui_fixture();
  uint32_t t = 12000U;
  const auto ly = layout();
  const auto km = KinematicMetrics::for_ppi(LATTER_PANEL_PPI);
  const int mb_top = std::min(ly.home_zone_y(), ly.mode_bar_zone_top());
  const int sw_up = std::max(km.swipe_live_px + 24, (SCREEN_H * 18) / 100);

  // 1. Hidden-HUD angled bottom-edge upward swipe on SINGLE, CAROUSEL, and PINNED returns Home
  const int roll_dx = km.swipe_live_px + 4;
  const int roll_dy = (roll_dx * 3) / 5;
  const int final_dy = std::max(sw_up, (roll_dx * 3) / 2 + 8);
  for (int tab : {CamerasTab::SINGLE, CamerasTab::CAROUSEL, CamerasTab::PINNED}) {
    rs.nav.gui_page = PageId::CAMERAS;
    rs.cameras.tab = tab;
    rs.cameras.selected_idx = 0;
    rs.cameras.carousel_idx = 0;
    rs.cameras.quick_reply_open = false;
    rs.cameras.hud_active = false;
    rs.cameras.hud_timer = 1000U;
    render_active_hit_frame(fix, t);
    LATTER_CHECK(!is_camera_hud_visible(rs, prefs));
    eng.on_touch_down(SCREEN_CX, mb_top, t);
    eng.on_touch_move(std::min(SCREEN_W - 4, SCREEN_CX + roll_dx), std::max(4, mb_top - roll_dy), t + 20U);
    LATTER_CHECK(rs.nav.gui_page == PageId::CAMERAS && !touch_gesture().swipe_committed);
    eng.on_touch_move(std::min(SCREEN_W - 4, SCREEN_CX + roll_dx), std::max(4, mb_top - final_dy), t + 56U);
    eng.on_touch_up(t + 80U);
    t += 400U;
    LATTER_CHECK(rs.nav.gui_page == PageId::HOME);
  }

  // 2. Horizontal camera swipe ABOVE home_swipe_start_y with HUD hidden still switches cameras on SINGLE
  rs.nav.gui_page = PageId::CAMERAS;
  rs.cameras.tab = CamerasTab::SINGLE;
  rs.cameras.selected_idx = 0;
  rs.cameras.quick_reply_open = false;
  rs.cameras.hud_active = false;
  render_active_hit_frame(fix, t);
  const int cam_h_y = std::min(SCREEN_CY, mb_top - 24);
  const int cam_h_dx = km.swipe_live_px + 18;
  const int hx0 = std::min(SCREEN_W - 12, SCREEN_CX + cam_h_dx / 2);
  drag_points(eng, hx0, cam_h_y, std::max(12, hx0 - cam_h_dx), cam_h_y, t, 40U, 70U);
  t += 400U;
  LATTER_CHECK(rs.nav.gui_page == PageId::CAMERAS && rs.cameras.selected_idx == 1);

  // 3. Touch-active video blit holdoff helper & LatterVideoClient::rearm_frame_dirty() round-trip
  LATTER_CHECK(!should_defer_video_frame_for_touch(false, 1000U, 1050U));
  LATTER_CHECK(should_defer_video_frame_for_touch(true, 1000U, 1000U));
  LATTER_CHECK(should_defer_video_frame_for_touch(true, 1000U, 1000U + kVideoTouchHoldoffMs - 1U));
  LATTER_CHECK(!should_defer_video_frame_for_touch(true, 1000U, 1000U + kVideoTouchHoldoffMs));

  auto &vc = video_client();
  vc.reset_for_test();
  vc.start("http://127.0.0.1/cam", 320U, 240U);
  const uint16_t px_stub[4] = {0xF800U, 0x07E0U, 0x001FU, 0xFFFFU};
  vc.inject_host_frame_for_test(px_stub, 2, 2);
  LATTER_CHECK(vc.consume_frame_dirty() && !vc.consume_frame_dirty());
  vc.rearm_frame_dirty();
  LATTER_CHECK(vc.consume_frame_dirty());
  vc.stop();
  vc.rearm_frame_dirty();
  LATTER_CHECK(!vc.consume_frame_dirty());
  vc.reset_for_test();

  // 4. CameraSupervisorController pauses Carousel auto-advance while touch_active is true
  rs.nav.gui_page = PageId::CAMERAS;
  rs.cameras.tab = CamerasTab::CAROUSEL;
  rs.cameras.carousel_paused = false;
  rs.cameras.carousel_idx = 0;
  rs.cameras.quick_reply_open = false;
  rs.cameras.carousel_last_advance_ms = 1000U;
  const uint32_t dwell_due_ms = 1000U + prefs.camera_carousel_interval_ms() + 100U;
  reset_test_spies();
  spy_ui_bridge().touch_active_override = true;
  camera_supervisor_controller().step_250ms(dwell_due_ms);
  LATTER_CHECK(rs.cameras.carousel_idx == 0 && spy_runtime().sync_camera_stream_calls == 0);
  reset_test_spies();
  spy_ui_bridge().touch_active_override = false;
  camera_supervisor_controller().step_250ms(dwell_due_ms);
  LATTER_CHECK(rs.cameras.carousel_idx == 1 && spy_runtime().sync_camera_stream_calls == 1);

  // 5. Floating Music Volume HUD popover permits bottom-edge swipe-up-to-Home while modal states block it
  rs.nav.gui_page = PageId::MUSIC;
  rs.music.view = MusicView::TRACK;
  rs.music.drilldown = MusicDrilldown::NONE;
  rs.music.takeover = MusicTakeover::VOLUME;
  rs.music.takeover_interacted_ms = t;
  LATTER_CHECK(can_go_home(rs));
  for (MusicTakeover mt : {MusicTakeover::SCRUB, MusicTakeover::ACTION_SHEET}) {
    rs.music.takeover = mt;
    LATTER_CHECK(!can_go_home(rs));
  }
  rs.music.takeover = MusicTakeover::NONE;
  rs.music.view = MusicView::SPEAKERS;
  LATTER_CHECK(!can_go_home(rs));

  rs.music.view = MusicView::TRACK;
  rs.music.takeover = MusicTakeover::VOLUME;
  rs.music.takeover_interacted_ms = t + 50U;
  t += 100U;
  render_active_hit_frame(fix, t);
  const int sw_x1 = std::min(SCREEN_W - 8, SCREEN_CX + 32);
  eng.on_touch_down(SCREEN_CX, SCREEN_H - 6, t);
  eng.on_touch_move((SCREEN_CX + sw_x1) / 2, (SCREEN_H * 3) / 4, t + 80U);
  eng.on_touch_move(sw_x1, SCREEN_H / 2, t + 160U);
  eng.on_touch_up(t + 180U);
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME && rs.music.takeover == MusicTakeover::NONE);

  prefs = PersistedDevicePrefs{};
  reset_runtime_state();
}

void test_wave4_lifecycle_and_dirty_sig() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};
  auto &eng = touch_engine();
  eng.runtime().panel_is_on = true;

  // 1. A5: Leaving Tools::FLASHLIGHT clears tools_subpage BEFORE sync_display_brightness()
  int bri_subpage_at_call = -1;
  reset_test_spies();
  spy_runtime().on_sync_display_brightness = [&]() {
    bri_subpage_at_call = runtime_state().nav.tools_subpage;
  };

  rs.nav.gui_page = PageId::TOOLS;
  rs.nav.tools_subpage = ToolsSubpage::FLASHLIGHT;
  eng.navigate_home(1000U);
  LATTER_CHECK(bri_subpage_at_call == 0 && rs.nav.gui_page == PageId::HOME);

  rs.nav.gui_page = PageId::TOOLS;
  rs.nav.tools_subpage = ToolsSubpage::LEVEL;
  eng.navigate_home(2000U);
  LATTER_CHECK(spy_runtime().apply_power_policy_calls >= 1 && rs.nav.gui_page == PageId::HOME);

  // 2. A5: Mid-game evict_heavy_psram_caches() must NOT drop an active game's arena
  auto &fix = shared_ui_fixture();
  rs.nav.gui_page = PageId::GAMES;
  rs.nav.active_game = GameId::BRICKS;
  fix.ctx.now_ms = 3000U;
  render_active_page(fix.surf, fix.ctx);
  evict_heavy_psram_caches();
  LATTER_CHECK(rs.nav.active_game == GameId::BRICKS);
  eng.navigate_home(3500U);
  LATTER_CHECK(rs.nav.active_game == 0);

  // 3. B2: ShortcutConfirmState auto-dismisses after 10 s and scrub_security_modals clears it immediately
  {
    auto &sc = shortcut_confirm_state();
    sc = ShortcutConfirmState{};
    sc.open = true;
    sc.title = "Unlock Front Door";
    sc.opened_ms = 5000U;
    eng.tick(14999U);
    LATTER_CHECK(sc.open);
    eng.tick(15001U);
    LATTER_CHECK(!sc.open);

    sc.open = true;
    sc.opened_ms = 20000U;
    eng.scrub_security_modals(false);
    LATTER_CHECK(!sc.open);
  }

  // 4. A9: compute_idle_state_signature() reflects HOME Calendar & Media mutations
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  calendar_state().rev = 1U;
  media_state().playing = false;
  media_state().title = "Track A";
  const uint32_t sig0 = compute_idle_state_signature(fix.ctx);
  calendar_state().rev = 2U;
  const uint32_t sig1 = compute_idle_state_signature(fix.ctx);
  LATTER_CHECK(sig1 != sig0);
  media_state().playing = true;
  media_state().title = "Track B";
  const uint32_t sig2 = compute_idle_state_signature(fix.ctx);
  LATTER_CHECK(sig2 != sig1);

  reset_test_spies();
  prefs = PersistedDevicePrefs{};
  reset_runtime_state();
}

void test_d139_thumb_roll_capture_and_dense_row_halos() {
  using namespace latter_ui;
  using namespace latter_core;

  auto &fix = shared_ui_fixture();
  reset_runtime_state();
  reset_test_spies();
  touch_router() = TouchRouter{};

  auto &eng = touch_engine();
  eng.runtime() = UiTouchRuntime{};
  eng.runtime().panel_is_on = true;

  ScopedRpcOutbox rpc{};
  link_state().ha_connected = true;

  auto &rs = runtime_state();
  auto &ms = media_state();
  ms = MediaState{};
  ms.playing = true;
  ms.state = "playing";
  ms.title = "Nightcall";
  ms.artist = "Kavinsky";
  ms.active_speaker = "media_player.office";
  ms.speaker_name = "Office";
  ms.duration = 258.0f;
  ms.position = 40.0f;
  ms.position_updated_ms = 20000U;

  rs.nav.gui_page = PageId::MUSIC;
  rs.music.view = MusicView::NOW_PLAYING;
  rs.music.drilldown = MusicDrilldown::NONE;
  rs.music.takeover = MusicTakeover::NONE;
  rs.music.hud_active = true;
  rs.music.hud_timer = 20000U;
  render_active_hit_frame(fix, 20000U);

  const HitRegion *next_r = frame_hits().find_by_id(WidgetId::MUSIC_NEXT_BTN);
  const HitRegion *play_r = frame_hits().find_by_id(WidgetId::MUSIC_PLAY_PAUSE);
  LATTER_CHECK(next_r != nullptr && play_r != nullptr);

  const auto &ly = layout();
  // 1. Monotonic thumb roll past tap_max() (3.2 mm, 170 ms) onto empty art space inside 1.5 mm halo -> fires Next
  {
    const int sx = next_r->cx() + std::max(2, next_r->radius() / 4);
    const int sy = next_r->cy() + std::max(2, next_r->radius() / 3);
    const int roll_dx = std::min(ly.mm_to_px(3.2f), std::max(ly.tap_max() + 2, (SCREEN_W - 4) - sx));
    const int ex = std::min(SCREEN_W - 2, sx + roll_dx);
    const int ey = std::max(2, sy - std::max(2, ly.mm_to_px(1.2f)));
    LATTER_CHECK(roll_dx > ly.tap_max());

    eng.on_touch_down(sx, sy, 21000U);
    eng.on_touch_move((sx + ex) / 2, (sy + ey) / 2, 21080U);
    eng.on_touch_move(ex, ey, 21160U);
    eng.on_touch_up(21170U);
    LATTER_CHECK(rpc.contains("\"command\":\"next\""));
    rpc.clear();
  }

  // 2. Aborted out-and-back swipe on the same button must STILL be rejected (D-049 preserved)
  {
    const int sx = next_r->cx();
    const int sy = next_r->cy();
    eng.on_touch_down(sx, sy, 22000U);
    eng.on_touch_move(std::min(SCREEN_W - 2, sx + ly.mm_to_px(3.0f)), sy, 22090U);
    eng.on_touch_move(sx + std::max(1, ly.mm_to_px(0.3f)), sy, 22170U);
    eng.on_touch_up(22180U);
    LATTER_CHECK(!rpc.contains("\"command\":\"next\""));
    rpc.clear();
  }

  // 3. Cross-button roll (start on MUSIC_NEXT_BTN, release on MUSIC_PLAY_PAUSE) must NOT fire either button
  {
    reset_test_spies();
    const int sx = next_r->x0 + 2;
    const int sy = next_r->cy();
    const int ex = play_r->x1 - 2;
    eng.on_touch_down(sx, sy, 23000U);
    eng.on_touch_move((sx + ex) / 2, sy, 23080U);
    eng.on_touch_move(ex, play_r->cy(), 23150U);
    eng.on_touch_up(23160U);
    LATTER_CHECK(!rpc.contains("\"command\":\"next\"") && spy_runtime().toggle_ha_music_calls == 0);
    rpc.clear();
  }

  // 4. Dense list-row 5.5 mm Pass-2 hit_pad halos (MusicListRowGeom & ui::list_row)
  {
    frame_hits().clear();
    const int rows = std::clamp(ly.list_rows, 4, kMaxListSlots);
    const int top = ly.hdr_y + dp_px(30);
    const int bot = ly.back_y - dp_px(18);
    const int rh = ly.list_h;
    int last_pad = 0;
    for (int i = 0; i < rows; ++i) {
      int rpad = 0;
      const int ry = ui::compute_packed_list_row_y(i, rows, rh, top, bot, &rpad);
      ui::ListRowSplitSpec sp{};
      sp.row_hit_pad = rpad;
      ui::list_row(fix.surf, SCREEN_CX, ry, ly.list_card_w, rh,
                   "Row", nullptr, kPalBg, kPalWhite, kPalWhite, kPalSlate,
                   fix.ctx.font_small, WidgetId::LIST_ROW, kHitTap,
                   static_cast<int16_t>(i), nullptr, nullptr, kPalWhite,
                   static_cast<int8_t>(i), &sp);
      if (i == rows - 1) last_pad = rpad;
    }
    const HitRegion *last_reg = frame_hits().find_by_slot_part(
        WidgetId::LIST_ROW, static_cast<int8_t>(rows - 1));
    LATTER_CHECK(last_reg != nullptr);
    if (rh < ly.min_row_hit_px() && last_pad > 0) {
      const HitRegion *halo_hit = frame_hits().hit_test(last_reg->cx(), last_reg->y1 + 1, kHitTap);
      LATTER_CHECK(halo_hit != nullptr &&
                   halo_hit->widget_id == WidgetId::LIST_ROW &&
                   halo_hit->slot_idx == static_cast<int8_t>(rows - 1));
    }

    frame_hits().clear();
    ui::list_row(fix.surf, SCREEN_CX, SCREEN_CY, ly.list_card_w, rh,
                 "Playlist Row", nullptr, kPalBg, kPalWhite, kPalWhite, kPalSlate,
                 fix.ctx.font_small, WidgetId::LIST_ROW, kHitTap, 0,
                 nullptr, nullptr, kPalWhite, 0);
    const HitRegion *ui_reg = frame_hits().find_by_slot_part(WidgetId::LIST_ROW, 0);
    LATTER_CHECK(ui_reg != nullptr);
    const int want_pad = std::clamp((ly.min_row_hit_px() - std::max(28, rh) + 1) / 2, 0, std::max(0, dp_px(6)));
    LATTER_CHECK(ui_reg->hit_pad == want_pad);
    if (want_pad > 0) {
      const HitRegion *ui_halo = frame_hits().hit_test(SCREEN_CX, ui_reg->y1 + 1, kHitTap);
      LATTER_CHECK(ui_halo != nullptr && ui_halo->widget_id == WidgetId::LIST_ROW);
    }
  }

  // 5. Quick Actions Bento thumb-roll recovery & QUICK_HIBERNATE_BTN exclusion (FW-04 / FW-24)
  {
    rs.nav.quick_actions_open = true;
    fix.ctx.now_ms = 21000U;
    fix.prime_full_frame(PageId::MUSIC);
    SystemTakeoverState qa_st = SystemTakeoverState::from_context(fix.ctx);
    qa_st.quick_actions_open = true;
    qa_st.panel_is_on = true;
    render_quick_actions_overlay(fix.surf, fix.ctx, qa_st);

    const HitRegion *dnd_r = frame_hits().find_by_id(WidgetId::QUICK_DND_TOGGLE);
    LATTER_CHECK(dnd_r != nullptr);
    const bool was_dnd = persisted_prefs().do_not_disturb;
    drag_points(eng, dnd_r->cx(), dnd_r->y1,
                dnd_r->cx(), std::min(SCREEN_H - 1, dnd_r->y1 + dnd_r->hit_pad + 3),
                21010U, 20U, 50U);
    LATTER_CHECK(persisted_prefs().do_not_disturb == !was_dnd);

    if (const HitRegion *hib_r = frame_hits().find_by_id(WidgetId::QUICK_HIBERNATE_BTN); hib_r != nullptr) {
      LATTER_CHECK((hib_r->flags & kHitTap) == 0U && (hib_r->flags & kHitHorizSlider) != 0U);
    }
    rs.nav.clear_quick_actions();
  }

  reset_test_spies();
  reset_runtime_state();
}

void test_phase3_multitouch_frame_and_pinch_suppression() {
  using namespace latter_ui;
  using namespace latter_core;

  auto &fix = shared_ui_fixture();
  reset_runtime_state();
  reset_test_spies();
  touch_router() = TouchRouter{};
  touch_gesture() = TouchGestureState{};

  auto &eng = touch_engine();
  eng.runtime() = UiTouchRuntime{};
  eng.runtime().panel_is_on = true;

  ScopedRpcOutbox rpc{};
  link_state().ha_connected = true;

  auto &rs = runtime_state();
  auto &ms = media_state();
  ms = MediaState{};
  ms.playing = true;
  ms.state = "playing";
  ms.title = "Starlight";
  ms.artist = "Muse";
  ms.active_speaker = "media_player.studio";
  ms.speaker_name = "Studio";
  ms.duration = 240.0f;
  ms.position = 30.0f;
  ms.position_updated_ms = 25000U;

  rs.music.view = MusicView::NOW_PLAYING;
  rs.music.drilldown = MusicDrilldown::NONE;
  rs.music.takeover = MusicTakeover::NONE;
  rs.music.hud_active = true;
  rs.music.hud_timer = 25000U;
  fix.ctx.now_ms = 25000U;
  fix.render_page_full(PageId::MUSIC);

  const HitRegion *next_r = frame_hits().find_by_id(WidgetId::MUSIC_NEXT_BTN);
  const HitRegion *play_r = frame_hits().find_by_id(WidgetId::MUSIC_PLAY_PAUSE);
  LATTER_CHECK(next_r != nullptr && play_r != nullptr);

  // 1. Single-finger TouchFrame press -> slight move -> release routes identically to on_touch_down/move/up
  rpc.clear();
  eng.on_touch_frame(make_touch_frame(
      26000U, {{0U, static_cast<int16_t>(next_r->cx()), static_cast<int16_t>(next_r->cy()), true}}));
  LATTER_CHECK(touch_gesture().active && touch_gesture().active_points == 1U && !touch_gesture().pinch_active);
  eng.on_touch_frame(make_touch_frame(
      26020U, {{0U, static_cast<int16_t>(next_r->cx() + 1), static_cast<int16_t>(next_r->cy()), true}}));
  LATTER_CHECK(touch_gesture().active && touch_gesture().active_points == 1U);
  eng.on_touch_frame(make_touch_frame(26040U, {}));
  LATTER_CHECK(!touch_gesture().active && touch_gesture().active_points == 0U);
  LATTER_CHECK(rpc.contains("\"command\":\"next\""));
  rpc.clear();

  // 2. Physical contact-edge rejection hold safety on screen-off with tap_to_wake == Disabled
  {
    persisted_prefs().tap_to_wake = static_cast<uint8_t>(find_pref_option_index(kPrefOptsTapToWake, "disabled"));
    rs.nav.display_power_state = 2;
    eng.runtime().panel_is_on = false;
    reset_test_spies();
    spy_runtime().panel_on = false;

    eng.on_touch_frame(make_touch_frame(
        30000U, {{0U, static_cast<int16_t>(SCREEN_CX), static_cast<int16_t>(SCREEN_CY), true}}));
    LATTER_CHECK(!touch_gesture().active && touch_gesture().active_points == 1U);
    LATTER_CHECK(spy_runtime().wake_to_active_calls == 0);

    rs.nav.display_power_state = 0;
    eng.runtime().panel_is_on = true;
    spy_runtime().panel_on = true;
    for (uint32_t t = 30020U; t <= 30060U; t += 20U) {
      eng.on_touch_frame(make_touch_frame(
          t, {{0U, static_cast<int16_t>(SCREEN_CX + 2), static_cast<int16_t>(SCREEN_CY), true}}));
      LATTER_CHECK(!touch_gesture().active && touch_gesture().active_points == 1U);
    }

    eng.on_touch_frame(make_touch_frame(30080U, {}));
    LATTER_CHECK(!touch_gesture().active && touch_gesture().active_points == 0U);
    eng.on_touch_frame(make_touch_frame(
        30200U, {{0U, static_cast<int16_t>(play_r->cx()), static_cast<int16_t>(play_r->cy()), true}}));
    LATTER_CHECK(touch_gesture().active && touch_gesture().active_points == 1U);
    eng.on_touch_frame(make_touch_frame(30220U, {}));
    LATTER_CHECK(!touch_gesture().active && touch_gesture().active_points == 0U);
  }

  // 3. 2-finger pinch tracking + complete tap/long-press/swipe suppression across 1->2->1->0 transition
  {
    reset_test_spies();
    rpc.clear();
    const int16_t pcx = static_cast<int16_t>(play_r->cx());
    const int16_t pcy = static_cast<int16_t>(play_r->cy());

    eng.on_touch_frame(make_touch_frame(32000U, {{0U, pcx, pcy, true}}));
    LATTER_CHECK(touch_gesture().active && !touch_gesture().pinch_active);

    eng.on_touch_frame(make_touch_frame(32020U, {
        {0U, static_cast<int16_t>(pcx - 30), pcy, true},
        {1U, static_cast<int16_t>(pcx + 30), pcy, true},
    }));
    LATTER_CHECK(touch_gesture().pinch_active && touch_gesture().active_points == 2U);
    LATTER_CHECK(std::fabs(touch_gesture().pinch_scale - 1.0f) < 0.01f);
    LATTER_CHECK(touch_gesture().pinch_cx == pcx && touch_gesture().pinch_cy == pcy);
    LATTER_CHECK(touch_gesture().tap_cancelled && !touch_gesture().long_press_armed);

    eng.on_touch_frame(make_touch_frame(32060U, {
        {0U, static_cast<int16_t>(pcx - 60), static_cast<int16_t>(pcy + 10), true},
        {1U, static_cast<int16_t>(pcx + 60), static_cast<int16_t>(pcy + 10), true},
    }));
    LATTER_CHECK(touch_gesture().pinch_active && std::fabs(touch_gesture().pinch_scale - 2.0f) < 0.05f);
    LATTER_CHECK(touch_gesture().pinch_cx == pcx && touch_gesture().pinch_cy == pcy + 10);

    eng.on_touch_frame(make_touch_frame(
        32100U, {{0U, static_cast<int16_t>(pcx - 60), static_cast<int16_t>(pcy + 10), true}}));
    LATTER_CHECK(!touch_gesture().pinch_active && touch_gesture().active_points == 1U);
    LATTER_CHECK(touch_gesture().multitouch_session && touch_gesture().tap_cancelled &&
                 !touch_gesture().swipe_committed);

    eng.on_touch_frame(make_touch_frame(32140U, {}));
    LATTER_CHECK(!touch_gesture().active && touch_gesture().active_points == 0U && !touch_gesture().pinch_active);
    LATTER_CHECK(spy_runtime().toggle_ha_music_calls == 0 && rpc.empty());
  }

  reset_test_spies();
  touch_gesture() = TouchGestureState{};
  reset_runtime_state();
}

void test_phase4_iapp_polymorphism_pinch_and_buttons() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  reset_test_spies();
  touch_gesture() = TouchGestureState{};
  touch_router() = TouchRouter{};

  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  auto &eng = touch_engine();

  LATTER_CHECK(app_module(PageId::GAMES).required_caps() == kProtoCapGames);

  // 1. CamerasAppModule::on_pinch toggles CAMERA_FRAMING (Uncropped <-> Fill) on SINGLE, ignores GRID
  {
    rs.nav.gui_page = PageId::CAMERAS;
    rs.cameras.tab = CamerasTab::SINGLE;
    rs.cameras.quick_reply_open = false;
    prefs.camera_framing = 0U;
    prefs.camera_stream_mode = 0U;
    cameras_state().camera_stream_url = "http://10.0.0.1/api/latter/camera_stream";
    reset_test_spies();

    const int16_t pcx = static_cast<int16_t>(SCREEN_W / 2);
    const int16_t pcy = static_cast<int16_t>(SCREEN_H / 2);

    // Spread dist=60 -> dist=90 (scale=1.5 >= 1.25) -> Fill (1) + immediate sync_camera_stream()
    run_pinch_gesture(eng, pcx, pcy, 30, 45, 50000U);
    LATTER_CHECK(prefs.camera_framing == 1U &&
                 spy_runtime().sync_camera_stream_calls == 1 &&
                 spy_runtime().fetch_on_demand_camera_calls == 0);
    eng.on_touch_frame(make_touch_frame(50100U, {}));

    // Squeeze in snapshot-only mode (stream_mode=2) -> Uncropped (0) + stream sync + snapshot refresh
    prefs.camera_stream_mode = 2U;
    rs.cameras.loaded_snapshot_entity = "camera.front_door";
    run_pinch_gesture(eng, pcx, pcy, 50, 30, 50200U);
    LATTER_CHECK(prefs.camera_framing == 0U &&
                 spy_runtime().sync_camera_stream_calls == 2 &&
                 spy_ui_bridge().release_camera_snapshot_art_calls == 1 &&
                 spy_runtime().fetch_on_demand_camera_calls == 1 &&
                 rs.cameras.loaded_snapshot_entity.empty());
    eng.on_touch_frame(make_touch_frame(50300U, {}));

    // GRID tab ignores pinch with zero stream or snapshot calls
    rs.cameras.tab = CamerasTab::GRID;
    run_pinch_gesture(eng, pcx, pcy, 30, 60, 50400U);
    LATTER_CHECK(prefs.camera_framing == 0U &&
                 spy_runtime().sync_camera_stream_calls == 2 &&
                 spy_runtime().fetch_on_demand_camera_calls == 1);
    eng.on_touch_frame(make_touch_frame(50500U, {}));
  }

  // 2. Hardware button dispatch through IUiBridge -> active_app_module().on_hardware_button()
  {
    rs.nav.gui_page = PageId::GAMES;
    rs.nav.active_game = 0;
    rs.nav.game_btn_pressed = false;
    LATTER_CHECK(!ui_bridge().on_hardware_button(HardwareButtonKind::Action, 60000U));
    LATTER_CHECK(!rs.nav.game_btn_pressed);

    rs.nav.active_game = GameId::BRICKS;
    LATTER_CHECK(ui_bridge().on_hardware_button(HardwareButtonKind::Action, 60050U));
    LATTER_CHECK(rs.nav.game_btn_pressed);

    evict_all_app_psram_caches();
    LATTER_CHECK(rs.nav.active_game == GameId::BRICKS);
    rs.nav.active_game = 0;
    evict_all_app_psram_caches();

    rs.nav.gui_page = PageId::TIME;
    rs.nav.time_subpage = TimeSubpage::STOPWATCH;
    rs.stopwatch = StopwatchRuntimeState{};
    LATTER_CHECK(ui_bridge().on_hardware_button(HardwareButtonKind::CrownShort, 61000U));
    LATTER_CHECK(rs.stopwatch.running && !rs.stopwatch.started_in_analog);
    LATTER_CHECK(ui_bridge().on_hardware_button(HardwareButtonKind::CrownShort, 61500U));
    LATTER_CHECK(!rs.stopwatch.running && rs.stopwatch.elapsed_ms == 500U);

    rs.nav.gui_page = PageId::TOOLS;
    rs.nav.tools_subpage = ToolsSubpage::STOPWATCH;
    rs.stopwatch = StopwatchRuntimeState{};
    const bool tools_handled = ui_bridge().on_hardware_button(HardwareButtonKind::CrownShort, 62000U);
    LATTER_CHECK(tools_handled && rs.stopwatch.running && rs.stopwatch.started_in_analog);
  }

  // 3. notify_active_app_transition() & slot_rev_for() invalidation on Area state_rev
  notify_active_app_transition(PageId::HOME, PageId::AREA, 63000U);
  auto &fix = shared_ui_fixture();
  rs.nav.gui_page = PageId::AREA;
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  rs.area.browse_mode = "entities";
  const uint32_t rev0 = app_module(PageId::AREA).state_rev(fix.ctx);
  ++rs.slot_rev_for(latter_rpc::SlotChannel::AREA_ENTITIES);
  LATTER_CHECK(rev0 != app_module(PageId::AREA).state_rev(fix.ctx));

  reset_test_spies();
  touch_gesture() = TouchGestureState{};
  reset_runtime_state();
}

void test_doorbell_alert_dismiss_grace_and_explicit_pill() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Wrap-safe arrival grace & cold-audio snapshot fetch deferral helpers
  LATTER_CHECK(!alert_dismiss_grace_active(1000U, 0U));
  LATTER_CHECK(alert_dismiss_grace_active(1000U, 1000U));
  LATTER_CHECK(alert_dismiss_grace_active(1749U, 1000U));
  LATTER_CHECK(!alert_dismiss_grace_active(1750U, 1000U));
  LATTER_CHECK(alert_dismiss_grace_active(995U, 1000U));
  LATTER_CHECK(alert_dismiss_grace_active(200U, 0xFFFFFE00U));
  LATTER_CHECK(!alert_dismiss_grace_active(400U, 0xFFFFFE00U));

  LATTER_CHECK(!alert_snapshot_fetch_should_defer(false, false, 1080U, 1000U));
  LATTER_CHECK(alert_snapshot_fetch_should_defer(true, false, 1080U, 1000U));
  LATTER_CHECK(alert_snapshot_fetch_should_defer(false, true, 1419U, 1000U));
  LATTER_CHECK(!alert_snapshot_fetch_should_defer(true, true, 1420U, 1000U));
  LATTER_CHECK(alert_snapshot_fetch_should_defer(true, false, 995U, 1000U));

  // 2. Path B Snapshot doorbell popup: stray touches NEVER dismiss; Dismiss requires >= 750ms; Answer works immediately
  {
    reset_runtime_state();
    reset_test_spies();
    auto &rs = runtime_state();
    auto &eng = touch_engine();
    eng.runtime().panel_is_on = true;
    rs.nav.display_power_state = 0;
    rs.nav.gui_page = PageId::HOME;
    cameras_state().records = {
        CameraRecord{"camera.front_door", "Front Door", "entry",
                     static_cast<uint16_t>(kCamCapAudio | kCamCapTalkback | kCamCapDoorbell), ""},
    };
    const char *cam_url = "http://10.0.20.10/api/latter/camera/test?entity_id=camera.front_door";
    bool act = false;
    LATTER_CHECK(trigger_alert_banner(
        "Doorbell Ringing", "Visitor at Front Door", "critical", 20, cam_url,
        10, 10000U, false, rs.alert, "camera.front_door", true, &act));
    LATTER_CHECK(act && rs.alert.active && !rs.cameras.doorbell_live_popup_active);

    frame_hits().clear();
    frame_hits().add_centered_rect(120, SCREEN_H - 46, 100, 40, WidgetId::NOTIF_ANSWER_BTN, kHitTap, 0);
    frame_hits().add_centered_rect(SCREEN_W - 80, SCREEN_H - 46, 100, 40, WidgetId::NOTIF_DISMISS_BTN, kHitTap, 0);

    for (uint32_t stray_ts : {10150U, 12000U}) {
      tap_point(eng, 6, 6, stray_ts, 30U);
      LATTER_CHECK(rs.alert.active && spy_runtime().dismiss_notification_calls == 0);
    }

    tap_point(eng, SCREEN_W - 80, SCREEN_H - 46, 10500U, 30U);
    LATTER_CHECK(rs.alert.active && spy_runtime().dismiss_notification_calls == 0);

    tap_point(eng, SCREEN_W - 80, SCREEN_H - 46, 10800U, 30U);
    LATTER_CHECK(spy_runtime().dismiss_notification_calls == 1 &&
                 spy_runtime().last_dismiss_reason == AlertDismissReason::Touch);

    reset_test_spies();
    LATTER_CHECK(trigger_alert_banner(
        "Doorbell Ringing", "Visitor at Front Door", "critical", 20, cam_url,
        11, 20000U, false, rs.alert, "camera.front_door", true, &act));
    tap_point(eng, 120, SCREEN_H - 46, 20100U, 30U);
    LATTER_CHECK(!rs.alert.active && rs.nav.gui_page == PageId::CAMERAS &&
                 rs.cameras.tab == CamerasTab::SINGLE &&
                 spy_runtime().dismiss_notification_calls == 0);
  }

  // 3. Non-camera alert card: tap-anywhere ignored during arrival grace, dismisses after grace
  {
    reset_runtime_state();
    reset_test_spies();
    auto &rs = runtime_state();
    auto &eng = touch_engine();
    eng.runtime().panel_is_on = true;
    rs.nav.display_power_state = 0;
    bool act = false;
    LATTER_CHECK(trigger_alert_banner(
        "Laundry Done", "Washer finished", "normal", 15, "", 12, 30000U,
        false, rs.alert, "", true, &act));
    frame_hits().clear();

    tap_point(eng, 20, 20, 30200U, 30U);
    LATTER_CHECK(rs.alert.active && spy_runtime().dismiss_notification_calls == 0);

    tap_point(eng, 20, 20, 30800U, 30U);
    LATTER_CHECK(spy_runtime().dismiss_notification_calls == 1 &&
                 spy_runtime().last_dismiss_reason == AlertDismissReason::Touch);
  }

  // 4. H-6: multi-touch pinch rejected while screen is off, Quick Actions is open, or Alert active
  {
    reset_runtime_state();
    reset_test_spies();
    auto &rs = runtime_state();
    auto &prefs = persisted_prefs();
    auto &eng = touch_engine();
    eng.runtime().panel_is_on = true;
    rs.nav.gui_page = PageId::CAMERAS;
    rs.cameras.tab = CamerasTab::SINGLE;
    prefs.camera_framing = 0U;

    auto send_blocked_pinch = [&](uint32_t t0) {
      run_pinch_gesture(eng, 130, 120, 30, 90, t0 - 20U, /*single_finger_lead=*/false);
      eng.on_touch_frame(make_touch_frame(t0 + 80U, {}));
      LATTER_CHECK(prefs.camera_framing == 0U && spy_runtime().sync_camera_stream_calls == 0);
    };

    rs.nav.display_power_state = 2;
    send_blocked_pinch(40000U);

    rs.nav.display_power_state = 0;
    rs.nav.quick_actions_open = true;
    send_blocked_pinch(41000U);
    rs.nav.quick_actions_open = false;

    rs.alert.active = true;
    rs.alert.start_ms = 41500U;
    send_blocked_pinch(42000U);
    rs.alert.active = false;
  }

  // 5. H-7: backing out of Cameras Quick Reply must call sync_camera_stream() to restart MJPEG
  {
    reset_runtime_state();
    reset_test_spies();
    auto &rs = runtime_state();
    auto &eng = touch_engine();
    eng.runtime().panel_is_on = true;
    rs.nav.display_power_state = 0;
    rs.nav.gui_page = PageId::CAMERAS;
    rs.cameras.tab = CamerasTab::SINGLE;
    rs.cameras.quick_reply_open = true;
    frame_hits().clear_for_new_frame();
    frame_hits().add_centered_rect(SCREEN_CX, layout().back_y, 120, 44, WidgetId::BACK_BUTTON, kHitTap);

    tap_point(eng, SCREEN_CX, layout().back_y, 50000U, 40U);
    LATTER_CHECK(!rs.cameras.quick_reply_open && spy_runtime().sync_camera_stream_calls == 1);
  }

  reset_test_spies();
  touch_gesture() = TouchGestureState{};
  reset_runtime_state();
}

void test_settings_access_policy_remote_eviction_and_hit_overflow() {
  using namespace latter_core;
  using namespace latter_ui;

  // 1. Settings access policy: StudioOnly routes to SYSTEM_INFO; RequirePin unlocks on settings_unlock:ok
  {
    reset_runtime_state();
    reset_all_proto_rev_guards();
    auto &rs = runtime_state();
    auto &eng = touch_engine();
    auto &p = persisted_prefs();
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

  // 2. TouchGestureEngine::navigate_home reconciles held empty remote slots & navigate_route("app:remote")
  {
    reset_runtime_state();
    reset_all_proto_rev_guards();
    ScopedRpcOutbox rpc{};
    link_state().ha_connected = true;

    auto &rs = runtime_state();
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
    proto_domain_reducer().reduce("remote_live", 5000U);
    LATTER_CHECK(has_any_configured_remote() && remote_active_slot() == 1);

    LATTER_CHECK(parse_proto_remote_catalog_payload(build_proto_json_packet(
        10, 2, R"({"chunk_index":0,"chunk_count":1,"total_count":0,"slots_meta":[]})")));
    LATTER_CHECK(parse_proto_remote_live_payload(build_proto_kv_packet(
        10, 2,
        {{"catalog_rev", "2"},
         {"active_slot", "1"},
         {"configured_count", "0"},
         {"slot_states", ""},
         {"session_active", "0"}})));
    proto_domain_reducer().reduce("remote_live", 6000U);
    LATTER_CHECK(has_any_configured_remote());

    auto &eng = touch_engine();
    reset_test_spies();
    spy_runtime().on_publish_display_state = []() {
      (void)publish_display_state_if_changed(true, 12);
    };
    eng.navigate_home(7000U);
    LATTER_CHECK(rs.nav.gui_page == PageId::HOME && !has_any_configured_remote());
    LATTER_CHECK(spy_runtime().publish_display_state_calls == 1);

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
    LATTER_CHECK(rs.nav.gui_page == PageId::REMOTE && spy_runtime().publish_display_state_calls == 1);

    reset_test_spies();
    reset_runtime_state();
  }

  // 3. FrameHitTable::dropped_max tracks high-water overflow across frames (kMaxRegions == 192)
  {
    static_assert(FrameHitTable::kMaxRegions == 192, "FrameHitTable::kMaxRegions must be 192");
    FrameHitTable ht{};
    ht.clear();
    for (int i = 0; i < FrameHitTable::kMaxRegions + 3; ++i) {
      ht.add_rect(i, 0, 2, 2, static_cast<uint16_t>(100 + i), kHitTap, 0);
    }
    LATTER_CHECK(ht.dropped_count == 3U && ht.dropped_max == 3U);
    ht.clear();
    LATTER_CHECK(ht.dropped_count == 0U && ht.dropped_max == 3U);

    ht.add_rect(10, 10, 60, 40, WidgetId::TILE_GRID_CARD, kHitTap, 3, 0, 3, WidgetPart::Primary);
    ht.add_rect(14, 14, 18, 18, WidgetId::TILE_GRID_CARD, kHitTap, 3, 0, 3, WidgetPart::Medallion);
    ht.add_rect(36, 14, 18, 18, WidgetId::TILE_GRID_CARD, kHitTap, 3, 0, 3, WidgetPart::Increment);
    ht.add_rect(12, 34, 52, 12, WidgetId::TILE_GRID_CARD, kHitTap | kHitHorizSlider, 3, 0, 3,
                WidgetPart::Slider);
    LATTER_CHECK(ht.find_by_slot_part(WidgetId::TILE_GRID_CARD, 3, WidgetPart::Medallion) != nullptr);
    LATTER_CHECK(ht.find_by_slot_part(WidgetId::TILE_GRID_CARD, 3, WidgetPart::Increment) != nullptr);
    LATTER_CHECK(ht.find_by_slot_part(WidgetId::TILE_GRID_CARD, 3, WidgetPart::Slider) != nullptr);
    LATTER_CHECK(ht.find_by_slot_part(WidgetId::TILE_GRID_CARD, 4, WidgetPart::Medallion) == nullptr);
  }

  // 4. Horizontal slider thumb-capture arbitration (slider_capture_wid) & 2->1 finger pan continuation
  {
    reset_runtime_state();
    reset_test_spies();
    touch_gesture() = TouchGestureState{};
    auto &rs = runtime_state();
    auto &eng = touch_engine();

    rs.nav.gui_page = PageId::MUSIC;
    rs.music.view = MusicView::NOW_PLAYING;
    rs.music.hud_active = true;
    frame_hits().clear();
    const int sl_cx = SCREEN_CX;
    const int sl_cy = SCREEN_CY;
    frame_hits().add_centered_rect(
        sl_cx, sl_cy, 160, 28, WidgetId::MUSIC_SCRUB_BAR,
        kHitTap | kHitHorizSlider, 0, 0, 0, WidgetPart::Slider);
    eng.on_touch_down(sl_cx - 40, sl_cy, 70000U);
    LATTER_CHECK(touch_gesture().slider_capture_wid == WidgetId::MUSIC_SCRUB_BAR);
    eng.on_touch_move(sl_cx + 35, sl_cy + 45, 70030U);
    LATTER_CHECK(touch_gesture().axis_lock == GestureAxisLock::Slider && !touch_gesture().swipe_committed);
    eng.on_touch_up(70060U);
    LATTER_CHECK(touch_gesture().slider_capture_wid == 0U);

    rs.nav.gui_page = PageId::HOME;
    const int16_t pcx = static_cast<int16_t>(SCREEN_CX);
    const int16_t pcy = static_cast<int16_t>(SCREEN_CY);
    eng.on_touch_frame(make_touch_frame(80000U, {
        {0U, static_cast<int16_t>(pcx - 30), pcy, true},
        {1U, static_cast<int16_t>(pcx + 30), pcy, true},
    }));
    eng.on_touch_frame(make_touch_frame(80030U, {
        {0U, static_cast<int16_t>(pcx - 50), static_cast<int16_t>(pcy + 6), true},
        {1U, static_cast<int16_t>(pcx + 70), static_cast<int16_t>(pcy + 6), true},
    }));
    LATTER_CHECK(std::fabs(touch_gesture().pinch_scale - 2.0f) < 0.05f);
    LATTER_CHECK(touch_gesture().pinch_pan_dx == 10 && touch_gesture().pinch_pan_dy == 6);

    eng.on_touch_frame(make_touch_frame(
        80060U, {{0U, static_cast<int16_t>(pcx - 50), static_cast<int16_t>(pcy + 6), true}}));
    LATTER_CHECK(touch_gesture().multitouch_session && touch_gesture().active_points == 1U);
    LATTER_CHECK(std::fabs(touch_gesture().pinch_scale - 2.0f) < 0.05f);
    LATTER_CHECK(touch_gesture().pinch_pan_dx == 10 && touch_gesture().pinch_pan_dy == 6);

    eng.on_touch_frame(make_touch_frame(
        80090U, {{0U, static_cast<int16_t>(pcx - 74), static_cast<int16_t>(pcy + 20), true}}));
    LATTER_CHECK(std::fabs(touch_gesture().pinch_scale - 2.0f) < 0.05f);
    LATTER_CHECK(touch_gesture().pinch_pan_dx == -14 && touch_gesture().pinch_pan_dy == 20);
    LATTER_CHECK(!touch_gesture().swipe_committed);

    eng.on_touch_frame(make_touch_frame(80120U, {}));
    LATTER_CHECK(!touch_gesture().multitouch_session && !touch_gesture().active);

    touch_gesture() = TouchGestureState{};
    reset_runtime_state();
  }
}

}  // namespace

void run_touch_engine_tests() {
  test_touch_hal_kinematic_gestures_and_d049_d050();
  test_quick_actions_d074();
  test_time_app_world_clocks_alarms_and_horology();
  test_live_touch_engine_end_to_end_5geom();
  test_rotary_navigation_and_glass_style_display_setting();
  test_area_media_player_switches_active_speaker();
  test_home_screen_customizability_and_settings();
  test_phase1_touch_unification_and_bugfixes();
  test_area_light_inspector_color_sync_and_wheel_dispatch();
  test_remote_overhaul_m3_touch_and_mode_bar();
  test_music_assistant_audit_behaviors();
  test_cameras_overhaul_d097();
  test_app_architecture_unification_d101();
  test_security_touch_and_compositor();
  test_d122_home_swipe_reliability();
  test_d123_cameras_swipe_and_video_holdoff();
  test_wave4_lifecycle_and_dirty_sig();
  test_d139_thumb_roll_capture_and_dense_row_halos();
  test_phase3_multitouch_frame_and_pinch_suppression();
  test_phase4_iapp_polymorphism_pinch_and_buttons();
  test_doorbell_alert_dismiss_grace_and_explicit_pill();
  test_settings_access_policy_remote_eviction_and_hit_overflow();
}

}  // namespace latter_test
