#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace esphome::micro_wake_word {
class WakeWordModel {
 public:
  bool is_enabled() const { return true; }
  std::string get_wake_word() const { return "Okay Nabu"; }
  std::string get_id() const { return "okay_nabu"; }
  void set_probability_cutoff(uint8_t) {}
};
class MicroWakeWord {
 public:
  std::vector<WakeWordModel *> get_wake_words() const { return {}; }
  bool is_running() const { return false; }
  void start() {}
  void stop() {}
};
}  // namespace esphome::micro_wake_word
