#pragma once

// ==============================================================================
// Latter Core Audio Router, Path Arbitrator, Intercom & Session Controllers
// (include/audio_router.h + components/latter_core/audio_session.cpp)
// ==============================================================================

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#ifdef USE_I2C
#include "esphome/components/i2c/i2c_bus.h"
#endif

#include "hal/hal_drivers.h"
#include "hal_manifest.h"
#include "latter_prof.h"

namespace latter_core {

#ifdef USE_ESP32
std::atomic<uint32_t> &echo_last_loud_ms();
std::atomic<bool> &echo_meter_active();
#else
inline std::atomic<uint32_t> &echo_last_loud_ms() {
  static std::atomic<uint32_t> last{0};
  return last;
}
inline std::atomic<bool> &echo_meter_active() {
  static std::atomic<bool> active{false};
  return active;
}
#endif

inline constexpr int64_t kEchoLoudMeanSquare = 33LL * 33LL;

// Alignment-safe, zero-UB PCM16 acoustic echo meter (fast no-op outside active echo-gate window).
inline void echo_meter_feed(std::span<const uint8_t> pcm_bytes) noexcept {
  if (!echo_meter_active().load(std::memory_order_relaxed)) return;
  const size_t n = pcm_bytes.size() / sizeof(int16_t);
  if (n == 0) return;
  int64_t acc = 0;
  for (size_t i = 0; i < n; ++i) {
    int16_t sample = 0;
    std::memcpy(&sample, pcm_bytes.data() + i * sizeof(int16_t), sizeof(int16_t));
    const int32_t s32 = static_cast<int32_t>(sample);
    acc += static_cast<int64_t>(s32) * static_cast<int64_t>(s32);
  }
  if (acc / static_cast<int64_t>(n) > kEchoLoudMeanSquare) {
    echo_last_loud_ms().store(hal_millis_now(), std::memory_order_relaxed);
  }
}

inline void echo_meter_feed(const uint8_t *data, size_t len) noexcept {
  if (data != nullptr && len > 0) {
    echo_meter_feed(std::span<const uint8_t>(data, len));
  }
}

// ------------------------------------------------------------------------------
// Zero-Allocation constexpr STT Local Media Stop/Pause Matcher
// ------------------------------------------------------------------------------
enum class LocalVoiceMediaCmd : uint8_t {
  None = 0,
  PauseOrStop = 1,
};

constexpr char norm_stt_ascii_char(char c) noexcept {
  if (c >= 'A' && c <= 'Z') return static_cast<char>(c - 'A' + 'a');
  if (c == '.' || c == ',' || c == '!' || c == '?' ||
      c == '\t' || c == '\r' || c == '\n') {
    return ' ';
  }
  return c;
}

constexpr std::string_view trim_stt_utterance(std::string_view sv) noexcept {
  while (!sv.empty() && norm_stt_ascii_char(sv.front()) == ' ') sv.remove_prefix(1);
  while (!sv.empty() && norm_stt_ascii_char(sv.back()) == ' ') sv.remove_suffix(1);
  return sv;
}

constexpr bool stt_equals_norm(std::string_view sv, std::string_view lower_target) noexcept {
  if (sv.size() != lower_target.size()) return false;
  for (size_t i = 0; i < sv.size(); ++i) {
    if (norm_stt_ascii_char(sv[i]) != lower_target[i]) return false;
  }
  return true;
}

constexpr bool stt_contains_norm(std::string_view hay, std::string_view lower_needle) noexcept {
  if (lower_needle.empty() || hay.size() < lower_needle.size()) return false;
  const size_t limit = hay.size() - lower_needle.size();
  for (size_t pos = 0; pos <= limit; ++pos) {
    bool ok = true;
    for (size_t j = 0; j < lower_needle.size(); ++j) {
      if (norm_stt_ascii_char(hay[pos + j]) != lower_needle[j]) {
        ok = false;
        break;
      }
    }
    if (ok) return true;
  }
  return false;
}

constexpr LocalVoiceMediaCmd match_local_media_voice_cmd(std::string_view stt_text) noexcept {
  const std::string_view utt = trim_stt_utterance(stt_text);
  if (utt.empty()) return LocalVoiceMediaCmd::None;

  if (stt_equals_norm(utt, "pause") || stt_equals_norm(utt, "stop")) {
    return LocalVoiceMediaCmd::PauseOrStop;
  }

  const bool mentions_media = stt_contains_norm(utt, "music") ||
                              stt_contains_norm(utt, "speaker") ||
                              stt_contains_norm(utt, "audio") ||
                              stt_contains_norm(utt, "song") ||
                              stt_contains_norm(utt, "track") ||
                              stt_contains_norm(utt, "player") ||
                              stt_contains_norm(utt, "playing") ||
                              stt_contains_norm(utt, "playback");
  if (mentions_media &&
      (stt_contains_norm(utt, "pause") ||
       stt_contains_norm(utt, "stop") ||
       stt_contains_norm(utt, "turn off"))) {
    return LocalVoiceMediaCmd::PauseOrStop;
  }
  return LocalVoiceMediaCmd::None;
}

inline bool wake_word_should_run(std::string_view ww_mode,
                                 bool usb_on,
                                 bool va_busy,
                                 bool media_busy,
                                 bool alert_or_tool_busy,
                                 bool sys_busy) noexcept {
  const bool mode_allowed = (ww_mode == "always_on") ||
                            (ww_mode == "docked_only" && usb_on);
  return mode_allowed && !va_busy && !media_busy && !alert_or_tool_busy && !sys_busy;
}

// Tracks an in-flight MicroWakeWord::start() request until MicroWakeWord::loop() transitions
// state_ from STOPPED to STARTING/DETECTING, preventing duplicate start() warnings on re-entrant
// sync_audio_hw() calls within the same main-loop turn.
struct MwwStartGuard {
  bool pending{false};
  uint32_t started_ms{0U};
  static constexpr uint32_t kPendingTimeoutMs = 500U;

  bool can_start(bool hw_running, uint32_t now_ms) noexcept {
    if (hw_running) {
      pending = false;
      return false;
    }
    if (pending && (monotonic_elapsed_ms(now_ms, started_ms) < kPendingTimeoutMs)) {
      return false;
    }
    pending = false;
    return true;
  }

  void note_started(uint32_t now_ms) noexcept {
    pending = true;
    started_ms = now_ms;
  }

  void clear() noexcept { pending = false; }
};

// Preserves an already-queued AudioHwCont continuation when a housekeeping sync_audio_hw(kHwHintNone)
// arrives while the audio HW FSM is waiting on speaker/PA/mic settle.
template <typename ContT>
inline constexpr ContT merge_audio_hw_cont(ContT current, ContT incoming, ContT none_val) noexcept {
  return (incoming != none_val) ? incoming : current;
}

// Must match volume_min / volume_max of latter_media_player & latter_sound_player
// (single-sourced from latter_core.audio.dac_vol_{min,max} in components/latter_core/__init__.py).
// ES8311 REG32 is 0.5 dB/step linear-in-dB (0x00=-95.5 dB, 0xBF=191/255=0.75=0.0 dB unity,
// 0xFF=+32.0 dB; 127.5 dB full register span). Default 0.48..0.80 (-34.5..+6.5 dB) with a
// Sendspin/Sonos perceptual v^1.5 amplitude taper gives natural micro-speaker loudness from
// 5% whisper (-27.5 dB) through 60% default (0.0 dB unity) to 100% peak output (+6.5 dB).
inline constexpr float kMediaVolumeMin =
    static_cast<float>(LATTER_AUDIO_DAC_VOL_MIN_PM) / 1000.0f;
inline constexpr float kMediaVolumeMax =
    static_cast<float>(LATTER_AUDIO_DAC_VOL_MAX_PM) / 1000.0f;
// Voice/TTS tracks media_dac_volume() 1:1 (matching normalized media and neural TTS loudness
// without an artificial boost jump), floored at 14.0 dB below kMediaVolumeMax (0.69 at 0.80 max)
// when muted/whisper-quiet and capped at kMediaVolumeMax.
inline constexpr float kVoiceFloorDacVolume =
    ((kMediaVolumeMax - 0.11f) < kMediaVolumeMin)
        ? kMediaVolumeMin
        : (kMediaVolumeMax - 0.11f);
inline constexpr float kFindMyDacVolume = kMediaVolumeMax;

// Smooth perceptual Sendspin/Sonos amplitude taper (amp = a_min + (1 - a_min) * v^1.5)
// mapped directly into ES8311 REG32 dB steps across [kMediaVolumeMin, kMediaVolumeMax].
inline float media_dac_volume(float player_volume) noexcept {
  if (!std::isfinite(player_volume)) player_volume = 0.60f;
  if (player_volume <= 0.005f) return 0.0f;
  const float v = std::clamp(player_volume, 0.0f, 1.0f);
  const float span_db = (kMediaVolumeMax - kMediaVolumeMin) * 127.5f;
  const float a_min = std::pow(10.0f, -span_db / 20.0f);
  const float amp = a_min + (1.0f - a_min) * (v * std::sqrt(v));
  const float db = 20.0f * std::log10(amp);
  return std::clamp(kMediaVolumeMax + db / 127.5f, kMediaVolumeMin, kMediaVolumeMax);
}

// Decoupled alert/chime/alarm level (music is already ducked -50 dB during chimes/alarms):
// maps alert_volume (20..100%) directly onto the perceptual [kMediaVolumeMin, kMediaVolumeMax] curve.
inline float alarm_output_volume(float alert_vol_pct) noexcept {
  const float a = std::isfinite(alert_vol_pct) && alert_vol_pct > 0.0f
                      ? std::clamp(alert_vol_pct, 20.0f, 100.0f)
                      : 80.0f;  // matches kPrefDefaultAlertVolume
  return std::clamp(media_dac_volume(a / 100.0f), kMediaVolumeMin, kMediaVolumeMax);
}

inline float voice_output_volume(float media_volume) noexcept {
  return std::clamp(media_dac_volume(media_volume), kVoiceFloorDacVolume, kMediaVolumeMax);
}

// True only when switching from music to a chime/alarm or voice announcement requires a > ~2 dB
// upward ES8311 DAC boost jump (avoids unnecessary 300 ms pre-mute when music is already loud).
inline bool needs_pre_boost_dma_drain_mute(float media_vol_0_to_1,
                                           float alert_vol_pct,
                                           bool is_chime_or_alarm) noexcept {
  const float cur_dac = media_dac_volume(media_vol_0_to_1);
  const float target_dac =
      is_chime_or_alarm ? alarm_output_volume(alert_vol_pct) : voice_output_volume(media_vol_0_to_1);
  return (target_dac - cur_dac) > 0.015f;
}

struct AudioOutputVolumeInputs {
  float media_volume{0.60f};
  float alert_volume_pct{80.0f};
  bool find_my_active{false};
  bool alarm_or_timer_ringing{false};
  bool alert_chime_active{false};
  bool voice_output_active{false};
};

// Single canonical hardware DAC output-volume resolver:
//   Find My (kMediaVolumeMax, +6.5 dB) > Alarm/Timer/AlertChime (alert_volume) > Voice/TTS (1:1 media, -14 dB floor) > Media/GameSFX/CamListen.
inline float resolve_output_dac_volume(const AudioOutputVolumeInputs &in) noexcept {
  if (in.find_my_active) return kFindMyDacVolume;
  if (in.alarm_or_timer_ringing || in.alert_chime_active) {
    return alarm_output_volume(in.alert_volume_pct);
  }
  if (in.voice_output_active) {
    return voice_output_volume(in.media_volume);
  }
  return media_dac_volume(in.media_volume);
}

// ------------------------------------------------------------------------------
// AudioSessionController: VA/Music Play-Intent & 5-Minute Pause Visibility FSM
// ------------------------------------------------------------------------------
enum class AudioSessionPhase : uint8_t {
  Idle = 0,
  WakeWordArmed = 1,
  VaListening = 2,
  VaThinking = 3,
  VaSpeaking = 4,
  VaEchoCooldown = 5,
  MusicPlaying = 6,
  MusicPausedRecent = 7,
  AlertRinging = 8,
  DoorbellIntercom = 9,
};

enum class MusicPlayIntent : uint8_t {
  ExternalOrUserExplicit = 0,
  AutoResumeAfterVa = 1,
  HomeQuickToggle = 2,
  TrackAdvanceOrSeek = 3,
};

enum class ResumeMusicBranch : uint8_t {
  RingingAbort = 0,
  ResumeRemote = 1,
  ResumeLocal = 2,
  RestoreActiveLocal = 3,
  IdleMute = 4,
  IdleNoMute = 5,
};

struct AudioSessionController {
  static constexpr uint32_t kRecentPausedMusicTimeoutMs = 300000U;
  static constexpr uint32_t kPlayIntentWindowMs = 10000U;

  void reset();
  void set_play_intent(MusicPlayIntent intent, uint32_t now_ms) noexcept;
  MusicPlayIntent active_play_intent(uint32_t now_ms) const noexcept;
  void note_local_playback_stopped() noexcept;

  bool should_auto_open_music_page(int current_gui_page,
                                   bool home_screen_enabled,
                                   int start_screen_page,
                                   bool alert_or_ringing,
                                   uint32_t now_ms,
                                   bool ota_or_hibernating = false) noexcept;

  void note_media_state_observation(bool is_effectively_playing,
                                    bool is_paused_state,
                                    std::string_view speaker_id,
                                    std::string_view area_id,
                                    uint32_t now_ms);

  void set_paused_for_va(bool v, uint32_t now_ms) noexcept;
  void clear_paused_music() noexcept;

  bool is_music_visible_on_home_activity(bool is_effectively_playing,
                                         bool is_paused_state,
                                         bool has_title,
                                         uint32_t now_ms) const noexcept;

  uint32_t paused_music_expiry_due_ms(uint32_t now_ms) const noexcept;
  void note_va_phase(AudioSessionPhase p) noexcept { phase_ = p; }
  void preempt_for_alert(uint32_t now_ms) noexcept;
  AudioSessionPhase phase() const noexcept { return phase_; }
  ResumeMusicBranch last_resume_branch() const noexcept { return last_resume_branch_; }
  void set_last_resume_branch(ResumeMusicBranch b) noexcept { last_resume_branch_ = b; }

 private:
  AudioSessionPhase phase_ = AudioSessionPhase::Idle;
  MusicPlayIntent play_intent_ = MusicPlayIntent::ExternalOrUserExplicit;
  ResumeMusicBranch last_resume_branch_ = ResumeMusicBranch::IdleNoMute;
  uint32_t intent_set_ms_ = 0U;
  uint32_t last_live_pause_ms_ = 0U;
  std::string last_speaker_id_{};
  std::string last_area_id_{};
  bool initialized_ = false;
  bool was_playing_ = false;
  bool paused_for_va_ = false;
  bool session_active_playback_ = false;
};

AudioSessionController &audio_session() noexcept;

// ------------------------------------------------------------------------------
// AudioPathArbitrator: Deterministic Echo-Gate, Media Idle Debounce, Pause Settle
// & 6s Announcement Stall Watchdog (replaces mode: restart delay/wait_until YAML)
// ------------------------------------------------------------------------------
enum class EchoGateStage : uint8_t {
  Inactive = 0,
  DrainSources = 1,
  QuietSpeaker = 2,
  SettleUnmute = 3,
};

struct AudioArbitratorInputs {
  bool ann_has_buffered{false};
  bool snd_has_buffered{false};
  bool phys_spk_has_buffered{false};
  bool media_mixer_running{false};
  bool mp_announcing{false};
};

struct AudioArbitratorActions {
  bool mute_speaker_path{false};
  bool unmute_mic{false};
  bool run_media_idle_finish{false};
  bool log_announce_stall{false};
  bool clear_expired_dma_mute{false};
};

class AudioPathArbitrator {
 public:
  using HostDriverFn = void (*)(uint32_t now_ms);

  static constexpr uint32_t kDefaultMediaIdleDebounceMs = 1200U;
  static constexpr uint32_t kTrackAdvanceGraceMs = 3000U;
  static constexpr uint32_t kVaResumeMusicGraceMs = 2500U;
  static constexpr uint32_t kExplicitPauseFastIdleWindowMs = 2000U;
  static constexpr uint32_t kPauseSettleTimeoutMs = 500U;
  static constexpr uint32_t kAnnounceStallTimeoutMs = 6000U;
  static constexpr uint32_t kEchoQuietSpeakerTimeoutMs = 500U;
  static constexpr uint32_t kEchoQuietSilenceGapMs = 100U;
  static constexpr uint32_t kEchoSettleUnmuteMs = 30U;

  void reset() noexcept;
  void bind_host_driver(HostDriverFn fn) noexcept { host_driver_ = fn; }

  void arm_echo_gate(uint32_t now_ms, uint32_t source_timeout_ms = 1500U) noexcept;
  void cancel_echo_gate() noexcept;
  EchoGateStage echo_stage() const noexcept { return echo_stage_; }
  bool echo_gate_active() const noexcept { return echo_stage_ != EchoGateStage::Inactive; }

  void arm_media_idle_debounce(uint32_t now_ms, uint32_t delay_ms = 0U) noexcept;
  void cancel_media_idle_debounce() noexcept;
  void arm_media_pause_settle(uint32_t now_ms) noexcept;
  void clear_explicit_pause() noexcept { explicit_pause_ms_ = 0U; }
  bool in_explicit_pause_window(uint32_t now_ms) const noexcept {
    return explicit_pause_ms_ != 0U &&
           monotonic_elapsed_ms(now_ms, explicit_pause_ms_) <= kExplicitPauseFastIdleWindowMs;
  }
  bool media_idle_debounce_active() const noexcept {
    return idle_debounce_start_ms_ != 0U || pause_settle_start_ms_ != 0U;
  }

  void arm_announce_stall_check(uint32_t now_ms) noexcept;
  void cancel_announce_stall_check() noexcept;

  void arm_dma_drain_mute(uint32_t now_ms, uint32_t duration_ms = 400U) noexcept {
    dma_drain_mute_until_ms_ = non_zero_ms_(now_ms + duration_ms);
  }
  void clear_dma_drain_mute() noexcept { dma_drain_mute_until_ms_ = 0U; }
  bool dma_drain_mute_active(uint32_t now_ms) const noexcept {
    return dma_drain_mute_until_ms_ != 0U &&
           static_cast<int32_t>(dma_drain_mute_until_ms_ - now_ms) > 0;
  }

  bool has_pending_work() const noexcept {
    return echo_stage_ != EchoGateStage::Inactive || idle_debounce_start_ms_ != 0U ||
           pause_settle_start_ms_ != 0U || stall_check_start_ms_ != 0U ||
           dma_drain_mute_until_ms_ != 0U;
  }

  bool needs_fast_loop() const noexcept {
    return echo_stage_ != EchoGateStage::Inactive || pause_settle_start_ms_ != 0U;
  }

  AudioArbitratorActions step(uint32_t now_ms, const AudioArbitratorInputs &in) noexcept;

  void poll_loop(uint32_t now_ms) {
    if (has_pending_work() && host_driver_ != nullptr) {
      host_driver_(now_ms);
    }
  }

 private:
  static constexpr uint32_t non_zero_ms_(uint32_t t) noexcept { return (t == 0U) ? 1U : t; }

  HostDriverFn host_driver_{nullptr};
  EchoGateStage echo_stage_{EchoGateStage::Inactive};
  uint32_t echo_stage_start_ms_{0U};
  uint32_t echo_source_timeout_ms_{1500U};
  uint32_t idle_debounce_start_ms_{0U};
  uint32_t idle_debounce_delay_ms_{kDefaultMediaIdleDebounceMs};
  uint32_t pause_settle_start_ms_{0U};
  uint32_t explicit_pause_ms_{0U};
  uint32_t stall_check_start_ms_{0U};
  uint32_t dma_drain_mute_until_ms_{0U};
};

AudioPathArbitrator &audio_arbitrator() noexcept;

// ------------------------------------------------------------------------------
// IntercomSessionController: Unified Device/Area/Doorbell Two-Way Audio FSM
// ------------------------------------------------------------------------------
enum class IntercomPhase : uint8_t {
  Idle = 0,
  RingingOut = 1,
  RingingIn = 2,
  LiveListenOnly = 3,
  TwoWayActive = 4,
};

class IntercomSessionController {
 public:
  using HostStopHwFn = void (*)(uint32_t now_ms);

  void reset() noexcept;
  void bind_host_stop_hw(HostStopHwFn fn) noexcept { host_stop_hw_ = fn; }

  IntercomPhase phase() const noexcept { return phase_; }

  void call_device(std::string_view target_slug, uint32_t now_ms, bool aec_available);
  void call_area(std::string_view area_id, uint32_t now_ms, bool aec_available);
  void start_listen(uint32_t now_ms);
  void start_call(uint32_t now_ms, bool aec_available);
  void answer_call(uint32_t now_ms, bool aec_available);
  void decline_call(uint32_t now_ms);
  void stop_call(uint32_t now_ms);
  void stop_call_with_hw(uint32_t now_ms);
  void toggle_mute(uint32_t now_ms);
  void set_ptt(bool talking, uint32_t now_ms);
  void send_quick_reply(std::string_view message, uint32_t now_ms);
  void sync_from_call_state(uint32_t now_ms) noexcept;

 private:
  IntercomPhase phase_{IntercomPhase::Idle};
  HostStopHwFn host_stop_hw_{nullptr};
};

IntercomSessionController &intercom_session() noexcept;

// ------------------------------------------------------------------------------
// Compiled C++20 Media Transport, Browse & Speaker Group Actions
// ------------------------------------------------------------------------------
enum class LocalMediaHwAction : uint8_t {
  None = 0,
  PauseLocalPlayer = 1,
  StopLocalMww = 2,
};

// Applies volume step in direction dir (+1 / -1). Local speakers step by volume_step_size
// ("Local volume step"); remote speakers always emit native "up"/"down" (volume_pct = -1)
// without modifying remote_vol_pct() or arming has_local_vol_tap so HA's reported level
// stays in sync with the target device's own native step.
// Returns new local player volume [0.00..1.00] when local, or -1.0f when remote RPC was emitted.
float media_step_volume(int dir,
                        float current_local_vol,
                        uint32_t now_ms);

LocalMediaHwAction media_toggle_playback(bool local_mp_playing, uint32_t now_ms);
bool media_clear_queue(uint32_t now_ms);
void media_next_track(uint32_t now_ms);
void media_prev_track(uint32_t now_ms);
void media_seek_relative(int dir, uint32_t now_ms);
void media_seek_absolute(uint32_t now_ms);
bool media_play_slot(int slot_1based, uint32_t now_ms);

// Returns true when caller should mute local DAC & turn off speaker_enable
// (switching to a remote speaker when transferring queue or when local playback is idle).
bool speaker_activate_selected(bool transfer_queue,
                               bool local_mp_playing,
                               bool local_mp_paused,
                               uint32_t now_ms);
bool speaker_join_target(uint32_t now_ms);
void speaker_unjoin_target(std::string_view friendly_name, uint32_t now_ms);

// ------------------------------------------------------------------------------
// Compiled Audio Lifecycle, Wake Word & 1s Supervisor Helpers
// (Implemented in components/latter_core/audio_session.cpp)
// ------------------------------------------------------------------------------
struct AudioHwSnapshot {
  bool va_running{false};
  bool mww_running{false};
  bool mp_playing{false};
  bool mp_announcing{false};
  bool sendspin_playing{false};
  bool media_mix_running{false};
  bool ann_mix_running{false};
  bool snd_mix_running{false};
  bool intercom_mix_running{false};
  bool sound_player_playing{false};
  bool phys_spk_running{false};
  bool phys_spk_buffered{false};
  bool mic_running{false};
  bool speaker_enabled{false};
  bool wifi_connected{false};
};

inline constexpr int kHwHintNone = 0;
inline constexpr int kHwHintCaptureMute = 1 << 0;   // VA / dictation / PTT capture starting
inline constexpr int kHwHintForceSpeaker = 1 << 1;    // Playback / alert / SFX starting
inline constexpr int kHwHintAlertChimeVol = 1 << 2;   // Force alert chime DAC level + duck media before chime starts
inline constexpr int kHwHintVoiceVol = 1 << 3;        // Force voice DAC level before player announces
inline constexpr int kHwHintSlowUnduck = 1 << 4;    // 1000 ms post-announcement un-duck ramp
inline constexpr int kHwHintForceMute = 1 << 5;     // Explicit speaker mute (remote transfer / cancel)
inline constexpr int kHwHintDmaMute = 1 << 6;       // Hold DAC muted while I2S DMA drains

struct AudioHwDesiredState {
  bool speaker_path_on{false};
  bool dac_muted{true};
  bool media_ducked{false};
  uint16_t duck_duration_ms{100U};  // 50 alarm, 100 VA/ann, 200 normal un-duck, 1000 slow restore
  bool mic_muted{false};
  bool mww_should_run{false};
  bool codecs_standby{false};
  int volume_mode_hint{0};  // 0=auto, 1=voice, 2=alert_chime
};

AudioHwSnapshot capture_audio_hw_snapshot() noexcept;
AudioHwDesiredState resolve_audio_hw_state(uint32_t now_ms,
                                           const AudioHwSnapshot &hw,
                                           int hint_flags = kHwHintNone) noexcept;

// Quantized micro_wake_word probability_cutoff bounds (uint8_t):
// - 77 (0.302) floor supports two-stage server-verified wake_word_audio proposers.
// - 254 (0.996) hard ceiling because ESPHome checks `sum > probability_cutoff_ * 5`
//   (255 makes `sum > 1275` unreachable and disables detection).
inline constexpr uint8_t kMinWakeWordCutoff = 77U;
inline constexpr uint8_t kMaxWakeWordCutoff = 254U;

struct WakeWordCutoffs {
  uint8_t okay_nabu{217U};
  uint8_t hey_jarvis{247U};
  uint8_t hey_mycroft{253U};
};

WakeWordCutoffs resolve_wake_word_cutoffs(bool server_verified = false) noexcept;
bool should_wake_word_run(uint32_t now_ms, const AudioHwSnapshot &hw) noexcept;
bool should_audio_codecs_standby(bool usb_connected, bool local_audio_busy) noexcept;

class Audio1sSupervisorController {
 public:
  void reset() noexcept { *this = Audio1sSupervisorController{}; }
  void mark_ww_initialized() noexcept { ww_model_initialized_ = true; }
  void step_1s(uint32_t now_ms, const AudioHwSnapshot &hw) noexcept;

 private:
  bool ww_model_initialized_{false};
  bool prev_phys_audio_running_{false};
  bool prev_game_active_{false};
  uint32_t va_stuck_since_ms_{0U};
};

Audio1sSupervisorController &audio_1s_supervisor() noexcept;

bool is_any_dictation_or_ptt_active() noexcept;
bool should_pause_music_for_va(bool local_mp_playing) noexcept;

struct VaListeningDictationOutcome {
  bool handled{false};
  bool sync_camera{false};
};
VaListeningDictationOutcome handle_va_listening_dictation_ui(uint32_t now_ms);
bool handle_va_vad_dictation_ui(bool vad_start, uint32_t now_ms);

struct DictationSttOutcome {
  bool handled{false};
  bool sync_camera{false};
};
DictationSttOutcome handle_va_stt_end_dictation(std::string_view stt_text, uint32_t now_ms);

struct VaErrorOutcome {
  bool sync_camera{false};
};
VaErrorOutcome handle_va_error_state(uint32_t now_ms);
bool handle_va_end_dictation_cleanup(uint32_t now_ms);
bool begin_va_tts_response_state(uint32_t now_ms, bool panel_is_on) noexcept;
void finish_alarm_sound_state(bool local_mp_playing) noexcept;

void begin_va_wake_word_verify_state(uint32_t now_ms) noexcept;
void finish_va_wake_word_rejected_state() noexcept;
bool begin_va_session_state(uint32_t now_ms, bool panel_is_on, bool mark_active) noexcept;
bool finish_va_tts_drain_state() noexcept;
bool should_drain_va_on_media_idle() noexcept;
bool should_abort_va_drain_teardown(bool va_running, bool va_start_pending) noexcept;
bool preempt_va_for_alert_state(uint32_t now_ms, bool va_running) noexcept;
void cancel_va_session_state(bool clear_radio_boost) noexcept;

bool can_finish_media_idle(const AudioHwSnapshot &hw) noexcept;
void apply_media_idle_finish_state(uint32_t now_ms) noexcept;

bool prepare_pause_all_music_for_va(bool local_mp_playing, uint32_t now_ms) noexcept;
ResumeMusicBranch prepare_resume_music_after_va(bool local_mp_playing, uint32_t now_ms) noexcept;
enum class DictationTarget : uint8_t {
  Calendar = 0,
  Broadcast = 1,
  Remote = 2,
};

bool begin_dictation_session_state(DictationTarget target, bool va_ready, uint32_t now_ms);

inline bool &audio_codecs_just_woke() noexcept {
  static bool woke{false};
  return woke;
}

inline bool &audio_codec_wake_retry_pending() noexcept {
  static bool pending{false};
  return pending;
}

// Lower I2S clock pad drive strength (default 20 mA -> 5 mA) to suppress 2.4 GHz Wi-Fi Ch 11
// harmonics from 12.288 MHz MCLK while full-duplex audio or wake word is actively running.
void hal_set_i2s_clock_pins_low_emi(int mclk_pin, int bclk_pin, int lrclk_pin) noexcept;

// ------------------------------------------------------------------------------
// On-Demand Streamed VA Character Pack (`va_jazzy.lpk2`) SPIRAM Loader
// (Implemented in components/latter_core/va_asset_loader.cpp)
// ------------------------------------------------------------------------------
inline constexpr size_t kMinVaLpk2AssetBytes = 16U;
inline constexpr size_t kMaxVaLpk2AssetBytes = 48U * 1024U;  // 48 KB hard ceiling

inline constexpr bool validate_lpk2_asset_bytes(const uint8_t *data, size_t len) noexcept {
  if (data == nullptr || len < kMinVaLpk2AssetBytes || len > kMaxVaLpk2AssetBytes) {
    return false;
  }
  return data[0] == 'L' && data[1] == 'P' && data[2] == 'K' && data[3] == '2';
}

class VaAssetLoader {
 public:
  VaAssetLoader() noexcept;
  ~VaAssetLoader() noexcept;

  VaAssetLoader(const VaAssetLoader &) = delete;
  VaAssetLoader &operator=(const VaAssetLoader &) = delete;

  // Synchronizes desired state from area_ctx_state().va_asset_url + effective/persisted
  // va_visual_profile ("jazzy"). Immediately frees SPIRAM and zeroes dynamic_lpk2_data/len
  // whenever va_visual_profile != "jazzy", va_asset_url clears/changes, or OTA/hibernate is active.
  void sync(uint32_t now_ms) noexcept;

  // Drains completed background HTTP fetch results onto runtime_state().voice.{dynamic_lpk2_data,len}
  // on loopTask and schedules a UI redraw if VA / Showcase VA preview is currently visible.
  void poll_loop(uint32_t now_ms) noexcept;

  // Unconditionally aborts any in-flight download, frees SPIRAM buffer, and zeroes voice state.
  void evict() noexcept;

  bool is_loaded() const noexcept { return active_buf_ != nullptr && active_len_ > 0U; }
  bool is_inflight() const noexcept { return inflight_; }
  size_t loaded_size() const noexcept { return active_len_; }
  std::string_view loaded_url() const noexcept { return loaded_url_; }
  std::string_view requested_url() const noexcept { return requested_url_; }

  // Deterministic host/unit-test completion hook exercising the exact magic/size/generation/SPIRAM path.
  bool inject_downloaded_bytes_for_test(std::string_view url,
                                        const uint8_t *bytes,
                                        size_t len,
                                        uint32_t now_ms = 1000U) noexcept;

 private:
  struct Impl;
  void release_active_on_loop_() noexcept;
  void publish_validated_buffer_on_loop_(uint8_t *buf, size_t len, std::string_view url, uint32_t now_ms) noexcept;

  Impl *impl_{nullptr};
  uint8_t *active_buf_{nullptr};
  size_t active_len_{0U};
  std::string loaded_url_{};
  std::string requested_url_{};
  uint32_t active_gen_{0U};
  uint32_t retry_after_ms_{0U};
  uint8_t fail_count_{0U};
  bool inflight_{false};
};

VaAssetLoader &va_asset_loader() noexcept;

#ifdef USE_I2C
void hal_reset_audio_codec_standby_state() noexcept;
void hal_configure_es8311_soft_ramp(esphome::i2c::I2CBus *bus);
void hal_set_es8311_es7210_standby(esphome::i2c::I2CBus *bus, bool standby, bool has_es7210 = true, int i2s_port = -1);
void hal_latch_es7210_adc_csm(esphome::i2c::I2CBus *bus, bool has_es7210 = true);

using DacMuteFn = void (*)(void *ctx, bool muted);
void register_es8311_audio_codec(esphome::i2c::I2CBus *bus,
                                 void *dac_ctx,
                                 DacMuteFn dac_mute_fn,
                                 bool has_es7210) noexcept;
#endif  // USE_I2C

}  // namespace latter_core
