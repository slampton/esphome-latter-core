#pragma once

// ==============================================================================
// Latter Zero-Vtable C++20 Concept-Constrained HAL Drivers (include/hal/hal_drivers.h)
// ==============================================================================
// Replaces virtual IAudioCodec / IBatteryPmu / IRtcDriver / IImuDriver /
// IPowerSleepHal / ITouchDriver + runtime HalRegistry pointer table with
// compile-time C++20 concept-verified concrete drivers selected by LATTER_DRV_*.
// Every driver (both Null* fallbacks and concrete hardware drivers) is strictly
// non-polymorphic (!std::is_polymorphic_v<T>) — zero vtables, zero vptr bytes,
// and full compile-time dead-code elimination on boards without a peripheral.
// ==============================================================================

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif

#include "latter_touch_types.h"
#include "latter_traits.h"

namespace esphome::i2c {
class I2CBus;
}  // namespace esphome::i2c

namespace latter_core {

class LatterTouchscreen;

enum class ImuPowerMode : uint8_t {
  Off = 0,
  AccelOnly = 1,
  AccelAndGyro = 2,
  WakeOnMotion = 3,
};

namespace hal {

struct HibernateHoldPin {
  int8_t gpio{-1};
  uint8_t level{0U};  // 0 = LOW, 1 = HIGH
};

inline constexpr size_t kMaxHibernateHoldPins = 12U;

using DacMuteHookFn = void (*)(void *ctx, bool muted);
using ImuPollerStartHookFn = void (*)(void *ctx);
using ImuPollerStopHookFn = void (*)(void *ctx);
using ImuPollerIntervalHookFn = void (*)(void *ctx, uint32_t interval_ms);

// ==============================================================================
// 1. C++20 Non-Polymorphic HAL Driver Concepts
// ==============================================================================

template <typename T>
concept AudioCodecDriver =
    (!std::is_polymorphic_v<T>) &&
    requires(T &d, const T &cd, int pin, bool flag) {
      { cd.name() } noexcept -> std::convertible_to<const char *>;
      { cd.has_separate_adc() } noexcept -> std::same_as<bool>;
      { d.init_low_emi(pin, pin, pin, pin) } noexcept;
      { d.configure_soft_ramp() } noexcept;
      { d.set_dac_mute(flag) } noexcept;
      { d.set_standby(flag) } noexcept;
      { d.latch_adc_csm() } noexcept;
      { d.hibernate() } noexcept;
      { d.reset_standby_state() } noexcept;
    };

template <typename T>
concept BatteryPmuDriver =
    (!std::is_polymorphic_v<T>) &&
    requires(T &d, const T &cd, uint32_t ms, bool b, int pwr, float &temp_c, int32_t &alarm_sec) {
      { cd.name() } noexcept -> std::convertible_to<const char *>;
      { cd.present() } noexcept -> std::same_as<bool>;
      { d.boot_battery_check() } noexcept;
      { d.init() } noexcept;
      { d.poll_1s(ms, b, b, pwr) } noexcept;
      { d.read_die_temp_c(temp_c) } noexcept -> std::same_as<bool>;
      { d.read_gauge_pct() } noexcept -> std::same_as<int>;
      { d.power_off_for_hibernate(alarm_sec) } noexcept -> std::same_as<bool>;
    };

template <typename T>
concept RtcDriver =
    (!std::is_polymorphic_v<T>) &&
    requires(T &d, const T &cd) {
      { cd.name() } noexcept -> std::convertible_to<const char *>;
      { cd.present() } noexcept -> std::same_as<bool>;
      { d.restore_system_clock() } noexcept -> std::same_as<bool>;
      { d.sync_from_system_clock() } noexcept -> std::same_as<bool>;
    };

template <typename T>
concept ImuDriver =
    (!std::is_polymorphic_v<T>) &&
    requires(T &d, const T &cd, ImuPowerMode mode, uint32_t ms, bool spk_on) {
      { cd.name() } noexcept -> std::convertible_to<const char *>;
      { cd.present() } noexcept -> std::same_as<bool>;
      { d.set_power_mode(mode, ms, spk_on) } noexcept;
      { d.on_wom_interrupt(ms) } noexcept -> std::same_as<bool>;
      { d.hibernate() } noexcept;
    };

template <typename T>
concept PowerSleepDriver =
    (!std::is_polymorphic_v<T>) &&
    requires(T &d, const T &cd, bool b, uint32_t u, const HibernateHoldPin *pins, size_t n,
             int32_t sec) {
      { cd.name() } noexcept -> std::convertible_to<const char *>;
      { d.init() } noexcept;
      { d.apply(b, u) } noexcept;
      { d.poll_loop(u) } noexcept;
      { d.arm_wake_grace(u) } noexcept;
      { d.configure_hibernate_holds(pins, n) } noexcept;
      { d.release_deep_sleep_holds() } noexcept;
      { d.apply_deep_sleep_holds() } noexcept;
      { d.release_pwr_key_wake_pad() } noexcept;
      { d.prepare_for_deep_sleep() } noexcept;
      { d.enter_deep_sleep(sec) } noexcept;
      { d.note_imu(b, u) } noexcept;
    };

template <typename T>
concept TouchDriver =
    (!std::is_polymorphic_v<T>) &&
    requires(T &d, const T &cd, bool b, uint32_t ms) {
      { cd.name() } noexcept -> std::convertible_to<const char *>;
      { cd.max_points() } noexcept -> std::same_as<uint8_t>;
      { cd.is_ready() } noexcept -> std::same_as<bool>;
      { d.pump() } noexcept;
      { d.set_sleep_mode(b) } noexcept;
      { d.recover_if_failed(ms) } noexcept;
      { d.prepare_for_restart() } noexcept;
      { cd.last_frame() } noexcept -> std::same_as<TouchFrame>;
    };

// ==============================================================================
// 2. Zero-Overhead Null Drivers (Inlined to No-Ops When Peripheral Absent)
// ==============================================================================

struct NullAudioCodec {
  constexpr const char *name() const noexcept { return "none"; }
  constexpr bool has_separate_adc() const noexcept { return false; }
  constexpr void init_low_emi(int, int, int, int) noexcept {}
  constexpr void configure_soft_ramp() noexcept {}
  constexpr void set_dac_mute(bool) noexcept {}
  constexpr void set_standby(bool) noexcept {}
  constexpr void latch_adc_csm() noexcept {}
  constexpr void hibernate() noexcept {}
  constexpr void reset_standby_state() noexcept {}
};

struct NullBatteryPmu {
  constexpr const char *name() const noexcept { return "none"; }
  constexpr bool present() const noexcept { return false; }
  constexpr void boot_battery_check() noexcept {}
  constexpr void init() noexcept {}
  constexpr void poll_1s(uint32_t, bool, bool, int) noexcept {}
  constexpr bool read_die_temp_c(float &out_temp_c) noexcept {
    out_temp_c = 0.0f;
    return false;
  }
  constexpr int read_gauge_pct() noexcept { return -1; }
  constexpr bool power_off_for_hibernate(int32_t &) noexcept { return false; }
};

struct NullRtcDriver {
  constexpr const char *name() const noexcept { return "none"; }
  constexpr bool present() const noexcept { return false; }
  constexpr bool restore_system_clock() noexcept { return false; }
  constexpr bool sync_from_system_clock() noexcept { return false; }
};

struct NullImuDriver {
  constexpr const char *name() const noexcept { return "none"; }
  constexpr bool present() const noexcept { return false; }
  constexpr void set_power_mode(ImuPowerMode, uint32_t, bool) noexcept {}
  constexpr bool on_wom_interrupt(uint32_t) noexcept { return false; }
  constexpr void hibernate() noexcept {}
};

struct NullPowerSleepHal {
  constexpr const char *name() const noexcept { return "none"; }
  constexpr void init() noexcept {}
  constexpr void apply(bool, uint32_t) noexcept {}
  constexpr void poll_loop(uint32_t) noexcept {}
  constexpr void arm_wake_grace(uint32_t) noexcept {}
  constexpr void configure_hibernate_holds(const HibernateHoldPin *, size_t) noexcept {}
  constexpr void release_deep_sleep_holds() noexcept {}
  constexpr void apply_deep_sleep_holds() noexcept {}
  constexpr void release_pwr_key_wake_pad() noexcept {}
  constexpr void prepare_for_deep_sleep() noexcept {}
  constexpr void enter_deep_sleep(int32_t) noexcept {}
  constexpr void note_imu(bool, uint32_t) noexcept {}
};

struct NullTouchDriver {
  constexpr const char *name() const noexcept { return "none"; }
  constexpr uint8_t max_points() const noexcept { return 0U; }
  constexpr bool is_ready() const noexcept { return false; }
  constexpr void pump() noexcept {}
  constexpr void set_sleep_mode(bool) noexcept {}
  constexpr void recover_if_failed(uint32_t) noexcept {}
  constexpr void prepare_for_restart() noexcept {}
  constexpr TouchFrame last_frame() const noexcept { return TouchFrame{}; }
};

static_assert(AudioCodecDriver<NullAudioCodec>);
static_assert(BatteryPmuDriver<NullBatteryPmu>);
static_assert(RtcDriver<NullRtcDriver>);
static_assert(ImuDriver<NullImuDriver>);
static_assert(PowerSleepDriver<NullPowerSleepHal>);
static_assert(TouchDriver<NullTouchDriver>);

// ==============================================================================
// 3. Compile-Time Selected Concrete Hardware Drivers (LATTER_DRV_*)
// ==============================================================================

#if defined(USE_ESP32) && defined(USE_I2C) && !defined(LATTER_HOST_TEST) && LATTER_DRV_CODEC_ES8311
struct Es8311AudioCodecDriver {
  void bind(esphome::i2c::I2CBus *bus, void *dac_ctx, DacMuteHookFn dac_mute_fn,
            bool has_es7210) noexcept;
  const char *name() const noexcept { return has_es7210_ ? "es8311_es7210" : "es8311"; }
  bool has_separate_adc() const noexcept { return has_es7210_; }
  void init_low_emi(int mclk_pin, int bclk_pin, int lrclk_pin, int i2s_port) noexcept;
  void configure_soft_ramp() noexcept;
  void set_dac_mute(bool muted) noexcept;
  void set_standby(bool standby) noexcept;
  void latch_adc_csm() noexcept;
  void hibernate() noexcept;
  void reset_standby_state() noexcept;

  esphome::i2c::I2CBus *bus_{nullptr};
  void *dac_ctx_{nullptr};
  DacMuteHookFn dac_mute_fn_{nullptr};
  int i2s_port_{-1};
  bool has_es7210_{false};
};
using ActiveAudioCodec = Es8311AudioCodecDriver;
ActiveAudioCodec &hal_audio_codec() noexcept;
#else
using ActiveAudioCodec = NullAudioCodec;
inline ActiveAudioCodec &hal_audio_codec() noexcept {
  static ActiveAudioCodec s_null{};
  return s_null;
}
#endif

#if defined(USE_ESP32) && defined(USE_I2C) && !defined(LATTER_HOST_TEST) && LATTER_DRV_PMU_AXP2101
struct Axp2101PmuDriver {
  void bind(esphome::i2c::I2CBus *bus) noexcept;
  const char *name() const noexcept { return "axp2101"; }
  bool present() const noexcept { return bus_ != nullptr; }
  void boot_battery_check() noexcept;
  void init() noexcept;
  void poll_1s(uint32_t now_ms, bool voice_active, bool audio_load,
               int display_power_state) noexcept;
  bool read_die_temp_c(float &out_temp_c) noexcept;
  int read_gauge_pct() noexcept;
  bool power_off_for_hibernate(int32_t &sec_until_alarm) noexcept;

  esphome::i2c::I2CBus *bus_{nullptr};
  uint32_t last_stat0_ms_{0U};
  uint8_t last_stat1_{0xFFU};
  bool bat_present_{true};
  bool usb_seeded_{false};
  bool fault_logged_{false};
};
using ActivePmu = Axp2101PmuDriver;
ActivePmu &hal_battery_pmu() noexcept;
#else
using ActivePmu = NullBatteryPmu;
inline ActivePmu &hal_battery_pmu() noexcept {
  static ActivePmu s_null{};
  return s_null;
}
#endif

#if defined(USE_ESP32) && defined(USE_I2C) && !defined(LATTER_HOST_TEST) && LATTER_DRV_RTC_PCF85063
struct Pcf85063RtcDriver {
  void bind(esphome::i2c::I2CBus *bus) noexcept { bus_ = bus; }
  const char *name() const noexcept { return "pcf85063"; }
  bool present() const noexcept { return bus_ != nullptr; }
  bool restore_system_clock() noexcept;
  bool sync_from_system_clock() noexcept;

  esphome::i2c::I2CBus *bus_{nullptr};
};
using ActiveRtc = Pcf85063RtcDriver;
ActiveRtc &hal_rtc() noexcept;
#else
using ActiveRtc = NullRtcDriver;
inline ActiveRtc &hal_rtc() noexcept {
  static ActiveRtc s_null{};
  return s_null;
}
#endif

#if defined(USE_ESP32) && defined(USE_I2C) && !defined(LATTER_HOST_TEST) && LATTER_DRV_IMU_QMI8658
struct Qmi8658ImuDriver {
  void bind(esphome::i2c::I2CBus *bus, void *poller_ctx, ImuPollerStartHookFn start_fn,
            ImuPollerStopHookFn stop_fn, ImuPollerIntervalHookFn set_interval_fn) noexcept;
  const char *name() const noexcept { return "qmi8658"; }
  bool present() const noexcept { return bus_ != nullptr; }
  void set_power_mode(ImuPowerMode mode, uint32_t now_ms, bool speaker_enabled) noexcept;
  bool on_wom_interrupt(uint32_t now_ms) noexcept;
  void hibernate() noexcept;

  esphome::i2c::I2CBus *bus_{nullptr};
  void *poller_ctx_{nullptr};
  ImuPollerStartHookFn start_fn_{nullptr};
  ImuPollerStopHookFn stop_fn_{nullptr};
  ImuPollerIntervalHookFn set_interval_fn_{nullptr};
  int last_mode_{-1};
  uint32_t last_imu_ms_{100U};
};
using ActiveImu = Qmi8658ImuDriver;
ActiveImu &hal_imu() noexcept;
#else
using ActiveImu = NullImuDriver;
inline ActiveImu &hal_imu() noexcept {
  static ActiveImu s_null{};
  return s_null;
}
#endif

#if defined(USE_ESP32) && !defined(LATTER_HOST_TEST)
struct Esp32PowerSleepHal {
  const char *name() const noexcept;
  void init() noexcept;
  void apply(bool stay_awake, uint32_t wake_mask) noexcept;
  void poll_loop(uint32_t now_ms) noexcept;
  void arm_wake_grace(uint32_t now_ms) noexcept;
  void configure_hibernate_holds(const HibernateHoldPin *pins, size_t count) noexcept;
  void release_deep_sleep_holds() noexcept;
  void apply_deep_sleep_holds() noexcept;
  void release_pwr_key_wake_pad() noexcept;
  void prepare_for_deep_sleep() noexcept;
  void enter_deep_sleep(int32_t sec_until_alarm) noexcept;
  void note_imu(bool armed, uint32_t events) noexcept;

  HibernateHoldPin holds_[kMaxHibernateHoldPins]{};
  size_t hold_count_{0U};
};
using ActivePowerSleep = Esp32PowerSleepHal;
ActivePowerSleep &hal_power_sleep() noexcept;
#else
using ActivePowerSleep = NullPowerSleepHal;
inline ActivePowerSleep &hal_power_sleep() noexcept {
  static ActivePowerSleep s_null{};
  return s_null;
}
#endif

#if defined(USE_ESP32) && defined(USE_TOUCHSCREEN) && defined(USE_I2C) && \
    !defined(LATTER_HOST_TEST) && \
    __has_include("esphome/components/touchscreen/touchscreen.h") && \
    __has_include("esphome/components/i2c/i2c.h")
struct Esp32TouchDriver {
  void bind(LatterTouchscreen *dev) noexcept { dev_ = dev; }
  const char *name() const noexcept;
  uint8_t max_points() const noexcept;
  bool is_ready() const noexcept;
  void pump() noexcept;
  void set_sleep_mode(bool sleep) noexcept;
  void recover_if_failed(uint32_t now_ms) noexcept;
  void prepare_for_restart() noexcept;
  TouchFrame last_frame() const noexcept;

  LatterTouchscreen *dev_{nullptr};
};
using ActiveTouch = Esp32TouchDriver;
ActiveTouch &hal_touch() noexcept;
#else
using ActiveTouch = NullTouchDriver;
inline ActiveTouch &hal_touch() noexcept {
  static ActiveTouch s_null{};
  return s_null;
}
#endif

static_assert(AudioCodecDriver<ActiveAudioCodec>);
static_assert(BatteryPmuDriver<ActivePmu>);
static_assert(RtcDriver<ActiveRtc>);
static_assert(ImuDriver<ActiveImu>);
static_assert(PowerSleepDriver<ActivePowerSleep>);
static_assert(TouchDriver<ActiveTouch>);

}  // namespace hal
}  // namespace latter_core
