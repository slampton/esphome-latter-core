#pragma once

// ==============================================================================
// Latter UI Multi-Rect 2px-Aligned Dirty-Region Tracker & Subpage Helpers
// (include/ui_dirty_band.h)
// Pure C++20 UI header — zero ESPHome or HAL includes.
// ==============================================================================

#include "ui_panel_metrics.h"
#include "ui_panel_traits.h"

#include <algorithm>
#include <cstdint>

namespace latter_ui {

struct DirtyRect {
  int16_t x0{0};
  int16_t y0{0};
  int16_t x1{-1};
  int16_t y1{-1};

  constexpr bool valid() const noexcept { return x1 >= x0 && y1 >= y0; }
  constexpr int width() const noexcept { return valid() ? (static_cast<int>(x1) - static_cast<int>(x0) + 1) : 0; }
  constexpr int height() const noexcept { return valid() ? (static_cast<int>(y1) - static_cast<int>(y0) + 1) : 0; }
  constexpr int32_t area() const noexcept { return static_cast<int32_t>(width()) * static_cast<int32_t>(height()); }

  constexpr bool intersects(const DirtyRect &o) const noexcept {
    return valid() && o.valid() && x0 <= o.x1 && x1 >= o.x0 && y0 <= o.y1 && y1 >= o.y0;
  }

  constexpr bool intersects_or_adjacent(const DirtyRect &o) const noexcept {
    if (!valid() || !o.valid()) return false;
    return static_cast<int>(x0) <= static_cast<int>(o.x1) + 1 &&
           static_cast<int>(x1) + 1 >= static_cast<int>(o.x0) &&
           static_cast<int>(y0) <= static_cast<int>(o.y1) + 1 &&
           static_cast<int>(y1) + 1 >= static_cast<int>(o.y0);
  }

  static constexpr DirtyRect union_of(const DirtyRect &a, const DirtyRect &b) noexcept {
    if (!a.valid()) return b;
    if (!b.valid()) return a;
    return DirtyRect{
        static_cast<int16_t>(a.x0 < b.x0 ? a.x0 : b.x0),
        static_cast<int16_t>(a.y0 < b.y0 ? a.y0 : b.y0),
        static_cast<int16_t>(a.x1 > b.x1 ? a.x1 : b.x1),
        static_cast<int16_t>(a.y1 > b.y1 ? a.y1 : b.y1),
    };
  }

  // Aligns any rectangle to 2px-aligned inclusive pixel coordinates on [0..screen_w-1, 0..screen_h-1].
  static constexpr DirtyRect aligned(int raw_x0, int raw_y0, int raw_x1, int raw_y1,
                                     int screen_w = SCREEN_W, int screen_h = SCREEN_H) noexcept {
    if (screen_w <= 0 || screen_h <= 0) return DirtyRect{0, 0, 0, 0};
    const int max_x = screen_w - 1;
    const int max_y = screen_h - 1;
    int lx = (raw_x0 <= raw_x1) ? raw_x0 : raw_x1;
    int hx = (raw_x0 <= raw_x1) ? raw_x1 : raw_x0;
    int ly = (raw_y0 <= raw_y1) ? raw_y0 : raw_y1;
    int hy = (raw_y0 <= raw_y1) ? raw_y1 : raw_y0;
    if (lx < 0) lx = 0;
    if (lx > max_x) lx = max_x;
    if (hx < 0) hx = 0;
    if (hx > max_x) hx = max_x;
    if (ly < 0) ly = 0;
    if (ly > max_y) ly = max_y;
    if (hy < 0) hy = 0;
    if (hy > max_y) hy = max_y;
    const int ax0 = lx & ~1;
    const int ax1 = (hx | 1) <= max_x ? (hx | 1) : max_x;
    const int ay0 = ly & ~1;
    const int ay1 = (hy | 1) <= max_y ? (hy | 1) : max_y;
    return DirtyRect{
        static_cast<int16_t>(ax0),
        static_cast<int16_t>(ay0),
        static_cast<int16_t>(ax1 < ax0 ? ax0 : ax1),
        static_cast<int16_t>(ay1 < ay0 ? ay0 : ay1),
    };
  }
};

// Bounded set of up to 4 pairwise-disjoint 2px-aligned dirty rectangles.
// Cascading overlap/adjacency merges collapse overlapping regions automatically;
// a 5th disjoint rect merges the minimum-waste pair so count never exceeds 4.
struct DirtyRectList {
  static constexpr uint8_t kMaxRects = 4U;

  DirtyRect rects[kMaxRects]{};
  uint8_t count{0U};

  constexpr void clear() noexcept { count = 0U; }
  constexpr bool empty() const noexcept { return count == 0U; }

  void add(const DirtyRect &r) noexcept {
    if (!r.valid()) return;
    DirtyRect cur = r;
    auto absorb_overlaps = [&]() noexcept {
      bool merged = true;
      while (merged) {
        merged = false;
        for (uint8_t i = 0U; i < count; ++i) {
          if (cur.intersects_or_adjacent(rects[i])) {
            cur = DirtyRect::union_of(cur, rects[i]);
            rects[i] = rects[--count];
            merged = true;
            break;
          }
        }
      }
    };
    absorb_overlaps();
    if (count < kMaxRects) {
      rects[count++] = cur;
      return;
    }
    // 5th disjoint rect: pick pair among {rects[0..3], cur} minimizing wasted union area.
    DirtyRect pool[kMaxRects + 1U] = {rects[0], rects[1], rects[2], rects[3], cur};
    uint8_t best_a = 0U;
    uint8_t best_b = 1U;
    int32_t best_waste = 0x7FFFFFFF;
    int32_t best_uarea = 0x7FFFFFFF;
    for (uint8_t a = 0U; a < kMaxRects + 1U; ++a) {
      for (uint8_t b = static_cast<uint8_t>(a + 1U); b < kMaxRects + 1U; ++b) {
        const DirtyRect u = DirtyRect::union_of(pool[a], pool[b]);
        const int32_t uarea = u.area();
        const int32_t waste = uarea - pool[a].area() - pool[b].area();
        if (waste < best_waste || (waste == best_waste && uarea < best_uarea)) {
          best_waste = waste;
          best_uarea = uarea;
          best_a = a;
          best_b = b;
        }
      }
    }
    const DirtyRect merged_pair = DirtyRect::union_of(pool[best_a], pool[best_b]);
    count = 0U;
    for (uint8_t i = 0U; i < kMaxRects + 1U; ++i) {
      if (i == best_a || i == best_b) continue;
      rects[count++] = pool[i];
    }
    cur = merged_pair;
    absorb_overlaps();
    rects[count++] = cur;
  }

  void add_raw(int x0, int y0, int x1, int y1,
               int screen_w = SCREEN_W, int screen_h = SCREEN_H) noexcept {
    add(DirtyRect::aligned(x0, y0, x1, y1, screen_w, screen_h));
  }

  DirtyRect bounding_union() const noexcept {
    if (count == 0U) return DirtyRect{0, 0, -1, -1};
    DirtyRect u = rects[0];
    for (uint8_t i = 1U; i < count; ++i) {
      u = DirtyRect::union_of(u, rects[i]);
    }
    return u;
  }

  bool intersects(int x0, int y0, int x1, int y1) const noexcept {
    const DirtyRect q{
        static_cast<int16_t>(x0), static_cast<int16_t>(y0),
        static_cast<int16_t>(x1), static_cast<int16_t>(y1)};
    for (uint8_t i = 0U; i < count; ++i) {
      if (rects[i].intersects(q)) return true;
    }
    return false;
  }

  bool contains_row(int y) const noexcept {
    for (uint8_t i = 0U; i < count; ++i) {
      if (y >= rects[i].y0 && y <= rects[i].y1) return true;
    }
    return false;
  }
};

struct DirtyBandTracker {
  int pending_y0{0};
  int pending_y1{SCREEN_H - 1};
  DirtyRectList pending_rects{};
  bool has_pending_band{false};
  bool force_full{true};

  int active_y0{0};
  int active_y1{SCREEN_H - 1};
  DirtyRectList active_rects{};
  bool active_full{true};
  bool active_idle_skip{false};

  int last_page{-1};
  int last_subpage{-1};
  uint32_t last_overlay_sig{0xFFFFFFFFU};
  int last_hhmm{-2};
  uint32_t last_idle_state_sig{0xFFFFFFFFU};
  uint16_t last_subfloor_gain_q8{256U};

  // Aligns any vertical span to 2px-aligned full-width rows:
  //   y0 -> even row (y0 & ~1), y1 -> odd row (min(SCREEN_H - 1, y1 | 1))
  static void align_band(int raw_y0, int raw_y1, int screen_h, int &out_y0, int &out_y1);

  void mark_rect(int x0, int y0, int x1, int y1);
  void mark_band(int y0, int y1);
  void mark_full();
  bool begin_frame(int page, int subpage, uint32_t overlay_sig,
                   bool anim_or_scroll_active = false,
                   int hhmm_key = -1, uint32_t idle_state_sig = 0U,
                   int home_clock_band_y1 = 0, bool live_sec_active = false);

  constexpr int band_y0() const { return active_y0; }
  constexpr int band_y1() const { return active_y1; }
  const DirtyRectList &rects() const noexcept { return active_rects; }
  constexpr bool is_full() const { return active_full; }
  constexpr bool is_idle_skip() const { return active_idle_skip; }
};

DirtyBandTracker &dirty_band();
void mark_dirty_rect(int x0, int y0, int x1, int y1);
void mark_dirty_band(int y0, int y1);
void mark_dirty_full();

inline constexpr int music_metadata_band_y1_for(int screen_h) noexcept {
  return (screen_h * 292 + 500) / 1000;
}
inline constexpr int music_metadata_band_y0() noexcept { return 0; }
inline constexpr int music_metadata_band_y1() noexcept { return music_metadata_band_y1_for(SCREEN_H); }

constexpr int compute_subpage_id(int gui_page, int home_subpage, int home_dock_pg,
                                 int music_mode, int active_game,
                                 int sys_mode, int sys_dash_pg, int sleep_pg, int disp_pg,
                                 int weather_sub, int area_sub, int rem_sub,
                                 int tools_sub, int tools_menu_pg, int timer_slot,
                                 int hub_tab,
                                 int time_sub = 0, int wc_pg = 0,
                                 int alarm_edit = 0,
                                 int hub_mode_pg = 0, int hub_drill = 0,
                                 int pinned_pg = 0, int cal_sub_id = 0,
                                 int cam_sub_id = 0) {
  switch (gui_page) {
    case 1:
      return (home_subpage & 0xFF) | ((home_dock_pg & 0xFF) << 8);
    case 2:
      return music_mode;
    case 3:
      return active_game;
    case 4:
      return (sys_mode & 0xFF) | ((sys_dash_pg & 0x0F) << 8) |
             ((sleep_pg & 0x0F) << 12) | ((disp_pg & 0x0F) << 16);
    case 5:
      return weather_sub;
    case 6:
      return area_sub;
    case 7:
      return rem_sub;
    case 8:
      return (tools_sub & 0xFF) | ((tools_menu_pg & 0xFF) << 8) |
             ((timer_slot & 0x0F) << 16);
    case 9:
      return (hub_tab & 0x0F) | ((hub_mode_pg & 0x0F) << 4) | ((hub_drill & 0xFF) << 8);
    case 10:
      return (time_sub & 0x0F) | ((wc_pg & 0x0F) << 4) |
             ((timer_slot & 0x0F) << 8) | ((alarm_edit & 0x0F) << 12);
    case 11:
      return pinned_pg & 0xFFFF;
    case 12:
      return cal_sub_id;
    case 13:
      return cam_sub_id;
    default:
      return 0;
  }
}

}  // namespace latter_ui
