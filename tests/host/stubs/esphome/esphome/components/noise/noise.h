#pragma once
#include "esphome/core/defines.h"
#ifdef USE_NOISE
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace esphome::noise {
using psk_t = std::array<uint8_t, 32>;
class NoiseContext {
 public:
  static bool is_all_zeros(const psk_t &psk) {
    uint8_t acc = 0;
    for (uint8_t b : psk) acc |= b;
    return acc == 0;
  }
  void set_psk(const uint8_t *psk) { psk_ = psk; }
  void load_psk(psk_t &out) const {
    if (psk_ == nullptr) {
      out.fill(0);
      return;
    }
    std::memcpy(out.data(), psk_, out.size());
  }
  bool has_psk() const { return psk_ != nullptr; }
 protected:
  const uint8_t *psk_{nullptr};
};
}  // namespace esphome::noise
#endif
