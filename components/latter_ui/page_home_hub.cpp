#include "ui_pages.h"
#include "ui_app_module.h"
#include "ui_control_grid.h"
#include "ui_tile_grid.h"
#include "touch_dispatch_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace latter_ui {
using namespace latter_core;

namespace {

struct HomeHubModeIconCtx {
  const int *tabs{nullptr};
  int count{0};
  int more_slot{-1};
};

void draw_home_hub_tab_glyph(Rgb565Surface &it, int tab_id,
                             int bx, int by, int ir,
                             UiColor fg_c, bool sh) {
  switch (tab_id) {
    case HomeHubTab::ALARM:
      ui::draw_icon_shield_home(it, bx, by, ir, fg_c, sh);
      break;
    case HomeHubTab::INTERCOM:
      ui::draw_icon_intercom_handset(it, bx, by, ir, fg_c, sh);
      break;
    case HomeHubTab::THERMOSTAT:
      render_mdi_icon(it, "mdi:thermostat", bx, by, std::max(16, 2 * ir), fg_c, sh, "mdi:thermometer");
      break;
    case HomeHubTab::ENTRY:
      ui::draw_icon_lock(it, bx, by, ir, fg_c, true, sh);
      break;
    case HomeHubTab::VACUUM:
    default:
      ui::draw_icon_robot_vacuum(it, bx, by, ir, fg_c, sh);
      break;
  }
}

const char *home_hub_more_tile_label(int tab_id) noexcept {
  switch (tab_id) {
    case HomeHubTab::ALARM:      return "Security";
    case HomeHubTab::INTERCOM:   return "Intercom";
    case HomeHubTab::THERMOSTAT: return "Thermostat";
    case HomeHubTab::ENTRY:      return "Entry";
    case HomeHubTab::VACUUM:
    default:                     return "Vacuum";
  }
}

void draw_home_hub_more_tile_icon(Rgb565Surface &it, int bx, int by, int icon_r,
                                  UiColor fg_c, bool sh, void *user_ctx) {
  const int tab_id = static_cast<int>(reinterpret_cast<intptr_t>(user_ctx));
  draw_home_hub_tab_glyph(it, tab_id, bx, by, icon_r, fg_c, sh);
}

void draw_home_hub_mode_icon(Rgb565Surface &it, int g_idx,
                             int bx, int by, int ir,
                             UiColor fg_c, bool sh, void *user_ctx) {
  const auto *mc = static_cast<const HomeHubModeIconCtx *>(user_ctx);
  if (mc == nullptr) return;
  if (mc->more_slot >= 0 && g_idx == mc->more_slot) {
    render_mdi_icon(it, "mdi:dots-horizontal", bx, by, std::max(16, 2 * ir), fg_c, sh);
    return;
  }
  if (mc->tabs == nullptr || g_idx < 0 || g_idx >= mc->count) return;
  draw_home_hub_tab_glyph(it, mc->tabs[g_idx], bx, by, ir, fg_c, sh);
}

void draw_hub_minus_icon(Rgb565Surface &it, int cx, int cy, int r,
                         UiColor col, bool shadow, void *) {
  ui::draw_icon_minus(it, cx, cy, r, col, shadow);
}

void draw_hub_plus_icon(Rgb565Surface &it, int cx, int cy, int r,
                        UiColor col, bool shadow, void *) {
  ui::draw_icon_plus(it, cx, cy, r, col, shadow);
}

LATTER_NOINLINE void render_home_hub_mode_bar(Rgb565Surface &it, const UiFrameContext &ctx,
                              const int *tabs, int tab_count, int active_slot,
                              bool has_more_overflow, int max_bar_slots) {
  if (tab_count <= 1) return;
  if (has_more_overflow) {
    const int more_slot = max_bar_slots - 1;
    const int vis_active = (active_slot >= more_slot) ? more_slot : active_slot;
    home_hub_mode_bar_page() = 0;
    HomeHubModeIconCtx ic{tabs, tab_count, more_slot};
    ui::mode_bar(it, ctx.cx, max_bar_slots, vis_active, 0,
                 ctx.theme_primary, ctx.col_white, draw_home_hub_mode_icon, &ic);
  } else {
    home_hub_mode_bar_page() = get_mode_bar_start_index(tab_count, home_hub_mode_bar_page(), layout().dock_slot_count);
    HomeHubModeIconCtx ic{tabs, tab_count, -1};
    ui::mode_bar(it, ctx.cx, tab_count, active_slot, home_hub_mode_bar_page(),
                 ctx.theme_primary, ctx.col_white, draw_home_hub_mode_icon, &ic);
  }
}

int render_hub_selector_pill(Rgb565Surface &it, const UiFrameContext &ctx,
                             int active_idx, int item_count,
                             const std::string &item_name, const char *fallback_hdr,
                             int hdr_cy, uint16_t prev_wid, uint16_t next_wid) {
  const int cx = ctx.cx;
  if (item_count <= 1) {
    const std::string hdr_txt = !item_name.empty() ? to_ascii_upper(item_name) : std::string(fallback_hdr);
    render_page_header(it, cx, hdr_txt, ctx.font_small);
    return layout().hdr_y + dp_px(22);
  }

  // Adaptive curved-chord header pager (D-108 / Q12): returns actual bottom Y so hero never overlaps.
  const std::string title = !item_name.empty() ? to_ascii_upper(item_name) : std::string(fallback_hdr);
  char badge[32];
  std::snprintf(badge, sizeof(badge), "%d / %d", active_idx + 1, item_count);
  const int bot_y = ui::header_pager_bar(
      it, cx, hdr_cy, title, ctx.font_small, ctx.col_white, true,
      prev_wid, next_wid, -1, 1, true, true, badge);
  return bot_y + dp_px(6);
}

LATTER_NOINLINE void render_alarm_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                      const DeviceRuntimeState &rs, const HomeHubState &hub,
                      int content_top, int content_bot) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  const int alarm_cnt = hub.alarm_count();
  if (alarm_cnt <= 0) {
    render_page_header(it, cx, "SECURITY ALARM", ctx.font_small);
    render_empty_state(it, cx, (content_top + content_bot) / 2,
                       "No Security Alarm configured", ctx.font_small, ctx.col_slate);
    return;
  }

  const int a_idx = std::clamp(hub.alarm_idx, 0, alarm_cnt - 1);
  const auto &ap = hub.alarms[static_cast<size_t>(a_idx)];
  if (alarm_cnt == 1) {
    render_page_header(it, cx, "SECURITY ALARM", ctx.font_small);
  } else {
    const int pager_bot = render_hub_selector_pill(
        it, ctx, a_idx, alarm_cnt, ap.name, "SECURITY ALARM",
        ly.hdr_y + dp_px(2), WidgetId::ALARM_PREV_BTN, WidgetId::ALARM_NEXT_BTN);
    content_top = std::max(content_top, pager_bot);
  }

  const std::string &alarm_state =
      !ap.state.empty() ? ap.state : rs.area.alarm_state;
  const uint16_t caps = effective_alarm_caps(hub, ap.entity_id);
  const bool pulse = ((ctx.now_ms / 400U) % 2U) != 0U;
  const bool is_fb = is_feedback_active(ctx.now_ms, rs.area.feedback_timer, kAreaFeedbackDurationMs, rs.area.action_feedback);

  const char *badge_txt = kUnknownGlyph;
  Color badge_col = ctx.col_slate;
  if (!alarm_state.empty()) {
    if (eq_ascii_ci_sv(alarm_state, "disarmed")) {
      badge_txt = "Disarmed";
      badge_col = ctx.col_green;
    } else if (eq_ascii_ci_sv(alarm_state, "armed_home")) {
      badge_txt = "Armed Home";
      badge_col = ctx.col_warm_gold;
    } else if (eq_ascii_ci_sv(alarm_state, "armed_away")) {
      badge_txt = "Armed Away";
      badge_col = ctx.col_red;
    } else if (eq_ascii_ci_sv(alarm_state, "armed_night")) {
      badge_txt = "Armed Night";
      badge_col = ctx.col_accent_cyan;
    } else if (eq_ascii_ci_sv(alarm_state, "armed_vacation")) {
      badge_txt = "Armed Vacation";
      badge_col = ctx.theme_primary;
    } else if (eq_ascii_ci_sv(alarm_state, "arming") || eq_ascii_ci_sv(alarm_state, "pending")) {
      badge_txt = eq_ascii_ci_sv(alarm_state, "pending") ? "Entry Pending" : "Arming...";
      badge_col = pulse ? ctx.col_white : ctx.col_warm_gold;
    } else if (eq_ascii_ci_sv(alarm_state, "triggered")) {
      badge_txt = "Triggered!";
      badge_col = pulse ? ctx.col_white : ctx.col_red;
    } else {
      badge_txt = alarm_state.c_str();
      badge_col = ctx.col_silver;
    }
  }

  HomeHubActionSpec specs[4]{};
  const int act_cnt = resolve_alarm_actions(alarm_state, caps, specs);
  const bool use_two_rows =
      (act_cnt == 4 && ly.size_class != SizeClass::Expanded) ||
      home_hub_uses_two_rows(
          act_cnt, content_top, content_bot, SCREEN_W, SCREEN_H,
          LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
          LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);

  const int avail_h = std::max(140, content_bot - content_top);
  const int icon_r = ui::hero_icon_r(dp_px(use_two_rows ? 104 : 124));
  const int icon_h = 2 * icon_r;
  const int probe_w = std::max(80, ly.band_safe_span(content_top + avail_h / 3, dp_px(32), dp_px(16)));
  const UiFontView st_font = ui::pick_fitting_font(
      badge_txt, probe_w, ctx.font_date, ctx.font_btn_bold, ctx.font_small);
  int st_tw = 0, st_xo = 0, st_bl = 0, st_h = dp_px(26);
  if (st_font != nullptr) st_font->measure(badge_txt, &st_tw, &st_xo, &st_bl, &st_h);
  st_h = std::max(dp_px(20), st_h);

  UiFontView fb_font = ctx.font_small;
  int fb_h = dp_px(18);
  if (is_fb) {
    fb_font = ui::pick_fitting_font(
        rs.area.action_feedback.c_str(), probe_w, ctx.font_small, ctx.font_micro);
    int fb_tw = 0, fb_xo = 0, fb_bl = 0;
    if (fb_font != nullptr) fb_font->measure(rs.area.action_feedback.c_str(), &fb_tw, &fb_xo, &fb_bl, &fb_h);
    fb_h = std::max(dp_px(16), fb_h);
  }

  const int deck_h = use_two_rows
      ? std::max(dp_px(116), 2 * ly.min_row_hit_px() + 12)
      : std::max(action_pill_std_h(kUiScaleMilli) + 8, ly.min_hit_px() + 4);
  VStackItem stack_items[4]{};
  int stack_n = 0;
  stack_items[stack_n++] = {icon_h, 0, -1};
  stack_items[stack_n++] = {st_h, dp_px(kGapRelatedDp), dp_px(4)};
  int fb_idx = -1;
  if (is_fb) {
    fb_idx = stack_n;
    stack_items[stack_n++] = {fb_h, dp_px(kGapTightDp), dp_px(2)};
  }
  const int deck_idx = stack_n;
  stack_items[stack_n++] = {deck_h, dp_px(use_two_rows ? kGapSectionDp : kGapActionDp), dp_px(kGapTightDp)};
  const VStackLayout vs = solve_vstack(content_top, content_bot, stack_items, stack_n, true);

  // D-048: Status readout rendered directly over wallpaper with 1px kChromeShadow (never inside a glass card).
  const bool is_disarmed = eq_ascii_ci_sv(alarm_state, "disarmed");
  ui::draw_icon_shield_home(it, cx, vs.cy[0], icon_r, badge_col, true, !is_disarmed);

  const int st_max_w = std::max(80, ly.band_safe_span(vs.cy[1], st_h + dp_px(8), dp_px(16)));
  const UiFontView eff_st_font = ui::pick_fitting_font(
      badge_txt, st_max_w, ctx.font_date, ctx.font_btn_bold, ctx.font_small);
  const std::string fit_badge = fit_text_to_width_font(std::string(badge_txt), st_max_w, eff_st_font);
  ui::shadow_print(it, cx, vs.cy[1], eff_st_font, badge_col, TextAlign::CENTER, fit_badge.c_str());

  if (is_fb && fb_idx >= 0) {
    const int fb_max_w = std::max(80, ly.band_safe_span(vs.cy[fb_idx], fb_h + dp_px(6), dp_px(16)));
    const UiFontView eff_fb_font = ui::pick_fitting_font(
        rs.area.action_feedback.c_str(), fb_max_w, ctx.font_small, ctx.font_micro);
    const std::string fit_fb = fit_text_to_width_font(rs.area.action_feedback, fb_max_w, eff_fb_font);
    ui::shadow_print(it, cx, vs.cy[fb_idx], eff_fb_font, ctx.col_silver, TextAlign::CENTER, fit_fb.c_str());
  }

  const int deck_top = std::min(vs.top[deck_idx], std::max(content_top, content_bot - deck_h));
  const int deck_bot = std::min(content_bot, deck_top + deck_h);
  HomeHubPillGeom geoms[4]{};
  const int geom_cnt = compute_home_hub_pill_deck(
      act_cnt, deck_top, deck_bot, SCREEN_W, SCREEN_H,
      LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      use_two_rows, geoms, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);

  int codes[4]{};
  for (int i = 0; i < geom_cnt; ++i) {
    codes[i] = specs[i].code;
    const bool use_short = (!use_two_rows && geom_cnt >= 3 && geoms[i].w < dp_px(92));
    ui::action_pill_centered(
        it, geoms[i].cx, geoms[i].w, geoms[i].cy, geoms[i].h,
        ctx.theme_primary, ui::chrome_card_bg_off(),
        use_short ? specs[i].short_label : specs[i].label,
        ctx.col_white, ctx.font_small, WidgetId::NONE);
  }
  register_home_hub_pill_deck_hits(frame_hits(), WidgetId::ALARM_MODE_BASE, codes, geoms, geom_cnt);
}

LATTER_NOINLINE void render_intercom_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                         const DeviceRuntimeState &rs, const HomeHubState &hub,
                         int content_top, int content_bot, bool has_mode_bar) {
  const int cx = ctx.cx;
  const bool dictating = broadcast_dictation_active(rs);
  const bool show_fb = dictating ||
                       is_feedback_active(ctx.now_ms, rs.intercom.broadcast_feedback_ms,
                                          kBroadcastFeedbackDurationMs, rs.intercom.broadcast_feedback);
  const auto &peers = intercom_peers_state().peers;
  const bool has_peers = !peers.empty();
  const bool is_broadcast = (rs.intercom.subtab != 0) || dictating || !has_peers;

  if (show_fb && !rs.intercom.broadcast_feedback.empty()) {
    const std::string fit_fb = fit_text_to_width_font(
        rs.intercom.broadcast_feedback, safe_span(layout().hdr_y, 16), ctx.font_small);
    render_page_header(it, cx, fit_fb, ctx.font_small);
  } else {
    render_page_header(it, cx, has_peers ? "INTERCOM" : "BROADCAST", ctx.font_small);
  }

  const auto &ly = layout();
  if (has_peers) {
    const int seg_h = home_hub_intercom_seg_h();
    const int seg_hit_h = std::max(seg_h, ly.min_row_hit_px());
    const int seg_cy = content_top + seg_hit_h / 2;
    const int seg_w = std::min({ly.list_card_w, ly.band_safe_span(seg_cy, seg_hit_h, dp_px(16)), dp_px(280)});
    ui::segmented_toggle(it, cx, seg_cy, seg_w, seg_h,
                         "Call", "Broadcast", is_broadcast,
                         ctx.font_small, ctx.theme_primary, ctx.col_white, ctx.col_slate,
                         WidgetId::HUB_INTERCOM_TAB_CALL, WidgetId::HUB_INTERCOM_TAB_BROADCAST,
                         /*row_hit_tier=*/true);
  }

  const int list_top = home_hub_intercom_list_top(has_mode_bar, has_peers);
  const int min_hit = UiLayout::mm_to_px(7.0f);
  const int bounce_y = edge_bounce().offset_px(
      PageId::HOME_HUB, GestureAxisLock::Vertical, ctx.now_ms, LATTER_PANEL_PPI);

  if (!is_broadcast) {
    const int peer_cnt = static_cast<int>(peers.size());
    if (peer_cnt <= 0) {
      runtime_state().intercom.peer_page = 0;
      render_empty_state(it, cx, (list_top + content_bot) / 2,
                         "No Devices available to call", ctx.font_small, ctx.col_slate);
      return;
    }

    const int per_pg = home_hub_intercom_peers_per_page(has_mode_bar);
    const int total_pages = std::max(1, (peer_cnt + per_pg - 1) / per_pg);
    const int pips_inset = (total_pages > 1) ? 24 : 14;
    int &cur_pg = runtime_state().intercom.peer_page;
    cur_pg = std::clamp(cur_pg, 0, total_pages - 1);
    const int base_idx = cur_pg * per_pg;
    const int vis_cnt = std::min(per_pg, peer_cnt - base_idx);

    const int rows_avail = std::max(40, content_bot - list_top);
    const int min_gap = std::max(4, dp_px(6));
    const int max_row_h = (rows_avail - std::max(0, per_pg - 1) * min_gap) / per_pg;
    const int min_card_h = std::max(34, std::min(ly.min_row_hit_px(), ly.slot5_h));
    const int card_h = std::clamp(std::min(ly.slot5_h, max_row_h), min_card_h, dp_px(62));
    const int std_gap = std::max(min_gap, ly.slot5_stride - ly.slot5_h);
    const int eff_gap = (vis_cnt > 1)
                            ? std::clamp((rows_avail - vis_cnt * card_h) / (vis_cnt - 1), min_gap, std_gap)
                            : 0;
    const int block_h = vis_cnt * card_h + std::max(0, vis_cnt - 1) * eff_gap;
    const int start_y0 = list_top + std::max(0, (rows_avail - block_h) / 2);
    const int top_cy = start_y0 + card_h / 2;
    const int bot_cy = start_y0 + std::max(0, vis_cnt - 1) * (card_h + eff_gap) + card_h / 2;
    const int stack_w = std::min({ly.list_card_w,
                                  ly.band_safe_span(top_cy, card_h, dp_px(pips_inset)),
                                  ly.band_safe_span(bot_cy, card_h, dp_px(pips_inset))});

    const int draw_cnt = std::min(vis_cnt, kMaxIntercomRowHitSlots);
    for (int i = 0; i < draw_cnt; ++i) {
      const int g_idx = base_idx + i;
      const auto &p = peers[static_cast<size_t>(g_idx)];
      const int cy_r = start_y0 + i * (card_h + eff_gap) + card_h / 2 + bounce_y;
      const bool ready = p.is_callable();
      const char *sub_txt = p.is_area()
                                ? "Area"
                                : (!p.area.empty() ? p.area.c_str() : nullptr);
      const char *badge = nullptr;
      UiColor badge_c = ctx.col_slate;
      if (!ready) {
        if (p.status == 'b') {
          badge = "Busy";
          badge_c = ctx.col_warm_gold;
        } else if (p.status == 'd') {
          badge = "DND";
          badge_c = ctx.col_slate;
        } else {
          badge = "Offline";
          badge_c = ctx.col_gray;
        }
      }
      const char *mdi = p.is_area()
                            ? "mdi:home-group"
                            : (ready ? "mdi:phone" : "mdi:phone-off");
      ui::list_row(it, cx, cy_r, stack_w, card_h,
                   p.name.empty() ? p.id.c_str() : p.name.c_str(), sub_txt,
                   ui::chrome_card_bg_off(),
                   ready ? ui::chrome_card_brd_on() : ui::chrome_card_brd_off(),
                   ready ? ctx.col_white : ctx.col_slate,
                   ctx.col_slate, ctx.font_small,
                   static_cast<uint16_t>(WidgetId::INTERCOM_PEER_BASE + i),
                   kHitTap, static_cast<int16_t>(g_idx),
                   mdi, badge, badge_c);
    }
    if (total_pages > 1) {
      render_vertical_page_pips(it, cur_pg > 0, cur_pg + 1 < total_pages,
                                ctx.col_bg, ctx.theme_primary,
                                has_mode_bar ? ly.mode_bar_zone_top() : (SCREEN_H - dp_px(16)));
    }
    return;
  }

  const auto &phrases = hub.broadcast_phrase_list;
  const int total_cnt = static_cast<int>(phrases.size());

  const int speak_h = action_pill_std_h(kUiScaleMilli);
  const int std_speak_w = action_pill_std_w(kUiScaleMilli);
  const int speak_hit_h = std::max(speak_h, min_hit);
  const char *speak_lbl = dictating
                              ? (rs.voice.vad_active ? "Listening..." : "Cancel")
                              : "Speak";
  const Color speak_brd = dictating ? ctx.col_red : ctx.theme_primary;
  const Color speak_bg = dictating ? ui::chrome_danger_bg() : ui::chrome_card_bg_off();
  const char *speak_mdi = dictating ? "mdi:microphone-off" : "mdi:microphone";

  const int per_pg = home_hub_broadcast_per_page(has_mode_bar, has_peers);
  const int total_pages = std::max(1, (total_cnt + per_pg - 1) / per_pg);
  const int pips_inset = (total_pages > 1) ? 24 : 14;
  const int speak_cy = content_bot - speak_h / 2 - std::max(2, dp_px(4));
  const int rows_bot = speak_cy - speak_hit_h / 2 - std::max(4, dp_px(6));

  if (total_cnt <= 0) {
    home_hub_broadcast_page() = 0;
    const int empty_cy = (list_top + rows_bot) / 2;
    render_empty_state(it, cx, empty_cy,
                       "No Quick Phrases configured", ctx.font_small, ctx.col_slate);
    const int speak_w = std::min({std_speak_w, ly.band_safe_span(speak_cy, speak_h, dp_px(14))});
    ui::action_pill_centered(it, cx, speak_w, speak_cy, speak_h,
                             speak_brd, speak_bg, speak_lbl, ctx.col_white,
                             ctx.font_small, WidgetId::INTERCOM_SPEAK_BTN,
                             kHitTap, 0, speak_hit_h, speak_mdi);
    return;
  }

  const int rows_avail = std::max(40, rows_bot - list_top);
  const int min_gap = std::max(4, dp_px(6));
  const int max_row_h = (rows_avail - std::max(0, per_pg - 1) * min_gap) / per_pg;
  const int min_card_h = std::max(34, std::min(ly.min_row_hit_px(), ly.slot5_h));
  const int card_h = std::clamp(std::min(ly.slot5_h, max_row_h), min_card_h, dp_px(62));
  const int std_gap = std::max(min_gap, ly.slot5_stride - ly.slot5_h);
  int &cur_pg = home_hub_broadcast_page();
  cur_pg = std::clamp(cur_pg, 0, total_pages - 1);
  const int base_idx = cur_pg * per_pg;
  const int vis_cnt = std::min(per_pg, total_cnt - base_idx);

  const int eff_gap = (vis_cnt > 1)
                          ? std::clamp((rows_avail - vis_cnt * card_h) / (vis_cnt - 1), min_gap, std_gap)
                          : 0;
  const int block_h = vis_cnt * card_h + std::max(0, vis_cnt - 1) * eff_gap;
  const int start_y0 = list_top + std::max(0, (rows_avail - block_h) / 2);
  const int top_cy = start_y0 + card_h / 2;
  const int bot_cy = start_y0 + std::max(0, vis_cnt - 1) * (card_h + eff_gap) + card_h / 2;
  const int stack_w = std::min({ly.list_card_w,
                                ly.band_safe_span(top_cy, card_h, dp_px(pips_inset)),
                                ly.band_safe_span(bot_cy, card_h, dp_px(pips_inset))});

  const int draw_cnt = std::min(vis_cnt, kMaxIntercomRowHitSlots);
  for (int i = 0; i < draw_cnt; ++i) {
    const int g_idx = base_idx + i;
    const int cy_r = start_y0 + i * (card_h + eff_gap) + card_h / 2 + bounce_y;
    ui::list_row(it, cx, cy_r, stack_w, card_h,
                 phrases[static_cast<size_t>(g_idx)].c_str(), nullptr,
                 ui::chrome_card_bg_off(), ui::chrome_card_brd_on(),
                 ctx.col_white, ctx.col_slate, ctx.font_small,
                 static_cast<uint16_t>(WidgetId::INTERCOM_ROW_BASE + i),
                 kHitTap, static_cast<int16_t>(g_idx),
                 "mdi:bullhorn");
  }
  {
    const int speak_w = std::min({std_speak_w, ly.band_safe_span(speak_cy, speak_h, dp_px(pips_inset))});
    ui::action_pill_centered(it, cx, speak_w, speak_cy, speak_h,
                             speak_brd, speak_bg, speak_lbl, ctx.col_white,
                             ctx.font_small, WidgetId::INTERCOM_SPEAK_BTN,
                             kHitTap, 0, speak_hit_h, speak_mdi);
  }
  if (total_pages > 1) {
    render_vertical_page_pips(it, cur_pg > 0, cur_pg + 1 < total_pages,
                              ctx.col_bg, ctx.theme_primary,
                              has_mode_bar ? ly.mode_bar_zone_top() : (SCREEN_H - dp_px(16)));
  }
}

LATTER_NOINLINE void render_thermostat_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                           const DeviceRuntimeState &rs,
                           int content_top, int content_bot) {
  const int cx = ctx.cx;
  const auto &hub = home_hub_state();
  const int th_cnt = hub.thermostat_count();
  if (th_cnt <= 0) {
    render_page_header(it, cx, "THERMOSTAT", ctx.font_small);
    render_empty_state(it, cx, (content_top + content_bot) / 2,
                       "No Thermostat configured", ctx.font_small, ctx.col_slate);
    return;
  }

  const int idx = std::clamp(hub.thermostat_idx, 0, th_cnt - 1);
  const auto &z = hub.thermostats[static_cast<size_t>(idx)];
  const int hdr_cy = layout().hdr_y + dp_px(2);
  const int pager_bot = render_hub_selector_pill(
      it, ctx, idx, th_cnt, z.name,
      "THERMOSTAT", hdr_cy,
      WidgetId::THERMOSTAT_PREV_BTN, WidgetId::THERMOSTAT_NEXT_BTN);
  const int top_y = std::max(content_top, pager_bot);
  render_climate_controls_deck(it, ctx, rs, z, top_y, content_bot);
}

struct EntryIconCtx {
  bool is_lock{true};
  bool active_state{false};
};

void draw_entry_item_icon(Rgb565Surface &it, int cx, int cy, int r,
                          UiColor col, bool shadow, void *user_ctx) {
  const auto *ec = static_cast<const EntryIconCtx *>(user_ctx);
  if (ec == nullptr) return;
  if (ec->is_lock) {
    ui::draw_icon_lock(it, cx, cy, r, col, ec->active_state, shadow);
  } else {
    ui::draw_icon_garage_door(it, cx, cy, r, col, ec->active_state, shadow);
  }
}

LATTER_NOINLINE void render_entry_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                      const DeviceRuntimeState &rs,
                      int content_top, int content_bot, bool /*has_mode_bar*/) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  const auto &hub = home_hub_state();
  const int ent_cnt = hub.entry_count();
  const int per_pg = control_tile_grid_per_page();
  const int total_pages = std::max(1, (ent_cnt + per_pg - 1) / per_pg);
  const int page = std::clamp(hub.entry_page, 0, total_pages - 1);

  const bool is_fb = is_feedback_active(ctx.now_ms, rs.area.feedback_timer, kAreaFeedbackDurationMs, rs.area.action_feedback);
  std::string hdr_txt = "ENTRY";
  if (is_fb) {
    hdr_txt = fit_text_to_width_font(rs.area.action_feedback, safe_span(ly.hdr_y, 16), ctx.font_small);
  }
  const int hdr_grid_top = ui::render_control_grid_header(
      it, ctx, hdr_txt.c_str(), page, total_pages, /*show_pips=*/true);

  if (ent_cnt <= 0) {
    render_empty_state(it, cx, (content_top + content_bot) / 2,
                       "No Entry Controls configured", ctx.font_small, ctx.col_slate);
    return;
  }

  const int start_i = page * per_pg;
  const int vis_cnt = std::min(per_pg, ent_cnt - start_i);

  ui::ControlTileItem *tiles = ui::control_tile_scratch();
  EntryIconCtx icon_ctxs[9]{};
  for (int slot = 0; slot < vis_cnt && slot < 9; ++slot) {
    const int global_i = start_i + slot;
    const auto &item = hub.entries[static_cast<size_t>(global_i)];
    const char *title = !item.name.empty()
        ? item.name.c_str()
        : (item.is_lock ? "Door Lock" : "Garage Door");
    ui::ControlTileItem &t = tiles[slot];
    t = ui::ControlTileItem{};
    t.title = title;
    t.is_two_zone = false;
    t.show_chevron = false;
    t.draw_icon_fn = draw_entry_item_icon;
    t.icon_ctx = &icon_ctxs[slot];
    t.primary_wid = static_cast<uint16_t>(WidgetId::ENTRY_ACTION_BASE + slot);
    t.param = static_cast<int16_t>(global_i);
    if (item.is_lock) {
      const LockState ls = item.lock_state;
      const bool locked = (ls == LockState::LOCKED);
      const bool unlocked = (ls == LockState::UNLOCKED);
      icon_ctxs[slot] = EntryIconCtx{true, !unlocked};
      t.subtitle = locked ? "Locked" : (unlocked ? "Unlocked" : kUnknownGlyph);
      t.active = unlocked;
      t.medallion_lit = locked || unlocked;
      t.accent_c = unlocked ? ctx.col_red : (locked ? ctx.col_green : ui::chrome_card_brd_off());
      t.title_c = ctx.col_white;
      t.subtitle_c = locked ? ctx.col_green : (unlocked ? ctx.col_red : ctx.col_slate);
    } else {
      const GarageState gs = item.garage_state;
      const bool closed = (gs == GarageState::CLOSED);
      const bool is_open = (gs == GarageState::OPEN);
      icon_ctxs[slot] = EntryIconCtx{false, is_open};
      t.subtitle = closed ? "Closed" : (is_open ? "Open" : kUnknownGlyph);
      t.active = is_open;
      t.medallion_lit = closed || is_open;
      t.accent_c = is_open ? ctx.col_warm_gold : (closed ? ctx.col_green : ui::chrome_card_brd_off());
      t.title_c = ctx.col_white;
      t.subtitle_c = closed ? ctx.col_green : (is_open ? ctx.col_warm_gold : ctx.col_slate);
    }
  }

  ui::ControlTileGridSpec gspec{};
  gspec.page_id = PageId::HOME_HUB;
  gspec.cur_page = page;
  gspec.total_pages = total_pages;
  gspec.grid_top = std::max(content_top, hdr_grid_top);
  gspec.grid_bot = content_bot;
  gspec.items = tiles;
  gspec.item_count = vis_cnt;
  gspec.empty_message = "No Entry Controls configured";
  ui::render_control_tile_grid(it, ctx, gspec);
}

LATTER_NOINLINE void render_vacuum_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                       const DeviceRuntimeState &rs,
                       int content_top, int content_bot) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  const auto &hub = home_hub_state();
  const int vac_cnt = hub.vacuum_count();
  if (vac_cnt <= 0) {
    render_page_header(it, cx, "ROBOT VACUUM", ctx.font_small);
    render_empty_state(it, cx, (content_top + content_bot) / 2,
                       "No Robot Vacuum configured", ctx.font_small, ctx.col_slate);
    return;
  }

  const int idx = std::clamp(hub.vacuum_idx, 0, vac_cnt - 1);
  const auto &v = hub.vacuums[static_cast<size_t>(idx)];
  const int hdr_cy = layout().hdr_y + dp_px(2);
  const int pager_bot = render_hub_selector_pill(
      it, ctx, idx, vac_cnt, v.name,
      "ROBOT VACUUM", hdr_cy,
      WidgetId::VACUUM_PREV_BTN, WidgetId::VACUUM_NEXT_BTN);
  const int top_y = std::max(content_top, pager_bot);

  const std::string &vst = v.state;
  const bool is_cln = eq_ascii_ci_sv(vst, "cleaning");
  const bool is_psd = eq_ascii_ci_sv(vst, "paused");
  const bool is_idl = eq_ascii_ci_sv(vst, "idle");
  const bool is_ret = eq_ascii_ci_sv(vst, "returning");
  const bool is_dck = eq_ascii_ci_sv(vst, "docked");
  const bool is_err = eq_ascii_ci_sv(vst, "error");

  const char *st_lbl = vst.empty() ? kUnknownGlyph
                     : (is_cln ? "Cleaning"
                     : (is_psd ? "Paused"
                     : (is_idl ? "Idle"
                     : (is_ret ? "Returning"
                     : (is_dck ? "Docked"
                     : (is_err ? "Error" : vst.c_str()))))));
  const Color st_col = is_cln ? ctx.col_green
                     : ((is_psd || is_idl) ? ctx.col_warm_gold
                     : (is_ret ? ctx.col_silver
                     : (is_dck ? ctx.col_accent_cyan
                     : (is_err ? ctx.col_red : ctx.col_slate))));
  const bool is_fb = is_feedback_active(ctx.now_ms, rs.area.feedback_timer, kAreaFeedbackDurationMs, rs.area.action_feedback);

  const int avail_h = std::max(120, content_bot - top_y);
  const int icon_r = ui::hero_icon_r(dp_px(124));
  const int icon_h = 2 * icon_r;
  const int probe_w = std::max(80, ly.band_safe_span(top_y + avail_h / 3, dp_px(32), dp_px(16)));
  const UiFontView st_font = ui::pick_fitting_font(
      st_lbl, probe_w, ctx.font_date, ctx.font_btn_bold, ctx.font_small);
  int st_tw = 0, st_xo = 0, st_bl = 0, st_h = dp_px(26);
  if (st_font != nullptr) st_font->measure(st_lbl, &st_tw, &st_xo, &st_bl, &st_h);
  st_h = std::max(dp_px(20), st_h);

  int fb_h = dp_px(18);
  if (is_fb) {
    const UiFontView fb_probe_font = ui::pick_fitting_font(
        rs.area.action_feedback.c_str(), probe_w, ctx.font_small, ctx.font_micro);
    int fb_tw = 0, fb_xo = 0, fb_bl = 0;
    if (fb_probe_font != nullptr) fb_probe_font->measure(rs.area.action_feedback.c_str(), &fb_tw, &fb_xo, &fb_bl, &fb_h);
    fb_h = std::max(dp_px(16), fb_h);
  }

  const int deck_h = std::max(action_pill_std_h(kUiScaleMilli) + 8, ly.min_hit_px() + 4);
  VStackItem stack_items[4]{};
  int stack_n = 0;
  stack_items[stack_n++] = {icon_h, 0, -1};
  stack_items[stack_n++] = {st_h, dp_px(kGapRelatedDp), dp_px(4)};
  int fb_idx = -1;
  if (is_fb) {
    fb_idx = stack_n;
    stack_items[stack_n++] = {fb_h, dp_px(kGapTightDp), dp_px(2)};
  }
  const int deck_idx = stack_n;
  stack_items[stack_n++] = {deck_h, dp_px(kGapActionDp), dp_px(kGapTightDp)};
  const VStackLayout vs = solve_vstack(top_y, content_bot, stack_items, stack_n, true);

  // D-048: Robot vacuum icon + status text rendered directly over wallpaper with kChromeShadow
  ui::draw_icon_robot_vacuum(it, cx, vs.cy[0], icon_r, st_col, true);

  const int st_max_w = std::max(80, ly.band_safe_span(vs.cy[1], st_h + dp_px(8), dp_px(16)));
  const UiFontView eff_st_font = ui::pick_fitting_font(
      st_lbl, st_max_w, ctx.font_date, ctx.font_btn_bold, ctx.font_small);
  const std::string fit_st = fit_text_to_width_font(std::string(st_lbl), st_max_w, eff_st_font);
  ui::shadow_print(it, cx, vs.cy[1], eff_st_font, st_col, TextAlign::CENTER, fit_st.c_str());

  if (is_fb && fb_idx >= 0) {
    const int fb_max_w = std::max(80, ly.band_safe_span(vs.cy[fb_idx], fb_h + dp_px(6), dp_px(16)));
    const UiFontView eff_fb_font = ui::pick_fitting_font(
        rs.area.action_feedback.c_str(), fb_max_w, ctx.font_small, ctx.font_micro);
    const std::string fit_fb = fit_text_to_width_font(rs.area.action_feedback, fb_max_w, eff_fb_font);
    ui::shadow_print(it, cx, vs.cy[fb_idx], eff_fb_font, ctx.col_silver, TextAlign::CENTER, fit_fb.c_str());
  }

  HomeHubActionSpec specs[4]{};
  const uint16_t eff_vcaps = (v.caps != 0U) ? v.caps : kVacuumCapDefault;
  const int act_cnt = resolve_vacuum_actions(vst, eff_vcaps, specs);
  const int deck_top = std::min(vs.top[deck_idx], std::max(top_y, content_bot - deck_h));
  const int deck_bot = std::min(content_bot, deck_top + deck_h);
  HomeHubPillGeom geoms[4]{};
  const int geom_cnt = compute_home_hub_pill_deck(
      act_cnt, deck_top, deck_bot, SCREEN_W, SCREEN_H,
      LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      false, geoms, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);

  int codes[4]{};
  for (int i = 0; i < geom_cnt; ++i) {
    codes[i] = specs[i].code;
    ui::action_pill_centered(
        it, geoms[i].cx, geoms[i].w, geoms[i].cy, geoms[i].h,
        ctx.theme_primary, ui::chrome_card_bg_off(),
        specs[i].label, ctx.col_white, ctx.font_small, WidgetId::NONE);
  }
  register_home_hub_pill_deck_hits(frame_hits(), WidgetId::VACUUM_ACTION_BASE, codes, geoms, geom_cnt);
}

LATTER_NOINLINE void render_home_hub_more_subpage(
    Rgb565Surface &it, const UiFrameContext &ctx,
    const int *tabs, int tab_count, int tab, int max_bar_slots) {
  const int start_i = max_bar_slots - 1;
  const int over_cnt = std::max(0, tab_count - start_i);
  const int cols = effective_tile_grid_cols();
  const int rows = effective_tile_grid_rows();
  const int per_pg = std::max(1, cols * rows);
  ui::TileGridEntry entries[kMaxHomeHubTabs]{};
  int entry_cnt = 0;
  for (int k = 0; k < over_cnt && entry_cnt < kMaxHomeHubTabs; ++k) {
    const int t_id = tabs[start_i + k];
    const bool is_act = (t_id == tab);
    const int local = k % per_pg;
    ui::TileGridEntry &e = entries[entry_cnt];
    e.label = home_hub_more_tile_label(t_id);
    e.subtitle = nullptr;
    e.active = is_act;
    e.disabled = false;
    e.state = -1;
    e.inverted_badge = false;
    e.has_accent = is_act;
    e.accent_c = ctx.theme_primary;
    e.text_c = is_act ? ctx.theme_primary : ctx.col_white;
    e.draw_icon_fn = draw_home_hub_more_tile_icon;
    e.icon_ctx = reinterpret_cast<void *>(static_cast<intptr_t>(t_id));
    e.widget_param = static_cast<int16_t>(t_id);
    e.col_span = 1U;
    e.row_span = 1U;
    e.col = static_cast<int8_t>(local % cols);
    e.row = static_cast<int8_t>(local / cols);
    e.visual_page = 0;
    ++entry_cnt;
  }
  ui::TileGridPageSpec spec{};
  spec.page_id = PageId::HOME_HUB;
  spec.card_widget_base = WidgetId::HOME_HUB_MORE_CAT_BASE;
  spec.cur_page = 0;
  spec.total_pages = 1;
  spec.page_title_upper = "MORE CONTROLS";
  spec.empty_message = "No extra controls";
  spec.has_back_btn = true;
  spec.entries = entries;
  spec.entry_count = entry_cnt;
  ui::render_tile_grid_page(it, ctx, spec);
  render_back_button(it, ctx.cx, ctx.font_small, layout().back_y, "< Back");
}

}  // namespace

void render_home_hub_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &rs = runtime_state();
  const auto &hub = home_hub_state();

  int tabs[kMaxHomeHubTabs]{};
  const int tab_count = collect_home_hub_tabs(tabs, hub);
  if (tab_count <= 0) {
    render_page_header(it, ctx.cx, "HOME HUB", ctx.font_small);
    render_empty_state(it, ctx.cx, layout().slot5_cy,
                       "No Home Controls configured", ctx.font_small, ctx.col_slate);
    return;
  }

  int active_slot = -1;
  for (int i = 0; i < tab_count; ++i) {
    if (tabs[i] == home_hub_tab()) {
      active_slot = i;
      break;
    }
  }
  if (active_slot < 0) {
    home_hub_tab() = tabs[0];
    active_slot = 0;
  }
  const int tab = tabs[active_slot];

  const int max_bar_slots = std::clamp(layout().dock_slot_count, 4, kMaxDockSlots);
  const bool use_more_menu =
      (persisted_prefs().nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
  const bool has_more_overflow = use_more_menu && (tab_count > max_bar_slots);
  if (!has_more_overflow && home_hub_state().more_open) {
    home_hub_state().more_open = false;
  }
  if (has_more_overflow && home_hub_state().more_open) {
    render_home_hub_more_subpage(it, ctx, tabs, tab_count, tab, max_bar_slots);
    return;
  }

  const bool has_mode_bar = (tab_count > 1);
  const ContentBand cb = layout().content_band(/*has_mode_bar=*/has_mode_bar, /*has_sub_hdr=*/false, /*has_back_btn=*/false);
  const int content_top = cb.top;
  const int content_bot = cb.bot;

  switch (tab) {
    case HomeHubTab::ALARM:
      render_alarm_tab(it, ctx, rs, hub, content_top, content_bot);
      break;
    case HomeHubTab::INTERCOM:
      render_intercom_tab(it, ctx, rs, hub, content_top, content_bot, has_mode_bar);
      break;
    case HomeHubTab::THERMOSTAT:
      render_thermostat_tab(it, ctx, rs, content_top, content_bot);
      break;
    case HomeHubTab::ENTRY:
      render_entry_tab(it, ctx, rs, content_top, content_bot, has_mode_bar);
      break;
    case HomeHubTab::VACUUM:
    default:
      render_vacuum_tab(it, ctx, rs, content_top, content_bot);
      break;
  }

  render_home_hub_mode_bar(it, ctx, tabs, tab_count, active_slot, has_more_overflow, max_bar_slots);
}

void render_climate_controls_deck(Rgb565Surface &it,
                                  const UiFrameContext &ctx,
                                  const DeviceRuntimeState &rs,
                                  const ThermostatZoneItem &clim,
                                  int content_top,
                                  int content_bot) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  const std::string &m = clim.mode;
  const uint16_t eff_caps = (clim.caps != 0U) ? clim.caps : kClimateCapDefault;
  const bool is_off = eq_ascii_ci_sv(m, "off");
  const bool is_heat = eq_ascii_ci_sv(m, "heat");
  const bool is_cool = eq_ascii_ci_sv(m, "cool");
  const bool is_auto = eq_ascii_ci_sv(m, "auto") || eq_ascii_ci_sv(m, "heat_cool");
  const bool is_fan = eq_ascii_ci_sv(m, "fan_only");
  const bool is_dry = eq_ascii_ci_sv(m, "dry");
  const bool show_setpoint_btns = thermostat_shows_setpoint_buttons(m, eff_caps);

  const Color sub_tint = is_heat ? ctx.col_orange
                       : (is_cool ? ctx.col_accent_cyan
                       : (is_auto ? ctx.col_silver
                       : (is_fan ? ctx.theme_primary
                       : (is_dry ? ctx.col_warm_gold : ctx.col_slate))));
  const char *mode_lbl = m.empty() ? kUnknownGlyph
                       : (is_heat ? "Heating"
                       : (is_cool ? "Cooling"
                       : (is_auto ? "Auto"
                       : (is_fan ? "Fan"
                       : (is_dry ? "Dry"
                       : (is_off ? "Off" : m.c_str()))))));

  ThermostatModeSpec mode_specs[6]{};
  const int mode_cnt = resolve_thermostat_modes(m, eff_caps, mode_specs);
  const bool use_two_rows = home_hub_uses_two_rows(
      mode_cnt, content_top, content_bot, SCREEN_W, SCREEN_H,
      LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);

  const int avail_h = std::max(120, content_bot - content_top);
  const int min_hit = UiLayout::mm_to_px(7.0f);
  const int btn_r = std::max(18, dp_px(use_two_rows ? 22 : 26));
  const int deck_h = use_two_rows
      ? std::max(dp_px(116), 2 * ly.min_row_hit_px() + 12)
      : std::max(action_pill_std_h(kUiScaleMilli) + 8, ly.min_hit_px() + 4);
  const int want_hero_h = std::max({dp_px(use_two_rows ? 82 : 104), 2 * btn_r + dp_px(16), min_hit});
  const int max_hero_h = std::max(std::max(56, 2 * btn_r + 8), avail_h - deck_h - dp_px(kGapTightDp));
  const int hero_h = std::min(want_hero_h, max_hero_h);

  const VStackItem stack_items[2] = {
      {hero_h, 0, -1},
      {deck_h, dp_px(use_two_rows ? kGapSectionDp : kGapActionDp), dp_px(kGapTightDp)},
  };
  const VStackLayout vs = solve_vstack(content_top, content_bot, stack_items, 2, true);
  const int hero_cy = vs.cy[0];
  const int hero_w = std::min({ly.max_content_w(380), dp_px(360), ly.band_safe_span(hero_cy, hero_h, dp_px(14))});
  const int hero_x0 = cx - hero_w / 2;

  const int btn_hit_r = std::max(btn_r, (min_hit + 1) / 2);
  const int minus_cx = hero_x0 + btn_r + std::max(8, dp_px(12));
  const int plus_cx = hero_x0 + hero_w - btn_r - std::max(8, dp_px(12));

  // D-048: Glass reserved strictly for interactive -/+ circles and HVAC mode pills;
  // temperature and current-reading text render directly over wallpaper with kChromeShadow.
  if (show_setpoint_btns) {
    ui::icon_circle_button(it, minus_cx, hero_cy, btn_r, ui::chrome_card_bg_off(), ui::chrome_card_brd_on(),
                           ctx.col_white, draw_hub_minus_icon, nullptr, WidgetId::NONE);
    ui::icon_circle_button(it, plus_cx, hero_cy, btn_r, ui::chrome_card_bg_off(), ui::chrome_card_brd_on(),
                           ctx.col_white, draw_hub_plus_icon, nullptr, WidgetId::NONE);
    register_thermostat_stepper_hits(frame_hits(), true, minus_cx, plus_cx, hero_cy, btn_r, btn_hit_r);
  }

  char tgt_buf[24];
  if (is_off) {
    std::snprintf(tgt_buf, sizeof(tgt_buf), "Off");
  } else if (clim.target_temp > 0 && show_setpoint_btns) {
    std::snprintf(tgt_buf, sizeof(tgt_buf), "%d\xC2\xB0", clim.target_temp);
  } else if (!show_setpoint_btns && !m.empty()) {
    std::snprintf(tgt_buf, sizeof(tgt_buf), "%s", mode_lbl);
  } else {
    std::snprintf(tgt_buf, sizeof(tgt_buf), "%s\xC2\xB0", kUnknownGlyph);
  }

  const int inner_span = show_setpoint_btns
      ? std::max(64, (plus_cx - btn_r) - (minus_cx + btn_r) - 12)
      : std::max(80, hero_w - 16);
  const UiFontView temp_font = ui::pick_fitting_font(
      tgt_buf, inner_span, ctx.font_chrono_time, ctx.font_date, ctx.font_btn_bold);
  int ttw = 0, txo = 0, tbl = 0, temp_h = dp_px(36);
  if (temp_font != nullptr) temp_font->measure(tgt_buf, &ttw, &txo, &tbl, &temp_h);
  temp_h = std::max(dp_px(24), temp_h);

  char sub_buf[48];
  const bool is_fb = is_feedback_active(ctx.now_ms, rs.area.feedback_timer, kAreaFeedbackDurationMs, rs.area.action_feedback);
  const float cur_t = clim.current_temp;
  const bool has_cur = !std::isnan(cur_t) && cur_t > -40.0f && cur_t < 150.0f;
  if (is_fb) {
    std::snprintf(sub_buf, sizeof(sub_buf), "%s", rs.area.action_feedback.c_str());
  } else if (is_off || (!show_setpoint_btns && !m.empty())) {
    if (has_cur) {
      std::snprintf(sub_buf, sizeof(sub_buf), "Current %.0f\xC2\xB0", cur_t);
    } else {
      sub_buf[0] = '\0';
    }
  } else if (has_cur) {
    std::snprintf(sub_buf, sizeof(sub_buf), "Current %.0f\xC2\xB0 \xC2\xB7 %s", cur_t, mode_lbl);
  } else {
    std::snprintf(sub_buf, sizeof(sub_buf), "%s", mode_lbl);
  }

  const bool has_sub = (sub_buf[0] != '\0');
  UiFontView sub_font = ctx.font_small;
  int sub_h = dp_px(18);
  if (has_sub) {
    sub_font = ui::pick_fitting_font(sub_buf, inner_span, ctx.font_small, ctx.font_micro);
    int stw = 0, sxo = 0, sbl = 0;
    if (sub_font != nullptr) sub_font->measure(sub_buf, &stw, &sxo, &sbl, &sub_h);
    sub_h = std::max(dp_px(14), sub_h);
  }
  const VStackItem hero_items[2] = {
      {temp_h, 0, -1},
      {sub_h, dp_px(kGapTightDp), dp_px(2)},
  };
  const VStackLayout hvs = solve_vstack(vs.top[0], vs.bot[0], hero_items, has_sub ? 2 : 1, true);
  ui::shadow_print(it, cx, hvs.cy[0], temp_font, ctx.col_white, TextAlign::CENTER, tgt_buf);

  if (has_sub) {
    const std::string fit_sub = fit_text_to_width_font(std::string(sub_buf), inner_span, sub_font);
    ui::shadow_print(it, cx, hvs.cy[1], sub_font, is_fb ? ctx.col_silver : sub_tint,
                     TextAlign::CENTER, fit_sub.c_str());
  }

  const int mode_top = std::min(vs.top[1], std::max(content_top, content_bot - deck_h));
  const int mode_bot = std::min(content_bot, mode_top + deck_h);
  HomeHubPillGeom geoms[6]{};
  const int geom_cnt = compute_home_hub_pill_deck(
      mode_cnt, mode_top, mode_bot, SCREEN_W, SCREEN_H,
      LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      use_two_rows, geoms, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);

  auto color_for_clim_code = [&](int code) -> Color {
    switch (code) {
      case 0: return ctx.col_orange;
      case 1: return ctx.col_accent_cyan;
      case 2: return ctx.col_green;
      case 4: return ctx.theme_primary;
      case 5: return ctx.col_warm_gold;
      case 3:
      default: return ctx.col_slate;
    }
  };

  int codes[6]{};
  for (int i = 0; i < geom_cnt; ++i) {
    codes[i] = mode_specs[i].code;
    const Color mc = color_for_clim_code(mode_specs[i].code);
    const bool act = mode_specs[i].active;
    ui::action_pill_centered(
        it, geoms[i].cx, geoms[i].w, geoms[i].cy, geoms[i].h,
        act ? mc : ui::chrome_card_brd_off(),
        act ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
        mode_specs[i].label,
        act ? ctx.col_white : ctx.col_slate,
        ctx.font_small, WidgetId::NONE);
  }
  register_home_hub_pill_deck_hits(frame_hits(), WidgetId::CLIMATE_MODE_BASE, codes, geoms, geom_cnt);
}

namespace {

class HomeHubAppModule final : public IApp {
 public:
  int id() const noexcept override { return PageId::HOME_HUB; }
  const char *route() const noexcept override { return "app:home_hub"; }
  bool has_mode_bar() const noexcept override { return true; }
  bool uses_wallpaper_backdrop() const noexcept override { return true; }
  uint32_t state_rev(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const auto &prefs = ctx.prefs();
    const auto &hh = home_hub_state();
    uint32_t hh_sig = 2166136261U;
    hh_sig = (hh_sig ^ (hh.catalog_rev ^ hh.live_rev)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(effective_alarm_caps(hh))) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(hh.alarm_idx + 1)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(hh.thermostat_idx + 1)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(hh.entry_page + 1)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(hh.broadcast_page + 1)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(rs.intercom.subtab + 1)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(rs.intercom.peer_page + 1)) * 16777619U;
    hh_sig = (hh_sig ^ (intercom_peers_state().state_rev + 1U)) * 16777619U;
    hh_sig = (hh_sig ^ (intercom_call_state().state_rev + 1U)) * 16777619U;
    hh_sig = (hh_sig ^ static_cast<uint32_t>(hh.vacuum_idx + 1)) * 16777619U;
    hh_sig = (hh_sig ^ hh.local_mutation_seq) * 16777619U;
    const uint32_t flags =
        (rs.intercom.cam_call_active ? 1U : 0U) |
        (rs.intercom.cam_listen_active ? 2U : 0U) |
        (!rs.intercom.cam_intercom_status.empty() ? 16U : 0U) |
        (rs.voice.vad_active ? 256U : 0U) |
        (rs.intercom.broadcast_dictation_active ? (1U << 17) : 0U) |
        (hh.more_open ? (1U << 20) : 0U) |
        (static_cast<uint32_t>(prefs.nav_bar_overflow & 1U) << 21);
    hh_sig = (hh_sig ^ flags) * 16777619U;
    return hh_sig | 1U;
  }
  void render(Rgb565Surface &it, const UiFrameContext &ctx) override {
    render_home_hub_page(it, ctx);
  }
  bool on_swipe(const SwipeEvent &ev) override {
    auto &rs = runtime_state();
    const auto &prefs = persisted_prefs();
    const auto &ly = layout();
    if (home_hub_state().more_open || ev.rt == nullptr) return false;
    int hh_tabs[kMaxHomeHubTabs]{};
    const int hh_cnt = collect_home_hub_tabs(hh_tabs);
    const bool hh_has_bar = (hh_cnt > 1);
    const int swipe_bot_y = hh_has_bar ? ly.mode_bar_zone_top() : SCREEN_H;
    if (home_hub_tab() == HomeHubTab::INTERCOM &&
        !broadcast_dictation_active(rs) && ev.v_dir != 0 && ev.start_y < swipe_bot_y) {
      const bool has_peers = !intercom_peers_state().peers.empty();
      if (has_peers && rs.intercom.subtab == 0) {
        const int peer_cnt = static_cast<int>(intercom_peers_state().peers.size());
        const int per_pg = home_hub_intercom_peers_per_page(hh_has_bar);
        const int tot_pg = std::max(1, (peer_cnt + per_pg - 1) / per_pg);
        bool changed = false;
        rs.intercom.peer_page = touch_detail::step_v_pager_swipe(
            rs.intercom.peer_page, 0, tot_pg - 1, ev.v_dir, false, PageId::HOME_HUB, ev.now_ms, changed);
      } else {
        const int total_cnt = home_hub_state().broadcast_phrase_count();
        const int per_pg = home_hub_broadcast_per_page(hh_has_bar, has_peers);
        const int tot_pg = std::max(1, (total_cnt + per_pg - 1) / per_pg);
        bool changed = false;
        home_hub_broadcast_page() = touch_detail::step_v_pager_swipe(
            home_hub_broadcast_page(), 0, tot_pg - 1, ev.v_dir, false, PageId::HOME_HUB, ev.now_ms, changed);
      }
      ev.rt->schedule_disp();
      return true;
    }
    if (ev.h_dir != 0) {
      const int hh_max_slots = std::clamp(ly.dock_slot_count, 4, kMaxDockSlots);
      const bool hh_use_more = (prefs.nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
      const bool hh_has_more = hh_use_more && (hh_cnt > hh_max_slots);
      auto commit_fn = [&]() { touch_detail::commit_swipe_gesture(ev.now_ms); };
      if (hh_has_bar && !hh_has_more &&
          touch_detail::handle_mode_bar_scroll_swipe(ev.h_dir, ev.start_y, hh_cnt,
                                                     &home_hub_mode_bar_page(), *ev.rt, commit_fn)) {
        return true;
      }
      if (ev.start_y < swipe_bot_y) {
        auto &hub = home_hub_state();
        if (home_hub_tab() == HomeHubTab::ENTRY && !hub.entries.empty()) {
          const int per_pg = control_tile_grid_per_page();
          bool changed = false;
          home_hub_entry_page() = touch_detail::step_h_pager_swipe(
              home_hub_entry_page(), 0, std::max(1, (hub.entry_count() + per_pg - 1) / per_pg) - 1,
              ev.h_dir, false, PageId::HOME_HUB, ev.now_ms, changed);
          if (changed) {
            ++hub.local_mutation_seq;
            mark_dirty_full();
          }
          ev.rt->schedule_disp();
          return true;
        }
        if (home_hub_tab() == HomeHubTab::ALARM && hub.alarm_count() > 1) {
          touch_detail::commit_swipe_gesture(ev.now_ms);
          hub.alarm_idx = step_wrap(std::clamp(hub.alarm_idx, 0, hub.alarm_count() - 1),
                                    ev.h_dir, hub.alarm_count());
          if (const auto *ap = hub.active_alarm()) {
            rs.area.alarm_state = ap->state;
          }
          mark_dirty_full();
          ev.rt->schedule_disp();
          return true;
        }
        if (home_hub_tab() == HomeHubTab::THERMOSTAT && hub.thermostat_count() > 1) {
          touch_detail::commit_swipe_gesture(ev.now_ms);
          hub.thermostat_idx = step_wrap(std::clamp(hub.thermostat_idx, 0, hub.thermostat_count() - 1),
                                         ev.h_dir, hub.thermostat_count());
          mark_dirty_full();
          ev.rt->schedule_disp();
          return true;
        }
        if (home_hub_tab() == HomeHubTab::VACUUM && hub.vacuum_count() > 1) {
          touch_detail::commit_swipe_gesture(ev.now_ms);
          hub.vacuum_idx = step_wrap(std::clamp(hub.vacuum_idx, 0, hub.vacuum_count() - 1),
                                     ev.h_dir, hub.vacuum_count());
          mark_dirty_full();
          ev.rt->schedule_disp();
          return true;
        }
      }
    }
    return false;
  }
  bool on_hit(const HitEvent &ev) override {
    return ev.engine != nullptr &&
           ev.engine->handle_tap_home_area_(ev.tx, ev.ty, ev.now_ms, ev.hit, ev.widget_id);
  }
};

}  // namespace

IApp &home_hub_app_module() noexcept {
  static HomeHubAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
