#pragma once
namespace esphome::button {
class Button {
 public:
  virtual ~Button() = default;
  void press() {}
};
}  // namespace esphome::button
