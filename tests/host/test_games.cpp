#include "test_harness.h"
#include "../../components/latter_ui/games_internal.h"

namespace latter_test {

namespace {

void render_games_frame(HostSurfaceFixture &fix, uint32_t now_ms) {
  using namespace latter_ui;
  using namespace latter_core;
  fix.ctx.now_ms = now_ms;
  fix.fill(0U);
  reset_clip_y_band();
  dirty_band() = DirtyBandTracker{};
  (void)dirty_band().begin_frame(PageId::GAMES, compute_active_subpage_id(), now_ms, true);
  frame_hits().clear();
  render_games_page(fix.surf, fix.ctx);
}

void assert_all_hits_valid_7mm(const HostSurfaceFixture &fix) {
  using namespace latter_ui;
  using namespace latter_core;
  const auto &ht = frame_hits();
  LATTER_CHECK(ht.dropped_count == 0U);
  LATTER_CHECK(ht.count > 0U && ht.count <= FrameHitTable::kMaxRegions);
  const int min_7mm = mm_to_px(7.0f);
  for (uint8_t i = 0; i < ht.count; ++i) {
    const auto &r = ht.regions[i];
    LATTER_CHECK(r.x0 >= 0 && r.y0 >= 0 && r.x1 < SCREEN_W && r.y1 < SCREEN_H);
    LATTER_CHECK(r.x0 <= r.x1 && r.y0 <= r.y1);
    LATTER_CHECK(is_inside_bezel_for(r.cx(), r.cy(), SCREEN_W, SCREEN_H,
                                     LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, 1, LATTER_CORNER_R));
    if (r.widget_id != WidgetId::GAMES_PREV_BTN &&
        r.widget_id != WidgetId::GAMES_NEXT_BTN &&
        r.widget_id != WidgetId::GAMES_HERO_CARD) {
      const int pw = r.width() + 2 * static_cast<int>(r.hit_pad);
      const int ph = r.height() + 2 * static_cast<int>(r.hit_pad);
      LATTER_CHECK(pw >= min_7mm && ph >= min_7mm);
    }
  }
  size_t lit = 0;
  for (uint16_t px : fix.pixels) {
    if (px != 0U) ++lit;
  }
  LATTER_CHECK(lit > 0U);
}

const latter_ui::HitRegion *assert_top_game_exit_valid() {
  using namespace latter_ui;
  using namespace latter_core;
  const HitRegion *back_btn = frame_hits().find_by_id(WidgetId::BACK_BUTTON);
  LATTER_CHECK(back_btn != nullptr);
  LATTER_CHECK(back_btn->cy() < SCREEN_H / 4);
#if LATTER_ROUND_DISPLAY
  LATTER_CHECK(std::abs(back_btn->cx() - SCREEN_CX) <= 1);
#else
  LATTER_CHECK(back_btn->x1 < SCREEN_CX);
#endif
  return back_btn;
}

void setup_touch_runtime_for_games(uint32_t now_ms) {
  using namespace latter_ui;
  using namespace latter_core;
  auto &eng = touch_engine();
  eng.runtime() = UiTouchRuntime{};
  eng.runtime().panel_is_on = true;
  touch_gesture() = TouchGestureState{};
  touch_router() = TouchRouter{};
  last_user_touch_ms() = now_ms;
  auto &rs = runtime_state();
  rs.nav.display_power_state = 0;
  rs.nav.is_hibernating = false;
  rs.nav.gui_page = PageId::GAMES;
  rs.nav.quick_actions_open = false;
  rs.nav.ota_in_progress = false;
}

void test_game_input_queue() {
  using namespace latter_ui;
  using namespace latter_core;
  auto &q = game_input();
  q.clear();
  LATTER_CHECK(q.count == 0U && q.held_cmd == GameInputCmd::NONE);
  LATTER_CHECK(!q.push(GameInputCmd::NONE));

  LATTER_CHECK(q.push(GameInputCmd::LEFT));
  LATTER_CHECK(q.push(GameInputCmd::COL_TAP, 3));
  q.set_held(GameInputCmd::RIGHT, 1000U);
  LATTER_CHECK(q.held_cmd == GameInputCmd::RIGHT && q.held_since_ms == 1000U);

  GameInputEvent ev{};
  LATTER_CHECK(q.pop(ev) && ev.cmd == GameInputCmd::LEFT && ev.param == 0);
  LATTER_CHECK(q.pop(ev) && ev.cmd == GameInputCmd::COL_TAP && ev.param == 3);
  LATTER_CHECK(!q.pop(ev));

  // Ring buffer drops oldest on overflow cleanly
  for (int i = 0; i < 10; ++i) {
    LATTER_CHECK(q.push(GameInputCmd::COL_TAP, static_cast<int8_t>(i)));
  }
  LATTER_CHECK(q.count == GameInputQueue::kCap);
  LATTER_CHECK(q.pop(ev) && ev.param == 2);

  q.release_held();
  LATTER_CHECK(q.held_cmd == GameInputCmd::NONE);
  q.clear();
  LATTER_CHECK(q.count == 0U);
}

void test_launcher_and_marbles_and_fallback() {
  using namespace latter_ui;
  using namespace latter_core;
  reset_runtime_state();
  game_arena_drop();
  HostSurfaceFixture fix{};
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};

  int enabled[kMaxGamesLauncherItems]{};
  const int cnt = collect_enabled_games(enabled, prefs);
  LATTER_CHECK(cnt == 3);
#if LATTER_HAS_IMU
  LATTER_CHECK(enabled[0] == GameId::MARBLES && enabled[1] == GameId::ARCHERY &&
               enabled[2] == GameId::BRICKS);
#else
  LATTER_CHECK(enabled[0] == GameId::BLOCKS && enabled[1] == GameId::DROP_FOUR &&
               enabled[2] == GameId::BRICKS);
#endif

  // Render every enabled launcher carousel card on this geometry + verify centered PLAY,
  // right-flank MUTE, and bold frosted-glass arcade stepper capsule between hero and PLAY.
  rs.nav.gui_page = PageId::GAMES;
  rs.nav.active_game = 0;
  for (int i = 0; i < cnt; ++i) {
    rs.nav.game_carousel_idx = i;
    render_games_frame(fix, 10000U + static_cast<uint32_t>(i) * 50U);
    assert_all_hits_valid_7mm(fix);
    const HitRegion *hero = frame_hits().find_by_id(WidgetId::GAMES_HERO_CARD);
    const HitRegion *play_btn = frame_hits().find_by_id(WidgetId::GAMES_PLAY_BTN);
    const HitRegion *snd_btn = frame_hits().find_by_id(WidgetId::GAMES_SOUND_BTN);
    LATTER_CHECK(hero != nullptr);
    LATTER_CHECK(play_btn != nullptr && play_btn->param == enabled[i]);
    LATTER_CHECK(snd_btn != nullptr);
    LATTER_CHECK(std::abs(play_btn->cx() - SCREEN_CX) <= 1);
    LATTER_CHECK((snd_btn->x0 - static_cast<int>(snd_btn->hit_pad)) > play_btn->x1);

    const HitRegion *stepper_prev = nullptr;
    const HitRegion *stepper_next = nullptr;
    const auto &ht = frame_hits();
    for (uint8_t hi = 0; hi < ht.count; ++hi) {
      const auto &r = ht.regions[hi];
      if (r.y0 >= hero->y1) {
        if (r.widget_id == WidgetId::GAMES_PREV_BTN) stepper_prev = &r;
        if (r.widget_id == WidgetId::GAMES_NEXT_BTN) stepper_next = &r;
      }
    }
    LATTER_CHECK(stepper_prev != nullptr && stepper_next != nullptr);
    LATTER_CHECK(stepper_prev->y1 < play_btn->y0 && stepper_next->y1 < play_btn->y0);
    LATTER_CHECK(stepper_prev->x1 < stepper_next->x0 + 2);
  }

  // Unsupported game IDs fall back cleanly to universal Bricks (GameId::BRICKS == 3)
  setup_touch_runtime_for_games(11500U);
#if LATTER_HAS_IMU
  rs.nav.active_game = GameId::BLOCKS;
#else
  rs.nav.active_game = GameId::MARBLES;
#endif
  render_games_frame(fix, 11500U);
  LATTER_CHECK(rs.nav.active_game == GameId::BRICKS);
  rs.nav.active_game = 0;
  game_arena_drop();

#if LATTER_HAS_IMU
  // Marbles (IMU-only pure motion): playfield touches ignored, side button re-tares level, IMU tilt drives marbles
  setup_touch_runtime_for_games(12000U);
  rs.nav.active_game = GameId::MARBLES;
  rs.hw_imu_roll = 0.0f;
  rs.hw_imu_pitch = 0.0f;
  game_imu_retare_flag() = false;
  render_games_frame(fix, 12000U);
  assert_all_hits_valid_7mm(fix);
  (void)assert_top_game_exit_valid();
  LATTER_CHECK(active_game_needs_anim(12000U));

  auto &eng = touch_engine();
  const GameArena *ma = peek_game_arena();
  LATTER_CHECK(ma != nullptr && ma->initialized_game_id == GameId::MARBLES);
  const int tap_x = std::clamp(static_cast<int>(std::round(ma->marbles.balls[0].x)) - 26, 12, SCREEN_W - 12);
  const int tap_y = std::clamp(static_cast<int>(std::round(ma->marbles.balls[0].y)), 16, layout().back_y - dp_px(40));
  eng.on_touch_down(tap_x, tap_y, 12020U);
  LATTER_CHECK(!rs.nav.game_action_pending);
  render_games_frame(fix, 12045U);
  LATTER_CHECK(std::fabs(ma->marbles.balls[0].vx) < 0.01f);
  eng.on_touch_up(12060U);

  // Physical side Action Button re-tares neutral IMU level mid-round
  rs.nav.game_btn_pressed = true;
  render_games_frame(fix, 12090U);
  LATTER_CHECK(!rs.nav.game_btn_pressed);
  LATTER_CHECK(game_imu_retare_flag());
  game_imu_retare_flag() = false;

  // Pure IMU tilt (degrees) accelerates marbles cleanly
  rs.hw_imu_roll = 25.0f;
  rs.hw_imu_pitch = 0.0f;
  for (int step = 1; step <= 6; ++step) {
    render_games_frame(fix, 12120U + static_cast<uint32_t>(step) * 45U);
  }
  LATTER_CHECK(ma->marbles.balls[0].vx > 20.0f);
  assert_all_hits_valid_7mm(fix);

  // Inter-wave IMU balance auto-zeroing: clear Wave 1, settle into a new posture during the 3s
  // breather, and confirm Wave 2 spawns stationary at the new posture and responds relative to it.
  GameArena *ma_mut = acquire_game_arena();
  LATTER_CHECK(ma_mut != nullptr);
  for (int i = 0; i < 5; ++i) {
    ma_mut->marbles.balls[i].sunk = true;
    ma_mut->marbles.balls[i].sink_start_ms = 12400U;
  }
  render_games_frame(fix, 12700U);
  LATTER_CHECK(ma_mut->marbles.wave_num == 2 && ma_mut->marbles.wave_clear_ms == 12700U);
  rs.hw_imu_roll = -18.0f;
  rs.hw_imu_pitch = -55.0f;
  render_games_frame(fix, 14000U);
  render_games_frame(fix, 15750U);
  LATTER_CHECK(ma_mut->marbles.wave_clear_ms == 0U && !ma_mut->marbles.balls[0].sunk);
  for (int step = 1; step <= 3; ++step) {
    render_games_frame(fix, 15750U + static_cast<uint32_t>(step) * 45U);
  }
  LATTER_CHECK(std::fabs(ma_mut->marbles.balls[0].vx) < 0.01f &&
               std::fabs(ma_mut->marbles.balls[0].vy) < 0.01f);
  rs.hw_imu_roll = 2.0f;  // +20 deg right relative to newly zeroed -18 deg resting roll
  for (int step = 1; step <= 5; ++step) {
    render_games_frame(fix, 15900U + static_cast<uint32_t>(step) * 45U);
  }
  LATTER_CHECK(ma_mut->marbles.balls[0].vx > 10.0f);

  rs.hw_imu_roll = 0.0f;
  rs.hw_imu_pitch = 0.0f;
#endif

  rs.nav.active_game = 0;
  game_arena_drop();
}

#if LATTER_HAS_IMU
void test_archery_sight_and_inter_round_retare() {
  using namespace latter_ui;
  using namespace latter_core;
  reset_runtime_state();
  game_arena_drop();
  HostSurfaceFixture fix{};
  auto &rs = runtime_state();
  setup_touch_runtime_for_games(13000U);
  rs.nav.active_game = GameId::ARCHERY;
  rs.hw_imu_roll = 0.0f;
  rs.hw_imu_pitch = 0.0f;

  render_games_frame(fix, 13000U);
  assert_all_hits_valid_7mm(fix);
  (void)assert_top_game_exit_valid();
  const GameArena *aa = peek_game_arena();
  LATTER_CHECK(aa != nullptr && aa->initialized_game_id == GameId::ARCHERY);

  // High-contrast white aiming sight: center pip and crosshair ticks render in col_white
  const int rx = static_cast<int>(std::round(aa->archery.smooth_ax));
  const int ry = static_cast<int>(std::round(aa->archery.smooth_ay));
  const uint16_t white565 = encode_hw_rgb565(fix.ctx.col_white);
  const int ret_in = std::max(2, game_px(5));
  const int ret_out = std::max(8, game_px(17));
  LATTER_CHECK(fix.pixels[static_cast<size_t>(ry) * SCREEN_W + static_cast<size_t>(rx)] == white565);
  bool found_tick_white = false;
  for (int dx = ret_in; dx <= ret_out; ++dx) {
    if (fix.pixels[static_cast<size_t>(ry) * SCREEN_W + static_cast<size_t>(rx + dx)] == white565) {
      found_tick_white = true;
      break;
    }
  }
  LATTER_CHECK(found_tick_white);

  // Inter-round IMU balance auto-zeroing: clear Round 1, settle into a new posture during the 3s
  // breather, and confirm Round 2 starts centered at the player's new resting hand angle.
  GameArena *aa_mut = acquire_game_arena();
  LATTER_CHECK(aa_mut != nullptr);
  aa_mut->archery.round_pts = 30;
  aa_mut->archery.arrows_left = 1;
  rs.nav.game_action_pending = true;
  render_games_frame(fix, 13050U);
  LATTER_CHECK(aa_mut->archery.arrow_in_flight && aa_mut->archery.arrows_left == 0);
  uint32_t t = 13050U;
  for (int step = 0; step < 12 && aa_mut->archery.arrow_in_flight; ++step) {
    t += 50U;
    render_games_frame(fix, t);
  }
  LATTER_CHECK(!aa_mut->archery.arrow_in_flight && aa_mut->archery.round_num == 2 &&
               aa_mut->archery.round_banner_ms > 0U);
  rs.hw_imu_roll = 21.0f;
  rs.hw_imu_pitch = -62.0f;
  const uint32_t banner_start = aa_mut->archery.round_banner_ms;
  for (int step = 1; step <= 14; ++step) {
    render_games_frame(fix, banner_start + static_cast<uint32_t>(step) * 200U);
  }
  render_games_frame(fix, banner_start + 3050U);
  LATTER_CHECK(aa_mut->archery.round_banner_ms == 0U && aa_mut->archery.arrows_left == 6);
  for (int step = 1; step <= 4; ++step) {
    render_games_frame(fix, banner_start + 3050U + static_cast<uint32_t>(step) * 45U);
  }
  LATTER_CHECK(std::fabs(aa_mut->archery.smooth_ax - static_cast<float>(SCREEN_CX)) < 1.5f);

  rs.hw_imu_roll = 0.0f;
  rs.hw_imu_pitch = 0.0f;
  rs.nav.active_game = 0;
  game_arena_drop();
}
#endif

void test_bricks_universal() {
  using namespace latter_ui;
  using namespace latter_core;
  reset_runtime_state();
  game_arena_drop();
  HostSurfaceFixture fix{};
  auto &rs = runtime_state();
  setup_touch_runtime_for_games(15000U);
  rs.nav.active_game = 3;

  render_games_frame(fix, 15000U);
  assert_all_hits_valid_7mm(fix);
  const HitRegion *bricks_exit = assert_top_game_exit_valid();
  const GameArena *ba = peek_game_arena();
  const BricksCourtGeom cg = compute_bricks_court_geom(fix.ctx.font_small);
  LATTER_CHECK(ba != nullptr && ba->initialized_game_id == 3);
  LATTER_CHECK(ba->bricks.max_pad_dx == cg.max_pad_dx);
  // Canonical 18-brick Wave 1 across ALL 9 geometries (4-5-5-4 round dome or 6x3 rectangular wall)
  LATTER_CHECK(ba->bricks.brick_count == 18);
  if (!layout().is_round) {
    LATTER_CHECK(bricks_exit->x1 < cg.court_l || bricks_exit->y1 < cg.court_top);
    // Aspect-locked canonical horizontal court (~1.28:1 .. 1.45:1) across portrait, square & wide panels
    const float ratio = static_cast<float>(cg.court_w) / static_cast<float>(cg.court_h);
    LATTER_CHECK(ratio >= 1.22f && ratio <= 1.50f);
#if !LATTER_HAS_IMU
    // Unobstructed finger clearance between touch-slider track and paddle
    LATTER_CHECK((cg.slider_y - cg.paddle_y) >= mm_to_px(7.5f));
#endif
  }

  auto &eng = touch_engine();
#if !LATTER_HAS_IMU
  // Stationary before launch -> 0 FPS idle when untouched
  LATTER_CHECK(!active_game_needs_anim(15020U));
  // Drag touch slider across full rectangular court width, then lift to launch ball
  const int right_edge_x = SCREEN_CX + cg.max_pad_dx;
  eng.on_touch_down(SCREEN_CX - 30, cg.slider_y, 15040U);
  LATTER_CHECK(active_game_needs_anim(15040U));
  eng.on_touch_move(right_edge_x, cg.slider_y, 15080U);
  LATTER_CHECK(std::fabs(ba->bricks.smooth_paddle_x - static_cast<float>(right_edge_x)) < 2.0f);
  render_games_frame(fix, 15085U);
  eng.on_touch_up(15120U);
  LATTER_CHECK(rs.nav.game_action_pending);
  render_games_frame(fix, 15140U);
  LATTER_CHECK(!rs.nav.game_action_pending);
  LATTER_CHECK(active_game_needs_anim(15160U));  // ball in flight -> active anim
#else
  // Pre-launch "TAP TO LAUNCH" prompt renders in the open mid-court band on IMU boards
  const int court_mid_y = cg.is_round ? SCREEN_CY : (cg.court_top + (cg.court_h * 56) / 100);
  const int hint_y = std::min(cg.paddle_y - dp_px(28), court_mid_y + dp_px(24));
  const int hint_band_half = std::max(8, dp_px(12));
  const int hint_x0 = std::max(0, SCREEN_CX - dp_px(55));
  const int hint_x1 = std::min(SCREEN_W - 1, SCREEN_CX + dp_px(55));
  size_t hint_lit = 0U;
  for (int y = std::max(0, hint_y - hint_band_half); y <= std::min(SCREEN_H - 1, hint_y + hint_band_half); ++y) {
    for (int x = hint_x0; x <= hint_x1; ++x) {
      if (fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)] != 0U) ++hint_lit;
    }
  }
  LATTER_CHECK(hint_lit > 0U);

  eng.on_touch_down(SCREEN_CX, SCREEN_CY, 15040U);
  LATTER_CHECK(rs.nav.game_action_pending);
  render_games_frame(fix, 15080U);
  LATTER_CHECK(!rs.nav.game_action_pending);
  eng.on_touch_up(15100U);
#endif
  for (int step = 0; step < 6; ++step) {
    render_games_frame(fix, 15200U + static_cast<uint32_t>(step) * 40U);
  }
  assert_all_hits_valid_7mm(fix);

#if LATTER_HAS_IMU
  // Inter-wave IMU balance auto-zeroing in Bricks: clear Wave 1 while tilted, settle at a new
  // resting roll angle during the 3s breather, and confirm Wave 2 centers the paddle cleanly.
  GameArena *ba_mut = acquire_game_arena();
  LATTER_CHECK(ba_mut != nullptr);
  rs.hw_imu_roll = 16.0f;
  for (int b = 0; b < ba_mut->bricks.brick_count; ++b) ba_mut->bricks.bricks[b].hp = 0U;
  render_games_frame(fix, 15450U);
  LATTER_CHECK(ba_mut->bricks.wave_num == 2 && ba_mut->bricks.banner_ms == 15450U);
  rs.hw_imu_roll = -19.0f;
  for (int step = 1; step <= 14; ++step) {
    render_games_frame(fix, 15450U + static_cast<uint32_t>(step) * 200U);
  }
  render_games_frame(fix, 18500U);
  LATTER_CHECK(ba_mut->bricks.banner_ms == 0U && !ba_mut->bricks.ball_launched);
  for (int step = 1; step <= 4; ++step) {
    render_games_frame(fix, 18500U + static_cast<uint32_t>(step) * 45U);
  }
  LATTER_CHECK(std::fabs(ba_mut->bricks.smooth_paddle_x - static_cast<float>(SCREEN_CX)) < 1.5f);
  rs.hw_imu_roll = 0.0f;
#endif

  // Bottom-of-screen taps and swipes never accidentally close an active game
  eng.on_touch_down(SCREEN_CX, layout().back_y, 18900U);
  eng.on_touch_move(SCREEN_CX + 32, layout().back_y - 24, 18930U);
  eng.on_touch_up(18960U);
  LATTER_CHECK(rs.nav.active_game == GameId::BRICKS);

  // Brushing/dragging off top < Exit cancels the tap and keeps the game running
  const HitRegion *exit_btn = assert_top_game_exit_valid();
  eng.on_touch_down(exit_btn->cx(), exit_btn->cy(), 19100U);
  LATTER_CHECK(rs.nav.active_game == GameId::BRICKS);
  eng.on_touch_move(SCREEN_CX, SCREEN_CY, 19130U);
  eng.on_touch_up(19160U);
  LATTER_CHECK(rs.nav.active_game == GameId::BRICKS);

  // Deliberate tap release on top < Exit exits cleanly to launcher
  eng.on_touch_down(exit_btn->cx(), exit_btn->cy(), 19350U);
  LATTER_CHECK(rs.nav.active_game == GameId::BRICKS);
  eng.on_touch_up(19380U);
  LATTER_CHECK(rs.nav.active_game == 0);
  game_arena_drop();
}

#if !LATTER_HAS_IMU
void test_blocks_logic_and_e2e() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Pure SRS placement, wall kicks, line clears & Guideline scoring
  int8_t board[20][10]{};
  LATTER_CHECK(blocks_can_place(board, 0, 0, 3, 0));
  LATTER_CHECK(!blocks_can_place(board, 0, 0, -1, 0));
  LATTER_CHECK(!blocks_can_place(board, 0, 0, 7, 0));
  LATTER_CHECK(!blocks_can_place(board, 0, 0, 3, 19));

  // T-piece against left wall (rot=1 cells at x=px+1,px+2 -> px=-1 puts it at cols 0,1): CW kick shifts right
  int rot = 1, px = -1, py = 5;
  LATTER_CHECK(blocks_can_place(board, 2, rot, px, py));
  LATTER_CHECK(blocks_try_srs_rotate(board, 2, rot, px, py));
  LATTER_CHECK(rot == 2 && px == 0 && py == 5);  // kicked right from -1 to 0!

  // I-piece vertical at right wall (rot=1, cells at x=px+2 -> px=7 puts it at col 9): CW kick shifts left
  int i_rot = 1, i_px = 7, i_py = 6;
  LATTER_CHECK(blocks_can_place(board, 0, i_rot, i_px, i_py));
  LATTER_CHECK(blocks_try_srs_rotate(board, 0, i_rot, i_px, i_py));
  LATTER_CHECK(i_rot == 2 && i_px <= 6 && blocks_can_place(board, 0, i_rot, i_px, i_py));

  // Quad line clear & row collapse
  std::memset(board, 0, sizeof(board));
  board[15][4] = 3;
  for (int r = 16; r < 20; ++r) {
    for (int c = 0; c < 10; ++c) board[r][c] = 1;
  }
  uint32_t mask = 0U;
  const int cleared = blocks_clear_full_rows(board, mask);
  LATTER_CHECK(cleared == 4);
  LATTER_CHECK(mask == ((1U << 16U) | (1U << 17U) | (1U << 18U) | (1U << 19U)));
  LATTER_CHECK(board[19][4] == 3);
  LATTER_CHECK(board[15][4] == 0);
  LATTER_CHECK(blocks_guideline_clear_score(1, 2) == 200);
  LATTER_CHECK(blocks_guideline_clear_score(2, 2) == 600);
  LATTER_CHECK(blocks_guideline_clear_score(3, 2) == 1000);
  LATTER_CHECK(blocks_guideline_clear_score(4, 3) == 2400);

  // Classic Tetris rigid-row gravity: clearing a full row above a row with a buried hole shifts
  // rows above down as a solid layer by 1 without collapsing blocks into the buried hole below.
  std::memset(board, 0, sizeof(board));
  for (int c = 0; c < 10; ++c) {
    board[19][c] = (c == 4) ? 0 : 1;
    board[18][c] = 2;
  }
  board[17][4] = 5;
  uint32_t rigid_mask = 0U;
  LATTER_CHECK(blocks_clear_full_rows(board, rigid_mask) == 1);
  LATTER_CHECK(rigid_mask == (1U << 18U));
  LATTER_CHECK(board[18][4] == 5);
  LATTER_CHECK(board[19][4] == 0);

  // 2. End-to-end Blocks render, hit targets, touch controls, DAS/ARR, hard drop & game over
  reset_runtime_state();
  game_arena_drop();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};
  HostSurfaceFixture fix{};
  auto &rs = runtime_state();
  setup_touch_runtime_for_games(20000U);
  rs.nav.active_game = GameId::BLOCKS;

  render_games_frame(fix, 20000U);
  assert_all_hits_valid_7mm(fix);

  const HitRegion *blocks_exit = assert_top_game_exit_valid();
  const HitRegion *r_board = frame_hits().find_by_id(WidgetId::GAME_BOARD_TAP);
  const HitRegion *r_left = frame_hits().find_by_id(WidgetId::GAME_CTRL_LEFT);
  const HitRegion *r_right = frame_hits().find_by_id(WidgetId::GAME_CTRL_RIGHT);
  const HitRegion *r_rot = frame_hits().find_by_id(WidgetId::GAME_CTRL_ROTATE);
  const HitRegion *r_drop = frame_hits().find_by_id(WidgetId::GAME_CTRL_DROP);
  const HitRegion *r_hold = frame_hits().find_by_id(WidgetId::GAME_CTRL_HOLD);
  LATTER_CHECK(r_board != nullptr && r_left != nullptr && r_right != nullptr &&
               r_rot != nullptr && r_drop != nullptr && r_hold != nullptr);
  LATTER_CHECK(blocks_exit->x1 < r_board->x0 || blocks_exit->y1 < r_board->y0);
  // Verify split 2-cluster gamepad deck across all non-IMU geometries:
  // Left D-pad pair [ <  > ]  +  wider center split  +  Right Action pair [ Rotate  Drop ]
  LATTER_CHECK(r_left->cy() == r_right->cy() && r_right->cy() == r_rot->cy() && r_rot->cy() == r_drop->cy());
  LATTER_CHECK(r_left->x1 < r_right->x0 && r_right->x1 < r_rot->x0 && r_rot->x1 < r_drop->x0);
  const int left_pair_gap = r_right->x0 - r_left->x1;
  const int right_pair_gap = r_drop->x0 - r_rot->x1;
  const int center_split_gap = r_rot->x0 - r_right->x1;
  LATTER_CHECK(center_split_gap > left_pair_gap && center_split_gap > right_pair_gap);
  LATTER_CHECK(r_hold->x0 > r_board->x1);

  auto &eng = touch_engine();
  // Live horizontal drag across the well steps piece right without lifting finger
  const int cell_step = blocks_drag_cell_px();
  eng.on_touch_down(r_board->cx(), r_board->cy(), 20010U);
  eng.on_touch_move(r_board->cx() + 2 * cell_step + 2, r_board->cy(), 20030U);
  eng.on_touch_up(20040U);
  GameInputEvent drag_e1{}, drag_e2{};
  LATTER_CHECK(game_input().pop(drag_e1) && drag_e1.cmd == GameInputCmd::RIGHT);
  LATTER_CHECK(game_input().pop(drag_e2) && drag_e2.cmd == GameInputCmd::RIGHT);
  game_input().clear();
  // Press LEFT -> pushes LEFT + arms held DAS; rocking thumb right onto RIGHT switches direction
  // without lifting, and sliding into the center split stops DAS cleanly.
  eng.on_touch_down(r_left->cx(), r_left->cy(), 20050U);
  LATTER_CHECK(game_input().held_cmd == GameInputCmd::LEFT);
  render_games_frame(fix, 20250U);  // DAS elapsed (>= 175 ms)
  eng.on_touch_move(r_right->cx(), r_right->cy(), 20260U);
  LATTER_CHECK(game_input().held_cmd == GameInputCmd::RIGHT);
  GameInputEvent rock_ev{};
  LATTER_CHECK(game_input().pop(rock_ev) && rock_ev.cmd == GameInputCmd::RIGHT);
  eng.on_touch_move((r_right->x1 + r_rot->x0) / 2, r_right->cy(), 20270U);
  LATTER_CHECK(game_input().held_cmd == GameInputCmd::NONE);
  eng.on_touch_up(20280U);
  LATTER_CHECK(game_input().held_cmd == GameInputCmd::NONE);

  // Tap HOLD
  eng.on_touch_down(r_hold->cx(), r_hold->cy(), 20350U);
  eng.on_touch_up(20390U);
  render_games_frame(fix, 20400U);

  // Tap board -> rotates piece
  eng.on_touch_down(r_board->cx(), r_board->cy(), 20460U);
  eng.on_touch_up(20500U);
  GameInputEvent ev{};
  LATTER_CHECK(game_input().pop(ev) && ev.cmd == GameInputCmd::ROTATE);
  game_input().push(GameInputCmd::ROTATE);
  render_games_frame(fix, 20520U);

  // Swipe down on board -> HARD_DROP (scores 2 * drop_rows, updates private latter_games NVS without dirtying core prefs)
  device_prefs_state().nvs_save_pending = false;
  reset_game_high_scores_for_test();
  nvs_clear_private_blobs_for_test();
  eng.on_touch_down(r_board->cx(), r_board->cy() - 40, 20600U);
  eng.on_touch_move(r_board->cx(), r_board->cy() + 40, 20640U);
  eng.on_touch_up(20660U);
  render_games_frame(fix, 20680U);
  const int32_t blocks_hi = get_game_high_score(GameId::BLOCKS);
  LATTER_CHECK(blocks_hi > 0);
  LATTER_CHECK(!device_prefs_state().nvs_save_pending);
  LATTER_CHECK(flush_game_high_scores_if_dirty());
  // Verify private latter_games CRC-32 TLV blob reloads intact on cold boot
  reset_game_high_scores_for_test();
  LATTER_CHECK(get_game_high_score(GameId::BLOCKS) == blocks_hi);

  // Hard-drop repeatedly until stack reaches top -> game over + PLAY_AGAIN resets
  uint32_t t = 20750U;
  bool reached_over = false;
  for (int drops = 0; drops < 30; ++drops) {
    game_input().push(GameInputCmd::HARD_DROP);
    t += 50U;
    render_games_frame(fix, t);
    t += 220U;  // allow any 180 ms line-clear flash to complete
    render_games_frame(fix, t);
    if (frame_hits().find_by_id(WidgetId::GAME_OVER_CTA) != nullptr) {
      reached_over = true;
      break;
    }
  }
  LATTER_CHECK(reached_over);
  assert_all_hits_valid_7mm(fix);
  LATTER_CHECK(!active_game_needs_anim(t));

  const HitRegion *cta = frame_hits().find_by_id(WidgetId::GAME_OVER_CTA);
  LATTER_CHECK(cta != nullptr);
  // Accidental-tap guard (< 400 ms after game over): CTA tap ignored cleanly
  eng.on_touch_down(cta->cx(), cta->cy(), t + 100U);
  eng.on_touch_up(t + 140U);
  render_games_frame(fix, t + 160U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::GAME_OVER_CTA) != nullptr);
  // After 400 ms grace period: PLAY AGAIN resets game cleanly
  eng.on_touch_down(cta->cx(), cta->cy(), t + 450U);
  eng.on_touch_up(t + 490U);
  render_games_frame(fix, t + 510U);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::GAME_OVER_CTA) == nullptr);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::GAME_BOARD_TAP) != nullptr);

  rs.nav.active_game = 0;
  game_arena_drop();
}

void test_drop_four_logic_and_e2e() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Pure 4-in-a-row win detection (H, V, Diag down-right, Diag up-right)
  uint8_t b[6][7]{};
  int cells[4][2]{};
  LATTER_CHECK(drop4_find_winner(b, cells) == 0);

  // Horizontal
  b[5][1] = b[5][2] = b[5][3] = b[5][4] = 1U;
  LATTER_CHECK(drop4_find_winner(b, cells) == 1);
  LATTER_CHECK(cells[0][0] == 5 && cells[0][1] == 1 && cells[3][0] == 5 && cells[3][1] == 4);

  // Vertical
  std::memset(b, 0, sizeof(b));
  b[2][3] = b[3][3] = b[4][3] = b[5][3] = 2U;
  LATTER_CHECK(drop4_find_winner(b, cells) == 2);
  LATTER_CHECK(cells[0][0] == 2 && cells[3][0] == 5 && cells[0][1] == 3);

  // Diagonal down-right
  std::memset(b, 0, sizeof(b));
  b[1][1] = b[2][2] = b[3][3] = b[4][4] = 1U;
  LATTER_CHECK(drop4_find_winner(b, cells) == 1);

  // Diagonal up-right
  std::memset(b, 0, sizeof(b));
  b[5][0] = b[4][1] = b[3][2] = b[2][3] = 2U;
  LATTER_CHECK(drop4_find_winner(b, cells) == 2);

  // 2. Alpha-beta AI takes immediate winning move & blocks immediate opponent 3-in-a-row
  uint32_t rng = 0x12345678U;
  // Immediate AI win in col 4
  std::memset(b, 0, sizeof(b));
  b[5][1] = b[5][2] = b[5][3] = 2U;
  b[5][0] = 1U;
  LATTER_CHECK(drop4_choose_ai_col(b, 0, rng) == 4);

  // Immediate human threat in col 2 (vertical 3-in-a-row): AI must block col 2 even at streak 0
  std::memset(b, 0, sizeof(b));
  b[5][2] = b[4][2] = b[3][2] = 1U;
  LATTER_CHECK(drop4_choose_ai_col(b, 0, rng) == 2);
  LATTER_CHECK(drop4_choose_ai_col(b, 1, rng) == 2);
  LATTER_CHECK(drop4_choose_ai_col(b, 2, rng) == 2);

  // Empty board: streak 2 depth 5 prefers center column 3
  std::memset(b, 0, sizeof(b));
  LATTER_CHECK(drop4_choose_ai_col(b, 2, rng) == 3);

  // 3. End-to-end Drop Four render, hit targets, 1P AI response & 2P non-inflation of high score
  reset_runtime_state();
  game_arena_drop();
  auto &prefs = persisted_prefs();
  prefs = PersistedDevicePrefs{};
  HostSurfaceFixture fix{};
  auto &rs = runtime_state();
  setup_touch_runtime_for_games(40000U);
  rs.nav.active_game = GameId::DROP_FOUR;

  render_games_frame(fix, 40000U);
  assert_all_hits_valid_7mm(fix);
  // Authentic horizontal Connect Four rack proportions across all non-IMU geometries (including 320x480 portrait)
  const GameArena *d4a = peek_game_arena();
  LATTER_CHECK(d4a != nullptr && d4a->initialized_game_id == GameId::DROP_FOUR);
  LATTER_CHECK(d4a->drop4.board_w > d4a->drop4.board_h);
  // Stationary between turns -> 0 FPS idle
  LATTER_CHECK(!active_game_needs_anim(40000U));

  const HitRegion *d4_exit = assert_top_game_exit_valid();
  const HitRegion *mode_ai = frame_hits().find_by_id(WidgetId::GAME_MODE_AI);
  LATTER_CHECK(mode_ai != nullptr);
  LATTER_CHECK(d4_exit->x1 < mode_ai->x0 || d4_exit->y1 < mode_ai->y0);
  LATTER_CHECK(frame_hits().find_by_id(WidgetId::GAME_MODE_2P) != nullptr);
  for (int c = 0; c < 7; ++c) {
    LATTER_CHECK(frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::GAME_COL_BASE + c)) != nullptr);
  }

  auto &eng = touch_engine();
  uint32_t t = 40040U;
  const HitRegion *col2 = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::GAME_COL_BASE + 2));
  const HitRegion *col3 = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::GAME_COL_BASE + 3));
  LATTER_CHECK(col2 != nullptr && col3 != nullptr);

  // Drag-off-board cancel: touch down on col2, drag outside board -> release drops nothing
  eng.on_touch_down(col2->cx(), col2->cy(), t);
  LATTER_CHECK(game_input().empty());
  eng.on_touch_move(0, 0, t + 15U);
  eng.on_touch_up(t + 30U);
  LATTER_CHECK(game_input().empty());

  // Aim-preview + release-to-drop: touch down on col2, slide to col3 -> release commits col3
  t += 50U;
  eng.on_touch_down(col2->cx(), col2->cy(), t);
  LATTER_CHECK(game_input().empty());
  render_games_frame(fix, t + 10U);
  eng.on_touch_move(col3->cx(), col3->cy(), t + 20U);
  render_games_frame(fix, t + 25U);
  eng.on_touch_up(t + 35U);
  LATTER_CHECK(!game_input().empty());
  // Step physics until human disc lands and AI completes its 260 ms thought + drop
  for (int i = 0; i < 65; ++i) {
    t += 45U;
    render_games_frame(fix, t);
  }
  assert_all_hits_valid_7mm(fix);
  LATTER_CHECK(!active_game_needs_anim(t));

  // Switch to 2P mode and play a quick P1 vertical win in col 0 vs P2 col 1
  const HitRegion *mode_2p = frame_hits().find_by_id(WidgetId::GAME_MODE_2P);
  LATTER_CHECK(mode_2p != nullptr);
  eng.on_touch_down(mode_2p->cx(), mode_2p->cy(), t + 50U);
  eng.on_touch_up(t + 80U);
  t += 100U;
  render_games_frame(fix, t);

  auto drop_and_settle = [&](int col) {
    const HitRegion *cr = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::GAME_COL_BASE + col));
    LATTER_CHECK(cr != nullptr);
    t += 60U;
    eng.on_touch_down(cr->cx(), cr->cy(), t);
    eng.on_touch_up(t + 20U);
    for (int f = 0; f < 35; ++f) {
      t += 45U;
      render_games_frame(fix, t);
    }
  };
  drop_and_settle(0);  // P1
  drop_and_settle(1);  // P2
  drop_and_settle(0);  // P1
  drop_and_settle(1);  // P2
  drop_and_settle(0);  // P1
  drop_and_settle(1);  // P2
  drop_and_settle(0);  // P1 wins 4 vertically!

  LATTER_CHECK(frame_hits().find_by_id(WidgetId::GAME_OVER_CTA) != nullptr);
  // 2P win MUST NOT inflate AI high_score_drop_four!
  LATTER_CHECK(get_game_high_score(GameId::DROP_FOUR) == 0);
  // Once 1.2 s win highlight settles, Drop Four drops back to 0 FPS idle
  LATTER_CHECK(!active_game_needs_anim(t + 1300U));
  assert_all_hits_valid_7mm(fix);

  rs.nav.active_game = 0;
  game_arena_drop();
}
#endif  // !LATTER_HAS_IMU

void test_game_high_scores_nvs_persistence() {
  using namespace latter_ui;
  using namespace latter_core;
  // Private latter_games CRC-32 TLV NVS high scores (decoupled from PersistedDevicePrefs)
  reset_game_high_scores_for_test();
  nvs_clear_private_blobs_for_test();
  set_game_high_score(GameId::BLOCKS, 12400);
  set_game_high_score(GameId::BRICKS, 320);
  set_game_high_score(GameId::DROP_FOUR, 740);
  LATTER_CHECK(get_game_high_score(GameId::BLOCKS) == 12400);
  LATTER_CHECK(get_game_high_score(GameId::BRICKS) == 320);
  LATTER_CHECK(get_game_high_score(GameId::DROP_FOUR) == 740);
  set_game_high_score(GameId::DROP_FOUR, 890);
  LATTER_CHECK(get_game_high_score(GameId::DROP_FOUR) == 890);
  LATTER_CHECK(flush_game_high_scores_if_dirty());
  reset_game_high_scores_for_test();
  LATTER_CHECK(get_game_high_score(GameId::BLOCKS) == 12400);
  LATTER_CHECK(get_game_high_score(GameId::BRICKS) == 320);
  LATTER_CHECK(get_game_high_score(GameId::DROP_FOUR) == 890);
}

}  // namespace

void run_games_tests() {
  test_game_input_queue();
  test_game_high_scores_nvs_persistence();
  test_launcher_and_marbles_and_fallback();
#if LATTER_HAS_IMU
  test_archery_sight_and_inter_round_retare();
#endif
  test_bricks_universal();
#if !LATTER_HAS_IMU
  test_blocks_logic_and_e2e();
  test_drop_four_logic_and_e2e();
#endif
}

}  // namespace latter_test
