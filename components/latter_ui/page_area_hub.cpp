#include "ui_pages.h"
#include "ui_app_module.h"
#include "ui_control_grid.h"
#include "ui_tile_grid.h"
#include "touch_dispatch_internal.h"
#include "latter_actions.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace latter_ui {
using namespace latter_core;

namespace {

bool contains_icase_sv(std::string_view hay, std::string_view needle) noexcept {
  if (needle.empty() || hay.size() < needle.size()) return false;
  const size_t limit = hay.size() - needle.size();
  for (size_t i = 0; i <= limit; ++i) {
    size_t j = 0;
    for (; j < needle.size(); ++j) {
      const auto hc = static_cast<unsigned char>(hay[i + j]);
      const auto nc = static_cast<unsigned char>(needle[j]);
      if (std::tolower(hc) != std::tolower(nc)) break;
    }
    if (j == needle.size()) return true;
  }
  return false;
}

bool is_curtain_entity(std::string_view name, std::string_view id_str) noexcept {
  return contains_icase_sv(name, "curtain") || contains_icase_sv(id_str, "curtain") ||
         contains_icase_sv(name, "drape") || contains_icase_sv(id_str, "drape") ||
         contains_icase_sv(name, "sheer") || contains_icase_sv(id_str, "sheer");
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

struct AreaEntityIconCtx {
  const BrowseSlotItem *slot{nullptr};
  UiColor col_gold{UiColor::WHITE};
};

void draw_area_entity_tile_icon(Rgb565Surface &it, int gx, int gy, int ir,
                                UiColor fg_c, bool sh, void *user_ctx) {
  const auto *ec = static_cast<const AreaEntityIconCtx *>(user_ctx);
  if (ec == nullptr || ec->slot == nullptr) return;
  const auto &s = *ec->slot;
  const std::string &dtype = s.type;
  const bool is_on = s.active;
  const int icon_px = std::max(14, 2 * ir);
  if (dtype == "light") {
    render_mdi_icon(it, is_on ? "mdi:lightbulb-on" : "mdi:lightbulb-outline",
                    gx, gy, icon_px, fg_c, sh, "mdi:lightbulb");
  } else if (dtype == "cover") {
    if (is_curtain_entity(s.name, s.id)) {
      render_mdi_icon(it, is_on ? "mdi:curtains" : "mdi:curtains-closed",
                      gx, gy, icon_px, fg_c, sh, "mdi:blinds-horizontal");
    } else {
      render_mdi_icon(it, is_on ? "mdi:blinds-open" : "mdi:blinds-horizontal-closed",
                      gx, gy, icon_px, fg_c, sh, "mdi:blinds-horizontal");
    }
  } else if (dtype == "fan") {
    render_mdi_icon(it, "mdi:fan", gx, gy, icon_px, fg_c, sh);
  } else if (dtype == "scene") {
    render_mdi_icon(it, "mdi:creation", gx, gy, icon_px, ec->col_gold, sh, "mdi:star-four-points");
  } else if (dtype == "climate") {
    render_mdi_icon(it, "mdi:thermometer", gx, gy, icon_px, fg_c, sh);
  } else if (dtype == "media_player") {
    render_mdi_icon(it, "mdi:music", gx, gy, icon_px, fg_c, sh);
  } else {
    render_mdi_icon(it, is_on ? "mdi:toggle-switch" : "mdi:toggle-switch-off-outline",
                    gx, gy, icon_px, fg_c, sh, "mdi:toggle-switch-off-outline");
  }
}

void draw_area_cat_glyph(Rgb565Surface &it, const std::string &cat,
                         int bx, int by, int ir, UiColor fg_c, bool sh) {
  const int icon_px = std::max(16, 2 * ir);
  if (cat == "pinned") {
    render_mdi_icon(it, "mdi:pin", bx, by, icon_px, fg_c, sh);
  } else if (cat == "scene") {
    render_mdi_icon(it, "mdi:creation", bx, by, icon_px, fg_c, sh, "mdi:star-four-points");
  } else if (cat == "light") {
    render_mdi_icon(it, "mdi:lightbulb-outline", bx, by, icon_px, fg_c, sh, "mdi:lightbulb");
  } else if (cat == "cover") {
    render_mdi_icon(it, "mdi:blinds-open", bx, by, icon_px, fg_c, sh, "mdi:blinds-horizontal");
  } else if (cat == "fan") {
    render_mdi_icon(it, "mdi:fan", bx, by, icon_px, fg_c, sh);
  } else if (cat == "switch") {
    render_mdi_icon(it, "mdi:toggle-switch", bx, by, icon_px, fg_c, sh);
  } else if (cat == "climate") {
    render_mdi_icon(it, "mdi:thermometer", bx, by, icon_px, fg_c, sh);
  } else if (cat == "media") {
    render_mdi_icon(it, "mdi:television-speaker", bx, by, icon_px, fg_c, sh, "mdi:speaker");
  } else {
    render_mdi_icon(it, "mdi:view-grid", bx, by, icon_px, fg_c, sh, "mdi:apps");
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
                          kHitTap | kHitCircle, 0, pad);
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

LATTER_NOINLINE void render_area_more_categories_subpage(
    Rgb565Surface &it, const UiFrameContext &ctx, const DeviceRuntimeState &rs,
    const std::string *cats, int cat_count, bool has_more_overflow, int max_bar_slots) {
  const int start_i = has_more_overflow ? (max_bar_slots - 1) : 0;
  const int over_cnt = std::max(0, cat_count - start_i);
  const int cols = effective_tile_grid_cols();
  const int rows = effective_tile_grid_rows();
  const int per_pg = std::max(1, cols * rows);
  const int total_pages = std::max(1, (over_cnt + per_pg - 1) / per_pg);
  const int cur_pg = std::clamp(rs.area.more_cat_page, 0, total_pages - 1);

  ui::TileGridEntry entries[8]{};
  int entry_cnt = 0;
  for (int k = 0; k < over_cnt && entry_cnt < 8; ++k) {
    const int g_idx = start_i + k;
    const std::string &cat = cats[g_idx];
    const bool is_act = (cat == rs.area.domain_filter);
    const int local = k % per_pg;
    ui::TileGridEntry &e = entries[entry_cnt];
    e.label = area_more_tile_label(cat);
    e.subtitle = nullptr;
    e.active = is_act;
    e.disabled = false;
    e.state = -1;
    e.inverted_badge = false;
    e.has_accent = is_act;
    e.accent_c = ctx.theme_primary;
    e.text_c = is_act ? ctx.theme_primary : ctx.col_white;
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
}

LATTER_NOINLINE void render_area_climate_detail(Rgb565Surface &it, const UiFrameContext &ctx,
                                                const DeviceRuntimeState &rs) {
  const auto ly = layout();
  const int cx = ctx.cx;
  std::string hdr_name = light_insp_name();
  if (hdr_name.empty()) hdr_name = "THERMOSTAT";
  else hdr_name = to_ascii_upper(hdr_name);
  std::string fit_ln = fit_text_to_width_font(hdr_name, std::min(dp_px(260), ly.safe_span(ly.hdr_y, dp_px(18))), ctx.font_small);
  render_page_header(it, cx, fit_ln.c_str(), ctx.font_small);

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
  render_back_button(it, cx, ctx.font_small, ly.back_y, "< Back");
}

LATTER_NOINLINE void render_area_cover_fan_detail(Rgb565Surface &it, const UiFrameContext &ctx,
                                                  const DeviceRuntimeState &rs, bool is_cov) {
  const auto ly = layout();
  const int cx = ctx.cx;
  const UiFontView font_small = ctx.font_small;
  const Color &theme_primary = ctx.theme_primary;
  const Color &col_silver = ctx.col_silver;
  const Color &col_white = ctx.col_white;
  const Color &col_slate = ctx.col_slate;
  const Color card_bg_off = ui::chrome_card_bg_off();
  const Color card_bg_on = ui::chrome_card_bg_on();
  const Color card_brd_off = ui::chrome_card_brd_off();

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
  render_sub_header(it, cx, sub_st, font_small, is_on_st ? col_silver : col_slate);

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
        lbl, sel ? col_white : col_slate, font_small,
        static_cast<uint16_t>(WidgetId::ENTITY_PRESET_BASE + p),
        kHitTap, static_cast<int16_t>(preset_vals[p]),
        std::max(p_geoms[p].h, p_geoms[p].hit_h));
  }

  render_back_button(it, cx, font_small, ly.back_y, "< Back");
}

LATTER_NOINLINE void render_area_binary_detail(Rgb565Surface &it, const UiFrameContext &ctx,
                                               bool is_light_bin, int font_lh) {
  const auto ly = layout();
  const int cx = ctx.cx;
  const UiFontView font_small = ctx.font_small;
  const UiFontView font_btn_bold = ctx.font_btn_bold;
  const Color &theme_primary = ctx.theme_primary;
  const Color &col_white = ctx.col_white;
  const Color &col_slate = ctx.col_slate;

  render_page_header(it, cx, is_light_bin ? "LIGHT" : "SWITCH", font_small);

  const bool is_on = light_insp_active();
  const UiColor live_col = is_on ? (is_light_bin ? kChromeLightFill : theme_primary) : col_slate;
  const ContentBand cb = ly.content_band(/*has_mode_bar=*/false, /*has_sub_hdr=*/false, /*has_back_btn=*/true);
  const std::string full_name =
      light_insp_name().empty() ? (is_light_bin ? std::string("Light") : std::string("Switch"))
                                : light_insp_name();
  const int name_max_w = std::min(ly.max_content_w(460),
                                  ly.safe_span(cb.top + cb.height() / 3, dp_px(20)));
  std::string name_lines[3];
  int n_lines = ui::wrap_text_lines(full_name, name_max_w, font_small, name_lines, 3);
  if (n_lines <= 0) {
    name_lines[0] = fit_text_to_width_font(full_name, name_max_w, font_small);
    n_lines = 1;
  }
  const int line_gap = dp_px(4);
  const int name_block_h = n_lines * font_lh + (n_lines - 1) * line_gap;
  const int st_gap = dp_px(10);
  const int orb_gap = dp_px(18);
  const int orb_max_h = std::max(26, (cb.height() - name_block_h - font_lh - st_gap - orb_gap) / 2);
  const int orb_r = std::clamp(dp_px(44), 26, std::min(dp_px(56), orb_max_h));
  const int total_h = name_block_h + st_gap + font_lh + orb_gap + 2 * orb_r;
  int y_cur = cb.top + std::max(0, (cb.height() - total_h) / 2);

  for (int li = 0; li < n_lines; ++li) {
    ui::shadow_print(it, cx, y_cur + font_lh / 2, font_small, col_white,
                     TextAlign::CENTER, name_lines[li].c_str());
    y_cur += font_lh + ((li + 1 < n_lines) ? line_gap : 0);
  }
  const int st_cy = y_cur + st_gap + font_lh / 2;
  ui::shadow_print(it, cx, st_cy, font_small, is_on ? live_col : col_slate,
                   TextAlign::CENTER, is_on ? "On" : "Off");
  const int orb_cy = y_cur + st_gap + font_lh + orb_gap + orb_r;
  draw_power_hub_orb(it, cx, orb_cy, orb_r, is_on, is_on ? 100 : 0, live_col,
                     col_white, col_slate, font_btn_bold, font_small, false);

  render_back_button(it, cx, font_small, ly.back_y, "< Back");
}

LATTER_NOINLINE void render_area_light_detail(Rgb565Surface &it, const UiFrameContext &ctx,
                                              const DeviceRuntimeState &rs) {
  const auto ly = layout();
  const int cx = ctx.cx;
  const UiFontView font_small = ctx.font_small;
  const UiFontView font_micro = ctx.font_micro;
  const UiFontView font_btn_bold = ctx.font_btn_bold;
  const Color &theme_primary = ctx.theme_primary;
  const Color &col_bg = ctx.col_bg;
  const Color &col_white = ctx.col_white;
  const Color &col_slate = ctx.col_slate;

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
    const ui::LightSegGeom sg = ui::area_light_seg_geom();
    const int content_bot = show_seg_toggle ? (sg.top_y() - dp_px(4)) : (ly.back_y - dp_px(22));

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
      const int bri_cy = content_bot - bri_h / 2;
      const int bri_w = std::min(ly.light_slider_card_w(), ly.band_safe_span(bri_cy, bri_h, dp_px(14)));
      ui::light_slider_bar(it, cx, bri_cy, bri_w, bri_h,
                           is_on ? (static_cast<float>(cur_bri) / 100.0f) : 0.0f,
                           false, 0, 100, is_on ? live_col : kChromeLightFill,
                           "mdi:brightness-6", bri_lbl, font_small, col_white,
                           WidgetId::LIGHT_BRI_SLIDER);
    } else {
      const int top_y = ly.hdr_y + ((ly.h < 400) ? dp_px(14) : dp_px(22));
      const int bot_y = content_bot;
      const int avail_h = std::max(140, bot_y - top_y);
      const int eff_sl_h = std::max(ly.min_hit_px(), dp_px(44));
      const int sw_vis_h = 2 * std::clamp(dp_px(18), std::max(13, dp_px(16)), dp_px(22));
      const int orb_r = std::clamp(
          std::min(dp_px(26), (avail_h - 2 * eff_sl_h - sw_vis_h - 8) / 2), 16, dp_px(30));
      const int gap_y = std::clamp(
          (avail_h - (2 * orb_r + 2 * eff_sl_h + sw_vis_h)) / 3, 2, dp_px(16));
      const int block_h = 2 * orb_r + 2 * eff_sl_h + sw_vis_h + 3 * gap_y;
      const int y0 = top_y + std::max(0, (avail_h - block_h) / 2);

      const int orb_cy = y0 + orb_r;
      draw_power_hub_orb(it, cx, orb_cy, orb_r, is_on, cur_bri, live_col,
                         col_white, col_slate, font_small, font_micro, false);

      const int bri_cy = y0 + 2 * orb_r + gap_y + eff_sl_h / 2;
      const int kel_cy = bri_cy + eff_sl_h + gap_y;
      const int sw_cy = kel_cy + eff_sl_h / 2 + gap_y + sw_vis_h / 2;
      const int sl_w = std::min({ly.light_slider_card_w(),
                                 ly.band_safe_span(bri_cy, eff_sl_h, dp_px(14)),
                                 ly.band_safe_span(kel_cy, eff_sl_h, dp_px(14))});
      ui::light_slider_bar(it, cx, bri_cy, sl_w, eff_sl_h,
                           is_on ? (static_cast<float>(cur_bri) / 100.0f) : 0.0f,
                           false, 0, 100, is_on ? live_col : kChromeLightFill,
                           "mdi:brightness-6", bri_lbl, font_small, col_white,
                           WidgetId::LIGHT_BRI_SLIDER);

      const float k_frac = static_cast<float>(cur_k - min_k) / static_cast<float>(max_k - min_k);
      ui::light_slider_bar(it, cx, kel_cy, sl_w, eff_sl_h,
                           k_frac, true, min_k, max_k, kelvin_to_planckian_color(cur_k),
                           "mdi:thermometer", kel_lbl, font_small, col_white,
                           WidgetId::LIGHT_TEMP_SLIDER);

      const int sw_w = std::min(sl_w, ly.band_safe_span(sw_cy, sw_vis_h, dp_px(16)));
      ui::color_swatch_strip(it, cx, sw_cy, sw_w, white_cs, 4,
                             is_on ? active_w_sw : -1, WidgetId::LIGHT_SWATCH_BASE);
    }

    if (show_seg_toggle) {
      const int seg_w = std::min(ly.max_content_w(280), ly.band_safe_span(sg.cy, sg.hit_h, dp_px(12)));
      ui::segmented_toggle(it, cx, sg.cy, seg_w, sg.h,
                           "Color", "White", is_white_tab,
                           font_small, theme_primary, col_white, col_slate,
                           is_white_tab ? WidgetId::LIGHT_COLOR_BTN : WidgetId::NONE,
                           !is_white_tab ? WidgetId::LIGHT_COLOR_BTN : WidgetId::NONE,
                           /*row_hit_tier=*/true);
    }
  }

  render_back_button(it, cx, font_small, ly.back_y, "< Back");
}

LATTER_NOINLINE void render_area_picker_subpage(Rgb565Surface &it, const UiFrameContext &ctx,
                                                const DeviceRuntimeState &rs) {
  const auto ly = layout();
  const int cx = ctx.cx;
  const auto *list_slots = rs.slots_for(latter_rpc::SlotChannel::AREA_LIST);
  const int list_page = rs.slot_page[static_cast<size_t>(latter_rpc::SlotChannel::AREA_LIST)];
  const int list_total_pages = std::max(1, rs.slot_total_pages[static_cast<size_t>(latter_rpc::SlotChannel::AREA_LIST)]);
  const int cur_pg = std::clamp(list_page - 1, 0, list_total_pages - 1);
  const int per_pg = std::min(static_cast<int>(DeviceRuntimeState::kListSlotsPerPage),
                              control_tile_grid_per_page());

  const bool hide_picker_back = rs.area.active_area_id.empty() &&
                                !persisted_prefs().home_screen_enabled &&
                                is_on_anchor_root(rs, persisted_prefs());

  const int grid_top = ui::render_control_grid_header(
      it, ctx, "SELECT AREA", cur_pg, list_total_pages, /*show_pips=*/true);
  const int grid_bot = ly.mode_bar_zone_top() - dp_px(10);

  ui::ControlTileItem *tiles = ui::control_tile_scratch();
  std::string clean_names[9]{};
  std::string icon_slugs[9]{};
  int tile_cnt = 0;
  for (int i = 0; i < per_pg && tile_cnt < 9; ++i) {
    const auto &s = list_slots[i];
    if (s.name.empty() && s.id.empty()) continue;
    clean_names[tile_cnt] = strip_trailing_paren_state(s.name);
    icon_slugs[tile_cnt] = s.icon.empty() ? std::string("mdi:map-marker") : s.icon;
    const bool is_text = s.id.empty() || (s.type == "text");
    const bool is_act = !is_text && (s.active || s.id == rs.area.active_area_id);
    tiles[tile_cnt] = ui::ControlTileItem{};
    ui::ControlTileItem &t = tiles[tile_cnt];
    t.title = clean_names[tile_cnt].c_str();
    t.subtitle = (!is_text && !s.subtitle.empty()) ? s.subtitle.c_str() : nullptr;
    t.is_text_only = is_text;
    t.active = is_act;
    t.medallion_lit = is_act;
    t.is_two_zone = false;
    t.show_chevron = !is_text;
    t.accent_c = ctx.theme_primary;
    t.title_c = is_text ? ctx.col_slate : ctx.col_white;
    t.subtitle_c = is_act ? ctx.col_silver : ctx.col_slate;
    t.mdi_icon = icon_slugs[tile_cnt].c_str();
    t.mdi_fallback = "mdi:map-marker";
    t.primary_wid = is_text ? WidgetId::NONE
                            : static_cast<uint16_t>(WidgetId::AREA_PICKER_TILE_BASE + i);
    t.param = static_cast<int16_t>(i);
    ++tile_cnt;
  }

  ui::ControlTileGridSpec gspec{};
  gspec.page_id = PageId::AREA;
  gspec.cur_page = cur_pg;
  gspec.total_pages = list_total_pages;
  gspec.grid_top = grid_top;
  gspec.grid_bot = grid_bot;
  gspec.items = tiles;
  gspec.item_count = tile_cnt;
  gspec.empty_message = "No Areas available";
  ui::render_control_tile_grid(it, ctx, gspec);

  if (!hide_picker_back) {
    render_back_button(it, cx, ctx.font_small, ly.back_y, "< Back");
  }
}

LATTER_NOINLINE void render_area_overview_subpage(
    Rgb565Surface &it, const UiFrameContext &ctx, const DeviceRuntimeState &rs,
    const AreaContextState &ac, const std::string *cats, int cat_count,
    bool has_mode_bar, bool has_more_overflow, int max_bar_slots) {
  const auto ly = layout();
  const int cx = ctx.cx;
  const uint32_t now_ms = ctx.now_ms;
  const std::string &area_domain_filter = rs.area.domain_filter;
  const std::string &active_area_name = rs.area.active_area_name;
  const float area_temp = ac.area_temp;
  const float area_humidity = ac.area_humidity;
  const std::string &area_action_feedback = rs.area.action_feedback;
  const uint32_t area_feedback_timer = rs.area.feedback_timer;
  const bool is_fb = is_feedback_active(now_ms, area_feedback_timer, kAreaFeedbackDurationMs, area_action_feedback);

  const UiFontView font_small = ctx.font_small;
  const UiFontView font_micro = ctx.font_micro;
  const Color &theme_primary = ctx.theme_primary;
  const Color &col_silver = ctx.col_silver;
  const Color &col_white = ctx.col_white;
  const Color &col_slate = ctx.col_slate;
  const Color &col_gold = ctx.col_gold;

  const auto *ent_slots = rs.slots_for(latter_rpc::SlotChannel::AREA_ENTITIES);
  const int browse_page = rs.slot_page[static_cast<size_t>(latter_rpc::SlotChannel::AREA_ENTITIES)];
  const int browse_total_pages = rs.slot_total_pages[static_cast<size_t>(latter_rpc::SlotChannel::AREA_ENTITIES)];
  const int cur_pg_0 = std::clamp(browse_page - 1, 0, std::max(0, browse_total_pages - 1));

  const bool has_t = !std::isnan(area_temp);
  const bool has_h = !std::isnan(area_humidity);
  const int grid_top = ui::render_control_grid_header(
      it, ctx, area_header_title(area_domain_filter), cur_pg_0, browse_total_pages,
      /*show_pips=*/true);

  const int mode_top = std::min(ly.app_dock_y - ly.dock_hit_r(), ly.mode_bar_zone_top());
  const int area_sw_y = compute_context_switcher_y(
      mode_top, SCREEN_H, LATTER_ROUND_DISPLAY != 0, kAutoFonts.small, kUiScaleMilli);
  const int grid_bot_gap = (!LATTER_ROUND_DISPLAY && SCREEN_H >= 480) ? dp_px(18) : dp_px(6);
  const int sw_half_h = std::max(kAutoFonts.small / 2, (ui::inline_icon_px(kAutoFonts.small) + 1) / 2);
  const int grid_bot = area_sw_y - std::max(dp_px(18), sw_half_h + grid_bot_gap);
  {
    const int tele_margin = (!LATTER_ROUND_DISPLAY && ly.frame.w_dp >= 420) ? dp_px(24) : dp_px(14);
    const int band_span = ly.band_safe_span(area_sw_y, std::max(dp_px(20), ui::inline_icon_px(kAutoFonts.small)), tele_margin);
    const int edge_left_x = cx - band_span / 2;
    const int edge_right_x = cx + band_span / 2;
    const bool compact_tele = (band_span < dp_px(380));
    const UiFontView tele_font = (compact_tele && font_micro != nullptr) ? font_micro : font_small;
    const int tele_font_em = (compact_tele && font_micro != nullptr) ? kAutoFonts.micro : kAutoFonts.small;
    const Color tele_icon_c = kChromeTeleIce;
    const int tele_ic = std::max(16, tele_font_em);
    const int tele_icon_slot = std::max(12, (tele_ic * 3 + 2) / 4);
    const int tele_txt_pad = compact_tele ? dp_px(3) : dp_px(4);
    char t_str[16] = "", h_str[16] = "";
    int w_t = 0, w_h = 0, x_off = 0, base = 0, th = 0;
    if (has_t) {
      std::snprintf(t_str, sizeof(t_str), "%.0f°", area_temp);
      if (tele_font != nullptr) tele_font->measure(t_str, &w_t, &x_off, &base, &th);
    }
    if (has_h) {
      std::snprintf(h_str, sizeof(h_str), "%.0f%%", area_humidity);
      if (tele_font != nullptr) tele_font->measure(h_str, &w_h, &x_off, &base, &th);
    }
    const int tele_left_w = has_t ? (tele_icon_slot + tele_txt_pad + w_t) : 0;
    const int tele_right_w = has_h ? (tele_icon_slot + tele_txt_pad + w_h) : 0;

    int sw_span = band_span;
    if (has_t || has_h) {
      if (has_t) {
        render_mdi_icon(it, "mdi:thermometer", edge_left_x + tele_icon_slot / 2, area_sw_y,
                        tele_ic, tele_icon_c, true, "mdi:thermostat");
        ui::chrome_print(it, edge_left_x + tele_icon_slot + tele_txt_pad, area_sw_y, tele_font,
                         col_silver, TextAlign::CENTER_LEFT, t_str);
      }
      if (has_h) {
        const int drop_x = edge_right_x - w_h - tele_txt_pad - tele_icon_slot;
        render_mdi_icon(it, "mdi:water", drop_x + tele_icon_slot / 2, area_sw_y,
                        tele_ic, tele_icon_c, true);
        ui::chrome_print(it, drop_x + tele_icon_slot + tele_txt_pad, area_sw_y, tele_font,
                         col_silver, TextAlign::CENTER_LEFT, h_str);
      }
      const int max_flank = std::max(tele_left_w, tele_right_w);
      const int flank_gap = compact_tele ? dp_px(8) : dp_px(14);
      sw_span = std::min(sw_span, std::max(dp_px(92), band_span - 2 * (max_flank + flank_gap)));
    }
    int sw_vis_w = dp_px(140);
    if (is_fb) {
      const std::string fit_fb = fit_text_to_width_font(area_action_feedback, sw_span, font_small);
      ui::shadow_print(it, cx, area_sw_y, font_small, col_gold, TextAlign::CENTER, fit_fb.c_str());
    } else {
      const std::string area_lbl = active_area_name.empty() ? std::string("Select Area") : active_area_name;
      const std::string_view area_ic = ac.area_icon.empty()
                                           ? std::string_view("mdi:map-marker")
                                           : std::string_view(ac.area_icon);
      sw_vis_w = ui::context_switcher_row(it, cx, area_sw_y, sw_span, area_ic, area_lbl,
                                          font_small, kAutoFonts.small, col_silver, col_slate,
                                          "mdi:map-marker");
    }
    const int sw_h = std::min(dp_px(32), std::max(24, (mode_top - grid_bot) - 4));
    const int sw_pad = std::max(0, (ly.min_hit_px() - sw_h + 1) / 2);
    const int sw_max_w = std::min(ly.band_safe_span(area_sw_y, sw_h, dp_px(12)), sw_span);
    const int sw_hit_w = std::max(ly.min_hit_px(),
                                  std::min(sw_max_w, std::max(std::max(dp_px(160), ly.min_hit_px() * 2),
                                                              sw_vis_w + dp_px(28))));
    frame_hits().add_centered_rect(cx, area_sw_y, sw_hit_w, sw_h,
                                   WidgetId::AREA_PICKER_PILL, kHitTap, 0, sw_pad);
  }

  const int card_slots = std::min(static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage),
                                  control_tile_grid_per_page());
  const bool wide_sub_hint = (ly.frame.w_dp >= 420 || LATTER_ROUND_DISPLAY != 0);

  ui::ControlTileItem *tiles = ui::control_tile_scratch();
  std::string tile_names[9]{};
  char tile_subs[9][40]{};
  AreaEntityIconCtx icon_ctxs[9]{};
  int tile_cnt = 0;

  for (int idx = 0; idx < card_slots && tile_cnt < 9; ++idx) {
    const auto &s = ent_slots[idx];
    const std::string &raw_name = s.name;
    const std::string &id_str = s.id;
    const std::string &dtype = s.type;
    const bool is_act = s.active;
    const int level = s.level;
    if (raw_name.empty() && id_str.empty()) continue;

    tiles[tile_cnt] = ui::ControlTileItem{};
    ui::ControlTileItem &t = tiles[tile_cnt];
    if (dtype == "text" || id_str.empty()) {
      tile_names[tile_cnt] = raw_name;
      t.title = tile_names[tile_cnt].c_str();
      t.is_text_only = true;
      ++tile_cnt;
      continue;
    }

    tile_names[tile_cnt] = strip_trailing_paren_state(raw_name);
    const bool is_scene = (dtype == "scene");
    const bool is_light = (dtype == "light");
    const bool is_switch = (dtype == "switch" || dtype == "input_boolean");
    const bool is_inspectable =
        is_light || is_switch ||
        ((dtype == "cover" || dtype == "fan") && ((s.caps != 0U) || (level >= 0))) ||
        (dtype == "climate") ||
        (dtype == "media_player");
    const bool has_rail =
        (is_light && ((s.caps != 0U) || (level >= 0))) ||
        ((dtype == "cover" || dtype == "fan") && (level >= 0));

    Color accent_c = theme_primary;
    if (is_light) accent_c = resolve_light_tile_color(s);
    else if (is_scene) accent_c = col_gold;
    else if (dtype == "fan") accent_c = kChromeFanAccent;
    else if (dtype == "cover") accent_c = kChromeCoverFill;
    else if (dtype == "climate") accent_c = col_gold;

    char *sub_buf = tile_subs[tile_cnt];
    sub_buf[0] = '\0';
    if (is_light) {
      if (!is_act) std::snprintf(sub_buf, 40, "Off");
      else if (level >= 0 && s.has_color && wide_sub_hint) std::snprintf(sub_buf, 40, "%d%% • Color", std::clamp(level, 0, 100));
      else if (level >= 0 && s.kelvin > 0 && wide_sub_hint) std::snprintf(sub_buf, 40, "%d%% • %dK", std::clamp(level, 0, 100), s.kelvin);
      else if (level >= 0) std::snprintf(sub_buf, 40, "%d%%", std::clamp(level, 0, 100));
      else std::snprintf(sub_buf, 40, "On");
    } else if (dtype == "cover") {
      if (!is_act || level == 0) std::snprintf(sub_buf, 40, "Closed");
      else if (level < 0 || level >= 99) std::snprintf(sub_buf, 40, "Open");
      else std::snprintf(sub_buf, 40, wide_sub_hint ? "%d%% Open" : "%d%%", level);
    } else if (dtype == "fan") {
      if (!is_act || level == 0) std::snprintf(sub_buf, 40, "Off");
      else if (level > 0) std::snprintf(sub_buf, 40, wide_sub_hint ? "Running • %d%%" : "%d%%", level);
      else std::snprintf(sub_buf, 40, "On");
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
          if (wide_sub_hint) std::snprintf(sub_buf, 40, "%s • %d°", m_s, ci->target_temp);
          else std::snprintf(sub_buf, 40, "%d°", ci->target_temp);
        } else if (!std::isnan(ci->current_temp) && ci->current_temp > -40.0f && ci->current_temp < 150.0f) {
          if (wide_sub_hint) std::snprintf(sub_buf, 40, "%s • %.0f°", m_s, ci->current_temp);
          else std::snprintf(sub_buf, 40, "%.0f°", ci->current_temp);
        } else {
          std::snprintf(sub_buf, 40, "%s", m_s);
        }
      } else if (level > 0) {
        std::snprintf(sub_buf, 40, "%d°", level);
      } else {
        std::snprintf(sub_buf, 40, is_act ? "Active" : "Off");
      }
    } else if (dtype == "media_player") {
      std::snprintf(sub_buf, 40, is_act ? "Playing" : "Idle");
    } else if (!is_scene) {
      std::snprintf(sub_buf, 40, is_act ? "On" : "Off");
    }

    icon_ctxs[tile_cnt] = AreaEntityIconCtx{&s, col_gold};
    t.title = tile_names[tile_cnt].c_str();
    t.subtitle = (sub_buf[0] != '\0') ? sub_buf : nullptr;
    t.active = is_act;
    t.medallion_lit = is_act || is_scene;
    t.is_two_zone = is_inspectable;
    t.show_chevron = is_inspectable;
    t.has_rail = has_rail;
    t.rail_pct = std::clamp(level, 0, 100);
    t.accent_c = accent_c;
    t.title_c = (is_scene || is_act) ? col_white : col_slate;
    t.subtitle_c = is_act ? col_silver : kChromeMuted;
    t.draw_icon_fn = draw_area_entity_tile_icon;
    t.icon_ctx = &icon_ctxs[tile_cnt];
    if (is_inspectable) {
      t.medallion_wid = static_cast<uint16_t>(WidgetId::AREA_CARD_TOGGLE + idx);
      t.primary_wid = static_cast<uint16_t>(WidgetId::AREA_CARD_TAP + idx);
    } else {
      t.primary_wid = static_cast<uint16_t>(WidgetId::AREA_CARD_TOGGLE + idx);
    }
    t.param = static_cast<int16_t>(idx);
    ++tile_cnt;
  }

  ui::ControlTileGridSpec gspec{};
  gspec.page_id = PageId::AREA;
  gspec.cur_page = cur_pg_0;
  gspec.total_pages = std::max(1, browse_total_pages);
  gspec.grid_top = grid_top;
  gspec.grid_bot = grid_bot;
  gspec.items = tiles;
  gspec.item_count = tile_cnt;
  gspec.empty_message = "No controls in this Area";
  ui::render_control_tile_grid(it, ctx, gspec);

  if (has_mode_bar) {
    int active_global_idx = 0;
    for (int i = 0; i < cat_count; i++) {
      if (cats[i] == area_domain_filter) {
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
  }
}

}  // namespace

void render_area_control_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &rs = runtime_state();
  const auto &ac = area_ctx_state();
  const int area_subpage = rs.nav.area_subpage;

  if (area_subpage == AreaSubpage::LIGHT_DETAIL) {
    const std::string &insp_dom = light_insp_domain();
    if (insp_dom == "climate") {
      render_area_climate_detail(it, ctx, rs);
      return;
    }
    if (insp_dom == "cover" || insp_dom == "fan") {
      render_area_cover_fan_detail(it, ctx, rs, insp_dom == "cover");
      return;
    }
    const bool is_binary_insp =
        (insp_dom == "switch" || insp_dom == "input_boolean") ||
        (insp_dom == "light" && rs.area.light_insp_caps == 0U && light_insp_bri_pct() < 0);
    if (is_binary_insp) {
      int font_lh = std::max(12, kAutoFonts.small);
      if (ctx.font_small != nullptr) {
        int tw = 0, xo = 0, bl = 0, th = 0;
        ctx.font_small->measure("Ag", &tw, &xo, &bl, &th);
        font_lh = std::max(12, th);
      }
      render_area_binary_detail(it, ctx, insp_dom == "light", font_lh);
      return;
    }
    render_area_light_detail(it, ctx, rs);
    return;
  }

  if (area_subpage == AreaSubpage::PICKER || rs.area.browse_mode == "areas") {
    render_area_picker_subpage(it, ctx, rs);
    return;
  }

  const auto ly = layout();
  std::string cats[8];
  const int cat_count = collect_area_categories(cats);
  const bool has_mode_bar = (cat_count >= 1);
  const int max_bar_slots = std::clamp(ly.dock_slot_count, 4, kMaxDockSlots);
  const bool use_more_menu =
      (persisted_prefs().nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
  const bool has_more_overflow = use_more_menu && (cat_count > max_bar_slots);

  if (area_subpage == AreaSubpage::MORE_CATEGORIES) {
    render_area_more_categories_subpage(it, ctx, rs, cats, cat_count, has_more_overflow, max_bar_slots);
    return;
  }

  render_area_overview_subpage(it, ctx, rs, ac, cats, cat_count, has_mode_bar, has_more_overflow, max_bar_slots);
}

namespace touch_detail {

void do_select_active_area_latter() {
  latter_core::emit_set_active_area(runtime_state().area.active_area_id);
}

void fetch_area_entities_browse() {
  const auto &rs = runtime_state();
  const int page = rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES);
  latter_core::emit_area_browse_entities(
      rs.area.active_area_id, rs.area.domain_filter, page,
      static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage));
}

void fetch_area_list_browse() {
  const auto &rs = runtime_state();
  const int page = rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST);
  const int per_pg = std::min(static_cast<int>(DeviceRuntimeState::kListSlotsPerPage),
                              control_tile_grid_per_page());
  latter_core::emit_area_browse_list(rs.area.active_area_id, page, per_pg);
}

}  // namespace touch_detail

namespace {

inline void update_area_light_inspector_hex(float hue_deg, float sat) {
  const UiColor rgb = hsv_to_rgb(hue_deg / 360.0f, sat, 1.0f);
  char hex_buf[12];
  std::snprintf(hex_buf, sizeof(hex_buf), "#%02X%02X%02X", rgb.r, rgb.g, rgb.b);
  area_color_hex_param() = hex_buf;
}

class AreaAppModule final : public IApp {
 public:
  int id() const noexcept override { return PageId::AREA; }
  const char *route() const noexcept override { return "app:area"; }
  bool has_mode_bar() const noexcept override { return true; }
  bool uses_wallpaper_backdrop() const noexcept override { return true; }
  bool is_at_root(const DeviceRuntimeState &rs, const PersistedDevicePrefs &p) const noexcept override {
    if (rs.nav.area_subpage == AreaSubpage::OVERVIEW &&
        rs.area.browse_mode != "areas") {
      return true;
    }
    return !p.home_screen_enabled &&
           resolve_anchor_dock_app(p) == PageId::AREA &&
           rs.area.active_area_id.empty() &&
           (rs.nav.area_subpage == AreaSubpage::PICKER ||
            rs.area.browse_mode == "areas");
  }
  void on_enter(uint32_t) noexcept override {
    auto &rs = runtime_state();
    area_cat_dock_page() = 0;
    rs.area.domain_filter = resolve_preferred_area_category();
    std::string cats[8];
    const int cat_cnt = collect_area_categories(cats);
    int act_idx = 0;
    for (int i = 0; i < cat_cnt; ++i) {
      if (cats[i] == rs.area.domain_filter) { act_idx = i; break; }
    }
    sync_mode_bar_window(area_cat_dock_page(), act_idx, cat_cnt, layout().dock_slot_count);
    touch_detail::snap_mode_bar_entry(area_cat_dock_page(), act_idx);
    if (rs.area.active_area_id.empty()) {
      rs.nav.area_subpage = AreaSubpage::PICKER;
      rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) = 1;
      touch_detail::fetch_area_list_browse();
    } else {
      rs.nav.area_subpage = AreaSubpage::OVERVIEW;
      rs.area.browse_mode = "entities";
      rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
      if (rs.area.domain_filter.empty()) {
        auto *eslots = rs.slots_for(latter_rpc::SlotChannel::AREA_ENTITIES);
        for (size_t si = 0; si < DeviceRuntimeState::kSlotsPerPage; ++si) {
          eslots[si] = BrowseSlotItem{};
        }
        rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
      } else {
        touch_detail::fetch_area_entities_browse();
      }
    }
  }
  uint32_t state_rev(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const auto &prefs = ctx.prefs();
    const auto &ac = area_ctx_state();
    Fnv1a32 h{2166136261U ^ ac.telemetry_rev};
    h.add_str(rs.area.active_area_id);
    h.add_str(rs.area.active_area_name);
    h.add_str(rs.area.domain_filter);
    h.add_str(rs.area.browse_mode);
    h.add_str(area_available_domains_csv());
    h.add_u32(static_cast<uint32_t>(ac.area_climates_hash & 0xFFFFFFFFULL));
    h.add_u32(static_cast<uint32_t>(ac.area_climates_hash >> 32));
    for (const auto &cl : home_hub_state().area_climates) {
      h.add_str(cl.entity_id);
      h.add_str(cl.mode);
      h.add_i32(cl.target_temp);
      h.add_i32(static_cast<int32_t>(std::lround(cl.current_temp * 10.0f)));
    }
    const int qt = std::isnan(ac.area_temp) ? 0x7FFF : static_cast<int>(std::lround(ac.area_temp * 10.0f));
    const int qh = std::isnan(ac.area_humidity) ? 0x7FFF : static_cast<int>(std::lround(ac.area_humidity * 10.0f));
    h.add_i32(qt);
    h.add_i32(qh);
    h.add_u32(home_hub_state().local_mutation_seq);
    const bool on_light_detail = (rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL);
    const bool is_light_sliders =
        on_light_detail && (rs.area.light_insp_domain == "light") && (rs.area.light_insp_mode == 1);
    h.add_i32(rs.area.light_insp_mode + 1);
    h.add_bool(rs.area.light_insp_active);
    if (!is_light_sliders) {
      h.add_i32(rs.area.light_insp_kelvin);
      h.add_i32(rs.area.light_insp_bri_pct + 10);
      h.add_i32(static_cast<int32_t>(std::lround(rs.area.light_insp_hue_deg * 10.0f)));
      h.add_i32(static_cast<int32_t>(std::lround(rs.area.light_insp_sat * 100.0f)));
    }
    h.add_str(rs.area.light_insp_entity_id);
    h.add_u32(prefs.nav_bar_overflow & 1U);
    h.add_i32(rs.area.more_cat_page + 1);
    if (!mode_bar_anim().is_animating()) {
      h.add_i32(area_cat_dock_page() + 1);
    }
    if (is_feedback_active(ctx.now_ms, rs.area.feedback_timer, kAreaFeedbackDurationMs, rs.area.action_feedback)) {
      h.add_str(rs.area.action_feedback);
    }
    if (!on_light_detail) {
      const bool show_areas = (rs.nav.area_subpage == AreaSubpage::PICKER) || (rs.area.browse_mode == "areas");
      const auto ch = show_areas ? latter_rpc::SlotChannel::AREA_LIST : latter_rpc::SlotChannel::AREA_ENTITIES;
      const size_t max_slots =
          show_areas ? DeviceRuntimeState::kListSlotsPerPage : DeviceRuntimeState::kCardSlotsPerPage;
      h.add_u32(rs.slot_rev_for(ch));
      h.add_i32(rs.slot_page_for(ch) + 1);
      h.add_i32(rs.slot_total_pages_for(ch) + 1);
      const BrowseSlotItem *slots = rs.slots_for(ch);
      for (size_t si = 0; si < max_slots; ++si) {
        h.add_str(slots[si].id);
        h.add_str(slots[si].name);
        h.add_str(slots[si].type);
        h.add_str(slots[si].icon);
        h.add_str(slots[si].subtitle);
        h.add_u32(static_cast<uint32_t>((slots[si].active ? 1 : 0) | ((slots[si].level + 2) << 1)));
        h.add_u32(slots[si].has_color ? (slots[si].color_rgb | (1U << 24)) : 0U);
        h.add_i32(slots[si].kelvin);
        h.add_u32(slots[si].caps);
      }
    }
    return h.finish_non_zero();
  }
  void render(Rgb565Surface &it, const UiFrameContext &ctx) override {
    render_area_control_page(it, ctx);
  }
  bool on_swipe(const SwipeEvent &ev) override {
    auto &rs = runtime_state();
    const auto &prefs = persisted_prefs();
    const auto &ly = layout();
    if (ev.rt == nullptr) return false;
    if (rs.nav.area_subpage == AreaSubpage::PICKER || rs.area.browse_mode == "areas") {
      if (ev.h_dir != 0 && ev.start_y < ly.chin_guard_y()) {
        int &pg = rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST);
        const int tot = std::max(1, rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_LIST));
        if (tot > 1) {
          const int next_pg = std::clamp(pg + ev.h_dir, 1, tot);
          touch_detail::commit_swipe_gesture(ev.now_ms);
          if (next_pg != pg) {
            pg = next_pg;
            touch_detail::fetch_area_list_browse();
            mark_dirty_full();
          } else {
            edge_bounce().trigger(GestureAxisLock::Horizontal, ev.h_dir, PageId::AREA, ev.now_ms);
          }
          ev.rt->schedule_disp();
          return true;
        }
      }
      return false;
    }
    if (rs.nav.area_subpage == AreaSubpage::MORE_CATEGORIES) {
      if (ev.h_dir != 0 && ev.start_y < ly.chin_guard_y()) {
        std::string cats[8];
        const int cat_cnt = collect_area_categories(cats);
        const int max_bar_slots = std::clamp(ly.dock_slot_count, 4, kMaxDockSlots);
        const bool use_more_menu = (prefs.nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
        const int start_i = (use_more_menu && cat_cnt > max_bar_slots) ? (max_bar_slots - 1) : 0;
        const int over_cnt = std::max(0, cat_cnt - start_i);
        const int cols = effective_tile_grid_cols();
        const int rows = effective_tile_grid_rows();
        const int tot_pg = std::max(1, (over_cnt + std::max(1, cols * rows) - 1) / std::max(1, cols * rows));
        if (tot_pg > 1) {
          const int next_pg = std::clamp(rs.area.more_cat_page + ev.h_dir, 0, tot_pg - 1);
          touch_detail::commit_swipe_gesture(ev.now_ms);
          if (next_pg != rs.area.more_cat_page) {
            rs.area.more_cat_page = next_pg;
            mark_dirty_full();
          } else {
            edge_bounce().trigger(GestureAxisLock::Horizontal, ev.h_dir, PageId::AREA, ev.now_ms);
          }
          ev.rt->schedule_disp();
          return true;
        }
      }
      return false;
    }
    if (rs.nav.area_subpage == AreaSubpage::OVERVIEW && ev.h_dir != 0) {
      std::string cats[8];
      const int cat_cnt = collect_area_categories(cats);
      const int max_bar_slots = std::clamp(ly.dock_slot_count, 4, kMaxDockSlots);
      const bool use_more_menu = (prefs.nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
      const bool has_more_overflow = use_more_menu && (cat_cnt > max_bar_slots);
      auto commit_fn = [&]() { touch_detail::commit_swipe_gesture(ev.now_ms); };
      if (cat_cnt > 1 && !has_more_overflow &&
          touch_detail::handle_mode_bar_scroll_swipe(ev.h_dir, ev.start_y, cat_cnt,
                                                     &area_cat_dock_page(), *ev.rt, commit_fn)) {
        return true;
      }
      if (ev.start_y < ly.mode_bar_zone_top()) {
        int &pg = rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES);
        const int tot = std::max(1, rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES));
        if (tot > 1) {
          bool changed = false;
          const int next_pg = touch_detail::step_h_pager_swipe(
              pg, 1, tot, ev.h_dir, false, PageId::AREA, ev.now_ms, changed);
          if (changed) {
            pg = next_pg;
            touch_detail::fetch_area_entities_browse();
            mark_dirty_full();
          }
          ev.rt->schedule_disp();
          return true;
        }
      }
    }
    return false;
  }
  void touch_context_bits(const DeviceRuntimeState &rs, int &out_sub, int &out_drill) const noexcept override {
    out_sub = rs.nav.area_subpage;
    out_drill = ((rs.area.browse_mode == "areas") ? 1 : 0) |
                ((rs.area.more_cat_page & 0x07) << 1);
  }
  bool live_sec_active(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const bool on_light_sliders =
        (rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL &&
         rs.area.light_insp_domain == "light" &&
         rs.area.light_insp_mode == 1);
    if (!on_light_sliders) {
      last_light_kelvin_ = -1;
      last_light_bri_pct_ = -1;
      return false;
    }
    const int cur_k = std::clamp(rs.area.light_insp_kelvin, kLightKelvinMin, kLightKelvinMax);
    const int cur_b = std::clamp(rs.area.light_insp_bri_pct, 0, 100);
    const int cur_sub = compute_active_subpage_id(rs);
    if (dirty_band().last_page != PageId::AREA || dirty_band().last_subpage != cur_sub ||
        last_light_kelvin_ < 0 || last_light_bri_pct_ < 0) {
      last_light_kelvin_ = cur_k;
      last_light_bri_pct_ = cur_b;
      return false;
    }
    if (cur_k != last_light_kelvin_) {
      last_light_kelvin_ = cur_k;
      int ly0 = 0, ly1 = SCREEN_H - 1;
      light_detail_slider_dirty_band(ly0, ly1);
      mark_dirty_band(ly0, ly1);
    }
    if (cur_b != last_light_bri_pct_) {
      last_light_bri_pct_ = cur_b;
      int ly0 = 0, ly1 = SCREEN_H - 1;
      light_detail_slider_dirty_band(ly0, ly1);
      mark_dirty_band(ly0, ly1);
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
    const uint32_t tkey = make_tap_target_key(PageId::AREA, wid, ev.param);

    const bool in_area_picker = (rs.nav.area_subpage == AreaSubpage::PICKER ||
                                 rs.area.browse_mode == "areas");
    if ((rs.nav.area_subpage > 0 || in_area_picker) && wid == WidgetId::BACK_BUTTON) {
      if (touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        if (in_area_picker && rs.area.active_area_id.empty()) {
          if (!prefs.home_screen_enabled && is_on_anchor_root(rs, prefs)) return true;
          rs.nav.area_subpage = AreaSubpage::OVERVIEW;
          if (rs.area.browse_mode == "areas") {
            rs.area.browse_mode = "entities";
          }
          ev.engine->navigate_home(ev.now_ms);
          return true;
        }
        const bool was_light_detail = (rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL);
        rs.nav.area_subpage = AreaSubpage::OVERVIEW;
        if (rs.area.browse_mode == "areas") {
          rs.area.browse_mode = "entities";
        }
        if ((in_area_picker || was_light_detail) &&
            ev.engine->return_from_shortcut_origin(ev.now_ms)) {
          return true;
        }
        mark_dirty_full();
        rt.schedule_disp();
      }
      return true;
    }
    if (rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL) {
      const std::string &idom = light_insp_domain();
      if (idom == "climate") return true;
      if (idom == "cover" || idom == "fan") {
        if (wid >= WidgetId::ENTITY_PRESET_BASE && wid < WidgetId::ENTITY_PRESET_BASE + 4 &&
            touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
          gest.active = false;
          rs.area.light_insp_local_edit_ms = (ev.now_ms == 0U) ? 1U : ev.now_ms;
          const int pct = std::clamp(static_cast<int>(ev.param), 0, 100);
          light_insp_bri_pct() = pct;
          light_insp_active() = (pct > 0);
          const int sl_i = light_insp_slot();
          if (sl_i >= 0 && sl_i < static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage)) {
            rs.area_entity_slots()[sl_i].level = pct;
            rs.area_entity_slots()[sl_i].active = (pct > 0);
          }
          rs.area.target_entity_id = light_insp_entity_id();
          if (pct == 0) {
            rs.area.target_action = (idom == "cover") ? "close_cover" : "turn_off";
            rs.area.target_level = 0;
          } else if (pct >= 100 && idom == "cover") {
            rs.area.target_action = "open_cover";
            rs.area.target_level = 100;
          } else {
            rs.area.target_action = "set_level";
            rs.area.target_level = pct;
          }
          rs.area.feedback_timer = ev.now_ms;
          TouchGestureEngine::execute_area_action();
          rt.schedule_disp();
          return true;
        }
        if (wid == WidgetId::LIGHT_BRI_SLIDER && ev.hit != nullptr) {
          rs.area.light_insp_local_edit_ms = (ev.now_ms == 0U) ? 1U : ev.now_ms;
          const int raw_b = static_cast<int>(ev.hit->norm_x(ev.tx) * 100.0f);
          light_insp_bri_pct() = std::clamp(((raw_b + 2) / 5) * 5, 0, 100);
          light_insp_active() = (light_insp_bri_pct() > 0);
          rt.schedule_disp();
        }
        return true;
      }
      const int min_k = std::clamp(static_cast<int>(rs.area.light_insp_min_kelvin), 1500, 9000);
      const int max_k = std::max(min_k + 200, std::clamp(static_cast<int>(rs.area.light_insp_max_kelvin), 1700, 10000));
      if (wid == WidgetId::LIGHT_POWER_BTN && touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        const bool is_binary_insp =
            (light_insp_domain() == "switch" || light_insp_domain() == "input_boolean") ||
            (light_insp_domain() == "light" && rs.area.light_insp_caps == 0U && light_insp_bri_pct() < 0);
        const bool next_on = is_binary_insp
                                 ? !light_insp_active()
                                 : !(light_insp_active() && light_insp_bri_pct() > 0);
        rs.area.light_insp_local_edit_ms = (ev.now_ms == 0U) ? 1U : ev.now_ms;
        light_insp_active() = next_on;
        if (!is_binary_insp && next_on && light_insp_bri_pct() <= 0) {
          light_insp_bri_pct() = 50;
        }
        if (BrowseSlotItem *sl = touch_detail::find_area_entity_slot_by_id(rs, light_insp_entity_id())) {
          sl->active = next_on;
          if (!is_binary_insp) {
            if (!next_on && sl->level >= 0) sl->level = 0;
            else if (next_on && sl->level == 0) sl->level = light_insp_bri_pct();
          }
        }
        rs.area.target_entity_id = light_insp_entity_id();
        rs.area.target_action = next_on ? "turn_on" : "turn_off";
        rs.area.target_level = is_binary_insp ? (next_on ? 100 : 0) : (next_on ? light_insp_bri_pct() : 0);
        rs.area.target_code.clear();
        rs.area.feedback_timer = ev.now_ms;
        TouchGestureEngine::execute_area_action();
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
      if (wid >= WidgetId::LIGHT_SWATCH_BASE && wid < WidgetId::LIGHT_SWATCH_BASE + 4 &&
          touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        const int sw_i = static_cast<int>(wid - WidgetId::LIGHT_SWATCH_BASE);
        const uint16_t caps = area_light_insp_effective_caps(rs.area.light_insp_caps);
        const bool has_ct = (caps & kLightCapColorTemp) != 0U;
        rs.area.light_insp_local_edit_ms = (ev.now_ms == 0U) ? 1U : ev.now_ms;
        light_insp_active() = true;
        if (light_insp_bri_pct() <= 0) light_insp_bri_pct() = 75;
        rs.area.target_entity_id = light_insp_entity_id();
        if (has_ct) {
          static constexpr int kTargets[4] = {2200, 2700, 4000, 6000};
          const int span_k = min_k + ((max_k - min_k) * sw_i) / 3;
          const int k_val = std::clamp((kTargets[sw_i] >= min_k && kTargets[sw_i] <= max_k) ? kTargets[sw_i] : span_k,
                                       min_k, max_k);
          light_insp_kelvin() = k_val;
          if (BrowseSlotItem *sl = touch_detail::find_area_entity_slot_by_id(rs, light_insp_entity_id())) {
            sl->active = true;
            sl->kelvin = k_val;
            sl->has_color = false;
          }
          rs.area.target_action = "set_kelvin";
          rs.area.target_level = k_val;
          rs.area.target_code.clear();
        } else {
          static constexpr const char *kColorHexes[4] = {"#FFB347", "#FF6B6B", "#48CAE4", "#9B5DE5"};
          const uint32_t rgb24 = parse_hex_rgb_u24(kColorHexes[sw_i], 0xFFB347U);
          float hue = 35.0f, sat = 0.85f;
          rgb24_to_hsv(rgb24, hue, sat);
          light_insp_hue_deg() = hue;
          light_insp_sat() = sat;
          area_color_hex_param() = kColorHexes[sw_i];
          if (BrowseSlotItem *sl = touch_detail::find_area_entity_slot_by_id(rs, light_insp_entity_id())) {
            sl->active = true;
            sl->has_color = true;
            sl->color_rgb = rgb24;
          }
          rs.area.target_action = "set_color";
          rs.area.target_level = -1;
          rs.area.target_code = kColorHexes[sw_i];
        }
        rs.area.feedback_timer = ev.now_ms;
        TouchGestureEngine::execute_area_action();
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
      if (wid == WidgetId::LIGHT_COLOR_BTN && touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        gest.active = false;
        light_insp_mode() = (light_insp_mode() == 0) ? 1 : 0;
        mark_dirty_full();
        rt.schedule_disp();
        return true;
      }
      if (wid == WidgetId::COLOR_WHEEL_RING) {
        const auto wg = area_light_insp_wheel_geom(rs.area.light_insp_caps);
        float hue = 0.0f, sat = 1.0f;
        if (ui::hsv_wheel_pick(ev.tx, ev.ty, wg, hue, sat)) {
          gest.axis_lock = GestureAxisLock::Slider;
          gest.tap_cancelled = true;
          ev.engine->set_wheel_drag_dirty(true);
          rs.area.light_insp_local_edit_ms = (ev.now_ms == 0U) ? 1U : ev.now_ms;
          light_insp_active() = true;
          if (light_insp_bri_pct() <= 0) light_insp_bri_pct() = 75;
          light_insp_hue_deg() = hue;
          light_insp_sat() = sat;
          update_area_light_inspector_hex(hue, sat);
          const int r_out = (wg.max_r_px > 0) ? wg.max_r_px : dp_px(wg.outer_r_466);
          rt.schedule_band_disp(std::max(0, wg.cy - r_out - 14), std::min(SCREEN_H - 1, wg.cy + r_out + 14));
        }
        return true;
      }
      if (wid == WidgetId::LIGHT_TEMP_SLIDER && ev.hit != nullptr) {
        rs.area.light_insp_local_edit_ms = (ev.now_ms == 0U) ? 1U : ev.now_ms;
        const int raw_k = min_k +
            static_cast<int>(ev.hit->norm_x(ev.tx) * static_cast<float>(max_k - min_k));
        light_insp_kelvin() = std::clamp(((raw_k + 50) / 100) * 100, min_k, max_k);
        rt.schedule_slider_band_disp(*ev.hit);
        return true;
      }
      if (wid == WidgetId::LIGHT_BRI_SLIDER && ev.hit != nullptr) {
        rs.area.light_insp_local_edit_ms = (ev.now_ms == 0U) ? 1U : ev.now_ms;
        const int raw_b = static_cast<int>(ev.hit->norm_x(ev.tx) * 100.0f);
        light_insp_bri_pct() = std::clamp(((raw_b + 2) / 5) * 5, 0, 100);
        light_insp_active() = (light_insp_bri_pct() > 0);
        rt.schedule_slider_band_disp(*ev.hit);
      }
    }
    return true;
  }
  bool on_hit(const HitEvent &ev) override {
    if (ev.engine == nullptr) return false;
    auto &rs = runtime_state();
    const auto &rt = ev.engine->runtime();
    const uint16_t wid = ev.widget_id;
    const uint32_t tkey = make_tap_target_key(PageId::AREA, wid, ev.param);
    static constexpr const char *kClimModes[6] = {"heat", "cool", "heat_cool", "off", "fan_only", "dry"};
    static constexpr const char *kClimLabels[6] = {"Heat", "Cool", "Auto", "Off", "Fan", "Dry"};

    if (wid == WidgetId::AREA_PICKER_PILL &&
        touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
      if (rs.nav.area_subpage == AreaSubpage::PICKER) {
        if (rs.area.active_area_id.empty()) {
          if (!persisted_prefs().home_screen_enabled && is_on_anchor_root(rs, persisted_prefs())) return true;
          rs.nav.area_subpage = AreaSubpage::OVERVIEW;
          ev.engine->navigate_home(ev.now_ms);
          return true;
        }
        rs.nav.area_subpage = AreaSubpage::OVERVIEW;
      } else {
        rs.nav.area_subpage = AreaSubpage::PICKER;
        rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST) = 1;
        auto *aslots = rs.area_list_slots();
        if (aslots[0].name.empty()) {
          aslots[0].name = "Loading areas...";
          aslots[0].id.clear();
        }
        touch_detail::fetch_area_list_browse();
      }
      mark_dirty_full();
      rt.schedule_disp();
      return true;
    }
    if (rs.nav.area_subpage == AreaSubpage::PICKER || rs.area.browse_mode == "areas") {
      int &a_pg = rs.slot_page_for(latter_rpc::SlotChannel::AREA_LIST);
      const int a_tot = rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_LIST);
      const int list_cap = static_cast<int>(DeviceRuntimeState::kListSlotsPerPage);
      if ((wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_RIGHT ||
           wid == WidgetId::CHEVRON_UP || wid == WidgetId::CHEVRON_DOWN) &&
          a_tot > 1 && touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
        const int delta = (wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_UP) ? -1 : 1;
        const int next_pg = std::clamp(a_pg + delta, 1, a_tot);
        if (next_pg != a_pg) {
          a_pg = next_pg;
          touch_detail::fetch_area_list_browse();
          mark_dirty_full();
          rt.schedule_disp();
        }
      } else if (wid >= WidgetId::AREA_PICKER_TILE_BASE && wid < WidgetId::AREA_PICKER_TILE_BASE + list_cap &&
                 touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int s_idx = std::clamp(static_cast<int>(ev.param), 0, list_cap - 1);
        const auto &asl = rs.area_list_slots()[s_idx];
        if (!asl.id.empty()) {
          rs.area.active_area_id = asl.id;
          rs.area.active_area_name = strip_trailing_paren_state(asl.name);
          rs.nav.area_subpage = AreaSubpage::OVERVIEW;
          rs.area.browse_mode = "entities";
          rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
          sync_home_hub_for_active_area(asl.id, home_hub_state());
          touch_detail::do_select_active_area_latter();
          touch_detail::fetch_area_entities_browse();
          mark_dirty_full();
          rt.schedule_disp();
        }
      }
      return true;
    }

    if (rs.nav.area_subpage == AreaSubpage::LIGHT_DETAIL && light_insp_domain() == "climate") {
      auto &hub = home_hub_state();
      ThermostatZoneItem *ci = find_climate_item_by_id(light_insp_entity_id(), hub);
      const uint16_t c_caps = (ci != nullptr && ci->caps != 0U) ? ci->caps : kClimateCapDefault;
      const bool is_c = (c_caps & kClimateCapCelsius) != 0U;
      const int sl_i = light_insp_slot();
      if ((wid == WidgetId::CLIMATE_MINUS_BTN || wid == WidgetId::CLIMATE_PLUS_BTN) &&
          touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
        const int cur_t = (ci != nullptr && ci->target_temp > 0)
                              ? ci->target_temp
                              : ((light_insp_bri_pct() > 0) ? light_insp_bri_pct() : (is_c ? 21 : 70));
        const int next_t = step_thermostat_setpoint(
            cur_t, (wid == WidgetId::CLIMATE_PLUS_BTN) ? 1 : -1, c_caps);
        if (ci != nullptr) {
          ci->target_temp = next_t;
          for (auto &th : hub.thermostats) {
            if (th.entity_id == ci->entity_id) th.target_temp = next_t;
          }
        }
        light_insp_bri_pct() = next_t;
        if (sl_i >= 0 && sl_i < static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage)) {
          rs.area_entity_slots()[sl_i].level = next_t;
        }
        hub.note_local_edit(light_insp_entity_id(), ev.now_ms);
        rs.area.target_entity_id = light_insp_entity_id();
        rs.area.target_action = "set_temperature";
        rs.area.target_level = next_t;
        char fb[36];
        std::snprintf(fb, sizeof(fb), "Setpoint -> %d\xC2\xB0%c", next_t, is_c ? 'C' : 'F');
        rs.area.action_feedback = fb;
        rs.area.feedback_timer = ev.now_ms;
        TouchGestureEngine::execute_area_action();
        rt.schedule_disp();
      } else if (wid >= WidgetId::CLIMATE_MODE_BASE && wid < WidgetId::CLIMATE_MODE_BASE + 6 &&
                 touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int m_i = static_cast<int>(wid - WidgetId::CLIMATE_MODE_BASE);
        const bool next_on = (m_i != 3);
        if (ci != nullptr) {
          ci->mode = kClimModes[m_i];
          for (auto &th : hub.thermostats) {
            if (th.entity_id == ci->entity_id) th.mode = kClimModes[m_i];
          }
        }
        light_insp_active() = next_on;
        if (sl_i >= 0 && sl_i < static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage)) {
          rs.area_entity_slots()[sl_i].active = next_on;
        }
        hub.note_local_edit(light_insp_entity_id(), ev.now_ms);
        rs.area.target_entity_id = light_insp_entity_id();
        rs.area.target_action = std::string("hvac_") + kClimModes[m_i];
        rs.area.target_level = (ci != nullptr && ci->target_temp > 0) ? ci->target_temp : light_insp_bri_pct();
        rs.area.action_feedback = std::string("HVAC: ") + kClimLabels[m_i];
        rs.area.feedback_timer = ev.now_ms;
        mark_dirty_full();
        TouchGestureEngine::execute_area_action();
        rt.schedule_disp();
      }
      return true;
    }

    if (rs.nav.area_subpage == AreaSubpage::MORE_CATEGORIES) {
      std::string cats[8];
      const int cat_cnt = collect_area_categories(cats);
      const int max_bar_slots = std::clamp(layout().dock_slot_count, 4, kMaxDockSlots);
      const bool use_more_menu =
          (persisted_prefs().nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
      const bool has_more_overflow = use_more_menu && (cat_cnt > max_bar_slots);
      const int start_i = has_more_overflow ? (max_bar_slots - 1) : 0;
      const int over_cnt = std::max(0, cat_cnt - start_i);
      const int cols = effective_tile_grid_cols();
      const int rows = effective_tile_grid_rows();
      const int per_pg = std::max(1, cols * rows);
      const int total_pages = std::max(1, (over_cnt + per_pg - 1) / per_pg);
      if ((wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_RIGHT) &&
          total_pages > 1 && touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
        const int delta = (wid == WidgetId::CHEVRON_LEFT) ? -1 : 1;
        const int next_pg = std::clamp(rs.area.more_cat_page + delta, 0, total_pages - 1);
        if (next_pg != rs.area.more_cat_page) {
          rs.area.more_cat_page = next_pg;
          mark_dirty_full();
          rt.schedule_disp();
        }
        return true;
      }
      if (wid >= WidgetId::AREA_MORE_CAT_BASE && wid < WidgetId::AREA_MORE_CAT_BASE + 8 &&
          touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int c_idx = (ev.hit != nullptr) ? static_cast<int>(ev.param) : -1;
        if (c_idx >= 0 && c_idx < cat_cnt) {
          rs.area.domain_filter = cats[c_idx];
          rs.nav.area_subpage = AreaSubpage::OVERVIEW;
          rs.area.more_cat_page = 0;
          rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
          touch_detail::fetch_area_entities_browse();
          mark_dirty_full();
          rt.schedule_disp();
        }
      }
      return true;
    }

    if (rs.nav.area_subpage == AreaSubpage::OVERVIEW) {
      std::string cats[8];
      const int cat_cnt = collect_area_categories(cats);
      const int max_bar_slots = std::clamp(layout().dock_slot_count, 4, kMaxDockSlots);
      const bool use_more_menu =
          (persisted_prefs().nav_bar_overflow_enum() == NavBarOverflowMode::MoreMenu);
      const bool has_more_overflow = use_more_menu && (cat_cnt > max_bar_slots);
      const int bar_slots = has_more_overflow ? max_bar_slots : cat_cnt;
      const int more_slot = has_more_overflow ? (max_bar_slots - 1) : -1;
      int cur_cat_idx = 0;
      for (int i = 0; i < cat_cnt; ++i) {
        if (cats[i] == rs.area.domain_filter) { cur_cat_idx = i; break; }
      }
      const int vis_active = (has_more_overflow && cur_cat_idx >= more_slot) ? more_slot : cur_cat_idx;
      if (cat_cnt >= 1 &&
          touch_detail::handle_mode_bar_tap(
              wid, ev.hit, ev.now_ms, PageId::AREA, bar_slots, vis_active,
              has_more_overflow ? nullptr : &area_cat_dock_page(), rt,
              [&](int bar_idx) {
                if (has_more_overflow && bar_idx == more_slot) {
                  rs.nav.area_subpage = AreaSubpage::MORE_CATEGORIES;
                  rs.area.more_cat_page = 0;
                  mark_dirty_full();
                  rt.schedule_disp();
                  return;
                }
                if (bar_idx >= 0 && bar_idx < cat_cnt) {
                  rs.area.domain_filter = cats[bar_idx];
                  rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES) = 1;
                  touch_detail::fetch_area_entities_browse();
                  mark_dirty_full();
                  rt.schedule_disp();
                }
              })) {
        return true;
      }
      const int card_cap = static_cast<int>(DeviceRuntimeState::kCardSlotsPerPage);
      if ((wid == WidgetId::CHEVRON_LEFT || wid == WidgetId::CHEVRON_RIGHT) &&
          touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_RAPID, tkey)) {
        int &pg = rs.slot_page_for(latter_rpc::SlotChannel::AREA_ENTITIES);
        const int tot = rs.slot_total_pages_for(latter_rpc::SlotChannel::AREA_ENTITIES);
        const int next_pg = std::clamp(pg + ((wid == WidgetId::CHEVRON_LEFT) ? -1 : 1), 1, std::max(1, tot));
        if (next_pg != pg) {
          pg = next_pg;
          touch_detail::fetch_area_entities_browse();
          mark_dirty_full();
          rt.schedule_disp();
        }
      } else if (((wid >= WidgetId::AREA_CARD_TOGGLE && wid < WidgetId::AREA_CARD_TOGGLE + card_cap) ||
                  (wid >= WidgetId::AREA_CARD_TAP && wid < WidgetId::AREA_CARD_TAP + card_cap)) &&
                 touch_router().allow_tap(ev.now_ms, TOUCH_DEBOUNCE_BUTTON, tkey)) {
        const int idx = std::clamp(static_cast<int>(ev.param), 0, card_cap - 1);
        auto &sl = rs.area_entity_slots()[idx];
        if (!sl.id.empty() && sl.type != "text") {
          const bool is_card_body = (wid >= WidgetId::AREA_CARD_TAP && wid < WidgetId::AREA_CARD_TAP + card_cap);
          const bool is_switch = (sl.type == "switch" || sl.type == "input_boolean");
          const bool can_inspect_light = (sl.type == "light");
          const bool can_inspect_cover = (sl.type == "cover") && ((sl.caps != 0U) || (sl.level >= 0));
          const bool can_inspect_fan = (sl.type == "fan") && ((sl.caps != 0U) || (sl.level >= 0));
          if (is_card_body &&
              (can_inspect_light || is_switch || can_inspect_cover || can_inspect_fan || sl.type == "climate")) {
            light_insp_entity_id() = sl.id;
            light_insp_name() = strip_trailing_paren_state(sl.name);
            light_insp_domain() = sl.type;
            light_insp_slot() = idx;
            light_insp_active() = sl.active;
            rs.area.light_insp_caps = sl.caps;
            rs.area.light_insp_local_edit_ms = 0U;
            if (sl.type == "light") {
              (void)sync_light_inspector_from_slot(sl, rs.area, true);
            } else if (is_switch) {
              rs.area.light_insp_caps = 0U;
              light_insp_bri_pct() = -1;
            } else if (sl.type == "climate") {
              const ThermostatZoneItem *ci = find_climate_item_by_id_const(sl.id);
              light_insp_bri_pct() = (ci != nullptr && ci->target_temp > 0)
                                         ? ci->target_temp
                                         : ((sl.level > 0) ? sl.level : 70);
            } else if (sl.level >= 0) {
              light_insp_bri_pct() = sl.level;
            } else {
              light_insp_bri_pct() = sl.active ? 100 : 0;
            }
            rs.nav.area_subpage = AreaSubpage::LIGHT_DETAIL;
            mark_dirty_full();
            rt.schedule_disp();
          } else if (is_card_body && sl.type == "media_player") {
            const std::string spk_id = sl.id;
            std::string spk_name = strip_trailing_paren_state(sl.name);
            if (spk_name.rfind("Speaker: ", 0) == 0 && spk_name.size() > 9U) {
              spk_name.erase(0, 9U);
            }
            if (spk_name.empty()) {
              spk_name = spk_id;
            }
            const std::string cur_spk = touch_detail::resolve_music_speaker_entity(rs);
            ev.engine->launch_dock_app(PageId::MUSIC, ev.now_ms);
            if (spk_id != cur_spk && spk_id.rfind("media_player.", 0) == 0) {
              rs.music.target_speaker_id = spk_id;
              rs.music.target_speaker_name = spk_name;
              latter_runtime().speaker_activate_target(/*transfer_queue=*/false, ev.now_ms);
            }
          } else {
            rs.area.target_entity_id = sl.id;
            const bool next_act = (sl.type == "scene") ? true : !sl.active;
            std::string verb = "toggle";
            if (sl.type == "scene") verb = "turn_on";
            else if (sl.type == "cover") verb = next_act ? "open_cover" : "close_cover";
            else if (sl.type == "lock" || sl.id.rfind("lock.", 0) == 0) verb = next_act ? "unlock" : "lock";
            else if (sl.type == "media_player") verb = "toggle";
            else verb = next_act ? "turn_on" : "turn_off";
            const std::string ok_fb = strip_trailing_paren_state(sl.name);
            if (ev.engine->gate_or_dispatch_area_action(
                    sl.id, verb, next_act ? 100 : 0, "PERIMETER PIN", ev.now_ms, ok_fb)) {
              sl.active = next_act;
              if (sl.type == "light" || sl.type == "fan") {
                if (!next_act && sl.level >= 0) sl.level = 0;
                else if (next_act && sl.level == 0) sl.level = 100;
              }
            }
          }
        }
      }
    }
    return true;
  }

 private:
  mutable int last_light_kelvin_{-1};
  mutable int last_light_bri_pct_{-1};
};

}  // namespace

IApp &area_app_module() noexcept {
  static AreaAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
