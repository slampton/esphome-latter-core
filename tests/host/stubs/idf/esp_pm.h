#pragma once
#include <cstdio>
#include "esp_err.h"
typedef enum { ESP_PM_CPU_FREQ_MAX = 0 } esp_pm_lock_type_t;
typedef void *esp_pm_lock_handle_t;
typedef struct {
  esp_err_t (*enter_cb)(int64_t, void *);
  esp_err_t (*exit_cb)(int64_t, void *);
} esp_pm_sleep_cbs_register_config_t;
inline esp_err_t esp_pm_lock_create(esp_pm_lock_type_t, int, const char *, esp_pm_lock_handle_t *out) {
  if (out) *out = reinterpret_cast<void *>(1);
  return ESP_OK;
}
inline esp_err_t esp_pm_lock_acquire(esp_pm_lock_handle_t) { return ESP_OK; }
inline esp_err_t esp_pm_lock_release(esp_pm_lock_handle_t) { return ESP_OK; }
inline esp_err_t esp_pm_dump_locks(FILE *) { return ESP_OK; }
inline esp_err_t esp_pm_light_sleep_register_cbs(esp_pm_sleep_cbs_register_config_t *) { return ESP_OK; }
