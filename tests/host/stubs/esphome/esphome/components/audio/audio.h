#pragma once
#include <cstdint>
namespace esphome::audio {
class AudioStreamInfo {
 public:
  constexpr AudioStreamInfo(uint8_t bits = 16, uint8_t ch = 1, uint32_t rate = 48000)
      : bits_(bits), ch_(ch), rate_(rate) {}
  constexpr uint8_t get_bits_per_sample() const { return bits_; }
  constexpr uint8_t get_channels() const { return ch_; }
  constexpr uint32_t get_sample_rate() const { return rate_; }
 private:
  uint8_t bits_;
  uint8_t ch_;
  uint32_t rate_;
};
}  // namespace esphome::audio
