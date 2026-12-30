// ==============================================================================
// Latter Compiled On-Device Home, Clock, Pinned, Area & Home Hub Touch Dispatch
// (components/latter_ui/touch_dispatch_home_area.cpp)
// ==============================================================================

#include "touch_dispatch_internal.h"
#include "ui_control_grid.h"
#include "ui_pages.h"
#include "ui_touch_recognizer.h"
#include "audio_router.h"
#include "latter_actions.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace latter_ui {
using namespace latter_core;
using namespace touch_detail;

namespace {

inline void do_send_intercom_broadcast() {
  latter_core::emit_intercom_broadcast(runtime_state().intercom.broadcast_message);
}

}  // namespace

namespace touch_detail {

void do_select_active_area_latter() {
  latter_core::emit_set_active_area(runtime_state().area.active_area_id);
}

}  // namespace touch_detail

void TouchGestureEngine::handle_home_activity_action_(const HomeActivityItem *items, int count, int item_idx,
                                        bool quick_btn_tap, uint32_t now_ms,
                                        DeviceRuntimeState &rs, PersistedDevicePrefs &prefs,
                                        const UiTouchRuntime &rt) {
  if (item_idx < 0 || item_idx >= count) return;
  const HomeActivityItem &act = items[item_idx];
  const int kind = act.kind;
  const int s_idx = act.slot_idx;

  if (quick_btn_tap) {
    const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
    if (kind == 1 && s_idx >= 0 && s_idx < t_cnt) {
      timer_alarm_controller().toggle_slot_run(s_idx, now_ms);
      rt.apply_power_policy();
    } else if (kind == 2) {
      if (rs.stopwatch.running) {
        rs.stopwatch.running = false;
        rs.stopwatch.elapsed_ms = now_ms - rs.stopwatch.start_time_ms;
      } else {
        rs.stopwatch.running = true;
        rs.stopwatch.start_time_ms = now_ms - rs.stopwatch.elapsed_ms;
      }
      latter_core::check_and_emit_timer_alarm_state(now_ms);
    } else if (kind == 3) {
      const uint32_t intent_ts = TouchGestureEngine::now_or_hal_ms_(now_ms);
      audio_session().set_play_intent(MusicPlayIntent::HomeQuickToggle, intent_ts);
      latter_runtime().toggle_ha_music(now_ms);
    } else if (kind == 4) {
      const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
      if (s_idx == 0) {
        rs.alarms.snooze_until = 0;
        snoozed_alarm_slot() = 0;
      } else if (s_idx >= 1 && s_idx <= a_cnt) {
        prefs.alarms[s_idx - 1].enabled = false;
        if (rs.alarms.ringing_idx == s_idx || snoozed_alarm_slot() == s_idx) {
          rs.alarms.snooze_until = 0;
          snoozed_alarm_slot() = 0;
        }
        latter_core::sync_local_pref_key_edit(latter_core::PrefKey::ALARMS_SUMMARY);
      }
    } else if (kind == 6) {
      if (intercom_call_busy()) {
        latter_runtime().intercom_hangup_call(now_ms);
      }
    }
    rt.schedule_disp();
    return;
  }

  rs.nav.home_subpage = 0;
  home_dock_page() = 0;
  if (kind == 1) {
    const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
    touch_detail::leave_active_app(rs, rt, now_ms, PageId::TIME);
    rs.nav.shortcut_origin = ShortcutOrigin::NONE;
    rs.nav.gui_page = PageId::TIME;
    rs.nav.time_subpage = TimeSubpage::TIMERS;
    rs.alarms.edit_idx = 0;
    timer_view_slot() = (s_idx >= 0 && s_idx < t_cnt) ? (s_idx + 1) : 0;
    snap_mode_bar_entry(0, rs.nav.time_subpage);
  } else if (kind == 2) {
#if LATTER_ROUND_DISPLAY
    if (rs.stopwatch.started_in_analog) {
      touch_detail::leave_active_app(rs, rt, now_ms, PageId::TOOLS);
      rs.nav.shortcut_origin = ShortcutOrigin::HOME_DOCK;
      rs.nav.gui_page = PageId::TOOLS;
      rs.nav.tools_subpage = ToolsSubpage::STOPWATCH;
    } else
#endif
    {
      touch_detail::leave_active_app(rs, rt, now_ms, PageId::TIME);
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      rs.nav.gui_page = PageId::TIME;
      rs.nav.time_subpage = TimeSubpage::STOPWATCH;
      timer_view_slot() = 0;
      rs.alarms.edit_idx = 0;
      snap_mode_bar_entry(0, rs.nav.time_subpage);
    }
  } else if (kind == 3) {
    touch_detail::leave_active_app(rs, rt, now_ms, PageId::MUSIC);
    rs.nav.shortcut_origin = ShortcutOrigin::NONE;
    rs.nav.gui_page = PageId::MUSIC;
    reset_music_to_now_playing(rs, now_ms, true);
    snap_mode_bar_entry(0, 0);
    const auto &ms = media_state();
    if (rt.select_opt(PrefKey::ALBUM_ART_STYLE) != "None" &&
        (!ms.is_local || rt.album_art_w == 0) && ms.art_url != rs.music.loaded_art_url) {
      latter_runtime().fetch_remote_art_debounced();
    }
  } else if (kind == 4) {
    const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
    touch_detail::leave_active_app(rs, rt, now_ms, PageId::TIME);
    rs.nav.shortcut_origin = ShortcutOrigin::NONE;
    rs.nav.gui_page = PageId::TIME;
    rs.nav.time_subpage = TimeSubpage::ALARMS;
    timer_view_slot() = 0;
    rs.alarms.edit_idx = (s_idx >= 1 && s_idx <= a_cnt) ? s_idx : 0;
    rs.nav.alarm_edit_field = 1;
    snap_mode_bar_entry(0, rs.nav.time_subpage);
  } else if (kind == 5) {
    TouchGestureEngine::launch_dock_app_(PageId::CALENDAR, rs, rt, now_ms);
    rs.cal.subpage = CalendarSubpage::DAY;
    mode_bar_anim().snap(0, rs.cal.subpage);
    return;
  } else if (kind == 6) {
    const auto &ic = intercom_call_state();
    rs.nav.shortcut_origin = ShortcutOrigin::NONE;
    if (ic.is_doorbell() || cam_call_active() || cam_listen_active()) {
      const std::string focus_ent =
          !ic.camera_entity.empty() ? ic.camera_entity
          : (!rs.intercom.active_audio_cam_entity.empty() ? rs.intercom.active_audio_cam_entity
                                                          : rs.alert.camera_entity);
      enter_cameras_app(CamerasTab::SINGLE, focus_ent, false, rs, rt, now_ms);
    } else {
      TouchGestureEngine::enter_home_hub_tab_(HomeHubTab::INTERCOM, rs, rt, now_ms);
    }
  }
  mark_dirty_full();
  rt.schedule_disp();
}

void TouchGestureEngine::do_fetch_area_browse_() {
  const auto &rs = runtime_state();
  const int page = rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES);
  latter_core::emit_area_browse_entities(
      rs.area.active_area_id, rs.area.domain_filter, page,
      static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage));
}

void TouchGestureEngine::do_fetch_area_list_browse_() {
  const auto &rs = runtime_state();
  const int page = rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST);
  const int per_pg = std::min(static_cast<int>(DeviceRuntimeState::kListSlotsPerPage),
                              control_tile_grid_per_page());
  latter_core::emit_area_browse_list(rs.area.active_area_id, page, per_pg);
}

void TouchGestureEngine::enter_home_hub_tab_(int target_tab, DeviceRuntimeState &rs,
                        const UiTouchRuntime &rt, uint32_t now_ms) {
  const bool was_hub = (rs.nav.gui_page == PageId::HOME_HUB);
  leave_active_app(rs, rt, now_ms, PageId::HOME_HUB);
  rs.nav.gui_page = PageId::HOME_HUB;
  rs.nav.home_subpage = 0;
  rs.nav.tools_subpage = 0;
  home_hub_state().more_open = false;
  if (!was_hub || target_tab == HomeHubTab::INTERCOM) {
    home_hub_broadcast_page() = 0;
  }
  if (!was_hub) {
    sync_home_hub_for_active_area(area_ctx_state().area_id, home_hub_state());
  }

  int hh_tabs[kMaxHomeHubTabs]{};
  const int hh_cnt = collect_home_hub_tabs(hh_tabs);
  int slot = -1;
  if (target_tab >= 0) {
    for (int i = 0; i < hh_cnt; ++i) {
      if (hh_tabs[i] == target_tab) { slot = i; break; }
    }
  }
  if (slot >= 0) {
    home_hub_tab() = target_tab;
    sync_mode_bar_window(home_hub_mode_bar_page(), slot, hh_cnt, layout().dock_slot_count);
  } else if (hh_cnt > 0) {
    slot = 0;
    for (int i = 0; i < hh_cnt; ++i) {
      if (hh_tabs[i] == home_hub_tab()) { slot = i; break; }
    }
    home_hub_tab() = hh_tabs[slot];
    sync_mode_bar_window(home_hub_mode_bar_page(), slot, hh_cnt, layout().dock_slot_count);
  } else {
    home_hub_mode_bar_page() = 0;
    home_hub_tab() = (target_tab >= 0) ? target_tab : HomeHubTab::ALARM;
  }
  if (!was_hub) {
    snap_mode_bar_entry(home_hub_mode_bar_page(), std::max(0, slot));
  }
}

const HomeActivityItem *TouchGestureEngine::resolve_home_activities_(uint32_t now_ms, const DeviceRuntimeState &rs,
                                                const PersistedDevicePrefs &prefs,
                                                const UiTouchRuntime &rt, int &out_count,
                                                std::vector<HomeActivityItem> &fallback_buf) {
  out_count = 0;
  const HomeActivityItem *act_items = home_activity_rendered_items(out_count);
  if (out_count > 0) return act_items;
  fallback_buf.resize(static_cast<size_t>(kMaxHomeActivity));
  HomeActivityItem *fallback_items = fallback_buf.data();
  const auto &ms_hm = media_state();
  const bool m_play = is_music_playing_effective(
      !ms_hm.is_local, rt.local_mp_playing, ms_hm.state, now_ms);
  const std::string &m_t = (!ms_hm.is_local || rt.track_title.empty()) ? ms_hm.title : rt.track_title;
  const std::string &m_a = (!ms_hm.is_local || rt.track_artist.empty()) ? ms_hm.artist : rt.track_artist;
  out_count = collect_home_activities(
      now_ms, prefs.is_24h(),
      rs.stopwatch.running, rs.stopwatch.start_time_ms, rs.stopwatch.elapsed_ms,
      m_play, m_t, m_a, rs.alarms.snooze_until,
      fallback_items, rt.time_hour, rt.time_minute, calendar_state().summary,
      rt.time_day_of_week);
  return fallback_items;
}

bool TouchGestureEngine::handle_tap_home_area_(
    int /*tx*/, int /*ty*/, uint32_t now_rel, const HitRegion *hit, uint16_t wid) {
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  const uint32_t tkey = make_tap_target_key(rs.nav.gui_page, wid, (hit != nullptr) ? hit->param : 0);

  if (rs.nav.gui_page == PageId::CLOCK) {
    if (prefs.home_screen_enabled && touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      touch_detail::leave_active_app(rs, rt_, now_rel, PageId::HOME);
      rs.nav.gui_page = PageId::HOME;
      rs.nav.home_subpage = 0;
      mark_dirty_full();
      rt_.schedule_disp();
    }
    return true;
  }

  if (rs.nav.gui_page == PageId::HOME) {
    if (rs.nav.home_subpage == 0) {
      int act_count = 0;
      std::vector<HomeActivityItem> act_fallback;
      const HomeActivityItem *act_items =
          TouchGestureEngine::resolve_home_activities_(now_rel, rs, prefs, rt_, act_count, act_fallback);
      if (wid == WidgetId::HOME_QUICK_BTN && touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        touch_detail::leave_active_app(rs, rt_, now_rel, PageId::WEATHER);
        rs.nav.gui_page = PageId::WEATHER;
        const bool tapped_moon = (hit != nullptr) ? (hit->param != 0)
                                                  : (weather_state().sun_state == "below_horizon");
        rs.nav.sky_weather_subpage = tapped_moon ? 3 : 2;
        snap_mode_bar_entry(0, rs.nav.sky_weather_subpage);
        mark_dirty_full();
        rt_.schedule_disp();
      } else if (wid == WidgetId::HOME_DATE_HERO && prefs.home_show_date && prefs.home_date_tap_action != 2U &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        TouchGestureEngine::launch_dock_app_(PageId::CALENDAR, rs, rt_, now_rel);
        rs.cal.subpage = (prefs.home_date_tap_action == 0U) ? CalendarSubpage::DAY : CalendarSubpage::OVERVIEW;
        snap_mode_bar_entry(0, rs.cal.subpage);
        mark_dirty_full();
        rt_.schedule_disp();
      } else if (wid == WidgetId::HOME_TIME_READOUT && prefs.home_show_time && prefs.home_clock_tap_action != 2U &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        if (prefs.home_clock_tap_action == 0U) {
          TouchGestureEngine::launch_dock_app_(PageId::TIME, rs, rt_, now_rel);
        } else {
          touch_detail::leave_active_app(rs, rt_, now_rel, PageId::CLOCK);
          rs.nav.gui_page = PageId::CLOCK;
          mark_dirty_full();
          rt_.schedule_disp();
        }
      } else if (wid == WidgetId::HOME_WEATHER_HERO && prefs.home_show_weather && prefs.home_weather_tap_action != 2U &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        touch_detail::leave_active_app(rs, rt_, now_rel, PageId::WEATHER);
        rs.nav.gui_page = PageId::WEATHER;
        rs.nav.sky_weather_subpage = (prefs.home_weather_tap_action == 1U) ? 1 : 0;
        snap_mode_bar_entry(0, rs.nav.sky_weather_subpage);
        mark_dirty_full();
        rt_.schedule_disp();
      } else if (wid == WidgetId::HOME_ACT_EXPAND && act_count > 0 &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        home_activity_overlay_page() = 0;
        rs.nav.home_subpage = 2;
        mark_dirty_full();
        rt_.schedule_disp();
      } else if ((wid == WidgetId::HOME_ACT_ROW_0 || wid == WidgetId::HOME_ACT_ROW_1 ||
                  wid == WidgetId::HOME_ACT_ACTION_0 || wid == WidgetId::HOME_ACT_ACTION_1) &&
                 act_count > 0 && touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const bool quick_tap = (wid == WidgetId::HOME_ACT_ACTION_0 || wid == WidgetId::HOME_ACT_ACTION_1);
        TouchGestureEngine::handle_home_activity_action_(act_items, act_count, hit->param, quick_tap, now_rel, rs, prefs, rt_);
      }
      return true;
    }

    if (rs.nav.home_subpage == 2) {
      int act_count = 0;
      const HomeActivityItem *act_items = home_activity_rendered_items(act_count);
      const bool is_open_slot = (wid >= WidgetId::LIST_SLOT_BASE && wid < WidgetId::LIST_SLOT_BASE + kMaxListSlots);
      const bool is_quick_slot = (wid >= WidgetId::HOME_ACT_OVERLAY_ACTION_BASE &&
                                  wid < WidgetId::HOME_ACT_OVERLAY_ACTION_BASE + kMaxListSlots);
      if ((is_open_slot || is_quick_slot) && act_count > 0) {
        if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
          TouchGestureEngine::handle_home_activity_action_(
              act_items, act_count, hit->param, is_quick_slot, now_rel, rs, prefs, rt_);
        }
      } else if (wid == WidgetId::NONE &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_DISMISS, tkey)) {
        rs.nav.home_subpage = 0;
        home_activity_overlay_page() = 0;
        mark_dirty_full();
        rt_.schedule_disp();
      }
    }
    return true;
  }

  if (rs.nav.gui_page == PageId::PINNED) {
    if (!rs.nav.menu_scroll_active) {
      const int total_pages = pinned_total_pages();
      if (handle_tile_grid_chevron_tap(wid, hit, now_rel, PageId::PINNED,
                                       rs.nav.pinned_menu_page, total_pages, rs, rt_)) {
        if (rs.nav.menu_scroll_active) {
          rs.nav.pinned_return_page = -1;
        }
        return true;
      }
      if (wid >= WidgetId::PINNED_CARD_BASE && wid < WidgetId::PINNED_CARD_BASE + 16 &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const auto &sc = shortcuts_state();
        const int idx = hit->param;
        if (idx >= 0 && static_cast<size_t>(idx) < sc.pinned_items.size()) {
          const ShortcutItem item_copy = sc.pinned_items[static_cast<size_t>(idx)];
          TouchGestureEngine::activate_shortcut_item_(item_copy, ShortcutOrigin::PINNED_APP, rs, rt_, now_rel);
        }
      }
    }
    return true;
  }

  static constexpr const char *kClimModes[6] = {"heat", "cool", "heat_cool", "off", "fan_only", "dry"};
  static constexpr const char *kClimLabels[6] = {"Heat", "Cool", "Auto", "Off", "Fan", "Dry"};

  if (rs.nav.gui_page == PageId::AREA) {
    if (wid == WidgetId::AREA_PICKER_PILL &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      if (rs.nav.area_subpage == AreaSubpage::PICKER) {
        if (rs.area.active_area_id.empty()) {
          if (!persisted_prefs().home_screen_enabled && is_on_anchor_root(rs, persisted_prefs())) return true;
          rs.nav.area_subpage = AreaSubpage::OVERVIEW;
          navigate_home(now_rel);
          return true;
        }
        rs.nav.area_subpage = AreaSubpage::OVERVIEW;
      } else {
        rs.nav.area_subpage = AreaSubpage::PICKER;
        rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) = 1;
        auto *aslots = rs.area_list_slots();
        if (aslots[0].name.empty()) {
          aslots[0].name = "Loading areas...";
          aslots[0].id.clear();
        }
        TouchGestureEngine::do_fetch_area_list_browse_();
      }
      mark_dirty_full();
      rt_.schedule_disp();
      return true;
    }
    if (rs.nav.area_subpage == AreaSubpage::PICKER || rs.area.browse_mode == "areas") {
      int &a_pg = rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST);
      const int a_tot = rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_LIST);
      const int list_cap = static_cast<int>(DeviceRuntimeState::kListSlotsPerPage);
      if ((wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_RIGHT ||
           wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN) &&
          a_tot > 1 && touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        const int delta = (wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_UP) ? -1 : 1;
        const int next_pg = std::clamp(a_pg + delta, 1, a_tot);
        if (next_pg != a_pg) {
          a_pg = next_pg;
          TouchGestureEngine::do_fetch_area_list_browse_();
          mark_dirty_full();
          rt_.schedule_disp();
        }
      } else if (wid >= WidgetId::AREA_PICKER_TILE_BASE && wid < WidgetId::AREA_PICKER_TILE_BASE + list_cap &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int s_idx = std::clamp(static_cast<int>(hit->param), 0, list_cap - 1);
        const auto &asl = rs.area_list_slots()[s_idx];
        if (!asl.id.empty()) {
          rs.area.active_area_id = asl.id;
          rs.area.active_area_name = strip_trailing_paren_state(asl.name);
          rs.nav.area_subpage = AreaSubpage::OVERVIEW;
          rs.area.browse_mode = "entities";
          rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
          sync_home_hub_for_active_area(asl.id, home_hub_state());
          do_select_active_area_latter();
          TouchGestureEngine::do_fetch_area_browse_();
          mark_dirty_full();
          rt_.schedule_disp();
        }
      }
      return true;
    }

    if (rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL && light_insp_domain() == "climate") {
      auto &hub = home_hub_state();
      ThermostatZoneItem *ci = find_climate_item_by_id(light_insp_entity_id(), hub);
      const uint16_t c_caps = (ci != nullptr && ci->caps != 0U) ? ci->caps : kClimateCapDefault;
      const bool is_c = (c_caps & kClimateCapCelsius) != 0U;
      const int sl_i = light_insp_slot();
      if ((wid == WidgetId::CLIMATE_MINUS_BTN || wid == WidgetId::CLIMATE_PLUS_BTN) &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        const int cur_t = (ci != nullptr && ci->target_temp > 0)
                              ? ci->target_temp
                              : ((light_insp_bri_pct() > 0) ? light_insp_bri_pct() : (is_c ? 21 : 70));
        const int next_t = step_thermostat_setpoint(
            cur_t, (wid == WidgetId::CLIMATE_PLUS_BTN) ? 1 : -1, c_caps);
        if (ci != nullptr) {
          ci->target_temp = next_t;
          for (auto &th : hub.thermostats) {
            if (th.entity_id == ci->entity_id) th.target_temp = next_t;
          }
        }
        light_insp_bri_pct() = next_t;
        if (sl_i >= 0 && sl_i < static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage)) {
          rs.area_entity_slots()[sl_i].level = next_t;
        }
        hub.note_local_edit(light_insp_entity_id(), now_rel);
        rs.area.target_entity_id = light_insp_entity_id();
        rs.area.target_action = "set_temperature";
        rs.area.target_level = next_t;
        char fb[36];
        std::snprintf(fb, sizeof(fb), "Setpoint -> %d\xC2\xB0%c", next_t, is_c ? 'C' : 'F');
        rs.area.action_feedback = fb;
        rs.area.feedback_timer = now_rel;
        TouchGestureEngine::do_execute_area_action_();
        rt_.schedule_disp();
      } else if (wid >= WidgetId::CLIMATE_MODE_BASE && wid < WidgetId::CLIMATE_MODE_BASE + 6 &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int m_i = static_cast<int>(wid - WidgetId::CLIMATE_MODE_BASE);
        const bool next_on = (m_i != 3);
        if (ci != nullptr) {
          ci->mode = kClimModes[m_i];
          for (auto &th : hub.thermostats) {
            if (th.entity_id == ci->entity_id) th.mode = kClimModes[m_i];
          }
        }
        light_insp_active() = next_on;
        if (sl_i >= 0 && sl_i < static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage)) {
          rs.area_entity_slots()[sl_i].active = next_on;
        }
        hub.note_local_edit(light_insp_entity_id(), now_rel);
        rs.area.target_entity_id = light_insp_entity_id();
        rs.area.target_action = std::string("hvac_") + kClimModes[m_i];
        rs.area.target_level = (ci != nullptr && ci->target_temp > 0) ? ci->target_temp : light_insp_bri_pct();
        rs.area.action_feedback = std::string("HVAC: ") + kClimLabels[m_i];
        rs.area.feedback_timer = now_rel;
        mark_dirty_full();
        TouchGestureEngine::do_execute_area_action_();
        rt_.schedule_disp();
      }
      return true;
    }

    if (rs.nav.area_subpage == AreaSubpage::MORE_CATEGORIES) {
      std::string cats[8];
      const int cat_cnt = collect_area_categories(cats);
      const int max_bar_slots = std::clamp(layout().dock_slot_count, 4, kMaxDockSlots);
      const bool use_more_menu =
          (persisted_prefs().nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
      const bool has_more_overflow = use_more_menu && (cat_cnt > max_bar_slots);
      const int start_i = has_more_overflow ? (max_bar_slots - 1) : 0;
      const int over_cnt = std::max(0, cat_cnt - start_i);
      const int cols = effective_tile_grid_cols();
      const int rows = effective_tile_grid_rows();
      const int per_pg = std::max(1, cols * rows);
      const int total_pages = std::max(1, (over_cnt + per_pg - 1) / per_pg);
      if ((wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_RIGHT) &&
          total_pages > 1 && touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        const int delta = (wid == WidgetId::CHEVRON_LEFT) ? -1 : 1;
        const int next_pg = std::clamp(rs.area.more_cat_page + delta, 0, total_pages - 1);
        if (next_pg != rs.area.more_cat_page) {
          rs.area.more_cat_page = next_pg;
          mark_dirty_full();
          rt_.schedule_disp();
        }
        return true;
      }
      if (wid >= WidgetId::AREA_MORE_CAT_BASE && wid < WidgetId::AREA_MORE_CAT_BASE + 8 &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int c_idx = (hit != nullptr) ? static_cast<int>(hit->param) : -1;
        if (c_idx >= 0 && c_idx < cat_cnt) {
          rs.area.domain_filter = cats[c_idx];
          rs.nav.area_subpage = AreaSubpage::OVERVIEW;
          rs.area.more_cat_page = 0;
          rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
          TouchGestureEngine::do_fetch_area_browse_();
          mark_dirty_full();
          rt_.schedule_disp();
        }
      }
      return true;
    }

    if (rs.nav.area_subpage == AreaSubpage::OVERVIEW) {
      std::string cats[8];
      const int cat_cnt = collect_area_categories(cats);
      const int max_bar_slots = std::clamp(layout().dock_slot_count, 4, kMaxDockSlots);
      const bool use_more_menu =
          (persisted_prefs().nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
      const bool has_more_overflow = use_more_menu && (cat_cnt > max_bar_slots);
      const int bar_slots = has_more_overflow ? max_bar_slots : cat_cnt;
      const int more_slot = has_more_overflow ? (max_bar_slots - 1) : -1;
      int cur_cat_idx = 0;
      for (int i = 0; i < cat_cnt; ++i) {
        if (cats[i] == rs.area.domain_filter) { cur_cat_idx = i; break; }
      }
      const int vis_active = (has_more_overflow && cur_cat_idx >= more_slot) ? more_slot : cur_cat_idx;
      if (cat_cnt >= 1 &&
          handle_mode_bar_tap(wid, hit, now_rel, PageId::AREA, bar_slots, vis_active,
                              has_more_overflow ? nullptr : &area_cat_dock_page(), rt_,
                              [&](int bar_idx) {
                                if (has_more_overflow && bar_idx == more_slot) {
                                  rs.nav.area_subpage = AreaSubpage::MORE_CATEGORIES;
                                  rs.area.more_cat_page = 0;
                                  mark_dirty_full();
                                  rt_.schedule_disp();
                                  return;
                                }
                                if (bar_idx >= 0 && bar_idx < cat_cnt) {
                                  rs.area.domain_filter = cats[bar_idx];
                                  rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
                                  TouchGestureEngine::do_fetch_area_browse_();
                                  mark_dirty_full();
                                  rt_.schedule_disp();
                                }
                              })) {
        return true;
      }
      const int card_cap = static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage);
      if ((wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_RIGHT) &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        int &pg = rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES);
        const int tot = rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES);
        const int next_pg = std::clamp(pg + ((wid == WidgetId::CHEVRON_LEFT) ? -1 : 1), 1, std::max(1, tot));
        if (next_pg != pg) {
          pg = next_pg;
          TouchGestureEngine::do_fetch_area_browse_();
          mark_dirty_full();
          rt_.schedule_disp();
        }
      } else if (((wid >= WidgetId::AREA_CARD_TOGGLE && wid < WidgetId::AREA_CARD_TOGGLE + card_cap) ||
                  (wid >= WidgetId::AREA_CARD_TAP && wid < WidgetId::AREA_CARD_TAP + card_cap)) &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int idx = std::clamp(static_cast<int>(hit->param), 0, card_cap - 1);
        auto &sl = rs.area_entity_slots()[idx];
        if (!sl.id.empty() && sl.type != "text") {
          const bool is_card_body = (wid >= WidgetId::AREA_CARD_TAP && wid < WidgetId::AREA_CARD_TAP + card_cap);
          const bool is_switch = (sl.type == "switch" || sl.type == "input_boolean");
          const bool can_inspect_light = (sl.type == "light");
          const bool can_inspect_cover = (sl.type == "cover") && ((sl.caps != 0U) || (sl.level >= 0));
          const bool can_inspect_fan = (sl.type == "fan") && ((sl.caps != 0U) || (sl.level >= 0));
          if (is_card_body &&
              (can_inspect_light || is_switch || can_inspect_cover || can_inspect_fan || sl.type == "climate")) {
            light_insp_entity_id() = sl.id;
            light_insp_name() = strip_trailing_paren_state(sl.name);
            light_insp_domain() = sl.type;
            light_insp_slot() = idx;
            light_insp_active() = sl.active;
            rs.area.light_insp_caps = sl.caps;
            rs.area.light_insp_local_edit_ms = 0U;
            if (sl.type == "light") {
              (void)sync_light_inspector_from_slot(sl, rs.area, true);
            } else if (is_switch) {
              rs.area.light_insp_caps = 0U;
              light_insp_bri_pct() = -1;
            } else if (sl.type == "climate") {
              const ThermostatZoneItem *ci = find_climate_item_by_id_const(sl.id);
              light_insp_bri_pct() = (ci != nullptr && ci->target_temp > 0)
                                         ? ci->target_temp
                                         : ((sl.level > 0) ? sl.level : 70);
            } else if (sl.level >= 0) {
              light_insp_bri_pct() = sl.level;
            } else {
              light_insp_bri_pct() = sl.active ? 100 : 0;
            }
            rs.nav.area_subpage = AreaSubpage::LIGHT_DETAIL;
            mark_dirty_full();
            rt_.schedule_disp();
          } else if (is_card_body && sl.type == "media_player") {
            const std::string spk_id = sl.id;
            std::string spk_name = strip_trailing_paren_state(sl.name);
            if (spk_name.rfind("Speaker: ", 0) == 0 && spk_name.size() > 9U) {
              spk_name.erase(0, 9U);
            }
            if (spk_name.empty()) {
              spk_name = spk_id;
            }
            const std::string cur_spk = TouchGestureEngine::resolve_music_speaker_entity_(rs);
            TouchGestureEngine::launch_dock_app_(PageId::MUSIC, rs, rt_, now_rel);
            if (spk_id != cur_spk && spk_id.rfind("media_player.", 0) == 0) {
              rs.music.target_speaker_id = spk_id;
              rs.music.target_speaker_name = spk_name;
              latter_runtime().speaker_activate_target(/*transfer_queue=*/false, now_rel);
            }
          } else {
            rs.area.target_entity_id = sl.id;
            const bool next_act = (sl.type == "scene") ? true : !sl.active;
            std::string verb = "toggle";
            if (sl.type == "scene") verb = "turn_on";
            else if (sl.type == "cover") verb = next_act ? "open_cover" : "close_cover";
            else if (sl.type == "lock" || sl.id.rfind("lock.", 0) == 0) verb = next_act ? "unlock" : "lock";
            else if (sl.type == "media_player") verb = "toggle";
            else verb = next_act ? "turn_on" : "turn_off";
            const std::string ok_fb = strip_trailing_paren_state(sl.name);
            if (gate_or_dispatch_area_action(sl.id, verb, next_act ? 100 : 0,
                                             "PERIMETER PIN", now_rel, ok_fb)) {
              sl.active = next_act;
              if (sl.type == "light" || sl.type == "fan") {
                if (!next_act && sl.level >= 0) sl.level = 0;
                else if (next_act && sl.level == 0) sl.level = 100;
              }
            }
          }
        }
      }
    }
    return true;
  }

  if (rs.nav.gui_page != PageId::HOME_HUB) return false;

  if (home_hub_state().more_open) {
    if (wid >= WidgetId::HOME_HUB_MORE_CAT_BASE &&
        wid < WidgetId::HOME_HUB_MORE_CAT_BASE + 8 &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      const int target_tab = (hit != nullptr) ? static_cast<int>(hit->param) : -1;
      if (target_tab >= 0) {
        TouchGestureEngine::enter_home_hub_tab_(target_tab, rs, rt_, now_rel);
        mark_dirty_full();
        rt_.schedule_disp();
      }
    }
    return true;
  }

  int hh_tabs[kMaxHomeHubTabs]{};
  const int hh_tab_cnt = collect_home_hub_tabs(hh_tabs);
  if (hh_tab_cnt <= 0) return true;

  int cur_hh_slot = -1;
  for (int i = 0; i < hh_tab_cnt; ++i) {
    if (hh_tabs[i] == home_hub_tab()) { cur_hh_slot = i; break; }
  }
  const int hh_max_slots = std::clamp(layout().dock_slot_count, 4, kMaxDockSlots);
  const bool hh_use_more =
      (persisted_prefs().nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
  const bool hh_has_more = hh_use_more && (hh_tab_cnt > hh_max_slots);
  const int hh_bar_slots = hh_has_more ? hh_max_slots : hh_tab_cnt;
  const int hh_more_slot = hh_has_more ? (hh_max_slots - 1) : -1;
  const int hh_vis_active = (hh_has_more && cur_hh_slot >= hh_more_slot) ? hh_more_slot : cur_hh_slot;
  if (hh_tab_cnt > 1 &&
      handle_mode_bar_tap(wid, hit, now_rel, PageId::HOME_HUB, hh_bar_slots, hh_vis_active,
                          hh_has_more ? nullptr : &home_hub_mode_bar_page(), rt_,
                          [&](int slot) {
                            if (hh_has_more && slot == hh_more_slot) {
                              home_hub_state().more_open = true;
                              mark_dirty_full();
                              rt_.schedule_disp();
                              return;
                            }
                            if (slot >= 0 && slot < hh_tab_cnt) {
                              TouchGestureEngine::enter_home_hub_tab_(hh_tabs[slot], rs, rt_, now_rel);
                              mark_dirty_full();
                              rt_.schedule_disp();
                            }
                          })) {
    return true;
  }
  if (home_hub_tab() == HomeHubTab::ALARM && !home_hub_state().alarms.empty()) {
    auto &hub = home_hub_state();
    const int alarm_cnt = hub.alarm_count();
    hub.alarm_idx = std::clamp(hub.alarm_idx, 0, alarm_cnt - 1);
    if ((wid == WidgetId::ALARM_PREV_BTN || wid == WidgetId::ALARM_NEXT_BTN) &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
      if (alarm_cnt > 1) {
        hub.alarm_idx = step_wrap(hub.alarm_idx, (wid == WidgetId::ALARM_NEXT_BTN) ? 1 : -1, alarm_cnt);
        if (const auto *ap = hub.active_alarm()) {
          rs.area.alarm_state = ap->state;
        }
        ++hub.local_mutation_seq;
        mark_dirty_full();
        rt_.schedule_disp();
      }
    } else if (wid >= WidgetId::ALARM_MODE_BASE && wid < WidgetId::ALARM_MODE_BASE + 5 &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      static constexpr const char *kAlarmActs[5] = {
          "disarm", "arm_home", "arm_away", "arm_night", "arm_vacation"};
      static constexpr const char *kAlarmFb[5] = {
          "Disarming System...", "Arming Home...", "Arming Away...", "Arming Night...", "Arming Vacation..."};
      const int mode_i = static_cast<int>(wid - WidgetId::ALARM_MODE_BASE);
      gate_or_dispatch_alarm_action(kAlarmActs[mode_i], now_rel, kAlarmFb[mode_i]);
    }
  } else if (home_hub_tab() == HomeHubTab::INTERCOM) {
    if (wid == WidgetId::HUB_INTERCOM_TAB_CALL &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      stop_broadcast_dictation_if_active(rs, rt_, now_rel);
      rs.intercom.subtab = 0;
      mark_dirty_full();
      rt_.schedule_disp();
    } else if (wid == WidgetId::HUB_INTERCOM_TAB_BROADCAST &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.intercom.subtab = 1;
      mark_dirty_full();
      rt_.schedule_disp();
    } else if (wid >= WidgetId::INTERCOM_PEER_BASE &&
               wid < WidgetId::INTERCOM_PEER_BASE + kMaxIntercomRowHitSlots &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      const auto &peers = intercom_peers_state().peers;
      const int peer_idx = (hit != nullptr) ? static_cast<int>(hit->param) : -1;
      if (peer_idx >= 0 && peer_idx < static_cast<int>(peers.size())) {
        const auto &p = peers[static_cast<size_t>(peer_idx)];
        if (p.is_callable()) {
          if (p.is_area()) {
            latter_runtime().intercom_call_area(p.id, now_rel);
          } else {
            latter_runtime().intercom_call_device(p.id, now_rel);
          }
          mark_dirty_full();
          rt_.schedule_disp();
        } else {
          rs.intercom.broadcast_feedback =
              (p.status == 'b') ? "Device Busy" : ((p.status == 'd') ? "Do Not Disturb" : "Device Offline");
          rs.intercom.broadcast_feedback_ms = now_rel;
          mark_dirty_full();
          rt_.schedule_disp();
        }
      }
    } else if (wid == WidgetId::INTERCOM_SPEAK_BTN &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      if (broadcast_dictation_active(rs)) {
        stop_broadcast_dictation_if_active(rs, rt_, now_rel, "Cancelled");
      } else {
        start_broadcast_dictation(now_rel, rs);
        latter_runtime().start_dictation(DictationTarget::Broadcast);
      }
      mark_dirty_full();
      rt_.schedule_disp();
    } else if ((wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN) &&
               !broadcast_dictation_active(rs) &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
      const bool has_peers = !intercom_peers_state().peers.empty();
      if (has_peers && rs.intercom.subtab == 0) {
        const int peer_cnt = static_cast<int>(intercom_peers_state().peers.size());
        const int per_pg = home_hub_intercom_peers_per_page(hh_tab_cnt > 1);
        const int max_pg = std::max(0, (peer_cnt - 1) / per_pg);
        rs.intercom.peer_page = std::clamp(
            rs.intercom.peer_page + ((wid == WidgetId::CHEVRON_UP) ? -1 : 1), 0, max_pg);
      } else {
        const int total_cnt = home_hub_state().broadcast_phrase_count();
        const int per_pg = home_hub_broadcast_per_page(hh_tab_cnt > 1, has_peers);
        const int max_pg = std::max(0, (total_cnt - 1) / per_pg);
        home_hub_broadcast_page() = std::clamp(
            home_hub_broadcast_page() + ((wid == WidgetId::CHEVRON_UP) ? -1 : 1), 0, max_pg);
      }
      rt_.schedule_disp();
    } else if (wid >= WidgetId::INTERCOM_ROW_BASE && wid < WidgetId::INTERCOM_ROW_BASE + kMaxIntercomRowHitSlots &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      stop_broadcast_dictation_if_active(rs, rt_, now_rel);
      const auto &phrases = home_hub_state().broadcast_phrase_list;
      const int cnt = static_cast<int>(phrases.size());
      const int phrase_idx = (hit != nullptr) ? static_cast<int>(hit->param) : -1;
      if (phrase_idx >= 0 && phrase_idx < cnt) {
        const std::string &phrase = phrases[static_cast<size_t>(phrase_idx)];
        rs.intercom.broadcast_message = phrase;
        rs.intercom.broadcast_feedback = std::string("Sent: ") + phrase;
        rs.intercom.broadcast_feedback_ms = now_rel;
        do_send_intercom_broadcast();
        rt_.schedule_disp();
      }
    }
  } else if (home_hub_tab() == HomeHubTab::THERMOSTAT && !home_hub_state().thermostats.empty()) {
    auto &hub = home_hub_state();
    const int th_cnt = hub.thermostat_count();
    int &z_idx = hub.thermostat_idx;
    z_idx = std::clamp(z_idx, 0, th_cnt - 1);
    if ((wid == WidgetId::THERMOSTAT_PREV_BTN || wid == WidgetId::THERMOSTAT_NEXT_BTN) &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
      if (th_cnt > 1) {
        z_idx = step_wrap(z_idx, (wid == WidgetId::THERMOSTAT_NEXT_BTN) ? 1 : -1, th_cnt);
        ++hub.local_mutation_seq;
        mark_dirty_full();
        rt_.schedule_disp();
      }
    } else if ((wid == WidgetId::CLIMATE_MINUS_BTN || wid == WidgetId::CLIMATE_PLUS_BTN) &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
      auto &z = hub.thermostats[static_cast<size_t>(z_idx)];
      const uint16_t c_caps = (z.caps != 0U) ? z.caps : kClimateCapDefault;
      const bool is_c = (c_caps & kClimateCapCelsius) != 0U;
      z.target_temp = step_thermostat_setpoint(
          z.target_temp, (wid == WidgetId::CLIMATE_PLUS_BTN) ? 1 : -1, c_caps);
      for (auto &ac_item : hub.area_climates) {
        if (ac_item.entity_id == z.entity_id) ac_item.target_temp = z.target_temp;
      }
      hub.note_local_edit(z.entity_id, now_rel);
      rs.area.target_entity_id = z.entity_id;
      rs.area.target_action = "set_temperature";
      rs.area.target_level = z.target_temp;
      char fb[36];
      std::snprintf(fb, sizeof(fb), "Setpoint -> %d\xC2\xB0%c", z.target_temp, is_c ? 'C' : 'F');
      rs.area.action_feedback = fb;
      rs.area.feedback_timer = now_rel;
      TouchGestureEngine::do_execute_area_action_();
      rt_.schedule_disp();
    } else if (wid >= WidgetId::CLIMATE_MODE_BASE && wid < WidgetId::CLIMATE_MODE_BASE + 6 &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      const int m_i = static_cast<int>(wid - WidgetId::CLIMATE_MODE_BASE);
      auto &z = hub.thermostats[static_cast<size_t>(z_idx)];
      z.mode = kClimModes[m_i];
      for (auto &ac_item : hub.area_climates) {
        if (ac_item.entity_id == z.entity_id) ac_item.mode = kClimModes[m_i];
      }
      hub.note_local_edit(z.entity_id, now_rel);
      rs.area.target_entity_id = z.entity_id;
      rs.area.target_action = std::string("hvac_") + kClimModes[m_i];
      rs.area.target_level = z.target_temp;
      rs.area.action_feedback = std::string("HVAC: ") + kClimLabels[m_i];
      rs.area.feedback_timer = now_rel;
      mark_dirty_full();
      TouchGestureEngine::do_execute_area_action_();
      rt_.schedule_disp();
    }
  } else if (home_hub_tab() == HomeHubTab::ENTRY && !home_hub_state().entries.empty()) {
    auto &hub = home_hub_state();
    const int ent_cnt = hub.entry_count();
    if ((wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_RIGHT) &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
      const int per_pg = control_tile_grid_per_page();
      const int max_pg = std::max(0, (ent_cnt - 1) / per_pg);
      hub.entry_page = std::clamp(hub.entry_page + ((wid == WidgetId::CHEVRON_LEFT) ? -1 : 1), 0, max_pg);
      ++hub.local_mutation_seq;
      mark_dirty_full();
      rt_.schedule_disp();
    } else if (wid >= WidgetId::ENTRY_ACTION_BASE && wid < WidgetId::ENTRY_ACTION_BASE + 9 &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      const int e_idx = (hit != nullptr) ? static_cast<int>(hit->param) : -1;
      if (e_idx >= 0 && e_idx < ent_cnt) {
        auto &item = hub.entries[static_cast<size_t>(e_idx)];
        rs.area.target_entity_id = item.entity_id;
        if (item.is_lock) {
          const bool want_lock = (item.lock_state == LockState::UNLOCKED);
          const std::string ok_fb =
              (!item.name.empty() ? item.name : std::string("Door Lock")) +
              (want_lock ? ": Locked" : ": Unlocked");
          (void)gate_or_dispatch_area_action(
              item.entity_id, want_lock ? "lock" : "unlock",
              want_lock ? 100 : 0, "UNLOCK DOOR PIN", now_rel, ok_fb);
        } else {
          const bool want_open = (item.garage_state != GarageState::OPEN);
          const std::string g_lbl = !item.name.empty() ? item.name : std::string("Garage Door");
          const std::string ok_fb = (want_open ? "Opening " : "Closing ") + g_lbl + "...";
          (void)gate_or_dispatch_area_action(
              item.entity_id, want_open ? "open_cover" : "close_cover",
              want_open ? 100 : 0, "GARAGE DOOR PIN", now_rel, ok_fb);
        }
      }
    }
  } else if (home_hub_tab() == HomeHubTab::VACUUM && !home_hub_state().vacuums.empty()) {
    auto &hub = home_hub_state();
    const int vac_cnt = hub.vacuum_count();
    int &v_idx = hub.vacuum_idx;
    v_idx = std::clamp(v_idx, 0, vac_cnt - 1);
    if ((wid == WidgetId::VACUUM_PREV_BTN || wid == WidgetId::VACUUM_NEXT_BTN) &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
      if (vac_cnt > 1) {
        v_idx = step_wrap(v_idx, (wid == WidgetId::VACUUM_NEXT_BTN) ? 1 : -1, vac_cnt);
        ++hub.local_mutation_seq;
        mark_dirty_full();
        rt_.schedule_disp();
      }
    } else if (wid >= WidgetId::VACUUM_ACTION_BASE && wid < WidgetId::VACUUM_ACTION_BASE + 6 &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      static constexpr const char *kVacActs[6] = {
          "start", "pause", "return_to_base", "stop", "clean_spot", "locate"};
      static constexpr const char *kVacStates[6] = {
          "Cleaning", "Paused", "Returning", "Idle", "Cleaning", nullptr};
      static constexpr const char *kVacFb[6] = {
          "Vacuum Started", "Vacuum Paused", "Returning to Dock",
          "Vacuum Stopped", "Spot Cleaning", "Locating Vacuum..."};
      auto &v = hub.vacuums[static_cast<size_t>(v_idx)];
      const int v_act = static_cast<int>(wid - WidgetId::VACUUM_ACTION_BASE);
      rs.area.target_entity_id = v.entity_id;
      if (kVacStates[v_act] != nullptr) {
        v.state = kVacStates[v_act];
        hub.note_local_edit(v.entity_id, now_rel);
      } else {
        ++hub.local_mutation_seq;
      }
      rs.area.target_action = kVacActs[v_act];
      rs.area.action_feedback = kVacFb[v_act];
      rs.area.feedback_timer = now_rel;
      mark_dirty_full();
      TouchGestureEngine::do_execute_area_action_();
      rt_.schedule_disp();
    }
  }

  return true;
}

}  // namespace latter_ui
