#include "ui_pages.h"
#include "ui_app_module.h"
#include "touch_dispatch_internal.h"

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

namespace {

class ClockAppModule final : public IApp {
 public:
  int id() const noexcept override { return PageId::CLOCK; }
  const char *route() const noexcept override { return "app:clock"; }
  bool shows_hhmm(int) const noexcept override { return true; }
  void evict_psram() noexcept override {
    split_flap_cache_drop();
    nixie_cache_drop();
  }
  uint32_t state_rev(const UiFrameContext &ctx) const noexcept override {
    const auto &rs = ctx.state();
    const auto &prefs = ctx.prefs();
    uint32_t ch = 2166136261U;
    ch = (ch ^ weather_state().rev) * 16777619U;
    ch = (ch ^ static_cast<uint32_t>(effective_clock_face(prefs, rs, ctx.now_ms) + 1U)) * 16777619U;
    ch = (ch ^ ((prefs.show_clock_seconds ? 1U : 0U) |
                (prefs.clock_show_weather ? 2U : 0U) |
                (prefs.clock_show_alarm ? 4U : 0U))) * 16777619U;
    ch = (ch ^ rs.alarms.snooze_until) * 16777619U;
    ch = (ch ^ static_cast<uint32_t>(prefs.alarm_count)) * 16777619U;
    const std::string_view sim_sv = effective_weather_sim_cstr(device_prefs_state(), rs, ctx.now_ms);
    for (char c : sim_sv) ch = (ch ^ static_cast<unsigned char>(c)) * 16777619U;
    return ch | 1U;
  }
  bool live_sec_active(const UiFrameContext &ctx) const noexcept override {
    return ctx.prefs().show_clock_seconds;
  }
  void render(Rgb565Surface &it, const UiFrameContext &ctx) override {
    render_clock_page(it, ctx);
  }
  bool on_hit(const HitEvent &ev) override {
    return ev.engine != nullptr &&
           ev.engine->handle_tap_home_area_(ev.tx, ev.ty, ev.now_ms, ev.hit, ev.widget_id);
  }
};

}  // namespace

IApp &clock_app_module() noexcept {
  static ClockAppModule s_mod{};
  return s_mod;
}

}  // namespace latter_ui
