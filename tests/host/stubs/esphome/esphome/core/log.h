#pragma once
namespace esphome {
struct LogString {};
template <typename... Args>
inline void host_log_sink_(const char *, const char *, const Args &...) {}
}  // namespace esphome
#define LOG_STR_ARG(s) ""
#define ESP_LOGD(tag, ...) ::esphome::host_log_sink_(tag, __VA_ARGS__)
#define ESP_LOGI(tag, ...) ::esphome::host_log_sink_(tag, __VA_ARGS__)
#define ESP_LOGW(tag, ...) ::esphome::host_log_sink_(tag, __VA_ARGS__)
#define ESP_LOGE(tag, ...) ::esphome::host_log_sink_(tag, __VA_ARGS__)
#define ESP_LOGV(tag, ...) ::esphome::host_log_sink_(tag, __VA_ARGS__)
#define ESP_LOGCONFIG(tag, ...) ::esphome::host_log_sink_(tag, __VA_ARGS__)
