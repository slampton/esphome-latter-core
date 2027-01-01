#pragma once
#include <cstdint>
#include <vector>
#include "esphome/components/audio/audio.h"
namespace esphome::microphone {
struct AudioCapture {
  audio::AudioStreamInfo stream_info{};
  std::vector<uint8_t> data{};
  int64_t capture_time_us{0};
};
class Microphone {
 public:
  virtual ~Microphone() = default;
  bool is_running() const { return false; }
  bool is_stopped() const { return true; }
  bool get_mute_state() const { return false; }
  virtual void set_mute_state(bool) {}
  virtual void start() {}
  virtual void stop() {}
  template <typename F>
  void add_data_callback(F &&cb) {
    AudioCapture cap{};
    cb(cap);
  }
};
}  // namespace esphome::microphone
