#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
namespace esphome::i2c {
enum ErrorCode { ERROR_OK = 0, ERROR_UNKNOWN = 1 };
class I2CBus {
 public:
  virtual ~I2CBus() = default;
  virtual ErrorCode write_readv(uint8_t, const uint8_t *, size_t, uint8_t *, size_t) { return ERROR_OK; }
  virtual ErrorCode write(uint8_t, const uint8_t *, size_t, bool = true) { return ERROR_OK; }
  virtual ErrorCode read(uint8_t, uint8_t *, size_t) { return ERROR_OK; }
};
}  // namespace esphome::i2c
