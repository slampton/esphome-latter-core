#pragma once

// ==============================================================================
// Latter UI Core Subpage Constants, Fast Trig, 3D Projection & Cadence Math
// (include/ui_types.h)
// Pure C++20 UI leaf — zero ESPHome, HAL, or runtime-state includes.
// ==============================================================================

#include "ui_color.h"
#include "ui_hit_table.h"
#include "ui_page_geoms.h"
#include "ui_panel_metrics.h"
#include "ui_panel_traits.h"
#include "ui_surface.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <string_view>
#include <type_traits>

namespace latter_ui {

inline constexpr int mm_to_px(float mm) { return mm_to_px_for(mm, LATTER_PANEL_PPI); }
inline constexpr int kRadiusCardPx() { return radius_card_for(); }
inline constexpr int kRadiusKeyPx() { return radius_key_for(); }

static constexpr int STD_ART_SIZE = (SCREEN_MIN_DIM * 566) / 1000;
static constexpr int kBackLabelY = compute_dock_metrics(current_display_spec()).back_y;
static constexpr int kHomeBarY = compute_dock_metrics(current_display_spec()).home_bar_y;

namespace HomeSubpage {
  static constexpr int MAIN             = 0;
  static constexpr int ACTIVITY_OVERLAY = 2;
}  // namespace HomeSubpage

namespace SystemMenuMode {
  static constexpr int DASHBOARD       = 0;
  static constexpr int DISPLAY         = 1;
  static constexpr int INTERFACE       = 2;
  static constexpr int AUDIO           = 3;
  static constexpr int POWER           = 4;
  static constexpr int PRESENCE        = 5;
  static constexpr int SYSTEM          = 6;
  static constexpr int SYSTEM_INFO     = 7;
  static constexpr int UPDATE          = 8;
  static constexpr int CONFIRM_RESTART = 9;
  static constexpr int CONFIRM_UPDATE  = 10;
  static constexpr int COLOR_WHEEL     = 11;
}  // namespace SystemMenuMode

namespace TimeSubpage {
  static constexpr int CLOCK     = 0;
  static constexpr int TIMERS    = 1;
  static constexpr int ALARMS    = 2;
  static constexpr int STOPWATCH = 3;
}  // namespace TimeSubpage

namespace AreaSubpage {
  static constexpr int OVERVIEW        = 0;
  static constexpr int PICKER          = 1;
  static constexpr int LIGHT_DETAIL    = 2;
  static constexpr int MORE_CATEGORIES = 3;
}  // namespace AreaSubpage

// Trigonometric & Circular Clipping Lookup Tables (.rodata Flash — single COMDAT instance)
inline constexpr float PI_F = 3.14159265358979323846f;
inline constexpr float HALF_PI_F = 1.57079632679489661923f;

inline constexpr float DIAL_SIN[60] = {
  0.000000f, 0.104528f, 0.207912f, 0.309017f, 0.406737f, 0.500000f,
  0.587785f, 0.669131f, 0.743145f, 0.809017f, 0.866025f, 0.913545f,
  0.951057f, 0.978148f, 0.994522f, 1.000000f, 0.994522f, 0.978148f,
  0.951057f, 0.913545f, 0.866025f, 0.809017f, 0.743145f, 0.669131f,
  0.587785f, 0.500000f, 0.406737f, 0.309017f, 0.207912f, 0.104528f,
  0.000000f, -0.104528f, -0.207912f, -0.309017f, -0.406737f, -0.500000f,
  -0.587785f, -0.669131f, -0.743145f, -0.809017f, -0.866025f, -0.913545f,
  -0.951057f, -0.978148f, -0.994522f, -1.000000f, -0.994522f, -0.978148f,
  -0.951057f, -0.913545f, -0.866025f, -0.809017f, -0.743145f, -0.669131f,
  -0.587785f, -0.500000f, -0.406737f, -0.309017f, -0.207912f, -0.104528f
};

inline constexpr float DIAL_COS[60] = {
  1.000000f, 0.994522f, 0.978148f, 0.951057f, 0.913545f, 0.866025f,
  0.809017f, 0.743145f, 0.669131f, 0.587785f, 0.500000f, 0.406737f,
  0.309017f, 0.207912f, 0.104528f, 0.000000f, -0.104528f, -0.207912f,
  -0.309017f, -0.406737f, -0.500000f, -0.587785f, -0.669131f, -0.743145f,
  -0.809017f, -0.866025f, -0.913545f, -0.951057f, -0.978148f, -0.994522f,
  -1.000000f, -0.994522f, -0.978148f, -0.951057f, -0.913545f, -0.866025f,
  -0.809017f, -0.743145f, -0.669131f, -0.587785f, -0.500000f, -0.406737f,
  -0.309017f, -0.207912f, -0.104528f, 0.000000f, 0.104528f, 0.207912f,
  0.309017f, 0.406737f, 0.500000f, 0.587785f, 0.669131f, 0.743145f,
  0.809017f, 0.866025f, 0.913545f, 0.951057f, 0.978148f, 0.994522f
};

inline int chord_half_span_int(int r, int dy, bool round_nearest = false) {
  return scale_chord_half_span(r, dy, round_nearest);
}

inline int circle_half_span(int c, int inset = 5) {
  if (c < 0 || c >= SCREEN_H) return 0;
  const int x_in = bezel_x_inset_for(c, SCREEN_W, SCREEN_H, LATTER_CORNER_R,
                                     LATTER_ROUND_DISPLAY != 0, inset);
  const int hw = (SCREEN_W / 2) - x_in;
  return (hw > 0) ? hw : 0;
}

inline int safe_span(int y, int inset = 12) {
  return safe_span_for(y, SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                       LATTER_IS_WEARABLE != 0, inset, LATTER_CORNER_R);
}

inline bool is_inside_bezel(int x, int y, int inset = 5) {
  return is_inside_bezel_for(
      x, y, SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, inset, LATTER_CORNER_R);
}

// 256-step power-of-2 sine table (+wrap sentinel at [256]) for division-free fast_sin/fast_cos/fast_sincos.
inline constexpr float kFastSin256[257] = {
   0.0000000f,  0.0245412f,  0.0490677f,  0.0735646f,  0.0980171f,  0.1224107f,  0.1467305f,  0.1709619f,
   0.1950903f,  0.2191012f,  0.2429802f,  0.2667128f,  0.2902847f,  0.3136817f,  0.3368899f,  0.3598950f,
   0.3826834f,  0.4052413f,  0.4275551f,  0.4496113f,  0.4713967f,  0.4928982f,  0.5141027f,  0.5349976f,
   0.5555702f,  0.5758082f,  0.5956993f,  0.6152316f,  0.6343933f,  0.6531728f,  0.6715590f,  0.6895405f,
   0.7071068f,  0.7242471f,  0.7409511f,  0.7572088f,  0.7730105f,  0.7883464f,  0.8032075f,  0.8175848f,
   0.8314696f,  0.8448536f,  0.8577286f,  0.8700870f,  0.8819213f,  0.8932243f,  0.9039893f,  0.9142098f,
   0.9238795f,  0.9329928f,  0.9415441f,  0.9495282f,  0.9569403f,  0.9637761f,  0.9700313f,  0.9757021f,
   0.9807853f,  0.9852776f,  0.9891765f,  0.9924795f,  0.9951847f,  0.9972905f,  0.9987955f,  0.9996988f,
   1.0000000f,  0.9996988f,  0.9987955f,  0.9972905f,  0.9951847f,  0.9924795f,  0.9891765f,  0.9852776f,
   0.9807853f,  0.9757021f,  0.9700313f,  0.9637761f,  0.9569403f,  0.9495282f,  0.9415441f,  0.9329928f,
   0.9238795f,  0.9142098f,  0.9039893f,  0.8932243f,  0.8819213f,  0.8700870f,  0.8577286f,  0.8448536f,
   0.8314696f,  0.8175848f,  0.8032075f,  0.7883464f,  0.7730105f,  0.7572088f,  0.7409511f,  0.7242471f,
   0.7071068f,  0.6895405f,  0.6715590f,  0.6531728f,  0.6343933f,  0.6152316f,  0.5956993f,  0.5758082f,
   0.5555702f,  0.5349976f,  0.5141027f,  0.4928982f,  0.4713967f,  0.4496113f,  0.4275551f,  0.4052413f,
   0.3826834f,  0.3598950f,  0.3368899f,  0.3136817f,  0.2902847f,  0.2667128f,  0.2429802f,  0.2191012f,
   0.1950903f,  0.1709619f,  0.1467305f,  0.1224107f,  0.0980171f,  0.0735646f,  0.0490677f,  0.0245412f,
   0.0000000f, -0.0245412f, -0.0490677f, -0.0735646f, -0.0980171f, -0.1224107f, -0.1467305f, -0.1709619f,
  -0.1950903f, -0.2191012f, -0.2429802f, -0.2667128f, -0.2902847f, -0.3136817f, -0.3368899f, -0.3598950f,
  -0.3826834f, -0.4052413f, -0.4275551f, -0.4496113f, -0.4713967f, -0.4928982f, -0.5141027f, -0.5349976f,
  -0.5555702f, -0.5758082f, -0.5956993f, -0.6152316f, -0.6343933f, -0.6531728f, -0.6715590f, -0.6895405f,
  -0.7071068f, -0.7242471f, -0.7409511f, -0.7572088f, -0.7730105f, -0.7883464f, -0.8032075f, -0.8175848f,
  -0.8314696f, -0.8448536f, -0.8577286f, -0.8700870f, -0.8819213f, -0.8932243f, -0.9039893f, -0.9142098f,
  -0.9238795f, -0.9329928f, -0.9415441f, -0.9495282f, -0.9569403f, -0.9637761f, -0.9700313f, -0.9757021f,
  -0.9807853f, -0.9852776f, -0.9891765f, -0.9924795f, -0.9951847f, -0.9972905f, -0.9987955f, -0.9996988f,
  -1.0000000f, -0.9996988f, -0.9987955f, -0.9972905f, -0.9951847f, -0.9924795f, -0.9891765f, -0.9852776f,
  -0.9807853f, -0.9757021f, -0.9700313f, -0.9637761f, -0.9569403f, -0.9495282f, -0.9415441f, -0.9329928f,
  -0.9238795f, -0.9142098f, -0.9039893f, -0.8932243f, -0.8819213f, -0.8700870f, -0.8577286f, -0.8448536f,
  -0.8314696f, -0.8175848f, -0.8032075f, -0.7883464f, -0.7730105f, -0.7572088f, -0.7409511f, -0.7242471f,
  -0.7071068f, -0.6895405f, -0.6715590f, -0.6531728f, -0.6343933f, -0.6152316f, -0.5956993f, -0.5758082f,
  -0.5555702f, -0.5349976f, -0.5141027f, -0.4928982f, -0.4713967f, -0.4496113f, -0.4275551f, -0.4052413f,
  -0.3826834f, -0.3598950f, -0.3368899f, -0.3136817f, -0.2902847f, -0.2667128f, -0.2429802f, -0.2191012f,
  -0.1950903f, -0.1709619f, -0.1467305f, -0.1224107f, -0.0980171f, -0.0735646f, -0.0490677f, -0.0245412f,
   0.0000000f
};

inline float fast_sin(float rad) noexcept {
  constexpr float kScale = 256.0f / (2.0f * PI_F);
  float idx_f = rad * kScale;
  if (idx_f < -1048576.0f || idx_f > 1048576.0f) {
    idx_f = static_cast<float>(std::fmod(static_cast<double>(rad), 6.2831853071795864769)) * kScale;
  }
  int32_t idx_i = static_cast<int32_t>(idx_f);
  if (idx_f < static_cast<float>(idx_i)) --idx_i;
  const float frac = idx_f - static_cast<float>(idx_i);
  const uint32_t i0 = static_cast<uint32_t>(idx_i) & 255U;
  return kFastSin256[i0] + (kFastSin256[i0 + 1U] - kFastSin256[i0]) * frac;
}

inline float fast_cos(float rad) noexcept {
  constexpr float kScale = 256.0f / (2.0f * PI_F);
  float idx_f = rad * kScale;
  if (idx_f < -1048576.0f || idx_f > 1048576.0f) {
    idx_f = static_cast<float>(std::fmod(static_cast<double>(rad), 6.2831853071795864769)) * kScale;
  }
  int32_t idx_i = static_cast<int32_t>(idx_f);
  if (idx_f < static_cast<float>(idx_i)) --idx_i;
  const float frac = idx_f - static_cast<float>(idx_i);
  const uint32_t i0 = (static_cast<uint32_t>(idx_i) + 64U) & 255U;
  return kFastSin256[i0] + (kFastSin256[i0 + 1U] - kFastSin256[i0]) * frac;
}

inline void fast_sincos(float rad, float &out_s, float &out_c) noexcept {
  constexpr float kScale = 256.0f / (2.0f * PI_F);
  float idx_f = rad * kScale;
  if (idx_f < -1048576.0f || idx_f > 1048576.0f) {
    idx_f = static_cast<float>(std::fmod(static_cast<double>(rad), 6.2831853071795864769)) * kScale;
  }
  int32_t idx_i = static_cast<int32_t>(idx_f);
  if (idx_f < static_cast<float>(idx_i)) --idx_i;
  const float frac = idx_f - static_cast<float>(idx_i);
  const uint32_t is = static_cast<uint32_t>(idx_i) & 255U;
  const uint32_t ic = (is + 64U) & 255U;
  out_s = kFastSin256[is] + (kFastSin256[is + 1U] - kFastSin256[is]) * frac;
  out_c = kFastSin256[ic] + (kFastSin256[ic + 1U] - kFastSin256[ic]) * frac;
}

struct Vec3 {
  float x, y, z;
};

struct ProjectedPoint {
  int x, y;
  float scale;
  bool visible;
};

struct Mat3 {
  float m[3][3];

  static inline Mat3 from_euler(float rx, float ry, float rz) {
    float sx, cx_r, sy, cy_r, sz, cz_r;
    fast_sincos(rx, sx, cx_r);
    fast_sincos(ry, sy, cy_r);
    fast_sincos(rz, sz, cz_r);
    Mat3 out;
    out.m[0][0] = cy_r * cz_r;
    out.m[0][1] = sx * sy * cz_r - cx_r * sz;
    out.m[0][2] = cx_r * sy * cz_r + sx * sz;
    out.m[1][0] = cy_r * sz;
    out.m[1][1] = sx * sy * sz + cx_r * cz_r;
    out.m[1][2] = cx_r * sy * sz - sx * cz_r;
    out.m[2][0] = -sy;
    out.m[2][1] = sx * cy_r;
    out.m[2][2] = cx_r * cy_r;
    return out;
  }

  inline Vec3 transform(Vec3 v) const {
    return {
        m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
        m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
        m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z,
    };
  }

  inline Vec3 normal_z() const { return {m[0][2], m[1][2], m[2][2]}; }
};

inline Vec3 rotate_3d_xyz(Vec3 v, float rx, float ry, float rz) {
  return Mat3::from_euler(rx, ry, rz).transform(v);
}

inline ProjectedPoint project_3d(Vec3 v, int cx, int cy, float fov = 240.0f, float viewer_dist = 320.0f) {
  const float depth = v.z + viewer_dist;
  if (depth <= 15.0f) return {cx, cy, 0.0f, false};
  const float k = dp_f(fov) / depth;
  const int sx = cx + static_cast<int>(v.x * k);
  const int sy = cy + static_cast<int>(v.y * k);
  return {sx, sy, k, is_inside_bezel(sx, sy, 4)};
}

inline float hash2d_01(int x, int y) {
  uint32_t n = static_cast<uint32_t>(x) * 374761393U + static_cast<uint32_t>(y) * 668265263U;
  n = (n ^ (n >> 13)) * 1274126177U;
  return static_cast<float>((n ^ (n >> 16)) & 0xFFFFU) * (1.0f / 65535.0f);
}

// Canonical zero-heap 32-bit FNV-1a streaming hasher for IApp::state_rev() & compositor signatures.
struct Fnv1a32 {
  uint32_t h{2166136261U};

  constexpr void add_u8(uint8_t v) noexcept {
    h = (h ^ static_cast<uint32_t>(v)) * 16777619U;
  }
  constexpr void add_u32(uint32_t v) noexcept {
    h = (h ^ v) * 16777619U;
  }
  constexpr void add_i32(int32_t v) noexcept {
    add_u32(static_cast<uint32_t>(v));
  }
  constexpr void add_bool(bool v) noexcept {
    add_u32(v ? 1U : 0U);
  }
  constexpr void add_str(std::string_view sv) noexcept {
    for (char ch : sv) {
      add_u8(static_cast<uint8_t>(ch));
    }
    add_u8(0xFFU);
  }
  constexpr void add_bytes(const void *data, size_t len) noexcept {
    const auto *p = static_cast<const uint8_t *>(data);
    for (size_t i = 0; i < len; ++i) {
      add_u8(p[i]);
    }
  }
  constexpr void add_bytes(std::string_view sv) noexcept {
    add_bytes(sv.data(), sv.size());
  }
  constexpr uint32_t finish_non_zero() const noexcept {
    return (h == 0U) ? 1U : h;
  }
};

// One motion system (docs/device-ui-design.md): kMotionMs = 210 ms, ease-out cubic.
static constexpr uint32_t kMotionMs = 210U;

inline float ease_out_cubic(float t) {
  if (t <= 0.0f) return 0.0f;
  if (t >= 1.0f) return 1.0f;
  const float inv = 1.0f - t;
  return 1.0f - (inv * inv * inv);
}

inline uint32_t &last_ambient_anim_ms() {
  static uint32_t ts = 0;
  return ts;
}

inline void record_ambient_frame_ms(uint32_t now_ms) { last_ambient_anim_ms() = now_ms; }

inline uint32_t &last_disp_update_ms() {
  static uint32_t ts = 0;
  return ts;
}

inline uint32_t &last_disp_update_end_ms() {
  static uint32_t ts = 0;
  return ts;
}

inline bool disp_render_in_flight(uint32_t now_ms) {
  const uint32_t start_ms = last_disp_update_ms();
  const uint32_t end_ms = last_disp_update_end_ms();
  return (start_ms != end_ms) &&
         (static_cast<int32_t>(start_ms - end_ms) > 0) &&
         ((now_ms - start_ms) < 250U);
}

inline constexpr uint32_t ambient_frame_gap_for(bool is_chip_p4, bool is_dsi_panel,
                                                bool speaker_audio_busy,
                                                bool va_busy = false,
                                                bool alert_busy = false,
                                                bool mww_passive_busy = false) noexcept {
  if (va_busy || alert_busy) return 120U;
  if (is_chip_p4) {
    if (is_dsi_panel) return speaker_audio_busy ? 54U : 34U;
    return speaker_audio_busy ? 64U : 42U;
  }
  if (speaker_audio_busy) return 74U;
  return mww_passive_busy ? 52U : 42U;
}

inline constexpr uint32_t min_ambient_frame_gap_ms(bool speaker_audio_busy,
                                                   bool va_busy = false, bool alert_busy = false,
                                                   bool mww_passive_busy = false) noexcept {
  return ambient_frame_gap_for(LATTER_CHIP_P4 != 0, LATTER_DSI_IRAM_SAFE != 0,
                               speaker_audio_busy, va_busy, alert_busy, mww_passive_busy);
}

inline int menu_scroll_shift_elapsed(int span_px, uint32_t elapsed_ms) {
  const float e = ease_out_cubic(static_cast<float>(elapsed_ms) / static_cast<float>(kMotionMs));
  return static_cast<int>(std::lround(static_cast<float>(span_px) * e));
}

inline int step_wrap(int val, int delta, int count) {
  if (count <= 0) return 0;
  int res = (val + delta) % count;
  if (res < 0) res += count;
  return res;
}

inline int step_wrap_1based(int val, int delta, int count) {
  if (count <= 1) return 1;
  int zero_based = (val - 1 + delta) % count;
  if (zero_based < 0) zero_based += count;
  return zero_based + 1;
}

inline constexpr uint32_t kAreaFeedbackDurationMs = 1800U;
inline constexpr uint32_t kPinnedFeedbackDurationMs = 1800U;
inline constexpr uint32_t kRemoteFeedbackDurationMs = 1800U;
inline constexpr uint32_t kBroadcastFeedbackDurationMs = 2200U;
inline constexpr uint32_t kMusicFeedbackDurationMs = 2500U;
inline constexpr uint32_t kCalFeedbackDurationMs = 2400U;

inline constexpr bool is_feedback_active(uint32_t now_ms, uint32_t start_ms,
                                         uint32_t duration_ms,
                                         std::string_view text) noexcept {
  return !text.empty() && static_cast<uint32_t>(now_ms - start_ms) < duration_ms;
}

inline constexpr bool is_deadline_active(uint32_t now_ms, uint32_t until_ms) noexcept {
  return until_ms != 0U && static_cast<int32_t>(until_ms - now_ms) > 0;
}

inline constexpr int32_t timer_remaining_ms(uint32_t now_ms, uint32_t target_ms) noexcept {
  return static_cast<int32_t>(target_ms - now_ms);
}

inline constexpr int timer_remaining_sec(uint32_t now_ms, uint32_t target_ms) noexcept {
  const int32_t rem_ms = timer_remaining_ms(now_ms, target_ms);
  return (rem_ms > 0) ? static_cast<int>((static_cast<uint32_t>(rem_ms) + 999U) / 1000U) : 0;
}

template <typename CurT>
inline const char *cycle_option(const CurT &cur, std::initializer_list<const char *> opts) {
  const std::string_view cur_sv(cur);
  for (auto it = opts.begin(); it != opts.end(); ++it) {
    if (cur_sv == std::string_view(*it)) {
      ++it;
      return (it != opts.end()) ? *it : *opts.begin();
    }
  }
  return (opts.size() > 0) ? *opts.begin() : "";
}

inline void format_time_hhmm(int hour, int minute, bool is_24h, char *out_buf,
                             size_t out_sz, char *ap_buf = nullptr, bool pad_zero = false) {
  if (is_24h) {
    std::snprintf(out_buf, out_sz, "%02d:%02d", hour, minute);
    if (ap_buf != nullptr) ap_buf[0] = '\0';
  } else {
    int h12 = hour % 12;
    if (h12 == 0) h12 = 12;
    if (pad_zero) {
      std::snprintf(out_buf, out_sz, "%02d:%02d", h12, minute);
    } else {
      std::snprintf(out_buf, out_sz, "%d:%02d", h12, minute);
    }
    if (ap_buf != nullptr) {
      ap_buf[0] = (hour >= 12) ? 'P' : 'A';
      ap_buf[1] = 'M';
      ap_buf[2] = '\0';
    }
  }
}

inline bool clock_smooth_sweep_active(bool /*usb_connected*/, uint32_t /*now_ms*/,
                                      uint32_t /*latest_input_ms*/, uint8_t clock_face,
                                      bool show_seconds = true) noexcept {
  // Continuous sweep applies to horological faces with sweeping seconds: Hybrid Ring (2) & Chronograph (3).
  // Frame cadence is power-aware upstream (ambient_step_ready in ActiveApp; screensaver_frame_gap_for in Screensaver).
  const bool has_sweep_hand = (clock_face == 2U || clock_face == 3U);
  return show_seconds && has_sweep_hand;
}

inline float smooth_second_with_frac(int sec, uint32_t now_ms, bool smooth_active) noexcept {
  const int clamped_sec = std::clamp(sec, 0, 59);
  if (!smooth_active) {
    return static_cast<float>(clamped_sec);
  }
  static int s_last_sec = -1;
  static uint32_t s_anchor_ms = 0U;
  if (clamped_sec != s_last_sec || (now_ms - s_anchor_ms) > 1500U) {
    s_last_sec = clamped_sec;
    s_anchor_ms = now_ms;
  }
  const float frac = std::clamp(static_cast<float>(now_ms - s_anchor_ms) * 0.001f, 0.0f, 0.999f);
  return static_cast<float>(clamped_sec) + frac;
}

inline bool compute_synodic_moon_phase(bool time_valid, int64_t epoch_sec, const std::string &fallback_phase,
                                       double &out_cycle, int *out_illum = nullptr, std::string *out_label = nullptr) {
  double cycle = 0.5;
  int illum_pct = 50;
  std::string mp_label;
  bool known = true;

  if (time_valid) {
    const double diff = static_cast<double>(epoch_sec - 947182440LL);
    cycle = std::fmod(diff, 2551442.86) / 2551442.86;
    if (cycle < 0.0) cycle += 1.0;
    illum_pct = static_cast<int>(std::round((1.0 - std::cos(2.0 * 3.1415926535 * cycle)) / 2.0 * 100.0));

    if (cycle < 0.03 || cycle > 0.97) mp_label = "New Moon";
    else if (cycle < 0.22) mp_label = "Waxing Crescent";
    else if (cycle < 0.28) mp_label = "First Quarter";
    else if (cycle < 0.47) mp_label = "Waxing Gibbous";
    else if (cycle < 0.53) mp_label = "Full Moon";
    else if (cycle < 0.72) mp_label = "Waning Gibbous";
    else if (cycle < 0.78) mp_label = "Last Quarter";
    else mp_label = "Waning Crescent";
  } else {
    if (fallback_phase == "new_moon") { cycle = 0.0; illum_pct = 0; mp_label = "New Moon"; }
    else if (fallback_phase == "waxing_crescent") { cycle = 0.15; illum_pct = 25; mp_label = "Waxing Crescent"; }
    else if (fallback_phase == "first_quarter") { cycle = 0.25; illum_pct = 50; mp_label = "First Quarter"; }
    else if (fallback_phase == "waxing_gibbous") { cycle = 0.38; illum_pct = 75; mp_label = "Waxing Gibbous"; }
    else if (fallback_phase == "full_moon") { cycle = 0.50; illum_pct = 100; mp_label = "Full Moon"; }
    else if (fallback_phase == "waning_gibbous") { cycle = 0.68; illum_pct = 68; mp_label = "Waning Gibbous"; }
    else if (fallback_phase == "last_quarter") { cycle = 0.75; illum_pct = 50; mp_label = "Last Quarter"; }
    else if (fallback_phase == "waning_crescent") { cycle = 0.88; illum_pct = 22; mp_label = "Waning Crescent"; }
    else known = false;
  }
  if (!known) return false;

  out_cycle = cycle;
  if (out_illum != nullptr) *out_illum = illum_pct;
  if (out_label != nullptr) *out_label = mp_label;
  return true;
}

inline std::string strip_trailing_paren_state(const std::string &s) {
  if (s.size() > 4U && s.back() == ')') {
    const size_t lp = s.rfind(" (");
    if (lp != std::string::npos && lp > 0U) {
      return s.substr(0U, lp);
    }
  }
  return s;
}

inline bool is_newer_semver(std::string_view lat_sv, const char *cur_cstr) noexcept {
  if (lat_sv.empty() || lat_sv == "unavailable" || lat_sv == "unknown") return false;
  auto parse_ver = [](std::string_view sv, int &maj, int &min_v, int &pat) noexcept -> bool {
    if (sv.empty()) return false;
    if (sv.front() == 'v' || sv.front() == 'V') sv.remove_prefix(1);
    auto read_num = [&](int &out) noexcept -> bool {
      if (sv.empty() || sv.front() < '0' || sv.front() > '9') return false;
      int v = 0;
      while (!sv.empty() && sv.front() >= '0' && sv.front() <= '9') {
        v = v * 10 + (sv.front() - '0');
        sv.remove_prefix(1);
      }
      out = v;
      return true;
    };
    if (!read_num(maj) || sv.empty() || sv.front() != '.') return false;
    sv.remove_prefix(1);
    if (!read_num(min_v)) return false;
    pat = 0;
    if (!sv.empty() && sv.front() == '.') {
      sv.remove_prefix(1);
      (void)read_num(pat);
    }
    return true;
  };
  std::string_view chk = lat_sv;
  if (!chk.empty() && (chk.front() == 'v' || chk.front() == 'V')) chk.remove_prefix(1);
  if (chk.starts_with("202")) return false;
  int l_maj = 0, l_min = 0, l_pat = 0, c_maj = 0, c_min = 0, c_pat = 0;
  if (!parse_ver(lat_sv, l_maj, l_min, l_pat) ||
      !parse_ver(cur_cstr != nullptr ? std::string_view(cur_cstr) : std::string_view{}, c_maj, c_min, c_pat)) {
    return false;
  }
  if (l_maj != c_maj) return l_maj > c_maj;
  if (l_min != c_min) return l_min > c_min;
  return l_pat > c_pat;
}

}  // namespace latter_ui
