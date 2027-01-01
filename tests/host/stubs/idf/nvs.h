#pragma once
#include <cstddef>
#include <cstdint>
#include "esp_err.h"
typedef uint32_t nvs_handle_t;
#define ESP_ERR_NVS_NOT_FOUND 0x1102
typedef enum { NVS_READONLY = 0, NVS_READWRITE = 1 } nvs_open_mode_t;
inline esp_err_t nvs_open(const char *, nvs_open_mode_t, nvs_handle_t *out) {
  if (out) *out = 1;
  return ESP_OK;
}
inline esp_err_t nvs_get_blob(nvs_handle_t, const char *, void *, size_t *) { return ESP_FAIL; }
inline esp_err_t nvs_set_blob(nvs_handle_t, const char *, const void *, size_t) { return ESP_OK; }
inline esp_err_t nvs_commit(nvs_handle_t) { return ESP_OK; }
inline void nvs_close(nvs_handle_t) {}
