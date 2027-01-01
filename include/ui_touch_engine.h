#pragma once

// ==============================================================================
// Latter Compiled On-Device Touch, Rotary & Hit-Table Input Engine
// (include/ui_touch_engine.h)
// Pure C++20 UI touch engine header — zero ESPHome or HAL includes; compiles standalone on
// both ESP32 and 9-geometry host tests.
// ==============================================================================

#include "state/device_runtime_state.h"
#include "ui_cadence.h"
#include "ui_compositor.h"
#include "ui_hit_table.h"
#include "ui_layout.h"
#include "ui_types.h"
#include "ui_widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace latter_ui {

int compute_touch_context(
    const latter_core::DeviceRuntimeState &rs = latter_core::runtime_state()) noexcept;

inline bool HitEvent::allow(uint32_t override_ms) const noexcept {
  return touch_allow_tap(now_ms, (override_ms != 0U) ? override_ms : cooldown_ms, target_key);
}

struct UiTouchRuntime {
  const char *friendly_name{""};
  const char *fw_version{""};
  std::string fw_latest_version{};
  bool usb_connected{false};
  bool panel_is_on{true};
  bool local_mp_playing{false};
  mutable float local_mp_volume{0.6f};
  int album_art_w{0};
  std::string track_title{};
  std::string track_artist{};
  std::string track_album{};
  bool time_valid{false};
  int time_year{2026};
  int time_month{1};
  int time_day{1};
  int time_hour{-1};
  int time_minute{-1};
  int time_day_of_week{-1};
  uint32_t time_epoch{0};

  UiThemeSlot theme_primary{};

  void schedule_disp() const {
    (void)latter_core::ui_bridge().invalidate_band(latter_core::UiBandTarget::FullNow);
  }
  void schedule_band_disp(int y0, int y1) const {
    (void)latter_core::ui_bridge().invalidate_band(
        latter_core::UiBandTarget::CustomY, false, y0, y1);
  }
  void schedule_slider_band_disp(const HitRegion &sl) const {
    const int by0 = std::max(0, static_cast<int>(sl.y0) - 2);
    const int by1 = std::min(SCREEN_H - 1, static_cast<int>(sl.y1) + 2);
    schedule_band_disp(by0, by1);
  }
  void sync_display_brightness(bool preview_skip_publish = false) const {
    latter_core::runtime_state().nav.bench_raw_bri = -1;
    latter_core::latter_runtime().sync_display_brightness(preview_skip_publish);
  }
  void sync_remote_session_if_changed(const latter_core::DeviceRuntimeState &rs) const {
    const int rem_act =
        (rs.nav.gui_page == latter_core::PageId::REMOTE && !rs.nav.is_hibernating) ? 1 : 0;
    if (rem_act != rs.nav.last_pub_remote_active) {
      latter_core::latter_runtime().publish_display_state();
    }
  }
  void apply_power_policy() const { latter_core::latter_runtime().apply_power_policy(); }

  std::string_view select_opt(latter_core::PrefKey pk) const noexcept;
  void set_select_opt(latter_core::PrefKey pk, std::string_view opt) const;
  bool sw_state(latter_core::PrefKey pk) const noexcept;
  void sw_toggle(latter_core::PrefKey pk) const;
  float num_val(latter_core::PrefKey pk) const noexcept;
  void preview_num_val(latter_core::PrefKey pk, float v) const noexcept;
  void set_num_val(latter_core::PrefKey pk, float v, bool force_emit = false) const;
  int speaker_vol_pct() const noexcept;
  void set_speaker_vol_pct(int pct) const;
};

template <typename ColorT>
inline void apply_effective_theme_preset(const latter_core::DeviceRuntimeState &rs,
                                         const latter_core::PersistedDevicePrefs &prefs,
                                         uint32_t now_ms,
                                         ColorT &out_primary) noexcept {
#if LATTER_HAS_SHOWCASE
  if (rs.showcase.is_active(now_ms) && rs.showcase.theme_override_mode != 0U) {
    switch (static_cast<latter_core::ShowcaseThemeMode>(rs.showcase.theme_override_mode)) {
      case latter_core::ShowcaseThemeMode::CUSTOM_RGB:
        out_primary = static_cast<ColorT>(rgb24_to_ui_color(rs.showcase.theme_override_rgb));
        return;
      case latter_core::ShowcaseThemeMode::PINK:
        out_primary = ColorT{168, 120, 132};
        return;
      case latter_core::ShowcaseThemeMode::GREEN:
        out_primary = ColorT{66, 116, 83};
        return;
      case latter_core::ShowcaseThemeMode::BLUE:
        out_primary = ColorT{69, 110, 138};
        return;
      case latter_core::ShowcaseThemeMode::STEEL_BLUE:
      default:
        out_primary = ColorT{107, 142, 158};
        return;
    }
  }
#else
  (void)rs;
  (void)now_ms;
#endif
  const std::string_view p(latter_core::pref_accent_color_cstr(prefs));
  if (p == "custom") {
    out_primary = static_cast<ColorT>(rgb24_to_ui_color(prefs.custom_theme_rgb));
  } else if (p == "pink") {
    out_primary = ColorT{168, 120, 132};
  } else if (p == "green") {
    out_primary = ColorT{66, 116, 83};
  } else if (p == "blue") {
    out_primary = ColorT{69, 110, 138};
  } else {
    out_primary = ColorT{107, 142, 158};
  }
}

inline void apply_effective_theme_slots(const latter_core::DeviceRuntimeState &rs,
                                        const latter_core::PersistedDevicePrefs &prefs,
                                        uint32_t now_ms,
                                        UiThemeSlot out_primary) noexcept {
  UiColor p{};
  apply_effective_theme_preset(rs, prefs, now_ms, p);
  out_primary.assign(p);
}

void activate_music_peer_tab(latter_core::MusicView target, uint32_t now_ms, bool immediate_fetch = false);
void enter_music_drilldown(latter_core::MusicView tab, latter_core::MusicDrilldown drill, uint32_t now_ms);
void request_music_lyrics_refresh(const std::string &track_key, const std::string &speaker_entity,
                                  uint32_t now_ms);

class TouchGestureEngine {
 public:
  UiTouchRuntime &runtime() { return rt_; }
  const UiTouchRuntime &runtime() const { return rt_; }

  void on_touch_frame(const latter_core::TouchFrame &frame);
  void on_touch_down(int tx, int ty, uint32_t now_ms);
  void on_touch_move(int tx, int ty, uint32_t now_ms);
  void on_touch_up(uint32_t now_ms);
  void tick(uint32_t now_ms, bool from_render_frame = false);
  void navigate_home(uint32_t now_ms);
  void navigate_to_start_screen(uint32_t now_ms);
  bool navigate_route(std::string_view token, uint32_t now_ms);
  bool execute_device_ui_command(std::string_view cmd, uint32_t now_ms);
  bool clear_showcase(uint32_t now_ms, bool return_to_start_on_reel = true,
                      bool apply_runtime_effects = true);
  bool tick_showcase(uint32_t now_ms);
  void clear_game_drag_state() noexcept {
    blocks_drag_active_ = false;
    blocks_drag_stepped_ = false;
  }
  void set_wheel_drag_dirty(bool v = true) noexcept { wheel_drag_dirty_ = v; }
  void begin_blocks_drag(int x, int y) noexcept {
    blocks_drag_x_ = x;
    blocks_drag_y_ = y;
    blocks_drag_active_ = true;
    blocks_drag_stepped_ = false;
  }
  bool blocks_drag_stepped() const noexcept { return blocks_drag_stepped_; }
  void scrub_security_modals(bool schedule_redraw = false);

  void launch_dock_app(int chosen_app, uint32_t now_ms) {
    launch_dock_app_(chosen_app, latter_core::runtime_state(), rt_, now_ms);
  }
  bool return_from_shortcut_origin(uint32_t now_ms) {
    return return_from_shortcut_origin_(latter_core::runtime_state(), rt_, now_ms);
  }
  void activate_shortcut_item(const latter_core::ShortcutItem &item,
                              latter_core::ShortcutOrigin origin,
                              uint32_t now_ms) {
    activate_shortcut_item_(item, origin, latter_core::runtime_state(), rt_, now_ms);
  }
  static void execute_area_action() { do_execute_area_action_(); }

  void teardown_before_remote_nav_(latter_core::DeviceRuntimeState &rs, uint32_t now_ms, bool target_is_camera);
  bool execute_device_ui_command_impl_(std::string_view cmd, uint32_t now_ms, bool from_reel);
  bool try_commit_long_press_(uint32_t now_ms);
  bool try_commit_home_swipe_only_(bool is_release, uint32_t now_ms);
  bool try_commit_kinematic_swipe_(bool is_release, uint32_t now_ms);
  bool handle_pin_pad_tap(int tx, int ty, uint32_t now_ms);
  bool gate_or_dispatch_area_action(const std::string &domain_or_entity,
                                    const std::string &action, int level,
                                    const char *pin_prompt, uint32_t now_ms,
                                    std::string_view success_feedback = "");
  bool gate_or_dispatch_alarm_action(const std::string &action, uint32_t now_ms,
                                     std::string_view success_feedback = "");
  bool gate_or_dispatch_doorbell_unlock(uint32_t now_ms);

  bool handle_tap_nav_and_takeovers_(int tx, int ty, uint32_t now_ms, const HitRegion *hit, uint16_t hit_wid);
  static bool open_entity_inspector_from_shortcut_(const latter_core::ShortcutItem &item,
                                                   latter_core::ShortcutOrigin origin,
                                                   latter_core::DeviceRuntimeState &rs,
                                                   const UiTouchRuntime &rt,
                                                   uint32_t now_ms);

 private:
  friend struct UiTouchRuntime;

  struct ScopedRemoteSessionSync {
    TouchGestureEngine &eng;
    explicit ScopedRemoteSessionSync(TouchGestureEngine &e) noexcept : eng(e) {
      if (eng.remote_sync_depth_++ == 0U) {
        const auto &rs = latter_core::runtime_state();
        eng.remote_sync_entry_active_ =
            (rs.nav.gui_page == latter_core::PageId::REMOTE && !rs.nav.is_hibernating);
      }
    }
    ~ScopedRemoteSessionSync() {
      if (--eng.remote_sync_depth_ == 0U) {
        const auto &rs = latter_core::runtime_state();
        eng.rt_.sync_remote_session_if_changed(rs);
      }
    }
  };

  HitEvent make_hit_event_(int page_id, int tx, int ty, uint32_t now_ms,
                           const HitRegion *hit, bool is_long_press = false) noexcept;
  void apply_hit_outcome_(HitOutcome out, const HitEvent &ev, bool is_touch_down);

  static void scrub_pin_and_pending_(TouchGestureEngine &eng, latter_core::DeviceRuntimeState &rs,
                                     bool clear_feedback_and_shortcut = true);
  static bool allow_active_touch_down_(TouchGestureEngine &eng, int tx, int ty, uint32_t now_ms);
  static bool handle_down_takeovers_(TouchGestureEngine &eng, int tx, int ty, uint32_t now_ms);
  static void handle_quick_actions_release_(TouchGestureEngine &eng, uint32_t now_ms,
                                            const HitRegion *start_slider);
  static void handle_down_alert_overlay_(TouchGestureEngine &eng, int tx, int ty, uint32_t now_ms);

  static void do_execute_area_action_();
  static void apply_optimistic_shortcut_feedback_(const std::string &entity_id,
                                                  const std::string &action,
                                                  const std::string &label,
                                                  latter_core::DeviceRuntimeState &rs,
                                                  uint32_t now_ms);
  static void activate_shortcut_item_(const latter_core::ShortcutItem &item,
                                      latter_core::ShortcutOrigin origin,
                                      latter_core::DeviceRuntimeState &rs,
                                      const UiTouchRuntime &rt,
                                      uint32_t now_ms);
  static void launch_dock_app_(int chosen_app, latter_core::DeviceRuntimeState &rs,
                               const UiTouchRuntime &rt, uint32_t now_ms);
  static void enter_settings_route_(latter_core::RouteId route_id,
                                    latter_core::ShortcutOrigin origin,
                                    latter_core::DeviceRuntimeState &rs,
                                    const UiTouchRuntime &rt,
                                    uint32_t now_ms);
  static void launch_shortcut_route_(latter_core::RouteId route_id,
                                     latter_core::ShortcutOrigin origin,
                                     latter_core::DeviceRuntimeState &rs,
                                     const UiTouchRuntime &rt,
                                     uint32_t now_ms);
  static bool return_from_shortcut_origin_(latter_core::DeviceRuntimeState &rs,
                                           const UiTouchRuntime &rt,
                                           uint32_t now_ms);

  UiTouchRuntime rt_{};
  uint32_t last_touch_activity_ms_{0};
  uint32_t last_drag_sleep_rst_ms_{0};
  bool wheel_drag_dirty_{false};
  bool pending_doorbell_unlock_{false};
  int music_scroll_last_y_{0};
  int blocks_drag_x_{0};
  int blocks_drag_y_{0};
  bool blocks_drag_active_{false};
  bool blocks_drag_stepped_{false};
  uint8_t remote_sync_depth_{0U};
  bool remote_sync_entry_active_{false};
  std::string pending_pin_feedback_{};
};

TouchGestureEngine &touch_engine();

}  // namespace latter_ui
