#pragma once
#include <cstdint>
#include <ctime>
#include <string>
namespace esphome {
struct ESPTime {
  uint8_t second{0}, minute{0}, hour{0}, day_of_week{1}, day_of_month{1}, month{1};
  uint16_t day_of_year{1}, year{2026};
  bool is_dst{false};
  time_t timestamp{0};
  bool is_valid() const { return year >= 2019; }
  std::string strftime(const char *) const { return ""; }
  size_t strftime(char *b, size_t n, const char *) const { if (b && n) b[0] = 0; return 0; }
};
}  // namespace esphome
