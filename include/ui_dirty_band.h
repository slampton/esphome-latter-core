#pragma once

// ==============================================================================
// Latter UI 1-Pass 2-Band 2px-Aligned Dirty-Region Tracker
// (include/ui_dirty_band.h)
// Pure C++20 UI header — zero ESPHome or HAL includes.
// ==============================================================================

#include "ui_panel_metrics.h"
#include "ui_panel_traits.h"

#include <algorithm>
#include <cstdint>

namespace latter_ui {

struct DirtyYBand {
  int16_t y0{0};
  int16_t y1{-1};

  constexpr bool valid() const noexcept { return y1 >= y0; }
  constexpr int height() const noexcept {
    return valid() ? (static_cast<int>(y1) - static_cast<int>(y0) + 1) : 0;
  }

  constexpr bool intersects(int qy0, int qy1) const noexcept {
    return valid() && qy0 <= qy1 && y0 <= qy1 && y1 >= qy0;
  }

  constexpr bool intersects_or_adjacent(const DirtyYBand &o) const noexcept {
    return valid() && o.valid() &&
           static_cast<int>(y0) <= static_cast<int>(o.y1) + 1 &&
           static_cast<int>(y1) + 1 >= static_cast<int>(o.y0);
  }

  static constexpr DirtyYBand union_of(const DirtyYBand &a, const DirtyYBand &b) noexcept {
    if (!a.valid()) return b;
    if (!b.valid()) return a;
    return DirtyYBand{
        static_cast<int16_t>(a.y0 < b.y0 ? a.y0 : b.y0),
        static_cast<int16_t>(a.y1 > b.y1 ? a.y1 : b.y1),
    };
  }

  // Aligns any vertical span to 2px-aligned inclusive row coordinates on [0..screen_h-1].
  static constexpr DirtyYBand aligned(int raw_y0, int raw_y1, int screen_h = SCREEN_H) noexcept {
    if (screen_h <= 0) return DirtyYBand{0, 0};
    const int max_y = screen_h - 1;
    int ly = (raw_y0 <= raw_y1) ? raw_y0 : raw_y1;
    int hy = (raw_y0 <= raw_y1) ? raw_y1 : raw_y0;
    if (ly < 0) ly = 0;
    if (ly > max_y) ly = max_y;
    if (hy < 0) hy = 0;
    if (hy > max_y) hy = max_y;
    const int ay0 = ly & ~1;
    const int ay1 = (hy | 1) <= max_y ? (hy | 1) : max_y;
    return DirtyYBand{
        static_cast<int16_t>(ay0),
        static_cast<int16_t>(ay1 < ay0 ? ay0 : ay1),
    };
  }
};

// Bounded sorted set of up to 2 pairwise-disjoint 2px-aligned horizontal dirty bands.
// Overlapping or adjacent bands collapse automatically; a 3rd disjoint band merges the
// adjacent pair with the smallest vertical gap so count never exceeds 2.
struct DirtyYBands {
  static constexpr uint8_t kMaxBands = 2U;

  DirtyYBand bands[kMaxBands]{};
  uint8_t count{0U};

  constexpr void clear() noexcept { count = 0U; }
  constexpr bool empty() const noexcept { return count == 0U; }

  constexpr void add(const DirtyYBand &b) noexcept {
    if (!b.valid()) return;
    DirtyYBand cur = b;
    bool merged = true;
    while (merged) {
      merged = false;
      for (uint8_t i = 0U; i < count; ++i) {
        if (cur.intersects_or_adjacent(bands[i])) {
          cur = DirtyYBand::union_of(cur, bands[i]);
          for (uint8_t j = i; j + 1U < count; ++j) {
            bands[j] = bands[j + 1U];
          }
          --count;
          merged = true;
          break;
        }
      }
    }
    if (count == 0U) {
      bands[0] = cur;
      count = 1U;
      return;
    }
    if (count == 1U) {
      if (cur.y0 < bands[0].y0) {
        bands[1] = bands[0];
        bands[0] = cur;
      } else {
        bands[1] = cur;
      }
      count = 2U;
      return;
    }
    DirtyYBand pool[3] = {bands[0], bands[1], cur};
    if (pool[1].y0 < pool[0].y0) std::swap(pool[0], pool[1]);
    if (pool[2].y0 < pool[1].y0) std::swap(pool[1], pool[2]);
    if (pool[1].y0 < pool[0].y0) std::swap(pool[0], pool[1]);
    const int gap01 = static_cast<int>(pool[1].y0) - static_cast<int>(pool[0].y1) - 1;
    const int gap12 = static_cast<int>(pool[2].y0) - static_cast<int>(pool[1].y1) - 1;
    if (gap01 <= gap12) {
      bands[0] = DirtyYBand::union_of(pool[0], pool[1]);
      bands[1] = pool[2];
    } else {
      bands[0] = pool[0];
      bands[1] = DirtyYBand::union_of(pool[1], pool[2]);
    }
    count = 2U;
  }

  constexpr void add_raw(int y0, int y1, int screen_h = SCREEN_H) noexcept {
    add(DirtyYBand::aligned(y0, y1, screen_h));
  }

  constexpr DirtyYBand bounding_union() const noexcept {
    if (count == 0U) return DirtyYBand{0, -1};
    return (count == 1U) ? bands[0] : DirtyYBand::union_of(bands[0], bands[1]);
  }

  constexpr bool intersects(int y0, int y1) const noexcept {
    for (uint8_t i = 0U; i < count; ++i) {
      if (bands[i].intersects(y0, y1)) return true;
    }
    return false;
  }

  constexpr bool contains_row(int y) const noexcept {
    for (uint8_t i = 0U; i < count; ++i) {
      if (y >= bands[i].y0 && y <= bands[i].y1) return true;
    }
    return false;
  }
};

struct DirtyBandTracker {
  int pending_y0{0};
  int pending_y1{SCREEN_H - 1};
  DirtyYBands pending_bands{};
  bool has_pending_band{false};
  bool force_full{true};

  int active_y0{0};
  int active_y1{SCREEN_H - 1};
  DirtyYBands active_bands{};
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

  void mark_band(int y0, int y1);
  void mark_full();
  bool begin_frame(int page, int subpage, uint32_t overlay_sig,
                   bool anim_or_scroll_active = false,
                   int hhmm_key = -1, uint32_t idle_state_sig = 0U,
                   int home_clock_band_y1 = 0, bool live_sec_active = false);

  constexpr int band_y0() const { return active_y0; }
  constexpr int band_y1() const { return active_y1; }
  const DirtyYBands &bands() const noexcept { return active_bands; }
  constexpr bool is_full() const { return active_full; }
  constexpr bool is_idle_skip() const { return active_idle_skip; }
};

DirtyBandTracker &dirty_band();
void mark_dirty_band(int y0, int y1);
void mark_dirty_full();

inline constexpr int music_metadata_band_y1_for(int screen_h) noexcept {
  return (screen_h * 292 + 500) / 1000;
}
inline constexpr int music_metadata_band_y0() noexcept { return 0; }
inline constexpr int music_metadata_band_y1() noexcept { return music_metadata_band_y1_for(SCREEN_H); }

}  // namespace latter_ui
