#pragma once
#include <cstdint>
#include "esp_err.h"
typedef int (*esp_hosted_bt_hci_tx_fn_t)(const uint8_t *frame, uint16_t len);
typedef void (*esp_hosted_bt_hci_rx_fn_t)(const uint8_t *frame, uint16_t len, void *ctx);
typedef enum { ESP_HOSTED_BT_HOST_STACK_CUSTOM = 1 } esp_hosted_bt_host_stack_type_t;
typedef struct {
  esp_hosted_bt_host_stack_type_t stack;
  const uint8_t *bt_mac;
  bool bring_up_controller;
  uint32_t controller_ready_timeout_ms;
  struct {
    esp_hosted_bt_hci_rx_fn_t rx;
    esp_hosted_bt_hci_tx_fn_t tx;
    void *ctx;
  } custom;
} esp_hosted_bt_host_stack_cfg_t;
inline int esp_hosted_stub_tx(const uint8_t *, uint16_t) { return 0; }
inline esp_err_t esp_hosted_bt_host_stack_setup(esp_hosted_bt_host_stack_cfg_t *cfg) {
  if (cfg) cfg->custom.tx = esp_hosted_stub_tx;
  return ESP_OK;
}
inline void esp_hosted_bt_host_stack_teardown() {}
