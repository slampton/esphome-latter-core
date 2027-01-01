#pragma once
#include <cstddef>
#include <cstdint>
inline uint32_t esp_random() { return 42; }
inline void esp_fill_random(void *buf, size_t len) {
  auto *p = static_cast<uint8_t *>(buf);
  for (size_t i = 0; p && i < len; ++i) p[i] = static_cast<uint8_t>(i + 1U);
}
