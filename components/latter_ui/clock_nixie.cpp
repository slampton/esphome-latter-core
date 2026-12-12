#include "clock_nixie_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace latter_ui {
using namespace latter_core;

// ==============================================================================
// Physical Nixie Vacuum-Tube Clock Engine (components/latter_ui/clock_nixie.cpp)
// Pure C++20 — compiles cleanly across all 9 canonical panel geometries.
// - Pure #000000 OLED canvas with individual floating machined sockets
// - Custom bent-wire IN-18/Dalibor Farny SDF numerals (0-9) in evictable PSRAM
// - Authentic IN-18 stacked unlit ghost cathodes (front occlusion + rear bounce)
// - Hexagonal honeycomb wire-mesh anode cage (IPS-safe pitch >= 8 px)
// - Blown-glass exhaust pip, curved cylindrical Fresnel & specular reflections
// - Miniature glass INS-1 neon separator capsule(s) with matching sockets
// - Adaptive 4-tube (HH:MM) / 6-tube (HH:MM:SS on Desk & wide rect ActiveApp)
// - ~280 ms incandescent cross-fade + brief hourly slot-machine roll (0 FPS idle)
// ==============================================================================

namespace {

#if defined(__GNUC__) || defined(__clang__)
#define LATTER_NX_NOINLINE __attribute__((noinline))
#else
#define LATTER_NX_NOINLINE
#endif

constexpr uint32_t kNixieFadeMs = 280U;
constexpr uint32_t kNixieRollDigitMs = 70U;
constexpr uint32_t kNixieRollStaggerMs = 65U;
constexpr uint32_t kNixieRollSettleMs = 180U;
constexpr uint32_t kNixieAnimSafetyMarginMs = 250U;

// Authentic Soviet IN-18 physical front-to-back cathode stack order:
//   depth 0 (frontmost) .. 9 (deepest): 3, 8, 9, 4, 0, 5, 7, 2, 6, 1
constexpr uint8_t kNixieStackDepth[10] = {4, 9, 7, 0, 3, 5, 8, 6, 1, 2};

// ------------------------------------------------------------------------------
// 1. Animation State Machine (Cross-Fade & Hourly Anti-Poisoning Roll)
// ------------------------------------------------------------------------------
enum class NixieAnimKind : uint8_t {
  None = 0,
  CrossFade = 1,
  HourlyRoll = 2,
};

struct NixieClockState {
  bool initialized{false};
  bool anim_active{false};
  NixieAnimKind anim_kind{NixieAnimKind::None};
  uint32_t anim_start_ms{0U};
  uint32_t anim_duration_ms{0U};
  int last_hour{-1};
  int last_min{-1};
  int last_sec{-1};
  uint8_t prev_digits[6]{};
  uint8_t cur_digits[6]{};
  uint8_t tube_count{4U};
};

NixieClockState &nixie_state() noexcept {
  static NixieClockState st{};
  return st;
}

// ------------------------------------------------------------------------------
// 2. Evictable PSRAM Cathode Distance-Field Cache (2 size slots: main + sec)
// ------------------------------------------------------------------------------
struct WireSeg {
  float x0, y0, x1, y1;
};

struct NixieSizeCache {
  int tube_w{0};
  int tube_h{0};
  int box_w{0};
  int box_h{0};
  float wire_r{1.5f};
  float max_halo{18.0f};
  uint8_t *sdf[10]{};
  uint8_t glow_lut[256][3]{};
};

struct NixieCachePool {
  NixieSizeCache slots[2]{};  // 0 = main tubes, 1 = seconds tubes
  WireSeg seg_scratch[56]{};
};

NixieCachePool &nixie_cache_pool() noexcept {
  static NixieCachePool pool{};
  return pool;
}

struct NixiePsramEvictorRegistrar {
  NixiePsramEvictorRegistrar() noexcept {
    register_psram_cache_evictor(&nixie_cache_drop, true);
  }
};
const NixiePsramEvictorRegistrar kNixiePsramEvictorRegistrar{};

inline void release_size_cache(NixieSizeCache &sc) noexcept {
  for (int d = 0; d < 10; ++d) {
    if (sc.sdf[d] != nullptr) {
      ui_psram_free(sc.sdf[d]);
      sc.sdf[d] = nullptr;
    }
  }
  sc.tube_w = 0;
  sc.tube_h = 0;
  sc.box_w = 0;
  sc.box_h = 0;
}

inline void build_glow_lut(NixieSizeCache &sc) noexcept {
  const float wr = sc.wire_r;
  const float mh = sc.max_halo;
  for (int i = 0; i < 256; ++i) {
    const float d = (static_cast<float>(i) / 255.0f) * mh;
    float r = 0.0f, g = 0.0f, b = 0.0f;

    if (d <= wr) {
      // Hot incandescent wire core: pale champagne-gold at center -> rich amber at edge
      const float t = d / std::max(0.25f, wr);
      const float t2 = t * t;
      r = 255.0f;
      g = 236.0f - 52.0f * t2;
      b = 182.0f - 106.0f * t2;
    } else if (d <= wr * 2.5f) {
      // Intense inner neon ionization mantle hugging the wire cathode
      const float t = (d - wr) / std::max(0.25f, wr * 1.5f);
      const float s = t * t * (3.0f - 2.0f * t);
      r = 255.0f - 12.0f * s;
      g = 184.0f - 118.0f * s;
      b = 76.0f - 70.0f * s;
    } else if (d <= wr * 6.0f) {
      // Mid fiery red-orange neon discharge sheath
      const float t = (d - wr * 2.5f) / std::max(0.5f, wr * 3.5f);
      const float decay = std::exp(-t * 1.55f);
      r = 243.0f * decay;
      g = 66.0f * decay * decay;
      b = 6.0f * decay * decay;
    } else {
      // Smooth deep vermilion outer plasma fade to zero (zero ring discontinuity)
      const float t0 = 1.0f;
      const float d0 = std::exp(-t0 * 1.55f);
      const float r0 = 243.0f * d0;
      const float g0 = 66.0f * d0 * d0;
      const float b0 = 6.0f * d0 * d0;
      const float u = std::clamp((d - wr * 6.0f) / std::max(1.0f, mh - wr * 6.0f), 0.0f, 1.0f);
      const float env = (1.0f - u) * (1.0f - u) * std::exp(-u * 1.9f);
      r = r0 * env;
      g = g0 * env;
      b = b0 * env;
    }

    sc.glow_lut[i][0] = static_cast<uint8_t>(std::clamp(r + 0.5f, 0.0f, 255.0f));
    sc.glow_lut[i][1] = static_cast<uint8_t>(std::clamp(g + 0.5f, 0.0f, 255.0f));
    sc.glow_lut[i][2] = static_cast<uint8_t>(std::clamp(b + 0.5f, 0.0f, 255.0f));
  }
}

inline void configure_size_cache(NixieSizeCache &sc, int tw, int th) noexcept {
  if (sc.tube_w == tw && sc.tube_h == th && sc.box_w > 0 && sc.box_h > 0) return;
  release_size_cache(sc);
  sc.tube_w = tw;
  sc.tube_h = th;
  sc.box_w = std::max(24, (tw * 82) / 100);
  sc.box_h = std::max(36, (th * 70) / 100);
  sc.wire_r = std::max(1.15f, static_cast<float>(tw) * 0.0175f);
  sc.max_halo = std::clamp(static_cast<float>(tw) * 0.28f, 12.0f, 44.0f);
  build_glow_lut(sc);
}

// ------------------------------------------------------------------------------
// 3. Bent-Wire IN-18 / Dalibor Farny Vector Digit Builder (0-9)
//    Normalized coords: u in [-0.5, +0.5], v in [-0.5, +0.5]
// ------------------------------------------------------------------------------
struct WirePathBuilder {
  WireSeg *out;
  int cap;
  int count{0};
  float ox{0.0f}, oy{0.0f}, sx{1.0f}, sy{1.0f};

  void line(float u0, float v0, float u1, float v1) noexcept {
    if (count >= cap) return;
    out[count++] = WireSeg{ox + u0 * sx, oy + v0 * sy, ox + u1 * sx, oy + v1 * sy};
  }

  void arc(float cu, float cv, float ru, float rv, float deg0, float deg1, int steps) noexcept {
    if (steps < 1) steps = 1;
    const float a0 = deg0 * (PI_F / 180.0f);
    const float a1 = deg1 * (PI_F / 180.0f);
    float pu = cu + ru * std::cos(a0);
    float pv = cv + rv * std::sin(a0);
    for (int i = 1; i <= steps; ++i) {
      const float a = a0 + (a1 - a0) * (static_cast<float>(i) / static_cast<float>(steps));
      const float nu = cu + ru * std::cos(a);
      const float nv = cv + rv * std::sin(a);
      line(pu, pv, nu, nv);
      pu = nu;
      pv = nv;
    }
  }
};

LATTER_NX_NOINLINE int build_nixie_digit_segs(int digit, float ox, float oy,
                                              float sx, float sy,
                                              WireSeg *out, int cap) noexcept {
  WirePathBuilder b{out, cap, 0, ox, oy, sx, sy};
  switch (digit) {
    case 0:
      // Graceful tall vertical stadium oval
      b.arc(0.0f, -0.20f, 0.31f, 0.26f, -180.0f, 0.0f, 12);
      b.line(0.31f, -0.20f, 0.31f, 0.20f);
      b.arc(0.0f, 0.20f, 0.31f, 0.26f, 0.0f, 180.0f, 12);
      b.line(-0.31f, 0.20f, -0.31f, -0.20f);
      break;
    case 1:
      // Classic IN-18 angled top flag + tall vertical stem + subtle foot
      b.line(-0.17f, -0.27f, 0.04f, -0.46f);
      b.line(0.04f, -0.46f, 0.04f, 0.46f);
      b.line(-0.13f, 0.46f, 0.20f, 0.46f);
      break;
    case 2:
      // Graceful Dalibor Farny / IN-18 arched 2
      b.arc(0.0f, -0.22f, 0.30f, 0.24f, -162.0f, 18.0f, 14);
      {
        const float a_end = 18.0f * (PI_F / 180.0f);
        const float x_e = 0.30f * std::cos(a_end);
        const float y_e = -0.22f + 0.24f * std::sin(a_end);
        b.line(x_e, y_e, 0.12f, 0.06f);
        b.line(0.12f, 0.06f, -0.31f, 0.46f);
      }
      b.line(-0.31f, 0.46f, 0.32f, 0.46f);
      break;
    case 3:
      // Iconic flat-top Nixie 3 with diagonal waist + rounded lower belly
      b.line(-0.27f, -0.46f, 0.28f, -0.46f);
      {
        const float a0 = -98.0f * (PI_F / 180.0f);
        const float sx0 = 0.32f * std::cos(a0);
        const float sy0 = 0.19f + 0.27f * std::sin(a0);
        b.line(0.28f, -0.46f, sx0, sy0);
      }
      b.arc(0.0f, 0.19f, 0.32f, 0.27f, -98.0f, 162.0f, 18);
      break;
    case 4:
      // Classic sharp bent-wire 4
      b.line(0.14f, -0.46f, -0.33f, 0.16f);
      b.line(-0.33f, 0.16f, 0.33f, 0.16f);
      b.line(0.14f, -0.46f, 0.14f, 0.46f);
      break;
    case 5:
      // Classic vintage Nixie 5: flat top bar, angled drop, full lower loop
      b.line(0.27f, -0.46f, -0.23f, -0.46f);
      b.line(-0.23f, -0.46f, -0.28f, -0.05f);
      {
        const float a0 = -132.0f * (PI_F / 180.0f);
        const float sx0 = 0.32f * std::cos(a0);
        const float sy0 = 0.19f + 0.27f * std::sin(a0);
        b.line(-0.28f, -0.05f, sx0, sy0);
      }
      b.arc(0.0f, 0.19f, 0.32f, 0.27f, -132.0f, 162.0f, 18);
      break;
    case 6:
      // Sweeping curved upper spine tangent into closed lower circular loop
      b.arc(0.24f, 0.20f, 0.55f, 0.67f, -96.0f, -180.0f, 12);
      b.arc(0.0f, 0.20f, 0.31f, 0.26f, -180.0f, 180.0f, 20);
      break;
    case 7:
      // Flat top wire + gracefully curved bent-wire stem
      b.line(-0.31f, -0.46f, 0.32f, -0.46f);
      b.line(0.32f, -0.46f, 0.18f, -0.16f);
      b.line(0.18f, -0.16f, 0.00f, 0.16f);
      b.line(0.00f, 0.16f, -0.11f, 0.46f);
      break;
    case 8:
      // Classic hourglass 8: tighter top loop over fuller bottom loop
      b.arc(0.0f, -0.24f, 0.26f, 0.22f, 0.0f, 360.0f, 18);
      b.arc(0.0f, 0.22f, 0.32f, 0.24f, 0.0f, 360.0f, 20);
      break;
    case 9:
    default:
      // Exact companion of 6: closed upper loop + sweeping curved lower spine
      b.arc(0.0f, -0.20f, 0.31f, 0.26f, 0.0f, 360.0f, 20);
      b.arc(-0.24f, -0.20f, 0.55f, 0.67f, 0.0f, 84.0f, 12);
      break;
  }
  return b.count;
}

inline float point_seg_dist2(float px, float py, const WireSeg &s) noexcept {
  const float vx = s.x1 - s.x0;
  const float vy = s.y1 - s.y0;
  const float wx = px - s.x0;
  const float wy = py - s.y0;
  const float len2 = vx * vx + vy * vy;
  float t = (len2 > 1e-5f) ? ((wx * vx + wy * vy) / len2) : 0.0f;
  if (t < 0.0f) t = 0.0f;
  else if (t > 1.0f) t = 1.0f;
  const float dx = wx - t * vx;
  const float dy = wy - t * vy;
  return dx * dx + dy * dy;
}

LATTER_NX_NOINLINE const uint8_t *ensure_digit_sdf(NixieSizeCache &sc, int digit) noexcept {
  if (digit < 0 || digit > 9 || sc.box_w <= 0 || sc.box_h <= 0) return nullptr;
  if (sc.sdf[digit] != nullptr) return sc.sdf[digit];

  const size_t bytes = static_cast<size_t>(sc.box_w) * static_cast<size_t>(sc.box_h);
  uint8_t *buf = static_cast<uint8_t *>(ui_psram_malloc(bytes));
  if (buf == nullptr) return nullptr;

  auto &pool = nixie_cache_pool();
  const float cx = 0.5f * static_cast<float>(sc.box_w);
  const float cy = 0.5f * static_cast<float>(sc.box_h);
  const float sx = static_cast<float>(sc.tube_w) * 0.62f;
  const float sy = static_cast<float>(sc.tube_h) * 0.57f;
  const int n_segs = build_nixie_digit_segs(digit, cx, cy, sx, sy, pool.seg_scratch, 56);

  const float max_d = sc.max_halo;
  const float max_d2 = max_d * max_d;
  const float q_scale = 255.0f / std::max(1.0f, max_d);

  for (int py = 0; py < sc.box_h; ++py) {
    const float fy = static_cast<float>(py) + 0.5f;
    uint8_t *row = buf + static_cast<size_t>(py) * static_cast<size_t>(sc.box_w);
    for (int px = 0; px < sc.box_w; ++px) {
      const float fx = static_cast<float>(px) + 0.5f;
      float best_d2 = max_d2;
      for (int s = 0; s < n_segs; ++s) {
        const float d2 = point_seg_dist2(fx, fy, pool.seg_scratch[s]);
        if (d2 < best_d2) best_d2 = d2;
      }
      if (best_d2 >= max_d2) {
        row[px] = 255U;
      } else {
        const float q = std::sqrt(best_d2) * q_scale;
        row[px] = (q >= 254.5f) ? 255U : static_cast<uint8_t>(q + 0.5f);
      }
    }
  }
  sc.sdf[digit] = buf;
  return buf;
}

// ------------------------------------------------------------------------------
// 4. Pixel Output & Dither Helpers (Single-Map IPS + Bayer4 RGB565 + Fallback)
// ------------------------------------------------------------------------------
inline uint16_t nixie_dither_rgb565(uint32_t r88, uint32_t g88, uint32_t b88, int bayer) noexcept {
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

inline void nixie_put_rgb_q88(Rgb565Surface &it, uint16_t *fb, int px, int py,
                              uint32_t r88, uint32_t g88, uint32_t b88) noexcept {
  if (fb != nullptr) {
    map_panel_color_q88(r88, g88, b88);
    const uint16_t raw = nixie_dither_rgb565(r88, g88, b88, kBayer4[py & 3][px & 3]);
    fb[static_cast<size_t>(py) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(px)] =
        encode_hw_rgb565_raw(raw);
  } else {
    fast_pixel(it, px, py,
               UiColor{static_cast<uint8_t>(std::min<uint32_t>(255U, r88 >> 8)),
                       static_cast<uint8_t>(std::min<uint32_t>(255U, g88 >> 8)),
                       static_cast<uint8_t>(std::min<uint32_t>(255U, b88 >> 8))});
  }
}

// Fast integer 6-sided hexagonal honeycomb anode mesh test (pitch >= 8 px, IPS-safe).
inline bool is_hex_mesh_wire(int lx, int ly, int hx, int hy) noexcept {
  const int per_x = hx * 2;
  const int per_y = hy * 4;
  int rx = lx % per_x;
  if (rx < 0) rx += per_x;
  int ry = ly % per_y;
  if (ry < 0) ry += per_y;

  if (ry < hy) {
    return (rx == 0);
  }
  if (ry < hy * 2) {
    const int t = ry - hy;
    const int d1 = (t * hx + (hy >> 1)) / hy;
    const int d2 = per_x - d1;
    return (rx == d1) || (rx == (d2 % per_x));
  }
  if (ry < hy * 3) {
    return (rx == hx);
  }
  const int t = ry - hy * 3;
  const int d1 = hx - (t * hx + (hy >> 1)) / hy;
  const int d2 = hx + (t * hx + (hy >> 1)) / hy;
  return (rx == d1) || (rx == (d2 % per_x));
}

// Select 1 deeper rear unlit ghost digit and 1 shallower front unlit ghost digit
// using authentic IN-18 physical cathode stack depths.
inline void pick_ghost_digits(int active_d, int &out_rear_d, int &out_front_d) noexcept {
  const uint8_t cur_depth = kNixieStackDepth[std::clamp(active_d, 0, 9)];
  // Rear ghost: prefer visually rich curved wire digits ('8', '0', '9', '6') behind active
  static constexpr int kRearPrefs[5] = {8, 0, 6, 2, 5};
  out_rear_d = -1;
  for (int cand : kRearPrefs) {
    if (cand != active_d && kNixieStackDepth[cand] > cur_depth) {
      out_rear_d = cand;
      break;
    }
  }
  if (out_rear_d < 0) {
    out_rear_d = (active_d == 0) ? 5 : 0;
  }

  // Front ghost: only if there is a shallower digit physically in front of active_d
  static constexpr int kFrontPrefs[4] = {3, 8, 9, 4};
  out_front_d = -1;
  for (int cand : kFrontPrefs) {
    if (cand != active_d && cand != out_rear_d && kNixieStackDepth[cand] < cur_depth) {
      out_front_d = cand;
      break;
    }
  }
}

// ------------------------------------------------------------------------------
// 5. Fallback Vector Renderer (if PSRAM allocation fails under extreme OOM)
// ------------------------------------------------------------------------------
LATTER_NX_NOINLINE void render_tube_oom_fallback(Rgb565Surface &it, const NixieTubeRect &tr,
                                                 int digit, float gain) noexcept {
  auto &pool = nixie_cache_pool();
  const float cx = static_cast<float>(tr.x0) + 0.5f * static_cast<float>(tr.w);
  const float cy = static_cast<float>(tr.y0) + 0.52f * static_cast<float>(tr.h);
  const float sx = static_cast<float>(tr.w) * 0.62f;
  const float sy = static_cast<float>(tr.h) * 0.57f;
  const int n = build_nixie_digit_segs(digit, cx, cy, sx, sy, pool.seg_scratch, 56);
  const float wr = std::max(1.2f, static_cast<float>(tr.w) * 0.018f);
  const int a_halo = static_cast<int>(std::clamp(gain * 96.0f, 0.0f, 255.0f));
  const int a_mid = static_cast<int>(std::clamp(gain * 210.0f, 0.0f, 255.0f));
  const int a_core = static_cast<int>(std::clamp(gain * 255.0f, 0.0f, 255.0f));
  for (int i = 0; i < n; ++i) {
    const auto &s = pool.seg_scratch[i];
    ui::draw_aa_line(it, s.x0, s.y0, s.x1, s.y1, wr * 4.5f, UiColor(220, 48, 4), a_halo);
    ui::draw_aa_line(it, s.x0, s.y0, s.x1, s.y1, wr * 2.2f, UiColor(255, 118, 22), a_mid);
    ui::draw_aa_line(it, s.x0, s.y0, s.x1, s.y1, wr * 1.1f, UiColor(255, 224, 152), a_core);
  }
}

// ------------------------------------------------------------------------------
// 6. Single-Tube Physical Renderer (Exhaust Pip + Blown Glass + Floating Socket)
// ------------------------------------------------------------------------------
LATTER_NX_NOINLINE void render_exhaust_pip(Rgb565Surface &it, uint16_t *fb,
                                           int cx, int dome_y0, int tw, int pip_h,
                                           float glow_strength) noexcept {
  if (pip_h < 4) return;
  const int y_start = dome_y0 - pip_h;
  const int y_end = dome_y0 + 2;
  const int y_lo = std::max(y_start, clip_y0());
  const int y_hi = std::min(y_end, clip_y1());
  if (y_lo > y_hi) return;

  const float base_hw = std::max(3.5f, static_cast<float>(tw) * 0.115f);
  const float tip_hw = std::max(1.1f, static_cast<float>(tw) * 0.022f);
  const float fcx = static_cast<float>(cx) + 0.5f;

  for (int py = y_lo; py <= y_hi; ++py) {
    // u = 0 at apex of pip, 1 at base joining dome crown
    const float u = std::clamp(static_cast<float>(py - y_start) / static_cast<float>(pip_h), 0.0f, 1.0f);
    const float hw = tip_hw + (base_hw - tip_hw) * (u * u * 0.65f + u * 0.35f);
    const int x_lo = std::max(0, static_cast<int>(std::floor(fcx - hw - 1.5f)));
    const int x_hi = std::min(SCREEN_W - 1, static_cast<int>(std::ceil(fcx + hw + 1.5f)));
    const float base_warm = u * u * glow_strength;

    for (int px = x_lo; px <= x_hi; ++px) {
      const float dx = (static_cast<float>(px) + 0.5f) - fcx;
      const float adx = std::fabs(dx);
      const float cov = std::clamp(hw + 0.5f - adx, 0.0f, 1.0f);
      if (cov <= 0.001f) continue;

      const float nx = dx / std::max(1.0f, hw);
      // Dark smoky blown glass interior
      float r = 18.0f + 42.0f * base_warm;
      float g = 14.0f + 16.0f * base_warm;
      float b = 12.0f + 5.0f * base_warm;

      // Crisp left Fresnel wall + upper-left specular pinpoint glint on the pinched glass tip
      const float fres = std::pow(std::min(1.0f, std::fabs(nx)), 2.2f);
      r += 44.0f * fres;
      g += 38.0f * fres;
      b += 34.0f * fres;

      if (nx < -0.15f && nx > -0.82f) {
        const float gl = std::exp(-((nx + 0.48f) * (nx + 0.48f)) * 18.0f) * (1.0f - 0.45f * u);
        r += 96.0f * gl;
        g += 86.0f * gl;
        b += 78.0f * gl;
      }
      // Tiny apex highlight on tip dome
      if (u < 0.28f && adx < tip_hw + 0.8f) {
        const float cap = (1.0f - u / 0.28f) * 0.7f;
        r += 70.0f * cap;
        g += 62.0f * cap;
        b += 54.0f * cap;
      }

      const uint32_t r88 = static_cast<uint32_t>(std::clamp(r * cov, 0.0f, 255.0f) * 256.0f);
      const uint32_t g88 = static_cast<uint32_t>(std::clamp(g * cov, 0.0f, 255.0f) * 256.0f);
      const uint32_t b88 = static_cast<uint32_t>(std::clamp(b * cov, 0.0f, 255.0f) * 256.0f);
      nixie_put_rgb_q88(it, fb, px, py, r88, g88, b88);
    }
  }
}

LATTER_NX_NOINLINE void render_floating_socket(Rgb565Surface &it, uint16_t *fb,
                                               int x0, int y0, int tw, int sock_h,
                                               float glow_strength, int pin_count) noexcept {
  if (sock_h < 8) return;
  const int throat_h = std::clamp(sock_h / 4, 3, 7);
  const int lip_h = std::clamp(sock_h / 6, 2, 4);
  const int base_h = std::clamp(sock_h / 7, 2, 4);
  const int body_y0 = y0 + throat_h;
  const int body_y1 = y0 + sock_h - 1;
  const int y_lo = std::max(y0, clip_y0());
  const int y_hi = std::min(body_y1, clip_y1());
  if (y_lo > y_hi) return;

  const int sock_w = tw;
  const int sx0 = x0;
  const int sx1 = sx0 + sock_w - 1;
  const float fcx = static_cast<float>(x0) + 0.5f * static_cast<float>(tw);
  const float half_sw = 0.5f * static_cast<float>(sock_w);
  const float inv_sw = 1.0f / std::max(1.0f, half_sw);
  const int x_lo = std::max(0, sx0 - 1);
  const int x_hi = std::min(SCREEN_W - 1, sx1 + 1);
  const float pin_span = static_cast<float>(tw) * 0.72f;
  const float pin_step = (pin_count > 1) ? (pin_span / static_cast<float>(pin_count - 1)) : 1.0f;
  const float pin_x0 = fcx - 0.5f * pin_span;
  const float pin_r = std::max(0.75f, static_cast<float>(tw) * 0.012f);

  for (int py = y_lo; py <= y_hi; ++py) {
    const int dy_top = py - y0;
    if (dy_top < throat_h) {
      // Recessed dark socket throat with vertical copper/gold cathode pin leads
      const float pin_t = static_cast<float>(dy_top) / static_cast<float>(throat_h);
      const float warm_top = (1.0f - pin_t * 0.55f) * glow_strength;
      const float throat_hw = static_cast<float>(tw) * 0.44f;
      for (int px = x_lo; px <= x_hi; ++px) {
        const float fx = static_cast<float>(px) + 0.5f;
        const float dx = fx - fcx;
        if (std::fabs(dx) > throat_hw + 1.0f) continue;

        float r = 6.0f + 10.0f * warm_top * std::max(0.0f, 1.0f - (dx * dx) / (throat_hw * throat_hw));
        float g = 4.0f + 4.0f * warm_top * std::max(0.0f, 1.0f - (dx * dx) / (throat_hw * throat_hw));
        float b = 3.0f;

        // Check nearest cathode pin lead
        if (pin_count > 0 && fx >= pin_x0 - pin_r - 1.0f && fx <= pin_x0 + pin_span + pin_r + 1.0f) {
          const int idx = std::clamp(static_cast<int>(std::lround((fx - pin_x0) / pin_step)), 0, pin_count - 1);
          const float pin_cx = pin_x0 + static_cast<float>(idx) * pin_step;
          const float pd = std::fabs(fx - pin_cx);
          const float pcov = std::clamp(pin_r + 0.5f - pd, 0.0f, 1.0f);
          if (pcov > 0.0f) {
            const float shade = 0.68f + 0.32f * std::max(0.0f, 1.0f - std::fabs(dx) / throat_hw);
            const float pr = (138.0f + 78.0f * warm_top) * shade;
            const float pg = (86.0f + 36.0f * warm_top) * shade;
            const float pb = (46.0f + 10.0f * warm_top) * shade;
            r = r * (1.0f - pcov) + pr * pcov;
            g = g * (1.0f - pcov) + pg * pcov;
            b = b * (1.0f - pcov) + pb * pcov;
          }
        }
        nixie_put_rgb_q88(it, fb, px, py,
                          static_cast<uint32_t>(std::clamp(r, 0.0f, 255.0f) * 256.0f),
                          static_cast<uint32_t>(std::clamp(g, 0.0f, 255.0f) * 256.0f),
                          static_cast<uint32_t>(std::clamp(b, 0.0f, 255.0f) * 256.0f));
      }
      continue;
    }

    const int dy_body = py - body_y0;
    const int body_h = body_y1 - body_y0 + 1;
    const bool is_lip = (dy_body < lip_h);
    const bool is_flange = (dy_body >= body_h - base_h);
    const bool is_groove = (dy_body == (body_h * 58) / 100);
    const bool is_bottom_edge = (py == body_y1);

    // Subtle stepped taper: top lip slightly inset, lower flange full width
    const float row_hw = is_lip ? (half_sw - 0.6f)
                                : (is_flange ? (half_sw + 0.4f) : (half_sw - 0.2f));
    const float groove_k = is_groove ? 0.55f : 1.0f;

    for (int px = x_lo; px <= x_hi; ++px) {
      const float fx = static_cast<float>(px) + 0.5f;
      const float dx = fx - fcx;
      float cov = std::clamp(row_hw + 0.5f - std::fabs(dx), 0.0f, 1.0f);
      if (is_bottom_edge && std::fabs(dx) > row_hw - 2.0f) {
        cov *= 0.55f;
      }
      if (cov <= 0.001f) continue;

      const float nx = std::clamp(dx * inv_sw, -1.0f, 1.0f);
      // Cylindrical anisotropic brushed-metal shading (light slightly from upper-left)
      const float cyl = std::sqrt(std::max(0.05f, 1.0f - nx * nx * 0.82f));
      const float spec = std::exp(-((nx + 0.34f) * (nx + 0.34f)) * 9.5f);
      const float neon_pool = std::exp(-(nx * nx) * 2.6f) * glow_strength;

      float r = 0.0f, g = 0.0f, b = 0.0f;
      if (is_lip) {
        // Chamfered brushed-brass upper bezel collar catching warm orange tube reflection
        const float bevel = (dy_body == 0) ? 1.18f : 0.86f;
        r = (58.0f * cyl + 56.0f * spec) * bevel + 96.0f * neon_pool;
        g = (44.0f * cyl + 42.0f * spec) * bevel + 36.0f * neon_pool;
        b = (24.0f * cyl + 22.0f * spec) * bevel + 6.0f * neon_pool;
      } else if (is_flange) {
        // Slender dark-bronze base flange sitting cleanly on pure OLED black
        const float v_fade = 1.0f - 0.35f * static_cast<float>(dy_body - (body_h - base_h)) / std::max(1.0f, static_cast<float>(base_h));
        r = (36.0f * cyl + 24.0f * spec) * v_fade + 14.0f * neon_pool * v_fade;
        g = (28.0f * cyl + 18.0f * spec) * v_fade + 5.0f * neon_pool * v_fade;
        b = (18.0f * cyl + 12.0f * spec) * v_fade;
      } else {
        // Dark anodized gunmetal / phenolic bakelite socket body
        const float v_grad = 1.0f - 0.25f * static_cast<float>(dy_body - lip_h) / std::max(1.0f, static_cast<float>(body_h - lip_h));
        r = (26.0f * cyl + 22.0f * spec) * v_grad * groove_k + 26.0f * neon_pool * v_grad;
        g = (24.0f * cyl + 20.0f * spec) * v_grad * groove_k + 9.0f * neon_pool * v_grad;
        b = (23.0f * cyl + 19.0f * spec) * v_grad * groove_k + 2.0f * neon_pool * v_grad;
      }

      nixie_put_rgb_q88(it, fb, px, py,
                        static_cast<uint32_t>(std::clamp(r * cov, 0.0f, 255.0f) * 256.0f),
                        static_cast<uint32_t>(std::clamp(g * cov, 0.0f, 255.0f) * 256.0f),
                        static_cast<uint32_t>(std::clamp(b * cov, 0.0f, 255.0f) * 256.0f));
    }
  }
}

LATTER_NX_NOINLINE void render_nixie_tube(Rgb565Surface &it, uint16_t *fb,
                                          const NixieTubeRect &tr, NixieSizeCache &sc,
                                          int cur_d, float cur_w,
                                          int prev_d, float prev_w) noexcept {
  const float total_glow = std::clamp(cur_w + prev_w, 0.0f, 1.15f);
  const int tcx = tr.x0 + tr.w / 2;
  const int pin_cnt = tr.is_sec ? 7 : 9;

  // Ensure lazily baked SDFs for active, cross-fading, and stacked ghost cathodes
  const uint8_t *sdf_cur = (cur_w > 0.005f) ? ensure_digit_sdf(sc, cur_d) : nullptr;
  const uint8_t *sdf_prev = (prev_w > 0.005f && prev_d != cur_d) ? ensure_digit_sdf(sc, prev_d) : nullptr;
  int rear_ghost_d = -1, front_ghost_d = -1;
  pick_ghost_digits(cur_d, rear_ghost_d, front_ghost_d);
  const uint8_t *sdf_rear = (rear_ghost_d >= 0) ? ensure_digit_sdf(sc, rear_ghost_d) : nullptr;
  const uint8_t *sdf_front = (front_ghost_d >= 0) ? ensure_digit_sdf(sc, front_ghost_d) : nullptr;

  const bool oom_fallback = (cur_w > 0.005f && sdf_cur == nullptr);

  // Cathode SDF box anchor inside glass envelope
  const int box_x0 = tr.x0 + (tr.w - sc.box_w) / 2;
  const int box_y0 = tr.y0 + (tr.h * 52) / 100 - sc.box_h / 2;
  const int box_x1 = box_x0 + sc.box_w;
  const int box_y1 = box_y0 + sc.box_h;

  // Tube envelope silhouette geometry
  const float fcx = static_cast<float>(tr.x0) + 0.5f * static_cast<float>(tr.w);
  const float half_w = 0.5f * static_cast<float>(tr.w);
  const float r_top = std::min(half_w, static_cast<float>(tr.w) * 0.44f);
  const float r_bot = std::min(half_w * 0.45f, static_cast<float>(tr.w) * 0.14f);
  const float y_top_arc = static_cast<float>(tr.y0) + r_top;
  const float y_bot_arc = static_cast<float>(tr.y0 + tr.h) - r_bot;
  const float bleed_px = std::clamp(static_cast<float>(tr.w) * 0.048f, 3.0f, 6.0f);
  const int pad_x = static_cast<int>(std::ceil(bleed_px)) + 1;

  // Internal hardware vertical zones
  const int mica_y0 = tr.y0 + std::max(4, (tr.h * 10) / 100);
  const int mica_y1 = mica_y0 + std::max(2, tr.h / 48);
  const int ceramic_y0 = tr.y0 + (tr.h * 87) / 100;
  const int ceramic_y1 = tr.y0 + (tr.h * 93) / 100;
  const float pin_span = static_cast<float>(tr.w) * 0.72f;
  const float pin_step = (pin_cnt > 1) ? (pin_span / static_cast<float>(pin_cnt - 1)) : 1.0f;
  const float pin_x0 = fcx - 0.5f * pin_span;
  const float pin_r = std::max(0.75f, static_cast<float>(tr.w) * 0.012f);
  const float fcy_glow = static_cast<float>(tr.y0) + 0.52f * static_cast<float>(tr.h);
  const float inv_rx_cloud = 1.0f / std::max(6.0f, static_cast<float>(tr.w) * 0.42f);
  const float inv_ry_cloud = 1.0f / std::max(10.0f, static_cast<float>(tr.h) * 0.37f);

  // Hexagonal honeycomb mesh pitch (always >= 8 px full cell width, IPS-safe)
  const int hex_hx = std::clamp(tr.w / 18, 4, 8);
  const int hex_hy = std::max(3, (hex_hx * 7) / 8);

  // Ghost wire threshold in quantized SDF space (0..255)
  const uint8_t ghost_q_max = static_cast<uint8_t>(
      std::clamp((sc.wire_r * 1.15f / std::max(1.0f, sc.max_halo)) * 255.0f, 3.0f, 36.0f));

  const int y_lo = std::max(tr.y0 - 2, clip_y0());
  const int y_hi = std::min(tr.y0 + tr.h - 1, clip_y1());
  const int x_min = std::max(0, tr.x0 - pad_x);
  const int x_max = std::min(SCREEN_W - 1, tr.x0 + tr.w - 1 + pad_x);

  // Pass B: Single-pass row-major glass envelope, plasma, ghost stack, honeycomb mesh & reflections
  for (int py = y_lo; py <= y_hi; ++py) {
    const float fy = static_cast<float>(py) + 0.5f;

    // Analytic tube half-width at scanline py (smooth domed crown + slight bottom shoulder)
    float row_hw = half_w;
    bool in_dome = false;
    if (fy < y_top_arc) {
      in_dome = true;
      const float dy = y_top_arc - fy;
      if (dy >= r_top + bleed_px + 1.0f) continue;
      if (dy < r_top) {
        row_hw = (half_w - r_top) + std::sqrt(r_top * r_top - dy * dy);
      } else {
        row_hw = (half_w - r_top) - (dy - r_top);
      }
    } else if (fy > y_bot_arc) {
      const float dy = fy - y_bot_arc;
      if (dy < r_bot) {
        row_hw = (half_w - r_bot) + std::sqrt(r_bot * r_bot - dy * dy);
      } else {
        row_hw = std::max(0.0f, (half_w - r_bot) - (dy - r_bot));
      }
    }
    if (row_hw + bleed_px <= 0.0f) continue;

    const float inv_hw = 1.0f / std::max(1.0f, row_hw);
    const float dy_cloud = (fy - fcy_glow) * inv_ry_cloud;
    const float dy_cloud2 = dy_cloud * dy_cloud;
    const float v_norm = std::clamp(static_cast<float>(py - tr.y0) / std::max(1.0f, static_cast<float>(tr.h)), 0.0f, 1.0f);
    const bool in_mesh_y = (py > mica_y1 + 2 && py < ceramic_y0 - 2);
    const bool in_box_y = (py >= box_y0 && py < box_y1);
    const size_t box_row_off = in_box_y ? (static_cast<size_t>(py - box_y0) * static_cast<size_t>(sc.box_w)) : 0U;

    const int rx0 = std::max(x_min, static_cast<int>(std::floor(fcx - row_hw - bleed_px - 1.0f)));
    const int rx1 = std::min(x_max, static_cast<int>(std::ceil(fcx + row_hw + bleed_px + 1.0f)));

    for (int px = rx0; px <= rx1; ++px) {
      const float fx = static_cast<float>(px) + 0.5f;
      const float dx = fx - fcx;
      const float adx = std::fabs(dx);

      // Compute exact signed distance to tube silhouette (negative inside, positive outside)
      float dist_out = adx - row_hw;
      if (fy < static_cast<float>(tr.y0)) {
        const float dy_top = static_cast<float>(tr.y0) - fy;
        dist_out = std::max(dist_out, dy_top);
      }

      if (dist_out >= bleed_px) continue;

      // Exterior tight warm neon bleed just hugging the outer glass wall onto pure #000000
      if (dist_out > 0.5f) {
        const float bu = 1.0f - (dist_out - 0.5f) / std::max(1.0f, bleed_px - 0.5f);
        const float vert_e = std::exp(-dy_cloud2 * 1.15f);
        const float e = bu * bu * vert_e * total_glow * 0.24f;
        if (e <= 0.004f) continue;
        nixie_put_rgb_q88(it, fb, px, py,
                          static_cast<uint32_t>(std::min(255.0f, 196.0f * e) * 256.0f),
                          static_cast<uint32_t>(std::min(255.0f, 44.0f * e) * 256.0f),
                          static_cast<uint32_t>(std::min(255.0f, 4.0f * e) * 256.0f));
        continue;
      }

      const float cov = std::clamp(0.5f - dist_out, 0.0f, 1.0f);
      const float nx = std::clamp(dx * inv_hw, -1.0f, 1.0f);
      const float anx = std::fabs(nx);

      // 1. Dark smoky vacuum interior + smooth elliptical neon plasma chamber cloud
      const float dx_cloud = dx * inv_rx_cloud;
      const float r2_cloud = dx_cloud * dx_cloud + dy_cloud2;
      const float cloud = std::exp(-r2_cloud * 1.45f) * total_glow;
      float r = 10.0f + 56.0f * cloud;
      float g = 7.0f + 13.0f * cloud;
      float b = 6.0f + 2.0f * cloud;

      // 2. Internal hardware: top mica plate & nickel getter, side anode posts, bottom ceramic wafer
      if (py >= mica_y0 && py <= mica_y1 && anx < 0.84f) {
        // Horizontal top mica spacer plate catching warm glow from below
        const float plate_lit = (py == mica_y1) ? (1.0f + 1.4f * total_glow) : 0.78f;
        r = 24.0f * plate_lit + 32.0f * cloud;
        g = 20.0f * plate_lit + 10.0f * cloud;
        b = 18.0f * plate_lit;
      } else if (py < mica_y0 && anx < 0.80f) {
        // Subtle dark nickel-chrome getter flash lining upper dome
        const float dome_fade = 1.0f - static_cast<float>(py - tr.y0) / std::max(1.0f, static_cast<float>(mica_y0 - tr.y0));
        r += 14.0f * dome_fade + 18.0f * cloud * (1.0f - dome_fade);
        g += 12.0f * dome_fade + 6.0f * cloud * (1.0f - dome_fade);
        b += 11.0f * dome_fade;
      } else if (py >= ceramic_y0 && py <= ceramic_y1 && anx < 0.86f) {
        // Bottom ceramic insulator wafer illuminated warmly on its upper bevel
        const float cyl_w = std::sqrt(std::max(0.08f, 1.0f - nx * nx * 0.75f));
        const float top_catch = (py <= ceramic_y0 + 2) ? (1.0f + 1.25f * total_glow) : 0.72f;
        r = (26.0f * cyl_w + 54.0f * cloud) * top_catch;
        g = (20.0f * cyl_w + 18.0f * cloud) * top_catch;
        b = (16.0f * cyl_w + 3.0f * cloud) * top_catch;
      } else if (py > ceramic_y1 && anx < 0.82f) {
        // Internal copper pin leads aligned 1:1 with the socket throat pins right below
        if (fx >= pin_x0 - pin_r - 1.0f && fx <= pin_x0 + pin_span + pin_r + 1.0f) {
          const int pidx = std::clamp(static_cast<int>(std::lround((fx - pin_x0) / pin_step)), 0, pin_cnt - 1);
          const float pin_cx = pin_x0 + static_cast<float>(pidx) * pin_step;
          const float pcov = std::clamp(pin_r + 0.5f - std::fabs(fx - pin_cx), 0.0f, 1.0f);
          if (pcov > 0.0f) {
            const float shade = 0.65f + 0.35f * (1.0f - anx);
            const float pr = (128.0f + 74.0f * total_glow) * shade;
            const float pg = (78.0f + 32.0f * total_glow) * shade;
            const float pb = (40.0f + 8.0f * total_glow) * shade;
            r = r * (1.0f - pcov) + pr * pcov;
            g = g * (1.0f - pcov) + pg * pcov;
            b = b * (1.0f - pcov) + pb * pcov;
          }
        }
      }

      // Vertical left & right dark-steel anode support rods inside the glass walls
      if (in_mesh_y && anx > 0.77f && anx < 0.84f) {
        const bool inner_edge = (anx < 0.805f);
        const float rod_lit = inner_edge ? (0.85f + 1.3f * cloud) : 0.55f;
        r = 22.0f * rod_lit + (inner_edge ? 46.0f * cloud : 0.0f);
        g = 17.0f * rod_lit + (inner_edge ? 15.0f * cloud : 0.0f);
        b = 15.0f * rod_lit;
      }

      // 3. Back-to-front cathode stack inside cathode box
      float plasma_energy = cloud * 0.45f;
      if (in_box_y && px >= box_x0 && px < box_x1 && !oom_fallback) {
        const size_t idx = box_row_off + static_cast<size_t>(px - box_x0);

        // 3a. Rear unlit stacked ghost cathode (subtle tarnished copper catching bounced glow)
        if (sdf_rear != nullptr) {
          const uint8_t dq_r = sdf_rear[idx];
          if (dq_r <= ghost_q_max) {
            const float gcov = 1.0f - static_cast<float>(dq_r) / static_cast<float>(ghost_q_max + 1U);
            const float gr = 24.0f + 44.0f * cloud;
            const float gg = 13.0f + 16.0f * cloud;
            const float gb = 9.0f + 4.0f * cloud;
            r = r * (1.0f - 0.55f * gcov) + gr * (0.55f * gcov);
            g = g * (1.0f - 0.55f * gcov) + gg * (0.55f * gcov);
            b = b * (1.0f - 0.55f * gcov) + gb * (0.55f * gcov);
          }
        }

        // 3b. Active glowing wire cathode (+ cross-fading previous digit)
        float er = 0.0f, eg = 0.0f, eb = 0.0f;
        if (sdf_cur != nullptr && cur_w > 0.005f) {
          const uint8_t *lc = sc.glow_lut[sdf_cur[idx]];
          er += static_cast<float>(lc[0]) * cur_w;
          eg += static_cast<float>(lc[1]) * cur_w;
          eb += static_cast<float>(lc[2]) * cur_w;
        }
        if (sdf_prev != nullptr && prev_w > 0.005f) {
          const uint8_t *lp = sc.glow_lut[sdf_prev[idx]];
          er += static_cast<float>(lp[0]) * prev_w;
          eg += static_cast<float>(lp[1]) * prev_w;
          eb += static_cast<float>(lp[2]) * prev_w;
        }

        // Hue-preserving soft-knee compression when cross-fade wires overlap
        const float max_e = std::max(er, std::max(eg, eb));
        if (max_e > 255.0f) {
          const float k = 255.0f / max_e;
          const float lift = std::min(48.0f, (max_e - 255.0f) * 0.28f);
          er = er * k;
          eg = std::min(242.0f, eg * k + lift * 0.72f);
          eb = std::min(196.0f, eb * k + lift * 0.42f);
        }

        r += er;
        g += eg;
        b += eb;
        plasma_energy = std::max(plasma_energy, max_e * (1.0f / 255.0f));

        // 3c. Front unlit stacked ghost cathode (physical depth occlusion across plasma!)
        if (sdf_front != nullptr) {
          const uint8_t dq_f = sdf_front[idx];
          if (dq_f <= ghost_q_max) {
            const float fcov = 1.0f - static_cast<float>(dq_f) / static_cast<float>(ghost_q_max + 1U);
            const float occ = 1.0f - 0.28f * fcov;
            r = r * occ + 10.0f * fcov;
            g = g * occ + 5.0f * fcov;
            b = b * occ + 3.0f * fcov;
          }
        }
      }

      // 4. Foreground hexagonal honeycomb wire-mesh anode cage (in front of plasma!)
      if (in_mesh_y && anx < 0.85f) {
        if (is_hex_mesh_wire(px - tr.x0, py - mica_y1, hex_hx, hex_hy)) {
          // Attenuate glow behind wire by ~24% and catch warm orange metallic glint
          r = r * 0.76f + 15.0f + 28.0f * plasma_energy;
          g = g * 0.76f + 11.0f + 10.0f * plasma_energy;
          b = b * 0.76f + 9.0f + 2.0f * plasma_energy;
        }
      }

      // 5. Curved blown-glass cylindrical reflections & glass-wall Fresnel thickness
      // 5a. Outer glass wall Fresnel sheen + subtle dark inner glass-wall refraction band
      if (anx > 0.82f) {
        if (anx > 0.91f) {
          const float rim = std::clamp((anx - 0.91f) / 0.09f, 0.0f, 1.0f);
          const float rim_warm = 0.35f + 0.65f * cloud;
          r += (62.0f + 46.0f * rim_warm) * rim;
          g += (52.0f + 20.0f * rim_warm) * rim;
          b += (46.0f + 6.0f * rim_warm) * rim;
        } else {
          // Subtle glass wall thickness refraction dark line just inside outer rim
          const float band = 1.0f - std::fabs(anx - 0.865f) / 0.045f;
          const float dim = 1.0f - 0.24f * std::max(0.0f, band);
          r *= dim;
          g *= dim;
          b *= dim;
        }
      }

      // 5b. Primary soft elongated left studio reflection (curved along cylinder)
      const float v_refl = std::clamp(1.15f - v_norm * 0.82f, 0.22f, 1.0f);
      if (nx < -0.25f && nx > -0.84f) {
        const float wide_s = std::exp(-((nx + 0.58f) * (nx + 0.58f)) * 42.0f) * v_refl;
        const float sharp_s = std::exp(-((nx + 0.77f) * (nx + 0.77f)) * 220.0f) * v_refl;
        const float s_tot = 34.0f * wide_s + 54.0f * sharp_s;
        r += s_tot * 1.04f;
        g += s_tot * 0.94f;
        b += s_tot * 0.86f;
      }

      // 5c. Subtle curved right-side counter-reflection
      if (nx > 0.52f && nx < 0.88f) {
        const float r_spec = std::exp(-((nx - 0.74f) * (nx - 0.74f)) * 95.0f) * (0.45f + 0.35f * v_refl);
        r += 24.0f * r_spec;
        g += 20.0f * r_spec;
        b += 18.0f * r_spec;
      }

      // 5d. Upper dome crown glass shoulder specular arc
      if (in_dome) {
        const float dy_d = (y_top_arc - fy) / std::max(1.0f, r_top);
        const float dome_arc = std::exp(-((dy_d - 0.68f) * (dy_d - 0.68f)) * 28.0f) *
                               std::exp(-((nx + 0.28f) * (nx + 0.28f)) * 7.5f);
        r += 52.0f * dome_arc;
        g += 46.0f * dome_arc;
        b += 42.0f * dome_arc;
      }

      // Final single-map IPS calibration + 4x4 Bayer RGB565 dither
      const uint32_t r88 = static_cast<uint32_t>(std::clamp(r * cov, 0.0f, 255.0f) * 256.0f);
      const uint32_t g88 = static_cast<uint32_t>(std::clamp(g * cov, 0.0f, 255.0f) * 256.0f);
      const uint32_t b88 = static_cast<uint32_t>(std::clamp(b * cov, 0.0f, 255.0f) * 256.0f);
      nixie_put_rgb_q88(it, fb, px, py, r88, g88, b88);
    }
  }

  if (oom_fallback) {
    render_tube_oom_fallback(it, tr, cur_d, cur_w);
  }

  // Pass A (composited over crown): Seamless blown-glass exhaust pinch-off pip
  render_exhaust_pip(it, fb, tcx, tr.y0, tr.w, tr.pip_h, total_glow);

  // Pass C: Individual floating machined socket + copper cathode pin leads
  render_floating_socket(it, fb, tr.x0, tr.y0 + tr.h, tr.w, tr.sock_h, total_glow, pin_cnt);
}

// ------------------------------------------------------------------------------
// 7. Miniature Glass INS-1 / NE-2 Neon Colon Separator Capsule
// ------------------------------------------------------------------------------
LATTER_NX_NOINLINE void render_nixie_colon(Rgb565Surface &it, uint16_t *fb,
                                           const NixieColonRect &cr,
                                           float bulb_gain) noexcept {
  const int x0 = cr.cx - cr.w / 2;
  const float fcx = static_cast<float>(cr.cx) + 0.5f;
  const float half_w = 0.5f * static_cast<float>(cr.w);
  const float r_top = std::min(half_w, static_cast<float>(cr.w) * 0.46f);
  const float y_top_arc = static_cast<float>(cr.y0) + r_top;

  // Two glowing neon bead electrodes inside the slender glass capsule
  const float b1_y = static_cast<float>(cr.y0) + 0.34f * static_cast<float>(cr.h);
  const float b2_y = static_cast<float>(cr.y0) + 0.68f * static_cast<float>(cr.h);
  const float bead_r = std::max(2.2f, static_cast<float>(cr.w) * 0.21f);
  const float halo_r = std::max(6.0f, static_cast<float>(cr.w) * 0.62f);
  const float inv_halo2 = 1.0f / (halo_r * halo_r);

  const int y_lo = std::max(cr.y0, clip_y0());
  const int y_hi = std::min(cr.y0 + cr.h - 1, clip_y1());
  const int x_lo = std::max(0, x0 - 2);
  const int x_hi = std::min(SCREEN_W - 1, x0 + cr.w + 1);

  for (int py = y_lo; py <= y_hi; ++py) {
    const float fy = static_cast<float>(py) + 0.5f;
    float row_hw = half_w;
    if (fy < y_top_arc) {
      const float dy = y_top_arc - fy;
      if (dy >= r_top + 1.0f) continue;
      row_hw = (half_w - r_top) + std::sqrt(std::max(0.0f, r_top * r_top - dy * dy));
    }
    const float inv_hw = 1.0f / std::max(1.0f, row_hw);
    const float dy1 = fy - b1_y;
    const float dy2 = fy - b2_y;

    for (int px = x_lo; px <= x_hi; ++px) {
      const float fx = static_cast<float>(px) + 0.5f;
      const float dx = fx - fcx;
      const float cov = std::clamp(row_hw + 0.5f - std::fabs(dx), 0.0f, 1.0f);
      if (cov <= 0.001f) continue;

      const float nx = std::clamp(dx * inv_hw, -1.0f, 1.0f);
      const float anx = std::fabs(nx);

      // Dark miniature glass tube body
      float r = 10.0f, g = 8.0f, b = 7.0f;

      // Subtle internal vertical electrode lead wires down to miniature socket
      if (fy > b1_y && std::fabs(std::fabs(dx) - std::max(1.4f, half_w * 0.24f)) < 0.85f) {
        r += 16.0f;
        g += 12.0f;
        b += 10.0f;
      }

      // Radial discharge glow from upper & lower neon beads
      const float d1_2 = dx * dx + dy1 * dy1;
      const float d2_2 = dx * dx + dy2 * dy2;
      const float min_d = std::sqrt(std::min(d1_2, d2_2));
      const float halo = (std::exp(-d1_2 * inv_halo2 * 2.4f) + std::exp(-d2_2 * inv_halo2 * 2.4f)) * bulb_gain;
      r += 210.0f * halo;
      g += 62.0f * halo * halo;
      b += 8.0f * halo * halo;

      // Hot glowing bead core
      if (min_d < bead_r * 1.45f) {
        const float core = std::clamp(1.0f - min_d / (bead_r * 1.45f), 0.0f, 1.0f);
        const float c2 = core * core * bulb_gain;
        r += 240.0f * c2;
        g += 196.0f * c2;
        b += 128.0f * c2 * core;
      }

      // Slender glass Fresnel edge + left specular streak
      if (anx > 0.80f) {
        const float rim = (anx - 0.80f) / 0.20f;
        r += 54.0f * rim;
        g += 46.0f * rim;
        b += 42.0f * rim;
      }
      if (nx < -0.25f && nx > -0.78f) {
        const float sp = std::exp(-((nx + 0.52f) * (nx + 0.52f)) * 46.0f);
        r += 48.0f * sp;
        g += 42.0f * sp;
        b += 38.0f * sp;
      }

      nixie_put_rgb_q88(it, fb, px, py,
                        static_cast<uint32_t>(std::clamp(r * cov, 0.0f, 255.0f) * 256.0f),
                        static_cast<uint32_t>(std::clamp(g * cov, 0.0f, 255.0f) * 256.0f),
                        static_cast<uint32_t>(std::clamp(b * cov, 0.0f, 255.0f) * 256.0f));
    }
  }

  // Seamless mini exhaust pip on top of slender separator tube
  render_exhaust_pip(it, fb, cr.cx, cr.y0, cr.w, cr.pip_h, bulb_gain * 0.6f);

  // Matching miniature floating machined socket on the exact same baseline
  render_floating_socket(it, fb, x0, cr.y0 + cr.h, cr.w, cr.sock_h, bulb_gain * 0.72f, 3);
}

// ------------------------------------------------------------------------------
// 8. Transition Driver (Cross-Fade & Hourly Slot-Machine Roll)
// ------------------------------------------------------------------------------
inline void resolve_tube_digits_for_frame(const UiFrameContext &ctx,
                                          const uint8_t target_d[6],
                                          int tube_count, bool show_live_sec,
                                          int out_cur_d[6], float out_cur_w[6],
                                          int out_prev_d[6], float out_prev_w[6]) noexcept {
  auto &st = nixie_state();

  if (!st.initialized || st.tube_count != static_cast<uint8_t>(tube_count)) {
    st.initialized = true;
    st.tube_count = static_cast<uint8_t>(tube_count);
    st.anim_active = false;
    st.anim_kind = NixieAnimKind::None;
    st.anim_start_ms = 0U;
    st.anim_duration_ms = 0U;
    st.last_hour = ctx.now.hour;
    st.last_min = ctx.now.minute;
    st.last_sec = ctx.now.second;
    std::memcpy(st.cur_digits, target_d, 6U);
    std::memcpy(st.prev_digits, target_d, 6U);
  } else {
    bool any_changed = false;
    for (int i = 0; i < tube_count; ++i) {
      if (st.cur_digits[i] != target_d[i]) {
        any_changed = true;
        break;
      }
    }

    if (any_changed) {
      const bool genuine_hour_roll =
          (ctx.now.minute == 0) &&
          (st.last_hour >= 0) &&
          (((st.last_hour + 1) % 24) == ctx.now.hour) &&
          (!show_live_sec || ctx.now.second == 0);

      if (genuine_hour_roll) {
        std::memcpy(st.prev_digits, st.cur_digits, 6U);
        std::memcpy(st.cur_digits, target_d, 6U);
        st.anim_kind = NixieAnimKind::HourlyRoll;
        st.anim_start_ms = (ctx.now_ms == 0U) ? 1U : ctx.now_ms;
        st.anim_duration_ms = 10U * kNixieRollDigitMs +
                              static_cast<uint32_t>(tube_count - 1) * kNixieRollStaggerMs +
                              kNixieRollSettleMs;
        st.anim_active = true;
      } else if (st.anim_active && st.anim_kind == NixieAnimKind::HourlyRoll) {
        // Keep hourly roll uninterrupted if a second ticks during 6-tube roll; land on live digits
        std::memcpy(st.cur_digits, target_d, 6U);
      } else {
        std::memcpy(st.prev_digits, st.cur_digits, 6U);
        std::memcpy(st.cur_digits, target_d, 6U);
        st.anim_kind = NixieAnimKind::CrossFade;
        st.anim_start_ms = (ctx.now_ms == 0U) ? 1U : ctx.now_ms;
        st.anim_duration_ms = kNixieFadeMs;
        st.anim_active = true;
      }
    }

    st.last_hour = ctx.now.hour;
    st.last_min = ctx.now.minute;
    st.last_sec = ctx.now.second;
  }

  // Default settled state
  for (int i = 0; i < tube_count; ++i) {
    out_cur_d[i] = static_cast<int>(st.cur_digits[i]);
    out_cur_w[i] = 1.0f;
    out_prev_d[i] = out_cur_d[i];
    out_prev_w[i] = 0.0f;
  }

  if (!st.anim_active || st.anim_start_ms == 0U) return;

  const uint32_t el = static_cast<uint32_t>(ctx.now_ms - st.anim_start_ms);
  if (el >= st.anim_duration_ms) {
    st.anim_active = false;
    st.anim_kind = NixieAnimKind::None;
    st.anim_start_ms = 0U;
    std::memcpy(st.prev_digits, st.cur_digits, 6U);
    return;
  }

  if (st.anim_kind == NixieAnimKind::CrossFade) {
    const float raw_p = static_cast<float>(el) / static_cast<float>(std::max<uint32_t>(1U, st.anim_duration_ms));
    const float p = ease_out_cubic(std::clamp(raw_p, 0.0f, 1.0f));
    const float w_old = std::pow(1.0f - p, 1.55f);
    const float w_new = std::pow(p, 0.85f);
    for (int i = 0; i < tube_count; ++i) {
      if (st.prev_digits[i] != st.cur_digits[i]) {
        out_prev_d[i] = static_cast<int>(st.prev_digits[i]);
        out_prev_w[i] = w_old;
        out_cur_d[i] = static_cast<int>(st.cur_digits[i]);
        out_cur_w[i] = w_new;
      }
    }
    return;
  }

  // HourlyRoll: staggered left-to-right 0..9 cathode anti-poisoning sweep + final incandescent settle
  const uint32_t roll_span = 10U * kNixieRollDigitMs;
  for (int i = 0; i < tube_count; ++i) {
    const uint32_t delay = static_cast<uint32_t>(i) * kNixieRollStaggerMs;
    if (el < delay) {
      out_cur_d[i] = static_cast<int>(st.prev_digits[i]);
      out_cur_w[i] = 1.0f;
      out_prev_d[i] = out_cur_d[i];
      out_prev_w[i] = 0.0f;
      continue;
    }
    const uint32_t lt = el - delay;
    if (lt < roll_span) {
      const uint32_t step = lt / kNixieRollDigitMs;
      const float frac = static_cast<float>(lt % kNixieRollDigitMs) / static_cast<float>(kNixieRollDigitMs);
      const int d_a = static_cast<int>((static_cast<uint32_t>(st.prev_digits[i]) + step) % 10U);
      const int d_b = (d_a + 1) % 10;
      out_prev_d[i] = d_a;
      out_prev_w[i] = (1.0f - frac) * 0.92f;
      out_cur_d[i] = d_b;
      out_cur_w[i] = 0.35f + 0.65f * frac;
    } else if (lt < roll_span + kNixieRollSettleMs) {
      const float p = ease_out_cubic(static_cast<float>(lt - roll_span) / static_cast<float>(kNixieRollSettleMs));
      const int d_last = static_cast<int>((static_cast<uint32_t>(st.prev_digits[i]) + 9U) % 10U);
      out_prev_d[i] = d_last;
      out_prev_w[i] = (d_last != static_cast<int>(st.cur_digits[i])) ? std::pow(1.0f - p, 1.5f) : 0.0f;
      out_cur_d[i] = static_cast<int>(st.cur_digits[i]);
      out_cur_w[i] = (d_last != static_cast<int>(st.cur_digits[i])) ? std::pow(p, 0.85f) : 1.0f;
    }
  }
}

#undef LATTER_NX_NOINLINE

}  // namespace

// ------------------------------------------------------------------------------
// Public & Internal API
// ------------------------------------------------------------------------------
void nixie_cache_drop() noexcept {
  auto &pool = nixie_cache_pool();
  release_size_cache(pool.slots[0]);
  release_size_cache(pool.slots[1]);
}

bool is_nixie_animating(uint32_t now_ms) noexcept {
  const auto &st = nixie_state();
  if (!st.anim_active || st.anim_start_ms == 0U) return false;
  const uint32_t el = static_cast<uint32_t>(now_ms - st.anim_start_ms);
  return el < (st.anim_duration_ms + kNixieAnimSafetyMarginMs);
}

void reset_nixie_anim_state() noexcept {
  nixie_state() = NixieClockState{};
}

NixieClockLayout compute_nixie_clock_layout(int cx, int cy, bool show_live_sec) noexcept {
  NixieClockLayout ly{};
  const bool six_tube = show_live_sec && !LATTER_ROUND_DISPLAY && (SCREEN_W >= 600);
  ly.six_tube = six_tube;
  ly.tube_count = six_tube ? 6 : 4;
  ly.colon_count = six_tube ? 2 : 1;

  // Vertical budget leaves generous breathing room for Date above & Complications below
  const int max_stack_h = std::min((SCREEN_H * 56) / 100, SCREEN_H - dp_px(130));
  const int est_half_h = std::max(56, max_stack_h / 2);
  const int margin_x = LATTER_ROUND_DISPLAY ? std::max(10, dp_px(12)) : std::max(12, dp_px(18));

  // Bezel-safe horizontal span evaluated at BOTH upper dome & lower socket chords
  const int y_probe_top = std::max(0, cy - est_half_h + dp_px(6));
  const int y_probe_bot = std::min(SCREEN_H - 1, cy + est_half_h - dp_px(4));
  const int inset_top = bezel_x_inset_for(y_probe_top, SCREEN_W, SCREEN_H,
                                          LATTER_CORNER_R, LATTER_ROUND_DISPLAY, margin_x);
  const int inset_bot = bezel_x_inset_for(y_probe_bot, SCREEN_W, SCREEN_H,
                                          LATTER_CORNER_R, LATTER_ROUND_DISPLAY, margin_x);
  const int safe_w = std::max(160, SCREEN_W - 2 * std::max(inset_top, inset_bot));

  // Aspect ratio: tall slender IN-18 glass tubes (h/w ~ 1.88, total stack = h + pip + sock ~ 2.22 * w)
  const int max_w_from_h = std::max(40, (max_stack_h * 100) / 224);

  if (!six_tube) {
    // 4-Tube Layout: [T0] gap [T1] colon [T2] gap [T3]
    // total_w = 4*w + 2*(0.10*w) + 0.34*w = 4.54 * w
    int tw = std::min((safe_w * 100) / 454, max_w_from_h);
    tw = std::clamp(tw, 46, 152);
    int th = std::clamp((tw * 188) / 100, 86, std::max(86, (max_stack_h * 84) / 100));
    int pip_h = std::clamp((tw * 13) / 100, 7, 20);
    int sock_h = std::clamp((tw * 21) / 100, 14, 32);

    // Refine once for round panels against the actual solved tube/socket vertical span
    if (LATTER_ROUND_DISPLAY) {
      const int actual_half = (pip_h + th + sock_h) / 2;
      const int rt = bezel_x_inset_for(std::max(0, cy - actual_half + pip_h / 2),
                                       SCREEN_W, SCREEN_H, LATTER_CORNER_R, true, margin_x);
      const int rb = bezel_x_inset_for(std::min(SCREEN_H - 1, cy + actual_half),
                                       SCREEN_W, SCREEN_H, LATTER_CORNER_R, true, margin_x);
      const int refined_safe_w = std::max(160, SCREEN_W - 2 * std::max(rt, rb));
      const int refined_tw = std::clamp(std::min((refined_safe_w * 100) / 454, max_w_from_h), 46, 152);
      if (refined_tw < tw) {
        tw = refined_tw;
        th = std::clamp((tw * 188) / 100, 86, std::max(86, (max_stack_h * 84) / 100));
        pip_h = std::clamp((tw * 13) / 100, 7, 20);
        sock_h = std::clamp((tw * 21) / 100, 14, 32);
      }
    }

    const int tube_gap = std::clamp((tw * 10) / 100, 5, 16);
    const int colon_gap = std::clamp((tw * 34) / 100, 18, 52);
    const int total_w = tw * 4 + tube_gap * 2 + colon_gap;
    const int start_x = cx - total_w / 2;
    const int total_h = pip_h + th + sock_h;
    const int ty0 = cy - total_h / 2 + pip_h - dp_px(2);
    const int baseline_y = ty0 + th + sock_h;

    const int xs[4] = {
        start_x,
        start_x + tw + tube_gap,
        start_x + tw * 2 + tube_gap + colon_gap,
        start_x + tw * 3 + tube_gap * 2 + colon_gap,
    };
    for (int i = 0; i < 4; ++i) {
      ly.tubes[i] = NixieTubeRect{xs[i], ty0, tw, th, pip_h, sock_h, false};
    }

    const int col_w = std::clamp((tw * 24) / 100, 11, 32);
    const int col_h = std::max(44, (th * 70) / 100);
    const int col_pip = std::clamp((col_w * 28) / 100, 4, 10);
    const int col_sock = std::clamp((sock_h * 80) / 100, 12, 26);
    const int col_y0 = baseline_y - col_sock - col_h;
    ly.colons[0] = NixieColonRect{xs[1] + tw + colon_gap / 2, col_y0, col_w, col_h, col_pip, col_sock};

    ly.top_y0 = ty0 - pip_h;
    ly.bot_y1 = baseline_y;
    return ly;
  }

  // 6-Tube Layout (Desk & Wide Panels): [H0][H1] : [M0][M1] : [s0][s1]
  // 4 large main tubes (w) + 2 smaller seconds tubes (0.74*w), shared socket baseline
  // total_w = 4*w + 2*(0.74*w) + 3*(0.10*w) + 0.32*w + 0.26*w = 6.36 * w
  int tw = std::min((safe_w * 100) / 636, max_w_from_h);
  tw = std::clamp(tw, 64, 190);
  const int th = std::clamp((tw * 192) / 100, 120, std::max(120, (max_stack_h * 84) / 100));
  const int pip_h = std::clamp((tw * 13) / 100, 8, 22);
  const int sock_h = std::clamp((tw * 21) / 100, 16, 34);

  const int sw = std::max(46, (tw * 74) / 100);
  const int sh = std::max(86, (th * 74) / 100);
  const int spip_h = std::clamp((sw * 13) / 100, 6, 16);
  const int ssock_h = std::clamp((sock_h * 84) / 100, 14, 28);

  const int tube_gap = std::clamp((tw * 10) / 100, 7, 16);
  const int sec_gap = std::max(5, (tube_gap * 82) / 100);
  const int col1_gap = std::clamp((tw * 32) / 100, 22, 54);
  const int col2_gap = std::clamp((tw * 26) / 100, 18, 44);
  const int total_w = tw * 4 + sw * 2 + tube_gap * 2 + sec_gap + col1_gap + col2_gap;
  const int start_x = cx - total_w / 2;

  const int total_h = pip_h + th + sock_h;
  const int ty0 = cy - total_h / 2 + pip_h - dp_px(2);
  const int baseline_y = ty0 + th + sock_h;
  const int sy0 = baseline_y - ssock_h - sh;

  int x = start_x;
  ly.tubes[0] = NixieTubeRect{x, ty0, tw, th, pip_h, sock_h, false};
  x += tw + tube_gap;
  ly.tubes[1] = NixieTubeRect{x, ty0, tw, th, pip_h, sock_h, false};
  x += tw;
  const int col1_cx = x + col1_gap / 2;
  x += col1_gap;
  ly.tubes[2] = NixieTubeRect{x, ty0, tw, th, pip_h, sock_h, false};
  x += tw + tube_gap;
  ly.tubes[3] = NixieTubeRect{x, ty0, tw, th, pip_h, sock_h, false};
  x += tw;
  const int col2_cx = x + col2_gap / 2;
  x += col2_gap;
  ly.tubes[4] = NixieTubeRect{x, sy0, sw, sh, spip_h, ssock_h, true};
  x += sw + sec_gap;
  ly.tubes[5] = NixieTubeRect{x, sy0, sw, sh, spip_h, ssock_h, true};

  const int c1_w = std::clamp((tw * 23) / 100, 14, 34);
  const int c1_h = std::max(56, (th * 70) / 100);
  const int c1_pip = std::clamp((c1_w * 28) / 100, 4, 10);
  const int c1_sock = std::clamp((sock_h * 82) / 100, 14, 28);
  ly.colons[0] = NixieColonRect{col1_cx, baseline_y - c1_sock - c1_h, c1_w, c1_h, c1_pip, c1_sock};

  const int c2_w = std::clamp((sw * 24) / 100, 12, 26);
  const int c2_h = std::max(44, (sh * 70) / 100);
  const int c2_pip = std::clamp((c2_w * 28) / 100, 4, 9);
  const int c2_sock = std::clamp((ssock_h * 82) / 100, 12, 24);
  ly.colons[1] = NixieColonRect{col2_cx, baseline_y - c2_sock - c2_h, c2_w, c2_h, c2_pip, c2_sock};

  ly.top_y0 = ty0 - pip_h;
  ly.bot_y1 = baseline_y;
  return ly;
}

void render_nixie_clock_bank(Rgb565Surface &it, const UiFrameContext &ctx,
                             ClockRenderMode mode, int ox, int oy,
                             int &out_top_y0, int &out_bot_y1, bool &out_six_tube) {
  const auto &prefs = ctx.prefs();
  const bool show_live_sec = prefs.show_clock_seconds && (mode == ClockRenderMode::ActiveApp);
  const NixieClockLayout ly = compute_nixie_clock_layout(ctx.cx + ox, ctx.cy + oy, show_live_sec);
  out_top_y0 = ly.top_y0;
  out_bot_y1 = ly.bot_y1;
  out_six_tube = ly.six_tube;

  const int disp_h = prefs.is_24h_format ? ctx.now.hour
                                         : ((ctx.now.hour % 12 == 0) ? 12 : (ctx.now.hour % 12));
  const uint8_t target_d[6] = {
      static_cast<uint8_t>((disp_h / 10) % 10),
      static_cast<uint8_t>(disp_h % 10),
      static_cast<uint8_t>((ctx.now.minute / 10) % 10),
      static_cast<uint8_t>(ctx.now.minute % 10),
      static_cast<uint8_t>((ctx.now.second / 10) % 10),
      static_cast<uint8_t>(ctx.now.second % 10),
  };

  int cur_d[6]{};
  float cur_w[6]{};
  int prev_d[6]{};
  float prev_w[6]{};
  resolve_tube_digits_for_frame(ctx, target_d, ly.tube_count, show_live_sec,
                                cur_d, cur_w, prev_d, prev_w);

  auto &pool = nixie_cache_pool();
  configure_size_cache(pool.slots[0], ly.tubes[0].w, ly.tubes[0].h);
  if (ly.six_tube) {
    configure_size_cache(pool.slots[1], ly.tubes[4].w, ly.tubes[4].h);
  } else if (pool.slots[1].tube_w != 0) {
    release_size_cache(pool.slots[1]);
  }

  uint16_t *fb = active_frame_buf16();
  for (int i = 0; i < ly.tube_count; ++i) {
    NixieSizeCache &sc = ly.tubes[i].is_sec ? pool.slots[1] : pool.slots[0];
    render_nixie_tube(it, fb, ly.tubes[i], sc, cur_d[i], cur_w[i], prev_d[i], prev_w[i]);
  }

  // INS-1 neon separator bulb gain: gentle ember pulse in 4-tube ActiveApp, steady warm in 6-tube/Screensaver
  const float colon_gain = (!ly.six_tube && show_live_sec)
                               ? (((ctx.now.second & 1) == 0) ? 1.0f : 0.44f)
                               : (show_live_sec ? (((ctx.now.second & 1) == 0) ? 1.0f : 0.84f) : 0.96f);
  for (int c = 0; c < ly.colon_count; ++c) {
    render_nixie_colon(it, fb, ly.colons[c], colon_gain);
  }
}

}  // namespace latter_ui
