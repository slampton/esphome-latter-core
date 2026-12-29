#pragma once

// ==============================================================================
// Latter Pluggable HAL Interface: IMU Driver (include/hal/imu_driver.h)
// ==============================================================================
// Pure virtual, zero-allocation interface for IMU power-mode switching,
// hardware Wake-on-Motion interrupt qualification, and hibernate shutdown.
// Concrete driver implementations live flat under components/latter_core/.
// ==============================================================================

#include <cstdint>

namespace latter_core {

enum class ImuPowerMode : uint8_t {
  Off = 0,
  AccelOnly = 1,
  AccelAndGyro = 2,
  WakeOnMotion = 3,
};

namespace hal {

class IImuDriver {
 public:
  virtual ~IImuDriver() = default;
  virtual const char *name() const noexcept = 0;
  virtual bool present() const noexcept = 0;
  virtual void set_power_mode(ImuPowerMode mode, uint32_t now_ms, bool speaker_enabled) noexcept = 0;
  virtual bool on_wom_interrupt(uint32_t now_ms) noexcept = 0;
  virtual void hibernate() noexcept = 0;
};

class NullImuDriver final : public IImuDriver {
 public:
  const char *name() const noexcept override { return "none"; }
  bool present() const noexcept override { return false; }
  void set_power_mode(ImuPowerMode, uint32_t, bool) noexcept override {}
  bool on_wom_interrupt(uint32_t) noexcept override { return false; }
  void hibernate() noexcept override {}
};

}  // namespace hal
}  // namespace latter_core
