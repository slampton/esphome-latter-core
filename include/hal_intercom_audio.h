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

// Default calibrated echo-reference delay: ~48 ms (768 samples @ 16 kHz) matching
// intercom_mixing_input (120 ms cap, ~20-40 ms fill) + I2S DMA latency.
inline constexpr size_t kIntercomDefaultEchoDelaySamples = 768U;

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
  }

  size_t available() const noexcept {
    const uint32_t h = head_.load(std::memory_order_acquire);
    const uint32_t t = tail_.load(std::memory_order_acquire);
    return static_cast<size_t>(h - t);
  }

  size_t free_space() const noexcept {
    return CapacityPow2 - available();
  }

  // Push samples from producer (e.g. mic I2S callback); drops excess cleanly without blocking.
  size_t push(const int16_t *src, size_t count) noexcept {
    if (src == nullptr || count == 0U) return 0U;
    uint32_t h = head_.load(std::memory_order_relaxed);
    const uint32_t t = tail_.load(std::memory_order_acquire);
    const size_t space = CapacityPow2 - static_cast<size_t>(h - t);
    const size_t to_write = (count <= space) ? count : space;
    if (to_write < count) {
      drops_.fetch_add(static_cast<uint32_t>(count - to_write), std::memory_order_relaxed);
    }
    for (size_t i = 0U; i < to_write; ++i) {
      buf_[(h + static_cast<uint32_t>(i)) & kMask] = src[i];
    }
    head_.store(h + static_cast<uint32_t>(to_write), std::memory_order_release);
    return to_write;
  }

  // Pop samples from consumer (audio task).
  size_t pop(int16_t *dst, size_t count) noexcept {
    if (dst == nullptr || count == 0U) return 0U;
    const uint32_t h = head_.load(std::memory_order_acquire);
    uint32_t t = tail_.load(std::memory_order_relaxed);
    const size_t avail = static_cast<size_t>(h - t);
    const size_t to_read = (count <= avail) ? count : avail;
    for (size_t i = 0U; i < to_read; ++i) {
      dst[i] = buf_[(t + static_cast<uint32_t>(i)) & kMask];
    }
    tail_.store(t + static_cast<uint32_t>(to_read), std::memory_order_release);
    return to_read;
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
};

// ------------------------------------------------------------------------------
// Calibrated Software Echo Reference Delay Line (for On-Device AEC)
// ------------------------------------------------------------------------------
class EchoRefDelayLine {
 public:
  static constexpr size_t kCap = 4096U;  // 256 ms @ 16 kHz

  void reset(size_t delay_samples = kIntercomDefaultEchoDelaySamples) noexcept {
    delay_samples_ = (delay_samples < kCap - 320U) ? delay_samples : (kCap - 320U);
    write_pos_ = 0U;
    read_pos_ = 0U;
    filled_ = 0U;
    std::memset(buf_, 0, sizeof(buf_));
    // Pre-fill `delay_samples_` zeros so reads align cleanly to DAC/mixer acoustic delay.
    write_pos_ = delay_samples_;
    filled_ = delay_samples_;
    rx_active_ = false;
  }

  void push_far_end(const int16_t *pcm, size_t count) noexcept;
  void pop_reference(int16_t *out_ref, size_t count) noexcept;

 private:
  int16_t buf_[kCap]{};
  size_t delay_samples_{kIntercomDefaultEchoDelaySamples};
  size_t write_pos_{0U};
  size_t read_pos_{0U};
  size_t filled_{0U};
  bool rx_active_{false};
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
  size_t chunk_samples() const noexcept { return chunk_samples_; }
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
  int16_t out_fifo_[1024]{};
  bool active_{false};
};

// ------------------------------------------------------------------------------
// Speech-Gated TX AGC, 80 Hz DC/Rumble HPF & Soft-Clip Limiter (Pure C++20)
// ------------------------------------------------------------------------------
// Runs post-AEC/NS on every 16 kHz TX frame (both P4 Full-Duplex and S3 PTT)
// so conservatively gained hardware ADCs (e.g. ES7210 24 dB) deliver crisp,
// TTS-matched speech loudness (~-18 dBFS) without pumping room silence.
class IntercomSpeechAgc {
 public:
  static constexpr float kTargetRms = 4200.0f;       // ~-17.8 dBFS conversational voice target
  static constexpr float kNominalGain = 5.0f;        // +14 dB idle ready gain (first syllable loud)
  static constexpr float kMinGain = 0.5f;            // -6 dB close-mic attenuation
  static constexpr float kMaxGain = 16.0f;           // +24 dB far-field makeup gain (+30 dB w/ 2x pre-gain)
  static constexpr float kSpeechGateRms = 36.0f;     // -59 dBFS speech threshold (above idle floor)
  static constexpr uint8_t kHangoverFrames = 30U;    // 600 ms @ 20 ms/frame inter-word gain hold
  static constexpr float kSoftKnee = 24000.0f;       // Transparent linear below -2.7 dBFS
  static constexpr float kHardCeiling = 32000.0f;    // Asymptotic soft-limiter ceiling

  void reset() noexcept {
    hpf_prev_x_ = 0.0f;
    hpf_prev_y_ = 0.0f;
    gain_ = kNominalGain;
    hangover_ = 0U;
  }

  // Process `count` 16 kHz mono PCM16 samples in-place. Returns post-AGC frame RMS.
  uint16_t process(int16_t *pcm, size_t count) noexcept;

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

// Apply linear pre-gain (e.g. 2x / +6 dB matching micro_wake_word & voice_assistant gain_factor)
// with int16 saturation before AEC/NS so linear echo estimation stays strictly time-invariant.
void apply_intercom_mic_pregain(int16_t *pcm, size_t count, int32_t gain_factor = 2) noexcept;

// ------------------------------------------------------------------------------
// Full-Duplex Binary WebSocket Audio Client (pImpl: ESP32 task vs host stub)
// ------------------------------------------------------------------------------
struct IntercomAudioStats {
  bool running{false};
  bool connected{false};
  bool aec_active{false};
  uint32_t tx_frames{0U};
  uint32_t rx_frames{0U};
  uint32_t rx_drops{0U};
  uint32_t mic_drops{0U};
  uint32_t reconnects{0U};
  uint16_t last_raw_mic_rms{0U};
  uint16_t last_mic_rms{0U};
  uint16_t last_spk_rms{0U};
  uint16_t last_agc_gain_x10{50U};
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
  void on_mic_pcm16(const int16_t *samples, size_t count) noexcept;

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

}  // namespace latter_core
