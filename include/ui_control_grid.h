#pragma once

// ==============================================================================
// Latter UI Unified Multi-Column Control Tile Grid Engine
// (include/ui_control_grid.h)
// Pure C++20 UI header — zero ESPHome or HAL includes.
// Shared across Area Controls, Select Area, Time (Timers & Alarms), Home Hub Entry &
// Intercom (Call & Broadcast), Remote Devices, and Music (Library & Speakers) (D-114).
// ==============================================================================

#include "state/state_tile_grid.h"
#include "ui_widgets.h"

#include <algorithm>
#include <cstdint>

namespace latter_ui {

inline constexpr int control_tile_grid_cols() noexcept {
  return latter_core::area_card_grid_cols_for(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_CORNER_R,
      LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
}

inline constexpr int control_tile_grid_rows() noexcept {
  return latter_core::area_card_grid_rows_for(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_CORNER_R,
      LATTER_PANEL_PPI, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0);
}

inline constexpr int control_tile_grid_per_page() noexcept {
  return std::clamp(control_tile_grid_cols() * control_tile_grid_rows(), 2, 9);
}

// Remote -> Devices reserves a compact [ Power | Menu ] strip above the tile grid;
// cap non-round sub-520 px displays to 2 rows so 2-zone secondary tiles always meet
// D-019 physical hit-target floors across all 9 canonical panel geometries.
inline constexpr int remote_devices_grid_rows() noexcept {
  const int base_rows = control_tile_grid_rows();
  if (!LATTER_ROUND_DISPLAY && SCREEN_H < 520) {
    return std::min(base_rows, 2);
  }
  return base_rows;
}

inline constexpr int remote_devices_grid_per_page() noexcept {
  return std::clamp(control_tile_grid_cols() * remote_devices_grid_rows(), 2, 9);
}

// Time -> Timers & Alarms reserve a bottom canonical Add action pill above the mode bar;
// cap non-round sub-520 px displays to 2 rows so 4 two-zone tiles + the bottom Add pill
// always meet D-019 physical hit-target floors (Desk/Tablets keep 6..9 tiles per page;
// Mini Round 360x360R keeps 1x2 = 2 wide tiles).
inline constexpr int time_tile_grid_rows() noexcept {
  const int base_rows = control_tile_grid_rows();
  if (!LATTER_ROUND_DISPLAY && SCREEN_H < 520) {
    return std::min(base_rows, 2);
  }
  return base_rows;
}

inline constexpr int time_tile_grid_per_page() noexcept {
  return std::clamp(control_tile_grid_cols() * time_tile_grid_rows(), 2, 9);
}

// Home Hub -> Intercom Call reserves a top [ Call | Broadcast ] segmented toggle above the
// tile grid (plus mode bar below); cap non-round sub-640 px displays to 2 rows so tiles
// always meet D-019 physical hit-target floors while Desk (720x720) & Tablets keep 6..9 tiles.
inline constexpr int intercom_call_grid_rows() noexcept {
  const int base_rows = control_tile_grid_rows();
  if (LATTER_ROUND_DISPLAY && SCREEN_H < 400) {
    return 1;
  }
  if (!LATTER_ROUND_DISPLAY && SCREEN_H < 640) {
    return std::min(base_rows, 2);
  }
  return base_rows;
}

inline constexpr int intercom_call_grid_per_page() noexcept {
  return std::clamp(control_tile_grid_cols() * intercom_call_grid_rows(), 1, 9);
}

// Home Hub -> Intercom Broadcast reserves a bottom Speak action pill above the mode bar,
// plus the top [ Call | Broadcast ] segmented toggle when peer devices exist.
inline constexpr int intercom_broadcast_grid_rows(bool show_seg) noexcept {
  const int base_rows = control_tile_grid_rows();
  if (LATTER_ROUND_DISPLAY && SCREEN_H < 400) {
    return 1;
  }
  if (show_seg && (LATTER_ROUND_DISPLAY || layout().frame.h_dp < 450)) {
    return 1;
  }
  if (!LATTER_ROUND_DISPLAY && SCREEN_H < 640) {
    return std::min(base_rows, 2);
  }
  return base_rows;
}

inline constexpr int intercom_broadcast_grid_per_page(bool show_seg) noexcept {
  return std::clamp(control_tile_grid_cols() * intercom_broadcast_grid_rows(show_seg), 1, 9);
}

namespace ui {

struct ControlTileItem {
  const char *title{""};
  const char *subtitle{nullptr};
  bool active{false};
  bool medallion_lit{false};
  bool is_two_zone{false};
  bool show_chevron{false};
  bool is_text_only{false};
  bool has_rail{false};
  int rail_pct{0};
  UiColor accent_c{UiColor::WHITE};
  UiColor title_c{UiColor::WHITE};
  UiColor subtitle_c{UiColor::WHITE};
  const char *mdi_icon{nullptr};
  const char *mdi_fallback{nullptr};
  TileDrawIconFn draw_icon_fn{nullptr};
  void *icon_ctx{nullptr};
  uint16_t primary_wid{WidgetId::NONE};
  uint16_t medallion_wid{WidgetId::NONE};
  int16_t param{0};
};

inline ControlTileItem *control_tile_scratch() noexcept {
  static ControlTileItem s_tiles[9]{};
  return s_tiles;
}

struct ControlTileGridSpec {
  int page_id{0};
  int cur_page{0};
  int total_pages{1};
  int grid_top{0};
  int grid_bot{0};
  int max_rows_override{0};
  const ControlTileItem *items{nullptr};
  int item_count{0};
  const char *empty_message{""};
};

// Renders unified horizontal pager header (< TITLE > when total_pages > 1, plain header
// otherwise, plus optional page pips on single-row pagers) and returns the bezel-safe
// top Y coordinate for the tile grid below it.
int render_control_grid_header(Rgb565Surface &it, const UiFrameContext &ctx,
                               const char *title_upper, int cur_page_0,
                               int total_pages, bool show_pips = true,
                               bool *out_two_row = nullptr);

void render_control_tile_grid(Rgb565Surface &it, const UiFrameContext &ctx,
                              const ControlTileGridSpec &spec);

}  // namespace ui
}  // namespace latter_ui
