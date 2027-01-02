// ==============================================================================
// Latter Runtime — Online Image Fetchers, Wallpapers & Camera Stream Subsystem
// (components/latter_core/latter_runtime_media.cpp)
// ==============================================================================

#include "latter_runtime.h"

#ifdef USE_ESP32

#include <algorithm>

namespace latter_core {

namespace {

int collect_camera_grid_page_entities_(const PsramVector<CameraRecord> &cams,
                                       DeviceRuntimeState &rs, std::string (&ents)[4],
                                       int &out_total_pg) noexcept {
  const int cam_cnt = static_cast<int>(cams.size());
  out_total_pg = std::max(1, (cam_cnt + 3) / 4);
  rs.cameras.grid_page = std::clamp(rs.cameras.grid_page, 0, out_total_pg - 1);
  const int pg_start = rs.cameras.grid_page * 4;
  int vis_cnt = 0;
  for (int q = 0; q < 4 && (pg_start + q) < cam_cnt; ++q) {
    ents[vis_cnt++] = cams[static_cast<size_t>(pg_start + q)].entity_id;
  }
  return vis_cnt;
}

}  // namespace

void LatterRuntime::online_img_fetch_(OnlineImgSlot s, std::string_view url) noexcept {
  if (!art_loader().request_fetch(s, url)) {
    switch (s) {
      case OnlineImgSlot::RemoteAlbum:      this->on_remote_album_art_error(); break;
      case OnlineImgSlot::HomeWallpaper:    this->on_home_wallpaper_error(); break;
      case OnlineImgSlot::ScreensaverPhoto: this->on_screensaver_photo_error(); break;
      case OnlineImgSlot::CameraSnapshot:   this->on_camera_snapshot_error(); break;
      case OnlineImgSlot::COUNT:            break;
    }
  }
}

void LatterRuntime::harvest_art_loader_events_() noexcept {
  ArtLoaderSlotEvent events[kArtSlotCount]{};
  const size_t n = art_loader().drain_events(events);
  for (size_t i = 0U; i < n; ++i) {
    switch (events[i].slot) {
      case OnlineImgSlot::RemoteAlbum:
        if (events[i].ok) this->on_remote_album_art_finished();
        else this->on_remote_album_art_error();
        break;
      case OnlineImgSlot::HomeWallpaper:
        if (events[i].ok) this->on_home_wallpaper_finished();
        else this->on_home_wallpaper_error();
        break;
      case OnlineImgSlot::ScreensaverPhoto:
        if (events[i].ok) this->on_screensaver_photo_finished();
        else this->on_screensaver_photo_error();
        break;
      case OnlineImgSlot::CameraSnapshot:
        if (events[i].ok) this->on_camera_snapshot_finished();
        else this->on_camera_snapshot_error();
        break;
      case OnlineImgSlot::COUNT:
        break;
    }
  }
}

// ==============================================================================
// Online Image / Album Art Callbacks
// ==============================================================================

void LatterRuntime::on_remote_album_art_finished() noexcept {
  auto &rs = runtime_state();
  const auto &ms = media_state();
  this->inflight_art_started_ms_ = 0U;
  if (!can_fetch_online_art_now(rs, true)) {
    rs.music.inflight_art_url.clear();
    rs.music.loaded_art_url.clear();
    ui_bridge().trim_psram(UiPsramTrimOp::ReleaseRemoteAlbumArt);
    return;
  }
  if (!rs.music.inflight_art_url.empty()) {
    rs.music.loaded_art_url = rs.music.inflight_art_url;
    rs.music.inflight_art_url.clear();
  } else {
    rs.music.loaded_art_url = ms.art_url;
  }
  if (!ms.art_url.empty() && ms.art_url != rs.music.loaded_art_url) {
    this->fetch_remote_art_debounced();
  }
  if (rs.nav.gui_page == PageId::MUSIC && rs.nav.display_power_state == 0 && !rs.voice.active) {
    (void)ui_bridge().invalidate_band(UiBandTarget::DirtyFullOnly);
    (void)ui_bridge().invalidate_band(UiBandTarget::FullNow, true);
  }
}

void LatterRuntime::on_remote_album_art_error() noexcept {
  auto &rs = runtime_state();
  this->inflight_art_started_ms_ = 0U;
  rs.music.inflight_art_url.clear();
  rs.music.loaded_art_url.clear();
}

void LatterRuntime::on_home_wallpaper_finished() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  auto &rs = runtime_state();
  this->inflight_wp_started_ms_ = 0U;
  if (!can_fetch_online_art_now(rs, false)) {
    rs.music.inflight_wallpaper_url.clear();
    rs.music.loaded_wallpaper_url.clear();
    ui_bridge().trim_psram(UiPsramTrimOp::ReleaseHomeWallpaperArt);
    if (clear_boot_sync_wallpaper_pending(now_ms)) {
      this->on_boot_sync_settled(now_ms);
    }
    return;
  }
  rs.music.loaded_wallpaper_url = !rs.music.inflight_wallpaper_url.empty()
                                      ? rs.music.inflight_wallpaper_url
                                      : area_ctx_state().wallpaper_url;
  rs.music.inflight_wallpaper_url.clear();
  boot_timing_note(BootMilestone::WALLPAPER_DONE, now_ms);
  const auto &ac = area_ctx_state();
  if (!ac.wallpaper_url.empty() && !is_day_night_sky_wallpaper_url(ac.wallpaper_url) &&
      ac.wallpaper_url != rs.music.loaded_wallpaper_url) {
    this->fetch_wallpaper_debounced();
  }
  if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating) {
    (void)ui_bridge().invalidate_band(UiBandTarget::DirtyFullOnly);
    (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
  }
  if (clear_boot_sync_wallpaper_pending(now_ms)) {
    this->on_boot_sync_settled(now_ms);
  }
}

void LatterRuntime::on_home_wallpaper_error() noexcept {
  auto &rs = runtime_state();
  this->inflight_wp_started_ms_ = 0U;
  rs.music.inflight_wallpaper_url.clear();
  rs.music.loaded_wallpaper_url.clear();
  const uint32_t now_ms = ::esphome::millis();
  if (clear_boot_sync_wallpaper_pending(now_ms)) {
    this->on_boot_sync_settled(now_ms);
  }
}

void LatterRuntime::on_screensaver_photo_finished() noexcept {
  auto &rs = runtime_state();
  this->inflight_ss_started_ms_ = 0U;
  if (!can_fetch_online_art_now(rs, false)) {
    rs.music.inflight_screensaver_photo_url.clear();
    rs.music.loaded_screensaver_photo_url.clear();
    ui_bridge().trim_psram(UiPsramTrimOp::ReleaseScreensaverPhotoArt);
    return;
  }
  rs.music.loaded_screensaver_photo_url = !rs.music.inflight_screensaver_photo_url.empty()
                                             ? rs.music.inflight_screensaver_photo_url
                                             : area_ctx_state().screensaver_photo_url;
  rs.music.inflight_screensaver_photo_url.clear();
  rs.music.screensaver_photo_failed = false;
  const auto &ac = area_ctx_state();
  if (rs.nav.display_power_state == 1 && !ac.screensaver_photo_url.empty() &&
      ac.screensaver_photo_url != rs.music.loaded_screensaver_photo_url) {
    this->media_fetch_op(MediaFetchOp::FetchScreensaverPhotoDebounced);
  }
  if (rs.nav.display_power_state == 1 && !rs.nav.is_hibernating) {
    this->sync_display_brightness(false);
    (void)ui_bridge().invalidate_band(UiBandTarget::DirtyFullOnly);
    (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
  }
  this->schedule_timeout(kTimeoutReleaseHiddenSsId, 1U, []() {
    auto &r = runtime_state();
    if (r.nav.display_power_state != 1) {
      r.music.inflight_screensaver_photo_url.clear();
      r.music.loaded_screensaver_photo_url.clear();
      ui_bridge().trim_psram(UiPsramTrimOp::ReleaseScreensaverPhotoArt);
    }
  });
}

void LatterRuntime::on_screensaver_photo_error() noexcept {
  auto &rs = runtime_state();
  this->inflight_ss_started_ms_ = 0U;
  rs.music.inflight_screensaver_photo_url.clear();
  rs.music.loaded_screensaver_photo_url.clear();
  rs.music.screensaver_photo_failed = true;
  if (rs.nav.display_power_state == 1 && !rs.nav.is_hibernating) {
    this->sync_display_brightness(false);
    (void)ui_bridge().invalidate_band(UiBandTarget::DirtyFullOnly);
    (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
  }
}

void LatterRuntime::on_camera_snapshot_finished() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  auto &rs = runtime_state();
  cam_download_in_progress() = false;
  const bool ss_cam_now =
      is_screensaver_camera_active(rs, persisted_prefs(), cameras_state(), now_ms);
  if (!can_fetch_online_art_now(rs, !ss_cam_now)) {
    rs.alert.loaded_camera_url.clear();
    rs.cameras.inflight_snapshot_url.clear();
    rs.cameras.inflight_snapshot_entity.clear();
    rs.cameras.loaded_snapshot_entity.clear();
    rs.cameras.loaded_snapshot_is_grid = false;
    ui_bridge().trim_psram(UiPsramTrimOp::ReleaseCameraSnapshotArt);
    return;
  }
  cam_error_backoff_until_ms() = 0U;
  last_cam_live_fetch_ms() = now_ms;
  if (!rs.cameras.inflight_snapshot_url.empty()) {
    rs.cameras.loaded_snapshot_entity = rs.cameras.inflight_snapshot_entity;
    rs.cameras.loaded_snapshot_fill = rs.cameras.inflight_snapshot_fill;
    rs.cameras.loaded_snapshot_rot90 = rs.cameras.inflight_snapshot_rot90;
    rs.cameras.loaded_snapshot_is_grid = rs.cameras.inflight_snapshot_is_grid;
    rs.cameras.loaded_snapshot_grid_page = rs.cameras.inflight_snapshot_grid_page;
    rs.cameras.inflight_snapshot_url.clear();
  } else {
    rs.alert.loaded_camera_url = rs.alert.camera_url;
    rs.cameras.loaded_snapshot_is_grid = false;
  }
  if ((rs.nav.display_power_state == 0 &&
       (rs.alert.active || is_camera_view_active(rs))) ||
      ss_cam_now) {
    (void)ui_bridge().invalidate_band(UiBandTarget::DirtyFullOnly);
    (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
  }
  this->release_hidden_camera();
}

void LatterRuntime::on_camera_snapshot_error() noexcept {
  const uint32_t now_err_ms = ::esphome::millis();
  cam_download_in_progress() = false;
  last_cam_live_fetch_ms() = now_err_ms;
  cam_error_backoff_until_ms() = now_err_ms + 3000U;
  auto &rs = runtime_state();
  rs.alert.loaded_camera_url.clear();
  rs.cameras.inflight_snapshot_url.clear();
  rs.cameras.inflight_snapshot_entity.clear();
  rs.cameras.loaded_snapshot_entity.clear();
  rs.cameras.loaded_snapshot_is_grid = false;
}

void LatterRuntime::on_local_album_art_display() noexcept {
  auto &rs = runtime_state();
  const bool rem_loaded = this->online_img_w_(OnlineImgSlot::RemoteAlbum) > 0;
  if (media_state().is_local && rem_loaded) {
    ui_bridge().trim_psram(UiPsramTrimOp::ReleaseRemoteAlbumArt);
    rs.music.loaded_art_url.clear();
  }
  if (rs.nav.gui_page == PageId::MUSIC) {
    (void)ui_bridge().invalidate_band(UiBandTarget::DirtyFullOnly);
    this->schedule_throttled_disp_update();
  }
}

// ==============================================================================
// Online Art & Camera Fetchers
// ==============================================================================

void LatterRuntime::fetch_remote_art_debounced() noexcept {
  this->cancel_scheduled_timeout(kTimeoutFetchRemoteArtId);
  this->remote_art_wait_stage_ = 0U;
  this->fetch_remote_art_pending_ = true;
  const int rem_w = this->online_img_w_(OnlineImgSlot::RemoteAlbum);
  const bool cold = (rem_w == 0) && runtime_state().music.loaded_art_url.empty();
  const uint32_t delay_ms = cold ? 0U : 650U;
  if (delay_ms == 0U) {
    this->execute_remote_art_fetch_check_();
  } else {
    this->schedule_timeout(kTimeoutFetchRemoteArtId, delay_ms, [this]() {
      this->execute_remote_art_fetch_check_();
    });
  }
}

void LatterRuntime::execute_remote_art_fetch_check_() noexcept {
  if (media_state().is_local && this->is_local_mp_playing()) {
    this->remote_art_wait_stage_ = 1U;
    this->remote_art_wait_ms_ = ::esphome::millis();
    return;
  }
  this->try_start_remote_art_fetch_(::esphome::millis());
}

void LatterRuntime::try_start_remote_art_fetch_(uint32_t now_ms) noexcept {
  this->fetch_remote_art_pending_ = false;
  const auto &rs = runtime_state();
  const auto &ms = media_state();
  if (is_inflight_download_busy(rs.music.inflight_art_url, this->inflight_art_started_ms_, now_ms)) {
    return;
  }
  const bool loaded = this->online_img_w_(OnlineImgSlot::RemoteAlbum) > 0;
  if (!can_fetch_online_art_now(rs, true) || (rs.nav.gui_page != PageId::MUSIC) ||
      (std::string_view(pref_album_art_style_cstr()) == "none") || rs.voice.active ||
      !rs.voice.status_text.empty() || (ms.is_local && this->local_album_art_w() > 0) ||
      ms.art_url.empty() || (ms.art_url == rs.music.loaded_art_url)) {
    return;
  }
  ui_bridge().trim_psram(UiPsramTrimOp::PrepareOnlineArtCold, loaded ? 1U : 0U);
  if (!can_start_online_art_fetch(loaded)) return;
  runtime_state().music.inflight_art_url = ms.art_url;
  this->inflight_art_started_ms_ = (now_ms != 0U) ? now_ms : 1U;
  this->online_img_fetch_(OnlineImgSlot::RemoteAlbum, runtime_state().music.inflight_art_url);
}

void LatterRuntime::step_remote_art_wait_(uint32_t now_ms) noexcept {
  if (this->remote_art_wait_stage_ == 1U) {
    if (!this->is_local_mp_playing() ||
        (monotonic_elapsed_ms(now_ms, this->remote_art_wait_ms_) >= 2500U)) {
      this->remote_art_wait_stage_ = 2U;
      this->remote_art_wait_ms_ = now_ms;
    }
  } else if (this->remote_art_wait_stage_ == 2U &&
             monotonic_elapsed_ms(now_ms, this->remote_art_wait_ms_) >= 250U) {
    this->remote_art_wait_stage_ = 0U;
    this->try_start_remote_art_fetch_(now_ms);
  }
}

void LatterRuntime::stop_remote_art_fetch() noexcept {
  this->cancel_scheduled_timeout(kTimeoutFetchRemoteArtId);
  this->fetch_remote_art_pending_ = false;
  this->remote_art_wait_stage_ = 0U;
}

void LatterRuntime::fetch_wallpaper_debounced() noexcept {
  this->cancel_scheduled_timeout(kTimeoutFetchWallpaperId);
  const bool cold =
      !this->home_wallpaper_loaded() && runtime_state().music.loaded_wallpaper_url.empty();
  if (cold) {
    this->execute_wallpaper_fetch_check_();
  } else {
    this->schedule_timeout(kTimeoutFetchWallpaperId, 500U, [this]() {
      this->execute_wallpaper_fetch_check_();
    });
  }
}

void LatterRuntime::execute_wallpaper_fetch_check_() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  const auto &rs = runtime_state();
  const auto &ac = area_ctx_state();
  if (is_inflight_download_busy(
          rs.music.inflight_wallpaper_url, this->inflight_wp_started_ms_, now_ms)) {
    return;
  }
  const bool loaded = this->home_wallpaper_loaded();
  bool can_go = can_fetch_online_art_now(rs, true) && !rs.voice.active &&
                rs.voice.status_text.empty() && !this->is_local_mp_playing() &&
                !ac.wallpaper_url.empty() && !is_day_night_sky_wallpaper_url(ac.wallpaper_url) &&
                (ac.wallpaper_url != rs.music.loaded_wallpaper_url);
  if (can_go) {
    ui_bridge().trim_psram(UiPsramTrimOp::PrepareOnlineArtCold, loaded ? 1U : 0U);
    can_go = can_start_online_art_fetch(loaded);
  }
  if (!can_go) {
    if (clear_boot_sync_wallpaper_pending(now_ms)) {
      this->on_boot_sync_settled(now_ms);
    }
    return;
  }
  runtime_state().music.inflight_wallpaper_url = ac.wallpaper_url;
  this->inflight_wp_started_ms_ = (now_ms != 0U) ? now_ms : 1U;
  this->online_img_fetch_(OnlineImgSlot::HomeWallpaper, runtime_state().music.inflight_wallpaper_url);
}

void LatterRuntime::fetch_screensaver_photo_now() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  auto &rs = runtime_state();
  const auto &ac = area_ctx_state();
  if (is_inflight_download_busy(
          rs.music.inflight_screensaver_photo_url, this->inflight_ss_started_ms_, now_ms)) {
    return;
  }
  const bool ss_loaded = this->screensaver_photo_loaded();
  const bool wp_loaded = this->home_wallpaper_loaded();
  if (!can_fetch_online_art_now(rs, false) || (rs.nav.display_power_state != 1) ||
      rs.voice.active || !rs.voice.status_text.empty() || this->is_local_mp_playing() ||
      (std::string_view(effective_screensaver_style_cstr(
           persisted_prefs(), rs, now_ms)) != "photo_frame") ||
      ac.screensaver_photo_url.empty() ||
      (ac.screensaver_photo_url == rs.music.loaded_screensaver_photo_url && ss_loaded) ||
      can_reuse_wallpaper_for_photo_frame(
          ac.screensaver_photo_url, rs.music.loaded_wallpaper_url, wp_loaded)) {
    return;
  }
  ui_bridge().trim_psram(UiPsramTrimOp::PrepareOnlineArtCold, ss_loaded ? 1U : 0U);
  if (!can_start_online_art_fetch(ss_loaded)) {
    if (!ss_loaded) {
      rs.music.screensaver_photo_failed = true;
      this->sync_display_brightness(false);
      (void)ui_bridge().invalidate_band(UiBandTarget::DirtyFullOnly);
      (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
    }
    return;
  }
  rs.music.inflight_screensaver_photo_url = ac.screensaver_photo_url;
  this->inflight_ss_started_ms_ = (now_ms != 0U) ? now_ms : 1U;
  this->online_img_fetch_(OnlineImgSlot::ScreensaverPhoto, rs.music.inflight_screensaver_photo_url);
}

void LatterRuntime::release_screensaver_photo_art() noexcept {
  this->cancel_scheduled_timeout(kTimeoutFetchSsPhotoId);
  ui_bridge().trim_psram(UiPsramTrimOp::ReleaseScreensaverPhotoArt);
  auto &rs = runtime_state();
  rs.music.loaded_screensaver_photo_url.clear();
  rs.music.screensaver_photo_failed = false;
}

void LatterRuntime::schedule_camera_snapshot_fetch_(uint32_t delay_ms) noexcept {
  this->schedule_timeout(kTimeoutFetchCamSnapId, delay_ms, [this]() {
    auto &rs = runtime_state();
    const auto &ab = rs.alert;
    if (!can_fetch_online_art_now(rs, true) || !ab.active || ab.camera_url.empty()) return;
    if (alert_snapshot_fetch_should_defer(
            this->audio_hw_stage_ != AudioHwStage::Idle,
            this->sound_stage_ == SoundStage::ChimeWaitPlayStart,
            ::esphome::millis(), ab.start_ms)) {
      this->schedule_camera_snapshot_fetch_(60U);
      return;
    }
    const bool loaded = this->camera_snapshot_loaded();
    ui_bridge().trim_psram(UiPsramTrimOp::PrepareOnlineArtCold, loaded ? 1U : 0U);
    if (!can_start_online_art_fetch(loaded)) return;
    rs.cameras.inflight_snapshot_url.clear();
    rs.cameras.inflight_snapshot_entity.clear();
    rs.cameras.inflight_snapshot_is_grid = false;
    this->online_img_fetch_(OnlineImgSlot::CameraSnapshot, ab.camera_url);
  });
}

void LatterRuntime::fetch_on_demand_camera() noexcept {
  this->schedule_timeout(kTimeoutFetchOnDemandCamId, 15U, [this]() {
    auto &rs = runtime_state();
    const uint32_t now_snap_ms = ::esphome::millis();
    last_cam_live_fetch_ms() = now_snap_ms;
    const auto &cs = cameras_state();
    const auto &prefs = persisted_prefs();
    rs.cameras.inflight_snapshot_url.clear();
    rs.cameras.inflight_snapshot_entity.clear();
    rs.cameras.inflight_snapshot_is_grid = false;
    const bool ss_cam = is_screensaver_camera_active(rs, prefs, cs, now_snap_ms);
    if (!can_fetch_online_art_now(rs, !ss_cam) || (!is_camera_view_active(rs) && !ss_cam)) return;
    auto &ui = ui_bridge();
    const auto scr = ui.metrics();
    const int sw = scr.w;
    const int sh = scr.h;
    if (ss_cam) {
      const auto sel = resolve_screensaver_camera_targets(
          cs.records, cs.screensaver_cameras, prefs.screensaver_camera_layout);
      if (sel.count <= 0) return;
      if (sel.is_grid && !cs.camera_grid_url.empty()) {
        uint16_t req_w = 0, req_h = 0;
        resolve_camera_stream_dims(sw, sh, LATTER_ROUND_DISPLAY != 0, /*is_grid=*/true,
                                   LATTER_HAS_HW_JPEG != 0, /*low_bw=*/false, req_w, req_h,
                                   /*rot90=*/false, /*fill=*/true, sw, sh);
        rs.cameras.inflight_snapshot_is_grid = true;
        rs.cameras.inflight_snapshot_grid_page = -1;
        rs.cameras.inflight_snapshot_fill = true;
        rs.cameras.inflight_snapshot_rot90 = false;
        rs.cameras.inflight_snapshot_url = PsramString(build_camera_grid_snapshot_url(
            cs.camera_grid_url, sel.entity_ids, sel.count, req_w, req_h, /*fill=*/true,
            now_snap_ms));
      } else if (!sel.is_grid) {
        const bool eff_fill = (prefs.camera_framing == 1U);
        rs.cameras.inflight_snapshot_is_grid = false;
        rs.cameras.inflight_snapshot_entity = sel.entity_ids[0];
        rs.cameras.inflight_snapshot_fill = eff_fill;
        rs.cameras.inflight_snapshot_rot90 = false;
        rs.cameras.inflight_snapshot_url = PsramString(build_camera_snapshot_url(
            cs.camera_snapshot_url, sel.entity_ids[0], eff_fill, false, now_snap_ms));
      }
    } else {
      const auto &cams = resolved_camera_records(cs);
      if (rs.cameras.tab == CamerasTab::GRID && cams.size() > 1U && !cs.camera_grid_url.empty()) {
        std::string ents[4];
        int total_pg = 1;
        const int vis_cnt = collect_camera_grid_page_entities_(cams, rs, ents, total_pg);
        const auto gm = ui.metrics(true, total_pg > 1);
        uint16_t req_w = 0, req_h = 0;
        resolve_camera_stream_dims(sw, sh, LATTER_ROUND_DISPLAY != 0, /*is_grid=*/true,
                                   LATTER_HAS_HW_JPEG != 0, /*low_bw=*/false, req_w, req_h,
                                   /*rot90=*/false, /*fill=*/true, gm.w, gm.h);
        rs.cameras.inflight_snapshot_is_grid = true;
        rs.cameras.inflight_snapshot_grid_page = rs.cameras.grid_page;
        rs.cameras.inflight_snapshot_fill = true;
        rs.cameras.inflight_snapshot_rot90 = false;
        rs.cameras.inflight_snapshot_url = PsramString(build_camera_grid_snapshot_url(
            cs.camera_grid_url, ents, vis_cnt, req_w, req_h, /*fill=*/true, now_snap_ms));
      } else {
        const bool eff_rot90 =
            (rs.cameras.tab == CamerasTab::CAROUSEL) ? false : cam_landscape_mode();
        rs.cameras.inflight_snapshot_entity =
            resolve_active_carousel_camera_id(cs.records, cs.camera_snapshot_url);
        rs.cameras.inflight_snapshot_fill = rs.cameras.effective_fill(prefs);
        rs.cameras.inflight_snapshot_rot90 = eff_rot90;
        rs.cameras.inflight_snapshot_url =
            PsramString(build_carousel_camera_url(cs.camera_snapshot_url, cs.records, now_snap_ms));
      }
    }
    if (rs.cameras.inflight_snapshot_url.empty()) return;
    const bool loaded = this->camera_snapshot_loaded();
    ui.trim_psram(UiPsramTrimOp::PrepareOnlineArtCold, loaded ? 1U : 0U);
    if (!can_start_online_art_fetch(loaded)) {
      cam_download_in_progress() = false;
      cam_error_backoff_until_ms() = ::esphome::millis() + 3000U;
      return;
    }
    cam_download_in_progress() = true;
    this->online_img_fetch_(OnlineImgSlot::CameraSnapshot, rs.cameras.inflight_snapshot_url);
  });
}

void LatterRuntime::release_hidden_camera() noexcept {
  this->schedule_timeout(kTimeoutReleaseHiddenCamId, 1U, []() {
    auto &rs = runtime_state();
    const auto &prefs = persisted_prefs();
    const auto &cs = cameras_state();
    const bool ss_cam = is_screensaver_camera_active(rs, prefs, cs, ::esphome::millis());
    const bool ss_snap_ok = ss_cam && screensaver_camera_uses_snapshots(rs, prefs, cs);
    const bool live_superseded = video_client().has_frame() && !ss_snap_ok &&
                                 prefs.camera_stream_mode != 2U && !cs.camera_stream_url.empty();
    if ((!rs.alert.active && !is_camera_view_active(rs) && !ss_snap_ok) || live_superseded) {
      cam_download_in_progress() = false;
      rs.alert.loaded_camera_url.clear();
      rs.cameras.inflight_snapshot_url.clear();
      rs.cameras.inflight_snapshot_entity.clear();
      rs.cameras.loaded_snapshot_entity.clear();
      rs.cameras.loaded_snapshot_is_grid = false;
      ui_bridge().trim_psram(UiPsramTrimOp::ReleaseCameraSnapshotArt);
    }
  });
}

void LatterRuntime::sync_camera_stream() noexcept {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const auto &cs = cameras_state();
  auto &ui = ui_bridge();
  const uint32_t now_sync_ms = ::esphome::millis();
  rs.cameras.last_stream_sync_ms = now_sync_ms;

  const bool stream_vis =
      is_camera_stream_visible(rs, ui.query_flag(UiQueryFlag::PinPadOpen), now_sync_ms);
  const bool live_popup = rs.alert.active && rs.cameras.doorbell_live_popup_active;
  const bool app_live = is_camera_view_active(rs) && !rs.cameras.quick_reply_open &&
                        (prefs.camera_stream_mode != 2U);
  const bool ss_live = is_screensaver_camera_active(rs, prefs, cs, now_sync_ms) &&
                       !screensaver_camera_uses_snapshots(rs, prefs, cs);
  if (!stream_vis || (!live_popup && !app_live && !ss_live) ||
      (cs.camera_stream_url.empty() && cs.camera_grid_url.empty())) {
    video_client().stop();
    return;
  }

  const bool is_hw_jpeg = (LATTER_HAS_HW_JPEG != 0);
  const bool is_round = (LATTER_ROUND_DISPLAY != 0);
  const bool low_bw = (prefs.camera_stream_mode == 1U);
  const bool on_battery = (LATTER_HAS_BATTERY != 0) && !rs.hw_usb_connected;
  const bool audio_busy = intercom_call_busy();
  const auto scr = ui.metrics();
  const int sw = scr.w;
  const int sh = scr.h;
  uint16_t req_w = 0, req_h = 0;
  std::string url;

  if (live_popup) {
    resolve_camera_stream_dims(sw, sh, is_round, false, is_hw_jpeg, low_bw, req_w, req_h);
    const uint8_t fps =
        resolve_camera_stream_fps(is_hw_jpeg, false, low_bw, audio_busy, on_battery);
    const std::string ent = !rs.alert.camera_entity.empty()
                                ? rs.alert.camera_entity
                                : resolve_active_carousel_camera_id(cs.records, rs.alert.camera_url);
    url = build_camera_single_stream_url(cs.camera_stream_url, ent, req_w, req_h, fps, false, false);
  } else if (ss_live) {
    const auto sel = resolve_screensaver_camera_targets(
        cs.records, cs.screensaver_cameras, prefs.screensaver_camera_layout);
    if (sel.count > 0) {
      if (sel.is_grid) {
        resolve_camera_stream_dims(sw, sh, is_round, true, is_hw_jpeg, low_bw, req_w, req_h, false,
                                   true, sw, sh);
        const uint8_t fps =
            resolve_camera_stream_fps(is_hw_jpeg, true, low_bw, audio_busy, on_battery);
        url = build_camera_grid_stream_url(cs.camera_grid_url, sel.entity_ids, sel.count, req_w,
                                           req_h, fps, true);
      } else {
        const bool eff_fill = (prefs.camera_framing == 1U);
        resolve_camera_stream_dims(sw, sh, is_round, false, is_hw_jpeg, low_bw, req_w, req_h, false,
                                   eff_fill);
        const uint8_t fps =
            resolve_camera_stream_fps(is_hw_jpeg, false, low_bw, audio_busy, on_battery);
        url = build_camera_single_stream_url(cs.camera_stream_url, sel.entity_ids[0], req_w, req_h,
                                             fps, eff_fill, false);
      }
    }
  } else if (rs.cameras.tab == CamerasTab::GRID && count_configured_cameras(cs) > 1) {
    const auto &cams = resolved_camera_records(cs);
    if (cams.size() > 1U) {
      std::string ents[4];
      int total_pg = 1;
      const int vis_cnt = collect_camera_grid_page_entities_(cams, rs, ents, total_pg);
      const auto gm = ui.metrics(true, total_pg > 1);
      resolve_camera_stream_dims(sw, sh, is_round, true, is_hw_jpeg, low_bw, req_w, req_h, false,
                                 true, gm.w, gm.h);
      const uint8_t fps = resolve_camera_stream_fps(is_hw_jpeg, true, low_bw, audio_busy, on_battery);
      url = build_camera_grid_stream_url(cs.camera_grid_url, ents, vis_cnt, req_w, req_h, fps, true);
    }
  } else {
    const bool eff_fill = rs.cameras.effective_fill(prefs);
    const bool eff_rot90 =
        (rs.cameras.tab == CamerasTab::CAROUSEL) ? false : rs.cameras.landscape_mode;
    resolve_camera_stream_dims(sw, sh, is_round, false, is_hw_jpeg, low_bw, req_w, req_h, eff_rot90,
                               eff_fill);
    const uint8_t fps =
        resolve_camera_stream_fps(is_hw_jpeg, false, low_bw, audio_busy, on_battery);
    const std::string ent = resolve_active_carousel_camera_id(cs.records, cs.camera_snapshot_url);
    url = build_camera_single_stream_url(cs.camera_stream_url, ent, req_w, req_h, fps, eff_fill,
                                         eff_rot90);
  }

  if (url.empty()) {
    video_client().stop();
    return;
  }
  if (this->camera_snapshot_loaded()) ui.trim_psram(UiPsramTrimOp::ReleaseCameraSnapshotArt);
  rs.alert.loaded_camera_url.clear();
  rs.cameras.loaded_snapshot_entity.clear();
  rs.cameras.loaded_snapshot_is_grid = false;
  ui.trim_psram(UiPsramTrimOp::PrepareCameraStream, req_w, req_h);
  this->ensure_ui_anim_poller();
  video_client().start(url, req_w, req_h);
}

void LatterRuntime::stop_camera_stream() noexcept { video_client().stop(); }

void LatterRuntime::media_fetch_op(MediaFetchOp op) noexcept {
  switch (op) {
    case MediaFetchOp::FetchRemoteArtDebounced: this->fetch_remote_art_debounced(); break;
    case MediaFetchOp::StopRemoteArtFetch: this->stop_remote_art_fetch(); break;
    case MediaFetchOp::FetchWallpaperDebounced: this->fetch_wallpaper_debounced(); break;
    case MediaFetchOp::StopWallpaperFetch: this->cancel_scheduled_timeout(kTimeoutFetchWallpaperId); break;
    case MediaFetchOp::FetchScreensaverPhotoNow: this->fetch_screensaver_photo_now(); break;
    case MediaFetchOp::FetchScreensaverPhotoDebounced:
      this->schedule_timeout(kTimeoutFetchSsPhotoId, 250U, [this]() { this->fetch_screensaver_photo_now(); });
      break;
    case MediaFetchOp::ReleaseScreensaverPhotoArt: this->release_screensaver_photo_art(); break;
    case MediaFetchOp::FetchCameraSnapshot: this->schedule_camera_snapshot_fetch_(80U); break;
    case MediaFetchOp::FetchOnDemandCamera: this->fetch_on_demand_camera(); break;
    case MediaFetchOp::ReleaseHiddenCamera: this->release_hidden_camera(); break;
  }
}

void LatterRuntime::stop_and_release_fetchers_impl_(bool keep_wallpaper,
                                                    bool keep_remote_art) noexcept {
  this->stop_remote_art_fetch();
  this->cancel_scheduled_timeout(kTimeoutFetchWallpaperId);
  this->cancel_scheduled_timeout(kTimeoutFetchSsPhotoId);
  this->cancel_scheduled_timeout(kTimeoutFetchCamSnapId);
  this->cancel_scheduled_timeout(kTimeoutFetchOnDemandCamId);
  auto &rs = runtime_state();
  cam_download_in_progress() = false;
  this->inflight_ss_started_ms_ = 0U;
  rs.music.inflight_screensaver_photo_url.clear();
  rs.music.loaded_screensaver_photo_url.clear();
  rs.alert.loaded_camera_url.clear();
  rs.cameras.inflight_snapshot_url.clear();
  rs.cameras.inflight_snapshot_entity.clear();
  rs.cameras.loaded_snapshot_entity.clear();
  rs.cameras.loaded_snapshot_is_grid = false;
  auto &ui = ui_bridge();
  if (!keep_remote_art) {
    this->inflight_art_started_ms_ = 0U;
    rs.music.inflight_art_url.clear();
    rs.music.loaded_art_url.clear();
    ui.trim_psram(UiPsramTrimOp::ReleaseRemoteAlbumArt);
  } else {
    art_loader().cancel_slot(OnlineImgSlot::RemoteAlbum);
  }
  this->release_screensaver_photo_art();
  ui.trim_psram(UiPsramTrimOp::ReleaseCameraSnapshotArt);
  if (!keep_wallpaper) {
    this->inflight_wp_started_ms_ = 0U;
    rs.music.inflight_wallpaper_url.clear();
    rs.music.loaded_wallpaper_url.clear();
    ui.trim_psram(UiPsramTrimOp::ReleaseHomeWallpaperArt);
  } else {
    art_loader().cancel_slot(OnlineImgSlot::HomeWallpaper);
  }
}


}  // namespace latter_core

#endif  // USE_ESP32
