#pragma once
namespace esphome::sensor {
class Sensor {
 public:
  float state{0.0f};
  bool has_state() const { return true; }
  void publish_state(float) {}
};
}  // namespace esphome::sensor
