#pragma once

// ==============================================================================
// Latter Core Tiered Live Video Streaming Engine (include/hal_video_stream.h)
// ==============================================================================
// Thread affinity:
//   - Worker-task only: `MjpegFrameParser` and `LatterVideoClient` internal HTTP
//     / JPEG decode callbacks (`video_detail::*`).
//   - Main-loop only: `LatterVideoClient::start()`, `stop()`, `stop_and_wait()`,
//     `acquire_frame()`, `release_frame()`, `consume_frame_dirty()`, `active_url()`.
//   - Worker-task/main-loop cross-thread atomics: `LatterVideoClient::state_`,
//     `frame_seq_`, `has_frame_`, `frame_dirty_`, `stop_requested_`, `generation_`,
//     `worker_quiesced_`.
// ------------------------------------------------------------------------------
// Hardware-tiered MJPEG-over-HTTP live camera streaming client (`LatterVideoClient`)
// and pure C++20 incremental `MjpegFrameParser` (compiles standalone on host).
//
// RGB565 pixel contract:
//   Decoded frames are tightly packed row-major native little-endian RGB565
//   (`uint16_t`: R5 in bits 15..11 [0xF800], G6 in bits 10..5 [0x07E0],
//   B5 in bits 4..0 [0x001F]) matching `latter_ui::blit_rgb565_scanline()` and
//   `latter_ui::ArtImageView`.
// ==============================================================================

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif

#include "hal_manifest.h"
#include "latter_prof.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace latter_core {

// ------------------------------------------------------------------------------
// 1. Pure C++20 Video Streaming Helpers & Constants
// ------------------------------------------------------------------------------

inline constexpr size_t kMaxJpegBytes =
    LATTER_HAS_HW_JPEG ? ((LATTER_VIDEO_MAX_VIEWPORT_DIM > 768) ? (256U * 1024U) : (192U * 1024U)) : (96U * 1024U);
// kVideoMaxViewportDim (1280U default with HW JPEG, 512U otherwise; board-overridable via capabilities.video_max_dim)
// is canonically exported by hal_manifest.h.
inline constexpr uint32_t kVideoHttpConnectTimeoutMs = 8000U;
inline constexpr uint32_t kVideoHttpConnectSliceMs = 240U;
inline constexpr uint32_t kVideoHttpHeaderSliceMs = 200U;
inline constexpr uint32_t kVideoStopWaitTimeoutMs = 2500U;
inline constexpr uint32_t kVideoHttpReadPollMs = 150U;
inline constexpr uint32_t kVideoStreamStallTimeoutMs = 4000U;
inline constexpr uint32_t kVideoOfflineBackoffMs = 15000U;
inline constexpr uint32_t kVideoProfIntervalMs = 5000U;

// Reconnect backoff progression (0-based attempt index): 1000 -> 2000 -> 5000 ms (capped).
inline constexpr uint32_t compute_reconnect_backoff_ms(uint32_t attempt) noexcept {
  if (attempt == 0U) return 1000U;
  if (attempt == 1U) return 2000U;
  return 5000U;
}

// ASCII case-insensitive helpers (locale-independent, zero allocations).
inline constexpr char video_ascii_lower(char c) noexcept {
  return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

inline bool video_ascii_iequals(std::string_view a, std::string_view b) noexcept {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (video_ascii_lower(a[i]) != video_ascii_lower(b[i])) return false;
  }
  return true;
}

inline bool video_ascii_istarts_with(std::string_view s, std::string_view prefix) noexcept {
  if (s.size() < prefix.size()) return false;
  return video_ascii_iequals(s.substr(0, prefix.size()), prefix);
}

inline std::string_view video_trim_sv(std::string_view sv) noexcept {
  while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
    sv.remove_prefix(1);
  }
  while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
    sv.remove_suffix(1);
  }
  return sv;
}

std::string extract_multipart_boundary(std::string_view input);

// Per-frame viewport & normalized ROI metadata tagged onto each decoded double-buffer slot.
struct VideoFrameViewport {
  uint16_t w{0U};
  uint16_t h{0U};
  float zx{0.0f};
  float zy{0.0f};
  float zw{1.0f};
  float zh{1.0f};
};

namespace detail {
inline std::string_view find_video_query_param(std::string_view query, std::string_view key) noexcept {
  size_t pos = 0U;
  while (pos < query.size()) {
    const size_t amp = query.find('&', pos);
    const std::string_view pair =
        (amp == std::string_view::npos) ? query.substr(pos) : query.substr(pos, amp - pos);
    if (pair.size() > key.size() && pair.substr(0U, key.size()) == key && pair[key.size()] == '=') {
      return pair.substr(key.size() + 1U);
    }
    if (amp == std::string_view::npos) break;
    pos = amp + 1U;
  }
  return {};
}

inline bool parse_video_unit_float(std::string_view sv, float &out) noexcept {
  if (sv.empty()) return false;
  float val = 0.0f;
  float frac_scale = 0.1f;
  bool in_frac = false;
  bool any_digit = false;
  for (char ch : sv) {
    if (ch >= '0' && ch <= '9') {
      any_digit = true;
      const float d = static_cast<float>(ch - '0');
      if (!in_frac) {
        val = val * 10.0f + d;
      } else {
        val += d * frac_scale;
        frac_scale *= 0.1f;
      }
    } else if (ch == '.' && !in_frac) {
      in_frac = true;
    } else {
      return false;
    }
  }
  if (!any_digit) return false;
  out = (val < 0.0f) ? 0.0f : ((val > 1.0f) ? 1.0f : val);
  return true;
}
}  // namespace detail

// Extract canonical camera identity from an MJPEG stream URL (`entity_id=` query parameter if present,
// otherwise the base URL before `?`/`#`), enabling seamless front-frame hold across ROI/zoom URL swaps.
inline std::string_view extract_video_url_camera_key(std::string_view url) noexcept {
  if (url.empty()) return {};
  const size_t hash = url.find('#');
  const std::string_view clean = (hash == std::string_view::npos) ? url : url.substr(0U, hash);
  const size_t qpos = clean.find('?');
  if (qpos != std::string_view::npos) {
    const std::string_view ent = detail::find_video_query_param(clean.substr(qpos + 1U), "entity_id");
    if (!ent.empty()) return ent;
    return clean.substr(0U, qpos);
  }
  return clean;
}

// Extract `{w, h, zx, zy, zw, zh}` viewport metadata from an MJPEG stream URL and target bounds.
inline VideoFrameViewport parse_video_url_viewport(std::string_view url,
                                                   uint16_t max_w = 0U,
                                                   uint16_t max_h = 0U) noexcept {
  VideoFrameViewport vp{};
  vp.w = max_w;
  vp.h = max_h;
  const size_t hash = url.find('#');
  const std::string_view clean = (hash == std::string_view::npos) ? url : url.substr(0U, hash);
  const size_t qpos = clean.find('?');
  if (qpos == std::string_view::npos) return vp;
  const std::string_view q = clean.substr(qpos + 1U);
  float f = 0.0f;
  if (detail::parse_video_unit_float(detail::find_video_query_param(q, "zx"), f)) vp.zx = f;
  if (detail::parse_video_unit_float(detail::find_video_query_param(q, "zy"), f)) vp.zy = f;
  if (detail::parse_video_unit_float(detail::find_video_query_param(q, "zw"), f) && f > 0.0f) vp.zw = f;
  if (detail::parse_video_unit_float(detail::find_video_query_param(q, "zh"), f) && f > 0.0f) vp.zh = f;
  return vp;
}

// ------------------------------------------------------------------------------
// 2. Pure C++20 Incremental MJPEG Multipart Frame Parser (`MjpegFrameParser`)
// ------------------------------------------------------------------------------
class MjpegFrameParser {
 public:
  static constexpr size_t kDefaultMaxFrameBytes = kMaxJpegBytes;
  static constexpr size_t kMaxLineBytes = 256U;
  using FrameCallbackFn = void (*)(void *ctx, const uint8_t *jpeg_data, size_t jpeg_len);

  explicit MjpegFrameParser(size_t max_frame_bytes = kDefaultMaxFrameBytes)
      : ext_buf_(nullptr), max_frame_bytes_(max_frame_bytes) {}

  MjpegFrameParser(uint8_t *external_buf, size_t max_frame_bytes) noexcept
      : ext_buf_(external_buf), max_frame_bytes_(max_frame_bytes) {}

  size_t max_frame_bytes() const noexcept { return max_frame_bytes_; }

  void set_boundary(std::string_view boundary_or_content_type);
  std::string_view boundary() const noexcept { return boundary_; }

  void reset() noexcept;

  uint32_t frames_parsed() const noexcept { return frames_parsed_; }
  uint32_t frames_oversized() const noexcept { return frames_oversized_; }
  uint32_t frames_corrupt() const noexcept { return frames_corrupt_; }

  template <typename CallbackFn>
  size_t feed(const uint8_t *data, size_t len, CallbackFn &&on_frame) {
    auto thunk = +[](void *ctx, const uint8_t *jpeg_data, size_t jpeg_len) {
      (*static_cast<std::remove_reference_t<CallbackFn> *>(ctx))(jpeg_data, jpeg_len);
    };
    auto &fn_ref = on_frame;
    return feed_impl_(data, len, thunk, static_cast<void *>(&fn_ref));
  }

 private:
  enum class State : uint8_t {
    SEEK_BOUNDARY = 0,
    READ_HEADERS = 1,
    READ_BODY_LEN = 2,
    SKIP_BODY_LEN = 3,
    SCAN_SOI = 4,
    SCAN_EOI = 5,
    SKIP_OVERSIZED_SCAN = 6,
  };

  enum class JpegScanPhase : uint8_t {
    MARKER_PREFIX = 0,
    MARKER_CODE = 1,
    SEG_LEN_HI = 2,
    SEG_LEN_LO = 3,
    SEG_PAYLOAD = 4,
    ENTROPY_DATA = 5,
  };

  size_t feed_impl_(const uint8_t *data, size_t len, FrameCallbackFn cb, void *cb_ctx);
  uint8_t *acquire_buf();
  void enter_seek_or_soi() noexcept;
  bool matches_boundary_line(bool require_closing) const noexcept;
  void parse_part_header_line() noexcept;
  static size_t validate_jpeg_buffer(const uint8_t *buf, size_t len) noexcept;

  uint8_t *ext_buf_{nullptr};
  std::vector<uint8_t> owned_buf_{};
  size_t max_frame_bytes_{kDefaultMaxFrameBytes};
  std::string boundary_{};
  std::string delimiter_{};

  State state_{State::SCAN_SOI};
  char line_buf_[kMaxLineBytes]{};
  size_t line_len_{0U};
  bool line_overflow_{false};
  int64_t part_content_length_{-1};
  size_t expected_len_{0U};
  size_t skip_remaining_{0U};
  size_t frame_len_{0U};
  uint8_t prev_byte_{0U};
  JpegScanPhase jpeg_phase_{JpegScanPhase::MARKER_PREFIX};
  size_t jpeg_seg_rem_{0U};
  bool jpeg_after_seg_is_entropy_{false};

  uint32_t frames_parsed_{0U};
  uint32_t frames_oversized_{0U};
  uint32_t frames_corrupt_{0U};
};

// ------------------------------------------------------------------------------
// 3. Hardware-Tiered Live Video Client (`LatterVideoClient`)
// ------------------------------------------------------------------------------
enum class VideoStreamState : uint8_t {
  IDLE = 0,
  CONNECTING = 1,
  STREAMING = 2,
  RECONNECTING = 3,
  ERROR = 4,
};

struct VideoStreamStats {
  uint16_t fps_x10 = 0;
  uint16_t avg_decode_ms = 0;
  uint16_t max_decode_ms = 0;
  uint32_t frames_decoded = 0;
  uint32_t frames_dropped = 0;
  uint32_t reconnects = 0;
  uint16_t frame_w = 0;
  uint16_t frame_h = 0;
  bool hw_jpeg = false;
};

class LatterVideoClient {
 public:
  LatterVideoClient() noexcept;
  ~LatterVideoClient() noexcept;

  LatterVideoClient(const LatterVideoClient &) = delete;
  LatterVideoClient &operator=(const LatterVideoClient &) = delete;

  void start(std::string_view url, uint16_t max_w, uint16_t max_h);
  void stop();
  bool stop_and_wait(uint32_t timeout_ms = kVideoStopWaitTimeoutMs) noexcept;

  bool is_active() const noexcept;
  bool is_quiesced() const noexcept;
  VideoStreamState state() const noexcept;
  uint32_t frame_seq() const noexcept;
  bool has_frame() const noexcept;

  bool acquire_frame(const uint16_t *&out_data, int &out_w, int &out_h) noexcept;
  bool acquire_frame(const uint16_t *&out_data, int &out_w, int &out_h, VideoFrameViewport &out_vp) noexcept;
  void release_frame() noexcept;
  bool consume_frame_dirty() noexcept;
  void rearm_frame_dirty() noexcept;

  VideoStreamStats stats() const noexcept;
  const std::string &active_url() const noexcept;

#if !defined(USE_ESP32) || defined(LATTER_HOST_TEST)
  void inject_host_frame_for_test(const uint16_t *pixels, int w, int h) noexcept;
  void reset_for_test() noexcept;
#endif

 private:
  struct Impl;
  Impl *impl_{nullptr};

  std::string active_url_{};
  uint16_t target_w_{0U};
  uint16_t target_h_{0U};

  std::atomic<uint8_t> state_{static_cast<uint8_t>(VideoStreamState::IDLE)};
  std::atomic<uint32_t> frame_seq_{0U};
  std::atomic<bool> has_frame_{false};
  std::atomic<bool> frame_dirty_{false};
  std::atomic<bool> stop_requested_{true};
  std::atomic<uint32_t> generation_{0U};
  std::atomic<bool> worker_quiesced_{true};

  static_assert(sizeof(state_) <= 4U && sizeof(frame_seq_) <= 4U && sizeof(has_frame_) <= 4U &&
                    sizeof(frame_dirty_) <= 4U && sizeof(stop_requested_) <= 4U &&
                    sizeof(generation_) <= 4U && sizeof(worker_quiesced_) <= 4U,
                "LatterVideoClient cross-thread atomics must stay <=4 B for ESP-IDF stdatomic fast path");

#if !defined(USE_ESP32) || defined(LATTER_HOST_TEST)
  const uint16_t *host_frame_data_{nullptr};
  int host_frame_w_{0};
  int host_frame_h_{0};
  VideoFrameViewport host_frame_vp_{};
  VideoStreamStats host_stats_{};
#endif
};

LatterVideoClient &video_client() noexcept;

// Move-only RAII frame guard ensuring `acquire_frame()` is always paired with `release_frame()`.
class ScopedVideoFrame {
 public:
  explicit ScopedVideoFrame(LatterVideoClient &client = video_client()) noexcept : client_(&client) {
    acquired_ = client_->acquire_frame(data_, w_, h_, vp_);
  }
  ~ScopedVideoFrame() noexcept { release(); }

  ScopedVideoFrame(const ScopedVideoFrame &) = delete;
  ScopedVideoFrame &operator=(const ScopedVideoFrame &) = delete;

  ScopedVideoFrame(ScopedVideoFrame &&other) noexcept
      : client_(other.client_),
        data_(other.data_),
        w_(other.w_),
        h_(other.h_),
        vp_(other.vp_),
        acquired_(other.acquired_) {
    other.client_ = nullptr;
    other.data_ = nullptr;
    other.w_ = 0;
    other.h_ = 0;
    other.vp_ = {};
    other.acquired_ = false;
  }

  ScopedVideoFrame &operator=(ScopedVideoFrame &&other) noexcept {
    if (this != &other) {
      release();
      client_ = other.client_;
      data_ = other.data_;
      w_ = other.w_;
      h_ = other.h_;
      vp_ = other.vp_;
      acquired_ = other.acquired_;
      other.client_ = nullptr;
      other.data_ = nullptr;
      other.w_ = 0;
      other.h_ = 0;
      other.vp_ = {};
      other.acquired_ = false;
    }
    return *this;
  }

  bool valid() const noexcept { return acquired_ && data_ != nullptr && w_ > 0 && h_ > 0; }
  explicit operator bool() const noexcept { return valid(); }
  const uint16_t *data() const noexcept { return data_; }
  int width() const noexcept { return w_; }
  int height() const noexcept { return h_; }
  const VideoFrameViewport &viewport() const noexcept { return vp_; }

  void release() noexcept {
    if (acquired_ && client_ != nullptr) {
      client_->release_frame();
    }
    acquired_ = false;
    data_ = nullptr;
    w_ = 0;
    h_ = 0;
    vp_ = {};
  }

 private:
  LatterVideoClient *client_{nullptr};
  const uint16_t *data_{nullptr};
  int w_{0};
  int h_{0};
  VideoFrameViewport vp_{};
  bool acquired_{false};
};

namespace video_detail {

struct VideoDecoderContext;
using AcquireBackFn = int (*)(void *ctx) noexcept;
using CommitBackFn = void (*)(void *ctx, int back_idx, int decoded_w, int decoded_h) noexcept;
using CancelCheckFn = bool (*)(void *ctx) noexcept;

VideoDecoderContext *video_decoder_instance() noexcept;
void video_decoder_free(VideoDecoderContext *dec) noexcept;
bool video_decoder_ensure(VideoDecoderContext *dec, uint16_t max_w, uint16_t max_h,
                          uint8_t *&out_jpeg_buf, uint16_t *(&out_fb)[2]) noexcept;
bool video_decoder_is_hw_jpeg() noexcept;
bool video_decoder_decode_frame(VideoDecoderContext *dec,
                                const uint8_t *jpeg_data, size_t jpeg_len,
                                AcquireBackFn acquire_back_fn,
                                CommitBackFn commit_back_fn,
                                CancelCheckFn is_cancelled_fn,
                                void *cb_ctx,
                                int &out_w, int &out_h) noexcept;

// Thread-safe standalone single-image JPEG decode into PSRAM RGB565 (`psram_raw_alloc`),
// sharing ESP32-P4's HW JPEG DMA engine under an internal mutex or running an isolated
// PSRAM software workspace on ESP32-S3, fitted aspect-preservingly within `(target_w, target_h)`.
bool video_decoder_decode_single_jpeg(const uint8_t *jpeg_data, size_t jpeg_len,
                                      uint16_t target_w, uint16_t target_h,
                                      CancelCheckFn is_cancelled_fn,
                                      void *cb_ctx,
                                      uint16_t *&out_px, int &out_w, int &out_h) noexcept;

}  // namespace video_detail

}  // namespace latter_core
