#include "latter_ui_bridge.h"

#if __has_include("esphome/components/display/display.h")

#include "ui_app_module.h"
#include "ui_pages.h"
#include "ui_touch_engine.h"

#include <algorithm>
#include <cstdint>

namespace latter_ui {

void LatterUiBridge::on_touch_frame(const ::latter_core::TouchFrame &frame) noexcept {
  const bool fast = (frame.count > 0U && touch_gesture().active_points > 0U);
  this->sync_touch_runtime(fast);
  touch_engine().on_touch_frame(frame);
}

void LatterUiBridge::sync_touch_runtime(bool fast_only) noexcept {
  auto &rt = ::latter_core::latter_runtime();
  const auto &rs = ::latter_core::runtime_state();
  auto &trt = touch_engine().runtime();
  if (theme_primary_ != nullptr) {
    trt.theme_primary = theme_primary_;
  }
  if (fast_only) {
    trt.usb_connected = rs.hw_usb_connected;
    trt.panel_is_on = rt.panel_is_on();
    trt.local_mp_playing = rt.is_local_mp_playing();
    trt.local_mp_volume = rt.local_mp_volume();
    return;
  }
  if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating) {
    rt.ensure_ui_anim_poller();
  }
  const auto now_t = rt.current_time();
  trt.friendly_name = rt.friendly_name();
  trt.fw_version = rt.fw_version();
  trt.fw_latest_version = rt.fw_latest_version();
  trt.usb_connected = rs.hw_usb_connected;
  trt.panel_is_on = rt.panel_is_on();
  trt.local_mp_playing = rt.is_local_mp_playing();
  trt.local_mp_volume = rt.local_mp_volume();
  trt.album_art_w = rt.local_album_art_w();
  trt.track_title = rs.music.last_sendspin_title;
  trt.track_artist = rs.music.last_sendspin_artist;
  trt.track_album = rs.music.last_sendspin_album;
  trt.time_valid = now_t.valid;
  trt.time_year = now_t.valid ? now_t.year : 2026;
  trt.time_month = now_t.valid ? now_t.month : 1;
  trt.time_day = now_t.valid ? now_t.day : 1;
  trt.time_hour = now_t.valid ? now_t.hour : -1;
  trt.time_minute = now_t.valid ? now_t.minute : -1;
  trt.time_day_of_week = now_t.valid ? now_t.day_of_week : -1;
  trt.time_epoch = now_t.valid ? now_t.epoch : 0U;
}

void LatterUiBridge::mark_dirty_full() noexcept { ::latter_ui::mark_dirty_full(); }

void LatterUiBridge::schedule_disp_update() noexcept {
  if (sched_full_fn_ != nullptr) sched_full_fn_(disp_ctx_);
}

void LatterUiBridge::schedule_coalesced_disp_update() noexcept {
  if (sched_coalesced_fn_ != nullptr) sched_coalesced_fn_(disp_ctx_);
}

void LatterUiBridge::schedule_anim_disp_update() noexcept {
  if (sched_anim_fn_ != nullptr) sched_anim_fn_(disp_ctx_);
}

void LatterUiBridge::request_anim_disp_update() noexcept {
  if (req_anim_fn_ != nullptr) req_anim_fn_(disp_ctx_);
}

void LatterUiBridge::schedule_band_disp_update(int y0, int y1) noexcept {
  if (sched_band_fn_ != nullptr) sched_band_fn_(disp_ctx_, y0, y1);
}

void LatterUiBridge::schedule_anim_band_disp_update(int y0, int y1) noexcept {
  if (sched_anim_band_fn_ != nullptr) sched_anim_band_fn_(disp_ctx_, y0, y1);
}

void LatterUiBridge::schedule_video_band_disp_update(int y0, int y1) noexcept {
  if (sched_video_band_fn_ != nullptr) sched_video_band_fn_(disp_ctx_, y0, y1);
}

void LatterUiBridge::schedule_quick_actions_vol_band(uint32_t now_ms, bool anim) noexcept {
  int qy0 = 0, qy1 = SCREEN_H - 1;
  quick_actions_row_dirty_band(kQuickActionsVolRowIdx, qy0, qy1, now_ms);
  if (anim) {
    schedule_anim_band_disp_update(qy0, qy1);
  } else {
    schedule_band_disp_update(qy0, qy1);
  }
}

void LatterUiBridge::schedule_quick_actions_bri_band() noexcept {
  int qy0 = 0, qy1 = SCREEN_H - 1;
  quick_actions_row_dirty_band(kQuickActionsBriRowIdx, qy0, qy1);
  schedule_band_disp_update(qy0, qy1);
}

void LatterUiBridge::schedule_music_vol_band(bool anim) noexcept {
  int vy0 = 0, vy1 = SCREEN_H - 1;
  music_volume_dirty_band(vy0, vy1);
  if (anim) {
    schedule_anim_band_disp_update(vy0, vy1);
  } else {
    schedule_band_disp_update(vy0, vy1);
  }
}

void LatterUiBridge::schedule_timer_band() noexcept {
  schedule_band_disp_update(dp_px(68), layout().back_y - 8);
}

void LatterUiBridge::schedule_alarm_blink_band() noexcept {
  schedule_band_disp_update(dp_px(102), dp_px(200));
}

bool LatterUiBridge::schedule_home_activity_band(bool anim, bool only_if_music_in_card) noexcept {
  if (only_if_music_in_card) {
    int act_n = 0;
    const auto *act_items = home_activity_rendered_items(act_n);
    bool music_in_card = false;
    for (int i = 0; i < act_n; ++i) {
      if (act_items[i].kind == 3 && act_items[i].in_deck) {
        music_in_card = true;
        break;
      }
    }
    if (!music_in_card) return false;
  }
  int act_y0 = 0, act_y1 = 0;
  if (!home_activity_band(act_y0, act_y1)) return false;
  if (anim) {
    schedule_anim_band_disp_update(act_y0, act_y1);
  } else {
    schedule_band_disp_update(act_y0, act_y1);
  }
  return true;
}

void LatterUiBridge::sync_disp_poller_for_anim(bool anim_active) noexcept {
  if (sync_poller_anim_fn_ != nullptr) sync_poller_anim_fn_(disp_ctx_, anim_active);
}

void LatterUiBridge::apply_theme_preset(uint32_t now_ms) noexcept {
  if (theme_primary_ != nullptr) {
    apply_effective_theme_preset(
        ::latter_core::runtime_state(), ::latter_core::persisted_prefs(), now_ms, *theme_primary_);
  }
  if (::latter_core::runtime_state().nav.display_power_state == 0) {
    schedule_disp_update();
  }
}

void LatterUiBridge::navigate_home(uint32_t now_ms) noexcept {
  sync_touch_runtime(false);
  touch_engine().navigate_home(now_ms);
}

void LatterUiBridge::navigate_to_start_screen(uint32_t now_ms) noexcept {
  sync_touch_runtime(false);
  touch_engine().navigate_to_start_screen(now_ms);
}

void LatterUiBridge::execute_device_ui_command(std::string_view cmd, uint32_t now_ms) noexcept {
  sync_touch_runtime(false);
  (void)touch_engine().execute_device_ui_command(cmd, now_ms);
}

void LatterUiBridge::tick_showcase(uint32_t now_ms) noexcept {
  if (!::latter_core::runtime_state().showcase.active) return;
  sync_touch_runtime(false);
  (void)touch_engine().tick_showcase(now_ms);
}

void LatterUiBridge::scrub_security_modals(bool schedule_redraw) noexcept {
  touch_engine().scrub_security_modals(schedule_redraw);
}

void LatterUiBridge::teardown_active_app_for_sleep() noexcept {
  for (size_t i = 0U; i < kAppModuleCount; ++i) {
    app_module(static_cast<int>(i)).on_sleep_teardown();
  }
}

bool LatterUiBridge::on_hardware_button(::latter_core::HardwareButtonKind kind,
                                        uint32_t now_ms) noexcept {
  const auto &rs = ::latter_core::runtime_state();
  const HardwareButtonEvent ev{kind, now_ms};
  return active_app_module(rs).on_hardware_button(ev);
}

bool LatterUiBridge::install_dynamic_mdi_icon(uint32_t hash, const uint8_t *bytecode,
                                              size_t len) noexcept {
  return ::latter_ui::mdi_install_dynamic_icon(hash, bytecode, len);
}

void LatterUiBridge::release_screensaver_heavy_buffers() noexcept {
  ::latter_ui::release_screensaver_heavy_buffers();
}

void LatterUiBridge::evict_heavy_psram_caches() noexcept {
  ::latter_ui::evict_heavy_psram_caches();
}

void LatterUiBridge::evict_registered_psram_caches() noexcept {
  ::latter_ui::evict_registered_psram_caches();
}

void LatterUiBridge::art_canvas_drop_all() noexcept { ::latter_ui::art_canvas_drop_all(); }

void LatterUiBridge::art_canvas_trim_to_one() noexcept { ::latter_ui::art_canvas_trim_to_one(); }

void LatterUiBridge::trim_psram_for_va_session() noexcept { ::latter_ui::trim_psram_for_va_session(); }

void LatterUiBridge::prepare_online_art_psram_if_cold(bool already_loaded) noexcept {
  ::latter_ui::prepare_online_art_psram_if_cold(already_loaded);
}

void LatterUiBridge::prepare_camera_stream_psram(uint16_t req_w, uint16_t req_h) noexcept {
#if LATTER_PSRAM_MB < 16
  const size_t cam_need_bytes =
      static_cast<size_t>(req_w) * static_cast<size_t>(req_h) * 4U + 320U * 1024U;
  const size_t cam_blk_bytes =
      static_cast<size_t>(req_w) * static_cast<size_t>(req_h) * 2U + 64U * 1024U;
  if (psram_headroom_below(cam_need_bytes + 320U * 1024U, cam_blk_bytes)) {
    ::latter_ui::art_canvas_drop_all();
  }
  if (psram_headroom_below(cam_need_bytes + 128U * 1024U, cam_blk_bytes)) {
    ::latter_ui::evict_heavy_psram_caches();
  }
  if (psram_headroom_below(cam_need_bytes, cam_blk_bytes)) {
    ::latter_ui::evict_registered_psram_caches();
  }
#else
  (void)req_w;
  (void)req_h;
#endif
}

void LatterUiBridge::release_remote_album_art() noexcept {
  if (art_release_fn_[0] != nullptr) art_release_fn_[0](art_ctx_[0]);
}

void LatterUiBridge::release_home_wallpaper_art() noexcept {
  if (art_release_fn_[1] != nullptr) art_release_fn_[1](art_ctx_[1]);
}

void LatterUiBridge::release_screensaver_photo_art_buf() noexcept {
  if (art_release_fn_[2] != nullptr) art_release_fn_[2](art_ctx_[2]);
}

void LatterUiBridge::release_camera_snapshot_art() noexcept {
  if (art_release_fn_[3] != nullptr) art_release_fn_[3](art_ctx_[3]);
}

void LatterUiBridge::set_weather_sim_dirty() noexcept { weather_sim_dirty() = true; }

void LatterUiBridge::cancel_ambient_weather_step() noexcept {
  DisplayUpdateScheduler::cancel_weather_step();
}

void LatterUiBridge::record_ambient_frame_ms(uint32_t ms) noexcept {
  ::latter_ui::record_ambient_frame_ms(ms);
}

void LatterUiBridge::step_cadence_20ms(uint32_t now_ms) noexcept {
  if (cadence_20ms_fn_ != nullptr) cadence_20ms_fn_(disp_ctx_, now_ms);
}

void LatterUiBridge::step_cadence_250ms(uint32_t now_ms) noexcept {
  if (cadence_250ms_fn_ != nullptr) cadence_250ms_fn_(disp_ctx_, now_ms);
}

void LatterUiBridge::step_cadence_screensaver_20ms(uint32_t now_ms) noexcept {
  if (cadence_ss_20ms_fn_ != nullptr) cadence_ss_20ms_fn_(disp_ctx_, now_ms);
}

void LatterUiBridge::trigger_shake_tool(uint32_t now_ms, uint32_t r1, uint32_t r2) noexcept {
  const auto &rs = ::latter_core::runtime_state();
  if (rs.nav.tools_subpage == ::latter_core::ToolsSubpage::COIN_FLIP && !coin_state().anim_active) {
    trigger_coin_flip(now_ms, r1);
    ::latter_core::latter_runtime().ensure_ui_anim_poller();
    ::latter_core::display_lifecycle().note_activity(now_ms);
    schedule_anim_disp_update();
  } else if (rs.nav.tools_subpage == ::latter_core::ToolsSubpage::DICE && !dice_state().anim_active) {
    trigger_dice_roll(now_ms, r1, r2);
    ::latter_core::latter_runtime().ensure_ui_anim_poller();
    ::latter_core::display_lifecycle().note_activity(now_ms);
    schedule_anim_disp_update();
  }
}

bool LatterUiBridge::is_pin_pad_open() const noexcept { return ui::pin_pad_state().open; }

bool LatterUiBridge::is_touch_active() const noexcept { return touch_gesture().active; }

uint32_t LatterUiBridge::touch_start_ms() const noexcept { return touch_gesture().start_ms; }

uint32_t LatterUiBridge::last_touch_ms() const noexcept { return touch_gesture().last_touch_ms; }

void LatterUiBridge::set_last_touch_ms(uint32_t ms) noexcept { touch_gesture().last_touch_ms = ms; }

bool LatterUiBridge::is_on_anchor_root() const noexcept {
  return ::latter_ui::is_on_anchor_root(::latter_core::runtime_state(), ::latter_core::persisted_prefs());
}

bool LatterUiBridge::screensaver_clock_needs_anim_tick(uint32_t now_ms) const noexcept {
  return ::latter_ui::screensaver_clock_needs_anim_tick(
      ::latter_core::persisted_prefs(), ::latter_core::runtime_state(), now_ms);
}

bool LatterUiBridge::active_app_needs_anim(uint32_t now_ms) const noexcept {
  const auto &rs = ::latter_core::runtime_state();
  return active_app_module(rs).needs_anim(rs, now_ms);
}

bool LatterUiBridge::active_app_keeps_awake() const noexcept {
  const auto &rs = ::latter_core::runtime_state();
  return active_app_module(rs).keeps_awake(rs);
}

bool LatterUiBridge::active_app_needs_imu_gyro() const noexcept {
  const auto &rs = ::latter_core::runtime_state();
  return active_app_module(rs).needs_imu_gyro(rs);
}

bool LatterUiBridge::active_app_needs_audio_path() const noexcept {
  const auto &rs = ::latter_core::runtime_state();
  return active_app_module(rs).needs_audio_path(rs);
}

bool LatterUiBridge::check_active_app_idle_timeout(uint32_t touch_idle_ms,
                                                   uint32_t now_ms) noexcept {
  auto &rs = ::latter_core::runtime_state();
  return active_app_module(rs).check_idle_timeout(rs, touch_idle_ms, now_ms);
}

bool LatterUiBridge::any_dock_or_bounce_anim_active(uint32_t now_ms) const noexcept {
  const auto &rs = ::latter_core::runtime_state();
  return any_dock_anim_active(rs.nav.gui_page, rs.nav.home_subpage) ||
         any_page_horiz_bounce_active(rs.nav.gui_page, rs.nav.home_subpage, now_ms);
}

bool LatterUiBridge::has_screensaver_photo_frame_art(bool ss_loaded, bool wp_loaded) const noexcept {
  return ::latter_ui::has_screensaver_photo_frame_art(ss_loaded, wp_loaded);
}

bool LatterUiBridge::can_reuse_wallpaper_for_photo_frame(std::string_view ss_url,
                                                         std::string_view wp_url,
                                                         bool wp_loaded) const noexcept {
  return ::latter_ui::can_reuse_wallpaper_for_photo_frame(ss_url, wp_url, wp_loaded);
}

bool LatterUiBridge::should_defer_video_frame_for_touch(uint32_t now_ms) const noexcept {
  const auto &g = touch_gesture();
  return ::latter_ui::should_defer_video_frame_for_touch(g.active, g.start_ms, now_ms);
}

void LatterUiBridge::compute_camera_grid_frame_dims(bool has_pager, int &out_w,
                                                    int &out_h) const noexcept {
  const auto g = compute_camera_grid_geom(
      SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
      LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0, has_pager);
  out_w = g.frame.w;
  out_h = g.frame.h;
}

}  // namespace latter_ui

#endif  // __has_include("esphome/components/display/display.h")
