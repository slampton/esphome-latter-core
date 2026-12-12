#include "test_harness.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace latter_test {

#if !LATTER_HAS_TOUCH && !LATTER_HAS_AUDIO && !LATTER_HAS_MIC && !LATTER_HAS_SPEAKER

static_assert(LATTER_HAS_TOUCH == 0, "CAP_ABSENT target requires LATTER_HAS_TOUCH=0");
static_assert(LATTER_HAS_AUDIO == 0, "CAP_ABSENT target requires LATTER_HAS_AUDIO=0");
static_assert(LATTER_HAS_MIC == 0, "CAP_ABSENT target requires LATTER_HAS_MIC=0");
static_assert(LATTER_HAS_SPEAKER == 0, "CAP_ABSENT target requires LATTER_HAS_SPEAKER=0");

namespace {

struct CapAbsentRuntimeCounters {
  std::vector<latter_ui::UiHostCmd> cmds{};
};

CapAbsentRuntimeCounters &cap_counters() {
  static CapAbsentRuntimeCounters c{};
  return c;
}

void cap_host_cmd(latter_ui::UiHostCmd cmd, int /*arg0*/, int /*arg1*/) {
  cap_counters().cmds.push_back(cmd);
}

latter_ui::UiTouchRuntime make_cap_rt() {
  latter_ui::UiTouchRuntime rt{};
  rt.exec_cmd = &cap_host_cmd;
  return rt;
}

void render_full(HostSurfaceFixture &fix) {
  using namespace latter_ui;
  frame_hits().clear();
  populate_frame_context_state(fix.ctx);
  FrameRenderPlan plan{};
  dirty_band().mark_full();
  if (prepare_frame_plan(fix.ctx, plan)) {
    fix.fill();
    render_composed_frame(fix.surf, fix.ctx, plan);
  }
  LATTER_CHECK(frame_hits().dropped_count == 0U);
}

void test_rotary_touchless_navigation() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  cap_counters() = CapAbsentRuntimeCounters{};
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};
  prefs.home_screen_enabled = true;

  HostSurfaceFixture fix{};
  touch_engine().runtime() = make_cap_rt();
  TouchGestureEngine &eng = touch_engine();

  // 1. Focus ring is permanently active when LATTER_HAS_TOUCH == 0 (even after clear / >8s idle).
  ui_focus_index() = 0;
  clear_ui_focus();
  LATTER_CHECK(ui_focus_active(1000U));
  LATTER_CHECK(ui_focus_active(900000U));

  // 2. System Power rows must suppress TAP_WAKE when LATTER_HAS_TOUCH == 0.
  SysPowerRowId p_rows[6]{};
  const int p_cnt = collect_system_power_rows(p_rows);
  for (int i = 0; i < p_cnt; ++i) {
    LATTER_CHECK(p_rows[i] != SysPowerRowId::TAP_WAKE);
  }

  // 3. Home rotary stepping wraps cleanly through focusable slots.
  rs.nav.gui_page = PageId::HOME;
  render_full(fix);
  const int home_foc_cnt = frame_hits().focus_count();
  LATTER_CHECK(home_foc_cnt >= 2);
  ui_focus_index() = 0;
  eng.on_input_event("next", 1, 1000U);
  LATTER_CHECK(ui_focus_index() == 1);
  eng.on_input_event("cw", 1, 1100U);
  LATTER_CHECK(ui_focus_index() == (2 % home_foc_cnt));
  eng.on_input_event("prev", -1, 1200U);
  LATTER_CHECK(ui_focus_index() == 1);
  eng.on_input_event("ccw", -1, 1300U);
  LATTER_CHECK(ui_focus_index() == 0);
  eng.on_input_event("ccw", -1, 1400U);
  LATTER_CHECK(ui_focus_index() == home_foc_cnt - 1);

  // 4. Clock exit via BOTH "select" and "back".
  rs.nav.gui_page = PageId::CLOCK;
  render_full(fix);
  eng.on_input_event("select", 0, 2000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  rs.nav.gui_page = PageId::CLOCK;
  render_full(fix);
  eng.on_input_event("back", 0, 2100U);
  LATTER_CHECK(rs.nav.gui_page == PageId::HOME);

  // 5. Flashlight exit via BOTH "back" (W3-1 fix) and "select".
  rs.nav.gui_page = PageId::TOOLS;
  rs.nav.tools_subpage = ToolsSubpage::FLASHLIGHT;
  render_full(fix);
  eng.on_input_event("back", 0, 3000U);
  LATTER_CHECK(rs.nav.gui_page == PageId::TOOLS);
  LATTER_CHECK(rs.nav.tools_subpage == 0);

  rs.nav.tools_subpage = ToolsSubpage::FLASHLIGHT;
  render_full(fix);
  eng.on_input_event("select", 0, 3200U);
  LATTER_CHECK(rs.nav.gui_page == PageId::TOOLS);
  LATTER_CHECK(rs.nav.tools_subpage == 0);

  // 6. Quick Actions & "home" / "back" handling.
  rs.nav.gui_page = PageId::HOME;
  rs.nav.quick_actions_open = false;
  eng.on_input_event("quick_actions", 0, 4000U);
  LATTER_CHECK(rs.nav.quick_actions_open);
  render_full(fix);
  eng.on_input_event("back", 0, 4200U);
  LATTER_CHECK(!rs.nav.quick_actions_open);

  // 7. Mode-bar + More Menu rotary stepping on Home Hub.
  auto &ac = area_ctx_state();
  ac.epoch = 1U;
  ac.area_id = "living_room";
  ac.home_categories = "alarm,intercom,thermostat,entry,vacuum";
  ac.alarm_entity = "alarm_control_panel.home";
  home_hub_state().thermostat_count = 1;
  home_hub_state().entry_count = 1;
  home_hub_state().vacuum_count = 1;
  prefs.nav_bar_overflow = static_cast<uint8_t>(NavBarOverflowMode::MoreMenu);
  rs.nav.gui_page = PageId::HOME_HUB;
  home_hub_tab() = HomeHubTab::ALARM;
  home_hub_state().more_open = false;
  render_full(fix);
  int more_foc = -1;
  for (int i = 0; i < frame_hits().focus_count(); ++i) {
    const HitRegion *r = frame_hits().focus_at(i);
    if (r != nullptr && r->widget_id >= WidgetId::MODE_BAR_SLOT_BASE &&
        r->widget_id < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots) {
      more_foc = i;
    }
  }
  LATTER_CHECK(more_foc >= 0);
  ui_focus_index() = more_foc;
  eng.on_input_event("select", 0, 5000U);
  LATTER_CHECK(home_hub_state().more_open);
  LATTER_CHECK(ui_focus_index() == 0);
  render_full(fix);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::BACK_BUTTON) != nullptr);
  eng.on_input_event("back", 0, 5200U);
  LATTER_CHECK(!home_hub_state().more_open);

  // 8. Time alarm field editing via rotary delta & select toggle.
  rs.nav.gui_page = PageId::TIME;
  rs.nav.time_subpage = TimeSubpage::ALARMS;
  prefs.alarm_count = 1;
  prefs.alarms[0].hour = 7U;
  prefs.alarms[0].minute = 30U;
  rs.alarms.edit_idx = 1;
  rs.nav.alarm_edit_field = 0;
  eng.on_input_event("next", 1, 6000U);
  LATTER_CHECK(prefs.alarms[0].hour == 8U);
  eng.on_input_event("select", 0, 6100U);
  LATTER_CHECK(rs.nav.alarm_edit_field == 1);
  eng.on_input_event("prev", -1, 6200U);
  LATTER_CHECK(prefs.alarms[0].minute == 29U);

  // 9. Remote D-PAD focus ring (kHitFocusSlot / kHitFocusCircle).
  remote_state().slots_summary = "media_player.tv|Living Room TV|on|0|15";
  parse_latter_remote_slots_summary(remote_state().slots_summary);
  rs.nav.gui_page = PageId::REMOTE;
  rs.nav.remote_subpage = RemoteSubpage::DPAD;
  render_full(fix);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::REMOTE_DPAD_OK) != nullptr);
  LATTER_CHECK(frame_hits().focus_count() >= 5);
}

void test_audioless_suppression_and_noops() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  cap_counters() = CapAbsentRuntimeCounters{};
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};

  HostSurfaceFixture fix{};
  touch_engine().runtime() = make_cap_rt();
  TouchGestureEngine &eng = touch_engine();

  // 1. Settings Dashboard omits Audio tile & Audio rows collector returns 0.
  SysDashboardTileSpec tiles[kMaxSystemDashboardItems]{};
  const int t_cnt = collect_system_dashboard_tiles(tiles);
  for (int i = 0; i < t_cnt; ++i) {
    LATTER_CHECK(tiles[i].route != RouteId::SETTINGS_AUDIO);
  }
  SysAudioRowId a_rows[4]{};
  LATTER_CHECK(collect_system_audio_rows(a_rows) == 0);

  // 2. Quick Actions omits volume mute + slider when LATTER_HAS_SPEAKER == 0.
  rs.nav.gui_page = PageId::HOME;
  rs.nav.quick_actions_open = true;
  render_full(fix);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::QUICK_VOL_SLIDER) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::QUICK_VOL_MUTE_BTN) == nullptr);
  rs.nav.quick_actions_open = false;

  // 3. Home Hub Broadcast omits INTERCOM_SPEAK_BTN when LATTER_HAS_MIC == 0.
  area_ctx_state().epoch = 1U;
  area_ctx_state().home_categories = "alarm,intercom";
  area_ctx_state().broadcast_phrases = "Dinner is ready|On my way";
  rs.nav.gui_page = PageId::HOME_HUB;
  home_hub_tab() = HomeHubTab::INTERCOM;
  render_full(fix);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::INTERCOM_SPEAK_BTN) == nullptr);

  // 4. Cameras Single omits Listen & Push-To-Talk buttons when LATTER_HAS_SPEAKER/MIC == 0.
  area_ctx_state().cameras_summary = "camera.front|Front Door||9|";
  rs.nav.gui_page = PageId::CAMERAS;
  rs.cameras.tab = CamerasTab::SINGLE;
  rs.cameras.hud_active = true;
  rs.cameras.hud_timer = fix.ctx.now_ms;
  render_full(fix);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::CAM_LISTEN_BTN) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::CAM_PTT_BTN) == nullptr);

  // 5. Calendar New Event omits Voice Dictation mic buttons when LATTER_HAS_MIC == 0.
  rs.nav.gui_page = PageId::CALENDAR;
  rs.cal.subpage = CalendarSubpage::OVERVIEW;
  rs.cal.drilldown = CalDrilldown::ADD_STEP1;
  render_full(fix);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::CAL_ADD_TITLE_MIC) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::CAL_ADD_LOC_MIC) == nullptr);

  // 6. Remote hides MIC mode-bar slot even when remote_caps carries kRemCapTextInput.
  rs.remote.remote_caps = kRemCapTextInput;
  LATTER_CHECK(!remote_has_mic_slot(rs));
  LATTER_CHECK(remote_mode_bar_count(rs) == 4);

  // 7. Games Launcher hides GAMES_SOUND_BTN when LATTER_HAS_SPEAKER == 0.
  rs.nav.gui_page = PageId::GAMES;
  rs.nav.active_game = 0;
  render_full(fix);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::GAMES_PLAY_BTN) != nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::GAMES_SOUND_BTN) == nullptr);

  // 8. Audio arbitrator & dictation triggers remain safe no-ops / cleanly blocked.
  audio_arbitrator().reset();
  (void)audio_arbitrator().step(7000U, AudioArbitratorInputs{});
  eng.on_touch_down(SCREEN_CX, SCREEN_CY, 7500U);
  eng.on_touch_up(7550U);
  LATTER_CHECK(!rs.intercom.broadcast_dictation_active);
  LATTER_CHECK(!rs.remote.dictation_active);
}

}  // namespace

void run_cap_absent_matrix_tests() {
  test_rotary_touchless_navigation();
  test_audioless_suppression_and_noops();
}

#else

void run_cap_absent_matrix_tests() {}

#endif

}  // namespace latter_test

#ifdef LATTER_CAP_ABSENT_STANDALONE_MAIN
int main() {
  latter_test::run_cap_absent_matrix_tests();
  std::printf("[HOST CAP_ABSENT MATRIX] Rotary (HAS_TOUCH=0) & Audio-less (HAS_AUDIO/MIC/SPEAKER=0) passed on %dx%d\n",
              latter_ui::SCREEN_W, latter_ui::SCREEN_H);
  return 0;
}
#endif
