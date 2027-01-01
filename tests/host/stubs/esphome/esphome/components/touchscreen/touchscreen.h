#pragma once
#include <cstdint>
#include <map>
#include <vector>
#include "esphome/core/component.h"
#include "esphome/components/display/display.h"
namespace esphome::touchscreen {
enum : uint8_t { STATE_NONE = 0, STATE_PRESSED = 1, STATE_UPDATED = 2, STATE_RELEASING = 4, STATE_RELEASED = 8 };
struct TouchPoint {
  uint8_t id{0};
  uint8_t state{0};
  int16_t x{0}, y{0}, x_prev{0}, y_prev{0}, x_org{0}, y_org{0};
};
using TouchPoints_t = std::vector<TouchPoint>;
class TouchListener {
 public:
  virtual ~TouchListener() = default;
  virtual void touch(TouchPoint) {}
  virtual void update(const TouchPoints_t &) {}
  virtual void release() {}
};
struct TouchInterruptStore {
  volatile bool touched{false};
  bool init{false};
};
class Touchscreen : public PollingComponent {
 public:
  void register_listener(TouchListener *) {}
 protected:
  virtual void update_touches() = 0;
  void add_raw_touch_position_(uint8_t, int16_t, int16_t, int16_t = 0) {}
  void send_touches_() {}
  display::Display *display_{nullptr};
  int16_t x_raw_min_{0}, x_raw_max_{0}, y_raw_min_{0}, y_raw_max_{0};
  uint16_t display_width_{466}, display_height_{466};
  bool swap_x_y_{false}, invert_x_{false}, invert_y_{false};
  bool first_touch_{true}, need_update_{false}, is_touched_{false}, skip_update_{false};
  TouchInterruptStore store_{};
  std::map<uint8_t, TouchPoint> touches_{};
};
}  // namespace esphome::touchscreen
