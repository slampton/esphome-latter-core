#pragma once

#include "ui_pages.h"

#include <algorithm>
#include <cstdint>
#include <string>

namespace latter_ui {

inline constexpr float game_f(float v466) noexcept {
  return canvas_f(v466);
}
inline constexpr int game_px(int v466) noexcept {
  return canvas_px(v466);
}

#if LATTER_HAS_IMU
struct GameBallPod {
  float x, y, vx, vy, r;
  int col_idx;
  bool sunk;
  uint32_t sink_start_ms;
  float sink_x, sink_y;
};

struct MarblesState {
  GameBallPod balls[5];
  uint32_t last_phys_ms;
  uint32_t last_sink_ms;
  uint32_t wave_clear_ms;
  uint32_t popup_ms;
  uint32_t over_since_ms;
  int popup_pts;
  int popup_combo;
  int combo_streak;
  int wave_num;
  float time_left_f;
  int game_score;
  bool round_over;
  bool is_new_high;
  uint32_t peg_hit_ms[4];
};
#endif

struct GameParticlePod {
  float x, y, vx, vy;
  uint8_t r, g, b;
};

struct GameBrickPod {
  int16_t x, y, w, h;
  uint8_t row;
  uint8_t hp;
  uint8_t max_hp;
};

struct BricksState {
  static constexpr int kMaxBricks = 32;
  GameBrickPod bricks[kMaxBricks];
  int brick_count;
  GameParticlePod debris[6];
  uint32_t last_phys_ms;
  uint32_t over_since_ms;
  int wave_num;
  int lives_left;
  int bricks_score;
  int rally_combo;
  int wall_bounces;
  bool hit_brick_since_paddle;
  bool ball_launched;
  bool round_over;
  bool is_new_high;
  float ball_x, ball_y, ball_vx, ball_vy;
  float trail_x[4];
  float trail_y[4];
  float smooth_paddle_x;
  float touch_target_x;
  bool has_touch_target;
  uint32_t debris_ms, popup_ms, banner_ms;
  int popup_x, popup_y;
  char popup_text[32];
  uint8_t popup_r, popup_g, popup_b;
  char banner_text[32];
  int16_t exit_y1;
  int16_t max_pad_dx;
};

struct GameExitGeom {
  int x0;
  int y0;
  int w;
  int h;
  int cx;
  int cy;
  int x1;
  int y1;
  bool top_center;
};

inline GameExitGeom compute_game_exit_geom(UiFontView font = nullptr) noexcept {
  const auto &ly = layout();
  const int h = std::clamp(dp_px(32), 26, dp_px(44));
  const int r_cap = h / 2;
  const int w = (font != nullptr)
                    ? std::clamp(ui::action_pill_fit_w("< Exit", font, dp_px(108)), dp_px(64), dp_px(108))
                    : std::clamp(dp_px(82), 60, dp_px(108));
  const int margin = std::max(8, dp_px(10));
  int x0 = margin;
  int y0 = margin;
  const bool top_center = ly.is_round;
  if (top_center) {
    const int r_outer = SCREEN_MIN_DIM / 2;
    const int r_allow = std::max(1, r_outer - margin - r_cap);
    const int dx_cap = std::max(0, w / 2 - r_cap);
    const int max_dy = (dx_cap < r_allow) ? scale_chord_half_span(r_allow, dx_cap, false) : 0;
    const int cy_fit = std::max(margin + r_cap, SCREEN_CY - max_dy);
    x0 = SCREEN_CX - w / 2;
    y0 = cy_fit - r_cap;
  } else if (ly.spec.corner_r > margin + r_cap) {
    // Concentric 45-degree nest inside rounded-rect top-left corner (Mobile R=76, Wrist R=116)
    const int r_allow = std::max(0, ly.spec.corner_r - margin - r_cap);
    const int d45 = (r_allow * 707) / 1000;
    const int cap_c = ly.spec.corner_r - d45;
    x0 = std::max(margin, cap_c - r_cap);
    y0 = std::max(margin, cap_c - r_cap);
  }
  return GameExitGeom{
      x0, y0, w, h,
      x0 + w / 2, y0 + h / 2,
      x0 + w, y0 + h,
      top_center,
  };
}

inline void render_game_exit_button(Rgb565Surface &it, const UiFrameContext &ctx) {
  const GameExitGeom eg = compute_game_exit_geom(ctx.font_small);
  ui::action_pill(it, eg.x0, eg.w, eg.cy, eg.h,
                  ui::chrome_card_brd_on(), ui::chrome_card_bg_off(),
                  "< Exit", ctx.col_silver, ctx.font_small,
                  WidgetId::NONE);
  const int pad = std::max(0, (layout().min_hit_px() - std::min(eg.w, eg.h) + 1) / 2);
  frame_hits().add_rect(eg.x0, eg.y0, eg.w, eg.h, WidgetId::BACK_BUTTON, kHitTap, 0, pad);
}

inline int game_hud_footer_y() noexcept {
  const auto &ly = layout();
  if (ly.is_round) return ly.back_y - dp_px(10);
  if (ly.spec.corner_r > dp_px(24)) return ly.back_y - dp_px(6);
  return SCREEN_H - std::max(dp_px(18), UiLayout::mm_to_px(2.8f));
}

struct BricksCourtGeom {
  bool is_round;
  int court_l;
  int court_r;
  int court_top;
  int court_w;
  int court_h;
  int court_cr;
  int dome_r;
  int paddle_y;
  int paddle_w;
  int paddle_h;
  int max_pad_dx;
  int slider_y;
  float speed_scale;
};

inline BricksCourtGeom compute_bricks_court_geom(UiFontView font = nullptr) noexcept {
  const auto &ly = layout();
  const GameExitGeom eg = compute_game_exit_geom(font);
  const int hud_y = game_hud_footer_y();
  BricksCourtGeom g{};
  if (ly.is_round) {
    g.is_round = true;
    g.dome_r = game_px(208);
    g.court_l = SCREEN_CX - g.dome_r;
    g.court_r = SCREEN_CX + g.dome_r;
    g.court_top = SCREEN_CY - g.dome_r;
    g.court_w = 2 * g.dome_r;
    g.court_cr = g.dome_r;
#if LATTER_HAS_IMU
    g.paddle_y = std::min(hud_y - dp_px(36), SCREEN_CY + game_px(122));
#else
    g.paddle_y = std::min(hud_y - dp_px(54), SCREEN_CY + game_px(108));
#endif
    g.slider_y = std::min(hud_y - dp_px(18), g.paddle_y + dp_px(24));
    g.court_h = std::max(120, g.paddle_y - g.court_top);
    g.paddle_w = game_px(58);
    g.paddle_h = std::max(8, game_px(10));
#if LATTER_HAS_IMU
    g.max_pad_dx = game_px(136);
#else
    g.max_pad_dx = std::max(
        dp_px(40), std::min(game_px(136), ly.safe_span(g.paddle_y, dp_px(16)) / 2 - g.paddle_w / 2));
#endif
    g.speed_scale = game_f(1.06f);
    return g;
  }

  g.is_round = false;
  const int side_m = std::max(6, dp_px(10));
#if LATTER_HAS_IMU
  const int max_pad_y = hud_y - dp_px(24);
#else
  const int min_finger_gap = std::max(dp_px(62), UiLayout::mm_to_px(8.5f));
  const int slider_bot_lim = hud_y - dp_px(24);
  const int max_pad_y = slider_bot_lim - min_finger_gap;
#endif
  const int avail_w = std::max(dp_px(200), SCREEN_W - 2 * side_m);

  auto solve_rect_court = [&](int avail_top) {
    const int avail_h = std::max(dp_px(150), max_pad_y - avail_top);
    // Lock canonical horizontal arcade court aspect ratio (~1.28:1 .. 1.45:1) so bounce angles
    // feel identical across narrow portrait (Remote), square (Mobile/Desk), and wide 7"-10" panels.
    g.court_h = std::max(dp_px(150), std::min(avail_h, (avail_w * 100) / 128));
    g.court_w = std::max(dp_px(190), std::min(avail_w, (g.court_h * 145) / 100));
    g.court_l = (SCREEN_W - g.court_w) / 2;
    g.court_r = g.court_l + g.court_w;
    const int extra_v = std::max(0, avail_h - g.court_h);
#if LATTER_HAS_IMU
    g.court_top = avail_top + extra_v / 2;
#else
    g.court_top = avail_top + std::min(dp_px(24), extra_v / 3);
#endif
    g.paddle_y = g.court_top + g.court_h;
  };

  solve_rect_court(std::max(8, dp_px(12)));
  if (g.court_l < eg.x1 + dp_px(8)) {
    solve_rect_court(eg.y1 + dp_px(6));
  }
  g.court_cr = std::max(kRadiusCardPx(),
                        (ly.spec.corner_r > side_m)
                            ? std::max(0, ly.spec.corner_r - std::max(g.court_l, g.court_top))
                            : 0);
#if LATTER_HAS_IMU
  g.slider_y = hud_y - dp_px(20);
#else
  g.slider_y = std::min(slider_bot_lim, g.paddle_y + std::max(min_finger_gap, dp_px(90)));
#endif
  g.paddle_w = std::clamp(g.court_w / 6, std::max(44, dp_px(50)), dp_px(200));
  g.paddle_h = std::clamp(dp_px(11), 8, 20);
  g.max_pad_dx = std::max(dp_px(40), g.court_w / 2 - g.paddle_w / 2 - std::max(4, dp_px(5)));
  g.dome_r = g.court_w / 2;
  g.speed_scale = std::max(0.65f, static_cast<float>(g.court_h) / 290.0f);
  return g;
}

#if LATTER_HAS_IMU
struct GamePinnedPod {
  float dx, dy;
  bool active;
};

struct ArcheryState {
  GamePinnedPod pinned[10];
  int pinned_count;
  uint32_t last_phys_ms;
  uint32_t over_since_ms;
  int round_num;
  int arrows_left;
  int round_pts;
  int arch_score;
  int streak_mult;
  float target_phase;
  float smooth_ax;
  float smooth_ay;
  bool arrow_in_flight;
  float flight_z;
  float launch_aim_x;
  float launch_aim_y;
  float launch_wind;
  float wind_speed;
  char hit_feedback[36];
  uint8_t feedback_r, feedback_g, feedback_b;
  uint32_t feedback_timer;
  uint32_t round_banner_ms;
  bool round_over;
  bool is_new_high;
};
#else
struct BlocksState {
  int8_t board[20][10];
  int8_t cur_piece;
  int8_t cur_rot;
  int8_t cur_x;
  int8_t cur_y;
  int8_t hold_piece;
  bool hold_used;
  int8_t bag[7];
  int8_t next_bag[7];
  int8_t bag_idx;
  int32_t score;
  int lines;
  int level;
  bool game_over;
  bool is_new_high;
  uint32_t over_since_ms;
  int16_t cell_px;
  uint32_t last_fall_ms;
  uint32_t lock_start_ms;
  int lock_resets;
  uint32_t clearing_mask;
  uint32_t clear_start_ms;
  uint32_t rng_state;
};

struct DropFourState {
  uint8_t board[6][7];
  bool mode_2p;
  uint8_t cur_player;   // 1 = P1 (gold), 2 = P2 / AI (red)
  int8_t hover_col;     // -1 = none, 0..6 = live aim preview column
  int ai_streak;
  int32_t streak_score;
  int p1_moves;
  uint8_t winner;       // 0 = none, 1 = P1, 2 = P2/AI
  bool is_draw;
  int win_cells[4][2];
  bool falling;
  int fall_col;
  int fall_target_row;
  uint8_t fall_player;
  float fall_y;
  float fall_vy;
  int bounce_count;
  bool ai_thinking;
  uint32_t ai_ready_ms;
  uint32_t last_phys_ms;
  uint32_t over_since_ms;
  uint32_t win_since_ms;
  int16_t board_x;
  int16_t board_y;
  int16_t board_w;
  int16_t board_h;
  int16_t col_w;
  bool is_new_high;
  uint32_t rng_state;
};
#endif

struct GameArena {
  int initialized_game_id;
  BricksState bricks;
#if LATTER_HAS_IMU
  MarblesState marbles;
  ArcheryState archery;
#else
  BlocksState blocks;
  DropFourState drop4;
#endif
};

GameArena *acquire_game_arena() noexcept;
GameArena *peek_game_arena() noexcept;
bool &game_imu_retare_flag() noexcept;

inline uint32_t xorshift32_step(uint32_t &state, uint32_t salt = 0U) noexcept {
  if (state == 0U) state = 0x9E3779B9U;
  state ^= (state << 13) ^ salt;
  state ^= (state >> 17);
  state ^= (state << 5);
  return state;
}

inline void render_game_hud_footer(Rgb565Surface &it, int cx, const char *text,
                                   UiFontView font, UiColor col) {
  const auto &ly = layout();
  const int hud_y = game_hud_footer_y();
  const std::string fit = fit_text_to_width_font(
      text != nullptr ? text : "", ly.safe_span(hud_y, dp_px(14)), font);
  ui::shadow_print(it, cx, hud_y, font, col, UiTextAlign::CENTER, fit.c_str());
}

void render_brick_tile(Rgb565Surface &it, int cx_b, int cy_b, int w, int h,
                       UiColor body_col, UiColor hi_col, int hp, int max_hp, UiColor col_white);
void render_brick_paddle(Rgb565Surface &it, int px, int py, int pw, int ph,
                         UiColor pad_col, UiColor col_white);
#if LATTER_HAS_IMU
void render_glass_marble(Rgb565Surface &it, int bx, int by, int br,
                         UiColor base_col, UiColor hi_col,
                         int sh_x = 2, int sh_y = 3);
void render_archery_target(Rgb565Surface &it, int tx, int ty, int r_outer,
                           UiColor col_white, UiColor col_black,
                           UiColor col_cyan, UiColor col_red,
                           UiColor col_gold, UiColor col_slate,
                           UiColor col_dark_gray);
#else
inline void render_bevel_block_cell(Rgb565Surface &it, int x0, int y0, int sz,
                                    UiColor base_c, UiColor hi_c, UiColor lo_c) {
  if (sz <= 3) return;
  fill_rect_row_major(it, x0 + 1, y0 + 1, sz - 2, sz - 2, base_c);
  fast_hline(it, x0 + 1, y0 + 1, sz - 2, hi_c);
  fast_line(it, x0 + 1, y0 + 1, x0 + 1, y0 + sz - 2, hi_c);
  fast_hline(it, x0 + 1, y0 + sz - 2, sz - 2, lo_c);
  fast_line(it, x0 + sz - 2, y0 + 2, x0 + sz - 2, y0 + sz - 2, lo_c);
  if (sz >= 12) {
    fill_rect_row_major(it, x0 + 3, y0 + 3, std::max(2, sz / 5), std::max(2, sz / 5), hi_c);
  }
}
#endif

void render_game_bricks(Rgb565Surface &it, const UiFrameContext &ctx, GameArena &arena,
                        bool game_just_entered, float roll_delta,
                        bool &game_action_pending, bool &game_btn_pressed,
                        int32_t &high_score_bricks);
#if LATTER_HAS_IMU
void render_game_marbles(Rgb565Surface &it, const UiFrameContext &ctx, GameArena &arena,
                         bool game_just_entered, float roll_delta, float pitch_delta,
                         bool &game_btn_pressed, int32_t &high_score_marbles);
void render_game_archery(Rgb565Surface &it, const UiFrameContext &ctx, GameArena &arena,
                         bool game_just_entered, float roll_delta, float pitch_delta,
                         bool &game_action_pending, bool &game_btn_pressed,
                         int32_t &high_score_archery);
#else
void render_game_blocks(Rgb565Surface &it, const UiFrameContext &ctx, GameArena &arena,
                        bool game_just_entered, int32_t &high_score_blocks);
void render_game_drop_four(Rgb565Surface &it, const UiFrameContext &ctx, GameArena &arena,
                           bool game_just_entered, int32_t &high_score_drop_four);
#endif

}  // namespace latter_ui
