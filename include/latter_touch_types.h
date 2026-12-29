#pragma once

// ==============================================================================
// Latter Core Pure Leaf Multi-Touch Types (include/latter_touch_types.h)
// ==============================================================================
// Zero project includes. Shared across Touch HAL drivers (include/hal/touch_driver.h,
// include/hal_touch.h), ILatterRuntime/IUiBridge (include/latter_runtime_iface.h),
// and UI touch gesture recognition (include/ui_hit_table.h, include/ui_touch_engine.h).
// ==============================================================================

#include <cstdint>

namespace latter_core {

struct TouchPointState {
  uint8_t id{0U};
  int16_t x{0};
  int16_t y{0};
  bool down{false};
};

struct TouchFrame {
  static constexpr uint8_t kMaxPoints = 5U;

  TouchPointState points[kMaxPoints]{};
  uint8_t count{0U};
  uint32_t ts_ms{0U};

  constexpr bool empty() const noexcept { return count == 0U; }

  constexpr bool has_point(uint8_t idx) const noexcept {
    return idx < count && idx < kMaxPoints && points[idx].down;
  }

  constexpr const TouchPointState *find_id(uint8_t point_id) const noexcept {
    const uint8_t lim = (count < kMaxPoints) ? count : kMaxPoints;
    for (uint8_t i = 0U; i < lim; ++i) {
      if (points[i].down && points[i].id == point_id) {
        return &points[i];
      }
    }
    return nullptr;
  }
};

}  // namespace latter_core
