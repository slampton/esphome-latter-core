#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include "esphome/components/audio/audio.h"
namespace esphome::speaker {
class Speaker {
 public:
  virtual ~Speaker() = default;
  bool is_running() const { return false; }
  bool is_stopped() const { return true; }
  bool is_played_out() const { return false; }
  virtual bool has_buffered_data() const { return false; }
  virtual float get_volume() { return 0.5f; }
  virtual void set_volume(float) {}
  audio::AudioStreamInfo get_audio_stream_info() const { return {}; }
  void set_audio_stream_info(const audio::AudioStreamInfo &) {}
  virtual void start() {}
  virtual void stop() {}
  virtual size_t play(const uint8_t *, size_t len, uint32_t) { return len; }
  virtual size_t play(const uint8_t *d, size_t len) { return this->play(d, len, 0U); }
  void add_audio_output_callback(std::function<void(uint32_t, int64_t)> &&) {}
};
}  // namespace esphome::speaker
