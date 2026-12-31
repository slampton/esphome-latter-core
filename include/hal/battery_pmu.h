#pragma once

// ==============================================================================
// Latter Pluggable HAL Interface: Battery PMU Driver (include/hal/battery_pmu.h)
// ==============================================================================
// Pure virtual, zero-allocation interface for PMIC rail setup, boot battery
// cutoff guard, 1 Hz VBUS/charger/VBAT polling, thermal foldback, and hibernate.
// Concrete driver implementations live flat under components/latter_core/.
// ==============================================================================

#include <cstdint>

namespace latter_core::hal {

class IBatteryPmu {
 public:
  virtual ~IBatteryPmu() = default;
  virtual const char *name() const noexcept = 0;
  virtual bool present() const noexcept = 0;
  virtual void boot_battery_check() noexcept = 0;
  virtual void init() noexcept = 0;
  virtual void poll_1s(uint32_t now_ms, bool voice_active, bool audio_load,
                       int display_power_state) noexcept = 0;
  virtual bool read_die_temp_c(float &out_temp_c) noexcept = 0;
  virtual int read_gauge_pct() noexcept = 0;
  // Attempt PMIC-level rail cut for hibernate. May clamp `sec_until_alarm` to -1 when the
  // PMIC cannot keep rails awake for an alarm. Returns true only if power rails were cut
  // and SoC deep sleep should not be entered; returns false to fall through to
  // `IPowerSleepHal::enter_deep_sleep(sec_until_alarm)`.
  virtual bool power_off_for_hibernate(int32_t &sec_until_alarm) noexcept = 0;
};

class NullBatteryPmu final : public IBatteryPmu {
 public:
  const char *name() const noexcept override { return "none"; }
  bool present() const noexcept override { return false; }
  void boot_battery_check() noexcept override {}
  void init() noexcept override {}
  void poll_1s(uint32_t, bool, bool, int) noexcept override {}
  bool read_die_temp_c(float &out_temp_c) noexcept override {
    out_temp_c = 0.0f;
    return false;
  }
  int read_gauge_pct() noexcept override { return -1; }
  bool power_off_for_hibernate(int32_t &) noexcept override { return false; }
};

}  // namespace latter_core::hal
