#pragma once
#include <cstdint>
#include "esp_err.h"
#include "driver/gpio.h"
typedef int esp_sleep_wakeup_cause_t;
#define ESP_SLEEP_WAKEUP_UNDEFINED 0
inline esp_sleep_wakeup_cause_t esp_sleep_get_wakeup_cause() { return 0; }
inline esp_err_t esp_sleep_enable_ext0_wakeup(gpio_num_t, int) { return ESP_OK; }
typedef enum { ESP_EXT1_WAKEUP_ANY_LOW = 0, ESP_EXT1_WAKEUP_ANY_HIGH = 1 } esp_sleep_ext1_wakeup_mode_t;
inline esp_err_t esp_sleep_enable_ext1_wakeup_io(uint64_t, esp_sleep_ext1_wakeup_mode_t) { return ESP_OK; }
inline esp_err_t esp_sleep_enable_timer_wakeup(uint64_t) { return ESP_OK; }
inline esp_err_t esp_sleep_enable_gpio_wakeup() { return ESP_OK; }
inline void esp_deep_sleep_start() {}
