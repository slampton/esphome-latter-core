#pragma once
typedef struct esp_partition_t esp_partition_t;
inline const esp_partition_t *esp_ota_get_last_invalid_partition() { return nullptr; }
