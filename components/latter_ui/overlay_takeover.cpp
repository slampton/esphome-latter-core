#include "ui_compositor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace latter_ui {
using namespace latter_core;

uint32_t compute_takeover_signature(bool ota_in_progress, bool is_hibernating, bool panel_is_on,
                                    int display_power_state, bool alert_ringing, bool va_active,
                                    bool pin_pad_open, bool notif_active,
                                    bool shortcut_confirm_open,
                                    bool quick_actions_open,
                                    bool intercom_call) {
  uint32_t sig = 0U;
  if (ota_in_progress) sig |= (1U << 0);
  if (is_hibernating) sig |= (1U << 1);
  if (!panel_is_on) sig |= (1U << 2);
  sig |= (static_cast<uint32_t>(display_power_state & 0x07) << 3);
  if (alert_ringing) sig |= (1U << 6);
  if (va_active) sig |= (1U << 7);
  if (pin_pad_open) sig |= (1U << 8);
  if (notif_active) sig |= (1U << 9);
  if (shortcut_confirm_open) sig |= (1U << 10);
  if (quick_actions_open) sig |= (1U << 11);
  if (intercom_call) sig |= (1U << 12);
  return sig;
}

UiFrameContext &acquire_frame_context() {
  static UiFrameContext *s_ctx = new UiFrameContext{};
  *s_ctx = UiFrameContext{};
  return *s_ctx;
}

const SystemTakeoverState &acquire_takeover_state(const UiFrameContext &ctx) {
  static SystemTakeoverState *s_st = new SystemTakeoverState{};
  *s_st = SystemTakeoverState::from_context(ctx);
  return *s_st;
}

void render_alert_ringing_overlay(Rgb565Surface &it, const UiFrameContext &ctx,
                                  const SystemTakeoverState &st) {
  const bool pulse = ((st.now_ms / 250U) % 2U) != 0U;
  const UiColor alert_color = st.find_my_active
                                  ? st.col_white
                                  : (st.alarm_ringing ? ctx.col_red : ctx.theme_primary);
  const UiColor ring_c = pulse ? alert_color
                               : (st.find_my_active ? ctx.theme_primary : st.col_dark_gray);
  render_bezel_alert_border(it, st.cx, st.cy, ring_c);

  const auto &ly = layout();
  const int cta_h = action_pill_std_h(kUiScaleMilli);
  const int hdr_y = ly.hdr_y;
  const ContentBand band = ly.takeover_band(/*has_header=*/true);

  if (st.find_my_active) {
    const int base_r = std::max(32, SCREEN_MIN_R / 4);
    const uint32_t max_span = static_cast<uint32_t>(std::max(40, SCREEN_MIN_R - base_r - dp_px(16)));
    const int radar_r = base_r + static_cast<int>((st.now_ms / 8U) % max_span);
    fast_circle(it, st.cx, st.cy, radar_r, ctx.theme_primary);
    fast_circle(it, st.cx, st.cy, radar_r + 1, pulse ? st.col_white : ctx.col_silver);
    const int radar_r2 = base_r + static_cast<int>(((st.now_ms / 8U) + (max_span / 2U)) % max_span);
    fast_circle(it, st.cx, st.cy, radar_r2, ctx.col_silver);

    ui::shadow_print(it, st.cx, hdr_y, ctx.font_small,
                     pulse ? st.col_white : ctx.col_silver, UiTextAlign::CENTER, "LOCATING DEVICE");
    const int title_h = std::max(dp_px(26), kAutoFonts.date);
    const int sub_h = std::max(dp_px(18), kAutoFonts.small);
    const VStackItem items[4] = {
        {title_h, 0, -1},
        {title_h, dp_px(kGapTightDp), dp_px(2)},
        {sub_h, dp_px(kGapRelatedDp), dp_px(4)},
        {cta_h, dp_px(kGapActionDp), dp_px(kGapRelatedDp)},
    };
    const VStackLayout vs = solve_vstack(band.top, band.bot, items, 4, true, kVStackOpticalTopPct);

    ui::shadow_print(it, st.cx, vs.cy[0], ctx.font_date, st.col_white, UiTextAlign::CENTER, "LATTER");
    ui::shadow_print(it, st.cx, vs.cy[1], ctx.font_date, ctx.theme_primary, UiTextAlign::CENTER, "COMPANION");
    ui::shadow_print(it, st.cx, vs.cy[2], ctx.font_small, ctx.col_silver,
                     UiTextAlign::CENTER, "Acoustic Beacon Active");

    const int max_btn_w = std::min({ly.max_content_w(), ly.band_safe_span(vs.cy[3], cta_h, dp_px(18)), dp_px(240)});
    const int btn_w = ui::action_pill_fit_w("Tap to Dismiss", ctx.font_small, max_btn_w);
    ui::action_pill_centered(it, st.cx, btn_w, vs.cy[3], cta_h,
                             ctx.theme_primary, kChromeGlassTint,
                             "Tap to Dismiss", st.col_white, ctx.font_small,
                             WidgetId::ALERT_DISMISS_BTN, kHitTap, 0);
    return;
  }

  if (st.alarm_ringing) {
    ui::shadow_print(it, st.cx, hdr_y, ctx.font_small,
                     pulse ? ctx.col_red : st.col_white, UiTextAlign::CENTER, "ALARM RINGING");

    char cur_t_buf[16];
    std::snprintf(cur_t_buf, sizeof(cur_t_buf), "%s", kUnknownGlyph);
    char ampm_buf[8] = "";
    if (ctx.now.is_valid()) {
      format_time_hhmm(ctx.now.hour, ctx.now.minute, st.is_24h_format,
                       cur_t_buf, sizeof(cur_t_buf), ampm_buf);
    }
    const int time_h = std::max(dp_px(44), kAutoFonts.time);
    const int rec_h = std::max(dp_px(18), kAutoFonts.small);
    // Guarantee non-overlapping >= 7.0 mm touch rects between stacked Snooze and Dismiss pills (D-019 / D-132).
    const int pill_gap = std::max(dp_px(kGapRelatedDp), ly.min_hit_px() - cta_h + 4);
    const VStackItem items[4] = {
        {time_h, 0, -1},
        {rec_h, dp_px(kGapTightDp), dp_px(4)},
        {cta_h, dp_px(kGapActionDp), dp_px(kGapRelatedDp)},
        {cta_h, pill_gap, pill_gap},
    };
    const VStackLayout vs = solve_vstack(band.top, band.bot, items, 4, true, kVStackOpticalTopPct);

    ui::shadow_print(it, st.cx, vs.cy[0], ctx.font_time, st.col_white, UiTextAlign::CENTER, cur_t_buf);
    if (!st.is_24h_format && ampm_buf[0] != '\0') {
      int tw = 0, xo = 0, base = 0, th = 0;
      if (ctx.font_time != nullptr) ctx.font_time->measure(cur_t_buf, &tw, &xo, &base, &th);
      const int ap_x = st.cx + (tw / 2) + dp_px(10);
      ui::shadow_print(it, ap_x, vs.cy[0] + dp_px(15), ctx.font_small, ctx.col_silver,
                       UiTextAlign::CENTER_LEFT, ampm_buf);
    }

    const int r_idx = static_cast<int>(st.alarm_ringing_recurrence) & 3;
    static constexpr const char *kRecNames[4] = {"Daily", "Weekdays", "Weekends", "Once"};
    ui::shadow_print(it, st.cx, vs.cy[1], ctx.font_small, ctx.theme_primary,
                     UiTextAlign::CENTER, kRecNames[r_idx]);

    const int snz_max_w = std::min({ly.max_content_w(), ly.band_safe_span(vs.cy[2], cta_h, dp_px(18)), dp_px(232)});
    const int snz_w = ui::action_pill_fit_w("Snooze (+5m)", ctx.font_small, snz_max_w);
    ui::action_pill_centered(it, st.cx, snz_w, vs.cy[2], cta_h,
                             ctx.col_silver, kChromeGlassTint,
                             "Snooze (+5m)", st.col_white, ctx.font_small,
                             WidgetId::ALERT_SNOOZE_BTN, kHitTap, 0);

    const int dis_max_w = std::min({ly.max_content_w(), ly.band_safe_span(vs.cy[3], cta_h, dp_px(18)), dp_px(216)});
    const int dis_w = ui::action_pill_fit_w("Dismiss", ctx.font_small, dis_max_w);
    ui::action_pill_centered(it, st.cx, dis_w, vs.cy[3], cta_h,
                             ctx.col_red, ui::chrome_danger_bg(),
                             "Dismiss", st.col_white, ctx.font_small,
                             WidgetId::ALERT_DISMISS_BTN, kHitTap, 1);
    return;
  }

  ui::shadow_print(it, st.cx, hdr_y, ctx.font_small,
                   pulse ? ctx.theme_primary : st.col_white, UiTextAlign::CENTER, "TIMER EXPIRED");
  const int time_h = std::max(dp_px(44), kAutoFonts.time);
  const int lbl_h = std::max(dp_px(18), kAutoFonts.small);
  const VStackItem items[3] = {
      {time_h, 0, -1},
      {lbl_h, dp_px(kGapRelatedDp), dp_px(4)},
      {cta_h, dp_px(kGapActionDp), dp_px(kGapRelatedDp)},
  };
  const VStackLayout vs = solve_vstack(band.top, band.bot, items, 3, true, kVStackOpticalTopPct);

  ui::shadow_print(it, st.cx, vs.cy[0], ctx.font_time, st.col_white, UiTextAlign::CENTER, "00:00");
  const std::string t_lbl = st.va_timer_name.empty()
                                ? std::string("Time is up!")
                                : fit_text_to_width_font(st.va_timer_name.str(),
                                                         std::min(ly.max_content_w(), safe_span(vs.cy[1], 18)),
                                                         ctx.font_small);
  ui::shadow_print(it, st.cx, vs.cy[1], ctx.font_small, ctx.col_silver,
                   UiTextAlign::CENTER, t_lbl.c_str());

  const int btn_max_w = std::min({ly.max_content_w(), ly.band_safe_span(vs.cy[2], cta_h, dp_px(18)), dp_px(232)});
  const int btn_w = ui::action_pill_fit_w("Dismiss", ctx.font_small, btn_max_w);
  ui::action_pill_centered(it, st.cx, btn_w, vs.cy[2], cta_h,
                           ctx.theme_primary, kChromeGlassTint,
                           "Dismiss", st.col_white, ctx.font_small,
                           WidgetId::ALERT_DISMISS_BTN, kHitTap, 0);
}

namespace {

VStackLayout compute_intercom_active_call_vstack(int &out_title_h, int &out_dur_h,
                                                 int &out_sub_h, int &out_cta_h) noexcept {
  const auto &ly = layout();
  out_cta_h = action_pill_std_h(kUiScaleMilli);
  out_title_h = std::max(dp_px(26), kAutoFonts.date);
  out_dur_h = std::max(dp_px(34), kAutoFonts.chrono);
  out_sub_h = std::max(dp_px(18), kAutoFonts.small);
  const ContentBand band = ly.takeover_band(/*has_header=*/true);
  const VStackItem items[4] = {
      {out_title_h, 0, -1},
      {out_dur_h, dp_px(kGapTightDp), dp_px(4)},
      {out_sub_h, dp_px(kGapTightDp), dp_px(2)},
      {out_cta_h, dp_px(kGapActionDp), dp_px(kGapRelatedDp)},
  };
  return solve_vstack(band.top, band.bot, items, 4, true, kVStackOpticalTopPct);
}

}  // namespace

void intercom_call_duration_dirty_band(int &out_y0, int &out_y1) noexcept {
  int title_h = 0, dur_h = 0, sub_h = 0, cta_h = 0;
  const VStackLayout vs = compute_intercom_active_call_vstack(title_h, dur_h, sub_h, cta_h);
  const int half_h = (dur_h / 2) + dp_px(6);
  const int y0 = std::max(0, vs.cy[1] - half_h);
  const int y1 = std::min(SCREEN_H - 1, vs.cy[1] + half_h);
  out_y0 = y0 & ~1;
  out_y1 = std::min(SCREEN_H - 1, y1 | 1);
}

void render_intercom_call_overlay(Rgb565Surface &it, const UiFrameContext &ctx,
                                  const SystemTakeoverState &st) {
  const auto &ic = intercom_call_state();
  const auto &ly = layout();
  const bool pulse = ((st.now_ms / 280U) % 2U) != 0U;
  const int cta_h = action_pill_std_h(kUiScaleMilli);
  const int hdr_y = ly.hdr_y;
  const ContentBand band = ly.takeover_band(/*has_header=*/true);

  const std::string peer_label = !ic.peer_name.empty() ? ic.peer_name : std::string("Intercom");
  const int title_h = std::max(dp_px(26), kAutoFonts.date);
  const int sub_h = std::max(dp_px(18), kAutoFonts.small);

  if (ic.is_ringing_in()) {
    const UiColor ring_c = pulse ? ctx.col_green : ctx.theme_primary;
    render_bezel_alert_border(it, st.cx, st.cy, ring_c);
    ui::shadow_print(it, st.cx, hdr_y, ctx.font_small,
                     pulse ? ctx.col_green : st.col_white, UiTextAlign::CENTER, "INCOMING CALL");

    const int icon_r = ui::hero_icon_r(dp_px(56));
    const int icon_h = 2 * icon_r;
    const VStackItem items[4] = {
        {icon_h, 0, -1},
        {title_h, dp_px(kGapRelatedDp), dp_px(4)},
        {sub_h, dp_px(kGapTightDp), dp_px(2)},
        {cta_h, dp_px(kGapActionDp), dp_px(kGapRelatedDp)},
    };
    const VStackLayout vs = solve_vstack(band.top, band.bot, items, 4, true, kVStackOpticalTopPct);

    ui::draw_icon_intercom_handset(it, st.cx, vs.cy[0], icon_r,
                                   pulse ? ctx.col_green : ctx.col_white, true);

    const int name_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[1], title_h, dp_px(18)));
    const UiFontView name_font = ui::pick_fitting_font(
        peer_label.c_str(), name_max_w, ctx.font_date, ctx.font_btn_bold, ctx.font_small);
    const std::string fit_name = fit_text_to_width_font(peer_label, name_max_w, name_font);
    ui::shadow_print(it, st.cx, vs.cy[1], name_font, st.col_white, UiTextAlign::CENTER, fit_name.c_str());

    const std::string sub_txt = !ic.peer_area.empty()
                                    ? ic.peer_area
                                    : (ic.kind == "area" ? std::string("Area Intercom") : std::string("Two-Way Intercom"));
    const int sub_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[2], sub_h, dp_px(18)));
    const std::string fit_sub = fit_text_to_width_font(sub_txt, sub_max_w, ctx.font_small);
    ui::shadow_print(it, st.cx, vs.cy[2], ctx.font_small, ctx.col_silver, UiTextAlign::CENTER, fit_sub.c_str());

    const ui::ActionPillSpec btns[2] = {
        {"Answer", WidgetId::CALL_ANSWER_BTN, ctx.col_green, ui::chrome_card_bg_on(),
         st.col_white, 0, nullptr},
        {"Decline", WidgetId::CALL_DECLINE_BTN, ctx.col_red, ui::chrome_danger_bg(),
         st.col_white, 0, nullptr},
    };
    const int row_max_w = std::min({ly.max_content_w(340), ly.band_safe_span(vs.cy[3], cta_h, dp_px(16)), dp_px(320)});
    ui::action_pill_row(it, vs.cy[3], cta_h, row_max_w, dp_px(148), dp_px(10),
                        btns, 2, ctx.font_small, dp_px(14));
    return;
  }

  if (ic.is_ringing_out()) {
    const UiColor ring_c = pulse ? ctx.theme_primary : st.col_dark_gray;
    render_bezel_alert_border(it, st.cx, st.cy, ring_c);
    ui::shadow_print(it, st.cx, hdr_y, ctx.font_small,
                     pulse ? ctx.theme_primary : st.col_white, UiTextAlign::CENTER, "CALLING");

    const int icon_r = ui::hero_icon_r(dp_px(56));
    const int icon_h = 2 * icon_r;
    const VStackItem items[4] = {
        {icon_h, 0, -1},
        {title_h, dp_px(kGapRelatedDp), dp_px(4)},
        {sub_h, dp_px(kGapTightDp), dp_px(2)},
        {cta_h, dp_px(kGapActionDp), dp_px(kGapRelatedDp)},
    };
    const VStackLayout vs = solve_vstack(band.top, band.bot, items, 4, true, kVStackOpticalTopPct);

    ui::draw_icon_intercom_handset(it, st.cx, vs.cy[0], icon_r,
                                   pulse ? ctx.theme_primary : ctx.col_silver, true);

    const int name_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[1], title_h, dp_px(18)));
    const UiFontView name_font = ui::pick_fitting_font(
        peer_label.c_str(), name_max_w, ctx.font_date, ctx.font_btn_bold, ctx.font_small);
    const std::string fit_name = fit_text_to_width_font(peer_label, name_max_w, name_font);
    ui::shadow_print(it, st.cx, vs.cy[1], name_font, st.col_white, UiTextAlign::CENTER, fit_name.c_str());

    const std::string sub_txt = (ic.kind == "area")
                                    ? std::string("Ringing Area...")
                                    : (!ic.peer_area.empty() ? (ic.peer_area + " \xC2\xB7 Ringing...") : std::string("Ringing..."));
    const int sub_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[2], sub_h, dp_px(18)));
    const std::string fit_sub = fit_text_to_width_font(sub_txt, sub_max_w, ctx.font_small);
    ui::shadow_print(it, st.cx, vs.cy[2], ctx.font_small, ctx.col_silver, UiTextAlign::CENTER, fit_sub.c_str());

    const int max_btn_w = std::min({ly.max_content_w(), ly.band_safe_span(vs.cy[3], cta_h, dp_px(18)), dp_px(216)});
    const int btn_w = ui::action_pill_fit_w("Cancel", ctx.font_small, max_btn_w);
    ui::action_pill_centered(it, st.cx, btn_w, vs.cy[3], cta_h,
                             ctx.col_red, ui::chrome_danger_bg(),
                             "Cancel", st.col_white, ctx.font_small,
                             WidgetId::CALL_HANGUP_BTN, kHitTap, 0);
    return;
  }

  // Active two-way call (full-duplex hands-free or PTT)
  const bool talking_ptt = ic.is_ptt() && ic.talking;
  const UiColor ring_c = ic.muted ? ctx.col_gold : (talking_ptt ? ctx.col_red : ctx.col_green);
  render_bezel_alert_border(it, st.cx, st.cy, ring_c);

  const char *hdr_txt = ic.is_full_duplex()
                            ? "HANDS-FREE CALL"
                            : (talking_ptt ? "SPEAKING" : "INTERCOM CALL");
  ui::shadow_print(it, st.cx, hdr_y, ctx.font_small, st.col_white, UiTextAlign::CENTER, hdr_txt);

  const uint32_t elapsed_s =
      (ic.local_active_since_ms > 0U && st.now_ms >= ic.local_active_since_ms)
          ? ((st.now_ms - ic.local_active_since_ms) / 1000U)
          : 0U;
  char dur_buf[16];
  std::snprintf(dur_buf, sizeof(dur_buf), "%02u:%02u",
                static_cast<unsigned>(elapsed_s / 60U),
                static_cast<unsigned>(elapsed_s % 60U));

  int act_title_h = 0, dur_h = 0, act_sub_h = 0, act_cta_h = 0;
  const VStackLayout vs =
      compute_intercom_active_call_vstack(act_title_h, dur_h, act_sub_h, act_cta_h);

  const int name_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[0], act_title_h, dp_px(18)));
  const UiFontView name_font = ui::pick_fitting_font(
      peer_label.c_str(), name_max_w, ctx.font_date, ctx.font_btn_bold, ctx.font_small);
  const std::string fit_name = fit_text_to_width_font(peer_label, name_max_w, name_font);
  ui::shadow_print(it, st.cx, vs.cy[0], name_font, st.col_white, UiTextAlign::CENTER, fit_name.c_str());

  ui::shadow_print(it, st.cx, vs.cy[1], ctx.font_chrono_time, ring_c, UiTextAlign::CENTER, dur_buf);

  const char *mode_sub = ic.muted
                             ? "Microphone Muted"
                             : (ic.is_full_duplex()
                                    ? "Live Two-Way Audio"
                                    : (talking_ptt ? "Live Mic \xC2\xB7 Tap to Listen" : "Tap Speak to Talk"));
  const UiColor sub_c = ic.muted ? ctx.col_gold : (talking_ptt ? ctx.col_red : ctx.col_silver);
  const int sub_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[2], act_sub_h, dp_px(18)));
  const std::string fit_sub = fit_text_to_width_font(mode_sub, sub_max_w, ctx.font_small);
  ui::shadow_print(it, st.cx, vs.cy[2], ctx.font_small, sub_c, UiTextAlign::CENTER, fit_sub.c_str());

  ui::ActionPillSpec btns[2]{};
  if (ic.is_full_duplex()) {
    btns[0] = {ic.muted ? "Unmute" : "Mute", WidgetId::CALL_MUTE_BTN,
               ic.muted ? ctx.col_gold : ctx.theme_primary,
               ic.muted ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
               st.col_white, 0, nullptr};
  } else {
    btns[0] = {talking_ptt ? "Speaking" : "Speak", WidgetId::CALL_PTT_BTN,
               talking_ptt ? ctx.col_red : ctx.theme_primary,
               talking_ptt ? ui::chrome_danger_bg() : ui::chrome_card_bg_on(),
               st.col_white, 0, nullptr};
  }
  btns[1] = {"End", WidgetId::CALL_HANGUP_BTN, ctx.col_red, ui::chrome_danger_bg(),
             st.col_white, 0, nullptr};

  const int row_max_w = std::min({ly.max_content_w(340), ly.band_safe_span(vs.cy[3], act_cta_h, dp_px(16)), dp_px(320)});
  ui::action_pill_row(it, vs.cy[3], act_cta_h, row_max_w, dp_px(148), dp_px(10),
                      btns, 2, ctx.font_small, dp_px(14));
}

bool render_system_takeovers(Rgb565Surface &it, const UiFrameContext &ctx,
                             const SystemTakeoverState &st) {
  // 1. OTA Firmware Update In Progress
  if (st.ota_in_progress) {
    frame_base(it, st.col_bg);
    const auto &ly = layout();
    const int pct = std::clamp(st.ota_progress_pct, 0, 100);
    if constexpr (LATTER_ROUND_DISPLAY != 0) {
      const int r_in = std::max(24, SCREEN_MIN_R - dp_px(13));
      const int r_out = std::max(r_in + 4, SCREEN_MIN_R - dp_px(5));
      for (int i = 0; i < 100; ++i) {
        const float rad = (static_cast<float>(i) / 100.0f) * 2.0f * PI_F - HALF_PI_F;
        float s = 0.0f;
        float c = 1.0f;
        fast_sincos(rad, s, c);
        const UiColor tick_c = (i < pct) ? st.theme_primary : kChromeTrack;
        fast_line(it,
                  st.cx + static_cast<int>(std::lround(static_cast<float>(r_in) * c)),
                  st.cy + static_cast<int>(std::lround(static_cast<float>(r_in) * s)),
                  st.cx + static_cast<int>(std::lround(static_cast<float>(r_out) * c)),
                  st.cy + static_cast<int>(std::lround(static_cast<float>(r_out) * s)),
                  tick_c);
      }
    }
    const ContentBand band = ly.takeover_band(/*has_header=*/false);
    const int title_h = std::max(dp_px(24), kAutoFonts.date);
    const int prog_h = std::max(dp_px(44), kAutoFonts.time);
    const int status_h = std::max(dp_px(18), kAutoFonts.small);
    const int bar_h = std::max(8, dp_px(10));
    VStackItem items[4]{};
    int n = 0;
    items[n++] = {title_h, 0, -1};
    items[n++] = {prog_h, dp_px(kGapRelatedDp), dp_px(6)};
    items[n++] = {status_h, dp_px(kGapTightDp), dp_px(4)};
    if constexpr (LATTER_ROUND_DISPLAY == 0) {
      items[n++] = {bar_h, dp_px(kGapSectionDp), dp_px(12)};
    }
    const VStackLayout vs = solve_vstack(band.top, band.bot, items, n, true, kVStackOpticalTopPct);

    const int title_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[0], title_h, dp_px(22)));
    const UiFontView title_font = ui::pick_fitting_font(
        "FIRMWARE UPDATE", title_max_w, ctx.font_date, ctx.font_btn_bold, ctx.font_small);
    const std::string fit_title = fit_text_to_width_font("FIRMWARE UPDATE", title_max_w, title_font);
    fast_print(it, st.cx, vs.cy[0], title_font, st.col_white, UiTextAlign::CENTER, fit_title.c_str());

    char prog_buf[32];
    std::snprintf(prog_buf, sizeof(prog_buf), "%d%%", pct);
    fast_print(it, st.cx, vs.cy[1], ctx.font_time, st.col_white, UiTextAlign::CENTER, prog_buf);

    const char *status_msg = "Preparing flash...";
    if (pct >= 99) status_msg = "Rebooting device...";
    else if (pct >= 85) status_msg = "Verifying image...";
    else if (pct >= 10) status_msg = "Writing flash memory...";
    const int status_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[2], status_h, dp_px(22)));
    const std::string fit_status = fit_text_to_width_font(status_msg, status_max_w, ctx.font_small);
    fast_print(it, st.cx, vs.cy[2], ctx.font_small, st.col_slate, UiTextAlign::CENTER, fit_status.c_str());

    if constexpr (LATTER_ROUND_DISPLAY == 0) {
      const int bar_cy = vs.cy[3];
      const int bar_w = std::min({ly.max_content_w(300),
                                  ly.band_safe_span(bar_cy, bar_h, dp_px(24)),
                                  dp_px(280)});
      const int bar_x0 = st.cx - (bar_w / 2);
      const int bar_y0 = bar_cy - (bar_h / 2);
      const float bar_r = 0.5f * static_cast<float>(bar_h);
      fill_round_rect_aa(it, bar_x0, bar_y0, bar_w, bar_h, bar_r, kChromeTrack);
      const int bar_fill = (bar_w * pct) / 100;
      if (bar_fill >= bar_h) {
        fill_round_rect_aa(it, bar_x0, bar_y0, bar_fill, bar_h, bar_r, st.theme_primary);
      } else if (bar_fill > 0) {
        fill_round_rect_aa(it, bar_x0, bar_y0, std::min(bar_w, bar_h), bar_h, bar_r, st.theme_primary);
      }
    }
    return true;
  }

  // 2. Hibernation Shutdown Countdown
  if (st.is_hibernating) {
    frame_base(it, st.col_bg);
    const auto &ly = layout();
    const ContentBand band = ly.takeover_band(/*has_header=*/false);
    const int title_h = std::max(dp_px(24), kAutoFonts.date);
    const int sub_h = std::max(dp_px(18), kAutoFonts.small);
    if (st.hibernate_countdown_val > 0) {
      const int num_h = std::max(dp_px(34), kAutoFonts.chrono);
      const VStackItem items[3] = {
          {title_h, 0, -1},
          {num_h, dp_px(kGapRelatedDp), dp_px(6)},
          {sub_h, dp_px(kGapRelatedDp), dp_px(6)},
      };
      const VStackLayout vs = solve_vstack(band.top, band.bot, items, 3, true, kVStackOpticalTopPct);
      const int title_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[0], title_h, dp_px(20)));
      const UiFontView title_font = ui::pick_fitting_font(
          "HIBERNATING", title_max_w, ctx.font_date, ctx.font_btn_bold, ctx.font_small);
      fast_print(it, st.cx, vs.cy[0], title_font, st.col_white, UiTextAlign::CENTER, "HIBERNATING");
      char c_buf[16];
      std::snprintf(c_buf, sizeof(c_buf), "%d", st.hibernate_countdown_val);
      fast_print(it, st.cx, vs.cy[1], ctx.font_chrono_time, st.theme_primary, UiTextAlign::CENTER, c_buf);
      const int sub_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[2], sub_h, dp_px(20)));
      const std::string fit_sub = fit_text_to_width_font("Tap screen to stay awake", sub_max_w, ctx.font_small);
      fast_print(it, st.cx, vs.cy[2], ctx.font_small, st.col_slate, UiTextAlign::CENTER, fit_sub.c_str());
    } else {
      const VStackItem items[2] = {
          {title_h, 0, -1},
          {sub_h, dp_px(kGapRelatedDp), dp_px(6)},
      };
      const VStackLayout vs = solve_vstack(band.top, band.bot, items, 2, true, kVStackOpticalTopPct);
      const int title_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[0], title_h, dp_px(20)));
      const UiFontView title_font = ui::pick_fitting_font(
          "HIBERNATING", title_max_w, ctx.font_date, ctx.font_btn_bold, ctx.font_small);
      fast_print(it, st.cx, vs.cy[0], title_font, st.col_white, UiTextAlign::CENTER, "HIBERNATING");
      const int sub_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[1], sub_h, dp_px(20)));
      const std::string fit_sub = fit_text_to_width_font("Shutting down...", sub_max_w, ctx.font_small);
      fast_print(it, st.cx, vs.cy[1], ctx.font_small, st.col_slate, UiTextAlign::CENTER, fit_sub.c_str());
    }
    return true;
  }

  // 3. Panel Off / Standby: skip buffer writes until wake frame
  if (!st.panel_is_on || st.display_power_state == 2) {
    frame_base_skip();
    return true;
  }

  // 4. ALARM / TIMER RINGING TAKEOVER (Highest Active Priority — always above Call & Voice Assistant!)
  if (st.alarm_ringing || st.timer_ringing || st.find_my_active) {
    frame_base(it, st.col_bg);
    render_alert_ringing_overlay(it, ctx, st);
    return true;
  }

  // 4b. INTERCOM CALL TAKEOVER (Device / Area Incoming, Outgoing, Active Call)
  if (st.intercom_call_active) {
    frame_base(it, st.col_bg);
    render_intercom_call_overlay(it, ctx, st);
    return true;
  }

  // 5. VOICE ASSISTANT TAKEOVER (exempt during inline STT dictation)
  if (should_va_takeover_preempt(st.va_active, !st.va_status_text.empty(),
                                 st.inline_dictation_active, runtime_state().nav.gui_page)) {
    frame_base(it, st.col_bg);
    render_voice_assistant_overlay(it, st);
    return true;
  }

  // 6. 3-TIER SECURITY PIN PAD MODAL
  if (ui::pin_pad_state().open) {
    frame_base(it, st.col_bg);
    ui::pin_pad_modal(it, st.cx, st.now_ms, ctx.font_date, ctx.font_small,
                      st.theme_primary, st.col_white, st.col_slate, st.col_red);
    return true;
  }

  // 7. PUSH NOTIFICATION & DOORBELL CAMERA POPUP TAKEOVER
  if (st.notif_active) {
    const auto &rs = runtime_state();
    if (rs.cameras.doorbell_live_popup_active) {
      frame_base_skip();
    } else {
      frame_base(it, st.col_bg);
    }
    render_notification_overlay(it, ctx, st);
    return true;
  }

  // 8. SHORTCUT ENTITY ACTION CONFIRMATION MODAL
  if (shortcut_confirm_state().open) {
    const auto &sc = shortcut_confirm_state();
    frame_base(it, st.col_bg);
    const UiColor brd_c = sc.is_danger ? st.col_red : st.theme_primary;
    const UiColor bg_c = sc.is_danger ? ui::chrome_danger_bg() : ui::chrome_card_bg_off();
    ui::confirm_modal(it, st.cx, sc.title.c_str(), sc.line1.c_str(), sc.line2.c_str(),
                      "Cancel", sc.verb_btn.c_str(), brd_c, bg_c,
                      ctx.font_small, ctx.font_small,
                      st.col_white, st.col_slate,
                      WidgetId::CONFIRM_CANCEL, WidgetId::CONFIRM_ACCEPT);
    return true;
  }

  // 9. QUICK ACTIONS OVERLAY (D-074)
  if (st.quick_actions_open) {
    render_quick_actions_overlay(it, ctx, st);
    return true;
  }

  // 10. DOCKED SCREENSAVER (Mode 1)
  // Each screensaver style paints its own background via frame_base() or skips via frame_base_skip().
  if (st.display_power_state == 1) {
    render_docked_screensaver(it, ctx, st);
    return true;
  }

  return false;
}

}  // namespace latter_ui
