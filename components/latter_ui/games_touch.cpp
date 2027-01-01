#include "games_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace latter_ui {
using namespace latter_core;

#if LATTER_HAS_GAMES && !LATTER_HAS_IMU
// ==============================================================================
// 5. Touch-Native Games (Blocks & Drop Four — Stationary / No-IMU Boards)
// ==============================================================================
namespace {

// 7 standard polyomino shapes (0=I, 1=O, 2=T, 3=S, 4=Z, 5=J, 6=L) x 4 CW rotations x 4 (x, y) cells
constexpr int8_t kBlocksShapes[7][4][4][2] = {
    // 0: I (4x4 SRS box)
    {{{0, 1}, {1, 1}, {2, 1}, {3, 1}},
     {{2, 0}, {2, 1}, {2, 2}, {2, 3}},
     {{0, 2}, {1, 2}, {2, 2}, {3, 2}},
     {{1, 0}, {1, 1}, {1, 2}, {1, 3}}},
    // 1: O
    {{{1, 0}, {2, 0}, {1, 1}, {2, 1}},
     {{1, 0}, {2, 0}, {1, 1}, {2, 1}},
     {{1, 0}, {2, 0}, {1, 1}, {2, 1}},
     {{1, 0}, {2, 0}, {1, 1}, {2, 1}}},
    // 2: T (3x3 SRS box)
    {{{1, 0}, {0, 1}, {1, 1}, {2, 1}},
     {{1, 0}, {1, 1}, {2, 1}, {1, 2}},
     {{0, 1}, {1, 1}, {2, 1}, {1, 2}},
     {{1, 0}, {0, 1}, {1, 1}, {1, 2}}},
    // 3: S
    {{{1, 0}, {2, 0}, {0, 1}, {1, 1}},
     {{1, 0}, {1, 1}, {2, 1}, {2, 2}},
     {{1, 1}, {2, 1}, {0, 2}, {1, 2}},
     {{0, 0}, {0, 1}, {1, 1}, {1, 2}}},
    // 4: Z
    {{{0, 0}, {1, 0}, {1, 1}, {2, 1}},
     {{2, 0}, {1, 1}, {2, 1}, {1, 2}},
     {{0, 1}, {1, 1}, {1, 2}, {2, 2}},
     {{1, 0}, {0, 1}, {1, 1}, {0, 2}}},
    // 5: J
    {{{0, 0}, {0, 1}, {1, 1}, {2, 1}},
     {{1, 0}, {2, 0}, {1, 1}, {1, 2}},
     {{0, 1}, {1, 1}, {2, 1}, {2, 2}},
     {{1, 0}, {1, 1}, {0, 2}, {1, 2}}},
    // 6: L
    {{{2, 0}, {0, 1}, {1, 1}, {2, 1}},
     {{1, 0}, {1, 1}, {1, 2}, {2, 2}},
     {{0, 1}, {1, 1}, {2, 1}, {0, 2}},
     {{0, 0}, {1, 0}, {1, 1}, {1, 2}}},
};

// SRS CW wall kick offsets in screen coords (+y down): [from_rot][test 0..4][dx, dy]
constexpr int8_t kBlocksKicksJlstz[4][5][2] = {
    {{0, 0}, {-1, 0}, {-1, -1}, {0, 2}, {-1, 2}},
    {{0, 0}, {1, 0},  {1, 1},   {0, -2}, {1, -2}},
    {{0, 0}, {1, 0},  {1, -1},  {0, 2},  {1, 2}},
    {{0, 0}, {-1, 0}, {-1, 1},  {0, -2}, {-1, -2}},
};

constexpr int8_t kBlocksKicksI[4][5][2] = {
    {{0, 0}, {-2, 0}, {1, 0},  {-2, 1},  {1, -2}},
    {{0, 0}, {-1, 0}, {2, 0},  {-1, -2}, {2, 1}},
    {{0, 0}, {2, 0},  {-1, 0}, {2, -1},  {-1, 2}},
    {{0, 0}, {1, 0},  {-2, 0}, {1, 2},   {-2, -1}},
};

inline UiColor blocks_piece_color(int kind, const UiFrameContext &ctx) noexcept {
  switch (kind) {
    case 0: return ctx.col_cyan;
    case 1: return ctx.col_gold;
    case 2: return ctx.col_magenta;
    case 3: return ctx.col_green;
    case 4: return ctx.col_red;
    case 5: return UiColor(72, 138, 255);
    case 6: return ctx.col_orange;
    default: return ctx.col_slate;
  }
}

inline void blocks_fill_bag(int8_t bag[7], uint32_t &rng, uint32_t salt) noexcept {
  for (int i = 0; i < 7; ++i) bag[i] = static_cast<int8_t>(i);
  for (int i = 6; i > 0; --i) {
    const int j = static_cast<int>(xorshift32_step(rng, salt) % static_cast<uint32_t>(i + 1));
    std::swap(bag[i], bag[j]);
  }
}

inline void draw_blocks_mini_piece(Rgb565Surface &it, int box_x, int box_y, int box_w, int box_h,
                                   int kind, const UiFrameContext &ctx, bool dimmed = false) {
  if (kind < 0 || kind >= 7) return;
  int min_c = 4, max_c = -1, min_r = 4, max_r = -1;
  for (int i = 0; i < 4; ++i) {
    const int c = kBlocksShapes[kind][0][i][0];
    const int r = kBlocksShapes[kind][0][i][1];
    min_c = std::min(min_c, c);
    max_c = std::max(max_c, c);
    min_r = std::min(min_r, r);
    max_r = std::max(max_r, r);
  }
  const int span_c = max_c - min_c + 1;
  const int span_r = max_r - min_r + 1;
  const int cell = std::clamp(std::min((box_w - 8) / 4, (box_h - 6) / 2), 8, 20);
  const int px0 = box_x + (box_w - span_c * cell) / 2;
  const int py0 = box_y + (box_h - span_r * cell) / 2;
  UiColor base = blocks_piece_color(kind, ctx);
  if (dimmed) base = scale_color(base, 0.45f);
  const UiColor hi = mix_color_q8(base, ctx.col_white, 110);
  const UiColor lo = scale_color(base, 0.52f);
  for (int i = 0; i < 4; ++i) {
    const int cx_i = kBlocksShapes[kind][0][i][0] - min_c;
    const int ry_i = kBlocksShapes[kind][0][i][1] - min_r;
    render_bevel_block_cell(it, px0 + cx_i * cell, py0 + ry_i * cell, cell, base, hi, lo);
  }
}

}  // namespace

void render_game_blocks(Rgb565Surface &it, const UiFrameContext &ctx, GameArena &arena,
                        bool game_just_entered, int32_t &high_score_blocks) {
  const uint32_t now_ms = ctx.now_ms;
  auto &st = arena.blocks;

  auto pop_bag_piece = [&]() -> int8_t {
    const int8_t p = st.bag[st.bag_idx++];
    if (st.bag_idx >= 7) {
      std::memcpy(st.bag, st.next_bag, sizeof(st.bag));
      blocks_fill_bag(st.next_bag, st.rng_state, now_ms);
      st.bag_idx = 0;
    }
    return p;
  };

  auto peek_next_piece = [&]() -> int8_t {
    return st.bag[st.bag_idx];
  };

  auto spawn_piece = [&](int8_t kind) {
    st.cur_piece = kind;
    st.cur_rot = 0;
    st.cur_x = 3;
    st.cur_y = 0;
    st.last_fall_ms = now_ms;
    st.lock_start_ms = 0U;
    st.lock_resets = 0;
    if (!blocks_can_place(st.board, st.cur_piece, st.cur_rot, st.cur_x, st.cur_y)) {
      st.game_over = true;
      st.over_since_ms = now_ms;
      if (st.score > high_score_blocks) {
        high_score_blocks = st.score;
        st.is_new_high = true;
      }
      if (st.is_new_high) schedule_game_high_scores_save(now_ms);
      pending_game_sfx() = 10;
    }
  };

  auto reset_game = [&]() {
    std::memset(st.board, 0, sizeof(st.board));
    st.rng_state = (now_ms != 0U) ? (now_ms ^ 0x5B10C45EU) : 0x5B10C45EU;
    blocks_fill_bag(st.bag, st.rng_state, 17U);
    blocks_fill_bag(st.next_bag, st.rng_state, 53U);
    st.bag_idx = 0;
    st.hold_piece = -1;
    st.hold_used = false;
    st.score = 0;
    st.lines = 0;
    st.level = 1;
    st.game_over = false;
    st.is_new_high = false;
    st.over_since_ms = 0U;
    st.clearing_mask = 0U;
    st.clear_start_ms = 0U;
    game_input().clear();
    spawn_piece(pop_bag_piece());
  };

  auto lock_current_piece = [&]() {
    for (int i = 0; i < 4; ++i) {
      const int bx = st.cur_x + kBlocksShapes[st.cur_piece][st.cur_rot][i][0];
      const int by = st.cur_y + kBlocksShapes[st.cur_piece][st.cur_rot][i][1];
      if (by >= 0 && by < 20 && bx >= 0 && bx < 10) {
        st.board[by][bx] = static_cast<int8_t>(st.cur_piece + 1);
      }
    }
    st.hold_used = false;
    uint32_t mask = 0U;
    int full_cnt = 0;
    for (int r = 0; r < 20; ++r) {
      bool full = true;
      for (int c = 0; c < 10; ++c) {
        if (st.board[r][c] == 0) {
          full = false;
          break;
        }
      }
      if (full) {
        mask |= (1U << static_cast<unsigned>(r));
        ++full_cnt;
      }
    }
    if (full_cnt > 0) {
      st.clearing_mask = mask;
      st.clear_start_ms = now_ms;
      const int next_level = 1 + (st.lines + full_cnt) / 10;
      pending_game_sfx() = (full_cnt >= 4 || next_level > st.level) ? 1 : 6;
    } else {
      pending_game_sfx() = 9;
      spawn_piece(pop_bag_piece());
    }
  };

  auto try_move_x = [&](int dx) -> bool {
    if (blocks_can_place(st.board, st.cur_piece, st.cur_rot, st.cur_x + dx, st.cur_y)) {
      st.cur_x = static_cast<int8_t>(st.cur_x + dx);
      if (st.lock_start_ms != 0U && st.lock_resets < 15) {
        st.lock_start_ms = now_ms;
        st.lock_resets++;
      }
      pending_game_sfx() = 7;
      return true;
    }
    return false;
  };

  if (game_just_entered) {
    reset_game();
  }

  // Resolve active 180 ms line-clear flash
  if (!st.game_over && st.clearing_mask != 0U) {
    if (now_ms - st.clear_start_ms >= 180U) {
      uint32_t cleared_mask = 0U;
      const int cleared = blocks_clear_full_rows(st.board, cleared_mask);
      st.clearing_mask = 0U;
      if (cleared > 0) {
        st.score += blocks_guideline_clear_score(cleared, st.level);
        st.lines += cleared;
        const int next_lvl = 1 + st.lines / 10;
        if (next_lvl > st.level) {
          st.level = next_lvl;
          pending_game_sfx() = 1;
        }
        if (st.score > high_score_blocks) {
          high_score_blocks = st.score;
          st.is_new_high = true;
          schedule_game_high_scores_save(now_ms);
        }
      }
      spawn_piece(pop_bag_piece());
    }
  }

  // Drain queued touch/button inputs
  auto &qin = game_input();
  GameInputEvent ev{};
  while (qin.pop(ev)) {
    if (ev.cmd == GameInputCmd::PLAY_AGAIN) {
      if (st.game_over && (now_ms - st.over_since_ms >= 400U)) reset_game();
      continue;
    }
    if (st.game_over || st.clearing_mask != 0U) continue;
    switch (ev.cmd) {
      case GameInputCmd::LEFT:
        (void)try_move_x(-1);
        break;
      case GameInputCmd::RIGHT:
        (void)try_move_x(1);
        break;
      case GameInputCmd::ROTATE: {
        int rot = st.cur_rot;
        int px = st.cur_x;
        int py = st.cur_y;
        if (blocks_try_srs_rotate(st.board, st.cur_piece, rot, px, py)) {
          st.cur_rot = static_cast<int8_t>(rot);
          st.cur_x = static_cast<int8_t>(px);
          st.cur_y = static_cast<int8_t>(py);
          if (st.lock_start_ms != 0U && st.lock_resets < 15) {
            st.lock_start_ms = now_ms;
            st.lock_resets++;
          }
          pending_game_sfx() = 7;
        }
        break;
      }
      case GameInputCmd::HOLD:
        if (!st.hold_used) {
          const int8_t prev_hold = st.hold_piece;
          st.hold_piece = st.cur_piece;
          st.hold_used = true;
          pending_game_sfx() = 7;
          spawn_piece((prev_hold >= 0) ? prev_hold : pop_bag_piece());
        }
        break;
      case GameInputCmd::HARD_DROP: {
        int drop_rows = 0;
        while (blocks_can_place(st.board, st.cur_piece, st.cur_rot, st.cur_x, st.cur_y + 1)) {
          st.cur_y++;
          drop_rows++;
        }
        st.score += drop_rows * 2;
        if (st.score > high_score_blocks) {
          high_score_blocks = st.score;
          st.is_new_high = true;
          schedule_game_high_scores_save(now_ms);
        }
        lock_current_piece();
        break;
      }
      default:
        break;
    }
  }

  // Hold-to-repeat DAS (175 ms) / ARR (65 ms)
  if (!st.game_over && st.clearing_mask == 0U &&
      (qin.held_cmd == GameInputCmd::LEFT || qin.held_cmd == GameInputCmd::RIGHT)) {
    if (now_ms >= qin.held_since_ms && (now_ms - qin.held_since_ms >= 175U) &&
        now_ms >= qin.held_last_rep_ms && (now_ms - qin.held_last_rep_ms >= 65U)) {
      qin.held_last_rep_ms = now_ms;
      (void)try_move_x((qin.held_cmd == GameInputCmd::LEFT) ? -1 : 1);
    }
  }

  // Gravity & 350 ms lock delay
  if (!st.game_over && st.clearing_mask == 0U) {
    const uint32_t fall_ms =
        (st.level <= 1)
            ? uint32_t{750}
            : std::max<uint32_t>(90U, uint32_t{750} - static_cast<uint32_t>(std::min(11, st.level - 1)) * uint32_t{60});
    const bool grounded = !blocks_can_place(st.board, st.cur_piece, st.cur_rot, st.cur_x, st.cur_y + 1);
    if (grounded) {
      if (st.lock_start_ms == 0U) {
        st.lock_start_ms = now_ms;
      } else if (now_ms - st.lock_start_ms >= 350U) {
        lock_current_piece();
      }
    } else {
      st.lock_start_ms = 0U;
      if (now_ms >= st.last_fall_ms && (now_ms - st.last_fall_ms >= fall_ms)) {
        st.last_fall_ms = now_ms;
        st.cur_y++;
      }
    }
  }

  // Compute ghost drop Y
  int ghost_y = st.cur_y;
  if (!st.game_over && st.clearing_mask == 0U) {
    while (blocks_can_place(st.board, st.cur_piece, st.cur_rot, st.cur_x, ghost_y + 1)) {
      ghost_y++;
    }
  }

  // Unified canonical GUI across all non-IMU geometries (320x480, 720x720, 800x480..1280x800):
  // Centered [ 10x20 Well | Right HUD (NEXT, HOLD, SCORE/BEST/LV/LN) ] above one bottom 1x4 control bar.
  const auto &ly = layout();
  const GameExitGeom eg = compute_game_exit_geom(ctx.font_small);
  const int min_hit = ly.min_hit_px();
  const int ctrl_h = std::max(dp_px(44), min_hit);
  const int bot_pad = (ly.spec.corner_r > dp_px(24))
                          ? (SCREEN_H - ly.back_y + dp_px(4))
                          : std::max(dp_px(14), UiLayout::mm_to_px(2.4f));
  const int ctrl_y = SCREEN_H - bot_pad - ctrl_h;
  const int pair_gap = std::max(4, dp_px(6));
  const int row_safe = ly.band_safe_span(ctrl_y + ctrl_h / 2, ctrl_h, dp_px(10));
  const int max_deck_w = std::min(row_safe, dp_px(440));
  const int min_cluster_gap = std::max(pair_gap + dp_px(8), dp_px(16));
  const int target_cluster_gap = std::clamp(max_deck_w / 10, min_cluster_gap, dp_px(36));
  const int cluster_gap = std::max(
      pair_gap + 2,
      std::min(target_cluster_gap, max_deck_w - 4 * min_hit - 2 * pair_gap));
  const int ctrl_bw = std::max(min_hit, (max_deck_w - 2 * pair_gap - cluster_gap) / 4);

  const int stage_bot = ctrl_y - dp_px(10);
  const int col_gap = dp_px(10);
  int top_y = dp_px(12);
  int avail_h = 0, stage_safe_w = 0, side_w = 0, avail_well_w = 0;
  int cell = 10, well_w = 0, well_h = 0, total_stage_w = 0, well_x = 0, well_y = 0;
  auto solve_blocks_stage = [&](int stage_top) {
    top_y = stage_top;
    avail_h = std::max(160, stage_bot - top_y);
    stage_safe_w = ly.band_safe_span((top_y + stage_bot) / 2, avail_h, dp_px(10));
    side_w = std::clamp(dp_px(96), std::max(72, min_hit), std::min(dp_px(140), stage_safe_w / 3));
    avail_well_w = std::max(100, stage_safe_w - side_w - col_gap);
    cell = std::clamp(std::min(avail_well_w / 10, avail_h / 20), 10, dp_px(28));
    well_w = 10 * cell;
    well_h = 20 * cell;
    total_stage_w = well_w + col_gap + side_w;
    well_x = std::max(dp_px(8), (SCREEN_W - total_stage_w) / 2);
    well_y = top_y + std::max(0, (avail_h - well_h) / 2);
  };
  solve_blocks_stage(dp_px(12));
  if (well_x < eg.x1 + dp_px(10)) {
    solve_blocks_stage(eg.y1 + dp_px(6));
  }
  st.cell_px = static_cast<int16_t>(cell);

  // Well backdrop & subtle grid
  fill_rect_row_major(it, well_x, well_y, well_w, well_h, kChromeTrack);
  const UiColor grid_c = UiColor(26, 34, 46);
  for (int c = 1; c < 10; ++c) {
    fast_line(it, well_x + c * cell, well_y + 1, well_x + c * cell, well_y + well_h - 2, grid_c);
  }
  for (int r = 1; r < 20; ++r) {
    fast_hline(it, well_x + 1, well_y + r * cell, well_w - 2, grid_c);
  }
  fast_rect_outline(it, well_x - 1, well_y - 1, well_w + 2, well_h + 2, kChromeCardBorder);

  // Locked blocks + line-clear flash
  const bool flash_hi = (st.clearing_mask != 0U) && (((now_ms - st.clear_start_ms) / 45U) & 1U) == 0U;
  for (int r = 0; r < 20; ++r) {
    const bool clearing_row = ((st.clearing_mask & (1U << static_cast<unsigned>(r))) != 0U);
    for (int c = 0; c < 10; ++c) {
      const int8_t val = st.board[r][c];
      if (val <= 0) continue;
      const int bx = well_x + c * cell;
      const int by = well_y + r * cell;
      if (clearing_row) {
        const UiColor fc = flash_hi ? ctx.col_white : ctx.col_gold;
        fill_rect_row_major(it, bx + 1, by + 1, cell - 2, cell - 2, fc);
      } else {
        const UiColor base = blocks_piece_color(val - 1, ctx);
        render_bevel_block_cell(it, bx, by, cell, base,
                                mix_color_q8(base, ctx.col_white, 110), scale_color(base, 0.52f));
      }
    }
  }

  // Translucent ghost landing preview + active falling piece
  if (!st.game_over && st.clearing_mask == 0U) {
    const UiColor pcol = blocks_piece_color(st.cur_piece, ctx);
    if (ghost_y > st.cur_y) {
      for (int i = 0; i < 4; ++i) {
        const int gx = st.cur_x + kBlocksShapes[st.cur_piece][st.cur_rot][i][0];
        const int gy = ghost_y + kBlocksShapes[st.cur_piece][st.cur_rot][i][1];
        if (gy >= 0 && gy < 20 && gx >= 0 && gx < 10) {
          const int px = well_x + gx * cell;
          const int py = well_y + gy * cell;
          fill_round_rect_glass(it, px + 1, py + 1, cell - 2, cell - 2, 2.0f, pcol, 44, 28);
          fast_rect_outline(it, px + 1, py + 1, cell - 2, cell - 2, mix_color_q8(pcol, ctx.col_white, 80));
        }
      }
    }
    const UiColor hi = mix_color_q8(pcol, ctx.col_white, 115);
    const UiColor lo = scale_color(pcol, 0.52f);
    for (int i = 0; i < 4; ++i) {
      const int ax = st.cur_x + kBlocksShapes[st.cur_piece][st.cur_rot][i][0];
      const int ay = st.cur_y + kBlocksShapes[st.cur_piece][st.cur_rot][i][1];
      if (ay >= 0 && ay < 20 && ax >= 0 && ax < 10) {
        render_bevel_block_cell(it, well_x + ax * cell, well_y + ay * cell, cell, pcol, hi, lo);
      }
    }
  }

  if (!st.game_over) {
    frame_hits().add_rect(well_x, well_y, well_w, well_h, WidgetId::GAME_BOARD_TAP, kHitTap);
  }

  auto draw_ctrl_btn = [&](int bx, int by, int bw, int bh, const char *mdi, uint16_t wid, bool accent = false) {
    const UiColor bg = accent ? ui::chrome_card_bg_on() : kChromeGlassTint;
    const UiColor brd = accent ? ctx.theme_primary : kChromeCardBorder;
    render_card_box(it, bx, by, bw, bh, bg, brd, kRadiusKeyPx(), GlassVariant::Clear, ctx.col_white);
    const int icon_px = std::clamp(std::min(bw, bh) - dp_px(14), 18, dp_px(30));
    render_mdi_icon(it, mdi, bx + bw / 2, by + bh / 2, icon_px, ctx.col_white, true);
    if (!st.game_over) {
      const int pad_x = std::max(0, (min_hit - bw + 1) / 2);
      const int pad_y = std::max(0, (min_hit - bh + 1) / 2);
      const int pad = std::max(pad_x, pad_y);
      frame_hits().add_rect(bx, by, bw, bh, wid, kHitTap, 0, pad);
    }
  };

  auto draw_hold_card = [&](int hx, int hy, int hw, int hh) {
    const UiColor brd = st.hold_used ? kChromeCardBorder : ctx.theme_primary;
    render_card_box(it, hx, hy, hw, hh, kChromeGlassTint, brd, kRadiusCardPx(), GlassVariant::Clear, ctx.col_white);
    ui::shadow_print(it, hx + hw / 2, hy + dp_px(13), ctx.font_small,
                     st.hold_used ? ctx.col_slate : ctx.col_gold, UiTextAlign::CENTER, "HOLD");
    if (st.hold_piece >= 0) {
      draw_blocks_mini_piece(it, hx + 4, hy + dp_px(24), hw - 8, hh - dp_px(28),
                             st.hold_piece, ctx, st.hold_used);
    } else {
      ui::shadow_print(it, hx + hw / 2, hy + hh / 2 + dp_px(8), ctx.font_small,
                       ctx.col_slate, UiTextAlign::CENTER, "TAP");
    }
    if (!st.game_over) {
      const int pad = std::max(0, (min_hit - std::min(hw, hh) + 1) / 2);
      frame_hits().add_rect(hx, hy, hw, hh, WidgetId::GAME_CTRL_HOLD, kHitTap, 0, pad);
    }
  };

  char score_buf[20], best_buf[20], lv_buf[24], ln_buf[24];
  std::snprintf(score_buf, sizeof(score_buf), "%d", static_cast<int>(st.score));
  std::snprintf(best_buf, sizeof(best_buf), "%d", static_cast<int>(high_score_blocks));
  std::snprintf(lv_buf, sizeof(lv_buf), "LV %d", st.level);
  std::snprintf(ln_buf, sizeof(ln_buf), "%d LN", st.lines);

  // Unified right HUD column (NEXT, HOLD, SCORE/BEST/LV/LN)
  {
    const int hx = well_x + well_w + col_gap;
    const int hw = side_w;
    const int hcx = hx + hw / 2;
    const int card_gap = dp_px(8);
    const int next_h = std::clamp((well_h * 24) / 100, dp_px(56), dp_px(86));
    const int hold_h = std::clamp((well_h * 24) / 100, std::max(min_hit, dp_px(56)), dp_px(86));
    const int stats_y = well_y + next_h + hold_h + 2 * card_gap;
    const int stats_h = std::max(dp_px(84), well_y + well_h - stats_y);

    render_card_box(it, hx, well_y, hw, next_h, kChromeGlassTint, kChromeCardBorder, kRadiusCardPx(),
                    GlassVariant::Clear, ctx.col_white);
    ui::shadow_print(it, hcx, well_y + dp_px(13), ctx.font_small, ctx.col_slate, UiTextAlign::CENTER, "NEXT");
    draw_blocks_mini_piece(it, hx + 4, well_y + dp_px(22), hw - 8, next_h - dp_px(26), peek_next_piece(), ctx);

    draw_hold_card(hx, well_y + next_h + card_gap, hw, hold_h);

    render_card_box(it, hx, stats_y, hw, stats_h, kChromeGlassTint, kChromeCardBorder, kRadiusCardPx(),
                    GlassVariant::Clear, ctx.col_white);
    const int sm_h = std::max(12, kAutoFonts.small);
    const int dt_h = std::max(16, kAutoFonts.date);
    const VStackItem items[6] = {
        {sm_h, 0, -1},
        {dt_h, dp_px(2), 1},
        {sm_h, dp_px(5), 2},
        {sm_h, dp_px(2), 1},
        {sm_h, dp_px(5), 2},
        {sm_h, dp_px(2), 1},
    };
    const VStackLayout sv = solve_vstack(stats_y + dp_px(5), stats_y + stats_h - dp_px(5), items, 6, true);
    ui::shadow_print(it, hcx, sv.cy[0], ctx.font_small, ctx.col_slate, UiTextAlign::CENTER, "SCORE");
    ui::shadow_print(it, hcx, sv.cy[1], ctx.font_date, ctx.col_white, UiTextAlign::CENTER, score_buf);
    ui::shadow_print(it, hcx, sv.cy[2], ctx.font_small, ctx.col_slate, UiTextAlign::CENTER, "BEST");
    ui::shadow_print(it, hcx, sv.cy[3], ctx.font_small, ctx.col_gold, UiTextAlign::CENTER, best_buf);
    ui::shadow_print(it, hcx, sv.cy[4], ctx.font_small, ctx.col_cyan, UiTextAlign::CENTER, lv_buf);
    ui::shadow_print(it, hcx, sv.cy[5], ctx.font_small, ctx.col_slate, UiTextAlign::CENTER, ln_buf);
  }

  // Split 2-cluster gamepad deck: Left D-pad pair [ <  > ]  +  center split  +  Right Action pair [ Rotate  Drop ]
  {
    const int total_deck_w = 4 * ctrl_bw + 2 * pair_gap + cluster_gap;
    const int x_left = ctx.cx - total_deck_w / 2;
    const int x_right = x_left + 2 * ctrl_bw + pair_gap + cluster_gap;
    draw_ctrl_btn(x_left, ctrl_y, ctrl_bw, ctrl_h,
                  "mdi:chevron-left", WidgetId::GAME_CTRL_LEFT, qin.held_cmd == GameInputCmd::LEFT);
    draw_ctrl_btn(x_left + ctrl_bw + pair_gap, ctrl_y, ctrl_bw, ctrl_h,
                  "mdi:chevron-right", WidgetId::GAME_CTRL_RIGHT, qin.held_cmd == GameInputCmd::RIGHT);
    draw_ctrl_btn(x_right, ctrl_y, ctrl_bw, ctrl_h,
                  "mdi:rotate-right", WidgetId::GAME_CTRL_ROTATE, true);
    draw_ctrl_btn(x_right + ctrl_bw + pair_gap, ctrl_y, ctrl_bw, ctrl_h,
                  "mdi:arrow-collapse-down", WidgetId::GAME_CTRL_DROP, false);
  }

  render_game_exit_button(it, ctx);

  if (st.game_over) {
    char sc_str[32], bs_str[32];
    std::snprintf(sc_str, sizeof(sc_str), "Score: %d  •  LV %d", static_cast<int>(st.score), st.level);
    std::snprintf(bs_str, sizeof(bs_str), "Best: %d", static_cast<int>(high_score_blocks));
    ui::game_over_sheet(it, ctx.cx, ctx.cy,
                        st.is_new_high ? "NEW HIGH SCORE!" : "GAME OVER",
                        st.is_new_high ? ctx.col_gold : ctx.col_red,
                        sc_str, bs_str, st.is_new_high,
                        "PLAY AGAIN", ctx.font_date, ctx.font_small,
                        ctx.theme_primary, ctx.col_white, ctx.col_gold, ctx.col_slate, WidgetId::GAME_OVER_CTA);
  }
}

void render_game_drop_four(Rgb565Surface &it, const UiFrameContext &ctx, GameArena &arena,
                           bool game_just_entered, int32_t &high_score_drop_four) {
  const int cx = ctx.cx;
  const int cy = ctx.cy;
  const uint32_t now_ms = ctx.now_ms;
  auto &st = arena.drop4;
  const auto &ly = layout();
  const int min_hit = ly.min_hit_px();

  // Top header row: top-left < Exit + [ 1P AI | 2P ] toggle (centered on wide/square panels, side-by-side on narrow portrait)
  const GameExitGeom eg = compute_game_exit_geom(ctx.font_small);
  const int toggle_h = std::max(eg.h, ly.min_row_hit_px());
  const int toggle_cy = std::max(eg.cy, eg.y0 + toggle_h / 2);
  const int pref_w = std::min({dp_px(244), ly.band_safe_span(toggle_cy, toggle_h, dp_px(14)), ly.max_content_w()});
  const int min_left = eg.x1 + dp_px(10);
  const int max_right = SCREEN_W - eg.x0;
  int toggle_w = pref_w;
  int toggle_cx = cx;
  if (cx - pref_w / 2 < min_left) {
    toggle_w = std::max(2 * min_hit + dp_px(6), std::min(pref_w, max_right - min_left));
    toggle_cx = min_left + toggle_w / 2;
  }
  const int status_y = toggle_cy + toggle_h / 2 + dp_px(14);

  const int hud_y = game_hud_footer_y();
  const int avail_top = status_y + dp_px(14);
  const int avail_bot = hud_y - dp_px(20);
  const int avail_h = std::max(dp_px(140), avail_bot - avail_top);
  const int side_pad = ly.is_round ? dp_px(10) : std::max(3, dp_px(4));
  const int avail_w = ly.band_safe_span((avail_top + avail_bot) / 2, avail_h, side_pad);

  // Authentic horizontal 7x6 Connect Four rack proportions (col_w >= row_h, board_w > board_h)
  // across narrow portrait (320x480), square (720x720), and wide (800x480..1280x800) displays.
  const int row_h_avail = std::clamp((avail_h - dp_px(20)) / 6, 22, dp_px(68));
  const int max_col_w = std::min((row_h_avail * 6) / 5, dp_px(76));
  const int col_w = std::clamp(avail_w / 7, 24, max_col_w);
  const int row_h = std::clamp(std::min(row_h_avail, (col_w * 91 + 50) / 100), 22, col_w);
  const int board_pad_y = std::max(4, row_h / 10);

  const int board_w = 7 * col_w;
  const int board_h = 6 * row_h + 2 * board_pad_y;
  const int board_x = (SCREEN_W - board_w) / 2;
  const int board_y = avail_top + std::max(dp_px(8), (avail_h - board_h) / 2);
  const int disc_r = std::max(8, (row_h * 41) / 100);

  st.board_x = static_cast<int16_t>(board_x);
  st.board_y = static_cast<int16_t>(board_y);
  st.board_w = static_cast<int16_t>(board_w);
  st.board_h = static_cast<int16_t>(board_h);
  st.col_w = static_cast<int16_t>(col_w);

  auto row_center_y = [&](int r) -> float {
    return static_cast<float>(board_y + board_pad_y + r * row_h + row_h / 2);
  };

  auto reset_board = [&](bool keep_streak) {
    std::memset(st.board, 0, sizeof(st.board));
    st.cur_player = 1U;
    st.hover_col = -1;
    st.p1_moves = 0;
    st.winner = 0U;
    st.is_draw = false;
    st.falling = false;
    st.ai_thinking = false;
    st.ai_ready_ms = 0U;
    st.last_phys_ms = now_ms;
    st.over_since_ms = 0U;
    st.win_since_ms = 0U;
    st.is_new_high = false;
    if (!keep_streak) {
      st.ai_streak = 0;
      st.streak_score = 0;
    }
  };

  auto start_drop_in_col = [&](int col) -> bool {
    if (col < 0 || col >= 7 || st.falling || st.winner != 0U || st.is_draw) return false;
    int target_r = -1;
    for (int r = 5; r >= 0; --r) {
      if (st.board[r][col] == 0U) {
        target_r = r;
        break;
      }
    }
    if (target_r < 0) return false;
    st.hover_col = -1;
    st.falling = true;
    st.fall_col = col;
    st.fall_target_row = target_r;
    st.fall_player = st.cur_player;
    st.fall_y = static_cast<float>(board_y - disc_r);
    st.fall_vy = 0.0f;
    st.bounce_count = 0;
    if (st.cur_player == 1U) st.p1_moves++;
    pending_game_sfx() = 7;
    return true;
  };

  if (game_just_entered) {
    st.mode_2p = false;
    st.rng_state = (now_ms != 0U) ? (now_ms ^ 0xD40F0417U) : 0xD40F0417U;
    reset_board(false);
    game_input().clear();
  }

  // Drain input events
  GameInputEvent ev{};
  while (game_input().pop(ev)) {
    if (ev.cmd == GameInputCmd::MODE_AI) {
      if (st.mode_2p) {
        st.mode_2p = false;
        reset_board(false);
        pending_game_sfx() = 7;
      }
    } else if (ev.cmd == GameInputCmd::MODE_2P) {
      if (!st.mode_2p) {
        st.mode_2p = true;
        reset_board(false);
        pending_game_sfx() = 7;
      }
    } else if (ev.cmd == GameInputCmd::PLAY_AGAIN) {
      if ((st.winner != 0U || st.is_draw) && (now_ms - st.over_since_ms >= 400U)) {
        const bool keep = (!st.mode_2p && (st.winner == 1U || st.is_draw));
        reset_board(keep);
      }
    } else if (ev.cmd == GameInputCmd::COL_TAP) {
      if (!st.falling && !st.ai_thinking && st.winner == 0U && !st.is_draw) {
        if (st.mode_2p || st.cur_player == 1U) {
          (void)start_drop_in_col(static_cast<int>(ev.param));
        }
      }
    }
  }

  float dt = (st.last_phys_ms == 0U || now_ms < st.last_phys_ms)
                 ? 0.04f
                 : static_cast<float>(now_ms - st.last_phys_ms) * 0.001f;
  st.last_phys_ms = now_ms;
  dt = std::clamp(dt, 0.012f, 0.075f);

  // Animate gravity drop + micro-bounce physics
  if (st.falling) {
    const float gravity = static_cast<float>(row_h) * 44.0f;
    const float target_y = row_center_y(st.fall_target_row);
    st.fall_vy += gravity * dt;
    st.fall_y += st.fall_vy * dt;
    if (st.fall_y >= target_y) {
      st.fall_y = target_y;
      if (st.bounce_count < 2 && st.fall_vy > static_cast<float>(row_h) * 2.2f) {
        st.fall_vy = -st.fall_vy * 0.34f;
        st.bounce_count++;
        if (st.bounce_count == 1) pending_game_sfx() = 9;
      } else {
        st.falling = false;
        st.board[st.fall_target_row][st.fall_col] = st.fall_player;
        if (st.bounce_count == 0) pending_game_sfx() = 9;

        const int w = drop4_find_winner(st.board, st.win_cells);
        if (w != 0) {
          st.winner = static_cast<uint8_t>(w);
          st.over_since_ms = now_ms;
          st.win_since_ms = now_ms;
          if (!st.mode_2p) {
            if (w == 1) {
              st.ai_streak++;
              const int eff_bonus = std::max(0, (21 - st.p1_moves) * 15);
              st.streak_score += 100 * st.ai_streak + eff_bonus;
              if (st.streak_score > high_score_drop_four) {
                high_score_drop_four = st.streak_score;
                st.is_new_high = true;
                schedule_game_high_scores_save(now_ms);
              }
              pending_game_sfx() = 1;
            } else {
              pending_game_sfx() = 10;
            }
          } else {
            pending_game_sfx() = 1;
          }
        } else {
          bool full = true;
          for (int c = 0; c < 7; ++c) {
            if (st.board[0][c] == 0U) {
              full = false;
              break;
            }
          }
          if (full) {
            st.is_draw = true;
            st.over_since_ms = now_ms;
            pending_game_sfx() = 6;
          } else {
            st.cur_player = (st.cur_player == 1U) ? 2U : 1U;
            if (!st.mode_2p && st.cur_player == 2U) {
              st.ai_thinking = true;
              st.ai_ready_ms = now_ms + 260U;
            }
          }
        }
      }
    }
  } else if (st.ai_thinking && now_ms >= st.ai_ready_ms && st.winner == 0U && !st.is_draw) {
    st.ai_thinking = false;
    const int ai_col = drop4_choose_ai_col(st.board, st.ai_streak, st.rng_state);
    if (ai_col >= 0) {
      (void)start_drop_in_col(ai_col);
    }
  }

  // Mode toggle ("1P AI" | "2P")
  ui::segmented_toggle(it, toggle_cx, toggle_cy, toggle_w, toggle_h,
                       "1P AI", "2P", st.mode_2p, ctx.font_small,
                       ctx.theme_primary, ctx.col_white, ctx.col_slate,
                       WidgetId::GAME_MODE_AI, WidgetId::GAME_MODE_2P);

  // Turn / streak status line
  const bool turn_p1 = (st.cur_player == 1U);
  const UiColor p1_col = ctx.col_gold;
  const UiColor p2_col = ctx.col_red;
  char status_buf[48];
  UiColor status_col = turn_p1 ? p1_col : p2_col;
  if (st.winner != 0U) {
    if (st.mode_2p) {
      std::snprintf(status_buf, sizeof(status_buf), "PLAYER %d WINS!", static_cast<int>(st.winner));
    } else {
      std::snprintf(status_buf, sizeof(status_buf), "%s", (st.winner == 1U) ? "YOU WIN!" : "AI WINS!");
    }
    status_col = (st.winner == 1U) ? p1_col : p2_col;
  } else if (st.is_draw) {
    std::snprintf(status_buf, sizeof(status_buf), "DRAW GAME");
    status_col = ctx.col_cyan;
  } else if (st.mode_2p) {
    std::snprintf(status_buf, sizeof(status_buf), "PLAYER %d TURN", turn_p1 ? 1 : 2);
  } else if (st.ai_thinking) {
    std::snprintf(status_buf, sizeof(status_buf), "AI THINKING...");
  } else if (st.ai_streak > 0) {
    std::snprintf(status_buf, sizeof(status_buf), "YOUR TURN  •  STREAK %d", st.ai_streak);
  } else {
    std::snprintf(status_buf, sizeof(status_buf), "YOUR TURN");
  }
  ui::shadow_print(it, cx, status_y, ctx.font_small, status_col, UiTextAlign::CENTER, status_buf);

  auto draw_disc = [&](int dx, int dy, uint8_t player) {
    const UiColor base = (player == 1U) ? p1_col : p2_col;
    const UiColor hi = (player == 1U) ? UiColor(255, 245, 168) : UiColor(255, 152, 152);
    const UiColor lo = scale_color(base, 0.58f);
    fast_filled_circle_aa(it, dx, dy, disc_r, base);
    fast_circle_aa(it, dx, dy, static_cast<float>(disc_r), lo, 1.4f);
    fast_circle_aa(it, dx, dy, static_cast<float>(std::max(4, (disc_r * 70) / 100)), hi, 1.2f);
    fast_filled_circle_aa(it, dx - disc_r / 3, dy - disc_r / 3, std::max(2, disc_r / 5), hi);
  };

  const bool aim_active = (st.hover_col >= 0 && st.hover_col < 7 && st.winner == 0U &&
                           !st.is_draw && !st.falling && !st.ai_thinking &&
                           (st.mode_2p || st.cur_player == 1U));
  int preview_r = -1;
  if (aim_active) {
    for (int r = 5; r >= 0; --r) {
      if (st.board[r][st.hover_col] == 0U) {
        preview_r = r;
        break;
      }
    }
  }

  // Draw protruding top of falling disc (or aim-preview disc) BEHIND the perforated board frame
  if (st.falling && st.fall_y < static_cast<float>(board_y + disc_r)) {
    const int fx = board_x + st.fall_col * col_w + col_w / 2;
    draw_disc(fx, static_cast<int>(std::round(st.fall_y)), st.fall_player);
  } else if (aim_active && preview_r >= 0) {
    const int px = board_x + st.hover_col * col_w + col_w / 2;
    const int py = std::max(status_y + dp_px(10) + disc_r / 2, board_y - disc_r / 2 - dp_px(2));
    draw_disc(px, py, st.cur_player);
  }

  // Cobalt vertical board frame + subtle tabletop support feet
  const UiColor frame_bg(24, 52, 118);
  const UiColor frame_brd(64, 112, 198);
  const UiColor slot_hole(11, 16, 26);
  const UiColor slot_rim(16, 36, 86);
  const float br = static_cast<float>(kRadiusCardPx());
  if (avail_bot - (board_y + board_h) >= dp_px(6)) {
    const int foot_w = std::max(10, col_w / 3);
    const int foot_h = std::clamp(dp_px(6), 4, avail_bot - (board_y + board_h));
    const int foot_y = board_y + board_h - 2;
    const UiColor foot_bg(18, 42, 98);
    fill_round_rect_aa(it, board_x + dp_px(4), foot_y, foot_w, foot_h + 2, 3.0f, foot_bg);
    stroke_round_rect_aa(it, board_x + dp_px(4), foot_y, foot_w, foot_h + 2, 3.0f, frame_brd, frame_brd, 1);
    fill_round_rect_aa(it, board_x + board_w - dp_px(4) - foot_w, foot_y, foot_w, foot_h + 2, 3.0f, foot_bg);
    stroke_round_rect_aa(it, board_x + board_w - dp_px(4) - foot_w, foot_y, foot_w, foot_h + 2, 3.0f, frame_brd, frame_brd, 1);
  }
  fill_round_rect_aa(it, board_x, board_y, board_w, board_h, br, frame_bg);
  if (aim_active) {
    const UiColor tint_c = (preview_r >= 0) ? (turn_p1 ? p1_col : p2_col) : ctx.col_slate;
    fill_round_rect_glass(it, board_x + st.hover_col * col_w + 2, board_y + 2,
                          col_w - 4, board_h - 4, 4.0f, tint_c, 30, 18);
  }
  stroke_round_rect_aa(it, board_x, board_y, board_w, board_h, br, frame_brd, frame_brd, 1);

  const int fall_iy = static_cast<int>(std::round(st.fall_y));
  const UiColor fall_base = (st.fall_player == 1U) ? p1_col : p2_col;
  const UiColor fall_hi = (st.fall_player == 1U) ? UiColor(255, 245, 168) : UiColor(255, 152, 152);
  const int r2_hole = disc_r * disc_r;

  for (int r = 0; r < 6; ++r) {
    const int cy_cell = board_y + board_pad_y + r * row_h + row_h / 2;
    for (int c = 0; c < 7; ++c) {
      const int cx_cell = board_x + c * col_w + col_w / 2;
      fast_filled_circle_aa(it, cx_cell, cy_cell, disc_r + 1, slot_rim);
      const uint8_t cell_v = st.board[r][c];
      if (cell_v != 0U) {
        // Skip empty slot_hole fill underneath opaque placed discs (zero redundant overdraw)
        draw_disc(cx_cell, cy_cell, cell_v);
      } else {
        fast_filled_circle_aa(it, cx_cell, cy_cell, disc_r, slot_hole);
        // Perforated Z-order: falling disc is visible strictly through circular empty slot cutouts
        if (st.falling && c == st.fall_col && std::abs(fall_iy - cy_cell) < 2 * disc_r) {
          for (int dy = -disc_r; dy <= disc_r; ++dy) {
            const int y = cy_cell + dy;
            const int fdy = y - fall_iy;
            if (std::abs(fdy) > disc_r) continue;
            const int rem_h = r2_hole - dy * dy;
            const int rem_f = r2_hole - fdy * fdy;
            const int hw = static_cast<int>(std::sqrt(static_cast<float>(std::min(rem_h, rem_f))));
            if (hw > 0) {
              const UiColor span_c = (fdy < -(disc_r / 3)) ? mix_color_q8(fall_base, fall_hi, 85) : fall_base;
              fast_hline(it, cx_cell - hw, y, 2 * hw + 1, span_c);
            }
          }
        } else if (aim_active && c == st.hover_col && r == preview_r) {
          fast_circle_aa(it, cx_cell, cy_cell, static_cast<float>(disc_r - 2),
                         turn_p1 ? p1_col : p2_col, 1.8f);
        }
      }
    }
  }

  // Winning 4-in-a-row ring highlight (pulses 1.2 s then settles static so screen drops to 0 FPS)
  if (st.winner != 0U) {
    const bool pulsing = (now_ms - st.win_since_ms < 1200U);
    const UiColor ring_c = pulsing
        ? mix_color_q8(ctx.col_gold, ctx.col_white,
                       static_cast<int>((0.5f + 0.5f * fast_sin(static_cast<float>(now_ms % 6283U) * 0.008f)) * 255.0f))
        : ctx.col_gold;
    for (int i = 0; i < 4; ++i) {
      const int wr = st.win_cells[i][0];
      const int wc = st.win_cells[i][1];
      if (wr >= 0 && wr < 6 && wc >= 0 && wc < 7) {
        const int wx = board_x + wc * col_w + col_w / 2;
        const int wy = board_y + board_pad_y + wr * row_h + row_h / 2;
        fast_circle_aa(it, wx, wy, static_cast<float>(disc_r + 2), ring_c, 2.4f);
        fast_circle_aa(it, wx, wy, static_cast<float>(disc_r - 1), ctx.col_white, 1.4f);
      }
    }
  }

  // Register full-column non-overlapping aim/release targets while round is live
  const bool round_over = (st.winner != 0U || st.is_draw);
  if (!round_over) {
    const int col_pad = (col_w >= min_hit) ? 0 : std::max(0, (min_hit - col_w + 1) / 2);
    for (int c = 0; c < 7; ++c) {
      frame_hits().add_rect(board_x + c * col_w, board_y, col_w, board_h,
                            WidgetId::GAME_COL,
                            kHitTap, static_cast<int16_t>(c), col_pad,
                            static_cast<int8_t>(c), WidgetPart::Primary);
    }
  }

  char hud_buf[64];
  if (st.mode_2p) {
    std::snprintf(hud_buf, sizeof(hud_buf), "2P Pass & Play  •  Best AI: %d",
                  static_cast<int>(high_score_drop_four));
  } else {
    std::snprintf(hud_buf, sizeof(hud_buf), "Streak: %d  •  Pts: %d  •  Best: %d",
                  st.ai_streak, static_cast<int>(st.streak_score), static_cast<int>(high_score_drop_four));
  }
  render_game_hud_footer(it, cx, hud_buf, ctx.font_small, ctx.col_gold);
  render_game_exit_button(it, ctx);

  if (round_over) {
    const char *title = "DRAW!";
    UiColor tcol = ctx.col_cyan;
    const char *cta = "PLAY AGAIN";
    char sc_str[40], bs_str[32];
    if (st.mode_2p) {
      if (st.winner == 1U) {
        title = "PLAYER 1 WINS!";
        tcol = p1_col;
      } else if (st.winner == 2U) {
        title = "PLAYER 2 WINS!";
        tcol = p2_col;
      }
      std::snprintf(sc_str, sizeof(sc_str), "2P Match Complete");
      std::snprintf(bs_str, sizeof(bs_str), "AI Best: %d", static_cast<int>(high_score_drop_four));
    } else {
      if (st.winner == 1U) {
        title = st.is_new_high ? "NEW BEST STREAK!" : "YOU WIN!";
        tcol = ctx.col_gold;
        cta = "NEXT ROUND";
      } else if (st.winner == 2U) {
        title = "AI WINS!";
        tcol = ctx.col_red;
      }
      std::snprintf(sc_str, sizeof(sc_str), "Streak %d  •  Pts: %d",
                    st.ai_streak, static_cast<int>(st.streak_score));
      std::snprintf(bs_str, sizeof(bs_str), "Best: %d", static_cast<int>(high_score_drop_four));
    }
    ui::game_over_sheet(it, cx, cy, title, tcol, sc_str, bs_str, st.is_new_high,
                        cta, ctx.font_date, ctx.font_small,
                        ctx.theme_primary, ctx.col_white, ctx.col_gold, ctx.col_slate, WidgetId::GAME_OVER_CTA);
  }
}

// ==============================================================================
// 7. Drop Four Alpha-Beta AI Helpers
// ==============================================================================
namespace {

inline int drop4_landing_row(const uint8_t board[6][7], int col) noexcept {
  if (col < 0 || col >= 7) return -1;
  for (int r = 5; r >= 0; --r) {
    if (board[r][col] == 0U) return r;
  }
  return -1;
}

inline int drop4_score_window(uint8_t a, uint8_t b, uint8_t c, uint8_t d) noexcept {
  int ai = 0, hu = 0, em = 0;
  const uint8_t vals[4] = {a, b, c, d};
  for (uint8_t v : vals) {
    if (v == 2U) ++ai;
    else if (v == 1U) ++hu;
    else ++em;
  }
  if (ai == 4) return 10000;
  if (hu == 4) return -10000;
  if (ai == 3 && em == 1) return 45;
  if (ai == 2 && em == 2) return 7;
  if (hu == 3 && em == 1) return -55;
  if (hu == 2 && em == 2) return -6;
  return 0;
}

int drop4_evaluate_board(const uint8_t board[6][7]) noexcept {
  int score = 0;
  // Strong center-column preference
  for (int r = 0; r < 6; ++r) {
    if (board[r][3] == 2U) score += 6;
    else if (board[r][3] == 1U) score -= 6;
    if (board[r][2] == 2U || board[r][4] == 2U) score += 2;
  }
  // Horizontal
  for (int r = 0; r < 6; ++r) {
    for (int c = 0; c < 4; ++c) {
      score += drop4_score_window(board[r][c], board[r][c + 1], board[r][c + 2], board[r][c + 3]);
    }
  }
  // Vertical
  for (int c = 0; c < 7; ++c) {
    for (int r = 0; r < 3; ++r) {
      score += drop4_score_window(board[r][c], board[r + 1][c], board[r + 2][c], board[r + 3][c]);
    }
  }
  // Diag down-right
  for (int r = 0; r < 3; ++r) {
    for (int c = 0; c < 4; ++c) {
      score += drop4_score_window(board[r][c], board[r + 1][c + 1], board[r + 2][c + 2], board[r + 3][c + 3]);
    }
  }
  // Diag up-right
  for (int r = 3; r < 6; ++r) {
    for (int c = 0; c < 4; ++c) {
      score += drop4_score_window(board[r][c], board[r - 1][c + 1], board[r - 2][c + 2], board[r - 3][c + 3]);
    }
  }
  return score;
}

int drop4_minimax(uint8_t board[6][7], int depth, int alpha, int beta, bool maximizing) noexcept {
  static constexpr int kColOrder[7] = {3, 2, 4, 1, 5, 0, 6};
  const int w = drop4_find_winner(board, nullptr);
  if (w == 2) return 100000 + depth;
  if (w == 1) return -100000 - depth;

  bool any_move = false;
  for (int c = 0; c < 7; ++c) {
    if (board[0][c] == 0U) {
      any_move = true;
      break;
    }
  }
  if (!any_move) return 0;
  if (depth <= 0) return drop4_evaluate_board(board);

  if (maximizing) {
    int best = -1000000;
    for (int col : kColOrder) {
      const int r = drop4_landing_row(board, col);
      if (r < 0) continue;
      board[r][col] = 2U;
      const int val = drop4_minimax(board, depth - 1, alpha, beta, false);
      board[r][col] = 0U;
      if (val > best) best = val;
      if (best > alpha) alpha = best;
      if (alpha >= beta) break;
    }
    return best;
  } else {
    int best = 1000000;
    for (int col : kColOrder) {
      const int r = drop4_landing_row(board, col);
      if (r < 0) continue;
      board[r][col] = 1U;
      const int val = drop4_minimax(board, depth - 1, alpha, beta, true);
      board[r][col] = 0U;
      if (val < best) best = val;
      if (best < beta) beta = best;
      if (alpha >= beta) break;
    }
    return best;
  }
}

}  // namespace

// ==============================================================================
// 8. Exported Pure Game Logic Helpers (No-IMU Builds)
// ==============================================================================
bool blocks_can_place(const int8_t board[20][10], int kind, int rot, int px, int py) noexcept {
  if (kind < 0 || kind >= 7) return false;
  const int r_idx = ((rot % 4) + 4) % 4;
  for (int i = 0; i < 4; ++i) {
    const int x = px + kBlocksShapes[kind][r_idx][i][0];
    const int y = py + kBlocksShapes[kind][r_idx][i][1];
    if (x < 0 || x >= 10 || y >= 20) return false;
    if (y >= 0 && board[y][x] != 0) return false;
  }
  return true;
}

bool blocks_try_srs_rotate(const int8_t board[20][10], int kind, int &rot, int &px, int &py) noexcept {
  if (kind < 0 || kind >= 7) return false;
  const int from_rot = ((rot % 4) + 4) % 4;
  const int to_rot = (from_rot + 1) % 4;
  if (kind == 1) {  // O-piece
    rot = to_rot;
    return true;
  }
  const auto &kicks = (kind == 0) ? kBlocksKicksI[from_rot] : kBlocksKicksJlstz[from_rot];
  for (int t = 0; t < 5; ++t) {
    const int nx = px + kicks[t][0];
    const int ny = py + kicks[t][1];
    if (blocks_can_place(board, kind, to_rot, nx, ny)) {
      rot = to_rot;
      px = nx;
      py = ny;
      return true;
    }
  }
  return false;
}

int blocks_clear_full_rows(int8_t board[20][10], uint32_t &out_mask) noexcept {
  out_mask = 0U;
  int cleared = 0;
  int dst_r = 19;
  for (int src_r = 19; src_r >= 0; --src_r) {
    bool full = true;
    for (int c = 0; c < 10; ++c) {
      if (board[src_r][c] == 0) {
        full = false;
        break;
      }
    }
    if (full) {
      out_mask |= (1U << static_cast<unsigned>(src_r));
      ++cleared;
    } else {
      if (dst_r != src_r) {
        std::memcpy(board[dst_r], board[src_r], 10);
      }
      --dst_r;
    }
  }
  for (int r = dst_r; r >= 0; --r) {
    std::memset(board[r], 0, 10);
  }
  return cleared;
}

int blocks_guideline_clear_score(int lines_cleared, int level) noexcept {
  const int lv = std::max(1, level);
  switch (lines_cleared) {
    case 1: return 100 * lv;
    case 2: return 300 * lv;
    case 3: return 500 * lv;
    case 4: return 800 * lv;
    default: return (lines_cleared > 4) ? (800 * lv) : 0;
  }
}

int drop4_find_winner(const uint8_t board[6][7], int out_cells[4][2]) noexcept {
  static constexpr int DIRS[4][2] = {{0, 1}, {1, 0}, {1, 1}, {-1, 1}};
  for (int r = 0; r < 6; ++r) {
    for (int c = 0; c < 7; ++c) {
      const uint8_t p = board[r][c];
      if (p == 0U) continue;
      for (const auto &d : DIRS) {
        const int r3 = r + 3 * d[0];
        const int c3 = c + 3 * d[1];
        if (r3 < 0 || r3 >= 6 || c3 < 0 || c3 >= 7) continue;
        if (board[r + d[0]][c + d[1]] == p &&
            board[r + 2 * d[0]][c + 2 * d[1]] == p &&
            board[r3][c3] == p) {
          if (out_cells != nullptr) {
            for (int k = 0; k < 4; ++k) {
              out_cells[k][0] = r + k * d[0];
              out_cells[k][1] = c + k * d[1];
            }
          }
          return static_cast<int>(p);
        }
      }
    }
  }
  return 0;
}

int drop4_choose_ai_col(const uint8_t board[6][7], int streak, uint32_t &rng_state) noexcept {
  static constexpr int kColOrder[7] = {3, 2, 4, 1, 5, 0, 6};
  uint8_t tmp[6][7]{};
  std::memcpy(tmp, board, sizeof(tmp));

  // 1. Always take an immediate winning move
  for (int col : kColOrder) {
    const int r = drop4_landing_row(tmp, col);
    if (r < 0) continue;
    tmp[r][col] = 2U;
    const bool win = (drop4_find_winner(tmp, nullptr) == 2);
    tmp[r][col] = 0U;
    if (win) return col;
  }

  // 2. Always block an immediate opponent 3-in-a-row threat
  for (int col : kColOrder) {
    const int r = drop4_landing_row(tmp, col);
    if (r < 0) continue;
    tmp[r][col] = 1U;
    const bool opp_win = (drop4_find_winner(tmp, nullptr) == 1);
    tmp[r][col] = 0U;
    if (opp_win) return col;
  }

  // 3. Adaptive alpha-beta search (streak 0: depth 3, streak 1: depth 4, streak 2+: depth 5)
  const int depth = (streak <= 0) ? 3 : ((streak == 1) ? 4 : 5);
  int best_col = -1;
  int best_val = -2000000;
  int valid_cols[7]{};
  int valid_vals[7]{};
  int n_valid = 0;

  for (int col : kColOrder) {
    const int r = drop4_landing_row(tmp, col);
    if (r < 0) continue;
    tmp[r][col] = 2U;
    const int val = drop4_minimax(tmp, depth - 1, -2000000, 2000000, false);
    tmp[r][col] = 0U;
    valid_cols[n_valid] = col;
    valid_vals[n_valid] = val;
    n_valid++;
    if (val > best_val) {
      best_val = val;
      best_col = col;
    }
  }

  // Friendly variety on streak 0 when multiple non-critical moves are near-tied
  if (streak <= 0 && n_valid > 1 && best_val > -50000 && best_val < 50000) {
    int tied[7]{};
    int n_tied = 0;
    for (int i = 0; i < n_valid; ++i) {
      if (valid_vals[i] >= best_val - 6) {
        tied[n_tied++] = valid_cols[i];
      }
    }
    if (n_tied > 1) {
      const uint32_t rv = xorshift32_step(rng_state, 0x31U);
      best_col = tied[rv % static_cast<uint32_t>(n_tied)];
    }
  }
  return best_col;
}

#endif  // LATTER_HAS_GAMES && !LATTER_HAS_IMU

}  // namespace latter_ui
