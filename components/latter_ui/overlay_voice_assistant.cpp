#include "overlay_va_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace latter_ui {
using namespace latter_core;
using namespace latter_ui::va_detail;

namespace {

// ==============================================================================
// Profile 2: "Rings" (Classic Monochrome Cyan HUD Dial — Preserved Untouched)
// ==============================================================================
void render_va_rings_classic(Rgb565Surface &it, const VaRenderCtx &vc) {
  const int cx = vc.cx, cy = vc.cy;
  const uint32_t now_ms = vc.now_ms;
  const float va_scale = vc.va_scale;
  const UiColor c_cyan_bright(28, 214, 255), c_cyan_ice(195, 248, 255);
  const UiColor c_cyan_mid(16, 128, 165), c_cyan_dim(8, 62, 84), c_cyan_glow(5, 34, 48);
  static float ring_angle = 0.0f;
  if (vc.gap_reset) ring_angle = 0.0f;

  const float t_sec = static_cast<float>(now_ms % 60000U) * 0.001f;
  const float syl_env = vc.is_speaking
      ? ((0.50f + 0.30f * fast_sin(t_sec * 10.5f) + 0.20f * fast_cos(t_sec * 16.8f)) * vc.smooth_speak) : 0.0f;
  const float energy = std::fmin(1.0f, vc.smooth_vad * 0.85f + syl_env);
  const float rot_speed = vc.is_thinking ? 1.85f : (vc.is_speaking ? 0.85f : (0.48f + 0.45f * vc.smooth_vad));
  ring_angle = std::fmod(ring_angle + vc.dt_sec * rot_speed, 2.0f * PI_F);

  auto draw_hud_arc = [&](float r_in, float r_out, float ang_start, float ang_span, UiColor col, int step_deg = 3) {
    const int steps = std::max(2, static_cast<int>((ang_span * (180.0f / PI_F)) / static_cast<float>(step_deg)));
    const float d_ang = ang_span / static_cast<float>(steps);
    float s0 = 0.0f, c0 = 1.0f;
    fast_sincos(ang_start, s0, c0);
    for (int s = 0; s < steps; s++) {
      float s1 = 0.0f, c1 = 1.0f;
      fast_sincos(ang_start + static_cast<float>(s + 1) * d_ang, s1, c1);
      for (float r = r_in * va_scale; r <= r_out * va_scale; r += 1.5f) {
        fast_line(it, cx + static_cast<int>(r * s0), cy - static_cast<int>(r * c0),
                  cx + static_cast<int>(r * s1), cy - static_cast<int>(r * c1), col);
      }
      s0 = s1;
      c0 = c1;
    }
  };

  const float a_cw1 = ring_angle;
  fast_circle(it, cx, cy, static_cast<int>(198.0f * va_scale), c_cyan_glow);
  fast_circle(it, cx, cy, static_cast<int>(188.0f * va_scale), c_cyan_mid);
  fast_circle(it, cx, cy, static_cast<int>(182.0f * va_scale), c_cyan_dim);
  draw_hud_arc(189.0f, 195.0f, a_cw1 - 0.18f, 0.36f, c_cyan_bright);
  draw_hud_arc(189.0f, 194.0f, a_cw1 + 1.75f, 1.05f, c_cyan_bright);
  draw_hud_arc(189.0f, 195.0f, a_cw1 + 2.92f, 0.42f, c_cyan_ice);
  draw_hud_arc(189.0f, 194.0f, a_cw1 + 5.25f, 0.32f, c_cyan_bright);
  for (int n = 0; n < 3; n++) draw_hud_arc(189.0f, 194.0f, a_cw1 + 0.52f + static_cast<float>(n) * 0.13f, 0.08f, c_cyan_bright, 2);
  draw_hud_arc(173.0f, 177.0f, a_cw1 + 3.45f, 0.85f, c_cyan_bright);
  for (int i = 0; i < 60; i += 2) {
    if ((i >= 8 && i <= 22) || (i >= 34 && i <= 48)) {
      float ds = 0.0f, dc = 1.0f;
      fast_sincos(a_cw1 + static_cast<float>(i) * (2.0f * PI_F / 60.0f), ds, dc);
      fast_filled_circle(it, cx + static_cast<int>(175.0f * va_scale * ds),
                         cy - static_cast<int>(175.0f * va_scale * dc), (i % 6 == 0) ? 2 : 1, c_cyan_mid);
    }
  }

  const float a_ccw2 = -ring_angle * 1.15f;
  fast_circle(it, cx, cy, vc.va_px(160), c_cyan_dim);
  fast_circle(it, cx, cy, vc.va_px(134), c_cyan_dim);
  draw_hud_arc(155.0f, 160.0f, a_ccw2 - 0.35f, 0.55f, c_cyan_bright);
  draw_hud_arc(146.0f, 148.0f, a_ccw2 - 0.65f, 2.25f, c_cyan_mid);

  for (int b = 0; b < 14; b++) {
    float bs = 0.0f, bc = 1.0f;
    fast_sincos(a_ccw2 - 0.10f + static_cast<float>(b) * 0.125f, bs, bc);
    const float px = bc * va_scale, py = bs * va_scale, r_in_b = 120.0f * va_scale;
    const float r_out_b = (129.0f + energy * 6.0f * (0.5f + 0.5f * DIAL_SIN[(b * 5 + static_cast<int>(now_ms / 40U)) % 60])) * va_scale;
    const int x0 = cx + static_cast<int>(r_in_b * bs - 2.5f * px), y0 = cy - static_cast<int>(r_in_b * bc - 2.5f * py);
    const int x1 = cx + static_cast<int>(r_out_b * bs - 2.5f * px), y1 = cy - static_cast<int>(r_out_b * bc - 2.5f * py);
    const int x2 = cx + static_cast<int>(r_out_b * bs + 2.5f * px), y2 = cy - static_cast<int>(r_out_b * bc + 2.5f * py);
    const int x3 = cx + static_cast<int>(r_in_b * bs + 2.5f * px), y3 = cy - static_cast<int>(r_in_b * bc + 2.5f * py);
    const UiColor cell_c = (vc.is_thinking ? (((static_cast<int>(now_ms / 45U) - b) & 3) == 0) : (energy > 0.15f && (b % 2 == 0)))
                               ? c_cyan_ice : c_cyan_bright;
    fast_line(it, x0, y0, x1, y1, cell_c);
    fast_line(it, x1, y1, x2, y2, cell_c);
    fast_line(it, x2, y2, x3, y3, cell_c);
    fast_line(it, x3, y3, x0, y0, cell_c);
  }

  for (int d = 0; d < 12; d++) {
    float ds = 0.0f, dc = 1.0f;
    fast_sincos(a_ccw2 + 0.55f + static_cast<float>(d) * 0.13f, ds, dc);
    fast_filled_circle(it, cx + static_cast<int>(140.0f * va_scale * ds), cy - static_cast<int>(140.0f * va_scale * dc),
                       (d >= 3 && d <= 8) ? 3 : 2, (d % 3 == 0 && energy > 0.2f) ? c_cyan_ice : c_cyan_bright);
    if (d >= 4 && d <= 9) {
      fast_filled_circle(it, cx + static_cast<int>(151.0f * va_scale * ds), cy - static_cast<int>(151.0f * va_scale * dc), 2, c_cyan_mid);
    }
  }
  for (int k = 0; k < 13; k++) {
    float ks = 0.0f, kc = 1.0f;
    fast_sincos(a_ccw2 + 2.85f + static_cast<float>(k) * 0.095f, ks, kc);
    fast_line(it, cx + static_cast<int>(122.0f * va_scale * ks), cy - static_cast<int>(122.0f * va_scale * kc),
              cx + static_cast<int>(132.0f * va_scale * ks), cy - static_cast<int>(132.0f * va_scale * kc), c_cyan_bright);
  }

  const float a_cw3 = ring_angle * 0.85f;
  fast_circle(it, cx, cy, vc.va_px(102), c_cyan_mid);
  for (int i = 0; i < 60; i++) {
    float ts = 0.0f, tc = 1.0f;
    fast_sincos(a_cw3 + static_cast<float>(i) * (2.0f * PI_F / 60.0f), ts, tc);
    const float r0 = 102.0f * va_scale, r1 = ((i % 5 == 0) ? 108.0f : 105.0f) * va_scale;
    fast_line(it, cx + static_cast<int>(r0 * ts), cy - static_cast<int>(r0 * tc),
              cx + static_cast<int>(r1 * ts), cy - static_cast<int>(r1 * tc), (i % 5 == 0) ? c_cyan_bright : c_cyan_dim);
  }
  draw_hud_arc(97.0f, 101.0f, a_cw3 + 0.85f, 1.10f, c_cyan_bright);
  draw_hud_arc(97.0f, 101.0f, a_cw3 + 3.90f, 0.95f, c_cyan_bright);

  fast_circle(it, cx, cy, vc.va_px(82), c_cyan_mid);
  fast_circle(it, cx, cy, vc.va_px(74), c_cyan_bright);
  fast_circle(it, cx, cy, vc.va_px(73), c_cyan_mid);
  if (energy > 0.08f || vc.is_thinking) {
    fast_circle(it, cx, cy, vc.va_px(64 - static_cast<int>(energy * 5.0f)), scale_color(c_cyan_bright, 0.45f + 0.55f * energy));
  }
  draw_hud_arc(74.0f, 79.0f, 0.35f, 1.35f, (energy > 0.3f) ? c_cyan_ice : c_cyan_bright);
  draw_hud_arc(74.0f, 79.0f, 2.35f, 1.15f, (energy > 0.3f) ? c_cyan_ice : c_cyan_bright);
  draw_hud_arc(74.0f, 79.0f, 4.25f, 1.25f, c_cyan_bright);

  const int r_ret_out = vc.va_px(88), r_ret_mid = vc.va_px(82), r_ret_in = vc.va_px(68), ret_tick = vc.va_px(4);
  fast_line(it, cx, cy - r_ret_out, cx, cy - r_ret_in, c_cyan_ice);
  fast_line(it, cx - ret_tick, cy - r_ret_mid, cx + ret_tick, cy - r_ret_mid, c_cyan_bright);
  fast_line(it, cx, cy + r_ret_in, cx, cy + r_ret_out, c_cyan_ice);
  fast_line(it, cx - ret_tick, cy + r_ret_mid, cx + ret_tick, cy + r_ret_mid, c_cyan_bright);
  fast_line(it, cx - r_ret_out, cy, cx - r_ret_in, cy, c_cyan_ice);
  fast_line(it, cx - r_ret_mid, cy - ret_tick, cx - r_ret_mid, cy + ret_tick, c_cyan_bright);
  fast_line(it, cx + r_ret_in, cy, cx + r_ret_out, cy, c_cyan_ice);
  fast_line(it, cx + r_ret_mid, cy - ret_tick, cx + r_ret_mid, cy + ret_tick, c_cyan_bright);
}

// ==============================================================================
// Profile 4: "Reticle" (Track A Kinetic HUD Upgrade · Balanced Glow Speaking Red)
// ==============================================================================
void render_va_reticle(Rgb565Surface &it, const VaRenderCtx &vc) {
  const int cx = vc.cx, cy = vc.cy;
  const float s = vc.va_scale;
  const float w_vad = vc.smooth_vad;
  const float w_think = vc.smooth_think;
  const float w_speak = vc.smooth_speak;
  const float w_idle = std::clamp(1.0f - std::fmax(w_vad, std::fmax(w_think, w_speak)), 0.0f, 1.0f);
  const float syl = vc.syl_smooth;
  constexpr float kRedK = 0.72f;  // Approved Balanced Glow Speaking accent

#if LATTER_PANEL_IPS
  const UiColor c_ice(210, 250, 255), c_aqua(76, 238, 246), c_cyan(32, 216, 255);
  const UiColor c_mid(26, 146, 184), c_dim(18, 86, 114), c_ghost(14, 54, 74);
#else
  const UiColor c_ice(205, 248, 255), c_aqua(72, 236, 245), c_cyan(28, 214, 255);
  const UiColor c_mid(18, 134, 172), c_dim(10, 68, 92), c_ghost(6, 36, 52);
#endif
  const UiColor c_red_spec(255, 214, 190), c_red_ember(255, 94, 48);
  const UiColor c_red_sig(238, 38, 54), c_red_mid(172, 26, 40), c_red_deep(116, 18, 28);

  // Nyquist-safe continuous phase integrators (vernier <= 0.34 rad/s)
  static float p_outer = 0.0f, p_mid = 0.0f, p_vernier = 0.0f;
  static float p_scan = 0.0f, p_bus = 0.0f, p_core = 0.0f;
  if (vc.gap_reset) {
    p_outer = p_mid = p_vernier = p_scan = p_bus = p_core = 0.0f;
  }
  const float v_outer = 0.28f * w_idle + 0.58f * w_vad + 0.48f * w_think + 0.38f * w_speak;
  const float v_mid = -(0.34f * w_idle + 0.68f * w_vad + 0.55f * w_think + 0.42f * w_speak);
  const float v_vern = 0.22f * w_idle + 0.34f * w_vad + 0.18f * w_think + 0.26f * w_speak;
  p_outer = std::fmod(p_outer + vc.dt_sec * v_outer, 2.0f * PI_F);
  p_mid = std::fmod(p_mid + vc.dt_sec * v_mid + 2.0f * PI_F, 2.0f * PI_F);
  p_vernier = std::fmod(p_vernier + vc.dt_sec * v_vern, 2.0f * PI_F);
  p_scan = std::fmod(p_scan + vc.dt_sec * 1.85f, 2.0f * PI_F);
  p_bus = std::fmod(p_bus + vc.dt_sec * 6.5f, 14.0f);
  p_core = std::fmod(p_core + vc.dt_sec * 0.85f, 2.0f * PI_F);

  auto draw_hud_arc = [&](float r_in, float r_out, float ang_start, float ang_span, UiColor col, int step_deg = 3) {
    if (!col.is_on()) return;
    const int steps = std::max(2, static_cast<int>((ang_span * (180.0f / PI_F)) / static_cast<float>(step_deg)));
    const float d_ang = ang_span / static_cast<float>(steps);
    float s0 = 0.0f, c0 = 1.0f;
    fast_sincos(ang_start, s0, c0);
    for (int i = 0; i < steps; ++i) {
      float s1 = 0.0f, c1 = 1.0f;
      fast_sincos(ang_start + static_cast<float>(i + 1) * d_ang, s1, c1);
      for (float r = r_in * s; r <= r_out * s; r += 1.4f) {
        fast_line(it, cx + static_cast<int>(r * s0), cy - static_cast<int>(r * c0),
                  cx + static_cast<int>(r * s1), cy - static_cast<int>(r * c1), col);
      }
      s0 = s1;
      c0 = c1;
    }
  };

  auto draw_radial_glow = [&](int r_px, UiColor c_in, UiColor c_mid_g, UiColor c_out, float gain) {
    if (r_px <= 1 || gain <= 0.02f) return;
    const int y0 = std::max(clip_y0(), cy - r_px);
    const int y1 = std::min(clip_y1(), cy + r_px);
    const float inv_r2 = 1.0f / static_cast<float>(std::max(1, r_px * r_px));
    for (int py = y0; py <= y1; ++py) {
      const int dy = py - cy;
      const int hw = chord_half_span_int(r_px, dy);
      const int x0 = std::max(0, cx - hw);
      const int x1 = std::min(SCREEN_W - 1, cx + hw);
      const int dy2 = dy * dy;
      for (int px = x0; px <= x1; ++px) {
        const int dx = px - cx;
        const float u = std::sqrt(static_cast<float>(dx * dx + dy2) * inv_r2);
        if (u >= 1.0f) continue;
        const float fall = (1.0f - u) * (1.0f - u);
        const UiColor c = (u < 0.42f) ? lerp_color(c_in, c_mid_g, u / 0.42f)
                                      : lerp_color(c_mid_g, c_out, (u - 0.42f) / 0.58f);
        fast_pixel_add(it, px, py, scale_color(c, fall * gain));
      }
    }
  };

  // Layer 0: Subtle non-round hardware datum framing (trait-only)
#if !LATTER_ROUND_DISPLAY
  {
    const float aspect = static_cast<float>(SCREEN_W) / static_cast<float>(std::max(1, SCREEN_H));
    const UiColor acc = lerp_color(lerp_color(c_ghost, c_aqua, std::fmax(w_vad, w_speak * syl)), c_red_sig, w_think);
    if (aspect > 1.15f) {
      const int rail_x0 = std::max(vc.va_px(14), cx - vc.va_px(208));
      const int rail_x1 = std::min(SCREEN_W - vc.va_px(14), cx + vc.va_px(208));
      fast_hline(it, vc.va_px(14), cy, std::max(0, rail_x0 - vc.va_px(14)), c_ghost);
      fast_hline(it, rail_x1, cy, std::max(0, (SCREEN_W - vc.va_px(14)) - rail_x1), c_ghost);
      for (int side = -1; side <= 1; side += 2) {
        for (int i = 0; i < 5; ++i) {
          const float frac = (static_cast<float>(i) + 0.5f) * 0.2f;
          const int tx = (side < 0)
                             ? static_cast<int>(va_lerp(static_cast<float>(rail_x0 - vc.va_px(12)), static_cast<float>(vc.va_px(22)), frac))
                             : static_cast<int>(va_lerp(static_cast<float>(rail_x1 + vc.va_px(12)), static_cast<float>(SCREEN_W - vc.va_px(22)), frac));
          const float wave = 0.5f + 0.5f * fast_sin(p_bus * 0.9f - static_cast<float>(i) * 0.85f);
          const int th = std::max(4, static_cast<int>((6.0f + 10.0f * (w_vad * 0.6f + w_think * wave + w_speak * syl * (1.0f - frac * 0.5f))) * s));
          const int tw = std::max(2, vc.va_px(3));
          fill_rect_row_major(it, tx - (tw >> 1), cy - (th >> 1), tw, th, lerp_color(c_dim, acc, 0.35f + 0.65f * wave));
        }
      }
    } else if (aspect < 0.88f) {
      const int y_top = std::max(vc.va_px(22), (cy - vc.va_px(208)) / 2);
      const int y_bot = SCREEN_H - y_top;
      const int ys[2] = {y_top, y_bot};
      for (int yi = 0; yi < 2; ++yi) {
        for (int i = 0; i < 5; ++i) {
          const int ox = (i - 2) * vc.va_px(26);
          const float wave = 0.5f + 0.5f * fast_sin(p_bus * 0.85f - static_cast<float>(std::abs(i - 2)) * 0.9f);
          fill_rect_row_major(it, cx + ox - vc.va_px(8), ys[yi] - vc.va_px(2), vc.va_px(16), std::max(3, vc.va_px(4)),
                              lerp_color(c_dim, acc, 0.25f + 0.75f * wave));
        }
      }
    } else {
      const int ins = std::max(vc.va_px(18), static_cast<int>(static_cast<float>(LATTER_CORNER_R) * 0.42f) + vc.va_px(12));
      const int len = vc.va_px(18);
      const int corners[4][4] = {
          {ins, ins, 1, 1},
          {SCREEN_W - 1 - ins, ins, -1, 1},
          {ins, SCREEN_H - 1 - ins, 1, -1},
          {SCREEN_W - 1 - ins, SCREEN_H - 1 - ins, -1, -1},
      };
      for (int c = 0; c < 4; ++c) {
        const int sx = corners[c][0], sy = corners[c][1], dx = corners[c][2], dy = corners[c][3];
        fast_line(it, sx, sy, sx + dx * len, sy, acc);
        fast_line(it, sx, sy, sx, sy + dy * len, acc);
        fast_line(it, sx, sy + dy, sx + dx * len, sy + dy, scale_color(acc, 0.65f));
      }
    }
  }
#endif

  // Outward Speaking acoustic wavefronts (behind mechanical rings)
  if (w_speak > 0.02f) {
    const uint32_t el = (vc.now_ms >= vc.speak_start_ms) ? (vc.now_ms - vc.speak_start_ms) : 0U;
    for (int wv = 0; wv < 2; ++wv) {
      const float prog = static_cast<float>((el + static_cast<uint32_t>(wv) * 900U) % 1800U) * (1.0f / 1800.0f);
      const int r_wave = static_cast<int>((28.0f + prog * 148.0f) * s);
      const float alpha = fast_sin(prog * PI_F) * (0.45f + 0.45f * syl) * w_speak;
      if (alpha > 0.04f) {
        fast_circle(it, cx, cy, r_wave - 1, scale_color(c_aqua, alpha * 0.45f));
        fast_circle(it, cx, cy, r_wave, scale_color(c_ice, alpha * 0.92f));
        fast_circle(it, cx, cy, r_wave + 1, scale_color(c_aqua, alpha * 0.45f));
      }
    }
  }

  // Layer 1: Outer Bezel Track
  fast_circle(it, cx, cy, vc.va_px(198), c_ghost);
  fast_circle(it, cx, cy, vc.va_px(188), c_mid);
  fast_circle(it, cx, cy, vc.va_px(182), c_dim);
  draw_hud_arc(189.0f, 195.0f, p_outer - 0.18f, 0.36f, c_cyan);
  draw_hud_arc(189.0f, 194.0f, p_outer + 1.75f, 1.05f, c_cyan);
  draw_hud_arc(189.0f, 195.0f, p_outer + 2.92f, 0.42f, c_ice);
  draw_hud_arc(189.0f, 194.0f, p_outer + 5.25f, 0.32f, c_cyan);
  for (int n = 0; n < 3; ++n) {
    draw_hud_arc(189.0f, 194.0f, p_outer + 0.52f + static_cast<float>(n) * 0.13f, 0.08f, c_cyan, 2);
  }
  draw_hud_arc(173.0f, 177.0f, p_outer + 3.45f, 0.85f, c_cyan);

  // Cardinal Lock Brackets (0/90/180/270) with Balanced Glow red pulse
  const float spk_red_pulse = w_speak * (0.35f + 0.35f * syl) * kRedK;
  const UiColor card_col = lerp_color(
      lerp_color(lerp_color(c_dim, c_ice, w_vad), c_aqua, w_speak * (0.4f + 0.6f * syl)),
      c_red_sig, std::clamp(w_think + spk_red_pulse, 0.0f, 1.0f));
  for (int q = 0; q < 4; ++q) {
    draw_hud_arc(200.0f, 203.5f, static_cast<float>(q) * (PI_F * 0.5f) - 0.07f, 0.14f, card_col, 2);
  }

  // Vernier dot rail with smooth traveling luminance
  for (int i = 0; i < 60; i += 2) {
    if ((i >= 8 && i <= 22) || (i >= 34 && i <= 48)) {
      float ds = 0.0f, dc = 1.0f;
      fast_sincos(p_outer + static_cast<float>(i) * (2.0f * PI_F / 60.0f), ds, dc);
      const float sw = 0.5f + 0.5f * fast_sin(vc.va_t * 2.2f - static_cast<float>(i) * 0.25f);
      const float lum = 0.4f + 0.6f * sw * sw;
      const UiColor d_col = lerp_color(c_dim, lerp_color(c_cyan, c_red_sig, w_think * 0.6f), lum);
      fast_filled_circle(it, cx + static_cast<int>(175.0f * s * ds), cy - static_cast<int>(175.0f * s * dc),
                         (i % 6 == 0) ? std::max(2, vc.va_px(2)) : 1, d_col);
    }
  }

  // Layer 2: Counter-Rotating Telemetry Chamber
  fast_circle(it, cx, cy, vc.va_px(160), c_dim);
  fast_circle(it, cx, cy, vc.va_px(134), c_dim);
  draw_hud_arc(155.0f, 160.0f, p_mid - 0.35f, 0.55f, lerp_color(c_cyan, c_red_sig, w_think * 0.45f));
  draw_hud_arc(146.0f, 148.0f, p_mid - 0.65f, 2.25f, c_mid);

  // 14-Cell Telemetry Bank (Gaussian Crimson Compute Bus during Thinking)
  for (int b = 0; b < 14; ++b) {
    float bs = 0.0f, bc = 1.0f;
    fast_sincos(p_mid - 0.10f + static_cast<float>(b) * 0.125f, bs, bc);
    const float px = bc * s, py = bs * s;

    float d_bus = std::fabs(static_cast<float>(b) - p_bus);
    if (d_bus > 7.0f) d_bus = 14.0f - d_bus;
    const float g_bus = std::exp(-(d_bus * d_bus) * (1.0f / 2.6f));

    const float vad_w = 0.5f + 0.5f * fast_sin(vc.va_t * 3.8f + static_cast<float>(b) * 0.55f);
    const float spk_w = 0.5f + 0.5f * fast_sin(vc.va_t * 3.4f + static_cast<float>(b) * 0.50f);
    const float r_in_b = 120.0f * s;
    const float r_out_b = (129.0f + 5.0f * w_vad * vad_w + 6.0f * w_think * g_bus +
                           10.0f * w_speak * syl * (0.45f + 0.55f * spk_w)) * s;

    const int x0 = cx + static_cast<int>(r_in_b * bs - 2.6f * px), y0 = cy - static_cast<int>(r_in_b * bc - 2.6f * py);
    const int x1 = cx + static_cast<int>(r_out_b * bs - 2.6f * px), y1 = cy - static_cast<int>(r_out_b * bc - 2.6f * py);
    const int x2 = cx + static_cast<int>(r_out_b * bs + 2.6f * px), y2 = cy - static_cast<int>(r_out_b * bc + 2.6f * py);
    const int x3 = cx + static_cast<int>(r_in_b * bs + 2.6f * px), y3 = cy - static_cast<int>(r_in_b * bc + 2.6f * py);

    const float fill_a = w_vad * 0.25f * vad_w + w_think * (0.18f + 0.82f * g_bus) + w_speak * 0.38f * syl;
    if (fill_a > 0.08f) {
      const UiColor fill_col = lerp_color(
          lerp_color(c_cyan, c_ice, w_speak * 0.6f),
          lerp_color(c_red_deep, lerp_color(c_red_sig, c_red_ember, g_bus), g_bus),
          w_think);
      const UiColor sc_fill = scale_color(fill_col, std::clamp(fill_a, 0.0f, 0.95f));
      fast_filled_triangle(it, x0, y0, x1, y1, x2, y2, sc_fill);
      fast_filled_triangle(it, x0, y0, x2, y2, x3, y3, sc_fill);
    }

    const UiColor base_out = lerp_color(lerp_color(c_cyan, c_aqua, w_vad * 0.6f), c_red_mid, w_think);
    const UiColor cell_c = lerp_color(base_out, c_red_ember, w_think * g_bus * 0.7f);
    fast_line(it, x0, y0, x1, y1, cell_c);
    fast_line(it, x1, y1, x2, y2, cell_c);
    fast_line(it, x2, y2, x3, y3, cell_c);
    fast_line(it, x3, y3, x0, y0, cell_c);
  }

  // 12 Dual-row signal dots (crimson relays in Thinking + warm ember cadence in Speaking)
  for (int d = 0; d < 12; ++d) {
    float ds = 0.0f, dc = 1.0f;
    fast_sincos(p_mid + 0.55f + static_cast<float>(d) * 0.13f, ds, dc);
    const float relay = (d % 4 == 1) ? (0.5f + 0.5f * fast_sin(vc.va_t * 4.2f + static_cast<float>(d) * 1.9f)) : 0.0f;
    const float spk_rel = (d % 4 == 1)
                              ? (w_speak * 0.65f * kRedK * (0.4f + 0.6f * syl) *
                                 (0.5f + 0.5f * fast_sin(vc.va_t * 3.4f + static_cast<float>(d) * 1.7f)))
                              : 0.0f;
    const UiColor col = lerp_color(c_cyan, c_red_ember, std::clamp(w_think * relay + spk_rel, 0.0f, 1.0f));
    fast_filled_circle(it, cx + static_cast<int>(140.0f * s * ds), cy - static_cast<int>(140.0f * s * dc),
                       (d >= 3 && d <= 8) ? std::max(2, vc.va_px(3)) : std::max(1, vc.va_px(2)), col);
    if (d >= 4 && d <= 9) {
      const UiColor c2 = lerp_color(c_mid, c_red_sig, std::clamp(w_think * (0.3f + 0.5f * relay) + spk_rel * 0.55f, 0.0f, 1.0f));
      fast_filled_circle(it, cx + static_cast<int>(151.0f * s * ds), cy - static_cast<int>(151.0f * s * dc),
                         std::max(1, vc.va_px(2)), c2);
    }
  }

  // 13 Comb ticks
  const UiColor comb_c = lerp_color(c_cyan, c_mid, w_think * 0.4f);
  for (int k = 0; k < 13; ++k) {
    float ks = 0.0f, kc = 1.0f;
    fast_sincos(p_mid + 2.85f + static_cast<float>(k) * 0.095f, ks, kc);
    fast_line(it, cx + static_cast<int>(122.0f * s * ks), cy - static_cast<int>(122.0f * s * kc),
              cx + static_cast<int>(132.0f * s * ks), cy - static_cast<int>(132.0f * s * kc), comb_c);
  }

  // Layer 3: Nyquist-Safe 60-Division Vernier Ring + 35° Crimson Scan-Comet
  fast_circle(it, cx, cy, vc.va_px(102), c_mid);
  for (int i = 0; i < 60; ++i) {
    float ts = 0.0f, tc = 1.0f;
    fast_sincos(p_vernier + static_cast<float>(i) * (2.0f * PI_F / 60.0f), ts, tc);
    const float r0 = 102.0f * s, r1 = ((i % 5 == 0) ? 108.0f : 105.0f) * s;
    fast_line(it, cx + static_cast<int>(r0 * ts), cy - static_cast<int>(r0 * tc),
              cx + static_cast<int>(r1 * ts), cy - static_cast<int>(r1 * tc), (i % 5 == 0) ? c_cyan : c_dim);
  }
  const UiColor bal_col = lerp_color(c_cyan, c_ice, w_speak * syl * 0.8f);
  draw_hud_arc(97.0f, 101.0f, p_vernier + 0.85f, 1.10f, bal_col);
  draw_hud_arc(97.0f, 101.0f, p_vernier + 3.90f, 0.95f, bal_col);

  if (w_think > 0.02f) {
    constexpr int kSegs = 12;
    constexpr float kSpan = 0.62f;
    for (int k = 0; k < kSegs; ++k) {
      const float u = static_cast<float>(k + 1) / static_cast<float>(kSegs);
      const UiColor sc = scale_color(lerp_color(c_red_deep, lerp_color(c_red_sig, c_red_ember, u), u), w_think * u);
      draw_hud_arc(95.5f, 101.5f, p_scan + static_cast<float>(k) * (kSpan / static_cast<float>(kSegs)),
                   (kSpan / static_cast<float>(kSegs)) + 0.02f, sc, 2);
    }
  }

  // Layer 4: Breathing Crosshair Reticle & Inner Collar
  const float dr = -7.0f * w_vad - 5.0f * w_think + 5.0f * w_speak;
  fast_circle(it, cx, cy, static_cast<int>((82.0f + dr * 0.4f) * s), c_mid);
  fast_circle(it, cx, cy, static_cast<int>((74.0f + dr * 0.5f) * s), lerp_color(c_cyan, c_red_mid, w_think * 0.45f));
  const UiColor collar_c = lerp_color(lerp_color(c_cyan, c_ice, std::fmax(w_vad, w_speak * syl)), c_red_sig, w_think * 0.6f);
  draw_hud_arc(74.0f + dr * 0.5f, 79.0f + dr * 0.5f, 0.35f, 1.35f, collar_c);
  draw_hud_arc(74.0f + dr * 0.5f, 79.0f + dr * 0.5f, 2.35f, 1.15f, collar_c);
  draw_hud_arc(74.0f + dr * 0.5f, 79.0f + dr * 0.5f, 4.25f, 1.25f, collar_c);

  const int r_ret_out = static_cast<int>((88.0f + dr) * s);
  const int r_ret_mid = static_cast<int>((82.0f + dr) * s);
  const int r_ret_in = static_cast<int>((68.0f + dr) * s);
  const int r_tip_end = static_cast<int>((74.0f + dr) * s);
  const int tk = std::max(3, vc.va_px(4));
  const UiColor tip_c = lerp_color(c_ice, c_red_ember, std::clamp(w_think + w_speak * (0.48f + 0.32f * syl) * kRedK, 0.0f, 1.0f));
  const int axes[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
  for (int a = 0; a < 4; ++a) {
    const int ax = axes[a][0], ay = axes[a][1];
    fast_line(it, cx + ax * r_ret_out, cy + ay * r_ret_out, cx + ax * r_tip_end, cy + ay * r_tip_end, c_ice);
    fast_line(it, cx + ax * r_tip_end, cy + ay * r_tip_end, cx + ax * r_ret_in, cy + ay * r_ret_in, tip_c);
    fast_line(it, cx + ax * r_ret_mid - ay * tk, cy + ay * r_ret_mid + ax * tk,
              cx + ax * r_ret_mid + ay * tk, cy + ay * r_ret_mid - ax * tk, c_cyan);
  }

  // Layer 5a: Listening Idle calm ring + pin
  if (w_idle > 0.02f) {
    const int halo_r = static_cast<int>((26.0f + 3.0f * fast_sin(vc.va_t * (2.0f * PI_F / 3.4f))) * s);
    fast_circle(it, cx, cy, halo_r, scale_color(c_dim, w_idle * 0.85f));
    fast_circle(it, cx, cy, vc.va_px(15), scale_color(c_mid, w_idle));
    fast_filled_circle(it, cx, cy, std::max(2, vc.va_px(4)), scale_color(c_ice, w_idle));
  }

  // Layer 5b: VAD Inward-Contracting Capture Rings + 12 intake ticks
  if (w_vad > 0.02f) {
    for (int k = 0; k < 2; ++k) {
      const float prog = std::fmod(vc.va_t * 0.85f + static_cast<float>(k) * 0.5f, 1.0f);
      const int r_cap = static_cast<int>(va_lerp(56.0f, 14.0f, prog) * s);
      const float a_cap = fast_sin(prog * PI_F) * w_vad;
      if (a_cap > 0.04f) {
        fast_circle(it, cx, cy, r_cap, scale_color(c_aqua, a_cap * 0.85f));
        fast_circle(it, cx, cy, r_cap + 1, scale_color(c_aqua, a_cap * 0.45f));
      }
    }
    const UiColor tk_c = scale_color(c_ice, w_vad * 0.85f);
    for (int i = 0; i < 12; ++i) {
      float ts = 0.0f, tc = 1.0f;
      fast_sincos(static_cast<float>(i) * (2.0f * PI_F / 12.0f) + p_vernier * 0.5f, ts, tc);
      const float r0 = 38.0f * s, r1 = (38.0f + 10.0f * w_vad) * s;
      fast_line(it, cx + static_cast<int>(r0 * ts), cy - static_cast<int>(r0 * tc),
                cx + static_cast<int>(r1 * ts), cy - static_cast<int>(r1 * tc), tk_c);
    }
    draw_radial_glow(vc.va_px(19), c_ice, c_aqua, c_cyan, w_vad * 0.92f);
  }

  // Layer 5c: Thinking — Ruby 3D Neural Core + 2 Crimson Orbits + 6 Ember Nodes + 3 Synaptic Chords
  if (w_think > 0.02f) {
    const float pulse = 0.5f + 0.5f * fast_sin(vc.va_t * (2.0f * PI_F / 1.8f));
    const int r_core = std::max(4, static_cast<int>((20.0f + 3.5f * pulse) * w_think * s * 1.35f));
    draw_radial_glow(r_core, c_red_spec, c_red_ember, c_red_sig, w_think);

    const Mat3 m1 = Mat3::from_euler(0.68f * fast_sin(p_core), 0.55f * fast_cos(p_core * 0.85f), p_core * 0.7f);
    const Mat3 m2 = Mat3::from_euler(-0.62f * fast_cos(p_core * 0.9f), 0.64f * fast_sin(p_core * 1.05f), -p_core * 0.65f);
    auto draw_orbit = [&](const Mat3 &mat, float rad, UiColor col) {
      const float r_sc = va_lerp(12.0f, rad, w_think);
      const UiColor c_halo = scale_color(c_red_deep, w_think * 0.55f);
      const UiColor c_ln = scale_color(col, w_think * 0.92f);
      ProjectedPoint prev{};
      ProjectedPoint first{};
      for (int i = 0; i < 30; ++i) {
        float os = 0.0f, oc = 1.0f;
        fast_sincos(static_cast<float>(i) * (2.0f * PI_F / 30.0f), os, oc);
        const ProjectedPoint p = va_project_3d(mat.transform({r_sc * oc, r_sc * os, 0.0f}), cx, cy, s);
        if (i == 0) first = p;
        else draw_glow_line(it, prev.x, prev.y, p.x, p.y, c_ln, c_halo);
        prev = p;
      }
      draw_glow_line(it, prev.x, prev.y, first.x, first.y, c_ln, c_halo);
    };
    draw_orbit(m1, 37.0f, c_red_sig);
    draw_orbit(m2, 52.0f, c_red_ember);

    ProjectedPoint nodes[6];
    const float r1 = va_lerp(12.0f, 37.0f, w_think);
    const float r2 = va_lerp(12.0f, 52.0f, w_think);
    for (int k = 0; k < 3; ++k) {
      float s1 = 0.0f, c1 = 1.0f, s2 = 0.0f, c2 = 1.0f;
      fast_sincos(p_core * 1.4f + static_cast<float>(k) * (2.0f * PI_F / 3.0f), s1, c1);
      fast_sincos(-p_core * 1.15f + static_cast<float>(k) * (2.0f * PI_F / 3.0f) + 0.5f, s2, c2);
      nodes[k * 2] = va_project_3d(m1.transform({r1 * c1, r1 * s1, 0.0f}), cx, cy, s);
      nodes[k * 2 + 1] = va_project_3d(m2.transform({r2 * c2, r2 * s2, 0.0f}), cx, cy, s);
    }
    for (int k = 0; k < 3; ++k) {
      const ProjectedPoint &a = nodes[k * 2];
      const ProjectedPoint &b = nodes[(k * 2 + 3) % 6];
      const float ch_a = (0.35f + 0.55f * (0.5f + 0.5f * fast_sin(vc.va_t * 3.6f + static_cast<float>(k) * 2.1f))) * w_think;
      fast_line_add(it, a.x, a.y, b.x, b.y, scale_color(c_red_mid, ch_a));
    }
    const int r_emb = std::max(2, vc.va_px(5));
    const int r_sp = std::max(1, vc.va_px(2));
    for (int k = 0; k < 6; ++k) {
      fast_filled_circle_add(it, nodes[k].x, nodes[k].y, r_emb, scale_color(c_red_ember, w_think * 0.72f));
      fast_filled_circle(it, nodes[k].x, nodes[k].y, r_sp, scale_color(c_red_spec, w_think));
    }
  }

  // Layer 5d: Speaking — 18-Bar Cyan Vocal Crown Powered by Balanced-Glow Crimson Heart
  if (w_speak > 0.02f) {
    draw_radial_glow(static_cast<int>((24.0f + 6.0f * syl) * s), c_aqua, c_cyan, c_dim, w_speak * 0.44f);
    draw_radial_glow(static_cast<int>((13.5f + 3.5f * syl) * s * 1.25f), c_red_spec, c_red_ember, c_red_sig, w_speak * kRedK);
    fast_circle(it, cx, cy, static_cast<int>((16.5f + 1.2f * syl) * s), scale_color(c_red_ember, w_speak * 0.58f * kRedK));

    for (int i = 0; i < 18; ++i) {
      const float ang = static_cast<float>(i) * (2.0f * PI_F / 18.0f);
      float ux = 0.0f, uc = 1.0f;
      fast_sincos(ang, ux, uc);
      const float uy = -uc;
      const float harm = 0.55f + 0.30f * fast_sin(3.0f * ang + vc.va_t * 3.4f) +
                         0.15f * fast_cos(5.0f * ang - vc.va_t * 2.4f);
      const float len = (10.0f + 30.0f * syl * harm) * w_speak;
      const float r0 = 20.0f * s, r1 = (20.0f + len) * s;
      const UiColor bar_c = scale_color(lerp_color(c_aqua, c_ice, harm * syl), w_speak);
      fast_thick_line_add(it, cx + static_cast<int>(r0 * ux), cy + static_cast<int>(r0 * uy),
                          cx + static_cast<int>(r1 * ux), cy + static_cast<int>(r1 * uy), bar_c);

      const bool is_major = (i % 3 == 0);
      const float r_root_in = 18.5f * s;
      const float r_root_out = std::fmin(r1, (22.5f + (is_major ? 4.2f * syl : 1.5f * syl)) * s);
      const UiColor root_c = scale_color(lerp_color(c_red_sig, c_red_ember, is_major ? (0.65f + 0.35f * syl) : 0.45f),
                                         w_speak * (is_major ? 0.92f : 0.55f) * kRedK);
      fast_thick_line_add(it, cx + static_cast<int>(r_root_in * ux), cy + static_cast<int>(r_root_in * uy),
                          cx + static_cast<int>(r_root_out * ux), cy + static_cast<int>(r_root_out * uy), root_c);
    }
  }
}

// ==============================================================================
// Profile 8: "Bloom" (Nocturnal Bioluminescent Coral-Rose Blossom)
// ==============================================================================
void render_va_bloom(Rgb565Surface &it, const VaRenderCtx &vc) {
  const int cx = vc.cx, cy = vc.cy;
  const float min_dim = static_cast<float>(SCREEN_MIN_DIM);
  const float s = vc.va_scale;
  const float t = vc.va_t;

  const UiColor c_aura(62, 12, 24), c_garnet(118, 22, 42), c_coral(214, 52, 70);
  const UiColor c_blush(252, 126, 114), c_vein(255, 204, 184), c_pearl(255, 244, 236);

  // Cascading 3-tier Speaking swells (~120 ms inter-whorl phase delay)
  const float v_inner = voice_at_radius(t, 0.00f);
  const float v_mid = voice_at_radius(t, 0.22f);
  const float v_outer = voice_at_radius(t, 0.44f);
  const float breath = fast_sin(t * 2.4f);

  // 1. Subsurface Deep Wine-Garnet Velvet Aura (Bayer4 dithered scanlines)
  {
    const int aura_r = static_cast<int>(min_dim * (0.34f + 0.06f * vc.smooth_vad + 0.05f * vc.smooth_speak * v_outer));
    const float gain = 0.85f + 0.35f * vc.smooth_vad + 0.35f * vc.smooth_speak;
    const UiColor base_a = scale_color(c_aura, gain);
    const int y0 = std::max(clip_y0(), cy - aura_r);
    const int y1 = std::min(clip_y1(), cy + aura_r);
    const float inv_r2 = 1.0f / static_cast<float>(std::max(1, aura_r * aura_r));
    uint16_t *const fb = active_frame_buf16();
    for (int py = y0; py <= y1; ++py) {
      const int dy = py - cy;
      const int hw = chord_half_span_int(aura_r, dy);
      const int x0 = std::max(0, cx - hw);
      const int x1 = std::min(SCREEN_W - 1, cx + hw);
      const int dy2 = dy * dy;
      const uint8_t *b_row = kBayer4[py & 3];
      for (int px = x0; px <= x1; ++px) {
        const int dx = px - cx;
        const float u2 = static_cast<float>(dx * dx + dy2) * inv_r2;
        if (u2 >= 1.0f) continue;
        const float fall = (1.0f - u2) * (1.0f - u2);
        const uint32_t r88 = static_cast<uint32_t>(static_cast<float>(base_a.r) * fall * 256.0f);
        const uint32_t g88 = static_cast<uint32_t>(static_cast<float>(base_a.g) * fall * 256.0f);
        const uint32_t b88 = static_cast<uint32_t>(static_cast<float>(base_a.b) * fall * 256.0f);
        if (fb != nullptr) {
          uint32_t mr = r88, mg = g88, mb = b88;
          map_panel_color_q88(mr, mg, mb);
          fb[static_cast<size_t>(py) * SCREEN_W + static_cast<size_t>(px)] =
              encode_hw_rgb565_raw(dither_rgb565(mr, mg, mb, b_row[px & 3]));
        } else {
          fast_pixel(it, px, py, scale_color(base_a, fall));
        }
      }
    }
  }

  // 2. Three Interleaved Concentric Petal Whorls (5 + 5 + 5 = 15 sculpted gradient petals)
  struct WhorlSpec {
    float offset;
    float len;
    float width;
    float rot;
    UiColor c_base;
    UiColor c_tip;
    float alpha;
    float v_tier;
  };
  const WhorlSpec whorls[3] = {
      {
          0.0f,
          min_dim * (0.33f + 0.020f * breath * vc.w_listen + 0.078f * vc.smooth_vad - 0.065f * vc.smooth_think +
                     (0.045f + 0.055f * v_outer) * vc.smooth_speak),
          min_dim * 0.135f,
          t * (0.08f + 0.58f * vc.smooth_think),
          c_garnet,
          c_coral,
          0.90f,
          v_outer,
      },
      {
          2.0f * PI_F / 10.0f,
          min_dim * (0.26f + 0.018f * breath * vc.w_listen + 0.064f * vc.smooth_vad - 0.048f * vc.smooth_think +
                     (0.040f + 0.055f * v_mid) * vc.smooth_speak),
          min_dim * 0.115f,
          -t * (0.10f + 0.72f * vc.smooth_think),
          c_coral,
          c_blush,
          0.84f,
          v_mid,
      },
      {
          2.0f * PI_F / 20.0f,
          min_dim * (0.18f + 0.015f * breath * vc.w_listen + 0.045f * vc.smooth_vad - 0.032f * vc.smooth_think +
                     (0.035f + 0.048f * v_inner) * vc.smooth_speak),
          min_dim * 0.088f,
          t * (0.12f + 0.85f * vc.smooth_think),
          c_blush,
          c_vein,
          0.88f,
          v_inner,
      },
  };

  // Precomputed petal width profile sin(pi * (k/7)^0.72) for 7 slices
  static constexpr float kPetalHalfW[8] = {
      0.0f, 0.701f, 0.959f, 0.999f, 0.892f, 0.674f, 0.371f, 0.0f,
  };
  const float fib_phase = std::fmod(t * 0.85f, 1.0f);

  for (int wi = 0; wi < 3; ++wi) {
    const WhorlSpec &wh = whorls[wi];
    for (int p = 0; p < 5; ++p) {
      const float ang = wh.offset + wh.rot + static_cast<float>(p) * (2.0f * PI_F / 5.0f);
      float uy = 0.0f, ux = 1.0f;
      fast_sincos(ang, uy, ux);
      const float tx = -uy, ty = ux;

      float think_wave = 0.0f;
      if (vc.smooth_think > 0.04f) {
        const float p_norm = std::fmod(static_cast<float>(p) + static_cast<float>(wi) * 0.32f, 5.0f) * 0.2f;
        float d = std::fabs(p_norm - fib_phase);
        d = std::fmin(d, 1.0f - d);
        think_wave = std::exp(-(d * d) * (1.0f / (0.17f * 0.17f))) * vc.smooth_think;
      }

      const float p_len = wh.len * (1.0f + 0.12f * think_wave);
      const float p_wid = wh.width * (1.0f - 0.18f * vc.smooth_think + 0.10f * vc.smooth_vad);
      const UiColor lit_tip = lerp_color(
          wh.c_tip, c_pearl,
          std::clamp(0.18f * vc.smooth_vad + 0.55f * think_wave + 0.25f * vc.smooth_speak * wh.v_tier, 0.0f, 0.85f));
      const UiColor rim_col = scale_color(lit_tip, 0.42f + 0.32f * vc.smooth_vad + 0.35f * think_wave);

      // 7-slice tapered petal gradient rasterization via fast_filled_triangle
      int prev_lx = cx, prev_ly = cy, prev_rx = cx, prev_ry = cy;
      for (int sl = 1; sl <= 7; ++sl) {
        const float sf = static_cast<float>(sl) * (1.0f / 7.0f);
        const float hw = p_wid * 0.5f * kPetalHalfW[sl];
        const float bx = static_cast<float>(cx) + ux * (p_len * sf);
        const float by = static_cast<float>(cy) + uy * (p_len * sf);
        const int cur_lx = static_cast<int>(bx + tx * hw);
        const int cur_ly = static_cast<int>(by + ty * hw);
        const int cur_rx = static_cast<int>(bx - tx * hw);
        const int cur_ry = static_cast<int>(by - ty * hw);

        const float grad_u = (static_cast<float>(sl) - 0.5f) * (1.0f / 7.0f);
        const UiColor slice_c = scale_color(lerp_color(wh.c_base, lit_tip, grad_u), wh.alpha);
        if (sl == 1) {
          fast_filled_triangle(it, cx, cy, cur_lx, cur_ly, cur_rx, cur_ry, slice_c);
        } else if (sl == 7) {
          fast_filled_triangle(it, prev_lx, prev_ly, prev_rx, prev_ry, cur_lx, cur_ly, slice_c);
        } else {
          fast_filled_triangle(it, prev_lx, prev_ly, cur_lx, cur_ly, cur_rx, cur_ry, slice_c);
          fast_filled_triangle(it, prev_lx, prev_ly, cur_rx, cur_ry, prev_rx, prev_ry, slice_c);
        }
        fast_line(it, prev_lx, prev_ly, cur_lx, cur_ly, rim_col);
        fast_line(it, prev_rx, prev_ry, cur_rx, cur_ry, rim_col);
        prev_lx = cur_lx;
        prev_ly = cur_ly;
        prev_rx = cur_rx;
        prev_ry = cur_ry;
      }

      // Glowing backlit midrib vein (additive)
      const float vein_a = std::clamp(0.26f + 0.48f * vc.smooth_vad + 0.52f * think_wave + 0.32f * vc.smooth_speak * wh.v_tier, 0.0f, 1.0f);
      const float v_r0 = min_dim * 0.04f;
      const float v_rm = p_len * 0.52f;
      const float v_r1 = p_len * 0.86f;
      const int vx0 = cx + static_cast<int>(ux * v_r0), vy0 = cy + static_cast<int>(uy * v_r0);
      const int vxm = cx + static_cast<int>(ux * v_rm), vym = cy + static_cast<int>(uy * v_rm);
      const int vx1 = cx + static_cast<int>(ux * v_r1), vy1 = cy + static_cast<int>(uy * v_r1);
      fast_thick_line_add(it, vx0, vy0, vxm, vym, scale_color(c_pearl, vein_a * 0.82f));
      fast_line_add(it, vxm, vym, vx1, vy1, scale_color(c_vein, vein_a * 0.55f));
    }
  }

  // 3. Bioluminescent Pearl Pistil Heart + 5 Stamen Tips
  const float heart_r = min_dim * (0.062f + 0.012f * vc.smooth_vad + 0.015f * vc.smooth_speak * v_inner);
  fast_filled_circle_add(it, cx, cy, std::max(4, static_cast<int>(heart_r * 1.4f)), scale_color(c_vein, 0.72f));
  fast_filled_circle(it, cx, cy, std::max(3, static_cast<int>(heart_r * 0.78f)), c_pearl);
  for (int st_i = 0; st_i < 5; ++st_i) {
    float ss = 0.0f, sc = 1.0f;
    fast_sincos(static_cast<float>(st_i) * (2.0f * PI_F / 5.0f) + t * 0.25f, ss, sc);
    const float sr = heart_r * 0.92f;
    fast_filled_circle_add(it, cx + static_cast<int>(sc * sr), cy + static_cast<int>(ss * sr),
                           std::max(1, vc.va_px(2)), scale_color(c_pearl, 0.82f));
  }

  // 4. Speaking: 10 Drifting Bioluminescent Pearl-Coral Pollen Motes
  if (vc.smooth_speak > 0.04f) {
    for (int m = 0; m < 10; ++m) {
      const float mp = std::fmod(t * (0.20f + static_cast<float>(m % 3) * 0.04f) + static_cast<float>(m) * 0.10f, 1.0f);
      const float mr = min_dim * (0.14f + mp * 0.30f);
      const float ang = static_cast<float>(m) * 2.3999f + t * 0.22f + mp * 0.8f;
      float ms = 0.0f, mc = 1.0f;
      fast_sincos(ang, ms, mc);
      const int mx = cx + static_cast<int>(mc * mr);
      const int my = cy + static_cast<int>(ms * mr);
      const float ma = fast_sin(mp * PI_F) * vc.smooth_speak;
      const int halo_m = std::max(2, static_cast<int>((4.2f + 2.8f * (1.0f - mp)) * s));
      const int core_m = std::max(1, static_cast<int>((1.8f + 1.1f * (1.0f - mp)) * s));
      fast_filled_circle_add(it, mx, my, halo_m, scale_color(c_blush, ma * 0.45f));
      fast_filled_circle_add(it, mx, my, core_m, scale_color(c_pearl, ma * 0.92f));
    }
  }
}

// ==============================================================================
// Profile 0: "Nebula" (Team 1 Informed Refinement · Organic Harmonic Ripples)
// ==============================================================================
void render_va_nebula_t1(Rgb565Surface &it, const VaRenderCtx &vc) {
  const int cx = vc.cx, cy = vc.cy;
  const float s = vc.va_scale;
  const float t = vc.va_t;
  const float v_core = voice_at_radius(t, 0.0f);

  const UiColor c_cyan(0, 229, 255), c_azure(28, 110, 225);
  const UiColor c_purple(124, 42, 208), c_amethyst(168, 72, 242);
  const UiColor c_magenta(255, 45, 155), c_pink_hi(255, 130, 205), c_pink_spec(255, 185, 232);

  auto draw_ribbon_60 = [&](float base_r, float a2, float a3, float a5,
                            float ph2, float ph3, float ph5,
                            float rx, float ry, float rz,
                            UiColor col_core, UiColor col_aura, float alpha, bool additive_core) {
    if (alpha <= 0.03f) return;
    const Mat3 rot = Mat3::from_euler(rx, ry, rz);
    ProjectedPoint pts[60];
    float zs[60];
    for (int i = 0; i < 60; ++i) {
      const float ang = static_cast<float>(i) * (2.0f * PI_F / 60.0f);
      const float r = base_r + a2 * fast_sin(2.0f * ang + ph2) + a3 * fast_cos(3.0f * ang + ph3);
      const float z_l = a5 * fast_sin(5.0f * ang + ph5) * 3.1f;
      const Vec3 v = rot.transform({r * DIAL_SIN[i], -r * DIAL_COS[i], z_l});
      pts[i] = va_project_3d(v, cx, cy, s);
      zs[i] = v.z;
    }
    const float inv_r_norm = 1.0f / (base_r + 20.0f);
    for (int i = 0; i < 60; ++i) {
      const int j = (i + 1) % 60;
      const float dk = std::clamp(0.92f - (0.5f * (zs[i] + zs[j]) * inv_r_norm) * 0.26f, 0.58f, 1.0f);
      const UiColor c_h = scale_color(col_aura, dk * 0.58f * alpha);
      const UiColor c_c = scale_color(col_core, dk * 0.92f * alpha);
      if (additive_core) {
        fast_thick_line_add(it, pts[i].x, pts[i].y, pts[j].x, pts[j].y, c_h);
        fast_line_add(it, pts[i].x, pts[i].y, pts[j].x, pts[j].y, c_c);
      } else {
        draw_glow_line(it, pts[i].x, pts[i].y, pts[j].x, pts[j].y, c_c, c_h);
      }
    }
  };

  // 1. SPEAKING LAYER: 4 Pre-Seeded Undulating 60-Seg Harmonic Wave-Rings + 5 Contiguous Strands
  float active_wave_r[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  float active_wave_a[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  if (vc.smooth_speak > 0.03f) {
    const uint32_t elapsed = (vc.now_ms >= vc.speak_start_ms) ? (vc.now_ms - vc.speak_start_ms) : 0U;
    constexpr uint32_t kCycleMs = 2080U;
    static constexpr float kStrandOff[5] = {-3.2f, -1.8f, -0.6f, 0.0f, 1.1f};
    static constexpr float kStrandAlpha[5] = {0.16f, 0.36f, 0.62f, 0.92f, 0.58f};

    float rads[60];
    float lobes[60];
    for (int wave = 0; wave < 4; ++wave) {
      const uint32_t age = elapsed + 125U + static_cast<uint32_t>(3 - wave) * 520U;
      const float p = static_cast<float>(age % kCycleMs) * (1.0f / static_cast<float>(kCycleMs));
      const float u = 1.0f - std::pow(1.0f - p, 1.55f);
      const float v_rad = voice_at_radius(t, u);
      const float r_base = (32.0f + 186.0f * u) * s;
      const float birth = std::fmin(1.0f, p * 10.0f);
      active_wave_r[wave] = r_base;
      active_wave_a[wave] = vc.smooth_speak * birth * std::pow(1.0f - p, 1.25f);

      const float dir = (wave & 1) ? -1.0f : 1.0f;
      const float ph2 = t * 0.72f * dir + static_cast<float>(wave) * 1.57f;
      const float ph3 = t * 0.95f * -dir + static_cast<float>(wave) * 2.11f;
      const float ph5 = t * 1.12f * dir + static_cast<float>(wave) * 0.83f;
      const float ox = fast_sin(t * 0.65f + static_cast<float>(wave) * 1.9f) * (2.6f + 1.8f * u) * s;
      const float oy = fast_cos(t * 0.55f + static_cast<float>(wave) * 2.4f) * (2.6f + 1.8f * u) * s;

      const float def_sc = (0.28f + 0.72f * u) * (0.70f + 0.35f * v_rad) * s;
      const float a2 = 5.4f * def_sc, a3 = 3.8f * def_sc, a5 = 2.1f * def_sc;
      const float wave_a = birth * std::pow(1.0f - p, 1.35f) * (0.58f + 0.42f * v_rad) * vc.smooth_speak;
      if (wave_a <= 0.02f) continue;

      const float width_k = (0.95f + 1.45f * u * (1.1f - 0.25f * u)) * (0.85f + 0.25f * v_rad) * s;
      const float inv_a_sum = 1.0f / std::fmax(1.0f, a2 + a3 + a5);
      for (int i = 0; i < 60; ++i) {
        const float ang = static_cast<float>(i) * (2.0f * PI_F / 60.0f);
        const float d_lobe = a2 * fast_sin(2.0f * ang + ph2) + a3 * fast_cos(3.0f * ang - ph3) + a5 * fast_sin(5.0f * ang + ph5);
        rads[i] = r_base + d_lobe;
        lobes[i] = std::clamp(0.5f + d_lobe * inv_a_sum, 0.0f, 1.0f);
      }

      for (int si = 0; si < 5; ++si) {
        const bool is_crest = (si >= 3);
        const float d_off = kStrandOff[si] * width_k;
        const float s_alpha = wave_a * kStrandAlpha[si];
        for (int i = 0; i < 60; ++i) {
          const int j = (i + 1) % 60;
          const float r0 = std::fmax(16.0f * s, rads[i] + d_off);
          const float r1 = std::fmax(16.0f * s, rads[j] + d_off);
          if (r0 > 228.0f * s && r1 > 228.0f * s) continue;
          const int x0 = cx + static_cast<int>(ox + r0 * DIAL_SIN[i]);
          const int y0 = cy + static_cast<int>(oy - r0 * DIAL_COS[i]);
          const int x1 = cx + static_cast<int>(ox + r1 * DIAL_SIN[j]);
          const int y1 = cy + static_cast<int>(oy - r1 * DIAL_COS[j]);

          const float hue_t = static_cast<float>(wave) * 0.23f + p * 0.30f + t * 0.14f + static_cast<float>(i) * (0.55f / 60.0f);
          UiColor col = get_va_radiation_color(false, hue_t);
          if (is_crest) {
            col = lerp_color(col, (lobes[i] > 0.55f) ? c_pink_spec : c_cyan, (si == 3 ? 0.38f : 0.24f) * (1.0f - p * 0.35f));
          }
          const UiColor sc = scale_color(col, s_alpha * (0.78f + 0.22f * lobes[i]));
          if (is_crest) {
            fast_thick_line_add(it, x0, y0, x1, y1, sc);
          } else {
            fast_line_add(it, x0, y0, x1, y1, sc);
            if (u > 0.25f) fast_line_add(it, x0, y0 + 1, x1, y1 + 1, scale_color(sc, 0.52f));
          }
        }
      }
    }

    // 12 Wave-Lit Starlight Micro-Embers
    for (int m = 0; m < 12; ++m) {
      const float seed = static_cast<float>(m) * 2.399963f;
      const float m_prog = std::fmod(t * (0.14f + static_cast<float>(m % 3) * 0.03f) + static_cast<float>(m) * 0.083f, 1.0f);
      const float mr = (38.0f + 168.0f * m_prog) * s;
      const float ang = seed + t * (0.18f + static_cast<float>(m % 4) * 0.04f) * ((m & 1) ? 1.0f : -1.0f) + m_prog * 0.9f;
      float ms = 0.0f, mc = 1.0f;
      fast_sincos(ang, ms, mc);
      const int mx = cx + static_cast<int>(mc * mr);
      const int my = cy + static_cast<int>(ms * mr);
      float flare = 0.0f;
      for (int k = 0; k < 4; ++k) {
        const float dist = std::fabs(mr - active_wave_r[k]);
        if (dist < 16.0f * s) {
          flare = std::fmax(flare, (1.0f - dist / (16.0f * s)) * active_wave_a[k]);
        }
      }
      const float alpha = fast_sin(m_prog * PI_F) * vc.smooth_speak * (0.28f + 0.65f * flare);
      const UiColor col = (m % 3 == 0) ? c_cyan : ((m % 3 == 1) ? c_pink_spec : c_amethyst);
      fast_filled_circle_add(it, mx, my, std::max(1, static_cast<int>((1.3f + 1.4f * flare) * s)), scale_color(col, alpha));
    }

    // 2 Compact Living Inner 3D Silk Collar Ribbons
    const float collar_r = 37.0f + 6.5f * v_core;
    draw_ribbon_60(collar_r + 4.0f, 3.2f, 2.2f, 1.8f, t * 1.4f, -t * 1.1f, t * 1.7f,
                   0.42f * fast_sin(t * 0.8f), 0.38f * fast_cos(t * 0.7f), t * 0.45f,
                   c_pink_hi, c_amethyst, 0.72f * vc.smooth_speak, true);
    draw_ribbon_60(collar_r, -2.8f, 2.5f, -1.6f, -t * 1.2f + 1.4f, t * 1.3f, -t * 1.4f,
                   -0.38f * fast_cos(t * 0.75f), 0.44f * fast_sin(t * 0.85f), -t * 0.40f,
                   c_cyan, c_azure, 0.66f * vc.smooth_speak, true);
  }

  // 2. LISTENING + THINKING SILK RIBBONS (Continuous-Phase Smooth Cross-Morph)
  const float silk_w = std::clamp(vc.w_listen + vc.smooth_think, 0.0f, 1.0f);
  if (silk_w > 0.03f) {
    const float breath = fast_sin(t * PI_F);
    const float base_r = va_lerp(82.0f + 5.0f * breath + 18.0f * vc.smooth_vad, 66.0f + 3.0f * fast_sin(t * 9.5f), vc.smooth_think);
    const float a2 = va_lerp(5.5f + 10.0f * vc.smooth_vad, 5.8f, vc.smooth_think);
    const float a3 = va_lerp(4.2f + 8.0f * vc.smooth_vad, 5.2f, vc.smooth_think);
    const float a5 = va_lerp(2.8f + 5.5f * vc.smooth_vad, 3.3f, vc.smooth_think);
    const float spd = va_lerp(1.0f, 1.9f, vc.smooth_think);

    draw_ribbon_60(base_r + 5.0f, a2, a3, a5, t * 1.6f * spd, t * 1.2f * spd + 1.0f, t * 1.4f * spd + 2.0f,
                   0.52f * fast_sin(t * 0.72f * spd), 0.45f * fast_cos(t * 0.62f * spd), t * 0.35f * spd,
                   c_amethyst, c_purple, silk_w, false);
    draw_ribbon_60(base_r, -a2, a3 * 0.9f, -a5, t * 1.5f * spd + 1.6f, t * 2.1f * spd, t * 1.3f * spd + 0.8f,
                   -0.52f * fast_cos(t * 0.68f * spd), 0.48f * fast_sin(t * 0.82f * spd), -t * 0.30f * spd,
                   c_pink_hi, c_magenta, silk_w, false);
    draw_ribbon_60(base_r - 4.0f, a2 * 0.8f, -a3, a5, t * 1.7f * spd + 3.1f, t * 1.4f * spd + 1.1f, t * 1.8f * spd,
                   0.40f * fast_cos(t * 0.85f * spd), -0.44f * fast_sin(t * 0.68f * spd), t * 0.38f * spd,
                   c_cyan, c_azure, silk_w, true);
    if (vc.w_listen > 0.05f) {
      draw_ribbon_60(base_r - 8.0f, a2 * 0.45f, a3 * 0.45f, a5 * 0.5f, t * 1.4f + 4.8f, t * 1.1f + 2.5f, t * 1.6f,
                     0.26f * fast_sin(t * 0.95f), 0.26f * fast_cos(t * 0.95f), -t * 0.22f,
                     c_pink_spec, c_magenta, vc.w_listen * 0.9f, true);
      // 8 Ambient Listening Dust Motes gently drawn inward on VAD
      for (int m = 0; m < 8; ++m) {
        const float ang = static_cast<float>(m) * (2.0f * PI_F / 8.0f) + t * 0.22f * ((m & 1) ? 1.0f : -1.0f);
        const float pull = 1.0f - 0.34f * vc.smooth_vad;
        const float mr = (128.0f + 38.0f * fast_sin(t * 0.8f + static_cast<float>(m) * 1.7f)) * pull * s;
        float ms = 0.0f, mc = 1.0f;
        fast_sincos(ang, ms, mc);
        fast_filled_circle_add(it, cx + static_cast<int>(mc * mr), cy + static_cast<int>(ms * mr),
                               std::max(1, static_cast<int>((1.4f + 0.8f * vc.smooth_vad) * s)),
                               scale_color((m & 1) ? c_cyan : c_pink_spec, (0.28f + 0.45f * vc.smooth_vad) * vc.w_listen));
      }
    }
  }

  // 3. THINKING TRUE 3D ORBITAL GUIDE TRACKS + COMETS (+ Outward Comet-Burst Exit!)
  const float comet_w = std::fmax(vc.smooth_think, vc.think_exit_hold * 0.85f);
  if (comet_w > 0.03f) {
    const float expand_out = (1.0f - vc.smooth_think) * 85.0f;
    const Mat3 rot_cw = Mat3::from_euler(0.36f * fast_sin(t * 0.9f), 0.32f * fast_cos(t * 0.8f), 0.0f);
    const Mat3 rot_ccw = Mat3::from_euler(-0.34f * fast_cos(t * 0.85f), 0.36f * fast_sin(t * 0.95f), 0.0f);

    auto draw_track_3d = [&](float rad, const Mat3 &rot, UiColor col, float alpha) {
      if (alpha <= 0.02f) return;
      const UiColor sc = scale_color(col, alpha);
      ProjectedPoint prev{}, first{};
      for (int i = 0; i < 60; i += 2) {
        const ProjectedPoint p = va_project_3d(rot.transform({rad * DIAL_SIN[i], -rad * DIAL_COS[i], 0.0f}), cx, cy, s);
        if (i == 0) first = p;
        else fast_line(it, prev.x, prev.y, p.x, p.y, sc);
        prev = p;
      }
      fast_line(it, prev.x, prev.y, first.x, first.y, sc);
    };
    draw_track_3d(74.0f + expand_out * 0.5f, rot_cw, UiColor(58, 42, 118), 0.48f * vc.smooth_think);
    draw_track_3d(118.0f + expand_out * 0.6f, rot_ccw, UiColor(76, 36, 110), 0.42f * vc.smooth_think);

    const float spin_cw = t * 5.2f;
    auto draw_comet_3d = [&](float ang, float step, float rad, const Mat3 &rot,
                             UiColor c_head, UiColor c_spec, float cr, float hr) {
      for (int tail = 5; tail >= 0; --tail) {
        float ts = 0.0f, tc = 1.0f;
        fast_sincos(ang + static_cast<float>(tail) * step, ts, tc);
        const Vec3 v = rot.transform({rad * tc, rad * ts, 0.0f});
        const ProjectedPoint p = va_project_3d(v, cx, cy, s);
        const float zk = std::clamp(1.0f - v.z * (1.0f / 260.0f), 0.55f, 1.25f);
        if (tail == 0) {
          const int cs = std::max(2, static_cast<int>(cr * s * zk));
          const UiColor cc = scale_color(c_head, 0.82f * comet_w * zk);
          fast_line_add(it, p.x - cs, p.y, p.x + cs, p.y, cc);
          fast_line_add(it, p.x, p.y - cs, p.x, p.y + cs, cc);
          fast_filled_circle_add(it, p.x, p.y, std::max(2, static_cast<int>(hr * s * zk)), scale_color(c_head, comet_w));
          fast_filled_circle(it, p.x, p.y, std::max(1, static_cast<int>(hr * 0.45f * s * zk)), scale_color(c_spec, comet_w));
        } else {
          const float tf = static_cast<float>(6 - tail) * (1.0f / 6.0f);
          fast_filled_circle_add(it, p.x, p.y, std::max(1, static_cast<int>(hr * tf * 0.72f * s)),
                                 scale_color(c_head, tf * tf * 0.72f * comet_w * zk));
        }
      }
    };
    for (int i = 0; i < 4; ++i) {
      draw_comet_3d(spin_cw + static_cast<float>(i) * (PI_F * 0.5f), -0.11f, 74.0f + expand_out, rot_cw, c_cyan, c_pink_spec, 5.5f, 3.2f);
      draw_comet_3d(-spin_cw + (PI_F * 0.25f) + static_cast<float>(i) * (PI_F * 0.5f), 0.11f, 118.0f + expand_out, rot_ccw, c_magenta, c_pink_hi, 6.5f, 3.8f);
    }
  }

  // 4. CAUSTIC-LIT PURPLE ORB + SMOOTH INTEGRATED HALO (Bayer4 Dithered Scanline Pass)
  {
    const float breath = fast_sin(t * PI_F);
    const float energy = std::clamp(vc.smooth_vad * 0.8f + vc.smooth_think * 0.75f + vc.smooth_speak * v_core, 0.0f, 1.0f);
    const float core_rf = (25.0f + 3.5f * breath * vc.w_listen + 6.5f * vc.smooth_vad + 4.5f * vc.smooth_speak * v_core) * s;
    const float halo_rf = core_rf + 17.0f * s;
    const int halo_ri = std::max(4, static_cast<int>(std::ceil(halo_rf)));
    const float core_r2 = std::fmax(1.0f, core_rf * core_rf);
    const float inv_core_r = 1.0f / std::fmax(1.0f, core_rf);
    const float inv_halo_span = 1.0f / std::fmax(1.0f, halo_rf - core_rf);

    // Lissajous-drifting internal plasma caustic hotspot
    const float hx = fast_sin(t * 1.15f) * core_rf * 0.24f;
    const float hy = fast_cos(t * 0.88f) * core_rf * 0.24f;

    const UiColor c_hot = lerp_color(c_pink_hi, c_pink_spec, 0.35f + 0.55f * energy);
    const UiColor c_mid = lerp_color(c_amethyst, c_magenta, 0.45f + 0.40f * energy);
    const UiColor c_edge(52, 16, 108);
    const UiColor c_halo_col = lerp_color(c_purple, c_magenta, energy * 0.55f);

    const int y0 = std::max(clip_y0(), cy - halo_ri);
    const int y1 = std::min(clip_y1(), cy + halo_ri);
    uint16_t *const fb = active_frame_buf16();

    for (int py = y0; py <= y1; ++py) {
      const int dy = py - cy;
      const int hw = chord_half_span_int(halo_ri, dy);
      const int x0 = std::max(0, cx - hw);
      const int x1 = std::min(SCREEN_W - 1, cx + hw);
      const float dyf = static_cast<float>(dy);
      const float dy2 = dyf * dyf;
      const float chy = dyf - hy;
      const float chy2 = chy * chy;
      const uint8_t *b_row = kBayer4[py & 3];

      for (int px = x0; px <= x1; ++px) {
        const float dxf = static_cast<float>(px - cx);
        const float d2 = dxf * dxf + dy2;
        if (d2 <= core_r2) {
          const float chx = dxf - hx;
          const float cu = std::clamp(std::sqrt(chx * chx + chy2) * inv_core_r, 0.0f, 1.0f);
          const UiColor oc = (cu < 0.45f)
                                 ? lerp_color(c_hot, c_mid, cu * (1.0f / 0.45f))
                                 : ((cu < 0.85f) ? lerp_color(c_mid, c_purple, (cu - 0.45f) * (1.0f / 0.40f))
                                                 : lerp_color(c_purple, c_edge, (cu - 0.85f) * (1.0f / 0.15f)));
          if (fb != nullptr) {
            uint32_t r88 = static_cast<uint32_t>(oc.r) << 8;
            uint32_t g88 = static_cast<uint32_t>(oc.g) << 8;
            uint32_t b88 = static_cast<uint32_t>(oc.b) << 8;
            map_panel_color_q88(r88, g88, b88);
            fb[static_cast<size_t>(py) * SCREEN_W + static_cast<size_t>(px)] =
                encode_hw_rgb565_raw(dither_rgb565(r88, g88, b88, b_row[px & 3]));
          } else {
            fast_pixel(it, px, py, oc);
          }
        } else {
          const float dist = std::sqrt(d2);
          if (dist >= halo_rf) continue;
          const float hu = (dist - core_rf) * inv_halo_span;
          const float fall = (1.0f - hu) * (1.0f - hu) * 0.70f;
          if (fall > 0.02f) {
            fast_pixel_add(it, px, py, scale_color(c_halo_col, fall));
          }
        }
      }
    }
  }
}

}  // namespace

void render_voice_assistant_overlay(Rgb565Surface &it, const SystemTakeoverState &st) {
  const uint32_t now_ms = st.now_ms;
  const bool is_speaking = st.va_tts_received || st.va_status_text == "Responding...";
  const bool is_thinking = !is_speaking && st.va_status_text == "Thinking...";
  const bool va_vad_active = st.va_vad_active;
  const UiStrView profile_opt = st.va_visual_profile_opt;

  frame_hits().add_rect(0, 0, SCREEN_W, SCREEN_H, WidgetId::VA_CANCEL_BTN, kHitTap | kHitFocusSlot);

  static float smooth_vad = 0.0f;
  static float smooth_think = 0.0f;
  static float smooth_speak = 0.0f;
  static float think_exit_hold = 0.0f;
  static float va_t = 0.0f;
  static float syl_smooth = 0.35f;
  static uint32_t speak_start_ms = 0U;
  static uint32_t last_va_frame_ms = 0U;
  static bool prev_speaking = false;
  static bool prev_thinking = false;

  // Reset only on genuine session gap (>350 ms), preserving smooth Thinking->Listening/Speaking cross-morphs.
  const bool gap_reset = (last_va_frame_ms == 0U || now_ms < last_va_frame_ms || (now_ms - last_va_frame_ms) > 350U);
  if (gap_reset) {
    smooth_vad = 0.0f;
    smooth_think = 0.0f;
    smooth_speak = 0.0f;
    think_exit_hold = 0.0f;
    va_t = 0.0f;
    syl_smooth = 0.35f;
    speak_start_ms = 0U;
    prev_speaking = false;
    prev_thinking = false;
  }

  const uint32_t raw_dt_ms = (!gap_reset && now_ms >= last_va_frame_ms) ? (now_ms - last_va_frame_ms) : 60U;
  last_va_frame_ms = now_ms;
  if (is_speaking && !prev_speaking) speak_start_ms = now_ms;
  if (!is_thinking && prev_thinking) think_exit_hold = 1.0f;
  prev_speaking = is_speaking;
  prev_thinking = is_thinking;

  const float dt_sec = std::clamp(static_cast<float>(raw_dt_ms) * 0.001f, 0.005f, 0.140f);
  const float a_vad = 1.0f - std::exp(-dt_sec * (1.0f / 0.14f));
  const float a_stage = 1.0f - std::exp(-dt_sec * (1.0f / 0.24f));
  smooth_vad += ((va_vad_active ? 1.0f : 0.0f) - smooth_vad) * a_vad;
  smooth_think += ((is_thinking ? 1.0f : 0.0f) - smooth_think) * a_stage;
  smooth_speak += ((is_speaking ? 1.0f : 0.0f) - smooth_speak) * a_stage;
  think_exit_hold = std::fmax(0.0f, think_exit_hold - dt_sec * 1.9f);
  va_t += dt_sec;

  const float v_core = voice_at_radius(va_t, 0.0f);
  syl_smooth += (v_core - syl_smooth) * (1.0f - std::exp(-dt_sec * (1.0f / 0.16f)));

  VaRenderCtx vc{};
  vc.cx = st.cx;
  vc.cy = st.cy;
  vc.now_ms = now_ms;
  vc.speak_start_ms = speak_start_ms;
  vc.dt_sec = dt_sec;
  vc.va_t = va_t;
  vc.va_scale = static_cast<float>(SCREEN_MIN_DIM) / 466.0f;
  vc.smooth_vad = smooth_vad;
  vc.smooth_think = smooth_think;
  vc.smooth_speak = smooth_speak;
  vc.w_listen = std::clamp(1.0f - smooth_think - smooth_speak, 0.0f, 1.0f);
  vc.think_exit_hold = think_exit_hold;
  vc.syl_smooth = syl_smooth;
  vc.is_speaking = is_speaking;
  vc.is_thinking = is_thinking;
  vc.va_vad_active = va_vad_active;
  vc.gap_reset = gap_reset;
  vc.theme_primary = st.theme_primary;
  vc.col_white = st.col_white;
  vc.col_solaris_gold = st.col_solaris_gold;

  if (profile_opt == "Rings") {
    render_va_rings_classic(it, vc);
  } else if (profile_opt == "Reticle") {
    render_va_reticle(it, vc);
  } else if (profile_opt == "Filament") {
    render_va_filament(it, vc);
  } else if (profile_opt == "Mirage") {
    render_va_mirage(it, vc);
  } else if (profile_opt == "Ridge") {
    render_va_ridge(it, vc);
  } else if (profile_opt == "Rim Aura") {
    render_va_rim_aura(it, vc);
  } else if (profile_opt == "Aether") {
    render_va_aether(it, vc);
  } else if (profile_opt == "Solaris") {
    render_va_solaris(it, vc);
  } else if (profile_opt == "Bloom") {
    render_va_bloom(it, vc);
  } else {
    render_va_nebula_t1(it, vc);
  }
}

}  // namespace latter_ui
