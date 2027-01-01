#include "ui_app_module.h"
#include "ui_pages.h"

#include <array>

namespace latter_ui {
using namespace latter_core;

// ==============================================================================
// Zero-Heap Polymorphic IApp Module Registry & Active-Page Dispatcher (D-101)
// ==============================================================================

namespace {

std::array<IApp *, kAppModuleCount> &app_modules_table() noexcept {
  static std::array<IApp *, kAppModuleCount> kAppModules = {{
      &clock_app_module(),     // PageId::CLOCK    = 0
      &home_app_module(),      // PageId::HOME     = 1
      &music_app_module(),     // PageId::MUSIC    = 2
      &games_app_module(),     // PageId::GAMES    = 3
      &system_app_module(),    // PageId::SYSTEM   = 4
      &weather_app_module(),   // PageId::WEATHER  = 5
      &area_app_module(),      // PageId::AREA     = 6
      &remote_app_module(),    // PageId::REMOTE   = 7
      &tools_app_module(),     // PageId::TOOLS    = 8
      &home_hub_app_module(),  // PageId::HOME_HUB = 9
      &time_app_module(),      // PageId::TIME     = 10
      &pinned_app_module(),    // PageId::PINNED   = 11
      &calendar_app_module(),  // PageId::CALENDAR = 12
      &cameras_app_module(),   // PageId::CAMERAS  = 13
  }};
  return kAppModules;
}

static constexpr std::array<const char *, kAppModuleCount> kAppRoutes = {{
    "app:clock",     // PageId::CLOCK    = 0
    "app:home",      // PageId::HOME     = 1
    "app:music",     // PageId::MUSIC    = 2
    "app:games",     // PageId::GAMES    = 3
    "app:settings",  // PageId::SYSTEM   = 4
    "app:weather",   // PageId::WEATHER  = 5
    "app:area",      // PageId::AREA     = 6
    "app:remote",    // PageId::REMOTE   = 7
    "app:tools",     // PageId::TOOLS    = 8
    "app:home_hub",  // PageId::HOME_HUB = 9
    "app:time",      // PageId::TIME     = 10
    "app:pinned",    // PageId::PINNED   = 11
    "app:calendar",  // PageId::CALENDAR = 12
    "app:cameras",   // PageId::CAMERAS  = 13
}};

static_assert(PageId::CLOCK == 0 && PageId::HOME == 1 && PageId::MUSIC == 2 &&
              PageId::GAMES == 3 && PageId::SYSTEM == 4 && PageId::WEATHER == 5 &&
              PageId::AREA == 6 && PageId::REMOTE == 7 && PageId::TOOLS == 8 &&
              PageId::HOME_HUB == 9 && PageId::TIME == 10 && PageId::PINNED == 11 &&
              PageId::CALENDAR == 12 && PageId::CAMERAS == 13 &&
              kAppModuleCount == 14U,
              "kAppModules order must match PageId::* 1:1");

int &tracked_active_page_ref() noexcept {
  static int prev_page = -1;
  return prev_page;
}

}  // namespace

IApp &app_module(int page_id) noexcept {
  auto &tbl = app_modules_table();
  return is_valid_page_id(page_id) ? *tbl[static_cast<size_t>(page_id)]
                                   : *tbl[static_cast<size_t>(PageId::CLOCK)];
}

IApp &active_app_module(const DeviceRuntimeState &rs) noexcept {
  return app_module(rs.nav.gui_page);
}

const char *app_module_route(int page_id) noexcept {
  return is_valid_page_id(page_id) ? kAppRoutes[static_cast<size_t>(page_id)] : "";
}

bool can_launch_app_module(int page_id, uint32_t device_caps, uint8_t role_bit) noexcept {
  if (!is_valid_page_id(page_id) || role_bit == 0U) return false;
  const uint32_t req = app_module(page_id).required_caps();
  return (device_caps & req) == req;
}

void sync_tracked_active_page(int page_id) noexcept {
  tracked_active_page_ref() = page_id;
}

void notify_active_app_transition(int prev_page, int next_page, uint32_t now_ms) noexcept {
  if (prev_page == next_page) return;
  if (is_valid_page_id(prev_page)) {
    app_module(prev_page).on_exit(now_ms);
  }
  tracked_active_page_ref() = next_page;
  if (is_valid_page_id(next_page)) {
    app_module(next_page).on_enter(now_ms);
  }
}

void evict_all_app_psram_caches() noexcept {
  for (IApp *mod : app_modules_table()) {
    if (mod != nullptr) mod->evict_psram();
  }
}

void render_active_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  const int pg = ctx.state().nav.gui_page;
  tracked_active_page_ref() = pg;
  if (pg != PageId::HOME) {
    home_activity_card_shown() = false;
    home_activity_rendered_rows() = -1;
  }
  if constexpr (LATTER_PSRAM_MB < 16) {
    if (pg != PageId::MUSIC && psram_headroom_below(640U * 1024U, 256U * 1024U)) {
      art_canvas_trim_to_one();
    }
  }
  IApp &mod = is_valid_page_id(pg) ? app_module(pg) : home_app_module();
  mod.render(it, ctx);
}

}  // namespace latter_ui
