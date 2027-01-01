#pragma once
#include <cstdint>
#include "esp_err.h"
typedef const char *esp_event_base_t;
typedef void (*esp_event_handler_t)(void *, esp_event_base_t, int32_t, void *);
typedef void *esp_event_handler_instance_t;
#define ESP_EVENT_ANY_ID (-1)
inline esp_err_t esp_event_handler_instance_register(
    esp_event_base_t, int32_t, esp_event_handler_t, void *, esp_event_handler_instance_t *) {
  return ESP_OK;
}
