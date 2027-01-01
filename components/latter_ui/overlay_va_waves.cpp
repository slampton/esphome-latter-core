#include "overlay_va_internal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace latter_ui::va_detail {
using namespace latter_core;

namespace {

// Flash .rodata reciprocal LUT for Mirage overlapping-lobe compression (w_sum in [1..768]).
static constexpr std::array<uint16_t, 769> kMirageRecipQ16 = []() constexpr {
  std::array<uint16_t, 769> lut{};
  lut[0] = 0U;
  lut[1] = 65535U;
  for (uint32_t s = 2U; s <= 768U; ++s) {
    lut[s] = static_cast<uint16_t>(((1U << 16) + (s >> 1)) / s);
  }
  return lut;
}();

constexpr int kRimDiv =
    (SCREEN_MIN_DIM >= 600 && (SCREEN_W % 4 == 0) && (SCREEN_H % 4 == 0))
        ? 4
        : (((SCREEN_W % 2 == 0) && (SCREEN_H % 2 == 0)) ? 2 : 1);
constexpr int kRimW = SCREEN_W / kRimDiv;
constexpr int kRimH = SCREEN_H / kRimDiv;

struct RimCell {
  uint16_t d_q4;    // 0xFFFFU = outside bezel or center void
  uint8_t s_idx;    // 0..255 smooth-corner perimeter arc-length index
  uint8_t inv_k_q8; // round(256 / (1 + 0.16 * kappa)) for division-free corner pooling
};

struct VaWaveBuffers {
  int16_t *col_i16 = nullptr;        // SCREEN_W * 8 int16_t shared column scratch (Filament/Mirage/Ridge)
  uint32_t *col_u32 = nullptr;       // SCREEN_W * 6 uint32_t Q16 reciprocals & packed crest colors
  uint8_t *col_u8 = nullptr;         // SCREEN_W * 5 bytes (Filament z_q8)
  uint8_t *gauss_fil_u8 = nullptr;   // 256-entry integer Filament Gaussian LUT (0..255)
  uint8_t *mirage_lobe_u8 = nullptr; // 128-entry integer Mirage lobe LUT (0..255)
  RimCell *rim_cells = nullptr;      // kRimW * kRimH cached HAL perimeter SDF geometry
  int16_t *rim_skip_lo = nullptr;    // kRimH interior void span start (-1 if none)
  int16_t *rim_skip_hi = nullptr;    // kRimH interior void span end (-1 if none)
  uint16_t *rim_sprite_hw = nullptr; // 64-byte-aligned kRimW * kRimH hardware RGB565
  uint8_t *rim_fall_lut = nullptr;   // 256-entry velvety (1 - u)^1.85 falloff LUT
  UiColor *rim_lut_edge = nullptr;   // 256-entry per-frame Rim Aura outer edge LUT (PSRAM)
  UiColor *rim_lut_veil = nullptr;   // 256-entry per-frame Rim Aura inner veil LUT (PSRAM)
  uint16_t *rim_lut_d_q4 = nullptr;  // 256-entry per-frame Rim Aura depth LUT (PSRAM)
  uint32_t *rim_lut_inv_d_q16 = nullptr; // 256-entry per-frame Rim Aura reciprocal LUT (PSRAM)
};

VaWaveBuffers &va_wave_buffers() noexcept {
  static VaWaveBuffers bufs{};
  return bufs;
}

void va_waves_cache_drop() noexcept {
  auto &bufs = va_wave_buffers();
  auto release = [](auto *&ptr) noexcept {
    if (ptr != nullptr) {
      ui_psram_free(ptr);
      ptr = nullptr;
    }
  };
  release(bufs.col_i16);
  release(bufs.col_u32);
  release(bufs.col_u8);
  release(bufs.gauss_fil_u8);
  release(bufs.mirage_lobe_u8);
  release(bufs.rim_cells);
  release(bufs.rim_skip_lo);
  release(bufs.rim_skip_hi);
  release(bufs.rim_sprite_hw);
  release(bufs.rim_fall_lut);
  release(bufs.rim_lut_edge);
  release(bufs.rim_lut_veil);
  release(bufs.rim_lut_d_q4);
  release(bufs.rim_lut_inv_d_q16);
}

struct VaWavesPsramEvictorRegistrar {
  VaWavesPsramEvictorRegistrar() noexcept {
    register_psram_cache_evictor(&va_waves_cache_drop, true);
  }
};
const VaWavesPsramEvictorRegistrar kVaWavesPsramEvictorRegistrar{};

}  // namespace

void drop_va_waves_buffers() noexcept {
  va_waves_cache_drop();
}

namespace {

bool ensure_va_wave_buffers(VaWaveBuffers &bufs) noexcept {
  if (bufs.col_i16 == nullptr) {
    bufs.col_i16 = static_cast<int16_t *>(ui_psram_calloc(static_cast<size_t>(SCREEN_W) * 8U, sizeof(int16_t)));
    if (bufs.col_i16 == nullptr) return false;
  }
  if (bufs.col_u32 == nullptr) {
    bufs.col_u32 = static_cast<uint32_t *>(ui_psram_calloc(static_cast<size_t>(SCREEN_W) * 6U, sizeof(uint32_t)));
    if (bufs.col_u32 == nullptr) return false;
  }
  if (bufs.col_u8 == nullptr) {
    bufs.col_u8 = static_cast<uint8_t *>(ui_psram_calloc(static_cast<size_t>(SCREEN_W) * 5U, sizeof(uint8_t)));
    if (bufs.col_u8 == nullptr) return false;
  }
  if (bufs.gauss_fil_u8 == nullptr) {
    bufs.gauss_fil_u8 = static_cast<uint8_t *>(ui_psram_calloc(256U, sizeof(uint8_t)));
    if (bufs.gauss_fil_u8 == nullptr) return false;
    for (int i = 0; i < 256; ++i) {
      const float d = static_cast<float>(i) * (1.0f / 255.0f);
      const float g = std::exp(-d * d * 9.5f) * 0.72f + std::exp(-d * d * 2.6f) * 0.28f;
      bufs.gauss_fil_u8[i] = static_cast<uint8_t>(std::clamp(static_cast<int>(g * 255.0f + 0.5f), 0, 255));
    }
  }
  if (bufs.mirage_lobe_u8 == nullptr) {
    bufs.mirage_lobe_u8 = static_cast<uint8_t *>(ui_psram_calloc(128U, sizeof(uint8_t)));
    if (bufs.mirage_lobe_u8 == nullptr) return false;
    for (int i = 0; i < 128; ++i) {
      const float u = static_cast<float>(i) * (1.0f / 127.0f);
      const float lv = std::exp(-u * u * 3.8f);
      bufs.mirage_lobe_u8[i] = static_cast<uint8_t>(std::clamp(static_cast<int>(lv * 255.0f + 0.5f), 0, 255));
    }
  }
  return true;
}

bool ensure_rim_aura_buffers(VaWaveBuffers &bufs) noexcept {
  constexpr size_t kRimCells = static_cast<size_t>(kRimW) * static_cast<size_t>(kRimH);
  if (bufs.rim_fall_lut == nullptr) {
    bufs.rim_fall_lut = static_cast<uint8_t *>(ui_psram_calloc(256U, sizeof(uint8_t)));
    if (bufs.rim_fall_lut == nullptr) return false;
    for (int i = 0; i < 256; ++i) {
      const float u = static_cast<float>(i) * (1.0f / 255.0f);
      const float om = std::fmax(0.0f, 1.0f - u);
      const float fall = std::pow(om, 1.85f);
      bufs.rim_fall_lut[i] = static_cast<uint8_t>(std::clamp(static_cast<int>(fall * 255.0f + 0.5f), 0, 255));
    }
  }
  if (bufs.rim_sprite_hw == nullptr) {
    bufs.rim_sprite_hw = static_cast<uint16_t *>(ui_psram_aligned_calloc(kRimCells, sizeof(uint16_t)));
    if (bufs.rim_sprite_hw == nullptr) return false;
  }
  if (bufs.rim_skip_lo == nullptr) {
    bufs.rim_skip_lo = static_cast<int16_t *>(ui_psram_calloc(static_cast<size_t>(kRimH), sizeof(int16_t)));
    if (bufs.rim_skip_lo == nullptr) return false;
  }
  if (bufs.rim_skip_hi == nullptr) {
    bufs.rim_skip_hi = static_cast<int16_t *>(ui_psram_calloc(static_cast<size_t>(kRimH), sizeof(int16_t)));
    if (bufs.rim_skip_hi == nullptr) return false;
  }
  if (bufs.rim_lut_edge == nullptr) {
    bufs.rim_lut_edge = static_cast<UiColor *>(ui_psram_calloc(256U, sizeof(UiColor)));
    if (bufs.rim_lut_edge == nullptr) return false;
  }
  if (bufs.rim_lut_veil == nullptr) {
    bufs.rim_lut_veil = static_cast<UiColor *>(ui_psram_calloc(256U, sizeof(UiColor)));
    if (bufs.rim_lut_veil == nullptr) return false;
  }
  if (bufs.rim_lut_d_q4 == nullptr) {
    bufs.rim_lut_d_q4 = static_cast<uint16_t *>(ui_psram_calloc(256U, sizeof(uint16_t)));
    if (bufs.rim_lut_d_q4 == nullptr) return false;
  }
  if (bufs.rim_lut_inv_d_q16 == nullptr) {
    bufs.rim_lut_inv_d_q16 = static_cast<uint32_t *>(ui_psram_calloc(256U, sizeof(uint32_t)));
    if (bufs.rim_lut_inv_d_q16 == nullptr) return false;
  }
  if (bufs.rim_cells == nullptr) {
    bufs.rim_cells = static_cast<RimCell *>(ui_psram_calloc(kRimCells, sizeof(RimCell)));
    if (bufs.rim_cells == nullptr) return false;

    constexpr float kWf = static_cast<float>(SCREEN_W);
    constexpr float kHf = static_cast<float>(SCREEN_H);
    constexpr float kHx = kWf * 0.5f;
    constexpr float kHy = kHf * 0.5f;
    constexpr float kMinDim = static_cast<float>(SCREEN_MIN_DIM);
    constexpr float kRMax = kMinDim * 0.5f;
    constexpr bool kIsRound = (LATTER_ROUND_DISPLAY != 0);
    constexpr float kR = kIsRound
                             ? kRMax
                             : ((static_cast<float>(LATTER_CORNER_R) < kRMax) ? static_cast<float>(LATTER_CORNER_R) : kRMax);
    constexpr float kMaxDepth = kMinDim * 0.315f;
    constexpr float kBandNom = (kMinDim * 0.24f > 12.0f) ? (kMinDim * 0.24f) : 12.0f;
    constexpr float kBx = (kHx - kR > 0.0f) ? (kHx - kR) : 0.0f;
    constexpr float kBy = (kHy - kR > 0.0f) ? (kHy - kR) : 0.0f;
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

    for (int ty = 0; ty < kRimH; ++ty) {
      const float yc = (static_cast<float>(ty) + 0.5f) * static_cast<float>(kRimDiv);
      const float dy_c = yc - kHy;
      const float ay = std::fabs(dy_c);
      const float qy = ay - kBy;
      const float qys = ay - kBys;
      const size_t row_off = static_cast<size_t>(ty) * static_cast<size_t>(kRimW);

      for (int tx = 0; tx < kRimW; ++tx) {
        const float xc = (static_cast<float>(tx) + 0.5f) * static_cast<float>(kRimDiv);
        const float dx_c = xc - kHx;
        const float ax = std::fabs(dx_c);
        const float qx = ax - kBx;
        const float d = (qx > 0.0f && qy > 0.0f) ? (kR - std::sqrt(qx * qx + qy * qy)) : (kR - std::fmax(qx, qy));
        if (d < 0.0f || d > kMaxDepth) {
          bufs.rim_cells[row_off + static_cast<size_t>(tx)] = RimCell{0xFFFFU, 0U, 255U};
          continue;
        }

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
            kappa = std::fmax(0.0f, fast_sin(t_ts * PI_F));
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
        const uint8_t s_idx = static_cast<uint8_t>(static_cast<int>(s_norm * 256.0f) & 255);
        const uint16_t d_q4 = static_cast<uint16_t>(std::clamp(static_cast<int>(d * 16.0f + 0.5f), 0, 65534));
        const uint8_t inv_k_q8 = static_cast<uint8_t>(
            std::clamp(static_cast<int>(256.0f / (1.0f + 0.16f * kappa) + 0.5f), 192, 255));
        bufs.rim_cells[row_off + static_cast<size_t>(tx)] = RimCell{d_q4, s_idx, inv_k_q8};
      }

      // Compute pure-black interior void skip span around kRimW / 2 for this low-res row
      const int mid = kRimW >> 1;
      if (bufs.rim_cells[row_off + static_cast<size_t>(mid)].d_q4 == 0xFFFFU) {
        int lo = mid;
        while (lo > 0 && bufs.rim_cells[row_off + static_cast<size_t>(lo - 1)].d_q4 == 0xFFFFU) --lo;
        int hi = mid;
        while (hi + 1 < kRimW && bufs.rim_cells[row_off + static_cast<size_t>(hi + 1)].d_q4 == 0xFFFFU) ++hi;
        bufs.rim_skip_lo[ty] = static_cast<int16_t>(lo);
        bufs.rim_skip_hi[ty] = static_cast<int16_t>(hi);
      } else {
        bufs.rim_skip_lo[ty] = -1;
        bufs.rim_skip_hi[ty] = -1;
      }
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
LATTER_HOT_PIXEL void render_va_filament(Rgb565Surface &it, const VaRenderCtx &vc) {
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

  static constexpr UiColor kIdleCols[5] = {{28, 66, 212}, {18, 132, 232}, {16, 188, 178}, {72, 134, 242}, {122, 82, 232}};
  static constexpr UiColor kVadCols[5]  = {{36, 98, 238}, {20, 176, 244}, {26, 216, 198}, {96, 152, 252}, {152, 108, 246}};
  static constexpr UiColor kThkCols[5]  = {{44, 84, 238}, {108, 92, 248}, {38, 196, 242}, {126, 148, 252}, {178, 156, 255}};
  static constexpr UiColor kSpkCols[5]  = {{92, 84, 238}, {28, 202, 212}, {242, 86, 112}, {248, 178, 68}, {238, 148, 214}};

  UiColor str_cols[5];
  for (int k = 0; k < 5; ++k) {
    const UiColor c_lv = lerp_color(kIdleCols[k], kVadCols[k], w_vad);
    const UiColor c_lvt = lerp_color(c_lv, kThkCols[k], w_think);
    str_cols[k] = map_panel_color(lerp_color(c_lvt, kSpkCols[k], w_speak));
  }

  int16_t *const col_y_q4 = bufs.col_i16;
  int16_t *const col_min_y = bufs.col_i16 + static_cast<size_t>(SCREEN_W) * 5U;
  int16_t *const col_max_y = bufs.col_i16 + static_cast<size_t>(SCREEN_W) * 6U;
  uint8_t *const col_z_q8 = bufs.col_u8;

  const float glow_r = std::fmax(4.5f, static_cast<float>(SCREEN_MIN_DIM) * 0.026f);
  const int glow_r_i = static_cast<int>(std::ceil(glow_r));
  const int glow_r_q4 = std::max(16, static_cast<int>(glow_r * 16.0f + 0.5f));
  const uint32_t inv_glow_q16 = (255U << 16) / static_cast<uint32_t>(glow_r_q4);
  const float kx_helix = (2.0f * PI_F) * (1.5f + 1.35f * (aspect - 0.65f));
  static constexpr float kSpkModes[5] = {1.0f, 2.0f, 3.0f, 2.0f, 4.0f};
  static constexpr float kSpkPhases[5] = {0.0f, 1.1f, 2.3f, 3.7f, 0.6f};

  int global_min_y = SCREEN_H;
  int global_max_y = -1;

  for (int x = x_start; x <= x_end; ++x) {
    const float u = static_cast<float>(x - x_start) / span_w;
    const float env = fast_sin(PI_F * u);
    if (env <= 0.002f) {
      col_min_y[x] = static_cast<int16_t>(SCREEN_H);
      col_max_y[x] = -1;
      continue;
    }
    const float env_pin = std::pow(env, 0.85f);
    int cmin = SCREEN_H;
    int cmax = -1;

    for (int k = 0; k < 5; ++k) {
      const float fk = static_cast<float>(k - 2);
      const float y_idle = (fast_sin(u * PI_F * (2.0f * aspect) - wp.p_wave * 0.9f + static_cast<float>(k) * 0.72f) * 0.110f +
                            fast_sin(u * PI_F * 3.2f + wp.p_wave2 * 0.65f + fk * 0.85f) * 0.036f +
                            fk * 0.022f * fast_sin(u * PI_F + wp.p_wave2 * 0.45f)) * hf * env_pin;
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
      const float zb = ((1.0f - w_think) + z_think * w_think) * (1.0f - 0.26f * w_idle);
      const size_t idx = static_cast<size_t>(x) * 5U + static_cast<size_t>(k);
      col_y_q4[idx] = static_cast<int16_t>(std::clamp<int>(static_cast<int>(py * 16.0f + 0.5f), -16000, 32000));
      col_z_q8[idx] = static_cast<uint8_t>(std::clamp<int>(static_cast<int>(zb * 255.0f + 0.5f), 0, 255));
      const int py_i = static_cast<int>(py + 0.5f);
      if (py_i - glow_r_i < cmin) cmin = py_i - glow_r_i;
      if (py_i + glow_r_i > cmax) cmax = py_i + glow_r_i;
    }
    col_min_y[x] = static_cast<int16_t>(cmin);
    col_max_y[x] = static_cast<int16_t>(cmax);
    if (cmin < global_min_y) global_min_y = cmin;
    if (cmax > global_max_y) global_max_y = cmax;
  }

  const int y0 = std::max(std::max(margin, clip_y0()), global_min_y);
  const int y1 = std::min(std::min(SCREEN_H - 1 - margin, clip_y1()), global_max_y);
  const uint8_t *const gauss_u8 = bufs.gauss_fil_u8;
  uint16_t *const fb = active_frame_buf16();

  for (int py = y0; py <= y1; ++py) {
    const int xin = bezel_x_inset_for(py, SCREEN_W, SCREEN_H, LATTER_CORNER_R, is_round, margin);
    const int rx0 = std::max(x_start, xin);
    const int rx1 = std::min(x_end, SCREEN_W - 1 - xin);
    const int py_q4 = py << 4;
    uint16_t *const row = (fb != nullptr) ? (fb + static_cast<size_t>(py) * SCREEN_W) : nullptr;
    const uint8_t *const b_row = kBayer4[py & 3];

    for (int x = rx0; x <= rx1; ++x) {
      if (py < static_cast<int>(col_min_y[x]) || py > static_cast<int>(col_max_y[x])) continue;
      const size_t base = static_cast<size_t>(x) * 5U;
      uint32_t r_q8 = 0U, g_q8 = 0U, b_q8 = 0U, energy_q8 = 0U;
      for (int k = 0; k < 5; ++k) {
        const int dist_q4 = std::abs(py_q4 - static_cast<int>(col_y_q4[base + static_cast<size_t>(k)]));
        if (dist_q4 >= glow_r_q4) continue;
        const uint32_t lut_i = std::min<uint32_t>(255U, (static_cast<uint32_t>(dist_q4) * inv_glow_q16) >> 16);
        const uint32_t wt = (static_cast<uint32_t>(gauss_u8[lut_i]) *
                             static_cast<uint32_t>(col_z_q8[base + static_cast<size_t>(k)])) >> 8;
        const UiColor &c = str_cols[k];
        r_q8 += static_cast<uint32_t>(c.r) * wt;
        g_q8 += static_cast<uint32_t>(c.g) * wt;
        b_q8 += static_cast<uint32_t>(c.b) * wt;
        energy_q8 += wt;
      }
      if ((r_q8 | g_q8 | b_q8) > 1024U) {
        // Hue-preserving integer filmic shoulder prevents overlapping fibers from clipping to flat white
        const uint32_t max_c = std::max(r_q8, std::max(g_q8, b_q8));
        if (max_c > 36864U) {
          const uint32_t over = max_c - 36864U;
          const uint32_t target = 36864U + (over * 25600U) / (over + 36864U);
          const uint32_t sc_q15 = (target << 15) / max_c;
          r_q8 = (r_q8 * sc_q15) >> 15;
          g_q8 = (g_q8 * sc_q15) >> 15;
          b_q8 = (b_q8 * sc_q15) >> 15;
        }
        if (energy_q8 > 340U) {
          const uint32_t caust = std::min<uint32_t>(14336U, (energy_q8 - 340U) * 24U);
          r_q8 += caust;
          g_q8 += (caust * 248U) >> 8;
          b_q8 += (caust * 240U) >> 8;
        }
        if (row != nullptr) {
          row[x] = encode_hw_rgb565_raw(dither_rgb565_fast(r_q8, g_q8, b_q8, b_row[x & 3]));
        } else {
          fast_pixel(it, x, py, UiColor{static_cast<uint8_t>(std::min<uint32_t>(255U, r_q8 >> 8)),
                                        static_cast<uint8_t>(std::min<uint32_t>(255U, g_q8 >> 8)),
                                        static_cast<uint8_t>(std::min<uint32_t>(255U, b_q8 >> 8))});
        }
      }
    }
  }
}

// ==============================================================================
// Profile 6: "Mirage" (Sculpted Symmetric Liquid-Light Horizon Ribbon + Soliton)
// ==============================================================================
LATTER_HOT_PIXEL void render_va_mirage(Rgb565Surface &it, const VaRenderCtx &vc) {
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

  int16_t *const h1_i = bufs.col_i16;
  int16_t *const h2_i = bufs.col_i16 + static_cast<size_t>(SCREEN_W);
  int16_t *const h3_i = bufs.col_i16 + static_cast<size_t>(SCREEN_W) * 2U;
  int16_t *const sp_i = bufs.col_i16 + static_cast<size_t>(SCREEN_W) * 3U;
  int16_t *const max_h_i = bufs.col_i16 + static_cast<size_t>(SCREEN_W) * 4U;
  int16_t *const sol_boost_q8 = bufs.col_i16 + static_cast<size_t>(SCREEN_W) * 5U;
  uint32_t *const inv_h1_q16 = bufs.col_u32;
  uint32_t *const inv_h2_q16 = bufs.col_u32 + static_cast<size_t>(SCREEN_W);
  uint32_t *const inv_h3_q16 = bufs.col_u32 + static_cast<size_t>(SCREEN_W) * 2U;
  uint32_t *const inv_sp_q16 = bufs.col_u32 + static_cast<size_t>(SCREEN_W) * 3U;

  const float soliton_u = 0.5f + 0.39f * fast_sin(wp.p_think_sweep * 0.92f);
  const float inv_sol_w = std::sqrt(aspect) / 0.13f;
  const float ribbon_open = std::clamp(1.0f - w_think * 0.88f, 0.08f, 1.0f);

  int max_dy = 4;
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

    const float h1 = amp * (0.55f + 0.55f * w1) + sol * (0.16f * hf);
    const float h2 = amp * (0.45f + 0.55f * w2) * (0.72f + 0.35f * w_vad + 0.25f * w_speak) + sol * (0.11f * hf);
    const float h3 = amp * (0.35f + 0.65f * w3) * (0.55f + 0.45f * w_speak) + sol * (0.06f * hf);
    const float sp = std::fmax(1.2f, (1.8f + 1.2f * w_vad + 1.6f * w_speak * syl + 3.2f * sol) * (hf * (1.0f / 240.0f))) * std::sqrt(sin_u);

    const int i1 = static_cast<int>(h1 + 0.5f);
    const int i2 = static_cast<int>(h2 + 0.5f);
    const int i3 = static_cast<int>(h3 + 0.5f);
    const int isp = static_cast<int>(sp + 1.5f);
    const int lm = std::max({i1, i2, i3, isp});

    h1_i[x] = static_cast<int16_t>(i1);
    h2_i[x] = static_cast<int16_t>(i2);
    h3_i[x] = static_cast<int16_t>(i3);
    sp_i[x] = static_cast<int16_t>(isp);
    max_h_i[x] = static_cast<int16_t>(lm);
    sol_boost_q8[x] = static_cast<int16_t>(
        std::clamp(static_cast<int>((0.78f + 0.32f * sol + 0.22f * w_vad) * 256.0f + 0.5f), 0, 256));
    inv_h1_q16[x] = (i1 > 0) ? ((127U << 16) / static_cast<uint32_t>(i1)) : 0U;
    inv_h2_q16[x] = (i2 > 0) ? ((127U << 16) / static_cast<uint32_t>(i2)) : 0U;
    inv_h3_q16[x] = (i3 > 0) ? ((127U << 16) / static_cast<uint32_t>(i3)) : 0U;
    inv_sp_q16[x] = static_cast<uint32_t>(static_cast<float>(256U << 16) / std::fmax(0.8f, sp + 1.2f));
    if (lm > max_dy) max_dy = lm;
  }

  (void)cyf;
  const int cy_i = vc.cy;
  const int lo_clip = std::max(margin, clip_y0());
  const int hi_clip = std::min(SCREEN_H - 1 - margin, clip_y1());
  const uint8_t *const lobe_u8 = bufs.mirage_lobe_u8;
  uint16_t *const fb = active_frame_buf16();

  // Exact vertical symmetry around cy: compute each (dy, x) once and emit both cy - dy and cy + dy.
  for (int dy = 0; dy <= max_dy; ++dy) {
    const int py_top = cy_i - dy;
    const int py_bot = cy_i + dy;
    const bool draw_top = (py_top >= lo_clip && py_top <= hi_clip);
    const bool draw_bot = (dy > 0 && py_bot >= lo_clip && py_bot <= hi_clip);
    if (!draw_top && !draw_bot) continue;

    const int xin_t = draw_top ? bezel_x_inset_for(py_top, SCREEN_W, SCREEN_H, LATTER_CORNER_R, is_round, margin) : SCREEN_W;
    const int xin_b = draw_bot ? bezel_x_inset_for(py_bot, SCREEN_W, SCREEN_H, LATTER_CORNER_R, is_round, margin) : SCREEN_W;
    const int rx0_t = std::max(x_start, xin_t);
    const int rx1_t = std::min(x_end, SCREEN_W - 1 - xin_t);
    const int rx0_b = std::max(x_start, xin_b);
    const int rx1_b = std::min(x_end, SCREEN_W - 1 - xin_b);
    const int rx0 = draw_top ? (draw_bot ? std::min(rx0_t, rx0_b) : rx0_t) : rx0_b;
    const int rx1 = draw_top ? (draw_bot ? std::max(rx1_t, rx1_b) : rx1_t) : rx1_b;
    if (rx0 > rx1) continue;

    uint16_t *const row_t = (fb != nullptr && draw_top) ? (fb + static_cast<size_t>(py_top) * SCREEN_W) : nullptr;
    uint16_t *const row_b = (fb != nullptr && draw_bot) ? (fb + static_cast<size_t>(py_bot) * SCREEN_W) : nullptr;
    const uint8_t *const b_row_t = kBayer4[py_top & 3];
    const uint8_t *const b_row_b = kBayer4[py_bot & 3];

    for (int x = rx0; x <= rx1; ++x) {
      if (dy > static_cast<int>(max_h_i[x])) continue;

      uint32_t r_q8 = 0U, g_q8 = 0U, b_q8 = 0U, w_sum = 0U, w_max = 0U;
      if (dy <= static_cast<int>(h1_i[x]) && h1_i[x] > 0) {
        const uint32_t li = std::min<uint32_t>(127U, (static_cast<uint32_t>(dy) * inv_h1_q16[x]) >> 16);
        const uint32_t wt = (static_cast<uint32_t>(lobe_u8[li]) * 218U) >> 8;
        r_q8 += static_cast<uint32_t>(c_outer.r) * wt;
        g_q8 += static_cast<uint32_t>(c_outer.g) * wt;
        b_q8 += static_cast<uint32_t>(c_outer.b) * wt;
        w_sum += wt;
        w_max = wt;
      }
      if (dy <= static_cast<int>(h2_i[x]) && h2_i[x] > 0) {
        const uint32_t li = std::min<uint32_t>(127U, (static_cast<uint32_t>(dy) * inv_h2_q16[x]) >> 16);
        const uint32_t wt = (static_cast<uint32_t>(lobe_u8[li]) * 236U) >> 8;
        r_q8 += static_cast<uint32_t>(c_mid.r) * wt;
        g_q8 += static_cast<uint32_t>(c_mid.g) * wt;
        b_q8 += static_cast<uint32_t>(c_mid.b) * wt;
        w_sum += wt;
        if (wt > w_max) w_max = wt;
      }
      if (dy <= static_cast<int>(h3_i[x]) && h3_i[x] > 0) {
        const uint32_t li = std::min<uint32_t>(127U, (static_cast<uint32_t>(dy) * inv_h3_q16[x]) >> 16);
        const uint32_t wt = (static_cast<uint32_t>(lobe_u8[li]) * 200U) >> 8;
        r_q8 += static_cast<uint32_t>(c_mid3.r) * wt;
        g_q8 += static_cast<uint32_t>(c_mid3.g) * wt;
        b_q8 += static_cast<uint32_t>(c_mid3.b) * wt;
        w_sum += wt;
        if (wt > w_max) w_max = wt;
      }

      if (w_sum > w_max && w_sum > 2U) {
        const uint32_t w_cl = std::min<uint32_t>(768U, w_sum);
        const uint32_t w_target = w_max + (((w_sum - w_max) * 72U) >> 8);
        const uint32_t sc_q8 = (w_target * static_cast<uint32_t>(kMirageRecipQ16[w_cl]) + 128U) >> 8;
        r_q8 = (r_q8 * sc_q8) >> 8;
        g_q8 = (g_q8 * sc_q8) >> 8;
        b_q8 = (b_q8 * sc_q8) >> 8;
      }

      if (dy <= static_cast<int>(sp_i[x])) {
        const uint32_t u_sp = std::min<uint32_t>(256U, (static_cast<uint32_t>(dy) * inv_sp_q16[x]) >> 16);
        const uint32_t sw = 256U - u_sp;
        const uint32_t sw2 = (sw * sw) >> 8;
        const uint32_t boost = std::min<uint32_t>(256U, (sw2 * static_cast<uint32_t>(sol_boost_q8[x])) >> 8);
        const uint32_t inv_b = 256U - boost;
        r_q8 = ((r_q8 * inv_b) >> 8) + static_cast<uint32_t>(c_spine.r) * boost;
        g_q8 = ((g_q8 * inv_b) >> 8) + static_cast<uint32_t>(c_spine.g) * boost;
        b_q8 = ((b_q8 * inv_b) >> 8) + static_cast<uint32_t>(c_spine.b) * boost;
      }

      if ((r_q8 | g_q8 | b_q8) > 768U) {
        if (draw_top && x >= rx0_t && x <= rx1_t) {
          if (row_t != nullptr) {
            row_t[x] = encode_hw_rgb565_raw(dither_rgb565_fast(r_q8, g_q8, b_q8, b_row_t[x & 3]));
          } else {
            fast_pixel(it, x, py_top, UiColor{static_cast<uint8_t>(std::min<uint32_t>(255U, r_q8 >> 8)),
                                              static_cast<uint8_t>(std::min<uint32_t>(255U, g_q8 >> 8)),
                                              static_cast<uint8_t>(std::min<uint32_t>(255U, b_q8 >> 8))});
          }
        }
        if (draw_bot && x >= rx0_b && x <= rx1_b) {
          if (row_b != nullptr) {
            row_b[x] = encode_hw_rgb565_raw(dither_rgb565_fast(r_q8, g_q8, b_q8, b_row_b[x & 3]));
          } else {
            fast_pixel(it, x, py_bot, UiColor{static_cast<uint8_t>(std::min<uint32_t>(255U, r_q8 >> 8)),
                                              static_cast<uint8_t>(std::min<uint32_t>(255U, g_q8 >> 8)),
                                              static_cast<uint8_t>(std::min<uint32_t>(255U, b_q8 >> 8))});
          }
        }
      }
    }
  }
}

// ==============================================================================
// Profile 7: "Ridge" (3-Layer Architectural Facets · Trace Scan Thinking · Theme)
// ==============================================================================
LATTER_HOT_PIXEL void render_va_ridge(Rgb565Surface &it, const VaRenderCtx &vc) {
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

  int16_t *const up0_i = bufs.col_i16;
  int16_t *const up1_i = bufs.col_i16 + static_cast<size_t>(SCREEN_W);
  int16_t *const up2_i = bufs.col_i16 + static_cast<size_t>(SCREEN_W) * 2U;
  int16_t *const dn0_i = bufs.col_i16 + static_cast<size_t>(SCREEN_W) * 3U;
  int16_t *const dn1_i = bufs.col_i16 + static_cast<size_t>(SCREEN_W) * 4U;
  int16_t *const lit_q8 = bufs.col_i16 + static_cast<size_t>(SCREEN_W) * 5U;
  int16_t *const col_min_y = bufs.col_i16 + static_cast<size_t>(SCREEN_W) * 6U;
  int16_t *const col_max_y = bufs.col_i16 + static_cast<size_t>(SCREEN_W) * 7U;
  uint32_t *const inv_up0_q16 = bufs.col_u32;
  uint32_t *const inv_up1_q16 = bufs.col_u32 + static_cast<size_t>(SCREEN_W);
  uint32_t *const inv_up2_q16 = bufs.col_u32 + static_cast<size_t>(SCREEN_W) * 2U;
  uint32_t *const inv_dn0_q16 = bufs.col_u32 + static_cast<size_t>(SCREEN_W) * 3U;
  uint32_t *const inv_dn1_q16 = bufs.col_u32 + static_cast<size_t>(SCREEN_W) * 4U;
  uint32_t *const col_crx = bufs.col_u32 + static_cast<size_t>(SCREEN_W) * 5U;

  // Approved Variant A (Trace Scan) Gaussian analysis window
  const float scan_u = 0.5f + 0.38f * fast_sin(wp.p_think_sweep * 0.85f);
  const float inv_scan_sig = std::sqrt(aspect) / 0.17f;

  const int datum_i = static_cast<int>(datum_y + 0.5f);
  int min_y = datum_i - 4;
  int max_y = datum_i + 4;
  const float live_w = std::fmax(0.0001f, 1.0f - w_think);
  const uint32_t spk_q8 = static_cast<uint32_t>(std::clamp(static_cast<int>(w_speak * 256.0f + 0.5f), 0, 256));
  const uint32_t spk_refl_q8 = (spk_q8 * 166U) >> 8;
  const uint32_t spk_rc0_q8 = (spk_q8 * 141U) >> 8;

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

    const int u0 = static_cast<int>(datum_y - (h0_l * (1.0f - w_think) + h0_t * w_think) + 0.5f);
    const int u1 = static_cast<int>(datum_y - (h1_l * (1.0f - w_think) + h1_t * w_think) + 0.5f);
    const int u2 = static_cast<int>(datum_y - (h2_l * (1.0f - w_think) + h2_t * w_think) + 0.5f);
    const float spk_refl = w_speak * env * (0.14f + 0.19f * syl) * hf;
    const int d0 = static_cast<int>(datum_y + spk_refl * s1 + 0.5f);
    const int d1 = static_cast<int>(datum_y + spk_refl * 0.72f * s2 + 0.5f);

    up0_i[x] = static_cast<int16_t>(u0);
    up1_i[x] = static_cast<int16_t>(u1);
    up2_i[x] = static_cast<int16_t>(u2);
    dn0_i[x] = static_cast<int16_t>(d0);
    dn1_i[x] = static_cast<int16_t>(d1);
    inv_up0_q16[x] = (datum_i - u0 > 1) ? ((256U << 16) / static_cast<uint32_t>(datum_i - u0)) : (256U << 16);
    inv_up1_q16[x] = (datum_i - u1 > 1) ? ((256U << 16) / static_cast<uint32_t>(datum_i - u1)) : (256U << 16);
    inv_up2_q16[x] = (datum_i - u2 > 1) ? ((256U << 16) / static_cast<uint32_t>(datum_i - u2)) : (256U << 16);
    inv_dn0_q16[x] = (d0 - datum_i > 1) ? ((256U << 16) / static_cast<uint32_t>(d0 - datum_i)) : (256U << 16);
    inv_dn1_q16[x] = (d1 - datum_i > 1) ? ((256U << 16) / static_cast<uint32_t>(d1 - datum_i)) : (256U << 16);

    const float lit_f = (1.0f - w_think) + t_lit * w_think;
    lit_q8[x] = static_cast<int16_t>(std::clamp(static_cast<int>(lit_f * 256.0f + 0.5f), 0, 320));
    const float cmix = w_think * t_crest;
    const UiColor crx = (cmix > 0.01f) ? lerp_color(c_crest, c_white_m, cmix) : c_crest;
    col_crx[x] = (static_cast<uint32_t>(crx.r) << 16) | (static_cast<uint32_t>(crx.g) << 8) | static_cast<uint32_t>(crx.b);

    const int lo = std::min({u0, u1, u2, datum_i - 1}) - 1;
    const int hi = std::max({d0, d1, datum_i + 1}) + 1;
    col_min_y[x] = static_cast<int16_t>(lo);
    col_max_y[x] = static_cast<int16_t>(hi);
    if (lo < min_y) min_y = lo;
    if (hi > max_y) max_y = hi;
  }

  const int y0 = std::max(std::max(margin, clip_y0()), min_y);
  const int y1 = std::min(std::min(SCREEN_H - 1 - margin, clip_y1()), max_y);
  const int crest_i = std::max(2, static_cast<int>(std::fmax(1.6f, hf * 0.0065f) + 0.5f));
  uint16_t *const fb = active_frame_buf16();

  for (int py = y0; py <= y1; ++py) {
    const int xin = bezel_x_inset_for(py, SCREEN_W, SCREEN_H, LATTER_CORNER_R, is_round, margin);
    const int rx0 = std::max(x_start, xin);
    const int rx1 = std::min(x_end, SCREEN_W - 1 - xin);
    const bool on_datum = (std::abs(py - datum_i) <= 1);
    uint16_t *const row = (fb != nullptr) ? (fb + static_cast<size_t>(py) * SCREEN_W) : nullptr;
    const uint8_t *const b_row = kBayer4[py & 3];

    for (int x = rx0; x <= rx1; ++x) {
      if (!on_datum && (py < static_cast<int>(col_min_y[x]) || py > static_cast<int>(col_max_y[x]))) continue;

      bool has_col = false;
      uint32_t r88 = 0U, g88 = 0U, b88 = 0U;
      if (on_datum) {
        has_col = true;
        r88 = static_cast<uint32_t>(c_datum.r) << 8;
        g88 = static_cast<uint32_t>(c_datum.g) << 8;
        b88 = static_cast<uint32_t>(c_datum.b) << 8;
      }
      if (py <= datum_i) {
        const uint32_t lit = static_cast<uint32_t>(lit_q8[x]);
        const int u2 = up2_i[x];
        const int u1 = up1_i[x];
        const int u0 = up0_i[x];
        if (py >= u2 && u2 < datum_i - 1) {
          const int d_top = py - u2;
          if (d_top <= crest_i) {
            const uint32_t k_q8 = std::min<uint32_t>(282U, 128U + ((lit * 141U) >> 8));
            const uint32_t crx = col_crx[x];
            r88 = ((crx >> 16) & 0xFFU) * k_q8;
            g88 = ((crx >> 8) & 0xFFU) * k_q8;
            b88 = (crx & 0xFFU) * k_q8;
          } else {
            const uint32_t frac_q8 = std::min<uint32_t>(256U, (static_cast<uint32_t>(d_top) * inv_up2_q16[x]) >> 16);
            const uint32_t k_q8 = ((256U - ((frac_q8 * 218U) >> 8)) * lit) >> 8;
            r88 = static_cast<uint32_t>(c_front_base.r) * k_q8;
            g88 = static_cast<uint32_t>(c_front_base.g) * k_q8;
            b88 = static_cast<uint32_t>(c_front_base.b) * k_q8;
          }
          has_col = true;
        } else if (py >= u1 && u1 < datum_i - 1) {
          const int d_top = py - u1;
          if (d_top <= crest_i) {
            const uint32_t k_q8 = std::min<uint32_t>(256U, 102U + ((lit * 108U) >> 8));
            const uint32_t crx = col_crx[x];
            r88 = ((crx >> 16) & 0xFFU) * k_q8;
            g88 = ((crx >> 8) & 0xFFU) * k_q8;
            b88 = (crx & 0xFFU) * k_q8;
          } else {
            const uint32_t frac_q8 = std::min<uint32_t>(256U, (static_cast<uint32_t>(d_top) * inv_up1_q16[x]) >> 16);
            const uint32_t k_q8 = ((256U - ((frac_q8 * 225U) >> 8)) * lit) >> 8;
            r88 = static_cast<uint32_t>(c_mid_base.r) * k_q8;
            g88 = static_cast<uint32_t>(c_mid_base.g) * k_q8;
            b88 = static_cast<uint32_t>(c_mid_base.b) * k_q8;
          }
          has_col = true;
        } else if (py >= u0 && u0 < datum_i - 1) {
          const int d_top = py - u0;
          if (d_top <= crest_i) {
            const uint32_t k_q8 = std::min<uint32_t>(218U, 72U + ((lit * 77U) >> 8));
            const uint32_t crx = col_crx[x];
            r88 = ((crx >> 16) & 0xFFU) * k_q8;
            g88 = ((crx >> 8) & 0xFFU) * k_q8;
            b88 = (crx & 0xFFU) * k_q8;
          } else {
            const uint32_t frac_q8 = std::min<uint32_t>(256U, (static_cast<uint32_t>(d_top) * inv_up0_q16[x]) >> 16);
            const uint32_t k_q8 = ((256U - ((frac_q8 * 236U) >> 8)) * lit) >> 8;
            r88 = static_cast<uint32_t>(c_back_base.r) * k_q8;
            g88 = static_cast<uint32_t>(c_back_base.g) * k_q8;
            b88 = static_cast<uint32_t>(c_back_base.b) * k_q8;
          }
          has_col = true;
        }
      } else if (spk_q8 > 5U) {
        const int d1 = dn1_i[x];
        const int d0 = dn0_i[x];
        if (py <= d1 && d1 > datum_i + 1) {
          const int d_bot = d1 - py;
          if (d_bot <= crest_i) {
            r88 = static_cast<uint32_t>(c_refl_crest.r) * spk_q8;
            g88 = static_cast<uint32_t>(c_refl_crest.g) * spk_q8;
            b88 = static_cast<uint32_t>(c_refl_crest.b) * spk_q8;
          } else {
            const uint32_t frac_q8 = std::min<uint32_t>(256U, (static_cast<uint32_t>(d_bot) * inv_dn1_q16[x]) >> 16);
            const uint32_t k_q8 = ((256U - ((frac_q8 * 215U) >> 8)) * spk_q8) >> 8;
            r88 = static_cast<uint32_t>(c_refl_fill.r) * k_q8;
            g88 = static_cast<uint32_t>(c_refl_fill.g) * k_q8;
            b88 = static_cast<uint32_t>(c_refl_fill.b) * k_q8;
          }
          has_col = true;
        } else if (py <= d0 && d0 > datum_i + 1) {
          const int d_bot = d0 - py;
          if (d_bot <= crest_i) {
            r88 = static_cast<uint32_t>(c_refl_crest.r) * spk_rc0_q8;
            g88 = static_cast<uint32_t>(c_refl_crest.g) * spk_rc0_q8;
            b88 = static_cast<uint32_t>(c_refl_crest.b) * spk_rc0_q8;
          } else {
            const uint32_t frac_q8 = std::min<uint32_t>(256U, (static_cast<uint32_t>(d_bot) * inv_dn0_q16[x]) >> 16);
            const uint32_t k_q8 = ((256U - ((frac_q8 * 230U) >> 8)) * spk_refl_q8) >> 8;
            r88 = static_cast<uint32_t>(c_refl_fill.r) * k_q8;
            g88 = static_cast<uint32_t>(c_refl_fill.g) * k_q8;
            b88 = static_cast<uint32_t>(c_refl_fill.b) * k_q8;
          }
          has_col = true;
        }
      }

      if (has_col) {
        if (row != nullptr) {
          row[x] = encode_hw_rgb565_raw(dither_rgb565_fast(r88, g88, b88, b_row[x & 3]));
        } else {
          fast_pixel(it, x, py, UiColor{static_cast<uint8_t>(std::min<uint32_t>(255U, r88 >> 8)),
                                        static_cast<uint8_t>(std::min<uint32_t>(255U, g88 >> 8)),
                                        static_cast<uint8_t>(std::min<uint32_t>(255U, b88 >> 8))});
        }
      }
    }
  }
}

// ==============================================================================
// Profile 8: "Rim Aura" (Universal HAL Perimeter SDF · Dual-Tone Liquid Glass)
// ==============================================================================
LATTER_HOT_PIXEL void render_va_rim_aura(Rgb565Surface &it, const VaRenderCtx &vc) {
  auto &bufs = va_wave_buffers();
  if (!ensure_rim_aura_buffers(bufs)) return;

  constexpr float kWf = static_cast<float>(SCREEN_W);
  constexpr float kHf = static_cast<float>(SCREEN_H);
  constexpr float kHx = kWf * 0.5f;
  constexpr float kHy = kHf * 0.5f;
  constexpr float kMinDim = static_cast<float>(SCREEN_MIN_DIM);
  constexpr float kRMax = kMinDim * 0.5f;
  constexpr bool kIsRound = (LATTER_ROUND_DISPLAY != 0);
  constexpr float kR = kIsRound
                           ? kRMax
                           : ((static_cast<float>(LATTER_CORNER_R) < kRMax) ? static_cast<float>(LATTER_CORNER_R) : kRMax);
  constexpr float kBx = (kHx - kR > 0.0f) ? (kHx - kR) : 0.0f;
  constexpr float kBy = (kHy - kR > 0.0f) ? (kHy - kR) : 0.0f;

  const float t = vc.va_t;
  const float v_core = vc.syl_smooth;
  const float w_listen = vc.w_listen;
  const float w_vad = vc.smooth_vad;
  const float w_think = vc.smooth_think;
  const float w_speak = vc.smooth_speak;

  const UiColor theme_rgb = lift_theme_color(vc.theme_primary, 1.42f);
  const UiColor c_sapphire = lerp_color(UiColor(36, 118, 255), theme_rgb, 0.45f);
  const UiColor c_indigo = lerp_color(UiColor(28, 52, 198), theme_rgb, 0.35f);
  const UiColor c_cyan(42, 236, 255);
  const UiColor c_aqua_ice(140, 248, 255);
  const UiColor c_cobalt(72, 102, 255), c_violet(176, 78, 255), c_elec(40, 224, 255);
  const UiColor c_gold(255, 202, 66), c_coral(255, 96, 86), c_rose(224, 58, 134);

  // Precompute 256-entry dual-tone prismatic LUTs once per frame in PSRAM (zero float/trig/div in texel loop)
  UiColor *const lut_edge = bufs.rim_lut_edge;
  UiColor *const lut_veil = bufs.rim_lut_veil;
  uint16_t *const lut_d_q4 = bufs.rim_lut_d_q4;
  uint32_t *const lut_inv_d_q16 = bufs.rim_lut_inv_d_q16;

  const float base_depth = kMinDim * (
      0.185f * w_listen * (1.0f + 0.14f * fast_sin(t * 1.14f)) +
      0.255f * w_vad +
      0.205f * w_think +
      (0.205f + 0.090f * v_core) * w_speak);

#if LATTER_PANEL_IPS
  constexpr float kIpsLift = 1.14f;
#else
  constexpr float kIpsLift = 1.00f;
#endif

  for (int i = 0; i < 256; ++i) {
    const float s = static_cast<float>(i) * (1.0f / 256.0f);
    const float w_idle_h = 0.22f * fast_sin(2.0f * PI_F * (2.0f * s - t * 0.09f)) +
                           0.13f * fast_sin(2.0f * PI_F * (3.0f * s + t * 0.07f));
    const float w_vad_h = 0.26f * fast_sin(2.0f * PI_F * (5.0f * s - t * 0.36f)) +
                          0.14f * fast_cos(2.0f * PI_F * (3.0f * s + t * 0.29f));
    const float w_spk_h = 0.24f * fast_cos(2.0f * PI_F * (4.0f * s)) * (0.5f + 0.5f * fast_sin(t * 5.6f)) +
                          0.13f * fast_sin(2.0f * PI_F * (2.0f * s - t * 0.24f));
    const float pl_raw = 0.5f + 0.5f * fast_cos(2.0f * PI_F * (2.0f * s - t * 0.44f));
    const float plume_orb = pl_raw * pl_raw * std::sqrt(std::fmax(0.0f, pl_raw));

    const float undul = 1.0f + w_idle_h * w_listen + w_vad_h * w_vad +
                        (plume_orb * 0.62f - 0.16f) * w_think + w_spk_h * w_speak;
    const float depth = std::clamp(base_depth * undul, kMinDim * 0.095f, kMinDim * 0.305f);
    const uint16_t dq4 = static_cast<uint16_t>(std::max(16, static_cast<int>(depth * 16.0f + 0.5f)));
    lut_d_q4[i] = dq4;
    lut_inv_d_q16[i] = (255U << 16) / static_cast<uint32_t>(dq4);

    // Outer luminous edge colors (crisp, jewel-bright at bezel)
    const float ph_i = 0.5f + 0.5f * fast_sin(2.0f * PI_F * (2.0f * s - t * 0.09f));
    const UiColor edge_idle = lerp_color(c_sapphire, c_cyan, 0.38f + 0.52f * ph_i);
    const UiColor veil_idle = lerp_color(c_indigo, c_violet, 0.28f + 0.45f * (1.0f - ph_i));

    const float ph_v = 0.5f + 0.5f * fast_sin(2.0f * PI_F * (5.0f * s - t * 0.36f));
    const UiColor edge_vad = lerp_color(c_cyan, c_aqua_ice, 0.35f + 0.55f * ph_v);
    const UiColor veil_vad = lerp_color(theme_rgb, c_sapphire, 0.45f + 0.35f * ph_v);

    const float ph_t = 0.5f + 0.5f * fast_sin(2.0f * PI_F * (s - t * 0.44f));
    const UiColor edge_thk = lerp_color(lerp_color(c_violet, c_elec, ph_t), c_aqua_ice, plume_orb * 0.62f);
    const UiColor veil_thk = lerp_color(c_cobalt, c_violet, 0.42f + 0.52f * (1.0f - ph_t));

    const float ph_s = 0.5f + 0.5f * fast_sin(2.0f * PI_F * (2.0f * s + t * 0.20f));
    const UiColor edge_spk = lerp_color(c_gold, UiColor(255, 232, 168), 0.25f + 0.50f * v_core * ph_s);
    const UiColor veil_spk = lerp_color(c_coral, c_rose, 0.32f + 0.50f * (1.0f - ph_s));

    const float g_idle = 0.86f * w_listen * kIpsLift;
    const float g_vad = 1.00f * w_vad * kIpsLift;
    const float g_thk = (0.58f + 0.52f * plume_orb) * w_think * kIpsLift;
    const float g_spk = (0.88f + 0.24f * v_core) * w_speak * kIpsLift;

    const UiColor raw_edge{
        static_cast<uint8_t>(std::clamp(edge_idle.r * g_idle + edge_vad.r * g_vad + edge_thk.r * g_thk + edge_spk.r * g_spk, 0.0f, 255.0f)),
        static_cast<uint8_t>(std::clamp(edge_idle.g * g_idle + edge_vad.g * g_vad + edge_thk.g * g_thk + edge_spk.g * g_spk, 0.0f, 255.0f)),
        static_cast<uint8_t>(std::clamp(edge_idle.b * g_idle + edge_vad.b * g_vad + edge_thk.b * g_thk + edge_spk.b * g_spk, 0.0f, 255.0f)),
    };
    const UiColor raw_veil{
        static_cast<uint8_t>(std::clamp(veil_idle.r * g_idle + veil_vad.r * g_vad + veil_thk.r * g_thk + veil_spk.r * g_spk, 0.0f, 255.0f)),
        static_cast<uint8_t>(std::clamp(veil_idle.g * g_idle + veil_vad.g * g_vad + veil_thk.g * g_thk + veil_spk.g * g_spk, 0.0f, 255.0f)),
        static_cast<uint8_t>(std::clamp(veil_idle.b * g_idle + veil_vad.b * g_vad + veil_thk.b * g_thk + veil_spk.b * g_spk, 0.0f, 255.0f)),
    };
    lut_edge[i] = map_panel_color(raw_edge);
    lut_veil[i] = map_panel_color(raw_veil);
  }

  // Pass 1: Low-res perimeter texel fill (pure integer, zero float/trig/div, skips pure-black center)
  const RimCell *const cells = bufs.rim_cells;
  const int16_t *const skip_lo_arr = bufs.rim_skip_lo;
  const int16_t *const skip_hi_arr = bufs.rim_skip_hi;
  const uint8_t *const fall_lut = bufs.rim_fall_lut;
  uint16_t *const sprite = bufs.rim_sprite_hw;
  uint16_t *const fb = active_frame_buf16();
  const uint16_t black_hw = encode_hw_rgb565_raw(0U);

  const int cy0 = clip_y0();
  const int cy1 = clip_y1();
  if (cy0 > cy1) return;

  const bool can_ppa = kVaHasHwPpa && (kRimDiv > 1) && (fb != nullptr) &&
                       (clip_y_band_count() == 1U) &&
                       (cy0 >= 0) && (cy1 < SCREEN_H) &&
                       ((cy0 % kRimDiv) == 0) && (((cy1 + 1) % kRimDiv) == 0);

  const int ty_lo = std::clamp<int>(cy0 / kRimDiv, 0, kRimH - 1);
  const int ty_hi = std::clamp<int>(cy1 / kRimDiv, 0, kRimH - 1);
  for (int ty = ty_lo; ty <= ty_hi; ++ty) {
    const size_t row_off = static_cast<size_t>(ty) * static_cast<size_t>(kRimW);
    uint16_t *const s_row = sprite + row_off;
    const RimCell *const c_row = cells + row_off;
    const uint8_t *const b_row = kBayer4[ty & 3];
    const int slo = skip_lo_arr[ty];
    const int shi = skip_hi_arr[ty];

    auto render_span = [&](int x0, int x1) noexcept {
      for (int tx = x0; tx <= x1; ++tx) {
        const RimCell cell = c_row[tx];
        if (cell.d_q4 == 0xFFFFU) {
          s_row[tx] = black_hw;
          continue;
        }
        const uint8_t si = cell.s_idx;
        const uint32_t d_eff = (static_cast<uint32_t>(cell.d_q4) * static_cast<uint32_t>(cell.inv_k_q8)) >> 8;
        if (d_eff >= static_cast<uint32_t>(lut_d_q4[si])) {
          s_row[tx] = black_hw;
          continue;
        }
        const uint32_t u_idx = std::min<uint32_t>(255U, (d_eff * lut_inv_d_q16[si]) >> 16);
        const uint32_t fall = fall_lut[u_idx];
        if (fall == 0U) {
          s_row[tx] = black_hw;
          continue;
        }
        const uint32_t inv_u = 255U - u_idx;
        const UiColor &ce = lut_edge[si];
        const UiColor &cv = lut_veil[si];
        const uint32_t r88 = ((static_cast<uint32_t>(ce.r) * inv_u + static_cast<uint32_t>(cv.r) * u_idx) * fall) >> 8;
        const uint32_t g88 = ((static_cast<uint32_t>(ce.g) * inv_u + static_cast<uint32_t>(cv.g) * u_idx) * fall) >> 8;
        const uint32_t b88 = ((static_cast<uint32_t>(ce.b) * inv_u + static_cast<uint32_t>(cv.b) * u_idx) * fall) >> 8;
        s_row[tx] = encode_hw_rgb565_raw(dither_rgb565_fast(r88, g88, b88, b_row[tx & 3]));
      }
    };

    if (slo >= 0 && shi >= slo) {
      if (slo > 0) render_span(0, slo - 1);
      if (can_ppa) {
        fill_hw16_span(s_row + slo, shi - slo + 1, black_hw);
      }
      if (shi + 1 < kRimW) render_span(shi + 1, kRimW - 1);
    } else {
      render_span(0, kRimW - 1);
    }
  }

  // Pass 2: Hardware 2D PPA 4x/2x scale on P4, or fast integer row-major expand on S3/host
  bool used_ppa = false;
  if (can_ppa) {
    const int dst_h = cy1 - cy0 + 1;
    used_ppa = ppa_srm_scale_rgb565(fb, SCREEN_W, 0, cy0, SCREEN_W, dst_h,
                                    sprite, kRimW, kRimH,
                                    0, cy0 / kRimDiv, kRimW, dst_h / kRimDiv, true);
  }
  if (!used_ppa) {
    for (int ty = 0; ty < kRimH; ++ty) {
      const int py0 = ty * kRimDiv;
      const int py1 = py0 + kRimDiv - 1;
      if (py1 < cy0 || py0 > cy1) continue;
      const uint16_t *const s_row = sprite + static_cast<size_t>(ty) * static_cast<size_t>(kRimW);
      const int slo = skip_lo_arr[ty];
      const int shi = skip_hi_arr[ty];
      const int n_spans = (slo >= 0 && shi >= slo) ? 2 : 1;
      const int sp_x0[2] = {0, (n_spans == 2) ? (shi + 1) : 0};
      const int sp_x1[2] = {(n_spans == 2) ? (slo - 1) : (kRimW - 1), kRimW - 1};
      const int lo_y = std::max(py0, cy0);
      const int hi_y = std::min(py1, cy1);

      for (int py = lo_y; py <= hi_y; ++py) {
        uint16_t *const dst_row = (fb != nullptr) ? (fb + static_cast<size_t>(py) * SCREEN_W) : nullptr;
        for (int sp = 0; sp < n_spans; ++sp) {
          for (int tx = sp_x0[sp]; tx <= sp_x1[sp]; ++tx) {
            const uint16_t hw = s_row[tx];
            if (hw == black_hw) continue;
            const int px0 = tx * kRimDiv;
            if (dst_row != nullptr) {
              if constexpr (kRimDiv == 1) {
                dst_row[px0] = hw;
              } else if constexpr (kRimDiv == 2) {
                dst_row[px0] = hw;
                dst_row[px0 + 1] = hw;
              } else {
                dst_row[px0] = hw;
                dst_row[px0 + 1] = hw;
                dst_row[px0 + 2] = hw;
                dst_row[px0 + 3] = hw;
              }
            } else {
              const uint16_t raw = decode_hw_rgb565_raw(hw);
              const uint8_t r5 = static_cast<uint8_t>((raw >> 11) & 0x1FU);
              const uint8_t g6 = static_cast<uint8_t>((raw >> 5) & 0x3FU);
              const uint8_t b5 = static_cast<uint8_t>(raw & 0x1FU);
              const UiColor uc{static_cast<uint8_t>((r5 << 3) | (r5 >> 2)),
                               static_cast<uint8_t>((g6 << 2) | (g6 >> 4)),
                               static_cast<uint8_t>((b5 << 3) | (b5 >> 2))};
              for (int dx = 0; dx < kRimDiv; ++dx) fast_pixel(it, px0 + dx, py, uc);
            }
          }
        }
      }
    }
  }

  // Pass 3: Native-resolution va_scale-scaled specular glass-edge kiss (3-5 px outer bezel sheen)
  {
    const float kiss_f = std::fmax(3.0f, 3.6f * vc.va_scale);
    const float inv_kiss = 1.0f / kiss_f;
    const int kiss_pad = static_cast<int>(std::ceil(kiss_f)) + 2;
    const UiColor spec_raw = lerp_color(
        lerp_color(lerp_color(UiColor(196, 232, 255), UiColor(238, 252, 255), w_vad),
                   UiColor(210, 198, 255), w_think * 0.72f),
        UiColor(255, 236, 186), w_speak);
    const UiColor spec_m = map_panel_color(spec_raw);
    const float kiss_gain = std::fmin(1.0f, 0.56f + 0.36f * w_vad + 0.24f * w_think + 0.34f * w_speak);

    auto add_kiss_px = [&](uint16_t *row, int x, int y, float d) noexcept {
      const float u = 1.0f - d * inv_kiss;
      if (u <= 0.0f) return;
      const float fall = u * std::sqrt(u) * kiss_gain;
      const uint16_t fg_raw = static_cast<uint16_t>(
          ((static_cast<uint16_t>(std::min(255, static_cast<int>(static_cast<float>(spec_m.r) * fall + 0.5f))) & 0xF8U) << 8) |
          ((static_cast<uint16_t>(std::min(255, static_cast<int>(static_cast<float>(spec_m.g) * fall + 0.5f))) & 0xFCU) << 3) |
          (static_cast<uint16_t>(std::min(255, static_cast<int>(static_cast<float>(spec_m.b) * fall + 0.5f))) >> 3));
      if (fg_raw == 0U) return;
      if (row != nullptr) {
        row[x] = encode_hw_rgb565_raw(add_rgb565_raw(decode_hw_rgb565_raw(row[x]), fg_raw));
      } else {
        fast_pixel_add(it, x, y, scale_color(spec_raw, fall));
      }
    };

    for (int y = cy0; y <= cy1; ++y) {
      const float yc = static_cast<float>(y) + 0.5f;
      const float ay = std::fabs(yc - kHy);
      const float qy = ay - kBy;
      uint16_t *const row = (fb != nullptr) ? (fb + static_cast<size_t>(y) * SCREEN_W) : nullptr;
      const int xin = bezel_x_inset_for(y, SCREEN_W, SCREEN_H, LATTER_CORNER_R, kIsRound, 0);
      const int rx0 = std::max(0, xin);
      const int rx1 = std::min(SCREEN_W - 1, SCREEN_W - 1 - xin);
      if (rx0 > rx1) continue;

      const bool full_edge_row = (!kIsRound && (y < kiss_pad || y >= SCREEN_H - kiss_pad)) ||
                                 (kIsRound && (ay >= kRMax - kiss_f - 3.0f));
      if (full_edge_row) {
        for (int x = rx0; x <= rx1; ++x) {
          const float ax = std::fabs(static_cast<float>(x) + 0.5f - kHx);
          const float qx = ax - kBx;
          const float d = (qx > 0.0f && qy > 0.0f) ? (kR - std::sqrt(qx * qx + qy * qy)) : (kR - std::fmax(qx, qy));
          if (d >= 0.0f && d < kiss_f) add_kiss_px(row, x, y, d);
        }
      } else {
        int band = kiss_pad;
        if (kIsRound) {
          const float r_in = std::fmax(0.0f, kRMax - kiss_f - 1.5f);
          const float x_in = (ay < r_in) ? std::sqrt(std::fmax(0.0f, r_in * r_in - ay * ay)) : 0.0f;
          const int x_out = static_cast<int>(std::ceil(kHx - static_cast<float>(rx0)));
          band = std::max(kiss_pad, x_out - static_cast<int>(std::floor(x_in)) + 2);
        } else if (qy > 0.0f && kR > 1.0f) {
          const float r_in = std::fmax(0.0f, kR - kiss_f - 1.5f);
          const float x_in = (qy < r_in) ? std::sqrt(std::fmax(0.0f, r_in * r_in - qy * qy)) : 0.0f;
          const int x_out = static_cast<int>(std::ceil(kHx - static_cast<float>(rx0)));
          band = std::max(kiss_pad, x_out - static_cast<int>(std::floor(kBx + x_in)) + 2);
        }
        const int l_end = std::min(rx1, rx0 + band);
        const int r_start = std::max(l_end + 1, rx1 - band);
        for (int x = rx0; x <= l_end; ++x) {
          const float ax = std::fabs(static_cast<float>(x) + 0.5f - kHx);
          const float qx = ax - kBx;
          const float d = (qx > 0.0f && qy > 0.0f) ? (kR - std::sqrt(qx * qx + qy * qy)) : (kR - std::fmax(qx, qy));
          if (d >= 0.0f && d < kiss_f) add_kiss_px(row, x, y, d);
        }
        for (int x = r_start; x <= rx1; ++x) {
          const float ax = std::fabs(static_cast<float>(x) + 0.5f - kHx);
          const float qx = ax - kBx;
          const float d = (qx > 0.0f && qy > 0.0f) ? (kR - std::sqrt(qx * qx + qy * qy)) : (kR - std::fmax(qx, qy));
          if (d >= 0.0f && d < kiss_f) add_kiss_px(row, x, y, d);
        }
      }
    }
  }
}

}  // namespace latter_ui::va_detail
