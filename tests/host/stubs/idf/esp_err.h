#pragma once
typedef int esp_err_t;
#ifndef ESP_OK
#define ESP_OK 0
#endif
#ifndef ESP_FAIL
#define ESP_FAIL (-1)
#endif
inline const char *esp_err_to_name(esp_err_t) { return "ESP_OK"; }
