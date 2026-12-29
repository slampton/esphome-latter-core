#pragma once

// ==============================================================================
// Latter Core QMI8658 Hardware Wake-on-Motion (hal_imu_qmi8658.h)
// ==============================================================================

#include <algorithm>
#include <cstdint>

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#ifdef USE_I2C
#include "esphome/components/i2c/i2c_bus.h"
#endif

#include "hal/hal_registry.h"
#include "hal_manifest.h"
#include "latter_prof.h"
#include "state/device_runtime_state.h"

namespace latter_core {

// Maps generic core ImuPowerMode onto QMI8658 CTRL7 (REG 0x08) enable mask.
inline constexpr uint8_t qmi8658_ctrl7_for_power_mode(ImuPowerMode mode) noexcept {
  switch (mode) {
    case ImuPowerMode::Off: return 0x00U;
    case ImuPowerMode::AccelOnly: return 0x01U;
    case ImuPowerMode::AccelAndGyro: return 0x03U;
    case ImuPowerMode::WakeOnMotion: return 0x01U;
  }
  return 0x00U;
}

struct ImuWomState {
  bool armed = false;
  uint32_t retry_after_ms = 0U;
  bool snap_valid = false;
  uint8_t snap[7] = {0};
  uint32_t qualify_until_ms = 0;
  uint32_t events = 0;
  uint8_t threshold_mg = 0;
};

#ifdef USE_ESP32
ImuWomState &imu_wom();
#else
inline ImuWomState &imu_wom() {
  static ImuWomState st;
  return st;
}
#endif

inline uint8_t imu_wom_threshold_mg(float software_thresh_g) {
  const int mg = static_cast<int>(software_thresh_g * 1000.0f * 0.5f);
  return static_cast<uint8_t>(std::max(32, std::min(255, mg)));
}

inline bool imu_wom_in_backoff(uint32_t now_ms) noexcept {
  const uint32_t until = imu_wom().retry_after_ms;
  return until != 0U && static_cast<int32_t>(until - now_ms) > 0;
}

inline bool imu_wom_qualifying(uint32_t now_ms) {
  const ImuWomState &st = imu_wom();
  return st.qualify_until_ms != 0 && static_cast<int32_t>(st.qualify_until_ms - now_ms) > 0;
}

#ifdef USE_I2C
bool hal_imu_wom_enter(esphome::i2c::I2CBus *bus, uint8_t threshold_mg);
void hal_imu_wom_exit(esphome::i2c::I2CBus *bus);
bool hal_imu_wom_event(esphome::i2c::I2CBus *bus);
void hal_imu_qmi8658_hibernate(esphome::i2c::I2CBus *bus);

using ImuPollerStartFn = void (*)(void *ctx);
using ImuPollerStopFn = void (*)(void *ctx);
using ImuPollerSetIntervalFn = void (*)(void *ctx, uint32_t interval_ms);

void register_qmi8658_imu(esphome::i2c::I2CBus *bus,
                          void *poller_ctx = nullptr,
                          ImuPollerStartFn start_fn = nullptr,
                          ImuPollerStopFn stop_fn = nullptr,
                          ImuPollerSetIntervalFn set_interval_fn = nullptr) noexcept;
#endif  // USE_I2C

}  // namespace latter_core
