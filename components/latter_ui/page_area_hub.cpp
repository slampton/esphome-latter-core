#include "ui_pages.h"
#include "ui_tile_grid.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>

namespace latter_ui {
using namespace latter_core;

namespace {

bool is_curtain_entity(const std::string &name, const std::string &id_str) {
  std::string s = name + " " + id_str;
  for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return (s.find("curtain") != std::string::npos ||
          s.find("drape") != std::string::npos ||
          s.find("sheer") != std::string::npos);
}

const char *area_more_tile_label(const std::string &cat) noexcept {
  if (cat == "pinned") return "Pinned";
  if (cat == "scene") return "Scenes";
  if (cat == "light") return "Lights";
  if (cat == "cover") return "Blinds";
  if (cat == "fan") return "Fans";
  if (cat == "switch") return "Switches";
  if (cat == "climate") return "Climate";
  if (cat == "media") return "Media";
  return "Pinned";
}

const char *area_header_title(const std::string &cat) noexcept {
  if (cat == "pinned") return "PINNED";
  if (cat == "scene") return "SCENES";
  if (cat == "light") return "LIGHTS";
  if (cat == "cover") return "BLINDS";
  if (cat == "fan") return "FANS";
  if (cat == "switch") return "SWITCHES";
  if (cat == "climate") return "CLIMATE";
  if (cat == "media") return "MEDIA";
  return "AREA";
}

void draw_area_picker_tile_icon(Rgb565Surface &it, int bx, int by, int icon_r,
                                UiColor fg_c, bool sh, void *user_ctx) {
  const auto *slug = static_cast<const std::string *>(user_ctx);
  const std::string_view eff = (slug != nullptr && !slug->empty())
                                   ? std::string_view(*slug)
                                   : std::string_view("mdi:map-marker");
  render_mdi_icon(it, eff, bx, by, std::max(16, 2 * icon_r), fg_c, sh, "mdi:map-marker");
}

void draw_area_cat_glyph(Rgb565Surface &it, const std::string &cat,
                         int bx, int by, int ir, UiColor fg_c, bool sh) {
  if (cat == "pinned") {
    render_mdi_icon(it, "mdi:pin", bx, by, std::max(16, 2 * ir), fg_c, sh);
  } else if (cat == "scene") {
    ui::draw_icon_sparkle(it, bx, by, ir, fg_c, sh);
  } else if (cat == "light") {
    ui::draw_icon_lightbulb(it, bx, by, ir, fg_c, sh);
  } else if (cat == "cover") {
    ui::draw_icon_blinds_slats(it, bx, by, ir, fg_c, true, sh);
  } else if (cat == "fan") {
    ui::draw_icon_ceiling_fan(it, bx, by, ir, fg_c, sh);
  } else if (cat == "switch") {
    ui::draw_icon_switch_pill(it, bx, by, ir, fg_c, true, sh);
  } else if (cat == "climate") {
    ui::draw_icon_thermometer(it, bx, by, ir, fg_c, sh);
  } else if (cat == "media") {
    render_mdi_icon(it, "mdi:television-speaker", bx, by, std::max(16, 2 * ir), fg_c, sh, "mdi:speaker");
  } else {
    ui::draw_icon_bento_grid(it, bx, by, ir, fg_c, sh);
  }
}

void draw_area_more_tile_icon(Rgb565Surface &it, int bx, int by, int icon_r,
                              UiColor fg_c, bool sh, void *user_ctx) {
  const auto *cat = static_cast<const std::string *>(user_ctx);
  if (cat == nullptr) return;
  draw_area_cat_glyph(it, *cat, bx, by, icon_r, fg_c, sh);
}

struct AreaModeIconCtx {
  const std::string *cats{nullptr};
  int count{0};
  int more_slot{-1};
};

void draw_area_mode_icon(Rgb565Surface &it, int g_idx,
                         int bx, int by, int ir,
                         UiColor fg_c, bool sh, void *user_ctx) {
  const auto *mc = static_cast<const AreaModeIconCtx *>(user_ctx);
  if (mc == nullptr) return;
  if (mc->more_slot >= 0 && g_idx == mc->more_slot) {
    render_mdi_icon(it, "mdi:dots-horizontal", bx, by, std::max(16, 2 * ir), fg_c, sh);
    return;
  }
  if (mc->cats == nullptr || g_idx < 0 || g_idx >= mc->count) return;
  draw_area_cat_glyph(it, mc->cats[g_idx], bx, by, ir, fg_c, sh);
}

UiColor resolve_light_tile_color(const BrowseSlotItem &s) noexcept {
  if (!s.active) return ui::chrome_card_brd_off();
  if (s.has_color) return UiColor(s.color_rgb);
  if (s.kelvin > 0) return kelvin_to_planckian_color(s.kelvin);
  return kChromeLightFill;
}

void draw_power_hub_orb(Rgb565Surface &it, int cx, int cy, int r,
                        bool is_on, int bri_pct, UiColor live_col,
                        UiColor col_white, UiColor col_slate,
                        UiFontView font_small, UiFontView font_micro,
                        bool show_pct_inside) {
  const auto &ly = layout();
  const int eff_r = std::max(16, r);
  const UiColor bg_c = is_on ? mix_color_q8(live_col, ui::chrome_card_bg_on(), 68)
                             : ui::chrome_card_bg_off();
  const UiColor brd_c = is_on ? live_col : ui::chrome_card_brd_off();
  if (is_on) {
    ui::draw_aa_ring(it, static_cast<float>(cx), static_cast<float>(cy),
                     static_cast<float>(eff_r + dp_px(2)), static_cast<float>(std::max(2, dp_px(2))),
                     live_col, 92);
  }
  render_glass_circle(it, cx, cy, eff_r, bg_c, brd_c);
  if (is_on) {
    ui::draw_aa_ring(it, static_cast<float>(cx), static_cast<float>(cy),
                     static_cast<float>(eff_r - 1), 1.6f, live_col, 235);
  }

  const UiColor fg_c = is_on ? col_white : col_slate;
  if (show_pct_inside && eff_r >= dp_px(24)) {
    const int icon_sz = std::clamp(eff_r * 8 / 10, 14, dp_px(28));
    render_mdi_icon(it, "mdi:power", cx, cy - eff_r / 4, icon_sz, fg_c, true);
    char lbl[12];
    if (!is_on || bri_pct <= 0) std::snprintf(lbl, sizeof(lbl), "Off");
    else std::snprintf(lbl, sizeof(lbl), "%d%%", std::clamp(bri_pct, 0, 100));
    const UiFontView pfont = (eff_r >= dp_px(36)) ? font_small : font_micro;
    ui::shadow_print(it, cx, cy + eff_r / 3, pfont, fg_c, TextAlign::CENTER, lbl);
  } else {
    const int icon_sz = std::clamp(eff_r * 11 / 10, 16, dp_px(28));
    render_mdi_icon(it, "mdi:power", cx, cy, icon_sz, fg_c, true);
  }

  const int min_hit_r = (ly.min_hit_px() + 1) / 2;
  const int pad = std::max(0, min_hit_r - eff_r);
  frame_hits().add_circle(cx, cy, eff_r, WidgetId::LIGHT_POWER_BTN,
                          kHitTap | kHitFocusCircle, 0, pad);
}

void build_white_swatch_kelvins(int min_k, int max_k, int out_k[4], UiColor out_c[4]) noexcept {
  const int lo = std::clamp(min_k, 1500, 9000);
  const int hi = std::max(lo + 200, std::clamp(max_k, 1700, 10000));
  static constexpr int kTargets[4] = {2200, 2700, 4000, 6000};
  for (int i = 0; i < 4; ++i) {
    const int span_k = lo + ((hi - lo) * i) / 3;
    const int k = (kTargets[i] >= lo && kTargets[i] <= hi) ? kTargets[i] : span_k;
    out_k[i] = std::clamp(k, lo, hi);
    out_c[i] = kelvin_to_planckian_color(out_k[i]);
  }
}

void build_color_swatches(UiColor out_c[4]) noexcept {
  out_c[0] = kChromeLightSwatchWarm;
  out_c[1] = kChromeLightSwatchCoral;
  out_c[2] = kChromeLightSwatchSky;
  out_c[3] = kChromeLightSwatchViolet;
}

}  // namespace

void render_area_control_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &rs = runtime_state();
  const auto &ac = area_ctx_state();

  const int cx = ctx.cx;
  const uint32_t now_ms = ctx.now_ms;
  const int area_subpage = rs.nav.area_subpage;
  const std::string &area_browse_mode = rs.area.browse_mode;
  const std::string &area_domain_filter = rs.area.domain_filter;
  const std::string &active_area_name = rs.area.active_area_name;
  const float area_temp = ac.area_temp;
  const float area_humidity = ac.area_humidity;
  const std::string &area_action_feedback = rs.area.action_feedback;
  const uint32_t area_feedback_timer = rs.area.feedback_timer;

  const UiFontView font_small = ctx.font_small;
  const UiFontView font_micro = ctx.font_micro;
  const UiFontView font_btn_bold = ctx.font_btn_bold;
  const Color &theme_primary = ctx.theme_primary;
  const Color &theme_secondary = ctx.theme_secondary;
  const Color &col_bg = ctx.col_bg;
  const Color &col_white = ctx.col_white;
  const Color &col_slate = ctx.col_slate;
  const Color &col_gold = ctx.col_gold;

  const bool is_fb = (now_ms - area_feedback_timer < 1500U && !area_action_feedback.empty());
  const Color card_bg_off = ui::chrome_card_bg_off();
  const Color card_bg_on = ui::chrome_card_bg_on();
  const Color card_brd_off = ui::chrome_card_brd_off();
  const auto ly = layout();

  // Helper: Unified Area Category Mode Bar (D-111):
  //   - <= 1 category: hide bar completely
  //   - Scrollable (default): all category tabs with horizontal swipe / chevron paging
  //   - More Menu: top N-1 categories + More overflow TileGrid sheet
  std::string cats[8];
  const int cat_count = collect_area_categories(cats);
  const bool has_mode_bar = (cat_count > 1);
  const int max_bar_slots = std::clamp(ly.dock_slot_count, 4, kMaxDockSlots);
  const bool use_more_menu =
      (persisted_prefs().nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
  const bool has_more_overflow = use_more_menu && (cat_count > max_bar_slots);

  auto render_area_bottom_dock = [&](const std::string &active_domain) {
    if (!has_mode_bar) return;
    int active_global_idx = 0;
    for (int i = 0; i < cat_count; i++) {
      if (cats[i] == active_domain) {
        active_global_idx = i;
        break;
      }
    }
    if (has_more_overflow) {
      const int bar_slots = max_bar_slots;
      const int more_slot = max_bar_slots - 1;
      const int vis_active = (active_global_idx >= more_slot) ? more_slot : active_global_idx;
      area_cat_dock_page() = 0;
      AreaModeIconCtx ic{cats, cat_count, more_slot};
      ui::mode_bar(it, cx, bar_slots, vis_active, 0,
                   theme_primary, col_white, draw_area_mode_icon, &ic);
    } else {
      area_cat_dock_page() = get_mode_bar_start_index(cat_count, area_cat_dock_page(), ly.dock_slot_count);
      AreaModeIconCtx ic{cats, cat_count, -1};
      ui::mode_bar(it, cx, cat_count, active_global_idx, area_cat_dock_page(),
                   theme_primary, col_white, draw_area_mode_icon, &ic);
    }
  };

  // ===========================================================================
  // SUBPAGE 3: MORE CATEGORIES OVERFLOW TILE GRID (D-111)
  // ===========================================================================
  if (area_subpage == AreaSubpage::MORE_CATEGORIES) {
    const int start_i = has_more_overflow ? (max_bar_slots - 1) : 0;
    const int over_cnt = std::max(0, cat_count - start_i);
    const int cols = tile_grid_cols_for(SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                        LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
    const int rows = tile_grid_rows_for(SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                        LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
    const int per_pg = std::max(1, cols * rows);
    const int total_pages = std::max(1, (over_cnt + per_pg - 1) / per_pg);
    const int cur_pg = std::clamp(rs.area.more_cat_page, 0, total_pages - 1);

    ui::TileGridEntry entries[8]{};
    int entry_cnt = 0;
    for (int k = 0; k < over_cnt && entry_cnt < 8; ++k) {
      const int g_idx = start_i + k;
      const std::string &cat = cats[g_idx];
      const bool is_act = (cat == area_domain_filter);
      const int local = k % per_pg;
      ui::TileGridEntry &e = entries[entry_cnt];
      e.label = area_more_tile_label(cat);
      e.subtitle = nullptr;
      e.active = is_act;
      e.disabled = false;
      e.state = -1;
      e.inverted_badge = false;
      e.has_accent = is_act;
      e.accent_c = theme_primary;
      e.text_c = is_act ? theme_primary : col_white;
      e.draw_icon_fn = draw_area_more_tile_icon;
      e.icon_ctx = const_cast<std::string *>(&cats[g_idx]);
      e.widget_param = static_cast<int16_t>(g_idx);
      e.col_span = 1U;
      e.row_span = 1U;
      e.col = static_cast<int8_t>(local % cols);
      e.row = static_cast<int8_t>(local / cols);
      e.visual_page = static_cast<int8_t>(k / per_pg);
      ++entry_cnt;
    }

    ui::TileGridPageSpec spec{};
    spec.page_id = PageId::AREA;
    spec.card_widget_base = WidgetId::AREA_MORE_CAT_BASE;
    spec.cur_page = cur_pg;
    spec.total_pages = total_pages;
    spec.page_title_upper = "MORE CATEGORIES";
    spec.empty_message = "No extra categories";
    spec.has_back_btn = true;
    spec.entries = entries;
    spec.entry_count = entry_cnt;
    ui::render_tile_grid_page(it, ctx, spec);

    render_back_button(it, cx, font_small, ly.back_y, "< Back");
    return;
  }

  // ===========================================================================
  // SUBPAGE 2: ENTITY LEVEL, COLOR (HSV WHEEL) & WHITE KELVIN INSPECTOR (D-108 / Q10)
  // ===========================================================================
  if (area_subpage == AreaSubpage::LIGHT_DETAIL) {
    const std::string &insp_dom = light_insp_domain();
    if (insp_dom == "climate") {
      std::string hdr_name = light_insp_name();
      if (hdr_name.empty()) hdr_name = "THERMOSTAT";
      else hdr_name = to_ascii_upper(hdr_name);
      std::string fit_ln = fit_text_to_width_font(hdr_name, std::min(dp_px(260), ly.safe_span(ly.hdr_y, dp_px(18))), font_small);
      render_page_header(it, cx, fit_ln.c_str(), font_small);

      ThermostatZoneItem fallback_clim{};
      const ThermostatZoneItem *clim_ptr = find_climate_item_by_id_const(light_insp_entity_id());
      if (clim_ptr == nullptr) {
        fallback_clim.entity_id = light_insp_entity_id();
        fallback_clim.name = light_insp_name();
        fallback_clim.mode = light_insp_active() ? "heat" : "off";
        fallback_clim.target_temp = (light_insp_bri_pct() > 0) ? light_insp_bri_pct() : 70;
        fallback_clim.caps = kClimateCapDefault;
        clim_ptr = &fallback_clim;
      }

      const ContentBand cb = ly.content_band(/*has_mode_bar=*/false, /*has_sub_hdr=*/false, /*has_back_btn=*/true);
      render_climate_controls_deck(it, ctx, rs, *clim_ptr, cb.top, cb.bot);
      render_back_button(it, cx, font_small, ly.back_y, "< Back");
      return;
    }

    if (insp_dom == "cover" || insp_dom == "fan") {
      const bool is_cov = (insp_dom == "cover");
      const uint16_t raw_caps = rs.area.light_insp_caps;
      const bool has_pos = is_cov
                               ? ((raw_caps == 0U) || ((raw_caps & kCoverCapPosition) != 0U))
                               : ((raw_caps == 0U) || ((raw_caps & kFanCapSpeed) != 0U));
      const std::string hdr_name = to_ascii_upper(light_insp_name());
      std::string fit_ln = fit_text_to_width_font(hdr_name, std::min(dp_px(260), ly.safe_span(ly.hdr_y, dp_px(18))), font_small);
      render_page_header(it, cx, fit_ln.c_str(), font_small);

      const int cur_pct = std::clamp(light_insp_bri_pct(), 0, 100);
      const bool is_on_st = light_insp_active() && (cur_pct > 0);
      char sub_st[48];
      if (is_cov) {
        if (!is_on_st || cur_pct == 0) std::snprintf(sub_st, sizeof(sub_st), "Closed");
        else if (cur_pct >= 99) std::snprintf(sub_st, sizeof(sub_st), "Open  •  100%%");
        else std::snprintf(sub_st, sizeof(sub_st), "Open  •  %d%%", cur_pct);
      } else {
        if (!is_on_st || cur_pct == 0) std::snprintf(sub_st, sizeof(sub_st), "Off");
        else std::snprintf(sub_st, sizeof(sub_st), "Running  •  %d%%", cur_pct);
      }
      render_sub_header(it, cx, sub_st, font_small, is_on_st ? theme_secondary : col_slate);

      const ContentBand cb = ly.content_band(/*has_mode_bar=*/false, /*has_sub_hdr=*/true, /*has_back_btn=*/true);
      const int b_h = std::max(44, dp_px(56));
      const int deck_h_est = dp_px(54);
      const int gap_y = dp_px(18);
      const int block_h = (has_pos ? (b_h + gap_y) : 0) + deck_h_est;
      const int y_start = cb.top + std::max(0, (cb.height() - block_h) / 2);

      int deck_top = y_start;
      if (has_pos) {
        const int b_cy = y_start + b_h / 2;
        const int sl_card_w = std::min(ly.light_slider_card_w(), ly.band_safe_span(b_cy, b_h, dp_px(14)));
        char pct_buf[16];
        std::snprintf(pct_buf, sizeof(pct_buf), "%d%%", cur_pct);
        ui::light_slider_bar(it, cx, b_cy, sl_card_w, b_h,
                             static_cast<float>(cur_pct) / 100.0f,
                             false, 0, 100,
                             is_cov ? kChromeCoverFill : kChromeFanFill,
                             is_cov ? "mdi:blinds-horizontal" : "mdi:fan",
                             pct_buf, font_small, col_white, WidgetId::LIGHT_BRI_SLIDER);
        deck_top = b_cy + b_h / 2 + gap_y;
      }

      const int preset_vals[4] = {0, is_cov ? 25 : 33, is_cov ? 50 : 66, 100};
      const char *const cov_lbls[4] = {"Close", "25%", "50%", "Open"};
      const char *const fan_lbls[4] = {"Off", "33%", "66%", "100%"};
      HomeHubPillGeom p_geoms[4]{};
      const int deck_bot = std::min(cb.bot, deck_top + dp_px(124));
      const bool two_r = home_hub_uses_two_rows(
          4, deck_top, deck_bot, SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0,
          LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI, LATTER_CORNER_R,
          LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
      const int n_p = compute_home_hub_pill_deck(
          4, deck_top, deck_bot, SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0,
          LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI, two_r, p_geoms, LATTER_CORNER_R,
          LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
      for (int p = 0; p < n_p; ++p) {
        const bool sel = (std::abs(cur_pct - preset_vals[p]) <= 4) &&
                         ((preset_vals[p] == 0) ? !is_on_st : is_on_st);
        const char *lbl = is_cov ? cov_lbls[p] : fan_lbls[p];
        ui::action_pill_centered(
            it, p_geoms[p].cx, p_geoms[p].w, p_geoms[p].cy, p_geoms[p].h,
            sel ? theme_primary : card_brd_off, sel ? card_bg_on : card_bg_off,
            lbl, sel ? theme_primary : col_white, font_small,
            static_cast<uint16_t>(WidgetId::ENTITY_PRESET_BASE + p),
            kHitTap | kHitFocusSlot, static_cast<int16_t>(preset_vals[p]),
            std::max(p_geoms[p].h, p_geoms[p].hit_h));
      }

      render_back_button(it, cx, font_small, ly.back_y, "< Back");
      return;
    }

    // ---- Capability-Adaptive Light Inspector (Tiers 1, 2, 3 + Expanded Studio) ----
    const uint16_t caps = area_light_insp_effective_caps(rs.area.light_insp_caps);
    const bool has_color = (caps & kLightCapColor) != 0U;
    const bool has_ct = (caps & kLightCapColorTemp) != 0U;
    const bool is_expanded = (ly.size_class == SizeClass::Expanded);
    const bool show_seg_toggle = has_color && has_ct && !is_expanded;
    const bool is_white_tab = has_ct && (!has_color || (light_insp_mode() == 1));
    const bool show_wheel = area_light_insp_shows_color_wheel(caps, light_insp_mode());

    const int min_k = std::clamp(static_cast<int>(rs.area.light_insp_min_kelvin), 1500, 9000);
    const int max_k = std::max(min_k + 200, std::clamp(static_cast<int>(rs.area.light_insp_max_kelvin), 1700, 10000));
    const int cur_k = std::clamp(light_insp_kelvin(), min_k, max_k);
    const int cur_bri = std::clamp(light_insp_bri_pct(), 0, 100);
    const bool is_on = light_insp_active() && (cur_bri > 0);
    const UiColor live_col = !is_on
        ? col_slate
        : ((show_wheel && ((caps & kLightCapModeColor) != 0U || !has_ct || light_insp_mode() == 0))
               ? hsv_to_rgb(light_insp_hue_deg() / 360.0f, light_insp_sat(), 1.0f)
               : (has_ct ? kelvin_to_planckian_color(cur_k) : kChromeLightFill));

    std::string light_hdr = light_insp_name();
    if (light_hdr.empty()) light_hdr = "LIGHT";
    else light_hdr = to_ascii_upper(light_hdr);
    std::string fit_lh = fit_text_to_width_font(light_hdr, safe_span(ly.hdr_y, 20), font_small);
    render_page_header(it, cx, fit_lh.c_str(), font_small);

    char bri_lbl[12];
    if (!is_on) std::snprintf(bri_lbl, sizeof(bri_lbl), "Off");
    else std::snprintf(bri_lbl, sizeof(bri_lbl), "%d%%", cur_bri);

    char kel_lbl[16];
    std::snprintf(kel_lbl, sizeof(kel_lbl), "%dK", cur_k);

    const int slider_h = std::max(ly.min_hit_px(), dp_px(44));
    const int swatch_h = std::max(ly.min_hit_px(), dp_px(38));

    int white_ks[4]{};
    UiColor white_cs[4]{};
    build_white_swatch_kelvins(min_k, max_k, white_ks, white_cs);
    int active_w_sw = -1;
    for (int i = 0; i < 4; ++i) {
      if (std::abs(cur_k - white_ks[i]) <= 220) {
        active_w_sw = i;
        break;
      }
    }

    if (has_color && is_expanded) {
      // ---- 2-Column Expanded Studio (800x480 / 1024x600 / 1280x800) ----
      const ui::ColorWheelGeom wg = area_light_insp_wheel_geom(caps);
      ui::hsv_color_wheel(it, wg, light_insp_hue_deg(), light_insp_sat(),
                          col_bg, col_white, WidgetId::COLOR_WHEEL_RING);
      const int eff_r_out = (wg.max_r_px > 0) ? wg.max_r_px : dp_px(wg.outer_r_466);
      const int inner_r = std::max(18, (eff_r_out * wg.inner_r_466) / std::max(1, wg.outer_r_466));
      draw_power_hub_orb(it, wg.cx, wg.cy, std::max(18, inner_r - dp_px(3)),
                         is_on, cur_bri, live_col, col_white, col_slate,
                         font_small, font_micro, true);

      const ContentBand cb = ly.content_band(/*has_mode_bar=*/false, /*has_sub_hdr=*/false, /*has_back_btn=*/true);
      const int right_cx = (ly.w * 3) / 4 - dp_px(10);
      const int right_w = std::clamp(ly.w / 2 - dp_px(44), dp_px(210), dp_px(420));
      const int gap_y = dp_px(16);
      const int stack_h = has_ct
                              ? (slider_h + gap_y + slider_h + gap_y + swatch_h)
                              : (slider_h + gap_y + swatch_h);
      const int y0 = cb.top + std::max(0, (cb.height() - stack_h) / 2);

      const int bri_cy = y0 + slider_h / 2;
      ui::light_slider_bar(it, right_cx, bri_cy, right_w, slider_h,
                           is_on ? (static_cast<float>(cur_bri) / 100.0f) : 0.0f,
                           false, 0, 100, is_on ? live_col : kChromeLightFill,
                           "mdi:brightness-6", bri_lbl, font_small, col_white,
                           WidgetId::LIGHT_BRI_SLIDER);

      if (has_ct) {
        const int kel_cy = y0 + slider_h + gap_y + slider_h / 2;
        const float k_frac = static_cast<float>(cur_k - min_k) / static_cast<float>(max_k - min_k);
        ui::light_slider_bar(it, right_cx, kel_cy, right_w, slider_h,
                             k_frac, true, min_k, max_k, kelvin_to_planckian_color(cur_k),
                             "mdi:thermometer", kel_lbl, font_small, col_white,
                             WidgetId::LIGHT_TEMP_SLIDER);
        const int sw_cy = y0 + 2 * (slider_h + gap_y) + swatch_h / 2;
        ui::color_swatch_strip(it, right_cx, sw_cy, right_w, white_cs, 4,
                               is_on ? active_w_sw : -1, WidgetId::LIGHT_SWATCH_BASE);
      } else {
        UiColor col_sw[4]{};
        build_color_swatches(col_sw);
        const int sw_cy = y0 + slider_h + gap_y + swatch_h / 2;
        ui::color_swatch_strip(it, right_cx, sw_cy, right_w, col_sw, 4, -1, WidgetId::LIGHT_SWATCH_BASE);
      }
    } else if (!has_color && !has_ct) {
      // ---- Tier 1: Dimmable-Only Light ----
      const ContentBand cb = ly.content_band(/*has_mode_bar=*/false, /*has_sub_hdr=*/false, /*has_back_btn=*/true);
      const int orb_r = std::clamp(dp_px(44), 28, std::min(dp_px(58), cb.height() / 4));
      const int gap_y = dp_px(22);
      const int block_h = 2 * orb_r + gap_y + slider_h;
      const int y0 = cb.top + std::max(0, (cb.height() - block_h) / 2);
      draw_power_hub_orb(it, cx, y0 + orb_r, orb_r, is_on, cur_bri, live_col,
                         col_white, col_slate, font_btn_bold, font_small, true);
      const int bri_cy = y0 + 2 * orb_r + gap_y + slider_h / 2;
      const int sl_w = std::min(ly.light_slider_card_w(), ly.band_safe_span(bri_cy, slider_h, dp_px(14)));
      ui::light_slider_bar(it, cx, bri_cy, sl_w, slider_h,
                           is_on ? (static_cast<float>(cur_bri) / 100.0f) : 0.0f,
                           false, 0, 100, kChromeLightFill,
                           "mdi:brightness-6", bri_lbl, font_small, col_white,
                           WidgetId::LIGHT_BRI_SLIDER);
    } else {
      // ---- Compact / Medium Tier 2 (Tunable White) & Tier 3 (Full Color) ----
      if (show_seg_toggle) {
        const int seg_h = std::max(34, dp_px(38));
        const int seg_cy = ly.sub_hdr_y + dp_px(8);
        const int seg_w = std::min(ly.max_content_w(280), ly.band_safe_span(seg_cy, seg_h, dp_px(16)));
        ui::segmented_toggle(it, cx, seg_cy, seg_w, seg_h,
                             "Color", "White", is_white_tab,
                             font_small, theme_primary, col_white, col_slate,
                             is_white_tab ? WidgetId::LIGHT_COLOR_BTN : WidgetId::NONE,
                             !is_white_tab ? WidgetId::LIGHT_COLOR_BTN : WidgetId::NONE);
      }

      if (show_wheel) {
        const ui::ColorWheelGeom wg = area_light_insp_wheel_geom(caps);
        ui::hsv_color_wheel(it, wg, light_insp_hue_deg(), light_insp_sat(),
                            col_bg, col_white, WidgetId::COLOR_WHEEL_RING);
        const int eff_r_out = (wg.max_r_px > 0) ? wg.max_r_px : dp_px(wg.outer_r_466);
        const int inner_r = std::max(16, (eff_r_out * wg.inner_r_466) / std::max(1, wg.outer_r_466));
        draw_power_hub_orb(it, wg.cx, wg.cy, std::max(16, inner_r - dp_px(2)),
                           is_on, cur_bri, live_col, col_white, col_slate,
                           font_small, font_micro, true);

        const int bri_h = std::max(ly.min_hit_px(), dp_px(44));
        const int bri_cy = std::min(ly.back_y - dp_px(22) - bri_h / 2,
                                    wg.cy + eff_r_out + dp_px(8) + bri_h / 2);
        const int bri_w = std::min(ly.light_slider_card_w(), ly.band_safe_span(bri_cy, bri_h, dp_px(14)));
        ui::light_slider_bar(it, cx, bri_cy, bri_w, bri_h,
                             is_on ? (static_cast<float>(cur_bri) / 100.0f) : 0.0f,
                             false, 0, 100, is_on ? live_col : kChromeLightFill,
                             "mdi:brightness-6", bri_lbl, font_small, col_white,
                             WidgetId::LIGHT_BRI_SLIDER);
      } else {
        // White Tab (Tier 2 or Tier 3 White): Power Hub + Brightness + Planckian Kelvin + 4 White Swatches
        const int top_y = show_seg_toggle ? (ly.sub_hdr_y + dp_px(34)) : (ly.hdr_y + dp_px(26));
        const int bot_y = ly.back_y - dp_px(22);
        const int avail_h = std::max(140, bot_y - top_y);
        const int orb_r = std::clamp(dp_px(24), 18, dp_px(30));
        const int sl_h = std::max(ly.min_hit_px(), std::min(dp_px(44), (avail_h - 2 * orb_r - swatch_h) / 3));
        const int gap_y = std::clamp((avail_h - (2 * orb_r + 2 * sl_h + swatch_h)) / 3, 4, dp_px(14));
        const int block_h = 2 * orb_r + 2 * sl_h + swatch_h + 3 * gap_y;
        const int y0 = top_y + std::max(0, (avail_h - block_h) / 2);

        const int orb_cy = y0 + orb_r;
        draw_power_hub_orb(it, cx, orb_cy, orb_r, is_on, cur_bri, live_col,
                           col_white, col_slate, font_small, font_micro, false);

        const int bri_cy = y0 + 2 * orb_r + gap_y + sl_h / 2;
        const int kel_cy = bri_cy + sl_h + gap_y;
        const int sw_cy = kel_cy + sl_h / 2 + gap_y + swatch_h / 2;
        const int sl_w = std::min({ly.light_slider_card_w(),
                                   ly.band_safe_span(bri_cy, sl_h, dp_px(14)),
                                   ly.band_safe_span(kel_cy, sl_h, dp_px(14))});
        ui::light_slider_bar(it, cx, bri_cy, sl_w, sl_h,
                             is_on ? (static_cast<float>(cur_bri) / 100.0f) : 0.0f,
                             false, 0, 100, is_on ? live_col : kChromeLightFill,
                             "mdi:brightness-6", bri_lbl, font_small, col_white,
                             WidgetId::LIGHT_BRI_SLIDER);

        const float k_frac = static_cast<float>(cur_k - min_k) / static_cast<float>(max_k - min_k);
        ui::light_slider_bar(it, cx, kel_cy, sl_w, sl_h,
                             k_frac, true, min_k, max_k, kelvin_to_planckian_color(cur_k),
                             "mdi:thermometer", kel_lbl, font_small, col_white,
                             WidgetId::LIGHT_TEMP_SLIDER);

        const int sw_w = std::min(sl_w, ly.band_safe_span(sw_cy, swatch_h, dp_px(16)));
        ui::color_swatch_strip(it, cx, sw_cy, sw_w, white_cs, 4,
                               is_on ? active_w_sw : -1, WidgetId::LIGHT_SWATCH_BASE);
      }
    }

    render_back_button(it, cx, font_small, ly.back_y, "< Back");
    return;
  }

  // ===========================================================================
  // SUBPAGE 1 / AREAS MODE: SELECT AREA TILE GRID (D-110 — 3x3 Desk / 4x3 Tablet / 2x3 Handheld)
  // ===========================================================================
  if (area_subpage == AreaSubpage::PICKER || area_browse_mode == "areas") {
    const auto *list_slots = rs.slots_for(latter_rpc::SlotChannel::AREA_LIST);
    const int list_page = rs.slot_page[static_cast<size_t>(latter_rpc::SlotChannel::AREA_LIST)];
    const int list_total_pages = std::max(1, rs.slot_total_pages[static_cast<size_t>(latter_rpc::SlotChannel::AREA_LIST)]);
    const int cur_pg = std::clamp(list_page - 1, 0, list_total_pages - 1);

    const int cols = tile_grid_cols_for(SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                        LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
    const int rows = tile_grid_rows_for(SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0,
                                        LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
    const int per_pg = std::min(static_cast<int>(DeviceRuntimeState::kListSlotsPerPage),
                                std::max(1, cols * rows));

    const bool hide_picker_back = rs.area.active_area_id.empty() &&
                                  !persisted_prefs().home_screen_enabled &&
                                  is_on_anchor_root(rs, persisted_prefs());

    ui::TileGridEntry entries[12]{};
    std::string clean_names[12]{};
    std::string icon_slugs[12]{};
    int entry_cnt = 0;
    for (int i = 0; i < per_pg && entry_cnt < 12; ++i) {
      const auto &s = list_slots[i];
      if (s.name.empty() && s.id.empty()) continue;
      clean_names[entry_cnt] = strip_trailing_paren_state(s.name);
      icon_slugs[entry_cnt] = s.icon.empty() ? std::string("mdi:map-marker") : s.icon;
      const bool is_act = !s.id.empty() && (s.active || s.id == rs.area.active_area_id);
      ui::TileGridEntry &e = entries[entry_cnt];
      e.label = clean_names[entry_cnt].c_str();
      e.subtitle = s.subtitle.empty() ? nullptr : s.subtitle.c_str();
      e.active = is_act;
      e.disabled = s.id.empty();
      e.state = -1;
      e.inverted_badge = false;
      e.has_accent = is_act;
      e.accent_c = theme_primary;
      e.text_c = e.disabled ? col_slate : (is_act ? theme_primary : col_white);
      e.draw_icon_fn = draw_area_picker_tile_icon;
      e.icon_ctx = &icon_slugs[entry_cnt];
      e.widget_param = static_cast<int16_t>(i);
      e.col_span = 1U;
      e.row_span = 1U;
      e.col = static_cast<int8_t>(entry_cnt % cols);
      e.row = static_cast<int8_t>(entry_cnt / cols);
      e.visual_page = static_cast<int8_t>(cur_pg);
      ++entry_cnt;
    }

    ui::TileGridPageSpec spec{};
    spec.page_id = PageId::AREA;
    spec.card_widget_base = WidgetId::AREA_PICKER_TILE_BASE;
    spec.cur_page = cur_pg;
    spec.total_pages = list_total_pages;
    spec.page_title_upper = "SELECT AREA";
    spec.empty_message = "No Areas available";
    spec.has_back_btn = !hide_picker_back;
    spec.entries = entries;
    spec.entry_count = entry_cnt;
    ui::render_tile_grid_page(it, ctx, spec);

    if (!hide_picker_back) {
      render_back_button(it, cx, font_small, ly.back_y, "< Back");
    }
    return;
  }

  // ===========================================================================
  // SUBPAGE 0: MAIN AREA CONTROL (HORIZONTAL HEADER PAGER + MULTI-COL CONTROL TILES + BOTTOM SWITCHER/TELEMETRY + DOCK)
  // ===========================================================================
  const auto *ent_slots = rs.slots_for(latter_rpc::SlotChannel::AREA_ENTITIES);
  const int browse_page = rs.slot_page[static_cast<size_t>(latter_rpc::SlotChannel::AREA_ENTITIES)];
  const int browse_total_pages = rs.slot_total_pages[static_cast<size_t>(latter_rpc::SlotChannel::AREA_ENTITIES)];
  const int cur_pg_0 = std::clamp(browse_page - 1, 0, std::max(0, browse_total_pages - 1));

  auto measure_small_h = [&]() -> int {
    if (font_small == nullptr) return std::max(14, kAutoFonts.small);
    int tw = 0, xo = 0, bl = 0, th = 0;
    font_small->measure("Ag", &tw, &xo, &bl, &th);
    return std::max(12, th);
  };
  const int font_lh = measure_small_h();

  int pager_bot = ly.hdr_y + std::max(10, font_lh / 2);
  bool pager_two_row = false;
  if (browse_total_pages > 1) {
    char pg_badge[20];
    std::snprintf(pg_badge, sizeof(pg_badge), "%d / %d", cur_pg_0 + 1, browse_total_pages);
    pager_bot = ui::header_pager_bar(
        it, cx, ly.hdr_y, area_header_title(area_domain_filter), font_small, col_white, true,
        WidgetId::CHEVRON_LEFT, WidgetId::CHEVRON_RIGHT, -1, 1,
        cur_pg_0 > 0, (cur_pg_0 + 1) < browse_total_pages, pg_badge);
    pager_two_row = (pager_bot > ly.sub_hdr_y + dp_px(4));
  } else {
    render_page_header(it, cx, area_header_title(area_domain_filter), font_small);
  }

  const bool has_t = !std::isnan(area_temp);
  const bool has_h = !std::isnan(area_humidity);
  const bool bottom_tele = (!LATTER_ROUND_DISPLAY && ly.frame.w_dp >= 420 && (has_t || has_h));
  const Color tele_icon_c = kChromeTeleIce;
  const bool tele_sh = backdrop_active();
  const int tele_r = std::max(6, dp_px(8));
  const int tele_icon_slot = 2 * tele_r;
  const int tele_txt_pad = dp_px(5);
  const int tele_edge_pad = dp_px(24);
  char t_str[16] = "", h_str[16] = "";
  int w_t = 0, w_h = 0, x_off = 0, base = 0, th = 0;
  if (has_t) {
    std::snprintf(t_str, sizeof(t_str), "%.0f°", area_temp);
    if (font_small != nullptr) font_small->measure(t_str, &w_t, &x_off, &base, &th);
  }
  if (has_h) {
    std::snprintf(h_str, sizeof(h_str), "%.0f%%", area_humidity);
    if (font_small != nullptr) font_small->measure(h_str, &w_h, &x_off, &base, &th);
  }
  const int tele_left_w = has_t ? (tele_icon_slot + tele_txt_pad + w_t) : 0;
  const int tele_right_w = has_h ? (tele_icon_slot + tele_txt_pad + w_h) : 0;

  const int hdr_clear = (!LATTER_ROUND_DISPLAY && SCREEN_H >= 480) ? dp_px(22) : dp_px(14);
  int grid_top = ly.hdr_y + std::max(dp_px(24), kAutoFonts.small / 2 + hdr_clear);

  if (browse_total_pages > 1) {
    if (pager_two_row) {
      // Round/curved two-row header pager owns sub_hdr_y ([<] 1 / 2 [>]); keep cards cleanly below its hit circles.
      const int btn_r = std::max(14, dp_px(17));
      const int font_hh = std::max(10, font_lh / 2);
      const int sub_y = std::max(ly.sub_hdr_y + dp_px(6), ly.hdr_y + font_hh + btn_r + dp_px(6));
      const int pager_vis_bot = sub_y + btn_r;
      grid_top = std::max(grid_top, std::max(pager_bot + dp_px(4),
                                             std::max(ly.sub_hdr_y + dp_px(16), pager_vis_bot + dp_px(8))));
    } else {
      grid_top = std::max(grid_top, pager_bot + dp_px(6));
      if (bottom_tele || (!has_t && !has_h)) {
        const int pip_y = std::max(ly.sub_hdr_y, pager_bot + dp_px(4));
        render_dock_page_pips(it, cx, pip_y, browse_total_pages, cur_pg_0,
                              theme_primary, kChromePipInactive);
        grid_top = std::max(grid_top, pip_y + dp_px(16));
      }
    }
  }

  if ((has_t || has_h) && !bottom_tele && !(browse_total_pages > 1 && pager_two_row)) {
    // Round & narrow portrait displays (single-page, or single-row pager): centered sub-header telemetry.
    const int tele_y = ly.sub_hdr_y;
    const int pair_gap = dp_px(22);
    if (has_t && has_h) {
      const int total_w = tele_left_w + pair_gap + tele_right_w;
      const int left_x = cx - (total_w / 2);
      ui::draw_icon_thermometer(it, left_x + tele_r, tele_y, tele_r, tele_icon_c, tele_sh);
      ui::chrome_print(it, left_x + tele_icon_slot + tele_txt_pad, tele_y, font_small,
                       theme_secondary, TextAlign::CENTER_LEFT, t_str);
      const int drop_x = left_x + tele_left_w + pair_gap;
      ui::draw_icon_droplet(it, drop_x + tele_r, tele_y, tele_r, tele_icon_c, tele_sh);
      ui::chrome_print(it, drop_x + tele_icon_slot + tele_txt_pad, tele_y, font_small,
                       theme_secondary, TextAlign::CENTER_LEFT, h_str);
    } else if (has_t) {
      const int left_x = cx - (tele_left_w / 2);
      ui::draw_icon_thermometer(it, left_x + tele_r, tele_y, tele_r, tele_icon_c, tele_sh);
      ui::chrome_print(it, left_x + tele_icon_slot + tele_txt_pad, tele_y, font_small,
                       theme_secondary, TextAlign::CENTER_LEFT, t_str);
    } else {
      const int left_x = cx - (tele_right_w / 2);
      ui::draw_icon_droplet(it, left_x + tele_r, tele_y, tele_r, tele_icon_c, tele_sh);
      ui::chrome_print(it, left_x + tele_icon_slot + tele_txt_pad, tele_y, font_small,
                       theme_secondary, TextAlign::CENTER_LEFT, h_str);
    }
    grid_top = std::max(grid_top, ly.sub_hdr_y + std::max(dp_px(16), kAutoFonts.small / 2 + dp_px(10)));
  }

  // Bottom Area Switcher + Flanking Telemetry (D-112: Desk & wide rect flank Temp left / Humidity right on area_sw_y)
  const int mode_top = has_mode_bar ? ly.mode_bar_zone_top() : (ly.home_bar_y - dp_px(8));
  const int sw_bottom_gap = (!LATTER_ROUND_DISPLAY && SCREEN_H >= 480) ? dp_px(10) : dp_px(6);
  const int area_sw_y = mode_top - std::max(dp_px(18), kAutoFonts.small / 2 + sw_bottom_gap);
  const int grid_bot_gap = (!LATTER_ROUND_DISPLAY && SCREEN_H >= 480) ? dp_px(18) : dp_px(10);
  const int grid_bot = area_sw_y - std::max(dp_px(18), kAutoFonts.small / 2 + grid_bot_gap);
  {
    int sw_span = ly.safe_span(area_sw_y, dp_px(16));
    if (bottom_tele) {
      if (has_t) {
        ui::draw_icon_thermometer(it, tele_edge_pad + tele_r, area_sw_y, tele_r, tele_icon_c, tele_sh);
        ui::chrome_print(it, tele_edge_pad + tele_icon_slot + tele_txt_pad, area_sw_y, font_small,
                         theme_secondary, TextAlign::CENTER_LEFT, t_str);
      }
      if (has_h) {
        const int drop_x = SCREEN_W - tele_edge_pad - w_h - tele_txt_pad - tele_icon_slot;
        ui::draw_icon_droplet(it, drop_x + tele_r, area_sw_y, tele_r, tele_icon_c, tele_sh);
        ui::chrome_print(it, drop_x + tele_icon_slot + tele_txt_pad, area_sw_y, font_small,
                         theme_secondary, TextAlign::CENTER_LEFT, h_str);
      }
      const int max_flank = std::max(tele_left_w, tele_right_w);
      sw_span = std::min(sw_span, std::max(dp_px(100), SCREEN_W - 2 * (tele_edge_pad + max_flank + dp_px(14))));
    }
    int sw_vis_w = dp_px(140);
    if (is_fb) {
      const std::string fit_fb = fit_text_to_width_font(area_action_feedback, sw_span, font_small);
      ui::shadow_print(it, cx, area_sw_y, font_small, col_gold, TextAlign::CENTER, fit_fb.c_str());
    } else {
      const std::string area_lbl = active_area_name.empty() ? std::string("Select Area") : active_area_name;
      const int ic_sz = std::clamp(dp_px(17), 14, 26);
      const int ic_gap = dp_px(6);
      const int cs = std::max(3, dp_px(4));
      const int caret_gap = dp_px(8);
      const std::string fit_area = fit_text_to_width_font(
          area_lbl, std::max(48, sw_span - ic_sz - ic_gap - caret_gap - 2 * cs), font_small);
      int tw = 0, xo = 0, bl = 0, ath = 0;
      if (font_small != nullptr) font_small->measure(fit_area.c_str(), &tw, &xo, &bl, &ath);
      sw_vis_w = ic_sz + ic_gap + tw + caret_gap + 2 * cs;
      const int sx0 = cx - sw_vis_w / 2;
      const std::string_view area_ic = ac.area_icon.empty()
                                           ? std::string_view("mdi:map-marker")
                                           : std::string_view(ac.area_icon);
      render_mdi_icon(it, area_ic, sx0 + ic_sz / 2, area_sw_y, ic_sz, theme_secondary, true, "mdi:map-marker");
      ui::shadow_print(it, sx0 + ic_sz + ic_gap, area_sw_y, font_small, theme_secondary,
                       TextAlign::CENTER_LEFT, fit_area.c_str());
      const int caret_x = sx0 + ic_sz + ic_gap + tw + caret_gap + cs;
      const int caret_y = area_sw_y + dp_px(1);
      fast_line(it, caret_x - cs, caret_y - cs / 2, caret_x, caret_y + cs / 2, col_slate);
      fast_line(it, caret_x, caret_y + cs / 2, caret_x + cs, caret_y - cs / 2, col_slate);
    }
    const int sw_h = std::min(dp_px(32), std::max(24, (mode_top - grid_bot) - 4));
    const int sw_pad = std::max(0, (ly.min_hit_px() - sw_h + 1) / 2);
    const int sw_max_w = std::min(ly.band_safe_span(area_sw_y, sw_h, dp_px(12)), sw_span);
    const int sw_hit_w = std::max(ly.min_hit_px(),
                                  std::min(sw_max_w, std::max(std::max(dp_px(160), ly.min_hit_px() * 2),
                                                              sw_vis_w + dp_px(28))));
    frame_hits().add_centered_rect(cx, area_sw_y, sw_hit_w, sw_h,
                                   WidgetId::AREA_PICKER_PILL, kHitTap | kHitFocusSlot, 0, sw_pad);
  }

  // Viewport-solved Multi-Column Control Tile Grid (D-110/D-112: generous breathing room + sparse single-page centering)
  const int grid_cols = area_card_grid_cols_for(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_CORNER_R,
      LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  const int grid_rows = area_card_grid_rows_for(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_CORNER_R,
      LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  const int card_slots = std::min(static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage), grid_cols * grid_rows);

  int valid_cnt = 0;
  bool has_text_row = false;
  for (int i = 0; i < card_slots; ++i) {
    const auto &s = ent_slots[i];
    if (s.name.empty() && s.id.empty()) continue;
    if (s.type == "text" || s.id.empty()) {
      has_text_row = true;
    } else {
      ++valid_cnt;
    }
  }
  const bool center_sparse = (browse_total_pages <= 1) && (browse_page <= 1) &&
                             (valid_cnt > 0) && (valid_cnt < card_slots) && !has_text_row;

  const int avail_h = std::max(96, grid_bot - grid_top);
  const int row_gap = (!LATTER_ROUND_DISPLAY && SCREEN_H >= 480)
                          ? std::clamp(dp_px(14), 10, 22)
                          : std::clamp(dp_px(10), 6, 14);
  const int col_gap = (!LATTER_ROUND_DISPLAY && ly.frame.w_dp >= 420)
                          ? std::clamp(dp_px(16), 10, 24)
                          : std::clamp(dp_px(12), 8, 16);
  const int max_card_h = (!LATTER_ROUND_DISPLAY) ? dp_px(84) : dp_px(136);
  const int r_card_h = std::clamp((avail_h - (grid_rows - 1) * row_gap) / grid_rows,
                                  std::max(48, dp_px(60)), max_card_h);
  const int r_stride = r_card_h + row_gap;
  const int used_rows = center_sparse ? std::max(1, (valid_cnt + grid_cols - 1) / grid_cols) : grid_rows;
  const int used_stack_h = used_rows * r_card_h + (used_rows - 1) * row_gap;
  const int grid_y0 = grid_top + std::max(0, (avail_h - used_stack_h) / 2);
  const int side_inset = (!LATTER_ROUND_DISPLAY && ly.frame.w_dp >= 420) ? 24 : 14;
  const int max_grid_dp = (grid_cols >= 3) ? 920 : 620;
  const int total_grid_w = std::min(ly.max_content_w(max_grid_dp),
                                    ly.band_safe_span(grid_y0 + used_stack_h / 2, used_stack_h, dp_px(side_inset)));
  const int cell_w = std::max(64, (total_grid_w - (grid_cols - 1) * col_gap) / grid_cols);
  const int eff_grid_w = cell_w * grid_cols + (grid_cols - 1) * col_gap;
  const int grid_x0 = cx - eff_grid_w / 2;
  const bool wide_tile = (cell_w >= dp_px(205));

  auto draw_domain_glyph = [&](int gx, int gy, int ir, const std::string &dtype,
                               const std::string &name, const std::string &id_str,
                               bool is_on, Color fg_c) {
    if (dtype == "light") {
      ui::draw_icon_lightbulb(it, gx, gy, ir, fg_c, true, is_on);
    } else if (dtype == "cover") {
      if (is_curtain_entity(name, id_str)) {
        render_mdi_icon(it, is_on ? "mdi:curtains" : "mdi:curtains-closed",
                        gx, gy, std::max(14, 2 * ir), fg_c, true, "mdi:blinds-horizontal");
      } else {
        ui::draw_icon_blinds_slats(it, gx, gy, ir, fg_c, is_on, true);
      }
    } else if (dtype == "fan") {
      ui::draw_icon_ceiling_fan(it, gx, gy, ir, fg_c, true);
    } else if (dtype == "scene") {
      ui::draw_icon_sparkle(it, gx, gy, ir, col_gold, true);
    } else if (dtype == "climate") {
      ui::draw_icon_thermometer(it, gx, gy, ir, fg_c, true);
    } else if (dtype == "media_player") {
      ui::draw_icon_eighth_notes(it, gx, gy, ir, fg_c, true);
    } else {
      ui::draw_icon_switch_pill(it, gx, gy, ir, fg_c, is_on, true);
    }
  };

  auto draw_medallion = [&](int mx, int my, int med_r, const std::string &dtype,
                            const std::string &name, const std::string &id_str,
                            bool is_on, Color accent_c) {
    const Color med_bg = is_on ? mix_color_q8(accent_c, card_bg_on, 84) : card_bg_off;
    const Color med_brd = is_on ? accent_c : card_brd_off;
    render_glass_circle(it, mx, my, med_r, med_bg, med_brd);
    if (is_on) {
      ui::draw_aa_ring(it, static_cast<float>(mx), static_cast<float>(my),
                       static_cast<float>(med_r - 1), 1.5f, accent_c, 235);
    }
    const Color glyph_c = (dtype == "scene") ? col_gold : (is_on ? col_white : col_slate);
    draw_domain_glyph(mx, my, std::max(8, (med_r * 58) / 100), dtype, name, id_str, is_on, glyph_c);
  };

  const int card_bounce_x = edge_bounce().offset_px(
      PageId::AREA, GestureAxisLock::Horizontal, now_ms, LATTER_PANEL_PPI);
  const int card_max_pad = std::max(0, (r_stride - r_card_h - 1) / 2);
  const int card_hit_pad = std::min(card_max_pad, std::max(0, (ly.min_hit_px() - r_card_h + 1) / 2));
  bool any_card = false;
  int vis_idx = 0;

  for (int idx = 0; idx < card_slots; idx++) {
    const auto &s = ent_slots[idx];
    const std::string &raw_name = s.name;
    const std::string &id_str = s.id;
    const std::string &dtype = s.type;
    const bool is_act = s.active;
    const int level = s.level;

    if (raw_name.empty() && id_str.empty()) continue;
    any_card = true;

    const int slot_pos = center_sparse ? vis_idx : idx;
    const int row_i = slot_pos / grid_cols;
    const int col_i = slot_pos % grid_cols;
    const int y_mid = grid_y0 + row_i * r_stride + r_card_h / 2;
    const int y0 = y_mid - r_card_h / 2;
    int card_w = cell_w;
    int r_left = grid_x0 + col_i * (cell_w + col_gap) + card_bounce_x;
    if (center_sparse && used_rows == 1 && valid_cnt < grid_cols) {
      if (valid_cnt == 1 && !LATTER_ROUND_DISPLAY && wide_tile) {
        card_w = std::min(eff_grid_w, (cell_w * 5) / 4);
        r_left = cx - card_w / 2 + card_bounce_x;
      } else {
        const int row_w = valid_cnt * cell_w + (valid_cnt - 1) * col_gap;
        r_left = cx - row_w / 2 + col_i * (cell_w + col_gap) + card_bounce_x;
      }
    }
    const int r_right = r_left + card_w;

    if (dtype == "text" || id_str.empty()) {
      std::string fit_msg = fit_text_to_width_font(raw_name, std::min(ly.max_content_w(), safe_span(y_mid, 24)), font_small);
      ui::shadow_print(it, cx, y_mid, font_small, col_slate, TextAlign::CENTER, fit_msg.c_str());
      continue;
    }
    ++vis_idx;

    const std::string clean_name = strip_trailing_paren_state(raw_name);
    const bool is_scene = (dtype == "scene");
    const bool is_light = (dtype == "light");
    const bool is_inspectable =
        (is_light && ((s.caps != 0U) || (level >= 0))) ||
        ((dtype == "cover" || dtype == "fan") && ((s.caps != 0U) || (level >= 0))) ||
        (dtype == "climate") ||
        (dtype == "media_player");
    const bool has_rail = (is_light && is_inspectable) || ((dtype == "cover" || dtype == "fan") && (level >= 0));

    Color accent_c = theme_primary;
    if (is_light) accent_c = resolve_light_tile_color(s);
    else if (is_scene) accent_c = col_gold;
    else if (dtype == "fan") accent_c = kChromeFanAccent;
    else if (dtype == "cover") accent_c = kChromeCoverFill;
    else if (dtype == "climate") accent_c = col_gold;

    const Color brd_c = is_act ? accent_c : card_brd_off;
    const Color bg_c = is_act ? card_bg_on : card_bg_off;
    render_card_box(it, r_left, y0, card_w, r_card_h, bg_c, brd_c, kRadiusCardPx());

    // Build concise domain state text (Scenes omit subtitle completely — tapping is self-evident).
    char sub_buf[40] = "";
    if (is_light) {
      if (!is_act) std::snprintf(sub_buf, sizeof(sub_buf), "Off");
      else if (level >= 0 && s.has_color && wide_tile) std::snprintf(sub_buf, sizeof(sub_buf), "%d%% • Color", std::clamp(level, 0, 100));
      else if (level >= 0 && s.kelvin > 0 && wide_tile) std::snprintf(sub_buf, sizeof(sub_buf), "%d%% • %dK", std::clamp(level, 0, 100), s.kelvin);
      else if (level >= 0) std::snprintf(sub_buf, sizeof(sub_buf), "%d%%", std::clamp(level, 0, 100));
      else std::snprintf(sub_buf, sizeof(sub_buf), "On");
    } else if (dtype == "cover") {
      if (!is_act || level == 0) std::snprintf(sub_buf, sizeof(sub_buf), "Closed");
      else if (level < 0 || level >= 99) std::snprintf(sub_buf, sizeof(sub_buf), "Open");
      else std::snprintf(sub_buf, sizeof(sub_buf), wide_tile ? "%d%% Open" : "%d%%", level);
    } else if (dtype == "fan") {
      if (!is_act || level == 0) std::snprintf(sub_buf, sizeof(sub_buf), "Off");
      else if (level > 0) std::snprintf(sub_buf, sizeof(sub_buf), wide_tile ? "Running • %d%%" : "%d%%", level);
      else std::snprintf(sub_buf, sizeof(sub_buf), "On");
    } else if (dtype == "climate") {
      if (const ThermostatZoneItem *ci = find_climate_item_by_id_const(id_str)) {
        const bool c_off = eq_ascii_ci_sv(ci->mode, "off");
        const char *m_s = eq_ascii_ci_sv(ci->mode, "heat") ? "Heat"
                        : (eq_ascii_ci_sv(ci->mode, "cool") ? "Cool"
                        : ((eq_ascii_ci_sv(ci->mode, "auto") || eq_ascii_ci_sv(ci->mode, "heat_cool")) ? "Auto"
                        : (eq_ascii_ci_sv(ci->mode, "fan_only") ? "Fan"
                        : (eq_ascii_ci_sv(ci->mode, "dry") ? "Dry"
                        : (c_off ? "Off" : (is_act ? "Active" : "Idle"))))));
        if (!c_off && ci->target_temp > 0) {
          if (wide_tile) std::snprintf(sub_buf, sizeof(sub_buf), "%s • %d°", m_s, ci->target_temp);
          else std::snprintf(sub_buf, sizeof(sub_buf), "%d°", ci->target_temp);
        } else if (!std::isnan(ci->current_temp) && ci->current_temp > -40.0f && ci->current_temp < 150.0f) {
          if (wide_tile) std::snprintf(sub_buf, sizeof(sub_buf), "%s • %.0f°", m_s, ci->current_temp);
          else std::snprintf(sub_buf, sizeof(sub_buf), "%.0f°", ci->current_temp);
        } else {
          std::snprintf(sub_buf, sizeof(sub_buf), "%s", m_s);
        }
      } else if (level > 0) {
        std::snprintf(sub_buf, sizeof(sub_buf), "%d°", level);
      } else {
        std::snprintf(sub_buf, sizeof(sub_buf), is_act ? "Active" : "Off");
      }
    } else if (dtype == "media_player") {
      std::snprintf(sub_buf, sizeof(sub_buf), is_act ? "Playing" : "Idle");
    } else if (!is_scene) {
      std::snprintf(sub_buf, sizeof(sub_buf), is_act ? "On" : "Off");
    }
    const bool has_sub = (sub_buf[0] != '\0');
    const Color name_col = (is_scene || is_act) ? col_white : col_slate;
    const Color sub_col = is_act ? theme_secondary : kChromeMuted;

    if (wide_tile) {
      // Wide Control Tile (Desk 2x3, Wide 3x2, Wall/Tablet 3x3, Square 480):
      // Left glowing circular medallion + right 1-2 line name, state, optional chevron & bottom level rail.
      const int left_lo = std::max(ly.min_hit_px(), dp_px(54));
      const int left_hi = std::max(left_lo, dp_px(82));
      const int left_w = std::clamp((r_card_h * 58) / 100, left_lo, left_hi);
      const int med_cx = r_left + left_w / 2;
      const int med_r = std::clamp(r_card_h / 4, 15, std::max(15, dp_px(25)));
      draw_medallion(med_cx, y_mid, med_r, dtype, raw_name, id_str, is_act || is_scene, accent_c);

      const int r_div_x = r_left + left_w;
      if (is_inspectable) {
        const int div_h = std::min(r_card_h / 2 - dp_px(8), dp_px(26));
        fast_vline(it, r_div_x, y_mid - div_h, 2 * div_h,
                   is_act ? mix_color_q8(accent_c, card_brd_off, 140) : card_brd_off);
      }

      const int tx0 = r_div_x + dp_px(12);
      const int chev_x = r_right - dp_px(16);
      const int right_lim = is_inspectable ? (chev_x - dp_px(10)) : (r_right - dp_px(12));
      const int max_tw = std::max(48, right_lim - tx0);

      const int rail_h = std::clamp(dp_px(4), 3, 5);
      const int rail_y = y0 + r_card_h - rail_h - dp_px(7);
      const int content_bot = has_rail ? (rail_y - dp_px(4)) : (y0 + r_card_h - dp_px(8));
      const int content_top = y0 + dp_px(8);
      const int content_cy = (content_top + content_bot) / 2;
      const int content_h = std::max(20, content_bot - content_top);

      std::string lines[2];
      const bool can_wrap = (!has_sub && content_h >= 2 * font_lh + 6) ||
                            (has_sub && content_h >= 3 * font_lh + 8);
      int line_cnt = can_wrap ? ui::wrap_text_lines(clean_name, max_tw, font_small, lines, 2) : 1;
      if (line_cnt <= 1) {
        lines[0] = fit_text_to_width_font(clean_name, max_tw, font_small);
        line_cnt = 1;
      }

      if (!has_sub) {
        if (line_cnt == 1) {
          ui::shadow_print(it, tx0, content_cy, font_small, name_col, TextAlign::CENTER_LEFT, lines[0].c_str());
        } else {
          const int half_step = (font_lh + dp_px(3)) / 2;
          ui::shadow_print(it, tx0, content_cy - half_step, font_small, name_col, TextAlign::CENTER_LEFT, lines[0].c_str());
          ui::shadow_print(it, tx0, content_cy + half_step, font_small, name_col, TextAlign::CENTER_LEFT, lines[1].c_str());
        }
      } else {
        const std::string fit_sub = fit_text_to_width_font(sub_buf, max_tw, font_small);
        const int line_step = font_lh + dp_px(3);
        const int total_txt_h = (line_cnt + 1) * font_lh + line_cnt * dp_px(3);
        int ty = content_cy - total_txt_h / 2 + font_lh / 2;
        for (int li = 0; li < line_cnt; ++li) {
          ui::shadow_print(it, tx0, ty, font_small, name_col, TextAlign::CENTER_LEFT, lines[li].c_str());
          ty += line_step;
        }
        ui::shadow_print(it, tx0, ty, font_small, sub_col, TextAlign::CENTER_LEFT, fit_sub.c_str());
      }

      if (is_inspectable) {
        ui::draw_icon_chevron(it, chev_x, content_cy, std::max(5, dp_px(7)),
                              true, is_act ? col_white : col_slate, true);
      }

      if (has_rail) {
        const int rail_w = std::max(24, (r_right - dp_px(12)) - tx0);
        fill_round_rect_aa(it, tx0, rail_y, rail_w, rail_h, static_cast<float>(rail_h) * 0.5f, kChromeLightRailTrack);
        if (is_act && level > 0) {
          const int fill_w = std::max(rail_h, (rail_w * std::clamp(level, 0, 100)) / 100);
          fill_round_rect_aa(it, tx0, rail_y, fill_w, rail_h, static_cast<float>(rail_h) * 0.5f, accent_c);
        }
      }

      if (is_inspectable) {
        frame_hits().add_rect(r_left, y0, left_w, r_card_h,
                              static_cast<uint16_t>(WidgetId::AREA_CARD_TOGGLE + idx),
                              kHitTap | kHitFocusSlot, static_cast<int16_t>(idx), card_hit_pad);
        frame_hits().add_rect(r_div_x + 1, y0, std::max(8, r_right - (r_div_x + 1)), r_card_h,
                              static_cast<uint16_t>(WidgetId::AREA_CARD_TAP + idx),
                              kHitTap | kHitFocusSlot, static_cast<int16_t>(idx), card_hit_pad);
      } else {
        frame_hits().add_rect(r_left, y0, card_w, r_card_h,
                              static_cast<uint16_t>(WidgetId::AREA_CARD_TOGGLE + idx),
                              kHitTap | kHitFocusSlot, static_cast<int16_t>(idx), card_hit_pad);
      }
    } else {
      // Compact / Square Tile (Pocket 2x2, Mini 2x2, Wrist 2x2, Mobile 2x3, Remote 2x2):
      const int pad_x = std::max(6, dp_px(8));
      const int tile_cx = r_left + card_w / 2;
      const int max_tw = std::max(40, card_w - 2 * pad_x);

      if (!is_inspectable) {
        // Direct 1-tap tile (Scenes, Switches, On/Off Lights): centered medallion + centered 1-2 line name (+ On/Off)
        const int med_r = std::clamp(r_card_h / 5, 11, dp_px(18));
        const int med_cy = y0 + (has_sub ? ((r_card_h * 27) / 100) : ((r_card_h * 33) / 100));
        draw_medallion(tile_cx, med_cy, med_r, dtype, raw_name, id_str, is_act || is_scene, accent_c);

        if (!has_sub) {
          std::string lines[2];
          const int rem_h = (y0 + r_card_h - dp_px(6)) - (med_cy + med_r + dp_px(4));
          int line_cnt = (rem_h >= 2 * font_lh + 2) ? ui::wrap_text_lines(clean_name, max_tw, font_small, lines, 2) : 1;
          if (line_cnt <= 1) {
            lines[0] = fit_text_to_width_font(clean_name, max_tw, font_small);
            line_cnt = 1;
          }
          const int lbl_cy = (med_cy + med_r + y0 + r_card_h - dp_px(4)) / 2;
          if (line_cnt == 1) {
            ui::shadow_print(it, tile_cx, lbl_cy, font_small, name_col, TextAlign::CENTER, lines[0].c_str());
          } else {
            const int half_step = (font_lh + 2) / 2;
            ui::shadow_print(it, tile_cx, lbl_cy - half_step, font_small, name_col, TextAlign::CENTER, lines[0].c_str());
            ui::shadow_print(it, tile_cx, lbl_cy + half_step, font_small, name_col, TextAlign::CENTER, lines[1].c_str());
          }
        } else {
          const std::string fit_t = fit_text_to_width_font(clean_name, max_tw, font_small);
          const std::string fit_s = fit_text_to_width_font(sub_buf, max_tw, font_small);
          ui::shadow_print(it, tile_cx, y0 + (r_card_h * 60) / 100, font_small, name_col, TextAlign::CENTER, fit_t.c_str());
          ui::shadow_print(it, tile_cx, y0 + (r_card_h * 83) / 100, font_small, sub_col, TextAlign::CENTER, fit_s.c_str());
        }

        frame_hits().add_rect(r_left, y0, card_w, r_card_h,
                              static_cast<uint16_t>(WidgetId::AREA_CARD_TOGGLE + idx),
                              kHitTap | kHitFocusSlot, static_cast<int16_t>(idx), card_hit_pad);
      } else {
        // Inspectable Compact Tile: top half = glowing medallion + state (AREA_CARD_TOGGLE);
        // bottom half = entity name + right chevron + level rail (AREA_CARD_TAP).
        const int med_r = std::clamp(r_card_h / 5, 11, dp_px(17));
        const int top_cy = y0 + pad_x + med_r;
        const int med_cx = r_left + pad_x + med_r;
        draw_medallion(med_cx, top_cy, med_r, dtype, raw_name, id_str, is_act, accent_c);

        if (has_sub) {
          const int sub_max_w = std::max(24, (r_right - pad_x) - (med_cx + med_r + dp_px(4)));
          const std::string fit_s = fit_text_to_width_font(sub_buf, sub_max_w, font_small);
          ui::shadow_print(it, r_right - pad_x, top_cy, font_small, sub_col,
                           TextAlign::CENTER_RIGHT, fit_s.c_str());
        }

        const int rail_h = std::clamp(dp_px(3), 3, 4);
        const int rail_y = y0 + r_card_h - rail_h - dp_px(5);
        const int txt_top = top_cy + med_r + dp_px(4);
        const int txt_bot = has_rail ? (rail_y - dp_px(3)) : (y0 + r_card_h - dp_px(5));
        const int txt_cy = (txt_top + txt_bot) / 2;
        const int txt_avail_h = std::max(12, txt_bot - txt_top);
        const int chev_r = std::max(4, dp_px(5));
        const int chev_x = r_right - pad_x - chev_r;
        ui::draw_icon_chevron(it, chev_x, txt_cy, chev_r, true, is_act ? col_white : col_slate, true);
        const int name_max_w = std::max(32, (chev_x - chev_r - dp_px(4)) - (r_left + pad_x));
        std::string lines[2];
        int line_cnt = (txt_avail_h >= 2 * font_lh + 2) ? ui::wrap_text_lines(clean_name, name_max_w, font_small, lines, 2) : 1;
        if (line_cnt <= 1) {
          lines[0] = fit_text_to_width_font(clean_name, name_max_w, font_small);
          line_cnt = 1;
        }
        if (line_cnt == 1) {
          ui::shadow_print(it, r_left + pad_x, txt_cy, font_small, name_col, TextAlign::CENTER_LEFT, lines[0].c_str());
        } else {
          const int half_step = (font_lh + 2) / 2;
          ui::shadow_print(it, r_left + pad_x, txt_cy - half_step, font_small, name_col, TextAlign::CENTER_LEFT, lines[0].c_str());
          ui::shadow_print(it, r_left + pad_x, txt_cy + half_step, font_small, name_col, TextAlign::CENTER_LEFT, lines[1].c_str());
        }

        if (has_rail) {
          const int rail_w = std::max(20, card_w - 2 * pad_x);
          fill_round_rect_aa(it, r_left + pad_x, rail_y, rail_w, rail_h,
                             static_cast<float>(rail_h) * 0.5f, kChromeLightRailTrack);
          if (is_act && level > 0) {
            const int fill_w = std::max(rail_h, (rail_w * std::clamp(level, 0, 100)) / 100);
            fill_round_rect_aa(it, r_left + pad_x, rail_y, fill_w, rail_h,
                               static_cast<float>(rail_h) * 0.5f, accent_c);
          }
        }

        // Disjoint full-width top/bottom split so both targets strictly meet >= 7.0 mm width & >= 5.5 mm height floors.
        const int top_h = std::max(24, r_card_h / 2);
        const int bot_y0 = y0 + top_h + 1;
        const int bot_h = std::max(24, (y0 + r_card_h) - bot_y0);
        const int sub_pad = std::min(card_max_pad, std::max(0, (ly.min_row_hit_px() - std::min(top_h, bot_h) + 1) / 2));
        frame_hits().add_rect(r_left, y0, card_w, top_h,
                              static_cast<uint16_t>(WidgetId::AREA_CARD_TOGGLE + idx),
                              kHitTap | kHitFocusSlot, static_cast<int16_t>(idx), sub_pad);
        frame_hits().add_rect(r_left, bot_y0, card_w, bot_h,
                              static_cast<uint16_t>(WidgetId::AREA_CARD_TAP + idx),
                              kHitTap | kHitFocusSlot, static_cast<int16_t>(idx), sub_pad);
      }
    }
  }

  if (!any_card) {
    render_empty_state(it, cx, (grid_top + grid_bot) / 2, "No controls in this Area", font_small, col_slate);
  }

  render_area_bottom_dock(area_domain_filter);
}

}  // namespace latter_ui
