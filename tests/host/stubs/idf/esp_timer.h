#pragma once
#include <cstdint>
#include <cstdio>
#include "esp_err.h"
typedef struct esp_timer *esp_timer_handle_t;
typedef struct {
  void (*callback)(void *);
  void *arg;
  int dispatch_method;
  const char *name;
  bool skip_unhandled_events;
} esp_timer_create_args_t;
inline int64_t esp_timer_get_time() { return 0; }
inline esp_err_t esp_timer_create(const esp_timer_create_args_t *, esp_timer_handle_t *out) {
  if (out) *out = reinterpret_cast<esp_timer_handle_t>(1);
  return ESP_OK;
}
inline esp_err_t esp_timer_start_once(esp_timer_handle_t, uint64_t) { return ESP_OK; }
inline esp_err_t esp_timer_stop(esp_timer_handle_t) { return ESP_OK; }
inline int64_t esp_timer_get_next_alarm_for_wake_up() { return 1000000; }
inline esp_err_t esp_timer_dump(FILE *) { return ESP_OK; }
