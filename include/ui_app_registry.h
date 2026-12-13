#pragma once

// ==============================================================================
// Latter Canonical On-Device App Registry & 4-Archetype Metadata (D-101)
// (include/ui_app_registry.h)
// Pure C++20 UI header — zero ESPHome, HAL, or sibling ui_* includes so the
// coarse include DAG stays strictly acyclic.
// ==============================================================================

#include "state/device_runtime_state.h"
#include "ui_types.h"

#include <array>
#include <cstdint>

namespace latter_ui {

enum class AppArchetype : uint8_t {
  ModeBarTabs    = 0,  // Archetype A: Weather, Time, Calendar, Area Control, Home Hub
  SpecializedHud = 1,  // Archetype B: Music, Cameras, Remote
  TileGrid       = 2,  // Archetype C: Pinned, Tools, Settings (+ Games launcher)
  Ambient        = 3,  // Archetype D: Home, Clock
};

struct AppDescriptor {
  using IsAtRootFn = bool (*)(const latter_core::DeviceRuntimeState &,
                              const latter_core::PersistedDevicePrefs &) noexcept;
  using ShowsHhmmFn = bool (*)(int subpage) noexcept;

  int page_id{0};
  AppArchetype archetype{AppArchetype::Ambient};
  bool has_mode_bar{false};
  bool compositor_paints_backdrop{true};
  bool owns_live_backdrop{false};
  bool uses_wallpaper_backdrop{false};
  IsAtRootFn is_at_root_fn{nullptr};
  ShowsHhmmFn shows_hhmm_fn{nullptr};

  constexpr bool is_at_root(const latter_core::DeviceRuntimeState &rs,
                            const latter_core::PersistedDevicePrefs &p) const noexcept {
    return (is_at_root_fn != nullptr) ? is_at_root_fn(rs, p) : true;
  }

  constexpr bool shows_hhmm(int subpage) const noexcept {
    return (shows_hhmm_fn != nullptr) ? shows_hhmm_fn(subpage) : false;
  }
};

namespace app_registry_detail {

constexpr bool always_root(const latter_core::DeviceRuntimeState &,
                           const latter_core::PersistedDevicePrefs &) noexcept {
  return true;
}

constexpr bool music_at_root(const latter_core::DeviceRuntimeState &rs,
                             const latter_core::PersistedDevicePrefs &) noexcept {
  return rs.music.drilldown == latter_core::MusicDrilldown::NONE &&
         (rs.music.takeover == latter_core::MusicTakeover::NONE ||
          rs.music.takeover == latter_core::MusicTakeover::VOLUME) &&
         rs.music.view != latter_core::MusicView::SPEAKERS;
}

constexpr bool remote_at_root(const latter_core::DeviceRuntimeState &rs,
                              const latter_core::PersistedDevicePrefs &) noexcept {
  return rs.nav.remote_subpage == latter_core::RemoteSubpage::DPAD ||
         rs.nav.remote_subpage == latter_core::RemoteSubpage::VOLUME;
}

constexpr bool games_at_root(const latter_core::DeviceRuntimeState &rs,
                             const latter_core::PersistedDevicePrefs &) noexcept {
  return rs.nav.active_game == 0;
}

constexpr bool system_at_root(const latter_core::DeviceRuntimeState &rs,
                              const latter_core::PersistedDevicePrefs &) noexcept {
  return rs.nav.system_menu_mode == SystemMenuMode::DASHBOARD;
}

inline bool area_at_root(const latter_core::DeviceRuntimeState &rs,
                         const latter_core::PersistedDevicePrefs &p) noexcept {
  if (rs.nav.area_subpage == AreaSubpage::OVERVIEW &&
      rs.area.browse_mode != "areas") {
    return true;
  }
  return !p.home_screen_enabled &&
         latter_core::resolve_anchor_dock_app(p) == latter_core::PageId::AREA &&
         rs.area.active_area_id.empty() &&
         (rs.nav.area_subpage == AreaSubpage::PICKER ||
          rs.area.browse_mode == "areas");
}

constexpr bool tools_at_root(const latter_core::DeviceRuntimeState &rs,
                             const latter_core::PersistedDevicePrefs &) noexcept {
  return rs.nav.tools_subpage == latter_core::ToolsSubpage::LAUNCHER;
}

constexpr bool time_at_root(const latter_core::DeviceRuntimeState &rs,
                            const latter_core::PersistedDevicePrefs &) noexcept {
  return rs.timers.view_slot == 0 && rs.alarms.edit_idx == 0;
}

constexpr bool calendar_at_root(const latter_core::DeviceRuntimeState &rs,
                                const latter_core::PersistedDevicePrefs &) noexcept {
  return rs.cal.drilldown == latter_core::CalDrilldown::NONE &&
         !rs.cal.delete_confirm_open;
}

constexpr bool cameras_at_root(const latter_core::DeviceRuntimeState &rs,
                               const latter_core::PersistedDevicePrefs &) noexcept {
  return !rs.cameras.quick_reply_open;
}

constexpr bool always_hhmm(int) noexcept { return true; }
constexpr bool never_hhmm(int) noexcept { return false; }
constexpr bool home_overlay_hhmm(int subpage) noexcept {
  return (subpage & 0xFF) == HomeSubpage::ACTIVITY_OVERLAY;
}
constexpr bool time_alarms_hhmm(int subpage) noexcept {
  return (subpage & 0x0F) == TimeSubpage::ALARMS;
}

}  // namespace app_registry_detail

inline constexpr std::array<AppDescriptor, 14> kAppDescriptors = {{
    // 0: PageId::CLOCK
    {latter_core::PageId::CLOCK, AppArchetype::Ambient,
     false, true, false, false,
     &app_registry_detail::always_root, &app_registry_detail::always_hhmm},
    // 1: PageId::HOME
    {latter_core::PageId::HOME, AppArchetype::Ambient,
     false, false, false, false,
     &app_registry_detail::always_root, &app_registry_detail::home_overlay_hhmm},
    // 2: PageId::MUSIC
    {latter_core::PageId::MUSIC, AppArchetype::SpecializedHud,
     true, false, false, false,
     &app_registry_detail::music_at_root, &app_registry_detail::never_hhmm},
    // 3: PageId::GAMES
    {latter_core::PageId::GAMES, AppArchetype::TileGrid,
     false, true, false, false,
     &app_registry_detail::games_at_root, &app_registry_detail::never_hhmm},
    // 4: PageId::SYSTEM
    {latter_core::PageId::SYSTEM, AppArchetype::TileGrid,
     false, true, false, true,
     &app_registry_detail::system_at_root, &app_registry_detail::always_hhmm},
    // 5: PageId::WEATHER
    {latter_core::PageId::WEATHER, AppArchetype::ModeBarTabs,
     true, true, true, false,
     &app_registry_detail::always_root, &app_registry_detail::never_hhmm},
    // 6: PageId::AREA
    {latter_core::PageId::AREA, AppArchetype::ModeBarTabs,
     true, true, false, true,
     &app_registry_detail::area_at_root, &app_registry_detail::never_hhmm},
    // 7: PageId::REMOTE
    {latter_core::PageId::REMOTE, AppArchetype::SpecializedHud,
     true, true, false, true,
     &app_registry_detail::remote_at_root, &app_registry_detail::never_hhmm},
    // 8: PageId::TOOLS
    {latter_core::PageId::TOOLS, AppArchetype::TileGrid,
     false, true, false, true,
     &app_registry_detail::tools_at_root, &app_registry_detail::never_hhmm},
    // 9: PageId::HOME_HUB
    {latter_core::PageId::HOME_HUB, AppArchetype::ModeBarTabs,
     true, true, false, true,
     &app_registry_detail::always_root, &app_registry_detail::never_hhmm},
    // 10: PageId::TIME
    {latter_core::PageId::TIME, AppArchetype::ModeBarTabs,
     true, true, false, true,
     &app_registry_detail::time_at_root, &app_registry_detail::time_alarms_hhmm},
    // 11: PageId::PINNED
    {latter_core::PageId::PINNED, AppArchetype::TileGrid,
     false, true, false, true,
     &app_registry_detail::always_root, &app_registry_detail::never_hhmm},
    // 12: PageId::CALENDAR
    {latter_core::PageId::CALENDAR, AppArchetype::ModeBarTabs,
     true, true, false, true,
     &app_registry_detail::calendar_at_root, &app_registry_detail::always_hhmm},
    // 13: PageId::CAMERAS
    {latter_core::PageId::CAMERAS, AppArchetype::SpecializedHud,
     true, true, false, true,
     &app_registry_detail::cameras_at_root, &app_registry_detail::never_hhmm},
}};

static_assert(kAppDescriptors[latter_core::PageId::CLOCK].page_id == latter_core::PageId::CLOCK);
static_assert(kAppDescriptors[latter_core::PageId::HOME].page_id == latter_core::PageId::HOME);
static_assert(kAppDescriptors[latter_core::PageId::MUSIC].page_id == latter_core::PageId::MUSIC);
static_assert(kAppDescriptors[latter_core::PageId::GAMES].page_id == latter_core::PageId::GAMES);
static_assert(kAppDescriptors[latter_core::PageId::SYSTEM].page_id == latter_core::PageId::SYSTEM);
static_assert(kAppDescriptors[latter_core::PageId::WEATHER].page_id == latter_core::PageId::WEATHER);
static_assert(kAppDescriptors[latter_core::PageId::AREA].page_id == latter_core::PageId::AREA);
static_assert(kAppDescriptors[latter_core::PageId::REMOTE].page_id == latter_core::PageId::REMOTE);
static_assert(kAppDescriptors[latter_core::PageId::TOOLS].page_id == latter_core::PageId::TOOLS);
static_assert(kAppDescriptors[latter_core::PageId::HOME_HUB].page_id == latter_core::PageId::HOME_HUB);
static_assert(kAppDescriptors[latter_core::PageId::TIME].page_id == latter_core::PageId::TIME);
static_assert(kAppDescriptors[latter_core::PageId::PINNED].page_id == latter_core::PageId::PINNED);
static_assert(kAppDescriptors[latter_core::PageId::CALENDAR].page_id == latter_core::PageId::CALENDAR);
static_assert(kAppDescriptors[latter_core::PageId::CAMERAS].page_id == latter_core::PageId::CAMERAS);

inline constexpr bool is_valid_page_id(int page_id) noexcept {
  return page_id >= 0 && page_id < static_cast<int>(kAppDescriptors.size());
}

inline constexpr const AppDescriptor &app_descriptor(int page_id) noexcept {
  return is_valid_page_id(page_id) ? kAppDescriptors[static_cast<size_t>(page_id)]
                                   : kAppDescriptors[latter_core::PageId::CLOCK];
}

}  // namespace latter_ui
