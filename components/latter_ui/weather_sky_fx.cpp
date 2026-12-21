#include "weather_sky_internal.h"
#include "hal_display_lifecycle.h"
#include "ui_pages.h"
#include "ui_touch_engine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

namespace latter_ui {
using namespace latter_core;

#if defined(__GNUC__) || defined(__clang__)
#define LATTER_WX_NOINLINE __attribute__((noinline))
#else
#define LATTER_WX_NOINLINE
#endif

namespace {

enum class RainTier : uint8_t { Drizzle = 0, Normal = 1, Storm = 2, Pouring = 3 };

struct RainStreak {
  float x = 0.0f, y = 0.0f, vy = 100.0f, len = 30.0f;
  uint8_t alpha_peak = 32U;
  uint8_t depth_q8 = 64U;
  uint16_t pass_seq = 0U;
};

struct LightningFlashState {
  uint32_t next_flash_ms = 0U, flash_start_ms = 0U, flash_seq = 0U;
  bool active = false;
};

struct WeatherParticleEngine {
  static constexpr int kFarVeilCount = 56;
  static constexpr int kNearHeroCount = 64;
  static constexpr int kSnowCount = 64;
  static constexpr int kLeafCount = 10;

  bool inited = false;
  uint32_t last_step_ms = 0U, cond_hash = 0U;
  float phase_s = 0.0f;

  RainStreak far_veil[kFarVeilCount]{};
  RainStreak near_hero[kNearHeroCount]{};
  float snow_y[kSnowCount]{};
  uint16_t snow_pass[kSnowCount]{};
  float leaf_x[kLeafCount]{};
  LightningFlashState lightning{};
};

inline uint16_t decode_fb_px_mode(uint16_t raw, int endian_mode) noexcept {
  if (endian_mode == 1) return raw;
  if (endian_mode == 2) return static_cast<uint16_t>((raw >> 8) | (raw << 8));
  return decode_hw_rgb565_raw(raw);
}

inline uint16_t encode_fb_px_mode(uint16_t rgb565, int endian_mode) noexcept {
  if (endian_mode == 1) return rgb565;
  if (endian_mode == 2) return static_cast<uint16_t>((rgb565 >> 8) | (rgb565 << 8));
  return encode_hw_rgb565_raw(rgb565);
}

inline void blend_fb_px_mapped_q8(uint16_t &dst_hw, int sr5, int sg6, int sb5,
                                  int alpha_q8, int endian_mode) noexcept {
  if (alpha_q8 >= 256) {
    dst_hw = encode_fb_px_mode(static_cast<uint16_t>((sr5 << 11) | (sg6 << 5) | sb5), endian_mode);
    return;
  }
  const uint16_t dst = decode_fb_px_mode(dst_hw, endian_mode);
  const int dr = (dst >> 11) & 0x1F, dg = (dst >> 5) & 0x3F, db = dst & 0x1F;
  const int inv = 256 - alpha_q8;
  dst_hw = encode_fb_px_mode(static_cast<uint16_t>((((sr5 * alpha_q8 + dr * inv) >> 8) << 11) |
                                                   (((sg6 * alpha_q8 + dg * inv) >> 8) << 5) |
                                                   ((sb5 * alpha_q8 + db * inv) >> 8)),
                             endian_mode);
}

inline void blend_sky_pixel_q8(Rgb565Surface &it, uint16_t *fb, int x, int y,
                               UiColor fg, int alpha_q8) {
  if (alpha_q8 <= 0 || x < 0 || x >= SCREEN_W || y < clip_y0() || y > clip_y1()) return;
  if (fb == nullptr) {
    if (alpha_q8 >= 64) fast_pixel(it, x, y, scale_color(fg, static_cast<float>(alpha_q8) * (1.0f / 256.0f)));
    return;
  }
  const UiColor mfg = map_panel_color(fg);
  blend_fb_px_mapped_q8(fb[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)],
                        mfg.r >> 3, mfg.g >> 2, mfg.b >> 3, alpha_q8, active_frame_endian_mode());
}

// Floating-point sub-pixel Wu anti-aliased tapered streak rasterizer (major-Y and major-X)
// with fractional head/tail tip coverage and constant-energy 2-tap / 3-tap minor-axis AA.
inline void draw_tapered_streak_aa_q8(Rgb565Surface &it, uint16_t *fb,
                                      float tx, float ty, float hx, float hy,
                                      UiColor col_tail, UiColor col_head,
                                      int a_tail_q8, int a_head_q8,
                                      int width_q8 = 256) {
  if (a_tail_q8 <= 0 && a_head_q8 <= 0) return;
  const float adx = std::fabs(hx - tx);
  const float ady = std::fabs(hy - ty);
  const bool steep = (ady >= adx);
  float m0 = steep ? ty : tx;
  float n0 = steep ? tx : ty;
  float m1 = steep ? hy : hx;
  float n1 = steep ? hx : hy;
  if (m1 < m0) {
    std::swap(m0, m1);
    std::swap(n0, n1);
    std::swap(col_tail, col_head);
    std::swap(a_tail_q8, a_head_q8);
  }
  const float span = m1 - m0;
  if (span < 0.05f) return;

  const int y_lo = clip_y0(), y_hi = clip_y1();
  const int eff_w_q8 = std::clamp<int>(width_q8, 256, 512);
  const float pad = (eff_w_q8 > 256) ? 2.0f : 1.0f;
  const float min_y_f = (steep ? m0 : std::min(n0, n1)) - pad;
  const float max_y_f = (steep ? m1 : std::max(n0, n1)) + pad;
  const float min_x_f = (steep ? std::min(n0, n1) : m0) - pad;
  const float max_x_f = (steep ? std::max(n0, n1) : m1) + pad;
  if (max_y_f < static_cast<float>(y_lo) || min_y_f > static_cast<float>(y_hi) ||
      max_x_f < 0.0f || min_x_f > static_cast<float>(SCREEN_W - 1)) {
    return;
  }

  const int i0 = static_cast<int>(std::floor(m0));
  const int i1 = static_cast<int>(std::floor(m1));
  const int i_start = steep ? std::max(i0, y_lo) : std::max(i0, 0);
  const int i_end = steep ? std::min(i1, y_hi) : std::min(i1, SCREEN_W - 1);
  if (i_start > i_end) return;

  const float inv_span = 1.0f / span;
  const float slope = (n1 - n0) * inv_span;
  const float d_start = static_cast<float>(i_start) + 0.5f - m0;
  const float t_start = std::clamp(d_start * inv_span, 0.0f, 1.0f);
  const float n_start = n0 + d_start * slope;

  int32_t minor_fp = static_cast<int32_t>(std::lround(n_start * 65536.0f));
  const int32_t d_minor_fp = static_cast<int32_t>(std::lround(slope * 65536.0f));
  int32_t a_fp = static_cast<int32_t>(std::lround(
      (static_cast<float>(a_tail_q8) + static_cast<float>(a_head_q8 - a_tail_q8) * t_start) * 65536.0f));
  const int32_t da_fp = static_cast<int32_t>(std::lround(
      static_cast<float>(a_head_q8 - a_tail_q8) * inv_span * 65536.0f));

  const bool same_col = (col_tail == col_head);
  const UiColor m_tail = map_panel_color(col_tail);
  const UiColor m_head = same_col ? m_tail : map_panel_color(col_head);
  int32_t r_fp = static_cast<int32_t>(std::lround(
      (static_cast<float>(m_tail.r) + static_cast<float>(static_cast<int>(m_head.r) - m_tail.r) * t_start) * 65536.0f));
  int32_t g_fp = static_cast<int32_t>(std::lround(
      (static_cast<float>(m_tail.g) + static_cast<float>(static_cast<int>(m_head.g) - m_tail.g) * t_start) * 65536.0f));
  int32_t b_fp = static_cast<int32_t>(std::lround(
      (static_cast<float>(m_tail.b) + static_cast<float>(static_cast<int>(m_head.b) - m_tail.b) * t_start) * 65536.0f));
  const int32_t dr_fp = same_col ? 0 : static_cast<int32_t>(std::lround(static_cast<float>(static_cast<int>(m_head.r) - m_tail.r) * inv_span * 65536.0f));
  const int32_t dg_fp = same_col ? 0 : static_cast<int32_t>(std::lround(static_cast<float>(static_cast<int>(m_head.g) - m_tail.g) * inv_span * 65536.0f));
  const int32_t db_fp = same_col ? 0 : static_cast<int32_t>(std::lround(static_cast<float>(static_cast<int>(m_head.b) - m_tail.b) * inv_span * 65536.0f));

  const int cov_first_q8 = (i0 == i1)
      ? std::clamp<int>(static_cast<int>((m1 - m0) * 256.0f + 0.5f), 0, 256)
      : std::clamp<int>(256 - static_cast<int>((m0 - static_cast<float>(i0)) * 256.0f), 0, 256);
  const int cov_last_q8 = std::clamp<int>(static_cast<int>((m1 - static_cast<float>(i1)) * 256.0f + 0.5f), 0, 256);
  const int half_span_q8 = (eff_w_q8 + 256) >> 1;
  const bool three_tap = (eff_w_q8 > 256);

  if (fb != nullptr) {
    const int endian_mode = active_frame_endian_mode();
    const int sr5_c = m_head.r >> 3;
    const int sg6_c = m_head.g >> 2;
    const int sb5_c = m_head.b >> 3;
#if !LATTER_ROUND_DISPLAY && (LATTER_CORNER_R == 0)
    const bool fast_steep_inside =
        steep && (min_x_f >= 1.0f) && (max_x_f <= static_cast<float>(SCREEN_W - 2));
#else
    static constexpr int kSkyInset = LATTER_ROUND_DISPLAY ? 5 : 0;
    const bool fast_steep_inside = false;
#endif
    auto plot_fb = [&](int px, int py, int sr5, int sg6, int sb5, int tap_a) {
      if (tap_a <= 1) return;
      if (py < y_lo || py > y_hi) return;
#if !LATTER_ROUND_DISPLAY && (LATTER_CORNER_R == 0)
      if (static_cast<unsigned>(px) >= static_cast<unsigned>(SCREEN_W)) return;
#else
      if (!is_inside_bezel(px, py, kSkyInset)) return;
#endif
      blend_fb_px_mapped_q8(fb[static_cast<size_t>(py) * SCREEN_W + static_cast<size_t>(px)],
                            sr5, sg6, sb5, tap_a, endian_mode);
    };

    for (int i = i_start; i <= i_end; ++i) {
      int a_step = std::clamp<int>(static_cast<int>(a_fp >> 16), 0, 256);
      if (i == i0) a_step = (a_step * cov_first_q8) >> 8;
      else if (i == i1) a_step = (a_step * cov_last_q8) >> 8;
      if (a_step > 1) {
        const int sr5 = same_col ? sr5_c : std::clamp<int>(static_cast<int>(r_fp >> 19), 0, 31);
        const int sg6 = same_col ? sg6_c : std::clamp<int>(static_cast<int>(g_fp >> 18), 0, 63);
        const int sb5 = same_col ? sb5_c : std::clamp<int>(static_cast<int>(b_fp >> 19), 0, 31);
        if (!three_tap) {
          const int p0 = static_cast<int>(minor_fp >> 16);
          const int w1 = static_cast<int>((minor_fp >> 8) & 0xFF);
          const int w0 = 256 - w1;
          const int a0 = (a_step * w0) >> 8;
          const int a1 = (a_step * w1) >> 8;
          if (fast_steep_inside) {
            uint16_t *const dst_row = fb + static_cast<size_t>(i) * static_cast<size_t>(SCREEN_W);
            if (a0 > 1) blend_fb_px_mapped_q8(dst_row[p0], sr5, sg6, sb5, a0, endian_mode);
            if (a1 > 1) blend_fb_px_mapped_q8(dst_row[p0 + 1], sr5, sg6, sb5, a1, endian_mode);
          } else if (steep) {
            plot_fb(p0, i, sr5, sg6, sb5, a0);
            plot_fb(p0 + 1, i, sr5, sg6, sb5, a1);
          } else {
            plot_fb(i, p0, sr5, sg6, sb5, a0);
            plot_fb(i, p0 + 1, sr5, sg6, sb5, a1);
          }
        } else {
          const int pc = static_cast<int>((minor_fp + 0x8000) >> 16);
          const int off_q8 = static_cast<int>((minor_fp - (static_cast<int32_t>(pc) << 16)) >> 8);
          if (fast_steep_inside) {
            uint16_t *const dst_row = fb + static_cast<size_t>(i) * static_cast<size_t>(SCREEN_W);
            for (int k = -1; k <= 1; ++k) {
              const int cov = std::clamp<int>(half_span_q8 - std::abs((k << 8) - off_q8), 0, 256);
              const int tap_a = (a_step * cov) >> 8;
              if (tap_a > 1) blend_fb_px_mapped_q8(dst_row[pc + k], sr5, sg6, sb5, tap_a, endian_mode);
            }
          } else {
            for (int k = -1; k <= 1; ++k) {
              const int cov = std::clamp<int>(half_span_q8 - std::abs((k << 8) - off_q8), 0, 256);
              const int tap_a = (a_step * cov) >> 8;
              if (steep) plot_fb(pc + k, i, sr5, sg6, sb5, tap_a);
              else plot_fb(i, pc + k, sr5, sg6, sb5, tap_a);
            }
          }
        }
      }
      minor_fp += d_minor_fp;
      a_fp += da_fp;
      if (!same_col) { r_fp += dr_fp; g_fp += dg_fp; b_fp += db_fp; }
    }
    return;
  }

  static constexpr int kSkyInsetFb = LATTER_ROUND_DISPLAY ? 5 : 0;
  for (int i = i_start; i <= i_end; ++i) {
    int a_step = std::clamp<int>(static_cast<int>(a_fp >> 16), 0, 256);
    if (i == i0) a_step = (a_step * cov_first_q8) >> 8;
    else if (i == i1) a_step = (a_step * cov_last_q8) >> 8;
    if (a_step > 1) {
      const UiColor c = same_col ? col_head
                                 : UiColor(static_cast<uint8_t>(std::clamp<int>(static_cast<int>(r_fp >> 16), 0, 255)),
                                           static_cast<uint8_t>(std::clamp<int>(static_cast<int>(g_fp >> 16), 0, 255)),
                                           static_cast<uint8_t>(std::clamp<int>(static_cast<int>(b_fp >> 16), 0, 255)));
      const int p0 = static_cast<int>(minor_fp >> 16);
      const int w1 = static_cast<int>((minor_fp >> 8) & 0xFF);
      const int w0 = 256 - w1;
      const int px0 = steep ? p0 : i;
      const int py0 = steep ? i : p0;
      const int px1 = steep ? (p0 + 1) : i;
      const int py1 = steep ? i : (p0 + 1);
      if (is_inside_bezel(px0, py0, kSkyInsetFb)) blend_sky_pixel_q8(it, nullptr, px0, py0, c, (a_step * w0) >> 8);
      if (is_inside_bezel(px1, py1, kSkyInsetFb)) blend_sky_pixel_q8(it, nullptr, px1, py1, c, (a_step * w1) >> 8);
    }
    minor_fp += d_minor_fp;
    a_fp += da_fp;
    if (!same_col) { r_fp += dr_fp; g_fp += dg_fp; b_fp += db_fp; }
  }
}

inline void draw_tapered_streak_q8(Rgb565Surface &it, uint16_t *fb,
                                   int tx, int ty, int hx, int hy,
                                   UiColor col_tail, UiColor col_head,
                                   int a_tail_q8, int a_head_q8) {
  const int steps = std::max(std::abs(hx - tx), std::abs(hy - ty));
  if (steps <= 0 || (a_tail_q8 <= 0 && a_head_q8 <= 0)) return;
  const int y_lo = clip_y0(), y_hi = clip_y1();
  if (std::max(ty, hy) < y_lo || std::min(ty, hy) > y_hi) return;

  const int32_t dx_fp = ((hx - tx) << 16) / steps, dy_fp = ((hy - ty) << 16) / steps;
  const int32_t da_fp = ((a_head_q8 - a_tail_q8) << 16) / steps;
  const bool same_col = (col_tail == col_head);
  const UiColor m_tail = map_panel_color(col_tail);
  const UiColor m_head = same_col ? m_tail : map_panel_color(col_head);
  const int32_t dr_fp = same_col ? 0 : (((static_cast<int>(m_head.r) - m_tail.r) << 16) / steps);
  const int32_t dg_fp = same_col ? 0 : (((static_cast<int>(m_head.g) - m_tail.g) << 16) / steps);
  const int32_t db_fp = same_col ? 0 : (((static_cast<int>(m_head.b) - m_tail.b) << 16) / steps);

  int32_t x_fp = (tx << 16) + 0x8000, y_fp = (ty << 16) + 0x8000, a_fp = (a_tail_q8 << 16) + 0x8000;
  int32_t r_fp = (static_cast<int>(m_tail.r) << 16) + 0x8000;
  int32_t g_fp = (static_cast<int>(m_tail.g) << 16) + 0x8000;
  int32_t b_fp = (static_cast<int>(m_tail.b) << 16) + 0x8000;

  if (fb != nullptr) {
    const int endian_mode = active_frame_endian_mode();
    const int sr5_c = m_head.r >> 3;
    const int sg6_c = m_head.g >> 2;
    const int sb5_c = m_head.b >> 3;
#if !LATTER_ROUND_DISPLAY && (LATTER_CORNER_R == 0)
    const bool fully_inside = (a_tail_q8 > 0 && a_head_q8 > 0 &&
                               std::min(tx, hx) >= 0 && std::max(tx, hx) < SCREEN_W &&
                               std::min(ty, hy) >= y_lo && std::max(ty, hy) <= y_hi);
    if (fully_inside) {
      for (int s = 0; s <= steps; s++) {
        const int py = y_fp >> 16, px = x_fp >> 16, a_q8 = a_fp >> 16;
        const int sr5 = same_col ? sr5_c : ((r_fp >> 19) & 0x1F);
        const int sg6 = same_col ? sg6_c : ((g_fp >> 18) & 0x3F);
        const int sb5 = same_col ? sb5_c : ((b_fp >> 19) & 0x1F);
        blend_fb_px_mapped_q8(fb[static_cast<size_t>(py) * SCREEN_W + static_cast<size_t>(px)],
                              sr5, sg6, sb5, a_q8, endian_mode);
        x_fp += dx_fp; y_fp += dy_fp; a_fp += da_fp;
        if (!same_col) { r_fp += dr_fp; g_fp += dg_fp; b_fp += db_fp; }
      }
      return;
    }
    for (int s = 0; s <= steps; s++) {
      const int py = y_fp >> 16, px = x_fp >> 16, a_q8 = a_fp >> 16;
      if (a_q8 > 0 && py >= y_lo && py <= y_hi && static_cast<unsigned>(px) < static_cast<unsigned>(SCREEN_W)) {
        const int sr5 = same_col ? sr5_c : ((r_fp >> 19) & 0x1F);
        const int sg6 = same_col ? sg6_c : ((g_fp >> 18) & 0x3F);
        const int sb5 = same_col ? sb5_c : ((b_fp >> 19) & 0x1F);
        blend_fb_px_mapped_q8(fb[static_cast<size_t>(py) * SCREEN_W + static_cast<size_t>(px)],
                              sr5, sg6, sb5, a_q8, endian_mode);
      }
      x_fp += dx_fp; y_fp += dy_fp; a_fp += da_fp;
      if (!same_col) { r_fp += dr_fp; g_fp += dg_fp; b_fp += db_fp; }
    }
#else
    static constexpr int kSkyInset = LATTER_ROUND_DISPLAY ? 5 : 0;
    for (int s = 0; s <= steps; s++) {
      const int py = y_fp >> 16, px = x_fp >> 16, a_q8 = a_fp >> 16;
      if (a_q8 > 0 && py >= y_lo && py <= y_hi && is_inside_bezel(px, py, kSkyInset)) {
        const int sr5 = same_col ? sr5_c : ((r_fp >> 19) & 0x1F);
        const int sg6 = same_col ? sg6_c : ((g_fp >> 18) & 0x3F);
        const int sb5 = same_col ? sb5_c : ((b_fp >> 19) & 0x1F);
        blend_fb_px_mapped_q8(fb[static_cast<size_t>(py) * SCREEN_W + static_cast<size_t>(px)],
                              sr5, sg6, sb5, a_q8, endian_mode);
      }
      x_fp += dx_fp; y_fp += dy_fp; a_fp += da_fp;
      if (!same_col) { r_fp += dr_fp; g_fp += dg_fp; b_fp += db_fp; }
    }
#endif
    return;
  }

  static constexpr int kSkyInsetFb = LATTER_ROUND_DISPLAY ? 5 : 0;
  for (int s = 0; s <= steps; s++) {
    const int py = y_fp >> 16, px = x_fp >> 16, a_q8 = a_fp >> 16;
    if (a_q8 > 0 && py >= y_lo && py <= y_hi && is_inside_bezel(px, py, kSkyInsetFb)) {
      const UiColor c = same_col ? col_head
                                 : UiColor(static_cast<uint8_t>(r_fp >> 16),
                                           static_cast<uint8_t>(g_fp >> 16),
                                           static_cast<uint8_t>(b_fp >> 16));
      blend_sky_pixel_q8(it, nullptr, px, py, c, a_q8);
    }
    x_fp += dx_fp; y_fp += dy_fp; a_fp += da_fp;
    if (!same_col) { r_fp += dr_fp; g_fp += dg_fp; b_fp += db_fp; }
  }
}


struct WeatherCondFlags {
  bool is_fog_mist = false;
  bool is_windy = false;
  bool is_clear_day = false;
  bool is_partly = false;
  bool is_storm = false;
  bool is_pouring_precip = false;
  bool is_rain_precip = false;
  bool is_snow_precip = false;
  bool is_hail_precip = false;
  bool is_overcast_canopy = false;
  bool is_clear_sky_night = false;
  bool is_starry_night = false;
};

void lunar_disc_cache_drop() noexcept;
bool compute_night_star_pos(int idx, int cx, int cy, int cel_cx, int cel_cy, bool show_celestial,
                            int &out_sx, int &out_sy) noexcept;
void render_night_starfield_dome(Rgb565Surface &it, int cx, int cy, int cel_cx, int cel_cy, bool show_celestial);
void render_atmospheric_sun_base(Rgb565Surface &it, int cel_cx, int cel_cy, bool is_fog_mist, bool is_partly);
void render_lunar_fog_veil(Rgb565Surface &it, int moon_cx, int moon_cy, int moon_r);
void render_sun_crepuscular_rays(Rgb565Surface &it, uint16_t *fb, int cel_cx, int cel_cy,
                                 float phase_s, bool calm_cap);
struct CloudSpritePlacement {
  int16_t x = 0;
  int16_t y = 0;
  int16_t cw = 0;
  int16_t ch = 0;
  uint8_t sprite_idx = 0U;
  uint8_t depth_q8 = 255U;
  uint16_t opacity_q8 = 0U;
  bool flip_x = false;
};

struct CloudFramePlan {
  CloudSpritePlacement cirrus[3]{};
  CloudSpritePlacement cumulus[5]{};
  uint8_t cirrus_n = 0U;
  uint8_t cumulus_n = 0U;
  int16_t max_y1 = -1;
  uint32_t pose_hash = 0U;

  bool has_any() const noexcept { return cirrus_n > 0U || cumulus_n > 0U; }
};

void compute_active_cloud_layout(const WeatherCondFlags &f, bool is_night,
                                 double phase_s, float par_x, float par_y,
                                 CloudFramePlan &out) noexcept;
void render_volumetric_clouds_plan(Rgb565Surface &it, uint16_t *fb, const WeatherCondFlags &f,
                                   bool is_night, float storm_cloud_glow,
                                   const CloudFramePlan &plan);
void render_fog_strata_fx(Rgb565Surface &it, uint16_t *fb, bool is_night,
                          float phase_s, float par_x, float par_y);
void render_night_shooting_star(Rgb565Surface &it, uint16_t *fb, uint32_t now_ms);
bool is_night_meteor_active(uint32_t now_ms);

RainTier classify_rain_tier(std::string_view cond, bool is_storm) noexcept;
void init_rain_streaks(WeatherParticleEngine &eng, RainTier tier);
void render_rain_layers_fx(Rgb565Surface &it, uint16_t *fb, bool is_night, RainTier tier,
                           float dt_s, float precip_alpha, float par_x, float par_y,
                           WeatherParticleEngine &eng);
bool step_storm_lightning_envelope(uint32_t now_ms, float precip_alpha, LightningFlashState &lt,
                                   float &out_env, int &out_sheet_q8, float &out_cloud_glow) noexcept;
void render_storm_lightning_bolts(Rgb565Surface &it, uint16_t *fb,
                                  uint32_t now_ms, float env, const LightningFlashState &lt);
void render_wind_gusts_and_leaves(Rgb565Surface &it, uint16_t *fb, int cy, bool is_night,
                                  float dt_s, float precip_alpha, float par_x, float par_y,
                                  WeatherParticleEngine &eng);
void render_snowfall_fx(Rgb565Surface &it, uint16_t *fb, bool is_night,
                        float dt_s, float precip_alpha, float par_x, float par_y,
                        WeatherParticleEngine &eng);
void render_hail_sleet_fx(Rgb565Surface &it, uint16_t *fb, bool is_night,
                          float phase_s, float precip_alpha, float par_x, float par_y);

// The shaded lunar disc depends only on its radius and the moon phase: the albedo LUT, limb
// darkening and terminator penumbra are independent of position, theme and wall-clock time.
static constexpr int LUNAR_PHASE_BUCKETS = 2048;

int lunar_phase_bucket(double cycle) {
  const double c = cycle - std::floor(cycle);
  return static_cast<int>(std::lround(c * LUNAR_PHASE_BUCKETS)) % LUNAR_PHASE_BUCKETS;
}

struct LunarShade {
  int r;
  float r_f;
  float r_sq;
  float inv_r;
  float sun_x;
  float sun_z;
  float term_w;
  float inv_term_w;
  float lit_scale;

  LunarShade(int moon_r, double cycle) : r(moon_r) {
    r_f = static_cast<float>(moon_r);
    r_sq = r_f * r_f;
    inv_r = (moon_r > 0) ? (1.0f / r_f) : 1.0f;
    const float angle = static_cast<float>(cycle * 2.0 * 3.1415926535);
    sun_x = fast_sin(angle);
    sun_z = -fast_cos(angle);
    term_w = (moon_r < 40) ? 0.18f : 0.13f;
    inv_term_w = 1.0f / term_w;
    const float illum_frac = 0.5f * (1.0f + sun_z);
    if (illum_frac <= 0.015f) {
      lit_scale = 0.0f;
    } else if (illum_frac >= 0.040f) {
      lit_scale = 1.0f;
    } else {
      const float u = (illum_frac - 0.015f) * (1.0f / 0.025f);
      lit_scale = u * u * (3.0f - 2.0f * u);
    }
  }
};

inline float fast_sqrtf_lunar(float x) noexcept {
  if (x <= 0.0f) return 0.0f;
  uint32_t i = 0U;
  std::memcpy(&i, &x, sizeof(i));
  i = 0x5f375a86U - (i >> 1);
  float y = 0.0f;
  std::memcpy(&y, &i, sizeof(y));
  const float half_x = 0.5f * x;
  y = y * (1.5f - half_x * y * y);
  y = y * (1.5f - half_x * y * y);
  return x * y;
}

inline uint32_t clamp_u8_f(float v) noexcept {
  if (v <= 0.0f) return 0U;
  if (v >= 255.0f) return 255U;
  return static_cast<uint32_t>(v);
}

int lunar_aa_half_span(int moon_r, int my) {
  const float r_aa = static_cast<float>(moon_r) + 0.45f;
  const float d2 = r_aa * r_aa - static_cast<float>(my * my);
  if (d2 <= 0.0f) return 0;
  const int w = static_cast<int>(std::floor(std::sqrt(d2)));
  return (w > moon_r) ? moon_r : w;
}

void shade_lunar_row(uint16_t *row, const LunarShade &sh, int my, int w_line) {
  const int moon_r = sh.r;
  const int my_sq_i = my * my;
  const int r_sq_i = moon_r * moon_r;
  const int two_r = 2 * std::max(1, moon_r);
  // Use 64-bit numerator so moon_r >= 130 (large square/tablet panels) never overflows uint32_t (D-129).
  const uint32_t ty_fp = static_cast<uint32_t>(
      (static_cast<uint64_t>(my + moon_r) * (255ULL << 16)) / static_cast<uint64_t>(two_r));
  const int ty0 = std::min<int>(255, static_cast<int>(ty_fp >> 16));
  const int ty1 = std::min<int>(255, ty0 + 1);
  const uint32_t fy = (ty_fp >> 12) & 0x0FU;
  const uint8_t *const tex_row0 = kLunarAlbedo256[ty0];
  const uint8_t *const tex_row1 = kLunarAlbedo256[ty1];
  const float r_outer = sh.r_f + 0.45f;
  const float r_outer_sq = r_outer * r_outer;
  const float sun_x_inv = sh.sun_x * sh.inv_r;
  const float sun_z_inv = sh.sun_z * sh.inv_r;
  const bool has_lit = (sh.lit_scale > 0.0f);
  const bool full_lit = (sh.lit_scale >= 1.0f);
  // Hoist 255 / (2 * moon_r) to 16.16 fixed point for zero-division Q4 bilinear lookup (D-108 / D-129).
  const uint32_t tx_step_fp =
      ((255U << 16) + static_cast<uint32_t>(two_r) - 1U) / static_cast<uint32_t>(two_r);
  uint32_t tx_fp = static_cast<uint32_t>(moon_r - w_line) * tx_step_fp;

  for (int mx = -w_line; mx <= w_line; mx++) {
    const int r2_i = mx * mx + my_sq_i;
    if (r2_i >= r_sq_i && static_cast<float>(r2_i) >= r_outer_sq) {
      row[mx + w_line] = 0;
      tx_fp += tx_step_fp;
      continue;
    }

    const int tx0 = std::min<int>(255, static_cast<int>(tx_fp >> 16));
    const int tx1 = std::min<int>(255, tx0 + 1);
    const uint32_t fx = (tx_fp >> 12) & 0x0FU;
    const uint32_t top_b = static_cast<uint32_t>(tex_row0[tx0]) * (16U - fx) +
                           static_cast<uint32_t>(tex_row0[tx1]) * fx;
    const uint32_t bot_b = static_cast<uint32_t>(tex_row1[tx0]) * (16U - fx) +
                           static_cast<uint32_t>(tex_row1[tx1]) * fx;
    const uint8_t tex_u8 = static_cast<uint8_t>((top_b * (16U - fy) + bot_b * fy + 128U) >> 8);
    tx_fp += tx_step_fp;

    const float mz = (r2_i < r_sq_i) ? fast_sqrtf_lunar(static_cast<float>(r_sq_i - r2_i)) : 0.0f;
    const float nz = mz * sh.inv_r;

    float shadow = 0.0f;
    if (has_lit) {
      const float ndotl = static_cast<float>(mx) * sun_x_inv + mz * sun_z_inv;
      if (ndotl >= sh.term_w) {
        shadow = sh.lit_scale;
      } else if (ndotl > 0.0f) {
        const float t = ndotl * sh.inv_term_w;
        shadow = (t * t * (3.0f - 2.0f * t)) * sh.lit_scale;
      }
    }

    uint32_t cr = 0U, cg = 0U, cb = 0U;
    if (shadow <= 0.0f) {
      const float earthshine_limb = 0.62f + 0.38f * nz;
      const float dark_lum = (6.0f + static_cast<float>(tex_u8) * 0.115f) * earthshine_limb;
      cr = clamp_u8_f(dark_lum * 0.82f);
      cg = clamp_u8_f(dark_lum * 0.90f);
      cb = clamp_u8_f(dark_lum * 1.12f);
    } else if (full_lit && shadow >= 1.0f) {
      const float base_lum = static_cast<float>(tex_u8) * (0.84f + 0.16f * nz);
      cr = clamp_u8_f(base_lum);
      cg = clamp_u8_f(base_lum * 0.98f);
      cb = clamp_u8_f(base_lum * 0.94f);
    } else {
      const float base_lum = static_cast<float>(tex_u8) * (0.84f + 0.16f * nz);
      const float earthshine_limb = 0.62f + 0.38f * nz;
      const float dark_lum = (6.0f + static_cast<float>(tex_u8) * 0.115f) * earthshine_limb;
      const float drk_r = dark_lum * 0.82f;
      const float drk_g = dark_lum * 0.90f;
      const float drk_b = dark_lum * 1.12f;
      cr = clamp_u8_f(drk_r + (base_lum - drk_r) * shadow);
      cg = clamp_u8_f(drk_g + (base_lum * 0.98f - drk_g) * shadow);
      cb = clamp_u8_f(drk_b + (base_lum * 0.94f - drk_b) * shadow);
    }
    row[mx + w_line] = static_cast<uint16_t>(((cr & 0xF8U) << 8) | ((cg & 0xFCU) << 3) | (cb >> 3));
  }
}

struct LunarDiscTile {
  uint16_t *px = nullptr;
  size_t cap_px = 0;
  int r = -1;
  int bucket = -1;
  uint32_t last_use = 0;
};

struct LunarDiscCacheState {
  LunarDiscTile tiles[2]{};
  uint16_t *scratch = nullptr;
  int scratch_w = 0;
  uint32_t use_seq = 0;
};

LunarDiscCacheState &lunar_cache_state() noexcept {
  static LunarDiscCacheState st{};
  return st;
}

LunarDiscTile *lunar_tile_acquire(int r, int bucket, bool &needs_shade) {
  auto &st = lunar_cache_state();
  ++st.use_seq;
  needs_shade = false;
  for (auto &t : st.tiles) {
    if (t.px != nullptr && t.r == r && t.bucket == bucket) {
      t.last_use = st.use_seq;
      return &t;
    }
  }
  LunarDiscTile *victim = &st.tiles[0];
  bool same_r = false;
  for (auto &t : st.tiles) {
    if (t.px != nullptr && t.r == r) {
      victim = &t;
      same_r = true;
      break;
    }
  }
  if (!same_r && st.tiles[1].last_use < st.tiles[0].last_use) victim = &st.tiles[1];

  const size_t dia = static_cast<size_t>(2 * r + 1);
  const size_t need = dia * dia;
  if (victim->cap_px < need) {
    if (victim->px != nullptr) ui_psram_free(victim->px);
    victim->px = static_cast<uint16_t *>(ui_psram_malloc(need * sizeof(uint16_t)));
    victim->cap_px = (victim->px != nullptr) ? need : 0;
    if (victim->px == nullptr) {
      victim->r = -1;
      victim->bucket = -1;
      return nullptr;
    }
  }
  victim->r = r;
  victim->bucket = bucket;
  victim->last_use = st.use_seq;
  needs_shade = true;
  return victim;
}

uint32_t &night_meteor_epoch_ms() {
  static uint32_t ep = 0;
  return ep;
}

uint32_t &night_meteor_last_seen_ms() {
  static uint32_t ls = 0;
  return ls;
}


void lunar_disc_cache_drop() noexcept {
  auto &st = lunar_cache_state();
  for (auto &t : st.tiles) {
    if (t.px != nullptr) {
      ui_psram_free(t.px);
      t.px = nullptr;
    }
    t.cap_px = 0;
    t.r = -1;
    t.bucket = -1;
    t.last_use = 0;
  }
  if (st.scratch != nullptr) {
    ui_psram_free(st.scratch);
    st.scratch = nullptr;
  }
  st.scratch_w = 0;
  st.use_seq = 0;
}


}  // namespace

LATTER_WX_NOINLINE void render_lunar_halo(Rgb565Surface &it, int moon_cx, int moon_cy,
                                          int moon_r, bool is_fog_mist, double moon_cycle) {
  if (moon_r <= 0) return;
  uint16_t *fb = active_frame_buf16();

  // Phase-coupled atmospheric scattering: New Moon casts only a whisper-soft limb breath,
  // scaling smoothly up to full silver-blue corona at Full Moon.
  const float cyc_f = static_cast<float>(moon_cycle - std::floor(moon_cycle));
  const float illum = std::clamp(0.5f * (1.0f - std::cos(cyc_f * 2.0f * PI_F)), 0.0f, 1.0f);
  const float phase_a = 0.16f + 0.84f * std::pow(illum, 0.72f);
  const float phase_reach = 0.48f + 0.52f * std::sqrt(illum);

  // Keep sky Moons at ~2.6x corona while capping large Weather -> Moon hero halos to a refined limb aura
  const int base_raw_reach = std::max<int>(18, (moon_r * (is_fog_mist ? 22 : 16)) / 10);
  const int base_max_reach = std::max<int>(44, (SCREEN_MIN_DIM * (is_fog_mist ? 16 : 12)) / 100);
  const int base_reach = std::min<int>(base_raw_reach, base_max_reach);
  const int halo_reach = std::max<int>(10, static_cast<int>(std::lround(static_cast<float>(base_reach) * phase_reach)));
  const int r_halo = moon_r + halo_reach;
  // Tuck 2 px under the antialiased lunar limb and skip the opaque disc interior completely
  const int r_in = std::max<int>(0, moon_r - 2);
  const int r_in2 = r_in * r_in;
  const int r_out2 = r_halo * r_halo;
  const uint32_t span_d2 = std::max<uint32_t>(1U, static_cast<uint32_t>(r_out2 - r_in2));
  const uint32_t inv_span_q20 = static_cast<uint32_t>((127ULL << 20) / span_d2);

  // 128-entry squared-distance LUT (512 B stack): single continuous C-infinity falloff, zero float in pixel loop
  struct LunarHaloLut {
    uint8_t r5;
    uint8_t g6;
    uint8_t b5;
    uint8_t a_q8;
  };
  LunarHaloLut lut[128];
  const UiColor c_inner(214, 234, 255);
  const UiColor c_outer(132, 174, 232);
  const float peak_a = (is_fog_mist ? 108.0f : 78.0f) * phase_a;
  const float r_in2_f = static_cast<float>(r_in2);
  const float span_d2_f = static_cast<float>(span_d2);
  const float moon_r_f = static_cast<float>(moon_r);
  const float inv_reach_f = 1.0f / static_cast<float>(std::max<int>(1, halo_reach));
  for (int i = 0; i < 127; ++i) {
    const float d2_f = r_in2_f + (static_cast<float>(i) * (1.0f / 127.0f)) * span_d2_f;
    const float dist_f = std::sqrt(d2_f);
    const float u = std::clamp((dist_f - moon_r_f) * inv_reach_f, 0.0f, 1.0f);
    const float g = std::exp(-u * u * 4.2f) * (1.0f - u);
    const UiColor mc = map_panel_color(lerp_color(c_outer, c_inner, g));
    lut[i] = {
        static_cast<uint8_t>(mc.r >> 3),
        static_cast<uint8_t>(mc.g >> 2),
        static_cast<uint8_t>(mc.b >> 3),
        static_cast<uint8_t>(std::clamp<int>(static_cast<int>(peak_a * g + 0.5f), 0, 255)),
    };
  }
  lut[127] = {0U, 0U, 0U, 0U};

  // 4x4 ordered Bayer thresholds (0..240 in Q8) applied directly to RGB565 blend channels to eliminate rings
  static constexpr uint8_t kBayer4x4_q8[16] = {
        0U, 128U,  32U, 160U,
      192U,  64U, 224U,  96U,
       48U, 176U,  16U, 144U,
      240U, 112U, 208U,  80U,
  };

#if LATTER_ROUND_DISPLAY
  // Smooth integer quadratic bezel-edge feather so corner Moons fade to 0 before touching curved glass
  const int bezel_cut_r = std::max(1, SCREEN_MIN_R - 8);
  const int feather_w = std::max(14, dp_px(22));
  const int r_feather_in = std::max(1, bezel_cut_r - feather_w);
  const int r_cut2 = bezel_cut_r * bezel_cut_r;
  const int r_fin2 = r_feather_in * r_feather_in;
  const uint32_t f_span2 = std::max<uint32_t>(1U, static_cast<uint32_t>(r_cut2 - r_fin2));
#else
  const int edge_f = std::max(8, dp_px(12));
#endif

  const int y_lo = std::max<int>(clip_y0(), moon_cy - r_halo);
  const int y_hi = std::min<int>(clip_y1(), moon_cy + r_halo);
  for (int py = y_lo; py <= y_hi; ++py) {
    const int dy = py - moon_cy;
    const int hw = chord_half_span_int(r_halo, dy);
    int row_x0 = std::max<int>(0, moon_cx - hw);
    int row_x1 = std::min<int>(SCREEN_W - 1, moon_cx + hw);
#if LATTER_ROUND_DISPLAY
    const int b_hw = circle_half_span(py, 8);
    if (b_hw <= 0) continue;
    row_x0 = std::max<int>(row_x0, SCREEN_CX - b_hw);
    row_x1 = std::min<int>(row_x1, SCREEN_CX + b_hw);
    const int sy_c = py - SCREEN_CY;
    const int sy_c2 = sy_c * sy_c;
#else
    const int edge_y = std::min(py, SCREEN_H - 1 - py);
    if (edge_y <= 0) continue;
#endif
    if (row_x0 > row_x1) continue;

    const int dy2 = dy * dy;
    const int by_idx = (py & 3) << 2;
    uint16_t *dst_row = (fb != nullptr) ? (fb + static_cast<size_t>(py) * static_cast<size_t>(SCREEN_W)) : nullptr;

    auto feather_alpha = [&](int px, int a) -> int {
#if LATTER_ROUND_DISPLAY
      const int sx_c = px - SCREEN_CX;
      const int sr2 = sx_c * sx_c + sy_c2;
      if (sr2 >= r_cut2) return 0;
      if (sr2 > r_fin2) {
        const int f_q8 = static_cast<int>((static_cast<uint32_t>(r_cut2 - sr2) << 8) / f_span2);
        a = (a * ((f_q8 * f_q8) >> 8)) >> 8;
      }
#else
      const int edge_d = std::min({px, SCREEN_W - 1 - px, edge_y});
      if (edge_d <= 0) return 0;
      if (edge_d < edge_f) {
        const int f_q8 = (edge_d << 8) / edge_f;
        a = (a * ((f_q8 * f_q8) >> 8)) >> 8;
      }
#endif
      return a;
    };

    auto draw_span = [&](int sx0, int sx1) {
      if (sx0 > sx1) return;
      if (dst_row != nullptr) {
        for (int px = sx0; px <= sx1; ++px) {
          const int dx = px - moon_cx;
          const int d2 = dx * dx + dy2;
          if (d2 >= r_out2) continue;
          const uint32_t li = (d2 <= r_in2)
              ? 0U
              : std::min<uint32_t>(127U, (static_cast<uint32_t>(d2 - r_in2) * inv_span_q20) >> 20);
          const LunarHaloLut e = lut[li];
          if (e.a_q8 == 0U) continue;
          const int a = feather_alpha(px, static_cast<int>(e.a_q8));
          if (a <= 0) continue;
          const uint16_t dst = decode_hw_rgb565_raw(dst_row[px]);
          const int dr = (dst >> 11) & 0x1F;
          const int dg = (dst >> 5) & 0x3F;
          const int db = dst & 0x1F;
          const int inv = 256 - a;
          const int dth = static_cast<int>(kBayer4x4_q8[by_idx | (px & 3)]);
          const int r5 = (static_cast<int>(e.r5) * a + dr * inv + dth) >> 8;
          const int g6 = (static_cast<int>(e.g6) * a + dg * inv + dth) >> 8;
          const int b5 = (static_cast<int>(e.b5) * a + db * inv + dth) >> 8;
          dst_row[px] = encode_hw_rgb565_raw(static_cast<uint16_t>((r5 << 11) | (g6 << 5) | b5));
        }
      } else {
        for (int px = sx0; px <= sx1; ++px) {
          const int dx = px - moon_cx;
          const int d2 = dx * dx + dy2;
          if (d2 >= r_out2) continue;
          const uint32_t li = (d2 <= r_in2)
              ? 0U
              : std::min<uint32_t>(127U, (static_cast<uint32_t>(d2 - r_in2) * inv_span_q20) >> 20);
          const LunarHaloLut e = lut[li];
          if (e.a_q8 == 0U) continue;
          const int a = feather_alpha(px, static_cast<int>(e.a_q8));
          if (a <= 0) continue;
          const UiColor col(static_cast<uint8_t>((e.r5 << 3) | (e.r5 >> 2)),
                            static_cast<uint8_t>((e.g6 << 2) | (e.g6 >> 4)),
                            static_cast<uint8_t>((e.b5 << 3) | (e.b5 >> 2)));
          blend_sky_pixel_q8(it, nullptr, px, py, col, a);
        }
      }
    };

    if (std::abs(dy) < r_in) {
      const int in_hw = chord_half_span_int(r_in, dy);
      draw_span(row_x0, std::min<int>(row_x1, moon_cx - in_hw));
      draw_span(std::max<int>(row_x0, moon_cx + in_hw), row_x1);
    } else {
      draw_span(row_x0, row_x1);
    }
  }
}

void render_lunar_disc(Rgb565Surface &it, int moon_cx, int moon_cy, int moon_r, double cycle) {
  if (moon_r <= 0) return;

  const int bucket = lunar_phase_bucket(cycle);
  const LunarShade sh(moon_r, static_cast<double>(bucket) / LUNAR_PHASE_BUCKETS);
  const int dia = 2 * moon_r + 1;
  bool needs_shade = false;
  LunarDiscTile *tile = lunar_tile_acquire(moon_r, bucket, needs_shade);

  auto &st = lunar_cache_state();
  if (tile == nullptr && st.scratch_w < dia) {
    if (st.scratch != nullptr) ui_psram_free(st.scratch);
    st.scratch = static_cast<uint16_t *>(ui_psram_malloc(static_cast<size_t>(dia) * sizeof(uint16_t)));
    st.scratch_w = (st.scratch != nullptr) ? dia : 0;
    if (st.scratch == nullptr) return;
  }

  const uint16_t *fb = active_frame_buf16();
  const float r_in = sh.r_f - 0.90f;

  for (int my = -moon_r; my <= moon_r; my++) {
    const int py = moon_cy + my;
    const int w_line = lunar_aa_half_span(moon_r, my);
    const bool visible = row_in_clip_band(py);
    uint16_t *row;
    if (tile != nullptr) {
      row = tile->px + static_cast<size_t>(my + moon_r) * static_cast<size_t>(dia) + static_cast<size_t>(moon_r - w_line);
      if (needs_shade) shade_lunar_row(row, sh, my, w_line);
    } else {
      if (!visible) continue;
      row = st.scratch;
      shade_lunar_row(row, sh, my, w_line);
    }
    if (!visible) continue;

    const float my_sq_f = static_cast<float>(my * my);
    const float r_in_sq = (r_in > 0.0f) ? (r_in * r_in - my_sq_f) : -1.0f;
    const int s_in = (r_in_sq >= 0.0f) ? std::min(w_line, static_cast<int>(std::floor(std::sqrt(r_in_sq)))) : -1;

    auto blend_limb_px = [&](int mx) {
      const int px = moon_cx + mx;
      if (px < 0 || px >= SCREEN_W) return;
      const float edge_t = ((sh.r_f + 0.45f) - fast_sqrtf_lunar(static_cast<float>(mx * mx) + my_sq_f)) * (1.0f / 1.35f);
      if (edge_t <= 0.0f) return;
      const float edge_alpha = (edge_t >= 1.0f) ? 1.0f : (edge_t * edge_t * (3.0f - 2.0f * edge_t));
      const uint16_t m565 = row[mx + w_line];
      const int mr5 = (m565 >> 11) & 0x1F, mg6 = (m565 >> 5) & 0x3F, mb5 = m565 & 0x1F;
      const UiColor mc(static_cast<uint8_t>((mr5 << 3) | (mr5 >> 2)),
                       static_cast<uint8_t>((mg6 << 2) | (mg6 >> 4)),
                       static_cast<uint8_t>((mb5 << 3) | (mb5 >> 2)));
      UiColor bg_c = kChromeShadow;
      if (fb != nullptr) {
        const uint16_t p = decode_hw_rgb565_raw(fb[static_cast<size_t>(py) * SCREEN_W + static_cast<size_t>(px)]);
        const int br5 = (p >> 11) & 0x1F, bg6 = (p >> 5) & 0x3F, bb5 = p & 0x1F;
        bg_c = UiColor(static_cast<uint8_t>((br5 << 3) | (br5 >> 2)),
                       static_cast<uint8_t>((bg6 << 2) | (bg6 >> 4)),
                       static_cast<uint8_t>((bb5 << 3) | (bb5 >> 2)));
      }
      fast_pixel(it, px, py, mix_color_q8(bg_c, mc, static_cast<int>(std::round(edge_alpha * 256.0f))));
    };

    if (s_in >= 0) {
      for (int mx = -w_line; mx < -s_in; mx++) blend_limb_px(mx);
      blit_rgb565_scanline(it, moon_cx - s_in, py, 2 * s_in + 1, row + (w_line - s_in));
      for (int mx = s_in + 1; mx <= w_line; mx++) blend_limb_px(mx);
    } else {
      for (int mx = -w_line; mx <= w_line; mx++) blend_limb_px(mx);
    }
  }
}

namespace {

static constexpr int kNightStarCount = 58;

bool compute_night_star_pos(int idx, int cx, int cy, int cel_cx, int cel_cy, bool show_celestial,
                            int &out_sx, int &out_sy) noexcept {
  int sx = 0, sy = 0;
#if LATTER_ROUND_DISPLAY
  const float r_norm = std::sqrt((static_cast<float>(idx) + 0.5f) * (1.0f / static_cast<float>(kNightStarCount)));
  const float max_star_r = static_cast<float>(std::max<int>(32, SCREEN_MIN_R - 14));
  const float r_px = 14.0f + r_norm * (max_star_r - 14.0f);
  const float ang = static_cast<float>(idx) * 2.39996323f + (hash2d_01(idx, 19) - 0.5f) * 0.22f;
  float sa = 0.0f, ca = 1.0f;
  fast_sincos(ang, sa, ca);
  sx = cx + static_cast<int>(ca * r_px);
  sy = (cy - (SCREEN_MIN_R * 12) / 100) + static_cast<int>(sa * r_px * 0.88f);
#else
  (void)cx;
  (void)cy;
  const float ux = std::fmod(static_cast<float>(idx) * 0.61803399f + hash2d_01(idx, 19) * 0.09f, 1.0f);
  const float raw_y = (static_cast<float>(idx) + 0.35f + hash2d_01(idx, 31) * 0.30f) *
                      (1.0f / static_cast<float>(kNightStarCount));
  // Upward-biased density so the upper night sky dome is crisp and natural
  const float uy = std::pow(std::clamp(raw_y, 0.0f, 1.0f), 1.38f);
  sx = 10 + static_cast<int>(ux * static_cast<float>(std::max<int>(16, SCREEN_W - 20)));
  sy = 10 + static_cast<int>(uy * static_cast<float>(std::max<int>(16, (SCREEN_H * 72) / 100 - 10)));
#endif
  if (!is_inside_bezel(sx, sy, 6)) return false;
  const int excl_r = layout().celestial_star_excl_r;
  if (show_celestial && cel_cx > 0 && cel_cy > 0 &&
      (sx - cel_cx) * (sx - cel_cx) + (sy - cel_cy) * (sy - cel_cy) <= excl_r * excl_r) {
    return false;
  }
  out_sx = sx;
  out_sy = sy;
  return true;
}

LATTER_WX_NOINLINE void render_lunar_fog_veil(Rgb565Surface &it, int moon_cx, int moon_cy, int moon_r) {
  if (moon_r <= 0) return;
  uint16_t *fb = active_frame_buf16();
  const UiColor c_veil(168, 192, 220);
  const int y_lo = std::max(clip_y0(), moon_cy - moon_r);
  const int y_hi = std::min(clip_y1(), moon_cy + moon_r);
  for (int py = y_lo; py <= y_hi; ++py) {
    const int dy = py - moon_cy;
    const int hw = chord_half_span_int(moon_r, dy);
    const int x_lo = std::max(0, moon_cx - hw);
    const int x_hi = std::min(SCREEN_W - 1, moon_cx + hw);
    for (int px = x_lo; px <= x_hi; ++px) {
      blend_sky_pixel_q8(it, fb, px, py, c_veil, 72);
    }
  }
}

LATTER_WX_NOINLINE void render_night_starfield_dome(Rgb565Surface &it, int cx, int cy,
                                                    int cel_cx, int cel_cy, bool show_celestial) {
  static constexpr UiColor kStarPalette[4] = {
      UiColor(255, 253, 246),  // crisp white
      UiColor(220, 236, 255),  // B/A blue-white
      UiColor(255, 240, 210),  // G/K warm amber-white
      UiColor(196, 224, 255),  // bright sapphire tint
  };
  uint16_t *fb = active_frame_buf16();
  const float inv_h = 1.0f / static_cast<float>(std::max(1, SCREEN_H));

  for (int k = 0; k < kNightStarCount; k++) {
    int sx = 0, sy = 0;
    if (!compute_night_star_pos(k, cx, cy, cel_cx, cel_cy, show_celestial, sx, sy)) continue;
    const float depth_u = hash2d_01(k * 23 + 5, 41);
    const float y_norm = static_cast<float>(sy) * inv_h;
    const float h_fade = std::clamp((0.92f - y_norm) * 1.25f, 0.42f, 1.0f);
    const UiColor base_c = kStarPalette[k & 3];

    if (depth_u >= 0.955f) {
      // Top 2-3 hero stars: crisp pure-white core + 48% 4-neighbor AA starlight
      const int core_q8 = std::clamp<int>(static_cast<int>(256.0f * h_fade), 196, 256);
      const int h1_q8 = (core_q8 * 12) / 25;
      if (h1_q8 > 2) {
        blend_sky_pixel_q8(it, fb, sx - 1, sy, base_c, h1_q8);
        blend_sky_pixel_q8(it, fb, sx + 1, sy, base_c, h1_q8);
        blend_sky_pixel_q8(it, fb, sx, sy - 1, base_c, h1_q8);
        blend_sky_pixel_q8(it, fb, sx, sy + 1, base_c, h1_q8);
      }
      blend_sky_pixel_q8(it, fb, sx, sy, UiColor(255, 255, 255), core_q8);
    } else if (depth_u >= 0.88f) {
      // Crisp Alpine 1st-magnitude star: bright core + tight 40% 4-neighbor AA glow (zero 5x5 spikes)
      const int core_q8 = std::clamp<int>(static_cast<int>(248.0f * h_fade), 172, 256);
      const int h1_q8 = (core_q8 * 2) / 5;
      if (h1_q8 > 2) {
        blend_sky_pixel_q8(it, fb, sx - 1, sy, base_c, h1_q8);
        blend_sky_pixel_q8(it, fb, sx + 1, sy, base_c, h1_q8);
        blend_sky_pixel_q8(it, fb, sx, sy - 1, base_c, h1_q8);
        blend_sky_pixel_q8(it, fb, sx, sy + 1, base_c, h1_q8);
      }
      blend_sky_pixel_q8(it, fb, sx, sy, UiColor(255, 255, 255), core_q8);
    } else if (depth_u >= 0.52f) {
      // Mid-magnitude stars: bright cores with gentle 22% AA whisper on upper-mid stars (>= 360px panels)
      const int core_q8 = std::clamp<int>(static_cast<int>((216.0f + 34.0f * depth_u) * h_fade), 148, 248);
      if (depth_u >= 0.68f && SCREEN_MIN_DIM >= 360) {
        const int halo_q8 = (core_q8 * 11) / 50;
        if (halo_q8 > 2) {
          blend_sky_pixel_q8(it, fb, sx - 1, sy, base_c, halo_q8);
          blend_sky_pixel_q8(it, fb, sx + 1, sy, base_c, halo_q8);
          blend_sky_pixel_q8(it, fb, sx, sy - 1, base_c, halo_q8);
          blend_sky_pixel_q8(it, fb, sx, sy + 1, base_c, halo_q8);
        }
      }
      blend_sky_pixel_q8(it, fb, sx, sy, base_c, core_q8);
    } else {
      // Graduated lower-magnitude pinpoints: visibly lifted above sRGB gamma floor for natural sky depth
      const int core_q8 = std::clamp<int>(static_cast<int>((126.0f + 135.0f * depth_u) * h_fade), 88, 212);
      blend_sky_pixel_q8(it, fb, sx, sy, base_c, core_q8);
    }
  }
}

// Borderless radiating atmospheric Sun (D-107 hardware polish):
// Single continuous C-infinity radial radiance curve (Gaussian heart + golden corona +
// cubic Mie scatter) with 2x2 Bayer dither — brightest at exact center, radiating smoothly
// outward with ZERO circular disc border and ZERO RGB565 concentric banding.
LATTER_WX_NOINLINE void render_atmospheric_sun_base(Rgb565Surface &it, int cel_cx, int cel_cy,
                                                    bool is_fog_mist, bool is_partly) {
  uint16_t *fb = active_frame_buf16();
  const int base_r = std::max(layout().celestial_r, 18);
  const int r_out_raw = std::max(base_r * 3 + base_r / 3, (SCREEN_MIN_DIM * 28) / 100);
  const int r_out = is_fog_mist ? ((r_out_raw * 11) / 10) : r_out_raw;
  const float inv_r_out = 1.0f / static_cast<float>(std::max(1, r_out));
  const float a_mul = is_partly ? 0.90f : 1.0f;
  static constexpr int kSkyInset = LATTER_ROUND_DISPLAY ? 5 : 0;
  static constexpr int8_t kBayer2x2[4] = {-2, 2, 1, -1};

  const UiColor c_heart(255, 255, 248);
  const UiColor c_gold(255, 232, 146);
  const UiColor c_amber(255, 198, 102);

  const UiColor f_c0(255, 248, 224);
  const UiColor f_c1(242, 228, 194);
  const UiColor f_c2(224, 220, 210);

  const int y_lo = std::max(clip_y0(), cel_cy - r_out);
  const int y_hi = std::min(clip_y1(), cel_cy + r_out);
  for (int py = y_lo; py <= y_hi; ++py) {
    const int dy = py - cel_cy;
    const int hw = chord_half_span_int(r_out, dy);
    const int dy2 = dy * dy;
    const int x_lo = std::max(0, cel_cx - hw);
    const int x_hi = std::min(SCREEN_W - 1, cel_cx + hw);
    const int by_idx = (py & 1) << 1;
    for (int px = x_lo; px <= x_hi; ++px) {
      if (!is_inside_bezel(px, py, kSkyInset)) continue;
      const int dx = px - cel_cx;
      const float dist = fast_sqrtf_lunar(static_cast<float>(dx * dx + dy2));
      const float u = dist * inv_r_out;
      if (u >= 1.0f) continue;

      const float u2 = u * u;
      const float omt = 1.0f - u;
      const float g_halo = omt * omt * omt;
      const int dither = kBayer2x2[by_idx | (px & 1)];

      if (is_fog_mist) {
        const float g_fog = std::exp(-u2 * 5.2f);
        const float af = std::clamp(g_fog * 0.54f + g_halo * 0.14f, 0.0f, 1.0f) * 256.0f;
        const UiColor col = (g_fog > 0.35f)
            ? lerp_color(f_c1, f_c0, (g_fog - 0.35f) * (1.0f / 0.65f))
            : lerp_color(f_c2, f_c1, g_fog * (1.0f / 0.35f));
        const int a_q8 = std::clamp(static_cast<int>(af) + dither, 0, 256);
        if (a_q8 > 1) blend_sky_pixel_q8(it, fb, px, py, col, a_q8);
        continue;
      }

      // Single continuous radiating light curve (zero disc edge, zero step discontinuity)
      const float g_core = std::exp(-u2 * (1.0f / (0.145f * 0.145f)));
      const float g_inner = std::exp(-u2 * (1.0f / (0.31f * 0.31f)));
      const float alpha_f = std::clamp(0.98f * g_core + 0.62f * g_inner + 0.26f * g_halo, 0.0f, 1.0f) * a_mul;

      // Smooth radial color temperature from incandescent white heart -> warm gold -> honey glow
      UiColor col = lerp_color(c_amber, c_gold, std::clamp(g_inner * 1.15f, 0.0f, 1.0f));
      col = lerp_color(col, c_heart, std::clamp(g_core * 1.12f, 0.0f, 1.0f));

      const int a_q8 = std::clamp(static_cast<int>(alpha_f * 256.0f) + dither, 0, 256);
      if (a_q8 > 1) blend_sky_pixel_q8(it, fb, px, py, col, a_q8);
    }
  }
}

}  // namespace

// Extracted D-107 Mie-scattered radiant Sun Orb for Sky & Weather Sun Arc (D-108 Q6).
void render_radiant_sun_orb(Rgb565Surface &it, int sun_cx, int sun_cy, int r_core, bool is_bright_sky) {
  uint16_t *fb = active_frame_buf16();
  const int core = std::clamp(r_core, 8, 44);
  const int r_out = (core * 27) / 10;
  const float inv_r_out = 1.0f / static_cast<float>(std::max(1, r_out));
  static constexpr int8_t kBayer2x2[4] = {-2, 2, 1, -1};

  if (is_bright_sky) {
    // Subtle dark contrast shadow halo behind sun orb on bright daytime sky so the orb pops crisply.
    const int sh_r = (core * 14) / 10;
    const float inv_sh = 1.0f / static_cast<float>(std::max(1, sh_r));
    const int sy_lo = std::max(clip_y0(), sun_cy - sh_r);
    const int sy_hi = std::min(clip_y1(), sun_cy + sh_r);
    for (int py = sy_lo; py <= sy_hi; ++py) {
      const int dy = py - sun_cy;
      const int hw = chord_half_span_int(sh_r, dy);
      const int dy2 = dy * dy;
      const int sx_lo = std::max(0, sun_cx - hw);
      const int sx_hi = std::min(SCREEN_W - 1, sun_cx + hw);
      for (int px = sx_lo; px <= sx_hi; ++px) {
        const int dx = px - sun_cx;
        const float u = fast_sqrtf_lunar(static_cast<float>(dx * dx + dy2)) * inv_sh;
        if (u >= 1.0f) continue;
        const float omt = 1.0f - u;
        const int a_q8 = static_cast<int>(omt * omt * 78.0f);
        if (a_q8 > 1) blend_sky_pixel_q8(it, fb, px, py, kChromeShadow, a_q8);
      }
    }
  }

  const int y_lo = std::max(clip_y0(), sun_cy - r_out);
  const int y_hi = std::min(clip_y1(), sun_cy + r_out);
  for (int py = y_lo; py <= y_hi; ++py) {
    const int dy = py - sun_cy;
    const int hw = chord_half_span_int(r_out, dy);
    const int dy2 = dy * dy;
    const int x_lo = std::max(0, sun_cx - hw);
    const int x_hi = std::min(SCREEN_W - 1, sun_cx + hw);
    const int by_idx = (py & 1) << 1;
    for (int px = x_lo; px <= x_hi; ++px) {
      const int dx = px - sun_cx;
      const float u = fast_sqrtf_lunar(static_cast<float>(dx * dx + dy2)) * inv_r_out;
      if (u >= 1.0f) continue;
      const float u2 = u * u;
      const float omt = 1.0f - u;
      const float g_core = std::exp(-u2 * (1.0f / (0.24f * 0.24f)));
      const float g_inner = std::exp(-u2 * (1.0f / (0.44f * 0.44f)));
      const float g_halo = omt * omt * omt;
      const float alpha_f = std::clamp(1.0f * g_core + 0.68f * g_inner + 0.30f * g_halo, 0.0f, 1.0f);
      UiColor col = lerp_color(kChromeSunArcGold, kChromeSunGlowHalo, std::clamp(g_inner * 1.15f, 0.0f, 1.0f));
      col = lerp_color(col, kChromeSunGlowCore, std::clamp(g_core * 1.18f, 0.0f, 1.0f));
      const int a_q8 = std::clamp(static_cast<int>(alpha_f * 256.0f) + kBayer2x2[by_idx | (px & 1)], 0, 256);
      if (a_q8 > 1) blend_sky_pixel_q8(it, fb, px, py, col, a_q8);
    }
  }
}

namespace {

bool &night_meteor_epoch_initialized() {
  static bool init = false;
  return init;
}

static constexpr uint32_t kMeteorWindowMs = 11500U;
static constexpr uint32_t kMeteorDurMs    = 780U;

struct NightMeteorSlot {
  uint32_t slot_ms;
  uint32_t launch_ms;
  int seed;
};

NightMeteorSlot compute_night_meteor_slot(uint32_t now_ms) noexcept {
  const uint32_t rel_ms = now_ms - night_meteor_epoch_ms();
  const uint32_t slot_idx = rel_ms / kMeteorWindowMs;
  const uint32_t slot_ms = rel_ms % kMeteorWindowMs;
  const int seed = static_cast<int>(slot_idx * 59U + 17U);
  const uint32_t launch_ms = (slot_idx == 0U)
      ? 1200U
      : (800U + static_cast<uint32_t>(hash2d_01(seed, 7) * 6600.0f));
  return {slot_ms, launch_ms, seed};
}

LATTER_WX_NOINLINE void render_night_shooting_star(Rgb565Surface &it, uint16_t *fb, uint32_t now_ms) {
  if (!night_meteor_epoch_initialized() || (now_ms - night_meteor_last_seen_ms() > 2500U)) {
    night_meteor_epoch_ms() = now_ms;
    night_meteor_epoch_initialized() = true;
  }
  night_meteor_last_seen_ms() = now_ms;

  const NightMeteorSlot ms = compute_night_meteor_slot(now_ms);
  if (ms.slot_ms < ms.launch_ms || ms.slot_ms >= ms.launch_ms + kMeteorDurMs) return;

  const int seed = ms.seed;
  const float u = static_cast<float>(ms.slot_ms - ms.launch_ms) * (1.0f / static_cast<float>(kMeteorDurMs));
  const float u_head = 1.0f - (1.0f - u) * (1.0f - u);
  const float u_tail = (u > 0.28f) ? (1.0f - (1.0f - (u - 0.28f)) * (1.0f - (u - 0.28f))) : 0.0f;

  const float rx   = hash2d_01(seed, 19);
  const float ry   = hash2d_01(seed, 31);
  const float rang = hash2d_01(seed, 43);
  const float rlen = hash2d_01(seed, 61);
  const float rdir = hash2d_01(seed, 79);

  const int dir_x = (rdir < 0.52f) ? -1 : 1;
  const float ang = 0.30f + rang * 0.40f;
  float sa = 0.0f, ca = 1.0f;
  fast_sincos(ang, sa, ca);
  const float vx = static_cast<float>(dir_x) * ca;
  const float vy = sa;

  const float w_scale = static_cast<float>(SCREEN_W) * (1.0f / 466.0f);
  const float h_scale = static_cast<float>(SCREEN_H) * (1.0f / 466.0f);
  const float x0 = ((dir_x > 0) ? (75.0f + rx * 210.0f) : (180.0f + rx * 215.0f)) * w_scale;
  const float y0 = (42.0f + ry * 128.0f) * h_scale;
  const float total_dist = (145.0f + rlen * 75.0f) * (static_cast<float>(SCREEN_MIN_DIM) / 466.0f);

  const float d_head = total_dist * u_head;
  const float d_tail = total_dist * u_tail;
  const float d_mid  = d_tail + (d_head - d_tail) * 0.70f;

  const float hx_f = x0 + vx * d_head;
  const float hy_f = y0 + vy * d_head;
  const float mx_f = x0 + vx * d_mid;
  const float my_f = y0 + vy * d_mid;
  const float tx_f = x0 + vx * d_tail;
  const float ty_f = y0 + vy * d_tail;
  const int hx = static_cast<int>(std::lround(hx_f));
  const int hy = static_cast<int>(std::lround(hy_f));

  const float fade = (u < 0.15f) ? (u * (1.0f / 0.15f))
                                 : ((u > 0.72f) ? ((1.0f - u) * (1.0f / 0.28f)) : 1.0f);
  if (fade <= 0.02f) return;

  const UiColor col_wake(130, 180, 255);
  const UiColor col_mid(186, 222, 255);
  const UiColor col_head(255, 255, 255);
  const int a_mid  = static_cast<int>(168.0f * fade);
  const int a_head = static_cast<int>(250.0f * fade);

  // Smooth sub-pixel Wu AA tapered glowing trail
  const int head_w_q8 = (SCREEN_MIN_DIM >= 600) ? 360 : 272;
  draw_tapered_streak_aa_q8(it, fb, tx_f, ty_f, mx_f, my_f, col_wake, col_mid, 0, a_mid, 256);
  draw_tapered_streak_aa_q8(it, fb, mx_f, my_f, hx_f, hy_f, col_mid, col_head, a_mid, a_head, head_w_q8);

  // Luminous radial meteor head glow
  if (u > 0.08f && u < 0.86f) {
    const int gr = (SCREEN_MIN_DIM >= 600) ? 4 : 3;
    const float inv_gr2 = 1.0f / static_cast<float>(gr * gr + 1);
    static constexpr int kSkyInset = LATTER_ROUND_DISPLAY ? 5 : 0;
    for (int dy = -gr; dy <= gr; ++dy) {
      for (int dx = -gr; dx <= gr; ++dx) {
        const int d2 = dx * dx + dy * dy;
        if (d2 > gr * gr) continue;
        const int px = hx + dx, py = hy + dy;
        if (!is_inside_bezel(px, py, kSkyInset)) continue;
        const float w = 1.0f - static_cast<float>(d2) * inv_gr2;
        const int a = static_cast<int>(w * w * 220.0f * fade);
        if (a > 2) blend_sky_pixel_q8(it, fb, px, py, (d2 <= 1) ? col_head : col_mid, a);
      }
    }
  }
}

bool is_night_meteor_active(uint32_t now_ms) {
  if (!night_meteor_epoch_initialized()) return true;
  const NightMeteorSlot ms = compute_night_meteor_slot(now_ms);
  return (ms.slot_ms + 260U >= ms.launch_ms && ms.slot_ms <= ms.launch_ms + kMeteorDurMs + 260U);
}

}  // namespace

void resolve_weather_sim_view(std::string_view sim_opt, std::string_view &cond, bool &is_night) noexcept {
  if (sim_opt.empty() || sim_opt == "Live (Home Assistant)") return;
  if (sim_opt == "Clear Night") { cond = "clear-night"; is_night = true; }
  else if (sim_opt == "Sunny / Clear Day") { cond = "sunny"; is_night = false; }
  else if (sim_opt == "Partly Cloudy (Day)") { cond = "partlycloudy"; is_night = false; }
  else if (sim_opt == "Partly Cloudy (Night)") { cond = "partlycloudy"; is_night = true; }
  else if (sim_opt == "Cloudy / Overcast (Day)") { cond = "cloudy"; is_night = false; }
  else if (sim_opt == "Cloudy / Overcast (Night)") { cond = "cloudy"; is_night = true; }
  else if (sim_opt == "Fog / Mist (Day)") { cond = "fog"; is_night = false; }
  else if (sim_opt == "Fog / Mist (Night)") { cond = "fog"; is_night = true; }
  else if (sim_opt == "Rainy (Day)") { cond = "rainy"; is_night = false; }
  else if (sim_opt == "Rainy (Night)") { cond = "rainy"; is_night = true; }
  else if (sim_opt == "Pouring / Heavy Rain (Day)") { cond = "pouring"; is_night = false; }
  else if (sim_opt == "Pouring / Heavy Rain (Night)") { cond = "pouring"; is_night = true; }
  else if (sim_opt == "Snow (Day)") { cond = "snowy"; is_night = false; }
  else if (sim_opt == "Snow (Night)") { cond = "snowy"; is_night = true; }
  else if (sim_opt == "Thunderstorm (Day)") { cond = "lightning-rainy"; is_night = false; }
  else if (sim_opt == "Thunderstorm (Night)") { cond = "lightning-rainy"; is_night = true; }
  else if (sim_opt == "Windy (Day)") { cond = "windy"; is_night = false; }
  else if (sim_opt == "Windy (Night)") { cond = "windy"; is_night = true; }
}

void apply_weather_sim_override(std::string_view sim_opt, std::string &cond, bool &is_night) {
  std::string_view sv = cond;
  resolve_weather_sim_view(sim_opt, sv, is_night);
  if (sv.data() != cond.data() || sv.size() != cond.size()) {
    cond.assign(sv.data(), sv.size());
  }
}

namespace {

// ============================================================================
// Pre-Baked Perlin-Worley Ray-Marched Volumetric Cloud & Cirrus Bank (D-107)
// Exact [alpha_u8, light_u8] texel format in a single 110 KB evictable PSRAM slab.
// ============================================================================
struct CloudTexel {
  uint8_t alpha;
  uint8_t light;
};

static constexpr int kCumulusCount = 4;
static constexpr int kCumulusW = 144;
static constexpr int kCumulusH = 80;
static constexpr int kCumulusPx = kCumulusW * kCumulusH;
static constexpr int kCirrusCount = 2;
static constexpr int kCirrusW = 160;
static constexpr int kCirrusH = 32;
static constexpr int kCirrusPx = kCirrusW * kCirrusH;
static constexpr size_t kCloudSlabTexels =
    static_cast<size_t>(kCumulusCount * kCumulusPx + kCirrusCount * kCirrusPx);

struct CloudRowSpan {
  uint8_t x_min;
  uint8_t x_max;
};

struct VolumetricCloudBank {
  CloudTexel *slab = nullptr;
  uint8_t cumulus_mask = 0U;
  uint8_t cirrus_mask = 0U;
  CloudRowSpan cumulus_spans[kCumulusCount][kCumulusH]{};
  CloudRowSpan cirrus_spans[kCirrusCount][kCirrusH]{};

  const CloudTexel *cumulus(int idx) const noexcept {
    return slab + static_cast<size_t>(idx & 3) * static_cast<size_t>(kCumulusPx);
  }
  CloudTexel *cumulus_mut(int idx) noexcept {
    return slab + static_cast<size_t>(idx & 3) * static_cast<size_t>(kCumulusPx);
  }
  const CloudTexel *cirrus(int idx) const noexcept {
    return slab + static_cast<size_t>(kCumulusCount * kCumulusPx) +
           static_cast<size_t>(idx & 1) * static_cast<size_t>(kCirrusPx);
  }
  CloudTexel *cirrus_mut(int idx) noexcept {
    return slab + static_cast<size_t>(kCumulusCount * kCumulusPx) +
           static_cast<size_t>(idx & 1) * static_cast<size_t>(kCirrusPx);
  }
};

VolumetricCloudBank &volumetric_cloud_bank() noexcept {
  static VolumetricCloudBank bank{};
  return bank;
}

inline int fast_floor_i(float x) noexcept {
  const int i = static_cast<int>(x);
  return (x < static_cast<float>(i)) ? (i - 1) : i;
}

inline float wx_smoothstep(float e0, float e1, float x) noexcept {
  const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

inline float wx_hash01_int(int32_t n) noexcept {
  uint32_t x = static_cast<uint32_t>(n) ^ 0x9E3779B9U;
  x *= 0x85EBCA6BU;
  x ^= (x >> 13);
  x *= 0xC2B2AE35U;
  x ^= (x >> 16);
  return static_cast<float>(x & 0xFFFFU) * (1.0f / 65536.0f);
}

inline float wx_value_noise_2d(float x, float y, int seed) noexcept {
  const int xi = fast_floor_i(x);
  const int yi = fast_floor_i(y);
  const float xf = x - static_cast<float>(xi);
  const float yf = y - static_cast<float>(yi);
  const float u = xf * xf * (3.0f - 2.0f * xf);
  const float v = yf * yf * (3.0f - 2.0f * yf);
  auto h = [seed](int ix, int iy) noexcept -> float {
    const int32_t k = static_cast<int32_t>(
        static_cast<uint32_t>(ix) * 374761393U +
        static_cast<uint32_t>(iy) * 668265263U +
        static_cast<uint32_t>(seed) * 1442695041U);
    return wx_hash01_int(k);
  };
  const float a = h(xi, yi);
  const float b = h(xi + 1, yi);
  const float c = h(xi, yi + 1);
  const float d = h(xi + 1, yi + 1);
  const float ab = a + (b - a) * u;
  const float cd = c + (d - c) * u;
  return ab + (cd - ab) * v;
}

inline float wx_fbm_2d(float x, float y, int seed) noexcept {
  return 0.55f * wx_value_noise_2d(x, y, seed) +
         0.28f * wx_value_noise_2d(x * 2.07f + 13.1f, y * 2.03f + 7.4f, seed + 17) +
         0.17f * wx_value_noise_2d(x * 4.11f + 29.7f, y * 4.05f + 19.2f, seed + 41);
}

inline float wx_fbm4_2d(float x, float y, int seed) noexcept {
  return 0.50f * wx_value_noise_2d(x, y, seed) +
         0.26f * wx_value_noise_2d(x * 2.07f + 13.1f, y * 2.03f + 7.4f, seed + 17) +
         0.15f * wx_value_noise_2d(x * 4.19f + 29.7f, y * 4.11f + 19.2f, seed + 41) +
         0.09f * wx_value_noise_2d(x * 8.31f + 51.3f, y * 8.17f + 37.8f, seed + 73);
}

// 2D Worley cellular billow noise (3x3 cell search -> smooth organic rounded cloud domes)
inline float wx_worley_2d(float x, float y, int seed) noexcept {
  const int xi = fast_floor_i(x);
  const int yi = fast_floor_i(y);
  const uint32_t s_mul = static_cast<uint32_t>(seed) * 1442695041U;
  float min_d2 = 4.0f;
  for (int oy = -1; oy <= 1; ++oy) {
    const int cy = yi + oy;
    const uint32_t cy_term = static_cast<uint32_t>(cy) * 668265263U + s_mul;
    for (int ox = -1; ox <= 1; ++ox) {
      const int cx = xi + ox;
      const uint32_t k = static_cast<uint32_t>(cx) * 374761393U + cy_term;
      const float fx = static_cast<float>(cx) + 0.14f + 0.72f * wx_hash01_int(static_cast<int32_t>(k));
      const float fy = static_cast<float>(cy) + 0.14f + 0.72f * wx_hash01_int(static_cast<int32_t>(k + 1013904223U));
      const float dx = fx - x;
      const float dy = fy - y;
      const float d2 = dx * dx + dy * dy;
      if (d2 < min_d2) min_d2 = d2;
    }
  }
  if (min_d2 >= 1.1815f) return 0.0f;
  const float d = fast_sqrtf_lunar(min_d2);
  const float w = std::clamp(1.0f - d * 0.92f, 0.0f, 1.0f);
  return w * w * (3.0f - 2.0f * w);
}

inline float wx_worley_billow_2d(float x, float y, int seed) noexcept {
  return 0.66f * wx_worley_2d(x, y, seed) +
         0.34f * wx_worley_2d(x * 2.08f + 7.3f, y * 2.04f + 4.9f, seed + 31);
}

inline float wx_smax(float a, float b, float k) noexcept {
  const float h = std::max(0.0f, k - std::fabs(a - b)) / k;
  return std::max(a, b) + h * h * k * 0.25f;
}

// Evaluates the 4 buoyant cumulus Gaussian lobe envelopes with scalloped fluffy bottoms (D-107, D-133).
inline float eval_cumulus_env(float px, float py, int arch) noexcept {
  auto gauss2 = [](float x, float y, float cx, float cy, float inv_rx, float inv_ry, float w) noexcept -> float {
    const float dx = (x - cx) * inv_rx;
    const float dy = (y - cy) * inv_ry;
    const float d2 = dx * dx + dy * dy;
    return (d2 < 3.8f) ? (fast_exp_neg(d2 * 1.60f) * w) : 0.0f;
  };

  static constexpr float kCrownLift = -0.09f;
  static constexpr float kCrownGain = 1.10f;

  float env = 0.0f;
  switch (arch & 3) {
    case 0: {
      // Classic 3-Billow Cumulus: buoyant central-left turret + shoulders + 3 scalloped rounded belly puffs
      const float top = gauss2(px, py, -0.08f, -0.32f + kCrownLift, 2.25f, 1.62f, 0.84f * kCrownGain) +
                        gauss2(px, py,  0.28f, -0.15f + kCrownLift * 0.7f, 2.40f, 1.85f, 0.72f * kCrownGain) +
                        gauss2(px, py, -0.44f, -0.04f, 2.50f, 1.95f, 0.68f);
      const float core = gauss2(px, py, -0.02f, 0.02f, 1.55f, 2.85f, 0.76f);
      const float b0 = gauss2(px, py, -0.42f, 0.22f, 3.00f, 2.15f, 0.80f);
      const float b1 = gauss2(px, py,  0.00f, 0.29f, 2.80f, 2.00f, 0.86f);
      const float b2 = gauss2(px, py,  0.42f, 0.21f, 2.95f, 2.15f, 0.78f);
      const float bot = wx_smax(wx_smax(b0, b1, 0.16f), b2, 0.16f);
      env = wx_smax(top, wx_smax(core, bot, 0.20f), 0.22f);
      break;
    }
    case 1: {
      // Asymmetric Double-Crest Puff: forward-leaning crown + leeward shoulder + 3 staggered rounded belly puffs
      const float top = gauss2(px, py,  0.14f, -0.31f + kCrownLift, 2.20f, 1.64f, 0.84f * kCrownGain) +
                        gauss2(px, py, -0.24f, -0.16f + kCrownLift * 0.5f, 2.30f, 1.84f, 0.74f) +
                        gauss2(px, py,  0.48f,  0.00f, 2.60f, 2.05f, 0.64f);
      const float core = gauss2(px, py, 0.02f, 0.03f, 1.55f, 2.85f, 0.76f);
      const float b0 = gauss2(px, py, -0.46f, 0.18f, 3.10f, 2.25f, 0.76f);
      const float b1 = gauss2(px, py, -0.08f, 0.28f, 2.75f, 2.00f, 0.86f);
      const float b2 = gauss2(px, py,  0.34f, 0.24f, 2.90f, 2.05f, 0.82f);
      const float bot = wx_smax(wx_smax(b0, b1, 0.16f), b2, 0.16f);
      env = wx_smax(top, wx_smax(core, bot, 0.20f), 0.22f);
      break;
    }
    case 2: {
      // Playful 4-Puff Twin-Tuft Cluster: twin upper domes + 4 scalloped lower billows
      const float top = gauss2(px, py, -0.28f, -0.24f + kCrownLift * 0.8f, 2.35f, 1.70f, 0.82f * kCrownGain) +
                        gauss2(px, py,  0.25f, -0.14f + kCrownLift * 0.6f, 2.30f, 1.82f, 0.78f);
      const float core = gauss2(px, py, -0.01f, 0.02f, 1.50f, 2.95f, 0.76f);
      const float b0 = gauss2(px, py, -0.53f, 0.15f, 3.40f, 2.30f, 0.72f);
      const float b1 = gauss2(px, py, -0.18f, 0.27f, 3.10f, 2.02f, 0.84f);
      const float b2 = gauss2(px, py,  0.18f, 0.25f, 3.10f, 2.05f, 0.82f);
      const float b3 = gauss2(px, py,  0.52f, 0.15f, 3.40f, 2.30f, 0.72f);
      const float bot = wx_smax(wx_smax(b0, b1, 0.15f), wx_smax(b2, b3, 0.15f), 0.15f);
      env = wx_smax(top, wx_smax(core, bot, 0.20f), 0.22f);
      break;
    }
    default: {
      // Broad 4-Billow Cumulus Bank: 3 upper domes + 4 varied scalloped belly billows
      const float top = gauss2(px, py, -0.35f, -0.23f + kCrownLift * 0.6f, 2.15f, 1.75f, 0.78f) +
                        gauss2(px, py,  0.07f, -0.29f + kCrownLift * 0.8f, 2.05f, 1.68f, 0.86f) +
                        gauss2(px, py,  0.45f, -0.14f + kCrownLift * 0.5f, 2.25f, 1.85f, 0.72f);
      const float core = gauss2(px, py, 0.02f, 0.02f, 1.35f, 2.90f, 0.78f);
      const float b0 = gauss2(px, py, -0.51f, 0.18f, 3.25f, 2.20f, 0.76f);
      const float b1 = gauss2(px, py, -0.16f, 0.29f, 3.00f, 2.00f, 0.86f);
      const float b2 = gauss2(px, py,  0.19f, 0.26f, 3.00f, 2.02f, 0.84f);
      const float b3 = gauss2(px, py,  0.53f, 0.17f, 3.30f, 2.22f, 0.74f);
      const float bot = wx_smax(wx_smax(b0, b1, 0.15f), wx_smax(b2, b3, 0.15f), 0.15f);
      env = wx_smax(top, wx_smax(core, bot, 0.20f), 0.22f);
      break;
    }
  }
  return std::min(1.0f, env);
}

inline float load_cloud_density_q15(const CloudTexel &t) noexcept {
  const uint32_t q = static_cast<uint32_t>(t.alpha) | (static_cast<uint32_t>(t.light) << 8);
  return static_cast<float>(q) * (1.0f / 32768.0f);
}

// Two-pass in-place PSRAM sprite bake with 6-step Beer-Lambert directional light ray-marching (D-123, D-133).
// Pass 1 streams smooth low-frequency warp/Worley fields on a half-res 2-row ring (730 B stack) and
// writes full-resolution Q15 density directly into dst; Pass 2 scans bottom-right to top-left so every
// upper-left ray-march step bilinear-samples untouched Q15 densities with zero extra RAM allocation.
LATTER_WX_NOINLINE void bake_cumulus_sprite(CloudTexel *dst, int archetype_idx, int seed) noexcept {
  static_assert(kCumulusW >= 16 && kCumulusH >= 16);
  static constexpr float kInvWm1 = 2.0f / static_cast<float>(kCumulusW - 1);
  static constexpr float kInvHm1 = 2.0f / static_cast<float>(kCumulusH - 1);
  // Ray march toward upper-left celestial light source
  static constexpr float kStepX = -0.055f;
  static constexpr float kStepY = -0.088f;
  static constexpr float kStepPx = kStepX * (0.5f * static_cast<float>(kCumulusW - 1));
  static constexpr float kStepPy = kStepY * (0.5f * static_cast<float>(kCumulusH - 1));
  static_assert(kStepPx <= -2.0f && kStepPy <= -2.0f);

  static constexpr int kCoarseW = (kCumulusW + 2) / 2;
  int16_t wx_rows[2][kCoarseW]{};
  int16_t wy_rows[2][kCoarseW]{};
  uint8_t worley_rows[2][kCoarseW]{};

  auto fill_coarse_row = [&](int slot, int py_px) noexcept {
    const float ny = std::clamp(static_cast<float>(py_px) * kInvHm1 - 1.0f, -1.0f, 1.0f);
    const float shear = ny * -0.05f;
    for (int cx = 0; cx < kCoarseW; ++cx) {
      const float nx = std::clamp(static_cast<float>(cx * 2) * kInvWm1 - 1.0f, -1.0f, 1.0f);
      const float wx = (wx_fbm_2d(nx * 1.9f + 3.1f, ny * 2.1f + 1.7f, seed + 7) - 0.5f) * 0.17f + shear;
      const float wy = (wx_fbm_2d(nx * 1.8f + 9.4f, ny * 2.2f + 5.3f, seed + 23) - 0.5f) * 0.15f;
      wx_rows[slot][cx] = static_cast<int16_t>(std::clamp<int>(static_cast<int>(wx * 16384.0f), -32000, 32000));
      wy_rows[slot][cx] = static_cast<int16_t>(std::clamp<int>(static_cast<int>(wy * 16384.0f), -32000, 32000));
      const float worley = wx_worley_billow_2d((nx + wx) * 2.65f + 4.1f, (ny + wy) * 2.55f + 2.3f, seed + 43);
      worley_rows[slot][cx] = static_cast<uint8_t>(std::clamp<int>(static_cast<int>(worley * 255.0f + 0.5f), 0, 255));
    }
  };

  // Pass 1: evaluate density once per pixel and store Q15 in dst.
  fill_coarse_row(0, 0);
  const int coarse_bands = (kCumulusH + 1) / 2;
  for (int cy = 0; cy < coarse_bands; ++cy) {
    const int top = cy & 1;
    const int bot = top ^ 1;
    fill_coarse_row(bot, (cy + 1) * 2);

    for (int sub_y = 0; sub_y < 2; ++sub_y) {
      const int y = cy * 2 + sub_y;
      if (y >= kCumulusH) break;
      CloudTexel *dst_row = dst + static_cast<size_t>(y) * static_cast<size_t>(kCumulusW);
      const float ny = static_cast<float>(y) * kInvHm1 - 1.0f;
      const float ay = std::fabs(ny);
      if (ay >= 0.99f) {
        std::memset(dst_row, 0, static_cast<size_t>(kCumulusW) * sizeof(CloudTexel));
        continue;
      }
      const float edge_y = wx_smoothstep(0.98f, 0.76f, ay);

      for (int x = 0; x < kCumulusW; ++x) {
        const float nx = static_cast<float>(x) * kInvWm1 - 1.0f;
        const float ax = std::fabs(nx);
        if (ax >= 0.99f) {
          dst_row[x] = {0U, 0U};
          continue;
        }

        const int cx = x >> 1;
        float wx = 0.0f;
        float wy = 0.0f;
        float worley = 0.0f;
        if (sub_y == 0) {
          if ((x & 1) == 0) {
            wx = static_cast<float>(wx_rows[top][cx]) * (1.0f / 16384.0f);
            wy = static_cast<float>(wy_rows[top][cx]) * (1.0f / 16384.0f);
            worley = static_cast<float>(worley_rows[top][cx]) * (1.0f / 255.0f);
          } else {
            wx = static_cast<float>(static_cast<int>(wx_rows[top][cx]) + wx_rows[top][cx + 1]) * (0.5f / 16384.0f);
            wy = static_cast<float>(static_cast<int>(wy_rows[top][cx]) + wy_rows[top][cx + 1]) * (0.5f / 16384.0f);
            worley = static_cast<float>(static_cast<int>(worley_rows[top][cx]) + worley_rows[top][cx + 1]) * (0.5f / 255.0f);
          }
        } else if ((x & 1) == 0) {
          wx = static_cast<float>(static_cast<int>(wx_rows[top][cx]) + wx_rows[bot][cx]) * (0.5f / 16384.0f);
          wy = static_cast<float>(static_cast<int>(wy_rows[top][cx]) + wy_rows[bot][cx]) * (0.5f / 16384.0f);
          worley = static_cast<float>(static_cast<int>(worley_rows[top][cx]) + worley_rows[bot][cx]) * (0.5f / 255.0f);
        } else {
          wx = static_cast<float>(static_cast<int>(wx_rows[top][cx]) + wx_rows[top][cx + 1] +
                                  wx_rows[bot][cx] + wx_rows[bot][cx + 1]) * (0.25f / 16384.0f);
          wy = static_cast<float>(static_cast<int>(wy_rows[top][cx]) + wy_rows[top][cx + 1] +
                                  wy_rows[bot][cx] + wy_rows[bot][cx + 1]) * (0.25f / 16384.0f);
          worley = static_cast<float>(static_cast<int>(worley_rows[top][cx]) + worley_rows[top][cx + 1] +
                                      worley_rows[bot][cx] + worley_rows[bot][cx + 1]) * (0.25f / 255.0f);
        }

        const float px = nx + wx;
        const float py = ny + wy;
        const float env = eval_cumulus_env(px, py, archetype_idx);
        if (env <= 0.12f) {
          dst_row[x] = {0U, 0U};
          continue;
        }

        // Core-shielded Perlin-Worley sculpting (74% Worley billows + 26% 4-octave FBM edge erosion)
        const float fbm = wx_fbm4_2d(px * 3.25f + 5.2f, py * 3.05f + 2.7f, seed + 59);
        const float sculpt = fbm + (worley - fbm) * 0.74f;
        const float core_shield = wx_smoothstep(0.46f, 0.80f, env);
        const float erode_w = (0.44f + 0.30f * (1.0f - env)) * (1.0f - 0.78f * core_shield);
        const float tether = wx_smoothstep(0.12f, 0.26f, env);
        const float eroded = (env - (1.0f - sculpt) * erode_w) * tether;
        const float edge_x = wx_smoothstep(0.98f, 0.76f, ax);
        const float d = std::clamp(eroded * 1.68f, 0.0f, 1.0f) * edge_x * edge_y;
        if (d <= 0.015f) {
          dst_row[x] = {0U, 0U};
          continue;
        }
        const uint32_t q15 = static_cast<uint32_t>(std::clamp<int>(static_cast<int>(d * 32768.0f + 0.5f), 0, 32768));
        dst_row[x] = {static_cast<uint8_t>(q15 & 0xFFU), static_cast<uint8_t>(q15 >> 8)};
      }
    }
  }

  // Pass 2: bottom-right to top-left 6-step optical-depth ray march over untouched Q15 densities.
  for (int y = kCumulusH - 1; y >= 0; --y) {
    const float ny = static_cast<float>(y) * kInvHm1 - 1.0f;
    const float amb_y = 0.26f + 0.32f * wx_smoothstep(0.68f, -0.72f, ny);
    CloudTexel *dst_row = dst + static_cast<size_t>(y) * static_cast<size_t>(kCumulusW);
    for (int x = kCumulusW - 1; x >= 0; --x) {
      const float d = load_cloud_density_q15(dst_row[x]);
      if (d <= 0.015f) {
        dst_row[x] = {0U, 0U};
        continue;
      }

      float tau = 0.0f;
      float fx = static_cast<float>(x);
      float fy = static_cast<float>(y);
      for (int s = 1; s <= 6; ++s) {
        fx += kStepPx;
        fy += kStepPy;
        if (fx < 0.0f || fy < 0.0f) break;
        const int ix = static_cast<int>(fx);
        const int iy = static_cast<int>(fy);
        const float tx = fx - static_cast<float>(ix);
        const float ty = fy - static_cast<float>(iy);
        const CloudTexel *r0 = dst + static_cast<size_t>(iy) * static_cast<size_t>(kCumulusW);
        const CloudTexel *r1 = r0 + kCumulusW;
        const float d00 = load_cloud_density_q15(r0[ix]);
        const float d01 = load_cloud_density_q15(r0[ix + 1]);
        const float d10 = load_cloud_density_q15(r1[ix]);
        const float d11 = load_cloud_density_q15(r1[ix + 1]);
        const float top_d = d00 + (d01 - d00) * tx;
        const float bot_d = d10 + (d11 - d10) * tx;
        const float sd = top_d + (bot_d - top_d) * ty;
        tau += sd * (0.35f + static_cast<float>(s) * 0.042f);
      }

      // Beer-Lambert transmission + multi-scattering powder effect + lower-billow sky-bounce relief
      const float beer = fast_exp_neg(tau * 1.28f);
      const float powder = 1.0f - 0.46f * fast_exp_neg(d * 2.9f);
      const float direct = beer * (0.62f + 0.38f * powder);
      // Thin wispy fringes catch subtle silver-lining forward scatter
      const float wisp_glow = (1.0f - wx_smoothstep(0.18f, 0.72f, d)) * 0.16f * beer;
      const float lum = std::clamp(amb_y * 0.46f + direct * 0.74f + 0.05f * powder + wisp_glow, 0.0f, 1.0f);
      const float a = wx_smoothstep(0.020f, 0.38f, d);

      dst_row[x] = {
          static_cast<uint8_t>(std::clamp<int>(static_cast<int>(a * 255.0f + 0.5f), 0, 255)),
          static_cast<uint8_t>(std::clamp<int>(static_cast<int>(lum * 255.0f + 0.5f), 0, 255)),
      };
    }
  }
}

LATTER_WX_NOINLINE void bake_cirrus_sprite(CloudTexel *dst, int seed, float tilt) noexcept {
  static constexpr float kInvWm1 = 2.0f / static_cast<float>(kCirrusW - 1);
  static constexpr float kInvHm1 = 2.0f / static_cast<float>(kCirrusH - 1);

  for (int y = 0; y < kCirrusH; ++y) {
    const float ny = static_cast<float>(y) * kInvHm1 - 1.0f;
    const float top_lift = wx_smoothstep(0.45f, -0.55f, ny);
    for (int x = 0; x < kCirrusW; ++x) {
      const float nx = static_cast<float>(x) * kInvWm1 - 1.0f;
      const float warp = (wx_fbm_2d(nx * 2.0f + 1.5f, ny * 3.0f + 4.0f, seed + 13) - 0.5f) * 0.32f;
      const float spine = fast_sin(nx * 2.2f + static_cast<float>(seed)) * 0.22f + nx * tilt + warp;
      const float dy = (ny - spine) / (0.34f + 0.14f * fast_cos(nx * 2.1f));
      const float env = fast_exp_neg(nx * nx * 1.40f + dy * dy * 2.8f);
      if (env <= 0.015f) {
        dst[y * kCirrusW + x] = {0U, 0U};
        continue;
      }
      const float streak = wx_fbm_2d(nx * 2.2f + 3.0f, ny * 7.5f + 2.0f, seed);
      const float wisp = wx_fbm_2d(nx * 5.0f + 9.0f, ny * 11.5f + 4.0f, seed + 31);
      const float a = std::clamp(env * wx_smoothstep(0.32f, 0.80f, streak * 0.70f + wisp * 0.30f) * 1.08f, 0.0f, 1.0f);
      if (a <= 0.008f) {
        dst[y * kCirrusW + x] = {0U, 0U};
        continue;
      }
      const float lum = std::clamp(0.68f + 0.28f * top_lift + (wisp - 0.50f) * 0.14f, 0.0f, 1.0f);
      dst[y * kCirrusW + x] = {
          static_cast<uint8_t>(std::clamp(static_cast<int>(a * 255.0f + 0.5f), 0, 255)),
          static_cast<uint8_t>(std::clamp(static_cast<int>(lum * 255.0f + 0.5f), 0, 255)),
      };
    }
  }
}

inline void compute_cloud_row_spans(const CloudTexel *src, int w, int h,
                                    CloudRowSpan *out_spans) noexcept {
  for (int y = 0; y < h; ++y) {
    const CloudTexel *row = src + static_cast<size_t>(y) * static_cast<size_t>(w);
    int first = -1;
    int last = -1;
    for (int x = 0; x < w; ++x) {
      if (row[x].alpha > 2U) {
        if (first < 0) first = x;
        last = x;
      }
    }
    if (first < 0) {
      out_spans[y] = {255U, 0U};
    } else {
      out_spans[y] = {
          static_cast<uint8_t>(std::max(0, first - 1)),
          static_cast<uint8_t>(std::min(w - 1, last + 1)),
      };
    }
  }
}

LATTER_WX_NOINLINE bool ensure_cloud_slab() noexcept {
  auto &bank = volumetric_cloud_bank();
  if (bank.slab != nullptr) return true;
  bank.slab = static_cast<CloudTexel *>(ui_psram_malloc(kCloudSlabTexels * sizeof(CloudTexel)));
  bank.cumulus_mask = 0U;
  bank.cirrus_mask = 0U;
  return bank.slab != nullptr;
}

LATTER_WX_NOINLINE const CloudTexel *ensure_cumulus_sprite(
    int idx, const CloudRowSpan **out_spans = nullptr) noexcept {
  if (!ensure_cloud_slab()) return nullptr;
  auto &bank = volumetric_cloud_bank();
  const int slot = idx & 3;
  const uint8_t bit = static_cast<uint8_t>(1U << slot);
  if ((bank.cumulus_mask & bit) == 0U) {
    bake_cumulus_sprite(bank.cumulus_mut(slot), slot, 101 + slot * 37);
    compute_cloud_row_spans(bank.cumulus(slot), kCumulusW, kCumulusH, bank.cumulus_spans[slot]);
    bank.cumulus_mask = static_cast<uint8_t>(bank.cumulus_mask | bit);
  }
  if (out_spans != nullptr) *out_spans = bank.cumulus_spans[slot];
  return bank.cumulus(slot);
}

LATTER_WX_NOINLINE const CloudTexel *ensure_cirrus_sprite(
    int idx, const CloudRowSpan **out_spans = nullptr) noexcept {
  if (!ensure_cloud_slab()) return nullptr;
  auto &bank = volumetric_cloud_bank();
  const int slot = idx & 1;
  const uint8_t bit = static_cast<uint8_t>(1U << slot);
  if ((bank.cirrus_mask & bit) == 0U) {
    bake_cirrus_sprite(bank.cirrus_mut(slot), slot == 0 ? 503 : 719, slot == 0 ? -0.14f : 0.10f);
    compute_cloud_row_spans(bank.cirrus(slot), kCirrusW, kCirrusH, bank.cirrus_spans[slot]);
    bank.cirrus_mask = static_cast<uint8_t>(bank.cirrus_mask | bit);
  }
  if (out_spans != nullptr) *out_spans = bank.cirrus_spans[slot];
  return bank.cirrus(slot);
}

struct CloudTintSpec {
  UiColor base;
  UiColor mid;
  UiColor top;
  UiColor rim;
  uint8_t rim_q8;
};

// Q4 bilinear-filtered Q8 integer runtime sprite blitter with per-row non-empty span clipping
// and 1D vertical pre-blending on stack (960 B total stack, zero float per pixel, bit-identical).
LATTER_WX_NOINLINE void blit_volumetric_cloud_sprite(
    Rgb565Surface &it, uint16_t *fb,
    const CloudTexel *src, int src_w, int src_h,
    const CloudRowSpan *spans,
    int dst_x, int dst_y, int dst_w, int dst_h,
    bool flip_x, int opacity_q8, const CloudTintSpec &tint) {
  static_assert(kCumulusW <= 160 && kCirrusW <= 160);
  if (src == nullptr || dst_w <= 0 || dst_h <= 0 || opacity_q8 <= 2 || src_w > 160) return;
  const int y_lo = std::max(clip_y0(), dst_y);
  const int y_hi = std::min(clip_y1(), dst_y + dst_h - 1);
  if (y_lo > y_hi || dst_x + dst_w <= 0 || dst_x >= SCREEN_W) return;

  // Build 64-entry panel-compensated RGB565 tint LUT on stack (320 B total)
  uint16_t lut_hw[64];
  uint8_t lut_r5[64];
  uint8_t lut_g6[64];
  uint8_t lut_b5[64];
  const float rim_str = static_cast<float>(tint.rim_q8) * (1.0f / 256.0f);
  for (int i = 0; i < 64; ++i) {
    const float l = static_cast<float>(i) * (1.0f / 63.0f);
    UiColor c = (l < 0.50f)
        ? lerp_color(tint.base, tint.mid, l * 2.0f)
        : lerp_color(tint.mid, tint.top, (l - 0.50f) * 2.0f);
    if (rim_str > 0.01f && l > 0.64f) {
      const float rt = wx_smoothstep(0.64f, 0.96f, l) * rim_str;
      c = lerp_color(c, tint.rim, rt);
    }
    const UiColor mc = map_panel_color(c);
    lut_hw[i] = encode_hw_rgb565_unmapped(mc);
    lut_r5[i] = static_cast<uint8_t>(mc.r >> 3);
    lut_g6[i] = static_cast<uint8_t>(mc.g >> 2);
    lut_b5[i] = static_cast<uint8_t>(mc.b >> 3);
  }

  static constexpr int8_t kBayer2x2[4] = {-2, 2, 1, -1};
  const int32_t max_sx_fp = static_cast<int32_t>(src_w - 1) << 16;
  const int32_t max_sy_fp = static_cast<int32_t>(src_h - 1) << 16;
  const int32_t dx_fp = (dst_w > 1) ? (max_sx_fp / (dst_w - 1)) : 0;
  const int32_t dy_fp = (dst_h > 1) ? (max_sy_fp / (dst_h - 1)) : 0;
  const int endian_mode = (fb != nullptr) ? active_frame_endian_mode() : 0;
  uint16_t v_alpha[160];
  uint16_t v_light[160];

  for (int py = y_lo; py <= y_hi; ++py) {
    int x0 = std::max(0, dst_x);
    int x1 = std::min(SCREEN_W - 1, dst_x + dst_w - 1);
#if LATTER_ROUND_DISPLAY
    const int hw = circle_half_span(py, 5);
    if (hw <= 0) continue;
    x0 = std::max(x0, SCREEN_CX - hw);
    x1 = std::min(x1, SCREEN_CX + hw);
#endif
    if (x0 > x1) continue;

    const int32_t sy_fp = std::clamp<int32_t>(static_cast<int32_t>(py - dst_y) * dy_fp, 0, max_sy_fp);
    const int sy0 = static_cast<int>(sy_fp >> 16);
    const int sy1 = std::min<int>(src_h - 1, sy0 + 1);
    const int wy = static_cast<int>((sy_fp >> 12) & 15);
    const int iwy = 16 - wy;

    if (spans != nullptr) {
      const int span_min = std::min<int>(spans[sy0].x_min, spans[sy1].x_min);
      const int span_max = std::max<int>(spans[sy0].x_max, spans[sy1].x_max);
      if (span_min > span_max) continue;
      if (dx_fp > 0) {
        const int32_t min_csx = std::max<int32_t>(0, (static_cast<int32_t>(span_min) - 1) << 16);
        const int32_t max_csx = std::min<int32_t>(max_sx_fp, ((static_cast<int32_t>(span_max) + 1) << 16) - 1);
        if (!flip_x) {
          x0 = std::max<int>(x0, dst_x + static_cast<int>(min_csx / dx_fp));
          x1 = std::min<int>(x1, dst_x + static_cast<int>(max_csx / dx_fp) + 1);
        } else {
          const int32_t d_lo = std::max<int32_t>(0, max_sx_fp - max_csx);
          const int32_t d_hi = std::max<int32_t>(0, max_sx_fp - min_csx);
          x0 = std::max<int>(x0, dst_x + static_cast<int>(d_lo / dx_fp));
          x1 = std::min<int>(x1, dst_x + static_cast<int>(d_hi / dx_fp) + 1);
        }
        if (x0 > x1) continue;
      }
    }

    const CloudTexel *row0 = src + static_cast<size_t>(sy0) * static_cast<size_t>(src_w);
    const CloudTexel *row1 = src + static_cast<size_t>(sy1) * static_cast<size_t>(src_w);
    const int32_t sx_step = flip_x ? -dx_fp : dx_fp;
    int32_t sx_fp = flip_x
        ? (max_sx_fp - static_cast<int32_t>(x0 - dst_x) * dx_fp)
        : (static_cast<int32_t>(x0 - dst_x) * dx_fp);
    const int by_idx = (py & 1) << 1;

    if (fb != nullptr) {
      const int32_t csx_first = std::clamp<int32_t>(sx_fp, 0, max_sx_fp);
      const int32_t csx_last = std::clamp<int32_t>(
          sx_fp + sx_step * static_cast<int32_t>(x1 - x0), 0, max_sx_fp);
      const int sx_lo = std::min<int>(static_cast<int>(csx_first >> 16), static_cast<int>(csx_last >> 16));
      const int sx_hi = std::min<int>(
          src_w - 1, std::max<int>(static_cast<int>(csx_first >> 16), static_cast<int>(csx_last >> 16)) + 1);
      for (int sx = sx_lo; sx <= sx_hi; ++sx) {
        const CloudTexel t0 = row0[sx];
        const CloudTexel t1 = row1[sx];
        v_alpha[sx] = static_cast<uint16_t>(static_cast<int>(t0.alpha) * iwy + static_cast<int>(t1.alpha) * wy);
        v_light[sx] = static_cast<uint16_t>(static_cast<int>(t0.light) * iwy + static_cast<int>(t1.light) * wy);
      }

      uint16_t *dst_row = fb + static_cast<size_t>(py) * static_cast<size_t>(SCREEN_W);
      for (int px = x0; px <= x1; ++px) {
        const int32_t c_sx = std::clamp<int32_t>(sx_fp, 0, max_sx_fp);
        sx_fp += sx_step;
        const int sx0 = static_cast<int>(c_sx >> 16);
        const int sx1 = std::min<int>(src_w - 1, sx0 + 1);
        const uint16_t va0 = v_alpha[sx0];
        const uint16_t va1 = v_alpha[sx1];
        if ((va0 | va1) == 0U) continue;

        const int wx = static_cast<int>((c_sx >> 12) & 15);
        const int iwx = 16 - wx;
        const int a_tex = (static_cast<int>(va0) * iwx + static_cast<int>(va1) * wx) >> 8;
        const int a = ((a_tex * opacity_q8) >> 8) + kBayer2x2[by_idx | (px & 1)];
        if (a <= 2) continue;

        const int l_tex = (static_cast<int>(v_light[sx0]) * iwx + static_cast<int>(v_light[sx1]) * wx) >> 8;
        const int li = std::clamp<int>(l_tex >> 2, 0, 63);
        if (a >= 250) {
          dst_row[px] = lut_hw[li];
        } else {
          const uint16_t dst = decode_fb_px_mode(dst_row[px], endian_mode);
          const int dr = (dst >> 11) & 0x1F;
          const int dg = (dst >> 5) & 0x3F;
          const int db = dst & 0x1F;
          const int inv = 256 - a;
          const uint16_t out565 = static_cast<uint16_t>(
              (((static_cast<int>(lut_r5[li]) * a + dr * inv) >> 8) << 11) |
              (((static_cast<int>(lut_g6[li]) * a + dg * inv) >> 8) << 5) |
              ((static_cast<int>(lut_b5[li]) * a + db * inv) >> 8));
          dst_row[px] = encode_fb_px_mode(out565, endian_mode);
        }
      }
    } else {
      for (int px = x0; px <= x1; ++px) {
        const int32_t c_sx = std::clamp<int32_t>(sx_fp, 0, max_sx_fp);
        sx_fp += sx_step;
        const int sx0 = static_cast<int>(c_sx >> 16);
        const CloudTexel t = row0[sx0];
        if (t.alpha <= 2U) continue;
        const int a_raw = (static_cast<int>(t.alpha) * opacity_q8) >> 8;
        if (a_raw <= 2) continue;
        const int a = (a_raw >= 254) ? 256 : a_raw;
        const int li = t.light >> 2;
        const UiColor c(static_cast<uint8_t>((lut_r5[li] << 3) | (lut_r5[li] >> 2)),
                        static_cast<uint8_t>((lut_g6[li] << 2) | (lut_g6[li] >> 4)),
                        static_cast<uint8_t>((lut_b5[li] << 3) | (lut_b5[li] >> 2)));
        blend_sky_pixel_q8(it, nullptr, px, py, c, a);
      }
    }
  }
}

// Subtle Breathing crepuscular Sun rays (D-107 approved default).
// Renders 9 gently rotating translucent light wedges behind clouds using tight per-ray
// triangle scanlines (<0.2 ms P4 / <0.4 ms S3) clipped to clip_y0..clip_y1.
LATTER_WX_NOINLINE void render_sun_crepuscular_rays(Rgb565Surface &it, uint16_t *fb,
                                                    int cel_cx, int cel_cy,
                                                    float phase_s, bool calm_cap) {
  if (cel_cx <= 0 || cel_cy <= 0) return;
  const int max_y_limit = calm_cap ? std::min(clip_y1(), (SCREEN_H * 45) / 100) : clip_y1();
  if (clip_y0() > max_y_limit) return;

  const float base_r = static_cast<float>(std::max(layout().celestial_r, 18));
  const float inner_r = static_cast<float>(std::max(layout().celestial_inner_r, 12)) * 0.55f;
  const float max_ray_len = std::min(base_r * 3.3f, static_cast<float>(SCREEN_MIN_DIM) * 0.28f);
  const float rot = phase_s * 0.045f;
  static constexpr int kRayCount = 9;
  const UiColor c_ray_inner(255, 242, 192);
  const UiColor c_ray_outer(255, 224, 145);

  for (int i = 0; i < kRayCount; ++i) {
    const float fi = static_cast<float>(i);
    const float ang = rot + (fi * (2.0f * PI_F / static_cast<float>(kRayCount))) +
                      fast_sin(fi * 2.1f) * 0.14f;
    const float pulse = 0.62f + 0.38f * fast_sin(phase_s * (0.55f + static_cast<float>(i % 3) * 0.18f) + fi * 1.9f);
    const float ray_len = max_ray_len * (0.85f + 0.26f * hash2d_01(i * 29 + 3, 17));
    const float half_spread = 0.105f * (0.80f + 0.38f * hash2d_01(i * 47 + 5, 23));
    const float tan_spread = std::tan(half_spread);
    const float peak_q8 = 27.0f * pulse;
    if (peak_q8 < 2.0f) continue;

    float sa = 0.0f, ca = 1.0f;
    fast_sincos(ang, sa, ca);
    float s1 = 0.0f, c1 = 1.0f, s2 = 0.0f, c2 = 1.0f;
    fast_sincos(ang - half_spread, s1, c1);
    fast_sincos(ang + half_spread, s2, c2);

    const float x1 = static_cast<float>(cel_cx) + c1 * ray_len;
    const float y1 = static_cast<float>(cel_cy) + s1 * ray_len;
    const float x2 = static_cast<float>(cel_cx) + c2 * ray_len;
    const float y2 = static_cast<float>(cel_cy) + s2 * ray_len;

    const int bx0 = std::max(0, static_cast<int>(std::floor(std::min({static_cast<float>(cel_cx), x1, x2}))));
    const int bx1 = std::min(SCREEN_W - 1, static_cast<int>(std::ceil(std::max({static_cast<float>(cel_cx), x1, x2}))));
    const int by0 = std::max(clip_y0(), static_cast<int>(std::floor(std::min({static_cast<float>(cel_cy), y1, y2}))));
    const int by1 = std::min(max_y_limit, static_cast<int>(std::ceil(std::max({static_cast<float>(cel_cy), y1, y2}))));
    if (bx0 > bx1 || by0 > by1) continue;

    const float inv_span = 1.0f / std::max(1.0f, ray_len - inner_r);
    for (int py = by0; py <= by1; ++py) {
      const float rdy = static_cast<float>(py - cel_cy);
      int rx0 = bx0, rx1 = bx1;
#if LATTER_ROUND_DISPLAY
      const int hw = circle_half_span(py, 5);
      if (hw <= 0) continue;
      rx0 = std::max(rx0, SCREEN_CX - hw);
      rx1 = std::min(rx1, SCREEN_CX + hw);
#endif
      for (int px = rx0; px <= rx1; ++px) {
        const float rdx = static_cast<float>(px - cel_cx);
        const float along = rdx * ca + rdy * sa;
        if (along <= inner_r || along >= ray_len) continue;
        const float half_w = along * tan_spread;
        const float perp = std::fabs(-rdx * sa + rdy * ca);
        if (perp >= half_w) continue;

        const float ang_u = perp / std::max(0.5f, half_w);
        const float ang_w = 1.0f - ang_u * ang_u;
        const float rad_u = (along - inner_r) * inv_span;
        const float rad_w = (1.0f - rad_u) * (1.0f - rad_u);
        const int a_q8 = static_cast<int>(peak_q8 * ang_w * rad_w);
        if (a_q8 <= 1) continue;
        const UiColor rc = (rad_u < 0.45f) ? c_ray_inner : c_ray_outer;
        blend_sky_pixel_q8(it, fb, px, py, rc, a_q8);
      }
    }
  }
}

CloudTintSpec resolve_cloud_tint(const WeatherCondFlags &f, bool is_night, float flash_glow) noexcept {
  CloudTintSpec t{};
  if (is_night) {
    if (f.is_partly || f.is_clear_day || f.is_clear_sky_night || f.is_windy) {
      t = {UiColor(28, 42, 68), UiColor(56, 78, 112), UiColor(108, 138, 178), UiColor(180, 208, 242), 128U};
    } else if (f.is_snow_precip) {
      t = {UiColor(26, 40, 62), UiColor(50, 70, 98), UiColor(94, 118, 150), UiColor(168, 196, 228), 92U};
    } else if (f.is_rain_precip || f.is_storm || f.is_hail_precip) {
      t = {UiColor(16, 24, 38), UiColor(32, 44, 64), UiColor(56, 72, 98), UiColor(114, 138, 174), 52U};
    } else {
      t = {UiColor(26, 38, 58), UiColor(50, 68, 94), UiColor(86, 108, 138), UiColor(138, 164, 198), 64U};
    }
  } else {
    if (f.is_partly || f.is_clear_day || f.is_windy) {
      // Sky-infused luminous ambient shadows with crisp sunlit cumulus crest rim
      t = {UiColor(74, 104, 140), UiColor(158, 182, 208), UiColor(238, 245, 252), UiColor(255, 245, 218), 144U};
    } else if (f.is_snow_precip) {
      t = {UiColor(56, 78, 106), UiColor(108, 132, 160), UiColor(184, 202, 222), UiColor(232, 242, 255), 88U};
    } else if (f.is_storm || f.is_pouring_precip || f.is_hail_precip) {
      t = {UiColor(18, 26, 40), UiColor(36, 48, 66), UiColor(68, 84, 106), UiColor(136, 160, 192), 50U};
    } else if (f.is_rain_precip) {
      t = {UiColor(28, 40, 58), UiColor(56, 74, 96), UiColor(98, 118, 142), UiColor(160, 182, 208), 60U};
    } else if (f.is_fog_mist) {
      t = {UiColor(70, 86, 104), UiColor(112, 128, 146), UiColor(162, 176, 190), UiColor(216, 226, 236), 60U};
    } else {
      t = {UiColor(60, 76, 98), UiColor(110, 126, 148), UiColor(172, 188, 206), UiColor(222, 234, 246), 84U};
    }
  }

  // Internal cloud-to-cloud electric-blue illumination during thunderstorm pulses
  if (flash_glow > 0.02f) {
    const float g = std::clamp(flash_glow, 0.0f, 1.0f);
    t.base = lerp_color(t.base, UiColor(96, 138, 212), g * 0.55f);
    t.mid  = lerp_color(t.mid,  UiColor(154, 194, 250), g * 0.72f);
    t.top  = lerp_color(t.top,  UiColor(218, 236, 255), g * 0.65f);
    t.rim  = lerp_color(t.rim,  UiColor(224, 242, 255), g * 0.90f);
    t.rim_q8 = static_cast<uint8_t>(std::min<int>(255, static_cast<int>(t.rim_q8) + static_cast<int>(g * 165.0f)));
  }
  return t;
}

struct CloudDeckLayer {
  uint8_t sprite_idx;
  bool flip_x;
  float x0_frac;
  float y_frac;
  float w_frac;
  float cycle_hz;
  float gust_amp;
  float gust_rad_s;
  float gust_phase;
  uint16_t opacity_q8;
  uint8_t depth_q8;
};

inline void fnv1a_mix_u32(uint32_t &h, uint32_t v) noexcept {
  h ^= (v & 0xFFU);
  h *= 16777619U;
  h ^= ((v >> 8) & 0xFFU);
  h *= 16777619U;
  h ^= ((v >> 16) & 0xFFU);
  h *= 16777619U;
  h ^= ((v >> 24) & 0xFFU);
  h *= 16777619U;
}

void compute_active_cloud_layout(const WeatherCondFlags &f, bool is_night,
                                 double phase_s, float par_x, float par_y,
                                 CloudFramePlan &out) noexcept {
  out = CloudFramePlan{};
  const bool want_cirrus =
      (f.is_clear_day || f.is_partly || f.is_windy) &&
      !f.is_rain_precip && !f.is_storm && !f.is_snow_precip && !f.is_hail_precip;

  // Select active cumulus deck before allocating/baking any PSRAM cloud sprites (0 ms / 0 KB on Clear Night & Fog).
  // Single-belt circularly-staggered wind conveyors + bounded per-cloud gust modulation (D-133):
  // every cloud in a deck shares one prevailing wind cycle_hz with equidistant circular x0_frac stagger,
  // cohesive single-belt y_frac heights, and per-condition off-screen wrap breathing space so clouds
  // never stack vertically into two co-moving upper/lower rows or clump onto one side.
  static constexpr int kAspectPct[4] = {56, 54, 52, 48};
  static constexpr CloudDeckLayer kPartlyLayers[4] = {
      {3, false, 0.08f, 0.05f, 0.44f, 1.0f / 150.0f, 0.018f, 0.061f, 0.3f, 236, 192},
      {2, true,  0.58f, 0.08f, 0.42f, 1.0f / 150.0f, 0.018f, 0.073f, 2.4f, 240, 208},
      {0, false, 0.33f, 0.10f, 0.48f, 1.0f / 150.0f, 0.018f, 0.053f, 4.1f, 256, 255},
      {1, false, 0.83f, 0.12f, 0.45f, 1.0f / 150.0f, 0.018f, 0.067f, 5.5f, 254, 246},
  };
  static constexpr CloudDeckLayer kCloudyLayers[5] = {
      {3, false, 0.24f, 0.02f, 0.58f, 1.0f / 175.0f, 0.016f, 0.057f, 0.5f, 236, 192},
      {1, true,  0.64f, 0.05f, 0.55f, 1.0f / 175.0f, 0.016f, 0.071f, 2.1f, 240, 208},
      {0, false, 0.04f, 0.07f, 0.56f, 1.0f / 175.0f, 0.018f, 0.049f, 3.8f, 254, 238},
      {3, true,  0.44f, 0.10f, 0.60f, 1.0f / 175.0f, 0.016f, 0.063f, 1.3f, 256, 250},
      {2, false, 0.84f, 0.08f, 0.54f, 1.0f / 175.0f, 0.018f, 0.053f, 5.0f, 252, 255},
  };
  static constexpr CloudDeckLayer kStormLayers[4] = {
      {3, false, 0.08f, -0.02f, 0.66f, 1.0f / 135.0f, 0.018f, 0.083f, 0.4f, 244, 196},
      {1, true,  0.58f,  0.02f, 0.64f, 1.0f / 135.0f, 0.018f, 0.097f, 2.6f, 248, 216},
      {3, true,  0.33f,  0.05f, 0.63f, 1.0f / 135.0f, 0.020f, 0.071f, 4.2f, 256, 242},
      {0, false, 0.83f,  0.07f, 0.66f, 1.0f / 135.0f, 0.018f, 0.089f, 1.5f, 256, 255},
  };
  static constexpr CloudDeckLayer kSnowLayers[3] = {
      {3, false, 0.100f, 0.01f, 0.60f, 1.0f / 180.0f, 0.020f, 0.053f, 0.7f, 228, 212},
      {0, true,  0.433f, 0.06f, 0.56f, 1.0f / 180.0f, 0.020f, 0.067f, 2.9f, 242, 240},
      {1, false, 0.767f, 0.09f, 0.54f, 1.0f / 180.0f, 0.020f, 0.059f, 4.8f, 238, 255},
  };
  static constexpr CloudDeckLayer kWindyLayers[2] = {
      {1, false, 0.08f, 0.07f, 0.48f, 1.0f / 30.0f, 0.018f, 0.190f, 0.5f, 232, 236},
      {2, true,  0.58f, 0.12f, 0.44f, 1.0f / 30.0f, 0.018f, 0.230f, 3.1f, 226, 250},
  };

  const CloudDeckLayer *deck = nullptr;
  int deck_n = 0;
  float speed_mul = 1.0f;
  float wrap_extra_frac = 0.0f;
  bool clamp_to_calm = false;

  if (f.is_rain_precip || f.is_storm || f.is_hail_precip) {
    deck = kStormLayers;
    deck_n = 4;
    speed_mul = (f.is_storm || f.is_pouring_precip || f.is_hail_precip) ? 1.18f : 1.0f;
    wrap_extra_frac = 0.08f;
  } else if (f.is_snow_precip) {
    deck = kSnowLayers;
    deck_n = 3;
    wrap_extra_frac = 0.18f;
  } else if (f.is_overcast_canopy) {
    deck = kCloudyLayers;
    deck_n = 5;
    wrap_extra_frac = 0.16f;
    clamp_to_calm = true;
  } else if (f.is_partly) {
    deck = kPartlyLayers;
    deck_n = 4;
    wrap_extra_frac = 0.56f;
    clamp_to_calm = true;
  } else if (f.is_windy) {
    deck = kWindyLayers;
    deck_n = 2;
    wrap_extra_frac = 0.24f;
  }
  if (!want_cirrus && (deck == nullptr || deck_n <= 0)) return;

  const int calm_max_y = (SCREEN_H * 45) / 100;
  static constexpr int kEdgePad = 8;
  uint32_t h = 2166136261U;

  if (want_cirrus) {
    const int cirrus_n = f.is_windy ? 3 : 2;
    const float c_cycle_hz = f.is_windy ? (1.0f / 46.0f) : (1.0f / 280.0f);
    const int c_op = f.is_clear_day ? 74 : (f.is_windy ? 92 : (is_night ? 52 : 66));
    out.cirrus_n = static_cast<uint8_t>(cirrus_n);
    fnv1a_mix_u32(h, static_cast<uint32_t>(cirrus_n));
    for (int i = 0; i < cirrus_n; ++i) {
      const int cw = std::max<int>(72, static_cast<int>(static_cast<float>(SCREEN_W) * (0.50f + 0.16f * hash2d_01(i * 41 + 9, 13))));
      int ch = std::max<int>(18, (cw * kCirrusH) / kCirrusW);
      if (f.is_windy) ch = (ch * 4) / 5;
      const float span = static_cast<float>(SCREEN_W + cw + kEdgePad * 2) + static_cast<float>(SCREEN_W) * 0.25f;
      const double c_x0 = 0.19 + static_cast<double>(i) * (1.0 / static_cast<double>(cirrus_n));
      const double par_u = static_cast<double>(par_x * 0.18f) / static_cast<double>(span);
      const double raw_u = c_x0 + phase_s * static_cast<double>(c_cycle_hz) + par_u;
      const float u = static_cast<float>(raw_u - std::floor(raw_u));
      const int x = static_cast<int>(u * span) - cw - kEdgePad;
      int y = static_cast<int>(static_cast<float>(SCREEN_H) * (0.04f + static_cast<float>(i) * 0.065f) + par_y * 0.12f);
      if (y + ch > calm_max_y) y = std::max<int>(0, calm_max_y - ch);
      out.cirrus[i] = {
          static_cast<int16_t>(x), static_cast<int16_t>(y),
          static_cast<int16_t>(cw), static_cast<int16_t>(ch),
          static_cast<uint8_t>(i), 255U,
          static_cast<uint16_t>(c_op), (i & 1) != 0,
      };
      if (y + ch > 0 && x + cw > 0 && x < SCREEN_W) {
        out.max_y1 = std::max<int16_t>(out.max_y1, static_cast<int16_t>(std::min<int>(SCREEN_H - 1, y + ch - 1)));
      }
      const int hash_x = (x >= SCREEN_W) ? SCREEN_W : x;
      fnv1a_mix_u32(h, (static_cast<uint32_t>(static_cast<uint16_t>(hash_x)) << 16) |
                       static_cast<uint32_t>(static_cast<uint16_t>(y)));
    }
  }

  if (deck != nullptr && deck_n > 0) {
    out.cumulus_n = static_cast<uint8_t>(deck_n);
    fnv1a_mix_u32(h, static_cast<uint32_t>(deck_n) << 8);
    const float breeze_t = static_cast<float>(std::fmod(phase_s, 6283.185307179586));
    const float wrap_extra = static_cast<float>(SCREEN_W) * wrap_extra_frac;
    for (int i = 0; i < deck_n; ++i) {
      const CloudDeckLayer &L = deck[i];
      const float depth_f = static_cast<float>(L.depth_q8) * (1.0f / 255.0f);
      const int cw = std::max<int>(72, static_cast<int>(static_cast<float>(SCREEN_W) * L.w_frac));
      int ch = std::max<int>(28, (cw * kAspectPct[L.sprite_idx & 3]) / 100);
      if (f.is_windy) ch = (ch * 4) / 5;
      if (clamp_to_calm && ch > (SCREEN_H * 28) / 100) ch = (SCREEN_H * 28) / 100;

      // Smooth full-width off-screen wrap with per-condition wrap breathing space (0% edge pop-in)
      const float span = static_cast<float>(SCREEN_W + cw + kEdgePad * 2) + wrap_extra;
      const double breeze = static_cast<double>(L.gust_amp) *
                            static_cast<double>(fast_sin(breeze_t * L.gust_rad_s + L.gust_phase));
      const double par_u = static_cast<double>(par_x * (0.20f + 0.45f * depth_f)) / static_cast<double>(span);
      const double raw_u = static_cast<double>(L.x0_frac) + phase_s * static_cast<double>(L.cycle_hz * speed_mul) + breeze + par_u;
      const float u = static_cast<float>(raw_u - std::floor(raw_u));
      const int x = static_cast<int>(u * span) - cw - kEdgePad;
      int y = static_cast<int>(static_cast<float>(SCREEN_H) * L.y_frac + par_y * (0.15f + 0.30f * depth_f));
      if (clamp_to_calm && (y + ch > calm_max_y)) y = std::max<int>(0, calm_max_y - ch);

      out.cumulus[i] = {
          static_cast<int16_t>(x), static_cast<int16_t>(y),
          static_cast<int16_t>(cw), static_cast<int16_t>(ch),
          L.sprite_idx, L.depth_q8, L.opacity_q8, L.flip_x,
      };
      if (y + ch > 0 && x + cw > 0 && x < SCREEN_W) {
        out.max_y1 = std::max<int16_t>(out.max_y1, static_cast<int16_t>(std::min<int>(SCREEN_H - 1, y + ch - 1)));
      }
      const int hash_x = (x >= SCREEN_W) ? SCREEN_W : x;
      fnv1a_mix_u32(h, (static_cast<uint32_t>(static_cast<uint16_t>(hash_x)) << 16) |
                       static_cast<uint32_t>(static_cast<uint16_t>(y)));
    }
  }
  out.pose_hash = (h == 0U) ? 1U : h;
}

LATTER_WX_NOINLINE void render_volumetric_clouds_plan(Rgb565Surface &it, uint16_t *fb,
                                                      const WeatherCondFlags &f, bool is_night,
                                                      float storm_cloud_glow,
                                                      const CloudFramePlan &plan) {
  if (!plan.has_any()) return;
  const CloudTintSpec pal = resolve_cloud_tint(f, is_night, storm_cloud_glow);

  // 1. Delicate high-altitude wispy cirrus ribbons (Clear Day / Partly Cloudy / Windy)
  if (plan.cirrus_n > 0U) {
    const CloudTintSpec c_tint = {pal.mid, pal.top, pal.top, pal.rim, 128U};
    for (uint8_t i = 0; i < plan.cirrus_n; ++i) {
      const CloudSpritePlacement &p = plan.cirrus[i];
      const CloudRowSpan *spans = nullptr;
      const CloudTexel *cirrus_src = ensure_cirrus_sprite(p.sprite_idx, &spans);
      if (cirrus_src == nullptr) continue;
      blit_volumetric_cloud_sprite(it, fb, cirrus_src, kCirrusW, kCirrusH, spans,
                                   p.x, p.y, p.cw, p.ch, p.flip_x, p.opacity_q8, c_tint);
    }
  }

  // 2. Parallax sculpted cauliflower cumulus / billowed bank decks
  for (uint8_t i = 0; i < plan.cumulus_n; ++i) {
    const CloudSpritePlacement &p = plan.cumulus[i];
    const CloudRowSpan *spans = nullptr;
    const CloudTexel *cumulus_src = ensure_cumulus_sprite(p.sprite_idx, &spans);
    if (cumulus_src == nullptr) continue;
    const float depth_f = static_cast<float>(p.depth_q8) * (1.0f / 255.0f);
    CloudTintSpec lt = pal;
    lt.base = lerp_color(pal.base, pal.mid, (1.0f - depth_f) * 0.45f);
    lt.top  = lerp_color(pal.mid, pal.top, depth_f);
    blit_volumetric_cloud_sprite(it, fb, cumulus_src, kCumulusW, kCumulusH, spans,
                                 p.x, p.y, p.cw, p.ch, p.flip_x, p.opacity_q8, lt);
  }
}

// 5-layer opposed-parallax translucent Gaussian mist strata (D-107) with 1D coarse horizontal LUT.
LATTER_WX_NOINLINE void render_fog_strata_fx(Rgb565Surface &it, uint16_t *fb, bool is_night,
                                             float phase_s, float par_x, float par_y) {
  const UiColor fog_c = is_night ? UiColor(126, 150, 180) : UiColor(220, 232, 242);
  const UiColor mfog = map_panel_color(fog_c);
  const int sr5 = mfog.r >> 3, sg6 = mfog.g >> 2, sb5 = mfog.b >> 3;
  const int endian_mode = (fb != nullptr) ? active_frame_endian_mode() : 0;
  const float dp_s = static_cast<float>(SCREEN_MIN_DIM) * (1.0f / 480.0f);
  const float w_f = static_cast<float>(SCREEN_W);
  static constexpr int kFogLutN = (SCREEN_W >> 2) + 3;
  uint8_t wx_q8[kFogLutN];

  for (int i = 0; i < 5; ++i) {
    const float dir = (i & 1) ? -1.0f : 1.0f;
    const float speed = (6.0f + static_cast<float>(i) * 3.2f) * dir;
    const int band_cy = static_cast<int>(static_cast<float>(SCREEN_H) * (0.18f + static_cast<float>(i) * 0.145f) +
                                         par_y * (0.18f + 0.06f * static_cast<float>(i)));
    const int half_h = std::max(14, static_cast<int>(static_cast<float>(SCREEN_H) * (0.095f + static_cast<float>(i & 1) * 0.03f)));
    const int y_lo = std::max(clip_y0(), band_cy - half_h);
    const int y_hi = std::min(clip_y1(), band_cy + half_h);
    if (y_lo > y_hi) continue;

    const float drift = fast_sin(phase_s * 0.18f * dir + static_cast<float>(i) * 1.7f) * (w_f * 0.18f) +
                        std::fmod(phase_s * speed * dp_s, w_f) + par_x * (0.22f + 0.08f * static_cast<float>(i));
    const float peak_q8 = (is_night ? 34.0f : 54.0f) + static_cast<float>(i) * 6.0f;
    const float inv_hh = 1.0f / static_cast<float>(half_h);
    const float inv_rx = 1.0f / (w_f * 0.62f);
    const float cx_a = w_f * 0.5f + drift;
    const float cx_b = (cx_a > w_f * 0.5f) ? (cx_a - w_f) : (cx_a + w_f);

    for (int q = 0; q < kFogLutN; ++q) {
      const float xf = static_cast<float>(q << 2);
      const float u1 = (xf - cx_a) * inv_rx;
      const float u2 = (xf - cx_b) * inv_rx;
      float wx = 0.0f;
      if (std::fabs(u1) < 1.0f) { const float t = 1.0f - u1 * u1; wx += t * t; }
      if (std::fabs(u2) < 1.0f) { const float t = 1.0f - u2 * u2; wx += t * t; }
      wx_q8[q] = static_cast<uint8_t>(std::min<int>(255, static_cast<int>(std::min(1.0f, wx) * 255.0f + 0.5f)));
    }

    for (int py = y_lo; py <= y_hi; ++py) {
      const float vy = static_cast<float>(py - band_cy) * inv_hh;
      const float wy = (1.0f - vy * vy);
      if (wy <= 0.02f) continue;
      const int row_peak_i = static_cast<int>(peak_q8 * wy * wy + 0.5f);
      if (row_peak_i < 2) continue;

      int x0 = 0, x1 = SCREEN_W - 1;
#if LATTER_ROUND_DISPLAY
      const int hw = circle_half_span(py, 5);
      if (hw <= 0) continue;
      x0 = std::max(0, SCREEN_CX - hw);
      x1 = std::min(SCREEN_W - 1, SCREEN_CX + hw);
#endif
      if (fb != nullptr) {
        uint16_t *dst_row = fb + static_cast<size_t>(py) * static_cast<size_t>(SCREEN_W);
        for (int px = x0; px <= x1; ++px) {
          const int q = px >> 2;
          const int rem = px & 3;
          const int wx_i = (static_cast<int>(wx_q8[q]) * (4 - rem) + static_cast<int>(wx_q8[q + 1]) * rem) >> 2;
          const int a_q8 = (row_peak_i * wx_i) >> 8;
          if (a_q8 > 1) blend_fb_px_mapped_q8(dst_row[px], sr5, sg6, sb5, a_q8, endian_mode);
        }
      } else {
        for (int px = x0; px <= x1; ++px) {
          const int q = px >> 2;
          const int rem = px & 3;
          const int wx_i = (static_cast<int>(wx_q8[q]) * (4 - rem) + static_cast<int>(wx_q8[q + 1]) * rem) >> 2;
          const int a_q8 = (row_peak_i * wx_i) >> 8;
          if (a_q8 > 1) blend_sky_pixel_q8(it, nullptr, px, py, fog_c, a_q8);
        }
      }
    }
  }
}

struct WeatherSkyFadeState {
  float precip_alpha_scale = 1.0f;
  uint32_t last_eval_ms = 0U;
  bool calm_frame_rendered = false;
};

WeatherSkyFadeState &sky_fade_state() {
  static WeatherSkyFadeState st{};
  return st;
}

void step_weather_battery_fade(bool usb_connected, uint32_t now_ms, uint32_t latest_input_ms) {
  auto &st = sky_fade_state();
  const bool want_motion = battery_motion_allowed(usb_connected, now_ms, latest_input_ms);
  if (st.last_eval_ms == 0U) {
    st.last_eval_ms = (now_ms == 0U) ? 1U : now_ms;
    st.precip_alpha_scale = want_motion ? 1.0f : 0.0f;
    st.calm_frame_rendered = !want_motion;
    return;
  }
  const uint32_t raw_dt = now_ms - st.last_eval_ms;
  if (raw_dt == 0U) return;
  st.last_eval_ms = now_ms;
  const float dt_ms = static_cast<float>(std::min<uint32_t>(raw_dt, 180U));
  if (want_motion) {
    st.calm_frame_rendered = false;
    if (st.precip_alpha_scale < 1.0f) st.precip_alpha_scale = std::min(1.0f, st.precip_alpha_scale + dt_ms * (1.0f / 400.0f));
  } else if (st.precip_alpha_scale > 0.0f) {
    st.precip_alpha_scale = std::max(0.0f, st.precip_alpha_scale - dt_ms * (1.0f / 800.0f));
  }
}

uint32_t fnv1a_sky_str(std::string_view sv) noexcept {
  uint32_t h = 2166136261U;
  for (unsigned char ch : sv) { h ^= ch; h *= 16777619U; }
  return h;
}

// Retryable PSRAM static sky base & cloud-composite cache (1-slot S3 / 2-slot P4 LRU):
// retries on transient OOM instead of latching failure.
struct SkyBaseCacheSlot {
  PsramPhaseBuf buf{};
  bool valid = false, is_night = false, show_celestial = false, includes_clouds = false;
  uint32_t cond_hash = 0U;
  uint32_t cloud_pose_hash = 0U;
  uint32_t last_use = 0U;
  int16_t cel_cx = -1, cel_cy = -1;
  int16_t dirty_overlay_y1 = -1;
  uint8_t quantized_moon_phase = 255U, dim_mode = 255U;
};

struct SkyBaseCachePool {
  static constexpr int kSlotCap = (kSkyCacheActiveSlots > 0) ? kSkyCacheActiveSlots : 1;
  SkyBaseCacheSlot slots[kSlotCap]{};
  uint32_t use_seq = 0U;
};

SkyBaseCachePool &sky_base_cache_pool() {
  static SkyBaseCachePool pool{};
  return pool;
}

// Amortized 3-slice background cloud/ray composite staging for 2-slot high-PSRAM builds:
// spreads 8 Hz top-band cloud rebakes across 3 consecutive frames (<2.5 ms/frame) before
// O(1) buffer swap into the active composite slot, eliminating periodic multi-cloud frame spikes.
struct SkyCloudSliceStaging {
  static constexpr int kSlices = 3;
  PsramPhaseBuf buf{};
  bool active = false;
  bool lower_ready = false;
  uint8_t next_slice = 0U;
  uint32_t cond_hash = 0U;
  uint32_t target_pose_hash = 0U;
  bool is_night = false;
  bool show_celestial = false;
  bool has_rays = false;
  float ray_phase_s = 0.0f;
  int16_t cel_cx = -1, cel_cy = -1;
  int16_t prev_dirty_y1 = -1;
  int16_t restore_y1 = -1;
  int16_t new_overlay_y1 = -1;
  uint8_t quantized_moon_phase = 255U;
  uint8_t dim_mode = 255U;
  CloudFramePlan plan{};
};

SkyCloudSliceStaging &sky_cloud_slice_staging() {
  static SkyCloudSliceStaging st{};
  return st;
}

inline bool psram_phase_matches_fb(const void *buf_px, const void *match_fb) noexcept {
#if LATTER_FB_PPA
  if (buf_px == nullptr || match_fb == nullptr) return true;
  constexpr uintptr_t kPhaseAlign = (kPsramCacheLineAlign > 256U) ? kPsramCacheLineAlign : 256U;
  constexpr uintptr_t kMask = (kPhaseAlign - 1U) & ~static_cast<uintptr_t>(1U);
  return ((reinterpret_cast<uintptr_t>(buf_px) ^ reinterpret_cast<uintptr_t>(match_fb)) & kMask) == 0U;
#else
  (void)buf_px;
  (void)match_fb;
  return true;
#endif
}

WeatherCondFlags classify_weather_condition(std::string_view cond, bool is_night) noexcept {
  WeatherCondFlags f{};
  if (cond.empty() || cond == "neutral") return f;
  f.is_fog_mist = (cond.find("fog") != std::string_view::npos ||
                   cond.find("mist") != std::string_view::npos ||
                   cond.find("haze") != std::string_view::npos);
  f.is_windy = (cond.find("wind") != std::string_view::npos ||
                cond.find("breez") != std::string_view::npos);
  const bool is_clear_token = (cond == "sunny" || cond == "clear-day" || cond == "clear" ||
                               cond == "clearday" || cond == "clear-night" || cond == "clearnight");
  f.is_clear_day = (!is_night && is_clear_token);
  f.is_partly = (cond.find("partly") != std::string_view::npos ||
                 cond.find("mostlysunny") != std::string_view::npos ||
                 cond.find("partlysunny") != std::string_view::npos);
  f.is_storm = (cond.find("lightning") != std::string_view::npos ||
                cond.find("thunder") != std::string_view::npos);
  f.is_pouring_precip = (cond == "pouring" || cond.find("heavy") != std::string_view::npos);
  f.is_hail_precip = (cond.find("hail") != std::string_view::npos ||
                      cond.find("sleet") != std::string_view::npos ||
                      cond == "snowy-rainy");
  f.is_rain_precip = (!f.is_hail_precip &&
                      (cond.find("rain") != std::string_view::npos ||
                       cond.find("pouring") != std::string_view::npos ||
                       cond.find("drizzle") != std::string_view::npos));
  f.is_snow_precip = (!f.is_hail_precip && cond.find("snow") != std::string_view::npos);
  f.is_overcast_canopy =
      ((cond.find("cloud") != std::string_view::npos || cond.find("overcast") != std::string_view::npos) &&
       !f.is_partly) ||
      f.is_rain_precip || f.is_snow_precip || f.is_hail_precip;
  f.is_clear_sky_night = (is_night && is_clear_token);
  f.is_starry_night =
      (is_night && (f.is_clear_sky_night || f.is_partly ||
                    (f.is_windy && !f.is_overcast_canopy && !f.is_fog_mist && !f.is_storm)));
  return f;
}

bool resolve_effective_sky_cond(std::string_view sim_opt, std::string_view raw_cond,
                                std::string_view sun_state, std::string_view &out_cond,
                                bool &out_is_night) noexcept {
  const bool sim_active = (!sim_opt.empty() && sim_opt != "Live (Home Assistant)");
  const bool sun_ok = (!sun_state.empty() && sun_state != "unknown" && sun_state != "unavailable");
  if (!sun_ok && !sim_active) return false;
  out_cond = raw_cond;
  out_is_night = resolve_weather_is_night(out_cond, sun_state);
  resolve_weather_sim_view(sim_opt, out_cond, out_is_night);
  return true;
}

bool has_weather_motion_sv(std::string_view cond, bool is_night, uint32_t now_ms = 0) {
  const WeatherCondFlags f = classify_weather_condition(cond, is_night);
  if (f.is_rain_precip || f.is_snow_precip || f.is_hail_precip || f.is_storm || f.is_windy ||
      f.is_fog_mist || f.is_overcast_canopy || f.is_partly) {
    return true;
  }
  if (f.is_clear_sky_night) return is_night_meteor_active(now_ms);
  return f.is_clear_day;
}

bool has_fast_weather_motion_sv(std::string_view cond, bool is_night, uint32_t now_ms) {
  const WeatherCondFlags f = classify_weather_condition(cond, is_night);
  if (f.is_rain_precip || f.is_snow_precip || f.is_hail_precip || f.is_storm || f.is_windy) return true;
  if (f.is_starry_night) {
    return is_night_meteor_active(now_ms);
  }
  return false;
}

int compute_sky_base_max_lum_q8(std::string_view cond, bool is_night, bool show_celestial,
                                int wash_sheet_q8) noexcept {
  const bool eff_celestial = show_celestial && weather_condition_shows_celestial(cond, is_night);
  if (wash_sheet_q8 > 0 || eff_celestial) return 256;
  if (cond == "neutral") return is_night ? 40 : 112;
  const WeatherCondFlags f = classify_weather_condition(cond, is_night);
  if (is_night) {
    if (!f.is_fog_mist && !f.is_overcast_canopy && !f.is_storm && !f.is_partly &&
        !f.is_rain_precip && !f.is_snow_precip && !f.is_hail_precip && !f.is_windy) {
      return 44;
    }
    if (f.is_rain_precip || f.is_storm || f.is_hail_precip) {
      return 124;  // Provable night storm/rain/hail sky + cloud ceiling (<= 114 RGB)
    }
    return f.is_snow_precip ? 184 : 138;
  }
  if (f.is_clear_day && !f.is_fog_mist && !f.is_overcast_canopy && !f.is_storm && !f.is_partly &&
      !f.is_windy) {
    return 116;  // Provable Rec.709 ceiling for glare-free sapphire clear-day horizon (48, 112, 166)
  }
  if (f.is_storm || f.is_pouring_precip || f.is_hail_precip) {
    return 132;  // Provable daytime dark anvil canopy + slate horizon ceiling (<= 123 RGB)
  }
  return 256;
}

struct SkyStop {
  uint16_t pos_q8;  // 0..256
  UiColor col;
};

LATTER_WX_NOINLINE void bake_static_sky_base(Rgb565Surface &it, int cx, int cy, std::string_view cond, bool is_night,
                                             double moon_cycle, int cel_cx, int cel_cy, bool show_celestial) {
  const WeatherCondFlags f = classify_weather_condition(cond, is_night);
  const bool is_neutral = (cond.empty() || cond == "neutral");

  SkyStop stops[4] = {
      {0,   UiColor(10, 44, 92)},
      {108, UiColor(19, 68, 126)},
      {200, UiColor(32, 92, 148)},
      {256, UiColor(48, 112, 166)},
  };
  int n_stops = 4;

  if (is_night) {
    if (is_neutral) {
      stops[0] = {0, UiColor(2, 4, 11)};
      stops[1] = {132, UiColor(5, 11, 24)};
      stops[2] = {256, UiColor(10, 20, 40)};
      n_stops = 3;
    } else if (f.is_fog_mist) {
      stops[0] = {0, UiColor(9, 14, 23)};
      stops[1] = {133, UiColor(16, 23, 35)};
      stops[2] = {256, UiColor(24, 34, 48)};
      n_stops = 3;
    } else if (f.is_storm) {
      stops[0] = {0, UiColor(4, 6, 12)};
      stops[1] = {133, UiColor(8, 12, 22)};
      stops[2] = {256, UiColor(14, 19, 32)};
      n_stops = 3;
    } else if (f.is_pouring_precip) {
      stops[0] = {0, UiColor(4, 7, 14)};
      stops[1] = {140, UiColor(8, 13, 23)};
      stops[2] = {256, UiColor(13, 20, 33)};
      n_stops = 3;
    } else if (f.is_rain_precip) {
      stops[0] = {0, UiColor(5, 9, 17)};
      stops[1] = {140, UiColor(10, 16, 28)};
      stops[2] = {256, UiColor(16, 24, 38)};
      n_stops = 3;
    } else if (f.is_hail_precip) {
      stops[0] = {0, UiColor(6, 10, 19)};
      stops[1] = {140, UiColor(12, 19, 32)};
      stops[2] = {256, UiColor(19, 28, 44)};
      n_stops = 3;
    } else if (f.is_snow_precip) {
      stops[0] = {0, UiColor(7, 13, 25)};
      stops[1] = {140, UiColor(14, 23, 40)};
      stops[2] = {256, UiColor(22, 34, 54)};
      n_stops = 3;
    } else if (f.is_overcast_canopy) {
      stops[0] = {0, UiColor(6, 10, 18)};
      stops[1] = {140, UiColor(11, 17, 28)};
      stops[2] = {256, UiColor(17, 25, 38)};
      n_stops = 3;
    } else if (f.is_partly) {
      stops[0] = {0, UiColor(3, 6, 14)};
      stops[1] = {128, UiColor(7, 14, 28)};
      stops[2] = {256, UiColor(12, 23, 44)};
      n_stops = 3;
    } else if (f.is_windy) {
      stops[0] = {0, UiColor(2, 6, 15)};
      stops[1] = {133, UiColor(6, 14, 30)};
      stops[2] = {256, UiColor(12, 24, 46)};
      n_stops = 3;
    } else {
      stops[0] = {0, UiColor(2, 4, 11)};
      stops[1] = {123, UiColor(4, 9, 21)};
      stops[2] = {210, UiColor(7, 15, 32)};
      stops[3] = {256, UiColor(11, 22, 44)};
      n_stops = 4;
    }
  } else if (is_neutral) {
    stops[0] = {0, UiColor(12, 42, 84)};
    stops[1] = {128, UiColor(24, 66, 118)};
    stops[2] = {256, UiColor(40, 88, 138)};
    n_stops = 3;
  } else if (f.is_fog_mist) {
    stops[0] = {0, UiColor(34, 48, 64)};
    stops[1] = {133, UiColor(50, 66, 82)};
    stops[2] = {256, UiColor(66, 82, 98)};
    n_stops = 3;
  } else if (f.is_storm) {
    stops[0] = {0, UiColor(11, 16, 28)};
    stops[1] = {128, UiColor(19, 27, 42)};
    stops[2] = {256, UiColor(28, 38, 56)};
    n_stops = 3;
  } else if (f.is_pouring_precip) {
    stops[0] = {0, UiColor(11, 19, 32)};
    stops[1] = {140, UiColor(19, 30, 46)};
    stops[2] = {256, UiColor(28, 42, 60)};
    n_stops = 3;
  } else if (f.is_rain_precip) {
    stops[0] = {0, UiColor(15, 26, 42)};
    stops[1] = {133, UiColor(24, 40, 60)};
    stops[2] = {256, UiColor(36, 54, 76)};
    n_stops = 3;
  } else if (f.is_hail_precip) {
    stops[0] = {0, UiColor(17, 28, 44)};
    stops[1] = {133, UiColor(28, 42, 62)};
    stops[2] = {256, UiColor(42, 58, 80)};
    n_stops = 3;
  } else if (f.is_snow_precip) {
    stops[0] = {0, UiColor(20, 38, 64)};
    stops[1] = {133, UiColor(34, 56, 86)};
    stops[2] = {256, UiColor(52, 76, 108)};
    n_stops = 3;
  } else if (f.is_overcast_canopy) {
    stops[0] = {0, UiColor(26, 38, 56)};
    stops[1] = {128, UiColor(38, 54, 74)};
    stops[2] = {256, UiColor(52, 68, 88)};
    n_stops = 3;
  } else if (f.is_partly) {
    stops[0] = {0, UiColor(14, 44, 88)};
    stops[1] = {118, UiColor(24, 68, 118)};
    stops[2] = {210, UiColor(38, 88, 138)};
    stops[3] = {256, UiColor(52, 104, 152)};
    n_stops = 4;
  } else if (f.is_windy) {
    stops[0] = {0, UiColor(12, 46, 90)};
    stops[1] = {118, UiColor(22, 70, 122)};
    stops[2] = {210, UiColor(36, 92, 142)};
    stops[3] = {256, UiColor(52, 110, 158)};
    n_stops = 4;
  }

  const int h_m1 = std::max(1, SCREEN_H - 1);
  const int y_lo = std::max(0, clip_y0());
  const int y_hi = std::min(SCREEN_H - 1, clip_y1());
  for (int y = y_lo; y <= y_hi; y++) {
    const uint32_t pos_q8 = (static_cast<uint32_t>(y) * 256U) / static_cast<uint32_t>(h_m1);
    int seg = 0;
    while (seg + 2 < n_stops && pos_q8 > stops[seg + 1].pos_q8) ++seg;
    const uint32_t span = std::max<uint32_t>(1U, stops[seg + 1].pos_q8 - stops[seg].pos_q8);
    const uint32_t t_clamped = std::min<uint32_t>(256U, ((pos_q8 - stops[seg].pos_q8) * 256U) / span);
    const uint32_t inv_t = 256U - t_clamped;
    const UiColor row_a = stops[seg].col;
    const UiColor row_b = stops[seg + 1].col;
    const uint32_t r88 = static_cast<uint32_t>(row_a.r) * inv_t + static_cast<uint32_t>(row_b.r) * t_clamped;
    const uint32_t g88 = static_cast<uint32_t>(row_a.g) * inv_t + static_cast<uint32_t>(row_b.g) * t_clamped;
    const uint32_t b88 = static_cast<uint32_t>(row_a.b) * inv_t + static_cast<uint32_t>(row_b.b) * t_clamped;
#if LATTER_ROUND_DISPLAY
    if (y < 5 || y >= SCREEN_H - 5) { fast_hline(it, 0, y, SCREEN_W, kChromeShadow); continue; }
    const int hw = circle_half_span(y, 5);
    if (hw <= 0) { fast_hline(it, 0, y, SCREEN_W, kChromeShadow); continue; }
    const int lx = std::max(0, cx - hw), rx = std::min(SCREEN_W, cx + hw + 1);
    if (lx > 0) fast_hline(it, 0, y, lx, kChromeShadow);
    if (rx > lx) fast_hline_dither(it, lx, y, rx - lx, r88, g88, b88);
    if (rx < SCREEN_W) fast_hline(it, rx, y, SCREEN_W - rx, kChromeShadow);
#else
    fast_hline_dither(it, 0, y, SCREEN_W, r88, g88, b88);
#endif
  }

  if (f.is_starry_night) render_night_starfield_dome(it, cx, cy, cel_cx, cel_cy, show_celestial);
  if (show_celestial && cel_cx > 0 && cel_cy > 0 && weather_condition_shows_celestial(cond, is_night)) {
    if (is_night) {
      render_lunar_halo(it, cel_cx, cel_cy, layout().lunar_r, f.is_fog_mist, moon_cycle);
      render_lunar_disc(it, cel_cx, cel_cy, layout().lunar_r, moon_cycle);
      if (f.is_fog_mist) render_lunar_fog_veil(it, cel_cx, cel_cy, layout().lunar_r);
    } else {
      render_atmospheric_sun_base(it, cel_cx, cel_cy, f.is_fog_mist, f.is_partly);
    }
  }
}

SkyBaseCacheSlot *pick_sky_cache_victim_(SkyBaseCachePool &pool,
                                         const SkyBaseCacheSlot *pinned = nullptr,
                                         bool prefer_cloud_slot = false) noexcept {
  if (prefer_cloud_slot) {
    for (int i = 0; i < SkyBaseCachePool::kSlotCap; ++i) {
      SkyBaseCacheSlot &slot = pool.slots[i];
      if (&slot != pinned && slot.buf.px != nullptr && slot.includes_clouds) return &slot;
    }
  }
  for (int i = 0; i < SkyBaseCachePool::kSlotCap; ++i) {
    SkyBaseCacheSlot &slot = pool.slots[i];
    if (&slot != pinned && slot.buf.px != nullptr && !slot.valid) return &slot;
  }
  for (int i = 0; i < SkyBaseCachePool::kSlotCap; ++i) {
    SkyBaseCacheSlot &slot = pool.slots[i];
    if (&slot != pinned && slot.buf.px == nullptr) return &slot;
  }
  SkyBaseCacheSlot *victim = nullptr;
  for (int i = 0; i < SkyBaseCachePool::kSlotCap; ++i) {
    SkyBaseCacheSlot &slot = pool.slots[i];
    if (&slot == pinned) continue;
    if (victim == nullptr || slot.last_use < victim->last_use) victim = &slot;
  }
  return victim;
}

bool ensure_sky_cache_slot_buf_(SkyBaseCachePool &pool, SkyBaseCacheSlot *&victim,
                                size_t bytes, const void *match_fb,
                                const SkyBaseCacheSlot *pinned = nullptr) noexcept {
  if (victim == nullptr) return false;
  if (victim->buf.px != nullptr && !psram_phase_matches_fb(victim->buf.px, match_fb)) {
    ui_psram_phase_free(victim->buf);
    victim->valid = false;
  }
  if (victim->buf.px != nullptr) return true;
  if (LATTER_CHIP_P4 == 0 || bytes > 1536U * 1024U) {
    if (psram_headroom_below(bytes + 512U * 1024U, bytes + 64U * 1024U)) {
      evict_heavy_psram_caches();
      art_canvas_trim_to_one();
    }
    if (psram_headroom_below(bytes + 384U * 1024U, bytes + 64U * 1024U)) {
      art_canvas_drop_all();
    }
  }
  victim->buf = ui_psram_phase_alloc(bytes, match_fb, false);
  if (victim->buf.px == nullptr) {
    evict_heavy_psram_caches();
    art_canvas_drop_all();
    victim->buf = ui_psram_phase_alloc(bytes, match_fb, false);
  }
  if (victim->buf.px == nullptr) {
    evict_registered_psram_caches();
    victim->buf = ui_psram_phase_alloc(bytes, match_fb, false);
  }
  if (victim->buf.px == nullptr) {
    SkyBaseCacheSlot *fallback = nullptr;
    for (int i = 0; i < SkyBaseCachePool::kSlotCap; ++i) {
      SkyBaseCacheSlot &slot = pool.slots[i];
      if (&slot != pinned && slot.buf.px != nullptr &&
          (fallback == nullptr || slot.last_use < fallback->last_use)) {
        fallback = &slot;
      }
    }
    if (fallback != nullptr) victim = fallback;
  }
  victim->valid = false;
  return victim->buf.px != nullptr;
}

void blit_sky_slot_to_fb_(uint16_t *fb, const uint16_t *src_px, int cx, int wash_sheet_q8) noexcept {
  frame_base_claim();
  const int y0 = std::max(0, clip_y0()), y1 = std::min(SCREEN_H - 1, clip_y1());
  if (y0 > y1) return;
  if (wash_sheet_q8 > 0) {
    static constexpr int kFlashInset = LATTER_ROUND_DISPLAY ? 5 : 0;
    static constexpr UiColor kFlashCol = map_panel_color(UiColor{190, 220, 255});
    blend_psram_vertical_wash_fast(fb, src_px, y0, y1, kFlashCol.r, kFlashCol.g, kFlashCol.b,
                                   wash_sheet_q8, 152, kFlashInset, cx);
  } else {
#if LATTER_ROUND_DISPLAY
    for (int y = y0; y <= y1; ++y) {
      const int hw = circle_half_span(y, 0) + 2;
      const int x0 = std::max(0, SCREEN_CX - hw), x1 = std::min(SCREEN_W - 1, SCREEN_CX + hw);
      if (x0 <= x1) {
        const size_t off = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x0);
        std::memcpy(fb + off, src_px + off, static_cast<size_t>(x1 - x0 + 1) * sizeof(uint16_t));
      }
    }
#else
    blit_psram_band_fast(fb, src_px, y0, y1, true);
#endif
  }
}

SkyBaseCacheSlot *ensure_static_sky_base_slot_(
    Rgb565Surface &it, uint16_t *fb, int cx, int cy, std::string_view cond, bool is_night,
    double moon_cycle, int cel_cx, int cel_cy, bool show_celestial,
    uint32_t cond_hash, uint8_t quant_moon, uint8_t cur_dim_mode,
    int16_t key_cel_x, int16_t key_cel_y, size_t bytes) {
  auto &pool = sky_base_cache_pool();
  for (int i = 0; i < SkyBaseCachePool::kSlotCap; ++i) {
    SkyBaseCacheSlot &slot = pool.slots[i];
    if (slot.buf.px != nullptr && slot.valid && !slot.includes_clouds &&
        psram_phase_matches_fb(slot.buf.px, fb) &&
        slot.cond_hash == cond_hash && slot.is_night == is_night &&
        slot.show_celestial == show_celestial && slot.cel_cx == key_cel_x && slot.cel_cy == key_cel_y &&
        slot.quantized_moon_phase == quant_moon && slot.dim_mode == cur_dim_mode) {
      return &slot;
    }
  }
  SkyBaseCacheSlot *victim = pick_sky_cache_victim_(pool, nullptr, false);
  if (!ensure_sky_cache_slot_buf_(pool, victim, bytes, fb, nullptr)) return nullptr;
  const int saved_y0 = clip_y0(), saved_y1 = clip_y1();
  reset_clip_y_band();
  active_frame_buf16() = victim->buf.px;
  bake_static_sky_base(it, cx, cy, cond, is_night, moon_cycle, cel_cx, cel_cy, show_celestial);
  active_frame_buf16() = fb;
  set_clip_y_band(saved_y0, saved_y1);
#if !LATTER_ROUND_DISPLAY
  ui_psram_cache_writeback(victim->buf.px, bytes);
#endif
  victim->valid = true;
  victim->includes_clouds = false;
  victim->cloud_pose_hash = 0U;
  victim->cond_hash = cond_hash;
  victim->is_night = is_night;
  victim->show_celestial = show_celestial;
  victim->cel_cx = key_cel_x;
  victim->cel_cy = key_cel_y;
  victim->quantized_moon_phase = quant_moon;
  victim->dim_mode = cur_dim_mode;
  return victim;
}

void blit_or_bake_sky_base(Rgb565Surface &it, int cx, int cy, std::string_view cond, bool is_night,
                           double moon_cycle, int cel_cx, int cel_cy, bool show_celestial,
                           int wash_sheet_q8 = 0) {
  uint16_t *fb = active_frame_buf16();
  auto &pool = sky_base_cache_pool();
  const size_t bytes = static_cast<size_t>(SCREEN_W) * static_cast<size_t>(SCREEN_H) * sizeof(uint16_t);
  const bool cache_allowed = (fb != nullptr && kSkyCacheActiveSlots > 0 &&
                              sky_base_cache_allowed(SCREEN_W, SCREEN_H, LATTER_PSRAM_MB));

  const uint32_t cond_hash = fnv1a_sky_str(cond);
  const uint8_t quant_moon = (show_celestial && is_night)
      ? static_cast<uint8_t>(std::clamp<int>(static_cast<int>(std::lround(moon_cycle * 64.0)), 0, 64)) : 0U;
  const uint8_t cur_dim_mode = static_cast<uint8_t>(active_frame_endian_mode() & 0x0F);
  const int16_t key_cel_x = show_celestial ? static_cast<int16_t>(cel_cx) : static_cast<int16_t>(0);
  const int16_t key_cel_y = show_celestial ? static_cast<int16_t>(cel_cy) : static_cast<int16_t>(0);

  SkyBaseCacheSlot *hit = cache_allowed
      ? ensure_static_sky_base_slot_(it, fb, cx, cy, cond, is_night, moon_cycle, cel_cx, cel_cy,
                                     show_celestial, cond_hash, quant_moon, cur_dim_mode,
                                     key_cel_x, key_cel_y, bytes)
      : nullptr;

  if (hit != nullptr) {
    hit->last_use = ++pool.use_seq;
    blit_sky_slot_to_fb_(fb, hit->buf.px, cx, wash_sheet_q8);
  } else {
    frame_base_claim();
    bake_static_sky_base(it, cx, cy, cond, is_night, moon_cycle, cel_cx, cel_cy, show_celestial);
    if (wash_sheet_q8 > 0 && fb != nullptr) {
      static constexpr int kFlashInset = LATTER_ROUND_DISPLAY ? 5 : 0;
      static constexpr UiColor kFlashCol = map_panel_color(UiColor{190, 220, 255});
      blend_psram_vertical_wash_fast(fb, fb, clip_y0(), clip_y1(), kFlashCol.r, kFlashCol.g, kFlashCol.b,
                                     wash_sheet_q8, 152, kFlashInset, cx);
    }
  }
  backdrop_max_lum_q8() = compute_sky_base_max_lum_q8(cond, is_night, show_celestial, wash_sheet_q8);
}

// Zero-extra-PSRAM composite cache for [Static Sky Base + Crepuscular Rays + Volumetric Clouds]:
// - 2-slot builds (P4 32 MB): Slot A retains pure static sky base (Sun/Moon/stars), Slot B caches
//   [Slot A + Rays + Clouds] keyed on synchronized 8 Hz pose hash with top-band-only restore.
// - 1-slot builds (S3 8 MB / 1280x800): non-celestial/non-starry overcast & precip skies bake
//   [Gradient + Clouds] directly into Slot 0 (0 B extra PSRAM, top-band-only rebake on drift steps).
bool blit_or_bake_sky_with_clouds(Rgb565Surface &it, int cx, int cy, std::string_view cond,
                                  const WeatherCondFlags &f, bool is_night,
                                  double moon_cycle, int cel_cx, int cel_cy, bool show_celestial,
                                  bool has_crepuscular_rays, float ray_phase_s,
                                  const CloudFramePlan &cloud_plan) {
  uint16_t *fb = active_frame_buf16();
  if (fb == nullptr || kSkyCacheActiveSlots <= 0 ||
      !sky_base_cache_allowed(SCREEN_W, SCREEN_H, LATTER_PSRAM_MB) ||
      (!cloud_plan.has_any() && !has_crepuscular_rays)) {
    return false;
  }

  auto &pool = sky_base_cache_pool();
  const size_t row_bytes = static_cast<size_t>(SCREEN_W) * sizeof(uint16_t);
  const size_t bytes = static_cast<size_t>(SCREEN_H) * row_bytes;
  const uint32_t cond_hash = fnv1a_sky_str(cond);
  const uint8_t quant_moon = (show_celestial && is_night)
      ? static_cast<uint8_t>(std::clamp<int>(static_cast<int>(std::lround(moon_cycle * 64.0)), 0, 64)) : 0U;
  const uint8_t cur_dim_mode = static_cast<uint8_t>(active_frame_endian_mode() & 0x0F);
  const int16_t key_cel_x = show_celestial ? static_cast<int16_t>(cel_cx) : static_cast<int16_t>(0);
  const int16_t key_cel_y = show_celestial ? static_cast<int16_t>(cel_cy) : static_cast<int16_t>(0);

  for (int i = 0; i < SkyBaseCachePool::kSlotCap; ++i) {
    SkyBaseCacheSlot &slot = pool.slots[i];
    if (slot.buf.px != nullptr && slot.valid && slot.includes_clouds &&
        psram_phase_matches_fb(slot.buf.px, fb) &&
        slot.cloud_pose_hash == cloud_plan.pose_hash &&
        slot.cond_hash == cond_hash && slot.is_night == is_night &&
        slot.show_celestial == show_celestial && slot.cel_cx == key_cel_x && slot.cel_cy == key_cel_y &&
        slot.quantized_moon_phase == quant_moon && slot.dim_mode == cur_dim_mode) {
      sky_cloud_slice_staging().active = false;
      slot.last_use = ++pool.use_seq;
      blit_sky_slot_to_fb_(fb, slot.buf.px, cx, 0);
      backdrop_max_lum_q8() = compute_sky_base_max_lum_q8(cond, is_night, show_celestial, 0);
      return true;
    }
  }

  SkyBaseCacheSlot *comp_slot = nullptr;
  size_t writeback_bytes = bytes;
  const int new_overlay_y1 = std::clamp<int>(cloud_plan.max_y1, -1, SCREEN_H - 1);

  if constexpr (SkyBaseCachePool::kSlotCap >= 2) {
    SkyBaseCacheSlot *base_slot = ensure_static_sky_base_slot_(
        it, fb, cx, cy, cond, is_night, moon_cycle, cel_cx, cel_cy, show_celestial,
        cond_hash, quant_moon, cur_dim_mode, key_cel_x, key_cel_y, bytes);
    if (base_slot == nullptr) return false;
    base_slot->last_use = ++pool.use_seq;

    SkyBaseCacheSlot *front_comp = nullptr;
    for (int i = 0; i < SkyBaseCachePool::kSlotCap; ++i) {
      SkyBaseCacheSlot &slot = pool.slots[i];
      if (&slot != base_slot && slot.buf.px != nullptr && slot.valid && slot.includes_clouds &&
          psram_phase_matches_fb(slot.buf.px, fb) &&
          slot.cond_hash == cond_hash && slot.is_night == is_night &&
          slot.show_celestial == show_celestial && slot.cel_cx == key_cel_x && slot.cel_cy == key_cel_y &&
          slot.quantized_moon_phase == quant_moon && slot.dim_mode == cur_dim_mode &&
          slot.dirty_overlay_y1 >= 0 && new_overlay_y1 >= 0) {
        front_comp = &slot;
        break;
      }
    }

    auto &staging = sky_cloud_slice_staging();
    if (front_comp != nullptr) {
      if (staging.buf.px != nullptr && !psram_phase_matches_fb(staging.buf.px, fb)) {
        ui_psram_phase_free(staging.buf);
        staging.active = false;
        staging.lower_ready = false;
      }
      if (staging.buf.px == nullptr &&
          !psram_headroom_below(bytes + 1536U * 1024U, bytes + 128U * 1024U)) {
        staging.buf = ui_psram_phase_alloc(bytes, fb, false);
        staging.active = false;
        staging.lower_ready = false;
      }
      if (staging.buf.px != nullptr && base_slot->valid && base_slot->buf.px != nullptr) {
        const bool same_stage_base =
            staging.lower_ready &&
            staging.cond_hash == cond_hash && staging.is_night == is_night &&
            staging.show_celestial == show_celestial &&
            staging.cel_cx == key_cel_x && staging.cel_cy == key_cel_y &&
            staging.quantized_moon_phase == quant_moon && staging.dim_mode == cur_dim_mode;
        if (!same_stage_base) {
          staging.active = false;
          blit_psram_band_fast(staging.buf.px, base_slot->buf.px, 0, SCREEN_H - 1, true);
          staging.lower_ready = true;
          staging.cond_hash = cond_hash;
          staging.is_night = is_night;
          staging.show_celestial = show_celestial;
          staging.cel_cx = key_cel_x;
          staging.cel_cy = key_cel_y;
          staging.quantized_moon_phase = quant_moon;
          staging.dim_mode = cur_dim_mode;
          staging.prev_dirty_y1 = static_cast<int16_t>(new_overlay_y1);
        }
        if (!staging.active) {
          const int cur_restore_y1 = std::clamp<int>(
              std::max<int>(static_cast<int>(staging.prev_dirty_y1), new_overlay_y1), 0, SCREEN_H - 1);
          staging.plan = cloud_plan;
          staging.target_pose_hash = cloud_plan.pose_hash;
          staging.has_rays = has_crepuscular_rays;
          staging.ray_phase_s = ray_phase_s;
          staging.restore_y1 = static_cast<int16_t>(cur_restore_y1);
          staging.new_overlay_y1 = static_cast<int16_t>(new_overlay_y1);
          staging.next_slice = 0U;
          staging.active = true;
        }

        const int total_rows = static_cast<int>(staging.restore_y1) + 1;
        const int s = static_cast<int>(staging.next_slice);
        const int sy0 = (s * total_rows) / SkyCloudSliceStaging::kSlices;
        const int sy1 = (s + 1 >= SkyCloudSliceStaging::kSlices)
                            ? static_cast<int>(staging.restore_y1)
                            : std::max<int>(sy0, ((s + 1) * total_rows) / SkyCloudSliceStaging::kSlices - 1);
        if (sy0 <= sy1) {
          const size_t slice_off = static_cast<size_t>(sy0) * static_cast<size_t>(SCREEN_W);
          const size_t slice_bytes = static_cast<size_t>(sy1 - sy0 + 1) * row_bytes;
          std::memcpy(staging.buf.px + slice_off, base_slot->buf.px + slice_off, slice_bytes);
          const int saved_y0 = clip_y0(), saved_y1 = clip_y1();
          set_clip_y_band(sy0, sy1);
          active_frame_buf16() = staging.buf.px;
          if (staging.has_rays) {
            render_sun_crepuscular_rays(it, staging.buf.px, cel_cx, cel_cy, staging.ray_phase_s, !f.is_windy);
          }
          if (staging.plan.has_any()) {
            render_volumetric_clouds_plan(it, staging.buf.px, f, is_night, 0.0f, staging.plan);
          }
          active_frame_buf16() = fb;
          set_clip_y_band(saved_y0, saved_y1);
#if !LATTER_ROUND_DISPLAY
          ui_psram_cache_writeback(staging.buf.px + slice_off, slice_bytes);
#endif
        }
        staging.next_slice++;
        if (staging.next_slice >= static_cast<uint8_t>(SkyCloudSliceStaging::kSlices)) {
          const int16_t old_front_y1 = front_comp->dirty_overlay_y1;
          std::swap(front_comp->buf, staging.buf);
          front_comp->cloud_pose_hash = staging.target_pose_hash;
          front_comp->dirty_overlay_y1 = staging.new_overlay_y1;
          staging.prev_dirty_y1 = old_front_y1;
          staging.active = false;
        }
        front_comp->last_use = ++pool.use_seq;
        blit_sky_slot_to_fb_(fb, front_comp->buf.px, cx, 0);
        backdrop_max_lum_q8() = compute_sky_base_max_lum_q8(cond, is_night, show_celestial, 0);
        return true;
      }
    } else {
      staging.active = false;
      staging.lower_ready = false;
    }

    comp_slot = pick_sky_cache_victim_(pool, base_slot, true);
    if (comp_slot == nullptr || !ensure_sky_cache_slot_buf_(pool, comp_slot, bytes, fb, base_slot)) {
      return false;
    }
    // Re-verify base_slot survived any transient OOM cache eviction inside ensure_sky_cache_slot_buf_.
    if (!base_slot->valid || base_slot->buf.px == nullptr) {
      base_slot = ensure_static_sky_base_slot_(
          it, fb, cx, cy, cond, is_night, moon_cycle, cel_cx, cel_cy, show_celestial,
          cond_hash, quant_moon, cur_dim_mode, key_cel_x, key_cel_y, bytes);
      if (base_slot == nullptr || comp_slot == base_slot || comp_slot->buf.px == nullptr) return false;
      base_slot->last_use = ++pool.use_seq;
    }

    const bool same_base =
        comp_slot->valid && comp_slot->includes_clouds &&
        comp_slot->cond_hash == cond_hash && comp_slot->is_night == is_night &&
        comp_slot->show_celestial == show_celestial &&
        comp_slot->cel_cx == key_cel_x && comp_slot->cel_cy == key_cel_y &&
        comp_slot->quantized_moon_phase == quant_moon && comp_slot->dim_mode == cur_dim_mode &&
        comp_slot->dirty_overlay_y1 >= 0 && new_overlay_y1 >= 0;
    const int restore_y1 = same_base
        ? std::clamp<int>(std::max<int>(comp_slot->dirty_overlay_y1, new_overlay_y1), 0, SCREEN_H - 1)
        : (SCREEN_H - 1);
    const size_t copy_bytes = static_cast<size_t>(restore_y1 + 1) * row_bytes;
    writeback_bytes = copy_bytes;

    blit_psram_band_fast(comp_slot->buf.px, base_slot->buf.px, 0, restore_y1, true);
    const int saved_y0 = clip_y0(), saved_y1 = clip_y1();
    set_clip_y_band(0, restore_y1);
    active_frame_buf16() = comp_slot->buf.px;
    if (has_crepuscular_rays) {
      render_sun_crepuscular_rays(it, comp_slot->buf.px, cel_cx, cel_cy, ray_phase_s, !f.is_windy);
    }
    if (cloud_plan.has_any()) {
      render_volumetric_clouds_plan(it, comp_slot->buf.px, f, is_night, 0.0f, cloud_plan);
    }
    active_frame_buf16() = fb;
    set_clip_y_band(saved_y0, saved_y1);
  } else {
    comp_slot = &pool.slots[0];
    if (!ensure_sky_cache_slot_buf_(pool, comp_slot, bytes, fb, nullptr)) return false;
    const bool same_base =
        comp_slot->valid && comp_slot->includes_clouds &&
        comp_slot->cond_hash == cond_hash && comp_slot->is_night == is_night &&
        comp_slot->show_celestial == show_celestial &&
        comp_slot->cel_cx == key_cel_x && comp_slot->cel_cy == key_cel_y &&
        comp_slot->quantized_moon_phase == quant_moon && comp_slot->dim_mode == cur_dim_mode &&
        comp_slot->dirty_overlay_y1 >= 0 && new_overlay_y1 >= 0;
    const int restore_y1 = same_base
        ? std::clamp<int>(std::max<int>(comp_slot->dirty_overlay_y1, new_overlay_y1), 0, SCREEN_H - 1)
        : (SCREEN_H - 1);
    writeback_bytes = static_cast<size_t>(restore_y1 + 1) * row_bytes;

    const int saved_y0 = clip_y0(), saved_y1 = clip_y1();
    set_clip_y_band(0, restore_y1);
    active_frame_buf16() = comp_slot->buf.px;
    bake_static_sky_base(it, cx, cy, cond, is_night, moon_cycle, cel_cx, cel_cy, show_celestial);
    if (has_crepuscular_rays) {
      render_sun_crepuscular_rays(it, comp_slot->buf.px, cel_cx, cel_cy, ray_phase_s, !f.is_windy);
    }
    if (cloud_plan.has_any()) {
      render_volumetric_clouds_plan(it, comp_slot->buf.px, f, is_night, 0.0f, cloud_plan);
    }
    active_frame_buf16() = fb;
    set_clip_y_band(saved_y0, saved_y1);
  }

#if !LATTER_ROUND_DISPLAY
  ui_psram_cache_writeback(comp_slot->buf.px, writeback_bytes);
#endif
  comp_slot->valid = true;
  comp_slot->includes_clouds = true;
  comp_slot->cloud_pose_hash = cloud_plan.pose_hash;
  comp_slot->cond_hash = cond_hash;
  comp_slot->is_night = is_night;
  comp_slot->show_celestial = show_celestial;
  comp_slot->cel_cx = key_cel_x;
  comp_slot->cel_cy = key_cel_y;
  comp_slot->dirty_overlay_y1 = static_cast<int16_t>(new_overlay_y1);
  comp_slot->quantized_moon_phase = quant_moon;
  comp_slot->dim_mode = cur_dim_mode;
  comp_slot->last_use = ++pool.use_seq;
  blit_sky_slot_to_fb_(fb, comp_slot->buf.px, cx, 0);
  backdrop_max_lum_q8() = compute_sky_base_max_lum_q8(cond, is_night, show_celestial, 0);
  return true;
}

WeatherParticleEngine *&particle_engine_slot() noexcept {
  static WeatherParticleEngine *s_eng = nullptr;
  return s_eng;
}

WeatherParticleEngine *acquire_particle_engine() noexcept {
  auto *&ptr = particle_engine_slot();
  if (ptr == nullptr) {
    ptr = static_cast<WeatherParticleEngine *>(ui_psram_calloc(1, sizeof(WeatherParticleEngine)));
  }
  return ptr;
}

void weather_particle_engine_drop() noexcept {
  auto *&ptr = particle_engine_slot();
  if (ptr != nullptr) {
    ui_psram_free(ptr);
    ptr = nullptr;
  }
}

void init_particle_engine(WeatherParticleEngine &eng, uint32_t cond_hash, RainTier tier) {
  eng.inited = true;
  eng.cond_hash = cond_hash;
  init_rain_streaks(eng, tier);
  const float flake_scale = std::max(1.0f, static_cast<float>(std::min(SCREEN_W, SCREEN_H)) * (1.0f / 420.0f));
  const float cycle_h = static_cast<float>(SCREEN_H) + 20.0f * flake_scale;
  for (int i = 0; i < WeatherParticleEngine::kSnowCount; i++) {
    eng.snow_pass[i] = 0U;
    eng.snow_y[i] = hash2d_01(i * 73 + 19, 53) * cycle_h;
  }
  for (int i = 0; i < WeatherParticleEngine::kLeafCount; i++) {
    eng.leaf_x[i] = hash2d_01(i, 7) * 480.0f - 240.0f;
  }
}

}  // namespace

void weather_cloud_cache_drop() noexcept {
  auto &bank = volumetric_cloud_bank();
  if (bank.slab != nullptr) {
    ui_psram_free(bank.slab);
    bank.slab = nullptr;
  }
  bank.cumulus_mask = 0U;
  bank.cirrus_mask = 0U;
}

namespace {
void sky_base_cache_evict() noexcept {
  auto &pool = sky_base_cache_pool();
  for (int i = 0; i < SkyBaseCachePool::kSlotCap; ++i) {
    SkyBaseCacheSlot &slot = pool.slots[i];
    ui_psram_phase_free(slot.buf);
    slot.valid = false;
    slot.last_use = 0U;
  }
  pool.use_seq = 0U;
  auto &staging = sky_cloud_slice_staging();
  ui_psram_phase_free(staging.buf);
  staging.active = false;
  staging.lower_ready = false;
}
}  // namespace

void sky_base_cache_drop() noexcept {
  sky_base_cache_evict();
  lunar_disc_cache_drop();
}

namespace {
struct WeatherPsramEvictorRegistrar {
  WeatherPsramEvictorRegistrar() noexcept {
    // Evict heavy full-screen sky base (434 KB - 1 MB) and particle engine under normal heavy eviction;
    // register cloud sprite bank (~110 KB) and lunar disc (~60 KB) as heavy=false so Music/Camera visits
    // stay warm while critical/OOM/OTA eviction (evict_registered_psram_caches) still reclaims them.
    register_psram_cache_evictor(&sky_base_cache_evict, true);
    register_psram_cache_evictor(&weather_cloud_cache_drop, false);
    register_psram_cache_evictor(&weather_particle_engine_drop, true);
    register_psram_cache_evictor(&lunar_disc_cache_drop, false);
  }
};
const WeatherPsramEvictorRegistrar kWeatherPsramEvictorRegistrar{};
}  // namespace

bool &weather_sim_dirty() {
  static bool dirty = true;
  return dirty;
}

bool evaluate_sky_has_motion(std::string_view sim_opt, std::string_view raw_cond,
                             std::string_view sun_state, uint32_t now_ms) {
  std::string_view cond{};
  bool is_night = false;
  if (!resolve_effective_sky_cond(sim_opt, raw_cond, sun_state, cond, is_night)) return false;
  return has_weather_motion_sv(cond, is_night, now_ms);
}

bool evaluate_sky_has_fast_motion(std::string_view sim_opt, std::string_view raw_cond,
                                  std::string_view sun_state, uint32_t now_ms) {
  std::string_view cond{};
  bool is_night = false;
  if (!resolve_effective_sky_cond(sim_opt, raw_cond, sun_state, cond, is_night)) return false;
  return has_fast_weather_motion_sv(cond, is_night, now_ms);
}

bool evaluate_sky_is_fog(std::string_view sim_opt, std::string_view raw_cond,
                         std::string_view sun_state) {
  std::string_view cond{};
  bool is_night = false;
  if (!resolve_effective_sky_cond(sim_opt, raw_cond, sun_state, cond, is_night)) return false;
  return classify_weather_condition(cond, is_night).is_fog_mist;
}

bool weather_sky_motion_stepping(bool usb_connected, uint32_t now_ms, uint32_t latest_input_ms,
                                 bool has_motion_cond) {
  if (!has_motion_cond || touch_gesture().active) return false;
  if (battery_motion_allowed(usb_connected, now_ms, latest_input_ms)) return true;
  const auto &st = sky_fade_state();
  return (st.precip_alpha_scale > 0.001f) || !st.calm_frame_rendered;
}

bool weather_condition_shows_celestial(std::string_view cond, bool is_night) noexcept {
  if (cond.empty() || cond == "neutral") return false;
  const WeatherCondFlags f = classify_weather_condition(cond, is_night);
  if (f.is_overcast_canopy || f.is_storm) return false;
  if (is_night) return f.is_starry_night || f.is_fog_mist;
  return f.is_clear_day || f.is_partly || f.is_windy || f.is_fog_mist;
}

void render_static_day_night_sky_base(Rgb565Surface &it, int cx, int cy, bool is_night) {
  backdrop_active() = true;
  blit_or_bake_sky_base(it, cx, cy, is_night ? std::string_view("clear-night") : std::string_view("sunny"),
                        is_night, 0.5, 0, 0, false);
}

void render_neutral_day_night_sky_base(Rgb565Surface &it, int cx, int cy, bool is_night) {
  backdrop_active() = true;
  blit_or_bake_sky_base(it, cx, cy, std::string_view("neutral"), is_night, 0.5, 0, 0, false);
}

void render_weather_motion_wallpaper(Rgb565Surface &it, int cx, int cy, uint32_t now_ms,
                                     const std::string &cond_in, bool is_night,
                                     double moon_cycle, int cel_cx, int cel_cy,
                                     float accel_x, float accel_y,
                                     bool show_celestial) {
  const std::string_view cond(cond_in);
  if (cond.empty()) return;

  ProfLap lap;
  const auto &rs = runtime_state();
  const uint32_t latest_input_ms = touch_gesture().last_touch_ms;
  step_weather_battery_fade(
      rs.hw_usb_connected || rs.showcase.is_active(now_ms) || (rs.nav.display_power_state == 1),
      now_ms, latest_input_ms);
  float precip_alpha = sky_fade_state().precip_alpha_scale;
  if (precip_alpha <= 0.001f) {
    precip_alpha = 0.0f;
    sky_fade_state().precip_alpha_scale = 0.0f;
    sky_fade_state().calm_frame_rendered = true;
  }

  static float par_x = 0.0f, par_y = 0.0f;
  static float cloud_par_x = 0.0f, cloud_par_y = 0.0f;
  if (!std::isnan(accel_x) && !std::isnan(accel_y)) {
    par_x += (std::clamp(accel_x * 20.0f, -18.0f, 18.0f) - par_x) * 0.22f;
    par_y += (std::clamp(accel_y * 20.0f, -18.0f, 18.0f) - par_y) * 0.22f;
    if (std::fabs(par_x - cloud_par_x) >= 0.40f) cloud_par_x = par_x;
    if (std::fabs(par_y - cloud_par_y) >= 0.40f) cloud_par_y = par_y;
  }

  const WeatherCondFlags f = classify_weather_condition(cond, is_night);
  WeatherParticleEngine *eng_ptr = (precip_alpha > 0.0f) ? acquire_particle_engine() : nullptr;

  // Persistent settled sky phase so volumetric clouds, breathing rays & fog strata
  // continue rendering cleanly at 0 FPS when battery-settled (D-085) without vanishing.
  static double s_sky_phase_s = 14.0;
  static uint32_t s_sky_last_ms = 0U;
  if (precip_alpha > 0.0f) {
    if (s_sky_last_ms != 0U && now_ms != s_sky_last_ms) {
      const uint32_t raw_dt = now_ms - s_sky_last_ms;
      s_sky_phase_s += static_cast<double>(std::clamp(static_cast<float>(raw_dt) * 0.001f, 0.0f, 0.35f));
    }
    s_sky_last_ms = (now_ms == 0U) ? 1U : now_ms;
  } else {
    s_sky_last_ms = 0U;
  }
  const float trig_phase_s = static_cast<float>(std::fmod(s_sky_phase_s, 62831.85307179586));

  float storm_env = 0.0f;
  int storm_sheet_q8 = 0;
  float storm_cloud_glow = 0.0f;
  const bool storm_flash_active =
      f.is_storm && precip_alpha > 0.0f && eng_ptr != nullptr &&
      step_storm_lightning_envelope(now_ms, precip_alpha, eng_ptr->lightning,
                                    storm_env, storm_sheet_q8, storm_cloud_glow);

  const bool has_crepuscular_rays =
      (!is_night && show_celestial && cel_cx > 0 && cel_cy > 0 &&
       (f.is_clear_day || f.is_partly || f.is_windy) && !f.is_fog_mist);
  const bool sky_has_celestial_or_stars =
      f.is_starry_night ||
      (show_celestial && cel_cx > 0 && cel_cy > 0 && weather_condition_shows_celestial(cond, is_night));
  const bool composite_mode_ok =
      !f.is_fog_mist && !storm_flash_active && storm_sheet_q8 == 0 && storm_cloud_glow <= 0.001f &&
      ((SkyBaseCachePool::kSlotCap >= 2) || !sky_has_celestial_or_stars);
  // Synchronize slow volumetric clouds & sun rays onto an 8 Hz (125 ms, <0.5 source-texel)
  // composite phase grid so multi-layer cloud edges step together without per-frame cache thrash.
  const double bg_phase_s =
      (composite_mode_ok && precip_alpha > 0.0f) ? (std::floor(s_sky_phase_s * 8.0) * 0.125) : s_sky_phase_s;
  const float bg_trig_phase_s = static_cast<float>(std::fmod(bg_phase_s, 62831.85307179586));

  CloudFramePlan cloud_plan{};
  compute_active_cloud_layout(f, is_night, bg_phase_s, cloud_par_x, cloud_par_y, cloud_plan);
  if (has_crepuscular_rays) {
    uint32_t h_ray = (cloud_plan.pose_hash == 0U) ? 2166136261U : cloud_plan.pose_hash;
    fnv1a_mix_u32(h_ray, static_cast<uint32_t>(std::llround(bg_phase_s * 8.0)) ^ 0x52415953U);
    cloud_plan.pose_hash = (h_ray == 0U) ? 1U : h_ray;
    const float max_ray_len = std::min(static_cast<float>(std::max(layout().celestial_r, 18)) * 3.3f,
                                       static_cast<float>(SCREEN_MIN_DIM) * 0.28f);
    const int ray_y1 = !f.is_windy
        ? std::min(SCREEN_H - 1, (SCREEN_H * 45) / 100)
        : std::min(SCREEN_H - 1, cel_cy + static_cast<int>(std::ceil(max_ray_len)) + 2);
    cloud_plan.max_y1 = std::max<int16_t>(cloud_plan.max_y1, static_cast<int16_t>(ray_y1));
  }
  const bool can_composite_clouds =
      composite_mode_ok && (cloud_plan.has_any() || has_crepuscular_rays);

  uint16_t *fb = active_frame_buf16();
  const uint32_t cond_hash = fnv1a_sky_str(cond);
  if (can_composite_clouds &&
      blit_or_bake_sky_with_clouds(it, cx, cy, cond, f, is_night, moon_cycle,
                                   cel_cx, cel_cy, show_celestial,
                                   has_crepuscular_rays, bg_trig_phase_s, cloud_plan)) {
    lap.mark(ProfSect::BG_SKY);
    lap.mark(ProfSect::BG_CLOUDS);
  } else {
    blit_or_bake_sky_base(it, cx, cy, cond, is_night, moon_cycle, cel_cx, cel_cy, show_celestial,
                          storm_sheet_q8);
    fb = active_frame_buf16();
    lap.mark(ProfSect::BG_SKY);

    // Subtle breathing crepuscular rays behind clouds (D-107)
    if (has_crepuscular_rays) {
      render_sun_crepuscular_rays(it, fb, cel_cx, cel_cy, trig_phase_s, !f.is_windy);
    }

    // Dynamic parallax volumetric clouds & cirrus wisps (always drawn, even at 0 FPS battery settled!)
    render_volumetric_clouds_plan(it, fb, f, is_night, storm_cloud_glow, cloud_plan);

    // Opposed-parallax translucent Gaussian fog strata
    if (f.is_fog_mist) {
      render_fog_strata_fx(it, fb, is_night, trig_phase_s, par_x, par_y);
    }
    lap.mark(ProfSect::BG_CLOUDS);
  }

  if (precip_alpha <= 0.0f || eng_ptr == nullptr) {
    lap.mark(ProfSect::BG_PRECIP);
    return;
  }

  auto &eng = *eng_ptr;
  const bool is_windy = f.is_windy;
  const bool is_rain = f.is_rain_precip || f.is_storm;
  const RainTier rain_tier = classify_rain_tier(cond, f.is_storm);
  const bool is_snow = f.is_snow_precip;
  const bool is_hail = f.is_hail_precip;
  const bool is_clear_or_partly_night = f.is_starry_night;

  float dt_s = 0.0f;
  float phase_dt_s = 0.0f;
  if (!eng.inited || eng.cond_hash != cond_hash) {
    init_particle_engine(eng, cond_hash, rain_tier);
    eng.last_step_ms = now_ms;
  } else if (now_ms != eng.last_step_ms) {
    const uint32_t raw_dt = now_ms - eng.last_step_ms;
    eng.last_step_ms = now_ms;
    const float raw_s = static_cast<float>(raw_dt) * 0.001f;
    dt_s = std::clamp(raw_s, 0.0f, 0.12f);
    phase_dt_s = std::clamp(raw_s, 0.0f, 0.35f);
  }
  eng.phase_s += phase_dt_s;
  if (eng.phase_s > 62831.853f) eng.phase_s -= 62831.853f;

  if (is_clear_or_partly_night) {
    for (int k = 0; k < 16; ++k) {
      const int idx = (k * 3) % kNightStarCount;
      const float tw = 0.5f + 0.5f * fast_sin(eng.phase_s * 1.15f + static_cast<float>(idx) * 1.17f);
      if (tw < 0.55f) continue;
      int sx = 0, sy = 0;
      if (!compute_night_star_pos(idx, cx, cy, cel_cx, cel_cy, show_celestial, sx, sy)) continue;
      blend_sky_pixel_q8(it, fb, sx, sy, UiColor(255, 255, 255),
                         static_cast<int>((tw - 0.55f) * 148.0f * precip_alpha));
    }
    if (precip_alpha > 0.35f) render_night_shooting_star(it, fb, now_ms);
  }

  if (storm_flash_active && storm_env > 0.02f) {
    render_storm_lightning_bolts(it, fb, now_ms, storm_env, eng.lightning);
    backdrop_max_lum_q8() = 256;
  }

  if (is_windy) render_wind_gusts_and_leaves(it, fb, cy, is_night, dt_s, precip_alpha, par_x, par_y, eng);
  if (is_rain) render_rain_layers_fx(it, fb, is_night, rain_tier, dt_s, precip_alpha, par_x, par_y, eng);
  if (is_snow) render_snowfall_fx(it, fb, is_night, dt_s, precip_alpha, par_x, par_y, eng);
  if (is_hail) render_hail_sleet_fx(it, fb, is_night, eng.phase_s, precip_alpha, par_x, par_y);
  lap.mark(ProfSect::BG_PRECIP);
}

namespace {

void draw_lightning_seg_q8(Rgb565Surface &it, uint16_t *fb,
                           int tx, int ty, int hx, int hy,
                           UiColor c_core, UiColor c_glow,
                           int a0_q8, int a1_q8,
                           int core_hw, int glow_r) {
  if (a0_q8 <= 0 && a1_q8 <= 0) return;
  const int span = std::max(1, glow_r - core_hw + 1);
  const float inv_span = 1.0f / static_cast<float>(span);
  for (int ox = -glow_r; ox <= glow_r; ox++) {
    const int aox = std::abs(ox);
    if (aox <= core_hw) continue;
    const float u = 1.0f - static_cast<float>(aox - core_hw) * inv_span;
    const float k = 0.54f * u * u;
    draw_tapered_streak_q8(it, fb, tx + ox, ty, hx + ox, hy, c_glow, c_glow,
                           static_cast<int>(static_cast<float>(a0_q8) * k),
                           static_cast<int>(static_cast<float>(a1_q8) * k));
  }
  for (int ox = -core_hw; ox <= core_hw; ox++) {
    const float k = (ox == 0) ? 1.0f : 0.90f;
    const UiColor c_end = (ox == 0 || a1_q8 > 0) ? c_core : c_glow;
    draw_tapered_streak_q8(it, fb, tx + ox, ty, hx + ox, hy, c_core, c_end,
                           static_cast<int>(static_cast<float>(a0_q8) * k),
                           static_cast<int>(static_cast<float>(a1_q8) * k));
  }
}

void draw_soft_snowflake_q8(Rgb565Surface &it, uint16_t *fb,
                            float sx, float sy, float r_px, int peak_q8,
                            bool is_crystal, bool day_contrast,
                            UiColor c_core, UiColor c_arm) {
  if (peak_q8 <= 1 || r_px <= 0.4f) return;
  const float r_bound = is_crystal ? (r_px * 1.28f) : r_px;
  const int y_lo = std::max(clip_y0(), static_cast<int>(std::floor(sy - r_bound)));
  const int y_hi = std::min(clip_y1(), static_cast<int>(std::ceil(sy + r_bound)));
  const int x_lo = std::max(0, static_cast<int>(std::floor(sx - r_bound)));
  const int x_hi = std::min(SCREEN_W - 1, static_cast<int>(std::ceil(sx + r_bound)));
  if (y_lo > y_hi || x_lo > x_hi) return;

  static constexpr int kSkyInset = LATTER_ROUND_DISPLAY ? 5 : 0;
  const float inv_r2 = 1.0f / (r_px * r_px);
  const float inv_rc2 = 1.0f / (r_bound * r_bound);
  const UiColor m_core = map_panel_color(c_core);
  const UiColor m_arm = map_panel_color(c_arm);
  const UiColor m_shd = map_panel_color(kChromeShadow);
  const int core_r5 = m_core.r >> 3, core_g6 = m_core.g >> 2, core_b5 = m_core.b >> 3;
  const int arm_r5 = m_arm.r >> 3, arm_g6 = m_arm.g >> 2, arm_b5 = m_arm.b >> 3;
  const int shd_r5 = m_shd.r >> 3, shd_g6 = m_shd.g >> 2, shd_b5 = m_shd.b >> 3;
  const int endian_mode = (fb != nullptr) ? active_frame_endian_mode() : 0;

  for (int py = y_lo; py <= y_hi; py++) {
    const float dy = static_cast<float>(py) - sy;
    const float dy2 = dy * dy;
    uint16_t *dst_row = (fb != nullptr) ? (fb + static_cast<size_t>(py) * SCREEN_W) : nullptr;
    for (int px = x_lo; px <= x_hi; px++) {
      if (!is_inside_bezel(px, py, kSkyInset)) continue;
      const float dx = static_cast<float>(px) - sx;
      const float d2_f = dx * dx + dy2;
      const float d2 = d2_f * inv_r2;

      float cov = 0.0f;
      if (d2 < 1.0f) {
        const float u = 1.0f - d2;
        cov = u * (0.42f + 0.58f * u);
      }
      if (is_crystal) {
        const float adx = std::fabs(dx), ady = std::fabs(dy);
        const float min_axis = std::min(adx, ady);
        if (min_axis < 0.85f) {
          const float dc2 = d2_f * inv_rc2;
          if (dc2 < 1.0f) {
            const float uc = 1.0f - dc2;
            const float w_ax = 1.0f - min_axis * (1.0f / 0.85f);
            cov = std::max(cov, uc * uc * 0.78f * w_ax);
          }
        }
        const float diag_d = std::fabs(adx - ady) * 0.70710678f;
        if (diag_d < 0.85f) {
          const float dc2 = d2_f * (inv_rc2 * 1.18f);
          if (dc2 < 1.0f) {
            const float uc = 1.0f - dc2;
            const float w_dg = 1.0f - diag_d * (1.0f / 0.85f);
            cov = std::max(cov, uc * uc * 0.56f * w_dg);
          }
        }
      }
      if (cov <= 0.02f) continue;

      if (day_contrast && cov < 0.42f) {
        const int rim_q8 = static_cast<int>((0.42f - cov) * 58.0f);
        if (rim_q8 > 1) {
          if (dst_row != nullptr) {
            blend_fb_px_mapped_q8(dst_row[px], shd_r5, shd_g6, shd_b5, rim_q8, endian_mode);
          } else {
            blend_sky_pixel_q8(it, nullptr, px, py, kChromeShadow, rim_q8);
          }
        }
      }
      const int a_q8 = std::min(256, static_cast<int>(static_cast<float>(peak_q8) * cov));
      if (a_q8 <= 1) continue;
      if (dst_row != nullptr) {
        if (cov >= 0.52f) {
          blend_fb_px_mapped_q8(dst_row[px], core_r5, core_g6, core_b5, a_q8, endian_mode);
        } else {
          blend_fb_px_mapped_q8(dst_row[px], arm_r5, arm_g6, arm_b5, a_q8, endian_mode);
        }
      } else {
        blend_sky_pixel_q8(it, nullptr, px, py, (cov >= 0.52f) ? c_core : c_arm, a_q8);
      }
    }
  }
}

void draw_tumbling_leaf_3d(Rgb565Surface &it, Vec3 center_3d, float rx, float ry, float rz,
                           float scale, UiColor col_base, UiColor col_vein, int cy) {
  const Mat3 rot = Mat3::from_euler(rx, ry, rz);
  auto xform = [&](Vec3 local) -> ProjectedPoint {
    const Vec3 r = rot.transform({local.x * scale, local.y * scale, local.z * scale});
    return project_3d({center_3d.x + r.x, center_3d.y + r.y, center_3d.z + r.z}, SCREEN_CX, cy, 250.0f, 320.0f);
  };

  const ProjectedPoint p_tip  = xform({ 9.5f,  0.0f,  0.0f});
  const ProjectedPoint p_base = xform({-8.5f,  0.0f,  0.0f});
  const ProjectedPoint p_up   = xform({-1.5f, -5.6f,  1.8f});
  const ProjectedPoint p_dn   = xform({-1.5f,  5.6f, -1.8f});
  const ProjectedPoint p_stem = xform({-13.0f, 1.2f,  0.0f});
  if (!p_tip.visible || !p_base.visible) return;

  const Vec3 norm = rot.normal_z();
  const float glint = 0.78f + 0.34f * std::fmax(0.0f, norm.z * 0.7f - norm.y * 0.5f);
  const UiColor c_blade = scale_color(col_base, std::fmin(1.15f, glint));

  fast_filled_triangle(it, p_base.x, p_base.y, p_up.x, p_up.y, p_tip.x, p_tip.y, c_blade);
  fast_filled_triangle(it, p_base.x, p_base.y, p_dn.x, p_dn.y, p_tip.x, p_tip.y, scale_color(c_blade, 0.85f));
  fast_line(it, p_base.x, p_base.y, p_up.x, p_up.y, col_vein);
  fast_line(it, p_up.x,   p_up.y,   p_tip.x, p_tip.y, col_vein);
  fast_line(it, p_base.x, p_base.y, p_dn.x, p_dn.y, c_blade);
  fast_line(it, p_dn.x,   p_dn.y,   p_tip.x, p_tip.y, c_blade);
  fast_line(it, p_base.x, p_base.y, p_tip.x, p_tip.y, col_vein);
  if (p_stem.visible) fast_line(it, p_base.x, p_base.y, p_stem.x, p_stem.y, col_vein);
}

}  // namespace

namespace {

struct RainTierSpec {
  int far_cnt, near_cnt;
  float slant;
  float vy_min, vy_max;
  float len_min, len_max;
  float alpha_min, alpha_max;
  float hero_tail_scale;
};

// Calibrated 4-tier stateless 3D perspective-depth Poisson rain physics (466-px reference;
// velocity scales sub-linearly by sqrt(SCREEN_H / 466) across panel sizes while depth shear
// spans 2.3x-2.6x so foreground drops continuously overtake background veil without wave sheets).
static constexpr RainTierSpec kRainTiers[4] = {
    {20, 16, 0.06f, 135.0f, 310.0f, 18.0f, 46.0f, 34.0f, 156.0f, 0.22f},
    {38, 36, 0.10f, 160.0f, 415.0f, 22.0f, 60.0f, 42.0f, 196.0f, 0.22f},
    {50, 50, 0.17f, 205.0f, 495.0f, 26.0f, 68.0f, 52.0f, 214.0f, 0.24f},
    {56, 62, 0.19f, 230.0f, 545.0f, 30.0f, 74.0f, 60.0f, 228.0f, 0.25f},
};

void spawn_rain_streak(RainStreak &st, int idx, int active_cnt, bool is_hero,
                       RainTier tier, bool initial_spread, float overshoot_px) noexcept {
  const auto &ts = kRainTiers[static_cast<uint8_t>(tier)];
  const float h_ratio = static_cast<float>(SCREEN_H) * (1.0f / 466.0f);
  const float v_scale = std::sqrt(h_ratio);
  const float l_scale = 0.5f * (v_scale + h_ratio);
  const uint32_t u_seed = static_cast<uint32_t>(st.pass_seq) * 747796405U +
                          static_cast<uint32_t>(idx) * 2891336453U +
                          (is_hero ? 1013904223U : 362437U);
  const int seed = static_cast<int>(u_seed);

  const float u_d = hash2d_01(seed, 11);
  const float d = is_hero ? (0.44f + 0.56f * std::sqrt(u_d)) : (u_d * 0.56f);
  st.depth_q8 = static_cast<uint8_t>(std::clamp<int>(static_cast<int>(d * 255.0f + 0.5f), 0, 255));

  const float d_curve = d * (0.65f + 0.35f * d);
  const float size_jit = 0.88f + 0.24f * hash2d_01(seed, 19);
  st.vy = (ts.vy_min + (ts.vy_max - ts.vy_min) * d_curve) * size_jit * v_scale;
  st.len = (ts.len_min + (ts.len_max - ts.len_min) * d_curve) *
           (0.90f + 0.20f * hash2d_01(seed, 29)) * l_scale;
  const float a_raw = (ts.alpha_min + (ts.alpha_max - ts.alpha_min) * (d * d * 0.45f + d * 0.55f)) *
                      (0.88f + 0.22f * hash2d_01(seed, 37));
  st.alpha_peak = static_cast<uint8_t>(std::clamp<int>(static_cast<int>(a_raw + 0.5f), 16, 245));

  const float margin_x = 8.0f;
  const float span_x = static_cast<float>(SCREEN_W) + 2.0f * margin_x + static_cast<float>(SCREEN_H) * ts.slant;
  const int safe_cnt = std::max<int>(1, active_cnt);
  const float u_x = initial_spread
                        ? ((static_cast<float>((idx * 17 + (is_hero ? 7 : 3)) % safe_cnt) + hash2d_01(seed, 43)) /
                           static_cast<float>(safe_cnt))
                        : hash2d_01(seed, 43);
  const float cross_x = -margin_x + u_x * span_x;

  const float entry_buf = (0.04f + 0.26f * hash2d_01(seed, 59)) * static_cast<float>(SCREEN_H);
  const float active_span = static_cast<float>(SCREEN_H + 4) + st.len;
  if (initial_spread) {
    st.y = -entry_buf + hash2d_01(seed, 71) * (active_span + entry_buf);
  } else {
    const float carry = std::fmod(std::max<float>(0.0f, overshoot_px), std::max<float>(1.0f, entry_buf));
    st.y = -entry_buf + carry;
  }
  st.x = cross_x - st.y * ts.slant;
}


RainTier classify_rain_tier(std::string_view cond, bool is_storm) noexcept {
  if (cond.find("drizzle") != std::string_view::npos) return RainTier::Drizzle;
  if (cond == "pouring" || cond.find("heavy") != std::string_view::npos) return RainTier::Pouring;
  return is_storm ? RainTier::Storm : RainTier::Normal;
}

void init_rain_streaks(WeatherParticleEngine &eng, RainTier tier) {
  const auto &ts = kRainTiers[static_cast<uint8_t>(tier)];
  for (int i = 0; i < ts.far_cnt; i++) {
    eng.far_veil[i].pass_seq = 0U;
    spawn_rain_streak(eng.far_veil[i], i, ts.far_cnt, false, tier, true, 0.0f);
  }
  for (int i = 0; i < ts.near_cnt; i++) {
    eng.near_hero[i].pass_seq = 0U;
    spawn_rain_streak(eng.near_hero[i], i, ts.near_cnt, true, tier, true, 0.0f);
  }
}

void render_rain_layers_fx(Rgb565Surface &it, uint16_t *fb, bool is_night, RainTier tier,
                           float dt_s, float precip_alpha, float par_x, float par_y,
                           WeatherParticleEngine &eng) {
  const auto &ts = kRainTiers[static_cast<uint8_t>(tier)];
  const float rain_slant = ts.slant;
  const UiColor far_col   = is_night ? UiColor(126, 166, 214) : UiColor(156, 196, 238);
  const UiColor near_tail = is_night ? UiColor(112, 158, 212) : UiColor(142, 188, 236);
  const UiColor near_head = is_night ? UiColor(204, 234, 255) : UiColor(228, 246, 255);
  static constexpr int kHeroMaxWidthQ8 = (SCREEN_MIN_DIM >= 600) ? 336 : 284;
  for (int i = 0; i < ts.far_cnt; i++) {
    RainStreak &st = eng.far_veil[i];
    st.y += st.vy * dt_s;
    st.x -= st.vy * rain_slant * dt_s;
    const float exit_head_y = static_cast<float>(SCREEN_H + 4) + st.len;
    if (st.y > exit_head_y) {
      const float overshoot = st.y - exit_head_y;
      st.pass_seq++;
      spawn_rain_streak(st, i, ts.far_cnt, false, tier, false, overshoot);
    }
    if (st.y <= 0.0f) continue;
    const float par_k = 0.16f + 0.66f * (static_cast<float>(st.depth_q8) * (1.0f / 255.0f));
    const float hx = st.x + par_x * par_k, hy = st.y + par_y * par_k;
    draw_tapered_streak_aa_q8(it, fb, hx + st.len * rain_slant, hy - st.len,
                              hx, hy, far_col, far_col,
                              static_cast<int>(static_cast<float>(st.alpha_peak) * 0.28f * precip_alpha),
                              static_cast<int>(static_cast<float>(st.alpha_peak) * precip_alpha), 256);
  }
  for (int i = 0; i < ts.near_cnt; i++) {
    RainStreak &st = eng.near_hero[i];
    st.y += st.vy * dt_s;
    st.x -= st.vy * rain_slant * dt_s;
    const float exit_head_y = static_cast<float>(SCREEN_H + 4) + st.len;
    if (st.y > exit_head_y) {
      const float overshoot = st.y - exit_head_y;
      st.pass_seq++;
      spawn_rain_streak(st, i, ts.near_cnt, true, tier, false, overshoot);
    }
    if (st.y <= 0.0f) continue;
    const float par_k = 0.16f + 0.66f * (static_cast<float>(st.depth_q8) * (1.0f / 255.0f));
    const float hx = st.x + par_x * par_k, hy = st.y + par_y * par_k;
    const int width_q8 = (st.depth_q8 < 176U)
                             ? 256
                             : (256 + ((static_cast<int>(st.depth_q8 - 176U) * (kHeroMaxWidthQ8 - 256)) / 79));
    draw_tapered_streak_aa_q8(it, fb, hx + st.len * rain_slant, hy - st.len,
                              hx, hy, near_tail, near_head,
                              static_cast<int>(static_cast<float>(st.alpha_peak) * ts.hero_tail_scale * precip_alpha),
                              static_cast<int>(static_cast<float>(st.alpha_peak) * precip_alpha), width_q8);
  }
  // Subtle damp horizon mist sheen at bottom 22% of frame (hoisted pre-multiplied row blend)
  if (fb != nullptr && precip_alpha > 0.05f) {
    const int mist_y0 = (SCREEN_H * 78) / 100;
    const int y_lo = std::max(clip_y0(), mist_y0);
    const int y_hi = std::min(clip_y1(), SCREEN_H - 1);
    const float inv_span = 1.0f / static_cast<float>(std::max(1, SCREEN_H - mist_y0));
    const float peak_q8 = ((tier == RainTier::Pouring || tier == RainTier::Storm) ? 42.0f : 24.0f) * precip_alpha;
    const UiColor mist_c = map_panel_color(is_night ? UiColor(118, 152, 194) : UiColor(156, 190, 224));
    const int sr5 = mist_c.r >> 3, sg6 = mist_c.g >> 2, sb5 = mist_c.b >> 3;
    const int endian_mode = active_frame_endian_mode();
    for (int py = y_lo; py <= y_hi; ++py) {
      const float u = static_cast<float>(py - mist_y0) * inv_span;
      const int row_a = static_cast<int>(peak_q8 * u * u);
      if (row_a <= 1) continue;
      int x0 = 0, x1 = SCREEN_W - 1;
#if LATTER_ROUND_DISPLAY
      const int hw = circle_half_span(py, 5);
      if (hw <= 0) continue;
      x0 = std::max(0, SCREEN_CX - hw);
      x1 = std::min(SCREEN_W - 1, SCREEN_CX + hw);
#endif
      const int sr_a = sr5 * row_a, sg_a = sg6 * row_a, sb_a = sb5 * row_a;
      const int inv = 256 - row_a;
      uint16_t *dst_row = fb + static_cast<size_t>(py) * static_cast<size_t>(SCREEN_W);
      if (endian_mode == 1) {
        for (int px = x0; px <= x1; ++px) {
          const uint16_t d = dst_row[px];
          dst_row[px] = static_cast<uint16_t>(
              (((sr_a + static_cast<int>((d >> 11) & 0x1FU) * inv) >> 8) << 11) |
              (((sg_a + static_cast<int>((d >> 5) & 0x3FU) * inv) >> 8) << 5) |
              ((sb_a + static_cast<int>(d & 0x1FU) * inv) >> 8));
        }
      } else {
        for (int px = x0; px <= x1; ++px) {
          const uint16_t d = decode_fb_px_mode(dst_row[px], endian_mode);
          dst_row[px] = encode_fb_px_mode(
              static_cast<uint16_t>(
                  (((sr_a + static_cast<int>((d >> 11) & 0x1FU) * inv) >> 8) << 11) |
                  (((sg_a + static_cast<int>((d >> 5) & 0x3FU) * inv) >> 8) << 5) |
                  ((sb_a + static_cast<int>(d & 0x1FU) * inv) >> 8)),
              endian_mode);
        }
      }
    }
  }
}

bool step_storm_lightning_envelope(uint32_t now_ms, float precip_alpha, LightningFlashState &lt,
                                   float &out_env, int &out_sheet_q8, float &out_cloud_glow) noexcept {
  out_env = 0.0f;
  out_sheet_q8 = 0;
  out_cloud_glow = 0.0f;
  if (lt.next_flash_ms == 0U || static_cast<int32_t>(now_ms - lt.next_flash_ms) > 10000) {
    lt.next_flash_ms = now_ms + 850U;
    lt.active = false;
  }
  if (static_cast<int32_t>(now_ms - lt.next_flash_ms) >= 0) {
    lt.flash_start_ms = now_ms;
    lt.active = true;
    lt.flash_seq++;
    const uint32_t gap_ms =
        2600U + static_cast<uint32_t>(hash2d_01(static_cast<int>(lt.flash_seq * 37U + 11U), 29) * 3200.0f);
    lt.next_flash_ms = now_ms + gap_ms;
  }
  if (!lt.active) return false;

  const uint32_t el_ms = now_ms - lt.flash_start_ms;
  static constexpr uint32_t kPreGlowMs = 260U;
  if (el_ms >= kPreGlowMs + 480U) {
    lt.active = false;
    return false;
  }

  // Phase 1: pre-strike internal cloud-to-cloud rumble glow before bolt discharge
  if (el_ms < kPreGlowMs) {
    const float u = static_cast<float>(el_ms) * (1.0f / static_cast<float>(kPreGlowMs));
    out_cloud_glow = fast_sin(u * PI_F) * 0.44f * precip_alpha;
    return true;
  }

  // Phase 2: primary discharge + restrike bolt & full anvil illumination
  const float t_ms = static_cast<float>(el_ms - kPreGlowMs);
  const float primary = (t_ms <= 75.0f)
      ? (1.0f - (t_ms * (0.14f / 75.0f)))
      : (0.86f * std::exp(-(t_ms - 75.0f) * (1.0f / 115.0f)));
  const bool has_restrike = ((lt.flash_seq % 3U) != 2U);
  const float dt_re = (t_ms - 185.0f) * (1.0f / 54.0f);
  const float restrike = has_restrike ? (0.88f * std::exp(-dt_re * dt_re)) : 0.0f;
  out_env = std::min(1.0f, std::max(primary, restrike)) * precip_alpha;
  out_sheet_q8 = static_cast<int>(out_env * 78.0f);
  out_cloud_glow = std::min(1.0f, out_env * 1.15f);
  return true;
}

LATTER_WX_NOINLINE void render_storm_lightning_bolts(Rgb565Surface &it, uint16_t *fb,
                                                     uint32_t now_ms, float env, const LightningFlashState &lt) {
  const uint32_t el_ms = now_ms - lt.flash_start_ms;
  if (el_ms >= 260U && el_ms < 260U + 430U) {
    const float w_scale = static_cast<float>(SCREEN_W) / 466.0f;
    const float h_scale = static_cast<float>(SCREEN_H) / 466.0f;
    const float m_scale = static_cast<float>(SCREEN_MIN_DIM) / 466.0f;
    auto sy = [h_scale](int v) -> int { return static_cast<int>(static_cast<float>(v) * h_scale); };
    auto sx = [w_scale](int v) -> int { return static_cast<int>(static_cast<float>(v) * w_scale); };
    const int b_seed = static_cast<int>(lt.flash_seq * 43U + 19U);
    const int x0 = static_cast<int>((132.0f + hash2d_01(b_seed, 11) * 202.0f) * w_scale), y0 = sy(54);
    const int x1 = x0 + static_cast<int>((hash2d_01(b_seed, 23) - 0.5f) * 52.0f * w_scale), y1 = sy(104);
    const int x2 = x1 + static_cast<int>((hash2d_01(b_seed, 37) - 0.5f) * 56.0f * w_scale), y2 = sy(158);
    const int x3 = x2 + static_cast<int>((hash2d_01(b_seed, 53) - 0.5f) * 60.0f * w_scale), y3 = sy(214);
    const int x4 = x3 + static_cast<int>((hash2d_01(b_seed, 71) - 0.5f) * 54.0f * w_scale), y4 = sy(270);
    const int x5 = x4 + static_cast<int>((hash2d_01(b_seed, 89) - 0.5f) * 46.0f * w_scale), y5 = sy(324);

    const int core_q8 = std::clamp(static_cast<int>(env * 256.0f), 0, 256);
    const int mid_q8  = (core_q8 * 3) / 4;
    const int fork_q8 = std::clamp(static_cast<int>(env * 210.0f), 0, 256);
    const int trunk_hw = (SCREEN_W >= 600) ? 2 : 1;
    const int glow_hi  = std::max(3, static_cast<int>(4.0f * m_scale));
    const int glow_mid = std::max(2, static_cast<int>(3.0f * m_scale));
    const int glow_tip = std::max(2, static_cast<int>(2.0f * m_scale));
    const UiColor c_core(255, 255, 255), c_fork(150, 212, 255);

    draw_lightning_seg_q8(it, fb, x0, y0, x1, y1, c_core, c_fork, core_q8, core_q8, trunk_hw, glow_hi);
    draw_lightning_seg_q8(it, fb, x1, y1, x2, y2, c_core, c_fork, core_q8, core_q8, trunk_hw, glow_hi);
    draw_lightning_seg_q8(it, fb, x2, y2, x3, y3, c_core, c_fork, core_q8, core_q8, 1, glow_mid);
    draw_lightning_seg_q8(it, fb, x3, y3, x4, y4, c_core, c_fork, core_q8, mid_q8,  1, glow_mid);
    draw_lightning_seg_q8(it, fb, x4, y4, x5, y5, c_core, c_fork, mid_q8,  0,       0, glow_tip);

    const int f1_dir = (x2 >= x1) ? 1 : -1;
    const int fx1 = x1 + f1_dir * sx(30), fy1 = y1 + sy(30);
    const int fx2 = fx1 + f1_dir * sx(22), fy2 = fy1 + sy(32);
    draw_lightning_seg_q8(it, fb, x1, y1, fx1, fy1, c_core, c_fork, fork_q8, (fork_q8 * 3) / 5, 0, glow_tip);
    draw_lightning_seg_q8(it, fb, fx1, fy1, fx2, fy2, c_fork, c_fork, (fork_q8 * 3) / 5, 0,     0, glow_tip);

    const int f2_dir = -f1_dir;
    const int gx1 = x3 + f2_dir * sx(26), gy1 = y3 + sy(28);
    const int gx2 = gx1 + f2_dir * sx(18), gy2 = gy1 + sy(26);
    const int f2_q8 = (fork_q8 * 4) / 5;
    draw_lightning_seg_q8(it, fb, x3, y3, gx1, gy1, c_core, c_fork, f2_q8, f2_q8 / 2, 0, glow_tip);
    draw_lightning_seg_q8(it, fb, gx1, gy1, gx2, gy2, c_fork, c_fork, f2_q8 / 2, 0,   0, glow_tip);
  }
}

LATTER_WX_NOINLINE void render_wind_gusts_and_leaves(Rgb565Surface &it, uint16_t *fb, int cy, bool is_night,
                                                     float dt_s, float precip_alpha, float par_x, float par_y,
                                                     WeatherParticleEngine &eng) {
  // 4 smooth curved tapered wind ribbons along flowing sine waves (D-107)
  const UiColor gust_c = is_night ? UiColor(182, 214, 248) : UiColor(240, 248, 255);
  const float dp_s = static_cast<float>(SCREEN_MIN_DIM) * (1.0f / 480.0f);
  const float w_f = static_cast<float>(SCREEN_W);
  const float h_f = static_cast<float>(SCREEN_H);
  const float base_a = (is_night ? 64.0f : 90.0f) * precip_alpha;

  for (int r = 0; r < 4; ++r) {
    const float period = 4.2f + static_cast<float>(r) * 0.85f;
    const float u = std::fmod(eng.phase_s + static_cast<float>(r) * 1.35f, period) / period;
    const float fade = fast_sin(u * PI_F);
    if (fade <= 0.04f) continue;

    const float base_y = h_f * (0.22f + static_cast<float>(r) * 0.165f) + par_y * 0.28f;
    const float ribbon_len = w_f * ((r & 1) ? 0.42f : 0.34f);
    const float head_x = -ribbon_len * 0.30f + u * (w_f + ribbon_len * 1.45f) + par_x * 0.35f;
    const float amp = (13.0f + static_cast<float>(r) * 3.0f) * dp_s;

    static constexpr int kSegs = 16;
    float prev_xf = 0.0f, prev_yf = 0.0f;
    int prev_a = 0;
    for (int s = 0; s <= kSegs; ++s) {
      const float f = static_cast<float>(s) * (1.0f / static_cast<float>(kSegs));
      const float xf = head_x - ribbon_len * (1.0f - f);
      const float yf = base_y + fast_sin(xf * 0.011f + static_cast<float>(r) * 2.1f - eng.phase_s * 1.4f) * amp;
      const float taper = fast_sin(f * PI_F);
      const int seg_a = static_cast<int>(base_a * fade * taper);
      if (s > 0 && (prev_a > 2 || seg_a > 2)) {
        const int rib_w_q8 = (SCREEN_MIN_DIM >= 600 && taper > 0.45f) ? 384 : 272;
        draw_tapered_streak_aa_q8(it, fb, prev_xf, prev_yf, xf, yf, gust_c, gust_c, prev_a, seg_a, rib_w_q8);
      }
      prev_xf = xf;
      prev_yf = yf;
      prev_a = seg_a;
    }
  }

  if (precip_alpha <= 0.20f) return;
  for (int i = 0; i < WeatherParticleEngine::kLeafCount; i++) {
    const float h_spd = 135.0f + hash2d_01(i * 19 + 5, 13) * 85.0f;
    const float h_y0  = -155.0f + hash2d_01(i * 37 + 9, 27) * 235.0f;
    const float h_z0  = -95.0f + hash2d_01(i * 53 + 3, 41) * 205.0f;
    eng.leaf_x[i] += h_spd * dt_s;
    if (eng.leaf_x[i] > 240.0f) eng.leaf_x[i] -= 480.0f;
    const float fi = static_cast<float>(i);
    const float lx_3d = eng.leaf_x[i];
    const float ly_3d = h_y0 + fast_sin(eng.phase_s * 2.5f + fi * 0.9f) * 18.0f + fast_cos(lx_3d * 0.018f + fi) * 9.0f;
    const float lz_3d = h_z0 + fast_sin(eng.phase_s * 1.8f + fi * 1.4f) * 32.0f;
    const float rx = eng.phase_s * (2.6f + static_cast<float>(i % 3) * 0.7f) + fi * 1.1f;
    const float ry = eng.phase_s * (3.1f + static_cast<float>(i % 4) * 0.5f) + fi * 0.7f;
    const float rz = 0.25f * fast_sin(eng.phase_s * 2.2f + fi) + 0.15f;

    const float lum_scale = (is_night ? 0.72f : 1.0f) * precip_alpha;
    UiColor c_leaf, c_vein;
    const int pal_id = i & 3;
    if (pal_id == 0) {
      c_leaf = scale_color(UiColor(110, 182, 82), lum_scale);
      c_vein = scale_color(UiColor(165, 225, 130), lum_scale);
    } else if (pal_id == 1) {
      c_leaf = scale_color(UiColor(235, 188, 48), lum_scale);
      c_vein = scale_color(UiColor(255, 230, 120), lum_scale);
    } else if (pal_id == 2) {
      c_leaf = scale_color(UiColor(228, 118, 42), lum_scale);
      c_vein = scale_color(UiColor(255, 175, 95), lum_scale);
    } else {
      c_leaf = scale_color(UiColor(82, 152, 92), lum_scale);
      c_vein = scale_color(UiColor(135, 205, 145), lum_scale);
    }
    draw_tumbling_leaf_3d(it, {lx_3d + par_x * 0.7f, ly_3d + par_y * 0.7f, lz_3d},
                          rx, ry, rz, 1.05f, c_leaf, c_vein, cy);
  }
}

void render_snowfall_fx(Rgb565Surface &it, uint16_t *fb, bool is_night,
                        float dt_s, float precip_alpha, float par_x, float par_y,
                        WeatherParticleEngine &eng) {
  const UiColor c_core(255, 255, 255);
  const UiColor c_arm  = is_night ? UiColor(215, 235, 255) : UiColor(230, 245, 255);
  const float v_scale = std::sqrt(static_cast<float>(SCREEN_H) * (1.0f / 466.0f));
  const float flake_scale = std::max<float>(1.0f, static_cast<float>(std::min<int>(SCREEN_W, SCREEN_H)) * (1.0f / 420.0f));
  const float margin_y = 10.0f * flake_scale;
  const float cycle_h = static_cast<float>(SCREEN_H) + 2.0f * margin_y;
  const int margin_x = static_cast<int>(std::ceil(8.0f * flake_scale));
  const int snow_span_w = std::max<int>(32, SCREEN_W + 2 * margin_x);
  const bool day_contrast = !is_night;

  for (int i = 0; i < WeatherParticleEngine::kSnowCount; i++) {
    const int tier_mod = i % 10;
    const float depth_u = (tier_mod >= 7) ? 0.96f : ((tier_mod >= 3) ? 0.56f : 0.18f);
    const float depth_par = 0.28f + 0.65f * depth_u;
    const int pass_seed = static_cast<int>(static_cast<uint32_t>(eng.snow_pass[i]) * 747796405U +
                                           static_cast<uint32_t>(i) * 2654435761U);
    const float spd_y = (24.0f + depth_u * 26.0f + hash2d_01(pass_seed, 23) * 16.0f) * v_scale;

    eng.snow_y[i] += spd_y * dt_s;
    if (eng.snow_y[i] >= cycle_h) {
      eng.snow_y[i] = std::fmod(eng.snow_y[i], cycle_h);
      eng.snow_pass[i]++;
    }

    const int draw_seed = static_cast<int>(static_cast<uint32_t>(eng.snow_pass[i]) * 747796405U +
                                           static_cast<uint32_t>(i) * 2654435761U);
    const float rx_u  = hash2d_01(draw_seed, 13);
    const float r_jit = hash2d_01(draw_seed, 29);
    const float phase = hash2d_01(draw_seed, 41) * (2.0f * PI_F);
    const float base_lane =
        (eng.snow_pass[i] == 0U)
            ? ((static_cast<float>((i * 17 + 5) % WeatherParticleEngine::kSnowCount) + rx_u) *
               (1.0f / static_cast<float>(WeatherParticleEngine::kSnowCount)))
            : rx_u;
    const float swirl_ang = eng.phase_s * (1.10f + 0.35f * depth_u) + phase;
    const float swirl_px = fast_sin(swirl_ang) * (7.5f + 5.5f * depth_u) * flake_scale;
    const float margin_x_f = static_cast<float>(margin_x);
    const float snow_span_w_f = static_cast<float>(snow_span_w);
    float sx = -margin_x_f + base_lane * snow_span_w_f + swirl_px + par_x * depth_par;
    const float sy = eng.snow_y[i] - margin_y + par_y * depth_par;
    while (sx < -margin_x_f) sx += snow_span_w_f;
    while (sx >= static_cast<float>(SCREEN_W) + margin_x_f) sx -= snow_span_w_f;

    if (tier_mod >= 7) {
      draw_soft_snowflake_q8(it, fb, sx, sy, (3.15f + r_jit * 0.55f) * flake_scale,
                             static_cast<int>(255.0f * precip_alpha), true, day_contrast, c_core, c_arm);
    } else if (tier_mod >= 3) {
      draw_soft_snowflake_q8(it, fb, sx, sy, (2.25f + r_jit * 0.45f) * flake_scale,
                             static_cast<int>(242.0f * precip_alpha), false, day_contrast, c_core, c_arm);
    } else {
      draw_soft_snowflake_q8(it, fb, sx, sy, (1.55f + r_jit * 0.30f) * flake_scale,
                             static_cast<int>(212.0f * precip_alpha), false, false, c_core, c_arm);
    }
  }
}

// Dedicated Hail & Sleet renderer (D-107): steeply-angled sleet mix streaks +
// crisp specular white-ice hail pellets with faceted highlight glint.
LATTER_WX_NOINLINE void render_hail_sleet_fx(Rgb565Surface &it, uint16_t *fb, bool is_night,
                                             float phase_s, float precip_alpha,
                                             float par_x, float par_y) {
  const float dp_s = static_cast<float>(SCREEN_MIN_DIM) * (1.0f / 480.0f);
  const float v_scale = std::sqrt(static_cast<float>(SCREEN_H) * (1.0f / 466.0f));
  const float w_span = static_cast<float>(SCREEN_W) + 32.0f * dp_s;
  const float h_span = static_cast<float>(SCREEN_H) + 32.0f * dp_s;
  static constexpr float kSlant = 0.28f;
  static constexpr int kSkyInset = LATTER_ROUND_DISPLAY ? 5 : 0;

  // 1. Steeply slanted translucent sleet mix streaks with per-wrap lane randomization
  const UiColor sleet_c = is_night ? UiColor(182, 210, 242) : UiColor(216, 234, 252);
  const int sleet_a = static_cast<int>((is_night ? 92.0f : 112.0f) * precip_alpha);
  const float sleet_len_f = std::max<float>(16.0f, 28.0f * dp_s);
  for (int i = 0; i < 34; ++i) {
    const int seed = i * 59 + 17;
    const float vy = (210.0f + hash2d_01(seed, 11) * 145.0f) * v_scale;
    const float vx = vy * kSlant;
    const float raw_y = hash2d_01(seed, 37) * h_span + phase_s * vy + par_y * 0.35f;
    const int pass_idx = static_cast<int>(std::floor(raw_y / h_span));
    const float y = (raw_y - static_cast<float>(pass_idx) * h_span) - 16.0f * dp_s;
    const float raw_x = hash2d_01(seed + pass_idx * 131, 23) * w_span + phase_s * vx + par_x * 0.35f;
    const float x = (raw_x - std::floor(raw_x / w_span) * w_span) - 16.0f * dp_s;
    draw_tapered_streak_aa_q8(it, fb, x - sleet_len_f * kSlant, y - sleet_len_f,
                              x, y, sleet_c, sleet_c, sleet_a / 4, sleet_a, 256);
  }

  // 2. Crisp specular white-ice hail pellets with sub-pixel AA rims & trailing motion wake
  const UiColor ice_body(216, 236, 255);
  const UiColor ice_glint(255, 255, 255);
  const UiColor m_body = map_panel_color(ice_body);
  const UiColor m_glint = map_panel_color(ice_glint);
  const int body_r5 = m_body.r >> 3, body_g6 = m_body.g >> 2, body_b5 = m_body.b >> 3;
  const int glint_r5 = m_glint.r >> 3, glint_g6 = m_glint.g >> 2, glint_b5 = m_glint.b >> 3;
  const int endian_mode = (fb != nullptr) ? active_frame_endian_mode() : 0;
  const int body_a = static_cast<int>(224.0f * precip_alpha);
  const int glint_a = static_cast<int>(252.0f * precip_alpha);
  const float wake_len_f = std::max<float>(6.0f, 10.0f * dp_s);
  const int y_clip_lo = clip_y0(), y_clip_hi = clip_y1();
  for (int i = 0; i < 32; ++i) {
    const int seed = i * 101 + 29;
    const float vy = (255.0f + hash2d_01(seed, 13) * 165.0f) * v_scale;
    const float vx = vy * kSlant;
    const float raw_y = hash2d_01(seed, 43) * h_span + phase_s * vy + par_y * 0.65f;
    const int pass_idx = static_cast<int>(std::floor(raw_y / h_span));
    const float y = (raw_y - static_cast<float>(pass_idx) * h_span) - 16.0f * dp_s;
    const float raw_x = hash2d_01(seed + pass_idx * 131, 29) * w_span + phase_s * vx + par_x * 0.65f;
    const float x = (raw_x - std::floor(raw_x / w_span) * w_span) - 16.0f * dp_s;
    const float r_f = std::max(1.85f, (2.0f + 1.6f * hash2d_01(seed, 59)) * dp_s);
    const float r_bound = r_f + 1.0f;
    if (y + r_bound < static_cast<float>(y_clip_lo) || y - r_bound - wake_len_f > static_cast<float>(y_clip_hi) ||
        x + r_bound < 0.0f || x - r_bound >= static_cast<float>(SCREEN_W)) {
      continue;
    }
    draw_tapered_streak_aa_q8(it, fb, x - wake_len_f * kSlant, y - wake_len_f,
                              x, y, ice_body, ice_body, 0, body_a / 3, 256);

    const int py0 = std::max(y_clip_lo, static_cast<int>(std::floor(y - r_bound)));
    const int py1 = std::min(y_clip_hi, static_cast<int>(std::ceil(y + r_bound)));
    const int px0 = std::max(0, static_cast<int>(std::floor(x - r_bound)));
    const int px1 = std::min(SCREEN_W - 1, static_cast<int>(std::ceil(x + r_bound)));
    const float glint_r2 = std::max(1.0f, r_f * r_f * 0.34f);
    for (int py = py0; py <= py1; ++py) {
      const float dy = static_cast<float>(py) - y;
      const float ey = dy * (4.0f * 0.23570226f);
      const float ey2 = ey * ey;
      uint16_t *dst_row = (fb != nullptr) ? (fb + static_cast<size_t>(py) * SCREEN_W) : nullptr;
      for (int px = px0; px <= px1; ++px) {
        if (!is_inside_bezel(px, py, kSkyInset)) continue;
        const float dx = static_cast<float>(px) - x;
        const float ex = (dx * 5.0f - dy) * 0.23570226f;
        const float dist = fast_sqrtf_lunar(ex * ex + ey2);
        const float cov = std::clamp(r_f + 0.5f - dist, 0.0f, 1.0f);
        if (cov <= 0.02f) continue;
        const bool is_glint = (dx <= 0.25f && dy <= 0.25f && (dx * dx + dy * dy) <= glint_r2);
        const int a_q8 = std::min(256, static_cast<int>(static_cast<float>(is_glint ? glint_a : body_a) * cov));
        if (a_q8 <= 1) continue;
        if (dst_row != nullptr) {
          if (is_glint) blend_fb_px_mapped_q8(dst_row[px], glint_r5, glint_g6, glint_b5, a_q8, endian_mode);
          else blend_fb_px_mapped_q8(dst_row[px], body_r5, body_g6, body_b5, a_q8, endian_mode);
        } else {
          blend_sky_pixel_q8(it, nullptr, px, py, is_glint ? ice_glint : ice_body, a_q8);
        }
      }
    }
  }
}

}  // namespace

#undef LATTER_WX_NOINLINE

}  // namespace latter_ui
