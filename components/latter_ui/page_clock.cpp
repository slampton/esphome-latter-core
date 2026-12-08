#include "ui_pages.h"

namespace latter_ui {
using namespace latter_core;

// ==============================================================================
// Page 0: Clock App (delegates to Unified 8-Face Clock Engine in clock_faces.cpp)
// ==============================================================================

void render_clock_page(Rgb565Surface &it, const UiFrameContext &ctx) {
  const auto &rs = ctx.state();
  const auto &prefs = ctx.prefs();

  uint8_t face_idx = effective_clock_face(prefs, rs, ctx.now_ms);
  const bool sc_override = rs.showcase.is_active(ctx.now_ms) && rs.showcase.clock_face_override >= 0;
  if (!sc_override && !ctx.clock_face_style_opt.empty()) {
    const int opt_idx = find_pref_option_index(
        std::span<const std::string_view>{kPrefOptsClockFace}, ctx.clock_face_style_opt.sv());
    if (opt_idx >= 0) {
      face_idx = static_cast<uint8_t>(opt_idx);
    }
  }

  frame_hits().add_rect(0, 0, SCREEN_W, SCREEN_H, WidgetId::HOME_TIME_READOUT, kHitTap);
  render_clock_face(it, ctx, face_idx, ClockRenderMode::ActiveApp);
}

}  // namespace latter_ui
