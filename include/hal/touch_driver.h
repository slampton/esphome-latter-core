#pragma once

// ==============================================================================
// Latter Pluggable HAL Interface: Capacitive Touch Driver (include/hal/touch_driver.h)
// ==============================================================================
// Pure virtual, zero-allocation interface decoupled from ESPHome & UI headers.
// Concrete driver implementations live flat under components/latter_core/.
// ==============================================================================

#include <cstdint>

#if __has_include("latter_touch_types.h")
#include "latter_touch_types.h"
#else
#include "../latter_touch_types.h"
#endif

namespace latter_core::hal {

class ITouchDriver {
 public:
  virtual ~ITouchDriver() = default;
  virtual const char *name() const noexcept = 0;
  virtual uint8_t max_points() const noexcept = 0;
  virtual bool is_ready() const noexcept = 0;
  virtual void pump() noexcept = 0;
  virtual void set_sleep_mode(bool sleep) noexcept = 0;
  virtual void recover_if_failed(uint32_t now_ms) noexcept = 0;
  virtual void prepare_for_restart() noexcept = 0;
  virtual TouchFrame last_frame() const noexcept = 0;
};

class NullTouchDriver final : public ITouchDriver {
 public:
  const char *name() const noexcept override { return "none"; }
  uint8_t max_points() const noexcept override { return 0U; }
  bool is_ready() const noexcept override { return false; }
  void pump() noexcept override {}
  void set_sleep_mode(bool) noexcept override {}
  void recover_if_failed(uint32_t) noexcept override {}
  void prepare_for_restart() noexcept override {}
  TouchFrame last_frame() const noexcept override { return TouchFrame{}; }
};

}  // namespace latter_core::hal
