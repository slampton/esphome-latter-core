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
                                    bool intercom_call,
                                    bool wifi_ap_setup_open) {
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
  if (wifi_ap_setup_open) sig |= (1U << 13);
  return sig;
}

UiFrameContext &acquire_frame_context() {
  static UiFrameContext s_ctx{};
  s_ctx = UiFrameContext{};
  return s_ctx;
}

const SystemTakeoverState &acquire_takeover_state(const UiFrameContext &ctx) {
  static SystemTakeoverState s_st{};
  s_st = SystemTakeoverState::from_context(ctx);
  return s_st;
}

namespace {

void draw_takeover_pill(Rgb565Surface &it, const UiFrameContext &ctx,
                        const SystemTakeoverState &st, int cy, int cta_h, int max_dp,
                        const char *label, UiColor brd_c, UiColor bg_c,
                        uint16_t wid, int16_t param = 0) {
  const auto &ly = layout();
  const int max_w = std::min({ly.max_content_w(), ly.band_safe_span(cy, cta_h, dp_px(18)), dp_px(max_dp)});
  const int btn_w = ui::action_pill_fit_w(label, ctx.font_small, max_w);
  ui::action_pill_centered(it, st.cx, btn_w, cy, cta_h, brd_c, bg_c,
                           label, st.col_white, ctx.font_small, wid, kHitTap, param);
}

}  // namespace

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

    draw_takeover_pill(it, ctx, st, vs.cy[3], cta_h, 240, "Tap to Dismiss",
                       ctx.theme_primary, kChromeGlassTint, WidgetId::ALERT_DISMISS_BTN);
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

    draw_takeover_pill(it, ctx, st, vs.cy[2], cta_h, 232, "Snooze (+5m)",
                       ctx.col_silver, kChromeGlassTint, WidgetId::ALERT_SNOOZE_BTN);
    draw_takeover_pill(it, ctx, st, vs.cy[3], cta_h, 216, "Dismiss",
                       ctx.col_red, ui::chrome_danger_bg(), WidgetId::ALERT_DISMISS_BTN, 1);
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

  draw_takeover_pill(it, ctx, st, vs.cy[2], cta_h, 232, "Dismiss",
                     ctx.theme_primary, kChromeGlassTint, WidgetId::ALERT_DISMISS_BTN);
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

  auto print_peer_and_sub = [&](int peer_y, int peer_h, int sub_y, int s_h,
                                const std::string &sub_txt, UiColor sub_col) {
    const int name_max_w = std::min(ly.max_content_w(), ly.band_safe_span(peer_y, peer_h, dp_px(18)));
    const UiFontView name_font = ui::pick_fitting_font(
        peer_label.c_str(), name_max_w, ctx.font_date, ctx.font_btn_bold, ctx.font_small);
    ui::shadow_print_fit(it, st.cx, peer_y, name_font, st.col_white, UiTextAlign::CENTER, peer_label, name_max_w);

    const int sub_max_w = std::min(ly.max_content_w(), ly.band_safe_span(sub_y, s_h, dp_px(18)));
    ui::shadow_print_fit(it, st.cx, sub_y, ctx.font_small, sub_col, UiTextAlign::CENTER, sub_txt, sub_max_w);
  };

  if (ic.is_ringing_in() || ic.is_ringing_out()) {
    const bool incoming = ic.is_ringing_in();
    const UiColor accent_c = incoming ? ctx.col_green : ctx.theme_primary;
    render_bezel_alert_border(it, st.cx, st.cy,
                              pulse ? accent_c : (incoming ? ctx.theme_primary : st.col_dark_gray));
    ui::shadow_print(it, st.cx, hdr_y, ctx.font_small,
                     pulse ? accent_c : st.col_white, UiTextAlign::CENTER,
                     incoming ? "INCOMING CALL" : "CALLING");

    const int icon_r = ui::hero_icon_r(dp_px(56));
    const VStackItem items[4] = {
        {2 * icon_r, 0, -1},
        {title_h, dp_px(kGapRelatedDp), dp_px(4)},
        {sub_h, dp_px(kGapTightDp), dp_px(2)},
        {cta_h, dp_px(kGapActionDp), dp_px(kGapRelatedDp)},
    };
    const VStackLayout vs = solve_vstack(band.top, band.bot, items, 4, true, kVStackOpticalTopPct);

    render_mdi_icon(it, "mdi:bullhorn", st.cx, vs.cy[0], std::max(12, 2 * icon_r),
                    pulse ? accent_c : (incoming ? ctx.col_white : ctx.col_silver),
                    true, "mdi:bullhorn");
    const std::string sub_txt =
        incoming
            ? (!ic.peer_area.empty()
                   ? ic.peer_area
                   : (ic.kind == "area" ? std::string("Area Intercom") : std::string("Two-Way Intercom")))
            : ((ic.kind == "area")
                   ? std::string("Ringing Area...")
                   : (!ic.peer_area.empty() ? (ic.peer_area + " \xC2\xB7 Ringing...") : std::string("Ringing...")));
    print_peer_and_sub(vs.cy[1], title_h, vs.cy[2], sub_h, sub_txt, ctx.col_silver);

    if (incoming) {
      const ui::ActionPillSpec btns[2] = {
          {"Answer", WidgetId::CALL_ANSWER_BTN, ctx.col_green, ui::chrome_card_bg_on(),
           st.col_white, 0, nullptr},
          {"Decline", WidgetId::CALL_DECLINE_BTN, ctx.col_red, ui::chrome_danger_bg(),
           st.col_white, 0, nullptr},
      };
      const int row_max_w = std::min({ly.max_content_w(340), ly.band_safe_span(vs.cy[3], cta_h, dp_px(16)), dp_px(320)});
      ui::action_pill_row(it, vs.cy[3], cta_h, row_max_w, dp_px(148), dp_px(10),
                          btns, 2, ctx.font_small, dp_px(14));
    } else {
      draw_takeover_pill(it, ctx, st, vs.cy[3], cta_h, 216, "Cancel",
                         ctx.col_red, ui::chrome_danger_bg(), WidgetId::CALL_HANGUP_BTN);
    }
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
      (ic.local_active_since_ms > 0U)
          ? (monotonic_elapsed_ms(st.now_ms, ic.local_active_since_ms) / 1000U)
          : 0U;
  char dur_buf[16];
  std::snprintf(dur_buf, sizeof(dur_buf), "%02u:%02u",
                static_cast<unsigned>(elapsed_s / 60U),
                static_cast<unsigned>(elapsed_s % 60U));

  int act_title_h = 0, dur_h = 0, act_sub_h = 0, act_cta_h = 0;
  const VStackLayout vs =
      compute_intercom_active_call_vstack(act_title_h, dur_h, act_sub_h, act_cta_h);

  ui::shadow_print(it, st.cx, vs.cy[1], ctx.font_chrono_time, ring_c, UiTextAlign::CENTER, dur_buf);
  const char *mode_sub = ic.muted
                             ? "Microphone Muted"
                             : (ic.is_full_duplex()
                                    ? "Live Two-Way Audio"
                                    : (talking_ptt ? "Live Mic \xC2\xB7 Tap to Listen" : "Tap Speak to Talk"));
  const UiColor sub_c = ic.muted ? ctx.col_gold : (talking_ptt ? ctx.col_red : ctx.col_silver);
  print_peer_and_sub(vs.cy[0], act_title_h, vs.cy[2], act_sub_h, mode_sub, sub_c);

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
    const bool has_cd = (st.hibernate_countdown_val > 0);
    VStackItem items[3]{};
    int n = 0;
    items[n++] = {title_h, 0, -1};
    if (has_cd) {
      items[n++] = {std::max(dp_px(34), kAutoFonts.chrono), dp_px(kGapRelatedDp), dp_px(6)};
    }
    items[n++] = {sub_h, dp_px(kGapRelatedDp), dp_px(6)};
    const VStackLayout vs = solve_vstack(band.top, band.bot, items, n, true, kVStackOpticalTopPct);
    const int title_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[0], title_h, dp_px(20)));
    const UiFontView title_font = ui::pick_fitting_font(
        "HIBERNATING", title_max_w, ctx.font_date, ctx.font_btn_bold, ctx.font_small);
    fast_print(it, st.cx, vs.cy[0], title_font, st.col_white, UiTextAlign::CENTER, "HIBERNATING");
    if (has_cd) {
      char c_buf[16];
      std::snprintf(c_buf, sizeof(c_buf), "%d", st.hibernate_countdown_val);
      fast_print(it, st.cx, vs.cy[1], ctx.font_chrono_time, st.theme_primary, UiTextAlign::CENTER, c_buf);
    }
    const int sub_y = vs.cy[has_cd ? 2 : 1];
    const char *sub_msg = has_cd ? "Tap screen to stay awake" : "Shutting down...";
    const int sub_max_w = std::min(ly.max_content_w(), ly.band_safe_span(sub_y, sub_h, dp_px(20)));
    const std::string fit_sub = fit_text_to_width_font(sub_msg, sub_max_w, ctx.font_small);
    fast_print(it, st.cx, sub_y, ctx.font_small, st.col_slate, UiTextAlign::CENTER, fit_sub.c_str());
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

  // 9b. WI-FI AP CAPTIVE-PORTAL SETUP QR OVERLAY (Challenge 6b)
  if (st.display_power_state == 0 && st.wifi_ap_setup_open) {
    frame_base(it, st.col_bg);
    render_wifi_ap_setup_overlay(it, ctx, st);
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

namespace {

inline uint8_t qr_gf_mul(uint8_t a, uint8_t b) noexcept {
  uint8_t p = 0U;
  for (int i = 0; i < 8; ++i) {
    if ((b & 1U) != 0U) p ^= a;
    const uint8_t hi = static_cast<uint8_t>(a & 0x80U);
    a = static_cast<uint8_t>(a << 1U);
    if (hi != 0U) a ^= 0x1DU;  // x^8 + x^4 + x^3 + x^2 + 1 (0x11D)
    b >>= 1U;
  }
  return p;
}

inline bool qr_mask_bit(int mask, int x, int y) noexcept {
  switch (mask & 7) {
    case 0: return ((x + y) & 1) == 0;
    case 1: return (y & 1) == 0;
    case 2: return (x % 3) == 0;
    case 3: return ((x + y) % 3) == 0;
    case 4: return (((y / 2) + (x / 3)) & 1) == 0;
    case 5: return ((x * y) % 2 + (x * y) % 3) == 0;
    case 6: return (((x * y) % 2 + (x * y) % 3) & 1) == 0;
    default: return ((((x + y) & 1) + (x * y) % 3) & 1) == 0;
  }
}

void qr_write_format_bits(QrCodeMatrix &m, int mask) noexcept {
  const int sz = m.size;
  const uint16_t d = static_cast<uint16_t>((1U << 3U) | (static_cast<uint16_t>(mask) & 7U));  // ECC L = 01
  uint16_t rem = static_cast<uint16_t>(d << 10U);
  for (int i = 14; i >= 10; --i) {
    if ((rem & (1U << i)) != 0U) rem ^= static_cast<uint16_t>(0x537U << (i - 10));
  }
  const uint16_t fmt = static_cast<uint16_t>(((d << 10U) | rem) ^ 0x5412U);
  auto fbit = [&](int idx) noexcept -> bool { return ((fmt >> idx) & 1U) != 0U; };

  static constexpr int8_t kTlX[15] = {8, 8, 8, 8, 8, 8, 8, 8, 7, 5, 4, 3, 2, 1, 0};
  static constexpr int8_t kTlY[15] = {0, 1, 2, 3, 4, 5, 7, 8, 8, 8, 8, 8, 8, 8, 8};
  for (int i = 0; i < 15; ++i) {
    m.set(kTlX[i], kTlY[i], fbit(i));
  }
  for (int i = 0; i < 8; ++i) {
    m.set(sz - 1 - i, 8, fbit(i));
  }
  for (int i = 8; i < 15; ++i) {
    m.set(8, sz - 15 + i, fbit(i));
  }
  m.set(8, sz - 8, true);
}

int qr_score_penalty(const QrCodeMatrix &m) noexcept {
  const int sz = m.size;
  int pen = 0;
  for (int y = 0; y < sz; ++y) {
    int run = 1;
    bool prev = m.dark(0, y);
    for (int x = 1; x < sz; ++x) {
      const bool cur = m.dark(x, y);
      if (cur == prev) {
        ++run;
      } else {
        if (run >= 5) pen += 3 + (run - 5);
        run = 1;
        prev = cur;
      }
    }
    if (run >= 5) pen += 3 + (run - 5);
  }
  for (int x = 0; x < sz; ++x) {
    int run = 1;
    bool prev = m.dark(x, 0);
    for (int y = 1; y < sz; ++y) {
      const bool cur = m.dark(x, y);
      if (cur == prev) {
        ++run;
      } else {
        if (run >= 5) pen += 3 + (run - 5);
        run = 1;
        prev = cur;
      }
    }
    if (run >= 5) pen += 3 + (run - 5);
  }
  for (int y = 0; y + 1 < sz; ++y) {
    for (int x = 0; x + 1 < sz; ++x) {
      const bool c = m.dark(x, y);
      if (m.dark(x + 1, y) == c && m.dark(x, y + 1) == c && m.dark(x + 1, y + 1) == c) {
        pen += 3;
      }
    }
  }
  return pen;
}

}  // namespace

size_t format_wifi_qr_payload(std::string_view ssid, std::string_view password,
                              char *out, size_t out_cap) noexcept {
  if (out == nullptr || out_cap < 24U) return 0U;
  size_t pos = 0U;
  auto push_ch = [&](char c) noexcept -> bool {
    if (pos + 1U >= out_cap) return false;
    out[pos++] = c;
    return true;
  };
  auto push_sv = [&](std::string_view sv) noexcept -> bool {
    for (char c : sv) {
      if (!push_ch(c)) return false;
    }
    return true;
  };
  auto push_escaped = [&](std::string_view sv) noexcept -> bool {
    for (char c : sv) {
      if (c == '\\' || c == ';' || c == ',' || c == ':' || c == '"') {
        if (!push_ch('\\')) return false;
      }
      if (!push_ch(c)) return false;
    }
    return true;
  };

  const std::string_view eff_ssid = ssid.empty() ? std::string_view("latter-device") : ssid;
  bool ok = push_sv("WIFI:S:") && push_escaped(eff_ssid);
  if (ok) {
    if (password.empty()) {
      ok = push_sv(";T:nopass;;");
    } else {
      ok = push_sv(";T:WPA;P:") && push_escaped(password) && push_sv(";;");
    }
  }
  if (!ok) {
    out[0] = '\0';
    return 0U;
  }
  out[pos] = '\0';
  return pos;
}

LATTER_NOINLINE bool encode_qr_code_l(std::string_view payload, QrCodeMatrix &out) noexcept {
  out = QrCodeMatrix{};
  struct QrVerSpec {
    uint8_t ver;
    uint8_t size;
    uint8_t data_cw;
    uint8_t ec_cw;
    uint8_t max_bytes;
  };
  static constexpr QrVerSpec kSpecs[5] = {
      {1U, 21U, 19U, 7U, 17U},
      {2U, 25U, 34U, 10U, 32U},
      {3U, 29U, 55U, 15U, 53U},
      {4U, 33U, 80U, 20U, 78U},
      {5U, 37U, 108U, 26U, 106U},
  };
  if (payload.empty() || payload.size() > 106U) return false;

  const QrVerSpec *spec = nullptr;
  for (const auto &sp : kSpecs) {
    if (payload.size() <= sp.max_bytes) {
      spec = &sp;
      break;
    }
  }
  if (spec == nullptr) return false;

  out.version = spec->ver;
  out.size = spec->size;
  const int sz = spec->size;

  // 1. Encode Byte-mode data codewords + Reed-Solomon ECC codewords (single RS block for V1-L..V5-L)
  uint8_t cw[134]{};
  int bit_pos = 0;
  auto put_bits = [&](uint32_t val, int nbits) noexcept {
    for (int i = nbits - 1; i >= 0; --i) {
      if (((val >> i) & 1U) != 0U) {
        cw[bit_pos >> 3] |= static_cast<uint8_t>(0x80U >> (bit_pos & 7));
      }
      ++bit_pos;
    }
  };
  put_bits(0x4U, 4);  // Byte mode (0100)
  put_bits(static_cast<uint32_t>(payload.size()), 8);
  for (unsigned char ch : payload) {
    put_bits(ch, 8);
  }
  const int max_data_bits = static_cast<int>(spec->data_cw) * 8;
  const int term_bits = std::min(4, max_data_bits - bit_pos);
  put_bits(0U, term_bits);
  while ((bit_pos & 7) != 0) put_bits(0U, 1);
  uint8_t pad_byte = 0xECU;
  for (int idx = (bit_pos >> 3); idx < spec->data_cw; ++idx) {
    cw[idx] = pad_byte;
    pad_byte = (pad_byte == 0xECU) ? 0x11U : 0xECU;
  }

  uint8_t gen[27]{};
  gen[0] = 1U;
  uint8_t root = 1U;
  for (int d = 0; d < spec->ec_cw; ++d) {
    for (int j = d + 1; j >= 1; --j) {
      gen[j] = gen[j - 1] ^ qr_gf_mul(gen[j], root);
    }
    gen[0] = qr_gf_mul(gen[0], root);
    root = qr_gf_mul(root, 0x02U);
  }
  uint8_t *ec = cw + spec->data_cw;
  for (int i = 0; i < spec->data_cw; ++i) {
    const uint8_t factor = cw[i] ^ ec[0];
    for (int j = 0; j + 1 < spec->ec_cw; ++j) ec[j] = ec[j + 1];
    ec[spec->ec_cw - 1] = 0U;
    if (factor != 0U) {
      for (int j = 0; j < spec->ec_cw; ++j) {
        ec[j] ^= qr_gf_mul(gen[spec->ec_cw - 1 - j], factor);
      }
    }
  }

  // 2. Mark & stamp all function patterns (finders, separators, timing, V2..V5 alignment, format slots)
  QrCodeMatrix func{};
  func.version = out.version;
  func.size = sz;
  auto set_fn = [&](int x, int y, bool dark_val) noexcept {
    if (x < 0 || y < 0 || x >= sz || y >= sz) return;
    func.set(x, y, true);
    out.set(x, y, dark_val);
  };
  auto stamp_finder = [&](int ox, int oy) noexcept {
    for (int dy = -1; dy <= 7; ++dy) {
      for (int dx = -1; dx <= 7; ++dx) {
        const bool in7 = (dx >= 0 && dx <= 6 && dy >= 0 && dy <= 6);
        const bool ring = in7 && (dx == 0 || dx == 6 || dy == 0 || dy == 6 ||
                                  (dx >= 2 && dx <= 4 && dy >= 2 && dy <= 4));
        set_fn(ox + dx, oy + dy, ring);
      }
    }
  };
  stamp_finder(0, 0);
  stamp_finder(sz - 7, 0);
  stamp_finder(0, sz - 7);

  for (int i = 8; i < sz - 8; ++i) {
    const bool tdark = ((i & 1) == 0);
    set_fn(i, 6, tdark);
    set_fn(6, i, tdark);
  }
  if (spec->ver >= 2U) {
    const int ac = sz - 7;
    for (int dy = -2; dy <= 2; ++dy) {
      for (int dx = -2; dx <= 2; ++dx) {
        const int cheb = std::max(std::abs(dx), std::abs(dy));
        set_fn(ac + dx, ac + dy, cheb != 1);
      }
    }
  }
  for (int i = 0; i <= 8; ++i) {
    if (i != 6) {
      func.set(8, i, true);
      func.set(i, 8, true);
    }
  }
  for (int i = 0; i < 8; ++i) {
    func.set(sz - 1 - i, 8, true);
    func.set(8, sz - 1 - i, true);
  }
  set_fn(8, sz - 8, true);

  // 3. Zig-zag bit placement
  const int total_bits = static_cast<int>(spec->data_cw + spec->ec_cw) * 8;
  int bidx = 0;
  bool upward = true;
  for (int right = sz - 1; right >= 1; right -= 2) {
    if (right == 6) right = 5;
    for (int vert = 0; vert < sz; ++vert) {
      const int y = upward ? (sz - 1 - vert) : vert;
      for (int j = 0; j < 2; ++j) {
        const int x = right - j;
        if (func.dark(x, y)) continue;
        bool dark_bit = false;
        if (bidx < total_bits) {
          dark_bit = ((cw[bidx >> 3] >> (7 - (bidx & 7))) & 1U) != 0U;
          ++bidx;
        }
        out.set(x, y, dark_bit);
      }
    }
    upward = !upward;
  }

  // 4. Evaluate masks 0..7 in-place and apply the lowest-penalty mask + BCH(15,5) format string
  auto toggle_mask = [&](int m_id) noexcept {
    for (int y = 0; y < sz; ++y) {
      for (int x = 0; x < sz; ++x) {
        if (!func.dark(x, y) && qr_mask_bit(m_id, x, y)) {
          out.set(x, y, !out.dark(x, y));
        }
      }
    }
  };
  int best_mask = 0;
  int best_pen = 0x7FFFFFFF;
  for (int m_id = 0; m_id < 8; ++m_id) {
    toggle_mask(m_id);
    qr_write_format_bits(out, m_id);
    const int pen = qr_score_penalty(out);
    if (pen < best_pen) {
      best_pen = pen;
      best_mask = m_id;
    }
    toggle_mask(m_id);
  }
  toggle_mask(best_mask);
  qr_write_format_bits(out, best_mask);
  return true;
}

LATTER_NOINLINE void render_wifi_ap_setup_overlay(Rgb565Surface &it, const UiFrameContext &ctx,
                                                  const SystemTakeoverState &st) {
  const auto &ly = layout();
  render_page_header(it, st.cx, "WI-FI SETUP", ctx.font_small);

  char qr_payload[120]{};
  const std::string_view ssid_sv =
      st.wifi_ap_ssid.empty() ? std::string_view("latter-device") : st.wifi_ap_ssid.sv();
  const size_t plen = format_wifi_qr_payload(ssid_sv, st.wifi_ap_password.sv(),
                                             qr_payload, sizeof(qr_payload));
  QrCodeMatrix qr{};
  const bool qr_ok = (plen > 0U) && encode_qr_code_l(std::string_view(qr_payload, plen), qr);

  const ContentBand band = ly.takeover_band(/*has_header=*/true);
  const int cta_h = action_pill_std_h(kUiScaleMilli);
  const int ssid_h = std::max(dp_px(18), kAutoFonts.small);
  const UiFontView hint_font = (ctx.font_micro != nullptr) ? ctx.font_micro : ctx.font_small;
  const int hint_h = std::max(dp_px(14), kAutoFonts.micro);

  const int quiet_mods = 4;
  const int total_mods = qr_ok ? (qr.size + 2 * quiet_mods) : 37;
  const int text_and_cta_h = ssid_h + hint_h + cta_h + dp_px(18);
  const int max_qr_h = std::max(74, (band.bot - band.top) - text_and_cta_h);
  const int est_qr_cy = band.top + max_qr_h / 2 + dp_px(4);
  const int max_qr_w = std::min({ly.max_content_w(),
                                 ly.band_safe_span(est_qr_cy, max_qr_h, dp_px(14)),
                                 dp_px(220)});
  int mod_px = std::max(2, std::min(max_qr_h, max_qr_w) / std::max(1, total_mods));
  int card_px = mod_px * total_mods;

  VStackItem items[4] = {
      {card_px, 0, -1},
      {ssid_h, dp_px(kGapTightDp), dp_px(3)},
      {hint_h, dp_px(2), dp_px(2)},
      {cta_h, dp_px(kGapRelatedDp), dp_px(4)},
  };
  VStackLayout vs = solve_vstack(band.top, band.bot, items, 4, true, kVStackOpticalTopPct);

  // Re-clamp against exact circular chord span at solved Y center so round bezels never clip corners.
  const int exact_safe_w = ly.band_safe_span(vs.cy[0], card_px, dp_px(12));
  if (card_px > exact_safe_w && total_mods > 0) {
    mod_px = std::max(2, exact_safe_w / total_mods);
    card_px = mod_px * total_mods;
    items[0].h = card_px;
    vs = solve_vstack(band.top, band.bot, items, 4, true, kVStackOpticalTopPct);
  }

  const int card_x0 = st.cx - card_px / 2;
  const int card_y0 = vs.cy[0] - card_px / 2;
  const float card_r = static_cast<float>(std::max(6, dp_px(10)));
  fill_round_rect_aa(it, card_x0, card_y0, card_px, card_px, card_r, st.col_white);
  stroke_round_rect_aa(it, card_x0, card_y0, card_px, card_px, card_r,
                       kChromeCardBrdOn, kChromeCardBrdOn, 1);

  if (qr_ok) {
    const int qr_px = qr.size * mod_px;
    const int qr_x0 = card_x0 + (card_px - qr_px) / 2;
    const int qr_y0 = card_y0 + (card_px - qr_px) / 2;
    for (int my = 0; my < qr.size; ++my) {
      const int py = qr_y0 + my * mod_px;
      int mx = 0;
      while (mx < qr.size) {
        if (!qr.dark(mx, my)) {
          ++mx;
          continue;
        }
        const int run_start = mx;
        while (mx < qr.size && qr.dark(mx, my)) ++mx;
        fill_rect_row_major(it, qr_x0 + run_start * mod_px, py,
                            (mx - run_start) * mod_px, mod_px, st.col_black);
      }
    }
  }

  const int ssid_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[1], ssid_h, dp_px(16)));
  const std::string ssid_str(ssid_sv);
  const UiFontView ssid_font = ui::pick_fitting_font(
      ssid_str.c_str(), ssid_max_w, ctx.font_btn_bold, ctx.font_small, hint_font);
  ui::shadow_print_fit(it, st.cx, vs.cy[1], ssid_font, st.col_white,
                       UiTextAlign::CENTER, ssid_str, ssid_max_w);

  const int hint_max_w = std::min(ly.max_content_w(), ly.band_safe_span(vs.cy[2], hint_h, dp_px(16)));
  ui::shadow_print_fit(it, st.cx, vs.cy[2], hint_font, ctx.col_silver,
                       UiTextAlign::CENTER, "Join Wi-Fi \xC2\xB7 192.168.4.1", hint_max_w);

  draw_takeover_pill(it, ctx, st, vs.cy[3], cta_h, 216, "Dismiss",
                     ctx.theme_primary, ui::chrome_card_bg_off(), WidgetId::WIFI_AP_DISMISS_BTN);
}

}  // namespace latter_ui
