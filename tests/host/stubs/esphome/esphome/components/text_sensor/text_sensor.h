#pragma once
#include <string>
namespace esphome::text_sensor {
class TextSensor {
 public:
  std::string state{};
  bool has_state() const { return true; }
  void publish_state(const std::string &) {}
};
}  // namespace esphome::text_sensor
