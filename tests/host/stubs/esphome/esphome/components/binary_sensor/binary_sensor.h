#pragma once
namespace esphome::binary_sensor {
class BinarySensor {
 public:
  bool state{false};
  bool has_state() const { return true; }
  void publish_state(bool) {}
};
}  // namespace esphome::binary_sensor
