#pragma once
#include <cstdint>
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4201)
#endif
namespace esphome {
struct Color {
  union { struct { uint8_t r, g, b, w; }; uint32_t raw_32; };
  constexpr Color() : r(0), g(0), b(0), w(0) {}
  constexpr Color(uint8_t red, uint8_t green, uint8_t blue) : r(red), g(green), b(blue), w(0) {}
  constexpr Color(uint8_t red, uint8_t green, uint8_t blue, uint8_t white)
      : r(red), g(green), b(blue), w(white) {}
  constexpr explicit Color(uint32_t c)
      : r((c >> 16) & 0xFF), g((c >> 8) & 0xFF), b(c & 0xFF), w((c >> 24) & 0xFF) {}
  bool is_on() const { return raw_32 != 0; }
  Color fade_to_black(uint8_t) const { return *this; }
  Color fade_to_white(uint8_t) const { return *this; }
  Color operator*(uint8_t) const { return *this; }
  Color operator*(float) const { return *this; }
  Color operator+(const Color &) const { return *this; }
  bool operator==(const Color &rhs) const { return raw_32 == rhs.raw_32; }
  bool operator!=(const Color &rhs) const { return raw_32 != rhs.raw_32; }
  static const Color BLACK;
  static const Color WHITE;
};
inline constexpr Color Color::BLACK{0, 0, 0};
inline constexpr Color Color::WHITE{255, 255, 255};
}  // namespace esphome
#ifdef _MSC_VER
#pragma warning(pop)
#endif
