// ==============================================================================
// Latter Compiled On-Device Time & Calendar Touch Dispatch
// (components/latter_ui/touch_dispatch_time_cal.cpp)
// ==============================================================================

#include "touch_dispatch_internal.h"
#include "ui_control_grid.h"
#include "ui_pages.h"
#include "ui_touch_recognizer.h"
#include "latter_actions.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace latter_ui {
using namespace latter_core;
using namespace touch_detail;

namespace {

inline CalendarSourceMeta *touch_cal_sources_scratch() {
  static_assert(std::is_trivially_copyable_v<CalendarSourceMeta>,
                "CalendarSourceMeta must stay POD for evictable PSRAM scratch");
  static CalendarSourceMeta *s_buf = nullptr;
  static const bool s_touch_cal_evictor_reg = register_psram_cache_evictor([]() noexcept {
    if (s_buf != nullptr) {
      ui_psram_free(s_buf);
      s_buf = nullptr;
    }
  });
  (void)s_touch_cal_evictor_reg;
  if (s_buf == nullptr) {
    s_buf = static_cast<CalendarSourceMeta *>(
        ui_psram_calloc(static_cast<size_t>(kMaxCalendarSources), sizeof(CalendarSourceMeta)));
  }
  return s_buf;
}

inline void open_calendar_composer(DeviceRuntimeState &rs,
                                   const UiTouchRuntime &rt,
                                   int32_t today_ymd,
                                   uint32_t now_ms) {
  stop_calendar_dictation_if_active(rs, rt, now_ms);
  const int writable_cnt =
      collect_writable_calendar_sources(calendar_state().calendars_meta, nullptr, nullptr);
  rs.cal.drilldown = CalDrilldown::ADD_STEP1;
  rs.cal.delete_confirm_open = false;
  rs.cal.picker_page = 0;
  rs.cal.draft_ymd = (rs.cal.subpage == CalendarSubpage::OVERVIEW || rs.cal.selected_ymd <= 0)
                         ? today_ymd
                         : rs.cal.selected_ymd;
  rs.cal.draft_title = "Reminder";
  rs.cal.draft_location.clear();
  rs.cal.draft_rrule_idx = 0U;
  rs.cal.draft_all_day = false;
  rs.cal.draft_cal_idx =
      (writable_cnt > 0)
          ? static_cast<uint8_t>(std::clamp<int>(rs.cal.draft_cal_idx, 0, writable_cnt - 1))
          : 0U;
  const int next_h = (rt.time_valid && rt.time_hour >= 0)
                         ? ((rt.time_hour >= 23) ? 23 : std::clamp(rt.time_hour + 1, 8, 22))
                         : 9;
  rs.cal.draft_start_min = static_cast<int16_t>(next_h * 60);
  rs.cal.draft_end_min = static_cast<int16_t>(std::min(1440, (next_h + 1) * 60));
  rs.cal.draft_time_field = 0U;
}

inline void submit_calendar_draft_event(DeviceRuntimeState &rs,
                                        const PersistedDevicePrefs & /*prefs*/,
                                        uint32_t now_ms) {
  CalendarSourceMeta *writable_sources = touch_cal_sources_scratch();
  const int writable_cnt = (writable_sources != nullptr)
      ? collect_writable_calendar_sources(calendar_state().calendars_meta, writable_sources, nullptr)
      : 0;
  std::string_view cal_ent{};
  if (writable_cnt > 0) {
    const int w_idx = std::clamp<int>(rs.cal.draft_cal_idx, 0, writable_cnt - 1);
    cal_ent = writable_sources[w_idx].entity_id;
  }
  const std::string_view title_sv =
      rs.cal.draft_title.empty() ? std::string_view("Reminder") : std::string_view(rs.cal.draft_title);
  const int r_idx = std::clamp<int>(rs.cal.draft_rrule_idx, 0, 6);
  const std::string_view rrule_sv = kCalRepeatRrules[r_idx];
  const int32_t ev_ymd = (rs.cal.draft_ymd > 0) ? rs.cal.draft_ymd : 20260101;

  if (rs.cal.draft_all_day) {
    char s_date[12];
    char e_date[12];
    format_ymd_iso(ev_ymd, s_date);
    format_ymd_iso(add_days_ymd(ev_ymd, 1), e_date);
    latter_core::emit_calendar_create_event(
        cal_ent, title_sv, true, s_date, e_date, rs.cal.draft_location, rrule_sv);
  } else {
    const int s_min = std::clamp<int>(rs.cal.draft_start_min, 0, 1425);
    const int e_min = std::clamp<int>(std::max<int>(rs.cal.draft_end_min, s_min + 15), 15, 1440);
    char s_date[12];
    char e_date[12];
    format_ymd_iso(ev_ymd, s_date);
    const int32_t end_ymd = (e_min >= 1440) ? add_days_ymd(ev_ymd, 1) : ev_ymd;
    const int eff_e_min = (e_min >= 1440) ? 0 : e_min;
    format_ymd_iso(end_ymd, e_date);
    char s_dt[32];
    char e_dt[32];
    std::snprintf(s_dt, sizeof(s_dt), "%sT%02d:%02d:00", s_date, s_min / 60, s_min % 60);
    std::snprintf(e_dt, sizeof(e_dt), "%sT%02d:%02d:00", e_date, eff_e_min / 60, eff_e_min % 60);
    latter_core::emit_calendar_create_event(
        cal_ent, title_sv, false, s_dt, e_dt, rs.cal.draft_location, rrule_sv);
  }

  rs.cal.selected_ymd = ev_ymd;
  rs.cal.drilldown = CalDrilldown::NONE;
  rs.cal.delete_confirm_open = false;
  rs.cal.feedback_text = std::string("Added: ") + std::string(title_sv);
  rs.cal.feedback_ms = now_ms;
  auto &st = calendar_window_store();
  st.loading = true;
  st.loading_started_ms = now_ms;
}

inline void toggle_timer_slot_run(MultiTimerSlot &s, uint32_t now_ms, const UiTouchRuntime &rt) {
  if (!s.running && !s.paused) {
    s.running = true;
    s.paused = false;
    s.remaining_sec = s.duration_sec;
    s.target_ms = now_ms + static_cast<uint32_t>(s.duration_sec) * 1000U;
  } else if (s.running) {
    s.running = false;
    s.paused = true;
    s.remaining_sec = (s.target_ms > now_ms)
                          ? static_cast<int>((s.target_ms - now_ms + 999U) / 1000U)
                          : 0;
  } else {
    s.running = true;
    s.paused = false;
    s.target_ms = now_ms + static_cast<uint32_t>(s.remaining_sec) * 1000U;
  }
  sync_multi_timer_state();
  rt.apply_power_policy();
  rt.schedule_disp();
}

}  // namespace

namespace touch_detail {

void record_stopwatch_lap(StopwatchRuntimeState &sw, uint32_t cur_ms) noexcept {
  sw.record_lap_elapsed(cur_ms);
}

void ensure_calendar_window_for_ymd(int32_t anchor_ymd,
                                    const PersistedDevicePrefs &prefs,
                                    bool force) {
  auto &store = calendar_window_store();
  const auto &rs = runtime_state();
  const uint8_t eff_days = (rs.nav.session_calendar_lookahead_days > 0U)
                               ? rs.nav.session_calendar_lookahead_days
                               : snap_calendar_lookahead_days(prefs.calendar_lookahead_days);
  const int lookahead = static_cast<int>(eff_days);
  int ay = 2026, am = 1, ad = 1;
  (void)split_ymd(anchor_ymd, ay, am, ad);
  const int32_t month_grid_start =
      start_of_week_ymd(make_ymd(ay, am, 1), prefs.calendar_week_start == 1U);
  const bool out_of_bounds =
      (store.window_start_ymd == 0) ||
      (store.window_start_ymd > month_grid_start) ||
      (anchor_ymd < add_days_ymd(store.window_start_ymd, 14)) ||
      (anchor_ymd > add_days_ymd(store.window_end_ymd, -21));
  if (!force && !out_of_bounds) return;

  const int32_t want_start =
      std::min(add_days_ymd(anchor_ymd, -35), add_days_ymd(month_grid_start, -7));
  const int32_t want_end = add_days_ymd(anchor_ymd, std::max(62, lookahead + 7));
  char s_iso[12];
  char e_iso[12];
  format_ymd_iso(want_start, s_iso);
  format_ymd_iso(want_end, e_iso);
  store.loading = true;
  store.loading_started_ms = hal_millis_now();
  latter_core::emit_calendar_fetch_window(s_iso, e_iso, lookahead);
}

void ensure_calendar_window_for_ymd(int32_t anchor_ymd,
                                    const latter_core::PersistedDevicePrefs &prefs,
                                    bool force);

bool step_calendar_period(latter_core::DeviceRuntimeState &rs,
                          const latter_core::PersistedDevicePrefs &prefs,
                          int32_t today_ymd,
                          int dir,
                          bool include_overview) {
  if (dir == 0) return false;
  if (include_overview && rs.cal.subpage == CalendarSubpage::OVERVIEW) {
    static constexpr uint8_t kHorizons[4] = {7U, 14U, 30U, 60U};
    const uint8_t cur_d = (rs.nav.session_calendar_lookahead_days > 0U)
                              ? rs.nav.session_calendar_lookahead_days
                              : snap_calendar_lookahead_days(prefs.calendar_lookahead_days);
    int idx = 2;
    for (int i = 0; i < 4; ++i) {
      if (kHorizons[i] == cur_d) { idx = i; break; }
    }
    const uint8_t next_d = kHorizons[std::clamp(idx + dir, 0, 3)];
    if (next_d != cur_d) {
      rs.nav.session_calendar_lookahead_days = next_d;
      rs.cal.overview_page = 0;
      ensure_calendar_window_for_ymd(today_ymd, prefs);
    }
    return true;
  }
  if (rs.cal.subpage == CalendarSubpage::DAY) {
    rs.cal.selected_ymd = add_days_ymd(rs.cal.selected_ymd, dir);
    rs.cal.day_page = 0;
    ensure_calendar_window_for_ymd(rs.cal.selected_ymd, prefs);
    return true;
  }
  if (rs.cal.subpage == CalendarSubpage::WEEK) {
    rs.cal.selected_ymd = add_days_ymd(rs.cal.selected_ymd, dir * 7);
    rs.cal.week_page = 0;
    ensure_calendar_window_for_ymd(rs.cal.selected_ymd, prefs);
    return true;
  }
  if (rs.cal.subpage == CalendarSubpage::MONTH) {
    rs.cal.selected_ymd = add_months_ymd(rs.cal.selected_ymd, dir);
    ensure_calendar_window_for_ymd(rs.cal.selected_ymd, prefs);
    return true;
  }
  return false;
}

}  // namespace touch_detail

bool TouchGestureEngine::handle_down_time_cal_(TouchGestureEngine &eng, int /*tx*/, int /*ty*/,
                                             uint32_t now_ms, const HitRegion * /*hit*/,
                                             uint16_t wid, uint32_t tkey) {
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  auto &rt = eng.rt_;
  auto &gest = touch_gesture();

  if (rs.nav.gui_page == PageId::TIME) {
    const int sub = std::clamp(rs.nav.time_subpage, 0, 3);

    if (sub == TimeSubpage::TIMERS && timer_view_slot() > 0) {
      int &view_idx = timer_view_slot();
      if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        view_idx = 0;
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
      const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
      const int s_idx = std::clamp(view_idx - 1, 0, t_cnt - 1);
      auto &s = timer_slots()[s_idx];
      if (wid == WidgetId::TIMER_PRIMARY_BTN && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        toggle_timer_slot_run(s, now_ms, rt);
        return true;
      }
      if (wid == WidgetId::TIMER_DELETE_BTN && !s.running && !s.paused && t_cnt > 1 &&
          touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        if (delete_timer_slot(rs.timers, s_idx)) {
          const int next_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
          const int total_items = next_cnt + ((next_cnt < kMaxTimers) ? 1 : 0);
          const int per_pg = control_tile_grid_per_page();
          const int max_pg = std::max(0, (total_items - 1) / per_pg);
          rs.nav.timer_page = std::clamp(rs.nav.timer_page, 0, max_pg);
          sync_multi_timer_state();
          latter_core::check_and_emit_timer_alarm_state(now_ms);
          rt.apply_power_policy();
          mark_dirty_full();
          rt.schedule_disp();
        }
        return true;
      }
      if (wid >= WidgetId::STEPPER_BASE && wid < WidgetId::STEPPER_BASE + 4) {
        gest.active = false;
        if (!s.running && !s.paused && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
          static constexpr int kStepSecs[4] = {-300, -60, 60, 300};
          const int col = static_cast<int>(wid - WidgetId::STEPPER_BASE);
          s.duration_sec = std::clamp(s.duration_sec + kStepSecs[col], 60, 3600);
          s.remaining_sec = s.duration_sec;
          sync_multi_timer_state();
          rt.apply_power_policy();
          rt.schedule_disp();
        }
        return true;
      }
      if (wid == WidgetId::TIMER_PLUS_1M_BTN && (s.running || s.paused) &&
          touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
        gest.active = false;
        if (s.running) {
          const int cur_rem = (s.target_ms > now_ms)
                                  ? static_cast<int>((s.target_ms - now_ms + 999U) / 1000U)
                                  : 0;
          const int next_rem = std::min(36000, cur_rem + 60);
          s.remaining_sec = next_rem;
          s.target_ms = now_ms + static_cast<uint32_t>(next_rem) * 1000U;
        } else {
          s.remaining_sec = std::min(36000, s.remaining_sec + 60);
        }
        s.duration_sec = std::max(s.duration_sec, s.remaining_sec);
        sync_multi_timer_state();
        rt.apply_power_policy();
        rt.schedule_disp();
        return true;
      }
      if (wid == WidgetId::TIMER_RESET_BTN && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        if (s.running || s.paused) {
          s.running = false;
          s.paused = false;
          s.remaining_sec = s.duration_sec;
        } else {
          s.name.clear();
          s.id.clear();
          s.duration_sec = (s_idx + 1) * 300;
          s.remaining_sec = s.duration_sec;
        }
        sync_multi_timer_state();
        rt.apply_power_policy();
        rt.schedule_disp();
      }
      return true;
    }

    if (sub == TimeSubpage::ALARMS && rs.alarms.edit_idx > 0) {
      if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        rs.alarms.edit_idx = 0;
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
      if ((wid == WidgetId::ALARM_HH_BTN || wid == WidgetId::ALARM_MM_BTN) &&
          touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
        gest.active = false;
        rs.nav.alarm_edit_field = (wid == WidgetId::ALARM_HH_BTN) ? 0 : 1;
        rt.schedule_disp();
        return true;
      }
      const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
      if (a_cnt <= 0) {
        rs.alarms.edit_idx = 0;
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
      const int a_idx = std::clamp(rs.alarms.edit_idx - 1, 0, a_cnt - 1);
      auto &ap = prefs.alarms[a_idx];
      if (wid >= WidgetId::STEPPER_BASE && wid < WidgetId::STEPPER_BASE + 4) {
        gest.active = false;
        if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
          const int col = static_cast<int>(wid - WidgetId::STEPPER_BASE);
          if (rs.nav.alarm_edit_field == 0) {
            static constexpr int kHSteps[4] = {-6, -1, 1, 6};
            ap.hour = static_cast<uint8_t>((static_cast<int>(ap.hour) + 24 + kHSteps[col]) % 24);
          } else {
            static constexpr int kMSteps[4] = {-5, -1, 1, 5};
            ap.minute = static_cast<uint8_t>((static_cast<int>(ap.minute) + 60 + kMSteps[col]) % 60);
          }
          latter_core::sync_local_pref_key_edit(latter_core::PrefKey::ALARMS_SUMMARY);
          rt.schedule_disp();
        }
        return true;
      }
      if (wid == WidgetId::ALARM_RECUR_BTN && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        ap.recurrence = static_cast<uint8_t>((ap.recurrence + 1) % 4);
        latter_core::sync_local_pref_key_edit(latter_core::PrefKey::ALARMS_SUMMARY);
        rt.schedule_disp();
        return true;
      }
      if (wid == WidgetId::ALARM_DELETE_BTN && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        for (int i = a_idx; i + 1 < a_cnt; ++i) {
          prefs.alarms[i] = prefs.alarms[i + 1];
        }
        prefs.alarms[a_cnt - 1] = PersistedAlarmPref{8, 0, false, 0};
        prefs.alarm_count = static_cast<uint8_t>(a_cnt - 1);
        const int deleted_1based = a_idx + 1;
        if (rs.alarms.ringing_idx == deleted_1based) rs.alarms.ringing_idx = 0;
        else if (rs.alarms.ringing_idx > deleted_1based) --rs.alarms.ringing_idx;
        if (snoozed_alarm_slot() == deleted_1based) {
          rs.alarms.snooze_until = 0;
          snoozed_alarm_slot() = 0;
        } else if (snoozed_alarm_slot() > deleted_1based) {
          --snoozed_alarm_slot();
        }
        rs.alarms.edit_idx = 0;
        const int total_items = static_cast<int>(prefs.alarm_count) + ((prefs.alarm_count < kMaxAlarms) ? 1 : 0);
        const int per_pg = control_tile_grid_per_page();
        const int max_pg = std::max(0, (total_items - 1) / per_pg);
        rs.nav.alarm_page = std::clamp(rs.nav.alarm_page, 0, max_pg);
        latter_core::sync_local_pref_key_edit(latter_core::PrefKey::ALARMS_SUMMARY);
        mark_dirty_full();
        rt.schedule_disp();
      }
      return true;
    }

    if (sub == TimeSubpage::STOPWATCH) {
      if (wid == WidgetId::SW_PRIMARY_BTN && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        if (!rs.stopwatch.running) {
          rs.stopwatch.running = true;
          rs.stopwatch.started_in_analog = false;
          rs.stopwatch.start_time_ms = now_ms - rs.stopwatch.elapsed_ms;
        } else {
          rs.stopwatch.running = false;
          rs.stopwatch.elapsed_ms = now_ms - rs.stopwatch.start_time_ms;
        }
        latter_core::check_and_emit_timer_alarm_state(now_ms);
        rt.schedule_disp();
        return true;
      }
      if (wid == WidgetId::SW_LAP_BTN && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
        gest.active = false;
        if (rs.stopwatch.running) {
          record_stopwatch_lap(rs.stopwatch, now_ms - rs.stopwatch.start_time_ms);
          rt.schedule_disp();
        }
        return true;
      }
      if (wid == WidgetId::SW_RESET_BTN && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        rs.stopwatch.reset();
        latter_core::check_and_emit_timer_alarm_state(now_ms);
        rt.schedule_disp();
      }
    }
    return true;
  }

  if (rs.nav.gui_page != PageId::CALENDAR) return false;

  const bool touch_time_ok = rt.time_valid && rt.time_year >= 2020;
  const int32_t today_ymd = TouchGestureEngine::resolve_touch_today_ymd_(rt);
  sync_calendar_today_anchor(rs.cal, today_ymd, touch_time_ok);

  if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    gest.active = false;
    if (rs.cal.delete_confirm_open) {
      rs.cal.delete_confirm_open = false;
    } else if (rs.cal.drilldown == CalDrilldown::DETAIL) {
      rs.cal.drilldown = CalDrilldown::NONE;
    } else if ((rs.cal.drilldown >= CalDrilldown::PICK_TITLE &&
                rs.cal.drilldown <= CalDrilldown::PICK_REPEAT) ||
               rs.cal.drilldown == CalDrilldown::ADD_STEP2) {
      rs.cal.drilldown = CalDrilldown::ADD_STEP1;
    } else if (rs.cal.drilldown == CalDrilldown::ADD_STEP1) {
      stop_calendar_dictation_if_active(rs, rt, now_ms);
      rs.cal.drilldown = CalDrilldown::NONE;
    }
    mark_dirty_full();
    rt.schedule_disp();
    return true;
  }

  if (rs.cal.drilldown == CalDrilldown::NONE &&
      (wid == WidgetId::CAL_NAV_PREV || wid == WidgetId::CAL_NAV_NEXT) &&
      touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
    gest.active = false;
    const int dir = (wid == WidgetId::CAL_NAV_NEXT) ? 1 : -1;
    (void)step_calendar_period(rs, prefs, today_ymd, dir, /*include_overview=*/true);
    mark_dirty_full();
    rt.schedule_disp();
    return true;
  }

  if (rs.cal.drilldown == CalDrilldown::ADD_STEP2) {
    if ((wid == WidgetId::CAL_ADD_DATE_PREV || wid == WidgetId::CAL_ADD_DATE_NEXT) &&
        touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
      gest.active = false;
      rs.cal.draft_ymd = add_days_ymd(rs.cal.draft_ymd, (wid == WidgetId::CAL_ADD_DATE_NEXT) ? 1 : -1);
      rt.schedule_disp();
      return true;
    }
    if (!rs.cal.draft_all_day &&
        wid >= WidgetId::STEPPER_BASE && wid < WidgetId::STEPPER_BASE + 4 &&
        touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
      gest.active = false;
      static constexpr int kDeltas[4] = {-60, -15, 15, 60};
      const int delta = kDeltas[static_cast<int>(wid - WidgetId::STEPPER_BASE)];
      if (rs.cal.draft_time_field == 0U) {
        const int dur = std::max(15, static_cast<int>(rs.cal.draft_end_min) - static_cast<int>(rs.cal.draft_start_min));
        const int next_s = std::clamp(static_cast<int>(rs.cal.draft_start_min) + delta, 0, 1425);
        rs.cal.draft_start_min = static_cast<int16_t>(next_s);
        rs.cal.draft_end_min = static_cast<int16_t>(std::clamp(next_s + dur, next_s + 15, 1440));
      } else {
        const int min_e = static_cast<int>(rs.cal.draft_start_min) + 15;
        rs.cal.draft_end_min = static_cast<int16_t>(
            std::clamp(static_cast<int>(rs.cal.draft_end_min) + delta, min_e, 1440));
      }
      rt.schedule_disp();
    }
  }
  return true;
}

bool TouchGestureEngine::handle_tap_time_cal_(
    int /*tx*/, int /*ty*/, uint32_t now_rel, const HitRegion *hit, uint16_t wid) {
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  const uint32_t tkey = make_tap_target_key(rs.nav.gui_page, wid, (hit != nullptr) ? hit->param : 0);

  if (rs.nav.gui_page == PageId::TIME) {
    const int sub = std::clamp(rs.nav.time_subpage, 0, 3);
    if (handle_mode_bar_tap(wid, hit, now_rel, PageId::TIME, 4, sub, nullptr, rt_,
                            [&](int target_sub) {
                              rs.nav.time_subpage = target_sub;
                              mark_dirty_full();
                              rt_.schedule_disp();
                            })) {
      return true;
    }
    if (sub == TimeSubpage::CLOCK) {
      if ((wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_RIGHT) &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        WorldClockEntry wc_entries[kMaxWorldClocks + 1]{};
        const int tot_wc = collect_active_world_clocks(prefs, area_ctx_state(), wc_entries);
        const int per_pg = time_world_clock_per_page();
        const int max_pg = std::max(0, (tot_wc - 1) / per_pg);
        rs.nav.world_clock_page = std::clamp(
            rs.nav.world_clock_page + ((wid == WidgetId::CHEVRON_LEFT) ? -1 : 1), 0, max_pg);
        mark_dirty_full();
        rt_.schedule_disp();
      }
    } else if (sub == TimeSubpage::TIMERS && timer_view_slot() == 0) {
      const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
      if ((wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_RIGHT) &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        const int total_items = t_cnt + ((t_cnt < kMaxTimers) ? 1 : 0);
        const int per_pg = control_tile_grid_per_page();
        const int max_pg = std::max(0, (total_items - 1) / per_pg);
        rs.nav.timer_page = std::clamp(
            rs.nav.timer_page + ((wid == WidgetId::CHEVRON_LEFT) ? -1 : 1), 0, max_pg);
        mark_dirty_full();
        rt_.schedule_disp();
      } else if (wid == WidgetId::TIMER_ADD_BTN &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int new_idx = add_timer_slot(rs.timers, 300);
        if (new_idx >= 0) {
          rs.nav.timer_page = new_idx / control_tile_grid_per_page();
          timer_view_slot() = new_idx + 1;
          sync_multi_timer_state();
          mark_dirty_full();
          rt_.schedule_disp();
        }
      } else if (wid >= WidgetId::TIMER_TAB_BASE && wid < WidgetId::TIMER_TAB_BASE + 9 &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        timer_view_slot() = std::clamp(static_cast<int>(hit->param), 0, t_cnt - 1) + 1;
        mark_dirty_full();
        rt_.schedule_disp();
      } else if (wid >= WidgetId::TIMER_PRESET_BASE && wid < WidgetId::TIMER_PRESET_BASE + 9 &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int idx = std::clamp(static_cast<int>(hit->param), 0, t_cnt - 1);
        toggle_timer_slot_run(timer_slots()[idx], now_rel, rt_);
      }
    } else if (sub == TimeSubpage::ALARMS && rs.alarms.edit_idx == 0) {
      const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
      if (wid == WidgetId::ALARM_SNOOZE_CANCEL &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rs.alarms.snooze_until = 0;
        snoozed_alarm_slot() = 0;
        rt_.schedule_disp();
      } else if ((wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_RIGHT) &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        const int total_items = a_cnt + ((a_cnt < kMaxAlarms) ? 1 : 0);
        const int per_pg = control_tile_grid_per_page();
        const int max_pg = std::max(0, (total_items - 1) / per_pg);
        rs.nav.alarm_page = std::clamp(
            rs.nav.alarm_page + ((wid == WidgetId::CHEVRON_LEFT) ? -1 : 1), 0, max_pg);
        mark_dirty_full();
        rt_.schedule_disp();
      } else if (wid == WidgetId::ALARM_ADD_BTN && a_cnt < kMaxAlarms &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        prefs.alarms[a_cnt] = PersistedAlarmPref{8, 0, true, 0};
        prefs.alarm_count = static_cast<uint8_t>(a_cnt + 1);
        rs.nav.alarm_page = a_cnt / control_tile_grid_per_page();
        rs.alarms.edit_idx = a_cnt + 1;
        rs.nav.alarm_edit_field = 1;
        latter_core::sync_local_pref_key_edit(latter_core::PrefKey::ALARMS_SUMMARY);
        mark_dirty_full();
        rt_.schedule_disp();
      } else if (a_cnt > 0 && wid >= WidgetId::ALARM_TOGGLE_BASE && wid < WidgetId::ALARM_TOGGLE_BASE + 9 &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int a_idx = std::clamp(static_cast<int>(hit->param), 0, a_cnt - 1);
        prefs.alarms[a_idx].enabled = !prefs.alarms[a_idx].enabled;
        if (!prefs.alarms[a_idx].enabled &&
            (rs.alarms.ringing_idx == a_idx + 1 || snoozed_alarm_slot() == a_idx + 1)) {
          rs.alarms.snooze_until = 0;
          snoozed_alarm_slot() = 0;
        }
        latter_core::sync_local_pref_key_edit(latter_core::PrefKey::ALARMS_SUMMARY);
        rt_.schedule_disp();
      } else if (a_cnt > 0 && wid >= WidgetId::ALARM_CARD_BASE && wid < WidgetId::ALARM_CARD_BASE + 9 &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int a_idx = std::clamp(static_cast<int>(hit->param), 0, a_cnt - 1);
        rs.alarms.edit_idx = a_idx + 1;
        rs.nav.alarm_edit_field = 1;
        mark_dirty_full();
        rt_.schedule_disp();
      }
    }
    return true;
  }

  if (rs.nav.gui_page != PageId::CALENDAR) return false;

  const int32_t today_ymd = TouchGestureEngine::resolve_touch_today_ymd_(rt_);
  const auto &store = calendar_window_store();

  if (rs.cal.delete_confirm_open) {
    if ((wid == WidgetId::CONFIRM_CANCEL || wid == WidgetId::NONE) &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.cal.delete_confirm_open = false;
      mark_dirty_full();
      rt_.schedule_disp();
    } else if (wid == WidgetId::CONFIRM_ACCEPT &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      if (rs.cal.selected_event_idx >= 0 && rs.cal.selected_event_idx < store.count) {
        const auto &ev = store.events[rs.cal.selected_event_idx];
        CalendarSourceMeta *sources = touch_cal_sources_scratch();
        const int src_cnt = parse_calendar_sources_meta(calendar_state().calendars_meta, sources);
        const std::string_view ent_sv =
            (static_cast<int>(ev.cal_idx) < src_cnt) ? std::string_view(sources[ev.cal_idx].entity_id)
                                                     : std::string_view{};
        if (!ent_sv.empty() && ev.uid[0] != '\0') {
          latter_core::emit_calendar_delete_event(ent_sv, ev.uid, ev.recurrence_id);
          rs.cal.feedback_text = "Event deleted";
          rs.cal.feedback_ms = now_rel;
          auto &mut_store = calendar_window_store();
          mut_store.loading = true;
          mut_store.loading_started_ms = now_rel;
        }
      }
      rs.cal.delete_confirm_open = false;
      rs.cal.drilldown = CalDrilldown::NONE;
      mark_dirty_full();
      rt_.schedule_disp();
    }
  } else if (rs.cal.drilldown == CalDrilldown::DETAIL) {
    if (wid == WidgetId::CAL_DELETE_BTN &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.cal.delete_confirm_open = true;
      mark_dirty_full();
      rt_.schedule_disp();
    }
  } else if (rs.cal.drilldown == CalDrilldown::ADD_STEP1) {
    if ((wid == WidgetId::CAL_ADD_TITLE_MIC || wid == WidgetId::CAL_ADD_LOC_MIC) &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      const uint8_t target_f = (wid == WidgetId::CAL_ADD_TITLE_MIC) ? 1U : 2U;
      if (cal_dictation_active(rs)) {
        stop_calendar_dictation_if_active(rs, rt_, now_rel, "Cancelled");
      } else {
        start_calendar_dictation(target_f, now_rel, rs);
        rt_.cmd(UiHostCmd::START_CALENDAR_DICTATION);
      }
      rt_.schedule_disp();
    } else if ((wid == WidgetId::CAL_ADD_TITLE_BTN || wid == WidgetId::CAL_ADD_LOC_BTN ||
                wid == WidgetId::CAL_ADD_CAL_BTN || wid == WidgetId::CAL_ADD_REPEAT_BTN ||
                wid == WidgetId::CAL_ADD_NEXT_BTN) &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      stop_calendar_dictation_if_active(rs, rt_, now_rel);
      rs.cal.picker_page = 0;
      if (wid == WidgetId::CAL_ADD_TITLE_BTN) rs.cal.drilldown = CalDrilldown::PICK_TITLE;
      else if (wid == WidgetId::CAL_ADD_LOC_BTN) rs.cal.drilldown = CalDrilldown::PICK_LOCATION;
      else if (wid == WidgetId::CAL_ADD_CAL_BTN) rs.cal.drilldown = CalDrilldown::PICK_CALENDAR;
      else if (wid == WidgetId::CAL_ADD_REPEAT_BTN) rs.cal.drilldown = CalDrilldown::PICK_REPEAT;
      else rs.cal.drilldown = CalDrilldown::ADD_STEP2;
      mark_dirty_full();
      rt_.schedule_disp();
    }
  } else if (rs.cal.drilldown == CalDrilldown::ADD_STEP2) {
    if (wid == WidgetId::CAL_ADD_ALLDAY_BTN &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.cal.draft_all_day = !rs.cal.draft_all_day;
      mark_dirty_full();
      rt_.schedule_disp();
    } else if ((wid == WidgetId::CAL_ADD_START_BTN || wid == WidgetId::CAL_ADD_END_BTN) &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
      rs.cal.draft_time_field = (wid == WidgetId::CAL_ADD_START_BTN) ? 0U : 1U;
      rt_.schedule_disp();
    } else if (wid == WidgetId::CAL_ADD_SAVE_BTN &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      submit_calendar_draft_event(rs, prefs, now_rel);
      mark_dirty_full();
      rt_.schedule_disp();
    }
  } else if (rs.cal.drilldown >= CalDrilldown::PICK_TITLE &&
             rs.cal.drilldown <= CalDrilldown::PICK_REPEAT) {
    if ((wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN) &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
      int total_opts = 10;
      if (rs.cal.drilldown == CalDrilldown::PICK_LOCATION) {
        std::string locs[kMaxCalendarLocations]{};
        total_opts = 1 + parse_calendar_locations_catalog(calendar_state().locations_catalog, locs);
      } else if (rs.cal.drilldown == CalDrilldown::PICK_CALENDAR) {
        total_opts = std::max(1, collect_writable_calendar_sources(calendar_state().calendars_meta, nullptr, nullptr));
      } else if (rs.cal.drilldown == CalDrilldown::PICK_REPEAT) {
        total_opts = 7;
      }
      const int max_pg = std::max(0, (total_opts - 1) / 5);
      rs.cal.picker_page = std::clamp(rs.cal.picker_page + ((wid == WidgetId::CHEVRON_UP) ? -1 : 1), 0, max_pg);
      rt_.schedule_disp();
    } else if (wid >= WidgetId::CAL_PICKER_SLOT_BASE && wid < WidgetId::CAL_PICKER_SLOT_BASE + 5 &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      const int opt_idx = std::max(0, static_cast<int>(hit->param));
      if (rs.cal.drilldown == CalDrilldown::PICK_TITLE && opt_idx < 10) {
        rs.cal.draft_title = kCalTitlePresets[opt_idx];
      } else if (rs.cal.drilldown == CalDrilldown::PICK_LOCATION) {
        if (opt_idx == 0) {
          rs.cal.draft_location.clear();
        } else {
          std::string locs[kMaxCalendarLocations]{};
          const int n_locs = parse_calendar_locations_catalog(calendar_state().locations_catalog, locs);
          if (opt_idx - 1 < n_locs) {
            rs.cal.draft_location = std::move(locs[opt_idx - 1]);
          }
        }
      } else if (rs.cal.drilldown == CalDrilldown::PICK_CALENDAR) {
        rs.cal.draft_cal_idx = static_cast<uint8_t>(opt_idx);
      } else if (rs.cal.drilldown == CalDrilldown::PICK_REPEAT && opt_idx < 7) {
        rs.cal.draft_rrule_idx = static_cast<uint8_t>(opt_idx);
      }
      rs.cal.drilldown = CalDrilldown::ADD_STEP1;
      mark_dirty_full();
      rt_.schedule_disp();
    }
  } else if (wid >= WidgetId::MODE_BAR_SLOT_BASE &&
             wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots &&
             hit != nullptr &&
             static_cast<int>(hit->param) == std::clamp(rs.cal.subpage, 0, 3) &&
             rs.cal.subpage != CalendarSubpage::OVERVIEW &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    // Re-tapping active Day/Week/Month tab jumps back to Today (D-108 Q5).
    rs.cal.selected_ymd = today_ymd;
    rs.cal.day_page = 0;
    rs.cal.week_page = 0;
    ensure_calendar_window_for_ymd(today_ymd, prefs);
    mark_dirty_full();
    rt_.schedule_disp();
    return true;
  } else if (handle_mode_bar_tap(wid, hit, now_rel, PageId::CALENDAR, 4,
                                 std::clamp(rs.cal.subpage, 0, 3), nullptr, rt_,
                                 [&](int target_sub) {
                                   rs.cal.subpage = target_sub;
                                   mark_dirty_full();
                                   rt_.schedule_disp();
                                 })) {
    return true;
  } else if (wid == WidgetId::CAL_ADD_BTN &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    if (collect_writable_calendar_sources(calendar_state().calendars_meta, nullptr, nullptr) > 0) {
      open_calendar_composer(rs, rt_, today_ymd, now_rel);
      mark_dirty_full();
      rt_.schedule_disp();
    }
  } else if (wid == WidgetId::CAL_TODAY_BTN &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    rs.cal.selected_ymd = today_ymd;
    rs.cal.day_page = 0;
    rs.cal.week_page = 0;
    ensure_calendar_window_for_ymd(today_ymd, prefs);
    mark_dirty_full();
    rt_.schedule_disp();
  } else if ((wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN) &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
    const auto &ly = layout();
    const int step_d = (wid == WidgetId::CHEVRON_UP) ? -1 : 1;
    const int per_pg = ly.cal_events_per_page(
        !ly.cal_wide_layout() && rs.cal.subpage == CalendarSubpage::WEEK);
    const int now_min = (rt_.time_valid && rt_.time_hour >= 0) ? (rt_.time_hour * 60 + rt_.time_minute) : -1;
    int idxs[kMaxCalendarWindowEvents]{};
    if (rs.cal.subpage == CalendarSubpage::OVERVIEW) {
      const uint8_t eff_days = (rs.nav.session_calendar_lookahead_days > 0U)
                                   ? rs.nav.session_calendar_lookahead_days
                                   : snap_calendar_lookahead_days(prefs.calendar_lookahead_days);
      const int cnt = collect_calendar_overview_events(
          today_ymd, now_min, eff_days, idxs, kMaxCalendarWindowEvents, store);
      const int max_ev_pg = std::max(0, (std::max(1, cnt) - 1) / per_pg);
      rs.cal.overview_page = std::clamp(rs.cal.overview_page + step_d, 0, max_ev_pg);
      rt_.schedule_disp();
    } else if (rs.cal.subpage == CalendarSubpage::DAY) {
      const int cnt = collect_calendar_day_events(
          rs.cal.selected_ymd, idxs, kMaxCalendarWindowEvents, store);
      const int max_ev_pg = std::max(0, (std::max(1, cnt) - 1) / per_pg);
      rs.cal.day_page = std::clamp(rs.cal.day_page + step_d, 0, max_ev_pg);
      rt_.schedule_disp();
    } else if (!ly.cal_wide_layout() && rs.cal.subpage == CalendarSubpage::WEEK) {
      const int32_t ws = start_of_week_ymd(rs.cal.selected_ymd, prefs.calendar_week_start == 1U);
      const int32_t we = add_days_ymd(ws, 6);
      int wcnt = 0;
      for (int i = 0; i < store.count && wcnt < kMaxCalendarWindowEvents; ++i) {
        if (store.events[i].end_ymd >= ws && store.events[i].start_ymd <= we) wcnt++;
      }
      const int max_ev_pg = std::max(0, (std::max(1, wcnt) - 1) / per_pg);
      rs.cal.week_page = std::clamp(rs.cal.week_page + step_d, 0, max_ev_pg);
      rt_.schedule_disp();
    }
  } else if (wid >= WidgetId::CAL_EVENT_BASE && wid < WidgetId::CAL_EVENT_BASE + 5 &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    const int ev_idx = static_cast<int>(hit->param);
    if (ev_idx >= 0 && ev_idx < store.count) {
      rs.cal.selected_event_idx = ev_idx;
      rs.cal.drilldown = CalDrilldown::DETAIL;
      rs.cal.delete_confirm_open = false;
      mark_dirty_full();
      rt_.schedule_disp();
    }
  } else if (wid >= WidgetId::CAL_WEEK_DAY_BASE && wid < WidgetId::CAL_WEEK_DAY_BASE + 7 &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    const int32_t week_start = start_of_week_ymd(rs.cal.selected_ymd, prefs.calendar_week_start == 1U);
    rs.cal.selected_ymd = add_days_ymd(week_start, std::clamp(static_cast<int>(hit->param), 0, 6));
    rs.cal.subpage = CalendarSubpage::DAY;
    rs.cal.day_page = 0;
    ensure_calendar_window_for_ymd(rs.cal.selected_ymd, prefs);
    mark_dirty_full();
    rt_.schedule_disp();
  } else if (wid >= WidgetId::CAL_MONTH_CELL_BASE && wid < WidgetId::CAL_MONTH_CELL_BASE + 42 &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    int sy = 2026, sm = 1, sd = 1;
    (void)split_ymd(rs.cal.selected_ymd, sy, sm, sd);
    const int32_t grid_start = start_of_week_ymd(make_ymd(sy, sm, 1), prefs.calendar_week_start == 1U);
    rs.cal.selected_ymd = add_days_ymd(grid_start, std::clamp(static_cast<int>(hit->param), 0, 41));
    rs.cal.subpage = CalendarSubpage::DAY;
    rs.cal.day_page = 0;
    ensure_calendar_window_for_ymd(rs.cal.selected_ymd, prefs);
    mark_dirty_full();
    rt_.schedule_disp();
  } else if (wid >= WidgetId::CAL_MONTH_WEEK_BASE && wid < WidgetId::CAL_MONTH_WEEK_BASE + 6 &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    int sy = 2026, sm = 1, sd = 1;
    (void)split_ymd(rs.cal.selected_ymd, sy, sm, sd);
    const int32_t grid_start = start_of_week_ymd(make_ymd(sy, sm, 1), prefs.calendar_week_start == 1U);
    const int row = std::clamp(static_cast<int>(hit->param), 0, 5);
    int32_t target_ymd = add_days_ymd(grid_start, row * 7);
    for (int d = 0; d < 7; ++d) {
      const int32_t cand = add_days_ymd(target_ymd, d);
      int cy = 0, cm = 0, cd = 0;
      if (split_ymd(cand, cy, cm, cd) && cy == sy && cm == sm) {
        target_ymd = cand;
        break;
      }
    }
    rs.cal.selected_ymd = target_ymd;
    rs.cal.subpage = CalendarSubpage::WEEK;
    rs.cal.week_page = 0;
    ensure_calendar_window_for_ymd(rs.cal.selected_ymd, prefs);
    mark_dirty_full();
    rt_.schedule_disp();
  }

  return true;
}

}  // namespace latter_ui
