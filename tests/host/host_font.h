#pragma once

// ==============================================================================
// Host-Only Scalable 5x7 1-bpp Bitmap Font for Headless 9-Geometry Verification
// (tests/host/host_font.h)
// ==============================================================================

#include "ui_surface.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace latter_ui {
namespace host_font_detail {

inline constexpr uint8_t kGlyph5x7Space[7] = {0, 0, 0, 0, 0, 0, 0};
inline constexpr uint8_t kGlyph5x7Box[7] = {0xF8, 0x88, 0xA8, 0x88, 0xA8, 0x88, 0xF8};
inline constexpr uint8_t kGlyph5x7Digits[10][7] = {
    {0x70, 0x88, 0x98, 0xA8, 0xC8, 0x88, 0x70},  // 0
    {0x20, 0x60, 0x20, 0x20, 0x20, 0x20, 0x70},  // 1
    {0x70, 0x88, 0x08, 0x30, 0x40, 0x80, 0xF8},  // 2
    {0x70, 0x88, 0x08, 0x30, 0x08, 0x88, 0x70},  // 3
    {0x10, 0x30, 0x50, 0x90, 0xF8, 0x10, 0x10},  // 4
    {0xF8, 0x80, 0xF0, 0x08, 0x08, 0x88, 0x70},  // 5
    {0x30, 0x40, 0x80, 0xF0, 0x88, 0x88, 0x70},  // 6
    {0xF8, 0x08, 0x10, 0x20, 0x40, 0x40, 0x40},  // 7
    {0x70, 0x88, 0x88, 0x70, 0x88, 0x88, 0x70},  // 8
    {0x70, 0x88, 0x88, 0x78, 0x08, 0x10, 0x60},  // 9
};
inline constexpr uint8_t kGlyph5x7Colon[7] = {0x00, 0x20, 0x20, 0x00, 0x20, 0x20, 0x00};
inline constexpr uint8_t kGlyph5x7Dot[7] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x20};
inline constexpr uint8_t kGlyph5x7Dash[7] = {0x00, 0x00, 0x00, 0x70, 0x00, 0x00, 0x00};
inline constexpr uint8_t kGlyph5x7Plus[7] = {0x00, 0x20, 0x20, 0xF8, 0x20, 0x20, 0x00};
inline constexpr uint8_t kGlyph5x7Slash[7] = {0x08, 0x10, 0x20, 0x20, 0x40, 0x80, 0x00};
inline constexpr uint8_t kGlyph5x7Pct[7] = {0xC8, 0xC8, 0x10, 0x20, 0x40, 0x98, 0x98};
inline constexpr uint8_t kGlyph5x7Lt[7] = {0x10, 0x20, 0x40, 0x80, 0x40, 0x20, 0x10};
inline constexpr uint8_t kGlyph5x7Gt[7] = {0x40, 0x20, 0x10, 0x08, 0x10, 0x20, 0x40};
inline constexpr uint8_t kGlyph5x7Upper[26][7] = {
    {0x70, 0x88, 0x88, 0xF8, 0x88, 0x88, 0x88},  // A
    {0xF0, 0x88, 0x88, 0xF0, 0x88, 0x88, 0xF0},  // B
    {0x70, 0x88, 0x80, 0x80, 0x80, 0x88, 0x70},  // C
    {0xF0, 0x88, 0x88, 0x88, 0x88, 0x88, 0xF0},  // D
    {0xF8, 0x80, 0x80, 0xF0, 0x80, 0x80, 0xF8},  // E
    {0xF8, 0x80, 0x80, 0xF0, 0x80, 0x80, 0x80},  // F
    {0x70, 0x88, 0x80, 0xB8, 0x88, 0x88, 0x78},  // G
    {0x88, 0x88, 0x88, 0xF8, 0x88, 0x88, 0x88},  // H
    {0x70, 0x20, 0x20, 0x20, 0x20, 0x20, 0x70},  // I
    {0x38, 0x10, 0x10, 0x10, 0x90, 0x90, 0x60},  // J
    {0x88, 0x90, 0xA0, 0xC0, 0xA0, 0x90, 0x88},  // K
    {0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0xF8},  // L
    {0x88, 0xD8, 0xA8, 0xA8, 0x88, 0x88, 0x88},  // M
    {0x88, 0xC8, 0xA8, 0x98, 0x88, 0x88, 0x88},  // N
    {0x70, 0x88, 0x88, 0x88, 0x88, 0x88, 0x70},  // O
    {0xF0, 0x88, 0x88, 0xF0, 0x80, 0x80, 0x80},  // P
    {0x70, 0x88, 0x88, 0x88, 0xA8, 0x90, 0x68},  // Q
    {0xF0, 0x88, 0x88, 0xF0, 0xA0, 0x90, 0x88},  // R
    {0x78, 0x80, 0x80, 0x70, 0x08, 0x08, 0xF0},  // S
    {0xF8, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20},  // T
    {0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x70},  // U
    {0x88, 0x88, 0x88, 0x88, 0x50, 0x50, 0x20},  // V
    {0x88, 0x88, 0x88, 0xA8, 0xA8, 0xD8, 0x88},  // W
    {0x88, 0x88, 0x50, 0x20, 0x50, 0x88, 0x88},  // X
    {0x88, 0x88, 0x50, 0x20, 0x20, 0x20, 0x20},  // Y
    {0xF8, 0x08, 0x10, 0x20, 0x40, 0x80, 0xF8},  // Z
};

inline const uint8_t *host_glyph_rows_5x7(uint32_t cp) noexcept {
  if (cp == ' ') return kGlyph5x7Space;
  if (cp >= '0' && cp <= '9') return kGlyph5x7Digits[cp - '0'];
  if (cp >= 'A' && cp <= 'Z') return kGlyph5x7Upper[cp - 'A'];
  if (cp >= 'a' && cp <= 'z') return kGlyph5x7Upper[cp - 'a'];
  if (cp == ':') return kGlyph5x7Colon;
  if (cp == '.' || cp == ',') return kGlyph5x7Dot;
  if (cp == '-' || cp == 0x2013U || cp == 0x2014U) return kGlyph5x7Dash;
  if (cp == '+') return kGlyph5x7Plus;
  if (cp == '/') return kGlyph5x7Slash;
  if (cp == '%') return kGlyph5x7Pct;
  if (cp == '<') return kGlyph5x7Lt;
  if (cp == '>') return kGlyph5x7Gt;
  return kGlyph5x7Box;
}

inline bool allowlist_contains(const char *allowlist, uint32_t cp) noexcept {
  if (allowlist == nullptr) return true;
  const char *a = allowlist;
  while (*a != '\0') {
    if (utf8_next_cp(a) == cp) return true;
  }
  return false;
}

}  // namespace host_font_detail

inline UiFontView make_host_font(int px_height, const char *glyph_allowlist = nullptr) noexcept {
  struct HostGlyphSlot {
    int px_h{0};
    const char *allowlist{nullptr};
    uint8_t bitmaps[96][64]{};
    bool built{false};
  };
  static HostGlyphSlot s_slots[24]{};
  const int clamped_h = std::clamp(px_height, 10, 84);
  HostGlyphSlot *slot = &s_slots[0];
  for (auto &cand : s_slots) {
    if (cand.built && cand.px_h == clamped_h && cand.allowlist == glyph_allowlist) {
      slot = &cand;
      break;
    }
    if (!cand.built) {
      slot = &cand;
      break;
    }
  }
  const int scale = std::max(1, (clamped_h * 3 + 14) / 28);
  const int gw = std::min(20, 5 * scale);
  const int gh = std::min(24, 7 * scale);
  if (!slot->built || slot->px_h != clamped_h || slot->allowlist != glyph_allowlist) {
    slot->px_h = clamped_h;
    slot->allowlist = glyph_allowlist;
    std::memset(slot->bitmaps, 0, sizeof(slot->bitmaps));
    for (int idx = 0; idx < 95; ++idx) {
      const uint8_t *rows = host_font_detail::host_glyph_rows_5x7(static_cast<uint32_t>(32 + idx));
      uint8_t *dst = slot->bitmaps[idx];
      int bit_pos = 0;
      for (int y = 0; y < gh; ++y) {
        const int sy = std::min(6, (y * 7) / gh);
        for (int x = 0; x < gw; ++x) {
          const int sx = std::min(4, (x * 5) / gw);
          const bool on = (rows[sy] & (0x80U >> sx)) != 0U;
          if (on && (bit_pos / 8) < 64) {
            dst[bit_pos / 8] |= static_cast<uint8_t>(0x80U >> (bit_pos & 7));
          }
          ++bit_pos;
        }
      }
    }
    slot->built = true;
  }

  UiFontView view{};
  view.handle = static_cast<const void *>(slot);
  view.height = static_cast<int16_t>(clamped_h);
  view.baseline = static_cast<int16_t>((clamped_h * 4) / 5);
  view.bpp = 1U;
  view.measure_fn = +[](const void *raw, const char *str, int *ow, int *oxo, int *obs, int *oh) {
    const auto *s = static_cast<const HostGlyphSlot *>(raw);
    const int h = s->px_h;
    const int sc = std::max(1, (h * 3 + 14) / 28);
    const int adv = 5 * sc + std::max(1, sc);
    int count = 0;
    if (str != nullptr) {
      const char *p = str;
      while (*p != '\0') {
        const uint32_t cp = utf8_next_cp(p);
        if (host_font_detail::allowlist_contains(s->allowlist, cp)) {
          ++count;
        }
      }
    }
    if (ow != nullptr) *ow = (count > 0) ? (count * adv - std::max(1, sc)) : 0;
    if (oxo != nullptr) *oxo = 0;
    if (obs != nullptr) *obs = (h * 4) / 5;
    if (oh != nullptr) *oh = h;
  };
  view.find_glyph_fn = +[](const void *raw, uint32_t cp, UiGlyphData &out_g) -> bool {
    const auto *s = static_cast<const HostGlyphSlot *>(raw);
    if (!host_font_detail::allowlist_contains(s->allowlist, cp)) {
      return false;
    }
    const int h = s->px_h;
    const int sc = std::max(1, (h * 3 + 14) / 28);
    const int w_px = std::min(20, 5 * sc);
    const int h_px = std::min(24, 7 * sc);
    const int idx = (cp >= 32U && cp < 127U) ? static_cast<int>(cp - 32U) : static_cast<int>('?' - 32);
    out_g.data = s->bitmaps[idx];
    out_g.offset_x = 0;
    out_g.offset_y = static_cast<int16_t>(std::max(0, (h * 4) / 5 - h_px));
    out_g.width = (cp == 32U) ? 0 : static_cast<int16_t>(w_px);
    out_g.height = (cp == 32U) ? 0 : static_cast<int16_t>(h_px);
    out_g.advance = static_cast<int16_t>(w_px + std::max(1, sc));
    return true;
  };
  return view;
}

}  // namespace latter_ui
