#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
namespace esphome {
class ESPPreferenceObject {
 public:
  template <typename T> bool load(T *) { return false; }
  template <typename T> bool save(const T *) { return true; }
  bool sync() { return true; }
};
class ESPPreferences {
 public:
  template <typename T> ESPPreferenceObject make_preference(uint32_t, bool = true) { return {}; }
  ESPPreferenceObject make_preference(size_t, uint32_t, bool = true) { return {}; }
  bool sync() { return true; }
};
extern ESPPreferences *global_preferences;
}  // namespace esphome
