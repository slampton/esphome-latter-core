#pragma once

#include "ui_types.h"

namespace latter_ui {

struct LunarAlbedoBlock8x8 {
  uint8_t lo;
  uint8_t hi;
  uint8_t idx2b[16];  // 8 rows x (8 pixels * 2 bits = 2 bytes/row)
};

struct LunarAlbedoLut256 {
  uint16_t block_map[32][32];  // bit 15 = constant gray in low 8 bits; else index into blocks[]
  const LunarAlbedoBlock8x8 *blocks;
  uint16_t block_count;

  static constexpr uint8_t interp4(uint8_t lo, uint8_t hi, uint32_t k) noexcept {
    if (k == 0U) return lo;
    if (k >= 3U) return hi;
    const uint32_t sum = (k == 1U)
                             ? (2U * static_cast<uint32_t>(lo) + static_cast<uint32_t>(hi) + 1U)
                             : (static_cast<uint32_t>(lo) + 2U * static_cast<uint32_t>(hi) + 1U);
    return static_cast<uint8_t>(sum / 3U);
  }

  constexpr uint8_t sample(size_t y, size_t x) const noexcept {
    const size_t uy = y & 255U;
    const size_t ux = x & 255U;
    const uint16_t m = block_map[uy >> 3][ux >> 3];
    if ((m & 0x8000U) != 0U) {
      return static_cast<uint8_t>(m & 0xFFU);
    }
    const auto &b = blocks[m];
    const size_t row_byte = ((uy & 7U) << 1) + ((ux & 4U) >> 2);
    const uint32_t k = (static_cast<uint32_t>(b.idx2b[row_byte]) >> ((ux & 3U) << 1)) & 3U;
    return interp4(b.lo, b.hi, k);
  }

  constexpr void unpack_row(size_t y, uint8_t (&dst)[256]) const noexcept {
    const size_t uy = y & 255U;
    const uint16_t *const m_row = block_map[uy >> 3];
    const size_t r_off = (uy & 7U) << 1;
    for (size_t bx = 0U; bx < 32U; ++bx) {
      uint8_t *const out = dst + (bx << 3);
      const uint16_t m = m_row[bx];
      if ((m & 0x8000U) != 0U) {
        const uint8_t c = static_cast<uint8_t>(m & 0xFFU);
        for (size_t dx = 0U; dx < 8U; ++dx) out[dx] = c;
      } else {
        const auto &b = blocks[m];
        const uint8_t p[4] = {
            b.lo,
            static_cast<uint8_t>((2U * static_cast<uint32_t>(b.lo) + static_cast<uint32_t>(b.hi) + 1U) / 3U),
            static_cast<uint8_t>((static_cast<uint32_t>(b.lo) + 2U * static_cast<uint32_t>(b.hi) + 1U) / 3U),
            b.hi,
        };
        const uint8_t b0 = b.idx2b[r_off];
        const uint8_t b1 = b.idx2b[r_off + 1U];
        out[0] = p[b0 & 3U];
        out[1] = p[(b0 >> 2) & 3U];
        out[2] = p[(b0 >> 4) & 3U];
        out[3] = p[(b0 >> 6) & 3U];
        out[4] = p[b1 & 3U];
        out[5] = p[(b1 >> 2) & 3U];
        out[6] = p[(b1 >> 4) & 3U];
        out[7] = p[(b1 >> 6) & 3U];
      }
    }
  }

  struct RowProxy {
    const LunarAlbedoLut256 *lut;
    size_t y;
    constexpr uint8_t operator[](size_t x) const noexcept { return lut->sample(y, x); }
  };

  constexpr RowProxy operator[](size_t y) const noexcept { return RowProxy{this, y}; }
};

extern const LunarAlbedoLut256 kLunarAlbedo256;

void render_lunar_halo(Rgb565Surface &it, int moon_cx, int moon_cy, int moon_r, bool is_fog_mist,
                       double moon_cycle = 0.5);
void render_lunar_disc(Rgb565Surface &it, int moon_cx, int moon_cy, int moon_r, double cycle);
void render_radiant_sun_orb(Rgb565Surface &it, int sun_cx, int sun_cy, int r_core, bool is_bright_sky);

}  // namespace latter_ui
