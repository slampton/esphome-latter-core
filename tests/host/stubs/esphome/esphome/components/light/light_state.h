#pragma once
#include <cstdint>
#include "esphome/core/component.h"
namespace esphome::light {
struct LightColorValues {
  bool is_on() const { return true; }
  float get_brightness() const { return 1.0f; }
};
struct LightCall {
  LightCall &set_brightness(float) { return *this; }
  LightCall &set_transition_length(uint32_t) { return *this; }
  void perform() {}
};
class LightState : public Component {
 public:
  LightColorValues current_values{};
  LightColorValues remote_values{};
  LightCall turn_on() { return {}; }
  LightCall turn_off() { return {}; }
};
}  // namespace esphome::light
