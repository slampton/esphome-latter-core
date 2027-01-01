#pragma once

// ==============================================================================
// Latter Core: Full-Duplex Intercom Audio Framing, RFC 6455 WS & AEC HAL
// (include/hal_intercom_audio.h)
// ==============================================================================
// Pure C++20 wire framing, SHA-1/Base64 handshake, 16->48 kHz 3:1 polyphase
// upsampler, lock-free SPSC PCM rings, echo-reference delay line, and the
// LatterIntercomClient pImpl interface (ESP-IDF implementation in
// components/latter_core/intercom_client_esp.cpp).
// Zero UI dependencies; 100% host-testable under ASan/UBSan.
// ==============================================================================

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace latter_core {

// Wire binary audio frame constants (must match ha-latter intercom/session.py 1:1).
inline constexpr uint8_t kIntercomAudioMagic = 0x4CU;  // 'L'
inline constexpr uint8_t kIntercomAudioVersion = 1U;
inline constexpr uint8_t kIntercomFlagTalking = 0x01U;
inline constexpr uint8_t kIntercomFlagMuted = 0x02U;
inline constexpr uint8_t kIntercomFlagAecOn = 0x04U;

inline constexpr uint32_t kIntercomSampleRate = 16000U;
inline constexpr size_t kIntercomFrameMs = 20U;
inline constexpr size_t kIntercomFrameSamples = 320U;  // 16000 Hz * 20 ms
inline constexpr size_t kIntercomFramePcmBytes = kIntercomFrameSamples * sizeof(int16_t);  // 640 B
inline constexpr size_t kIntercomFrameHeaderBytes = 8U;
inline constexpr size_t kIntercomFrameTotalBytes = kIntercomFrameHeaderBytes + kIntercomFramePcmBytes;  // 648 B
inline constexpr size_t kIntercomUpsampleRatio = 3U;  // 16 kHz -> 48 kHz
inline constexpr size_t kIntercomOutFrameSamples = kIntercomFrameSamples * kIntercomUpsampleRatio;  // 960
inline constexpr size_t kIntercomMaxWsPayloadBytes = 2048U;

// Compute RMS amplitude of 16-bit PCM samples (clamped to 32767).
uint16_t compute_intercom_pcm_rms(const int16_t *pcm, size_t count) noexcept;

struct IntercomAudioFrameHeader {
  uint8_t magic;
  uint8_t ver_flags;
  uint16_t seq;
  uint32_t ts_ms;
};
static_assert(sizeof(IntercomAudioFrameHeader) == kIntercomFrameHeaderBytes,
              "IntercomAudioFrameHeader wire size must be exactly 8 bytes");

enum class IntercomDuplexMode : uint8_t {
  Idle = 0,
  Listen = 1,
  Ptt = 2,
  FullDuplex = 3,
};

inline constexpr IntercomDuplexMode parse_intercom_duplex_mode(std::string_view sv) noexcept {
  if (sv == "full") return IntercomDuplexMode::FullDuplex;
  if (sv == "ptt") return IntercomDuplexMode::Ptt;
  if (sv == "listen") return IntercomDuplexMode::Listen;
  return IntercomDuplexMode::Idle;
}

// Pack a 16 kHz mono PCM16 buffer into an 8-byte-header binary frame.
// Returns total written bytes (0 if dst_cap is too small).
size_t pack_intercom_audio_frame(uint8_t *dst,
                                 size_t dst_cap,
                                 const int16_t *pcm,
                                 size_t sample_count,
                                 uint16_t seq,
                                 uint32_t ts_ms,
                                 uint8_t flags) noexcept;

// Unpack a binary audio frame header and validate magic/version/even byte count.
bool unpack_intercom_audio_frame(const uint8_t *src,
                                 size_t src_len,
                                 uint8_t &out_flags,
                                 uint16_t &out_seq,
                                 uint32_t &out_ts_ms,
                                 const uint8_t *&out_pcm_bytes,
                                 size_t &out_sample_count) noexcept;

// ------------------------------------------------------------------------------
// Pure C++20 WebSocket URL Parser, SHA-1/Base64 Handshake & RFC 6455 Framing
// ------------------------------------------------------------------------------
struct ParsedWsUrl {
  bool valid{false};
  bool use_tls{false};
  uint16_t port{80U};
  std::string host{};
  std::string path{};
};

ParsedWsUrl parse_ws_url(std::string_view url);

// Compute RFC 6455 Sec-WebSocket-Accept (Base64(SHA1(key + GUID))).
std::string ws_compute_accept_key(std::string_view client_key_b64);

// Encode 16 random bytes into the 24-char Base64 Sec-WebSocket-Key.
std::string ws_encode_client_key(const uint8_t nonce16[16]);

// Build HTTP/1.1 WebSocket upgrade request.
std::string ws_build_upgrade_request(const ParsedWsUrl &url, std::string_view client_key_b64);

// Validate HTTP/1.1 101 Switching Protocols headers + Sec-WebSocket-Accept.
bool ws_validate_upgrade_response(std::string_view response_headers,
                                  std::string_view expected_accept) noexcept;

// Extract numeric HTTP status code from the response status line (0 if missing/malformed).
int ws_extract_http_status_code(std::string_view response_headers) noexcept;

// True for terminal HTTP auth/not-found/gone codes where WS reconnect must abort immediately.
inline constexpr bool ws_is_terminal_http_status(int status_code) noexcept {
  return status_code == 401 || status_code == 403 || status_code == 404 || status_code == 410;
}

// Exponential WS reconnect backoff (0-based attempt): 250 -> 500 -> 1000 -> 2000 -> 4000 ms cap.
inline constexpr uint32_t compute_intercom_reconnect_backoff_ms(uint32_t attempt) noexcept {
  const uint32_t shift = (attempt < 4U) ? attempt : 4U;
  return 250U << shift;
}

enum class WsOpcode : uint8_t {
  Continuation = 0x0U,
  Text = 0x1U,
  Binary = 0x2U,
  Close = 0x8U,
  Ping = 0x9U,
  Pong = 0xAU,
};

// Encode a masked client->server RFC 6455 frame into dst (returns bytes written, or 0 on overflow).
size_t ws_encode_client_frame(uint8_t *dst,
                              size_t dst_cap,
                              WsOpcode opcode,
                              const uint8_t *payload,
                              size_t payload_len,
                              uint32_t mask_key) noexcept;

struct WsDecodedFrame {
  WsOpcode opcode{WsOpcode::Binary};
  bool fin{true};
  const uint8_t *payload{nullptr};
  size_t length{0U};
};

// Streaming RFC 6455 server->client frame decoder with fixed internal storage (zero heap churn).
class WsFrameDecoder {
 public:
  static constexpr size_t kBufCap = kIntercomMaxWsPayloadBytes + 16U;

  void reset() noexcept {
    len_ = 0U;
    protocol_error_ = false;
  }

  bool has_error() const noexcept { return protocol_error_; }
  size_t buffered_bytes() const noexcept { return len_; }
  size_t free_space() const noexcept { return (len_ < kBufCap) ? (kBufCap - len_) : 0U; }

  // Append incoming socket bytes; returns false on buffer overflow.
  bool feed(const uint8_t *data, size_t n) noexcept;

  // Attempt to extract one complete frame from the internal buffer.
  // Returned payload pointer stays valid until the next pop_frame()/consume() or feed().
  bool next_frame(WsDecodedFrame &out, size_t &out_frame_total_bytes) noexcept;

  // Remove the front `frame_total_bytes` after processing `next_frame()`.
  void consume(size_t frame_total_bytes) noexcept;

 private:
  uint8_t buf_[kBufCap]{};
  size_t len_{0U};
  bool protocol_error_{false};
};

// ------------------------------------------------------------------------------
// 16 kHz -> 48 kHz 3:1 Polyphase Cubic Upsampler with Smooth Software Ducking
// ------------------------------------------------------------------------------
class IntercomUpsampler3x {
 public:
  void reset() noexcept {
    hist_[0] = 0;
    hist_[1] = 0;
    hist_[2] = 0;
    gain_q15_ = 32768;
  }

  // Upsample `in_samples` mono 16 kHz PCM into `out_pcm` at 48 kHz (`out_channels` 1 or 2).
  // `target_gain_q15`: 32768 = 0 dB (unity), 2048 = ~-24 dB (PTT ducking), 0 = mute.
  // Returns number of int16 output values written (`in_samples * 3 * out_channels`).
  size_t process(const int16_t *in_pcm,
                 size_t in_samples,
                 int16_t *out_pcm,
                 uint8_t out_channels,
                 int32_t target_gain_q15 = 32768) noexcept;

 private:
  int16_t hist_[3]{0, 0, 0};
  int32_t gain_q15_{32768};
};

// ------------------------------------------------------------------------------
// Lock-Free Single-Producer / Single-Consumer Fixed PCM16 Ring Buffer
// ------------------------------------------------------------------------------
template <size_t CapacityPow2>
class IntercomPcmRing {
  static_assert((CapacityPow2 & (CapacityPow2 - 1U)) == 0U && CapacityPow2 >= 512U,
                "CapacityPow2 must be a power of two >= 512");

 public:
  void reset() noexcept {
    head_.store(0U, std::memory_order_relaxed);
    tail_.store(0U, std::memory_order_relaxed);
    drops_.store(0U, std::memory_order_relaxed);
    ts_seq_.store(0U, std::memory_order_relaxed);
    ts_anchor_idx_.store(0U, std::memory_order_relaxed);
    ts_anchor_us_lo_.store(0U, std::memory_order_relaxed);
    ts_anchor_us_hi_.store(0U, std::memory_order_relaxed);
  }

  // Consumer-safe flush: advances `tail_` to `head_` without touching producer-owned fields.
  void flush_consumer() noexcept {
    const uint32_t h = head_.load(std::memory_order_acquire);
    tail_.store(h, std::memory_order_release);
  }

  // Consumer-only drop of up to `count` oldest samples (records dropped count for telemetry).
  size_t discard_oldest(size_t count) noexcept {
    if (count == 0U) return 0U;
    const uint32_t h = head_.load(std::memory_order_acquire);
    const uint32_t t = tail_.load(std::memory_order_relaxed);
    const size_t avail = static_cast<size_t>(h - t);
    const size_t to_drop = (count <= avail) ? count : avail;
    if (to_drop > 0U) {
      tail_.store(t + static_cast<uint32_t>(to_drop), std::memory_order_release);
      drops_.fetch_add(static_cast<uint32_t>(to_drop), std::memory_order_relaxed);
    }
    return to_drop;
  }

  size_t available() const noexcept {
    const uint32_t h = head_.load(std::memory_order_acquire);
    const uint32_t t = tail_.load(std::memory_order_acquire);
    return static_cast<size_t>(h - t);
  }

  size_t free_space() const noexcept {
    return CapacityPow2 - available();
  }

  // Push samples with optional hardware capture timestamp of `src[0]` (`esp_timer_get_time()` us, or 0).
  // Lock-free SPSC; drops excess cleanly without blocking the I2S mic task.
  size_t push_timed(const int16_t *src, size_t count, int64_t capture_time_us = 0) noexcept {
    if (src == nullptr || count == 0U) return 0U;
    const uint32_t h = head_.load(std::memory_order_relaxed);
    const uint32_t t = tail_.load(std::memory_order_acquire);
    const size_t space = CapacityPow2 - static_cast<size_t>(h - t);
    const size_t to_write = (count <= space) ? count : space;
    if (to_write < count) {
      drops_.fetch_add(static_cast<uint32_t>(count - to_write), std::memory_order_relaxed);
    }
    for (size_t i = 0U; i < to_write; ++i) {
      buf_[(h + static_cast<uint32_t>(i)) & kMask] = src[i];
    }
    if (capture_time_us > 0 && to_write == count) {
      // Single-writer lock-free seqlock anchor using 32-bit lock-free atomics + fences.
      const uint64_t ts_bits = static_cast<uint64_t>(capture_time_us);
      const uint32_t s = ts_seq_.load(std::memory_order_relaxed);
      ts_seq_.store(s + 1U, std::memory_order_relaxed);
      std::atomic_thread_fence(std::memory_order_release);
      ts_anchor_idx_.store(h, std::memory_order_relaxed);
      ts_anchor_us_lo_.store(static_cast<uint32_t>(ts_bits & 0xFFFFFFFFULL), std::memory_order_relaxed);
      ts_anchor_us_hi_.store(static_cast<uint32_t>(ts_bits >> 32U), std::memory_order_relaxed);
      ts_seq_.store(s + 2U, std::memory_order_release);
    }
    head_.store(h + static_cast<uint32_t>(to_write), std::memory_order_release);
    return to_write;
  }

  size_t push(const int16_t *src, size_t count) noexcept {
    return push_timed(src, count, 0);
  }

  // Pop samples on consumer (audio task) and reconstruct exact capture timestamp of `dst[0]` (0 if unknown).
  size_t pop_timed(int16_t *dst, size_t count, int64_t &out_capture_time_us) noexcept {
    out_capture_time_us = 0;
    if (dst == nullptr || count == 0U) return 0U;
    const uint32_t h = head_.load(std::memory_order_acquire);
    const uint32_t t = tail_.load(std::memory_order_relaxed);
    const size_t avail = static_cast<size_t>(h - t);
    const size_t to_read = (count <= avail) ? count : avail;
    for (size_t i = 0U; i < to_read; ++i) {
      dst[i] = buf_[(t + static_cast<uint32_t>(i)) & kMask];
    }
    if (to_read > 0U) {
      uint32_t a_idx = 0U;
      int64_t a_us = 0;
      for (int tries = 0; tries < 4; ++tries) {
        const uint32_t s1 = ts_seq_.load(std::memory_order_acquire);
        if ((s1 & 1U) != 0U) continue;
        a_idx = ts_anchor_idx_.load(std::memory_order_relaxed);
        const uint32_t lo = ts_anchor_us_lo_.load(std::memory_order_relaxed);
        const uint32_t hi = ts_anchor_us_hi_.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        const uint32_t s2 = ts_seq_.load(std::memory_order_relaxed);
        if (s1 == s2) {
          a_us = static_cast<int64_t>((static_cast<uint64_t>(hi) << 32U) | static_cast<uint64_t>(lo));
          if (a_us > 0) {
            const int32_t diff_samples = static_cast<int32_t>(t - a_idx);
            out_capture_time_us =
                a_us + (static_cast<int64_t>(diff_samples) * 1000000LL) /
                           static_cast<int64_t>(kIntercomSampleRate);
          }
          break;
        }
      }
    }
    tail_.store(t + static_cast<uint32_t>(to_read), std::memory_order_release);
    return to_read;
  }

  size_t pop(int16_t *dst, size_t count) noexcept {
    int64_t unused_ts = 0;
    return pop_timed(dst, count, unused_ts);
  }

  uint32_t dropped_samples() const noexcept {
    return drops_.load(std::memory_order_relaxed);
  }

 private:
  static constexpr uint32_t kMask = static_cast<uint32_t>(CapacityPow2 - 1U);
  int16_t buf_[CapacityPow2]{};
  std::atomic<uint32_t> head_{0U};
  std::atomic<uint32_t> tail_{0U};
  std::atomic<uint32_t> drops_{0U};
  std::atomic<uint32_t> ts_seq_{0U};
  std::atomic<uint32_t> ts_anchor_idx_{0U};
  std::atomic<uint32_t> ts_anchor_us_lo_{0U};
  std::atomic<uint32_t> ts_anchor_us_hi_{0U};
};

// ------------------------------------------------------------------------------
// Hardware-Timestamped Echo Reference Aligner (DAC ISR -> Mic ISR Timeline)
// ------------------------------------------------------------------------------
// Pairs ESPHome `SourceSpeaker::add_audio_output_callback(frames_48k, end_ts_us)`
// (I2S TX DMA ISR `esp_timer_get_time()`) with `ResamplerMicrophone`'s
// `AudioCapture::capture_time_us` (I2S RX DMA ISR `esp_timer_get_time()`) on the
// shared full-duplex I2S bus so linear AEC receives a rock-steady, sample-contiguous,
// causally-leading reference with zero Wi-Fi/mixer/DMA jitter and zero crystal drift.
class EchoRefTimeline {
 public:
  static constexpr size_t kCap = 16384U;                      // 1024 ms @ 16 kHz (32 KB PSRAM)
  static constexpr size_t kMask = kCap - 1U;
  static constexpr int64_t kCausalLeadUs = 12000;             // 12 ms causal lead -> echo at ~+15 ms
  static constexpr int64_t kMaxStepLockErrorSamples = 96;     // 6 ms anti-jitter deadband
  static constexpr int64_t kMaxAnchorAgeUs = 250000;          // 250 ms anchor staleness bound
  static constexpr size_t kFallbackDelaySamples = 1760U;      // 110 ms fallback before first DMA ISR

  // Reset session-side cursors on audio task (never mutates single-writer speaker callback state).
  void reset() noexcept;

  // Called from I2S speaker task (`intercom_mixing_input->add_audio_output_callback`).
  // Strictly single-writer lock-free seqlock.
  void on_speaker_played(uint32_t frames_48k, int64_t end_ts_us) noexcept;

  // Called from intercom audio task right after `spk_write_fn` accepts `accepted_frames_48k`.
  void push_written(const int16_t *pcm_16k,
                    size_t count_16k,
                    uint32_t accepted_frames_48k) noexcept;

  // Called from intercom audio task for each popped mic frame starting at `mic_pop_total_16k`
  // with hardware timestamp `mic_ts_us` (or 0 if unavailable). Returns true when HW-locked.
  bool pop_aligned(uint64_t mic_pop_total_16k,
                   int64_t mic_ts_us,
                   int16_t *out_ref,
                   size_t count) noexcept;

  bool is_hw_locked() const noexcept { return hw_locked_; }
  int16_t last_est_latency_ms() const noexcept { return last_est_latency_ms_; }
  uint32_t resync_count() const noexcept { return resync_count_; }

 private:
  struct CbSnap {
    uint64_t played_48k{0ULL};
    int64_t end_ts_us{0};
  };
  CbSnap read_cb_snap_() const noexcept;

  int16_t buf_[kCap]{};

  // Intercom task-owned state:
  uint64_t written_48k_{0ULL};
  uint64_t written_16k_{0ULL};
  uint64_t base_played_48k_{0ULL};
  int64_t base_end_ts_us_{0};
  int64_t ref_offset_{0};
  uint64_t fallback_read_16k_{0ULL};
  uint32_t resync_count_{0U};
  int16_t last_est_latency_ms_{0};
  bool hw_locked_{false};

  // Speaker callback task-owned state (single-writer lock-free 32-bit-split seqlock):
  mutable std::atomic<uint32_t> cb_seq_{0U};
  uint64_t cb_played_writer_48k_{0ULL};
  std::atomic<uint32_t> cb_played_lo_{0U};
  std::atomic<uint32_t> cb_played_hi_{0U};
  std::atomic<uint32_t> cb_last_end_ts_lo_{0U};
  std::atomic<uint32_t> cb_last_end_ts_hi_{0U};
};

// ------------------------------------------------------------------------------
// Runtime On-Device AEC + NS Wrapper (esp-sr 3.0 on ESP32 when LATTER_HAS_AEC=1)
// ------------------------------------------------------------------------------
class IntercomAecProcessor {
 public:
  IntercomAecProcessor() = default;
  ~IntercomAecProcessor();
  IntercomAecProcessor(const IntercomAecProcessor &) = delete;
  IntercomAecProcessor &operator=(const IntercomAecProcessor &) = delete;

  // Attempt to initialize AEC+NS (checks strict SRAM/PSRAM headroom floors first).
  // Returns true if hardware/esp-sr AEC is active; false falls back cleanly to pass-through/PTT.
  bool init() noexcept;
  void deinit() noexcept;
  bool is_active() const noexcept { return active_; }
  void flush_fifo() noexcept {
    accum_in_ = 0U;
    accum_out_read_ = 0U;
    accum_out_avail_ = 0U;
  }

  // Process `count` 16 kHz mono samples (`mic_in`, `ref_in` -> `out`).
  // Internally adapts any frame size (e.g. 320 samples = 20 ms) to `aec_get_chunksize()`.
  void process(const int16_t *mic_in,
               const int16_t *ref_in,
               int16_t *out,
               size_t count) noexcept;

  static bool runtime_available() noexcept;

 private:
  void *aec_handle_{nullptr};
  void *ns_handle_{nullptr};
  int16_t *aec_in_buf_{nullptr};
  int16_t *aec_ref_buf_{nullptr};
  int16_t *aec_out_buf_{nullptr};
  size_t chunk_samples_{256U};
  size_t accum_in_{0U};
  size_t accum_out_read_{0U};
  size_t accum_out_avail_{0U};
  int16_t out_fifo_[1536]{};
  bool active_{false};
};

// ------------------------------------------------------------------------------
// Closed-Loop Acoustic Echo Suppressor & Double-Talk Gate (Pure C++20)
// ------------------------------------------------------------------------------
// Runs post-AEC and pre-AGC on every 20 ms TX frame to guarantee strictly < 0 dB
// round-trip loop gain even during AEC cold-start convergence, speaker distortion,
// or non-AEC hardware, while seamlessly opening for true full-duplex double-talk
// once linear AEC proves sustained ERLE.
class IntercomEchoSuppressor {
 public:
  static constexpr float kFarActiveRms = 70.0f;           // ~-53 dBFS far-end activity threshold
  static constexpr float kSuppressFloor = 0.025f;         // -32 dB residual echo comfort floor
  static constexpr float kFarAttackAlpha = 0.75f;         // Instant 1-frame speaker onset tracking
  static constexpr float kFarDecayFactor = 0.84f;         // ~220 ms room RT60 + DMA tail decay
  static constexpr float kMinConvergeErle = 2.8f;         // >= 9 dB linear ERLE proves AEC lock
  static constexpr uint16_t kConvergeFramesReq = 4U;      // 80 ms sustained ERLE to unlock DT
  static constexpr uint16_t kConvergeFramesCap = 25U;     // 500 ms max confidence credit
  static constexpr uint8_t kSuppressHoldFrames = 6U;      // 120 ms inter-syllable echo tail hold
  static constexpr uint8_t kHowlBreakerFrames = 12U;      // 240 ms sustained dual-high -> emergency cut

  struct Result {
    uint16_t out_rms{0U};
    uint16_t post_aec_rms{0U};
    bool far_end_active{false};
    bool aec_converged{false};
    uint8_t gain_pct{100U};
  };

  void reset() noexcept {
    far_env_ = 0.0f;
    res_ratio_ema_ = 0.20f;
    gain_ = 1.0f;
    converged_frames_ = 0U;
    hold_frames_ = 0U;
    howl_streak_ = 0U;
  }

  Result process(int16_t *pcm,
                 size_t count,
                 uint16_t pre_aec_rms,
                 uint16_t ref_rms,
                 uint16_t rx_in_flight_rms,
                 bool aec_active) noexcept;

  bool is_aec_converged() const noexcept { return converged_frames_ >= kConvergeFramesReq; }
  uint8_t gain_pct() const noexcept {
    const float p = gain_ * 100.0f + 0.5f;
    return (p <= 0.0f) ? 0U : (p >= 100.0f ? 100U : static_cast<uint8_t>(p));
  }

 private:
  float far_env_{0.0f};
  float res_ratio_ema_{0.20f};
  float gain_{1.0f};
  uint16_t converged_frames_{0U};
  uint8_t hold_frames_{0U};
  uint8_t howl_streak_{0U};
};

// ------------------------------------------------------------------------------
// Far-End-Protected Speech-Gated TX AGC, 80 Hz HPF & Soft-Clip Limiter (C++20)
// ------------------------------------------------------------------------------
// Runs post-AEC and post-EchoSuppressor on every 16 kHz TX frame. Freezes upward
// gain adaptation and caps gain <= kMaxFarActiveGain whenever far-end audio is
// active so residual echo can never trigger closed-loop AGC runaway.
class IntercomSpeechAgc {
 public:
  static constexpr float kTargetRms = 2800.0f;        // ~-21.4 dBFS VoIP/telephony target
  static constexpr float kNominalGain = 3.5f;         // +10.9 dB idle ready gain
  static constexpr float kMinGain = 0.5f;             // -6 dB close-mic attenuation
  static constexpr float kMaxGain = 8.0f;             // +18.1 dB near-end far-field makeup ceiling
  static constexpr float kMaxFarActiveGain = 2.5f;    // +8.0 dB closed-loop ceiling during far-end RX
  static constexpr float kSpeechGateRms = 75.0f;      // -52.8 dBFS speech threshold (above room floor)
  static constexpr uint8_t kHangoverFrames = 25U;     // 500 ms @ 20 ms/frame inter-word hold
  static constexpr float kSoftKnee = 24000.0f;        // Transparent linear below -2.7 dBFS
  static constexpr float kHardCeiling = 32000.0f;     // Asymptotic soft-limiter ceiling

  void reset() noexcept {
    hpf_prev_x_ = 0.0f;
    hpf_prev_y_ = 0.0f;
    gain_ = kNominalGain;
    hangover_ = 0U;
  }

  // Process `count` 16 kHz mono PCM16 samples in-place. Returns post-AGC frame RMS.
  uint16_t process(int16_t *pcm, size_t count, bool far_end_active = false) noexcept;

  float current_gain() const noexcept { return gain_; }
  uint16_t gain_x10() const noexcept {
    const float scaled = gain_ * 10.0f + 0.5f;
    return (scaled < 0.0f) ? 0U : static_cast<uint16_t>(scaled);
  }

 private:
  float hpf_prev_x_{0.0f};
  float hpf_prev_y_{0.0f};
  float gain_{kNominalGain};
  uint8_t hangover_{0U};
};

// ------------------------------------------------------------------------------
// Full-Duplex Binary WebSocket Audio Client (pImpl: ESP32 task vs host stub)
// ------------------------------------------------------------------------------
struct IntercomAudioStats {
  bool running{false};
  bool connected{false};
  bool aec_active{false};
  bool ref_hw_locked{false};
  bool aec_converged{false};
  uint32_t tx_frames{0U};
  uint32_t rx_frames{0U};
  uint32_t rx_drops{0U};
  uint32_t mic_drops{0U};
  uint32_t reconnects{0U};
  uint16_t last_raw_mic_rms{0U};
  uint16_t last_post_aec_rms{0U};
  uint16_t last_mic_rms{0U};
  uint16_t last_spk_rms{0U};
  uint16_t last_agc_gain_x10{35U};
  uint8_t last_sup_gain_pct{100U};
  int16_t last_ref_lat_ms{0};
};

using IntercomSpeakerWriteFn = size_t (*)(void *ctx,
                                          const uint8_t *data,
                                          size_t len,
                                          uint32_t timeout_ms);

class LatterIntercomClient {
 public:
  LatterIntercomClient();
  ~LatterIntercomClient();
  LatterIntercomClient(const LatterIntercomClient &) = delete;
  LatterIntercomClient &operator=(const LatterIntercomClient &) = delete;

  void bind_speaker_sink(IntercomSpeakerWriteFn write_fn,
                         void *ctx,
                         uint8_t out_channels) noexcept;

  bool start(std::string_view ws_url,
             IntercomDuplexMode duplex,
             bool muted,
             bool talking) noexcept;
  void update_controls(IntercomDuplexMode duplex, bool muted, bool talking) noexcept;
  void stop() noexcept;
  void stop_and_wait(uint32_t timeout_ms = 600U) noexcept;

  // Lock-free mic capture push (called from latter_mic I2S/resampler task).
  void on_mic_pcm16(const int16_t *samples,
                    size_t count,
                    int64_t capture_time_us = 0) noexcept;

  // Lock-free speaker DAC completion callback (called from intercom_mixing_input output cb).
  void on_speaker_played(uint32_t frames_48k, int64_t end_ts_us) noexcept;

  bool is_running() const noexcept;
  bool is_connected() const noexcept;
  bool aec_active() const noexcept;
  IntercomAudioStats stats() const noexcept;

  static bool aec_runtime_available() noexcept {
    return IntercomAecProcessor::runtime_available();
  }

 private:
  struct Impl;
  Impl *impl_{nullptr};
};

LatterIntercomClient &intercom_audio_client() noexcept;

// ------------------------------------------------------------------------------
// 48 kHz -> 16 kHz 3:1 Anti-Aliased Speaker-Reference Decimator & Shared AFE Seam
// ------------------------------------------------------------------------------
// Zero-heap 5-tap sinc^2 ([1, 2, 3, 2, 1] / 9) polyphase integer FIR decimator
// with exact spectral nulls at 16 kHz and 32 kHz folding frequencies. Accepts
// arbitrary chunk boundaries and mono or stereo 48 kHz post-mixer speaker frames.
class SpeakerRefDownsampler3x {
 public:
  void reset() noexcept {
    hist_[0] = 0;
    hist_[1] = 0;
    hist_[2] = 0;
    hist_[3] = 0;
    phase_ = 0U;
  }

  // Decimate `in_frames_48k` frames (`in_channels` 1 or 2) into `out_pcm_16k` (mono 16 kHz).
  // Returns number of 16 kHz mono samples written (`<= out_cap_16k`).
  size_t process(const int16_t *in_pcm_48k,
                 size_t in_frames_48k,
                 uint8_t in_channels,
                 int16_t *out_pcm_16k,
                 size_t out_cap_16k) noexcept;

 private:
  int16_t hist_[4]{0, 0, 0, 0};
  uint8_t phase_{0U};
};

// Shared Acoustic Front-End (AFE) capture & speaker-reference routing seam.
// Decouples raw 16 kHz I2S mic capture and I2S TX DMA playback timestamps from
// LatterIntercomClient so 2-way intercom and v0.10.0 wake-word/VA music barge-in
// share a single lock-free hardware audio tap.
class LatterAfeMicrophone {
 public:
  using RawMicCallbackFn = void (*)(void *ctx,
                                    const int16_t *pcm16,
                                    size_t samples16,
                                    int64_t capture_time_us);
  using SpeakerRefCallbackFn = void (*)(void *ctx,
                                        const int16_t *ref_pcm16,
                                        size_t samples16,
                                        uint32_t source_frames_48k);
  using SpeakerDmaPlayedFn = void (*)(void *ctx,
                                      uint32_t frames_48k,
                                      int64_t end_ts_us);

  void reset() noexcept;

  // Register/clear an additional AFE consumer (e.g. barge-in wake-word / VA stream).
  void bind_barge_in_consumer(void *ctx,
                              RawMicCallbackFn on_mic_fn,
                              SpeakerRefCallbackFn on_ref_fn = nullptr,
                              SpeakerDmaPlayedFn on_dma_fn = nullptr) noexcept;
  void clear_barge_in_consumer() noexcept;
  bool has_barge_in_consumer() const noexcept {
    return barge_in_mic_fn_.load(std::memory_order_acquire) != nullptr ||
           barge_in_ref_fn_.load(std::memory_order_acquire) != nullptr ||
           barge_in_dma_fn_.load(std::memory_order_acquire) != nullptr;
  }

  // Called from resampled 16 kHz microphone data callback (I2S RX task).
  void on_raw_mic_pcm16(const int16_t *samples,
                        size_t count,
                        int64_t capture_time_us = 0) noexcept;

  // Called from speaker mixer / physical speaker output completion callback (I2S TX task).
  void on_speaker_dma_played(uint32_t frames_48k, int64_t end_ts_us) noexcept;

  // Optional post-mixer 48 kHz speaker tap (media + announcement + sound + intercom):
  // downsamples to 16 kHz mono and delivers reference chunks to registered barge-in consumer.
  size_t on_post_mixer_speaker_pcm48(const int16_t *pcm_48k,
                                     size_t frames_48k,
                                     uint8_t channels = 1U) noexcept;

  uint32_t raw_mic_callbacks() const noexcept {
    return mic_cb_count_.load(std::memory_order_relaxed);
  }
  uint32_t speaker_dma_callbacks() const noexcept {
    return dma_cb_count_.load(std::memory_order_relaxed);
  }

 private:
  SpeakerRefDownsampler3x ref_downsampler_{};
  std::atomic<void *> barge_in_ctx_{nullptr};
  std::atomic<RawMicCallbackFn> barge_in_mic_fn_{nullptr};
  std::atomic<SpeakerRefCallbackFn> barge_in_ref_fn_{nullptr};
  std::atomic<SpeakerDmaPlayedFn> barge_in_dma_fn_{nullptr};
  std::atomic<uint32_t> mic_cb_count_{0U};
  std::atomic<uint32_t> dma_cb_count_{0U};
};

LatterAfeMicrophone &latter_afe_microphone() noexcept;

}  // namespace latter_core
