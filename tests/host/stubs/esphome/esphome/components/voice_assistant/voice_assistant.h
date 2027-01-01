#pragma once
#include <string>
#include <vector>
#include "esphome/components/api/api_server.h"
#include "esphome/components/microphone/microphone_source.h"
namespace esphome::voice_assistant {
enum class State { IDLE = 0, START_MICROPHONE = 1 };
class VoiceAssistant {
 public:
  api::APIConnection *get_api_connection() const { return api_client_; }
  void client_subscription(api::APIConnection *client, bool subscribe, uint32_t = 0) {
    if (!subscribe && api_client_ == client) api_client_ = nullptr;
    else if (subscribe) api_client_ = client;
  }
  void request_start(bool, bool) {}
  void request_stop() {}
  void set_wake_word(const std::string &) {}
  void reset_conversation_id() {}
  void on_set_configuration(const std::vector<std::string> &) {}
  bool is_running() const { return false; }
  bool is_running_or_continuous() const { return false; }
  bool is_wake_word_audio_active() const { return false; }
 private:
  void set_state_(State, State) {}
  microphone::MicrophoneSource *mic_source_{nullptr};
  api::APIConnection *api_client_{nullptr};
};
}  // namespace esphome::voice_assistant
