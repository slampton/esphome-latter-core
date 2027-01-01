#pragma once
#include <cstdint>
#include <vector>
#include "esphome/components/display/display.h"
namespace esphome::font {
struct GlyphData {
  const char *a_char;
  const uint8_t *data;
  int offset_x, offset_y, width, height, advance;
};
class Glyph {
 public:
  const GlyphData *get_glyph_data() const { return nullptr; }
};
class Font : public display::BaseFont {
 public:
  const std::vector<Glyph> &get_glyphs() const { static std::vector<Glyph> g; return g; }
  const GlyphData *find_glyph(uint32_t) const { return nullptr; }
  int get_baseline() const { return 12; }
  int get_height() const { return 16; }
  int get_bpp() const { return 1; }
};
}  // namespace esphome::font
