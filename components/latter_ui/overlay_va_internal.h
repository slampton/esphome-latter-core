#pragma once

// ==============================================================================
// Latter Voice Assistant Overlay Internal Helpers & Cross-TU Declarations
// (components/latter_ui/overlay_va_internal.h)
// Component-local internal header; NOT part of staged include/ public API.
// ==============================================================================

#include "ui_compositor.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace latter_ui::va_detail {

#if (defined(USE_ESP32) && (LATTER_CHIP_P4 != 0)) || \
    (defined(LATTER_HOST_TEST) && (LATTER_CHIP_P4 != 0) && defined(LATTER_FB_PPA) && (LATTER_FB_PPA != 0))
inline constexpr bool kVaHasHwPpa = true;
#else
inline constexpr bool kVaHasHwPpa = false;
#endif

struct VaRenderCtx {
  int cx{SCREEN_CX};
  int cy{SCREEN_CY};
  uint32_t now_ms{0U};
  uint32_t speak_start_ms{0U};
  float dt_sec{0.06f};
  float va_t{0.0f};
  float va_scale{1.0f};
  float smooth_vad{0.0f};
  float smooth_think{0.0f};
  float smooth_speak{0.0f};
  float w_listen{1.0f};
  float think_exit_hold{0.0f};
  float syl_smooth{0.35f};
  bool is_speaking{false};
  bool is_thinking{false};
  bool va_vad_active{false};
  bool gap_reset{false};
  UiColor theme_primary{0x6B8E9EU};
  UiColor col_white{0xFFFFFFU};
  UiColor col_solaris_gold{0xFFDC1EU};

  inline int va_px(int v466) const noexcept {
    return static_cast<int>(static_cast<float>(v466) * va_scale + 0.5f);
  }
};

inline float va_smoothstep(float e0, float e1, float x) noexcept {
  const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

inline float va_lerp(float a, float b, float t) noexcept {
  return a + (b - a) * t;
}

// Branchless bounded-range trig using kFastSin256 (full float32 precision for |rad| <= 3200 rad;
// safe for per-session VA timers and swirl_acc wrapped mod 1000, zero fmod/floor branches).
inline float va_fast_sin_b(float rad) noexcept {
  constexpr float kScale = static_cast<float>(256.0 / (2.0 * 3.14159265358979323846));
  const float s = rad * kScale;
  const int32_t t = static_cast<int32_t>(s);
  const int32_t idx_i = t - static_cast<int32_t>(s < static_cast<float>(t));
  const float frac = s - static_cast<float>(idx_i);
  const uint32_t i0 = static_cast<uint32_t>(idx_i) & 255U;
  return kFastSin256[i0] + (kFastSin256[i0 + 1U] - kFastSin256[i0]) * frac;
}

inline float va_fast_cos_b(float rad) noexcept {
  constexpr float kScale = static_cast<float>(256.0 / (2.0 * 3.14159265358979323846));
  const float s = rad * kScale;
  const int32_t t = static_cast<int32_t>(s);
  const int32_t idx_i = t - static_cast<int32_t>(s < static_cast<float>(t));
  const float frac = s - static_cast<float>(idx_i);
  const uint32_t i0 = (static_cast<uint32_t>(idx_i) + 64U) & 255U;
  return kFastSin256[i0] + (kFastSin256[i0 + 1U] - kFastSin256[i0]) * frac;
}

inline void va_fast_sincos_b(float rad, float &out_s, float &out_c) noexcept {
  constexpr float kScale = static_cast<float>(256.0 / (2.0 * 3.14159265358979323846));
  const float s = rad * kScale;
  const int32_t t = static_cast<int32_t>(s);
  const int32_t idx_i = t - static_cast<int32_t>(s < static_cast<float>(t));
  const float frac = s - static_cast<float>(idx_i);
  const uint32_t is = static_cast<uint32_t>(idx_i) & 255U;
  const uint32_t ic = (is + 64U) & 255U;
  out_s = kFastSin256[is] + (kFastSin256[is + 1U] - kFastSin256[is]) * frac;
  out_c = kFastSin256[ic] + (kFastSin256[ic + 1U] - kFastSin256[ic]) * frac;
}

// Nyquist-safe traveling vocal envelope (<= 8.9 rad/s, >= 7 samples/cycle at 10 FPS)
// with 550 ms core-to-bezel propagation lag.
inline float voice_at_radius(float va_t, float u_norm) noexcept {
  const float tr = va_t - u_norm * 0.55f;
  return std::clamp(0.48f + 0.24f * fast_sin(tr * 3.1f) +
                        0.18f * fast_sin(tr * 6.2f + 0.9f) +
                        0.10f * fast_cos(tr * 8.9f + 2.1f),
                    0.16f, 1.0f);
}

inline ProjectedPoint va_project_3d(Vec3 v, int cx, int cy, float va_scale) noexcept {
  const float denom = std::fmax(40.0f, v.z + 320.0f);
  const float k = (260.0f * va_scale) / denom;
  const int sx = cx + static_cast<int>(v.x * k);
  const int sy = cy + static_cast<int>(v.y * k);
  return {sx, sy, k, is_inside_bezel(sx, sy, 4)};
}

// Rec.709 chroma + luma lift so muted theme_primary values stay vivid on #000000.
inline UiColor lift_theme_color(UiColor c, float boost = 1.38f) noexcept {
  const float mx = static_cast<float>(std::max({c.r, c.g, c.b, static_cast<uint8_t>(1)}));
  const float sc = std::fmin(242.0f / mx, boost);
  const float r = std::clamp(static_cast<float>(c.r) * sc, 0.0f, 255.0f);
  const float g = std::clamp(static_cast<float>(c.g) * sc, 0.0f, 255.0f);
  const float b = std::clamp(static_cast<float>(c.b) * sc, 0.0f, 255.0f);
  const float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
  return UiColor{
      static_cast<uint8_t>(std::clamp(y + (r - y) * 1.28f, 0.0f, 255.0f)),
      static_cast<uint8_t>(std::clamp(y + (g - y) * 1.28f, 0.0f, 255.0f)),
      static_cast<uint8_t>(std::clamp(y + (b - y) * 1.28f, 0.0f, 255.0f)),
  };
}

// Division-free 4x4 Bayer RGB565 dither (8.8 fixed-point RGB channels in 0..65280).
inline uint16_t dither_rgb565_fast(uint32_t r88, uint32_t g88, uint32_t b88, int bayer) noexcept {
  const uint32_t th = static_cast<uint32_t>(bayer & 15) * 16U + 8U;
  const uint32_t rc = (r88 > 65280U) ? 65280U : r88;
  const uint32_t gc = (g88 > 65280U) ? 65280U : g88;
  const uint32_t bc = (b88 > 65280U) ? 65280U : b88;
  uint32_t r = (((rc * (31U * 257U) + 0x8000U) >> 16) + th) >> 8;
  uint32_t g = (((gc * (63U * 257U) + 0x8000U) >> 16) + th) >> 8;
  uint32_t b = (((bc * (31U * 257U) + 0x8000U) >> 16) + th) >> 8;
  if (r > 31U) r = 31U;
  if (g > 63U) g = 63U;
  if (b > 31U) b = 31U;
  return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

// Branchless saturating RGB565 additive helper (raw little-endian RGB565 inputs).
inline uint16_t add_rgb565_raw(uint16_t a, uint16_t b) noexcept {
  const uint32_t r = ((a >> 11) & 0x1FU) + ((b >> 11) & 0x1FU);
  const uint32_t g = ((a >> 5) & 0x3FU) + ((b >> 5) & 0x3FU);
  const uint32_t bl = (a & 0x1FU) + (b & 0x1FU);
  const uint32_t rc = (r > 31U) ? 31U : r;
  const uint32_t gc = (g > 63U) ? 63U : g;
  const uint32_t bc = (bl > 31U) ? 31U : bl;
  return static_cast<uint16_t>((rc << 11) | (gc << 5) | bc);
}

// D-091 IPS-safe single-map saturating additive pixel blend over active_frame_buf16().
inline void fast_pixel_add(Rgb565Surface &it, int x, int y, UiColor c) noexcept {
  if (x < 0 || x >= SCREEN_W || !row_in_clip_band(y)) return;
  if (c.r == 0 && c.g == 0 && c.b == 0) return;
  uint16_t *fb = active_frame_buf16();
  if (fb == nullptr) {
    fast_pixel(it, x, y, c);
    return;
  }
  const UiColor fg = map_panel_color(c);
  uint16_t &dst = fb[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)];
  const uint16_t bg_raw = decode_hw_rgb565_raw(dst);
  const uint16_t fg_raw = static_cast<uint16_t>(((static_cast<uint16_t>(fg.r) & 0xF8U) << 8) |
                                                ((static_cast<uint16_t>(fg.g) & 0xFCU) << 3) |
                                                (static_cast<uint16_t>(fg.b) >> 3));
  dst = encode_hw_rgb565_raw(add_rgb565_raw(bg_raw, fg_raw));
}

inline void fast_line_add(Rgb565Surface &it, int x0, int y0, int x1, int y1, UiColor c) noexcept {
  if (c.r == 0 && c.g == 0 && c.b == 0) return;
  constexpr int kMaxCoord = SCREEN_W + SCREEN_H;
  if (x0 < -kMaxCoord || x0 > kMaxCoord * 2 || y0 < -kMaxCoord || y0 > kMaxCoord * 2 ||
      x1 < -kMaxCoord || x1 > kMaxCoord * 2 || y1 < -kMaxCoord || y1 > kMaxCoord * 2) {
    return;
  }
  uint16_t *fb = active_frame_buf16();
  const UiColor fg = map_panel_color(c);
  const uint16_t fg_raw = static_cast<uint16_t>(((static_cast<uint16_t>(fg.r) & 0xF8U) << 8) |
                                                ((static_cast<uint16_t>(fg.g) & 0xFCU) << 3) |
                                                (static_cast<uint16_t>(fg.b) >> 3));
  if (fb != nullptr && fg_raw == 0U) return;
  const int cx0 = std::max(0, clip_x0());
  const int cx1 = std::min(SCREEN_W - 1, clip_x1());
  const int cy0 = clip_y0();
  const int cy1 = clip_y1();
  const int endian_mode = (fb != nullptr) ? active_frame_endian_mode() : 0;
  int dx = std::abs(x1 - x0);
  int dy = -std::abs(y1 - y0);
  const int sx = (x0 < x1) ? 1 : -1;
  const int sy = (y0 < y1) ? 1 : -1;
  int err = dx + dy;
  if (fb != nullptr) {
    if constexpr (kFixedFrameEndianMode == 1) {
      (void)endian_mode;
      for (;;) {
        if (x0 >= cx0 && x0 <= cx1 && y0 >= cy0 && y0 <= cy1) {
          uint16_t &dst = fb[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0)];
          dst = add_rgb565_raw(dst, fg_raw);
        }
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
      }
      return;
    } else if constexpr (kFixedFrameEndianMode == 2) {
      (void)endian_mode;
      for (;;) {
        if (x0 >= cx0 && x0 <= cx1 && y0 >= cy0 && y0 <= cy1) {
          uint16_t &dst = fb[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0)];
          dst = bswap16_u16(add_rgb565_raw(bswap16_u16(dst), fg_raw));
        }
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
      }
      return;
    }
  }
  if (fb != nullptr && (endian_mode == 1 || endian_mode < 0)) {
    for (;;) {
      if (x0 >= cx0 && x0 <= cx1 && y0 >= cy0 && y0 <= cy1) {
        uint16_t &dst = fb[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0)];
        dst = add_rgb565_raw(dst, fg_raw);
      }
      if (x0 == x1 && y0 == y1) break;
      const int e2 = 2 * err;
      if (e2 >= dy) {
        err += dy;
        x0 += sx;
      }
      if (e2 <= dx) {
        err += dx;
        y0 += sy;
      }
    }
    return;
  }
  if (fb != nullptr && endian_mode == 2) {
    for (;;) {
      if (x0 >= cx0 && x0 <= cx1 && y0 >= cy0 && y0 <= cy1) {
        uint16_t &dst = fb[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0)];
        dst = bswap16_u16(add_rgb565_raw(bswap16_u16(dst), fg_raw));
      }
      if (x0 == x1 && y0 == y1) break;
      const int e2 = 2 * err;
      if (e2 >= dy) {
        err += dy;
        x0 += sx;
      }
      if (e2 <= dx) {
        err += dx;
        y0 += sy;
      }
    }
    return;
  }
  for (;;) {
    if (x0 >= cx0 && x0 <= cx1 && y0 >= cy0 && y0 <= cy1) {
      if (fb != nullptr) {
        uint16_t &dst = fb[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0)];
        dst = encode_hw_rgb565_raw(add_rgb565_raw(decode_hw_rgb565_raw(dst), fg_raw));
      } else {
        fast_pixel(it, x0, y0, c);
      }
    }
    if (x0 == x1 && y0 == y1) break;
    const int e2 = 2 * err;
    if (e2 >= dy) {
      err += dy;
      x0 += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y0 += sy;
    }
  }
}

inline void fast_thick_line_add(Rgb565Surface &it, int x0, int y0, int x1, int y1, UiColor c) noexcept {
  fast_line_add(it, x0, y0, x1, y1, c);
  if (std::abs(x1 - x0) >= std::abs(y1 - y0)) {
    fast_line_add(it, x0, y0 + 1, x1, y1 + 1, scale_color(c, 0.55f));
  } else {
    fast_line_add(it, x0 + 1, y0, x1 + 1, y1, scale_color(c, 0.55f));
  }
}

// Feathered perpendicular-offset additive plasma ribbon (half_w in px, scaled by va_scale).
inline void fast_ribbon_add(Rgb565Surface &it, int x0, int y0, int x1, int y1, int half_w, UiColor c) noexcept {
  if (c.r == 0 && c.g == 0 && c.b == 0) return;
  constexpr int kMaxCoord = SCREEN_W + SCREEN_H;
  if (x0 < -kMaxCoord || x0 > kMaxCoord * 2 || y0 < -kMaxCoord || y0 > kMaxCoord * 2 ||
      x1 < -kMaxCoord || x1 > kMaxCoord * 2 || y1 < -kMaxCoord || y1 > kMaxCoord * 2) {
    return;
  }
  fast_line_add(it, x0, y0, x1, y1, c);
  const int hw = std::min(half_w, 8);
  if (hw <= 0) return;
  const bool horiz = std::abs(x1 - x0) >= std::abs(y1 - y0);
  const int ox = horiz ? 0 : 1;
  const int oy = horiz ? 1 : 0;
  const float inv_span = 1.0f / static_cast<float>(hw + 1);
  for (int d = 1; d <= hw; ++d) {
    const float u = 1.0f - static_cast<float>(d) * inv_span;
    const UiColor sc = scale_color(c, u * u * 0.85f);
    if (sc.r == 0 && sc.g == 0 && sc.b == 0) break;
    fast_line_add(it, x0 + ox * d, y0 + oy * d, x1 + ox * d, y1 + oy * d, sc);
    fast_line_add(it, x0 - ox * d, y0 - oy * d, x1 - ox * d, y1 - oy * d, sc);
  }
}

// Smooth quartic (1 - r^2/R^2)^2 additive glow disc (zero sqrt, 64-entry radial RGB565 LUT, zero float in pixel loop).
inline void fast_glow_disc_add(Rgb565Surface &it, int cx, int cy, int r, UiColor c_core, UiColor c_halo) noexcept {
  if (r <= 0) {
    fast_pixel_add(it, cx, cy, c_core);
    return;
  }
  if (!c_core.is_on() && !c_halo.is_on()) return;
  const int y0 = std::max(clip_y0(), cy - r);
  const int y1 = std::min(clip_y1(), cy + r);
  const int eff_x0 = std::max(0, clip_x0());
  const int eff_x1 = std::min(SCREEN_W - 1, clip_x1());
  if (y0 > y1 || eff_x0 > eff_x1) return;

  const UiColor mc = map_panel_color(c_core);
  const UiColor mh = map_panel_color(c_halo);
  uint16_t raw_lut[64];
  for (int i = 0; i < 64; ++i) {
    const float u2 = (static_cast<float>(i) + 0.5f) * (1.0f / 64.0f);
    const float om = 1.0f - u2;
    const float fall = om * om;
    const int cr = std::min(255, static_cast<int>((static_cast<float>(mc.r) * om + static_cast<float>(mh.r) * u2) * fall + 0.5f));
    const int cg = std::min(255, static_cast<int>((static_cast<float>(mc.g) * om + static_cast<float>(mh.g) * u2) * fall + 0.5f));
    const int cb = std::min(255, static_cast<int>((static_cast<float>(mc.b) * om + static_cast<float>(mh.b) * u2) * fall + 0.5f));
    raw_lut[i] = static_cast<uint16_t>(
        ((static_cast<uint16_t>(cr) & 0xF8U) << 8) |
        ((static_cast<uint16_t>(cg) & 0xFCU) << 3) |
        (static_cast<uint16_t>(cb) >> 3));
  }

  const uint32_t r2 = static_cast<uint32_t>(std::max(1, r * r));
  const uint32_t inv_r2_q18 = std::max<uint32_t>(1U, (64U << 18) / r2);
  uint16_t *const fb = active_frame_buf16();
  const int endian_mode = (fb != nullptr) ? active_frame_endian_mode() : 0;

  if (fb != nullptr) {
    if constexpr (kFixedFrameEndianMode == 1) {
      (void)endian_mode;
      for (int py = y0; py <= y1; ++py) {
        const int dy = py - cy;
        const int hw = chord_half_span_int(r, dy);
        const int x0 = std::max(eff_x0, cx - hw);
        const int x1 = std::min(eff_x1, cx + hw);
        if (x0 > x1) continue;
        const uint32_t dy2 = static_cast<uint32_t>(dy * dy);
        uint16_t *const row = fb + static_cast<size_t>(py) * SCREEN_W;
        for (int px = x0; px <= x1; ++px) {
          const int dx = px - cx;
          const uint32_t d2 = static_cast<uint32_t>(dx * dx) + dy2;
          if (d2 >= r2) continue;
          const uint32_t idx = std::min<uint32_t>(63U, (d2 * inv_r2_q18) >> 18);
          const uint16_t fg_raw = raw_lut[idx];
          if (fg_raw != 0U) row[px] = add_rgb565_raw(row[px], fg_raw);
        }
      }
      return;
    } else if constexpr (kFixedFrameEndianMode == 2) {
      (void)endian_mode;
      for (int py = y0; py <= y1; ++py) {
        const int dy = py - cy;
        const int hw = chord_half_span_int(r, dy);
        const int x0 = std::max(eff_x0, cx - hw);
        const int x1 = std::min(eff_x1, cx + hw);
        if (x0 > x1) continue;
        const uint32_t dy2 = static_cast<uint32_t>(dy * dy);
        uint16_t *const row = fb + static_cast<size_t>(py) * SCREEN_W;
        for (int px = x0; px <= x1; ++px) {
          const int dx = px - cx;
          const uint32_t d2 = static_cast<uint32_t>(dx * dx) + dy2;
          if (d2 >= r2) continue;
          const uint32_t idx = std::min<uint32_t>(63U, (d2 * inv_r2_q18) >> 18);
          const uint16_t fg_raw = raw_lut[idx];
          if (fg_raw != 0U) row[px] = bswap16_u16(add_rgb565_raw(bswap16_u16(row[px]), fg_raw));
        }
      }
      return;
    }
  }

  if (fb != nullptr && (endian_mode == 1 || endian_mode < 0)) {
    for (int py = y0; py <= y1; ++py) {
      const int dy = py - cy;
      const int hw = chord_half_span_int(r, dy);
      const int x0 = std::max(eff_x0, cx - hw);
      const int x1 = std::min(eff_x1, cx + hw);
      if (x0 > x1) continue;
      const uint32_t dy2 = static_cast<uint32_t>(dy * dy);
      uint16_t *const row = fb + static_cast<size_t>(py) * SCREEN_W;
      for (int px = x0; px <= x1; ++px) {
        const int dx = px - cx;
        const uint32_t d2 = static_cast<uint32_t>(dx * dx) + dy2;
        if (d2 >= r2) continue;
        const uint32_t idx = std::min<uint32_t>(63U, (d2 * inv_r2_q18) >> 18);
        const uint16_t fg_raw = raw_lut[idx];
        if (fg_raw != 0U) row[px] = add_rgb565_raw(row[px], fg_raw);
      }
    }
    return;
  }
  if (fb != nullptr && endian_mode == 2) {
    for (int py = y0; py <= y1; ++py) {
      const int dy = py - cy;
      const int hw = chord_half_span_int(r, dy);
      const int x0 = std::max(eff_x0, cx - hw);
      const int x1 = std::min(eff_x1, cx + hw);
      if (x0 > x1) continue;
      const uint32_t dy2 = static_cast<uint32_t>(dy * dy);
      uint16_t *const row = fb + static_cast<size_t>(py) * SCREEN_W;
      for (int px = x0; px <= x1; ++px) {
        const int dx = px - cx;
        const uint32_t d2 = static_cast<uint32_t>(dx * dx) + dy2;
        if (d2 >= r2) continue;
        const uint32_t idx = std::min<uint32_t>(63U, (d2 * inv_r2_q18) >> 18);
        const uint16_t fg_raw = raw_lut[idx];
        if (fg_raw != 0U) row[px] = bswap16_u16(add_rgb565_raw(bswap16_u16(row[px]), fg_raw));
      }
    }
    return;
  }

  for (int py = y0; py <= y1; ++py) {
    const int dy = py - cy;
    const int hw = chord_half_span_int(r, dy);
    const int x0 = std::max(eff_x0, cx - hw);
    const int x1 = std::min(eff_x1, cx + hw);
    if (x0 > x1) continue;
    const uint32_t dy2 = static_cast<uint32_t>(dy * dy);
    uint16_t *const row = (fb != nullptr) ? (fb + static_cast<size_t>(py) * SCREEN_W) : nullptr;
    for (int px = x0; px <= x1; ++px) {
      const int dx = px - cx;
      const uint32_t d2 = static_cast<uint32_t>(dx * dx) + dy2;
      if (d2 >= r2) continue;
      const uint32_t idx = std::min<uint32_t>(63U, (d2 * inv_r2_q18) >> 18);
      const uint16_t fg_raw = raw_lut[idx];
      if (fg_raw == 0U) continue;
      if (row != nullptr) {
        row[px] = encode_hw_rgb565_raw(add_rgb565_raw(decode_hw_rgb565_raw(row[px]), fg_raw));
      } else {
        const uint8_t r5 = static_cast<uint8_t>((fg_raw >> 11) & 0x1FU);
        const uint8_t g6 = static_cast<uint8_t>((fg_raw >> 5) & 0x3FU);
        const uint8_t b5 = static_cast<uint8_t>(fg_raw & 0x1FU);
        fast_pixel(it, px, py, UiColor{static_cast<uint8_t>((r5 << 3) | (r5 >> 2)),
                                       static_cast<uint8_t>((g6 << 2) | (g6 >> 4)),
                                       static_cast<uint8_t>((b5 << 3) | (b5 >> 2))});
      }
    }
  }
}

inline void fast_filled_circle_add(Rgb565Surface &it, int cx, int cy, int r, UiColor c) noexcept {
  fast_glow_disc_add(it, cx, cy, r, c, c);
}

// Sibling TU renderers (components/latter_ui/overlay_va_{waves,volumetric,character}.cpp)
void render_va_filament(Rgb565Surface &it, const VaRenderCtx &vc);
void render_va_mirage(Rgb565Surface &it, const VaRenderCtx &vc);
void render_va_ridge(Rgb565Surface &it, const VaRenderCtx &vc);
void render_va_rim_aura(Rgb565Surface &it, const VaRenderCtx &vc);
void render_va_nebula(Rgb565Surface &it, const VaRenderCtx &vc);
void render_va_solaris(Rgb565Surface &it, const VaRenderCtx &vc);
void render_va_jazzy(Rgb565Surface &it, const VaRenderCtx &vc);
void render_va_character_pack(Rgb565Surface &it, const VaRenderCtx &vc,
                              const uint8_t *pack_bytes, size_t pack_len);
bool validate_and_decode_lpk2_pack(const uint8_t *pack_bytes, size_t pack_len,
                                   bool apply_all_layers = true) noexcept;
const uint8_t *va_jazzy_lpk2_data() noexcept;
size_t va_jazzy_lpk2_size() noexcept;
void drop_va_waves_buffers() noexcept;
void drop_va_volumetric_buffers() noexcept;
void drop_va_character_buffers() noexcept;

}  // namespace latter_ui::va_detail
