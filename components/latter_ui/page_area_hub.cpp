#include "ui_pages.h"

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

const char *area_category_title(const std::string &cat) noexcept {
  if (cat == "scene") return "Lighting Scenes";
  if (cat == "light") return "Lights";
  if (cat == "cover") return "Blinds & Curtains";
  if (cat == "fan") return "Fans";
  if (cat == "switch") return "Switches & Outlets";
  if (cat == "climate") return "Climate & Thermostats";
  if (cat == "media") return "Area Media";
  return "All Controls";
}

const char *area_category_mdi(const std::string &cat) noexcept {
  if (cat == "scene") return "mdi:creation";
  if (cat == "light") return "mdi:lightbulb";
  if (cat == "cover") return "mdi:blinds-horizontal";
  if (cat == "fan") return "mdi:fan";
  if (cat == "switch") return "mdi:toggle-switch";
  if (cat == "climate") return "mdi:thermostat";
  if (cat == "media") return "mdi:speaker";
  return "mdi:view-grid";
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
  const std::string &cat = mc->cats[g_idx];
  if (cat == "scene") {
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

  // Helper: Unified Area Category Mode Bar (D-108 / Q3):
  //   - <= 1 category: hide bar completely
  //   - <= dock_slot_count: direct 1:1 tabs
  //   - > dock_slot_count: top N-1 categories + More overflow sheet
  std::string cats[8];
  const int cat_count = collect_area_categories(cats);
  const bool has_mode_bar = (cat_count > 1);
  const int max_bar_slots = std::clamp(ly.dock_slot_count, 4, kMaxDockSlots);
  const bool has_more_overflow = (cat_count > max_bar_slots);

  auto render_area_bottom_dock = [&](const std::string &active_domain) {
    if (!has_mode_bar) return;
    int active_global_idx = 0;
    for (int i = 0; i < cat_count; i++) {
      if (cats[i] == active_domain) {
        active_global_idx = i;
        break;
      }
    }
    const int bar_slots = has_more_overflow ? max_bar_slots : cat_count;
    const int more_slot = has_more_overflow ? (max_bar_slots - 1) : -1;
    const int vis_active = (has_more_overflow && active_global_idx >= more_slot)
                               ? more_slot
                               : active_global_idx;
    area_cat_dock_page() = 0;
    AreaModeIconCtx ic{cats, cat_count, more_slot};
    ui::mode_bar(it, cx, bar_slots, vis_active, 0,
                 theme_primary, col_white, draw_area_mode_icon, &ic);
  };

  // ===========================================================================
  // SUBPAGE 3: MORE CATEGORIES OVERFLOW SHEET (D-108 / Q3)
  // ===========================================================================
  if (area_subpage == AreaSubpage::MORE_CATEGORIES) {
    render_page_header(it, cx, "MORE CATEGORIES", font_small);
    const int start_i = has_more_overflow ? (max_bar_slots - 1) : 0;
    const int over_cnt = std::max(0, cat_count - start_i);
    const ContentBand cb = ly.content_band(/*has_mode_bar=*/false, /*has_sub_hdr=*/false, /*has_back_btn=*/true);
    if (over_cnt <= 0) {
      render_empty_state(it, cx, cb.mid_y(), "No extra categories", font_small, col_slate);
    } else {
      const int row_gap = std::clamp(dp_px(8), 5, 12);
      const int row_h = std::clamp((cb.height() - (over_cnt - 1) * row_gap) / over_cnt,
                                   std::max(44, ly.min_hit_px()), dp_px(64));
      const int total_h = over_cnt * row_h + (over_cnt - 1) * row_gap;
      const int y0 = cb.top + std::max(0, (cb.height() - total_h) / 2);
      const int top_cy = y0 + row_h / 2;
      const int bot_cy = y0 + (over_cnt - 1) * (row_h + row_gap) + row_h / 2;
      const int row_w = ui::compute_uniform_stack_w(top_cy, bot_cy, row_h, ly.max_content_w(440), 16);
      for (int k = 0; k < over_cnt; ++k) {
        const int g_idx = start_i + k;
        const std::string &cat = cats[g_idx];
        const bool is_act = (cat == area_domain_filter);
        const int ry_c = y0 + k * (row_h + row_gap) + row_h / 2;
        ui::list_row(it, cx, ry_c, row_w, row_h,
                     area_category_title(cat), nullptr,
                     is_act ? card_bg_on : card_bg_off,
                     is_act ? theme_primary : card_brd_off,
                     is_act ? theme_primary : col_white, col_slate,
                     font_small,
                     static_cast<uint16_t>(WidgetId::AREA_MORE_CAT_BASE + k),
                     kHitTap | kHitFocusSlot, static_cast<int16_t>(g_idx),
                     area_category_mdi(cat));
      }
    }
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
        const int seg_h = std::max(30, dp_px(32));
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
        const int top_y = show_seg_toggle ? (ly.sub_hdr_y + dp_px(30)) : (ly.hdr_y + dp_px(26));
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
  // SUBPAGE 1 / AREAS MODE: AREA SWITCHER LIST
  // ===========================================================================
  if (area_subpage == AreaSubpage::PICKER || area_browse_mode == "areas") {
    render_page_header(it, cx, "SELECT AREA", font_small);

    const auto *list_slots = rs.slots_for(latter_rpc::SlotChannel::AREA_LIST);
    const int list_page = rs.slot_page[static_cast<size_t>(latter_rpc::SlotChannel::AREA_LIST)];
    const int list_total_pages = rs.slot_total_pages[static_cast<size_t>(latter_rpc::SlotChannel::AREA_LIST)];
    const int bounce_y = edge_bounce().offset_px(
        PageId::AREA, GestureAxisLock::Vertical, now_ms, LATTER_PANEL_PPI);

    const int per_pg = std::clamp(ly.list_rows, 4, kMaxListSlots);
    for (int i = 0; i < per_pg; i++) {
      const auto &s = list_slots[i];
      if (s.name.empty() && s.id.empty()) continue;
      const int y_mid = ly.list_row_y(i) + bounce_y;
      const bool is_act = s.active || (!s.id.empty() && s.id == rs.area.active_area_id);
      const Color brd_c = is_act ? theme_primary : card_brd_off;
      const Color txt_c = is_act ? theme_primary : col_white;
      const int area_l = ly.list_card_left;
      const int area_w = ly.list_card_w;
      const int area_h = ly.list_h;
      render_card_box(it, area_l, y_mid - area_h / 2, area_w, area_h,
                      is_act ? card_bg_on : card_bg_off, brd_c, kRadiusCardPx());
      frame_hits().add_centered_rect(cx, y_mid, area_w, area_h,
                                     static_cast<uint16_t>(WidgetId::LIST_SLOT_BASE + i),
                                     kHitTap | kHitFocusSlot, static_cast<int16_t>(i));
      const int dot_x = area_l + dp_px(19);
      if (is_act) {
        fast_filled_circle_aa(it, dot_x, y_mid, std::max(4, dp_px(6)), theme_primary);
      } else {
        fast_circle_aa(it, dot_x, y_mid, static_cast<float>(std::max(4, dp_px(5))), col_slate, 1.5f);
      }
      std::string fit_n = fit_text_to_width_font(s.name, std::max(48, area_w - dp_px(54)), font_small);
      ui::shadow_print(it, area_l + dp_px(37), y_mid, font_small, txt_c, TextAlign::CENTER_LEFT, fit_n.c_str());
    }

    if (list_total_pages > 1) {
      render_vertical_page_pips(it, list_page > 1, list_page < list_total_pages, col_bg, col_white);
    }

    const bool hide_picker_back = rs.area.active_area_id.empty() &&
                                  !persisted_prefs().home_screen_enabled &&
                                  is_on_anchor_root(rs, persisted_prefs());
    if (!hide_picker_back) {
      render_back_button(it, cx, font_small, ly.back_y, "< Back");
    }
    return;
  }

  // ===========================================================================
  // SUBPAGE 0: MAIN AREA CONTROL (HEADER + TELEMETRY + RESPONSIVE 3/4/6/8 CARDS + DOCK)
  // ===========================================================================
  const std::string hdr = active_area_name.empty() ? std::string("AREA CONTROL") : to_ascii_upper(active_area_name);
  const int max_hdr_w = std::min(dp_px(250), ly.safe_span(ly.hdr_y, dp_px(26)));
  std::string fit_hdr = fit_text_to_width_font(hdr, max_hdr_w, font_small);
  render_page_header(it, cx, fit_hdr.c_str(), font_small);
  {
    // Subtle downward caret right of the active Area name indicating tappable Area switcher.
    int hw = 0, hx = 0, hb = 0, hh = 0;
    font_small->measure(fit_hdr.c_str(), &hw, &hx, &hb, &hh);
    const int caret_x = cx + hw / 2 + dp_px(9);
    const int caret_y = ly.hdr_y + dp_px(1);
    const int cs = std::max(3, dp_px(4));
    fast_line(it, caret_x - cs, caret_y - cs / 2, caret_x, caret_y + cs / 2, col_slate);
    fast_line(it, caret_x, caret_y + cs / 2, caret_x + cs, caret_y - cs / 2, col_slate);
  }
  const int hdr_hit_w = std::min(ly.safe_span(ly.hdr_y, dp_px(12)),
                                 std::max(dp_px(240), ly.min_hit_px() * 2));
  const int hdr_hit_h = dp_px(36);
  const int hdr_hit_pad = std::max(0, (ly.min_hit_px() - hdr_hit_h + 1) / 2);
  frame_hits().add_centered_rect(cx, ly.hdr_y, hdr_hit_w, hdr_hit_h,
                                 WidgetId::AREA_PICKER_PILL, kHitTap | kHitFocusSlot, 0, hdr_hit_pad);

  if (is_fb) {
    std::string fit_fb = fit_text_to_width_font(area_action_feedback, std::min(dp_px(280), ly.safe_span(ly.sub_hdr_y, dp_px(18))), font_small);
    render_sub_header(it, cx, fit_fb.c_str(), font_small, theme_secondary);
  } else if (!std::isnan(area_temp) || !std::isnan(area_humidity)) {
    const int tele_y = ly.sub_hdr_y;
    const Color icon_c = kChromeTeleIce;
    const bool tele_sh = backdrop_active();
    const int tr = std::max(6, dp_px(8));
    const int icon_slot = 2 * tr;
    const int txt_pad = dp_px(5);
    const int pair_gap = dp_px(22);

    char t_str[16] = "", h_str[16] = "";
    int w_t = 0, w_h = 0, x_off = 0, base = 0, th = 0;
    const bool has_t = !std::isnan(area_temp);
    const bool has_h = !std::isnan(area_humidity);
    if (has_t) {
      std::snprintf(t_str, sizeof(t_str), "%.0f°", area_temp);
      font_small->measure(t_str, &w_t, &x_off, &base, &th);
    }
    if (has_h) {
      std::snprintf(h_str, sizeof(h_str), "%.0f%%", area_humidity);
      font_small->measure(h_str, &w_h, &x_off, &base, &th);
    }

    if (has_t && has_h) {
      const int total_w = icon_slot + txt_pad + w_t + pair_gap + icon_slot + txt_pad + w_h;
      const int left_x = cx - (total_w / 2);
      ui::draw_icon_thermometer(it, left_x + tr, tele_y, tr, icon_c, tele_sh);
      ui::chrome_print(it, left_x + icon_slot + txt_pad, tele_y, font_small, theme_secondary, TextAlign::CENTER_LEFT, t_str);
      const int drop_x = left_x + icon_slot + txt_pad + w_t + pair_gap;
      ui::draw_icon_droplet(it, drop_x + tr, tele_y, tr, icon_c, tele_sh);
      ui::chrome_print(it, drop_x + icon_slot + txt_pad, tele_y, font_small, theme_secondary, TextAlign::CENTER_LEFT, h_str);
    } else if (has_t) {
      const int total_w = icon_slot + txt_pad + w_t;
      const int left_x = cx - (total_w / 2);
      ui::draw_icon_thermometer(it, left_x + tr, tele_y, tr, icon_c, tele_sh);
      ui::chrome_print(it, left_x + icon_slot + txt_pad, tele_y, font_small, theme_secondary, TextAlign::CENTER_LEFT, t_str);
    } else {
      const int total_w = icon_slot + txt_pad + w_h;
      const int left_x = cx - (total_w / 2);
      ui::draw_icon_droplet(it, left_x + tr, tele_y, tr, icon_c, tele_sh);
      ui::chrome_print(it, left_x + icon_slot + txt_pad, tele_y, font_small, theme_secondary, TextAlign::CENTER_LEFT, h_str);
    }
  } else {
    render_sub_header(it, cx, area_category_title(area_domain_filter), font_small, col_slate);
  }

  // Viewport-solved 1-col (3/4) or 2-col (6/8) responsive card grid inside ContentBand (D-108 / Q11)
  const auto *ent_slots = rs.slots_for(latter_rpc::SlotChannel::AREA_ENTITIES);
  const int browse_page = rs.slot_page[static_cast<size_t>(latter_rpc::SlotChannel::AREA_ENTITIES)];
  const int browse_total_pages = rs.slot_total_pages[static_cast<size_t>(latter_rpc::SlotChannel::AREA_ENTITIES)];
  const int grid_cols = area_card_grid_cols_for(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_CORNER_R,
      LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  const int grid_rows = area_card_grid_rows_for(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_CORNER_R,
      LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
  const int card_slots = std::min(static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage), grid_cols * grid_rows);

  const ContentBand cb = ly.content_band(/*has_mode_bar=*/has_mode_bar, /*has_sub_hdr=*/true, /*has_back_btn=*/false);
  const int row_gap = std::clamp(dp_px(8), 5, 12);
  const int r_card_h = std::clamp((cb.height() - (grid_rows - 1) * row_gap) / grid_rows,
                                  std::max(44, dp_px(54)), dp_px(94));
  const int r_stride = r_card_h + row_gap;
  const int stack_h = grid_rows * r_card_h + (grid_rows - 1) * row_gap;
  const int grid_y0 = cb.top + std::max(0, (cb.height() - stack_h) / 2);
  const int top_cy = grid_y0 + r_card_h / 2;
  const int bot_cy = grid_y0 + (grid_rows - 1) * r_stride + r_card_h / 2;
  const int pips_inset = (browse_total_pages > 1) ? 24 : 14;
  const int col_gap = dp_px(14);
  const int total_grid_w = (grid_cols >= 2)
      ? std::min(ly.max_content_w(980), ly.band_safe_span(cb.mid_y(), stack_h, dp_px(pips_inset)))
      : ui::compute_uniform_stack_w(top_cy, bot_cy, r_card_h, ly.max_content_w(520), pips_inset);
  const int cell_w = (grid_cols >= 2) ? ((total_grid_w - col_gap) / 2) : total_grid_w;
  const int grid_x0 = cx - total_grid_w / 2;
  const int card_ir = ui::card_icon_r(r_card_h);

  auto draw_tall_card_icon = [&](int gx, int gy, const std::string &dtype,
                                 const std::string &name, const std::string &id_str,
                                 bool is_on, Color fg_c) {
    if (dtype == "light") {
      ui::draw_icon_lightbulb(it, gx, gy, card_ir, is_on ? col_gold : fg_c, true, is_on);
    } else if (dtype == "cover") {
      const Color cov_c = is_on ? theme_primary : fg_c;
      if (is_curtain_entity(name, id_str)) {
        render_mdi_icon(it, is_on ? "mdi:curtains" : "mdi:curtains-closed",
                        gx, gy, std::max(16, 2 * card_ir), cov_c, true, "mdi:blinds-horizontal");
      } else {
        ui::draw_icon_blinds_slats(it, gx, gy, card_ir, cov_c, is_on, true);
      }
    } else if (dtype == "fan") {
      const Color fan_c = is_on ? kChromeFanAccent : fg_c;
      ui::draw_icon_ceiling_fan(it, gx, gy, card_ir, fan_c, true);
    } else if (dtype == "scene") {
      ui::draw_icon_sparkle(it, gx, gy, card_ir, col_gold, true);
    } else if (dtype == "climate") {
      ui::draw_icon_thermometer(it, gx, gy, card_ir, is_on ? col_gold : fg_c, true);
    } else if (dtype == "media_player") {
      ui::draw_icon_eighth_notes(it, gx, gy, card_ir, theme_primary, true);
    } else {
      const Color sw_c = is_on ? theme_primary : fg_c;
      ui::draw_icon_switch_pill(it, gx, gy, card_ir, sw_c, is_on, true);
    }
  };

  const int card_bounce_y = edge_bounce().offset_px(
      PageId::AREA, GestureAxisLock::Vertical, now_ms, LATTER_PANEL_PPI);
  const int card_max_pad = std::max(0, (r_stride - r_card_h - 1) / 2);
  const int card_hit_pad = std::min(card_max_pad, std::max(0, (ly.min_hit_px() - r_card_h + 1) / 2));
  bool any_card = false;

  for (int idx = 0; idx < card_slots; idx++) {
    const auto &s = ent_slots[idx];
    const std::string &raw_name = s.name;
    const std::string &id_str = s.id;
    const std::string &dtype = s.type;
    const bool is_act = s.active;
    const int level = s.level;

    if (raw_name.empty() && id_str.empty()) continue;
    any_card = true;

    const int row_i = idx / grid_cols;
    const int col_i = idx % grid_cols;
    const int y_mid = grid_y0 + row_i * r_stride + r_card_h / 2 + card_bounce_y;
    const int r_left = grid_x0 + col_i * (cell_w + col_gap);
    const int r_right = r_left + cell_w;

    if (dtype == "text" || id_str.empty()) {
      std::string fit_msg = fit_text_to_width_font(raw_name, std::min(ly.max_content_w(), safe_span(y_mid, 24)), font_small);
      ui::shadow_print(it, cx, y_mid, font_small, col_slate, TextAlign::CENTER, fit_msg.c_str());
      continue;
    }

    std::string clean_name = strip_trailing_paren_state(raw_name);
    const int left_w = std::clamp(r_card_h, std::max(ly.min_hit_px(), dp_px(50)), dp_px(76));
    const int r_div_x = r_left + left_w;
    const int title_dy = std::min(r_card_h / 4, dp_px(11));
    const int sub_dy = std::min(r_card_h / 4 + dp_px(1), dp_px(13));

    // ---- 1. Light Card (Q9: 2-Zone True-Color Tile or Clean On/Off Toggle Card) ----
    if (dtype == "light") {
      const bool is_rich_light = (s.caps != 0U) || (level >= 0);
      const UiColor live_col = resolve_light_tile_color(s);
      const UiColor brd_c = is_act ? live_col : card_brd_off;
      const UiColor bg_c = is_act ? card_bg_on : card_bg_off;
      render_card_box(it, r_left, y_mid - r_card_h / 2, cell_w, r_card_h, bg_c, brd_c, kRadiusCardPx());

      if (!is_rich_light) {
        // On/Off-only relay light: clean full-card toggle with right ui::toggle_switch
        const int ic_cx = r_left + dp_px(24);
        ui::draw_icon_lightbulb(it, ic_cx, y_mid, card_ir, is_act ? col_gold : col_slate, true, is_act);
        const int sw_cx = r_right - dp_px(28);
        ui::toggle_switch(it, sw_cx, y_mid, is_act, theme_primary);
        const int txt_x = ic_cx + card_ir + dp_px(12);
        const int max_tw = std::max(48, (sw_cx - dp_px(26)) - txt_x);
        const std::string fit_t = fit_text_to_width_font(clean_name, max_tw, font_small);
        ui::shadow_print(it, txt_x, y_mid - title_dy, font_small, is_act ? col_white : col_slate,
                         TextAlign::CENTER_LEFT, fit_t.c_str());
        ui::shadow_print(it, txt_x, y_mid + sub_dy, font_small, is_act ? theme_secondary : kChromeMuted,
                         TextAlign::CENTER_LEFT, is_act ? "On" : "Off");
        frame_hits().add_rect(r_left, y_mid - r_card_h / 2, cell_w, r_card_h,
                              static_cast<uint16_t>(WidgetId::AREA_CARD_TOGGLE + idx),
                              kHitTap | kHitFocusSlot, static_cast<int16_t>(idx), card_hit_pad);
        continue;
      }

      // 2-Zone True-Color Tile Card:
      // Left Zone: glowing circular Power Medallion (AREA_CARD_TOGGLE + idx)
      const int med_cx = r_left + left_w / 2;
      const int med_r = std::clamp(r_card_h / 3, 14, dp_px(23));
      const UiColor med_bg = is_act ? mix_color_q8(live_col, card_bg_on, 84) : card_bg_off;
      render_glass_circle(it, med_cx, y_mid, med_r, med_bg, brd_c);
      if (is_act) {
        ui::draw_aa_ring(it, static_cast<float>(med_cx), static_cast<float>(y_mid),
                         static_cast<float>(med_r - 1), 1.5f, live_col, 235);
      }
      ui::draw_icon_lightbulb(it, med_cx, y_mid, std::max(8, med_r * 58 / 100),
                              is_act ? col_white : col_slate, true, is_act);

      const int div_h = std::min(r_card_h / 2 - dp_px(6), dp_px(20));
      fast_vline(it, r_div_x, y_mid - div_h, 2 * div_h, is_act ? mix_color_q8(live_col, card_brd_off, 140) : card_brd_off);

      // Right Zone: title + "78% • 2700K/Color" + right › + bottom live-color brightness rail (AREA_CARD_TAP + idx)
      const int tx0 = r_div_x + dp_px(12);
      const int chev_x = r_right - dp_px(16);
      const int max_tw = std::max(56, (chev_x - dp_px(12)) - tx0);
      const std::string fit_t = fit_text_to_width_font(clean_name, max_tw, font_small);
      const int rail_h = std::clamp(dp_px(4), 3, 5);
      const int rail_y = y_mid + r_card_h / 2 - rail_h - dp_px(5);
      const int txt_shift = dp_px(3);
      ui::shadow_print(it, tx0, y_mid - title_dy - txt_shift, font_small, is_act ? col_white : col_slate,
                       TextAlign::CENTER_LEFT, fit_t.c_str());

      char sub_buf[40];
      if (!is_act) {
        std::snprintf(sub_buf, sizeof(sub_buf), "Off");
      } else if (level >= 0 && s.has_color) {
        std::snprintf(sub_buf, sizeof(sub_buf), "%d%%  •  Color", std::clamp(level, 0, 100));
      } else if (level >= 0 && s.kelvin > 0) {
        std::snprintf(sub_buf, sizeof(sub_buf), "%d%%  •  %dK", std::clamp(level, 0, 100), s.kelvin);
      } else if (level >= 0) {
        std::snprintf(sub_buf, sizeof(sub_buf), "%d%%", std::clamp(level, 0, 100));
      } else {
        std::snprintf(sub_buf, sizeof(sub_buf), "On");
      }
      const std::string fit_sub = fit_text_to_width_font(sub_buf, max_tw, font_small);
      ui::shadow_print(it, tx0, y_mid + sub_dy - txt_shift - dp_px(1), font_small,
                       is_act ? theme_secondary : kChromeMuted, TextAlign::CENTER_LEFT, fit_sub.c_str());

      ui::draw_icon_chevron(it, chev_x, y_mid - dp_px(2), std::max(5, dp_px(7)),
                            true, is_act ? col_white : col_slate, true);

      const int rail_w = std::max(24, (r_right - dp_px(12)) - tx0);
      fill_round_rect_aa(it, tx0, rail_y, rail_w, rail_h, static_cast<float>(rail_h) * 0.5f, kChromeLightRailTrack);
      if (is_act && level > 0) {
        const int fill_w = std::max(rail_h, (rail_w * std::clamp(level, 0, 100)) / 100);
        fill_round_rect_aa(it, tx0, rail_y, fill_w, rail_h, static_cast<float>(rail_h) * 0.5f, live_col);
      }

      frame_hits().add_rect(r_left, y_mid - r_card_h / 2, left_w, r_card_h,
                            static_cast<uint16_t>(WidgetId::AREA_CARD_TOGGLE + idx),
                            kHitTap | kHitFocusSlot, static_cast<int16_t>(idx), card_hit_pad);
      frame_hits().add_rect(r_div_x + 1, y_mid - r_card_h / 2, std::max(8, r_right - (r_div_x + 1)), r_card_h,
                            static_cast<uint16_t>(WidgetId::AREA_CARD_TAP + idx),
                            kHitTap | kHitFocusSlot, static_cast<int16_t>(idx), card_hit_pad);
      continue;
    }

    // ---- 2. Non-Light Cards (Cover / Fan / Climate / Switch / Scene / Media) ----
    const bool has_slider = (dtype == "cover" || dtype == "fan") && (level >= 0);
    const bool is_switch = (dtype == "switch" || dtype == "input_boolean");
    const Color brd_c = is_act ? theme_primary : card_brd_off;
    const Color bg_c = is_act ? card_bg_on : card_bg_off;
    render_card_box(it, r_left, y_mid - r_card_h / 2, cell_w, r_card_h, bg_c, brd_c, kRadiusCardPx());

    draw_tall_card_icon(r_left + left_w / 2, y_mid, dtype, raw_name, id_str, is_act, is_act ? col_white : col_slate);
    const int div_h = std::min(r_card_h / 2 - dp_px(6), dp_px(20));
    fast_vline(it, r_div_x, y_mid - div_h, 2 * div_h, brd_c);

    const int tx0 = r_div_x + dp_px(12);
    const int right_reserve = is_switch ? dp_px(54) : ((has_slider || dtype == "climate" || dtype == "media_player") ? dp_px(26) : dp_px(12));
    const int max_tw = std::max(56, (r_right - right_reserve) - tx0);
    const std::string fit_title = fit_text_to_width_font(clean_name, max_tw, font_small);
    const int txt_shift = has_slider ? dp_px(3) : 0;
    ui::shadow_print(it, tx0, y_mid - title_dy - txt_shift, font_small,
                     is_act ? col_white : col_slate, TextAlign::CENTER_LEFT, fit_title.c_str());

    char sub_buf[40];
    if (dtype == "cover") {
      const bool is_curt = is_curtain_entity(raw_name, id_str);
      const char *kind_s = is_curt ? "Curtains" : "Blinds";
      if (!is_act || level == 0) std::snprintf(sub_buf, sizeof(sub_buf), "%s  •  Closed", kind_s);
      else if (level < 0 || level >= 99) std::snprintf(sub_buf, sizeof(sub_buf), "%s  •  Open", kind_s);
      else std::snprintf(sub_buf, sizeof(sub_buf), "%s  •  %d%% Open", kind_s, level);
    } else if (dtype == "fan") {
      if (!is_act || level == 0) std::snprintf(sub_buf, sizeof(sub_buf), "Off");
      else if (level > 0) std::snprintf(sub_buf, sizeof(sub_buf), "Running  •  %d%%", level);
      else std::snprintf(sub_buf, sizeof(sub_buf), "Running");
    } else if (dtype == "climate") {
      if (const ThermostatZoneItem *ci = find_climate_item_by_id_const(id_str)) {
        const bool c_off = eq_ascii_ci_sv(ci->mode, "off");
        const char *m_s = eq_ascii_ci_sv(ci->mode, "heat") ? "Heating"
                        : (eq_ascii_ci_sv(ci->mode, "cool") ? "Cooling"
                        : ((eq_ascii_ci_sv(ci->mode, "auto") || eq_ascii_ci_sv(ci->mode, "heat_cool")) ? "Auto"
                        : (eq_ascii_ci_sv(ci->mode, "fan_only") ? "Fan"
                        : (eq_ascii_ci_sv(ci->mode, "dry") ? "Dry"
                        : (c_off ? "Off" : (is_act ? "Active" : "Idle"))))));
        if (!c_off && ci->target_temp > 0) {
          std::snprintf(sub_buf, sizeof(sub_buf), "%s  •  %d°", m_s, ci->target_temp);
        } else if (!std::isnan(ci->current_temp) && ci->current_temp > -40.0f && ci->current_temp < 150.0f) {
          std::snprintf(sub_buf, sizeof(sub_buf), "%s  •  %.0f°", m_s, ci->current_temp);
        } else {
          std::snprintf(sub_buf, sizeof(sub_buf), "%s", m_s);
        }
      } else if (level > 0) {
        std::snprintf(sub_buf, sizeof(sub_buf), "%s  •  %d°", is_act ? "Active" : "Idle", level);
      } else {
        std::snprintf(sub_buf, sizeof(sub_buf), is_act ? "Active" : "Off");
      }
    } else if (dtype == "scene") {
      std::snprintf(sub_buf, sizeof(sub_buf), "Tap to Activate");
    } else if (dtype == "media_player") {
      std::snprintf(sub_buf, sizeof(sub_buf), is_act ? "Playing  •  Open Music" : "Idle  •  Open Music");
    } else {
      std::snprintf(sub_buf, sizeof(sub_buf), is_act ? "On" : "Off");
    }
    const std::string fit_sub = fit_text_to_width_font(sub_buf, max_tw, font_small);
    ui::shadow_print(it, tx0, y_mid + sub_dy - txt_shift, font_small,
                     is_act ? theme_secondary : kChromeMuted, TextAlign::CENTER_LEFT, fit_sub.c_str());

    if (is_switch) {
      ui::toggle_switch(it, r_right - dp_px(28), y_mid, is_act, theme_primary);
    } else if (has_slider || dtype == "climate" || dtype == "media_player") {
      ui::draw_icon_chevron(it, r_right - dp_px(16), y_mid - (has_slider ? dp_px(2) : 0),
                            std::max(5, dp_px(7)), true, is_act ? col_white : col_slate, true);
    }

    if (has_slider) {
      const int rail_h = std::clamp(dp_px(4), 3, 5);
      const int rail_y = y_mid + r_card_h / 2 - rail_h - dp_px(5);
      const int rail_w = std::max(24, (r_right - dp_px(12)) - tx0);
      fill_round_rect_aa(it, tx0, rail_y, rail_w, rail_h, static_cast<float>(rail_h) * 0.5f, kChromeLightRailTrack);
      if (is_act && level > 0) {
        const Color rail_c = (dtype == "cover") ? kChromeCoverFill : kChromeFanFill;
        const int fill_w = std::max(rail_h, (rail_w * std::clamp(level, 0, 100)) / 100);
        fill_round_rect_aa(it, tx0, rail_y, fill_w, rail_h, static_cast<float>(rail_h) * 0.5f, rail_c);
      }
    }

    frame_hits().add_rect(r_left, y_mid - r_card_h / 2, left_w, r_card_h,
                          static_cast<uint16_t>(WidgetId::AREA_CARD_TOGGLE + idx),
                          kHitTap | kHitFocusSlot, static_cast<int16_t>(idx), card_hit_pad);
    frame_hits().add_rect(r_div_x + 1, y_mid - r_card_h / 2, std::max(8, r_right - (r_div_x + 1)), r_card_h,
                          static_cast<uint16_t>(WidgetId::AREA_CARD_TAP + idx),
                          kHitTap | kHitFocusSlot, static_cast<int16_t>(idx), card_hit_pad);
  }

  if (!any_card) {
    render_empty_state(it, cx, cb.mid_y(), "No controls in this Area", font_small, col_slate);
  }

  if (browse_total_pages > 1) {
    render_vertical_page_pips(it, browse_page > 1, browse_page < browse_total_pages,
                              col_bg, col_white, has_mode_bar ? ly.mode_bar_zone_top() : (SCREEN_H - dp_px(16)));
  }

  render_area_bottom_dock(area_domain_filter);
}

}  // namespace latter_ui
