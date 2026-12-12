#pragma once

// ==============================================================================
// Latter Physical Nixie Vacuum-Tube Clock Renderer (Internal Header)
// (components/latter_ui/clock_nixie_internal.h)
// Component-local internal header; NOT part of staged include/ public API.
// ==============================================================================

#include "ui_pages.h"

namespace latter_ui {

struct NixieTubeRect {
  int x0{0};
  int y0{0};
  int w{0};
  int h{0};
  int pip_h{0};
  int sock_h{0};
  bool is_sec{false};
};

struct NixieColonRect {
  int cx{0};
  int y0{0};
  int w{0};
  int h{0};
  int pip_h{0};
  int sock_h{0};
};

struct NixieClockLayout {
  int tube_count{4};
  int colon_count{1};
  NixieTubeRect tubes[6]{};
  NixieColonRect colons[2]{};
  int top_y0{0};
  int bot_y1{0};
  bool six_tube{false};
};

NixieClockLayout compute_nixie_clock_layout(int cx, int cy, bool show_live_sec) noexcept;

void render_nixie_clock_bank(Rgb565Surface &it, const UiFrameContext &ctx,
                             ClockRenderMode mode, int ox, int oy,
                             int &out_top_y0, int &out_bot_y1, bool &out_six_tube);

void nixie_cache_drop() noexcept;

}  // namespace latter_ui
