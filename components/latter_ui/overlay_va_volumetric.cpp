#include "overlay_va_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace latter_ui::va_detail {
using namespace latter_core;

namespace {

// Trait-based coarse volumetric resolution (zero chip-ID branching).
// 128 = 16 * 8, 96 = 16 * 6 -> exact Q4 (1/16) scale factors for hardware 2D PPA.
constexpr int kVolGridN = (LATTER_PSRAM_MB >= 16 && SCREEN_MIN_DIM >= 600) ? 128 : 96;

// Compact 8-byte polar cell (131 KiB at 128x128 -> fits completely inside P4's 256 KiB L2 cache);
// (u, v, r2) are computed in registers so outside-disc cells skip PSRAM polar reads completely.
struct VolPolarCell {
  float r;
  float ang;
};
static_assert(sizeof(VolPolarCell) == 8, "VolPolarCell must stay 8 bytes for L2 residency");

inline float fast_sqrt_vol(float x) noexcept {
  if (x <= 0.0f) return 0.0f;
  uint32_t i = 0U;
  std::memcpy(&i, &x, sizeof(i));
  i = 0x5f375a86U - (i >> 1);
  float y = 0.0f;
  std::memcpy(&y, &i, sizeof(y));
  y = y * (1.5f - 0.5f * x * y * y);
  return x * y;
}

struct VaVolumetricBuffers {
  VolPolarCell *polar = nullptr;      // kVolGridN * kVolGridN cached polar geometry
  uint16_t *vol_sprite_hw = nullptr;  // 64-byte-aligned kVolGridN * kVolGridN hardware RGB565
  uint8_t *grid_a_u8 = nullptr;       // kVolGridN * kVolGridN Q2 (0..252) scalar field A
  uint8_t *grid_b_u8 = nullptr;       // kVolGridN * kVolGridN Q2 (0..252) scalar field B
  uint16_t *nebula_pal_hw = nullptr;  // 64 * 64 pre-mapped hardware RGB565
  float *gran_tile = nullptr;         // 64 * 64 seamless solar granulation tile
  float *sphere_warp = nullptr;       // 256-entry arcsin(rho)/rho LUT
  float *limb_lut = nullptr;          // 256-entry photosphere limb-darkening LUT
  float *exp_neg_lut = nullptr;       // 256-entry exp(-x) LUT for x in [0..8]
  UiColor *solar_core_rgb = nullptr;  // 256-entry mapped photosphere palette
  uint16_t *solar_halo_raw = nullptr; // 64-entry mapped raw RGB565 corona LUT
  uint16_t *emerald_raw = nullptr;    // 64-entry mapped raw RGB565 aurora LUT
  UiColor *solar_halo_rgb = nullptr;  // 64-entry mapped RGB for feather blend
  UiColor *emerald_rgb = nullptr;     // 64-entry mapped RGB for feather blend
  float *scratch_lut_a = nullptr;     // 128-entry PSRAM 1D radial LUT A (off loopTask stack)
  float *scratch_lut_b = nullptr;     // 128-entry PSRAM 1D radial LUT B (off loopTask stack)
  float *ang_luts = nullptr;          // 3 x 257-entry PSRAM 1D angular LUTs (3 KB, off stack)
};

VaVolumetricBuffers &va_vol_buffers() noexcept {
  static VaVolumetricBuffers bufs{};
  return bufs;
}

void va_volumetric_cache_drop() noexcept {
  auto &b = va_vol_buffers();
  auto release = [](auto *&ptr) noexcept {
    if (ptr != nullptr) {
      ui_psram_free(ptr);
      ptr = nullptr;
    }
  };
  release(b.polar);
  release(b.vol_sprite_hw);
  release(b.grid_a_u8);
  release(b.grid_b_u8);
  release(b.nebula_pal_hw);
  release(b.gran_tile);
  release(b.sphere_warp);
  release(b.limb_lut);
  release(b.exp_neg_lut);
  release(b.solar_core_rgb);
  release(b.solar_halo_raw);
  release(b.emerald_raw);
  release(b.solar_halo_rgb);
  release(b.emerald_rgb);
  release(b.scratch_lut_a);
  release(b.scratch_lut_b);
  release(b.ang_luts);
}

struct VaVolumetricPsramEvictorRegistrar {
  VaVolumetricPsramEvictorRegistrar() noexcept {
    register_psram_cache_evictor(&va_volumetric_cache_drop, true);
  }
};
const VaVolumetricPsramEvictorRegistrar kVaVolumetricPsramEvictorRegistrar{};

}  // namespace

void drop_va_volumetric_buffers() noexcept {
  va_volumetric_cache_drop();
}

namespace {

inline uint16_t pack_raw_rgb565(UiColor c) noexcept {
  return static_cast<uint16_t>(((static_cast<uint16_t>(c.r) & 0xF8U) << 8) |
                               ((static_cast<uint16_t>(c.g) & 0xFCU) << 3) |
                               (static_cast<uint16_t>(c.b) >> 3));
}

bool ensure_vol_grids(VaVolumetricBuffers &b) noexcept {
  constexpr size_t kCells = static_cast<size_t>(kVolGridN) * static_cast<size_t>(kVolGridN);
  static_assert((kVolGridN % 2) == 0, "kVolGridN must be even for 4-quadrant symmetric polar init");
  if (b.polar == nullptr) {
    b.polar = static_cast<VolPolarCell *>(ui_psram_calloc(kCells, sizeof(VolPolarCell)));
    if (b.polar == nullptr) return false;
    constexpr int kHalf = kVolGridN / 2;
    constexpr float kInvHalfN = 2.0f / static_cast<float>(kVolGridN - 1);
    for (int gy = 0; gy < kHalf; ++gy) {
      const float v = static_cast<float>(gy) * kInvHalfN - 1.0f;
      const float v2 = v * v;
      const size_t row_t = static_cast<size_t>(gy) * static_cast<size_t>(kVolGridN);
      const size_t row_b = static_cast<size_t>(kVolGridN - 1 - gy) * static_cast<size_t>(kVolGridN);
      for (int gx = 0; gx < kHalf; ++gx) {
        const float u = static_cast<float>(gx) * kInvHalfN - 1.0f;
        const float r = std::sqrt(u * u + v2);
        const float ang = std::atan2(v, u);  // Q3: [-PI, -PI/2]
        const size_t gx_m = static_cast<size_t>(kVolGridN - 1 - gx);
        b.polar[row_t + static_cast<size_t>(gx)] = VolPolarCell{r, ang};
        b.polar[row_t + gx_m]                    = VolPolarCell{r, -PI_F - ang};
        b.polar[row_b + static_cast<size_t>(gx)] = VolPolarCell{r, -ang};
        b.polar[row_b + gx_m]                    = VolPolarCell{r, PI_F + ang};
      }
    }
  }
  if (b.vol_sprite_hw == nullptr) {
    b.vol_sprite_hw = static_cast<uint16_t *>(ui_psram_aligned_calloc(kCells, sizeof(uint16_t)));
    if (b.vol_sprite_hw == nullptr) return false;
  }
  if (b.grid_a_u8 == nullptr) {
    b.grid_a_u8 = static_cast<uint8_t *>(ui_psram_calloc(kCells, sizeof(uint8_t)));
    if (b.grid_a_u8 == nullptr) return false;
  }
  if (b.grid_b_u8 == nullptr) {
    b.grid_b_u8 = static_cast<uint8_t *>(ui_psram_calloc(kCells, sizeof(uint8_t)));
    if (b.grid_b_u8 == nullptr) return false;
  }
  if (b.exp_neg_lut == nullptr) {
    b.exp_neg_lut = static_cast<float *>(ui_psram_calloc(256U, sizeof(float)));
    if (b.exp_neg_lut == nullptr) return false;
    for (int i = 0; i < 256; ++i) {
      const float x = static_cast<float>(i) * (8.0f / 255.0f);
      b.exp_neg_lut[i] = std::exp(-x);
    }
  }
  if (b.scratch_lut_a == nullptr) {
    b.scratch_lut_a = static_cast<float *>(ui_psram_calloc(128U, sizeof(float)));
    if (b.scratch_lut_a == nullptr) return false;
  }
  if (b.scratch_lut_b == nullptr) {
    b.scratch_lut_b = static_cast<float *>(ui_psram_calloc(128U, sizeof(float)));
    if (b.scratch_lut_b == nullptr) return false;
  }
  if (b.ang_luts == nullptr) {
    b.ang_luts = static_cast<float *>(ui_psram_calloc(3U * 257U, sizeof(float)));
    if (b.ang_luts == nullptr) return false;
  }
  return true;
}

inline float fast_exp_neg(const float *lut, float x) noexcept {
  if (x <= 0.0f) return 1.0f;
  if (x >= 8.0f) return 0.0f;
  return lut[static_cast<int>(x * (255.0f / 8.0f) + 0.5f)];
}

bool ensure_nebula_luts(VaVolumetricBuffers &b) noexcept {
  if (!ensure_vol_grids(b)) return false;
  if (b.nebula_pal_hw == nullptr) {
    b.nebula_pal_hw = static_cast<uint16_t *>(ui_psram_calloc(64U * 64U, sizeof(uint16_t)));
    if (b.nebula_pal_hw == nullptr) return false;
    static constexpr UiColor kStops[6] = {
        {28, 110, 225},   // Deep Azure
        {0, 229, 255},    // Electric Cyan
        {124, 42, 208},   // Royal Purple
        {168, 72, 242},   // Amethyst
        {255, 45, 155},   // Neon Magenta
        {255, 130, 205},  // Soft Pink
    };
    static constexpr UiColor kOrchid(255, 185, 232);
    for (int l = 0; l < 64; ++l) {
      const float lf = static_cast<float>(l) * (1.0f / 63.0f);
      const float gain = std::pow(lf, 1.32f);
      const float bloom = va_smoothstep(0.84f, 1.0f, lf) * 0.38f;
      for (int c = 0; c < 64; ++c) {
        const float cf = static_cast<float>(c) * (5.0f / 63.0f);
        const int i0 = std::min(4, static_cast<int>(cf));
        const UiColor base = lerp_color(kStops[i0], kStops[i0 + 1], cf - static_cast<float>(i0));
        const float lr = static_cast<float>(base.r) * gain;
        const float lg = static_cast<float>(base.g) * gain;
        const float lb = static_cast<float>(base.b) * gain;
        const UiColor col{
            static_cast<uint8_t>(std::clamp<float>(va_lerp(lr, static_cast<float>(kOrchid.r), bloom) + 0.5f, 0.0f, 255.0f)),
            static_cast<uint8_t>(std::clamp<float>(va_lerp(lg, static_cast<float>(kOrchid.g), bloom) + 0.5f, 0.0f, 255.0f)),
            static_cast<uint8_t>(std::clamp<float>(va_lerp(lb, static_cast<float>(kOrchid.b), bloom) + 0.5f, 0.0f, 255.0f)),
        };
        b.nebula_pal_hw[static_cast<size_t>(l) * 64U + static_cast<size_t>(c)] = encode_hw_rgb565(col);
      }
    }
  }
  return true;
}

bool ensure_solaris_luts(VaVolumetricBuffers &b) noexcept {
  if (!ensure_vol_grids(b)) return false;
  if (b.gran_tile == nullptr) {
    b.gran_tile = static_cast<float *>(ui_psram_calloc(64U * 64U, sizeof(float)));
    if (b.gran_tile == nullptr) return false;
    for (int y = 0; y < 64; ++y) {
      const float v = static_cast<float>(y) * (2.0f * PI_F / 64.0f);
      for (int x = 0; x < 64; ++x) {
        const float u = static_cast<float>(x) * (2.0f * PI_F / 64.0f);
        const float g1 = std::cos(u * 2.0f + std::sin(v * 2.0f) * 0.9f) * std::cos(v * 2.0f - std::sin(u * 2.0f) * 0.8f);
        const float g2 = std::cos((u + v) * 3.0f + 0.7f) * std::cos((u - v) * 3.0f - 0.4f);
        const float g3 = std::sin(u * 5.0f - v * 3.0f + 1.2f) * 0.5f + std::cos(u * 3.0f + v * 5.0f - 0.5f) * 0.5f;
        const float raw = 0.52f + 0.28f * g1 + 0.18f * g2 + 0.12f * g3;
        const float cell = std::clamp(1.0f - std::pow(std::fabs(raw * 2.0f - 1.0f), 1.45f), 0.0f, 1.0f);
        b.gran_tile[static_cast<size_t>(y) * 64U + static_cast<size_t>(x)] = std::clamp(0.25f + 0.75f * cell, 0.0f, 1.0f);
      }
    }
  }
  if (b.sphere_warp == nullptr) {
    b.sphere_warp = static_cast<float *>(ui_psram_calloc(256U, sizeof(float)));
    if (b.sphere_warp == nullptr) return false;
    for (int i = 0; i < 256; ++i) {
      const float rho = std::sqrt(static_cast<float>(i) * (1.0f / 255.0f));
      b.sphere_warp[i] = (rho > 0.002f) ? (std::asin(std::fmin(1.0f, rho)) / rho) : 1.0f;
    }
  }
  if (b.limb_lut == nullptr) {
    b.limb_lut = static_cast<float *>(ui_psram_calloc(256U, sizeof(float)));
    if (b.limb_lut == nullptr) return false;
    for (int i = 0; i < 256; ++i) {
      const float rho2 = static_cast<float>(i) * (1.0f / 255.0f);
      const float z = std::sqrt(std::fmax(0.0f, 1.0f - rho2));
      b.limb_lut[i] = 0.34f + 0.66f * std::pow(z, 0.62f);
    }
  }
  if (b.solar_core_rgb == nullptr) {
    b.solar_core_rgb = static_cast<UiColor *>(ui_psram_calloc(256U, sizeof(UiColor)));
    if (b.solar_core_rgb == nullptr) return false;
    static constexpr UiColor s0(72, 10, 4), s1(168, 30, 8), s2(235, 86, 12), s3(255, 168, 22), s4(255, 226, 118);
    for (int i = 0; i < 256; ++i) {
      const float t = static_cast<float>(i) * (1.0f / 255.0f);
      UiColor c;
      if (t < 0.24f) c = lerp_color(s0, s1, t / 0.24f);
      else if (t < 0.54f) c = lerp_color(s1, s2, (t - 0.24f) / 0.30f);
      else if (t < 0.82f) c = lerp_color(s2, s3, (t - 0.54f) / 0.28f);
      else c = lerp_color(s3, s4, (t - 0.82f) / 0.18f);
      b.solar_core_rgb[i] = map_panel_color(c);
    }
  }
  if (b.solar_halo_raw == nullptr || b.emerald_raw == nullptr || b.solar_halo_rgb == nullptr || b.emerald_rgb == nullptr) {
    if (b.solar_halo_raw == nullptr) b.solar_halo_raw = static_cast<uint16_t *>(ui_psram_calloc(64U, sizeof(uint16_t)));
    if (b.emerald_raw == nullptr) b.emerald_raw = static_cast<uint16_t *>(ui_psram_calloc(64U, sizeof(uint16_t)));
    if (b.solar_halo_rgb == nullptr) b.solar_halo_rgb = static_cast<UiColor *>(ui_psram_calloc(64U, sizeof(UiColor)));
    if (b.emerald_rgb == nullptr) b.emerald_rgb = static_cast<UiColor *>(ui_psram_calloc(64U, sizeof(UiColor)));
    if (b.solar_halo_raw == nullptr || b.emerald_raw == nullptr || b.solar_halo_rgb == nullptr || b.emerald_rgb == nullptr) {
      return false;
    }
    static constexpr UiColor h0(0, 0, 0), h1(135, 20, 4), h2(220, 74, 10), h3(252, 160, 20), h4(255, 212, 92);
    static constexpr UiColor e0(0, 0, 0), e1(10, 72, 42), e2(28, 185, 102), e3(110, 232, 178);
    for (int i = 0; i < 64; ++i) {
      const float t = static_cast<float>(i) * (1.0f / 63.0f);
      UiColor hc;
      if (t < 0.34f) hc = lerp_color(h0, h1, t / 0.34f);
      else if (t < 0.68f) hc = lerp_color(h1, h2, (t - 0.34f) / 0.34f);
      else if (t < 0.90f) hc = lerp_color(h2, h3, (t - 0.68f) / 0.22f);
      else hc = lerp_color(h3, h4, (t - 0.90f) / 0.10f);
      const UiColor hm = map_panel_color(hc);
      b.solar_halo_rgb[i] = hm;
      b.solar_halo_raw[i] = pack_raw_rgb565(hm);

      UiColor ec;
      if (t < 0.32f) ec = lerp_color(e0, e1, t / 0.32f);
      else if (t < 0.78f) ec = lerp_color(e1, e2, (t - 0.32f) / 0.46f);
      else ec = lerp_color(e2, e3, (t - 0.78f) / 0.22f);
      const UiColor em = map_panel_color(ec);
      b.emerald_rgb[i] = em;
      b.emerald_raw[i] = pack_raw_rgb565(em);
    }
  }
  return true;
}

inline UiColor rgb565_hw_to_uicolor(uint16_t hw) noexcept {
  const uint16_t raw = decode_hw_rgb565_raw(hw);
  const uint8_t r5 = static_cast<uint8_t>((raw >> 11) & 0x1FU);
  const uint8_t g6 = static_cast<uint8_t>((raw >> 5) & 0x3FU);
  const uint8_t b5 = static_cast<uint8_t>(raw & 0x1FU);
  return UiColor{
      static_cast<uint8_t>((r5 << 3) | (r5 >> 2)),
      static_cast<uint8_t>((g6 << 2) | (g6 >> 4)),
      static_cast<uint8_t>((b5 << 3) | (b5 >> 2)),
  };
}

// Compute Q4-exact PPA destination square centered on (cx, cy) with zero edge replication,
// plus full-sprite or exact-integer-source-row partial Y-band slice parameters.
struct VolPpaBand {
  int dst_x0 = 0;
  int dst_y0 = 0;
  int dst_w = 0;
  int dst_h = 0;
  int crop_y0 = 0;
  int crop_h = 0;
};

inline bool compute_vol_ppa_band(int cx, int cy, float eff_r, VolPpaBand &out) noexcept {
  if (clip_y_band_count() != 1U) return false;
  constexpr int kStep = kVolGridN / 16;
  const int max_side = (SCREEN_MIN_DIM / kStep) * kStep;
  if (max_side < kStep) return false;
  const int raw_side = static_cast<int>(eff_r * 2.0f + 0.5f);
  const int snapped = ((raw_side + (kStep >> 1)) / kStep) * kStep;
  const int dst_side = std::clamp<int>(snapped, kStep, max_side);
  if (dst_side > SCREEN_W || dst_side > SCREEN_H) return false;
  const int full_x0 = std::clamp<int>(cx - (dst_side >> 1), 0, SCREEN_W - dst_side);
  const int full_y0 = std::clamp<int>(cy - (dst_side >> 1), 0, SCREEN_H - dst_side);

  const int cy0 = clip_y0();
  const int cy1 = clip_y1();
  const int vis_y0 = std::max<int>(cy0, full_y0);
  const int vis_y1 = std::min<int>(cy1, full_y0 + dst_side - 1);
  if (vis_y0 > vis_y1) return false;

  const int64_t num_y0 = static_cast<int64_t>(vis_y0 - full_y0) * static_cast<int64_t>(kVolGridN);
  const int64_t num_y1 = static_cast<int64_t>(vis_y1 + 1 - full_y0) * static_cast<int64_t>(kVolGridN);
  if (!((cy0 <= full_y0 && cy1 >= full_y0 + dst_side - 1) ||
        ((num_y0 % dst_side == 0) && (num_y1 % dst_side == 0)))) {
    return false;
  }
  const int crop_y0 = static_cast<int>(num_y0 / dst_side);
  const int crop_h = static_cast<int>(num_y1 / dst_side) - crop_y0;
  if (crop_h <= 0) return false;

  out.dst_x0 = full_x0;
  out.dst_y0 = vis_y0;
  out.dst_w = dst_side;
  out.dst_h = vis_y1 - vis_y0 + 1;
  out.crop_y0 = crop_y0;
  out.crop_h = crop_h;
  return true;
}

// Separable row-memoized Q16 CPU bilinear upscale for Nebula (non-PPA panels).
// Vertical interpolation runs once per scanline across visible grid columns into internal-SRAM
// scratch; horizontal loop steps per-grid-cell intervals, skipping dark spans without touching pal_hw.
LATTER_HOT_PIXEL LATTER_NOINLINE void upscale_nebula_cpu(Rgb565Surface &it, uint16_t *fb, int cx, int cy, float eff_r,
                                        const uint8_t *g_lum, const uint8_t *g_chr,
                                        const uint16_t *pal_hw) noexcept {
  constexpr int N = kVolGridN;
  const int span_r = static_cast<int>(std::ceil(eff_r * 1.05f));
  const int y0 = std::max(clip_y0(), cy - span_r);
  const int y1 = std::min(clip_y1(), cy + span_r);
  const int eff_x0 = std::max(0, clip_x0());
  const int eff_x1 = std::min(SCREEN_W - 1, clip_x1());
  if (y0 > y1 || eff_x0 > eff_x1) return;

  const float inv_eff_r = 1.0f / std::fmax(1.0f, eff_r);
  constexpr float kHalfN = static_cast<float>(N - 1) * 0.5f;
  constexpr int32_t kMaxQ16 = (N - 2) * 65536 + 65535;
  const int32_t fx_step = static_cast<int32_t>((inv_eff_r * kHalfN) * 65536.0f + 0.5f);

  uint16_t v_lum[N];
  uint16_t v_chr[N];

  for (int py = y0; py <= y1; ++py) {
    const int dy = py - cy;
    const int hw = chord_half_span_int(span_r, dy);
    const int x0 = std::max(eff_x0, cx - hw);
    const int x1 = std::min(eff_x1, cx + hw);
    if (x0 > x1) continue;

    const int32_t fy_q16 = std::clamp<int32_t>(
        static_cast<int32_t>(((static_cast<float>(dy) * inv_eff_r + 1.0f) * kHalfN) * 65536.0f),
        0, kMaxQ16);
    const int gy0 = fy_q16 >> 16;
    const uint32_t ty8 = static_cast<uint32_t>((fy_q16 >> 8) & 255);
    const uint32_t ity8 = 256U - ty8;
    const size_t r0_off = static_cast<size_t>(gy0) * static_cast<size_t>(N);
    const size_t r1_off = r0_off + static_cast<size_t>(N);

    int32_t fx_q16 = static_cast<int32_t>(((static_cast<float>(x0 - cx) * inv_eff_r + 1.0f) * kHalfN) * 65536.0f);
    const int32_t fx_end = fx_q16 + (x1 - x0) * fx_step;
    const int gx_lo = std::clamp<int>(fx_q16 >> 16, 0, N - 2);
    const int gx_hi = std::clamp<int>(fx_end >> 16, 0, N - 2);

    const uint8_t *const gl0 = g_lum + r0_off;
    const uint8_t *const gl1 = g_lum + r1_off;
    const uint8_t *const gc0 = g_chr + r0_off;
    const uint8_t *const gc1 = g_chr + r1_off;
    for (int gx = gx_lo; gx <= gx_hi + 1; ++gx) {
      v_lum[gx] = static_cast<uint16_t>((static_cast<uint32_t>(gl0[gx]) * ity8 +
                                         static_cast<uint32_t>(gl1[gx]) * ty8) >> 6);
      v_chr[gx] = static_cast<uint16_t>((static_cast<uint32_t>(gc0[gx]) * ity8 +
                                         static_cast<uint32_t>(gc1[gx]) * ty8) >> 6);
    }

    const uint8_t *const b_row = kBayer4[py & 3];
    int32_t dlum_b[4];
    int32_t dchr_b[4];
    for (int k = 0; k < 4; ++k) {
      const int32_t d = (static_cast<int32_t>(b_row[k]) - 7) * 56;
      dlum_b[k] = d + 512;
      dchr_b[k] = (d >> 1) + 512;
    }
    uint16_t *const row = (fb != nullptr) ? (fb + static_cast<size_t>(py) * SCREEN_W) : nullptr;

    auto emit_px = [&](int px, int32_t lum_q10, int32_t chr_q10) noexcept {
      if (lum_q10 < 360) return;
      const int k = px & 3;
      const int li = std::clamp<int>((lum_q10 + dlum_b[k]) >> 10, 0, 63);
      const int ci = std::clamp<int>((chr_q10 + dchr_b[k]) >> 10, 0, 63);
      const uint16_t hw_px = pal_hw[(static_cast<size_t>(li) << 6) | static_cast<size_t>(ci)];
      if (row != nullptr) row[px] = hw_px;
      else fast_pixel(it, px, py, rgb565_hw_to_uicolor(hw_px));
    };

    int px = x0;
    while (px <= x1 && fx_q16 < 0) {
      emit_px(px, static_cast<int32_t>(v_lum[0]) << 6, static_cast<int32_t>(v_chr[0]) << 6);
      ++px;
      fx_q16 += fx_step;
    }
    while (px <= x1 && fx_q16 <= kMaxQ16) {
      const int gx0 = fx_q16 >> 16;
      const int32_t va0 = static_cast<int32_t>(v_lum[gx0]);
      const int32_t va1 = static_cast<int32_t>(v_lum[gx0 + 1]);
      if (va0 < 6 && va1 < 6) {
        do {
          ++px;
          fx_q16 += fx_step;
        } while (px <= x1 && fx_q16 <= kMaxQ16 && (fx_q16 >> 16) == gx0);
        continue;
      }
      const int32_t va0_s6 = va0 << 6;
      const int32_t dva = va1 - va0;
      const int32_t vb0 = static_cast<int32_t>(v_chr[gx0]);
      const int32_t vb0_s6 = vb0 << 6;
      const int32_t dvb = static_cast<int32_t>(v_chr[gx0 + 1]) - vb0;
      if (row != nullptr) {
        do {
          const int32_t tx6 = (fx_q16 >> 10) & 63;
          const int32_t lum_q10 = va0_s6 + dva * tx6;
          if (lum_q10 >= 360) {
            const int32_t chr_q10 = vb0_s6 + dvb * tx6;
            const int k = px & 3;
            const int li = std::clamp<int>((lum_q10 + dlum_b[k]) >> 10, 0, 63);
            const int ci = std::clamp<int>((chr_q10 + dchr_b[k]) >> 10, 0, 63);
            row[px] = pal_hw[(static_cast<size_t>(li) << 6) | static_cast<size_t>(ci)];
          }
          ++px;
          fx_q16 += fx_step;
        } while (px <= x1 && fx_q16 <= kMaxQ16 && (fx_q16 >> 16) == gx0);
      } else {
        do {
          const int32_t tx6 = (fx_q16 >> 10) & 63;
          emit_px(px, va0_s6 + dva * tx6, vb0_s6 + dvb * tx6);
          ++px;
          fx_q16 += fx_step;
        } while (px <= x1 && fx_q16 <= kMaxQ16 && (fx_q16 >> 16) == gx0);
      }
    }
    if (px <= x1) {
      const int32_t tail_lum = (static_cast<int32_t>(v_lum[N - 2]) << 6) +
                               (static_cast<int32_t>(v_lum[N - 1]) - static_cast<int32_t>(v_lum[N - 2])) * 63;
      const int32_t tail_chr = (static_cast<int32_t>(v_chr[N - 2]) << 6) +
                               (static_cast<int32_t>(v_chr[N - 1]) - static_cast<int32_t>(v_chr[N - 2])) * 63;
      for (; px <= x1; ++px) {
        emit_px(px, tail_lum, tail_chr);
      }
    }
  }
}

// Separable row-memoized Q16 CPU bilinear upscale for Solaris corona/aurora (non-PPA panels).
// Splits each scanline around the opaque photosphere disc (zero per-pixel dx^2+dy^2 test) and
// hoists display endian mode outside the inner pixel loop.
LATTER_HOT_PIXEL LATTER_NOINLINE void upscale_solaris_cpu(Rgb565Surface &it, uint16_t *fb, int cx, int cy,
                                         float r_outer, float r_star,
                                         const uint8_t *g_solar, const uint8_t *g_aurora,
                                         const uint16_t *halo_raw, const uint16_t *em_raw) noexcept {
  constexpr int N = kVolGridN;
  const int span_r = static_cast<int>(std::ceil(r_outer * 1.03f));
  const int y0 = std::max(clip_y0(), cy - span_r);
  const int y1 = std::min(clip_y1(), cy + span_r);
  const int eff_x0 = std::max(0, clip_x0());
  const int eff_x1 = std::min(SCREEN_W - 1, clip_x1());
  if (y0 > y1 || eff_x0 > eff_x1) return;

  const float inv_r_outer = 1.0f / std::fmax(1.0f, r_outer);
  constexpr float kHalfN = static_cast<float>(N - 1) * 0.5f;
  constexpr int32_t kMaxQ16 = (N - 2) * 65536 + 65535;
  const int32_t fx_step = static_cast<int32_t>((inv_r_outer * kHalfN) * 65536.0f + 0.5f);
  const int opaque_r2 = static_cast<int>(r_star * r_star * 0.70f);
  const int endian_mode = (fb != nullptr) ? active_frame_endian_mode() : 0;

  uint16_t v_sol[N];
  uint16_t v_aur[N];

  for (int py = y0; py <= y1; ++py) {
    const int dy = py - cy;
    const int dy2 = dy * dy;
    const int hw = chord_half_span_int(span_r, dy);
    const int x0 = std::max(eff_x0, cx - hw);
    const int x1 = std::min(eff_x1, cx + hw);
    if (x0 > x1) continue;

    const int32_t fy_q16 = std::clamp<int32_t>(
        static_cast<int32_t>(((static_cast<float>(dy) * inv_r_outer + 1.0f) * kHalfN) * 65536.0f),
        0, kMaxQ16);
    const int gy0 = fy_q16 >> 16;
    const uint32_t ty8 = static_cast<uint32_t>((fy_q16 >> 8) & 255);
    const uint32_t ity8 = 256U - ty8;
    const size_t r0_off = static_cast<size_t>(gy0) * static_cast<size_t>(N);
    const size_t r1_off = r0_off + static_cast<size_t>(N);

    const int32_t fx_row0 = static_cast<int32_t>(((static_cast<float>(x0 - cx) * inv_r_outer + 1.0f) * kHalfN) * 65536.0f);
    const int32_t fx_end = fx_row0 + (x1 - x0) * fx_step;
    const int gx_lo = std::clamp<int>(fx_row0 >> 16, 0, N - 2);
    const int gx_hi = std::clamp<int>(fx_end >> 16, 0, N - 2);

    const uint8_t *const gs0 = g_solar + r0_off;
    const uint8_t *const gs1 = g_solar + r1_off;
    const uint8_t *const ga0 = g_aurora + r0_off;
    const uint8_t *const ga1 = g_aurora + r1_off;
    for (int gx = gx_lo; gx <= gx_hi + 1; ++gx) {
      v_sol[gx] = static_cast<uint16_t>((static_cast<uint32_t>(gs0[gx]) * ity8 +
                                         static_cast<uint32_t>(gs1[gx]) * ty8) >> 6);
      v_aur[gx] = static_cast<uint16_t>((static_cast<uint32_t>(ga0[gx]) * ity8 +
                                         static_cast<uint32_t>(ga1[gx]) * ty8) >> 6);
    }

    const uint8_t *const b_row = kBayer4[py & 3];
    int32_t d_b[4];
    for (int k = 0; k < 4; ++k) {
      d_b[k] = (static_cast<int32_t>(b_row[k]) - 7) * 56 + 512;
    }
    uint16_t *const row = (fb != nullptr) ? (fb + static_cast<size_t>(py) * SCREEN_W) : nullptr;

    auto write_raw = [&](int px, uint16_t raw_px) noexcept {
      if (row != nullptr) {
        if constexpr (kFixedFrameEndianMode == 1) {
          row[px] = raw_px;
        } else if constexpr (kFixedFrameEndianMode == 2) {
          row[px] = bswap16_u16(raw_px);
        } else if (endian_mode == 1 || endian_mode < 0) {
          row[px] = raw_px;
        } else if (endian_mode == 2) {
          row[px] = bswap16_u16(raw_px);
        } else {
          row[px] = encode_hw_rgb565_raw(raw_px);
        }
      } else {
        fast_pixel(it, px, py, rgb565_hw_to_uicolor(encode_hw_rgb565_raw(raw_px)));
      }
    };

    auto render_seg = [&](int sx0, int sx1) noexcept {
      if (sx0 > sx1) return;
      int32_t fx_q16 = fx_row0 + (sx0 - x0) * fx_step;
      int px = sx0;
      auto emit_px = [&](int p, int32_t sol_q10, int32_t aur_q10) noexcept {
        if (sol_q10 < 256 && aur_q10 < 256) return;
        const int32_t d = d_b[p & 3];
        const int si = std::clamp<int>((sol_q10 + d) >> 10, 0, 63);
        const int ai = std::clamp<int>((aur_q10 + d) >> 10, 0, 63);
        if (si > 0 || ai > 0) write_raw(p, add_rgb565_raw(halo_raw[si], em_raw[ai]));
      };
      while (px <= sx1 && fx_q16 < 0) {
        emit_px(px, static_cast<int32_t>(v_sol[0]) << 6, static_cast<int32_t>(v_aur[0]) << 6);
        ++px;
        fx_q16 += fx_step;
      }
      while (px <= sx1 && fx_q16 <= kMaxQ16) {
        const int gx0 = fx_q16 >> 16;
        const int32_t vs0 = static_cast<int32_t>(v_sol[gx0]);
        const int32_t vs1 = static_cast<int32_t>(v_sol[gx0 + 1]);
        const int32_t va0 = static_cast<int32_t>(v_aur[gx0]);
        const int32_t va1 = static_cast<int32_t>(v_aur[gx0 + 1]);
        if (vs0 < 4 && vs1 < 4 && va0 < 4 && va1 < 4) {
          do {
            ++px;
            fx_q16 += fx_step;
          } while (px <= sx1 && fx_q16 <= kMaxQ16 && (fx_q16 >> 16) == gx0);
          continue;
        }
        const int32_t vs0_s6 = vs0 << 6;
        const int32_t dvs = vs1 - vs0;
        const int32_t va0_s6 = va0 << 6;
        const int32_t dva = va1 - va0;
        if (row != nullptr && (endian_mode == 1 || endian_mode < 0)) {
          do {
            const int32_t tx6 = (fx_q16 >> 10) & 63;
            const int32_t sol_q10 = vs0_s6 + dvs * tx6;
            const int32_t aur_q10 = va0_s6 + dva * tx6;
            if (sol_q10 >= 256 || aur_q10 >= 256) {
              const int32_t d = d_b[px & 3];
              const int si = std::clamp<int>((sol_q10 + d) >> 10, 0, 63);
              const int ai = std::clamp<int>((aur_q10 + d) >> 10, 0, 63);
              if (si > 0 || ai > 0) row[px] = add_rgb565_raw(halo_raw[si], em_raw[ai]);
            }
            ++px;
            fx_q16 += fx_step;
          } while (px <= sx1 && fx_q16 <= kMaxQ16 && (fx_q16 >> 16) == gx0);
        } else if (row != nullptr && endian_mode == 2) {
          do {
            const int32_t tx6 = (fx_q16 >> 10) & 63;
            const int32_t sol_q10 = vs0_s6 + dvs * tx6;
            const int32_t aur_q10 = va0_s6 + dva * tx6;
            if (sol_q10 >= 256 || aur_q10 >= 256) {
              const int32_t d = d_b[px & 3];
              const int si = std::clamp<int>((sol_q10 + d) >> 10, 0, 63);
              const int ai = std::clamp<int>((aur_q10 + d) >> 10, 0, 63);
              if (si > 0 || ai > 0) row[px] = bswap16_u16(add_rgb565_raw(halo_raw[si], em_raw[ai]));
            }
            ++px;
            fx_q16 += fx_step;
          } while (px <= sx1 && fx_q16 <= kMaxQ16 && (fx_q16 >> 16) == gx0);
        } else {
          do {
            const int32_t tx6 = (fx_q16 >> 10) & 63;
            emit_px(px, vs0_s6 + dvs * tx6, va0_s6 + dva * tx6);
            ++px;
            fx_q16 += fx_step;
          } while (px <= sx1 && fx_q16 <= kMaxQ16 && (fx_q16 >> 16) == gx0);
        }
      }
      if (px <= sx1) {
        const int32_t tail_sol = (static_cast<int32_t>(v_sol[N - 2]) << 6) +
                                 (static_cast<int32_t>(v_sol[N - 1]) - static_cast<int32_t>(v_sol[N - 2])) * 63;
        const int32_t tail_aur = (static_cast<int32_t>(v_aur[N - 2]) << 6) +
                                 (static_cast<int32_t>(v_aur[N - 1]) - static_cast<int32_t>(v_aur[N - 2])) * 63;
        for (; px <= sx1; ++px) emit_px(px, tail_sol, tail_aur);
      }
    };

    if (dy2 <= opaque_r2) {
      const int hole_hw = static_cast<int>(std::sqrt(static_cast<float>(opaque_r2 - dy2)));
      render_seg(x0, std::min(x1, cx - hole_hw - 1));
      render_seg(std::max(x0, cx + hole_hw + 1), x1);
    } else {
      render_seg(x0, x1);
    }
  }
}

}  // namespace

// ==============================================================================
// Profile 0: "Nebula" (Volumetric Ionization Nursery · 360° Light-Echo · PPA/Q16)
// ==============================================================================
LATTER_HOT_PIXEL void render_va_nebula(Rgb565Surface &it, const VaRenderCtx &vc) {
  auto &b = va_vol_buffers();
  if (!ensure_nebula_luts(b)) return;

  const int cx = vc.cx, cy = vc.cy;
  const float min_dim = static_cast<float>(SCREEN_MIN_DIM);
  const float R = min_dim * 0.435f;
  const float t = vc.va_t;
  const float v_core = vc.syl_smooth;
  const float w_vad = vc.smooth_vad;
  const float w_think = vc.smooth_think;
  const float w_speak = vc.smooth_speak;

  static float swirl_acc = 0.0f;
  if (vc.gap_reset) swirl_acc = 0.0f;
  const float swirl_spd = 0.25f + 0.40f * w_vad + 1.15f * w_think - 0.04f * w_speak;
  swirl_acc = std::fmod(swirl_acc + vc.dt_sec * swirl_spd, 1000.0f);

  const float radius_sc = va_lerp(0.82f + 0.045f * fast_sin(t * 1.15f), 0.96f, w_vad) *
                              (1.0f - 0.28f * w_think) +
                          (0.14f + 0.12f * v_core) * w_speak;
  const float eff_r = R * std::clamp<float>(radius_sc, 0.56f, 1.06f);

  // Precompute 1D 360° Light-Echo Wave LUT in PSRAM (3 sculpted shells + soft core aureole)
  float *const wave_lut = b.scratch_lut_a;
  constexpr float kInvMaxR = 1.0f / 1.12f;
  if (w_speak > 0.01f) {
    float rs[3], amps[3], inv2s2[3];
    for (int k = 0; k < 3; ++k) {
      const float pk = std::fmod(t * 0.62f + static_cast<float>(k) * (1.0f / 3.0f), 1.0f);
      const float rk = 0.14f + 0.94f * (1.0f - std::pow(std::fmax(0.0f, 1.0f - pk), 1.42f));
      const float sig = 0.058f + 0.050f * rk;
      rs[k] = rk;
      amps[k] = std::fmin(1.0f, pk * 10.0f) * std::pow(std::fmax(0.0f, 1.0f - pk), 0.90f) *
                (0.42f + 0.48f * voice_at_radius(t, std::clamp<float>(rk, 0.0f, 1.0f)));
      inv2s2[k] = 1.0f / (2.0f * sig * sig);
    }
    const float inv_aur_den = 1.0f / (0.070f + 0.080f * v_core);
    const float aur_gain = 0.14f + 0.28f * v_core;
    for (int i = 0; i < 128; ++i) {
      const float rb = static_cast<float>(i) * (1.12f / 127.0f);
      float sum = aur_gain * std::exp(-(rb * rb) * inv_aur_den);
      for (int k = 0; k < 3; ++k) {
        const float dr = rb - rs[k];
        sum += amps[k] * std::exp(-(dr * dr) * inv2s2[k]);
      }
      wave_lut[i] = std::fmin(0.95f, sum * w_speak);
    }
  } else {
    std::memset(wave_lut, 0, 128U * sizeof(float));
  }

  uint16_t *const fb = active_frame_buf16();
  VolPpaBand ppa_band{};
  const bool can_ppa = kVaHasHwPpa && (fb != nullptr) &&
                       compute_vol_ppa_band(cx, cy, eff_r, ppa_band);

  // Pass 1: Volumetric grid using cached VolPolarCell (zero sqrt / atan2 / pow)
  constexpr int N = kVolGridN;
  const VolPolarCell *const polar = b.polar;
  const float *const exp_lut = b.exp_neg_lut;
  uint8_t *const g_lum = b.grid_a_u8;
  uint8_t *const g_chr = b.grid_b_u8;
  uint16_t *const sprite_hw = b.vol_sprite_hw;
  const uint16_t *const pal_hw = b.nebula_pal_hw;

  const float p_in1 = 1.0f - std::fmod(t * 0.95f, 1.0f);
  const float p_in2 = 1.0f - std::fmod(t * 0.95f + 0.5f, 1.0f);
  const float cool_gain = 0.68f + 0.78f * w_vad + 0.38f * w_think + 0.06f * w_speak;
  const float warm_gain = 0.60f + 0.36f * w_vad + 0.48f * w_think + 0.16f * w_speak;
  const float spk_base_k = 1.0f - 0.22f * w_speak;
  const float lum_scale = 0.88f - 0.06f * w_speak;
  const float shoulder = 0.14f + 0.44f * w_speak;
  const uint16_t black_hw = encode_hw_rgb565_raw(0U);
  const bool has_speak = (w_speak > 0.01f);
  const bool has_think = (w_think > 0.02f);
  const bool has_vad = (w_vad > 0.04f);
  const float t_w2 = t * 0.45f;
  const float t_w3 = -t * 0.62f;
  const float t_w5 = t * 0.31f;
  const float t_lc3 = t * 0.42f;
  const float t_wu1_a = t * 0.55f, t_wu1_b = -t * 0.42f;
  const float t_wv1_a = t * 0.48f, t_wv1_b = t * 0.37f;
  const float t_wu2_a = -t * 0.62f, t_wu2_b = t * 0.50f;
  const float t_wv2_a = -t * 0.54f, t_wv2_b = -t * 0.44f;
  const float t_fc = t * 0.45f, t_fw = -t * 0.52f;
  const float t_arm = t * 1.5f;
  const float t_dust1 = t * 0.18f, t_dust2 = -t * 0.14f;
  const float t_dip = -t * 0.22f;
  const float twist_k = w_think * 2.4f;
  const float swirl_k = swirl_acc * 0.35f;
  const float core_exp_k = 9.5f + 6.0f * w_think;
  const float core_amp = 0.48f + 0.45f * w_think + 0.12f * w_speak;
  const float dust_amp = 0.52f + 0.12f * w_speak;
  float stw_const = 0.0f, ct_const = 1.0f;
  fast_sincos(swirl_k, stw_const, ct_const);
  constexpr float kInvHalfN = 2.0f / static_cast<float>(N - 1);

  // Precompute 256-entry 1D angular LUTs once per frame (replaces 6 trig calls + 1 float div/cell)
  float *const wobble_lut = b.ang_luts;
  float *const inv_lobe_lut = b.ang_luts + 257U;
  float *const dipole_lut = b.ang_luts + 514U;
  constexpr float kIdxToAng = (2.0f * PI_F) / 256.0f;
  constexpr float kAngToIdx = 256.0f / (2.0f * PI_F);
  for (int i = 0; i < 256; ++i) {
    const float a = (static_cast<float>(i) - 128.0f) * kIdxToAng;
    const float a3 = 3.0f * a;
    const float a5 = 5.0f * a;
    const float wob = 0.032f * va_fast_sin_b(2.0f * a + t_w2) +
                      0.022f * va_fast_sin_b(a3 + t_w3) +
                      0.012f * va_fast_sin_b(a5 + t_w5);
    const float lc = 0.88f + 0.12f * va_fast_sin_b(a3 + t_lc3) + 0.07f * va_fast_cos_b(a5 - t_w5);
    const float ls = 0.965f - 0.035f * wob;
    wobble_lut[i] = wob;
    inv_lobe_lut[i] = 1.0f / va_lerp(lc, ls, w_speak);
    dipole_lut[i] = 0.5f + 0.28f * va_fast_cos_b(a + t_dip);
  }
  wobble_lut[256] = wobble_lut[0];
  inv_lobe_lut[256] = inv_lobe_lut[0];
  dipole_lut[256] = dipole_lut[0];

  for (int gy = 0; gy < N; ++gy) {
    const float v = static_cast<float>(gy) * kInvHalfN - 1.0f;
    const float v2 = v * v;
    const float v_stw_const = v * stw_const;
    const float v_ct_const = v * ct_const;
    const size_t row_off = static_cast<size_t>(gy) * static_cast<size_t>(N);
    const uint8_t *const b_row = kBayer4[gy & 3];
    float u = -1.0f;
    for (int gx = 0; gx < N; ++gx, u += kInvHalfN) {
      const size_t idx = row_off + static_cast<size_t>(gx);
      const float r2 = u * u + v2;
      if (r2 > 1.08f) {
        if (can_ppa) {
          sprite_hw[idx] = black_hw;
        } else {
          g_lum[idx] = 0U;
          g_chr[idx] = 0U;
        }
        continue;
      }
      const VolPolarCell pc = polar[idx];
      const float r = pc.r;
      const float ang = pc.ang;

      // Prime-mode organic micro-undulation via 256-entry angular LUT (exact 2*PI periodic wrap)
      const uint32_t ai = static_cast<uint32_t>(static_cast<int32_t>(ang * kAngToIdx + 384.5f)) & 255U;
      const float wobble = wobble_lut[ai];
      const float r_eff = r * (1.0f - wobble * (0.4f + 0.6f * r));
      const float rn = r * inv_lobe_lut[ai];
      if (rn >= 1.03f) {
        if (can_ppa) {
          sprite_hw[idx] = black_hw;
        } else {
          g_lum[idx] = 0U;
          g_chr[idx] = 0U;
        }
        continue;
      }

      float ru, rv;
      if (has_think) {
        const float twist = twist_k * (1.0f - r) + swirl_k;
        float stw = 0.0f, ct = 1.0f;
        va_fast_sincos_b(twist, stw, ct);
        ru = u * ct - v * stw;
        rv = u * stw + v * ct;
      } else {
        ru = u * ct_const - v_stw_const;
        rv = u * stw_const + v_ct_const;
      }

      const float wu1 = ru + 0.26f * va_fast_sin_b(2.6f * rv + t_wu1_a) + 0.14f * va_fast_cos_b(4.1f * ru + t_wu1_b);
      const float wv1 = rv + 0.26f * va_fast_cos_b(2.6f * ru + t_wv1_a) - 0.14f * va_fast_sin_b(4.1f * rv + t_wv1_b);
      const float wu2 = ru - 0.24f * va_fast_sin_b(2.9f * rv + t_wu2_a) + 0.15f * va_fast_cos_b(4.5f * ru + t_wu2_b);
      const float wv2 = rv - 0.24f * va_fast_cos_b(2.9f * ru + t_wv2_a) - 0.15f * va_fast_sin_b(4.5f * rv + t_wv2_b);

      const float f_cool = 0.5f + 0.5f * va_fast_sin_b(wu1 * 3.8f + wv1 * 2.1f + t_fc) * va_fast_cos_b(wv1 * 3.4f - wu1 * 1.9f);
      const float f_warm = 0.5f + 0.5f * va_fast_sin_b(wu2 * 3.5f - wv2 * 2.5f + t_fw) * va_fast_cos_b(wu2 * 2.9f + wv2 * 3.1f);
      const float rc_raw = std::fmax(0.0f, 1.0f - std::fabs(2.0f * f_cool - 1.0f));
      const float rw_raw = std::fmax(0.0f, 1.0f - std::fabs(2.0f * f_warm - 1.0f));
      const float ridge_cool = rc_raw * (0.36f + 0.64f * rc_raw);
      const float ridge_warm = rw_raw * (0.36f + 0.64f * rw_raw);

      float cool_arm = 0.0f, warm_arm = 0.0f;
      if (has_think) {
        const float arm_sp = 0.5f + 0.5f * va_fast_cos_b(2.0f * (ang - r * 3.4f + t_arm));
        const float dr_arm = (r - 0.42f) * (1.0f / 0.28f);
        const float arm_env = fast_exp_neg(exp_lut, dr_arm * dr_arm) * w_think;
        cool_arm = arm_env * arm_sp * arm_sp;
        warm_arm = arm_env * (1.0f - arm_sp) * (1.0f - arm_sp);
      }

      float vad_wave = 0.0f;
      if (has_vad) {
        const float d1 = (r - p_in1 * 0.92f) * (1.0f / 0.11f);
        const float d2 = (r - p_in2 * 0.92f) * (1.0f / 0.11f);
        vad_wave = w_vad * 0.55f * (fast_exp_neg(exp_lut, d1 * d1) + fast_exp_neg(exp_lut, d2 * d2));
      }

      // Foreground dark cosmic dust rifts (deepened slightly during Speaking for 3D contrast)
      float dust_mask = 1.0f;
      if (r > 0.14f && r < 0.98f) {
        const float dust_ph = va_fast_sin_b(u * 3.1f - v * 2.7f + t_dust1 + va_fast_sin_b(v * 2.4f + t_dust2) * 0.9f);
        const float dp_s = dust_ph * (1.0f / 0.26f);
        dust_mask = 1.0f - dust_amp * fast_exp_neg(exp_lut, dp_s * dp_s) *
                               va_smoothstep(0.14f, 0.42f, r) * (1.0f - va_smoothstep(0.75f, 0.98f, r));
      }

      const float om_rn = std::clamp<float>(1.0f - rn, 0.0f, 1.0f);
      const float env = om_rn * (0.78f + 0.22f * om_rn);
      const float core_glow = fast_exp_neg(exp_lut, r2 * core_exp_k) * core_amp;

      const float cool_d = (ridge_cool * env * 0.80f + cool_arm + vad_wave * 0.8f) * cool_gain;
      const float warm_d = (ridge_warm * env * 0.78f + warm_arm) * warm_gain;
      const float base_cloud = cool_d + warm_d + core_glow;

      const float wave_sum = has_speak
                                 ? wave_lut[std::clamp<int>(static_cast<int>(r_eff * kInvMaxR * 127.0f + 0.5f), 0, 127)]
                                 : 0.0f;
      const float lum_raw = base_cloud * (spk_base_k + 0.76f * wave_sum) + 0.05f * wave_sum * env;
      const float lum_in = std::fmax(0.0f, lum_raw * dust_mask * lum_scale);
      const float total_lum = std::clamp<float>(lum_in / (1.0f + lum_in * shoulder), 0.0f, 0.96f);

      const float dipole = dipole_lut[ai];
      float chroma = std::clamp<float>((warm_d + core_glow * 0.75f) / std::fmax(0.001f, base_cloud) * 0.78f + dipole * 0.22f - w_vad * 0.16f, 0.0f, 1.0f);
      if (has_speak && wave_sum > 0.02f) {
        float echo_chr;
        if (r_eff < 0.36f) echo_chr = va_lerp(0.96f, 0.84f, r_eff * (1.0f / 0.36f));
        else if (r_eff < 0.74f) echo_chr = va_lerp(0.84f, 0.58f, (r_eff - 0.36f) * (1.0f / 0.38f));
        else echo_chr = va_lerp(0.58f, 0.15f, std::clamp<float>((r_eff - 0.74f) * (1.0f / 0.31f), 0.0f, 1.0f));
        chroma = va_lerp(chroma, echo_chr, std::clamp<float>(wave_sum * 0.32f, 0.0f, 0.38f));
      }

      if (can_ppa) {
        const float dith = (static_cast<float>(b_row[gx & 3]) - 7.5f) * 0.07f;
        const int li = std::clamp<int>(static_cast<int>(total_lum * 63.0f + dith + 0.5f), 0, 63);
        const int ci = std::clamp<int>(static_cast<int>(chroma * 63.0f + dith * 0.5f + 0.5f), 0, 63);
        sprite_hw[idx] = pal_hw[static_cast<size_t>(li) * 64U + static_cast<size_t>(ci)];
      } else {
        g_lum[idx] = static_cast<uint8_t>(std::clamp<int>(static_cast<int>(total_lum * 252.0f + 0.5f), 0, 252));
        g_chr[idx] = static_cast<uint8_t>(std::clamp<int>(static_cast<int>(chroma * 252.0f + 0.5f), 0, 252));
      }
    }
  }

  // Pass 2: Hardware 2D PPA scale on P4, or pure-integer Q16 DDA bilinear upscale on S3/host
  bool used_ppa = false;
  if (can_ppa) {
    used_ppa = ppa_srm_scale_rgb565(fb, SCREEN_W, ppa_band.dst_x0, ppa_band.dst_y0,
                                    ppa_band.dst_w, ppa_band.dst_h,
                                    sprite_hw, N, N, 0, ppa_band.crop_y0, N, ppa_band.crop_h,
                                    true, frame_base_psram_clean());
    if (!used_ppa) {
      // Rare PPA failure fallback: populate Q2 grids from sprite or skip gracefully on next frame
      for (size_t i = 0; i < static_cast<size_t>(N) * static_cast<size_t>(N); ++i) {
        const UiColor c = rgb565_hw_to_uicolor(sprite_hw[i]);
        const uint8_t lum = std::max({c.r, c.g, c.b});
        g_lum[i] = static_cast<uint8_t>((static_cast<uint32_t>(lum) * 252U) / 255U);
        g_chr[i] = 128U;
      }
    }
  }

  if (!used_ppa) {
    upscale_nebula_cpu(it, fb, cx, cy, eff_r, g_lum, g_chr, pal_hw);
  }

  // Pass 3: Native full-res feathered additive 6 plasma filaments + Orchid heart + 36 stars
  const float s = vc.va_scale;
  const UiColor c_cyan(0, 229, 255), c_magenta(255, 45, 155), c_orchid(255, 185, 232), c_pink_hi(255, 130, 205);

  const float fil_spin = va_lerp(0.28f + 0.65f * w_think, 0.15f, w_speak);
  const float fil_breath = 1.0f + (0.14f * v_core - 0.04f) * w_speak;
  const int fil_hw = std::max(1, static_cast<int>(1.55f * s + 0.5f));
  for (int f = 0; f < 6; ++f) {
    const bool is_warm = ((f & 1) == 1);
    const UiColor col = is_warm ? lerp_color(c_magenta, c_pink_hi, w_speak * 0.35f) : c_cyan;
    const float base_ang = static_cast<float>(f) * (2.0f * PI_F / 6.0f) + t * fil_spin * (is_warm ? 1.0f : -1.0f);
    const float arc_span = 1.25f + 0.55f * w_think;
    const float r_in = eff_r * (0.22f + 0.05f * static_cast<float>(f % 3)) * fil_breath;
    const float r_out = eff_r * (0.78f + 0.12f * w_speak) * fil_breath;
    constexpr int kSegs = 16;
    for (int sg = 0; sg < kSegs; ++sg) {
      const float u0 = static_cast<float>(sg) * (1.0f / static_cast<float>(kSegs));
      const float u1 = static_cast<float>(sg + 1) * (1.0f / static_cast<float>(kSegs));
      float s0 = 0.0f, c0 = 1.0f, s1 = 0.0f, c1 = 1.0f;
      fast_sincos(base_ang + u0 * arc_span, s0, c0);
      fast_sincos(base_ang + u1 * arc_span, s1, c1);
      const float rad0 = va_lerp(r_in, r_out, u0) + fast_sin(u0 * 2.0f * PI_F + t + static_cast<float>(f)) * 7.0f * s;
      const float rad1 = va_lerp(r_in, r_out, u1) + fast_sin(u1 * 2.0f * PI_F + t + static_cast<float>(f)) * 7.0f * s;
      const float taper = fast_sin(((u0 + u1) * 0.5f) * PI_F);
      const float alpha = taper * taper * (0.36f + 0.24f * w_vad + 0.32f * w_think + 0.08f * w_speak);
      if (alpha > 0.04f) {
        fast_ribbon_add(it, cx + static_cast<int>(c0 * rad0), cy + static_cast<int>(s0 * rad0),
                        cx + static_cast<int>(c1 * rad1), cy + static_cast<int>(s1 * rad1),
                        fil_hw, scale_color(col, std::fmin(1.0f, alpha)));
      }
    }
  }

  // Veiled Protostellar Orchid Heart (smooth quartic glow disc, controlled dynamic range in Speaking)
  const int heart_r = std::max(5, static_cast<int>(eff_r * (0.20f + 0.04f * w_speak * v_core + 0.05f * w_think)));
  fast_glow_disc_add(it, cx, cy, heart_r,
                     scale_color(lerp_color(c_orchid, c_pink_hi, w_speak * 0.55f),
                                 std::fmin(0.88f, 0.50f + 0.28f * w_think + 0.10f * w_speak * v_core)),
                     scale_color(lerp_color(c_pink_hi, c_magenta, w_speak * 0.45f),
                                 std::fmin(0.62f, 0.28f + 0.08f * w_speak)));

  // 36 Scintillating Nursery Stars with 360° Light-Echo Wave Glints (+ margin stars on wide/tall panels)
  const float wide_ratio = static_cast<float>(std::max(SCREEN_W, SCREEN_H)) / min_dim;
  for (int i = 0; i < 36; ++i) {
    const bool is_margin = (i >= 28 && wide_ratio > 1.15f);
    int sx = cx, sy = cy;
    float r_norm = 0.5f;
    if (is_margin) {
      const float side = (i & 1) ? 1.0f : -1.0f;
      const float spread = 0.58f + static_cast<float>((i * 37) % 100) * 0.0036f;
      const float cross = (static_cast<float>((i * 73) % 100) * 0.01f - 0.5f) * 0.72f;
      if (SCREEN_W > SCREEN_H) {
        sx = cx + static_cast<int>(side * (static_cast<float>(SCREEN_W) * 0.5f) * spread);
        sy = cy + static_cast<int>(cross * static_cast<float>(SCREEN_H));
      } else {
        sx = cx + static_cast<int>(cross * static_cast<float>(SCREEN_W));
        sy = cy + static_cast<int>(side * (static_cast<float>(SCREEN_H) * 0.5f) * spread);
      }
      r_norm = 1.0f;
    } else {
      const float ang = static_cast<float>(i) * 2.39996f +
                        t * (0.04f + static_cast<float>(i % 5) * 0.012f) * ((i & 1) ? 1.0f : -1.0f);
      r_norm = 0.18f + std::sqrt((static_cast<float>(i) + 0.5f) * (1.0f / 28.0f)) * 0.84f;
      float ss = 0.0f, sc = 1.0f;
      fast_sincos(ang, ss, sc);
      sx = cx + static_cast<int>(sc * eff_r * r_norm);
      sy = cy + static_cast<int>(ss * eff_r * r_norm);
    }
    const float echo_glint = is_margin ? 0.0f : (wave_lut[std::clamp<int>(static_cast<int>(r_norm * kInvMaxR * 127.0f + 0.5f), 0, 127)] * 0.65f);
    const float twk = std::clamp<float>(0.42f + 0.58f * fast_sin(t * (1.8f + static_cast<float>(i % 7) * 0.35f) + static_cast<float>(i) * 1.9f) + echo_glint, 0.0f, 1.35f);
    const float alpha = std::clamp<float>((is_margin ? 0.32f : 0.74f) * twk, 0.0f, 0.95f);
    const UiColor col = (i % 3 == 0) ? c_cyan : ((i % 3 == 1) ? c_orchid : UiColor(255, 225, 245));
    const int sr = std::max(1, static_cast<int>((is_margin ? 1.1f : (1.3f + 1.0f * std::fmin(1.2f, twk))) * s));
    fast_glow_disc_add(it, sx, sy, sr, scale_color(col, alpha), scale_color(col, alpha * 0.55f));
    if (!is_margin && twk > 0.85f) {
      const int gl = std::max(2, static_cast<int>((4.0f + 2.4f * echo_glint) * s));
      const UiColor gc = scale_color(c_orchid, std::clamp<float>((twk - 0.85f) * 4.2f, 0.0f, 0.90f));
      fast_line_add(it, sx - gl, sy, sx + gl, sy, gc);
      fast_line_add(it, sx, sy - gl, sx, sy + gl, gc);
    }
  }
}

// ==============================================================================
// Profile 1: "Solaris" (Jewel Core + Organic Plumes + Localized Flares · PPA/Q16)
// ==============================================================================
LATTER_HOT_PIXEL void render_va_solaris(Rgb565Surface &it, const VaRenderCtx &vc) {
  auto &b = va_vol_buffers();
  if (!ensure_solaris_luts(b)) return;

  const int cx = vc.cx, cy = vc.cy;
  const float min_dim = static_cast<float>(SCREEN_MIN_DIM);
  const float s = vc.va_scale;
  const float t = vc.va_t;
  const float v_core = vc.syl_smooth;
  const float w_listen = vc.w_listen;
  const float w_vad = vc.smooth_vad;
  const float w_think = vc.smooth_think;
  const float w_speak = vc.smooth_speak;
  const float w_idle = std::clamp<float>(w_listen * (1.0f - w_vad), 0.0f, 1.0f);

  // Continuous state-paced phase accumulators (serene Ready/Listening -> dynamic Thinking/Speaking)
  static float boil_acc = 0.0f, swirl_acc = 0.0f, prec_acc = 0.0f;
  if (vc.gap_reset) {
    boil_acc = 0.0f;
    swirl_acc = 0.0f;
    prec_acc = 0.0f;
  }
  boil_acc = std::fmod(boil_acc + vc.dt_sec * (0.32f * w_idle + 0.62f * w_vad + 1.15f * w_think + 0.85f * w_speak), 1000.0f);
  swirl_acc = std::fmod(swirl_acc + vc.dt_sec * (0.28f * w_idle + 0.55f * w_vad + 1.05f * w_think + 0.80f * w_speak), 1000.0f);
  prec_acc = std::fmod(prec_acc + vc.dt_sec * (0.10f * w_idle + 0.22f * w_vad + 0.82f * w_think + 0.28f * w_speak), 2.0f * PI_F);

  // Refined jewel-like core sun: subtle at rest (0.076 * min_dim), swelling organically when active (up to 0.110)
  const float r_star = min_dim * (
      0.076f + 0.0022f * fast_sin(t * 0.95f) + 0.014f * w_vad +
      (0.010f + 0.003f * fast_sin(t * 3.8f)) * w_think + (0.016f + 0.018f * v_core) * w_speak);
  const float r_outer = min_dim * 0.475f;
  const float r_star_norm = r_star / r_outer;

  // Precompute 1D Radiation Cascade LUT in PSRAM (sculpted thermal waves + Aurora Emerald ignition)
  float *const rad_lut = b.scratch_lut_a;
  float *const aur_lut = b.scratch_lut_b;
  constexpr float kInvRnMax = 1.0f / 1.08f;
  for (int i = 0; i < 128; ++i) {
    const float rn = static_cast<float>(i) * (1.08f / 127.0f);
    float s_wave = 0.0f;
    float a_wave = 0.0f;
    if (w_speak > 0.02f) {
      for (int k = 0; k < 3; ++k) {
        const float pk = std::fmod(t * 0.66f + static_cast<float>(k) * (1.0f / 3.0f), 1.0f);
        const float wrn = 1.02f * (1.0f - std::pow(std::fmax(0.0f, 1.0f - pk), 1.38f));
        const float sig = 0.068f + 0.060f * wrn;
        const float dr = rn - wrn;
        const float amp = std::fmin(1.0f, pk * 10.0f) * std::pow(std::fmax(0.0f, 1.0f - pk), 0.80f) *
                          (0.42f + 0.42f * voice_at_radius(t, std::clamp<float>(wrn, 0.0f, 1.0f)));
        const float shell = amp * std::exp(-(dr * dr) / (2.0f * sig * sig));
        s_wave += shell * w_speak;
        if (wrn > 0.25f) a_wave += shell * w_speak * va_smoothstep(0.24f, 0.52f, rn);
      }
    }
    if (w_vad > 0.02f) {
      for (int k = 0; k < 2; ++k) {
        const float pk = 1.0f - std::fmod(t * 0.85f + static_cast<float>(k) * 0.5f, 1.0f);
        const float dr = rn - pk * 0.94f;
        const float shell = fast_sin(pk * PI_F) * std::exp(-(dr * dr) * (1.0f / (2.0f * 0.090f * 0.090f)));
        s_wave += shell * 0.34f * w_vad;
        a_wave += shell * 0.62f * w_vad;
      }
    }
    if (w_think > 0.02f) {
      const float pk = 1.0f - std::fmod(t * 0.71f, 1.0f);
      const float dr = rn - pk * 0.88f;
      const float shell = fast_sin(pk * PI_F) * std::exp(-(dr * dr) * (1.0f / (2.0f * 0.088f * 0.088f)));
      s_wave += shell * 0.30f * w_think;
      a_wave += shell * 0.36f * w_think;
    }
    rad_lut[i] = std::fmin(0.88f, s_wave);
    aur_lut[i] = std::fmin(0.78f, a_wave);
  }

  uint16_t *const fb = active_frame_buf16();
  VolPpaBand ppa_band{};
  const bool can_ppa = kVaHasHwPpa && (fb != nullptr) &&
                       compute_vol_ppa_band(cx, cy, r_outer, ppa_band);

  // Pass 1: Dual-Channel Coarse Grid — Organic Parker-Spiral Plumes + Aurora Emerald
  constexpr int N = kVolGridN;
  const VolPolarCell *const polar = b.polar;
  const float *const exp_lut = b.exp_neg_lut;
  uint8_t *const g_solar = b.grid_a_u8;
  uint8_t *const g_aurora = b.grid_b_u8;
  uint16_t *const sprite_hw = b.vol_sprite_hw;
  const uint16_t *const halo_raw = b.solar_halo_raw;
  const uint16_t *const em_raw = b.emerald_raw;
  const uint16_t black_hw = encode_hw_rgb565_raw(0U);

  const float base_aur_gain = std::clamp<float>(0.16f * w_idle + 0.62f * w_vad + 0.56f * w_think + 0.36f * w_speak, 0.14f, 0.78f);
  const float state_corona_k = 0.42f * w_idle + 0.64f * w_vad + 0.72f * w_think + (0.70f + 0.24f * v_core) * w_speak;
  const float reach_scale = 0.78f * w_idle + 0.92f * w_vad + 0.96f * w_think + 1.00f * w_speak;
  const float r_star_inner_skip = r_star_norm * r_star_norm * 0.45f;
  const float inv_annulus = 1.0f / std::fmax(0.05f, 1.0f - r_star_norm);

  float st1 = 0.0f, ct1 = 1.0f, st2 = 0.0f, ct2 = 1.0f;
  fast_sincos(0.42f + 0.10f * fast_sin(swirl_acc * 0.32f), st1, ct1);
  fast_sincos(-0.32f + 0.09f * fast_cos(swirl_acc * 0.28f), st2, ct2);
  const float tv1_sc = 1.22f + 0.18f * w_think;
  const float sw_p5 = -swirl_acc * 0.62f;
  const float sw_p3 = swirl_acc * 0.42f;
  const float sw_p8 = -swirl_acc * 0.88f;
  const float sw_r2 = -swirl_acc * 0.25f;
  const float sw_f1 = -swirl_acc * 1.05f;
  const float sw_f2 = -swirl_acc * (1.35f + 0.95f * w_vad);
  const float sw_pc = swirl_acc * 0.35f;
  constexpr float kInvHalfN = 2.0f / static_cast<float>(N - 1);

  // Precompute 257-entry 1D angular LUTs once per frame (replaces 4 trig calls/cell including 9*ang flutes)
  float *const reach_ang_lut = b.ang_luts;
  float *const flutes_lut = b.ang_luts + 257U;
  float *const crown_ang_lut = b.ang_luts + 514U;
  constexpr float kIdxToAng = (2.0f * PI_F) / 256.0f;
  constexpr float kAngToIdx = 256.0f / (2.0f * PI_F);
  for (int i = 0; i < 256; ++i) {
    const float a = (static_cast<float>(i) - 128.0f) * kIdxToAng;
    reach_ang_lut[i] = 0.08f * va_fast_sin_b(2.0f * a + sw_r2);
    flutes_lut[i] = 0.42f + 0.58f * va_fast_sin_b(9.0f * a + 3.0f * va_fast_sin_b(2.0f * a + sw_f1) + sw_f2);
    crown_ang_lut[i] = 0.62f + 0.38f * va_fast_sin_b(2.0f * a + sw_pc);
  }
  reach_ang_lut[256] = reach_ang_lut[0];
  flutes_lut[256] = flutes_lut[0];
  crown_ang_lut[256] = crown_ang_lut[0];

  for (int gy = 0; gy < N; ++gy) {
    const float v = static_cast<float>(gy) * kInvHalfN - 1.0f;
    const float v2 = v * v;
    const size_t row_off = static_cast<size_t>(gy) * static_cast<size_t>(N);
    const uint8_t *const b_row = kBayer4[gy & 3];
    float u = -1.0f;
    for (int gx = 0; gx < N; ++gx, u += kInvHalfN) {
      const size_t idx = row_off + static_cast<size_t>(gx);
      const float r2 = u * u + v2;
      if (r2 > 1.06f || r2 < r_star_inner_skip) {
        if (can_ppa) {
          sprite_hw[idx] = black_hw;
        } else {
          g_solar[idx] = 0U;
          g_aurora[idx] = 0U;
        }
        continue;
      }
      const VolPolarCell pc = polar[idx];
      const float r = pc.r;
      const float ang = pc.ang;
      const float as = ang * kAngToIdx + 384.0f;
      const int32_t ai_i = static_cast<int32_t>(as);
      const uint32_t ai0 = static_cast<uint32_t>(ai_i) & 255U;
      const float af = as - static_cast<float>(ai_i);

      const float rn = std::clamp<float>((r - r_star_norm) * inv_annulus, 0.0f, 1.06f);
      const int lut_i = std::clamp<int>(static_cast<int>(rn * kInvRnMax * 127.0f + 0.5f), 0, 127);
      const float wave_val = rad_lut[lut_i];
      const float aur_boost = aur_lut[lut_i];

      const float th_tw = ang + 0.85f * rn * rn;
      const float plume = std::clamp<float>(
          0.50f + 0.30f * va_fast_sin_b(5.0f * th_tw + sw_p5) +
              0.20f * va_fast_sin_b(3.0f * th_tw + sw_p3 + 1.2f * rn) +
              0.12f * va_fast_cos_b(8.0f * th_tw + sw_p8 - 2.0f * rn),
          0.0f, 1.0f);
      // Organic plume-warped exponential falloff dissolves into space with zero circular outer rim
      const float reach_ang = reach_ang_lut[ai0] + (reach_ang_lut[ai0 + 1U] - reach_ang_lut[ai0]) * af;
      const float reach = (0.64f + 0.28f * plume + reach_ang) * reach_scale;
      const float rn_org = rn / reach;
      const float edge_fade = 1.0f - va_smoothstep(0.76f, 1.00f, rn);
      const float radial_fall = fast_exp_neg(exp_lut, rn_org * rn_org * 3.4f) * edge_fade;
      const float base_corona = radial_fall * (0.20f + 0.95f * plume * plume) * state_corona_k;
      const float solar_raw = base_corona + wave_val * (0.24f + 0.68f * plume) * radial_fall;
      const float solar_dens = solar_raw / (1.0f + solar_raw * 0.72f);

      const float tu1 = u * ct1 - v * st1;
      const float tv1 = (u * st1 + v * ct1) * tv1_sc;
      const float rt1 = fast_sqrt_vol(tu1 * tu1 + tv1 * tv1);
      const float db1 = (rt1 - 0.68f) * (1.0f / 0.15f);
      const float band1 = fast_exp_neg(exp_lut, db1 * db1);

      const float tu2 = u * ct2 - v * st2;
      const float tv2 = (u * st2 + v * ct2) * 1.18f;
      const float rt2 = fast_sqrt_vol(tu2 * tu2 + tv2 * tv2);
      const float db2 = (rt2 - 0.80f) * (1.0f / 0.13f);
      const float band2 = fast_exp_neg(exp_lut, db2 * db2) * 0.75f;

      const float flutes = flutes_lut[ai0] + (flutes_lut[ai0 + 1U] - flutes_lut[ai0]) * af;
      const float p_rat = std::fabs(tv1) / std::fmax(0.05f, rt1);
      const float crown_ang = crown_ang_lut[ai0] + (crown_ang_lut[ai0 + 1U] - crown_ang_lut[ai0]) * af;
      const float polar_crown = va_lerp(crown_ang, p_rat * p_rat * 1.25f, w_think * 0.9f);
      const float aur_raw = (band1 + band2) * flutes * polar_crown * edge_fade * (base_aur_gain + 0.80f * aur_boost);
      const float aur_dens = aur_raw / (1.0f + aur_raw * 0.65f);

      if (can_ppa) {
        const float dith = (static_cast<float>(b_row[gx & 3]) - 7.5f) * 0.07f;
        const int si = std::clamp<int>(static_cast<int>(solar_dens * 63.0f + dith + 0.5f), 0, 63);
        const int ai = std::clamp<int>(static_cast<int>(aur_dens * 63.0f + dith + 0.5f), 0, 63);
        sprite_hw[idx] = encode_hw_rgb565_raw(add_rgb565_raw(halo_raw[si], em_raw[ai]));
      } else {
        g_solar[idx] = static_cast<uint8_t>(std::clamp<int>(static_cast<int>(solar_dens * 252.0f + 0.5f), 0, 252));
        g_aurora[idx] = static_cast<uint8_t>(std::clamp<int>(static_cast<int>(aur_dens * 252.0f + 0.5f), 0, 252));
      }
    }
  }

  // Pass 2a: Hardware 2D PPA scale on P4, or pure-integer Q16 DDA bilinear upscale on S3/host
  bool used_ppa = false;
  if (can_ppa) {
    used_ppa = ppa_srm_scale_rgb565(fb, SCREEN_W, ppa_band.dst_x0, ppa_band.dst_y0,
                                    ppa_band.dst_w, ppa_band.dst_h,
                                    sprite_hw, N, N, 0, ppa_band.crop_y0, N, ppa_band.crop_h,
                                    true, frame_base_psram_clean());
    if (!used_ppa) {
      for (size_t i = 0; i < static_cast<size_t>(N) * static_cast<size_t>(N); ++i) {
        const UiColor c = rgb565_hw_to_uicolor(sprite_hw[i]);
        g_solar[i] = static_cast<uint8_t>((static_cast<uint32_t>(c.r) * 252U) / 255U);
        g_aurora[i] = static_cast<uint8_t>((static_cast<uint32_t>(c.g > c.r ? (c.g - c.r) : 0U) * 252U) / 255U);
      }
    }
  }

  const float inv_r_star2 = 1.0f / std::fmax(1.0f, r_star * r_star);
  if (!used_ppa) {
    upscale_solaris_cpu(it, fb, cx, cy, r_outer, r_star, g_solar, g_aurora, halo_raw, em_raw);
  }

  // Pass 2b: 3D Boiling Jewel Photosphere (crisp granulation & limb darkening across all states)
  {
    const float warp_k = 19.0f / std::fmax(1.0f, r_star);
    const float spin_x = boil_acc * 4.0f, spin_y = boil_acc * 1.2f;
    const float boil_x = -boil_acc * 2.8f, boil_y = boil_acc * 3.3f;
    const float core_warmth = 0.78f * w_idle + 0.84f * w_vad + 0.88f * w_think + (0.84f + 0.12f * v_core) * w_speak;
    const UiColor *const core_rgb = b.solar_core_rgb;
    const float *const gran = b.gran_tile;
    const float *const swarp = b.sphere_warp;
    const float *const limb_lut = b.limb_lut;

    const int star_r_pad = static_cast<int>(std::ceil(r_star * 1.05f));
    const int sy0 = std::max(clip_y0(), cy - star_r_pad);
    const int sy1 = std::min(clip_y1(), cy + star_r_pad);
    for (int py = sy0; py <= sy1; ++py) {
      const int dy = py - cy;
      const int dy2 = dy * dy;
      const int hw = chord_half_span_int(star_r_pad, dy);
      const int sx0 = std::max(0, cx - hw);
      const int sx1 = std::min(SCREEN_W - 1, cx + hw);
      const uint8_t *const b_row = kBayer4[py & 3];
      uint16_t *const row = (fb != nullptr) ? (fb + static_cast<size_t>(py) * SCREEN_W) : nullptr;
      for (int px = sx0; px <= sx1; ++px) {
        const int dx = px - cx;
        const float rho2 = static_cast<float>(dx * dx + dy2) * inv_r_star2;
        if (rho2 > 1.08f) continue;

        const float rho_cl = std::fmin(1.0f, rho2);
        const int lut_i = std::clamp<int>(static_cast<int>(rho_cl * 255.0f), 0, 255);
        const float warp = swarp[lut_i] * warp_k;
        const float su = static_cast<float>(dx) * warp;
        const float sv = static_cast<float>(dy) * warp;
        const int tx1 = static_cast<int>(std::floor(su + spin_x)) & 63;
        const int ty1 = static_cast<int>(std::floor(sv + spin_y)) & 63;
        const int tx2 = static_cast<int>(std::floor(su * 0.85f - sv * 0.52f + boil_x)) & 63;
        const int ty2 = static_cast<int>(std::floor(su * 0.52f + sv * 0.85f + boil_y)) & 63;

        const float g_mix = 0.58f * gran[(ty1 << 6) | tx1] + 0.42f * gran[(ty2 << 6) | tx2];
        const float gran_v = 0.42f + 0.58f * g_mix;
        const float raw_l = 0.14f + 0.86f * gran_v * limb_lut[lut_i] * core_warmth;
        const float lum = std::clamp<float>(raw_l / (1.0f + std::fmax(0.0f, raw_l - 0.65f) * 0.75f), 0.14f, 0.96f);
        const int ci = std::clamp<int>(
            static_cast<int>(lum * 255.0f + (static_cast<float>(b_row[px & 3]) - 7.5f) * 0.30f + 0.5f), 0, 255);
        const UiColor sc = core_rgb[ci];

        if (rho2 <= 0.78f) {
          if (row != nullptr) row[px] = encode_hw_rgb565_unmapped(sc);
          else fast_pixel(it, px, py, sc);
        } else {
          const float feather = va_smoothstep(1.08f, 0.78f, rho2);
          const UiColor bg = (row != nullptr) ? rgb565_hw_to_uicolor(row[px]) : UiColor(0, 0, 0);
          const UiColor out{
              static_cast<uint8_t>(std::clamp<float>(va_lerp(static_cast<float>(bg.r), static_cast<float>(sc.r), feather), 0.0f, 255.0f)),
              static_cast<uint8_t>(std::clamp<float>(va_lerp(static_cast<float>(bg.g), static_cast<float>(sc.g), feather), 0.0f, 255.0f)),
              static_cast<uint8_t>(std::clamp<float>(va_lerp(static_cast<float>(bg.b), static_cast<float>(sc.b), feather), 0.0f, 255.0f)),
          };
          if (row != nullptr) row[px] = encode_hw_rgb565_unmapped(out);
          else fast_pixel(it, px, py, out);
        }
      }
    }
  }

  // Pass 3: Native Full-Res Sculpted Solar Plasma Ribbons (controlled fire, zero white blowout)
  const UiColor c_warm_gold(255, 214, 118), c_gold(255, 186, 28), c_amber(245, 96, 14);
  const UiColor c_crimson(172, 28, 8), c_emerald(32, 198, 108);

  // 3A. 5 Localized Asymmetric Breathing Magnetic Prominence Loops (zero enclosing sphere cage)
  const float arch_h_base = r_star * (0.28f * w_idle + 0.68f * w_vad + 1.12f * w_think + (1.05f + 0.52f * v_core) * w_speak);
  const Mat3 prec = Mat3::from_euler(0.42f * fast_sin(swirl_acc * 0.35f), prec_acc, 0.30f * fast_cos(swirl_acc * 0.30f));
  const float r_occ2 = r_star * r_star * 0.92f;
  static constexpr float kLatCenter[5] = {-0.62f, 0.48f, -0.18f, 0.72f, -0.44f};
  static constexpr float kTilt[5] = {0.42f, -0.50f, 0.36f, -0.40f, 0.54f};

  struct ArchPt {
    int x;
    int y;
    float z;
    float dist2;
  };
  ArchPt pts[21];
  for (int a = 0; a < 5; ++a) {
    const float lp = std::fmod(swirl_acc * (0.14f + 0.035f * static_cast<float>(a % 3)) + static_cast<float>(a) * 0.213f, 1.0f);
    const float life = std::pow(std::fmax(0.0f, fast_sin(lp * PI_F)), 0.75f);
    if (life < 0.06f) continue;

    const float az_c = static_cast<float>(a) * (2.0f * PI_F / 5.0f) + 0.35f;
    const float span_phi = 0.62f + 0.08f * static_cast<float>(a % 4);
    float s_tilt = 0.0f, c_tilt = 1.0f;
    fast_sincos(kTilt[a], s_tilt, c_tilt);
    const float h_arch = arch_h_base * (0.76f + 0.36f * life);
    for (int sg = 0; sg <= 20; ++sg) {
      const float u = static_cast<float>(sg) * 0.05f;
      const float du = (u - 0.5f) * span_phi;
      const float lat = std::clamp<float>(kLatCenter[a] + du * c_tilt, -1.25f, 1.25f);
      float s_lat = 0.0f, c_lat = 1.0f;
      fast_sincos(lat, s_lat, c_lat);
      const float lon = az_c + (du * s_tilt) / std::fmax(0.35f, c_lat);
      float s_lon = 0.0f, c_lon = 1.0f;
      fast_sincos(lon, s_lon, c_lon);
      const float rr = r_star + h_arch * std::pow(std::fmax(0.0f, fast_sin(u * PI_F)), 1.32f);
      const Vec3 v3 = prec.transform({rr * c_lat * c_lon, rr * s_lat, rr * c_lat * s_lon});
      pts[sg] = ArchPt{cx + static_cast<int>(v3.x), cy + static_cast<int>(v3.y), v3.z, v3.x * v3.x + v3.y * v3.y};
    }

    const float knot_u = std::fmod(swirl_acc * (0.40f + 0.45f * w_think + 0.25f * w_speak) + static_cast<float>(a) * 0.19f, 1.0f);
    for (int sg = 0; sg < 20; ++sg) {
      const ArchPt &p0 = pts[sg], &p1 = pts[sg + 1];
      const float z_mid = 0.5f * (p0.z + p1.z);
      if (z_mid > 0.0f && p0.dist2 < r_occ2 && p1.dist2 < r_occ2) continue;
      const float u_mid = (static_cast<float>(sg) + 0.5f) * 0.05f;
      const float arch_env = std::fmax(0.0f, fast_sin(u_mid * PI_F));
      const float front_k = (z_mid <= 0.0f) ? 1.0f : 0.45f;
      float dk = std::fabs(u_mid - knot_u);
      dk = std::fmin(dk, 1.0f - dk);
      const float knot_g = std::exp(-(dk * dk) * (1.0f / (0.14f * 0.14f))) * (0.28f + 0.62f * w_think + 0.52f * w_speak);
      const float bright_k = (0.46f * w_idle + 0.74f * w_vad + 0.90f * w_think + (0.80f + 0.22f * v_core) * w_speak) * front_k;

      const int outer_hw = std::max(1, static_cast<int>((1.4f + 1.0f * arch_env * (0.45f + 0.45f * w_speak)) * s + 0.5f));
      const int inner_hw = (knot_g > 0.45f) ? std::max(1, static_cast<int>(0.85f * s + 0.5f)) : 0;
      const UiColor sheath_c = lerp_color(c_crimson, c_amber, 0.45f + 0.55f * arch_env);
      fast_ribbon_add(it, p0.x, p0.y, p1.x, p1.y, outer_hw,
                      scale_color(sheath_c, std::clamp<float>(0.22f * arch_env * life * bright_k, 0.0f, 0.38f)));
      const UiColor spine_base = lerp_color(c_amber, c_gold, std::clamp<float>(0.35f + 0.65f * knot_g, 0.0f, 1.0f));
      const UiColor spine_c = lerp_color(spine_base, c_warm_gold, std::clamp<float>(knot_g * 0.42f, 0.0f, 0.48f));
      fast_ribbon_add(it, p0.x, p0.y, p1.x, p1.y, inner_hw,
                      scale_color(spine_c, std::clamp<float>((0.28f + 0.24f * knot_g) * arch_env * life * bright_k, 0.0f, 0.54f)));
    }
  }

  // 3B. 6 Dynamic Erupting Open Solar Flare Whips (quiet in Ready/Listening; sculpted un-blown fire)
  const float whip_gain = 0.34f * w_vad + 0.24f * w_think + 0.62f * w_speak;
  if (whip_gain > 0.03f) {
    const float whip_max_l = r_star * (1.15f * w_vad + 0.85f * w_think + (1.55f + 0.85f * v_core) * w_speak);
    for (int f = 0; f < 6; ++f) {
      const float ep = std::fmod(swirl_acc * (0.42f + 0.11f * static_cast<float>(f % 3)) + static_cast<float>(f) * 0.173f, 1.0f);
      const float env = std::pow(std::fmax(0.0f, fast_sin(ep * PI_F)), 0.72f);
      if (env < 0.05f) continue;

      const float reach_var = 0.72f + 0.34f * (static_cast<float>((f * 37) % 10) * (1.0f / 9.0f));
      const float L = std::fmin(r_outer - r_star * 1.10f, whip_max_l * env * reach_var);
      if (L < 6.0f) continue;

      const float th0 = static_cast<float>(f) * (2.0f * PI_F / 6.0f) + swirl_acc * 0.16f + fast_sin(swirl_acc * 0.55f + static_cast<float>(f) * 1.4f) * 0.18f;
      const float bend = ((f & 1) ? 1.0f : -1.0f) * (0.58f + 0.28f * ep);
      float s0 = 0.0f, c0 = 1.0f, sm = 0.0f, cm = 1.0f, se = 0.0f, ce = 1.0f;
      fast_sincos(th0, s0, c0);
      fast_sincos(th0 + 0.30f * bend, sm, cm);
      fast_sincos(th0 + 0.68f * bend, se, ce);
      const float ax = static_cast<float>(cx) + c0 * (r_star * 0.94f), ay = static_cast<float>(cy) + s0 * (r_star * 0.94f);
      const float mx = static_cast<float>(cx) + cm * (r_star + 0.56f * L), my = static_cast<float>(cy) + sm * (r_star + 0.56f * L);
      const float ex = static_cast<float>(cx) + ce * (r_star + L), ey = static_cast<float>(cy) + se * (r_star + L);

      int px_i = static_cast<int>(ax), py_i = static_cast<int>(ay);
      for (int sg = 1; sg <= 12; ++sg) {
        const float u = static_cast<float>(sg) * (1.0f / 12.0f);
        const float iu = 1.0f - u;
        const int nx_i = static_cast<int>(iu * iu * ax + 2.0f * iu * u * mx + u * u * ex);
        const int ny_i = static_cast<int>(iu * iu * ay + 2.0f * iu * u * my + u * u * ey);
        const float taper = std::pow(std::fmax(0.0f, 1.0f - u), 0.85f) * env * whip_gain;
        UiColor col;
        if (u < 0.26f) col = lerp_color(c_warm_gold, c_gold, u / 0.26f);
        else if (u < 0.64f) col = lerp_color(c_gold, c_amber, (u - 0.26f) / 0.38f);
        else col = lerp_color(c_amber, c_crimson, (u - 0.64f) / 0.36f);
        const int sheath_hw = std::max(1, static_cast<int>((1.85f * (1.0f - 0.72f * u)) * s + 0.5f));
        const int core_hw = std::max(0, static_cast<int>((0.80f * (1.0f - 0.75f * u)) * s + 0.5f));
        fast_ribbon_add(it, px_i, py_i, nx_i, ny_i, sheath_hw,
                        scale_color(lerp_color(c_amber, c_crimson, u), std::clamp<float>(taper * 0.22f, 0.0f, 0.36f)));
        fast_ribbon_add(it, px_i, py_i, nx_i, ny_i, core_hw,
                        scale_color(col, std::clamp<float>(taper * 0.50f, 0.0f, 0.60f)));
        px_i = nx_i;
        py_i = ny_i;
      }
    }
  }

  // 3C. Coronal Embers & Aurora Emerald Glimmers (serene in Ready/Listening; fiery streaks in Speaking)
  const int streak_hw = std::max(1, static_cast<int>(0.90f * s + 0.5f));
  const float ember_alpha_k = 0.24f * w_idle + 0.50f * w_vad + 0.54f * w_think + 0.58f * w_speak;
  for (int i = 0; i < 50; ++i) {
    if (i >= 34) {
      const float ang = static_cast<float>(i) * 2.3999f - swirl_acc * (0.14f + 0.14f * w_vad);
      const float rn = 0.42f + static_cast<float>((i * 37) % 100) * 0.0050f;
      const float rr = r_star + rn * (r_outer - r_star);
      const float twk = 0.42f + 0.58f * fast_sin(swirl_acc * (2.0f + static_cast<float>(i % 5) * 0.35f) + static_cast<float>(i) * 1.9f);
      const float alpha = std::clamp<float>((0.20f * w_idle + 0.60f * w_vad + 0.48f * w_think + 0.44f * w_speak) * twk, 0.0f, 0.78f);
      float es = 0.0f, ec = 1.0f;
      fast_sincos(ang, es, ec);
      const int er = std::max(1, static_cast<int>((1.2f + 0.85f * twk) * s));
      fast_glow_disc_add(it, cx + static_cast<int>(ec * rr), cy + static_cast<int>(es * rr),
                         er, scale_color(c_emerald, alpha), scale_color(c_emerald, alpha * 0.52f));
    } else {
      if (w_idle > 0.55f && (i & 1) == 1) continue;
      const float mp = std::fmod(swirl_acc * (0.28f + 0.16f * w_speak + static_cast<float>(i % 4) * 0.04f) + static_cast<float>(i) * 0.0294f, 1.0f);
      const float rr = r_star * 1.08f + mp * (r_outer * 0.92f - r_star * 1.08f);
      const float ang = static_cast<float>(i) * 2.3999f + swirl_acc * 0.14f + 0.78f * mp * mp;
      float ms = 0.0f, mc = 1.0f;
      fast_sincos(ang, ms, mc);
      const int sx = cx + static_cast<int>(mc * rr);
      const int sy = cy + static_cast<int>(ms * rr);
      const float env = std::fmax(0.0f, fast_sin(mp * PI_F)) * ember_alpha_k;
      const UiColor col = (mp < 0.35f) ? c_gold : ((mp < 0.72f) ? c_amber : c_crimson);
      if (w_speak > 0.25f) {
        const float p_mp = std::fmax(0.0f, mp - 0.050f);
        const float p_r = r_star * 1.08f + p_mp * (r_outer * 0.92f - r_star * 1.08f);
        const float p_ang = static_cast<float>(i) * 2.3999f + swirl_acc * 0.14f + 0.78f * p_mp * p_mp;
        float ps = 0.0f, pc = 1.0f;
        fast_sincos(p_ang, ps, pc);
        fast_ribbon_add(it, cx + static_cast<int>(pc * p_r), cy + static_cast<int>(ps * p_r),
                        sx, sy, streak_hw, scale_color(col, std::clamp<float>(env * 0.75f, 0.0f, 0.65f)));
      } else {
        const int mr = std::max(1, static_cast<int>((1.25f + 0.90f * (1.0f - mp)) * s));
        fast_glow_disc_add(it, sx, sy, mr, scale_color(col, std::clamp<float>(env * 0.80f, 0.0f, 0.72f)),
                           scale_color(col, std::clamp<float>(env * 0.42f, 0.0f, 0.42f)));
      }
    }
  }
}

}  // namespace latter_ui::va_detail
