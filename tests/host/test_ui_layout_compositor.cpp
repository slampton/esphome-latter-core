#include "test_harness.h"

#include <limits>

namespace latter_test {

namespace {

struct HostRgb {
  uint8_t r{0};
  uint8_t g{0};
  uint8_t b{0};
};

enum class HostGlassVariant : uint8_t {
  Clear = 0,
  ReadableDark = 1,
};

float host_srgb_chan(uint8_t v) {
  const float x = static_cast<float>(v) * (1.0f / 255.0f);
  return (x <= 0.04045f) ? (x * (1.0f / 12.92f)) : std::pow((x + 0.055f) * (1.0f / 1.055f), 2.4f);
}

float host_rel_lum(HostRgb c) {
  return 0.2126f * host_srgb_chan(c.r) + 0.7152f * host_srgb_chan(c.g) + 0.0722f * host_srgb_chan(c.b);
}

float host_contrast(float la, float lb) {
  return (la > lb) ? ((la + 0.05f) / (lb + 0.05f)) : ((lb + 0.05f) / (la + 0.05f));
}

HostRgb host_mix_q8(HostRgb under, HostRgb over, int a) {
  a = std::clamp(a, 0, 256);
  const int ia = 256 - a;
  return {
      static_cast<uint8_t>((static_cast<int>(over.r) * a + static_cast<int>(under.r) * ia + 128) >> 8),
      static_cast<uint8_t>((static_cast<int>(over.g) * a + static_cast<int>(under.g) * ia + 128) >> 8),
      static_cast<uint8_t>((static_cast<int>(over.b) * a + static_cast<int>(under.b) * ia + 128) >> 8),
  };
}

int host_glass_alpha_for_text(HostRgb tint, HostRgb backdrop, HostRgb text, int min_alpha_q8) {
  const float lt = host_rel_lum(text);
  const int start_a = std::clamp(min_alpha_q8, 0, 256);
  for (int a = start_a; a < 256; a += 8) {
    if (host_contrast(lt, host_rel_lum(host_mix_q8(backdrop, tint, a))) >= 5.0f) return a;
  }
  return 256;
}

void host_resolve_glass_fill(bool bd_valid, HostRgb bd_bright, HostRgb bd_mean,
                             HostRgb tint, HostRgb ref_text, HostGlassVariant variant,
                             HostRgb &out_tint, int &out_a_top, int &out_a_bot) {
  constexpr HostRgb kHomePill{175, 190, 210};
  constexpr HostRgb kWhite{255, 255, 255};
  constexpr int kAlphaClearBase = 104;
  constexpr int kAlphaReadableMin = 208;

  const bool dark_tint = (std::max({tint.r, tint.g, tint.b}) <= 160);
  const bool is_readable = (variant == HostGlassVariant::ReadableDark);

  if (!is_readable) {
    const int mx = std::max({static_cast<int>(tint.r), static_cast<int>(tint.g), static_cast<int>(tint.b)});
    const int mn = std::min({static_cast<int>(tint.r), static_cast<int>(tint.g), static_cast<int>(tint.b)});
    const int chroma = mx - mn;
    const bool sem_tint = (chroma > 12) &&
                          !(tint.r == kHomePill.r && tint.g == kHomePill.g && tint.b == kHomePill.b) &&
                          !(tint.r <= tint.g && tint.g <= tint.b && mx <= 96 && chroma <= 30);
    const int frost_q8 = dark_tint ? (sem_tint ? 32 : 54) : 0;
    out_tint = (frost_q8 > 0) ? host_mix_q8(tint, kHomePill, frost_q8) : tint;
    const int da = dark_tint ? 12 : 0;
    out_a_top = std::min(256, kAlphaClearBase + da);
    out_a_bot = std::max(0, kAlphaClearBase - (da * 2) / 3);
    return;
  }

  (void)bd_mean;
  out_tint = tint;
  const HostRgb contrast_fg = ((static_cast<int>(ref_text.r) + ref_text.g + ref_text.b) < 48) ? kWhite : ref_text;
  const float fg_lum = host_rel_lum(contrast_fg);

  const int base_a = bd_valid
      ? host_glass_alpha_for_text(out_tint, bd_bright, contrast_fg, kAlphaReadableMin)
      : kAlphaReadableMin;
  const int da = 8;
  out_a_top = std::min(256, base_a + da);
  out_a_bot = std::max(200, base_a - (da * 2) / 3);
  if (bd_valid && host_contrast(fg_lum, host_rel_lum(host_mix_q8(bd_bright, out_tint, out_a_bot))) < 4.5f) {
    out_a_bot = base_a;
  }
}

void test_ui_layout_hit_table_and_dirty_band() {
  const auto ref = latter_ui::compute_panel_layout(466, 466, true, false, 266, 233, 100, false);
  const auto ref_kin = latter_ui::KinematicMetrics::for_ppi(266);
  LATTER_CHECK(ref_kin.slider_start_px == 7 && ref_kin.tap_slop_px == 17 && ref_kin.swipe_live_px == 25);
  LATTER_CHECK(ref.dock_r == 29 && ref.dock_hit_r >= 41);
  LATTER_CHECK(ref.back_y < ref.home_bar_y && ref.home_bar_y < 466);
  LATTER_CHECK(latter_ui::dp_px_for(233, 1000) == 233);
  LATTER_CHECK(latter_ui::dp_px_for(100, 1184) == 118);
  LATTER_CHECK(latter_ui::dp_px_for(100, 900) == 90);
  LATTER_CHECK(latter_ui::dp_px_for(100, 1385) == 139);

  for (const auto &p : kAllNinePanels) {
    const auto ly = latter_ui::compute_panel_layout(
        p.w, p.h, p.round, p.wearable, p.ppi, p.corner_r, p.view_scale_pct, p.stationary);
    const auto kin = latter_ui::KinematicMetrics::for_ppi(p.ppi);
    LATTER_CHECK(kin.slider_start_px >= 3 && kin.tap_slop_px > kin.slider_start_px && kin.swipe_live_px > kin.tap_slop_px);
    LATTER_CHECK(ly.dock_hit_r >= latter_ui::mm_to_px_for(3.6f, p.ppi));
    LATTER_CHECK(ly.hdr_y > 0 && ly.hdr_y < ly.sub_hdr_y && ly.sub_hdr_y < ly.dock_y);
    LATTER_CHECK(ly.dock_y < ly.back_y && ly.back_y < ly.home_bar_y && ly.home_bar_y < p.h);
    LATTER_CHECK(ly.list_card_w > 0 && ly.list_card_w <= p.w);
    LATTER_CHECK(ly.scale_milli >= 760);

    for (int frac : {18, 35, 50, 72, 85}) {
      const int y = (p.h * frac) / 100;
      const int inset = latter_ui::dp_px_for(12, ly.scale_milli);
      const int span = latter_ui::safe_span_for(y, p.w, p.h, p.round, p.wearable, inset, p.corner_r);
      LATTER_CHECK(span > 0 && span <= p.w - 2 * inset);
      if (p.round) {
        const int r = p.w / 2;
        const int dy = std::abs(y - p.h / 2);
        const int chord = 2 * latter_ui::chord_half_span_constexpr(r, dy, false);
        LATTER_CHECK(span <= std::max(0, chord - 2 * inset));
        if (frac == 50) LATTER_CHECK(latter_ui::chord_half_span_constexpr(r, 0, false) == r);
      }
    }

    if (p.w == 480 && p.h == 480 && !p.round && !p.wearable) {
      constexpr int kMobileCornerR = 76;
      constexpr int kMobilePad = 3;
      constexpr int kMobileCrOut = kMobileCornerR - kMobilePad;
      const double diag_outer_px = static_cast<double>(kMobileCornerR) -
                                   static_cast<double>(kMobileCrOut) * 0.7071067811865475;
      LATTER_CHECK(diag_outer_px >= 24.0 && diag_outer_px <= 25.0);
      const int hdr_span_cr76 = latter_ui::safe_span_for(28, 480, 480, false, false, 16, kMobileCornerR);
      const int hdr_span_cr0 = latter_ui::safe_span_for(28, 480, 480, false, false, 16, 0);
      const int mid_span_cr76 = latter_ui::safe_span_for(240, 480, 480, false, false, 16, kMobileCornerR);
      // Exact radial SDF clearance: cr=76, inset=16 -> r_eff=60, dy=48 -> dx=36 -> x_in=40 -> span=400.
      LATTER_CHECK(hdr_span_cr76 < hdr_span_cr0 && hdr_span_cr76 == 400 && mid_span_cr76 == 448);
    }

    latter_ui::FrameHitTable tbl;
    tbl.clear();
    LATTER_CHECK(tbl.count == 0 && tbl.dropped_count == 0U);

    const int cx = p.w / 2;
    const int card_w = ly.list_card_w;
    const int card_x = cx - card_w / 2;
    const int card_y = ly.sub_hdr_y + 12;
    const int card_h = 44;

    tbl.add_rect(card_x, card_y, card_w, card_h,
                 latter_ui::WidgetId::REMOTE_SLOT_CARD,
                 latter_ui::kHitTap, 0);
    tbl.add_rect(card_x, card_y, card_w, card_h + 2,
                 latter_ui::WidgetId::REMOTE_SLOT_CARD,
                 latter_ui::kHitTap, 0);
    LATTER_CHECK(tbl.count == 1 && tbl.find_by_id(latter_ui::WidgetId::REMOTE_SLOT_CARD) != nullptr);

    const int sl_y = card_y + card_h + 16;
    tbl.add_rect(card_x, sl_y, card_w, 24,
                 latter_ui::WidgetId::SYS_TOGGLE_ROW,
                 latter_ui::kHitHorizSlider, 1);
    tbl.add_circle(cx, ly.back_y, 24,
                   latter_ui::WidgetId::REMOTE_PRIMARY_PWR,
                   latter_ui::kHitTap | latter_ui::kHitCircle, 0);
    tbl.add_centered_rect(cx, ly.back_y, 80, 40,
                          latter_ui::WidgetId::PIN_PAD_CANCEL,
                          latter_ui::kHitTap, 0);

    LATTER_CHECK(tbl.count == 4);

    const auto *top_hit = tbl.hit_test(cx, ly.back_y, latter_ui::kHitTap);
    LATTER_CHECK(top_hit != nullptr && top_hit->widget_id == latter_ui::WidgetId::PIN_PAD_CANCEL);

    const auto *drag_hit = tbl.hit_test(cx, sl_y + 12, latter_ui::kHitHorizSlider);
    LATTER_CHECK(drag_hit != nullptr && drag_hit->widget_id == latter_ui::WidgetId::SYS_TOGGLE_ROW);
    LATTER_CHECK(drag_hit->norm_x(card_x - 50) == 0.0f);
    LATTER_CHECK(drag_hit->norm_x(card_x + card_w + 50) == 1.0f);
    LATTER_CHECK(std::fabs(drag_hit->norm_x(card_x + card_w / 2) - 0.5f) < 0.02f);

    int ay0 = -1, ay1 = -1;
    latter_ui::DirtyBandTracker::align_band(85, 210, p.h, ay0, ay1);
    LATTER_CHECK(ay0 == 84 && ay1 == 211 && ((ay1 - ay0 + 1) % 2) == 0);
    latter_ui::DirtyBandTracker::align_band(-15, p.h + 40, p.h, ay0, ay1);
    LATTER_CHECK(ay0 == 0 && ay1 == p.h - 1 && ((ay1 - ay0 + 1) % 2) == 0);
  }

  auto &db = latter_ui::dirty_band();
  db = latter_ui::DirtyBandTracker{};
  const uint32_t sig_idle = latter_ui::compute_takeover_signature(false, false, true, 0, false, false, false, false);
  const uint32_t sig_va   = latter_ui::compute_takeover_signature(false, false, true, 0, false, true,  false, false);
  LATTER_CHECK(sig_idle != sig_va);

  latter_core::runtime_state().nav.gui_page = latter_core::PageId::HOME;
  latter_core::runtime_state().nav.home_subpage = latter_ui::HomeSubpage::MAIN;
  latter_core::runtime_state().nav.home_dock_page = 0;
  const int home_sub_dock0 = latter_ui::compute_active_subpage_id();
  latter_core::runtime_state().nav.home_dock_page = 1;
  const int home_sub_dock1 = latter_ui::compute_active_subpage_id();
  latter_core::runtime_state().nav.home_dock_page = 0;
  LATTER_CHECK(home_sub_dock0 != home_sub_dock1);

  db.begin_frame(1, home_sub_dock0, sig_idle, false);
  LATTER_CHECK(db.is_full() && db.band_y0() == 0 && db.band_y1() == latter_ui::SCREEN_H - 1);

  latter_ui::mark_dirty_band(13, 60);
  latter_ui::mark_dirty_band(180, 232);
  db.begin_frame(1, home_sub_dock0, sig_idle, false);
  LATTER_CHECK(!db.is_full() && db.band_y0() == 12 && db.band_y1() == 233);

  latter_ui::mark_dirty_band(40, 80);
  db.begin_frame(1, home_sub_dock1, sig_idle, false);
  LATTER_CHECK(db.is_full());

  latter_ui::mark_dirty_band(40, 80);
  db.begin_frame(1, home_sub_dock1, sig_va, false);
  LATTER_CHECK(db.is_full());

  static_assert(sizeof(latter_ui::HitRegion) == 16, "HitRegion must stay 16 bytes");
  latter_ui::FrameHitTable pad_ht{};
  pad_ht.add_circle(638, 216, 28, latter_ui::WidgetId::MUSIC_VOL_UP_STEP,
                    latter_ui::kHitTap | latter_ui::kHitCircle, 1, 40);
  pad_ht.add_circle(540, 216, 34, latter_ui::WidgetId::MUSIC_NEXT_BTN,
                    latter_ui::kHitTap | latter_ui::kHitCircle, 0, 28);
  LATTER_CHECK(pad_ht.hit_test(638, 216 - 52, latter_ui::kHitTap)->widget_id == latter_ui::WidgetId::MUSIC_VOL_UP_STEP);
  LATTER_CHECK(pad_ht.hit_test(540 + 30, 216, latter_ui::kHitTap)->widget_id == latter_ui::WidgetId::MUSIC_NEXT_BTN);
  LATTER_CHECK(pad_ht.hit_test(602, 216, latter_ui::kHitTap)->widget_id == latter_ui::WidgetId::MUSIC_VOL_UP_STEP);
}

void test_phase2_glass_and_scissor_compositor() {
  auto &db = latter_ui::dirty_band();
  db = latter_ui::DirtyBandTracker{};
  const uint32_t sig_idle = latter_ui::compute_takeover_signature(false, false, true, 0, false, false, false, false);
  const uint32_t sig_notif = latter_ui::compute_takeover_signature(false, false, true, 0, false, false, false, true);
  latter_core::runtime_state().nav.gui_page = latter_core::PageId::HOME;
  latter_core::runtime_state().nav.home_subpage = latter_ui::HomeSubpage::MAIN;
  latter_core::runtime_state().nav.home_dock_page = 0;
  const int home_sub = latter_ui::compute_active_subpage_id();

  db.begin_frame(1, home_sub, sig_idle, false);
  LATTER_CHECK(db.is_full() && db.band_y0() == 0 && db.band_y1() == latter_ui::SCREEN_H - 1);

  latter_ui::mark_dirty_band(93, 168);
  db.begin_frame(1, home_sub, sig_idle, false);
  LATTER_CHECK(!db.is_full() && db.band_y0() == 92 && db.band_y1() == 169);

  LATTER_CHECK(!db.begin_frame(1, home_sub, sig_idle, false) && db.is_idle_skip());

  latter_ui::mark_dirty_band(93, 168);
  db.begin_frame(1, home_sub, sig_idle, true);
  LATTER_CHECK(db.is_full());

  latter_ui::mark_dirty_band(93, 168);
  latter_ui::mark_dirty_full();
  LATTER_CHECK(db.begin_frame(1, home_sub, sig_idle, false) && db.is_full());

  latter_ui::mark_dirty_band(93, 168);
  db.begin_frame(0, 0, sig_notif, false);
  LATTER_CHECK(db.is_full());

  db = latter_ui::DirtyBandTracker{};
  LATTER_CHECK(db.begin_frame(1, home_sub, sig_idle, false, 720, 85U, 174, false));
  latter_ui::frame_hits().add_centered_rect(
      latter_ui::SCREEN_CX, latter_ui::layout().dock_y, 200, 48,
      latter_ui::WidgetId::DOCK_SLOT_BASE, latter_ui::kHitTap, 0);
  LATTER_CHECK(!db.begin_frame(1, home_sub, sig_idle, false, 720, 85U, 174, false));
  LATTER_CHECK(db.is_idle_skip() && latter_ui::frame_hits().count == 1);
  LATTER_CHECK(db.begin_frame(1, home_sub, sig_idle, false, 721, 85U, 174, false));
  LATTER_CHECK(!db.is_full() && db.band_y0() == 0 && db.band_y1() == 175);

  latter_core::runtime_state().nav.home_subpage = latter_ui::HomeSubpage::ACTIVITY_OVERLAY;
  const int home_overlay_sub = latter_ui::compute_active_subpage_id();
  latter_core::runtime_state().nav.home_subpage = latter_ui::HomeSubpage::MAIN;
  LATTER_CHECK(db.begin_frame(1, home_overlay_sub, sig_idle, false, 721, 85U, 174, false));
  LATTER_CHECK(db.is_full());
  LATTER_CHECK(!db.begin_frame(1, home_overlay_sub, sig_idle, false, 721, 85U, 174, false));
  LATTER_CHECK(db.begin_frame(1, home_overlay_sub, sig_idle, false, 722, 85U, 174, false));
  LATTER_CHECK(db.is_full());

  db.begin_frame(1, home_sub, sig_idle, false);
  latter_ui::mark_dirty_band(92, 169);
  db.begin_frame(1, home_sub, sig_idle, false);
  auto &ht = latter_ui::frame_hits();
  const int cx = latter_ui::SCREEN_CX;
  const int dock_y = latter_ui::layout().dock_y;
  const int back_y = latter_ui::layout().back_y;
  ht.add_centered_rect(cx, 42, 180, 36, latter_ui::WidgetId::REMOTE_SLOT_PILL,
                       latter_ui::kHitTap, 0);
  ht.add_centered_rect(cx, 130, 200, 64, latter_ui::WidgetId::GAMES_HERO_CARD,
                       latter_ui::kHitTap, 0);
  ht.add_centered_rect(cx, 260, 240, 56, latter_ui::WidgetId::LIST_SLOT_BASE,
                       latter_ui::kHitTap, 0);
  ht.add_circle(cx - 40, dock_y, 24, latter_ui::WidgetId::DOCK_SLOT_BASE,
                latter_ui::kHitTap | latter_ui::kHitCircle, 0, 14);
  ht.add_centered_rect(cx, back_y, 120, 28, latter_ui::WidgetId::BACK_BUTTON,
                       latter_ui::kHitTap, 0);
  LATTER_CHECK(ht.count == 5);
  LATTER_CHECK(ht.hit_test(cx, 42, latter_ui::kHitTap)->widget_id == latter_ui::WidgetId::REMOTE_SLOT_PILL);
  LATTER_CHECK(ht.hit_test(cx, 130, latter_ui::kHitTap)->widget_id == latter_ui::WidgetId::GAMES_HERO_CARD);
  LATTER_CHECK(ht.hit_test(cx, 260, latter_ui::kHitTap)->widget_id == latter_ui::WidgetId::LIST_SLOT_BASE);
  LATTER_CHECK(ht.hit_test(cx, back_y, latter_ui::kHitTap)->widget_id == latter_ui::WidgetId::BACK_BUTTON);

  constexpr HostRgb kClearTint{22, 27, 36};
  constexpr HostRgb kReadableTint{16, 20, 28};
  constexpr HostRgb kWhiteText{255, 255, 255};
  constexpr HostRgb kMutedText{158, 158, 158};
  constexpr HostRgb kBackdrops[5] = {
      {6, 8, 12}, {34, 42, 56}, {92, 126, 168}, {156, 210, 252}, {250, 252, 255},
  };

  HostRgb ref_clear_tint{};
  int ref_clear_top = 0, ref_clear_bot = 0;
  host_resolve_glass_fill(false, HostRgb{}, HostRgb{}, kClearTint, kWhiteText,
                          HostGlassVariant::Clear, ref_clear_tint, ref_clear_top, ref_clear_bot);
  LATTER_CHECK(ref_clear_top == 116 && ref_clear_bot == 96);

  for (const auto &bd : kBackdrops) {
    for (HostRgb fg : {kWhiteText, kMutedText}) {
      for (HostGlassVariant var : {HostGlassVariant::Clear, HostGlassVariant::ReadableDark}) {
        const HostRgb base_tint = (var == HostGlassVariant::ReadableDark) ? kReadableTint : kClearTint;
        HostRgb eff_tint{};
        int a_top = 0, a_bot = 0;
        host_resolve_glass_fill(true, bd, bd, base_tint, fg, var, eff_tint, a_top, a_bot);
        if (var == HostGlassVariant::Clear) {
          LATTER_CHECK(a_top == 116 && a_bot == 96);
        } else {
          const float fg_lum = host_rel_lum(fg);
          LATTER_CHECK(host_contrast(fg_lum, host_rel_lum(host_mix_q8(bd, eff_tint, a_top))) >= 4.5f);
          LATTER_CHECK(host_contrast(fg_lum, host_rel_lum(host_mix_q8(bd, eff_tint, a_bot))) >= 4.5f);
        }
      }
    }
  }
}

void test_frame_cadence_and_typed_prefs() {
  using namespace latter_ui;
  using namespace latter_core;

  constexpr PersistedDevicePrefs kDefPrefs{};
  static_assert(std::is_trivially_copyable_v<PersistedDevicePrefs>);
  static_assert(kDefPrefs.wake_word_mode_enum() == WakeWordMode::DockedOnly);
  static_assert(kDefPrefs.screensaver_style_enum() == ScreensaverStyle::ClockFace);
  static_assert(kDefPrefs.auto_brightness_enum() == AutoBrightnessMode::SunSynchronized);
  static_assert(kDefPrefs.battery_screen_timeout_ms() == 30000U);
  static_assert(kDefPrefs.return_to_home_ms() == 30000U);
  static_assert(screensaver_frame_gap_for(true, true, false, false) == 38U);
  static_assert(screensaver_frame_gap_for(false, true, false, false) == 54U);
  static_assert(screensaver_frame_gap_for(true, false, false, false) == 94U);
  static_assert(screensaver_frame_gap_for(true, true, true, false) == 74U);
  static_assert(screensaver_frame_gap_for(true, true, false, true) == 120U);

  PersistedDevicePrefs corrupt = kDefPrefs;
  corrupt.battery_screen_timeout = 99U;
  corrupt.return_to_home_timeout = 99U;
  LATTER_CHECK(corrupt.battery_screen_timeout_ms() == 30000U && corrupt.return_to_home_ms() == 30000U);

  static_assert(interactive_frame_gap_for(true, true) == 36U);
  static_assert(interactive_frame_gap_for(false, true) == 54U);
  static_assert(va_frame_gap_for(true, false) == 34U);
  static_assert(va_frame_gap_for(true, true) == 38U);
  static_assert(va_frame_gap_for(false, false) == 54U);
  static_assert(va_frame_gap_for(false, true) == 94U);

  static_assert(ambient_frame_gap_for(true, true, false, false, false, false) == 34U);
  static_assert(ambient_frame_gap_for(true, true, true, false, false, false) == 54U);
  static_assert(ambient_frame_gap_for(true, false, false, false, false, false) == 42U);
  static_assert(ambient_frame_gap_for(true, false, true, false, false, false) == 64U);
  static_assert(ambient_frame_gap_for(false, false, false, false, false, false) == 42U);
  static_assert(ambient_frame_gap_for(false, false, false, false, false, true) == 52U);
  static_assert(ambient_frame_gap_for(false, false, true, false, false, true) == 74U);
  static_assert(ambient_frame_gap_for(true, true, false, false, true, false) == 120U);
  static_assert(ambient_frame_gap_for(false, false, false, true, false, false) == 120U);

  // S3 passive wake-word runs at 52 ms with >= 20 ms post-QSPI quiet window; speaker audio stays 74 ms / 32 ms.
  LATTER_CHECK(!ambient_step_ready(1050U, 1000U, 1020U, false, false, false, false, false, true));
  LATTER_CHECK(!ambient_step_ready(1056U, 1000U, 1040U, false, false, false, false, false, true));
  LATTER_CHECK(ambient_step_ready(1052U, 1000U, 1020U, false, false, false, false, false, true));
  LATTER_CHECK(!ambient_step_ready(1060U, 1000U, 1020U, false, false, true, false, false, true));
  LATTER_CHECK(ambient_step_ready(1080U, 1000U, 1020U, false, false, true, false, false, true));
  // P4 MIPI-DSI runs 34 ms idle (20 ms min post-idle > 16 ms ESPHome Phase-B loop interval);
  // P4 SPI runs 42 ms idle (20 ms min post-idle). Fast 14 ms frames still hit 34/42 ms, while
  // heavy 70 ms frames must wait >= 20 ms post-end so APIServer/VA/Sendspin never starve.
  static_assert(compute_weather_post_idle_ms(true, true, false, true, 0U) == 20U);
  static_assert(compute_weather_post_idle_ms(true, true, false, true, 14U) == 20U);
  static_assert(compute_weather_post_idle_ms(true, true, false, true, 72U) == 36U);
  static_assert(compute_weather_post_idle_ms(true, true, false, true, 120U) == 48U);
  static_assert(compute_weather_post_idle_ms(true, true, false, true, 600U) == 20U);
  static_assert(compute_weather_post_idle_ms(true, true, true, false, 14U) == 24U);
  static_assert(compute_weather_post_idle_ms(false, false, false, false, 14U) == 18U);
  static_assert(compute_weather_post_idle_ms(false, false, false, true, 14U) == 20U);
  static_assert(compute_weather_post_idle_ms(false, false, true, false, 14U) == 32U);
  LATTER_CHECK(!ambient_step_ready(1032U, 1000U, 1014U, false, true, false, false, false, true, true));
  LATTER_CHECK(ambient_step_ready(1034U, 1000U, 1014U, false, true, false, false, false, true, true));
  LATTER_CHECK(!ambient_step_ready(1084U, 1000U, 1070U, false, true, false, false, false, true, true));
  LATTER_CHECK(ambient_step_ready(1090U, 1000U, 1070U, false, true, false, false, false, true, true));
  LATTER_CHECK(!ambient_step_ready(1040U, 1000U, 1020U, false, true, false, false, false, true, false));
  LATTER_CHECK(ambient_step_ready(1042U, 1000U, 1020U, false, true, false, false, false, true, false));
  LATTER_CHECK(!ambient_step_ready(1084U, 1000U, 1070U, false, true, false, false, false, true, false));

  // Bench Checkpoint A regressions:
  // 1) Static Quick Actions overlay over Home Live Weather must NOT keep scheduling weather frames.
  // 2) Silent HA wake-word verification (rs.voice.wake_word_verifying) must pause underlying
  //    Home/Clock/Screensaver weather stepping so wake-word audio streams without frame stalls.
  {
    reset_runtime_state();
    reset_test_spies();
    auto &rs_qa = runtime_state();
    auto &prefs_qa = persisted_prefs();
    const auto saved_prefs = prefs_qa;
    prefs_qa.weather_background = true;
    rs_qa.hw_usb_connected = true;
    rs_qa.nav.display_power_state = 0;
    rs_qa.nav.gui_page = PageId::HOME;
    rs_qa.nav.home_subpage = HomeSubpage::MAIN;
    auto &ws_qa = weather_state();
    ws_qa.temperature = 58.0f;
    ws_qa.condition = "rainy";
    ws_qa.sun_state = "above_horizon";

    reset_ui_cadence();
    last_ambient_anim_ms() = 4000U;
    last_disp_update_ms() = 4000U;
    last_disp_update_end_ms() = 4060U;
    weather_step_due_ms_ref() = 0U;

    // Static Quick Actions open over rainy Home -> step_20ms & step_250ms stay completely quiet (0 fps).
    rs_qa.nav.open_quick_actions();
    const auto qa20 = step_ui_cadence_20ms(5000U, true, false, true, false, false, false, kHomeActivityRotateMs);
    LATTER_CHECK(!qa20.anim_driving_disp && !qa20.schedule_anim_full && !qa20.schedule_anim_band);
    ui_anim_poller_running() = false;
    const auto qa250 = step_ui_cadence_250ms(5000U, false, false, "", kHomeActivityRotateMs);
    LATTER_CHECK(!qa250.ensure_anim_poller && !qa250.schedule_disp_now && !qa250.schedule_band_now);
    rs_qa.nav.clear_quick_actions();

    // Wake-word verification active over rainy Home -> step_20ms, step_250ms, prepare_frame_plan,
    // and compute_post_frame_schedule all suppress ambient weather stepping.
    rs_qa.voice.wake_word_verifying = true;
    const auto ww20 = step_ui_cadence_20ms(5200U, true, false, false, true, false, false, kHomeActivityRotateMs);
    LATTER_CHECK(!ww20.anim_driving_disp && !ww20.schedule_anim_full && !ww20.schedule_anim_band);
    ui_anim_poller_running() = false;
    const auto ww250 = step_ui_cadence_250ms(5200U, false, true, "", kHomeActivityRotateMs);
    LATTER_CHECK(!ww250.ensure_anim_poller && !ww250.schedule_disp_now);

    UiFrameContext ctx_ww{};
    ctx_ww.now_ms = 5200U;
    ctx_ww.home_weather_bg = true;
    ctx_ww.weather_sim_opt = "live";
    FrameRenderPlan plan_ww{};
    LATTER_CHECK(prepare_frame_plan(ctx_ww, plan_ww));
    LATTER_CHECK(!plan_ww.weather_sky_stepping);
    const auto sched_ww = compute_post_frame_schedule(ctx_ww, plan_ww);
    LATTER_CHECK(!sched_ww.weather_full && !sched_ww.weather_band && !sched_ww.anim_full);

    // Screensaver Live Weather also pauses during wake-word verification.
    FrameRenderPlan plan_ss_ww{};
    plan_ss_ww.takeover_sig = (1U << 3);
    plan_ss_ww.takeover_st.screensaver_style_opt = "rain_on_glass";
    rs_qa.nav.display_power_state = 1;
    const auto sched_ss_ww = compute_post_frame_schedule(ctx_ww, plan_ss_ww);
    LATTER_CHECK(!sched_ss_ww.weather_full && !sched_ss_ww.anim_full);
    const auto ss20_ww = step_ui_cadence_screensaver_20ms(5250U, false, false);
    LATTER_CHECK(!ss20_ww.schedule_anim_full);

    prefs_qa = saved_prefs;
    reset_runtime_state();
  }

  // Clock -> Live Weather (ActiveApp & Screensaver) routes through post-frame weather_full scheduling.
  {
    reset_runtime_state();
    auto &rs_clk = runtime_state();
    auto &prefs_clk = persisted_prefs();
    const auto saved_prefs = prefs_clk;
    prefs_clk.clock_face = static_cast<uint8_t>(ClockFaceStyle::LiveWeather);
    prefs_clk.screensaver_style = 0U;        // "Clock Face"
    prefs_clk.screensaver_clock_face = 0U;   // "Match Clock Face"
    rs_clk.hw_usb_connected = true;
    rs_clk.nav.gui_page = PageId::CLOCK;
    rs_clk.nav.display_power_state = 0;

    auto &ws_clk = weather_state();
    ws_clk.temperature = 62.0f;
    ws_clk.sun_state = "above_horizon";
    UiFrameContext ctx_clk{};
    ctx_clk.now_ms = 5000U;
    ctx_clk.weather_sim_opt = "live";
    FrameRenderPlan plan_clk{};

    ws_clk.condition = "cloudy";
    const auto sched_calm = compute_post_frame_schedule(ctx_clk, plan_clk);
    LATTER_CHECK(!sched_calm.anim_full && sched_calm.weather_full &&
                 sched_calm.weather_gap_ms == kCalmSkyFrameGapMs);

    ws_clk.condition = "rainy";
    const auto sched_fast = compute_post_frame_schedule(ctx_clk, plan_clk);
    LATTER_CHECK(!sched_fast.anim_full && sched_fast.weather_full &&
                 sched_fast.weather_gap_ms == min_ambient_frame_gap_ms(false, false, false, false));

    FrameRenderPlan plan_ss{};
    plan_ss.takeover_sig = (1U << 3);
    plan_ss.takeover_st.screensaver_style_opt = "clock_face";
    rs_clk.nav.display_power_state = 1;
    const auto sched_ss_fast = compute_post_frame_schedule(ctx_clk, plan_ss);
    LATTER_CHECK(!sched_ss_fast.anim_full && sched_ss_fast.weather_full &&
                 sched_ss_fast.weather_gap_ms ==
                     screensaver_frame_gap_for(LATTER_CHIP_P4 != 0, true, false, false));

    ws_clk.condition = "cloudy";
    const auto sched_ss_calm = compute_post_frame_schedule(ctx_clk, plan_ss);
    LATTER_CHECK(!sched_ss_calm.anim_full && sched_ss_calm.weather_full &&
                 sched_ss_calm.weather_gap_ms == kCalmSkyFrameGapMs);

    // Non-Clock animated screensavers route through post-frame weather_full pacing; Photo Frame stays static.
    plan_ss.takeover_st.screensaver_style_opt = "rain_on_glass";
    const auto sched_ss_rain = compute_post_frame_schedule(ctx_clk, plan_ss);
    LATTER_CHECK(!sched_ss_rain.anim_full && sched_ss_rain.weather_full &&
                 sched_ss_rain.record_ambient_ms &&
                 sched_ss_rain.weather_gap_ms ==
                     screensaver_frame_gap_for(LATTER_CHIP_P4 != 0, true, false, false));

    plan_ss.takeover_st.screensaver_style_opt = "aurora";
    const auto sched_ss_aurora = compute_post_frame_schedule(ctx_clk, plan_ss);
    LATTER_CHECK(!sched_ss_aurora.anim_full && sched_ss_aurora.weather_full &&
                 sched_ss_aurora.weather_gap_ms ==
                     screensaver_frame_gap_for(LATTER_CHIP_P4 != 0, true, false, false));

    plan_ss.takeover_st.screensaver_style_opt = "photo_frame";
    const auto sched_ss_photo = compute_post_frame_schedule(ctx_clk, plan_ss);
    LATTER_CHECK(!sched_ss_photo.anim_full && !sched_ss_photo.weather_full);

    prefs_clk = saved_prefs;
    reset_runtime_state();
  }

  // VA transition holdoff -> frame schedule -> 2-tick poller shutdown via unified ui_compositor cadence
  {
    reset_runtime_state();
    reset_ui_cadence();
    auto &rs_va = runtime_state();
    rs_va.nav.display_power_state = 0;
    rs_va.voice.active = true;
    rs_va.voice.tts_received = true;
    last_disp_update_ms() = 0U;
    auto act20 = step_ui_cadence_20ms(2000U, true, false, false, true, false, false, 8000U);
    LATTER_CHECK(act20.va_transition_holdoff && !act20.schedule_anim_full);
    act20 = step_ui_cadence_20ms(2100U, true, false, false, true, false, false, 8000U);
    LATTER_CHECK(!act20.va_transition_holdoff && act20.schedule_anim_full);
    rs_va.voice.active = false;
    rs_va.voice.tts_received = false;
    LATTER_CHECK(!step_ui_cadence_20ms(2120U, false, false, false, false, false, false, 8000U).stop_anim_poller);
    LATTER_CHECK(step_ui_cadence_20ms(2140U, false, false, false, false, false, false, 8000U).stop_anim_poller);
    reset_runtime_state();
  }

  // Wallpaper fetch trigger via step_ui_cadence_250ms on display wake (1 -> 0)
  {
    reset_runtime_state();
    reset_ui_cadence();
    auto &rs_wp = runtime_state();
    rs_wp.nav.gui_page = PageId::HOME;
    rs_wp.nav.home_subpage = HomeSubpage::MAIN;
    area_ctx_state().wallpaper_url = "http://10.0.0.1/api/latter/wallpaper/test";
    rs_wp.music.loaded_wallpaper_url.clear();
    rs_wp.nav.display_power_state = 1;
    (void)step_ui_cadence_250ms(7750U, false, false, "", 8000U);
    rs_wp.nav.display_power_state = 0;
    const auto act250 = step_ui_cadence_250ms(8000U, false, false, "", 8000U);
    LATTER_CHECK(act250.fetch_wallpaper);
    reset_runtime_state();
  }

  // Horizontal edge-bounce wakes step_250ms animation poller cleanly on pages with horiz bounce.
  {
    reset_runtime_state();
    ui_anim_poller_running() = false;
    reset_ui_cadence();
    auto &rs_b = runtime_state();
    rs_b.nav.gui_page = PageId::AREA;
    rs_b.nav.home_subpage = HomeSubpage::MAIN;
    rs_b.nav.display_power_state = 0;
    edge_bounce().trigger(GestureAxisLock::Horizontal, 1, PageId::AREA, 20000U);
    LATTER_CHECK(any_page_horiz_bounce_active(PageId::AREA, HomeSubpage::MAIN, 20030U));
    const auto b_act = step_ui_cadence_250ms(20030U, false, false, "", 8000U);
    LATTER_CHECK(b_act.ensure_anim_poller);
    edge_bounce() = EdgeBounceState{};
  }

  // Calendar idle frame signature distinguishes distinct feedback_text values and clears at 2400 ms.
  {
    reset_runtime_state();
    auto &rs_c = runtime_state();
    rs_c.nav.gui_page = PageId::CALENDAR;
    HostSurfaceFixture fx_c{};
    fx_c.ctx.now_ms = 10000U;
    rs_c.cal.feedback_text.clear();
    const uint32_t sig_none = compute_idle_state_signature(fx_c.ctx);
    rs_c.cal.feedback_text = "Event Saved";
    rs_c.cal.feedback_ms = 10000U;
    fx_c.ctx.now_ms = 11000U;
    const uint32_t sig_saved = compute_idle_state_signature(fx_c.ctx);
    rs_c.cal.feedback_text = "Deleted";
    const uint32_t sig_del = compute_idle_state_signature(fx_c.ctx);
    LATTER_CHECK(sig_saved != sig_none && sig_del != sig_saved);
    fx_c.ctx.now_ms = 12450U;  // >= 2400 ms expiry
    LATTER_CHECK(compute_idle_state_signature(fx_c.ctx) == sig_none);
  }
}

void test_custom_icon_tiers_and_d051() {
  using namespace latter_ui;
  using namespace latter_core;

  static_assert(dock_icon_r_for(24) == 13);
  static_assert(dock_icon_r_for(27) == 15);
  static_assert(dock_icon_r_for(40) == 22);

  const auto &base = layout();
  const int ir = dock_icon_r_for(base.dock_r);
  const float fill = static_cast<float>(2 * ir + 1) / static_cast<float>(2 * base.dock_r + 1);
  LATTER_CHECK(fill >= 0.52f && fill <= 0.59f);

  TouchGestureState g{};
  g.begin(233, 233, 1000U, PageId::REMOTE, 70);
  g.arm_long_press(WidgetId::REMOTE_DPAD_OK, 0);
  LATTER_CHECK(!g.should_fire_long_press(1479U) && g.should_fire_long_press(1480U));
  g.mark_long_press_fired();
  LATTER_CHECK(g.long_press_fired && !g.long_press_armed && g.tap_cancelled);

  const RemoteDpadGeom pk = compute_remote_dpad_geom(466, 466, true);
  LATTER_CHECK(pk.cx == 233 && pk.cy < 233);
  LATTER_CHECK(pk.cy + pk.r_out + pk.outer_pad <= pk.mode_bar_top);
  LATTER_CHECK(resolve_remote_dpad_widget(pk.cx, pk.cy, pk) == WidgetId::NONE);
  LATTER_CHECK(resolve_remote_dpad_widget(pk.cx, pk.cy - (pk.r_in + 4), pk) == WidgetId::REMOTE_DPAD_UP);
  LATTER_CHECK(resolve_remote_dpad_widget(pk.cx - (pk.r_in / 2), pk.cy + pk.arr_mid, pk) == WidgetId::REMOTE_DPAD_DOWN);
  LATTER_CHECK(resolve_remote_dpad_widget(pk.cx - pk.arr_mid, pk.cy + (pk.r_in / 2), pk) == WidgetId::REMOTE_DPAD_LEFT);
  LATTER_CHECK(resolve_remote_dpad_widget(pk.cx + pk.r_out, pk.cy - (pk.r_in / 3), pk) == WidgetId::REMOTE_DPAD_RIGHT);
  LATTER_CHECK(resolve_remote_dpad_widget(pk.cx, pk.cy + pk.r_out + pk.outer_pad + 2, pk) == WidgetId::NONE);
}

void test_gui_standardization_d070() {
  using namespace latter_ui;
  using namespace latter_core;

  for (const auto &b : kAllNinePanels) {
    const auto ly = compute_panel_layout(b.w, b.h, b.round, b.wearable, b.ppi, b.corner_r, b.view_scale_pct, b.stationary);
    int mode_xs[kMaxDockSlots] = {};
    compute_mode_bar_slot_xs(ly.dock_slot_count, b.w, b.round, mode_xs, b.h, b.ppi, b.corner_r, b.view_scale_pct, b.stationary);
    const auto cam_g = compute_camera_grid_geom(b.w, b.h, b.round, b.wearable, b.ppi, b.corner_r, b.view_scale_pct, b.stationary);
    LATTER_CHECK(cam_g.mode_bar_cy == ly.app_dock_y && cam_g.mode_bar_r == ly.dock_r);
    LATTER_CHECK(cam_g.frame.x0 == 0 && cam_g.frame.w == b.w);
    LATTER_CHECK(cam_g.frame.y0 >= 0 && cam_g.frame.y1() < (ly.app_dock_y - ly.dock_r));
    LATTER_CHECK(cam_g.tiles[0].w * 100 >= cam_g.tiles[0].h * 124);  // D-116: >= 1.24:1 everywhere
    if (b.round) {
      LATTER_CHECK(cam_g.tiles[0].w * 100 >= cam_g.tiles[0].h * 160);  // Near-16:9 equator band above dock
    } else if (b.w < b.h) {
      LATTER_CHECK(cam_g.tiles[0].w * 100 >= cam_g.tiles[0].h * 130 && cam_g.frame.y0 > 0);  // 4:3 centered
    } else {
      LATTER_CHECK(cam_g.frame.y0 == 0);  // Desk, Mobile, Wide/Wall/Tablet flush top
    }
    if (!b.round && (b.w % 16 == 0) && cam_g.frame.h >= 128) {
      LATTER_CHECK((cam_g.frame.h % 16) == 0);  // D-123: 16-px MCU height match for 1:1 grid blit
    }
    for (int i = 1; i < ly.dock_slot_count; ++i) LATTER_CHECK(mode_xs[i - 1] < mode_xs[i]);
    LATTER_CHECK(radius_card_for() > radius_key_for());
    const int stack_w = compute_uniform_stack_w_for(
        ly.slot5_y(0), ly.slot5_y(4), ly.slot5_h, b.w - 20, b.w, b.h, b.round, b.wearable, 14,
        ly.corner_r, ly.scale_milli);
    LATTER_CHECK(stack_w <= dp_px_for(460, ly.scale_milli));
  }

  for (std::string_view slug : {
           "mdi:pin", "mdi:music", "mdi:speaker-multiple", "mdi:home", "mdi:shield-home",
           "mdi:bullhorn", "mdi:thermostat", "mdi:lock", "mdi:garage", "mdi:robot-vacuum",
           "mdi:cctv", "mdi:view-grid", "mdi:video", "mdi:view-carousel", "mdi:cog",
           "mdi:sofa", "mdi:lightbulb", "mdi:remote-tv", "mdi:weather-partly-cloudy",
           "mdi:clock", "mdi:calendar", "mdi:controller", "mdi:play-pause", "mdi:menu",
           "mdi:arrow-left", "mdi:power", "mdi:volume-high", "mdi:volume-off",
           "mdi:volume-plus", "mdi:volume-minus", "mdi:volume-mute"}) {
    LATTER_CHECK(has_mdi_icon(slug));
  }

  std::string raw_phrases;
  {
    JsonWriter jw(raw_phrases);
    jw.begin_array();
    for (int i = 1; i <= 36; ++i) {
      jw.val_str("  Phrase " + std::to_string(i) + "  ");
    }
    jw.end_array();
  }
  std::vector<std::string> phrases;
  LATTER_CHECK(parse_broadcast_phrases(raw_phrases, phrases) == 32);

  DeviceRuntimeState brs{};
  start_broadcast_dictation(1000U, brs);
  LATTER_CHECK(broadcast_dictation_active(brs));
  LATTER_CHECK(finish_broadcast_dictation("  dinner is ready  ", 2000U, brs));
  LATTER_CHECK(!broadcast_dictation_active(brs) && brs.intercom.broadcast_message == "Dinner is ready");
}

void test_photo_frame_screensaver_day_night_sky_d067() {
  using namespace latter_ui;
  using namespace latter_core;

  static_assert(screensaver_allowed_for_power(0U, true, false));
  static_assert(!screensaver_allowed_for_power(0U, false, false));
  static_assert(screensaver_allowed_for_power(1U, false, false));
  static_assert(!screensaver_allowed_for_power(2U, true, true));

  LATTER_CHECK(std::fabs(resolve_screensaver_brightness(1.00f, true) - 0.70f) < 1e-4f);
  LATTER_CHECK(std::fabs(resolve_screensaver_brightness(1.00f, false) - 0.45f) < 1e-4f);

  {
    reset_runtime_state();
    reset_ui_cadence();
    const auto saved_ss = persisted_prefs().screensaver_style;
    runtime_state().nav.display_power_state = 1;
    persisted_prefs().screensaver_style = static_cast<uint8_t>(ScreensaverStyle::PhotoFrame);
    const auto pf_act = step_ui_cadence_screensaver_20ms(5000U, false, false);
    persisted_prefs().screensaver_style = saved_ss;
    reset_runtime_state();
    LATTER_CHECK(!pf_act.schedule_anim_full && pf_act.sync_disp_poller && !pf_act.sync_disp_poller_val);
  }

  static_assert(is_day_night_sky_wallpaper_url("latter://day_night_sky"));
  static_assert(!is_day_night_sky_wallpaper_url("http://ha.local/api/latter/wallpaper/1"));
  static_assert(!has_known_day_night_phase("", false, -1));
  static_assert(has_known_day_night_phase("", true, 22));
  static_assert(has_known_day_night_phase("below_horizon", false, -1));
  static_assert(resolve_day_night_sky_is_night("below_horizon", true, 12));
  static_assert(!resolve_day_night_sky_is_night("above_horizon", true, 23));
  static_assert(resolve_day_night_sky_is_night("", true, 22));
  static_assert(!resolve_day_night_sky_is_night("", true, 12));

  const uint32_t kSsSig = (1U << 3);
  const std::string url = "http://ha.local/api/latter/wallpaper/p1?mode=screensaver";
  LATTER_CHECK(is_photo_frame_initial_load_pending(kSsSig, "photo_frame", url, false, false, 10000U, 12499U));
  LATTER_CHECK(!is_photo_frame_initial_load_pending(kSsSig, "photo_frame", url, true, false, 10000U, 10150U));
  LATTER_CHECK(can_reuse_wallpaper_for_photo_frame(url, url, true));
}

bool is_valid_utf8_str(const std::string &s) noexcept {
  size_t i = 0;
  const size_t n = s.size();
  while (i < n) {
    const unsigned char b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80U) {
      ++i;
      continue;
    }
    size_t len = 0;
    uint32_t cp = 0;
    if ((b0 & 0xE0U) == 0xC0U && i + 1 < n) {
      const unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
      if ((b1 & 0xC0U) != 0x80U) return false;
      cp = (static_cast<uint32_t>(b0 & 0x1FU) << 6) | static_cast<uint32_t>(b1 & 0x3FU);
      if (cp < 0x80U) return false;
      len = 2;
    } else if ((b0 & 0xF0U) == 0xE0U && i + 2 < n) {
      const unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
      const unsigned char b2 = static_cast<unsigned char>(s[i + 2]);
      if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U) return false;
      cp = (static_cast<uint32_t>(b0 & 0x0FU) << 12) |
           (static_cast<uint32_t>(b1 & 0x3FU) << 6) |
           static_cast<uint32_t>(b2 & 0x3FU);
      if (cp < 0x800U || (cp >= 0xD800U && cp <= 0xDFFFU)) return false;
      len = 3;
    } else if ((b0 & 0xF8U) == 0xF0U && i + 3 < n) {
      const unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
      const unsigned char b2 = static_cast<unsigned char>(s[i + 2]);
      const unsigned char b3 = static_cast<unsigned char>(s[i + 3]);
      if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U || (b3 & 0xC0U) != 0x80U) return false;
      cp = (static_cast<uint32_t>(b0 & 0x07U) << 18) |
           (static_cast<uint32_t>(b1 & 0x3FU) << 12) |
           (static_cast<uint32_t>(b2 & 0x3FU) << 6) |
           static_cast<uint32_t>(b3 & 0x3FU);
      if (cp < 0x10000U || cp > 0x10FFFFU) return false;
      len = 4;
    } else {
      return false;
    }
    i += len;
  }
  return true;
}

void test_landscape_geoms_psram_budget_and_utf8_probing() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Landscape panel layout & Remote D-Pad bounds (800x480, 1024x600, 1280x800, 800x400)
  struct LandscapeCase {
    int w;
    int h;
    int ppi;
  };
  static constexpr LandscapeCase kLandscapes[] = {
      {800, 480, 187},
      {1024, 600, 170},
      {1280, 800, 149},
      {800, 400, 170},
  };
  for (const auto &lc : kLandscapes) {
    const auto ly = compute_panel_layout(lc.w, lc.h, false, false, lc.ppi, 0, 0, true);
    const auto sf = SafeFrame::for_spec(UiDisplaySpec{lc.w, lc.h, lc.ppi, false, 0, 0, true});
    LATTER_CHECK(ly.dock_y + ly.dock_r < ly.dock_pips_y);
    LATTER_CHECK(ly.list_card_w <= sf.max_content_w(460));
    int xs[kMaxDockSlots] = {};
    compute_mode_bar_slot_xs(ly.dock_slot_count, lc.w, false, xs, lc.h, lc.ppi, 0, 0, true);
    LATTER_CHECK(xs[0] - ly.dock_r >= 0);
    LATTER_CHECK(xs[ly.dock_slot_count - 1] + ly.dock_r < lc.w);
    LATTER_CHECK((xs[1] - xs[0]) > 2 * ly.dock_r);

    const auto dp = compute_remote_dpad_geom(lc.w, lc.h, false, lc.ppi, 0, 0, true);
    LATTER_CHECK(dp.cy - dp.r_out - dp.outer_pad > 0);
    LATTER_CHECK(dp.cy + dp.r_out + dp.outer_pad < lc.h);
    LATTER_CHECK(dp.r_out > dp.r_in && dp.r_in >= 36);

    // Tablet landscape Activity Card internals & hit rects use dp_px (zero text crush on 1024x600 / 1280x800).
    const UiDisplaySpec lc_spec{lc.w, lc.h, lc.ppi, false, 0, resolve_view_scale_pct_for(lc.w, lc.h, lc.ppi, false, 0, true), true};
    const SafeFrame lc_sf = SafeFrame::for_spec(lc_spec);
    const AutoFontSizes lc_fonts = compute_auto_font_sizes(lc_spec);
    const HomeActivityMetrics ham = compute_home_activity_metrics(
        lc_spec, ly.home_weather_y, ly.dock_y - ly.dock_r, lc_fonts.small, lc_fonts.date);
    const int act_card_w = ham.card_w;
    const int act_card_h = ham.row2_h;
    const int act_col_w = dp_px_for(56, ly.scale_milli);
    const int drop_col_w = dp_px_for(52, ly.scale_milli);
    const int card_left = lc.w / 2 - act_card_w / 2;
    const int card_right = card_left + act_card_w;
    const int txt_x = card_left + dp_px_for(48, ly.scale_milli);
    const int div1_x = card_right - drop_col_w - act_col_w;
    const int max_txt = div1_x - txt_x - dp_px_for(8, ly.scale_milli);
    LATTER_CHECK(max_txt >= 160);
    FrameHitTable act_ht{};
    const int act_cy = ly.dock_y - ly.dock_r - ham.dock_gap - act_card_h / 2;
    register_home_activity_hit_regions(act_ht, lc.w / 2, act_cy, act_card_w, act_card_h,
                                       true, true, 0, 1, act_col_w, drop_col_w);
    const HitRegion *hr_row = act_ht.hit_test(txt_x + 4, act_cy - act_card_h / 4, kHitTap);
    const HitRegion *hr_act = act_ht.hit_test(card_right - drop_col_w - act_col_w / 2, act_cy - act_card_h / 4, kHitTap);
    const HitRegion *hr_exp = act_ht.hit_test(card_right - drop_col_w / 2, act_cy, kHitTap);
    LATTER_CHECK(hr_row != nullptr && hr_row->widget_id == WidgetId::HOME_ACT_ROW_0);
    LATTER_CHECK(hr_act != nullptr && hr_act->widget_id == WidgetId::HOME_ACT_ACTION_0);
    LATTER_CHECK(hr_exp != nullptr && hr_exp->widget_id == WidgetId::HOME_ACT_EXPAND);
    LATTER_CHECK(hr_row->x1 + 1 == div1_x && hr_act->x0 == div1_x && hr_act->x1 + 1 == card_right - drop_col_w);

    // Camera Single 4-pill & 2-pill action rows stay proportional and non-overlapping on 1024x600 / 1280x800.
    const int cam_h = std::max(38, dp_px_for(40, ly.scale_milli));
    const int cam_y = (ly.app_dock_y - ly.dock_r - dp_px_for(3, ly.scale_milli)) - dp_px_for(14, ly.scale_milli) - cam_h / 2;
    HomeHubPillGeom cam_geoms[4]{};
    const int n4 = compute_action_pill_row(
        4, cam_y, cam_h, std::min(lc_sf.max_content_w(), dp_px_for(376, ly.scale_milli)),
        dp_px_for(104, ly.scale_milli), dp_px_for(8, ly.scale_milli),
        lc.w, lc.h, false, false, lc.ppi, cam_geoms, dp_px_for(12, ly.scale_milli), 0, ly.scale_milli);
    LATTER_CHECK(n4 == 4);
    for (int i = 0; i < 4; ++i) {
      LATTER_CHECK(cam_geoms[i].w >= 72);
      LATTER_CHECK(cam_geoms[i].hit_h >= mm_to_px_for(7.0f, lc.ppi));
      if (i > 0) {
        LATTER_CHECK(cam_geoms[i - 1].cx + cam_geoms[i - 1].w / 2 < cam_geoms[i].cx - cam_geoms[i].w / 2);
      }
    }
    const int row_span = (cam_geoms[3].cx + cam_geoms[3].w / 2) - (cam_geoms[0].cx - cam_geoms[0].w / 2);
    LATTER_CHECK(row_span <= lc_sf.max_content_w());
  }

  // Isotropic toggle_switch aspect ratio across all active geometries.
  {
    const int sw_h = std::max(18, dp_px(22));
    const int sw_w = (sw_h * 40 + 11) / 22;
    const float aspect = static_cast<float>(sw_w) / static_cast<float>(sw_h);
    LATTER_CHECK(aspect >= 1.70f && aspect <= 1.95f);
  }

  // 2. Byte-budgeted PSRAM cache sizing (ArtCanvasCache & SkyBaseCache)
  static_assert(compute_art_cache_slot_budget(720, 720, 32, 6) == 6);
  static_assert(compute_art_cache_slot_budget(1024, 600, 32, 6) == 5);
  static_assert(compute_art_cache_slot_budget(1280, 800, 32, 6) == 3);
  static_assert(compute_art_cache_slot_budget(1280, 800, 16, 6) == 1);
  static_assert(compute_art_cache_slot_budget(466, 466, 8, 3) == 2);
  static_assert(compute_art_cache_slot_budget(480, 480, 8, 3) == 2);
  static_assert(compute_art_cache_slot_budget(800, 480, 8, 3) == 1);
  static_assert(compute_art_cache_slot_budget(1280, 800, 8, 3) == 0);
  static_assert(compute_art_cache_slot_budget(466, 466, 4, 3) == 1);
  static_assert(sky_base_cache_allowed(720, 720, 32));
  static_assert(sky_base_cache_allowed(1024, 600, 32));
  static_assert(sky_base_cache_allowed(1280, 800, 32));
  static_assert(sky_base_cache_allowed(800, 480, 8));
  static_assert(!sky_base_cache_allowed(1280, 800, 8));

  // 3. UTF-8 glyph probing via font.find_glyph() + multibyte pixel-width truncation (no 32-byte cliff)
  static int s_probe_font_tag = 42;
  UiFontView probe_font{};
  probe_font.handle = &s_probe_font_tag;
  probe_font.height = 20;
  probe_font.baseline = 16;
  probe_font.bpp = 1;
  probe_font.measure_fn = +[](const void *, const char *s, int *w, int *xo, int *bs, int *h) {
    int cps = 0;
    if (s != nullptr) {
      for (const unsigned char *p = reinterpret_cast<const unsigned char *>(s); *p != 0; ++p) {
        if ((*p & 0xC0U) != 0x80U) ++cps;
      }
    }
    if (w != nullptr) *w = cps * 10;
    if (xo != nullptr) *xo = 0;
    if (bs != nullptr) *bs = 16;
    if (h != nullptr) *h = 20;
  };
  probe_font.find_glyph_fn = +[](const void *, uint32_t cp, UiGlyphData &out_g) -> bool {
    // Allow printable ASCII + Cyrillic 'Ж' (0x0416), Greek 'Ω' (0x03A9), CJK '音' (0x97F3),
    // and 4-byte emoji '🎵' (0x1F3B5); explicitly reject '€' (0x20AC) and '漢' (0x6F22).
    const bool ok = (cp >= 0x20U && cp <= 0x7EU) ||
                    cp == 0x0416U || cp == 0x03A9U || cp == 0x97F3U || cp == 0x1F3B5U;
    if (!ok) return false;
    out_g.advance = 10;
    out_g.width = 8;
    out_g.height = 14;
    return true;
  };

  const std::string mixed = "Hi \xD0\x96\xCE\xA9\xE9\x9F\xB3\xF0\x9F\x8E\xB5\xE2\x82\xAC\xE6\xBC\xA2!";
  const std::string clean = sanitize_utf8_for_font(mixed, probe_font);
  LATTER_CHECK(clean == "Hi \xD0\x96\xCE\xA9\xE9\x9F\xB3\xF0\x9F\x8E\xB5!");
  LATTER_CHECK(is_valid_utf8_str(clean));

  // Missing curly quotes / dashes / ellipsis fall back cleanly to ASCII when absent from font.
  const std::string punct = "A\xE2\x80\x98" "B\xE2\x80\x99\xE2\x80\x94" "C\xE2\x80\xA6";
  LATTER_CHECK(sanitize_utf8_for_font(punct, probe_font) == "A'B'-C...");

  // Verify no 32-byte truncation cliff on long ASCII titles with wide max_w.
  const std::string long_ascii(64, 'A');
  const std::string fit_wide = fit_text_to_width_font(long_ascii, 500, probe_font);
  LATTER_CHECK(fit_wide.size() == 50U);  // 48 'A's + ".." = 500 px exactly!
  LATTER_CHECK(fit_wide.substr(fit_wide.size() - 2U) == "..");

  // Verify multibyte UTF-8 truncation at every width produces valid UTF-8 and fits max_w.
  std::string long_utf8;
  for (int k = 0; k < 8; ++k) {
    long_utf8 += "\xD0\x96\xCE\xA9\xE9\x9F\xB3\xF0\x9F\x8E\xB5";
  }
  for (int mw = 20; mw <= 280; mw += 15) {
    const std::string fitted = fit_text_to_width_font(long_utf8, mw, probe_font);
    LATTER_CHECK(is_valid_utf8_str(fitted));
    int tw = 0, xo = 0, bs = 0, th = 0;
    probe_font.measure(fitted.c_str(), &tw, &xo, &bs, &th);
    LATTER_CHECK(tw <= mw);
    LATTER_CHECK(fitted.size() >= 2U && fitted.substr(fitted.size() - 2U) == "..");
  }
}

void test_p4_dma_blit_calm_sky_and_dock_clip() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Calm vs fast weather motion classification
  for (const char *calm : {"sunny", "clear-day", "clear", "partlycloudy", "cloudy", "overcast", "fog", "mist", "haze"}) {
    LATTER_CHECK(evaluate_sky_has_motion("live", calm, "above_horizon", 10000U));
    LATTER_CHECK(!evaluate_sky_has_fast_motion("live", calm, "above_horizon", 10000U));
  }
  for (const char *calm_night : {"cloudy", "overcast", "fog", "mist", "haze"}) {
    LATTER_CHECK(evaluate_sky_has_motion("live", calm_night, "below_horizon", 10000U));
    LATTER_CHECK(!evaluate_sky_has_fast_motion("live", calm_night, "below_horizon", 10000U));
  }
  for (const char *fast : {"rainy", "pouring", "drizzle", "snowy", "sleet", "hail", "lightning", "thunderstorm", "windy"}) {
    LATTER_CHECK(evaluate_sky_has_motion("live", fast, "above_horizon", 10000U));
    LATTER_CHECK(evaluate_sky_has_fast_motion("live", fast, "above_horizon", 10000U));
  }
  LATTER_CHECK(evaluate_sky_has_motion("live", "partlycloudy", "below_horizon", 10000U));
  LATTER_CHECK(evaluate_sky_has_fast_motion("live", "partlycloudy", "below_horizon", 10000U) ==
               evaluate_sky_has_fast_motion("live", "clear-night", "below_horizon", 10000U));
  LATTER_CHECK(evaluate_sky_has_fast_motion("live", "clear-night", "below_horizon", 10000U) ==
               evaluate_sky_has_motion("live", "clear-night", "below_horizon", 10000U));

  // 1b. Canonical astronomical sun.sun phase reconciliation (stale weather provider polling lag guard)
  LATTER_CHECK(resolve_weather_is_night("sunny", "below_horizon"));
  LATTER_CHECK(!resolve_weather_is_night("clear-night", "above_horizon"));
  LATTER_CHECK(resolve_weather_is_night("clear-night", ""));
  LATTER_CHECK(!resolve_weather_is_night("sunny", "unknown"));
  LATTER_CHECK(format_weather_title("sunny", true) == "Clear Night");
  LATTER_CHECK(format_weather_title("clear-day", true) == "Clear Night");
  LATTER_CHECK(format_weather_title("mostlysunny", true) == "Mostly Clear");
  LATTER_CHECK(format_weather_title("partlysunny", true) == "Partly Cloudy");
  LATTER_CHECK(format_weather_title("clear-night", false) == "Sunny");
  LATTER_CHECK(format_weather_title("sunny", false) == "Sunny");
  LATTER_CHECK(format_weather_title("rainy", true) == "Rainy");
  LATTER_CHECK(weather_condition_shows_celestial("clear-night", false));
  LATTER_CHECK(weather_condition_shows_celestial("sunny", true));
  LATTER_CHECK(evaluate_sky_has_motion("live", "clear-night", "above_horizon", 10000U));
  LATTER_CHECK(!evaluate_sky_has_fast_motion("live", "clear-night", "above_horizon", 10000U));
  {
    HostSurfaceFixture fx_night{};
    const bool prev_usb = runtime_state().hw_usb_connected;
    runtime_state().hw_usb_connected = true;
    constexpr uint32_t kMeteorT0 = 500000U;
    render_weather_motion_wallpaper(fx_night.surf, SCREEN_CX, SCREEN_CY, kMeteorT0,
                                    "partlycloudy", true, 0.5, SCREEN_CX, SCREEN_CY / 2, 0.0f, 0.0f, true);
    render_weather_motion_wallpaper(fx_night.surf, SCREEN_CX, SCREEN_CY, kMeteorT0 + 180U,
                                    "partlycloudy", true, 0.5, SCREEN_CX, SCREEN_CY / 2, 0.0f, 0.0f, true);
    LATTER_CHECK(evaluate_sky_has_fast_motion("live", "partlycloudy", "below_horizon", kMeteorT0 + 1400U));
    LATTER_CHECK(evaluate_sky_has_motion("live", "partlycloudy", "below_horizon", kMeteorT0 + 4000U));
    LATTER_CHECK(!evaluate_sky_has_fast_motion("live", "partlycloudy", "below_horizon", kMeteorT0 + 4000U));
    runtime_state().hw_usb_connected = prev_usb;
    evict_registered_psram_caches();
  }

  // 2. Calm-sky cadence (120 ms) + Home dock band clipping vs fast full-screen weather
  const int dock_y0 = dock_dirty_band_y0();
  const int calm_y1 = calm_home_sky_band_y1(dock_y0);
  LATTER_CHECK(calm_y1 > 0 && calm_y1 < dock_y0 && (calm_y1 & 1) == 1);
  // Calm upper-sky cloud/ray region stays strictly inside [0, calm_y1] across all compiled geometries.
  const float wy_s = static_cast<float>(SCREEN_H) / 466.0f;
  const int max_calm_sky_y = (SCREEN_H * 45) / 100;
  LATTER_CHECK(max_calm_sky_y <= calm_y1);

  int exp_y0 = -1, exp_y1 = -1;
  calm_home_sky_band(dock_y0, 0, false, false, SCREEN_H, exp_y0, exp_y1);
  const int cy_haze = (118 * SCREEN_H + 233) / 466;
  const int hh_haze = std::max(5, (8 * SCREEN_H) / 466);
  LATTER_CHECK(exp_y0 == 0 && (exp_y1 & 1) == 1 && exp_y0 < exp_y1 && exp_y1 <= calm_y1);
  LATTER_CHECK(exp_y0 <= (cy_haze - hh_haze - 4) && exp_y1 >= (cy_haze + hh_haze + 4));

  {
    reset_runtime_state();
    reset_ui_cadence();
    auto &rs_sky = runtime_state();
    const auto saved_prefs = persisted_prefs();
    persisted_prefs().weather_background = true;
    rs_sky.hw_usb_connected = true;
    rs_sky.nav.display_power_state = 0;
    rs_sky.nav.gui_page = PageId::HOME;
    rs_sky.nav.home_subpage = HomeSubpage::MAIN;
    weather_state().condition = "partlycloudy";
    weather_state().sun_state = "above_horizon";
    weather_state().temperature = 68.0f;
    weather_sim_dirty() = false;
    last_ambient_anim_ms() = 1000U;
    last_disp_update_end_ms() = 1020U;
    weather_step_due_ms_ref() = 0U;
    // Prime initial sky_enabled transition at t=1000 ms
    (void)step_ui_cadence_20ms(1000U, true, false, false, false, false, false, 8000U);
    last_ambient_anim_ms() = 1000U;
    last_disp_update_end_ms() = 1020U;

    // Before kCalmSkyFrameGapMs (120 ms): calm sky stays warm without triggering an early frame.
    const auto calm_early = step_ui_cadence_20ms(1100U, true, false, false, false, false, false, 8000U);
    LATTER_CHECK(calm_early.anim_driving_disp);
    LATTER_CHECK(!calm_early.schedule_anim_band && !calm_early.schedule_anim_full);

    // At >= kCalmSkyFrameGapMs: calm non-fog Home sky schedules upper-sky band [0, exp_y1] strictly above Dock.
    const auto calm_due = step_ui_cadence_20ms(
        1000U + kCalmSkyFrameGapMs, true, false, false, false, false, false, 8000U);
    LATTER_CHECK(calm_due.record_ambient_ms);
    LATTER_CHECK(calm_due.schedule_anim_band && !calm_due.schedule_anim_full);
    LATTER_CHECK(calm_due.band_y0 == exp_y0 && calm_due.band_y1 == exp_y1);

    persisted_prefs() = saved_prefs;
    reset_runtime_state();
  }

  // Calm non-fog Home sky caps its animated band above a static Activity Card, while fog/no-card use calm_y1.
  for (const char *fog_c : {"fog", "mist", "haze"}) {
    LATTER_CHECK(evaluate_sky_is_fog("live", fog_c, "above_horizon"));
  }
  for (const char *non_fog_c : {"sunny", "clear-day", "partlycloudy", "cloudy", "overcast"}) {
    LATTER_CHECK(!evaluate_sky_is_fog("live", non_fog_c, "above_horizon"));
  }
  {
    const auto &ly_c = layout();
    const int act_y0 = ly_c.home_activity_cy_for_rows(24, 1) - ly_c.home_activity_h_for_rows(1) / 2 - 2;
    const int haze1_max = static_cast<int>(118.0f * wy_s) + std::max(5, static_cast<int>(8.0f * wy_s)) + 6;
    const int capped_y1 = calm_home_sky_band_y1(dock_y0, act_y0, true, false, SCREEN_H);
    LATTER_CHECK(capped_y1 < act_y0 && capped_y1 >= haze1_max && (capped_y1 & 1) == 1);
    LATTER_CHECK(calm_home_sky_band_y1(dock_y0, act_y0, true, true, SCREEN_H) == calm_y1);
    LATTER_CHECK(calm_home_sky_band_y1(dock_y0, act_y0, false, false, SCREEN_H) == calm_y1);

    int act_calm_y0 = -1, act_calm_y1 = -1;
    calm_home_sky_band(dock_y0, act_y0, true, false, SCREEN_H, act_calm_y0, act_calm_y1);
    LATTER_CHECK(act_calm_y0 == exp_y0 && act_calm_y1 <= capped_y1 && act_calm_y1 < act_y0);
  }

  // Sky cache 2-slot P4 budget + Home Main running timer/stopwatch dirty band
  static_assert(compute_sky_cache_slot_budget(720, 720, 32) == 2);
  static_assert(compute_sky_cache_slot_budget(1024, 600, 32) == 2);
  static_assert(compute_sky_cache_slot_budget(1280, 800, 32) == 1);
  static_assert(compute_sky_cache_slot_budget(466, 466, 8) == 1);
  {
    HostSurfaceFixture fx{};
    reset_runtime_state();
    auto &rs = runtime_state();
    rs.nav.gui_page = PageId::HOME;
    rs.nav.home_subpage = HomeSubpage::MAIN;
    fx.ctx.now_ms = 5000U;
    const uint32_t sig_idle = compute_idle_state_signature(fx.ctx);

    rs.timers.slots[0].running = true;
    rs.timers.slots[0].remaining_sec = 45;
    LATTER_CHECK(compute_idle_state_signature(fx.ctx) != sig_idle);

    // Render Home Main once so home_activity_band() is populated, then advance timer by 1s.
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::HOME, 0, 0U, true);
    frame_hits().clear();
    render_home_page(fx.surf, fx.ctx);
    int act_y0 = 0, act_y1 = 0;
    LATTER_CHECK(home_activity_band(act_y0, act_y1));

    int exp_act_y0 = 0, exp_act_y1 = 0;
    DirtyBandTracker::align_band(act_y0, act_y1, SCREEN_H, exp_act_y0, exp_act_y1);
    dirty_band().has_pending_band = false;
    dirty_band().force_full = false;
    LATTER_CHECK(!compute_live_sec_active(fx.ctx));
    rs.timers.slots[0].remaining_sec = 44;
    dirty_band().has_pending_band = false;
    LATTER_CHECK(!compute_live_sec_active(fx.ctx));
    LATTER_CHECK(dirty_band().has_pending_band && dirty_band().pending_y0 == exp_act_y0 && dirty_band().pending_y1 == exp_act_y1);

    rs.timers.slots[0].running = false;
    rs.stopwatch.running = true;
    rs.stopwatch.start_time_ms = 5000U;
    fx.ctx.now_ms = 6000U;
    LATTER_CHECK(compute_idle_state_signature(fx.ctx) != sig_idle);
    LATTER_CHECK(!compute_live_sec_active(fx.ctx));

    rs.nav.home_subpage = HomeSubpage::ACTIVITY_OVERLAY;
    LATTER_CHECK(compute_live_sec_active(fx.ctx));
    rs.nav.home_subpage = HomeSubpage::MAIN;
    rs.stopwatch.running = false;
    LATTER_CHECK(!compute_live_sec_active(fx.ctx));
  }

  // Weather app page with calm sky still renders full frame (no Home Dock),
  // and its scheduled post-render cadence gap uses kCalmSkyFrameGapMs (120 ms) instead of 60-74 ms.
  LATTER_CHECK(weather_sky_frame_gap_ms(74U, false) == kCalmSkyFrameGapMs);
  LATTER_CHECK(weather_sky_frame_gap_ms(300U, false) == 300U);
  LATTER_CHECK(weather_sky_frame_gap_ms(74U, true) == 74U);
  {
    reset_runtime_state();
    reset_ui_cadence();
    const auto saved_prefs = persisted_prefs();
    persisted_prefs().weather_background = true;
    persisted_prefs().weather_app_background = true;
    auto &rs_wx = runtime_state();
    rs_wx.hw_usb_connected = true;
    rs_wx.nav.display_power_state = 0;
    rs_wx.nav.gui_page = PageId::WEATHER;
    weather_state().condition = "partlycloudy";
    weather_state().sun_state = "above_horizon";
    weather_state().temperature = 68.0f;
    weather_sim_dirty() = false;
    last_ambient_anim_ms() = 1000U;
    last_disp_update_end_ms() = 1020U;
    weather_step_due_ms_ref() = 0U;
    (void)step_ui_cadence_20ms(1000U, true, false, false, false, false, false, 8000U);
    last_ambient_anim_ms() = 1000U;
    last_disp_update_end_ms() = 1020U;
    const auto wx_app_due = step_ui_cadence_20ms(
        1000U + kCalmSkyFrameGapMs, true, false, false, false, false, false, 8000U);
    LATTER_CHECK(wx_app_due.schedule_anim_full && !wx_app_due.schedule_anim_band);

    // Fast weather on Home (rain/snow/storm/wind) renders full frame at standard ~60 ms cadence.
    rs_wx.nav.gui_page = PageId::HOME;
    rs_wx.nav.home_subpage = HomeSubpage::MAIN;
    weather_state().condition = "rainy";
    weather_sim_dirty() = true;
    (void)step_ui_cadence_20ms(1000U, true, false, false, false, false, false, 8000U);
    last_ambient_anim_ms() = 1000U;
    last_disp_update_end_ms() = 1020U;
    weather_step_due_ms_ref() = 0U;
    const auto fast_due = step_ui_cadence_20ms(1080U, true, false, false, false, false, false, 8000U);
    LATTER_CHECK(fast_due.schedule_anim_full && !fast_due.schedule_anim_band);
    persisted_prefs() = saved_prefs;
    reset_runtime_state();
  }

  // 3. Band-clipped Home render skips Dock pixel drawing while keeping Dock hit targets live.
  {
    HostSurfaceFixture fx{};
    constexpr uint16_t kSentinel = 0xA55AU;
    fx.fill(kSentinel);
    reset_runtime_state();
    auto &rs = runtime_state();
    rs.nav.gui_page = PageId::HOME;
    rs.nav.home_subpage = HomeSubpage::MAIN;
    auto &ws = weather_state();
    ws.temperature = 68.0f;
    ws.condition = "sunny";
    ws.sun_state = "above_horizon";
    fx.ctx.home_weather_bg = true;
    fx.ctx.weather_sim_opt = "live";

    frame_hits().clear();
    set_clip_y_band(0, calm_y1);
    render_home_page(fx.surf, fx.ctx);
    reset_clip_y_band();

    // Every pixel in the untouched Dock band [dock_y0, SCREEN_H - 1] remains sentinel-intact.
    for (int y = dock_y0; y < SCREEN_H; ++y) {
      const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
      for (int x = 0; x < SCREEN_W; ++x) {
        LATTER_CHECK(fx.pixels[row + static_cast<size_t>(x)] == kSentinel);
      }
    }
    // Dock slot hit regions were still registered despite skipping Dock pixel rendering!
    bool found_dock_slot = false;
    for (uint8_t i = 0; i < frame_hits().count; ++i) {
      if (frame_hits().regions[i].widget_id == WidgetId::DOCK_SLOT_BASE) {
        found_dock_slot = true;
        break;
      }
    }
    LATTER_CHECK(found_dock_slot);
  }

  // 4. blit_psram_band_fast pixel-exact band copy with phase-matched PSRAM buffer
  {
    const size_t px_count = static_cast<size_t>(SCREEN_W) * static_cast<size_t>(SCREEN_H);
    const size_t bytes = px_count * sizeof(uint16_t);
    auto *dst = static_cast<uint16_t *>(ui_psram_aligned_calloc(px_count, sizeof(uint16_t)));
    PsramPhaseBuf src_buf = ui_psram_phase_alloc(bytes, dst, false);
    LATTER_CHECK(src_buf.px != nullptr && dst != nullptr);
    for (size_t i = 0; i < px_count; ++i) {
      src_buf.px[i] = static_cast<uint16_t>((i * 257U + 13U) & 0xFFFFU);
      dst[i] = 0x5AA5U;
    }
    ui_psram_cache_writeback(src_buf.px, bytes);
    const int y_lo = 11;
    const int y_hi = SCREEN_H - 19;
    blit_psram_band_fast(dst, src_buf.px, y_lo, y_hi);
    for (int y = 0; y < SCREEN_H; ++y) {
      const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
      const bool in_band = (y >= y_lo && y <= y_hi);
      for (int x = 0; x < SCREEN_W; ++x) {
        const size_t idx = row + static_cast<size_t>(x);
        LATTER_CHECK(dst[idx] == (in_band ? src_buf.px[idx] : 0x5AA5U));
      }
    }
    // Clean-source fast path skips redundant src cache writeback while producing bit-identical pixels
    std::fill_n(dst, px_count, uint16_t{0x5AA5U});
    blit_psram_band_fast(dst, src_buf.px, y_lo, y_hi, true);
    for (int y = 0; y < SCREEN_H; ++y) {
      const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
      const bool in_band = (y >= y_lo && y <= y_hi);
      for (int x = 0; x < SCREEN_W; ++x) {
        const size_t idx = row + static_cast<size_t>(x);
        LATTER_CHECK(dst[idx] == (in_band ? src_buf.px[idx] : 0x5AA5U));
      }
    }
    ui_psram_phase_free(src_buf);
    LATTER_CHECK(src_buf.px == nullptr && src_buf.raw == nullptr);
#if LATTER_FB_PPA
    // TLSF-offset framebuffer (+16 B, non-cache-line aligned) still hits hardware PPA Blend
    // when source is phase-matched, and mismatched-phase calls fall back without poisoning PPA.
    {
      auto *raw_dst = static_cast<uint16_t *>(ui_psram_aligned_calloc(px_count + 32U, sizeof(uint16_t)));
      LATTER_CHECK(raw_dst != nullptr);
      uint16_t *unaligned_fb = raw_dst + 8;  // +16 B offset
      PsramPhaseBuf phased_src = ui_psram_phase_alloc(bytes, unaligned_fb, false);
      LATTER_CHECK(phased_src.px != nullptr);
      for (size_t i = 0; i < px_count; ++i) {
        phased_src.px[i] = static_cast<uint16_t>((i * 131U + 29U) & 0xFFFFU);
        unaligned_fb[i] = 0x3C3CU;
      }
      ppa_host_mock_reset();
      blit_psram_band_fast(unaligned_fb, phased_src.px, 0, SCREEN_H - 1, true);
      LATTER_CHECK(ppa_host_mock_stats().blend_calls > 0U);
      for (size_t i = 0; i < px_count; ++i) {
        LATTER_CHECK(unaligned_fb[i] == phased_src.px[i]);
      }

      // Mismatched phase source (raw_dst & 63 == 0 vs unaligned_fb & 63 == 16) falls back to memcpy
      // without disabling PPA for the subsequent phase-matched call.
      auto *mismatched_src = static_cast<uint16_t *>(ui_psram_aligned_calloc(px_count, sizeof(uint16_t)));
      LATTER_CHECK(mismatched_src != nullptr);
      for (size_t i = 0; i < px_count; ++i) mismatched_src[i] = static_cast<uint16_t>((i * 37U + 7U) & 0xFFFFU);
      ppa_host_mock_reset();
      blit_psram_band_fast(unaligned_fb, mismatched_src, 0, SCREEN_H - 1, true);
      LATTER_CHECK(ppa_host_mock_stats().blend_calls == 0U);
      for (size_t i = 0; i < px_count; ++i) {
        LATTER_CHECK(unaligned_fb[i] == mismatched_src[i]);
      }

      ppa_host_mock_reset();
      blit_psram_band_fast(unaligned_fb, phased_src.px, 0, SCREEN_H - 1, true);
      LATTER_CHECK(ppa_host_mock_stats().blend_calls > 0U);
      for (size_t i = 0; i < px_count; ++i) {
        LATTER_CHECK(unaligned_fb[i] == phased_src.px[i]);
      }

      ui_psram_free(mismatched_src);
      ui_psram_phase_free(phased_src);
      ui_psram_free(raw_dst);
    }
#endif
    uint8_t row_alpha[SCREEN_H]{};
    LATTER_CHECK(!ppa_blend_row_dim_rgb565(nullptr, nullptr, SCREEN_W, SCREEN_H, row_alpha, 1U));
    LATTER_CHECK(!ppa_blend_row_dim_rgb565(dst, dst, SCREEN_W, SCREEN_H, nullptr, 1U));
    LATTER_CHECK(!ppa_blend_row_dim_rgb565(dst, dst, SCREEN_W, SCREEN_H, row_alpha, 1U));
    ui_psram_free(dst);
  }

  // 5. Round/rect frame_base() memset fast path + half-scale album art edge widening regression test
  {
    HostSurfaceFixture fx{};
    constexpr uint16_t kSentinel = 0xA55AU;
    fx.fill(kSentinel);
    dirty_band().mark_full();
    dirty_band().begin_frame(4, 0, 0U, true);
    frame_base_begin();
    LATTER_CHECK(frame_base(fx.surf, UiColor{0, 0, 0}));
    // Center pixel and inner visible chord are cleared to pure black across all geometries.
    LATTER_CHECK(fx.pixels[static_cast<size_t>(SCREEN_CY) * SCREEN_W + static_cast<size_t>(SCREEN_CX)] == 0U);
#if LATTER_ROUND_DISPLAY
    // Hidden outer corner outside circular bezel is intentionally skipped on round panels.
    LATTER_CHECK(fx.pixels[0] == kSentinel);
#else
    LATTER_CHECK(fx.pixels[0] == 0U);
#endif

    // Half-scale album art (exact 2x upscale): verify upper-half round chord left/right edges
    // never show stale pixels when repeated source rows widen across consecutive scanlines.
    const int half_w = std::max(16, SCREEN_W / 2);
    const int half_h = std::max(16, SCREEN_H / 2);
    const uint16_t src_fill = encode_hw_rgb565(UiColor{200, 120, 64});
    std::vector<uint16_t> half_art(static_cast<size_t>(half_w) * static_cast<size_t>(half_h), src_fill);
    fx.fill(0U);
    dirty_band().mark_full();
    dirty_band().begin_frame(2, 0, 0U, true);
    frame_base_begin();
    art_canvas_drop_all();
    LATTER_CHECK(render_album_art_canvas_view(
        fx.surf, ArtImageView{half_art.data(), half_w, half_h}, SCREEN_CX,
        /*is_standard=*/false, /*is_letterbox=*/false, /*apply_scrim=*/false,
        /*show_metadata=*/false, /*dim_level=*/0));
    // Check both edges of upper-half scanlines where a circular chord widens between consecutive rows.
    for (int y = SCREEN_H / 8; y < SCREEN_H / 2; ++y) {
      const int hw = LATTER_ROUND_DISPLAY ? circle_half_span(y, 0) : (SCREEN_W / 2 - 1);
      const int lx = std::max(0, SCREEN_CX - hw);
      const int rx = std::min(SCREEN_W - 1, SCREEN_CX + hw);
      const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
      LATTER_CHECK(fx.pixels[row + static_cast<size_t>(lx)] != 0U);
      LATTER_CHECK(fx.pixels[row + static_cast<size_t>(rx)] != 0U);
    }
    art_canvas_drop_all();
  }

  // 6. Weather Moon subpage renders shaded lunar disc cleanly without integer division or limb sqrt regressions
  {
    HostSurfaceFixture fx{};
    fx.fill(0U);
    reset_runtime_state();
    auto &rs = runtime_state();
    rs.nav.gui_page = PageId::WEATHER;
    rs.nav.sky_weather_subpage = 3;
    auto &ws = weather_state();
    ws.temperature = 62.0f;
    ws.condition = "clear-night";
    ws.sun_state = "below_horizon";
    ws.moon_phase = "full_moon";
    persisted_prefs().weather_app_background = false;
    dirty_band().mark_full();
    dirty_band().begin_frame(5, 3, 0U, true);
    frame_base_begin();
    frame_base(fx.surf, UiColor{0, 0, 0});
    render_weather_page(fx.surf, fx.ctx);
    // Count illuminated lunar disc pixels in the upper-middle region where the moon disc sits.
    int lit_px = 0;
    for (int y = SCREEN_H / 8; y < (SCREEN_H * 3) / 4; ++y) {
      const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
      for (int x = SCREEN_CX - SCREEN_W / 4; x <= SCREEN_CX + SCREEN_W / 4; ++x) {
        if (fx.pixels[row + static_cast<size_t>(x)] != 0U) ++lit_px;
      }
    }
    LATTER_CHECK(lit_px > 4000);
    // Re-rendering after Music-style PSRAM eviction keeps the cached lunar disc intact and pixel-identical.
    const std::vector<uint16_t> first_moon_fb = fx.pixels;
    evict_registered_psram_caches();
    fx.fill(0U);
    dirty_band().mark_full();
    dirty_band().begin_frame(5, 3, 1U, true);
    frame_base_begin();
    frame_base(fx.surf, UiColor{0, 0, 0});
    render_weather_page(fx.surf, fx.ctx);
    LATTER_CHECK(fx.pixels == first_moon_fb);
    sky_base_cache_drop();
  }

  // 7. blend_psram_vertical_wash_fast & glass SWAR bit-exact Q8 parity across all 4 endian modes
  {
    const size_t px_count = static_cast<size_t>(SCREEN_W) * static_cast<size_t>(SCREEN_H);
    const int saved_endian = active_frame_endian_mode();
    static constexpr uint8_t kRefBayer4[4][4] = {
        {  0, 128,  32, 160},
        {192,  64, 224,  96},
        { 48, 176,  16, 144},
        {240, 112, 208,  80},
    };
    for (int mode : {1, 2, 3, 4}) {
      active_frame_endian_mode() = mode;
      const uint16_t bg_hw = encode_hw_rgb565(UiColor{16, 32, 48});
      const uint16_t sentinel = 0x5AA5U;
      std::vector<uint16_t> src(px_count, bg_hw);
      // Seed extreme RGB565 corner values in the first active row to verify zero SWAR channel carry.
      const int y_lo = 12;
      const int y_hi = SCREEN_H - 13;
      const int inset = LATTER_ROUND_DISPLAY ? 5 : 0;
      const uint16_t kExtremes[8] = {0x0000U, 0xFFFFU, 0xF800U, 0x07E0U, 0x001FU, 0xF81FU, 0x07FFU, 0xFFE0U};
      for (int dy = 0; dy < 4; ++dy) {
        const size_t y_row = static_cast<size_t>(y_lo + 4 + dy) * static_cast<size_t>(SCREEN_W);
        for (int x = 0; x < SCREEN_W; ++x) {
          src[y_row + static_cast<size_t>(x)] = encode_hw_rgb565_raw(kExtremes[(x + dy) & 7]);
        }
      }
      std::vector<uint16_t> dst_fused(px_count, sentinel);
      std::vector<uint16_t> dst_inplace(px_count, sentinel);

      blend_psram_vertical_wash_fast(dst_fused.data(), src.data(), y_lo, y_hi,
                                     190U, 220U, 255U, 78, 152, inset, SCREEN_CX);
      // Verify untouched bands outside [y_lo, y_hi] remain sentinel-intact.
      for (int y = 0; y < y_lo; ++y) {
        LATTER_CHECK(dst_fused[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(SCREEN_CX)] == sentinel);
      }
      for (int y = y_hi + 1; y < SCREEN_H; ++y) {
        LATTER_CHECK(dst_fused[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(SCREEN_CX)] == sentinel);
      }

      // Exercise PSRAM cache eviction + retryable LUT reallocation between fused and in-place passes.
      evict_registered_psram_caches();

      // Verify fused src->dst matches copy-then-inplace pixel-for-pixel across the active band.
      for (int y = y_lo; y <= y_hi; ++y) {
        const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
        std::memcpy(dst_inplace.data() + row, src.data() + row, static_cast<size_t>(SCREEN_W) * sizeof(uint16_t));
      }
      blend_psram_vertical_wash_fast(dst_inplace.data(), dst_inplace.data(), y_lo, y_hi,
                                     190U, 220U, 255U, 78, 152, inset, SCREEN_CX);
      const int span_h = std::max(1, SCREEN_H - 1 - 2 * inset);
      const int check_y0 = y_lo + 4;
      const int check_y1 = y_lo + 7;
      const int sr5 = 190 >> 3, sg6 = 220 >> 2, sb5 = 255 >> 3;
      for (int y = y_lo; y <= y_hi; ++y) {
        const size_t row = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W);
        const int hw = LATTER_ROUND_DISPLAY ? circle_half_span(y, inset) : (SCREEN_W / 2 - 1);
        if (hw > 0) {
          const int lx = std::max(0, SCREEN_CX - hw);
          const int rx = std::min(SCREEN_W - 1, SCREEN_CX + hw);
          const int falloff_q8 = 256 - (((y - inset) * 152) / span_h);
          const int row_a = (78 * std::clamp(falloff_q8, 0, 256)) >> 8;
          const int row_inv = 256 - row_a;
          for (int x = lx; x <= rx; ++x) {
            LATTER_CHECK(dst_fused[row + static_cast<size_t>(x)] == dst_inplace[row + static_cast<size_t>(x)]);
            if (y >= check_y0 && y <= check_y1) {
              const uint16_t p = decode_hw_rgb565_raw(src[row + static_cast<size_t>(x)]);
              const int dr = (p >> 11) & 0x1F, dg = (p >> 5) & 0x3F, db = p & 0x1F;
              const int d = kRefBayer4[y & 3][x & 3];
              const uint16_t ref_raw = static_cast<uint16_t>((((sr5 * row_a + dr * row_inv + d) >> 8) << 11) |
                                                             (((sg6 * row_a + dg * row_inv + d) >> 8) << 5) |
                                                             ((sb5 * row_a + db * row_inv + d) >> 8));
              LATTER_CHECK(dst_fused[row + static_cast<size_t>(x)] == encode_hw_rgb565_raw(ref_raw));
            }
          }
        }
      }

      // Verify top of wash is strictly brighter than bottom (vertical falloff) and brighter than unwashed sky.
      const uint16_t top_px = decode_hw_rgb565_raw(
          dst_fused[static_cast<size_t>(y_lo + 8) * SCREEN_W + static_cast<size_t>(SCREEN_CX)]);
      const uint16_t bot_px = decode_hw_rgb565_raw(
          dst_fused[static_cast<size_t>(y_hi - 4) * SCREEN_W + static_cast<size_t>(SCREEN_CX)]);
      const uint16_t raw_bg = decode_hw_rgb565_raw(bg_hw);
      LATTER_CHECK((top_px & 0x1FU) > (bot_px & 0x1FU));
      LATTER_CHECK((bot_px & 0x1FU) > (raw_bg & 0x1FU));
    }
    active_frame_endian_mode() = saved_endian;
  }
}

void test_optical_text_centering_and_bezel_safety() {
  using namespace latter_ui;

  // Regression guard for B1 (double-x_off right shift): construct a synthetic glyph font with
  // positive left side-bearing (offset_x = 8 on '1') and verify CENTER_HORIZONTAL places rendered
  // ink symmetrically around cx (within +/-1 px) without adding offset_x twice.
  static constexpr uint8_t kSolidGlyph[16] = {
      0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
      0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
  };
  UiFontView font{};
  font.handle = static_cast<const void *>(kSolidGlyph);
  font.height = 16;
  font.baseline = 14;
  font.bpp = 1U;
  font.find_glyph_fn = +[](const void *raw, uint32_t cp, UiGlyphData &out) -> bool {
    if (cp < 32U || cp > 126U) return false;
    out.data = static_cast<const uint8_t *>(raw);
    out.width = 8;
    out.height = 16;
    out.offset_x = (cp == '1') ? 8 : 1;
    out.offset_y = 0;
    out.advance = 18;
    return true;
  };
  font.measure_fn = +[](const void *, const char *str, int *ow, int *oxo, int *obs, int *oh) {
    int n = 0;
    int first_xo = 0;
    int last_right = 0;
    for (const char *p = str; p != nullptr && *p != '\0'; ++p, ++n) {
      const int xo = (*p == '1') ? 8 : 1;
      if (n == 0) first_xo = xo;
      last_right = n * 18 + xo + 8;
    }
    if (ow != nullptr) *ow = (n > 0) ? (last_right - first_xo) : 0;
    if (oxo != nullptr) *oxo = first_xo;
    if (obs != nullptr) *obs = 14;
    if (oh != nullptr) *oh = 16;
  };

  const int cx = SCREEN_CX;
  const int cy = SCREEN_H / 2;
  int pen_x = 0, pen_y = 0, ink_x0 = 0, ink_w = 0, ink_h = 0;
  compute_text_pen_origin(cx, cy, "12:00", font, TextAlign::CENTER,
                          &pen_x, &pen_y, &ink_x0, &ink_w, &ink_h);
  LATTER_CHECK(ink_x0 == 8 && ink_w == 73 && ink_h == 16);

  // Measure actual rendered ink leftmost and rightmost columns on a clean RGB565 surface.
  HostSurfaceFixture fx{};
  fx.fill(0U);
  fast_print(fx.surf, cx, cy, font, UiColor(255, 255, 255), TextAlign::CENTER, "12:00");
  int min_x = SCREEN_W;
  int max_x = -1;
  for (int y = 0; y < SCREEN_H; ++y) {
    for (int x = 0; x < SCREEN_W; ++x) {
      if (fx.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)] != 0U) {
        if (x < min_x) min_x = x;
        if (x > max_x) max_x = x;
      }
    }
  }
  LATTER_CHECK(min_x < max_x);
  const int ink_mid = (min_x + max_x) / 2;
  LATTER_CHECK(std::abs(ink_mid - cx) <= 1);
  LATTER_CHECK((max_x - min_x + 1) == ink_w);

  // Also verify TOP_LEFT get_text_bounds preserves ink box x1 = x + offset_x and w = ink_w.
  int bx1 = 0, by1 = 0, bw = 0, bh = 0;
  compute_text_bounds(20, 30, "12:00", font, TextAlign::TOP_LEFT, &bx1, &by1, &bw, &bh);
  LATTER_CHECK(bx1 == 28 && bw == ink_w);
}

void test_clean_sheet_scaling_9geom() {
  using namespace latter_ui;

  // Verify exact calibrated s_ui, auto-derived 7-font ramp, dock_r, and 1-vs-2-line Home Activity Card
  // across all 5 flagship panels + 4 future panel classes (zero drift with latter_core/__init__.py).
  struct ExpectedPanel {
    int idx;
    int s_ui;
    int f_micro;
    int f_small;
    int f_btn;
    int f_date;
    int f_chrono;
    int f_time;
    int f_amb_date;
    int f_amb_time;
    int f_home_w;
    int dock_r;
    int act_rows;
    SizeClass size_class;
  };
  static constexpr ExpectedPanel kExpected[5] = {
      {0,  900, 13, 19, 22, 27, 34,  80, 31,  92, 30, 25, 2, SizeClass::Compact},  // 320x480
      {1, 1184, 21, 25, 29, 32, 44,  78, 43, 118, 38, 30, 1, SizeClass::Compact},  // 410x502
      {2, 1000, 18, 21, 25, 28, 38,  76, 41, 111, 33, 29, 1, SizeClass::Regular},  // 466x466R
      {3, 1177, 21, 25, 29, 33, 45,  89, 48, 132, 39, 35, 1, SizeClass::Regular},  // 480x480
      {4, 1385, 19, 29, 35, 43, 53, 135, 61, 198, 51, 46, 2, SizeClass::Regular},  // 720x720
  };
  for (const auto &e : kExpected) {
    const auto &p = kAllNinePanels[e.idx];
    const UiDisplaySpec spec{p.w, p.h, p.ppi, p.round, p.corner_r, p.view_scale_pct, p.stationary};
    const int s = compute_ui_scale_milli(spec.ppi, spec.view_scale_pct, spec.is_stationary);
    const auto af = compute_auto_font_sizes(spec);
    const auto dm = compute_dock_metrics(spec);
    const auto ly = compute_panel_layout(p.w, p.h, p.round, p.wearable, p.ppi, p.corner_r, p.view_scale_pct, p.stationary);
    const auto act = compute_home_activity_metrics(spec, ly.home_weather_y, ly.dock_y - ly.dock_r, af.small, af.home_weather);
    LATTER_CHECK(s == e.s_ui);
    LATTER_CHECK(af.micro == e.f_micro && af.small == e.f_small && af.btn_bold == e.f_btn);
    LATTER_CHECK(af.date == e.f_date && af.chrono == e.f_chrono && af.games == e.f_chrono && af.time == e.f_time);
    LATTER_CHECK(af.ambient_date == e.f_amb_date && af.ambient_time == e.f_amb_time && af.home_weather == e.f_home_w);
    // Ambient Clock full-canvas typography clears curved bezels (including +-3 px micro-orbit drift).
    {
      const int amb_t_hh = (af.ambient_time * 37) / 100;
      const int amb_d_cap = (af.ambient_date * 38) / 100;
      const int amb_d_desc = (af.ambient_date * 52) / 100;
      const int amb_gap = std::max(dp_px_for(22, s), (p.h * 55) / 1000);
      const int amb_blk_h = 2 * amb_t_hh + amb_gap + amb_d_cap + amb_d_desc;
      const int amb_ty = ((p.h - amb_blk_h) / 2) + amb_t_hh;
      const int amb_dy = amb_ty + amb_t_hh + amb_gap + amb_d_cap;
      const int t_span = std::min(safe_span_for(amb_ty - amb_t_hh - 3, p.w, p.h, p.round, p.wearable, 10, p.corner_r),
                                  safe_span_for(amb_ty + amb_t_hh + 3, p.w, p.h, p.round, p.wearable, 10, p.corner_r)) - 6;
      const int d_span = std::min(safe_span_for(amb_dy - amb_d_cap - 3, p.w, p.h, p.round, p.wearable, 10, p.corner_r),
                                  safe_span_for(amb_dy + amb_d_desc + 3, p.w, p.h, p.round, p.wearable, 10, p.corner_r)) - 6;
      LATTER_CHECK((af.ambient_time * 252) / 100 + 24 <= t_span);
      LATTER_CHECK((af.ambient_date * 68) / 10 + 48 <= d_span);
    }
    LATTER_CHECK(dm.dock_r == e.dock_r);
    LATTER_CHECK(act.max_rows == e.act_rows);
    LATTER_CHECK(ly.size_class == e.size_class);
    // Dynamic dock slot count: Desk (720x720) fits 5 icons at identical radius/spacing; compact/mobile/round fit 4.
    if (e.idx == 4) {
      LATTER_CHECK(dm.slot_count == 5 && ly.dock_slot_count == 5);
    } else {
      LATTER_CHECK(dm.slot_count == 4 && ly.dock_slot_count == 4);
    }
    LATTER_CHECK(dm.slot_xs[0] - dm.dock_r >= 0 && dm.slot_xs[dm.slot_count - 1] + dm.dock_r < p.w);
    // Comfortable viewport-solved list density & airy gaps:
    // Stationary Desk uses bold >= 7 mm arm's-length rows (5 mode-bar / 6 full-height);
    // Handheld Remote keeps 6 / 7; Pocket/Mobile/Wrist keep 4 / 5 with generous gaps.
    if (e.idx == 4) {
      LATTER_CHECK(ly.peer_list_rows == 5 && ly.list_rows == 6);
      LATTER_CHECK(ly.list_h >= 74 && (ly.peer_list_stride - ly.list_h) >= 20);
      LATTER_CHECK(ly.slot5_h == ly.list_h);
    } else if (e.idx == 0) {
      LATTER_CHECK(ly.peer_list_rows == 6 && ly.list_rows == 7);
    } else {
      LATTER_CHECK(ly.peer_list_rows == 4 && ly.list_rows == 5);
    }
    // Pocket peer-list row 0 aligns cleanly under header with airy spacing (zero clumping, matches Speakers).
    if (e.idx == 2) {
      LATTER_CHECK(ly.list_h >= 47 && (ly.peer_list_stride - ly.list_h) >= 15);
      LATTER_CHECK(ly.peer_list_row_y(0) - ly.list_h / 2 <= ly.hdr_y + 48);
    }
    // Universal dock spacing parity: every flagship converges to >= 40% diameter gap.
    const int gap_px = dm.slot_stride - 2 * dm.dock_r;
    LATTER_CHECK(gap_px * 100 >= 40 * (2 * dm.dock_r));
    if (!p.round && !p.stationary) {
      // Top-right corner-hugging battery on non-round battery boards: clears bezel & Date.
      const int batt_half_h = std::max(6, (af.micro + 1) / 2);
      const int batt_half_w = std::max(20, (af.micro * 155) / 100);
      const int batt_top = ly.battery_y - batt_half_h;
      const int batt_ink_top = ly.battery_y - std::max(4, (af.micro * 36) / 100);
      const int batt_right = ly.battery_cx + batt_half_w;
      const int batt_left = ly.battery_cx - batt_half_w;
      LATTER_CHECK(ly.battery_right_x == batt_right);
      LATTER_CHECK(is_inside_bezel_for(batt_right, batt_top, p.w, p.h, false, p.wearable, 1, p.corner_r));
      LATTER_CHECK(is_inside_bezel_for(batt_right, batt_ink_top, p.w, p.h, false, p.wearable, 4, p.corner_r));
      if (e.idx == 3) {
        LATTER_CHECK(ly.battery_y == 27 && (p.w - ly.battery_right_x) <= 36);  // Mobile tucked right w/o vertical shift
      }
      if (p.corner_r == 0) {
        LATTER_CHECK(batt_top <= dp_px_for(10, s));
      }
      const int est_date_hw = (af.date * 34) / 10;
      const int date_cap_hh = (af.date * 38) / 100;
      const bool horiz_clear = (ly.cx + est_date_hw) < batt_left;
      const bool vert_clear = (ly.home_date_y - date_cap_hh) >= (ly.battery_y + batt_half_h + dp_px_for(12, s));
      LATTER_CHECK(horiz_clear || vert_clear);
    }
    // Single-source Home hero & celestial orb clearance (D-092):
    const int est_date_hw = (af.date * 34) / 10;
    const int est_time_hw = (af.time * 126) / 100;
    const int time_cap_hh = (af.time * 37) / 100;
    const int date_cap_hh = (af.date * 38) / 100;
    const int date_desc_h = (af.date * 52) / 100;
    LATTER_CHECK(ly.celestial_r >= 24 && ly.celestial_inner_r < ly.celestial_r && ly.lunar_r <= ly.celestial_r);
    LATTER_CHECK(ly.celestial_hit_r >= ly.celestial_r && ly.celestial_star_excl_r > ly.celestial_r);
    LATTER_CHECK(ly.celestial_y <= ly.home_clock_y);
    LATTER_CHECK(circle_bezel_margin_px(ly.celestial_x, ly.celestial_y, ly.celestial_r, p.w, p.h, p.corner_r, p.round) >= 7);
    LATTER_CHECK(circle_box_clearance_px(ly.celestial_x, ly.celestial_y, ly.celestial_r,
                                         ly.cx - est_time_hw, ly.home_clock_y - time_cap_hh,
                                         ly.cx + est_time_hw, ly.home_clock_y + time_cap_hh) >= 8);
    LATTER_CHECK(circle_box_clearance_px(ly.celestial_x, ly.celestial_y, ly.celestial_r,
                                         ly.cx - est_date_hw, ly.home_date_y - date_cap_hh,
                                         ly.cx + est_date_hw, ly.home_date_y + date_desc_h) >= 8);
    if (e.idx == 4) {
      LATTER_CHECK(ly.celestial_r == 57 && ly.lunar_r == 52);  // Desk 42.5% balanced celestial orb
    } else if (e.idx == 3) {
      LATTER_CHECK(ly.celestial_r == 38);  // Mobile 42.5% balanced celestial orb
    } else if (e.idx == 2) {
      LATTER_CHECK(ly.celestial_r == 32);  // Pocket curve-safe 42.5% celestial orb
    } else if (e.idx == 1) {
      LATTER_CHECK(ly.celestial_r == 35);  // Wrist portrait 45% celestial orb
    } else if (e.idx == 0) {
      LATTER_CHECK(ly.celestial_r == 25);  // Remote +14% celestial upgrade clearing 27 px Date & 80 px Time
    }
    // Generous visual & touch separation between clickable Home hero rows (Date <-> Time <-> Weather).
    const int clk_hit_hh = std::max(dp_px_for(64, s), (af.time * 82) / 100) / 2;
    const int hero_hit_hh = std::max(dp_px_for(38, s), af.date + dp_px_for(12, s)) / 2;
    LATTER_CHECK((ly.home_clock_y - clk_hit_hh) - (ly.home_date_y + hero_hit_hh) >= dp_px_for(14, s));
    LATTER_CHECK((ly.home_weather_y - hero_hit_hh) - (ly.home_clock_y + clk_hit_hh) >= dp_px_for(12, s));
    // Protected middle zone: Weather strictly clears both Activity Card & a future 2nd dock row.
    const int weather_bot = ly.home_weather_y + date_desc_h + dp_px_for(10, s);
    const int dock_top = ly.dock_y - ly.dock_r;
    const int future_row2_top = dock_top - dp_px_for(16, s) - 2 * ly.dock_r;
    LATTER_CHECK(weather_bot < future_row2_top);
    LATTER_CHECK((dock_top - act.dock_gap - weather_bot) >= ((act.max_rows >= 2) ? act.row2_h : act.row1_h));
  }

  // Verify future panels (360x360R, 800x480, 1024x600, 1280x800) hit physical minimums, bezel safety & D-092 clearances.
  for (int idx = 5; idx < 9; ++idx) {
    const auto &p = kAllNinePanels[idx];
    const UiDisplaySpec spec{p.w, p.h, p.ppi, p.round, p.corner_r, p.view_scale_pct, p.stationary};
    const auto af = compute_auto_font_sizes(spec);
    const auto dm = compute_dock_metrics(spec);
    const auto ly = compute_panel_layout(p.w, p.h, p.round, p.wearable, p.ppi, p.corner_r, p.view_scale_pct, p.stationary);
    const auto act = compute_home_activity_metrics(spec, ly.home_weather_y, ly.dock_y - ly.dock_r, af.small, af.home_weather);
    LATTER_CHECK(af.small * 25.4 / p.ppi >= 1.95);
    LATTER_CHECK(af.micro * 25.4 / p.ppi >= 1.64);
    LATTER_CHECK(af.micro < af.small && af.small < af.btn_bold &&
                 af.btn_bold < af.date && af.date < af.home_weather &&
                 af.home_weather <= af.ambient_date && af.date < af.chrono &&
                 af.chrono == af.games && af.chrono < af.time &&
                 af.time < af.ambient_time && af.date < af.ambient_date &&
                 af.ambient_date < af.ambient_time);
    LATTER_CHECK(dm.slot_xs[0] - dm.dock_r >= 0 && dm.slot_xs[dm.slot_count - 1] + dm.dock_r < p.w);
    LATTER_CHECK((dm.slot_stride - 2 * dm.dock_r) * 100 >= 40 * (2 * dm.dock_r));
    LATTER_CHECK(ly.home_date_y < ly.home_clock_y && ly.home_clock_y < ly.home_weather_y);
    const int est_date_hw = (af.date * 34) / 10;
    const int est_time_hw = (af.time * 126) / 100;
    const int time_cap_hh = (af.time * 37) / 100;
    const int date_cap_hh = (af.date * 38) / 100;
    const int date_desc_h = (af.date * 52) / 100;
    LATTER_CHECK(circle_bezel_margin_px(ly.celestial_x, ly.celestial_y, ly.celestial_r, p.w, p.h, p.corner_r, p.round) >= 7);
    LATTER_CHECK(circle_box_clearance_px(ly.celestial_x, ly.celestial_y, ly.celestial_r,
                                         ly.cx - est_time_hw, ly.home_clock_y - time_cap_hh,
                                         ly.cx + est_time_hw, ly.home_clock_y + time_cap_hh) >= 8);
    LATTER_CHECK(circle_box_clearance_px(ly.celestial_x, ly.celestial_y, ly.celestial_r,
                                         ly.cx - est_date_hw, ly.home_date_y - date_cap_hh,
                                         ly.cx + est_date_hw, ly.home_date_y + date_desc_h) >= 8);
    const int home_w_desc_h = (af.home_weather * 52) / 100;
    const int weather_bot = ly.home_weather_y + home_w_desc_h + dp_px_for(10, ly.scale_milli);
    const int dock_top = ly.dock_y - ly.dock_r;
    LATTER_CHECK((dock_top - act.dock_gap - weather_bot) >= ((act.max_rows >= 2) ? act.row2_h : act.row1_h));
    if (idx == 5) {
      LATTER_CHECK(ly.size_class == SizeClass::Compact && dm.slot_count == 4 && act.max_rows == 1);
      LATTER_CHECK(af.date == 27 && af.time == 62);
    } else {
      LATTER_CHECK(ly.size_class == SizeClass::Expanded && dm.slot_count == 6 && act.max_rows == 2);
      LATTER_CHECK(dm.max_slots_capable == 6);
      const int clk_hit_hh = std::max(dp_px_for(64, ly.scale_milli), (af.time * 82) / 100) / 2;
      const int hero_hit_hh = std::max(dp_px_for(38, ly.scale_milli), af.date + dp_px_for(12, ly.scale_milli)) / 2;
      LATTER_CHECK((ly.home_clock_y - clk_hit_hh) - (ly.home_date_y + hero_hit_hh) >= dp_px_for(14, ly.scale_milli));
      LATTER_CHECK((ly.home_weather_y - hero_hit_hh) - (ly.home_clock_y + clk_hit_hh) >= dp_px_for(12, ly.scale_milli));
      // Glanceable 5"/7"/10" wall panels scale Date/Weather proportionally with screen height (D-092 Phase 2).
      if (idx == 6) {
        LATTER_CHECK(af.date == 29 && af.time == 91);
      } else if (idx == 7) {
        LATTER_CHECK(af.date == 36 && af.time == 112);
      } else if (idx == 8) {
        LATTER_CHECK(af.date == 48 && af.time == 150);
      }
    }
  }
}

void test_aa_font_live_fb_blending_no_halo() {
  using namespace latter_ui;

  auto decode_px = [](uint16_t hw) -> UiColor {
    const uint16_t p = decode_hw_rgb565_raw(hw);
    const uint8_t r5 = static_cast<uint8_t>((p >> 11) & 0x1FU);
    const uint8_t g6 = static_cast<uint8_t>((p >> 5) & 0x3FU);
    const uint8_t b5 = static_cast<uint8_t>(p & 0x1FU);
    return UiColor{
        static_cast<uint8_t>((r5 << 3) | (r5 >> 2)),
        static_cast<uint8_t>((g6 << 2) | (g6 >> 4)),
        static_cast<uint8_t>((b5 << 3) | (b5 >> 2)),
    };
  };
  auto luma = [](UiColor c) -> int {
    return (static_cast<int>(c.r) + static_cast<int>(c.g) + static_cast<int>(c.b)) / 3;
  };

  // Synthetic 4x2 glyph for bpp=2 (levels 0,1,2,3 across x=0..3) and bpp=4 (levels 0,4,10,15 across x=0..3)
  static const uint8_t kGlyph2Bpp[2] = {0x1BU, 0x1BU};       // 00 01 10 11 per row
  static const uint8_t kGlyph4Bpp[4] = {0x04U, 0xAFU, 0x04U, 0xAFU};  // 0, 4, 10, 15 per row
  static const int kDummy2 = 2;
  static const int kDummy4 = 4;

  auto make_aa_font = [](const void *tag, uint8_t bpp) -> UiFontView {
    UiFontView fv{};
    fv.handle = tag;
    fv.height = 2;
    fv.baseline = 2;
    fv.bpp = bpp;
    fv.measure_fn = +[](const void *, const char *s, int *w, int *xo, int *bs, int *h) {
      const int n = (s != nullptr) ? static_cast<int>(std::strlen(s)) : 0;
      if (w) *w = n * 4;
      if (xo) *xo = 0;
      if (bs) *bs = 2;
      if (h) *h = 2;
    };
    fv.find_glyph_fn = (bpp == 2U)
        ? +[](const void *, uint32_t, UiGlyphData &g) -> bool {
            g = {kGlyph2Bpp, 0, 0, 4, 2, 4};
            return true;
          }
        : +[](const void *, uint32_t, UiGlyphData &g) -> bool {
            g = {kGlyph4Bpp, 0, 0, 4, 2, 4};
            return true;
          };
    return fv;
  };

  const UiColor sky(120, 170, 220);
  const UiColor fg(255, 255, 255);
  const uint16_t sky_hw = encode_hw_rgb565(sky);
  const int sky_l = luma(decode_px(sky_hw));
  const int fg_l = luma(decode_px(encode_hw_rgb565(fg)));

  HostSurfaceFixture fix{};
  for (uint8_t bpp : {uint8_t{2}, uint8_t{4}}) {
    const UiFontView fv = make_aa_font((bpp == 2U) ? &kDummy2 : &kDummy4, bpp);
    const int x0 = 40;
    const int y0 = 40;

    // 1. Cache miss render over bright sky backdrop: partial AA pixels blend toward sky (zero dark halo).
    fix.fill(sky_hw);
    fast_print(fix.surf, x0, y0, fv, fg, UiTextAlign::TOP_LEFT, "A");
    const uint16_t p0 = fix.pixels[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0 + 0)];
    const uint16_t p1 = fix.pixels[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0 + 1)];
    const uint16_t p2 = fix.pixels[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0 + 2)];
    const uint16_t p3 = fix.pixels[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0 + 3)];
    LATTER_CHECK(p0 == sky_hw);
    LATTER_CHECK(luma(decode_px(p1)) > sky_l && luma(decode_px(p1)) < luma(decode_px(p2)));
    LATTER_CHECK(luma(decode_px(p2)) < fg_l);
    LATTER_CHECK(p3 == encode_hw_rgb565(fg));

    // 2. Cache hit render must be pixel-identical to cache miss.
    fix.fill(sky_hw);
    fast_print(fix.surf, x0, y0, fv, fg, UiTextAlign::TOP_LEFT, "A");
    LATTER_CHECK(fix.pixels[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0 + 0)] == p0);
    LATTER_CHECK(fix.pixels[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0 + 1)] == p1);
    LATTER_CHECK(fix.pixels[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0 + 2)] == p2);
    LATTER_CHECK(fix.pixels[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0 + 3)] == p3);

    // 3. fast_print_alpha combines span alpha with text alpha monotonically without halo.
    fix.fill(sky_hw);
    fast_print_alpha(fix.surf, x0, y0, fv, fg, UiTextAlign::TOP_LEFT, "A", 140);
    const int al1 = luma(decode_px(fix.pixels[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0 + 1)]));
    const int al3 = luma(decode_px(fix.pixels[static_cast<size_t>(y0) * SCREEN_W + static_cast<size_t>(x0 + 3)]));
    LATTER_CHECK(al1 >= sky_l && al1 < al3 && al3 < fg_l);
  }

  // 4. Unified VolumePopoverGeom dirty band encloses header & orbs cleanly above scrim_y1 across all 9 panels.
  for (const auto &p : kAllNinePanels) {
    const auto g = compute_volume_popover_geom(
        p.w, p.h, p.round, p.wearable, p.ppi, latter_core::kMusicPeerTabCount,
        true, true, true, p.corner_r, p.view_scale_pct, p.stationary ? 1 : 0);
    int vy0 = -1, vy1 = -1;
    compute_volume_popover_dirty_band(g, vy0, vy1);
    LATTER_CHECK(vy0 >= 0 && vy0 < vy1 && vy1 < g.scrim_y1);
    LATTER_CHECK(vy0 <= g.pop_y0);
    LATTER_CHECK(vy1 >= std::min(g.scrim_y1 - 1, g.down_cy + g.orb_r));
    LATTER_CHECK(vy0 <= g.mute_cy - g.mute_r);
  }

  // 5. TimeSubpage::TIMERS gates live-second redraws unless running, and idle sig tracks timer edits.
  {
    auto &rs = latter_core::runtime_state();
    const auto saved_nav = rs.nav;
    const auto saved_timers = rs.timers;
    const auto saved_slot = latter_core::timer_view_slot();

    rs.nav.gui_page = latter_core::PageId::TIME;
    rs.nav.time_subpage = TimeSubpage::TIMERS;
    rs.nav.quick_actions_open = false;
    rs.timers = std::decay_t<decltype(rs.timers)>{};
    latter_core::timer_view_slot() = 0;

    UiFrameContext ctx{};
    ctx.now_ms = 5000U;
    LATTER_CHECK(!compute_live_sec_active(ctx));

    rs.timers.slots[1].paused = true;
    rs.timers.slots[1].remaining_sec = 45;
    const uint32_t sig_paused = compute_idle_state_signature(ctx);
    LATTER_CHECK(!compute_live_sec_active(ctx));

    rs.timers.slots[1].duration_sec = 90;
    LATTER_CHECK(compute_idle_state_signature(ctx) != sig_paused);
    rs.timers.slots[1].remaining_sec = 40;
    LATTER_CHECK(compute_idle_state_signature(ctx) != sig_paused);
    latter_core::timer_view_slot() = 2;
    LATTER_CHECK(compute_idle_state_signature(ctx) != sig_paused);
    latter_core::timer_view_slot() = 0;

    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(latter_core::PageId::TIME, compute_active_subpage_id(rs), 0U, false, 1200,
                                   compute_idle_state_signature(ctx), 100, compute_live_sec_active(ctx));
    dirty_band().mark_band(layout().app_dock_y - layout().dock_r - 4, SCREEN_H - 1);
    LATTER_CHECK(dirty_band().begin_frame(latter_core::PageId::TIME, compute_active_subpage_id(rs), 0U, false, 1200,
                                          compute_idle_state_signature(ctx), 100, compute_live_sec_active(ctx)));
    LATTER_CHECK(!dirty_band().is_full());

    rs.timers.slots[1].running = true;
    LATTER_CHECK(compute_live_sec_active(ctx));

    rs.timers = saved_timers;
    rs.nav = saved_nav;
    latter_core::timer_view_slot() = saved_slot;
    dirty_band() = DirtyBandTracker{};
  }

  // 6. MusicTakeover::VOLUME uses music_volume_dirty_band() on volume changes instead of full-screen idle sig invalidation.
  {
    auto &rs = latter_core::runtime_state();
    auto &ms = latter_core::media_state();
    const auto saved_nav = rs.nav;
    const auto saved_music = rs.music;
    const auto saved_ms = ms;

    rs.nav.gui_page = latter_core::PageId::MUSIC;
    rs.nav.quick_actions_open = false;
    rs.nav.menu_scroll_active = false;
    rs.music = std::decay_t<decltype(rs.music)>{};
    rs.music.view = latter_core::MusicView::NOW_PLAYING;
    rs.music.drilldown = latter_core::MusicDrilldown::NONE;
    rs.music.takeover = latter_core::MusicTakeover::VOLUME;
    rs.music.takeover_interacted_ms = 5900U;
    ms = latter_core::MediaState{};
    ms.is_local = true;

    UiFrameContext ctx{};
    ctx.now_ms = 6000U;
    ctx.spk_vol_pct = 35;

    const int sub_audio = compute_active_subpage_id(rs);
    const uint32_t sig35 = compute_idle_state_signature(ctx);
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(latter_core::PageId::MUSIC, sub_audio, 0U, false, 1200, sig35, 100,
                                   compute_live_sec_active(ctx));

    // Local volume change keeps idle_state_sig unchanged and marks only the volume dirty band.
    ctx.spk_vol_pct = 40;
    LATTER_CHECK(compute_idle_state_signature(ctx) == sig35);
    LATTER_CHECK(!compute_live_sec_active(ctx));
    LATTER_CHECK(dirty_band().begin_frame(latter_core::PageId::MUSIC, sub_audio, 0U, false, 1200, sig35, 100, false));
    LATTER_CHECK(!dirty_band().is_full());
    int exp_y0 = 0, exp_y1 = 0, got_y0 = 0, got_y1 = 0;
    music_volume_dirty_band(exp_y0, exp_y1);
    DirtyBandTracker::align_band(exp_y0, exp_y1, SCREEN_H, got_y0, got_y1);
    LATTER_CHECK(dirty_band().band_y0() == got_y0 && dirty_band().band_y1() == got_y1);

    // Remote volume change also stays partial-band (including half-step 62.0% -> 61.5%).
    ms.is_local = false;
    rs.music.remote_vol_pct = 50;
    const uint32_t sig_rem50 = compute_idle_state_signature(ctx);
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(latter_core::PageId::MUSIC, sub_audio, 0U, false, 1200, sig_rem50, 100,
                                   compute_live_sec_active(ctx));
    rs.music.remote_vol_pct = 55;
    LATTER_CHECK(compute_idle_state_signature(ctx) == sig_rem50);
    LATTER_CHECK(!compute_live_sec_active(ctx));
    LATTER_CHECK(dirty_band().begin_frame(latter_core::PageId::MUSIC, sub_audio, 0U, false, 1200, sig_rem50, 100, false));
    LATTER_CHECK(!dirty_band().is_full());

    ms.media_caps |= latter_core::kMediaCapVolumeHalfStep;
    rs.music.remote_vol_pct = 62;
    rs.music.remote_vol_half_pct = 124;  // 62.0%
    const uint32_t sig_half = compute_idle_state_signature(ctx);
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(latter_core::PageId::MUSIC, sub_audio, 0U, false, 1200, sig_half, 100,
                                   compute_live_sec_active(ctx));
    rs.music.remote_vol_half_pct = 123;  // 61.5% (same rounded integer 62)
    LATTER_CHECK(compute_idle_state_signature(ctx) == sig_half);
    LATTER_CHECK(!compute_live_sec_active(ctx));
    LATTER_CHECK(dirty_band().begin_frame(latter_core::PageId::MUSIC, sub_audio, 0U, false, 1200, sig_half, 100, false));
    LATTER_CHECK(!dirty_band().is_full());
    ms.media_caps &= static_cast<uint16_t>(~latter_core::kMediaCapVolumeHalfStep);

    // Muted toggle still changes idle_state_sig -> full redraw.
    ms.muted = true;
    LATTER_CHECK(compute_idle_state_signature(ctx) != sig_rem50);
    ms.muted = false;

    // action_feedback stays ignored during MusicTakeover::VOLUME, but triggers invalidation on plain NOW_PLAYING.
    rs.music.action_feedback = "Volume: 55%";
    rs.music.feedback_timer = ctx.now_ms - 100U;
    LATTER_CHECK(compute_idle_state_signature(ctx) == sig_rem50);
    rs.music.takeover = latter_core::MusicTakeover::NONE;
    rs.music.action_feedback.clear();
    const uint32_t sig_np_nofb = compute_idle_state_signature(ctx);
    rs.music.action_feedback = "Volume: 55%";
    rs.music.feedback_timer = ctx.now_ms - 100U;
    LATTER_CHECK(compute_idle_state_signature(ctx) != sig_np_nofb);
    rs.music.action_feedback.clear();

    // Regression: local playback resume after VA when HA active_media ("playing") arrives
    // before Sendspin starts latter_media_player (ctx.local_media_playing false -> true) must
    // invalidate idle_state_sig and force a full redraw so the HUD switches from Play to Pause.
    {
      ms = latter_core::MediaState{};
      ms.is_local = true;
      ms.state = "playing";
      ms.playback_state = latter_core::MediaPlaybackState::Playing;
      ms.playing = true;
      ms.title = "Heart-Shaped Box";
      rs.music.view = latter_core::MusicView::NOW_PLAYING;
      rs.music.drilldown = latter_core::MusicDrilldown::NONE;
      rs.music.takeover = latter_core::MusicTakeover::NONE;
      rs.music.hud_active = true;
      rs.music.hud_timer = ctx.now_ms;
      ctx.local_media_playing = false;

      const int sub_np = compute_active_subpage_id(rs);
      const uint32_t sig_pre_audio = compute_idle_state_signature(ctx);
      dirty_band() = DirtyBandTracker{};
      LATTER_CHECK(dirty_band().begin_frame(
          latter_core::PageId::MUSIC, sub_np, 0U, false, 1200, sig_pre_audio, 100, false));

      ctx.local_media_playing = true;
      const uint32_t sig_local_playing = compute_idle_state_signature(ctx);
      LATTER_CHECK(sig_local_playing != sig_pre_audio);
      LATTER_CHECK(dirty_band().begin_frame(
          latter_core::PageId::MUSIC, sub_np, 0U, false, 1200, sig_local_playing, 100, false));
      LATTER_CHECK(dirty_band().is_full());

      // Remote speaker optimistic pause override (and its 2.5s expiry) must also invalidate.
      ms.is_local = false;
      ctx.local_media_playing = false;
      latter_core::clear_remote_play_override();
      const uint32_t sig_rem_play = compute_idle_state_signature(ctx);
      latter_core::set_remote_play_override(false, ctx.now_ms);
      const uint32_t sig_rem_opt_pause = compute_idle_state_signature(ctx);
      LATTER_CHECK(sig_rem_opt_pause != sig_rem_play);
      ctx.now_ms += 3000U;
      LATTER_CHECK(compute_idle_state_signature(ctx) == sig_rem_play);
      ctx.now_ms -= 3000U;
      latter_core::clear_remote_play_override();
    }

    // Leave MusicTakeover::VOLUME cleanly so static s_last_music_audio_vol_pct resets.
    rs.nav.gui_page = latter_core::PageId::HOME;
    (void)compute_live_sec_active(ctx);

    // compute_post_frame_schedule() chains a mid-frame mode_bar_anim() transition into anim_band.
    const auto saved_mode_anim = mode_bar_anim();
    mode_bar_anim() = DockSlideAnimator{};
    rs.nav.gui_page = latter_core::PageId::MUSIC;
    FrameRenderPlan sched_plan{};
    sched_plan.dock_anim_now = false;
    mode_bar_anim().win_animating = true;
    const PostFrameSchedule sched = compute_post_frame_schedule(ctx, sched_plan);
    LATTER_CHECK(!sched.anim_full && sched.anim_band && sched.anim_band_y0 == dock_dirty_band_y0());
    mode_bar_anim() = saved_mode_anim;

    // device_runtime_config reducer does not schedule TIMERS/ALARMS redraws, while CLOCK still schedules and local_tz_info invalidates only CLOCK.
    const auto saved_ac = latter_core::area_ctx_state();
    latter_core::proto_domain_reducer().reset();
    auto &ac = latter_core::area_ctx_state();
    ac = latter_core::AreaContextState{};
    ac.config_epoch = 1U;
    ac.config_rev = 1U;
    ac.local_tz_info = "UTC";
    rs.nav.display_power_state = 0;
    rs.nav.is_hibernating = false;
    rs.nav.gui_page = latter_core::PageId::TIME;
    rs.nav.time_subpage = TimeSubpage::CLOCK;
    reset_test_spies();
    latter_core::proto_domain_reducer().reduce("device_runtime_config", 6000U);

    ac.config_rev = 2U;
    rs.nav.time_subpage = TimeSubpage::ALARMS;
    reset_test_spies();
    latter_core::proto_domain_reducer().reduce("device_runtime_config", 6000U);
    LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls == 0 && spy_ui_bridge().schedule_disp_calls == 0);

    ac.config_rev = 3U;
    rs.nav.time_subpage = TimeSubpage::TIMERS;
    reset_test_spies();
    latter_core::proto_domain_reducer().reduce("device_runtime_config", 6000U);
    LATTER_CHECK(spy_ui_bridge().mark_dirty_full_calls == 0 && spy_ui_bridge().schedule_disp_calls == 0);

    ac.config_rev = 4U;
    rs.nav.time_subpage = TimeSubpage::CLOCK;
    const uint32_t clk_sig_utc = compute_idle_state_signature(ctx);
    ac.local_tz_info = "PST";
    const uint32_t clk_sig_pst = compute_idle_state_signature(ctx);
    LATTER_CHECK(clk_sig_pst != clk_sig_utc);
    reset_test_spies();
    latter_core::proto_domain_reducer().reduce("device_runtime_config", 6000U);
    LATTER_CHECK(spy_ui_bridge().schedule_disp_calls > 0);

    rs.nav.time_subpage = TimeSubpage::ALARMS;
    const uint32_t alm_sig_pst = compute_idle_state_signature(ctx);
    ac.local_tz_info = "EST";
    LATTER_CHECK(compute_idle_state_signature(ctx) == alm_sig_pst);

    latter_core::area_ctx_state() = saved_ac;
    latter_core::proto_domain_reducer().reset();

    // 7. apply_slots_action(..., &changed) & PageId::AREA area_telemetry coalescing.
    {
      latter_core::reset_all_proto_rev_guards();
      bool slot_changed = false;
      const std::string blob1 = R"([{"n":"Light 1","id":"light.l1","t":"light","a":1,"lv":80}])";
      LATTER_CHECK(latter_core::apply_slots_action(
          100, 1, "", "entities", 1, 2, blob1, 6000U, true, rs, &slot_changed));
      LATTER_CHECK(slot_changed);

      LATTER_CHECK(latter_core::apply_slots_action(
          101, 2, "", "entities", 1, 2, blob1, 6100U, true, rs, &slot_changed));
      LATTER_CHECK(!slot_changed);

      const std::string blob2 = R"([{"n":"Light 1","id":"light.l1","t":"light","a":0,"lv":0}])";
      LATTER_CHECK(latter_core::apply_slots_action(
          102, 3, "", "entities", 1, 2, blob2, 6200U, true, rs, &slot_changed));
      LATTER_CHECK(slot_changed);

      latter_core::proto_domain_reducer().reset();
      auto &ac2 = latter_core::area_ctx_state();
      ac2 = latter_core::AreaContextState{};
      ac2.telemetry_epoch = 1U;
      ac2.telemetry_rev = 10U;
      ac2.area_id = "kitchen";
      ac2.area_name = "Kitchen";
      ac2.available_domains = "light";
      ac2.area_temp = 72.0f;
      ac2.area_humidity = 45.0f;
      ac2.area_climates_hash = latter_core::fnv1a_64("idle");
      rs.nav.display_power_state = 0;
      rs.nav.is_hibernating = false;
      rs.nav.gui_page = latter_core::PageId::AREA;
      rs.nav.area_subpage = 0;
      reset_test_spies();
      latter_core::proto_domain_reducer().reduce("area_telemetry", 25000U);
      const uint32_t sig_ar0 = compute_idle_state_signature(ctx);

      ac2.config_epoch = 1U;
      ac2.config_rev = 11U;
      ac2.local_tz_info = "EST";
      ac2.world_clocks_summary = "NYC|UTC-5";
      reset_test_spies();
      latter_core::proto_domain_reducer().reduce("device_runtime_config", 25000U);
      LATTER_CHECK(spy_ui_bridge().schedule_disp_calls == 0 &&
                   spy_ui_bridge().mark_dirty_full_calls == 0);
      LATTER_CHECK(compute_idle_state_signature(ctx) == sig_ar0);

      ac2.telemetry_rev = 12U;
      ac2.area_temp = 74.0f;
      reset_test_spies();
      latter_core::proto_domain_reducer().reduce("area_telemetry", 25000U);
      LATTER_CHECK(spy_ui_bridge().schedule_disp_calls > 0);
      LATTER_CHECK(compute_idle_state_signature(ctx) != sig_ar0);

      latter_core::area_ctx_state() = saved_ac;
      latter_core::proto_domain_reducer().reset();
      latter_core::reset_all_proto_rev_guards();
    }

    ms = saved_ms;
    rs.music = saved_music;
    rs.nav = saved_nav;
    dirty_band() = DirtyBandTracker{};
  }
}

void test_horizontal_slider_dirty_bands() {
  using namespace latter_ui;
  using namespace latter_core;

  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  auto &ac = area_ctx_state();
  const auto saved_nav = rs.nav;
  const auto saved_area = rs.area;
  const auto saved_prefs = prefs;
  const auto saved_ac = ac;

  // 1. Quick Actions volume & brightness drags stay single-row dirty bands; Ambient -> Override invalidates full frame.
  {
    rs.nav = std::decay_t<decltype(rs.nav)>{};
    rs.nav.gui_page = PageId::HOME;
    rs.nav.quick_actions_open = true;
    rs.nav.ambient_bri_override_pct = -1;
    prefs = PersistedDevicePrefs{};
    prefs.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::Disabled);
    prefs.manual_brightness = 40U;
    ac = AreaContextState{};

    UiFrameContext ctx{};
    ctx.now_ms = 8000U;
    ctx.spk_vol_pct = 35;

    const uint32_t qa_sig = compute_idle_state_signature(ctx);
    dirty_band() = DirtyBandTracker{};
    LATTER_CHECK(dirty_band().begin_frame(PageId::HOME, 0, (1U << 11), false, -1, qa_sig, 100,
                                          compute_live_sec_active(ctx)));
    LATTER_CHECK(dirty_band().is_full());

    // Volume change -> kQuickActionsVolRowIdx (Row 1) dirty band only.
    ctx.spk_vol_pct = 75;
    LATTER_CHECK(compute_idle_state_signature(ctx) == qa_sig);
    LATTER_CHECK(!compute_live_sec_active(ctx));
    LATTER_CHECK(dirty_band().begin_frame(PageId::HOME, 0, (1U << 11), false, -1, qa_sig, 100, false));
    LATTER_CHECK(!dirty_band().is_full());
    int rv_y0 = 0, rv_y1 = 0, av_y0 = 0, av_y1 = 0;
    quick_actions_row_dirty_band(kQuickActionsVolRowIdx, rv_y0, rv_y1);
    DirtyBandTracker::align_band(rv_y0, rv_y1, SCREEN_H, av_y0, av_y1);
    LATTER_CHECK(dirty_band().band_y0() == av_y0 && dirty_band().band_y1() == av_y1);

    // Brightness change in Manual mode -> kQuickActionsBriRowIdx (Row 0) dirty band only.
    prefs.manual_brightness = 80U;
    LATTER_CHECK(compute_idle_state_signature(ctx) == qa_sig);
    LATTER_CHECK(!compute_live_sec_active(ctx));
    LATTER_CHECK(dirty_band().begin_frame(PageId::HOME, 0, (1U << 11), false, -1, qa_sig, 100, false));
    LATTER_CHECK(!dirty_band().is_full());
    int rb_y0 = 0, rb_y1 = 0, ab_y0 = 0, ab_y1 = 0;
    quick_actions_row_dirty_band(kQuickActionsBriRowIdx, rb_y0, rb_y1);
    DirtyBandTracker::align_band(rb_y0, rb_y1, SCREEN_H, ab_y0, ab_y1);
    LATTER_CHECK(dirty_band().band_y0() == ab_y0 && dirty_band().band_y1() == ab_y1);

    // Quick Actions live status header: unchanged hhmm_key skips (0 FPS idle), minute rollover redraws.
    LATTER_CHECK(!dirty_band().begin_frame(PageId::HOME, 0, (1U << 11), false, 815, qa_sig, 100, false) ||
                 dirty_band().is_full());
    LATTER_CHECK(!dirty_band().begin_frame(PageId::HOME, 0, (1U << 11), false, 815, qa_sig, 100, false));
    LATTER_CHECK(dirty_band().is_idle_skip());
    LATTER_CHECK(dirty_band().begin_frame(PageId::HOME, 0, (1U << 11), false, 816, qa_sig, 100, false));
    LATTER_CHECK(dirty_band().is_full());

    // Slide-to-hibernate snap-back animates for 210 ms then settles cleanly to 0 FPS idle.
    rs.nav.qa_hib_release_q8 = 150U;
    rs.nav.qa_hib_release_ms = 8000U;
    LATTER_CHECK(is_qa_hib_snapback_active(rs, 8050U));
    LATTER_CHECK(effective_qa_hib_slide_q8(rs, 8050U) > 0U &&
                 effective_qa_hib_slide_q8(rs, 8050U) < 150U);
    LATTER_CHECK(effective_qa_hib_slide_q8(rs, 8220U) == 0U);
    LATTER_CHECK(!is_qa_hib_snapback_active(rs, 8260U));
    rs.nav.reset_qa_hib_slide();

    // Ambient mode -> first drag changes bri.kind (AMBIENT -> AMBIENT_OVERRIDE) -> full-frame for sub-header;
    // subsequent drags stay kQuickActionsBriRowIdx band-only.
    prefs.auto_brightness_mode = static_cast<uint8_t>(AutoBrightnessMode::AmbientLight);
    ac.area_ambient_pct = 35;
    rs.nav.ambient_bri_override_pct = -1;
    const uint32_t sig_amb = compute_idle_state_signature(ctx);
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::HOME, 0, (1U << 11), false, -1, sig_amb, 100,
                                   compute_live_sec_active(ctx));
    rs.nav.ambient_bri_override_pct = 65;
    const uint32_t sig_ovr = compute_idle_state_signature(ctx);
    LATTER_CHECK(sig_ovr != sig_amb);
    LATTER_CHECK(dirty_band().begin_frame(PageId::HOME, 0, (1U << 11), false, -1, sig_ovr, 100,
                                          compute_live_sec_active(ctx)));
    LATTER_CHECK(dirty_band().is_full());

    rs.nav.ambient_bri_override_pct = 82;
    LATTER_CHECK(compute_idle_state_signature(ctx) == sig_ovr);
    LATTER_CHECK(!compute_live_sec_active(ctx));
    LATTER_CHECK(dirty_band().begin_frame(PageId::HOME, 0, (1U << 11), false, -1, sig_ovr, 100, false));
    LATTER_CHECK(!dirty_band().is_full());
    LATTER_CHECK(dirty_band().band_y0() == ab_y0 && dirty_band().band_y1() == ab_y1);

    // apply_device_prefs_effects_now dispatches brightness-only Quick Actions band vs full redraw.
    uint32_t eff = 0U;
    device_prefs_state().last_effects = 0U;
    rs.nav.quick_actions_open = true;
    LATTER_CHECK(record_local_pref_edit(PrefKey::MANUAL_BRIGHTNESS, "55", 8100U, eff));
    device_prefs_state().last_effects |= eff;
    reset_test_spies();
    spy_runtime().panel_on = true;
    apply_device_prefs_effects_now(8100U);
    LATTER_CHECK(spy_runtime().sync_display_brightness_calls > 0 &&
                 spy_ui_bridge().schedule_quick_actions_bri_band_calls == 1 &&
                 spy_ui_bridge().schedule_disp_calls == 0);

    eff = 0U;
    device_prefs_state().last_effects = 0U;
    LATTER_CHECK(record_local_pref_edit(PrefKey::DO_NOT_DISTURB, "true", 8200U, eff));
    device_prefs_state().last_effects |= eff;
    reset_test_spies();
    spy_runtime().panel_on = true;
    apply_device_prefs_effects_now(8200U);
    LATTER_CHECK(spy_ui_bridge().schedule_disp_calls > 0 &&
                 spy_ui_bridge().schedule_quick_actions_bri_band_calls == 0);

    // Occluded background Protocol v1 domain updates (active_media, calendar_agenda) must not force
    // full-screen redraws while Quick Actions covers the page; closing Quick Actions restores them.
    {
      auto &ms_qa = media_state();
      const auto saved_ms_qa = ms_qa;
      proto_domain_reducer().reset();
      ms_qa = MediaState{};
      ms_qa.title = "Track A";
      ms_qa.state = "playing";
      rs.nav.display_power_state = 0;
      rs.nav.is_hibernating = false;
      rs.nav.gui_page = PageId::HOME;
      rs.nav.quick_actions_open = true;
      reset_test_spies();
      proto_domain_reducer().reduce("active_media", 8300U);

      ms_qa.title = "Track B";
      reset_test_spies();
      proto_domain_reducer().reduce("active_media", 8300U);
      LATTER_CHECK(spy_runtime().schedule_throttled_disp_update_calls == 0 &&
                   spy_ui_bridge().schedule_disp_calls == 0);
      reset_test_spies();
      proto_domain_reducer().reduce("calendar_agenda", 8300U);
      LATTER_CHECK(spy_ui_bridge().schedule_disp_calls == 0);

      rs.nav.quick_actions_open = false;
      ms_qa.title = "Track C";
      reset_test_spies();
      proto_domain_reducer().reduce("active_media", 8300U);
      LATTER_CHECK(spy_runtime().schedule_throttled_disp_update_calls > 0);
      ms_qa = saved_ms_qa;
      proto_domain_reducer().reset();
    }

    rs.nav.quick_actions_open = false;
    (void)compute_live_sec_active(ctx);
  }

  // 2. Quick Actions Volume mute (0%) transition stays on kQuickActionsVolRowIdx dirty band.
  {
    rs.nav = std::decay_t<decltype(rs.nav)>{};
    rs.nav.gui_page = PageId::HOME;
    rs.nav.quick_actions_open = true;
    UiFrameContext ctx{};
    ctx.now_ms = 9000U;
    ctx.spk_vol_pct = 40;
    const uint32_t sig_qa = compute_idle_state_signature(ctx);
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::HOME, 0, (1U << 11), false, -1, sig_qa, 100,
                                   compute_live_sec_active(ctx));

    ctx.spk_vol_pct = 0;  // 1-tap mute floor (0%)
    LATTER_CHECK(compute_idle_state_signature(ctx) == sig_qa);
    LATTER_CHECK(!compute_live_sec_active(ctx));
    LATTER_CHECK(dirty_band().begin_frame(PageId::HOME, 0, (1U << 11), false, -1, sig_qa, 100, false));
    LATTER_CHECK(!dirty_band().is_full());
    int vy0 = 0, vy1 = 0, av0 = 0, av1 = 0;
    quick_actions_row_dirty_band(kQuickActionsVolRowIdx, vy0, vy1);
    DirtyBandTracker::align_band(vy0, vy1, SCREEN_H, av0, av1);
    LATTER_CHECK(dirty_band().band_y0() == av0 && dirty_band().band_y1() == av1);
    rs.nav.clear_quick_actions();
  }

  // 3. Area -> Light Inspector White Temp & Brightness sliders stay single-card dirty bands for "light",
  // while "cover"/"fan" retain full-screen invalidation for sub-header & preset pills.
  {
    rs.nav = std::decay_t<decltype(rs.nav)>{};
    rs.nav.gui_page = PageId::AREA;
    rs.nav.area_subpage = AreaSubpage::LIGHT_DETAIL;
    rs.area.light_insp_domain = "light";
    rs.area.light_insp_entity_id = "light.desk";
    rs.area.light_insp_mode = 1;
    rs.area.light_insp_active = true;
    rs.area.light_insp_kelvin = 3200;
    rs.area.light_insp_bri_pct = 45;

    UiFrameContext ctx{};
    ctx.now_ms = 9500U;
    const int sub_ld = compute_active_subpage_id(rs);
    const uint32_t sig_ld = compute_idle_state_signature(ctx);
    dirty_band() = DirtyBandTracker{};
    (void)dirty_band().begin_frame(PageId::AREA, sub_ld, 0U, false, 1200, sig_ld, 100,
                                   compute_live_sec_active(ctx));

    rs.area.light_insp_kelvin = 5000;
    LATTER_CHECK(compute_idle_state_signature(ctx) == sig_ld);
    LATTER_CHECK(!compute_live_sec_active(ctx));
    LATTER_CHECK(dirty_band().begin_frame(PageId::AREA, sub_ld, 0U, false, 1200, sig_ld, 100, false));
    LATTER_CHECK(!dirty_band().is_full());
    int ky0 = 0, ky1 = 0, ak0 = 0, ak1 = 0;
    light_detail_slider_dirty_band(ky0, ky1);
    DirtyBandTracker::align_band(ky0, ky1, SCREEN_H, ak0, ak1);
    LATTER_CHECK(dirty_band().band_y0() == ak0 && dirty_band().band_y1() == ak1);

    rs.area.light_insp_bri_pct = 85;
    LATTER_CHECK(compute_idle_state_signature(ctx) == sig_ld);
    LATTER_CHECK(!compute_live_sec_active(ctx));
    LATTER_CHECK(dirty_band().begin_frame(PageId::AREA, sub_ld, 0U, false, 1200, sig_ld, 100, false));
    LATTER_CHECK(!dirty_band().is_full());
    int by0 = 0, by1 = 0, ab0 = 0, ab1 = 0;
    light_detail_slider_dirty_band(by0, by1);
    DirtyBandTracker::align_band(by0, by1, SCREEN_H, ab0, ab1);
    LATTER_CHECK(dirty_band().band_y0() == ab0 && dirty_band().band_y1() == ab1);

    rs.area.light_insp_domain = "cover";
    const uint32_t sig_cov = compute_idle_state_signature(ctx);
    rs.area.light_insp_bri_pct = 50;
    LATTER_CHECK(compute_idle_state_signature(ctx) != sig_cov);
  }

  ac = saved_ac;
  prefs = saved_prefs;
  rs.area = saved_area;
  rs.nav = saved_nav;
  rs.nav.gui_page = PageId::HOME;
  rs.nav.quick_actions_open = false;
  {
    UiFrameContext rst_ctx{};
    (void)compute_live_sec_active(rst_ctx);
  }
  rs.nav = saved_nav;
  dirty_band() = DirtyBandTracker{};
}

void test_remote_mode_bar_and_shared_geoms_m2() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Remote WidgetId additions stay inside Remote 200..299 block.
  LATTER_CHECK(WidgetId::REMOTE_DPAD_OK == 235);
  LATTER_CHECK(WidgetId::REMOTE_VOL_DOWN == 240);
  LATTER_CHECK(WidgetId::REMOTE_VOL_UP == 241);
  LATTER_CHECK(WidgetId::REMOTE_VOL_MUTE == 243);
  LATTER_CHECK(WidgetId::REMOTE_MENU_BTN == 245);
  LATTER_CHECK(WidgetId::REMOTE_VOL_BACKDROP == 246);

  // 2. DockSlideAnimator::snap(-2 default vs -1 no-capsule) and PageId::REMOTE anim retention.
  {
    DockSlideAnimator da{};
    da.snap(0, -1);
    LATTER_CHECK(da.target_start == 0 && da.cur_start == 0.0f);
    LATTER_CHECK(da.target_active == -1 && da.from_active == -1.0f && da.cur_active == -1.0f);
    LATTER_CHECK(!da.is_animating());

    da.snap(1, -1);
    LATTER_CHECK(da.target_start == 1 && da.cur_start == 1.0f);
    LATTER_CHECK(da.target_active == -1 && da.cur_active == -1.0f && !da.is_animating());

    LATTER_CHECK(da.step_active(3, 1000U) == 3.0f);
    LATTER_CHECK(da.target_active == 3 && !da.act_animating);
    LATTER_CHECK(da.step_active(-1, 1050U) == -1.0f);
    LATTER_CHECK(da.target_active == -1 && !da.act_animating);

    da.snap(1);
    LATTER_CHECK(da.target_start == 1 && da.target_active == 1 && da.cur_active == 1.0f);
    LATTER_CHECK(!da.is_animating());

    const auto saved_mode_anim = mode_bar_anim();
    const auto saved_nav = runtime_state().nav;
    mode_bar_anim() = DockSlideAnimator{};
    mode_bar_anim().snap(0, -1);
    mode_bar_anim().win_animating = true;
    LATTER_CHECK(any_dock_anim_active(PageId::REMOTE, 0, 1000U));
    LATTER_CHECK(mode_bar_anim().win_animating);

    runtime_state().nav.gui_page = PageId::REMOTE;
    UiFrameContext ctx{};
    ctx.now_ms = 1000U;
    FrameRenderPlan plan{};
    plan.dock_anim_now = false;
    const PostFrameSchedule sched = compute_post_frame_schedule(ctx, plan);
    LATTER_CHECK(!sched.anim_full && sched.anim_band && sched.anim_band_y0 == dock_dirty_band_y0());

    runtime_state().nav = saved_nav;
    mode_bar_anim() = saved_mode_anim;
  }

  // 3. ui::mode_bar with active_global_idx < 0, global-indexed long_press_mask, and hold-progress rim.
  {
    const auto saved_mode_anim = mode_bar_anim();
    const auto saved_gest = touch_gesture();
    const int vis_cap = std::clamp(layout().dock_slot_count, 1, kMaxDockSlots);
    const int max_ws = std::max(0, 5 - vis_cap);
    constexpr uint32_t kMask = (1U << 0) | (1U << 1) | (1U << 2) | (1U << 4);
    const UiColor theme_p = UiColor{0x6B, 0x8E, 0x9E};
    auto noop_icon = [](Rgb565Surface &, int, int, int, int, UiColor, bool, void *) {};

    HostSurfaceFixture fix{};
    fix.surf = bind_host_surface(fix.pixels.data(), SCREEN_W, SCREEN_H, 1);

    for (int ws = 0; ws <= max_ws; ++ws) {
      mode_bar_anim() = DockSlideAnimator{};
      mode_bar_anim().snap(ws, -1);
      touch_gesture() = TouchGestureState{};
      fix.fill(0U);
      frame_hits().clear();
      ui::mode_bar(fix.surf, SCREEN_CX, 5, -1, ws, theme_p, UiColor::WHITE,
                   noop_icon, nullptr, kMask, 1000U);
      LATTER_CHECK(mode_bar_anim().target_active == -1);
      LATTER_CHECK(mode_bar_anim().cur_active == -1.0f);
      LATTER_CHECK(!mode_bar_anim().act_animating);

      const int start_idx = get_mode_bar_start_index(5, ws, vis_cap);
      const int vis_count = std::min(vis_cap, 5 - start_idx);
      for (int i = 0; i < vis_count; ++i) {
        const HitRegion *r = frame_hits().find_by_id(static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + i));
        LATTER_CHECK(r != nullptr && r->param == start_idx + i);
        const bool exp_lp = ((kMask & (1U << (start_idx + i))) != 0U);
        LATTER_CHECK(((r->flags & kHitLongPress) != 0U) == exp_lp);
        if (start_idx + i == 3) {
          LATTER_CHECK((r->flags & kHitLongPress) == 0U);
        }
      }
    }

    // Verify no capsule is drawn when active_global_idx == -1 vs drawn when active_global_idx == 0.
    mode_bar_anim() = DockSlideAnimator{};
    mode_bar_anim().snap(0, -1);
    touch_gesture() = TouchGestureState{};
    fix.fill(0U);
    frame_hits().clear();
    ui::mode_bar(fix.surf, SCREEN_CX, 5, -1, 0, theme_p, UiColor::WHITE,
                 noop_icon, nullptr, kMask, 1000U);
    const std::vector<uint16_t> fb_no_cap = fix.pixels;

    mode_bar_anim().snap(0, 0);
    fix.fill(0U);
    frame_hits().clear();
    ui::mode_bar(fix.surf, SCREEN_CX, 5, 0, 0, theme_p, UiColor::WHITE,
                 noop_icon, nullptr, kMask, 1000U);
    int win_xs[kMaxDockSlots] = {};
    bool has_l = false, has_r = false;
    get_mode_bar_window_xs(5, 0, SCREEN_CX, win_xs, has_l, has_r);
    const int by = layout().app_dock_y;
    const int dr = layout().dock_r;
    int cap_diff = 0;
    for (int y = by - dr; y <= by + dr; ++y) {
      for (int x = win_xs[0] - dr; x <= win_xs[0] + dr; ++x) {
        if (fb_no_cap[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)] !=
            fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)]) {
          ++cap_diff;
        }
      }
    }
    LATTER_CHECK(cap_diff > 50);

    // Verify hold-progress rim pixels on held slot 2 (50% progress via explicit now_ms, host fallback now_ms==0, and fired).
    mode_bar_anim() = DockSlideAnimator{};
    mode_bar_anim().snap(0, -1);
    touch_gesture() = TouchGestureState{};
    touch_gesture().begin(win_xs[2], by, 1000U, PageId::REMOTE, 0);
    touch_gesture().arm_long_press(WidgetId::MODE_BAR_SLOT_BASE + 2, 2);

    fix.fill(0U);
    frame_hits().clear();
    ui::mode_bar(fix.surf, SCREEN_CX, 5, -1, 0, theme_p, UiColor::WHITE,
                 noop_icon, nullptr, kMask, 1240U);
    const std::vector<uint16_t> fb_hold_50 = fix.pixels;

    int slot2_diff = 0;
    for (int y = by - dr - 2; y <= by + dr + 2; ++y) {
      for (int x = win_xs[2] - dr - 2; x <= win_xs[2] + dr + 2; ++x) {
        if (fb_hold_50[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)] !=
            fb_no_cap[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)]) {
          ++slot2_diff;
        }
      }
    }
    LATTER_CHECK(slot2_diff > 20);

    int slot0_diff = 0;
    for (int y = by - dr - 2; y <= by + dr + 2; ++y) {
      for (int x = win_xs[0] - dr - 2; x <= win_xs[0] + dr + 2; ++x) {
        if (fb_hold_50[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)] !=
            fb_no_cap[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)]) {
          ++slot0_diff;
        }
      }
    }
    LATTER_CHECK(slot0_diff == 0);

    // Host fallback when now_ms == 0U uses touch_gesture().last_touch_ms (1240U).
    touch_gesture().last_touch_ms = 1240U;
    fix.fill(0U);
    frame_hits().clear();
    ui::mode_bar(fix.surf, SCREEN_CX, 5, -1, 0, theme_p, UiColor::WHITE,
                 noop_icon, nullptr, kMask, 0U);
    LATTER_CHECK(fix.pixels == fb_hold_50);

    // uint32_t millis() wraparound mid-hold: 0xFFFFFF80U -> 0x00000070U (elapsed=240ms) matches 1000U -> 1240U.
    touch_gesture() = TouchGestureState{};
    touch_gesture().begin(win_xs[2], by, 0xFFFFFF80U, PageId::REMOTE, 0);
    touch_gesture().arm_long_press(WidgetId::MODE_BAR_SLOT_BASE + 2, 2);
    fix.fill(0U);
    frame_hits().clear();
    ui::mode_bar(fix.surf, SCREEN_CX, 5, -1, 0, theme_p, UiColor::WHITE,
                 noop_icon, nullptr, kMask, 0x00000070U);
    LATTER_CHECK(fix.pixels == fb_hold_50);

    // uint32_t millis() wraparound past hold threshold: 0xFFFFFF00U -> 0x00000100U (elapsed=512ms) matches 1000U -> 1512U.
    touch_gesture() = TouchGestureState{};
    touch_gesture().begin(win_xs[2], by, 1000U, PageId::REMOTE, 0);
    touch_gesture().arm_long_press(WidgetId::MODE_BAR_SLOT_BASE + 2, 2);
    fix.fill(0U);
    frame_hits().clear();
    ui::mode_bar(fix.surf, SCREEN_CX, 5, -1, 0, theme_p, UiColor::WHITE,
                 noop_icon, nullptr, kMask, 1512U);
    const std::vector<uint16_t> fb_hold_wrap_ref = fix.pixels;

    touch_gesture() = TouchGestureState{};
    touch_gesture().begin(win_xs[2], by, 0xFFFFFF00U, PageId::REMOTE, 0);
    touch_gesture().arm_long_press(WidgetId::MODE_BAR_SLOT_BASE + 2, 2);
    fix.fill(0U);
    frame_hits().clear();
    ui::mode_bar(fix.surf, SCREEN_CX, 5, -1, 0, theme_p, UiColor::WHITE,
                 noop_icon, nullptr, kMask, 0x00000100U);
    LATTER_CHECK(fix.pixels == fb_hold_wrap_ref);

    // Long-press fired turns full rim white.
    touch_gesture().mark_long_press_fired();
    fix.fill(0U);
    frame_hits().clear();
    ui::mode_bar(fix.surf, SCREEN_CX, 5, -1, 0, theme_p, UiColor::WHITE,
                 noop_icon, nullptr, kMask, 1500U);
    LATTER_CHECK(fix.pixels != fb_hold_50);

    // ui::draw_aa_arc rejects NaN in prog/r/thick/center with 0 pixels drawn.
    {
      const float qnan = std::numeric_limits<float>::quiet_NaN();
      fix.fill(0U);
      ui::draw_aa_arc(fix.surf, static_cast<float>(SCREEN_CX), static_cast<float>(SCREEN_CY),
                      30.0f, 3.0f, qnan, UiColor::WHITE, 255);
      ui::draw_aa_arc(fix.surf, static_cast<float>(SCREEN_CX), static_cast<float>(SCREEN_CY),
                      qnan, 3.0f, 0.5f, UiColor::WHITE, 255);
      ui::draw_aa_arc(fix.surf, static_cast<float>(SCREEN_CX), static_cast<float>(SCREEN_CY),
                      30.0f, qnan, 0.5f, UiColor::WHITE, 255);
      ui::draw_aa_arc(fix.surf, qnan, static_cast<float>(SCREEN_CY),
                      30.0f, 3.0f, 0.5f, UiColor::WHITE, 255);
      for (uint16_t px : fix.pixels) {
        LATTER_CHECK(px == 0U);
      }
    }

    touch_gesture() = saved_gest;
    mode_bar_anim() = saved_mode_anim;
  }

  // 4. Unified VolumePopoverGeom (Remote & Music) + RemoteDpadGeom across all 9 geometries.
  for (const auto &p : kAllNinePanels) {
    const int min_hit = mm_to_px_for(7.0f, p.ppi);
    const int dense_hit = min_row_hit_px_for(p.ppi);
    const auto ly = compute_panel_layout(
        p.w, p.h, p.round, p.wearable, p.ppi, p.corner_r, p.view_scale_pct, p.stationary);

    // 4a. D-120 / D-121 Frameless Round Floating Volume Orbs across all 9 geometries, bar counts (3 & 4), and cap combos.
    for (int bar_cnt : {3, 4}) {
      for (bool has_st : {true, false}) {
        for (bool has_mt : {true, false}) {
          if (!has_st && !has_mt) continue;
          for (bool has_hdr : {true, false}) {
            const VolumePopoverGeom pg = compute_volume_popover_geom(
                p.w, p.h, p.round, p.wearable, p.ppi, bar_cnt, has_st, has_mt, has_hdr,
                p.corner_r, p.view_scale_pct, p.stationary ? 1 : 0);
            const int raw_d = 2 * pg.orb_r + 1;
            const int raw_md = 2 * pg.mute_r + 1;
            LATTER_CHECK(raw_d >= dense_hit);
            LATTER_CHECK(raw_d + 2 * pg.orb_pad >= min_hit);
            if (!(p.w == 360 && p.h == 360)) {
              LATTER_CHECK(raw_d >= min_hit);
            }
            if (has_mt) {
              LATTER_CHECK(raw_md >= dense_hit);
              LATTER_CHECK(raw_md + 2 * pg.mute_pad >= min_hit);
            }
            if (has_st) {
              LATTER_CHECK(pg.up_cy + pg.orb_r < pg.down_cy - pg.orb_r);
            }
            if (has_mt && has_st) {
              LATTER_CHECK(pg.mute_r < pg.orb_r);
              LATTER_CHECK(pg.mute_cy + pg.mute_r + pg.mute_pad < pg.up_cy - pg.orb_r - pg.orb_pad);
            }
            LATTER_CHECK(pg.pop_x0 >= 0 && pg.pop_x0 + pg.pop_w <= p.w);
            LATTER_CHECK(pg.pop_y0 >= 0 && pg.pop_y0 + pg.pop_h <= pg.backdrop_y1);
            LATTER_CHECK(pg.backdrop_y1 <= ly.app_dock_y - ly.dock_hit_r - 2);

            auto check_orb_bezel = [&](int cy, int orb_rad) {
              const int rad = std::max(1, orb_rad - 2);
              const int diag = (rad * 707) / 1000;
              const int pts[8][2] = {
                  {pg.pop_cx - rad, cy}, {pg.pop_cx + rad, cy},
                  {pg.pop_cx, cy - rad}, {pg.pop_cx, cy + rad},
                  {pg.pop_cx - diag, cy - diag}, {pg.pop_cx + diag, cy - diag},
                  {pg.pop_cx - diag, cy + diag}, {pg.pop_cx + diag, cy + diag},
              };
              for (const auto &pt : pts) {
                LATTER_CHECK(is_inside_bezel_for(pt[0], pt[1], p.w, p.h, p.round, p.wearable, 0, p.corner_r));
              }
            };
            if (has_mt) check_orb_bezel(pg.mute_cy, pg.mute_r);
            if (has_st) {
              check_orb_bezel(pg.up_cy, pg.orb_r);
              check_orb_bezel(pg.down_cy, pg.orb_r);
            }
            if (has_hdr) {
              LATTER_CHECK(is_inside_bezel_for(pg.hdr_x, pg.hdr_cy, p.w, p.h, p.round, p.wearable, 4, p.corner_r));
            }

            const VolumePopoverWidgetIds wids_sets[2] = {
                VolumePopoverWidgetIds{WidgetId::REMOTE_VOL_BACKDROP, WidgetId::REMOTE_VOL_MUTE,
                                       WidgetId::REMOTE_VOL_UP, WidgetId::REMOTE_VOL_DOWN},
                VolumePopoverWidgetIds{WidgetId::MUSIC_TAKEOVER_BACKDROP, WidgetId::MUSIC_VOL_MUTE_BTN,
                                       WidgetId::MUSIC_VOL_UP_STEP, WidgetId::MUSIC_VOL_DOWN_STEP},
            };
            for (const auto &wids : wids_sets) {
              FrameHitTable pht{};
              register_volume_popover_hits(pht, pg, wids);
              int mb_xs[kMaxDockSlots] = {};
              compute_mode_bar_slot_xs(bar_cnt, p.w, p.round, mb_xs,
                                       p.h, p.ppi, p.corner_r, p.view_scale_pct, p.stationary);
              const int mb_pad = std::max(dp_px_for(8, ly.scale_milli), ly.dock_hit_r - ly.dock_r);
              for (int s_i = 0; s_i < bar_cnt; ++s_i) {
                pht.add_circle(mb_xs[s_i], ly.app_dock_y, ly.dock_r,
                               static_cast<uint16_t>(WidgetId::MODE_BAR_SLOT_BASE + s_i),
                               kHitTap | kHitCircle,
                               static_cast<int16_t>(s_i), mb_pad);
              }
              for (uint8_t i = 0; i < pht.count; ++i) {
                const auto &a = pht.regions[i];
                LATTER_CHECK(a.x0 >= 0 && a.y0 >= 0 && a.x1 < p.w && a.y1 < p.h);
                for (uint8_t j = static_cast<uint8_t>(i + 1U); j < pht.count; ++j) {
                  const auto &b = pht.regions[j];
                  const bool xo = (a.x0 <= b.x1) && (b.x0 <= a.x1);
                  const bool yo = (a.y0 <= b.y1) && (b.y0 <= a.y1);
                  LATTER_CHECK(!(xo && yo));
                }
              }
              LATTER_CHECK((pht.find_by_id(wids.mute) != nullptr) == has_mt);
              LATTER_CHECK((pht.find_by_id(wids.vol_up) != nullptr) == has_st);
              LATTER_CHECK((pht.find_by_id(wids.vol_down) != nullptr) == has_st);
              LATTER_CHECK(pht.find_by_id(wids.backdrop) != nullptr);
            }
          }
        }
      }
    }

    // 4c. Canonical compute_remote_dpad_geom(UiDisplaySpec) across all 9 geometries.
    const UiDisplaySpec spec{p.w, p.h, p.ppi, p.round, p.corner_r, p.view_scale_pct, p.stationary};
    const RemoteDpadGeom dp = compute_remote_dpad_geom(spec);
    LATTER_CHECK(dp.cx == p.w / 2);
    LATTER_CHECK(dp.cy - dp.r_out - dp.outer_pad >= 0);
    LATTER_CHECK(dp.cy + dp.r_out + dp.outer_pad <= dp.mode_bar_top);
    LATTER_CHECK(dp.mode_bar_top <= ly.app_dock_y - ly.dock_hit_r);
    LATTER_CHECK(dp.r_out > dp.r_in && dp.r_in >= 34 && dp.ok_r >= 26);
    LATTER_CHECK(dp.show_header);
    if (dp.show_header) {
      LATTER_CHECK(dp.hdr_y > dp.cy + dp.r_out + dp.outer_pad && dp.hdr_y < dp.mode_bar_top);
    }
    if (p.w == 466 && p.h == 466 && p.round) {
      LATTER_CHECK(dp.r_out >= 130);
    }

    // 8-point rim bezel clearance check (every 45 deg at r_out).
    const int diag_r = (dp.r_out * 707 + 500) / 1000;
    const int rim_pts[8][2] = {
        {dp.cx, dp.cy - dp.r_out},
        {dp.cx + diag_r, dp.cy - diag_r},
        {dp.cx + dp.r_out, dp.cy},
        {dp.cx + diag_r, dp.cy + diag_r},
        {dp.cx, dp.cy + dp.r_out},
        {dp.cx - diag_r, dp.cy + diag_r},
        {dp.cx - dp.r_out, dp.cy},
        {dp.cx - diag_r, dp.cy - diag_r},
    };
    for (const auto &pt : rim_pts) {
      LATTER_CHECK(is_inside_bezel_for(pt[0], pt[1], p.w, p.h, p.round, p.wearable, 4, p.corner_r));
    }

    LATTER_CHECK(resolve_remote_dpad_widget(dp.cx, dp.cy, dp) == WidgetId::NONE);
    LATTER_CHECK(resolve_remote_dpad_widget(dp.cx, dp.cy - dp.arr_mid, dp) == WidgetId::REMOTE_DPAD_UP);
    LATTER_CHECK(resolve_remote_dpad_widget(dp.cx, dp.cy + dp.arr_mid, dp) == WidgetId::REMOTE_DPAD_DOWN);
    LATTER_CHECK(resolve_remote_dpad_widget(dp.cx - dp.arr_mid, dp.cy, dp) == WidgetId::REMOTE_DPAD_LEFT);
    LATTER_CHECK(resolve_remote_dpad_widget(dp.cx + dp.arr_mid, dp.cy, dp) == WidgetId::REMOTE_DPAD_RIGHT);
    LATTER_CHECK(resolve_remote_dpad_widget(dp.cx, dp.cy + dp.r_out + dp.outer_pad + 2, dp) == WidgetId::NONE);
  }

  // 4d. Edge-spec hardening for compute_remote_dpad_geom (tiny panels & header threshold).
  {
    const UiDisplaySpec tiny_spec{240, 240, 315, true, 120, 100, false};
    const RemoteDpadGeom tiny_dp = compute_remote_dpad_geom(tiny_spec);
    LATTER_CHECK(tiny_dp.r_out >= 1 && tiny_dp.r_in < tiny_dp.r_out && tiny_dp.ok_r < tiny_dp.r_in);
    LATTER_CHECK(tiny_dp.cy - tiny_dp.r_out - tiny_dp.outer_pad >= 0);
    LATTER_CHECK(tiny_dp.cy + tiny_dp.r_out + tiny_dp.outer_pad <= tiny_dp.mode_bar_top);

    const UiDisplaySpec thr_spec{240, 332, 165, false, 0, 100, false};
    const RemoteDpadGeom thr_dp = compute_remote_dpad_geom(thr_spec);
    const AutoFontSizes thr_fonts = compute_auto_font_sizes(thr_spec);
    if (thr_dp.show_header) {
      LATTER_CHECK(thr_dp.hdr_y - (thr_fonts.small + 1) / 2 >= thr_dp.cy + thr_dp.r_out + thr_dp.outer_pad);
      LATTER_CHECK(thr_dp.hdr_y < thr_dp.mode_bar_top);
    }
  }
}

void test_remote_compositor_invalidation_and_5s_auto_return() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  auto &rs = runtime_state();
  auto &rem = remote_state();
  rs.nav.gui_page = PageId::REMOTE;
  rs.nav.remote_subpage = RemoteSubpage::DPAD;
  rs.remote.active_slot = 0;
  rem = RemoteState{};
  rem.configured_count = 2;
  rem.vol_target_name = "Sonos Arc";
  rem.vol_pct = 42;
  rem.vol_caps = kRemVolSet | kRemVolStep | kRemVolMute;
  rem.vol_muted = false;
  rs.remote.slots = {
      {"remote.apple_tv", "Apple TV", false},
      {"media_player.tv", "Living Area TV", false},
  };
  rs.remote.vol_target_name = "Sonos Arc";
  rs.remote.vol_pct = 42;
  rs.remote.vol_caps = rem.vol_caps;
  rs.remote.vol_muted = false;

  UiFrameContext ctx{};
  ctx.now_ms = 10000U;

  // 1. On RemoteSubpage::DPAD (!dictation_active), feedback & pressed_wid stay banded
  //    (stable idle_state_sig; compute_live_sec_active marks feedback band on 1800ms expiry),
  //    while non-DPAD subpages (DEVICES) still mutate idle_state_sig.
  rs.nav.remote_subpage = RemoteSubpage::DPAD;
  rs.remote.action_feedback = "Up";
  rs.remote.feedback_timer = 10000U;
  ctx.now_ms = 11799U;
  const uint32_t sig_dpad_on = compute_idle_state_signature(ctx);
  ctx.now_ms = 11800U;
  const uint32_t sig_dpad_off = compute_idle_state_signature(ctx);
  LATTER_CHECK(sig_dpad_on == sig_dpad_off);
  rs.nav.remote_subpage = RemoteSubpage::DEVICES;
  ctx.now_ms = 11799U;
  const uint32_t sig_fb_on = compute_idle_state_signature(ctx);
  ctx.now_ms = 11800U;
  const uint32_t sig_fb_off = compute_idle_state_signature(ctx);
  LATTER_CHECK(sig_fb_on != sig_fb_off);

  // 2. pressed_wid mutates idle_state_sig on non-DPAD and stays banded-stable on DPAD
  rs.remote.action_feedback.clear();
  touch_gesture() = TouchGestureState{};
  const uint32_t sig_dev_idle = compute_idle_state_signature(ctx);
  touch_gesture().pressed_wid = WidgetId::REMOTE_SLOT_CARD;
  LATTER_CHECK(compute_idle_state_signature(ctx) != sig_dev_idle);
  touch_gesture().pressed_wid = WidgetId::NONE;
  LATTER_CHECK(compute_idle_state_signature(ctx) == sig_dev_idle);
  rs.nav.remote_subpage = RemoteSubpage::DPAD;
  const uint32_t sig_dpad_idle = compute_idle_state_signature(ctx);
  touch_gesture().pressed_wid = WidgetId::REMOTE_DPAD_UP;
  LATTER_CHECK(compute_idle_state_signature(ctx) == sig_dpad_idle);
  touch_gesture().pressed_wid = WidgetId::NONE;

  rs.nav.remote_subpage = RemoteSubpage::VOLUME;
  rs.remote.vol_subpage_enter_ms = 20000U;
  const int sub_vol = compute_active_subpage_id(rs);
  const uint32_t sig_vol_42 = compute_idle_state_signature(ctx);
  rs.remote.vol_pct = 55;
  LATTER_CHECK(compute_idle_state_signature(ctx) == sig_vol_42);
  rs.remote.vol_muted = true;
  const uint32_t sig_vol_muted = compute_idle_state_signature(ctx);
  rs.remote.vol_muted = false;
  LATTER_CHECK(sig_vol_muted != compute_idle_state_signature(ctx));

  // 2b. DirtyBandTracker uses partial remote_volume_dirty_band (!is_full()) on vol_pct updates
  dirty_band() = DirtyBandTracker{};
  rs.remote.vol_pct = 42;
  LATTER_CHECK(dirty_band().begin_frame(
      PageId::REMOTE, sub_vol, 0U, true, 1200, compute_idle_state_signature(ctx), 100,
      compute_live_sec_active(ctx)));
  LATTER_CHECK(dirty_band().is_full());
  rs.remote.vol_pct = 55;
  LATTER_CHECK(dirty_band().begin_frame(
      PageId::REMOTE, sub_vol, 0U, false, 1200, compute_idle_state_signature(ctx), 100,
      compute_live_sec_active(ctx)));
  LATTER_CHECK(!dirty_band().is_full());

  // Also check -1 -> 0 availability transition triggers live update & subsequent 0 -> 15 stays partial
  dirty_band() = DirtyBandTracker{};
  rs.remote.vol_pct = -1;
  const uint32_t sig_vol_unk = compute_idle_state_signature(ctx);
  (void)dirty_band().begin_frame(
      PageId::REMOTE, sub_vol, 0U, true, 1200, sig_vol_unk, 100,
      compute_live_sec_active(ctx));
  rs.remote.vol_pct = 0;
  LATTER_CHECK(compute_idle_state_signature(ctx) != sig_vol_unk);
  const bool live_neg_to_0 = compute_live_sec_active(ctx);
  LATTER_CHECK(!live_neg_to_0);
  LATTER_CHECK(dirty_band().has_pending_band);
  const uint32_t sig_vol_0 = compute_idle_state_signature(ctx);
  LATTER_CHECK(dirty_band().begin_frame(
      PageId::REMOTE, sub_vol, 0U, false, 1200, sig_vol_0, 100, live_neg_to_0));
  rs.remote.vol_pct = 15;
  LATTER_CHECK(compute_idle_state_signature(ctx) == sig_vol_0);
  LATTER_CHECK(dirty_band().begin_frame(
      PageId::REMOTE, sub_vol, 0U, false, 1200, sig_vol_0, 100,
      compute_live_sec_active(ctx)));
  LATTER_CHECK(!dirty_band().is_full());

  // 3. step_250ms auto-returns VOLUME -> DPAD after 5000ms idle when !touch_gesture().active
  reset_ui_cadence();
  touch_gesture() = TouchGestureState{};
  touch_gesture().active = true;
  touch_gesture().start_page = PageId::REMOTE;
  touch_gesture().last_touch_ms = 24900U;
  rs.remote.vol_subpage_enter_ms = 20000U;
  auto out_held = step_ui_cadence_250ms(26000U, false, false, "", 0U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::VOLUME);
  (void)out_held;

  touch_gesture().active = false;
  touch_gesture().last_touch_ms = 25000U;
  rs.remote.vol_subpage_enter_ms = 25000U;
  auto out_4999 = step_ui_cadence_250ms(29999U, false, false, "", 0U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::VOLUME);
  LATTER_CHECK(!out_4999.schedule_disp_now);

  auto out_5000 = step_ui_cadence_250ms(30000U, false, false, "", 0U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);
  LATTER_CHECK(out_5000.schedule_disp_now);

  // 3b. step_250ms wraparound across 0xFFFFF800U -> 0x00000100U -> 0x00000B88U extends timer cleanly
  rs.nav.remote_subpage = RemoteSubpage::VOLUME;
  rs.remote.vol_subpage_enter_ms = 0xFFFFF800U;
  touch_gesture().active = false;
  touch_gesture().start_page = PageId::REMOTE;
  touch_gesture().last_touch_ms = 0x00000100U;
  auto out_wrap_ext = step_ui_cadence_250ms(0x00000B88U, false, false, "", 0U);
  LATTER_CHECK(rs.remote.vol_subpage_enter_ms == 0x00000100U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::VOLUME);
  LATTER_CHECK(!out_wrap_ext.schedule_disp_now);
  auto out_wrap_4999 = step_ui_cadence_250ms(0x00000100U + 4999U, false, false, "", 0U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::VOLUME);
  LATTER_CHECK(!out_wrap_4999.schedule_disp_now);
  auto out_wrap_5000 = step_ui_cadence_250ms(0x00000100U + 5000U, false, false, "", 0U);
  LATTER_CHECK(rs.nav.remote_subpage == RemoteSubpage::DPAD);
  LATTER_CHECK(out_wrap_5000.schedule_disp_now);

  // 4. rs.remote.mode_bar_win_start clears after reset_runtime_state()
  rs.nav.gui_page = PageId::REMOTE;
  rs.remote.mode_bar_win_start = 1;
  LATTER_CHECK(rs.remote.mode_bar_win_start == 1);
  reset_runtime_state();
  LATTER_CHECK(rs.remote.mode_bar_win_start == 0);

  // 5. Home idle signature tracks remote & cameras dock availability (live and cold-boot)
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  ctx.now_ms = 5000U;
  const uint32_t sig_home_none = compute_idle_state_signature(ctx);
  remote_state().cold_has_remote = true;
  const uint32_t sig_home_cold_rem = compute_idle_state_signature(ctx);
  LATTER_CHECK(sig_home_cold_rem != sig_home_none);
  cameras_state().cold_has_cameras = true;
  const uint32_t sig_home_both = compute_idle_state_signature(ctx);
  LATTER_CHECK(sig_home_both != sig_home_cold_rem);
  LATTER_CHECK(sig_home_both != sig_home_none);

  reset_runtime_state();
  touch_gesture() = TouchGestureState{};
  dirty_band() = DirtyBandTracker{};
}

void test_screensaver_and_clock_minute_rollover() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. DirtyBandTracker::begin_frame screensaver over Home Main promotes minute rollovers to full screen.
  {
    auto &db = dirty_band();
    db = DirtyBandTracker{};
    runtime_state().nav.gui_page = PageId::HOME;
    runtime_state().nav.home_subpage = HomeSubpage::MAIN;
    runtime_state().nav.home_dock_page = 0;
    const int home_sub = compute_active_subpage_id();
    constexpr uint32_t kSsSig = (1U << 3);
    constexpr int kHomeBandY1 = 160;
    constexpr int kMin55 = 21 * 60 + 55;
    constexpr int kMin56 = 21 * 60 + 56;
    constexpr int kMin57 = 21 * 60 + 57;
    constexpr int kMin58 = 21 * 60 + 58;

    LATTER_CHECK(db.begin_frame(PageId::HOME, home_sub, kSsSig, false, kMin55, 1U, kHomeBandY1, false));
    LATTER_CHECK(db.is_full() && db.band_y0() == 0 && db.band_y1() == SCREEN_H - 1);

    LATTER_CHECK(!db.begin_frame(PageId::HOME, home_sub, kSsSig, false, kMin55, 1U, kHomeBandY1, false));
    LATTER_CHECK(db.is_idle_skip());

    LATTER_CHECK(db.begin_frame(PageId::HOME, home_sub, kSsSig, false, kMin56, 1U, kHomeBandY1, false));
    LATTER_CHECK(db.is_full() && db.band_y0() == 0 && db.band_y1() == SCREEN_H - 1);

    // Pending band + minute rollover under screensaver over Home Main promotes to full screen.
    mark_dirty_band(10, 40);
    LATTER_CHECK(db.begin_frame(PageId::HOME, home_sub, kSsSig, false, kMin57, 1U, kHomeBandY1, false));
    LATTER_CHECK(db.is_full() && db.band_y0() == 0 && db.band_y1() == SCREEN_H - 1);

    // Pending band + minute rollover under screensaver over Music also promotes to full screen.
    LATTER_CHECK(db.begin_frame(PageId::MUSIC, 0, kSsSig, false, kMin57, 1U, kHomeBandY1, false));
    LATTER_CHECK(db.is_full());
    mark_dirty_band(10, 40);
    LATTER_CHECK(db.begin_frame(PageId::MUSIC, 0, kSsSig, false, kMin58, 1U, kHomeBandY1, false));
    LATTER_CHECK(db.is_full() && db.band_y0() == 0 && db.band_y1() == SCREEN_H - 1);

    // 2. Active Home Main (overlay_sig == 0U) keeps the localized [0 .. home_clock_band_y1] dirty band.
    db = DirtyBandTracker{};
    int exp_y0 = 0, exp_y1 = 0;
    DirtyBandTracker::align_band(0, kHomeBandY1, SCREEN_H, exp_y0, exp_y1);
    LATTER_CHECK(db.begin_frame(PageId::HOME, home_sub, 0U, false, kMin55, 1U, kHomeBandY1, false));
    LATTER_CHECK(db.is_full());
    LATTER_CHECK(db.begin_frame(PageId::HOME, home_sub, 0U, false, kMin56, 1U, kHomeBandY1, false));
    LATTER_CHECK(!db.is_full() && db.band_y0() == exp_y0 && db.band_y1() == exp_y1);

    // 3. Standalone Clock (PageId::CLOCK == 0) with live_sec_active == false updates full screen on minute rollover.
    db = DirtyBandTracker{};
    LATTER_CHECK(db.begin_frame(PageId::CLOCK, 0, 0U, false, kMin55, 1U, kHomeBandY1, false));
    LATTER_CHECK(db.is_full());
    LATTER_CHECK(!db.begin_frame(PageId::CLOCK, 0, 0U, false, kMin55, 1U, kHomeBandY1, false));
    LATTER_CHECK(db.is_idle_skip());
    LATTER_CHECK(db.begin_frame(PageId::CLOCK, 0, 0U, false, kMin56, 1U, kHomeBandY1, false));
    LATTER_CHECK(db.is_full() && db.band_y0() == 0 && db.band_y1() == SCREEN_H - 1);
  }

  // 4. End-to-end prepare_frame_plan + render_composed_frame pixel parity on Ambient Clock & Photo Frame.
  {
    reset_runtime_state();
    persisted_prefs() = PersistedDevicePrefs{};
    area_ctx_state() = AreaContextState{};
    weather_state() = WeatherState{};
    dirty_band() = DirtyBandTracker{};

    auto &rs = runtime_state();
    auto &prefs = persisted_prefs();
    auto &ws = weather_state();
    rs.nav.gui_page = PageId::HOME;
    rs.nav.home_subpage = HomeSubpage::MAIN;
    rs.nav.display_power_state = 1;
    rs.hw_usb_connected = true;
    rs.timers.slots[0].running = true;
    rs.timers.slots[0].remaining_sec = 45;
    prefs.weather_background = true;
    prefs.screensaver_style = 0U;  // "Clock Face"
    ws.temperature = 64.0f;
    ws.condition = "rainy";
    ws.sun_state = "below_horizon";

    std::vector<uint16_t> rolled_pixels;
    {
      HostSurfaceFixture fx{};
      fx.fill(0U);
      fx.ctx.panel_is_on = true;
      fx.ctx.now.year = 2026;
      fx.ctx.now.month = 11;
      fx.ctx.now.day_of_month = 30;
      fx.ctx.now.day_of_week = 2;
      fx.ctx.now.day_of_year = 334;
      fx.ctx.now.hour = 21;
      fx.ctx.now.minute = 55;
      fx.ctx.now.second = 0;
      fx.ctx.now.timestamp = 1796104500LL;
      fx.ctx.now_ms = 100000U;
      populate_frame_context_state(fx.ctx);

      FrameRenderPlan plan{};
      LATTER_CHECK(prepare_frame_plan(fx.ctx, plan));
      LATTER_CHECK(dirty_band().is_full() && plan.band_y0 == 0 && plan.band_y1 == SCREEN_H - 1);
      set_clip_y_band(plan.band_y0, plan.band_y1);
      frame_base_begin();
      render_composed_frame(fx.surf, fx.ctx, plan);
      reset_clip_y_band();

      // Same minute with active rainy weather + running timer on underlying Home must idle-skip cleanly.
      fx.ctx.now_ms += 1000U;
      fx.ctx.now.second = 1;
      fx.ctx.now.timestamp += 1;
      rs.timers.slots[0].remaining_sec = 44;
      populate_frame_context_state(fx.ctx);
      LATTER_CHECK(!prepare_frame_plan(fx.ctx, plan));
      LATTER_CHECK(!dirty_band().has_pending_band);

      // Underlying Clock (with seconds enabled) and Time Clock must not leak 1 Hz redraws into screensaver.
      rs.nav.gui_page = PageId::CLOCK;
      prefs.show_clock_seconds = true;
      LATTER_CHECK(!compute_live_sec_active(fx.ctx));
      rs.nav.gui_page = PageId::TIME;
      rs.nav.time_subpage = TimeSubpage::CLOCK;
      LATTER_CHECK(!compute_live_sec_active(fx.ctx));
      rs.nav.gui_page = PageId::HOME;
      rs.nav.home_subpage = HomeSubpage::MAIN;

      // Minute rollover 21:55 -> 21:56 must plan full screen and overwrite cleanly without top-edge distortion.
      fx.ctx.now_ms += 59000U;
      fx.ctx.now.minute = 56;
      fx.ctx.now.second = 0;
      fx.ctx.now.timestamp += 59;
      populate_frame_context_state(fx.ctx);
      LATTER_CHECK(prepare_frame_plan(fx.ctx, plan));
      LATTER_CHECK(dirty_band().is_full() && plan.band_y0 == 0 && plan.band_y1 == SCREEN_H - 1);
      set_clip_y_band(plan.band_y0, plan.band_y1);
      frame_base_begin();
      render_composed_frame(fx.surf, fx.ctx, plan);
      reset_clip_y_band();

      rolled_pixels = fx.pixels;
    }

    // Compare against a clean full-screen 21:56 render from a zeroed framebuffer.
    {
      HostSurfaceFixture ref{};
      ref.fill(0U);
      ref.ctx.panel_is_on = true;
      ref.ctx.now.year = 2026;
      ref.ctx.now.month = 11;
      ref.ctx.now.day_of_month = 30;
      ref.ctx.now.day_of_week = 2;
      ref.ctx.now.day_of_year = 334;
      ref.ctx.now.hour = 21;
      ref.ctx.now.minute = 56;
      ref.ctx.now.second = 0;
      ref.ctx.now.timestamp = 1796104560LL;
      ref.ctx.now_ms = 160000U;
      populate_frame_context_state(ref.ctx);
      dirty_band() = DirtyBandTracker{};
      FrameRenderPlan ref_plan{};
      LATTER_CHECK(prepare_frame_plan(ref.ctx, ref_plan));
      LATTER_CHECK(dirty_band().is_full() && ref_plan.band_y0 == 0 && ref_plan.band_y1 == SCREEN_H - 1);
      set_clip_y_band(ref_plan.band_y0, ref_plan.band_y1);
      frame_base_begin();
      render_composed_frame(ref.surf, ref.ctx, ref_plan);
      reset_clip_y_band();
      LATTER_CHECK(rolled_pixels == ref.pixels);
    }

    // Bedtime Ambient Clock stays visibly legible (non-black) even under 1% Desk sub-floor gain (42/256).
    {
      HostSurfaceFixture bt{};
      bt.fill(0U);
      prefs.bedtime_active = true;
      prefs.bedtime_display = 1U;  // "Ambient Clock"
      prefs.clock_show_alarm = true;
      prefs.alarm_count = 1U;
      prefs.alarms[0] = PersistedAlarmPref{7, 0, true, 0};
      display_lifecycle().on_enter_screensaver(
          170000U, rs.nav.display_power_state, rs.nav.sleep_start_time, rs.nav.standby_entered_ms, false);
      rs.nav.subfloor_gain_q8 = 42U;
      bt.ctx.panel_is_on = true;
      bt.ctx.now.year = 2026;
      bt.ctx.now.month = 11;
      bt.ctx.now.day_of_month = 30;
      bt.ctx.now.day_of_week = 2;
      bt.ctx.now.day_of_year = 334;
      bt.ctx.now.hour = 21;
      bt.ctx.now.minute = 56;
      bt.ctx.now.second = 0;
      bt.ctx.now.timestamp = 1796104560LL;
      bt.ctx.now_ms = 170000U;
      populate_frame_context_state(bt.ctx);
      dirty_band() = DirtyBandTracker{};
      FrameRenderPlan bt_plan{};
      LATTER_CHECK(prepare_frame_plan(bt.ctx, bt_plan));
      set_clip_y_band(bt_plan.band_y0, bt_plan.band_y1);
      frame_base_begin();
      render_composed_frame(bt.surf, bt.ctx, bt_plan);
      reset_clip_y_band();
      size_t lit_px = 0U;
      for (uint16_t px : bt.pixels) {
        if (px != 0U) ++lit_px;
      }
      LATTER_CHECK(lit_px > 50U);
      rs.nav.subfloor_gain_q8 = 256U;
      prefs.bedtime_active = false;
      display_lifecycle().reset();
      rs.nav.display_power_state = 1;
    }

    // Photo Frame with clock enabled updates full screen on minute rollover; with clock disabled idle-skips.
    {
      HostSurfaceFixture pf{};
      std::vector<uint16_t> photo_art(16U * 16U, encode_hw_rgb565(UiColor{40, 80, 120}));
      prefs.screensaver_style = 1U;  // "Photo Frame"
      prefs.screensaver_photo_clock = true;
      area_ctx_state().screensaver_photo_url = "http://ha.local/p.jpg";
      pf.ctx.panel_is_on = true;
      pf.ctx.screensaver_photo_art = ArtImageView{photo_art.data(), 16, 16};
      pf.ctx.now.year = 2026;
      pf.ctx.now.month = 11;
      pf.ctx.now.day_of_month = 30;
      pf.ctx.now.day_of_week = 2;
      pf.ctx.now.day_of_year = 334;
      pf.ctx.now.hour = 21;
      pf.ctx.now.minute = 55;
      pf.ctx.now.second = 0;
      pf.ctx.now.timestamp = 1796104500LL;
      pf.ctx.now_ms = 200000U;
      populate_frame_context_state(pf.ctx);
      dirty_band() = DirtyBandTracker{};

      FrameRenderPlan plan{};
      LATTER_CHECK(prepare_frame_plan(pf.ctx, plan));
      LATTER_CHECK(dirty_band().is_full());

      pf.ctx.now_ms += 1000U;
      pf.ctx.now.second = 1;
      populate_frame_context_state(pf.ctx);
      LATTER_CHECK(!prepare_frame_plan(pf.ctx, plan));

      pf.ctx.now_ms += 59000U;
      pf.ctx.now.minute = 56;
      pf.ctx.now.second = 0;
      populate_frame_context_state(pf.ctx);
      LATTER_CHECK(prepare_frame_plan(pf.ctx, plan));
      LATTER_CHECK(dirty_band().is_full() && plan.band_y0 == 0 && plan.band_y1 == SCREEN_H - 1);

      prefs.screensaver_photo_clock = false;
      populate_frame_context_state(pf.ctx);
      LATTER_CHECK(prepare_frame_plan(pf.ctx, plan));  // state_changed redraws once to hide clock
      pf.ctx.now_ms += 60000U;
      pf.ctx.now.minute = 57;
      populate_frame_context_state(pf.ctx);
      LATTER_CHECK(!prepare_frame_plan(pf.ctx, plan));  // minute rollover idle-skips when photo clock is off
    }

    // D-119: Camera View screensaver — active/snapshot policy, corner clock minute rollover,
    // zero-camera fallback, and Bedtime override.
    {
      HostSurfaceFixture cv{};
      auto &cs = cameras_state();
      cs = CamerasState{};
      cs.records = {
          CameraRecord{"camera.front", "Front", "yard", 1U, ""},
          CameraRecord{"camera.back", "Back", "yard", 1U, ""},
      };
      cs.camera_stream_url = "http://ha.local/api/latter/camera_stream/dev?sig=1";
      cs.camera_snapshot_url = "http://ha.local/api/latter/camera/dev?sig=1";
      cs.camera_grid_url = "http://ha.local/api/latter/camera_grid/dev?sig=1";
      cs.screensaver_cameras = R"({"single":"camera.back","grid":["camera.front","camera.back"]})";
      prefs = PersistedDevicePrefs{};
      prefs.screensaver_style = static_cast<uint8_t>(ScreensaverStyle::CameraView);
      prefs.screensaver_camera_layout = static_cast<uint8_t>(ScreensaverCameraLayout::Grid);
      prefs.screensaver_camera_clock = true;
      prefs.camera_stream_mode = 0U;  // Auto
      rs.nav.display_power_state = 1;
      rs.hw_usb_connected = true;

      LATTER_CHECK(is_screensaver_camera_active(rs, prefs, cs, 300000U));
      LATTER_CHECK(!screensaver_camera_uses_snapshots(rs, prefs, cs));
      LATTER_CHECK(is_camera_stream_visible(rs, false, 300000U));

      // Battery unplug forces snapshot cadence on portable devices (stationary stays live)
      rs.hw_usb_connected = false;
      LATTER_CHECK(screensaver_camera_uses_snapshots(rs, prefs, cs) == (LATTER_IS_STATIONARY == 0));
      rs.hw_usb_connected = true;

      // Explicit Snapshots mode uses snapshots even when docked
      prefs.camera_stream_mode = 2U;
      LATTER_CHECK(screensaver_camera_uses_snapshots(rs, prefs, cs));
      prefs.camera_stream_mode = 0U;

      // Bedtime Mode overrides Camera View and stops stream visibility
      prefs.bedtime_active = true;
      LATTER_CHECK(!is_screensaver_camera_active(rs, prefs, cs, 300000U));
      LATTER_CHECK(!is_camera_stream_visible(rs, false, 300000U));
      prefs.bedtime_active = false;

      // Corner clock ON updates on minute rollover; corner clock OFF idle-skips minute rollover
      cv.ctx.panel_is_on = true;
      cv.ctx.now.year = 2026;
      cv.ctx.now.month = 12;
      cv.ctx.now.day_of_month = 12;
      cv.ctx.now.day_of_week = 7;
      cv.ctx.now.day_of_year = 346;
      cv.ctx.now.hour = 14;
      cv.ctx.now.minute = 10;
      cv.ctx.now.second = 0;
      cv.ctx.now.timestamp = 1797113400LL;
      cv.ctx.now_ms = 300000U;
      populate_frame_context_state(cv.ctx);
      dirty_band() = DirtyBandTracker{};

      FrameRenderPlan plan{};
      LATTER_CHECK(prepare_frame_plan(cv.ctx, plan));
      LATTER_CHECK(dirty_band().is_full());

      cv.ctx.now_ms += 1000U;
      cv.ctx.now.second = 1;
      populate_frame_context_state(cv.ctx);
      LATTER_CHECK(!prepare_frame_plan(cv.ctx, plan));

      cv.ctx.now_ms += 59000U;
      cv.ctx.now.minute = 11;
      cv.ctx.now.second = 0;
      populate_frame_context_state(cv.ctx);
      LATTER_CHECK(prepare_frame_plan(cv.ctx, plan));
      LATTER_CHECK(dirty_band().is_full());

      prefs.screensaver_camera_clock = false;
      populate_frame_context_state(cv.ctx);
      LATTER_CHECK(prepare_frame_plan(cv.ctx, plan));  // state_changed hides clock once
      cv.ctx.now_ms += 60000U;
      cv.ctx.now.minute = 12;
      populate_frame_context_state(cv.ctx);
      LATTER_CHECK(!prepare_frame_plan(cv.ctx, plan));  // minute rollover idle-skips when clock is off

      // Zero cameras falls back to Clock Face (is_screensaver_camera_active == false)
      cs.records.clear();
      LATTER_CHECK(!is_screensaver_camera_active(rs, prefs, cs, cv.ctx.now_ms));
      populate_frame_context_state(cv.ctx);
      LATTER_CHECK(prepare_frame_plan(cv.ctx, plan));  // state_changed transitions to Clock Face
    }

    reset_runtime_state();
    persisted_prefs() = PersistedDevicePrefs{};
    area_ctx_state() = AreaContextState{};
    cameras_state() = CamerasState{};
    weather_state() = WeatherState{};
    touch_gesture() = TouchGestureState{};
    dirty_band() = DirtyBandTracker{};
  }
}

void test_dirty_rect_list_and_xy_scissor() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. DirtyYBands: 2px alignment + overlap/adjacency collapse + 3rd-band minimal-gap merge
  {
    DirtyYBands db{};
    LATTER_CHECK(db.empty());
    db.add_raw(7, 22, 400);
    LATTER_CHECK(db.count == 1U);
    LATTER_CHECK(db.bands[0].y0 == 6 && db.bands[0].y1 == 23);

    // Adjacent band merges cleanly
    db.add_raw(24, 39, 400);
    LATTER_CHECK(db.count == 1U);
    LATTER_CHECK(db.bands[0].y0 == 6 && db.bands[0].y1 == 39);

    // Disjoint second band stays separate (count == 2)
    db.add_raw(300, 320, 400);
    LATTER_CHECK(db.count == 2U);
    LATTER_CHECK(db.bands[0].y0 == 6 && db.bands[0].y1 == 39);
    LATTER_CHECK(db.bands[1].y0 == 300 && db.bands[1].y1 == 321);

    // 3rd band close to band[0] merges [6..39] with [44..61] (gap=4) while keeping [300..321] disjoint!
    db.add_raw(44, 60, 400);
    LATTER_CHECK(db.count == 2U);
    LATTER_CHECK(db.bands[0].y0 == 6 && db.bands[0].y1 == 61);
    LATTER_CHECK(db.bands[1].y0 == 300 && db.bands[1].y1 == 321);
    LATTER_CHECK(db.intersects(50, 55));
    LATTER_CHECK(!db.intersects(100, 200));
    const DirtyYBand u = db.bounding_union();
    LATTER_CHECK(u.y0 == 6 && u.y1 == 321);
  }

  // 2. 1-Pass 2-Band Y-scissor enforcement: draws outside [b0_y0..b0_y1] U [b1_y0..b1_y1] leave sentinel untouched
  {
    HostSurfaceFixture fix{};
    const uint16_t sentinel = encode_hw_rgb565(UiColor(12, 34, 56));
    fix.fill(sentinel);
    const int b0_y0 = 24;
    const int b0_y1 = 71;
    const int b1_y0 = SCREEN_H - 80;
    const int b1_y1 = SCREEN_H - 25;
    set_frame_clip_y_bands(b0_y0, b0_y1, b1_y0, b1_y1, 2U);

    fill_rect_row_major(fix.surf, 0, 0, SCREEN_W, SCREEN_H, UiColor(240, 80, 40));
    fast_hline_blend(fix.surf, 0, SCREEN_W, (b0_y0 + b0_y1) / 2, UiColor(0, 200, 255), 180);
    render_mdi_icon(fix.surf, "mdi:home", SCREEN_CX, (b0_y0 + b0_y1) / 2, 36, UiColor(255, 255, 255), true);
    fast_print(fix.surf, SCREEN_CX, (b1_y0 + b1_y1) / 2, fix.ctx.font_small, UiColor(255, 255, 255),
               UiTextAlign::CENTER, "2-BAND SCISSOR");

    int b0_changed = 0;
    int b1_changed = 0;
    for (int y = 0; y < SCREEN_H; ++y) {
      const bool in_b0 = (y >= b0_y0 && y <= b0_y1);
      const bool in_b1 = (y >= b1_y0 && y <= b1_y1);
      for (int x = 0; x < SCREEN_W; ++x) {
        const uint16_t px = fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)];
        if (in_b0) {
          if (px != sentinel) ++b0_changed;
        } else if (in_b1) {
          if (px != sentinel) ++b1_changed;
        } else {
          LATTER_CHECK(px == sentinel);
        }
      }
    }
    LATTER_CHECK(b0_changed > 200 && b1_changed > 200);
    reset_clip_rect();
  }

  // 3. 1-Pass 2-Band render_composed_frame(): untouched middle gap + complete FrameHitTable in 1 pass
  {
    HostSurfaceFixture fix{};
    reset_runtime_state();
    dirty_band() = DirtyBandTracker{};
    auto &rs = runtime_state();
    rs.nav.gui_page = PageId::SYSTEM;
    rs.nav.system_menu_mode = SystemMenuMode::DASHBOARD;
    populate_frame_context_state(fix.ctx);

    FrameRenderPlan plan{};
    LATTER_CHECK(prepare_frame_plan(fix.ctx, plan));
    LATTER_CHECK(dirty_band().is_full());
    fix.fill(0U);
    render_composed_frame(fix.surf, fix.ctx, plan);
    const uint8_t full_hits = frame_hits().count;
    LATTER_CHECK(full_hits > 0U);

    // Poison framebuffer with sentinel, mark disjoint top + bottom bands, render ONCE
    const uint16_t sentinel = encode_hw_rgb565(UiColor(77, 11, 99));
    std::fill(fix.pixels.begin(), fix.pixels.end(), sentinel);
    mark_dirty_band(10, 50);
    mark_dirty_band(SCREEN_H - 60, SCREEN_H - 12);
    LATTER_CHECK(prepare_frame_plan(fix.ctx, plan));
    LATTER_CHECK(!dirty_band().is_full());
    LATTER_CHECK(plan.dirty_bands.count == 2U);
    render_composed_frame(fix.surf, fix.ctx, plan);
    LATTER_CHECK(frame_hits().count == full_hits);
    const int gap_y0 = static_cast<int>(plan.dirty_bands.bands[0].y1) + 1;
    const int gap_y1 = static_cast<int>(plan.dirty_bands.bands[1].y0) - 1;
    LATTER_CHECK(gap_y1 > gap_y0 + 32);
    for (int y = gap_y0; y <= gap_y1; ++y) {
      for (int x = 0; x < SCREEN_W; ++x) {
        LATTER_CHECK(fix.pixels[static_cast<size_t>(y) * SCREEN_W + static_cast<size_t>(x)] == sentinel);
      }
    }

    dirty_band() = DirtyBandTracker{};
    reset_runtime_state();
  }

  // 4. ExpandedSplitLayout 2-pane Master/Detail solver across Compact/Regular/Round vs Expanded tablets
  {
    const auto sp_round = compute_expanded_split_layout(
        UiDisplaySpec{466, 466, 331, true, 0, 0, false}, 60, 380);
    const auto sp_compact = compute_expanded_split_layout(
        UiDisplaySpec{320, 480, 165, false, 0, 0, false}, 56, 410);
    const auto sp_regular = compute_expanded_split_layout(
        UiDisplaySpec{720, 720, 254, false, 0, 0, true}, 72, 620);
    LATTER_CHECK(!sp_round.split_active && !sp_compact.split_active && !sp_regular.split_active);

    for (const auto &tab : {UiDisplaySpec{1024, 600, 170, false, 0, 0, true},
                            UiDisplaySpec{1280, 800, 149, false, 0, 0, true}}) {
      const auto sp = compute_expanded_split_layout(tab, 72, tab.h - 96);
      LATTER_CHECK(sp.split_active);
      LATTER_CHECK(sp.master_x0 >= 0 && sp.master_w >= 240);
      LATTER_CHECK(sp.gutter_px >= 12);
      LATTER_CHECK(sp.detail_x0 == sp.master_x0 + sp.master_w + sp.gutter_px);
      LATTER_CHECK(sp.detail_w > sp.master_w);
      LATTER_CHECK(sp.detail_x0 + sp.detail_w <= tab.w);
    }
  }
}

void test_alert_overlay_occludes_home_sky_cadence() {
  using namespace latter_ui;
  using namespace latter_core;

  reset_runtime_state();
  reset_ui_cadence();
  auto &rs = runtime_state();
  auto &prefs = persisted_prefs();
  prefs.weather_background = true;
  rs.hw_usb_connected = true;
  rs.nav.display_power_state = 0;
  rs.nav.gui_page = PageId::HOME;
  rs.nav.home_subpage = HomeSubpage::MAIN;
  weather_state().condition = "partlycloudy";
  weather_state().sun_state = "above_horizon";
  weather_state().temperature = 64.0f;

  bool act = false;
  LATTER_CHECK(trigger_alert_banner(
      "Doorbell Ringing", "Visitor at Front Door", "critical", 20,
      "http://10.0.20.10/api/latter/camera/test?entity_id=camera.front_door",
      21, 5000U, false, rs.alert, "camera.front_door", true, &act));
  LATTER_CHECK(act && rs.alert.active && rs.alert.is_critical());

  // Critical alert overlay must occlude Home live weather sky so step_20ms schedules
  // a full-screen critical pulse frame (never a clipped calm_home_sky_band!).
  record_ambient_frame_ms(4000U);
  last_disp_update_end_ms() = 4000U;
  const auto act20 = step_ui_cadence_20ms(
      5200U, /*panel_on=*/true, /*wallpaper_loaded=*/false,
      /*mww_running=*/false, /*va_running=*/false, /*tts_audio_active=*/false,
      /*speaker_audio_busy=*/false, kHomeActivityRotateMs);
  LATTER_CHECK(act20.anim_driving_disp);
  LATTER_CHECK(act20.schedule_anim_full);
  LATTER_CHECK(!act20.schedule_anim_band);

  // step_250ms must also treat rs.alert.active as occluding Home activity rotations
  const auto act250 = step_ui_cadence_250ms(
      8000U, /*wallpaper_loaded=*/false, /*va_running=*/false, "", kHomeActivityRotateMs);
  LATTER_CHECK(!act250.schedule_band_now && !act250.schedule_activity_rotate);

  reset_ui_cadence();
  reset_runtime_state();
}

void test_glass_alpha_binary_search_parity_and_cloud_stagger_schedule() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. Bit-exact parity between monotonicity-guarded binary search in glass_alpha_for_text()
  //    and the canonical linear scan across dark, bright, chromatic, and inverted inputs.
  auto ref_glass_alpha_for_text = [](UiColor tint, UiColor backdrop, UiColor text, int min_alpha_q8) -> int {
    const float raw_lt = relative_luminance(text);
    const float lt = (raw_lt < 0.18f) ? relative_luminance(kChromeMuted) : raw_lt;
    const int start_a = std::max(0, std::min(256, min_alpha_q8));
    for (int a = start_a; a < 256; a += 8) {
      if (contrast_ratio(lt, relative_luminance(mix_color_q8(backdrop, tint, a))) >= kGlassTextContrast) {
        return a;
      }
    }
    for (int a = start_a; a <= 248; a += 8) {
      if (contrast_ratio(lt, relative_luminance(mix_color_q8(backdrop, tint, a))) >= kGlassTextContrastMin) {
        return a;
      }
    }
    return 248;
  };

  const UiColor tints[] = {
      kChromeGlassTint, kChromeModalBg, UiColor{20, 34, 52}, UiColor{180, 40, 200},
      UiColor{20, 200, 30}, UiColor{220, 230, 245}, UiColor{0, 0, 0}, UiColor{255, 255, 255},
  };
  const UiColor backdrops[] = {
      UiColor{0, 0, 0}, UiColor{32, 48, 72}, UiColor{96, 110, 130}, UiColor{160, 175, 190},
      UiColor{245, 248, 255}, UiColor{255, 255, 255}, UiColor{255, 60, 40}, UiColor{40, 235, 120},
  };
  const UiColor texts[] = {
      UiColor{255, 255, 255}, kChromeGlassSheen, kChromeMuted, UiColor{40, 40, 40},
      UiColor{130, 130, 130}, UiColor{200, 210, 220},
  };
  const int mins[] = {-10, 0, 1, 64, 96, 104, 105, 116, 208, 240, 241, 248, 249, 255, 256, 300};
  for (const UiColor tint : tints) {
    for (const UiColor bg : backdrops) {
      for (const UiColor txt : texts) {
        for (int min_a : mins) {
          LATTER_CHECK(glass_alpha_for_text(tint, bg, txt, min_a) ==
                       ref_glass_alpha_for_text(tint, bg, txt, min_a));
        }
      }
    }
  }
  uint32_t rng = 0xCAFEBABEU;
  auto next_u8 = [&]() -> uint8_t {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return static_cast<uint8_t>(rng & 0xFFU);
  };
  for (int i = 0; i < 256; ++i) {
    const UiColor tint{next_u8(), next_u8(), next_u8()};
    const UiColor bg{next_u8(), next_u8(), next_u8()};
    const UiColor txt{next_u8(), next_u8(), next_u8()};
    const int min_a = static_cast<int>(next_u8()) - 8;
    LATTER_CHECK(glass_alpha_for_text(tint, bg, txt, min_a) ==
                 ref_glass_alpha_for_text(tint, bg, txt, min_a));
  }

  // 2. Staggered cloud baking forces <= 40 ms compositor follow-up even when battery motion has settled.
  {
    HostSurfaceFixture fix{};
    reset_runtime_state();
    auto &rs = runtime_state();
    auto &prefs = persisted_prefs();
    prefs.weather_background = true;
    rs.hw_usb_connected = false;
    rs.nav.display_power_state = 0;
    rs.nav.gui_page = PageId::HOME;
    rs.nav.home_subpage = HomeSubpage::MAIN;
    weather_state().condition = "partlycloudy";
    weather_state().sun_state = "above_horizon";
    weather_state().temperature = 64.0f;
    populate_frame_context_state(fix.ctx);
    fix.ctx.now_ms = 60000U;
    touch_gesture().last_touch_ms = 1000U;

    weather_cloud_cache_drop();
    set_cloud_bake_stagger_for_test(true);
    FrameRenderPlan plan{};
    dirty_band() = DirtyBandTracker{};
    LATTER_CHECK(prepare_frame_plan(fix.ctx, plan));
    LATTER_CHECK(plan.weather_sky_active);
    fix.fill(0U);
    render_composed_frame(fix.surf, fix.ctx, plan);
    LATTER_CHECK(weather_cloud_bake_pending());

    // Even if plan.weather_sky_stepping was false on Frame 1, post-frame schedule sees pending bakes
    // and requests a <= 40 ms follow-up tick to finish the remaining cloud archetypes.
    FrameRenderPlan settled_plan = plan;
    settled_plan.weather_sky_stepping = false;
    const PostFrameSchedule sched = compute_post_frame_schedule(fix.ctx, settled_plan);
    LATTER_CHECK((sched.weather_band || sched.weather_full) && sched.weather_gap_ms <= 40U);

    set_cloud_bake_stagger_for_test(false);
    weather_cloud_cache_drop();
    reset_runtime_state();
  }
}

static int g_custom_psram_evictor_calls = 0;
static void test_custom_psram_evictor() noexcept { ++g_custom_psram_evictor_calls; }

void test_relocated_ui_subfloor_sweep_and_cache_contracts() {
  using namespace latter_ui;
  using namespace latter_core;

  // 1. UI timeout ID isolation against core PanelDcs timeout
  static_assert(kTimeoutPanelDcsId != kTimeoutAsyncDrawId);
  static_assert(kTimeoutPanelDcsId != kTimeoutFbClearId);
  static_assert(kTimeoutPanelDcsId != kTimeoutWeatherStepId);
  static_assert(kTimeoutPanelDcsId != kTimeoutActivityRotateId);
  static_assert(kTimeoutPanelDcsId != kTimeoutTouchLongPressId);
  static_assert(kTimeoutPanelDcsId != kTimeoutMusicPeerBrowseId);
  static_assert(kTimeoutMusicPeerBrowseId != kTimeoutTouchLongPressId);

  // 2. ArtCanvasCache slot budget matrix
  static_assert(compute_art_cache_slot_budget(720, 720, 32, 6) == 6);
  static_assert(compute_art_cache_slot_budget(1024, 600, 32, 6) == 5);
  static_assert(compute_art_cache_slot_budget(1280, 800, 32, 6) == 3);
  static_assert(compute_art_cache_slot_budget(466, 466, 8, 1) == 1);
  static_assert(compute_art_cache_slot_budget(466, 466, 8, 2) == 2);
  static_assert(compute_art_cache_slot_budget(480, 480, 8, 3) == 2);
  static_assert(compute_art_cache_slot_budget(800, 480, 8, 3) == 1);

  // 3. Hybrid Ring, Chronograph & Live Weather animate smoothly on battery even with stale touch timestamps
  {
    reset_runtime_state();
    auto &rs = runtime_state();
    auto &prefs = persisted_prefs();
    prefs = PersistedDevicePrefs{};
    last_screen_wake_ms() = 1000U;
    last_user_touch_ms() = 1000U;
    const uint32_t stale_now = 90000U;
    LATTER_CHECK(clock_smooth_sweep_active(false, stale_now, 1000U,
                                           static_cast<uint8_t>(ClockFaceStyle::HybridRing), true));
    LATTER_CHECK(clock_smooth_sweep_active(false, stale_now, 1000U,
                                           static_cast<uint8_t>(ClockFaceStyle::Chronograph), true));
    LATTER_CHECK(!clock_smooth_sweep_active(false, stale_now, 1000U,
                                            static_cast<uint8_t>(ClockFaceStyle::HybridRing), false));
    LATTER_CHECK(!clock_smooth_sweep_active(false, stale_now, 1000U,
                                            static_cast<uint8_t>(ClockFaceStyle::MinimalDigital), true));

    prefs.screensaver_style = 0U;  // "Clock Face"
    prefs.bedtime_active = false;
    prefs.show_clock_seconds = true;
    prefs.screensaver_clock_face = static_cast<uint8_t>(ClockFaceStyle::HybridRing) + 1U;
    LATTER_CHECK(screensaver_clock_needs_anim_tick(prefs, rs, stale_now));
    prefs.screensaver_clock_face = static_cast<uint8_t>(ClockFaceStyle::Chronograph) + 1U;
    LATTER_CHECK(screensaver_clock_needs_anim_tick(prefs, rs, stale_now));
    weather_state().condition = "rainy";
    weather_state().sun_state = "above_horizon";
    prefs.screensaver_clock_face = static_cast<uint8_t>(ClockFaceStyle::LiveWeather) + 1U;
    LATTER_CHECK(screensaver_clock_needs_anim_tick(prefs, rs, stale_now));
    prefs.bedtime_active = true;
    LATTER_CHECK(!screensaver_clock_needs_anim_tick(prefs, rs, stale_now));
    reset_runtime_state();
  }

  // 4. Bezel SDF, row hit padding, FrameHitTable update-in-place, & UI frame context formatters
  {
    const auto &ly = layout();
    const int min_row_hit = min_row_hit_px_for(LATTER_PANEL_PPI);
    const int row_max_pad = std::max(0, (ly.list_stride - ly.list_h - 1) / 2);
    const int row_pad = std::min(row_max_pad, std::max(0, (min_row_hit - ly.list_h + 1) / 2));
    LATTER_CHECK(ly.list_h + 2 * row_pad >= min_row_hit);
    LATTER_CHECK(ly.list_stride > ly.list_h && ly.list_card_w > 0 && ly.list_card_w <= SCREEN_W);
    LATTER_CHECK(is_inside_bezel_for(SCREEN_CX, SCREEN_CY, SCREEN_W, SCREEN_H,
                                     LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, 5, LATTER_CORNER_R));

    FrameHitTable ht{};
    for (uint8_t i = 0; i < FrameHitTable::kMaxRegions; ++i) {
      ht.add_rect(i * 4, 10, 20, 20, static_cast<uint16_t>(100U + i), kHitTap, 0);
    }
    LATTER_CHECK(ht.count == FrameHitTable::kMaxRegions && ht.dropped_count == 0U);
    ht.add_rect(50, 80, 120, 44, 105U, kHitTap, 0, 8);
    const HitRegion *updated = ht.find_by_id_param(105U, 0);
    LATTER_CHECK(updated != nullptr && updated->x0 == 50 && updated->y0 == 80 && updated->hit_pad == 8);
    LATTER_CHECK(ht.dropped_count == 0U);
    ht.add_rect(10, 10, 20, 20, 999U, kHitTap, 0);
    LATTER_CHECK(ht.count == FrameHitTable::kMaxRegions && ht.dropped_count == 1U);

    LATTER_CHECK(std::fabs(weather_temp_to_fahrenheit(22.0f, "C") - 71.6f) < 0.05f);
    LATTER_CHECK(std::fabs(weather_temp_to_fahrenheit(22.0f, "°C") - 71.6f) < 0.05f);
    LATTER_CHECK(std::fabs(weather_temp_to_fahrenheit(72.0f, "F") - 72.0f) < 0.05f);

    char out[24]{};
    LATTER_CHECK(format_iso_time_with_offset("2026-07-15T13:45:00Z", false, -420, out, sizeof(out)));
    LATTER_CHECK(std::string_view(out) == "6:45 AM");
    LATTER_CHECK(format_iso_time_with_offset("2026-07-15T13:45:00.123456+00:00", true, -420, out, sizeof(out)));
    LATTER_CHECK(std::string_view(out) == "06:45");
    LATTER_CHECK(format_iso_time_with_offset("2026-11-21T16:30:00+02:00", true, -480, out, sizeof(out)));
    LATTER_CHECK(std::string_view(out) == "06:30");
    LATTER_CHECK(format_iso_time_with_offset("2026-11-21T06:52:00", false, -480, out, sizeof(out)));
    LATTER_CHECK(std::string_view(out) == "6:52 AM");
    LATTER_CHECK(!format_iso_time_with_offset("unavailable", true, 0, out, sizeof(out)));
  }

  // 5. 4x4 Bayer-dithered SWAR RGB565 scanline scaling, clip rect guard, frozen FrameHitTable & DirtyBandTracker
  {
    std::vector<uint16_t> fb(static_cast<size_t>(SCREEN_W) * 8U, 0x0000U);
    for (int mode : {1, 2, 3, 4}) {
      std::fill(fb.begin(), fb.end(), uint16_t{0x0000U});
      apply_subfloor_gain_rgb565_band(fb.data(), 0, 7, 42U, mode);
      for (uint16_t px : fb) LATTER_CHECK(px == 0x0000U);
    }

    auto bswap16 = [](uint16_t v) -> uint16_t { return static_cast<uint16_t>((v << 8) | (v >> 8)); };
    for (uint16_t gain : {uint16_t{1U}, uint16_t{42U}, uint16_t{128U}, uint16_t{255U}}) {
      for (uint16_t pure_ch : {uint16_t{0xF800U}, uint16_t{0x07E0U}, uint16_t{0x001FU}}) {
        std::fill(fb.begin(), fb.end(), pure_ch);
        apply_subfloor_gain_rgb565_band(fb.data(), 0, 3, gain, 1);
        for (int y = 0; y < 4; ++y) {
          for (int x = 0; x < 16; ++x) {
            const uint16_t out = fb[static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x)];
            LATTER_CHECK((out & static_cast<uint16_t>(~pure_ch)) == 0U);
          }
        }
      }
    }

    std::fill(fb.begin(), fb.end(), uint16_t{0xFFFFU});
    apply_subfloor_gain_rgb565_band(fb.data(), 0, 3, 42U, 1);
    int sum_r = 0, sum_g = 0, sum_b = 0;
    for (int y = 0; y < 4; ++y) {
      for (int x = 0; x < 4; ++x) {
        const uint16_t p = fb[static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x)];
        sum_r += (p >> 11) & 0x1F;
        sum_g += (p >> 5) & 0x3F;
        sum_b += p & 0x1F;
      }
    }
    LATTER_CHECK(std::fabs(static_cast<float>(sum_r) / 16.0f - (31.0f * 42.0f / 256.0f)) <= 0.25f);
    LATTER_CHECK(std::fabs(static_cast<float>(sum_g) / 16.0f - (63.0f * 42.0f / 256.0f)) <= 0.25f);
    LATTER_CHECK(std::fabs(static_cast<float>(sum_b) / 16.0f - (31.0f * 42.0f / 256.0f)) <= 0.25f);
    LATTER_CHECK(fb[static_cast<size_t>(4) * static_cast<size_t>(SCREEN_W)] == 0xFFFFU);

    std::vector<uint16_t> fb_sw(static_cast<size_t>(SCREEN_W) * 4U, 0xFFFFU);
    apply_subfloor_gain_rgb565_band(fb_sw.data(), 0, 3, 42U, 2);
    for (int y = 0; y < 4; ++y) {
      for (int x = 0; x < 16; ++x) {
        const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x);
        LATTER_CHECK(bswap16(fb_sw[idx]) == fb[idx]);
      }
    }

    std::vector<uint16_t> fb_clip(static_cast<size_t>(SCREEN_W) * 4U, 0xFFFFU);
    set_clip_y_band(1, 2);
    apply_subfloor_gain_rgb565_band(fb_clip.data(), 0, 3, 42U, 1);
    reset_clip_rect();
    for (int y = 0; y < 4; ++y) {
      for (int x = 0; x < SCREEN_W; ++x) {
        const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(SCREEN_W) + static_cast<size_t>(x);
        if (y < 1 || y > 2) {
          LATTER_CHECK(fb_clip[idx] == 0xFFFFU);
        } else {
          LATTER_CHECK(fb_clip[idx] == fb[idx]);
        }
      }
    }

    set_frame_clip_y_bands(10, 90);
    set_clip_y_band(30, 50);
    LATTER_CHECK(clip_y0() == 30 && clip_y1() == 50);
    {
      ScopedClipRect guard;
      reset_clip_rect();
      LATTER_CHECK(clip_y0() == 0 && clip_y1() == SCREEN_H - 1);
    }
    LATTER_CHECK(clip_y0() == 30 && clip_y1() == 50);
    reset_clip_rect();

    FrameHitTable fht{};
    fht.add_rect(10, 10, 40, 40, WidgetId::MUSIC_VOL_MUTE_BTN, kHitTap);
    LATTER_CHECK(fht.count == 1U && fht.find_by_id(WidgetId::MUSIC_VOL_MUTE_BTN) != nullptr);
    fht.clear_for_new_frame();
    LATTER_CHECK(fht.count == 0U);

    DirtyBandTracker dbt{};
    runtime_state().nav.subfloor_gain_q8 = 256U;
    runtime_state().nav.ui_dirty_full = false;
    LATTER_CHECK(dbt.begin_frame(1, 0, 0U, false, 1200, 77U, 100, false));
    LATTER_CHECK(dbt.is_full());
    dbt.mark_band(40, 80);
    LATTER_CHECK(dbt.begin_frame(1, 0, 0U, false, 1200, 77U, 100, false));
    LATTER_CHECK(!dbt.is_full() && dbt.band_y0() == 40 && dbt.band_y1() == 81);
    runtime_state().nav.subfloor_gain_q8 = 42U;
    dbt.mark_band(40, 80);
    LATTER_CHECK(dbt.begin_frame(1, 0, 0U, false, 1200, 77U, 100, false));
    LATTER_CHECK(dbt.is_full() && dbt.band_y0() == 0 && dbt.band_y1() == SCREEN_H - 1);
    dbt.mark_band(40, 80);
    LATTER_CHECK(dbt.begin_frame(1, 0, 0U, false, 1200, 77U, 100, false));
    LATTER_CHECK(!dbt.is_full() && dbt.band_y0() == 40 && dbt.band_y1() == 81);
    runtime_state().nav.subfloor_gain_q8 = 256U;
  }

  // 6. PSRAM cache evictor registry
  {
    g_custom_psram_evictor_calls = 0;
    LATTER_CHECK(register_psram_cache_evictor(&test_custom_psram_evictor));
    LATTER_CHECK(register_psram_cache_evictor(&test_custom_psram_evictor));  // idempotent deduplication
    evict_registered_psram_caches();
    LATTER_CHECK(g_custom_psram_evictor_calls == 1);
    evict_registered_psram_caches();
    LATTER_CHECK(g_custom_psram_evictor_calls == 2);
  }
}

}  // namespace

void run_ui_layout_compositor_tests() {
  test_ui_layout_hit_table_and_dirty_band();
  test_phase2_glass_and_scissor_compositor();
  test_frame_cadence_and_typed_prefs();
  test_custom_icon_tiers_and_d051();
  test_gui_standardization_d070();
  test_photo_frame_screensaver_day_night_sky_d067();
  test_landscape_geoms_psram_budget_and_utf8_probing();
  test_p4_dma_blit_calm_sky_and_dock_clip();
  test_optical_text_centering_and_bezel_safety();
  test_clean_sheet_scaling_9geom();
  test_aa_font_live_fb_blending_no_halo();
  test_horizontal_slider_dirty_bands();
  test_remote_mode_bar_and_shared_geoms_m2();
  test_remote_compositor_invalidation_and_5s_auto_return();
  test_screensaver_and_clock_minute_rollover();
  test_dirty_rect_list_and_xy_scissor();
  test_alert_overlay_occludes_home_sky_cadence();
  test_glass_alpha_binary_search_parity_and_cloud_stagger_schedule();
  test_relocated_ui_subfloor_sweep_and_cache_contracts();
}

}  // namespace latter_test
