#pragma once

// ==============================================================================
// Latter Reusable On-Device Widget, Chrome & Vector Glyph Library
// (include/ui_widgets.h)
// Pure C++20 UI header — zero ESPHome or HAL includes.
// Every interactive widget co-registers its drawn bounds in frame_hits().
// ==============================================================================

#include "ui_frame_context.h"
#include "ui_gfx.h"
#include "ui_hit_table.h"
#include "ui_layout.h"

namespace latter_ui {

// ------------------------------------------------------------------------------
// 1. Shared Frosted-Glass Chrome, Headers, Mode Bars & Navigation Primitives
// ------------------------------------------------------------------------------
UiColor render_card_box(Rgb565Surface &it, int x0, int y0, int w, int h,
                        UiColor bg_c, UiColor border_c, int r = 10,
                        GlassVariant variant = GlassVariant::Clear,
                        UiColor ref_text = kChromeGlassSheen,
                        bool sample_surface = false);

UiColor render_glass_circle(Rgb565Surface &it, int cx_btn, int cy_btn, int r,
                            UiColor bg_c, UiColor border_c,
                            int inner_hole_r = 0,
                            GlassVariant variant = GlassVariant::Clear,
                            UiColor ref_text = kChromeGlassSheen,
                            bool sample_surface = false);

inline UiColor render_glass_circle(Rgb565Surface &it, int cx_btn, int cy_btn, int r,
                                   UiColor bg_c, UiColor border_c,
                                   GlassVariant variant,
                                   UiColor ref_text = kChromeGlassSheen) {
  return render_glass_circle(it, cx_btn, cy_btn, r, bg_c, border_c, 0, variant, ref_text);
}

void render_scroll_chevron(Rgb565Surface &it, int x, int y, bool is_up,
                           UiColor c, UiColor shadow_c, bool shadow = false);

void render_bezel_alert_border(Rgb565Surface &it, int cx, int cy, UiColor ring_c);

void render_home_indicator_bar(Rgb565Surface &it, int cx, int y_pos = kHomeBarY,
                               UiColor bar_col = kChromeHomePill);

void render_viewport_scrollbar(Rgb565Surface &it, int cx, int y_pos, int total_items,
                               float cur_start_idx, UiColor col_thumb, bool is_dim = false);

void render_dock_page_pips(Rgb565Surface &it, int cx, int y_pos, int total_pages,
                           int active_page, UiColor col_active, UiColor col_inactive);

void render_vertical_page_pips(Rgb565Surface &it, bool show_up, bool show_down,
                               UiColor col_bg, UiColor col_active,
                               int bottom_limit_y = SCREEN_H);

void render_back_button(Rgb565Surface &it, int cx, UiFontView font,
                        int y_pos = kBackLabelY, const char *label = "< Back",
                        UiColor text_col = kPalSlate);

void render_page_header(Rgb565Surface &it, int cx, const char *title,
                        UiFontView font);
void render_page_header(Rgb565Surface &it, int cx, const std::string &title,
                        UiFontView font);

void render_sub_header(Rgb565Surface &it, int cx, const char *text,
                       UiFontView font, UiColor color);
void render_sub_header(Rgb565Surface &it, int cx, const std::string &text,
                       UiFontView font, UiColor color);

void render_empty_state(Rgb565Surface &it, int cx, int cy, const char *text,
                        UiFontView font, UiColor text_c);

void render_time_readout(Rgb565Surface &it, int cx, const char *text,
                         UiFontView font_time, UiColor color,
                         int y_pos = dp_px(202));

inline constexpr bool offline_pill_due(bool ha_connected, uint32_t ha_disconnect_ms,
                                       uint32_t now_ms) noexcept {
  return !ha_connected && ((now_ms - ha_disconnect_ms) >= 8000U);
}

inline bool offline_pill_due(const UiFrameContext &ctx) noexcept {
  return offline_pill_due(ctx.ha_connected, ctx.ha_disconnect_ms, ctx.now_ms);
}

void render_offline_pill(Rgb565Surface &it, int cx, uint32_t now_ms,
                         UiFontView font, UiColor text_c,
                         bool ha_connected = true, uint32_t ha_disconnect_ms = 0U);
inline void render_offline_pill(Rgb565Surface &it, const UiFrameContext &ctx) {
  render_offline_pill(it, ctx.cx, ctx.now_ms, ctx.font_micro, ctx.col_gold,
                      ctx.ha_connected, ctx.ha_disconnect_ms);
}

void render_in_app_mode_bar_track(Rgb565Surface &it, int cx, const int *win_xs,
                                  int vis_count, int active_vis_idx, bool has_left_arrow,
                                  bool has_right_arrow, int total_count, int active_global_idx,
                                  UiColor theme_primary, UiColor col_white,
                                  int explicit_win_start = -1,
                                  uint32_t long_press_mask = 0U,
                                  uint32_t now_ms = 0U);

void render_progress_arc_r224(Rgb565Surface &it, int cx, int cy, float prog,
                              UiColor col);

namespace ui {

// ------------------------------------------------------------------------------
// 2. Semantic Chrome Surface Tokens
// ------------------------------------------------------------------------------
UiColor chrome_card_bg_on();
UiColor chrome_card_bg_off();
UiColor chrome_card_brd_on();
UiColor chrome_card_brd_off();
UiColor chrome_danger_bg();
UiColor chrome_key_bg();
UiColor chrome_key_brd();
UiColor chrome_wheel_inner_ring();
UiColor chrome_wheel_outer_ring();

// ------------------------------------------------------------------------------
// 3. Canonical MDI-Backed Icon Helpers & Route Icon Dispatch (D-071 / D-078)
// ------------------------------------------------------------------------------
inline constexpr int dock_icon_r(int dock_r = layout().dock_r) {
  return dock_icon_r_for(dock_r);
}
inline constexpr int card_icon_r(int card_h) {
  return card_icon_r_for(card_h);
}
inline constexpr int hero_icon_r(int hero_h) {
  return hero_icon_r_for(hero_h, kUiScaleMilli);
}
inline constexpr int inline_icon_px(int font_em_px = kAutoFonts.small) noexcept {
  return inline_icon_px_for(font_em_px);
}

const char *route_icon_slug(latter_core::RouteId route) noexcept;
void draw_route_icon(Rgb565Surface &it, latter_core::RouteId route, int cx, int cy, int r,
                     UiColor col, bool shadow = false);

// Shared tabular clock & stopwatch digit measurement / rendering helpers
void measure_tabular_font_metrics(UiFontView font, int &digit_w, int &colon_w,
                                  int *out_dot_w = nullptr);
int measure_tabular_width(const char *str, int digit_w, int colon_w,
                          int dot_w = -1) noexcept;
void draw_tabular_digits(Rgb565Surface &it, int x_left, int cy,
                         UiFontView font, UiColor col, const char *str,
                         int digit_w, int colon_w, int dot_w = -1,
                         bool shadow = false, bool double_shadow = false);

// ------------------------------------------------------------------------------
// 4. Canonical Text, Stack Width & Functional Component Library (D-070)
// ------------------------------------------------------------------------------
void shadow_print(Rgb565Surface &it, int x, int y,
                  UiFontView font, UiColor col,
                  UiTextAlign align, const char *text,
                  bool double_shadow = false);

// Bounded label print: fits `text` to `max_w` (ellipsis) with the active font, then shadow-prints it.
void shadow_print_fit(Rgb565Surface &it, int x, int y,
                      UiFontView font, UiColor col, UiTextAlign align,
                      const std::string &text, int max_w);

// Adaptive backdrop-aware chrome print (automatically deepens shadow over bright sky/photo strips).
inline void chrome_print(Rgb565Surface &it, int x, int y,
                         UiFontView font, UiColor col,
                         UiTextAlign align, const char *text) {
  const bool strong = backdrop_active() && (backdrop_strip_luma_at(y) >= 112U);
  shadow_print(it, x, y, font, col, align, text, strong);
}

void glow_print(Rgb565Surface &it, int x, int y,
                UiFontView font, UiColor col,
                UiColor glow_col, int glow_alpha_q8,
                UiTextAlign align, const char *text,
                bool backdrop_shadow = false);

int wrap_text_lines(const std::string &text, int max_w, UiFontView font,
                    std::string *out_lines, int max_lines);

inline constexpr int compute_uniform_stack_w(int top_cy, int bot_cy, int row_h,
                                             int max_w = layout().max_content_w(), int inset = 14) {
  return compute_uniform_stack_w_for(
      top_cy, bot_cy, row_h, max_w, SCREEN_W, SCREEN_H,
      LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, inset, LATTER_CORNER_R, kUiScaleMilli);
}

using ModeBarDrawIconFn = void (*)(Rgb565Surface &it, int global_idx,
                                   int bx, int by, int icon_r,
                                   UiColor fg_col, bool shadow, void *user_ctx);

void mode_bar(Rgb565Surface &it, int cx,
              int total_count, int active_global_idx, int win_start,
              UiColor theme_primary, UiColor col_white,
              ModeBarDrawIconFn draw_icon_fn, void *user_ctx = nullptr,
              uint32_t long_press_mask = 0U,
              uint32_t now_ms = 0U);

int header_pager_bar(Rgb565Surface &it, int cx, int cy,
                     const std::string &title, UiFontView font,
                     UiColor col_white, bool show_arrows,
                     uint16_t prev_wid = WidgetId::PAGER_CHEVRON,
                     uint16_t next_wid = WidgetId::PAGER_CHEVRON,
                     int16_t prev_param = -1, int16_t next_param = 1,
                     bool prev_enabled = true, bool next_enabled = true,
                     const char *page_badge = nullptr);

// Canonical inline context switcher above an app mode bar / control deck: [leading_mdi] Label [trailing_mdi].
// Uses ui::inline_icon_px(font_em_px) for the leading icon and an AA shadowed MDI trailing icon.
// Returns total optical visual width in pixels for caller hit-region sizing.
int context_switcher_row(Rgb565Surface &it, int cx, int cy, int max_span,
                         std::string_view leading_mdi,
                         const std::string &label,
                         UiFontView font, int font_em_px,
                         UiColor text_col, UiColor caret_col,
                         std::string_view mdi_fallback = "mdi:apps",
                         std::string_view trailing_mdi = "mdi:chevron-down");

void arcade_carousel_stepper(Rgb565Surface &it, int cx, int y_mid,
                             int total_pages, int active_page,
                             UiColor theme_primary, UiColor col_white,
                             UiColor col_inactive,
                             uint16_t prev_wid = WidgetId::PAGER_CHEVRON,
                             uint16_t next_wid = WidgetId::PAGER_CHEVRON);

void mini_transport(Rgb565Surface &it, int cx, int cy, int dx,
                    int play_r, int side_r,
                    bool is_playing, bool is_speech_skip,
                    UiColor theme_primary, UiColor col_white,
                    bool register_hits = true);

void inline_slider(Rgb565Surface &it, int track_x0, int track_w, int cy,
                   int bar_h, int hit_y0, int hit_h,
                   float frac, UiColor fill_col,
                   uint16_t widget_id = WidgetId::NONE,
                   int16_t param = 0, int hit_pad = 0,
                   int thumb_r_override = 0);

void stepper_pair(Rgb565Surface &it, int left_cx, int right_cx, int cy, int r,
                  UiColor bg_c, UiColor brd_c,
                  UiColor left_icon_c, UiColor right_icon_c,
                  const char *left_mdi = "mdi:minus",
                  const char *right_mdi = "mdi:plus",
                  uint16_t widget_id = WidgetId::STEPPER_PAIR,
                  bool left_enabled = true, bool right_enabled = true,
                  int hit_pad = -1);

void action_pill(Rgb565Surface &it, int x0, int w, int y_mid, int h,
                 UiColor border_c, UiColor bg_c,
                 const char *label, UiColor text_c, UiFontView font,
                 uint16_t widget_id = WidgetId::NONE,
                 uint8_t flags = kHitTap, int16_t param = 0,
                 int hit_h_min = -1, const char *leading_mdi = nullptr,
                 int8_t slot_idx = -1, WidgetPart part = WidgetPart::Primary);

void action_pill_centered(Rgb565Surface &it, int cx, int w, int y_mid, int h,
                          UiColor border_c, UiColor bg_c,
                          const char *label, UiColor text_c,
                          UiFontView font,
                          uint16_t widget_id = WidgetId::NONE,
                          uint8_t flags = kHitTap, int16_t param = 0,
                          int hit_h_min = -1, const char *leading_mdi = nullptr,
                          int8_t slot_idx = -1, WidgetPart part = WidgetPart::Primary);

struct ActionPillSpec {
  const char *label{nullptr};
  uint16_t widget_id{WidgetId::NONE};
  UiColor border_c{kChromeCardBrdOn};
  UiColor bg_c{kChromeCardBgOff};
  UiColor text_c{UiColor::WHITE};
  int16_t param{0};
  const char *leading_mdi{nullptr};
};

struct PillDeckItem {
  const char *label{nullptr};
  int16_t code{0};
  bool active{false};
  bool danger{false};
  const char *leading_mdi{nullptr};
};

void pill_deck(Rgb565Surface &it, int content_top, int deck_top, int content_bot,
               const PillDeckItem *items, int count,
               UiFontView font_pref, UiFontView font_fallback,
               UiColor theme_primary, UiColor col_white, UiColor col_red,
               uint16_t widget_id = WidgetId::PILL_DECK_BTN,
               bool register_hits = true);

int action_pill_fit_w(const char *label, UiFontView font, int max_w, bool has_leading_mdi = false);

// Measurement-driven font auto-fit: returns the largest non-null font from
// {preferred, fallback1, fallback2} whose rendered width for `text` fits in `max_w`.
UiFontView pick_fitting_font(const char *text, int max_w,
                             UiFontView preferred, UiFontView fallback1,
                             UiFontView fallback2 = nullptr);

void action_pill_row(Rgb565Surface &it, int cy, int h,
                     int max_row_w, int max_btn_w, int gap,
                     const ActionPillSpec *items, int count,
                     UiFontView font, int inset = 14);

void segmented_toggle(Rgb565Surface &it, int cx, int cy, int total_w, int h,
                      const char *left_label, const char *right_label, bool right_active,
                      UiFontView font,
                      UiColor theme_primary, UiColor col_white,
                      UiColor col_slate,
                      uint16_t left_wid, uint16_t right_wid,
                      bool row_hit_tier = false);

void setting_cycle_row(Rgb565Surface &it, int cx, int cy, int w, int h,
                       const char *label, bool enabled,
                       UiFontView font,
                       UiColor col_white, UiColor col_slate,
                       UiColor chevron_col,
                       uint16_t widget_id = WidgetId::NONE,
                       uint8_t flags = kHitTap, int16_t param = 0,
                       int8_t slot_idx = -1);

void slider_card_row(Rgb565Surface &it, int cx, int cy, int w, int h,
                     const char *label, int pct, int min_pct, int max_pct, bool enabled,
                     UiColor fill_c, UiColor brd_c,
                     UiFontView font, UiColor text_c,
                     uint16_t widget_id = WidgetId::NONE, int16_t param = 0,
                     int8_t slot_idx = -1);

// Tactile rounded Light Inspector slider bar (Brightness fill or smooth 3-stop Planckian Kelvin gradient).
void light_slider_bar(Rgb565Surface &it, int cx, int cy, int w, int hit_h,
                      float frac, bool is_kelvin, int min_kelvin, int max_kelvin,
                      UiColor fill_col, const char *left_mdi, const char *right_text,
                      UiFontView font, UiColor text_col,
                      uint16_t widget_id = WidgetId::NONE, int16_t param = 0);

// 4-swatch circular AA glass-rimmed preset strip for Light Inspector White/Color modes.
void color_swatch_strip(Rgb565Surface &it, int cx, int cy, int max_w,
                        const UiColor *colors, int count, int active_idx,
                        uint16_t widget_id = WidgetId::SWATCH_BTN);

struct ListRowSplitSpec {
  const char *action_mdi{nullptr};
  const char *action_fallback{"mdi:play"};
  UiColor action_c{UiColor::WHITE};
  bool leading{true};          // true = left action (Medallion), false = right action (Action0)
  bool active_dot{false};
  UiColor active_dot_c{UiColor::WHITE};
  int row_hit_pad{-1};
};

inline constexpr int compute_packed_list_row_y(
    int row_idx, int visible_rows, int row_h, int content_top, int content_bot,
    int *out_hit_pad = nullptr) noexcept {
  const auto ly = layout();
  const int rows = std::clamp(visible_rows, 1, kMaxListSlots);
  const int idx = std::clamp(row_idx, 0, rows - 1);
  const int avail_h = std::max(rows * row_h, content_bot - content_top);
  const int max_gap = compute_list_row_max_gap(ly.spec);
  const int gap = (rows > 1) ? std::clamp((avail_h - rows * row_h) / (rows - 1), 4, max_gap) : 0;
  const int block_h = rows * row_h + (rows - 1) * gap;
  const int start_y0 = content_top + std::max(0, (avail_h - block_h) / 2);
  if (out_hit_pad != nullptr) {
    const int target_pad = std::max(0, (ly.min_row_hit_px() - row_h + 1) / 2);
    *out_hit_pad = (rows > 1) ? std::min(target_pad, std::max(2, (gap + 1) / 2)) : target_pad;
  }
  return start_y0 + idx * (row_h + gap) + row_h / 2;
}

void list_row(Rgb565Surface &it, int cx, int cy, int w, int h,
              const char *label, const char *sub_label,
              UiColor bg_c, UiColor brd_c,
              UiColor text_c, UiColor sub_c,
              UiFontView font,
              uint16_t widget_id = WidgetId::NONE,
              uint8_t flags = kHitTap, int16_t param = 0,
              const char *leading_mdi = nullptr,
              const char *right_badge = nullptr,
              UiColor right_badge_c = kPalSlate,
              int8_t slot_idx = -1,
              const ListRowSplitSpec *split = nullptr);

using TileDrawIconFn = void (*)(Rgb565Surface &it, int cx, int cy,
                                int icon_r, UiColor col, bool shadow, void *user_ctx);

inline UiColor resolve_shortcut_accent_color(latter_core::ShortcutAccent accent,
                                             const UiFrameContext &ctx,
                                             UiColor fallback,
                                             uint32_t custom_rgb = 0U) noexcept {
  switch (accent) {
    case latter_core::ShortcutAccent::PRIMARY: return ctx.theme_primary;
    case latter_core::ShortcutAccent::GOLD:    return ctx.col_gold;
    case latter_core::ShortcutAccent::GREEN:   return ctx.col_green;
    case latter_core::ShortcutAccent::RED:     return ctx.col_red;
    case latter_core::ShortcutAccent::ORANGE:  return ctx.col_orange;
    case latter_core::ShortcutAccent::CUSTOM:  return rgb24_to_ui_color(custom_rgb);
    case latter_core::ShortcutAccent::DEFAULT:
    default:                                   return fallback;
  }
}

void grid_tile(Rgb565Surface &it, int cx, int cy, int w, int h,
               const char *label, bool active, bool disabled,
               UiColor accent_c, UiColor text_c,
               UiFontView font,
               TileDrawIconFn draw_icon_fn, void *user_ctx,
               uint16_t widget_id = WidgetId::NONE, int16_t param = 0,
               bool inverted_badge = false, bool has_accent = false,
               uint8_t col_span = 1, uint8_t row_span = 1,
               int8_t entity_state = -1, UiFontView hero_font = nullptr,
               const char *subtitle = nullptr,
               bool enable_long_press = false,
               int8_t slot_idx = -1);

void icon_circle_button(Rgb565Surface &it, int cx, int cy, int r,
                        UiColor bg_c, UiColor brd_c,
                        UiColor icon_c,
                        TileDrawIconFn draw_icon_fn, void *user_ctx,
                        uint16_t widget_id = WidgetId::NONE,
                        uint8_t flags = kHitTap | kHitCircle,
                        int16_t param = 0, int hit_pad = -1,
                        int8_t slot_idx = -1,
                        WidgetPart part = WidgetPart::Primary);

void keypad_button(Rgb565Surface &it, int cx, int cy, int w, int h,
                   const char *label, UiColor bg_c, UiColor brd_c,
                   UiColor text_c, UiFontView font,
                   uint16_t widget_id = WidgetId::NONE, int16_t param = 0,
                   int8_t slot_idx = -1, uint8_t extra_flags = kHitRapid);

// ------------------------------------------------------------------------------
// 5. Interactive Hit-Registered Widgets, PIN Modal & SDF Horology Primitives
// ------------------------------------------------------------------------------
void toggle_switch(Rgb565Surface &it, int cx_sw, int cy_sw, bool is_on, UiColor active_col);

void toggle_card_row(Rgb565Surface &it, int cx, int y_mid, int w, int h,
                     const char *label, bool is_on, UiFontView font,
                     UiColor active_col, UiColor text_on, UiColor text_off,
                     uint16_t widget_id = WidgetId::NONE, int16_t param = 0,
                     int8_t slot_idx = -1);

void stepper_row(Rgb565Surface &it, int cx, int y_top, int h,
                 const char *const labels[4], UiFontView font,
                 UiColor col_text, uint16_t widget_id = WidgetId::STEPPER_BTN);

struct ColorWheelGeom {
  int cx{SCREEN_CX};
  int cy{SCREEN_CY};
  int outer_r_466{132};
  int inner_r_466{58};
  int max_r_px{0};
};

struct LightSegGeom {
  int cy;
  int h;
  int hit_h;
  constexpr int top_y() const noexcept { return cy - hit_h / 2; }
};

inline constexpr LightSegGeom area_light_seg_geom() noexcept {
  const auto ly = layout();
  const int seg_h = std::max(34, dp_px(38));
  const int hit_h = std::max(seg_h, ly.min_row_hit_px());
  const int back_hit_y0 = std::clamp(ly.back_y - dp_px(22), 0, ly.h - 1);
  const int seg_cy = back_hit_y0 - dp_px(4) - (hit_h + 1) / 2;
  return LightSegGeom{seg_cy, seg_h, hit_h};
}

inline constexpr ColorWheelGeom area_color_wheel_geom(bool has_mode_toggle = true,
                                                      bool has_bri_bar = true) noexcept {
  const auto ly = layout();
  if (ly.size_class == SizeClass::Expanded) {
    // 2-Column Studio view: wheel on left column, sliders/swatches live on right column.
    const int avail_h = std::max(120, (ly.back_y - dp_px(24)) - (ly.hdr_y + dp_px(28)));
    const int left_cx = ly.w / 4 + dp_px(18);
    const int max_r_h = avail_h / 2 - dp_px(8);
    const int max_r_w = (ly.w / 4) - dp_px(18);
    const int max_r = std::max(56, std::min(max_r_h, max_r_w));
    return ColorWheelGeom{left_cx, (ly.hdr_y + dp_px(28) + ly.back_y - dp_px(24)) / 2, 132, 58, max_r};
  }
  const int top_y = ly.hdr_y + ((ly.h < 400) ? dp_px(14) : dp_px(22));
  const int seg_top = has_mode_toggle ? (area_light_seg_geom().top_y() - dp_px(4))
                                      : (ly.back_y - dp_px(22));
  const int bri_h = has_bri_bar ? std::max(ly.min_hit_px(), dp_px(44)) : 0;
  const int bri_gap = has_bri_bar ? ((ly.h < 490) ? dp_px(4) : dp_px(8)) : 0;
  const int bot_y = seg_top - (has_bri_bar ? (bri_h + bri_gap) : 0);
  const int cy_w = (top_y + bot_y) / 2;
  const int max_r_h = std::max(44, (bot_y - top_y) / 2 - dp_px(3));
  const int max_r_w = std::max(44, ly.safe_span(cy_w, dp_px(14)) / 2 - dp_px(4));
  return ColorWheelGeom{SCREEN_CX, cy_w, 132, 58, std::min(max_r_h, max_r_w)};
}

inline constexpr ColorWheelGeom system_color_wheel_geom() noexcept {
  const auto ly = layout();
  const int top_y = ly.hdr_y + dp_px(18);
  const int bot_y = ly.back_y - dp_px(82);
  return ColorWheelGeom{SCREEN_CX, (top_y + bot_y) / 2, 148, 54, 0};
}

bool hsv_wheel_pick(int tx, int ty, const ColorWheelGeom &geom,
                    float &out_hue_deg, float &out_sat);

void hsv_color_wheel(Rgb565Surface &it, const ColorWheelGeom &geom,
                     float cur_hue_deg, float cur_sat,
                     UiColor col_bg, UiColor col_white,
                     uint16_t widget_id = WidgetId::COLOR_WHEEL_RING);

void confirm_modal(Rgb565Surface &it, int cx, const char *title,
                   const char *line1, const char *line2,
                   const char *cancel_lbl, const char *confirm_lbl,
                   UiColor confirm_border, UiColor confirm_bg,
                   UiFontView font_hdr, UiFontView font_body,
                   UiColor col_white, UiColor col_slate,
                   uint16_t cancel_wid = WidgetId::CONFIRM_CANCEL,
                   uint16_t confirm_wid = WidgetId::CONFIRM_ACCEPT);

void game_over_sheet(Rgb565Surface &it, int cx, int cy,
                     const char *title, UiColor title_col,
                     const char *score_line, const char *best_line, bool is_new_best,
                     const char *cta_lbl,
                     UiFontView font_hdr, UiFontView font_body,
                     UiColor theme_primary, UiColor col_white,
                     UiColor col_gold, UiColor col_slate,
                     uint16_t cta_wid = WidgetId::GAME_OVER_CTA);

enum class PinPadTargetKind : uint8_t {
  NONE = 0,
  AREA_ACTION = 1,
  ALARM_ACTION = 2,
  SHORTCUT_ACTION = 3,
  SETTINGS_UNLOCK = 4,
};

struct PinPadModalState {
  static constexpr uint8_t kMinDigits = 4;
  static constexpr uint8_t kMaxDigits = 12;
  static constexpr uint32_t kAutoDismissMs = 30000U;
  bool open{false};
  PinPadTargetKind target{PinPadTargetKind::NONE};
  char digits[13]{};
  uint8_t len{0};
  char prompt[40]{};
  char error_msg[32]{};
  uint32_t error_ms{0};
  uint32_t last_activity_ms{0};
};

PinPadModalState &pin_pad_state();
void pin_pad_scrub();
void pin_pad_open(PinPadTargetKind kind, const char *prompt_label, uint32_t now_ms = 0U);
bool pin_pad_press_digit(uint8_t digit, uint32_t now_ms = 0U);
void pin_pad_backspace(uint32_t now_ms = 0U);
bool is_perimeter_action_blocked(const std::string &policy, const std::string &domain_or_entity,
                                 const std::string &action, int level = 100);
bool requires_perimeter_pin_prompt(const std::string &policy, const std::string &domain_or_entity,
                                   const std::string &action, int level = 100);
bool requires_perimeter_pin_prompt(const std::string &policy, const std::string &domain_or_entity,
                                   const std::string &action, int level, uint16_t alarm_caps);

void pin_pad_modal(Rgb565Surface &it, int cx, uint32_t now_ms,
                   UiFontView font_key, UiFontView font_small,
                   UiColor theme_primary, UiColor col_white,
                   UiColor col_slate, UiColor col_red);

void draw_aa_line(Rgb565Surface &it, float x0, float y0, float x1, float y1,
                  float width, UiColor col, int alpha_max = 255);

void draw_aa_disc(Rgb565Surface &it, float cx, float cy, float r,
                  UiColor col, int alpha_max = 255);

void draw_aa_ring(Rgb565Surface &it, float cx, float cy, float r,
                  float thick, UiColor col, int alpha_max = 255);

void draw_aa_arc(Rgb565Surface &it, float cx, float cy, float r,
                 float thick, float prog, UiColor col, int alpha_max = 255);

// Dual-state upper-hemisphere Solar Arc (thick shadowed gold traversed + dashed silver remaining + subtle horizon glow).
void draw_aa_solar_arc(Rgb565Surface &it, float cx, float cy, float r,
                       float prog, float thick_trav, float thick_rem,
                       UiColor col_trav, UiColor col_rem, UiColor col_glow,
                       bool draw_horizon_glow = true);

void draw_aa_tapered_hand(Rgb565Surface &it, float cx, float cy, float angle_rad,
                          float tail_len, float tip_len, float root_w, float tip_w,
                          UiColor body_col, UiColor lume_col,
                          bool draw_lume = true, bool draw_shadow = true);

void render_analog_chapter_ring(Rgb565Surface &it, int cx, int cy, int r_dial,
                                UiColor cardinal_col, UiColor major_col,
                                UiColor minor_col, bool double_twelve = true);

void render_center_arbor_aa(Rgb565Surface &it, int cx, int cy,
                            UiColor outer_col, UiColor cap_col,
                            UiColor jewel_col);

struct VolumePopoverViewSpec {
  int vol_pct{-1};
  int vol_half_pct{-1};
  bool has_pct{false};
  bool half_step{false};
  bool muted{false};
  uint16_t pressed_wid{WidgetId::NONE};
  VolumePopoverWidgetIds wids{};
};

void render_volume_popover(Rgb565Surface &it, const UiFrameContext &ctx,
                           const VolumePopoverGeom &g,
                           const VolumePopoverViewSpec &spec);

void render_non_art_backdrop(Rgb565Surface &it, const UiFrameContext &ctx,
                             int dim_level = 0);

}  // namespace ui
}  // namespace latter_ui
