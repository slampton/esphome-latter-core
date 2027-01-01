#pragma once
#include "driver/gpio.h"
inline bool rtc_gpio_is_valid_gpio(gpio_num_t) { return true; }
inline esp_err_t rtc_gpio_deinit(gpio_num_t) { return ESP_OK; }
