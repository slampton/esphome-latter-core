#include "test_harness.h"
#include "../../components/latter_ui/clock_nixie_internal.h"
#include "../../components/latter_ui/weather_sky_internal.h"

namespace latter_test {
namespace {

void test_va_8_profiles_stages_rim_aura_and_psram_eviction() {
  using namespace latter_ui;
  using namespace latter_core;

  const auto &jazzy_pack = latter_test::synthetic_jazzy_lpk2_pack();
  struct ScopedJazzySeed {
    ScopedJazzySeed(const uint8_t *d, size_t n) noexcept {
      runtime_state().voice.dynamic_lpk2_data = d;
      runtime_state().voice.dynamic_lpk2_len = static_cast<uint32_t>(n);
    }
    ~ScopedJazzySeed() noexcept {
      runtime_state().voice.dynamic_lpk2_data = nullptr;
      runtime_state().voice.dynamic_lpk2_len = 0U;
    }
  } jazzy_seed(jazzy_pack.data(), jazzy_pack.size());

  HostSurfaceFixture fix{};
  static constexpr const char *kProfiles[9] = {
      "nebula", "solaris", "reticle",
      "filament", "mirage", "ridge", "bloom", "rim_aura", "jazzy",
  };
  struct StageSpec {
    bool vad;
    bool tts;
    const char *status;
  };
  static constexpr StageSpec kStages[4] = {
      {false, false, "Listening..."},
      {true, false, "Listening..."},
      {false, false, "Thinking..."},
      {false, true, "Responding..."},
  };

  uint32_t now_ms = 50000U;
  for (const char *prof : kProfiles) {
    now_ms += 1000U;  // Trigger clean gap_reset between profiles
    for (const auto &stg : kStages) {
      for (int f = 0; f < 4; ++f) {
        now_ms += 60U;
        fix.prime_full_frame(PageId::HOME, (1U << 5));
        SystemTakeoverState st{};
        st.cx = SCREEN_CX;
        st.cy = SCREEN_CY;
        st.now_ms = now_ms;
        st.va_active = true;
        st.va_vad_active = stg.vad;
        st.va_tts_received = stg.tts;
        st.va_status_text = stg.status;
        st.va_visual_profile_opt = prof;
        st.theme_primary = UiColor{66, 116, 83};
        st.col_white = UiColor{255, 255, 255};
        st.col_solaris_gold = UiColor{255, 220, 30};
        render_voice_assistant_overlay(fix.surf, st);
      }
      LATTER_CHECK(fix.count_nonzero() > 0U);
      LATTER_CHECK(frame_hits().find_by_id(WidgetId::VA_CANCEL_BTN) != nullptr);
      if (std::string_view(prof) == "rim_aura") {
        // Universal HAL Perimeter SDF center-skip invariant across all 9 geometries
        const size_t center_idx = static_cast<size_t>(SCREEN_CY) * static_cast<size_t>(SCREEN_W) +
                                  static_cast<size_t>(SCREEN_CX);
        LATTER_CHECK(fix.pixels[center_idx] == 0x0000U);
      }
    }
  }

  // Verify D-106 steady-state visual invariants across all 9 geometries:
  // (1) Reticle Speaking preserves subtle crimson-ruby center orb (zero cyan+red white cancellation),
  // (2) Promoted Nebula Speaking avoids flat white blowout at center,
  // (3) Solaris Ready/Listening is calmer than Speaking and Speaking center stays fiery non-white.
  auto render_steady_va = [&](const char *prof, bool tts, const char *status, int frames) {
    now_ms += 1000U;  // Clean gap_reset
    for (int f = 0; f < frames; ++f) {
      now_ms += 60U;
      fix.prime_full_frame(PageId::HOME, (1U << 5));
      SystemTakeoverState st{};
      st.cx = SCREEN_CX;
      st.cy = SCREEN_CY;
      st.now_ms = now_ms;
      st.va_active = true;
      st.va_vad_active = false;
      st.va_tts_received = tts;
      st.va_status_text = status;
      st.va_visual_profile_opt = prof;
      st.theme_primary = UiColor{66, 116, 83};
      st.col_white = UiColor{255, 255, 255};
      st.col_solaris_gold = UiColor{255, 220, 30};
      render_voice_assistant_overlay(fix.surf, st);
    }
  };
  auto decode_px = [](uint16_t hw, int &r8, int &g8, int &b8) {
    const uint16_t raw = decode_hw_rgb565_raw(hw);
    const int r5 = static_cast<int>((raw >> 11) & 0x1FU);
    const int g6 = static_cast<int>((raw >> 5) & 0x3FU);
    const int b5 = static_cast<int>(raw & 0x1FU);
    r8 = (r5 << 3) | (r5 >> 2);
    g8 = (g6 << 2) | (g6 >> 4);
    b8 = (b5 << 3) | (b5 >> 2);
  };
  auto frame_luma_sum = [&]() -> uint64_t {
    uint64_t sum = 0U;
    for (uint16_t hw : fix.pixels) {
      if (hw == 0U) continue;
      int r = 0, g = 0, b = 0;
      decode_px(hw, r, g, b);
      sum += static_cast<uint64_t>(r + g + b);
    }
    return sum;
  };
  const size_t center_px_idx = static_cast<size_t>(SCREEN_CY) * static_cast<size_t>(SCREEN_W) +
                               static_cast<size_t>(SCREEN_CX);

  render_steady_va("reticle", true, "Responding...", 12);
  {
    int r = 0, g = 0, b = 0;
    decode_px(fix.pixels[center_px_idx], r, g, b);
    LATTER_CHECK(r >= 120 && r > g + 40 && r > b + 40 && g <= 155);
  }

  render_steady_va("nebula", true, "Responding...", 12);
  {
    int r = 0, g = 0, b = 0;
    decode_px(fix.pixels[center_px_idx], r, g, b);
    LATTER_CHECK((r + g + b) > 40);
    LATTER_CHECK(!(r >= 245 && g >= 240 && b >= 240));
  }

  render_steady_va("solaris", false, "Listening...", 12);
  const uint64_t solaris_idle_luma = frame_luma_sum();
  render_steady_va("solaris", true, "Responding...", 12);
  const uint64_t solaris_speak_luma = frame_luma_sum();
  {
    int r = 0, g = 0, b = 0;
    decode_px(fix.pixels[center_px_idx], r, g, b);
    LATTER_CHECK(r >= 120);
    LATTER_CHECK(!(r >= 248 && g >= 240 && b >= 200));
    LATTER_CHECK(solaris_idle_luma > 0U && solaris_idle_luma < solaris_speak_luma);
  }

  render_steady_va("filament", false, "Listening...", 12);
  {
    uint64_t lit_count = 0U, sum_r = 0U, sum_b = 0U, white_clip = 0U;
    for (uint16_t hw : fix.pixels) {
      if (hw == 0U) continue;
      int r = 0, g = 0, b = 0;
      decode_px(hw, r, g, b);
      ++lit_count;
      sum_r += static_cast<uint64_t>(r);
      sum_b += static_cast<uint64_t>(b);
      if (r >= 248 && g >= 248 && b >= 248) ++white_clip;
    }
    LATTER_CHECK(lit_count > 0U);
    LATTER_CHECK(sum_b > sum_r + lit_count * 45U);
    LATTER_CHECK(white_clip == 0U);
  }

  // Verify D-109 Jazzy dynamic theme_primary collar recoloring across all 9 geometries
  {
    auto render_jazzy_with_theme = [&](UiColor theme_c) -> std::vector<uint16_t> {
      now_ms += 1000U;  // Clean gap_reset so animation phase matches identically
      fix.prime_full_frame(PageId::HOME, (1U << 5));
      SystemTakeoverState st{};
      st.cx = SCREEN_CX;
      st.cy = SCREEN_CY;
      st.now_ms = now_ms;
      st.va_active = true;
      st.va_status_text = "Listening...";
      st.va_visual_profile_opt = "jazzy";
      st.theme_primary = theme_c;
      st.col_white = UiColor{255, 255, 255};
      st.col_solaris_gold = UiColor{255, 220, 30};
      render_voice_assistant_overlay(fix.surf, st);
      return fix.pixels;
    };
    const std::vector<uint16_t> steel_px = render_jazzy_with_theme(UiColor{107, 142, 158});
    const std::vector<uint16_t> coral_px = render_jazzy_with_theme(UiColor{224, 106, 94});
    size_t diff_cnt = 0U;
    for (size_t i = 0U; i < steel_px.size(); ++i) {
      if (steel_px[i] != coral_px[i]) ++diff_cnt;
    }
    LATTER_CHECK(diff_cnt > 100U);
  }

  // Verify PSRAM eviction & lazy rebuild for wave, perimeter, volumetric & character VA caches
  evict_registered_psram_caches();
  for (const char *prof : {"rim_aura", "filament", "mirage", "ridge", "nebula", "solaris", "jazzy"}) {
    now_ms += 60U;
    fix.prime_full_frame(PageId::HOME, (1U << 5));
    SystemTakeoverState st{};
    st.cx = SCREEN_CX;
    st.cy = SCREEN_CY;
    st.now_ms = now_ms;
    st.va_active = true;
    st.va_tts_received = true;
    st.va_status_text = "Responding...";
    st.va_visual_profile_opt = prof;
    st.theme_primary = UiColor{107, 142, 158};
    st.col_white = UiColor{255, 255, 255};
    st.col_solaris_gold = UiColor{255, 220, 30};
    render_voice_assistant_overlay(fix.surf, st);
    LATTER_CHECK(fix.count_nonzero() > 0U);
  }
  evict_registered_psram_caches();
}

void test_nixie_physical_clock_d118_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  populate_rich_host_state(fix.ctx);
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();

  // 1. Adaptive 4-tube vs 6-tube layout & bezel-safe separation across all 9 geometries
  const bool expect_six = (!LATTER_ROUND_DISPLAY && (SCREEN_W >= 600));
  const NixieClockLayout ly_sec = compute_nixie_clock_layout(SCREEN_CX, SCREEN_CY, true);
  const NixieClockLayout ly_min = compute_nixie_clock_layout(SCREEN_CX, SCREEN_CY, false);
  LATTER_CHECK(ly_sec.six_tube == expect_six);
  LATTER_CHECK(ly_sec.tube_count == (expect_six ? 6 : 4));
  LATTER_CHECK(ly_sec.colon_count == (expect_six ? 2 : 1));
  LATTER_CHECK(!ly_min.six_tube && ly_min.tube_count == 4 && ly_min.colon_count == 1);

  auto check_layout_bounds = [](const NixieClockLayout &ly) {
    LATTER_CHECK(ly.top_y0 >= 0 && ly.bot_y1 <= SCREEN_H);
    const int date_gap = LATTER_ROUND_DISPLAY ? dp_px(16) : dp_px(24);
    const int min_hdr_y = LATTER_ROUND_DISPLAY
                              ? std::max(dp_px(36), kAutoFonts.date / 2 + dp_px(24))
                              : std::max(dp_px(28), kAutoFonts.date / 2 + dp_px(18));
    const int hdr_y = std::max(min_hdr_y, ly.top_y0 - (kAutoFonts.date / 2) - date_gap);
    LATTER_CHECK(ly.top_y0 - (hdr_y + kAutoFonts.date / 2) >= dp_px(12));
    for (int i = 0; i < ly.tube_count; ++i) {
      const auto &tr = ly.tubes[i];
      LATTER_CHECK(tr.x0 >= 0 && tr.x0 + tr.w <= SCREEN_W);
      LATTER_CHECK(tr.base_h >= 6 && tr.y0 - tr.pip_h >= 0 && tr.y0 + tr.h + tr.base_h <= SCREEN_H);
      if (i > 0) {
        LATTER_CHECK(tr.x0 > ly.tubes[i - 1].x0 + ly.tubes[i - 1].w);
      }
      if (LATTER_ROUND_DISPLAY) {
        const int r_top = (tr.w * 44) / 100;
        const int y_sh = tr.y0 + r_top;
        const int y_sb = tr.y0 + tr.h + tr.base_h - 1;
        LATTER_CHECK(is_inside_bezel_for(tr.x0, y_sh, SCREEN_W, SCREEN_H, true, LATTER_IS_WEARABLE != 0, 2, LATTER_CORNER_R));
        LATTER_CHECK(is_inside_bezel_for(tr.x0 + tr.w - 1, y_sh, SCREEN_W, SCREEN_H, true, LATTER_IS_WEARABLE != 0, 2, LATTER_CORNER_R));
        LATTER_CHECK(is_inside_bezel_for(tr.x0, y_sb, SCREEN_W, SCREEN_H, true, LATTER_IS_WEARABLE != 0, 2, LATTER_CORNER_R));
        LATTER_CHECK(is_inside_bezel_for(tr.x0 + tr.w - 1, y_sb, SCREEN_W, SCREEN_H, true, LATTER_IS_WEARABLE != 0, 2, LATTER_CORNER_R));
      }
    }
  };
  check_layout_bounds(ly_sec);
  check_layout_bounds(ly_min);

  auto count_warm_neon_pixels = [&](const std::vector<uint16_t> &px) -> int {
    int warm = 0;
    for (uint16_t raw : px) {
      const uint8_t r = static_cast<uint8_t>(((raw >> 11) & 0x1FU) << 3);
      const uint8_t g = static_cast<uint8_t>(((raw >> 5) & 0x3FU) << 2);
      const uint8_t b = static_cast<uint8_t>((raw & 0x1FU) << 3);
      if (r >= 176U && r > g && g > b) ++warm;
    }
    return warm;
  };

  // 2. Pure OLED #000000 corners, warm neon pixels & dirty-band scissor isolation
  reset_nixie_anim_state();
  prefs.clock_face = static_cast<uint8_t>(ClockFaceStyle::NixieTube);
  prefs.screensaver_style = 0U;        // "Clock Face"
  prefs.screensaver_clock_face = 0U;   // "Match Clock Face"
  prefs.time_format = 1U;
  fix.ctx.clock_face_style_opt = "nixie_tube";
  fix.ctx.now.hour = 9;
  fix.ctx.now.minute = 58;
  fix.ctx.now.second = 0;
  fix.ctx.now_ms = 50000U;

  for (bool show_sec : {true, false}) {
    prefs.show_clock_seconds = show_sec;
    reset_nixie_anim_state();
    fix.fill(0U);
    render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                      ClockRenderMode::ActiveApp);
    LATTER_CHECK(fix.pixels[0] == 0U);
    LATTER_CHECK(fix.pixels[static_cast<size_t>(SCREEN_W) * static_cast<size_t>(SCREEN_H) - 1U] == 0U);
    LATTER_CHECK(count_warm_neon_pixels(fix.pixels) > 200);
    LATTER_CHECK(!is_nixie_animating(fix.ctx.now_ms));
    LATTER_CHECK(!clock_face_needs_live_anim(static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                                             prefs, rs, fix.ctx.now_ms, false));
  }
  // Minimal 3D-curved cylindrical base collar renders cleanly above bot_y1, with pure #000000 below bot_y1
  {
    const bool prev_wx = prefs.clock_show_weather;
    const bool prev_al = prefs.clock_show_alarm;
    prefs.clock_show_weather = false;
    prefs.clock_show_alarm = false;
    prefs.show_clock_seconds = false;
    reset_nixie_anim_state();
    fix.fill(0U);
    render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                      ClockRenderMode::ActiveApp);
    int collar_lit = 0;
    const auto &t0 = ly_min.tubes[0];
    for (int y = t0.y0 + t0.h; y < t0.y0 + t0.h + t0.base_h; ++y) {
      const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
      for (int x = t0.x0; x < t0.x0 + t0.w; ++x) {
        if (fix.pixels[row + static_cast<size_t>(x)] != 0U) ++collar_lit;
      }
    }
    LATTER_CHECK(collar_lit > t0.w * 2);
    for (int y = ly_min.bot_y1; y < SCREEN_H; ++y) {
      const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
      for (int x = 0; x < SCREEN_W; ++x) {
        LATTER_CHECK(fix.pixels[row + static_cast<size_t>(x)] == 0U);
      }
    }
    prefs.clock_show_weather = prev_wx;
    prefs.clock_show_alarm = prev_al;
  }
  verify_scissor_band_isolation(fix, PageId::CLOCK, 110, 249);

  // 3. CrossFade (~280 ms) & HourlyRoll (> 900 ms) transitions + strict 0-FPS idle settle
  prefs.show_clock_seconds = false;
  reset_nixie_anim_state();
  fix.ctx.now.hour = 9;
  fix.ctx.now.minute = 58;
  fix.ctx.now.second = 0;
  fix.ctx.now_ms = 50000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(!is_nixie_animating(50000U));

  // Minute change 09:58 -> 09:59 triggers 280 ms incandescent CrossFade
  fix.ctx.now.minute = 59;
  fix.ctx.now_ms = 110000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(is_nixie_animating(110000U));

  fix.ctx.now_ms = 110120U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(is_nixie_animating(110120U));
  LATTER_CHECK(count_warm_neon_pixels(fix.pixels) > 200);

  fix.ctx.now_ms = 110300U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(!is_nixie_animating(110300U));

  // Genuine top-of-hour rollover 09:59 -> 10:00 triggers staggered HourlyRoll (> 900 ms)
  fix.ctx.now.hour = 10;
  fix.ctx.now.minute = 0;
  fix.ctx.now.second = 0;
  fix.ctx.now_ms = 170000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(is_nixie_animating(170000U));

  fix.ctx.now_ms = 170500U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(is_nixie_animating(170500U));
  LATTER_CHECK(count_warm_neon_pixels(fix.pixels) > 200);

  fix.ctx.now_ms = 171500U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(!is_nixie_animating(171500U));

  // Safety auto-expiry without re-rendering
  fix.ctx.now.minute = 1;
  fix.ctx.now_ms = 230000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(is_nixie_animating(230000U));
  LATTER_CHECK(!is_nixie_animating(230600U));

  // 4. Screensaver finite transition scheduling via compute_post_frame_schedule()
  rs.nav.display_power_state = 1;
  reset_nixie_anim_state();
  fix.ctx.now.hour = 10;
  fix.ctx.now.minute = 1;
  fix.ctx.now.second = 0;
  fix.ctx.now_ms = 260000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::Screensaver);
  FrameRenderPlan ss_plan{};
  ss_plan.takeover_sig = (1U << 3);
  ss_plan.takeover_st.screensaver_style_opt = "clock_face";
  LATTER_CHECK(!compute_post_frame_schedule(fix.ctx, ss_plan).anim_full);

  fix.ctx.now.minute = 2;
  fix.ctx.now_ms = 320000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::Screensaver);
  LATTER_CHECK(compute_post_frame_schedule(fix.ctx, ss_plan).anim_full);

  fix.ctx.now_ms = 320320U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::Screensaver);
  LATTER_CHECK(!compute_post_frame_schedule(fix.ctx, ss_plan).anim_full);

  // 5. Evictable PSRAM cache drop & clean re-bake
  nixie_cache_drop();
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::NixieTube),
                    ClockRenderMode::Screensaver);
  LATTER_CHECK(count_warm_neon_pixels(fix.pixels) > 200);

  reset_nixie_anim_state();
  nixie_cache_drop();
}

void test_clock_faces_tabular_centering_and_single_twelve_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  populate_rich_host_state(fix.ctx);
  dirty_band() = DirtyBandTracker{};
  auto &prefs = persisted_prefs();
  auto &ws = weather_state();

  // 1. Minimal Digital: zero-jitter 8:50 -> 8:51 (12h, inline AM/PM & :SS lockup)
  prefs.time_format = 0U;
  prefs.clock_show_weather = false;
  prefs.clock_show_alarm = false;
  fix.ctx.now.hour = 8;
  fix.ctx.now.second = 42;
  fix.ctx.now_ms = 80000U;

  for (bool show_sec : {false, true}) {
    prefs.show_clock_seconds = show_sec;
    fix.ctx.now.minute = 50;
    fix.fill(0U);
    render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::MinimalDigital),
                      ClockRenderMode::ActiveApp);
    const std::vector<uint16_t> px_50 = fix.pixels;

    fix.ctx.now.minute = 51;
    fix.fill(0U);
    render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::MinimalDigital),
                      ClockRenderMode::ActiveApp);
    const std::vector<uint16_t> &px_51 = fix.pixels;

    LATTER_CHECK(px_50 != px_51);
    // Left portion of the time band (hour '8' and ':' — well left of the changing '0'/'1' ones digit)
    // must remain 100% bit-identical across 8:50 -> 8:51.
    const int ty0 = std::max(0, SCREEN_CY - dp_px(10) - kAutoFonts.time / 2);
    const int ty1 = std::min(SCREEN_H - 1, SCREEN_CY - dp_px(10) + kAutoFonts.time / 2);
    const int split_x = std::max(1, SCREEN_CX - dp_px(12));
    int lit_left = 0;
    for (int y = ty0; y <= ty1; ++y) {
      const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
      for (int x = 0; x < split_x; ++x) {
        LATTER_CHECK(px_50[row + static_cast<size_t>(x)] == px_51[row + static_cast<size_t>(x)]);
        if (px_50[row + static_cast<size_t>(x)] != 0U) ++lit_left;
      }
    }
    LATTER_CHECK(lit_left > 20);
  }

  // 2. Minimal Digital complication centering: "[sun] 43°  Sunny" centered within <= 4 px of SCREEN_CX
  prefs.clock_show_weather = true;
  prefs.clock_show_alarm = false;
  prefs.show_clock_seconds = false;
  ws.condition = "sunny";
  ws.sun_state = "above_horizon";
  ws.temperature = 43.0f;
  fix.ctx.now.hour = 8;
  fix.ctx.now.minute = 48;  // (8*60+48)%16 == 0 -> micro-orbit ox == 0 for exact centering check
  fix.ctx.now.second = 0;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::MinimalDigital),
                    ClockRenderMode::Screensaver);
  const int comp_y0 = std::min(SCREEN_H - 1, SCREEN_CY - dp_px(10) + kAutoFonts.ambient_time / 2 + dp_px(4));
  int min_x = SCREEN_W, max_x = -1;
  for (int y = comp_y0; y < SCREEN_H; ++y) {
    const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
    for (int x = 0; x < SCREEN_W; ++x) {
      if (fix.pixels[row + static_cast<size_t>(x)] != 0U) {
        if (x < min_x) min_x = x;
        if (x > max_x) max_x = x;
      }
    }
  }
  LATTER_CHECK(min_x < max_x);
  const int comp_mid = (min_x + max_x) / 2;
  LATTER_CHECK(std::abs(comp_mid - SCREEN_CX) <= 4);

  // 3. Poster Stack: zero-jitter 08:50 -> 08:51 preserves upper HH block identically
  prefs.clock_show_weather = false;
  prefs.clock_show_alarm = false;
  prefs.show_clock_seconds = false;
  fix.ctx.now.hour = 8;
  fix.ctx.now.minute = 50;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::PosterStack),
                    ClockRenderMode::ActiveApp);
  const std::vector<uint16_t> ps_50 = fix.pixels;
  fix.ctx.now.minute = 51;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::PosterStack),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(ps_50 != fix.pixels);
  const int ps_hh_bot = std::max(1, SCREEN_CY - dp_px(18));
  for (int y = 0; y < ps_hh_bot; ++y) {
    const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
    for (int x = 0; x < SCREEN_W; ++x) {
      LATTER_CHECK(ps_50[row + static_cast<size_t>(x)] == fix.pixels[row + static_cast<size_t>(x)]);
    }
  }

  // 4. Hybrid Ring & Chronograph: single 12:00 cardinal baton (centerline lit at 12 o'clock)
  for (ClockFaceStyle dial_face : {ClockFaceStyle::HybridRing, ClockFaceStyle::Chronograph}) {
    prefs.show_clock_seconds = true;
    prefs.clock_show_weather = true;
    fix.ctx.now.hour = 8;
    fix.ctx.now.minute = 51;
    fix.ctx.now.second = 25;  // Keep seconds hand/tip away from 12:00
    fix.fill(0U);
    render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(dial_face), ClockRenderMode::ActiveApp);

    const bool is_wide = (SCREEN_W * 100 >= SCREEN_H * 135);
    const int dial_cx = is_wide ? ((SCREEN_W * 34) / 100) : SCREEN_CX;
    const int r_dial = is_wide
                           ? std::min((SCREEN_H * 44) / 100, (SCREEN_W * 28) / 100)
                           : canvas_px((dial_face == ClockFaceStyle::HybridRing) ? 220 : 222);
    int twelve_lit = 0;
    const int y_top = std::max(0, SCREEN_CY - r_dial + 2);
    const int y_bot = std::min(SCREEN_H - 1, SCREEN_CY - r_dial + std::max(6, (r_dial * 8) / 100));
    for (int y = y_top; y <= y_bot; ++y) {
      const uint16_t raw = fix.pixels[static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(dial_cx)];
      const uint8_t r = static_cast<uint8_t>(((raw >> 11) & 0x1FU) << 3);
      const uint8_t g = static_cast<uint8_t>(((raw >> 5) & 0x3FU) << 2);
      const uint8_t b = static_cast<uint8_t>((raw & 0x1FU) << 3);
      if (r >= 200U && g >= 200U && b >= 200U) ++twelve_lit;
    }
    LATTER_CHECK(twelve_lit >= 3);
  }
}

void test_split_flap_mechanical_flip_d118_9geom() {
  using namespace latter_ui;
  using namespace latter_core;

  HostSurfaceFixture fix{};
  populate_rich_host_state(fix.ctx);
  auto &prefs = persisted_prefs();
  prefs.clock_face = static_cast<uint8_t>(ClockFaceStyle::SplitFlap);
  prefs.time_format = 0U;
  prefs.show_clock_seconds = true;
  prefs.clock_show_weather = true;
  prefs.clock_show_alarm = false;
  fix.ctx.clock_face_style_opt = "split_flap";

  auto count_diff = [](const std::vector<uint16_t> &a, const std::vector<uint16_t> &b) -> int {
    int diff = 0;
    const size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
      if (a[i] != b[i]) ++diff;
    }
    return diff;
  };

  reset_split_flap_state();
  split_flap_cache_drop();

  // 1. Initial settled 08:50 frame -> 0 FPS idle
  fix.ctx.now.hour = 8;
  fix.ctx.now.minute = 50;
  fix.ctx.now.second = 59;
  fix.ctx.now_ms = 50000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(!is_split_flap_animating(50000U));
  const std::vector<uint16_t> prev_px = fix.pixels;

  // 2. Minute change 08:50 -> 08:51 starts 540 ms mechanical flip
  fix.ctx.now.minute = 51;
  fix.ctx.now.second = 0;
  fix.ctx.now_ms = 60000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(is_split_flap_animating(60000U));

  // Phase 1 (t = 140 ms): falling upper leaf
  fix.ctx.now_ms = 60140U;
  LATTER_CHECK(is_split_flap_animating(60140U));
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  const std::vector<uint16_t> p1_px = fix.pixels;

  // Dirty-band scissor isolation during an active mid-flip frame
  verify_scissor_band_isolation(fix, PageId::CLOCK, 110, 249);

  // Phase 2 (t = 390 ms): unfolding lower leaf
  fix.ctx.now_ms = 60390U;
  LATTER_CHECK(is_split_flap_animating(60390U));
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  const std::vector<uint16_t> p2_px = fix.pixels;

  // Safety margin keeps is_split_flap_animating() true at t = 550 ms so prepare_frame_plan() runs the settle frame
  fix.ctx.now_ms = 60550U;
  LATTER_CHECK(is_split_flap_animating(60550U));
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  const std::vector<uint16_t> cur_px = fix.pixels;
  // Settle frame clears anim_start_ms -> strictly 0 FPS idle
  LATTER_CHECK(!is_split_flap_animating(60550U));

  LATTER_CHECK(count_diff(prev_px, p1_px) > 100);
  LATTER_CHECK(count_diff(p1_px, p2_px) > 100);
  LATTER_CHECK(count_diff(p2_px, cur_px) > 100);
  LATTER_CHECK(count_diff(prev_px, cur_px) > 50);

  // 3. PSRAM eviction & re-bake safety on subsequent minute flip (08:51 -> 08:52)
  split_flap_cache_drop();
  fix.ctx.now.minute = 52;
  fix.ctx.now_ms = 120000U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  fix.ctx.now_ms = 120200U;
  LATTER_CHECK(is_split_flap_animating(120200U));
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(count_diff(cur_px, fix.pixels) > 100);
  fix.ctx.now_ms = 120600U;
  fix.fill(0U);
  render_clock_face(fix.surf, fix.ctx, static_cast<uint8_t>(ClockFaceStyle::SplitFlap),
                    ClockRenderMode::ActiveApp);
  LATTER_CHECK(!is_split_flap_animating(120600U));
}

void test_p4_telemetry_perf_fixes_9geom() {
  using namespace latter_core;
  using namespace latter_ui;

  // 1. Power-of-2 256-entry fast_sin/fast_cos/fast_sincos accuracy, negative wrap & large-angle fmod fallback.
  {
    float max_sin_err = 0.0f;
    float max_cos_err = 0.0f;
    for (int i = -500; i <= 500; ++i) {
      const float rad = static_cast<float>(i) * (40.0f * PI_F / 1000.0f);
      const float fs = fast_sin(rad);
      const float fc = fast_cos(rad);
      float sc_s = 0.0f, sc_c = 0.0f;
      fast_sincos(rad, sc_s, sc_c);
      LATTER_CHECK(std::fabs(fs - sc_s) < 1e-6f);
      LATTER_CHECK(std::fabs(fc - sc_c) < 1e-6f);
      max_sin_err = std::max(max_sin_err, std::fabs(fs - std::sin(rad)));
      max_cos_err = std::max(max_cos_err, std::fabs(fc - std::cos(rad)));
    }
    LATTER_CHECK(max_sin_err < 2.5e-4f);
    LATTER_CHECK(max_cos_err < 2.5e-4f);
    for (float edge : {-1e-4f, -PI_F, -1.5f * PI_F, 1e6f, -1e6f}) {
      float s = 0.0f, c = 0.0f;
      fast_sincos(edge, s, c);
      LATTER_CHECK(std::isfinite(s) && std::isfinite(c));
      LATTER_CHECK(std::fabs(s - std::sin(edge)) < 5e-3f);
      LATTER_CHECK(std::fabs(c - std::cos(edge)) < 5e-3f);
    }
  }

  // 2. Cached render_lunar_halo bit-for-bit parity across endian modes 1..4, clip-band preservation,
  //    phase/fog invalidation, and clean rebuild after PSRAM cache eviction.
  {
    HostSurfaceFixture fix{};
    const int saved_endian = active_frame_endian_mode();
    const int moon_r = std::max(28, std::min(SCREEN_W, SCREEN_H) / 6);
    for (int mode : {1, 2, 3, 4}) {
      evict_registered_psram_caches();
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
      const uint16_t bg_hw = encode_hw_rgb565(UiColor{10, 18, 36});
      fix.fill(bg_hw);
      reset_clip_y_band();
      render_lunar_halo(fix.surf, SCREEN_CX, SCREEN_CY, moon_r, false, 0.5);
      const std::vector<uint16_t> cold_px = fix.pixels;
      bool changed = false;
      for (uint16_t px : cold_px) {
        if (px != bg_hw) {
          changed = true;
          break;
        }
      }
      LATTER_CHECK(changed);

      // Warm cache hit must match cold bake bit-for-bit.
      fix.fill(bg_hw);
      render_lunar_halo(fix.surf, SCREEN_CX, SCREEN_CY, moon_r, false, 0.5);
      LATTER_CHECK(fix.pixels == cold_px);

      if (mode == 1) {
        // Clip-band preservation on cached hit.
        const int cy0 = std::max(0, SCREEN_CY - 8);
        const int cy1 = std::min(SCREEN_H - 1, SCREEN_CY + 8);
        const uint16_t kSent = 0x1357U;
        fix.fill(kSent);
        set_clip_y_band(cy0, cy1);
        render_lunar_halo(fix.surf, SCREEN_CX, SCREEN_CY, moon_r, false, 0.5);
        reset_clip_y_band();
        bool in_band_changed = false;
        for (int y = 0; y < SCREEN_H; ++y) {
          const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
          if (y < cy0 || y > cy1) {
            for (int x = 0; x < SCREEN_W; ++x) {
              LATTER_CHECK(fix.pixels[row + static_cast<size_t>(x)] == kSent);
            }
          } else {
            for (int x = 0; x < SCREEN_W; ++x) {
              if (fix.pixels[row + static_cast<size_t>(x)] != kSent) in_band_changed = true;
            }
          }
        }
        LATTER_CHECK(in_band_changed);

        // Phase bucket & fog/mist change invalidates cached halo cleanly.
        fix.fill(bg_hw);
        render_lunar_halo(fix.surf, SCREEN_CX, SCREEN_CY, moon_r, false, 0.12);
        LATTER_CHECK(fix.pixels != cold_px);

        fix.fill(bg_hw);
        render_lunar_halo(fix.surf, SCREEN_CX, SCREEN_CY, moon_r, true, 0.5);
        LATTER_CHECK(fix.pixels != cold_px);

        // Full PSRAM cache eviction rebuilds identically to cold bake.
        evict_registered_psram_caches();
        fix.fill(bg_hw);
        render_lunar_halo(fix.surf, SCREEN_CX, SCREEN_CY, moon_r, false, 0.5);
        LATTER_CHECK(fix.pixels == cold_px);
      }
    }
    active_frame_endian_mode() = saved_endian;
    evict_registered_psram_caches();
  }

  // 3. Mid-download remote_album_art suppression: inflight_art_url non-empty hides half-decoded art
  //    buffer on PageId::MUSIC and resumes cleanly once download completes.
  {
    HostSurfaceFixture fix{};
    populate_rich_host_state(fix.ctx);
    auto &rs = runtime_state();
    auto &ms = media_state();
    ms.is_local = false;
    ms.playing = true;
    rs.nav.gui_page = PageId::MUSIC;
    rs.music.view = MusicView::NOW_PLAYING;
    fix.ctx.music_fullscreen_art_opt = "Full";

    const int aw = 64, ah = 64;
    std::vector<uint16_t> red_art(static_cast<size_t>(aw * ah),
                                  encode_hw_rgb565_unmapped(UiColor{220, 40, 40}));
    fix.ctx.album_art = ArtImageView{};
    fix.ctx.remote_album_art = ArtImageView{red_art.data(), aw, ah};

    art_canvas_drop_all();
    rs.music.inflight_art_url = "http://ha.local/api/latter/art/track_42";
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_music_page(fix.surf, fix.ctx);
    LATTER_CHECK(!backdrop_active());

    rs.music.inflight_art_url.clear();
    fix.fill(0U);
    frame_base_begin();
    frame_hits().clear();
    render_music_page(fix.surf, fix.ctx);
    LATTER_CHECK(backdrop_active());
    art_canvas_drop_all();
  }

  // 4. Baked rain/storm horizon mist + 3-way cloud blitter & merged ray+cloud band tiling parity
  //    across endian modes 1..4 (including daytime partlycloudy & sunny crepuscular rays).
  {
    HostSurfaceFixture fix{};
    const int saved_endian = active_frame_endian_mode();
    for (int mode : {1, 2, 3, 4}) {
      evict_registered_psram_caches();
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
      for (const char *cond : {"lightning-rainy", "pouring", "rainy", "partlycloudy", "sunny"}) {
        for (uint32_t t_ms : {12000U, 12060U}) {
          fix.fill(0U);
          frame_base_begin();
          render_weather_motion_wallpaper(fix.surf, SCREEN_CX, SCREEN_CY, t_ms, cond, false, 0.5,
                                          layout().celestial_x, layout().celestial_y, 0.0f, 0.0f, true);
          size_t lit = 0U;
          for (size_t i = 0U; i < fix.pixels.size(); i += 13U) {
            if (fix.pixels[i] != 0U) ++lit;
          }
          LATTER_CHECK(lit > 64U);
        }
      }
    }
    // Partial calm-sky band strictly above Home dock preserves dock sentinel rows (zero dock draw/alloc).
    fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, 1);
    populate_rich_host_state(fix.ctx);
    runtime_state().nav.gui_page = PageId::HOME;
    runtime_state().nav.home_subpage = HomeSubpage::MAIN;
    const int dock_top = std::max(8, layout().dock_y - layout().dock_r - 12);
    verify_scissor_band_isolation(fix, PageId::HOME, 0, dock_top - 4);
    active_frame_endian_mode() = saved_endian;
    evict_registered_psram_caches();
  }

  // 5. Volumetric VA (Nebula & Solaris) 8-byte L2-resident polar grid, LUT glow discs & bounded trig
  //    across all VA stages, endian modes 1 & 3, and PSRAM cache eviction.
  {
    HostSurfaceFixture fix{};
    const int saved_endian = active_frame_endian_mode();
    SystemTakeoverState st{};
    st.cx = SCREEN_CX;
    st.cy = SCREEN_CY;
    st.now_ms = 50000U;
    st.va_active = true;
    st.theme_primary = UiColor{0x5A, 0x9C, 0xC8};
    st.col_white = UiColor{255, 255, 255};
    st.col_solaris_gold = UiColor{255, 220, 30};

    for (int mode : {1, 3}) {
      fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, mode);
      for (const char *prof : {"nebula", "solaris"}) {
        st.va_visual_profile_opt = prof;
        for (int stage = 0; stage < 4; ++stage) {
          st.va_vad_active = (stage == 1);
          st.va_status_text = (stage == 2) ? "Thinking..." : ((stage == 3) ? "Responding..." : "Listening...");
          st.va_tts_received = (stage == 3);
          st.now_ms += 40U;
          fix.fill(0U);
          frame_base_begin();
          render_voice_assistant_overlay(fix.surf, st);
          size_t non_black = 0U;
          for (size_t i = 0U; i < fix.pixels.size(); i += 11U) {
            if (fix.pixels[i] != 0U) ++non_black;
          }
          LATTER_CHECK(non_black > 32U);
        }
      }
    }
    active_frame_endian_mode() = saved_endian;
    evict_registered_psram_caches();
    fix.fill(0U);
    frame_base_begin();
    st.va_visual_profile_opt = "solaris";
    st.now_ms += 40U;
    render_voice_assistant_overlay(fix.surf, st);
    evict_registered_psram_caches();
  }

  reset_runtime_state();
}

}  // namespace

void run_lpk2_fuzz_tests();

void run_ui_clocks_and_va_tests() {
  test_va_8_profiles_stages_rim_aura_and_psram_eviction();
  test_nixie_physical_clock_d118_9geom();
  test_clock_faces_tabular_centering_and_single_twelve_9geom();
  test_split_flap_mechanical_flip_d118_9geom();
  test_p4_telemetry_perf_fixes_9geom();
  run_lpk2_fuzz_tests();
}

}  // namespace latter_test
