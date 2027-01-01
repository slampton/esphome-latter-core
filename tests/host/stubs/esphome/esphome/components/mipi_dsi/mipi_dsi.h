#pragma once
#include <cstdint>
namespace esphome::mipi_dsi {
class MipiDsi {
 private:
  void mark_dirty_(int, int, int, int) {}
  uint8_t *buffer_{nullptr};
};
}  // namespace esphome::mipi_dsi
