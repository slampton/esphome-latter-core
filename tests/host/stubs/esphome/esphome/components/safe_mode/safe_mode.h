#pragma once
#include "esphome/core/component.h"
namespace esphome::safe_mode {
class SafeModeComponent : public Component {
 public:
  void mark_successful() {}
};
}  // namespace esphome::safe_mode
