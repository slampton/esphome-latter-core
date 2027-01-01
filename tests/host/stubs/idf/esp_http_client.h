#pragma once
#include <cstddef>
#include <cstdint>
#include "esp_err.h"
#define ESP_ERR_HTTP_EAGAIN 0x7007
typedef struct esp_http_client *esp_http_client_handle_t;
typedef enum { HTTP_METHOD_GET = 0 } esp_http_client_method_t;
typedef enum { HTTP_EVENT_ERROR = 0, HTTP_EVENT_ON_HEADER = 3 } esp_http_client_event_id_t;
typedef struct {
  esp_http_client_event_id_t event_id;
  esp_http_client_handle_t client;
  void *data;
  int data_len;
  void *user_data;
  char *header_key;
  char *header_value;
} esp_http_client_event_t;
typedef esp_err_t (*http_event_handle_cb)(esp_http_client_event_t *);
typedef struct {
  const char *url;
  esp_http_client_method_t method;
  int timeout_ms;
  bool keep_alive_enable;
  int buffer_size;
  int buffer_size_tx;
  http_event_handle_cb event_handler;
  void *user_data;
  esp_err_t (*crt_bundle_attach)(void *);
  bool disable_auto_redirect;
} esp_http_client_config_t;
inline esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *) {
  return reinterpret_cast<esp_http_client_handle_t>(1);
}
inline esp_err_t esp_http_client_open(esp_http_client_handle_t, int) { return ESP_OK; }
inline int64_t esp_http_client_fetch_headers(esp_http_client_handle_t) { return 0; }
inline int esp_http_client_get_status_code(esp_http_client_handle_t) { return 200; }
inline esp_err_t esp_http_client_set_timeout_ms(esp_http_client_handle_t, int) { return ESP_OK; }
inline int esp_http_client_read(esp_http_client_handle_t, char *, int) { return 0; }
inline bool esp_http_client_is_complete_data_received(esp_http_client_handle_t) { return true; }
inline esp_err_t esp_http_client_close(esp_http_client_handle_t) { return ESP_OK; }
inline esp_err_t esp_http_client_cleanup(esp_http_client_handle_t) { return ESP_OK; }
