#include "games_internal.h"
#include "ui_touch_engine.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace latter_ui {
using namespace latter_core;

#if LATTER_HAS_IMU
// ==============================================================================
// 3. Game 1: Marbles (IMU-Only — Pure 3D Motion Tilt)
// ==============================================================================
void render_game_marbles(Rgb565Surface &it, const UiFrameContext &ctx, GameArena &arena,
                         bool game_just_entered, float roll_delta, float pitch_delta,
                         bool &game_btn_pressed, int32_t &high_score_marbles) {
  const int cx = ctx.cx;
  const int cy = ctx.cy;
  const uint32_t now_ms = ctx.now_ms;
  auto &st = arena.marbles;
  auto *balls = st.balls;
  const auto &ly = layout();
  const bool is_round_table = ly.is_round;
  const GameExitGeom eg = compute_game_exit_geom(ctx.font_small);
  const int hud_y = game_hud_footer_y();

  const int table_side = std::max(6, dp_px(10));
  const int table_l = table_side;
  const int table_r = SCREEN_W - table_side;
  const int table_top = eg.y1 + dp_px(6);
  const int table_bot = hud_y - dp_px(20);
  const int table_w = std::max(160, table_r - table_l);
  const int table_h = std::max(160, table_bot - table_top);
  const int table_cr = is_round_table
      ? (SCREEN_MIN_DIM / 2 - table_side)
      : std::max(kRadiusCardPx(), (ly.spec.corner_r > table_side) ? (ly.spec.corner_r - table_side) : 0);
  const int hole_cx = cx;
  const int hole_cy = is_round_table ? cy : (table_top + table_bot) / 2;
  const float phys_scale = is_round_table
      ? std::max(0.25f, game_f(1.0f))
      : std::max(0.68f, static_cast<float>(std::min(table_w, table_h)) / 416.0f);

  auto spawn_wave_balls = [&](int w_idx) {
    static constexpr float RADII[5] = {20.0f, 18.0f, 16.0f, 14.0f, 12.0f};
    const float base_ang = static_cast<float>(w_idx - 1) * 0.65f;
    const float spawn_base = is_round_table
        ? game_f(112.0f)
        : (static_cast<float>(std::min(table_w, table_h)) * 0.30f);
    const float spawn_alt = 14.0f * phys_scale;
    for (int i = 0; i < 5; i++) {
      const float ang = base_ang + static_cast<float>(i) * 1.256637f;
      float s_a = 0.0f, c_a = 1.0f;
      fast_sincos(ang, s_a, c_a);
      const float dist = spawn_base + static_cast<float>(i & 1) * spawn_alt;
      balls[i] = {static_cast<float>(hole_cx) + c_a * dist,
                  static_cast<float>(hole_cy) + s_a * dist,
                  0.0f, 0.0f, RADII[i] * phys_scale, i, false, 0U, 0.0f, 0.0f};
    }
  };

  auto reset_full_game = [&]() {
    st.wave_num = 1;
    st.time_left_f = 45.0f;
    st.last_phys_ms = now_ms;
    st.last_sink_ms = 0U;
    st.wave_clear_ms = 0U;
    st.popup_ms = 0U;
    st.over_since_ms = 0U;
    st.combo_streak = 0;
    st.game_score = 0;
    st.round_over = false;
    st.is_new_high = false;
    for (int p = 0; p < 4; p++) st.peg_hit_ms[p] = 0U;
    spawn_wave_balls(1);
  };

  if (game_just_entered) {
    reset_full_game();
  }

  float dt = (st.last_phys_ms == 0U || now_ms < st.last_phys_ms)
                 ? 0.05f
                 : static_cast<float>(now_ms - st.last_phys_ms) * 0.001f;
  st.last_phys_ms = now_ms;
  dt = std::clamp(dt, 0.012f, 0.075f);

  const bool in_wave_pause = (st.wave_clear_ms > 0U && (now_ms - st.wave_clear_ms < 3000U));
  if (st.wave_clear_ms > 0U && (now_ms - st.wave_clear_ms >= 3000U)) {
    st.wave_clear_ms = 0U;
    spawn_wave_balls(st.wave_num);
  }

  if (!st.round_over && !in_wave_pause) {
    st.time_left_f -= dt;
    if (st.time_left_f <= 0.0f) {
      st.time_left_f = 0.0f;
      st.round_over = true;
      st.over_since_ms = now_ms;
      if (st.game_score > high_score_marbles) {
        high_score_marbles = st.game_score;
        st.is_new_high = true;
      }
      if (st.is_new_high) schedule_persisted_prefs_save(now_ms);
    }
  }
  int time_remaining = static_cast<int>(std::ceil(st.time_left_f));

  const int num_pegs = std::min(4, std::max(0, st.wave_num - 1));
  const float peg_ring_r = 56.0f * phys_scale;
  const float peg_r = 6.0f * phys_scale;
  const int top_wall_y = eg.y1 + dp_px(6);
  const int wall_y = is_round_table ? (hud_y - dp_px(22)) : table_bot;
  static constexpr float PEG_BASE_ANG[4] = {-1.5707963f, 1.5707963f, 3.1415926f, 0.0f};
  float peg_x[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  float peg_y[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  const float orbit_offset = (st.wave_num >= 5)
      ? (static_cast<float>(now_ms % 60000U) * 0.001f * 0.30f * static_cast<float>(std::min(4, st.wave_num - 4)))
      : 0.0f;
  for (int p = 0; p < num_pegs; p++) {
    float s_p = 0.0f, c_p = 1.0f;
    fast_sincos(PEG_BASE_ANG[p] + orbit_offset, s_p, c_p);
    peg_x[p] = static_cast<float>(hole_cx) + c_p * peg_ring_r;
    peg_y[p] = static_cast<float>(hole_cy) + s_p * peg_ring_r;
  }

  GameInputEvent qev{};
  while (game_input().pop(qev)) {
    if (qev.cmd == GameInputCmd::PLAY_AGAIN && st.round_over &&
        (now_ms - st.over_since_ms >= 400U)) {
      reset_full_game();
      game_imu_retare_flag() = true;
    }
  }

  if (game_btn_pressed) {
    game_btn_pressed = false;
    if (st.round_over) {
      if (now_ms - st.over_since_ms >= 400U) {
        reset_full_game();
        game_imu_retare_flag() = true;
      }
    } else {
      // Pure-motion level re-tare via physical Action Button
      game_imu_retare_flag() = true;
    }
  }

  const float friction = std::pow(0.975f, dt / 0.05f);
  const float bounce = 0.82f;
  const float arena_r = game_f(208.0f);
  const float hole_cap_r = 25.0f * phys_scale;
  const float hole_bevel_r = 48.0f * phys_scale;
  const float outer_lip_r = game_f(180.0f);

  const float grav_lim = 650.0f * phys_scale;
  const float ax = std::clamp(roll_delta * (34.0f * phys_scale), -grav_lim, grav_lim);
  const float ay = std::clamp(-pitch_delta * (34.0f * phys_scale), -grav_lim, grav_lim);

  int sunk_count = 0;
  if (!st.round_over) {
    for (int i = 0; i < 5; i++) {
      if (balls[i].sunk) {
        sunk_count++;
        continue;
      }

      const float dx = balls[i].x - static_cast<float>(hole_cx);
      const float dy = balls[i].y - static_cast<float>(hole_cy);
      const float dist_hole = std::sqrt(dx * dx + dy * dy);

      if (dist_hole < hole_cap_r) {
        balls[i].sunk = true;
        balls[i].sink_start_ms = now_ms;
        balls[i].sink_x = balls[i].x;
        balls[i].sink_y = balls[i].y;
        balls[i].vx = 0.0f;
        balls[i].vy = 0.0f;
        sunk_count++;

        if (st.last_sink_ms > 0U && (now_ms - st.last_sink_ms < 3500U)) {
          st.combo_streak = std::min(4, st.combo_streak + 1);
        } else {
          st.combo_streak = 1;
        }
        st.last_sink_ms = now_ms;
        const int pts = 200 + (st.combo_streak - 1) * 150;
        st.game_score += pts;
        if (st.game_score > high_score_marbles) {
          high_score_marbles = st.game_score;
          st.is_new_high = true;
          schedule_persisted_prefs_save(now_ms);
        }
        st.popup_pts = pts;
        st.popup_combo = st.combo_streak;
        st.popup_ms = now_ms;
        pending_game_sfx() = 6;
        continue;
      }

      if (dist_hole < hole_bevel_r && dist_hole >= hole_cap_r) {
        const float bevel_pull = (hole_bevel_r - dist_hole) * 12.5f;
        balls[i].vx -= (dx / dist_hole) * bevel_pull * dt;
        balls[i].vy -= (dy / dist_hole) * bevel_pull * dt;
      } else if (is_round_table && dist_hole > outer_lip_r) {
        const float rim_nudge = (dist_hole - outer_lip_r) * 1.15f;
        balls[i].vx -= (dx / dist_hole) * rim_nudge * dt;
        balls[i].vy -= (dy / dist_hole) * rim_nudge * dt;
      }

      const float inertia_scale = 0.92f + ((20.0f * phys_scale - balls[i].r) / phys_scale) * 0.02f;
      balls[i].vx = (balls[i].vx + ax * inertia_scale * dt) * friction;
      balls[i].vy = (balls[i].vy + ay * inertia_scale * dt) * friction;
      balls[i].x += balls[i].vx * dt;
      balls[i].y += balls[i].vy * dt;

      const float peg_kick = 38.0f * phys_scale;
      for (int p = 0; p < num_pegs; p++) {
        const float pdx = balls[i].x - peg_x[p];
        const float pdy = balls[i].y - peg_y[p];
        const float pdist2 = pdx * pdx + pdy * pdy;
        const float min_pdist = balls[i].r + peg_r;
        if (pdist2 < min_pdist * min_pdist && pdist2 > 0.0001f) {
          const float pdist = std::sqrt(pdist2);
          const float pnx = pdx / pdist;
          const float pny = pdy / pdist;
          balls[i].x = peg_x[p] + pnx * min_pdist;
          balls[i].y = peg_y[p] + pny * min_pdist;
          const float v_dot_n = balls[i].vx * pnx + balls[i].vy * pny;
          if (v_dot_n < 0.0f) {
            balls[i].vx -= 1.88f * v_dot_n * pnx;
            balls[i].vy -= 1.88f * v_dot_n * pny;
          }
          balls[i].vx += pnx * peg_kick;
          balls[i].vy += pny * peg_kick;
          if (now_ms - st.peg_hit_ms[p] > 180U) {
            st.game_score += 15;
            if (pending_game_sfx() == 0) pending_game_sfx() = 7;
          }
          st.peg_hit_ms[p] = now_ms;
        }
      }

      if (is_round_table) {
        const float min_top_y = static_cast<float>(top_wall_y) + balls[i].r;
        if (balls[i].y < min_top_y) {
          balls[i].y = min_top_y;
          if (balls[i].vy < 0.0f) balls[i].vy = -balls[i].vy * bounce;
        }
        const float max_bot_y = static_cast<float>(wall_y) - balls[i].r;
        if (balls[i].y > max_bot_y) {
          balls[i].y = max_bot_y;
          if (balls[i].vy > 0.0f) balls[i].vy = -balls[i].vy * bounce;
        }

        const float cur_dx = balls[i].x - static_cast<float>(hole_cx);
        const float cur_dy = balls[i].y - static_cast<float>(hole_cy);
        const float cur_dist = std::sqrt(cur_dx * cur_dx + cur_dy * cur_dy);
        const float max_dist = arena_r - balls[i].r;
        if (cur_dist > max_dist && cur_dist > 0.001f) {
          const float nx = cur_dx / cur_dist;
          const float ny = cur_dy / cur_dist;
          balls[i].x = static_cast<float>(hole_cx) + nx * max_dist;
          balls[i].y = static_cast<float>(hole_cy) + ny * max_dist;
          const float v_dot_n = balls[i].vx * nx + balls[i].vy * ny;
          if (v_dot_n > 0.0f) {
            balls[i].vx -= (1.0f + bounce) * v_dot_n * nx;
            balls[i].vy -= (1.0f + bounce) * v_dot_n * ny;
            const float scat = (((i + st.wave_num) & 1) != 0) ? 0.13f : -0.13f;
            float ss = 0.0f, cs = 1.0f;
            fast_sincos(scat, ss, cs);
            const float rvx = balls[i].vx * cs - balls[i].vy * ss;
            const float rvy = balls[i].vx * ss + balls[i].vy * cs;
            balls[i].vx = rvx;
            balls[i].vy = rvy;
          }
          const float tx_w = -ny;
          const float ty_w = nx;
          const float v_dot_t = balls[i].vx * tx_w + balls[i].vy * ty_w;
          balls[i].vx -= 0.07f * v_dot_t * tx_w;
          balls[i].vy -= 0.07f * v_dot_t * ty_w;
        }
      } else {
        // Rectangular-first full-court marble table + rounded-corner rail bounces
        const float min_x = static_cast<float>(table_l + 2) + balls[i].r;
        const float max_x = static_cast<float>(table_r - 2) - balls[i].r;
        const float min_y = static_cast<float>(table_top + 2) + balls[i].r;
        const float max_y = static_cast<float>(table_bot - 2) - balls[i].r;
        if (balls[i].x < min_x) {
          balls[i].x = min_x;
          if (balls[i].vx < 0.0f) balls[i].vx = -balls[i].vx * bounce;
        } else if (balls[i].x > max_x) {
          balls[i].x = max_x;
          if (balls[i].vx > 0.0f) balls[i].vx = -balls[i].vx * bounce;
        }
        if (balls[i].y < min_y) {
          balls[i].y = min_y;
          if (balls[i].vy < 0.0f) balls[i].vy = -balls[i].vy * bounce;
        } else if (balls[i].y > max_y) {
          balls[i].y = max_y;
          if (balls[i].vy > 0.0f) balls[i].vy = -balls[i].vy * bounce;
        }
        const float corner_arc_r = static_cast<float>(table_cr - 2) - balls[i].r;
        if (corner_arc_r > 2.0f) {
          const float in_l = static_cast<float>(table_l + table_cr);
          const float in_r = static_cast<float>(table_r - table_cr);
          const float in_t = static_cast<float>(table_top + table_cr);
          const float in_b = static_cast<float>(table_bot - table_cr);
          float ccx = 0.0f, ccy = 0.0f;
          bool in_corner = false;
          if (balls[i].x < in_l && balls[i].y < in_t) { ccx = in_l; ccy = in_t; in_corner = true; }
          else if (balls[i].x > in_r && balls[i].y < in_t) { ccx = in_r; ccy = in_t; in_corner = true; }
          else if (balls[i].x < in_l && balls[i].y > in_b) { ccx = in_l; ccy = in_b; in_corner = true; }
          else if (balls[i].x > in_r && balls[i].y > in_b) { ccx = in_r; ccy = in_b; in_corner = true; }
          if (in_corner) {
            const float cdx = balls[i].x - ccx;
            const float cdy = balls[i].y - ccy;
            const float cd = std::sqrt(cdx * cdx + cdy * cdy);
            if (cd > corner_arc_r && cd > 0.001f) {
              const float nx = cdx / cd;
              const float ny = cdy / cd;
              balls[i].x = ccx + nx * corner_arc_r;
              balls[i].y = ccy + ny * corner_arc_r;
              const float vn = balls[i].vx * nx + balls[i].vy * ny;
              if (vn > 0.0f) {
                balls[i].vx -= (1.0f + bounce) * vn * nx;
                balls[i].vy -= (1.0f + bounce) * vn * ny;
              }
            }
          }
        }
      }
    }

    for (int i = 0; i < 5; i++) {
      if (balls[i].sunk) continue;
      for (int j = i + 1; j < 5; j++) {
        if (balls[j].sunk) continue;
        const float cdx = balls[j].x - balls[i].x;
        const float cdy = balls[j].y - balls[i].y;
        const float min_dist = balls[i].r + balls[j].r;
        const float cdist2 = cdx * cdx + cdy * cdy;
        if (cdist2 < min_dist * min_dist && cdist2 > 0.0001f) {
          const float cdist = std::sqrt(cdist2);
          const float overlap = min_dist - cdist;
          const float cnx = cdx / cdist;
          const float cny = cdy / cdist;
          const float mi = balls[i].r * balls[i].r;
          const float mj = balls[j].r * balls[j].r;
          const float inv_m_sum = 1.0f / (mi + mj);

          balls[i].x -= cnx * overlap * (mj * inv_m_sum);
          balls[i].y -= cny * overlap * (mj * inv_m_sum);
          balls[j].x += cnx * overlap * (mi * inv_m_sum);
          balls[j].y += cny * overlap * (mi * inv_m_sum);

          const float kx = balls[i].vx - balls[j].vx;
          const float ky = balls[i].vy - balls[j].vy;
          const float v_rel = cnx * kx + cny * ky;
          if (v_rel > 0.0f) {
            const float imp = (1.0f + bounce) * v_rel * inv_m_sum;
            balls[i].vx -= imp * mj * cnx;
            balls[i].vy -= imp * mj * cny;
            balls[j].vx += imp * mi * cnx;
            balls[j].vy += imp * mi * cny;
          }
        }
      }
    }

    if (sunk_count >= 5 && st.wave_clear_ms == 0U) {
      bool any_animating = false;
      for (int i = 0; i < 5; i++) {
        if (now_ms - balls[i].sink_start_ms < 240U) any_animating = true;
      }
      if (!any_animating) {
        st.game_score += 300 + st.wave_num * 100;
        st.time_left_f = std::min(60.0f, st.time_left_f + 6.0f);
        time_remaining = static_cast<int>(std::ceil(st.time_left_f));
        st.wave_num++;
        st.wave_clear_ms = now_ms;
        pending_game_sfx() = 5;
        if (st.game_score > high_score_marbles) {
          high_score_marbles = st.game_score;
          st.is_new_high = true;
          schedule_persisted_prefs_save(now_ms);
        }
      }
    }
  } else {
    for (int i = 0; i < 5; i++) {
      if (balls[i].sunk) sunk_count++;
    }
  }

  if (is_round_table) {
    fast_circle_aa(it, cx, cy, arena_r, ctx.col_dark_gray, 1.3f);
    const int top_wall_hw = scale_chord_half_span(static_cast<int>(arena_r), std::abs(cy - top_wall_y), false);
    if (top_wall_hw > 8) {
      fast_line(it, cx - top_wall_hw, top_wall_y, cx + top_wall_hw, top_wall_y, scale_color(ctx.col_slate, 0.45f));
      fast_line(it, cx - top_wall_hw + 2, top_wall_y - 1, cx + top_wall_hw - 2, top_wall_y - 1, ctx.col_dark_gray);
    }
    const int bot_wall_hw = scale_chord_half_span(static_cast<int>(arena_r), std::abs(wall_y - cy), false);
    if (bot_wall_hw > 8) {
      fast_line(it, cx - bot_wall_hw, wall_y, cx + bot_wall_hw, wall_y, scale_color(ctx.col_slate, 0.45f));
      fast_line(it, cx - bot_wall_hw + 2, wall_y + 1, cx + bot_wall_hw - 2, wall_y + 1, ctx.col_dark_gray);
    }
  } else {
    const float tr_f = static_cast<float>(table_cr);
    stroke_round_rect_aa(it, table_l, table_top, table_w, table_h, tr_f,
                         ctx.col_dark_gray, ctx.col_dark_gray, 1);
    stroke_round_rect_aa(it, table_l + 2, table_top + 2, table_w - 4, table_h - 4,
                         std::max(2.0f, tr_f - 2.0f),
                         scale_color(ctx.col_slate, 0.42f), scale_color(ctx.col_slate, 0.42f), 1);
  }
  char hud_buf[56];
  std::snprintf(hud_buf, sizeof(hud_buf), "W%d  •  %d/5  •  %ds  •  %d",
                st.wave_num, sunk_count, time_remaining, st.game_score);
  render_game_hud_footer(it, cx, hud_buf, ctx.font_small, time_remaining < 10 ? ctx.col_orange : ctx.col_gold);
  render_game_exit_button(it, ctx);

  fast_circle_aa(it, hole_cx, hole_cy, 34.0f * phys_scale, ctx.col_dark_gray, 1.3f);
  fast_circle_aa(it, hole_cx, hole_cy, 30.0f * phys_scale, ctx.col_slate, 1.4f);
  fast_circle_aa(it, hole_cx, hole_cy, 28.0f * phys_scale, ctx.col_white, 1.8f);
  fast_filled_circle_aa(it, hole_cx, hole_cy, std::max(8, static_cast<int>(std::round(25.0f * phys_scale))), ctx.col_bg);

  const float swirl = static_cast<float>((now_ms / 25U) % 360U) * (PI_F / 180.0f);
  for (int s = 0; s < 4; s++) {
    const float sa = swirl + static_cast<float>(s) * (PI_F * 0.5f);
    float s_sa = 0.0f, c_sa = 1.0f;
    fast_sincos(sa, s_sa, c_sa);
    fast_line(it, hole_cx + static_cast<int>(c_sa * (26.0f * phys_scale)),
              hole_cy + static_cast<int>(s_sa * (26.0f * phys_scale)),
              hole_cx + static_cast<int>(c_sa * (32.0f * phys_scale)),
              hole_cy + static_cast<int>(s_sa * (32.0f * phys_scale)), ctx.col_slate);
  }

  const int peg_r_px = std::max(3, static_cast<int>(std::round(peg_r)));
  const int peg_hi_r = std::max(1, peg_r_px / 3);
  const int peg_sh_x = std::max(1, static_cast<int>(std::round(phys_scale)));
  const int peg_sh_y = std::max(1, static_cast<int>(std::round(2.0f * phys_scale)));
  for (int p = 0; p < num_pegs; p++) {
    const int px = static_cast<int>(std::round(peg_x[p]));
    const int py = static_cast<int>(std::round(peg_y[p]));
    const bool peg_flashing = (st.peg_hit_ms[p] > 0U && (now_ms - st.peg_hit_ms[p] < 200U));
    if (peg_flashing) {
      fast_circle(it, px, py, peg_r_px + std::max(2, static_cast<int>(std::round(4.0f * phys_scale))), ctx.col_gold);
      fast_circle(it, px, py, peg_r_px + std::max(1, static_cast<int>(std::round(2.0f * phys_scale))), ctx.col_cyan);
    }
    fast_filled_circle(it, px + peg_sh_x, py + peg_sh_y, peg_r_px, UiColor(10, 14, 20));
    fast_filled_circle(it, px, py, peg_r_px, peg_flashing ? ctx.col_gold : ctx.col_slate);
    fast_circle(it, px, py, peg_r_px, ctx.col_white);
    fast_filled_circle(it, px - std::max(1, peg_r_px / 4), py - std::max(1, peg_r_px / 4),
                       peg_hi_r, peg_flashing ? ctx.col_white : ctx.col_cyan);
  }

  const UiColor base_cols[5] = {ctx.col_gold, ctx.col_cyan, ctx.col_green, ctx.col_red, ctx.col_magenta};
  const UiColor hi_cols[5] = {
      UiColor(255, 245, 157), UiColor(180, 255, 255), UiColor(185, 246, 202),
      UiColor(255, 138, 128), UiColor(248, 187, 208)};
  const int sh_x = static_cast<int>(ax * 0.012f);
  const int sh_y = static_cast<int>(ay * 0.012f);

  for (int i = 0; i < 5; i++) {
    if (balls[i].sunk) {
      const uint32_t sink_el = now_ms - balls[i].sink_start_ms;
      if (sink_el < 240U) {
        const float prog = static_cast<float>(sink_el) * (1.0f / 240.0f);
        const int sx = static_cast<int>(balls[i].sink_x + (static_cast<float>(hole_cx) - balls[i].sink_x) * prog);
        const int sy = static_cast<int>(balls[i].sink_y + (static_cast<float>(hole_cy) - balls[i].sink_y) * prog);
        const int sr = std::max(3, static_cast<int>(balls[i].r * (1.0f - prog * 0.82f)));
        render_glass_marble(it, sx, sy, sr, base_cols[balls[i].col_idx], hi_cols[balls[i].col_idx], 0, 0);
      }
      continue;
    }
    render_glass_marble(it, static_cast<int>(balls[i].x), static_cast<int>(balls[i].y),
                        static_cast<int>(balls[i].r),
                        base_cols[balls[i].col_idx], hi_cols[balls[i].col_idx], sh_x, sh_y);
  }

  if (!st.round_over && st.popup_ms > 0U && (now_ms - st.popup_ms < 650U)) {
    const uint32_t pel = now_ms - st.popup_ms;
    const int py = hole_cy - static_cast<int>(std::round(42.0f * phys_scale)) -
                   static_cast<int>((pel * static_cast<uint32_t>(std::max(12, static_cast<int>(std::round(30.0f * phys_scale))))) / 650U);
    char pop_buf[24];
    if (st.popup_combo > 1) {
      std::snprintf(pop_buf, sizeof(pop_buf), "+%d %dx!", st.popup_pts, st.popup_combo);
    } else {
      std::snprintf(pop_buf, sizeof(pop_buf), "+%d", st.popup_pts);
    }
    ui::shadow_print(it, hole_cx, py, ctx.font_small, st.popup_combo > 1 ? ctx.col_white : ctx.col_gold,
                     UiTextAlign::CENTER, pop_buf);
  }

  if (!st.round_over && in_wave_pause) {
    char w_buf[36];
    const int banner_y = hole_cy - static_cast<int>(std::round(100.0f * phys_scale));
    if (now_ms - st.wave_clear_ms < 1100U) {
      std::snprintf(w_buf, sizeof(w_buf), "WAVE %d CLEAR! +6s", st.wave_num - 1);
      ui::shadow_print(it, cx, banner_y, ctx.font_date, ctx.col_gold, UiTextAlign::CENTER, w_buf);
    } else {
      std::snprintf(w_buf, sizeof(w_buf), "GET READY! WAVE %d", st.wave_num);
      ui::shadow_print(it, cx, banner_y, ctx.font_date, ctx.col_cyan, UiTextAlign::CENTER, w_buf);
    }
  }

  if (st.round_over) {
    char title_buf[32];
    UiColor title_col = ctx.col_gold;
    if (st.is_new_high) {
      std::snprintf(title_buf, sizeof(title_buf), "NEW HIGH SCORE!");
    } else if (st.wave_num == 1) {
      std::snprintf(title_buf, sizeof(title_buf), "GAME OVER");
      title_col = ctx.col_red;
    } else {
      std::snprintf(title_buf, sizeof(title_buf), "WAVE %d REACHED", st.wave_num);
      title_col = ctx.col_cyan;
    }
    char score_str[32], best_str[32];
    std::snprintf(score_str, sizeof(score_str), "Score: %d", st.game_score);
    std::snprintf(best_str, sizeof(best_str), "Best: %d", static_cast<int>(high_score_marbles));
    ui::game_over_sheet(it, cx, cy, title_buf, title_col, score_str, best_str, st.is_new_high,
                        "PLAY AGAIN", ctx.font_date, ctx.font_small,
                        ctx.theme_primary, ctx.col_white, ctx.col_gold, ctx.col_slate, WidgetId::GAME_OVER_CTA);
  }
}

// ==============================================================================
// 4. Game 2: Archery (IMU-Only)
// ==============================================================================
void render_game_archery(Rgb565Surface &it, const UiFrameContext &ctx, GameArena &arena,
                         bool game_just_entered, float roll_delta, float pitch_delta,
                         float &marble_touch_x, bool &game_btn_pressed,
                         int32_t &high_score_archery) {
  const int cx = ctx.cx;
  const int cy = ctx.cy;
  const uint32_t now_ms = ctx.now_ms;
  auto &st = arena.archery;
  auto *pinned = st.pinned;
  const GameExitGeom eg = compute_game_exit_geom(ctx.font_small);
  const int hud_y = game_hud_footer_y();
  const float target_base_y = static_cast<float>(std::max({eg.y1 + game_px(62), dp_px(76), (SCREEN_H * 25) / 100}));

  auto clear_pinned = [&]() {
    st.pinned_count = 0;
    for (int i = 0; i < 10; i++) pinned[i].active = false;
  };

  auto reset_full_game = [&]() {
    st.last_phys_ms = now_ms;
    st.round_num = 1;
    st.arrows_left = 6;
    st.round_pts = 0;
    st.arch_score = 0;
    st.streak_mult = 1;
    st.target_phase = 0.0f;
    st.smooth_ax = static_cast<float>(cx);
    st.smooth_ay = target_base_y;
    st.arrow_in_flight = false;
    st.flight_z = 0.0f;
    st.hit_feedback[0] = '\0';
    st.feedback_r = ctx.col_gold.r;
    st.feedback_g = ctx.col_gold.g;
    st.feedback_b = ctx.col_gold.b;
    st.feedback_timer = 0U;
    st.round_banner_ms = 0U;
    st.over_since_ms = 0U;
    st.round_over = false;
    st.is_new_high = false;
    clear_pinned();
  };

  if (game_just_entered) {
    reset_full_game();
  }

  float dt = (st.last_phys_ms == 0U || now_ms < st.last_phys_ms)
                 ? 0.05f
                 : static_cast<float>(now_ms - st.last_phys_ms) * 0.001f;
  st.last_phys_ms = now_ms;
  dt = std::clamp(dt, 0.012f, 0.075f);

  const int target_r = game_px(std::max(26, 36 - (st.round_num - 1) * 2));
  const float sway_spd = 0.78f + static_cast<float>(std::min(6, st.round_num - 1)) * 0.16f;
  st.target_phase += sway_spd * dt;

  const float bow_y = static_cast<float>(hud_y - dp_px(44));
  const float target_x = static_cast<float>(cx) + fast_sin(st.target_phase) * game_f(102.0f);
  const float target_y = target_base_y + fast_cos(st.target_phase * 1.4f) * game_f(24.0f);

  const float max_wind = std::min(8.0f, 2.5f + static_cast<float>(st.round_num - 1) * 1.3f);
  st.wind_speed = fast_sin(static_cast<float>(now_ms % 62832U) * 0.00065f) * max_wind;

  const float max_aim_dx = game_f(173.0f);
  const float min_aim_y = static_cast<float>(eg.y1 + dp_px(12));
  const float max_aim_y = bow_y - static_cast<float>(dp_px(50));
  float raw_ax = std::clamp(static_cast<float>(cx) + roll_delta * game_f(6.8f),
                            static_cast<float>(cx) - max_aim_dx, static_cast<float>(cx) + max_aim_dx);
  float raw_ay = std::clamp(target_base_y - pitch_delta * game_f(6.8f), min_aim_y, max_aim_y);
  // Clamp reticle inside circular bezel / SafeFrame arena radius so Pocket 466x466R never clips reticle
  const float max_aim_r = static_cast<float>(std::min(SCREEN_W, SCREEN_H) / 2 - game_px(26));
  const float rad_dx = raw_ax - static_cast<float>(cx);
  const float rad_dy = raw_ay - static_cast<float>(cy);
  const float rad_d = std::sqrt(rad_dx * rad_dx + rad_dy * rad_dy);
  if (rad_d > max_aim_r && rad_d > 0.1f) {
    raw_ax = static_cast<float>(cx) + (rad_dx / rad_d) * max_aim_r;
    raw_ay = static_cast<float>(cy) + (rad_dy / rad_d) * max_aim_r;
  }
  st.smooth_ax += (raw_ax - st.smooth_ax) * 0.45f;
  st.smooth_ay += (raw_ay - st.smooth_ay) * 0.45f;

  const int round_goal = 20 + std::min(5, st.round_num - 1) * 4;

  GameInputEvent qev{};
  while (game_input().pop(qev)) {
    if (qev.cmd == GameInputCmd::PLAY_AGAIN && st.round_over &&
        (now_ms - st.over_since_ms >= 400U)) {
      reset_full_game();
      game_imu_retare_flag() = true;
    }
  }

  if (game_btn_pressed || marble_touch_x >= 0.0f) {
    const bool from_hw_btn = game_btn_pressed;
    game_btn_pressed = false;
    marble_touch_x = -1.0f;

    if (st.round_over) {
      if (from_hw_btn && (now_ms - st.over_since_ms >= 400U)) {
        reset_full_game();
        game_imu_retare_flag() = true;
      }
    } else if (!st.arrow_in_flight && st.arrows_left > 0 &&
               (st.round_banner_ms == 0U || now_ms - st.round_banner_ms >= 3000U)) {
      st.arrow_in_flight = true;
      st.flight_z = 0.0f;
      st.launch_aim_x = st.smooth_ax;
      st.launch_aim_y = st.smooth_ay;
      st.launch_wind = st.wind_speed;
      st.arrows_left--;
      pending_game_sfx() = 8;
    }
  }

  float cur_arrow_x = static_cast<float>(cx);
  float cur_arrow_y = bow_y;
  float arrow_dx = 0.0f;
  float arrow_dy = -1.0f;

  if (st.arrow_in_flight) {
    st.flight_z += dt * (1.0f / 0.40f);
    const float z = std::min(1.0f, st.flight_z);
    const float wind_k = game_f(5.2f);
    const float arc_k = game_f(26.0f);
    const float wind_drift = st.launch_wind * wind_k * z * z;
    const float arc_lift = -arc_k * z * (1.0f - z);

    cur_arrow_x = static_cast<float>(cx) + (st.launch_aim_x - static_cast<float>(cx)) * z + wind_drift;
    cur_arrow_y = bow_y + (st.launch_aim_y - bow_y) * z + arc_lift;

    const float vx = (st.launch_aim_x - static_cast<float>(cx)) + st.launch_wind * (2.0f * wind_k) * z;
    const float vy = (st.launch_aim_y - bow_y) - arc_k * (1.0f - 2.0f * z);
    const float vlen = std::sqrt(vx * vx + vy * vy);
    if (vlen > 0.001f) {
      arrow_dx = vx / vlen;
      arrow_dy = vy / vlen;
    }

    if (st.flight_z >= 1.0f) {
      st.arrow_in_flight = false;
      const float hit_dx = cur_arrow_x - target_x;
      const float hit_dy = cur_arrow_y - target_y;
      const float dist_hit = std::sqrt(hit_dx * hit_dx + hit_dy * hit_dy);

      const float r_out = static_cast<float>(target_r);
      int base_pts = 0;
      bool bullseye = false;
      if (dist_hit <= r_out * 0.18f) {
        base_pts = 10;
        bullseye = true;
      } else if (dist_hit <= r_out * 0.36f) {
        base_pts = 7;
      } else if (dist_hit <= r_out * 0.56f) {
        base_pts = 5;
      } else if (dist_hit <= r_out * 0.78f) {
        base_pts = 3;
      } else if (dist_hit <= r_out + game_f(1.5f)) {
        base_pts = 1;
      }

      UiColor fb_col = ctx.col_gold;
      if (base_pts > 0) {
        const int earned = base_pts * st.streak_mult;
        st.arch_score += earned;
        st.round_pts += earned;
        if (st.pinned_count < 10) {
          pinned[st.pinned_count++] = {hit_dx, hit_dy, true};
        }
        if (bullseye) {
          st.arrows_left = std::min(9, st.arrows_left + 1);
          std::snprintf(st.hit_feedback, sizeof(st.hit_feedback), "BULLSEYE! +%d (+1 ARR)", earned);
          fb_col = ctx.col_gold;
          pending_game_sfx() = 9;
        } else if (st.streak_mult > 1) {
          std::snprintf(st.hit_feedback, sizeof(st.hit_feedback), "HIT +%d (%dx!)", earned, st.streak_mult);
          fb_col = ctx.col_cyan;
          pending_game_sfx() = 10;
        } else {
          std::snprintf(st.hit_feedback, sizeof(st.hit_feedback), "HIT +%d", earned);
          fb_col = ctx.col_gold;
          pending_game_sfx() = 10;
        }
        st.streak_mult = std::min(3, st.streak_mult + 1);
      } else {
        st.streak_mult = 1;
        std::snprintf(st.hit_feedback, sizeof(st.hit_feedback), "MISS!");
        fb_col = ctx.col_red;
        pending_game_sfx() = 14;
      }
      st.feedback_r = fb_col.r;
      st.feedback_g = fb_col.g;
      st.feedback_b = fb_col.b;
      st.feedback_timer = now_ms;

      if (st.arch_score > high_score_archery) {
        high_score_archery = st.arch_score;
        st.is_new_high = true;
        schedule_persisted_prefs_save(now_ms);
      }

      if (st.arrows_left <= 0) {
        if (st.round_pts >= round_goal) {
          st.arch_score += st.round_num * 25;
          if (st.arch_score > high_score_archery) {
            high_score_archery = st.arch_score;
            st.is_new_high = true;
            schedule_persisted_prefs_save(now_ms);
          }
          st.round_num++;
          st.round_pts = 0;
          st.round_banner_ms = now_ms;
          pending_game_sfx() = 5;
        } else {
          st.round_over = true;
          st.over_since_ms = now_ms;
          if (st.is_new_high) schedule_persisted_prefs_save(now_ms);
        }
      }
    }
  }

  const int tx_i = static_cast<int>(std::round(target_x));
  const int ty_i = static_cast<int>(std::round(target_y));
  render_archery_target(it, tx_i, ty_i, target_r,
                        ctx.col_white, ctx.col_black, ctx.col_cyan, ctx.col_red,
                        ctx.col_gold, ctx.col_slate, ctx.col_dark_gray);

  const int pin_dx = game_px(5), pin_dy = game_px(11);
  const int pin_f1x = game_px(8), pin_f1y = game_px(10);
  const int pin_f2x = game_px(3), pin_f2y = game_px(13);
  const int pin_dot_r = std::max(2, game_px(2));
  for (int i = 0; i < st.pinned_count; i++) {
    if (!pinned[i].active) continue;
    const int px = tx_i + static_cast<int>(std::round(pinned[i].dx));
    const int py = ty_i + static_cast<int>(std::round(pinned[i].dy));
    fast_filled_circle(it, px, py, pin_dot_r, ctx.col_black);
    fast_line(it, px, py, px - pin_dx, py + pin_dy, ctx.col_gold);
    fast_line(it, px - pin_dx, py + pin_dy, px - pin_f1x, py + pin_f1y, ctx.col_red);
    fast_line(it, px - pin_dx, py + pin_dy, px - pin_f2x, py + pin_f2y, ctx.col_red);
  }

  const int rx_i = static_cast<int>(std::round(st.smooth_ax));
  const int ry_i = static_cast<int>(std::round(st.smooth_ay));
  const int ret_r = std::max(6, game_px(13));
  const int ret_in = std::max(2, game_px(5));
  const int ret_out = std::max(8, game_px(17));
  const int pip_r = std::max(1, game_px(2));
  const UiColor ret_halo(10, 14, 20);
  const UiColor ret_fg = ctx.col_white;
  // Dark contrast halo (invisible on black sky, keeps white sight crisp over white/gold target rings)
  fast_circle_aa(it, rx_i, ry_i, static_cast<float>(ret_r), ret_halo, 2.8f);
  for (int off = -1; off <= 1; off += 2) {
    fast_line(it, rx_i - ret_out, ry_i + off, rx_i - ret_in, ry_i + off, ret_halo);
    fast_line(it, rx_i + ret_in, ry_i + off, rx_i + ret_out, ry_i + off, ret_halo);
    fast_line(it, rx_i + off, ry_i - ret_out, rx_i + off, ry_i - ret_in, ret_halo);
    fast_line(it, rx_i + off, ry_i + ret_in, rx_i + off, ry_i + ret_out, ret_halo);
  }
  fast_circle_aa(it, rx_i, ry_i, static_cast<float>(ret_r), ret_fg, 1.5f);
  fast_line(it, rx_i - ret_out, ry_i, rx_i - ret_in, ry_i, ret_fg);
  fast_line(it, rx_i + ret_in, ry_i, rx_i + ret_out, ry_i, ret_fg);
  fast_line(it, rx_i, ry_i - ret_out, rx_i, ry_i - ret_in, ret_fg);
  fast_line(it, rx_i, ry_i + ret_in, rx_i, ry_i + ret_out, ret_fg);
  fast_filled_circle(it, rx_i, ry_i, pip_r + 1, ret_halo);
  fast_filled_circle(it, rx_i, ry_i, pip_r, ret_fg);

  const float aim_dx = st.smooth_ax - static_cast<float>(cx);
  const float aim_dy = st.smooth_ay - bow_y;
  const float aim_len = std::sqrt(aim_dx * aim_dx + aim_dy * aim_dy);
  const float ux = (aim_len > 1.0f) ? (aim_dx / aim_len) : 0.0f;
  const float uy = (aim_len > 1.0f) ? (aim_dy / aim_len) : -1.0f;
  const float px_v = -uy;
  const float py_v = ux;

  const int bow_cx = cx;
  const int bow_cy = static_cast<int>(bow_y);
  const float limb_w = game_f(38.0f);
  const float limb_pull = game_f(10.0f);
  const float mid_w = game_f(20.0f);
  const float mid_fwd = game_f(4.0f);
  const int left_tip_x = bow_cx - static_cast<int>(px_v * limb_w + ux * limb_pull);
  const int left_tip_y = bow_cy - static_cast<int>(py_v * limb_w + uy * limb_pull);
  const int right_tip_x = bow_cx + static_cast<int>(px_v * limb_w - ux * limb_pull);
  const int right_tip_y = bow_cy + static_cast<int>(py_v * limb_w - uy * limb_pull);
  const int left_mid_x = bow_cx - static_cast<int>(px_v * mid_w - ux * mid_fwd);
  const int left_mid_y = bow_cy - static_cast<int>(py_v * mid_w - uy * mid_fwd);
  const int right_mid_x = bow_cx + static_cast<int>(px_v * mid_w + ux * mid_fwd);
  const int right_mid_y = bow_cy + static_cast<int>(py_v * mid_w + uy * mid_fwd);

  fast_line(it, bow_cx, bow_cy, left_mid_x, left_mid_y, ctx.col_gold);
  fast_line(it, left_mid_x, left_mid_y, left_tip_x, left_tip_y, ctx.col_gold);
  fast_line(it, bow_cx, bow_cy, right_mid_x, right_mid_y, ctx.col_gold);
  fast_line(it, right_mid_x, right_mid_y, right_tip_x, right_tip_y, ctx.col_gold);
  fast_line(it, bow_cx, bow_cy + 1, left_mid_x, left_mid_y + 1, ctx.col_slate);
  fast_line(it, bow_cx, bow_cy + 1, right_mid_x, right_mid_y + 1, ctx.col_slate);
  fast_filled_circle(it, bow_cx, bow_cy, std::max(2, game_px(3)), ctx.col_red);

  if (!st.arrow_in_flight && st.arrows_left > 0 && !st.round_over) {
    const float nock_len = game_f(14.0f);
    const float tip_len = game_f(18.0f);
    const int nock_x = bow_cx - static_cast<int>(ux * nock_len);
    const int nock_y = bow_cy - static_cast<int>(uy * nock_len);
    const int tip_x = bow_cx + static_cast<int>(ux * tip_len);
    const int tip_y = bow_cy + static_cast<int>(uy * tip_len);
    fast_line(it, left_tip_x, left_tip_y, nock_x, nock_y, ctx.col_slate);
    fast_line(it, right_tip_x, right_tip_y, nock_x, nock_y, ctx.col_slate);
    fast_line(it, nock_x, nock_y, tip_x, tip_y, ctx.col_white);
    fast_filled_circle(it, tip_x, tip_y, std::max(2, game_px(2)), ctx.col_gold);
  } else {
    fast_line(it, left_tip_x, left_tip_y, right_tip_x, right_tip_y, ctx.col_slate);
  }

  if (st.arrow_in_flight) {
    const float z = std::min(1.0f, st.flight_z);
    const float a_len = game_f(32.0f - z * 16.0f);
    const int head_x = static_cast<int>(std::round(cur_arrow_x));
    const int head_y = static_cast<int>(std::round(cur_arrow_y));
    const int tail_x = static_cast<int>(std::round(cur_arrow_x - arrow_dx * a_len));
    const int tail_y = static_cast<int>(std::round(cur_arrow_y - arrow_dy * a_len));

    fast_line(it, tail_x, tail_y, head_x, head_y, ctx.col_gold);
    fast_line(it, tail_x + 1, tail_y, head_x + 1, head_y, ctx.col_white);
    fast_filled_circle(it, head_x, head_y, std::max(2, game_px(z > 0.65f ? 2 : 3)), ctx.col_white);
    const float f_sz = game_f(4.0f);
    const int f_px = static_cast<int>(-arrow_dy * f_sz);
    const int f_py = static_cast<int>(arrow_dx * f_sz);
    const int f_bx = static_cast<int>(arrow_dx * f_sz);
    const int f_by = static_cast<int>(arrow_dy * f_sz);
    fast_line(it, tail_x, tail_y, tail_x + f_px - f_bx, tail_y + f_py - f_by, ctx.col_red);
    fast_line(it, tail_x, tail_y, tail_x - f_px - f_bx, tail_y - f_py - f_by, ctx.col_red);
  }

  if (st.round_banner_ms > 0U && (now_ms - st.round_banner_ms >= 1100U) && st.pinned_count > 0) {
    clear_pinned();
  }
  if (st.round_banner_ms > 0U && (now_ms - st.round_banner_ms >= 3000U)) {
    st.round_banner_ms = 0U;
    st.arrows_left = 6;
  }

  if (!st.round_over && st.round_banner_ms > 0U && (now_ms - st.round_banner_ms < 3000U)) {
    char rb[36];
    if (now_ms - st.round_banner_ms < 1100U) {
      std::snprintf(rb, sizeof(rb), "ROUND %d CLEAR!", st.round_num - 1);
      ui::shadow_print(it, cx, cy - dp_px(8), ctx.font_date, ctx.col_gold, UiTextAlign::CENTER, rb);
    } else {
      std::snprintf(rb, sizeof(rb), "ROUND %d! GOAL %d", st.round_num, round_goal);
      ui::shadow_print(it, cx, cy - dp_px(8), ctx.font_date, ctx.col_cyan, UiTextAlign::CENTER, rb);
    }
  } else if (!st.round_over && st.hit_feedback[0] != '\0' && (now_ms - st.feedback_timer < 1100U)) {
    ui::shadow_print(it, cx, cy - dp_px(8), ctx.font_date,
                     UiColor(st.feedback_r, st.feedback_g, st.feedback_b), UiTextAlign::CENTER, st.hit_feedback);
  }

  char wind_buf[20];
  if (std::fabs(st.wind_speed) < 1.0f) {
    std::snprintf(wind_buf, sizeof(wind_buf), "CALM");
  } else if (st.wind_speed > 0.0f) {
    std::snprintf(wind_buf, sizeof(wind_buf), "%.0f mph >", st.wind_speed);
  } else {
    std::snprintf(wind_buf, sizeof(wind_buf), "< %.0f mph", -st.wind_speed);
  }
  char hud_buf[56];
  std::snprintf(hud_buf, sizeof(hud_buf), "R%d  •  %d Arr  •  %s  •  %d",
                st.round_num, st.arrows_left, wind_buf, st.arch_score);
  render_game_hud_footer(it, cx, hud_buf, ctx.font_small, ctx.col_gold);
  render_game_exit_button(it, ctx);

  if (st.round_over) {
    char title_buf[32];
    UiColor title_col = ctx.col_gold;
    if (st.is_new_high) {
      std::snprintf(title_buf, sizeof(title_buf), "NEW HIGH SCORE!");
    } else {
      std::snprintf(title_buf, sizeof(title_buf), "ROUND %d REACHED", st.round_num);
      title_col = ctx.col_cyan;
    }
    char score_str[32], best_str[32];
    std::snprintf(score_str, sizeof(score_str), "Score: %d", st.arch_score);
    std::snprintf(best_str, sizeof(best_str), "Best: %d", static_cast<int>(high_score_archery));
    ui::game_over_sheet(it, cx, cy, title_buf, title_col, score_str, best_str, st.is_new_high,
                        "PLAY AGAIN", ctx.font_date, ctx.font_small,
                        ctx.theme_primary, ctx.col_white, ctx.col_gold, ctx.col_slate, WidgetId::GAME_OVER_CTA);
  }
}

#endif  // LATTER_HAS_IMU

// ==============================================================================
// 3B. Game 3: Bricks (Universal — IMU Tilt or Non-IMU Touch Slider)
// ==============================================================================
void render_game_bricks(Rgb565Surface &it, const UiFrameContext &ctx, GameArena &arena,
                        bool game_just_entered, float roll_delta,
                        float &marble_touch_x, bool &game_btn_pressed, int32_t &high_score_bricks) {
  const int cx = ctx.cx;
  const int cy = ctx.cy;
  const uint32_t now_ms = ctx.now_ms;
  auto &st = arena.bricks;
  auto *bricks = st.bricks;
  auto *debris = st.debris;
  const BricksCourtGeom cg = compute_bricks_court_geom();
  const auto &ly = layout();

  auto init_brick_wave = [&](int wv) {
    int idx = 0;
    if (cg.is_round) {
      static constexpr int ROW_COUNTS[4] = {4, 5, 5, 4};
      static constexpr int ROW_YS[4] = {82, 104, 126, 148};
      const int brk_pitch = game_px(46);
      const int brk_w = game_px(40);
      const int brk_h = game_px(14);
      for (int r = 0; r < 4; r++) {
        const int cnt = ROW_COUNTS[r];
        const int start_x = cx - ((cnt - 1) * brk_pitch) / 2;
        const int row_y = cy - game_px(233 - ROW_YS[r]);
        for (int c = 0; c < cnt && idx < BricksState::kMaxBricks; c++) {
          uint8_t hp = 1;
          if (wv == 2 && r == 0) {
            hp = 2;
          } else if (wv == 3 && (r == 0 || (r == 1 && c >= 1 && c <= 3))) {
            hp = 2;
          } else if (wv == 4) {
            if (r == 0) hp = 3;
            else if (r == 1) hp = 2;
          } else if (wv >= 5) {
            if (r == 0) hp = 3;
            else if (r == 1) hp = 2;
            else if (r == 2 && (c == 0 || c == 2 || c == 4)) hp = 2;
          }
          bricks[idx] = {static_cast<int16_t>(start_x + c * brk_pitch), static_cast<int16_t>(row_y),
                         static_cast<int16_t>(brk_w), static_cast<int16_t>(brk_h),
                         static_cast<uint8_t>(r), hp, hp};
          idx++;
        }
      }
    } else {
      // Canonical 6-column arcade brick wall across all non-round displays (larger bricks on larger screens):
      // Wave 1 = 3x6 (18 bricks, matching round-display pace), Wave 2+ = 4x6 (24 bricks max).
      static constexpr int COLS = 6;
      const int num_rows = (wv <= 1) ? 3 : 4;
      const int pad_x = std::max(6, dp_px(10));
      const int inner_w = std::max(120, cg.court_w - 2 * pad_x);
      const int gap_x = std::max(4, dp_px(6));
      const int brk_w = std::max(20, (inner_w - (COLS - 1) * gap_x) / COLS);
      const int brk_pitch = brk_w + gap_x;
      const int brk_h = std::clamp(cg.court_h / 18, std::max(12, dp_px(14)), dp_px(28));
      const int gap_y = std::max(3, dp_px(5));
      const int top_row_cy = cg.court_top + std::max(dp_px(20), cg.court_h / 11) + brk_h / 2;
      const int start_x = cx - ((COLS - 1) * brk_pitch) / 2;
      const int safe_margin = std::max(8, dp_px(10));
      for (int r = 0; r < num_rows; ++r) {
        const int row_y = top_row_cy + r * (brk_h + gap_y);
        const int row_safe_w = ly.band_safe_span(row_y, brk_h + 2, safe_margin);
        for (int c = 0; c < COLS && idx < BricksState::kMaxBricks; ++c) {
          const int bx = start_x + c * brk_pitch;
          if (std::abs(bx - cx) + brk_w / 2 > row_safe_w / 2) continue;
          uint8_t hp = 1;
          if (wv == 3 && r == 0) {
            hp = 2;
          } else if (wv == 4 && r <= 1) {
            hp = 2;
          } else if (wv >= 5) {
            if (r == 0) hp = 3;
            else if (r == 1) hp = 2;
            else if (r == 2 && ((c & 1) == 0)) hp = 2;
          }
          bricks[idx] = {static_cast<int16_t>(bx), static_cast<int16_t>(row_y),
                         static_cast<int16_t>(brk_w), static_cast<int16_t>(brk_h),
                         static_cast<uint8_t>(r), hp, hp};
          idx++;
        }
      }
    }
    st.brick_count = idx;
  };

  const int paddle_y = cg.paddle_y;
  const int paddle_w = cg.paddle_w;
  const int paddle_h = cg.paddle_h;
  const float ball_r = cg.is_round ? game_f(6.0f) : std::max(4.5f, 6.0f * cg.speed_scale);
  const float paddle_rest_off = static_cast<float>(paddle_h) * 0.5f + ball_r;
  const int max_pad_dx = cg.max_pad_dx;

  auto reset_ball_on_paddle = [&]() {
    st.ball_launched = false;
    st.ball_x = st.smooth_paddle_x;
    st.ball_y = static_cast<float>(paddle_y) - paddle_rest_off;
    st.ball_vx = 0.0f;
    st.ball_vy = 0.0f;
    st.wall_bounces = 0;
    for (int t = 0; t < 4; t++) {
      st.trail_x[t] = st.ball_x;
      st.trail_y[t] = st.ball_y;
    }
  };

  auto reset_bricks_game = [&]() {
    st.last_phys_ms = now_ms;
    st.over_since_ms = 0U;
    st.wave_num = 1;
    st.lives_left = 3;
    st.bricks_score = 0;
    st.rally_combo = 0;
    st.wall_bounces = 0;
    st.hit_brick_since_paddle = false;
    st.ball_launched = false;
    st.round_over = false;
    st.is_new_high = false;
    st.smooth_paddle_x = static_cast<float>(cx);
    st.touch_target_x = static_cast<float>(cx);
    st.has_touch_target = false;
    st.debris_ms = 0U;
    st.popup_ms = 0U;
    st.banner_ms = 0U;
    st.popup_x = cx;
    st.popup_y = (SCREEN_H * 30) / 100;
    st.popup_text[0] = '\0';
    st.banner_text[0] = '\0';
    init_brick_wave(1);
    reset_ball_on_paddle();
  };

  if (game_just_entered) {
    reset_bricks_game();
  }

  float dt = (now_ms >= st.last_phys_ms) ? (static_cast<float>(now_ms - st.last_phys_ms) * 0.001f) : 0.05f;
  st.last_phys_ms = now_ms;
  dt = std::clamp(dt, 0.012f, 0.075f);

#if LATTER_HAS_IMU
  const float tilt_gain = cg.is_round ? game_f(8.4f) : (static_cast<float>(max_pad_dx) / 16.0f);
  const float raw_target_x = std::clamp(static_cast<float>(cx) + roll_delta * tilt_gain,
                                        static_cast<float>(cx - max_pad_dx),
                                        static_cast<float>(cx + max_pad_dx));
  st.smooth_paddle_x += (raw_target_x - st.smooth_paddle_x) * 0.34f;
#else
  (void)roll_delta;
  if (!st.round_over && touch_gesture().active && touch_gesture().last_y > compute_game_exit_geom(ctx.font_small).y1) {
    st.touch_target_x = std::clamp(static_cast<float>(touch_gesture().last_x),
                                   static_cast<float>(cx - max_pad_dx),
                                   static_cast<float>(cx + max_pad_dx));
    st.has_touch_target = true;
  }
  const float raw_target_x = st.has_touch_target
      ? std::clamp(st.touch_target_x, static_cast<float>(cx - max_pad_dx), static_cast<float>(cx + max_pad_dx))
      : static_cast<float>(cx);
  st.smooth_paddle_x += (raw_target_x - st.smooth_paddle_x) * 0.72f;
#endif
  const float paddle_x = st.smooth_paddle_x;
  const float base_spd = cg.is_round ? 235.0f : 260.0f;
  const float target_speed = cg.speed_scale * std::min(335.0f, base_spd + static_cast<float>(st.wave_num - 1) * 15.0f);

  GameInputEvent qev{};
  while (game_input().pop(qev)) {
    if (qev.cmd == GameInputCmd::PLAY_AGAIN && st.round_over &&
        (now_ms - st.over_since_ms >= 400U)) {
      reset_bricks_game();
      game_imu_retare_flag() = true;
    }
  }

  if (marble_touch_x >= 0.0f || game_btn_pressed) {
    const bool from_hw_btn = game_btn_pressed;
    marble_touch_x = -1.0f;
    game_btn_pressed = false;
    if (st.round_over) {
      if (from_hw_btn && (now_ms - st.over_since_ms >= 400U)) {
        reset_bricks_game();
        game_imu_retare_flag() = true;
      }
    } else if (!st.ball_launched && (st.banner_ms == 0U || now_ms - st.banner_ms >= 3000U)) {
#if LATTER_HAS_IMU
      float launch_ang = std::clamp(roll_delta * 0.025f, -0.52f, 0.52f);
#else
      float launch_ang = std::clamp(
          ((paddle_x - static_cast<float>(cx)) / std::max(1.0f, static_cast<float>(max_pad_dx))) * 0.48f,
          -0.48f, 0.48f);
#endif
      if (std::fabs(launch_ang) < 0.14f) launch_ang = (now_ms & 1U) ? 0.22f : -0.22f;
      st.ball_vx = target_speed * fast_sin(launch_ang);
      st.ball_vy = -target_speed * fast_cos(launch_ang);
      st.ball_launched = true;
      st.hit_brick_since_paddle = true;
    }
  }

  const UiColor row_cols[5] = {ctx.col_gold, ctx.col_orange, ctx.col_cyan, ctx.col_green, ctx.col_magenta};
  const UiColor row_his[5] = {
      UiColor(255, 245, 165), UiColor(255, 195, 100), UiColor(185, 255, 255),
      UiColor(185, 250, 205), UiColor(250, 195, 230)};

  if (!st.round_over) {
    if (!st.ball_launched) {
      st.ball_x = paddle_x;
      st.ball_y = static_cast<float>(paddle_y) - paddle_rest_off;
      for (int t = 0; t < 4; t++) {
        st.trail_x[t] = st.ball_x;
        st.trail_y[t] = st.ball_y;
      }
    } else {
      for (int t = 3; t > 0; t--) {
        st.trail_x[t] = st.trail_x[t - 1];
        st.trail_y[t] = st.trail_y[t - 1];
      }
      st.trail_x[0] = st.ball_x;
      st.trail_y[0] = st.ball_y;
      st.ball_x += st.ball_vx * dt;
      st.ball_y += st.ball_vy * dt;

      if (cg.is_round) {
        const float dome_ball_r = game_f(202.0f);
        const float b_dx = st.ball_x - static_cast<float>(cx);
        const float b_dy = st.ball_y - static_cast<float>(cy);
        const float b_dist = std::sqrt(b_dx * b_dx + b_dy * b_dy);
        if (b_dist > dome_ball_r && st.ball_y < static_cast<float>(paddle_y) - game_f(4.0f)) {
          const float bnx = b_dx / b_dist;
          const float bny = b_dy / b_dist;
          st.ball_x = static_cast<float>(cx) + bnx * (dome_ball_r - 1.0f);
          st.ball_y = static_cast<float>(cy) + bny * (dome_ball_r - 1.0f);
          float rnx = bnx;
          float rny = (st.ball_y > static_cast<float>(cy) + game_f(12.0f)) ? 0.0f : bny;
          const float r_len = std::sqrt(rnx * rnx + rny * rny);
          if (r_len > 0.001f) {
            rnx /= r_len;
            rny /= r_len;
          }
          const float v_dot = st.ball_vx * rnx + st.ball_vy * rny;
          if (v_dot > 0.0f) {
            st.ball_vx -= 2.0f * v_dot * rnx;
            st.ball_vy -= 2.0f * v_dot * rny;
            st.wall_bounces++;
            if (st.wall_bounces >= 2) {
              st.ball_vy += (st.ball_vy >= 0.0f) ? game_f(55.0f) : game_f(70.0f);
            }
            const float min_vy = game_f(95.0f);
            const float clamp_vy = game_f(98.0f);
            if (std::fabs(st.ball_vy) < min_vy) st.ball_vy = (st.ball_vy >= 0.0f) ? clamp_vy : -clamp_vy;
            const float spd = std::sqrt(st.ball_vx * st.ball_vx + st.ball_vy * st.ball_vy);
            if (spd > 1.0f) {
              st.ball_vx = (st.ball_vx / spd) * target_speed;
              st.ball_vy = (st.ball_vy / spd) * target_speed;
            }
          }
        }
      } else {
        // Rectangular 3-sided arcade court + top rounded corner wall bounces
        bool hit_wall = false;
        const float min_bx = static_cast<float>(cg.court_l + 2) + ball_r;
        const float max_bx = static_cast<float>(cg.court_r - 2) - ball_r;
        const float min_by = static_cast<float>(cg.court_top + 2) + ball_r;
        if (st.ball_x < min_bx) {
          st.ball_x = min_bx;
          st.ball_vx = std::fabs(st.ball_vx);
          st.wall_bounces++;
          hit_wall = true;
        } else if (st.ball_x > max_bx) {
          st.ball_x = max_bx;
          st.ball_vx = -std::fabs(st.ball_vx);
          st.wall_bounces++;
          hit_wall = true;
        }
        if (st.ball_y < min_by) {
          st.ball_y = min_by;
          st.ball_vy = std::fabs(st.ball_vy);
          hit_wall = true;
        }
        const float corner_arc_r = static_cast<float>(cg.court_cr - 2) - ball_r;
        if (corner_arc_r > 2.0f && st.ball_y < static_cast<float>(cg.court_top + cg.court_cr)) {
          const float in_l = static_cast<float>(cg.court_l + cg.court_cr);
          const float in_r = static_cast<float>(cg.court_r - cg.court_cr);
          const float in_t = static_cast<float>(cg.court_top + cg.court_cr);
          float ccx = 0.0f;
          bool in_top_corner = false;
          if (st.ball_x < in_l) { ccx = in_l; in_top_corner = true; }
          else if (st.ball_x > in_r) { ccx = in_r; in_top_corner = true; }
          if (in_top_corner) {
            const float cdx = st.ball_x - ccx;
            const float cdy = st.ball_y - in_t;
            const float cd = std::sqrt(cdx * cdx + cdy * cdy);
            if (cd > corner_arc_r && cd > 0.001f) {
              const float nx = cdx / cd;
              const float ny = cdy / cd;
              st.ball_x = ccx + nx * corner_arc_r;
              st.ball_y = in_t + ny * corner_arc_r;
              const float vn = st.ball_vx * nx + st.ball_vy * ny;
              if (vn > 0.0f) {
                st.ball_vx -= 2.0f * vn * nx;
                st.ball_vy -= 2.0f * vn * ny;
                st.wall_bounces++;
                hit_wall = true;
              }
            }
          }
        }
        if (hit_wall) {
          const float min_vy = target_speed * ((st.wall_bounces >= 4) ? 0.34f : 0.22f);
          if (std::fabs(st.ball_vy) < min_vy) {
            st.ball_vy = (st.ball_vy >= 0.0f) ? min_vy : -min_vy;
          }
          const float spd = std::sqrt(st.ball_vx * st.ball_vx + st.ball_vy * st.ball_vy);
          if (spd > 1.0f) {
            st.ball_vx = (st.ball_vx / spd) * target_speed;
            st.ball_vy = (st.ball_vy / spd) * target_speed;
          }
        }
      }

      if (st.ball_vy > 0.0f &&
          st.ball_y >= static_cast<float>(paddle_y) - static_cast<float>(paddle_h) - ball_r * 0.5f &&
          st.ball_y <= static_cast<float>(paddle_y) + static_cast<float>(paddle_h)) {
        const float half_reach = static_cast<float>(paddle_w) * 0.5f + ball_r;
        if (std::fabs(st.ball_x - paddle_x) <= half_reach) {
          if (!st.hit_brick_since_paddle) st.rally_combo = 0;
          st.hit_brick_since_paddle = false;
          st.wall_bounces = 0;
          const float offset = std::clamp((st.ball_x - paddle_x) / (static_cast<float>(paddle_w) * 0.5f), -1.0f, 1.0f);
          const float bounce_ang = offset * 1.047f;
          st.ball_vx = target_speed * fast_sin(bounce_ang);
          st.ball_vy = -target_speed * fast_cos(bounce_ang);
          st.ball_y = static_cast<float>(paddle_y) - paddle_rest_off;
          pending_game_sfx() = 11;
        }
      }

      for (int b = 0; b < st.brick_count; b++) {
        if (bricks[b].hp == 0) continue;
        const float dx = st.ball_x - static_cast<float>(bricks[b].x);
        const float dy = st.ball_y - static_cast<float>(bricks[b].y);
        const float lim_x = static_cast<float>(bricks[b].w) * 0.5f + ball_r;
        const float lim_y = static_cast<float>(bricks[b].h) * 0.5f + ball_r;
        if (std::fabs(dx) < lim_x && std::fabs(dy) < lim_y) {
          const float overlap_x = lim_x - std::fabs(dx);
          const float overlap_y = lim_y - std::fabs(dy);
          if (overlap_x < overlap_y) {
            st.ball_vx = -st.ball_vx;
            st.ball_x += (dx >= 0.0f) ? overlap_x : -overlap_x;
          } else {
            st.ball_vy = -st.ball_vy;
            st.ball_y += (dy >= 0.0f) ? overlap_y : -overlap_y;
          }
          bricks[b].hp--;
          pending_game_sfx() = (bricks[b].hp == 0) ? 12 : 13;
          st.rally_combo++;
          st.wall_bounces = 0;
          st.hit_brick_since_paddle = true;
          const int mult = std::min(4, st.rally_combo);
          static constexpr int BASE_ROW_PTS[5] = {150, 125, 100, 80, 60};
          const int row_i = static_cast<int>(bricks[b].row % 5U);
          const int base_pts = (bricks[b].hp == 0) ? BASE_ROW_PTS[row_i] : 50;
          const int pts = base_pts * mult;
          st.bricks_score += pts;
          if (st.bricks_score > high_score_bricks) {
            high_score_bricks = st.bricks_score;
            st.is_new_high = true;
            schedule_persisted_prefs_save(now_ms);
          }
          st.popup_x = bricks[b].x;
          st.popup_y = bricks[b].y;
          st.popup_ms = now_ms;
          UiColor pcol = ctx.col_white;
          if (mult > 1) {
            std::snprintf(st.popup_text, sizeof(st.popup_text), "+%d %dx!", pts, mult);
            pcol = ctx.col_gold;
          } else {
            std::snprintf(st.popup_text, sizeof(st.popup_text), "+%d", pts);
          }
          st.popup_r = pcol.r;
          st.popup_g = pcol.g;
          st.popup_b = pcol.b;
          const UiColor frag_c = (bricks[b].hp > 0) ? UiColor(200, 210, 225) : row_cols[row_i];
          const float f_spd = cg.speed_scale * ((bricks[b].hp == 0) ? 95.0f : 55.0f);
          const float off_x = 6.0f * cg.speed_scale;
          const float off_y = 4.0f * cg.speed_scale;
          const float up_kick = 25.0f * cg.speed_scale;
          for (int s = 0; s < 6; s++) {
            const float ang = static_cast<float>(s) * 1.047f + 0.35f;
            debris[s].x = static_cast<float>(bricks[b].x) + fast_cos(ang) * off_x;
            debris[s].y = static_cast<float>(bricks[b].y) + fast_sin(ang) * off_y;
            debris[s].vx = fast_cos(ang) * f_spd;
            debris[s].vy = fast_sin(ang) * f_spd - up_kick;
            const UiColor sc = (s & 1) ? row_his[row_i] : frag_c;
            debris[s].r = sc.r;
            debris[s].g = sc.g;
            debris[s].b = sc.b;
          }
          st.debris_ms = now_ms;
          break;
        }
      }

      int rem_check = 0;
      for (int b = 0; b < st.brick_count; b++) {
        if (bricks[b].hp > 0) rem_check++;
      }
      if (rem_check == 0 && st.banner_ms == 0U) {
        const int wave_bonus = st.wave_num * 300;
        st.bricks_score += wave_bonus;
        if (st.bricks_score > high_score_bricks) {
          high_score_bricks = st.bricks_score;
          st.is_new_high = true;
          schedule_persisted_prefs_save(now_ms);
        }
        st.wave_num++;
        if (st.lives_left < 3) st.lives_left++;
        std::snprintf(st.banner_text, sizeof(st.banner_text), "WAVE %d CLEAR! +%d", st.wave_num - 1, wave_bonus);
        st.banner_ms = now_ms;
        pending_game_sfx() = 5;
        reset_ball_on_paddle();
      } else if (st.ball_y > static_cast<float>(paddle_y + std::max(18, dp_px(24)))) {
        st.lives_left--;
        pending_game_sfx() = 14;
        st.rally_combo = 0;
        st.hit_brick_since_paddle = false;
        reset_ball_on_paddle();
        if (st.lives_left <= 0) {
          st.round_over = true;
          st.over_since_ms = now_ms;
          if (st.bricks_score > high_score_bricks) {
            high_score_bricks = st.bricks_score;
            st.is_new_high = true;
            schedule_persisted_prefs_save(now_ms);
          }
        }
      }
    }
  }

  if (st.debris_ms > 0U && (now_ms - st.debris_ms < 360U)) {
    const float deb_g = 180.0f * cg.speed_scale * dt;
    for (int s = 0; s < 6; s++) {
      debris[s].x += debris[s].vx * dt;
      debris[s].y += debris[s].vy * dt;
      debris[s].vy += deb_g;
    }
  }

  if (cg.is_round) {
    fast_circle_aa(it, cx, cy, static_cast<float>(cg.dome_r), ctx.col_dark_gray, 1.3f);
    fast_circle_aa(it, cx, cy, static_cast<float>(cg.dome_r - 1), scale_color(ctx.col_slate, 0.35f), 1.0f);
  } else {
    auto draw_open_court_border = [&](int cl, int cr, int ctop, int cbot, int rad, UiColor col) {
      const int r = std::clamp(rad, 0, std::min((cr - cl) / 2, std::max(0, cbot - ctop)));
      fast_hline(it, cl + r, ctop, std::max(1, (cr - cl) - 2 * r + 1), col);
      fast_line(it, cl, ctop + r, cl, cbot, col);
      fast_line(it, cr, ctop + r, cr, cbot, col);
      if (r > 1) {
        const int steps = std::clamp(r / 3, 8, 20);
        int plx = cl, ply = ctop + r;
        int prx = cr, pry = ctop + r;
        for (int s = 1; s <= steps; ++s) {
          const float ang = (HALF_PI_F * static_cast<float>(s)) / static_cast<float>(steps);
          float sa = 0.0f, ca = 1.0f;
          fast_sincos(ang, sa, ca);
          const int nlx = cl + r - static_cast<int>(std::round(ca * static_cast<float>(r)));
          const int nly = ctop + r - static_cast<int>(std::round(sa * static_cast<float>(r)));
          const int nrx = cr - r + static_cast<int>(std::round(ca * static_cast<float>(r)));
          fast_line(it, plx, ply, nlx, nly, col);
          fast_line(it, prx, pry, nrx, nly, col);
          plx = nlx;
          ply = nly;
          prx = nrx;
          pry = nly;
        }
      }
    };
    const int pit_bot = paddle_y + dp_px(14);
    draw_open_court_border(cg.court_l, cg.court_r, cg.court_top, pit_bot, cg.court_cr, ctx.col_dark_gray);
    draw_open_court_border(cg.court_l + 1, cg.court_r - 1, cg.court_top + 1, pit_bot,
                           std::max(0, cg.court_cr - 1), scale_color(ctx.col_slate, 0.42f));
  }

  int bricks_remaining = 0;
  for (int b = 0; b < st.brick_count; b++) {
    if (bricks[b].hp > 0) bricks_remaining++;
  }
  char bo_hud[56];
  if (st.rally_combo >= 2) {
    std::snprintf(bo_hud, sizeof(bo_hud), "W%d  •  %d/3  •  %dx  •  %d",
                  st.wave_num, st.lives_left, std::min(4, st.rally_combo), st.bricks_score);
  } else {
    std::snprintf(bo_hud, sizeof(bo_hud), "W%d  •  Balls:%d  •  Brk:%d  •  %d",
                  st.wave_num, st.lives_left, bricks_remaining, st.bricks_score);
  }
  render_game_hud_footer(it, cx, bo_hud, ctx.font_small, ctx.col_gold);
  render_game_exit_button(it, ctx);

  for (int b = 0; b < st.brick_count; b++) {
    if (bricks[b].hp == 0) continue;
    const int row_i = static_cast<int>(bricks[b].row % 5U);
    UiColor b_col = row_cols[row_i];
    UiColor h_col = row_his[row_i];
    if (bricks[b].hp >= 3) {
      b_col = UiColor(225, 55, 75);
      h_col = UiColor(255, 175, 185);
    } else if (bricks[b].hp == 2) {
      b_col = UiColor(145, 162, 182);
      h_col = UiColor(230, 240, 252);
    }
    render_brick_tile(it, bricks[b].x, bricks[b].y, bricks[b].w, bricks[b].h,
                      b_col, h_col, bricks[b].hp, bricks[b].max_hp, ctx.col_white);
  }

  if (st.debris_ms > 0U && (now_ms - st.debris_ms < 360U)) {
    const int d_sz = std::max(2, static_cast<int>(std::round(4.0f * cg.speed_scale)));
    const int d_half = d_sz / 2;
    for (int s = 0; s < 6; s++) {
      fill_rect_row_major(it, static_cast<int>(debris[s].x) - d_half, static_cast<int>(debris[s].y) - d_half,
                          d_sz, d_sz, UiColor(debris[s].r, debris[s].g, debris[s].b));
    }
  }
  if (st.popup_ms > 0U && (now_ms - st.popup_ms < 650U)) {
    const int py_off = static_cast<int>((now_ms - st.popup_ms) * static_cast<uint32_t>(std::max(12, dp_px(22))) / 650U);
    ui::shadow_print(it, st.popup_x, st.popup_y - py_off, ctx.font_small,
                     UiColor(st.popup_r, st.popup_g, st.popup_b), UiTextAlign::CENTER, st.popup_text);
  }
  const int court_mid_y = cg.is_round ? cy : (cg.court_top + (cg.court_h * 56) / 100);
  if (st.banner_ms > 0U) {
    const uint32_t b_el = now_ms - st.banner_ms;
    if (b_el >= 1100U && bricks_remaining == 0) init_brick_wave(st.wave_num);
    if (b_el >= 3000U) {
      st.banner_ms = 0U;
    } else if (b_el < 1100U) {
      ui::shadow_print(it, cx, court_mid_y, ctx.font_date, ctx.col_gold, UiTextAlign::CENTER, st.banner_text);
    } else {
      char rdy_buf[32];
      std::snprintf(rdy_buf, sizeof(rdy_buf), "GET READY! WAVE %d", st.wave_num);
      ui::shadow_print(it, cx, court_mid_y, ctx.font_date, ctx.col_cyan, UiTextAlign::CENTER, rdy_buf);
    }
  }

  render_brick_paddle(it, static_cast<int>(paddle_x), paddle_y, paddle_w, paddle_h,
                      ctx.theme_primary, ctx.col_white);

#if !LATTER_HAS_IMU
  // Crisp center alignment tick just under the paddle (stays visible well above the fingertip)
  const int tick_x = static_cast<int>(paddle_x);
  fast_line(it, tick_x, paddle_y + paddle_h / 2 + 2, tick_x, paddle_y + paddle_h / 2 + 5, ctx.col_cyan);

  // Dedicated unobstructed touch-track capsule & 1:1 slider thumb (>= 8.5 mm below paddle)
  const int slider_y = cg.slider_y;
  const int thumb_w = std::max(dp_px(36), (paddle_w * 3) / 4);
  const int thumb_h = std::max(14, dp_px(16));
  const int pad_w = std::max(dp_px(110), cg.court_w);
  const int pad_x = cx - pad_w / 2;
  const int pad_h = std::max(dp_px(28), thumb_h + dp_px(12));
  fill_round_rect_aa(it, pad_x, slider_y - pad_h / 2, pad_w, pad_h,
                     static_cast<float>(pad_h) * 0.5f, UiColor(15, 21, 30));
  stroke_round_rect_aa(it, pad_x, slider_y - pad_h / 2, pad_w, pad_h,
                       static_cast<float>(pad_h) * 0.5f, kChromeCardBorder, kChromeCardBorder, 1);
  const int track_x = cx - max_pad_dx;
  const int track_w = std::max(dp_px(80), 2 * max_pad_dx);
  const int track_h = std::max(6, dp_px(8));
  fill_round_rect_aa(it, track_x, slider_y - track_h / 2, track_w, track_h,
                     static_cast<float>(track_h) * 0.5f, kChromeTrack);
  const int thumb_x = std::clamp(tick_x - thumb_w / 2, track_x, track_x + track_w - thumb_w);
  fill_round_rect_aa(it, thumb_x, slider_y - thumb_h / 2, thumb_w, thumb_h,
                     static_cast<float>(thumb_h) * 0.5f, ctx.theme_primary);
  stroke_round_rect_aa(it, thumb_x, slider_y - thumb_h / 2, thumb_w, thumb_h,
                       static_cast<float>(thumb_h) * 0.5f, ctx.col_white, ctx.col_white, 1);
  // Tactile grip ticks inside thumb
  const int grip_cx = thumb_x + thumb_w / 2;
  const int grip_hh = std::max(3, thumb_h / 4);
  fast_line(it, grip_cx - 4, slider_y - grip_hh, grip_cx - 4, slider_y + grip_hh, ctx.col_white);
  fast_line(it, grip_cx, slider_y - grip_hh, grip_cx, slider_y + grip_hh, ctx.col_white);
  fast_line(it, grip_cx + 4, slider_y - grip_hh, grip_cx + 4, slider_y + grip_hh, ctx.col_white);
#endif

  if (!st.ball_launched && !st.round_over && st.banner_ms == 0U) {
    const int hint_y = std::min(paddle_y - dp_px(28), court_mid_y + dp_px(24));
#if LATTER_HAS_IMU
    constexpr const char *kLaunchHint = "TAP TO LAUNCH";
#else
    constexpr const char *kLaunchHint = "SLIDE TO AIM · LIFT TO LAUNCH";
#endif
    ui::shadow_print(it, cx, hint_y, ctx.font_small, ctx.col_silver,
                     UiTextAlign::CENTER, kLaunchHint);
  }

  const int ball_r_px = std::max(3, static_cast<int>(std::round(ball_r)));
  if (st.ball_launched) {
    fast_filled_circle_aa(it, static_cast<int>(st.trail_x[3]), static_cast<int>(st.trail_y[3]),
                          std::max(1, game_px(2)), UiColor(65, 52, 18));
    fast_filled_circle_aa(it, static_cast<int>(st.trail_x[2]), static_cast<int>(st.trail_y[2]),
                          std::max(2, game_px(3)), UiColor(120, 95, 25));
    fast_filled_circle_aa(it, static_cast<int>(st.trail_x[0]), static_cast<int>(st.trail_y[0]),
                          std::max(2, game_px(4)), UiColor(185, 145, 35));
  }
  fast_filled_circle_aa(it, static_cast<int>(st.ball_x), static_cast<int>(st.ball_y), ball_r_px, ctx.col_gold);
  fast_circle_aa(it, static_cast<int>(st.ball_x), static_cast<int>(st.ball_y),
                 static_cast<float>(ball_r_px), ctx.col_white, 1.2f);
  const int spec_off = std::max(1, ball_r_px / 3);
  fast_filled_circle_aa(it, static_cast<int>(st.ball_x) - spec_off, static_cast<int>(st.ball_y) - spec_off,
                        std::max(1, game_px(2)), ctx.col_white);

  if (st.round_over) {
    char title_buf[32];
    UiColor title_col = ctx.col_gold;
    if (st.is_new_high) {
      std::snprintf(title_buf, sizeof(title_buf), "NEW HIGH SCORE!");
    } else if (st.wave_num == 1) {
      std::snprintf(title_buf, sizeof(title_buf), "GAME OVER");
      title_col = ctx.col_red;
    } else {
      std::snprintf(title_buf, sizeof(title_buf), "WAVE %d REACHED", st.wave_num);
      title_col = ctx.col_cyan;
    }
    char score_str[32], best_str[32];
    std::snprintf(score_str, sizeof(score_str), "Score: %d", st.bricks_score);
    std::snprintf(best_str, sizeof(best_str), "Best: %d", static_cast<int>(high_score_bricks));
    ui::game_over_sheet(it, cx, cy, title_buf, title_col, score_str, best_str, st.is_new_high,
                        "PLAY AGAIN", ctx.font_date, ctx.font_small,
                        ctx.theme_primary, ctx.col_white, ctx.col_gold, ctx.col_slate, WidgetId::GAME_OVER_CTA);
  }
}

}  // namespace latter_ui
