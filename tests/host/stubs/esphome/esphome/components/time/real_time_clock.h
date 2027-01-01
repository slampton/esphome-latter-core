#pragma once
#include "esphome/core/component.h"
#include "esphome/core/time.h"
namespace esphome::time {
class RealTimeClock : public PollingComponent {
 public:
  ESPTime now() const { return {}; }
};
}  // namespace esphome::time
