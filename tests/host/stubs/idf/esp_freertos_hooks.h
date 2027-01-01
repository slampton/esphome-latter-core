#pragma once
#include "esp_err.h"
typedef void (*esp_freertos_tick_cb_t)(void);
inline esp_err_t esp_register_freertos_tick_hook_for_cpu(esp_freertos_tick_cb_t, unsigned) {
  return ESP_OK;
}
