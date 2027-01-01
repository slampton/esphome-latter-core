#pragma once
#include "esphome/components/i2c/i2c_bus.h"
namespace esphome::i2c {
class I2CDevice {
 public:
  void set_i2c_address(uint8_t addr) { this->address_ = addr; }
  bool read_byte(uint8_t, uint8_t *) { return true; }
  bool write_byte(uint8_t, uint8_t) { return true; }
  bool read_bytes(uint8_t, uint8_t *, uint8_t) { return true; }
  ErrorCode read_register16(uint16_t, uint8_t *, size_t) { return ERROR_OK; }
  ErrorCode write_register16(uint16_t, const uint8_t *, size_t) { return ERROR_OK; }
  ErrorCode write(const uint8_t *, size_t, bool = true) { return ERROR_OK; }
 protected:
  uint8_t address_{0};
  I2CBus *bus_{nullptr};
};
}  // namespace esphome::i2c
