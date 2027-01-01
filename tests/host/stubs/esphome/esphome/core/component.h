#pragma once
#include <cstdint>
#include <functional>
#include "esphome/core/log.h"
namespace esphome {
namespace setup_priority {
inline constexpr float DATA = 600.0f;
inline constexpr float AFTER_WIFI = 250.0f;
inline constexpr float LATE = -100.0f;
}  // namespace setup_priority
class Component {
 public:
  virtual ~Component() = default;
  virtual void setup() {}
  virtual void loop() {}
  virtual void dump_config() {}
  virtual float get_setup_priority() const { return 0.0f; }
  void disable_loop() {}
  void enable_loop() {}
  bool is_in_loop_state() const { return false; }
  void mark_failed() {}
  bool is_failed() const { return false; }
  const LogString *get_component_log_str() const { return nullptr; }
  bool status_has_error() const { return false; }
  void status_clear_error() {}
  void set_timeout(const char *, uint32_t, std::function<void()> &&) {}
  void set_timeout(uint32_t, uint32_t, std::function<void()> &&) {}
  void cancel_timeout(const char *) {}
  void cancel_timeout(uint32_t) {}
};
class PollingComponent : public Component {
 public:
  explicit PollingComponent(uint32_t interval = 1000) : update_interval_(interval) {}
  virtual void update() {}
  void stop_poller() {}
  void start_poller() {}
  void set_update_interval(uint32_t interval) { update_interval_ = interval; }
  virtual uint32_t get_update_interval() const { return update_interval_; }
 protected:
  uint32_t update_interval_{1000};
};
}  // namespace esphome
