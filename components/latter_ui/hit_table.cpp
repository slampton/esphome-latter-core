#include "ui_hit_table.h"

namespace latter_ui {

namespace {
FrameHitTable g_frame_hits{};
}  // namespace

FrameHitTable &frame_hits() {
  return g_frame_hits;
}

void FrameHitTable::add_rect(int x0, int y0, int w, int h, uint16_t widget_id,
                             uint8_t flags, int16_t param, int hit_pad,
                             int8_t slot_idx, WidgetPart part) {
  if (w <= 0 || h <= 0) return;
  const int rx1 = x0 + w - 1;
  const int ry1 = y0 + h - 1;
  const uint8_t pad_u8 = static_cast<uint8_t>(
      hit_pad < 0 ? 0 : (hit_pad > 255 ? 255 : hit_pad));
  if (widget_id != 0) {
    for (uint8_t i = 0; i < count; i++) {
      if (regions[i].widget_id == widget_id &&
          regions[i].param == param &&
          regions[i].slot_idx == slot_idx &&
          regions[i].part == part) {
        regions[i].x0 = static_cast<int16_t>(x0);
        regions[i].y0 = static_cast<int16_t>(y0);
        regions[i].x1 = static_cast<int16_t>(rx1);
        regions[i].y1 = static_cast<int16_t>(ry1);
        regions[i].flags = flags;
        regions[i].hit_pad = pad_u8;
        return;
      }
    }
  }
  if (count >= kMaxRegions) {
    ++dropped_count;
    if (dropped_count > dropped_max) dropped_max = dropped_count;
    return;
  }
  HitRegion &reg = regions[count++];
  reg.x0 = static_cast<int16_t>(x0);
  reg.y0 = static_cast<int16_t>(y0);
  reg.x1 = static_cast<int16_t>(rx1);
  reg.y1 = static_cast<int16_t>(ry1);
  reg.widget_id = widget_id;
  reg.param = param;
  reg.flags = flags;
  reg.hit_pad = pad_u8;
  reg.slot_idx = slot_idx;
  reg.part = part;
}

void FrameHitTable::add_circle(int cx, int cy, int r, uint16_t widget_id,
                               uint8_t flags, int16_t param, int hit_pad,
                               int8_t slot_idx, WidgetPart part) {
  if (r <= 0) return;
  add_rect(cx - r, cy - r, 2 * r + 1, 2 * r + 1, widget_id, flags, param, hit_pad, slot_idx, part);
}

const HitRegion *FrameHitTable::hit_test(int tx, int ty, uint8_t required_flags) const {
  // Pass 1: exact drawn bounds in reverse z-order (top-most drawn widgets win first).
  for (int i = static_cast<int>(count) - 1; i >= 0; i--) {
    const HitRegion &reg = regions[i];
    if ((reg.flags & required_flags) != required_flags) continue;
    if (!reg.contains(tx, ty)) continue;
    if ((reg.flags & kHitCircle) != 0U) {
      const int dx = tx - reg.cx();
      const int dy = ty - reg.cy();
      const int r = reg.radius() + 4;
      if (dx * dx + dy * dy > r * r) continue;
    }
    return &reg;
  }

  // Pass 2: ergonomic hit_pad halo (D-019 >= 7 mm touch targets) with nearest-center tie-break.
  const HitRegion *best = nullptr;
  int best_d2 = 0x7fffffff;
  for (int i = static_cast<int>(count) - 1; i >= 0; i--) {
    const HitRegion &reg = regions[i];
    if (reg.hit_pad == 0U) continue;
    if ((reg.flags & required_flags) != required_flags) continue;
    if (!reg.contains_padded(tx, ty)) continue;
    const int dx = tx - reg.cx();
    const int dy = ty - reg.cy();
    const int d2 = dx * dx + dy * dy;
    if ((reg.flags & kHitCircle) != 0U) {
      const int r = reg.radius() + static_cast<int>(reg.hit_pad);
      if (d2 > r * r) continue;
    }
    if (d2 < best_d2) {
      best_d2 = d2;
      best = &reg;
    }
  }
  return best;
}

const HitRegion *FrameHitTable::find_by_id(uint16_t widget_id) const {
  if (widget_id == 0) return nullptr;
  for (int i = static_cast<int>(count) - 1; i >= 0; i--) {
    if (regions[i].widget_id == widget_id) return &regions[i];
  }
  return nullptr;
}

const HitRegion *FrameHitTable::find_by_id_param(uint16_t widget_id, int16_t param) const {
  if (widget_id == 0) return nullptr;
  for (int i = static_cast<int>(count) - 1; i >= 0; i--) {
    if (regions[i].widget_id == widget_id && regions[i].param == param) return &regions[i];
  }
  return nullptr;
}

const HitRegion *FrameHitTable::find_by_slot_part(uint16_t widget_id, int8_t slot_idx,
                                                  WidgetPart part) const {
  if (widget_id == 0) return nullptr;
  for (int i = static_cast<int>(count) - 1; i >= 0; i--) {
    if (regions[i].widget_id == widget_id &&
        regions[i].slot_idx == slot_idx &&
        regions[i].part == part) {
      return &regions[i];
    }
  }
  return nullptr;
}

const HitRegion *FrameHitTable::find_region(uint16_t widget_id, int16_t param,
                                            int8_t slot_idx, WidgetPart part) const {
  if (widget_id == 0) return nullptr;
  for (int i = static_cast<int>(count) - 1; i >= 0; i--) {
    if (regions[i].widget_id == widget_id &&
        regions[i].param == param &&
        regions[i].slot_idx == slot_idx &&
        regions[i].part == part) {
      return &regions[i];
    }
  }
  return find_by_slot_part(widget_id, slot_idx, part);
}

}  // namespace latter_ui
