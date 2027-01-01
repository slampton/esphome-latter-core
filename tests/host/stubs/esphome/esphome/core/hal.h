#pragma once
#include <cstdint>
namespace esphome {
inline uint32_t millis() { return 0; }
inline uint32_t micros() { return 0; }
inline void delay(uint32_t) {}
inline void delayMicroseconds(uint32_t) {}
inline void yield() {}
inline uint8_t progmem_read_byte(const uint8_t *p) { return p ? *p : 0; }
}  // namespace esphome
