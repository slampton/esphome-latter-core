#pragma once

// ==============================================================================
// Latter UI Native Bridge Component (components/latter_ui/latter_ui_bridge.h)
// ==============================================================================
// Implements latter_core::IUiBridge inside components/latter_ui/ so core runtime
// and HAL drivers never include ui_*.h or depend on namespace latter_ui.
// Automatically instantiated and bound by components/latter_ui/__init__.py.
// ==============================================================================

#if __has_include("esphome/components/display/display.h")

#include "esphome/core/color.h"
#include "esphome/core/component.h"
#include "esphome/core/defines.h"

#include "latter_runtime_iface.h"
#include "ui_esphome_display.h"

#include <cstdint>
#include <string_view>
#include <type_traits>

namespace latter_core {
class LatterTouchscreen;
}  // namespace latter_core

namespace latter_ui {

class LatterUiBridge final : public ::esphome::Component, public ::latter_core::IUiBridge {
 public:
  LatterUiBridge() noexcept { ::latter_core::set_ui_bridge(this); }

  float get_setup_priority() const override { return ::esphome::setup_priority::LATE + 10.0f; }
  void setup() override {
    ::latter_core::set_ui_bridge(this);
    if (theme_primary_ != nullptr) {
      touch_engine().runtime().theme_primary = theme_primary_;
    }
  }

  template <typename DispT>
  void bind_display(DispT *disp) noexcept {
    if (disp == nullptr) return;
    disp_ctx_ = disp;
    disp_sched_fn_ = +[](void *c, ::latter_core::UiBandTarget target, bool anim, int y0, int y1) {
      auto *d = static_cast<DispT *>(c);
      switch (target) {
        case ::latter_core::UiBandTarget::DirtyFullOnly:
          ::latter_ui::mark_dirty_full();
          break;
        case ::latter_core::UiBandTarget::FullNow:
          if (anim) ::latter_ui::schedule_anim_disp_update(d);
          else ::latter_ui::schedule_disp_update(d);
          break;
        case ::latter_core::UiBandTarget::FullCoalesced:
          ::latter_ui::schedule_coalesced_disp_update(d);
          break;
        case ::latter_core::UiBandTarget::RequestAnim:
          ::latter_ui::request_anim_disp_update(d);
          break;
        case ::latter_core::UiBandTarget::CustomY:
          if (anim) ::latter_ui::schedule_anim_band_disp_update(d, y0, y1);
          else ::latter_ui::schedule_band_disp_update(d, y0, y1);
          break;
        case ::latter_core::UiBandTarget::VideoBand:
          ::latter_ui::schedule_video_band_disp_update(d, y0, y1);
          break;
        default:
          break;
      }
    };
    sync_poller_anim_fn_ = +[](void *c, bool a) {
      ::latter_ui::sync_disp_poller_for_anim(static_cast<DispT *>(c), a);
    };
    cadence_fn_ = +[](void *c, ::latter_core::UiCadenceKind kind, uint32_t now_ms) {
      auto *d = static_cast<DispT *>(c);
      auto &rt = ::latter_core::latter_runtime();
      const auto st = rt.live_status();
      if (kind == ::latter_core::UiCadenceKind::Screensaver20ms) {
        ::latter_ui::dispatch_cadence_screensaver_20ms(now_ms, d, st.speaker_busy, st.mww_running);
        return;
      }
      if (kind == ::latter_core::UiCadenceKind::Active250ms) {
        const auto &rs = ::latter_core::runtime_state();
        std::string cur_fw, ignored_sum, ignored_ww;
        if (rs.nav.gui_page == ::latter_core::PageId::SYSTEM &&
            (rs.nav.system_menu_mode == SystemMenuMode::UPDATE ||
             rs.nav.system_menu_mode == SystemMenuMode::CONFIRM_UPDATE) &&
            rs.nav.display_power_state == 0 && !rs.nav.is_hibernating) {
          rt.query_system_strings(cur_fw, ignored_sum, ignored_ww);
        }
        const auto act = ::latter_ui::step_ui_cadence_250ms(
            now_ms, st.home_wallpaper_loaded, st.va_running, cur_fw, kHomeActivityRotateMs);
        if (act.ensure_anim_poller) rt.set_ui_anim_poller(true);
        if (act.schedule_activity_rotate) {
          ::latter_ui::schedule_activity_rotate_disp_update(
              d, act.activity_rotate_delay_ms, act.band_y0, act.band_y1);
        } else if (act.schedule_band_now) {
          ::latter_ui::schedule_band_disp_update(d, act.band_y0, act.band_y1);
        }
        if (act.schedule_disp_now || act.fw_version_changed) ::latter_ui::schedule_disp_update(d);
        if (act.fetch_wallpaper) {
          rt.media_fetch_op(::latter_core::MediaFetchOp::FetchWallpaperDebounced);
        }
        return;
      }
      const auto act = ::latter_ui::step_ui_cadence_20ms(
          now_ms, st.panel_is_on, st.home_wallpaper_loaded, st.mww_running, st.va_running,
          st.tts_active, st.speaker_busy, kHomeActivityRotateMs);
      if (act.enable_game_audio_path) rt.sync_audio_hw(::latter_core::kHwHintForceSpeaker);
      if (act.play_game_sfx_id > 0) {
        rt.sound_op(::latter_core::SoundRuntimeOp::PlayGameSfx, act.play_game_sfx_id);
      }
      if (act.va_transition_holdoff) {
        ::latter_ui::sync_disp_poller_for_anim(d, true);
        return;
      }
      if (act.schedule_activity_rotate) {
        ::latter_ui::schedule_activity_rotate_disp_update(
            d, act.activity_rotate_delay_ms, act.band_y0, act.band_y1);
      } else if (act.schedule_band_now) {
        ::latter_ui::schedule_band_disp_update(d, act.band_y0, act.band_y1);
      } else if (act.schedule_disp_now) {
        ::latter_ui::schedule_disp_update(d);
      }
      if (act.record_ambient_ms) ::latter_ui::record_ambient_frame_ms(now_ms);
      if (act.schedule_anim_band) {
        ::latter_ui::schedule_anim_band_disp_update(d, act.band_y0, act.band_y1);
      } else if (act.schedule_anim_full) {
        ::latter_ui::schedule_anim_disp_update(d);
      }
      if (act.sync_disp_poller) {
        ::latter_ui::sync_disp_poller_for_anim(d, act.sync_disp_poller_val);
      }
      if (act.stop_anim_poller) {
        ::latter_ui::sync_disp_poller_for_anim(d, false);
        rt.set_ui_anim_poller(false);
      }
    };
  }

  void bind_theme_primary(::esphome::Color *c) noexcept {
    theme_primary_ = c;
    if (c != nullptr) {
      touch_engine().runtime().theme_primary = c;
    }
  }

  template <typename ImgT>
  void bind_online_image_release(uint8_t slot, ImgT *img) noexcept {
    if (img == nullptr || slot >= 4U) return;
    art_ctx_[slot] = img;
    art_release_fn_[slot] = +[](void *c) { ::latter_ui::release_art(static_cast<ImgT *>(c)); };
  }

  template <typename TsT>
  void bind_fallback_touchscreen(TsT *ts) noexcept {
#if defined(USE_TOUCHSCREEN) && __has_include("esphome/components/touchscreen/touchscreen.h")
    if (ts == nullptr) return;
    if constexpr (!std::is_same_v<std::remove_cv_t<TsT>, ::latter_core::LatterTouchscreen> &&
                  !requires(TsT &d) { d.pump_from_host(); }) {
      if constexpr (requires(TsT *t, ::esphome::touchscreen::TouchListener *l) { t->register_listener(l); }) {
        struct FallbackListener final : public ::esphome::touchscreen::TouchListener {
          LatterUiBridge *owner{nullptr};
          void touch(::esphome::touchscreen::TouchPoint tp) override {
            ::latter_core::TouchFrame f{};
            f.ts_ms = ::esphome::millis();
            f.count = 1U;
            f.points[0] = ::latter_core::TouchPointState{
                tp.id, static_cast<int16_t>(tp.x), static_cast<int16_t>(tp.y), true};
            if (owner != nullptr) owner->on_touch_frame(f);
          }
          void update(const ::esphome::touchscreen::TouchPoints_t &tpoints) override {
            ::latter_core::TouchFrame f{};
            f.ts_ms = ::esphome::millis();
            for (const auto &tp : tpoints) {
              if (f.count >= ::latter_core::TouchFrame::kMaxPoints) break;
              f.points[f.count++] = ::latter_core::TouchPointState{
                  tp.id, static_cast<int16_t>(tp.x), static_cast<int16_t>(tp.y), true};
            }
            if (owner != nullptr) owner->on_touch_frame(f);
          }
          void release() override {
            ::latter_core::TouchFrame f{};
            f.ts_ms = ::esphome::millis();
            if (owner != nullptr) owner->on_touch_frame(f);
          }
        };
        static FallbackListener s_listener{};
        s_listener.owner = this;
        ts->register_listener(&s_listener);
      }
    }
#else
    (void)ts;
#endif
  }

  // Slimmed IUiBridge overrides (21 methods)
  void on_touch_frame(const ::latter_core::TouchFrame &frame) noexcept override;
  void sync_touch_runtime(bool fast_only) noexcept override;
  bool invalidate_band(::latter_core::UiBandTarget target, bool anim = false, int y0 = 0,
                       int y1 = 0, uint32_t now_ms = 0U) noexcept override;
  void sync_disp_poller_for_anim(bool anim_active) noexcept override;
  void apply_theme_preset(uint32_t now_ms) noexcept override;
  void navigate_root(bool start_screen, uint32_t now_ms) noexcept override;
  void execute_device_ui_command(std::string_view cmd, uint32_t now_ms) noexcept override;
  void tick_showcase(uint32_t now_ms) noexcept override;
  void scrub_security_modals(bool schedule_redraw) noexcept override;
  void teardown_active_app_for_sleep() noexcept override;
  bool on_hardware_button(::latter_core::HardwareButtonKind kind, uint32_t now_ms) noexcept override;
  bool install_dynamic_mdi_icon(uint32_t hash, const uint8_t *bytecode, size_t len) noexcept override;
  void trim_psram(::latter_core::UiPsramTrimOp op, uint16_t w = 0U, uint16_t h = 0U) noexcept override;
  void ambient_sky_op(::latter_core::UiSkyOp op, uint32_t ms = 0U) noexcept override;
  void step_cadence(::latter_core::UiCadenceKind kind, uint32_t now_ms) noexcept override;
  void trigger_shake_tool(uint32_t now_ms, uint32_t r1, uint32_t r2) noexcept override;
  uint32_t last_touch_ms() const noexcept override;
  void set_last_touch_ms(uint32_t ms) noexcept override;
  bool query_flag(::latter_core::UiQueryFlag flag, uint32_t now_ms = 0U) const noexcept override;
  bool check_active_app_idle_timeout(uint32_t touch_idle_ms, uint32_t now_ms) noexcept override;
  ::latter_core::UiMetrics metrics(bool camera_grid = false,
                                   bool has_pager = false) const noexcept override;

 protected:
  void *disp_ctx_{nullptr};
  void (*disp_sched_fn_)(void *, ::latter_core::UiBandTarget, bool, int, int){nullptr};
  void (*sync_poller_anim_fn_)(void *, bool){nullptr};
  void (*cadence_fn_)(void *, ::latter_core::UiCadenceKind, uint32_t){nullptr};
  ::esphome::Color *theme_primary_{nullptr};
  void *art_ctx_[4]{};
  void (*art_release_fn_[4])(void *){};
};

}  // namespace latter_ui

#endif  // __has_include("esphome/components/display/display.h")
