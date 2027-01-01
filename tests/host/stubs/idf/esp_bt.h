#pragma once
#include <cstdint>
#include "esp_err.h"
typedef enum {
  ESP_PWR_LVL_N12 = 0,
  ESP_PWR_LVL_N9 = 1,
  ESP_PWR_LVL_N6 = 2,
  ESP_PWR_LVL_N3 = 3,
  ESP_PWR_LVL_N0 = 4,
  ESP_PWR_LVL_P3 = 5,
  ESP_PWR_LVL_P6 = 6,
  ESP_PWR_LVL_P9 = 7,
} esp_power_level_t;
typedef enum { ESP_BLE_PWR_TYPE_ADV = 4 } esp_ble_power_type_t;
typedef enum { ESP_BT_MODE_IDLE = 0, ESP_BT_MODE_BLE = 1 } esp_bt_mode_t;
typedef enum {
  ESP_BT_CONTROLLER_STATUS_IDLE = 0,
  ESP_BT_CONTROLLER_STATUS_INITED = 1,
  ESP_BT_CONTROLLER_STATUS_ENABLED = 2,
} esp_bt_controller_status_t;
typedef struct { int magic; } esp_bt_controller_config_t;
#define BT_CONTROLLER_INIT_CONFIG_DEFAULT() {0}
typedef struct {
  void (*notify_host_send_available)(void);
  int (*notify_host_recv)(uint8_t *data, uint16_t len);
} esp_vhci_host_callback_t;
namespace latter_bt_stub {
inline esp_bt_controller_status_t &status() {
  static esp_bt_controller_status_t s = ESP_BT_CONTROLLER_STATUS_IDLE;
  return s;
}
inline const esp_vhci_host_callback_t *&cb() {
  static const esp_vhci_host_callback_t *c = nullptr;
  return c;
}
inline uint32_t &init_calls() { static uint32_t n = 0; return n; }
inline uint32_t &adv_params_calls() { static uint32_t n = 0; return n; }
inline bool &adv_enabled() { static bool v = false; return v; }
inline uint32_t &illegal_params_while_adv() { static uint32_t n = 0; return n; }
inline uint16_t &last_adv_min_u() { static uint16_t v = 0; return v; }
inline uint16_t &last_adv_max_u() { static uint16_t v = 0; return v; }
}  // namespace latter_bt_stub
inline esp_err_t esp_bt_controller_init(esp_bt_controller_config_t *) {
  latter_bt_stub::init_calls()++;
  latter_bt_stub::status() = ESP_BT_CONTROLLER_STATUS_INITED;
  return ESP_OK;
}
inline esp_err_t esp_bt_controller_enable(esp_bt_mode_t) {
  latter_bt_stub::status() = ESP_BT_CONTROLLER_STATUS_ENABLED;
  return ESP_OK;
}
inline esp_err_t esp_bt_controller_disable() {
  latter_bt_stub::status() = ESP_BT_CONTROLLER_STATUS_INITED;
  return ESP_OK;
}
inline esp_err_t esp_bt_controller_deinit() {
  latter_bt_stub::status() = ESP_BT_CONTROLLER_STATUS_IDLE;
  latter_bt_stub::cb() = nullptr;
  return ESP_OK;
}
inline esp_bt_controller_status_t esp_bt_controller_get_status() { return latter_bt_stub::status(); }
inline esp_err_t esp_vhci_host_register_callback(const esp_vhci_host_callback_t *callback) {
  latter_bt_stub::cb() = callback;
  return ESP_OK;
}
inline bool esp_vhci_host_check_send_available() { return true; }
inline void esp_vhci_host_send_packet(uint8_t *data, uint16_t len) {
  if (len >= 5 && data[0] == 0x01 && data[1] == 0x0A && data[2] == 0x20) {
    latter_bt_stub::adv_enabled() = (data[4] != 0x00);
  }
  if (len >= 8 && data[0] == 0x01 && data[1] == 0x06 && data[2] == 0x20) {
    if (latter_bt_stub::adv_enabled()) latter_bt_stub::illegal_params_while_adv()++;
    latter_bt_stub::adv_params_calls()++;
    latter_bt_stub::last_adv_min_u() = static_cast<uint16_t>(data[4]) | (static_cast<uint16_t>(data[5]) << 8);
    latter_bt_stub::last_adv_max_u() = static_cast<uint16_t>(data[6]) | (static_cast<uint16_t>(data[7]) << 8);
  }
  if (len >= 3 && data[0] == 0x01 && latter_bt_stub::cb() && latter_bt_stub::cb()->notify_host_recv) {
    uint8_t evt[7] = {0x04, 0x0E, 0x04, 0x01, data[1], data[2], 0x00};
    latter_bt_stub::cb()->notify_host_recv(evt, sizeof(evt));
  }
}
inline esp_err_t esp_ble_tx_power_set(esp_ble_power_type_t, esp_power_level_t) { return ESP_OK; }
