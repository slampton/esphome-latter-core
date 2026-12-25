#if __has_include("audio_router.h")
#include "audio_router.h"
#include "hal_display_lifecycle.h"
#include "hal_radio_policy.h"
#include "hal_sleep_pm.h"
#include "state/device_runtime_state.h"
#include "latter_rpc.h"
#include "latter_actions.h"
#else
#include "../../include/audio_router.h"
#include "../../include/hal_display_lifecycle.h"
#include "../../include/hal_radio_policy.h"
#include "../../include/hal_sleep_pm.h"
#include "../../include/state/device_runtime_state.h"
#include "../../include/latter_rpc.h"
#include "../../include/latter_actions.h"
#endif

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#if __has_include("esphome/core/log.h")
#include "esphome/core/log.h"
#endif

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace latter_core {

// ==============================================================================
// 1. AudioSessionController
// ==============================================================================

void AudioSessionController::reset() {
  *this = AudioSessionController{};
}

void AudioSessionController::set_play_intent(MusicPlayIntent intent, uint32_t now_ms) noexcept {
  play_intent_ = intent;
  intent_set_ms_ = (now_ms == 0U) ? 1U : now_ms;
}

MusicPlayIntent AudioSessionController::active_play_intent(uint32_t now_ms) const noexcept {
  if (intent_set_ms_ != 0U &&
      static_cast<uint32_t>(now_ms - intent_set_ms_) <= kPlayIntentWindowMs) {
    return play_intent_;
  }
  return MusicPlayIntent::ExternalOrUserExplicit;
}

void AudioSessionController::note_local_playback_stopped() noexcept {
  session_active_playback_ = false;
}

bool AudioSessionController::should_auto_open_music_page(int current_gui_page,
                                                         bool home_screen_enabled,
                                                         int start_screen_page,
                                                         bool alert_or_ringing,
                                                         uint32_t now_ms,
                                                         bool ota_or_hibernating) noexcept {
  if (alert_or_ringing || ota_or_hibernating) return false;

  const MusicPlayIntent eff_intent = active_play_intent(now_ms);
  intent_set_ms_ = 0U;
  play_intent_ = MusicPlayIntent::ExternalOrUserExplicit;

  const bool was_continuous_session = session_active_playback_;
  session_active_playback_ = true;
  phase_ = AudioSessionPhase::MusicPlaying;

  if (!home_screen_enabled && start_screen_page != PageId::MUSIC) return false;
  if (eff_intent != MusicPlayIntent::ExternalOrUserExplicit) return false;
  if (was_continuous_session && current_gui_page != PageId::MUSIC) return false;
  return true;
}

void AudioSessionController::note_media_state_observation(bool is_effectively_playing,
                                                          bool is_paused_state,
                                                          std::string_view speaker_id,
                                                          std::string_view area_id,
                                                          uint32_t now_ms) {
  if (!initialized_ || speaker_id != last_speaker_id_ ||
      (!area_id.empty() && !last_area_id_.empty() && area_id != last_area_id_)) {
    initialized_ = true;
    last_speaker_id_.assign(speaker_id.data(), speaker_id.size());
    if (!area_id.empty()) last_area_id_.assign(area_id.data(), area_id.size());
    if (!is_effectively_playing) {
      last_live_pause_ms_ = 0U;
      was_playing_ = false;
      if (phase_ == AudioSessionPhase::MusicPlaying ||
          phase_ == AudioSessionPhase::MusicPausedRecent) {
        phase_ = AudioSessionPhase::Idle;
      }
    } else {
      was_playing_ = true;
      last_live_pause_ms_ = 0U;
      phase_ = AudioSessionPhase::MusicPlaying;
    }
    return;
  }

  if (!area_id.empty()) last_area_id_.assign(area_id.data(), area_id.size());

  if (is_effectively_playing) {
    was_playing_ = true;
    last_live_pause_ms_ = 0U;
    if (phase_ == AudioSessionPhase::Idle ||
        phase_ == AudioSessionPhase::MusicPausedRecent) {
      phase_ = AudioSessionPhase::MusicPlaying;
    }
  } else if (is_paused_state) {
    if (was_playing_) {
      last_live_pause_ms_ = (now_ms == 0U) ? 1U : now_ms;
      was_playing_ = false;
    }
    if (last_live_pause_ms_ != 0U && phase_ == AudioSessionPhase::MusicPlaying) {
      phase_ = AudioSessionPhase::MusicPausedRecent;
    }
  } else {
    if (!paused_for_va_) {
      was_playing_ = false;
      last_live_pause_ms_ = 0U;
      if (phase_ == AudioSessionPhase::MusicPlaying ||
          phase_ == AudioSessionPhase::MusicPausedRecent) {
        phase_ = AudioSessionPhase::Idle;
      }
    }
  }
}

void AudioSessionController::set_paused_for_va(bool v, uint32_t now_ms) noexcept {
  paused_for_va_ = v;
  if (v && (was_playing_ || last_live_pause_ms_ != 0U)) {
    last_live_pause_ms_ = (now_ms == 0U) ? 1U : now_ms;
    was_playing_ = false;
  }
}

void AudioSessionController::clear_paused_music() noexcept {
  was_playing_ = false;
  last_live_pause_ms_ = 0U;
  paused_for_va_ = false;
  if (phase_ == AudioSessionPhase::MusicPausedRecent) {
    phase_ = AudioSessionPhase::Idle;
  }
}

bool AudioSessionController::is_music_visible_on_home_activity(bool is_effectively_playing,
                                                               bool is_paused_state,
                                                               bool has_title,
                                                               uint32_t now_ms) const noexcept {
  if (!has_title) return false;
  if (is_effectively_playing) return true;
  if (paused_for_va_) return true;
  if (is_paused_state && last_live_pause_ms_ != 0U) {
    return static_cast<uint32_t>(now_ms - last_live_pause_ms_) < kRecentPausedMusicTimeoutMs;
  }
  return false;
}

uint32_t AudioSessionController::paused_music_expiry_due_ms(uint32_t now_ms) const noexcept {
  if (paused_for_va_ || last_live_pause_ms_ == 0U) return 0U;
  const uint32_t el = static_cast<uint32_t>(now_ms - last_live_pause_ms_);
  return (el < kRecentPausedMusicTimeoutMs) ? (kRecentPausedMusicTimeoutMs - el) : 0U;
}

void AudioSessionController::preempt_for_alert(uint32_t now_ms) noexcept {
  (void)now_ms;
  phase_ = AudioSessionPhase::AlertRinging;
}

AudioSessionController &audio_session() noexcept {
  static AudioSessionController ctrl{};
  return ctrl;
}

// ==============================================================================
// 2. AudioPathArbitrator
// ==============================================================================

void AudioPathArbitrator::reset() noexcept {
  const HostDriverFn saved_driver = host_driver_;
  *this = AudioPathArbitrator{};
  host_driver_ = saved_driver;
  echo_meter_active().store(false, std::memory_order_relaxed);
}

void AudioPathArbitrator::arm_echo_gate(uint32_t now_ms, uint32_t source_timeout_ms) noexcept {
  const uint32_t ts = non_zero_ms_(now_ms);
  echo_stage_ = EchoGateStage::DrainSources;
  echo_stage_start_ms_ = ts;
  echo_source_timeout_ms_ = (source_timeout_ms == 0U) ? 1500U : source_timeout_ms;
  echo_last_loud_ms().store(now_ms, std::memory_order_relaxed);
  echo_meter_active().store(true, std::memory_order_relaxed);
  audio_session().note_va_phase(AudioSessionPhase::VaEchoCooldown);
}

void AudioPathArbitrator::cancel_echo_gate() noexcept {
  echo_stage_ = EchoGateStage::Inactive;
  echo_stage_start_ms_ = 0U;
  echo_meter_active().store(false, std::memory_order_relaxed);
}

void AudioPathArbitrator::arm_media_idle_debounce(uint32_t now_ms, uint32_t delay_ms) noexcept {
  if (delay_ms == 0U && in_explicit_pause_window(now_ms)) {
    idle_debounce_start_ms_ = 0U;
    pause_settle_start_ms_ = non_zero_ms_(now_ms);
    return;
  }
  idle_debounce_start_ms_ = non_zero_ms_(now_ms);
  if (delay_ms != 0U) {
    idle_debounce_delay_ms_ = delay_ms;
    explicit_pause_ms_ = 0U;
  } else if (audio_session().active_play_intent(now_ms) == MusicPlayIntent::TrackAdvanceOrSeek) {
    idle_debounce_delay_ms_ = kTrackAdvanceGraceMs;
  } else {
    idle_debounce_delay_ms_ = kDefaultMediaIdleDebounceMs;
  }
  pause_settle_start_ms_ = 0U;
}

void AudioPathArbitrator::cancel_media_idle_debounce() noexcept {
  idle_debounce_start_ms_ = 0U;
  pause_settle_start_ms_ = 0U;
  explicit_pause_ms_ = 0U;
}

void AudioPathArbitrator::arm_media_pause_settle(uint32_t now_ms) noexcept {
  const uint32_t ts = non_zero_ms_(now_ms);
  idle_debounce_start_ms_ = 0U;
  pause_settle_start_ms_ = ts;
  explicit_pause_ms_ = ts;
}

void AudioPathArbitrator::arm_announce_stall_check(uint32_t now_ms) noexcept {
  stall_check_start_ms_ = non_zero_ms_(now_ms);
}

void AudioPathArbitrator::cancel_announce_stall_check() noexcept {
  stall_check_start_ms_ = 0U;
}

AudioArbitratorActions AudioPathArbitrator::step(uint32_t now_ms,
                                                 const AudioArbitratorInputs &in) noexcept {
  AudioArbitratorActions out{};

  // 1. Acoustic Echo Gate multi-stage drain -> speaker mute -> 30ms settle -> mic unmute
  if (echo_stage_ == EchoGateStage::DrainSources) {
    const uint32_t elapsed = static_cast<uint32_t>(now_ms - echo_stage_start_ms_);
    if ((!in.ann_has_buffered && !in.snd_has_buffered) || elapsed >= echo_source_timeout_ms_) {
      echo_stage_ = EchoGateStage::QuietSpeaker;
      echo_stage_start_ms_ = non_zero_ms_(now_ms);
    }
  }
  if (echo_stage_ == EchoGateStage::QuietSpeaker) {
    const uint32_t elapsed = static_cast<uint32_t>(now_ms - echo_stage_start_ms_);
    const uint32_t last_loud = echo_last_loud_ms().load(std::memory_order_relaxed);
    const uint32_t raw_quiet = static_cast<uint32_t>(now_ms - last_loud);
    const uint32_t quiet_ms = (raw_quiet < 0x80000000U) ? raw_quiet : 0U;
    if (!in.phys_spk_has_buffered ||
        quiet_ms > kEchoQuietSilenceGapMs ||
        elapsed >= kEchoQuietSpeakerTimeoutMs) {
      out.mute_speaker_path = true;
      echo_stage_ = EchoGateStage::SettleUnmute;
      echo_stage_start_ms_ = non_zero_ms_(now_ms);
    }
  } else if (echo_stage_ == EchoGateStage::SettleUnmute) {
    const uint32_t elapsed = static_cast<uint32_t>(now_ms - echo_stage_start_ms_);
    if (elapsed >= kEchoSettleUnmuteMs) {
      echo_stage_ = EchoGateStage::Inactive;
      echo_stage_start_ms_ = 0U;
      echo_meter_active().store(false, std::memory_order_relaxed);
      if (runtime_state().voice.active &&
          audio_session().phase() == AudioSessionPhase::VaEchoCooldown) {
        audio_session().note_va_phase(AudioSessionPhase::VaListening);
      }
      out.unmute_mic = true;
    }
  }

  // 2. Media Pause Settle (<=500ms mixer drain -> media_idle_finish)
  if (pause_settle_start_ms_ != 0U) {
    const uint32_t elapsed = static_cast<uint32_t>(now_ms - pause_settle_start_ms_);
    if (!in.media_mixer_running || elapsed >= kPauseSettleTimeoutMs) {
      pause_settle_start_ms_ = 0U;
      out.run_media_idle_finish = true;
    }
  }

  // 3. Media Idle Debounce (default 1200ms -> media_idle_finish)
  if (idle_debounce_start_ms_ != 0U) {
    const uint32_t elapsed = static_cast<uint32_t>(now_ms - idle_debounce_start_ms_);
    if (elapsed >= idle_debounce_delay_ms_) {
      idle_debounce_start_ms_ = 0U;
      out.run_media_idle_finish = true;
    }
  }

  // 4. Announcement 6s Stall Watchdog ([PROF:AUDIO_STALL])
  if (stall_check_start_ms_ != 0U) {
    const uint32_t elapsed = static_cast<uint32_t>(now_ms - stall_check_start_ms_);
    if (elapsed >= kAnnounceStallTimeoutMs) {
      stall_check_start_ms_ = 0U;
      if (in.mp_announcing && !in.ann_has_buffered) {
        out.log_announce_stall = true;
      }
    }
  }

  // 5. Self-expiring DMA drain mute safety net (unmutes DAC if a caller script was aborted mid-delay)
  if (dma_drain_mute_until_ms_ != 0U &&
      static_cast<int32_t>(dma_drain_mute_until_ms_ - now_ms) <= 0) {
    dma_drain_mute_until_ms_ = 0U;
    out.clear_expired_dma_mute = true;
  }

  return out;
}

AudioPathArbitrator &audio_arbitrator() noexcept {
  static AudioPathArbitrator arb{};
  return arb;
}

// ==============================================================================
// 3. IntercomSessionController
// ==============================================================================

void IntercomSessionController::reset() noexcept {
  runtime_state().intercom.active_audio_cam_entity.clear();
  runtime_state().intercom.cam_resume_listen = false;
  const HostStopHwFn saved_stop = host_stop_hw_;
  *this = IntercomSessionController{};
  host_stop_hw_ = saved_stop;
}

void IntercomSessionController::emit_current_cmd() {
  auto &rs = runtime_state();
  auto &ic = rs.intercom;
  const auto &ac = area_ctx_state();
  const std::string fallback_ent =
      (rs.alert.active && !rs.alert.camera_entity.empty())
          ? rs.alert.camera_entity
          : resolve_active_carousel_camera_id(ac.cameras_summary, ac.camera_snapshot_url);
  const std::string &cam_ent =
      (!ic.active_audio_cam_entity.empty() && ic.cam_action != "quick_reply")
          ? ic.active_audio_cam_entity
          : fallback_ent;
  const bool resume_flag = ic.cam_resume_listen;
  ic.cam_resume_listen = false;
  latter_core::emit_doorbell_intercom(
      ic.cam_action, cam_ent, rs.cameras.selected_idx,
      ic.cam_message, kDefaultCamNoiseReduction, resume_flag);
}

void IntercomSessionController::start_listen(uint32_t now_ms) {
  auto &rs = runtime_state();
  auto &ic = rs.intercom;
  const auto &ac = area_ctx_state();
  ic.active_audio_cam_entity =
      (rs.alert.active && !rs.alert.camera_entity.empty())
          ? rs.alert.camera_entity
          : resolve_active_carousel_camera_id(ac.cameras_summary, ac.camera_snapshot_url);
  phase_ = IntercomPhase::LiveListenOnly;
  cam_listen_active() = true;
  cam_intercom_status() = "DOOR AUDIO ON";
  ic.cam_status_ms = now_ms;
  ic.cam_action = "listen_start";
  emit_current_cmd();
}

void IntercomSessionController::start_call(uint32_t now_ms) {
  auto &rs = runtime_state();
  auto &ic = rs.intercom;
  const auto &ac = area_ctx_state();
  ic.active_audio_cam_entity =
      (rs.alert.active && !rs.alert.camera_entity.empty())
          ? rs.alert.camera_entity
          : resolve_active_carousel_camera_id(ac.cameras_summary, ac.camera_snapshot_url);
  phase_ = IntercomPhase::TwoWayListening;
  cam_call_active() = true;
  cam_listen_active() = true;
  cam_intercom_ptt_active() = false;
  cam_intercom_status() = "DOORBELL CALL";
  ic.cam_status_ms = now_ms;
  ic.cam_action = "listen_start";
  emit_current_cmd();
}

void IntercomSessionController::start_call_ptt(uint32_t now_ms) {
  auto &rs = runtime_state();
  auto &ic = rs.intercom;
  const auto &ac = area_ctx_state();
  ic.active_audio_cam_entity =
      (rs.alert.active && !rs.alert.camera_entity.empty())
          ? rs.alert.camera_entity
          : resolve_active_carousel_camera_id(ac.cameras_summary, ac.camera_snapshot_url);
  phase_ = IntercomPhase::TwoWayPttTx;
  cam_call_active() = true;
  cam_listen_active() = false;
  cam_intercom_ptt_active() = true;
  cam_intercom_status() = "CALL \xE2\x80\xA2 SPEAK NOW";
  ic.cam_status_ms = now_ms;
  ic.cam_resume_listen = false;
}

void IntercomSessionController::stop_call(uint32_t now_ms) {
  auto &rs = runtime_state();
  phase_ = IntercomPhase::Idle;
  cam_call_active() = false;
  cam_intercom_ptt_active() = false;
  cam_listen_active() = false;
  rs.voice.intercom_turn = false;
  audio_arbitrator().cancel_echo_gate();
  cam_intercom_status() = "CALL ENDED";
  rs.intercom.cam_status_ms = now_ms;
  rs.intercom.cam_action = "listen_stop";
  rs.intercom.cam_resume_listen = false;
  emit_current_cmd();
  rs.intercom.active_audio_cam_entity.clear();
  audio_arbitrator().arm_media_idle_debounce(now_ms);
}

void IntercomSessionController::stop_call_with_hw(uint32_t now_ms) {
  stop_call(now_ms);
  if (host_stop_hw_ != nullptr) {
    host_stop_hw_(now_ms);
  }
}

bool IntercomSessionController::resume_listen(uint32_t now_ms) {
  cam_intercom_ptt_active() = false;
  radio_boost_until_ms() = 0;
  if (cam_call_active()) {
    phase_ = IntercomPhase::TwoWayListening;
    auto &ic = runtime_state().intercom;
    cam_listen_active() = true;
    cam_intercom_status() = "DOORBELL CALL";
    ic.cam_status_ms = now_ms;
    ic.cam_action = "listen_start";
    emit_current_cmd();
    return true;
  }
  phase_ = cam_listen_active() ? IntercomPhase::LiveListenOnly : IntercomPhase::Idle;
  return false;
}

bool IntercomSessionController::begin_ptt(uint32_t now_ms, bool api_connected) {
  auto &ic = runtime_state().intercom;
  if (!api_connected) {
    cam_intercom_status() = "NOT CONNECTED";
    ic.cam_status_ms = now_ms;
    return false;
  }
  audio_arbitrator().cancel_echo_gate();
  audio_arbitrator().cancel_announce_stall_check();
  phase_ = IntercomPhase::TwoWayPttTx;
  cam_intercom_ptt_active() = true;
  cam_intercom_status() = "CALL • SPEAK NOW";
  ic.cam_status_ms = now_ms;
  audio_session().note_va_phase(AudioSessionPhase::DoorbellIntercom);
  return true;
}

bool IntercomSessionController::finish_ptt_stt(std::string_view stt_text, uint32_t now_ms) {
  auto &rs = runtime_state();
  audio_arbitrator().cancel_echo_gate();
  rs.voice.intercom_turn = false;
  rs.voice.active = false;
  rs.voice.status_text.clear();
  if (stt_text.empty()) {
    resume_listen(now_ms);
    return false;
  }
  cam_intercom_ptt_active() = false;
  const bool should_resume = cam_call_active();
  phase_ = should_resume ? IntercomPhase::TwoWayListening : IntercomPhase::Idle;
  if (should_resume) {
    cam_listen_active() = true;
  }
  rs.intercom.cam_action = "talk_message";
  rs.intercom.cam_message.assign(stt_text.data(), stt_text.size());
  rs.intercom.cam_resume_listen = should_resume;
  cam_intercom_status() = "SENT TO DOORBELL";
  rs.intercom.cam_status_ms = now_ms;
  emit_current_cmd();
  radio_boost_until_ms() = 0;
  return true;
}

void IntercomSessionController::sync_from_area_context(std::string_view talk_state) noexcept {
  const bool remote_listening = (talk_state == "listening");
  if (phase_ == IntercomPhase::TwoWayPttTx) {
    last_remote_talk_listening_ = remote_listening;
    return;
  }
  if (remote_listening) {
    last_remote_talk_listening_ = true;
    cam_listen_active() = true;
    if (phase_ == IntercomPhase::Idle) {
      phase_ = IntercomPhase::LiveListenOnly;
    }
    return;
  }
  if (last_remote_talk_listening_ || phase_ == IntercomPhase::Idle) {
    last_remote_talk_listening_ = false;
    cam_listen_active() = false;
    if (phase_ == IntercomPhase::LiveListenOnly) {
      phase_ = IntercomPhase::Idle;
    }
  }
}

IntercomSessionController &intercom_session() noexcept {
  static IntercomSessionController ctrl{};
  return ctrl;
}

// ==============================================================================
// 4. Compiled Media Transport, Browse & Speaker Actions
// ==============================================================================

float media_step_volume(int dir,
                        float current_local_vol,
                        uint32_t now_ms,
                        bool step_already_recorded) {
  auto &m = runtime_state().music;
  const auto &ms = media_state();
  const float step_pct = static_cast<float>(persisted_prefs().volume_step_size);
  const int step_dir = (dir >= 0) ? 1 : -1;

  if (!step_already_recorded) {
    step_music_volume_feedback(step_dir, step_pct, ms.is_local, current_local_vol, now_ms, m);
  }

  if (ms.is_local) {
    float step = step_pct / 100.0f;
    if (std::isnan(step) || step <= 0.0f) step = 0.05f;
    last_local_vol_tap_ms() = now_ms;
    m.has_local_vol_tap = true;
    float cur = current_local_vol;
    if (std::isnan(cur) || cur < 0.0f) cur = 0.60f;
    const float new_vol = (step_dir > 0) ? std::min(1.00f, cur + step)
                                         : std::max(0.00f, cur - step);
    const int new_pct = static_cast<int>(std::lround(new_vol * 100.0f));
    m.action_feedback = (new_pct == 0) ? "Volume: Muted" : ("Volume: " + std::to_string(new_pct) + "%");
    m.feedback_timer = now_ms;
    return new_vol;
  }

  const std::string_view spk =
      !m.active_speaker_entity.empty() ? std::string_view(m.active_speaker_entity)
                                       : std::string_view(ms.active_speaker);
  const bool can_remote_set =
      ((ms.media_caps & kMediaCapVolumeSet) != 0U) && ms.has_volume;
  if (can_remote_set) {
    const int v_step = (std::isnan(step_pct) || step_pct <= 0.0f)
                           ? 5
                           : std::clamp(static_cast<int>(std::lround(step_pct)), 1, 10);
    const int next_rem_pct = std::clamp(m.remote_vol_pct + (step_dir * v_step), 0, 100);
    m.remote_vol_pct = next_rem_pct;
    last_local_vol_tap_ms() = now_ms;
    m.has_local_vol_tap = true;
    m.action_feedback =
        (next_rem_pct == 0) ? "Volume: Muted" : ("Volume: " + std::to_string(next_rem_pct) + "%");
    m.feedback_timer = now_ms;
    latter_core::emit_media_volume(spk, "set", next_rem_pct);
    return -1.0f;
  }

  m.action_feedback = (step_dir > 0) ? "Volume +" : "Volume -";
  m.feedback_timer = now_ms;
  latter_core::emit_media_volume(spk, (step_dir > 0) ? "up" : "down", -1);
  return -1.0f;
}

void sync_audio_session_media_observation(bool local_mp_playing,
                                          bool local_mp_paused,
                                          uint32_t now_ms,
                                          const MediaState &ms,
                                          const AreaContextState &ac) {
  const bool is_remote = !ms.is_local;
  const bool eff_playing = is_music_playing_effective(is_remote, local_mp_playing, ms.state, now_ms);
  const bool remote_paused_override =
      is_remote && remote_play_override_ms() > 0U &&
      (now_ms - remote_play_override_ms() < 2500U) && !remote_play_override_state();
  const bool eff_paused = is_music_paused_effective(
      eff_playing, ms.is_local, ms.state,
      local_mp_paused || (remote_paused_override && (ms.state == "playing" || ms.state == "buffering")));
  if (!eff_playing && ms.state == "paused") {
    audio_session().note_local_playback_stopped();
  }
  const std::string_view spk = !ms.active_speaker.empty()
                                   ? std::string_view(ms.active_speaker)
                                   : std::string_view(runtime_state().music.active_speaker_entity);
  audio_session().note_media_state_observation(eff_playing, eff_paused, spk, ac.area_id, now_ms);
}

LocalMediaHwAction media_toggle_playback(bool local_mp_playing, uint32_t now_ms) {
  auto &ms = media_state();
  const bool is_remote = !ms.is_local;
  if (is_music_playing_effective(is_remote, local_mp_playing, ms.state, now_ms)) {
    set_remote_play_override(false, now_ms);
    if (!ms.title.empty()) {
      ms.state = "paused";
    }
    sync_audio_session_media_observation(false, true, now_ms);
    latter_core::emit_media_command("pause");
    if (ms.is_local) {
      audio_arbitrator().arm_media_pause_settle(now_ms);
      return LocalMediaHwAction::PauseLocalPlayer;
    }
    return LocalMediaHwAction::None;
  }

  set_remote_play_override(true, now_ms);
  latter_core::emit_media_command("play");
  return ms.is_local ? LocalMediaHwAction::StopLocalMww : LocalMediaHwAction::None;
}

bool media_clear_queue(uint32_t now_ms) {
  auto &m = runtime_state().music;
  auto &ms = media_state();
  const bool was_local = ms.is_local;
  set_remote_play_override(false, now_ms);
  audio_session().clear_paused_music();
  audio_session().note_local_playback_stopped();
  if (was_local) {
    audio_arbitrator().arm_media_pause_settle(now_ms);
  }
  music_queue_cleared() = true;
  ms.title.clear();
  ms.artist.clear();
  ms.album.clear();
  ms.state = "idle";
  m.pos_base = 0.0f;
  m.pos_sync_time = 0U;
  m.loaded_art_url.clear();
  m.action_feedback = "Queue Cleared";
  m.feedback_timer = now_ms;
  m.hud_active = true;
  m.hud_timer = now_ms;
  latter_core::emit_media_command("clear_queue");
  return was_local;
}

void media_next_track(uint32_t now_ms) {
  auto &m = runtime_state().music;
  audio_session().set_play_intent(MusicPlayIntent::TrackAdvanceOrSeek, now_ms);
  m.action_feedback = "Next Track >>";
  m.feedback_timer = now_ms;
  m.pos_base = 0.0f;
  m.pos_sync_time = now_ms;
  latter_core::emit_media_command("next");
}

void media_prev_track(uint32_t now_ms) {
  auto &m = runtime_state().music;
  audio_session().set_play_intent(MusicPlayIntent::TrackAdvanceOrSeek, now_ms);
  m.action_feedback = "<< Prev Track";
  m.feedback_timer = now_ms;
  m.pos_base = 0.0f;
  m.pos_sync_time = now_ms;
  latter_core::emit_media_command("previous");
}

void media_seek_relative(int dir, uint32_t now_ms) {
  auto &m = runtime_state().music;
  audio_session().set_play_intent(MusicPlayIntent::TrackAdvanceOrSeek, now_ms);
  if (now_ms - m.skip_last_tap_ms < 1000U) {
    m.skip_burst_count++;
  } else {
    m.skip_burst_count = 1;
  }
  m.skip_last_tap_ms = now_ms;

  float step_sec = 10.0f;
  const char *label = "-10s Replay";
  if (dir < 0) {
    switch (m.skip_burst_count) {
      case 1: step_sec = 10.0f; label = "-10s Replay"; break;
      case 2: step_sec = 30.0f; label = "-30s Replay"; break;
      case 3: step_sec = 60.0f; label = "-1m Replay"; break;
      case 4: step_sec = 120.0f; label = "-2m Replay"; break;
      default: step_sec = 300.0f; label = "-5m Replay"; break;
    }
  } else {
    switch (m.skip_burst_count) {
      case 1: step_sec = 30.0f; label = "+30s Skip"; break;
      case 2: step_sec = 60.0f; label = "+1m Skip"; break;
      case 3: step_sec = 120.0f; label = "+2m Skip"; break;
      case 4: step_sec = 300.0f; label = "+5m Skip"; break;
      default: step_sec = 600.0f; label = "+10m Skip"; break;
    }
  }

  m.action_feedback = label;
  m.feedback_timer = now_ms;

  float cur_pos = m.pos_base;
  if (m.pos_sync_time > 0U) {
    cur_pos += static_cast<float>(now_ms - m.pos_sync_time) / 1000.0f;
  }
  float new_pos = 0.0f;
  if (dir < 0) {
    new_pos = std::max(0.0f, cur_pos - step_sec);
  } else {
    const float dur = media_state().duration;
    new_pos = (!std::isnan(dur) && dur > 0.0f) ? std::min(dur, cur_pos + step_sec)
                                               : (cur_pos + step_sec);
  }
  m.note_opt_position(media_state(), new_pos, now_ms);
  latter_core::emit_media_seek(static_cast<int>(std::max(0.0f, new_pos)));
}

void media_seek_absolute(uint32_t now_ms) {
  audio_session().set_play_intent(MusicPlayIntent::TrackAdvanceOrSeek, now_ms);
  latter_core::emit_media_seek(
      static_cast<int>(std::max(0.0f, runtime_state().music.pos_base)));
}

bool media_play_slot(int slot_1based, uint32_t now_ms) {
  auto &rs = runtime_state();
  auto &m = rs.music;
  auto &ms = media_state();
  const int idx = std::clamp(slot_1based - 1, 0, LATTER_SLOT_COUNT - 1);
  const auto &item = rs.music_slots()[idx];
  m.selected_slot_name = item.name;
  m.selected_slot_id = item.id;
  m.selected_slot_type = item.type;

  if (m.active_speaker_entity.empty()) {
    m.active_speaker_entity = ms.local_speaker;
    ms.is_local = !ms.local_speaker.empty();
  }
  if (m.selected_category_mode == "artist") {
    m.selected_slot_type = "artist";
  } else if (m.selected_category_mode == "album" || m.selected_category_mode == "artist_albums") {
    m.selected_slot_type = "album";
  } else if (m.selected_category_mode == "podcast_episodes") {
    m.selected_slot_type = "podcast_episode";
  } else if (m.selected_slot_type.empty()) {
    m.selected_slot_type = "music";
  }

  m.action_feedback = "Playing: " + m.selected_slot_name;
  m.feedback_timer = now_ms;
  audio_session().set_play_intent(MusicPlayIntent::ExternalOrUserExplicit, now_ms);
  set_remote_play_override(true, now_ms);
  if (m.selected_category_mode == "podcast_episodes") {
    m.active_playback_media_type = "podcast";
  } else if (m.selected_category_mode == "audiobook") {
    m.active_playback_media_type = "audiobook";
  } else {
    m.active_playback_media_type = "music";
  }
  m.hud_active = true;
  m.hud_timer = now_ms;
  latter_core::emit_media_play_item(
      m.active_speaker_entity, m.selected_slot_id, m.selected_slot_type, "replace");
  return ms.is_local;
}

bool speaker_activate_selected(bool transfer_queue,
                               bool local_mp_playing,
                               bool local_mp_paused,
                               uint32_t now_ms) {
  auto &m = runtime_state().music;
  auto &ms = media_state();
  const std::string prev_spk =
      !m.active_speaker_entity.empty() ? m.active_speaker_entity : ms.active_speaker;
  const bool was_playing =
      is_music_playing_effective(!ms.is_local, local_mp_playing, ms.state, now_ms);
  const char *prefix = transfer_queue ? "Transferring -> " : "Controlling: ";
  bool valid_target = false;
  bool speaker_changed = false;
  if (m.target_speaker_id.rfind("media_player.", 0) == 0) {
    valid_target = true;
    speaker_changed = (prev_spk != m.target_speaker_id);
    if (speaker_changed && !prev_spk.empty()) {
      ms.last_speaker = prev_spk;
    }
    m.active_speaker_entity = m.target_speaker_id;
    m.active_speaker_name = m.target_speaker_name;
    m.action_feedback = std::string(prefix) + m.target_speaker_name;
  } else {
#ifdef ESP_LOGW
    ESP_LOGW("ui", "Rejecting non-media_player target: %s", m.target_speaker_id.c_str());
#endif
    m.action_feedback = "Invalid Speaker";
  }
  m.feedback_timer = now_ms;
  if (!valid_target) {
      m.direct_nav = false;
    m.hud_active = true;
    m.hud_timer = now_ms;
    return false;
  }
  const std::string &loc_spk = ms.local_speaker;
  const bool new_is_local = (!loc_spk.empty() && m.active_speaker_entity == loc_spk);
  ms.active_speaker = m.active_speaker_entity;
  ms.speaker_name = m.active_speaker_name;
  ms.is_local = new_is_local;
  if (transfer_queue && was_playing && !new_is_local) {
    ms.state = "playing";
    set_remote_play_override(true, now_ms);
  } else {
    clear_remote_play_override();
    if (!transfer_queue && speaker_changed) {
      ms.state = "idle";
      ms.playback_state = MediaPlaybackState::Idle;
      ms.playing = false;
      ms.title.clear();
      ms.artist.clear();
      ms.album.clear();
      ms.media_type.clear();
      ms.art_url.clear();
      ms.duration = 0.0f;
      ms.position = 0.0f;
      ms.position_updated_ms = 0U;
      m.pos_base = 0.0f;
      m.pos_sync_time = 0U;
      m.lyrics.clear();
    }
  }
  sync_audio_session_media_observation(local_mp_playing && new_is_local, local_mp_paused, now_ms);
  m.direct_nav = false;
  m.hud_active = true;
  m.hud_timer = now_ms;
  latter_core::emit_set_active_speaker(m.active_speaker_entity, transfer_queue);
  return !new_is_local && (transfer_queue || !local_mp_playing);
}

bool speaker_join_target(uint32_t now_ms) {
  auto &m = runtime_state().music;
  m.action_feedback = "Joining -> " + m.target_speaker_name;
  m.feedback_timer = now_ms;
  m.hud_active = true;
  m.hud_timer = now_ms;
  latter_core::emit_speaker_join(m.active_speaker_entity, m.target_speaker_id);
  return media_state().is_local;
}

void speaker_unjoin_target(std::string_view friendly_name, uint32_t now_ms) {
  auto &m = runtime_state().music;
  auto &ms = media_state();
  m.action_feedback = "Unjoining -> " + m.target_speaker_name;
  m.feedback_timer = now_ms;
  latter_core::emit_speaker_unjoin(m.target_speaker_id);
  const std::string &loc_spk = ms.local_speaker;
  const bool unjoining_active_remote =
      !m.target_speaker_id.empty() &&
      m.target_speaker_id == m.active_speaker_entity &&
      !loc_spk.empty() &&
      m.active_speaker_entity != loc_spk;
  if (unjoining_active_remote) {
    m.active_speaker_entity = loc_spk;
    m.active_speaker_name.assign(friendly_name.data(), friendly_name.size());
    ms.is_local = true;
    m.loaded_art_url.clear();
    latter_core::emit_set_active_speaker(m.active_speaker_entity, false);
  }
}

// ==============================================================================
// 5. Compiled Audio Lifecycle, Wake Word & 1s Supervisor Helpers
// ==============================================================================

namespace {

uint8_t map_ww_cutoff(std::string_view opt, uint8_t low_c, uint8_t med_c, uint8_t high_c,
                      uint8_t custom_c) noexcept {
  if (opt == "Custom") {
    return std::clamp<uint8_t>(custom_c, kMinWakeWordCutoff, kMaxWakeWordCutoff);
  }
  if (opt == "Slightly sensitive") return low_c;
  if (opt == "Very sensitive") return high_c;
  return med_c;
}

bool is_media_busy_for_ww(const AudioHwSnapshot &hw) noexcept {
  return audio_arbitrator().media_idle_debounce_active() ||
         runtime_state().voice.resume_music_after ||
         hw.media_mix_running ||
         hw.sendspin_playing ||
         hw.mp_playing ||
         hw.mp_announcing;
}

bool is_alert_or_tool_busy_for_ww(bool include_dictation) noexcept {
  const auto &rs = runtime_state();
  if (rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active ||
      (rs.nav.active_game > 0) ||
      cam_call_active() || cam_listen_active() || cam_intercom_ptt_active()) {
    return true;
  }
  if (include_dictation && (cal_dictation_active() || broadcast_dictation_active() || remote_dictation_active())) {
    return true;
  }
  return false;
}

}  // namespace

WakeWordCutoffs resolve_wake_word_cutoffs(bool server_verified) noexcept {
  const auto &prefs = persisted_prefs();
  WakeWordCutoffs out{};
  // Calibrated to Home Assistant Voice PE (okay_nabu@20241226.3, hey_jarvis@v2, hey_mycroft@v2).
  // All three shipped models support Home Assistant's Next-generation voice wake_word_audio server
  // verification: relax to Voice PE's verified-mode proposer cutoffs (0.50 / 0.40 / 0.30 ->
  // 128 / 102 / 77) when verified, or use strict standalone baselines when disconnected/unverified.
  if (server_verified) {
    out.okay_nabu = map_ww_cutoff(
        pref_ww_sens_cstr(prefs.ww_sens_okay_nabu), 128U, 102U, 77U, prefs.ww_cutoff_okay_nabu);
    out.hey_jarvis = map_ww_cutoff(
        pref_ww_sens_cstr(prefs.ww_sens_hey_jarvis), 128U, 102U, 77U, prefs.ww_cutoff_hey_jarvis);
    out.hey_mycroft = map_ww_cutoff(
        pref_ww_sens_cstr(prefs.ww_sens_hey_mycroft), 128U, 102U, 77U, prefs.ww_cutoff_hey_mycroft);
  } else {
    out.okay_nabu = map_ww_cutoff(
        pref_ww_sens_cstr(prefs.ww_sens_okay_nabu), 217U, 176U, 143U, prefs.ww_cutoff_okay_nabu);
    out.hey_jarvis = map_ww_cutoff(
        pref_ww_sens_cstr(prefs.ww_sens_hey_jarvis), 247U, 235U, 212U, prefs.ww_cutoff_hey_jarvis);
    out.hey_mycroft = map_ww_cutoff(
        pref_ww_sens_cstr(prefs.ww_sens_hey_mycroft), 253U, 242U, 237U, prefs.ww_cutoff_hey_mycroft);
  }
  return out;
}

bool should_wake_word_run(uint32_t now_ms, const AudioHwSnapshot &hw) noexcept {
  const auto &rs = runtime_state();
  const auto &p = persisted_prefs();
  if (p.bedtime_active && p.bedtime_mute_wake_word) return false;
  const bool va_busy = rs.voice.active || rs.voice.wake_word_verifying || hw.va_running ||
                       !rs.voice.status_text.empty() || rs.voice.tts_received || hw.ann_mix_running;
  const bool media_busy = is_media_busy_for_ww(hw);
  const bool alert_or_tool_busy = is_alert_or_tool_busy_for_ww(true);
  const bool sys_busy = rs.nav.is_hibernating || rs.nav.ota_in_progress ||
                        !hw.wifi_connected || (!boot_sync_settled_for_audio() && (now_ms < 12000U));
  return wake_word_should_run(
      pref_wake_word_mode_cstr(), rs.hw_usb_connected, va_busy, media_busy,
      alert_or_tool_busy, sys_busy);
}

bool should_audio_codecs_standby(bool usb_connected, bool local_audio_busy) noexcept {
  if (local_audio_busy) return false;
  const auto &p = persisted_prefs();
  if (p.bedtime_active && p.bedtime_mute_wake_word) return true;
  const std::string_view ww_mode = pref_wake_word_mode_cstr(p);
  const bool ww_active = (ww_mode == "Always On") || (ww_mode == "Docked Only" && usb_connected);
  return !ww_active;
}

AudioHwSnapshot capture_audio_hw_snapshot() noexcept {
  AudioHwSnapshot hw{};
  if (runtime_state().audio.fill_hw_snapshot != nullptr) {
    runtime_state().audio.fill_hw_snapshot(&hw);
  }
  return hw;
}

AudioHwDesiredState resolve_audio_hw_state(uint32_t now_ms,
                                           const AudioHwSnapshot &hw,
                                           int hint_flags) noexcept {
  const auto &rs = runtime_state();
  const bool hibernating = rs.nav.is_hibernating;
  const bool alert_ringing = rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active;
  const bool any_dictation = cal_dictation_active(rs) || broadcast_dictation_active(rs) ||
                             remote_dictation_active(rs);
  const bool cam_ptt = cam_intercom_ptt_active();
  const bool cam_listen = cam_call_active() || cam_listen_active();
  const bool force_capture = (hint_flags & kHwHintCaptureMute) != 0;
  const bool force_speaker = (hint_flags & kHwHintForceSpeaker) != 0;
  const bool chime_hint = (hint_flags & kHwHintAlertChimeVol) != 0;
  const bool chime_active = rs.alert.chime_active || chime_hint;
  const bool voice_hint = (hint_flags & kHwHintVoiceVol) != 0;
  const bool slow_unduck = (hint_flags & kHwHintSlowUnduck) != 0;
  const bool force_mute = (hint_flags & kHwHintForceMute) != 0;
  const bool force_dma_mute =
      ((hint_flags & kHwHintDmaMute) != 0) || audio_arbitrator().dma_drain_mute_active(now_ms);

  const bool tts_or_ann =
      rs.voice.tts_received || hw.mp_announcing || hw.ann_mix_running || voice_hint;
  const bool sfx_or_sound = hw.sound_player_playing || hw.snd_mix_running || chime_active;
  const bool va_capturing =
      !alert_ringing &&
      (force_capture ||
       ((rs.voice.active || (hw.va_running && !rs.voice.wake_word_verifying) || any_dictation || cam_ptt) &&
        !tts_or_ann));
  const auto echo_st = audio_arbitrator().echo_stage();
  const bool echo_draining_spk =
      !alert_ringing &&
      (echo_st == EchoGateStage::DrainSources || echo_st == EchoGateStage::QuietSpeaker) &&
      (hw.phys_spk_buffered || hw.ann_mix_running || hw.snd_mix_running);
  const bool speaker_needed =
      alert_ringing || sfx_or_sound || tts_or_ann || hw.mp_playing || hw.media_mix_running ||
      cam_listen || (rs.nav.active_game > 0) || force_speaker;

  AudioHwDesiredState out{};
  out.speaker_path_on =
      !hibernating && !force_mute && ((!va_capturing && speaker_needed) || echo_draining_spk);
  out.dac_muted = hibernating || !out.speaker_path_on || force_dma_mute;
  out.media_ducked =
      !hibernating && (alert_ringing || chime_active || rs.voice.active || tts_or_ann || cam_listen || va_capturing);
  out.duck_duration_ms =
      out.media_ducked ? ((alert_ringing || chime_active) ? 50U : 100U) : (slow_unduck ? 1000U : 200U);
  out.mic_muted = !hibernating && (audio_arbitrator().echo_gate_active() ||
                                   (rs.voice.active && (hw.mp_announcing || hw.ann_mix_running)));
  out.mww_should_run =
      !hibernating && !force_capture && !force_speaker && should_wake_word_run(now_ms, hw);

  const bool local_audio_busy =
      out.speaker_path_on || out.mww_should_run || va_capturing || alert_ringing ||
      sfx_or_sound || tts_or_ann || hw.va_running || hw.mww_running || hw.mic_running ||
      hw.phys_spk_running || hw.phys_spk_buffered || hw.mp_playing || hw.sendspin_playing ||
      hw.media_mix_running || cam_listen || cam_ptt || any_dictation || (rs.nav.active_game > 0);
  out.codecs_standby = !hibernating && should_audio_codecs_standby(rs.hw_usb_connected, local_audio_busy);
  out.volume_mode_hint = chime_active ? 2 : (voice_hint ? 1 : 0);
  return out;
}

Audio1sSupervisorActions Audio1sSupervisorController::step_1s(
    uint32_t now_ms, const AudioHwSnapshot &hw) noexcept {
  Audio1sSupervisorActions act{};
  const auto &rs = runtime_state();

  const bool phys_audio_running = hw.phys_spk_running || hw.phys_spk_buffered || hw.mic_running;
  const bool phys_audio_just_stopped = prev_phys_audio_running_ && !phys_audio_running;
  prev_phys_audio_running_ = phys_audio_running;

  const bool game_active = rs.nav.active_game > 0;
  const bool game_just_stopped = prev_game_active_ && !game_active;
  prev_game_active_ = game_active;

  if (!ww_model_initialized_ && (boot_sync_settled_for_audio() || now_ms > 12000U) && hw.wifi_connected) {
    ww_model_initialized_ = true;
    act.init_ww = true;
  } else if (audio_codec_wake_retry_pending()) {
    act.sync_ww = true;
  } else if (!rs.voice.active && !rs.voice.wake_word_verifying && !rs.voice.tts_received) {
    if (phys_audio_just_stopped || game_just_stopped ||
        ((boot_sync_settled_for_audio() || now_ms > 12500U) && (should_wake_word_run(now_ms, hw) != hw.mww_running))) {
      act.sync_ww = true;
    }
  }

  // Voice Assistant stuck-open watchdog (auto-recovers mic/speaker if HA drops >35s).
  if (rs.voice.active || rs.voice.wake_word_verifying || rs.voice.tts_received ||
      is_any_dictation_or_ptt_active() || !rs.voice.status_text.empty()) {
    if (va_stuck_since_ms_ == 0U) {
      va_stuck_since_ms_ = (now_ms == 0U) ? 1U : now_ms;
    } else if ((now_ms - va_stuck_since_ms_ > 35000U) &&
               !hw.va_running && !hw.ann_mix_running) {
      ESP_LOGW("va", "Voice Assistant watchdog triggered (>35s idle): resetting session & mic");
      va_stuck_since_ms_ = 0U;
      act.cancel_va_watchdog = true;
    }
  } else {
    va_stuck_since_ms_ = 0U;
  }

  return act;
}

Audio1sSupervisorController &audio_1s_supervisor() noexcept {
  static Audio1sSupervisorController inst{};
  return inst;
}

bool is_any_dictation_or_ptt_active() noexcept {
  const auto &rs = runtime_state();
  return cam_intercom_ptt_active() || cal_dictation_active(rs) ||
         broadcast_dictation_active(rs) || remote_dictation_active(rs);
}

bool should_pause_music_for_va(bool local_mp_playing) noexcept {
  const auto &rs = runtime_state();
  if (is_any_dictation_or_ptt_active() || rs.voice.resume_music_after) return false;
  return local_mp_playing ||
         (!rs.music.active_speaker_entity.empty() && media_state().state == "playing");
}

VaListeningDictationOutcome handle_va_listening_dictation_ui(uint32_t now_ms) {
  auto &rs = runtime_state();
  if (cam_intercom_ptt_active()) {
    rs.voice.intercom_turn = true;
    audio_session().note_va_phase(AudioSessionPhase::DoorbellIntercom);
    rs.voice.status_text.clear();
    cam_intercom_status() = "CALL • SPEAK NOW";
    return {true, true};
  }
  if (cal_dictation_active(rs)) {
    rs.voice.status_text.clear();
    rs.cal.feedback_text = "Listening — speak now...";
    rs.cal.feedback_ms = now_ms;
    return {true, false};
  }
  if (broadcast_dictation_active(rs)) {
    rs.voice.status_text.clear();
    rs.intercom.broadcast_feedback = "Listening...";
    rs.intercom.broadcast_feedback_ms = now_ms;
    return {true, false};
  }
  if (remote_dictation_active(rs)) {
    rs.voice.status_text.clear();
    rs.remote.action_feedback = "Listening...";
    rs.remote.feedback_timer = now_ms;
    return {true, false};
  }
  return {false, false};
}

bool handle_va_vad_dictation_ui(bool vad_start, uint32_t now_ms) {
  auto &rs = runtime_state();
  rs.voice.vad_active = vad_start;
  if (cam_intercom_ptt_active()) {
    cam_intercom_status() = vad_start ? "CAPTURING VOICE..." : "PROCESSING AUDIO...";
    return true;
  }
  if (cal_dictation_active(rs)) {
    rs.cal.feedback_text = vad_start ? "Capturing voice..." : "Transcribing...";
    rs.cal.feedback_ms = now_ms;
    return true;
  }
  if (broadcast_dictation_active(rs)) {
    rs.intercom.broadcast_feedback = vad_start ? "Capturing voice..." : "Transcribing...";
    rs.intercom.broadcast_feedback_ms = now_ms;
    return true;
  }
  if (remote_dictation_active(rs)) {
    rs.remote.action_feedback = vad_start ? "Capturing voice..." : "Transcribing...";
    rs.remote.feedback_timer = now_ms;
    return true;
  }
  if (vad_start) {
    rs.voice.status_text = "Listening...";
  } else {
    audio_session().note_va_phase(AudioSessionPhase::VaThinking);
    rs.voice.status_text = "Thinking...";
  }
  return false;
}

DictationSttOutcome handle_va_stt_end_dictation(std::string_view stt_text, uint32_t now_ms) {
  auto &rs = runtime_state();
  rs.voice.vad_active = false;
  if (cal_dictation_active(rs)) {
    rs.voice.intercom_turn = false;
    audio_arbitrator().cancel_echo_gate();
    finish_calendar_dictation(stt_text, now_ms);
    return {true, false};
  }
  if (broadcast_dictation_active(rs)) {
    rs.voice.intercom_turn = false;
    audio_arbitrator().cancel_echo_gate();
    if (finish_broadcast_dictation(stt_text, now_ms)) {
      emit_intercom_broadcast(rs.intercom.broadcast_message);
    }
    return {true, false};
  }
  if (remote_dictation_active(rs)) {
    rs.voice.intercom_turn = false;
    audio_arbitrator().cancel_echo_gate();
    if (finish_remote_dictation(stt_text, now_ms)) {
      const int act_slot = resolve_active_remote_slot(rs.remote.active_slot);
      if (!remote_state().slots_summary.empty()) {
        emit_remote_action(act_slot + 1, "send_text", "", nullptr, 0.0f, -1,
                           rs.remote.dictation_text);
      }
    }
    return {true, false};
  }
  if (cam_intercom_ptt_active() || cam_call_active()) {
    intercom_session().finish_ptt_stt(stt_text, now_ms);
    rs.voice.intercom_turn = false;
    return {true, true};
  }
  return {false, false};
}

VaErrorOutcome handle_va_error_state(uint32_t now_ms) {
  auto &rs = runtime_state();
  audio_arbitrator().cancel_echo_gate();
  rs.voice.wake_word_verifying = false;
  if (is_any_dictation_or_ptt_active()) {
    rs.voice.intercom_turn = false;
    rs.voice.vad_active = false;
    if (cal_dictation_active(rs)) {
      cancel_calendar_dictation("Voice capture failed", now_ms);
      return {false};
    }
    if (broadcast_dictation_active(rs)) {
      cancel_broadcast_dictation("Voice capture failed", now_ms);
      return {false};
    }
    if (remote_dictation_active(rs)) {
      cancel_remote_dictation("Voice capture failed", now_ms);
      return {false};
    }
    intercom_session().resume_listen(now_ms);
    return {true};
  }
  cancel_va_session_state(true);
  audio_session().note_va_phase(AudioSessionPhase::Idle);
  audio_session().set_paused_for_va(false, now_ms);
  rs.voice.was_cancelled = false;
  return {false};
}

bool handle_va_end_dictation_cleanup(uint32_t now_ms) {
  auto &rs = runtime_state();
  rs.voice.intercom_turn = false;
  bool cleaned = false;
  if (cal_dictation_active(rs)) {
    cancel_calendar_dictation("Didn't catch that", now_ms);
    cleaned = true;
  }
  if (broadcast_dictation_active(rs)) {
    cancel_broadcast_dictation("Didn't catch that", now_ms);
    cleaned = true;
  }
  if (remote_dictation_active(rs)) {
    cancel_remote_dictation("Didn't catch that", now_ms);
    cleaned = true;
  }
  if (cam_intercom_ptt_active()) {
    intercom_session().resume_listen(now_ms);
    cleaned = true;
  }
  if (cleaned) {
    audio_arbitrator().cancel_echo_gate();
  }
  return cleaned;
}

bool begin_va_tts_response_state(uint32_t now_ms, bool panel_is_on) noexcept {
  auto &rs = runtime_state();
  rs.voice.wake_word_verifying = false;
  display_lifecycle().disarm_idle();
  bool wake_screen = false;
  if (!rs.voice.active) {
    rs.voice.return_page = rs.nav.gui_page;
    rs.voice.active = true;
    va_display_restore().capture(rs.nav.display_power_state, panel_is_on, now_ms, false);
    if (rs.nav.display_power_state != 0 && persisted_prefs().wake_screen_on_assist) {
      note_wake_reason(WakeReason::VOICE);
      wake_screen = true;
    }
  }
  rs.voice.vad_active = false;
  rs.voice.tts_received = true;
  rs.voice.status_text = "Responding...";
  audio_session().note_va_phase(AudioSessionPhase::VaSpeaking);
  return wake_screen;
}

void finish_alarm_sound_state(bool local_mp_playing) noexcept {
  if (audio_session().phase() == AudioSessionPhase::AlertRinging) {
    audio_session().note_va_phase(local_mp_playing ? AudioSessionPhase::MusicPlaying
                                                   : AudioSessionPhase::Idle);
  }
}

void begin_va_wake_word_verify_state(uint32_t now_ms) noexcept {
  auto &rs = runtime_state();
  audio_arbitrator().cancel_echo_gate();
  request_radio_boost(now_ms, 15000U);
  rs.voice.wake_word_verifying = true;
  rs.voice.tts_received = false;
}

void finish_va_wake_word_rejected_state() noexcept {
  auto &rs = runtime_state();
  audio_arbitrator().cancel_echo_gate();
  rs.voice.wake_word_verifying = false;
  rs.voice.last_detected_wake_word.clear();
  radio_boost_until_ms() = 0U;
}

bool begin_va_session_state(uint32_t now_ms, bool panel_is_on, bool mark_active) noexcept {
  auto &rs = runtime_state();
  rs.voice.wake_word_verifying = false;
  audio_arbitrator().cancel_echo_gate();
  request_radio_boost(now_ms, 15000U);
  va_display_restore().capture(rs.nav.display_power_state, panel_is_on, now_ms, true);
  bool wake_screen = false;
  if (rs.nav.display_power_state != 0 || !panel_is_on) {
    if (persisted_prefs().wake_screen_on_assist) {
      note_wake_reason(WakeReason::VOICE);
      wake_screen = true;
    }
  } else {
    display_lifecycle().note_activity(now_ms);
  }
  if (mark_active && !rs.voice.active) {
    rs.voice.return_page = rs.nav.gui_page;
    rs.voice.active = true;
  }
  rs.voice.tts_received = false;
  return wake_screen;
}

bool finish_va_tts_drain_state() noexcept {
  auto &rs = runtime_state();
  log_audio_profile("VA_DRAIN_FINISH");
  audio_arbitrator().cancel_echo_gate();
  audio_arbitrator().cancel_media_idle_debounce();
  const bool was_va_session = rs.voice.active;
  rs.voice.wake_word_verifying = false;
  rs.voice.vad_active = false;
  rs.voice.status_text.clear();
  rs.voice.tts_received = false;
  rs.voice.active = false;
  audio_session().note_va_phase(AudioSessionPhase::Idle);
  if (was_va_session) {
    rs.nav.gui_page = rs.voice.return_page;
  }
  radio_boost_until_ms() = 0U;
  return rs.nav.gui_page == PageId::MUSIC;
}

bool should_drain_va_on_media_idle() noexcept {
  return runtime_state().voice.tts_received;
}

bool should_abort_va_drain_teardown(bool va_running, bool va_start_pending) noexcept {
  return va_running || va_start_pending || runtime_state().voice.wake_word_verifying;
}

bool preempt_va_for_alert_state(uint32_t now_ms, bool va_running) noexcept {
  auto &rs = runtime_state();
  audio_arbitrator().cancel_echo_gate();
  audio_arbitrator().cancel_media_idle_debounce();
  audio_arbitrator().cancel_announce_stall_check();
  audio_arbitrator().clear_dma_drain_mute();
  audio_session().preempt_for_alert(now_ms);
  audio_session().set_paused_for_va(false, now_ms);
  va_display_restore().armed = false;
  if (cal_dictation_active()) {
    cancel_calendar_dictation("", now_ms);
  }
  if (broadcast_dictation_active()) {
    cancel_broadcast_dictation("", now_ms);
  }
  if (remote_dictation_active()) {
    cancel_remote_dictation("", now_ms);
  }
  if (rs.voice.active || rs.voice.wake_word_verifying || va_running || rs.voice.tts_received ||
      !rs.voice.status_text.empty()) {
    const bool had_ui_session = rs.voice.active || !rs.voice.status_text.empty() || rs.voice.tts_received;
    rs.voice.intercom_turn = false;
    rs.voice.was_cancelled = true;
    rs.voice.wake_word_verifying = false;
    rs.voice.status_text.clear();
    rs.voice.tts_received = false;
    rs.voice.vad_active = false;
    rs.voice.active = false;
    if (had_ui_session && rs.voice.return_page >= 0) {
      rs.nav.gui_page = rs.voice.return_page;
    }
    radio_boost_until_ms() = 0U;
    return true;
  }
  return false;
}

void cancel_va_session_state(bool clear_radio_boost) noexcept {
  auto &rs = runtime_state();
  audio_arbitrator().cancel_echo_gate();
  audio_arbitrator().cancel_media_idle_debounce();
  audio_arbitrator().cancel_announce_stall_check();
  audio_arbitrator().clear_dma_drain_mute();
  if (!clear_radio_boost) {
    audio_session().note_va_phase(AudioSessionPhase::Idle);
  }
  const bool had_ui_session = rs.voice.active || !rs.voice.status_text.empty() || rs.voice.tts_received;
  rs.voice.intercom_turn = false;
  rs.voice.was_cancelled = true;
  rs.voice.wake_word_verifying = false;
  rs.voice.status_text.clear();
  rs.voice.tts_received = false;
  rs.voice.vad_active = false;
  rs.voice.active = false;
  if (had_ui_session && rs.voice.return_page >= 0) {
    rs.nav.gui_page = rs.voice.return_page;
  }
  if (clear_radio_boost) {
    radio_boost_until_ms() = 0U;
  }
}

bool can_finish_media_idle(const AudioHwSnapshot &hw) noexcept {
  const auto &rs = runtime_state();
  return !hw.mp_playing &&
         !hw.mp_announcing &&
         !hw.sendspin_playing &&
         !hw.media_mix_running &&
         !hw.sound_player_playing &&
         !hw.snd_mix_running &&
         !hw.phys_spk_running &&
         !hw.phys_spk_buffered &&
         !rs.alert.chime_active &&
         !hw.va_running &&
         !rs.voice.active &&
         !rs.voice.wake_word_verifying &&
         !rs.voice.tts_received &&
         !hw.ann_mix_running &&
         !cam_call_active() &&
         !cam_listen_active() &&
         !rs.alarms.ringing &&
         !rs.timers.ringing &&
         !rs.alarms.find_my_active &&
         (rs.nav.active_game == 0);
}

MediaIdleFinishActions apply_media_idle_finish_state(uint32_t now_ms) noexcept {
  auto &rs = runtime_state();
  audio_arbitrator().clear_explicit_pause();
  audio_session().note_local_playback_stopped();
  MediaIdleFinishActions act{};
  display_lifecycle().on_standby_idle_anchor(
      now_ms, rs.nav.display_power_state, rs.hw_usb_connected, rs.nav.sleep_start_time);
  const auto &ac = area_ctx_state();
  if (rs.nav.display_power_state == 0 &&
      !ac.wallpaper_url.empty() &&
      ac.wallpaper_url != rs.music.loaded_wallpaper_url) {
    act.fetch_wallpaper = true;
  }
  return act;
}

bool prepare_pause_all_music_for_va(bool local_mp_playing, uint32_t now_ms) noexcept {
  auto &rs = runtime_state();
  const auto &ms = media_state();
  const bool remote_active =
      (!rs.music.active_speaker_entity.empty() && !ms.is_local && (ms.state == "playing"));
  if (local_mp_playing || remote_active) {
    rs.voice.resume_music_after = true;
    audio_session().set_paused_for_va(true, now_ms);
  }
  ESP_LOGD("audio", "pause_all_music: local=%d, remote=%d -> va_resume_music_after=%d",
           local_mp_playing ? 1 : 0, remote_active ? 1 : 0, rs.voice.resume_music_after ? 1 : 0);
  return rs.voice.resume_music_after;
}

ResumeMusicBranch prepare_resume_music_after_va(bool local_mp_playing, uint32_t now_ms) noexcept {
  auto &rs = runtime_state();
  auto set_res = [&](ResumeMusicBranch b) noexcept {
    audio_session().set_last_resume_branch(b);
    return b;
  };
  if (rs.alarms.ringing || rs.timers.ringing || rs.alarms.find_my_active) {
    return set_res(ResumeMusicBranch::RingingAbort);
  }
  if (rs.voice.resume_music_after) {
    audio_arbitrator().arm_media_idle_debounce(now_ms, AudioPathArbitrator::kVaResumeMusicGraceMs);
    rs.voice.resume_music_after = false;
    audio_session().set_play_intent(MusicPlayIntent::AutoResumeAfterVa, now_ms);
    audio_session().set_paused_for_va(false, now_ms);
    ESP_LOGD("audio", "resume_music_after_va: restoring playback for %s (cancelled=%d)",
             rs.music.active_speaker_entity.c_str(), rs.voice.was_cancelled ? 1 : 0);
    if (!rs.music.active_speaker_entity.empty() && !media_state().is_local) {
      rs.voice.was_cancelled = false;
      emit_media_command("play");
      return set_res(ResumeMusicBranch::ResumeRemote);
    }
    return set_res(ResumeMusicBranch::ResumeLocal);
  }
  audio_session().set_paused_for_va(false, now_ms);
  rs.voice.was_cancelled = false;
  if (local_mp_playing) {
    return set_res(ResumeMusicBranch::RestoreActiveLocal);
  }
  if (!cam_call_active() && !cam_listen_active()) {
    return set_res(ResumeMusicBranch::IdleMute);
  }
  return set_res(ResumeMusicBranch::IdleNoMute);
}

bool begin_dictation_session_state(DictationTarget target, bool va_ready, uint32_t now_ms) {
  if (!va_ready) {
    if (target == DictationTarget::Broadcast) {
      cancel_broadcast_dictation("Assist pipeline offline", now_ms);
    } else if (target == DictationTarget::Remote) {
      cancel_remote_dictation("Assist pipeline offline", now_ms);
    } else {
      cancel_calendar_dictation("Assist pipeline offline", now_ms);
    }
    return false;
  }
  runtime_state().voice.intercom_turn = true;
  request_radio_boost(now_ms, 12000U);
  return true;
}

}  // namespace latter_core
