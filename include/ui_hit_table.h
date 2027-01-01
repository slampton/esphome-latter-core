#pragma once

// ==============================================================================
// Latter UI Co-Located Frame Hit Table & Touch Gesture State (include/ui_hit_table.h)
// Pure C++20 UI leaf — zero ESPHome, HAL, or runtime-state includes.
// Every interactive widget registers its exact rendered pixel bounds as it draws;
// TouchGestureEngine reads frame_hits() directly.
// ==============================================================================

#include "latter_touch_types.h"
#include "ui_panel_metrics.h"
#include "ui_widget_ids.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace latter_ui {

struct HitRegion {
  int16_t x0{0};
  int16_t y0{0};
  int16_t x1{0};
  int16_t y1{0};
  uint16_t widget_id{0};
  int16_t param{0};
  uint8_t flags{0};
  uint8_t hit_pad{0};
  int8_t slot_idx{-1};
  WidgetPart part{WidgetPart::Primary};

  constexpr int cx() const { return (static_cast<int>(x0) + static_cast<int>(x1)) / 2; }
  constexpr int cy() const { return (static_cast<int>(y0) + static_cast<int>(y1)) / 2; }
  constexpr int width() const { return static_cast<int>(x1) - static_cast<int>(x0) + 1; }
  constexpr int height() const { return static_cast<int>(y1) - static_cast<int>(y0) + 1; }
  constexpr int radius() const {
    const int w = width();
    const int h = height();
    return ((w < h) ? w : h) / 2;
  }
  constexpr bool contains(int tx, int ty) const {
    return tx >= x0 && tx <= x1 && ty >= y0 && ty <= y1;
  }
  constexpr bool contains_padded(int tx, int ty) const {
    const int pad = static_cast<int>(hit_pad);
    return tx >= (static_cast<int>(x0) - pad) && tx <= (static_cast<int>(x1) + pad) &&
           ty >= (static_cast<int>(y0) - pad) && ty <= (static_cast<int>(y1) + pad);
  }
  float norm_x(int tx) const {
    const int span = static_cast<int>(x1) - static_cast<int>(x0);
    if (span <= 0) return 0.0f;
    if (tx <= x0) return 0.0f;
    if (tx >= x1) return 1.0f;
    return static_cast<float>(tx - x0) / static_cast<float>(span);
  }
};
static_assert(sizeof(HitRegion) == 16, "HitRegion must stay compact at 16 bytes");

struct FrameHitTable {
  static constexpr uint8_t kMaxRegions = 192;
  HitRegion regions[kMaxRegions]{};
  uint8_t count{0};
  uint16_t dropped_count{0};
  uint16_t dropped_max{0};

  void clear() noexcept {
    count = 0;
    dropped_count = 0;
  }

  void clear_for_new_frame() noexcept {
    count = 0;
    dropped_count = 0;
  }

  void add_rect(int x0, int y0, int w, int h, uint16_t widget_id,
                uint8_t flags = kHitTap, int16_t param = 0, int hit_pad = 0,
                int8_t slot_idx = -1, WidgetPart part = WidgetPart::Primary);

  void add_centered_rect(int cx, int cy, int w, int h, uint16_t widget_id,
                         uint8_t flags = kHitTap, int16_t param = 0, int hit_pad = 0,
                         int8_t slot_idx = -1, WidgetPart part = WidgetPart::Primary) {
    add_rect(cx - w / 2, cy - h / 2, w, h, widget_id, flags, param, hit_pad, slot_idx, part);
  }

  void add_circle(int cx, int cy, int r, uint16_t widget_id,
                  uint8_t flags = kHitTap, int16_t param = 0, int hit_pad = 0,
                  int8_t slot_idx = -1, WidgetPart part = WidgetPart::Primary);

  const HitRegion *hit_test(int tx, int ty, uint8_t required_flags = kHitTap) const;
  const HitRegion *find_by_id(uint16_t widget_id) const;
  const HitRegion *find_by_id_param(uint16_t widget_id, int16_t param) const;
  const HitRegion *find_by_slot_part(uint16_t widget_id, int8_t slot_idx,
                                     WidgetPart part = WidgetPart::Primary) const;
  const HitRegion *find_region(uint16_t widget_id, int16_t param,
                               int8_t slot_idx, WidgetPart part) const;
};

FrameHitTable &frame_hits();

// ==============================================================================
// Standardized Touch Timing Constants, Gesture State & TouchRouter
// ==============================================================================
static constexpr uint32_t TOUCH_DEBOUNCE_RAPID     = 65;   // ms: Repeaters (Vol, Prev/Next, D-Pad, Steppers, Keypad)
static constexpr uint32_t TOUCH_DEBOUNCE_BUTTON    = 110;  // ms: Same-target stateful buttons & pills
static constexpr uint32_t TOUCH_DEBOUNCE_WAKE      = 150;  // ms: Post-wake settling lockout
static constexpr uint32_t TOUCH_DEBOUNCE_DISMISS   = 160;  // ms: Overlay/HUD dismissal
static constexpr uint32_t TOUCH_DEBOUNCE_SCROLL    = 160;  // ms: Page transitions & chevrons
static constexpr uint32_t TOUCH_GUARD_DISMISS      = 220;  // ms: Minimum post-wake delay
static constexpr uint32_t TOUCH_POST_SWIPE_LOCKOUT = 150;  // ms: Ignore moves right after swipe

inline uint32_t &touch_last_tap_ms() {
  static uint32_t s_last_tap_ms = 0;
  return s_last_tap_ms;
}

inline uint32_t &touch_last_target_key() {
  static uint32_t s_last_target_key = 0;
  return s_last_target_key;
}

inline constexpr uint32_t hit_cooldown_ms(const HitRegion *h) noexcept {
  if (h == nullptr) return TOUCH_DEBOUNCE_BUTTON;
  if ((h->flags & kHitNoDebounce) != 0U) return 0U;
  if ((h->flags & kHitDismiss) != 0U) return TOUCH_DEBOUNCE_DISMISS;
  if ((h->flags & kHitRapid) != 0U) return TOUCH_DEBOUNCE_RAPID;
  return TOUCH_DEBOUNCE_BUTTON;
}

inline bool touch_can_tap(uint32_t now_ms, uint32_t cooldown_ms = TOUCH_DEBOUNCE_BUTTON,
                          uint32_t target_key = 0) noexcept {
  const uint32_t last = touch_last_tap_ms();
  const uint32_t last_key = touch_last_target_key();
  if (last != 0U) {
    if (target_key != 0U && last_key != 0U && target_key != last_key) {
      if ((now_ms - last) < 15U) return false;
    } else {
      if ((now_ms - last) <= cooldown_ms) return false;
    }
  }
  return true;
}

inline void touch_commit_tap(uint32_t now_ms, uint32_t target_key = 0) noexcept {
  touch_last_tap_ms() = (now_ms == 0U) ? 1U : now_ms;
  touch_last_target_key() = target_key;
}

inline bool touch_allow_tap(uint32_t now_ms, uint32_t cooldown_ms = TOUCH_DEBOUNCE_BUTTON,
                            uint32_t target_key = 0) noexcept {
  if (!touch_can_tap(now_ms, cooldown_ms, target_key)) return false;
  touch_commit_tap(now_ms, target_key);
  return true;
}

struct TouchPt {
  int x = 0;
  int y = 0;
};

struct TouchGestureState {
  int start_x = 0;
  int start_y = 0;
  int last_x = 0;
  int last_y = 0;
  int max_travel = 0;
  int sample_count = 0;
  uint32_t start_ms = 0;
  uint32_t last_touch_ms = 0;
  uint32_t last_swipe_ms = 0;
  int start_page = 0;
  int start_context = 0;
  uint16_t long_press_wid = 0;
  int16_t long_press_param = 0;
  int8_t long_press_slot_idx = -1;
  WidgetPart long_press_part = WidgetPart::Primary;
  uint16_t pressed_wid = 0;
  uint16_t repeat_wid = 0;
  uint16_t slider_capture_wid = 0;
  int16_t slider_capture_param = 0;
  uint32_t last_repeat_ms = 0;
  bool active = false;
  bool swipe_committed = false;
  bool tap_cancelled = false;
  bool long_press_armed = false;
  bool long_press_fired = false;
  bool repeat_armed = false;
  bool repeat_fired = false;
  GestureAxisLock axis_lock = GestureAxisLock::None;
  uint8_t active_points = 0U;
  latter_core::TouchFrame current_frame{};
  bool pinch_active = false;
  bool multitouch_session = false;
  uint8_t pinch_id0 = 0xFFU;
  uint8_t pinch_id1 = 0xFFU;
  int16_t pinch_start_cx = 0;
  int16_t pinch_start_cy = 0;
  int16_t pinch_cx = 0;
  int16_t pinch_cy = 0;
  int16_t pinch_pan_dx = 0;
  int16_t pinch_pan_dy = 0;
  int16_t pinch_pan_anchor_x = 0;
  int16_t pinch_pan_anchor_y = 0;
  int16_t pinch_pan_base_dx = 0;
  int16_t pinch_pan_base_dy = 0;
  float pinch_start_dist = 0.0f;
  float pinch_dist = 0.0f;
  float pinch_base_scale = 1.0f;
  float pinch_scale = 1.0f;

  void begin(int tx, int ty, uint32_t now_ms, int page_id, int ctx_id) noexcept {
    start_x = tx;
    start_y = ty;
    last_x = tx;
    last_y = ty;
    max_travel = 0;
    sample_count = 1;
    start_ms = now_ms;
    last_touch_ms = now_ms;
    start_page = page_id;
    start_context = ctx_id;
    long_press_wid = 0;
    long_press_param = 0;
    long_press_slot_idx = -1;
    long_press_part = WidgetPart::Primary;
    pressed_wid = 0;
    repeat_wid = 0;
    slider_capture_wid = 0;
    slider_capture_param = 0;
    last_repeat_ms = 0;
    active = true;
    swipe_committed = false;
    tap_cancelled = false;
    long_press_armed = false;
    long_press_fired = false;
    repeat_armed = false;
    repeat_fired = false;
    axis_lock = GestureAxisLock::None;
    pinch_active = false;
    multitouch_session = false;
    pinch_id0 = 0xFFU;
    pinch_id1 = 0xFFU;
    pinch_pan_dx = 0;
    pinch_pan_dy = 0;
    pinch_pan_anchor_x = 0;
    pinch_pan_anchor_y = 0;
    pinch_pan_base_dx = 0;
    pinch_pan_base_dy = 0;
    pinch_start_dist = 0.0f;
    pinch_dist = 0.0f;
    pinch_base_scale = 1.0f;
    pinch_scale = 1.0f;
  }

  void update_multitouch(const latter_core::TouchFrame &frame) noexcept {
    current_frame = frame;
    active_points = frame.count;

    auto find_pt = [&](uint8_t id) noexcept -> const latter_core::TouchPointState * {
      const uint8_t lim = std::min<uint8_t>(frame.count, latter_core::TouchFrame::kMaxPoints);
      for (uint8_t i = 0U; i < lim; ++i) {
        if (frame.points[i].down && frame.points[i].id == id) {
          return &frame.points[i];
        }
      }
      return nullptr;
    };

    if (frame.count >= 2U && frame.has_point(0U) && frame.has_point(1U)) {
      if (!pinch_active) {
        const auto &p0 = frame.points[0];
        const auto &p1 = frame.points[1];
        const float dx = static_cast<float>(p1.x - p0.x);
        const float dy = static_cast<float>(p1.y - p0.y);
        const float dist = std::sqrt(dx * dx + dy * dy);
        const int16_t cx = static_cast<int16_t>((static_cast<int>(p0.x) + static_cast<int>(p1.x)) / 2);
        const int16_t cy = static_cast<int16_t>((static_cast<int>(p0.y) + static_cast<int>(p1.y)) / 2);
        pinch_active = true;
        pinch_id0 = p0.id;
        pinch_id1 = p1.id;
        if (!multitouch_session) {
          multitouch_session = true;
          pinch_start_cx = cx;
          pinch_start_cy = cy;
          pinch_base_scale = 1.0f;
          pinch_scale = 1.0f;
          pinch_pan_dx = 0;
          pinch_pan_dy = 0;
          pinch_pan_base_dx = 0;
          pinch_pan_base_dy = 0;
        } else {
          pinch_base_scale = pinch_scale;
          pinch_pan_base_dx = pinch_pan_dx;
          pinch_pan_base_dy = pinch_pan_dy;
        }
        pinch_pan_anchor_x = cx;
        pinch_pan_anchor_y = cy;
        pinch_start_dist = (dist > 1.0f) ? dist : 1.0f;
        pinch_dist = dist;
        pinch_cx = cx;
        pinch_cy = cy;
        tap_cancelled = true;
        long_press_armed = false;
        repeat_armed = false;
        pressed_wid = 0U;
        slider_capture_wid = 0U;
      } else {
        const latter_core::TouchPointState *p0 =
            (pinch_id0 != pinch_id1) ? find_pt(pinch_id0) : &frame.points[0];
        const latter_core::TouchPointState *p1 =
            (pinch_id0 != pinch_id1) ? find_pt(pinch_id1) : &frame.points[1];
        if (p0 == nullptr || p1 == nullptr || p0 == p1) {
          // One of the tracked fingers lifted while a 3rd finger remained down:
          // re-anchor onto the surviving pair with zero scale or pan discontinuity.
          p0 = &frame.points[0];
          p1 = &frame.points[1];
          const float dx = static_cast<float>(p1->x - p0->x);
          const float dy = static_cast<float>(p1->y - p0->y);
          const float dist = std::sqrt(dx * dx + dy * dy);
          const int16_t cx = static_cast<int16_t>((static_cast<int>(p0->x) + static_cast<int>(p1->x)) / 2);
          const int16_t cy = static_cast<int16_t>((static_cast<int>(p0->y) + static_cast<int>(p1->y)) / 2);
          pinch_id0 = p0->id;
          pinch_id1 = p1->id;
          pinch_base_scale = pinch_scale;
          pinch_start_dist = (dist > 1.0f) ? dist : 1.0f;
          pinch_dist = dist;
          pinch_pan_base_dx = pinch_pan_dx;
          pinch_pan_base_dy = pinch_pan_dy;
          pinch_pan_anchor_x = cx;
          pinch_pan_anchor_y = cy;
          pinch_cx = cx;
          pinch_cy = cy;
        } else {
          const float dx = static_cast<float>(p1->x - p0->x);
          const float dy = static_cast<float>(p1->y - p0->y);
          const float dist = std::sqrt(dx * dx + dy * dy);
          const int16_t cx = static_cast<int16_t>((static_cast<int>(p0->x) + static_cast<int>(p1->x)) / 2);
          const int16_t cy = static_cast<int16_t>((static_cast<int>(p0->y) + static_cast<int>(p1->y)) / 2);
          pinch_dist = dist;
          const float rel = (pinch_start_dist > 1.0f) ? (dist / pinch_start_dist) : 1.0f;
          pinch_scale = pinch_base_scale * rel;
          pinch_cx = cx;
          pinch_cy = cy;
          pinch_pan_dx = static_cast<int16_t>(pinch_pan_base_dx + (cx - pinch_pan_anchor_x));
          pinch_pan_dy = static_cast<int16_t>(pinch_pan_base_dy + (cy - pinch_pan_anchor_y));
        }
      }
    } else if (frame.count == 1U && frame.has_point(0U)) {
      if (multitouch_session) {
        const auto &p0 = frame.points[0];
        if (pinch_active || p0.id != pinch_id0) {
          // 2 -> 1 finger transition (or surviving finger handoff): re-anchor pan onto
          // the surviving finger so lifting one finger never causes a midpoint jump.
          pinch_active = false;
          pinch_id0 = p0.id;
          pinch_id1 = 0xFFU;
          pinch_pan_base_dx = pinch_pan_dx;
          pinch_pan_base_dy = pinch_pan_dy;
          pinch_pan_anchor_x = p0.x;
          pinch_pan_anchor_y = p0.y;
          pinch_cx = p0.x;
          pinch_cy = p0.y;
        } else {
          pinch_cx = p0.x;
          pinch_cy = p0.y;
          pinch_pan_dx = static_cast<int16_t>(pinch_pan_base_dx + (p0.x - pinch_pan_anchor_x));
          pinch_pan_dy = static_cast<int16_t>(pinch_pan_base_dy + (p0.y - pinch_pan_anchor_y));
        }
        tap_cancelled = true;
      } else {
        pinch_active = false;
      }
    } else {
      pinch_active = false;
      if (!multitouch_session) {
        pinch_start_dist = 0.0f;
        pinch_dist = 0.0f;
        pinch_base_scale = 1.0f;
        pinch_scale = 1.0f;
        pinch_pan_dx = 0;
        pinch_pan_dy = 0;
      }
    }
  }

  void arm_long_press(uint16_t wid, int16_t param = 0,
                      int8_t slot_idx = -1, WidgetPart part = WidgetPart::Primary) noexcept {
    long_press_wid = wid;
    long_press_param = param;
    long_press_slot_idx = slot_idx;
    long_press_part = part;
    long_press_armed = (wid != 0U);
    long_press_fired = false;
  }

  bool should_fire_long_press(uint32_t now_ms) const noexcept {
    if (!active || !long_press_armed || long_press_fired || tap_cancelled || swipe_committed) {
      return false;
    }
    const uint32_t elapsed = static_cast<uint32_t>(now_ms - start_ms);
    return (elapsed < 0x80000000U) && (elapsed >= kinematics::kLongPressHoldMs);
  }

  void mark_long_press_fired() noexcept {
    long_press_fired = true;
    long_press_armed = false;
    tap_cancelled = true;
  }

  void arm_repeat(uint16_t wid) noexcept {
    repeat_wid = wid;
    last_repeat_ms = 0U;
    repeat_armed = (wid != 0U);
    repeat_fired = false;
  }

  void clear_repeat() noexcept {
    repeat_wid = 0U;
    last_repeat_ms = 0U;
    repeat_armed = false;
    repeat_fired = false;
  }

  bool should_fire_repeat(uint32_t now_ms, uint32_t initial_delay_ms,
                          uint32_t interval_ms) const noexcept {
    if (!active || !repeat_armed || tap_cancelled || swipe_committed || repeat_wid == 0U) {
      return false;
    }
    const uint32_t anchor = repeat_fired ? last_repeat_ms : start_ms;
    const uint32_t thresh = repeat_fired ? interval_ms : initial_delay_ms;
    const uint32_t elapsed = static_cast<uint32_t>(now_ms - anchor);
    return (elapsed < 0x80000000U) && (elapsed >= thresh);
  }

  void mark_repeat_fired(uint32_t now_ms) noexcept {
    repeat_fired = true;
    last_repeat_ms = now_ms;
  }

  void record_move(int tx, int ty, uint32_t now_ms, int ppi) noexcept {
    last_touch_ms = now_ms;
    if (tx == last_x && ty == last_y) return;
    last_x = tx;
    last_y = ty;
    sample_count += 1;
    const int dx = tx - start_x;
    const int dy = ty - start_y;
    const int adx = (dx < 0) ? -dx : dx;
    const int ady = (dy < 0) ? -dy : dy;
    const int cur_dist = (adx > ady) ? adx : ady;
    if (cur_dist > max_travel) max_travel = cur_dist;

    const KinematicMetrics km = KinematicMetrics::for_ppi(ppi);
    if (max_travel > km.tap_slop_px) {
      tap_cancelled = true;
      long_press_armed = false;
      repeat_armed = false;
      pressed_wid = 0U;
    }
    if (axis_lock == GestureAxisLock::None && cur_dist >= km.axis_lock_px) {
      if (is_axis_dominant(dx, dy)) {
        axis_lock = GestureAxisLock::Horizontal;
      } else if (is_axis_dominant(dy, dx)) {
        axis_lock = GestureAxisLock::Vertical;
      }
    } else if (!swipe_committed && axis_lock != GestureAxisLock::Slider) {
      // Recover from an early touch-down jitter lock (e.g. thumb roll near a curved bezel or mode bar)
      // once displacement overwhelmingly dominates the orthogonal axis (>= 2x swipe_live_px at >= 2:1 ratio).
      const int break_px = km.swipe_live_px * 2;
      if (axis_lock == GestureAxisLock::Vertical && adx >= break_px && adx >= ady * 2) {
        axis_lock = GestureAxisLock::Horizontal;
      } else if (axis_lock == GestureAxisLock::Horizontal && ady >= break_px && ady >= adx * 2) {
        axis_lock = GestureAxisLock::Vertical;
      }
    }
  }
};

inline TouchGestureState &touch_gesture() {
  static TouchGestureState st;
  return st;
}

struct TouchRouter {
  inline bool allow_tap(uint32_t now_ms, uint32_t cooldown_ms = TOUCH_DEBOUNCE_BUTTON,
                        uint32_t target_key = 0) const {
    return touch_allow_tap(now_ms, cooldown_ms, target_key);
  }

  inline void note_tap(uint32_t now_ms, uint32_t target_key = 0) const {
    touch_last_tap_ms() = (now_ms == 0U) ? 1U : now_ms;
    touch_last_target_key() = target_key;
  }

  inline void clear_tap() const {
    touch_last_tap_ms() = 0U;
    touch_last_target_key() = 0U;
  }
};

inline TouchRouter &touch_router() {
  static TouchRouter s_router;
  return s_router;
}

}  // namespace latter_ui
