// ==============================================================================
// Latter Compiled Remote Page Navigation & Volatile Showcase / Filming Engine
// (components/latter_ui/showcase_engine.cpp)
// Implements nav:* / nav_silent:* / showcase:* on latter_device_command (D-077).
// All showcase overrides live strictly in RAM (DeviceRuntimeState::showcase) —
// never written to NVS (PersistedDevicePrefs) and never emitted via set_device_prefs.
// ==============================================================================

#include "ui_touch_engine.h"
#include "ui_pages.h"
#include "hal_display_lifecycle.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

#ifdef USE_ESP32
#include <esp_random.h>
#endif

namespace latter_ui {
using namespace latter_core;

namespace {

inline char ascii_lower(char c) noexcept {
  return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

inline bool ascii_ieq(std::string_view a, std::string_view b) noexcept {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (ascii_lower(a[i]) != ascii_lower(b[i])) return false;
  }
  return true;
}

inline bool starts_with(std::string_view s, std::string_view prefix) noexcept {
  return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

inline bool parse_uint_sv(std::string_view sv, uint32_t &out) noexcept {
  sv = trim_ascii_ws(sv);
  if (sv.empty()) return false;
  uint32_t val = 0U;
  for (char ch : sv) {
    if (ch < '0' || ch > '9') return false;
    if (val > 400000U) {
      val = 400000U;
      continue;
    }
    val = val * 10U + static_cast<uint32_t>(ch - '0');
  }
  out = val;
  return true;
}

inline bool parse_hex6_rgb_sv(std::string_view sv, uint32_t &out_rgb) noexcept {
  sv = trim_ascii_ws(sv);
  if (sv.size() != 7U || sv[0] != '#') return false;
  uint32_t rgb = 0U;
  for (size_t i = 1U; i < 7U; ++i) {
    const char c = sv[i];
    uint32_t nib = 0U;
    if (c >= '0' && c <= '9') nib = static_cast<uint32_t>(c - '0');
    else if (c >= 'a' && c <= 'f') nib = static_cast<uint32_t>(10 + (c - 'a'));
    else if (c >= 'A' && c <= 'F') nib = static_cast<uint32_t>(10 + (c - 'A'));
    else return false;
    rgb = (rgb << 4) | nib;
  }
  out_rgb = rgb & 0xFFFFFFU;
  return true;
}

inline uint32_t next_showcase_rng(uint32_t now_ms) noexcept {
#ifdef USE_ESP32
  (void)now_ms;
  return esp_random();
#else
  static uint32_t s_rng = 0x51A7C329U;
  s_rng = (s_rng * 1664525U + 1013904223U) ^ (now_ms * 2654435761U);
  return s_rng;
#endif
}

inline int match_va_profile_idx(std::string_view sv) noexcept {
  sv = trim_ascii_ws(sv);
  if (sv.empty()) return -1;
  for (size_t i = 0; i < kPrefOptsVaVisualProfile.size(); ++i) {
    if (ascii_ieq(sv, kPrefOptsVaVisualProfile[i])) return static_cast<int>(i);
  }
  if (ascii_ieq(sv, "rim_aura") || ascii_ieq(sv, "rimaura")) {
    return find_pref_option_index(kPrefOptsVaVisualProfile, "Rim Aura");
  }
  return -1;
}

inline int match_screensaver_style_idx(std::string_view sv) noexcept {
  sv = trim_ascii_ws(sv);
  if (sv.empty()) return -1;
  for (size_t i = 0; i < kPrefOptsScreensaverStyle.size(); ++i) {
    if (ascii_ieq(sv, kPrefOptsScreensaverStyle[i])) return static_cast<int>(i);
  }
  if (ascii_ieq(sv, "clock_face") || ascii_ieq(sv, "clock")) {
    return find_pref_option_index(kPrefOptsScreensaverStyle, "Clock Face");
  }
  if (ascii_ieq(sv, "photo_frame") || ascii_ieq(sv, "photo")) {
    return find_pref_option_index(kPrefOptsScreensaverStyle, "Photo Frame");
  }
  if (ascii_ieq(sv, "camera_view") || ascii_ieq(sv, "camera") || ascii_ieq(sv, "cameras")) {
    return find_pref_option_index(kPrefOptsScreensaverStyle, "Camera View");
  }
  if (ascii_ieq(sv, "digital_rain") || ascii_ieq(sv, "matrix")) {
    return find_pref_option_index(kPrefOptsScreensaverStyle, "Digital Rain");
  }
  if (ascii_ieq(sv, "bioluminescent_reef") || ascii_ieq(sv, "reef")) {
    return find_pref_option_index(kPrefOptsScreensaverStyle, "Bioluminescent Reef");
  }
  if (ascii_ieq(sv, "orbital_orrery") || ascii_ieq(sv, "orrery")) {
    return find_pref_option_index(kPrefOptsScreensaverStyle, "Orbital Orrery");
  }
  if (ascii_ieq(sv, "prism_silk") || ascii_ieq(sv, "silk")) {
    return find_pref_option_index(kPrefOptsScreensaverStyle, "Prism Silk");
  }
  if (ascii_ieq(sv, "rain_on_glass") || ascii_ieq(sv, "glass")) {
    return find_pref_option_index(kPrefOptsScreensaverStyle, "Rain on Glass");
  }
  return -1;
}

inline int match_clock_face_idx(std::string_view sv) noexcept {
  sv = trim_ascii_ws(sv);
  if (sv.empty()) return -1;
  for (size_t i = 0; i < kPrefOptsClockFace.size(); ++i) {
    if (ascii_ieq(sv, kPrefOptsClockFace[i])) return static_cast<int>(i);
  }
  if (ascii_ieq(sv, "minimal_digital") || ascii_ieq(sv, "minimal") || ascii_ieq(sv, "digital")) {
    return find_pref_option_index(kPrefOptsClockFace, "Minimal Digital");
  }
  if (ascii_ieq(sv, "split_flap") || ascii_ieq(sv, "flap")) {
    return find_pref_option_index(kPrefOptsClockFace, "Split-Flap");
  }
  if (ascii_ieq(sv, "hybrid_ring") || ascii_ieq(sv, "hybrid")) {
    return find_pref_option_index(kPrefOptsClockFace, "Hybrid Ring");
  }
  if (ascii_ieq(sv, "chrono") || ascii_ieq(sv, "analog")) {
    return find_pref_option_index(kPrefOptsClockFace, "Chronograph");
  }
  if (ascii_ieq(sv, "poster_stack") || ascii_ieq(sv, "poster")) {
    return find_pref_option_index(kPrefOptsClockFace, "Poster Stack");
  }
  if (ascii_ieq(sv, "nixie_tube") || ascii_ieq(sv, "nixie")) {
    return find_pref_option_index(kPrefOptsClockFace, "Nixie Tube");
  }
  if (ascii_ieq(sv, "word_clock") || ascii_ieq(sv, "words")) {
    return find_pref_option_index(kPrefOptsClockFace, "Word Clock");
  }
  if (ascii_ieq(sv, "live_weather") || ascii_ieq(sv, "weather")) {
    return find_pref_option_index(kPrefOptsClockFace, "Live Weather");
  }
  return -1;
}

inline int match_weather_sim_idx(std::string_view sv) noexcept {
  sv = trim_ascii_ws(sv);
  if (sv.empty()) return -1;
  if (ascii_ieq(sv, "live")) return 0;
  for (size_t i = 0; i < kPrefOptsWeatherSimCondition.size(); ++i) {
    if (ascii_ieq(sv, kPrefOptsWeatherSimCondition[i])) return static_cast<int>(i);
  }
  auto idx_of = [](std::string_view opt) constexpr -> int {
    return find_pref_option_index(kPrefOptsWeatherSimCondition, opt);
  };
  if (ascii_ieq(sv, "clear-night") || ascii_ieq(sv, "clear_night")) return idx_of("Clear Night");
  if (ascii_ieq(sv, "sunny") || ascii_ieq(sv, "clear")) return idx_of("Sunny / Clear Day");
  if (ascii_ieq(sv, "partlycloudy") || ascii_ieq(sv, "partly_cloudy")) return idx_of("Partly Cloudy (Day)");
  if (ascii_ieq(sv, "cloudy") || ascii_ieq(sv, "overcast")) return idx_of("Cloudy / Overcast (Day)");
  if (ascii_ieq(sv, "fog") || ascii_ieq(sv, "mist")) return idx_of("Fog / Mist (Day)");
  if (ascii_ieq(sv, "rain") || ascii_ieq(sv, "rainy")) return idx_of("Rainy (Day)");
  if (ascii_ieq(sv, "pouring") || ascii_ieq(sv, "heavy_rain")) return idx_of("Pouring / Heavy Rain (Day)");
  if (ascii_ieq(sv, "pouring_night") || ascii_ieq(sv, "heavy_rain_night")) return idx_of("Pouring / Heavy Rain (Night)");
  if (ascii_ieq(sv, "snow") || ascii_ieq(sv, "snowy")) return idx_of("Snow (Day)");
  if (ascii_ieq(sv, "thunderstorm") || ascii_ieq(sv, "lightning")) return idx_of("Thunderstorm (Day)");
  if (ascii_ieq(sv, "windy")) return idx_of("Windy (Day)");
  if (ascii_ieq(sv, "windy_night")) return idx_of("Windy (Night)");
  return -1;
}

inline bool is_camera_route_id(RouteId rid) noexcept {
  return rid == RouteId::APP_CAMERAS ||
         rid == RouteId::CAMERAS_GRID ||
         rid == RouteId::CAMERAS_SINGLE ||
         rid == RouteId::CAMERAS_CAROUSEL ||
         rid == RouteId::CAMERAS_PINNED;
}

static constexpr uint8_t kShowcaseReelStepCount = 15U;

inline int count_configured_cameras() {
  return latter_core::count_configured_cameras(cameras_state());
}

inline bool is_reel_step_eligible(uint8_t step, const DeviceRuntimeState &rs, const UiTouchRuntime &rt) {
  switch (step) {
    case 0:   // Home + live weather
    case 1:   // Weather Forecast
    case 2:   // Clock Chronograph
    case 3:   // VA Nebula cycle
      return true;
    case 4: { // Music Now Playing (only when media is configured/present)
      const auto &ms = media_state();
      return !ms.title.empty() || !ms.state.empty() || !ms.active_speaker.empty() || !rt.track_title.empty();
    }
    case 5:   // Area Control
      return !rs.area.active_area_id.empty();
    case 6:   // Home Hub Thermostat
      return !home_hub_state().thermostats.empty();
    case 7:   // Cameras Grid / Single
      return count_configured_cameras() > 0;
    case 8:   // Remote
      return has_any_configured_remote();
    case 9:   // Calendar Overview
    case 10:  // Time Timers
    case 11:  // Quick Actions
    case 12:  // Screensaver Aurora
    case 13:  // Screensaver Starfield
    case 14:  // Screensaver Fireworks
      return true;
    default:
      return false;
  }
}

inline uint8_t find_next_eligible_reel_step(uint8_t start_step,
                                            const DeviceRuntimeState &rs,
                                            const UiTouchRuntime &rt) {
  for (uint8_t offset = 0U; offset < kShowcaseReelStepCount; ++offset) {
    const uint8_t cand = static_cast<uint8_t>((start_step + offset) % kShowcaseReelStepCount);
    if (is_reel_step_eligible(cand, rs, rt)) return cand;
  }
  return 0U;
}

struct SavedShowcaseTimerSlot0 {
  bool valid = false;
  bool paused = false;
  int duration_sec = 300;
  int remaining_sec = 300;
  std::string name{};
};

SavedShowcaseTimerSlot0 &saved_showcase_timer_slot0() {
  static SavedShowcaseTimerSlot0 st{};
  return st;
}

inline void reset_showcase_timer_slot0() {
  auto &s0 = timer_slots()[0];
  auto &saved = saved_showcase_timer_slot0();
  s0.running = false;
  s0.paused = false;
  s0.target_ms = 0U;
  if (saved.valid) {
    s0.duration_sec = saved.duration_sec;
    s0.remaining_sec = saved.remaining_sec;
    s0.paused = saved.paused;
    s0.name = saved.name;
    saved.valid = false;
    saved.paused = false;
    saved.name.clear();
  } else {
    s0.remaining_sec = s0.duration_sec;
    s0.name.clear();
  }
  sync_multi_timer_state();
}

inline void finish_showcase_effects(uint32_t now_ms,
                                    bool wake_display,
                                    bool turn_screen_off,
                                    bool enter_screensaver,
                                    bool refresh_screensaver_in_place,
                                    bool apply_theme,
                                    bool sync_brightness,
                                    bool apply_power,
                                    bool fetch_screensaver_photo,
                                    bool dismiss_notification,
                                    bool ensure_anim_poller,
                                    bool do_mark_dirty_full,
                                    bool schedule_disp) noexcept {
  auto &rt = latter_runtime();
  auto &ui = ui_bridge();
  if (dismiss_notification) {
    rt.dismiss_notification(now_ms, AlertDismissReason::Showcase);
  }
  if (apply_theme) {
    ui.apply_theme_preset(now_ms);
  }
  if (do_mark_dirty_full) {
    mark_dirty_full();
  }
  const auto &rs = runtime_state();
  if (turn_screen_off) {
    rt.turn_screen_off();
  } else if (enter_screensaver) {
    rt.enter_screensaver(true, false);
  } else if (wake_display) {
    rt.note_wake_reason(WakeReason::NOTIFY);
    rt.wake_to_active();
  } else if (refresh_screensaver_in_place && rs.nav.display_power_state == 1) {
    rt.enter_screensaver(true, true);
  } else {
    if (apply_power) rt.apply_power_policy();
    if (sync_brightness) rt.sync_display_brightness(false);
    if (fetch_screensaver_photo) rt.fetch_screensaver_photo_now();
    if (ensure_anim_poller && rs.nav.display_power_state == 0) {
      rt.ensure_ui_anim_poller();
    }
    if (schedule_disp && rs.nav.display_power_state != 2) {
      ui.schedule_disp_update();
    }
  }
}

inline bool apply_reel_step(TouchGestureEngine &eng,
                            uint8_t step,
                            uint32_t now_ms) {
  auto &rs = runtime_state();

  // Steps 0..11 are active-screen highlights; clear transient clock/screensaver overrides when leaving them.
  if (step != 2U) rs.showcase.clock_face_override = -1;
  if (step < 12U) rs.showcase.screensaver_style_override = -1;

  switch (step) {
    case 0:
      (void)eng.execute_device_ui_command_impl_("nav:home", now_ms, true);
      break;
    case 1:
      (void)eng.execute_device_ui_command_impl_("nav:weather:forecast", now_ms, true);
      break;
    case 2:
      (void)eng.execute_device_ui_command_impl_("showcase:clock:Chronograph", now_ms, true);
      break;
    case 3:
      (void)eng.execute_device_ui_command_impl_("showcase:va:cycle:Nebula", now_ms, true);
      break;
    case 4:
      (void)eng.execute_device_ui_command_impl_("nav:app:music", now_ms, true);
      (void)eng.execute_device_ui_command_impl_("nav:music_hud:on", now_ms, true);
      break;
    case 5:
      (void)eng.execute_device_ui_command_impl_("nav:app:area", now_ms, true);
      break;
    case 6:
      (void)eng.execute_device_ui_command_impl_("nav:home_hub:thermostat", now_ms, true);
      break;
    case 7:
      (void)eng.execute_device_ui_command_impl_(
          (count_configured_cameras() > 1) ? "nav:cameras:grid" : "nav:cameras:single",
          now_ms, true);
      break;
    case 8:
      (void)eng.execute_device_ui_command_impl_("nav:app:remote", now_ms, true);
      break;
    case 9:
      (void)eng.execute_device_ui_command_impl_("nav:calendar:overview", now_ms, true);
      break;
    case 10:
      (void)eng.execute_device_ui_command_impl_("nav:time:timers", now_ms, true);
      if (!rs.timers.running) {
        (void)eng.execute_device_ui_command_impl_("showcase:timer:300", now_ms, true);
      }
      break;
    case 11:
      (void)eng.execute_device_ui_command_impl_("nav:quick_actions", now_ms, true);
      break;
    case 12:
      (void)eng.execute_device_ui_command_impl_("showcase:screensaver:Aurora", now_ms, true);
      break;
    case 13:
      (void)eng.execute_device_ui_command_impl_("showcase:screensaver:Starfield", now_ms, true);
      break;
    case 14:
      (void)eng.execute_device_ui_command_impl_("showcase:screensaver:Fireworks", now_ms, true);
      break;
    default:
      break;
  }

  // Ensure reel_active stays armed across internal step execution.
  rs.showcase.reel_active = true;
  rs.showcase.reel_step_idx = step;
  rs.showcase.reel_last_step_ms = now_ms;
  return true;
}

}  // namespace

bool TouchGestureEngine::navigate_route(std::string_view token, uint32_t now_ms) {
  ScopedRemoteSessionSync remote_sync_guard(*this);
  token = trim_ascii_ws(token);
  if (token.empty()) return false;

  auto &rs = runtime_state();

  auto clear_transient_overlays = [&]() {
    shortcut_confirm_state().clear();
    if (ui::pin_pad_state().open) {
      TouchGestureEngine::scrub_pin_and_pending_(*this, rs, false);
    }
    rs.showcase.va_stage = 0U;
    rs.showcase.silent_find_my = false;
    rs.showcase.silent_alarm = false;
    if (rs.alert.active) {
      rs.alert.active = false;
      latter_runtime().dismiss_notification(now_ms, AlertDismissReason::Showcase);
    }
  };

  if (token == "home" || token == "app:home") {
    teardown_before_remote_nav_(rs, now_ms, false);
    if (!persisted_prefs().home_screen_enabled) {
      navigate_to_start_screen(now_ms);
    } else {
      rs.nav.gui_page = PageId::HOME;
      rs.nav.home_subpage = 0;
      mark_dirty_full();
      rt_.schedule_disp();
    }
    touch_gesture().last_touch_ms = now_ms;
    return true;
  }

  if (token == "quick_actions") {
    clear_transient_overlays();
    rs.nav.open_quick_actions();
    touch_gesture().last_touch_ms = now_ms;
    mark_dirty_full();
    rt_.schedule_disp();
    return true;
  }

  if (starts_with(token, "dock:")) {
    uint32_t req_page = 0U;
    if (!parse_uint_sv(token.substr(5), req_page)) return false;
    if (rs.nav.gui_page != PageId::HOME || rs.nav.home_subpage != 0) return false;

    clear_transient_overlays();
    rs.nav.clear_quick_actions();

    ShortcutItem *dock_items = dock_items_scratch();
    const int dock_cnt = collect_effective_dock_items(dock_items, kMaxEffectiveDockItems);
    const int dock_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
    const int dock_pages = std::max(1, (dock_cnt + dock_cap - 1) / dock_cap);
    const int cur_pg = std::clamp(home_dock_page(), 0, dock_pages - 1);
    const int target_pg = std::clamp<int>(std::clamp<int>(static_cast<int>(req_page), 0, 5), 0, dock_pages - 1);

    const int cur_start = get_home_dock_start_index(dock_cnt, cur_pg);
    const int new_start = get_home_dock_start_index(dock_cnt, target_pg);
    auto &anim = home_dock_anim();
    if (anim.target_start < 0) {
      anim.snap(cur_start);
    }
    home_dock_page() = target_pg;
    if (new_start != anim.target_start) {
      anim.from_start = anim.cur_start;
      anim.target_start = new_start;
      anim.win_start_ms = now_ms;
      anim.win_animating = true;
    } else {
      (void)anim.step_window(new_start, now_ms);
    }
    touch_gesture().last_touch_ms = now_ms;
    if (rs.nav.display_power_state == 0) {
      latter_runtime().ensure_ui_anim_poller();
    }
    rt_.schedule_band_disp(dock_dirty_band_y0(), SCREEN_H - 1);
    rt_.schedule_disp();
    return true;
  }

  if (token == "music_hud:on") {
    rs.music.hud_active = true;
    rs.music.hud_timer = now_ms;
    if (rs.showcase.is_active(now_ms)) {
      rs.showcase.music_hud_lock = true;
    }
    touch_gesture().last_touch_ms = now_ms;
    mark_dirty_full();
    rt_.schedule_disp();
    return true;
  }

  if (token == "music_hud:off") {
    rs.music.hud_active = false;
    rs.showcase.music_hud_lock = false;
    touch_gesture().last_touch_ms = now_ms;
    mark_dirty_full();
    rt_.schedule_disp();
    return true;
  }

  RouteId target_rid = RouteId::NONE;
  if (token == "app:settings") {
    target_rid = RouteId::SETTINGS_ROOT;
  } else {
    const ShortcutRouteSpec *spec = find_shortcut_route(token);
    if (spec == nullptr) return false;
    target_rid = spec->id;
  }

  if (!is_route_supported_on_board(target_rid)) {
    return false;
  }
  if ((target_rid == RouteId::APP_REMOTE || target_rid == RouteId::REMOTE_DEVICES) &&
      !has_any_configured_remote()) {
    return false;
  }

  teardown_before_remote_nav_(rs, now_ms, is_camera_route_id(target_rid));
  TouchGestureEngine::launch_shortcut_route_(target_rid, ShortcutOrigin::NONE, rs, rt_, now_ms);
  touch_gesture().last_touch_ms = now_ms;
  return true;
}

bool TouchGestureEngine::clear_showcase(uint32_t now_ms, bool return_to_start_on_reel,
                                        bool apply_runtime_effects) {
  ScopedRemoteSessionSync remote_sync_guard(*this);
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();

  const bool had_weather_sim = (rs.showcase.weather_sim_override >= 0);
  const bool had_timer = rs.showcase.timer_owned;
  const bool had_stopwatch = rs.showcase.stopwatch_owned;
  const bool had_hud_lock = rs.showcase.music_hud_lock;
  const bool had_ss_override = (rs.showcase.screensaver_style_override >= 0);
  const bool had_reel = rs.showcase.reel_active;

  rs.showcase.clear_all();

  if (had_weather_sim) {
    weather_sim_dirty() = true;
    record_ambient_frame_ms(0);
  }
  if (had_timer) {
    reset_showcase_timer_slot0();
  }
  if (had_stopwatch) {
    rs.stopwatch.reset();
  }
  if (had_hud_lock) {
    rs.music.hud_timer = now_ms;
  }
  if (had_reel) {
    rs.nav.clear_quick_actions();
    if (return_to_start_on_reel) {
      navigate_to_start_screen(now_ms);
    }
  }

  if (rt_.theme_primary != nullptr) {
    apply_effective_theme_slots(rs, prefs, now_ms, rt_.theme_primary);
  }

  display_lifecycle().note_activity(now_ms);
  if (!apply_runtime_effects) {
    return true;
  }

  bool turn_off = false;
  bool wake_disp = false;
  bool refresh_ss = false;
  bool fetch_photo = false;
  bool sched_disp = (rs.nav.display_power_state != 2);
  if (had_ss_override && rs.nav.display_power_state == 1) {
    const auto exit_act = evaluate_persisted_screensaver_exit_action(
        prefs, LATTER_IS_STATIONARY != 0, rs.hw_usb_connected);
    if (exit_act == ScreensaverExitAction::TURN_SCREEN_OFF) {
      turn_off = true;
      sched_disp = false;
    } else if (exit_act == ScreensaverExitAction::WAKE_TO_ACTIVE) {
      wake_disp = true;
    } else {
      refresh_ss = true;
      if (std::string_view(effective_screensaver_style_cstr(prefs, rs, now_ms)) == "Photo Frame") {
        display_lifecycle().refresh_standby_entered_ms(now_ms, rs.nav.standby_entered_ms);
        if (!area_ctx_state().screensaver_photo_url.empty()) {
          rs.music.screensaver_photo_failed = false;
          fetch_photo = true;
        }
      }
    }
  }
  finish_showcase_effects(
      now_ms, wake_disp, turn_off, false, refresh_ss,
      /*apply_theme=*/true, /*sync_brightness=*/true, /*apply_power=*/true,
      fetch_photo, /*dismiss_notification=*/false, /*ensure_anim_poller=*/false,
      /*do_mark_dirty_full=*/true, sched_disp);
  return true;
}

bool TouchGestureEngine::tick_showcase(uint32_t now_ms) {
  ScopedRemoteSessionSync remote_sync_guard(*this);
  auto &rs = runtime_state();
  if (!rs.showcase.active) return false;

  if (rs.showcase.is_expired(now_ms)) {
    return clear_showcase(now_ms);
  }

  if (rs.showcase.reel_active) {
    const uint32_t dwell_ms =
        static_cast<uint32_t>(std::clamp<uint8_t>(
            rs.showcase.reel_dwell_sec, ShowcaseState::kMinReelDwellSec, ShowcaseState::kMaxReelDwellSec)) *
        1000U;
    if (static_cast<uint32_t>(now_ms - rs.showcase.reel_last_step_ms) >= dwell_ms) {
      const uint8_t next_step = find_next_eligible_reel_step(
          static_cast<uint8_t>((rs.showcase.reel_step_idx + 1U) % kShowcaseReelStepCount), rs, rt_);
      return apply_reel_step(*this, next_step, now_ms);
    }
  }
  return false;
}

bool TouchGestureEngine::execute_device_ui_command(std::string_view cmd, uint32_t now_ms) {
  ScopedRemoteSessionSync remote_sync_guard(*this);
  return execute_device_ui_command_impl_(cmd, now_ms, false);
}

bool TouchGestureEngine::execute_device_ui_command_impl_(std::string_view cmd,
                                                         uint32_t now_ms,
                                                         bool from_reel) {
  cmd = trim_ascii_ws(cmd);
  if (cmd.empty()) return false;

  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();

  // 1. Remote navigation: nav:<route> and nav_silent:<route>
  if (starts_with(cmd, "nav:") || starts_with(cmd, "nav_silent:")) {
    const bool silent = starts_with(cmd, "nav_silent:");
    const std::string_view route = trim_ascii_ws(cmd.substr(silent ? 11U : 4U));

    const bool had_alert = rs.alert.active;
    if (!navigate_route(route, now_ms)) {
      return true;
    }
    if (!from_reel) {
      rs.showcase.reel_active = false;
    }
    const bool wake_disp = should_wake_for_nav(silent, rs, prefs, now_ms, rt_.panel_is_on);
    bool dirty_full = false;
    bool sched_disp = false;
    if (!wake_disp && rs.nav.display_power_state == 0 && rt_.panel_is_on) {
      display_lifecycle().note_activity(now_ms);
      dirty_full = true;
      sched_disp = true;
    }
    finish_showcase_effects(
        now_ms, wake_disp, false, false, false,
        false, false, /*apply_power=*/true, false,
        /*dismiss_notification=*/(had_alert && !rs.alert.active),
        /*ensure_anim_poller=*/starts_with(route, "dock:"),
        dirty_full, sched_disp);
    return true;
  }

  // 1b. Settings PIN unlock response: settings_unlock:<ok|denied|locked|no_pin>
  if (starts_with(cmd, "settings_unlock:")) {
    const std::string_view status = trim_ascii_ws(cmd.substr(16U));
    if (status == "ok") {
      if (rs.nav.pending_settings_route == RouteId::NONE) {
        return true;
      }
      rs.nav.settings_pin_unlocked = true;
      const RouteId target = rs.nav.pending_settings_route;
      const ShortcutOrigin origin = rs.nav.pending_settings_origin;
      rs.nav.pending_settings_route = RouteId::NONE;
      rs.nav.pending_settings_origin = ShortcutOrigin::NONE;
      ui::pin_pad_scrub();
      TouchGestureEngine::enter_settings_route_(target, origin, rs, rt_, now_ms);
      finish_showcase_effects(now_ms, false, false, false, false, false, false, false,
                              false, false, false, true, true);
      return true;
    }
    if (rs.nav.pending_settings_route == RouteId::NONE && !ui::pin_pad_state().open) {
      return true;
    }
    const char *err = "Incorrect PIN";
    if (status == "locked") err = "Too many attempts";
    else if (status == "no_pin") err = "No PIN set in Studio";
    if (!ui::pin_pad_state().open ||
        ui::pin_pad_state().target != ui::PinPadTargetKind::SETTINGS_UNLOCK) {
      ui::pin_pad_open(ui::PinPadTargetKind::SETTINGS_UNLOCK, "SETTINGS PIN", now_ms);
    }
    auto &pp = ui::pin_pad_state();
    std::memset(pp.digits, 0, sizeof(pp.digits));
    pp.len = 0;
    std::snprintf(pp.error_msg, sizeof(pp.error_msg), "%s", err);
    pp.error_ms = (now_ms == 0U) ? 1U : now_ms;
    pp.last_activity_ms = (now_ms == 0U) ? 1U : now_ms;
    finish_showcase_effects(now_ms, false, false, false, false, false, false, false,
                            false, false, false, true, true);
    return true;
  }

  // 2. Volatile Showcase / Filming Engine: showcase:<subcmd>
  if (!starts_with(cmd, "showcase:")) {
    return false;
  }

  const std::string_view sub = trim_ascii_ws(cmd.substr(9U));
  if (sub.empty()) return false;

  if (ascii_ieq(sub, "off")) {
    return clear_showcase(now_ms);
  }

  // showcase:on or showcase:on:<sec>
  if (ascii_ieq(sub, "on") || starts_with(sub, "on:")) {
    uint32_t dur_sec = ShowcaseState::kDefaultKeepAwakeSec;
    if (starts_with(sub, "on:")) {
      if (!parse_uint_sv(sub.substr(3U), dur_sec)) return false;
    }
    if (!from_reel) rs.showcase.reel_active = false;
    rs.showcase.arm(now_ms, dur_sec);
    display_lifecycle().note_activity(now_ms);
    const bool wake_disp = (rs.nav.display_power_state != 0 || !rt_.panel_is_on);
    finish_showcase_effects(now_ms, wake_disp, false, false, false, false, false,
                            /*apply_power=*/true, false, false, /*ensure_anim_poller=*/true,
                            false, /*schedule_disp=*/true);
    return true;
  }

  // showcase:va:<stage>[:<profile>]
  if (starts_with(sub, "va:")) {
    const std::string_view rest = sub.substr(3U);
    const size_t colon = rest.find(':');
    const std::string_view stage_sv = trim_ascii_ws((colon == std::string_view::npos) ? rest : rest.substr(0, colon));
    const std::string_view prof_sv = (colon == std::string_view::npos) ? std::string_view{} : trim_ascii_ws(rest.substr(colon + 1U));

    uint8_t stage_val = 255U;
    if (ascii_ieq(stage_sv, "off")) stage_val = static_cast<uint8_t>(ShowcaseVaStage::OFF);
    else if (ascii_ieq(stage_sv, "listening")) stage_val = static_cast<uint8_t>(ShowcaseVaStage::LISTENING);
    else if (ascii_ieq(stage_sv, "vad")) stage_val = static_cast<uint8_t>(ShowcaseVaStage::VAD);
    else if (ascii_ieq(stage_sv, "thinking")) stage_val = static_cast<uint8_t>(ShowcaseVaStage::THINKING);
    else if (ascii_ieq(stage_sv, "speaking") || ascii_ieq(stage_sv, "responding")) {
      stage_val = static_cast<uint8_t>(ShowcaseVaStage::SPEAKING);
    } else if (ascii_ieq(stage_sv, "cycle")) {
      stage_val = static_cast<uint8_t>(ShowcaseVaStage::CYCLE);
    } else {
      return false;
    }

    int prof_idx = -1;
    if (!prof_sv.empty()) {
      prof_idx = match_va_profile_idx(prof_sv);
      if (prof_idx < 0) return false;
    }

    if (!from_reel) rs.showcase.reel_active = false;
    rs.showcase.touch_keep_awake(now_ms);
    rs.showcase.va_stage = stage_val;
    rs.showcase.va_stage_start_ms = now_ms;
    if (prof_idx >= 0) {
      rs.showcase.va_profile_override = static_cast<int8_t>(prof_idx);
    }
    bool wake_disp = false;
    bool anim_poll = false;
    if (stage_val != 0U) {
      rs.showcase.silent_find_my = false;
      rs.showcase.silent_alarm = false;
      if (rs.nav.display_power_state != 0 || !rt_.panel_is_on) {
        wake_disp = true;
      }
      anim_poll = true;
    }
    finish_showcase_effects(now_ms, wake_disp, false, false, false, false, false,
                            /*apply_power=*/true, false, false, anim_poll, true, true);
    return true;
  }

  // showcase:screensaver:<style>
  if (starts_with(sub, "screensaver:")) {
    const int style_idx = match_screensaver_style_idx(sub.substr(12U));
    if (style_idx < 0) return false;

    if (!from_reel) rs.showcase.reel_active = false;
    rs.showcase.touch_keep_awake(now_ms);
    rs.showcase.va_stage = 0U;
    rs.showcase.silent_find_my = false;
    rs.showcase.silent_alarm = false;
    rs.nav.clear_quick_actions();
    rs.showcase.screensaver_style_override = static_cast<int8_t>(style_idx);

    const bool is_photo = (style_idx == find_pref_option_index(kPrefOptsScreensaverStyle, "Photo Frame"));
    bool enter_ss = false;
    bool refresh_ss = false;
    if (rs.nav.display_power_state == 1) {
      refresh_ss = true;
      if (is_photo) {
        display_lifecycle().refresh_standby_entered_ms(now_ms, rs.nav.standby_entered_ms);
      }
    } else {
      display_lifecycle().on_enter_screensaver(
          now_ms, rs.nav.display_power_state, rs.nav.sleep_start_time, rs.nav.standby_entered_ms, true);
      enter_ss = true;
    }
    bool fetch_photo = false;
    if (is_photo && !area_ctx_state().screensaver_photo_url.empty()) {
      rs.music.screensaver_photo_failed = false;
      fetch_photo = true;
    }
    finish_showcase_effects(now_ms, false, false, enter_ss, refresh_ss, false,
                            /*sync_brightness=*/true, /*apply_power=*/true,
                            fetch_photo, false, false, true, true);
    return true;
  }

  // showcase:weather:<condition>
  if (starts_with(sub, "weather:")) {
    const int cond_idx = match_weather_sim_idx(sub.substr(8U));
    if (cond_idx < 0) return false;

    if (!from_reel) rs.showcase.reel_active = false;
    rs.showcase.touch_keep_awake(now_ms);
    rs.showcase.weather_sim_override = static_cast<int8_t>(cond_idx);
    weather_sim_dirty() = true;
    record_ambient_frame_ms(0);
    finish_showcase_effects(now_ms, false, false, false, false, false, false,
                            /*apply_power=*/true, false, false, /*ensure_anim_poller=*/true,
                            true, rs.nav.display_power_state != 2);
    return true;
  }

  // showcase:clock:<style>
  if (starts_with(sub, "clock:")) {
    const int face_idx = match_clock_face_idx(sub.substr(6U));
    if (face_idx < 0) return false;

    if (!from_reel) rs.showcase.reel_active = false;
    rs.showcase.touch_keep_awake(now_ms);
    rs.showcase.clock_face_override = static_cast<int8_t>(face_idx);
    (void)navigate_route("app:clock", now_ms);
    const bool wake_disp = (rs.nav.display_power_state != 0 || !rt_.panel_is_on);
    finish_showcase_effects(now_ms, wake_disp, false, false, false, false, false,
                            /*apply_power=*/true, false, false, /*ensure_anim_poller=*/true,
                            true, true);
    return true;
  }

  // showcase:theme:<preset|#RRGGBB>
  if (starts_with(sub, "theme:")) {
    const std::string_view arg = trim_ascii_ws(sub.substr(6U));
    if (arg.empty()) return false;

    uint8_t mode = 0U;
    uint32_t rgb = rs.showcase.theme_override_rgb;
    if (ascii_ieq(arg, "steel blue") || ascii_ieq(arg, "steel_blue")) {
      mode = static_cast<uint8_t>(ShowcaseThemeMode::STEEL_BLUE);
    } else if (ascii_ieq(arg, "pink")) {
      mode = static_cast<uint8_t>(ShowcaseThemeMode::PINK);
    } else if (ascii_ieq(arg, "blue")) {
      mode = static_cast<uint8_t>(ShowcaseThemeMode::BLUE);
    } else if (ascii_ieq(arg, "green")) {
      mode = static_cast<uint8_t>(ShowcaseThemeMode::GREEN);
    } else if (parse_hex6_rgb_sv(arg, rgb)) {
      mode = static_cast<uint8_t>(ShowcaseThemeMode::CUSTOM_RGB);
    } else if (ascii_ieq(arg, "off") || ascii_ieq(arg, "default") || ascii_ieq(arg, "reset")) {
      mode = static_cast<uint8_t>(ShowcaseThemeMode::NONE);
    } else {
      return false;
    }

    if (!from_reel) rs.showcase.reel_active = false;
    rs.showcase.touch_keep_awake(now_ms);
    rs.showcase.theme_override_mode = mode;
    if (mode == static_cast<uint8_t>(ShowcaseThemeMode::CUSTOM_RGB)) {
      rs.showcase.theme_override_rgb = rgb;
    }
    if (rt_.theme_primary != nullptr) {
      apply_effective_theme_slots(rs, prefs, now_ms, rt_.theme_primary);
    }
    finish_showcase_effects(now_ms, false, false, false, false, /*apply_theme=*/true, false,
                            /*apply_power=*/true, false, false, false, true,
                            rs.nav.display_power_state != 2);
    return true;
  }

  // showcase:brightness:<1..100|0>
  if (starts_with(sub, "brightness:")) {
    uint32_t pct = 0U;
    if (!parse_uint_sv(sub.substr(11U), pct)) return false;

    if (!from_reel) rs.showcase.reel_active = false;
    rs.showcase.touch_keep_awake(now_ms);
    rs.showcase.brightness_override_pct = (pct == 0U) ? 0U : static_cast<uint8_t>(std::clamp<uint32_t>(pct, 1U, 100U));
    finish_showcase_effects(now_ms, false, false, false, false, false,
                            /*sync_brightness=*/true, /*apply_power=*/true,
                            false, false, false, false, false);
    return true;
  }

  // showcase:timer:<sec|off>
  if (starts_with(sub, "timer:")) {
    const std::string_view arg = trim_ascii_ws(sub.substr(6U));
    if (ascii_ieq(arg, "off")) {
      if (!from_reel) rs.showcase.reel_active = false;
      rs.showcase.touch_keep_awake(now_ms);
      if (rs.showcase.timer_owned) {
        rs.showcase.timer_owned = false;
        reset_showcase_timer_slot0();
      }
      finish_showcase_effects(now_ms, false, false, false, false, false, false,
                              /*apply_power=*/true, false, false, false, true,
                              rs.nav.display_power_state != 2);
      return true;
    }

    uint32_t raw_sec = 0U;
    if (!parse_uint_sv(arg, raw_sec)) return false;
    const int sec = static_cast<int>(std::clamp<uint32_t>(raw_sec, 5U, 3600U));

    if (!from_reel) rs.showcase.reel_active = false;
    rs.showcase.touch_keep_awake(now_ms);
    auto &s0 = timer_slots()[0];
    auto &saved = saved_showcase_timer_slot0();
    if (!rs.showcase.timer_owned) {
      saved.valid = true;
      saved.paused = s0.paused;
      saved.duration_sec = s0.duration_sec;
      saved.remaining_sec = s0.remaining_sec;
      saved.name = s0.name;
    }
    s0.duration_sec = sec;
    s0.remaining_sec = sec;
    s0.running = true;
    s0.paused = false;
    s0.target_ms = now_ms + static_cast<uint32_t>(sec) * 1000U;
    s0.name.clear();
    rs.showcase.timer_owned = true;
    sync_multi_timer_state();
    finish_showcase_effects(now_ms, false, false, false, false, false, false,
                            /*apply_power=*/true, false, false, false, true,
                            rs.nav.display_power_state != 2);
    return true;
  }

  // showcase:stopwatch:<start|stop|reset>
  if (starts_with(sub, "stopwatch:")) {
    const std::string_view arg = trim_ascii_ws(sub.substr(10U));
    if (ascii_ieq(arg, "start")) {
      if (!from_reel) rs.showcase.reel_active = false;
      rs.showcase.touch_keep_awake(now_ms);
      if (!rs.stopwatch.running) {
        rs.stopwatch.start_time_ms = now_ms - rs.stopwatch.elapsed_ms;
        rs.stopwatch.running = true;
        rs.stopwatch.started_in_analog =
            (rs.nav.gui_page == PageId::TOOLS && rs.nav.tools_subpage == ToolsSubpage::STOPWATCH);
      }
      rs.showcase.stopwatch_owned = true;
      finish_showcase_effects(now_ms, false, false, false, false, false, false,
                              /*apply_power=*/true, false, false, /*ensure_anim_poller=*/true,
                              true, rs.nav.display_power_state != 2);
      return true;
    }
    if (ascii_ieq(arg, "stop")) {
      if (!from_reel) rs.showcase.reel_active = false;
      rs.showcase.touch_keep_awake(now_ms);
      if (rs.stopwatch.running) {
        rs.stopwatch.elapsed_ms = static_cast<uint32_t>(now_ms - rs.stopwatch.start_time_ms);
        rs.stopwatch.running = false;
      }
      rs.showcase.stopwatch_owned = true;
      finish_showcase_effects(now_ms, false, false, false, false, false, false,
                              /*apply_power=*/true, false, false, false, true,
                              rs.nav.display_power_state != 2);
      return true;
    }
    if (ascii_ieq(arg, "reset")) {
      if (!from_reel) rs.showcase.reel_active = false;
      rs.showcase.touch_keep_awake(now_ms);
      rs.stopwatch.reset();
      rs.showcase.stopwatch_owned = false;
      finish_showcase_effects(now_ms, false, false, false, false, false, false,
                              /*apply_power=*/true, false, false, false, true,
                              rs.nav.display_power_state != 2);
      return true;
    }
    return false;
  }

  // showcase:roll (silent Dice roll or Coin flip animation — zero speaker SFX)
  if (ascii_ieq(sub, "roll")) {
    if (!from_reel) rs.showcase.reel_active = false;
    rs.showcase.touch_keep_awake(now_ms);
    if (rs.nav.gui_page == PageId::TOOLS && rs.nav.tools_subpage == ToolsSubpage::COIN_FLIP) {
      trigger_coin_flip(now_ms, next_showcase_rng(now_ms));
    } else {
      if (rs.nav.gui_page != PageId::TOOLS || rs.nav.tools_subpage != ToolsSubpage::DICE) {
        (void)navigate_route("tools:dice", now_ms);
      }
      trigger_dice_roll(now_ms, next_showcase_rng(now_ms), next_showcase_rng(now_ms ^ 0x9E3779B9U));
    }
    const bool wake_disp = (rs.nav.display_power_state != 0 || !rt_.panel_is_on);
    finish_showcase_effects(now_ms, wake_disp, false, false, false, false, false,
                            /*apply_power=*/true, false, false, /*ensure_anim_poller=*/true,
                            true, true);
    return true;
  }

  // showcase:find_my:<on|off>
  if (starts_with(sub, "find_my:")) {
    const std::string_view arg = trim_ascii_ws(sub.substr(8U));
    const bool turn_on = ascii_ieq(arg, "on");
    const bool turn_off = ascii_ieq(arg, "off");
    if (!turn_on && !turn_off) return false;

    if (!from_reel) rs.showcase.reel_active = false;
    rs.showcase.touch_keep_awake(now_ms);
    rs.showcase.silent_find_my = turn_on;
    bool wake_disp = false;
    if (turn_on) {
      rs.showcase.silent_alarm = false;
      rs.showcase.va_stage = 0U;
      if (rs.nav.display_power_state != 0 || !rt_.panel_is_on) {
        wake_disp = true;
      }
    }
    finish_showcase_effects(now_ms, wake_disp, false, false, false, false, false,
                            /*apply_power=*/true, false, false, turn_on, true, true);
    return true;
  }

  // showcase:alarm:<on|off>
  if (starts_with(sub, "alarm:")) {
    const std::string_view arg = trim_ascii_ws(sub.substr(6U));
    const bool turn_on = ascii_ieq(arg, "on");
    const bool turn_off = ascii_ieq(arg, "off");
    if (!turn_on && !turn_off) return false;

    if (!from_reel) rs.showcase.reel_active = false;
    rs.showcase.touch_keep_awake(now_ms);
    rs.showcase.silent_alarm = turn_on;
    bool wake_disp = false;
    if (turn_on) {
      rs.showcase.silent_find_my = false;
      rs.showcase.va_stage = 0U;
      if (rs.nav.display_power_state != 0 || !rt_.panel_is_on) {
        wake_disp = true;
      }
    }
    finish_showcase_effects(now_ms, wake_disp, false, false, false, false, false,
                            /*apply_power=*/true, false, false, turn_on, true, true);
    return true;
  }

  // showcase:reel or showcase:reel:<sec>
  if (ascii_ieq(sub, "reel") || starts_with(sub, "reel:")) {
    uint32_t dwell_sec = ShowcaseState::kDefaultReelDwellSec;
    if (starts_with(sub, "reel:")) {
      if (!parse_uint_sv(sub.substr(5U), dwell_sec)) return false;
    }
    const uint8_t clamped_dwell = static_cast<uint8_t>(std::clamp<uint32_t>(
        dwell_sec, ShowcaseState::kMinReelDwellSec, ShowcaseState::kMaxReelDwellSec));
    rs.showcase.touch_keep_awake(now_ms);
    rs.showcase.reel_active = true;
    rs.showcase.reel_dwell_sec = clamped_dwell;
    const uint8_t first_step = find_next_eligible_reel_step(0U, rs, rt_);
    return apply_reel_step(*this, first_step, now_ms);
  }

  return false;
}

}  // namespace latter_ui
