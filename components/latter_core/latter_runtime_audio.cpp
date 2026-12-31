// ==============================================================================
// Latter Runtime — Audio, Voice Assistant, Media Player & Intercom Subsystem
// (components/latter_core/latter_runtime_audio.cpp)
// ==============================================================================

#include "latter_runtime.h"

#ifdef USE_ESP32

#include "esphome/core/application.h"
#include "esphome/core/log.h"
#include "esphome/core/preferences.h"
#ifdef USE_API
#include "esphome/components/api/api_server.h"
#endif
#ifdef USE_WIFI
#include "esphome/components/wifi/wifi_component.h"
#endif
#include "latter_actions.h"
#include "state/state_nvs_snapshot.h"

#include <esp_heap_caps.h>
#include <esp_random.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace latter_core {

namespace {

void log_chime_prof_(const char *event, int id, int hw_st, int snd_st, uint32_t dt_ms, int sp_st,
                     const SpeakerAdapter &snd_mix, const SpeakerAdapter &phys_spk,
                     int extra = 0) noexcept {
  if (!profiler_enabled()) return;
  const int m_run = (snd_mix.ctx != nullptr && snd_mix.is_running_fn != nullptr &&
                     snd_mix.is_running_fn(snd_mix.ctx))
                        ? 1
                        : 0;
  const int m_stop = (snd_mix.ctx != nullptr && snd_mix.is_stopped_fn != nullptr &&
                      snd_mix.is_stopped_fn(snd_mix.ctx))
                         ? 1
                         : 0;
  const int m_pl = (snd_mix.ctx != nullptr && snd_mix.is_played_out_fn != nullptr &&
                    snd_mix.is_played_out_fn(snd_mix.ctx))
                       ? 1
                       : 0;
  const int m_buf = (snd_mix.ctx != nullptr && snd_mix.has_buffered_fn != nullptr &&
                     snd_mix.has_buffered_fn(snd_mix.ctx))
                        ? 1
                        : 0;
  const int p_run = (phys_spk.ctx != nullptr && phys_spk.is_running_fn != nullptr &&
                     phys_spk.is_running_fn(phys_spk.ctx))
                        ? 1
                        : 0;
  const int p_pl = (phys_spk.ctx != nullptr && phys_spk.is_played_out_fn != nullptr &&
                    phys_spk.is_played_out_fn(phys_spk.ctx))
                       ? 1
                       : 0;
  const int p_buf = (phys_spk.ctx != nullptr && phys_spk.has_buffered_fn != nullptr &&
                     phys_spk.has_buffered_fn(phys_spk.ctx))
                        ? 1
                        : 0;
  LATTER_PROF_LOGI(
      "[PROF:AUDIO] event=%s id=%d hw=%d snd=%d dt=%lums sp=%d mix=%d/%d/%d/%d phys=%d/%d/%d x=%d",
      event, id, hw_st, snd_st, static_cast<unsigned long>(dt_ms), sp_st, m_run, m_stop, m_pl,
      m_buf, p_run, p_pl, p_buf, extra);
}

}  // namespace

// ==============================================================================
// Media Player / Sendspin Callbacks
// ==============================================================================

void LatterRuntime::on_sound_player_play() noexcept {
  const bool chime_stage =
      (this->sound_stage_ == SoundStage::ChimePreBoostMute) ||
      (this->sound_stage_ == SoundStage::ChimeWaitPlayStart) ||
      (this->sound_stage_ == SoundStage::ChimeWaitClipEnd) ||
      (this->sound_stage_ == SoundStage::ChimeIntercomGap) ||
      (this->sound_stage_ == SoundStage::ChimeWaitMixerDrain) ||
      (this->sound_stage_ == SoundStage::ChimeTailDrain);
  const bool chime_running =
      runtime_state().alert.chime_active || chime_stage ||
      (this->audio_hw_cont_ == AudioHwCont::StartChimeClip);
  if (chime_running) {
    const auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
    const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
    log_chime_prof_("CHIME_SP_PLAY", static_cast<int>(this->pending_chime_),
                    static_cast<int>(this->audio_hw_stage_), static_cast<int>(this->sound_stage_),
                    monotonic_elapsed_ms(::esphome::millis(), this->sound_stage_ms_), sp_st,
                    this->mixers_[static_cast<size_t>(MixerSlot::Sound)], this->phys_spk_);
  }
  this->sync_output_volume(0);
}

void LatterRuntime::on_sound_player_idle() noexcept {
  const bool chime_running =
      (this->sound_stage_ == SoundStage::ChimePreBoostMute) ||
      (this->sound_stage_ == SoundStage::ChimeWaitPlayStart) ||
      (this->sound_stage_ == SoundStage::ChimeWaitClipEnd) ||
      (this->sound_stage_ == SoundStage::ChimeIntercomGap) ||
      (this->sound_stage_ == SoundStage::ChimeWaitMixerDrain) ||
      (this->sound_stage_ == SoundStage::ChimeTailDrain) ||
      (this->audio_hw_cont_ == AudioHwCont::StartChimeClip);
  if (chime_running || runtime_state().alert.chime_active) {
    const auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
    const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
    log_chime_prof_("CHIME_SP_IDLE", static_cast<int>(this->pending_chime_),
                    static_cast<int>(this->audio_hw_stage_), static_cast<int>(this->sound_stage_),
                    monotonic_elapsed_ms(::esphome::millis(), this->sound_stage_ms_), sp_st,
                    this->mixers_[static_cast<size_t>(MixerSlot::Sound)], this->phys_spk_,
                    chime_running ? 1 : 0);
  }
  if (!chime_running) {
    runtime_state().alert.chime_active = false;
  }
  this->sync_output_volume(0);
}

void LatterRuntime::on_sendspin_group_state() noexcept {
  const auto &ss = this->media_players_[static_cast<size_t>(MediaPlayerSlot::SendspinGroup)];
  const int cur_ss = (ss.state_fn != nullptr) ? ss.state_fn(ss.ctx) : kMpIdle;
  if (cur_ss == kMpPlaying) {
    if (this->last_ss_state_ != cur_ss) {
      audio_arbitrator().cancel_media_idle_debounce();
      this->sync_audio_hw(kHwHintNone);
    }
  } else if (this->last_ss_state_ == kMpPlaying) {
    const auto &v = runtime_state().voice;
    if (!v.active && !v.tts_received) {
      audio_arbitrator().arm_media_idle_debounce(::esphome::millis());
    }
  }
  this->last_ss_state_ = cur_ss;
}

void LatterRuntime::on_local_mp_state() noexcept {
  auto &rs = runtime_state();
  const auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
  const int cur_st = (mp.state_fn != nullptr) ? mp.state_fn(mp.ctx) : kMpIdle;
  const float v = (mp.volume_fn != nullptr) ? mp.volume_fn(mp.ctx) : NAN;
  const bool vol_valid = !std::isnan(v) && v >= 0.0f;
  const bool state_changed = (cur_st != this->last_mp_state_);
  const bool vol_changed =
      vol_valid && (this->last_mp_vol_ < 0.0f || std::fabs(v - this->last_mp_vol_) >= 0.005f);
  if (vol_valid) {
    this->sync_output_volume(0);
  }
  const uint32_t now_ms = ::esphome::millis();
  if (vol_changed && speaker_volume_boot_synced()) {
    const float pct = std::clamp(std::round(v * 100.0f), 0.0f, 100.0f);
    const uint8_t pct_u8 = static_cast<uint8_t>(std::lround(pct));
    if (persisted_prefs().speaker_volume_pct != pct_u8) {
      persisted_prefs().speaker_volume_pct = pct_u8;
      schedule_persisted_prefs_save(now_ms);
    }
    if (pct_u8 > 0U) {
      rs.nav.pre_mute_volume_pct = pct_u8;
    }
    if (this->last_mp_vol_ >= 0.0f && media_state().is_local &&
        (now_ms - rs.music.feedback_timer > 150U)) {
      rs.music.action_feedback = (pct_u8 == 0U)
                                     ? std::string("Volume: Muted")
                                     : ("Volume: " + std::to_string(static_cast<int>(pct_u8)) + "%");
      rs.music.feedback_timer = now_ms;
    }
  }
  if (state_changed) {
    sync_audio_session_media_observation(cur_st == kMpPlaying, cur_st == kMpPaused, now_ms);
  }
  if (state_changed || vol_changed) {
    this->last_mp_state_ = cur_st;
    if (vol_valid) this->last_mp_vol_ = v;
    if ((rs.nav.gui_page == PageId::MUSIC || rs.nav.quick_actions_open ||
         (state_changed && rs.nav.gui_page == PageId::HOME)) &&
        rs.nav.display_power_state == 0 && !rs.voice.active) {
      if (!state_changed && vol_changed && rs.nav.quick_actions_open) {
        if (!quick_actions_controls_remote_volume(rs, media_state(), now_ms)) {
          ui_bridge().schedule_quick_actions_vol_band(now_ms, true);
        }
      } else if (!state_changed && vol_changed && !rs.nav.quick_actions_open &&
                 rs.nav.gui_page == PageId::MUSIC && rs.music.takeover == MusicTakeover::VOLUME) {
        ui_bridge().schedule_music_vol_band(true);
      } else {
        this->schedule_throttled_disp_update();
      }
    }
  }
}

void LatterRuntime::on_local_mp_announcement() noexcept {
  if (is_any_dictation_or_ptt_active()) {
    auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
    if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdStop, true);
    return;
  }
  const uint32_t now_ms = ::esphome::millis();
  audio_arbitrator().cancel_media_idle_debounce();
  audio_arbitrator().cancel_echo_gate();
  display_lifecycle().disarm_idle();
  if (!runtime_state().voice.active &&
      spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Media)]) &&
      needs_pre_boost_dma_drain_mute(this->local_mp_volume(), 80.0f, false)) {
    audio_arbitrator().arm_dma_drain_mute(now_ms);
    this->start_sync_audio_hw_(kHwHintForceSpeaker | kHwHintVoiceVol, AudioHwCont::None);
    this->ann_pre_boost_mute_ = true;
    this->ann_pre_boost_mute_ms_ = now_ms;
    return;
  }
  this->finish_announcement_after_mute_(now_ms);
}

void LatterRuntime::finish_announcement_after_mute_(uint32_t now_ms) noexcept {
  auto &rs = runtime_state();
  if (!cam_call_active() && !cam_listen_active()) {
    rs.voice.tts_received = true;
  }
  if (rs.voice.active) {
    rs.voice.vad_active = false;
    rs.voice.status_text = "Responding...";
  }
  audio_arbitrator().arm_announce_stall_check(now_ms);
  this->start_sync_audio_hw_(kHwHintForceSpeaker | kHwHintVoiceVol, AudioHwCont::FinishAnnouncement);
}

void LatterRuntime::on_local_mp_play() noexcept {
  const auto &v = runtime_state().voice;
  if (v.active || v.tts_received) return;
  auto &rs = runtime_state();
  const uint32_t now_play_ms = ::esphome::millis();
  rs.music.pos_sync_time = now_play_ms;
  if (media_state().is_local) {
    media_state().state = "playing";
  }
  sync_audio_session_media_observation(true, false, now_play_ms);
  const auto ao = try_auto_open_music_on_playback_start(
      rs, media_state(), persisted_prefs(), now_play_ms, ui_bridge().is_pin_pad_open(),
      this->local_album_art_w(), /*is_local_play_event=*/true, ui_bridge().last_touch_ms());
  if (ao.wake_from_screensaver) {
    note_wake_reason(WakeReason::MEDIA);
    this->wake_to_active();
  }
  if (ao.fetch_remote_art && !ao.wake_from_screensaver) {
    this->fetch_remote_art_debounced();
  }
  if (ao.fetch_music_lyrics) {
    emit_music_lyrics_fetch("", "", now_play_ms);
  }
  if (ao.mark_dirty_full) {
    ui_bridge().mark_dirty_full();
  }
  audio_arbitrator().cancel_media_idle_debounce();
  audio_arbitrator().cancel_echo_gate();
  this->start_sync_audio_hw_(kHwHintForceSpeaker, AudioHwCont::FinishLocalPlay);
}

void LatterRuntime::on_local_mp_pause() noexcept {
  auto &rs = runtime_state();
  const uint32_t now_pause_ms = ::esphome::millis();
  audio_session().note_local_playback_stopped();
  if (media_state().is_local &&
      (media_state().state == "playing" || media_state().state == "buffering")) {
    media_state().state = "paused";
  }
  sync_audio_session_media_observation(false, true, now_pause_ms);
  if (rs.music.pos_sync_time > 0U) {
    rs.music.pos_base += static_cast<float>(now_pause_ms - rs.music.pos_sync_time) / 1000.0f;
    rs.music.pos_sync_time = 0U;
  }
  if (rs.nav.display_power_state == 0) {
    display_lifecycle().note_activity(now_pause_ms);
  }
  audio_arbitrator().arm_media_pause_settle(now_pause_ms);
  auto &mm = this->mixers_[static_cast<size_t>(MixerSlot::Media)];
  if (mm.stop_fn != nullptr) mm.stop_fn(mm.ctx);
}

void LatterRuntime::on_local_mp_idle() noexcept {
  const uint32_t now_idle_ms = ::esphome::millis();
  const auto &ss = this->media_players_[static_cast<size_t>(MediaPlayerSlot::SendspinGroup)];
  const bool ss_playing = (ss.state_fn != nullptr && ss.state_fn(ss.ctx) == kMpPlaying);
  if (should_drain_va_on_media_idle()) {
    this->start_va_tts_drain_();
    const auto &ms = media_state();
    if (!ms.is_local || (ms.state != "playing" && ms.state != "buffering" && !ss_playing)) {
      audio_session().note_local_playback_stopped();
    }
    sync_audio_session_media_observation(false, false, now_idle_ms);
    return;
  }
  if (audio_arbitrator().in_explicit_pause_window(now_idle_ms)) {
    auto &mm = this->mixers_[static_cast<size_t>(MixerSlot::Media)];
    if (mm.stop_fn != nullptr) mm.stop_fn(mm.ctx);
  }
  const auto &ms = media_state();
  if (!ms.is_local || (ms.state != "playing" && ms.state != "buffering" && !ss_playing)) {
    audio_session().note_local_playback_stopped();
  }
  sync_audio_session_media_observation(false, false, now_idle_ms);
  const auto &rs = runtime_state();
  if (!rs.voice.active && !rs.voice.wake_word_verifying) {
    if (rs.nav.display_power_state == 0) {
      display_lifecycle().note_activity(now_idle_ms);
    }
    audio_arbitrator().arm_media_idle_debounce(now_idle_ms);
  }
}

void LatterRuntime::on_track_meta_changed_sv_(TrackMetaSlot slot, std::string_view value) noexcept {
  auto &rs = runtime_state();
  std::string *target = nullptr;
  if (slot == TrackMetaSlot::Title) target = &rs.music.last_sendspin_title;
  else if (slot == TrackMetaSlot::Artist) target = &rs.music.last_sendspin_artist;
  else target = &rs.music.last_sendspin_album;
  if (*target == value) return;
  target->assign(value.data(), value.size());
  if (slot == TrackMetaSlot::Title && !value.empty()) {
    music_queue_cleared() = false;
  }
  const auto &ms = media_state();
  if (!ms.is_local) return;
  if (!value.empty() && rs.nav.display_power_state == 0 && rs.nav.gui_page == PageId::MUSIC &&
      this->local_album_art_w() == 0 && !ms.art_url.empty() &&
      ms.art_url != rs.music.loaded_art_url) {
    this->fetch_remote_art_debounced();
  }
  if (rs.nav.gui_page == PageId::MUSIC) {
    this->schedule_throttled_disp_update();
  } else if (slot != TrackMetaSlot::Album && rs.nav.display_power_state == 0 &&
             !rs.voice.active && rs.nav.gui_page == PageId::HOME && rs.nav.home_subpage == 0) {
    const bool allow_band = (slot == TrackMetaSlot::Artist) || !value.empty();
    if (!allow_band || !ui_bridge().schedule_home_activity_band(true, true)) {
      this->schedule_throttled_disp_update();
    }
  }
}

// ==============================================================================
// Wake Word & Voice Assistant Event Handlers
// ==============================================================================

void LatterRuntime::on_mww_detected_sv_(std::string_view wake_word) noexcept {
  auto &rs = runtime_state();
  rs.voice.last_detected_wake_word.assign(wake_word.data(), wake_word.size());
  ESP_LOGI("mww", "On-board wake word detected: %s", rs.voice.last_detected_wake_word.c_str());

  this->mww_start_guard_.clear();
  ui_bridge().cancel_ambient_weather_step();
  this->cancel_va_subflows_();
  const uint32_t now_ms = ::esphome::millis();
  const bool ww_audio =
      this->va_.is_ww_audio_active_fn != nullptr && this->va_.is_ww_audio_active_fn(this->va_.ctx);
  if (ww_audio) {
    log_audio_profile("WW_VERIFY_START", rs.voice.last_detected_wake_word.c_str());
    begin_va_wake_word_verify_state(now_ms);
    this->apply_power_policy();
    if (this->va_.start_fn != nullptr) {
      this->va_.start_fn(this->va_.ctx, &rs.voice.last_detected_wake_word);
    }
    return;
  }
  const bool wake = begin_va_session_state(now_ms, this->panel_is_on(), false);
  this->apply_power_policy();
  this->va_restore_pending_ = false;
  if (wake) this->wake_to_active();
  if (should_pause_music_for_va(this->is_local_mp_playing())) {
    this->begin_pause_music_then_(AudioHwCont::StartVaWakeWord, now_ms);
  } else {
    this->start_sync_audio_hw_(kHwHintCaptureMute, AudioHwCont::StartVaWakeWord);
  }
}

void LatterRuntime::on_va_client_connected() noexcept {
  this->apply_wake_word_sensitivities();
  this->sync_audio_hw(kHwHintNone);
}

void LatterRuntime::on_va_client_disconnected() noexcept {
  this->apply_wake_word_sensitivities();
  const auto &v = runtime_state().voice;
  if (v.active || v.wake_word_verifying || v.tts_received || is_any_dictation_or_ptt_active()) {
    this->cancel_va();
    return;
  }
  this->sync_audio_hw(kHwHintNone);
}

void LatterRuntime::on_va_wake_word_detected() noexcept {
  auto &rs = runtime_state();
  if (!rs.voice.wake_word_verifying) return;
  log_audio_profile("VA_WW_VERIFIED");
  const bool wake = begin_va_session_state(::esphome::millis(), this->panel_is_on(), true);
  rs.voice.status_text = "Listening...";
  this->apply_power_policy();
  this->va_restore_pending_ = false;
  if (wake) this->wake_to_active();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::on_va_wake_word_rejected() noexcept {
  ESP_LOGI("va", "Wake word rejected by Home Assistant — staying silent");
  log_audio_profile("VA_WW_REJECTED");
  finish_va_wake_word_rejected_state();
  this->apply_power_policy();
  this->sync_audio_hw(kHwHintNone);
}

void LatterRuntime::on_va_listening() noexcept {
  this->cancel_va_subflows_();
  auto &rs = runtime_state();
  rs.voice.wake_word_verifying = false;
  if (rs.showcase.va_stage != 0U || rs.showcase.reel_active) {
    rs.showcase.va_stage = 0U;
    rs.showcase.reel_active = false;
  }
  log_audio_profile("VA_LISTEN_START");
  ui_bridge().trim_psram_for_va_session();
  this->apply_power_policy();
  if (!is_any_dictation_or_ptt_active()) {
    if (!rs.voice.active) {
      rs.voice.return_page = rs.nav.gui_page;
      rs.voice.active = true;
    }
  }
  const uint32_t now_ms = ::esphome::millis();
  if (should_pause_music_for_va(this->is_local_mp_playing())) {
    this->listening_after_pause_pending_ = true;
    this->begin_pause_music_then_(AudioHwCont::None, now_ms);
    return;
  }
  this->finish_va_listening_after_pause_();
}

void LatterRuntime::finish_va_listening_after_pause_() noexcept {
  this->listening_after_pause_pending_ = false;
  const uint32_t now_ms = ::esphome::millis();
  audio_arbitrator().cancel_media_idle_debounce();
  display_lifecycle().disarm_idle();
  const bool mic_muted =
      this->mic_resampled_.get_mute_fn != nullptr &&
      this->mic_resampled_.get_mute_fn(this->mic_resampled_.ctx);
  if (mic_muted ||
      spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Announcement)]) ||
      spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Sound)]) ||
      spk_unplayed_(this->phys_spk_)) {
    audio_arbitrator().arm_echo_gate(now_ms, this->announcement_buffer_s_ * 1000U + 500U);
  }
  this->sync_audio_hw(kHwHintCaptureMute);
  if (!this->is_mww_running()) {
    hal::hal_audio_codec().latch_adc_csm();
  }
  auto &rs = runtime_state();
  rs.voice.was_cancelled = false;
  rs.voice.vad_active = false;
  rs.voice.tts_received = false;
  const auto dict = handle_va_listening_dictation_ui(now_ms);
  if (dict.handled) {
    if (dict.sync_camera) this->sync_camera_stream();
    ui_bridge().schedule_disp_update();
    return;
  }
  audio_session().note_va_phase(AudioSessionPhase::VaListening);
  this->va_restore_pending_ = false;
  const bool wake_scr = persisted_prefs().wake_screen_on_assist;
  const bool panel_on = this->panel_is_on();
  va_display_restore().capture(rs.nav.display_power_state, panel_on, now_ms, false);
  if ((rs.nav.display_power_state != 0 || !panel_on) && wake_scr) {
    note_wake_reason(WakeReason::VOICE);
    this->wake_to_active();
  }
  rs.voice.status_text = "Listening...";
  ESP_LOGD("va", "Status: Listening...");
  if (rs.nav.display_power_state == 0 || wake_scr) {
    ui_bridge().schedule_disp_update();
  }
}

void LatterRuntime::on_va_vad_changed(bool vad_start) noexcept {
  display_lifecycle().disarm_idle();
  log_audio_profile(vad_start ? "VA_VAD_START" : "VA_VAD_END");
  (void)handle_va_vad_dictation_ui(vad_start, ::esphome::millis());
  ESP_LOGD("va", "%s", vad_start ? "Status: Listening (VAD active)..." : "Status: Thinking...");
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::on_va_stt_end_sv_(std::string_view stt_text) noexcept {
  display_lifecycle().disarm_idle();
  const uint32_t now_stt_ms = ::esphome::millis();
  const std::string stt_s(stt_text);
  log_audio_profile("VA_STT_END", stt_s.c_str());
  const auto dict = handle_va_stt_end_dictation(stt_text, now_stt_ms);
  if (dict.handled) {
    this->abort_va();
    if (dict.sync_camera) this->sync_camera_stream();
    this->sync_audio_hw(kHwHintNone);
    this->apply_power_policy();
    ui_bridge().schedule_disp_update();
    return;
  }
  auto &rs = runtime_state();
  rs.voice.status_text = "Thinking...";
  if (match_local_media_voice_cmd(stt_text) == LocalVoiceMediaCmd::PauseOrStop) {
    rs.voice.resume_music_after = false;
    audio_session().set_paused_for_va(false, now_stt_ms);
    ESP_LOGD("va", "Stop/Pause media intent detected: clearing va_resume_music_after");
  }
  this->sync_audio_hw(kHwHintForceSpeaker | kHwHintVoiceVol | kHwHintDmaMute);
  ESP_LOGD("va", "STT End (hidden): %s", stt_s.c_str());
}

void LatterRuntime::on_va_intent_progress_sv_(std::string_view text) noexcept {
  if (text.empty()) return;
  if (is_any_dictation_or_ptt_active()) {
    auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
    if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdStop, true);
    return;
  }
  this->begin_va_tts_response_();
}

void LatterRuntime::on_va_tts_start() noexcept {
  if (is_any_dictation_or_ptt_active()) return;
  log_audio_profile("VA_TTS_START");
  this->begin_va_tts_response_();
}

void LatterRuntime::on_va_tts_end_sv_(std::string_view url) noexcept {
  if (is_any_dictation_or_ptt_active()) {
    auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
    if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdStop, true);
    return;
  }
  ESP_LOGD("va", "TTS URL ready: %.*s", static_cast<int>(url.size()), url.data());
  this->begin_va_tts_response_();
}

void LatterRuntime::on_va_error_sv_(std::string_view code, std::string_view message) noexcept {
  this->va_drain_stage_ = VaDrainStage::Idle;
  if (this->audio_hw_cont_ == AudioHwCont::FinishBeginVaTts ||
      this->audio_hw_cont_ == AudioHwCont::FinishAnnouncement) {
    this->audio_hw_cont_ = AudioHwCont::None;
  }
  const uint32_t now_ms = ::esphome::millis();
  const auto &v = runtime_state().voice;
  if (v.wake_word_verifying && !v.active && !is_any_dictation_or_ptt_active()) {
    ESP_LOGW("va", "Wake word verification failed (%.*s): %.*s",
             static_cast<int>(code.size()), code.data(),
             static_cast<int>(message.size()), message.data());
    const std::string code_s(code);
    log_audio_profile("VA_WW_VERIFY_ERR", code_s.c_str());
    this->abort_va();
    finish_va_wake_word_rejected_state();
    this->sync_audio_hw(kHwHintNone);
    this->apply_power_policy();
    return;
  }
  if (is_any_dictation_or_ptt_active()) {
    this->abort_va();
    const auto err_out = handle_va_error_state(now_ms);
    if (err_out.sync_camera) {
      ESP_LOGW("va", "Intercom turn error: %.*s - %.*s",
               static_cast<int>(code.size()), code.data(),
               static_cast<int>(message.size()), message.data());
      this->sync_camera_stream();
    }
    this->sync_audio_hw(kHwHintNone);
    this->apply_power_policy();
    ui_bridge().schedule_disp_update();
    return;
  }
  if (this->is_local_mp_announcing() && !cam_call_active() && !cam_listen_active()) {
    auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
    if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdStop, true);
    auto &ann = this->mixers_[static_cast<size_t>(MixerSlot::Announcement)];
    if (ann.stop_fn != nullptr) ann.stop_fn(ann.ctx);
  }
  this->abort_va();
  (void)handle_va_error_state(now_ms);
  this->sync_audio_hw(kHwHintNone);
  this->apply_power_policy();
  ESP_LOGE("va", "Error: %.*s - %.*s",
           static_cast<int>(code.size()), code.data(),
           static_cast<int>(message.size()), message.data());
  this->resume_music_after_va();
  ui_bridge().schedule_disp_update();
  this->arm_va_restore_display_(now_ms);
}

void LatterRuntime::on_va_timer_started(const std::string &id, const std::string &name,
                                        uint32_t total_sec, uint32_t left_sec,
                                        bool is_active) noexcept {
  ESP_LOGI("va_timer", "Timer started via Assist: %s (%lu sec)", name.c_str(),
           static_cast<unsigned long>(total_sec));
  timer_alarm_controller().on_va_timer_started(
      id, name, static_cast<int>(total_sec), static_cast<int>(left_sec), is_active,
      ::esphome::millis());
}

void LatterRuntime::on_va_timer_updated(const std::string &id, const std::string &name,
                                        uint32_t total_sec, uint32_t left_sec,
                                        bool is_active) noexcept {
  ESP_LOGD("va_timer", "Timer updated via Assist: %s (left: %lu sec, active: %d)", name.c_str(),
           static_cast<unsigned long>(left_sec), is_active ? 1 : 0);
  timer_alarm_controller().on_va_timer_updated(
      id, name, static_cast<int>(total_sec), static_cast<int>(left_sec), is_active,
      ::esphome::millis());
}

void LatterRuntime::on_va_timer_cancelled(const std::string &id,
                                          const std::string &name) noexcept {
  ESP_LOGI("va_timer", "Timer cancelled via Assist: %s", name.c_str());
  timer_alarm_controller().on_va_timer_cancelled(id, name, ::esphome::millis());
}

void LatterRuntime::on_va_timer_finished(const std::string &id,
                                         const std::string &name) noexcept {
  ESP_LOGD("va_timer", "Timer finished via Assist (pre-filter): %s", name.c_str());
  timer_alarm_controller().on_va_timer_finished(id, name, ::esphome::millis());
}

void LatterRuntime::on_va_end() noexcept {
  // Never let HA's VOICE_ASSISTANT_RUN_END acknowledgement clobber an active CancelWaitIdle
  // flow (which owns restoring paused music and clearing resume_music_after).
  if (this->va_lifecycle_stage_ == VaLifecycleStage::CancelWaitIdle) {
    return;
  }
  this->va_lifecycle_stage_ = VaLifecycleStage::VaEndWaitStop;
  this->va_lifecycle_stage_ms_ = ::esphome::millis();
  this->step_va_flow_fsm_(this->va_lifecycle_stage_ms_);
}

// ==============================================================================
// Audio, Voice Assistant, Media & Intercom Actions
// ==============================================================================

void LatterRuntime::sync_output_volume(int mode_hint) noexcept {
  if (this->phys_spk_.set_volume_fn == nullptr) return;
  const auto &rs = runtime_state();
  const bool mp_announcing = this->is_local_mp_announcing();
  const bool cam_listen = cam_call_active() || cam_listen_active();
  const bool ic_active = intercom_call_state().is_active();
  const bool media_draining_for_unsolicited_ann =
      !rs.voice.active && mp_announcing && !rs.voice.tts_received && !cam_listen &&
      spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Media)]);
  AudioOutputVolumeInputs in{};
  in.media_volume = this->local_mp_volume();
  in.alert_volume_pct = static_cast<float>(persisted_prefs().alert_volume);
  in.find_my_active = rs.alarms.find_my_active;
  in.alarm_or_timer_ringing = rs.alarms.ringing || rs.timers.ringing;
  in.alert_chime_active = (mode_hint == 2) || rs.alert.chime_active;
  in.voice_output_active =
      (mode_hint == 1) || ic_active ||
      (!cam_listen && !media_draining_for_unsolicited_ann &&
       (rs.voice.tts_received || mp_announcing || this->is_announcement_running()));
  this->phys_spk_.set_volume_fn(this->phys_spk_.ctx, resolve_output_dac_volume(in));
}

void LatterRuntime::sync_audio_hw(int hint_flags) noexcept {
  this->start_sync_audio_hw_(hint_flags, AudioHwCont::None);
}

void LatterRuntime::start_sync_audio_hw_(int hint_flags, AudioHwCont cont) noexcept {
  const uint32_t now_ms = ::esphome::millis();
  const AudioHwSnapshot hw = capture_audio_hw_snapshot();
  const AudioHwDesiredState d = resolve_audio_hw_state(now_ms, hw, hint_flags);
  this->audio_hw_desired_ = d;
  this->audio_hw_flags_ = hint_flags;
  const AudioHwCont prev_cont = this->audio_hw_cont_;
  this->audio_hw_cont_ = merge_audio_hw_cont(this->audio_hw_cont_, cont, AudioHwCont::None);
  if (prev_cont == AudioHwCont::StartChimeClip &&
      this->audio_hw_cont_ != AudioHwCont::StartChimeClip &&
      this->sound_stage_ == SoundStage::Idle) {
    runtime_state().alert.chime_active = false;
  }
  if (cont == AudioHwCont::None &&
      (this->audio_hw_stage_ == AudioHwStage::WaitSpeakerStart ||
       this->audio_hw_stage_ == AudioHwStage::WaitPaBiasSettle ||
       this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicReady ||
       this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicRunning) &&
      d.speaker_path_on) {
    return;
  }
  this->audio_hw_stage_ = AudioHwStage::Idle;

  const int8_t want_duck = d.media_ducked ? 1 : 0;
  if (this->last_ducked_ != want_duck ||
      (!d.media_ducked && (hint_flags & kHwHintSlowUnduck) != 0)) {
    this->last_ducked_ = want_duck;
    auto &mm = this->mixers_[static_cast<size_t>(MixerSlot::Media)];
    if (mm.duck_fn != nullptr) {
      if (d.media_ducked) {
        mm.duck_fn(mm.ctx, 50U, (d.duck_duration_ms <= 50U) ? 50U : 100U);
      } else {
        mm.duck_fn(mm.ctx, 0U, (d.duck_duration_ms >= 1000U) ? 1000U : 200U);
      }
    }
  }

  if (this->mic_resampled_.set_mute_fn != nullptr) {
    this->mic_resampled_.set_mute_fn(this->mic_resampled_.ctx, d.mic_muted);
  }
  if (!d.mww_should_run && this->is_mww_running()) {
    this->stop_mww();
    ESP_LOGD("mww", "Wake word detection PAUSED (mode='%s', usb=%d)",
             pref_wake_word_mode_cstr(), runtime_state().hw_usb_connected ? 1 : 0);
  }
  if (d.dac_muted) {
    hal::hal_audio_codec().set_dac_mute(true);
  }
  if (!d.speaker_path_on && this->spk_en_.turn_off_fn != nullptr) {
    this->spk_en_.turn_off_fn(this->spk_en_.ctx);
  }
  hal::hal_audio_codec().set_standby(d.codecs_standby);

  if (!audio_codec_wake_retry_pending() && d.speaker_path_on) {
    const bool spk_run =
        this->phys_spk_.is_running_fn != nullptr && this->phys_spk_.is_running_fn(this->phys_spk_.ctx);
    if (!spk_run) {
      if (this->spk_en_.turn_off_fn != nullptr) this->spk_en_.turn_off_fn(this->spk_en_.ctx);
      if (this->phys_spk_.start_with_info_fn != nullptr) {
        this->phys_spk_.start_with_info_fn(
            this->phys_spk_.ctx, static_cast<uint8_t>(LATTER_AUDIO_OUT_BITS),
            static_cast<uint8_t>(LATTER_AUDIO_OUT_CH),
            static_cast<uint32_t>(LATTER_AUDIO_OUT_RATE));
      }
      this->audio_hw_stage_ = AudioHwStage::WaitSpeakerStart;
      this->audio_hw_stage_ms_ = now_ms;
      return;
    }
    if (this->spk_en_.turn_on_fn != nullptr) this->spk_en_.turn_on_fn(this->spk_en_.ctx);
    if (!d.dac_muted) {
      this->sync_output_volume(d.volume_mode_hint);
      hal::hal_audio_codec().set_dac_mute(false);
    }
  }
  this->finish_audio_hw_mww_stage_(now_ms);
}

void LatterRuntime::finish_audio_hw_mww_stage_(uint32_t now_ms) noexcept {
  if (this->audio_hw_desired_.mww_should_run &&
      this->mww_start_guard_.can_start(this->is_mww_running(), now_ms)) {
    if (audio_codecs_just_woke()) {
      audio_codecs_just_woke() = false;
      this->audio_hw_stage_ = AudioHwStage::WaitMwwAdcSettle;
      this->audio_hw_stage_ms_ = now_ms;
      return;
    }
    this->apply_wake_word_sensitivities();
    if (this->mww_start_guard_.can_start(this->is_mww_running(), now_ms) &&
        should_wake_word_run(now_ms, capture_audio_hw_snapshot())) {
      if (this->mww_.start_fn != nullptr) {
        this->mww_.start_fn(this->mww_.ctx);
        this->mww_start_guard_.note_started(now_ms);
      }
      this->audio_hw_stage_ = AudioHwStage::WaitMicRunning;
      this->audio_hw_stage_ms_ = now_ms;
      return;
    }
  }
  this->audio_hw_stage_ = AudioHwStage::Idle;
  const AudioHwCont c = this->audio_hw_cont_;
  this->audio_hw_cont_ = AudioHwCont::None;
  this->run_audio_hw_cont_(c);
}

void LatterRuntime::run_audio_hw_cont_(AudioHwCont cont) noexcept {
  const uint32_t now_ms = ::esphome::millis();
  switch (cont) {
    case AudioHwCont::None:
      break;
    case AudioHwCont::StartVaNow:
    case AudioHwCont::StartDictationVa:
      if (this->va_.start_fn != nullptr) this->va_.start_fn(this->va_.ctx, nullptr);
      break;
    case AudioHwCont::StartVaWakeWord:
      if (this->va_.start_fn != nullptr) {
        this->va_.start_fn(this->va_.ctx, &runtime_state().voice.last_detected_wake_word);
      }
      break;
    case AudioHwCont::FinishBeginVaTts:
      ui_bridge().schedule_disp_update();
      break;
    case AudioHwCont::FinishLocalPlay: {
      const auto &rs = runtime_state();
      if (rs.nav.display_power_state == 0) {
        const std::string &art_u = media_state().art_url;
        if (rs.nav.gui_page == PageId::MUSIC &&
            (!media_state().is_local || this->local_album_art_w() == 0) &&
            !art_u.empty() && art_u != rs.music.loaded_art_url) {
          this->fetch_remote_art_debounced();
        }
        display_lifecycle().note_activity(now_ms);
        this->schedule_throttled_disp_update();
      }
      break;
    }
    case AudioHwCont::FinishAnnouncement:
      this->schedule_throttled_disp_update();
      if (!runtime_state().voice.active && !cam_call_active() && !cam_listen_active()) {
        this->va_drain_stage_ = VaDrainStage::WaitAnnounceStart;
        this->va_drain_stage_ms_ = now_ms;
      }
      break;
    case AudioHwCont::StartAlarmClip: {
      const auto &rs = runtime_state();
      if (!(rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active)) {
        this->sound_stage_ = SoundStage::Idle;
        break;
      }
      auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
      const bool sp_playing = sp.state_fn != nullptr && sp.state_fn(sp.ctx) == kMpPlaying;
      if (!sp_playing && sp.play_media_fn != nullptr) {
        std::string url = rs.alarms.find_my_active
                              ? "audio-file://sound_find_my"
                              : (rs.alarms.ringing ? "audio-file://sound_alarm"
                                                   : "audio-file://sound_timer");
        sp.play_media_fn(sp.ctx, url);
      }
      this->sound_stage_ = SoundStage::AlarmWaitPlayStart;
      this->sound_stage_ms_ = now_ms;
      break;
    }
    case AudioHwCont::StartChimeClip: {
      if (this->pending_chime_ == AlertChimeId::Intercom &&
          !intercom_call_state().is_ringing_in()) {
        this->stop_alert_chime();
        break;
      }
      auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
      const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
      log_chime_prof_("CHIME_START", static_cast<int>(this->pending_chime_),
                      static_cast<int>(this->audio_hw_stage_), static_cast<int>(this->sound_stage_),
                      0U, sp_st, this->mixers_[static_cast<size_t>(MixerSlot::Sound)],
                      this->phys_spk_, this->is_speaker_enabled() ? 1 : 0);
      if (sp.play_media_fn != nullptr) {
        std::string url = "audio-file://sound_notify";
        if (this->pending_chime_ == AlertChimeId::Doorbell) {
          url = "audio-file://sound_doorbell";
        } else if (this->pending_chime_ == AlertChimeId::Intercom) {
          url = "audio-file://sound_intercom";
        } else if (this->pending_chime_ == AlertChimeId::NotifyUrgent) {
          url = "audio-file://sound_notify_urgent";
        }
        sp.play_media_fn(sp.ctx, url);
      }
      this->sound_stage_ = SoundStage::ChimeWaitPlayStart;
      this->sound_stage_ms_ = now_ms;
      break;
    }
    case AudioHwCont::StartGameSfxClip: {
#if LATTER_HAS_GAMES
      auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
      if (sp.play_media_fn != nullptr) {
        const int n = (this->pending_sfx_id_ >= 1 && this->pending_sfx_id_ <= 10)
                          ? this->pending_sfx_id_
                          : 1;
        sp.play_media_fn(sp.ctx, "audio-file://sound_sfx_" + std::to_string(n));
      }
      if (!ui_bridge().active_app_needs_audio_path()) {
        audio_arbitrator().arm_media_idle_debounce(now_ms);
      }
#endif
      break;
    }
    case AudioHwCont::ResumeMusicAfterDrain:
      this->resume_music_after_va();
      this->arm_va_restore_display_(now_ms);
      break;
    case AudioHwCont::StartIntercomMic: {
      const auto &ic = intercom_call_state();
      const IntercomDuplexMode mode = parse_intercom_duplex_mode(ic.duplex);
      if (ic.is_active() && !ic.ws_url.empty() &&
          mode != IntercomDuplexMode::Listen && mode != IntercomDuplexMode::Idle) {
        this->audio_hw_stage_ = AudioHwStage::WaitIntercomMicReady;
        this->audio_hw_stage_ms_ = now_ms;
      }
      break;
    }
  }
}

void LatterRuntime::apply_wake_word_sensitivities() noexcept {
  if (this->mww_.apply_cutoffs_fn == nullptr) return;
  const bool verified =
      this->va_.is_ww_audio_active_fn != nullptr && this->va_.is_ww_audio_active_fn(this->va_.ctx);
  const auto c = resolve_wake_word_cutoffs(verified);
  this->mww_.apply_cutoffs_fn(this->mww_.ctx, c.okay_nabu, c.hey_jarvis, c.hey_mycroft);
}

void LatterRuntime::stop_mww() noexcept {
  const bool was_pending = this->mww_start_guard_.pending;
  this->mww_start_guard_.clear();
  if ((this->is_mww_running() || was_pending) && this->mww_.stop_fn != nullptr) {
    this->mww_.stop_fn(this->mww_.ctx);
  }
  if (audio_session().phase() == AudioSessionPhase::WakeWordArmed) {
    audio_session().note_va_phase(AudioSessionPhase::Idle);
  }
}

void LatterRuntime::cycle_primary_wake_word() noexcept {
  if (this->va_.cycle_primary_ww_fn != nullptr) {
    this->va_.cycle_primary_ww_fn(this->va_.ctx, this->mww_.ctx);
  }
}

void LatterRuntime::cancel_va_subflows_() noexcept {
  this->va_drain_stage_ = VaDrainStage::Idle;
  this->va_pause_stage_ = VaPauseStage::Idle;
  this->va_lifecycle_stage_ = VaLifecycleStage::Idle;
  this->resume_music_wait_drain_ = false;
  this->va_restore_stage_ = VaRestoreStage::Idle;
  this->ann_pre_boost_mute_ = false;
  this->va_pause_cont_ = AudioHwCont::None;
  this->listening_after_pause_pending_ = false;
  this->resume_music_active_ = false;
  if (this->audio_hw_cont_ == AudioHwCont::StartChimeClip &&
      this->sound_stage_ == SoundStage::Idle) {
    runtime_state().alert.chime_active = false;
  }
  this->audio_hw_cont_ = AudioHwCont::None;
}

void LatterRuntime::begin_pause_music_then_(AudioHwCont next_cont, uint32_t now_ms) noexcept {
  this->va_pause_cont_ = next_cont;
  if (!prepare_pause_all_music_for_va(this->is_local_mp_playing(), now_ms)) {
    this->va_pause_cont_ = AudioHwCont::None;
    if (this->listening_after_pause_pending_) {
      this->finish_va_listening_after_pause_();
    } else if (next_cont != AudioHwCont::None) {
      this->start_sync_audio_hw_(kHwHintCaptureMute, next_cont);
    }
    return;
  }
  this->pause_local_mp();
  auto &mm = this->mixers_[static_cast<size_t>(MixerSlot::Media)];
  if (mm.stop_fn != nullptr) mm.stop_fn(mm.ctx);
  this->sync_audio_hw(kHwHintCaptureMute);
  emit_media_command("pause");
  if (spk_running_unplayed_(mm)) {
    this->va_pause_stage_ = VaPauseStage::PauseWaitMixer;
    this->va_pause_stage_ms_ = now_ms;
  } else if (!media_state().is_local && media_state().state == "playing") {
    this->va_pause_stage_ = VaPauseStage::PauseWaitRemoteEcho;
    this->va_pause_stage_ms_ = now_ms;
  } else {
    this->va_pause_cont_ = AudioHwCont::None;
    if (this->listening_after_pause_pending_) {
      this->finish_va_listening_after_pause_();
    } else if (next_cont != AudioHwCont::None) {
      this->start_sync_audio_hw_(kHwHintCaptureMute, next_cont);
    }
  }
}

void LatterRuntime::begin_va_tts_response_() noexcept {
  ui_bridge().trim_psram_for_va_session();
  if (begin_va_tts_response_state(::esphome::millis(), this->panel_is_on())) {
    this->va_restore_pending_ = false;
    this->wake_to_active();
  }
  this->start_sync_audio_hw_(kHwHintForceSpeaker | kHwHintVoiceVol, AudioHwCont::FinishBeginVaTts);
}

void LatterRuntime::start_va_tts_drain_() noexcept {
  this->va_drain_stage_ = VaDrainStage::WaitNotAnnouncing;
  this->va_drain_stage_ms_ = ::esphome::millis();
}

void LatterRuntime::arm_va_restore_display_(uint32_t now_ms) noexcept {
  this->va_restore_pending_ = true;
  if (this->va_restore_stage_ == VaRestoreStage::Idle) {
    this->va_restore_stage_ =
        this->resume_music_active_ ? VaRestoreStage::WaitResume : VaRestoreStage::Delay;
    this->va_restore_stage_ms_ = now_ms;
  }
}

void LatterRuntime::start_va() noexcept {
  const auto &v = runtime_state().voice;
  if (v.active || !v.status_text.empty() || this->is_va_running()) return;
  if (!this->va_has_api_connection()) {
    ESP_LOGW("va", "Assist pipeline not connected to Home Assistant yet; ignoring VA start");
    return;
  }
  this->cancel_va_subflows_();
  const uint32_t now_ms = ::esphome::millis();
  const bool wake = begin_va_session_state(now_ms, this->panel_is_on(), true);
  this->apply_power_policy();
  this->va_restore_pending_ = false;
  if (wake) this->wake_to_active();
  if (should_pause_music_for_va(this->is_local_mp_playing())) {
    this->begin_pause_music_then_(AudioHwCont::StartVaNow, now_ms);
  } else {
    this->start_sync_audio_hw_(kHwHintCaptureMute, AudioHwCont::StartVaNow);
  }
}

void LatterRuntime::toggle_va() noexcept {
  const auto &v = runtime_state().voice;
  if (v.active || !v.status_text.empty() || this->is_va_running()) {
    this->cancel_va();
  } else {
    this->start_va();
  }
}

void LatterRuntime::cancel_va() noexcept {
  this->cancel_va_subflows_();
  this->abort_va();
  cancel_va_session_state(false);
  ui_bridge().schedule_disp_update();
  this->sync_audio_hw(kHwHintForceMute);
  if (this->is_local_mp_announcing() || this->is_local_mp_playing()) {
    auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
    if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdStop, true);
  }
  auto &ann = this->mixers_[static_cast<size_t>(MixerSlot::Announcement)];
  if (ann.stop_fn != nullptr) ann.stop_fn(ann.ctx);
  if (this->va_.stop_fn != nullptr) this->va_.stop_fn(this->va_.ctx);
  this->va_lifecycle_stage_ = VaLifecycleStage::CancelWaitIdle;
  this->va_lifecycle_stage_ms_ = ::esphome::millis();
}

void LatterRuntime::abort_va() noexcept {
  if (this->va_.abort_fn != nullptr) this->va_.abort_fn(this->va_.ctx);
}

void LatterRuntime::preempt_va_for_alert() noexcept {
  this->cancel_va_subflows_();
  this->va_restore_pending_ = false;
  audio_arbitrator().clear_dma_drain_mute();
  if (preempt_va_for_alert_state(::esphome::millis(), this->is_va_running())) {
    this->abort_va();
  }
  if (this->is_local_mp_announcing()) {
    auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
    if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdStop, true);
  }
  auto &ann = this->mixers_[static_cast<size_t>(MixerSlot::Announcement)];
  if (ann.stop_fn != nullptr) ann.stop_fn(ann.ctx);
  this->sync_audio_hw(kHwHintNone);
}

void LatterRuntime::play_alarm_sound() noexcept {
  this->preempt_va_for_alert();
  this->sound_stage_ = SoundStage::Idle;
  runtime_state().alert.chime_active = false;
  audio_arbitrator().clear_dma_drain_mute();
  const auto &rs = runtime_state();
  const uint32_t now_ms = ::esphome::millis();
  if (this->is_local_mp_playing() &&
      (rs.alarms.find_my_active ||
       needs_pre_boost_dma_drain_mute(
           this->local_mp_volume(), static_cast<float>(persisted_prefs().alert_volume), true))) {
    audio_arbitrator().arm_dma_drain_mute(now_ms);
    this->sync_audio_hw(kHwHintForceSpeaker);
    this->sound_stage_ = SoundStage::AlarmPreBoostMute;
    this->sound_stage_ms_ = now_ms;
    return;
  }
  this->start_sync_audio_hw_(kHwHintForceSpeaker, AudioHwCont::StartAlarmClip);
}

void LatterRuntime::stop_alarm_sound() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  const bool mp_playing = this->is_local_mp_playing();
  if (mp_playing) {
    audio_arbitrator().arm_dma_drain_mute(now_ms);
    this->sync_audio_hw(kHwHintNone);
  }
  auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
  if (sp.command_fn != nullptr) sp.command_fn(sp.ctx, kMpCmdStop, false);
  runtime_state().alert.chime_active = false;
  this->sound_stage_ = SoundStage::Idle;
  if (this->audio_hw_cont_ == AudioHwCont::StartAlarmClip ||
      this->audio_hw_cont_ == AudioHwCont::StartChimeClip) {
    this->audio_hw_cont_ = AudioHwCont::None;
  }
  finish_alarm_sound_state(mp_playing);
  if (mp_playing) {
    this->sound_stage_ = SoundStage::StopAlarmWaitMixer;
    this->sound_stage_ms_ = now_ms;
    return;
  }
  audio_arbitrator().clear_dma_drain_mute();
  const auto &v = runtime_state().voice;
  if (v.resume_music_after && !v.active && !v.tts_received) {
    this->resume_music_after_va();
  } else {
    this->sync_audio_hw(kHwHintNone);
  }
}

void LatterRuntime::play_alert_chime(AlertChimeId chime_id) noexcept {
  const auto &rs = runtime_state();
  if (chime_id == AlertChimeId::None || rs.alarms.ringing || rs.timers.ringing ||
      rs.alarms.find_my_active) {
    return;
  }
  const auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
  const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
  log_chime_prof_("CHIME_REQ", static_cast<int>(chime_id), static_cast<int>(this->audio_hw_stage_),
                  static_cast<int>(this->sound_stage_), 0U, sp_st,
                  this->mixers_[static_cast<size_t>(MixerSlot::Sound)], this->phys_spk_,
                  this->is_mww_running() ? 1 : 0);
  this->pending_chime_ = chime_id;
  runtime_state().alert.chime_active = true;
  audio_arbitrator().clear_dma_drain_mute();
  audio_arbitrator().cancel_media_idle_debounce();
  const uint32_t now_ms = ::esphome::millis();
  if (this->is_local_mp_playing() &&
      needs_pre_boost_dma_drain_mute(
          this->local_mp_volume(), static_cast<float>(persisted_prefs().alert_volume), true)) {
    audio_arbitrator().arm_dma_drain_mute(now_ms);
    this->sync_audio_hw(kHwHintForceSpeaker | kHwHintAlertChimeVol);
    this->sound_stage_ = SoundStage::ChimePreBoostMute;
    this->sound_stage_ms_ = now_ms;
    return;
  }
  this->start_sync_audio_hw_(kHwHintForceSpeaker | kHwHintAlertChimeVol,
                             AudioHwCont::StartChimeClip);
}

void LatterRuntime::stop_alert_chime() noexcept {
  const bool in_chime_stage =
      (this->sound_stage_ == SoundStage::ChimePreBoostMute) ||
      (this->sound_stage_ == SoundStage::ChimeWaitPlayStart) ||
      (this->sound_stage_ == SoundStage::ChimeWaitClipEnd) ||
      (this->sound_stage_ == SoundStage::ChimeIntercomGap) ||
      (this->sound_stage_ == SoundStage::ChimeWaitMixerDrain) ||
      (this->sound_stage_ == SoundStage::ChimeTailDrain);
  const bool pending_chime_cont = (this->audio_hw_cont_ == AudioHwCont::StartChimeClip);
  if (!in_chime_stage && !pending_chime_cont && !runtime_state().alert.chime_active) {
    return;
  }
  const uint32_t now_ms = ::esphome::millis();
  auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
  const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
  log_chime_prof_("CHIME_STOP", static_cast<int>(this->pending_chime_),
                  static_cast<int>(this->audio_hw_stage_), static_cast<int>(this->sound_stage_),
                  monotonic_elapsed_ms(now_ms, this->sound_stage_ms_), sp_st,
                  this->mixers_[static_cast<size_t>(MixerSlot::Sound)], this->phys_spk_,
                  pending_chime_cont ? 1 : 0);
  if (sp.command_fn != nullptr) sp.command_fn(sp.ctx, kMpCmdStop, false);
  if (in_chime_stage) this->sound_stage_ = SoundStage::Idle;
  if (pending_chime_cont) this->audio_hw_cont_ = AudioHwCont::None;
  this->pending_chime_ = AlertChimeId::None;
  runtime_state().alert.chime_active = false;
  if (this->sound_stage_ == SoundStage::Idle) {
    audio_arbitrator().clear_dma_drain_mute();
  }
  this->sync_audio_hw(kHwHintNone);
  if (!intercom_call_state().is_active() && !ui_bridge().active_app_needs_audio_path()) {
    audio_arbitrator().arm_media_idle_debounce(now_ms);
  }
}

void LatterRuntime::play_game_sfx(int sfx_id) noexcept {
  const auto &rs = runtime_state();
  if (rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active || rs.alert.chime_active) {
    return;
  }
  this->pending_sfx_id_ = sfx_id;
  audio_arbitrator().cancel_media_idle_debounce();
  const bool spk_run =
      this->phys_spk_.is_running_fn != nullptr && this->phys_spk_.is_running_fn(this->phys_spk_.ctx);
  if (!spk_run || !this->is_speaker_enabled()) {
    this->start_sync_audio_hw_(kHwHintForceSpeaker, AudioHwCont::StartGameSfxClip);
    return;
  }
  this->run_audio_hw_cont_(AudioHwCont::StartGameSfxClip);
}

void LatterRuntime::resume_music_after_va() noexcept {
  const uint32_t now_ms = ::esphome::millis();
  const auto branch = prepare_resume_music_after_va(this->is_local_mp_playing(), now_ms);
  this->resume_music_active_ = false;
  switch (branch) {
    case ResumeMusicBranch::RingingAbort:
      return;
    case ResumeMusicBranch::ResumeRemote:
      this->apply_power_policy();
      this->sync_audio_hw(kHwHintNone);
      return;
    case ResumeMusicBranch::ResumeLocal:
      if (runtime_state().voice.was_cancelled) {
        runtime_state().voice.was_cancelled = false;
        this->resume_music_active_ = true;
        this->resume_music_wait_drain_ = true;
        this->resume_music_wait_ms_ = now_ms;
        return;
      }
      emit_media_command("play");
      this->sync_audio_hw(kHwHintForceSpeaker);
      return;
    case ResumeMusicBranch::RestoreActiveLocal:
      this->apply_power_policy();
      this->sync_audio_hw(kHwHintSlowUnduck);
      return;
    case ResumeMusicBranch::IdleMute:
      this->apply_power_policy();
      this->sync_audio_hw(kHwHintNone);
      return;
    case ResumeMusicBranch::IdleNoMute:
      this->apply_power_policy();
      return;
  }
}

void LatterRuntime::media_idle_finish() noexcept {
  if (can_finish_media_idle(capture_audio_hw_snapshot())) {
    apply_media_idle_finish_state(::esphome::millis());
  }
}

void LatterRuntime::set_local_volume(float vol_0_to_1, bool update_player, bool un_duck) noexcept {
  auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
  if (mp.set_volume_fn != nullptr) mp.set_volume_fn(mp.ctx, vol_0_to_1, update_player);
  this->sync_output_volume(0);
  if (un_duck) {
    this->sync_audio_hw(kHwHintNone);
  }
}

void LatterRuntime::set_local_speaker_vol_pct(int pct) noexcept {
  const float target_v = static_cast<float>(std::clamp(pct, 0, 100)) * 0.01f;
  this->set_local_volume(target_v, /*update_player=*/true, /*un_duck=*/false);
  const auto &rs_v = runtime_state();
  if (rs_v.nav.display_power_state == 0) {
    if (rs_v.nav.quick_actions_open) {
      ui_bridge().schedule_quick_actions_vol_band(::esphome::millis(), false);
    } else if (rs_v.nav.gui_page == PageId::MUSIC && rs_v.music.takeover == MusicTakeover::VOLUME) {
      ui_bridge().schedule_music_vol_band(false);
    } else {
      ui_bridge().schedule_disp_update();
    }
  }
}

void LatterRuntime::pause_local_mp() noexcept {
  auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
  if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdPause, false);
}

void LatterRuntime::stop_local_mp() noexcept {
  auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
  if (mp.command_fn != nullptr) mp.command_fn(mp.ctx, kMpCmdStop, false);
}

void LatterRuntime::clear_local_track_meta() noexcept {
  auto &m = runtime_state().music;
  m.last_sendspin_title.clear();
  m.last_sendspin_artist.clear();
  m.last_sendspin_album.clear();
  for (size_t i = 0; i < static_cast<size_t>(TrackMetaSlot::COUNT); ++i) {
    if (this->track_meta_[i].publish_fn != nullptr) {
      this->track_meta_[i].publish_fn(this->track_meta_[i].ctx, "");
    }
  }
}

void LatterRuntime::toggle_ha_music(uint32_t now_ms) noexcept {
  const auto hw_act = media_toggle_playback(this->is_local_mp_playing(), now_ms);
  if (hw_act == LocalMediaHwAction::PauseLocalPlayer) {
    this->pause_local_mp();
  } else if (hw_act == LocalMediaHwAction::StopLocalMww && this->is_mww_running()) {
    this->stop_mww();
  }
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::clear_ha_music_queue(uint32_t now_ms) noexcept {
  const bool stop_loc = media_clear_queue(now_ms);
  this->clear_local_track_meta();
  if (stop_loc) this->stop_local_mp();
  ui_bridge().release_remote_album_art();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::step_music_local_volume_pct(int vol_pct) noexcept {
  if (vol_pct < 0) return;
  const float new_vol = static_cast<float>(std::clamp(vol_pct, 0, 100)) * 0.01f;
  this->set_local_volume(new_vol, /*update_player=*/true, /*un_duck=*/true);
}

void LatterRuntime::play_music_slot(int slot_1based, uint32_t now_ms) noexcept {
  if (media_play_slot(slot_1based, now_ms) && this->is_mww_running()) {
    this->stop_mww();
  }
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::speaker_activate_target(bool transfer_queue, uint32_t now_ms) noexcept {
  auto &m_spk = runtime_state().music;
  const std::string &cur_spk =
      !m_spk.active_speaker_entity.empty() ? m_spk.active_speaker_entity : media_state().active_speaker;
  const bool spk_changed =
      !m_spk.target_speaker_id.empty() && (m_spk.target_speaker_id != cur_spk);
  if (speaker_activate_selected(transfer_queue, this->is_local_mp_playing(),
                                this->is_local_mp_paused(), now_ms)) {
    this->sync_audio_hw(kHwHintForceMute);
  }
  if (spk_changed) {
    this->stop_remote_art_fetch();
    if (!transfer_queue) {
      ui_bridge().release_remote_album_art();
      m_spk.loaded_art_url.clear();
    }
  } else {
    this->fetch_remote_art_debounced();
  }
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::speaker_join_target(uint32_t now_ms) noexcept {
  if (::latter_core::speaker_join_target(now_ms) && this->is_mww_running()) {
    this->stop_mww();
  }
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::speaker_unjoin_target(uint32_t now_ms) noexcept {
  ::latter_core::speaker_unjoin_target(this->friendly_name_, now_ms);
  ui_bridge().release_remote_album_art();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::stop_doorbell_audio() noexcept {
  if (this->audio_hw_cont_ == AudioHwCont::StartIntercomMic) {
    this->audio_hw_cont_ = AudioHwCont::None;
  }
  if (this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicReady ||
      this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicRunning) {
    this->audio_hw_stage_ = AudioHwStage::Idle;
  }
  intercom_audio_client().stop();
  auto &ic_mix = this->mixers_[static_cast<size_t>(MixerSlot::Intercom)];
  if (ic_mix.stop_fn != nullptr) ic_mix.stop_fn(ic_mix.ctx);
  if (this->intercom_mic_owned_) {
    this->intercom_mic_owned_ = false;
    if (!this->is_mww_running() && !this->is_va_running() && this->mic_resampled_.stop_fn != nullptr) {
      this->mic_resampled_.stop_fn(this->mic_resampled_.ctx);
    }
  }
  if (this->intercom_paused_music_) {
    this->intercom_paused_music_ = false;
    const auto &rs = runtime_state();
    if (!rs.nav.is_hibernating && !rs.nav.ota_in_progress && !rs.nav.is_restarting &&
        !this->is_local_mp_playing()) {
      auto &mp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Local)];
      if (mp.command_fn != nullptr) {
        mp.command_fn(mp.ctx, kMpCmdPlay, false);
      }
    }
  }
}

void LatterRuntime::stop_doorbell_audio_blocking_(uint32_t wait_ms) noexcept {
  this->stop_doorbell_audio();
  intercom_audio_client().stop_and_wait(wait_ms);
}

void LatterRuntime::intercom_call_device(std::string_view target_slug, uint32_t now_ms) noexcept {
  const bool aec_ok = LatterIntercomClient::aec_runtime_available();
  intercom_session().call_device(target_slug, now_ms, aec_ok);
  this->apply_power_policy();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::intercom_call_area(std::string_view area_id, uint32_t now_ms) noexcept {
  const bool aec_ok = LatterIntercomClient::aec_runtime_available();
  intercom_session().call_area(area_id, now_ms, aec_ok);
  this->apply_power_policy();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::intercom_call_doorbell(bool listen_only, uint32_t now_ms) noexcept {
  if (listen_only) {
    intercom_session().start_listen(now_ms);
  } else {
    intercom_session().start_call(now_ms, LatterIntercomClient::aec_runtime_available());
  }
  this->sync_camera_stream();
  this->apply_power_policy();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::intercom_answer_call(uint32_t now_ms) noexcept {
  this->stop_alert_chime();
  intercom_session().answer_call(now_ms, LatterIntercomClient::aec_runtime_available());
  this->apply_power_policy();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::intercom_decline_call(uint32_t now_ms) noexcept {
  this->stop_alert_chime();
  intercom_session().decline_call(now_ms);
  this->sync_intercom_call_audio(now_ms);
  this->apply_power_policy();
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::intercom_hangup_call(uint32_t now_ms) noexcept {
  this->stop_alert_chime();
  intercom_session().stop_call_with_hw(now_ms);
}

void LatterRuntime::intercom_toggle_mute(uint32_t now_ms) noexcept {
  intercom_session().toggle_mute(now_ms);
  const auto &ic = intercom_call_state();
  intercom_audio_client().update_controls(
      parse_intercom_duplex_mode(ic.duplex), ic.muted, ic.talking);
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::intercom_set_ptt(bool talking, uint32_t now_ms) noexcept {
  intercom_session().set_ptt(talking, now_ms);
  const auto &ic = intercom_call_state();
  intercom_audio_client().update_controls(
      parse_intercom_duplex_mode(ic.duplex), ic.muted, ic.talking);
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::intercom_quick_reply(std::string_view message, uint32_t now_ms) noexcept {
  intercom_session().send_quick_reply(message, now_ms);
  ui_bridge().schedule_disp_update();
}

void LatterRuntime::sync_intercom_call_audio(uint32_t /*now_ms*/) noexcept {
  const auto &ic = intercom_call_state();
  if (!ic.is_active() || ic.ws_url.empty()) {
    const bool mic_starting =
        this->audio_hw_cont_ == AudioHwCont::StartIntercomMic ||
        this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicReady ||
        this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicRunning;
    if (intercom_audio_client().is_running() || this->intercom_mic_owned_ || mic_starting) {
      this->stop_doorbell_audio();
      this->sync_audio_hw(kHwHintNone);
      this->apply_power_policy();
    }
    return;
  }

  // Active call: silence any lingering intercom ring, stop MWW, abort any VA turn, pause local music cleanly
  if (this->pending_chime_ == AlertChimeId::Intercom) this->stop_alert_chime();
  if (this->is_mww_running()) this->stop_mww();
  if (this->is_va_running()) {
    this->abort_va();
    cancel_va_session_state(true);
  }
  if (this->is_local_mp_playing()) {
    this->pause_local_mp();
    this->intercom_paused_music_ = true;
  }

  auto &ic_mix = this->mixers_[static_cast<size_t>(MixerSlot::Intercom)];
  if (ic_mix.start_with_info_fn != nullptr) {
    ic_mix.start_with_info_fn(ic_mix.ctx, static_cast<uint8_t>(LATTER_AUDIO_OUT_BITS),
                              static_cast<uint8_t>(LATTER_AUDIO_OUT_CH),
                              static_cast<uint32_t>(LATTER_AUDIO_OUT_RATE));
  }
  const IntercomDuplexMode mode = parse_intercom_duplex_mode(ic.duplex);
  if (mode != IntercomDuplexMode::Listen && mode != IntercomDuplexMode::Idle) {
    const bool mic_run = this->mic_resampled_.is_running_fn != nullptr &&
                         this->mic_resampled_.is_running_fn(this->mic_resampled_.ctx);
    if (this->intercom_mic_owned_ && mic_run && !this->is_mww_running() && !this->is_va_running()) {
      this->sync_audio_hw(kHwHintForceSpeaker | kHwHintVoiceVol);
    } else {
      // Wait for async MWW/VA teardown and ES7210 settle via AudioHwFSM before starting mic
      this->start_sync_audio_hw_(kHwHintForceSpeaker | kHwHintVoiceVol, AudioHwCont::StartIntercomMic);
    }
  } else {
    if (this->audio_hw_cont_ == AudioHwCont::StartIntercomMic) {
      this->audio_hw_cont_ = AudioHwCont::None;
    }
    if (this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicReady ||
        this->audio_hw_stage_ == AudioHwStage::WaitIntercomMicRunning) {
      this->audio_hw_stage_ = AudioHwStage::Idle;
    }
    if (this->intercom_mic_owned_) {
      this->intercom_mic_owned_ = false;
      if (!this->is_mww_running() && !this->is_va_running() &&
          this->mic_resampled_.stop_fn != nullptr) {
        this->mic_resampled_.stop_fn(this->mic_resampled_.ctx);
      }
    }
    this->sync_audio_hw(kHwHintForceSpeaker | kHwHintVoiceVol);
  }
  intercom_audio_client().start(ic.ws_url, mode, ic.muted, ic.talking);
  this->apply_power_policy();
}

void LatterRuntime::start_dictation(DictationTarget target) noexcept {
  const bool ready = this->va_has_api_connection() && !this->is_va_running();
  if (!begin_dictation_session_state(target, ready, ::esphome::millis())) {
    ui_bridge().schedule_disp_update();
    return;
  }
  this->apply_power_policy();
  this->start_sync_audio_hw_(kHwHintCaptureMute, AudioHwCont::StartDictationVa);
}

// ==============================================================================
// Non-Blocking FSM Steppers & Periodic Ticks
// ==============================================================================

void LatterRuntime::step_audio_hw_fsm_(uint32_t now_ms) noexcept {
  switch (this->audio_hw_stage_) {
    case AudioHwStage::Idle:
      return;
    case AudioHwStage::WaitSpeakerStart: {
      const bool spk_run =
          this->phys_spk_.is_running_fn != nullptr &&
          this->phys_spk_.is_running_fn(this->phys_spk_.ctx);
      if (spk_run || (monotonic_elapsed_ms(now_ms, this->audio_hw_stage_ms_) >= 200U)) {
        this->audio_hw_stage_ = AudioHwStage::WaitPaBiasSettle;
        this->audio_hw_stage_ms_ = now_ms;
      }
      return;
    }
    case AudioHwStage::WaitPaBiasSettle:
      if (monotonic_elapsed_ms(now_ms, this->audio_hw_stage_ms_) < 30U) return;
      this->audio_hw_desired_ =
          resolve_audio_hw_state(now_ms, capture_audio_hw_snapshot(), this->audio_hw_flags_);
      if (!audio_codec_wake_retry_pending() && this->audio_hw_desired_.speaker_path_on) {
        if (this->spk_en_.turn_on_fn != nullptr) this->spk_en_.turn_on_fn(this->spk_en_.ctx);
        if (!this->audio_hw_desired_.dac_muted) {
          this->sync_output_volume(this->audio_hw_desired_.volume_mode_hint);
          hal::hal_audio_codec().set_dac_mute(false);
        }
      }
      this->finish_audio_hw_mww_stage_(now_ms);
      return;
    case AudioHwStage::WaitMwwAdcSettle:
      if (monotonic_elapsed_ms(now_ms, this->audio_hw_stage_ms_) < 25U) return;
      this->apply_wake_word_sensitivities();
      if (this->mww_start_guard_.can_start(this->is_mww_running(), now_ms) &&
          should_wake_word_run(now_ms, capture_audio_hw_snapshot())) {
        if (this->mww_.start_fn != nullptr) {
          this->mww_.start_fn(this->mww_.ctx);
          this->mww_start_guard_.note_started(now_ms);
        }
        this->audio_hw_stage_ = AudioHwStage::WaitMicRunning;
        this->audio_hw_stage_ms_ = now_ms;
        return;
      }
      this->audio_hw_stage_ = AudioHwStage::Idle;
      {
        const AudioHwCont c = this->audio_hw_cont_;
        this->audio_hw_cont_ = AudioHwCont::None;
        this->run_audio_hw_cont_(c);
      }
      return;
    case AudioHwStage::WaitMicRunning: {
      const bool mic_run = this->mic_resampled_.is_running_fn != nullptr &&
                           this->mic_resampled_.is_running_fn(this->mic_resampled_.ctx);
      if (!mic_run && (monotonic_elapsed_ms(now_ms, this->audio_hw_stage_ms_) < 100U)) return;
      hal::hal_audio_codec().latch_adc_csm();
      boot_timing_note(BootMilestone::MWW_ARMED, now_ms);
      if (audio_session().phase() == AudioSessionPhase::Idle) {
        audio_session().note_va_phase(AudioSessionPhase::WakeWordArmed);
      }
      ESP_LOGD("mww", "Wake word detection ARMED (primary='%s', mode='%s')",
               this->primary_wake_word().c_str(), pref_wake_word_mode_cstr());
      this->audio_hw_stage_ = AudioHwStage::Idle;
      {
        const AudioHwCont c = this->audio_hw_cont_;
        this->audio_hw_cont_ = AudioHwCont::None;
        this->run_audio_hw_cont_(c);
      }
      return;
    }
    case AudioHwStage::WaitIntercomMicReady: {
      const auto &ic = intercom_call_state();
      const IntercomDuplexMode mode = parse_intercom_duplex_mode(ic.duplex);
      if (!ic.is_active() || ic.ws_url.empty() ||
          mode == IntercomDuplexMode::Listen || mode == IntercomDuplexMode::Idle) {
        this->audio_hw_stage_ = AudioHwStage::Idle;
        return;
      }
      const uint32_t elapsed = monotonic_elapsed_ms(now_ms, this->audio_hw_stage_ms_);
      if ((this->is_mww_running() || this->is_va_running()) && elapsed < 300U) {
        return;
      }
      if (audio_codecs_just_woke() && elapsed < 25U) {
        return;
      }
      audio_codecs_just_woke() = false;
      if (this->mic_resampled_.set_mute_fn != nullptr) {
        this->mic_resampled_.set_mute_fn(this->mic_resampled_.ctx, false);
      }
      const bool mic_run = this->mic_resampled_.is_running_fn != nullptr &&
                           this->mic_resampled_.is_running_fn(this->mic_resampled_.ctx);
      if (!mic_run && this->mic_resampled_.start_fn != nullptr) {
        this->mic_resampled_.start_fn(this->mic_resampled_.ctx);
      }
      this->intercom_mic_owned_ = true;
      this->audio_hw_stage_ = AudioHwStage::WaitIntercomMicRunning;
      this->audio_hw_stage_ms_ = now_ms;
      return;
    }
    case AudioHwStage::WaitIntercomMicRunning: {
      const auto &ic = intercom_call_state();
      const IntercomDuplexMode mode = parse_intercom_duplex_mode(ic.duplex);
      if (!ic.is_active() || ic.ws_url.empty() ||
          mode == IntercomDuplexMode::Listen || mode == IntercomDuplexMode::Idle) {
        this->audio_hw_stage_ = AudioHwStage::Idle;
        return;
      }
      const bool mic_run = this->mic_resampled_.is_running_fn != nullptr &&
                           this->mic_resampled_.is_running_fn(this->mic_resampled_.ctx);
      if (!mic_run && (monotonic_elapsed_ms(now_ms, this->audio_hw_stage_ms_) < 100U)) return;
      hal::hal_audio_codec().latch_adc_csm();
      this->audio_hw_stage_ = AudioHwStage::Idle;
      return;
    }
  }
}

void LatterRuntime::step_va_drain_fsm_(uint32_t now_ms) noexcept {
  const auto &v = runtime_state().voice;
  switch (this->va_drain_stage_) {
    case VaDrainStage::Idle:
      return;
    case VaDrainStage::WaitAnnounceStart:
      if (this->is_local_mp_announcing() ||
          (monotonic_elapsed_ms(now_ms, this->va_drain_stage_ms_) >= 3000U)) {
        if (!v.active && !cam_call_active() && !cam_listen_active()) {
          this->va_drain_stage_ = VaDrainStage::WaitNotAnnouncing;
          this->va_drain_stage_ms_ = now_ms;
        } else {
          this->va_drain_stage_ = VaDrainStage::Idle;
        }
      }
      return;
    case VaDrainStage::WaitNotAnnouncing:
      if (!this->is_local_mp_announcing() || (!v.active && !v.tts_received) ||
          (monotonic_elapsed_ms(now_ms, this->va_drain_stage_ms_) >= 60000U)) {
        this->va_drain_stage_ = VaDrainStage::WaitAnnMixerDrain;
        this->va_drain_stage_ms_ = now_ms;
      }
      return;
    case VaDrainStage::WaitAnnMixerDrain: {
      const uint32_t timeout_ms = (this->announcement_buffer_s_ + 2U) * 1000U;
      if (!spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Announcement)]) ||
          (!v.active && !v.tts_received) ||
          (monotonic_elapsed_ms(now_ms, this->va_drain_stage_ms_) >= timeout_ms)) {
        this->va_drain_stage_ = VaDrainStage::WaitPhysSpkDrain;
        this->va_drain_stage_ms_ = now_ms;
      }
      return;
    }
    case VaDrainStage::WaitPhysSpkDrain:
      if (spk_unplayed_(this->phys_spk_) &&
          (monotonic_elapsed_ms(now_ms, this->va_drain_stage_ms_) < 350U)) {
        return;
      }
      this->va_drain_stage_ = VaDrainStage::Idle;
      {
        const bool start_pending =
            (this->audio_hw_cont_ == AudioHwCont::StartVaNow) ||
            (this->audio_hw_cont_ == AudioHwCont::StartVaWakeWord) ||
            (this->va_pause_cont_ == AudioHwCont::StartVaNow) ||
            (this->va_pause_cont_ == AudioHwCont::StartVaWakeWord);
        if (should_abort_va_drain_teardown(this->is_va_running(), start_pending)) {
          this->sync_audio_hw(kHwHintCaptureMute);
          return;
        }
        if (finish_va_tts_drain_state()) this->fetch_remote_art_debounced();
        this->sync_output_volume(0);
        this->apply_power_policy();
        ui_bridge().schedule_disp_update();
        this->start_sync_audio_hw_(kHwHintNone, AudioHwCont::ResumeMusicAfterDrain);
      }
      return;
  }
}

void LatterRuntime::step_va_flow_fsm_(uint32_t now_ms) noexcept {
  // 1. Pre-VA music pause drain
  switch (this->va_pause_stage_) {
    case VaPauseStage::Idle:
      break;
    case VaPauseStage::PauseWaitMixer: {
      const auto &mm = this->mixers_[static_cast<size_t>(MixerSlot::Media)];
      if (!spk_running_unplayed_(mm) ||
          (monotonic_elapsed_ms(now_ms, this->va_pause_stage_ms_) >= 200U)) {
        if (!media_state().is_local && media_state().state == "playing") {
          this->va_pause_stage_ = VaPauseStage::PauseWaitRemoteEcho;
          this->va_pause_stage_ms_ = now_ms;
        } else {
          this->va_pause_stage_ = VaPauseStage::Idle;
          const AudioHwCont c = this->va_pause_cont_;
          this->va_pause_cont_ = AudioHwCont::None;
          if (this->listening_after_pause_pending_) {
            this->finish_va_listening_after_pause_();
          } else if (c != AudioHwCont::None) {
            this->start_sync_audio_hw_(kHwHintCaptureMute, c);
          }
        }
      }
      break;
    }
    case VaPauseStage::PauseWaitRemoteEcho:
      if (monotonic_elapsed_ms(now_ms, this->va_pause_stage_ms_) >= 150U) {
        this->va_pause_stage_ = VaPauseStage::Idle;
        const AudioHwCont c = this->va_pause_cont_;
        this->va_pause_cont_ = AudioHwCont::None;
        if (this->listening_after_pause_pending_) {
          this->finish_va_listening_after_pause_();
        } else if (c != AudioHwCont::None) {
          this->start_sync_audio_hw_(kHwHintCaptureMute, c);
        }
      }
      break;
  }

  // 2. VA cancel / end lifecycle
  switch (this->va_lifecycle_stage_) {
    case VaLifecycleStage::Idle:
      break;
    case VaLifecycleStage::CancelWaitIdle:
      if (!this->is_local_mp_not_idle() ||
          (monotonic_elapsed_ms(now_ms, this->va_lifecycle_stage_ms_) >= 450U)) {
        this->va_lifecycle_stage_ = VaLifecycleStage::Idle;
        this->abort_va();
        cancel_va_session_state(true);
        this->sync_output_volume(0);
        this->apply_power_policy();
        ui_bridge().schedule_disp_update();
        this->start_sync_audio_hw_(kHwHintNone, AudioHwCont::ResumeMusicAfterDrain);
      }
      break;
    case VaLifecycleStage::VaEndWaitStop:
      if (!this->is_va_running() ||
          (monotonic_elapsed_ms(now_ms, this->va_lifecycle_stage_ms_) >= 25000U)) {
        this->va_lifecycle_stage_ = VaLifecycleStage::Idle;
        if (!this->is_va_running()) {
          if (handle_va_end_dictation_cleanup(now_ms)) {
            this->apply_power_policy();
            this->sync_audio_hw(kHwHintNone);
            ui_bridge().schedule_disp_update();
          }
        }
        const auto &v = runtime_state().voice;
        if (v.active || v.tts_received || !v.status_text.empty()) {
          this->start_va_tts_drain_();
        } else {
          if (v.wake_word_verifying) finish_va_wake_word_rejected_state();
          this->apply_power_policy();
          this->sync_audio_hw(kHwHintNone);
        }
      }
      break;
  }

  // 3. Post-VA cancelled music resume drain
  if (this->resume_music_wait_drain_ &&
      (!spk_unplayed_(this->phys_spk_) ||
       monotonic_elapsed_ms(now_ms, this->resume_music_wait_ms_) >= 350U)) {
    this->resume_music_wait_drain_ = false;
    this->resume_music_active_ = false;
    if (this->va_restore_pending_ && this->va_restore_stage_ != VaRestoreStage::Delay) {
      this->va_restore_stage_ = VaRestoreStage::Delay;
      this->va_restore_stage_ms_ = now_ms;
    }
    emit_media_command("play");
    this->sync_audio_hw(kHwHintForceSpeaker);
  }

  // 4. Post-VA display sleep/screensaver restore delay
  switch (this->va_restore_stage_) {
    case VaRestoreStage::Idle:
      break;
    case VaRestoreStage::WaitResume:
      if (!this->va_restore_pending_) {
        this->va_restore_stage_ = VaRestoreStage::Idle;
      } else if (!this->resume_music_active_ ||
                 (monotonic_elapsed_ms(now_ms, this->va_restore_stage_ms_) >= 4000U)) {
        this->va_restore_stage_ = VaRestoreStage::Delay;
        this->va_restore_stage_ms_ = now_ms;
      }
      break;
    case VaRestoreStage::Delay:
      if (!this->va_restore_pending_) {
        this->va_restore_stage_ = VaRestoreStage::Idle;
      } else if (monotonic_elapsed_ms(now_ms, this->va_restore_stage_ms_) >= 1500U) {
        this->va_restore_pending_ = false;
        this->va_restore_stage_ = VaRestoreStage::Idle;
        const auto &rs = runtime_state();
        auto &r = va_display_restore();
        const int prior = r.armed ? r.prior_state : 0;
        const bool touched = r.touched_since_start(ui_bridge().last_touch_ms());
        r.armed = false;
        const bool alert_up =
            rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active || rs.alert.active;
        if (alert_up || touched || prior == 0 || rs.nav.display_power_state != 0 ||
            rs.nav.is_hibernating) {
          display_lifecycle().note_activity(now_ms);
        } else if (prior == 1) {
          this->enter_screensaver(false, false);
        } else {
          this->turn_screen_off();
        }
      }
      break;
  }

  // 5. Announcement pre-boost DMA drain mute (orthogonal to VA flows)
  if (this->ann_pre_boost_mute_ &&
      monotonic_elapsed_ms(now_ms, this->ann_pre_boost_mute_ms_) >= 300U) {
    this->ann_pre_boost_mute_ = false;
    audio_arbitrator().clear_dma_drain_mute();
    this->finish_announcement_after_mute_(now_ms);
  }
}

void LatterRuntime::step_sound_fsm_(uint32_t now_ms) noexcept {
  const auto &sp = this->media_players_[static_cast<size_t>(MediaPlayerSlot::Sound)];
  const bool sp_playing = sp.state_fn != nullptr && sp.state_fn(sp.ctx) == kMpPlaying;
  switch (this->sound_stage_) {
    case SoundStage::Idle:
      return;
    case SoundStage::AlarmPreBoostMute:
      if (monotonic_elapsed_ms(now_ms, this->sound_stage_ms_) < 300U) return;
      this->sound_stage_ = SoundStage::Idle;
      audio_arbitrator().clear_dma_drain_mute();
      this->start_sync_audio_hw_(kHwHintForceSpeaker, AudioHwCont::StartAlarmClip);
      return;
    case SoundStage::AlarmWaitPlayStart:
      if (sp_playing || (monotonic_elapsed_ms(now_ms, this->sound_stage_ms_) >= 500U)) {
        this->sound_stage_ = SoundStage::AlarmWaitClipEnd;
        this->sound_stage_ms_ = now_ms;
      }
      return;
    case SoundStage::AlarmWaitClipEnd:
      if (!sp_playing || (monotonic_elapsed_ms(now_ms, this->sound_stage_ms_) >= 8000U)) {
        this->sound_stage_ = SoundStage::AlarmInterClipGap;
        this->sound_stage_ms_ = now_ms;
      }
      return;
    case SoundStage::AlarmInterClipGap:
      if (monotonic_elapsed_ms(now_ms, this->sound_stage_ms_) < 800U) return;
      {
        const auto &rs = runtime_state();
        if (rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active) {
          this->run_audio_hw_cont_(AudioHwCont::StartAlarmClip);
        } else {
          this->sound_stage_ = SoundStage::Idle;
        }
      }
      return;
    case SoundStage::ChimePreBoostMute:
      if (this->pending_chime_ == AlertChimeId::Intercom &&
          !intercom_call_state().is_ringing_in()) {
        this->stop_alert_chime();
        return;
      }
      if (monotonic_elapsed_ms(now_ms, this->sound_stage_ms_) < 300U) return;
      this->sound_stage_ = SoundStage::Idle;
      audio_arbitrator().clear_dma_drain_mute();
      this->start_sync_audio_hw_(kHwHintForceSpeaker | kHwHintAlertChimeVol,
                                 AudioHwCont::StartChimeClip);
      return;
    case SoundStage::ChimeWaitPlayStart: {
      if (this->pending_chime_ == AlertChimeId::Intercom &&
          !intercom_call_state().is_ringing_in()) {
        this->stop_alert_chime();
        return;
      }
      const auto &snd_mix = this->mixers_[static_cast<size_t>(MixerSlot::Sound)];
      const bool sound_active = sp_playing || spk_running_unplayed_(snd_mix);
      const uint32_t dt = monotonic_elapsed_ms(now_ms, this->sound_stage_ms_);
      if (sound_active || (dt >= 1500U)) {
        const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
        log_chime_prof_("CHIME_WAIT_START_DONE", static_cast<int>(this->pending_chime_),
                        static_cast<int>(this->audio_hw_stage_),
                        static_cast<int>(this->sound_stage_), dt, sp_st, snd_mix, this->phys_spk_,
                        sound_active ? 0 : 1);
        this->sound_stage_ = SoundStage::ChimeWaitClipEnd;
        this->sound_stage_ms_ = now_ms;
      }
      return;
    }
    case SoundStage::ChimeWaitClipEnd: {
      if (this->pending_chime_ == AlertChimeId::Intercom &&
          !intercom_call_state().is_ringing_in()) {
        this->stop_alert_chime();
        return;
      }
      const uint32_t dt = monotonic_elapsed_ms(now_ms, this->sound_stage_ms_);
      if (!sp_playing || (dt >= 5000U)) {
        const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
        log_chime_prof_("CHIME_CLIP_END", static_cast<int>(this->pending_chime_),
                        static_cast<int>(this->audio_hw_stage_),
                        static_cast<int>(this->sound_stage_), dt, sp_st,
                        this->mixers_[static_cast<size_t>(MixerSlot::Sound)], this->phys_spk_,
                        sp_playing ? 1 : 0);
        this->sound_stage_ = SoundStage::ChimeWaitMixerDrain;
        this->sound_stage_ms_ = now_ms;
      }
      return;
    }
    case SoundStage::ChimeWaitMixerDrain: {
      if (this->pending_chime_ == AlertChimeId::Intercom &&
          !intercom_call_state().is_ringing_in()) {
        this->stop_alert_chime();
        return;
      }
      const auto &snd_mix = this->mixers_[static_cast<size_t>(MixerSlot::Sound)];
      const bool mix_busy = spk_running_unplayed_(snd_mix);
      const uint32_t dt = monotonic_elapsed_ms(now_ms, this->sound_stage_ms_);
      if (!mix_busy || (dt >= 2500U)) {
        const auto &prefs = persisted_prefs();
        const auto &rs = runtime_state();
        const bool repeat_ic =
            (this->pending_chime_ == AlertChimeId::Intercom) &&
            intercom_call_state().is_ringing_in() && !prefs.do_not_disturb &&
            !prefs.bedtime_active && !rs.alarms.ringing && !rs.timers.ringing &&
            !rs.alarms.find_my_active;
        const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
        log_chime_prof_("CHIME_DRAIN_DONE", static_cast<int>(this->pending_chime_),
                        static_cast<int>(this->audio_hw_stage_),
                        static_cast<int>(this->sound_stage_), dt, sp_st, snd_mix, this->phys_spk_,
                        (mix_busy ? 2 : 0) | (repeat_ic ? 1 : 0));
        if (repeat_ic) {
          this->sound_stage_ = SoundStage::ChimeIntercomGap;
          this->sound_stage_ms_ = now_ms;
          return;
        }
        this->sound_stage_ = SoundStage::ChimeTailDrain;
        this->sound_stage_ms_ = now_ms;
      }
      return;
    }
    case SoundStage::ChimeIntercomGap: {
      const auto &prefs = persisted_prefs();
      const auto &rs = runtime_state();
      if (this->pending_chime_ != AlertChimeId::Intercom ||
          !intercom_call_state().is_ringing_in() ||
          prefs.do_not_disturb || prefs.bedtime_active ||
          rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active) {
        this->sound_stage_ = SoundStage::ChimeTailDrain;
        this->sound_stage_ms_ = now_ms;
        return;
      }
      // 1.42 s intercom chime (fully drained out of mixer) + 2.4 s quiet pause between rings
      const uint32_t dt = monotonic_elapsed_ms(now_ms, this->sound_stage_ms_);
      if (dt < 2400U) return;
      const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
      log_chime_prof_("CHIME_GAP_FIRE", static_cast<int>(this->pending_chime_),
                      static_cast<int>(this->audio_hw_stage_),
                      static_cast<int>(this->sound_stage_), dt, sp_st,
                      this->mixers_[static_cast<size_t>(MixerSlot::Sound)], this->phys_spk_);
      this->run_audio_hw_cont_(AudioHwCont::StartChimeClip);
      return;
    }
    case SoundStage::ChimeTailDrain: {
      const uint32_t dt = monotonic_elapsed_ms(now_ms, this->sound_stage_ms_);
      if (this->is_local_mp_playing()) {
        if (dt < 260U) return;
      } else {
        if (spk_unplayed_(this->phys_spk_) && (dt < 300U)) return;
      }
      const int sp_st = (sp.state_fn != nullptr) ? sp.state_fn(sp.ctx) : 0;
      log_chime_prof_("CHIME_TAIL_DONE", static_cast<int>(this->pending_chime_),
                      static_cast<int>(this->audio_hw_stage_),
                      static_cast<int>(this->sound_stage_), dt, sp_st,
                      this->mixers_[static_cast<size_t>(MixerSlot::Sound)], this->phys_spk_);
      this->sound_stage_ = SoundStage::Idle;
      runtime_state().alert.chime_active = false;
      this->sync_audio_hw(kHwHintNone);
      if (!ui_bridge().active_app_needs_audio_path()) {
        audio_arbitrator().arm_media_idle_debounce(now_ms);
      }
      return;
    }
    case SoundStage::StopAlarmWaitMixer:
      if (!spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Sound)]) ||
          (monotonic_elapsed_ms(now_ms, this->sound_stage_ms_) >= 1500U)) {
        this->sound_stage_ = SoundStage::StopAlarmDmaFlush;
        this->sound_stage_ms_ = now_ms;
      }
      return;
    case SoundStage::StopAlarmDmaFlush:
      if (monotonic_elapsed_ms(now_ms, this->sound_stage_ms_) < 300U) return;
      this->sound_stage_ = SoundStage::Idle;
      audio_arbitrator().clear_dma_drain_mute();
      this->sync_audio_hw(kHwHintNone);
      return;
  }
}

void LatterRuntime::tick_audio_arbitrator_(uint32_t now_ms) noexcept {
  AudioArbitratorInputs in{};
  in.ann_has_buffered = spk_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Announcement)]);
  in.snd_has_buffered = spk_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Sound)]);
  in.phys_spk_has_buffered = spk_unplayed_(this->phys_spk_);
  in.media_mixer_running = spk_running_unplayed_(this->mixers_[static_cast<size_t>(MixerSlot::Media)]);
  in.mp_announcing = this->is_local_mp_announcing();
  const auto out = audio_arbitrator().step(now_ms, in);
  if (out.mute_speaker_path || out.unmute_mic) {
    this->sync_audio_hw(kHwHintCaptureMute);
  } else if (out.clear_expired_dma_mute) {
    this->sync_audio_hw(kHwHintNone);
  }
  if (out.run_media_idle_finish) {
    this->media_idle_finish();
  }
  if (out.log_announce_stall) {
    auto st = [](const SpeakerAdapter &s) -> const char * {
      if (s.ctx == nullptr) return "none";
      if (s.is_running_fn != nullptr && s.is_running_fn(s.ctx)) return "run";
      if (s.is_stopped_fn != nullptr && s.is_stopped_fn(s.ctx)) return "stop";
      return "trans";
    };
    const bool spk_buf = this->phys_spk_.has_buffered_fn != nullptr &&
                         this->phys_spk_.has_buffered_fn(this->phys_spk_.ctx);
    const float spk_vol = this->phys_spk_.get_volume_fn != nullptr
                              ? this->phys_spk_.get_volume_fn(this->phys_spk_.ctx)
                              : 0.0f;
    const bool mic_mute = this->mic_resampled_.get_mute_fn != nullptr &&
                          this->mic_resampled_.get_mute_fn(this->mic_resampled_.ctx);
    ESP_LOGW("PROF",
             "[PROF:AUDIO_STALL] announcing 6s, no buffered audio: ann=%s snd=%s media=%s "
             "spk=%s spk_buf=%d vol=%.2f va=%d mic_mute=%d",
             st(this->mixers_[static_cast<size_t>(MixerSlot::Announcement)]),
             st(this->mixers_[static_cast<size_t>(MixerSlot::Sound)]),
             st(this->mixers_[static_cast<size_t>(MixerSlot::Media)]), st(this->phys_spk_),
             spk_buf ? 1 : 0, spk_vol, this->is_va_running() ? 1 : 0, mic_mute ? 1 : 0);
  }
}

void LatterRuntime::stop_doorbell_audio_and_hw_(uint32_t /*now_ms*/) noexcept {
  this->stop_doorbell_audio();
  this->sync_audio_hw(kHwHintNone);
  this->apply_power_policy();
  if (is_camera_stream_visible(runtime_state(), ui_bridge().is_pin_pad_open())) {
    this->sync_camera_stream();
  }
  ui_bridge().schedule_disp_update();
}


}  // namespace latter_core

#endif  // USE_ESP32
