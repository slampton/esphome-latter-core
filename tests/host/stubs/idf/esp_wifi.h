#pragma once
#include <cstdint>
#include "esp_err.h"
#include "esp_event.h"
typedef int wifi_ps_type_t;
#define WIFI_PS_NONE 0
#define WIFI_PS_MIN_MODEM 1
#define WIFI_PS_MAX_MODEM 2
inline esp_err_t esp_wifi_set_ps(wifi_ps_type_t) { return ESP_OK; }
inline esp_err_t esp_wifi_get_ps(wifi_ps_type_t *ps) {
  if (ps) *ps = WIFI_PS_MIN_MODEM;
  return ESP_OK;
}
typedef struct { uint8_t bssid[6]; uint8_t primary; int second; int8_t rssi; uint32_t phy_11b : 1; uint32_t phy_11g : 1; uint32_t phy_11n : 1; } wifi_ap_record_t;
inline esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *) { return ESP_OK; }
inline esp_err_t esp_wifi_disconnect() { return ESP_OK; }
typedef struct { uint8_t reason; } wifi_event_sta_disconnected_t;
inline constexpr esp_event_base_t WIFI_EVENT = "WIFI_EVENT";
#define WIFI_EVENT_STA_DISCONNECTED 5
#define WIFI_EVENT_STA_BEACON_TIMEOUT 21
typedef enum { WIFI_MODE_NULL = 0, WIFI_MODE_STA = 1, WIFI_MODE_AP = 2, WIFI_MODE_APSTA = 3 } wifi_mode_t;
typedef enum { WIFI_IF_STA = 0, WIFI_IF_AP = 1 } wifi_interface_t;
typedef enum { WIFI_AUTH_OPEN = 0, WIFI_AUTH_WPA2_PSK = 3 } wifi_auth_mode_t;
typedef struct {
  uint8_t ssid[32];
  uint8_t password[64];
  uint8_t ssid_len;
  wifi_auth_mode_t authmode;
} wifi_ap_config_t;
typedef union {
  wifi_ap_config_t ap;
} wifi_config_t;
inline esp_err_t esp_wifi_get_mode(wifi_mode_t *mode) {
  if (mode) *mode = WIFI_MODE_STA;
  return ESP_OK;
}
inline esp_err_t esp_wifi_get_config(wifi_interface_t, wifi_config_t *conf) {
  if (conf) *conf = wifi_config_t{};
  return ESP_OK;
}
