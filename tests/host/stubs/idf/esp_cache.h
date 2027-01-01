#pragma once
#include <cstddef>
#include "esp_err.h"
#define ESP_CACHE_MSYNC_FLAG_DIR_C2M (1 << 0)
#define ESP_CACHE_MSYNC_FLAG_DIR_M2C (1 << 1)
inline esp_err_t esp_cache_msync(void *, size_t, int) { return ESP_OK; }
