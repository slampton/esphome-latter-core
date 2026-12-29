#pragma once

// ==============================================================================
// Latter Pluggable HAL Interface: Hardware RTC Driver (include/hal/rtc_driver.h)
// ==============================================================================
// Pure virtual, zero-allocation interface for battery-backed I2C RTC restore
// and drift-checked UTC clock synchronization.
// Concrete driver implementations live flat under components/latter_core/.
// ==============================================================================

namespace latter_core::hal {

class IRtcDriver {
 public:
  virtual ~IRtcDriver() = default;
  virtual const char *name() const noexcept = 0;
  virtual bool present() const noexcept = 0;
  virtual bool restore_system_clock() noexcept = 0;
  virtual bool sync_from_system_clock() noexcept = 0;
};

class NullRtcDriver final : public IRtcDriver {
 public:
  const char *name() const noexcept override { return "none"; }
  bool present() const noexcept override { return false; }
  bool restore_system_clock() noexcept override { return false; }
  bool sync_from_system_clock() noexcept override { return false; }
};

}  // namespace latter_core::hal
