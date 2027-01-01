#pragma once
#include <cstdint>
#include "esphome/components/speaker/speaker.h"
namespace esphome::mixer_speaker {
class SourceSpeaker : public speaker::Speaker {
 public:
  void apply_ducking(uint8_t, uint32_t) {}
};
}  // namespace esphome::mixer_speaker
