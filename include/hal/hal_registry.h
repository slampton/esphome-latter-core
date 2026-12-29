#pragma once

// ==============================================================================
// Latter Zero-Alloc HAL Driver Registry (include/hal/hal_registry.h)
// ==============================================================================
// Non-owning singleton holding active driver instances for every pluggable HAL
// subsystem. Every slot defaults to a static Null* driver so call sites never
// need null checks or board-specific #ifdef branches.
// ==============================================================================

#include "audio_codec.h"
#include "battery_pmu.h"
#include "imu_driver.h"
#include "power_sleep.h"
#include "rtc_driver.h"
#include "touch_driver.h"

namespace latter_core::hal {

class HalRegistry {
 public:
  HalRegistry() noexcept { reset_to_defaults(); }

  void reset_to_defaults() noexcept {
    audio_codec_ = &null_audio_codec_();
    battery_pmu_ = &null_battery_pmu_();
    rtc_ = &null_rtc_();
    imu_ = &null_imu_();
    power_sleep_ = &null_power_sleep_();
    touch_ = &null_touch_();
  }

  void set_audio_codec(IAudioCodec *drv) noexcept {
    audio_codec_ = (drv != nullptr) ? drv : &null_audio_codec_();
  }
  void set_battery_pmu(IBatteryPmu *drv) noexcept {
    battery_pmu_ = (drv != nullptr) ? drv : &null_battery_pmu_();
  }
  void set_rtc(IRtcDriver *drv) noexcept {
    rtc_ = (drv != nullptr) ? drv : &null_rtc_();
  }
  void set_imu(IImuDriver *drv) noexcept {
    imu_ = (drv != nullptr) ? drv : &null_imu_();
  }
  void set_power_sleep(IPowerSleepHal *drv) noexcept {
    power_sleep_ = (drv != nullptr) ? drv : &null_power_sleep_();
  }
  void set_touch(ITouchDriver *drv) noexcept {
    touch_ = (drv != nullptr) ? drv : &null_touch_();
  }

  IAudioCodec &audio_codec() const noexcept { return *audio_codec_; }
  IBatteryPmu &battery_pmu() const noexcept { return *battery_pmu_; }
  IRtcDriver &rtc() const noexcept { return *rtc_; }
  IImuDriver &imu() const noexcept { return *imu_; }
  IPowerSleepHal &power_sleep() const noexcept { return *power_sleep_; }
  ITouchDriver &touch() const noexcept { return *touch_; }

 private:
  static NullAudioCodec &null_audio_codec_() noexcept {
    static NullAudioCodec s{};
    return s;
  }
  static NullBatteryPmu &null_battery_pmu_() noexcept {
    static NullBatteryPmu s{};
    return s;
  }
  static NullRtcDriver &null_rtc_() noexcept {
    static NullRtcDriver s{};
    return s;
  }
  static NullImuDriver &null_imu_() noexcept {
    static NullImuDriver s{};
    return s;
  }
  static NullPowerSleepHal &null_power_sleep_() noexcept {
    static NullPowerSleepHal s{};
    return s;
  }
  static NullTouchDriver &null_touch_() noexcept {
    static NullTouchDriver s{};
    return s;
  }

  IAudioCodec *audio_codec_{nullptr};
  IBatteryPmu *battery_pmu_{nullptr};
  IRtcDriver *rtc_{nullptr};
  IImuDriver *imu_{nullptr};
  IPowerSleepHal *power_sleep_{nullptr};
  ITouchDriver *touch_{nullptr};
};

inline HalRegistry &hal_registry() noexcept {
  static HalRegistry s_reg{};
  return s_reg;
}

inline IAudioCodec &hal_audio_codec() noexcept { return hal_registry().audio_codec(); }
inline IBatteryPmu &hal_battery_pmu() noexcept { return hal_registry().battery_pmu(); }
inline IRtcDriver &hal_rtc() noexcept { return hal_registry().rtc(); }
inline IImuDriver &hal_imu() noexcept { return hal_registry().imu(); }
inline IPowerSleepHal &hal_power_sleep() noexcept { return hal_registry().power_sleep(); }
inline ITouchDriver &hal_touch() noexcept { return hal_registry().touch(); }

}  // namespace latter_core::hal
