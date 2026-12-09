#include "ui_compositor.h"
#include "ui_gfx.h"
#include "ui_pages.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace latter_ui {
using namespace latter_core;

// ==============================================================================
// Modernized Screensaver Engine (components/latter_ui/screensaver_fx.cpp)
// 10 canonical styles:
//   Clock Face (Unified 8-Face Engine + D-063 Bedtime), Photo Frame,
//   Aurora, Starfield, Digital Rain, Fireworks,
//   Bioluminescent Reef, Orbital Orrery, Prism Silk, Rain on Glass.
//
// Hardware-aware:
//   - Shared 64-byte-aligned PSRAM coarse field buffer upscaled via ESP32-P4 2D PPA
//     (fast integer Q16 bilinear fallback on S3/host), evicted on demand & freed on wake.
//   - Bayer 4x4 ordered dithering for banding-free RGB565 dark gradients.
//   - Organic geometry auto-scaling across all 9 panel shapes (round/portrait/square/wide).
// ==============================================================================

namespace {

#if defined(__GNUC__) || defined(__clang__)
#define LATTER_SS_NOINLINE __attribute__((noinline))
#else
#define LATTER_SS_NOINLINE
#endif

// 16-multiple coarse field resolution -> exact Q4 scale factors for P4 2D PPA.
constexpr int kSsFieldW = (LATTER_PSRAM_MB >= 16 && SCREEN_W >= 600) ? 160 : 96;
constexpr int kSsFieldH = (LATTER_PSRAM_MB >= 16 && SCREEN_H >= 600) ? 120 : 72;

struct SsHeavyBuffers {
  uint16_t *field_hw{nullptr};     // 64-byte aligned kSsFieldW * kSsFieldH hardware RGB565
  float *aurora_cols{nullptr};     // 6 * kSsFieldW floats (ridge1..3, ray_col1..2, mountain_y)
  uint8_t *bilinear_rows{nullptr}; // 6 * kSsFieldW bytes (r/g/b top & bot for SW bilinear fallback)
};

SsHeavyBuffers &ss_heavy_buffers() noexcept {
  static SsHeavyBuffers b{};
  return b;
}

uint16_t *acquire_ss_field_buf() noexcept {
  auto &b = ss_heavy_buffers();
  if (b.field_hw == nullptr) {
    constexpr size_t kCells = static_cast<size_t>(kSsFieldW) * static_cast<size_t>(kSsFieldH);
    b.field_hw = static_cast<uint16_t *>(ui_psram_aligned_calloc(kCells, sizeof(uint16_t)));
  }
  return b.field_hw;
}

float *acquire_ss_aurora_cols() noexcept {
  auto &b = ss_heavy_buffers();
  if (b.aurora_cols == nullptr) {
    b.aurora_cols = static_cast<float *>(
        ui_psram_calloc(6U * static_cast<size_t>(kSsFieldW), sizeof(float)));
  }
  return b.aurora_cols;
}

uint8_t *acquire_ss_bilinear_rows() noexcept {
  auto &b = ss_heavy_buffers();
  if (b.bilinear_rows == nullptr) {
    b.bilinear_rows = static_cast<uint8_t *>(
        ui_psram_calloc(6U * static_cast<size_t>(kSsFieldW), sizeof(uint8_t)));
  }
  return b.bilinear_rows;
}

struct SsPsramEvictorRegistrar {
  SsPsramEvictorRegistrar() noexcept {
    register_psram_cache_evictor(&release_screensaver_heavy_buffers, true);
  }
};
const SsPsramEvictorRegistrar kSsPsramEvictorRegistrar{};

inline uint32_t ss_hash_u32(uint32_t x) noexcept {
  x ^= x >> 16;
  x *= 0x7FEB352DU;
  x ^= x >> 15;
  x *= 0x846CA68BU;
  x ^= x >> 16;
  return x;
}

inline float ss_hash_f01(uint32_t x) noexcept {
  return static_cast<float>(ss_hash_u32(x) & 0xFFFFU) * (1.0f / 65535.0f);
}

// 256-entry exp(-x) LUT for x in [0..8] — ~8x faster than libc expf() in coarse field loops.
inline const float *ss_exp_neg_lut() noexcept {
  static float lut[256]{};
  static bool ready = false;
  if (!ready) {
    for (int i = 0; i < 256; ++i) {
      lut[i] = std::exp(-static_cast<float>(i) * (8.0f / 255.0f));
    }
    ready = true;
  }
  return lut;
}

inline float ss_fast_exp_neg(const float *lut, float x) noexcept {
  if (!(x > 0.0f)) return 1.0f;
  if (x >= 8.0f) return 0.0f;
  const int idx = std::clamp<int>(static_cast<int>(x * (255.0f / 8.0f) + 0.5f), 0, 255);
  return lut[idx];
}

inline uint16_t encode_dithered_hw_rgb565(float r_f, float g_f, float b_f, int gx, int gy) noexcept {
  const uint32_t r88 = static_cast<uint32_t>(std::clamp<float>(r_f, 0.0f, 255.0f) * 256.0f);
  const uint32_t g88 = static_cast<uint32_t>(std::clamp<float>(g_f, 0.0f, 255.0f) * 256.0f);
  const uint32_t b88 = static_cast<uint32_t>(std::clamp<float>(b_f, 0.0f, 255.0f) * 256.0f);
  uint32_t mr = r88, mg = g88, mb = b88;
  map_panel_color_q88(mr, mg, mb);
  const int t = kBayer4[gy & 3][gx & 3];
  return encode_hw_rgb565_raw(dither_rgb565(mr, mg, mb, t));
}

// Fast integer Q8 bilinear RGB565 upscaler for S3 / host / partial bands (zero blocky cells,
// PSRAM row scratch kept off the 8 KB loopTask stack).
LATTER_SS_NOINLINE void blit_ss_field_sw_bilinear(uint16_t *fb, const uint16_t *src, int fw, int fh) noexcept {
  const int y0 = clip_y0();
  const int y1 = clip_y1();
  uint8_t *const rows = (fw <= kSsFieldW) ? acquire_ss_bilinear_rows() : nullptr;
  if (rows == nullptr) {
    // OOM / oversize safe nearest-neighbor fallback
    for (int y = y0; y <= y1; ++y) {
      const int sy = std::clamp<int>((y * fh) / SCREEN_H, 0, fh - 1);
      const uint16_t *const srow = src + static_cast<size_t>(sy) * static_cast<size_t>(fw);
      uint16_t *const drow = fb + static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
      for (int x = 0; x < SCREEN_W; ++x) {
        const int sx = std::clamp<int>((x * fw) / SCREEN_W, 0, fw - 1);
        drow[x] = srow[sx];
      }
    }
    return;
  }

  uint8_t *const r_top = rows + static_cast<size_t>(0) * static_cast<size_t>(kSsFieldW);
  uint8_t *const g_top = rows + static_cast<size_t>(1) * static_cast<size_t>(kSsFieldW);
  uint8_t *const b_top = rows + static_cast<size_t>(2) * static_cast<size_t>(kSsFieldW);
  uint8_t *const r_bot = rows + static_cast<size_t>(3) * static_cast<size_t>(kSsFieldW);
  uint8_t *const g_bot = rows + static_cast<size_t>(4) * static_cast<size_t>(kSsFieldW);
  uint8_t *const b_bot = rows + static_cast<size_t>(5) * static_cast<size_t>(kSsFieldW);

  const uint32_t x_step = (SCREEN_W > 1)
                              ? ((static_cast<uint32_t>(fw - 1) << 16) / static_cast<uint32_t>(SCREEN_W - 1))
                              : 0U;
  const uint32_t y_step = (SCREEN_H > 1)
                              ? ((static_cast<uint32_t>(fh - 1) << 16) / static_cast<uint32_t>(SCREEN_H - 1))
                              : 0U;
  int cached_sy = -1;

  for (int y = y0; y <= y1; ++y) {
    const uint32_t uy = static_cast<uint32_t>(y) * y_step;
    const int sy0 = std::min<int>(fh - 1, static_cast<int>(uy >> 16));
    const int sy1 = std::min<int>(fh - 1, sy0 + 1);
    const uint32_t fy = (uy >> 8) & 0xFFU;
    const uint32_t ify = 256U - fy;

    if (sy0 != cached_sy) {
      cached_sy = sy0;
      const uint16_t *sr0 = src + static_cast<size_t>(sy0) * static_cast<size_t>(fw);
      const uint16_t *sr1 = src + static_cast<size_t>(sy1) * static_cast<size_t>(fw);
      for (int gx = 0; gx < fw; ++gx) {
        const uint16_t p0 = decode_hw_rgb565_raw(sr0[gx]);
        const uint16_t p1 = decode_hw_rgb565_raw(sr1[gx]);
        r_top[gx] = static_cast<uint8_t>((p0 >> 11) & 0x1FU);
        g_top[gx] = static_cast<uint8_t>((p0 >> 5) & 0x3FU);
        b_top[gx] = static_cast<uint8_t>(p0 & 0x1FU);
        r_bot[gx] = static_cast<uint8_t>((p1 >> 11) & 0x1FU);
        g_bot[gx] = static_cast<uint8_t>((p1 >> 5) & 0x3FU);
        b_bot[gx] = static_cast<uint8_t>(p1 & 0x1FU);
      }
    }

    uint16_t *drow = fb + static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
    uint32_t ux = 0U;
    for (int x = 0; x < SCREEN_W; ++x) {
      const int sx0 = std::min<int>(fw - 1, static_cast<int>(ux >> 16));
      const int sx1 = std::min<int>(fw - 1, sx0 + 1);
      const uint32_t fx = (ux >> 8) & 0xFFU;
      const uint32_t ifx = 256U - fx;

      const uint32_t rt = (static_cast<uint32_t>(r_top[sx0]) * ifx + static_cast<uint32_t>(r_top[sx1]) * fx) >> 8;
      const uint32_t rb = (static_cast<uint32_t>(r_bot[sx0]) * ifx + static_cast<uint32_t>(r_bot[sx1]) * fx) >> 8;
      const uint32_t r5 = (rt * ify + rb * fy + 128U) >> 8;

      const uint32_t gt = (static_cast<uint32_t>(g_top[sx0]) * ifx + static_cast<uint32_t>(g_top[sx1]) * fx) >> 8;
      const uint32_t gb = (static_cast<uint32_t>(g_bot[sx0]) * ifx + static_cast<uint32_t>(g_bot[sx1]) * fx) >> 8;
      const uint32_t g6 = (gt * ify + gb * fy + 128U) >> 8;

      const uint32_t bt = (static_cast<uint32_t>(b_top[sx0]) * ifx + static_cast<uint32_t>(b_top[sx1]) * fx) >> 8;
      const uint32_t bb = (static_cast<uint32_t>(b_bot[sx0]) * ifx + static_cast<uint32_t>(b_bot[sx1]) * fx) >> 8;
      const uint32_t b5 = (bt * ify + bb * fy + 128U) >> 8;

      const uint16_t raw = static_cast<uint16_t>(((r5 & 0x1FU) << 11) | ((g6 & 0x3FU) << 5) | (b5 & 0x1FU));
      drow[x] = encode_hw_rgb565_raw(raw);
      ux += x_step;
    }
  }
}

// Blits full-screen coarse RGB565 field buffer using ESP32-P4 2D PPA hardware bilinear scale
// (or fast integer Q8 bilinear RGB565 upscaler on ESP32-S3 / host). Calls frame_base_skip() when
// overwriting the full framebuffer directly.
void blit_ss_field_fullscreen(Rgb565Surface &it, const uint16_t *src, int fw, int fh) noexcept {
  uint16_t *fb = active_frame_buf16();
  if (fb == nullptr) {
    frame_base(it, UiColor(0, 0, 0));
    const int y0 = clip_y0();
    const int y1 = clip_y1();
    for (int y = y0; y <= y1; ++y) {
      const int sy = std::clamp<int>((y * fh) / SCREEN_H, 0, fh - 1);
      const uint16_t *srow = src + static_cast<size_t>(sy) * static_cast<size_t>(fw);
      for (int x = 0; x < SCREEN_W; ++x) {
        const int sx = std::clamp<int>((x * fw) / SCREEN_W, 0, fw - 1);
        const uint16_t raw = decode_hw_rgb565_raw(srow[sx]);
        const uint8_t r = static_cast<uint8_t>(((raw >> 11) & 0x1FU) << 3);
        const uint8_t g = static_cast<uint8_t>(((raw >> 5) & 0x3FU) << 2);
        const uint8_t b = static_cast<uint8_t>((raw & 0x1FU) << 3);
        fast_pixel(it, x, y, UiColor(r, g, b));
      }
    }
    return;
  }

  frame_base_skip();
  if constexpr (LATTER_CHIP_P4 != 0) {
    if (clip_y0() == 0 && clip_y1() == SCREEN_H - 1) {
      if (ppa_srm_scale_rgb565(fb, SCREEN_W, 0, 0, SCREEN_W, SCREEN_H,
                               src, fw, fh, 0, 0, fw, fh, true)) {
        return;
      }
    }
  }

  blit_ss_field_sw_bilinear(fb, src, fw, fh);
}

inline int safe_margin_x_at(int y, int extra_pad = 12) noexcept {
  return bezel_x_inset_for(y, SCREEN_W, SCREEN_H, LATTER_CORNER_R, LATTER_ROUND_DISPLAY) + extra_pad;
}

// ==============================================================================
// 1. AURORA — Balanced 3-color (cyan-blue, emerald, alive purple) volumetric
//    curtains with soft upward radiating light shafts + polar stars + alpine ridge
// ==============================================================================
LATTER_SS_NOINLINE void render_screensaver_aurora(Rgb565Surface &it, uint32_t now_ms) {
  uint16_t *field = acquire_ss_field_buf();
  float *cols = acquire_ss_aurora_cols();
  if (field == nullptr || cols == nullptr) {
    frame_base(it, UiColor(3, 6, 14));
    return;
  }

  const float t = static_cast<float>(now_ms) * 0.001f;
  // Balanced slow 3-color ebb-and-flow so emerald, light cyan-blue, and violet-purple all shine
  const float w_emerald = 0.54f + 0.34f * std::sin(t * 0.19f + 0.3f);
  const float w_cyan    = 0.56f + 0.36f * std::sin(t * 0.23f + 2.3f);
  const float w_purple  = 0.58f + 0.38f * std::sin(t * 0.17f + 4.3f);
  const float inv_wsum  = 1.0f / (w_emerald + w_cyan + w_purple);
  const float n_em = w_emerald * inv_wsum * 1.65f;
  const float n_cy = w_cyan * inv_wsum * 1.65f;
  const float n_pu = w_purple * inv_wsum * 1.75f;

  // Precompute per-column curtain waves & alpine horizon height in PSRAM scratch (0 stack bytes)
  float *const ridge1     = cols + static_cast<size_t>(0) * static_cast<size_t>(kSsFieldW);
  float *const ridge2     = cols + static_cast<size_t>(1) * static_cast<size_t>(kSsFieldW);
  float *const ridge3     = cols + static_cast<size_t>(2) * static_cast<size_t>(kSsFieldW);
  float *const ray_col1   = cols + static_cast<size_t>(3) * static_cast<size_t>(kSsFieldW);
  float *const ray_col2   = cols + static_cast<size_t>(4) * static_cast<size_t>(kSsFieldW);
  float *const mountain_y = cols + static_cast<size_t>(5) * static_cast<size_t>(kSsFieldW);

  for (int gx = 0; gx < kSsFieldW; ++gx) {
    const float u = static_cast<float>(gx) / static_cast<float>(kSsFieldW - 1);
    const float x = u * 2.0f - 1.0f;

    ridge1[gx] = 0.44f + 0.11f * std::sin(x * 2.6f + t * 0.34f) +
                 0.06f * std::cos(x * 4.9f - t * 0.22f);
    ridge2[gx] = 0.34f + 0.10f * std::sin(x * 3.1f - t * 0.27f + 1.4f) +
                 0.05f * std::sin(x * 5.7f + t * 0.31f);
    ridge3[gx] = 0.27f + 0.08f * std::cos(x * 2.2f + t * 0.18f + 2.6f) +
                 0.04f * std::sin(x * 6.4f - t * 0.19f);

    // Goldilocks softly radiating vertical light shafts over continuous floor (0.48..1.16)
    const float sh1 = 0.5f + 0.5f * std::sin(x * 7.8f + t * 0.42f + std::sin(x * 2.4f - t * 0.18f) * 1.4f);
    const float sh2 = 0.5f + 0.5f * std::sin(x * 11.4f - t * 0.35f + 1.7f);
    ray_col1[gx] = 0.48f + 0.48f * sh1 + 0.20f * sh2;

    const float sh3 = 0.5f + 0.5f * std::sin(x * 6.6f - t * 0.29f + 0.9f);
    const float sh4 = 0.5f + 0.5f * std::cos(x * 10.2f + t * 0.24f);
    ray_col2[gx] = 0.50f + 0.44f * sh3 + 0.20f * sh4;

    // Gentle distant alpine horizon along bottom 16%
    mountain_y[gx] = 0.85f + 0.055f * std::sin(x * 2.9f + 0.7f) +
                     0.028f * std::cos(x * 7.1f - 0.4f) +
                     0.014f * std::sin(x * 14.3f + 1.2f);
  }

  const float *exp_lut = ss_exp_neg_lut();
  for (int gy = 0; gy < kSsFieldH; ++gy) {
    const float v = static_cast<float>(gy) / static_cast<float>(kSsFieldH - 1);
    // Deep arctic midnight gradient
    const float sky_r = 2.0f + 6.0f * (1.0f - v) * 0.4f + 4.0f * v;
    const float sky_g = 5.0f + 10.0f * v;
    const float sky_b = 14.0f + 22.0f * (1.0f - v * 0.65f);
    uint16_t *row = field + static_cast<size_t>(gy) * static_cast<size_t>(kSsFieldW);

    for (int gx = 0; gx < kSsFieldW; ++gx) {
      if (v >= mountain_y[gx]) {
        // Dark alpine silhouette with subtle cool horizon rim
        const float depth = std::clamp<float>((v - mountain_y[gx]) * 9.0f, 0.0f, 1.0f);
        const float mr = 4.0f - 2.0f * depth;
        const float mg = 8.0f - 5.0f * depth;
        const float mb = 14.0f - 9.0f * depth;
        row[gx] = encode_dithered_hw_rgb565(mr, mg, mb, gx, gy);
        continue;
      }

      // Curtain 1 (primary luminous ribbon, upward radiating tail)
      const float d1 = v - ridge1[gx];
      const float env1 = (d1 < 0.0f)
                             ? ss_fast_exp_neg(exp_lut, (d1 * d1) * 14.5f)
                             : ss_fast_exp_neg(exp_lut, (d1 * d1) * 76.0f);
      const float i1 = env1 * ray_col1[gx] * 0.82f;

      // Curtain 2 (overlapping mid-high veil)
      const float d2 = v - ridge2[gx];
      const float env2 = (d2 < 0.0f)
                             ? ss_fast_exp_neg(exp_lut, (d2 * d2) * 12.0f)
                             : ss_fast_exp_neg(exp_lut, (d2 * d2) * 58.0f);
      const float i2 = env2 * ray_col2[gx] * 0.68f;

      // Curtain 3 (subtle high violet-cyan upper crown)
      const float d3 = v - ridge3[gx];
      const float env3 = (d3 < 0.0f)
                             ? ss_fast_exp_neg(exp_lut, (d3 * d3) * 10.0f)
                             : ss_fast_exp_neg(exp_lut, (d3 * d3) * 44.0f);
      const float i3 = env3 * (0.55f + 0.45f * ray_col2[gx]) * 0.48f;

      const float u = static_cast<float>(gx) / static_cast<float>(kSsFieldW - 1);
      // Altitude + spatial drift color blend across cyan-blue, emerald, and alive violet-purple
      const float h_mix = std::clamp<float>((ridge1[gx] - v) * 2.6f + 0.25f * fast_sin(u * 4.2f + t * 0.21f), 0.0f, 1.0f);

      const float c1_r = (18.0f * n_em + 32.0f * n_cy + 148.0f * h_mix * n_pu) * i1;
      const float c1_g = (224.0f * n_em + 216.0f * n_cy + 70.0f * h_mix * n_pu) * i1;
      const float c1_b = (124.0f * n_em + 245.0f * n_cy + 230.0f * h_mix * n_pu) * i1;

      const float c2_r = (36.0f * n_cy + 166.0f * n_pu + 16.0f * n_em) * i2;
      const float c2_g = (196.0f * n_cy + 78.0f * n_pu + 188.0f * n_em) * i2;
      const float c2_b = (242.0f * n_cy + 248.0f * n_pu + 128.0f * n_em) * i2;

      const float c3_r = (176.0f * n_pu + 46.0f * n_cy) * i3;
      const float c3_g = (68.0f * n_pu + 184.0f * n_cy) * i3;
      const float c3_b = (252.0f * n_pu + 236.0f * n_cy) * i3;

      const float r = std::min<float>(255.0f, sky_r + (c1_r + c2_r + c3_r) * 0.72f);
      const float g = std::min<float>(255.0f, sky_g + (c1_g + c2_g + c3_g) * 0.72f);
      const float b = std::min<float>(255.0f, sky_b + (c1_b + c2_b + c3_b) * 0.72f);
      row[gx] = encode_dithered_hw_rgb565(r, g, b, gx, gy);
    }
  }

  blit_ss_field_fullscreen(it, field, kSsFieldW, kSsFieldH);

  // Subtle twinkling polar stars in the upper 74% sky
  const int star_cnt = std::clamp<int>((SCREEN_W * SCREEN_H) / 7000, 26, 72);
  for (int i = 0; i < star_cnt; ++i) {
    const uint32_t h1 = ss_hash_u32(0xA101U + static_cast<uint32_t>(i) * 73U);
    const int sx = static_cast<int>(h1 % static_cast<uint32_t>(SCREEN_W));
    const int sy = static_cast<int>((h1 >> 16) % static_cast<uint32_t>((SCREEN_H * 72) / 100));
    const int inset = safe_margin_x_at(sy, 4);
    if (sx < inset || sx >= SCREEN_W - inset) continue;
    const float tw = 0.45f + 0.55f * std::sin(t * (1.2f + ss_hash_f01(h1 ^ 0x55U) * 1.8f) + static_cast<float>(i));
    const int a = static_cast<int>(tw * 165.0f);
    fast_pixel_blend(it, sx, sy, UiColor(220, 234, 252), a);
  }
}

// ==============================================================================
// 2. STARFIELD — Restrained silver-white / slate-gray / subtle ice-blue warp
//    with area-scaled star count (135..260) and brisk plugged-in drift
// ==============================================================================
LATTER_SS_NOINLINE void render_screensaver_starfield(Rgb565Surface &it, int cx, int cy,
                                  uint32_t now_ms, bool plugged_in) {
  frame_base(it, UiColor(2, 3, 6));
  const int area_k = (SCREEN_W * SCREEN_H) / 1000;
  const int count = std::clamp<int>(125 + (area_k / 8), 135, 260);
  const float speed = plugged_in ? 0.48f : 0.24f;
  const float t = static_cast<float>(now_ms) * 0.001f * speed;
  const float focal = static_cast<float>(std::max(SCREEN_W, SCREEN_H)) * 0.56f;

  for (int i = 0; i < count; ++i) {
    const uint32_t seed = 0x57A400U + static_cast<uint32_t>(i) * 2654435761U;
    const float sx0 = (ss_hash_f01(seed) * 2.0f - 1.0f) * 1.38f;
    const float sy0 = (ss_hash_f01(seed ^ 0x9E37U) * 2.0f - 1.0f) * 1.38f;
    const float z0  = ss_hash_f01(seed ^ 0x3C6EF3U);

    float z = 1.0f - std::fmod(z0 + t * (0.28f + 0.22f * ss_hash_f01(seed ^ 0x77U)), 1.0f);
    if (z < 0.04f) z = 0.04f;
    const float z_prev = std::min<float>(1.0f, z + (plugged_in ? 0.036f : 0.022f));

    const float px = static_cast<float>(cx) + (sx0 / z) * focal;
    const float py = static_cast<float>(cy) + (sy0 / z) * focal;
    if (px < -4.0f || px >= static_cast<float>(SCREEN_W + 4) ||
        py < -4.0f || py >= static_cast<float>(SCREEN_H + 4)) {
      continue;
    }
    const float qx = static_cast<float>(cx) + (sx0 / z_prev) * focal;
    const float qy = static_cast<float>(cy) + (sy0 / z_prev) * focal;

    const float near = std::clamp<float>(1.0f - z, 0.0f, 1.0f);
    const float bright = near * near;

    // Restrained palette: silver-white, slate-gray, and subtle ice-blue (no warm rainbow colors)
    const uint32_t tint = seed & 7U;
    uint8_t cr = 228, cg = 234, cb = 242;
    if (tint < 3U) {
      cr = 180; cg = 208; cb = 246;  // subtle ice-blue
    } else if (tint < 5U) {
      cr = 176; cg = 186; cb = 200;  // cool slate-gray
    }

    const int head_a = std::clamp<int>(static_cast<int>(58.0f + 197.0f * bright), 40, 255);
    const int tail_a = std::clamp<int>(static_cast<int>(24.0f + 110.0f * bright), 18, 136);
    const UiColor head_c(cr, cg, cb);

    if (near > 0.25f) {
      ui::draw_aa_line(it, qx, qy, px, py, std::max(1.0f, 1.0f + 1.2f * bright), head_c, tail_a);
    }
    const float rad = 0.85f + 1.35f * bright;
    if (rad > 1.2f) {
      ui::draw_aa_disc(it, px, py, rad, head_c, head_a);
    } else {
      fast_pixel_blend(it, static_cast<int>(px), static_cast<int>(py), head_c, head_a);
    }
  }
}

// ==============================================================================
// 3. DIGITAL RAIN — Classic Matrix phosphor cascades with pure bright white
//    leading digit/glyph (NO enclosing circle!) and organic bezel-safe columns
// ==============================================================================
LATTER_SS_NOINLINE void render_screensaver_digital_rain(Rgb565Surface &it, const UiFrameContext &ctx,
                                     uint32_t now_ms) {
  frame_base(it, UiColor(1, 5, 2));
  static constexpr const char kGlyphs[] = "0123456789ABCDEFZXYK7391582460";
  constexpr uint32_t kGlyphCount = sizeof(kGlyphs) - 1U;

  const UiFontView font = (ctx.font_micro != nullptr) ? ctx.font_micro : ctx.font_small;
  const int cell_w = std::max(13, dp_px(17));
  const int cell_h = std::max(15, dp_px(19));
  const int cols = std::clamp<int>(SCREEN_W / cell_w, 12, 80);
  const int rows = std::max(8, SCREEN_H / cell_h + 2);
  const int x_off = (SCREEN_W - cols * cell_w) / 2 + cell_w / 2;
  const float t = static_cast<float>(now_ms) * 0.001f;

  for (int c = 0; c < cols; ++c) {
    const uint32_t h = ss_hash_u32(0xD16100U + static_cast<uint32_t>(c) * 193U);
    const float speed = 4.2f + ss_hash_f01(h) * 6.4f;
    const int tail_len = 7 + static_cast<int>((h >> 8) % 10U);
    const int cycle = rows + tail_len + 6;
    const float phase = ss_hash_f01(h ^ 0x55AAU) * static_cast<float>(cycle);
    const int head_row = static_cast<int>(std::fmod(phase + t * speed, static_cast<float>(cycle))) - 2;
    const int px = x_off + c * cell_w;

    for (int k = 0; k < tail_len; ++k) {
      const int r = head_row - k;
      if (r < 0 || r >= rows) continue;
      const int py = r * cell_h + cell_h / 2;
      const int inset = safe_margin_x_at(py, 4);
      if (px < inset || px >= SCREEN_W - inset) continue;

      const uint32_t glyph_tick = (k == 0) ? (now_ms / 110U) : ((now_ms / 420U) + static_cast<uint32_t>(k));
      const char ch = kGlyphs[ss_hash_u32(h + static_cast<uint32_t>(r) * 31U + glyph_tick * 17U) % kGlyphCount];
      char s[2] = {ch, '\0'};

      if (k == 0) {
        // Pure luminous phosphor-white leading digit — NO enclosing circle!
        fast_print(it, px, py, font, UiColor(225, 255, 232), UiTextAlign::CENTER, s);
      } else {
        const float fade = std::clamp<float>(1.0f - static_cast<float>(k) / static_cast<float>(tail_len), 0.0f, 1.0f);
        const float f2 = fade * fade;
        const uint8_t cr = static_cast<uint8_t>(10.0f * f2);
        const uint8_t cg = static_cast<uint8_t>(26.0f + 208.0f * fade);
        const uint8_t cb = static_cast<uint8_t>(16.0f + 92.0f * f2);
        fast_print(it, px, py, font, UiColor(cr, cg, cb), UiTextAlign::CENTER, s);
      }
    }
  }
}

// ==============================================================================
// 4. FIREWORKS — Slowed 5400 ms cycle, organic bezel-safe spread (3..5 shells),
//    telephoto 3D projection, cohesive +-4.5% spherical Peony / Golden Willow /
//    3D Fibonacci Pistil (NO flat inner ring), wispy fading trails & glowing embers
// ==============================================================================
LATTER_SS_NOINLINE void render_screensaver_fireworks(Rgb565Surface &it, uint32_t now_ms) {
  frame_base(it, UiColor(3, 5, 11));

  static constexpr UiColor kPalettes[6][2] = {
      {UiColor(255, 198, 76),  UiColor(255, 118, 42)},   // Warm Gold -> Amber
      {UiColor(118, 224, 255), UiColor(64, 138, 255)},   // Ice Cyan -> Azure
      {UiColor(255, 124, 178), UiColor(204, 78, 255)},   // Rose -> Violet
      {UiColor(124, 255, 178), UiColor(42, 196, 146)},   // Mint -> Emerald
      {UiColor(255, 226, 132), UiColor(255, 168, 56)},   // Champagne Willow
      {UiColor(255, 144, 112), UiColor(255, 224, 112)},  // Coral -> Gold
  };

  constexpr uint32_t kCycleMs = 5400U;
  constexpr uint32_t kAscentMs = 1150U;
  constexpr uint32_t kBurstMs = 3650U;

  // Scale simultaneous shells organically to panel area (3 on compact, up to 5 on wide/large)
  const int shell_count = (SCREEN_W >= 900) ? 5 : ((SCREEN_W >= 600) ? 4 : 3);
  static constexpr uint32_t kStaggerMs[5] = {0U, 1520U, 3190U, 790U, 2440U};

  const float focal = canvas_f(820.0f);
  const float depth_z = canvas_f(860.0f);
  const float z_factor = 0.35f;
  const float grav_base = canvas_f(52.0f);
  const float grav_willow = canvas_f(84.0f);
  const float base_radius = std::min<float>(static_cast<float>(SCREEN_W), static_cast<float>(SCREEN_H)) * 0.255f;

  for (int s = 0; s < shell_count; ++s) {
    const uint32_t t_local = now_ms + kStaggerMs[s];
    const uint32_t cycle_idx = t_local / kCycleMs;
    const uint32_t phase_ms = t_local % kCycleMs;
    const uint32_t seed = ss_hash_u32(0xF14E00U + static_cast<uint32_t>(s) * 997U + cycle_idx * 7919U);

    // Organic bezel-safe apex position spread across full viewport
    const float ay_norm = 0.22f + 0.38f * ss_hash_f01(seed ^ 0x11U);
    const float apex_y = ay_norm * static_cast<float>(SCREEN_H);
    const int safe_x = safe_margin_x_at(static_cast<int>(apex_y), std::max(28, static_cast<int>(base_radius * 0.55f)));
    const int min_x = std::min(SCREEN_W / 2 - 10, safe_x);
    const int max_x = std::max(SCREEN_W / 2 + 10, SCREEN_W - safe_x);
    const float slot_t = (static_cast<float>(s) + 0.22f + 0.56f * ss_hash_f01(seed ^ 0x22U)) /
                         static_cast<float>(shell_count);
    const float apex_x = static_cast<float>(min_x) + slot_t * static_cast<float>(max_x - min_x);

    const int pal_idx = static_cast<int>(seed % 6U);
    const UiColor c_pri = kPalettes[pal_idx][0];
    const UiColor c_sec = kPalettes[pal_idx][1];
    const int shell_kind = static_cast<int>((seed >> 5) % 3U);  // 0=Peony, 1=Willow, 2=3D Pistil

    if (phase_ms < kAscentMs) {
      const float u = static_cast<float>(phase_ms) / static_cast<float>(kAscentMs);
      const float ease = 1.0f - (1.0f - u) * (1.0f - u);
      const float launch_x = apex_x + (ss_hash_f01(seed ^ 0x33U) - 0.5f) * static_cast<float>(SCREEN_W) * 0.08f;
      const float launch_y = static_cast<float>(SCREEN_H) * 0.94f;
      const float rx = launch_x + (apex_x - launch_x) * u;
      const float ry = launch_y + (apex_y - launch_y) * ease;
      const float tx = launch_x + (apex_x - launch_x) * std::max<float>(0.0f, u - 0.06f);
      const float ty = launch_y + (apex_y - launch_y) * std::max<float>(0.0f, ease - 0.08f);
      ui::draw_aa_line(it, tx, ty, rx, ry, 1.5f, UiColor(255, 206, 132), 110);
      ui::draw_aa_disc(it, rx, ry, 2.2f, UiColor(255, 240, 204), 220);
      continue;
    }

    const uint32_t b_ms = phase_ms - kAscentMs;
    if (b_ms >= kBurstMs) continue;
    const float bp = static_cast<float>(b_ms) / static_cast<float>(kBurstMs);
    const float fade = std::clamp<float>(1.0f - std::pow(bp, 1.65f), 0.0f, 1.0f);
    if (fade <= 0.02f) continue;

    // Brief warm core flash at ignition
    if (bp < 0.14f) {
      const float fl = (1.0f - bp / 0.14f);
      ui::draw_aa_disc(it, apex_x, apex_y, base_radius * (0.14f + 0.20f * bp),
                       c_pri, static_cast<int>(fl * 95.0f));
    }

    const float shell_r = base_radius * (0.86f + 0.28f * ss_hash_f01(seed ^ 0x44U));
    const float grav = (shell_kind == 1) ? grav_willow : grav_base;
    const float rot_y = ss_hash_f01(seed ^ 0x55U) * 6.283185f;
    const float rot_x = (ss_hash_f01(seed ^ 0x66U) - 0.5f) * 0.9f;
    const float cy_r = std::cos(rot_y), sy_r = std::sin(rot_y);
    const float cx_r = std::cos(rot_x), sx_r = std::sin(rot_x);

    auto draw_sphere_layer = [&](int n_stars, float r_mul, UiColor col_a, UiColor col_b,
                                 bool willow_dust, uint32_t layer_salt) {
      // Smooth exponential drag expansion (ball-cohesive)
      const float drag_k = (shell_kind == 1) ? 3.2f : 3.9f;
      const float exp_now = (1.0f - std::exp(-bp * drag_k)) / (1.0f - std::exp(-drag_k));
      const float bp_prev = std::max<float>(0.0f, bp - (willow_dust ? 0.068f : 0.052f));
      const float exp_prev = (1.0f - std::exp(-bp_prev * drag_k)) / (1.0f - std::exp(-drag_k));
      const float grav_now = grav * bp * bp;
      const float grav_prev = grav * bp_prev * bp_prev;

      constexpr float kGoldenAng = 2.39996323f;
      for (int k = 0; k < n_stars; ++k) {
        // Fibonacci 3D sphere distribution with cohesive +-4.5% radial variance
        const float y_u = 1.0f - (2.0f * (static_cast<float>(k) + 0.5f) / static_cast<float>(n_stars));
        const float rad_xz = std::sqrt(std::max<float>(0.0f, 1.0f - y_u * y_u));
        const float theta = kGoldenAng * static_cast<float>(k);
        float dx = rad_xz * std::cos(theta);
        float dy = y_u;
        float dz = rad_xz * std::sin(theta);

        // Rotate sphere in 3D
        const float rx1 = dx * cy_r + dz * sy_r;
        const float rz1 = -dx * sy_r + dz * cy_r;
        const float ry2 = dy * cx_r - rz1 * sx_r;
        const float rz2 = dy * sx_r + rz1 * cx_r;

        const uint32_t kh = ss_hash_u32(seed ^ layer_salt ^ (static_cast<uint32_t>(k) * 2654435761U));
        const float jitter = 0.955f + 0.090f * ss_hash_f01(kh);  // cohesive +-4.5%
        const float r_eff = shell_r * r_mul * jitter;

        const float z_now = depth_z + rz2 * r_eff * exp_now * z_factor;
        const float sc_now = focal / std::max<float>(120.0f, z_now);
        const float hx = apex_x + rx1 * r_eff * exp_now * sc_now;
        const float hy = apex_y + (ry2 * r_eff * exp_now + grav_now) * sc_now;

        const float z_prv = depth_z + rz2 * r_eff * exp_prev * z_factor;
        const float sc_prv = focal / std::max<float>(120.0f, z_prv);
        const float tx = apex_x + rx1 * r_eff * exp_prev * sc_prv;
        const float ty = apex_y + (ry2 * r_eff * exp_prev + grav_prev) * sc_prv;

        if (hx < -6.0f || hx >= static_cast<float>(SCREEN_W + 6) ||
            hy < -6.0f || hy >= static_cast<float>(SCREEN_H + 6)) {
          continue;
        }

        const float depth_dim = std::clamp<float>(0.68f + 0.32f * (-rz2), 0.45f, 1.0f);
        const float twinkle = (bp > 0.56f && (((kh ^ (phase_ms / 85U)) & 3U) == 0U)) ? 0.55f : 1.0f;
        const float a_mul = fade * depth_dim * twinkle;

        const UiColor star_col = ((k & 1) == 0) ? col_a : col_b;
        const float mx = (tx + hx) * 0.5f;
        const float my = (ty + hy) * 0.5f;

        // Faint wispy gradient trails (never heavy petal-like spokes)
        const int a_far = static_cast<int>(a_mul * 36.0f);
        const int a_mid = static_cast<int>(a_mul * 84.0f);
        if (a_far > 6) {
          ui::draw_aa_line(it, tx, ty, mx, my, 1.1f, star_col, a_far);
        }
        if (a_mid > 8) {
          ui::draw_aa_line(it, mx, my, hx, hy, 1.3f, star_col, a_mid);
        }

        // Detached glowing ember head
        const int a_head = std::clamp<int>(static_cast<int>(a_mul * 245.0f), 0, 255);
        const UiColor tip_c(
            static_cast<uint8_t>(std::min<int>(255, static_cast<int>(star_col.r) + 75)),
            static_cast<uint8_t>(std::min<int>(255, static_cast<int>(star_col.g) + 75)),
            static_cast<uint8_t>(std::min<int>(255, static_cast<int>(star_col.b) + 75)));
        const float head_r = (bp < 0.48f) ? (1.6f + 0.9f * sc_now) : 1.3f;
        ui::draw_aa_disc(it, hx, hy, head_r, tip_c, a_head);

        if (willow_dust && bp > 0.28f && (k % 2 == 0)) {
          const float dx_s = mx + (ss_hash_f01(kh ^ 0xAAU) - 0.5f) * 3.0f;
          const float dy_s = my + (ss_hash_f01(kh ^ 0xBBU) - 0.5f) * 3.0f;
          fast_pixel_blend(it, static_cast<int>(dx_s), static_cast<int>(dy_s),
                           UiColor(255, 220, 130), static_cast<int>(a_mul * 130.0f));
        }
      }
    };

    if (shell_kind == 0) {
      // Peony: cohesive 52-star 3D sphere
      draw_sphere_layer(52, 1.0f, c_pri, c_sec, false, 0x101U);
    } else if (shell_kind == 1) {
      // Golden Willow: 46 drooping champagne-gold trails with dust specks
      draw_sphere_layer(46, 1.05f, UiColor(255, 224, 132), UiColor(255, 174, 62), true, 0x202U);
    } else {
      // 3D Pistil: 44-star outer sphere + 16-star inner 3D Fibonacci core (0.46x) — NO flat ring
      const UiColor inner_col = kPalettes[(pal_idx + 2) % 6][0];
      draw_sphere_layer(44, 1.0f, c_pri, c_sec, false, 0x303U);
      draw_sphere_layer(16, 0.46f, inner_col, UiColor(255, 244, 210), false, 0x404U);
    }
  }
}

// ==============================================================================
// 5. BIOLUMINESCENT REEF — Deep abyssal caustics (PPA field) + glowing jellyfish
//    + drifting bioluminescent plankton motes
// ==============================================================================
LATTER_SS_NOINLINE void render_screensaver_reef(Rgb565Surface &it, uint32_t now_ms) {
  uint16_t *field = acquire_ss_field_buf();
  if (field == nullptr) {
    frame_base(it, UiColor(2, 10, 22));
    return;
  }

  const float t = static_cast<float>(now_ms) * 0.001f;
  const float *exp_lut = ss_exp_neg_lut();
  for (int gy = 0; gy < kSsFieldH; ++gy) {
    const float v = static_cast<float>(gy) / static_cast<float>(kSsFieldH - 1);
    uint16_t *row = field + static_cast<size_t>(gy) * static_cast<size_t>(kSsFieldW);
    const float depth_fade = ss_fast_exp_neg(exp_lut, v * 1.45f);
    const float reef_band = ss_fast_exp_neg(exp_lut, (v - 0.88f) * (v - 0.88f) * 20.25f);
    for (int gx = 0; gx < kSsFieldW; ++gx) {
      const float u = static_cast<float>(gx) / static_cast<float>(kSsFieldW - 1);
      // Shimmering underwater caustic light rays descending from surface
      const float w1 = fast_sin(u * 9.0f + v * 2.2f + t * 0.55f);
      const float w2 = fast_cos(u * 13.5f - v * 3.1f - t * 0.42f);
      const float cw = std::max<float>(0.0f, 0.5f + 0.25f * (w1 + w2));
      const float caustic = cw * cw * depth_fade;
      const float reef_glow = reef_band * (0.55f + 0.45f * fast_sin(u * 6.0f - t * 0.3f));

      const float r = 2.0f + 14.0f * caustic + 20.0f * reef_glow;
      const float g = 10.0f + 16.0f * (1.0f - v) + 82.0f * caustic + 68.0f * reef_glow;
      const float b = 22.0f + 34.0f * (1.0f - v) + 110.0f * caustic + 88.0f * reef_glow;
      row[gx] = encode_dithered_hw_rgb565(r, g, b, gx, gy);
    }
  }
  blit_ss_field_fullscreen(it, field, kSsFieldW, kSsFieldH);

  // Drifting bioluminescent jellyfish (3..4 scaled to viewport)
  const int j_cnt = (SCREEN_W >= 700) ? 4 : 3;
  static constexpr UiColor kJellyCol[4] = {
      UiColor(68, 242, 232),
      UiColor(156, 118, 255),
      UiColor(92, 210, 255),
      UiColor(255, 118, 212),
  };
  for (int j = 0; j < j_cnt; ++j) {
    const float phase = t * (0.42f + 0.12f * static_cast<float>(j)) + static_cast<float>(j) * 2.1f;
    const float jx = static_cast<float>(SCREEN_W) * (0.22f + 0.56f * (static_cast<float>(j) / static_cast<float>(std::max(1, j_cnt - 1)))) +
                     std::sin(phase * 0.65f) * static_cast<float>(SCREEN_W) * 0.08f;
    const float jy = static_cast<float>(SCREEN_H) * (0.34f + 0.18f * std::sin(phase * 0.48f + static_cast<float>(j)));
    const float pulse = 0.88f + 0.14f * std::sin(phase * 2.2f);
    const float bell_r = std::max<float>(14.0f, canvas_f(24.0f + 6.0f * static_cast<float>(j & 1))) * pulse;
    const UiColor jc = kJellyCol[j & 3];

    // Translucent luminous bell halo + dome
    ui::draw_aa_disc(it, jx, jy, bell_r * 1.45f, jc, 36);
    ui::draw_aa_disc(it, jx, jy, bell_r, jc, 96);
    ui::draw_aa_ring(it, jx, jy, bell_r, 1.8f, UiColor(220, 252, 255), 175);

    // Undulating bioluminescent tentacles
    for (int k = -2; k <= 2; ++k) {
      float px = jx + static_cast<float>(k) * bell_r * 0.34f;
      float py = jy + bell_r * 0.55f;
      for (int seg = 1; seg <= 4; ++seg) {
        const float nx = px + std::sin(phase * 2.4f + static_cast<float>(seg) * 0.9f + static_cast<float>(k)) * bell_r * 0.24f;
        const float ny = py + bell_r * 0.56f;
        ui::draw_aa_line(it, px, py, nx, ny, 1.4f, jc, 165 - seg * 30);
        px = nx;
        py = ny;
      }
    }
  }

  // Drifting glowing plankton motes
  const int motes = std::clamp<int>((SCREEN_W * SCREEN_H) / 5500, 32, 84);
  for (int i = 0; i < motes; ++i) {
    const uint32_t h = ss_hash_u32(0xBEEF00U + static_cast<uint32_t>(i) * 431U);
    const float mx = std::fmod(ss_hash_f01(h) + t * (0.015f + 0.02f * ss_hash_f01(h ^ 7U)), 1.0f) * static_cast<float>(SCREEN_W);
    const float my = std::fmod(ss_hash_f01(h ^ 0x33U) + 1.0f - std::fmod(t * (0.022f + 0.018f * ss_hash_f01(h ^ 9U)), 1.0f), 1.0f) * static_cast<float>(SCREEN_H);
    const float glow = 0.4f + 0.6f * std::sin(t * 2.1f + static_cast<float>(i));
    const UiColor mc = ((i & 3) == 0) ? UiColor(168, 134, 255) : UiColor(90, 248, 232);
    ui::draw_aa_disc(it, mx, my, 1.4f + 1.0f * glow, mc, static_cast<int>(glow * 185.0f));
  }
}

// ==============================================================================
// 6. ORBITAL ORRERY — Solar system kinetic timepiece with radiant sun, subtle
//    orbit ellipses, 6 orbiting planets (incl. ringed Saturn & Earth's moon)
// ==============================================================================
LATTER_SS_NOINLINE void render_screensaver_orrery(Rgb565Surface &it, int cx, int cy, uint32_t now_ms) {
  frame_base(it, UiColor(3, 4, 9));
  const float t = static_cast<float>(now_ms) * 0.001f;

  // Faint background stars
  const int bg_stars = std::clamp<int>((SCREEN_W * SCREEN_H) / 8000, 24, 68);
  for (int i = 0; i < bg_stars; ++i) {
    const uint32_t h = ss_hash_u32(0x04B100U + static_cast<uint32_t>(i) * 313U);
    const int sx = static_cast<int>(h % static_cast<uint32_t>(SCREEN_W));
    const int sy = static_cast<int>((h >> 16) % static_cast<uint32_t>(SCREEN_H));
    const float tw = 0.45f + 0.55f * std::sin(t * 1.1f + static_cast<float>(i));
    fast_pixel_blend(it, sx, sy, UiColor(195, 210, 235), static_cast<int>(tw * 125.0f));
  }

  const bool is_wide = (SCREEN_W * 100 >= SCREEN_H * 130);
  const float max_rx = is_wide ? (static_cast<float>(SCREEN_W) * 0.44f)
                               : (static_cast<float>(SCREEN_MIN_R) * 0.88f);
  const float max_ry = is_wide ? (static_cast<float>(SCREEN_H) * 0.40f)
                               : (static_cast<float>(SCREEN_MIN_R) * 0.88f);
  const float cxf = static_cast<float>(cx);
  const float cyf = static_cast<float>(cy);

  struct PlanetSpec {
    float orbit_frac;
    float speed;
    float phase0;
    float rad_f;
    UiColor col;
    bool has_ring;
    bool has_moon;
  };
  static constexpr PlanetSpec kPlanets[6] = {
      {0.22f, 0.72f, 0.4f,  3.2f, UiColor(192, 184, 174), false, false},  // Mercury
      {0.34f, 0.48f, 2.1f,  4.6f, UiColor(236, 198, 134), false, false},  // Venus
      {0.48f, 0.34f, 4.0f,  5.4f, UiColor(84, 178, 255),  false, true},   // Earth
      {0.62f, 0.24f, 1.2f,  4.4f, UiColor(232, 114, 78),  false, false},  // Mars
      {0.78f, 0.15f, 5.2f,  8.6f, UiColor(226, 176, 124), false, false},  // Jupiter
      {0.94f, 0.10f, 3.1f,  7.2f, UiColor(236, 212, 152), true,  false},  // Saturn
  };

  // Subtle orbital paths
  for (int i = 0; i < 6; ++i) {
    const float rx = max_rx * kPlanets[i].orbit_frac;
    const float ry = max_ry * kPlanets[i].orbit_frac;
    if (!is_wide) {
      ui::draw_aa_ring(it, cxf, cyf, rx, 1.0f, UiColor(34, 44, 62), 140);
    } else {
      constexpr int kSegs = 48;
      for (int s = 0; s < kSegs; ++s) {
        const float a0 = (static_cast<float>(s) / static_cast<float>(kSegs)) * 6.283185f;
        const float a1 = (static_cast<float>(s + 1) / static_cast<float>(kSegs)) * 6.283185f;
        ui::draw_aa_line(it,
                         cxf + rx * std::cos(a0), cyf + ry * std::sin(a0),
                         cxf + rx * std::cos(a1), cyf + ry * std::sin(a1),
                         1.0f, UiColor(34, 44, 62), 130);
      }
    }
  }

  // Radiant Sun with layered corona
  const float sun_r = std::max<float>(11.0f, std::min<float>(max_rx, max_ry) * 0.105f);
  const float pulse = 1.0f + 0.04f * std::sin(t * 2.1f);
  ui::draw_aa_disc(it, cxf, cyf, sun_r * 2.2f * pulse, UiColor(255, 138, 28), 38);
  ui::draw_aa_disc(it, cxf, cyf, sun_r * 1.45f * pulse, UiColor(255, 184, 52), 84);
  ui::draw_aa_disc(it, cxf, cyf, sun_r, UiColor(255, 224, 118), 255);
  ui::draw_aa_disc(it, cxf - sun_r * 0.18f, cyf - sun_r * 0.18f, sun_r * 0.56f, UiColor(255, 250, 212), 210);

  // Planets + wakes + moons/rings
  const float p_scale = std::clamp<float>(static_cast<float>(SCREEN_MIN_DIM) / 466.0f, 0.78f, 1.75f);
  for (int i = 0; i < 6; ++i) {
    const auto &pl = kPlanets[i];
    const float rx = max_rx * pl.orbit_frac;
    const float ry = max_ry * pl.orbit_frac;
    const float ang = pl.phase0 + t * pl.speed;
    const float px = cxf + rx * std::cos(ang);
    const float py = cyf + ry * std::sin(ang);
    const float pr = pl.rad_f * p_scale;

    // Subtle luminous orbital wake arc behind planet
    for (int w = 1; w <= 4; ++w) {
      const float wa0 = ang - static_cast<float>(w - 1) * 0.09f;
      const float wa1 = ang - static_cast<float>(w) * 0.09f;
      ui::draw_aa_line(it,
                       cxf + rx * std::cos(wa0), cyf + ry * std::sin(wa0),
                       cxf + rx * std::cos(wa1), cyf + ry * std::sin(wa1),
                       1.5f, pl.col, 130 - w * 26);
    }

    if (pl.has_ring) {
      ui::draw_aa_line(it, px - pr * 2.0f, py + pr * 0.55f, px + pr * 2.0f, py - pr * 0.55f,
                       std::max(1.8f, pr * 0.28f), UiColor(220, 198, 152), 185);
    }
    ui::draw_aa_disc(it, px, py, pr * 1.45f, pl.col, 48);
    ui::draw_aa_disc(it, px, py, pr, pl.col, 255);
    ui::draw_aa_disc(it, px - pr * 0.25f, py - pr * 0.25f, pr * 0.36f, UiColor(255, 255, 255), 115);

    if (pl.has_moon) {
      const float ma = t * 2.1f;
      const float mr = pr * 2.15f;
      ui::draw_aa_disc(it, px + mr * std::cos(ma), py + mr * std::sin(ma),
                       std::max(1.6f, pr * 0.32f), UiColor(216, 224, 236), 230);
    }
  }
}

// ==============================================================================
// 7. PRISM SILK — Flowing luminous iridescent silk interference ribbons (PPA field)
// ==============================================================================
LATTER_SS_NOINLINE void render_screensaver_prism_silk(Rgb565Surface &it, uint32_t now_ms) {
  uint16_t *field = acquire_ss_field_buf();
  if (field == nullptr) {
    frame_base(it, UiColor(6, 8, 18));
    return;
  }

  const float t = static_cast<float>(now_ms) * 0.001f;
  const float *exp_lut = ss_exp_neg_lut();
  for (int gy = 0; gy < kSsFieldH; ++gy) {
    const float v = static_cast<float>(gy) / static_cast<float>(kSsFieldH - 1) * 2.0f - 1.0f;
    const float wv = 0.35f * fast_cos(v * 2.9f - t * 0.27f);
    uint16_t *row = field + static_cast<size_t>(gy) * static_cast<size_t>(kSsFieldW);
    for (int gx = 0; gx < kSsFieldW; ++gx) {
      const float u = static_cast<float>(gx) / static_cast<float>(kSsFieldW - 1) * 2.0f - 1.0f;

      const float warp = 0.55f * fast_sin(u * 2.4f + t * 0.32f) + wv;
      const float s1 = fast_sin(v * 3.8f + u * 1.9f + warp * 2.1f + t * 0.44f);
      const float s2 = fast_sin(v * 5.2f - u * 2.3f - warp * 1.8f - t * 0.36f);
      const float s3 = fast_cos(u * 3.1f + v * 2.7f + warp * 1.4f + t * 0.29f);

      const float f1 = ss_fast_exp_neg(exp_lut, s1 * s1 * 5.2f);
      const float f2 = ss_fast_exp_neg(exp_lut, s2 * s2 * 6.0f);
      const float f3 = ss_fast_exp_neg(exp_lut, s3 * s3 * 4.5f);

      // Iridescent sapphire + electric cyan + rose-magenta + warm pearl sheen
      const float r = 6.0f + 46.0f * f1 + 216.0f * f2 + 168.0f * f3;
      const float g = 8.0f + 194.0f * f1 + 78.0f * f2 + 154.0f * f3;
      const float b = 18.0f + 242.0f * f1 + 214.0f * f2 + 210.0f * f3;
      row[gx] = encode_dithered_hw_rgb565(std::min<float>(255.0f, r * 0.84f),
                                         std::min<float>(255.0f, g * 0.84f),
                                         std::min<float>(255.0f, b * 0.86f), gx, gy);
    }
  }
  blit_ss_field_fullscreen(it, field, kSsFieldW, kSsFieldH);
}

// ==============================================================================
// 8. RAIN ON GLASS — Nocturnal city-bokeh windowpane (PPA field) + sliding
//    translucent glass droplets & luminous meniscus crescents
// ==============================================================================
LATTER_SS_NOINLINE void render_screensaver_rain_glass(Rgb565Surface &it, uint32_t now_ms) {
  uint16_t *field = acquire_ss_field_buf();
  if (field == nullptr) {
    frame_base(it, UiColor(6, 10, 18));
    return;
  }

  const float t = static_cast<float>(now_ms) * 0.001f;
  struct BokehOrb {
    float x;
    float y;
    float r;
    float cr;
    float cg;
    float cb;
  };
  const BokehOrb orbs[6] = {
      {0.20f + 0.02f * std::sin(t * 0.25f), 0.34f, 0.26f, 235.0f, 152.0f, 64.0f},   // warm streetlamp amber
      {0.76f + 0.02f * std::cos(t * 0.21f), 0.28f, 0.28f, 52.0f,  178.0f, 224.0f},  // cool neon cyan
      {0.48f,                               0.64f, 0.30f, 212.0f, 82.0f,  148.0f},  // distant city rose
      {0.84f,                               0.74f, 0.24f, 245.0f, 186.0f, 92.0f},   // warm headlight gold
      {0.18f,                               0.78f, 0.25f, 64.0f,  136.0f, 218.0f},  // blue mist
      {0.52f + 0.03f * std::sin(t * 0.18f), 0.22f, 0.22f, 118.0f, 168.0f, 235.0f},  // cool window glow
  };

  const float *exp_lut = ss_exp_neg_lut();
  for (int gy = 0; gy < kSsFieldH; ++gy) {
    const float v = static_cast<float>(gy) / static_cast<float>(kSsFieldH - 1);
    uint16_t *row = field + static_cast<size_t>(gy) * static_cast<size_t>(kSsFieldW);
    for (int gx = 0; gx < kSsFieldW; ++gx) {
      const float u = static_cast<float>(gx) / static_cast<float>(kSsFieldW - 1);
      float r = 6.0f + 6.0f * (1.0f - v);
      float g = 10.0f + 10.0f * (1.0f - v);
      float b = 18.0f + 18.0f * (1.0f - v);
      for (int k = 0; k < 6; ++k) {
        const float dx = u - orbs[k].x;
        const float dy = v - orbs[k].y;
        const float d2 = (dx * dx + dy * dy) / (orbs[k].r * orbs[k].r);
        if (d2 < 2.2f) {
          const float w = ss_fast_exp_neg(exp_lut, d2 * 1.85f) * 0.36f;
          r += orbs[k].cr * w;
          g += orbs[k].cg * w;
          b += orbs[k].cb * w;
        }
      }
      row[gx] = encode_dithered_hw_rgb565(std::min<float>(255.0f, r),
                                         std::min<float>(255.0f, g),
                                         std::min<float>(255.0f, b), gx, gy);
    }
  }
  blit_ss_field_fullscreen(it, field, kSsFieldW, kSsFieldH);

  // Sliding glass raindrops + subtle wet trails + specular meniscus
  const int drop_cnt = std::clamp<int>((SCREEN_W * SCREEN_H) / 7200, 26, 72);
  const float d_scale = std::clamp<float>(static_cast<float>(SCREEN_MIN_DIM) / 466.0f, 0.78f, 1.55f);
  for (int i = 0; i < drop_cnt; ++i) {
    const uint32_t h = ss_hash_u32(0x9A1400U + static_cast<uint32_t>(i) * 613U);
    const bool runner = ((i % 4) == 0);
    const float speed = runner ? (0.085f + 0.095f * ss_hash_f01(h)) : (0.012f + 0.018f * ss_hash_f01(h));
    const float y_norm = std::fmod(ss_hash_f01(h ^ 0x19U) + t * speed, 1.12f) - 0.06f;
    const float y = y_norm * static_cast<float>(SCREEN_H);
    const float sway = runner ? (std::sin(y * 0.045f + static_cast<float>(i)) * 3.5f * d_scale) : 0.0f;
    const float x = (0.06f + 0.88f * ss_hash_f01(h ^ 0x42U)) * static_cast<float>(SCREEN_W) + sway;
    const float r = (runner ? (3.6f + 2.8f * ss_hash_f01(h ^ 0x77U))
                            : (1.8f + 2.2f * ss_hash_f01(h ^ 0x77U))) * d_scale;

    if (y < -r * 2.0f || y > static_cast<float>(SCREEN_H) + r * 2.0f) continue;

    if (runner) {
      const float tr_len = r * 7.5f;
      ui::draw_aa_line(it, x - sway * 0.35f, y - tr_len, x, y - r,
                       std::max(1.2f, r * 0.36f), UiColor(170, 206, 232), 48);
    }

    // Refracted dark top rim + bright translucent glass body + lower meniscus highlight
    ui::draw_aa_disc(it, x, y + 1.0f, r * 1.10f, UiColor(8, 12, 22), 95);
    ui::draw_aa_disc(it, x, y, r, UiColor(154, 194, 224), 76);
    ui::draw_aa_ring(it, x, y, r, 1.1f, UiColor(214, 236, 252), 140);
    ui::draw_aa_disc(it, x - r * 0.28f, y - r * 0.28f, std::max(0.9f, r * 0.28f),
                     UiColor(255, 255, 255), 215);
    ui::draw_aa_disc(it, x + r * 0.16f, y + r * 0.38f, std::max(0.8f, r * 0.24f),
                     UiColor(255, 232, 188), 160);
  }
}

#undef LATTER_SS_NOINLINE

}  // namespace

void release_screensaver_heavy_buffers() noexcept {
  auto &b = ss_heavy_buffers();
  auto release = [](auto *&ptr) noexcept {
    if (ptr != nullptr) {
      ui_psram_free(ptr);
      ptr = nullptr;
    }
  };
  release(b.field_hw);
  release(b.aurora_cols);
  release(b.bilinear_rows);
}

void render_docked_screensaver(Rgb565Surface &it, const UiFrameContext &ctx,
                               const SystemTakeoverState &st) {
  const int cx = st.cx;
  const int cy = st.cy;
  const uint32_t now_ms = st.now_ms;
  const UiStrView ss_style = st.screensaver_style_opt;
  const auto &rs = ctx.state();
  const auto &prefs = ctx.prefs();

  static constexpr int8_t kMicroOrbit[12] = {-3, -2, -1, 0, 1, 2, 3, 2, 1, 0, -1, -2};
  const uint32_t min_idx = ctx.now.is_valid()
                               ? static_cast<uint32_t>(ctx.now.hour * 60 + ctx.now.minute)
                               : (now_ms / 60000U);
  const int drift_x = static_cast<int>(kMicroOrbit[min_idx % 12U]);
  const int drift_y = static_cast<int>(kMicroOrbit[(min_idx + 3U) % 12U]);

  if (ss_style == "Photo Frame") {
    const auto &ac = area_ctx_state();
    const ArtImageView photo_art = resolve_photo_frame_art(
        ctx.screensaver_photo_art, ctx.home_wallpaper_art,
        ac.screensaver_photo_url, rs.music.loaded_wallpaper_url);
    if (photo_art.valid()) {
      if constexpr (LATTER_ROUND_DISPLAY != 0) {
        frame_base(it, st.col_bg);
      } else {
        frame_base_skip();
      }
      const CameraRect full_vp{0, 0, SCREEN_W, SCREEN_H};
      blit_rgb565_fitted_frame(it, photo_art.data,
                               photo_art.width, photo_art.height,
                               full_vp, /*fill=*/true,
                               /*clip_round_bezel=*/(LATTER_ROUND_DISPLAY != 0));
      if (st.screensaver_photo_clock) {
        char photo_time[16];
        if (ctx.now.is_valid()) {
          format_time_hhmm(ctx.now.hour, ctx.now.minute, st.is_24h_format, photo_time, sizeof(photo_time));
        } else {
          std::snprintf(photo_time, sizeof(photo_time), "%s", kUnknownGlyph);
        }
        const UiFontView clk_font = (ctx.font_chrono_time != nullptr) ? ctx.font_chrono_time : ctx.font_date;
#if LATTER_ROUND_DISPLAY
        const int clk_x = cx + drift_x;
        const int clk_y = SCREEN_H - dp_px(58) + drift_y;
        const UiTextAlign align = UiTextAlign::CENTER;
#else
        const int clk_y = SCREEN_H - ((LATTER_CORNER_R >= 64) ? dp_px(40) : dp_px(28)) + drift_y;
        const int safe_half = circle_half_span(clk_y, dp_px(16));
        const int clk_x = cx + safe_half + drift_x;
        const UiTextAlign align = UiTextAlign::CENTER_RIGHT;
#endif
        fast_print(it, clk_x + 2, clk_y + 2, clk_font, kChromeShadow, align, photo_time);
        fast_print(it, clk_x + 1, clk_y + 1, clk_font, kChromeShadow, align, photo_time);
        fast_print(it, clk_x, clk_y, clk_font, st.col_white, align, photo_time);
      }
      return;
    }
    // Graceful fallback to Clock Face until Photo Frame image finishes downloading.
  }

  if (ss_style == "Clock Face" || ss_style == "Photo Frame") {
    const bool sc_ss_override =
        rs.showcase.is_active(now_ms) && rs.showcase.screensaver_style_override >= 0;
    const ClockRenderMode mode =
        (prefs.bedtime_active && !sc_ss_override) ? ClockRenderMode::Bedtime : ClockRenderMode::Screensaver;
    const uint8_t ss_face = effective_screensaver_clock_face(prefs, rs, now_ms);
    render_clock_face(it, ctx, ss_face, mode);
    return;
  }

  const bool plugged_in = (LATTER_IS_STATIONARY != 0) || !LATTER_HAS_BATTERY ||
                          rs.hw_usb_connected || rs.showcase.is_active(now_ms);

  if (ss_style == "Starfield") {
    render_screensaver_starfield(it, cx, cy, now_ms, plugged_in);
  } else if (ss_style == "Digital Rain") {
    render_screensaver_digital_rain(it, ctx, now_ms);
  } else if (ss_style == "Fireworks") {
    render_screensaver_fireworks(it, now_ms);
  } else if (ss_style == "Bioluminescent Reef") {
    render_screensaver_reef(it, now_ms);
  } else if (ss_style == "Orbital Orrery") {
    render_screensaver_orrery(it, cx, cy, now_ms);
  } else if (ss_style == "Prism Silk") {
    render_screensaver_prism_silk(it, now_ms);
  } else if (ss_style == "Rain on Glass") {
    render_screensaver_rain_glass(it, now_ms);
  } else {
    render_screensaver_aurora(it, now_ms);
  }
}

}  // namespace latter_ui
