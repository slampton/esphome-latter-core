// ==============================================================================
// Latter Frame Cadence Controller (20 ms / 250 ms / Screensaver Schedulers)
// (components/latter_ui/ui_cadence_controller.cpp)
// ==============================================================================

#include "ui_cadence.h"
#include "ui_compositor.h"
#include "ui_layout.h"
#include "ui_pages.h"
#include "audio_router.h"
#include "hal_display_lifecycle.h"
#include "hal_panel_power.h"
#include "hal_video_stream.h"

#include <algorithm>
#include <cmath>

namespace latter_ui {
using namespace latter_core;

bool step_remote_volume_auto_return(uint32_t now_ms, bool touch_active) noexcept;

namespace {

bool is_music_lyrics_sync_imminent(uint32_t now_ms, bool local_media_playing) {
  const auto &rs = runtime_state();
  if (rs.nav.gui_page != PageId::MUSIC ||
      rs.music.view != MusicView::LYRICS ||
      rs.music.drilldown != MusicDrilldown::NONE) {
    return false;
  }
  const auto &lyr = rs.music.lyrics;
  if (!lyr.synced || lyr.lines.empty() || is_deadline_active(now_ms, lyr.manual_override_until_ms)) return false;
  const auto &ms = media_state();
  if (!is_music_playing_effective(!ms.is_local, local_media_playing, ms.state, now_ms)) return false;
  const uint32_t pos_ms = ms.interpolated_position_ms(now_ms);
  return lyr.find_active_line(pos_ms + 280U) != lyr.active_line_idx;
}

}  // namespace

FrameCadenceController &frame_cadence() {
  static FrameCadenceController s_ctrl{};
  return s_ctrl;
}

void FrameCadenceController::reset() {
  prev_audio_game_ = 0;
  last_va_anim_ms_ = 0U;
  prev_tts_active_ = false;
  prev_pause_exp_pending_20ms_ = false;
  last_cond_eval_ms_ = 0U;
  last_sky_enabled_ = false;
  cached_has_motion_ = false;
  cached_has_fast_motion_ = false;
  cached_sky_is_fog_ = false;
  idle_anim_ticks_ = 0U;
  prev_home_slot_ = 0U;
  prev_pause_exp_pending_250ms_ = false;
  prev_music_playing_250ms_ = false;
  prev_disp_pwr_ = -1;
  prev_fw_ver_.clear();
}

Cadence20msActions FrameCadenceController::evaluate_20ms(const Cadence20msInputs &in) {
  Cadence20msActions out{};
  const uint32_t interactive_gap = interactive_gap_for(in.is_chip_p4, in.mww_running);
  const bool page_occluded = in.va_visible || in.overlay_occludes_page;

  // 1. Tools Suite (Stopwatch, Dice, Bubble Level, Coin Flip) & Time App Digital Stopwatch
  if (in.panel_on && in.display_power_state == 0 && !page_occluded &&
      ((in.gui_page == PageId::TOOLS && in.tools_anim_active) ||
       (in.gui_page == PageId::TIME && in.time_anim_active))) {
    out.anim_driving_disp = true;
    if (!in.render_in_flight && (in.now_ms - in.last_ambient_ms >= interactive_gap)) {
      out.record_ambient_ms = true;
      out.schedule_anim_full = true;
    }
  }

  // 1b. Standalone Clock Face smooth mechanical second-hand sweep & Live Weather (power-aware)
  if (in.panel_on && in.display_power_state == 0 && in.gui_page == PageId::CLOCK &&
      in.clock_smooth_sweep && !page_occluded) {
    out.anim_driving_disp = true;
    if (!in.weather_step_pending &&
        ambient_step_ready(in.now_ms, in.last_ambient_ms, in.last_disp_end_ms,
                           in.render_in_flight, in.is_chip_p4, in.speaker_audio_busy,
                           in.va_visible, in.ringing_or_critical,
                           !in.speaker_audio_busy && !in.is_chip_p4 && in.mww_running,
                           in.is_dsi_panel)) {
      out.record_ambient_ms = true;
      out.schedule_anim_full = true;
    }
  }

  // 2. Games audio & physics loop
  const int cur_audio_game = (in.gui_page == PageId::GAMES) ? in.active_game : 0;
  if (cur_audio_game != prev_audio_game_) {
    prev_audio_game_ = cur_audio_game;
    if (cur_audio_game > 0 && in.game_sfx_enabled) {
      out.enable_game_audio_path = true;
    }
  }
  if (cur_audio_game > 0 && in.pending_game_sfx > 0) {
    out.clear_pending_game_sfx = true;
    if (in.game_sfx_enabled) {
      out.play_game_sfx_id = in.pending_game_sfx;
    }
  }
  if (in.panel_on && in.display_power_state == 0 && cur_audio_game > 0 && !page_occluded) {
    if (game_uses_imu_tilt(cur_audio_game) && in.motion_mag > 0.055f) {
      out.bump_user_touch_ms = true;
    }
    if (in.game_anim_active) {
      out.anim_driving_disp = true;
      if (!in.render_in_flight && (in.now_ms - in.last_ambient_ms >= interactive_gap)) {
        out.record_ambient_ms = true;
        out.schedule_anim_full = true;
      }
    }
  }

  // 3. Dock slide (localized band), menu scroll, Find My radar, and ringing/critical alert pulse
  const bool page_slide_active = !page_occluded && (in.interactive_slide || in.dock_anim_active);
  const bool urgent_alert_pulse = !in.va_visible && in.ringing_or_critical;
  if (in.panel_on && in.display_power_state == 0 && (page_slide_active || urgent_alert_pulse)) {
    out.anim_driving_disp = true;
    const uint32_t gap =
        (page_slide_active || in.find_my_active) ? interactive_gap : 120U;
    if (!in.render_in_flight && (in.now_ms - in.last_ambient_ms >= gap)) {
      out.record_ambient_ms = true;
      if (in.dock_anim_active && !page_occluded && !in.interactive_slide && !in.ringing_or_critical &&
          in.dock_y1 > in.dock_y0) {
        out.band_y0 = in.dock_y0;
        out.band_y1 = in.dock_y1;
        out.schedule_anim_band = true;
      } else {
        out.schedule_anim_full = true;
      }
    }
  }

  // 4. Audio-aware Voice Assistant loop (reserves 1 quiet tick on TTS start so DAC unmutes cleanly)
  if (in.va_visible) {
    out.anim_driving_disp = true;
    if (in.tts_received != prev_tts_active_) {
      prev_tts_active_ = in.tts_received;
      last_va_anim_ms_ = in.now_ms;
      out.va_transition_holdoff = true;
      out.sync_disp_poller = true;
      out.sync_disp_poller_val = true;
      idle_anim_ticks_ = 0U;
      return out;
    }
    const uint32_t va_min_gap = FrameCadenceController::va_frame_gap_for(
        in.is_chip_p4, in.tts_received || in.tts_audio_active);
    if (!in.render_in_flight && (in.now_ms - last_va_anim_ms_ >= va_min_gap)) {
      last_va_anim_ms_ = in.now_ms;
      out.record_ambient_ms = true;
      out.schedule_anim_full = true;
    }
  }

  // 5. Home paused-music expiry & Atmospheric Motion Wallpaper (Home & Sky/Weather)
  const bool on_home_main = (in.gui_page == PageId::HOME && in.home_subpage == HomeSubpage::MAIN);
  const bool pause_exp_imminent = (in.pause_exp_due_ms > 0U && in.pause_exp_due_ms <= 120U);
  const bool pause_exp_crossed =
      (on_home_main && prev_pause_exp_pending_20ms_ && in.pause_exp_due_ms == 0U);
  prev_pause_exp_pending_20ms_ = (on_home_main && in.pause_exp_due_ms > 0U);

  if (in.panel_on && in.display_power_state == 0 && !page_occluded &&
      ((in.pause_exp_due_ms > 0U && in.pause_exp_due_ms <= 25U) || pause_exp_crossed)) {
    if (in.has_act_band) {
      out.band_y0 = in.act_y0;
      out.band_y1 = in.act_y1;
      if (in.pause_exp_due_ms > 0U) {
        out.schedule_activity_rotate = true;
        out.activity_rotate_delay_ms = in.pause_exp_due_ms;
      } else {
        out.schedule_band_now = true;
      }
    } else if (pause_exp_crossed) {
      out.schedule_disp_now = true;
    }
  }

  const bool home_card_rotate_window =
      (on_home_main && in.home_rotate_due_ms > 0U &&
       (in.home_rotate_due_ms <= 120U ||
        (in.rotate_period_ms > 0U && (in.now_ms % in.rotate_period_ms) <= 220U)));
  const bool ui_overlay_animating =
      in.greet_fading || in.act_sliding || in.act_fade_settle || home_card_rotate_window ||
      pause_exp_imminent || pause_exp_crossed;
  const bool home_weather_active = on_home_main && (in.sky_enabled || ui_overlay_animating);
  const bool app_weather_active = (in.gui_page == PageId::WEATHER && in.sky_enabled);

  if (in.panel_on && in.display_power_state == 0 &&
      (home_weather_active || app_weather_active) && !page_occluded) {
    if (in.motion_mag > 0.055f) {
      out.bump_user_touch_ms = true;
    }
    const bool touch_busy = in.touch_active || in.menu_scroll_active || in.dock_anim_active;
    if (!touch_busy && (in.sim_just_changed || ui_overlay_animating || in.sky_stepping)) {
      out.anim_driving_disp = true;
      if (in.greet_fading || in.act_sliding || in.act_fade_settle) {
        if (!in.greet_fading && !in.sky_stepping && in.has_act_band) {
          out.band_y0 = in.act_y0;
          out.band_y1 = in.act_y1;
          out.schedule_anim_band = true;
        } else {
          out.schedule_anim_full = true;
        }
      } else if (in.sim_just_changed ||
                 (!in.weather_step_pending &&
                  ambient_step_ready(in.now_ms, in.last_ambient_ms, in.last_disp_end_ms,
                                     in.render_in_flight, in.is_chip_p4, in.speaker_audio_busy,
                                     in.va_visible, in.ringing_or_critical,
                                     !in.speaker_audio_busy && !in.is_chip_p4 && in.mww_running,
                                     in.is_dsi_panel) &&
                  (in.sky_fast_motion || !in.sky_stepping ||
                   (in.now_ms - in.last_ambient_ms >= kCalmSkyFrameGapMs)))) {
        out.record_ambient_ms = true;
        if (on_home_main && !in.sim_just_changed && in.sky_stepping && !in.sky_fast_motion && in.dock_y0 > 1) {
          calm_home_sky_band(
              in.dock_y0, in.act_y0,
              in.has_act_band && !in.act_sliding && !in.act_fade_settle,
              in.sky_is_fog, SCREEN_H,
              out.band_y0, out.band_y1);
          out.schedule_anim_band = true;
        } else {
          out.schedule_anim_full = true;
        }
      }
    }
  }

  // 6. Live MJPEG video streaming: keep 20 ms anim poller alive (Cameras App, Doorbell popup, or Camera View screensaver)
  if (in.panel_on && (in.display_power_state == 0 || in.display_power_state == 1) && in.video_stream_active) {
    out.anim_driving_disp = true;
  }

  if (in.display_power_state == 0 || in.va_visible ||
      (in.display_power_state == 1 && in.video_stream_active)) {
    out.sync_disp_poller = true;
    out.sync_disp_poller_val = out.anim_driving_disp;
  }

  const bool keep_anim_warm =
      out.anim_driving_disp || in.va_running || in.tts_received ||
      (in.display_power_state == 0 && in.touch_active);
  if (keep_anim_warm) {
    idle_anim_ticks_ = 0U;
  } else if (++idle_anim_ticks_ >= 2U) {
    idle_anim_ticks_ = 0U;
    out.stop_anim_poller = true;
  }
  return out;
}

Cadence250msActions FrameCadenceController::evaluate_250ms(const Cadence250msInputs &in) {
  Cadence250msActions out{};
  if (in.display_power_state == 0 && !in.is_hibernating) {
    const uint32_t period = (in.rotate_period_ms > 0U) ? in.rotate_period_ms : 8000U;
    const uint32_t cur_home_slot = in.now_ms / period;
    const bool on_home_main = (in.gui_page == PageId::HOME && in.home_subpage == HomeSubpage::MAIN);
    const bool home_slot_rotated = (on_home_main && cur_home_slot != prev_home_slot_);
    const bool deck_rotates = (in.activity_mask != 0U) && (in.home_rotate_due_ms > 0U);
    const bool home_rotate_imminent =
        !in.overlay_occludes_page && on_home_main && deck_rotates && (in.home_rotate_due_ms <= 300U);
    prev_home_slot_ = cur_home_slot;
    if (home_rotate_imminent) {
      out.ensure_anim_poller = true;
    }
    if (!in.overlay_occludes_page && home_slot_rotated && deck_rotates) {
      out.ensure_anim_poller = true;
      if (in.has_act_band) {
        out.band_y0 = in.act_y0;
        out.band_y1 = in.act_y1;
        out.schedule_band_now = true;
      } else {
        out.schedule_disp_now = true;
      }
    }

    const uint32_t pause_exp_due = on_home_main ? in.pause_exp_due_ms : 0U;
    const bool pause_exp_imminent =
        !in.overlay_occludes_page && (pause_exp_due > 0U && pause_exp_due <= 350U);
    const bool pause_exp_crossed =
        (on_home_main && prev_pause_exp_pending_250ms_ && pause_exp_due == 0U);
    prev_pause_exp_pending_250ms_ = on_home_main && (pause_exp_due > 0U);

    if (pause_exp_imminent) {
      out.ensure_anim_poller = true;
      if ((in.home_rotate_due_ms == 0U || pause_exp_due < in.home_rotate_due_ms) && in.has_act_band) {
        out.band_y0 = in.act_y0;
        out.band_y1 = in.act_y1;
        out.schedule_activity_rotate = true;
        out.activity_rotate_delay_ms = pause_exp_due;
      }
    } else if (!in.overlay_occludes_page && pause_exp_crossed) {
      out.ensure_anim_poller = true;
      if (in.has_act_band) {
        out.band_y0 = in.act_y0;
        out.band_y1 = in.act_y1;
        out.schedule_band_now = true;
      } else {
        out.schedule_disp_now = true;
      }
    }

    if (!in.overlay_occludes_page &&
        (in.sky_canvas_active ||
         (in.gui_page == PageId::GAMES && game_uses_imu_tilt(in.active_game))) &&
        in.motion_mag > 0.055f) {
      out.bump_user_touch_ms = true;
    }

    if (!in.anim_poller_running) {
      const bool page_anim_wake =
          !in.overlay_occludes_page &&
          ((in.gui_page == PageId::GAMES && in.active_game > 0 && in.game_anim_due) ||
           in.tool_anim_due || in.time_anim_due || in.clock_sweep_due ||
           in.greet_fade_due || home_rotate_imminent || in.sky_motion_due ||
           pause_exp_imminent || pause_exp_crossed ||
           in.home_overlay_motion_due || in.nav_scroll_or_sim_dirty);
      const bool need_anim_wake =
          in.va_busy || in.alert_or_critical_busy || in.video_stream_active || page_anim_wake;
      if (need_anim_wake) {
        out.ensure_anim_poller = true;
      }
    }
  } else if ((in.va_busy || (in.display_power_state == 1 && in.video_stream_active)) &&
             !in.anim_poller_running) {
    out.ensure_anim_poller = true;
  }

  if (in.display_power_state != prev_disp_pwr_) {
    const int prev_pwr = prev_disp_pwr_;
    prev_disp_pwr_ = in.display_power_state;
    if (prev_pwr != 0 && prev_disp_pwr_ == 0 && in.pending_wallpaper_fetch) {
      out.fetch_wallpaper = true;
    }
  }

  if (in.gui_page == PageId::SYSTEM &&
      (in.system_menu_mode == SystemMenuMode::UPDATE || in.system_menu_mode == SystemMenuMode::CONFIRM_UPDATE) &&
      in.display_power_state == 0 && !in.is_hibernating) {
    if (in.latest_fw_version != prev_fw_ver_) {
      prev_fw_ver_.assign(in.latest_fw_version.data(), in.latest_fw_version.size());
      out.fw_version_changed = true;
    }
  }
  return out;
}

CadenceScreensaverActions FrameCadenceController::evaluate_screensaver_20ms(
    const CadenceScreensaverInputs &in) const {
  CadenceScreensaverActions out{};
  bool driving = false;
  if (in.display_power_state == 1 && !in.va_visible && !in.wake_word_verifying && !in.is_hibernating) {
    const bool is_clock_ss = (in.screensaver_style == "Clock Face");
    if (!in.screensaver_style.empty() &&
        in.screensaver_style != "Photo Frame" &&
        in.screensaver_style != "Camera View" &&
        (!is_clock_ss || in.clock_face_anim)) {
      driving = true;
      if (!in.weather_step_pending &&
          screensaver_step_ready(in.now_ms, in.last_ambient_ms, in.last_disp_end_ms,
                                 in.render_in_flight, in.is_chip_p4, in.usb_or_stationary,
                                 in.speaker_audio_busy, in.va_visible, in.alert_ringing,
                                 !in.speaker_audio_busy && !in.is_chip_p4 && in.mww_running)) {
        out.record_ambient_ms = true;
        out.schedule_anim_full = true;
      }
    }
  }
  if (in.display_power_state == 1 && !in.va_visible) {
    out.sync_disp_poller = true;
    out.sync_disp_poller_val = driving;
  }
  return out;
}

MusicHudAutoFadeResult step_music_hud_auto_fade(
    MusicRuntimeState &m,
    uint32_t now_ms,
    std::string_view music_overlay_style_opt,
    bool touch_active,
    bool is_playing) noexcept {
  if (touch_active) return {};
  if (m.takeover == MusicTakeover::VOLUME) {
    if (m.takeover_interacted_ms > 0U) {
      const uint32_t idle_ms = (now_ms >= m.takeover_interacted_ms)
                                   ? (now_ms - m.takeover_interacted_ms)
                                   : 0U;
      if (idle_ms >= 5000U) {
        m.takeover = MusicTakeover::NONE;
        m.hud_active = true;
        m.hud_timer = now_ms;
        return {true, false};
      }
    }
    return {};
  }
  if (m.drilldown != MusicDrilldown::NONE ||
      m.takeover != MusicTakeover::NONE ||
      !m.hud_active) {
    return {};
  }
  const uint32_t hud_last_ms = m.hud_timer;
  const uint32_t elapsed_ms = (now_ms >= hud_last_ms) ? (now_ms - hud_last_ms) : 0U;
  const bool always_vis = (music_overlay_style_opt == "Always Visible");

  if (m.view == MusicView::NOW_PLAYING) {
    if (!always_vis && is_playing && elapsed_ms >= 6000U) {
      m.hud_active = false;
      return {true, false};
    }
    return {};
  }

  if (m.view == MusicView::LYRICS) {
    if (is_playing && elapsed_ms >= 6000U) {
      m.hud_active = false;
      return {true, false};
    }
    return {};
  }

  const uint32_t timeout_ms = 10000U;
  if (elapsed_ms >= timeout_ms) {
    m.drilldown = MusicDrilldown::NONE;
    m.mode_bar_win_start = 0;
    if (m.return_to_lyrics) {
      m.view = MusicView::LYRICS;
      m.return_to_lyrics = false;
      m.hud_active = !is_playing;
      m.hud_timer = m.hud_active ? now_ms : 0U;
    } else {
      m.view = MusicView::NOW_PLAYING;
      m.hud_active = always_vis || !is_playing;
      m.hud_timer = m.hud_active ? now_ms : 0U;
    }
    return {true, true};
  }
  return {};
}

Cadence20msActions FrameCadenceController::step_20ms(
    uint32_t now_ms, bool panel_on, bool wallpaper_loaded,
    bool mww_running, bool va_running, bool tts_audio_active,
    bool speaker_audio_busy, uint32_t rotate_period_ms) {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const bool sc_on = rs.showcase.is_active(now_ms);
  const uint8_t sc_va_phase = rs.showcase.effective_va_phase(now_ms);
  const bool va_visible = rs.voice.active || !rs.voice.status_text.empty() || (sc_va_phase != 0U);
  const bool motion_power = rs.hw_usb_connected || sc_on;

  Cadence20msInputs in{};
  in.now_ms = now_ms;
  in.panel_on = panel_on;
  in.display_power_state = rs.nav.display_power_state;
  in.gui_page = rs.nav.gui_page;
  in.home_subpage = rs.nav.home_subpage;
  in.active_game = rs.nav.active_game;
  in.game_anim_active =
      (rs.nav.gui_page == PageId::GAMES && rs.nav.active_game > 0) && active_game_needs_anim(now_ms);
  in.game_sfx_enabled = prefs.game_sound_effects;
  in.pending_game_sfx = pending_game_sfx();
  in.tools_anim_active =
      (rs.nav.tools_subpage == ToolsSubpage::STOPWATCH && rs.stopwatch.running) ||
      (rs.nav.tools_subpage == ToolsSubpage::DICE && dice_state().anim_active) ||
      (rs.nav.tools_subpage == ToolsSubpage::LEVEL) ||
      (rs.nav.tools_subpage == ToolsSubpage::COIN_FLIP && coin_state().anim_active);
  in.time_anim_active =
      (rs.nav.time_subpage == TimeSubpage::STOPWATCH && rs.stopwatch.running);
  const uint32_t latest_in_20ms =
      latest_monotonic_ts(touch_gesture().last_touch_ms, last_screen_wake_ms(), now_ms);
  const uint8_t cur_clock_face_20 = effective_clock_face(prefs, rs, now_ms);
  in.clock_smooth_sweep =
      (rs.nav.gui_page == PageId::CLOCK) &&
      (clock_smooth_sweep_active(motion_power, now_ms, latest_in_20ms,
                                 cur_clock_face_20, prefs.show_clock_seconds) ||
       clock_face_needs_live_anim(cur_clock_face_20, prefs, rs, now_ms, false));
  in.interactive_slide =
      rs.nav.menu_scroll_active ||
      any_vert_bounce_active(rs.nav.gui_page, now_ms) ||
      any_page_horiz_bounce_active(rs.nav.gui_page, rs.nav.home_subpage, now_ms) ||
      is_music_lyrics_anim_active(now_ms, speaker_audio_busy);
  in.dock_anim_active = any_dock_anim_active(rs.nav.gui_page, rs.nav.home_subpage, now_ms);
  in.dock_y0 = dock_dirty_band_y0();
  in.dock_y1 = SCREEN_H - 1;
  in.find_my_active = rs.alarms.find_my_active || (sc_on && rs.showcase.silent_find_my);
  const bool intercom_ringing_overlay =
      intercom_call_takeover_active() && !intercom_call_state().is_active();
  in.ringing_or_critical =
      rs.alarms.find_my_active || rs.alarms.ringing || rs.timers.ringing ||
      intercom_ringing_overlay ||
      (sc_on && (rs.showcase.silent_find_my || rs.showcase.silent_alarm)) ||
      (rs.alert.active && rs.alert.is_critical());
  in.va_visible = va_visible;
  in.va_running = va_running && !rs.voice.wake_word_verifying;
  in.tts_received = rs.voice.tts_received || (sc_va_phase == static_cast<uint8_t>(ShowcaseVaStage::SPEAKING));
  in.tts_audio_active = tts_audio_active;
  in.touch_active = touch_gesture().active;
  in.menu_scroll_active = rs.nav.menu_scroll_active;
  in.mww_running = mww_running;
  in.is_chip_p4 = (LATTER_CHIP_P4 != 0);
  in.is_dsi_panel = (LATTER_DSI_IRAM_SAFE != 0);
  in.speaker_audio_busy = speaker_audio_busy;
  in.render_in_flight = disp_render_in_flight(now_ms);
  in.weather_step_pending = is_weather_step_pending(now_ms);
  in.last_ambient_ms = last_ambient_anim_ms();
  in.last_disp_end_ms = last_disp_update_end_ms();

  const std::string_view sim_opt(effective_weather_sim_cstr(device_prefs_state(), rs, now_ms));
  const bool weather_sim_active = (sim_opt != "Live (Home Assistant)");
  const auto &ac = area_ctx_state();
  const bool custom_wall = !ac.wallpaper_url.empty() &&
                           !is_day_night_sky_wallpaper_url(ac.wallpaper_url) &&
                           ac.wallpaper_url == rs.music.loaded_wallpaper_url &&
                           wallpaper_loaded;
  const bool day_night_sky = is_day_night_sky_wallpaper_url(ac.wallpaper_url);
  const BackdropMode bd_mode = resolve_backdrop_mode(
      rs.nav.gui_page, rs.nav.home_subpage, prefs.weather_background,
      prefs.weather_app_background, weather_sim_active, custom_wall, day_night_sky);
  in.sky_enabled = (bd_mode == BackdropMode::LiveWeatherSky);
  in.motion_mag = rs.hw_motion_mag;
  in.rotate_period_ms = rotate_period_ms;

  const bool on_home_main =
      (rs.nav.gui_page == PageId::HOME && rs.nav.home_subpage == HomeSubpage::MAIN);
  in.home_rotate_due_ms = on_home_main ? home_activity_next_rotate_due_ms(now_ms) : 0U;
  in.pause_exp_due_ms =
      on_home_main ? audio_session().paused_music_expiry_due_ms(now_ms) : 0U;
  in.has_act_band = home_activity_band(in.act_y0, in.act_y1);
  in.greet_fading = is_wake_greeting_fading(now_ms, prefs.wake_greeting);
  in.act_sliding = home_activity_slide_active(now_ms);
  in.act_fade_settle = has_pending_home_activity_fade_settle(now_ms);
  in.video_stream_active = video_client().is_active();
  const bool qa_static_occluding =
      rs.nav.quick_actions_open && !is_qa_hib_snapback_active(rs, now_ms);
  in.overlay_occludes_page =
      qa_static_occluding || intercom_call_takeover_active() ||
      rs.alert.active || rs.nav.ota_in_progress || rs.nav.is_hibernating ||
      rs.voice.wake_word_verifying;

  const bool home_or_weather_page =
      on_home_main || (rs.nav.gui_page == PageId::WEATHER && in.sky_enabled);
  if (panel_on && rs.nav.display_power_state == 0 && home_or_weather_page &&
      !va_visible && !in.overlay_occludes_page) {
    in.sim_just_changed = weather_sim_dirty() ||
                          (in.sky_enabled != last_sky_enabled_) ||
                          (in.last_ambient_ms == 0U);
    if (in.sim_just_changed || (now_ms - last_cond_eval_ms_ >= 250U)) {
      weather_sim_dirty() = false;
      last_sky_enabled_ = in.sky_enabled;
      last_cond_eval_ms_ = now_ms;
      cached_has_motion_ =
          in.sky_enabled &&
          evaluate_sky_has_motion(sim_opt, weather_state().condition,
                                  weather_state().sun_state, now_ms);
      cached_has_fast_motion_ =
          cached_has_motion_ &&
          evaluate_sky_has_fast_motion(sim_opt, weather_state().condition,
                                       weather_state().sun_state, now_ms);
      cached_sky_is_fog_ =
          cached_has_motion_ &&
          evaluate_sky_is_fog(sim_opt, weather_state().condition, weather_state().sun_state);
    }
    const uint32_t latest_input_ms = touch_gesture().last_touch_ms;
    in.sky_stepping =
        in.sky_enabled &&
        weather_sky_motion_stepping(motion_power, now_ms, latest_input_ms, cached_has_motion_);
    in.sky_fast_motion = cached_has_fast_motion_;
    in.sky_is_fog = cached_sky_is_fog_;
  }

  const auto out = evaluate_20ms(in);
  if (is_music_lyrics_sync_imminent(now_ms, speaker_audio_busy)) {
    idle_anim_ticks_ = 0U;
  }
  if (out.clear_pending_game_sfx) {
    pending_game_sfx() = 0;
  }
  if (out.bump_user_touch_ms) {
    last_user_touch_ms() = now_ms;
  }
  return out;
}

Cadence250msActions FrameCadenceController::step_250ms(
    uint32_t now_ms, bool wallpaper_loaded, bool va_running,
    std::string_view latest_fw_version, uint32_t rotate_period_ms) {
  auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();

  Cadence250msInputs in{};
  in.now_ms = now_ms;
  in.display_power_state = rs.nav.display_power_state;
  in.is_hibernating = rs.nav.is_hibernating;
  in.gui_page = rs.nav.gui_page;
  in.home_subpage = rs.nav.home_subpage;
  in.system_menu_mode = rs.nav.system_menu_mode;
  in.active_game = rs.nav.active_game;
  in.game_anim_due =
      (rs.nav.gui_page == PageId::GAMES && rs.nav.active_game > 0) && active_game_needs_anim(now_ms);
  in.activity_mask = activity_source_mask();
  in.rotate_period_ms = rotate_period_ms;

  const bool on_home_main =
      (rs.nav.gui_page == PageId::HOME && rs.nav.home_subpage == HomeSubpage::MAIN);
  in.home_rotate_due_ms = on_home_main ? home_activity_next_rotate_due_ms(now_ms) : 0U;
  in.pause_exp_due_ms =
      on_home_main ? audio_session().paused_music_expiry_due_ms(now_ms) : 0U;
  in.has_act_band = home_activity_band(in.act_y0, in.act_y1);

  const std::string_view sim_opt(effective_weather_sim_cstr(device_prefs_state(), rs, now_ms));
  const bool weather_sim_active = (sim_opt != "Live (Home Assistant)");
  const auto &ac = area_ctx_state();
  const bool custom_wall = !ac.wallpaper_url.empty() &&
                           !is_day_night_sky_wallpaper_url(ac.wallpaper_url) &&
                           ac.wallpaper_url == rs.music.loaded_wallpaper_url &&
                           wallpaper_loaded;
  const bool day_night_sky = is_day_night_sky_wallpaper_url(ac.wallpaper_url);
  const BackdropMode bd_mode = resolve_backdrop_mode(
      rs.nav.gui_page, rs.nav.home_subpage, prefs.weather_background,
      prefs.weather_app_background, weather_sim_active, custom_wall, day_night_sky);
  const bool sc_on = rs.showcase.is_active(now_ms);
  const bool motion_power = rs.hw_usb_connected || sc_on;
  const bool va_visible = rs.voice.active || !rs.voice.status_text.empty() || rs.showcase.has_va_preview(now_ms);
  bool music_hud_changed = false;
  bool remote_vol_auto_returned = false;
  const bool music_holdoff_reconciled =
      rs.music.expire_optimistic_holdoffs(media_state(), now_ms);
  const bool remote_holdoff_reconciled =
      rs.remote.expire_vol_holdoff(remote_state(), now_ms);
  const bool vol_holdoff_reconciled =
      music_holdoff_reconciled || remote_holdoff_reconciled;
  if (rs.nav.gui_page != PageId::REMOTE) {
    rs.remote.mode_bar_win_start = 0;
  } else if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating && !va_visible &&
             rs.nav.remote_subpage == RemoteSubpage::VOLUME) {
    const uint32_t touch_ms = touch_gesture().last_touch_ms;
    const uint32_t touch_age = static_cast<uint32_t>(now_ms - touch_ms);
    const uint32_t since_enter = static_cast<uint32_t>(touch_ms - rs.remote.vol_subpage_enter_ms);
    if (touch_gesture().start_page == PageId::REMOTE &&
        rs.remote.vol_subpage_enter_ms != 0U &&
        touch_age < 0x80000000U &&
        since_enter > 0U &&
        since_enter < 0x80000000U) {
      rs.remote.vol_subpage_enter_ms = (touch_ms == 0U) ? 1U : touch_ms;
    }
    remote_vol_auto_returned = step_remote_volume_auto_return(now_ms, touch_gesture().active);
  }
  if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating && !va_visible &&
      rs.nav.gui_page == PageId::MUSIC) {
    const auto &ms = media_state();
    const bool music_playing = is_music_playing_effective(
        !ms.is_local, latter_runtime().is_local_mp_playing(), ms.state, now_ms);
    if (rs.music.hud_active &&
        !touch_gesture().active &&
        touch_gesture().start_page == PageId::MUSIC &&
        touch_gesture().last_touch_ms <= now_ms &&
        touch_gesture().last_touch_ms > rs.music.hud_timer) {
      rs.music.hud_timer = touch_gesture().last_touch_ms;
    }
    const bool on_ambient_music =
        is_music_ambient_tab(rs.music.view) &&
        rs.music.drilldown == MusicDrilldown::NONE &&
        rs.music.takeover == MusicTakeover::NONE;
    if (!touch_gesture().active && !(sc_on && rs.showcase.music_hud_lock)) {
      if (prev_music_playing_250ms_ && !music_playing &&
          on_ambient_music && !rs.music.hud_active &&
          is_music_paused_effective(false, ms.is_local, ms.state)) {
        rs.music.hud_active = true;
        rs.music.hud_timer = now_ms;
        music_hud_changed = true;
      } else if (!prev_music_playing_250ms_ && music_playing &&
                 on_ambient_music && rs.music.hud_active) {
        rs.music.hud_timer = now_ms;
      }
      prev_music_playing_250ms_ = music_playing;
    }
    if (!(sc_on && rs.showcase.music_hud_lock)) {
      const std::string_view ov_opt(pref_music_overlay_style_cstr(prefs));
      const auto fade_res = step_music_hud_auto_fade(
          rs.music, now_ms, ov_opt, touch_gesture().active, music_playing);
      if (fade_res.sprung_back_to_now_playing) {
        mode_bar_anim().snap(
            0, mode_bar_slot_for_music_view(rs.music.view, layout().dock_slot_count));
      }
      music_hud_changed = music_hud_changed || fade_res.changed;
    }
  } else {
    prev_music_playing_250ms_ = false;
  }
  in.sky_canvas_active = !va_visible && (bd_mode == BackdropMode::LiveWeatherSky);
  in.motion_mag = rs.hw_motion_mag;
  in.anim_poller_running = ui_anim_poller_running();

  if (rs.nav.display_power_state == 0 && !rs.nav.is_hibernating && !in.anim_poller_running) {
    if (in.sky_canvas_active) {
      const uint32_t latest_in = touch_gesture().last_touch_ms;
      const bool has_motion =
          evaluate_sky_has_motion(sim_opt, weather_state().condition,
                                  weather_state().sun_state, now_ms);
      in.sky_motion_due =
          weather_sky_motion_stepping(motion_power, now_ms, latest_in, has_motion);
    }
    const uint32_t greet_age_ms = now_ms - wake_greeting_start_ms();
    in.greet_fade_due =
        prefs.wake_greeting && wake_greeting_latched() && on_home_main &&
        (greet_age_ms >= (kWakeGreetingHoldMs - 260U) &&
         greet_age_ms <= (kWakeGreetingTotalMs + 250U));
    in.tool_anim_due =
        (rs.nav.gui_page == PageId::TOOLS) &&
        ((rs.nav.tools_subpage == ToolsSubpage::STOPWATCH && rs.stopwatch.running) ||
         (rs.nav.tools_subpage == ToolsSubpage::DICE && dice_state().anim_active) ||
         (rs.nav.tools_subpage == ToolsSubpage::LEVEL) ||
         (rs.nav.tools_subpage == ToolsSubpage::COIN_FLIP && coin_state().anim_active));
    in.time_anim_due =
        (rs.nav.gui_page == PageId::TIME) &&
        (rs.nav.time_subpage == TimeSubpage::STOPWATCH && rs.stopwatch.running);
    const uint32_t latest_in_clock =
        latest_monotonic_ts(touch_gesture().last_touch_ms, last_screen_wake_ms(), now_ms);
    const uint8_t cur_clock_face_250 = effective_clock_face(prefs, rs, now_ms);
    in.clock_sweep_due =
        (rs.nav.gui_page == PageId::CLOCK) &&
        (clock_smooth_sweep_active(motion_power, now_ms, latest_in_clock,
                                   cur_clock_face_250, prefs.show_clock_seconds) ||
         clock_face_needs_live_anim(cur_clock_face_250, prefs, rs, now_ms, false));
    in.home_overlay_motion_due =
        home_activity_slide_active(now_ms) ||
        has_pending_home_activity_fade_settle(now_ms) ||
        is_home_activity_carousel_animating(now_ms);
    in.nav_scroll_or_sim_dirty =
        any_dock_anim_active(rs.nav.gui_page, rs.nav.home_subpage, now_ms) ||
        any_vert_bounce_active(rs.nav.gui_page, now_ms) ||
        any_page_horiz_bounce_active(rs.nav.gui_page, rs.nav.home_subpage, now_ms) ||
        is_music_lyrics_anim_active(now_ms, latter_runtime().is_local_mp_playing()) ||
        is_music_lyrics_sync_imminent(now_ms, latter_runtime().is_local_mp_playing()) ||
        rs.nav.menu_scroll_active || weather_sim_dirty();
  }

  in.va_busy = va_visible || (va_running && !rs.voice.wake_word_verifying) || rs.voice.tts_received;
  const bool intercom_ringing_250 =
      intercom_call_takeover_active() && !intercom_call_state().is_active();
  in.alert_or_critical_busy =
      rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active ||
      intercom_ringing_250 ||
      (sc_on && (rs.showcase.silent_find_my || rs.showcase.silent_alarm)) ||
      (rs.alert.active && rs.alert.is_critical());
  in.pending_wallpaper_fetch =
      !ac.wallpaper_url.empty() &&
      !is_day_night_sky_wallpaper_url(ac.wallpaper_url) &&
      ac.wallpaper_url != rs.music.loaded_wallpaper_url;
  in.video_stream_active = video_client().is_active();
  const bool qa_static_occluding_250 =
      rs.nav.quick_actions_open && !is_qa_hib_snapback_active(rs, now_ms);
  in.overlay_occludes_page =
      qa_static_occluding_250 || intercom_call_takeover_active() ||
      rs.alert.active || rs.nav.ota_in_progress || rs.nav.is_hibernating ||
      rs.voice.wake_word_verifying;
  in.latest_fw_version = latest_fw_version;

  auto out = evaluate_250ms(in);
  const bool holdoff_visible_dirty =
      vol_holdoff_reconciled && rs.nav.display_power_state == 0 && !rs.nav.is_hibernating;
  if (music_hud_changed || remote_vol_auto_returned || holdoff_visible_dirty) {
    mark_dirty_full();
    out.schedule_disp_now = true;
  }
  if (out.bump_user_touch_ms) {
    last_user_touch_ms() = now_ms;
  }
  if (rs.nav.update_check_state == static_cast<int>(UpdateCheckState::Checking)) {
    if (out.fw_version_changed || (now_ms - rs.nav.update_check_timer >= 4000U)) {
      rs.nav.update_check_state = static_cast<int>(UpdateCheckState::Checked);
      rs.nav.update_check_timer = now_ms;
      mark_dirty_full();
      out.schedule_disp_now = true;
    }
  } else if (rs.nav.update_check_state == static_cast<int>(UpdateCheckState::Checked)) {
    if (out.fw_version_changed || (now_ms - rs.nav.update_check_timer >= 3500U)) {
      rs.nav.update_check_state = static_cast<int>(UpdateCheckState::Idle);
      mark_dirty_full();
      out.schedule_disp_now = true;
    }
  }
  return out;
}

CadenceScreensaverActions FrameCadenceController::step_screensaver_20ms(
    uint32_t now_ms, bool speaker_audio_busy, bool mww_running) const {
  const auto &rs = runtime_state();
  const auto &prefs = persisted_prefs();
  const bool sc_on = rs.showcase.is_active(now_ms);
  CadenceScreensaverInputs in{};
  in.now_ms = now_ms;
  in.display_power_state = rs.nav.display_power_state;
  in.is_hibernating = rs.nav.is_hibernating;
  in.va_visible = rs.voice.active || !rs.voice.status_text.empty() || rs.showcase.has_va_preview(now_ms);
  in.wake_word_verifying = rs.voice.wake_word_verifying;
  in.screensaver_style = effective_screensaver_style_cstr(prefs, rs, now_ms);
  in.clock_face_anim = screensaver_clock_needs_anim_tick(prefs, rs, now_ms);
  in.usb_or_stationary = (LATTER_IS_STATIONARY != 0) || !LATTER_HAS_BATTERY || rs.hw_usb_connected || sc_on;
  in.speaker_audio_busy = speaker_audio_busy;
  in.alert_ringing = rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active ||
                     (sc_on && (rs.showcase.silent_find_my || rs.showcase.silent_alarm));
  in.mww_running = mww_running;
  in.is_chip_p4 = (LATTER_CHIP_P4 != 0);
  in.render_in_flight = disp_render_in_flight(now_ms);
  in.weather_step_pending = is_weather_step_pending(now_ms);
  in.last_ambient_ms = last_ambient_anim_ms();
  in.last_disp_end_ms = last_disp_update_end_ms();
  return evaluate_screensaver_20ms(in);
}


}  // namespace latter_ui
