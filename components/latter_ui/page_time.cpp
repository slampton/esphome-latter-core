#include "ui_pages.h"
#include "ui_app_module.h"
#include "ui_control_grid.h"
#include "ui_touch_recognizer.h"
#include "touch_dispatch_internal.h"
#include "hal_display_lifecycle.h"
#include "latter_actions.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace latter_ui {
using namespace latter_core;

namespace {

const char *alarm_recurrence_label(uint8_t recurrence) {
  static constexpr const char *kLabels[4] = {"Daily", "Weekdays", "Weekends", "Once"};
  return kLabels[recurrence & 3U];
}

void format_stopwatch_tenths(uint32_t ms, char *out_buf, size_t out_sz) {
  const uint32_t total_s = ms / 1000U;
  const uint32_t tenths = (ms % 1000U) / 100U;
  if (total_s >= 3600U) {
    std::snprintf(out_buf, out_sz, "%u:%02u:%02u.%u",
                  static_cast<unsigned>(total_s / 3600U),
                  static_cast<unsigned>((total_s % 3600U) / 60U),
                  static_cast<unsigned>(total_s % 60U),
                  static_cast<unsigned>(tenths));
  } else {
    std::snprintf(out_buf, out_sz, "%02u:%02u.%u",
                  static_cast<unsigned>(total_s / 60U),
                  static_cast<unsigned>(total_s % 60U),
                  static_cast<unsigned>(tenths));
  }
}

void backdrop_print(Rgb565Surface &it, int x, int y, UiFontView font,
                    UiColor col, UiTextAlign align, const char *text, bool shadow) {
  if (shadow) {
    fast_print(it, x + 1, y + 1, font, kChromeShadow, align, text);
  }
  fast_print(it, x, y, font, col, align, text);
}

void toggle_digital_stopwatch(StopwatchRuntimeState &sw, uint32_t now_ms) noexcept {
  if (!sw.running) {
    sw.running = true;
    sw.started_in_analog = false;
    sw.start_time_ms = now_ms - sw.elapsed_ms;
  } else {
    sw.running = false;
    sw.elapsed_ms = now_ms - sw.start_time_ms;
  }
}

void draw_time_mode_icon(Rgb565Surface &it, int i,
                         int bx, int by, int ir,
                         UiColor fg_c, bool shadow, void *) {
  static constexpr const char *kSlugs[4] = {
      "mdi:clock-outline", "mdi:timer-sand", "mdi:alarm", "mdi:timer-outline"};
  (void)render_mdi_icon(it, kSlugs[std::clamp(i, 0, 3)], bx, by, ir * 2, fg_c, shadow);
}

void render_time_mode_bar(Rgb565Surface &it, const UiFrameContext &ctx, int active_sub) {
  ui::mode_bar(it, ctx.cx, 4, active_sub, 0, ctx.theme_primary, ctx.col_white,
               draw_time_mode_icon, nullptr);
}

LATTER_NOINLINE void render_time_world_clock_rows(
    Rgb565Surface &it, const UiFrameContext &ctx, const PersistedDevicePrefs &prefs,
    const WorldClockEntry *entries, int total_wc, int cur_pg, int wc_per_pg,
    int local_off_min, int tz_y, int bot_y, bool has_bd_shadow) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  const int base_idx = cur_pg * wc_per_pg;
  const int vis_rows = std::min(wc_per_pg, total_wc - base_idx);
  const int bounce_x = edge_bounce().offset_px(
      PageId::TIME, GestureAxisLock::Horizontal, ctx.now_ms, LATTER_PANEL_PPI);
  const int wc_top = tz_y + dp_px(22);
  const int wc_bot = std::max(wc_top + dp_px(56), bot_y - dp_px(8));
  const int wc_avail = std::max(dp_px(48), wc_bot - wc_top);
  const int wc_step = (vis_rows > 0) ? (wc_avail / vis_rows) : wc_avail;
  const int wc_first_y = wc_top + wc_step / 2;
  const int wc_last_y = wc_top + (std::max(1, vis_rows) - 1) * wc_step + wc_step / 2;
  const int wc_safe_w = std::min(ly.safe_span(wc_first_y, dp_px(20)), ly.safe_span(wc_last_y, dp_px(20)));
  const int row_w = std::min(ly.max_content_w(480), wc_safe_w);
  const int x0 = cx - (row_w / 2) + bounce_x;
  const int x1 = x0 + row_w;
  const bool wide_wc = (ly.frame.w_dp >= 420 || ly.size_class == SizeClass::Expanded);
  const UiFontView wc_sub_font = wide_wc ? ctx.font_small : ctx.font_micro;
  const int dy_city = wide_wc ? dp_px(11) : dp_px(8);
  const int dy_sub = wide_wc ? dp_px(12) : dp_px(10);

  for (int row = 0; row < vis_rows; ++row) {
    const int idx = base_idx + row;
    const auto &wc = entries[idx];
    const int cy_row = wc_first_y + row * wc_step;

    char rem_time_buf[20] = "--:--";
    const char *day_lbl = "Today";
    if (ctx.now.is_valid()) {
      int rem_h = 0;
      int rem_m = 0;
      int day_delta = 0;
      compute_world_clock_wall_time(static_cast<uint32_t>(ctx.now.timestamp),
                                    local_off_min, wc.utc_offset_min,
                                    rem_h, rem_m, day_delta);
      char hhmm[12];
      char ap[6] = "";
      format_time_hhmm(rem_h, rem_m, prefs.is_24h(), hhmm, sizeof(hhmm), ap,
                       wc.is_pinned_utc || prefs.is_24h());
      if (prefs.is_24h() || wc.is_pinned_utc) {
        std::snprintf(rem_time_buf, sizeof(rem_time_buf), "%s", hhmm);
      } else {
        std::snprintf(rem_time_buf, sizeof(rem_time_buf), "%s %s", hhmm, ap);
      }
      if (day_delta > 0) day_lbl = "+1d";
      else if (day_delta < 0) day_lbl = "-1d";
    }

    int time_w = 0, x_off = 0, base = 0, th = 0;
    const UiFontView wc_time_font = ui::pick_fitting_font(
        rem_time_buf, row_w / 2, ctx.font_btn_bold, ctx.font_small);
    it.get_text_bounds(0, 0, rem_time_buf, wc_time_font, TextAlign::TOP_LEFT, &x_off, &base, &time_w, &th);
    const int time_span = std::max(time_w, x_off + time_w);

    const int text_max_w = std::max(dp_px(64), (x1 - time_span - dp_px(12)) - x0);
    const std::string city_fit = fit_text_to_width_font(wc.city, text_max_w, ctx.font_small);
    std::string sub_meta = std::string(day_lbl) + " \xE2\x80\xA2 " + wc.abbr;
    if (wc.is_dst) sub_meta += " \xE2\x80\xA2 DST";
    const std::string sub_fit = fit_text_to_width_font(sub_meta, text_max_w, wc_sub_font);

    const UiColor rem_col = wc.is_pinned_utc ? ctx.col_silver : ctx.theme_primary;
    backdrop_print(it, x0, cy_row - dy_city, ctx.font_small,
                   ctx.col_white, TextAlign::CENTER_LEFT, city_fit.c_str(), has_bd_shadow);
    backdrop_print(it, x0, cy_row + dy_sub, wc_sub_font,
                   ctx.col_slate, TextAlign::CENTER_LEFT, sub_fit.c_str(), has_bd_shadow);
    backdrop_print(it, x1, cy_row, wc_time_font,
                   rem_col, TextAlign::CENTER_RIGHT, rem_time_buf, has_bd_shadow);
  }
}

LATTER_NOINLINE void render_time_clock_tab(Rgb565Surface &it, const UiFrameContext &ctx) {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &ac = area_ctx_state();
  const auto &ly = layout();
  const int cx = ctx.cx;

  WorldClockEntry *entries = world_clock_entries_scratch();
  const int total_wc = collect_active_world_clocks(prefs, ac, entries);
  const bool local_only = (total_wc <= 0);
  const bool has_bd_shadow = backdrop_active();

  const int wc_per_pg = time_world_clock_per_page();
  const int total_pages = local_only ? 1 : std::max(1, (total_wc + wc_per_pg - 1) / wc_per_pg);
  const int cur_pg = local_only ? 0 : std::clamp(static_cast<int>(rs.nav.world_clock_page), 0, total_pages - 1);
  rs.nav.world_clock_page = cur_pg;

  // Custom local_clock_label directly replaces the "TIME" header (D-114)
  const std::string hdr_title = (prefs.local_clock_label[0] != '\0')
                                    ? to_ascii_upper(prefs.local_clock_label)
                                    : std::string("TIME");
  const int hdr_top = ui::render_control_grid_header(
      it, ctx, hdr_title.c_str(), cur_pg, total_pages, /*show_pips=*/false);

  const ContentBand cb = ly.content_band(/*has_mode_bar=*/true, /*has_sub_hdr=*/false, /*has_back_btn=*/false);
  const int top_y = std::max(cb.top, hdr_top);
  const int bot_y = cb.bot;

  // 1. Vertical rhythm (D-132): metric vstack centers HH:MM + :SS/AMPM + TZ when local-only,
  //    or top-anchors cleanly above World Clocks without percentage screen splits.
  const int time_cap_h = std::max(dp_px(40), (kAutoFonts.time * 80) / 100);
  const int tz_h = std::max(dp_px(16), kAutoFonts.small);
  const VStackItem clk_items[2] = {
      {time_cap_h, 0, -1},
      {tz_h, dp_px(kGapRelatedDp), dp_px(6)},
  };
  const VStackLayout clk_vs = local_only
      ? solve_vstack(top_y, bot_y, clk_items, 2, true)
      : solve_vstack(top_y + dp_px(kGapTightDp), bot_y, clk_items, 2, false);
  const int time_y = clk_vs.cy[0];
  const int tz_y = clk_vs.cy[1];

  // 2. Zero-jitter fixed-tabular HH:MM + prominent right-stacked :SS (+ AM/PM in 12h mode)
  if (ctx.now.is_valid()) {
    char hhmm_buf[16];
    char ap_buf[8] = "";
    format_time_hhmm(ctx.now.hour, ctx.now.minute, prefs.is_24h(),
                     hhmm_buf, sizeof(hhmm_buf), ap_buf, prefs.is_24h());
    char ss_buf[8];
    std::snprintf(ss_buf, sizeof(ss_buf), ":%02d", std::clamp<int>(ctx.now.second, 0, 59));

    UiFontView main_font = ctx.font_time;
    UiFontView sec_font = ctx.font_chrono_time;
    int m_dw = 0, m_cw = 0, m_ptw = 0, main_span = 0;
    int s_dw = 0, s_cw = 0, s_ptw = 0, sec_span = 0;
    int ap_w = 0, ax_off = 0, base = 0, th = 0;
    if (!prefs.is_24h()) {
      it.get_text_bounds(0, 0, ap_buf, ctx.font_small, TextAlign::TOP_LEFT, &ax_off, &base, &ap_w, &th);
    }
    const int ap_span = prefs.is_24h() ? 0 : std::max(ap_w, ax_off + ap_w);
    const int gap = dp_px(10);
    const int max_row_w = ly.safe_span(time_y, dp_px(14));
    auto measure_pair = [&](UiFontView mf, UiFontView sf) {
      main_font = mf;
      sec_font = sf;
      ui::measure_tabular_font_metrics(main_font, m_dw, m_cw, &m_ptw);
      ui::measure_tabular_font_metrics(sec_font, s_dw, s_cw, &s_ptw);
      main_span = ui::measure_tabular_width(hhmm_buf, m_dw, m_cw, m_ptw);
      sec_span = s_cw + 2 * s_dw;
      return (main_span + gap + std::max(sec_span, s_cw + ap_span)) <= max_row_w;
    };
    if (!measure_pair(ctx.font_time, ctx.font_chrono_time) &&
        !measure_pair(ctx.font_time, ctx.font_date) &&
        !measure_pair(ctx.font_time, ctx.font_small)) {
      (void)measure_pair(ctx.font_chrono_time, ctx.font_small);
    }

    const int right_col_w = std::max(sec_span, s_cw + ap_span);
    const int total_w = main_span + gap + right_col_w;
    const int x_start = cx - (total_w / 2);
    const int stack_x = x_start + main_span + gap;

    ui::draw_tabular_digits(it, x_start, time_y, main_font, ctx.col_white, hhmm_buf,
                            m_dw, m_cw, m_ptw, has_bd_shadow);

    const int main_cap = (main_font != nullptr && main_font->get_height() > 0)
                             ? main_font->get_height()
                             : kAutoFonts.time;
    if (prefs.is_24h()) {
      const int ss_y = time_y + std::max(dp_px(2), main_cap / 14);
      ui::draw_tabular_digits(it, stack_x, ss_y, sec_font, ctx.theme_primary, ss_buf,
                              s_dw, s_cw, s_ptw, has_bd_shadow);
    } else {
      const int sec_h = (sec_font != nullptr && sec_font->get_height() > 0)
                            ? sec_font->get_height()
                            : kAutoFonts.date;
      const int ap_h = (ctx.font_small != nullptr && ctx.font_small->get_height() > 0)
                           ? ctx.font_small->get_height()
                           : kAutoFonts.small;
      const int half_stack = std::max((sec_h + ap_h) / 4 + dp_px(3), main_cap / 4);
      const int ss_y = time_y - half_stack + dp_px(2);
      const int ap_y = time_y + half_stack;
      ui::draw_tabular_digits(it, stack_x, ss_y, sec_font, ctx.theme_primary, ss_buf,
                              s_dw, s_cw, s_ptw, has_bd_shadow);
      const int ap_x = stack_x + s_cw;
      ui::chrome_print(it, ap_x, ap_y, ctx.font_small, ctx.col_slate, TextAlign::CENTER_LEFT, ap_buf);
    }
  } else {
    backdrop_print(it, cx, time_y, ctx.font_time, ctx.col_slate, TextAlign::CENTER, "--:--", has_bd_shadow);
  }

  // 3. Local Time Zone Abbreviation + UTC Offset + DST / Standard Line
  const LocalTzInfo &ltz = ac.local_tz;
  const int local_off_min = ltz.valid
      ? ltz.utc_offset_min
      : (ctx.now.is_valid()
             ? infer_local_utc_offset_min(
                   static_cast<uint32_t>(ctx.now.timestamp),
                   ctx.now.hour, ctx.now.minute, ctx.now.second)
             : 0);
  const bool local_is_dst = ltz.valid ? ltz.is_dst : (ctx.now.is_valid() && ctx.now.is_dst);
  const std::string off_lbl = format_utc_offset_str(local_off_min);

  const int tz_safe_w = ly.safe_span(tz_y, dp_px(16));
  const bool tight_tz = (tz_safe_w < dp_px(260));
  std::string tz_line;
  if (ltz.valid) {
    const char *dst_tag = tight_tz ? (local_is_dst ? "DST" : "Std")
                                   : (local_is_dst ? "DST" : "Standard");
    tz_line = ltz.abbr + " (" + off_lbl + ") \xE2\x80\xA2 " + dst_tag;
  } else if (ctx.now.is_valid()) {
    tz_line = off_lbl + " \xE2\x80\xA2 " + (local_is_dst ? "DST" : "Standard");
  } else {
    tz_line = "Syncing time zone...";
  }
  const UiFontView tz_font = tight_tz ? ctx.font_micro : ctx.font_small;
  tz_line = fit_text_to_width_font(tz_line, tz_safe_w, tz_font);
  backdrop_print(it, cx, tz_y, tz_font, ctx.col_slate, TextAlign::CENTER, tz_line.c_str(), has_bd_shadow);

  if (local_only) {
    return;
  }

  render_time_world_clock_rows(it, ctx, prefs, entries, total_wc, cur_pg, wc_per_pg,
                               local_off_min, tz_y, bot_y, has_bd_shadow);
}

int min_time_tile_grid_h(const UiLayout &ly, int rows, int grid_top, int grid_bot) {
  const int row_gap = (!LATTER_ROUND_DISPLAY && SCREEN_H >= 480)
                          ? std::clamp(dp_px(14), 10, 22)
                          : std::clamp(dp_px(10), 6, 14);
  const int col_gap = (!LATTER_ROUND_DISPLAY && ly.frame.w_dp >= 420)
                          ? std::clamp(dp_px(16), 10, 24)
                          : std::clamp(dp_px(12), 8, 16);
  const int side_inset = (!LATTER_ROUND_DISPLAY && ly.frame.w_dp >= 420) ? 24 : 14;
  const int cols = control_tile_grid_cols();
  const int max_grid_dp = (cols >= 3) ? 920 : 620;
  const int band_h = std::max(40, grid_bot - grid_top);
  const int est_w = std::min(
      ly.max_content_w(max_grid_dp),
      ly.band_safe_span((grid_top + grid_bot) / 2, band_h, dp_px(side_inset)));
  const int cell_w = std::max(64, (est_w - (cols - 1) * col_gap) / cols);
  const int card_max_pad = std::max(0, (row_gap - 1) / 2);
  const int min_s5_h = std::min(ly.min_row_hit_px(), ly.slot5_h);
  const bool stacked_two_zone = (cell_w < dp_px(205));
  const int min_tile_h = stacked_two_zone
                             ? (2 * std::max(24, min_s5_h - 2 * card_max_pad))
                             : std::max(36, min_s5_h - 2 * card_max_pad);
  return rows * min_tile_h + std::max(0, rows - 1) * row_gap;
}

struct TimeGridAddLayout {
  int add_h;
  int add_hit_h;
  int add_cy;
  int eff_rows;
  int grid_bot;
  bool show_add;
};

TimeGridAddLayout solve_time_grid_add_layout(const UiLayout &ly, int grid_top, int cb_bot,
                                             int page_cnt, bool can_add, bool allow_when_empty) {
  const int add_h = action_pill_std_h(kUiScaleMilli);
  const int add_hit_h = std::max(add_h, ly.min_hit_px());
  const int add_cy = cb_bot - add_h / 2 - std::max(2, dp_px(4));
  const int bot_with_add = add_cy - add_hit_h / 2 - std::max(4, dp_px(6));
  const int eff_rows = (page_cnt > 0 && page_cnt <= control_tile_grid_cols())
                           ? 1
                           : time_tile_grid_rows();
  const bool fits = allow_when_empty ||
                    ((bot_with_add - grid_top) >= min_time_tile_grid_h(ly, eff_rows, grid_top, bot_with_add));
  const bool show_add = can_add && fits;
  return TimeGridAddLayout{add_h, add_hit_h, add_cy, eff_rows, show_add ? bot_with_add : cb_bot, show_add};
}

void render_time_grid_add_pill(Rgb565Surface &it, const UiFrameContext &ctx,
                               const TimeGridAddLayout &g, const char *label, uint16_t wid) {
  if (!g.show_add) return;
  const int add_w = ui::action_pill_fit_w(
      label, ctx.font_small, layout().band_safe_span(g.add_cy, g.add_h, dp_px(14)), true);
  ui::action_pill_centered(it, ctx.cx, add_w, g.add_cy, g.add_h,
                           ctx.theme_primary, ui::chrome_card_bg_off(),
                           label, ctx.col_white, ctx.font_small,
                           wid, kHitTap, 0, g.add_hit_h, "mdi:plus");
}

LATTER_NOINLINE void render_time_timers_grid(Rgb565Surface &it, const UiFrameContext &ctx,
                                             DeviceRuntimeState &rs, MultiTimerSlot *ts, int t_cnt) {
  const int cx = ctx.cx;
  int arc_slot = -1;
  int arc_rem = 999999;
  for (int i = 0; i < t_cnt; ++i) {
    if (ts[i].running && ts[i].duration_sec > 0) {
      const int r_s = timer_remaining_sec(ctx.now_ms, ts[i].target_ms);
      if (r_s < arc_rem) {
        arc_rem = r_s;
        arc_slot = i;
      }
    }
  }
  if (arc_slot >= 0) {
    float prog = 0.0f;
    const int32_t rem_ms = timer_remaining_ms(ctx.now_ms, ts[arc_slot].target_ms);
    if (rem_ms > 0) {
      prog = static_cast<float>(rem_ms) /
             (static_cast<float>(ts[arc_slot].duration_sec) * 1000.0f);
    }
    render_progress_arc_r224(it, cx, ctx.cy, prog, ctx.theme_primary);
  }

  const auto &ly = layout();
  const ContentBand cb = ly.content_band(/*has_mode_bar=*/true, /*has_sub_hdr=*/false, /*has_back_btn=*/false);
  const int per_pg = time_tile_grid_per_page();
  const int total_pages = std::max(1, (t_cnt + per_pg - 1) / per_pg);
  const int cur_pg = std::clamp(rs.nav.timer_page, 0, total_pages - 1);
  rs.nav.timer_page = cur_pg;

  const int grid_top = ui::render_control_grid_header(
      it, ctx, "TIMERS", cur_pg, total_pages, /*show_pips=*/true);
  const int start_i = cur_pg * per_pg;
  const int page_cnt = std::min(per_pg, std::max(0, t_cnt - start_i));
  const TimeGridAddLayout add_ly = solve_time_grid_add_layout(
      ly, grid_top, cb.bot, page_cnt, t_cnt < kMaxTimers, false);

  ui::ControlTileItem *tiles = ui::control_tile_scratch();
  char time_bufs[9][20]{};
  char sub_bufs[9][64]{};

  for (int local_i = 0; local_i < page_cnt && local_i < 9; ++local_i) {
    const int g_idx = start_i + local_i;
    tiles[local_i] = ui::ControlTileItem{};
    ui::ControlTileItem &t = tiles[local_i];

    const auto &s = ts[g_idx];
    const bool active = s.running || s.paused;
    const int disp_s = s.running
        ? timer_remaining_sec(ctx.now_ms, s.target_ms)
        : (s.paused ? s.remaining_sec : s.duration_sec);

    if (disp_s >= 3600) {
      std::snprintf(time_bufs[local_i], 20, "%d:%02d:%02d",
                    disp_s / 3600, (disp_s % 3600) / 60, disp_s % 60);
    } else {
      std::snprintf(time_bufs[local_i], 20, "%02d:%02d", disp_s / 60, disp_s % 60);
    }
    const char *st_lbl = s.running ? "Running" : (s.paused ? "Paused" : "Ready");
    if (!s.name.empty()) {
      std::snprintf(sub_bufs[local_i], sizeof(sub_bufs[local_i]), "%s \xE2\x80\xA2 %s",
                    s.name.c_str(), st_lbl);
    } else {
      const int mins = s.duration_sec / 60;
      const int secs = s.duration_sec % 60;
      if (secs == 0) {
        std::snprintf(sub_bufs[local_i], sizeof(sub_bufs[local_i]), "%d Min Timer \xE2\x80\xA2 %s",
                      mins, st_lbl);
      } else {
        std::snprintf(sub_bufs[local_i], sizeof(sub_bufs[local_i]), "%dm %ds Timer \xE2\x80\xA2 %s",
                      mins, secs, st_lbl);
      }
    }

    t.title = time_bufs[local_i];
    t.subtitle = sub_bufs[local_i];
    t.active = active;
    t.medallion_lit = active;
    t.is_two_zone = true;
    t.show_chevron = true;
    t.has_rail = active && (s.duration_sec > 0);
    t.rail_pct = (s.duration_sec > 0) ? std::clamp((disp_s * 100) / s.duration_sec, 0, 100) : 0;
    t.accent_c = s.running ? ctx.theme_primary
                           : (s.paused ? ctx.col_gold : ui::chrome_card_brd_off());
    t.title_c = active ? ctx.col_white : ctx.col_slate;
    t.subtitle_c = s.running ? ctx.col_silver : (s.paused ? ctx.col_gold : ctx.col_slate);
    t.mdi_icon = s.running ? "mdi:pause" : "mdi:play";
    t.param = static_cast<int16_t>(g_idx);
  }

  ui::ControlTileGridSpec gspec{};
  gspec.page_id = PageId::TIME;
  gspec.cur_page = cur_pg;
  gspec.total_pages = total_pages;
  gspec.max_rows_override = add_ly.eff_rows;
  gspec.grid_top = grid_top;
  gspec.grid_bot = add_ly.grid_bot;
  gspec.items = tiles;
  gspec.item_count = page_cnt;
  gspec.empty_message = "No timers";
  ui::render_control_tile_grid(it, ctx, gspec);
  render_time_grid_add_pill(it, ctx, add_ly, "Add Timer", WidgetId::TIMER_ADD_BTN);
}

LATTER_NOINLINE void render_time_timer_detail(Rgb565Surface &it, const UiFrameContext &ctx,
                                              MultiTimerSlot *ts, int t_cnt, int v_slot) {
  const int cx = ctx.cx;
  const int s_idx = std::clamp(v_slot - 1, 0, t_cnt - 1);
  const auto &s = ts[s_idx];
  render_page_header(it, cx, format_timer_header_upper(s_idx), ctx.font_small);

  if ((s.running || s.paused) && s.duration_sec > 0) {
    float prog = 0.0f;
    if (s.running) {
      const int32_t rem_ms = timer_remaining_ms(ctx.now_ms, s.target_ms);
      if (rem_ms > 0) {
        prog = static_cast<float>(rem_ms) /
               (static_cast<float>(s.duration_sec) * 1000.0f);
      }
    } else if (s.paused) {
      prog = static_cast<float>(s.remaining_sec) / static_cast<float>(s.duration_sec);
    }
    render_progress_arc_r224(it, cx, ctx.cy, prog,
                             s.paused ? ctx.col_gold : ctx.theme_primary);
  }

  const auto &ly = layout();
  const ContentBand cb = ly.content_band(/*has_mode_bar=*/false, /*has_sub_hdr=*/false, /*has_back_btn=*/true);
  const int top_y = cb.top;
  const int bot_y = cb.bot;
  const int avail_h = std::max(dp_px(160), bot_y - top_y);
  const int p_h = action_pill_std_h(kUiScaleMilli);
  const int step_h = std::max(ly.min_row_hit_px(), dp_px(38));
  const int ext_h = action_pill_std_h(kUiScaleMilli);
  const int bot_row_h = (!s.running && !s.paused) ? step_h : ext_h;
  const int gap_rp = dp_px(22);
  const int gap_pb = dp_px(16);
  const int readout_h = std::max(dp_px(56), kAutoFonts.time);
  const int group_h = readout_h + gap_rp + p_h + gap_pb + bot_row_h;
  const int y0 = top_y + std::max(0, (avail_h - group_h) / 2);
  const int readout_y = y0 + readout_h / 2;

  const int disp_sec = s.running
      ? timer_remaining_sec(ctx.now_ms, s.target_ms)
      : (s.paused ? s.remaining_sec : s.duration_sec);
  char t_buf[20];
  if (disp_sec >= 3600) {
    std::snprintf(t_buf, sizeof(t_buf), "%d:%02d:%02d",
                  disp_sec / 3600, (disp_sec % 3600) / 60, disp_sec % 60);
    const UiFontView hr_font = ui::pick_fitting_font(
        t_buf, ly.safe_span(readout_y, dp_px(16)),
        ctx.font_chrono_time, ctx.font_date, ctx.font_btn_bold);
    render_time_readout(it, cx, t_buf, hr_font, ctx.col_white, readout_y);
  } else {
    std::snprintf(t_buf, sizeof(t_buf), "%02d:%02d", disp_sec / 60, disp_sec % 60);
    render_time_readout(it, cx, t_buf, ctx.font_time, ctx.col_white, readout_y);
  }

  const int p_y = y0 + readout_h + gap_rp + p_h / 2;
  const int p_w = std::min({ly.max_content_w(), action_pill_std_w(kUiScaleMilli), ly.band_safe_span(p_y, p_h, dp_px(24))});
  if (s.running) {
    ui::action_pill_centered(it, cx, p_w, p_y, p_h,
                             ctx.theme_primary, ui::chrome_card_bg_off(),
                             "PAUSE", ctx.col_white, ctx.font_small,
                             WidgetId::TIMER_PRIMARY_BTN, kHitTap);
  } else if (!s.paused && t_cnt > 1) {
    const ui::ActionPillSpec idle_specs[2] = {
        {"START", WidgetId::TIMER_PRIMARY_BTN, ctx.theme_primary, ui::chrome_card_bg_off(), ctx.col_white, 0, nullptr},
        {"DELETE", WidgetId::TIMER_DELETE_BTN, ctx.col_red, ui::chrome_danger_bg(), ctx.col_white, 0, "mdi:trash-can-outline"},
    };
    ui::action_pill_row(it, p_y, p_h, ly.max_content_w(), action_pill_std_w(kUiScaleMilli), dp_px(12),
                        idle_specs, 2, ctx.font_small, dp_px(20));
  } else {
    ui::action_pill_centered(it, cx, p_w, p_y, p_h,
                             ctx.theme_primary, ui::chrome_card_bg_off(),
                             s.paused ? "RESUME" : "START", ctx.col_white, ctx.font_small,
                             WidgetId::TIMER_PRIMARY_BTN, kHitTap);
  }

  if (!s.running && !s.paused) {
    static const char *const kTimerStepLabels[4] = {"-5m", "-1m", "+1m", "+5m"};
    const int step_y = std::min(bot_y - step_h - dp_px(4), p_y + p_h / 2 + gap_pb);
    ui::stepper_row(it, cx, step_y, step_h, kTimerStepLabels, ctx.font_small, ctx.col_white);
  } else {
    const int ext_y = std::min(bot_y - ext_h / 2 - dp_px(4), p_y + p_h / 2 + gap_pb + ext_h / 2);
    const ui::ActionPillSpec specs[2] = {
        {"+1M", WidgetId::TIMER_PLUS_1M_BTN, ctx.col_silver, ui::chrome_card_bg_off(), ctx.col_white, 0, nullptr},
        {"RESET", WidgetId::TIMER_RESET_BTN, ctx.col_red, ui::chrome_danger_bg(), ctx.col_white, 0, nullptr},
    };
    ui::action_pill_row(it, ext_y, ext_h, ly.max_content_w(), action_pill_std_w(kUiScaleMilli), dp_px(12), specs, 2, ctx.font_small, dp_px(24));
  }

  render_back_button(it, cx, ctx.font_small, ly.back_y, "< Back");
}

LATTER_NOINLINE void render_time_timers_tab(Rgb565Surface &it, const UiFrameContext &ctx) {
  auto &rs = runtime_state();
  auto *ts = timer_slots();
  const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
  const int v_slot = timer_view_slot();
  if (v_slot == 0) {
    render_time_timers_grid(it, ctx, rs, ts, t_cnt);
    return;
  }
  render_time_timer_detail(it, ctx, ts, t_cnt, v_slot);
}

LATTER_NOINLINE void render_time_alarms_grid(Rgb565Surface &it, const UiFrameContext &ctx,
                                             DeviceRuntimeState &rs, const PersistedDevicePrefs &prefs,
                                             int a_cnt, bool is_snoozed, uint32_t rem_s) {
  const int cx = ctx.cx;
  const auto &ly = layout();
  const ContentBand cb = ly.content_band(/*has_mode_bar=*/true, /*has_sub_hdr=*/false, /*has_back_btn=*/false);
  const int per_pg = time_tile_grid_per_page();
  const int total_pages = std::max(1, (std::max(1, a_cnt) + per_pg - 1) / per_pg);
  const int cur_pg = std::clamp(rs.nav.alarm_page, 0, total_pages - 1);
  rs.nav.alarm_page = cur_pg;

  int grid_top = ui::render_control_grid_header(
      it, ctx, "ALARMS", cur_pg, total_pages, /*show_pips=*/true);

  if (is_snoozed) {
    char snz_buf[40];
    std::snprintf(snz_buf, sizeof(snz_buf), "Snoozed %u:%02u \xE2\x80\xA2 Dismiss",
                  static_cast<unsigned>(rem_s / 60U), static_cast<unsigned>(rem_s % 60U));
    const int snz_h = std::max(30, dp_px(32));
    const int snz_hit_h = std::max(snz_h, ly.min_row_hit_px());
    const int snz_y = grid_top + snz_hit_h / 2;
    const int snz_w = std::min({ly.max_content_w(), dp_px(256), ly.band_safe_span(snz_y, snz_h, dp_px(20))});
    ui::action_pill_centered(it, cx, snz_w, snz_y, snz_h,
                             ctx.col_gold, ui::chrome_card_bg_on(),
                             snz_buf, ctx.col_gold, ctx.font_small,
                             WidgetId::ALARM_SNOOZE_CANCEL, kHitTap, 0, snz_hit_h);
    grid_top = snz_y + snz_hit_h / 2 + dp_px(8);
  }

  const int start_i = cur_pg * per_pg;
  const int page_cnt = std::min(per_pg, std::max(0, a_cnt - start_i));
  const TimeGridAddLayout add_ly = solve_time_grid_add_layout(
      ly, grid_top, cb.bot, page_cnt, a_cnt < kMaxAlarms, a_cnt == 0);

  if (a_cnt <= 0) {
    render_empty_state(it, cx, (grid_top + add_ly.grid_bot) / 2,
                       "No Alarms configured", ctx.font_small, ctx.col_slate);
  } else {
    ui::ControlTileItem *tiles = ui::control_tile_scratch();
    char full_ts[9][24]{};

    for (int local_i = 0; local_i < page_cnt && local_i < 9; ++local_i) {
      const int g_idx = start_i + local_i;
      tiles[local_i] = ui::ControlTileItem{};
      ui::ControlTileItem &t = tiles[local_i];

      const auto &ap = prefs.alarms[g_idx];
      char t_str[16];
      char ap_str[8] = "";
      format_time_hhmm(ap.hour, ap.minute, prefs.is_24h(), t_str, sizeof(t_str), ap_str);
      if (prefs.is_24h()) {
        std::snprintf(full_ts[local_i], 24, "%s", t_str);
      } else {
        std::snprintf(full_ts[local_i], 24, "%s %s", t_str, ap_str);
      }

      t.title = full_ts[local_i];
      t.subtitle = alarm_recurrence_label(ap.recurrence);
      t.active = ap.enabled;
      t.medallion_lit = ap.enabled;
      t.is_two_zone = true;
      t.show_chevron = true;
      t.accent_c = ap.enabled ? ctx.theme_primary : ui::chrome_card_brd_off();
      t.title_c = ap.enabled ? ctx.col_white : ctx.col_slate;
      t.subtitle_c = ap.enabled ? ctx.col_silver : ctx.col_slate;
      t.mdi_icon = ap.enabled ? "mdi:alarm" : "mdi:alarm-off";
      t.param = static_cast<int16_t>(g_idx);
    }

    ui::ControlTileGridSpec gspec{};
    gspec.page_id = PageId::TIME;
    gspec.cur_page = cur_pg;
    gspec.total_pages = total_pages;
    gspec.max_rows_override = add_ly.eff_rows;
    gspec.grid_top = grid_top;
    gspec.grid_bot = add_ly.grid_bot;
    gspec.items = tiles;
    gspec.item_count = page_cnt;
    gspec.empty_message = "No alarms";
    ui::render_control_tile_grid(it, ctx, gspec);
  }

  render_time_grid_add_pill(it, ctx, add_ly, "Add Alarm", WidgetId::ALARM_ADD_BTN);
}

LATTER_NOINLINE void render_time_alarm_editor(Rgb565Surface &it, const UiFrameContext &ctx,
                                              const DeviceRuntimeState &rs, const PersistedDevicePrefs &prefs,
                                              int a_cnt, int edit_idx) {
  const int cx = ctx.cx;
  const auto &ly = layout();
  const int a_idx = std::clamp(edit_idx - 1, 0, a_cnt - 1);
  const auto &ap = prefs.alarms[a_idx];
  char hdr_buf[24];
  std::snprintf(hdr_buf, sizeof(hdr_buf), "EDIT ALARM %d", a_idx + 1);
  render_page_header(it, cx, hdr_buf, ctx.font_small);

  const bool hh_focused = (rs.nav.alarm_edit_field == 0);
  char hh_buf[8];
  char mm_buf[8];
  char ap_buf[8] = "";
  if (prefs.is_24h()) {
    std::snprintf(hh_buf, sizeof(hh_buf), "%02u", static_cast<unsigned>(ap.hour));
  } else {
    int h12 = ap.hour % 12;
    if (h12 == 0) h12 = 12;
    std::snprintf(hh_buf, sizeof(hh_buf), "%d", h12);
    std::snprintf(ap_buf, sizeof(ap_buf), "%s", (ap.hour >= 12) ? "PM" : "AM");
  }
  std::snprintf(mm_buf, sizeof(mm_buf), "%02u", static_cast<unsigned>(ap.minute));

  const ContentBand cb = ly.content_band(/*has_mode_bar=*/false, /*has_sub_hdr=*/false, /*has_back_btn=*/true);
  const int top_y = cb.top;
  const int bot_y = cb.bot;
  const int avail_h = std::max(dp_px(160), bot_y - top_y);
  const int rec_h = action_pill_std_h(kUiScaleMilli);
  const int step_h = std::max(ly.min_row_hit_px(), dp_px(38));
  const int time_blk_h = std::max(dp_px(64), kAutoFonts.time + dp_px(12));
  const int gap_ts = dp_px(14);
  const int gap_sr = dp_px(16);
  const int editor_h = time_blk_h + gap_ts + step_h + gap_sr + rec_h;
  const int ed_y0 = top_y + std::max(0, (avail_h - editor_h) / 2);
  const int time_y = ed_y0 + time_blk_h / 2;
  const UiFontView num_font = (ly.safe_span(time_y, dp_px(18)) < dp_px(260)) ? ctx.font_chrono_time : ctx.font_time;
  int hh_w = 0, col_w = 0, mm_w = 0, ap_w = 0;
  int hx_off = 0, cx_off = 0, mx_off = 0, ax_off = 0, base = 0, num_th = 0, ap_th = 0;
  it.get_text_bounds(0, 0, hh_buf, num_font, TextAlign::TOP_LEFT, &hx_off, &base, &hh_w, &num_th);
  it.get_text_bounds(0, 0, ":", num_font, TextAlign::TOP_LEFT, &cx_off, &base, &col_w, &num_th);
  it.get_text_bounds(0, 0, mm_buf, num_font, TextAlign::TOP_LEFT, &mx_off, &base, &mm_w, &num_th);
  if (!prefs.is_24h()) {
    it.get_text_bounds(0, 0, ap_buf, ctx.font_date, TextAlign::TOP_LEFT, &ax_off, &base, &ap_w, &ap_th);
  }
  const int hh_span = std::max(hh_w, hx_off + hh_w);
  const int col_span = std::max(col_w, cx_off + col_w) + dp_px(4);
  const int mm_span = std::max(mm_w, mx_off + mm_w);
  const int ap_span = prefs.is_24h() ? 0 : std::max(ap_w, ax_off + ap_w);
  const int ap_gap = prefs.is_24h() ? 0 : dp_px(14);
  const int total_w = hh_span + col_span + mm_span + ap_gap + ap_span;
  const int x_start = cx - (total_w / 2);
  const int col_x = x_start + hh_span + dp_px(2);
  const int mm_x = x_start + hh_span + col_span;

  const uint32_t latest_in = latest_monotonic_ts(touch_last_tap_ms(), touch_gesture().last_touch_ms, ctx.now_ms);
  const bool blink_dim = alarm_editor_blink_dim(ctx.now_ms, latest_in);
  const UiColor active_col = blink_dim ? mix_color_q8(ctx.col_bg, ctx.col_slate, 84) : ctx.col_white;
  const UiColor hh_col = hh_focused ? active_col : ctx.col_slate;
  const UiColor mm_col = !hh_focused ? active_col : ctx.col_slate;
  const bool has_bd_shadow = backdrop_active();

  backdrop_print(it, x_start, time_y, num_font, hh_col, TextAlign::CENTER_LEFT,
                 hh_buf, has_bd_shadow && !(hh_focused && blink_dim));
  backdrop_print(it, col_x, time_y, num_font, ctx.col_slate, TextAlign::CENTER_LEFT,
                 ":", has_bd_shadow);
  backdrop_print(it, mm_x, time_y, num_font, mm_col, TextAlign::CENTER_LEFT,
                 mm_buf, has_bd_shadow && !(!hh_focused && blink_dim));
  if (!prefs.is_24h()) {
    const int ap_x = mm_x + mm_span + ap_gap;
    backdrop_print(it, ap_x, time_y + dp_px(8), ctx.font_date,
                   ctx.col_silver, TextAlign::CENTER_LEFT, ap_buf, has_bd_shadow);
  }

  int ul_x_dummy = 0, ul_y0 = 0, ul_w_dummy = 0, ul_ink_h = 0;
  it.get_text_bounds(0, time_y, "00", num_font, TextAlign::CENTER_LEFT,
                     &ul_x_dummy, &ul_y0, &ul_w_dummy, &ul_ink_h);
  const int ul_y = ul_y0 + ul_ink_h + std::max(4, dp_px(6));
  const int ul_x0 = hh_focused ? (x_start + hx_off) : (mm_x + mx_off);
  const int ul_w = hh_focused ? hh_w : mm_w;
  fill_rect_row_major(it, ul_x0, ul_y, std::max(16, ul_w), std::max(2, dp_px(3)), ctx.theme_primary);

  const int hit_h = std::max(ly.min_row_hit_px(), ul_ink_h + dp_px(16));
  const int col_mid = x_start + hh_span + (col_span / 2);
  const int hh_hit_w = std::max(ly.min_hit_px(), hh_span + dp_px(16));
  const int mm_hit_w = std::max(ly.min_hit_px(), mm_span + dp_px(16));
  frame_hits().add_rect(col_mid - 2 - hh_hit_w, time_y - hit_h / 2, hh_hit_w, hit_h,
                        WidgetId::ALARM_HH_BTN, kHitTap);
  frame_hits().add_rect(col_mid + 2, time_y - hit_h / 2, mm_hit_w, hit_h,
                        WidgetId::ALARM_MM_BTN, kHitTap);

  const int rec_y = std::min(bot_y - rec_h / 2 - dp_px(4), ed_y0 + time_blk_h + gap_ts + step_h + gap_sr + rec_h / 2);
  static const char *const kHourStepLabels[4] = {"-6h", "-1h", "+1h", "+6h"};
  static const char *const kMinStepLabels[4] = {"-5m", "-1m", "+1m", "+5m"};
  const int step_y = safe_clamp(ul_y + dp_px(14), ul_y + dp_px(8), rec_y - rec_h / 2 - step_h - dp_px(10));
  ui::stepper_row(it, cx, step_y, step_h,
                  hh_focused ? kHourStepLabels : kMinStepLabels,
                  ctx.font_small, ctx.col_white);

  const ui::ActionPillSpec ed_specs[2] = {
      {alarm_recurrence_label(ap.recurrence), WidgetId::ALARM_RECUR_BTN,
       ctx.col_silver, ui::chrome_card_bg_off(), ctx.col_white, 0, "mdi:repeat"},
      {"Delete", WidgetId::ALARM_DELETE_BTN,
       ctx.col_red, ui::chrome_danger_bg(), ctx.col_white, 0, "mdi:trash-can-outline"},
  };
  ui::action_pill_row(it, rec_y, rec_h, ly.max_content_w(), action_pill_std_w(kUiScaleMilli), dp_px(12),
                      ed_specs, 2, ctx.font_small, dp_px(20));

  render_back_button(it, cx, ctx.font_small, ly.back_y, "< Back");
}

LATTER_NOINLINE void render_time_alarms_tab(Rgb565Surface &it, const UiFrameContext &ctx) {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
  const int edit_idx = (a_cnt > 0) ? rs.alarms.edit_idx : 0;
  const uint32_t now_epoch = ctx.now.is_valid()
      ? static_cast<uint32_t>(ctx.now.timestamp)
      : (ctx.now_ms / 1000U);
  const uint32_t rem_s = (rs.alarms.snooze_until > now_epoch)
      ? (rs.alarms.snooze_until - now_epoch)
      : 0U;
  const bool is_snoozed = (rem_s > 0U && rem_s <= 86400U);
  if (edit_idx == 0) {
    render_time_alarms_grid(it, ctx, rs, prefs, a_cnt, is_snoozed, rem_s);
    return;
  }
  render_time_alarm_editor(it, ctx, rs, prefs, a_cnt, edit_idx);
}

LATTER_NOINLINE void render_time_stopwatch_tab(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &rs = runtime_state();
  const auto &ly = layout();
  const int cx = ctx.cx;
  const bool has_bd_shadow = backdrop_active();

  render_page_header(it, cx, "STOPWATCH", ctx.font_small);

  const uint32_t cur_sw_ms = rs.stopwatch.running
      ? (ctx.now_ms - rs.stopwatch.start_time_ms)
      : rs.stopwatch.elapsed_ms;
  const float sw_prog = std::fmod(static_cast<float>(cur_sw_ms) / 60000.0f, 1.0f);
  render_progress_arc_r224(it, cx, ctx.cy, sw_prog, ctx.theme_primary);

  const int top_y = ly.hdr_y + dp_px(22);
  const int bot_y = ly.mode_bar_zone_top() - dp_px(12);
  const int avail_h = std::max(dp_px(140), bot_y - top_y);
  const int btn_h = action_pill_std_h(kUiScaleMilli);

  // Metric-centered vertical group: [optional laps] + [hero readout] + [canonical gap] + [action pill]
  const int total_laps = static_cast<int>(rs.stopwatch.lap_count);
  const int max_vis_laps = (ly.size_class == SizeClass::Expanded) ? 4 : ((SCREEN_H >= 640) ? 3 : 2);
  const int vis_laps = (total_laps > 0)
                           ? std::min(max_vis_laps, std::min(total_laps, static_cast<int>(StopwatchRuntimeState::kMaxLapSplits)))
                           : 0;
  const UiFontView lap_font = (avail_h < dp_px(230)) ? ctx.font_micro : ctx.font_small;
  int lap_step = std::clamp(dp_px(24), dp_px(18), dp_px(26));
  const int laps_gap = dp_px(14);
  int laps_blk_h = (vis_laps > 0) ? (vis_laps * lap_step + laps_gap) : 0;

  const int readout_cap_h = (((cur_sw_ms >= 3600000U) ? kAutoFonts.chrono : kAutoFonts.time) * 72 + 50) / 100;
  int gap_rb = dp_px(30);
  if (laps_blk_h + readout_cap_h + gap_rb + btn_h > avail_h) {
    gap_rb = std::max(dp_px(18), avail_h - laps_blk_h - readout_cap_h - btn_h);
    if (vis_laps > 0 && (laps_blk_h + readout_cap_h + gap_rb + btn_h > avail_h)) {
      lap_step = std::max(dp_px(16), (avail_h - laps_gap - readout_cap_h - gap_rb - btn_h) / vis_laps);
      laps_blk_h = vis_laps * lap_step + laps_gap;
    }
  }
  const int group_h = laps_blk_h + readout_cap_h + gap_rb + btn_h;
  const int group_y0 = top_y + std::max(0, (avail_h - group_h) / 2);
  const int sw_y = group_y0 + laps_blk_h + readout_cap_h / 2;
  const int btn_y = std::min(bot_y - btn_h / 2 - dp_px(4),
                             sw_y + readout_cap_h / 2 + gap_rb + btn_h / 2);

  // 1. Recent Lap Splits ABOVE the stopwatch readout (plain canvas text; 2..4 rows by viewport)
  if (vis_laps > 0) {
    for (int k = 0; k < vis_laps; ++k) {
      const int lap_num = total_laps - k;
      const int ring_idx = (total_laps - 1 - k) % static_cast<int>(StopwatchRuntimeState::kMaxLapSplits);
      const uint32_t split_ms = rs.stopwatch.lap_splits_ms[ring_idx];
      const int row_y = group_y0 + lap_step / 2 + k * lap_step;
      const int span_w = std::min(dp_px(216), ly.safe_span(row_y, dp_px(20)));
      const int left_x = cx - (span_w / 2);
      const int right_x = cx + (span_w / 2);

      char lap_lbl[20];
      std::snprintf(lap_lbl, sizeof(lap_lbl), "Lap %d", lap_num);
      char split_lbl[24];
      format_stopwatch_tenths(split_ms, split_lbl, sizeof(split_lbl));

      const UiColor split_col = (k == 0) ? ctx.col_silver : ctx.col_white;
      backdrop_print(it, left_x, row_y, lap_font, ctx.col_slate,
                     TextAlign::CENTER_LEFT, lap_lbl, has_bd_shadow);
      backdrop_print(it, right_x, row_y, lap_font, split_col,
                     TextAlign::CENTER_RIGHT, split_lbl, has_bd_shadow);
    }
  }

  // 2. Main Digital Stopwatch Readout (3-tier zero-shimmer tabular fitting across all 9 geometries)
  char sw_buf[24];
  format_stopwatch_tenths(cur_sw_ms, sw_buf, sizeof(sw_buf));
  const int max_sw_w = ly.safe_span(sw_y, dp_px(12));
  bool drew_readout = false;
  if (cur_sw_ms < 3600000U) {
    int sw_dw = 0, sw_cw = 0, sw_ptw = 0;
    ui::measure_tabular_font_metrics(ctx.font_time, sw_dw, sw_cw, &sw_ptw);
    const int sw_total_w = ui::measure_tabular_width(sw_buf, sw_dw, sw_cw, sw_ptw);
    if (sw_total_w <= max_sw_w) {
      ui::draw_tabular_digits(it, cx - sw_total_w / 2, sw_y, ctx.font_time, ctx.col_white, sw_buf,
                              sw_dw, sw_cw, sw_ptw, has_bd_shadow);
      drew_readout = true;
    } else {
      // Narrow portrait fallback (e.g. Remote 320x480): keep full hero font_time for MM:SS
      // and baseline-align .t in font_chrono_time instead of shrinking the whole readout.
      const uint32_t total_s = cur_sw_ms / 1000U;
      const uint32_t tenths = (cur_sw_ms % 1000U) / 100U;
      char mmss_buf[12];
      char tenths_buf[8];
      std::snprintf(mmss_buf, sizeof(mmss_buf), "%02u:%02u",
                    static_cast<unsigned>(total_s / 60U), static_cast<unsigned>(total_s % 60U));
      std::snprintf(tenths_buf, sizeof(tenths_buf), ".%u", static_cast<unsigned>(tenths));
      int t_dw = 0, t_cw = 0, t_ptw = 0;
      ui::measure_tabular_font_metrics(ctx.font_chrono_time, t_dw, t_cw, &t_ptw);
      const int mmss_w = ui::measure_tabular_width(mmss_buf, sw_dw, sw_cw, sw_ptw);
      const int tenths_w = ui::measure_tabular_width(tenths_buf, t_dw, t_cw, t_ptw);
      if (mmss_w + tenths_w <= max_sw_w) {
        const int x0 = cx - (mmss_w + tenths_w) / 2;
        const int main_h = (ctx.font_time != nullptr && ctx.font_time->get_height() > 0)
                               ? ctx.font_time->get_height()
                               : kAutoFonts.time;
        const int tenths_h = (ctx.font_chrono_time != nullptr && ctx.font_chrono_time->get_height() > 0)
                                 ? ctx.font_chrono_time->get_height()
                                 : kAutoFonts.chrono;
        const int t_y = sw_y + ((main_h - tenths_h) * 34) / 100;
        ui::draw_tabular_digits(it, x0, sw_y, ctx.font_time, ctx.col_white, mmss_buf,
                                sw_dw, sw_cw, sw_ptw, has_bd_shadow);
        ui::draw_tabular_digits(it, x0 + mmss_w, t_y, ctx.font_chrono_time, ctx.col_white, tenths_buf,
                                t_dw, t_cw, t_ptw, has_bd_shadow);
        drew_readout = true;
      }
    }
  }
  if (!drew_readout) {
    int sw_dw = 0, sw_cw = 0, sw_ptw = 0;
    ui::measure_tabular_font_metrics(ctx.font_chrono_time, sw_dw, sw_cw, &sw_ptw);
    const int sw_total_w = ui::measure_tabular_width(sw_buf, sw_dw, sw_cw, sw_ptw);
    ui::draw_tabular_digits(it, cx - sw_total_w / 2, sw_y, ctx.font_chrono_time, ctx.col_white, sw_buf,
                            sw_dw, sw_cw, sw_ptw, has_bd_shadow);
  }

  // 3. Primary Stopwatch Action Pills (D-048 / D-070 / D-125 / D-131: system accent for primary actions)
  if (rs.stopwatch.running || cur_sw_ms > 0U) {
    const bool run = rs.stopwatch.running;
    const ui::ActionPillSpec specs[2] = {
        {run ? "PAUSE" : "RESUME", WidgetId::SW_PRIMARY_BTN,
         ctx.theme_primary, ui::chrome_card_bg_off(), ctx.col_white, 0, nullptr},
        {run ? "LAP" : "RESET", run ? WidgetId::SW_LAP_BTN : WidgetId::SW_RESET_BTN,
         run ? ctx.col_silver : ctx.col_red,
         run ? ui::chrome_card_bg_off() : ui::chrome_danger_bg(), ctx.col_white, 0, nullptr},
    };
    ui::action_pill_row(it, btn_y, btn_h, ly.max_content_w(),
                        action_pill_std_w(kUiScaleMilli), dp_px(12), specs, 2, ctx.font_small, dp_px(24));
  } else {
    const int start_w = std::min({ly.max_content_w(), action_pill_std_w(kUiScaleMilli),
                                  ly.band_safe_span(btn_y, btn_h, dp_px(24))});
    ui::action_pill_centered(it, cx, start_w, btn_y, btn_h,
                             ctx.theme_primary, ui::chrome_card_bg_off(),
                             "START", ctx.col_white, ctx.font_small,
                             WidgetId::SW_PRIMARY_BTN, kHitTap);
  }
}

}  // namespace

void render_time_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &rs = runtime_state();
  const int sub = std::clamp(rs.nav.time_subpage, 0, 3);

  switch (sub) {
    case TimeSubpage::CLOCK:
      render_time_clock_tab(it, ctx);
      break;
    case TimeSubpage::TIMERS:
      render_time_timers_tab(it, ctx);
      break;
    case TimeSubpage::ALARMS:
      render_time_alarms_tab(it, ctx);
      break;
    case TimeSubpage::STOPWATCH:
    default:
      render_time_stopwatch_tab(it, ctx);
      break;
  }

  const bool in_drilldown =
      (sub == TimeSubpage::TIMERS && timer_view_slot() != 0) ||
      (sub == TimeSubpage::ALARMS && rs.alarms.edit_idx != 0);
  if (!in_drilldown) {
    render_time_mode_bar(it, ctx, sub);
  }
}

namespace {

class TimeAppModule final : public IApp {
 public:
  bool has_mode_bar() const noexcept override { return true; }
  bool uses_wallpaper_backdrop() const noexcept override { return true; }
  bool is_at_root(const DeviceRuntimeState &rs, const PersistedDevicePrefs &) const noexcept override {
    return rs.timers.view_slot == 0 && rs.alarms.edit_idx == 0;
  }
  bool shows_hhmm(int subpage) const noexcept override {
    return (subpage & 0x0F) == TimeSubpage::ALARMS;
  }
  bool needs_anim(const DeviceRuntimeState &rs, uint32_t) const noexcept override {
    return rs.nav.time_subpage == TimeSubpage::STOPWATCH && rs.stopwatch.running;
  }
  void on_enter(uint32_t) noexcept override {
    auto &rs = runtime_state();
    rs.nav.time_subpage = TimeSubpage::CLOCK;
    rs.nav.world_clock_page = 0;
    rs.nav.alarm_edit_field = 1;
    timer_view_slot() = 0;
    rs.alarms.edit_idx = 0;
    touch_detail::snap_mode_bar_entry(0, rs.nav.time_subpage);
  }
  uint32_t state_rev(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const auto &prefs = ctx.prefs();
    const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
    const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
    Fnv1a32 h;
    h.add_i32(a_cnt);
    h.add_i32(t_cnt);
    h.add_i32(rs.nav.world_clock_page + 1);
    h.add_i32(rs.nav.timer_page + 1);
    h.add_i32(rs.nav.alarm_page + 1);
    for (int i = 0; i < a_cnt; ++i) {
      h.add_u32(prefs.alarms[i].hour);
      h.add_u32(prefs.alarms[i].minute);
      h.add_bool(prefs.alarms[i].enabled);
      h.add_u32(prefs.alarms[i].recurrence);
    }
    h.add_i32(rs.nav.alarm_edit_field);
    h.add_u32(rs.alarms.snooze_until);
    h.add_bool(prefs.show_utc_clock);
    h.add_str(prefs.local_clock_label);
    h.add_u32(0xFFU);
    h.add_str(prefs.world_clocks_spec);
    if (rs.nav.time_subpage == TimeSubpage::CLOCK) {
      const uint64_t tz_h = area_ctx_state().local_tz_hash;
      h.add_u32(static_cast<uint32_t>(tz_h ^ (tz_h >> 32U)));
    }
    h.add_u32(rs.stopwatch.elapsed_ms ^ (static_cast<uint32_t>(rs.stopwatch.lap_count) << 24));
    h.add_i32(timer_view_slot() + 1);
    h.add_i32(rs.timers.duration_sec);
    h.add_i32(rs.timers.remaining_sec);
    h.add_u32((rs.timers.running ? 1U : 0U) | (rs.timers.paused ? 2U : 0U));
    for (int i = 0; i < t_cnt; ++i) {
      const auto &ts = rs.timers.slots[i];
      h.add_i32(ts.duration_sec);
      h.add_i32(ts.remaining_sec);
      h.add_u32((ts.running ? 1U : 0U) | (ts.paused ? 2U : 0U));
    }
    return h.finish_non_zero();
  }
  void render(Rgb565Surface &it, const UiFrameContext &ctx) override {
    render_time_page(it, ctx);
  }
  bool on_swipe(const SwipeEvent &ev) override {
    auto &rs = runtime_state();
    const auto &prefs = persisted_prefs();
    const auto &ly = layout();
    if (ev.rt == nullptr) return false;
    const int sub = std::clamp(rs.nav.time_subpage, 0, 3);
    const bool in_drilldown =
        (sub == TimeSubpage::TIMERS && timer_view_slot() != 0) ||
        (sub == TimeSubpage::ALARMS && rs.alarms.edit_idx != 0);
    if (in_drilldown || ev.h_dir == 0 || ev.start_y >= ly.mode_bar_zone_top()) {
      return false;
    }
    int *page_ptr = nullptr;
    int max_pg = 0;
    if (sub == TimeSubpage::CLOCK) {
      WorldClockEntry *wc_entries = world_clock_entries_scratch();
      const int tot_wc = collect_active_world_clocks(prefs, area_ctx_state(), wc_entries);
      const int wc_per_pg = time_world_clock_per_page();
      page_ptr = &rs.nav.world_clock_page;
      max_pg = std::max(1, (tot_wc + wc_per_pg - 1) / wc_per_pg) - 1;
    } else if (sub == TimeSubpage::TIMERS) {
      const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
      const int per_pg = time_tile_grid_per_page();
      page_ptr = &rs.nav.timer_page;
      max_pg = std::max(1, (t_cnt + per_pg - 1) / per_pg) - 1;
    } else if (sub == TimeSubpage::ALARMS) {
      const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
      const int per_pg = time_tile_grid_per_page();
      page_ptr = &rs.nav.alarm_page;
      max_pg = std::max(1, (std::max(1, a_cnt) + per_pg - 1) / per_pg) - 1;
    }
    if (page_ptr == nullptr) return false;
    bool changed = false;
    *page_ptr = touch_detail::step_h_pager_swipe(
        *page_ptr, 0, max_pg, ev.h_dir, false, PageId::TIME, ev.now_ms, changed);
    if (changed) mark_dirty_full();
    ev.rt->schedule_disp();
    return true;
  }
  void touch_context_bits(const DeviceRuntimeState &rs, int &out_sub, int &out_drill) const noexcept override {
    out_sub = rs.nav.time_subpage;
    out_drill = 0;
    if (out_sub == 1 && rs.timers.view_slot > 0) {
      out_drill = rs.timers.view_slot;
    } else if (out_sub == 2 && rs.alarms.edit_idx > 0) {
      out_drill = rs.alarms.edit_idx;
    }
  }
  bool live_sec_active(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    if (rs.nav.time_subpage == TimeSubpage::CLOCK) return true;
    if (rs.nav.time_subpage == TimeSubpage::ALARMS) {
      const uint32_t now_ep = ctx.now.is_valid()
                                  ? static_cast<uint32_t>(ctx.now.timestamp)
                                  : (ctx.now_ms / 1000U);
      return rs.alarms.snooze_until > now_ep &&
             (rs.alarms.snooze_until - now_ep) <= 86400U;
    }
    if (rs.nav.time_subpage == TimeSubpage::TIMERS) {
      if (rs.timers.running) return true;
      const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
      for (int i = 0; i < t_cnt; ++i) {
        if (rs.timers.slots[i].running) return true;
      }
      return false;
    }
    if (rs.nav.time_subpage == TimeSubpage::STOPWATCH) return rs.stopwatch.running;
    return false;
  }
  HitOutcome on_touch_down(const HitEvent &ev) override {
    if (ev.engine == nullptr) return HitOutcome::Ignored;
    auto &rs = runtime_state();
    auto &prefs = persisted_prefs();
    const auto &rt = ev.engine->runtime();
    const uint16_t wid = ev.widget_id;
    const uint32_t now_ms = ev.now_ms;
    const int sub = std::clamp(rs.nav.time_subpage, 0, 3);

    if (sub == TimeSubpage::TIMERS && timer_view_slot() > 0) {
      int &view_idx = timer_view_slot();
      if (wid == WidgetId::BACK_BUTTON) {
        if (!ev.allow()) return HitOutcome::NoRedraw;
        view_idx = 0;
        return HitOutcome::DirtyFull;
      }
      const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
      const int s_idx = std::clamp(view_idx - 1, 0, t_cnt - 1);
      auto &s = timer_slots()[s_idx];
      if (wid == WidgetId::TIMER_PRIMARY_BTN) {
        if (!ev.allow()) return HitOutcome::NoRedraw;
        timer_alarm_controller().toggle_slot_run(s_idx, now_ms);
        rt.apply_power_policy();
        return HitOutcome::Schedule;
      }
      if (wid == WidgetId::TIMER_DELETE_BTN && !s.running && !s.paused && t_cnt > 1) {
        if (!ev.allow()) return HitOutcome::NoRedraw;
        if (!delete_timer_slot(rs.timers, s_idx)) return HitOutcome::NoRedraw;
        const int next_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
        const int max_pg = std::max(0, (next_cnt - 1) / time_tile_grid_per_page());
        rs.nav.timer_page = std::clamp(rs.nav.timer_page, 0, max_pg);
        sync_multi_timer_state();
        latter_core::check_and_emit_timer_alarm_state(now_ms);
        rt.apply_power_policy();
        return HitOutcome::DirtyFull;
      }
      if (wid == WidgetId::STEPPER_BTN) {
        if (s.running || s.paused || !ev.allow()) return HitOutcome::NoRedraw;
        static constexpr int kStepSecs[4] = {-300, -60, 60, 300};
        const int col = std::clamp<int>(ev.slot_idx >= 0 ? ev.slot_idx : ev.param, 0, 3);
        s.duration_sec = std::clamp(s.duration_sec + kStepSecs[col], 60, 3600);
        s.remaining_sec = s.duration_sec;
        sync_multi_timer_state();
        rt.apply_power_policy();
        return HitOutcome::Schedule;
      }
      if (wid == WidgetId::TIMER_PLUS_1M_BTN && (s.running || s.paused)) {
        if (!ev.allow(TOUCH_DEBOUNCE_RAPID)) return HitOutcome::NoRedraw;
        timer_alarm_controller().add_time_to_slot(s_idx, 60, now_ms);
        rt.apply_power_policy();
        return HitOutcome::Schedule;
      }
      if (wid == WidgetId::TIMER_RESET_BTN) {
        if (!ev.allow()) return HitOutcome::NoRedraw;
        timer_alarm_controller().reset_or_cancel_slot(s_idx, now_ms);
        rt.apply_power_policy();
        return HitOutcome::Schedule;
      }
      return HitOutcome::Ignored;
    }

    if (sub == TimeSubpage::ALARMS && rs.alarms.edit_idx > 0) {
      if (wid == WidgetId::BACK_BUTTON) {
        if (!ev.allow()) return HitOutcome::NoRedraw;
        rs.alarms.edit_idx = 0;
        return HitOutcome::DirtyFull;
      }
      if (wid == WidgetId::ALARM_HH_BTN || wid == WidgetId::ALARM_MM_BTN) {
        if (!ev.allow(TOUCH_DEBOUNCE_RAPID)) return HitOutcome::NoRedraw;
        rs.nav.alarm_edit_field = (wid == WidgetId::ALARM_HH_BTN) ? 0 : 1;
        return HitOutcome::Schedule;
      }
      const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
      if (a_cnt <= 0) {
        rs.alarms.edit_idx = 0;
        return HitOutcome::DirtyFull;
      }
      const int a_idx = std::clamp(rs.alarms.edit_idx - 1, 0, a_cnt - 1);
      auto &ap = prefs.alarms[a_idx];
      if (wid == WidgetId::STEPPER_BTN) {
        if (!ev.allow()) return HitOutcome::NoRedraw;
        const int col = std::clamp<int>(ev.slot_idx >= 0 ? ev.slot_idx : ev.param, 0, 3);
        if (rs.nav.alarm_edit_field == 0) {
          static constexpr int kHSteps[4] = {-6, -1, 1, 6};
          ap.hour = static_cast<uint8_t>((static_cast<int>(ap.hour) + 24 + kHSteps[col]) % 24);
        } else {
          static constexpr int kMSteps[4] = {-5, -1, 1, 5};
          ap.minute = static_cast<uint8_t>((static_cast<int>(ap.minute) + 60 + kMSteps[col]) % 60);
        }
        latter_core::sync_local_pref_key_edit(latter_core::PrefKey::ALARMS_SUMMARY);
        return HitOutcome::Schedule;
      }
      if (wid == WidgetId::ALARM_RECUR_BTN) {
        if (!ev.allow()) return HitOutcome::NoRedraw;
        ap.recurrence = static_cast<uint8_t>((ap.recurrence + 1) % 4);
        latter_core::sync_local_pref_key_edit(latter_core::PrefKey::ALARMS_SUMMARY);
        return HitOutcome::Schedule;
      }
      if (wid == WidgetId::ALARM_DELETE_BTN) {
        if (!ev.allow()) return HitOutcome::NoRedraw;
        for (int i = a_idx; i + 1 < a_cnt; ++i) {
          prefs.alarms[i] = prefs.alarms[i + 1];
        }
        prefs.alarms[a_cnt - 1] = PersistedAlarmPref{8, 0, false, 0};
        prefs.alarm_count = static_cast<uint8_t>(a_cnt - 1);
        const int deleted_1based = a_idx + 1;
        if (rs.alarms.ringing_idx == deleted_1based) rs.alarms.ringing_idx = 0;
        else if (rs.alarms.ringing_idx > deleted_1based) --rs.alarms.ringing_idx;
        if (snoozed_alarm_slot() == deleted_1based) {
          rs.alarms.snooze_until = 0;
          snoozed_alarm_slot() = 0;
        } else if (snoozed_alarm_slot() > deleted_1based) {
          --snoozed_alarm_slot();
        }
        rs.alarms.edit_idx = 0;
        const int rem_cnt = static_cast<int>(prefs.alarm_count);
        const int max_pg = std::max(0, (std::max(1, rem_cnt) - 1) / time_tile_grid_per_page());
        rs.nav.alarm_page = std::clamp(rs.nav.alarm_page, 0, max_pg);
        latter_core::sync_local_pref_key_edit(latter_core::PrefKey::ALARMS_SUMMARY);
        return HitOutcome::DirtyFull;
      }
      return HitOutcome::Ignored;
    }

    if (sub == TimeSubpage::STOPWATCH) {
      if (wid == WidgetId::SW_PRIMARY_BTN) {
        if (!ev.allow()) return HitOutcome::NoRedraw;
        toggle_digital_stopwatch(rs.stopwatch, now_ms);
        latter_core::check_and_emit_timer_alarm_state(now_ms);
        return HitOutcome::Schedule;
      }
      if (wid == WidgetId::SW_LAP_BTN) {
        if (!ev.allow(TOUCH_DEBOUNCE_RAPID) || !rs.stopwatch.running) return HitOutcome::NoRedraw;
        touch_detail::record_stopwatch_lap(rs.stopwatch, now_ms - rs.stopwatch.start_time_ms);
        return HitOutcome::Schedule;
      }
      if (wid == WidgetId::SW_RESET_BTN) {
        if (!ev.allow()) return HitOutcome::NoRedraw;
        rs.stopwatch.reset();
        latter_core::check_and_emit_timer_alarm_state(now_ms);
        return HitOutcome::Schedule;
      }
    }
    return HitOutcome::Ignored;
  }
  HitOutcome on_hit(const HitEvent &ev) override {
    if (ev.engine == nullptr) return HitOutcome::Ignored;
    auto &rs = runtime_state();
    auto &prefs = persisted_prefs();
    const auto &rt = ev.engine->runtime();
    const uint16_t wid = ev.widget_id;
    const uint32_t now_rel = ev.now_ms;
    const int sub = std::clamp(rs.nav.time_subpage, 0, 3);

    const HitOutcome mb = touch_detail::handle_mode_bar_tap(
        ev, 4, sub, nullptr, [&](int target_sub) { rs.nav.time_subpage = target_sub; });
    if (mb != HitOutcome::Ignored) return mb;

    auto step_pager = [&](int &page_ref, int max_pg) -> HitOutcome {
      const int dir = (ev.part == WidgetPart::Increment || ev.param > 0) ? 1 : -1;
      page_ref = std::clamp(page_ref + dir, 0, max_pg);
      return HitOutcome::DirtyFull;
    };

    if (sub == TimeSubpage::CLOCK) {
      if (wid == WidgetId::PAGER_CHEVRON) {
        WorldClockEntry *wc_entries = world_clock_entries_scratch();
        const int tot_wc = collect_active_world_clocks(prefs, area_ctx_state(), wc_entries);
        return step_pager(rs.nav.world_clock_page,
                          std::max(0, (tot_wc - 1) / time_world_clock_per_page()));
      }
      return HitOutcome::Ignored;
    }

    if (sub == TimeSubpage::TIMERS && timer_view_slot() == 0) {
      const int t_cnt = std::clamp<int>(rs.timers.active_count, 1, kMaxTimers);
      if (wid == WidgetId::PAGER_CHEVRON) {
        return step_pager(rs.nav.timer_page,
                          std::max(0, (t_cnt - 1) / time_tile_grid_per_page()));
      }
      if (wid == WidgetId::TIMER_ADD_BTN) {
        const int new_idx = add_timer_slot(rs.timers, 300);
        if (new_idx < 0) return HitOutcome::NoRedraw;
        rs.nav.timer_page = new_idx / time_tile_grid_per_page();
        timer_view_slot() = new_idx + 1;
        sync_multi_timer_state();
        return HitOutcome::DirtyFull;
      }
      if (wid == WidgetId::CONTROL_TILE) {
        const int idx = std::clamp(static_cast<int>(ev.param), 0, t_cnt - 1);
        if (ev.part == WidgetPart::Medallion) {
          timer_alarm_controller().toggle_slot_run(idx, now_rel);
          rt.apply_power_policy();
          return HitOutcome::Schedule;
        }
        timer_view_slot() = idx + 1;
        return HitOutcome::DirtyFull;
      }
      return HitOutcome::Ignored;
    }

    if (sub == TimeSubpage::ALARMS && rs.alarms.edit_idx == 0) {
      const int a_cnt = std::min<int>(prefs.alarm_count, kMaxAlarms);
      if (wid == WidgetId::ALARM_SNOOZE_CANCEL) {
        rs.alarms.snooze_until = 0;
        snoozed_alarm_slot() = 0;
        return HitOutcome::Schedule;
      }
      if (wid == WidgetId::PAGER_CHEVRON) {
        return step_pager(rs.nav.alarm_page,
                          std::max(0, (std::max(1, a_cnt) - 1) / time_tile_grid_per_page()));
      }
      if (wid == WidgetId::ALARM_ADD_BTN && a_cnt < kMaxAlarms) {
        prefs.alarms[a_cnt] = PersistedAlarmPref{8, 0, true, 0};
        prefs.alarm_count = static_cast<uint8_t>(a_cnt + 1);
        rs.nav.alarm_page = a_cnt / time_tile_grid_per_page();
        rs.alarms.edit_idx = a_cnt + 1;
        rs.nav.alarm_edit_field = 1;
        latter_core::sync_local_pref_key_edit(latter_core::PrefKey::ALARMS_SUMMARY);
        return HitOutcome::DirtyFull;
      }
      if (a_cnt > 0 && wid == WidgetId::CONTROL_TILE) {
        const int a_idx = std::clamp(static_cast<int>(ev.param), 0, a_cnt - 1);
        if (ev.part == WidgetPart::Medallion) {
          prefs.alarms[a_idx].enabled = !prefs.alarms[a_idx].enabled;
          if (!prefs.alarms[a_idx].enabled &&
              (rs.alarms.ringing_idx == a_idx + 1 || snoozed_alarm_slot() == a_idx + 1)) {
            rs.alarms.snooze_until = 0;
            snoozed_alarm_slot() = 0;
          }
          latter_core::sync_local_pref_key_edit(latter_core::PrefKey::ALARMS_SUMMARY);
          return HitOutcome::Schedule;
        }
        rs.alarms.edit_idx = a_idx + 1;
        rs.nav.alarm_edit_field = 1;
        return HitOutcome::DirtyFull;
      }
    }
    return HitOutcome::Ignored;
  }
  bool on_hardware_button(const HardwareButtonEvent &ev) noexcept override {
    auto &rs = runtime_state();
    if (ev.kind == HardwareButtonKind::CrownShort && rs.nav.time_subpage == TimeSubpage::STOPWATCH) {
      display_lifecycle().note_activity(ev.now_ms);
      toggle_digital_stopwatch(rs.stopwatch, ev.now_ms);
      if (rs.stopwatch.running) {
        latter_runtime().set_ui_anim_poller(true);
      }
      (void)ui_bridge().invalidate_band(latter_core::UiBandTarget::FullNow);
      return true;
    }
    return false;
  }
};

}  // namespace

IApp &time_app_module() noexcept {
  static TimeAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
