#pragma once

// ==============================================================================
// Latter Polymorphic Zero-Heap On-Device App Module Registry (D-101)
// (include/ui_app_module.h)
// Pure C++20 UI header — zero ESPHome, HAL, or sibling ui_* includes so the
// coarse include DAG stays strictly acyclic.
// Every on-device page_*.cpp registers a static zero-heap IApp singleton
// owning its render(), state_rev(), on_swipe(), on_hit(), on_pinch(),
// on_hardware_button(), on_enter()/on_exit(), and evict_psram().
// ==============================================================================

#include "state/device_runtime_state.h"
#include "ui_types.h"

#include <cstddef>
#include <cstdint>

namespace latter_ui {

struct Rgb565Surface;
struct UiFrameContext;
struct HitRegion;
struct UiTouchRuntime;
class TouchGestureEngine;

struct SwipeEvent {
  int start_x{0};
  int start_y{0};
  int dx{0};
  int dy{0};
  int h_dir{0};
  int v_dir{0};
  uint32_t now_ms{0U};
  bool is_release{false};
  bool blocks_drag_stepped{false};
  const UiTouchRuntime *rt{nullptr};
};

enum class HitOutcome : uint8_t {
  Ignored        = 0,  // Unhandled; leaves tap debounce timestamp & display dirty state untouched
  NoRedraw       = 1,  // Handled + commit debounce (caller already scheduled band/scroll or no redraw)
  Schedule       = 2,  // Handled + commit debounce + rt.schedule_disp()
  DirtyFull      = 3,  // Handled + commit debounce + mark_dirty_full() + rt.schedule_disp()
  WakeNoDebounce = 4,  // Handled without committing debounce + mark_dirty_full() + rt.schedule_disp()
  KeepGesture    = 5,  // on_touch_down: handled while keeping gesture active for drag/repeat/hold
};

struct HitEvent {
  int tx{0};
  int ty{0};
  uint32_t now_ms{0U};
  const HitRegion *hit{nullptr};
  uint16_t widget_id{0U};
  bool is_long_press{false};
  TouchGestureEngine *engine{nullptr};
  int16_t param{0};
  int8_t slot_idx{-1};
  WidgetPart part{WidgetPart::Primary};
  uint32_t target_key{0U};
  uint32_t cooldown_ms{110U};

  bool allow(uint32_t override_ms = 0U) const noexcept;
};

struct PinchEvent {
  int16_t start_cx{0};
  int16_t start_cy{0};
  int16_t cx{0};
  int16_t cy{0};
  float scale{1.0f};
  uint32_t now_ms{0U};
  bool ended{false};
  const UiTouchRuntime *rt{nullptr};
  int16_t pan_dx{0};
  int16_t pan_dy{0};
  uint8_t finger_count{0U};
};

struct HardwareButtonEvent {
  latter_core::HardwareButtonKind kind{latter_core::HardwareButtonKind::Action};
  uint32_t now_ms{0U};
};

class IApp {
 public:
  virtual ~IApp() = default;

  // Capability & compositor chrome traits
  virtual uint32_t required_caps() const noexcept { return 0U; }
  virtual bool has_mode_bar() const noexcept { return false; }
  virtual bool compositor_paints_backdrop() const noexcept { return true; }
  virtual bool owns_live_backdrop() const noexcept { return false; }
  virtual bool uses_wallpaper_backdrop() const noexcept { return false; }
  virtual bool is_at_root(const latter_core::DeviceRuntimeState &rs,
                          const latter_core::PersistedDevicePrefs &p) const noexcept {
    (void)rs;
    (void)p;
    return true;
  }
  virtual bool shows_hhmm(int subpage) const noexcept {
    (void)subpage;
    return false;
  }

  // Runtime power, sensor, audio, cadence & lifecycle hooks
  virtual bool keeps_awake(const latter_core::DeviceRuntimeState &rs) const noexcept {
    (void)rs;
    return false;
  }
  virtual bool needs_imu_gyro(const latter_core::DeviceRuntimeState &rs) const noexcept {
    (void)rs;
    return false;
  }
  virtual bool needs_audio_path(const latter_core::DeviceRuntimeState &rs) const noexcept {
    (void)rs;
    return false;
  }
  virtual bool needs_anim(const latter_core::DeviceRuntimeState &rs,
                          uint32_t now_ms) const noexcept {
    (void)rs;
    (void)now_ms;
    return false;
  }
  virtual bool check_idle_timeout(latter_core::DeviceRuntimeState &rs,
                                  uint32_t touch_idle_ms,
                                  uint32_t now_ms) noexcept {
    (void)rs;
    (void)touch_idle_ms;
    (void)now_ms;
    return false;
  }
  virtual void on_enter(uint32_t now_ms) noexcept { (void)now_ms; }
  virtual void on_exit(uint32_t now_ms) noexcept { (void)now_ms; }
  virtual void on_sleep_teardown() noexcept {}
  virtual void evict_psram() noexcept {}

  // Per-app monotonic state revision, live-second cadence & rendering
  virtual uint32_t state_rev(const UiFrameContext &ctx) const noexcept = 0;
  virtual bool live_sec_active(const UiFrameContext &ctx) const noexcept {
    (void)ctx;
    return false;
  }
  virtual void render(Rgb565Surface &it, const UiFrameContext &ctx) = 0;

  // Per-app touch context & input dispatch
  virtual void touch_context_bits(const latter_core::DeviceRuntimeState &rs,
                                  int &out_sub, int &out_drill) const noexcept {
    (void)rs;
    out_sub = 0;
    out_drill = 0;
  }
  virtual HitOutcome on_touch_down(const HitEvent &ev) {
    (void)ev;
    return HitOutcome::Ignored;
  }
  virtual HitOutcome on_hit(const HitEvent &ev) {
    (void)ev;
    return HitOutcome::Ignored;
  }
  virtual bool on_long_press(const HitEvent &ev) {
    (void)ev;
    return false;
  }
  virtual bool on_swipe(const SwipeEvent &ev) {
    (void)ev;
    return false;
  }
  virtual bool on_pinch(const PinchEvent &ev) {
    (void)ev;
    return false;
  }
  virtual bool on_hardware_button(const HardwareButtonEvent &ev) noexcept {
    (void)ev;
    return false;
  }
};

inline constexpr size_t kAppModuleCount = 14U;

inline constexpr bool is_valid_page_id(int page_id) noexcept {
  return page_id >= 0 && page_id < static_cast<int>(kAppModuleCount);
}

inline constexpr uint32_t current_board_app_caps() noexcept {
  return latter_core::kFirmwareProtoCapsMask |
         (LATTER_HAS_GAMES ? latter_core::kProtoCapGames : 0U);
}

// Static zero-heap module singletons (each defined in its owning page_*.cpp TU)
IApp &clock_app_module() noexcept;
IApp &home_app_module() noexcept;
IApp &music_app_module() noexcept;
IApp &games_app_module() noexcept;
IApp &system_app_module() noexcept;
IApp &weather_app_module() noexcept;
IApp &area_app_module() noexcept;
IApp &remote_app_module() noexcept;
IApp &tools_app_module() noexcept;
IApp &home_hub_app_module() noexcept;
IApp &time_app_module() noexcept;
IApp &pinned_app_module() noexcept;
IApp &calendar_app_module() noexcept;
IApp &cameras_app_module() noexcept;

// Static table lookup, route metadata, capability/role gating & lifecycle routing (page_router.cpp)
IApp &app_module(int page_id) noexcept;
const char *app_module_route(int page_id) noexcept;
IApp &active_app_module(
    const latter_core::DeviceRuntimeState &rs = latter_core::runtime_state()) noexcept;
bool can_launch_app_module(int page_id,
                           uint32_t device_caps = current_board_app_caps(),
                           uint8_t role_bit = 0x01U) noexcept;
void sync_tracked_active_page(int page_id) noexcept;
void notify_active_app_transition(int prev_page, int next_page, uint32_t now_ms) noexcept;
void evict_all_app_psram_caches() noexcept;

}  // namespace latter_ui
