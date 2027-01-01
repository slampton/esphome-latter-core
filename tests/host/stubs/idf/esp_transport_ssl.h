#pragma once
#include "esp_transport.h"
#include "esp_err.h"
inline esp_transport_handle_t esp_transport_ssl_init(void) {
  return reinterpret_cast<esp_transport_handle_t>(1);
}
inline void esp_transport_ssl_crt_bundle_attach(esp_transport_handle_t, esp_err_t (*)(void *)) {}
