#pragma once

// ==============================================================================
// Latter First-Party Multi-Touch HAL: Protocol Decoders, Telemetry & Driver
// (include/hal_touch.h)
// ==============================================================================
// Thread affinity:
//   - ISR/main-loop cross-thread atomics: `LatterTouchIrqStore` (`irq_pending`,
//     `edge_count`) is written in IRAM GPIO ISR context and consumed on the main
//     ESPHome loop(); `wake_isr_fn` is bound before attaching the interrupt.
//   - Main-loop only: `LatterTouchscreen` methods, `TouchHalTelemetry`, and
//     `hal_registry().touch()` / `touch_wake_bridge()`.
// ------------------------------------------------------------------------------
// Unifies FocalTech (FT6336 / FT3168), Goodix (GT911), and Hynitron (CST9217 /
// CST816S) capacitive touch controllers behind one deterministic multi-touch
// state machine delivering TouchFrame[5] directly into IUiBridge:
//   - Trigger-pulse init (FT REG 0xA4=0x01, 0x88=0x06) + post-sleep restore
//   - Zero idle I2C traffic on interrupt-wired boards
//   - High-rate 8-10 ms active-finger tracking while pressed (even on level-hold INT)
//   - Multi-point TouchFrame[5] reads (fast-path single-finger reads on CST9217/FT)
//   - Hardware-verified finger lift (0 ms touch_timeout -> zero +120 ms lag)
//   - Race-free GT911 0x814E ack (never clears 0x814E when status & 0x80 == 0)
//   - Strictly IRAM-safe atomic GPIO ISR + wake_pulse latch for <40 ms taps
// ==============================================================================

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>
#ifdef USE_ESP32
#include <esp_attr.h>
#endif

#include "hal/hal_registry.h"
#include "latter_touch_types.h"

namespace latter_core {

enum class TouchHalProtocol : uint8_t {
  FT6336 = 0,
  FT3168 = 1,
  GT911 = 2,
  CST9217 = 3,
  CST816S = 4,
};

enum class TouchSampleKind : uint8_t {
  NotReady = 0,   // No new scan frame ready yet (keep current finger state; do NOT ack)
  Contact = 1,    // Active finger contact(s)
  Released = 2,   // Hardware-verified finger lift (count == 0 or lift flag)
  Invalid = 3,    // Bus NACK or corrupt frame trailer (skip update safely)
};

struct TouchDecodedSample {
  TouchSampleKind kind{TouchSampleKind::NotReady};
  int16_t raw_x{0};
  int16_t raw_y{0};
  bool ack_buffer{false};
};

struct TouchDecodedPoint {
  uint8_t id{0U};
  int16_t raw_x{0};
  int16_t raw_y{0};
};

struct TouchDecodedMultiFrame {
  static constexpr uint8_t kMaxPoints = TouchFrame::kMaxPoints;

  TouchSampleKind kind{TouchSampleKind::NotReady};
  TouchDecodedPoint points[kMaxPoints]{};
  uint8_t count{0U};
  bool ack_buffer{false};
};

inline constexpr uint8_t touch_protocol_max_points(TouchHalProtocol p) noexcept {
  switch (p) {
    case TouchHalProtocol::FT6336:  return 2U;
    case TouchHalProtocol::FT3168:  return 5U;
    case TouchHalProtocol::GT911:   return 5U;
    case TouchHalProtocol::CST9217: return 5U;
    case TouchHalProtocol::CST816S: return 1U;
  }
  return 1U;
}

// FocalTech FT5x06 / FT6336 / FT3168 multi-touch frame starting at REG 0x02:
//   buf[0] = TD_STATUS (bits [3:0] = touch point count 0..5)
//   point i (i = 0..4) at offset (1 + i * 6), 4 active bytes + 2 weight/misc bytes:
//     XH (bits [7:6] = Event Flag: 00=Press, 01=Lift, 10=Contact, 11=Reserved; bits [3:0] = X[11:8])
//     XL (X[7:0])
//     YH (bits [7:4] = Touch ID; bits [3:0] = Y[11:8])
//     YL (Y[7:0])
inline constexpr TouchDecodedMultiFrame decode_focaltech_multitouch(const uint8_t *buf,
                                                                    size_t len) noexcept {
  TouchDecodedMultiFrame out{};
  if (buf == nullptr || len < 5U) {
    out.kind = TouchSampleKind::Invalid;
    return out;
  }
  const uint8_t count = static_cast<uint8_t>(buf[0] & 0x0FU);
  if (count > TouchDecodedMultiFrame::kMaxPoints) {
    out.kind = TouchSampleKind::Invalid;
    return out;
  }
  if (count == 0U) {
    out.kind = TouchSampleKind::Released;
    return out;
  }
  for (uint8_t i = 0U; i < count; ++i) {
    const size_t off = 1U + static_cast<size_t>(i) * 6U;
    if (off + 4U > len) break;
    const uint8_t xh = buf[off];
    const uint8_t xl = buf[off + 1U];
    const uint8_t yh = buf[off + 2U];
    const uint8_t yl = buf[off + 3U];
    const uint8_t event_flag = static_cast<uint8_t>((xh >> 6U) & 0x03U);
    if (event_flag != 0x00U && event_flag != 0x02U) continue;
    const uint8_t id = static_cast<uint8_t>((yh >> 4U) & 0x0FU);
    const int16_t x = static_cast<int16_t>(((static_cast<uint16_t>(xh & 0x0FU)) << 8U) | xl);
    const int16_t y = static_cast<int16_t>(((static_cast<uint16_t>(yh & 0x0FU)) << 8U) | yl);
    out.points[out.count++] = TouchDecodedPoint{id, x, y};
  }
  out.kind = (out.count > 0U) ? TouchSampleKind::Contact : TouchSampleKind::Released;
  return out;
}

inline constexpr TouchDecodedSample decode_focaltech_frame(const uint8_t buf[5]) noexcept {
  const auto mf = decode_focaltech_multitouch(buf, 5U);
  if (mf.kind == TouchSampleKind::Contact && mf.count > 0U) {
    return TouchDecodedSample{TouchSampleKind::Contact, mf.points[0].raw_x, mf.points[0].raw_y, false};
  }
  return TouchDecodedSample{mf.kind, 0, 0, false};
}

// Goodix GT911 status byte (0x814E) + point records starting at 0x814F (8 bytes/point):
//   off+0: track_id, off+1..2: X (LE16), off+3..4: Y (LE16), off+5..6: size, off+7: reserved.
// CRITICAL: When bit 7 (buffer_status) is 0, ack_buffer MUST be false so 0x814E is never cleared mid-scan.
inline constexpr TouchDecodedMultiFrame decode_gt911_multitouch(uint8_t status_814e,
                                                                const uint8_t *pts_814f,
                                                                size_t pts_len) noexcept {
  TouchDecodedMultiFrame out{};
  if ((status_814e & 0x80U) == 0U) {
    out.kind = TouchSampleKind::NotReady;
    out.ack_buffer = false;
    return out;
  }
  out.ack_buffer = true;
  const uint8_t count = static_cast<uint8_t>(status_814e & 0x0FU);
  if (count > TouchDecodedMultiFrame::kMaxPoints) {
    out.kind = TouchSampleKind::Invalid;
    return out;
  }
  if (count == 0U || pts_814f == nullptr) {
    out.kind = TouchSampleKind::Released;
    return out;
  }
  for (uint8_t i = 0U; i < count; ++i) {
    const size_t off = static_cast<size_t>(i) * 8U;
    if (off + 5U > pts_len) break;
    const uint8_t id = pts_814f[off];
    const int16_t x = static_cast<int16_t>(static_cast<uint16_t>(pts_814f[off + 1U]) |
                                           (static_cast<uint16_t>(pts_814f[off + 2U]) << 8U));
    const int16_t y = static_cast<int16_t>(static_cast<uint16_t>(pts_814f[off + 3U]) |
                                           (static_cast<uint16_t>(pts_814f[off + 4U]) << 8U));
    out.points[out.count++] = TouchDecodedPoint{id, x, y};
  }
  out.kind = (out.count > 0U) ? TouchSampleKind::Contact : TouchSampleKind::Released;
  return out;
}

inline constexpr TouchDecodedSample decode_gt911_frame(uint8_t status_814e,
                                                       const uint8_t *pt_8150_4bytes) noexcept {
  if ((status_814e & 0x80U) == 0U) {
    return TouchDecodedSample{TouchSampleKind::NotReady, 0, 0, false};
  }
  const uint8_t count = static_cast<uint8_t>(status_814e & 0x07U);
  if (count > 5U) {
    return TouchDecodedSample{TouchSampleKind::Invalid, 0, 0, true};
  }
  if (count == 0U || pt_8150_4bytes == nullptr) {
    return TouchDecodedSample{TouchSampleKind::Released, 0, 0, true};
  }
  const int16_t x = static_cast<int16_t>(static_cast<uint16_t>(pt_8150_4bytes[0]) |
                                         (static_cast<uint16_t>(pt_8150_4bytes[1]) << 8U));
  const int16_t y = static_cast<int16_t>(static_cast<uint16_t>(pt_8150_4bytes[2]) |
                                         (static_cast<uint16_t>(pt_8150_4bytes[3]) << 8U));
  return TouchDecodedSample{TouchSampleKind::Contact, x, y, true};
}

// Hynitron CST9217 / CST9220 multi-touch report starting at 0xD000:
//   hdr_7[0..4] = point 0: (id << 4) | event (0x06 == TOUCH_EVENT_DOWN), X[11:4], Y[11:4], (X[3:0]<<4)|Y[3:0], Z
//   hdr_7[5]    = FINGER_COUNT (0xD005, bits [6:0]; 0 -> all fingers lifted)
//   hdr_7[6]    = SYNC_BYTE (0xD006, must equal 0xAB; writing an ack back corrupts long presses)
//   extra_pts   = optional (min(num, 5) - 1) * 5 bytes starting at 0xD007 (points 1..4, 5 bytes each)
inline constexpr TouchDecodedMultiFrame decode_cst9217_multitouch(const uint8_t hdr_7[7],
                                                                  const uint8_t *extra_pts = nullptr,
                                                                  size_t extra_len = 0U) noexcept {
  TouchDecodedMultiFrame out{};
  if (hdr_7 == nullptr || hdr_7[6] != 0xABU) {
    out.kind = TouchSampleKind::NotReady;
    return out;
  }
  const uint8_t num_touches = static_cast<uint8_t>(hdr_7[5] & 0x7FU);
  if (num_touches == 0U) {
    out.kind = TouchSampleKind::Released;
    return out;
  }
  const uint8_t clamped = (num_touches > TouchDecodedMultiFrame::kMaxPoints)
                              ? TouchDecodedMultiFrame::kMaxPoints
                              : num_touches;
  auto parse_pt = [&](const uint8_t p[5]) noexcept {
    if ((p[0] & 0x0FU) != 0x06U) return;
    if (out.count >= TouchDecodedMultiFrame::kMaxPoints) return;
    const uint8_t id = static_cast<uint8_t>((p[0] >> 4U) & 0x0FU);
    const int16_t x = static_cast<int16_t>((static_cast<uint16_t>(p[1]) << 4U) |
                                           ((static_cast<uint16_t>(p[3]) >> 4U) & 0x0FU));
    const int16_t y = static_cast<int16_t>((static_cast<uint16_t>(p[2]) << 4U) |
                                           (static_cast<uint16_t>(p[3]) & 0x0FU));
    out.points[out.count++] = TouchDecodedPoint{id, x, y};
  };
  parse_pt(hdr_7);
  if (clamped > 1U && extra_pts != nullptr) {
    for (uint8_t i = 1U; i < clamped; ++i) {
      const size_t off = static_cast<size_t>(i - 1U) * 5U;
      if (off + 5U > extra_len) break;
      parse_pt(extra_pts + off);
    }
  }
  out.kind = (out.count > 0U) ? TouchSampleKind::Contact : TouchSampleKind::Released;
  return out;
}

inline constexpr TouchDecodedSample decode_cst9217_frame(const uint8_t buf[7]) noexcept {
  const auto mf = decode_cst9217_multitouch(buf, nullptr, 0U);
  if (mf.kind == TouchSampleKind::Contact && mf.count > 0U) {
    return TouchDecodedSample{TouchSampleKind::Contact, mf.points[0].raw_x, mf.points[0].raw_y, false};
  }
  return TouchDecodedSample{mf.kind, 0, 0, false};
}

// Hynitron CST816S / CST816D / CST820 / CST826 6-byte report starting at REG 0x01 (single-point hardware).
inline constexpr TouchDecodedSample decode_cst816s_frame(const uint8_t buf[6]) noexcept {
  const int16_t x = static_cast<int16_t>(((static_cast<uint16_t>(buf[2] & 0x0FU)) << 8U) | buf[3]);
  const int16_t y = static_cast<int16_t>(((static_cast<uint16_t>(buf[4] & 0x0FU)) << 8U) | buf[5]);
  if (buf[1] == 0xFFU && x == 0x0FFF && y == 0x0FFF) {
    return TouchDecodedSample{TouchSampleKind::Released, 0, 0, false};
  }
  const uint8_t count = static_cast<uint8_t>(buf[1] & 0x0FU);
  if (count > 2U) {
    return TouchDecodedSample{TouchSampleKind::Invalid, 0, 0, false};
  }
  const uint8_t event_flag = static_cast<uint8_t>((buf[2] >> 6U) & 0x03U);
  if (count == 0U || event_flag == 0x01U) {
    return TouchDecodedSample{TouchSampleKind::Released, 0, 0, false};
  }
  if (event_flag == 0x03U || x == 0x0FFF || y == 0x0FFF) {
    return TouchDecodedSample{TouchSampleKind::Invalid, 0, 0, false};
  }
  return TouchDecodedSample{TouchSampleKind::Contact, x, y, false};
}

inline constexpr TouchDecodedMultiFrame decode_cst816s_multitouch(const uint8_t buf[6]) noexcept {
  TouchDecodedMultiFrame out{};
  if (buf == nullptr) {
    out.kind = TouchSampleKind::Invalid;
    return out;
  }
  const auto s = decode_cst816s_frame(buf);
  out.kind = s.kind;
  if (s.kind == TouchSampleKind::Contact) {
    out.points[0] = TouchDecodedPoint{0U, s.raw_x, s.raw_y};
    out.count = 1U;
  }
  return out;
}

inline constexpr const char *touch_hal_protocol_name(TouchHalProtocol p) noexcept {
  switch (p) {
    case TouchHalProtocol::FT6336: return "ft6336";
    case TouchHalProtocol::FT3168: return "ft3168";
    case TouchHalProtocol::GT911: return "gt911";
    case TouchHalProtocol::CST9217: return "cst9217";
    case TouchHalProtocol::CST816S: return "cst816s";
  }
  return "unknown";
}

inline constexpr uint16_t default_active_poll_ms(TouchHalProtocol p) noexcept {
  switch (p) {
    case TouchHalProtocol::GT911: return 8U;
    case TouchHalProtocol::FT6336:
    case TouchHalProtocol::FT3168:
    case TouchHalProtocol::CST816S: return 10U;
    case TouchHalProtocol::CST9217: return 16U;
  }
  return 10U;
}

inline constexpr uint32_t touch_post_reset_settle_ms(TouchHalProtocol p) noexcept {
  switch (p) {
    case TouchHalProtocol::FT6336:
    case TouchHalProtocol::FT3168:
      return 250U;  // FocalTech datasheet T_rst is 200-300 ms before 0xA3 CIPHER & config regs respond
    case TouchHalProtocol::GT911:
      return 56U;
    default:
      return 38U;
  }
}

static constexpr uint16_t kDefaultIdlePollMs = 28U;
static constexpr uint16_t kStandbyIdlePollMs = 28U;
static constexpr uint32_t kPolledPostReleaseHoldMs = 450U;

inline constexpr uint16_t effective_touch_poll_ms(bool finger_down, bool has_interrupt_pin,
                                                  uint16_t active_poll_ms, uint16_t idle_poll_ms,
                                                  uint32_t now_ms, uint32_t last_release_ms,
                                                  bool is_standby = false) noexcept {
  if (finger_down || has_interrupt_pin) return active_poll_ms;
  if (is_standby) {
    return (kStandbyIdlePollMs > idle_poll_ms) ? kStandbyIdlePollMs : idle_poll_ms;
  }
  if (last_release_ms != 0U && (now_ms - last_release_ms) < kPolledPostReleaseHoldMs) {
    return active_poll_ms;
  }
  return (idle_poll_ms > active_poll_ms) ? idle_poll_ms : active_poll_ms;
}

// FocalTech FT5x06 / FT6x36 / FT3x68 CIPHER (REG 0xA3) chip family IDs.
// Rejects non-FocalTech chips sharing I2C 0x38 (e.g. AHT20 status byte 0x18/0x1C, PCA9554A 0x00/0xFF).
inline constexpr bool is_known_focaltech_chip_id(uint8_t chip_id) noexcept {
  switch (chip_id) {
    case 0x06:  // FT6206 / FT6306
    case 0x08:  // FT3168 / FT3x68
    case 0x11:  // FT5316 / FT6236G
    case 0x36:  // FT6236 / FT6336U
    case 0x54:  // FT5426 / FT5446 / FT5436
    case 0x55:  // FT5x06 / FT5306 / FT5406
    case 0x58:  // FT5826
    case 0x64:  // FT6336 / FT6436
      return true;
    default:
      return false;
  }
}

// Pure bounded boot-recovery policy (max 2 retries, >= 2 s apart, after 1.5 s boot settle).
struct TouchRecoveryPolicy {
  uint8_t attempts{0};
  uint32_t last_attempt_ms{0};

  constexpr void reset() noexcept {
    attempts = 0U;
    last_attempt_ms = 0U;
  }

  constexpr bool should_attempt(bool is_failed, uint32_t now_ms) noexcept {
    if (!is_failed || now_ms <= 1500U || attempts >= 2U) return false;
    if (last_attempt_ms != 0U && (now_ms - last_attempt_ms) < 2000U) return false;
    ++attempts;
    last_attempt_ms = now_ms;
    return true;
  }
};

// Pure runtime stuck-contact & controller-reset guard: prevents transient I2C NACKs or
// stuck GT911 NotReady loops from holding touch_hf_ (0 ms loop) indefinitely.
struct TouchStuckContactGuard {
  static constexpr uint32_t kStuckReleaseMs = 250U;
  static constexpr uint16_t kStuckReleaseSkips = 12U;
  static constexpr uint32_t kRuntimeResetBackoffMs = 5000U;

  uint32_t first_skip_ms{0};
  uint16_t consecutive_skips{0};
  uint32_t last_runtime_reset_ms{0};
  bool runtime_reset_needed{false};

  constexpr void reset() noexcept {
    first_skip_ms = 0U;
    consecutive_skips = 0U;
    last_runtime_reset_ms = 0U;
    runtime_reset_needed = false;
  }

  constexpr void on_valid_frame() noexcept {
    first_skip_ms = 0U;
    consecutive_skips = 0U;
  }

  constexpr bool on_skip(bool finger_or_hf_active, uint32_t now_ms) noexcept {
    if (!finger_or_hf_active) {
      first_skip_ms = 0U;
      consecutive_skips = 0U;
      return false;
    }
    if (consecutive_skips == 0U) {
      first_skip_ms = now_ms;
    }
    if (consecutive_skips < 0xFFFFU) ++consecutive_skips;
    const bool elapsed_stuck = (consecutive_skips > 1U) && ((now_ms - first_skip_ms) >= kStuckReleaseMs);
    if (consecutive_skips >= kStuckReleaseSkips || elapsed_stuck) {
      first_skip_ms = 0U;
      consecutive_skips = 0U;
      runtime_reset_needed = true;
      return true;
    }
    return false;
  }

  constexpr bool should_attempt_runtime_reset(bool has_reset_pin, uint32_t now_ms) noexcept {
    if (!runtime_reset_needed || !has_reset_pin) return false;
    if (last_runtime_reset_ms != 0U && (now_ms - last_runtime_reset_ms) < kRuntimeResetBackoffMs) {
      return false;
    }
    runtime_reset_needed = false;
    last_runtime_reset_ms = (now_ms == 0U) ? 1U : now_ms;
    return true;
  }
};

// Pure screen-off tap-to-wake block predicate: when screen is off (display_power_state == 2)
// and tap_to_wake cannot wake the panel, Touch HAL drains IRQs silently without arming PM
// wake grace or polling I2C.
inline constexpr bool is_screen_off_touch_wake_blocked(
    int display_power_state, std::string_view tap_to_wake_opt, bool usb_connected) noexcept {
  if (display_power_state != 2) return false;
  if (tap_to_wake_opt == "Single Tap" || tap_to_wake_opt == "Double Tap") return false;
  if (tap_to_wake_opt == "Docked Only" && usb_connected) return false;
  return true;
}

struct TouchHalTelemetry {
  uint32_t irq_edges{0};
  uint32_t i2c_reads{0};
  uint32_t i2c_errors{0};
  uint32_t contacts{0};
  uint32_t releases{0};
  uint32_t wake_pulses{0};
  uint32_t max_active_gap_ms{0};
  uint32_t last_sample_ms{0};
};

inline TouchHalTelemetry &touch_hal_telemetry() noexcept {
  static TouchHalTelemetry s_tel{};
  return s_tel;
}

inline void hal_touch_pump() noexcept {
  hal::hal_touch().pump();
}

inline void hal_touch_set_sleep_mode(bool sleep) noexcept {
  hal::hal_touch().set_sleep_mode(sleep);
}

inline void hal_touch_recover_if_failed(uint32_t now_ms) noexcept {
  hal::hal_touch().recover_if_failed(now_ms);
}

inline void hal_touch_prepare_for_restart() noexcept {
  hal::hal_touch().prepare_for_restart();
}

using TouchIsStandbyFn = bool (*)();
using TouchWakeGraceFn = void (*)(uint32_t now_ms);
using TouchIrqWakeFn = void (*)() noexcept;
using TouchScreenOffBlockedFn = bool (*)();

struct TouchWakeBridge {
  TouchIsStandbyFn is_standby_fn{nullptr};
  TouchWakeGraceFn wake_grace_fn{nullptr};
  TouchIrqWakeFn wake_isr_fn{nullptr};
  TouchScreenOffBlockedFn screen_off_blocked_fn{nullptr};

  void bind(TouchIsStandbyFn is_standby, TouchWakeGraceFn wake_grace,
            TouchIrqWakeFn wake_isr = nullptr,
            TouchScreenOffBlockedFn screen_off_blocked = nullptr) noexcept {
    is_standby_fn = is_standby;
    wake_grace_fn = wake_grace;
    wake_isr_fn = wake_isr;
    screen_off_blocked_fn = screen_off_blocked;
  }

  bool is_standby() const noexcept {
    return is_standby_fn != nullptr && is_standby_fn();
  }

  bool screen_off_wake_blocked() const noexcept {
    return screen_off_blocked_fn != nullptr && screen_off_blocked_fn();
  }

  void arm_wake_grace(uint32_t now_ms) const noexcept {
    if (wake_grace_fn != nullptr) wake_grace_fn(now_ms);
  }
};

inline TouchWakeBridge &touch_wake_bridge() noexcept {
  static TouchWakeBridge s_bridge{};
  return s_bridge;
}

}  // namespace latter_core

#if defined(USE_TOUCHSCREEN) && defined(USE_I2C) && \
    __has_include("esphome/components/touchscreen/touchscreen.h") && \
    __has_include("esphome/components/i2c/i2c.h")
#include "esphome/components/i2c/i2c.h"
#include "esphome/components/touchscreen/touchscreen.h"
#include "esphome/core/gpio.h"
#include "esphome/core/helpers.h"

namespace latter_core {

struct LatterTouchIrqStore {
  std::atomic<bool> irq_pending{false};
  std::atomic<bool> hf_active{false};
  std::atomic<uint32_t> edge_count{0};
  std::atomic<TouchIrqWakeFn> wake_isr_fn{nullptr};
#ifdef USE_ESP32
  static void IRAM_ATTR gpio_intr(LatterTouchIrqStore *store);
#else
  static void gpio_intr(LatterTouchIrqStore *store);
#endif
};

// Keep <=4 B so ESP-IDF IRAM noflash stdatomic helpers handle ISR/main-loop access under -mdisable-hardware-atomics.
static_assert(sizeof(LatterTouchIrqStore::irq_pending) <= 4U &&
                  sizeof(LatterTouchIrqStore::hf_active) <= 4U &&
                  sizeof(LatterTouchIrqStore::edge_count) <= 4U &&
                  sizeof(LatterTouchIrqStore::wake_isr_fn) == sizeof(void *),
              "LatterTouchIrqStore atomics must stay native-word-sized for IRAM ISR stdatomic access");
#if defined(USE_ESP32) && !defined(LATTER_HOST_TEST) && (UINTPTR_MAX == 0xFFFFFFFFu)
static_assert(sizeof(LatterTouchIrqStore::wake_isr_fn) <= 4U,
              "LatterTouchIrqStore::wake_isr_fn must stay <=4 B on 32-bit ESP32 for IRAM ISR access");
#endif

class LatterTouchscreen : public ::esphome::touchscreen::Touchscreen,
                          public ::esphome::i2c::I2CDevice,
                          public hal::ITouchDriver {
 public:
  void set_protocol(TouchHalProtocol proto);
  void set_interrupt_pin(::esphome::InternalGPIOPin *pin) { this->interrupt_pin_ = pin; }
  void set_reset_pin(::esphome::GPIOPin *pin) { this->reset_pin_ = pin; }
  void set_active_poll_ms(uint16_t ms);

  // hal::ITouchDriver implementation
  const char *name() const noexcept override { return touch_hal_protocol_name(this->protocol_); }
  uint8_t max_points() const noexcept override { return touch_protocol_max_points(this->protocol_); }
  bool is_ready() const noexcept override { return this->setup_complete_ && !this->is_failed(); }
  void pump() noexcept override { this->pump_from_host(); }
  void set_sleep_mode(bool sleep) noexcept override;
  void recover_if_failed(uint32_t now_ms) noexcept override;
  void prepare_for_restart() noexcept override;
  TouchFrame last_frame() const noexcept override { return this->last_frame_; }

  float get_setup_priority() const override;
  void setup() override;
  void update() override;
  void loop() override;
  void pump_from_host();

 protected:
  void finish_setup_();
  void finish_cst9217_setup_();
  void complete_setup_ready_();
  bool init_controller_();
  void consume_edge_delta_(uint32_t now);
  uint16_t effective_poll_ms_() const noexcept;
  void emit_ui_touch_frame_(uint32_t now, bool force_release = false) noexcept;
  void service_once_(uint32_t now);
  void update_touches() override;

  TouchHalProtocol protocol_{TouchHalProtocol::FT6336};
  ::esphome::InternalGPIOPin *interrupt_pin_{nullptr};
  ::esphome::GPIOPin *reset_pin_{nullptr};
  LatterTouchIrqStore irq_store_{};
  ::esphome::HighFrequencyLoopRequester touch_hf_{};
  TouchRecoveryPolicy recovery_policy_{};
  TouchStuckContactGuard stuck_guard_{};
  TouchFrame last_frame_{};
  uint32_t last_edge_snapshot_{0};
  uint32_t last_service_ms_{0};
  uint32_t last_release_ms_{0};
  uint32_t last_prof_tel_ms_{0};
  uint32_t last_prof_reads_{0};
  uint16_t active_poll_ms_{10};
  uint16_t detected_chip_id_{0};
  int8_t last_sleep_mode_{-1};
  bool focaltech_id_verified_{false};
  bool active_poll_explicit_{false};
  bool setup_complete_{false};
  bool irq_active_high_{false};
  bool finger_down_{false};
  bool hf_held_{false};
  bool poll_due_{false};
  bool in_service_{false};
  bool had_irq_this_pass_{false};
  bool wake_pulse_active_{false};
};

}  // namespace latter_core
#endif
