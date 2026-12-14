#include "ui_compositor.h"
#include "ui_pages.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace latter_ui {
using namespace latter_core;

namespace {

#if LATTER_HAS_SPEAKER
void draw_qa_mute_icon(Rgb565Surface &it, int ix, int iy, int ir,
                       UiColor col, bool shadow, void *user_ctx) {
  const bool muted = (user_ctx != nullptr);
  ui::draw_icon_speaker(it, ix, iy, ir, col, !muted, shadow, muted);
}
#endif

}  // namespace

void render_quick_actions_overlay(Rgb565Surface &it, const UiFrameContext &ctx,
                                  const SystemTakeoverState &st) {
  const auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &ac = area_ctx_state();
  const auto &ly = layout();
  const int cx = st.cx;
  const int cy = st.cy;

  // Single backdrop paint respecting user-configured Day/Night Sky, Custom Wallpaper, or Solid Black.
  if (is_day_night_sky_wallpaper_url(ac.wallpaper_url)) {
    const auto &ws_qa = weather_state();
    if (has_known_day_night_phase(ws_qa.sun_state, ctx.now.is_valid(), ctx.now.hour)) {
      render_static_day_night_sky_base(
          it, cx, cy,
          resolve_day_night_sky_is_night(ws_qa.sun_state, ctx.now.is_valid(), ctx.now.hour));
    } else {
      frame_base(it, st.col_bg);
    }
  } else {
    const bool has_wall = (!ac.wallpaper_url.empty() &&
                           ac.wallpaper_url == rs.music.loaded_wallpaper_url &&
                           ctx.home_wallpaper_art.valid());
    render_page_wallpaper_base(it, ctx.home_wallpaper_art, has_wall, cx, st.col_bg);
  }

  render_page_header(it, cx, "QUICK ACTIONS", ctx.font_small);

  const auto bri = resolve_active_brightness_target(
      prefs, weather_state().sun_state, ctx.now.is_valid(),
      ctx.now.is_valid() ? ctx.now.hour : 12,
      ac.area_ambient_pct, rs.nav.ambient_bri_override_pct);

  char bri_ctx_buf[32];
  const char *bri_ctx_lbl = bri.context_label;
  if (bri.kind == ActiveBrightnessTargetKind::AMBIENT && !ac.area_lux_display.empty()) {
    std::snprintf(bri_ctx_buf, sizeof(bri_ctx_buf), "Ambient · %s lx", ac.area_lux_display.c_str());
    bri_ctx_lbl = bri_ctx_buf;
  }

  char sub_buf[64];
#if LATTER_HAS_BATTERY
  if (std::isnan(rs.hw_batt_level)) {
    std::snprintf(sub_buf, sizeof(sub_buf), "Battery · %s · %s", kUnknownGlyph, bri_ctx_lbl);
  } else {
    const int batt_pct = std::clamp(static_cast<int>(std::lround(rs.hw_batt_level)), 0, 100);
    const char *pwr_lbl = rs.hw_batt_charging ? "Charging" : (rs.hw_usb_connected ? "USB" : "Battery");
    std::snprintf(sub_buf, sizeof(sub_buf), "%s · %d%% · %s", pwr_lbl, batt_pct, bri_ctx_lbl);
  }
#else
  std::snprintf(sub_buf, sizeof(sub_buf), "Brightness: %s", bri_ctx_lbl);
#endif
  const int sub_max_w = std::min(ly.max_content_w(), std::max(120, ly.safe_span(ly.sub_hdr_y, 16)));
  const std::string fit_sub = fit_text_to_width_font(std::string(sub_buf), sub_max_w, ctx.font_small);
  render_sub_header(it, cx, fit_sub, ctx.font_small, st.col_slate);

  const int row_w = ly.list_card_w;
  const int row_h = ly.slot5_h;
  char buf[48];
  int slot_idx = 0;

#if LATTER_HAS_SPEAKER
  // Row 0: 1-tap Mute circle + Speaker Volume slider (0..100%)
  {
    const int vol_pct = std::clamp(ctx.spk_vol_pct, 0, 100);
    const bool muted = (vol_pct == 0);
    const int vol_y = ly.slot5_y(slot_idx++);
    const int mute_r = std::max(16, row_h / 2);
    const int mute_d = 2 * mute_r + 1;
    const int gap = std::max(6, dp_px(8));
    const int x0 = cx - row_w / 2;
    const int mute_cx = x0 + mute_r;
    const int sl_x0 = x0 + mute_d + gap;
    const int sl_w = std::max(dp_px(80), row_w - mute_d - gap);
    const int sl_cx = sl_x0 + sl_w / 2;

    ui::icon_circle_button(
        it, mute_cx, vol_y, mute_r,
        muted ? ui::chrome_danger_bg() : ui::chrome_card_bg_off(),
        muted ? st.col_red : ui::chrome_card_brd_on(),
        muted ? st.col_red : st.col_white,
        draw_qa_mute_icon, muted ? reinterpret_cast<void *>(1) : nullptr,
        WidgetId::QUICK_VOL_MUTE_BTN,
        kHitTap | kHitFocusSlot | kHitFocusCircle, 0, 0);

    if (muted) {
      std::snprintf(buf, sizeof(buf), "Volume: Muted");
    } else {
      std::snprintf(buf, sizeof(buf), "Volume: %d%%", vol_pct);
    }
    ui::slider_card_row(it, sl_cx, vol_y, sl_w, row_h, buf, vol_pct, 0, 100, true,
                        st.theme_primary, ui::chrome_card_brd_on(), ctx.font_small,
                        muted ? st.col_slate : st.col_white,
                        WidgetId::QUICK_VOL_SLIDER, 0);
  }
#endif

  // Context-Aware Brightness slider (1..100%)
  if (bri.kind == ActiveBrightnessTargetKind::BEDTIME) {
    std::snprintf(buf, sizeof(buf), "Bedtime Bri: %d%%", static_cast<int>(bri.pct));
  } else {
    std::snprintf(buf, sizeof(buf), "Brightness: %d%%", static_cast<int>(bri.pct));
  }
  ui::slider_card_row(it, cx, ly.slot5_y(slot_idx++), row_w, row_h, buf, static_cast<int>(bri.pct), 1, 100, true,
                      st.theme_primary, ui::chrome_card_brd_on(), ctx.font_small, st.col_white,
                      WidgetId::QUICK_BRI_SLIDER, static_cast<int16_t>(bri.kind));

  // Bedtime Mode toggle
  ui::toggle_card_row(it, cx, ly.slot5_y(slot_idx++), row_w, row_h, "Bedtime Mode", prefs.bedtime_active,
                      ctx.font_small, st.theme_primary, st.col_white, st.col_slate,
                      WidgetId::QUICK_BEDTIME_TOGGLE, 0);

  // Do Not Disturb toggle (D-074)
  ui::toggle_card_row(it, cx, ly.slot5_y(slot_idx++), row_w, row_h, "Do Not Disturb", prefs.do_not_disturb,
                      ctx.font_small, st.theme_primary, st.col_white, st.col_slate,
                      WidgetId::QUICK_DND_TOGGLE, 0);

  // Power Action CTA (canonical action pill)
  const int cta_y = ly.slot5_y(slot_idx);
  const int cta_h = std::min(row_h, action_pill_std_h(kUiScaleMilli));
#if LATTER_HAS_BATTERY
  const int hib_w = ui::action_pill_fit_w("Hibernate", ctx.font_small, row_w);
  ui::action_pill_centered(it, cx, hib_w, cta_y, cta_h,
                           st.col_red, ui::chrome_danger_bg(), "Hibernate", st.col_white,
                           ctx.font_small, WidgetId::QUICK_HIBERNATE_BTN, kHitTap | kHitFocusSlot);
#else
  if (prefs.screensaver_mode != static_cast<uint8_t>(ScreensaverMode::Never)) {
    const ui::ActionPillSpec pwr_pills[2] = {
        {"Screensaver", WidgetId::QUICK_SCREENSAVER_BTN, ui::chrome_card_brd_on(),
         ui::chrome_card_bg_off(), st.col_white, 0, nullptr},
        {"Screen Off", WidgetId::QUICK_SCREEN_OFF_BTN, st.theme_primary,
         ui::chrome_card_bg_off(), st.col_white, 0, nullptr},
    };
    ui::action_pill_row(it, cta_y, cta_h, row_w, action_pill_std_w(kUiScaleMilli), dp_px(12),
                        pwr_pills, 2, ctx.font_small, 14);
  } else {
    const int off_w = ui::action_pill_fit_w("Screen Off", ctx.font_small, row_w);
    ui::action_pill_centered(it, cx, off_w, cta_y, cta_h,
                             st.theme_primary, ui::chrome_card_bg_off(), "Screen Off", st.col_white,
                             ctx.font_small, WidgetId::QUICK_SCREEN_OFF_BTN, kHitTap | kHitFocusSlot);
  }
#endif

  render_back_button(it, cx, ctx.font_small, ly.back_y, "< Back", kPalSlate);
}

}  // namespace latter_ui
