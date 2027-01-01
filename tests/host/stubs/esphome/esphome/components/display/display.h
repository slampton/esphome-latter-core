#pragma once
#include <cstdint>
#include "esphome/core/color.h"
#include "esphome/core/component.h"
namespace esphome::font { struct GlyphData; class Font; }
namespace esphome::display {
inline constexpr Color COLOR_OFF{0, 0, 0, 0};
inline constexpr Color COLOR_ON{255, 255, 255, 255};
enum DisplayRotation {
  DISPLAY_ROTATION_0_DEGREES = 0,
  DISPLAY_ROTATION_90_DEGREES = 90,
  DISPLAY_ROTATION_180_DEGREES = 180,
  DISPLAY_ROTATION_270_DEGREES = 270,
};
enum class TextAlign {
  TOP = 0x00, CENTER_VERTICAL = 0x01, BASELINE = 0x02, BOTTOM = 0x04,
  LEFT = 0x00, CENTER_HORIZONTAL = 0x08, RIGHT = 0x10,
  TOP_LEFT = TOP | LEFT, TOP_CENTER = TOP | CENTER_HORIZONTAL, TOP_RIGHT = TOP | RIGHT,
  CENTER_LEFT = CENTER_VERTICAL | LEFT, CENTER = CENTER_VERTICAL | CENTER_HORIZONTAL,
  CENTER_RIGHT = CENTER_VERTICAL | RIGHT,
  BASELINE_LEFT = BASELINE | LEFT, BASELINE_CENTER = BASELINE | CENTER_HORIZONTAL,
  BASELINE_RIGHT = BASELINE | RIGHT,
  BOTTOM_LEFT = BOTTOM | LEFT, BOTTOM_CENTER = BOTTOM | CENTER_HORIZONTAL,
  BOTTOM_RIGHT = BOTTOM | RIGHT,
};
class BaseFont {
 public:
  virtual ~BaseFont() = default;
  virtual void print(int, int, class Display *, Color, const char *, Color = Color::BLACK) {}
  virtual void measure(const char *, int *w, int *xo, int *bl, int *h) {
    if (w) *w = 0;
    if (xo) *xo = 0;
    if (bl) *bl = 0;
    if (h) *h = 0;
  }
};
class BaseImage {
 public:
  virtual ~BaseImage() = default;
  virtual int get_width() const { return 0; }
  virtual int get_height() const { return 0; }
  virtual const uint8_t *get_data_start() const { return nullptr; }
};
class Display : public PollingComponent {
 public:
  int get_width() { return 466; }
  int get_height() { return 466; }
  int get_native_width() const { return 466; }
  int get_native_height() const { return 466; }
  DisplayRotation get_rotation() const { return DISPLAY_ROTATION_0_DEGREES; }
  void draw_pixel_at(int, int, Color) {}
  void line(int, int, int, int, Color) {}
  void horizontal_line(int, int, int, Color) {}
  void vertical_line(int, int, int, Color) {}
  void rectangle(int, int, int, int, Color) {}
  void filled_rectangle(int, int, int, int, Color) {}
  void circle(int, int, int, Color) {}
  void filled_circle(int, int, int, Color) {}
  void triangle(int, int, int, int, int, int, Color) {}
  void filled_triangle(int, int, int, int, int, int, Color) {}
  void print(int, int, BaseFont *, Color, TextAlign, const char *, Color = Color::BLACK) {}
  void print(int, int, BaseFont *, Color, const char *, Color = Color::BLACK) {}
  void printf(int, int, BaseFont *, Color, TextAlign, const char *, ...) {}
  void get_text_bounds(int, int, const char *, BaseFont *, TextAlign, int *, int *, int *, int *) {}
  void fill(Color) {}
  void start_clipping(int, int, int, int) {}
  void end_clipping() {}
 protected:
  uint8_t *buffer_{nullptr};
};
}  // namespace esphome::display
