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

inline void schedule_qa_row_dirty(int row_idx, const UiTouchRuntime &rt,
                                  uint32_t now_ms, bool from_render_frame = false) {
  int qy0 = 0, qy1 = SCREEN_H - 1;
  quick_actions_row_dirty_band(row_idx, qy0, qy1, now_ms);
  if (from_render_frame) {
    mark_dirty_band(qy0, qy1);
  } else {
    rt.schedule_band_disp(qy0, qy1);
  }
}

}  // namespace

namespace touch_detail {

void leave_active_app(DeviceRuntimeState &rs,
                      const UiTouchRuntime &rt,
                      uint32_t now_ms,
                      int next_page,
                      bool force_stop_intercom) {
  const int prev_page = rs.nav.gui_page;
  if (prev_page != next_page && is_valid_page_id(prev_page)) {
    app_module(prev_page).on_exit(now_ms);
  }
  if (rs.nav.active_game > 0 && next_page != PageId::GAMES) {
    games_app_module().on_exit(now_ms);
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
  shortcut_confirm_state().clear();
  rs.nav.clear_quick_actions();
  home_dock_page() = 0;
  sync_tracked_active_page(next_page);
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
  schedule_qa_row_dirty(kQuickActionsVolRowIdx, rt, now_ms, from_render_frame);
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

  open_system_mode(settings_route_mode(route_id));
}

void TouchGestureEngine::launch_dock_app_(int chosen_app, DeviceRuntimeState &rs, const UiTouchRuntime &rt, uint32_t now_ms) {
  if (!can_launch_app_module(chosen_app)) {
    return;
  }
  if (chosen_app == PageId::SYSTEM) {
    TouchGestureEngine::enter_settings_route_(RouteId::SETTINGS_ROOT, ShortcutOrigin::NONE, rs, rt, now_ms);
    return;
  }
  rs.nav.shortcut_origin = ShortcutOrigin::NONE;
  leave_active_app(rs, rt, now_ms, chosen_app);
  rs.nav.gui_page = chosen_app;
  rs.nav.home_subpage = 0;
  rs.nav.tools_subpage = 0;
  rs.nav.remote_subpage = 0;
  rs.nav.active_game = 0;
  app_module(chosen_app).on_enter(now_ms);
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

namespace {

enum class ShortcutNavKind : uint8_t {
  DockApp = 0,
  Clock,
  CamerasTab,
  HomeHubTab,
  AreaPicker,
  AreaDomain,
  MusicSub,
  RemoteDevices,
  ToolsSub,
  Game,
  SettingsRoot,
  SettingsSub,
};

struct ShortcutRouteDesc {
  RouteId route;
  ShortcutNavKind kind;
  int8_t page_id;
  int8_t sub;
};

static constexpr const char *kShortcutAreaDomains[8] = {
    "pinned", "scene", "light", "cover", "fan", "switch", "climate", "media",
};

static constexpr ShortcutRouteDesc kShortcutRouteTable[] = {
    {RouteId::APP_PINNED,         ShortcutNavKind::DockApp,      PageId::PINNED,   -1},
    {RouteId::APP_MUSIC,          ShortcutNavKind::DockApp,      PageId::MUSIC,    -1},
    {RouteId::APP_HOME_HUB,       ShortcutNavKind::DockApp,      PageId::HOME_HUB, -1},
    {RouteId::APP_AREA,           ShortcutNavKind::DockApp,      PageId::AREA,     -1},
    {RouteId::APP_TOOLS,          ShortcutNavKind::DockApp,      PageId::TOOLS,    -1},
    {RouteId::APP_GAMES,          ShortcutNavKind::DockApp,      PageId::GAMES,    -1},
    {RouteId::APP_CAMERAS,        ShortcutNavKind::DockApp,      PageId::CAMERAS,  -1},
    {RouteId::APP_REMOTE,         ShortcutNavKind::DockApp,      PageId::REMOTE,   -1},
    {RouteId::APP_CLOCK,          ShortcutNavKind::Clock,        PageId::CLOCK,     0},
    {RouteId::APP_WEATHER,        ShortcutNavKind::DockApp,      PageId::WEATHER,   0},
    {RouteId::WEATHER_CURRENT,    ShortcutNavKind::DockApp,      PageId::WEATHER,   0},
    {RouteId::WEATHER_FORECAST,   ShortcutNavKind::DockApp,      PageId::WEATHER,   1},
    {RouteId::WEATHER_SUN,        ShortcutNavKind::DockApp,      PageId::WEATHER,   2},
    {RouteId::WEATHER_MOON,       ShortcutNavKind::DockApp,      PageId::WEATHER,   3},
    {RouteId::APP_TIME,           ShortcutNavKind::DockApp,      PageId::TIME,      TimeSubpage::CLOCK},
    {RouteId::TIME_CLOCK,         ShortcutNavKind::DockApp,      PageId::TIME,      TimeSubpage::CLOCK},
    {RouteId::TIME_TIMERS,        ShortcutNavKind::DockApp,      PageId::TIME,      TimeSubpage::TIMERS},
    {RouteId::TIME_ALARMS,        ShortcutNavKind::DockApp,      PageId::TIME,      TimeSubpage::ALARMS},
    {RouteId::TIME_STOPWATCH,     ShortcutNavKind::DockApp,      PageId::TIME,      TimeSubpage::STOPWATCH},
    {RouteId::APP_CALENDAR,       ShortcutNavKind::DockApp,      PageId::CALENDAR, -1},
    {RouteId::CALENDAR_OVERVIEW,  ShortcutNavKind::DockApp,      PageId::CALENDAR,  CalendarSubpage::OVERVIEW},
    {RouteId::CALENDAR_DAY,       ShortcutNavKind::DockApp,      PageId::CALENDAR,  CalendarSubpage::DAY},
    {RouteId::CALENDAR_WEEK,      ShortcutNavKind::DockApp,      PageId::CALENDAR,  CalendarSubpage::WEEK},
    {RouteId::CALENDAR_MONTH,     ShortcutNavKind::DockApp,      PageId::CALENDAR,  CalendarSubpage::MONTH},
    {RouteId::CAMERAS_GRID,       ShortcutNavKind::CamerasTab,   PageId::CAMERAS,   CamerasTab::GRID},
    {RouteId::CAMERAS_SINGLE,     ShortcutNavKind::CamerasTab,   PageId::CAMERAS,   CamerasTab::SINGLE},
    {RouteId::CAMERAS_CAROUSEL,   ShortcutNavKind::CamerasTab,   PageId::CAMERAS,   CamerasTab::CAROUSEL},
    {RouteId::CAMERAS_PINNED,     ShortcutNavKind::CamerasTab,   PageId::CAMERAS,   CamerasTab::PINNED},
    {RouteId::HOME_HUB_ALARM,     ShortcutNavKind::HomeHubTab,   PageId::HOME_HUB,  HomeHubTab::ALARM},
    {RouteId::HOME_HUB_INTERCOM,  ShortcutNavKind::HomeHubTab,   PageId::HOME_HUB,  HomeHubTab::INTERCOM},
    {RouteId::HOME_HUB_THERMOSTAT,ShortcutNavKind::HomeHubTab,   PageId::HOME_HUB,  HomeHubTab::THERMOSTAT},
    {RouteId::HOME_HUB_ENTRY,     ShortcutNavKind::HomeHubTab,   PageId::HOME_HUB,  HomeHubTab::ENTRY},
    {RouteId::HOME_HUB_VACUUM,    ShortcutNavKind::HomeHubTab,   PageId::HOME_HUB,  HomeHubTab::VACUUM},
    {RouteId::AREA_PICKER,        ShortcutNavKind::AreaPicker,   PageId::AREA,      0},
    {RouteId::AREA_PINNED,        ShortcutNavKind::AreaDomain,   PageId::AREA,      0},
    {RouteId::AREA_SCENE,         ShortcutNavKind::AreaDomain,   PageId::AREA,      1},
    {RouteId::AREA_LIGHT,         ShortcutNavKind::AreaDomain,   PageId::AREA,      2},
    {RouteId::AREA_COVER,         ShortcutNavKind::AreaDomain,   PageId::AREA,      3},
    {RouteId::AREA_FAN,           ShortcutNavKind::AreaDomain,   PageId::AREA,      4},
    {RouteId::AREA_SWITCH,        ShortcutNavKind::AreaDomain,   PageId::AREA,      5},
    {RouteId::AREA_CLIMATE,       ShortcutNavKind::AreaDomain,   PageId::AREA,      6},
    {RouteId::AREA_MEDIA,         ShortcutNavKind::AreaDomain,   PageId::AREA,      7},
    {RouteId::MUSIC_SPEAKERS,     ShortcutNavKind::MusicSub,     PageId::MUSIC,     0},
    {RouteId::MUSIC_LIBRARY,      ShortcutNavKind::MusicSub,     PageId::MUSIC,     1},
    {RouteId::MUSIC_LYRICS,       ShortcutNavKind::MusicSub,     PageId::MUSIC,     2},
    {RouteId::MUSIC_FAVORITES,    ShortcutNavKind::MusicSub,     PageId::MUSIC,     3},
    {RouteId::MUSIC_PLAYLISTS,    ShortcutNavKind::MusicSub,     PageId::MUSIC,     4},
    {RouteId::MUSIC_QUEUE,        ShortcutNavKind::MusicSub,     PageId::MUSIC,     5},
    {RouteId::MUSIC_ALBUM_TRACKS, ShortcutNavKind::MusicSub,     PageId::MUSIC,     6},
    {RouteId::MUSIC_INFO,         ShortcutNavKind::MusicSub,     PageId::MUSIC,     7},
    {RouteId::REMOTE_DEVICES,     ShortcutNavKind::RemoteDevices,PageId::REMOTE,    1},
    {RouteId::TOOLS_STOPWATCH,    ShortcutNavKind::ToolsSub,     PageId::TOOLS,     ToolsSubpage::STOPWATCH},
    {RouteId::TOOLS_LEVEL,        ShortcutNavKind::ToolsSub,     PageId::TOOLS,     ToolsSubpage::LEVEL},
    {RouteId::TOOLS_FLASHLIGHT,   ShortcutNavKind::ToolsSub,     PageId::TOOLS,     ToolsSubpage::FLASHLIGHT},
    {RouteId::TOOLS_CALCULATOR,   ShortcutNavKind::ToolsSub,     PageId::TOOLS,     ToolsSubpage::CALCULATOR},
    {RouteId::TOOLS_DICE,         ShortcutNavKind::ToolsSub,     PageId::TOOLS,     ToolsSubpage::DICE},
    {RouteId::TOOLS_COIN_FLIP,    ShortcutNavKind::ToolsSub,     PageId::TOOLS,     ToolsSubpage::COIN_FLIP},
    {RouteId::GAMES_MARBLES,      ShortcutNavKind::Game,         PageId::GAMES,     GameId::MARBLES},
    {RouteId::GAMES_ARCHERY,      ShortcutNavKind::Game,         PageId::GAMES,     GameId::ARCHERY},
    {RouteId::GAMES_BRICKS,       ShortcutNavKind::Game,         PageId::GAMES,     GameId::BRICKS},
    {RouteId::GAMES_BLOCKS,       ShortcutNavKind::Game,         PageId::GAMES,     GameId::BLOCKS},
    {RouteId::GAMES_DROP_FOUR,    ShortcutNavKind::Game,         PageId::GAMES,     GameId::DROP_FOUR},
    {RouteId::SETTINGS_ROOT,      ShortcutNavKind::SettingsRoot, PageId::SYSTEM,    0},
};

}  // namespace

void TouchGestureEngine::launch_shortcut_route_(RouteId route_id, ShortcutOrigin origin,
                                                DeviceRuntimeState &rs, const UiTouchRuntime &rt,
                                                uint32_t now_ms) {
  if (!is_route_supported_on_board(route_id)) return;
  const int saved_pinned_pg = rs.nav.pinned_menu_page;
  const int saved_pinned_ret_pg = rs.nav.pinned_return_page;
  if (route_id >= RouteId::SETTINGS_DISPLAY && route_id <= RouteId::SETTINGS_INFO) {
    shortcut_confirm_state().clear();
    rs.nav.clear_quick_actions();
    rs.nav.shortcut_origin_pinned_page = saved_pinned_pg;
    TouchGestureEngine::enter_settings_route_(route_id, origin, rs, rt, now_ms);
    return;
  }
  const ShortcutRouteDesc *desc = nullptr;
  for (const auto &entry : kShortcutRouteTable) {
    if (entry.route == route_id) {
      desc = &entry;
      break;
    }
  }
  if (desc == nullptr) return;

  shortcut_confirm_state().clear();
  rs.nav.clear_quick_actions();
  auto save_origin = [&]() {
    rs.nav.shortcut_origin = origin;
    rs.nav.shortcut_origin_pinned_page = saved_pinned_pg;
    rs.nav.shortcut_origin_pinned_return_page = saved_pinned_ret_pg;
  };
  auto finish_redraw = [&]() {
    mark_dirty_full();
    rt.schedule_disp();
  };

  switch (desc->kind) {
    case ShortcutNavKind::DockApp:
      if (desc->page_id == PageId::REMOTE && !has_effective_remote_available()) return;
      TouchGestureEngine::launch_dock_app_(desc->page_id, rs, rt, now_ms);
      if (desc->page_id == PageId::WEATHER && desc->sub >= 0) {
        rs.nav.sky_weather_subpage = desc->sub;
        snap_mode_bar_entry(0, rs.nav.sky_weather_subpage);
      } else if (desc->page_id == PageId::TIME && desc->sub >= 0) {
        rs.nav.time_subpage = desc->sub;
        snap_mode_bar_entry(0, rs.nav.time_subpage);
      } else if (desc->page_id == PageId::CALENDAR) {
        if (desc->sub >= 0) rs.cal.subpage = static_cast<uint8_t>(desc->sub);
        snap_mode_bar_entry(0, rs.cal.subpage);
      }
      return;

    case ShortcutNavKind::Clock:
      leave_active_app(rs, rt, now_ms, PageId::CLOCK);
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      rs.nav.gui_page = PageId::CLOCK;
      rs.nav.home_subpage = 0;
      finish_redraw();
      return;

    case ShortcutNavKind::CamerasTab:
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      leave_active_app(rs, rt, now_ms, PageId::CAMERAS);
      enter_cameras_app(desc->sub, "", false, rs, rt, now_ms);
      finish_redraw();
      return;

    case ShortcutNavKind::HomeHubTab:
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      enter_home_hub_tab(desc->sub, rs, rt, now_ms);
      finish_redraw();
      return;

    case ShortcutNavKind::AreaPicker:
      leave_active_app(rs, rt, now_ms, PageId::AREA);
      save_origin();
      rs.nav.gui_page = PageId::AREA;
      rs.nav.home_subpage = 0;
      rs.nav.area_subpage = AreaSubpage::PICKER;
      rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) = 1;
      fetch_area_list_browse();
      finish_redraw();
      return;

    case ShortcutNavKind::AreaDomain: {
      leave_active_app(rs, rt, now_ms, PageId::AREA);
      rs.nav.shortcut_origin = ShortcutOrigin::NONE;
      rs.nav.gui_page = PageId::AREA;
      rs.nav.home_subpage = 0;
      const char *dom = kShortcutAreaDomains[std::clamp<int>(desc->sub, 0, 7)];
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
      if (area_ctx_state().area_id.empty()) {
        rs.nav.area_subpage = AreaSubpage::PICKER;
        rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) = 1;
        fetch_area_list_browse();
      } else {
        rs.nav.area_subpage = AreaSubpage::OVERVIEW;
        rs.area.browse_mode = "entities";
        rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
        fetch_area_entities_browse();
      }
      finish_redraw();
      return;
    }

    case ShortcutNavKind::MusicSub:
      TouchGestureEngine::launch_dock_app_(PageId::MUSIC, rs, rt, now_ms);
      save_origin();
      rs.music.direct_nav = true;
      rs.slot_page_for(latter_rpc::SlotChannel::MUSIC) = 1;
      rs.slot_total_pages_for(latter_rpc::SlotChannel::MUSIC) = 1;
      if (desc->sub == 3 || desc->sub == 4) {
        rs.music.apply_route(route_id, layout().dock_slot_count);
        reset_music_loading_slots(rs, "Loading...");
        fetch_music_browse_for_current_view(rs, now_ms);
      } else if (desc->sub >= 5 && desc->sub <= 7) {
        static constexpr MusicDrilldown kTrackDrills[3] = {
            MusicDrilldown::TRACK_QUEUE,
            MusicDrilldown::TRACK_ALBUM,
            MusicDrilldown::TRACK_INFO,
        };
        enter_music_drilldown(MusicView::TRACK, kTrackDrills[desc->sub - 5], now_ms);
      } else {
        const MusicView mv = (desc->sub == 0) ? MusicView::SPEAKERS
                                              : ((desc->sub == 2) ? MusicView::LYRICS : MusicView::LIBRARY);
        activate_music_peer_tab(mv, now_ms, /*immediate_fetch=*/true);
      }
      mode_bar_anim().snap(rs.music.mode_bar_win_start,
                           mode_bar_slot_for_music_view(rs.music.view, layout().dock_slot_count));
      finish_redraw();
      return;

    case ShortcutNavKind::RemoteDevices:
      if (!has_effective_remote_available()) return;
      TouchGestureEngine::launch_dock_app_(PageId::REMOTE, rs, rt, now_ms);
      save_origin();
      rs.nav.remote_subpage = 1;
      remote_control_page() = 0;
      finish_redraw();
      return;

    case ShortcutNavKind::ToolsSub:
      TouchGestureEngine::launch_dock_app_(PageId::TOOLS, rs, rt, now_ms);
      save_origin();
      rs.nav.tools_subpage = desc->sub;
      if (desc->sub == ToolsSubpage::FLASHLIGHT) rt.sync_display_brightness();
      else if (desc->sub == ToolsSubpage::CALCULATOR) reset_calculator_state();
      rt.apply_power_policy();
      finish_redraw();
      return;

    case ShortcutNavKind::Game: {
      if (!game_supported_for_imu(desc->sub, LATTER_HAS_IMU != 0)) return;
      TouchGestureEngine::launch_dock_app_(PageId::GAMES, rs, rt, now_ms);
      save_origin();
      int enabled_ids[kMaxGamesLauncherItems]{};
      const int game_cnt = collect_enabled_games(enabled_ids, persisted_prefs());
      int matched_slot = 0;
      for (int i = 0; i < game_cnt; ++i) {
        if (enabled_ids[i] == desc->sub) { matched_slot = i; break; }
      }
      rs.nav.game_carousel_idx = matched_slot;
      rs.nav.active_game = desc->sub;
      game_input().clear();
      audio_arbitrator().cancel_media_idle_debounce();
      if (rt.local_mp_playing) {
        latter_runtime().music_op(latter_core::MusicRuntimeOp::PauseLocal);
        audio_arbitrator().cancel_media_idle_debounce();
      }
      finish_redraw();
      return;
    }

    case ShortcutNavKind::SettingsRoot:
    default:
      rs.nav.shortcut_origin_pinned_page = saved_pinned_pg;
      rs.nav.shortcut_origin_pinned_return_page = saved_pinned_ret_pg;
      TouchGestureEngine::enter_settings_route_(RouteId::SETTINGS_ROOT, ShortcutOrigin::NONE, rs, rt, now_ms);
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
  if (anchor == PageId::HOME || anchor == PageId::CLOCK ||
      (anchor == PageId::REMOTE && !has_effective_remote_available())) {
    rs.nav.gui_page = (anchor == PageId::REMOTE)
                          ? (prefs.home_screen_enabled ? PageId::HOME : PageId::CLOCK)
                          : anchor;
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
    const uint16_t twid = (t_hit != nullptr) ? t_hit->widget_id : WidgetId::NONE;
    auto dismiss_ringing = [&](bool apply_pwr) {
      (void)latter_core::handle_device_cmd_dismiss_ringing(now_ms);
      last_screen_wake_ms() = now_ms;
      latter_runtime().sound_op(latter_core::SoundRuntimeOp::StopAlarm);
      rt.sync_display_brightness();
      if (apply_pwr) rt.apply_power_policy();
      mark_dirty_full();
      rt.schedule_disp();
    };
    if (rs.alarms.find_my_active) {
      dismiss_ringing(false);
    } else if (rs.alarms.ringing) {
      if (twid == WidgetId::ALERT_SNOOZE_BTN) {
        (void)latter_core::timer_alarm_controller().snooze_active_alarm(
            rt.time_epoch > 0, rt.time_epoch, now_ms);
        latter_core::check_and_emit_timer_alarm_state(now_ms);
        last_screen_wake_ms() = now_ms;
        latter_runtime().sound_op(latter_core::SoundRuntimeOp::StopAlarm);
        mark_dirty_full();
        rt.schedule_disp();
      } else if (twid == WidgetId::ALERT_DISMISS_BTN) {
        dismiss_ringing(false);
      }
    } else if (rs.timers.ringing && twid == WidgetId::ALERT_DISMISS_BTN) {
      dismiss_ringing(true);
    }
    return true;
  }

#if LATTER_HAS_SHOWCASE
  // Priority 1b: Showcase Silent Find My / Alarm Previews (zero audio; keep-awake stays armed)
  const bool sc_on = rs.showcase.is_active(now_ms);
  if (sc_on && (rs.showcase.silent_find_my || rs.showcase.silent_alarm)) {
    gest.active = false;
    const HitRegion *t_hit = frame_hits().hit_test(tx, ty, kHitTap);
    const uint16_t twid = (t_hit != nullptr) ? t_hit->widget_id : WidgetId::NONE;
    if (twid == WidgetId::ALERT_DISMISS_BTN ||
        (!rs.showcase.silent_find_my && twid == WidgetId::ALERT_SNOOZE_BTN)) {
      if (rs.showcase.silent_find_my) rs.showcase.silent_find_my = false;
      else rs.showcase.silent_alarm = false;
      last_screen_wake_ms() = now_ms;
      rt.apply_power_policy();
      mark_dirty_full();
      rt.schedule_disp();
    }
    return true;
  }
#endif

  // Priority 1b: Intercom Call Takeover (Device / Area Incoming, Outgoing, Active Call)
  if (intercom_call_takeover_active()) {
    gest.active = false;
    last_screen_wake_ms() = now_ms;
    const HitRegion *c_hit = frame_hits().hit_test(tx, ty, kHitTap);
    const uint16_t cwid = (c_hit != nullptr) ? c_hit->widget_id : WidgetId::NONE;
    const uint32_t tkey = make_tap_target_key(253, cwid, 0);
    if (cwid >= WidgetId::CALL_ANSWER_BTN && cwid <= WidgetId::CALL_PTT_BTN &&
        touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      static constexpr latter_core::IntercomRuntimeOp kCallOps[4] = {
          latter_core::IntercomRuntimeOp::Answer,
          latter_core::IntercomRuntimeOp::Decline,
          latter_core::IntercomRuntimeOp::Hangup,
          latter_core::IntercomRuntimeOp::ToggleMute,
      };
      if (cwid == WidgetId::CALL_PTT_BTN) {
        latter_runtime().intercom_op(
            latter_core::IntercomRuntimeOp::SetPtt, {}, !intercom_call_state().talking, now_ms);
      } else {
        latter_runtime().intercom_op(kCallOps[cwid - WidgetId::CALL_ANSWER_BTN], {}, false, now_ms);
      }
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
    latter_runtime().va_op(latter_core::VaRuntimeOp::Cancel);
    return true;
  }

#if LATTER_HAS_SHOWCASE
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
#endif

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
        schedule_qa_row_dirty(kQuickActionsVolRowIdx, rt, now_ms);
      }
    }
#if LATTER_HAS_BATTERY
    else if (qwid == WidgetId::NONE) {
      const HitRegion *sl_hit = frame_hits().hit_test(tx, ty, kHitHorizSlider);
      if (sl_hit != nullptr && sl_hit->widget_id == WidgetId::QUICK_HIBERNATE_BTN) {
        int thumb_r = 18, thumb_min_x = 0, thumb_max_x = 1;
        quick_actions_hib_thumb_span(*sl_hit, thumb_r, thumb_min_x, thumb_max_x);
        if (tx >= static_cast<int>(sl_hit->x0) - dp_px(4) &&
            tx <= thumb_min_x + thumb_r + dp_px(16)) {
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

  // Priority 7 (Compositor Priority 9b): Wi-Fi AP Captive-Portal Setup QR Takeover
  if (rs.nav.wifi_ap_active && !rs.nav.wifi_ap_setup_dismissed && rs.nav.display_power_state == 0) {
    gest.active = false;
    last_screen_wake_ms() = now_ms;
    const HitRegion *ap_hit = frame_hits().hit_test(tx, ty, kHitTap);
    if (ap_hit != nullptr && ap_hit->widget_id == WidgetId::WIFI_AP_DISMISS_BTN &&
        touch_router().allow_tap(
            now_ms, TOUCH_DEBOUNCE_BUTTON, make_tap_target_key(252, WidgetId::WIFI_AP_DISMISS_BTN, 0))) {
      rs.nav.wifi_ap_setup_dismissed = true;
      mark_dirty_full();
      rt.schedule_disp();
    }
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
    schedule_qa_row_dirty(kQuickActionsVolRowIdx, rt, now_rel);
    return;
  }

#if LATTER_HAS_BATTERY
  if (rs.nav.qa_hib_drag_armed) {
    rs.nav.qa_hib_drag_armed = false;
    if (rs.nav.qa_hib_slide_q8 >= 210U) {
      rs.nav.clear_quick_actions();
      latter_runtime().device_power_op(latter_core::DevicePowerOp::InstantHibernate, HibernateReason::KEY);
      return;
    }
    if (rs.nav.qa_hib_slide_q8 > 0U) {
      rs.nav.qa_hib_release_q8 = rs.nav.qa_hib_slide_q8;
      rs.nav.qa_hib_slide_q8 = 0U;
      rs.nav.qa_hib_release_ms = (now_rel != 0U) ? now_rel : 1U;
      if (rs.nav.display_power_state == 0) {
        latter_runtime().set_ui_anim_poller(true);
      }
      mark_dirty_full();
      rt.schedule_disp();
      return;
    }
    return;
  }
#endif

  auto apply_qa_bri_slider = [&](const HitRegion *sl, int x_pos) {
    if (commit_active_brightness_pct(rs, prefs, rt, *sl, x_pos)) {
      rt.schedule_disp();
    } else {
      schedule_qa_row_dirty(kQuickActionsBriRowIdx, rt, now_rel);
    }
  };

  if (!gest.swipe_committed && start_slider != nullptr &&
      gest.axis_lock == GestureAxisLock::Slider) {
    if (start_slider->widget_id == WidgetId::QUICK_BRI_SLIDER) {
      apply_qa_bri_slider(start_slider, tp.x);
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
    if (hit == nullptr) hit = frame_hits().hit_test(gest.start_x, gest.start_y, kHitTap);
  }
  if (hit == nullptr) return;
  const int tap_x = (roll_hit != nullptr)
                        ? std::clamp(tp.x, static_cast<int>(roll_hit->x0), static_cast<int>(roll_hit->x1))
                        : tp.x;
  const uint16_t wid = hit->widget_id;
  const uint32_t tkey = make_tap_target_key(rs.nav.gui_page, wid, hit->param);
  const uint32_t cd_ms = (wid == WidgetId::QUICK_BRI_SLIDER) ? TOUCH_DEBOUNCE_RAPID : TOUCH_DEBOUNCE_BUTTON;
  if (!touch_router().allow_tap(now_rel, cd_ms, tkey)) return;

  switch (wid) {
    case WidgetId::QUICK_VOL_TARGET_BTN:
      if (quick_actions_remote_vol_eligible(rs, media_state(), now_rel)) {
        rs.nav.qa_vol_force_local = !rs.nav.qa_vol_force_local;
        mark_dirty_full();
        rt.schedule_disp();
      }
      break;
    case WidgetId::QUICK_VOL_MUTE_BTN: {
      auto &ms = media_state();
      if (quick_actions_controls_remote_volume(rs, ms, now_rel)) {
        if (music_has_mute_cap(ms)) {
          rs.music.note_opt_muted(ms, !ms.muted, now_rel);
          latter_core::emit_media_mute_toggle(resolve_music_speaker_entity(rs));
        }
      } else {
        const int cur_vol = rt.speaker_vol_pct();
        if (cur_vol > 0) {
          rs.nav.pre_mute_volume_pct = static_cast<uint8_t>(std::clamp(cur_vol, 10, 100));
          rt.set_speaker_vol_pct(0);
        } else {
          rt.set_speaker_vol_pct(std::clamp<int>(rs.nav.pre_mute_volume_pct, 10, 100));
        }
      }
      schedule_qa_row_dirty(kQuickActionsVolRowIdx, rt, now_rel);
      break;
    }
    case WidgetId::QUICK_BRI_SLIDER:
      apply_qa_bri_slider(hit, tap_x);
      break;
    case WidgetId::QUICK_BEDTIME_TOGGLE:
      rs.nav.ambient_bri_override_pct = -1;
      rt.sw_toggle(PrefKey::BEDTIME_ACTIVE);
      rt.schedule_disp();
      break;
    case WidgetId::QUICK_DND_TOGGLE:
      rt.sw_toggle(PrefKey::DO_NOT_DISTURB);
      rt.schedule_disp();
      break;
    case WidgetId::QUICK_ASSIST_BTN:
      rs.nav.clear_quick_actions();
      latter_runtime().va_op(latter_core::VaRuntimeOp::Start);
      mark_dirty_full();
      rt.schedule_disp();
      break;
    case WidgetId::QUICK_SCREEN_OFF_BTN:
      rs.nav.clear_quick_actions();
      latter_runtime().turn_screen_off();
      break;
    case WidgetId::QUICK_SCREENSAVER_BTN:
      rs.nav.clear_quick_actions();
      latter_runtime().enter_screensaver(true, false);
      break;
    case WidgetId::BACK_BUTTON:
      rs.nav.clear_quick_actions();
      if (is_camera_view_active(rs) || (rs.alert.active && rs.cameras.doorbell_live_popup_active)) {
        latter_runtime().sync_camera_stream();
      }
      mark_dirty_full();
      rt.schedule_disp();
      break;
    default:
      break;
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
  auto handoff_alert_to_cameras = [&](bool want_listen, bool open_reply) {
    const std::string focus_ent = rs.alert.camera_entity;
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
    ui_bridge().trim_psram(latter_core::UiPsramTrimOp::ReleaseCameraSnapshotArt);
    leave_active_app(rs, rt, now_ms, PageId::CAMERAS);
    latter_runtime().sync_audio_hw(kHwHintNone);
    enter_cameras_app(CamerasTab::SINGLE, focus_ent, want_listen, rs, rt, now_ms);
    if (open_reply) {
      rs.cameras.quick_reply_open = true;
      rs.cameras.quick_reply_page = 0;
      latter_runtime().sync_camera_stream();
    }
    mark_dirty_full();
    rt.schedule_disp();
  };

  auto dismiss_alert_overlay = [&](bool hangup_call) {
    rs.cameras.doorbell_live_popup_active = false;
    if (hangup_call && intercom_call_busy()) {
      latter_runtime().intercom_op(latter_core::IntercomRuntimeOp::Hangup, {}, false, now_ms);
    }
    latter_runtime().stop_camera_stream();
    latter_runtime().dismiss_notification(now_ms, AlertDismissReason::Touch);
  };

  auto allow_alert_tap = [&]() {
    return touch_router().allow_tap(
        now_ms, TOUCH_DEBOUNCE_BUTTON, make_tap_target_key(PageId::HOME, nwid, 0));
  };

  if (is_cam_notif && rs.cameras.doorbell_live_popup_active) {
    const auto &ic = intercom_call_state();
    const bool db_busy = ic.is_busy() && ic.is_doorbell();
    const bool db_twoway = (db_busy && !ic.is_listen_only()) || cam_call_active();
    const bool db_listen = (db_busy && ic.is_listen_only()) || cam_listen_active();
    if (nwid == WidgetId::NOTIF_ANSWER_BTN || nwid == WidgetId::NOTIF_TALK_BTN) {
      if (!allow_alert_tap()) return;
      if (nwid == WidgetId::NOTIF_ANSWER_BTN) {
        const auto op = (db_twoway || db_listen) ? latter_core::IntercomRuntimeOp::Hangup
                                                 : latter_core::IntercomRuntimeOp::CallDoorbell;
        latter_runtime().intercom_op(op, {}, !(db_twoway || db_listen), now_ms);
      } else if (!db_twoway) {
        latter_runtime().intercom_op(latter_core::IntercomRuntimeOp::CallDoorbell, {}, false, now_ms);
      } else if (ic.is_full_duplex()) {
        latter_runtime().intercom_op(latter_core::IntercomRuntimeOp::ToggleMute, {}, false, now_ms);
      } else {
        latter_runtime().intercom_op(latter_core::IntercomRuntimeOp::SetPtt, {}, !ic.talking, now_ms);
      }
      latter_runtime().sync_camera_stream();
      mark_dirty_full();
      rt.schedule_disp();
      return;
    }
    if (nwid == WidgetId::NOTIF_REPLY_BTN) {
      if (allow_alert_tap()) handoff_alert_to_cameras(false, true);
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
      if (allow_alert_tap()) handoff_alert_to_cameras(false, false);
      return;
    }
    if (nwid == WidgetId::NOTIF_DISMISS_BTN &&
        !alert_dismiss_grace_active(now_ms, rs.alert.start_ms)) {
      dismiss_alert_overlay(true);
    }
    return;
  }

  if (is_cam_notif) {
    if (nwid == WidgetId::NOTIF_ANSWER_BTN || nwid == WidgetId::NOTIF_VIEW_BTN) {
      if (allow_alert_tap()) handoff_alert_to_cameras(nwid == WidgetId::NOTIF_ANSWER_BTN, false);
      return;
    }
    if (nwid == WidgetId::NOTIF_DISMISS_BTN &&
        !alert_dismiss_grace_active(now_ms, rs.alert.start_ms)) {
      dismiss_alert_overlay(false);
    }
    return;
  }
  if (!alert_dismiss_grace_active(now_ms, rs.alert.start_ms)) {
    dismiss_alert_overlay(false);
  }
}

bool TouchGestureEngine::handle_tap_nav_and_takeovers_(
    int /*tx*/, int /*ty*/, uint32_t now_rel, const HitRegion *hit, uint16_t wid) {
  auto &rs = runtime_state();
  const uint32_t tkey = make_tap_target_key(
      rs.nav.gui_page, wid,
      (hit != nullptr) ? hit->param : int16_t{0},
      (hit != nullptr) ? hit->slot_idx : int8_t{-1},
      (hit != nullptr) ? hit->part : WidgetPart::Primary);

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

  if (wid == WidgetId::WIFI_AP_OPEN_BTN && rs.nav.wifi_ap_active) {
    if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.nav.wifi_ap_setup_dismissed = false;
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
      wid == WidgetId::DOCK_SLOT) {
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
