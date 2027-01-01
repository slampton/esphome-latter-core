#include "games_internal.h"
#include "latter_tlv.h"
#include "ui_pages.h"
#include "ui_app_module.h"
#include "ui_touch_engine.h"
#include "touch_dispatch_internal.h"
#include "audio_router.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace latter_ui {
using namespace latter_core;

namespace {

#if LATTER_HAS_GAMES
inline constexpr const char *kGamesNvsKey = "latter_games";
inline constexpr uint32_t kGamesNvsMagic = 0x4C475456U;  // "LGTV"
inline constexpr uint16_t kGamesNvsVersion = 1U;

struct GamesHighScoresStore {
  bool loaded{false};
  bool dirty{false};
  uint32_t dirty_since_ms{0U};
  uint32_t saved_crc{0U};
  bool has_saved{false};
  int32_t scores[GameId::COUNT]{};  // index = game_id - 1
};

GamesHighScoresStore &games_scores_store() noexcept {
  static GamesHighScoresStore s{};
  return s;
}

void ensure_game_high_scores_loaded() noexcept {
  auto &st = games_scores_store();
  if (st.loaded) return;
  st.loaded = true;
  std::vector<uint8_t> blob;
  if (!nvs_load_private_blob(kGamesNvsKey, blob) || blob.size() < kTlvHeaderBytes) {
    return;
  }
  uint32_t stored_crc = 0U;
  TlvReader r(blob.data(), blob.size());
  if (!r.validate_header(kGamesNvsMagic, kGamesNvsVersion, nullptr, &stored_crc)) {
    return;
  }
  uint16_t tag = 0U;
  uint16_t vlen = 0U;
  const uint8_t *vptr = nullptr;
  while (r.next(tag, vptr, vlen)) {
    if (tag >= 1U && tag <= static_cast<uint16_t>(GameId::COUNT) && vlen == 4U) {
      const int32_t v = tlv_read_i32_le(vptr);
      if (v >= 0) st.scores[tag - 1U] = v;
    }
  }
  st.saved_crc = stored_crc;
  st.has_saved = true;
}

bool save_game_high_scores_now() noexcept {
  auto &st = games_scores_store();
  ensure_game_high_scores_loaded();
  st.dirty = false;
  std::vector<uint8_t> buf;
  buf.reserve(64U);
  TlvWriter w(buf);
  w.begin(kGamesNvsMagic, kGamesNvsVersion, 0U);
  for (int i = 0; i < GameId::COUNT; ++i) {
    w.put_i32(static_cast<uint16_t>(i + 1), st.scores[i]);
  }
  w.finalize();
  if (buf.size() < kTlvHeaderBytes) return false;
  const uint32_t crc = tlv_read_u32_le(buf.data() + 8);
  if (st.has_saved && st.saved_crc == crc) return true;
  if (nvs_save_private_blob(kGamesNvsKey, buf.data(), buf.size())) {
    st.saved_crc = crc;
    st.has_saved = true;
    return true;
  }
  return false;
}

int32_t &game_high_score_slot(int game_id) noexcept {
  ensure_game_high_scores_loaded();
  const int idx = std::clamp(game_id, 1, GameId::COUNT) - 1;
  return games_scores_store().scores[idx];
}

GameArena *&game_arena_slot() noexcept {
  static GameArena *s_ptr = nullptr;
  return s_ptr;
}
#endif

}  // namespace

int32_t get_game_high_score(int game_id) noexcept {
#if LATTER_HAS_GAMES
  if (game_id < 1 || game_id > GameId::COUNT) return 0;
  ensure_game_high_scores_loaded();
  return games_scores_store().scores[game_id - 1];
#else
  (void)game_id;
  return 0;
#endif
}

void set_game_high_score(int game_id, int32_t score) noexcept {
#if LATTER_HAS_GAMES
  if (game_id < 1 || game_id > GameId::COUNT) return;
  ensure_game_high_scores_loaded();
  const int32_t clamped = std::max<int32_t>(0, score);
  auto &slot = games_scores_store().scores[game_id - 1];
  if (slot != clamped) {
    slot = clamped;
    games_scores_store().dirty = true;
  }
#else
  (void)game_id;
  (void)score;
#endif
}

void schedule_game_high_scores_save(uint32_t now_ms) noexcept {
#if LATTER_HAS_GAMES
  auto &st = games_scores_store();
  if (!st.dirty) {
    st.dirty = true;
    st.dirty_since_ms = now_ms;
  }
#else
  (void)now_ms;
#endif
}

bool flush_game_high_scores_if_dirty() noexcept {
#if LATTER_HAS_GAMES
  if (!games_scores_store().dirty) return false;
  return save_game_high_scores_now();
#else
  return false;
#endif
}

void reset_game_high_scores_for_test() noexcept {
#if LATTER_HAS_GAMES
  games_scores_store() = GamesHighScoresStore{};
#endif
}

#if LATTER_HAS_GAMES

GameArena *acquire_game_arena() noexcept {
  auto *&ptr = game_arena_slot();
  if (ptr == nullptr) {
    ptr = static_cast<GameArena *>(ui_psram_calloc(1, sizeof(GameArena)));
  }
  return ptr;
}

GameArena *peek_game_arena() noexcept {
  return game_arena_slot();
}

bool &game_imu_retare_flag() noexcept {
  static bool flag = false;
  return flag;
}

// ==============================================================================
// 2. Shared Procedural Sprites (Active Games & Games Launcher Previews)
// ==============================================================================
#if LATTER_HAS_IMU
void render_glass_marble(Rgb565Surface &it, int bx, int by, int br,
                         UiColor base_col, UiColor hi_col,
                         int sh_x, int sh_y) {
  if (br <= 1) return;
  if (br >= 4) {
    fast_filled_circle_aa(it, bx + sh_x, by + sh_y, br, UiColor(10, 14, 20));
  }
  fast_filled_circle_aa(it, bx, by, br, base_col);
  fast_circle_aa(it, bx, by, static_cast<float>(br), UiColor(14, 18, 24), 1.1f);
  if (br >= 6) {
    const UiColor rim_shade(static_cast<uint8_t>((base_col.r * 170) >> 8),
                            static_cast<uint8_t>((base_col.g * 170) >> 8),
                            static_cast<uint8_t>((base_col.b * 170) >> 8));
    fast_circle_aa(it, bx, by, static_cast<float>(br - 1), rim_shade, 1.0f);
  }
  if (br >= 8) {
    fast_circle_aa(it, bx - 1, by - 1, static_cast<float>(br / 2), hi_col, 1.0f);
    fast_line(it, bx - br / 3, by + br / 4, bx + br / 3, by - br / 4, hi_col);
  }
  fast_filled_circle_aa(it, bx - (br / 3), by - (br / 3), std::max(1, br / 4), UiColor(255, 255, 255));
  if (br >= 10) {
    fast_filled_circle_aa(it, bx + (br / 3), by + (br / 3), std::max(1, br / 6), hi_col);
  }
}
#endif

void render_brick_tile(Rgb565Surface &it, int cx_b, int cy_b, int w, int h,
                       UiColor body_col, UiColor hi_col, int hp, int max_hp, UiColor col_white) {
  const int rx = cx_b - w / 2;
  const int ry = cy_b - h / 2;
  fast_hline(it, rx + 1, ry + h, w - 1, UiColor(12, 16, 24));
  fill_rect_row_major(it, rx, ry, w, h, body_col);
  fast_rect_outline(it, rx, ry, w, h, UiColor(18, 22, 30));
  fast_hline(it, rx + 1, ry + 1, w - 2, hi_col);
  fast_line(it, rx + 1, ry + 1, rx + 1, ry + h - 2, hi_col);
  fast_hline(it, rx + 2, ry + h - 2, w - 3, scale_color(body_col, 0.58f));
  if (max_hp >= 2) {
    if (hp >= 2) {
      fast_pixel(it, rx + 3, ry + 3, col_white);
      fast_pixel(it, rx + w - 4, ry + 3, col_white);
      fast_pixel(it, rx + 3, ry + h - 4, col_white);
      fast_pixel(it, rx + w - 4, ry + h - 4, col_white);
      if (hp >= 3) {
        const int bw = std::max(6, game_px(10));
        const int bh = std::max(3, game_px(4));
        fill_rect_row_major(it, cx_b - bw / 2, cy_b - bh / 2, bw, bh, col_white);
      } else if (max_hp == 3) {
        fast_line(it, cx_b - game_px(4), ry + 2, cx_b + game_px(3), ry + h - 3, UiColor(20, 24, 32));
      }
    } else if (hp == 1) {
      fast_line(it, cx_b - game_px(6), ry + 1, cx_b, cy_b, UiColor(16, 20, 28));
      fast_line(it, cx_b, cy_b, cx_b + game_px(6), ry + h - 2, UiColor(16, 20, 28));
      fast_line(it, cx_b - game_px(5), ry + 1, cx_b + 1, cy_b, hi_col);
    }
  }
}

void render_brick_paddle(Rgb565Surface &it, int px, int py, int pw, int ph,
                         UiColor pad_col, UiColor col_white) {
  const int r = ph / 2;
  const int x_l = px - pw / 2 + r;
  const int x_r = px + pw / 2 - r;
  const int body_w = std::max(2, x_r - x_l);
  fast_hline(it, x_l, py + r + 1, body_w, UiColor(12, 16, 24));
  fast_filled_circle_aa(it, x_l, py, r, pad_col);
  fast_filled_circle_aa(it, x_r, py, r, pad_col);
  fill_rect_row_major(it, x_l, py - r, body_w, ph + 1, pad_col);
  fast_hline(it, x_l, py - r, body_w, col_white);
  fast_hline(it, x_l, py + r, body_w, scale_color(pad_col, 0.55f));
  const int core_w = (pw * 42) / 100;
  fill_rect_row_major(it, px - core_w / 2, py - 1, core_w, 3, col_white);
}

#if LATTER_HAS_IMU
void render_archery_target(Rgb565Surface &it, int tx, int ty, int r_outer,
                           UiColor col_white, UiColor col_black,
                           UiColor col_cyan, UiColor col_red,
                           UiColor col_gold, UiColor col_slate,
                           UiColor col_dark_gray) {
  if (r_outer <= 4) return;
  const int r_black = (r_outer * 76) / 100;
  const int r_cyan = (r_outer * 54) / 100;
  const int r_red = (r_outer * 34) / 100;
  const int r_gold = std::max(3, (r_outer * 16) / 100);

  fast_filled_circle_aa(it, tx, ty + std::max(2, game_px(3)), r_outer, col_dark_gray);
  fast_filled_circle_aa(it, tx, ty, r_outer, col_white);
  fast_circle_aa(it, tx, ty, static_cast<float>(r_outer), col_dark_gray, 1.2f);
  fast_filled_circle_aa(it, tx, ty, r_black, col_black);
  fast_circle_aa(it, tx, ty, static_cast<float>(r_black), col_slate, 1.1f);
  fast_filled_circle_aa(it, tx, ty, r_cyan, col_cyan);
  fast_circle_aa(it, tx, ty, static_cast<float>(r_cyan), UiColor(0, 175, 205), 1.1f);
  fast_filled_circle_aa(it, tx, ty, r_red, col_red);
  fast_circle_aa(it, tx, ty, static_cast<float>(r_red), UiColor(180, 20, 20), 1.1f);
  fast_filled_circle_aa(it, tx, ty, r_gold, col_gold);
  fast_pixel(it, tx, ty, col_red);
}
#endif

namespace {

// ==============================================================================
// 6. Games Launcher Carousel (5 Games: 3 IMU Motion / 3 Non-IMU Touch)
// ==============================================================================
void draw_games_speaker_icon(Rgb565Surface &it, int cx, int cy, int r, UiColor col, bool shadow, void *user_ctx) {
  const bool sound_on = (user_ctx != nullptr);
  render_mdi_icon(it, sound_on ? "mdi:volume-high" : "mdi:volume-off",
                  cx, cy, std::max(14, 2 * r), col, shadow);
}

void render_games_launcher(Rgb565Surface &it, const UiFrameContext &ctx,
                           int &game_carousel_idx, bool menu_scroll_active,
                           int menu_scroll_dir, int menu_scroll_target_page) {
  const int cx = ctx.cx;
  const auto &ly = layout();
  const auto &prefs = persisted_prefs();
  const bool game_sound_on = prefs.game_sound_effects;
  const bool stacked_hero = (ly.size_class == SizeClass::Compact && SCREEN_H > SCREEN_W);
  const int hdr_y = ly.hdr_y + dp_px(18);

  int enabled_ids[kMaxGamesLauncherItems]{};
  const int game_count = collect_enabled_games(enabled_ids, prefs);
  if (game_count <= 0) {
    game_carousel_idx = 0;
    ui::shadow_print(it, cx, hdr_y, ctx.font_games_title, ctx.col_white, UiTextAlign::CENTER, "GAMES");
    render_empty_state(it, cx, ctx.cy, "No games enabled", ctx.font_small, ctx.col_slate);
    return;
  }

  if (game_carousel_idx < 0 || game_carousel_idx >= game_count) {
    game_carousel_idx = std::clamp(game_carousel_idx, 0, game_count - 1);
  }

  auto gs = [](int v) constexpr -> int { return game_px(v); };

  auto draw_game_icon = [&](int game_id, int icon_x, int icon_y) {
    if (game_id == GameId::BRICKS) {
      // Bricks (universal — IMU tilt or non-IMU touch slider)
      const int b_w = gs(26), b_h = gs(11), gap_x = gs(4), gap_y = gs(5);
      const int start_bx = icon_x - static_cast<int>(2.0f * static_cast<float>(b_w) + 1.5f * static_cast<float>(gap_x)) + b_w / 2;
      const int start_by = icon_y - gs(36);
      const UiColor row_c[3] = {ctx.col_gold, ctx.col_cyan, ctx.col_orange};
      const UiColor row_hi[3] = {UiColor(255, 245, 165), UiColor(185, 255, 255), UiColor(255, 195, 100)};
      for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 4; c++) {
          const int bx = start_bx + c * (b_w + gap_x);
          const int by = start_by + r * (b_h + gap_y);
          if (r == 2 && c == 2) {
            fill_rect_row_major(it, bx - gs(10), by - gs(5), gs(5), gs(4), row_c[r]);
            fill_rect_row_major(it, bx + gs(4), by - gs(7), gs(5), gs(4), row_hi[r]);
            fill_rect_row_major(it, bx - gs(6), by + gs(3), gs(4), gs(4), row_c[r]);
            fill_rect_row_major(it, bx + gs(5), by + gs(2), gs(5), gs(4), row_hi[r]);
            fast_filled_circle_aa(it, bx, by, std::max(2, gs(2)), ctx.col_white);
            continue;
          }
          const int hp = (r == 0 && (c == 1 || c == 2)) ? 2 : 1;
          const UiColor bc = (hp == 2) ? UiColor(145, 162, 182) : row_c[r];
          const UiColor hc = (hp == 2) ? UiColor(230, 240, 252) : row_hi[r];
          render_brick_tile(it, bx, by, b_w, b_h, bc, hc, hp, hp, ctx.col_white);
        }
      }
      const int pad_x = icon_x - gs(6), pad_y = icon_y + gs(42), pad_w = gs(44), pad_h = gs(8);
      render_brick_paddle(it, pad_x, pad_y, pad_w, pad_h, ctx.theme_primary, ctx.col_white);

      const int bx = icon_x + gs(10), by = icon_y + gs(7);
      fast_filled_circle_aa(it, pad_x + gs(3), pad_y - gs(7), std::max(2, gs(2)), UiColor(50, 40, 14));
      fast_filled_circle_aa(it, pad_x + gs(6), pad_y - gs(14), std::max(2, gs(2)), UiColor(85, 68, 20));
      fast_filled_circle_aa(it, pad_x + gs(9), pad_y - gs(21), std::max(3, gs(3)), UiColor(130, 102, 28));
      fast_filled_circle_aa(it, bx - gs(3), by + gs(7), std::max(3, gs(4)), UiColor(185, 145, 35));
      fast_filled_circle_aa(it, bx, by, gs(5), ctx.col_gold);
      fast_circle_aa(it, bx, by, static_cast<float>(gs(5)), ctx.col_white, 1.1f);
      fast_filled_circle_aa(it, bx - gs(2), by - gs(2), std::max(1, gs(1)), ctx.col_white);

#if LATTER_HAS_IMU
    } else if (game_id == GameId::MARBLES) {
      // Marbles (IMU-only pure motion)
      fast_filled_circle_aa(it, icon_x, icon_y, gs(52), UiColor(18, 24, 28));
      fast_circle_aa(it, icon_x, icon_y, static_cast<float>(gs(52)), ctx.col_slate, 1.8f);
      fast_circle_aa(it, icon_x, icon_y, static_cast<float>(gs(46)), UiColor(30, 40, 48), 1.0f);
      fast_filled_circle_aa(it, icon_x, icon_y, gs(15), ctx.col_black);
      fast_circle_aa(it, icon_x, icon_y, static_cast<float>(gs(15)), UiColor(45, 55, 65), 1.6f);
      for (int a = 0; a < 4; a++) {
        const float sa = static_cast<float>(a) * 1.570796f;
        fast_line(it, icon_x + static_cast<int>(fast_cos(sa) * game_f(18.0f)),
                  icon_y + static_cast<int>(fast_sin(sa) * game_f(18.0f)),
                  icon_x + static_cast<int>(fast_cos(sa + 0.8f) * game_f(40.0f)),
                  icon_y + static_cast<int>(fast_sin(sa + 0.8f) * game_f(40.0f)),
                  UiColor(35, 45, 55));
      }
      render_glass_marble(it, icon_x - gs(24), icon_y - gs(18), gs(13), ctx.col_red, UiColor(255, 138, 128));
      render_glass_marble(it, icon_x + gs(22), icon_y - gs(22), gs(12), ctx.col_cyan, UiColor(180, 255, 255));
      render_glass_marble(it, icon_x - gs(20), icon_y + gs(22), gs(11), ctx.col_green, UiColor(185, 246, 202));
      render_glass_marble(it, icon_x + gs(24), icon_y + gs(18), gs(13), ctx.col_gold, UiColor(255, 245, 157));
      render_glass_marble(it, icon_x + gs(2), icon_y - gs(31), gs(10), ctx.col_magenta, UiColor(248, 187, 208));

    } else if (game_id == GameId::ARCHERY) {
      // Archery
      render_archery_target(it, icon_x, icon_y, gs(46), ctx.col_white, ctx.col_black,
                            ctx.col_cyan, ctx.col_red, ctx.col_gold, ctx.col_slate, ctx.col_dark_gray);
      const int tip_x = icon_x + gs(2);
      const int tip_y = icon_y + gs(2);
      const int tail_x = icon_x + gs(56);
      const int tail_y = icon_y - gs(36);
      fast_line(it, tip_x, tip_y + gs(5), tail_x - gs(8), tail_y + gs(10), UiColor(15, 18, 24));
      fast_line(it, tip_x, tip_y + gs(6), tail_x - gs(8), tail_y + gs(11), UiColor(15, 18, 24));
      fast_circle_aa(it, tip_x, tip_y, static_cast<float>(gs(5)), UiColor(180, 110, 0), 1.1f);
      fast_filled_triangle(it, tip_x - gs(3), tip_y + gs(2), tip_x + gs(9), tip_y - gs(9),
                           tip_x + gs(12), tip_y - gs(2), ctx.col_white);
      fast_line(it, tip_x, tip_y, tail_x, tail_y, UiColor(238, 206, 148));
      fast_line(it, tip_x, tip_y - 1, tail_x, tail_y - 1, UiColor(250, 228, 178));
      fast_line(it, tip_x, tip_y + 1, tail_x, tail_y + 1, UiColor(182, 138, 76));
      for (int f = 0; f < 9; f++) {
        const int fx = tail_x - gs(3 + f);
        const int fy = tail_y + gs(2 + (f * 2) / 3);
        fast_line(it, fx, fy - 1, fx + gs(3), fy - gs(11), UiColor(255, 52, 52));
        fast_line(it, fx, fy + 1, fx + gs(10), fy + gs(4), UiColor(220, 32, 32));
      }
      fast_filled_circle_aa(it, tail_x + 1, tail_y - 1, std::max(2, gs(2)), ctx.col_white);

#else
    } else if (game_id == GameId::BLOCKS) {
      // Blocks preview (scaled with scale_min, interlocking beveled polyominoes in dark well)
      const int bsz = gs(98);
      const int x0 = icon_x - bsz / 2;
      const int y0 = icon_y - bsz / 2;
      const float br = static_cast<float>(gs(12));
      fill_round_rect_aa(it, x0, y0, bsz, bsz, br, kChromeTrack);
      stroke_round_rect_aa(it, x0, y0, bsz, bsz, br, kChromeCardBorder, kChromeCardBorder, 1);

      const int cs = std::max(8, gs(16));
      const int gx0 = icon_x - 2 * cs - cs / 2;
      const int gy0 = icon_y - 2 * cs - cs / 2;
      auto cell_at = [&](int c, int r, UiColor col) {
        render_bevel_block_cell(it, gx0 + c * cs, gy0 + r * cs, cs, col,
                                mix_color_q8(col, ctx.col_white, 110), scale_color(col, 0.52f));
      };
      // Cyan I-bar bottom left
      cell_at(0, 4, ctx.col_cyan);
      cell_at(1, 4, ctx.col_cyan);
      cell_at(2, 4, ctx.col_cyan);
      cell_at(3, 4, ctx.col_cyan);
      // Orange L-piece bottom right
      cell_at(4, 4, ctx.col_orange);
      cell_at(4, 3, ctx.col_orange);
      cell_at(4, 2, ctx.col_orange);
      cell_at(3, 3, ctx.col_orange);
      // Gold O-square left middle
      cell_at(0, 2, ctx.col_gold);
      cell_at(1, 2, ctx.col_gold);
      cell_at(0, 3, ctx.col_gold);
      cell_at(1, 3, ctx.col_gold);
      // Floating Magenta T-piece falling above
      cell_at(2, 0, ctx.col_magenta);
      cell_at(1, 1, ctx.col_magenta);
      cell_at(2, 1, ctx.col_magenta);
      cell_at(3, 1, ctx.col_magenta);
      // Ghost outline at row 2-3
      fast_rect_outline(it, gx0 + 2 * cs + 1, gy0 + 3 * cs + 1, cs - 2, cs - 2, ctx.col_magenta);

    } else {
      // Drop Four preview (cobalt board + diagonal 4-in-a-row win)
      const int bw = gs(98);
      const int bh = gs(82);
      const int x0 = icon_x - bw / 2;
      const int y0 = icon_y - bh / 2;
      const float br = static_cast<float>(gs(10));
      fill_round_rect_aa(it, x0, y0, bw, bh, br, UiColor(24, 52, 118));
      stroke_round_rect_aa(it, x0, y0, bw, bh, br, UiColor(64, 112, 198), UiColor(64, 112, 198), 1);

      const int step_x = bw / 5;
      const int step_y = bh / 4;
      const int dr = std::max(4, std::min(step_x, step_y) * 38 / 100);
      static constexpr uint8_t MINI[4][5] = {
          {0, 0, 0, 1, 0},
          {0, 0, 1, 2, 0},
          {0, 1, 2, 2, 0},
          {1, 2, 1, 2, 1},
      };
      for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 5; ++c) {
          const int dx = x0 + step_x / 2 + c * step_x;
          const int dy = y0 + step_y / 2 + r * step_y;
          const uint8_t v = MINI[r][c];
          if (v == 0U) {
            fast_filled_circle_aa(it, dx, dy, dr, UiColor(11, 16, 26));
          } else {
            const UiColor dc = (v == 1U) ? ctx.col_gold : ctx.col_red;
            fast_filled_circle_aa(it, dx, dy, dr, dc);
            if (r + c == 3) {
              fast_circle_aa(it, dx, dy, static_cast<float>(dr + 1), ctx.col_white, 1.5f);
            }
          }
        }
      }
#endif
    }
  };

  auto draw_game_card = [&](int game_id, int icon_x, int icon_y, int text_center_x, int title_y, int score_y) {
    static constexpr const char *kGameTitles[GameId::COUNT] = {
        "MARBLES", "ARCHERY", "BRICKS", "BLOCKS", "DROP FOUR"};
    const int safe_id = std::clamp(game_id, 1, GameId::COUNT);
    const char *title = kGameTitles[safe_id - 1];
    const int score = get_game_high_score(safe_id);

    draw_game_icon(safe_id, icon_x, icon_y);
    ui::shadow_print(it, text_center_x, title_y, ctx.font_btn_bold, ctx.col_white, UiTextAlign::CENTER, title);

    const char *lbl_str = "HIGH SCORE:";
    char val_str[20];
    if (score <= 0) {
      std::snprintf(val_str, sizeof(val_str), "%s", kUnknownGlyph);
    } else if (score >= 1000000) {
      std::snprintf(val_str, sizeof(val_str), "%d,%03d,%03d", score / 1000000, (score / 1000) % 1000, score % 1000);
    } else if (score >= 1000) {
      std::snprintf(val_str, sizeof(val_str), "%d,%03d", score / 1000, score % 1000);
    } else {
      std::snprintf(val_str, sizeof(val_str), "%d", score);
    }

    int w_lbl = 0, w_val = 0, x_off = 0, base = 0, th = 0;
    ctx.font_small->measure(lbl_str, &w_lbl, &x_off, &base, &th);
    ctx.font_small->measure(val_str, &w_val, &x_off, &base, &th);
    const int gap_px = dp_px(8);
    const int start_x = text_center_x - (w_lbl + gap_px + w_val) / 2;

    ui::shadow_print(it, start_x, score_y, ctx.font_small, ctx.col_gold, UiTextAlign::CENTER_LEFT, lbl_str);
    ui::shadow_print(it, start_x + w_lbl + gap_px, score_y, ctx.font_small, ctx.col_white, UiTextAlign::CENTER_LEFT, val_str);
  };

  // Solve 3-cushion vertical layout [top_zone -> hero -> stepper capsule -> PLAY row] so the bold
  // arcade carousel capsule groups cleanly with the swipeable hero above it (~1.4x larger gap to PLAY).
  const int play_h = std::max(ly.slot5_h, dp_px(44));
  const int spk_r = std::max(dp_px(20), play_h / 2);
  const int top_zone = hdr_y + dp_px(22);
  const int lift_px = std::clamp((ly.app_dock_y - top_zone) / 8, dp_px(14), dp_px(32));
  const int btn_row_y = ly.app_dock_y - lift_px;
  const int play_top_y = btn_row_y - play_h / 2;
  const int stepper_h = (game_count > 1) ? std::max(22, dp_px(28)) : 0;
  const int avail_stage_h = std::max(dp_px(112), play_top_y - top_zone);

  int card_cy = 0;
  int base_title_y = 0;
  int base_score_y = 0;
  int pips_y = play_top_y - dp_px(16);
  if (stacked_hero) {
    const int icon_half = gs(48);
    const int stack_h = 2 * icon_half + dp_px(48);
    const int free_air = std::max(dp_px(12), avail_stage_h - stack_h - stepper_h);
    const int top_air = (game_count > 1) ? ((free_air * 24) / 100) : (free_air / 2);
    const int mid_air = (game_count > 1) ? std::max(dp_px(8), (free_air * 32) / 100) : 0;
    card_cy = top_zone + top_air + icon_half;
    base_title_y = card_cy + icon_half + dp_px(14);
    base_score_y = base_title_y + dp_px(24);
    if (game_count > 1) {
      pips_y = std::min(play_top_y - stepper_h / 2 - dp_px(10),
                        base_score_y + dp_px(10) + mid_air + stepper_h / 2);
    }
  } else {
    const int hero_half = std::max(gs(52), dp_px(32));
    const int free_air = std::max(dp_px(16), avail_stage_h - 2 * hero_half - stepper_h);
    const int top_air = (game_count > 1) ? ((free_air * 26) / 100) : (free_air / 2);
    const int mid_air = (game_count > 1) ? std::max(dp_px(10), (free_air * 31) / 100) : 0;
    card_cy = top_zone + top_air + hero_half;
    base_title_y = card_cy - dp_px(16);
    base_score_y = card_cy + dp_px(22);
    if (game_count > 1) {
      pips_y = std::min(play_top_y - stepper_h / 2 - dp_px(12),
                        card_cy + hero_half + mid_air + stepper_h / 2);
    }
  }
  const int hero_span = std::min(dp_px(340), ly.safe_span(card_cy, dp_px(18)));
  const int icon_cx = stacked_hero ? cx : (cx - (hero_span * 32) / 100);
  const int text_cx = stacked_hero ? cx : (cx + (hero_span * 17) / 100);
  const int cur_game_id = enabled_ids[game_carousel_idx];

  if (menu_scroll_active && game_count > 1) {
    const int full_span = dp_px(252);
    const int offset = menu_scroll_shift(full_span, ctx.now_ms);
    const int out_dx = -menu_scroll_dir * offset;
    const int in_dx = menu_scroll_dir * (full_span - offset);
    const int tgt_slot = std::clamp(menu_scroll_target_page, 0, game_count - 1);
    const int tgt_game_id = enabled_ids[tgt_slot];

    draw_game_card(cur_game_id, icon_cx + out_dx, card_cy, text_cx + out_dx, base_title_y, base_score_y);
    draw_game_card(tgt_game_id, icon_cx + in_dx, card_cy, text_cx + in_dx, base_title_y, base_score_y);
  } else {
    const int bounce_x = edge_bounce().offset_px(
        PageId::GAMES, GestureAxisLock::Horizontal, ctx.now_ms, LATTER_PANEL_PPI);
    draw_game_card(cur_game_id, icon_cx + bounce_x, card_cy, text_cx + bounce_x, base_title_y, base_score_y);

    const int flank_w = dp_px(72);
    const int hero_top = top_zone;
    const int stepper_top = (game_count > 1) ? (pips_y - stepper_h / 2) : play_top_y;
    const int hero_h = std::max(dp_px(76), stepper_top - hero_top - dp_px(4));
    if (game_count > 1) {
      frame_hits().add_rect(0, hero_top, flank_w, hero_h, WidgetId::GAMES_PREV_BTN, kHitTap, -1);
      frame_hits().add_rect(SCREEN_W - flank_w, hero_top, flank_w, hero_h, WidgetId::GAMES_NEXT_BTN, kHitTap, 1);
      frame_hits().add_rect(flank_w, hero_top, SCREEN_W - 2 * flank_w, hero_h,
                            WidgetId::GAMES_HERO_CARD, kHitTap, static_cast<int16_t>(cur_game_id));
    } else {
      frame_hits().add_rect(dp_px(24), hero_top, SCREEN_W - 2 * dp_px(24), hero_h,
                            WidgetId::GAMES_HERO_CARD, kHitTap, static_cast<int16_t>(cur_game_id));
    }
  }

  // Documented arcade carve-out (D-070): Orbitron "GAMES" display header
  ui::shadow_print(it, cx, hdr_y, ctx.font_games_title, ctx.col_white, UiTextAlign::CENTER, "GAMES");

  const int active_pip = (menu_scroll_active && game_count > 1)
                             ? std::clamp(menu_scroll_target_page, 0, game_count - 1)
                             : game_carousel_idx;
  ui::arcade_carousel_stepper(
      it, cx, pips_y, game_count, active_pip,
      ctx.theme_primary, ctx.col_white, kChromePipInactive,
      (!menu_scroll_active && game_count > 1) ? WidgetId::GAMES_PREV_BTN : WidgetId::NONE,
      (!menu_scroll_active && game_count > 1) ? WidgetId::GAMES_NEXT_BTN : WidgetId::NONE);

  // Center PLAY on SCREEN_CX and place MUTE on the right flank with generous non-overlapping clearance
  const int spk_pad = std::max(4, (ly.min_hit_px() - (2 * spk_r + 1) + 1) / 2);
  const int half_safe = ly.band_safe_span(btn_row_y, std::max(play_h, 2 * spk_r + 2), dp_px(14)) / 2;
  const int min_gap = std::max(dp_px(12), ly.mm_to_px(2.5f)) + spk_pad;
  const int max_play_w = std::max(dp_px(88), 2 * (half_safe - 2 * spk_r - min_gap));
  const int play_w = std::clamp(max_play_w, dp_px(88), dp_px(154));
  const int play_cx = cx;
  const int avail_right_gap = std::max(min_gap, half_safe - play_w / 2 - 2 * spk_r);
  const int flank_gap = std::clamp((min_gap + avail_right_gap) / 2, min_gap, dp_px(56));
  const int spk_x = std::min(cx + half_safe - spk_r, play_cx + play_w / 2 + flank_gap + spk_r);

  ui::action_pill_centered(it, play_cx, play_w, btn_row_y, play_h,
                           ctx.theme_primary, kChromeGlassTint, "PLAY", ctx.col_white, ctx.font_btn_bold,
                           WidgetId::GAMES_PLAY_BTN, kHitTap, static_cast<int16_t>(cur_game_id));

  ui::icon_circle_button(it, spk_x, btn_row_y, spk_r, kChromeGlassTint,
                         game_sound_on ? ctx.col_silver : kChromeCardBorder,
                         game_sound_on ? ctx.col_white : ctx.col_slate,
                         draw_games_speaker_icon,
                         game_sound_on ? reinterpret_cast<void *>(1) : nullptr,
                         WidgetId::GAMES_SOUND_BTN, kHitTap | kHitCircle, 1, spk_pad);
}

}  // namespace

// ==============================================================================
// 9. Exported Lifecycle, Input Queue, Tilt & Page Dispatcher
// ==============================================================================
void game_arena_drop() noexcept {
  auto *&ptr = game_arena_slot();
  if (ptr != nullptr) {
    ui_psram_free(ptr);
    ptr = nullptr;
  }
}

namespace {

int s_prev_active_game = 0;

void game_arena_evict_if_inactive() noexcept {
  const auto &rs = runtime_state();
  if (rs.nav.gui_page == PageId::GAMES && rs.nav.active_game > 0) {
    return;
  }
  game_arena_drop();
}

struct GameArenaPsramEvictorRegistrar {
  GameArenaPsramEvictorRegistrar() noexcept {
    register_psram_cache_evictor(&game_arena_evict_if_inactive, true);
  }
};
const GameArenaPsramEvictorRegistrar kGameArenaPsramEvictorRegistrar{};

#if LATTER_HAS_IMU
bool active_game_should_retare_imu(int eff_game, const GameArena &arena) noexcept {
  if (eff_game == GameId::MARBLES) {
    return arena.marbles.round_over || (arena.marbles.wave_clear_ms > 0U);
  }
  if (eff_game == GameId::ARCHERY) {
    return arena.archery.round_over || (arena.archery.round_banner_ms > 0U);
  }
  if (eff_game == GameId::BRICKS) {
    return arena.bricks.round_over || (arena.bricks.banner_ms > 0U);
  }
  return false;
}

void compute_3d_game_tilt(float raw_ax, float raw_ay, float raw_az,
                          float euler_roll_deg, float euler_pitch_deg,
                          bool game_just_entered,
                          float &out_roll_delta, float &out_pitch_delta) {
  constexpr float DEG_TO_RAD = 3.14159265f / 180.0f;
  constexpr float RAD_TO_DEG = 180.0f / 3.14159265f;

  const float roll = std::isnan(euler_roll_deg) ? 0.0f : euler_roll_deg;
  const float raw_pitch = std::isnan(euler_pitch_deg) ? -45.0f : euler_pitch_deg;

  const float r_rad = roll * DEG_TO_RAD;
  const float p_rad = raw_pitch * DEG_TO_RAD;
  const float gr = std::clamp(std::sin(r_rad) * std::cos(p_rad), -1.0f, 1.0f);
  const float clean_roll = std::asin(gr) * RAD_TO_DEG;
  const float clean_pitch = raw_pitch;

  const float gp = std::sin(p_rad);
  float gz = std::cos(p_rad);
  if (!std::isnan(raw_ax) && !std::isnan(raw_ay) && !std::isnan(raw_az)) {
    const float g_norm = std::sqrt(raw_ax * raw_ax + raw_ay * raw_ay + raw_az * raw_az);
    if (g_norm > 0.05f) {
      gz = raw_az / g_norm;
    }
  }

  static float zero_roll = 0.0f;
  static float zero_pitch = -45.0f;
  static float zero_gp = -0.7071f;
  static float zero_gz = 0.7071f;
  static bool vertical_pitch_mode = false;
  static bool tare_initialized = false;

  if (!tare_initialized || game_just_entered || game_imu_retare_flag()) {
    tare_initialized = true;
    game_imu_retare_flag() = false;
    zero_roll = clean_roll;
    zero_pitch = clean_pitch;
    const float pz_norm = std::sqrt(gp * gp + gz * gz);
    if (pz_norm > 0.05f) {
      zero_gp = gp / pz_norm;
      zero_gz = gz / pz_norm;
    } else {
      zero_gp = gp;
      zero_gz = gz;
    }
    vertical_pitch_mode = (std::fabs(gz) < 0.38f);
  }

  out_roll_delta = clean_roll - zero_roll;
  if (vertical_pitch_mode) {
    const float cross_pz = gp * zero_gz - gz * zero_gp;
    const float dot_pz = gp * zero_gp + gz * zero_gz;
    out_pitch_delta = std::atan2(cross_pz, dot_pz) * RAD_TO_DEG;
  } else {
    out_pitch_delta = clean_pitch - zero_pitch;
  }
}
#endif

}  // namespace

void teardown_active_game_session() noexcept {
  auto &rs = runtime_state();
  rs.nav.active_game = 0;
  rs.nav.game_action_pending = false;
  rs.nav.game_btn_pressed = false;
  s_prev_active_game = 0;
  game_input().clear();
  game_arena_drop();
  (void)flush_game_high_scores_if_dirty();
  flush_persisted_prefs_if_dirty();
}

void render_games_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  if (!frame_base_state().painted) {
    frame_base(it, ctx.col_bg);
  }

  auto &rs = runtime_state();

  if (rs.nav.active_game <= 0) {
    if (s_prev_active_game != 0) {
      teardown_active_game_session();
    }
    render_games_launcher(it, ctx, rs.nav.game_carousel_idx,
                          rs.nav.menu_scroll_active, rs.nav.menu_scroll_dir,
                          rs.nav.menu_scroll_target_page);
    return;
  }

  GameArena *arena = acquire_game_arena();
  if (arena == nullptr) {
    render_empty_state(it, ctx.cx, ctx.cy, "Memory busy", ctx.font_small, ctx.col_slate);
    render_game_exit_button(it, ctx);
    return;
  }

  // Clamp unsupported game IDs gracefully to Bricks (3, sole universal game across all boards)
  int eff_game = rs.nav.active_game;
  if (!game_supported_for_imu(eff_game, LATTER_HAS_IMU != 0)) {
    eff_game = GameId::BRICKS;
    rs.nav.active_game = GameId::BRICKS;
  }

  const bool game_just_entered =
      (eff_game != s_prev_active_game) ||
      (arena->initialized_game_id != eff_game);
  s_prev_active_game = eff_game;
  arena->initialized_game_id = eff_game;
  if (game_just_entered) {
    game_input().clear();
    rs.nav.game_action_pending = false;
  }

  float roll_delta = 0.0f;
  float pitch_delta = 0.0f;
#if LATTER_HAS_IMU
  if (!game_just_entered && active_game_should_retare_imu(eff_game, *arena)) {
    game_imu_retare_flag() = true;
  }
  if (game_uses_imu_tilt(eff_game)) {
    compute_3d_game_tilt(rs.hw_accel_x, rs.hw_accel_y, rs.hw_accel_z,
                         rs.hw_imu_roll, rs.hw_imu_pitch,
                         game_just_entered, roll_delta, pitch_delta);
  }
#else
  (void)pitch_delta;
#endif

  switch (eff_game) {
    case GameId::BRICKS:
      render_game_bricks(it, ctx, *arena, game_just_entered, roll_delta,
                         rs.nav.game_action_pending, rs.nav.game_btn_pressed,
                         game_high_score_slot(GameId::BRICKS));
      break;
#if LATTER_HAS_IMU
    case GameId::MARBLES:
      render_game_marbles(it, ctx, *arena, game_just_entered, roll_delta, pitch_delta,
                          rs.nav.game_btn_pressed, game_high_score_slot(GameId::MARBLES));
      break;
    case GameId::ARCHERY:
      render_game_archery(it, ctx, *arena, game_just_entered, roll_delta, pitch_delta,
                          rs.nav.game_action_pending, rs.nav.game_btn_pressed,
                          game_high_score_slot(GameId::ARCHERY));
      break;
#else
    case GameId::BLOCKS:
      render_game_blocks(it, ctx, *arena, game_just_entered, game_high_score_slot(GameId::BLOCKS));
      break;
    case GameId::DROP_FOUR:
      render_game_drop_four(it, ctx, *arena, game_just_entered, game_high_score_slot(GameId::DROP_FOUR));
      break;
#endif
    default:
      render_game_bricks(it, ctx, *arena, game_just_entered, roll_delta,
                         rs.nav.game_action_pending, rs.nav.game_btn_pressed,
                         game_high_score_slot(GameId::BRICKS));
      break;
  }
  auto &sc = games_scores_store();
  if (sc.dirty && (ctx.now_ms - sc.dirty_since_ms >= 1500U || active_game_is_round_over())) {
    (void)save_game_high_scores_now();
  }
}

bool active_game_needs_anim(uint32_t now_ms) noexcept {
  (void) now_ms;
  const auto &rs = runtime_state();
  if (rs.nav.gui_page != PageId::GAMES || rs.nav.active_game <= 0) return false;
  if (!game_input().empty() || game_input().held_cmd != GameInputCmd::NONE ||
      rs.nav.game_btn_pressed || rs.nav.game_action_pending) {
    return true;
  }
  const GameArena *arena = peek_game_arena();
  int eff_game = rs.nav.active_game;
  if (!game_supported_for_imu(eff_game, LATTER_HAS_IMU != 0)) eff_game = GameId::BRICKS;
  if (arena == nullptr || arena->initialized_game_id != eff_game) {
    return true;
  }
  switch (eff_game) {
    case GameId::BRICKS:
      if (arena->bricks.round_over) return false;
#if LATTER_HAS_IMU
      return true;
#else
      return arena->bricks.ball_launched ||
             (arena->bricks.banner_ms != 0U) ||
             (arena->bricks.debris_ms != 0U && (now_ms - arena->bricks.debris_ms < 360U)) ||
             (arena->bricks.popup_ms != 0U && (now_ms - arena->bricks.popup_ms < 650U)) ||
             touch_gesture().active;
#endif
#if LATTER_HAS_IMU
    case GameId::MARBLES:
      return !arena->marbles.round_over;
    case GameId::ARCHERY:
      return !arena->archery.round_over;
#else
    case GameId::BLOCKS:
      return !arena->blocks.game_over;
    case GameId::DROP_FOUR: {
      const auto &d4 = arena->drop4;
      const bool win_pulsing = (d4.winner != 0U) && (now_ms - d4.win_since_ms < 1200U);
      return d4.falling || d4.ai_thinking || win_pulsing;
    }
#endif
    default:
      return !arena->bricks.round_over;
  }
}

uint32_t active_game_idle_sig() noexcept {
  const auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  uint32_t sig = 2166136261U;
  auto mix = [&](uint32_t v) { sig = (sig ^ v) * 16777619U; };
  mix(static_cast<uint32_t>(rs.nav.active_game));
  mix(prefs.game_sound_effects ? 1U : 0U);
  mix(game_input().empty() ? 0U : 1U);
  if (rs.nav.active_game <= 0) {
    int enabled_ids[kMaxGamesLauncherItems]{};
    const int cnt = collect_enabled_games(enabled_ids, prefs);
    if (cnt > 0) {
      const int slot = std::clamp(rs.nav.game_carousel_idx, 0, cnt - 1);
      mix(static_cast<uint32_t>(get_game_high_score(enabled_ids[slot])));
    }
    return sig;
  }
  mix(static_cast<uint32_t>(get_game_high_score(rs.nav.active_game)));
  const GameArena *arena = peek_game_arena();
  if (arena == nullptr) return sig;
  if (rs.nav.active_game == GameId::BRICKS) {
    mix(static_cast<uint32_t>(static_cast<int>(std::round(arena->bricks.smooth_paddle_x))));
    mix(arena->bricks.ball_launched ? 1U : 0U);
    mix(arena->bricks.round_over ? 1U : 0U);
  }
#if !LATTER_HAS_IMU
  if (rs.nav.active_game == GameId::BLOCKS) {
    mix(arena->blocks.game_over ? 1U : 0U);
    mix(static_cast<uint32_t>(arena->blocks.score));
  } else if (rs.nav.active_game == GameId::DROP_FOUR) {
    const auto &d4 = arena->drop4;
    mix(static_cast<uint32_t>(d4.hover_col + 2));
    mix(d4.mode_2p ? 1U : 0U);
    mix(static_cast<uint32_t>(d4.cur_player));
    mix(static_cast<uint32_t>(d4.winner));
    mix(d4.is_draw ? 1U : 0U);
    mix(static_cast<uint32_t>(d4.ai_streak));
    mix(static_cast<uint32_t>(d4.p1_moves));
    mix(d4.falling ? 1U : 0U);
    mix(d4.ai_thinking ? 1U : 0U);
  }
#endif
  return sig;
}

bool active_game_is_round_over() noexcept {
  const auto &rs = runtime_state();
  const GameArena *arena = peek_game_arena();
  if (rs.nav.gui_page != PageId::GAMES || rs.nav.active_game <= 0 || arena == nullptr) {
    return false;
  }
  int eff_game = rs.nav.active_game;
  if (!game_supported_for_imu(eff_game, LATTER_HAS_IMU != 0)) eff_game = GameId::BRICKS;
  if (arena->initialized_game_id != eff_game) return false;
  switch (eff_game) {
    case GameId::BRICKS: return arena->bricks.round_over;
#if LATTER_HAS_IMU
    case GameId::MARBLES: return arena->marbles.round_over;
    case GameId::ARCHERY: return arena->archery.round_over;
#else
    case GameId::BLOCKS: return arena->blocks.game_over;
    case GameId::DROP_FOUR: return arena->drop4.winner != 0U || arena->drop4.is_draw;
#endif
    default: return false;
  }
}

bool bricks_touch_slider_event(int tx, int ty, bool is_release) noexcept {
#if LATTER_HAS_IMU
  (void)tx;
  (void)ty;
  (void)is_release;
  return false;
#else
  auto &rs = runtime_state();
  if (rs.nav.gui_page != PageId::GAMES || rs.nav.active_game != GameId::BRICKS) return false;
  GameArena *arena = peek_game_arena();
  if (arena == nullptr || arena->initialized_game_id != GameId::BRICKS || arena->bricks.round_over) {
    return false;
  }
  auto &st = arena->bricks;
  const int exit_y1 = (st.exit_y1 > 0) ? static_cast<int>(st.exit_y1) : compute_game_exit_geom().y1;
  const int min_y = exit_y1 + dp_px(2);
  if (ty < min_y && !is_release) return false;
  const int max_pad_dx = (st.max_pad_dx > 0) ? static_cast<int>(st.max_pad_dx) : compute_bricks_court_geom().max_pad_dx;
  const float clamped_x = std::clamp(static_cast<float>(tx),
                                     static_cast<float>(SCREEN_CX - max_pad_dx),
                                     static_cast<float>(SCREEN_CX + max_pad_dx));
  if (ty >= min_y) {
    st.touch_target_x = clamped_x;
    st.has_touch_target = true;
    st.smooth_paddle_x = clamped_x;
  }
  if (is_release && !st.ball_launched && ty >= min_y) {
    rs.nav.game_action_pending = true;
  }
  return true;
#endif
}

int blocks_drag_cell_px() noexcept {
#if !LATTER_HAS_IMU
  const GameArena *arena = peek_game_arena();
  if (arena != nullptr && arena->initialized_game_id == GameId::BLOCKS && arena->blocks.cell_px >= 12) {
    return static_cast<int>(arena->blocks.cell_px);
  }
#endif
  return std::max(14, dp_px(18));
}

bool drop4_update_hover(int tx, int ty) noexcept {
#if !LATTER_HAS_IMU
  const auto &rs = runtime_state();
  if (rs.nav.gui_page != PageId::GAMES || rs.nav.active_game != GameId::DROP_FOUR) return false;
  GameArena *arena = peek_game_arena();
  if (arena == nullptr || arena->initialized_game_id != GameId::DROP_FOUR) return false;
  auto &d4 = arena->drop4;
  int8_t next_col = -1;
  if (d4.winner == 0U && !d4.is_draw && !d4.falling && !d4.ai_thinking &&
      (d4.mode_2p || d4.cur_player == 1U)) {
    const HitRegion *hit = frame_hits().hit_test(tx, ty, kHitTap);
    if (hit != nullptr && hit->widget_id >= WidgetId::GAME_COL_BASE &&
        hit->widget_id < WidgetId::GAME_COL_BASE + 7) {
      next_col = static_cast<int8_t>(hit->widget_id - WidgetId::GAME_COL_BASE);
    }
  }
  if (next_col != d4.hover_col) {
    d4.hover_col = next_col;
    return true;
  }
#else
  (void)tx;
  (void)ty;
#endif
  return false;
}

bool drop4_commit_hover() noexcept {
#if !LATTER_HAS_IMU
  const auto &rs = runtime_state();
  if (rs.nav.gui_page != PageId::GAMES || rs.nav.active_game != GameId::DROP_FOUR) return false;
  GameArena *arena = peek_game_arena();
  if (arena == nullptr || arena->initialized_game_id != GameId::DROP_FOUR) return false;
  auto &d4 = arena->drop4;
  if (d4.hover_col >= 0 && d4.hover_col < 7) {
    const int8_t col = d4.hover_col;
    d4.hover_col = -1;
    game_input().push(GameInputCmd::COL_TAP, col);
    return true;
  }
#endif
  return false;
}

void drop4_clear_hover() noexcept {
#if !LATTER_HAS_IMU
  GameArena *arena = peek_game_arena();
  if (arena != nullptr && arena->initialized_game_id == GameId::DROP_FOUR) {
    arena->drop4.hover_col = -1;
  }
#endif
}

#else  // !LATTER_HAS_GAMES

void game_arena_drop() noexcept {}
void teardown_active_game_session() noexcept {
  auto &rs = runtime_state();
  rs.nav.active_game = 0;
  rs.nav.game_action_pending = false;
  rs.nav.game_btn_pressed = false;
}
void render_games_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  if (!frame_base_state().painted) {
    frame_base(it, ctx.col_bg);
  }
  render_page_header(it, ctx.cx, "GAMES", ctx.font_small);
  render_empty_state(it, ctx.cx, ctx.cy, "Games disabled on this build", ctx.font_small, ctx.col_slate);
}
bool active_game_needs_anim(uint32_t) noexcept { return false; }
uint32_t active_game_idle_sig() noexcept { return 0U; }
bool active_game_is_round_over() noexcept { return false; }
bool bricks_touch_slider_event(int, int, bool) noexcept { return false; }
int blocks_drag_cell_px() noexcept { return 18; }
bool drop4_update_hover(int, int) noexcept { return false; }
bool drop4_commit_hover() noexcept { return false; }
void drop4_clear_hover() noexcept {}

#endif  // LATTER_HAS_GAMES

int &pending_game_sfx() {
  static int sfx = 0;
  return sfx;
}

GameInputQueue &game_input() {
  static GameInputQueue queue{};
  return queue;
}

namespace {

class GamesAppModule final : public IApp {
 public:
  int id() const noexcept override { return PageId::GAMES; }
  const char *route() const noexcept override { return "app:games"; }
  uint32_t required_caps() const noexcept override { return kProtoCapGames; }
  bool is_at_root(const DeviceRuntimeState &rs, const PersistedDevicePrefs &) const noexcept override {
    return rs.nav.active_game == 0;
  }
  bool keeps_awake(const DeviceRuntimeState &rs) const noexcept override {
#if LATTER_HAS_GAMES
    return rs.nav.active_game > 0;
#else
    (void)rs;
    return false;
#endif
  }
  bool needs_imu_gyro(const DeviceRuntimeState &rs) const noexcept override {
#if LATTER_HAS_GAMES
    return game_uses_imu_tilt(rs.nav.active_game);
#else
    (void)rs;
    return false;
#endif
  }
  bool needs_audio_path(const DeviceRuntimeState &rs) const noexcept override {
#if LATTER_HAS_GAMES
    return rs.nav.active_game > 0;
#else
    (void)rs;
    return false;
#endif
  }
  bool needs_anim(const DeviceRuntimeState &rs, uint32_t now_ms) const noexcept override {
#if LATTER_HAS_GAMES
    return rs.nav.active_game > 0 && active_game_needs_anim(now_ms);
#else
    (void)rs;
    (void)now_ms;
    return false;
#endif
  }
  bool check_idle_timeout(DeviceRuntimeState &rs, uint32_t touch_idle_ms,
                          uint32_t) noexcept override {
#if LATTER_HAS_GAMES
    if (rs.nav.active_game > 0 && touch_idle_ms >= 180000U) {
      rs.nav.active_game = 0;
      return true;
    }
#else
    (void)rs;
    (void)touch_idle_ms;
#endif
    return false;
  }
  void on_enter(uint32_t) noexcept override {
    auto &rs = runtime_state();
    rs.nav.game_carousel_idx = 0;
    rs.nav.menu_scroll_active = false;
  }
  void on_exit(uint32_t) noexcept override {
    latter_runtime().stop_alarm_sound();
    teardown_active_game_session();
    touch_engine().clear_game_drag_state();
  }
  void on_sleep_teardown() noexcept override {
    teardown_active_game_session();
  }
  void evict_psram() noexcept override {
#if LATTER_HAS_GAMES
    if (runtime_state().nav.active_game == 0) {
      game_arena_drop();
    }
#endif
  }
  uint32_t state_rev(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const auto &prefs = ctx.prefs();
    Fnv1a32 h;
    h.add_bytes(effective_games_items_sv(prefs));
    h.add_i32(rs.nav.game_carousel_idx);
    h.add_u32(active_game_idle_sig());
    return h.finish_non_zero();
  }
  void render(Rgb565Surface &it, const UiFrameContext &ctx) override {
    render_games_page(it, ctx);
  }
  bool on_swipe(const SwipeEvent &ev) override {
#if LATTER_HAS_GAMES
    auto &rs = runtime_state();
    if (ev.rt == nullptr) return false;
    if (rs.nav.active_game == 0 && !rs.nav.menu_scroll_active && ev.h_dir != 0) {
      touch_detail::commit_swipe_gesture(ev.now_ms);
      const int game_cnt = active_games_launcher_count(persisted_prefs());
      if (game_cnt > 1) {
        const int cur_slot = std::clamp(rs.nav.game_carousel_idx, 0, game_cnt - 1);
        rs.nav.game_carousel_idx = cur_slot;
        rs.nav.menu_scroll_active = true;
        rs.nav.menu_scroll_dir = ev.h_dir;
        rs.nav.menu_scroll_target_page = step_wrap(cur_slot, ev.h_dir, game_cnt);
        latter_runtime().menu_scroll_transition(ev.now_ms);
      } else {
        bool changed = false;
        (void)step_pager_index(0, 0, 0, ev.h_dir, false, GestureAxisLock::Horizontal,
                               PageId::GAMES, ev.now_ms, changed);
        ev.rt->schedule_disp();
      }
      return true;
    }
    if (rs.nav.active_game == GameId::BLOCKS &&
        game_input().held_cmd == GameInputCmd::NONE && !ev.blocks_drag_stepped) {
      const HitRegion *start_hit = frame_hits().hit_test(ev.start_x, ev.start_y, kHitTap);
      const bool on_board = (start_hit == nullptr || start_hit->widget_id == WidgetId::GAME_BOARD_TAP);
      if (on_board) {
        if (ev.h_dir != 0) {
          touch_detail::commit_swipe_gesture(ev.now_ms);
          game_input().push((ev.h_dir < 0) ? GameInputCmd::RIGHT : GameInputCmd::LEFT);
          ev.rt->schedule_disp();
          return true;
        }
        if (ev.v_dir < 0) {
          touch_detail::commit_swipe_gesture(ev.now_ms);
          game_input().push(GameInputCmd::HARD_DROP);
          ev.rt->schedule_disp();
          return true;
        }
      }
    }
#else
    (void)ev;
#endif
    return false;
  }
  void touch_context_bits(const DeviceRuntimeState &rs, int &out_sub, int &out_drill) const noexcept override {
    out_sub = rs.nav.active_game;
    out_drill = 0;
  }
  bool on_touch_down(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    auto &gest = touch_gesture();
    const uint16_t wid = ev.widget_id;
    const uint32_t now_ms = ev.now_ms;
    const uint32_t tkey = make_tap_target_key(PageId::GAMES, wid, 0);

    if (rs.nav.active_game > 0) {
      if (wid == WidgetId::BACK_BUTTON) {
        return true;
      }
      if (wid == WidgetId::GAME_OVER_CTA && active_game_is_round_over()) {
        return true;
      }
      if (rs.nav.active_game == GameId::BLOCKS) {
        if (wid == WidgetId::GAME_CTRL_LEFT) {
          game_input().push(GameInputCmd::LEFT);
          game_input().set_held(GameInputCmd::LEFT, now_ms);
          gest.tap_cancelled = true;
          rt.schedule_disp();
        } else if (wid == WidgetId::GAME_CTRL_RIGHT) {
          game_input().push(GameInputCmd::RIGHT);
          game_input().set_held(GameInputCmd::RIGHT, now_ms);
          gest.tap_cancelled = true;
          rt.schedule_disp();
        } else if (wid == WidgetId::GAME_CTRL_ROTATE) {
          if (touch_router().allow_tap(now_ms, 35U, tkey)) {
            game_input().push(GameInputCmd::ROTATE);
            rt.schedule_disp();
          }
          gest.tap_cancelled = true;
        } else if (wid == WidgetId::GAME_CTRL_DROP) {
          if (touch_router().allow_tap(now_ms, 35U, tkey)) {
            game_input().push(GameInputCmd::HARD_DROP);
            rt.schedule_disp();
          }
          gest.tap_cancelled = true;
        } else if (wid == WidgetId::GAME_CTRL_HOLD) {
          if (touch_router().allow_tap(now_ms, 35U, tkey)) {
            game_input().push(GameInputCmd::HOLD);
            rt.schedule_disp();
          }
          gest.tap_cancelled = true;
        } else if (wid == WidgetId::GAME_BOARD_TAP && !active_game_is_round_over()) {
          ev.engine->begin_blocks_drag(ev.tx, ev.ty);
        }
        return true;
      }
      if (rs.nav.active_game == GameId::DROP_FOUR) {
        if (wid == WidgetId::GAME_MODE_AI) {
          drop4_clear_hover();
          game_input().push(GameInputCmd::MODE_AI);
          gest.tap_cancelled = true;
          mark_dirty_full();
          rt.schedule_disp();
        } else if (wid == WidgetId::GAME_MODE_2P) {
          drop4_clear_hover();
          game_input().push(GameInputCmd::MODE_2P);
          gest.tap_cancelled = true;
          mark_dirty_full();
          rt.schedule_disp();
        } else if (!active_game_is_round_over()) {
          if (drop4_update_hover(ev.tx, ev.ty)) {
            mark_dirty_full();
            rt.schedule_disp();
          }
          gest.tap_cancelled = true;
        }
        return true;
      }
      if (rs.nav.active_game == GameId::BRICKS) {
#if LATTER_HAS_IMU
        if (!active_game_is_round_over()) {
          rs.nav.game_action_pending = true;
          rt.schedule_disp();
        }
#else
        if (!active_game_is_round_over() && bricks_touch_slider_event(ev.tx, ev.ty, false)) {
          gest.tap_cancelled = true;
          mark_dirty_full();
          rt.schedule_disp();
        }
#endif
        return true;
      }
      if (rs.nav.active_game == GameId::MARBLES) {
        gest.tap_cancelled = true;
        return true;
      }
      if (rs.nav.active_game == GameId::ARCHERY) {
        if (!active_game_is_round_over()) {
          rs.nav.game_action_pending = true;
          rt.schedule_disp();
        }
      }
    }
    return true;
  }
  bool on_hit(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    const uint16_t wid = ev.widget_id;
    const uint32_t now_rel = ev.now_ms;
    const uint32_t tkey = make_tap_target_key(PageId::GAMES, wid, ev.param);

    if (rs.nav.active_game > 0 && wid == WidgetId::BACK_BUTTON) {
      if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        teardown_active_game_session();
        ev.engine->clear_game_drag_state();
        latter_runtime().stop_alarm_sound();
        if (ev.engine->return_from_shortcut_origin(now_rel)) {
          return true;
        }
        mark_dirty_full();
        rt.schedule_disp();
      }
      return true;
    }
    if (wid == WidgetId::GAME_OVER_CTA && rs.nav.active_game > 0 && active_game_is_round_over()) {
      if (touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        game_input().push(GameInputCmd::PLAY_AGAIN);
        mark_dirty_full();
        rt.schedule_disp();
      }
      return true;
    }
    if (rs.nav.active_game == GameId::BLOCKS) {
      if (wid == WidgetId::GAME_BOARD_TAP && !ev.engine->blocks_drag_stepped()) {
        game_input().push(GameInputCmd::ROTATE);
        rt.schedule_disp();
      }
    } else if (rs.nav.active_game == 0 && !rs.nav.menu_scroll_active) {
      if (wid == WidgetId::GAMES_SOUND_BTN &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rt.sw_toggle(PrefKey::GAME_SOUND_EFFECTS);
        rt.schedule_disp();
      } else if ((wid == WidgetId::GAMES_PLAY_BTN || wid == WidgetId::GAMES_HERO_CARD) &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        int enabled_ids[kMaxGamesLauncherItems]{};
        const int game_cnt = collect_enabled_games(enabled_ids, persisted_prefs());
        if (game_cnt > 0) {
          const int slot = std::clamp(rs.nav.game_carousel_idx, 0, game_cnt - 1);
          rs.nav.game_carousel_idx = slot;
          const int resolved_game =
              (ev.hit != nullptr && ev.param >= 1 && ev.param <= GameId::COUNT &&
               game_supported_for_imu(static_cast<int>(ev.param), LATTER_HAS_IMU != 0))
                  ? static_cast<int>(ev.param)
                  : enabled_ids[slot];
          rs.nav.active_game = resolved_game;
          game_input().clear();
          audio_arbitrator().cancel_media_idle_debounce();
          if (rt.local_mp_playing) {
            latter_runtime().pause_local_mp();
            audio_arbitrator().cancel_media_idle_debounce();
          }
          mark_dirty_full();
          rt.schedule_disp();
        }
      } else if ((wid == WidgetId::GAMES_PREV_BTN || wid == WidgetId::GAMES_NEXT_BTN) &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        const int game_cnt = active_games_launcher_count(persisted_prefs());
        if (game_cnt > 1) {
          const int cur_slot = std::clamp(rs.nav.game_carousel_idx, 0, game_cnt - 1);
          rs.nav.game_carousel_idx = cur_slot;
          const int dir = (wid == WidgetId::GAMES_NEXT_BTN) ? 1 : -1;
          rs.nav.menu_scroll_active = true;
          rs.nav.menu_scroll_dir = dir;
          rs.nav.menu_scroll_target_page = step_wrap(cur_slot, dir, game_cnt);
          latter_runtime().menu_scroll_transition(now_rel);
        }
      }
    }
    return true;
  }
  bool on_hardware_button(const HardwareButtonEvent &ev) noexcept override {
#if LATTER_HAS_GAMES
    auto &rs = runtime_state();
    if (ev.kind == HardwareButtonKind::Action && rs.nav.active_game > 0) {
      rs.nav.game_btn_pressed = true;
      return true;
    }
#else
    (void)ev;
#endif
    return false;
  }
};

}  // namespace

IApp &games_app_module() noexcept {
  static GamesAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
