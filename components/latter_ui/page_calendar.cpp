#include "ui_pages.h"
#include "ui_app_module.h"
#include "ui_touch_engine.h"
#include "ui_touch_recognizer.h"
#include "touch_dispatch_internal.h"
#include "latter_actions.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace latter_ui {
using namespace latter_core;

namespace {

inline constexpr const char *kCalShortMonths[12] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun",
    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

inline constexpr const char *kCalShortWeekdaysSun0[7] = {
    "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

inline UiColor cal_source_color(const UiFrameContext &ctx, uint8_t color_idx) {
  switch (color_idx % 6U) {
    case 0: return ctx.theme_primary;
    case 1: return ctx.col_green;
    case 2: return ctx.col_gold;
    case 3: return ctx.col_silver;
    case 4: return mix_color_q8(ctx.theme_primary, ctx.col_red, 148);
    default: return mix_color_q8(ctx.col_silver, ctx.col_green, 128);
  }
}

inline UiColor event_accent_color(const UiFrameContext &ctx, uint8_t cal_idx,
                                  const CalendarSourceMeta *sources, int source_cnt) {
  if (sources != nullptr && static_cast<int>(cal_idx) < source_cnt) {
    return cal_source_color(ctx, sources[cal_idx].color_idx);
  }
  return cal_source_color(ctx, cal_idx);
}

inline void format_cal_clock_min(int mins, bool is_24h, char *out, size_t cap, bool include_ampm = true) {
  const int clamped = std::clamp(mins, 0, 1440);
  const int h24 = (clamped == 1440) ? 0 : (clamped / 60);
  const int mm = clamped % 60;
  if (is_24h) {
    std::snprintf(out, cap, (clamped == 1440) ? "24:00" : "%02d:%02d", h24, mm);
    return;
  }
  const int h12 = (h24 % 12 == 0) ? 12 : (h24 % 12);
  const char *ap = (h24 >= 12 && clamped < 1440) ? "PM" : "AM";
  if (include_ampm) {
    std::snprintf(out, cap, "%d:%02d %s", h12, mm, ap);
  } else {
    std::snprintf(out, cap, "%d:%02d", h12, mm);
  }
}

inline void format_cal_event_time_range(const CalendarWindowEvent &ev, bool is_24h, char *out, size_t cap) {
  if (ev.all_day != 0U) {
    std::snprintf(out, cap, "All Day");
    return;
  }
  if (ev.start_min >= 0 && ev.end_min >= 0) {
    const bool same_meridiem = !is_24h &&
        ((ev.start_min < 720 && ev.end_min < 720) ||
         (ev.start_min >= 720 && ev.end_min >= 720 && ev.end_min < 1440));
    char s_buf[16];
    char e_buf[16];
    format_cal_clock_min(ev.start_min, is_24h, s_buf, sizeof(s_buf), !same_meridiem);
    format_cal_clock_min(ev.end_min, is_24h, e_buf, sizeof(e_buf), true);
    std::snprintf(out, cap, "%s – %s", s_buf, e_buf);
    return;
  }
  if (ev.start_min >= 0) {
    format_cal_clock_min(ev.start_min, is_24h, out, cap, true);
    return;
  }
  std::snprintf(out, cap, "Scheduled");
}

inline void format_cal_short_date(int32_t ymd, int32_t today_ymd, char *out, size_t cap) {
  int y = 2026, m = 1, d = 1;
  (void)split_ymd(ymd, y, m, d);
  const char *mon = kCalShortMonths[std::clamp(m - 1, 0, 11)];
  if (ymd == today_ymd) {
    std::snprintf(out, cap, "Today, %s %d", mon, d);
  } else if (ymd == add_days_ymd(today_ymd, 1)) {
    std::snprintf(out, cap, "Tomorrow, %s %d", mon, d);
  } else {
    std::snprintf(out, cap, "%s, %s %d", kCalShortWeekdaysSun0[weekday_sun0_from_ymd(ymd)], mon, d);
  }
}

inline void draw_cal_chevron_left(Rgb565Surface &it, int cx, int cy, int r,
                                  UiColor col, bool shadow, void *) {
  render_mdi_icon(it, "mdi:chevron-left", cx, cy, std::max(14, 2 * r), col, shadow);
}

inline void draw_cal_chevron_right(Rgb565Surface &it, int cx, int cy, int r,
                                   UiColor col, bool shadow, void *) {
  render_mdi_icon(it, "mdi:chevron-right", cx, cy, std::max(14, 2 * r), col, shadow);
}

LATTER_NOINLINE void render_calendar_detail_drilldown(Rgb565Surface &it, const UiFrameContext &ctx,
                                      DeviceRuntimeState &rs, const PersistedDevicePrefs &prefs,
                                      int32_t today_ymd, const CalendarWindowStore &store,
                                      const CalendarSourceMeta *sources, int source_cnt) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  if (rs.cal.selected_event_idx < 0 || rs.cal.selected_event_idx >= store.count) {
    render_page_header(it, cx, "EVENT DETAILS", ctx.font_small);
    render_empty_state(it, cx, ctx.cy, "Event no longer available", ctx.font_small, ctx.col_slate);
    render_back_button(it, cx, ctx.font_small, ly.back_y, "< Back");
    return;
  }

  const auto &ev = store.events[rs.cal.selected_event_idx];
  const bool can_del = (ev.uid[0] != '\0') &&
                       (static_cast<int>(ev.cal_idx) < source_cnt) &&
                       sources[ev.cal_idx].can_delete;

  if (rs.cal.delete_confirm_open) {
    char dt_line[48];
    format_cal_short_date(ev.start_ymd, today_ymd, dt_line, sizeof(dt_line));
    ui::confirm_modal(it, cx, "DELETE EVENT?", ev.title, dt_line,
                      "Cancel", "Delete", ctx.col_red, ui::chrome_danger_bg(),
                      ctx.font_small, ctx.font_small,
                      ctx.col_white, ctx.col_slate,
                      WidgetId::CONFIRM_CANCEL, WidgetId::CONFIRM_ACCEPT);
    return;
  }

  render_page_header(it, cx, "EVENT DETAILS", ctx.font_small);

  const UiColor accent = event_accent_color(ctx, ev.cal_idx, sources, source_cnt);
  const int meta_y = ly.hdr_y + dp_px(32);
  char dt_buf[80];
  char tm_buf[36];
  if (ev.end_ymd > ev.start_ymd) {
    char dt_start[32];
    char dt_end[32];
    format_cal_short_date(ev.start_ymd, today_ymd, dt_start, sizeof(dt_start));
    format_cal_short_date(ev.end_ymd, today_ymd, dt_end, sizeof(dt_end));
    std::snprintf(dt_buf, sizeof(dt_buf), "%s – %s", dt_start, dt_end);
  } else {
    format_cal_short_date(ev.start_ymd, today_ymd, dt_buf, sizeof(dt_buf));
  }
  format_cal_event_time_range(ev, prefs.is_24h(), tm_buf, sizeof(tm_buf));
  char when_buf[128];
  std::snprintf(when_buf, sizeof(when_buf), "%s  •  %s", dt_buf, tm_buf);
  const std::string fit_when = fit_text_to_width_font(
      when_buf, std::min(ly.max_content_w(), ly.safe_span(meta_y, dp_px(20))), ctx.font_small);
  ui::shadow_print(it, cx, meta_y, ctx.font_small, ctx.col_silver, TextAlign::CENTER, fit_when.c_str());

  int cur_y = meta_y + dp_px(28);
  if (static_cast<int>(ev.cal_idx) < source_cnt && sources[ev.cal_idx].label[0] != '\0') {
    const UiFontView src_font = (ctx.font_micro != nullptr) ? ctx.font_micro : ctx.font_small;
    const std::string src_fit = fit_text_to_width_font(
        sources[ev.cal_idx].label, std::min(ly.max_content_w(), ly.safe_span(cur_y, dp_px(36))), src_font);
    int sw = 0, xo = 0, bl = 0, th = 0;
    src_font->measure(src_fit.c_str(), &sw, &xo, &bl, &th);
    const int tot_w = sw + dp_px(14);
    const int dot_x = cx - tot_w / 2 + dp_px(4);
    ui::draw_aa_disc(it, static_cast<float>(dot_x), static_cast<float>(cur_y), dp_f(3.6f), accent);
    ui::shadow_print(it, dot_x + dp_px(10), cur_y, src_font, ctx.col_slate, TextAlign::CENTER_LEFT, src_fit.c_str());
    cur_y += dp_px(26);
  } else {
    cur_y += dp_px(10);
  }

  const int title_max_w = std::min({ly.max_content_w(), ly.safe_span(cur_y + dp_px(14), dp_px(22)), dp_px(336)});
  std::string title_lines[2];
  const int t_cnt = ui::wrap_text_lines(ev.title, title_max_w, ctx.font_date, title_lines, 2);
  const int title_step = std::max(dp_px(28), ctx.font_date->height + dp_px(4));
  for (int i = 0; i < t_cnt; ++i) {
    ui::shadow_print(it, cx, cur_y, ctx.font_date, ctx.col_white, TextAlign::CENTER, title_lines[i].c_str());
    cur_y += title_step;
  }

  cur_y += dp_px(6);
  const int div_hw = std::min(dp_px(104), ly.safe_span(cur_y, dp_px(24)) / 2);
  fast_hline(it, cx - div_hw, cur_y, 2 * div_hw, kChromeCardBorder);
  cur_y += dp_px(18);

  const bool has_loc = (ev.location[0] != '\0');
  if (has_loc) {
    const std::string loc_fit = fit_text_to_width_font(
        ev.location, std::min(ly.max_content_w(), ly.safe_span(cur_y, dp_px(22))), ctx.font_small);
    ui::shadow_print(it, cx, cur_y, ctx.font_small, ctx.col_silver, TextAlign::CENTER, loc_fit.c_str());
    cur_y += dp_px(24);
  }

  const int btn_h = action_pill_std_h(kUiScaleMilli);
  const int btn_y = ly.back_y - dp_px(28) - btn_h / 2;
  const int desc_avail = (btn_y - btn_h / 2 - dp_px(10)) - cur_y;
  if (ev.description[0] != '\0' && desc_avail >= dp_px(20)) {
    const UiFontView desc_font = (ctx.font_micro != nullptr && desc_avail < dp_px(56)) ? ctx.font_micro : ctx.font_small;
    const int desc_step = std::max(dp_px(20), desc_font->height + dp_px(3));
    const int max_desc_lines = (desc_avail >= desc_step * 2) ? 2 : 1;
    std::string desc_lines[2];
    const int d_cnt = ui::wrap_text_lines(
        ev.description, std::min(ly.max_content_w(), ly.safe_span(cur_y + dp_px(10), dp_px(26))), desc_font, desc_lines, max_desc_lines);
    for (int i = 0; i < d_cnt; ++i) {
      ui::shadow_print(it, cx, cur_y, desc_font, ctx.col_slate, TextAlign::CENTER, desc_lines[i].c_str());
      cur_y += desc_step;
    }
  } else if (!has_loc && ev.description[0] == '\0') {
    ui::shadow_print(it, cx, cur_y + dp_px(10), ctx.font_small, ctx.col_slate,
                     TextAlign::CENTER, "No additional details");
  }

  const int row_safe = ly.band_safe_span(btn_y, btn_h, dp_px(18));

  if (can_del) {
    const int btn_w = ui::action_pill_fit_w("Delete Event", ctx.font_small,
                                            std::min(row_safe, ly.max_content_w()));
    ui::action_pill_centered(it, cx, btn_w, btn_y, btn_h,
                             ctx.col_red, ui::chrome_danger_bg(),
                             "Delete Event", ctx.col_white, ctx.font_small,
                             WidgetId::CAL_DELETE_BTN, kHitTap);
  }

  render_back_button(it, cx, ctx.font_small, ly.back_y, "< Back");
}


void draw_cal_mic(Rgb565Surface &it, int cx, int cy, int r,
                  UiColor col, bool shadow, void *) {
  render_mdi_icon(it, "mdi:microphone", cx, cy, std::max(14, 2 * r), col, shadow);
}


LATTER_NOINLINE void render_calendar_add_step1(Rgb565Surface &it, const UiFrameContext &ctx,
                               DeviceRuntimeState &rs,
                               const CalendarSourceMeta *writable_sources, int writable_cnt) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  const bool dictating = cal_dictation_active(rs);
  const bool show_fb = !dictating &&
                       is_feedback_active(ctx.now_ms, rs.cal.feedback_ms,
                                          kCalFeedbackDurationMs, rs.cal.feedback_text);

  if (dictating) {
    if (!rs.cal.feedback_text.empty()) {
      const std::string fit_dict =
          fit_text_to_width_font(rs.cal.feedback_text, safe_span(ly.hdr_y, dp_px(24)), ctx.font_small);
      render_page_header(it, cx, fit_dict, ctx.font_small);
    } else {
      render_page_header(it, cx,
                         (rs.cal.dictation_field == 1U) ? "SPEAK EVENT TITLE..." : "SPEAK LOCATION...",
                         ctx.font_small);
    }
  } else if (show_fb) {
    const std::string fit_fb =
        fit_text_to_width_font(rs.cal.feedback_text, safe_span(ly.hdr_y, dp_px(24)), ctx.font_small);
    render_page_header(it, cx, fit_fb, ctx.font_small);
  } else {
    render_page_header(it, cx, "NEW EVENT", ctx.font_small);
  }

  const int row_h = ly.slot5_h;
  const int mic_r = row_h / 2;
  const int mic_gap = std::max(6, dp_px(8));
  const int stack_w = ui::compute_uniform_stack_w(
      ly.slot5_y(0), ly.slot5_y(3), row_h, std::min(ly.list_card_w, ly.max_content_w()), dp_px(14));
  (void)mic_r;
  (void)mic_gap;

  auto draw_field_with_mic = [&](int slot_idx, const char *prefix, const std::string &val,
                                 const char *placeholder, uint16_t field_wid, uint16_t mic_wid,
                                 uint8_t dict_id) {
    const int ym = ly.slot5_y(slot_idx);
    const int x0 = cx - stack_w / 2;
    const int card_w = stack_w - (2 * mic_r + mic_gap);
    const int mic_cx = x0 + card_w + mic_gap + mic_r;
    const bool mic_active = (rs.cal.dictation_field == dict_id);
    render_card_box(it, x0, ym - row_h / 2, card_w, row_h,
                    kChromeGlassTint, mic_active ? ctx.col_red : kChromeCardBrdOn, kRadiusCardPx());
    std::string full_lbl(prefix);
    full_lbl += val.empty() ? placeholder : val;
    const std::string fit_l = fit_text_to_width_font(full_lbl, card_w - dp_px(24), ctx.font_small);
    ui::shadow_print(it, x0 + dp_px(12), ym, ctx.font_small,
                     val.empty() ? ctx.col_slate : ctx.col_white, TextAlign::CENTER_LEFT, fit_l.c_str());
    frame_hits().add_rect(x0, ym - row_h / 2, card_w, row_h, field_wid, kHitTap);

    ui::icon_circle_button(it, mic_cx, ym, mic_r,
                           mic_active ? ui::chrome_danger_bg() : kChromeGlassTint,
                           mic_active ? ctx.col_red : ctx.theme_primary,
                           mic_active ? ctx.col_red : ctx.col_white,
                           draw_cal_mic, nullptr,
                           mic_wid, kHitTap | kHitCircle, 0, 4);
  };

  draw_field_with_mic(0, "Title: ", rs.cal.draft_title, "Reminder",
                      WidgetId::CAL_ADD_TITLE_BTN, WidgetId::CAL_ADD_TITLE_MIC, 1U);
  draw_field_with_mic(1, "Location: ", rs.cal.draft_location, "None",
                      WidgetId::CAL_ADD_LOC_BTN, WidgetId::CAL_ADD_LOC_MIC, 2U);

  {
    const int ym = ly.slot5_y(2);
    const int card_w = stack_w;
    const int x0 = cx - card_w / 2;
    const int w_idx = (writable_cnt > 0) ? std::clamp<int>(rs.cal.draft_cal_idx, 0, writable_cnt - 1) : 0;
    const char *cal_name = (writable_cnt > 0) ? writable_sources[w_idx].label : "Default Calendar";
    char cal_buf[64];
    std::snprintf(cal_buf, sizeof(cal_buf), "Calendar: %s", cal_name);
    if (writable_cnt > 1) {
      render_card_box(it, x0, ym - row_h / 2, card_w, row_h,
                      kChromeGlassTint, kChromeCardBrdOn, kRadiusCardPx());
      ui::draw_aa_disc(it, static_cast<float>(x0 + dp_px(14)), static_cast<float>(ym), dp_f(4.0f),
                       cal_source_color(ctx, writable_sources[w_idx].color_idx));
      const int tx_x = x0 + dp_px(24);
      const std::string fit_c = fit_text_to_width_font(cal_buf, card_w - (tx_x - x0) - dp_px(12), ctx.font_small);
      ui::shadow_print(it, tx_x, ym, ctx.font_small, ctx.col_white, TextAlign::CENTER_LEFT, fit_c.c_str());
      frame_hits().add_rect(x0, ym - row_h / 2, card_w, row_h,
                            WidgetId::CAL_ADD_CAL_BTN, kHitTap);
    } else {
      const std::string fit_c = fit_text_to_width_font(cal_buf, card_w - dp_px(24), ctx.font_small);
      if (writable_cnt > 0) {
        int sw = 0, xo = 0, bl = 0, th = 0;
        ctx.font_small->measure(fit_c.c_str(), &sw, &xo, &bl, &th);
        const int dot_x = cx - (sw + dp_px(14)) / 2 + dp_px(4);
        ui::draw_aa_disc(it, static_cast<float>(dot_x), static_cast<float>(ym), dp_f(4.0f),
                         cal_source_color(ctx, writable_sources[w_idx].color_idx));
        ui::shadow_print(it, dot_x + dp_px(10), ym, ctx.font_small, ctx.col_slate, TextAlign::CENTER_LEFT, fit_c.c_str());
      } else {
        ui::shadow_print(it, cx, ym, ctx.font_small, ctx.col_slate, TextAlign::CENTER, fit_c.c_str());
      }
    }
  }

  {
    const int ym = ly.slot5_y(3);
    const int r_idx = std::clamp<int>(rs.cal.draft_rrule_idx, 0, 6);
    char rep_buf[48];
    std::snprintf(rep_buf, sizeof(rep_buf), "Repeat: %s", kCalRepeatLabels[r_idx]);
    ui::list_row(it, cx, ym, stack_w, row_h, rep_buf, nullptr,
                 kChromeGlassTint, kChromeCardBrdOn, ctx.col_white, ctx.col_slate,
                 ctx.font_small, WidgetId::CAL_ADD_REPEAT_BTN, kHitTap);
  }

  {
    const int ym = ly.slot5_y(4);
    const int pill_h = std::min(row_h, action_pill_std_h(kUiScaleMilli));
    const int safe_w = ly.band_safe_span(ym, pill_h, dp_px(18));
    const int btn_w = ui::action_pill_fit_w("Date & Time >", ctx.font_small,
                                            std::min(safe_w, ly.max_content_w()));
    ui::action_pill_centered(it, cx, btn_w, ym, pill_h,
                             ctx.theme_primary, ui::chrome_card_bg_off(),
                             "Date & Time >", ctx.col_white, ctx.font_small,
                             WidgetId::CAL_ADD_NEXT_BTN, kHitTap);
  }

  render_back_button(it, cx, ctx.font_small, ly.back_y, "< Cancel");
}

LATTER_NOINLINE void render_calendar_add_step2(Rgb565Surface &it, const UiFrameContext &ctx,
                               DeviceRuntimeState &rs, const PersistedDevicePrefs &prefs,
                               int32_t today_ymd) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  render_page_header(it, cx, "DATE & TIME", ctx.font_small);

  const int row_h = ly.slot5_h;
  const int btn_r = row_h / 2;
  const int stack_w = ui::compute_uniform_stack_w(
      ly.slot5_y(0), ly.slot5_y(2), row_h, std::min(ly.list_card_w, ly.max_content_w(420)), dp_px(12));

  {
    const int ym = ly.slot5_y(0);
    const int lx = cx - stack_w / 2 + btn_r;
    const int rx = cx + stack_w / 2 - btn_r;

    ui::icon_circle_button(it, lx, ym, btn_r, kChromeGlassTint, kChromeCardBrdOn,
                           ctx.col_white, draw_cal_chevron_left, nullptr,
                           WidgetId::CAL_ADD_DATE_PREV, kHitTap | kHitCircle, -1, 4);
    ui::icon_circle_button(it, rx, ym, btn_r, kChromeGlassTint, kChromeCardBrdOn,
                           ctx.col_white, draw_cal_chevron_right, nullptr,
                           WidgetId::CAL_ADD_DATE_NEXT, kHitTap | kHitCircle, 1, 4);

    char dt_buf[36];
    format_cal_short_date(rs.cal.draft_ymd, today_ymd, dt_buf, sizeof(dt_buf));
    const std::string fit_d = fit_text_to_width_font(dt_buf, std::max(dp_px(40), rx - lx - 2 * btn_r - dp_px(12)), ctx.font_small);
    ui::shadow_print(it, cx, ym, ctx.font_small, ctx.col_white, TextAlign::CENTER, fit_d.c_str());
  }

  {
    const int ym = ly.slot5_y(1);
    ui::toggle_card_row(it, cx, ym, stack_w, row_h, "All-Day Event", rs.cal.draft_all_day,
                        ctx.font_small, ctx.theme_primary, ctx.col_white, ctx.col_slate,
                        WidgetId::CAL_ADD_ALLDAY_BTN, 0);
  }

  if (!rs.cal.draft_all_day) {
    const int ym = ly.slot5_y(2);
    const int gap = dp_px(8);
    const int box_w = (stack_w - gap) / 2;
    const int s_x0 = cx - gap / 2 - box_w;
    const int e_x0 = cx + gap / 2;

    char s_tm[16], e_tm[16], s_lbl[28], e_lbl[28];
    format_cal_clock_min(rs.cal.draft_start_min, prefs.is_24h(), s_tm, sizeof(s_tm), true);
    format_cal_clock_min(rs.cal.draft_end_min, prefs.is_24h(), e_tm, sizeof(e_tm), true);
    std::snprintf(s_lbl, sizeof(s_lbl), "Start %s", s_tm);
    std::snprintf(e_lbl, sizeof(e_lbl), "End %s", e_tm);

    const bool focus_start = (rs.cal.draft_time_field == 0U);
    render_card_box(it, s_x0, ym - row_h / 2, box_w, row_h, kChromeGlassTint,
                    focus_start ? ctx.theme_primary : kChromeCardBorder, kRadiusCardPx());
    render_card_box(it, e_x0, ym - row_h / 2, box_w, row_h, kChromeGlassTint,
                    !focus_start ? ctx.theme_primary : kChromeCardBorder, kRadiusCardPx());

    const std::string fit_s = fit_text_to_width_font(s_lbl, box_w - dp_px(12), ctx.font_small);
    const std::string fit_e = fit_text_to_width_font(e_lbl, box_w - dp_px(12), ctx.font_small);
    ui::shadow_print(it, s_x0 + box_w / 2, ym, ctx.font_small,
                     focus_start ? ctx.col_white : ctx.col_slate, TextAlign::CENTER, fit_s.c_str());
    ui::shadow_print(it, e_x0 + box_w / 2, ym, ctx.font_small,
                     !focus_start ? ctx.col_white : ctx.col_slate, TextAlign::CENTER, fit_e.c_str());

    frame_hits().add_rect(s_x0, ym - row_h / 2, box_w, row_h,
                          WidgetId::CAL_ADD_START_BTN, kHitTap);
    frame_hits().add_rect(e_x0, ym - row_h / 2, box_w, row_h,
                          WidgetId::CAL_ADD_END_BTN, kHitTap);

    static constexpr const char *kTimeSteps[4] = {"-1h", "-15m", "+15m", "+1h"};
    const int step_h = std::min(dp_px(40), row_h);
    ui::stepper_row(it, cx, ly.slot5_y(3) - step_h / 2, step_h,
                    kTimeSteps, ctx.font_small, ctx.col_white, WidgetId::STEPPER_BASE);
  }

  {
    const int ym = ly.slot5_y(4);
    const int pill_h = std::min(row_h, action_pill_std_h(kUiScaleMilli));
    const int safe_w = ly.band_safe_span(ym, pill_h, dp_px(18));
    const int btn_w = ui::action_pill_fit_w("Create Event", ctx.font_small,
                                            std::min(safe_w, ly.max_content_w()));
    ui::action_pill_centered(it, cx, btn_w, ym, pill_h,
                             ctx.theme_primary, ui::chrome_card_bg_off(),
                             "Create Event", ctx.col_white, ctx.font_small,
                             WidgetId::CAL_ADD_SAVE_BTN, kHitTap);
  }

  render_back_button(it, cx, ctx.font_small, ly.back_y, "< Back");
}

LATTER_NOINLINE void render_calendar_picker_drilldown(Rgb565Surface &it, const UiFrameContext &ctx,
                                      DeviceRuntimeState &rs,
                                      const CalendarSourceMeta *writable_sources, int writable_cnt) {
  const auto &ly = layout();
  const int cx = ctx.cx;

  const char *hdr = "SELECT";
  int opt_cnt = 0;
  int active_idx = -1;

  if (rs.cal.drilldown == CalDrilldown::PICK_TITLE) {
    hdr = "EVENT TITLE";
    opt_cnt = 10;
    for (int i = 0; i < 10; ++i) {
      if (rs.cal.draft_title == kCalTitlePresets[i]) active_idx = i;
    }
  } else if (rs.cal.drilldown == CalDrilldown::PICK_LOCATION) {
    hdr = "LOCATION";
    opt_cnt = 1 + touch_detail::count_calendar_locations_catalog(calendar_state().locations_catalog, 15);
  } else if (rs.cal.drilldown == CalDrilldown::PICK_CALENDAR) {
    hdr = "CALENDAR";
    opt_cnt = std::min<int>(writable_cnt, 16);
    active_idx = std::clamp<int>(rs.cal.draft_cal_idx, 0, std::max<int>(0, opt_cnt - 1));
  } else if (rs.cal.drilldown == CalDrilldown::PICK_REPEAT) {
    hdr = "REPEAT";
    opt_cnt = 7;
    active_idx = std::clamp<int>(rs.cal.draft_rrule_idx, 0, 6);
  }

  render_page_header(it, cx, hdr, ctx.font_small);

  if (opt_cnt <= 0) {
    render_empty_state(it, cx, ctx.cy, "No options available", ctx.font_small, ctx.col_slate);
    render_back_button(it, cx, ctx.font_small, ly.back_y, "< Back");
    return;
  }

  const int total_pages = std::max(1, (opt_cnt + 4) / 5);
  rs.cal.picker_page = std::clamp(rs.cal.picker_page, 0, total_pages - 1);
  const int base_i = rs.cal.picker_page * 5;
  const int vis_cnt = std::min(5, opt_cnt - base_i);
  const char *vis_labels[5]{};
  char vis_loc_bufs[5][96]{};
  if (rs.cal.drilldown == CalDrilldown::PICK_TITLE) {
    for (int r = 0; r < vis_cnt; ++r) vis_labels[r] = kCalTitlePresets[base_i + r];
  } else if (rs.cal.drilldown == CalDrilldown::PICK_LOCATION) {
    const int first_loc_ord = std::max<int>(0, base_i - 1);
    int active_loc_ord = -1;
    touch_detail::scan_calendar_locations_window(
        calendar_state().locations_catalog, rs.cal.draft_location,
        first_loc_ord, vis_loc_bufs, 5, active_loc_ord, 15);
    active_idx = rs.cal.draft_location.empty()
                     ? 0
                     : ((active_loc_ord >= 0) ? (1 + active_loc_ord) : -1);
    for (int r = 0; r < vis_cnt; ++r) {
      const int idx = base_i + r;
      vis_labels[r] = (idx == 0) ? "None (No Location)" : vis_loc_bufs[idx - 1 - first_loc_ord];
    }
  } else if (rs.cal.drilldown == CalDrilldown::PICK_CALENDAR) {
    for (int r = 0; r < vis_cnt; ++r) vis_labels[r] = writable_sources[base_i + r].label;
  } else if (rs.cal.drilldown == CalDrilldown::PICK_REPEAT) {
    for (int r = 0; r < vis_cnt; ++r) vis_labels[r] = kCalRepeatLabels[base_i + r];
  }
  const int row_h = ly.slot5_h;
  const int bounce_y = edge_bounce().offset_px(
      PageId::CALENDAR, GestureAxisLock::Vertical, ctx.now_ms, LATTER_PANEL_PPI);
  const int stack_margin = (total_pages > 1) ? dp_px(36) : dp_px(16);
  const int card_w = ui::compute_uniform_stack_w(
      ly.slot5_y(0), ly.slot5_y(4), row_h, std::min(ly.list_card_w, ly.max_content_w()), stack_margin);

  for (int r = 0; r < vis_cnt; ++r) {
    const int idx = base_i + r;
    const int ym = ly.slot5_y(r) + bounce_y;
    const bool sel = (idx == active_idx);
    ui::list_row(it, cx, ym, card_w, row_h,
                 (vis_labels[r] != nullptr) ? vis_labels[r] : "", nullptr,
                 kChromeGlassTint, sel ? ctx.theme_primary : kChromeCardBrdOn,
                 sel ? ctx.theme_primary : ctx.col_white, ctx.col_slate,
                 ctx.font_small,
                 static_cast<uint16_t>(WidgetId::CAL_PICKER_SLOT_BASE + r),
                 kHitTap, static_cast<int16_t>(idx));
  }

  if (total_pages > 1) {
    render_vertical_page_pips(it, rs.cal.picker_page > 0, (rs.cal.picker_page + 1) < total_pages,
                              ctx.col_bg, ctx.col_silver);
  }

  render_back_button(it, cx, ctx.font_small, ly.back_y, "< Back");
}



static constexpr const char *kFullMonths[12] = {
    "January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December"};
static constexpr const char *kUpperWeekdaysSun0[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
static constexpr const char *kSingleWeekdaysSun0[7] = {"S", "M", "T", "W", "T", "F", "S"};

int32_t resolve_today_ymd(const UiFrameContext &ctx) {
  return (ctx.now.is_valid() && ctx.now.year >= 2020)
      ? make_ymd(ctx.now.year, ctx.now.month, ctx.now.day_of_month) : 20260101;
}

void format_cal_badge_date(int32_t ymd, int32_t today_ymd, char *out, size_t cap) {
  if (ymd == today_ymd) { std::snprintf(out, cap, "TODAY"); return; }
  if (ymd == add_days_ymd(today_ymd, 1)) { std::snprintf(out, cap, "TMRW"); return; }
  int y = 2026, m = 1, d = 1;
  (void)split_ymd(ymd, y, m, d);
  const int diff = days_between_ymd(today_ymd, ymd);
  if (diff >= 0 && diff < 7) {
    std::snprintf(out, cap, "%s %d", kUpperWeekdaysSun0[weekday_sun0_from_ymd(ymd)], d);
  } else {
    std::snprintf(out, cap, "%s %d", kCalShortMonths[std::clamp(m - 1, 0, 11)], d);
  }
}

bool is_event_live_now(const CalendarWindowEvent &ev, int32_t today_ymd, int now_min) {
  if (!calendar_event_overlaps_ymd(ev, today_ymd) || now_min < 0 || ev.all_day != 0U || ev.start_min < 0) return false;
  if (ev.end_ymd > ev.start_ymd) {
    if (today_ymd == ev.start_ymd) return now_min >= ev.start_min;
    if (today_ymd > ev.start_ymd && today_ymd < ev.end_ymd) return true;
    if (today_ymd == ev.end_ymd) return (ev.end_min < 0) || (now_min < ev.end_min);
    return false;
  }
  const int eff_end = (ev.end_min > ev.start_min) ? ev.end_min : (ev.start_min + 60);
  return now_min >= ev.start_min && now_min < eff_end;
}

void draw_calendar_mode_icon(Rgb565Surface &it, int global_idx, int bx, int by, int ir, UiColor fg_c, bool shadow, void *) {
  const int icon_px = std::max(16, 2 * ir);
  if (global_idx == CalendarSubpage::OVERVIEW) render_mdi_icon(it, "mdi:view-agenda-outline", bx, by, icon_px, fg_c, shadow, "mdi:calendar");
  else if (global_idx == CalendarSubpage::DAY) render_mdi_icon(it, "mdi:calendar-today", bx, by, icon_px, fg_c, shadow, "mdi:calendar");
  else if (global_idx == CalendarSubpage::WEEK) render_mdi_icon(it, "mdi:calendar-week", bx, by, icon_px, fg_c, shadow, "mdi:calendar");
  else render_mdi_icon(it, "mdi:calendar-month", bx, by, icon_px, fg_c, shadow, "mdi:calendar");
}

void render_calendar_mode_bar(Rgb565Surface &it, const UiFrameContext &ctx, int active_sub) {
  ui::mode_bar(it, ctx.cx, 4, active_sub, 0, ctx.theme_primary, ctx.col_white, draw_calendar_mode_icon, nullptr);
}

struct CalSubheaderGeom {
  int sub_y{0};
  int content_top{0};
  int content_bot{0};
};

CalSubheaderGeom render_calendar_subheader(Rgb565Surface &it, const UiFrameContext &ctx,
                                           const char *page_title, const char *period_label,
                                           bool period_is_away_from_today) {
  const auto &rs = runtime_state();
  const auto &ly = layout();
  const int cx = ctx.cx;

  const bool show_fb = is_feedback_active(ctx.now_ms, rs.cal.feedback_ms,
                                          kCalFeedbackDurationMs, rs.cal.feedback_text);
  if (show_fb) {
    const std::string fit_fb = fit_text_to_width_font(rs.cal.feedback_text, safe_span(ly.hdr_y, dp_px(24)), ctx.font_small);
    render_page_header(it, cx, fit_fb, ctx.font_small);
  } else {
    render_page_header(it, cx, page_title, ctx.font_small);
  }

  const int sub_y = ly.cal_sub_y();
  const int btn_r = ly.cal_nav_btn_r();
  const int btn_d = 2 * btn_r + 1;
  const int hit_pad = std::max(4, (ly.min_hit_px() - btn_d + 1) / 2);
  const int safe_w = std::max(dp_px(160), ly.band_safe_span(sub_y, btn_d, dp_px(14)));
  const int bar_w = std::min(safe_w, ly.cal_wide_layout() ? std::min(ly.max_content_w(400), dp_px(440)) : dp_px(348));
  const int bar_x0 = cx - bar_w / 2;
  const int bar_x1 = bar_x0 + bar_w;

  const int prev_cx = bar_x0 + btn_r;
  const int next_cx = bar_x1 - btn_r;

  ui::icon_circle_button(it, prev_cx, sub_y, btn_r, kChromeGlassTint, kChromeCardBrdOn,
                         ctx.col_white, draw_cal_chevron_left, nullptr,
                         WidgetId::CAL_NAV_PREV, kHitTap | kHitCircle, -1, hit_pad);
  ui::icon_circle_button(it, next_cx, sub_y, btn_r, kChromeGlassTint, kChromeCardBrdOn,
                         ctx.col_white, draw_cal_chevron_right, nullptr,
                         WidgetId::CAL_NAV_NEXT, kHitTap | kHitCircle, 1, hit_pad);

  const int mid_x0 = prev_cx + btn_r + std::max(6, dp_px(8));
  const int mid_x1 = next_cx - btn_r - std::max(6, dp_px(8));
  const int mid_cx = cx;
  const int mid_w = std::max(dp_px(40), mid_x1 - mid_x0);

  if (period_is_away_from_today) {
    const int pill_h = std::max(dp_px(28), btn_d - 2);
    ui::action_pill_centered(it, mid_cx, mid_w, sub_y, pill_h,
                             ctx.theme_primary, kChromeGlassTint,
                             period_label, ctx.col_white, ctx.font_small,
                             WidgetId::CAL_TODAY_BTN, kHitTap, 0);
  } else {
    const UiFontView mid_font = ui::pick_fitting_font(
        period_label, mid_w - dp_px(4), ctx.font_small, ctx.font_micro);
    const std::string fit_p = fit_text_to_width_font(period_label, mid_w - dp_px(4), mid_font);
    ui::shadow_print(it, mid_cx, sub_y, mid_font, ctx.col_white, TextAlign::CENTER, fit_p.c_str());
  }

  CalSubheaderGeom g{};
  g.sub_y = sub_y;
  g.content_top = sub_y + std::max(btn_r + hit_pad, btn_r + dp_px(8)) + dp_px(4);
  g.content_bot = ly.mode_bar_zone_top() - dp_px(8);
  return g;
}

LATTER_NOINLINE void render_event_list_cards(Rgb565Surface &it, const UiFrameContext &ctx,
                             const CalSubheaderGeom &geom, const int *ev_indices,
                             int total_events, int &io_page, int32_t today_ymd,
                             int now_min, bool is_24h, bool show_date_badge,
                             const CalendarWindowEvent *events, int event_cap,
                             bool syncing_empty, const CalendarSourceMeta *sources,
                             int source_cnt, const char *empty_msg,
                             bool interactive = true,
                             const CalendarAddFabGeom *fab = nullptr) {
  const auto &ly = layout();
  const int avail_h = std::max(dp_px(80), geom.content_bot - geom.content_top);
  const int cy_mid = (geom.content_top + geom.content_bot) / 2;
  if (total_events <= 0 || events == nullptr || event_cap <= 0) {
    io_page = 0;
    render_empty_state(it, ctx.cx, cy_mid,
                       syncing_empty ? "Syncing calendar..." : empty_msg,
                       ctx.font_small, syncing_empty ? ctx.col_silver : ctx.col_slate);
    return;
  }

  const int per_page = ly.cal_events_per_page_for_avail(avail_h);
  const int total_pages = std::max(1, (total_events + per_page - 1) / per_page);
  io_page = std::clamp(io_page, 0, total_pages - 1);

  const int gap = dp_px(6);
  const int min_card_h = std::max(dp_px(44), ly.min_row_hit_px());
  const int max_card_h = std::max(min_card_h, dp_px(68));
  const int card_h = safe_clamp((avail_h - (per_page - 1) * gap) / per_page, min_card_h, max_card_h);
  const int stride = card_h + gap;
  const int vis_cnt = std::min(per_page, total_events - io_page * per_page);
  const int block_h = per_page * card_h + (per_page - 1) * gap;
  const int start_y0 = geom.content_top + std::max(0, (avail_h - block_h) / 2);

  const int bounce_y = edge_bounce().offset_px(
      PageId::CALENDAR, GestureAxisLock::Vertical, ctx.now_ms, LATTER_PANEL_PPI);

  const UiFontView sub_font = (ctx.font_micro != nullptr && card_h < dp_px(56)) ? ctx.font_micro : ctx.font_small;
  const int pip_reserve = (total_pages > 1) ? dp_px(30) : 0;
  const int first_cy = start_y0 + card_h / 2;
  const int last_cy = start_y0 + (per_page - 1) * stride + card_h / 2;
  const int stack_safe_w = std::min(
      ly.band_safe_span(first_cy, card_h, dp_px(14) + pip_reserve),
      ly.band_safe_span(last_cy, card_h, dp_px(14) + pip_reserve));
  const int card_w = std::min(stack_safe_w, ly.cal_wide_layout() ? ly.max_content_w(400) : ly.max_content_w(356));
  const int card_x = ctx.cx - (card_w / 2) - (pip_reserve / 3);

  const int fab_x0 = (fab != nullptr) ? (fab->cx - fab->hit_r - 2) : SCREEN_W;
  const int fab_y0 = (fab != nullptr) ? (fab->cy - fab->hit_r - 2) : SCREEN_H;
  const int fab_y1 = (fab != nullptr) ? (fab->cy + fab->hit_r + 2) : -1;

  for (int r = 0; r < vis_cnt; ++r) {
    const int ev_idx = ev_indices[io_page * per_page + r];
    if (ev_idx < 0 || ev_idx >= event_cap) continue;
    const auto &ev = events[ev_idx];

    const int cy_row = start_y0 + r * stride + card_h / 2 + bounce_y;
    const int card_y = cy_row - card_h / 2;

    const bool live_now = is_event_live_now(ev, today_ymd, now_min);
    const UiColor accent = event_accent_color(ctx, ev.cal_idx, sources, source_cnt);
    const UiColor brd_c = live_now ? ctx.theme_primary : kChromeCardBrdOn;

    render_card_box(it, card_x, card_y, card_w, card_h, kChromeGlassTint, brd_c, kRadiusCardPx());

    const int bar_w = std::max(3, dp_px(4));
    const int bar_pad_y = std::max(6, dp_px(8));
    fill_rect_row_major(it, card_x + std::max(6, dp_px(8)), card_y + bar_pad_y,
                        bar_w, std::max(12, card_h - 2 * bar_pad_y), accent);

    const int text_x = card_x + std::max(15, dp_px(18));
    const int right_x = card_x + card_w - std::max(10, dp_px(12));

    const bool spans_today = (ev.start_ymd <= today_ymd && ev.end_ymd >= today_ymd);
    char badge_buf[20] = "";
    if (live_now) {
      std::snprintf(badge_buf, sizeof(badge_buf), "NOW");
    } else if (show_date_badge) {
      const int32_t badge_ymd = (ev.start_ymd < today_ymd && ev.end_ymd >= today_ymd)
                                    ? today_ymd
                                    : ev.start_ymd;
      format_cal_badge_date(badge_ymd, today_ymd, badge_buf, sizeof(badge_buf));
    }

    int badge_w = 0;
    if (badge_buf[0] != '\0') {
      int xo = 0, bl = 0, th = 0;
      sub_font->measure(badge_buf, &badge_w, &xo, &bl, &th);
      badge_w += std::max(8, dp_px(10));
    }

    const int title_y = cy_row - std::max(dp_px(9), card_h / 5);
    const int meta_y  = cy_row + std::max(dp_px(10), card_h / 4);
    const UiFontView title_font = (ly.frame.w_dp >= 420 && card_h >= dp_px(58)) ? ctx.font_btn_bold : ctx.font_small;

    const std::string fit_title = fit_text_to_width_font(
        ev.title, std::max(dp_px(40), (right_x - text_x) - badge_w), title_font);
    ui::shadow_print(it, text_x, title_y, title_font, ctx.col_white, TextAlign::CENTER_LEFT, fit_title.c_str());

    if (badge_buf[0] != '\0') {
      const UiColor b_col = (live_now || spans_today) ? ctx.theme_primary : ctx.col_silver;
      ui::shadow_print(it, right_x, title_y, sub_font, b_col, TextAlign::CENTER_RIGHT, badge_buf);
    }

    char tm_buf[36];
    format_cal_event_time_range(ev, is_24h, tm_buf, sizeof(tm_buf));
    std::string meta_str(tm_buf);
    if (ev.location[0] != '\0') {
      meta_str += " • ";
      meta_str += ev.location;
    } else if (source_cnt > 1 && static_cast<int>(ev.cal_idx) < source_cnt &&
               sources[ev.cal_idx].label[0] != '\0') {
      meta_str += " • ";
      meta_str += sources[ev.cal_idx].label;
    }
    const std::string fit_meta = fit_text_to_width_font(meta_str, std::max(dp_px(40), right_x - text_x), sub_font);
    ui::shadow_print(it, text_x, meta_y, sub_font, ctx.col_slate, TextAlign::CENTER_LEFT, fit_meta.c_str());

    if (interactive) {
      int hit_w = card_w;
      if (fab != nullptr &&
          (card_y + card_h - 1) >= fab_y0 && card_y <= fab_y1 &&
          (card_x + hit_w - 1) >= fab_x0) {
        const int clipped_w = fab_x0 - card_x;
        if (clipped_w >= ly.min_hit_px()) {
          hit_w = std::min(hit_w, clipped_w);
        }
      }
      frame_hits().add_rect(card_x, card_y, hit_w, card_h,
                            static_cast<uint16_t>(WidgetId::CAL_EVENT_BASE + r),
                            kHitTap, static_cast<int16_t>(ev_idx));
    }
  }

  if (total_pages > 1) {
    const int pips_bot = (fab != nullptr)
                             ? (fab->cy - fab->hit_r - dp_px(4))
                             : ly.mode_bar_zone_top();
    render_vertical_page_pips(it, io_page > 0, (io_page + 1) < total_pages,
                              ctx.col_bg, ctx.col_silver,
                              pips_bot);
  }
}

LATTER_NOINLINE void render_overview_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                         DeviceRuntimeState &rs, const PersistedDevicePrefs &prefs,
                         int32_t today_ymd, int now_min, const CalendarWindowStore &store,
                         bool syncing_active, const CalendarSourceMeta *sources, int source_cnt,
                         bool can_add, const CalendarAddFabGeom *fab) {
  const uint8_t eff_days = (rs.nav.session_calendar_lookahead_days > 0U)
                               ? rs.nav.session_calendar_lookahead_days
                               : prefs.calendar_lookahead_days_val();
  const int lookahead = static_cast<int>(eff_days);
  char period_buf[32];
  std::snprintf(period_buf, sizeof(period_buf), "Next %d Days", lookahead);
  const auto geom = render_calendar_subheader(it, ctx, "UPCOMING", period_buf, false);

  const bool syncing_empty = syncing_active && store.window_start_ymd == 0;
  const char *empty_msg = can_add ? "No upcoming events — tap +" : "No upcoming events";

  if (store.count == 0 && store.window_start_ymd == 0 && !calendar_state().summary.empty()) {
    CalendarWindowEvent *preview_evs = calendar_summary_preview_scratch();
    const int preview_cnt = populate_calendar_summary_preview(
        calendar_state().summary, today_ymd, preview_evs, kMaxCalendarSummaryPreviewEvents);
    if (preview_cnt > 0) {
      static constexpr int kPreviewIdxs[kMaxCalendarSummaryPreviewEvents] = {0, 1, 2, 3, 4};
      render_event_list_cards(it, ctx, geom, kPreviewIdxs, preview_cnt, rs.cal.overview_page,
                              today_ymd, now_min, prefs.is_24h(), true,
                              preview_evs, preview_cnt, false,
                              sources, source_cnt, empty_msg, /*interactive=*/false, fab);
      return;
    }
  }

  int idxs[kMaxCalendarWindowEvents]{};
  const int cnt = collect_calendar_overview_events(
      today_ymd, now_min, lookahead, idxs, kMaxCalendarWindowEvents, store);
  render_event_list_cards(it, ctx, geom, idxs, cnt, rs.cal.overview_page,
                          today_ymd, now_min, prefs.is_24h(), true,
                          store.events, store.count, syncing_empty,
                          sources, source_cnt, empty_msg, /*interactive=*/true, fab);
}

LATTER_NOINLINE void render_day_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                    DeviceRuntimeState &rs, const PersistedDevicePrefs &prefs,
                    int32_t today_ymd, int now_min, const CalendarWindowStore &store,
                    bool syncing_active, const CalendarSourceMeta *sources, int source_cnt,
                    bool can_add, const CalendarAddFabGeom *fab) {
  char period_buf[36];
  format_cal_short_date(rs.cal.selected_ymd, today_ymd, period_buf, sizeof(period_buf));
  const auto geom = render_calendar_subheader(it, ctx, "DAY VIEW", period_buf, rs.cal.selected_ymd != today_ymd);

  int idxs[kMaxCalendarWindowEvents]{};
  const int cnt = collect_calendar_day_events(rs.cal.selected_ymd, idxs, kMaxCalendarWindowEvents, store);
  const char *empty_msg = can_add ? "No events on this day — tap +" : "No events on this day";
  render_event_list_cards(it, ctx, geom, idxs, cnt, rs.cal.day_page,
                          today_ymd, now_min, prefs.is_24h(), false,
                          store.events, store.count, syncing_active && store.window_start_ymd == 0,
                          sources, source_cnt, empty_msg, /*interactive=*/true, fab);
}

LATTER_NOINLINE void render_week_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                     DeviceRuntimeState &rs, const PersistedDevicePrefs &prefs,
                     int32_t today_ymd, int now_min, const CalendarWindowStore &store,
                     bool syncing_active, const CalendarSourceMeta *sources, int source_cnt,
                     bool can_add, const CalendarAddFabGeom *fab) {
  const bool monday_first = (prefs.calendar_week_start == 1U);
  const int32_t week_start = start_of_week_ymd(rs.cal.selected_ymd, monday_first);
  const int32_t week_end   = add_days_ymd(week_start, 6);
  const int32_t today_week = start_of_week_ymd(today_ymd, monday_first);

  int sy = 2026, sm = 1, sd = 1, ey = 2026, em = 1, ed = 1;
  (void)split_ymd(week_start, sy, sm, sd);
  (void)split_ymd(week_end, ey, em, ed);
  char period_buf[36];
  if (sm == em) {
    std::snprintf(period_buf, sizeof(period_buf), "%s %d – %d",
                  kCalShortMonths[std::clamp(sm - 1, 0, 11)], sd, ed);
  } else {
    std::snprintf(period_buf, sizeof(period_buf), "%s %d – %s %d",
                  kCalShortMonths[std::clamp(sm - 1, 0, 11)], sd,
                  kCalShortMonths[std::clamp(em - 1, 0, 11)], ed);
  }

  const auto &ly = layout();
  const auto geom = render_calendar_subheader(it, ctx, "WEEK VIEW", period_buf,
                                              week_start != today_week);

  if (ly.cal_wide_layout()) {
    (void)now_min;
    const int board_h = std::max(dp_px(160), geom.content_bot - geom.content_top);
    const int safe_w = ly.band_safe_span((geom.content_top + geom.content_bot) / 2, board_h, dp_px(16));
    const int gap = dp_px(6);
    const int col_w = std::max(dp_px(56), (safe_w - 6 * gap) / 7);
    const int total_w = 7 * col_w + 6 * gap;
    const int x0_board = ctx.cx - total_w / 2;
    const UiFontView chip_font = (ctx.font_micro != nullptr) ? ctx.font_micro : ctx.font_small;
    const int fab_x0 = (fab != nullptr) ? (fab->cx - fab->hit_r - 2) : SCREEN_W;
    const int fab_x1 = (fab != nullptr) ? (fab->cx + fab->hit_r + 2) : -1;
    const int fab_y0 = (fab != nullptr) ? (fab->cy - fab->hit_r - 2) : SCREEN_H;

    for (int d = 0; d < 7; ++d) {
      const int32_t d_ymd = add_days_ymd(week_start, d);
      int yy = 2026, mm = 1, dd = 1;
      (void)split_ymd(d_ymd, yy, mm, dd);
      const int wd = weekday_sun0_from_ymd(d_ymd);
      const bool is_today = (d_ymd == today_ymd);
      const bool is_sel = (d_ymd == rs.cal.selected_ymd);

      const int col_x = x0_board + d * (col_w + gap);
      const int col_cx = col_x + col_w / 2;
      const UiColor brd_c = is_today ? ctx.theme_primary : (is_sel ? ctx.col_silver : kChromeCardBorder);

      render_card_box(it, col_x, geom.content_top, col_w, board_h, kChromeGlassTint, brd_c, kRadiusCardPx());

      const int wd_y = geom.content_top + dp_px(14);
      const int num_y = geom.content_top + dp_px(36);
      ui::shadow_print(it, col_cx, wd_y, chip_font,
                       is_today ? ctx.theme_primary : ctx.col_slate,
                       TextAlign::CENTER, kUpperWeekdaysSun0[wd]);

      if (is_today) {
        ui::draw_aa_disc(it, static_cast<float>(col_cx), static_cast<float>(num_y),
                         dp_f(13.0f), ctx.theme_primary);
      }
      char num_buf[8];
      std::snprintf(num_buf, sizeof(num_buf), "%d", dd);
      if (is_today) {
        fast_print(it, col_cx, num_y, ctx.font_small, ctx.col_black, TextAlign::CENTER, num_buf);
      } else {
        ui::shadow_print(it, col_cx, num_y, ctx.font_small, ctx.col_white, TextAlign::CENTER, num_buf);
      }

      const int div_y = geom.content_top + dp_px(54);
      fast_hline(it, col_x + dp_px(6), div_y, col_w - dp_px(12), kChromeCardBorder);

      int day_idxs[16]{};
      const int day_cnt = collect_calendar_day_events(d_ymd, day_idxs, 16, store);
      const int chip_top_start = div_y + dp_px(8);
      const int chip_h = dp_px(44);
      const int chip_gap = dp_px(6);
      const bool col_overlaps_fab =
          (fab != nullptr) && (col_x + col_w - 1) >= fab_x0 && col_x <= fab_x1 &&
          (geom.content_bot - 1) >= fab_y0;
      const int col_bot = col_overlaps_fab
                              ? std::min(geom.content_bot, fab->cy - fab->vis_r - dp_px(4))
                              : geom.content_bot;
      const int chip_bot_pad = col_overlaps_fab ? 0 : dp_px(10);
      const int more_reserve = std::max(dp_px(22), chip_font->height + dp_px(6));
      const int raw_max = std::max(
          1, (col_bot - chip_bot_pad - chip_top_start + chip_gap) / (chip_h + chip_gap));
      const bool has_overflow = (day_cnt > raw_max);
      const int vis_chips = has_overflow
                                ? std::min(day_cnt - 1,
                                           std::max(0, (col_bot - more_reserve - chip_top_start + chip_gap) /
                                                           (chip_h + chip_gap)))
                                : day_cnt;

      for (int c = 0; c < vis_chips; ++c) {
        const auto &ev = store.events[day_idxs[c]];
        const int cy_top = chip_top_start + c * (chip_h + chip_gap);
        const UiColor acc = event_accent_color(ctx, ev.cal_idx, sources, source_cnt);
        fill_round_rect_aa(it, col_x + dp_px(5), cy_top, col_w - dp_px(10), chip_h,
                           dp_f(4.0f), kChromeCardBgOn, kChromeCardBgOn);
        fill_round_rect_aa(it, col_x + dp_px(5), cy_top, std::max(3, dp_px(4)), chip_h,
                           dp_f(2.0f), acc, acc);

        char t_short[12];
        if (ev.all_day != 0U) {
          std::snprintf(t_short, sizeof(t_short), "All Day");
        } else if (ev.start_min >= 0) {
          format_cal_clock_min(ev.start_min, prefs.is_24h(), t_short, sizeof(t_short), !prefs.is_24h());
        } else {
          std::snprintf(t_short, sizeof(t_short), "Event");
        }
        const std::string fit_t = fit_text_to_width_font(t_short, col_w - dp_px(16), chip_font);
        const std::string fit_n = fit_text_to_width_font(ev.title, col_w - dp_px(16), chip_font);
        ui::shadow_print(it, col_x + dp_px(12), cy_top + chip_h / 3, chip_font, acc, TextAlign::CENTER_LEFT, fit_t.c_str());
        ui::shadow_print(it, col_x + dp_px(12), cy_top + (chip_h * 3) / 4 - 2, chip_font, ctx.col_white,
                         TextAlign::CENTER_LEFT, fit_n.c_str());
      }
      if (has_overflow) {
        char more_buf[24];
        std::snprintf(more_buf, sizeof(more_buf), "+%d more", day_cnt - vis_chips);
        const int more_y = col_bot - std::max(dp_px(10), (chip_font->height + 1) / 2 + dp_px(2));
        ui::shadow_print(it, col_cx, more_y, chip_font, ctx.col_silver,
                         TextAlign::CENTER, more_buf);
      }

      int hit_h = board_h;
      if (fab != nullptr && (col_x + col_w - 1) >= fab_x0 && col_x <= fab_x1 &&
          (geom.content_top + hit_h - 1) >= fab_y0) {
        hit_h = std::min(hit_h, std::max(dp_px(40), fab_y0 - geom.content_top));
      }
      frame_hits().add_rect(col_x, geom.content_top, col_w, hit_h,
                            static_cast<uint16_t>(WidgetId::CAL_WEEK_DAY_BASE + d),
                            kHitTap, static_cast<int16_t>(d));
    }
  } else {
    const int strip_h = std::max(ly.min_row_hit_px(), dp_px(48));
    const int strip_cy = geom.content_top + strip_h / 2;
    const int strip_safe = ly.band_safe_span(strip_cy, strip_h, dp_px(12));
    const int strip_w = std::min(strip_safe, ly.max_content_w(360));
    const int gap = std::max(3, dp_px(4));
    const int cap_w = std::max(24, (strip_w - 6 * gap) / 7);
    const int tot_strip_w = 7 * cap_w + 6 * gap;
    const int x0_strip = ctx.cx - tot_strip_w / 2;
    const UiFontView lbl_font = (ctx.font_micro != nullptr) ? ctx.font_micro : ctx.font_small;

    for (int d = 0; d < 7; ++d) {
      const int32_t d_ymd = add_days_ymd(week_start, d);
      int yy = 2026, mm = 1, dd = 1;
      (void)split_ymd(d_ymd, yy, mm, dd);
      const int wd = weekday_sun0_from_ymd(d_ymd);
      const bool is_today = (d_ymd == today_ymd);
      const bool is_sel = (d_ymd == rs.cal.selected_ymd);

      const int cx_d = x0_strip + d * (cap_w + gap) + cap_w / 2;
      const UiColor brd_c = is_today ? ctx.theme_primary : (is_sel ? ctx.col_silver : kChromeCardBorder);
      render_card_box(it, cx_d - cap_w / 2, strip_cy - strip_h / 2, cap_w, strip_h,
                      kChromeGlassTint, brd_c, kRadiusKeyPx());

      ui::shadow_print(it, cx_d, strip_cy - strip_h / 4 - 1, lbl_font,
                       is_today ? ctx.theme_primary : ctx.col_slate,
                       TextAlign::CENTER, kSingleWeekdaysSun0[wd]);

      char dd_buf[8];
      std::snprintf(dd_buf, sizeof(dd_buf), "%d", dd);
      ui::shadow_print(it, cx_d, strip_cy + dp_px(3), ctx.font_small,
                       is_today ? ctx.theme_primary : ctx.col_white, TextAlign::CENTER, dd_buf);

      uint8_t dot_cals[3]{};
      const int n_dots = collect_calendar_day_dots(d_ymd, dot_cals, store);
      if (n_dots > 0) {
        const int dot_y = strip_cy + strip_h / 2 - dp_px(6);
        const int dot_sp = dp_px(6);
        const int dx0 = cx_d - ((n_dots - 1) * dot_sp) / 2;
        for (int di = 0; di < n_dots; ++di) {
          ui::draw_aa_disc(it, static_cast<float>(dx0 + di * dot_sp), static_cast<float>(dot_y),
                           dp_f(2.1f), event_accent_color(ctx, dot_cals[di], sources, source_cnt));
        }
      }

      frame_hits().add_centered_rect(cx_d, strip_cy, cap_w, strip_h,
                                     static_cast<uint16_t>(WidgetId::CAL_WEEK_DAY_BASE + d),
                                     kHitTap, static_cast<int16_t>(d));
    }

    int week_idxs[kMaxCalendarWindowEvents]{};
    int week_cnt = 0;
    for (int i = 0; i < store.count && week_cnt < kMaxCalendarWindowEvents; ++i) {
      const auto &ev = store.events[i];
      if (ev.end_ymd >= week_start && ev.start_ymd <= week_end) {
        week_idxs[week_cnt++] = i;
      }
    }

    CalSubheaderGeom list_geom = geom;
    list_geom.content_top = strip_cy + strip_h / 2 + dp_px(8);
    const char *empty_msg = can_add ? "No events this week — tap +" : "No events this week";
    render_event_list_cards(it, ctx, list_geom, week_idxs, week_cnt, rs.cal.week_page,
                            today_ymd, now_min, prefs.is_24h(), true,
                            store.events, store.count, syncing_active && store.window_start_ymd == 0,
                            sources, source_cnt, empty_msg, /*interactive=*/true, fab);
  }
}

LATTER_NOINLINE void render_month_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                      DeviceRuntimeState &rs, const PersistedDevicePrefs &prefs,
                      int32_t today_ymd, const CalendarWindowStore &store,
                      const CalendarSourceMeta *sources, int source_cnt,
                      const CalendarAddFabGeom *fab) {
  int sel_y = 2026, sel_m = 1, sel_d = 1, tod_y = 2026, tod_m = 1, tod_d = 1;
  (void)split_ymd(rs.cal.selected_ymd, sel_y, sel_m, sel_d);
  (void)split_ymd(today_ymd, tod_y, tod_m, tod_d);

  char period_buf[36];
  std::snprintf(period_buf, sizeof(period_buf), "%s %d",
                kFullMonths[std::clamp(sel_m - 1, 0, 11)], sel_y);
  const auto &ly = layout();
  const bool wide_cal = ly.cal_wide_layout();
  const auto geom = render_calendar_subheader(it, ctx, "MONTH VIEW", period_buf,
                                              (sel_y != tod_y) || (sel_m != tod_m));

  const bool monday_first = (prefs.calendar_week_start == 1U);
  const int32_t grid_start = start_of_week_ymd(make_ymd(sel_y, sel_m, 1), monday_first);

  const UiFontView hdr_font = (ctx.font_micro != nullptr) ? ctx.font_micro : ctx.font_small;
  const UiFontView cell_font = (!wide_cal && ctx.font_micro != nullptr) ? ctx.font_micro : ctx.font_small;

  const int wd_y = geom.content_top + dp_px(9);
  const int grid_top = wd_y + dp_px(14);
  const int grid_h = std::max(dp_px(120), geom.content_bot - grid_top);
  const int row_h = grid_h / 6;

  const int safe_top = ly.safe_span(wd_y, dp_px(14));
  const int safe_bot = ly.safe_span(grid_top + 6 * row_h - 2, dp_px(16));
  const int grid_w = std::min({safe_top, safe_bot, wide_cal ? ly.max_content_w(920) : ly.max_content_w(356)});
  const int col_w = std::max(24, grid_w / 7);
  const int eff_grid_w = col_w * 7;
  const int grid_x0 = ctx.cx - eff_grid_w / 2;

  const int fab_x0 = (fab != nullptr) ? (fab->cx - fab->hit_r - 2) : SCREEN_W;
  const int fab_x1 = (fab != nullptr) ? (fab->cx + fab->hit_r + 2) : -1;
  const int fab_y0 = (fab != nullptr) ? (fab->cy - fab->hit_r - 2) : SCREEN_H;
  const int fab_y1 = (fab != nullptr) ? (fab->cy + fab->hit_r + 2) : -1;

  for (int c = 0; c < 7; ++c) {
    const int wd = monday_first ? ((c + 1) % 7) : c;
    const int cx_c = grid_x0 + c * col_w + col_w / 2;
    const char *lbl = wide_cal ? kUpperWeekdaysSun0[wd] : kSingleWeekdaysSun0[wd];
    ui::shadow_print(it, cx_c, wd_y, hdr_font, ctx.col_silver, TextAlign::CENTER, lbl);
  }

  const int raw_ring_r = std::min(col_w, row_h) / 2 - dp_px(wide_cal ? 6 : 3);
  const int max_ring_for_dots = std::max(dp_px(8), (row_h - dp_px(wide_cal ? 14 : 10)) / 2);
  const int ring_r = std::max(dp_px(8), std::min(raw_ring_r, max_ring_for_dots));
  const float dot_r = dp_f(wide_cal ? 2.6f : 1.9f);
  const int dot_sp = dp_px(wide_cal ? 7 : 5);

  for (int r = 0; r < 6; ++r) {
    const int row_y0 = grid_top + r * row_h;

    for (int c = 0; c < 7; ++c) {
      const int cell_idx = r * 7 + c;
      const int32_t cell_ymd = add_days_ymd(grid_start, cell_idx);
      int cy_v = 2026, cm_v = 1, cd_v = 1;
      (void)split_ymd(cell_ymd, cy_v, cm_v, cd_v);
      const bool in_month = (cm_v == sel_m && cy_v == sel_y);
      const bool is_today = (cell_ymd == today_ymd);
      const bool is_sel = (cell_ymd == rs.cal.selected_ymd);

      const int cell_x0 = grid_x0 + c * col_w;
      const int cell_cx = cell_x0 + col_w / 2;
      const int num_cy = row_y0 + (row_h - dp_px(wide_cal ? 10 : 6)) / 2;

      if (is_today) {
        ui::draw_aa_ring(it, static_cast<float>(cell_cx), static_cast<float>(num_cy),
                         static_cast<float>(ring_r), dp_f(wide_cal ? 2.0f : 1.6f), ctx.theme_primary);
      } else if (is_sel && in_month) {
        ui::draw_aa_ring(it, static_cast<float>(cell_cx), static_cast<float>(num_cy),
                         static_cast<float>(ring_r), dp_f(1.3f), kChromeCardBrdOn);
      }

      char d_buf[8];
      std::snprintf(d_buf, sizeof(d_buf), "%d", cd_v);
      const UiColor fg = is_today ? ctx.theme_primary : (in_month ? ctx.col_white : kChromeSubtle);
      ui::shadow_print(it, cell_cx, num_cy, cell_font, fg, TextAlign::CENTER, d_buf);

      uint8_t dot_cals[3]{};
      const int n_dots = collect_calendar_day_dots(cell_ymd, dot_cals, store);
      if (n_dots > 0) {
        const int dot_y = row_y0 + row_h - dp_px(wide_cal ? 6 : 3);
        const int dx0 = cell_cx - ((n_dots - 1) * dot_sp) / 2;
        for (int di = 0; di < n_dots; ++di) {
          const UiColor dc = event_accent_color(ctx, dot_cals[di], sources, source_cnt);
          ui::draw_aa_disc(it, static_cast<float>(dx0 + di * dot_sp), static_cast<float>(dot_y), dot_r, dc);
        }
      }

      if (wide_cal) {
        int cw = col_w;
        int ch = row_h;
        bool skip_cell = false;
        if (fab != nullptr &&
            (cell_x0 + cw - 1) >= fab_x0 && cell_x0 <= fab_x1 &&
            (row_y0 + ch - 1) >= fab_y0 && row_y0 <= fab_y1) {
          const int cand_w = (cell_x0 < fab_x0 - 8) ? std::min(cw, fab_x0 - cell_x0) : 0;
          const int cand_h = (row_y0 < fab_y0 - 8) ? std::min(ch, fab_y0 - row_y0) : 0;
          if (cand_w > 0 && cand_h > 0) {
            if ((cw * cand_h) >= (cand_w * ch)) {
              ch = cand_h;
            } else {
              cw = cand_w;
            }
          } else if (cand_w > 0) {
            cw = cand_w;
          } else if (cand_h > 0) {
            ch = cand_h;
          } else {
            skip_cell = true;
          }
        }
        if (!skip_cell && cw > 0 && ch > 0) {
          frame_hits().add_rect(cell_x0, row_y0, cw, ch,
                                static_cast<uint16_t>(WidgetId::CAL_MONTH_CELL_BASE + cell_idx),
                                kHitTap, static_cast<int16_t>(cell_idx));
        }
      }
    }

    if (!wide_cal) {
      const int hit_pad = std::max(0, (ly.min_hit_px() - row_h + 1) / 2);
      int row_hit_w = eff_grid_w;
      if (fab != nullptr &&
          (row_y0 + row_h - 1 + hit_pad) >= fab_y0 && (row_y0 - hit_pad) <= fab_y1 &&
          (grid_x0 + row_hit_w - 1 + hit_pad) >= fab_x0) {
        const int clipped_w = fab_x0 - grid_x0 - hit_pad;
        if (clipped_w > 0) {
          row_hit_w = std::min(row_hit_w, clipped_w);
        }
      }
      frame_hits().add_rect(grid_x0, row_y0, row_hit_w, row_h,
                            static_cast<uint16_t>(WidgetId::CAL_MONTH_WEEK_BASE + r),
                            kHitTap, static_cast<int16_t>(r), hit_pad);
    }
  }
}


}  // namespace

void render_calendar_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  auto &store = calendar_window_store();

  const bool time_ok = ctx.now.is_valid() && ctx.now.year >= 2020;
  const int32_t today_ymd = resolve_today_ymd(ctx);
  sync_calendar_today_anchor(rs.cal, today_ymd, time_ok);

  const bool syncing_active = is_calendar_window_loading_active(store, ctx.now_ms);
  if (store.loading && !syncing_active) {
    store.loading = false;
    store.loading_started_ms = 0U;
  }

  const int now_min = ctx.now.is_valid()
      ? (static_cast<int>(ctx.now.hour) * 60 + static_cast<int>(ctx.now.minute))
      : -1;

  static_assert(std::is_trivially_copyable_v<CalendarSourceMeta>,
                "CalendarSourceMeta must stay POD for evictable PSRAM scratch");
  static CalendarSourceMeta *s_sources = nullptr;
  static CalendarSourceMeta *s_writable = nullptr;
  static const bool s_cal_scratch_evictor_reg = register_psram_cache_evictor([]() noexcept {
    if (s_sources != nullptr) {
      ui_psram_free(s_sources);
      s_sources = nullptr;
    }
    if (s_writable != nullptr) {
      ui_psram_free(s_writable);
      s_writable = nullptr;
    }
  });
  (void)s_cal_scratch_evictor_reg;
  if (s_sources == nullptr) {
    s_sources = static_cast<CalendarSourceMeta *>(
        ui_psram_calloc(static_cast<size_t>(kMaxCalendarSources), sizeof(CalendarSourceMeta)));
  }
  if (s_writable == nullptr) {
    s_writable = static_cast<CalendarSourceMeta *>(
        ui_psram_calloc(static_cast<size_t>(kMaxCalendarSources), sizeof(CalendarSourceMeta)));
  }
  CalendarSourceMeta *sources = s_sources;
  const int source_cnt = parse_calendar_sources_meta(calendar_state().calendars_meta, sources);
  CalendarSourceMeta *writable_sources = s_writable;
  const int writable_cnt = (writable_sources != nullptr)
      ? collect_writable_calendar_sources(calendar_state().calendars_meta, writable_sources, nullptr)
      : 0;

  if (rs.cal.drilldown == CalDrilldown::DETAIL) {
    render_calendar_detail_drilldown(it, ctx, rs, prefs, today_ymd, store, sources, source_cnt);
    return;
  }
  if (rs.cal.drilldown == CalDrilldown::ADD_STEP1) {
    render_calendar_add_step1(it, ctx, rs, writable_sources, writable_cnt);
    return;
  }
  if (rs.cal.drilldown == CalDrilldown::ADD_STEP2) {
    render_calendar_add_step2(it, ctx, rs, prefs, today_ymd);
    return;
  }
  if (rs.cal.drilldown >= CalDrilldown::PICK_TITLE && rs.cal.drilldown <= CalDrilldown::PICK_REPEAT) {
    render_calendar_picker_drilldown(it, ctx, rs, writable_sources, writable_cnt);
    return;
  }

  const int sub = std::clamp(rs.cal.subpage, CalendarSubpage::OVERVIEW, CalendarSubpage::MONTH);
  rs.cal.subpage = sub;

  const bool show_add_fab = (writable_cnt > 0);
  const CalendarAddFabGeom fab = compute_calendar_add_fab_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0,
      LATTER_PANEL_PPI, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY);
  const CalendarAddFabGeom *fab_ptr = show_add_fab ? &fab : nullptr;

  if (sub == CalendarSubpage::DAY) {
    render_day_tab(it, ctx, rs, prefs, today_ymd, now_min, store, syncing_active, sources, source_cnt, show_add_fab, fab_ptr);
  } else if (sub == CalendarSubpage::WEEK) {
    render_week_tab(it, ctx, rs, prefs, today_ymd, now_min, store, syncing_active, sources, source_cnt, show_add_fab, fab_ptr);
  } else if (sub == CalendarSubpage::MONTH) {
    render_month_tab(it, ctx, rs, prefs, today_ymd, store, sources, source_cnt, fab_ptr);
  } else {
    render_overview_tab(it, ctx, rs, prefs, today_ymd, now_min, store, syncing_active, sources, source_cnt, show_add_fab, fab_ptr);
  }

  render_calendar_mode_bar(it, ctx, sub);

  if (show_add_fab) {
    render_glass_circle(it, fab.cx, fab.cy, fab.vis_r,
                        ui::chrome_card_bg_on(), ctx.theme_primary,
                        GlassVariant::Clear, ctx.col_white);
    const int plus_r = std::max(7, (fab.vis_r * 45) / 100);
    render_mdi_icon(it, "mdi:plus", fab.cx, fab.cy, std::max(14, 2 * plus_r), ctx.col_white, true);
    frame_hits().add_circle(fab.cx, fab.cy, fab.vis_r,
                            WidgetId::CAL_ADD_BTN,
                            kHitTap | kHitCircle,
                            0, fab.hit_pad);
  }
}

namespace touch_detail {

void ensure_calendar_window_for_ymd(int32_t anchor_ymd,
                                    const PersistedDevicePrefs &prefs,
                                    bool force) {
  auto &store = calendar_window_store();
  const auto &rs = runtime_state();
  const uint8_t eff_days = (rs.nav.session_calendar_lookahead_days > 0U)
                               ? rs.nav.session_calendar_lookahead_days
                               : prefs.calendar_lookahead_days_val();
  const int lookahead = static_cast<int>(eff_days);
  int ay = 2026, am = 1, ad = 1;
  (void)split_ymd(anchor_ymd, ay, am, ad);
  const int32_t month_grid_start =
      start_of_week_ymd(make_ymd(ay, am, 1), prefs.calendar_week_start == 1U);
  const bool out_of_bounds =
      (store.window_start_ymd == 0) ||
      (store.window_start_ymd > month_grid_start) ||
      (anchor_ymd < add_days_ymd(store.window_start_ymd, 14)) ||
      (anchor_ymd > add_days_ymd(store.window_end_ymd, -21));
  if (!force && !out_of_bounds) return;

  const int32_t want_start =
      std::min(add_days_ymd(anchor_ymd, -35), add_days_ymd(month_grid_start, -7));
  const int32_t want_end = add_days_ymd(anchor_ymd, std::max(62, lookahead + 7));
  char s_iso[12];
  char e_iso[12];
  format_ymd_iso(want_start, s_iso);
  format_ymd_iso(want_end, e_iso);
  store.loading = true;
  store.loading_started_ms = hal_millis_now();
  latter_core::emit_calendar_fetch_window(s_iso, e_iso, lookahead);
}

bool step_calendar_period(DeviceRuntimeState &rs,
                          const PersistedDevicePrefs &prefs,
                          int32_t today_ymd,
                          int dir,
                          bool include_overview) {
  if (dir == 0) return false;
  if (include_overview && rs.cal.subpage == CalendarSubpage::OVERVIEW) {
    static constexpr uint8_t kHorizons[4] = {7U, 14U, 30U, 60U};
    const uint8_t cur_d = (rs.nav.session_calendar_lookahead_days > 0U)
                              ? rs.nav.session_calendar_lookahead_days
                              : prefs.calendar_lookahead_days_val();
    int idx = 2;
    for (int i = 0; i < 4; ++i) {
      if (kHorizons[i] == cur_d) { idx = i; break; }
    }
    const uint8_t next_d = kHorizons[std::clamp(idx + dir, 0, 3)];
    if (next_d != cur_d) {
      rs.nav.session_calendar_lookahead_days = next_d;
      rs.cal.overview_page = 0;
      ensure_calendar_window_for_ymd(today_ymd, prefs);
    }
    return true;
  }
  if (rs.cal.subpage == CalendarSubpage::DAY) {
    rs.cal.selected_ymd = add_days_ymd(rs.cal.selected_ymd, dir);
    rs.cal.day_page = 0;
    ensure_calendar_window_for_ymd(rs.cal.selected_ymd, prefs);
    return true;
  }
  if (rs.cal.subpage == CalendarSubpage::WEEK) {
    rs.cal.selected_ymd = add_days_ymd(rs.cal.selected_ymd, dir * 7);
    rs.cal.week_page = 0;
    ensure_calendar_window_for_ymd(rs.cal.selected_ymd, prefs);
    return true;
  }
  if (rs.cal.subpage == CalendarSubpage::MONTH) {
    rs.cal.selected_ymd = add_months_ymd(rs.cal.selected_ymd, dir);
    ensure_calendar_window_for_ymd(rs.cal.selected_ymd, prefs);
    return true;
  }
  return false;
}

}  // namespace touch_detail

namespace {

inline CalendarSourceMeta *cal_touch_sources_scratch() {
  static_assert(std::is_trivially_copyable_v<CalendarSourceMeta>,
                "CalendarSourceMeta must stay POD for evictable PSRAM scratch");
  static CalendarSourceMeta *s_buf = nullptr;
  static const bool s_touch_cal_evictor_reg = register_psram_cache_evictor([]() noexcept {
    if (s_buf != nullptr) {
      ui_psram_free(s_buf);
      s_buf = nullptr;
    }
  });
  (void)s_touch_cal_evictor_reg;
  if (s_buf == nullptr) {
    s_buf = static_cast<CalendarSourceMeta *>(
        ui_psram_calloc(static_cast<size_t>(kMaxCalendarSources), sizeof(CalendarSourceMeta)));
  }
  return s_buf;
}

inline void open_calendar_composer(DeviceRuntimeState &rs,
                                   const UiTouchRuntime &rt,
                                   int32_t today_ymd,
                                   uint32_t now_ms) {
  touch_detail::stop_calendar_dictation_if_active(rs, rt, now_ms);
  const int writable_cnt =
      collect_writable_calendar_sources(calendar_state().calendars_meta, nullptr, nullptr);
  rs.cal.drilldown = CalDrilldown::ADD_STEP1;
  rs.cal.delete_confirm_open = false;
  rs.cal.picker_page = 0;
  rs.cal.draft_ymd = (rs.cal.subpage == CalendarSubpage::OVERVIEW || rs.cal.selected_ymd <= 0)
                         ? today_ymd
                         : rs.cal.selected_ymd;
  rs.cal.draft_title = "Reminder";
  rs.cal.draft_location.clear();
  rs.cal.draft_rrule_idx = 0U;
  rs.cal.draft_all_day = false;
  rs.cal.draft_cal_idx =
      (writable_cnt > 0)
          ? static_cast<uint8_t>(std::clamp<int>(rs.cal.draft_cal_idx, 0, writable_cnt - 1))
          : 0U;
  const int next_h = (rt.time_valid && rt.time_hour >= 0)
                         ? ((rt.time_hour >= 23) ? 23 : std::clamp(rt.time_hour + 1, 8, 22))
                         : 9;
  rs.cal.draft_start_min = static_cast<int16_t>(next_h * 60);
  rs.cal.draft_end_min = static_cast<int16_t>(std::min(1440, (next_h + 1) * 60));
  rs.cal.draft_time_field = 0U;
}

inline void submit_calendar_draft_event(DeviceRuntimeState &rs, uint32_t now_ms) {
  CalendarSourceMeta *writable_sources = cal_touch_sources_scratch();
  const int writable_cnt = (writable_sources != nullptr)
      ? collect_writable_calendar_sources(calendar_state().calendars_meta, writable_sources, nullptr)
      : 0;
  std::string_view cal_ent{};
  if (writable_cnt > 0) {
    const int w_idx = std::clamp<int>(rs.cal.draft_cal_idx, 0, writable_cnt - 1);
    cal_ent = writable_sources[w_idx].entity_id;
  }
  const std::string_view title_sv =
      rs.cal.draft_title.empty() ? std::string_view("Reminder") : std::string_view(rs.cal.draft_title);
  const int r_idx = std::clamp<int>(rs.cal.draft_rrule_idx, 0, 6);
  const std::string_view rrule_sv = kCalRepeatRrules[r_idx];
  const int32_t ev_ymd = (rs.cal.draft_ymd > 0) ? rs.cal.draft_ymd : 20260101;

  if (rs.cal.draft_all_day) {
    char s_date[12];
    char e_date[12];
    format_ymd_iso(ev_ymd, s_date);
    format_ymd_iso(add_days_ymd(ev_ymd, 1), e_date);
    latter_core::emit_calendar_create_event(
        cal_ent, title_sv, true, s_date, e_date, rs.cal.draft_location, rrule_sv);
  } else {
    const int s_min = std::clamp<int>(rs.cal.draft_start_min, 0, 1425);
    const int e_min = std::clamp<int>(std::max<int>(rs.cal.draft_end_min, s_min + 15), 15, 1440);
    char s_date[12];
    char e_date[12];
    format_ymd_iso(ev_ymd, s_date);
    const int32_t end_ymd = (e_min >= 1440) ? add_days_ymd(ev_ymd, 1) : ev_ymd;
    const int eff_e_min = (e_min >= 1440) ? 0 : e_min;
    format_ymd_iso(end_ymd, e_date);
    char s_dt[32];
    char e_dt[32];
    std::snprintf(s_dt, sizeof(s_dt), "%sT%02d:%02d:00", s_date, s_min / 60, s_min % 60);
    std::snprintf(e_dt, sizeof(e_dt), "%sT%02d:%02d:00", e_date, eff_e_min / 60, eff_e_min % 60);
    latter_core::emit_calendar_create_event(
        cal_ent, title_sv, false, s_dt, e_dt, rs.cal.draft_location, rrule_sv);
  }

  rs.cal.selected_ymd = ev_ymd;
  rs.cal.drilldown = CalDrilldown::NONE;
  rs.cal.delete_confirm_open = false;
  rs.cal.feedback_text = std::string("Added: ") + std::string(title_sv);
  rs.cal.feedback_ms = now_ms;
  auto &st = calendar_window_store();
  st.loading = true;
  st.loading_started_ms = now_ms;
}

class CalendarAppModule final : public IApp {
 public:
  int id() const noexcept override { return PageId::CALENDAR; }
  const char *route() const noexcept override { return "app:calendar"; }
  bool has_mode_bar() const noexcept override { return true; }
  bool uses_wallpaper_backdrop() const noexcept override { return true; }
  bool is_at_root(const DeviceRuntimeState &rs, const PersistedDevicePrefs &) const noexcept override {
    return rs.cal.drilldown == CalDrilldown::NONE && !rs.cal.delete_confirm_open;
  }
  bool shows_hhmm(int) const noexcept override { return true; }
  void on_enter(uint32_t) noexcept override {
    auto &rs = runtime_state();
    const auto &prefs = persisted_prefs();
    const auto &rt = touch_engine().runtime();
    const int32_t today_ymd = touch_detail::resolve_touch_today_ymd(rt);
    switch (prefs.calendar_default_tab_enum()) {
      case CalendarDefaultTab::Day:   rs.cal.subpage = CalendarSubpage::DAY; break;
      case CalendarDefaultTab::Week:  rs.cal.subpage = CalendarSubpage::WEEK; break;
      case CalendarDefaultTab::Month: rs.cal.subpage = CalendarSubpage::MONTH; break;
      case CalendarDefaultTab::Overview:
      default:                        rs.cal.subpage = CalendarSubpage::OVERVIEW; break;
    }
    rs.cal.drilldown = CalDrilldown::NONE;
    rs.cal.delete_confirm_open = false;
    rs.cal.selected_ymd = today_ymd;
    rs.cal.overview_page = 0;
    rs.cal.day_page = 0;
    rs.cal.week_page = 0;
    rs.cal.picker_page = 0;
    touch_detail::snap_mode_bar_entry(0, rs.cal.subpage);
    touch_detail::ensure_calendar_window_for_ymd(
        today_ymd, prefs, calendar_window_store().window_start_ymd == 0);
  }
  void on_exit(uint32_t now_ms) noexcept override {
    touch_detail::stop_calendar_dictation_if_active(
        runtime_state(), touch_engine().runtime(), now_ms);
  }
  uint32_t state_rev(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const auto &prefs = ctx.prefs();
    Fnv1a32 h;
    h.add_u32(calendar_state().rev);
    h.add_u32(calendar_window_store().rev);
    h.add_bool(is_calendar_window_loading_active(calendar_window_store(), ctx.now_ms));
    h.add_i32(rs.cal.selected_ymd);
    h.add_i32(rs.cal.selected_event_idx + 2);
    h.add_u8(rs.cal.dictation_field);
    h.add_i32(rs.cal.draft_ymd);
    h.add_i32(rs.cal.draft_start_min + 2);
    h.add_i32(rs.cal.draft_end_min + 2);
    h.add_bool(rs.cal.draft_all_day);
    h.add_u8(rs.cal.draft_time_field);
    h.add_u8(rs.cal.draft_cal_idx);
    h.add_u8(rs.cal.draft_rrule_idx);
    h.add_u8(prefs.calendar_lookahead_days);
    h.add_u8(rs.nav.session_calendar_lookahead_days);
    h.add_u8(prefs.calendar_week_start);
    h.add_bool(prefs.is_24h());
    const bool fb_vis = is_feedback_active(ctx.now_ms, rs.cal.feedback_ms, kCalFeedbackDurationMs, rs.cal.feedback_text);
    h.add_bool(fb_vis);
    if (fb_vis) {
      h.add_bytes(rs.cal.feedback_text);
    }
    h.add_str(rs.cal.draft_title);
    h.add_str(rs.cal.draft_location);
    return h.finish_non_zero();
  }
  void render(Rgb565Surface &it, const UiFrameContext &ctx) override {
    render_calendar_page(it, ctx);
  }
  bool on_swipe(const SwipeEvent &ev) override {
    auto &rs = runtime_state();
    const auto &prefs = persisted_prefs();
    const auto &ly = layout();
    if (rs.cal.delete_confirm_open || ev.rt == nullptr) return false;
    if (rs.cal.drilldown >= CalDrilldown::PICK_TITLE &&
        rs.cal.drilldown <= CalDrilldown::PICK_REPEAT &&
        ev.v_dir != 0 && ev.start_y < ly.chin_guard_y()) {
      int opt_cnt = 10;
      if (rs.cal.drilldown == CalDrilldown::PICK_LOCATION) {
        opt_cnt = 1 + touch_detail::count_calendar_locations_catalog(calendar_state().locations_catalog, 15);
      } else if (rs.cal.drilldown == CalDrilldown::PICK_CALENDAR) {
        opt_cnt = std::max(1, collect_writable_calendar_sources(calendar_state().calendars_meta, nullptr, nullptr));
      } else if (rs.cal.drilldown == CalDrilldown::PICK_REPEAT) {
        opt_cnt = 7;
      }
      bool changed = false;
      rs.cal.picker_page = touch_detail::step_v_pager_swipe(
          rs.cal.picker_page, 0, std::max(0, (opt_cnt - 1) / 5),
          ev.v_dir, false, PageId::CALENDAR, ev.now_ms, changed);
      ev.rt->schedule_disp();
      return true;
    }
    if (rs.cal.drilldown != CalDrilldown::NONE) return false;
    if (ev.h_dir != 0 && ev.start_y < ly.mode_bar_zone_top()) {
      const bool touch_time_ok = ev.rt->time_valid && ev.rt->time_year >= 2020;
      const int32_t today_ymd = touch_detail::resolve_touch_today_ymd(*ev.rt);
      sync_calendar_today_anchor(rs.cal, today_ymd, touch_time_ok);
      if (touch_detail::step_calendar_period(rs, prefs, today_ymd, ev.h_dir, /*include_overview=*/false)) {
        touch_detail::commit_swipe_gesture(ev.now_ms);
        mark_dirty_full();
        ev.rt->schedule_disp();
        return true;
      }
    }
    if (ev.v_dir != 0 && ev.start_y < ly.mode_bar_zone_top()) {
      const int per_page = ly.cal_events_per_page(
          !ly.cal_wide_layout() && rs.cal.subpage == CalendarSubpage::WEEK);
      const auto &store = calendar_window_store();
      const int32_t today_ymd = touch_detail::resolve_touch_today_ymd(*ev.rt);
      const int now_min = (ev.rt->time_valid && ev.rt->time_hour >= 0)
                              ? (ev.rt->time_hour * 60 + ev.rt->time_minute)
                              : -1;
      int idxs[kMaxCalendarWindowEvents]{};
      auto step_cal_pg = [&](int &pg_ref, int cnt) {
        bool changed = false;
        pg_ref = touch_detail::step_v_pager_swipe(
            pg_ref, 0, std::max(0, (std::max(1, cnt) - 1) / per_page),
            ev.v_dir, false, PageId::CALENDAR, ev.now_ms, changed);
        ev.rt->schedule_disp();
        return true;
      };
      if (rs.cal.subpage == CalendarSubpage::OVERVIEW) {
        const uint8_t eff_days = (rs.nav.session_calendar_lookahead_days > 0U)
                                     ? rs.nav.session_calendar_lookahead_days
                                     : prefs.calendar_lookahead_days_val();
        return step_cal_pg(rs.cal.overview_page, collect_calendar_overview_events(
            today_ymd, now_min, eff_days, idxs, kMaxCalendarWindowEvents, store));
      }
      if (rs.cal.subpage == CalendarSubpage::DAY) {
        return step_cal_pg(rs.cal.day_page, collect_calendar_day_events(
            rs.cal.selected_ymd, idxs, kMaxCalendarWindowEvents, store));
      }
      if (!ly.cal_wide_layout() && rs.cal.subpage == CalendarSubpage::WEEK) {
        const int32_t ws = start_of_week_ymd(rs.cal.selected_ymd, prefs.calendar_week_start == 1U);
        const int32_t we = add_days_ymd(ws, 6);
        int wcnt = 0;
        for (int i = 0; i < store.count && wcnt < kMaxCalendarWindowEvents; ++i) {
          if (store.events[i].end_ymd >= ws && store.events[i].start_ymd <= we) wcnt++;
        }
        return step_cal_pg(rs.cal.week_page, wcnt);
      }
    }
    return false;
  }
  void touch_context_bits(const DeviceRuntimeState &rs, int &out_sub, int &out_drill) const noexcept override {
    out_sub = rs.cal.subpage;
    out_drill = (rs.cal.drilldown & 0x1F) | (rs.cal.delete_confirm_open ? 0x40 : 0);
  }
  bool live_sec_active(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    if (cal_dictation_active(rs)) return true;
    const int cur_sub = compute_active_subpage_id(rs);
    const bool fb_vis = is_feedback_active(
        ctx.now_ms, rs.cal.feedback_ms, kCalFeedbackDurationMs, rs.cal.feedback_text);
    const bool loading_vis = is_calendar_window_loading_active(calendar_window_store(), ctx.now_ms);
    if (dirty_band().last_page != PageId::CALENDAR || dirty_band().last_subpage != cur_sub) {
      last_fb_vis_ = fb_vis;
      last_loading_ = loading_vis;
    } else {
      if (fb_vis != last_fb_vis_) {
        last_fb_vis_ = fb_vis;
        if (!fb_vis) mark_dirty_full();
      }
      if (loading_vis != last_loading_) {
        last_loading_ = loading_vis;
        if (!loading_vis) mark_dirty_full();
      }
    }
    return false;
  }
  bool on_touch_down(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &prefs = persisted_prefs();
    const auto &rt = ev.engine->runtime();
    auto &gest = touch_gesture();
    const uint16_t wid = ev.widget_id;
    const uint32_t now_ms = ev.now_ms;
    const uint32_t tkey = make_tap_target_key(PageId::CALENDAR, wid, ev.param);

    const bool touch_time_ok = rt.time_valid && rt.time_year >= 2020;
    const int32_t today_ymd = touch_detail::resolve_touch_today_ymd(rt);
    sync_calendar_today_anchor(rs.cal, today_ymd, touch_time_ok);

    if (wid == WidgetId::BACK_BUTTON && touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      gest.active = false;
      if (rs.cal.delete_confirm_open) {
        rs.cal.delete_confirm_open = false;
      } else if (rs.cal.drilldown == CalDrilldown::DETAIL) {
        rs.cal.drilldown = CalDrilldown::NONE;
      } else if ((rs.cal.drilldown >= CalDrilldown::PICK_TITLE &&
                  rs.cal.drilldown <= CalDrilldown::PICK_REPEAT) ||
                 rs.cal.drilldown == CalDrilldown::ADD_STEP2) {
        rs.cal.drilldown = CalDrilldown::ADD_STEP1;
      } else if (rs.cal.drilldown == CalDrilldown::ADD_STEP1) {
        touch_detail::stop_calendar_dictation_if_active(rs, rt, now_ms);
        rs.cal.drilldown = CalDrilldown::NONE;
      }
      mark_dirty_full();
      rt.schedule_disp();
      return true;
    }

    if (rs.cal.drilldown == CalDrilldown::NONE &&
        (wid == WidgetId::CAL_NAV_PREV || wid == WidgetId::CAL_NAV_NEXT) &&
        touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
      gest.active = false;
      const int dir = (wid == WidgetId::CAL_NAV_NEXT) ? 1 : -1;
      (void)touch_detail::step_calendar_period(rs, prefs, today_ymd, dir, /*include_overview=*/true);
      mark_dirty_full();
      rt.schedule_disp();
      return true;
    }

    if (rs.cal.drilldown == CalDrilldown::ADD_STEP2) {
      if ((wid == WidgetId::CAL_ADD_DATE_PREV || wid == WidgetId::CAL_ADD_DATE_NEXT) &&
          touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
        gest.active = false;
        rs.cal.draft_ymd = add_days_ymd(rs.cal.draft_ymd, (wid == WidgetId::CAL_ADD_DATE_NEXT) ? 1 : -1);
        rt.schedule_disp();
        return true;
      }
      if (!rs.cal.draft_all_day &&
          wid >= WidgetId::STEPPER_BASE && wid < WidgetId::STEPPER_BASE + 4 &&
          touch_router().allow_tap(now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
        gest.active = false;
        static constexpr int kDeltas[4] = {-60, -15, 15, 60};
        const int delta = kDeltas[static_cast<int>(wid - WidgetId::STEPPER_BASE)];
        if (rs.cal.draft_time_field == 0U) {
          const int dur = std::max(15, static_cast<int>(rs.cal.draft_end_min) - static_cast<int>(rs.cal.draft_start_min));
          const int next_s = std::clamp(static_cast<int>(rs.cal.draft_start_min) + delta, 0, 1425);
          rs.cal.draft_start_min = static_cast<int16_t>(next_s);
          rs.cal.draft_end_min = static_cast<int16_t>(std::clamp(next_s + dur, next_s + 15, 1440));
        } else {
          const int min_e = static_cast<int>(rs.cal.draft_start_min) + 15;
          rs.cal.draft_end_min = static_cast<int16_t>(
              std::clamp(static_cast<int>(rs.cal.draft_end_min) + delta, min_e, 1440));
        }
        rt.schedule_disp();
      }
    }
    return true;
  }
  bool on_hit(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &prefs = persisted_prefs();
    const auto &rt = ev.engine->runtime();
    const uint16_t wid = ev.widget_id;
    const uint32_t now_rel = ev.now_ms;
    const uint32_t tkey = make_tap_target_key(PageId::CALENDAR, wid, ev.param);
    const int32_t today_ymd = touch_detail::resolve_touch_today_ymd(rt);
    const auto &store = calendar_window_store();

    if (rs.cal.delete_confirm_open) {
      if ((wid == WidgetId::CONFIRM_CANCEL || wid == WidgetId::NONE) &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rs.cal.delete_confirm_open = false;
        mark_dirty_full();
        rt.schedule_disp();
      } else if (wid == WidgetId::CONFIRM_ACCEPT &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        if (rs.cal.selected_event_idx >= 0 && rs.cal.selected_event_idx < store.count) {
          const auto &cev = store.events[rs.cal.selected_event_idx];
          CalendarSourceMeta *sources = cal_touch_sources_scratch();
          const int src_cnt = parse_calendar_sources_meta(calendar_state().calendars_meta, sources);
          const std::string_view ent_sv =
              (static_cast<int>(cev.cal_idx) < src_cnt) ? std::string_view(sources[cev.cal_idx].entity_id)
                                                        : std::string_view{};
          if (!ent_sv.empty() && cev.uid[0] != '\0') {
            latter_core::emit_calendar_delete_event(ent_sv, cev.uid, cev.recurrence_id);
            rs.cal.feedback_text = "Event deleted";
            rs.cal.feedback_ms = now_rel;
            auto &mut_store = calendar_window_store();
            mut_store.loading = true;
            mut_store.loading_started_ms = now_rel;
          }
        }
        rs.cal.delete_confirm_open = false;
        rs.cal.drilldown = CalDrilldown::NONE;
        mark_dirty_full();
        rt.schedule_disp();
      }
    } else if (rs.cal.drilldown == CalDrilldown::DETAIL) {
      if (wid == WidgetId::CAL_DELETE_BTN &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rs.cal.delete_confirm_open = true;
        mark_dirty_full();
        rt.schedule_disp();
      }
    } else if (rs.cal.drilldown == CalDrilldown::ADD_STEP1) {
      if ((wid == WidgetId::CAL_ADD_TITLE_MIC || wid == WidgetId::CAL_ADD_LOC_MIC) &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const uint8_t target_f = (wid == WidgetId::CAL_ADD_TITLE_MIC) ? 1U : 2U;
        if (cal_dictation_active(rs)) {
          touch_detail::stop_calendar_dictation_if_active(rs, rt, now_rel, "Cancelled");
        } else {
          start_calendar_dictation(target_f, now_rel, rs);
          latter_runtime().start_dictation(DictationTarget::Calendar);
        }
        rt.schedule_disp();
      } else if ((wid == WidgetId::CAL_ADD_TITLE_BTN || wid == WidgetId::CAL_ADD_LOC_BTN ||
                  wid == WidgetId::CAL_ADD_CAL_BTN || wid == WidgetId::CAL_ADD_REPEAT_BTN ||
                  wid == WidgetId::CAL_ADD_NEXT_BTN) &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        touch_detail::stop_calendar_dictation_if_active(rs, rt, now_rel);
        rs.cal.picker_page = 0;
        if (wid == WidgetId::CAL_ADD_TITLE_BTN) rs.cal.drilldown = CalDrilldown::PICK_TITLE;
        else if (wid == WidgetId::CAL_ADD_LOC_BTN) rs.cal.drilldown = CalDrilldown::PICK_LOCATION;
        else if (wid == WidgetId::CAL_ADD_CAL_BTN) rs.cal.drilldown = CalDrilldown::PICK_CALENDAR;
        else if (wid == WidgetId::CAL_ADD_REPEAT_BTN) rs.cal.drilldown = CalDrilldown::PICK_REPEAT;
        else rs.cal.drilldown = CalDrilldown::ADD_STEP2;
        mark_dirty_full();
        rt.schedule_disp();
      }
    } else if (rs.cal.drilldown == CalDrilldown::ADD_STEP2) {
      if (wid == WidgetId::CAL_ADD_ALLDAY_BTN &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        rs.cal.draft_all_day = !rs.cal.draft_all_day;
        mark_dirty_full();
        rt.schedule_disp();
      } else if ((wid == WidgetId::CAL_ADD_START_BTN || wid == WidgetId::CAL_ADD_END_BTN) &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        rs.cal.draft_time_field = (wid == WidgetId::CAL_ADD_START_BTN) ? 0U : 1U;
        rt.schedule_disp();
      } else if (wid == WidgetId::CAL_ADD_SAVE_BTN &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        submit_calendar_draft_event(rs, now_rel);
        mark_dirty_full();
        rt.schedule_disp();
      }
    } else if (rs.cal.drilldown >= CalDrilldown::PICK_TITLE &&
               rs.cal.drilldown <= CalDrilldown::PICK_REPEAT) {
      if ((wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN) &&
          touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
        int total_opts = 10;
        if (rs.cal.drilldown == CalDrilldown::PICK_LOCATION) {
          total_opts = 1 + touch_detail::count_calendar_locations_catalog(calendar_state().locations_catalog, 15);
        } else if (rs.cal.drilldown == CalDrilldown::PICK_CALENDAR) {
          total_opts = std::max(1, collect_writable_calendar_sources(calendar_state().calendars_meta, nullptr, nullptr));
        } else if (rs.cal.drilldown == CalDrilldown::PICK_REPEAT) {
          total_opts = 7;
        }
        const int max_pg = std::max(0, (total_opts - 1) / 5);
        rs.cal.picker_page = std::clamp(rs.cal.picker_page + ((wid == WidgetId::CHEVRON_UP) ? -1 : 1), 0, max_pg);
        rt.schedule_disp();
      } else if (wid >= WidgetId::CAL_PICKER_SLOT_BASE && wid < WidgetId::CAL_PICKER_SLOT_BASE + 5 &&
                 touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int opt_idx = std::max(0, static_cast<int>(ev.param));
        if (rs.cal.drilldown == CalDrilldown::PICK_TITLE && opt_idx < 10) {
          rs.cal.draft_title = kCalTitlePresets[opt_idx];
        } else if (rs.cal.drilldown == CalDrilldown::PICK_LOCATION) {
          if (opt_idx == 0) {
            rs.cal.draft_location.clear();
          } else {
            char loc_buf[128]{};
            if (touch_detail::read_nth_calendar_location_catalog(
                    calendar_state().locations_catalog, opt_idx - 1, loc_buf, sizeof(loc_buf), 15)) {
              rs.cal.draft_location = loc_buf;
            }
          }
        } else if (rs.cal.drilldown == CalDrilldown::PICK_CALENDAR) {
          rs.cal.draft_cal_idx = static_cast<uint8_t>(opt_idx);
        } else if (rs.cal.drilldown == CalDrilldown::PICK_REPEAT && opt_idx < 7) {
          rs.cal.draft_rrule_idx = static_cast<uint8_t>(opt_idx);
        }
        rs.cal.drilldown = CalDrilldown::ADD_STEP1;
        mark_dirty_full();
        rt.schedule_disp();
      }
    } else if (wid >= WidgetId::MODE_BAR_SLOT_BASE &&
               wid < WidgetId::MODE_BAR_SLOT_BASE + kMaxDockSlots &&
               ev.hit != nullptr &&
               static_cast<int>(ev.param) == std::clamp(rs.cal.subpage, 0, 3) &&
               rs.cal.subpage != CalendarSubpage::OVERVIEW &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.cal.selected_ymd = today_ymd;
      rs.cal.day_page = 0;
      rs.cal.week_page = 0;
      touch_detail::ensure_calendar_window_for_ymd(today_ymd, prefs);
      mark_dirty_full();
      rt.schedule_disp();
      return true;
    } else if (touch_detail::handle_mode_bar_tap(
                   wid, ev.hit, now_rel, PageId::CALENDAR, 4,
                   std::clamp(rs.cal.subpage, 0, 3), nullptr, rt,
                   [&](int target_sub) {
                     rs.cal.subpage = target_sub;
                     mark_dirty_full();
                     rt.schedule_disp();
                   })) {
      return true;
    } else if (wid == WidgetId::CAL_ADD_BTN &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      if (collect_writable_calendar_sources(calendar_state().calendars_meta, nullptr, nullptr) > 0) {
        open_calendar_composer(rs, rt, today_ymd, now_rel);
        mark_dirty_full();
        rt.schedule_disp();
      }
    } else if (wid == WidgetId::CAL_TODAY_BTN &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      rs.cal.selected_ymd = today_ymd;
      rs.cal.day_page = 0;
      rs.cal.week_page = 0;
      touch_detail::ensure_calendar_window_for_ymd(today_ymd, prefs);
      mark_dirty_full();
      rt.schedule_disp();
    } else if ((wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN) &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_RAPID, tkey)) {
      const auto &ly = layout();
      const int step_d = (wid == WidgetId::CHEVRON_UP) ? -1 : 1;
      const int per_pg = ly.cal_events_per_page(
          !ly.cal_wide_layout() && rs.cal.subpage == CalendarSubpage::WEEK);
      const int now_min = (rt.time_valid && rt.time_hour >= 0) ? (rt.time_hour * 60 + rt.time_minute) : -1;
      int idxs[kMaxCalendarWindowEvents]{};
      if (rs.cal.subpage == CalendarSubpage::OVERVIEW) {
        const uint8_t eff_days = (rs.nav.session_calendar_lookahead_days > 0U)
                                     ? rs.nav.session_calendar_lookahead_days
                                     : prefs.calendar_lookahead_days_val();
        const int cnt = collect_calendar_overview_events(
            today_ymd, now_min, eff_days, idxs, kMaxCalendarWindowEvents, store);
        const int max_ev_pg = std::max(0, (std::max(1, cnt) - 1) / per_pg);
        rs.cal.overview_page = std::clamp(rs.cal.overview_page + step_d, 0, max_ev_pg);
        rt.schedule_disp();
      } else if (rs.cal.subpage == CalendarSubpage::DAY) {
        const int cnt = collect_calendar_day_events(
            rs.cal.selected_ymd, idxs, kMaxCalendarWindowEvents, store);
        const int max_ev_pg = std::max(0, (std::max(1, cnt) - 1) / per_pg);
        rs.cal.day_page = std::clamp(rs.cal.day_page + step_d, 0, max_ev_pg);
        rt.schedule_disp();
      } else if (!ly.cal_wide_layout() && rs.cal.subpage == CalendarSubpage::WEEK) {
        const int32_t ws = start_of_week_ymd(rs.cal.selected_ymd, prefs.calendar_week_start == 1U);
        const int32_t we = add_days_ymd(ws, 6);
        int wcnt = 0;
        for (int i = 0; i < store.count && wcnt < kMaxCalendarWindowEvents; ++i) {
          if (store.events[i].end_ymd >= ws && store.events[i].start_ymd <= we) wcnt++;
        }
        const int max_ev_pg = std::max(0, (std::max(1, wcnt) - 1) / per_pg);
        rs.cal.week_page = std::clamp(rs.cal.week_page + step_d, 0, max_ev_pg);
        rt.schedule_disp();
      }
    } else if (wid >= WidgetId::CAL_EVENT_BASE && wid < WidgetId::CAL_EVENT_BASE + 5 &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      const int ev_idx = static_cast<int>(ev.param);
      if (ev_idx >= 0 && ev_idx < store.count) {
        rs.cal.selected_event_idx = ev_idx;
        rs.cal.drilldown = CalDrilldown::DETAIL;
        rs.cal.delete_confirm_open = false;
        mark_dirty_full();
        rt.schedule_disp();
      }
    } else if (wid >= WidgetId::CAL_WEEK_DAY_BASE && wid < WidgetId::CAL_WEEK_DAY_BASE + 7 &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      const int32_t week_start = start_of_week_ymd(rs.cal.selected_ymd, prefs.calendar_week_start == 1U);
      rs.cal.selected_ymd = add_days_ymd(week_start, std::clamp(static_cast<int>(ev.param), 0, 6));
      rs.cal.subpage = CalendarSubpage::DAY;
      rs.cal.day_page = 0;
      touch_detail::ensure_calendar_window_for_ymd(rs.cal.selected_ymd, prefs);
      mark_dirty_full();
      rt.schedule_disp();
    } else if (wid >= WidgetId::CAL_MONTH_CELL_BASE && wid < WidgetId::CAL_MONTH_CELL_BASE + 42 &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      int sy = 2026, sm = 1, sd = 1;
      (void)split_ymd(rs.cal.selected_ymd, sy, sm, sd);
      const int32_t grid_start = start_of_week_ymd(make_ymd(sy, sm, 1), prefs.calendar_week_start == 1U);
      rs.cal.selected_ymd = add_days_ymd(grid_start, std::clamp(static_cast<int>(ev.param), 0, 41));
      rs.cal.subpage = CalendarSubpage::DAY;
      rs.cal.day_page = 0;
      touch_detail::ensure_calendar_window_for_ymd(rs.cal.selected_ymd, prefs);
      mark_dirty_full();
      rt.schedule_disp();
    } else if (wid >= WidgetId::CAL_MONTH_WEEK_BASE && wid < WidgetId::CAL_MONTH_WEEK_BASE + 6 &&
               touch_router().allow_tap(now_rel, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      int sy = 2026, sm = 1, sd = 1;
      (void)split_ymd(rs.cal.selected_ymd, sy, sm, sd);
      const int32_t grid_start = start_of_week_ymd(make_ymd(sy, sm, 1), prefs.calendar_week_start == 1U);
      const int row = std::clamp(static_cast<int>(ev.param), 0, 5);
      int32_t target_ymd = add_days_ymd(grid_start, row * 7);
      for (int d = 0; d < 7; ++d) {
        const int32_t cand = add_days_ymd(target_ymd, d);
        int cy = 0, cm = 0, cd = 0;
        if (split_ymd(cand, cy, cm, cd) && cy == sy && cm == sm) {
          target_ymd = cand;
          break;
        }
      }
      rs.cal.selected_ymd = target_ymd;
      rs.cal.subpage = CalendarSubpage::WEEK;
      rs.cal.week_page = 0;
      touch_detail::ensure_calendar_window_for_ymd(rs.cal.selected_ymd, prefs);
      mark_dirty_full();
      rt.schedule_disp();
    }
    return true;
  }

 private:
  mutable bool last_fb_vis_{false};
  mutable bool last_loading_{false};
};

}  // namespace

IApp &calendar_app_module() noexcept {
  static CalendarAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
