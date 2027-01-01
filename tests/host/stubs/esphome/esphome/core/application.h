#pragma once
#include <cstdint>
#include "esphome/core/component.h"
#include "esphome/core/log.h"
namespace esphome {
class Application {
 public:
  uint32_t get_loop_component_start_time() const { return 0; }
  uint32_t get_loop_interval() const { return 16; }
  void set_loop_interval(uint32_t) {}
  void wake_loop_threadsafe() {}
  const LogString *get_current_source() const { return nullptr; }
  Component *get_current_component() const { return nullptr; }
  void feed_wdt() {}
  void safe_reboot() {}
};
extern Application App;
}  // namespace esphome
