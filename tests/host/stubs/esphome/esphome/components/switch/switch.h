#pragma once
namespace esphome::switch_ {
class Switch {
 public:
  virtual ~Switch() = default;
  bool state{false};
  void turn_on() {}
  void turn_off() {}
};
}  // namespace esphome::switch_
