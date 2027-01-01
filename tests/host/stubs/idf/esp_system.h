#pragma once
#include <cstddef>
#include <cstdio>
#include <cstring>
typedef enum {
  ESP_RST_UNKNOWN = 0, ESP_RST_POWERON = 1, ESP_RST_EXT = 2, ESP_RST_SW = 3,
  ESP_RST_PANIC = 4, ESP_RST_INT_WDT = 5, ESP_RST_TASK_WDT = 6, ESP_RST_WDT = 7,
  ESP_RST_DEEPSLEEP = 8, ESP_RST_BROWNOUT = 9, ESP_RST_USB = 11,
} esp_reset_reason_t;
inline esp_reset_reason_t esp_reset_reason() { return ESP_RST_POWERON; }
inline void esp_system_abort(const char *) {}
inline size_t esp_get_free_heap_size() { return 0; }
#ifdef _WIN32
inline FILE *fmemopen(void *, size_t, const char *) { return nullptr; }
#ifndef strtok_r
#define strtok_r strtok_s
#endif
#endif
