#pragma once

// Latter presence beacon: an iBeacon advertised with four raw HCI commands and no Bluetooth host stack.
// Two transports, chosen at build time:
//   - on-chip controller (ESP32-S3 and other chips with Bluetooth): ESP-IDF VHCI;
//   - esp_hosted co-processor (ESP32-P4 + C6): esp_hosted's custom-stack HCI byte pipe.
// Everything else (state machine, commands, payload, logs, control surface) is shared. See __init__.py.

#include "esphome/core/defines.h"
#include "esphome/core/component.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#ifndef USE_LATTER_BEACON_HOSTED
#include <esp_bt.h>
#endif

namespace esphome::latter_beacon {

// Compact fixed-size entry for raw-HCI passive iBeacon observation (< 512 B total budget, zero heap).
struct ObservedIBeacon {
  uint16_t major{0};
  uint16_t minor{0};
  int8_t rssi{-127};
  int8_t rssi_ema{-127};
  int8_t measured_power{-59};
  uint8_t hit_count{0};
  uint32_t last_seen_ms{0};
};
static_assert(sizeof(ObservedIBeacon) <= 16U, "ObservedIBeacon must stay <= 16 B");

class LatterBeacon : public Component {
 public:
  static constexpr size_t kMaxObservedBeacons = 8U;

  explicit LatterBeacon(const std::array<uint8_t, 16> &uuid) : uuid_(uuid) {}

  void setup() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  void set_major(uint16_t major);
  void set_minor(uint16_t minor);
  void set_measured_power(int8_t power);
  void set_min_interval(uint32_t ms) { this->min_interval_ms_ = ms; }
  void set_max_interval(uint32_t ms) { this->max_interval_ms_ = ms; }
  uint16_t major() const noexcept { return this->major_; }
  uint16_t minor() const noexcept { return this->minor_; }
  int8_t measured_power() const noexcept { return this->measured_power_; }
#ifndef USE_LATTER_BEACON_HOSTED
  void set_tx_power(esp_power_level_t level);
#endif
  bool set_tx_power_dbm(int8_t dbm);

  /// Start the controller (if down) and enable advertising; resumes in <1 ms via LE_Set_Adv_Enable(1) when paused.
  void enable();
  /// Pause advertising in <1 ms via raw HCI LE_Set_Adv_Enable(0) while keeping the controller/HCI pipe warm.
  void pause();
  /// Stop advertising and shut the controller down, returning its memory.
  void disable();
  /// True while logically active (from enable() until pause(), disable(), or start failure).
  bool is_active() const { return this->active_; }
  /// True while advertising is paused with the BT controller / esp_hosted HCI pipe kept initialized.
  bool is_paused() const { return this->paused_; }
  /// True while advertising at the short post-wake burst cadence (150-250 ms) before stepping down.
  bool is_wake_burst_active() const { return this->wake_burst_active_; }
  /// Step down from the post-wake burst cadence to steady-state advertising intervals (called by 3.5 s timeout).
  void relax_wake_burst();
  /// True whenever the BT controller / esp_hosted HCI pipe is initialized (active or paused).
  bool is_transport_up() const { return this->transport_ready_; }
  /// True for a minute after a failed start, so the power policy does not retry every second.
  bool is_failed() const;
  /// [PROF:BLE] heap lines on/off (follows the Telemetry Profiler switch).
  void set_profile_logging(bool on) { this->profile_logging_ = on; }
  /// Update the 128-bit iBeacon UUID from a canonical hex/UUID string, persist in NVS if changed, and refresh if up.
  bool set_uuid_hex(std::string_view uuid_str);
  /// Update the 128-bit iBeacon UUID in memory from raw 16 bytes and refresh live advertising/scan filter if changed.
  void set_uuid_bytes(const std::array<uint8_t, 16> &uuid);
  const std::array<uint8_t, 16> &uuid_bytes() const noexcept { return this->uuid_; }
  /// Format the active 128-bit iBeacon UUID into a NUL-terminated uppercase canonical UUID string (`36` chars + NUL).
  void format_uuid_cstr(char out[37]) const;

  // --- Stationary Anchor Raw-HCI Passive iBeacon Observer Seam (0x200B / 0x200C / 0x3E:0x02) ---
  /// Enable or disable low-duty passive BLE scanning for iBeacons matching `uuid_` (zero NimBLE/Bluedroid stack).
  void set_passive_scan_enabled(bool enabled, uint16_t window_ms = 30U, uint16_t interval_ms = 300U);
  bool is_passive_scan_wanted() const noexcept { return this->scan_wanted_; }
  bool is_passive_scan_active() const noexcept { return this->scan_enabled_; }
  /// Drain any pending lock-free VHCI/esp_hosted advertising reports into the bounded 8-entry observer table.
  size_t harvest_scan_reports(uint32_t now_ms = 0U) noexcept;
  /// Evict observed iBeacons older than `max_age_ms` and return remaining entry count.
  size_t prune_stale_observed(uint32_t now_ms, uint32_t max_age_ms = 15000U) noexcept;
  void clear_observed() noexcept;
  size_t observed_count() noexcept;
  const ObservedIBeacon *observed_beacons() noexcept;
  const ObservedIBeacon *strongest_observed(uint32_t now_ms = 0U, uint32_t max_age_ms = 15000U) noexcept;

 protected:
  // Transport (one implementation per build).
  int transport_up_();
  void transport_down_();
  bool transport_can_send_();
  bool transport_send_(const uint8_t *frame, uint16_t len);

  bool send_step_(uint8_t step);
  bool send_adv_enable_(bool enable, uint32_t now_ms);
  bool send_scan_params_(uint32_t now_ms);
  bool send_scan_enable_(bool enable, uint32_t now_ms);
  void publish_scan_filter_uuid_() const noexcept;
  bool harvest_cmd_complete_();
  void fail_(const char *what, int err);
  void stop_(const char *log_what);
  void refresh_adv_payload_();
  void log_internal_heap_(const char *phase);

  std::array<uint8_t, 16> uuid_;
  uint16_t major_{1};
  uint16_t minor_{0};
  int8_t measured_power_{-59};
  uint32_t min_interval_ms_{500};
  uint32_t max_interval_ms_{1000};
#ifndef USE_LATTER_BEACON_HOSTED
  esp_power_level_t tx_power_{ESP_PWR_LVL_P3};
#endif

  bool transport_ready_{false};
  bool active_{false};
  bool paused_{false};
  bool configured_{false};
  bool adv_enabled_{false};
  uint8_t step_{0};
  bool cmd_in_flight_{false};
  uint16_t cmd_opcode_{0};
  uint32_t cmd_sent_ms_{0};
  uint32_t step_wait_ms_{0};
  uint32_t retry_after_ms_{0};
  uint8_t fail_streak_{0};
  bool failed_{false};
  bool profile_logging_{false};
  bool log_adv_heap_once_{false};
  bool wake_burst_active_{false};
  bool relax_params_pending_{false};
  bool burst_timer_armed_{false};

  bool reset_done_{false};
  bool scan_wanted_{false};
  bool scan_enabled_{false};
  bool scan_params_dirty_{false};
  uint16_t scan_window_ms_{30U};
  uint16_t scan_interval_ms_{300U};
  uint8_t observed_count_{0U};
  std::array<ObservedIBeacon, kMaxObservedBeacons> observed_{};
};

}  // namespace esphome::latter_beacon
