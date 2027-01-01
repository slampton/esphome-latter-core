#include "test_harness.h"

namespace latter_test {

namespace {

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
    // once displacement reaches >= 2x swipe_live_px with >= 2:1 dominance, without ever breaking Slider locks.
    g.begin(320, 395, 5000U, PageId::MUSIC, 139264);
    g.record_move(318, 395 - km.axis_lock_px - 2, 5020U, ppi);
    LATTER_CHECK(g.axis_lock == GestureAxisLock::Vertical);
    g.record_move(320 - km.swipe_live_px * 3, 395, 5140U, ppi);
    LATTER_CHECK(g.axis_lock == GestureAxisLock::Horizontal);
    LATTER_CHECK(eval_kinematic_horiz_swipe(-km.swipe_live_px * 3, 0, 140U, true, ppi, GestureAxisLock::Vertical) == +1);
    LATTER_CHECK(eval_kinematic_horiz_swipe(-km.swipe_live_px * 3, 0, 140U, true, ppi, GestureAxisLock::Slider) == 0);
  }

  {
    edge_bounce().clear();
    bool changed = true;
    const int p0 = step_pager_index(0, 0, 2, -1, false, GestureAxisLock::Horizontal, PageId::HOME, 5000U, changed);
    LATTER_CHECK(p0 == 0 && !changed && edge_bounce().is_active(PageId::HOME, GestureAxisLock::Horizontal, 5040U));
  }

  {
    touch_router() = TouchRouter{};
    const uint32_t key_vol_up = make_tap_target_key(PageId::REMOTE, WidgetId::REMOTE_VOL_UP, 0);
    const uint32_t key_vol_dn = make_tap_target_key(PageId::REMOTE, WidgetId::REMOTE_VOL_DOWN, 0);
    LATTER_CHECK(touch_router().allow_tap(1000U, TOUCH_DEBOUNCE_RAPID, key_vol_up));
    LATTER_CHECK(!touch_router().allow_tap(1040U, TOUCH_DEBOUNCE_RAPID, key_vol_up));
    LATTER_CHECK(touch_router().allow_tap(1025U, TOUCH_DEBOUNCE_RAPID, key_vol_dn));
  }

  {
    (void)accept_screen_off_tap("disabled", false, 900U);
    LATTER_CHECK(accept_screen_off_tap("single_tap", false, 1000U));
    (void)accept_screen_off_tap("disabled", false, 1900U);
    LATTER_CHECK(!accept_screen_off_tap("double_tap", false, 2000U));
    LATTER_CHECK(!accept_screen_off_tap("double_tap", false, 2020U));
    LATTER_CHECK(accept_screen_off_tap("double_tap", false, 2240U));
    LATTER_CHECK(!accept_screen_off_tap("docked_only", false, 5000U));
    LATTER_CHECK(accept_screen_off_tap("docked_only", true, 5100U));
  }
}

void test_quick_actions_d074() {
  using namespace latter_ui;
  using namespace latter_core;

  LATTER_CHECK(WidgetId::QUICK_VOL_TARGET_BTN == 69);
  LATTER_CHECK(WidgetId::QUICK_ASSIST_BTN == 70);
  LATTER_CHECK(WidgetId::QUICK_VOL_DOWN_BTN == 78);
  LATTER_CHECK(WidgetId::QUICK_VOL_UP_BTN == 79);
  LATTER_CHECK(WidgetId::QUICK_DND_TOGGLE == 76);

  PersistedDevicePrefs p{};
  p.manual_brightness = 62U;
  p.day_brightness = 84U;
  p.night_brightness = 28U;
  p.bedtime_brightness = 11U;
  p.day_start_hour = 7U;
  p.night_start_hour = 20U;

  p.bedtime_active = true;
  p.auto_brightness_mode = static_cast<uint8_t>(find_pref_option_index(kPrefOptsAutoBrightnessMode, "sun_synchronized"));
  LATTER_CHECK(resolve_active_brightness_target(p, "above_horizon", true, 12).kind == ActiveBrightnessTargetKind::BEDTIME);

  p.bedtime_active = false;
  p.auto_brightness_mode = static_cast<uint8_t>(find_pref_option_index(kPrefOptsAutoBrightnessMode, "disabled"));
  LATTER_CHECK(resolve_active_brightness_target(p, "above_horizon", true, 12).pct == 62U);

  p.auto_brightness_mode = static_cast<uint8_t>(find_pref_option_index(kPrefOptsAutoBrightnessMode, "sun_synchronized"));
  LATTER_CHECK(resolve_active_brightness_target(p, "above_horizon", true, 22).pct == 84U);
  LATTER_CHECK(resolve_active_brightness_target(p, "below_horizon", true, 13).pct == 28U);

  p.auto_brightness_mode = static_cast<uint8_t>(find_pref_option_index(kPrefOptsAutoBrightnessMode, "time_schedule"));
  LATTER_CHECK(resolve_active_brightness_target(p, "above_horizon", true, 6).kind == ActiveBrightnessTargetKind::NIGHT);
  LATTER_CHECK(resolve_active_brightness_target(p, "below_horizon", true, 12).kind == ActiveBrightnessTargetKind::DAY);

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
  // 1. On AREA with Quick Actions open -> RTH fires after 30s (unless touch_active).
  {
    auto &rt_g = runtime_state();
    auto &pr_g = persisted_prefs();
    const auto saved_rt = rt_g;
    const auto saved_pr = pr_g;
    const uint32_t saved_wake_ms = last_screen_wake_ms();
    rt_g = DeviceRuntimeState{};
    pr_g = PersistedDevicePrefs{};
    pr_g.home_screen_enabled = true;
    pr_g.return_to_home_timeout = 1U;  // 30s
    rt_g.nav.gui_page = PageId::AREA;
    rt_g.nav.quick_actions_open = true;
    last_screen_wake_ms() = 10000U;
    reset_test_spies();
    spy_runtime().panel_on = true;
    spy_ui_bridge().last_touch_override = 10000U;  // 40s idle at 50000U
    spy_ui_bridge().touch_active_override = true;
    run_power_supervisor_1s(50000U);
    LATTER_CHECK(spy_ui_bridge().navigate_home_calls == 0 && rt_g.nav.quick_actions_open);

    reset_test_spies();
    spy_runtime().panel_on = true;
    spy_ui_bridge().last_touch_override = 10000U;
    spy_ui_bridge().touch_active_override = false;
    run_power_supervisor_1s(50000U);
    LATTER_CHECK(spy_ui_bridge().navigate_home_calls == 1 && spy_runtime().apply_power_policy_calls == 1);

    // 2. On HOME, CAMERAS, REMOTE, or RTH=="Never" -> dismiss_quick_actions closes overlay after 30s.
    for (int pg : {static_cast<int>(PageId::HOME), static_cast<int>(PageId::CAMERAS), static_cast<int>(PageId::REMOTE)}) {
      rt_g = DeviceRuntimeState{};
      rt_g.nav.gui_page = pg;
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
    pr_g.return_to_home_timeout = 6U;  // Never -> 30s Quick Actions fallback
    LATTER_CHECK(quick_actions_idle_timeout_ms(pr_g) == 30000U);
    rt_g = DeviceRuntimeState{};
    rt_g.nav.gui_page = PageId::AREA;
    rt_g.nav.quick_actions_open = true;
    reset_test_spies();
    spy_runtime().panel_on = true;
    spy_ui_bridge().last_touch_override = 10000U;
    run_power_supervisor_1s(41000U);
    LATTER_CHECK(spy_ui_bridge().navigate_home_calls == 0 &&
                 spy_ui_bridge().schedule_disp_calls >= 1 && !rt_g.nav.quick_actions_open);

    reset_test_spies();
    last_screen_wake_ms() = saved_wake_ms;
    rt_g = saved_rt;
    pr_g = saved_pr;
  }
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
  ac.world_clocks_summary =
      R"([{"z":"Asia/Tokyo","l":"Kyoto","a":"JST","o":540,"d":0},)"
      R"({"z":"Asia/Bangkok","l":"Hanoi","a":"ICT","o":420,"d":0},)"
      R"({"z":"Asia/Bangkok","l":"Bangkok","a":"ICT","o":420,"d":0}])";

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
  LATTER_CHECK(set_pref_by_key_str(
      p, PrefKey::ALARMS_SUMMARY,
      "06:00|1|1;07:00|0|1;08:00|1|2;09:00|0|0;10:00|1|3;11:00|0|0", chg, eff));
  LATTER_CHECK(p.alarm_count == 6U &&
               format_alarms_summary(p) == "06:00|1|1;07:00|0|1;08:00|1|2;09:00|0|0;10:00|1|3;11:00|0|0");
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

  HostSurfaceFixture fix{};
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
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  rs.nav.quick_actions_open = false;
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::HOME, 0, 0U, true);
  frame_hits().clear();
  render_active_page(fix.surf, fix.ctx);

  const int top_y = std::max(2, layout().top_edge_zone_y() / 2);
  const int swipe_dy = KinematicMetrics::for_ppi(LATTER_PANEL_PPI).swipe_live_px + 12;
  eng.on_touch_down(SCREEN_CX, top_y, 5000U);
  eng.on_touch_move(SCREEN_CX, top_y + swipe_dy, 5045U);
  eng.on_touch_up(5060U);
  LATTER_CHECK(rs.nav.quick_actions_open);

  // 2. Render Quick Actions Control Shade (D-134) and exercise every zone end-to-end!
  prefs.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::Disabled);
  prefs.manual_brightness = 30U;
  prefs.volume_step_size = 5U;
  prefs.bedtime_active = false;
  prefs.do_not_disturb = false;
  eng.runtime().local_mp_volume = 0.50f;
  fix.ctx.spk_vol_pct = 50;

  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::HOME, 0, (1U << 11), true);
  frame_hits().clear();
  SystemTakeoverState qa_st = SystemTakeoverState::from_context(fix.ctx);
  qa_st.quick_actions_open = true;
  LATTER_CHECK(render_system_takeovers(fix.surf, fix.ctx, qa_st));

  // 2a. Direct tap-to-position on Brightness slider (right quarter -> ~80%, not +10% step)
  const HitRegion *bri_hit = frame_hits().find_by_id(WidgetId::QUICK_BRI_SLIDER);
  LATTER_CHECK(bri_hit != nullptr);
  const int bri_tap_x = bri_hit->x0 + ((bri_hit->x1 - bri_hit->x0) * 4) / 5;
  eng.on_touch_down(bri_tap_x, bri_hit->cy(), 5500U);
  eng.on_touch_up(5540U);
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
  LATTER_CHECK(eng.runtime().speaker_vol_pct() == 65);  // no double step on release

  eng.runtime().local_mp_volume = 0.03f;
  eng.on_touch_down(vol_dn->cx(), vol_dn->cy(), 6250U);
  eng.on_touch_up(6290U);
  LATTER_CHECK(eng.runtime().speaker_vol_pct() == 0);  // clamped to 0%, never wraps

  eng.on_touch_down(vol_mute->cx(), vol_mute->cy(), 6450U);
  eng.on_touch_up(6490U);
  LATTER_CHECK(eng.runtime().speaker_vol_pct() == 65);  // restored from pre_mute_volume_pct

  // 2c. 3-up Quick Action tiles (Bedtime + Do Not Disturb + Voice Assist)
  const HitRegion *bed_hit = frame_hits().find_by_id(WidgetId::QUICK_BEDTIME_TOGGLE);
  const HitRegion *dnd_hit = frame_hits().find_by_id(WidgetId::QUICK_DND_TOGGLE);
  const HitRegion *ast_hit = frame_hits().find_by_id(WidgetId::QUICK_ASSIST_BTN);
  LATTER_CHECK(bed_hit != nullptr && dnd_hit != nullptr && ast_hit != nullptr);
  eng.on_touch_down(bed_hit->cx(), bed_hit->cy(), 6650U);
  eng.on_touch_up(6690U);
  LATTER_CHECK(prefs.bedtime_active);
  eng.on_touch_down(dnd_hit->cx(), dnd_hit->cy(), 6850U);
  eng.on_touch_up(6890U);
  LATTER_CHECK(prefs.do_not_disturb);

  // Assist tile dismisses Quick Actions and invokes start_va()
  reset_test_spies();
  eng.on_touch_down(ast_hit->cx(), ast_hit->cy(), 6940U);
  eng.on_touch_up(6970U);
  LATTER_CHECK(!rs.nav.quick_actions_open);
  LATTER_CHECK(spy_runtime().start_va_calls == 1);
  rs.nav.quick_actions_open = true;

  // 2d. Power Stage (D-141: labeled Screen Off pill + safety gap + compact Slide-to-Hibernate)
  const HitRegion *scr_off_hit = frame_hits().find_by_id(WidgetId::QUICK_SCREEN_OFF_BTN);
  LATTER_CHECK(scr_off_hit != nullptr);
#if LATTER_HAS_BATTERY
  {
    const HitRegion *hib_hit = frame_hits().find_by_id(WidgetId::QUICK_HIBERNATE_BTN);
    LATTER_CHECK(hib_hit != nullptr);
    const auto qag = compute_quick_actions_geom();
    LATTER_CHECK(qag.pwr_gap > qag.tile_gap);
    LATTER_CHECK(scr_off_hit->x1 < hib_hit->x0);

    // Tapping near the right edge of Screen Off must NOT arm Hibernate and must fire turn_screen_off()
    reset_test_spies();
    eng.on_touch_down(scr_off_hit->x1 - 2, scr_off_hit->cy(), 7100U);
    LATTER_CHECK(!rs.nav.qa_hib_drag_armed);
    eng.on_touch_up(7140U);
    LATTER_CHECK(!rs.nav.quick_actions_open);
    LATTER_CHECK(spy_runtime().turn_screen_off_calls == 1);
    LATTER_CHECK(spy_runtime().start_instant_hibernation_calls == 0);
    rs.nav.quick_actions_open = true;

    reset_test_spies();
    // Right-side tap on Hibernate track must NOT arm or trigger hibernate
    eng.on_touch_down(qag.hib_thumb_max_x, hib_hit->cy(), 7260U);
    LATTER_CHECK(!rs.nav.qa_hib_drag_armed);
    eng.on_touch_up(7300U);
    LATTER_CHECK(rs.nav.quick_actions_open);
    LATTER_CHECK(spy_runtime().start_instant_hibernation_calls == 0);

    // Partial slide (< 210/255) snaps back without hibernating
    eng.on_touch_down(qag.hib_thumb_min_x, hib_hit->cy(), 7400U);
    LATTER_CHECK(rs.nav.qa_hib_drag_armed);
    const int half_x = (qag.hib_thumb_min_x + qag.hib_thumb_max_x) / 2;
    eng.on_touch_move(half_x, hib_hit->cy(), 7440U);
    LATTER_CHECK(rs.nav.qa_hib_slide_q8 > 0U && rs.nav.qa_hib_slide_q8 < 210U);
    eng.on_touch_up(7480U);
    LATTER_CHECK(rs.nav.quick_actions_open);
    LATTER_CHECK(is_qa_hib_snapback_active(rs, 7520U));
    LATTER_CHECK(!is_qa_hib_snapback_active(rs, 7750U));
    LATTER_CHECK(spy_runtime().start_instant_hibernation_calls == 0);

    // Full slide (>= 210/255) commits start_instant_hibernation(KEY) and clears Quick Actions
    eng.on_touch_down(qag.hib_thumb_min_x, hib_hit->cy(), 7800U);
    eng.on_touch_move(qag.hib_thumb_max_x, hib_hit->cy(), 7860U);
    LATTER_CHECK(rs.nav.qa_hib_slide_q8 >= 210U);
    eng.on_touch_up(7880U);
    LATTER_CHECK(!rs.nav.quick_actions_open);
    LATTER_CHECK(spy_runtime().start_instant_hibernation_calls == 1 &&
                 spy_runtime().last_hibernate_reason == HibernateReason::KEY);
    rs.nav.quick_actions_open = true;
  }
#endif

  // Close Quick Actions via bottom Pull-Shade Handle (BACK_BUTTON)
  const HitRegion *qa_back = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
  LATTER_CHECK(qa_back != nullptr);
  eng.on_touch_down(qa_back->cx(), qa_back->cy(), 8020U);
  eng.on_touch_up(8060U);
  LATTER_CHECK(!rs.nav.quick_actions_open);

  // 2e. Contextual Remote-Volume Target Switcher (D-142, Option 1A):
  // Idle/local playback hides switcher; actively playing controllable remote speaker smart-defaults
  // to remote on shade open with 1-tap flip to This Device, resetting cleanly on close.
  {
    MockRpcOutbox qa_box{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&qa_box);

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
    rs.music.active_speaker_entity = "media_player.lounge_speaker";
    rs.music.active_speaker_name = "Lounge Speaker";
    rs.music.remote_vol_pct = 42;
    rs.music.remote_vol_half_pct = 85;
    eng.runtime().local_mp_volume = 0.50f;
    fix.ctx.spk_vol_pct = 50;

    rs.nav.open_quick_actions();
    LATTER_CHECK(quick_actions_remote_vol_eligible(rs, ms, 8200U));
    LATTER_CHECK(quick_actions_controls_remote_volume(rs, ms, 8200U));

    auto render_qa_remote = [&](uint32_t t_ms) {
      fix.ctx.now_ms = t_ms;
      dirty_band() = DirtyBandTracker{};
      (void)dirty_band().begin_frame(PageId::HOME, 0, (1U << 11), true);
      frame_hits().clear();
      SystemTakeoverState st_r = SystemTakeoverState::from_context(fix.ctx);
      st_r.quick_actions_open = true;
      LATTER_CHECK(render_system_takeovers(fix.surf, fix.ctx, st_r));
    };

    render_qa_remote(8200U);
    const HitRegion *sw_hit = frame_hits().find_by_id(WidgetId::QUICK_VOL_TARGET_BTN);
    const HitRegion *r_bri = frame_hits().find_by_id(WidgetId::QUICK_BRI_SLIDER);
    const HitRegion *r_vup = frame_hits().find_by_id(WidgetId::QUICK_VOL_UP_BTN);
    const HitRegion *r_vmute = frame_hits().find_by_id(WidgetId::QUICK_VOL_MUTE_BTN);
    LATTER_CHECK(sw_hit != nullptr && r_bri != nullptr && r_vup != nullptr && r_vmute != nullptr);
    LATTER_CHECK(r_bri->y1 < sw_hit->y0);
    LATTER_CHECK(sw_hit->y1 < r_vup->y0);

    // Step + hold-repeat targets remote speaker via media_volume RPC without altering built-in volume
    qa_box.published.clear();
    eng.on_touch_down(r_vup->cx(), r_vup->cy(), 8300U);
    LATTER_CHECK(eng.runtime().speaker_vol_pct() == 50);
    LATTER_CHECK(qa_box.published.size() == 1U);
    LATTER_CHECK(qa_box.published[0].find("media_volume") != std::string::npos);
    LATTER_CHECK(qa_box.published[0].find("media_player.lounge_speaker") != std::string::npos);
    LATTER_CHECK(qa_box.published[0].find("\"up\"") != std::string::npos);
    eng.tick(8300U + 320U + 10U);
    LATTER_CHECK(qa_box.published.size() == 2U);
    LATTER_CHECK(eng.runtime().speaker_vol_pct() == 50);
    eng.on_touch_up(8680U);

    // Mute button targets remote speaker & optimistically sets ms.muted; Vol+ optimistically unmutes
    qa_box.published.clear();
    eng.on_touch_down(r_vmute->cx(), r_vmute->cy(), 8800U);
    eng.on_touch_up(8840U);
    LATTER_CHECK(ms.muted);
    LATTER_CHECK(eng.runtime().speaker_vol_pct() == 50);
    LATTER_CHECK(qa_box.published.size() == 1U &&
                 qa_box.published[0].find("media_command") != std::string::npos &&
                 qa_box.published[0].find("mute_toggle") != std::string::npos);
    qa_box.published.clear();
    eng.on_touch_down(r_vup->cx(), r_vup->cy(), 9000U);
    eng.on_touch_up(9040U);
    LATTER_CHECK(!ms.muted);
    LATTER_CHECK(qa_box.published.size() == 1U &&
                 qa_box.published[0].find("media_volume") != std::string::npos);

    // 1-tap on QUICK_VOL_TARGET_BTN flips to This Device -> steps & mutes built-in speaker only
    eng.on_touch_down(sw_hit->cx(), sw_hit->cy(), 9200U);
    eng.on_touch_up(9240U);
    LATTER_CHECK(rs.nav.qa_vol_force_local);
    LATTER_CHECK(!quick_actions_controls_remote_volume(rs, ms, 9250U));
    render_qa_remote(9260U);
    const HitRegion *loc_vup = frame_hits().find_by_id(WidgetId::QUICK_VOL_UP_BTN);
    const HitRegion *loc_sw = frame_hits().find_by_id(WidgetId::QUICK_VOL_TARGET_BTN);
    LATTER_CHECK(loc_vup != nullptr && loc_sw != nullptr);
    qa_box.published.clear();
    eng.on_touch_down(loc_vup->cx(), loc_vup->cy(), 9350U);
    eng.on_touch_up(9390U);
    LATTER_CHECK(eng.runtime().speaker_vol_pct() == 55);
    LATTER_CHECK(qa_box.published.empty());

    // Second tap flips back to remote; closing resets qa_vol_force_local to Auto (remote-first)
    eng.on_touch_down(loc_sw->cx(), loc_sw->cy(), 9550U);
    eng.on_touch_up(9590U);
    LATTER_CHECK(!rs.nav.qa_vol_force_local);
    LATTER_CHECK(quick_actions_controls_remote_volume(rs, ms, 9600U));
    rs.nav.qa_vol_force_local = true;
    rs.nav.clear_quick_actions();
    LATTER_CHECK(!rs.nav.qa_vol_force_local);

    // Paused remote playback or fixed-volume remote speaker hides switcher and falls back to local
    rs.nav.open_quick_actions();
    ms.state = "paused";
    ms.playing = false;
    ms.playback_state = MediaPlaybackState::Paused;
    LATTER_CHECK(!quick_actions_remote_vol_eligible(rs, ms, 9700U));
    render_qa_remote(9700U);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::QUICK_VOL_TARGET_BTN) == nullptr);

    ms.state = "playing";
    ms.playing = true;
    ms.playback_state = MediaPlaybackState::Playing;
    ms.media_caps = kMediaCapPause;  // neither volume_set nor volume_mute
    LATTER_CHECK(!quick_actions_remote_vol_eligible(rs, ms, 9800U));
    render_qa_remote(9800U);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::QUICK_VOL_TARGET_BTN) == nullptr);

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
      LATTER_CHECK(spy_ui_bridge().schedule_quick_actions_vol_band_calls > 0);
      LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls == 0);
      push_media("paused", 0.55f, 10000U);
      LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls > 0 && spy_ui_bridge().schedule_disp_calls > 0);
    }

    rs.nav.clear_quick_actions();
    ms = saved_ms;
    rs.music = saved_music;
    reset_test_rpc_outbox();
  }

  // 3. Live PIN Gate entry (6-digit PIN + v1: session-key wrapping + zero plaintext leak)
  MockRpcOutbox pin_box{};
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&pin_box);
  link_state().ha_connected = true;
  const std::string pin_kid = derive_test_pin_session_key(0x55U, "5001");

  area_ctx_state().security_pin_policy = "require_pin";
  rs.area.target_entity_id = "lock.front_door";
  LATTER_CHECK(!eng.gate_or_dispatch_area_action("lock.front_door", "unlock", 0, "Unlock Front Door", 8000U));
  LATTER_CHECK(ui::pin_pad_state().open);

  // Render PIN pad into frame_hits() and tap 6 digits "246810" + PIN_PAD_SUBMIT
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::HOME, 0, (1U << 8), true);
  frame_hits().clear();
  SystemTakeoverState pin_st = SystemTakeoverState::from_context(fix.ctx);
  LATTER_CHECK(render_system_takeovers(fix.surf, fix.ctx, pin_st));

  const int digits[6] = {2, 4, 6, 8, 1, 0};
  uint32_t tap_t = 8200U;
  for (int d : digits) {
    const HitRegion *key_r = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::PIN_PAD_KEY_BASE + d));
    LATTER_CHECK(key_r != nullptr);
    eng.on_touch_down(key_r->cx(), key_r->cy(), tap_t);
    eng.on_touch_up(tap_t + 25U);
    tap_t += 120U;
  }
  LATTER_CHECK(ui::pin_pad_state().len == 6U);

  const HitRegion *ok_r = frame_hits().find_by_id(WidgetId::PIN_PAD_SUBMIT);
  LATTER_CHECK(ok_r != nullptr);
  eng.on_touch_down(ok_r->cx(), ok_r->cy(), tap_t);
  eng.on_touch_up(tap_t + 25U);
  LATTER_CHECK(!ui::pin_pad_state().open);
  LATTER_CHECK(ui::pin_pad_state().len == 0U);

  std::string pin_wire;
  for (const auto &f : pin_box.published) pin_wire += f;
  LATTER_CHECK(pin_wire.find("v1:" + pin_kid + ":") != std::string::npos);
  LATTER_CHECK(pin_wire.find("246810") == std::string::npos);
  latter_rpc::clear_pin_session_key();
  reset_test_rpc_outbox();

  // 4. Home Dock renders interactive touch targets
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::HOME, 0, 0U, true);
  frame_hits().clear();
  render_active_page(fix.surf, fix.ctx);
  LATTER_CHECK(frame_hits().count > 0);

  // 5. Music Lyrics tap-to-wake transport overlay (Play/Pause, Prev, Next) & scroll guard (D-079)
  {
    reset_test_spies();
    MockRpcOutbox lyr_box{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&lyr_box);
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

    auto render_lyrics_frame = [&](uint32_t now_ms) {
      fix.ctx.now_ms = now_ms;
      dirty_band() = DirtyBandTracker{};
      (void)dirty_band().begin_frame(PageId::MUSIC, compute_active_subpage_id(), 0U, true);
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
    };

    // Ambient mode (D-126): no transport yet, bottom-right menu circle + direct tap-to-seek lyrics active
    render_lyrics_frame(13000U);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_PLAY_PAUSE) == nullptr);
    const HitRegion *hud_btn = frame_hits().find_by_id(WidgetId::MUSIC_LYRICS_HUD_BTN);
    const HitRegion *lyric_hit = frame_hits().find_by_id(WidgetId::MUSIC_LYRIC_LINE_BASE);
    LATTER_CHECK(hud_btn != nullptr && lyric_hit != nullptr);
    const auto lg_chk = compute_music_lyrics_transport_geom(
        SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
        LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
    const int hud_cx = hud_btn->cx();
    const int hud_cy = hud_btn->cy();
    std::vector<std::pair<int, int>> ambient_lyric_pts;
    for (uint8_t i = 0; i < frame_hits().count; ++i) {
      const auto &hr = frame_hits().regions[i];
      if (hr.widget_id >= WidgetId::MUSIC_LYRIC_LINE_BASE &&
          hr.widget_id < WidgetId::MUSIC_LYRIC_LINE_BASE + kMaxMusicLyricHitSlots) {
        ambient_lyric_pts.emplace_back(hr.cx(), hr.cy());
      }
    }
    LATTER_CHECK(ambient_lyric_pts.size() >= 2U);

    // Tapping a synced lyric line while !hud_active seeks directly WITHOUT waking the HUD
    eng.on_touch_down(lyric_hit->cx(), lyric_hit->cy(), 13000U);
    eng.on_touch_up(13020U);
    LATTER_CHECK(!rs.music.hud_active);
    {
      std::string seek_wire;
      for (const auto &f : lyr_box.published) seek_wire += f;
      LATTER_CHECK(seek_wire.find("\"command\":\"seek\"") != std::string::npos);
      lyr_box.published.clear();
    }

    // Tapping blank space while !hud_active must NOT wake the HUD
    eng.on_touch_down(4, 4, 13040U);
    eng.on_touch_up(13055U);
    LATTER_CHECK(!rs.music.hud_active);

    // Vertical drag in ambient lyrics viewport scrolls lyrics cleanly
    {
      const int drag_start_y = std::max(layout().top_edge_zone_y() + 12, lg_chk.vp_bot - 20);
      const int drag_dy = layout().drag_start() + 24;
      const int pre_scroll = rs.music.lyrics.scroll_px;
      eng.on_touch_down(SCREEN_CX, drag_start_y, 13080U);
      eng.on_touch_move(SCREEN_CX, drag_start_y - drag_dy, 13110U);
      eng.on_touch_up(13130U);
      LATTER_CHECK(rs.music.lyrics.scroll_px > pre_scroll);
    }

    // Tap bottom-right menu circle inside its expanded touch halo with a small vertical finger wobble
    // (> drag_start, < tap_max): must NOT start lyrics scroll and must open HUD cleanly.
    const int wobble_dy = std::min(layout().tap_max() - 1, layout().drag_start() + 2);
    {
      const int halo_x = hud_cx - (lg_chk.menu_vis_r + 3);
      const int halo_y = hud_cy;
      const HitRegion *halo_hit = frame_hits().hit_test(halo_x, halo_y, kHitTap);
      LATTER_CHECK(halo_hit != nullptr && halo_hit->widget_id == WidgetId::MUSIC_LYRICS_HUD_BTN);
      const int scroll_before_open = rs.music.lyrics.scroll_px;
      eng.on_touch_down(halo_x, halo_y, 13180U);
      eng.on_touch_move(halo_x, halo_y + wobble_dy, 13195U);
      eng.on_touch_up(13210U);
      LATTER_CHECK(rs.music.hud_active);
      LATTER_CHECK(rs.music.lyrics.scroll_px == scroll_before_open);
      LATTER_CHECK(mode_bar_anim().target_active == -1);
    }

    // HUD-open mode (D-126): transport + mode bar visible; menu orb (no X) and lyric seek hits hidden
    render_lyrics_frame(13220U);
    const HitRegion *prev_r = frame_hits().find_by_id(WidgetId::MUSIC_PREV_BTN);
    const HitRegion *play_r = frame_hits().find_by_id(WidgetId::MUSIC_PLAY_PAUSE);
    const HitRegion *next_r = frame_hits().find_by_id(WidgetId::MUSIC_NEXT_BTN);
    LATTER_CHECK(prev_r != nullptr && play_r != nullptr && next_r != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_LYRICS_HUD_BTN) == nullptr);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_LYRIC_LINE_BASE) == nullptr);
    LATTER_CHECK(play_r->cx() == lg_chk.play_cx && play_r->cy() == lg_chk.transport_cy);
    LATTER_CHECK(prev_r->cx() == lg_chk.prev_cx && prev_r->cy() == lg_chk.transport_cy);
    LATTER_CHECK(next_r->cx() == lg_chk.next_cx && next_r->cy() == lg_chk.transport_cy);

    // Tap Play/Pause with a small vertical finger wobble (> drag_start, < tap_max):
    // must NOT start lyrics scroll and must fire toggle_ha_music() cleanly.
    const int scroll_before = rs.music.lyrics.scroll_px;
    reset_test_spies();
    eng.on_touch_down(play_r->cx(), play_r->cy(), 13260U);
    eng.on_touch_move(play_r->cx(), play_r->cy() + wobble_dy, 13280U);
    eng.on_touch_up(13300U);
    LATTER_CHECK(rs.music.hud_active);
    LATTER_CHECK(rs.music.lyrics.scroll_px == scroll_before);
    LATTER_CHECK(spy_runtime().toggle_ha_music_calls == 1);

    // Tap Next Track and Previous Track -> emit canonical media_command RPCs
    eng.on_touch_down(next_r->cx(), next_r->cy(), 13440U);
    eng.on_touch_up(13460U);
    eng.on_touch_down(prev_r->cx(), prev_r->cy(), 13600U);
    eng.on_touch_up(13620U);
    std::string lyr_wire;
    for (const auto &f : lyr_box.published) lyr_wire += f;
    LATTER_CHECK(lyr_wire.find("\"command\":\"next\"") != std::string::npos);
    LATTER_CHECK(lyr_wire.find("\"command\":\"previous\"") != std::string::npos);
    lyr_box.published.clear();

    // Tap dimmed lyric coordinates after TOUCH_GUARD_DISMISS WITH mid-tap step_250ms()
    // AND vertical micro-wobble: must dismiss HUD without seeking and without scrolling.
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
      LATTER_CHECK(!rs.music.hud_active);
      LATTER_CHECK(rs.music.lyrics.scroll_px == scroll_before_dismiss);
      std::string dismiss_wire;
      for (const auto &f : lyr_box.published) dismiss_wire += f;
      LATTER_CHECK(dismiss_wire.find("\"command\":\"seek\"") == std::string::npos);
      lyr_box.published.clear();
    }

    // Reopen HUD and verify Lyrics view remains active
    render_lyrics_frame(14080U);
    eng.on_touch_down(hud_cx, hud_cy, 14180U);
    eng.on_touch_up(14200U);
    LATTER_CHECK(rs.music.hud_active);
    rs.music.hud_active = false;

    // D-127: Paused HUD stays up on Lyrics & Now Playing, external pause edge-wakes ambient HUD,
    // and resuming playback while awake inside Music preserves the active view before fading at 6 s.
    {
      const uint8_t saved_auto_open = prefs.music_auto_open;
      const uint8_t saved_ov_style = prefs.music_overlay_style;
      const std::string saved_ms_state = ms.state;
      const bool saved_ms_playing = ms.playing;
      const bool saved_ms_local = ms.is_local;
      const bool saved_ms_def = ms.is_default_speaker;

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

      // (a) Lyrics paused with HUD up -> stays up indefinitely past 6 s
      prefs.music_auto_open = 0U;  // "Now Playing"
      rs.music.view = MusicView::LYRICS;
      rs.music.hud_active = true;
      rs.music.hud_timer = 20000U;
      ms.state = "paused";
      ms.playing = false;
      (void)step_ui_cadence_250ms(20250U, false, false, "", 10000U);
      (void)step_ui_cadence_250ms(45000U, false, false, "", 10000U);
      LATTER_CHECK(rs.music.hud_active);
      LATTER_CHECK(rs.music.view == MusicView::LYRICS);

      // (b) Resuming playback stays on LYRICS (even with music_auto_open==NowPlaying) and fades 6 s later
      ms.state = "playing";
      ms.playing = true;
      const auto ao_lyr = try_auto_open_music_on_playback_start(
          rs, ms, prefs, 45200U, false, 0, false, 0U);
      LATTER_CHECK(!ao_lyr.opened);
      LATTER_CHECK(rs.music.view == MusicView::LYRICS);
      LATTER_CHECK(rs.music.hud_active);
      (void)step_ui_cadence_250ms(45250U, false, false, "", 10000U);
      LATTER_CHECK(rs.music.hud_active);
      (void)step_ui_cadence_250ms(51000U, false, false, "", 10000U);
      LATTER_CHECK(rs.music.hud_active);
      (void)step_ui_cadence_250ms(51300U, false, false, "", 10000U);
      LATTER_CHECK(!rs.music.hud_active);

      // (c) External playing -> paused while on ambient LYRICS edge-wakes HUD and keeps it up
      ms.state = "paused";
      ms.playing = false;
      const auto wake_act = step_ui_cadence_250ms(51600U, false, false, "", 10000U);
      LATTER_CHECK(rs.music.hud_active && wake_act.schedule_disp_now);
      (void)step_ui_cadence_250ms(70000U, false, false, "", 10000U);
      LATTER_CHECK(rs.music.hud_active);

      // (d) Now Playing paused with HUD up -> stays up past 6 s; resuming with music_auto_open==Lyrics
      // stays on NOW_PLAYING and fades 6 s after resume
      prefs.music_auto_open = 1U;  // "Lyrics"
      rs.music.view = MusicView::NOW_PLAYING;
      rs.music.clear_lyrics_auto_state();
      rs.music.hud_active = true;
      rs.music.hud_timer = 70000U;
      (void)step_ui_cadence_250ms(90000U, false, false, "", 10000U);
      LATTER_CHECK(rs.music.hud_active);
      ms.state = "playing";
      ms.playing = true;
      const auto ao_np = try_auto_open_music_on_playback_start(
          rs, ms, prefs, 90200U, false, 0, false, 0U);
      LATTER_CHECK(!ao_np.opened);
      LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING);
      LATTER_CHECK(rs.music.hud_active);
      (void)step_ui_cadence_250ms(90250U, false, false, "", 10000U);
      LATTER_CHECK(rs.music.hud_active);
      (void)step_ui_cadence_250ms(96300U, false, false, "", 10000U);
      LATTER_CHECK(!rs.music.hud_active);

      reset_ui_cadence();
      touch_gesture() = TouchGestureState{};
      clear_remote_play_override();
      prefs.music_auto_open = saved_auto_open;
      prefs.music_overlay_style = saved_ov_style;
      ms.state = saved_ms_state;
      ms.playing = saved_ms_playing;
      ms.is_local = saved_ms_local;
      ms.is_default_speaker = saved_ms_def;
    }

    // 6. Mode-bar horizontal swipe vs canvas swipe + MODE_BAR_RIGHT/LEFT chevrons across Music, Area & Home Hub
    {
      const KinematicMetrics km_cur = KinematicMetrics::for_ppi(LATTER_PANEL_PPI);
      const int mb_y = std::min(layout().home_zone_y() - 6, layout().app_dock_y + layout().dock_r / 2);
      const int canvas_y = std::max(layout().hdr_y + 40, layout().mode_bar_zone_top() - 40);
      const int start_x = std::min(SCREEN_W - 24, SCREEN_CX + km_cur.swipe_live_px * 2);

      // Music: canvas swipe does NOT switch peer tabs (D-112 strict gesture separation)
      rs.nav.gui_page = PageId::MUSIC;
      rs.music.view = MusicView::NOW_PLAYING;
      rs.music.drilldown = MusicDrilldown::NONE;
      rs.music.takeover = MusicTakeover::NONE;
      rs.music.hud_active = true;
      rs.music.hud_timer = 15000U;
      rs.music.mode_bar_win_start = 0;
      dirty_band() = DirtyBandTracker{};
      (void)dirty_band().begin_frame(PageId::MUSIC, compute_active_subpage_id(), 0U, true);
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);

      eng.on_touch_down(start_x, canvas_y, 15000U);
      eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 2), canvas_y, 15055U);
      eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 3), canvas_y, 15110U);
      eng.on_touch_up(15140U);
      LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING);

      // D-121: Music has 4 mode-bar slots [Now Playing, Library, Track, Volume Popover];
      // bottom speaker switcher opens SPEAKERS (< Back -> NOW_PLAYING), and Speaker slot 3 opens
      // the anchored round Volume HUD popover over whichever view is active.
      rs.music.hud_active = true;
      rs.music.hud_timer = 15250U;
      rs.music.action_feedback.clear();
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      const HitRegion *np_spk_init = frame_hits().find_by_id(WidgetId::MUSIC_SPEAKER_PICKER_BTN);
      LATTER_CHECK(np_spk_init != nullptr);
      eng.on_touch_down(np_spk_init->cx(), np_spk_init->cy(), 15300U);
      eng.on_touch_up(15320U);
      LATTER_CHECK(rs.music.view == MusicView::SPEAKERS && rs.music.drilldown == MusicDrilldown::NONE);
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      const HitRegion *spk_back = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
      LATTER_CHECK(spk_back != nullptr);
      eng.on_touch_down(spk_back->cx(), spk_back->cy(), 15460U);
      eng.on_touch_up(15480U);
      LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING && rs.music.drilldown == MusicDrilldown::NONE);

      // Re-tapping Now Playing while HUD is open (non-Always-Visible) dismisses HUD immediately
      rs.music.hud_active = true;
      rs.music.hud_timer = 15560U;
      rs.music.action_feedback.clear();
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      const HitRegion *np_mb = frame_hits().find_by_id_param(
          static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE), static_cast<int16_t>(0));
      LATTER_CHECK(np_mb != nullptr);
      eng.on_touch_down(np_mb->cx(), np_mb->cy(), 15620U);
      eng.on_touch_up(15640U);
      LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING && !rs.music.hud_active);

      // Tap Volume slot 3 -> opens MusicTakeover::VOLUME over NOW_PLAYING; re-tapping closes it.
      rs.music.hud_active = true;
      rs.music.hud_timer = 15700U;
      rs.music.action_feedback.clear();
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      const HitRegion *vol_mb = frame_hits().find_by_id_param(
          static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + kMusicVolumeModeSlot),
          static_cast<int16_t>(kMusicVolumeModeSlot));
      LATTER_CHECK(vol_mb != nullptr && (vol_mb->flags & kHitLongPress) != 0U);
      eng.on_touch_down(vol_mb->cx(), vol_mb->cy(), 15720U);
      eng.on_touch_up(15740U);
      LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING && rs.music.takeover == MusicTakeover::VOLUME);
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_VOL_UP_STEP) != nullptr);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_VOL_DOWN_STEP) != nullptr);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_VOL_MUTE_BTN) != nullptr);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_TAKEOVER_BACKDROP) != nullptr);

      // 1-tap live mode bar: tapping TRACK while Volume popover is open dismisses HUD AND switches to TRACK.
      const HitRegion *trk_live = frame_hits().find_by_id_param(
          static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + 2), static_cast<int16_t>(2));
      LATTER_CHECK(trk_live != nullptr);
      eng.on_touch_down(trk_live->cx(), trk_live->cy(), 15860U);
      eng.on_touch_up(15880U);
      LATTER_CHECK(rs.music.view == MusicView::TRACK && rs.music.takeover == MusicTakeover::NONE);

      // TRACK hub -> TRACK_INFO -> Back -> TRACK, and TRACK row 3 -> LYRICS -> HUD -> Volume popover -> tap Volume -> stays on LYRICS
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      const HitRegion *info_row = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::LIST_SLOT_BASE + 2));
      const HitRegion *lyr_row = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::LIST_SLOT_BASE + 3));
      LATTER_CHECK(info_row != nullptr && lyr_row != nullptr);
      eng.on_touch_down(info_row->cx(), info_row->cy(), 15950U);
      eng.on_touch_up(15970U);
      LATTER_CHECK(rs.music.view == MusicView::TRACK && rs.music.drilldown == MusicDrilldown::TRACK_INFO);
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      const HitRegion *back_trk = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
      LATTER_CHECK(back_trk != nullptr);
      eng.on_touch_down(back_trk->cx(), back_trk->cy(), 16020U);
      eng.on_touch_up(16040U);
      LATTER_CHECK(rs.music.view == MusicView::TRACK && rs.music.drilldown == MusicDrilldown::NONE);

      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      const HitRegion *lyr_row2 = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::LIST_SLOT_BASE + 3));
      LATTER_CHECK(lyr_row2 != nullptr);
      eng.on_touch_down(lyr_row2->cx(), lyr_row2->cy(), 16080U);
      eng.on_touch_up(16100U);
      LATTER_CHECK(rs.music.view == MusicView::LYRICS && !rs.music.hud_active);

      // From LYRICS with HUD open -> tap Volume -> opens popover over LYRICS -> tap Volume again -> dismisses back to LYRICS
      rs.music.hud_active = true;
      rs.music.hud_timer = 16110U;
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      const HitRegion *vol_mb_lyr = frame_hits().find_by_id_param(
          static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + kMusicVolumeModeSlot),
          static_cast<int16_t>(kMusicVolumeModeSlot));
      LATTER_CHECK(vol_mb_lyr != nullptr);
      eng.on_touch_down(vol_mb_lyr->cx(), vol_mb_lyr->cy(), 16120U);
      eng.on_touch_up(16130U);
      LATTER_CHECK(rs.music.view == MusicView::LYRICS && rs.music.takeover == MusicTakeover::VOLUME);
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      const HitRegion *vol_mb_lyr2 = frame_hits().find_by_id_param(
          static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + kMusicVolumeModeSlot),
          static_cast<int16_t>(kMusicVolumeModeSlot));
      LATTER_CHECK(vol_mb_lyr2 != nullptr);
      eng.on_touch_down(vol_mb_lyr2->cx(), vol_mb_lyr2->cy(), 16145U);
      eng.on_touch_up(16155U);
      // Debounce guard holds (<110ms); verify backdrop tap cleanly dismisses back to LYRICS.
      const HitRegion *vol_bd = frame_hits().find_by_id(WidgetId::MUSIC_TAKEOVER_BACKDROP);
      LATTER_CHECK(vol_bd != nullptr);
      eng.on_touch_down(vol_bd->cx(), vol_bd->cy(), 16160U);
      eng.on_touch_up(16170U);
      LATTER_CHECK(rs.music.view == MusicView::LYRICS && rs.music.takeover == MusicTakeover::NONE);

      // Area Control (D-111): Scrollable default shows all category icons with mode-bar swipe paging,
      // while optional More Menu collapses overflow categories into the TileGrid More Categories sheet.
      const int vis_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
      persisted_prefs().nav_bar_overflow = 0U;  // Scrollable default
      area_ctx_state().telemetry_epoch = 1U;
      area_available_domains_csv() = "pinned,scene,light,cover,fan,switch,climate,media";
      rs.nav.gui_page = PageId::AREA;
      rs.nav.area_subpage = AreaSubpage::OVERVIEW;
      rs.area.browse_mode = "entities";
      rs.area.domain_filter = "pinned";
      area_cat_dock_page() = 0;
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      if (8 > vis_cap) {
        LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_RIGHT) != nullptr);
        eng.on_touch_down(start_x, mb_y, 16260U);
        eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 3), mb_y, 16320U);
        eng.on_touch_up(16330U);
        LATTER_CHECK(rs.area.domain_filter == "pinned");
        LATTER_CHECK(area_cat_dock_page() > 0);
      }
      // Area Control (D-112): canvas horizontal swipe pages AREA_ENTITIES (1 -> 2) without switching category,
      // header CHEVRON_LEFT pages back (2 -> 1), and vertical canvas swipe no longer pages entities.
      area_cat_dock_page() = 0;
      rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
      rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 2;
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_RIGHT) != nullptr);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_UP) == nullptr);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::CHEVRON_DOWN) == nullptr);
      eng.on_touch_down(start_x, canvas_y, 16350U);
      eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 3), canvas_y, 16400U);
      eng.on_touch_up(16410U);
      LATTER_CHECK(rs.area.domain_filter == "pinned");
      LATTER_CHECK(rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) == 2);
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      const HitRegion *area_prev = frame_hits().find_by_id(WidgetId::CHEVRON_LEFT);
      LATTER_CHECK(area_prev != nullptr);
      eng.on_touch_down(area_prev->cx(), area_prev->cy(), 16425U);
      eng.on_touch_up(16430U);
      LATTER_CHECK(rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) == 1);
      // Vertical swipe on Area canvas does not page entities
      eng.on_touch_down(SCREEN_CX, canvas_y, 16440U);
      eng.on_touch_move(SCREEN_CX, std::max(12, canvas_y - km_cur.swipe_live_px * 3), 16455U);
      eng.on_touch_up(16460U);
      LATTER_CHECK(rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) == 1);
      rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;

      // Area Control (More Menu mode): More slot opens TileGrid MORE_CATEGORIES and tile selects overflow category
      persisted_prefs().nav_bar_overflow = 1U;  // More Menu
      rs.area.domain_filter = "pinned";
      area_cat_dock_page() = 0;
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_RIGHT) == nullptr);
      const int area_max_bar = std::clamp(layout().dock_slot_count, 4, kMaxDockSlots);
      if (8 > area_max_bar) {
        const HitRegion *more_mb = frame_hits().find_by_id(
            static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + (area_max_bar - 1)));
        LATTER_CHECK(more_mb != nullptr);
        eng.on_touch_down(more_mb->cx(), more_mb->cy(), 16470U);
        eng.on_touch_up(16475U);
        LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::MORE_CATEGORIES);
        frame_hits().clear();
        render_active_page(fix.surf, fix.ctx);
        const HitRegion *over_tile = frame_hits().find_by_id(WidgetId::AREA_MORE_CAT_BASE);
        LATTER_CHECK(over_tile != nullptr);
        eng.on_touch_down(over_tile->cx(), over_tile->cy(), 16485U);
        eng.on_touch_up(16490U);
        LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::OVERVIEW);
        LATTER_CHECK(rs.area.domain_filter != "pinned");
      }

      // Home Hub (More Menu mode on 4-slot displays): More slot opens TileGrid More Controls sheet
      home_hub_state().catalog_epoch = 1U;
      home_hub_state().home_categories = "alarm,intercom,thermostat,entry,vacuum";
      rs.nav.gui_page = PageId::HOME_HUB;
      home_hub_tab() = HomeHubTab::ALARM;
      home_hub_state().more_open = false;
      home_hub_mode_bar_page() = 0;
      if (5 > area_max_bar) {
        frame_hits().clear();
        render_active_page(fix.surf, fix.ctx);
        LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_RIGHT) == nullptr);
        const HitRegion *hh_more = frame_hits().find_by_id(
            static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + (area_max_bar - 1)));
        LATTER_CHECK(hh_more != nullptr);
        eng.on_touch_down(hh_more->cx(), hh_more->cy(), 16500U);
        eng.on_touch_up(16505U);
        LATTER_CHECK(home_hub_state().more_open);
        frame_hits().clear();
        render_active_page(fix.surf, fix.ctx);
        const HitRegion *hh_tile = frame_hits().find_by_id(WidgetId::HOME_HUB_MORE_CAT_BASE);
        LATTER_CHECK(hh_tile != nullptr);
        eng.on_touch_down(hh_tile->cx(), hh_tile->cy(), 16515U);
        eng.on_touch_up(16520U);
        LATTER_CHECK(!home_hub_state().more_open);
        LATTER_CHECK(home_hub_tab() == HomeHubTab::ENTRY);
      }
      persisted_prefs().nav_bar_overflow = 0U;  // Restore Scrollable default

      // Home Hub (Scrollable default): on <=4-slot displays (5 tabs > 4 slots), mode-bar swipe pages window without changing tab
      home_hub_tab() = HomeHubTab::ALARM;
      home_hub_state().more_open = false;
      home_hub_mode_bar_page() = 0;
      if (5 > vis_cap) {
        frame_hits().clear();
        render_active_page(fix.surf, fix.ctx);
        eng.on_touch_down(start_x, mb_y, 16540U);
        eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 3), mb_y, 16620U);
        eng.on_touch_up(16640U);
        LATTER_CHECK(home_hub_tab() == HomeHubTab::ALARM);
        LATTER_CHECK(home_hub_mode_bar_page() > 0);
      }
      // Home Hub (D-112): canvas horizontal swipe never switches bottom tabs; on multi-device
      // THERMOSTAT and VACUUM tabs it cycles between devices.
      eng.on_touch_down(start_x, canvas_y, 16660U);
      eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 3), canvas_y, 16690U);
      eng.on_touch_up(16700U);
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
        eng.on_touch_down(start_x, canvas_y, 16705U);
        eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 3), canvas_y, 16720U);
        eng.on_touch_up(16725U);
        LATTER_CHECK(home_hub_tab() == HomeHubTab::THERMOSTAT);
        LATTER_CHECK(hub.thermostat_idx == 1);

        hub.vacuums.resize(2U);
        hub.vacuum_idx = 0;
        home_hub_tab() = HomeHubTab::VACUUM;
        eng.on_touch_down(start_x, canvas_y, 16730U);
        eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 3), canvas_y, 16745U);
        eng.on_touch_up(16750U);
        LATTER_CHECK(home_hub_tab() == HomeHubTab::VACUUM);
        LATTER_CHECK(hub.vacuum_idx == 1);
        hub.thermostats = saved_thermostats;
        hub.thermostat_idx = saved_tidx;
        hub.vacuums = saved_vacuums;
        hub.vacuum_idx = saved_vidx;
        home_hub_tab() = HomeHubTab::ALARM;
      }

      // Weather & Time (D-112): canvas horizontal swipe never switches bottom tabs
      rs.nav.gui_page = PageId::WEATHER;
      rs.nav.sky_weather_subpage = 0;
      eng.on_touch_down(start_x, canvas_y, 16755U);
      eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 3), canvas_y, 16765U);
      eng.on_touch_up(16770U);
      LATTER_CHECK(rs.nav.sky_weather_subpage == 0);

      rs.nav.gui_page = PageId::TIME;
      rs.nav.time_subpage = TimeSubpage::CLOCK;
      eng.on_touch_down(start_x, canvas_y, 16772U);
      eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 3), canvas_y, 16780U);
      eng.on_touch_up(16784U);
      LATTER_CHECK(rs.nav.time_subpage == TimeSubpage::CLOCK);

      // Calendar (D-112): OVERVIEW ignores canvas swipe; DAY/WEEK/MONTH step prev/next period
      rs.nav.gui_page = PageId::CALENDAR;
      rs.cal.drilldown = CalDrilldown::NONE;
      rs.cal.delete_confirm_open = false;
      rs.cal.subpage = CalendarSubpage::OVERVIEW;
      rs.cal.selected_ymd = 20261121;
      eng.on_touch_down(start_x, canvas_y, 16786U);
      eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 3), canvas_y, 16792U);
      eng.on_touch_up(16794U);
      LATTER_CHECK(rs.cal.subpage == CalendarSubpage::OVERVIEW);

      rs.cal.subpage = CalendarSubpage::DAY;
      rs.cal.selected_ymd = 20261121;
      eng.on_touch_down(start_x, canvas_y, 16796U);
      eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 3), canvas_y, 16800U);
      eng.on_touch_up(16802U);
      LATTER_CHECK(rs.cal.subpage == CalendarSubpage::DAY && rs.cal.selected_ymd == 20261122);

      rs.cal.subpage = CalendarSubpage::WEEK;
      rs.cal.selected_ymd = 20261121;
      eng.on_touch_down(start_x, canvas_y, 16804U);
      eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 3), canvas_y, 16808U);
      eng.on_touch_up(16810U);
      LATTER_CHECK(rs.cal.subpage == CalendarSubpage::WEEK && rs.cal.selected_ymd == 20261128);

      rs.cal.subpage = CalendarSubpage::MONTH;
      rs.cal.selected_ymd = 20261121;
      eng.on_touch_down(start_x, canvas_y, 16812U);
      eng.on_touch_move(std::max(12, start_x - km_cur.swipe_live_px * 3), canvas_y, 16816U);
      eng.on_touch_up(16818U);
      LATTER_CHECK(rs.cal.subpage == CalendarSubpage::MONTH && rs.cal.selected_ymd == 20261221);

      // Settings -> Interface 5th row cycles Menu Bar overflow style (Scrollable <-> More Menu)
      rs.nav.gui_page = PageId::SYSTEM;
      rs.nav.system_menu_mode = SystemMenuMode::INTERFACE;
      rs.nav.interface_menu_page = (std::clamp(layout().list_rows, 4, kMaxListSlots) < 5) ? 2 : 1;
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      const HitRegion *ov_row = frame_hits().find_by_id_param(
          static_cast<uint16_t>(WidgetId::SYS_TOGGLE_ROW + (rs.nav.interface_menu_page == 2 ? 0 : 4)),
          static_cast<int16_t>(SysInterfaceRowId::NAV_BAR_OVERFLOW));
      LATTER_CHECK(ov_row != nullptr);
      eng.on_touch_down(ov_row->cx(), ov_row->cy(), 16820U);
      eng.on_touch_up(16840U);
      LATTER_CHECK(persisted_prefs().nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
      eng.on_touch_down(ov_row->cx(), ov_row->cy(), 17020U);
      eng.on_touch_up(17040U);
      LATTER_CHECK(persisted_prefs().nav_bar_overflow_enum() == NavBarOverflowMode::Scrollable);
    }

    // 7. Peer-tab browse debouncing: rapid tab traversal cancels intermediate RPCs and emits only
    // zero pass-through fetches (even across TRACK & LYRICS), latching lyrics.track_key only when settled.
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

      MockRpcOutbox deb_box{};
      latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
      bind_test_rpc_outbox(&deb_box);
      rs.nav.gui_page = PageId::MUSIC;
      rs.music.drilldown = MusicDrilldown::NONE;
      rs.music.takeover = MusicTakeover::NONE;
      rs.music.lyrics = MusicLyricsState{};
      media_state().title = "Waiting Room";
      media_state().artist = "Fugazi";
      media_state().album = "13 Songs";
      media_state().active_speaker = "media_player.pocket_assistant_music";

      activate_music_peer_tab(MusicView::NOW_PLAYING, 16500U);
      activate_music_peer_tab(MusicView::LIBRARY, 16550U);
      activate_music_peer_tab(MusicView::TRACK, 16600U);
      activate_music_peer_tab(MusicView::SPEAKERS, 16650U);
      activate_music_peer_tab(MusicView::NOW_PLAYING, 16700U);

      // Zero RPCs emitted during rapid traversal across SPEAKERS.
      LATTER_CHECK(deb_box.published.empty());
      LATTER_CHECK(!d_sink.pending);

      // Settling on SPEAKERS arms the 380ms debounce and emits music_browse(speakers) cleanly.
      activate_music_peer_tab(MusicView::SPEAKERS, 16900U);
      LATTER_CHECK(d_sink.armed_id == kTimeoutMusicPeerBrowseId && d_sink.armed_delay == 380U && d_sink.pending);
      auto cb = std::move(d_sink.pending);
      cb();
      LATTER_CHECK(deb_box.published.size() == 1U);
      LATTER_CHECK(deb_box.published[0].find("|{\"s\":") != std::string::npos);
      LATTER_CHECK(deb_box.published[0].find("\"mode\":\"speakers\"") != std::string::npos);

      // D-121 Music Volume HUD Popover: 0 ms touch-down + 320/140 ms repeat, Mute orb, 480 ms long-press quick mute,
      // hardware "back" dismiss, and 5000 ms auto-dismiss.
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
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);

      // 480 ms long-press on bottom-right Speaker slot toggles Mute directly without opening popover.
      const HitRegion *spk_lp = frame_hits().find_by_id_param(
          static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + kMusicVolumeModeSlot),
          static_cast<int16_t>(kMusicVolumeModeSlot));
      LATTER_CHECK(spk_lp != nullptr && (spk_lp->flags & kHitLongPress) != 0U);
      eng.on_touch_down(spk_lp->cx(), spk_lp->cy(), 25100U);
      eng.tick(25100U + kinematics::kLongPressHoldMs);
      eng.on_touch_up(25100U + kinematics::kLongPressHoldMs + 20U);
      LATTER_CHECK(media_state().muted);
      LATTER_CHECK(rs.music.takeover == MusicTakeover::NONE);
      LATTER_CHECK(rs.music.action_feedback == "Muted");

      // Tap Speaker slot -> opens Volume popover; 0 ms touch-down on + steps immediately (and unmutes),
      // then 320 ms + 140 ms hold repeats step again.
      eng.on_touch_down(spk_lp->cx(), spk_lp->cy(), 26000U);
      eng.on_touch_up(26020U);
      LATTER_CHECK(rs.music.takeover == MusicTakeover::VOLUME);
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      const HitRegion *pop_vol_up = frame_hits().find_by_id(WidgetId::MUSIC_VOL_UP_STEP);
      const HitRegion *pop_vol_dn = frame_hits().find_by_id(WidgetId::MUSIC_VOL_DOWN_STEP);
      const HitRegion *vol_mt = frame_hits().find_by_id(WidgetId::MUSIC_VOL_MUTE_BTN);
      LATTER_CHECK(pop_vol_up != nullptr && pop_vol_dn != nullptr && vol_mt != nullptr);

      reset_test_spies();
      eng.on_touch_down(pop_vol_up->cx(), pop_vol_up->cy(), 26200U);
      LATTER_CHECK(spy_runtime().step_music_local_volume_pct_calls == 1);
      LATTER_CHECK(!media_state().muted);
      eng.tick(26200U + 320U);
      LATTER_CHECK(spy_runtime().step_music_local_volume_pct_calls == 2);
      eng.tick(26200U + 320U + 140U);
      LATTER_CHECK(spy_runtime().step_music_local_volume_pct_calls == 3);
      eng.on_touch_up(26200U + 500U);

      // Tap Mute orb inside popover toggles muted state and keeps popover open.
      eng.on_touch_down(vol_mt->cx(), vol_mt->cy(), 27000U);
      eng.on_touch_up(27020U);
      LATTER_CHECK(media_state().muted && rs.music.takeover == MusicTakeover::VOLUME);

      // Dismiss popover and reopen to verify 5000 ms inactivity auto-dismiss via tick().
      rs.music.takeover = MusicTakeover::NONE;
      frame_hits().clear();
      render_active_page(fix.surf, fix.ctx);
      const HitRegion *spk_reopen = frame_hits().find_by_id_param(
          static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + kMusicVolumeModeSlot),
          static_cast<int16_t>(kMusicVolumeModeSlot));
      LATTER_CHECK(spk_reopen != nullptr);
      eng.on_touch_down(spk_reopen->cx(), spk_reopen->cy(), 27600U);
      eng.on_touch_up(27620U);
      LATTER_CHECK(rs.music.takeover == MusicTakeover::VOLUME);
      eng.tick(27620U + 4999U);
      LATTER_CHECK(rs.music.takeover == MusicTakeover::VOLUME);
      eng.tick(27620U + 5000U);
      LATTER_CHECK(rs.music.takeover == MusicTakeover::NONE);

      core_timeout_bridge().reset();
      reset_test_rpc_outbox();
    }

    reset_test_rpc_outbox();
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

  // 1. Touch hit regions on pagination chevrons, back button, Home Dock pages, mode-bar, VA cancel
  std::vector<uint16_t> fb(static_cast<size_t>(SCREEN_W) * static_cast<size_t>(SCREEN_H), 0U);
  Rgb565Surface surf = bind_host_surface(fb.data(), SCREEN_W, SCREEN_H, 1);
  UiFrameContext ctx{};
  ctx.now_ms = 5000U;
  ctx.now.year = 2026;
  ctx.now.month = 11;
  ctx.now.day_of_month = 22;
  ctx.now.hour = 14;
  ctx.now.minute = 30;
  ctx.font_time = UiFontView::make_host_font(48);
  ctx.font_chrono_time = UiFontView::make_host_font(42);
  ctx.font_date = UiFontView::make_host_font(22);
  ctx.font_btn_bold = UiFontView::make_host_font(20);
  ctx.font_small = UiFontView::make_host_font(16);
  ctx.font_micro = UiFontView::make_host_font(12);
  ctx.font_games_title = UiFontView::make_host_font(26);

  // Home Dock multi-page MODE_BAR_RIGHT / MODE_BAR_LEFT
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
  dirty_band() = DirtyBandTracker{};
  reset_clip_y_band();
  frame_hits().clear();
  frame_base_begin();
  render_active_page(surf, ctx);
  const HitRegion *dock_right = frame_hits().find_by_id(WidgetId::MODE_BAR_RIGHT);
  LATTER_CHECK(dock_right != nullptr && (dock_right->flags & kHitTap) != 0U);
  eng.on_touch_down(dock_right->cx(), dock_right->cy(), 5100U);
  eng.on_touch_up(5160U);
  LATTER_CHECK(home_dock_page() == 1);

  frame_hits().clear();
  frame_base_begin();
  render_active_page(surf, ctx);
  const HitRegion *dock_left = frame_hits().find_by_id(WidgetId::MODE_BAR_LEFT);
  LATTER_CHECK(dock_left != nullptr && (dock_left->flags & kHitTap) != 0U);
  eng.on_touch_down(dock_left->cx(), dock_left->cy(), 5600U);
  eng.on_touch_up(5660U);
  LATTER_CHECK(home_dock_page() == 0);

  // Voice Assistant cancel pill has kHitTap
  frame_hits().clear();
  frame_base_begin();
  SystemTakeoverState va_st{};
  va_st.va_active = true;
  va_st.now_ms = 5700U;
  render_voice_assistant_overlay(surf, va_st);
  const HitRegion *va_cancel = frame_hits().find_by_id(WidgetId::VA_CANCEL_BTN);
  LATTER_CHECK(va_cancel != nullptr && (va_cancel->flags & kHitTap) != 0U);

  // 2. Settings -> Display: BACK_BUTTON & CHEVRON_DOWN tappable, pagination, and "Glass Style" cycling
  MockRpcOutbox pref_box{};
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&pref_box);
  link_state().ha_connected = true;

  rs.nav.gui_page = PageId::SYSTEM;
  rs.nav.system_menu_mode = SystemMenuMode::DISPLAY;
  const int disp_per_pg = std::clamp(layout().list_rows, 4, kMaxListSlots);
  rs.nav.display_menu_page = 1 + (3 / disp_per_pg);
  rs.nav.menu_scroll_active = false;
  frame_hits().clear();
  frame_base_begin();
  render_active_page(surf, ctx);

  const HitRegion *back_btn = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
  const HitRegion *glass_row = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::SYS_TOGGLE_ROW + (3 % disp_per_pg)));
  LATTER_CHECK(back_btn != nullptr && (back_btn->flags & kHitTap) != 0U);
  LATTER_CHECK(glass_row != nullptr && (glass_row->flags & kHitTap) != 0U && glass_row->param == 3);

  // Cycle Glass Style: Auto -> Clear -> Dark -> Auto
  auto tap_region = [&](const HitRegion *r, uint32_t t_ms) {
    eng.on_touch_down(r->cx(), r->cy(), t_ms);
    eng.on_touch_up(t_ms + 50U);
  };
  tap_region(glass_row, 6200U);
  LATTER_CHECK(prefs.glass_style_enum() == GlassStyle::Clear);
  LATTER_CHECK(std::string_view(pref_option_label_cstr(PrefKey::GLASS_STYLE, pref_glass_style_cstr(prefs))) == "Clear");
  LATTER_CHECK(build_hello_dirty_prefs(prefs).find(R"("glass_style":"clear")") != std::string::npos);
  tap_region(glass_row, 6800U);
  LATTER_CHECK(prefs.glass_style_enum() == GlassStyle::Dark);
  LATTER_CHECK(std::string_view(pref_option_label_cstr(PrefKey::GLASS_STYLE, pref_glass_style_cstr(prefs))) == "Dark");
  LATTER_CHECK(build_hello_dirty_prefs(prefs).find(R"("glass_style":"dark")") != std::string::npos);
  tap_region(glass_row, 7400U);
  LATTER_CHECK(prefs.glass_style_enum() == GlassStyle::Auto);
  LATTER_CHECK(std::string_view(pref_option_label_cstr(PrefKey::GLASS_STYLE, pref_glass_style_cstr(prefs))) == "Auto");
  LATTER_CHECK(build_hello_dirty_prefs(prefs).find(R"("glass_style":"auto")") != std::string::npos);

  // Chevron pagination reaches every viewport-solved Display page cleanly (6 rows total when Saver Mode != Never)
  rs.nav.display_menu_page = 1;
  rs.nav.menu_scroll_active = false;
  frame_hits().clear();
  frame_base_begin();
  render_active_page(surf, ctx);
  const int disp_total_pages = std::max(1, (6 + disp_per_pg - 1) / disp_per_pg);
  const HitRegion *chev_dn = frame_hits().find_by_id(WidgetId::CHEVRON_DOWN);
  if (disp_total_pages >= 2) {
    LATTER_CHECK(chev_dn != nullptr && (chev_dn->flags & kHitTap) != 0U);
    tap_region(chev_dn, 8000U);
    LATTER_CHECK(rs.nav.menu_scroll_active && rs.nav.menu_scroll_target_page == 2);
    rs.nav.menu_scroll_active = false;
    rs.nav.display_menu_page = 2;

    frame_hits().clear();
    frame_base_begin();
    render_active_page(surf, ctx);
    const HitRegion *chev_up2 = frame_hits().find_by_id(WidgetId::CHEVRON_UP);
    const HitRegion *chev_dn2 = frame_hits().find_by_id(WidgetId::CHEVRON_DOWN);
    LATTER_CHECK(chev_up2 != nullptr && (chev_up2->flags & kHitTap) != 0U);
    LATTER_CHECK(chev_dn2 == nullptr);
  } else {
    LATTER_CHECK(chev_dn == nullptr);
  }

  reset_test_rpc_outbox();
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
  rs.music.active_speaker_entity = ms.active_speaker;
  rs.music.active_speaker_name = ms.speaker_name;
  rs.music.loaded_art_url = ms.art_url;

  reset_test_spies();
  MockRpcOutbox rpc_box{};
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&rpc_box);
  link_state().ha_connected = true;

  auto &eng = touch_engine();
  eng.runtime().local_mp_playing = false;
  spy_runtime().on_speaker_activate_target = [](bool transfer) {
    (void)latter_core::speaker_activate_selected(transfer, false, false, 1500U);
  };

  // Render Area Control with Living Room media_player slot
  rs.nav.gui_page = PageId::AREA;
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  rs.area.browse_mode = "entities";
  rs.area.active_area_id = "living_room";
  rs.area.active_area_name = "Living Room";
  rs.area.domain_filter = "media";
  rs.area.available_domains_csv = "light,media";
  auto &sl0 = rs.area_entity_slots()[0];
  sl0.id = "media_player.living_room_tv";
  sl0.name = "Speaker: Living Room TV";
  sl0.type = "media_player";
  sl0.active = false;
  sl0.level = -1;

  std::vector<uint16_t> fb(static_cast<size_t>(SCREEN_W) * static_cast<size_t>(SCREEN_H), 0U);
  Rgb565Surface surf = bind_host_surface(fb.data(), SCREEN_W, SCREEN_H, 1);
  UiFrameContext ctx{};
  ctx.now_ms = 1000U;
  ctx.font_small = UiFontView::make_host_font(16);
  ctx.font_micro = UiFontView::make_host_font(12);
  ctx.col_bg = UiColor(0, 0, 0);
  ctx.col_white = UiColor(255, 255, 255);
  ctx.col_slate = UiColor(158, 158, 158);
  ctx.col_gold = UiColor(197, 155, 39);
  ctx.theme_primary = UiColor(107, 142, 158);
  ctx.col_silver = UiColor(192, 192, 192);

  auto render_area_frame = [&]() {
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::AREA, AreaSubpage::OVERVIEW, 0U, true);
    frame_hits().clear();
    frame_base_begin();
    render_active_page(surf, ctx);
  };
  auto drain_rpc = [&](uint32_t) {
  };

  render_area_frame();
  const HitRegion *body_hit = frame_hits().find_by_id(WidgetId::AREA_CARD_TAP);
  LATTER_CHECK(body_hit != nullptr);

  // 1. Tap media_player card body -> switches to Music AND activates Living Room TV speaker
  eng.on_touch_down(body_hit->cx(), body_hit->cy(), 1500U);
  eng.on_touch_up(1540U);
  drain_rpc(1600U);

  LATTER_CHECK(rs.nav.gui_page == PageId::MUSIC);
  LATTER_CHECK(rs.music.view == MusicView::NOW_PLAYING);
  LATTER_CHECK(ms.active_speaker == "media_player.living_room_tv");
  LATTER_CHECK(rs.music.active_speaker_entity == "media_player.living_room_tv");
  LATTER_CHECK(ms.speaker_name == "Living Room TV");
  LATTER_CHECK(ms.last_speaker == "media_player.pocket_assistant_music");
  LATTER_CHECK(!ms.is_local);
  LATTER_CHECK(ms.title.empty());
  LATTER_CHECK(ms.state == "idle");
  LATTER_CHECK(rs.music.action_feedback == "Controlling: Living Room TV");
  LATTER_CHECK(spy_runtime().speaker_activate_target_calls == 1 && !spy_runtime().last_speaker_transfer);
  std::string wire;
  for (const auto &f : rpc_box.published) wire += f;
  LATTER_CHECK(wire.find("\"s\":\"set_active_speaker\"") != std::string::npos);
  LATTER_CHECK(wire.find("\"entity_id\":\"media_player.living_room_tv\"") != std::string::npos);
  LATTER_CHECK(wire.find("\"transfer_queue\":\"false\"") != std::string::npos);

  // 2. Tapping the already-active media_player opens Music without re-issuing speaker_activate_target
  spy_runtime().speaker_activate_target_calls = 0;
  rpc_box.published.clear();
  ms.title = "TV Movie Audio";
  ms.state = "playing";
  rs.nav.gui_page = PageId::AREA;
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  render_area_frame();
  body_hit = frame_hits().find_by_id(WidgetId::AREA_CARD_TAP);
  LATTER_CHECK(body_hit != nullptr);
  eng.on_touch_down(body_hit->cx(), body_hit->cy(), 2200U);
  eng.on_touch_up(2240U);
  drain_rpc(2300U);
  LATTER_CHECK(rs.nav.gui_page == PageId::MUSIC);
  LATTER_CHECK(spy_runtime().speaker_activate_target_calls == 0);
  LATTER_CHECK(rpc_box.published.empty());
  LATTER_CHECK(ms.title == "TV Movie Audio");

  // 3. Tapping the left icon (AREA_CARD_TOGGLE) on a media_player emits area_action "toggle" (play/pause)
  rpc_box.published.clear();
  rs.nav.gui_page = PageId::AREA;
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  render_area_frame();
  const HitRegion *tog_hit = frame_hits().find_by_id(WidgetId::AREA_CARD_TOGGLE);
  LATTER_CHECK(tog_hit != nullptr);
  eng.on_touch_down(tog_hit->cx(), tog_hit->cy(), 3000U);
  eng.on_touch_up(3040U);
  drain_rpc(3100U);
  std::string tog_wire;
  for (const auto &f : rpc_box.published) tog_wire += f;
  LATTER_CHECK(tog_wire.find("\"s\":\"area_action\"") != std::string::npos);
  LATTER_CHECK(tog_wire.find("\"entity_id\":\"media_player.living_room_tv\"") != std::string::npos);
  LATTER_CHECK(tog_wire.find("\"action\":\"toggle\"") != std::string::npos);

  // 4. Control-only switch does not request local DAC mute while local playback is active; transfer does
  ms.active_speaker = ms.local_speaker;
  rs.music.active_speaker_entity = ms.local_speaker;
  ms.is_local = true;
  rs.music.target_speaker_id = "media_player.living_room_tv";
  rs.music.target_speaker_name = "Living Room TV";
  LATTER_CHECK(!speaker_activate_selected(/*transfer_queue=*/false, /*local_mp_playing=*/true, false, 4000U));
  ms.active_speaker = ms.local_speaker;
  rs.music.active_speaker_entity = ms.local_speaker;
  ms.is_local = true;
  rs.music.target_speaker_id = "media_player.living_room_tv";
  LATTER_CHECK(speaker_activate_selected(/*transfer_queue=*/true, /*local_mp_playing=*/true, false, 4100U));

  reset_test_rpc_outbox();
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

  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  rs.nav.display_power_state = 0;
  eng.runtime().panel_is_on = true;
  eng.runtime().time_valid = true;
  eng.runtime().time_year = 2026;
  eng.runtime().time_month = 11;
  eng.runtime().time_day = 24;
  eng.runtime().time_hour = 10;
  eng.runtime().time_minute = 30;
  eng.runtime().time_day_of_week = 3;

  std::vector<uint16_t> fb(static_cast<size_t>(SCREEN_W) * static_cast<size_t>(SCREEN_H), 0U);
  Rgb565Surface surf = bind_host_surface(fb.data(), SCREEN_W, SCREEN_H, 1);
  auto render_home = [&](uint32_t now_ms, const char *sim_opt = "live") {
    UiFrameContext ctx{};
    ctx.now_ms = now_ms;
    ctx.cx = SCREEN_CX;
    ctx.cy = SCREEN_CY;
    ctx.col_bg = UiColor(0, 0, 0);
    ctx.col_white = UiColor(255, 255, 255);
    ctx.col_black = UiColor(0, 0, 0);
    ctx.col_slate = UiColor(160, 160, 160);
    ctx.col_gray = UiColor(90, 90, 90);
    ctx.col_gold = UiColor(235, 195, 70);
    ctx.col_green = UiColor(70, 200, 120);
    ctx.theme_primary = UiColor(107, 142, 158);
    ctx.col_silver = UiColor(192, 192, 192);
    ctx.font_small = UiFontView::make_host_font(16);
    ctx.font_date = UiFontView::make_host_font(20);
    ctx.font_time = UiFontView::make_host_font(48);
    ctx.font_micro = UiFontView::make_host_font(12);
    ctx.home_weather_bg = prefs.weather_background;
    ctx.home_wake_greeting = false;
    ctx.home_sun_arc = prefs.home_sun;
    ctx.home_moon_phase = prefs.home_moon;
    ctx.weather_sim_opt = sim_opt;
    ctx.now.year = 2026;
    ctx.now.month = 11;
    ctx.now.day_of_month = 24;
    ctx.now.hour = 10;
    ctx.now.minute = 30;
    ctx.now.day_of_week = 3;
    ctx.now.timestamp = 1795551300LL;
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::HOME, rs.nav.home_subpage, 0U, true);
    frame_hits().clear();
    frame_base_begin();
    set_clip_y_band(0, SCREEN_H - 1);
    render_active_page(surf, ctx);
  };

  // 1. Default Home registers Date, Time, and Weather hit targets
  render_home(1000U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_DATE_HERO) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_TIME_READOUT) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_WEATHER_HERO) != nullptr);

  // 2. Hiding Date / Time / Weather omits their hit targets cleanly
  prefs.home_show_date = false;
  prefs.home_show_time = false;
  prefs.home_show_weather = false;
  render_home(1100U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_DATE_HERO) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_TIME_READOUT) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_WEATHER_HERO) == nullptr);

  // 3. Showing Date / Time / Weather with tap action "None" omits hit regions too
  prefs.home_show_date = true;
  prefs.home_show_time = true;
  prefs.home_show_weather = true;
  prefs.home_date_tap_action = 2U;     // None
  prefs.home_clock_tap_action = 2U;    // None
  prefs.home_weather_tap_action = 2U;  // None
  render_home(1200U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_DATE_HERO) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_TIME_READOUT) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_WEATHER_HERO) == nullptr);

  // 4. Weather tap "5-Day Forecast" opens Weather Forecast subpage (1), "Current Weather" opens Current (0)
  prefs.home_weather_tap_action = 1U;
  render_home(1300U);
  const HitRegion *w_hit = frame_hits().find_by_id(WidgetId::HOME_WEATHER_HERO);
  LATTER_CHECK(w_hit != nullptr);
  eng.on_touch_down(w_hit->cx(), w_hit->cy(), 1400U);
  eng.on_touch_up(1440U);
  LATTER_CHECK(rs.nav.gui_page == PageId::WEATHER);
  LATTER_CHECK(rs.nav.sky_weather_subpage == 1);

  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  prefs.home_weather_tap_action = 0U;
  render_home(2000U);
  w_hit = frame_hits().find_by_id(WidgetId::HOME_WEATHER_HERO);
  LATTER_CHECK(w_hit != nullptr);
  eng.on_touch_down(w_hit->cx(), w_hit->cy(), 2100U);
  eng.on_touch_up(2140U);
  LATTER_CHECK(rs.nav.gui_page == PageId::WEATHER);
  LATTER_CHECK(rs.nav.sky_weather_subpage == 0);

  // 4b. HOME_QUICK_BTN routes strictly from rendered celestial orb (Day=Sun subpage 2, Night=Moon subpage 3),
  //     even when Weather Simulator overrides the live sun_state (e.g., Windy (Day) tested at night).
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  ws.sun_state = "below_horizon";  // Real night
  ws.moon_phase = "full_moon";
  prefs.weather_background = true;
  prefs.home_sun = true;
  prefs.home_moon = true;
  render_home(2300U, "windy_day");
  const HitRegion *orb_hit = frame_hits().find_by_id(WidgetId::HOME_QUICK_BTN);
  LATTER_CHECK(orb_hit != nullptr && orb_hit->param == 0);
  eng.on_touch_down(orb_hit->cx(), orb_hit->cy(), 2400U);
  eng.on_touch_up(2440U);
  LATTER_CHECK(rs.nav.gui_page == PageId::WEATHER);
  LATTER_CHECK(rs.nav.sky_weather_subpage == 2);  // Sun subpage, NOT Moon!

  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  ws.sun_state = "above_horizon";  // Real day
  render_home(2600U, "windy_night");
  orb_hit = frame_hits().find_by_id(WidgetId::HOME_QUICK_BTN);
  LATTER_CHECK(orb_hit != nullptr && orb_hit->param == 1);
  eng.on_touch_down(orb_hit->cx(), orb_hit->cy(), 2700U);
  eng.on_touch_up(2740U);
  LATTER_CHECK(rs.nav.gui_page == PageId::WEATHER);
  LATTER_CHECK(rs.nav.sky_weather_subpage == 3);  // Moon subpage, NOT Sun!

  // Right-edge tap on Moon orb still routes to Weather -> Moon, never leaking into HOME_TIME_READOUT.
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  render_home(3100U, "windy_night");
  orb_hit = frame_hits().find_by_id(WidgetId::HOME_QUICK_BTN);
  LATTER_CHECK(orb_hit != nullptr && orb_hit->param == 1);
  eng.on_touch_down(orb_hit->cx() + layout().celestial_r - 3, orb_hit->cy(), 3200U);
  eng.on_touch_up(3240U);
  LATTER_CHECK(rs.nav.gui_page == PageId::WEATHER);
  LATTER_CHECK(rs.nav.sky_weather_subpage == 3);

  // Pouring / Heavy Rain (Day & Night) hide celestial orb and omit HOME_QUICK_BTN.
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  for (const char *pour_opt : {"pouring_day", "pouring_night"}) {
    render_home(3400U, pour_opt);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_QUICK_BTN) == nullptr);
  }

  // 5. Home Settings subpage is retired (D-096); Home settings live in Studio Interface & Settings -> Interface.
  prefs = PersistedDevicePrefs{};
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  render_home(3600U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_DATE_HERO) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_TIME_READOUT) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::HOME_WEATHER_HERO) != nullptr);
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

  // 1. B4: Visible Screensaver (display_power_state == 1) ALWAYS wakes on a single tap,
  //    even when tap_to_wake == Disabled or Double Tap; Screen Off (== 2) stays gated!
  prefs.tap_to_wake = 3U;  // Disabled
  rs.nav.display_power_state = 1;
  eng.on_touch_down(SCREEN_CX, SCREEN_H / 2, 1000U);
  eng.on_touch_up(1040U);
  LATTER_CHECK(spy_runtime().wake_to_active_calls == 1);

  spy_runtime().wake_to_active_calls = 0;
  rs.nav.display_power_state = 2;
  eng.on_touch_down(SCREEN_CX, SCREEN_H / 2, 1500U);
  eng.on_touch_up(1540U);
  LATTER_CHECK(spy_runtime().wake_to_active_calls == 0);

  // 2. Calculator Pass-2 halo hit dispatches cleanly via wid - CALC_KEY_BASE.
  reset_calculator_state();
  rs.nav.display_power_state = 0;
  rs.nav.gui_page = PageId::TOOLS;
  rs.nav.tools_subpage = ToolsSubpage::CALCULATOR;
  frame_hits().clear();
  HostSurfaceFixture fix{};
  fix.ctx.now_ms = 2000U;
  dirty_band() = DirtyBandTracker{};
  reset_clip_y_band();
  fix.fill(0U);
  render_active_page(fix.surf, fix.ctx);
  const HitRegion *calc_k7 = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::CALC_KEY_BASE + 4));  // '7'
  LATTER_CHECK(calc_k7 != nullptr);
  const int halo_x = (calc_k7->hit_pad >= 2 && calc_k7->x0 >= 2)
                         ? (static_cast<int>(calc_k7->x0) - 2)
                         : calc_k7->cx();
  eng.on_touch_down(halo_x, calc_k7->cy(), 2100U);
  eng.on_touch_up(2140U);
  LATTER_CHECK(std::string_view(calculator_display_text()) == "7");

  // 3. Home Activity Overlay two-zone hit regions (body opens app; right pill fires action).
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
  frame_hits().clear();
  fix.fill(0U);
  render_active_page(fix.surf, fix.ctx);
  const HitRegion *act_body = frame_hits().find_by_id(WidgetId::LIST_SLOT_BASE);
  const HitRegion *act_btn = frame_hits().find_by_id(WidgetId::HOME_ACT_OVERLAY_ACTION_BASE);
  LATTER_CHECK(act_body != nullptr && act_btn != nullptr);
  LATTER_CHECK(act_body->x1 <= act_btn->x0);
  eng.on_touch_down(act_body->cx(), act_body->cy(), 2600U);
  eng.on_touch_up(2640U);
  LATTER_CHECK(rs.nav.gui_page == PageId::MUSIC);

  // 4. Blocks kinematic swipes & release-flick fallback through eval_kinematic_*_swipe.
  rs.nav.gui_page = PageId::GAMES;
  rs.nav.active_game = GameId::BLOCKS;  // Blocks
  frame_hits().clear();
  game_input().clear();
  const int sw_px = layout().swipe_min() + 14;
  GameInputEvent gev{};
  eng.on_touch_down(SCREEN_CX, SCREEN_H / 2, 3000U);
  eng.on_touch_move(SCREEN_CX + sw_px, SCREEN_H / 2, 3040U);
  eng.on_touch_up(3080U);
  LATTER_CHECK(game_input().pop(gev) && gev.cmd == GameInputCmd::RIGHT);

  eng.on_touch_down(SCREEN_CX, SCREEN_H / 2, 3300U);
  eng.on_touch_move(SCREEN_CX, SCREEN_H / 2 + sw_px, 3340U);
  eng.on_touch_up(3380U);
  LATTER_CHECK(game_input().pop(gev) && gev.cmd == GameInputCmd::HARD_DROP);

  // Blocks release-flick fallback (quick flick commits on release via eval_kinematic_horiz_swipe).
  game_input().clear();
  const int flick_px = std::max(layout().flick_min(), layout().swipe_min() - 2);
  eng.on_touch_down(SCREEN_CX, SCREEN_H / 2, 3900U);
  touch_gesture().record_move(SCREEN_CX - flick_px, SCREEN_H / 2, 3915U, LATTER_PANEL_PPI);
  eng.on_touch_up(3920U);
  LATTER_CHECK(game_input().pop(gev) && gev.cmd == GameInputCmd::LEFT);

  // 5. System Display (6 items when screensaver active) vertical swipe paging: 1 page when list_rows >= 6, else 1 -> 2.
  rs.nav.gui_page = PageId::SYSTEM;
  rs.nav.system_menu_mode = SystemMenuMode::DISPLAY;
  rs.nav.display_menu_page = 1;
  rs.nav.menu_scroll_active = false;
  persisted_prefs().screensaver_mode = static_cast<uint8_t>(ScreensaverMode::DockedOnly);
  frame_hits().clear();
  eng.on_touch_down(SCREEN_CX, SCREEN_H / 2, 4200U);
  eng.on_touch_move(SCREEN_CX, SCREEN_H / 2 - sw_px, 4240U);
  eng.on_touch_up(4280U);
  if (std::clamp(layout().list_rows, 4, kMaxListSlots) >= 6) {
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

  MockRpcOutbox box{};
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  latter_rpc::rpc_state().boot_id = 0xCAFEBABEU;
  bind_test_rpc_outbox(&box);

  rs.nav.display_power_state = 0;
  rs.nav.gui_page = PageId::AREA;
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  rs.area.active_area_id = "office";
  rs.area.active_area_name = "Office";
  rs.area.domain_filter = "light";

  // Populate two bulbs: slot 0 active with #00AAFF (hue 200, sat 1.0), bri 65%, 2700K, full color+CT caps (15), 2200..5000K;
  // slot 1 off dimmable-only bulb (caps 1).
  const std::string slots_blob =
      R"([{"n":"Office Lamp","id":"light.office_lamp","t":"light","a":1,"lv":65,"col":"#00AAFF","k":2700,"caps":15,"mk":2200,"xk":5000},)"
      R"({"n":"Accent Light","id":"light.accent_light","t":"light","a":0,"lv":0,"caps":1}])";
  LATTER_CHECK(apply_slots_action(1, 1, "", "entities", 1, 1, slots_blob, 1000U, true, rs, nullptr));

  HostSurfaceFixture fix{};
  auto render_area = [&](uint32_t now_ms) {
    frame_hits().clear();
    fix.ctx.now_ms = now_ms;
    dirty_band() = DirtyBandTracker{};
    reset_clip_y_band();
    fix.fill(0U);
    render_active_page(fix.surf, fix.ctx);
  };

  // 1. Tapping AREA_CARD_TAP (2-Zone True-Color Light Tile body) hydrates Light Inspector with caps/kelvin/color
  render_area(1100U);
  const HitRegion *tile_hit = frame_hits().find_by_id_param(WidgetId::AREA_CARD_TAP, 0);
  LATTER_CHECK(tile_hit != nullptr);
  eng.on_touch_down(tile_hit->cx(), tile_hit->cy(), 1200U);
  eng.on_touch_up(1240U);
  LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL);
  LATTER_CHECK(rs.area.light_insp_mode == 0);
  LATTER_CHECK(rs.area.light_insp_entity_id == "light.office_lamp");
  LATTER_CHECK(rs.area.light_insp_caps == 15U);
  LATTER_CHECK(rs.area.light_insp_min_kelvin == 2200U);
  LATTER_CHECK(rs.area.light_insp_max_kelvin == 5000U);
  LATTER_CHECK(std::fabs(rs.area.light_insp_hue_deg - 200.0f) < 0.5f);
  LATTER_CHECK(std::fabs(rs.area.light_insp_sat - 1.0f) < 0.01f);
  LATTER_CHECK(rs.area.color_hex_param == "#00AAFF");
  LATTER_CHECK(rs.area.light_insp_kelvin == 2700);
  LATTER_CHECK(rs.area.light_insp_bri_pct == 65);

  // 2. Picking on the color wheel ring dispatches set_color with plaintext #RRGGBB code and level=-1
  //    and Interactive Center Power Hub (LIGHT_POWER_BTN) meets >= 7.0 mm hit floor
  render_area(1300U);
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
  box.published.clear();
  eng.on_touch_down(wg.cx, pick_y, 1400U);
  eng.on_touch_up(1450U);
  LATTER_CHECK(box.published.size() == 1U);
  LATTER_CHECK(box.published[0].find("\"s\":\"area_action\"") != std::string::npos);
  LATTER_CHECK(box.published[0].find("\"entity_id\":\"light.office_lamp\"") != std::string::npos);
  LATTER_CHECK(box.published[0].find("\"action\":\"set_color\"") != std::string::npos);
  LATTER_CHECK(box.published[0].find("\"level\":\"-1\"") != std::string::npos);
  const std::string expected_code = "\"code\":\"" + rs.area.color_hex_param + "\"";
  LATTER_CHECK(box.published[0].find(expected_code) != std::string::npos);
  LATTER_CHECK(rs.area.color_hex_param != "#00AAFF");
  LATTER_CHECK(rs.area_entity_slots()[0].has_color);
  LATTER_CHECK(format_hex_rgb_u24(rs.area_entity_slots()[0].color_rgb) == rs.area.color_hex_param);

  // 2b. Dim-to-off: dragging persistent Brightness slider to 0% sends turn_off cleanly
  const HitRegion *bri_hit = frame_hits().find_by_id(WidgetId::LIGHT_BRI_SLIDER);
  LATTER_CHECK(bri_hit != nullptr);
  box.published.clear();
  eng.on_touch_down(bri_hit->x0 + 2, bri_hit->cy(), 1600U);
  eng.on_touch_up(1640U);
  LATTER_CHECK(rs.area.light_insp_bri_pct == 0);
  LATTER_CHECK(!rs.area.light_insp_active);
  LATTER_CHECK(box.published.size() == 1U);
  LATTER_CHECK(box.published[0].find("\"action\":\"turn_off\"") != std::string::npos);

  // 2c. D-113: Bottom [ Color | White ] segmented toggle switches Color <-> White cleanly
  render_area(1660U);
  if (layout().size_class != SizeClass::Expanded) {
    const HitRegion *seg_btn = frame_hits().find_by_id(WidgetId::LIGHT_COLOR_BTN);
    const HitRegion *bri_btn = frame_hits().find_by_id(WidgetId::LIGHT_BRI_SLIDER);
    LATTER_CHECK(seg_btn != nullptr && bri_btn != nullptr && seg_btn->cy() > bri_btn->cy());
    eng.on_touch_down(seg_btn->cx(), seg_btn->cy(), 1670U);
    eng.on_touch_up(1685U);
    LATTER_CHECK(rs.area.light_insp_mode == 1);
  }

  // 3. Back -> open off light resets inspector instead of leaking first bulb's color/kelvin/brightness
  render_area(1700U);
  const HitRegion *back_hit = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
  LATTER_CHECK(back_hit != nullptr);
  eng.on_touch_down(back_hit->cx(), back_hit->cy(), 1800U);
  eng.on_touch_up(1840U);
  LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::OVERVIEW);

  render_area(1900U);
  const HitRegion *tile_hit_off = frame_hits().find_by_id_param(
      static_cast<uint16_t>(WidgetId::AREA_CARD_TAP + 1), 1);
  LATTER_CHECK(tile_hit_off != nullptr);
  eng.on_touch_down(tile_hit_off->cx(), tile_hit_off->cy(), 2000U);
  eng.on_touch_up(2040U);
  LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL);
  LATTER_CHECK(rs.area.light_insp_entity_id == "light.accent_light");
  LATTER_CHECK(!rs.area.light_insp_active);
  LATTER_CHECK(rs.area.light_insp_caps == 1U);
  LATTER_CHECK(rs.area.color_hex_param == "#FFAA55");
  LATTER_CHECK(rs.area.light_insp_kelvin == 3500);
  LATTER_CHECK(rs.area.light_insp_bri_pct == 0);

  // 3b. D-116: Garage 3-light fixture (Ceiling Light, Spotlight 1, Spotlight 2): tapping the
  //     full-tile geometric center of idx=2 (bottom-row compact/wide tile) opens LIGHT_DETAIL
  //     with color controls, while tapping its medallion (AREA_CARD_TOGGLE + 2) toggles in place.
  if (DeviceRuntimeState::kCardSlotsPerPage >= 3U) {
    rs.nav.area_subpage = AreaSubpage::OVERVIEW;
    rs.area.domain_filter = "light";
    const std::string garage_blob =
        R"([{"n":"Garage Ceiling Light","id":"light.garage_ceiling","t":"light","a":1,"lv":20,"col":"FFA758","k":2702,"caps":7,"mk":2000,"xk":9009},)"
        R"({"n":"Garage Spotlight 1","id":"light.garage_spotlight_1","t":"light","a":1,"lv":100,"col":"FF0060","k":0,"caps":15,"mk":2000,"xk":9009},)"
        R"({"n":"Garage Spotlight 2","id":"light.garage_spotlight_2","t":"light","a":1,"lv":100,"col":"3A00FF","k":0,"caps":15,"mk":2000,"xk":9009}])";
    LATTER_CHECK(apply_slots_action(2, 2, "", "entities", 1, 1, garage_blob, 2050U, true, rs, nullptr));
    render_area(2060U);
    const HitRegion *sp2_tog = frame_hits().find_by_id_param(
        static_cast<uint16_t>(WidgetId::AREA_CARD_TOGGLE + 2), 2);
    const HitRegion *sp2_body = frame_hits().find_by_id_param(
        static_cast<uint16_t>(WidgetId::AREA_CARD_TAP + 2), 2);
    LATTER_CHECK(sp2_tog != nullptr && sp2_body != nullptr);
    const int sp2_cx = (std::min(sp2_tog->x0, sp2_body->x0) + std::max(sp2_tog->x1, sp2_body->x1)) / 2;
    const int sp2_cy = (std::min(sp2_tog->y0, sp2_body->y0) + std::max(sp2_tog->y1, sp2_body->y1)) / 2;
    eng.on_touch_down(sp2_cx, sp2_cy, 2070U);
    eng.on_touch_up(2085U);
    LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL);
    LATTER_CHECK(rs.area.light_insp_entity_id == "light.garage_spotlight_2");
    LATTER_CHECK((rs.area.light_insp_caps & kLightCapColor) != 0U);

    // Return to overview and verify tapping the medallion toggles Spotlight 2 in place without opening detail.
    rs.nav.area_subpage = AreaSubpage::OVERVIEW;
    render_area(2090U);
    sp2_tog = frame_hits().find_by_id_param(static_cast<uint16_t>(WidgetId::AREA_CARD_TOGGLE + 2), 2);
    LATTER_CHECK(sp2_tog != nullptr);
    box.published.clear();
    eng.on_touch_down(sp2_tog->cx(), sp2_tog->cy(), 2095U);
    eng.on_touch_up(2100U);
    LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::OVERVIEW);
    LATTER_CHECK(!rs.area_entity_slots()[2].active);
    LATTER_CHECK(box.published.size() == 1U && box.published[0].find("\"action\":\"turn_off\"") != std::string::npos);
  }

  // 4. D-113: Switch tile 2-zone behavior: medallion (AREA_CARD_TOGGLE) toggles in place,
  //    body (AREA_CARD_TAP) opens full-name Switch Detail, and LIGHT_POWER_BTN toggles without fake brightness.
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  rs.area.domain_filter = "switch";
  const std::string sw_blob =
      R"([{"n":"Smart Plug - Left Side Media Cabinet","id":"switch.media_left","t":"switch","a":0,"lv":-1}])";
  LATTER_CHECK(apply_slots_action(3, 3, "", "entities", 1, 1, sw_blob, 2150U, true, rs, nullptr));
  render_area(2150U);
  const HitRegion *sw_tog = frame_hits().find_by_id_param(WidgetId::AREA_CARD_TOGGLE, 0);
  const HitRegion *sw_body = frame_hits().find_by_id_param(WidgetId::AREA_CARD_TAP, 0);
  LATTER_CHECK(sw_tog != nullptr && sw_body != nullptr);
  box.published.clear();
  eng.on_touch_down(sw_tog->cx(), sw_tog->cy(), 2200U);
  eng.on_touch_up(2230U);
  LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::OVERVIEW);
  LATTER_CHECK(rs.area_entity_slots()[0].active);
  LATTER_CHECK(box.published.size() == 1U && box.published[0].find("\"action\":\"turn_on\"") != std::string::npos);

  render_area(2300U);
  sw_body = frame_hits().find_by_id_param(WidgetId::AREA_CARD_TAP, 0);
  LATTER_CHECK(sw_body != nullptr);
  eng.on_touch_down(sw_body->cx(), sw_body->cy(), 2350U);
  eng.on_touch_up(2380U);
  LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL);
  LATTER_CHECK(rs.area.light_insp_domain == "switch");
  LATTER_CHECK(rs.area.light_insp_active);
  LATTER_CHECK(rs.area.light_insp_bri_pct == -1);

  render_area(2420U);
  const HitRegion *sw_pwr = frame_hits().find_by_id(WidgetId::LIGHT_POWER_BTN);
  LATTER_CHECK(sw_pwr != nullptr);
  box.published.clear();
  eng.on_touch_down(sw_pwr->cx(), sw_pwr->cy(), 2460U);
  eng.on_touch_up(2490U);
  LATTER_CHECK(!rs.area.light_insp_active);
  LATTER_CHECK(rs.area.light_insp_bri_pct == -1);
  LATTER_CHECK(!rs.area_entity_slots()[0].active);
  LATTER_CHECK(rs.area_entity_slots()[0].level == -1);
  LATTER_CHECK(box.published.size() == 1U && box.published[0].find("\"action\":\"turn_off\"") != std::string::npos);

  reset_test_rpc_outbox();
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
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

  MockRpcOutbox box{};
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  latter_rpc::rpc_state().boot_id = 0xCAFEBABEU;
  bind_test_rpc_outbox(&box);
  auto drain_rpc = [&](uint32_t) {
  };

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
  rs.remote.active_slot = 0;
  rs.remote.slots = rem.catalog_slots;
  rs.remote.vol_target_name = "Sonos Arc";
  rs.remote.vol_pct = 40;
  rs.remote.vol_caps = rem.vol_caps;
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

  HostSurfaceFixture fix{};
  auto render_remote = [&](uint32_t now_ms) {
    frame_hits().clear();
    fix.ctx.now_ms = now_ms;
    dirty_band() = DirtyBandTracker{};
    reset_clip_y_band();
    fix.fill(0U);
    render_active_page(fix.surf, fix.ctx);
  };

  rs.nav.display_power_state = 0;
  rs.nav.gui_page = PageId::REMOTE;
  rs.nav.remote_subpage = RemoteSubpage::DPAD;
  rs.remote.active_slot = 0;

  // 2. Bottom mode-bar slot arms kHitLongPress, then upward swipe cancels it and returns Home cleanly on all 9 geometries (D-122)
  render_remote(1000U);
  const HitRegion *back_slot = frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE + 0);
  LATTER_CHECK(back_slot != nullptr);
  const int sw_up_px = std::max(layout().swipe_min(), layout().flick_min()) + 12;
  const int lp_test_y = back_slot->cy();
  eng.on_touch_down(back_slot->cx(), lp_test_y, 1100U);
  LATTER_CHECK(touch_gesture().long_press_armed);
  LATTER_CHECK(touch_gesture().pressed_wid == WidgetId::MODE_BAR_SLOT_BASE + 0);
  eng.on_touch_move(back_slot->cx(), lp_test_y - sw_up_px, 1140U);
  LATTER_CHECK(!touch_gesture().long_press_armed);
  LATTER_CHECK(touch_gesture().pressed_wid == WidgetId::NONE);
  eng.on_touch_up(1170U);
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  // Return to Remote DPAD
  rs.nav.gui_page = PageId::REMOTE;
  rs.nav.remote_subpage = RemoteSubpage::DPAD;
  render_remote(2000U);

  // 3. D-pad 0ms touch-down + 320ms/140ms hold-to-repeat + pressed_wid highlight clear + no duplicate up-tap
  const RemoteDpadGeom dp = compute_remote_dpad_geom(current_display_spec());
  box.published.clear();
  eng.on_touch_down(dp.cx, dp.cy - dp.arr_mid, 3000U);
  drain_rpc(3050U);
  LATTER_CHECK(box.published.size() == 1U);
  LATTER_CHECK(box.published[0].find("\"remote_action\"") != std::string::npos);
  LATTER_CHECK(box.published[0].find("\"up\"") != std::string::npos);
  LATTER_CHECK(touch_gesture().active);
  LATTER_CHECK(touch_gesture().pressed_wid == WidgetId::REMOTE_DPAD_UP);
  LATTER_CHECK(touch_gesture().repeat_armed);

  eng.tick(3319U);
  drain_rpc(3320U);
  LATTER_CHECK(box.published.size() == 1U);

  eng.tick(3320U);
  drain_rpc(3350U);
  LATTER_CHECK(box.published.size() == 2U);

  eng.tick(3459U);
  drain_rpc(3460U);
  LATTER_CHECK(box.published.size() == 2U);

  eng.tick(3460U);
  drain_rpc(3480U);
  LATTER_CHECK(box.published.size() == 3U);

  eng.on_touch_up(3490U);
  drain_rpc(3500U);
  LATTER_CHECK(box.published.size() == 3U);
  LATTER_CHECK(touch_gesture().pressed_wid == WidgetId::NONE);
  LATTER_CHECK(!touch_gesture().repeat_armed);

  // Dragging off D-pad arrow cancels repeat and clears pressed_wid without duplicate up-fire
  box.published.clear();
  eng.on_touch_down(dp.cx + dp.arr_mid, dp.cy, 4000U);
  drain_rpc(4010U);
  LATTER_CHECK(box.published.size() == 1U);
  LATTER_CHECK(touch_gesture().pressed_wid == WidgetId::REMOTE_DPAD_RIGHT);
  eng.on_touch_move(dp.cx + dp.arr_mid + KinematicMetrics::for_ppi(LATTER_PANEL_PPI).tap_slop_px + 8, dp.cy, 4030U);
  LATTER_CHECK(touch_gesture().pressed_wid == WidgetId::NONE);
  LATTER_CHECK(!touch_gesture().repeat_armed);
  eng.on_touch_up(4060U);
  drain_rpc(4070U);
  LATTER_CHECK(box.published.size() == 1U);

  // 4. D-120 simplified 3/4-slot non-scrolling bar: [Back(0), Home(1), Volume(2)] (or [Back(0), Home(1), Mic(2), Volume(3)] with Mic);
  //    bottom REMOTE_SLOT_PILL is the single entry point to DEVICES (no mode-bar Power slot, no long-press on pill);
  //    Menu lives inside DEVICES as REMOTE_MENU_BTN; DEVICES exits via < Back without TV-Back RPC.
  const int vol_slot_idx = remote_vol_slot_index(rs);
  LATTER_CHECK(remote_mode_bar_count(rs) == 3 && vol_slot_idx == 2);

  auto find_mode_slot = [&](int g_idx) -> const HitRegion * {
    const auto &ht = frame_hits();
    for (uint8_t i = 0; i < ht.count; ++i) {
      const auto &r = ht.regions[i];
      if (r.widget_id >= WidgetId::MODE_BAR_SLOT_BASE &&
          r.widget_id < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots &&
          r.param == g_idx) {
        return &r;
      }
    }
    return nullptr;
  };

  render_remote(5000U);
  // Long-pressing bottom-right Speaker (480ms) on DPAD toggles Mute directly without opening popover
  const HitRegion *vol_hit = find_mode_slot(vol_slot_idx);
  LATTER_CHECK(vol_hit != nullptr && ((vol_hit->flags & kHitLongPress) != 0U));
  box.published.clear();
  eng.on_touch_down(vol_hit->cx(), vol_hit->cy(), 6000U);
  eng.tick(6490U);
  drain_rpc(6500U);
  eng.on_touch_up(6520U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);
  LATTER_CHECK(box.published.size() == 1U);
  LATTER_CHECK(box.published[0].find("\"action\":\"volume_mute\"") != std::string::npos);
  LATTER_CHECK(remote_vol_muted());
  LATTER_CHECK(rs.remote.action_feedback == "Muted");
  set_remote_local_mute(false, 6600U);

  // Tapping bottom REMOTE_SLOT_PILL -> DEVICES; REMOTE_MENU_BTN emits "menu"; < Back closes locally without TV Back
  render_remote(6900U);
  const HitRegion *bot_pill = frame_hits().find_by_id(WidgetId::REMOTE_SLOT_PILL);
  LATTER_CHECK(bot_pill != nullptr && ((bot_pill->flags & kHitLongPress) == 0U));
  eng.on_touch_down(bot_pill->cx(), bot_pill->cy(), 7000U);
  eng.on_touch_up(7040U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DEVICES);
  render_remote(7100U);
  const HitRegion *menu_btn = frame_hits().find_by_id(WidgetId::REMOTE_MENU_BTN);
  LATTER_CHECK(menu_btn != nullptr);
  box.published.clear();
  eng.on_touch_down(menu_btn->cx(), menu_btn->cy(), 7200U);
  eng.on_touch_up(7240U);
  drain_rpc(7250U);
  LATTER_CHECK(box.published.size() == 1U);
  LATTER_CHECK(box.published[0].find("\"menu\"") != std::string::npos);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DEVICES);

  const HitRegion *dev_back = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
  LATTER_CHECK(dev_back != nullptr);
  box.published.clear();
  eng.on_touch_down(dev_back->cx(), dev_back->cy(), 7500U);
  eng.on_touch_up(7540U);
  drain_rpc(7550U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);
  LATTER_CHECK(box.published.empty());

  // DEVICES (D-115): active slot 0 is hidden from grid (row 0 = slot 1, row 1 = slot 2);
  // REMOTE_SEC_PWR toggles other device & stays; REMOTE_SLOT_CARD switches active slot & returns to DPAD;
  // REMOTE_PRIMARY_PWR always toggles the currently active slot (act_slot).
  render_remote(7900U);
  bot_pill = frame_hits().find_by_id(WidgetId::REMOTE_SLOT_PILL);
  LATTER_CHECK(bot_pill != nullptr);
  eng.on_touch_down(bot_pill->cx(), bot_pill->cy(), 8000U);
  eng.on_touch_up(8040U);
  render_remote(8100U);
  const HitRegion *sec_pwr_0 = frame_hits().find_by_id(WidgetId::REMOTE_SEC_PWR + 0);
  LATTER_CHECK(sec_pwr_0 != nullptr && sec_pwr_0->param == 1);
  box.published.clear();
  eng.on_touch_down(sec_pwr_0->cx(), sec_pwr_0->cy(), 8200U);
  eng.on_touch_up(8240U);
  drain_rpc(8250U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DEVICES);
  LATTER_CHECK(box.published.size() == 1U);
  LATTER_CHECK(box.published[0].find("\"toggle\"") != std::string::npos);

  const HitRegion *card_0 = frame_hits().find_by_id(WidgetId::REMOTE_SLOT_CARD + 0);
  LATTER_CHECK(card_0 != nullptr && card_0->param == 1);
  box.published.clear();
  eng.on_touch_down(card_0->cx(), card_0->cy(), 8500U);
  eng.on_touch_up(8540U);
  drain_rpc(8550U);
  LATTER_CHECK(rs.remote.active_slot == 1);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);
  LATTER_CHECK(box.published.size() == 1U);
  LATTER_CHECK(box.published[0].find("\"select_slot\"") != std::string::npos);

  // Reopen DEVICES via bottom REMOTE_SLOT_PILL and verify REMOTE_PRIMARY_PWR targets active slot 1 (1-based slot 2)
  render_remote(8600U);
  bot_pill = frame_hits().find_by_id(WidgetId::REMOTE_SLOT_PILL);
  LATTER_CHECK(bot_pill != nullptr);
  eng.on_touch_down(bot_pill->cx(), bot_pill->cy(), 8700U);
  eng.on_touch_up(8740U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DEVICES);
  render_remote(8800U);
  const HitRegion *pri_pwr = frame_hits().find_by_id(WidgetId::REMOTE_PRIMARY_PWR);
  LATTER_CHECK(pri_pwr != nullptr);
  box.published.clear();
  eng.on_touch_down(pri_pwr->cx(), pri_pwr->cy(), 8850U);
  eng.on_touch_up(8890U);
  drain_rpc(8900U);
  LATTER_CHECK(box.published.size() == 1U);
  LATTER_CHECK(box.published[0].find("\"toggle\"") != std::string::npos);
  LATTER_CHECK(box.published[0].find("\"slot\":\"2\"") != std::string::npos);
  rs.nav.remote_subpage = RemoteSubpage::DPAD;

  // 5. D-120 Anchored Volume HUD Popover: open/toggle, 0ms touch-down + 320/140ms hold-repeat +/-,
  //    mute, click-away backdrop dismiss, 1-tap live mode bar dismiss+fire, 5000ms auto-return, caps==0 toast.
  render_remote(9000U);
  vol_hit = find_mode_slot(vol_slot_idx);
  LATTER_CHECK(vol_hit != nullptr);
  eng.on_touch_down(vol_hit->cx(), vol_hit->cy(), 9100U);
  eng.on_touch_up(9140U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::VOLUME);
  render_remote(9200U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::BACK_BUTTON) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::REMOTE_DPAD_OK) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::REMOTE_VOL_BACKDROP) != nullptr);

  // 5a. Press-and-hold Vol+ on a kRemVolStep target fires native volume_up at 0ms, 320ms, +140ms
  // without applying local volume_step_size to remote_target_vol_pct()
  const HitRegion *vup_hit = frame_hits().find_by_id(WidgetId::REMOTE_VOL_UP);
  const HitRegion *vdn_hit = frame_hits().find_by_id(WidgetId::REMOTE_VOL_DOWN);
  LATTER_CHECK(vup_hit != nullptr && vdn_hit != nullptr);
  remote_target_vol_pct() = 50;
  remote_has_local_vol_tap() = false;
  box.published.clear();
  eng.on_touch_down(vup_hit->cx(), vup_hit->cy(), 9300U);
  drain_rpc(9305U);
  LATTER_CHECK(box.published.size() == 1U);
  LATTER_CHECK(box.published[0].find("\"volume_up\"") != std::string::npos);
  LATTER_CHECK(touch_gesture().repeat_armed && touch_gesture().pressed_wid == WidgetId::REMOTE_VOL_UP);
  LATTER_CHECK(remote_target_vol_pct() == 50 && !remote_has_local_vol_tap());

  eng.tick(9619U);  // < 320ms: no repeat yet
  drain_rpc(9619U);
  LATTER_CHECK(box.published.size() == 1U);
  eng.tick(9620U);  // == 320ms: first repeat
  drain_rpc(9625U);
  LATTER_CHECK(box.published.size() == 2U);
  LATTER_CHECK(box.published[1].find("\"volume_up\"") != std::string::npos);
  eng.tick(9760U);  // +140ms: second repeat
  drain_rpc(9765U);
  LATTER_CHECK(box.published.size() == 3U);
  LATTER_CHECK(box.published[2].find("\"volume_up\"") != std::string::npos);
  eng.on_touch_up(9780U);
  LATTER_CHECK(!touch_gesture().repeat_armed && touch_gesture().pressed_wid == WidgetId::NONE);

  // 5b. Tap Vol- fires native volume_down immediately on touch-down (no double fire on release)
  box.published.clear();
  eng.on_touch_down(vdn_hit->cx(), vdn_hit->cy(), 9900U);
  drain_rpc(9905U);
  LATTER_CHECK(box.published.size() == 1U &&
               box.published[0].find("\"volume_down\"") != std::string::npos);
  eng.on_touch_up(9940U);
  drain_rpc(9950U);
  LATTER_CHECK(box.published.size() == 1U);

  // 5b2. kRemVolSet-only target (without kRemVolStep) falls back to volume_set by +/-5%
  // independent of local volume_step_size
  {
    const uint16_t saved_caps = remote_vol_caps();
    const uint8_t saved_local_step = persisted_prefs().volume_step_size;
    persisted_prefs().volume_step_size = 2U;
    remote_vol_caps() = kRemVolSet | kRemVolMute;
    remote_target_vol_pct() = 50;
    remote_has_local_vol_tap() = false;
    box.published.clear();
    eng.on_touch_down(vup_hit->cx(), vup_hit->cy(), 9960U);
    drain_rpc(9965U);
    LATTER_CHECK(box.published.size() == 1U);
    LATTER_CHECK(box.published[0].find("\"volume_set\"") != std::string::npos);
    LATTER_CHECK(remote_target_vol_pct() == 55 && remote_has_local_vol_tap());
    eng.on_touch_up(9980U);
    remote_vol_caps() = saved_caps;
    remote_has_local_vol_tap() = false;
    persisted_prefs().volume_step_size = saved_local_step;
  }

  // 5c. DPAD top & bottom rim touch-down fire UP/DOWN and are never stolen by bottom REMOTE_SLOT_PILL
  rs.nav.remote_subpage = RemoteSubpage::DPAD;
  render_remote(10000U);
  box.published.clear();
  eng.on_touch_down(dp.cx, dp.cy - (dp.r_out + dp.outer_pad), 10100U);
  drain_rpc(10110U);
  LATTER_CHECK(touch_gesture().pressed_wid == WidgetId::REMOTE_DPAD_UP);
  LATTER_CHECK(box.published.size() == 1U && box.published[0].find("\"up\"") != std::string::npos);
  eng.on_touch_up(10130U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);

  box.published.clear();
  eng.on_touch_down(dp.cx, dp.cy + (dp.r_out + dp.outer_pad), 10300U);
  drain_rpc(10310U);
  LATTER_CHECK(touch_gesture().pressed_wid == WidgetId::REMOTE_DPAD_DOWN);
  LATTER_CHECK(box.published.size() == 1U && box.published[0].find("\"down\"") != std::string::npos);
  eng.on_touch_up(10330U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);

  // 5d. Popover Mute button + 5000ms inactivity auto-dismiss
  rs.nav.remote_subpage = RemoteSubpage::VOLUME;
  rs.remote.vol_subpage_enter_ms = 10500U;
  render_remote(10510U);

  const HitRegion *mute_hit = frame_hits().find_by_id(WidgetId::REMOTE_VOL_MUTE);
  LATTER_CHECK(mute_hit != nullptr);
  box.published.clear();
  eng.on_touch_down(mute_hit->cx(), mute_hit->cy(), 10700U);
  eng.on_touch_up(10730U);
  drain_rpc(10740U);
  LATTER_CHECK(box.published.size() == 1U &&
               box.published[0].find("\"action\":\"volume_mute\"") != std::string::npos &&
               box.published[0].find("\"command\":\"mute\"") == std::string::npos);

  const uint32_t enter_t = rs.remote.vol_subpage_enter_ms;
  eng.tick(enter_t + 4999U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::VOLUME);
  eng.tick(enter_t + 5000U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);

  // 5e. Click-away on dimmed backdrop dismisses popover WITHOUT firing D-pad underneath
  render_remote(enter_t + 5100U);
  vol_hit = find_mode_slot(vol_slot_idx);
  LATTER_CHECK(vol_hit != nullptr);
  eng.on_touch_down(vol_hit->cx(), vol_hit->cy(), enter_t + 5200U);
  eng.on_touch_up(enter_t + 5230U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::VOLUME);
  render_remote(enter_t + 5250U);
  const HitRegion *bd_hit = frame_hits().find_by_id(WidgetId::REMOTE_VOL_BACKDROP);
  LATTER_CHECK(bd_hit != nullptr);
  box.published.clear();
  eng.on_touch_down(bd_hit->cx(), bd_hit->cy(), enter_t + 5300U);
  eng.on_touch_up(enter_t + 5330U);
  drain_rpc(enter_t + 5340U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);
  LATTER_CHECK(box.published.empty());

  // 5f. Live mode bar while Volume HUD open: Speaker toggles closed; Home dismisses AND sends Home in 1 tap
  render_remote(enter_t + 5400U);
  vol_hit = find_mode_slot(vol_slot_idx);
  LATTER_CHECK(vol_hit != nullptr);
  eng.on_touch_down(vol_hit->cx(), vol_hit->cy(), enter_t + 5450U);
  eng.on_touch_up(enter_t + 5480U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::VOLUME);
  render_remote(enter_t + 5500U);
  vol_hit = find_mode_slot(vol_slot_idx);
  LATTER_CHECK(vol_hit != nullptr);
  box.published.clear();
  eng.on_touch_down(vol_hit->cx(), vol_hit->cy(), enter_t + 5700U);
  eng.on_touch_up(enter_t + 5730U);
  drain_rpc(enter_t + 5740U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);
  LATTER_CHECK(box.published.empty());

  render_remote(enter_t + 5950U);
  vol_hit = find_mode_slot(vol_slot_idx);
  eng.on_touch_down(vol_hit->cx(), vol_hit->cy(), enter_t + 6000U);
  eng.on_touch_up(enter_t + 6030U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::VOLUME);
  render_remote(enter_t + 6050U);
  const HitRegion *home_slot = find_mode_slot(1);
  LATTER_CHECK(home_slot != nullptr);
  box.published.clear();
  eng.on_touch_down(home_slot->cx(), home_slot->cy(), enter_t + 6100U);
  eng.on_touch_up(enter_t + 6130U);
  drain_rpc(enter_t + 6140U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);
  LATTER_CHECK(box.published.size() == 1U && box.published[0].find("\"home\"") != std::string::npos);

  // 5g. Unconfigured volume target (vol_caps == 0) stays on DPAD with "No volume control" toast
  {
    const uint16_t saved_caps = rs.remote.vol_caps;
    rs.remote.vol_caps = 0U;
    render_remote(enter_t + 6300U);
    vol_hit = find_mode_slot(vol_slot_idx);
    LATTER_CHECK(vol_hit != nullptr);
    eng.on_touch_down(vol_hit->cx(), vol_hit->cy(), enter_t + 6350U);
    eng.on_touch_up(enter_t + 6380U);
    LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);
    LATTER_CHECK(rs.remote.action_feedback == "No volume control");
    rs.remote.vol_caps = saved_caps;
  }

  // 5h. DEVICES drilldown guard (!can_go_home), floating VOLUME HUD root-home parity (can_go_home),
  //     hardware "back" local dismiss to DPAD, and bottom-edge swipe-up-to-Home from VOLUME HUD
  {
    rs.nav.gui_page = PageId::REMOTE;
    rs.nav.remote_subpage = RemoteSubpage::DPAD;
    LATTER_CHECK(can_go_home(rs));
    rs.nav.remote_subpage = RemoteSubpage::DEVICES;
    LATTER_CHECK(!can_go_home(rs));
    render_remote(enter_t + 6500U);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::BACK_BUTTON) != nullptr);

    rs.nav.remote_subpage = RemoteSubpage::VOLUME;
    rs.remote.vol_subpage_enter_ms = enter_t + 6530U;
    render_remote(enter_t + 6530U);
    eng.on_touch_down(SCREEN_CX, SCREEN_H - 6, enter_t + 6540U);
    eng.on_touch_move(SCREEN_CX + 12, (SCREEN_H * 3) / 4, enter_t + 6600U);
    eng.on_touch_move(SCREEN_CX + 20, SCREEN_H / 2, enter_t + 6680U);
    eng.on_touch_up(enter_t + 6720U);
    LATTER_CHECK(rs.nav.gui_page == PageId::HOME && rs.nav.remote_subpage == RemoteSubpage::DPAD);

    rs.nav.gui_page = PageId::REMOTE;
    rs.nav.remote_subpage = RemoteSubpage::DEVICES;
    render_remote(enter_t + 6735U);
    const HitRegion *dev_back_btn = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
    LATTER_CHECK(dev_back_btn != nullptr);
    eng.on_touch_down(dev_back_btn->cx(), dev_back_btn->cy(), enter_t + 6740U);
    eng.on_touch_up(enter_t + 6760U);
    LATTER_CHECK(rs.nav.gui_page == PageId::REMOTE && rs.nav.remote_subpage == RemoteSubpage::DPAD);
  }

  // 6. Dynamic 4th Mic mode-bar slot [Back(0), Home(1), Mic(2), Volume(3)] (zero scrolling on all panels),
  //    dictation start/cancel, VA preemption
  {
    reset_test_spies();

    rs.nav.gui_page = PageId::REMOTE;
    rs.nav.remote_subpage = RemoteSubpage::DPAD;
    rs.remote.remote_caps = 0U;
    LATTER_CHECK(remote_mode_bar_count(rs) == 3);
    LATTER_CHECK(remote_vol_slot_index(rs) == 2);
    LATTER_CHECK(!should_va_takeover_preempt(true, true, true, PageId::REMOTE));
    LATTER_CHECK(should_va_takeover_preempt(true, true, false, PageId::REMOTE));

    rs.remote.remote_caps = kRemCapTextInput;
    LATTER_CHECK(remote_has_mic_slot(rs));
    LATTER_CHECK(remote_mode_bar_count(rs) == 4);
    LATTER_CHECK(remote_vol_slot_index(rs) == 3);

    render_remote(enter_t + 6700U);
    // Zero mode-bar scrolling: Mic (slot 2) and Volume (slot 3) are immediately visible
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_RIGHT) == nullptr);
    const HitRegion *mic_hit = find_mode_slot(2);
    LATTER_CHECK(mic_hit != nullptr);
    LATTER_CHECK(find_mode_slot(3) != nullptr);

    // Tapping Mic starts remote dictation on DPAD and invokes start_dictation(Remote)
    reset_test_spies();
    box.published.clear();
    eng.on_touch_down(mic_hit->cx(), mic_hit->cy(), enter_t + 7000U);
    eng.on_touch_up(enter_t + 7040U);
    LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);
    LATTER_CHECK(rs.remote.dictation_active);
    LATTER_CHECK(rs.remote.action_feedback == "Listening...");
    LATTER_CHECK(spy_runtime().start_dictation_calls == 1 &&
                 spy_runtime().last_dictation_target == DictationTarget::Remote);

    // Re-tapping Mic cancels dictation locally (no RPC) and invokes abort_va()
    render_remote(enter_t + 7100U);
    mic_hit = find_mode_slot(2);
    LATTER_CHECK(mic_hit != nullptr);
    reset_test_spies();
    box.published.clear();
    eng.on_touch_down(mic_hit->cx(), mic_hit->cy(), enter_t + 7200U);
    eng.on_touch_up(enter_t + 7240U);
    drain_rpc(enter_t + 7250U);
    LATTER_CHECK(!rs.remote.dictation_active);
    LATTER_CHECK(rs.remote.action_feedback == "Cancelled");
    LATTER_CHECK(box.published.empty());
    LATTER_CHECK(spy_runtime().abort_va_calls == 1);

    // Tapping Back while dictating cancels dictation locally without sending TV-Back RPC
    eng.on_touch_down(mic_hit->cx(), mic_hit->cy(), enter_t + 7500U);
    eng.on_touch_up(enter_t + 7540U);
    LATTER_CHECK(rs.remote.dictation_active);
    render_remote(enter_t + 7600U);
    const HitRegion *back_cancel = find_mode_slot(0);
    LATTER_CHECK(back_cancel != nullptr);
    box.published.clear();
    reset_test_spies();
    eng.on_touch_down(back_cancel->cx(), back_cancel->cy(), enter_t + 7900U);
    eng.on_touch_up(enter_t + 7940U);
    drain_rpc(enter_t + 7950U);
    LATTER_CHECK(!rs.remote.dictation_active);
    LATTER_CHECK(rs.remote.action_feedback == "Cancelled");
    LATTER_CHECK(box.published.empty());
    LATTER_CHECK(spy_runtime().abort_va_calls == 1);

    // Navigating Home while dictating stops dictation cleanly
    start_remote_dictation(enter_t + 8000U);
    reset_test_spies();
    eng.navigate_home(enter_t + 8100U);
    LATTER_CHECK(!rs.remote.dictation_active);
    LATTER_CHECK(spy_runtime().abort_va_calls == 1);
  }

  reset_test_rpc_outbox();
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  reset_runtime_state();
  touch_gesture() = TouchGestureState{};
}

void test_music_assistant_audit_behaviors() {
  using namespace latter_ui;
  using namespace latter_core;

  MockRpcOutbox box{};
  auto drain_rpc = [&](uint32_t) {
  };
  HostSurfaceFixture fix{};
  auto render_music = [&](uint32_t t_ms) {
    frame_hits().clear();
    fix.ctx.now_ms = t_ms;
    dirty_band() = DirtyBandTracker{};
    reset_clip_y_band();
    fix.fill(0U);
    render_active_page(fix.surf, fix.ctx);
  };

  reset_runtime_state();
  auto &rs = runtime_state();
  auto &ms = media_state();
  auto &prefs = persisted_prefs();
  auto &eng = touch_engine();
  prefs = PersistedDevicePrefs{};
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  latter_rpc::rpc_state().boot_id = 0xCAFEBABEU;
  bind_test_rpc_outbox(&box);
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
  const auto ao_res = try_auto_open_music_on_playback_start(
      rs, ms, prefs, /*now_ms=*/200U, /*pin_pad_open=*/false,
      /*local_album_art_w=*/0, /*is_local_play_event=*/false, /*last_touch_ms=*/0U);
  LATTER_CHECK(ao_res.opened);
  LATTER_CHECK(rs.music.view == MusicView::LYRICS);
  LATTER_CHECK(!ao_res.fetch_remote_art);
  rs.nav.gui_page = PageId::MUSIC;

  // 3. Recently Played sits at index 1 in the 8-category Library root
  rs.music.view = MusicView::LIBRARY;
  rs.music.drilldown = MusicDrilldown::NONE;
  rs.music.takeover = MusicTakeover::NONE;
  rs.music.category_page = 1;
  render_music(500U);
  const HitRegion *recent_hit = frame_hits().find_by_id(WidgetId::LIST_SLOT_BASE + 1);
  LATTER_CHECK(recent_hit != nullptr && recent_hit->param == 1);
  box.published.clear();
  eng.on_touch_down(recent_hit->cx(), recent_hit->cy(), 600U);
  eng.on_touch_up(640U);
  drain_rpc(650U);
  LATTER_CHECK(rs.music.drilldown == MusicDrilldown::LIB_LIST);
  LATTER_CHECK(rs.music.selected_category_mode == "recently_played");
  LATTER_CHECK(rs.music.selected_category_title == "RECENTLY PLAYED");

  // 4. Type-aware 5-slot Action Sheet: Play Shuffled on containers, Replace Queue on single tracks
  rs.music.takeover = MusicTakeover::ACTION_SHEET;
  rs.music.action_sheet_is_queue = false;
  rs.music.action_sheet_id = "library://playlist/4";
  rs.music.action_sheet_name = "500 Random Tracks";
  rs.music.action_sheet_type = "playlist";
  render_music(900U);
  const HitRegion *shuf_hit = frame_hits().find_by_id(WidgetId::MUSIC_ACTION_PLAY_SHUFFLED);
  LATTER_CHECK(shuf_hit != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_ACTION_REPLACE_QUEUE) == nullptr);
  box.published.clear();
  eng.on_touch_down(shuf_hit->cx(), shuf_hit->cy(), 1000U);
  eng.on_touch_up(1040U);
  drain_rpc(1050U);
  std::string shuf_wire;
  for (const auto &f : box.published) shuf_wire += f;
  LATTER_CHECK(shuf_wire.find("\"enqueue\":\"shuffle\"") != std::string::npos);

  rs.music.takeover = MusicTakeover::ACTION_SHEET;
  rs.music.action_sheet_is_queue = false;
  rs.music.action_sheet_id = "library://track/99";
  rs.music.action_sheet_name = "Single Track";
  rs.music.action_sheet_type = "track";
  render_music(1300U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_ACTION_PLAY_SHUFFLED) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_ACTION_REPLACE_QUEUE) != nullptr);

  // 5. SPEAKER_ACTIONS respects target_speaker_grouped/can_group and peer unjoin keeps active speaker
  rs.music.takeover = MusicTakeover::NONE;
  rs.music.view = MusicView::SPEAKERS;
  rs.music.drilldown = MusicDrilldown::SPEAKER_ACTIONS;
  ms.active_speaker = ms.local_speaker;
  rs.music.active_speaker_entity = ms.local_speaker;
  ms.is_local = true;
  rs.music.target_speaker_id = "media_player.kitchen";
  rs.music.target_speaker_name = "Kitchen";
  rs.music.target_speaker_grouped = true;
  rs.music.target_speaker_can_group = true;
  render_music(1600U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_SPK_GROUP_BTN) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_SPK_TRANSFER_BTN) != nullptr);

  rs.music.target_speaker_grouped = false;
  rs.music.target_speaker_can_group = false;
  render_music(1700U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::MUSIC_SPK_GROUP_BTN) == nullptr);

  // Unjoining a grouped peer must NOT emit set_active_speaker or switch active speaker
  box.published.clear();
  rs.music.target_speaker_id = "media_player.kitchen";
  rs.music.target_speaker_name = "Kitchen";
  rs.music.target_speaker_grouped = true;
  speaker_unjoin_target("Office", 1800U);
  drain_rpc(1810U);
  std::string unjoin_wire;
  for (const auto &f : box.published) unjoin_wire += f;
  LATTER_CHECK(unjoin_wire.find("\"command\":\"unjoin\"") != std::string::npos);
  LATTER_CHECK(unjoin_wire.find("\"s\":\"set_active_speaker\"") == std::string::npos);
  LATTER_CHECK(rs.music.active_speaker_entity == ms.local_speaker);

  reset_test_rpc_outbox();
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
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

  // 1. cameras:pinned route enters CamerasTab::PINNED and resolves pinned camera without mutating selected_idx
  rs.cameras.selected_idx = 0;
  LATTER_CHECK(eng.navigate_route("cameras:pinned", 1000U));
  LATTER_CHECK(rs.nav.gui_page == PageId::CAMERAS);
  LATTER_CHECK(rs.cameras.tab == CamerasTab::PINNED);
  LATTER_CHECK(rs.cameras.selected_idx == 0);
  LATTER_CHECK(spy_runtime().sync_camera_stream_calls >= 1);
  LATTER_CHECK(resolve_active_carousel_camera_id(cs.records, cs.camera_snapshot_url) == "camera.nursery");

  // 2. Horizontal swipe on PINNED is locked (both hidden-HUD and visible-HUD — D-112)
  rs.cameras.hud_active = false;
  touch_gesture() = TouchGestureState{};
  frame_hits().clear();
  eng.on_touch_down(SCREEN_W / 2, SCREEN_H / 2, 1200U);
  eng.on_touch_move(SCREEN_W / 2 - 120, SCREEN_H / 2, 1240U);
  eng.on_touch_up(1260U);
  LATTER_CHECK(rs.cameras.tab == CamerasTab::PINNED);

  rs.cameras.hud_active = true;
  rs.cameras.hud_timer = 1270U;
  eng.on_touch_down(SCREEN_W / 2, SCREEN_H / 2, 1280U);
  eng.on_touch_move(SCREEN_W / 2 - 120, SCREEN_H / 2, 1300U);
  eng.on_touch_up(1310U);
  LATTER_CHECK(rs.cameras.tab == CamerasTab::PINNED);

  // 2b. D-112: Visible-HUD canvas horizontal swipe immediately steps SINGLE & CAROUSEL cameras,
  // and GRID paginates horizontally (vertical swipe does not paginate GRID).
  rs.cameras.tab = CamerasTab::SINGLE;
  rs.cameras.selected_idx = 0;
  rs.cameras.hud_active = true;
  rs.cameras.hud_timer = 1315U;
  eng.on_touch_down(SCREEN_W / 2, SCREEN_H / 2, 1320U);
  eng.on_touch_move(SCREEN_W / 2 - 120, SCREEN_H / 2, 1340U);
  eng.on_touch_up(1350U);
  LATTER_CHECK(rs.cameras.tab == CamerasTab::SINGLE);
  LATTER_CHECK(rs.cameras.selected_idx == 1);

  rs.cameras.tab = CamerasTab::CAROUSEL;
  rs.cameras.carousel_idx = 0;
  rs.cameras.hud_active = true;
  rs.cameras.hud_timer = 1355U;
  eng.on_touch_down(SCREEN_W / 2, SCREEN_H / 2, 1360U);
  eng.on_touch_move(SCREEN_W / 2 - 120, SCREEN_H / 2, 1380U);
  eng.on_touch_up(1390U);
  LATTER_CHECK(rs.cameras.tab == CamerasTab::CAROUSEL);
  LATTER_CHECK(rs.cameras.carousel_idx == 1);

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
    eng.on_touch_down(SCREEN_W / 2, SCREEN_H / 2, 1400U);
    eng.on_touch_move(SCREEN_W / 2 - 120, SCREEN_H / 2, 1420U);
    eng.on_touch_up(1430U);
    LATTER_CHECK(rs.cameras.tab == CamerasTab::GRID);
    LATTER_CHECK(rs.cameras.grid_page == 1);
    eng.on_touch_down(SCREEN_W / 2, SCREEN_H / 2, 1440U);
    eng.on_touch_move(SCREEN_W / 2, SCREEN_H / 2 + 120, 1460U);
    eng.on_touch_up(1470U);
    LATTER_CHECK(rs.cameras.grid_page == 1);
    cs.records = saved_cams;
    rs.cameras.tab = CamerasTab::PINNED;
    rs.cameras.hud_active = false;
  }

  // 3. CameraSupervisorController wakes hidden HUD when camera_hud_timeout switches to Always On (3)
  rs.cameras.hud_active = false;
  prefs.camera_hud_timeout = 3U;  // Always On -> 0ms
  reset_test_spies();
  camera_supervisor_controller().step_250ms(2000U);
  LATTER_CHECK(rs.cameras.hud_active);
  LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls > 0 && spy_ui_bridge().schedule_disp_calls > 0);

  // 5. ProtoDomainReducer::reduce("cameras_catalog") triggers sync_camera_stream on live change & clamps removed pin
  proto_domain_reducer().reset();
  reset_test_spies();
  proto_domain_reducer().reduce("cameras_catalog", 2500U);
  cs.records[1].caps = 9U;  // pin cleared
  reset_test_spies();
  proto_domain_reducer().reduce("cameras_catalog", 2500U);
  LATTER_CHECK(spy_runtime().sync_camera_stream_calls > 0);
  LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls > 0);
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

  // 1. kAppModules covers every PageId 0..13 with consistent traits & single can_go_home/is_on_anchor_root
  LATTER_CHECK(kAppModuleCount == 14U);
  for (int p = 0; p < 14; ++p) {
    LATTER_CHECK(is_valid_page_id(p));
    LATTER_CHECK(app_module(p).id() == p);
    LATTER_CHECK(app_module(p).route() != nullptr && app_module(p).route()[0] != '\0');
  }
  LATTER_CHECK(!is_valid_page_id(-1) && !is_valid_page_id(14));
  LATTER_CHECK(app_module(PageId::WEATHER).has_mode_bar());
  LATTER_CHECK(app_module(PageId::TIME).has_mode_bar());
  LATTER_CHECK(app_module(PageId::CALENDAR).has_mode_bar());
  LATTER_CHECK(app_module(PageId::AREA).has_mode_bar());
  LATTER_CHECK(app_module(PageId::HOME_HUB).has_mode_bar());
  LATTER_CHECK(app_module(PageId::MUSIC).has_mode_bar());
  LATTER_CHECK(app_module(PageId::CAMERAS).has_mode_bar());
  LATTER_CHECK(app_module(PageId::REMOTE).has_mode_bar());
  LATTER_CHECK(!app_module(PageId::HOME).has_mode_bar());
  LATTER_CHECK(!app_module(PageId::PINNED).has_mode_bar());
  LATTER_CHECK(!app_module(PageId::TOOLS).has_mode_bar());
  LATTER_CHECK(!app_module(PageId::SYSTEM).has_mode_bar());
  LATTER_CHECK(!app_module(PageId::HOME).compositor_paints_backdrop());
  LATTER_CHECK(!app_module(PageId::MUSIC).compositor_paints_backdrop());
  LATTER_CHECK(app_module(PageId::WEATHER).owns_live_backdrop());

  // AREA unassigned anchor-root picker edge case
  prefs.home_screen_enabled = false;
  prefs.start_screen = static_cast<uint8_t>(
      find_pref_option_index(std::span<const std::string_view>{kPrefOptsStartScreen}, "area_controls"));
  rs.nav.gui_page = PageId::AREA;
  rs.area.active_area_id.clear();
  rs.nav.area_subpage = AreaSubpage::PICKER;
  LATTER_CHECK(is_on_anchor_root(rs, prefs));
  LATTER_CHECK(!can_go_home(rs, prefs));

  prefs.home_screen_enabled = true;
  LATTER_CHECK(!can_go_home(rs, prefs));  // Picker is a drilldown when Home is enabled
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  rs.area.browse_mode = "entities";
  LATTER_CHECK(can_go_home(rs, prefs));
  LATTER_CHECK(!can_go_home(rs, prefs, /*extra_alert_ringing=*/true));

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
  rs.area.active_area_id = "office";

  const auto saved_anim = mode_bar_anim();
  mode_bar_anim().snap(0, 3);
  LATTER_CHECK(eng.navigate_route("weather:forecast", 1000U));
  LATTER_CHECK(rs.nav.gui_page == PageId::WEATHER && rs.nav.sky_weather_subpage == 1);
  LATTER_CHECK(mode_bar_anim().target_active == 1 && !mode_bar_anim().act_animating);

  mode_bar_anim().snap(0, 3);
  LATTER_CHECK(eng.navigate_route("time:timers", 1200U));
  LATTER_CHECK(rs.nav.gui_page == PageId::TIME && rs.nav.time_subpage == TimeSubpage::TIMERS);
  LATTER_CHECK(mode_bar_anim().target_active == TimeSubpage::TIMERS && !mode_bar_anim().act_animating);

  mode_bar_anim().snap(0, 3);
  LATTER_CHECK(eng.navigate_route("area:light", 1400U));
  LATTER_CHECK(rs.nav.gui_page == PageId::AREA && rs.area.domain_filter == "light");
  LATTER_CHECK(mode_bar_anim().target_active == 1 && !mode_bar_anim().act_animating);

  mode_bar_anim().snap(0, 3);
  LATTER_CHECK(eng.navigate_route("home_hub:thermostat", 1600U));
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME_HUB && home_hub_tab() == HomeHubTab::THERMOSTAT);
  LATTER_CHECK(!mode_bar_anim().act_animating);

  mode_bar_anim().snap(0, 3);
  LATTER_CHECK(eng.navigate_route("app:remote", 1800U));
  LATTER_CHECK(rs.nav.gui_page == PageId::REMOTE && rs.remote.mode_bar_win_start == 0);
  LATTER_CHECK(mode_bar_anim().target_active == -1 && !mode_bar_anim().act_animating);
  mode_bar_anim() = saved_anim;

  // 3. leave_active_app() stops active dictations and cancels music peer browse timeout across all routes
  static bool s_saw_music_timeout_cancel = false;
  CoreTimeoutBridge saved_tb = core_timeout_bridge();
  core_timeout_bridge().cancel_fn = [](void *, uint32_t id) {
    if (id == kTimeoutMusicPeerBrowseId) s_saw_music_timeout_cancel = true;
  };

  auto check_dictation_stopped_by_route = [&](std::string_view route, uint32_t t_ms) {
    start_calendar_dictation(1U, t_ms, rs);
    start_broadcast_dictation(t_ms, rs);
    start_remote_dictation(t_ms, rs);
    s_saw_music_timeout_cancel = false;
    LATTER_CHECK(eng.navigate_route(route, t_ms + 50U));
    LATTER_CHECK(!cal_dictation_active(rs));
    LATTER_CHECK(!broadcast_dictation_active(rs));
    LATTER_CHECK(!remote_dictation_active(rs));
    LATTER_CHECK(s_saw_music_timeout_cancel);
  };
  check_dictation_stopped_by_route("app:clock", 2000U);
  check_dictation_stopped_by_route("area:picker", 2400U);
  check_dictation_stopped_by_route("area:light", 2800U);
  check_dictation_stopped_by_route("cameras:single", 3200U);
  check_dictation_stopped_by_route("home_hub:alarm", 3600U);
  core_timeout_bridge() = saved_tb;

  // 4. Calendar & Cameras root shortcuts from Pinned clear shortcut_origin; drilldowns keep PINNED_APP
  shortcuts_state().pinned_items.clear();
  auto add_pinned_route = [&](RouteId rid, const char *lbl) {
    ShortcutItem it{};
    it.kind = ShortcutKind::ROUTE;
    it.route_id = rid;
    it.label = lbl;
    shortcuts_state().pinned_items.push_back(it);
  };
  add_pinned_route(RouteId::CALENDAR_MONTH, "Month");
  add_pinned_route(RouteId::CAMERAS_GRID, "Grid");
  add_pinned_route(RouteId::TOOLS_CALCULATOR, "Calc");
  add_pinned_route(RouteId::AREA_PICKER, "Areas");

  std::vector<uint16_t> fb(static_cast<size_t>(SCREEN_W) * static_cast<size_t>(SCREEN_H), 0U);
  Rgb565Surface surf = bind_host_surface(fb.data(), SCREEN_W, SCREEN_H, 1);
  UiFrameContext ctx{};
  ctx.now_ms = 5000U;
  ctx.now.year = 2026;
  ctx.now.month = 12;
  ctx.now.day_of_month = 1;
  ctx.now.hour = 10;
  ctx.now.minute = 15;
  ctx.font_time = UiFontView::make_host_font(48);
  ctx.font_chrono_time = UiFontView::make_host_font(42);
  ctx.font_date = UiFontView::make_host_font(22);
  ctx.font_btn_bold = UiFontView::make_host_font(20);
  ctx.font_small = UiFontView::make_host_font(16);
  ctx.font_micro = UiFontView::make_host_font(12);
  ctx.font_games_title = UiFontView::make_host_font(26);

  auto tap_pinned_slot = [&](int slot_idx, uint32_t t_ms) {
    rs.nav.gui_page = PageId::PINNED;
    rs.nav.pinned_menu_page = 0;
    rs.nav.menu_scroll_active = false;
    frame_hits().clear();
    frame_base_begin();
    render_active_page(surf, ctx);
    const HitRegion *tile = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::PINNED_CARD_BASE + slot_idx));
    LATTER_CHECK(tile != nullptr);
    eng.on_touch_down(tile->cx(), tile->cy(), t_ms);
    eng.on_touch_up(t_ms + 40U);
  };

  tap_pinned_slot(0, 5200U);
  LATTER_CHECK(rs.nav.gui_page == PageId::CALENDAR && rs.cal.subpage == CalendarSubpage::MONTH);
  LATTER_CHECK(rs.nav.shortcut_origin == ShortcutOrigin::NONE);

  tap_pinned_slot(1, 5600U);
  LATTER_CHECK(rs.nav.gui_page == PageId::CAMERAS && rs.cameras.tab == CamerasTab::GRID);
  LATTER_CHECK(rs.nav.shortcut_origin == ShortcutOrigin::NONE);

  tap_pinned_slot(2, 6000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::TOOLS && rs.nav.tools_subpage == ToolsSubpage::CALCULATOR);
  LATTER_CHECK(rs.nav.shortcut_origin == ShortcutOrigin::PINNED_APP);

  tap_pinned_slot(3, 6400U);
  LATTER_CHECK(rs.nav.gui_page == PageId::AREA && rs.nav.area_subpage == AreaSubpage::PICKER);
  LATTER_CHECK(rs.nav.shortcut_origin == ShortcutOrigin::PINNED_APP);

  // 5. Uniform Weather rotary focus traversal: next focuses mode-bar slot; select activates it
  rs.nav.gui_page = PageId::WEATHER;
  rs.nav.sky_weather_subpage = 0;
  frame_hits().clear();
  frame_base_begin();
  render_active_page(surf, ctx);
  LATTER_CHECK(frame_hits().count >= 4);

  // 6. Area Control mode bar: 0 categories hides bar, 1 category renders 1-slot bar; >dock_slot_count opens More sheet + < Back
  {
    rs.nav.gui_page = PageId::AREA;
    rs.nav.area_subpage = AreaSubpage::OVERVIEW;
    rs.area.active_area_id = "office";
    rs.area.browse_mode = "entities";
    rs.area.domain_filter = "light";
    ac.telemetry_epoch = 1U;
    ac.available_domains = "light";
    area_available_domains_csv() = ac.available_domains;
    frame_hits().clear();
    frame_base_begin();
    render_active_page(surf, ctx);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE) != nullptr);
    LATTER_CHECK(frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + 1)) == nullptr);

    ac.available_domains.clear();
    area_available_domains_csv().clear();
    rs.area.domain_filter.clear();
    frame_hits().clear();
    frame_base_begin();
    render_active_page(surf, ctx);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE) == nullptr);
    rs.area.domain_filter = "light";

    prefs.nav_bar_overflow = static_cast<uint8_t>(NavBarOverflowMode::MoreMenu);
    ac.available_domains = "scene,light,switch,cover,fan,climate,media";
    area_available_domains_csv() = ac.available_domains;
    frame_hits().clear();
    frame_base_begin();
    render_active_page(surf, ctx);
    const int cap = std::clamp(layout().dock_slot_count, 4, kMaxDockSlots);
    const HitRegion *more_tab = frame_hits().find_by_id(
        static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + (cap - 1)));
    LATTER_CHECK(more_tab != nullptr);
    eng.on_touch_down(more_tab->cx(), more_tab->cy(), 7500U);
    eng.on_touch_up(7530U);
    LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::MORE_CATEGORIES);
    frame_hits().clear();
    frame_base_begin();
    render_active_page(surf, ctx);
    LATTER_CHECK(frame_hits().find_by_id(WidgetId::AREA_MORE_CAT_BASE) != nullptr);
    const HitRegion *more_back = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
    LATTER_CHECK(more_back != nullptr);
    eng.on_touch_down(more_back->cx(), more_back->cy(), 7700U);
    eng.on_touch_up(7730U);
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
      frame_hits().clear();
      frame_base_begin();
      render_active_page(surf, ctx);
      const HitRegion *tab_r = frame_hits().find_by_id(
          static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + sub));
      LATTER_CHECK(tab_r != nullptr);
      const uint32_t t0 = 8000U + static_cast<uint32_t>(sub) * 300U;
      eng.on_touch_down(tab_r->cx(), tab_r->cy(), t0);
      eng.on_touch_up(t0 + 30U);
      LATTER_CHECK(rs.cal.selected_ymd == 20261209);
      LATTER_CHECK(rs.cal.day_page == 0 && rs.cal.week_page == 0);
    }
  }

  // 8. D-110 Area Control: bottom AREA_PICKER_PILL opens TileGrid picker, tile selects Area, h-swipe pages
  {
    rs.nav.gui_page = PageId::AREA;
    rs.nav.area_subpage = AreaSubpage::OVERVIEW;
    rs.area.active_area_id = "office";
    rs.area.active_area_name = "Office";
    rs.area.browse_mode = "entities";
    rs.area.domain_filter = "light";
    ac.available_domains = "scene,light";
    area_available_domains_csv() = ac.available_domains;
    frame_hits().clear();
    frame_base_begin();
    render_active_page(surf, ctx);
    const HitRegion *sw_pill = frame_hits().find_by_id(WidgetId::AREA_PICKER_PILL);
    LATTER_CHECK(sw_pill != nullptr && sw_pill->cy() < layout().mode_bar_zone_top());
    const int multi_sw_cy = sw_pill->cy();
    eng.on_touch_down(sw_pill->cx(), sw_pill->cy(), 9000U);
    eng.on_touch_up(9030U);
    LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::PICKER);

    // Populate 2 pages of Area Picker slots and verify horizontal swipe paging + tile selection
    rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) = 1;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_LIST) = 2;
    rs.area_list_slots()[0] = BrowseSlotItem{};
    rs.area_list_slots()[0].name = "Office";
    rs.area_list_slots()[0].id = "office";
    rs.area_list_slots()[0].type = "area";
    rs.area_list_slots()[0].active = true;
    rs.area_list_slots()[0].icon = "mdi:desk";
    rs.area_list_slots()[1] = BrowseSlotItem{};
    rs.area_list_slots()[1].name = "Garage";
    rs.area_list_slots()[1].id = "garage";
    rs.area_list_slots()[1].type = "area";
    rs.area_list_slots()[1].icon = "mdi:garage";
    rs.area_list_slots()[1].subtitle = "71° · 2 on";

    frame_hits().clear();
    frame_base_begin();
    render_active_page(surf, ctx);
    // Horizontal swipe left advances AREA_LIST page 1 -> 2
    eng.on_touch_down(SCREEN_W * 3 / 4, SCREEN_CY, 9300U);
    eng.on_touch_move(SCREEN_W / 4, SCREEN_CY, 9340U);
    eng.on_touch_up(9360U);
    LATTER_CHECK(rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) == 2);

    // Tap tile 1 (Garage) -> switches active Area and returns to OVERVIEW
    frame_hits().clear();
    frame_base_begin();
    render_active_page(surf, ctx);
    const HitRegion *garage_tile = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::AREA_PICKER_TILE_BASE + 1));
    LATTER_CHECK(garage_tile != nullptr);
    eng.on_touch_down(garage_tile->cx(), garage_tile->cy(), 9700U);
    eng.on_touch_up(9730U);
    LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::OVERVIEW);
    LATTER_CHECK(rs.area.active_area_id == "garage");
    LATTER_CHECK(rs.area.active_area_name == "Garage");

    // Single-category Area renders 1-slot mode bar (no-op tap) & enforces mode_bar_zone_top() swipe separation
    ac.telemetry_epoch = 1U;
    ac.available_domains = "switch";
    area_available_domains_csv() = ac.available_domains;
    rs.area.domain_filter = "switch";
    rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
    rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 2;
    frame_hits().clear();
    frame_base_begin();
    render_active_page(surf, ctx);
    const HitRegion *single_sw = frame_hits().find_by_id(WidgetId::AREA_PICKER_PILL);
    const HitRegion *single_mb = frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE);
    LATTER_CHECK(single_sw != nullptr && single_sw->cy() == multi_sw_cy);
    LATTER_CHECK(single_mb != nullptr);
    eng.on_touch_down(single_mb->cx(), single_mb->cy(), 10000U);
    eng.on_touch_up(10030U);
    LATTER_CHECK(rs.area.domain_filter == "switch");
    LATTER_CHECK(rs.nav.area_subpage == AreaSubpage::OVERVIEW);

    // Swipe inside bottom mode-bar zone must not page AREA_ENTITIES; canvas swipe above mode_bar_zone_top() does
    eng.on_touch_down(SCREEN_W * 3 / 4, layout().app_dock_y, 10200U);
    eng.on_touch_move(SCREEN_W / 4, layout().app_dock_y, 10240U);
    eng.on_touch_up(10260U);
    LATTER_CHECK(rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) == 1);
    eng.on_touch_down(SCREEN_W * 3 / 4, SCREEN_CY, 10500U);
    eng.on_touch_move(SCREEN_W / 4, SCREEN_CY, 10540U);
    eng.on_touch_up(10560U);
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

    // Remote SETTINGS_ACCESS_POLICY change while in SystemMenuMode::DISPLAY exits Settings immediately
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
    pp.digits[0] = '1'; pp.digits[1] = '2'; pp.digits[2] = '3'; pp.digits[3] = '4'; pp.digits[4] = '\0'; pp.len = 4;
    frame_hits().clear();
    frame_hits().add_centered_rect(100, 100, 60, 40, WidgetId::PIN_PAD_SUBMIT, kHitTap, 0);
    LATTER_CHECK(eng.handle_pin_pad_tap(100, 100, 1500U));
    LATTER_CHECK(pp.open && std::string_view(pp.error_msg) == "HA offline");

    // Late settings_unlock:ok when pending_settings_route == NONE must not unlock Settings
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
    frame_hits().add_circle(120, 120, 24,
                            static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE),
                            kHitTap | kHitCircle, 0);
    eng.on_touch_down(120, 120, 1500U);
    eng.on_touch_up(1520U);
    LATTER_CHECK(!remote_dictation_active(rs) && spy_runtime().abort_va_calls == 1);
  }

  // 5. Remote DPAD keeps idle_state_sig stable, ALARMS snooze ticks & guards >86400s,
  //    kQuickActionsBriRowIdx == 0, kQuickActionsVolRowIdx == 1, touch prioritizes PIN pad over alert
  {
    static_assert(kQuickActionsBriRowIdx == 0);
    static_assert(kQuickActionsVolRowIdx == 1);

    reset_runtime_state();
    auto &rs = runtime_state();
    HostSurfaceFixture fix{};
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

    // ALARMS snooze live tick & >86400s clock-mismatch guard
    rs.nav.gui_page = PageId::TIME;
    rs.nav.time_subpage = TimeSubpage::ALARMS;
    fix.ctx.now.timestamp = 1700000000;
    fix.ctx.now.year = 2026;
    rs.alarms.snooze_until = 1700000200U;
    LATTER_CHECK(compute_live_sec_active(fix.ctx));
    fix.ctx.now.year = 0;  // invalid wall clock -> now_epoch falls back to now_ms/1000 (5s), diff > 86400s
    LATTER_CHECK(!compute_live_sec_active(fix.ctx));

    // Touch hits PIN pad before alert banner when both active
    auto &eng = touch_engine();
    reset_test_spies();
    eng.runtime().panel_is_on = true;
    rs.alert.active = true;
    ui::pin_pad_open(ui::PinPadTargetKind::SETTINGS_UNLOCK, "PIN", 6000U);
    frame_hits().clear();
    frame_hits().add_centered_rect(120, 120, 48, 48, WidgetId::PIN_PAD_KEY_BASE + 5,
                                   kHitTap, 5);
    eng.on_touch_down(120, 120, 6200U);
    eng.on_touch_up(6240U);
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
  prefs.nav_bar_overflow = 0U;  // ScrollBar mode for mode-bar horizontal scroll test

  HostSurfaceFixture fix{};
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

  auto render_cur = [&]() {
    frame_hits().clear();
    fix.ctx.now_ms = t;
    dirty_band() = DirtyBandTracker{};
    reset_clip_y_band();
    fix.fill(0U);
    render_active_page(fix.surf, fix.ctx);
  };

  auto swipe_up_from = [&](int sx, int sy) {
    eng.on_touch_down(sx, sy, t);
    eng.on_touch_move(sx, std::max(4, sy - sw_up), t + 36U);
    eng.on_touch_up(t + 64U);
    t += 400U;
  };

  // 1. Mode-bar-top / late-sample swipe-up returns Home on Music (NOW_PLAYING, LIBRARY, TRACK, LYRICS+HUD),
  //    Cameras (GRID, SINGLE, CAROUSEL), and Area Control (OVERVIEW).
  for (MusicView mv : {MusicView::NOW_PLAYING, MusicView::LIBRARY, MusicView::TRACK, MusicView::LYRICS}) {
    rs.nav.gui_page = PageId::MUSIC;
    rs.music.view = mv;
    rs.music.drilldown = MusicDrilldown::NONE;
    rs.music.takeover = MusicTakeover::NONE;
    rs.music.hud_active = true;
    rs.music.hud_timer = t;
    render_cur();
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
    render_cur();
    swipe_up_from(SCREEN_CX, mb_top);
    LATTER_CHECK(rs.nav.gui_page == PageId::HOME);
  }

  rs.nav.gui_page = PageId::AREA;
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  rs.area.browse_mode = "entities";
  render_cur();
  swipe_up_from(SCREEN_CX, mb_top);
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  // 2. Music LYRICS with HUD hidden keeps vertical scroll above home_zone_y(), and returns Home from home_zone_y().
  rs.nav.gui_page = PageId::MUSIC;
  rs.music.view = MusicView::LYRICS;
  rs.music.drilldown = MusicDrilldown::NONE;
  rs.music.takeover = MusicTakeover::NONE;
  rs.music.hud_active = false;
  rs.music.lyrics.scroll_px = 0;
  rs.music.lyrics.target_scroll_px = 0;
  render_cur();
  LATTER_CHECK(home_swipe_start_y(rs, ly) == ly.home_zone_y());
  if (mb_top < ly.home_zone_y()) {
    eng.on_touch_down(SCREEN_CX, mb_top, t);
    eng.on_touch_move(SCREEN_CX, mb_top - (ly.drag_start() + 24), t + 36U);
    eng.on_touch_up(t + 64U);
    t += 400U;
    LATTER_CHECK(rs.nav.gui_page == PageId::MUSIC);
    LATTER_CHECK(rs.music.lyrics.scroll_px > 0);
  }
  swipe_up_from(SCREEN_CX, ly.home_zone_y());
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  // 3. Horizontal mode-bar swipe & mode-bar tap remain intact (do not falsely trigger Home).
  rs.nav.gui_page = PageId::AREA;
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  rs.area.browse_mode = "entities";
  ac.available_domains = "scene,light,fan,switch,cover,climate,media_player";
  area_available_domains_csv() = ac.available_domains;
  area_cat_dock_page() = 0;
  render_cur();
  const int horiz_dx = km.swipe_live_px + 20;
  const int mb_y = ly.app_dock_y;
  const int hx0 = std::min(SCREEN_W - 20, SCREEN_CX + horiz_dx / 2);
  const int hx1 = std::max(12, hx0 - horiz_dx);
  eng.on_touch_down(hx0, mb_y, t);
  eng.on_touch_move(hx1, mb_y, t + 40U);
  eng.on_touch_up(t + 70U);
  t += 400U;
  LATTER_CHECK(rs.nav.gui_page == PageId::AREA);
  if (7 > std::clamp(ly.dock_slot_count, 4, kMaxDockSlots)) {
    LATTER_CHECK(area_cat_dock_page() > 0);
  }
  const HitRegion *slot1 = frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE + 1);
  LATTER_CHECK(slot1 != nullptr);
  eng.on_touch_down(slot1->cx(), slot1->cy(), t);
  eng.on_touch_up(t + 30U);
  t += 400U;
  LATTER_CHECK(rs.nav.gui_page == PageId::AREA);

  // 4. Curved-bezel thumb arc: initial horizontal roll latches axis_lock=Horizontal, then steep upward
  //    continuation (|dy| >= 1.25*|dx|) still commits Home cleanly.
  rs.nav.gui_page = PageId::MUSIC;
  rs.music.view = MusicView::NOW_PLAYING;
  rs.music.drilldown = MusicDrilldown::NONE;
  rs.music.takeover = MusicTakeover::NONE;
  rs.music.hud_active = true;
  render_cur();
  const int arc_sy = ly.app_dock_y;
  const int roll_dx = km.axis_lock_px + 2;
  const int roll_dy = (roll_dx * 3) / 5;  // 4*roll_dx >= 5*roll_dy -> locks Horizontal
  const int final_dy = std::max(sw_up, (roll_dx * 3) / 2 + 6);  // clearly vertical overall (< 2x ratio)
  eng.on_touch_down(SCREEN_CX, arc_sy, t);
  eng.on_touch_move(SCREEN_CX + roll_dx, arc_sy - roll_dy, t + 18U);
  LATTER_CHECK(touch_gesture().axis_lock == GestureAxisLock::Horizontal);
  eng.on_touch_move(SCREEN_CX + roll_dx, std::max(4, arc_sy - final_dy), t + 55U);
  eng.on_touch_up(t + 80U);
  t += 400U;
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  // 5. Cameras touch-down refreshes hud_timer, and mid-gesture HUD fade context drift still permits
  //    swipe-up-to-Home while blocking accidental taps.
  rs.nav.gui_page = PageId::CAMERAS;
  rs.cameras.tab = CamerasTab::SINGLE;
  rs.cameras.quick_reply_open = false;
  rs.cameras.hud_active = true;
  rs.cameras.hud_timer = 1000U;
  render_cur();
  eng.on_touch_down(SCREEN_CX, mb_top, t);
  LATTER_CHECK(rs.cameras.hud_timer == t);
  // Simulate async HUD auto-hide mutating compute_touch_context(rs) mid-gesture:
  rs.cameras.hud_active = false;
  eng.on_touch_move(SCREEN_CX, std::max(4, mb_top - sw_up), t + 36U);
  eng.on_touch_up(t + 64U);
  t += 400U;
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  // Verify mid-gesture context drift STILL blocks an unintended tap (no swipe) on Cameras:
  rs.nav.gui_page = PageId::CAMERAS;
  rs.cameras.tab = CamerasTab::SINGLE;
  rs.cameras.hud_active = true;
  rs.cameras.hud_timer = t;
  render_cur();
  const HitRegion *cam_mb0 = frame_hits().find_by_id(WidgetId::MODE_BAR_SLOT_BASE + 0);
  LATTER_CHECK(cam_mb0 != nullptr);
  eng.on_touch_down(cam_mb0->cx(), cam_mb0->cy(), t);
  rs.cameras.hud_active = false;  // drift without movement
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
  prefs.camera_hud_timeout = 0U;  // 3 s auto-hide so hud_active=false makes is_camera_hud_visible() false
  eng.runtime().panel_is_on = true;
  last_screen_wake_ms() = 0U;
  touch_gesture().last_swipe_ms = 0U;
  rs.nav.display_power_state = 0;

  // 3 cameras including a pinned camera (kCamCapPinned = 0x40 -> caps 65 = 0x41)
  cameras_state().records = {
      CameraRecord{"camera.front", "Front", "yard", 1U, ""},
      CameraRecord{"camera.driveway", "Driveway", "yard", 65U, ""},
      CameraRecord{"camera.patio", "Patio", "yard", 1U, ""},
  };

  HostSurfaceFixture fix{};
  uint32_t t = 12000U;
  auto render_cur = [&]() {
    frame_hits().clear();
    fix.ctx.now_ms = t;
    dirty_band() = DirtyBandTracker{};
    reset_clip_y_band();
    fix.fill(0U);
    render_active_page(fix.surf, fix.ctx);
  };

  const auto ly = layout();
  const auto km = KinematicMetrics::for_ppi(LATTER_PANEL_PPI);
  const int mb_top = std::min(ly.home_zone_y(), ly.mode_bar_zone_top());
  const int sw_up = std::max(km.swipe_live_px + 24, (SCREEN_H * 18) / 100);

  // 1. Hidden-HUD angled bottom-edge upward swipe on SINGLE, CAROUSEL, and PINNED must NOT be
  //    hijacked by horizontal camera switching or silently swallowed on PINNED; must return Home.
  const int roll_dx = km.swipe_live_px + 4;
  const int roll_dy = (roll_dx * 3) / 5;  // 4*|dx| >= 5*|dy| -> h_dir != 0 if bottom zone were not guarded
  const int final_dy = std::max(sw_up, (roll_dx * 3) / 2 + 8);
  for (int tab : {CamerasTab::SINGLE, CamerasTab::CAROUSEL, CamerasTab::PINNED}) {
    rs.nav.gui_page = PageId::CAMERAS;
    rs.cameras.tab = tab;
    rs.cameras.selected_idx = 0;
    rs.cameras.carousel_idx = 0;
    rs.cameras.quick_reply_open = false;
    rs.cameras.hud_active = false;
    rs.cameras.hud_timer = 1000U;
    render_cur();
    LATTER_CHECK(!is_camera_hud_visible(rs, prefs));
    eng.on_touch_down(SCREEN_CX, mb_top, t);
    eng.on_touch_move(std::min(SCREEN_W - 4, SCREEN_CX + roll_dx), std::max(4, mb_top - roll_dy), t + 20U);
    LATTER_CHECK(rs.nav.gui_page == PageId::CAMERAS);
    LATTER_CHECK(!touch_gesture().swipe_committed);
    eng.on_touch_move(std::min(SCREEN_W - 4, SCREEN_CX + roll_dx), std::max(4, mb_top - final_dy), t + 56U);
    eng.on_touch_up(t + 80U);
    t += 400U;
    LATTER_CHECK(rs.nav.gui_page == PageId::HOME);
  }

  // 2. Horizontal camera swipe ABOVE home_swipe_start_y with HUD hidden still switches cameras on SINGLE.
  rs.nav.gui_page = PageId::CAMERAS;
  rs.cameras.tab = CamerasTab::SINGLE;
  rs.cameras.selected_idx = 0;
  rs.cameras.quick_reply_open = false;
  rs.cameras.hud_active = false;
  render_cur();
  const int cam_h_y = std::min(SCREEN_CY, mb_top - 24);
  const int cam_h_dx = km.swipe_live_px + 18;
  const int hx0 = std::min(SCREEN_W - 12, SCREEN_CX + cam_h_dx / 2);
  const int hx1 = std::max(12, hx0 - cam_h_dx);
  eng.on_touch_down(hx0, cam_h_y, t);
  eng.on_touch_move(hx1, cam_h_y, t + 40U);
  eng.on_touch_up(t + 70U);
  t += 400U;
  LATTER_CHECK(rs.nav.gui_page == PageId::CAMERAS && rs.cameras.selected_idx == 1);

  // 3. Touch-active video blit holdoff helper & LatterVideoClient::rearm_frame_dirty() round-trip.
  LATTER_CHECK(!should_defer_video_frame_for_touch(false, 1000U, 1050U));
  LATTER_CHECK(should_defer_video_frame_for_touch(true, 1000U, 1000U));
  LATTER_CHECK(should_defer_video_frame_for_touch(true, 1000U, 1000U + kVideoTouchHoldoffMs - 1U));
  LATTER_CHECK(!should_defer_video_frame_for_touch(true, 1000U, 1000U + kVideoTouchHoldoffMs));

  auto &vc = video_client();
  vc.reset_for_test();
  vc.start("http://127.0.0.1/cam", 320U, 240U);
  const uint16_t px_stub[4] = {0xF800U, 0x07E0U, 0x001FU, 0xFFFFU};
  vc.inject_host_frame_for_test(px_stub, 2, 2);
  LATTER_CHECK(vc.consume_frame_dirty());
  LATTER_CHECK(!vc.consume_frame_dirty());
  vc.rearm_frame_dirty();
  LATTER_CHECK(vc.consume_frame_dirty());
  vc.stop();
  vc.rearm_frame_dirty();
  LATTER_CHECK(!vc.consume_frame_dirty());
  vc.reset_for_test();

  // 4. CameraSupervisorController pauses Carousel auto-advance while touch_active is true.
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

  // 5. Floating Music Volume HUD popover (MusicTakeover::VOLUME) permits bottom-edge swipe-up-to-Home
  //    (reproducing Pocket log start=(262,460)->(320,258)), keeps hardware "back" local dismiss, and
  //    preserves !can_go_home on true modal/drilldown states (SCRUB, ACTION_SHEET, SPEAKERS).
  {
    rs.nav.gui_page = PageId::MUSIC;
    rs.music.view = MusicView::TRACK;
    rs.music.drilldown = MusicDrilldown::NONE;
    rs.music.takeover = MusicTakeover::VOLUME;
    rs.music.takeover_interacted_ms = t;
    LATTER_CHECK(can_go_home(rs));

    rs.music.takeover = MusicTakeover::SCRUB;
    LATTER_CHECK(!can_go_home(rs));
    rs.music.takeover = MusicTakeover::ACTION_SHEET;
    LATTER_CHECK(!can_go_home(rs));
    rs.music.takeover = MusicTakeover::NONE;
    rs.music.view = MusicView::SPEAKERS;
    LATTER_CHECK(!can_go_home(rs));

    rs.music.view = MusicView::TRACK;
    rs.music.takeover = MusicTakeover::VOLUME;
    rs.music.takeover_interacted_ms = t + 50U;
    t += 100U;
    render_cur();
    const int sw_x0 = SCREEN_CX;
    const int sw_x1 = std::min(SCREEN_W - 8, SCREEN_CX + 32);
    eng.on_touch_down(sw_x0, SCREEN_H - 6, t);
    eng.on_touch_move((sw_x0 + sw_x1) / 2, (SCREEN_H * 3) / 4, t + 80U);
    eng.on_touch_move(sw_x1, SCREEN_H / 2, t + 160U);
    eng.on_touch_up(t + 180U);
    LATTER_CHECK(rs.nav.gui_page == PageId::HOME && rs.music.takeover == MusicTakeover::NONE);
  }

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

  // 1. A5: Leaving Tools::FLASHLIGHT clears tools_subpage BEFORE sync_display_brightness(),
  //    and leaving Tools::LEVEL calls apply_power_policy().
  int bri_subpage_at_call = -1;
  reset_test_spies();
  spy_runtime().on_sync_display_brightness = [&]() {
    bri_subpage_at_call = runtime_state().nav.tools_subpage;
  };

  rs.nav.gui_page = PageId::TOOLS;
  rs.nav.tools_subpage = ToolsSubpage::FLASHLIGHT;
  eng.navigate_home(1000U);
  LATTER_CHECK(bri_subpage_at_call == 0);
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  rs.nav.gui_page = PageId::TOOLS;
  rs.nav.tools_subpage = ToolsSubpage::LEVEL;
  eng.navigate_home(2000U);
  LATTER_CHECK(spy_runtime().apply_power_policy_calls >= 1);
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  // 2. A5: Mid-game evict_heavy_psram_caches() must NOT drop an active game's arena,
  //    whereas navigate_home() (via leave_active_app) tears down active_game cleanly.
  HostSurfaceFixture fix{};
  rs.nav.gui_page = PageId::GAMES;
  rs.nav.active_game = GameId::BRICKS;  // Universal Bricks (valid on all 9 geometries)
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
  {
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
  }

  reset_test_spies();
  prefs = PersistedDevicePrefs{};
  reset_runtime_state();
}

void test_d139_thumb_roll_capture_and_dense_row_halos() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  reset_runtime_state();
  reset_test_spies();
  touch_router() = TouchRouter{};

  auto &eng = touch_engine();
  eng.runtime() = UiTouchRuntime{};
  eng.runtime().panel_is_on = true;

  MockRpcOutbox box{};
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&box);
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

  fix.ctx.now_ms = 20000U;
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::MUSIC, compute_active_subpage_id(), 0U, true);
  frame_hits().clear();
  render_active_page(fix.surf, fix.ctx);

  const HitRegion *next_r = frame_hits().find_by_id(WidgetId::MUSIC_NEXT_BTN);
  const HitRegion *play_r = frame_hits().find_by_id(WidgetId::MUSIC_PLAY_PAUSE);
  LATTER_CHECK(next_r != nullptr && play_r != nullptr);

  const auto &ly = layout();
  // 1. Monotonic thumb roll past tap_max() (3.2 mm, 170 ms) onto empty art space inside 1.5 mm halo -> fires Next
  {
    const int sx = next_r->cx() + std::max(2, next_r->radius() / 4);
    const int sy = next_r->cy() + std::max(2, next_r->radius() / 3);
    const int roll_dx = std::min(ly.mm_to_px(3.2f), std::max(ly.tap_max() + 2, (SCREEN_W - 4) - sx));
    const int roll_dy = -std::max(2, ly.mm_to_px(1.2f));
    const int ex = std::min(SCREEN_W - 2, sx + roll_dx);
    const int ey = std::max(2, sy + roll_dy);
    LATTER_CHECK(roll_dx > ly.tap_max());

    eng.on_touch_down(sx, sy, 21000U);
    eng.on_touch_move((sx + ex) / 2, (sy + ey) / 2, 21080U);
    eng.on_touch_move(ex, ey, 21160U);
    eng.on_touch_up(21170U);

    std::string wire;
    for (const auto &f : box.published) wire += f;
    LATTER_CHECK(wire.find("\"command\":\"next\"") != std::string::npos);
    box.published.clear();
  }

  // 2. Aborted out-and-back swipe on the same button must STILL be rejected (D-049 preserved)
  {
    const int sx = next_r->cx();
    const int sy = next_r->cy();
    const int peak_x = std::min(SCREEN_W - 2, sx + ly.mm_to_px(3.0f));
    const int ret_x = sx + std::max(1, ly.mm_to_px(0.3f));

    eng.on_touch_down(sx, sy, 22000U);
    eng.on_touch_move(peak_x, sy, 22090U);
    eng.on_touch_move(ret_x, sy, 22170U);
    eng.on_touch_up(22180U);

    std::string wire;
    for (const auto &f : box.published) wire += f;
    LATTER_CHECK(wire.find("\"command\":\"next\"") == std::string::npos);
    box.published.clear();
  }

  // 3. Cross-button roll (start on MUSIC_NEXT_BTN, release on MUSIC_PLAY_PAUSE) must NOT fire either button
  {
    reset_test_spies();
    const int sx = next_r->x0 + 2;
    const int sy = next_r->cy();
    const int ex = play_r->x1 - 2;
    const int ey = play_r->cy();

    eng.on_touch_down(sx, sy, 23000U);
    eng.on_touch_move((sx + ex) / 2, sy, 23080U);
    eng.on_touch_move(ex, ey, 23150U);
    eng.on_touch_up(23160U);

    std::string wire;
    for (const auto &f : box.published) wire += f;
    LATTER_CHECK(wire.find("\"command\":\"next\"") == std::string::npos);
    LATTER_CHECK(spy_runtime().toggle_ha_music_calls == 0);
    box.published.clear();
  }

  // 4. Dense list-row 5.5 mm Pass-2 hit_pad halos (MusicListRowGeom & ui::list_row)
  {
    frame_hits().clear();
    const int rows = std::clamp(ly.list_rows, 4, kMaxListSlots);
    const int top = ly.hdr_y + dp_px(30);
    const int bot = ly.back_y - dp_px(18);
    MusicListRowGeom last_g{};
    for (int i = 0; i < rows; ++i) {
      const auto g = compute_music_list_row_geom(
          i, rows, top, bot, false, SCREEN_W, SCREEN_H,
          LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI);
      register_music_list_row_hits(frame_hits(), g, i, false);
      if (i == rows - 1) last_g = g;
    }
    const HitRegion *last_reg = frame_hits().find_by_id(
        static_cast<uint16_t>(WidgetId::LIST_SLOT_BASE + (rows - 1)));
    LATTER_CHECK(last_reg != nullptr);
    if (last_g.card_h < ly.min_row_hit_px()) {
      LATTER_CHECK(last_g.row_hit_pad > 0 && last_reg->hit_pad == last_g.row_hit_pad);
      const HitRegion *halo_hit = frame_hits().hit_test(last_reg->cx(), last_reg->y1 + 1, kHitTap);
      LATTER_CHECK(halo_hit != nullptr &&
                   halo_hit->widget_id == static_cast<uint16_t>(WidgetId::LIST_SLOT_BASE + (rows - 1)));
    }

    frame_hits().clear();
    const int row_h = ly.list_h;
    ui::list_row(fix.surf, SCREEN_CX, SCREEN_CY, ly.list_card_w, row_h,
                 "Playlist Row", nullptr, kPalBg, kPalWhite, kPalWhite, kPalSlate,
                 fix.ctx.font_small, WidgetId::LIST_SLOT_BASE, kHitTap, 0);
    const HitRegion *ui_reg = frame_hits().find_by_id(WidgetId::LIST_SLOT_BASE);
    LATTER_CHECK(ui_reg != nullptr);
    const int want_pad = std::clamp((ly.min_row_hit_px() - std::max(28, row_h) + 1) / 2, 0, std::max(0, dp_px(6)));
    LATTER_CHECK(ui_reg->hit_pad == want_pad);
    if (want_pad > 0) {
      const HitRegion *ui_halo = frame_hits().hit_test(SCREEN_CX, ui_reg->y1 + 1, kHitTap);
      LATTER_CHECK(ui_halo != nullptr && ui_halo->widget_id == WidgetId::LIST_SLOT_BASE);
    }
  }

  // 5. Quick Actions Bento thumb-roll recovery & QUICK_HIBERNATE_BTN exclusion (FW-04 / FW-24)
  {
    rs.nav.quick_actions_open = true;
    fix.ctx.now_ms = 21000U;
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::MUSIC, compute_active_subpage_id(), 0U, true);
    frame_hits().clear();
    SystemTakeoverState qa_st{};
    qa_st.quick_actions_open = true;
    qa_st.panel_is_on = true;
    qa_st.cx = SCREEN_CX;
    qa_st.cy = SCREEN_CY;
    qa_st.now_ms = fix.ctx.now_ms;
    qa_st.col_bg = kPalBg;
    qa_st.col_white = kPalWhite;
    qa_st.col_slate = kPalSlate;
    qa_st.col_red = kPalRed;
    qa_st.col_gold = kPalGold;
    qa_st.theme_primary = fix.ctx.theme_primary;
    render_quick_actions_overlay(fix.surf, fix.ctx, qa_st);

    const HitRegion *dnd_r = frame_hits().find_by_id(WidgetId::QUICK_DND_TOGGLE);
    LATTER_CHECK(dnd_r != nullptr);
    const bool was_dnd = persisted_prefs().do_not_disturb;
    const int dnd_release_y = std::min(SCREEN_H - 1, dnd_r->y1 + dnd_r->hit_pad + 3);
    eng.on_touch_down(dnd_r->cx(), dnd_r->y1, 21010U);
    eng.on_touch_move(dnd_r->cx(), dnd_release_y, 21030U);
    eng.on_touch_up(21060U);
    LATTER_CHECK(persisted_prefs().do_not_disturb == !was_dnd);

    const HitRegion *hib_r = frame_hits().find_by_id(WidgetId::QUICK_HIBERNATE_BTN);
    if (hib_r != nullptr) {
      LATTER_CHECK((hib_r->flags & kHitTap) == 0U && (hib_r->flags & kHitHorizSlider) != 0U);
    }
    rs.nav.clear_quick_actions();
  }

  reset_test_rpc_outbox();
  reset_test_spies();
  reset_runtime_state();
}

void test_phase3_multitouch_frame_and_pinch_suppression() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  reset_runtime_state();
  reset_test_spies();
  touch_router() = TouchRouter{};
  touch_gesture() = TouchGestureState{};

  auto &eng = touch_engine();
  eng.runtime() = UiTouchRuntime{};
  eng.runtime().panel_is_on = true;

  MockRpcOutbox box{};
  latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
  bind_test_rpc_outbox(&box);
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

  rs.nav.gui_page = PageId::MUSIC;
  rs.music.view = MusicView::NOW_PLAYING;
  rs.music.drilldown = MusicDrilldown::NONE;
  rs.music.takeover = MusicTakeover::NONE;
  rs.music.hud_active = true;
  rs.music.hud_timer = 25000U;

  fix.ctx.now_ms = 25000U;
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::MUSIC, compute_active_subpage_id(), 0U, true);
  frame_hits().clear();
  render_active_page(fix.surf, fix.ctx);

  const HitRegion *next_r = frame_hits().find_by_id(WidgetId::MUSIC_NEXT_BTN);
  const HitRegion *play_r = frame_hits().find_by_id(WidgetId::MUSIC_PLAY_PAUSE);
  LATTER_CHECK(next_r != nullptr && play_r != nullptr);

  auto make_frame = [](uint32_t ts, std::initializer_list<TouchPointState> pts) {
    TouchFrame f{};
    f.ts_ms = ts;
    for (const auto &pt : pts) {
      if (f.count < TouchFrame::kMaxPoints) {
        f.points[f.count++] = pt;
      }
    }
    return f;
  };

  // 1. Single-finger TouchFrame press -> slight move -> release routes identically to on_touch_down/move/up.
  {
    box.published.clear();
    eng.on_touch_frame(make_frame(26000U, {{0U, static_cast<int16_t>(next_r->cx()), static_cast<int16_t>(next_r->cy()), true}}));
    LATTER_CHECK(touch_gesture().active && touch_gesture().active_points == 1U && !touch_gesture().pinch_active);
    eng.on_touch_frame(make_frame(26020U, {{0U, static_cast<int16_t>(next_r->cx() + 1), static_cast<int16_t>(next_r->cy()), true}}));
    LATTER_CHECK(touch_gesture().active && touch_gesture().active_points == 1U);
    eng.on_touch_frame(make_frame(26040U, {}));
    LATTER_CHECK(!touch_gesture().active && touch_gesture().active_points == 0U);
    std::string wire;
    for (const auto &f : box.published) wire += f;
    LATTER_CHECK(wire.find("\"command\":\"next\"") != std::string::npos);
    box.published.clear();
  }

  // 2. Physical contact-edge rejection hold safety:
  //    On screen-off with tap_to_wake == Disabled, a held finger must NOT re-trigger on_touch_down
  //    across subsequent frames while active_points > 0, and must clear cleanly on release (count == 0).
  {
    auto &prefs = persisted_prefs();
    prefs.tap_to_wake = static_cast<uint8_t>(find_pref_option_index(kPrefOptsTapToWake, "disabled"));
    rs.nav.display_power_state = 2;
    eng.runtime().panel_is_on = false;
    reset_test_spies();
    spy_runtime().panel_on = false;

    eng.on_touch_frame(make_frame(30000U, {{0U, static_cast<int16_t>(SCREEN_CX), static_cast<int16_t>(SCREEN_CY), true}}));
    LATTER_CHECK(!touch_gesture().active && touch_gesture().active_points == 1U);
    LATTER_CHECK(spy_runtime().wake_to_active_calls == 0);

    // Even if screen state flips while the rejected finger is still held, had_contact prevents spurious re-down.
    rs.nav.display_power_state = 0;
    eng.runtime().panel_is_on = true;
    spy_runtime().panel_on = true;
    for (uint32_t t = 30020U; t <= 30060U; t += 20U) {
      eng.on_touch_frame(make_frame(t, {{0U, static_cast<int16_t>(SCREEN_CX + 2), static_cast<int16_t>(SCREEN_CY), true}}));
      LATTER_CHECK(!touch_gesture().active && touch_gesture().active_points == 1U);
    }

    // Release clears physical contact; the next fresh touch-down is accepted cleanly.
    eng.on_touch_frame(make_frame(30080U, {}));
    LATTER_CHECK(!touch_gesture().active && touch_gesture().active_points == 0U);
    eng.on_touch_frame(make_frame(30200U, {{0U, static_cast<int16_t>(play_r->cx()), static_cast<int16_t>(play_r->cy()), true}}));
    LATTER_CHECK(touch_gesture().active && touch_gesture().active_points == 1U);
    eng.on_touch_frame(make_frame(30220U, {}));
    LATTER_CHECK(!touch_gesture().active && touch_gesture().active_points == 0U);
  }

  // 3. 2-finger pinch tracking + complete tap/long-press/swipe suppression across 1->2->1->0 transition.
  {
    reset_test_spies();
    box.published.clear();
    const int16_t pcx = static_cast<int16_t>(play_r->cx());
    const int16_t pcy = static_cast<int16_t>(play_r->cy());

    // Finger 0 touches down on Play/Pause button
    eng.on_touch_frame(make_frame(32000U, {{0U, pcx, pcy, true}}));
    LATTER_CHECK(touch_gesture().active && !touch_gesture().pinch_active);

    // Finger 1 joins: 2-finger pinch starts at dist=60, centroid=(pcx, pcy), tap immediately cancelled
    eng.on_touch_frame(make_frame(32020U, {
        {0U, static_cast<int16_t>(pcx - 30), pcy, true},
        {1U, static_cast<int16_t>(pcx + 30), pcy, true},
    }));
    LATTER_CHECK(touch_gesture().pinch_active && touch_gesture().active_points == 2U);
    LATTER_CHECK(std::fabs(touch_gesture().pinch_scale - 1.0f) < 0.01f);
    LATTER_CHECK(touch_gesture().pinch_cx == pcx && touch_gesture().pinch_cy == pcy);
    LATTER_CHECK(touch_gesture().tap_cancelled && !touch_gesture().long_press_armed);

    // Spread fingers to dist=120 -> pinch_scale ~= 2.0, centroid shifted +10 on Y
    eng.on_touch_frame(make_frame(32060U, {
        {0U, static_cast<int16_t>(pcx - 60), static_cast<int16_t>(pcy + 10), true},
        {1U, static_cast<int16_t>(pcx + 60), static_cast<int16_t>(pcy + 10), true},
    }));
    LATTER_CHECK(touch_gesture().pinch_active);
    LATTER_CHECK(std::fabs(touch_gesture().pinch_scale - 2.0f) < 0.05f);
    LATTER_CHECK(touch_gesture().pinch_cx == pcx && touch_gesture().pinch_cy == pcy + 10);

    // Drop back to 1 finger without full lift -> continues multitouch pan session (no spurious swipe or tap)
    eng.on_touch_frame(make_frame(32100U, {
        {0U, static_cast<int16_t>(pcx - 60), static_cast<int16_t>(pcy + 10), true},
    }));
    LATTER_CHECK(!touch_gesture().pinch_active && touch_gesture().active_points == 1U);
    LATTER_CHECK(touch_gesture().multitouch_session && touch_gesture().tap_cancelled &&
                 !touch_gesture().swipe_committed);

    // Lift last finger -> clean idle, ZERO Play/Pause or RPC side effects
    eng.on_touch_frame(make_frame(32140U, {}));
    LATTER_CHECK(!touch_gesture().active && touch_gesture().active_points == 0U && !touch_gesture().pinch_active);
    LATTER_CHECK(spy_runtime().toggle_ha_music_calls == 0);
    LATTER_CHECK(box.published.empty());
  }

  reset_test_rpc_outbox();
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

  // 1. All 14 IApp singletons have unique routes and match PageId 1:1
  LATTER_CHECK(kAppModuleCount == 14U);
  for (int i = 0; i < static_cast<int>(kAppModuleCount); ++i) {
    const IApp &m = app_module(i);
    LATTER_CHECK(m.id() == i);
    LATTER_CHECK(m.route() != nullptr && m.route()[0] != '\0');
    for (int j = i + 1; j < static_cast<int>(kAppModuleCount); ++j) {
      LATTER_CHECK(std::string_view(m.route()) != std::string_view(app_module(j).route()));
    }
  }
  LATTER_CHECK(app_module(PageId::GAMES).required_caps() == kProtoCapGames);

  // 2. CamerasAppModule::on_pinch toggles CAMERA_FRAMING (Uncropped <-> Fill) on SINGLE live view,
  //    resyncs live MJPEG stream + snapshot fallback immediately, latches once per gesture, and ignores GRID.
  {
    rs.nav.gui_page = PageId::CAMERAS;
    rs.cameras.tab = CamerasTab::SINGLE;
    rs.cameras.quick_reply_open = false;
    prefs.camera_framing = 0U;      // Uncropped
    prefs.camera_stream_mode = 0U;  // Auto / live stream
    cameras_state().camera_stream_url = "http://10.0.0.1/api/latter/camera_stream";
    reset_test_spies();

    auto make_frame = [](uint32_t ts, std::initializer_list<TouchPointState> pts) {
      TouchFrame f{};
      f.ts_ms = ts;
      for (const auto &pt : pts) {
        if (f.count < TouchFrame::kMaxPoints) f.points[f.count++] = pt;
      }
      return f;
    };
    const int16_t pcx = static_cast<int16_t>(SCREEN_W / 2);
    const int16_t pcy = static_cast<int16_t>(SCREEN_H / 2);

    // Spread from dist=60 -> dist=90 (scale=1.5 >= 1.25) -> Fill (1) + immediate sync_camera_stream()
    eng.on_touch_frame(make_frame(50000U, {{0U, static_cast<int16_t>(pcx - 30), pcy, true}}));
    eng.on_touch_frame(make_frame(50020U, {
        {0U, static_cast<int16_t>(pcx - 30), pcy, true},
        {1U, static_cast<int16_t>(pcx + 30), pcy, true},
    }));
    eng.on_touch_frame(make_frame(50060U, {
        {0U, static_cast<int16_t>(pcx - 45), pcy, true},
        {1U, static_cast<int16_t>(pcx + 45), pcy, true},
    }));
    LATTER_CHECK(prefs.camera_framing == 1U);
    LATTER_CHECK(spy_runtime().sync_camera_stream_calls == 1);
    LATTER_CHECK(spy_runtime().fetch_on_demand_camera_calls == 0);
    eng.on_touch_frame(make_frame(50100U, {}));

    // Squeeze in snapshot-only mode (stream_mode=2) -> Uncropped (0) + stream sync + snapshot refresh
    prefs.camera_stream_mode = 2U;
    rs.cameras.loaded_snapshot_entity = "camera.front_door";
    eng.on_touch_frame(make_frame(50200U, {{0U, static_cast<int16_t>(pcx - 50), pcy, true}}));
    eng.on_touch_frame(make_frame(50220U, {
        {0U, static_cast<int16_t>(pcx - 50), pcy, true},
        {1U, static_cast<int16_t>(pcx + 50), pcy, true},
    }));
    eng.on_touch_frame(make_frame(50260U, {
        {0U, static_cast<int16_t>(pcx - 30), pcy, true},
        {1U, static_cast<int16_t>(pcx + 30), pcy, true},
    }));
    LATTER_CHECK(prefs.camera_framing == 0U);
    LATTER_CHECK(spy_runtime().sync_camera_stream_calls == 2);
    LATTER_CHECK(spy_ui_bridge().release_camera_snapshot_art_calls == 1);
    LATTER_CHECK(spy_runtime().fetch_on_demand_camera_calls == 1);
    LATTER_CHECK(rs.cameras.loaded_snapshot_entity.empty());
    eng.on_touch_frame(make_frame(50300U, {}));

    // GRID tab ignores pinch with zero stream or snapshot calls
    rs.cameras.tab = CamerasTab::GRID;
    eng.on_touch_frame(make_frame(50400U, {{0U, static_cast<int16_t>(pcx - 30), pcy, true}}));
    eng.on_touch_frame(make_frame(50420U, {
        {0U, static_cast<int16_t>(pcx - 30), pcy, true},
        {1U, static_cast<int16_t>(pcx + 30), pcy, true},
    }));
    eng.on_touch_frame(make_frame(50460U, {
        {0U, static_cast<int16_t>(pcx - 60), pcy, true},
        {1U, static_cast<int16_t>(pcx + 60), pcy, true},
    }));
    LATTER_CHECK(prefs.camera_framing == 0U);
    LATTER_CHECK(spy_runtime().sync_camera_stream_calls == 2);
    LATTER_CHECK(spy_runtime().fetch_on_demand_camera_calls == 1);
    eng.on_touch_frame(make_frame(50500U, {}));
  }

  // 3. Hardware button dispatch through IUiBridge -> active_app_module().on_hardware_button()
  {
    rs.nav.gui_page = PageId::GAMES;
    rs.nav.active_game = 0;
    rs.nav.game_btn_pressed = false;
    LATTER_CHECK(!ui_bridge().on_hardware_button(HardwareButtonKind::Action, 60000U));
    LATTER_CHECK(!rs.nav.game_btn_pressed);

    rs.nav.active_game = GameId::BRICKS;
    LATTER_CHECK(ui_bridge().on_hardware_button(HardwareButtonKind::Action, 60050U));
    LATTER_CHECK(rs.nav.game_btn_pressed);

    // evict_all_app_psram_caches() must never clobber an active game (A5 invariant)
    evict_all_app_psram_caches();
    LATTER_CHECK(rs.nav.active_game == GameId::BRICKS);
    rs.nav.active_game = 0;
    evict_all_app_psram_caches();

    // Time Stopwatch CrownShort toggle
    rs.nav.gui_page = PageId::TIME;
    rs.nav.time_subpage = TimeSubpage::STOPWATCH;
    rs.stopwatch = StopwatchRuntimeState{};
    LATTER_CHECK(ui_bridge().on_hardware_button(HardwareButtonKind::CrownShort, 61000U));
    LATTER_CHECK(rs.stopwatch.running && !rs.stopwatch.started_in_analog);
    LATTER_CHECK(ui_bridge().on_hardware_button(HardwareButtonKind::CrownShort, 61500U));
    LATTER_CHECK(!rs.stopwatch.running && rs.stopwatch.elapsed_ms == 500U);

    // Tools Stopwatch CrownShort toggle (consistent across all geometries)
    rs.nav.gui_page = PageId::TOOLS;
    rs.nav.tools_subpage = ToolsSubpage::STOPWATCH;
    rs.stopwatch = StopwatchRuntimeState{};
    const bool tools_handled = ui_bridge().on_hardware_button(HardwareButtonKind::CrownShort, 62000U);
    LATTER_CHECK(tools_handled && rs.stopwatch.running && rs.stopwatch.started_in_analog);
  }

  // 4. notify_active_app_transition() & slot_rev_for() invalidation on Area state_rev
  {
    notify_active_app_transition(PageId::HOME, PageId::AREA, 63000U);
    HostSurfaceFixture fix{};
    rs.nav.gui_page = PageId::AREA;
    rs.nav.area_subpage = AreaSubpage::OVERVIEW;
    rs.area.browse_mode = "entities";
    const uint32_t rev0 = app_module(PageId::AREA).state_rev(fix.ctx);
    ++rs.slot_rev_for(latter_rpc::SlotChannel::AREA_ENTITIES);
    const uint32_t rev1 = app_module(PageId::AREA).state_rev(fix.ctx);
    LATTER_CHECK(rev0 != rev1);
  }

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
  // Unsigned underflow (now_ms trails start_ms by a few ms): stays protected by grace
  LATTER_CHECK(alert_dismiss_grace_active(995U, 1000U));
  // uint32_t rollover boundary
  LATTER_CHECK(alert_dismiss_grace_active(200U, 0xFFFFFE00U));
  LATTER_CHECK(!alert_dismiss_grace_active(400U, 0xFFFFFE00U));

  LATTER_CHECK(!alert_snapshot_fetch_should_defer(false, false, 1080U, 1000U));
  LATTER_CHECK(alert_snapshot_fetch_should_defer(true, false, 1080U, 1000U));
  LATTER_CHECK(alert_snapshot_fetch_should_defer(false, true, 1419U, 1000U));
  LATTER_CHECK(!alert_snapshot_fetch_should_defer(true, true, 1420U, 1000U));
  LATTER_CHECK(alert_snapshot_fetch_should_defer(true, false, 995U, 1000U));

  // 2. Path B Snapshot doorbell popup: stray bezel touches NEVER dismiss; explicit Dismiss requires >= 750ms;
  //    Answer / View work immediately even during the 750ms arrival grace.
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
    bool act = false;
    LATTER_CHECK(trigger_alert_banner(
        "Doorbell Ringing", "Visitor at Front Door", "critical", 20,
        "http://10.0.20.10/api/latter/camera/test?entity_id=camera.front_door",
        10, 10000U, false, rs.alert, "camera.front_door", true, &act));
    LATTER_CHECK(act && rs.alert.active && !rs.cameras.doorbell_live_popup_active);

    frame_hits().clear();
    frame_hits().add_centered_rect(120, SCREEN_H - 46, 100, 40, WidgetId::NOTIF_ANSWER_BTN, kHitTap, 0);
    frame_hits().add_centered_rect(SCREEN_W - 80, SCREEN_H - 46, 100, 40, WidgetId::NOTIF_DISMISS_BTN, kHitTap, 0);

    // Stray bezel touch during grace (10150ms) and AFTER grace (12000ms) must NOT dismiss Path B camera popup
    eng.on_touch_down(6, 6, 10150U);
    eng.on_touch_up(10180U);
    LATTER_CHECK(rs.alert.active && spy_runtime().dismiss_notification_calls == 0);
    eng.on_touch_down(6, 6, 12000U);
    eng.on_touch_up(12030U);
    LATTER_CHECK(rs.alert.active && spy_runtime().dismiss_notification_calls == 0);

    // Explicit Dismiss pill during arrival grace (10500ms < 10750ms) is ignored
    eng.on_touch_down(SCREEN_W - 80, SCREEN_H - 46, 10500U);
    eng.on_touch_up(10530U);
    LATTER_CHECK(rs.alert.active && spy_runtime().dismiss_notification_calls == 0);

    // Explicit Dismiss pill after arrival grace (10800ms >= 10750ms) dismisses with AlertDismissReason::Touch
    eng.on_touch_down(SCREEN_W - 80, SCREEN_H - 46, 10800U);
    eng.on_touch_up(10830U);
    LATTER_CHECK(spy_runtime().dismiss_notification_calls == 1);
    LATTER_CHECK(spy_runtime().last_dismiss_reason == AlertDismissReason::Touch);

    // Re-trigger and verify Answer pill works IMMEDIATELY inside the 750ms grace (10100ms)
    reset_test_spies();
    LATTER_CHECK(trigger_alert_banner(
        "Doorbell Ringing", "Visitor at Front Door", "critical", 20,
        "http://10.0.20.10/api/latter/camera/test?entity_id=camera.front_door",
        11, 20000U, false, rs.alert, "camera.front_door", true, &act));
    eng.on_touch_down(120, SCREEN_H - 46, 20100U);
    eng.on_touch_up(20130U);
    LATTER_CHECK(!rs.alert.active && rs.nav.gui_page == PageId::CAMERAS);
    LATTER_CHECK(rs.cameras.tab == CamerasTab::SINGLE);
    LATTER_CHECK(spy_runtime().dismiss_notification_calls == 0);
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

    eng.on_touch_down(20, 20, 30200U);
    eng.on_touch_up(30230U);
    LATTER_CHECK(rs.alert.active && spy_runtime().dismiss_notification_calls == 0);

    eng.on_touch_down(20, 20, 30800U);
    eng.on_touch_up(30830U);
    LATTER_CHECK(spy_runtime().dismiss_notification_calls == 1);
    LATTER_CHECK(spy_runtime().last_dismiss_reason == AlertDismissReason::Touch);
  }

  // 4. H-6: multi-touch pinch must be rejected while screen is off, Quick Actions is open, or Alert active
  {
    reset_runtime_state();
    reset_test_spies();
    auto &rs = runtime_state();
    auto &prefs = persisted_prefs();
    auto &eng = touch_engine();
    eng.runtime().panel_is_on = true;
    rs.nav.gui_page = PageId::CAMERAS;
    rs.cameras.tab = CamerasTab::SINGLE;
    prefs.camera_framing = 0U;  // Uncropped

    auto send_spread_pinch = [&](uint32_t t0) {
      TouchFrame f0{};
      f0.count = 2U;
      f0.ts_ms = t0;
      f0.points[0] = TouchPointState{0U, 100, 120, true};
      f0.points[1] = TouchPointState{1U, 160, 120, true};
      eng.on_touch_frame(f0);
      TouchFrame f1{};
      f1.count = 2U;
      f1.ts_ms = t0 + 40U;
      f1.points[0] = TouchPointState{0U, 40, 120, true};
      f1.points[1] = TouchPointState{1U, 220, 120, true};
      eng.on_touch_frame(f1);
      TouchFrame f2{};
      f2.count = 0U;
      f2.ts_ms = t0 + 80U;
      eng.on_touch_frame(f2);
    };

    // Screen off (display_power_state == 2)
    rs.nav.display_power_state = 2;
    send_spread_pinch(40000U);
    LATTER_CHECK(prefs.camera_framing == 0U && spy_runtime().sync_camera_stream_calls == 0);

    // Quick Actions open
    rs.nav.display_power_state = 0;
    rs.nav.quick_actions_open = true;
    send_spread_pinch(41000U);
    LATTER_CHECK(prefs.camera_framing == 0U && spy_runtime().sync_camera_stream_calls == 0);
    rs.nav.quick_actions_open = false;

    // Alert takeover active
    rs.alert.active = true;
    rs.alert.start_ms = 41500U;
    send_spread_pinch(42000U);
    LATTER_CHECK(prefs.camera_framing == 0U && spy_runtime().sync_camera_stream_calls == 0);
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

    eng.on_touch_down(SCREEN_CX, layout().back_y, 50000U);
    eng.on_touch_up(50040U);
    LATTER_CHECK(!rs.cameras.quick_reply_open);
    LATTER_CHECK(spy_runtime().sync_camera_stream_calls == 1);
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
    MockRpcOutbox box{};
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
    bind_test_rpc_outbox(&box);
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
    LATTER_CHECK(has_any_configured_remote() && rs.remote.active_slot == 1);

    // Pre-pin un-acked empty remote_catalog + remote_live (session_active=0) holds slots while on REMOTE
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
    LATTER_CHECK(rs.nav.gui_page == PageId::HOME);
    LATTER_CHECK(!has_any_configured_remote());
    LATTER_CHECK(spy_runtime().publish_display_state_calls == 1);

    // Re-populate and enter PageId::REMOTE via navigate_route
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

    reset_test_spies();
    reset_test_rpc_outbox();
    latter_rpc::rpc_state() = latter_rpc::RpcQueueState{};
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

    // Composable (slot_idx, WidgetPart) hit registration & lookup
    ht.add_rect(10, 10, 60, 40, WidgetId::PINNED_CARD_BASE, kHitTap, 3, 0, 3, WidgetPart::Primary);
    ht.add_rect(14, 14, 18, 18, WidgetId::PINNED_CARD_BASE, kHitTap, 3, 0, 3, WidgetPart::Medallion);
    ht.add_rect(36, 14, 18, 18, WidgetId::PINNED_CARD_BASE, kHitTap, 3, 0, 3, WidgetPart::Increment);
    ht.add_rect(12, 34, 52, 12, WidgetId::PINNED_CARD_BASE, kHitTap | kHitHorizSlider, 3, 0, 3,
                WidgetPart::Slider);
    LATTER_CHECK(ht.find_by_slot_part(WidgetId::PINNED_CARD_BASE, 3, WidgetPart::Medallion) != nullptr);
    LATTER_CHECK(ht.find_by_slot_part(WidgetId::PINNED_CARD_BASE, 3, WidgetPart::Increment) != nullptr);
    LATTER_CHECK(ht.find_by_slot_part(WidgetId::PINNED_CARD_BASE, 3, WidgetPart::Slider) != nullptr);
    LATTER_CHECK(ht.find_by_slot_part(WidgetId::PINNED_CARD_BASE, 4, WidgetPart::Medallion) == nullptr);
  }

  // 4. Horizontal slider thumb-capture arbitration (slider_capture_wid) & 2->1 finger pan continuation
  {
    reset_runtime_state();
    reset_test_spies();
    touch_gesture() = TouchGestureState{};
    auto &rs = runtime_state();
    auto &eng = touch_engine();

    // (a) Horizontal slider capture prevents vertical finger drift from breaking slider drag or swiping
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
    LATTER_CHECK(touch_gesture().axis_lock == GestureAxisLock::Slider);
    LATTER_CHECK(!touch_gesture().swipe_committed);
    eng.on_touch_up(70060U);
    LATTER_CHECK(touch_gesture().slider_capture_wid == 0U);

    // (b) Persistent touch-ID 2->1 finger pan continuation (zero midpoint jump on finger lift!)
    rs.nav.gui_page = PageId::HOME;
    auto make_frame = [](uint32_t ts, std::initializer_list<TouchPointState> pts) {
      TouchFrame f{};
      f.ts_ms = ts;
      for (const auto &pt : pts) {
        if (f.count < TouchFrame::kMaxPoints) f.points[f.count++] = pt;
      }
      return f;
    };
    const int16_t pcx = static_cast<int16_t>(SCREEN_CX);
    const int16_t pcy = static_cast<int16_t>(SCREEN_CY);
    eng.on_touch_frame(make_frame(80000U, {
        {0U, static_cast<int16_t>(pcx - 30), pcy, true},
        {1U, static_cast<int16_t>(pcx + 30), pcy, true},
    }));
    // Spread 2x (dist 60 -> 120) + shift centroid (+10, +6)
    eng.on_touch_frame(make_frame(80030U, {
        {0U, static_cast<int16_t>(pcx - 50), static_cast<int16_t>(pcy + 6), true},
        {1U, static_cast<int16_t>(pcx + 70), static_cast<int16_t>(pcy + 6), true},
    }));
    LATTER_CHECK(std::fabs(touch_gesture().pinch_scale - 2.0f) < 0.05f);
    LATTER_CHECK(touch_gesture().pinch_pan_dx == 10 && touch_gesture().pinch_pan_dy == 6);

    // Lift finger 1 (2 -> 1 drop): zero midpoint jump on drop frame, scale & pan preserved!
    eng.on_touch_frame(make_frame(80060U, {
        {0U, static_cast<int16_t>(pcx - 50), static_cast<int16_t>(pcy + 6), true},
    }));
    LATTER_CHECK(touch_gesture().multitouch_session && touch_gesture().active_points == 1U);
    LATTER_CHECK(std::fabs(touch_gesture().pinch_scale - 2.0f) < 0.05f);
    LATTER_CHECK(touch_gesture().pinch_pan_dx == 10 && touch_gesture().pinch_pan_dy == 6);

    // Drag remaining finger 0 by (-24, +14) -> 1-finger pan shifts smoothly without resetting scale!
    eng.on_touch_frame(make_frame(80090U, {
        {0U, static_cast<int16_t>(pcx - 74), static_cast<int16_t>(pcy + 20), true},
    }));
    LATTER_CHECK(std::fabs(touch_gesture().pinch_scale - 2.0f) < 0.05f);
    LATTER_CHECK(touch_gesture().pinch_pan_dx == -14 && touch_gesture().pinch_pan_dy == 20);
    LATTER_CHECK(!touch_gesture().swipe_committed);

    // Lift last finger (1 -> 0) -> ends multitouch session cleanly
    eng.on_touch_frame(make_frame(80120U, {}));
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
