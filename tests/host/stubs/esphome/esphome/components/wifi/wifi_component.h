#pragma once
#include <cstdint>
namespace esphome::wifi {
enum WiFiPowerSaveMode { WIFI_POWER_SAVE_NONE = 0, WIFI_POWER_SAVE_LIGHT = 1, WIFI_POWER_SAVE_HIGH = 2 };
class WiFiPowerSaveListener {
 public:
  virtual ~WiFiPowerSaveListener() = default;
  virtual void on_wifi_power_save(WiFiPowerSaveMode mode) = 0;
};
class WiFiComponent {
 public:
  bool is_connected() { return true; }
  int32_t wifi_rssi() const { return -55; }
  void set_power_save_mode(WiFiPowerSaveMode) {}
  bool request_high_performance() { return true; }
  void release_high_performance() {}
  void request_roaming_suppression() {}
  void release_roaming_suppression() {}
  void add_power_save_listener(WiFiPowerSaveListener *) {}
  void enable() {}
  void disable() {}
  bool is_disabled() const { return false; }
  bool is_ap_active() const { return false; }
};
extern WiFiComponent *global_wifi_component;
}  // namespace esphome::wifi
