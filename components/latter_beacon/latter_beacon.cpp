#include "latter_beacon.h"

#include "esphome/core/defines.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

#include <esp_heap_caps.h>
#include <nvs.h>
#include <nvs_flash.h>

#ifdef USE_LATTER_BEACON_HOSTED
#include "esp_hosted_bt_host_stack.h"
#endif

namespace esphome::latter_beacon {

static const char *const TAG = "latter_beacon";
static constexpr const char *kBeaconNvsNamespace = "latter_prefs";
static constexpr const char *kBeaconUuidNvsKey = "ble_uuid";
static constexpr const char *kBeaconMajorNvsKey = "ble_major";
static constexpr const char *kBeaconMinorNvsKey = "ble_minor";

static constexpr uint32_t STEP_TIMEOUT_MS = 1000;
static constexpr uint32_t RETRY_AFTER_FAILURE_MS = 60000;
static constexpr uint32_t RETRY_MAX_BACKOFF_MS = 300000;
static constexpr uint32_t WAKE_BURST_MIN_MS = 150;
static constexpr uint32_t WAKE_BURST_MAX_MS = 250;
static constexpr uint32_t WAKE_BURST_DURATION_MS = 3500;
static constexpr uint32_t WAKE_BURST_TIMEOUT_ID = 0x4C420001U;
static constexpr uint8_t CONFIG_STEP_COUNT = 3;  // reset, advertising parameters, advertising data

static constexpr uint16_t HCI_OP_RESET = 0x0C03;
static constexpr uint16_t HCI_OP_LE_SET_ADV_PARAMS = 0x2006;
static constexpr uint16_t HCI_OP_LE_SET_ADV_DATA = 0x2008;
static constexpr uint16_t HCI_OP_LE_SET_ADV_ENABLE = 0x200A;
static constexpr uint16_t HCI_OP_LE_SET_SCAN_PARAMS = 0x200B;
static constexpr uint16_t HCI_OP_LE_SET_SCAN_ENABLE = 0x200C;

static constexpr uint8_t HCI_EVT_CMD_COMPLETE = 0x0E;
static constexpr uint8_t HCI_EVT_LE_META = 0x3E;
static constexpr uint8_t HCI_SUBEVT_LE_ADV_REPORT = 0x02;

static constexpr uint16_t step_opcode(uint8_t step) {
  switch (step) {
    case 0:
      return HCI_OP_RESET;
    case 1:
      return HCI_OP_LE_SET_ADV_PARAMS;
    case 2:
      return HCI_OP_LE_SET_ADV_DATA;
    default:
      return HCI_OP_LE_SET_ADV_ENABLE;
  }
}

// [PROF:BLE] internal RAM (bytes) at the controller's lifecycle points: pre_enable minus advertising is
// what the running controller holds; pre_enable minus disabled is what it did not give back. Logged only
// while the Telemetry Profiler is on (set_profile_logging), like every other [PROF:*] INFO line.
void LatterBeacon::log_internal_heap_(const char *phase) {
  if (!this->profile_logging_)
    return;
  ESP_LOGI(TAG, "[PROF:BLE] phase=%s int_free=%u int_max_blk=%u", phase,
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
           static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
}

// HCI events arrive on the controller's (or the hosted transport's) task: only atomics cross over.
static std::atomic<bool> s_cmd_complete{false};
static std::atomic<uint8_t> s_cmd_status{0};
static std::atomic<uint16_t> s_cmd_opcode{0};

// Lock-free passive scan filter UUID + 8-slot SPSC report ring (< 112 B static RAM, zero heap).
struct RawScanSample {
  uint16_t major;
  uint16_t minor;
  int8_t rssi;
  int8_t measured_power;
  uint32_t seen_ms;
};
static constexpr uint32_t kScanRingCap = 8U;
static constexpr uint32_t kScanRingMask = kScanRingCap - 1U;
static RawScanSample s_scan_ring[kScanRingCap]{};
static std::atomic<uint32_t> s_scan_head{0U};
static std::atomic<uint32_t> s_scan_tail{0U};
static std::atomic<bool> s_scan_filter_armed{false};
static std::atomic<uint32_t> s_scan_uuid_seq{0U};
static uint8_t s_scan_uuid[16]{};

static bool match_scan_uuid_seqlock(const uint8_t *candidate16) noexcept {
  if (!s_scan_filter_armed.load(std::memory_order_acquire)) return false;
  uint8_t snap[16];
  for (int tries = 0; tries < 4; ++tries) {
    const uint32_t s1 = s_scan_uuid_seq.load(std::memory_order_acquire);
    if ((s1 & 1U) != 0U) continue;
    std::memcpy(snap, s_scan_uuid, sizeof(snap));
    std::atomic_thread_fence(std::memory_order_acquire);
    const uint32_t s2 = s_scan_uuid_seq.load(std::memory_order_relaxed);
    if (s1 == s2) {
      return std::memcmp(snap, candidate16, sizeof(snap)) == 0;
    }
  }
  return false;
}

static void push_raw_scan_sample(uint16_t major, uint16_t minor, int8_t rssi, int8_t tx_pwr) noexcept {
  const uint32_t h = s_scan_head.load(std::memory_order_relaxed);
  const uint32_t t = s_scan_tail.load(std::memory_order_acquire);
  if (static_cast<uint32_t>(h - t) >= kScanRingCap) {
    return;  // Bounded SPSC: drop burst excess without blocking controller task
  }
  const uint32_t now_ms = millis();
  s_scan_ring[h & kScanRingMask] = RawScanSample{
      major, minor, rssi, tx_pwr, (now_ms != 0U) ? now_ms : 1U};
  s_scan_head.store(h + 1U, std::memory_order_release);
}

// Parse H4 LE_Meta_Event (0x3E) -> LE_Advertising_Report (subevent 0x02) for Apple iBeacon (0x4C 0x00 0x02 0x15).
static void parse_le_adv_report_frame(const uint8_t *frame, uint16_t len) noexcept {
  if (len < 15U || !s_scan_filter_armed.load(std::memory_order_relaxed)) return;
  const uint16_t evt_end = std::min<uint16_t>(len, static_cast<uint16_t>(3U + frame[2]));
  if (evt_end < 15U || frame[3] != HCI_SUBEVT_LE_ADV_REPORT) return;
  const uint8_t num_reports = frame[4];
  if (num_reports == 0U || num_reports > 16U) return;

  uint16_t pos = 5U;
  for (uint8_t r = 0U; r < num_reports; ++r) {
    // Minimum single report: event_type(1) + addr_type(1) + addr(6) + data_len(1) + rssi(1) = 10 B
    if (pos + 10U > evt_end) break;
    const uint8_t data_len = frame[pos + 8U];
    if (data_len > 31U || pos + 9U + data_len + 1U > evt_end) break;
    const uint8_t *ad = frame + pos + 9U;
    const int8_t rssi = static_cast<int8_t>(frame[pos + 9U + data_len]);
    pos = static_cast<uint16_t>(pos + 10U + data_len);

    // 0x7F (127) indicates RSSI unavailable per Bluetooth Core Spec Vol 4 Part E 7.7.65.2.
    if (rssi <= -127 || rssi >= 20) continue;

    uint8_t ad_pos = 0U;
    while (ad_pos < data_len) {
      const uint8_t field_len = ad[ad_pos];
      if (field_len == 0U || static_cast<uint16_t>(ad_pos) + 1U + field_len > data_len) break;
      const uint8_t ad_type = ad[ad_pos + 1U];
      // Manufacturer Specific Data (0xFF): type(1) + Apple(0x4C,0x00) + iBeacon(0x02,0x15) + UUID(16) + Maj(2) + Min(2) + TxPwr(1) = 26 B
      if (ad_type == 0xFFU && field_len >= 26U) {
        const uint8_t *m = ad + ad_pos + 2U;
        if (m[0] == 0x4CU && m[1] == 0x00U && m[2] == 0x02U && m[3] == 0x15U) {
          if (match_scan_uuid_seqlock(m + 4U)) {
            const uint16_t maj = (static_cast<uint16_t>(m[20]) << 8U) | static_cast<uint16_t>(m[21]);
            const uint16_t min = (static_cast<uint16_t>(m[22]) << 8U) | static_cast<uint16_t>(m[23]);
            const int8_t tx_pwr = static_cast<int8_t>(m[24]);
            push_raw_scan_sample(maj, min, rssi, tx_pwr);
          }
          break;
        }
      }
      ad_pos = static_cast<uint8_t>(ad_pos + 1U + field_len);
    }
  }
}

// One H4 HCI frame from the controller.
// - Command Complete: [0x04][0x0E][len][num pkts][opcode lo][opcode hi][status]
// - LE Meta Event:    [0x04][0x3E][len][subevent=0x02]...
static void on_hci_frame(const uint8_t *frame, uint16_t len) {
  if (len >= 7U && frame[0] == 0x04U && frame[1] == HCI_EVT_CMD_COMPLETE) {
    const uint16_t opcode = static_cast<uint16_t>(frame[4]) | (static_cast<uint16_t>(frame[5]) << 8);
    s_cmd_opcode.store(opcode, std::memory_order_relaxed);
    s_cmd_status.store(frame[6], std::memory_order_relaxed);
    s_cmd_complete.store(true, std::memory_order_release);
  } else if (len >= 15U && frame[0] == 0x04U && frame[1] == HCI_EVT_LE_META) {
    parse_le_adv_report_frame(frame, len);
  }
}

// ---------------------------------------------------------------------------------------------------
// Transport: on-chip controller over VHCI
// ---------------------------------------------------------------------------------------------------
#ifndef USE_LATTER_BEACON_HOSTED

static void vhci_send_available() {}
static int vhci_recv(uint8_t *data, uint16_t len) {
  on_hci_frame(data, len);
  return 0;
}
static esp_vhci_host_callback_t s_vhci_callbacks = {vhci_send_available, vhci_recv};

int LatterBeacon::transport_up_() {
  esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
  esp_err_t err = esp_bt_controller_init(&cfg);
  if (err != ESP_OK)
    return err;
  err = esp_bt_controller_enable(ESP_BT_MODE_BLE);
  if (err == ESP_OK)
    err = esp_vhci_host_register_callback(&s_vhci_callbacks);
  if (err != ESP_OK) {
    this->transport_down_();
    return err;
  }
  esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, this->tx_power_);
  return ESP_OK;
}

void LatterBeacon::transport_down_() {
  if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_ENABLED)
    esp_bt_controller_disable();
  if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_INITED)
    esp_bt_controller_deinit();
}

bool LatterBeacon::transport_can_send_() { return esp_vhci_host_check_send_available(); }

bool LatterBeacon::transport_send_(const uint8_t *frame, uint16_t len) {
  esp_vhci_host_send_packet(const_cast<uint8_t *>(frame), len);
  return true;
}

// ---------------------------------------------------------------------------------------------------
// Transport: esp_hosted co-processor (custom-stack HCI byte pipe; no Bluedroid or NimBLE on the host)
// ---------------------------------------------------------------------------------------------------
#else

static esp_hosted_bt_hci_tx_fn_t s_hosted_tx = nullptr;
static void hosted_rx(const uint8_t *frame, uint16_t len, void * /*ctx*/) { on_hci_frame(frame, len); }

int LatterBeacon::transport_up_() {
  esp_hosted_bt_host_stack_cfg_t cfg{};
  cfg.stack = ESP_HOSTED_BT_HOST_STACK_CUSTOM;
  cfg.bt_mac = nullptr;  // the co-processor's own Bluetooth address
  cfg.bring_up_controller = true;
  cfg.controller_ready_timeout_ms = 2000;
  cfg.custom.rx = hosted_rx;
  cfg.custom.ctx = nullptr;
  const esp_err_t err = esp_hosted_bt_host_stack_setup(&cfg);
  if (err != ESP_OK || cfg.custom.tx == nullptr) {
    esp_hosted_bt_host_stack_teardown();
    return err != ESP_OK ? err : ESP_FAIL;
  }
  s_hosted_tx = cfg.custom.tx;
  return ESP_OK;
}

void LatterBeacon::transport_down_() {
  s_hosted_tx = nullptr;
  esp_hosted_bt_host_stack_teardown();
}

bool LatterBeacon::transport_can_send_() { return s_hosted_tx != nullptr; }

bool LatterBeacon::transport_send_(const uint8_t *frame, uint16_t len) {
  return s_hosted_tx != nullptr && s_hosted_tx(frame, len) == 0;
}

#endif

// ---------------------------------------------------------------------------------------------------
// Shared: state machine, HCI commands, iBeacon payload
// ---------------------------------------------------------------------------------------------------

// Advertising interval in 0.625 ms units (legacy non-connectable: 100 ms to 10.24 s).
static uint16_t adv_units(uint32_t ms) {
  return static_cast<uint16_t>(std::clamp<uint32_t>(ms * 8U / 5U, 0x00A0U, 0x4000U));
}

// Passive scan interval/window in 0.625 ms units (2.5 ms to 10.24 s).
static uint16_t scan_units(uint32_t ms) {
  return static_cast<uint16_t>(std::clamp<uint32_t>(ms * 8U / 5U, 0x0004U, 0x4000U));
}

static int hex_nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

void LatterBeacon::setup() {
  nvs_handle_t h = 0;
  if (nvs_open(kBeaconNvsNamespace, NVS_READONLY, &h) == ESP_OK) {
    std::array<uint8_t, 16> stored{};
    size_t sz = stored.size();
    if (nvs_get_blob(h, kBeaconUuidNvsKey, stored.data(), &sz) == ESP_OK && sz == stored.size()) {
      this->uuid_ = stored;
    }
    uint8_t maj_le[2]{};
    sz = sizeof(maj_le);
    if (nvs_get_blob(h, kBeaconMajorNvsKey, maj_le, &sz) == ESP_OK && sz == sizeof(maj_le)) {
      const uint16_t m = static_cast<uint16_t>(maj_le[0]) | (static_cast<uint16_t>(maj_le[1]) << 8U);
      if (m > 0U) this->major_ = m;
    }
    uint8_t min_le[2]{};
    sz = sizeof(min_le);
    if (nvs_get_blob(h, kBeaconMinorNvsKey, min_le, &sz) == ESP_OK && sz == sizeof(min_le)) {
      const uint16_t m = static_cast<uint16_t>(min_le[0]) | (static_cast<uint16_t>(min_le[1]) << 8U);
      if (m > 0U) this->minor_ = m;
    }
    nvs_close(h);
  }
  this->publish_scan_filter_uuid_();
  this->disable_loop();
}

void LatterBeacon::refresh_adv_payload_() {
  if (!this->transport_ready_)
    return;
  if (this->active_) {
    this->pause();
    if (this->configured_) {
      this->configured_ = false;
      this->step_ = this->relax_params_pending_ ? 1 : 2;
      this->relax_params_pending_ = false;
    }
    this->enable();
  } else if (this->paused_ && this->configured_) {
    this->configured_ = false;
    this->step_ = this->relax_params_pending_ ? 1 : 2;
    this->relax_params_pending_ = false;
  }
}

void LatterBeacon::set_major(uint16_t major) {
  if (this->major_ == major)
    return;
  this->major_ = major;
  this->refresh_adv_payload_();
}

void LatterBeacon::set_minor(uint16_t minor) {
  if (this->minor_ == minor)
    return;
  this->minor_ = minor;
  this->refresh_adv_payload_();
}

void LatterBeacon::set_measured_power(int8_t power) {
  if (this->measured_power_ == power)
    return;
  this->measured_power_ = power;
  this->refresh_adv_payload_();
}

#ifndef USE_LATTER_BEACON_HOSTED
void LatterBeacon::set_tx_power(esp_power_level_t level) {
  if (this->tx_power_ == level)
    return;
  this->tx_power_ = level;
  if (this->transport_ready_) {
    esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, this->tx_power_);
  }
}
#endif

bool LatterBeacon::set_tx_power_dbm(int8_t dbm) {
#ifndef USE_LATTER_BEACON_HOSTED
  esp_power_level_t lvl = ESP_PWR_LVL_P3;
  switch (dbm) {
    case -12: lvl = ESP_PWR_LVL_N12; break;
    case -9:  lvl = ESP_PWR_LVL_N9;  break;
    case -6:  lvl = ESP_PWR_LVL_N6;  break;
    case -3:  lvl = ESP_PWR_LVL_N3;  break;
    case 0:   lvl = ESP_PWR_LVL_N0;  break;
    case 3:   lvl = ESP_PWR_LVL_P3;  break;
    case 6:   lvl = ESP_PWR_LVL_P6;  break;
    case 9:   lvl = ESP_PWR_LVL_P9;  break;
    default:  return false;
  }
  this->set_tx_power(lvl);
  return true;
#else
  (void)dbm;
  return false;
#endif
}

bool LatterBeacon::set_uuid_hex(std::string_view uuid_str) {
  std::array<uint8_t, 16> parsed{};
  size_t nibbles = 0;
  int hi = -1;
  for (char ch : uuid_str) {
    if (ch == '-' || ch == ' ') continue;
    int v = hex_nibble(ch);
    if (v < 0 || nibbles >= 32) return false;
    if ((nibbles & 1U) == 0U) {
      hi = v;
    } else {
      parsed[nibbles >> 1U] = static_cast<uint8_t>((hi << 4) | v);
    }
    ++nibbles;
  }
  if (nibbles != 32) return false;
  if (parsed == this->uuid_) return true;

  this->uuid_ = parsed;
  this->publish_scan_filter_uuid_();
  nvs_handle_t h = 0;
  if (nvs_open(kBeaconNvsNamespace, NVS_READWRITE, &h) == ESP_OK) {
    if (nvs_set_blob(h, kBeaconUuidNvsKey, this->uuid_.data(), this->uuid_.size()) == ESP_OK) {
      nvs_commit(h);
    }
    nvs_close(h);
  }
  this->refresh_adv_payload_();
  return true;
}

void LatterBeacon::set_uuid_bytes(const std::array<uint8_t, 16> &uuid) {
  if (uuid == this->uuid_) return;
  this->uuid_ = uuid;
  this->publish_scan_filter_uuid_();
  this->refresh_adv_payload_();
}

void LatterBeacon::format_uuid_cstr(char out[37]) const {
  if (out == nullptr) return;
  const auto &u = this->uuid_;
  std::snprintf(out, 37,
                "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7],
                u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
}

bool LatterBeacon::is_failed() const {
  return this->failed_ && static_cast<int32_t>(millis() - this->retry_after_ms_) < 0;
}

bool LatterBeacon::send_adv_enable_(bool enable, uint32_t now_ms) {
  const uint8_t pkt[] = {0x01, 0x0A, 0x20, 0x01, static_cast<uint8_t>(enable ? 0x01 : 0x00)};
  s_cmd_complete.store(false, std::memory_order_relaxed);
  if (!this->transport_send_(pkt, sizeof(pkt)))
    return false;
  this->adv_enabled_ = enable;
  this->cmd_in_flight_ = true;
  this->cmd_opcode_ = HCI_OP_LE_SET_ADV_ENABLE;
  this->cmd_sent_ms_ = now_ms;
  this->step_wait_ms_ = now_ms;
  return true;
}

void LatterBeacon::publish_scan_filter_uuid_() const noexcept {
  const uint32_t s = s_scan_uuid_seq.load(std::memory_order_relaxed);
  s_scan_uuid_seq.store(s + 1U, std::memory_order_relaxed);
  std::atomic_thread_fence(std::memory_order_release);
  std::memcpy(s_scan_uuid, this->uuid_.data(), this->uuid_.size());
  s_scan_uuid_seq.store(s + 2U, std::memory_order_release);
}

bool LatterBeacon::send_scan_params_(uint32_t now_ms) {
  const uint16_t int_u = scan_units(this->scan_interval_ms_);
  const uint16_t win_u = std::min<uint16_t>(scan_units(this->scan_window_ms_), int_u);
  const uint8_t pkt[] = {
      0x01, 0x0B, 0x20, 0x07,
      0x00,  // LE_Scan_Type: 0x00 = Passive Scanning (zero SCAN_REQ radio chatter)
      static_cast<uint8_t>(int_u & 0xFFU), static_cast<uint8_t>(int_u >> 8U),
      static_cast<uint8_t>(win_u & 0xFFU), static_cast<uint8_t>(win_u >> 8U),
      0x00,  // Own_Address_Type: Public
      0x00   // Scanning_Filter_Policy: Accept all advertising packets
  };
  s_cmd_complete.store(false, std::memory_order_relaxed);
  if (!this->transport_send_(pkt, sizeof(pkt)))
    return false;
  this->scan_params_dirty_ = false;
  this->cmd_in_flight_ = true;
  this->cmd_opcode_ = HCI_OP_LE_SET_SCAN_PARAMS;
  this->cmd_sent_ms_ = now_ms;
  this->step_wait_ms_ = now_ms;
  return true;
}

bool LatterBeacon::send_scan_enable_(bool enable, uint32_t now_ms) {
  const uint8_t pkt[] = {
      0x01, 0x0C, 0x20, 0x02,
      static_cast<uint8_t>(enable ? 0x01U : 0x00U),
      0x00  // Filter_Duplicates: 0x00 = Disabled so live RSSI updates stream continuously
  };
  s_cmd_complete.store(false, std::memory_order_relaxed);
  if (!this->transport_send_(pkt, sizeof(pkt)))
    return false;
  this->scan_enabled_ = enable;
  this->cmd_in_flight_ = true;
  this->cmd_opcode_ = HCI_OP_LE_SET_SCAN_ENABLE;
  this->cmd_sent_ms_ = now_ms;
  this->step_wait_ms_ = now_ms;
  return true;
}

void LatterBeacon::set_passive_scan_enabled(bool enabled, uint16_t window_ms, uint16_t interval_ms) {
  const uint16_t clamped_int = std::clamp<uint16_t>(interval_ms, 10U, 10240U);
  const uint16_t clamped_win = std::clamp<uint16_t>(window_ms, 4U, clamped_int);
  const bool params_changed =
      (clamped_win != this->scan_window_ms_) || (clamped_int != this->scan_interval_ms_);
  this->scan_window_ms_ = clamped_win;
  this->scan_interval_ms_ = clamped_int;
  this->publish_scan_filter_uuid_();
  s_scan_filter_armed.store(enabled, std::memory_order_release);

  if (enabled) {
    if (!this->scan_wanted_ || params_changed) {
      this->scan_params_dirty_ = true;
    }
    this->scan_wanted_ = true;
    if (!this->transport_ready_ && !this->is_failed()) {
      this->failed_ = false;
      this->log_internal_heap_("pre_enable");
      const int err = this->transport_up_();
      if (err != 0) {
        this->fail_("controller start (scan)", err);
        return;
      }
      this->transport_ready_ = true;
      this->paused_ = !this->active_;
      this->configured_ = false;
      this->reset_done_ = false;
      this->adv_enabled_ = false;
      this->scan_enabled_ = false;
      this->scan_params_dirty_ = true;
      this->step_ = 0;
      this->cmd_in_flight_ = false;
      this->cmd_opcode_ = 0;
    }
    if (this->transport_ready_) {
      this->step_wait_ms_ = millis();
      this->enable_loop();
    }
  } else {
    this->scan_wanted_ = false;
    this->scan_params_dirty_ = false;
    // Drain & clear stale ring frames on disable
    s_scan_tail.store(s_scan_head.load(std::memory_order_acquire), std::memory_order_release);
    if (this->transport_ready_ && this->scan_enabled_) {
      this->step_wait_ms_ = millis();
      this->enable_loop();
    }
  }
}

size_t LatterBeacon::harvest_scan_reports(uint32_t now_ms) noexcept {
  const uint32_t fallback_now = (now_ms != 0U) ? now_ms : millis();
  size_t harvested = 0U;
  uint32_t t = s_scan_tail.load(std::memory_order_relaxed);
  const uint32_t h = s_scan_head.load(std::memory_order_acquire);
  while (t != h) {
    const RawScanSample smp = s_scan_ring[t & kScanRingMask];
    ++t;
    // Ignore self-echo if own major/minor ever loops back.
    if (smp.major == this->major_ && smp.minor == this->minor_) {
      continue;
    }
    ++harvested;
    const uint32_t stamp = (now_ms != 0U) ? now_ms : ((smp.seen_ms != 0U) ? smp.seen_ms : fallback_now);

    int match_idx = -1;
    for (uint8_t i = 0U; i < this->observed_count_; ++i) {
      if (this->observed_[i].major == smp.major && this->observed_[i].minor == smp.minor) {
        match_idx = static_cast<int>(i);
        break;
      }
    }
    if (match_idx >= 0) {
      auto &e = this->observed_[static_cast<size_t>(match_idx)];
      e.rssi = smp.rssi;
      const int ema = (3 * static_cast<int>(e.rssi_ema) + static_cast<int>(smp.rssi)) / 4;
      e.rssi_ema = static_cast<int8_t>(std::clamp(ema, -126, 20));
      e.measured_power = smp.measured_power;
      if (e.hit_count < 255U) ++e.hit_count;
      e.last_seen_ms = stamp;
      continue;
    }

    size_t slot = this->observed_count_;
    if (slot < kMaxObservedBeacons) {
      ++this->observed_count_;
    } else {
      // Evict oldest (or weakest on tie) observed entry.
      slot = 0U;
      for (size_t i = 1U; i < kMaxObservedBeacons; ++i) {
        const auto &cur = this->observed_[i];
        const auto &best = this->observed_[slot];
        const int32_t age_diff = static_cast<int32_t>(cur.last_seen_ms - best.last_seen_ms);
        if (age_diff < 0 || (age_diff == 0 && cur.rssi_ema < best.rssi_ema)) {
          slot = i;
        }
      }
    }
    this->observed_[slot] = ObservedIBeacon{
        smp.major, smp.minor, smp.rssi, smp.rssi, smp.measured_power, 1U, stamp};
  }
  s_scan_tail.store(t, std::memory_order_release);
  return harvested;
}

size_t LatterBeacon::prune_stale_observed(uint32_t now_ms, uint32_t max_age_ms) noexcept {
  (void)this->harvest_scan_reports(now_ms);
  uint8_t write_idx = 0U;
  for (uint8_t i = 0U; i < this->observed_count_; ++i) {
    const uint32_t age = static_cast<uint32_t>(now_ms - this->observed_[i].last_seen_ms);
    if (age <= max_age_ms) {
      if (write_idx != i) {
        this->observed_[write_idx] = this->observed_[i];
      }
      ++write_idx;
    }
  }
  for (uint8_t i = write_idx; i < this->observed_count_; ++i) {
    this->observed_[i] = ObservedIBeacon{};
  }
  this->observed_count_ = write_idx;
  return this->observed_count_;
}

void LatterBeacon::clear_observed() noexcept {
  s_scan_tail.store(s_scan_head.load(std::memory_order_acquire), std::memory_order_release);
  this->observed_count_ = 0U;
  this->observed_.fill(ObservedIBeacon{});
}

size_t LatterBeacon::observed_count() noexcept {
  (void)this->harvest_scan_reports();
  return this->observed_count_;
}

const ObservedIBeacon *LatterBeacon::observed_beacons() noexcept {
  (void)this->harvest_scan_reports();
  return this->observed_.data();
}

const ObservedIBeacon *LatterBeacon::strongest_observed(uint32_t now_ms, uint32_t max_age_ms) noexcept {
  const uint32_t eff_now = (now_ms != 0U) ? now_ms : millis();
  (void)this->harvest_scan_reports(eff_now);
  const ObservedIBeacon *best = nullptr;
  for (uint8_t i = 0U; i < this->observed_count_; ++i) {
    const auto &e = this->observed_[i];
    if (max_age_ms > 0U && static_cast<uint32_t>(eff_now - e.last_seen_ms) > max_age_ms) {
      continue;
    }
    if (best == nullptr || e.rssi_ema > best->rssi_ema) {
      best = &e;
    }
  }
  return best;
}

bool LatterBeacon::harvest_cmd_complete_() {
  const uint16_t opcode = s_cmd_opcode.load(std::memory_order_relaxed);
  const uint8_t status = s_cmd_status.load(std::memory_order_relaxed);
  s_cmd_complete.store(false, std::memory_order_relaxed);
  if (opcode != this->cmd_opcode_) {
    return false;
  }
  this->cmd_in_flight_ = false;
  this->cmd_opcode_ = 0;
  this->step_wait_ms_ = millis();

  // HCI 0x0C (Command Disallowed) on LE_Set_Adv_Enable / LE_Set_Scan_Enable means already in that state.
  const bool benign_disallowed =
      ((opcode == HCI_OP_LE_SET_ADV_ENABLE || opcode == HCI_OP_LE_SET_SCAN_ENABLE) && status == 0x0C);
  if (status != 0 && !benign_disallowed) {
    this->stop_(nullptr);
    this->fail_("HCI command rejected, status", status);
    return false;
  }
  if (opcode == HCI_OP_RESET) {
    this->reset_done_ = true;
    this->scan_enabled_ = false;
    this->scan_params_dirty_ = this->scan_wanted_;
  }
  if (opcode == HCI_OP_LE_SET_SCAN_PARAMS || opcode == HCI_OP_LE_SET_SCAN_ENABLE) {
    if (opcode == HCI_OP_LE_SET_SCAN_ENABLE && this->scan_wanted_ && this->scan_enabled_) {
      this->fail_streak_ = 0;
    }
    return true;
  }
  if (!this->configured_ && opcode != HCI_OP_LE_SET_ADV_ENABLE) {
    if (this->active_) {
      this->step_++;
      if (this->step_ >= CONFIG_STEP_COUNT) {
        this->configured_ = true;
      }
    }
  } else if (opcode == HCI_OP_LE_SET_ADV_ENABLE && this->active_ && this->adv_enabled_) {
    this->fail_streak_ = 0;
  }
  return true;
}

void LatterBeacon::enable() {
  if (this->active_ || this->is_failed())
    return;
  this->failed_ = false;
  const uint32_t now = millis();

  // Warm resume path (<1 ms): controller / esp_hosted pipe is already up from a prior pause().
  if (this->transport_ready_) {
    const bool was_paused = this->paused_;
    this->paused_ = false;
    this->active_ = true;
    this->step_wait_ms_ = now;
    if (this->cmd_in_flight_ && s_cmd_complete.load(std::memory_order_acquire)) {
      this->harvest_cmd_complete_();
      if (!this->transport_ready_)
        return;
    }
    if (was_paused && !this->cmd_in_flight_ && this->configured_ && !this->adv_enabled_ &&
        !this->relax_params_pending_ && this->transport_can_send_()) {
      // Skip transport_up_(), HCI_Reset, Set_Adv_Params, and Set_Adv_Data: send ONLY LE_Set_Adv_Enable(0x01).
      if (!this->send_adv_enable_(true, now)) {
        this->stop_(nullptr);
        this->fail_("LE_Set_Adv_Enable(1) send", -1);
        return;
      }
    }
    this->enable_loop();
    return;
  }

  this->publish_scan_filter_uuid_();
  this->log_internal_heap_("pre_enable");
  const int err = this->transport_up_();
  if (err != 0) {
    this->fail_("controller start", err);
    return;
  }
  this->transport_ready_ = true;
  this->active_ = true;
  this->paused_ = false;
  this->configured_ = false;
  this->reset_done_ = false;
  this->adv_enabled_ = false;
  this->scan_enabled_ = false;
  this->scan_params_dirty_ = this->scan_wanted_;
  this->log_adv_heap_once_ = true;
  this->wake_burst_active_ = (this->min_interval_ms_ > WAKE_BURST_MIN_MS);
  this->relax_params_pending_ = false;
  this->burst_timer_armed_ = false;
  this->step_ = 0;
  this->cmd_in_flight_ = false;
  this->cmd_opcode_ = 0;
  this->step_wait_ms_ = millis();
  this->enable_loop();
}

void LatterBeacon::pause() {
  if (!this->transport_ready_ || this->paused_)
    return;
  if (this->burst_timer_armed_) {
    this->cancel_timeout(WAKE_BURST_TIMEOUT_ID);
    this->burst_timer_armed_ = false;
  }
  if (this->wake_burst_active_) {
    this->wake_burst_active_ = false;
    this->relax_params_pending_ = true;
  }
  this->paused_ = true;
  this->active_ = false;
  const uint32_t now = millis();
  this->step_wait_ms_ = now;

  if (this->cmd_in_flight_ && s_cmd_complete.load(std::memory_order_acquire)) {
    this->harvest_cmd_complete_();
    if (!this->transport_ready_)
      return;
  }

  // Fast path (<1 ms, zero heap churn, zero P4 2000ms RPC block): send raw HCI LE_Set_Adv_Enable(0x00)
  // immediately while keeping the BT controller / esp_hosted HCI pipe initialized; loop() stays armed for
  // the single <1 ms tick to harvest the 0x200A Command Complete ack and then calls disable_loop().
  if (!this->cmd_in_flight_) {
    if (!this->adv_enabled_) {
      if (this->scan_enabled_ == this->scan_wanted_ && !this->scan_params_dirty_) {
        this->disable_loop();
      }
      ESP_LOGD(TAG, "Advertising paused (controller kept warm)");
      return;
    }
    if (this->transport_can_send_()) {
      if (!this->send_adv_enable_(false, now)) {
        this->stop_(nullptr);
        this->fail_("LE_Set_Adv_Enable(0) send", -1);
        return;
      }
    }
  }
  this->enable_loop();
}

void LatterBeacon::disable() {
  if (!this->transport_ready_ && !this->active_ && !this->paused_)
    return;
  if (this->transport_ready_) {
    const uint32_t wait_in_flight_ms = millis();
    while (this->cmd_in_flight_ && !s_cmd_complete.load(std::memory_order_acquire) &&
           static_cast<uint32_t>(millis() - wait_in_flight_ms) < 20U) {
      delay(1);
    }
    if (this->cmd_in_flight_ && s_cmd_complete.load(std::memory_order_acquire)) {
      (void)this->harvest_cmd_complete_();
    }
    if (this->transport_ready_ && this->scan_enabled_ && this->transport_can_send_()) {
      s_cmd_complete.store(false, std::memory_order_relaxed);
      const uint8_t scan_off[] = {0x01, 0x0C, 0x20, 0x02, 0x00, 0x00};
      if (this->transport_send_(scan_off, sizeof(scan_off))) {
        const uint32_t wait_scan_ms = millis();
        while (!s_cmd_complete.load(std::memory_order_acquire) &&
               static_cast<uint32_t>(millis() - wait_scan_ms) < 20U) {
          delay(1);
        }
      }
    }
    if (this->transport_ready_ && this->adv_enabled_ && this->transport_can_send_()) {
      s_cmd_complete.store(false, std::memory_order_relaxed);
      const uint8_t pkt[] = {0x01, 0x0A, 0x20, 0x01, 0x00};
      if (this->transport_send_(pkt, sizeof(pkt))) {
        const uint32_t wait_stop_ms = millis();
        while (!s_cmd_complete.load(std::memory_order_acquire) &&
               static_cast<uint32_t>(millis() - wait_stop_ms) < 20U) {
          delay(1);
        }
      }
    }
  }
  this->stop_("Advertising stopped, controller released");
}

void LatterBeacon::relax_wake_burst() {
  this->burst_timer_armed_ = false;
  if (!this->wake_burst_active_)
    return;
  this->wake_burst_active_ = false;
  if (!this->transport_ready_ || !this->configured_)
    return;
  this->relax_params_pending_ = true;
  if (this->active_ && !this->paused_) {
    this->step_wait_ms_ = millis();
    this->enable_loop();
  }
}

void LatterBeacon::stop_(const char *log_what) {
  this->cancel_timeout(WAKE_BURST_TIMEOUT_ID);
  if (this->transport_ready_) {
    this->transport_down_();
    this->log_internal_heap_("disabled");
  }
  this->transport_ready_ = false;
  this->active_ = false;
  this->paused_ = false;
  this->configured_ = false;
  this->reset_done_ = false;
  this->adv_enabled_ = false;
  this->scan_enabled_ = false;
  this->scan_params_dirty_ = this->scan_wanted_;
  this->log_adv_heap_once_ = false;
  this->wake_burst_active_ = false;
  this->relax_params_pending_ = false;
  this->burst_timer_armed_ = false;
  this->step_ = 0;
  this->cmd_in_flight_ = false;
  this->cmd_opcode_ = 0;
  this->step_wait_ms_ = 0;
  s_cmd_complete.store(false, std::memory_order_relaxed);
  this->disable_loop();
  if (log_what != nullptr) {
    ESP_LOGD(TAG, "%s", log_what);
  }
}

void LatterBeacon::loop() {
  if (!this->transport_ready_) {
    this->disable_loop();
    return;
  }
  const uint32_t now = millis();
  (void)this->harvest_scan_reports(now);
  if (this->cmd_in_flight_) {
    if (!s_cmd_complete.load(std::memory_order_acquire)) {
      if (static_cast<uint32_t>(now - this->cmd_sent_ms_) > STEP_TIMEOUT_MS) {
        const uint8_t failed_step = this->step_;
        this->stop_(nullptr);
        this->fail_("HCI command timeout, step", failed_step);
      }
      return;
    }
    if (!this->harvest_cmd_complete_())
      return;
  }

  // Ensure initial HCI_Reset runs even when passive scan brought up transport while advertising is paused.
  if (!this->reset_done_ && !this->active_ && this->scan_wanted_) {
    if (!this->transport_can_send_()) {
      if (static_cast<uint32_t>(now - this->step_wait_ms_) > STEP_TIMEOUT_MS) {
        this->stop_(nullptr);
        this->fail_("HCI reset TX stall (scan)", 0);
      }
      return;
    }
    s_cmd_complete.store(false, std::memory_order_relaxed);
    if (this->send_step_(0)) {
      this->step_ = 1;
      this->cmd_in_flight_ = true;
      this->cmd_opcode_ = HCI_OP_RESET;
      this->cmd_sent_ms_ = now;
      this->step_wait_ms_ = now;
    } else {
      this->stop_(nullptr);
      this->fail_("HCI reset send (scan)", 0);
    }
    return;
  }

  auto drive_passive_scan_step = [&]() -> bool {
    if (!this->scan_wanted_) {
      if (this->scan_enabled_) {
        if (this->transport_can_send_()) {
          if (!this->send_scan_enable_(false, now)) {
            this->stop_(nullptr);
            this->fail_("LE_Set_Scan_Enable(0) send", -1);
          }
        } else if (static_cast<uint32_t>(now - this->step_wait_ms_) > STEP_TIMEOUT_MS) {
          this->stop_(nullptr);
          this->fail_("HCI scan disable TX stall", 0);
        }
        return true;
      }
      return false;
    }
    if (this->scan_params_dirty_) {
      if (this->scan_enabled_) {
        if (this->transport_can_send_()) {
          if (!this->send_scan_enable_(false, now)) {
            this->stop_(nullptr);
            this->fail_("LE_Set_Scan_Enable(0) reconfig send", -1);
          }
        } else if (static_cast<uint32_t>(now - this->step_wait_ms_) > STEP_TIMEOUT_MS) {
          this->stop_(nullptr);
          this->fail_("HCI scan reconfig pause TX stall", 0);
        }
        return true;
      }
      if (this->transport_can_send_()) {
        if (!this->send_scan_params_(now)) {
          this->stop_(nullptr);
          this->fail_("LE_Set_Scan_Parameters send", -1);
        }
      } else if (static_cast<uint32_t>(now - this->step_wait_ms_) > STEP_TIMEOUT_MS) {
        this->stop_(nullptr);
        this->fail_("HCI scan params TX stall", 0);
      }
      return true;
    }
    if (!this->scan_enabled_) {
      if (this->transport_can_send_()) {
        if (!this->send_scan_enable_(true, now)) {
          this->stop_(nullptr);
          this->fail_("LE_Set_Scan_Enable(1) send", -1);
        }
      } else if (static_cast<uint32_t>(now - this->step_wait_ms_) > STEP_TIMEOUT_MS) {
        this->stop_(nullptr);
        this->fail_("HCI scan enable TX stall", 0);
      }
      return true;
    }
    return false;
  };

  if (this->paused_) {
    if (this->adv_enabled_) {
      if (this->transport_can_send_()) {
        if (!this->send_adv_enable_(false, now)) {
          this->stop_(nullptr);
          this->fail_("LE_Set_Adv_Enable(0) send", -1);
        }
      } else if (static_cast<uint32_t>(now - this->step_wait_ms_) > STEP_TIMEOUT_MS) {
        this->stop_(nullptr);
        this->fail_("HCI pause TX stall", 0);
      }
      return;
    }
    if (drive_passive_scan_step()) {
      return;
    }
    this->disable_loop();
    ESP_LOGD(TAG, "Advertising paused (controller kept warm)");
    return;
  }

  if (!this->active_) {
    if (drive_passive_scan_step()) {
      return;
    }
    this->disable_loop();
    return;
  }

  if (!this->configured_) {
    if (this->adv_enabled_) {
      if (this->transport_can_send_()) {
        if (!this->send_adv_enable_(false, now)) {
          this->stop_(nullptr);
          this->fail_("LE_Set_Adv_Enable(0) reconfig send", -1);
        }
      } else if (static_cast<uint32_t>(now - this->step_wait_ms_) > STEP_TIMEOUT_MS) {
        this->stop_(nullptr);
        this->fail_("HCI reconfig pause TX stall", 0);
      }
      return;
    }
    if (!this->transport_can_send_()) {
      if (static_cast<uint32_t>(now - this->step_wait_ms_) > STEP_TIMEOUT_MS) {
        const uint8_t stalled_step = this->step_;
        this->stop_(nullptr);
        this->fail_("HCI config TX stall, step", stalled_step);
      }
      return;
    }
    s_cmd_complete.store(false, std::memory_order_relaxed);
    if (this->send_step_(this->step_)) {
      this->cmd_in_flight_ = true;
      this->cmd_opcode_ = step_opcode(this->step_);
      this->cmd_sent_ms_ = now;
      this->step_wait_ms_ = now;
    } else {
      const uint8_t failed_step = this->step_;
      this->stop_(nullptr);
      this->fail_("HCI config send, step", failed_step);
    }
    return;
  }

  if (this->relax_params_pending_) {
    if (this->adv_enabled_) {
      if (this->transport_can_send_()) {
        if (!this->send_adv_enable_(false, now)) {
          this->stop_(nullptr);
          this->fail_("LE_Set_Adv_Enable(0) relax send", -1);
        }
      } else if (static_cast<uint32_t>(now - this->step_wait_ms_) > STEP_TIMEOUT_MS) {
        this->stop_(nullptr);
        this->fail_("HCI relax pause TX stall", 0);
      }
      return;
    }
    if (!this->transport_can_send_()) {
      if (static_cast<uint32_t>(now - this->step_wait_ms_) > STEP_TIMEOUT_MS) {
        this->stop_(nullptr);
        this->fail_("HCI relax params TX stall", 0);
      }
      return;
    }
    s_cmd_complete.store(false, std::memory_order_relaxed);
    if (this->send_step_(1)) {
      this->relax_params_pending_ = false;
      this->cmd_in_flight_ = true;
      this->cmd_opcode_ = HCI_OP_LE_SET_ADV_PARAMS;
      this->cmd_sent_ms_ = now;
      this->step_wait_ms_ = now;
    } else {
      this->stop_(nullptr);
      this->fail_("HCI relax params send", 1);
    }
    return;
  }

  if (!this->adv_enabled_) {
    if (this->transport_can_send_()) {
      if (!this->send_adv_enable_(true, now)) {
        this->stop_(nullptr);
        this->fail_("LE_Set_Adv_Enable(1) send", -1);
      }
    } else if (static_cast<uint32_t>(now - this->step_wait_ms_) > STEP_TIMEOUT_MS) {
      this->stop_(nullptr);
      this->fail_("HCI adv enable TX stall", 0);
    }
    return;
  }

  if (drive_passive_scan_step()) {
    return;
  }

  this->fail_streak_ = 0;
  if (this->wake_burst_active_ && !this->burst_timer_armed_) {
    this->burst_timer_armed_ = true;
    this->set_timeout(WAKE_BURST_TIMEOUT_ID, WAKE_BURST_DURATION_MS, [this]() { this->relax_wake_burst(); });
  }
  this->disable_loop();
  ESP_LOGD(TAG, "Advertising (major %u, minor %u)", this->major_, this->minor_);
  if (this->log_adv_heap_once_) {
    this->log_adv_heap_once_ = false;
    this->log_internal_heap_("advertising");
  }
}

bool LatterBeacon::send_step_(uint8_t step) {
  switch (step) {
    case 0: {  // HCI_Reset
      const uint8_t pkt[] = {0x01, 0x03, 0x0C, 0x00};
      return this->transport_send_(pkt, sizeof(pkt));
    }
    case 1: {  // LE Set Advertising Parameters: non-connectable undirected, public address, all channels
      const uint32_t min_ms = this->wake_burst_active_
                                  ? std::min<uint32_t>(this->min_interval_ms_, WAKE_BURST_MIN_MS)
                                  : this->min_interval_ms_;
      const uint32_t max_ms = this->wake_burst_active_
                                  ? std::min<uint32_t>(this->max_interval_ms_, WAKE_BURST_MAX_MS)
                                  : this->max_interval_ms_;
      const uint16_t min_u = adv_units(min_ms);
      const uint16_t max_u = adv_units(max_ms);
      const uint8_t pkt[] = {0x01, 0x06, 0x20, 15,
                             static_cast<uint8_t>(min_u & 0xFF), static_cast<uint8_t>(min_u >> 8),
                             static_cast<uint8_t>(max_u & 0xFF), static_cast<uint8_t>(max_u >> 8),
                             0x03,  // ADV_NONCONN_IND
                             0x00,  // own address: public
                             0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // peer address type + address (unused)
                             0x07,  // channels 37, 38, 39
                             0x00};  // no filter
      return this->transport_send_(pkt, sizeof(pkt));
    }
    case 2: {  // LE Set Advertising Data: Flags + Apple iBeacon manufacturer data (30 of 31 bytes)
      uint8_t pkt[4 + 32] = {0x01, 0x08, 0x20, 32, 30,
                             0x02, 0x01, 0x06,                     // Flags: LE General Discoverable, BR/EDR unsupported
                             0x1A, 0xFF, 0x4C, 0x00, 0x02, 0x15};  // Manufacturer data: Apple, iBeacon, 21 bytes
      size_t pos = 14;
      std::memcpy(pkt + pos, this->uuid_.data(), this->uuid_.size());
      pos += this->uuid_.size();
      pkt[pos++] = static_cast<uint8_t>(this->major_ >> 8);
      pkt[pos++] = static_cast<uint8_t>(this->major_ & 0xFF);
      pkt[pos++] = static_cast<uint8_t>(this->minor_ >> 8);
      pkt[pos++] = static_cast<uint8_t>(this->minor_ & 0xFF);
      pkt[pos++] = static_cast<uint8_t>(this->measured_power_);
      return this->transport_send_(pkt, sizeof(pkt));
    }
    default:
      return false;
  }
}

void LatterBeacon::fail_(const char *what, int err) {
  const uint8_t shift = std::min<uint8_t>(this->fail_streak_, 3U);
  const uint32_t backoff_ms = std::min<uint32_t>(RETRY_AFTER_FAILURE_MS << shift, RETRY_MAX_BACKOFF_MS);
  if (this->fail_streak_ < 10U) {
    ++this->fail_streak_;
  }
  ESP_LOGE(TAG, "Beacon start failed: %s (%d); retrying in %u s", what, err,
           static_cast<unsigned>(backoff_ms / 1000U));
  this->failed_ = true;
  this->retry_after_ms_ = millis() + backoff_ms;
  this->disable_loop();
}

void LatterBeacon::dump_config() {
#ifdef USE_LATTER_BEACON_HOSTED
  constexpr const char *transport = "esp_hosted";
#else
  constexpr const char *transport = "VHCI";
#endif
  ESP_LOGCONFIG(TAG,
                "Latter Beacon (iBeacon, raw HCI over %s):\n"
                "  Major: %u, Minor: %u, Measured power: %d dBm\n"
                "  Interval: %u-%u ms",
                transport,
                this->major_, this->minor_, this->measured_power_,
                static_cast<unsigned>(this->min_interval_ms_), static_cast<unsigned>(this->max_interval_ms_));
}

}  // namespace esphome::latter_beacon
