#pragma once
#include <cstdint>
#include "esp_err.h"
typedef struct esp_transport_item_t *esp_transport_handle_t;
inline int esp_transport_connect(esp_transport_handle_t, const char *, int, int) { return 0; }
inline int esp_transport_read(esp_transport_handle_t, char *, int, int) { return 0; }
inline int esp_transport_write(esp_transport_handle_t, const char *, int, int) { return 0; }
inline int esp_transport_poll_read(esp_transport_handle_t, int) { return 0; }
inline int esp_transport_poll_write(esp_transport_handle_t, int) { return 1; }
inline int esp_transport_close(esp_transport_handle_t) { return 0; }
inline esp_err_t esp_transport_destroy(esp_transport_handle_t) { return ESP_OK; }
