#include "ui_pages.h"
#include "ui_app_module.h"
#include "ui_control_grid.h"
#include "ui_tile_grid.h"
#include "touch_dispatch_internal.h"
#include "latter_actions.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <span>

namespace latter_ui {
using namespace latter_core;

namespace {

inline constexpr int pager_dir(const HitEvent &ev) noexcept {
  return (ev.part == WidgetPart::Increment ||
          (ev.part != WidgetPart::Decrement && ev.param > 0))
             ? 1
             : -1;
}

inline bool pill_deck_uses_two_rows(int count, int top_y, int bot_y) noexcept {
  if (count > 4) return true;
  if (count < 4) return false;
  const auto &ly = layout();
  const int gap = std::max(6, dp_px(8));
  const int avail_h = std::max(140, bot_y - top_y);
  const int est_safe = ly.band_safe_span(bot_y - avail_h / 4, std::max(38, dp_px(46)), 14);
  return ((est_safe - 3 * gap) / 4) < std::min(ly.min_hit_px(), 72);
}

struct HomeHubTabNav {
  int tabs[kMaxHomeHubTabs]{};
  int tab_count{0};
  int active_slot{-1};
  int max_bar_slots{4};
  bool has_more_overflow{false};
  int bar_slots{0};
  int more_slot{-1};
  int vis_active{0};

  static HomeHubTabNav resolve(const HomeHubState &hub, const PersistedDevicePrefs &prefs) {
    HomeHubTabNav nav{};
    nav.tab_count = collect_home_hub_tabs(nav.tabs, hub);
    for (int i = 0; i < nav.tab_count; ++i) {
      if (nav.tabs[i] == home_hub_tab()) {
        nav.active_slot = i;
        break;
      }
    }
    nav.max_bar_slots = std::clamp(layout().dock_slot_count, 4, kMaxDockSlots);
    const bool use_more = (prefs.nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
    nav.has_more_overflow = use_more && (nav.tab_count > nav.max_bar_slots);
    nav.bar_slots = nav.has_more_overflow ? nav.max_bar_slots : nav.tab_count;
    nav.more_slot = nav.has_more_overflow ? (nav.max_bar_slots - 1) : -1;
    const int slot = std::max(0, nav.active_slot);
    nav.vis_active = (nav.has_more_overflow && slot >= nav.more_slot) ? nav.more_slot : slot;
    return nav;
  }
};

struct HomeHubModeIconCtx {
  const int *tabs{nullptr};
  int count{0};
  int more_slot{-1};
};

struct HomeHubTabMeta {
  int tab_id;
  const char *label;
  const char *mdi_slug;
  const char *mdi_fallback;
};

constexpr HomeHubTabMeta kHomeHubTabMeta[5] = {
    {HomeHubTab::ALARM, "Security", "mdi:shield-home", "mdi:shield-outline"},
    {HomeHubTab::INTERCOM, "Intercom", "mdi:phone-in-talk", "mdi:phone-in-talk"},
    {HomeHubTab::THERMOSTAT, "Thermostat", "mdi:thermostat", "mdi:thermometer"},
    {HomeHubTab::ENTRY, "Entry", "mdi:lock", "mdi:lock"},
    {HomeHubTab::VACUUM, "Vacuum", "mdi:robot-vacuum", "mdi:robot-vacuum"},
};

const HomeHubTabMeta &find_home_hub_tab_meta(int tab_id) noexcept {
  for (const auto &m : kHomeHubTabMeta) {
    if (m.tab_id == tab_id) return m;
  }
  return kHomeHubTabMeta[4];
}

void draw_home_hub_tab_glyph(Rgb565Surface &it, int tab_id,
                             int bx, int by, int ir,
                             UiColor fg_c, bool sh) {
  const auto &m = find_home_hub_tab_meta(tab_id);
  render_mdi_icon(it, m.mdi_slug, bx, by, std::max(16, 2 * ir), fg_c, sh, m.mdi_fallback);
}

const char *home_hub_more_tile_label(int tab_id) noexcept {
  return find_home_hub_tab_meta(tab_id).label;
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

LATTER_NOINLINE void render_home_hub_mode_bar(Rgb565Surface &it, const UiFrameContext &ctx,
                                              const HomeHubTabNav &nav) {
  if (nav.tab_count <= 1) return;
  home_hub_mode_bar_page() = nav.has_more_overflow
                                 ? 0
                                 : get_mode_bar_start_index(nav.tab_count, home_hub_mode_bar_page(), layout().dock_slot_count);
  HomeHubModeIconCtx ic{nav.tabs, nav.tab_count, nav.has_more_overflow ? nav.more_slot : -1};
  ui::mode_bar(it, ctx.cx,
               nav.has_more_overflow ? nav.bar_slots : nav.tab_count,
               nav.has_more_overflow ? nav.vis_active : std::max(0, nav.active_slot),
               home_hub_mode_bar_page(), ctx.theme_primary, ctx.col_white, draw_home_hub_mode_icon, &ic);
}

int render_hub_selector_pill(Rgb565Surface &it, const UiFrameContext &ctx,
                             int active_idx, int item_count,
                             const std::string &item_name, const char *fallback_hdr,
                             int hdr_cy) {
  const int cx = ctx.cx;
  const std::string title = !item_name.empty() ? to_ascii_upper(item_name) : std::string(fallback_hdr);
  if (item_count <= 1) {
    render_page_header(it, cx, title, ctx.font_small);
    return layout().hdr_y + dp_px(22);
  }

  char badge[32];
  std::snprintf(badge, sizeof(badge), "%d / %d", active_idx + 1, item_count);
  const int bot_y = ui::header_pager_bar(
      it, cx, hdr_cy, title, ctx.font_small, ctx.col_white, true,
      WidgetId::PAGER_CHEVRON, WidgetId::PAGER_CHEVRON, -1, 1, true, true, badge);
  return bot_y + dp_px(6);
}

void render_hub_hero_pill_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                              const DeviceRuntimeState &rs,
                              int top_y, int content_bot,
                              const char *hero_mdi, const char *hero_mdi_fallback,
                              const char *status_txt, UiColor status_col,
                              const ui::PillDeckItem *items, int item_cnt) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  const bool is_fb = is_feedback_active(
      ctx.now_ms, rs.area.feedback_timer, kAreaFeedbackDurationMs, rs.area.action_feedback);
  const bool two_rows = pill_deck_uses_two_rows(item_cnt, top_y, content_bot);

  const int avail_h = std::max(120, content_bot - top_y);
  const int icon_r = ui::hero_icon_r(dp_px(two_rows ? 104 : 124));
  const int icon_h = 2 * icon_r;
  const int probe_w = std::max(80, ly.band_safe_span(top_y + avail_h / 3, dp_px(32), dp_px(16)));
  const UiFontView st_font = ui::pick_fitting_font(
      status_txt, probe_w, ctx.font_date, ctx.font_btn_bold, ctx.font_small);
  int st_tw = 0, st_xo = 0, st_bl = 0, st_h = dp_px(26);
  if (st_font != nullptr) st_font->measure(status_txt, &st_tw, &st_xo, &st_bl, &st_h);
  st_h = std::max(dp_px(20), st_h);

  int fb_h = dp_px(18);
  if (is_fb) {
    const UiFontView fb_probe = ui::pick_fitting_font(
        rs.area.action_feedback.c_str(), probe_w, ctx.font_small, ctx.font_micro);
    int fb_tw = 0, fb_xo = 0, fb_bl = 0;
    if (fb_probe != nullptr) {
      fb_probe->measure(rs.area.action_feedback.c_str(), &fb_tw, &fb_xo, &fb_bl, &fb_h);
    }
    fb_h = std::max(dp_px(16), fb_h);
  }

  const int deck_h = two_rows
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
  stack_items[stack_n++] = {
      deck_h, dp_px(two_rows ? kGapSectionDp : kGapActionDp), dp_px(kGapTightDp)};
  const VStackLayout vs = solve_vstack(top_y, content_bot, stack_items, stack_n, true);

  render_mdi_icon(it, hero_mdi, cx, vs.cy[0], std::max(24, 2 * icon_r),
                  status_col, true, hero_mdi_fallback);

  const int st_max_w = std::max(80, ly.band_safe_span(vs.cy[1], st_h + dp_px(8), dp_px(16)));
  const UiFontView eff_st_font = ui::pick_fitting_font(
      status_txt, st_max_w, ctx.font_date, ctx.font_btn_bold, ctx.font_small);
  ui::shadow_print_fit(it, cx, vs.cy[1], eff_st_font, status_col, TextAlign::CENTER, status_txt, st_max_w);

  if (is_fb && fb_idx >= 0) {
    const int fb_max_w = std::max(80, ly.band_safe_span(vs.cy[fb_idx], fb_h + dp_px(6), dp_px(16)));
    const UiFontView eff_fb_font = ui::pick_fitting_font(
        rs.area.action_feedback.c_str(), fb_max_w, ctx.font_small, ctx.font_micro);
    ui::shadow_print_fit(it, cx, vs.cy[fb_idx], eff_fb_font, ctx.col_silver, TextAlign::CENTER,
                         rs.area.action_feedback, fb_max_w);
  }

  const int deck_top = std::min(vs.top[deck_idx], std::max(top_y, content_bot - deck_h));
  const int deck_bot = std::min(content_bot, deck_top + deck_h);
  ui::pill_deck(it, top_y, deck_top, deck_bot, items, item_cnt,
                ctx.font_small, ctx.font_micro,
                ctx.theme_primary, ctx.col_white, ctx.col_red);
}

struct StateBadgeSpec {
  std::string_view state;
  const char *label;
  UiColor UiFrameContext::*col;
  bool pulses;
};

struct StateBadge {
  const char *label;
  UiColor col;
};

// Maps an HA state slug to its badge label/colour; unknown slugs echo the raw state in `fallback_col`.
StateBadge resolve_state_badge(std::span<const StateBadgeSpec> specs, const std::string &state,
                               const UiFrameContext &ctx, bool pulse, UiColor fallback_col) noexcept {
  if (state.empty()) return {kUnknownGlyph, ctx.col_slate};
  for (const StateBadgeSpec &s : specs) {
    if (eq_ascii_ci_sv(state, s.state)) {
      return {s.label, (s.pulses && pulse) ? ctx.col_white : ctx.*s.col};
    }
  }
  return {state.c_str(), fallback_col};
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
        it, ctx, a_idx, alarm_cnt, ap.name, "SECURITY ALARM", ly.hdr_y + dp_px(2));
    content_top = std::max(content_top, pager_bot);
  }

  const auto &alarm_state = ap.state;
  const uint16_t caps = effective_alarm_caps(hub, ap.entity_id);
  const bool pulse = ((ctx.now_ms / 400U) % 2U) != 0U;

  static constexpr StateBadgeSpec kAlarmBadges[] = {
      {"disarmed", "Disarmed", &UiFrameContext::col_green, false},
      {"armed_home", "Armed Home", &UiFrameContext::col_warm_gold, false},
      {"armed_away", "Armed Away", &UiFrameContext::col_red, false},
      {"armed_night", "Armed Night", &UiFrameContext::col_accent_cyan, false},
      {"armed_vacation", "Armed Vacation", &UiFrameContext::theme_primary, false},
      {"arming", "Arming...", &UiFrameContext::col_warm_gold, true},
      {"pending", "Entry Pending", &UiFrameContext::col_warm_gold, true},
      {"triggered", "Triggered!", &UiFrameContext::col_red, true},
  };
  const auto [badge_txt, badge_col] = resolve_state_badge(kAlarmBadges, alarm_state, ctx, pulse, ctx.col_silver);

  HomeHubActionSpec specs[4]{};
  const int act_cnt = resolve_alarm_actions(alarm_state, caps, specs);
  const bool two_rows = pill_deck_uses_two_rows(act_cnt, content_top, content_bot);
  const int gap = std::max(6, dp_px(8));
  const int est_row_w = std::min(dp_px(344), ly.band_safe_span(content_bot - dp_px(32), dp_px(44), 12));
  const bool use_short = (!two_rows && act_cnt >= 3 &&
                          ((est_row_w - (act_cnt - 1) * gap) / act_cnt) < dp_px(92));
  ui::PillDeckItem items[4]{};
  for (int i = 0; i < act_cnt; ++i) {
    items[i] = {
        use_short ? specs[i].short_label : specs[i].label,
        static_cast<int16_t>(specs[i].code),
        true,
        false,
        nullptr,
    };
  }
  const bool is_disarmed = eq_ascii_ci_sv(alarm_state, "disarmed");
  render_hub_hero_pill_tab(
      it, ctx, rs, content_top, content_bot,
      is_disarmed ? "mdi:shield-off-outline" : "mdi:shield-home", "mdi:shield-outline",
      badge_txt, badge_col, items, act_cnt);
}

LATTER_NOINLINE void render_intercom_tab(Rgb565Surface &it, const UiFrameContext &ctx,
                         const DeviceRuntimeState &rs, const HomeHubState &hub,
                         int content_top, int content_bot, bool /*has_mode_bar*/) {
  const auto &ly = layout();
  const int cx = ctx.cx;
  const bool dictating = broadcast_dictation_active(rs);
  const bool show_fb = dictating ||
                       is_feedback_active(ctx.now_ms, rs.intercom.broadcast_feedback_ms,
                                          kBroadcastFeedbackDurationMs, rs.intercom.broadcast_feedback);
  const auto &peers = intercom_peers_state().peers;
  const bool has_peers = !peers.empty();
  const bool is_broadcast = (rs.intercom.subtab != 0) || dictating || !has_peers;

  const int peer_cnt = static_cast<int>(peers.size());
  const auto &phrases = hub.broadcast_phrase_list;
  const int phrase_cnt = static_cast<int>(phrases.size());
  const int active_per_pg = is_broadcast
                                ? intercom_broadcast_grid_per_page(has_peers)
                                : intercom_call_grid_per_page();
  const int active_cnt = is_broadcast ? phrase_cnt : peer_cnt;
  const int total_pages = std::max(1, (active_cnt + active_per_pg - 1) / active_per_pg);
  int cur_pg = is_broadcast ? home_hub_broadcast_page() : runtime_state().intercom.peer_page;
  cur_pg = std::clamp(cur_pg, 0, total_pages - 1);
  if (is_broadcast) {
    home_hub_broadcast_page() = cur_pg;
  } else {
    runtime_state().intercom.peer_page = cur_pg;
  }

  std::string hdr_txt = has_peers ? "INTERCOM" : "BROADCAST";
  if (show_fb && !rs.intercom.broadcast_feedback.empty()) {
    hdr_txt = fit_text_to_width_font(
        rs.intercom.broadcast_feedback, safe_span(ly.hdr_y, 16), ctx.font_small);
  }
  const int hdr_grid_top = ui::render_control_grid_header(
      it, ctx, hdr_txt.c_str(), cur_pg, total_pages, /*show_pips=*/false);

  const int row_tier_hit_h = std::min(ly.min_row_hit_px(), ly.slot5_h);
  const int chrome_gap = (ly.frame.h_dp < 420) ? 2 : std::max(4, dp_px(6));
  int grid_top = std::max(content_top, hdr_grid_top);
  if (has_peers) {
    const int seg_h = home_hub_intercom_seg_h();
    const int seg_hit_h = std::max(seg_h, row_tier_hit_h);
    const int seg_cy = grid_top + seg_hit_h / 2;
    const int seg_w = std::min({ly.list_card_w, ly.band_safe_span(seg_cy, seg_hit_h, dp_px(16)), dp_px(280)});
    ui::segmented_toggle(it, cx, seg_cy, seg_w, seg_h,
                         "Call", "Broadcast", is_broadcast,
                         ctx.font_small, ctx.theme_primary, ctx.col_white, ctx.col_slate,
                         WidgetId::HUB_INTERCOM_TAB_CALL, WidgetId::HUB_INTERCOM_TAB_BROADCAST,
                         /*row_hit_tier=*/true);
    grid_top = seg_cy + seg_hit_h / 2 + chrome_gap;
  }

  ui::ControlTileItem *tiles = ui::control_tile_scratch();
  const int base_idx = cur_pg * active_per_pg;
  int vis_cnt = 0;
  int grid_bot = content_bot;
  int speak_h = 0, speak_hit_h = 0, speak_cy = 0, speak_w = 0;

  if (!is_broadcast) {
    if (peer_cnt <= 0) runtime_state().intercom.peer_page = 0;
    vis_cnt = (peer_cnt > 0) ? std::min({active_per_pg, peer_cnt - base_idx, kMaxIntercomRowHitSlots}) : 0;
    for (int slot = 0; slot < vis_cnt; ++slot) {
      const int g_idx = base_idx + slot;
      const auto &p = peers[static_cast<size_t>(g_idx)];
      const bool ready = p.is_callable();
      const bool busy = (!ready && p.status == 'b');
      const bool dnd = (!ready && p.status == 'd');
      ui::ControlTileItem &t = tiles[slot];
      t = ui::ControlTileItem{};
      t.title = p.name.empty() ? p.id.c_str() : p.name.c_str();
      if (!ready) t.subtitle = busy ? "Busy" : (dnd ? "DND" : "Offline");
      else if (p.is_area()) t.subtitle = "Area";
      else if (!p.area.empty()) t.subtitle = p.area.c_str();
      t.medallion_lit = ready || busy;
      t.accent_c = ready ? ctx.theme_primary : (busy ? ctx.col_warm_gold : ui::chrome_card_brd_off());
      t.title_c = ready ? ctx.col_white : ctx.col_slate;
      t.subtitle_c = busy ? ctx.col_warm_gold : (ready || dnd ? ctx.col_slate : ctx.col_gray);
      t.mdi_icon = p.is_area() ? "mdi:home-group" : (ready ? "mdi:phone" : "mdi:phone-off");
      t.mdi_fallback = "mdi:phone";
      t.param = static_cast<int16_t>(g_idx);
    }
  } else {
    speak_h = action_pill_std_h(kUiScaleMilli);
    speak_hit_h = (has_peers && LATTER_ROUND_DISPLAY && SCREEN_H < 400)
                      ? std::max(speak_h, row_tier_hit_h)
                      : std::max(speak_h, ly.min_hit_px());
    speak_cy = content_bot - speak_h / 2 - std::max(2, dp_px(4));
    grid_bot = speak_cy - speak_hit_h / 2 - chrome_gap;
    speak_w = std::min(action_pill_std_w(kUiScaleMilli), ly.band_safe_span(speak_cy, speak_h, dp_px(14)));
    if (phrase_cnt <= 0) home_hub_broadcast_page() = 0;
    vis_cnt = (phrase_cnt > 0) ? std::min({active_per_pg, phrase_cnt - base_idx, kMaxIntercomRowHitSlots}) : 0;
    for (int slot = 0; slot < vis_cnt; ++slot) {
      const int g_idx = base_idx + slot;
      ui::ControlTileItem &t = tiles[slot];
      t = ui::ControlTileItem{};
      t.title = phrases[static_cast<size_t>(g_idx)].c_str();
      t.medallion_lit = true;
      t.accent_c = ctx.theme_primary;
      t.title_c = ctx.col_white;
      t.subtitle_c = ctx.col_slate;
      t.mdi_icon = "mdi:bullhorn";
      t.mdi_fallback = "mdi:bullhorn";
      t.param = static_cast<int16_t>(g_idx);
    }
  }

  ui::ControlTileGridSpec gspec{};
  gspec.page_id = PageId::HOME_HUB;
  gspec.cur_page = cur_pg;
  gspec.total_pages = total_pages;
  gspec.grid_top = grid_top;
  gspec.grid_bot = grid_bot;
  gspec.max_rows_override = is_broadcast ? intercom_broadcast_grid_rows(has_peers) : intercom_call_grid_rows();
  gspec.items = tiles;
  gspec.item_count = vis_cnt;
  gspec.empty_message = is_broadcast ? "No Quick Phrases configured" : "No Devices available to call";
  ui::render_control_tile_grid(it, ctx, gspec);

  if (is_broadcast) {
    ui::action_pill_centered(
        it, cx, speak_w, speak_cy, speak_h,
        dictating ? ctx.col_red : ctx.theme_primary,
        dictating ? ui::chrome_danger_bg() : ui::chrome_card_bg_off(),
        dictating ? (rs.voice.vad_active ? "Listening..." : "Cancel") : "Speak",
        ctx.col_white, ctx.font_small, WidgetId::INTERCOM_SPEAK_BTN,
        kHitTap, 0, speak_hit_h,
        dictating ? "mdi:microphone-off" : "mdi:microphone");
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
  const int pager_bot = render_hub_selector_pill(
      it, ctx, idx, th_cnt, z.name, "THERMOSTAT", layout().hdr_y + dp_px(2));
  render_climate_controls_deck(it, ctx, rs, z, std::max(content_top, pager_bot), content_bot);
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

  const bool is_fb = is_feedback_active(
      ctx.now_ms, rs.area.feedback_timer, kAreaFeedbackDurationMs, rs.area.action_feedback);
  const std::string hdr_txt = is_fb
      ? fit_text_to_width_font(rs.area.action_feedback, safe_span(ly.hdr_y, 16), ctx.font_small)
      : std::string("ENTRY");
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
  for (int slot = 0; slot < vis_cnt && slot < 9; ++slot) {
    const int global_i = start_i + slot;
    const auto &item = hub.entries[static_cast<size_t>(global_i)];
    ui::ControlTileItem &t = tiles[slot];
    t = ui::ControlTileItem{};
    t.title = !item.name.empty() ? item.name.c_str() : (item.is_lock ? "Door Lock" : "Garage Door");
    t.title_c = ctx.col_white;
    t.param = static_cast<int16_t>(global_i);
    const bool secure = item.is_lock ? (item.lock_state == LockState::LOCKED)
                                     : (item.garage_state == GarageState::CLOSED);
    const bool is_open = item.is_lock ? (item.lock_state == LockState::UNLOCKED)
                                      : (item.garage_state == GarageState::OPEN);
    const Color open_c = item.is_lock ? ctx.col_red : ctx.col_warm_gold;
    const char *closed_icon = item.is_lock ? "mdi:lock" : "mdi:garage";
    const char *open_icon = item.is_lock ? "mdi:lock-open-variant-outline" : "mdi:garage-open";
    const char *secure_lbl = item.is_lock ? "Locked" : "Closed";
    const char *open_lbl = item.is_lock ? "Unlocked" : "Open";
    t.mdi_icon = is_open ? open_icon : closed_icon;
    t.mdi_fallback = closed_icon;
    t.subtitle = secure ? secure_lbl : (is_open ? open_lbl : kUnknownGlyph);
    t.active = is_open;
    t.medallion_lit = secure || is_open;
    t.accent_c = is_open ? open_c : (secure ? ctx.col_green : ui::chrome_card_brd_off());
    t.subtitle_c = secure ? ctx.col_green : (is_open ? open_c : ctx.col_slate);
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
  const int pager_bot = render_hub_selector_pill(
      it, ctx, idx, vac_cnt, v.name, "ROBOT VACUUM", layout().hdr_y + dp_px(2));
  const int top_y = std::max(content_top, pager_bot);

  const std::string &vst = v.state;
  static constexpr StateBadgeSpec kVacuumStates[] = {
      {"cleaning", "Cleaning", &UiFrameContext::col_green, false},
      {"paused", "Paused", &UiFrameContext::col_warm_gold, false},
      {"idle", "Idle", &UiFrameContext::col_warm_gold, false},
      {"returning", "Returning", &UiFrameContext::col_silver, false},
      {"docked", "Docked", &UiFrameContext::col_accent_cyan, false},
      {"error", "Error", &UiFrameContext::col_red, false},
  };
  const auto [st_lbl, st_col] = resolve_state_badge(kVacuumStates, vst, ctx, false, ctx.col_slate);

  HomeHubActionSpec specs[4]{};
  const uint16_t eff_vcaps = (v.caps != 0U) ? v.caps : kVacuumCapDefault;
  const int act_cnt = resolve_vacuum_actions(vst, eff_vcaps, specs);
  ui::PillDeckItem items[4]{};
  for (int i = 0; i < act_cnt; ++i) {
    items[i] = {specs[i].label, static_cast<int16_t>(specs[i].code), true, false, nullptr};
  }
  render_hub_hero_pill_tab(
      it, ctx, rs, top_y, content_bot,
      "mdi:robot-vacuum", "mdi:robot-vacuum", st_lbl, st_col, items, act_cnt);
}

LATTER_NOINLINE void render_home_hub_more_subpage(
    Rgb565Surface &it, const UiFrameContext &ctx,
    const HomeHubTabNav &nav, int tab) {
  const int over_cnt = std::max(0, nav.tab_count - nav.more_slot);
  const int cols = effective_tile_grid_cols();
  const int per_pg = std::max(1, cols * effective_tile_grid_rows());
  ui::TileGridEntry entries[kMaxHomeHubTabs]{};
  int entry_cnt = 0;
  for (int k = 0; k < over_cnt && entry_cnt < kMaxHomeHubTabs; ++k) {
    const int t_id = nav.tabs[nav.more_slot + k];
    const bool is_act = (t_id == tab);
    const int local = k % per_pg;
    ui::TileGridEntry &e = entries[entry_cnt++];
    e.label = home_hub_more_tile_label(t_id);
    e.active = is_act;
    e.has_accent = is_act;
    e.accent_c = ctx.theme_primary;
    e.text_c = is_act ? ctx.theme_primary : ctx.col_white;
    e.draw_icon_fn = draw_home_hub_more_tile_icon;
    e.icon_ctx = reinterpret_cast<void *>(static_cast<intptr_t>(t_id));
    e.widget_param = static_cast<int16_t>(t_id);
    e.col = static_cast<int8_t>(local % cols);
    e.row = static_cast<int8_t>(local / cols);
  }
  ui::TileGridPageSpec spec{};
  spec.page_id = PageId::HOME_HUB;
  spec.cur_page = 0;
  spec.total_pages = 1;
  spec.page_title_upper = "MORE CONTROLS";
  spec.empty_message = "No extra controls";
  spec.has_back_btn = true;
  spec.entries = entries;
  spec.entry_count = entry_cnt;
  ui::render_tile_grid_page(it, ctx, spec);
}

}  // namespace

void render_home_hub_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &rs = runtime_state();
  const auto &hub = home_hub_state();

  HomeHubTabNav nav = HomeHubTabNav::resolve(hub, ctx.prefs());
  if (nav.tab_count <= 0) {
    render_page_header(it, ctx.cx, "HOME HUB", ctx.font_small);
    render_empty_state(it, ctx.cx, layout().slot5_cy,
                       "No Home Controls configured", ctx.font_small, ctx.col_slate);
    return;
  }

  if (nav.active_slot < 0) {
    home_hub_tab() = nav.tabs[0];
    nav.active_slot = 0;
    nav.vis_active = 0;
  }
  const int tab = nav.tabs[nav.active_slot];

  if (!nav.has_more_overflow && home_hub_state().more_open) {
    home_hub_state().more_open = false;
  }
  if (nav.has_more_overflow && home_hub_state().more_open) {
    render_home_hub_more_subpage(it, ctx, nav, tab);
    return;
  }

  const bool has_mode_bar = (nav.tab_count > 1);
  const ContentBand cb = layout().content_band(/*has_mode_bar=*/has_mode_bar, /*has_sub_hdr=*/false, /*has_back_btn=*/false);

  switch (tab) {
    case HomeHubTab::ALARM:
      render_alarm_tab(it, ctx, rs, hub, cb.top, cb.bot);
      break;
    case HomeHubTab::INTERCOM:
      render_intercom_tab(it, ctx, rs, hub, cb.top, cb.bot, has_mode_bar);
      break;
    case HomeHubTab::THERMOSTAT:
      render_thermostat_tab(it, ctx, rs, cb.top, cb.bot);
      break;
    case HomeHubTab::ENTRY:
      render_entry_tab(it, ctx, rs, cb.top, cb.bot, has_mode_bar);
      break;
    case HomeHubTab::VACUUM:
    default:
      render_vacuum_tab(it, ctx, rs, cb.top, cb.bot);
      break;
  }

  render_home_hub_mode_bar(it, ctx, nav);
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
  const bool is_auto = eq_ascii_ci_sv(m, "auto") || eq_ascii_ci_sv(m, "heat_cool");
  const bool show_setpoint_btns = thermostat_shows_setpoint_buttons(m, eff_caps);

  static constexpr StateBadgeSpec kClimateModes[] = {
      {"heat", "Heating", &UiFrameContext::col_orange, false},
      {"cool", "Cooling", &UiFrameContext::col_accent_cyan, false},
      {"auto", "Auto", &UiFrameContext::col_silver, false},
      {"heat_cool", "Auto", &UiFrameContext::col_silver, false},
      {"fan_only", "Fan", &UiFrameContext::theme_primary, false},
      {"dry", "Dry", &UiFrameContext::col_warm_gold, false},
      {"off", "Off", &UiFrameContext::col_slate, false},
  };
  const auto [mode_lbl, sub_tint] = resolve_state_badge(kClimateModes, m, ctx, false, ctx.col_slate);

  ThermostatModeSpec mode_specs[6]{};
  const int mode_cnt = resolve_thermostat_modes(m, eff_caps, mode_specs);
  const bool use_two_rows = pill_deck_uses_two_rows(mode_cnt, content_top, content_bot);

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
  const int minus_cx = hero_x0 + btn_r + std::max(8, dp_px(12));
  const int plus_cx = hero_x0 + hero_w - btn_r - std::max(8, dp_px(12));

  // D-048: Glass reserved strictly for interactive -/+ circles and HVAC mode pills;
  // temperature and current-reading text render directly over wallpaper with kChromeShadow.
  if (show_setpoint_btns) {
    ui::stepper_pair(it, minus_cx, plus_cx, hero_cy, btn_r,
                     ui::chrome_card_bg_off(), ui::chrome_card_brd_on(),
                     ctx.col_white, ctx.col_white,
                     "mdi:minus", "mdi:plus", WidgetId::STEPPER_PAIR,
                     true, true, 0);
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

  ui::PillDeckItem pill_items[6]{};
  for (int i = 0; i < mode_cnt; ++i) {
    pill_items[i] = {
        mode_specs[i].label,
        static_cast<int16_t>(mode_specs[i].code),
        mode_specs[i].active,
        false,
        nullptr,
    };
  }
  const Color active_mc = is_auto ? ctx.col_green : sub_tint;
  const int mode_top = std::min(vs.top[1], std::max(content_top, content_bot - deck_h));
  const int mode_bot = std::min(content_bot, mode_top + deck_h);
  ui::pill_deck(it, content_top, mode_top, mode_bot, pill_items, mode_cnt,
                ctx.font_small, ctx.font_micro, active_mc, ctx.col_white, ctx.col_red);
}

namespace touch_detail {

void enter_home_hub_tab(int target_tab, DeviceRuntimeState &rs,
                        const UiTouchRuntime &rt, uint32_t now_ms,
                        bool already_left) {
  const bool was_hub = !already_left && (rs.nav.gui_page == PageId::HOME_HUB);
  if (!already_left) {
    leave_active_app(rs, rt, now_ms, PageId::HOME_HUB);
    rs.nav.gui_page = PageId::HOME_HUB;
    rs.nav.home_subpage = 0;
    rs.nav.tools_subpage = 0;
  }
  home_hub_state().more_open = false;
  if (!was_hub || target_tab == HomeHubTab::INTERCOM) {
    home_hub_broadcast_page() = 0;
  }
  if (!was_hub) {
    sync_home_hub_for_active_area(area_ctx_state().area_id, home_hub_state());
  }

  int hh_tabs[kMaxHomeHubTabs]{};
  const int hh_cnt = collect_home_hub_tabs(hh_tabs);
  int slot = -1;
  if (target_tab >= 0) {
    for (int i = 0; i < hh_cnt; ++i) {
      if (hh_tabs[i] == target_tab) { slot = i; break; }
    }
  }
  if (slot >= 0) {
    home_hub_tab() = target_tab;
    sync_mode_bar_window(home_hub_mode_bar_page(), slot, hh_cnt, layout().dock_slot_count);
  } else if (hh_cnt > 0) {
    slot = 0;
    for (int i = 0; i < hh_cnt; ++i) {
      if (hh_tabs[i] == home_hub_tab()) { slot = i; break; }
    }
    home_hub_tab() = hh_tabs[slot];
    sync_mode_bar_window(home_hub_mode_bar_page(), slot, hh_cnt, layout().dock_slot_count);
  } else {
    home_hub_mode_bar_page() = 0;
    home_hub_tab() = (target_tab >= 0) ? target_tab : HomeHubTab::ALARM;
  }
  if (!was_hub) {
    snap_mode_bar_entry(home_hub_mode_bar_page(), std::max(0, slot));
  }
}

}  // namespace touch_detail

namespace {

class HomeHubAppModule final : public IApp {
 public:
  bool has_mode_bar() const noexcept override { return true; }
  bool uses_wallpaper_backdrop() const noexcept override { return true; }
  void on_enter(uint32_t now_ms) noexcept override {
    touch_detail::enter_home_hub_tab(
        -1, runtime_state(), touch_engine().runtime(), now_ms, /*already_left=*/true);
  }
  void on_exit(uint32_t now_ms) noexcept override {
    auto &rs = runtime_state();
    touch_detail::stop_broadcast_dictation_if_active(rs, touch_engine().runtime(), now_ms);
    home_hub_state().more_open = false;
  }
  uint32_t state_rev(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const auto &prefs = ctx.prefs();
    const auto &hh = home_hub_state();
    Fnv1a32 h;
    h.add_u32(hh.catalog_rev ^ hh.live_rev);
    h.add_u32(static_cast<uint32_t>(effective_alarm_caps(hh)));
    h.add_i32(hh.alarm_idx + 1);
    h.add_i32(hh.thermostat_idx + 1);
    h.add_i32(hh.entry_page + 1);
    h.add_i32(hh.broadcast_page + 1);
    h.add_i32(rs.intercom.subtab + 1);
    h.add_i32(rs.intercom.peer_page + 1);
    h.add_u32(intercom_peers_state().state_rev + 1U);
    h.add_u32(intercom_call_state().state_rev + 1U);
    h.add_i32(hh.vacuum_idx + 1);
    h.add_u32(hh.local_mutation_seq);
    const uint32_t flags =
        (rs.intercom.cam_call_active ? 1U : 0U) |
        (rs.intercom.cam_listen_active ? 2U : 0U) |
        (is_feedback_active(ctx.now_ms, rs.intercom.cam_status_ms, 3200U,
                            rs.intercom.cam_intercom_status)
             ? 16U
             : 0U) |
        (rs.voice.vad_active ? 256U : 0U) |
        (rs.intercom.broadcast_dictation_active ? (1U << 17) : 0U) |
        (hh.more_open ? (1U << 20) : 0U) |
        (static_cast<uint32_t>(prefs.nav_bar_overflow & 1U) << 21);
    h.add_u32(flags);
    return h.finish_non_zero();
  }
  void render(Rgb565Surface &it, const UiFrameContext &ctx) override {
    render_home_hub_page(it, ctx);
  }
  bool on_swipe(const SwipeEvent &ev) override {
    auto &rs = runtime_state();
    auto &hub = home_hub_state();
    if (hub.more_open || ev.rt == nullptr || ev.h_dir == 0) return false;

    const HomeHubTabNav nav = HomeHubTabNav::resolve(hub, persisted_prefs());
    const bool hh_has_bar = (nav.tab_count > 1);
    const int swipe_bot_y = hh_has_bar ? layout().mode_bar_zone_top() : SCREEN_H;
    auto commit_fn = [&]() { touch_detail::commit_swipe_gesture(ev.now_ms); };
    if (hh_has_bar && !nav.has_more_overflow &&
        touch_detail::handle_mode_bar_scroll_swipe(ev.h_dir, ev.start_y, nav.tab_count,
                                                   &home_hub_mode_bar_page(), *ev.rt, commit_fn)) {
      return true;
    }
    if (ev.start_y >= swipe_bot_y) return false;

    if (home_hub_tab() == HomeHubTab::INTERCOM && !broadcast_dictation_active(rs)) {
      const bool has_peers = !intercom_peers_state().peers.empty();
      bool changed = false;
      if (has_peers && rs.intercom.subtab == 0) {
        const int peer_cnt = static_cast<int>(intercom_peers_state().peers.size());
        const int per_pg = intercom_call_grid_per_page();
        const int tot_pg = std::max(1, (peer_cnt + per_pg - 1) / per_pg);
        rs.intercom.peer_page = touch_detail::step_h_pager_swipe(
            rs.intercom.peer_page, 0, tot_pg - 1, ev.h_dir, false, PageId::HOME_HUB, ev.now_ms, changed);
      } else {
        const int total_cnt = hub.broadcast_phrase_count();
        const int per_pg = intercom_broadcast_grid_per_page(has_peers);
        const int tot_pg = std::max(1, (total_cnt + per_pg - 1) / per_pg);
        home_hub_broadcast_page() = touch_detail::step_h_pager_swipe(
            home_hub_broadcast_page(), 0, tot_pg - 1, ev.h_dir, false, PageId::HOME_HUB, ev.now_ms, changed);
      }
      if (changed) mark_dirty_full();
      ev.rt->schedule_disp();
      return true;
    }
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

    auto step_cyclic = [&](int &idx_ref, int count) {
      if (count <= 1) return false;
      touch_detail::commit_swipe_gesture(ev.now_ms);
      idx_ref = step_wrap(std::clamp(idx_ref, 0, count - 1), ev.h_dir, count);
      mark_dirty_full();
      ev.rt->schedule_disp();
      return true;
    };
    if (home_hub_tab() == HomeHubTab::ALARM) return step_cyclic(hub.alarm_idx, hub.alarm_count());
    if (home_hub_tab() == HomeHubTab::THERMOSTAT) return step_cyclic(hub.thermostat_idx, hub.thermostat_count());
    if (home_hub_tab() == HomeHubTab::VACUUM) return step_cyclic(hub.vacuum_idx, hub.vacuum_count());
    return false;
  }
  void touch_context_bits(const DeviceRuntimeState &rs, int &out_sub, int &out_drill) const noexcept override {
    out_sub = home_hub_tab();
    const int ic_pg = (rs.intercom.subtab == 0) ? rs.intercom.peer_page
                                                : home_hub_state().broadcast_page;
    out_drill = (home_hub_state().more_open ? 1 : 0) |
                ((rs.intercom.subtab & 1) << 1) |
                (rs.intercom.broadcast_dictation_active ? 4 : 0) |
                (((out_sub == HomeHubTab::INTERCOM ? ic_pg
                                                   : home_hub_state().entry_page) & 0x0F) << 3);
  }
  bool live_sec_active(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const auto &hub = home_hub_state();
    const auto *active_al = hub.active_alarm();
    const std::string_view hub_al_state =
        (active_al != nullptr) ? std::string_view(active_al->state) : std::string_view{};
    if (home_hub_tab() == HomeHubTab::ALARM &&
        (hub_al_state == "arming" || hub_al_state == "pending" || hub_al_state == "triggered")) {
      return true;
    }
    return home_hub_tab() == HomeHubTab::INTERCOM && rs.intercom.broadcast_dictation_active;
  }
  HitOutcome on_touch_down(const HitEvent &ev) override {
    if (ev.engine == nullptr) return HitOutcome::Ignored;
    if (home_hub_state().more_open && ev.widget_id == WidgetId::BACK_BUTTON) {
      if (!ev.allow()) return HitOutcome::NoRedraw;
      home_hub_state().more_open = false;
      return HitOutcome::DirtyFull;
    }
    return HitOutcome::Ignored;
  }

  HitOutcome on_hit(const HitEvent &ev) override {
    if (ev.engine == nullptr) return HitOutcome::Ignored;
    auto &rs = runtime_state();
    auto &hub = home_hub_state();
    const auto &rt = ev.engine->runtime();
    const uint16_t wid = ev.widget_id;
    static constexpr const char *kClimModes[6] = {"heat", "cool", "heat_cool", "off", "fan_only", "dry"};
    static constexpr const char *kClimLabels[6] = {"Heat", "Cool", "Auto", "Off", "Fan", "Dry"};

    if (hub.more_open) {
      if (wid == WidgetId::TILE_GRID_CARD) {
        const int target_tab = (ev.hit != nullptr) ? static_cast<int>(ev.param) : -1;
        if (target_tab >= 0) {
          touch_detail::enter_home_hub_tab(target_tab, rs, rt, ev.now_ms);
          return HitOutcome::DirtyFull;
        }
        return HitOutcome::NoRedraw;
      }
      return HitOutcome::Ignored;
    }

    const HomeHubTabNav nav = HomeHubTabNav::resolve(hub, persisted_prefs());
    if (nav.tab_count <= 0) return HitOutcome::Ignored;

    if (nav.tab_count > 1) {
      const int eff_cur_slot =
          (nav.has_more_overflow && nav.active_slot >= nav.more_slot) ? -1 : nav.vis_active;
      const HitOutcome mb = touch_detail::handle_mode_bar_tap(
          ev, nav.bar_slots, eff_cur_slot,
          nav.has_more_overflow ? nullptr : &home_hub_mode_bar_page(),
          [&](int slot) {
            if (nav.has_more_overflow && slot == nav.more_slot) {
              hub.more_open = true;
            } else if (slot >= 0 && slot < nav.tab_count) {
              touch_detail::enter_home_hub_tab(nav.tabs[slot], rs, rt, ev.now_ms);
            }
          });
      if (mb != HitOutcome::Ignored) return mb;
    }

    auto step_cyclic_chevron = [&](int &idx_ref, int count) -> HitOutcome {
      idx_ref = std::clamp(idx_ref, 0, count - 1);
      if (count > 1) {
        idx_ref = step_wrap(idx_ref, pager_dir(ev), count);
        ++hub.local_mutation_seq;
        return HitOutcome::DirtyFull;
      }
      return HitOutcome::NoRedraw;
    };

    if (home_hub_tab() == HomeHubTab::ALARM && !hub.alarms.empty()) {
      const int alarm_cnt = hub.alarm_count();
      hub.alarm_idx = std::clamp(hub.alarm_idx, 0, alarm_cnt - 1);
      if (wid == WidgetId::PAGER_CHEVRON) return step_cyclic_chevron(hub.alarm_idx, alarm_cnt);
      if (wid == WidgetId::PILL_DECK_BTN) {
        static constexpr const char *kAlarmActs[5] = {
            "disarm", "arm_home", "arm_away", "arm_night", "arm_vacation"};
        static constexpr const char *kAlarmFb[5] = {
            "Disarming System...", "Arming Home...", "Arming Away...", "Arming Night...", "Arming Vacation..."};
        const int mode_i = static_cast<int>(ev.param);
        if (mode_i >= 0 && mode_i < 5) {
          ev.engine->gate_or_dispatch_alarm_action(kAlarmActs[mode_i], ev.now_ms, kAlarmFb[mode_i]);
          return HitOutcome::NoRedraw;
        }
      }
      return HitOutcome::Ignored;
    }

    if (home_hub_tab() == HomeHubTab::INTERCOM) {
      if (wid == WidgetId::HUB_INTERCOM_TAB_CALL) {
        touch_detail::stop_broadcast_dictation_if_active(rs, rt, ev.now_ms);
        rs.intercom.subtab = 0;
        return HitOutcome::DirtyFull;
      }
      if (wid == WidgetId::HUB_INTERCOM_TAB_BROADCAST) {
        rs.intercom.subtab = 1;
        return HitOutcome::DirtyFull;
      }
      if (wid == WidgetId::INTERCOM_SPEAK_BTN) {
        if (broadcast_dictation_active(rs)) {
          touch_detail::stop_broadcast_dictation_if_active(rs, rt, ev.now_ms, "Cancelled");
        } else {
          start_broadcast_dictation(ev.now_ms, rs);
          latter_runtime().start_dictation(DictationTarget::Broadcast);
        }
        return HitOutcome::DirtyFull;
      }
      const bool has_peers = !intercom_peers_state().peers.empty();
      const bool is_broadcast = (rs.intercom.subtab != 0) || broadcast_dictation_active(rs) || !has_peers;
      if (wid == WidgetId::PAGER_CHEVRON && !broadcast_dictation_active(rs)) {
        const int delta = pager_dir(ev);
        if (!is_broadcast) {
          const int peer_cnt = static_cast<int>(intercom_peers_state().peers.size());
          const int max_pg = std::max(0, (peer_cnt - 1) / intercom_call_grid_per_page());
          rs.intercom.peer_page = std::clamp(rs.intercom.peer_page + delta, 0, max_pg);
        } else {
          const int total_cnt = hub.broadcast_phrase_count();
          const int max_pg = std::max(0, (total_cnt - 1) / intercom_broadcast_grid_per_page(has_peers));
          home_hub_broadcast_page() = std::clamp(home_hub_broadcast_page() + delta, 0, max_pg);
        }
        return HitOutcome::DirtyFull;
      }
      if (wid == WidgetId::CONTROL_TILE) {
        const int idx = (ev.hit != nullptr) ? static_cast<int>(ev.param) : -1;
        if (!is_broadcast) {
          const auto &peers = intercom_peers_state().peers;
          if (idx >= 0 && idx < static_cast<int>(peers.size())) {
            const auto &p = peers[static_cast<size_t>(idx)];
            if (p.is_callable()) {
              latter_runtime().intercom_op(
                  p.is_area() ? latter_core::IntercomRuntimeOp::CallArea
                              : latter_core::IntercomRuntimeOp::CallDevice,
                  p.id, false, ev.now_ms);
            } else {
              rs.intercom.broadcast_feedback =
                  (p.status == 'b') ? "Device Busy" : ((p.status == 'd') ? "Do Not Disturb" : "Device Offline");
              rs.intercom.broadcast_feedback_ms = ev.now_ms;
            }
            return HitOutcome::DirtyFull;
          }
          return HitOutcome::NoRedraw;
        }
        touch_detail::stop_broadcast_dictation_if_active(rs, rt, ev.now_ms);
        const auto &phrases = hub.broadcast_phrase_list;
        if (idx >= 0 && idx < static_cast<int>(phrases.size())) {
          const std::string &phrase = phrases[static_cast<size_t>(idx)];
          rs.intercom.broadcast_message = phrase;
          rs.intercom.broadcast_feedback = std::string("Sent: ") + phrase;
          rs.intercom.broadcast_feedback_ms = ev.now_ms;
          latter_core::emit_intercom_broadcast(rs.intercom.broadcast_message);
          return HitOutcome::Schedule;
        }
        return HitOutcome::NoRedraw;
      }
      return HitOutcome::Ignored;
    }

    if (home_hub_tab() == HomeHubTab::THERMOSTAT && !hub.thermostats.empty()) {
      const int th_cnt = hub.thermostat_count();
      int &z_idx = hub.thermostat_idx;
      z_idx = std::clamp(z_idx, 0, th_cnt - 1);
      if (wid == WidgetId::PAGER_CHEVRON) return step_cyclic_chevron(z_idx, th_cnt);
      auto &z = hub.thermostats[static_cast<size_t>(z_idx)];
      auto dispatch_thermostat = [&](std::string action, std::string fb, HitOutcome out) -> HitOutcome {
        hub.note_local_edit(z.entity_id, ev.now_ms);
        rs.area.target_entity_id = z.entity_id;
        rs.area.target_action = std::move(action);
        rs.area.target_level = z.target_temp;
        rs.area.action_feedback = std::move(fb);
        rs.area.feedback_timer = ev.now_ms;
        TouchGestureEngine::execute_area_action();
        return out;
      };
      if (wid == WidgetId::STEPPER_PAIR) {
        const uint16_t c_caps = (z.caps != 0U) ? z.caps : kClimateCapDefault;
        const bool is_c = (c_caps & kClimateCapCelsius) != 0U;
        z.target_temp = step_thermostat_setpoint(
            z.target_temp, (ev.part == WidgetPart::Increment) ? 1 : -1, c_caps);
        for (auto &ac_item : hub.area_climates) {
          if (ac_item.entity_id == z.entity_id) ac_item.target_temp = z.target_temp;
        }
        char fb[36];
        std::snprintf(fb, sizeof(fb), "Setpoint -> %d\xC2\xB0%c", z.target_temp, is_c ? 'C' : 'F');
        return dispatch_thermostat("set_temperature", fb, HitOutcome::Schedule);
      }
      if (wid == WidgetId::PILL_DECK_BTN) {
        const int m_i = static_cast<int>(ev.param);
        if (m_i < 0 || m_i >= 6) return HitOutcome::Ignored;
        z.mode = kClimModes[m_i];
        for (auto &ac_item : hub.area_climates) {
          if (ac_item.entity_id == z.entity_id) ac_item.mode = kClimModes[m_i];
        }
        return dispatch_thermostat(std::string("hvac_") + kClimModes[m_i],
                                   std::string("HVAC: ") + kClimLabels[m_i],
                                   HitOutcome::DirtyFull);
      }
      return HitOutcome::Ignored;
    }

    if (home_hub_tab() == HomeHubTab::ENTRY && !hub.entries.empty()) {
      const int ent_cnt = hub.entry_count();
      if (wid == WidgetId::PAGER_CHEVRON) {
        const int max_pg = std::max(0, (ent_cnt - 1) / control_tile_grid_per_page());
        hub.entry_page = std::clamp(hub.entry_page + pager_dir(ev), 0, max_pg);
        ++hub.local_mutation_seq;
        return HitOutcome::DirtyFull;
      }
      if (wid == WidgetId::CONTROL_TILE) {
        const int e_idx = (ev.hit != nullptr) ? static_cast<int>(ev.param) : -1;
        if (e_idx >= 0 && e_idx < ent_cnt) {
          auto &item = hub.entries[static_cast<size_t>(e_idx)];
          rs.area.target_entity_id = item.entity_id;
          if (item.is_lock) {
            const bool want_lock = (item.lock_state == LockState::UNLOCKED);
            const std::string ok_fb =
                (!item.name.empty() ? item.name : std::string("Door Lock")) +
                (want_lock ? ": Locked" : ": Unlocked");
            (void)ev.engine->gate_or_dispatch_area_action(
                item.entity_id, want_lock ? "lock" : "unlock",
                want_lock ? 100 : 0, "UNLOCK DOOR PIN", ev.now_ms, ok_fb);
          } else {
            const bool want_open = (item.garage_state != GarageState::OPEN);
            const std::string g_lbl = !item.name.empty() ? item.name : std::string("Garage Door");
            const std::string ok_fb = (want_open ? "Opening " : "Closing ") + g_lbl + "...";
            (void)ev.engine->gate_or_dispatch_area_action(
                item.entity_id, want_open ? "open_cover" : "close_cover",
                want_open ? 100 : 0, "GARAGE DOOR PIN", ev.now_ms, ok_fb);
          }
          return HitOutcome::NoRedraw;
        }
      }
      return HitOutcome::Ignored;
    }

    if (home_hub_tab() == HomeHubTab::VACUUM && !hub.vacuums.empty()) {
      const int vac_cnt = hub.vacuum_count();
      int &v_idx = hub.vacuum_idx;
      v_idx = std::clamp(v_idx, 0, vac_cnt - 1);
      if (wid == WidgetId::PAGER_CHEVRON) return step_cyclic_chevron(v_idx, vac_cnt);
      if (wid == WidgetId::PILL_DECK_BTN) {
        static constexpr const char *kVacActs[6] = {
            "start", "pause", "return_to_base", "stop", "clean_spot", "locate"};
        static constexpr const char *kVacStates[6] = {
            "Cleaning", "Paused", "Returning", "Idle", "Cleaning", nullptr};
        static constexpr const char *kVacFb[6] = {
            "Vacuum Started", "Vacuum Paused", "Returning to Dock",
            "Vacuum Stopped", "Spot Cleaning", "Locating Vacuum..."};
        const int v_act = static_cast<int>(ev.param);
        if (v_act < 0 || v_act >= 6) return HitOutcome::Ignored;
        auto &v = hub.vacuums[static_cast<size_t>(v_idx)];
        rs.area.target_entity_id = v.entity_id;
        if (kVacStates[v_act] != nullptr) {
          v.state = kVacStates[v_act];
          hub.note_local_edit(v.entity_id, ev.now_ms);
        } else {
          ++hub.local_mutation_seq;
        }
        rs.area.target_action = kVacActs[v_act];
        rs.area.action_feedback = kVacFb[v_act];
        rs.area.feedback_timer = ev.now_ms;
        TouchGestureEngine::execute_area_action();
        return HitOutcome::DirtyFull;
      }
    }
    return HitOutcome::Ignored;
  }
};

}  // namespace

IApp &home_hub_app_module() noexcept {
  static HomeHubAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
