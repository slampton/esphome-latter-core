#include "overlay_va_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace latter_ui::va_detail {
using namespace latter_core;

namespace {

constexpr uint8_t kIdxInkAa25 = 58U;
constexpr uint8_t kIdxInkAa55 = 59U;
constexpr uint8_t kIdxInkAa82 = 60U;
constexpr uint8_t kIdxCollarDark = 61U;
constexpr uint8_t kIdxCollarBase = 62U;
constexpr uint8_t kIdxCollarHi = 63U;

constexpr uint8_t kPackFlagVadTail = 1U << 0;
constexpr uint8_t kPackFlagThinkTail = 1U << 1;
constexpr uint8_t kPackFlagLzss = 1U << 2;

constexpr uint8_t kMaxLpk2Layers = 16U;

struct Lpk2LayerHdr {
  uint16_t x0 = 0U;
  uint16_t y0 = 0U;
  uint16_t w = 0U;
  uint16_t h = 0U;
  uint8_t flags = 0U;  // 0 = overlay (skip 0), 1 = replace rect
  uint32_t rle_off = 0U;
  uint32_t rle_len = 0U;
};

struct VaCharacterBuffers {
  const uint8_t *pack_ptr = nullptr;
  size_t pack_len = 0U;
  uint16_t cw = 0U;
  uint16_t ch = 0U;
  uint8_t layer_count = 0U;
  uint8_t pack_flags = 0U;
  uint32_t rle_uncomp_len = 0U;
  uint16_t raw_pal565[64]{};
  Lpk2LayerHdr layers[kMaxLpk2Layers]{};

  uint8_t *rle_stream = nullptr;
  size_t rle_cap = 0U;
  uint8_t *comp_idx = nullptr;
  size_t comp_cap = 0U;
  uint16_t *sprite_hw = nullptr;
  size_t sprite_cap_px = 0U;

  UiColor pal_mapped[64]{};
  uint16_t pal_hw[64]{};
  uint32_t spot_r88[128]{};
  uint32_t spot_g88[128]{};
  uint32_t spot_b88[128]{};

  uint32_t cached_theme_rgb = 0xFFFFFFFFU;
  uint32_t cached_comp_key = 0xFFFFFFFFU;
  uint32_t cached_spot_key = 0xFFFFFFFFU;
  bool sprite_valid = false;
};

VaCharacterBuffers &va_char_buffers() noexcept {
  static VaCharacterBuffers bufs{};
  return bufs;
}

void va_character_cache_drop() noexcept {
  auto &b = va_char_buffers();
  if (b.rle_stream != nullptr) {
    ui_psram_free(b.rle_stream);
    b.rle_stream = nullptr;
    b.rle_cap = 0U;
  }
  if (b.comp_idx != nullptr) {
    ui_psram_free(b.comp_idx);
    b.comp_idx = nullptr;
    b.comp_cap = 0U;
  }
  if (b.sprite_hw != nullptr) {
    ui_psram_free(b.sprite_hw);
    b.sprite_hw = nullptr;
    b.sprite_cap_px = 0U;
  }
  b.pack_ptr = nullptr;
  b.pack_len = 0U;
  b.cached_theme_rgb = 0xFFFFFFFFU;
  b.cached_comp_key = 0xFFFFFFFFU;
  b.cached_spot_key = 0xFFFFFFFFU;
  b.sprite_valid = false;
}

struct VaCharacterPsramEvictorRegistrar {
  VaCharacterPsramEvictorRegistrar() noexcept {
    register_psram_cache_evictor(&va_character_cache_drop, true);
  }
};
const VaCharacterPsramEvictorRegistrar kVaCharacterPsramEvictorRegistrar{};

}  // namespace

void drop_va_character_buffers() noexcept {
  va_character_cache_drop();
}

namespace {

inline uint16_t read_le16(const uint8_t *p) noexcept {
  return static_cast<uint16_t>(static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8));
}

inline uint32_t read_le32(const uint8_t *p) noexcept {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

inline UiColor rgb565_to_uicolor(uint16_t c565) noexcept {
  const uint8_t r5 = static_cast<uint8_t>((c565 >> 11) & 0x1FU);
  const uint8_t g6 = static_cast<uint8_t>((c565 >> 5) & 0x3FU);
  const uint8_t b5 = static_cast<uint8_t>(c565 & 0x1FU);
  return UiColor{
      static_cast<uint8_t>((r5 << 3) | (r5 >> 2)),
      static_cast<uint8_t>((g6 << 2) | (g6 >> 4)),
      static_cast<uint8_t>((b5 << 3) | (b5 >> 2)),
  };
}

LATTER_HOT_PIXEL bool decode_lzss_12_4(const uint8_t *comp, size_t comp_len, uint8_t *dst, size_t expected_len) noexcept {
  size_t pos = 0U;
  size_t wr = 0U;
  while (pos < comp_len && wr < expected_len) {
    const uint8_t flags = comp[pos++];
    for (int bit = 0; bit < 8 && wr < expected_len && pos < comp_len; ++bit) {
      if ((flags & static_cast<uint8_t>(1U << bit)) != 0U) {
        if (pos + 1U >= comp_len) return false;
        const uint16_t code = read_le16(comp + pos);
        pos += 2U;
        const size_t dist = static_cast<size_t>(code >> 4) + 1U;
        const size_t len = static_cast<size_t>(code & 0x0FU) + 3U;
        if (dist == 0U || dist > wr) return false;
        size_t src = wr - dist;
        for (size_t k = 0U; k < len && wr < expected_len; ++k) {
          dst[wr++] = dst[src++];
        }
      } else {
        dst[wr++] = comp[pos++];
      }
    }
  }
  return wr == expected_len;
}

LATTER_HOT_PIXEL bool apply_rle6_layer(const VaCharacterBuffers &b, uint8_t layer_idx) noexcept {
  if (layer_idx >= b.layer_count || b.rle_stream == nullptr || b.comp_idx == nullptr) return false;
  const Lpk2LayerHdr &ly = b.layers[layer_idx];
  const uint64_t rle_end_u64 = static_cast<uint64_t>(ly.rle_off) + static_cast<uint64_t>(ly.rle_len);
  if (rle_end_u64 > static_cast<uint64_t>(b.rle_uncomp_len)) {
    return false;
  }
  const uint8_t *src = b.rle_stream + ly.rle_off;
  const uint8_t *const end = src + ly.rle_len;
  const size_t total_px = static_cast<size_t>(ly.w) * static_cast<size_t>(ly.h);
  const bool replace_mode = (ly.flags & 1U) != 0U;
  const size_t cw = static_cast<size_t>(b.cw);

  size_t px_i = 0U;
  while (src < end && px_i < total_px) {
    const uint8_t hdr = *src++;
    const uint8_t col = static_cast<uint8_t>(hdr & 0x3FU);
    const uint8_t code = static_cast<uint8_t>(hdr >> 6);
    size_t run = static_cast<size_t>(code) + 1U;
    if (code == 3U) {
      if (src >= end) return false;
      run = 4U + static_cast<size_t>(*src++);
    }
    if (px_i + run > total_px) run = total_px - px_i;
    if (col == 0U && !replace_mode) {
      px_i += run;
      continue;
    }
    while (run > 0U) {
      const size_t lx = px_i % static_cast<size_t>(ly.w);
      const size_t ly_row = px_i / static_cast<size_t>(ly.w);
      const size_t span = std::min<size_t>(run, static_cast<size_t>(ly.w) - lx);
      uint8_t *dst = b.comp_idx + (static_cast<size_t>(ly.y0) + ly_row) * cw +
                     (static_cast<size_t>(ly.x0) + lx);
      std::memset(dst, col, span);
      px_i += span;
      run -= span;
    }
  }
  return px_i == total_px;
}

bool ensure_lpk2_loaded(VaCharacterBuffers &b, const uint8_t *pack, size_t pack_len) noexcept {
  if (pack == nullptr || pack_len < (10U + 64U * 2U + 4U)) return false;
  if (b.pack_ptr == pack && b.pack_len == pack_len &&
      b.rle_stream != nullptr && b.comp_idx != nullptr && b.sprite_hw != nullptr) {
    return true;
  }

  if (pack[0] != 'L' || pack[1] != 'P' || pack[2] != 'K' || pack[3] != '2') return false;
  const uint16_t cw = read_le16(pack + 4);
  const uint16_t ch = read_le16(pack + 6);
  const uint8_t lc = pack[8];
  const uint8_t pflags = pack[9];
  if (cw == 0U || ch == 0U || cw > 384U || ch > 384U || lc == 0U || lc > kMaxLpk2Layers) return false;

  size_t off = 10U;
  uint16_t pal_tmp[64]{};
  for (int i = 0; i < 64; ++i) {
    pal_tmp[i] = read_le16(pack + off);
    off += 2U;
  }
  const uint32_t rle_uncomp_len = read_le32(pack + off);
  off += 4U;
  if (rle_uncomp_len == 0U || rle_uncomp_len > 256U * 1024U) return false;

  const size_t table_bytes = static_cast<size_t>(lc) * 14U;
  if (off + table_bytes > pack_len) return false;

  Lpk2LayerHdr hdrs[kMaxLpk2Layers]{};
  uint32_t rle_cursor = 0U;
  for (uint8_t i = 0U; i < lc; ++i) {
    const uint8_t *lp = pack + off;
    off += 14U;
    hdrs[i].x0 = read_le16(lp + 0);
    hdrs[i].y0 = read_le16(lp + 2);
    hdrs[i].w = read_le16(lp + 4);
    hdrs[i].h = read_le16(lp + 6);
    hdrs[i].flags = lp[8];
    hdrs[i].rle_len = read_le32(lp + 10);
    hdrs[i].rle_off = rle_cursor;
    if (hdrs[i].w == 0U || hdrs[i].h == 0U ||
        static_cast<uint32_t>(hdrs[i].x0) + static_cast<uint32_t>(hdrs[i].w) > cw ||
        static_cast<uint32_t>(hdrs[i].y0) + static_cast<uint32_t>(hdrs[i].h) > ch) {
      return false;
    }
    if (rle_cursor + hdrs[i].rle_len < rle_cursor) return false;
    rle_cursor += hdrs[i].rle_len;
  }
  if (rle_cursor != rle_uncomp_len) return false;

  // Invalidate active cached pack metadata before mutating/reallocating scratch buffers so
  // any allocation or LZSS failure never leaves stale pack_ptr paired with corrupted buffers.
  b.pack_ptr = nullptr;
  b.pack_len = 0U;
  b.cw = 0U;
  b.ch = 0U;
  b.layer_count = 0U;
  b.rle_uncomp_len = 0U;
  b.cached_theme_rgb = 0xFFFFFFFFU;
  b.cached_comp_key = 0xFFFFFFFFU;
  b.cached_spot_key = 0xFFFFFFFFU;
  b.sprite_valid = false;

  const size_t canvas_px = static_cast<size_t>(cw) * static_cast<size_t>(ch);
  if (b.rle_stream == nullptr || b.rle_cap < static_cast<size_t>(rle_uncomp_len)) {
    if (b.rle_stream != nullptr) ui_psram_free(b.rle_stream);
    b.rle_stream = static_cast<uint8_t *>(ui_psram_calloc(rle_uncomp_len, sizeof(uint8_t)));
    b.rle_cap = (b.rle_stream != nullptr) ? static_cast<size_t>(rle_uncomp_len) : 0U;
    if (b.rle_stream == nullptr) return false;
  }
  if (b.comp_idx == nullptr || b.comp_cap < canvas_px) {
    if (b.comp_idx != nullptr) ui_psram_free(b.comp_idx);
    b.comp_idx = static_cast<uint8_t *>(ui_psram_calloc(canvas_px, sizeof(uint8_t)));
    b.comp_cap = (b.comp_idx != nullptr) ? canvas_px : 0U;
    if (b.comp_idx == nullptr) return false;
  }
  if (b.sprite_hw == nullptr || b.sprite_cap_px < canvas_px) {
    if (b.sprite_hw != nullptr) ui_psram_free(b.sprite_hw);
    b.sprite_hw = static_cast<uint16_t *>(ui_psram_aligned_calloc(canvas_px, sizeof(uint16_t)));
    b.sprite_cap_px = (b.sprite_hw != nullptr) ? canvas_px : 0U;
    if (b.sprite_hw == nullptr) return false;
  }

  const uint8_t *payload = pack + off;
  const size_t payload_len = pack_len - off;
  if ((pflags & kPackFlagLzss) != 0U) {
    if (!decode_lzss_12_4(payload, payload_len, b.rle_stream, static_cast<size_t>(rle_uncomp_len))) {
      return false;
    }
  } else {
    if (payload_len < static_cast<size_t>(rle_uncomp_len)) return false;
    std::memcpy(b.rle_stream, payload, static_cast<size_t>(rle_uncomp_len));
  }

  b.pack_ptr = pack;
  b.pack_len = pack_len;
  b.cw = cw;
  b.ch = ch;
  b.layer_count = lc;
  b.pack_flags = pflags;
  b.rle_uncomp_len = rle_uncomp_len;
  std::memcpy(b.raw_pal565, pal_tmp, sizeof(pal_tmp));
  std::memcpy(b.layers, hdrs, sizeof(Lpk2LayerHdr) * static_cast<size_t>(lc));
  return true;
}

void update_palette_for_theme(VaCharacterBuffers &b, UiColor theme_primary) noexcept {
  const uint32_t theme_key = (static_cast<uint32_t>(theme_primary.r) << 16) |
                             (static_cast<uint32_t>(theme_primary.g) << 8) |
                             static_cast<uint32_t>(theme_primary.b);
  if (b.cached_theme_rgb == theme_key) return;
  b.cached_theme_rgb = theme_key;

  for (int i = 0; i < 64; ++i) {
    const UiColor raw_c = rgb565_to_uicolor(b.raw_pal565[i]);
    const UiColor mapped = map_panel_color(raw_c);
    b.pal_mapped[i] = mapped;
    b.pal_hw[i] = encode_hw_rgb565_unmapped(mapped);
  }

  // Dynamic theme_primary collar cel shades (indices 61..63)
  const float mx = static_cast<float>(std::max({theme_primary.r, theme_primary.g, theme_primary.b, static_cast<uint8_t>(1)}));
  const float boost = std::fmin(200.0f / mx, 1.06f);
  const int br = std::min(255, static_cast<int>(static_cast<float>(theme_primary.r) * boost + 0.5f));
  const int bg = std::min(255, static_cast<int>(static_cast<float>(theme_primary.g) * boost + 0.5f));
  const int bb = std::min(255, static_cast<int>(static_cast<float>(theme_primary.b) * boost + 0.5f));

  const UiColor c_dark{
      static_cast<uint8_t>((br * 133) >> 8),
      static_cast<uint8_t>((bg * 133) >> 8),
      static_cast<uint8_t>((bb * 133) >> 8),
  };
  const UiColor c_base{static_cast<uint8_t>(br), static_cast<uint8_t>(bg), static_cast<uint8_t>(bb)};
  const UiColor c_hi{
      static_cast<uint8_t>(std::min(255, br + (((255 - br) * 61) >> 8))),
      static_cast<uint8_t>(std::min(255, bg + (((255 - bg) * 61) >> 8))),
      static_cast<uint8_t>(std::min(255, bb + (((255 - bb) * 61) >> 8))),
  };
  const UiColor collar_raw[3] = {c_dark, c_base, c_hi};
  for (int k = 0; k < 3; ++k) {
    const UiColor mapped = map_panel_color(collar_raw[k]);
    const int idx = static_cast<int>(kIdxCollarDark) + k;
    b.pal_mapped[idx] = mapped;
    b.pal_hw[idx] = encode_hw_rgb565_unmapped(mapped);
  }
  b.cached_spot_key = 0xFFFFFFFFU;
  b.sprite_valid = false;
}

void update_spotlight_lut(VaCharacterBuffers &b, UiColor theme_primary, uint32_t spot_gain_q8) noexcept {
  const uint32_t key = (b.cached_theme_rgb & 0x00FFFFFFU) | (spot_gain_q8 << 24);
  if (b.cached_spot_key == key) return;
  b.cached_spot_key = key;

  // Harmonize spotlight softly with theme_primary while keeping outer edge pure #000000
  const float tr = static_cast<float>(theme_primary.r) * (static_cast<float>(spot_gain_q8) * (1.0f / 256.0f));
  const float tg = static_cast<float>(theme_primary.g) * (static_cast<float>(spot_gain_q8) * (1.0f / 256.0f));
  const float tb = static_cast<float>(theme_primary.b) * (static_cast<float>(spot_gain_q8) * (1.0f / 256.0f));

  for (int i = 0; i < 128; ++i) {
    const float u = static_cast<float>(i) * (1.0f / 127.0f);
    const float om = 1.0f - u;
    const float fall = om * om;
    uint32_t r88 = static_cast<uint32_t>(std::clamp(tr * fall * 256.0f, 0.0f, 65280.0f));
    uint32_t g88 = static_cast<uint32_t>(std::clamp(tg * fall * 256.0f, 0.0f, 65280.0f));
    uint32_t b88 = static_cast<uint32_t>(std::clamp(tb * fall * 256.0f, 0.0f, 65280.0f));
    map_panel_color_q88(r88, g88, b88);
    b.spot_r88[i] = r88;
    b.spot_g88[i] = g88;
    b.spot_b88[i] = b88;
  }
  b.sprite_valid = false;
}

LATTER_HOT_PIXEL void rebuild_sprite_hw(VaCharacterBuffers &b) noexcept {
  const int cw = static_cast<int>(b.cw);
  const int ch = static_cast<int>(b.ch);
  const int cx = cw / 2;
  const int cy = (ch * 52) / 100;
  const int max_r = (std::min(cw, ch) * 48) / 100;
  const uint32_t r2_max = static_cast<uint32_t>(std::max(1, max_r * max_r));
  const uint64_t inv_r2_q16 = (127ULL << 16) / static_cast<uint64_t>(r2_max);
  const uint16_t black_hw = encode_hw_rgb565_raw(0U);

  const UiColor ink_m = b.pal_mapped[kIdxInkAa82];
  const uint32_t ink_r88 = static_cast<uint32_t>(ink_m.r) << 8;
  const uint32_t ink_g88 = static_cast<uint32_t>(ink_m.g) << 8;
  const uint32_t ink_b88 = static_cast<uint32_t>(ink_m.b) << 8;

  for (int y = 0; y < ch; ++y) {
    const int dy = y - cy;
    const uint32_t dy2 = static_cast<uint32_t>(dy * dy);
    const size_t row_off = static_cast<size_t>(y) * static_cast<size_t>(cw);
    const uint8_t *const b_row = kBayer4[y & 3];
    for (int x = 0; x < cw; ++x) {
      const uint8_t idx = b.comp_idx[row_off + static_cast<size_t>(x)];
      if (idx != 0U && (idx < kIdxInkAa25 || idx > kIdxInkAa82)) {
        b.sprite_hw[row_off + static_cast<size_t>(x)] = b.pal_hw[idx];
        continue;
      }

      const int dx = x - cx;
      const uint32_t d2 = static_cast<uint32_t>(dx * dx) + dy2;
      uint32_t bg_r88 = 0U, bg_g88 = 0U, bg_b88 = 0U;
      if (d2 < r2_max) {
        const uint32_t li = std::min<uint32_t>(127U, static_cast<uint32_t>((static_cast<uint64_t>(d2) * inv_r2_q16) >> 16));
        bg_r88 = b.spot_r88[li];
        bg_g88 = b.spot_g88[li];
        bg_b88 = b.spot_b88[li];
      }

      if (idx == 0U) {
        if ((bg_r88 | bg_g88 | bg_b88) == 0U) {
          b.sprite_hw[row_off + static_cast<size_t>(x)] = black_hw;
        } else {
          b.sprite_hw[row_off + static_cast<size_t>(x)] =
              encode_hw_rgb565_raw(dither_rgb565_fast(bg_r88, bg_g88, bg_b88, b_row[x & 3]));
        }
      } else {
        const uint32_t a_q8 = (idx == kIdxInkAa25) ? 64U : ((idx == kIdxInkAa55) ? 140U : 210U);
        const uint32_t inv_a = 256U - a_q8;
        const uint32_t rr88 = (bg_r88 * inv_a + ink_r88 * a_q8) >> 8;
        const uint32_t gg88 = (bg_g88 * inv_a + ink_g88 * a_q8) >> 8;
        const uint32_t bb88 = (bg_b88 * inv_a + ink_b88 * a_q8) >> 8;
        b.sprite_hw[row_off + static_cast<size_t>(x)] =
            encode_hw_rgb565_raw(dither_rgb565_fast(rr88, gg88, bb88, b_row[x & 3]));
      }
    }
  }
  ui_psram_cache_writeback(b.sprite_hw, static_cast<size_t>(cw) * static_cast<size_t>(ch) * sizeof(uint16_t));
  b.sprite_valid = true;
}

inline uint16_t bilerp_rgb565_raw(uint16_t p00, uint16_t p10, uint16_t p01, uint16_t p11,
                                  uint32_t w00, uint32_t w10, uint32_t w01, uint32_t w11) noexcept {
  const uint32_t r = (((p00 >> 11) & 0x1FU) * w00 + ((p10 >> 11) & 0x1FU) * w10 +
                      ((p01 >> 11) & 0x1FU) * w01 + ((p11 >> 11) & 0x1FU) * w11 + 128U) >> 8;
  const uint32_t g = (((p00 >> 5) & 0x3FU) * w00 + ((p10 >> 5) & 0x3FU) * w10 +
                      ((p01 >> 5) & 0x3FU) * w01 + ((p11 >> 5) & 0x3FU) * w11 + 128U) >> 8;
  const uint32_t b = ((p00 & 0x1FU) * w00 + (p10 & 0x1FU) * w10 +
                      (p01 & 0x1FU) * w01 + (p11 & 0x1FU) * w11 + 128U) >> 8;
  return static_cast<uint16_t>(((r > 31U ? 31U : r) << 11) |
                               ((g > 63U ? 63U : g) << 5) |
                               (b > 31U ? 31U : b));
}

LATTER_HOT_PIXEL void blit_sprite_scaled(Rgb565Surface &it, const uint16_t *sprite_hw, int sw, int sh,
                        int dst_x0, int dst_y0, int dst_w, int dst_h) noexcept {
  if (sprite_hw == nullptr || sw < 2 || sh < 2 || dst_w <= 0 || dst_h <= 0) return;

  uint16_t *const fb = active_frame_buf16();
  const int cy0 = clip_y0();
  const int cy1 = clip_y1();
  const int vis_y0 = std::max<int>(cy0, dst_y0);
  const int vis_y1 = std::min<int>(cy1, dst_y0 + dst_h - 1);
  if (vis_y0 > vis_y1) return;

  const int64_t num_y0 = static_cast<int64_t>(vis_y0 - dst_y0) * static_cast<int64_t>(sh);
  const int64_t num_y1 = static_cast<int64_t>(vis_y1 + 1 - dst_y0) * static_cast<int64_t>(sh);
  const bool exact_y_slice =
      ((cy0 <= dst_y0) && (cy1 >= dst_y0 + dst_h - 1)) ||
      ((num_y0 % dst_h == 0) && (num_y1 % dst_h == 0));
  const bool can_ppa = kVaHasHwPpa && (fb != nullptr) &&
                       clip_band_contains_range(vis_y0, vis_y1) &&
                       (dst_x0 >= 0) && (dst_y0 >= 0) &&
                       (dst_x0 + dst_w <= SCREEN_W) && (dst_y0 + dst_h <= SCREEN_H) &&
                       exact_y_slice;
  if (can_ppa) {
    const int crop_y0 = static_cast<int>(num_y0 / dst_h);
    const int crop_h = static_cast<int>(num_y1 / dst_h) - crop_y0;
    if (crop_h > 0 &&
        ppa_srm_scale_rgb565(fb, SCREEN_W, dst_x0, vis_y0, dst_w, vis_y1 - vis_y0 + 1,
                             sprite_hw, sw, sh, 0, crop_y0, sw, crop_h,
                             true, frame_base_psram_clean())) {
      return;
    }
  }

  const int y_start = vis_y0;
  const int y_end = vis_y1;
  const int x_start = std::max<int>(std::max<int>(0, clip_x0()), dst_x0);
  const int x_end = std::min<int>(std::min<int>(SCREEN_W - 1, clip_x1()), dst_x0 + dst_w - 1);
  if (y_start > y_end || x_start > x_end) return;

  const uint16_t black_hw = encode_hw_rgb565_raw(0U);
  const int32_t max_fx = (sw - 2) * 65536 + 65535;
  const int32_t max_fy = (sh - 2) * 65536 + 65535;
  const int32_t fx_step = static_cast<int32_t>((static_cast<int64_t>(sw - 1) << 16) / std::max(1, dst_w - 1));
  const int32_t fy_step = static_cast<int32_t>((static_cast<int64_t>(sh - 1) << 16) / std::max(1, dst_h - 1));

  for (int py = y_start; py <= y_end; ++py) {
    if (!row_in_clip_band(py)) continue;
    const int32_t fy = std::clamp<int32_t>((py - dst_y0) * fy_step, 0, max_fy);
    const int sy0 = fy >> 16;
    const uint32_t ty8 = static_cast<uint32_t>((fy >> 8) & 255);
    const uint32_t ity8 = 256U - ty8;
    const uint16_t *const srow0 = sprite_hw + static_cast<size_t>(sy0) * static_cast<size_t>(sw);
    const uint16_t *const srow1 = srow0 + static_cast<size_t>(sw);
    uint16_t *const drow = (fb != nullptr) ? (fb + static_cast<size_t>(py) * SCREEN_W) : nullptr;

    int32_t fx = (x_start - dst_x0) * fx_step;
    for (int px = x_start; px <= x_end; ++px, fx += fx_step) {
      const int32_t fxc = std::clamp<int32_t>(fx, 0, max_fx);
      const int sx0 = fxc >> 16;
      const uint16_t h00 = srow0[sx0];
      const uint16_t h10 = srow0[sx0 + 1];
      const uint16_t h01 = srow1[sx0];
      const uint16_t h11 = srow1[sx0 + 1];
      if (h00 == black_hw && h10 == black_hw && h01 == black_hw && h11 == black_hw) {
        continue;
      }
      uint16_t out_hw = h00;
      if (!(h00 == h10 && h00 == h01 && h00 == h11)) {
        const uint32_t tx8 = static_cast<uint32_t>((fxc >> 8) & 255);
        const uint32_t itx8 = 256U - tx8;
        const uint32_t w00 = (itx8 * ity8) >> 8;
        const uint32_t w10 = (tx8 * ity8) >> 8;
        const uint32_t w01 = (itx8 * ty8) >> 8;
        const uint32_t w11 = (tx8 * ty8) >> 8;
        const uint16_t raw = bilerp_rgb565_raw(
            decode_hw_rgb565_raw(h00), decode_hw_rgb565_raw(h10),
            decode_hw_rgb565_raw(h01), decode_hw_rgb565_raw(h11),
            w00, w10, w01, w11);
        out_hw = encode_hw_rgb565_raw(raw);
      }
      if (drow != nullptr) {
        drow[px] = out_hw;
      } else {
        fast_pixel(it, px, py, rgb565_to_uicolor(decode_hw_rgb565_raw(out_hw)));
      }
    }
  }
}

}  // namespace

// Generic LPK2 modular cel-sprite puppet renderer (streamed Jazzy + dynamic .lpk2 packs).
// Layer indices:
//   0 = listen_body, 1 = vad_body, 2 = think_body,
//   3 = eyes_blink, 4 = mouth_oh, 5 = mouth_ah,
//   6 = tail_in, 7 = tail_mid, 8 = tail_out.
bool render_va_character_pack(Rgb565Surface &it, const VaRenderCtx &vc,
                              const uint8_t *pack_bytes, size_t pack_len) {
  if (pack_bytes == nullptr || pack_len == 0U) return false;
  auto &b = va_char_buffers();
  if (!ensure_lpk2_loaded(b, pack_bytes, pack_len)) return false;
  if (b.layer_count < 9U) return false;

  static uint32_t next_blink_ms = 0U;
  static uint32_t blink_until_ms = 0U;
  static uint32_t blink_seq = 0U;
  if (vc.gap_reset) {
    next_blink_ms = vc.now_ms + 2400U;
    blink_until_ms = 0U;
    blink_seq = 0U;
  }

  const bool is_speak = vc.is_speaking || (vc.smooth_speak > 0.45f);
  const bool is_think = !is_speak && (vc.is_thinking || (vc.smooth_think > 0.45f));
  const bool is_vad = !is_speak && !is_think && (vc.va_vad_active || (vc.smooth_vad > 0.35f));

  if ((is_speak || (!is_think && !is_vad)) && vc.now_ms >= next_blink_ms) {
    blink_until_ms = vc.now_ms + 145U;
    ++blink_seq;
    // Deterministic natural cadence between 3.0 s and 5.1 s
    const uint32_t jitter = ((blink_seq * 733U) % 2100U);
    next_blink_ms = vc.now_ms + 3000U + jitter;
  }
  const bool blinking = (vc.now_ms < blink_until_ms);

  static constexpr uint8_t kTailPendulum[4] = {6U, 7U, 8U, 7U};
  uint8_t body_layer = 0U;
  uint8_t blink_layer = 0xFFU;
  uint8_t mouth_layer = 0xFFU;
  uint8_t tail_layer = 0xFFU;

  if (is_think) {
    body_layer = 2U;
    if ((b.pack_flags & kPackFlagThinkTail) != 0U) {
      tail_layer = 7U;
    }
  } else if (is_vad) {
    body_layer = 1U;
    if ((b.pack_flags & kPackFlagVadTail) != 0U) {
      const uint32_t t_step = static_cast<uint32_t>(vc.va_t * 1.40f) & 3U;
      tail_layer = kTailPendulum[t_step];
    }
  } else if (is_speak) {
    body_layer = 0U;
    if (blinking) blink_layer = 3U;
    if (vc.syl_smooth > 0.54f) mouth_layer = 5U;       // mouth_ah
    else if (vc.syl_smooth > 0.28f) mouth_layer = 4U;  // mouth_oh
    const uint32_t t_step = static_cast<uint32_t>(vc.va_t * 2.65f) & 3U;
    tail_layer = kTailPendulum[t_step];
  } else {
    // Listening (Idle): calm breathing, slow tail sway, periodic blinks
    body_layer = 0U;
    if (blinking) blink_layer = 3U;
    const uint32_t t_step = static_cast<uint32_t>(vc.va_t * 0.95f) & 3U;
    tail_layer = kTailPendulum[t_step];
  }

  // Update theme palette & spotlight LUT (single-mapped)
  update_palette_for_theme(b, vc.theme_primary);
  const float spot_gain_f = is_speak ? (0.62f + 0.14f * vc.syl_smooth)
                                     : (is_vad ? 0.66f : (is_think ? 0.54f : 0.56f));
  // Quantize spotlight gain to coarse steps (Q4) so static idle frames reuse sprite_hw
  const uint32_t spot_gain_q8 = (static_cast<uint32_t>(std::clamp(spot_gain_f * 256.0f, 32.0f, 224.0f)) & 0xF0U);
  update_spotlight_lut(b, vc.theme_primary, spot_gain_q8);

  const uint32_t comp_key = static_cast<uint32_t>(body_layer) |
                            (static_cast<uint32_t>(blink_layer) << 8) |
                            (static_cast<uint32_t>(mouth_layer) << 16) |
                            (static_cast<uint32_t>(tail_layer) << 24);
  if (b.cached_comp_key != comp_key) {
    std::memset(b.comp_idx, 0, static_cast<size_t>(b.cw) * static_cast<size_t>(b.ch));
    bool ok = apply_rle6_layer(b, body_layer);
    if (ok && blink_layer != 0xFFU) ok = apply_rle6_layer(b, blink_layer);
    if (ok && mouth_layer != 0xFFU) ok = apply_rle6_layer(b, mouth_layer);
    if (ok && tail_layer != 0xFFU) ok = apply_rle6_layer(b, tail_layer);
    if (!ok) {
      b.cached_comp_key = 0xFFFFFFFFU;
      b.sprite_valid = false;
      return false;
    }
    b.cached_comp_key = comp_key;
    b.sprite_valid = false;
  }

  if (!b.sprite_valid) {
    rebuild_sprite_hw(b);
  }

  // Target size snapped to exact Q4 PPA step (cw / 16 = 15 px for 240x240)
  const int step = std::max<int>(1, static_cast<int>(b.cw) / 16);
  const int max_side = (SCREEN_MIN_DIM / step) * step;
  if (max_side < step) return false;
  const float scale_frac = is_vad ? 0.89f : 0.86f;
  const int raw_side = static_cast<int>(static_cast<float>(SCREEN_MIN_DIM) * scale_frac + 0.5f);
  const int dst_side = std::clamp<int>(((raw_side + (step >> 1)) / step) * step, step, max_side);

  float bob_f = 0.0f;
  if (is_speak) {
    bob_f = -vc.syl_smooth * static_cast<float>(SCREEN_MIN_DIM) * 0.010f;
  } else if (is_vad) {
    bob_f = -(0.5f + 0.5f * fast_sin(vc.va_t * 3.0f)) * static_cast<float>(SCREEN_MIN_DIM) * 0.008f;
  } else {
    bob_f = -fast_sin(vc.va_t * (is_think ? 1.5f : 2.0f)) * static_cast<float>(SCREEN_MIN_DIM) * 0.004f;
  }

  const int dst_x0 = std::clamp<int>(vc.cx - (dst_side >> 1), 0, SCREEN_W - dst_side);
  const int dst_y0 = std::clamp<int>(vc.cy - (dst_side >> 1) + static_cast<int>(bob_f + (bob_f >= 0.0f ? 0.5f : -0.5f)),
                                     0, SCREEN_H - dst_side);
  blit_sprite_scaled(it, b.sprite_hw, static_cast<int>(b.cw), static_cast<int>(b.ch),
                     dst_x0, dst_y0, dst_side, dst_side);
  return true;
}

// ==============================================================================
// Profile 8: "Jazzy" (LPK2 64-Color Modular Cel-Sprite Cat · Dynamic Theme Collar)
// ==============================================================================
bool render_va_jazzy(Rgb565Surface &it, const VaRenderCtx &vc) {
  const auto &vs = latter_core::runtime_state().voice;
  return render_va_character_pack(it, vc, vs.dynamic_lpk2_data,
                                  static_cast<size_t>(vs.dynamic_lpk2_len));
}

bool validate_and_decode_lpk2_pack(const uint8_t *pack_bytes, size_t pack_len,
                                   bool apply_all_layers) noexcept {
  auto &b = va_char_buffers();
  if (!ensure_lpk2_loaded(b, pack_bytes, pack_len)) return false;
  if (!apply_all_layers) return true;
  std::memset(b.comp_idx, 0, static_cast<size_t>(b.cw) * static_cast<size_t>(b.ch));
  for (uint8_t li = 0U; li < b.layer_count; ++li) {
    if (!apply_rle6_layer(b, li)) {
      b.cached_comp_key = 0xFFFFFFFFU;
      b.sprite_valid = false;
      return false;
    }
  }
  return true;
}

}  // namespace latter_ui::va_detail
