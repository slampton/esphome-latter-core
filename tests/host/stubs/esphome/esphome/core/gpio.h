#pragma once
#include <cstdint>
namespace esphome {
namespace gpio {
enum Flags : uint8_t { FLAG_NONE = 0, FLAG_INPUT = 1, FLAG_OUTPUT = 2, FLAG_PULLUP = 4 };
enum InterruptType : uint8_t { INTERRUPT_RISING_EDGE = 1, INTERRUPT_FALLING_EDGE = 2, INTERRUPT_ANY_EDGE = 3 };
}  // namespace gpio
class GPIOPin {
 public:
  virtual ~GPIOPin() = default;
  virtual void setup() {}
  virtual void pin_mode(uint8_t) {}
  virtual bool digital_read() { return true; }
  virtual void digital_write(bool) {}
};
class InternalGPIOPin : public GPIOPin {
 public:
  template <typename T>
  void attach_interrupt(void (*)(T *), T *, gpio::InterruptType) {}
  void detach_interrupt() const {}
};
}  // namespace esphome
