#include "latter_ui_bridge.h"

#if __has_include("esphome/components/display/display.h")

#include "ui_app_module.h"
#include "ui_pages.h"
#include "ui_touch_engine.h"
#include "hal_art_loader.h"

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
  const auto st = rt.live_status();
  auto &trt = touch_engine().runtime();
  if (theme_primary_ != nullptr) {
    trt.theme_primary = theme_primary_;
  }
  trt.usb_connected = rs.hw_usb_connected;
  trt.panel_is_on = st.panel_is_on;
  trt.local_mp_playing = st.local_mp_playing;
  trt.local_mp_volume = st.local_mp_volume;
  if (fast_only) return;

  if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating) {
    rt.set_ui_anim_poller(true);
  }
  const auto id = rt.identity();
  const auto now_t = rt.current_time();
  std::string fw_latest, ignored_sum, ignored_ww;
  rt.query_system_strings(fw_latest, ignored_sum, ignored_ww);
  const uint16_t *art_px = nullptr;
  int art_w = 0, art_h = 0;
  (void)rt.read_local_album_art(art_px, art_w, art_h);
  trt.friendly_name = id.friendly_name;
  trt.fw_version = id.fw_version;
  trt.fw_latest_version = std::move(fw_latest);
  trt.album_art_w = art_w;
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

bool LatterUiBridge::invalidate_band(::latter_core::UiBandTarget target, bool anim, int y0, int y1,
                                     uint32_t now_ms) noexcept {
  using T = ::latter_core::UiBandTarget;
  switch (target) {
    case T::DirtyFullOnly:
      ::latter_ui::mark_dirty_full();
      return true;
    case T::FullNow:
    case T::FullCoalesced:
    case T::RequestAnim:
    case T::CustomY:
    case T::VideoBand:
      if (disp_sched_fn_ != nullptr) disp_sched_fn_(disp_ctx_, target, anim, y0, y1);
      return disp_sched_fn_ != nullptr;
    case T::QuickActionsVol: {
      int qy0 = 0, qy1 = SCREEN_H - 1;
      quick_actions_row_dirty_band(kQuickActionsVolRowIdx, qy0, qy1, now_ms);
      return invalidate_band(T::CustomY, anim, qy0, qy1);
    }
    case T::QuickActionsBri: {
      int qy0 = 0, qy1 = SCREEN_H - 1;
      quick_actions_row_dirty_band(kQuickActionsBriRowIdx, qy0, qy1);
      return invalidate_band(T::CustomY, false, qy0, qy1);
    }
    case T::MusicVol: {
      int vy0 = 0, vy1 = SCREEN_H - 1;
      music_volume_dirty_band(vy0, vy1);
      return invalidate_band(T::CustomY, anim, vy0, vy1);
    }
    case T::Timer:
      return invalidate_band(T::CustomY, false, dp_px(68), layout().back_y - 8);
    case T::AlarmBlink:
      return invalidate_band(T::CustomY, false, dp_px(102), dp_px(200));
    case T::HomeActivity: {
      if (y0 != 0) {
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
      return invalidate_band(T::CustomY, anim, act_y0, act_y1);
    }
  }
  return false;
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
    (void)invalidate_band(::latter_core::UiBandTarget::FullNow);
  }
}

void LatterUiBridge::navigate_root(bool start_screen, uint32_t now_ms) noexcept {
  sync_touch_runtime(false);
  if (start_screen) touch_engine().navigate_to_start_screen(now_ms);
  else touch_engine().navigate_home(now_ms);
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
  return active_app_module(rs).on_hardware_button(HardwareButtonEvent{kind, now_ms});
}

bool LatterUiBridge::install_dynamic_mdi_icon(uint32_t hash, const uint8_t *bytecode,
                                              size_t len) noexcept {
  return ::latter_ui::mdi_install_dynamic_icon(hash, bytecode, len);
}

void LatterUiBridge::trim_psram(::latter_core::UiPsramTrimOp op, uint16_t w, uint16_t h) noexcept {
  using Op = ::latter_core::UiPsramTrimOp;
  switch (op) {
    case Op::ScreensaverHeavyBuffers:
      ::latter_ui::release_screensaver_heavy_buffers();
      break;
    case Op::HeavyCaches:
      ::latter_ui::evict_heavy_psram_caches();
      break;
    case Op::RegisteredCaches:
      ::latter_ui::evict_registered_psram_caches();
      break;
    case Op::ArtCanvasDropAll:
      ::latter_ui::art_canvas_drop_all();
      break;
    case Op::ArtCanvasTrimToOne:
      ::latter_ui::art_canvas_trim_to_one();
      break;
    case Op::ForVaSession:
      ::latter_ui::trim_psram_for_va_session();
      break;
    case Op::PrepareOnlineArtCold:
      ::latter_ui::prepare_online_art_psram_if_cold(w != 0U);
      break;
    case Op::PrepareCameraStream: {
#if LATTER_PSRAM_MB < 16
      const size_t need = static_cast<size_t>(w) * static_cast<size_t>(h) * 4U + 320U * 1024U;
      const size_t blk = static_cast<size_t>(w) * static_cast<size_t>(h) * 2U + 64U * 1024U;
      if (psram_headroom_below(need + 320U * 1024U, blk)) ::latter_ui::art_canvas_drop_all();
      if (psram_headroom_below(need + 128U * 1024U, blk)) ::latter_ui::evict_heavy_psram_caches();
      if (psram_headroom_below(need, blk)) ::latter_ui::evict_registered_psram_caches();
#else
      (void)w;
      (void)h;
#endif
      break;
    }
    case Op::ReleaseRemoteAlbumArt:
    case Op::ReleaseHomeWallpaperArt:
    case Op::ReleaseScreensaverPhotoArt:
    case Op::ReleaseCameraSnapshotArt: {
      const size_t slot = static_cast<size_t>(op) - static_cast<size_t>(Op::ReleaseRemoteAlbumArt);
      if (slot < ::latter_core::kArtSlotCount) {
        ::latter_core::art_loader().release_slot(static_cast<::latter_core::OnlineImgSlot>(slot));
      }
      break;
    }
  }
}

void LatterUiBridge::ambient_sky_op(::latter_core::UiSkyOp op, uint32_t ms) noexcept {
  switch (op) {
    case ::latter_core::UiSkyOp::SetWeatherSimDirty:
      weather_sim_dirty() = true;
      break;
    case ::latter_core::UiSkyOp::CancelWeatherStep:
      DisplayUpdateScheduler::cancel_weather_step();
      break;
    case ::latter_core::UiSkyOp::RecordAmbientFrameMs:
      ::latter_ui::record_ambient_frame_ms(ms);
      break;
  }
}

void LatterUiBridge::step_cadence(::latter_core::UiCadenceKind kind, uint32_t now_ms) noexcept {
  if (cadence_fn_ != nullptr) cadence_fn_(disp_ctx_, kind, now_ms);
}

void LatterUiBridge::trigger_shake_tool(uint32_t now_ms, uint32_t r1, uint32_t r2) noexcept {
  const auto &rs = ::latter_core::runtime_state();
  if (rs.nav.tools_subpage == ::latter_core::ToolsSubpage::COIN_FLIP && !coin_state().anim_active) {
    trigger_coin_flip(now_ms, r1);
  } else if (rs.nav.tools_subpage == ::latter_core::ToolsSubpage::DICE && !dice_state().anim_active) {
    trigger_dice_roll(now_ms, r1, r2);
  } else {
    return;
  }
  ::latter_core::latter_runtime().set_ui_anim_poller(true);
  ::latter_core::display_lifecycle().note_activity(now_ms);
  (void)invalidate_band(::latter_core::UiBandTarget::FullNow, true);
}

uint32_t LatterUiBridge::last_touch_ms() const noexcept { return touch_gesture().last_touch_ms; }

void LatterUiBridge::set_last_touch_ms(uint32_t ms) noexcept { touch_gesture().last_touch_ms = ms; }

bool LatterUiBridge::query_flag(::latter_core::UiQueryFlag flag, uint32_t now_ms) const noexcept {
  using F = ::latter_core::UiQueryFlag;
  const auto &rs = ::latter_core::runtime_state();
  switch (flag) {
    case F::PinPadOpen: return ui::pin_pad_state().open;
    case F::TouchActive: return touch_gesture().active;
    case F::OnAnchorRoot: return ::latter_ui::is_on_anchor_root(rs, ::latter_core::persisted_prefs());
    case F::ScreensaverClockNeedsAnim:
      return ::latter_ui::screensaver_clock_needs_anim_tick(::latter_core::persisted_prefs(), rs, now_ms);
    case F::ActiveAppNeedsAnim: return active_app_module(rs).needs_anim(rs, now_ms);
    case F::ActiveAppKeepsAwake: return active_app_module(rs).keeps_awake(rs);
    case F::ActiveAppNeedsImuGyro: return active_app_module(rs).needs_imu_gyro(rs);
    case F::ActiveAppNeedsAudioPath: return active_app_module(rs).needs_audio_path(rs);
    case F::AnyDockOrBounceAnim:
      return any_dock_anim_active(rs.nav.gui_page, rs.nav.home_subpage) ||
             any_page_horiz_bounce_active(rs.nav.gui_page, rs.nav.home_subpage, now_ms);
    case F::DeferVideoFrameForTouch: {
      const auto &g = touch_gesture();
      return ::latter_ui::should_defer_video_frame_for_touch(g.active, g.start_ms, now_ms);
    }
  }
  return false;
}

bool LatterUiBridge::check_active_app_idle_timeout(uint32_t touch_idle_ms,
                                                   uint32_t now_ms) noexcept {
  auto &rs = ::latter_core::runtime_state();
  return active_app_module(rs).check_idle_timeout(rs, touch_idle_ms, now_ms);
}

::latter_core::UiMetrics LatterUiBridge::metrics(bool camera_grid, bool has_pager) const noexcept {
  if (camera_grid) {
    const auto g = compute_camera_grid_geom(
        SCREEN_W, SCREEN_H, LATTER_ROUND_DISPLAY != 0, LATTER_IS_WEARABLE != 0, LATTER_PANEL_PPI,
        LATTER_CORNER_R, LATTER_VIEW_SCALE_PCT, LATTER_IS_STATIONARY != 0, has_pager);
    return {g.frame.w, g.frame.h, kMotionMs};
  }
  return {SCREEN_W, SCREEN_H, kMotionMs};
}

}  // namespace latter_ui

#endif  // __has_include("esphome/components/display/display.h")
