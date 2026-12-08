#include "overlay_va_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace latter_ui::va_detail {
using namespace latter_core;

namespace {

struct VaWaveBuffers {
  float *col_f = nullptr;     // SCREEN_W * 10 floats (shared column scratch for Filament/Mirage/Ridge)
  uint8_t *col_u8 = nullptr;  // SCREEN_W bytes (active mask)
  float *gauss_fil = nullptr; // 256-entry Filament Gaussian LUT
  float *mirage_lobe = nullptr; // 128-entry Mirage lobe LUT
};

VaWaveBuffers &va_wave_buffers() noexcept {
  static VaWaveBuffers bufs{};
  return bufs;
}

void va_waves_cache_drop() noexcept {
  auto &bufs = va_wave_buffers();
  if (bufs.col_f != nullptr) {
    ui_psram_free(bufs.col_f);
    bufs.col_f = nullptr;
  }
  if (bufs.col_u8 != nullptr) {
    ui_psram_free(bufs.col_u8);
    bufs.col_u8 = nullptr;
  }
  if (bufs.gauss_fil != nullptr) {
    ui_psram_free(bufs.gauss_fil);
    bufs.gauss_fil = nullptr;
  }
  if (bufs.mirage_lobe != nullptr) {
    ui_psram_free(bufs.mirage_lobe);
    bufs.mirage_lobe = nullptr;
  }
}

struct VaWavesPsramEvictorRegistrar {
  VaWavesPsramEvictorRegistrar() noexcept {
    register_psram_cache_evictor(&va_waves_cache_drop, true);
  }
};
const VaWavesPsramEvictorRegistrar kVaWavesPsramEvictorRegistrar{};

bool ensure_va_wave_buffers(VaWaveBuffers &bufs) noexcept {
  if (bufs.col_f == nullptr) {
    bufs.col_f = static_cast<float *>(ui_psram_calloc(static_cast<size_t>(SCREEN_W) * 10U, sizeof(float)));
    if (bufs.col_f == nullptr) return false;
  }
  if (bufs.col_u8 == nullptr) {
    bufs.col_u8 = static_cast<uint8_t *>(ui_psram_calloc(static_cast<size_t>(SCREEN_W), sizeof(uint8_t)));
    if (bufs.col_u8 == nullptr) return false;
  }
  if (bufs.gauss_fil == nullptr) {
    bufs.gauss_fil = static_cast<float *>(ui_psram_calloc(256U, sizeof(float)));
    if (bufs.gauss_fil == nullptr) return false;
    for (int i = 0; i < 256; ++i) {
      const float d = static_cast<float>(i) * (1.0f / 255.0f);
      bufs.gauss_fil[i] = std::exp(-d * d * 9.5f) * 0.72f + std::exp(-d * d * 2.6f) * 0.28f;
    }
  }
  if (bufs.mirage_lobe == nullptr) {
    bufs.mirage_lobe = static_cast<float *>(ui_psram_calloc(128U, sizeof(float)));
    if (bufs.mirage_lobe == nullptr) return false;
    for (int i = 0; i < 128; ++i) {
      const float u = static_cast<float>(i) * (1.0f / 127.0f);
      bufs.mirage_lobe[i] = std::exp(-u * u * 3.8f);
    }
  }
  return true;
}

inline void rgb_to_hsv(UiColor c, float &h, float &s, float &v) noexcept {
  const float r = static_cast<float>(c.r) * (1.0f / 255.0f);
  const float g = static_cast<float>(c.g) * (1.0f / 255.0f);
  const float b = static_cast<float>(c.b) * (1.0f / 255.0f);
  const float mx = std::fmax(r, std::fmax(g, b));
  const float mn = std::fmin(r, std::fmin(g, b));
  const float d = mx - mn;
  v = mx;
  s = (mx > 1e-4f) ? (d / mx) : 0.0f;
  if (d < 1e-4f) {
    h = 0.0f;
  } else if (mx == r) {
    h = std::fmod(((g - b) / d) + 6.0f, 6.0f) * (1.0f / 6.0f);
  } else if (mx == g) {
    h = (((b - r) / d) + 2.0f) * (1.0f / 6.0f);
  } else {
    h = (((r - g) / d) + 4.0f) * (1.0f / 6.0f);
  }
}

inline UiColor hsv_to_rgb(float h, float s, float v) noexcept {
  h = h - std::floor(h);
  s = std::clamp(s, 0.0f, 1.0f);
  v = std::clamp(v, 0.0f, 1.0f);
  const float hf = h * 6.0f;
  const int i = static_cast<int>(hf) % 6;
  const float f = hf - std::floor(hf);
  const float p = v * (1.0f - s);
  const float q = v * (1.0f - f * s);
  const float t = v * (1.0f - (1.0f - f) * s);
  float r = 0.0f, g = 0.0f, b = 0.0f;
  switch (i) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
  }
  return UiColor{
      static_cast<uint8_t>(std::clamp(r * 255.0f + 0.5f, 0.0f, 255.0f)),
      static_cast<uint8_t>(std::clamp(g * 255.0f + 0.5f, 0.0f, 255.0f)),
      static_cast<uint8_t>(std::clamp(b * 255.0f + 0.5f, 0.0f, 255.0f)),
  };
}

inline float cusp_peak(float phase) noexcept {
  const float f = phase - std::floor(phase);
  const float tri = 1.0f - std::fabs(f * 2.0f - 1.0f);
  return tri * tri;
}

struct WavePhases {
  float p_wave = 0.0f;
  float p_wave2 = 0.0f;
  float p_ridge = 0.0f;
  float p_ridge2 = 0.0f;
  float p_think_sweep = 0.0f;
  uint32_t last_ms = 0U;

  void step(const VaRenderCtx &vc) noexcept {
    if (vc.gap_reset) {
      p_wave = p_wave2 = p_ridge = p_ridge2 = p_think_sweep = 0.0f;
      last_ms = vc.now_ms;
      return;
    }
    if (vc.now_ms == last_ms) return;
    last_ms = vc.now_ms;
    const float w_vad = vc.smooth_vad;
    const float w_think = vc.smooth_think;
    const float w_speak = vc.smooth_speak;
    const float w_idle = std::clamp(1.0f - std::fmax(w_vad, std::fmax(w_think, w_speak)), 0.0f, 1.0f);
    const float v_wave = 1.15f * w_idle + 2.35f * w_vad + 3.20f * w_think + 2.10f * w_speak;
    const float v_wave2 = 0.75f * w_idle + 1.60f * w_vad + 2.60f * w_think + 2.90f * w_speak;
    const float v_ridge = 1.15f * w_idle + 2.35f * w_vad + 0.32f * w_think + 2.10f * w_speak;
    const float v_ridge2 = 0.75f * w_idle + 1.60f * w_vad + 0.24f * w_think + 2.90f * w_speak;
    p_wave = std::fmod(p_wave + vc.dt_sec * v_wave, 1000.0f);
    p_wave2 = std::fmod(p_wave2 + vc.dt_sec * v_wave2, 1000.0f);
    p_ridge = std::fmod(p_ridge + vc.dt_sec * v_ridge, 1000.0f);
    p_ridge2 = std::fmod(p_ridge2 + vc.dt_sec * v_ridge2, 1000.0f);
    p_think_sweep = std::fmod(p_think_sweep + vc.dt_sec * 2.25f, 2.0f * PI_F);
  }
};

WavePhases &wave_phases() noexcept {
  static WavePhases wp{};
  return wp;
}

}  // namespace

// ==============================================================================
// Profile 5: "Filament" (5 Pinned Optical Strings + Saturating Additive Caustics)
// ==============================================================================
void render_va_filament(Rgb565Surface &it, const VaRenderCtx &vc) {
  auto &bufs = va_wave_buffers();
  if (!ensure_va_wave_buffers(bufs)) return;
  auto &wp = wave_phases();
  wp.step(vc);

  const float w_vad = vc.smooth_vad;
  const float w_think = vc.smooth_think;
  const float w_speak = vc.smooth_speak;
  const float w_idle = std::clamp(1.0f - std::fmax(w_vad, std::fmax(w_think, w_speak)), 0.0f, 1.0f);
  const float syl = vc.syl_smooth;
  const float wf = static_cast<float>(SCREEN_W);
  const float hf = static_cast<float>(SCREEN_H);
  const float cyf = static_cast<float>(vc.cy);
  const bool is_round = (LATTER_ROUND_DISPLAY != 0);
  const int margin = std::max(3, static_cast<int>(static_cast<float>(SCREEN_MIN_DIM) * 0.025f + 0.5f));

  const int x_start = bezel_x_inset_for(vc.cy, SCREEN_W, SCREEN_H, LATTER_CORNER_R, is_round, margin);
  const int x_end = SCREEN_W - 1 - x_start;
  const float span_w = static_cast<float>(std::max(8, x_end - x_start));
  const float aspect = std::clamp(wf / std::fmax(1.0f, hf), 0.65f, 1.85f);

  static constexpr UiColor kIdleCols[5] = {{36, 84, 214}, {28, 162, 232}, {34, 206, 186}, {112, 208, 232}, {198, 236, 248}};
  static constexpr UiColor kVadCols[5]  = {{44, 118, 238}, {26, 198, 246}, {42, 232, 214}, {148, 236, 250}, {196, 252, 255}};
  static constexpr UiColor kThkCols[5]  = {{48, 92, 242}, {114, 108, 252}, {56, 212, 248}, {136, 168, 255}, {220, 244, 255}};
  static constexpr UiColor kSpkCols[5]  = {{92, 84, 238}, {28, 202, 212}, {242, 86, 112}, {248, 178, 68}, {255, 248, 236}};

  UiColor str_cols[5];
  for (int k = 0; k < 5; ++k) {
    const UiColor c_lv = lerp_color(kIdleCols[k], kVadCols[k], w_vad);
    const UiColor c_lvt = lerp_color(c_lv, kThkCols[k], w_think);
    str_cols[k] = map_panel_color(lerp_color(c_lvt, kSpkCols[k], w_speak));
  }

  float *const col_y = bufs.col_f;
  float *const col_z = bufs.col_f + static_cast<size_t>(SCREEN_W) * 5U;
  uint8_t *const col_act = bufs.col_u8;
  std::memset(col_act, 0, static_cast<size_t>(SCREEN_W));

  const float glow_r = std::fmax(5.5f, static_cast<float>(SCREEN_MIN_DIM) * 0.036f);
  const float inv_glow_r = 1.0f / glow_r;
  const float kx_helix = (2.0f * PI_F) * (1.5f + 1.35f * (aspect - 0.65f));
  static constexpr float kSpkModes[5] = {1.0f, 2.0f, 3.0f, 2.0f, 4.0f};
  static constexpr float kSpkPhases[5] = {0.0f, 1.1f, 2.3f, 3.7f, 0.6f};

  int global_min_y = SCREEN_H;
  int global_max_y = 0;

  for (int x = x_start; x <= x_end; ++x) {
    const float u = static_cast<float>(x - x_start) / span_w;
    const float env = fast_sin(PI_F * u);
    if (env <= 0.002f) continue;
    col_act[x] = 1U;
    const float env_pin = std::pow(env, 0.85f);

    for (int k = 0; k < 5; ++k) {
      const float fk = static_cast<float>(k - 2);
      const float y_idle = (fast_sin(u * PI_F * (2.0f * aspect) - wp.p_wave * 0.9f + static_cast<float>(k) * 0.36f) * 0.095f +
                            fast_sin(u * PI_F * 3.2f + wp.p_wave2 * 0.65f + fk * 0.5f) * 0.035f) * hf * env_pin;
      const float y_vad = (fast_sin(u * PI_F * (2.6f * aspect) - wp.p_wave * 1.35f + fk * 0.62f) * (0.16f + 0.045f * std::fabs(fk)) +
                           fk * 0.036f * fast_sin(u * PI_F + wp.p_wave2 * 1.2f)) * hf * env_pin;
      const float h_ph = u * kx_helix - wp.p_wave * 1.45f + static_cast<float>(k) * (2.0f * PI_F / 5.0f);
      float hs = 0.0f, hc = 1.0f;
      fast_sincos(h_ph, hs, hc);
      const float y_think = hs * (0.145f * hf) * env;
      const float z_think = 0.62f + 0.38f * hc;

      const float mode = std::fmax(1.0f, std::round(kSpkModes[k] * (0.75f + 0.35f * aspect)));
      const float amp_spk = (0.14f + 0.22f * syl) * (k == 4 ? 1.08f : (0.78f + 0.08f * static_cast<float>(k)));
      const float y_speak = fast_sin(u * PI_F * mode) *
                            fast_cos(vc.va_t * (3.1f + static_cast<float>(k) * 0.45f) + kSpkPhases[k]) *
                            amp_spk * hf * env_pin;

      const float py = cyf + (y_idle * w_idle + y_vad * w_vad + y_think * w_think + y_speak * w_speak);
      const float zb = (1.0f - w_think) + z_think * w_think;
      const size_t idx = static_cast<size_t>(x) * 5U + static_cast<size_t>(k);
      col_y[idx] = py;
      col_z[idx] = zb;
      const int lo = static_cast<int>(std::floor(py - glow_r));
      const int hi = static_cast<int>(std::ceil(py + glow_r));
      if (lo < global_min_y) global_min_y = lo;
      if (hi > global_max_y) global_max_y = hi;
    }
  }

  const int y0 = std::max(std::max(margin, clip_y0()), global_min_y);
  const int y1 = std::min(std::min(SCREEN_H - 1 - margin, clip_y1()), global_max_y);
  const float *const gauss = bufs.gauss_fil;
  uint16_t *const fb = active_frame_buf16();

  for (int py = y0; py <= y1; ++py) {
    const int xin = bezel_x_inset_for(py, SCREEN_W, SCREEN_H, LATTER_CORNER_R, is_round, margin);
    const int rx0 = std::max(x_start, xin);
    const int rx1 = std::min(x_end, SCREEN_W - 1 - xin);
    const float pyf = static_cast<float>(py);
    uint16_t *const row = (fb != nullptr) ? (fb + static_cast<size_t>(py) * SCREEN_W) : nullptr;
    const uint8_t *const b_row = kBayer4[py & 3];

    for (int x = rx0; x <= rx1; ++x) {
      if (col_act[x] == 0U) continue;
      const size_t base = static_cast<size_t>(x) * 5U;
      float r = 0.0f, g = 0.0f, b = 0.0f, energy = 0.0f;
      for (int k = 0; k < 5; ++k) {
        const float dist = std::fabs(pyf - col_y[base + static_cast<size_t>(k)]);
        if (dist >= glow_r) continue;
        const int lut_i = std::min(255, static_cast<int>(dist * inv_glow_r * 255.0f));
        const float wt = gauss[lut_i] * col_z[base + static_cast<size_t>(k)];
        const UiColor &c = str_cols[k];
        r += static_cast<float>(c.r) * wt;
        g += static_cast<float>(c.g) * wt;
        b += static_cast<float>(c.b) * wt;
        energy += wt;
      }
      if (r > 4.0f || g > 4.0f || b > 4.0f) {
        if (energy > 0.92f) {
          const float caustic = (energy - 0.92f) * 155.0f;
          r += caustic;
          g += caustic * 0.98f;
          b += caustic * 0.94f;
        }
        const uint32_t r88 = static_cast<uint32_t>(std::fmin(255.0f, r) * 256.0f);
        const uint32_t g88 = static_cast<uint32_t>(std::fmin(255.0f, g) * 256.0f);
        const uint32_t b88 = static_cast<uint32_t>(std::fmin(255.0f, b) * 256.0f);
        if (row != nullptr) {
          row[x] = encode_hw_rgb565_raw(dither_rgb565(r88, g88, b88, b_row[x & 3]));
        } else {
          fast_pixel(it, x, py, UiColor{static_cast<uint8_t>(r88 >> 8), static_cast<uint8_t>(g88 >> 8), static_cast<uint8_t>(b88 >> 8)});
        }
      }
    }
  }
}

// ==============================================================================
// Profile 6: "Mirage" (Sculpted Symmetric Liquid-Light Horizon Ribbon + Soliton)
// ==============================================================================
void render_va_mirage(Rgb565Surface &it, const VaRenderCtx &vc) {
  auto &bufs = va_wave_buffers();
  if (!ensure_va_wave_buffers(bufs)) return;
  auto &wp = wave_phases();
  wp.step(vc);

  const float w_vad = vc.smooth_vad;
  const float w_think = vc.smooth_think;
  const float w_speak = vc.smooth_speak;
  const float w_idle = std::clamp(1.0f - std::fmax(w_vad, std::fmax(w_think, w_speak)), 0.0f, 1.0f);
  const float syl = vc.syl_smooth;
  const float wf = static_cast<float>(SCREEN_W);
  const float hf = static_cast<float>(SCREEN_H);
  const float cyf = static_cast<float>(vc.cy);
  const bool is_round = (LATTER_ROUND_DISPLAY != 0);
  const int margin = std::max(3, static_cast<int>(static_cast<float>(SCREEN_MIN_DIM) * 0.025f + 0.5f));

  const int x_start = bezel_x_inset_for(vc.cy, SCREEN_W, SCREEN_H, LATTER_CORNER_R, is_round, margin);
  const int x_end = SCREEN_W - 1 - x_start;
  const float span_w = static_cast<float>(std::max(8, x_end - x_start));
  const float aspect = std::clamp(wf / std::fmax(1.0f, hf), 0.72f, 1.85f);

  const UiColor c_outer = map_panel_color(lerp_color(lerp_color(lerp_color(UiColor(14, 58, 168), UiColor(14, 128, 178), w_vad),
                                                                UiColor(42, 34, 148), w_think),
                                                     UiColor(216, 66, 86), w_speak));
  const UiColor c_mid = map_panel_color(lerp_color(lerp_color(lerp_color(UiColor(24, 148, 228), UiColor(16, 198, 206), w_vad),
                                                              UiColor(34, 132, 236), w_think),
                                                   UiColor(248, 152, 96), w_speak));
  const UiColor c_spine = map_panel_color(lerp_color(lerp_color(lerp_color(UiColor(205, 240, 255), UiColor(224, 250, 255), w_vad),
                                                                UiColor(215, 246, 255), w_think),
                                                     UiColor(255, 244, 232), w_speak));
  const UiColor c_mid3 = lerp_color(c_mid, c_spine, 0.45f);

  float *const h1_arr = bufs.col_f;
  float *const h2_arr = bufs.col_f + static_cast<size_t>(SCREEN_W);
  float *const h3_arr = bufs.col_f + static_cast<size_t>(SCREEN_W) * 2U;
  float *const sp_arr = bufs.col_f + static_cast<size_t>(SCREEN_W) * 3U;
  float *const sol_arr = bufs.col_f + static_cast<size_t>(SCREEN_W) * 4U;

  const float soliton_u = 0.5f + 0.39f * fast_sin(wp.p_think_sweep * 0.92f);
  const float inv_sol_w = std::sqrt(aspect) / 0.13f;
  const float ribbon_open = std::clamp(1.0f - w_think * 0.88f, 0.08f, 1.0f);

  float max_half = 4.0f;
  for (int x = x_start; x <= x_end; ++x) {
    const float u = static_cast<float>(x - x_start) / span_w;
    const float sin_u = std::fmax(0.0f, fast_sin(PI_F * u));
    const float env = std::pow(sin_u, 1.35f);

    const float amp = (0.11f * w_idle + 0.24f * w_vad + (0.19f + 0.16f * syl) * w_speak) * ribbon_open * hf * env;
    const float w1 = 0.65f + 0.35f * fast_sin(u * PI_F * (1.8f * aspect) - wp.p_wave * 0.85f);
    const float w2 = 0.58f + 0.42f * fast_cos(u * PI_F * (2.8f * aspect) + wp.p_wave2 * 1.15f + 1.1f);
    const float w3 = 0.52f + 0.48f * fast_sin(u * PI_F * (3.9f * aspect) - wp.p_wave * 1.35f + 2.4f);

    const float du = (u - soliton_u) * inv_sol_w;
    const float sol = std::exp(-du * du * 2.2f) * w_think * std::pow(sin_u, 0.4f);
    sol_arr[x] = sol;

    const float h1 = amp * (0.55f + 0.55f * w1) + sol * (0.16f * hf);
    const float h2 = amp * (0.45f + 0.55f * w2) * (0.72f + 0.35f * w_vad + 0.25f * w_speak) + sol * (0.11f * hf);
    const float h3 = amp * (0.35f + 0.65f * w3) * (0.55f + 0.45f * w_speak) + sol * (0.06f * hf);
    const float sp = std::fmax(1.2f, (1.8f + 1.2f * w_vad + 1.6f * w_speak * syl + 3.2f * sol) * (hf * (1.0f / 240.0f))) * std::sqrt(sin_u);

    h1_arr[x] = h1;
    h2_arr[x] = h2;
    h3_arr[x] = h3;
    sp_arr[x] = sp;
    const float lm = std::fmax(std::fmax(h1, h2), std::fmax(h3, sp + 2.0f));
    if (lm > max_half) max_half = lm;
  }

  const int y0 = std::max(std::max(margin, clip_y0()), static_cast<int>(std::floor(cyf - max_half - 2.0f)));
  const int y1 = std::min(std::min(SCREEN_H - 1 - margin, clip_y1()), static_cast<int>(std::ceil(cyf + max_half + 2.0f)));
  const float *const lobe = bufs.mirage_lobe;
  uint16_t *const fb = active_frame_buf16();

  for (int py = y0; py <= y1; ++py) {
    const int xin = bezel_x_inset_for(py, SCREEN_W, SCREEN_H, LATTER_CORNER_R, is_round, margin);
    const int rx0 = std::max(x_start, xin);
    const int rx1 = std::min(x_end, SCREEN_W - 1 - xin);
    const float dy = std::fabs(static_cast<float>(py) - cyf);
    uint16_t *const row = (fb != nullptr) ? (fb + static_cast<size_t>(py) * SCREEN_W) : nullptr;
    const uint8_t *const b_row = kBayer4[py & 3];

    for (int x = rx0; x <= rx1; ++x) {
      const float h1 = h1_arr[x], h2 = h2_arr[x], h3 = h3_arr[x], sp = sp_arr[x];
      if (dy > h1 && dy > h2 && dy > h3 && dy > sp + 1.5f) continue;

      float r = 0.0f, g = 0.0f, b = 0.0f, w_sum = 0.0f, w_max = 0.0f;
      if (h1 > 0.5f && dy <= h1) {
        const float wt = lobe[std::min(127, static_cast<int>((dy / h1) * 127.0f))] * 0.85f;
        r += static_cast<float>(c_outer.r) * wt;
        g += static_cast<float>(c_outer.g) * wt;
        b += static_cast<float>(c_outer.b) * wt;
        w_sum += wt;
        if (wt > w_max) w_max = wt;
      }
      if (h2 > 0.5f && dy <= h2) {
        const float wt = lobe[std::min(127, static_cast<int>((dy / h2) * 127.0f))] * 0.92f;
        r += static_cast<float>(c_mid.r) * wt;
        g += static_cast<float>(c_mid.g) * wt;
        b += static_cast<float>(c_mid.b) * wt;
        w_sum += wt;
        if (wt > w_max) w_max = wt;
      }
      if (h3 > 0.5f && dy <= h3) {
        const float wt = lobe[std::min(127, static_cast<int>((dy / h3) * 127.0f))] * 0.78f;
        r += static_cast<float>(c_mid3.r) * wt;
        g += static_cast<float>(c_mid3.g) * wt;
        b += static_cast<float>(c_mid3.b) * wt;
        w_sum += wt;
        if (wt > w_max) w_max = wt;
      }

      if (w_sum > w_max && w_sum > 0.01f) {
        const float sc = (w_max + (w_sum - w_max) * 0.28f) / w_sum;
        r *= sc;
        g *= sc;
        b *= sc;
      }

      if (dy <= sp + 1.5f) {
        const float sw = std::clamp(1.0f - dy / std::fmax(0.8f, sp + 1.2f), 0.0f, 1.0f);
        const float boost = std::clamp(sw * sw * (0.78f + 0.32f * sol_arr[x] + 0.22f * w_vad), 0.0f, 1.0f);
        r = va_lerp(r, static_cast<float>(c_spine.r), boost);
        g = va_lerp(g, static_cast<float>(c_spine.g), boost);
        b = va_lerp(b, static_cast<float>(c_spine.b), boost);
      }

      if (r > 3.0f || g > 3.0f || b > 3.0f) {
        const uint32_t r88 = static_cast<uint32_t>(std::clamp(r, 0.0f, 255.0f) * 256.0f);
        const uint32_t g88 = static_cast<uint32_t>(std::clamp(g, 0.0f, 255.0f) * 256.0f);
        const uint32_t b88 = static_cast<uint32_t>(std::clamp(b, 0.0f, 255.0f) * 256.0f);
        if (row != nullptr) {
          row[x] = encode_hw_rgb565_raw(dither_rgb565(r88, g88, b88, b_row[x & 3]));
        } else {
          fast_pixel(it, x, py, UiColor{static_cast<uint8_t>(r88 >> 8), static_cast<uint8_t>(g88 >> 8), static_cast<uint8_t>(b88 >> 8)});
        }
      }
    }
  }
}

// ==============================================================================
// Profile 7: "Ridge" (3-Layer Architectural Facets · Trace Scan Thinking · Theme)
// ==============================================================================
void render_va_ridge(Rgb565Surface &it, const VaRenderCtx &vc) {
  auto &bufs = va_wave_buffers();
  if (!ensure_va_wave_buffers(bufs)) return;
  auto &wp = wave_phases();
  wp.step(vc);

  const float w_vad = vc.smooth_vad;
  const float w_think = vc.smooth_think;
  const float w_speak = vc.smooth_speak;
  const float w_idle = std::clamp(1.0f - std::fmax(w_vad, std::fmax(w_think, w_speak)), 0.0f, 1.0f);
  const float syl = vc.syl_smooth;
  const float wf = static_cast<float>(SCREEN_W);
  const float hf = static_cast<float>(SCREEN_H);
  const bool is_round = (LATTER_ROUND_DISPLAY != 0);
  const int margin = std::max(3, static_cast<int>(static_cast<float>(SCREEN_MIN_DIM) * 0.025f + 0.5f));

  float hue = 0.0f, raw_sat = 0.0f, raw_val = 0.0f;
  rgb_to_hsv(vc.theme_primary, hue, raw_sat, raw_val);
  (void)raw_val;
  const float sat = std::fmax(raw_sat, 0.36f);

  const UiColor c_back_base = map_panel_color(hsv_to_rgb(hue, sat * 0.95f, 0.24f + 0.14f * w_vad + 0.14f * w_speak + 0.12f * w_think));
  const UiColor c_mid_base = map_panel_color(hsv_to_rgb(hue, std::fmin(1.0f, sat * 1.15f), 0.38f + 0.22f * w_vad + 0.22f * w_speak + 0.18f * w_think));
  const UiColor c_front_base = map_panel_color(hsv_to_rgb(hue, std::fmin(1.0f, sat * 1.38f), 0.52f + 0.28f * w_vad + 0.26f * w_speak + 0.22f * w_think));
  const UiColor c_crest_idle = hsv_to_rgb(hue, sat * 0.28f, 0.84f);
  const UiColor c_crest_hot = lerp_color(UiColor(248, 252, 255), UiColor(255, 250, 238), w_speak);
  const UiColor c_crest = map_panel_color(lerp_color(c_crest_idle, c_crest_hot, std::clamp(w_vad + w_speak * (0.65f + 0.35f * syl), 0.0f, 1.0f)));
  const UiColor c_white_m = map_panel_color(UiColor(255, 255, 255));
  const UiColor c_datum = map_panel_color(hsv_to_rgb(hue, sat * 0.35f, 0.38f + 0.20f * w_think));
  const UiColor c_refl_fill = map_panel_color(hsv_to_rgb(hue, sat * 0.62f, 0.44f));
  const UiColor c_refl_crest = map_panel_color(hsv_to_rgb(hue, sat * 0.22f, 0.74f));

  const float datum_y = hf * (0.5f + 0.12f * (1.0f - w_speak));
  const int x_start = bezel_x_inset_for(static_cast<int>(datum_y), SCREEN_W, SCREEN_H, LATTER_CORNER_R, is_round, margin);
  const int x_end = SCREEN_W - 1 - x_start;
  const float span_w = static_cast<float>(std::max(8, x_end - x_start));
  const float aspect = std::clamp(wf / std::fmax(1.0f, hf), 0.65f, 1.85f);
  const float peak_sc = 0.65f + 0.65f * aspect;

  float *const up0 = bufs.col_f;
  float *const up1 = bufs.col_f + static_cast<size_t>(SCREEN_W);
  float *const up2 = bufs.col_f + static_cast<size_t>(SCREEN_W) * 2U;
  float *const dn0 = bufs.col_f + static_cast<size_t>(SCREEN_W) * 3U;
  float *const dn1 = bufs.col_f + static_cast<size_t>(SCREEN_W) * 4U;
  float *const lit_arr = bufs.col_f + static_cast<size_t>(SCREEN_W) * 5U;
  float *const crest_mix = bufs.col_f + static_cast<size_t>(SCREEN_W) * 6U;

  // Approved Variant A (Trace Scan) Gaussian analysis window
  const float scan_u = 0.5f + 0.38f * fast_sin(wp.p_think_sweep * 0.85f);
  const float inv_scan_sig = std::sqrt(aspect) / 0.17f;

  int min_y = static_cast<int>(std::floor(datum_y - 4.0f));
  int max_y = static_cast<int>(std::ceil(datum_y + 4.0f));
  const float live_w = std::fmax(0.0001f, 1.0f - w_think);

  for (int x = x_start; x <= x_end; ++x) {
    const float u = static_cast<float>(x - x_start) / span_w;
    const float env = std::pow(std::fmax(0.0f, fast_sin(PI_F * u)), 0.75f);

    const float live_amp = ((0.12f * w_idle + 0.30f * w_vad + (0.18f + 0.19f * syl) * w_speak) / live_w) * hf * env;
    const float s0 = 0.58f * cusp_peak(u * 2.4f * peak_sc + wp.p_ridge * 0.09f) +
                     0.42f * cusp_peak(u * 4.1f * peak_sc - wp.p_ridge2 * 0.06f);
    const float s1 = 0.62f * cusp_peak(u * 3.1f * peak_sc - wp.p_ridge * 0.13f + 0.35f) +
                     0.38f * cusp_peak(u * 5.2f * peak_sc + wp.p_ridge2 * 0.08f);
    const float s2 = 0.65f * cusp_peak(u * 3.8f * peak_sc + wp.p_ridge * 0.17f + 0.68f) +
                     0.35f * cusp_peak(u * 6.0f * peak_sc - wp.p_ridge2 * 0.11f);

    const float h0_l = live_amp * s0;
    const float h1_l = live_amp * 0.84f * s1;
    const float h2_l = live_amp * 0.68f * s2;

    float h0_t = 0.0f, h1_t = 0.0f, h2_t = 0.0f, t_lit = 1.0f, t_crest = 0.0f;
    if (w_think > 0.005f) {
      const float du = (u - scan_u) * inv_scan_sig;
      const float scan_w = std::exp(-du * du);
      const float trace_amp = 0.185f * hf * env * (1.0f + 0.45f * scan_w);
      h0_t = trace_amp * s0;
      h1_t = trace_amp * 0.86f * s1;
      h2_t = trace_amp * 0.72f * s2;
      t_lit = 0.36f + 0.82f * scan_w;
      t_crest = scan_w;
    }

    up0[x] = datum_y - (h0_l * (1.0f - w_think) + h0_t * w_think);
    up1[x] = datum_y - (h1_l * (1.0f - w_think) + h1_t * w_think);
    up2[x] = datum_y - (h2_l * (1.0f - w_think) + h2_t * w_think);
    lit_arr[x] = (1.0f - w_think) + t_lit * w_think;
    crest_mix[x] = w_think * t_crest;

    const float spk_refl = w_speak * env * (0.14f + 0.19f * syl) * hf;
    dn0[x] = datum_y + spk_refl * s1;
    dn1[x] = datum_y + spk_refl * 0.72f * s2;

    const int lo = static_cast<int>(std::floor(std::fmin(up0[x], std::fmin(up1[x], up2[x])) - 2.0f));
    const int hi = static_cast<int>(std::ceil(std::fmax(dn0[x], dn1[x]) + 2.0f));
    if (lo < min_y) min_y = lo;
    if (hi > max_y) max_y = hi;
  }

  const int y0 = std::max(std::max(margin, clip_y0()), min_y);
  const int y1 = std::min(std::min(SCREEN_H - 1 - margin, clip_y1()), max_y);
  const float crest_px = std::fmax(1.6f, hf * 0.0065f);
  uint16_t *const fb = active_frame_buf16();

  for (int py = y0; py <= y1; ++py) {
    const int xin = bezel_x_inset_for(py, SCREEN_W, SCREEN_H, LATTER_CORNER_R, is_round, margin);
    const int rx0 = std::max(x_start, xin);
    const int rx1 = std::min(x_end, SCREEN_W - 1 - xin);
    const float pyf = static_cast<float>(py);
    const bool on_datum = std::fabs(pyf - datum_y) <= 1.05f;
    uint16_t *const row = (fb != nullptr) ? (fb + static_cast<size_t>(py) * SCREEN_W) : nullptr;
    const uint8_t *const b_row = kBayer4[py & 3];

    for (int x = rx0; x <= rx1; ++x) {
      bool has_col = false;
      UiColor col{};
      if (on_datum) {
        has_col = true;
        col = c_datum;
      }
      if (pyf <= datum_y) {
        const float lit = lit_arr[x];
        const UiColor c_crx = (crest_mix[x] > 0.01f) ? lerp_color(c_crest, c_white_m, crest_mix[x]) : c_crest;
        if (pyf >= up2[x] && up2[x] < datum_y - 1.5f) {
          const float span = std::fmax(1.0f, datum_y - up2[x]);
          const float d_top = pyf - up2[x];
          col = (d_top <= crest_px)
                    ? scale_color(c_crx, std::fmin(1.1f, 0.50f + 0.55f * lit))
                    : scale_color(c_front_base, (1.0f - (d_top / span) * 0.85f) * lit);
          has_col = true;
        } else if (pyf >= up1[x] && up1[x] < datum_y - 1.5f) {
          const float span = std::fmax(1.0f, datum_y - up1[x]);
          const float d_top = pyf - up1[x];
          col = (d_top <= crest_px)
                    ? scale_color(c_crx, std::fmin(1.0f, 0.40f + 0.42f * lit))
                    : scale_color(c_mid_base, (1.0f - (d_top / span) * 0.88f) * lit);
          has_col = true;
        } else if (pyf >= up0[x] && up0[x] < datum_y - 1.5f) {
          const float span = std::fmax(1.0f, datum_y - up0[x]);
          const float d_top = pyf - up0[x];
          col = (d_top <= crest_px)
                    ? scale_color(c_crx, std::fmin(0.85f, 0.28f + 0.30f * lit))
                    : scale_color(c_back_base, (1.0f - (d_top / span) * 0.92f) * lit);
          has_col = true;
        }
      } else if (w_speak > 0.02f) {
        if (pyf <= dn1[x] && dn1[x] > datum_y + 1.5f) {
          const float span = std::fmax(1.0f, dn1[x] - datum_y);
          const float d_bot = dn1[x] - pyf;
          col = (d_bot <= crest_px)
                    ? scale_color(c_refl_crest, w_speak)
                    : scale_color(c_refl_fill, (1.0f - (d_bot / span) * 0.84f) * w_speak);
          has_col = true;
        } else if (pyf <= dn0[x] && dn0[x] > datum_y + 1.5f) {
          const float span = std::fmax(1.0f, dn0[x] - datum_y);
          const float d_bot = dn0[x] - pyf;
          col = (d_bot <= crest_px)
                    ? scale_color(c_refl_crest, 0.55f * w_speak)
                    : scale_color(c_refl_fill, (1.0f - (d_bot / span) * 0.90f) * 0.65f * w_speak);
          has_col = true;
        }
      }

      if (has_col) {
        if (row != nullptr) {
          row[x] = encode_hw_rgb565_raw(dither_rgb565(
              static_cast<uint32_t>(col.r) << 8,
              static_cast<uint32_t>(col.g) << 8,
              static_cast<uint32_t>(col.b) << 8,
              b_row[x & 3]));
        } else {
          fast_pixel(it, x, py, col);
        }
      }
    }
  }
}

// ==============================================================================
// Profile 9: "Rim Aura" (Team 4 Universal HAL Perimeter SDF Engine · Trait-Only)
// ==============================================================================
void render_va_rim_aura(Rgb565Surface &it, const VaRenderCtx &vc) {
  constexpr float kWf = static_cast<float>(SCREEN_W);
  constexpr float kHf = static_cast<float>(SCREEN_H);
  constexpr float kHx = kWf * 0.5f;
  constexpr float kHy = kHf * 0.5f;
  constexpr float kMinDim = static_cast<float>(SCREEN_MIN_DIM);
  constexpr float kRMax = kMinDim * 0.5f;
  constexpr bool kIsRound = (LATTER_ROUND_DISPLAY != 0);
  constexpr float kR = kIsRound ? kRMax : ((static_cast<float>(LATTER_CORNER_R) < kRMax) ? static_cast<float>(LATTER_CORNER_R) : kRMax);
  constexpr float kBandNom = (kMinDim * 0.24f > 12.0f) ? (kMinDim * 0.24f) : 12.0f;
  constexpr float kBx = (kHx - kR > 0.0f) ? (kHx - kR) : 0.0f;
  constexpr float kBy = (kHy - kR > 0.0f) ? (kHy - kR) : 0.0f;

  // Smooth-corner arc-length radius R_s = min(min_dim*0.5, max(R, B)) eliminates 45° miter jump on R=0 sharp rects.
  constexpr float kRs = ((kR > kBandNom ? kR : kBandNom) < kRMax) ? (kR > kBandNom ? kR : kBandNom) : kRMax;
  constexpr float kBxs = (kHx - kRs > 0.0f) ? (kHx - kRs) : 0.0f;
  constexpr float kBys = (kHy - kRs > 0.0f) ? (kHy - kRs) : 0.0f;
  constexpr float kRightRunS = (kHf - 2.0f * kRs > 0.0f) ? (kHf - 2.0f * kRs) : 0.0f;
  constexpr float kBotRunS = (kWf - 2.0f * kRs > 0.0f) ? (kWf - 2.0f * kRs) : 0.0f;
  constexpr float kArcLenS = (PI_F * 0.5f) * kRs;
  constexpr float kPs = (2.0f * (kWf + kHf) - (8.0f - 2.0f * PI_F) * kRs > 1.0f)
                            ? (2.0f * (kWf + kHf) - (8.0f - 2.0f * PI_F) * kRs)
                            : 1.0f;
  constexpr float kInvPs = 1.0f / kPs;

  constexpr float kSeg1 = kBxs;
  constexpr float kSeg2 = kSeg1 + kArcLenS;
  constexpr float kSeg3 = kSeg2 + kRightRunS;
  constexpr float kSeg4 = kSeg3 + kArcLenS;
  constexpr float kSeg5 = kSeg4 + kBotRunS;
  constexpr float kSeg6 = kSeg5 + kArcLenS;
  constexpr float kSeg7 = kSeg6 + kRightRunS;

  const float t = vc.va_t;
  const float v_core = vc.syl_smooth;
  const float w_listen = vc.w_listen;
  const float w_vad = vc.smooth_vad;
  const float w_think = vc.smooth_think;
  const float w_speak = vc.smooth_speak;

  const UiColor theme_rgb = lift_theme_color(vc.theme_primary, 1.38f);
  const UiColor c_sapphire = lerp_color(UiColor(42, 107, 255), theme_rgb, 0.58f);
  const UiColor c_cyan(48, 232, 255);
  const UiColor c_cobalt(78, 107, 255), c_violet(168, 85, 247), c_elec(34, 211, 238);
  const UiColor c_gold(255, 190, 59), c_coral(255, 122, 89);

  // Precompute 256-entry 1D perimeter LUT once per frame (single-mapped for IPS panels)
  uint8_t lut_r[256], lut_g[256], lut_b[256];
  float lut_d[256];
  const float base_depth = kMinDim * (
      0.135f * w_listen * (1.0f + 0.14f * fast_sin(t * 1.14f)) +
      0.215f * w_vad +
      0.155f * w_think +
      (0.145f + 0.082f * v_core) * w_speak);

  float max_band = 10.0f;
  for (int i = 0; i < 256; ++i) {
    const float s = static_cast<float>(i) * (1.0f / 256.0f);
    const float w_idle_h = 0.20f * fast_sin(2.0f * PI_F * (2.0f * s - t * 0.08f)) +
                           0.12f * fast_sin(2.0f * PI_F * (3.0f * s + t * 0.06f));
    const float w_vad_h = 0.26f * fast_sin(2.0f * PI_F * (5.0f * s - t * 0.35f)) +
                          0.14f * fast_cos(2.0f * PI_F * (3.0f * s + t * 0.28f));
    const float w_spk_h = 0.22f * fast_cos(2.0f * PI_F * (4.0f * s)) * (0.5f + 0.5f * fast_sin(t * 5.6f)) +
                          0.12f * fast_sin(2.0f * PI_F * (2.0f * s - t * 0.22f));
    const float pl_raw = 0.5f + 0.5f * fast_cos(2.0f * PI_F * (2.0f * s - t * 0.42f));
    const float plume_orb = pl_raw * pl_raw * std::sqrt(std::fmax(0.0f, pl_raw));

    const float undul = 1.0f + w_idle_h * w_listen + w_vad_h * w_vad +
                        (plume_orb * 0.65f - 0.18f) * w_think + w_spk_h * w_speak;
    const float depth = std::clamp(base_depth * undul, kMinDim * 0.06f, kMinDim * 0.265f);
    lut_d[i] = depth;
    if (depth > max_band) max_band = depth;

    const UiColor col_idle = lerp_color(c_sapphire, UiColor(56, 198, 255), 0.5f + 0.5f * fast_sin(2.0f * PI_F * (2.0f * s - t * 0.08f)));
    const UiColor col_vad = lerp_color(theme_rgb, c_cyan, std::clamp(0.62f + 0.32f * fast_sin(2.0f * PI_F * (5.0f * s - t * 0.35f)), 0.0f, 1.0f));
    const UiColor col_thk = lerp_color(lerp_color(c_cobalt, c_violet, 0.5f + 0.5f * fast_sin(2.0f * PI_F * (s - t * 0.42f))), c_elec, plume_orb * 0.72f);
    const UiColor col_spk = lerp_color(lerp_color(c_gold, c_coral, 0.5f + 0.5f * fast_sin(2.0f * PI_F * (2.0f * s + t * 0.18f))), theme_rgb, 0.14f);

    const float g_idle = 0.62f * w_listen;
    const float g_vad = 1.00f * w_vad;
    const float g_thk = (0.42f + 0.68f * plume_orb) * w_think;
    const float g_spk = (0.78f + 0.28f * v_core) * w_speak;

    const UiColor raw_c{
        static_cast<uint8_t>(std::clamp(col_idle.r * g_idle + col_vad.r * g_vad + col_thk.r * g_thk + col_spk.r * g_spk, 0.0f, 255.0f)),
        static_cast<uint8_t>(std::clamp(col_idle.g * g_idle + col_vad.g * g_vad + col_thk.g * g_thk + col_spk.g * g_spk, 0.0f, 255.0f)),
        static_cast<uint8_t>(std::clamp(col_idle.b * g_idle + col_vad.b * g_vad + col_thk.b * g_thk + col_spk.b * g_spk, 0.0f, 255.0f)),
    };
    const UiColor mapped = map_panel_color(raw_c);
    lut_r[i] = mapped.r;
    lut_g[i] = mapped.g;
    lut_b[i] = mapped.b;
  }

  const float max_band_eff = std::fmin(kMinDim * 0.30f, max_band * 1.15f);
  const UiColor spec_rim = map_panel_color(lerp_color(lerp_color(UiColor(184, 220, 255), UiColor(232, 251, 255), w_vad),
                                                      UiColor(255, 232, 176), w_speak));
  const float kiss_gain = 0.42f + 0.42f * w_vad + 0.32f * w_speak;

  // Inner skip contour geometry (guarantees pure #000000 center void skipped completely!)
  const float in_hy = kHy - max_band_eff;
  const float in_r = std::fmax(0.0f, kR - max_band_eff);
  const float in_by = std::fmax(0.0f, in_hy - in_r);
  const float in_bx = std::fmax(0.0f, (kHx - max_band_eff) - in_r);
  const int flat_skip_half = std::max(0, static_cast<int>(std::floor(kHx - max_band_eff)) - 1);

  const int cy0 = clip_y0(), cy1 = clip_y1();
  uint16_t *const fb = active_frame_buf16();

  for (int y = cy0; y <= cy1; ++y) {
    const float yc = static_cast<float>(y) + 0.5f;
    const float dy_c = yc - kHy;
    const float ay = std::fabs(dy_c);

    bool has_skip = false;
    int skip_lo = 0, skip_hi = -1;
    if (ay < in_hy) {
      if (ay <= in_by || in_r <= 0.5f) {
        if (flat_skip_half > 0) {
          skip_lo = static_cast<int>(std::ceil(kHx - static_cast<float>(flat_skip_half)));
          skip_hi = static_cast<int>(std::floor(kHx + static_cast<float>(flat_skip_half)));
          has_skip = (skip_hi >= skip_lo);
        }
      } else {
        const float dy_in = ay - in_by;
        if (dy_in < in_r) {
          const float xo = std::sqrt(std::fmax(0.0f, in_r * in_r - dy_in * dy_in));
          const int half = std::max(0, static_cast<int>(std::floor(in_bx + xo)) - 1);
          if (half > 0) {
            skip_lo = static_cast<int>(std::ceil(kHx - static_cast<float>(half)));
            skip_hi = static_cast<int>(std::floor(kHx + static_cast<float>(half)));
            has_skip = (skip_hi >= skip_lo);
          }
        }
      }
    }

    const int n_spans = has_skip ? 2 : 1;
    const int sp_x0[2] = {0, has_skip ? std::max(0, skip_hi) : 0};
    const int sp_x1[2] = {has_skip ? std::min(SCREEN_W - 1, skip_lo) : (SCREEN_W - 1), SCREEN_W - 1};
    const float qy = ay - kBy;
    const float qys = ay - kBys;
    uint16_t *const row = (fb != nullptr) ? (fb + static_cast<size_t>(y) * SCREEN_W) : nullptr;
    const uint8_t *const b_row = kBayer4[y & 3];

    for (int sp = 0; sp < n_spans; ++sp) {
      const int x0 = sp_x0[sp];
      const int x1 = sp_x1[sp];
      for (int x = x0; x <= x1; ++x) {
        const float xc = static_cast<float>(x) + 0.5f;
        const float dx_c = xc - kHx;
        const float ax = std::fabs(dx_c);
        const float qx = ax - kBx;
        const float d = (qx > 0.0f && qy > 0.0f) ? (kR - std::sqrt(qx * qx + qy * qy)) : (kR - std::fmax(qx, qy));
        if (d < 0.0f || d > max_band_eff) continue;

        // Smooth-corner arc-length projector (C0-continuous on R=0 sharp rects and round panels)
        const float qxs = ax - kBxs;
        float u_perim = 0.0f;
        float kappa = 0.0f;
        if (qxs > 0.0f && qys > 0.0f) {
          const float ang = std::atan2(qys, qxs);
          const float t_ts = (PI_F * 0.5f - ang) * (2.0f / PI_F);
          if constexpr (kIsRound) {
            const float s2a = fast_sin(2.0f * ang);
            kappa = 0.30f * s2a * s2a;
          } else {
            kappa = fast_sin(t_ts * PI_F);
          }
          if (dx_c >= 0.0f && dy_c < 0.0f) u_perim = kSeg1 + t_ts * kArcLenS;
          else if (dx_c >= 0.0f && dy_c >= 0.0f) u_perim = kSeg3 + (1.0f - t_ts) * kArcLenS;
          else if (dx_c < 0.0f && dy_c >= 0.0f) u_perim = kSeg5 + t_ts * kArcLenS;
          else u_perim = kSeg7 + (1.0f - t_ts) * kArcLenS;
        } else if (qxs <= 0.0f && qys >= qxs) {
          u_perim = (dy_c < 0.0f) ? ((dx_c >= 0.0f) ? dx_c : (kPs + dx_c)) : (kSeg4 + (kBxs - dx_c));
        } else {
          u_perim = (dx_c >= 0.0f) ? (kSeg2 + (dy_c + kBys)) : (kSeg6 + (kBys - dy_c));
        }
        float s_norm = u_perim * kInvPs;
        s_norm -= std::floor(s_norm);
        const int idx = static_cast<int>(s_norm * 256.0f) & 255;

        const float local_b = lut_d[idx] * (1.0f + 0.14f * kappa);  // +14% corner pooling
        if (d > local_b) continue;

        const float u_d = 1.0f - (d / local_b);
        const float fall = u_d * u_d * std::sqrt(std::fmax(0.0f, u_d));
        const float kiss = (d < 3.2f) ? ((1.0f - d * (1.0f / 3.2f)) * kiss_gain) : 0.0f;

        const float rf = std::fmin(255.0f, static_cast<float>(lut_r[idx]) * fall + static_cast<float>(spec_rim.r) * kiss);
        const float gf = std::fmin(255.0f, static_cast<float>(lut_g[idx]) * fall + static_cast<float>(spec_rim.g) * kiss);
        const float bf = std::fmin(255.0f, static_cast<float>(lut_b[idx]) * fall + static_cast<float>(spec_rim.b) * kiss);
        const uint32_t r88 = static_cast<uint32_t>(rf * 256.0f);
        const uint32_t g88 = static_cast<uint32_t>(gf * 256.0f);
        const uint32_t b88 = static_cast<uint32_t>(bf * 256.0f);

        if (row != nullptr) {
          row[x] = encode_hw_rgb565_raw(dither_rgb565(r88, g88, b88, b_row[x & 3]));
        } else {
          fast_pixel(it, x, y, UiColor{static_cast<uint8_t>(r88 >> 8), static_cast<uint8_t>(g88 >> 8), static_cast<uint8_t>(b88 >> 8)});
        }
      }
    }
  }
}

}  // namespace latter_ui::va_detail
