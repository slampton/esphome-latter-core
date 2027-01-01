#pragma once
namespace esphome::microphone {
class MicrophoneSource {
 public:
  bool is_running() const { return false; }
  void stop() {}
};
}  // namespace esphome::microphone
