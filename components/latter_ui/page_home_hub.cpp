#include "ui_pages.h"
#include "ui_tile_grid.h"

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
    case HomeHubTab::INTERCOM:   return "Broadcast";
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

void render_home_hub_mode_bar(Rgb565Surface &it, const UiFrameContext &ctx,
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

void render_alarm_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                      const DeviceRuntimeState &rs, const AreaContextState &ac,
                      int content_top, int content_bot) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  render_page_header(it, cx, "SECURITY ALARM", ctx.font_small);
  if (ac.alarm_entity.empty()) {
    render_empty_state(it, cx, (content_top + content_bot) / 2,
                       "No Security Alarm configured", ctx.font_small, ctx.col_slate);
    return;
  }

  const std::string &alarm_state =
      !ac.alarm_state.empty() ? ac.alarm_state : rs.area.alarm_state;
  const uint16_t caps = effective_alarm_caps(ac);
  const bool pulse = ((ctx.now_ms / 400U) % 2U) != 0U;
  const bool is_fb = (ctx.now_ms - rs.area.feedback_timer < 1800U && !rs.area.action_feedback.empty());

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
      badge_col = ctx.theme_secondary;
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
  const int gap_hd = std::max(8, dp_px(12));
  const int deck_est_h = use_two_rows
      ? std::max(dp_px(116), 2 * ly.min_row_hit_px() + 12)
      : std::max(dp_px(64), ly.min_hit_px() + 4);
  const int max_hero_h = std::max(54, avail_h - deck_est_h - gap_hd);
  const int raw_hero_h = use_two_rows
      ? std::clamp((avail_h * 42) / 100, 64, dp_px(110))
      : std::clamp((avail_h * 54) / 100, 82, dp_px(138));
  const int hero_h = std::min(raw_hero_h, max_hero_h);
  const int group_h = hero_h + gap_hd + deck_est_h;
  const int hero_y0 = content_top + std::max(0, (avail_h - group_h) / 2);

  // D-048: Status readout rendered directly over wallpaper with 1px kChromeShadow (never inside a glass card).
  const int icon_cy = hero_y0 + (is_fb ? (hero_h * 25) / 100 : (hero_h * 32) / 100);
  const int st_y = hero_y0 + (is_fb ? (hero_h * 60) / 100 : (hero_h * 72) / 100);
  const bool is_disarmed = eq_ascii_ci_sv(alarm_state, "disarmed");
  ui::draw_icon_shield_home(it, cx, icon_cy, ui::hero_icon_r(hero_h), badge_col, true, !is_disarmed);

  const UiFontView st_font = (ly.size_class == SizeClass::Compact) ? ctx.font_btn_bold : ctx.font_date;
  const int st_max_w = std::max(80, ly.band_safe_span(st_y, dp_px(32), dp_px(16)));
  const std::string fit_badge = fit_text_to_width_font(std::string(badge_txt), st_max_w, st_font);
  ui::shadow_print(it, cx, st_y, st_font, badge_col, TextAlign::CENTER, fit_badge.c_str());

  if (is_fb) {
    const UiFontView fb_font = (ly.size_class == SizeClass::Compact) ? ctx.font_micro : ctx.font_small;
    const int fb_y = hero_y0 + (hero_h * 88) / 100;
    const int fb_max_w = std::max(80, ly.band_safe_span(fb_y, dp_px(24), dp_px(16)));
    const std::string fit_fb = fit_text_to_width_font(rs.area.action_feedback, fb_max_w, fb_font);
    ui::shadow_print(it, cx, fb_y, fb_font, ctx.theme_secondary, TextAlign::CENTER, fit_fb.c_str());
  }

  const int deck_top = hero_y0 + hero_h + gap_hd;
  const int deck_bot = std::min(content_bot, deck_top + deck_est_h + dp_px(12));
  HomeHubPillGeom geoms[4]{};
  const int geom_cnt = compute_home_hub_pill_deck(
      act_cnt, deck_top, deck_bot, SCREEN_W, SCREEN_H,
      LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      use_two_rows, geoms, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);

  auto color_for_alarm_code = [&](int code) -> Color {
    switch (code) {
      case 0: return ctx.col_green;
      case 1: return ctx.col_warm_gold;
      case 2: return ctx.col_red;
      case 3: return ctx.col_accent_cyan;
      case 4:
      default: return ctx.theme_primary;
    }
  };

  int codes[4]{};
  for (int i = 0; i < geom_cnt; ++i) {
    codes[i] = specs[i].code;
    const Color acc = color_for_alarm_code(specs[i].code);
    const bool is_disarm_cta = (specs[i].code == 0);
    const bool use_short = (!use_two_rows && geom_cnt >= 3 && geoms[i].w < dp_px(92));
    ui::action_pill_centered(
        it, geoms[i].cx, geoms[i].w, geoms[i].cy, geoms[i].h,
        acc, is_disarm_cta ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
        use_short ? specs[i].short_label : specs[i].label,
        ctx.col_white,
        (geom_cnt == 1 && ly.frame.w_dp >= 360) ? ctx.font_btn_bold : ctx.font_small,
        WidgetId::NONE);
  }
  register_home_hub_pill_deck_hits(frame_hits(), WidgetId::ALARM_MODE_BASE, codes, geoms, geom_cnt);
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
  char badge[20];
  std::snprintf(badge, sizeof(badge), "%d / %d", active_idx + 1, item_count);
  const int bot_y = ui::header_pager_bar(
      it, cx, hdr_cy, title, ctx.font_small, ctx.col_white, true,
      prev_wid, next_wid, -1, 1, true, true, badge);
  return bot_y + dp_px(6);
}

void render_intercom_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                         const DeviceRuntimeState &rs, const AreaContextState &ac,
                         int content_top, int content_bot, bool has_mode_bar) {
  const int cx = ctx.cx;
  const bool dictating = broadcast_dictation_active(rs);
  const bool show_fb = dictating ||
                       (!rs.intercom.broadcast_feedback.empty() &&
                        (ctx.now_ms - rs.intercom.broadcast_feedback_ms < 2200U));
  if (show_fb && !rs.intercom.broadcast_feedback.empty()) {
    const std::string fit_fb = fit_text_to_width_font(
        rs.intercom.broadcast_feedback, safe_span(layout().hdr_y, 16), ctx.font_small);
    render_page_header(it, cx, fit_fb, ctx.font_small);
  } else {
    render_page_header(it, cx, "BROADCAST", ctx.font_small);
  }

  const auto &ly = layout();
  const int min_hit = UiLayout::mm_to_px(7.0f);
  std::vector<std::string> phrases;
  const int total_cnt = parse_broadcast_phrases(ac.broadcast_phrases, phrases);

  const bool has_mic = (LATTER_HAS_MIC != 0);
  const int speak_h = (ly.size_class == SizeClass::Compact) ? dp_px(36) : dp_px(44);
  const int speak_hit_h = std::max(speak_h, min_hit);
  const char *speak_lbl = dictating
                              ? (rs.voice.vad_active ? "Listening..." : "Cancel")
                              : "Speak";
  const Color speak_brd = dictating ? ctx.col_red : ctx.theme_primary;
  const Color speak_bg = dictating ? ui::chrome_danger_bg() : ui::chrome_card_bg_on();
  const char *speak_mdi = dictating ? "mdi:microphone-off" : "mdi:microphone";

  if (total_cnt <= 0) {
    home_hub_broadcast_page() = 0;
    const int mid_cy = (content_top + content_bot) / 2;
    if (has_mic) {
      const int speak_w = std::min({ly.list_card_w, ly.band_safe_span(mid_cy, speak_h, dp_px(16))});
      ui::action_pill_centered(it, cx, speak_w, mid_cy, speak_h,
                               speak_brd, speak_bg, speak_lbl, ctx.col_white,
                               ctx.font_small, WidgetId::INTERCOM_SPEAK_BTN,
                               kHitTap | kHitFocusSlot, 0, speak_hit_h, speak_mdi);
    } else {
      render_empty_state(it, cx, mid_cy,
                         "No Quick Phrases configured", ctx.font_small, ctx.col_slate);
    }
    return;
  }

  int rows_top = content_top;
  if (has_mic) {
    const int speak_cy = content_top + speak_h / 2 + std::max(2, dp_px(4));
    const int speak_w = std::min({ly.list_card_w, ly.band_safe_span(speak_cy, speak_h, dp_px(14))});
    ui::action_pill_centered(it, cx, speak_w, speak_cy, speak_h,
                             speak_brd, speak_bg, speak_lbl, ctx.col_white,
                             ctx.font_small, WidgetId::INTERCOM_SPEAK_BTN,
                             kHitTap | kHitFocusSlot, 0, speak_hit_h, speak_mdi);
    rows_top = speak_cy + std::max(speak_h, speak_hit_h) / 2 + std::max(6, dp_px(8));
  }

  const int per_pg = home_hub_broadcast_per_page(has_mic, has_mode_bar);
  const int rows_avail = std::max(72, content_bot - rows_top);
  const int min_gap = std::max(4, dp_px(6));
  const int max_row_h = (rows_avail - std::max(0, per_pg - 1) * min_gap) / per_pg;
  const int card_h = std::clamp(std::min(ly.slot5_h, max_row_h), std::max(34, dp_px(38)), dp_px(62));
  const int std_gap = std::max(min_gap, ly.slot5_stride - ly.slot5_h);
  const int total_pages = std::max(1, (total_cnt + per_pg - 1) / per_pg);
  int &cur_pg = home_hub_broadcast_page();
  cur_pg = std::clamp(cur_pg, 0, total_pages - 1);
  const int base_idx = cur_pg * per_pg;
  const int vis_cnt = std::min(per_pg, total_cnt - base_idx);

  const int eff_gap = (vis_cnt > 1)
                          ? std::clamp((rows_avail - vis_cnt * card_h) / (vis_cnt - 1), min_gap, std_gap)
                          : 0;
  const int block_h = vis_cnt * card_h + std::max(0, vis_cnt - 1) * eff_gap;
  const int start_y0 = rows_top + std::max(0, (rows_avail - block_h) / 2);
  const int top_cy = start_y0 + card_h / 2;
  const int bot_cy = start_y0 + std::max(0, vis_cnt - 1) * (card_h + eff_gap) + card_h / 2;
  const int pips_inset = (total_pages > 1) ? 24 : 14;
  const int stack_w = std::min({ly.list_card_w,
                                ly.band_safe_span(top_cy, card_h, dp_px(pips_inset)),
                                ly.band_safe_span(bot_cy, card_h, dp_px(pips_inset))});
  const int bounce_y = edge_bounce().offset_px(
      PageId::HOME_HUB, GestureAxisLock::Vertical, ctx.now_ms, LATTER_PANEL_PPI);

  for (int i = 0; i < vis_cnt; ++i) {
    const int g_idx = base_idx + i;
    const int cy_r = start_y0 + i * (card_h + eff_gap) + card_h / 2 + bounce_y;
    ui::list_row(it, cx, cy_r, stack_w, card_h,
                 phrases[static_cast<size_t>(g_idx)].c_str(), nullptr,
                 ui::chrome_card_bg_off(), ui::chrome_card_brd_on(),
                 ctx.col_white, ctx.col_slate, ctx.font_small,
                 static_cast<uint16_t>(WidgetId::INTERCOM_ROW_BASE + i),
                 kHitTap | kHitFocusSlot, static_cast<int16_t>(g_idx),
                 "mdi:bullhorn");
  }
  if (total_pages > 1) {
    render_vertical_page_pips(it, cur_pg > 0, cur_pg + 1 < total_pages,
                              ctx.col_bg, ctx.theme_primary,
                              has_mode_bar ? ly.mode_bar_zone_top() : (SCREEN_H - dp_px(16)));
  }
}

void render_thermostat_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                           const DeviceRuntimeState &rs,
                           int content_top, int content_bot) {
  const int cx = ctx.cx;
  const auto &hub = home_hub_state();
  if (hub.thermostat_count <= 0) {
    render_page_header(it, cx, "THERMOSTAT", ctx.font_small);
    render_empty_state(it, cx, (content_top + content_bot) / 2,
                       "No Thermostat configured", ctx.font_small, ctx.col_slate);
    return;
  }

  const int idx = std::clamp(hub.thermostat_idx, 0, hub.thermostat_count - 1);
  const auto &z = hub.thermostats[idx];
  const int hdr_cy = layout().hdr_y + dp_px(2);
  const int pager_bot = render_hub_selector_pill(
      it, ctx, idx, hub.thermostat_count, z.name,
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

void render_entry_card(Rgb565Surface &it, const UiFrameContext &ctx,
                       int cx, int cy, int card_w, int card_h, int hit_h,
                       bool is_lock, const char *title, const char *state_txt,
                       UiColor state_col, const char *cta_txt,
                       UiColor cta_col, uint16_t btn_wid,
                       int16_t hit_param = 0) {
  // D-048 / D-070 / D-073: Strict button-only glass — bare shadowed icon/label/status on the left,
  // frosted-glass action pill on the right as the sole interactive control.
  EntryIconCtx icon_ctx{
      is_lock,
      is_lock ? (std::strcmp(state_txt, "Unlocked") != 0) : (std::strcmp(state_txt, "Open") == 0),
  };
  const int min_hit = UiLayout::mm_to_px(kHitFloorPrimaryMm);
  const int min_cta_w = std::max(84, min_hit);
  const int cta_w = safe_clamp(card_w / 3, min_cta_w, std::max(min_cta_w, dp_px(122)));
  const auto &ly = layout();
  const int min_cta_h = std::max(36, min_row_hit_px_for(LATTER_PANEL_PPI));
  const int max_cta_h = std::max(min_cta_h, std::min(card_h - dp_px(8), dp_px(64)));
  const int cta_h = safe_clamp(card_h - dp_px(16), min_cta_h, max_cta_h);
  const UiFontView pri_font = (ly.size_class == SizeClass::Compact) ? ctx.font_small : ctx.font_btn_bold;
  const UiFontView sec_font = (ly.size_class == SizeClass::Compact) ? ctx.font_micro : ctx.font_small;

  ui::labeled_action_row(
      it, cx, cy, card_w, card_h,
      title, state_txt, ctx.col_white, state_col, pri_font, sec_font,
      cta_txt, cta_w, cta_h, cta_col, ui::chrome_card_bg_on(), ctx.col_white,
      ctx.font_small, btn_wid, kHitTap | kHitFocusSlot, hit_param,
      std::max(cta_h, std::min(hit_h, min_hit + 8)),
      draw_entry_item_icon, &icon_ctx, state_col);
}

void render_entry_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                      const DeviceRuntimeState &rs,
                      int content_top, int content_bot, bool has_mode_bar) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  const bool is_fb = (ctx.now_ms - rs.area.feedback_timer < 1800U && !rs.area.action_feedback.empty());
  if (is_fb) {
    const std::string fit_fb = fit_text_to_width_font(
        rs.area.action_feedback, safe_span(ly.hdr_y, 16), ctx.font_small);
    render_page_header(it, cx, fit_fb, ctx.font_small);
  } else {
    render_page_header(it, cx, "ENTRY & GARAGE", ctx.font_small);
  }

  const auto &hub = home_hub_state();
  if (hub.entry_count <= 0) {
    render_empty_state(it, cx, (content_top + content_bot) / 2,
                       "No Entry Controls configured", ctx.font_small, ctx.col_slate);
    return;
  }

  const int avail_h = std::max(120, content_bot - content_top);
  const int min_hit = UiLayout::mm_to_px(7.0f);
  const int per_pg = home_hub_entry_per_page(has_mode_bar);
  const int total_pages = std::max(1, (hub.entry_count + per_pg - 1) / per_pg);
  const int page = std::clamp(hub.entry_page, 0, total_pages - 1);
  const int start_i = page * per_pg;
  const int vis_cnt = std::min(per_pg, hub.entry_count - start_i);
  const int bounce_y = edge_bounce().offset_px(
      PageId::HOME_HUB, GestureAxisLock::Vertical, ctx.now_ms, LATTER_PANEL_PPI);

  auto draw_item_slot = [&](int slot, int cy_card, int w_card, int card_h, int hit_h) {
    const int global_i = start_i + slot;
    const auto &item = hub.entries[global_i];
    const char *title = !item.name.empty()
        ? item.name.c_str()
        : (item.is_lock ? "Door Lock" : "Garage Door");
    if (item.is_lock) {
      const LockState ls = item.lock_state;
      const char *st_txt = (ls == LockState::LOCKED) ? "Locked"
                         : ((ls == LockState::UNLOCKED) ? "Unlocked" : kUnknownGlyph);
      const Color st_col = (ls == LockState::LOCKED) ? ctx.col_green
                         : ((ls == LockState::UNLOCKED) ? ctx.col_red : ctx.col_slate);
      const char *cta_txt = (ls == LockState::UNLOCKED) ? "Lock" : "Unlock";
      const Color cta_col = (ls == LockState::UNLOCKED) ? ctx.col_green : ctx.col_warm_gold;
      render_entry_card(it, ctx, cx, cy_card, w_card, card_h, hit_h,
                        true, title, st_txt, st_col, cta_txt, cta_col,
                        static_cast<uint16_t>(WidgetId::ENTRY_ACTION_BASE + slot),
                        static_cast<int16_t>(global_i));
    } else {
      const GarageState gs = item.garage_state;
      const char *st_txt = (gs == GarageState::CLOSED) ? "Closed"
                         : ((gs == GarageState::OPEN) ? "Open" : kUnknownGlyph);
      const Color st_col = (gs == GarageState::CLOSED) ? ctx.col_green
                         : ((gs == GarageState::OPEN) ? ctx.col_warm_gold : ctx.col_slate);
      const char *cta_txt = (gs == GarageState::OPEN) ? "Close" : "Open";
      const Color cta_col = (gs == GarageState::OPEN) ? ctx.col_green : ctx.col_warm_gold;
      render_entry_card(it, ctx, cx, cy_card, w_card, card_h, hit_h,
                        false, title, st_txt, st_col, cta_txt, cta_col,
                        static_cast<uint16_t>(WidgetId::ENTRY_ACTION_BASE + slot),
                        static_cast<int16_t>(global_i));
    }
  };

  const int max_entry_w = std::min(layout().max_content_w(480), layout().area_card3_w);
  const int pips_inset = (total_pages > 1) ? 24 : 14;
  if (vis_cnt >= 2) {
    const int gap_y = std::clamp(dp_px(8), 5, 12);
    const int card_h = std::clamp((avail_h - (vis_cnt - 1) * gap_y) / vis_cnt, 52, dp_px(84));
    const int stride = card_h + gap_y;
    const int hit_h = std::max(card_h, std::min(min_hit, stride));
    const int block_h = vis_cnt * card_h + (vis_cnt - 1) * gap_y;
    const int y0 = content_top + std::max(0, (avail_h - block_h) / 2);
    const int top_cy = y0 + card_h / 2;
    const int bot_cy = y0 + (vis_cnt - 1) * stride + card_h / 2;
    const int stack_w = std::min({max_entry_w,
                                  ly.band_safe_span(top_cy, card_h, dp_px(pips_inset)),
                                  ly.band_safe_span(bot_cy, card_h, dp_px(pips_inset))});
    for (int s = 0; s < vis_cnt; ++s) {
      draw_item_slot(s, y0 + s * stride + card_h / 2 + bounce_y, stack_w, card_h, hit_h);
    }
  } else {
    const int cy_only = content_top + avail_h / 2 + bounce_y;
    const int card_h = std::clamp((avail_h * 52) / 100, 66, dp_px(104));
    const int hit_h = std::max(card_h, min_hit);
    const int w_only = std::min(max_entry_w, ly.band_safe_span(cy_only, card_h, dp_px(pips_inset)));
    draw_item_slot(0, cy_only, w_only, card_h, hit_h);
  }

  if (total_pages > 1) {
    render_vertical_page_pips(it, page > 0, page + 1 < total_pages,
                              ctx.col_bg, ctx.col_white,
                              has_mode_bar ? ly.mode_bar_zone_top() : (SCREEN_H - dp_px(16)));
  }
}

void render_vacuum_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                       const DeviceRuntimeState &rs,
                       int content_top, int content_bot) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  const auto &hub = home_hub_state();
  if (hub.vacuum_count <= 0) {
    render_page_header(it, cx, "ROBOT VACUUM", ctx.font_small);
    render_empty_state(it, cx, (content_top + content_bot) / 2,
                       "No Robot Vacuum configured", ctx.font_small, ctx.col_slate);
    return;
  }

  const int idx = std::clamp(hub.vacuum_idx, 0, hub.vacuum_count - 1);
  const auto &v = hub.vacuums[idx];
  const int hdr_cy = layout().hdr_y + dp_px(2);
  const int pager_bot = render_hub_selector_pill(
      it, ctx, idx, hub.vacuum_count, v.name,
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
                     : (is_ret ? ctx.theme_secondary
                     : (is_dck ? ctx.col_accent_cyan
                     : (is_err ? ctx.col_red : ctx.col_slate))));
  const bool is_fb = (ctx.now_ms - rs.area.feedback_timer < 1800U && !rs.area.action_feedback.empty());

  const int avail_h = std::max(120, content_bot - top_y);
  const int gap_hd = std::max(8, dp_px(12));
  const int deck_est_h = std::max(dp_px(64), ly.min_hit_px() + 4);
  const int max_hero_h = std::max(48, avail_h - deck_est_h - gap_hd);
  const int hero_h = std::min(std::clamp((avail_h * 52) / 100, 74, dp_px(138)), max_hero_h);
  const int hero_y0 = top_y + std::max(0, (avail_h - (hero_h + gap_hd + deck_est_h)) / 2);

  // D-048: Robot vacuum icon + status text rendered directly over wallpaper with kChromeShadow
  const int icon_cy = hero_y0 + (is_fb ? (hero_h * 25) / 100 : (hero_h * 32) / 100);
  const int st_y = hero_y0 + (is_fb ? (hero_h * 60) / 100 : (hero_h * 72) / 100);
  ui::draw_icon_robot_vacuum(it, cx, icon_cy, ui::hero_icon_r(hero_h), st_col, true);

  const UiFontView st_font = (ly.size_class == SizeClass::Compact) ? ctx.font_btn_bold : ctx.font_date;
  const int st_max_w = std::max(80, ly.band_safe_span(st_y, dp_px(32), dp_px(16)));
  const std::string fit_st = fit_text_to_width_font(std::string(st_lbl), st_max_w, st_font);
  ui::shadow_print(it, cx, st_y, st_font, st_col, TextAlign::CENTER, fit_st.c_str());

  if (is_fb) {
    const UiFontView fb_font = (ly.size_class == SizeClass::Compact) ? ctx.font_micro : ctx.font_small;
    const int fb_y = hero_y0 + (hero_h * 88) / 100;
    const int fb_max_w = std::max(80, ly.band_safe_span(fb_y, dp_px(24), dp_px(16)));
    const std::string fit_fb = fit_text_to_width_font(rs.area.action_feedback, fb_max_w, fb_font);
    ui::shadow_print(it, cx, fb_y, fb_font, ctx.theme_secondary, TextAlign::CENTER, fit_fb.c_str());
  }

  HomeHubActionSpec specs[4]{};
  const uint16_t eff_vcaps = (v.caps != 0U) ? v.caps : kVacuumCapDefault;
  const int act_cnt = resolve_vacuum_actions(vst, eff_vcaps, specs);
  const int deck_top = hero_y0 + hero_h + gap_hd;
  const int deck_bot = std::min(content_bot, deck_top + deck_est_h + dp_px(12));
  HomeHubPillGeom geoms[4]{};
  const int geom_cnt = compute_home_hub_pill_deck(
      act_cnt, deck_top, deck_bot, SCREEN_W, SCREEN_H,
      LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      false, geoms, LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);

  auto color_for_vac_code = [&](int code) -> Color {
    switch (code) {
      case 0: return ctx.col_green;
      case 1:
      case 3: return ctx.col_warm_gold;
      case 2: return ctx.col_accent_cyan;
      case 4:
      case 5:
      default: return ctx.theme_primary;
    }
  };

  int codes[4]{};
  for (int i = 0; i < geom_cnt; ++i) {
    codes[i] = specs[i].code;
    const Color vc = color_for_vac_code(specs[i].code);
    const bool primary_only = (geom_cnt == 1);
    ui::action_pill_centered(
        it, geoms[i].cx, geoms[i].w, geoms[i].cy, geoms[i].h,
        vc, primary_only ? ui::chrome_card_bg_on() : ui::chrome_card_bg_off(),
        specs[i].label, ctx.col_white,
        (primary_only && ly.frame.w_dp >= 360) ? ctx.font_btn_bold : ctx.font_small,
        WidgetId::NONE);
  }
  register_home_hub_pill_deck_hits(frame_hits(), WidgetId::VACUUM_ACTION_BASE, codes, geoms, geom_cnt);
}

}  // namespace

void render_home_hub_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &rs = runtime_state();
  const auto &ac = area_ctx_state();

  int tabs[kMaxHomeHubTabs]{};
  const int tab_count = collect_home_hub_tabs(tabs, ac);
  if (tab_count <= 0) {
    render_page_header(it, ctx.cx, "HOME HUB", ctx.font_small);
    render_empty_state(it, ctx.cx, layout().area_card3_y(1),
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
    const int start_i = max_bar_slots - 1;
    const int over_cnt = std::max(0, tab_count - start_i);
    const int cols = tile_grid_cols_for(SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                        LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
    const int rows = tile_grid_rows_for(SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                        LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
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
    return;
  }

  const bool has_mode_bar = (tab_count > 1);
  const ContentBand cb = layout().content_band(/*has_mode_bar=*/has_mode_bar, /*has_sub_hdr=*/false, /*has_back_btn=*/false);
  const int content_top = cb.top;
  const int content_bot = cb.bot;

  switch (tab) {
    case HomeHubTab::ALARM:
      render_alarm_tab(it, ctx, rs, ac, content_top, content_bot);
      break;
    case HomeHubTab::INTERCOM:
      render_intercom_tab(it, ctx, rs, ac, content_top, content_bot, has_mode_bar);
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
                       : (is_auto ? ctx.theme_secondary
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
  const int hero_h = use_two_rows
      ? std::clamp((avail_h * 44) / 100, 64, dp_px(112))
      : std::clamp((avail_h * 54) / 100, 78, dp_px(138));
  const int deck_est_h = use_two_rows ? dp_px(114) : dp_px(62);
  const int gap_hd = std::max(8, dp_px(12));
  const int group_h = hero_h + gap_hd + deck_est_h;
  const int hero_y0 = content_top + std::max(0, (avail_h - group_h) / 2);
  const int hero_cy = hero_y0 + hero_h / 2;
  const int hero_w = std::min({ly.max_content_w(380), dp_px(360), ly.band_safe_span(hero_cy, hero_h, dp_px(14))});
  const int hero_x0 = cx - hero_w / 2;

  const int min_hit = UiLayout::mm_to_px(7.0f);
  const int btn_r = std::clamp(hero_h / 3, 18, dp_px(26));
  const int btn_hit_r = std::max(btn_r, std::min(min_hit / 2, hero_h / 2));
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
  const UiFontView temp_font = (ly.size_class == SizeClass::Compact || inner_span < dp_px(120)) ? ctx.font_date : ctx.font_chrono_time;
  const int temp_y = hero_cy - std::max(8, hero_h / 7);
  ui::shadow_print(it, cx, temp_y, temp_font, ctx.col_white, TextAlign::CENTER, tgt_buf);

  char sub_buf[48];
  const bool is_fb = (ctx.now_ms - rs.area.feedback_timer < 1800U && !rs.area.action_feedback.empty());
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

  if (sub_buf[0] != '\0') {
    const UiFontView sub_font = (ly.size_class == SizeClass::Compact) ? ctx.font_micro : ctx.font_small;
    const std::string fit_sub = fit_text_to_width_font(std::string(sub_buf), inner_span, sub_font);
    const int sub_y = hero_cy + std::max(14, hero_h / 4);
    ui::shadow_print(it, cx, sub_y, sub_font, is_fb ? ctx.theme_secondary : sub_tint,
                     TextAlign::CENTER, fit_sub.c_str());
  }

  const int mode_top = hero_y0 + hero_h + gap_hd;
  const int mode_bot = std::min(content_bot, mode_top + deck_est_h + dp_px(12));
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

}  // namespace latter_ui
