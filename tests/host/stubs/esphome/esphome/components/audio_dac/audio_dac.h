#pragma once
namespace esphome::audio_dac {
class AudioDac {
 public:
  virtual ~AudioDac() = default;
  virtual bool set_mute_off() { return true; }
  virtual bool set_mute_on() { return true; }
  virtual bool set_volume(float) { return true; }
};
}  // namespace esphome::audio_dac
