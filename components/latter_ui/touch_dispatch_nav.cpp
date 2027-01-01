// ==============================================================================
// Latter Compiled On-Device Navigation, Dock, Shortcut & Takeover Dispatch
// (components/latter_ui/touch_dispatch_nav.cpp)
// ==============================================================================

#include "touch_dispatch_internal.h"
#include "ui_pages.h"
#include "ui_touch_recognizer.h"
#include "audio_router.h"
#include "hal_display_lifecycle.h"
#include "hal_panel_power.h"
#include "latter_actions.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace latter_ui {
using namespace latter_core;
using namespace touch_detail;

void arm_remote_dpad_repeat_timeout() noexcept;

namespace {

inline void reset_common_nav_fields(DeviceRuntimeState &rs, uint32_t now_ms) {
  shortcut_confirm_state().clear();
  rs.nav.clear_quick_actions();
  rs.nav.shortcut_origin = ShortcutOrigin::NONE;
  timer_view_slot() = 0;
  rs.alarms.edit_idx = 0;
  rs.cal.drilldown = CalDrilldown::NONE;
  rs.cal.delete_confirm_open = false;
  cam_quick_reply_open() = false;
  reset_music_to_now_playing(rs, now_ms, false);
  rs.nav.system_menu_mode = 0;
  rs.nav.active_game = 0;
  game_input().clear();
  rs.music.direct_nav = false;
  rs.music.clear_lyrics_auto_state();
  rs.nav.power_menu_page = 1;
  rs.nav.display_menu_page = 1;
  rs.nav.interface_menu_page = 1;
  rs.nav.system_dashboard_page = 0;
  home_hub_state().more_open = false;
  rs.area.more_cat_page = 0;
  rs.nav.menu_scroll_active = false;
  rs.music.hud_active = false;
  rs.nav.remote_subpage = 0;
  rs.remote.mode_bar_win_start = 0;
  rs.remote.vol_subpage_enter_ms = 0U;
  rs.nav.area_subpage = AreaSubpage::OVERVIEW;
  rs.area.browse_mode = "entities";
  rs.nav.time_subpage = TimeSubpage::CLOCK;
  rs.nav.world_clock_page = 0;
  rs.nav.tools_subpage = 0;
  rs.nav.tools_menu_page = 0;
  rs.nav.pinned_menu_page = 0;
  rs.nav.pinned_return_page = -1;
  rs.nav.sky_weather_subpage = 0;
  rs.nav.settings_pin_unlocked = false;
  rs.nav.pending_settings_route = RouteId::NONE;
  rs.nav.pending_settings_origin = ShortcutOrigin::NONE;
}

}  // namespace

namespace touch_detail {

void leave_active_app(DeviceRuntimeState &rs,
                      const UiTouchRuntime &rt,
                      uint32_t now_ms,
                      int next_page,
                      bool force_stop_intercom) {
  const int prev_page = rs.nav.gui_page;
  if ((rs.nav.active_game > 0 || prev_page == PageId::GAMES) && next_page != PageId::GAMES) {
    latter_runtime().stop_alarm_sound();
    teardown_active_game_session();
    touch_engine().clear_game_drag_state();
  }
  if (next_page != PageId::CAMERAS) {
    if (is_camera_view_active(rs) || rs.cameras.doorbell_live_popup_active) {
      leave_home_hub_cameras_if_active(rs, rt, now_ms);
    } else if (intercom_call_busy() && intercom_call_state().is_doorbell()) {
      intercom_session().stop_call_with_hw(now_ms);
    }
  }
  if (force_stop_intercom && intercom_call_busy()) {
    intercom_session().stop_call_with_hw(now_ms);
  }
  stop_calendar_dictation_if_active(rs, rt, now_ms);
  stop_broadcast_dictation_if_active(rs, rt, now_ms);
  stop_remote_dictation_if_active(rs, rt, now_ms);
  if (next_page != PageId::MUSIC) {
    cancel_core_timeout(kTimeoutMusicPeerBrowseId);
    rs.music.clear_lyrics_auto_state();
  }
  if (next_page != PageId::REMOTE) {
    if (prev_page == PageId::REMOTE) {
      reconcile_deferred_remote_config_on_exit(now_ms);
    }
    rs.remote.mode_bar_win_start = 0;
    rs.remote.vol_subpage_enter_ms = 0U;
  }
  if (next_page != PageId::HOME_HUB) {
    home_hub_state().more_open = false;
  }
  if (next_page != PageId::PINNED) {
    rs.nav.pinned_return_page = -1;
  }
  if (next_page != PageId::SYSTEM) {
    rs.nav.settings_pin_unlocked = false;
    rs.nav.pending_settings_route = RouteId::NONE;
    rs.nav.pending_settings_origin = ShortcutOrigin::NONE;
  }
  if (prev_page == PageId::TOOLS && next_page != PageId::TOOLS) {
    const int prev_tool = rs.nav.tools_subpage;
    rs.nav.tools_subpage = 0;
    if (prev_tool == ToolsSubpage::FLASHLIGHT) {
      rt.sync_display_brightness();
    }
    if (prev_tool == ToolsSubpage::LEVEL) {
      rt.apply_power_policy();
    }
  }
  shortcut_confirm_state().clear();
  rs.nav.clear_quick_actions();
  home_dock_page() = 0;
}

void step_quick_actions_volume(int dir,
                               const UiTouchRuntime &rt,
                               uint32_t now_ms,
                               bool from_render_frame) {
  auto &rs = runtime_state();
  auto &ms = media_state();
  if (quick_actions_controls_remote_volume(rs, ms, now_ms)) {
    const bool can_step = (ms.media_caps == 0U) || ((ms.media_caps & kMediaCapVolumeSet) != 0U);
    if (can_step) {
      if (ms.muted && dir > 0) {
        rs.music.note_opt_muted(ms, false, now_ms);
      }
      (void)latter_core::media_step_volume(dir, rt.local_mp_volume, now_ms);
    }
  } else {
    const int step = std::clamp<int>(persisted_prefs().volume_step_size, 1, 25);
    const int cur_pct = rt.speaker_vol_pct();
    const int next_pct = std::clamp(cur_pct + ((dir >= 0) ? step : -step), 0, 100);
    if (next_pct >= 10) {
      rs.nav.pre_mute_volume_pct = static_cast<uint8_t>(next_pct);
    }
    rt.set_speaker_vol_pct(next_pct);
  }
  int qy0 = 0, qy1 = SCREEN_H - 1;
  quick_actions_row_dirty_band(kQuickActionsVolRowIdx, qy0, qy1, now_ms);
  if (from_render_frame) {
    mark_dirty_band(qy0, qy1);
  } else {
    rt.schedule_band_disp(qy0, qy1);
  }
}

}  // namespace touch_detail

void TouchGestureEngine::enter_settings_route_(RouteId route_id, ShortcutOrigin origin,
                                               DeviceRuntimeState &rs, const UiTouchRuntime &rt,
                                               uint32_t now_ms) {
  const auto &prefs = persisted_prefs();
  leave_active_app(rs, rt, now_ms, PageId::SYSTEM);

  auto open_system_mode = [&](int target_mode) {
    rs.nav.gui_page = PageId::SYSTEM;
    rs.nav.home_subpage = 0;
    rs.nav.tools_subpage = 0;
    rs.nav.remote_subpage = 0;
    rs.nav.active_game = 0;
    rs.nav.system_menu_mode = target_mode;
    rs.nav.system_dashboard_page = 0;
    rs.nav.display_menu_page = 1;
    rs.nav.interface_menu_page = 1;
    rs.nav.power_menu_page = 1;
    rs.nav.menu_scroll_active = false;
    if (target_mode == SystemMenuMode::UPDATE) {
      rs.nav.update_check_state = 0;
    }
    rs.nav.shortcut_origin = origin;
    mark_dirty_full();
    rt.schedule_disp();
  };

  if (route_id == RouteId::SETTINGS_INFO) {
    open_system_mode(SystemMenuMode::SYSTEM_INFO);
    return;
  }

  const auto pol = prefs.settings_access_policy_enum();
  if (pol == SettingsAccessPolicy::StudioOnly) {
    open_system_mode(SystemMenuMode::SYSTEM_INFO);
    return;
  }
  if (pol == SettingsAccessPolicy::RequirePin && !rs.nav.settings_pin_unlocked) {
    if (!link_state().ha_connected) {
      open_system_mode(SystemMenuMode::SYSTEM_INFO);
      return;
    }
    rs.nav.pending_settings_route = route_id;
    rs.nav.pending_settings_origin = origin;
    ui::pin_pad_open(ui::PinPadTargetKind::SETTINGS_UNLOCK, "SETTINGS PIN", now_ms);
    ui::pin_pad_state().last_activity_ms = (now_ms == 0U) ? 1U : now_ms;
    mark_dirty_full();
    rt.schedule_disp();
    return;
  }

  int mode = SystemMenuMode::DASHBOARD;
  switch (route_id) {
    case RouteId::SETTINGS_DISPLAY:   mode = SystemMenuMode::DISPLAY; break;
    case RouteId::SETTINGS_INTERFACE: mode = SystemMenuMode::INTERFACE; break;
    case RouteId::SETTINGS_AUDIO:     mode = SystemMenuMode::AUDIO; break;
    case RouteId::SETTINGS_POWER:     mode = SystemMenuMode::POWER; break;
    case RouteId::SETTINGS_PRESENCE:  mode = SystemMenuMode::PRESENCE; break;
    case RouteId::SETTINGS_SYSTEM:    mode = SystemMenuMode::SYSTEM; break;
    case RouteId::SETTINGS_UPDATE:    mode = SystemMenuMode::UPDATE; break;
    case RouteId::SETTINGS_INFO:      mode = SystemMenuMode::SYSTEM_INFO; break;
    case RouteId::SETTINGS_ROOT:
    default:                          mode = SystemMenuMode::DASHBOARD; break;
  }
  open_system_mode(mode);
}

void TouchGestureEngine::launch_dock_app_(int chosen_app, DeviceRuntimeState &rs, const UiTouchRuntime &rt, uint32_t now_ms) {
  if (chosen_app == PageId::SYSTEM) {
    TouchGestureEngine::enter_settings_route_(RouteId::SETTINGS_ROOT, ShortcutOrigin::NONE, rs, rt, now_ms);
    return;
  }
  rs.nav.shortcut_origin = ShortcutOrigin::NONE;
  leave_active_app(rs, rt, now_ms, chosen_app);

  if (chosen_app == PageId::HOME_HUB) {
    TouchGestureEngine::enter_home_hub_tab_(-1, rs, rt, now_ms);
  } else if (chosen_app == PageId::CAMERAS) {
    enter_cameras_app(-1, "", false, rs, rt, now_ms);
  } else {
    rs.nav.gui_page = chosen_app;
    rs.nav.home_subpage = 0;
  }

  if (chosen_app == PageId::PINNED) {
    rs.nav.pinned_menu_page = 0;
    rs.nav.pinned_return_page = -1;
    rs.nav.menu_scroll_active = false;
  } else if (chosen_app == PageId::CALENDAR) {
    const auto &prefs = persisted_prefs();
    const int32_t today_ymd = TouchGestureEngine::resolve_touch_today_ymd_(rt);
    switch (prefs.calendar_default_tab_enum()) {
      case CalendarDefaultTab::Day:   rs.cal.subpage = CalendarSubpage::DAY; break;
      case CalendarDefaultTab::Week:  rs.cal.subpage = CalendarSubpage::WEEK; break;
      case CalendarDefaultTab::Month: rs.cal.subpage = CalendarSubpage::MONTH; break;
      case CalendarDefaultTab::Overview:
      default:                        rs.cal.subpage = CalendarSubpage::OVERVIEW; break;
    }
    rs.cal.drilldown = CalDrilldown::NONE;
    rs.cal.delete_confirm_open = false;
    rs.cal.selected_ymd = today_ymd;
    rs.cal.overview_page = 0;
    rs.cal.day_page = 0;
    rs.cal.week_page = 0;
    rs.cal.picker_page = 0;
    snap_mode_bar_entry(0, rs.cal.subpage);
    ensure_calendar_window_for_ymd(today_ymd, prefs,
                                   calendar_window_store().window_start_ymd == 0);
  } else if (chosen_app == PageId::MUSIC) {
    reset_music_to_now_playing(rs, now_ms, true);
    snap_mode_bar_entry(0, 0);
    const auto &prefs = persisted_prefs();
    if (prefs.music_default_tab_enum() == MusicDefaultTab::Library) {
      activate_music_peer_tab(MusicView::LIBRARY, now_ms, /*immediate_fetch=*/true);
      snap_mode_bar_entry(rs.music.mode_bar_win_start,
                          mode_bar_slot_for_music_view(rs.music.view, layout().dock_slot_count));
    } else if (prefs.music_default_tab_enum() == MusicDefaultTab::Queue) {
      enter_music_drilldown(MusicView::TRACK, MusicDrilldown::TRACK_QUEUE, now_ms);
      snap_mode_bar_entry(rs.music.mode_bar_win_start,
                          mode_bar_slot_for_music_view(rs.music.view, layout().dock_slot_count));
    }
    const auto &ms = media_state();
    if (rt.select_opt(PrefKey::ALBUM_ART_STYLE) != "none" &&
        (!ms.is_local || rt.album_art_w == 0) && ms.art_url != rs.music.loaded_art_url) {
      latter_runtime().fetch_remote_art_debounced();
    }
  } else if (chosen_app == PageId::TIME) {
    rs.nav.time_subpage = TimeSubpage::CLOCK;
    rs.nav.world_clock_page = 0;
    rs.nav.alarm_edit_field = 1;
    timer_view_slot() = 0;
    rs.alarms.edit_idx = 0;
    snap_mode_bar_entry(0, rs.nav.time_subpage);
  } else if (chosen_app == PageId::WEATHER) {
    rs.nav.sky_weather_subpage = 0;
    snap_mode_bar_entry(0, 0);
  } else if (chosen_app == PageId::REMOTE) {
    rs.remote.mode_bar_win_start = 0;
    snap_mode_bar_entry(0, -1);
  } else if (chosen_app == PageId::GAMES) {
    rs.nav.game_carousel_idx = 0;
    rs.nav.menu_scroll_active = false;
  } else if (chosen_app == PageId::TOOLS) {
    rs.nav.tools_menu_page = 0;
    rs.nav.menu_scroll_active = false;
  } else if (chosen_app == PageId::AREA) {
    area_cat_dock_page() = 0;
    rs.area.domain_filter = resolve_preferred_area_category();
    std::string cats[8];
    const int cat_cnt = collect_area_categories(cats);
    int act_idx = 0;
    for (int i = 0; i < cat_cnt; ++i) {
      if (cats[i] == rs.area.domain_filter) { act_idx = i; break; }
    }
    sync_mode_bar_window(area_cat_dock_page(), act_idx, cat_cnt, layout().dock_slot_count);
    snap_mode_bar_entry(area_cat_dock_page(), act_idx);
    if (rs.area.active_area_id.empty()) {
      rs.nav.area_subpage = AreaSubpage::PICKER;
      rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) = 1;
      TouchGestureEngine::do_fetch_area_list_browse_();
    } else {
      rs.nav.area_subpage = AreaSubpage::OVERVIEW;
      rs.area.browse_mode = "entities";
      rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
      if (rs.area.domain_filter.empty()) {
        auto *eslots = rs.slots_for(latter_rpc::SlotChannel::AREA_ENTITIES);
        for (size_t si = 0; si < DeviceRuntimeState::kSlotsPerPage; ++si) {
          eslots[si] = BrowseSlotItem{};
        }
        rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
      } else {
        TouchGestureEngine::do_fetch_area_browse_();
      }
    }
  }

  rs.nav.tools_subpage = 0;
  rs.nav.remote_subpage = 0;
  rs.nav.active_game = 0;
  mark_dirty_full();
  rt.schedule_disp();
}

bool TouchGestureEngine::return_from_shortcut_origin_(DeviceRuntimeState &rs, const UiTouchRuntime &rt, uint32_t now_ms) {
  const ShortcutOrigin orig = rs.nav.shortcut_origin;
  if (orig == ShortcutOrigin::NONE) return false;
  rs.nav.shortcut_origin = ShortcutOrigin::NONE;
  if (orig == ShortcutOrigin::PINNED_APP) {
    const int ret_pg = rs.nav.shortcut_origin_pinned_page;
    const int ret_back_pg = rs.nav.shortcut_origin_pinned_return_page;
    rs.nav.shortcut_origin_pinned_return_page = -1;
    leave_active_app(rs, rt, now_ms, PageId::PINNED);
    rs.nav.tools_subpage = 0;
    rs.nav.remote_subpage = 0;
    rs.nav.active_game = 0;
    rs.nav.game_btn_pressed = false;
    rs.nav.system_menu_mode = 0;
    rs.nav.home_subpage = 0;
    reset_music_to_now_playing(rs, now_ms, false);
    rs.music.direct_nav = false;
    rs.nav.menu_scroll_active = false;
    rs.nav.gui_page = PageId::PINNED;
    const int total_pg = pinned_total_pages();
    rs.nav.pinned_menu_page = std::clamp(ret_pg, 0, std::max(0, total_pg - 1));
    rs.nav.pinned_return_page =
        (ret_back_pg >= 0 && ret_back_pg != rs.nav.pinned_menu_page && ret_back_pg < total_pg)
            ? ret_back_pg
            : -1;
    mark_dirty_full();
    rt.schedule_disp();
    return true;
  }
  rs.nav.shortcut_origin_pinned_return_page = -1;
  touch_engine().navigate_home(now_ms);
  return true;
}

void TouchGestureEngine::launch_shortcut_route_(RouteId route_id, ShortcutOrigin origin,
                           DeviceRuntimeState &rs, const UiTouchRuntime &rt,
                           uint32_t now_ms) {
  if (!is_route_supported_on_board(route_id)) return;
  const int saved_pinned_pg = rs.nav.pinned_menu_page;
  const int saved_pinned_ret_pg = rs.nav.pinned_return_page;
  shortcut_confirm_state().clear();
  rs.nav.clear_quick_actions();
  auto save_origin = [&]() {
    rs.nav.shortcut_origin = origin;
    rs.nav.shortcut_origin_pinned_page = saved_pinned_pg;
    rs.nav.shortcut_origin_pinned_return_page = saved_pinned_ret_pg;
  };

  switch (route_id) {
    case RouteId::APP_PINNED:   TouchGestureEngine::launch_dock_app_(PageId::PINNED, rs, rt, now_ms); return;
    case RouteId::APP_MUSIC:    TouchGestureEngine::launch_dock_app_(PageId::MUSIC, rs, rt, now_ms); return;
    case RouteId::APP_HOME_HUB: TouchGestureEngine::launch_dock_app_(PageId::HOME_HUB, rs, rt, now_ms); return;
    case RouteId::APP_AREA:     TouchGestureEngine::launch_dock_app_(PageId::AREA, rs, rt, now_ms); return;
    case RouteId::APP_TOOLS:    TouchGestureEngine::launch_dock_app_(PageId::TOOLS, rs, rt, now_ms); return;
    case RouteId::APP_GAMES:    TouchGestureEngine::launch_dock_app_(PageId::GAMES, rs, rt, now_ms); return;
    case RouteId::SETTINGS_ROOT:
      rs.nav.shortcut_origin_pinned_page = saved_pinned_pg;
      rs.nav.shortcut_origin_pinned_return_page = saved_pinned_ret_pg;
      TouchGestureEngine::enter_settings_route_(RouteId::SETTINGS_ROOT, ShortcutOrigin::NONE, rs, rt, now_ms);
      return;

    case RouteId::APP_CAMERAS:
      TouchGestureEngine::launch_dock_app_(PageId::CAMERAS, rs, rt, now_ms);
      return;

    case RouteId::CAMERAS_GRID:
    case RouteId::CAMERAS_SINGLE:
    case RouteId::CAMERAS_CAROUSEL:
    case RouteId::CAMERAS_PINNED: {
      int ctab = CamerasTab::GRID;
      if (route_id == RouteId::CAMERAS_SINGLE) ctab = CamerasTab::SINGLE;
      else if (route_id == RouteId::CAMERAS_CAROUSEL) ctab = CamerasTab::CAROUSEL;
      else if (route_id == RouteId::CAMERAS_PINNED) ctab = CamerasTab::PINNED;
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      leave_active_app(rs, rt, now_ms, PageId::CAMERAS);
      enter_cameras_app(ctab, "", false, rs, rt, now_ms);
      mark_dirty_full();
      rt.schedule_disp();
      return;
    }

    case RouteId::APP_REMOTE:
      if (has_effective_remote_available()) TouchGestureEngine::launch_dock_app_(PageId::REMOTE, rs, rt, now_ms);
      return;

    case RouteId::APP_WEATHER:
    case RouteId::WEATHER_CURRENT:
    case RouteId::WEATHER_FORECAST:
    case RouteId::WEATHER_SUN:
    case RouteId::WEATHER_MOON:
      TouchGestureEngine::launch_dock_app_(PageId::WEATHER, rs, rt, now_ms);
      if (route_id == RouteId::WEATHER_FORECAST) rs.nav.sky_weather_subpage = 1;
      else if (route_id == RouteId::WEATHER_SUN) rs.nav.sky_weather_subpage = 2;
      else if (route_id == RouteId::WEATHER_MOON) rs.nav.sky_weather_subpage = 3;
      snap_mode_bar_entry(0, rs.nav.sky_weather_subpage);
      return;

    case RouteId::APP_TIME:
    case RouteId::TIME_CLOCK:
    case RouteId::TIME_TIMERS:
    case RouteId::TIME_ALARMS:
    case RouteId::TIME_STOPWATCH:
      TouchGestureEngine::launch_dock_app_(PageId::TIME, rs, rt, now_ms);
      if (route_id == RouteId::TIME_TIMERS) rs.nav.time_subpage = TimeSubpage::TIMERS;
      else if (route_id == RouteId::TIME_ALARMS) rs.nav.time_subpage = TimeSubpage::ALARMS;
      else if (route_id == RouteId::TIME_STOPWATCH) rs.nav.time_subpage = TimeSubpage::STOPWATCH;
      snap_mode_bar_entry(0, rs.nav.time_subpage);
      return;

    case RouteId::APP_CALENDAR:
    case RouteId::CALENDAR_OVERVIEW:
    case RouteId::CALENDAR_DAY:
    case RouteId::CALENDAR_WEEK:
    case RouteId::CALENDAR_MONTH:
      TouchGestureEngine::launch_dock_app_(PageId::CALENDAR, rs, rt, now_ms);
      if (route_id == RouteId::CALENDAR_OVERVIEW) rs.cal.subpage = CalendarSubpage::OVERVIEW;
      else if (route_id == RouteId::CALENDAR_DAY) rs.cal.subpage = CalendarSubpage::DAY;
      else if (route_id == RouteId::CALENDAR_WEEK) rs.cal.subpage = CalendarSubpage::WEEK;
      else if (route_id == RouteId::CALENDAR_MONTH) rs.cal.subpage = CalendarSubpage::MONTH;
      snap_mode_bar_entry(0, rs.cal.subpage);
      return;

    case RouteId::APP_CLOCK:
      leave_active_app(rs, rt, now_ms, PageId::CLOCK);
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      rs.nav.gui_page = PageId::CLOCK;
      rs.nav.home_subpage = 0;
      mark_dirty_full();
      rt.schedule_disp();
      return;

    case RouteId::HOME_HUB_ALARM:
    case RouteId::HOME_HUB_INTERCOM:
    case RouteId::HOME_HUB_THERMOSTAT:
    case RouteId::HOME_HUB_ENTRY:
    case RouteId::HOME_HUB_VACUUM: {
      int tab = HomeHubTab::ALARM;
      if (route_id == RouteId::HOME_HUB_INTERCOM) tab = HomeHubTab::INTERCOM;
      else if (route_id == RouteId::HOME_HUB_THERMOSTAT) tab = HomeHubTab::THERMOSTAT;
      else if (route_id == RouteId::HOME_HUB_ENTRY) tab = HomeHubTab::ENTRY;
      else if (route_id == RouteId::HOME_HUB_VACUUM) tab = HomeHubTab::VACUUM;
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      TouchGestureEngine::enter_home_hub_tab_(tab, rs, rt, now_ms);
      mark_dirty_full();
      rt.schedule_disp();
      return;
    }

    case RouteId::AREA_PICKER:
      leave_active_app(rs, rt, now_ms, PageId::AREA);
      save_origin();
      rs.nav.gui_page = PageId::AREA;
      rs.nav.home_subpage = 0;
      rs.nav.area_subpage = AreaSubpage::PICKER;
      rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) = 1;
      TouchGestureEngine::do_fetch_area_list_browse_();
      mark_dirty_full();
      rt.schedule_disp();
      return;

    case RouteId::AREA_PINNED: case RouteId::AREA_SCENE: case RouteId::AREA_LIGHT:
    case RouteId::AREA_COVER: case RouteId::AREA_FAN: case RouteId::AREA_SWITCH:
    case RouteId::AREA_CLIMATE: case RouteId::AREA_MEDIA: {
      leave_active_app(rs, rt, now_ms, PageId::AREA);
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      rs.nav.gui_page = PageId::AREA;
      rs.nav.home_subpage = 0;
      const char *dom = "pinned";
      if (route_id == RouteId::AREA_SCENE) dom = "scene";
      else if (route_id == RouteId::AREA_LIGHT) dom = "light";
      else if (route_id == RouteId::AREA_COVER) dom = "cover";
      else if (route_id == RouteId::AREA_FAN) dom = "fan";
      else if (route_id == RouteId::AREA_SWITCH) dom = "switch";
      else if (route_id == RouteId::AREA_CLIMATE) dom = "climate";
      else if (route_id == RouteId::AREA_MEDIA) dom = "media";
      std::string cats[8];
      const int cnt = collect_area_categories(cats);
      int act_idx = -1;
      for (int i = 0; i < cnt; ++i) {
        if (cats[i] == dom) { act_idx = i; break; }
      }
      rs.area.domain_filter = (act_idx >= 0) ? cats[act_idx] : std::string(dom);
      const int eff_slot = std::max(0, act_idx);
      sync_mode_bar_window(area_cat_dock_page(), eff_slot, cnt, layout().dock_slot_count);
      snap_mode_bar_entry(area_cat_dock_page(), eff_slot);
      if (rs.area.active_area_id.empty()) {
        rs.nav.area_subpage = AreaSubpage::PICKER;
        rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) = 1;
        TouchGestureEngine::do_fetch_area_list_browse_();
      } else {
        rs.nav.area_subpage = AreaSubpage::OVERVIEW;
        rs.area.browse_mode = "entities";
        rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
        TouchGestureEngine::do_fetch_area_browse_();
      }
      mark_dirty_full();
      rt.schedule_disp();
      return;
    }

    case RouteId::MUSIC_SPEAKERS: case RouteId::MUSIC_LIBRARY:
    case RouteId::MUSIC_FAVORITES: case RouteId::MUSIC_PLAYLISTS:
    case RouteId::MUSIC_QUEUE: case RouteId::MUSIC_ALBUM_TRACKS:
    case RouteId::MUSIC_LYRICS: case RouteId::MUSIC_INFO: {
      TouchGestureEngine::launch_dock_app_(PageId::MUSIC, rs, rt, now_ms);
      save_origin();
      rs.music.direct_nav = true;
      rs.slot_page_for(latter_rpc::SlotChannel::MUSIC) = 1;
      rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC) = 1;
      if (route_id == RouteId::MUSIC_FAVORITES || route_id == RouteId::MUSIC_PLAYLISTS) {
        rs.music.apply_route(route_id, layout().dock_slot_count);
        mode_bar_anim().snap(rs.music.mode_bar_win_start,
                             mode_bar_slot_for_music_view(rs.music.view, layout().dock_slot_count));
        reset_music_loading_slots(rs, "Loading...");
        TouchGestureEngine::fetch_music_browse_for_current_view_(rs, now_ms);
      } else if (route_id == RouteId::MUSIC_SPEAKERS) {
        activate_music_peer_tab(MusicView::SPEAKERS, now_ms, /*immediate_fetch=*/true);
        mode_bar_anim().snap(rs.music.mode_bar_win_start,
                             mode_bar_slot_for_music_view(rs.music.view, layout().dock_slot_count));
      } else if (route_id == RouteId::MUSIC_QUEUE) {
        enter_music_drilldown(MusicView::TRACK, MusicDrilldown::TRACK_QUEUE, now_ms);
        mode_bar_anim().snap(rs.music.mode_bar_win_start,
                             mode_bar_slot_for_music_view(rs.music.view, layout().dock_slot_count));
      } else if (route_id == RouteId::MUSIC_ALBUM_TRACKS) {
        enter_music_drilldown(MusicView::TRACK, MusicDrilldown::TRACK_ALBUM, now_ms);
        mode_bar_anim().snap(rs.music.mode_bar_win_start,
                             mode_bar_slot_for_music_view(rs.music.view, layout().dock_slot_count));
      } else if (route_id == RouteId::MUSIC_INFO) {
        enter_music_drilldown(MusicView::TRACK, MusicDrilldown::TRACK_INFO, now_ms);
        mode_bar_anim().snap(rs.music.mode_bar_win_start,
                             mode_bar_slot_for_music_view(rs.music.view, layout().dock_slot_count));
      } else {
        const MusicView mv = (route_id == RouteId::MUSIC_LYRICS) ? MusicView::LYRICS : MusicView::LIBRARY;
        activate_music_peer_tab(mv, now_ms, /*immediate_fetch=*/true);
        mode_bar_anim().snap(rs.music.mode_bar_win_start,
                             mode_bar_slot_for_music_view(rs.music.view, layout().dock_slot_count));
      }
      mark_dirty_full();
      rt.schedule_disp();
      return;
    }

    case RouteId::REMOTE_DEVICES:
      if (has_effective_remote_available()) {
        TouchGestureEngine::launch_dock_app_(PageId::REMOTE, rs, rt, now_ms);
        save_origin();
        rs.nav.remote_subpage = 1;
        remote_control_page() = 0;
        mark_dirty_full();
        rt.schedule_disp();
      }
      return;

    case RouteId::TOOLS_STOPWATCH: case RouteId::TOOLS_LEVEL:
    case RouteId::TOOLS_FLASHLIGHT: case RouteId::TOOLS_CALCULATOR:
    case RouteId::TOOLS_DICE: case RouteId::TOOLS_COIN_FLIP: {
      TouchGestureEngine::launch_dock_app_(PageId::TOOLS, rs, rt, now_ms);
      save_origin();
      int sub = ToolsSubpage::LAUNCHER;
      if (route_id == RouteId::TOOLS_STOPWATCH) sub = ToolsSubpage::STOPWATCH;
      else if (route_id == RouteId::TOOLS_LEVEL) sub = ToolsSubpage::LEVEL;
      else if (route_id == RouteId::TOOLS_FLASHLIGHT) sub = ToolsSubpage::FLASHLIGHT;
      else if (route_id == RouteId::TOOLS_CALCULATOR) sub = ToolsSubpage::CALCULATOR;
      else if (route_id == RouteId::TOOLS_DICE) sub = ToolsSubpage::DICE;
      else if (route_id == RouteId::TOOLS_COIN_FLIP) sub = ToolsSubpage::COIN_FLIP;
      rs.nav.tools_subpage = sub;
      if (sub == ToolsSubpage::FLASHLIGHT) rt.sync_display_brightness();
      else if (sub == ToolsSubpage::CALCULATOR) reset_calculator_state();
      rt.apply_power_policy();
      mark_dirty_full();
      rt.schedule_disp();
      return;
    }

    case RouteId::GAMES_MARBLES: case RouteId::GAMES_ARCHERY:
    case RouteId::GAMES_BRICKS:
    case RouteId::GAMES_BLOCKS: case RouteId::GAMES_DROP_FOUR: {
      int g_id = GameId::BRICKS;
      switch (route_id) {
        case RouteId::GAMES_MARBLES:   g_id = GameId::MARBLES; break;
        case RouteId::GAMES_ARCHERY:   g_id = GameId::ARCHERY; break;
        case RouteId::GAMES_BRICKS:    g_id = GameId::BRICKS; break;
        case RouteId::GAMES_BLOCKS:    g_id = GameId::BLOCKS; break;
        case RouteId::GAMES_DROP_FOUR: g_id = GameId::DROP_FOUR; break;
        default: break;
      }
      if (!is_route_supported_on_board(route_id) ||
          !game_supported_for_imu(g_id, LATTER_HAS_IMU != 0)) {
        return;
      }
      TouchGestureEngine::launch_dock_app_(PageId::GAMES, rs, rt, now_ms);
      save_origin();
      int enabled_ids[kMaxGamesLauncherItems]{};
      const int game_cnt = collect_enabled_games(enabled_ids, persisted_prefs());
      int matched_slot = 0;
      for (int i = 0; i < game_cnt; ++i) {
        if (enabled_ids[i] == g_id) { matched_slot = i; break; }
      }
      rs.nav.game_carousel_idx = matched_slot;
      rs.nav.active_game = g_id;
      game_input().clear();
      audio_arbitrator().cancel_media_idle_debounce();
      if (rt.local_mp_playing) {
        latter_runtime().pause_local_mp();
        audio_arbitrator().cancel_media_idle_debounce();
      }
      mark_dirty_full();
      rt.schedule_disp();
      return;
    }

    case RouteId::SETTINGS_DISPLAY: case RouteId::SETTINGS_INTERFACE:
    case RouteId::SETTINGS_AUDIO: case RouteId::SETTINGS_POWER:
    case RouteId::SETTINGS_PRESENCE: case RouteId::SETTINGS_SYSTEM:
    case RouteId::SETTINGS_UPDATE: case RouteId::SETTINGS_INFO:
      rs.nav.shortcut_origin_pinned_page = saved_pinned_pg;
      TouchGestureEngine::enter_settings_route_(route_id, origin, rs, rt, now_ms);
      return;

    case RouteId::NONE:
    default:
      return;
  }
}

void TouchGestureEngine::navigate_to_start_screen(uint32_t now_ms) {
  ScopedRemoteSessionSync remote_sync_guard(*this);
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const int anchor = resolve_anchor_dock_app(prefs);
  const bool start_cam = is_cameras_start_screen(prefs);
  const int eff_next = (start_cam || anchor == PageId::CAMERAS) ? PageId::CAMERAS : anchor;
  leave_active_app(rs, rt_, now_ms, eff_next, /*force_stop_intercom=*/true);
  TouchGestureEngine::scrub_pin_and_pending_(*this, rs, false);
  reset_common_nav_fields(rs, now_ms);
  if (anchor == PageId::HOME || anchor == PageId::CLOCK) {
    rs.nav.gui_page = anchor;
    rs.nav.home_subpage = 0;
    mark_dirty_full();
    rt_.schedule_disp();
    return;
  }
  if (anchor == PageId::REMOTE && !has_effective_remote_available()) {
    rs.nav.gui_page = prefs.home_screen_enabled ? PageId::HOME : PageId::CLOCK;
    rs.nav.home_subpage = 0;
    mark_dirty_full();
    rt_.schedule_disp();
    return;
  }
  if (start_cam || anchor == PageId::CAMERAS) {
    enter_cameras_app(-1, "", false, rs, rt_, now_ms);
    mark_dirty_full();
    rt_.schedule_disp();
    return;
  }
  TouchGestureEngine::launch_dock_app_(anchor, rs, rt_, now_ms);
}

void TouchGestureEngine::teardown_before_remote_nav_(DeviceRuntimeState &rs,
                                                     uint32_t now_ms,
                                                     bool target_is_camera) {
  leave_active_app(rs, rt_, now_ms, target_is_camera ? PageId::CAMERAS : PageId::HOME,
                   /*force_stop_intercom=*/true);
  TouchGestureEngine::scrub_pin_and_pending_(*this, rs, false);
  rs.showcase.va_stage = 0U;
  rs.showcase.silent_find_my = false;
  rs.showcase.silent_alarm = false;
  rs.showcase.music_hud_lock = false;
  if (rs.alert.active) {
    rs.alert.active = false;
    latter_runtime().dismiss_notification(now_ms, AlertDismissReason::Command);
  }
  reset_common_nav_fields(rs, now_ms);
}

void TouchGestureEngine::navigate_home(uint32_t now_ms) {
  ScopedRemoteSessionSync remote_sync_guard(*this);
  if (!persisted_prefs().home_screen_enabled) {
    navigate_to_start_screen(now_ms);
    return;
  }
  auto &rs = runtime_state();
  leave_active_app(rs, rt_, now_ms, PageId::HOME, /*force_stop_intercom=*/true);
  TouchGestureEngine::scrub_pin_and_pending_(*this, rs, false);
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = 0;
  reset_common_nav_fields(rs, now_ms);
  mark_dirty_full();
  rt_.schedule_disp();
}

bool TouchGestureEngine::handle_down_takeovers_(TouchGestureEngine &eng, int tx, int ty, uint32_t now_ms) {
  auto &rs = runtime_state();
  auto &rt = eng.rt_;
  auto &gest = touch_gesture();

  // Priority 1: Alarm / Timer / Find-My Ringing Takeover (above Voice Assistant!)
  if (rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active) {
    gest.active = false;
    const HitRegion *t_hit = frame_hits().hit_test(tx, ty, kHitTap);
    if (rs.alarms.find_my_active) {
      (void)latter_core::handle_device_cmd_dismiss_ringing(now_ms);
      last_screen_wake_ms() = now_ms;
      latter_runtime().stop_alarm_sound();
      rt.sync_display_brightness();
      mark_dirty_full();
      rt.schedule_disp();
      return true;
    }
    if (rs.alarms.ringing) {
      if (t_hit != nullptr && t_hit->widget_id == WidgetId::ALERT_SNOOZE_BTN) {
        (void)latter_core::timer_alarm_controller().snooze_active_alarm(
            rt.time_epoch > 0, rt.time_epoch, now_ms);
        latter_core::check_and_emit_timer_alarm_state(now_ms);
        last_screen_wake_ms() = now_ms;
        latter_runtime().stop_alarm_sound();
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
      if (t_hit != nullptr && t_hit->widget_id == WidgetId::ALERT_DISMISS_BTN) {
        (void)latter_core::handle_device_cmd_dismiss_ringing(now_ms);
        last_screen_wake_ms() = now_ms;
        latter_runtime().stop_alarm_sound();
        rt.sync_display_brightness();
        mark_dirty_full();
        rt.schedule_disp();
      }
      return true;
    }
    if (rs.timers.ringing && t_hit != nullptr && t_hit->widget_id == WidgetId::ALERT_DISMISS_BTN) {
      (void)latter_core::handle_device_cmd_dismiss_ringing(now_ms);
      last_screen_wake_ms() = now_ms;
      latter_runtime().stop_alarm_sound();
      rt.sync_display_brightness();
      rt.apply_power_policy();
      mark_dirty_full();
      rt.schedule_disp();
    }
    return true;
  }

  // Priority 1b: Showcase Silent Find My / Alarm Previews (zero audio; keep-awake stays armed)
  const bool sc_on = rs.showcase.is_active(now_ms);
  if (sc_on && (rs.showcase.silent_find_my || rs.showcase.silent_alarm)) {
    gest.active = false;
    const HitRegion *t_hit = frame_hits().hit_test(tx, ty, kHitTap);
    if (rs.showcase.silent_find_my) {
      if (t_hit != nullptr && t_hit->widget_id == WidgetId::ALERT_DISMISS_BTN) {
        rs.showcase.silent_find_my = false;
        last_screen_wake_ms() = now_ms;
        rt.apply_power_policy();
        mark_dirty_full();
        rt.schedule_disp();
      }
      return true;
    }
    if (rs.showcase.silent_alarm) {
      if (t_hit != nullptr &&
          (t_hit->widget_id == WidgetId::ALERT_DISMISS_BTN ||
           t_hit->widget_id == WidgetId::ALERT_SNOOZE_BTN)) {
        rs.showcase.silent_alarm = false;
        last_screen_wake_ms() = now_ms;
        rt.apply_power_policy();
        mark_dirty_full();
        rt.schedule_disp();
      }
      return true;
    }
  }

  // Priority 1b: Intercom Call Takeover (Device / Area Incoming, Outgoing, Active Call)
  if (intercom_call_takeover_active()) {
    gest.active = false;
    last_screen_wake_ms() = now_ms;
    const HitRegion *c_hit = frame_hits().hit_test(tx, ty, kHitTap);
    const uint16_t cwid = (c_hit != nullptr) ? c_hit->widget_id : WidgetId::NONE;
    const uint32_t tkey = make_tap_target_key(253, cwid, 0);
    if (cwid == WidgetId::CALL_ANSWER_BTN &&
        touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      latter_runtime().intercom_answer_call(now_ms);
      mark_dirty_full();
      rt.schedule_disp();
    } else if (cwid == WidgetId::CALL_DECLINE_BTN &&
               touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      latter_runtime().intercom_decline_call(now_ms);
      mark_dirty_full();
      rt.schedule_disp();
    } else if (cwid == WidgetId::CALL_HANGUP_BTN &&
               touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      latter_runtime().intercom_hangup_call(now_ms);
      mark_dirty_full();
      rt.schedule_disp();
    } else if (cwid == WidgetId::CALL_MUTE_BTN &&
               touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      latter_runtime().intercom_toggle_mute(now_ms);
      mark_dirty_full();
      rt.schedule_disp();
    } else if (cwid == WidgetId::CALL_PTT_BTN &&
               touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      latter_runtime().intercom_set_ptt(!intercom_call_state().talking, now_ms);
      mark_dirty_full();
      rt.schedule_disp();
    }
    return true;
  }

  // Priority 2: Voice Assistant Takeover (exempt during inline STT dictation)
  const bool inline_dict = cal_dictation_active(rs) || broadcast_dictation_active(rs) ||
                           remote_dictation_active(rs);
  if (should_va_takeover_preempt(rs.voice.active, !rs.voice.status_text.empty(),
                                 inline_dict, rs.nav.gui_page)) {
    gest.active = false;
    last_screen_wake_ms() = now_ms;
    latter_runtime().cancel_va();
    return true;
  }

  // Priority 2b: Showcase Voice Assistant Visual Preview (clears ONLY va_stage; never invokes real VA cancel)
  if (sc_on && rs.showcase.has_va_preview(now_ms)) {
    gest.active = false;
    const HitRegion *v_hit = frame_hits().hit_test(tx, ty, kHitTap);
    if (v_hit == nullptr || v_hit->widget_id == WidgetId::VA_CANCEL_BTN) {
      rs.showcase.va_stage = 0U;
      last_screen_wake_ms() = now_ms;
      rt.apply_power_policy();
      mark_dirty_full();
      rt.schedule_disp();
    }
    return true;
  }

  // Priority 3: Security PIN Pad Modal
  if (ui::pin_pad_state().open) {
    gest.active = false;
    eng.handle_pin_pad_tap(tx, ty, now_ms);
    return true;
  }

  // Priority 4: Push Notification Banner / Doorbell Camera Popup
  if (rs.alert.active) {
    TouchGestureEngine::handle_down_alert_overlay_(eng, tx, ty, now_ms);
    return true;
  }

  // Priority 5: Shortcut Entity Confirmation Modal (resolves on finger lift in on_touch_up)
  if (shortcut_confirm_state().open) {
    return true;
  }

  // Priority 6 (Compositor Priority 9): Quick Actions Control Shade (D-074 / D-134)
  if (rs.nav.quick_actions_open) {
    rs.nav.qa_hib_drag_armed = false;
    const HitRegion *qa_hit = frame_hits().hit_test(tx, ty, kHitTap);
    const uint16_t qwid = (qa_hit != nullptr) ? qa_hit->widget_id : WidgetId::NONE;
    if (qwid == WidgetId::QUICK_VOL_UP_BTN || qwid == WidgetId::QUICK_VOL_DOWN_BTN) {
      gest.pressed_wid = qwid;
      gest.arm_repeat(qwid);
      arm_remote_dpad_repeat_timeout();
      const uint32_t qtkey = make_tap_target_key(rs.nav.gui_page, qwid, 0);
      if (touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, qtkey)) {
        step_quick_actions_volume((qwid == WidgetId::QUICK_VOL_UP_BTN) ? 1 : -1, rt, now_ms);
      } else {
        int qy0 = 0, qy1 = SCREEN_H - 1;
        quick_actions_row_dirty_band(kQuickActionsVolRowIdx, qy0, qy1, now_ms);
        rt.schedule_band_disp(qy0, qy1);
      }
    }
#if LATTER_HAS_BATTERY
    else if (qwid == WidgetId::NONE) {
      const HitRegion *sl_hit = frame_hits().hit_test(tx, ty, kHitHorizSlider);
      if (sl_hit != nullptr && sl_hit->widget_id == WidgetId::QUICK_HIBERNATE_BTN) {
        const auto g = compute_quick_actions_geom(
            quick_actions_remote_vol_eligible(rs, media_state(), now_ms));
        if (tx >= g.hib_x0 - dp_px(4) && tx <= g.hib_thumb_min_x + g.hib_thumb_r + dp_px(16)) {
          rs.nav.qa_hib_drag_armed = true;
          rs.nav.qa_hib_release_ms = 0U;
          rs.nav.qa_hib_release_q8 = 0U;
          rs.nav.qa_hib_slide_q8 = 0U;
        }
      }
    }
#endif
    return true;
  }

  return false;
}

void TouchGestureEngine::handle_quick_actions_release_(TouchGestureEngine &eng, uint32_t now_rel,
                                                     const HitRegion *start_slider) {
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  auto &rt = eng.rt_;
  auto &gest = touch_gesture();
  const auto &ly = layout();
  const TouchPt tp{gest.last_x, gest.last_y};

  if (gest.pressed_wid == WidgetId::QUICK_VOL_UP_BTN ||
      gest.pressed_wid == WidgetId::QUICK_VOL_DOWN_BTN ||
      gest.repeat_armed || gest.repeat_fired) {
    gest.pressed_wid = WidgetId::NONE;
    int qy0 = 0, qy1 = SCREEN_H - 1;
    quick_actions_row_dirty_band(kQuickActionsVolRowIdx, qy0, qy1, now_rel);
    rt.schedule_band_disp(qy0, qy1);
    return;
  }

#if LATTER_HAS_BATTERY
  if (rs.nav.qa_hib_drag_armed) {
    rs.nav.qa_hib_drag_armed = false;
    if (rs.nav.qa_hib_slide_q8 >= 210U) {
      rs.nav.clear_quick_actions();
      latter_runtime().start_instant_hibernation(HibernateReason::KEY);
      return;
    }
    if (rs.nav.qa_hib_slide_q8 > 0U) {
      rs.nav.qa_hib_release_q8 = rs.nav.qa_hib_slide_q8;
      rs.nav.qa_hib_slide_q8 = 0U;
      rs.nav.qa_hib_release_ms = (now_rel != 0U) ? now_rel : 1U;
      if (rs.nav.display_power_state == 0) {
        latter_runtime().ensure_ui_anim_poller();
      }
      mark_dirty_full();
      rt.schedule_disp();
      return;
    }
    return;
  }
#endif

  if (!gest.swipe_committed && start_slider != nullptr &&
      gest.axis_lock == GestureAxisLock::Slider) {
    if (start_slider->widget_id == WidgetId::QUICK_BRI_SLIDER) {
      const auto bri = resolve_active_brightness_target(
          prefs, weather_state().sun_state, rt.time_valid,
          rt.time_valid ? rt.time_hour : 12,
          area_ctx_state().area_ambient_pct, rs.nav.ambient_bri_override_pct);
      const bool entering_override = (bri.kind == ActiveBrightnessTargetKind::AMBIENT);
      const int next_pct = std::clamp(
          1 + static_cast<int>(std::lround(start_slider->norm_x(tp.x) * 99.0f)), 1, 100);
      if (bri.kind == ActiveBrightnessTargetKind::AMBIENT ||
          bri.kind == ActiveBrightnessTargetKind::AMBIENT_OVERRIDE) {
        rs.nav.ambient_bri_override_pct = static_cast<int8_t>(next_pct);
      } else {
        const PrefKey pk = TouchGestureEngine::brightness_pref_key_for_kind_(bri.kind);
        rt.set_num_val(pk, static_cast<float>(next_pct), /*force_emit=*/true);
      }
      rt.sync_display_brightness();
      if (entering_override) {
        rt.schedule_disp();
      } else {
        int qy0 = 0, qy1 = SCREEN_H - 1;
        quick_actions_row_dirty_band(kQuickActionsBriRowIdx, qy0, qy1, now_rel);
        rt.schedule_band_disp(qy0, qy1);
      }
      gest.tap_cancelled = true;
    }
  } else {
    (void)eng.try_commit_kinematic_swipe_(true, now_rel);
  }

  bool tap_valid =
      rs.nav.quick_actions_open && !gest.swipe_committed && !gest.tap_cancelled &&
      (gest.max_travel <= ly.tap_max());
  const HitRegion *roll_hit = nullptr;
  if (!tap_valid && rs.nav.quick_actions_open) {
    roll_hit = try_recover_thumb_roll_tap(rs, gest, tp.x, tp.y, now_rel, ly.tap_max(), false);
    tap_valid = (roll_hit != nullptr);
  }
  if (!tap_valid) return;

  const HitRegion *hit = roll_hit;
  if (hit == nullptr) {
    hit = frame_hits().hit_test(tp.x, tp.y, kHitTap);
    if (hit == nullptr) {
      hit = frame_hits().hit_test(gest.start_x, gest.start_y, kHitTap);
    }
  }
  const int tap_x = (roll_hit != nullptr)
                        ? std::clamp(tp.x, static_cast<int>(roll_hit->x0), static_cast<int>(roll_hit->x1))
                        : tp.x;
  const uint16_t wid = (hit != nullptr) ? hit->widget_id : WidgetId::NONE;
  const uint32_t tkey = make_tap_target_key(rs.nav.gui_page, wid, (hit != nullptr) ? hit->param : 0);

  if (wid == WidgetId::QUICK_VOL_TARGET_BTN &&
      touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    if (quick_actions_remote_vol_eligible(rs, media_state(), now_rel)) {
      rs.nav.qa_vol_force_local = !rs.nav.qa_vol_force_local;
      mark_dirty_full();
      rt.schedule_disp();
    }
  } else if (wid == WidgetId::QUICK_VOL_MUTE_BTN &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    auto &ms = media_state();
    if (quick_actions_controls_remote_volume(rs, ms, now_rel)) {
      if (music_has_mute_cap(ms)) {
        rs.music.note_opt_muted(ms, !ms.muted, now_rel);
        latter_core::emit_media_mute_toggle(TouchGestureEngine::resolve_music_speaker_entity_(rs));
      }
    } else {
      const int cur_vol = rt.speaker_vol_pct();
      if (cur_vol > 0) {
        rs.nav.pre_mute_volume_pct = static_cast<uint8_t>(std::clamp(cur_vol, 10, 100));
        rt.set_speaker_vol_pct(0);
      } else {
        const int restore_pct = std::clamp<int>(rs.nav.pre_mute_volume_pct, 10, 100);
        rt.set_speaker_vol_pct(restore_pct);
      }
    }
    int qy0 = 0, qy1 = SCREEN_H - 1;
    quick_actions_row_dirty_band(kQuickActionsVolRowIdx, qy0, qy1, now_rel);
    rt.schedule_band_disp(qy0, qy1);
  } else if (wid == WidgetId::QUICK_BRI_SLIDER &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
    const auto bri = resolve_active_brightness_target(
        prefs, weather_state().sun_state, rt.time_valid,
        rt.time_valid ? rt.time_hour : 12,
        area_ctx_state().area_ambient_pct, rs.nav.ambient_bri_override_pct);
    const bool entering_override = (bri.kind == ActiveBrightnessTargetKind::AMBIENT);
    const int next_pct = std::clamp(
        1 + static_cast<int>(std::lround(hit->norm_x(tap_x) * 99.0f)), 1, 100);
    if (bri.kind == ActiveBrightnessTargetKind::AMBIENT ||
        bri.kind == ActiveBrightnessTargetKind::AMBIENT_OVERRIDE) {
      rs.nav.ambient_bri_override_pct = static_cast<int8_t>(next_pct);
    } else {
      const PrefKey pk = TouchGestureEngine::brightness_pref_key_for_kind_(bri.kind);
      rt.set_num_val(pk, static_cast<float>(next_pct), /*force_emit=*/true);
    }
    rt.sync_display_brightness();
    if (entering_override) {
      rt.schedule_disp();
    } else {
      int qy0 = 0, qy1 = SCREEN_H - 1;
      quick_actions_row_dirty_band(kQuickActionsBriRowIdx, qy0, qy1, now_rel);
      rt.schedule_band_disp(qy0, qy1);
    }
  } else if (wid == WidgetId::QUICK_BEDTIME_TOGGLE &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    rs.nav.ambient_bri_override_pct = -1;
    rt.sw_toggle(PrefKey::BEDTIME_ACTIVE);
    rt.schedule_disp();
  } else if (wid == WidgetId::QUICK_DND_TOGGLE &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    rt.sw_toggle(PrefKey::DO_NOT_DISTURB);
    rt.schedule_disp();
  } else if (wid == WidgetId::QUICK_ASSIST_BTN &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    rs.nav.clear_quick_actions();
    latter_runtime().start_va();
    mark_dirty_full();
    rt.schedule_disp();
  } else if (wid == WidgetId::QUICK_SCREEN_OFF_BTN &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    rs.nav.clear_quick_actions();
    latter_runtime().turn_screen_off();
  } else if (wid == WidgetId::QUICK_SCREENSAVER_BTN &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    rs.nav.clear_quick_actions();
    latter_runtime().enter_screensaver(true, false);
  } else if (wid == WidgetId::BACK_BUTTON &&
             touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
    rs.nav.clear_quick_actions();
    if (is_camera_view_active(rs) || (rs.alert.active && rs.cameras.doorbell_live_popup_active)) {
      latter_runtime().sync_camera_stream();
    }
    mark_dirty_full();
    rt.schedule_disp();
  }
}

void TouchGestureEngine::handle_down_alert_overlay_(TouchGestureEngine &eng, int tx, int ty, uint32_t now_ms) {
  auto &rs = runtime_state();
  auto &rt = eng.rt_;
  touch_gesture().active = false;
  last_screen_wake_ms() = now_ms;
  const HitRegion *n_hit = frame_hits().hit_test(tx, ty, kHitTap);
  const uint16_t nwid = (n_hit != nullptr) ? n_hit->widget_id : WidgetId::NONE;
  const bool is_cam_notif = !rs.alert.camera_url.empty() || !rs.alert.camera_entity.empty();

  if (is_cam_notif && rs.cameras.doorbell_live_popup_active) {
    const auto &ic = intercom_call_state();
    const bool db_busy = ic.is_busy() && ic.is_doorbell();
    const bool db_twoway = (db_busy && !ic.is_listen_only()) || cam_call_active();
    const bool db_listen = (db_busy && ic.is_listen_only()) || cam_listen_active();
    if (nwid == WidgetId::NOTIF_ANSWER_BTN) {
      if (!touch_router().allow_tap(
              now_ms, TOUCH_DEBOUNCE_BUTTON, make_tap_target_key(PageId::HOME, nwid, 0))) {
        return;
      }
      if (db_twoway || db_listen) {
        latter_runtime().intercom_hangup_call(now_ms);
      } else {
        latter_runtime().intercom_call_doorbell(/*listen_only=*/true, now_ms);
      }
      latter_runtime().sync_camera_stream();
      mark_dirty_full();
      rt.schedule_disp();
      return;
    }
    if (nwid == WidgetId::NOTIF_TALK_BTN) {
      if (!touch_router().allow_tap(
              now_ms, TOUCH_DEBOUNCE_BUTTON, make_tap_target_key(PageId::HOME, nwid, 0))) {
        return;
      }
      if (!db_twoway) {
        latter_runtime().intercom_call_doorbell(/*listen_only=*/false, now_ms);
      } else if (ic.is_full_duplex()) {
        latter_runtime().intercom_toggle_mute(now_ms);
      } else {
        latter_runtime().intercom_set_ptt(!ic.talking, now_ms);
      }
      latter_runtime().sync_camera_stream();
      mark_dirty_full();
      rt.schedule_disp();
      return;
    }
    auto handoff_alert_to_cameras = [&]() {
      auto &ab = rs.alert;
      if (ab.active || ab.active_alert_id > 0) {
        const uint32_t age_ms = (ab.start_ms != 0U) ? monotonic_elapsed_ms(now_ms, ab.start_ms) : 0U;
        LATTER_PROF_LOGI("[PROF:ALERT] event=NOTIFY_HANDOFF id=%d wid=%u age=%lums queued=%d",
                         ab.active_alert_id, static_cast<unsigned>(nwid),
                         static_cast<unsigned long>(age_ms), ab.queued_count());
      }
      ab.active = false;
      ab.active_alert_id = 0;
      ab.queue.clear();
      ab.priority = "normal";
      ab.priority_level = AlertPriority::Normal;
      ab.camera_url.clear();
      ab.camera_entity.clear();
      rs.cameras.doorbell_live_popup_active = false;
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      ui_bridge().release_camera_snapshot_art();
    };
    if (nwid == WidgetId::NOTIF_REPLY_BTN) {
      if (!touch_router().allow_tap(
              now_ms, TOUCH_DEBOUNCE_BUTTON, make_tap_target_key(PageId::HOME, nwid, 0))) {
        return;
      }
      const std::string focus_ent = rs.alert.camera_entity;
      handoff_alert_to_cameras();
      leave_active_app(rs, rt, now_ms, PageId::CAMERAS);
      latter_runtime().sync_audio_hw(kHwHintNone);
      enter_cameras_app(CamerasTab::SINGLE, focus_ent, false, rs, rt, now_ms);
      rs.cameras.quick_reply_open = true;
      rs.cameras.quick_reply_page = 0;
      latter_runtime().sync_camera_stream();
      mark_dirty_full();
      rt.schedule_disp();
      return;
    }
    if (nwid == WidgetId::NOTIF_UNLOCK_BTN) {
      eng.gate_or_dispatch_doorbell_unlock(now_ms);
      return;
    }
    if (nwid == WidgetId::NOTIF_EXPAND_BTN || nwid == WidgetId::NOTIF_VIEW_BTN) {
      if (nwid == WidgetId::NOTIF_EXPAND_BTN && n_hit != nullptr && n_hit->param == 1 &&
          alert_dismiss_grace_active(now_ms, rs.alert.start_ms)) {
        return;
      }
      if (!touch_router().allow_tap(
              now_ms, TOUCH_DEBOUNCE_BUTTON, make_tap_target_key(PageId::HOME, nwid, 0))) {
        return;
      }
      const std::string focus_ent = rs.alert.camera_entity;
      handoff_alert_to_cameras();
      leave_active_app(rs, rt, now_ms, PageId::CAMERAS);
      latter_runtime().sync_audio_hw(kHwHintNone);
      enter_cameras_app(CamerasTab::SINGLE, focus_ent, false, rs, rt, now_ms);
      mark_dirty_full();
      rt.schedule_disp();
      return;
    }
    if (nwid == WidgetId::NOTIF_DISMISS_BTN) {
      if (alert_dismiss_grace_active(now_ms, rs.alert.start_ms)) return;
      rs.cameras.doorbell_live_popup_active = false;
      if (intercom_call_busy()) {
        latter_runtime().intercom_hangup_call(now_ms);
      }
      latter_runtime().stop_camera_stream();
      latter_runtime().dismiss_notification(now_ms, AlertDismissReason::Touch);
    }
    return;
  }

  if (is_cam_notif) {
    if (nwid == WidgetId::NOTIF_ANSWER_BTN || nwid == WidgetId::NOTIF_VIEW_BTN) {
      if (!touch_router().allow_tap(
              now_ms, TOUCH_DEBOUNCE_BUTTON, make_tap_target_key(PageId::HOME, nwid, 0))) {
        return;
      }
      const std::string focus_ent = rs.alert.camera_entity;
      const bool want_listen = (nwid == WidgetId::NOTIF_ANSWER_BTN);
      auto &ab = rs.alert;
      if (ab.active || ab.active_alert_id > 0) {
        const uint32_t age_ms = (ab.start_ms != 0U) ? monotonic_elapsed_ms(now_ms, ab.start_ms) : 0U;
        LATTER_PROF_LOGI("[PROF:ALERT] event=NOTIFY_HANDOFF id=%d wid=%u age=%lums queued=%d",
                         ab.active_alert_id, static_cast<unsigned>(nwid),
                         static_cast<unsigned long>(age_ms), ab.queued_count());
      }
      ab.active = false;
      ab.active_alert_id = 0;
      ab.queue.clear();
      ab.priority = "normal";
      ab.priority_level = AlertPriority::Normal;
      ab.camera_url.clear();
      ab.camera_entity.clear();
      rs.cameras.doorbell_live_popup_active = false;
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      ui_bridge().release_camera_snapshot_art();
      leave_active_app(rs, rt, now_ms, PageId::CAMERAS);
      latter_runtime().sync_audio_hw(kHwHintNone);
      enter_cameras_app(CamerasTab::SINGLE, focus_ent, want_listen, rs, rt, now_ms);
      mark_dirty_full();
      rt.schedule_disp();
      return;
    }
    // Match Path A: camera/doorbell popups require an explicit Dismiss pill tap (with post-arrival
    // grace) so stray bezel / PA-EMI contacts cannot silently swallow an incoming doorbell alert.
    if (nwid == WidgetId::NOTIF_DISMISS_BTN &&
        !alert_dismiss_grace_active(now_ms, rs.alert.start_ms)) {
      rs.cameras.doorbell_live_popup_active = false;
      latter_runtime().stop_camera_stream();
      latter_runtime().dismiss_notification(now_ms, AlertDismissReason::Touch);
    }
    return;
  }
  if (alert_dismiss_grace_active(now_ms, rs.alert.start_ms)) return;
  rs.cameras.doorbell_live_popup_active = false;
  latter_runtime().stop_camera_stream();
  latter_runtime().dismiss_notification(now_ms, AlertDismissReason::Touch);
}

bool TouchGestureEngine::handle_tap_nav_and_takeovers_(
    int /*tx*/, int /*ty*/, uint32_t now_rel, const HitRegion *hit, uint16_t wid) {
  auto &rs = runtime_state();
  const uint32_t tkey = make_tap_target_key(rs.nav.gui_page, wid, (hit != nullptr) ? hit->param : 0);

  if (shortcut_confirm_state().open) {
    auto &sc = shortcut_confirm_state();
    if ((wid == WidgetId::CONFIRM_CANCEL || wid == WidgetId::BACK_BUTTON || wid == WidgetId::NONE) &&
        touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      sc.clear();
      mark_dirty_full();
      rt_.schedule_disp();
    } else if (wid == WidgetId::CONFIRM_ACCEPT &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      const std::string ent_id = sc.entity_id;
      const std::string act = sc.action;
      const std::string lbl = sc.line1;
      sc.clear();
      if (!ent_id.empty() && !act.empty()) {
        latter_core::emit_shortcut_action(ent_id, act);
        TouchGestureEngine::apply_optimistic_shortcut_feedback_(ent_id, act, lbl, rs, now_rel);
      }
      mark_dirty_full();
      rt_.schedule_disp();
    }
    return true;
  }

  if (rs.nav.gui_page == PageId::HOME && rs.nav.home_subpage == 0 &&
      (wid == WidgetId::MODE_BAR_LEFT || wid == WidgetId::MODE_BAR_RIGHT)) {
    if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
      ShortcutItem *dock_items = dock_items_scratch();
      const int dock_cnt = collect_effective_dock_items(dock_items, kMaxEffectiveDockItems);
      const int dock_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
      const int total_pages = std::max(1, (dock_cnt + dock_cap - 1) / dock_cap);
      const int next_pg = std::clamp(
          home_dock_page() + ((wid == WidgetId::MODE_BAR_RIGHT) ? 1 : -1), 0, total_pages - 1);
      if (next_pg != home_dock_page()) {
        home_dock_page() = next_pg;
        mark_dirty_band(dock_dirty_band_y0(), SCREEN_H - 1);
        rt_.schedule_disp();
      }
    }
    return true;
  }

  if (rs.nav.gui_page == PageId::HOME && rs.nav.home_subpage == 0 &&
      wid >= WidgetId::DOCK_SLOT_BASE && wid < WidgetId::DOCK_SLOT_BASE + kMaxDockSlots) {
    if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      ShortcutItem *dock_items = dock_items_scratch();
      const int dock_cnt = collect_effective_dock_items(dock_items, kMaxEffectiveDockItems);
      if (hit != nullptr && hit->param >= 0 && hit->param < dock_cnt) {
        const ShortcutItem chosen = dock_items[hit->param];
        TouchGestureEngine::activate_shortcut_item_(chosen, ShortcutOrigin::HOME_DOCK, rs, rt_, now_rel);
      }
    }
    return true;
  }

  return false;
}

}  // namespace latter_ui
