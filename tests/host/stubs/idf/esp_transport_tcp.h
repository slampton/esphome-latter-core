#pragma once
#include "esp_transport.h"
inline esp_transport_handle_t esp_transport_tcp_init(void) {
  return reinterpret_cast<esp_transport_handle_t>(1);
}
