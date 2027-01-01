#pragma once
#include "esphome/core/component.h"
namespace esphome::i2s_audio {
struct I2SAudioPinConfig {
  int mclk{0};
  int bclk{0};
  int ws{0};
};
class I2SAudioComponent : public Component {
 public:
  I2SAudioPinConfig get_pin_config() const { return {}; }
  int get_port() const { return 0; }
};
}  // namespace esphome::i2s_audio
