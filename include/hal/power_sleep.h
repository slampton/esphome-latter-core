#pragma once

// ==============================================================================
// Latter Pluggable HAL Interface: SoC Power & Sleep HAL (include/hal/power_sleep.h)
// ==============================================================================
// Pure virtual, zero-allocation interface isolating SoC-specific light sleep,
// quiet-loop pacing, wake-grace windows, and declarative deep-sleep GPIO holds.
// Concrete implementations live flat under components/latter_core/pm_light_sleep.cpp.
// ==============================================================================

#include <cstddef>
#include <cstdint>

namespace latter_core::hal {

struct HibernateHoldPin {
  int8_t gpio{-1};
  uint8_t level{0U};  // 0 = LOW, 1 = HIGH
};

inline constexpr size_t kMaxHibernateHoldPins = 12U;

class IPowerSleepHal {
 public:
  virtual ~IPowerSleepHal() = default;
  virtual const char *name() const noexcept = 0;
  virtual void init() noexcept = 0;
  virtual void apply(bool stay_awake, uint32_t wake_mask) noexcept = 0;
  virtual void poll_loop(uint32_t now_ms) noexcept = 0;
  virtual void arm_wake_grace(uint32_t now_ms) noexcept = 0;
  virtual void configure_hibernate_holds(const HibernateHoldPin *pins, size_t count) noexcept = 0;
  virtual void release_deep_sleep_holds() noexcept = 0;
  virtual void apply_deep_sleep_holds() noexcept = 0;
  virtual void release_pwr_key_wake_pad() noexcept = 0;
  virtual void prepare_for_deep_sleep() noexcept = 0;
  virtual void enter_deep_sleep(int32_t sec_until_alarm) noexcept = 0;
  virtual void note_imu(bool armed, uint32_t events) noexcept = 0;
};

class NullPowerSleepHal final : public IPowerSleepHal {
 public:
  const char *name() const noexcept override { return "none"; }
  void init() noexcept override {}
  void apply(bool, uint32_t) noexcept override {}
  void poll_loop(uint32_t) noexcept override {}
  void arm_wake_grace(uint32_t) noexcept override {}
  void configure_hibernate_holds(const HibernateHoldPin *, size_t) noexcept override {}
  void release_deep_sleep_holds() noexcept override {}
  void apply_deep_sleep_holds() noexcept override {}
  void release_pwr_key_wake_pad() noexcept override {}
  void prepare_for_deep_sleep() noexcept override {}
  void enter_deep_sleep(int32_t) noexcept override {}
  void note_imu(bool, uint32_t) noexcept override {}
};

}  // namespace latter_core::hal
