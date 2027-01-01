#pragma once

// ==============================================================================
// Latter ESPHome Display & Cadence Scheduler Bridge (include/ui_esphome_display.h)
// ESPHome Display Bridge — SOLE UI header permitted to include
// esphome/components/display/display.h and DispBufferAccessor.
// ==============================================================================

#if __has_include("esphome/components/display/display.h")

#include "esphome/core/defines.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"
#include "esphome/components/display/display.h"

#if defined(USE_ESP32_VARIANT_ESP32P4) && __has_include("esphome/components/mipi_dsi/mipi_dsi.h")
#include "esphome/components/mipi_dsi/mipi_dsi.h"
#endif

#ifdef USE_API
#if __has_include("esphome/components/api/api_server.h")
#include "esphome/components/api/api_server.h"
#endif
#endif

#include "esphome_bridge.h"
#include "hal_display_lifecycle.h"
#include "hal_link_report.h"
#include "hal_panel_power.h"
#include "hal_touch.h"
#include "hal_video_stream.h"
#include "ui_compositor.h"
#include "ui_pages.h"
#include "ui_touch_engine.h"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <type_traits>

namespace latter_ui {

template <typename DispT, bool IsFinal = std::is_final_v<DispT>>
struct DispBufferAccessor {
  static constexpr bool kSupportsMultiRect = false;
  static uint8_t *get(DispT *) { return nullptr; }
  static bool mark_dirty_rect(DispT *, int, int, int, int) { return false; }
};

template <typename DispT>
struct DispBufferAccessor<DispT, false> : DispT {
  static constexpr bool kSupportsMultiRect = false;
  static uint8_t *get(DispT *d) {
    if constexpr (requires { &DispBufferAccessor::buffer_; }) {
      return reinterpret_cast<uint8_t *>(d->*(&DispBufferAccessor::buffer_));
    } else {
      return nullptr;
    }
  }

  static bool mark_dirty_rect(DispT *d, int x0, int y0, int x1, int y1) {
    if (d == nullptr || x1 < x0 || y1 < y0) return false;
    if constexpr (requires {
                    &DispBufferAccessor::x_low_;
                    &DispBufferAccessor::y_low_;
                    &DispBufferAccessor::x_high_;
                    &DispBufferAccessor::y_high_;
                  }) {
      auto &xl = d->*(&DispBufferAccessor::x_low_);
      auto &yl = d->*(&DispBufferAccessor::y_low_);
      auto &xh = d->*(&DispBufferAccessor::x_high_);
      auto &yh = d->*(&DispBufferAccessor::y_high_);
      using CoordT = std::decay_t<decltype(xl)>;
      const auto cx0 = static_cast<CoordT>(std::max(0, x0));
      const auto cy0 = static_cast<CoordT>(std::max(0, y0));
      const auto cx1 = static_cast<CoordT>(std::max(0, x1));
      const auto cy1 = static_cast<CoordT>(std::max(0, y1));
      if (cx0 < xl) xl = cx0;
      if (cy0 < yl) yl = cy0;
      if (cx1 > xh) xh = cx1;
      if (cy1 > yh) yh = cy1;
      return true;
    } else {
      return false;
    }
  }
};

#if defined(USE_ESP32_VARIANT_ESP32P4) && __has_include("esphome/components/mipi_dsi/mipi_dsi.h")
template <>
struct DispBufferAccessor<esphome::mipi_dsi::MipiDsi, true> {
  static constexpr bool kSupportsMultiRect = true;
  static uint8_t *get(esphome::mipi_dsi::MipiDsi *d) {
    return ::latter_core::get_mipi_dsi_buffer(d);
  }
  static bool mark_dirty_rect(esphome::mipi_dsi::MipiDsi *d, int x0, int y0, int x1, int y1) {
    if (d == nullptr || x1 < x0 || y1 < y0) return false;
    ::latter_core::mark_mipi_dsi_dirty_rect(d, x0, y0, x1 - x0 + 1, y1 - y0 + 1);
    return true;
  }
};
#endif

inline void probe_frame_buffer_endian(esphome::display::Display &it, uint16_t *buf16) {
  if (buf16 == nullptr) {
    active_frame_endian_mode() = 0;
    return;
  }
  const uint16_t orig_px0 = buf16[0];
  it.draw_pixel_at(0, 0, esphome::Color(255, 0, 0));
  const uint16_t red_probe = buf16[0];
  buf16[0] = orig_px0;
  int probed = 0;
  if (red_probe == 0xF800U) {
    probed = 1;
  } else if (red_probe == 0x00F8U) {
    probed = 2;
  } else if (red_probe == 0x001FU) {
    probed = 3;
  } else if (red_probe == 0x1F00U) {
    probed = 4;
  }
  if constexpr (kFixedFrameEndianMode > 0) {
    if (probed != kFixedFrameEndianMode) {
      ESP_LOGE("disp_fb",
               "Framebuffer endian mismatch (probed=%d expected=%d); falling back to Display path",
               probed, kFixedFrameEndianMode);
      active_frame_endian_mode() = 0;
      return;
    }
  }
  active_frame_endian_mode() = probed;
  ESP_LOGD("disp_fb", "Bound direct RGB565 framebuffer: ptr=%p endian_mode=%d (fixed=%d)",
           static_cast<void *>(buf16), active_frame_endian_mode(), kFixedFrameEndianMode);
}

struct DisplayUpdateScheduler {
  static inline uint32_t &weather_due_ms_ref() {
    return weather_step_due_ms_ref();
  }

  static inline bool &weather_step_is_band_ref() noexcept {
    static bool is_band = false;
    return is_band;
  }

  static inline bool weather_step_pending(uint32_t now_ms) {
    return is_weather_step_pending(now_ms);
  }

  static void request_post_frame(const esphome::Component *comp, void (*fn)()) {
    if (comp == nullptr || fn == nullptr) return;
    latter_core::schedule_core_timeout(kTimeoutFbClearId, 0U, [fn]() { fn(); });
  }

  static void request_post_frame_raw(void *comp, void (*fn)()) {
    request_post_frame(static_cast<const esphome::Component *>(comp), fn);
  }

  struct PendingWeatherArm {
    bool pending = false;
    uint32_t target_period_ms = 0U;
    bool is_band = false;
    int y0 = 0;
    int y1 = 0;
  };

  static inline PendingWeatherArm &pending_weather_arm_() noexcept {
    static PendingWeatherArm st{};
    return st;
  }

  static inline uint32_t compute_weather_post_idle_ms_(uint32_t last_frame_ms) noexcept {
    const auto &rt = latter_core::latter_runtime();
    const bool spk_busy = rt.is_speaker_busy();
    const bool mww_busy = !spk_busy && rt.is_mww_running();
    return compute_weather_post_idle_ms(
        LATTER_CHIP_P4 != 0, LATTER_DSI_IRAM_SAFE != 0, spk_busy, mww_busy, last_frame_ms);
  }

  static void cancel_weather_step() noexcept {
    pending_weather_arm_().pending = false;
    weather_due_ms_ref() = 0U;
    weather_step_is_band_ref() = false;
    latter_core::cancel_core_timeout(kTimeoutWeatherStepId);
  }

  template <typename DispT>
  static void arm_weather_timeout_(DispT *disp, uint32_t target_period_ms, bool is_band, int y0, int y1) {
    if (disp == nullptr || latter_core::screen_is_off_standby() || latter_core::disp_poller_held() ||
        latter_core::runtime_state().voice.wake_word_verifying) {
      return;
    }
    const uint32_t now_m = esphome::millis();
    const bool inside_render = disp_render_in_flight(now_m);
    const uint32_t elapsed_start = now_m - last_disp_update_ms();
    const uint32_t end_dur = last_disp_update_end_ms() - last_disp_update_ms();
    const uint32_t last_frame_ms =
        inside_render ? elapsed_start : ((end_dur < 500U) ? end_dur : elapsed_start);
    const uint32_t min_post_idle_ms = compute_weather_post_idle_ms_(last_frame_ms);
    uint32_t delay_ms = (elapsed_start < target_period_ms) ? (target_period_ms - elapsed_start) : 0U;
    if (inside_render) {
      delay_ms = std::max<uint32_t>(delay_ms, min_post_idle_ms);
    } else {
      const uint32_t elapsed_end = now_m - last_disp_update_end_ms();
      if (elapsed_end < min_post_idle_ms) {
        delay_ms = std::max<uint32_t>(delay_ms, min_post_idle_ms - elapsed_end);
      }
    }
    weather_due_ms_ref() = (now_m + delay_ms == 0U) ? 1U : (now_m + delay_ms);
    weather_step_is_band_ref() = is_band;
    latter_core::schedule_core_timeout(
        kTimeoutWeatherStepId, delay_ms, [disp, is_band, y0, y1]() {
          weather_due_ms_ref() = 0U;
          weather_step_is_band_ref() = false;
          pending_weather_arm_().pending = false;
          if (latter_core::screen_is_off_standby() || latter_core::disp_poller_held() ||
              latter_core::runtime_state().voice.wake_word_verifying) {
            return;
          }
          if (disp_render_in_flight(esphome::millis())) return;
          if (is_band) mark_dirty_band(y0, y1);
          else mark_dirty_full();
          run_disp_update_(disp);
        });
  }

  template <typename DispT>
  static void run_disp_update_(DispT *disp) {
    pending_weather_arm_().pending = false;
    const bool full_frame_due = dirty_band().force_full || !dirty_band().has_pending_band;
    if (full_frame_due) {
      latter_core::cancel_core_timeout(kTimeoutAsyncDrawId);
      latter_core::cancel_core_timeout(kTimeoutWeatherStepId);
      weather_due_ms_ref() = 0U;
      weather_step_is_band_ref() = false;
    }
    disp->update();
    latter_core::hal_touch_pump();
    latter_core::cancel_core_timeout(kTimeoutFbClearId);
    fb_clear_after_update();
    if (pending_weather_arm_().pending) {
      const PendingWeatherArm arm = pending_weather_arm_();
      pending_weather_arm_().pending = false;
      arm_weather_timeout_(disp, arm.target_period_ms, arm.is_band, arm.y0, arm.y1);
    }
  }

  template <typename DispT>
  static void request_ptr(DispT *disp) {
    if (disp != nullptr && !latter_core::screen_is_off_standby() && !latter_core::disp_poller_held()) {
      const uint32_t delay_ms = disp_render_in_flight(esphome::millis()) ? 4U : 0U;
      latter_core::schedule_core_timeout(
          kTimeoutAsyncDrawId, delay_ms, [disp]() {
            if (latter_core::screen_is_off_standby() || latter_core::disp_poller_held()) return;
            run_disp_update_(disp);
          });
    }
  }

  // Coalesce burst Protocol v1 pushes onto the same kTimeoutAsyncDrawId slot so consecutive domain
  // arrivals collapse into 1-2 renders while any touch / alert / wake request_ptr() preempts at 0 ms.
  template <typename DispT>
  static void request_coalesced_ptr(DispT *disp, uint32_t coalesce_ms = 28U) {
    if (disp != nullptr && !latter_core::screen_is_off_standby() && !latter_core::disp_poller_held()) {
      const uint32_t now_m = ::esphome::millis();
      const uint32_t w_due = weather_due_ms_ref();
      if (w_due != 0U && !weather_step_is_band_ref()) {
        const int32_t rem_ms = static_cast<int32_t>(w_due - now_m);
        if (rem_ms >= -2 && rem_ms <= static_cast<int32_t>(coalesce_ms + 20U)) {
          return;
        }
      }
      const uint32_t delay_ms = std::max<uint32_t>(
          coalesce_ms, disp_render_in_flight(now_m) ? 4U : 0U);
      latter_core::schedule_core_timeout(
          kTimeoutAsyncDrawId, delay_ms, [disp]() {
            if (latter_core::screen_is_off_standby() || latter_core::disp_poller_held()) return;
            run_disp_update_(disp);
          });
    }
  }

  template <typename DispT>
  static void request_anim_ptr(DispT *disp) {
    if (disp != nullptr && !latter_core::screen_is_off_standby() && !latter_core::disp_poller_held()) {
#if defined(CONFIG_IDF_TARGET_ESP32P4)
      constexpr uint32_t kFrameMs = 18U;
      constexpr uint32_t kMinPostIdleMs = 6U;
#else
      constexpr uint32_t kFrameMs = 26U;
      constexpr uint32_t kMinPostIdleMs = 10U;
#endif
      const uint32_t now_m = esphome::millis();
      const bool inside_render = disp_render_in_flight(now_m);
      const uint32_t elapsed_start = now_m - last_disp_update_ms();
      const uint32_t elapsed_end = now_m - last_disp_update_end_ms();
      const uint32_t end_dur = last_disp_update_end_ms() - last_disp_update_ms();
      const uint32_t last_frame_ms =
          inside_render ? elapsed_start : ((end_dur < 500U) ? end_dur : elapsed_start);
      const uint32_t eff_post_idle =
          (last_frame_ms >= 32U && last_frame_ms < 500U) ? std::max<uint32_t>(kMinPostIdleMs, 18U)
                                                         : kMinPostIdleMs;
      uint32_t delay_ms = (elapsed_start < kFrameMs) ? (kFrameMs - elapsed_start) : 0U;
      if (inside_render) {
        delay_ms = std::max<uint32_t>(delay_ms, std::max<uint32_t>(8U, eff_post_idle));
      } else if (elapsed_end < eff_post_idle) {
        delay_ms = std::max<uint32_t>(delay_ms, eff_post_idle - elapsed_end);
      }
      latter_core::schedule_core_timeout(
          kTimeoutAsyncDrawId, delay_ms, [disp]() {
            if (latter_core::screen_is_off_standby() || latter_core::disp_poller_held()) return;
            run_disp_update_(disp);
          });
    }
  }

  template <typename DispT>
  static void request_video_band_ptr(DispT *disp, int y0, int y1) {
    if (disp != nullptr && !latter_core::screen_is_off_standby() && !latter_core::disp_poller_held()) {
#if defined(CONFIG_IDF_TARGET_ESP32P4)
      constexpr uint32_t kFrameMs = 18U;
      constexpr uint32_t kMinPostIdleMs = 6U;
#else
      constexpr uint32_t kFrameMs = 26U;
      constexpr uint32_t kMinPostIdleMs = 10U;
#endif
      const uint32_t now_m = esphome::millis();
      const bool inside_render = disp_render_in_flight(now_m);
      uint32_t delay_ms = 0U;
      if (dirty_band().force_full) {
        delay_ms = inside_render ? 4U : 0U;
      } else {
        const uint32_t elapsed_start = now_m - last_disp_update_ms();
        const uint32_t elapsed_end = now_m - last_disp_update_end_ms();
        delay_ms = (elapsed_start < kFrameMs) ? (kFrameMs - elapsed_start) : 0U;
        if (inside_render) {
          delay_ms = std::max<uint32_t>(delay_ms, 8U);
        } else if (elapsed_end < kMinPostIdleMs) {
          delay_ms = std::max<uint32_t>(delay_ms, kMinPostIdleMs - elapsed_end);
        }
      }
      latter_core::schedule_core_timeout(
          kTimeoutAsyncDrawId, delay_ms, [disp, y0, y1]() {
            if (latter_core::screen_is_off_standby() || latter_core::disp_poller_held()) return;
            const auto &g = touch_gesture();
            if (!dirty_band().force_full &&
                should_defer_video_frame_for_touch(g.active, g.start_ms, esphome::millis())) {
              latter_core::video_client().rearm_frame_dirty();
              return;
            }
            mark_dirty_band(y0, y1);
            run_disp_update_(disp);
          });
    }
  }

  template <typename DispT>
  static void request_weather_impl_(DispT *disp, uint32_t target_period_ms, bool is_band, int y0, int y1) {
    if (disp != nullptr && !latter_core::screen_is_off_standby() && !latter_core::disp_poller_held()) {
      if (disp_render_in_flight(esphome::millis())) {
        pending_weather_arm_() = {true, target_period_ms, is_band, y0, y1};
      }
      arm_weather_timeout_(disp, target_period_ms, is_band, y0, y1);
    }
  }

  template <typename DispT>
  static void request_weather_ptr(DispT *disp, uint32_t target_period_ms) {
    request_weather_impl_(disp, target_period_ms, false, 0, 0);
  }

  template <typename DispT>
  static void request_weather_band_ptr(DispT *disp, uint32_t target_period_ms, int y0, int y1) {
    request_weather_impl_(disp, target_period_ms, true, y0, y1);
  }

  template <typename DispT>
  static void request_activity_rotate_ptr(DispT *disp, uint32_t delay_ms, int y0, int y1) {
    if (disp != nullptr && !latter_core::screen_is_off_standby() && !latter_core::disp_poller_held()) {
      latter_core::schedule_core_timeout(
          kTimeoutActivityRotateId, delay_ms, [disp, y0, y1]() {
            if (latter_core::screen_is_off_standby() || latter_core::disp_poller_held()) return;
            if (disp_render_in_flight(esphome::millis())) return;
            mark_dirty_band(y0, y1);
            run_disp_update_(disp);
          });
    }
  }
};

inline void esphome_fallback_print_cb(void *raw, int x, int y, const UiFontView &font,
                                      UiColor color, UiTextAlign align, const char *text,
                                      UiColor background, int cy0, int cy1) {
  auto *disp = static_cast<esphome::display::Display *>(raw);
  if (disp == nullptr || text == nullptr || *text == '\0') return;
  const int disp_w = disp->get_width();
  const int disp_h = disp->get_height();
  const int eff_cy0 = std::max(0, cy0);
  const int eff_cy1 = std::min(disp_h - 1, cy1);
  if (disp_w <= 0 || eff_cy1 < eff_cy0) return;

  if (font.is_external_font && font.handle != nullptr) {
    const bool need_clip = (eff_cy0 > 0 || eff_cy1 < disp_h - 1);
    if (need_clip) disp->start_clipping(0, eff_cy0, disp_w, eff_cy1 + 1);
    disp->print(
        x, y,
        static_cast<esphome::display::BaseFont *>(const_cast<void *>(font.handle)),
        static_cast<esphome::Color>(color),
        static_cast<esphome::display::TextAlign>(static_cast<uint8_t>(align)),
        text,
        static_cast<esphome::Color>(background));
    if (need_clip) disp->end_clipping();
    return;
  }
  render_fallback_glyphs(*disp, x, y, font, color, align, text, background, eff_cy0, eff_cy1);
}

inline Rgb565Surface make_esphome_surface(esphome::display::Display &it) noexcept {
  Rgb565Surface surf(it);
  surf.fallback_print_fn = &esphome_fallback_print_cb;
  return surf;
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline Rgb565Surface bind_frame_buffer(DispT *disp, esphome::display::Display &it) {
  set_fb_post_frame_hook(&DisplayUpdateScheduler::request_post_frame_raw);
  fb_clear_bind_raw(nullptr, nullptr);
  if (disp == nullptr || it.get_rotation() != esphome::display::DISPLAY_ROTATION_0_DEGREES) {
    active_frame_buf16() = nullptr;
    return make_esphome_surface(it);
  }
  uint8_t *raw = DispBufferAccessor<DispT>::get(disp);
  if (raw == nullptr) {
    // MipiDsi / MipiSpiBuffer allocate their framebuffer lazily inside check_buffer_() on the
    // first draw_pixel_at(). Trigger lazy allocation once so Frame #1 binds the direct RGB565
    // framebuffer instead of falling back to per-pixel virtual draw_pixel_at() calls.
    it.draw_pixel_at(0, 0, esphome::Color(0, 0, 0));
    raw = DispBufferAccessor<DispT>::get(disp);
    if (raw == nullptr) {
      active_frame_buf16() = nullptr;
      return make_esphome_surface(it);
    }
  }
  uint16_t *buf16 = reinterpret_cast<uint16_t *>(raw);
  static bool s_endian_probed = false;
  if (!s_endian_probed || active_frame_endian_mode() < 0) {
    s_endian_probed = true;
    probe_frame_buffer_endian(it, buf16);
  }
  active_frame_buf16() = (active_frame_endian_mode() > 0) ? buf16 : nullptr;
  fb_clear_bind_raw(static_cast<void *>(static_cast<esphome::Component *>(disp)), active_frame_buf16());
  return make_esphome_surface(it);
}

template <typename DispT>
inline Rgb565Surface bind_frame_buffer(DispT *const *disp_ptr, esphome::display::Display &it) {
  if (disp_ptr != nullptr) return bind_frame_buffer(*disp_ptr, it);
  return make_esphome_surface(it);
}

inline void sync_ctx_link_health(UiFrameContext &ctx) {
  auto &ls = latter_core::link_state();
#ifdef USE_API
  if (esphome::api::global_api_server != nullptr &&
      esphome::api::global_api_server->is_connected_with_state_subscription()) {
    if (!ls.ha_connected) {
      ls.ha_connected = true;
      ls.last_ha_connect_ms = ctx.now_ms;
    }
    ctx.ha_connected = true;
    ctx.ha_disconnect_ms = 0U;
    return;
  }
#endif
  if (latter_core::link_report().ha_clients > 0) {
    ctx.ha_connected = true;
    ctx.ha_disconnect_ms = 0U;
    return;
  }
  ctx.ha_connected = ls.ha_connected;
  ctx.ha_disconnect_ms = ls.last_ha_disconnect_ms;
}

// Thin Display& convenience overloads forwarding to Rgb565Surface
inline bool render_system_takeovers(esphome::display::Display &it, const UiFrameContext &ctx,
                                    const SystemTakeoverState &st) {
  Rgb565Surface surf = make_esphome_surface(it);
  return render_system_takeovers(surf, ctx, st);
}

inline void render_active_page(esphome::display::Display &it, const UiFrameContext &ctx) {
  Rgb565Surface surf = make_esphome_surface(it);
  render_active_page(surf, ctx);
}

inline void render_home_indicator_bar(esphome::display::Display &it, int cx, int y_pos = kHomeBarY,
                                      UiColor bar_col = kChromeHomePill) {
  Rgb565Surface surf = make_esphome_surface(it);
  render_home_indicator_bar(surf, cx, y_pos, bar_col);
}

inline void render_offline_pill(esphome::display::Display &it, const UiFrameContext &ctx) {
  Rgb565Surface surf = make_esphome_surface(it);
  render_offline_pill(surf, ctx);
}

inline void render_static_day_night_sky_base(esphome::display::Display &it, int cx, int cy, bool is_night) {
  Rgb565Surface surf = make_esphome_surface(it);
  render_static_day_night_sky_base(surf, cx, cy, is_night);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void schedule_disp_update(DispT *disp) {
  mark_dirty_full();
  DisplayUpdateScheduler::request_ptr(disp);
}

template <typename DispT>
inline void schedule_disp_update(DispT *const *disp_ptr) {
  mark_dirty_full();
  if (disp_ptr != nullptr) DisplayUpdateScheduler::request_ptr(*disp_ptr);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void schedule_coalesced_disp_update(DispT *disp, uint32_t coalesce_ms = 28U) {
  mark_dirty_full();
  DisplayUpdateScheduler::request_coalesced_ptr(disp, coalesce_ms);
}

template <typename DispT>
inline void schedule_coalesced_disp_update(DispT *const *disp_ptr, uint32_t coalesce_ms = 28U) {
  mark_dirty_full();
  if (disp_ptr != nullptr) DisplayUpdateScheduler::request_coalesced_ptr(*disp_ptr, coalesce_ms);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void schedule_band_disp_update(DispT *disp, int y0, int y1) {
  mark_dirty_band(y0, y1);
  DisplayUpdateScheduler::request_ptr(disp);
}

template <typename DispT>
inline void schedule_band_disp_update(DispT *const *disp_ptr, int y0, int y1) {
  mark_dirty_band(y0, y1);
  if (disp_ptr != nullptr) DisplayUpdateScheduler::request_ptr(*disp_ptr);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void schedule_anim_disp_update(DispT *disp) {
  mark_dirty_full();
  DisplayUpdateScheduler::request_anim_ptr(disp);
}

template <typename DispT>
inline void schedule_anim_disp_update(DispT *const *disp_ptr) {
  mark_dirty_full();
  if (disp_ptr != nullptr) DisplayUpdateScheduler::request_anim_ptr(*disp_ptr);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void request_anim_disp_update(DispT *disp) {
  DisplayUpdateScheduler::request_anim_ptr(disp);
}

template <typename DispT>
inline void request_anim_disp_update(DispT *const *disp_ptr) {
  if (disp_ptr != nullptr) DisplayUpdateScheduler::request_anim_ptr(*disp_ptr);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void schedule_anim_band_disp_update(DispT *disp, int y0, int y1) {
  mark_dirty_band(y0, y1);
  DisplayUpdateScheduler::request_anim_ptr(disp);
}

template <typename DispT>
inline void schedule_anim_band_disp_update(DispT *const *disp_ptr, int y0, int y1) {
  mark_dirty_band(y0, y1);
  if (disp_ptr != nullptr) DisplayUpdateScheduler::request_anim_ptr(*disp_ptr);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void schedule_video_band_disp_update(DispT *disp, int y0, int y1) {
  DisplayUpdateScheduler::request_video_band_ptr(disp, y0, y1);
}

template <typename DispT>
inline void schedule_video_band_disp_update(DispT *const *disp_ptr, int y0, int y1) {
  if (disp_ptr != nullptr) DisplayUpdateScheduler::request_video_band_ptr(*disp_ptr, y0, y1);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void schedule_weather_disp_update(DispT *disp, uint32_t target_period_ms) {
  DisplayUpdateScheduler::request_weather_ptr(disp, target_period_ms);
}

template <typename DispT>
inline void schedule_weather_disp_update(DispT *const *disp_ptr, uint32_t target_period_ms) {
  if (disp_ptr != nullptr) DisplayUpdateScheduler::request_weather_ptr(*disp_ptr, target_period_ms);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void schedule_weather_band_disp_update(DispT *disp, uint32_t target_period_ms, int y0, int y1) {
  DisplayUpdateScheduler::request_weather_band_ptr(disp, target_period_ms, y0, y1);
}

template <typename DispT>
inline void schedule_weather_band_disp_update(DispT *const *disp_ptr, uint32_t target_period_ms, int y0, int y1) {
  if (disp_ptr != nullptr) DisplayUpdateScheduler::request_weather_band_ptr(*disp_ptr, target_period_ms, y0, y1);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void schedule_activity_rotate_disp_update(DispT *disp, uint32_t delay_ms, int y0, int y1) {
  DisplayUpdateScheduler::request_activity_rotate_ptr(disp, delay_ms, y0, y1);
}

template <typename DispT>
inline void schedule_activity_rotate_disp_update(DispT *const *disp_ptr, uint32_t delay_ms, int y0, int y1) {
  if (disp_ptr != nullptr) DisplayUpdateScheduler::request_activity_rotate_ptr(*disp_ptr, delay_ms, y0, y1);
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void sync_disp_poller_for_anim(DispT *disp, bool anim_active) {
  if (disp == nullptr) return;
  if (latter_core::screen_is_off_standby() || latter_core::disp_poller_held()) {
    latter_core::anim_poller_suppressed() = false;
    latter_core::sync_display_poller(disp);
    return;
  }
  latter_core::anim_poller_suppressed() = anim_active;
  latter_core::sync_display_poller(disp);
}

template <typename DispT>
inline void sync_disp_poller_for_anim(DispT *const *disp_ptr, bool anim_active) {
  if (disp_ptr != nullptr) sync_disp_poller_for_anim(*disp_ptr, anim_active);
}

template <typename DispT>
inline void dispatch_cadence_screensaver_20ms(uint32_t now_ms, DispT *disp,
                                              bool speaker_audio_busy, bool mww_running) {
  const auto act = frame_cadence().step_screensaver_20ms(now_ms, speaker_audio_busy, mww_running);
  if (act.record_ambient_ms) {
    record_ambient_frame_ms(now_ms);
  }
  if (act.schedule_anim_full) {
    schedule_anim_disp_update(disp);
  }
  if (act.sync_disp_poller) {
    sync_disp_poller_for_anim(disp, act.sync_disp_poller_val);
  }
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void render_esphome_display_frame(DispT *disp, esphome::display::Display &it,
                                         UiFrameContext &ctx) {
  latter_core::hal_touch_pump();
  touch_engine().tick(ctx.now_ms, /*from_render_frame=*/true);
  {
    FrameProfileScope prof_frame_scope(
        ctx.state().nav.gui_page, compute_active_subpage_id(ctx.state()),
        ctx.state().nav.display_power_state);
    populate_frame_context_state(ctx);
    FrameRenderPlan plan{};
    if (!prepare_frame_plan(ctx, plan)) {
      prof_frame_scope.abort_idle();
      return;
    }

    // Bind direct RGB565 framebuffer first (triggering lazy buffer allocation on Frame #1 if
    // unallocated), then flush dirty regions: per-rect on P4 MipiDsi, or full-width 2px-aligned
    // vertical union strip [0, band_y0 .. SCREEN_W-1, band_y1] on SPI/QSPI panels.
    Rgb565Surface surf = bind_frame_buffer(disp, it);
    bool rect_marked = false;
    if (it.get_rotation() == esphome::display::DISPLAY_ROTATION_0_DEGREES) {
      if constexpr (DispBufferAccessor<DispT>::kSupportsMultiRect) {
        if (plan.dirty_rects.count > 0U) {
          rect_marked = true;
          for (uint8_t ri = 0U; ri < plan.dirty_rects.count; ++ri) {
            const DirtyRect &dr = plan.dirty_rects.rects[ri];
            if (dr.valid()) {
              rect_marked = DispBufferAccessor<DispT>::mark_dirty_rect(
                                disp, dr.x0, dr.y0, dr.x1, dr.y1) && rect_marked;
            }
          }
        }
      }
      if (!rect_marked) {
        rect_marked = DispBufferAccessor<DispT>::mark_dirty_rect(
            disp, 0, plan.band_y0, SCREEN_W - 1, plan.band_y1);
      }
    }
    if (!rect_marked) {
      const esphome::Color bg_c(ctx.col_bg.r, ctx.col_bg.g, ctx.col_bg.b);
      it.draw_pixel_at(0, plan.band_y0, bg_c);
      it.draw_pixel_at(SCREEN_W - 1, plan.band_y1, bg_c);
    }

    frame_base_begin();
    render_composed_frame(surf, ctx, plan);
    latter_core::boot_timing_note(latter_core::BootMilestone::FRAME1, ::esphome::millis());

    const PostFrameSchedule sched = compute_post_frame_schedule(ctx, plan);
    if (sched.record_ambient_ms) {
      record_ambient_frame_ms(ctx.now_ms);
    }
    if (sched.anim_full) {
      schedule_anim_disp_update(disp);
    } else if (sched.anim_band) {
      schedule_anim_band_disp_update(disp, sched.anim_band_y0, sched.anim_band_y1);
    } else if (sched.weather_band) {
      schedule_weather_band_disp_update(disp, sched.weather_gap_ms,
                                        sched.weather_band_y0, sched.weather_band_y1);
    } else if (sched.weather_full) {
      schedule_weather_disp_update(disp, sched.weather_gap_ms);
    }
    if (sched.wake_greeting_hold_ms > 0U) {
      schedule_weather_disp_update(disp, sched.wake_greeting_hold_ms);
    }
    if (sched.activity_rotate_ms > 0U) {
      schedule_activity_rotate_disp_update(disp, sched.activity_rotate_ms,
                                           sched.activity_rotate_y0, sched.activity_rotate_y1);
    }
  }

  latter_core::hal_touch_pump();
  touch_engine().tick(::esphome::millis());
}

template <typename DispT>
  requires(!std::is_pointer_v<DispT>)
inline void render_esphome_display_frame(DispT &disp, esphome::display::Display &it,
                                         UiFrameContext &ctx) {
  render_esphome_display_frame(&disp, it, ctx);
}

template <typename DispT>
inline void render_esphome_display_frame(DispT *const *disp_ptr, esphome::display::Display &it,
                                         UiFrameContext &ctx) {
  if (disp_ptr != nullptr) render_esphome_display_frame(*disp_ptr, it, ctx);
}

}  // namespace latter_ui

#endif  // __has_include("esphome/components/display/display.h")
