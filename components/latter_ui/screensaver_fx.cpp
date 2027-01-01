#include "clock_nixie_internal.h"
#include "hal_video_stream.h"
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
// 11 canonical styles:
//   Clock Face (Unified 8-Face Engine + D-063 Bedtime), Photo Frame, Camera View,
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
  float *aurora_cols{nullptr};     // 9 * kSsFieldW floats (wave1..3, fold1..2, swell1..3, mountain_y)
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
        ui_psram_calloc(9U * static_cast<size_t>(kSsFieldW), sizeof(float)));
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

// Delegate to shared 257-entry .rodata LUT in ui_gfx.h (0 B RAM).
inline const float *ss_exp_neg_lut() noexcept {
  return detail::kFastExpNegLut.data();
}

inline float ss_fast_exp_neg(const float *, float x) noexcept {
  return fast_exp_neg(x);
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
LATTER_HOT_PIXEL LATTER_SS_NOINLINE void blit_ss_field_sw_bilinear(uint16_t *fb, const uint16_t *src, int fw, int fh) noexcept {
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
    const int cy0 = clip_y0();
    const int cy1 = clip_y1();
    if (clip_y_band_count() == 1U &&
        cy0 >= 0 && cy1 < SCREEN_H && cy0 <= cy1) {
      if (cy0 == 0 && cy1 == SCREEN_H - 1) {
        if (ppa_srm_scale_rgb565(fb, SCREEN_W, 0, 0, SCREEN_W, SCREEN_H,
                                 src, fw, fh, 0, 0, fw, fh, true)) {
          return;
        }
      } else {
        const int div_y = (fh > 0) ? (SCREEN_H / fh) : 0;
        if (div_y > 0 && (SCREEN_H % fh) == 0 &&
            (cy0 % div_y) == 0 && ((cy1 + 1) % div_y) == 0) {
          const int band_h = cy1 - cy0 + 1;
          if (ppa_srm_scale_rgb565(fb, SCREEN_W, 0, cy0, SCREEN_W, band_h,
                                   src, fw, fh, 0, cy0 / div_y, fw, band_h / div_y, true)) {
            return;
          }
        }
      }
    }
  }

  blit_ss_field_sw_bilinear(fb, src, fw, fh);
}

inline int safe_margin_x_at(int y, int extra_pad = 12) noexcept {
  return bezel_x_inset_for(y, SCREEN_W, SCREEN_H, LATTER_CORNER_R, LATTER_ROUND_DISPLAY) + extra_pad;
}

// ==============================================================================
// 1. AURORA — Filmic tone-mapped 3-color (emerald, ice-cyan, alive violet)
//    asymmetric curtains with 2D slanted light shafts, polar stars & alpine ridge
// ==============================================================================
LATTER_HOT_PIXEL LATTER_SS_NOINLINE void render_screensaver_aurora(Rgb565Surface &it, uint32_t now_ms) {
  uint16_t *field = acquire_ss_field_buf();
  float *cols = acquire_ss_aurora_cols();
  if (field == nullptr || cols == nullptr) {
    frame_base(it, UiColor(3, 6, 14));
    return;
  }

  const float t = static_cast<float>(now_ms) * 0.00058f;
  // Calm slow 3-color prominence ebb & flow (emerald, light cyan-blue, alive violet-purple)
  const float w_green  = 0.56f + 0.34f * std::sin(t * 0.38f);
  const float w_cyan   = 0.60f + 0.34f * std::sin(t * 0.33f + 2.1f);
  const float w_purple = 0.54f + 0.40f * std::sin(t * 0.29f + 4.15f);

  // Precompute per-column curtain geometry in PSRAM scratch (0 stack bytes)
  const size_t fw_sz = static_cast<size_t>(kSsFieldW);
  float *const wave1      = cols + static_cast<size_t>(0) * fw_sz;
  float *const wave2      = cols + static_cast<size_t>(1) * fw_sz;
  float *const wave3      = cols + static_cast<size_t>(2) * fw_sz;
  float *const fold1      = cols + static_cast<size_t>(3) * fw_sz;
  float *const swell1     = cols + static_cast<size_t>(4) * fw_sz;
  float *const fold2      = cols + static_cast<size_t>(5) * fw_sz;
  float *const swell2     = cols + static_cast<size_t>(6) * fw_sz;
  float *const swell3     = cols + static_cast<size_t>(7) * fw_sz;
  float *const mountain_y = cols + static_cast<size_t>(8) * fw_sz;

  for (int gx = 0; gx < kSsFieldW; ++gx) {
    const float u = static_cast<float>(gx) / static_cast<float>(kSsFieldW - 1);
    const float x = u * 2.0f - 1.0f;

    wave1[gx] = 0.38f + 0.12f * std::sin(u * 4.1f + t * 1.05f) +
                0.055f * std::cos(u * 7.8f - t * 0.78f);
    wave2[gx] = 0.51f + 0.10f * std::sin(u * 3.0f - t * 0.85f + 1.5f) +
                0.045f * std::sin(u * 6.2f + t * 1.25f);
    wave3[gx] = 0.28f + 0.10f * std::cos(u * 4.5f + t * 0.65f + 2.6f);

    fold1[gx]  = std::sin(u * 3.8f + t * 0.75f) * 1.55f;
    swell1[gx] = 0.52f + 0.18f * std::sin(u * 3.4f + t * 0.80f) +
                 0.08f * std::cos(u * 6.5f - t * 0.60f);

    fold2[gx]  = std::cos(u * 3.2f - t * 0.68f + 1.2f) * 1.35f;
    swell2[gx] = 0.48f + 0.18f * std::cos(u * 2.9f - t * 0.70f + 1.1f);
    swell3[gx] = 0.46f + 0.20f * std::sin(u * 2.6f + t * 0.55f + 2.2f);

    // Gentle distant alpine horizon along bottom 14%
    mountain_y[gx] = 0.86f + 0.048f * std::sin(x * 2.9f + 0.7f) +
                     0.024f * std::cos(x * 7.1f - 0.4f) +
                     0.012f * std::sin(x * 14.3f + 1.2f);
  }

  auto tone_map = [](float x) noexcept -> float {
    // Smooth filmic highlight shoulder: keeps fine vertical shafts rich & textured even at 70% panel brightness
    if (x <= 0.0f) return 0.0f;
    return (x * 228.0f) / (x + 215.0f);
  };

  const float *exp_lut = ss_exp_neg_lut();
  const float inv_fw = 1.0f / static_cast<float>(kSsFieldW - 1);
  for (int gy = 0; gy < kSsFieldH; ++gy) {
    const float v = static_cast<float>(gy) / static_cast<float>(kSsFieldH - 1);
    // Deep arctic midnight gradient (high contrast so subtle filaments read cleanly)
    const float sky_r = 2.0f + 4.0f * v;
    const float sky_g = 4.0f + 6.0f * v;
    const float sky_b = 11.0f + 11.0f * (1.0f - v * 0.55f);
    uint16_t *row = field + static_cast<size_t>(gy) * fw_sz;

    for (int gx = 0; gx < kSsFieldW; ++gx) {
      if (v >= mountain_y[gx]) {
        const float depth = std::clamp<float>((v - mountain_y[gx]) * 10.0f, 0.0f, 1.0f);
        row[gx] = encode_dithered_hw_rgb565(3.0f - 2.0f * depth, 6.0f - 4.0f * depth,
                                            11.0f - 7.0f * depth, gx, gy);
        continue;
      }

      const float u = static_cast<float>(gx) * inv_fw;

      // 2D upward-slanted fine radiating light shafts over continuous silky floor
      const float rw1 = 0.5f + 0.5f * fast_sin(u * 15.5f + fold1[gx] - v * 2.4f + t * 1.15f);
      const float rf1 = 0.5f + 0.5f * fast_cos(u * 25.0f - fold1[gx] * 0.7f - v * 3.2f - t * 0.85f);
      const float rb1 = rw1 * 0.66f + rf1 * 0.34f;
      const float ray1 = std::clamp<float>(swell1[gx] * 0.76f + (rb1 * rb1) * 0.52f, 0.34f, 1.12f);

      const float rw2 = 0.5f + 0.5f * fast_cos(u * 13.5f + fold2[gx] - v * 2.0f - t * 0.95f);
      const float ray2 = std::clamp<float>(swell2[gx] * 0.74f + (rw2 * rw2) * 0.46f, 0.30f, 1.08f);

      const float rw3 = 0.5f + 0.5f * fast_sin(u * 11.5f - v * 2.2f + t * 0.75f + 0.9f);
      const float ray3 = std::clamp<float>(swell3[gx] * 0.72f + (rw3 * rw3) * 0.44f, 0.28f, 1.06f);

      // Asymmetric vertical curtain profile: crisp luminous lower hem, silky tall fading upper veil
      const float d1 = v - wave1[gx];
      const float env1 = (d1 < 0.0f) ? ss_fast_exp_neg(exp_lut, -d1 * 4.4f)
                                     : ss_fast_exp_neg(exp_lut, d1 * 13.0f);
      const float c1 = env1 * ray1 * (0.48f + 0.36f * w_green);

      const float d2 = v - wave2[gx];
      const float env2 = (d2 < 0.0f) ? ss_fast_exp_neg(exp_lut, -d2 * 4.8f)
                                     : ss_fast_exp_neg(exp_lut, d2 * 12.0f);
      const float c2 = env2 * ray2 * (0.40f + 0.36f * w_cyan);

      const float d3 = v - wave3[gx];
      const float env3 = (d3 < 0.0f) ? ss_fast_exp_neg(exp_lut, -d3 * 4.0f)
                                     : ss_fast_exp_neg(exp_lut, d3 * 10.5f);
      const float c3 = env3 * ray3 * (0.34f + 0.42f * w_purple);

      // Distinct per-curtain color separation (emerald <-> cyan hem rising into violet upper crown)
      const float hue_shift = 0.5f + 0.5f * fast_sin(u * 2.8f - t * 0.32f);
      const float alt1 = std::clamp<float>((wave1[gx] - v) * 3.1f, 0.0f, 1.0f);
      const float alt2 = std::clamp<float>((wave2[gx] - v) * 2.8f, 0.0f, 1.0f);
      const float alt3 = std::clamp<float>((wave3[gx] - v) * 2.5f, 0.0f, 1.0f);

      const float b1_r = 16.0f + 26.0f * hue_shift;
      const float b1_g = 198.0f - 8.0f * hue_shift;
      const float b1_b = 122.0f + 108.0f * hue_shift;

      const float a1 = alt1 * 0.82f;
      const float hr = sky_r
                     + c1 * (b1_r + (152.0f - b1_r) * a1)
                     + c2 * (34.0f + 64.0f * alt2)
                     + c3 * (162.0f + 36.0f * alt3);
      const float hg = sky_g
                     + c1 * (b1_g + (62.0f - b1_g) * a1)
                     + c2 * (186.0f - 68.0f * alt2)
                     + c3 * (54.0f + 34.0f * alt3);
      const float hb = sky_b
                     + c1 * (b1_b + (236.0f - b1_b) * a1)
                     + c2 * (238.0f - 6.0f * alt2)
                     + c3 * (238.0f - 8.0f * alt3);

      row[gx] = encode_dithered_hw_rgb565(tone_map(hr), tone_map(hg), tone_map(hb), gx, gy);
    }
  }

  blit_ss_field_fullscreen(it, field, kSsFieldW, kSsFieldH);

  // Subtle twinkling polar stars in the upper 74% sky
  const int star_cnt = std::clamp<int>((SCREEN_W * SCREEN_H) / 6800, 28, 76);
  const float t_star = static_cast<float>(now_ms) * 0.001f;
  for (int i = 0; i < star_cnt; ++i) {
    const uint32_t h1 = ss_hash_u32(0xA101U + static_cast<uint32_t>(i) * 73U);
    const int sx = static_cast<int>(h1 % static_cast<uint32_t>(SCREEN_W));
    const int sy = static_cast<int>((h1 >> 16) % static_cast<uint32_t>((SCREEN_H * 72) / 100));
    const int inset = safe_margin_x_at(sy, 4);
    if (sx < inset || sx >= SCREEN_W - inset) continue;
    const float tw = 0.42f + 0.58f * std::sin(t_star * (1.1f + ss_hash_f01(h1 ^ 0x55U) * 1.6f) + static_cast<float>(i));
    const int a = static_cast<int>(tw * 155.0f);
    fast_pixel_blend(it, sx, sy, UiColor(220, 234, 252), a);
  }
}

// ==============================================================================
// 2. STARFIELD — Annular frustum warp (clean quiet center, focus on stars
//    sweeping outward off-screen) with crisp dp-scaled silver/slate/ice-blue stars
// ==============================================================================
LATTER_HOT_PIXEL LATTER_SS_NOINLINE void render_screensaver_starfield(Rgb565Surface &it, int cx, int cy,
                                  uint32_t now_ms, bool plugged_in) {
  frame_base(it, UiColor(2, 3, 6));
  const int area_k = (SCREEN_W * SCREEN_H) / 1000;
  const int count = std::clamp<int>(155 + (area_k / 6), 160, 280);
  const float speed = plugged_in ? 0.72f : 0.36f;
  const float t = static_cast<float>(now_ms) * 0.001f * speed;
  const float focal = static_cast<float>(SCREEN_MIN_DIM) * 0.52f;
  const float aspect_x = static_cast<float>(SCREEN_W) / static_cast<float>(SCREEN_MIN_DIM);
  const float aspect_y = static_cast<float>(SCREEN_H) / static_cast<float>(SCREEN_MIN_DIM);
  const float max_trail_px = std::max<float>(10.0f, dp_f(28.0f));
  const float max_trail_px2 = max_trail_px * max_trail_px;

  for (int i = 0; i < count; ++i) {
    const uint32_t seed = 0x57A400U + static_cast<uint32_t>(i) * 2654435761U;
    // Annular polar spawn with clean center exclusion zone (r0 >= 0.28): stars emerge around
    // a calm center and streak smoothly outward off the edges instead of shooting from dead center.
    const float ang = ss_hash_f01(seed) * 6.2831853f;
    const float r0  = 0.28f + 1.15f * std::sqrt(ss_hash_f01(seed ^ 0x9E37U));
    const float sx0 = r0 * std::cos(ang) * aspect_x;
    const float sy0 = r0 * std::sin(ang) * aspect_y;
    const float z0  = ss_hash_f01(seed ^ 0x3C6EF3U);

    float z = 1.0f - std::fmod(z0 + t * (0.34f + 0.26f * ss_hash_f01(seed ^ 0x77U)), 1.0f);
    if (z < 0.05f) z = 0.05f;
    const float z_prev = std::min<float>(1.0f, z + (plugged_in ? 0.042f : 0.024f));

    const float px = static_cast<float>(cx) + (sx0 / z) * focal;
    const float py = static_cast<float>(cy) + (sy0 / z) * focal;
    if (px < -8.0f || px >= static_cast<float>(SCREEN_W + 8) ||
        py < -8.0f || py >= static_cast<float>(SCREEN_H + 8)) {
      continue;
    }
    float qx = static_cast<float>(cx) + (sx0 / z_prev) * focal;
    float qy = static_cast<float>(cy) + (sy0 / z_prev) * focal;

    // Cap maximum trail length so no star ever produces an overly long laser line
    const float tdx = qx - px;
    const float tdy = qy - py;
    const float tlen2 = tdx * tdx + tdy * tdy;
    if (tlen2 > max_trail_px2) {
      const float sc = max_trail_px / std::sqrt(tlen2);
      qx = px + tdx * sc;
      qy = py + tdy * sc;
    }

    const float near = std::clamp<float>(1.0f - z, 0.0f, 1.0f);
    const float entry_fade = std::clamp<float>(near / 0.14f, 0.0f, 1.0f);
    const float vis = std::pow(near, 0.85f) * entry_fade;

    // Restrained cool palette: crisp silver-white, slate-gray, and subtle ice-blue
    const uint32_t tint = seed & 7U;
    uint8_t cr = 236, cg = 242, cb = 250;
    if (tint < 3U) {
      cr = 186; cg = 214; cb = 252;  // subtle ice-blue
    } else if (tint < 5U) {
      cr = 188; cg = 198; cb = 214;  // cool slate-gray
    }

    const int head_a = std::clamp<int>(static_cast<int>((105.0f + 150.0f * vis) * entry_fade), 45, 255);
    const int tail_a = std::clamp<int>(static_cast<int>((42.0f + 125.0f * vis) * entry_fade), 24, 170);
    const UiColor head_c(cr, cg, cb);

    const float sz_var = 0.80f + 0.42f * ss_hash_f01(seed ^ 0xA5A5U);
    const float rad = std::max<float>(0.95f, dp_f(0.85f + 1.55f * vis) * sz_var);

    if (near > 0.16f && tlen2 > 1.5f) {
      ui::draw_aa_line(it, qx, qy, px, py, std::max<float>(1.0f, rad * 0.72f), head_c, tail_a);
    }
    if (vis > 0.55f) {
      ui::draw_aa_disc(it, px, py, rad * 1.9f, head_c, head_a / 5);
    }
    ui::draw_aa_disc(it, px, py, rad, head_c, head_a);
  }
}

// ==============================================================================
// 3. DIGITAL RAIN — Mysterious low-luminance Matrix phosphor cascades with
//    sub-row continuous fractional light flow (organic glide on fixed digital grid)
//    & 3D depth parallax (pure leading glyph, NO enclosing circle!)
// ==============================================================================
LATTER_HOT_PIXEL LATTER_SS_NOINLINE void render_screensaver_digital_rain(Rgb565Surface &it, const UiFrameContext &ctx,
                                     uint32_t now_ms) {
  frame_base(it, UiColor(0, 2, 1));
  static constexpr const char kGlyphs[] = "0123456789ABCDEFZXYK7391582460";
  constexpr uint32_t kGlyphCount = sizeof(kGlyphs) - 1U;

  const UiFontView font = (ctx.font_micro != nullptr) ? ctx.font_micro : ctx.font_small;
  const int cell_w = std::max(13, dp_px(17));
  const int cell_h = std::max(15, dp_px(19));
  const int cols = std::clamp<int>(SCREEN_W / cell_w, 12, 80);
  const int rows = std::max(8, SCREEN_H / cell_h + 2);
  const int x_off = (SCREEN_W - cols * cell_w) / 2 + cell_w / 2;
  const float t = static_cast<float>(now_ms) * 0.001f;
  // Normalize crossing duration across S3/P4 screen heights (~8..13 s per screen)
  const float height_norm = std::clamp<float>(static_cast<float>(rows) / 26.0f, 0.80f, 1.25f);

  for (int c = 0; c < cols; ++c) {
    const uint32_t h = ss_hash_u32(0xD16100U + static_cast<uint32_t>(c) * 193U);
    // Depth plane per column: deeper background columns drift slightly slower & dimmer in dark emerald mist
    const float depth = 0.44f + 0.56f * ss_hash_f01(h ^ 0x3C3CU);
    const float speed = (1.55f + ss_hash_f01(h) * 2.25f) * (0.72f + 0.34f * depth) * height_norm;
    const int tail_len = 8 + static_cast<int>((h >> 8) % 10U);
    const float tail_f = static_cast<float>(tail_len);
    const int cycle = rows + tail_len + 7;
    const float phase = ss_hash_f01(h ^ 0x55AAU) * static_cast<float>(cycle);

    // Continuous sub-row head position for organic liquid phosphor flow down the fixed character grid
    const float head_f = std::fmod(phase + t * speed, static_cast<float>(cycle)) - 2.0f;
    const int head_floor = static_cast<int>(std::floor(head_f));
    const float frac = head_f - static_cast<float>(head_floor);  // 0..1 smooth progress into next row
    const int px = x_off + c * cell_w;

    for (int k = -1; k <= tail_len; ++k) {
      const int r = head_floor - k;
      if (r < 0 || r >= rows) continue;
      const int py = r * cell_h + cell_h / 2;
      const int inset = safe_margin_x_at(py, 4);
      if (px < inset || px >= SCREEN_W - inset) continue;

      const uint32_t cell_seed = h + static_cast<uint32_t>(r) * 31U;
      const bool is_head_zone = (k <= 0);
      const uint32_t glyph_tick = is_head_zone
                                      ? (now_ms / 195U)
                                      : ((now_ms / 720U) + (cell_seed & 7U));
      const uint32_t gh = ss_hash_u32(cell_seed + glyph_tick * 17U);
      const char ch = kGlyphs[gh % kGlyphCount];
      char s[2] = {ch, '\0'};

      float cr_f = 0.0f;
      float cg_f = 0.0f;
      float cb_f = 0.0f;

      if (k == -1) {
        // Emerging leading glyph fading in smoothly with frac^2 (eliminates discrete row-snap jerk)
        const float emerge = frac * frac;
        if (emerge < 0.05f) continue;
        const float lum = emerge * depth;
        cr_f = 138.0f * lum;
        cg_f = 202.0f * lum;
        cb_f = 156.0f * lum;
      } else if (k == 0) {
        // Active head glyph smoothly cooling from pale jade-mint into mysterious Matrix emerald across frac
        const float cool = frac;
        const float head_w = 1.0f - cool * 0.85f;
        cr_f = (14.0f + 132.0f * head_w) * depth;
        cg_f = (146.0f + 60.0f * head_w) * depth;
        cb_f = (58.0f + 106.0f * head_w) * depth;
      } else {
        // Continuous fractional distance behind head -> silky frame-to-frame phosphor decay
        const float dist = head_f - static_cast<float>(r);
        const float norm = std::clamp<float>(1.0f - dist / tail_f, 0.0f, 1.0f);
        const float fade = std::pow(norm, 1.55f);
        // Subtle organic mid-tail phosphor shimmer on occasional mutating characters
        const float pulse_shimmer = (((gh & 15U) == 0U) && norm > 0.25f) ? 1.24f : 1.0f;
        const float lum = fade * depth * pulse_shimmer;
        cr_f = 9.0f * lum * norm;
        cg_f = (8.0f + 136.0f * lum);
        cb_f = 52.0f * lum * norm + 5.0f * lum;
      }

      const uint8_t cr = static_cast<uint8_t>(std::clamp<float>(cr_f, 0.0f, 220.0f));
      const uint8_t cg = static_cast<uint8_t>(std::clamp<float>(cg_f, 0.0f, 224.0f));
      const uint8_t cb = static_cast<uint8_t>(std::clamp<float>(cb_f, 0.0f, 200.0f));
      if (cg < 10U) continue;
      fast_print(it, px, py, font, UiColor(cr, cg, cb), UiTextAlign::CENTER, s);
    }
  }
}

// ==============================================================================
// 4. FIREWORKS — Slowed 5400 ms cycle, organic bezel-safe spread (3..5 shells),
//    telephoto 3D projection, cohesive +-4.5% spherical Peony / Golden Willow /
//    3D Fibonacci Pistil (NO flat inner ring), wispy fading trails & glowing embers
// ==============================================================================
LATTER_HOT_PIXEL LATTER_SS_NOINLINE void render_screensaver_fireworks(Rgb565Surface &it, uint32_t now_ms) {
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
      const float inv_drag_den = 1.0f / std::max(0.001f, 1.0f - fast_exp_neg(drag_k));
      const float exp_now = (1.0f - fast_exp_neg(bp * drag_k)) * inv_drag_den;
      const float bp_prev = std::max<float>(0.0f, bp - (willow_dust ? 0.068f : 0.052f));
      const float exp_prev = (1.0f - fast_exp_neg(bp_prev * drag_k)) * inv_drag_den;
      const float grav_now = grav * bp * bp;
      const float grav_prev = grav * bp_prev * bp_prev;

      // Golden-angle rotation recurrence avoids per-spark std::sin/std::cos calls.
      constexpr float kCosGolden = -0.737368878f;  // cos(2.39996323)
      constexpr float kSinGolden = 0.675490294f;   // sin(2.39996323)
      float cos_t = 1.0f;
      float sin_t = 0.0f;
      for (int k = 0; k < n_stars; ++k) {
        // Fibonacci 3D sphere distribution with cohesive +-4.5% radial variance
        const float y_u = 1.0f - (2.0f * (static_cast<float>(k) + 0.5f) / static_cast<float>(n_stars));
        const float rad_xz = std::sqrt(std::max<float>(0.0f, 1.0f - y_u * y_u));
        float dx = rad_xz * cos_t;
        float dy = y_u;
        float dz = rad_xz * sin_t;
        const float next_cos = cos_t * kCosGolden - sin_t * kSinGolden;
        const float next_sin = sin_t * kCosGolden + cos_t * kSinGolden;
        cos_t = next_cos;
        sin_t = next_sin;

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
// Direct -O2 translucent pulsing umbrella jellyfish renderer (zero draw_aa_ring overhead)
LATTER_SS_NOINLINE void draw_biolum_jellyfish(Rgb565Surface &it, float cx, float cy,
                                              float base_r, float pulse, float tilt,
                                              float t, float ph,
                                              UiColor bell_col, UiColor rim_col, UiColor tent_col) {
  const float rx = base_r * (1.0f + 0.19f * pulse);
  const float ry = base_r * (0.76f - 0.14f * pulse);
  const float ct = std::cos(tilt);
  const float st = std::sin(tilt);

  // 1) Trailing sinuous tentacles & central oral arms (drawn behind the umbrella dome)
  constexpr int kTentCount = 7;
  constexpr int kSegs = 6;
  for (int k = 0; k < kTentCount; ++k) {
    const float u = (static_cast<float>(k) / static_cast<float>(kTentCount - 1)) * 2.0f - 1.0f;
    const float lx0 = u * rx * 0.72f;
    const float ly0 = ry * (0.08f + 0.08f * fast_cos(u * 3.14159f));
    const float len = base_r * (2.05f + (1.0f - std::fabs(u)) * 1.05f);
    const bool center_arm = (k == 3);
    const float line_w = std::max<float>(1.1f, dp_f(center_arm ? 2.0f : 1.3f));

    float px = cx + lx0 * ct - ly0 * st;
    float py = cy + lx0 * st + ly0 * ct;
    for (int s = 1; s <= kSegs; ++s) {
      const float frac = static_cast<float>(s) / static_cast<float>(kSegs);
      const float wave = std::sin(t * 2.7f - frac * 4.8f + ph + static_cast<float>(k) * 0.85f);
      const float lx = lx0 + wave * rx * 0.28f * frac;
      const float ly = ly0 + frac * len;
      const float nx = cx + lx * ct - ly * st;
      const float ny = cy + lx * st + ly * ct;

      const float fade = (1.0f - frac) * (1.0f - frac * 0.35f);
      const int alpha = static_cast<int>((center_arm ? 185.0f : 148.0f) * fade);
      if (alpha > 8) {
        const UiColor seg_c(
            static_cast<uint8_t>(static_cast<float>(tent_col.r) +
                                 (static_cast<float>(rim_col.r) - static_cast<float>(tent_col.r)) * (1.0f - frac) * 0.65f),
            static_cast<uint8_t>(static_cast<float>(tent_col.g) +
                                 (static_cast<float>(rim_col.g) - static_cast<float>(tent_col.g)) * (1.0f - frac) * 0.65f),
            static_cast<uint8_t>(static_cast<float>(tent_col.b) +
                                 (static_cast<float>(rim_col.b) - static_cast<float>(tent_col.b)) * (1.0f - frac) * 0.65f));
        ui::draw_aa_line(it, px, py, nx, ny, line_w * (1.0f - 0.35f * frac), seg_c, alpha);
      }
      px = nx;
      py = ny;
    }
  }

  // 2) Single-pass translucent umbrella dome + scalloped bell skirt + internal radial ribs + soft halo
  const float pad = std::max(rx, ry) * 1.48f + 2.0f;
  const int min_y = std::max(clip_y0(), static_cast<int>(std::floor(cy - pad)));
  const int max_y = std::min(clip_y1(), static_cast<int>(std::ceil(cy + pad * 0.62f)));
  const int min_x = std::max(0, static_cast<int>(std::floor(cx - pad)));
  const int max_x = std::min(SCREEN_W - 1, static_cast<int>(std::ceil(cx + pad)));
  if (min_y > max_y || min_x > max_x) return;

  const float inv_rx = 1.0f / std::max<float>(1.0f, rx);
  const float inv_ry = 1.0f / std::max<float>(1.0f, ry);
  const float *exp_lut = ss_exp_neg_lut();

  for (int py = min_y; py <= max_y; ++py) {
    const float dy = (static_cast<float>(py) + 0.5f) - cy;
    for (int px = min_x; px <= max_x; ++px) {
      const float dx = (static_cast<float>(px) + 0.5f) - cx;
      // Rotate into local jelly dome space (-tilt)
      const float lx = dx * ct + dy * st;
      const float ly = -dx * st + dy * ct;
      const float nx = lx * inv_rx;
      const float ny = ly * inv_ry;

      if (ny > 0.42f || std::fabs(nx) > 1.48f) continue;

      const float d2 = nx * nx + ny * ny;
      const float skirt_y = 0.14f + 0.11f * fast_cos(nx * 6.283185f);

      if (ny <= skirt_y && d2 <= 1.04f) {
        // Inside translucent umbrella dome
        const float dome_edge = (ny <= 0.0f) ? (1.0f - std::sqrt(d2))
                                             : std::min<float>(1.0f - std::fabs(nx), skirt_y - ny);
        const float aa = std::clamp<float>(dome_edge * 9.5f, 0.0f, 1.0f);
        if (aa <= 0.01f) continue;

        // Luminous apex core + delicate radial glowing ribs + crisp upper & lower rim highlights
        const float apex_d2 = nx * nx * 1.4f + (ny + 0.36f) * (ny + 0.36f) * 1.8f;
        const float apex_glow = ss_fast_exp_neg(exp_lut, apex_d2 * 2.4f);
        const float rib = 0.5f + 0.5f * fast_cos(nx * 12.56637f);
        const float upper_rim = (ny <= 0.04f)
                                    ? std::clamp<float>(1.0f - std::fabs(std::sqrt(d2) - 0.94f) * 7.5f, 0.0f, 1.0f)
                                    : 0.0f;
        const float skirt_rim = (ny > -0.04f)
                                    ? std::clamp<float>(1.0f - std::fabs(ny - skirt_y) * 9.0f, 0.0f, 1.0f)
                                    : 0.0f;
        const float rim_w = std::min<float>(1.0f, upper_rim * 0.92f + skirt_rim * 0.72f + apex_glow * 0.52f);

        const uint8_t cr = static_cast<uint8_t>(
            static_cast<float>(bell_col.r) + (static_cast<float>(rim_col.r) - static_cast<float>(bell_col.r)) * rim_w);
        const uint8_t cg = static_cast<uint8_t>(
            static_cast<float>(bell_col.g) + (static_cast<float>(rim_col.g) - static_cast<float>(bell_col.g)) * rim_w);
        const uint8_t cb = static_cast<uint8_t>(
            static_cast<float>(bell_col.b) + (static_cast<float>(rim_col.b) - static_cast<float>(bell_col.b)) * rim_w);

        const float body_a = 68.0f + 56.0f * apex_glow + 24.0f * rib * (1.0f - std::fabs(nx) * 0.5f) +
                             118.0f * upper_rim + 84.0f * skirt_rim;
        const int alpha = std::clamp<int>(static_cast<int>(body_a * aa), 0, 240);
        if (alpha > 4) {
          fast_pixel_blend(it, px, py, UiColor(cr, cg, cb), alpha);
        }
      } else if (ny <= 0.35f && d2 < 2.15f) {
        // Soft volumetric outer bioluminescent aura around the umbrella
        const float halo = ss_fast_exp_neg(exp_lut, std::max<float>(0.0f, d2 - 0.85f) * 2.1f);
        const int ha = static_cast<int>(halo * (34.0f + 14.0f * (pulse * 0.5f + 0.5f)));
        if (ha > 4) {
          fast_pixel_blend(it, px, py, bell_col, ha);
        }
      }
    }
  }
}

LATTER_HOT_PIXEL LATTER_SS_NOINLINE void render_screensaver_reef(Rgb565Surface &it, uint32_t now_ms) {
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

  // Drifting glowing plankton motes (behind jellyfish)
  const int motes = std::clamp<int>((SCREEN_W * SCREEN_H) / 6000, 28, 72);
  for (int i = 0; i < motes; ++i) {
    const uint32_t h = ss_hash_u32(0xBEEF00U + static_cast<uint32_t>(i) * 431U);
    const float mx = std::fmod(ss_hash_f01(h) + t * (0.015f + 0.02f * ss_hash_f01(h ^ 7U)), 1.0f) * static_cast<float>(SCREEN_W);
    const float my = std::fmod(ss_hash_f01(h ^ 0x33U) + 1.0f - std::fmod(t * (0.022f + 0.018f * ss_hash_f01(h ^ 9U)), 1.0f), 1.0f) * static_cast<float>(SCREEN_H);
    const float glow = 0.4f + 0.6f * std::sin(t * 2.1f + static_cast<float>(i));
    const UiColor mc = ((i & 3) == 0) ? UiColor(168, 134, 255) : UiColor(90, 248, 232);
    ui::draw_aa_disc(it, mx, my, 1.3f + 0.9f * glow, mc, static_cast<int>(glow * 165.0f));
  }

  // Pulsing animated bioluminescent umbrella jellyfish (2..4 scaled to viewport area)
  const int area = SCREEN_W * SCREEN_H;
  const int j_cnt = (area >= 480000) ? 4 : ((area >= 220000) ? 3 : 2);
  struct JellyPalette {
    UiColor bell;
    UiColor rim;
    UiColor tent;
  };
  static constexpr JellyPalette kJellyPal[4] = {
      {UiColor(36, 215, 255),  UiColor(175, 248, 255), UiColor(102, 128, 255)},
      {UiColor(208, 78, 255),  UiColor(255, 182, 250), UiColor(85, 210, 255)},
      {UiColor(55, 240, 195),  UiColor(192, 255, 236), UiColor(64, 175, 255)},
      {UiColor(252, 108, 186), UiColor(255, 206, 232), UiColor(165, 98, 255)},
  };
  for (int j = 0; j < j_cnt; ++j) {
    const float ph = static_cast<float>(j) * 2.15f + 0.6f;
    const float lane_x = (static_cast<float>(j) + 0.5f) / static_cast<float>(j_cnt);
    const float sway_x = std::sin(t * (0.28f + 0.05f * static_cast<float>(j)) + ph) *
                         static_cast<float>(SCREEN_W) * 0.11f;
    const float jx = static_cast<float>(SCREEN_W) * (0.18f + 0.64f * lane_x) + sway_x;
    const float pulse = std::sin(t * (1.55f + 0.16f * static_cast<float>(j)) + ph);
    const float base_r = std::max<float>(18.0f, canvas_f(((j_cnt == 2) ? 38.0f : 31.0f) + 6.0f * static_cast<float>(j & 1)));
    const float drift_y = std::cos(t * (0.22f + 0.04f * static_cast<float>(j)) + ph * 1.3f) *
                          static_cast<float>(SCREEN_H) * 0.14f;
    const float jy = static_cast<float>(SCREEN_H) * (0.40f + ((j & 1) == 0 ? -0.05f : 0.07f)) +
                     drift_y - pulse * base_r * 0.24f;
    const float tilt = std::cos(t * (0.28f + 0.05f * static_cast<float>(j)) + ph) * 0.24f;
    const auto &pal = kJellyPal[j & 3];

    draw_biolum_jellyfish(it, jx, jy, base_r, pulse, tilt, t, ph, pal.bell, pal.rim, pal.tent);
  }
}

// ==============================================================================
// 6. ORBITAL ORRERY — Solar system kinetic timepiece with smooth radial golden
//    sun, fast annulus orbit rings, 6 orbiting planets (Saturn's ring & Moon)
// ==============================================================================
LATTER_SS_NOINLINE void draw_solar_disc(Rgb565Surface &it, float cx, float cy,
                                        float sun_r, float pulse) {
  const float corona_r = sun_r * 2.15f * pulse;
  const int min_y = std::max(clip_y0(), static_cast<int>(std::floor(cy - corona_r - 1.0f)));
  const int max_y = std::min(clip_y1(), static_cast<int>(std::ceil(cy + corona_r + 1.0f)));
  const int min_x = std::max(0, static_cast<int>(std::floor(cx - corona_r - 1.0f)));
  const int max_x = std::min(SCREEN_W - 1, static_cast<int>(std::ceil(cx + corona_r + 1.0f)));
  if (min_y > max_y || min_x > max_x) return;

  const float corona_r2 = corona_r * corona_r;
  const float inv_sun_r = 1.0f / std::max<float>(1.0f, sun_r);
  const float *exp_lut = ss_exp_neg_lut();

  for (int py = min_y; py <= max_y; ++py) {
    const float dy = (static_cast<float>(py) + 0.5f) - cy;
    const float dy2 = dy * dy;
    if (dy2 >= corona_r2) continue;
    const float span = std::sqrt(corona_r2 - dy2);
    const int sx0 = std::max(min_x, static_cast<int>(std::floor(cx - span - 0.5f)));
    const int sx1 = std::min(max_x, static_cast<int>(std::ceil(cx + span - 0.5f)));
    for (int px = sx0; px <= sx1; ++px) {
      const float dx = (static_cast<float>(px) + 0.5f) - cx;
      const float dist = std::sqrt(dx * dx + dy2);
      const float u = dist * inv_sun_r;
      if (u <= 1.03f) {
        // Golden-amber photosphere with natural limb darkening & restrained warm cream-gold core (no harsh white)
        const float aa = std::clamp<float>((1.03f - u) * sun_r * 0.9f, 0.0f, 1.0f);
        const float core = std::max<float>(0.0f, 1.0f - u * u);
        const float warm_c = core * core;
        const uint8_t cr = static_cast<uint8_t>(218.0f + 37.0f * core);
        const uint8_t cg = static_cast<uint8_t>(118.0f + 86.0f * core + 24.0f * warm_c);
        const uint8_t cb = static_cast<uint8_t>(22.0f + 64.0f * core + 58.0f * warm_c);
        const int a = std::clamp<int>(static_cast<int>(aa * 255.0f), 0, 255);
        fast_pixel_blend(it, px, py, UiColor(cr, cg, cb), a);
      } else {
        // Soft exponential amber-orange corona halo
        const float halo = ss_fast_exp_neg(exp_lut, (u - 1.0f) * 2.55f);
        const int ha = static_cast<int>(halo * 64.0f);
        if (ha > 3) {
          fast_pixel_blend(it, px, py, UiColor(232, 128, 26), ha);
        }
      }
    }
  }
}

LATTER_HOT_PIXEL LATTER_SS_NOINLINE void render_screensaver_orrery(Rgb565Surface &it, int cx, int cy, uint32_t now_ms) {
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

  // Subtle orbital paths (uses 2-span annulus draw_aa_ring -> ~100x faster!)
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

  // Radiant golden-amber Sun with natural limb darkening and restrained core glow
  const float sun_r = std::max<float>(11.0f, std::min<float>(max_rx, max_ry) * 0.105f);
  const float pulse = 1.0f + 0.035f * std::sin(t * 1.9f);
  draw_solar_disc(it, cxf, cyf, sun_r, pulse);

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
    ui::draw_aa_disc(it, px, py, pr * 1.45f, pl.col, 44);
    ui::draw_aa_disc(it, px, py, pr, pl.col, 255);
    ui::draw_aa_disc(it, px - pr * 0.24f, py - pr * 0.24f, pr * 0.34f, UiColor(255, 252, 242), 82);

    if (pl.has_moon) {
      const float ma = t * 2.1f;
      const float mr = pr * 2.15f;
      ui::draw_aa_disc(it, px + mr * std::cos(ma), py + mr * std::sin(ma),
                       std::max(1.6f, pr * 0.32f), UiColor(216, 224, 236), 230);
    }
  }
}

// ==============================================================================
// 7. PRISM SILK — Deep jewel-toned iridescent silk interference ribbons (PPA field)
//    slowly evolving across 5 complementary 2-color palettes with filmic highlight roll-off
// ==============================================================================
LATTER_HOT_PIXEL LATTER_SS_NOINLINE void render_screensaver_prism_silk(Rgb565Surface &it, uint32_t now_ms) {
  uint16_t *field = acquire_ss_field_buf();
  if (field == nullptr) {
    frame_base(it, UiColor(4, 5, 12));
    return;
  }

  const float t = static_cast<float>(now_ms) * 0.001f;

  // 5 rich complementary 2-color silk duos smoothly evolving over ~3.3 min full cycle
  struct SilkPair {
    float ar, ag, ab;
    float br, bg, bb;
  };
  static constexpr SilkPair kSilkPalettes[5] = {
      { 28.0f, 178.0f, 224.0f,  208.0f,  56.0f, 152.0f},  // Electric Cyan + Deep Rose-Magenta
      { 24.0f, 186.0f, 146.0f,  218.0f, 112.0f,  54.0f},  // Deep Emerald-Teal + Warm Coral-Amber
      {124.0f,  72.0f, 228.0f,  216.0f, 168.0f,  58.0f},  // Royal Indigo-Violet + Warm Gold
      { 36.0f, 118.0f, 226.0f,  206.0f,  92.0f, 112.0f},  // Ocean Sapphire + Copper Rose
      {176.0f,  68.0f, 214.0f,   34.0f, 192.0f, 198.0f},  // Vivid Orchid + Arctic Aqua
  };
  const float pal_pos = std::fmod(t * 0.025f, 5.0f);
  const int p0 = static_cast<int>(pal_pos) % 5;
  const int p1 = (p0 + 1) % 5;
  const float frac = pal_pos - std::floor(pal_pos);
  const float blend = 0.5f - 0.5f * std::cos(frac * 3.1415926f);

  const float colA_r = kSilkPalettes[p0].ar + (kSilkPalettes[p1].ar - kSilkPalettes[p0].ar) * blend;
  const float colA_g = kSilkPalettes[p0].ag + (kSilkPalettes[p1].ag - kSilkPalettes[p0].ag) * blend;
  const float colA_b = kSilkPalettes[p0].ab + (kSilkPalettes[p1].ab - kSilkPalettes[p0].ab) * blend;
  const float colB_r = kSilkPalettes[p0].br + (kSilkPalettes[p1].br - kSilkPalettes[p0].br) * blend;
  const float colB_g = kSilkPalettes[p0].bg + (kSilkPalettes[p1].bg - kSilkPalettes[p0].bg) * blend;
  const float colB_b = kSilkPalettes[p0].bb + (kSilkPalettes[p1].bb - kSilkPalettes[p0].bb) * blend;

  // Muted third iridescent harmonic (blends the 2 active hues without washing overlaps to flat white)
  const float colM_r = (colA_r + colB_r) * 0.19f;
  const float colM_g = (colA_g + colB_g) * 0.19f;
  const float colM_b = (colA_b + colB_b) * 0.19f;

  auto tone_silk = [](float x) noexcept -> float {
    // Filmic Reinhard shoulder: preserves deep jewel color saturation even where ribbons cross
    if (x <= 0.0f) return 0.0f;
    return (x * 218.0f) / (x + 215.0f);
  };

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

      const float f1 = ss_fast_exp_neg(exp_lut, s1 * s1 * 6.2f) * 0.88f;
      const float f2 = ss_fast_exp_neg(exp_lut, s2 * s2 * 7.0f) * 0.88f;
      const float f3 = ss_fast_exp_neg(exp_lut, s3 * s3 * 5.4f);

      const float hr = 4.0f + colA_r * f1 + colB_r * f2 + colM_r * f3;
      const float hg = 5.0f + colA_g * f1 + colB_g * f2 + colM_g * f3;
      const float hb = 11.0f + colA_b * f1 + colB_b * f2 + colM_b * f3;
      row[gx] = encode_dithered_hw_rgb565(tone_silk(hr), tone_silk(hg), tone_silk(hb), gx, gy);
    }
  }
  blit_ss_field_fullscreen(it, field, kSsFieldW, kSsFieldH);
}

// ==============================================================================
// 8. RAIN ON GLASS — Subtle 2-color slowly shifting bokeh windowpane (PPA field)
//    + organic gravity-pulled teardrop raindrops & evaporating micro-bead trails
// ==============================================================================
// Direct -O2 refractive water teardrop / glass bead rasterizer (single tight pass per drop)
LATTER_SS_NOINLINE void draw_glass_raindrop(Rgb565Surface &it, float cx, float cy,
                                            float rx, float ry, bool is_teardrop,
                                            UiColor tint_warm, UiColor tint_cool) {
  const float pad_x = rx * 1.28f + 1.5f;
  const float pad_y = ry * 1.18f + 1.5f;
  const int min_y = std::max(clip_y0(), static_cast<int>(std::floor(cy - pad_y)));
  const int max_y = std::min(clip_y1(), static_cast<int>(std::ceil(cy + pad_y)));
  const int min_x = std::max(0, static_cast<int>(std::floor(cx - pad_x)));
  const int max_x = std::min(SCREEN_W - 1, static_cast<int>(std::ceil(cx + pad_x)));
  if (min_y > max_y || min_x > max_x) return;

  const float inv_ry = 1.0f / std::max<float>(1.0f, ry);

  for (int py = min_y; py <= max_y; ++py) {
    const float dy = (static_cast<float>(py) + 0.5f) - cy;
    const float u = dy * inv_ry;  // -1 (top) .. +1 (bottom)
    if (u < -1.08f || u > 1.12f) continue;

    // Teardrop contour: tapered narrower upper neck, heavier gravity-sagged lower belly
    const float u_cl = std::clamp<float>(u, -0.999f, 0.999f);
    const float profile = std::sqrt(std::max<float>(0.0f, 1.0f - u_cl * u_cl));
    const float taper = is_teardrop ? (0.86f + 0.34f * u_cl) : (0.98f + 0.06f * u_cl);
    const float hw = std::max<float>(0.35f, rx * profile * taper);
    const float inv_hw = 1.0f / hw;

    const int sx0 = std::max(min_x, static_cast<int>(std::floor(cx - hw - 1.5f)));
    const int sx1 = std::min(max_x, static_cast<int>(std::ceil(cx + hw + 1.5f)));

    for (int px = sx0; px <= sx1; ++px) {
      const float dx = (static_cast<float>(px) + 0.5f) - cx;
      const float nx = dx * inv_hw;
      const float edge_dist = (1.0f - std::fabs(nx)) * hw;

      // Subtle dark contact shadow right under the lower belly of the drop
      if (u > 0.25f && u <= 1.12f && (edge_dist <= 0.0f || u > 0.98f)) {
        const float sd = std::sqrt(nx * nx + (u - 0.10f) * (u - 0.10f));
        if (sd > 0.96f && sd < 1.18f) {
          const int sa = static_cast<int>((1.18f - sd) * 260.0f);
          if (sa > 5) fast_pixel_blend(it, px, py, UiColor(4, 7, 14), sa);
        }
        continue;
      }
      if (u < -1.0f || u > 1.0f || edge_dist <= -0.5f) continue;

      const float aa = std::clamp<float>(edge_dist + 0.65f, 0.0f, 1.0f);
      if (aa <= 0.02f) continue;

      // Physical glass-lens shading:
      // - Upper crown slightly darker (sky/glass occlusion)
      // - Bright curved lower-belly refracted caustic (convex water lens focuses backdrop light)
      // - Crisp pinpoint specular highlight at upper-left
      const float rim_mask = std::clamp<float>(1.0f - edge_dist * 0.58f, 0.0f, 1.0f);
      const float belly = std::clamp<float>((u - 0.15f) * 1.25f, 0.0f, 1.0f) * (1.0f - nx * nx * 0.55f);
      const float spec_dx = nx + 0.34f;
      const float spec_dy = u + 0.34f;
      const float spec_d2 = spec_dx * spec_dx + spec_dy * spec_dy;
      const float spec = (spec_d2 < 0.14f) ? (1.0f - spec_d2 / 0.14f) : 0.0f;

      if (spec > 0.28f) {
        const int a = std::clamp<int>(static_cast<int>((140.0f + 110.0f * spec) * aa), 0, 248);
        fast_pixel_blend(it, px, py, UiColor(246, 250, 255), a);
      } else if (belly > 0.18f) {
        // Warm/cool refracted lower meniscus glow
        const uint8_t mr = static_cast<uint8_t>(std::min<int>(255, 130 + static_cast<int>(tint_warm.r) / 2));
        const uint8_t mg = static_cast<uint8_t>(std::min<int>(255, 152 + static_cast<int>(tint_warm.g) / 3));
        const uint8_t mb = static_cast<uint8_t>(std::min<int>(255, 178 + static_cast<int>(tint_cool.b) / 4));
        const int a = std::clamp<int>(static_cast<int>((52.0f + 115.0f * belly + 38.0f * rim_mask) * aa), 0, 210);
        fast_pixel_blend(it, px, py, UiColor(mr, mg, mb), a);
      } else if (u < -0.15f && rim_mask > 0.35f) {
        // Subtle dark upper refraction edge
        const int a = std::clamp<int>(static_cast<int>(78.0f * rim_mask * aa), 0, 120);
        fast_pixel_blend(it, px, py, UiColor(6, 10, 18), a);
      } else {
        // Translucent cool glass interior + soft meniscus rim
        const uint8_t gr = static_cast<uint8_t>(118 + static_cast<int>(tint_cool.r) / 4);
        const uint8_t gg = static_cast<uint8_t>(148 + static_cast<int>(tint_cool.g) / 4);
        const uint8_t gb = static_cast<uint8_t>(182 + static_cast<int>(tint_cool.b) / 4);
        const int a = std::clamp<int>(static_cast<int>((36.0f + 68.0f * rim_mask) * aa), 0, 145);
        fast_pixel_blend(it, px, py, UiColor(gr, gg, gb), a);
      }
    }
  }
}

LATTER_HOT_PIXEL LATTER_SS_NOINLINE void render_screensaver_rain_glass(Rgb565Surface &it, uint32_t now_ms) {
  uint16_t *field = acquire_ss_field_buf();
  if (field == nullptr) {
    frame_base(it, UiColor(6, 10, 18));
    return;
  }

  const float t = static_cast<float>(now_ms) * 0.001f;

  // Subtle 2-color nocturnal bokeh palette that slowly drifts across 4 harmonious 2-color moods
  // (never more than 2 colors visible at once)
  struct MoodPair {
    float ar, ag, ab;
    float br, bg, bb;
  };
  static constexpr MoodPair kMoods[4] = {
      {210.0f, 142.0f, 72.0f,   56.0f, 114.0f, 178.0f},  // Warm Streetlamp Amber + Deep Slate-Blue
      { 60.0f, 148.0f, 188.0f,  98.0f,  90.0f, 168.0f},  // Cool Rain Cyan + Soft Dusk Indigo
      {214.0f, 162.0f, 88.0f,   52.0f, 128.0f, 148.0f},  // Distant Gold + Muted Midnight Teal
      {168.0f,  92.0f, 128.0f,  58.0f, 118.0f, 182.0f},  // Soft Dusk Rose-Mauve + Cool Night Blue
  };
  const float mood_pos = std::fmod(t * 0.022f, 4.0f);
  const int m0 = static_cast<int>(mood_pos) & 3;
  const int m1 = (m0 + 1) & 3;
  const float frac = mood_pos - std::floor(mood_pos);
  const float blend = 0.5f - 0.5f * std::cos(frac * 3.1415926f);

  const float colA_r = kMoods[m0].ar + (kMoods[m1].ar - kMoods[m0].ar) * blend;
  const float colA_g = kMoods[m0].ag + (kMoods[m1].ag - kMoods[m0].ag) * blend;
  const float colA_b = kMoods[m0].ab + (kMoods[m1].ab - kMoods[m0].ab) * blend;
  const float colB_r = kMoods[m0].br + (kMoods[m1].br - kMoods[m0].br) * blend;
  const float colB_g = kMoods[m0].bg + (kMoods[m1].bg - kMoods[m0].bg) * blend;
  const float colB_b = kMoods[m0].bb + (kMoods[m1].bb - kMoods[m0].bb) * blend;

  struct BokehOrb {
    float x;
    float y;
    float inv_r2;
    float gain;
    float cr;
    float cg;
    float cb;
  };
  // 6 organic frosty-window streetlights (strictly 2 active hues, zero quadrant symmetry):
  //   0..3 = varied-size ambient/streetlamp pools (large diffuse wash -> tighter distant lamp)
  //          that slowly breathe and gently re-seed placement/size/hue over 46..74 s cycles
  //   4..5 = slow distant passing lights drifting softly across the lower/mid street horizon
  BokehOrb orbs[6]{};
  static constexpr float kLampPeriod[4] = {48.0f, 59.0f, 67.0f, 74.0f};
  static constexpr float kLampRMin[4]   = {0.32f, 0.20f, 0.16f, 0.12f};
  static constexpr float kLampRSpan[4]  = {0.10f, 0.08f, 0.07f, 0.05f};
  static constexpr float kLampGain[4]   = {0.22f, 0.25f, 0.26f, 0.28f};

  for (int k = 0; k < 4; ++k) {
    const float phase_off = ss_hash_f01(0xB0C400U + static_cast<uint32_t>(k) * 197U);
    const float cyc_f = t / kLampPeriod[k] + phase_off;
    const uint32_t cyc_id = static_cast<uint32_t>(std::floor(cyc_f));
    const float u_c = cyc_f - std::floor(cyc_f);
    // Smooth fade-in/out across each long cycle so lights organically evolve without snapping
    const float env = std::sin(u_c * 3.1415926f);
    const float smooth_env = env * env;

    const uint32_t h = ss_hash_u32(0x7A3100U + static_cast<uint32_t>(k) * 997U + cyc_id * 7919U);
    const float bx = 0.08f + 0.84f * ss_hash_f01(h ^ 0x11U) +
                     0.025f * std::sin(t * (0.08f + 0.03f * static_cast<float>(k)) + static_cast<float>(k));
    const float by = 0.14f + 0.72f * ss_hash_f01(h ^ 0x29U) +
                     0.018f * std::cos(t * (0.07f + 0.02f * static_cast<float>(k)) + static_cast<float>(k) * 1.7f);
    const float rad = kLampRMin[k] + kLampRSpan[k] * ss_hash_f01(h ^ 0x43U);
    const float breath = 0.80f + 0.20f * std::sin(t * (0.28f + 0.09f * static_cast<float>(k)) +
                                                  ss_hash_f01(h ^ 0x61U) * 6.283185f);
    // Pick strictly from the 2 active mood colors (non-alternating hashed assignment)
    const bool use_a = (k == 0) ? true : ((k == 1) ? false : ((h & 1U) == 0U));
    orbs[k] = {
        bx,
        by,
        1.0f / (rad * rad),
        kLampGain[k] * (0.18f + 0.82f * smooth_env) * breath,
        use_a ? colA_r : colB_r,
        use_a ? colA_g : colB_g,
        use_a ? colA_b : colB_b,
    };
  }

  for (int p = 0; p < 2; ++p) {
    const float period = (p == 0) ? 29.0f : 41.0f;
    const float cyc_f = t / period + (p == 0 ? 0.17f : 0.63f);
    const uint32_t cyc_id = static_cast<uint32_t>(std::floor(cyc_f));
    const float u_c = cyc_f - std::floor(cyc_f);
    const float env = std::sin(u_c * 3.1415926f);

    const uint32_t h = ss_hash_u32(0xC52000U + static_cast<uint32_t>(p) * 613U + cyc_id * 5381U);
    const bool go_right = ((h & 2U) == 0U);
    const float px = go_right ? (-0.08f + 1.16f * u_c) : (1.08f - 1.16f * u_c);
    const float py = 0.36f + 0.44f * ss_hash_f01(h ^ 0x35U);
    const float rad = 0.11f + 0.08f * ss_hash_f01(h ^ 0x57U);
    const bool use_a = ((h & 1U) == 0U);
    orbs[4 + p] = {
        px,
        py,
        1.0f / (rad * rad),
        0.24f * env * env,
        use_a ? colA_r : colB_r,
        use_a ? colA_g : colB_g,
        use_a ? colA_b : colB_b,
    };
  }

  const float *exp_lut = ss_exp_neg_lut();
  for (int gy = 0; gy < kSsFieldH; ++gy) {
    const float v = static_cast<float>(gy) / static_cast<float>(kSsFieldH - 1);
    uint16_t *row = field + static_cast<size_t>(gy) * static_cast<size_t>(kSsFieldW);
    for (int gx = 0; gx < kSsFieldW; ++gx) {
      const float u = static_cast<float>(gx) / static_cast<float>(kSsFieldW - 1);
      // Subtle static frosty-glass diffusion micro-grain
      const float frost = (ss_hash_f01(static_cast<uint32_t>(gx) * 73U + static_cast<uint32_t>(gy) * 197U) - 0.5f) * 4.5f;
      float r = 5.0f + 5.5f * (1.0f - v) + frost * 0.6f;
      float g = 8.0f + 6.5f * (1.0f - v) + frost * 0.8f;
      float b = 14.0f + 9.5f * (1.0f - v) + frost;
      for (int k = 0; k < 6; ++k) {
        if (orbs[k].gain <= 0.01f) continue;
        const float dx = u - orbs[k].x;
        const float dy = v - orbs[k].y;
        const float d2 = (dx * dx + dy * dy) * orbs[k].inv_r2;
        if (d2 < 2.8f) {
          const float w = ss_fast_exp_neg(exp_lut, d2 * 1.48f) * orbs[k].gain;
          r += orbs[k].cr * w;
          g += orbs[k].cg * w;
          b += orbs[k].cb * w;
        }
      }
      row[gx] = encode_dithered_hw_rgb565(std::clamp<float>(r, 0.0f, 255.0f),
                                         std::clamp<float>(g, 0.0f, 255.0f),
                                         std::clamp<float>(b, 0.0f, 255.0f), gx, gy);
    }
  }
  blit_ss_field_fullscreen(it, field, kSsFieldW, kSsFieldH);

  const UiColor tint_a(static_cast<uint8_t>(std::clamp<float>(colA_r, 0.0f, 255.0f)),
                       static_cast<uint8_t>(std::clamp<float>(colA_g, 0.0f, 255.0f)),
                       static_cast<uint8_t>(std::clamp<float>(colA_b, 0.0f, 255.0f)));
  const UiColor tint_b(static_cast<uint8_t>(std::clamp<float>(colB_r, 0.0f, 255.0f)),
                       static_cast<uint8_t>(std::clamp<float>(colB_g, 0.0f, 255.0f)),
                       static_cast<uint8_t>(std::clamp<float>(colB_b, 0.0f, 255.0f)));

  // Organic gravity-pulled rain droplets + evaporating residual micro-bead trails (zero stick lines!)
  const int drop_cnt = std::clamp<int>((SCREEN_W * SCREEN_H) / 8400, 22, 54);
  const float d_scale = std::clamp<float>(static_cast<float>(SCREEN_MIN_DIM) / 466.0f, 0.78f, 1.50f);

  for (int i = 0; i < drop_cnt; ++i) {
    const uint32_t h = ss_hash_u32(0x9A1400U + static_cast<uint32_t>(i) * 613U);
    const bool runner = ((i % 4) == 0);
    const float ph = ss_hash_f01(h ^ 0x2DU) * 6.283185f;
    const float base_x = (0.06f + 0.88f * ss_hash_f01(h ^ 0x42U)) * static_cast<float>(SCREEN_W);

    if (!runner) {
      // Stationary condensation micro-beads clinging to the glass
      const float sy = (0.06f + 0.88f * ss_hash_f01(h ^ 0x19U)) * static_cast<float>(SCREEN_H);
      const float rx = (1.5f + 1.8f * ss_hash_f01(h ^ 0x77U)) * d_scale;
      const float ry = rx * (1.04f + 0.14f * ss_hash_f01(h ^ 0x91U));
      draw_glass_raindrop(it, base_x, sy, rx, ry, false, tint_a, tint_b);
      continue;
    }

    // Strictly monotonic downward gravity stick-slip slide (base_speed >= 0.048 > 0.036 -> pauses/surges, never climbs!)
    const float base_speed = 0.048f + 0.062f * ss_hash_f01(h);
    const float y_prog = ss_hash_f01(h ^ 0x19U) + t * base_speed + 0.040f * std::sin(t * 0.85f + ph);
    const float y_norm = std::fmod(y_prog + 100.0f, 1.18f) - 0.09f;
    const float y = y_norm * static_cast<float>(SCREEN_H);
    // Nearly vertical gravity path (at most +/-1.5 px gentle gradual drift over the entire screen)
    const float drift_x = std::sin(y_norm * 3.1f + ph) * 1.5f * d_scale;
    const float x = base_x + drift_x;

    const float rx = (3.1f + 2.0f * ss_hash_f01(h ^ 0x77U)) * d_scale;
    const float ry = rx * (1.65f + 0.25f * ss_hash_f01(h ^ 0xA3U));
    if (y < -ry * 2.0f || y > static_cast<float>(SCREEN_H) + ry * 2.0f) continue;

    // 5..6 tiny evaporating residual micro-beads left behind on the wet path (zero straight lines!)
    for (int b = 1; b <= 6; ++b) {
      const uint32_t bh = ss_hash_u32(h ^ (static_cast<uint32_t>(b) * 131U));
      const float gap_n = (static_cast<float>(b) * 0.022f + 0.011f * ss_hash_f01(bh));
      const float by_norm = y_norm - gap_n;
      if (by_norm < -0.02f) continue;
      const float by = by_norm * static_cast<float>(SCREEN_H);
      const float bx = base_x + std::sin(by_norm * 3.1f + ph) * 1.5f * d_scale +
                       (ss_hash_f01(bh ^ 0x17U) - 0.5f) * 1.2f * d_scale;
      const float fade = std::clamp<float>(1.0f - static_cast<float>(b) / 7.2f, 0.12f, 1.0f);
      const float br = std::max<float>(0.85f, rx * (0.20f + 0.16f * ss_hash_f01(bh ^ 0x51U)) * (0.55f + 0.45f * fade));
      const int ba = static_cast<int>(fade * 98.0f);
      ui::draw_aa_disc(it, bx, by, br, UiColor(186, 214, 238), ba);
      if (br >= 1.2f) {
        fast_pixel_blend(it, static_cast<int>(bx), static_cast<int>(by + br * 0.4f),
                         UiColor(242, 248, 255), static_cast<int>(fade * 125.0f));
      }
    }

    draw_glass_raindrop(it, x, y, rx, ry, true, tint_a, tint_b);
  }
}

void render_screensaver_corner_clock(Rgb565Surface &it, const UiFrameContext &ctx,
                                     const SystemTakeoverState &st, int drift_x, int drift_y) {
  char corner_time[16];
  if (ctx.now.is_valid()) {
    format_time_hhmm(ctx.now.hour, ctx.now.minute, st.is_24h_format, corner_time, sizeof(corner_time));
  } else {
    std::snprintf(corner_time, sizeof(corner_time), "%s", kUnknownGlyph);
  }
  const UiFontView clk_font = (ctx.font_chrono_time != nullptr) ? ctx.font_chrono_time : ctx.font_date;
#if LATTER_ROUND_DISPLAY
  const int clk_x = st.cx + drift_x;
  const int clk_y = SCREEN_H - dp_px(58) + drift_y;
  const UiTextAlign align = UiTextAlign::CENTER;
#else
  const int clk_y = SCREEN_H - ((LATTER_CORNER_R >= 64) ? dp_px(40) : dp_px(28)) + drift_y;
  const int safe_half = circle_half_span(clk_y, dp_px(16));
  const int clk_x = st.cx + safe_half + drift_x;
  const UiTextAlign align = UiTextAlign::CENTER_RIGHT;
#endif
  fast_print(it, clk_x + 2, clk_y + 2, clk_font, kChromeShadow, align, corner_time);
  fast_print(it, clk_x + 1, clk_y + 1, clk_font, kChromeShadow, align, corner_time);
  fast_print(it, clk_x, clk_y, clk_font, st.col_white, align, corner_time);
}

LATTER_SS_NOINLINE bool render_screensaver_camera_view(Rgb565Surface &it, const UiFrameContext &ctx,
                                                       const SystemTakeoverState &st,
                                                       int drift_x, int drift_y) {
  const auto &cs = cameras_state();
  const auto &prefs = ctx.prefs();
  const auto &rs = ctx.state();
  if (cs.records.empty() ||
      (cs.camera_stream_url.empty() && cs.camera_snapshot_url.empty() && cs.camera_grid_url.empty())) {
    return false;
  }
  const ScreensaverCameraSelection sel = resolve_screensaver_camera_targets(
      cs.records, cs.screensaver_cameras, st.screensaver_camera_layout);
  if (sel.count <= 0) {
    return false;
  }
  if (sel.is_grid && cs.camera_grid_url.empty()) {
    return false;
  }
  if (!sel.is_grid && cs.camera_stream_url.empty() && cs.camera_snapshot_url.empty()) {
    return false;
  }

  const bool want_fill = sel.is_grid ? true : (prefs.camera_framing == 1U);
  const CameraRect vp = want_fill
                            ? CameraRect{0, 0, SCREEN_W, SCREEN_H}
                            : compute_uncropped_video_viewport(
                                  SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, false);
  auto &rs_mut = runtime_state();
  rs_mut.cameras.video_y0 = vp.y0;
  rs_mut.cameras.video_y1 = vp.y1();

  const bool snapshot_mode = screensaver_camera_uses_snapshots(rs, prefs, cs);
  const bool clip_round = want_fill && (LATTER_ROUND_DISPLAY != 0);
  if (want_fill && (LATTER_ROUND_DISPLAY == 0)) {
    frame_base_skip();
  } else {
    frame_base(it, st.col_black);
  }

  bool drew_live = false;
  if (!snapshot_mode) {
    ScopedVideoFrame frame;
    if (frame.valid()) {
      drew_live = blit_rgb565_fitted_frame(it, frame.data(), frame.width(), frame.height(),
                                           vp, want_fill, clip_round);
    }
  }
  if (!drew_live && snapshot_mode && ctx.camera_snapshot_art.valid()) {
    const bool snap_matches =
        sel.is_grid
            ? (rs.cameras.loaded_snapshot_is_grid && rs.cameras.loaded_snapshot_grid_page == -1)
            : (!rs.cameras.loaded_snapshot_is_grid && rs.cameras.loaded_snapshot_entity == sel.entity_ids[0]);
    if (snap_matches) {
      drew_live = blit_rgb565_fitted_frame(it, ctx.camera_snapshot_art.data,
                                           ctx.camera_snapshot_art.width, ctx.camera_snapshot_art.height,
                                           vp, want_fill, clip_round);
    }
  }

  if (!drew_live) {
    fill_rect_row_major(it, vp.x0, vp.y0, vp.w, vp.h, st.col_black);
    const char *st_lbl =
        snapshot_mode
            ? "Loading..."
            : ((video_client().state() == VideoStreamState::ERROR) ? "Unavailable" : "Connecting...");
    const int cam_icon_r = dp_px(16);
    render_mdi_icon(it, "mdi:video", vp.cx(), vp.cy() - dp_px(10),
                    std::max<int>(12, 2 * cam_icon_r), st.col_slate, false, "mdi:cctv");
    fast_print(it, vp.cx(), vp.cy() + dp_px(16), ctx.font_micro, st.col_slate, UiTextAlign::CENTER, st_lbl);
  }

  if (sel.is_grid) {
    const int mid_x = vp.x0 + vp.w / 2;
    const int mid_y = vp.y0 + vp.h / 2;
    fill_rect_row_major(it, std::max(0, mid_x - 1), vp.y0, 2, vp.h, st.col_black);
    fill_rect_row_major(it, vp.x0, std::max(0, mid_y - 1), vp.w, 2, st.col_black);
  }

  if (st.screensaver_camera_clock) {
    render_screensaver_corner_clock(it, ctx, st, drift_x, drift_y);
  }
  return true;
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
  nixie_cache_drop();
  split_flap_cache_drop();
}

void render_docked_screensaver(Rgb565Surface &it, const UiFrameContext &ctx,
                               const SystemTakeoverState &st) {
  const int cx = st.cx;
  const int cy = st.cy;
  const uint32_t now_ms = st.now_ms;
  const UiStrView ss_style = st.screensaver_style_opt;
  const auto &rs = ctx.state();
  const auto &prefs = ctx.prefs();

  static uint32_t s_last_ss_style_hash = 0U;
  uint32_t ss_h = 2166136261U;
  for (size_t i = 0; i < ss_style.size(); ++i) {
    ss_h = (ss_h ^ static_cast<unsigned char>(ss_style.data()[i])) * 16777619U;
  }
  if (s_last_ss_style_hash != 0U && s_last_ss_style_hash != ss_h) {
    release_screensaver_heavy_buffers();
  }
  s_last_ss_style_hash = ss_h;

  static constexpr int8_t kMicroOrbit[12] = {-3, -2, -1, 0, 1, 2, 3, 2, 1, 0, -1, -2};
  const uint32_t min_idx = ctx.now.is_valid()
                               ? static_cast<uint32_t>(ctx.now.hour * 60 + ctx.now.minute)
                               : (now_ms / 60000U);
  const int drift_x = static_cast<int>(kMicroOrbit[min_idx % 12U]);
  const int drift_y = static_cast<int>(kMicroOrbit[(min_idx + 3U) % 12U]);

  if (ss_style == "photo_frame") {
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
        render_screensaver_corner_clock(it, ctx, st, drift_x, drift_y);
      }
      return;
    }
    // Graceful fallback to Clock Face until Photo Frame image finishes downloading.
  }

  if (ss_style == "camera_view") {
    if (render_screensaver_camera_view(it, ctx, st, drift_x, drift_y)) {
      return;
    }
    // Graceful fallback to Clock Face when no cameras are configured.
  }

  if (ss_style == "clock_face" || ss_style == "photo_frame" || ss_style == "camera_view") {
    const ClockRenderMode mode =
        is_bedtime_standby_screensaver(prefs, rs, now_ms) ? ClockRenderMode::Bedtime : ClockRenderMode::Screensaver;
    const uint8_t ss_face = effective_screensaver_clock_face(prefs, rs, now_ms);
    render_clock_face(it, ctx, ss_face, mode);
    return;
  }

  const bool plugged_in = (LATTER_IS_STATIONARY != 0) || !LATTER_HAS_BATTERY ||
                          rs.hw_usb_connected || rs.showcase.is_active(now_ms);

  if (ss_style == "starfield") {
    render_screensaver_starfield(it, cx, cy, now_ms, plugged_in);
  } else if (ss_style == "digital_rain") {
    render_screensaver_digital_rain(it, ctx, now_ms);
  } else if (ss_style == "fireworks") {
    render_screensaver_fireworks(it, now_ms);
  } else if (ss_style == "bioluminescent_reef") {
    render_screensaver_reef(it, now_ms);
  } else if (ss_style == "orbital_orrery") {
    render_screensaver_orrery(it, cx, cy, now_ms);
  } else if (ss_style == "prism_silk") {
    render_screensaver_prism_silk(it, now_ms);
  } else if (ss_style == "rain_on_glass") {
    render_screensaver_rain_glass(it, now_ms);
  } else {
    render_screensaver_aurora(it, now_ms);
  }
}

}  // namespace latter_ui
