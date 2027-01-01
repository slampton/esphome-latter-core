#include "hal_imu_qmi8658.h"
#include "hal_sleep_pm.h"
#include "latter_runtime_iface.h"
#if defined(USE_ESP32) && !defined(LATTER_HOST_TEST)
#include "latter_runtime.h"
#endif

#include "esphome/core/defines.h"
#include "esphome/core/hal.h"
#ifdef USE_ESP32
#include <esp_rom_sys.h>
#endif

namespace latter_core {

#ifdef USE_ESP32
ImuWomState &imu_wom() {
  static ImuWomState st;
  return st;
}
#endif

#ifdef USE_I2C
#if LATTER_DRV_IMU_QMI8658
namespace qmi8658_wom {
constexpr uint8_t kAddr = 0x6B;
constexpr uint8_t kCtrl1 = 0x02, kCtrl2 = 0x03, kCtrl7 = 0x08, kCtrl9 = 0x0A;
constexpr uint8_t kCal1L = 0x0B, kCal1H = 0x0C, kStatusInt = 0x2D, kStatus1 = 0x2F, kReset = 0x60;
constexpr uint8_t kCmdWriteWom = 0x08, kCmdAck = 0x00;
constexpr uint8_t kCtrl2WomAccel = 0x2D;
constexpr uint8_t kBlankSamples = 0x10;

bool wr(esphome::i2c::I2CBus *bus, uint8_t reg, uint8_t val) {
  const uint8_t buf[2] = {reg, val};
  return bus->write(kAddr, buf, 2) == esphome::i2c::ERROR_OK;
}

bool rd(esphome::i2c::I2CBus *bus, uint8_t reg, uint8_t *out, size_t n = 1) {
  return bus->write_readv(kAddr, &reg, 1, out, n) == esphome::i2c::ERROR_OK;
}

constexpr uint32_t kWomFailBackoffMs = 30000U;

bool ctrl9(esphome::i2c::I2CBus *bus, uint8_t cmd, uint32_t timeout_ms = 15) {
  if (!wr(bus, kCtrl9, cmd)) return false;
  uint8_t s = 0;
  uint32_t t0 = esphome::millis();
  while (true) {
    if (!rd(bus, kStatusInt, &s)) return false;
    if (s & 0x80) break;
    if (esphome::millis() - t0 > timeout_ms) return false;
#ifdef USE_ESP32
    esp_rom_delay_us(250);
#else
    esphome::delayMicroseconds(250);
#endif
  }
  if (!wr(bus, kCtrl9, kCmdAck)) return false;
  t0 = esphome::millis();
  while (true) {
    if (!rd(bus, kStatusInt, &s)) return false;
    if (!(s & 0x80)) return true;
    if (esphome::millis() - t0 > timeout_ms) return false;
#ifdef USE_ESP32
    esp_rom_delay_us(250);
#else
    esphome::delayMicroseconds(250);
#endif
  }
}

void restore_by_reset(esphome::i2c::I2CBus *bus, const uint8_t *snap) {
  wr(bus, kReset, 0xB0);
  esphome::delay(15);
  wr(bus, kCtrl1, snap[0]);
  wr(bus, kCtrl2, snap[1]);
  wr(bus, 0x04, snap[2]);
  wr(bus, 0x06, snap[4]);
  wr(bus, kCtrl7, snap[6]);
}
}  // namespace qmi8658_wom
#endif  // LATTER_DRV_IMU_QMI8658

bool hal_imu_wom_enter(esphome::i2c::I2CBus *bus, uint8_t threshold_mg) {
#if LATTER_DRV_IMU_QMI8658
  using namespace qmi8658_wom;
  ImuWomState &st = imu_wom();
  const uint32_t now_ms = esphome::millis();
  if (bus == nullptr || imu_wom_in_backoff(now_ms)) return false;

  if (!st.armed) {
    if (!rd(bus, kCtrl1, st.snap, 7)) return false;
    st.snap_valid = true;
  }
  bool ok = wr(bus, kCtrl1, st.snap[0] & ~0x18);
  ok = ok && wr(bus, kCtrl7, 0x00);
  ok = ok && wr(bus, kCtrl2, kCtrl2WomAccel);
  ok = ok && wr(bus, kCal1L, threshold_mg);
  ok = ok && wr(bus, kCal1H, kBlankSamples & 0x3F);
  ok = ok && ctrl9(bus, kCmdWriteWom);
  ok = ok && wr(bus, kCtrl7, 0x01);
  ok = ok && wr(bus, kCtrl1, (st.snap[0] | 0x08) & ~0x10);
  uint8_t s1 = 0;
  ok = ok && rd(bus, kStatus1, &s1);
  if (!ok) {
    st.retry_after_ms = (esphome::millis() + kWomFailBackoffMs) | 1U;
    st.armed = false;
    restore_by_reset(bus, st.snap);
    ESP_LOGW("PROF", "[PROF:IMU] wom=fail: CTRL9 handshake failed, backing off 30s on polled raise-to-wake");
    return false;
  }
  st.retry_after_ms = 0U;
  st.armed = true;
  st.threshold_mg = threshold_mg;
  LATTER_PROF_LOGI("[PROF:IMU] wom=armed thr=%umg", static_cast<unsigned>(threshold_mg));
  return true;
#else
  (void)bus;
  (void)threshold_mg;
  return false;
#endif
}

void hal_imu_wom_exit(esphome::i2c::I2CBus *bus) {
#if LATTER_DRV_IMU_QMI8658
  using namespace qmi8658_wom;
  ImuWomState &st = imu_wom();
  if (bus == nullptr || !st.armed) return;
  st.armed = false;
  if (!st.snap_valid) return;
  wr(bus, kCtrl1, st.snap[0] & ~0x18);
  wr(bus, kCtrl7, 0x00);
  wr(bus, kCal1L, 0x00);
  wr(bus, kCal1H, 0x00);
  if (ctrl9(bus, kCmdWriteWom)) {
    wr(bus, kCtrl2, st.snap[1]);
    wr(bus, kCtrl7, st.snap[6]);
    wr(bus, kCtrl1, st.snap[0]);
  } else {
    restore_by_reset(bus, st.snap);
    st.retry_after_ms = (esphome::millis() + kWomFailBackoffMs) | 1U;
    ESP_LOGW("PROF", "[PROF:IMU] wom=fail: disarm handshake failed, IMU reset and restored");
  }
  uint8_t s1 = 0;
  rd(bus, kStatus1, &s1);
#else
  (void)bus;
#endif
}

bool hal_imu_wom_event(esphome::i2c::I2CBus *bus) {
#if LATTER_DRV_IMU_QMI8658
  if (bus == nullptr || !imu_wom().armed) return false;
  uint8_t s1 = 0;
  if (!qmi8658_wom::rd(bus, qmi8658_wom::kStatus1, &s1)) return false;
  return (s1 & 0x04) != 0;
#else
  (void)bus;
  return false;
#endif
}

void hal_imu_qmi8658_hibernate(esphome::i2c::I2CBus *bus) {
#if LATTER_DRV_IMU_QMI8658
  if (bus == nullptr) return;
  (void)qmi8658_wom::wr(bus, qmi8658_wom::kCtrl7, 0x00);
#else
  (void)bus;
#endif
}

#if defined(USE_ESP32) && !defined(LATTER_HOST_TEST) && LATTER_DRV_IMU_QMI8658
namespace hal {

void Qmi8658ImuDriver::bind(esphome::i2c::I2CBus *bus, void *poller_ctx,
                            ImuPollerStartHookFn start_fn, ImuPollerStopHookFn stop_fn,
                            ImuPollerIntervalHookFn set_interval_fn) noexcept {
  bus_ = bus;
  poller_ctx_ = poller_ctx;
  start_fn_ = start_fn;
  stop_fn_ = stop_fn;
  set_interval_fn_ = set_interval_fn;
  last_mode_ = -1;
  last_imu_ms_ = 100U;
}

void Qmi8658ImuDriver::set_power_mode(ImuPowerMode mode, uint32_t now_ms,
                                      bool speaker_enabled) noexcept {
  if (bus_ == nullptr) return;
  if (mode == ImuPowerMode::WakeOnMotion && imu_wom_in_backoff(now_ms)) {
    mode = ImuPowerMode::AccelOnly;
  }
  const bool polled = (mode == ImuPowerMode::AccelOnly || mode == ImuPowerMode::AccelAndGyro);
  const uint32_t want_imu_ms = (polled && imu_wom_qualifying(now_ms)) ? 50U : 100U;
  if (polled && want_imu_ms != last_imu_ms_) {
    last_imu_ms_ = want_imu_ms;
    if (set_interval_fn_ != nullptr) set_interval_fn_(poller_ctx_, want_imu_ms);
    if (static_cast<int>(mode) == last_mode_ && start_fn_ != nullptr) {
      start_fn_(poller_ctx_);
    }
  }
  if (static_cast<int>(mode) == last_mode_) return;
  auto &rs = runtime_state();
  if (mode == ImuPowerMode::WakeOnMotion) {
    rs.hw_motion_mag = 0.0f;
    if (stop_fn_ != nullptr) stop_fn_(poller_ctx_);
    if (auto *rt = global_latter_runtime_ptr(); rt != nullptr) {
      rt->on_motion_poller_changed(false);
    }
    float thresh = get_pickup_motion_threshold(false);
    if (speaker_enabled && thresh < 0.22f) thresh = 0.22f;
    if (hal_imu_wom_enter(bus_, imu_wom_threshold_mg(thresh))) {
      last_mode_ = static_cast<int>(ImuPowerMode::WakeOnMotion);
      return;
    }
    mode = ImuPowerMode::AccelOnly;
  }
  hal_imu_wom_exit(bus_);
  if (mode != ImuPowerMode::Off) {
    if (want_imu_ms != last_imu_ms_) {
      last_imu_ms_ = want_imu_ms;
      if (set_interval_fn_ != nullptr) set_interval_fn_(poller_ctx_, want_imu_ms);
    }
    if (start_fn_ != nullptr) start_fn_(poller_ctx_);
    if (auto *rt = global_latter_runtime_ptr(); rt != nullptr) {
      rt->on_motion_poller_changed(true);
    }
  } else {
    rs.hw_motion_mag = 0.0f;
    if (stop_fn_ != nullptr) stop_fn_(poller_ctx_);
    if (auto *rt = global_latter_runtime_ptr(); rt != nullptr) {
      rt->on_motion_poller_changed(false);
    }
  }
  const uint8_t ctrl7 = qmi8658_ctrl7_for_power_mode(mode);
  if (qmi8658_wom::wr(bus_, qmi8658_wom::kCtrl7, ctrl7)) {
    last_mode_ = static_cast<int>(mode);
  }
}

bool Qmi8658ImuDriver::on_wom_interrupt(uint32_t now_ms) noexcept {
  if (bus_ == nullptr || !imu_wom().armed) return false;
  if (!hal_imu_wom_event(bus_)) return false;
  auto &wom = imu_wom();
  wom.events++;
  hal::hal_power_sleep().note_imu(wom.armed, wom.events);
  // Poll orientation at 50 ms for a short window so RaiseToWakeDetector confirms fast pickups (< 200 ms).
  wom.qualify_until_ms = (now_ms + 2500U) | 1U;
  LATTER_PROF_LOGI("[PROF:IMU] wom=event n=%u", static_cast<unsigned>(wom.events));
  auto *rt = global_latter_runtime_ptr();
  set_power_mode(ImuPowerMode::AccelOnly, now_ms, rt != nullptr && rt->is_speaker_enabled());
  if (rt != nullptr) {
    rt->on_imu_wom_wake(now_ms);
  }
  return true;
}

void Qmi8658ImuDriver::hibernate() noexcept {
  hal_imu_qmi8658_hibernate(bus_);
}

ActiveImu &hal_imu() noexcept {
  static ActiveImu s_drv{};
  return s_drv;
}

}  // namespace hal
#endif  // USE_ESP32 && !LATTER_HOST_TEST && LATTER_DRV_IMU_QMI8658

void register_qmi8658_imu(esphome::i2c::I2CBus *bus, void *poller_ctx,
                          ImuPollerStartFn start_fn, ImuPollerStopFn stop_fn,
                          ImuPollerSetIntervalFn set_interval_fn) noexcept {
#if defined(USE_ESP32) && !defined(LATTER_HOST_TEST) && LATTER_DRV_IMU_QMI8658
  hal::hal_imu().bind(bus, poller_ctx, start_fn, stop_fn, set_interval_fn);
#else
  (void)bus;
  (void)poller_ctx;
  (void)start_fn;
  (void)stop_fn;
  (void)set_interval_fn;
#endif
}
#endif  // USE_I2C

}  // namespace latter_core
