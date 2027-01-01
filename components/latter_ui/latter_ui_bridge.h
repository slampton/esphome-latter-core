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
    sched_full_fn_ = +[](void *c) { ::latter_ui::schedule_disp_update(static_cast<DispT *>(c)); };
    sched_coalesced_fn_ = +[](void *c) { ::latter_ui::schedule_coalesced_disp_update(static_cast<DispT *>(c)); };
    sched_anim_fn_ = +[](void *c) { ::latter_ui::schedule_anim_disp_update(static_cast<DispT *>(c)); };
    req_anim_fn_ = +[](void *c) { ::latter_ui::request_anim_disp_update(static_cast<DispT *>(c)); };
    sched_band_fn_ = +[](void *c, int y0, int y1) {
      ::latter_ui::schedule_band_disp_update(static_cast<DispT *>(c), y0, y1);
    };
    sched_anim_band_fn_ = +[](void *c, int y0, int y1) {
      ::latter_ui::schedule_anim_band_disp_update(static_cast<DispT *>(c), y0, y1);
    };
    sched_video_band_fn_ = +[](void *c, int y0, int y1) {
      ::latter_ui::schedule_video_band_disp_update(static_cast<DispT *>(c), y0, y1);
    };
    sync_poller_anim_fn_ = +[](void *c, bool a) {
      ::latter_ui::sync_disp_poller_for_anim(static_cast<DispT *>(c), a);
    };
    cadence_20ms_fn_ = +[](void *c, uint32_t now_ms) {
      auto &rt = ::latter_core::latter_runtime();
      const auto act = ::latter_ui::step_ui_cadence_20ms(
          now_ms, rt.panel_is_on(), rt.home_wallpaper_loaded(),
          rt.is_mww_running(), rt.is_va_running(), rt.is_tts_active(),
          rt.is_speaker_busy(), kHomeActivityRotateMs);
      if (act.enable_game_audio_path) {
        rt.sync_audio_hw(::latter_core::kHwHintForceSpeaker);
      }
      if (act.play_game_sfx_id > 0) {
        rt.play_game_sfx(act.play_game_sfx_id);
      }
      auto *d = static_cast<DispT *>(c);
      if (act.va_transition_holdoff) {
        ::latter_ui::sync_disp_poller_for_anim(d, true);
        return;
      }
      if (act.schedule_activity_rotate) {
        ::latter_ui::schedule_activity_rotate_disp_update(d, act.activity_rotate_delay_ms, act.band_y0, act.band_y1);
      } else if (act.schedule_band_now) {
        ::latter_ui::schedule_band_disp_update(d, act.band_y0, act.band_y1);
      } else if (act.schedule_disp_now) {
        ::latter_ui::schedule_disp_update(d);
      }
      if (act.record_ambient_ms) {
        ::latter_ui::record_ambient_frame_ms(now_ms);
      }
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
    cadence_250ms_fn_ = +[](void *c, uint32_t now_ms) {
      auto &rt = ::latter_core::latter_runtime();
      const auto &rs = ::latter_core::runtime_state();
      std::string cur_fw;
      if (rs.nav.gui_page == ::latter_core::PageId::SYSTEM &&
          (rs.nav.system_menu_mode == SystemMenuMode::UPDATE ||
           rs.nav.system_menu_mode == SystemMenuMode::CONFIRM_UPDATE) &&
          rs.nav.display_power_state == 0 && !rs.nav.is_hibernating) {
        cur_fw = rt.fw_latest_version();
      }
      const auto act = ::latter_ui::step_ui_cadence_250ms(
          now_ms, rt.home_wallpaper_loaded(), rt.is_va_running(),
          cur_fw, kHomeActivityRotateMs);
      auto *d = static_cast<DispT *>(c);
      if (act.ensure_anim_poller) {
        rt.ensure_ui_anim_poller();
      }
      if (act.schedule_activity_rotate) {
        ::latter_ui::schedule_activity_rotate_disp_update(d, act.activity_rotate_delay_ms, act.band_y0, act.band_y1);
      } else if (act.schedule_band_now) {
        ::latter_ui::schedule_band_disp_update(d, act.band_y0, act.band_y1);
      }
      if (act.schedule_disp_now || act.fw_version_changed) {
        ::latter_ui::schedule_disp_update(d);
      }
      if (act.fetch_wallpaper) {
        rt.fetch_wallpaper_debounced();
      }
    };
    cadence_ss_20ms_fn_ = +[](void *c, uint32_t now_ms) {
      auto &rt = ::latter_core::latter_runtime();
      ::latter_ui::dispatch_cadence_screensaver_20ms(
          now_ms, static_cast<DispT *>(c), rt.is_speaker_busy(), rt.is_mww_running());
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

  // Fallback listener for non-LatterTouchscreen ESPHome touchscreen platforms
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

  // IUiBridge overrides
  void on_touch_frame(const ::latter_core::TouchFrame &frame) noexcept override;
  void sync_touch_runtime(bool fast_only) noexcept override;
  void mark_dirty_full() noexcept override;
  void schedule_disp_update() noexcept override;
  void schedule_coalesced_disp_update() noexcept override;
  void schedule_anim_disp_update() noexcept override;
  void request_anim_disp_update() noexcept override;
  void schedule_band_disp_update(int y0, int y1) noexcept override;
  void schedule_anim_band_disp_update(int y0, int y1) noexcept override;
  void schedule_video_band_disp_update(int y0, int y1) noexcept override;
  void schedule_quick_actions_vol_band(uint32_t now_ms, bool anim) noexcept override;
  void schedule_quick_actions_bri_band() noexcept override;
  void schedule_music_vol_band(bool anim) noexcept override;
  void schedule_timer_band() noexcept override;
  void schedule_alarm_blink_band() noexcept override;
  bool schedule_home_activity_band(bool anim, bool only_if_music_in_card) noexcept override;
  void sync_disp_poller_for_anim(bool anim_active) noexcept override;
  void apply_theme_preset(uint32_t now_ms) noexcept override;
  void navigate_home(uint32_t now_ms) noexcept override;
  void navigate_to_start_screen(uint32_t now_ms) noexcept override;
  void execute_device_ui_command(std::string_view cmd, uint32_t now_ms) noexcept override;
  void tick_showcase(uint32_t now_ms) noexcept override;
  void scrub_security_modals(bool schedule_redraw) noexcept override;
  void teardown_active_app_for_sleep() noexcept override;
  bool on_hardware_button(::latter_core::HardwareButtonKind kind, uint32_t now_ms) noexcept override;
  bool install_dynamic_mdi_icon(uint32_t hash, const uint8_t *bytecode, size_t len) noexcept override;
  void release_screensaver_heavy_buffers() noexcept override;
  void evict_heavy_psram_caches() noexcept override;
  void evict_registered_psram_caches() noexcept override;
  void art_canvas_drop_all() noexcept override;
  void art_canvas_trim_to_one() noexcept override;
  void trim_psram_for_va_session() noexcept override;
  void prepare_online_art_psram_if_cold(bool already_loaded) noexcept override;
  void prepare_camera_stream_psram(uint16_t req_w, uint16_t req_h) noexcept override;
  void release_remote_album_art() noexcept override;
  void release_home_wallpaper_art() noexcept override;
  void release_screensaver_photo_art_buf() noexcept override;
  void release_camera_snapshot_art() noexcept override;
  void set_weather_sim_dirty() noexcept override;
  void cancel_ambient_weather_step() noexcept override;
  void record_ambient_frame_ms(uint32_t ms) noexcept override;
  void step_cadence_20ms(uint32_t now_ms) noexcept override;
  void step_cadence_250ms(uint32_t now_ms) noexcept override;
  void step_cadence_screensaver_20ms(uint32_t now_ms) noexcept override;
  void trigger_shake_tool(uint32_t now_ms, uint32_t r1, uint32_t r2) noexcept override;
  bool is_pin_pad_open() const noexcept override;
  bool is_touch_active() const noexcept override;
  uint32_t touch_start_ms() const noexcept override;
  uint32_t last_touch_ms() const noexcept override;
  void set_last_touch_ms(uint32_t ms) noexcept override;
  bool is_on_anchor_root() const noexcept override;
  bool screensaver_clock_needs_anim_tick(uint32_t now_ms) const noexcept override;
  bool active_app_needs_anim(uint32_t now_ms) const noexcept override;
  bool active_app_keeps_awake() const noexcept override;
  bool active_app_needs_imu_gyro() const noexcept override;
  bool active_app_needs_audio_path() const noexcept override;
  bool check_active_app_idle_timeout(uint32_t touch_idle_ms, uint32_t now_ms) noexcept override;
  bool any_dock_or_bounce_anim_active(uint32_t now_ms) const noexcept override;
  bool has_screensaver_photo_frame_art(bool ss_loaded, bool wp_loaded) const noexcept override;
  bool can_reuse_wallpaper_for_photo_frame(std::string_view ss_url, std::string_view wp_url,
                                           bool wp_loaded) const noexcept override;
  bool should_defer_video_frame_for_touch(uint32_t now_ms) const noexcept override;
  void compute_camera_grid_frame_dims(bool has_pager, int &out_w, int &out_h) const noexcept override;
  int screen_w() const noexcept override { return SCREEN_W; }
  int screen_h() const noexcept override { return SCREEN_H; }
  uint32_t motion_ms() const noexcept override { return kMotionMs; }

 protected:
  void *disp_ctx_{nullptr};
  void (*sched_full_fn_)(void *){nullptr};
  void (*sched_coalesced_fn_)(void *){nullptr};
  void (*sched_anim_fn_)(void *){nullptr};
  void (*req_anim_fn_)(void *){nullptr};
  void (*sched_band_fn_)(void *, int, int){nullptr};
  void (*sched_anim_band_fn_)(void *, int, int){nullptr};
  void (*sched_video_band_fn_)(void *, int, int){nullptr};
  void (*sync_poller_anim_fn_)(void *, bool){nullptr};
  void (*cadence_20ms_fn_)(void *, uint32_t){nullptr};
  void (*cadence_250ms_fn_)(void *, uint32_t){nullptr};
  void (*cadence_ss_20ms_fn_)(void *, uint32_t){nullptr};
  ::esphome::Color *theme_primary_{nullptr};
  void *art_ctx_[4]{};
  void (*art_release_fn_[4])(void *){};
};

}  // namespace latter_ui

#endif  // __has_include("esphome/components/display/display.h")
