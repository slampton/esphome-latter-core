// ==============================================================================
// Latter Core: ESP32 Full-Duplex Binary WebSocket Audio Task (intercom_client_esp.cpp)
// ==============================================================================
// Connects to HA's signed /api/latter/intercom/ws/{slug} over esp_transport_tcp
// or esp_transport_ssl (TLS + esp_crt_bundle), relays 16 kHz mono PCM16 20 ms
// frames bidirectionally on a PSRAM-stacked esphome::StaticTask, runs on-device
// ESP-SR AEC+NS when available, and upsamples downlink 16->48 kHz into
// intercom_mixing_input. Host builds compile a clean deterministic stub.
// ==============================================================================

#if __has_include("hal_intercom_audio.h")
#include "hal_intercom_audio.h"
#else
#include "../../include/hal_intercom_audio.h"
#endif

#if __has_include("latter_prof.h")
#include "latter_prof.h"
#else
#include "../../include/latter_prof.h"
#endif

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#if __has_include("esphome/core/log.h")
#include "esphome/core/log.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#if defined(USE_ESP32) && !defined(LATTER_HOST_TEST) && \
    __has_include(<esp_transport.h>) && __has_include(<esp_transport_tcp.h>) && \
    __has_include(<freertos/semphr.h>)
#define LATTER_INTERCOM_ESP32_NET 1

#include <esp_heap_caps.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <esp_transport.h>
#include <esp_transport_tcp.h>
#if __has_include(<esp_transport_ssl.h>)
#include <esp_transport_ssl.h>
#define LATTER_INTERCOM_HAS_SSL 1
#else
#define LATTER_INTERCOM_HAS_SSL 0
#endif
#if __has_include(<esp_crt_bundle.h>) && defined(CONFIG_MBEDTLS_CERTIFICATE_BUNDLE)
#include <esp_crt_bundle.h>
#define LATTER_INTERCOM_HAS_CRT_BUNDLE 1
#else
#define LATTER_INTERCOM_HAS_CRT_BUNDLE 0
#endif
#include "esphome/core/static_task.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#else
#define LATTER_INTERCOM_ESP32_NET 0
#endif

namespace latter_core {

#if LATTER_INTERCOM_ESP32_NET

namespace {

constexpr const char *kIntercomTag = "latter_intercom";
constexpr uint32_t kIntercomTaskStackBytes = 12288U;
#ifdef tskIDLE_PRIORITY
constexpr UBaseType_t kIntercomTaskPriority = tskIDLE_PRIORITY + 2U;
#else
constexpr UBaseType_t kIntercomTaskPriority = 2U;
#endif
#if defined(portNUM_PROCESSORS) && (portNUM_PROCESSORS > 1)
constexpr BaseType_t kIntercomTaskCore = 1;
#else
constexpr BaseType_t kIntercomTaskCore = tskNO_AFFINITY;
#endif
constexpr int kWsConnectTimeoutMs = 2000;
constexpr int kWsHandshakeTimeoutMs = 2500;
constexpr int kWsPollMs = 5;
constexpr int kWsHandshakeWriteTimeoutMs = 250;
constexpr uint32_t kWsAudioTxMaxWaitMs = 40U;
constexpr size_t kRxJitterPrefillFrames = 3U;      // 60 ms @ 20 ms/frame prefill watermark
constexpr size_t kRxJitterQueueSlots = 8U;         // 160 ms PSRAM jitter ring ceiling
constexpr uint32_t kRxJitterMaxHoldMs = 80U;       // Flush short 1-2 frame tail bursts
constexpr uint32_t kRxJitterReprimeGapMs = 160U;   // Re-prime after talkspurt silence gap
constexpr size_t kMaxQueuedTxMicFrames = 3U;       // Drop stale mic frames on TCP congestion
constexpr int32_t kPttDuckGainQ15 = 2048;          // ~-24 dB during non-AEC PTT transmit
constexpr int32_t kUnityGainQ15 = 32768;           // 0 dB unity

struct RxJitterSlot {
  uint16_t sample_cnt{0U};
  int16_t pcm[kIntercomFrameSamples]{};
};

enum class WsTxResult : uint8_t {
  Sent = 0,
  DroppedClean = 1,
  TransportError = 2,
};

inline uint32_t ic_now_ms() noexcept {
  return static_cast<uint32_t>(esp_timer_get_time() / 1000LL);
}

bool write_all(esp_transport_handle_t t, const uint8_t *buf, size_t len,
               int per_call_timeout_ms = kWsHandshakeWriteTimeoutMs) noexcept {
  size_t off = 0U;
  while (off < len) {
    const int w = esp_transport_write(
        t, reinterpret_cast<const char *>(buf + off), static_cast<int>(len - off), per_call_timeout_ms);
    if (w <= 0) return false;
    off += static_cast<size_t>(w);
  }
  return true;
}

// Cap total per-frame WS write wait to `max_wait_ms` (40 ms) so TCP TX congestion never starves RX speaker playout.
// If 0 bytes of the RFC 6455 frame were written before the deadline, drops the frame cleanly without breaking WS framing;
// if a partial frame was written and cannot finish within the deadline, signals TransportError for clean reconnect.
WsTxResult write_ws_frame_bounded(esp_transport_handle_t t,
                                  const uint8_t *buf,
                                  size_t len,
                                  uint32_t max_wait_ms = kWsAudioTxMaxWaitMs) noexcept {
  if (t == nullptr || buf == nullptr || len == 0U) return WsTxResult::TransportError;
  const uint32_t start_ms = ic_now_ms();
  const int pw = esp_transport_poll_write(t, static_cast<int>(max_wait_ms));
  if (pw < 0) return WsTxResult::TransportError;
  if (pw == 0) return WsTxResult::DroppedClean;

  size_t off = 0U;
  while (off < len) {
    const uint32_t elapsed = monotonic_elapsed_ms(ic_now_ms(), start_ms);
    if (elapsed >= max_wait_ms) {
      return (off == 0U) ? WsTxResult::DroppedClean : WsTxResult::TransportError;
    }
    const int rem_ms = static_cast<int>(max_wait_ms - elapsed);
    const int w = esp_transport_write(
        t, reinterpret_cast<const char *>(buf + off), static_cast<int>(len - off), rem_ms);
    if (w < 0) return WsTxResult::TransportError;
    if (w == 0) {
      return (off == 0U) ? WsTxResult::DroppedClean : WsTxResult::TransportError;
    }
    off += static_cast<size_t>(w);
  }
  return WsTxResult::Sent;
}

}  // namespace

struct LatterIntercomClient::Impl {
  SemaphoreHandle_t ctrl_mtx{nullptr};
  esphome::StaticTask static_task{};
  bool task_started{false};
  std::atomic<TaskHandle_t> task_handle{nullptr};

  std::atomic<bool> stop_requested{true};
  std::atomic<bool> task_running{false};
  std::atomic<bool> connected{false};
  std::atomic<bool> aec_active{false};
  std::atomic<uint8_t> duplex_mode{static_cast<uint8_t>(IntercomDuplexMode::Idle)};
  std::atomic<bool> muted{false};
  std::atomic<bool> talking{false};
  std::atomic<uint32_t> session_gen{0U};

  std::string target_url{};

  IntercomSpeakerWriteFn spk_write_fn{nullptr};
  void *spk_ctx{nullptr};
  uint8_t spk_channels{1U};

  // Lock-free 4096-sample (~256 ms @ 16 kHz) mic capture ring & session-scoped echo timeline (PSRAM).
  IntercomPcmRing<4096U> *mic_ring{nullptr};
  EchoRefTimeline *echo_ref{nullptr};
  std::atomic<bool> echo_ref_live{false};
  std::atomic<uint32_t> echo_ref_readers{0U};
  WsFrameDecoder *ws_dec{nullptr};
  IntercomUpsampler3x upsampler{};
  IntercomAecProcessor aec{};
  IntercomEchoSuppressor echo_sup{};
  IntercomSpeechAgc speech_agc{};

  std::atomic<uint32_t> stat_tx_frames{0U};
  std::atomic<uint32_t> stat_rx_frames{0U};
  std::atomic<uint32_t> stat_rx_drops{0U};
  std::atomic<uint32_t> stat_mic_drops{0U};
  std::atomic<uint32_t> stat_reconnects{0U};
  std::atomic<uint16_t> stat_raw_mic_rms{0U};
  std::atomic<uint16_t> stat_post_aec_rms{0U};
  std::atomic<uint16_t> stat_mic_rms{0U};
  std::atomic<uint16_t> stat_spk_rms{0U};
  std::atomic<uint16_t> stat_agc_gain_x10{35U};
  std::atomic<uint8_t> stat_sup_gain_pct{100U};
  std::atomic<int16_t> stat_ref_lat_ms{0};
  std::atomic<bool> stat_ref_hw_locked{false};
  std::atomic<bool> stat_aec_converged{false};

  bool ensure_init() noexcept {
    if (ctrl_mtx == nullptr) {
      ctrl_mtx = xSemaphoreCreateMutex();
    }
    if (mic_ring == nullptr) {
      void *mem = heap_caps_malloc(sizeof(IntercomPcmRing<4096U>), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (mem != nullptr) mic_ring = new (mem) IntercomPcmRing<4096U>();
    }
    if (ws_dec == nullptr) {
      void *mem = heap_caps_malloc(sizeof(WsFrameDecoder), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (mem != nullptr) ws_dec = new (mem) WsFrameDecoder();
    }
    return ctrl_mtx != nullptr && mic_ring != nullptr && ws_dec != nullptr;
  }

  bool acquire_echo_ref() noexcept {
    if (echo_ref != nullptr) {
      echo_ref->reset();
      echo_ref_live.store(true, std::memory_order_release);
      return true;
    }
    void *mem = heap_caps_malloc(sizeof(EchoRefTimeline), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (mem == nullptr) return false;
    echo_ref = new (mem) EchoRefTimeline();
    echo_ref_live.store(true, std::memory_order_release);
    return true;
  }

  void release_echo_ref() noexcept {
    echo_ref_live.store(false, std::memory_order_release);
    while (echo_ref_readers.load(std::memory_order_acquire) != 0U) {
      vTaskDelay(1);
    }
    if (echo_ref != nullptr) {
      echo_ref->~EchoRefTimeline();
      heap_caps_free(echo_ref);
      echo_ref = nullptr;
    }
  }

  esp_transport_handle_t connect_and_handshake(const ParsedWsUrl &url,
                                               char *hdr_buf,
                                               size_t hdr_cap,
                                               int &out_http_status) noexcept {
    out_http_status = 0;
    esp_transport_handle_t t = nullptr;
    if (url.use_tls) {
#if LATTER_INTERCOM_HAS_SSL
      t = esp_transport_ssl_init();
      if (t == nullptr) return nullptr;
#if LATTER_INTERCOM_HAS_CRT_BUNDLE
      esp_transport_ssl_crt_bundle_attach(t, esp_crt_bundle_attach);
#endif
#else
      return nullptr;
#endif
    } else {
      t = esp_transport_tcp_init();
      if (t == nullptr) return nullptr;
    }

    if (esp_transport_connect(t, url.host.c_str(), static_cast<int>(url.port), kWsConnectTimeoutMs) != 0) {
      esp_transport_close(t);
      esp_transport_destroy(t);
      return nullptr;
    }

    uint8_t nonce[16];
    esp_fill_random(nonce, sizeof(nonce));
    const std::string key_b64 = ws_encode_client_key(nonce);
    const std::string expected_accept = ws_compute_accept_key(key_b64);
    const std::string req = ws_build_upgrade_request(url, key_b64);

    if (!write_all(t, reinterpret_cast<const uint8_t *>(req.data()), req.size())) {
      esp_transport_close(t);
      esp_transport_destroy(t);
      return nullptr;
    }

    // Read HTTP response headers until \r\n\r\n using caller-provided PSRAM scratch (off-stack).
    size_t hdr_len = 0U;
    size_t hdr_end = std::string::npos;
    const uint32_t hs_start_ms = ic_now_ms();
    while (hdr_buf != nullptr && hdr_len + 1U < hdr_cap &&
           !stop_requested.load(std::memory_order_acquire)) {
      const uint32_t elapsed = monotonic_elapsed_ms(ic_now_ms(), hs_start_ms);
      if (elapsed >= static_cast<uint32_t>(kWsHandshakeTimeoutMs)) break;
      const uint32_t rem = static_cast<uint32_t>(kWsHandshakeTimeoutMs) - elapsed;
      const int slice_ms = static_cast<int>(std::min<uint32_t>(50U, rem));
      const int pr = esp_transport_poll_read(t, slice_ms);
      if (pr < 0) break;
      if (pr == 0) continue;
      const int r = esp_transport_read(
          t, hdr_buf + hdr_len, static_cast<int>(hdr_cap - 1U - hdr_len), 0);
      if (r < 0) break;
      if (r == 0) {
        if (!url.use_tls) break;  // Plain TCP readable + 0 bytes == immediate FIN
        vTaskDelay(1);
        continue;
      }
      hdr_len += static_cast<size_t>(r);
      hdr_buf[hdr_len] = '\0';
      const char *found = std::strstr(hdr_buf, "\r\n\r\n");
      if (found != nullptr) {
        hdr_end = static_cast<size_t>(found - hdr_buf) + 4U;
        break;
      }
    }

    if (hdr_len > 0U) {
      out_http_status = ws_extract_http_status_code(
          std::string_view(hdr_buf, (hdr_end != std::string::npos) ? hdr_end : hdr_len));
    }
    if (hdr_end == std::string::npos ||
        !ws_validate_upgrade_response(std::string_view(hdr_buf, hdr_end), expected_accept)) {
      esp_transport_close(t);
      esp_transport_destroy(t);
      return nullptr;
    }

    ws_dec->reset();
    if (hdr_len > hdr_end) {
      ws_dec->feed(reinterpret_cast<const uint8_t *>(hdr_buf + hdr_end), hdr_len - hdr_end);
    }
    return t;
  }

  void run_session() noexcept {
    std::string url_copy;
    if (xSemaphoreTake(ctrl_mtx, pdMS_TO_TICKS(100)) == pdTRUE) {
      url_copy = target_url;
      xSemaphoreGive(ctrl_mtx);
    }
    const ParsedWsUrl parsed = parse_ws_url(url_copy);
    if (!parsed.valid) return;

    if (!acquire_echo_ref()) return;
    mic_ring->flush_consumer();
    upsampler.reset();
    echo_sup.reset();
    speech_agc.reset();

    const auto init_mode = static_cast<IntercomDuplexMode>(duplex_mode.load(std::memory_order_acquire));
    bool aec_init_attempted = false;
    if (init_mode == IntercomDuplexMode::FullDuplex) {
      aec_init_attempted = true;
      aec_active.store(aec.init(), std::memory_order_release);
    } else {
      aec.deinit();
      aec_active.store(false, std::memory_order_release);
    }

    stat_tx_frames.store(0U, std::memory_order_relaxed);
    stat_rx_frames.store(0U, std::memory_order_relaxed);
    stat_rx_drops.store(0U, std::memory_order_relaxed);
    stat_mic_drops.store(0U, std::memory_order_relaxed);
    stat_reconnects.store(0U, std::memory_order_relaxed);
    stat_raw_mic_rms.store(0U, std::memory_order_relaxed);
    stat_post_aec_rms.store(0U, std::memory_order_relaxed);
    stat_mic_rms.store(0U, std::memory_order_relaxed);
    stat_spk_rms.store(0U, std::memory_order_relaxed);
    stat_agc_gain_x10.store(speech_agc.gain_x10(), std::memory_order_relaxed);
    stat_sup_gain_pct.store(100U, std::memory_order_relaxed);
    stat_ref_lat_ms.store(0, std::memory_order_relaxed);
    stat_ref_hw_locked.store(false, std::memory_order_relaxed);
    stat_aec_converged.store(false, std::memory_order_relaxed);

    // Heap-allocated frame scratch buffers (keeps task stack tiny and predictable).
    auto *rx_tmp = static_cast<uint8_t *>(heap_caps_malloc(1024U, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    auto *tx_ws_buf = static_cast<uint8_t *>(heap_caps_malloc(kIntercomFrameTotalBytes + 16U, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    auto *tx_pkt_buf = static_cast<uint8_t *>(heap_caps_malloc(kIntercomFrameTotalBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    auto *mic_pcm = static_cast<int16_t *>(heap_caps_malloc(kIntercomFramePcmBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    auto *ref_pcm = static_cast<int16_t *>(heap_caps_malloc(kIntercomFramePcmBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    auto *aec_out = static_cast<int16_t *>(heap_caps_malloc(kIntercomFramePcmBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    auto *spk_48k = static_cast<int16_t *>(
        heap_caps_malloc(kIntercomOutFrameSamples * 2U * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    auto *rx_jitter = static_cast<RxJitterSlot *>(
        heap_caps_malloc(sizeof(RxJitterSlot) * kRxJitterQueueSlots, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));

    if (rx_tmp == nullptr || tx_ws_buf == nullptr || tx_pkt_buf == nullptr ||
        mic_pcm == nullptr || ref_pcm == nullptr || aec_out == nullptr ||
        spk_48k == nullptr || rx_jitter == nullptr) {
      heap_caps_free(rx_tmp);
      heap_caps_free(tx_ws_buf);
      heap_caps_free(tx_pkt_buf);
      heap_caps_free(mic_pcm);
      heap_caps_free(ref_pcm);
      heap_caps_free(aec_out);
      heap_caps_free(spk_48k);
      heap_caps_free(rx_jitter);
      aec.deinit();
      aec_active.store(false, std::memory_order_release);
      release_echo_ref();
      return;
    }

    uint16_t tx_seq = 0U;
    uint32_t tx_frames = 0U;
    uint32_t rx_frames = 0U;
    uint32_t rx_drops = 0U;
    uint32_t tx_congestion_drops = 0U;
    uint32_t reconnects = 0U;
    uint32_t backoff_attempt = 0U;
    uint32_t last_prof_ms = ic_now_ms();
    const uint32_t start_gen = session_gen.load(std::memory_order_acquire);

    auto wait_reconnect_backoff = [&](uint32_t delay_ms) noexcept {
      uint32_t waited_ms = 0U;
      while (waited_ms < delay_ms &&
             !stop_requested.load(std::memory_order_acquire) &&
             session_gen.load(std::memory_order_acquire) == start_gen) {
        const uint32_t slice_ms = std::min<uint32_t>(50U, delay_ms - waited_ms);
        vTaskDelay(pdMS_TO_TICKS(slice_ms));
        waited_ms += slice_ms;
      }
    };

    while (!stop_requested.load(std::memory_order_acquire) &&
           session_gen.load(std::memory_order_acquire) == start_gen) {
      int http_status = 0;
      esp_transport_handle_t t =
          connect_and_handshake(parsed, reinterpret_cast<char *>(rx_tmp), 1024U, http_status);
      if (t == nullptr) {
        connected.store(false, std::memory_order_release);
        if (ws_is_terminal_http_status(http_status)) {
          ESP_LOGW(kIntercomTag, "Intercom WS handshake rejected with terminal HTTP %d; aborting",
                   http_status);
          stop_requested.store(true, std::memory_order_release);
          break;
        }
        const uint32_t backoff_ms = compute_intercom_reconnect_backoff_ms(backoff_attempt);
        if (backoff_attempt < 8U) ++backoff_attempt;
        ++reconnects;
        stat_reconnects.store(reconnects, std::memory_order_relaxed);
        wait_reconnect_backoff(backoff_ms);
        continue;
      }

      // Flush audio DSP buffers right after handshake completes (consumer-only flush on mic_ring
      // so the concurrent I2S mic producer task never races producer-owned head_/ts_ fields).
      mic_ring->flush_consumer();
      echo_ref->reset();
      upsampler.reset();
      aec.flush_fifo();
      echo_sup.reset();
      speech_agc.reset();

      size_t rx_q_head = 0U;
      size_t rx_q_tail = 0U;
      size_t rx_q_count = 0U;
      bool rx_primed = false;
      uint32_t rx_first_queued_ms = 0U;
      uint32_t rx_last_arrival_ms = 0U;
      const uint32_t session_rx_base = rx_frames;
      const uint32_t session_tx_base = tx_frames;

      connected.store(true, std::memory_order_release);
      LATTER_PROF_LOGI("[PROF:INTERCOM] connected aec=%d mode=%u recon=%lu host=%s:%u",
                       aec_active.load(std::memory_order_relaxed) ? 1 : 0,
                       static_cast<unsigned>(duplex_mode.load(std::memory_order_relaxed)),
                       static_cast<unsigned long>(reconnects),
                       parsed.host.c_str(), static_cast<unsigned>(parsed.port));

      bool link_ok = true;
      const char *disc_reason = "stop";
      bool was_tx = false;
      uint64_t mic_pop_total_16k = 0ULL;
      uint16_t rx_recent_rms = 0U;
      uint32_t rx_recent_ms = 0U;
      uint8_t zero_read_streak = 0U;
      while (link_ok && !stop_requested.load(std::memory_order_acquire) &&
             session_gen.load(std::memory_order_acquire) == start_gen) {
        const auto cur_mode = static_cast<IntercomDuplexMode>(duplex_mode.load(std::memory_order_acquire));
        const bool is_muted = muted.load(std::memory_order_acquire);
        const bool is_talking = talking.load(std::memory_order_acquire);

        // Late-upgrade AEC at most once per session if started in Listen and upgraded to FullDuplex
        if (cur_mode == IntercomDuplexMode::FullDuplex && !aec_init_attempted) {
          aec_init_attempted = true;
          aec_active.store(aec.init(), std::memory_order_release);
        }

        // 1. Poll & drain incoming WebSocket frames (clamped to decoder free space).
        //    On plain TCP, poll_read() > 0 followed by read() == 0 is immediate peer FIN/EOF.
        //    On TLS, transient WANT_READ can return 0 briefly, so yield and treat 20 consecutive
        //    zero reads on a readable socket as TLS EOF rather than spinning Core 1 at 100%.
        const size_t dec_space = ws_dec->free_space();
        if (dec_space > 0U) {
          const int pr = esp_transport_poll_read(t, kWsPollMs);
          if (pr < 0) {
            disc_reason = "poll_err";
            link_ok = false;
            break;
          }
          if (pr == 0) {
            zero_read_streak = 0U;
          } else if (pr > 0) {
            const size_t want_read = std::min<size_t>(1024U, dec_space);
            const int r = esp_transport_read(
                t, reinterpret_cast<char *>(rx_tmp), static_cast<int>(want_read), 0);
            if (r < 0) {
              disc_reason = "read_err";
              link_ok = false;
              break;
            }
            if (r == 0) {
              if (!parsed.use_tls) {
                disc_reason = "tcp_eof";
                link_ok = false;
                break;
              }
              if (++zero_read_streak >= 20U) {
                disc_reason = "tls_eof";
                link_ok = false;
                break;
              }
              if (zero_read_streak >= 2U) {
                vTaskDelay(1);
              }
            } else {
              zero_read_streak = 0U;
              if (!ws_dec->feed(rx_tmp, static_cast<size_t>(r))) {
                disc_reason = "ws_feed";
                link_ok = false;
                break;
              }
            }
          }
        }
        if (ws_dec->buffered_bytes() > 0U) {
          WsDecodedFrame frame{};
          size_t consumed = 0U;
          while (ws_dec->next_frame(frame, consumed)) {
            if (frame.opcode == WsOpcode::Binary) {
              uint8_t flags = 0U;
              uint16_t seq = 0U;
              uint32_t ts = 0U;
              const uint8_t *pcm_bytes = nullptr;
              size_t sample_cnt = 0U;
              if (unpack_intercom_audio_frame(frame.payload, frame.length, flags, seq, ts,
                                              pcm_bytes, sample_cnt) &&
                  sample_cnt > 0U && sample_cnt <= kIntercomFrameSamples) {
                const uint32_t pkt_now_ms = ic_now_ms();
                if (rx_primed && rx_q_count == 0U && rx_last_arrival_ms != 0U &&
                    monotonic_elapsed_ms(pkt_now_ms, rx_last_arrival_ms) >= kRxJitterReprimeGapMs) {
                  rx_primed = false;
                }
                rx_last_arrival_ms = pkt_now_ms;
                if (rx_q_count >= kRxJitterQueueSlots) {
                  rx_q_tail = (rx_q_tail + 1U) % kRxJitterQueueSlots;
                  --rx_q_count;
                  ++rx_drops;
                }
                RxJitterSlot &slot = rx_jitter[rx_q_head];
                slot.sample_cnt = static_cast<uint16_t>(sample_cnt);
                std::memcpy(slot.pcm, pcm_bytes, sample_cnt * sizeof(int16_t));
                rx_q_head = (rx_q_head + 1U) % kRxJitterQueueSlots;
                if (rx_q_count == 0U) {
                  rx_first_queued_ms = pkt_now_ms;
                }
                ++rx_q_count;
                if (!rx_primed && rx_q_count >= kRxJitterPrefillFrames) {
                  rx_primed = true;
                }
                ++rx_frames;
              }
            } else if (frame.opcode == WsOpcode::Ping) {
              const size_t pong_len = ws_encode_client_frame(
                  tx_ws_buf, kIntercomFrameTotalBytes + 16U, WsOpcode::Pong,
                  frame.payload, std::min<size_t>(frame.length, 125U), esp_random());
              if (pong_len > 0U &&
                  write_ws_frame_bounded(t, tx_ws_buf, pong_len, kWsAudioTxMaxWaitMs) ==
                      WsTxResult::TransportError) {
                disc_reason = "pong_tx";
                link_ok = false;
              }
            } else if (frame.opcode == WsOpcode::Close) {
              disc_reason = "ws_close";
              link_ok = false;
            }
            ws_dec->consume(consumed);
            if (!link_ok) break;
          }
          if (ws_dec->has_error()) {
            disc_reason = "ws_err";
            link_ok = false;
            break;
          }
        }

        // Release queued RX jitter frames into intercom_mixing_input once the 3-frame (60 ms)
        // prefill watermark is reached (or after 80 ms hold for short 1-2 frame tail spurts).
        if (link_ok && rx_q_count > 0U) {
          if (!rx_primed &&
              monotonic_elapsed_ms(ic_now_ms(), rx_first_queued_ms) >= kRxJitterMaxHoldMs) {
            rx_primed = true;
          }
          if (rx_primed) {
            const bool duck_rx =
                (cur_mode == IntercomDuplexMode::Ptt) && is_talking && !is_muted;
            size_t drain_budget = 3U;
            while (rx_q_count > 0U && drain_budget-- > 0U) {
              const RxJitterSlot &slot = rx_jitter[rx_q_tail];
              const size_t sample_cnt = slot.sample_cnt;
              const size_t out_vals = upsampler.process(
                  slot.pcm, sample_cnt, spk_48k, spk_channels,
                  duck_rx ? kPttDuckGainQ15 : kUnityGainQ15);
              if (spk_write_fn != nullptr && out_vals > 0U) {
                const size_t want_bytes = out_vals * sizeof(int16_t);
                const size_t written = spk_write_fn(
                    spk_ctx, reinterpret_cast<const uint8_t *>(spk_48k), want_bytes, 10U);
                if (written < want_bytes) ++rx_drops;
                const size_t bytes_per_frame_48k = sizeof(int16_t) * spk_channels;
                const uint32_t accepted_48k =
                    static_cast<uint32_t>(written / bytes_per_frame_48k);
                if (accepted_48k > 0U) {
                  echo_ref->push_written(slot.pcm, sample_cnt, accepted_48k);
                }
              }
              const uint16_t pkt_rms = compute_intercom_pcm_rms(slot.pcm, sample_cnt);
              stat_spk_rms.store(pkt_rms, std::memory_order_relaxed);
              rx_recent_rms = pkt_rms;
              rx_recent_ms = ic_now_ms();
              rx_q_tail = (rx_q_tail + 1U) % kRxJitterQueueSlots;
              --rx_q_count;
            }
          }
        }

        // Trim stale queued mic audio if TCP congestion caused backlog > kMaxQueuedTxMicFrames.
        if (mic_ring->available() > kIntercomFrameSamples * kMaxQueuedTxMicFrames) {
          const size_t excess_frames =
              (mic_ring->available() / kIntercomFrameSamples) - kMaxQueuedTxMicFrames;
          const size_t dropped_samples =
              mic_ring->discard_oldest(excess_frames * kIntercomFrameSamples);
          mic_pop_total_16k += static_cast<uint64_t>(dropped_samples);
        }

        // 2. Drain 20 ms mic frames -> HW-timestamped AEC/NS -> Echo Suppressor -> Far-End-Safe AGC -> WS TX
        while (link_ok && mic_ring->available() >= kIntercomFrameSamples) {
          int64_t mic_ts_us = 0;
          const size_t popped = mic_ring->pop_timed(mic_pcm, kIntercomFrameSamples, mic_ts_us);
          const uint64_t frame_mic_idx = mic_pop_total_16k;
          mic_pop_total_16k += static_cast<uint64_t>(popped);
          const bool ref_locked =
              echo_ref->pop_aligned(frame_mic_idx, mic_ts_us, ref_pcm, kIntercomFrameSamples);
          const bool should_tx =
              !is_muted &&
              (cur_mode == IntercomDuplexMode::FullDuplex ||
               (cur_mode == IntercomDuplexMode::Ptt && is_talking));
          if (!should_tx) {
            if (was_tx) {
              aec.flush_fifo();
              echo_sup.reset();
              speech_agc.reset();
              was_tx = false;
            }
            continue;
          }
          was_tx = true;
          // Feed unclipped linear mic samples directly into AEC (no pre-AEC digital clipping).
          const uint16_t raw_rms = compute_intercom_pcm_rms(mic_pcm, kIntercomFrameSamples);
          const uint16_t ref_rms = compute_intercom_pcm_rms(ref_pcm, kIntercomFrameSamples);
          const bool use_aec =
              (cur_mode == IntercomDuplexMode::FullDuplex) && aec_active.load(std::memory_order_relaxed);
          if (use_aec) {
            aec.process(mic_pcm, ref_pcm, aec_out, kIntercomFrameSamples);
          } else {
            std::memcpy(aec_out, mic_pcm, kIntercomFramePcmBytes);
          }
          const uint16_t rx_in_flight =
              (rx_recent_ms != 0U && monotonic_elapsed_ms(ic_now_ms(), rx_recent_ms) <= 120U)
                  ? rx_recent_rms
                  : 0U;
          const IntercomEchoSuppressor::Result sup =
              (cur_mode == IntercomDuplexMode::FullDuplex)
                  ? echo_sup.process(aec_out, kIntercomFrameSamples, raw_rms, ref_rms,
                                     rx_in_flight, use_aec)
                  : IntercomEchoSuppressor::Result{
                        compute_intercom_pcm_rms(aec_out, kIntercomFrameSamples),
                        compute_intercom_pcm_rms(aec_out, kIntercomFrameSamples),
                        false, false, 100U};
          const uint16_t tx_rms =
              speech_agc.process(aec_out, kIntercomFrameSamples, sup.far_end_active);
          const uint8_t flags = static_cast<uint8_t>(
              kIntercomFlagTalking | (use_aec ? kIntercomFlagAecOn : 0U));
          const size_t pkt_len = pack_intercom_audio_frame(
              tx_pkt_buf, kIntercomFrameTotalBytes, aec_out, kIntercomFrameSamples,
              ++tx_seq, ic_now_ms(), flags);
          const size_t ws_len = ws_encode_client_frame(
              tx_ws_buf, kIntercomFrameTotalBytes + 16U, WsOpcode::Binary,
              tx_pkt_buf, pkt_len, esp_random());
          if (ws_len == 0U) {
            disc_reason = "tx_err";
            link_ok = false;
            break;
          }
          const WsTxResult tx_res = write_ws_frame_bounded(t, tx_ws_buf, ws_len, kWsAudioTxMaxWaitMs);
          if (tx_res == WsTxResult::TransportError) {
            disc_reason = "tx_err";
            link_ok = false;
            break;
          }
          if (tx_res == WsTxResult::DroppedClean) {
            ++tx_congestion_drops;
            // Yield back to RX polling immediately so congested uplink never starves speaker playout.
            break;
          }
          ++tx_frames;
          stat_raw_mic_rms.store(raw_rms, std::memory_order_relaxed);
          stat_post_aec_rms.store(sup.post_aec_rms, std::memory_order_relaxed);
          stat_mic_rms.store(tx_rms, std::memory_order_relaxed);
          stat_agc_gain_x10.store(speech_agc.gain_x10(), std::memory_order_relaxed);
          stat_sup_gain_pct.store(sup.gain_pct, std::memory_order_relaxed);
          stat_ref_hw_locked.store(ref_locked, std::memory_order_relaxed);
          stat_aec_converged.store(sup.aec_converged, std::memory_order_relaxed);
          stat_ref_lat_ms.store(echo_ref->last_est_latency_ms(), std::memory_order_relaxed);
        }

        if ((rx_frames > session_rx_base) || (tx_frames - session_tx_base >= 5U)) {
          backoff_attempt = 0U;
        }

        stat_tx_frames.store(tx_frames, std::memory_order_relaxed);
        stat_rx_frames.store(rx_frames, std::memory_order_relaxed);
        stat_rx_drops.store(rx_drops, std::memory_order_relaxed);
        stat_mic_drops.store(
            mic_ring->dropped_samples() +
                static_cast<uint32_t>(tx_congestion_drops * kIntercomFrameSamples),
            std::memory_order_relaxed);
        stat_reconnects.store(reconnects, std::memory_order_relaxed);

        const uint32_t now = ic_now_ms();
        if (monotonic_elapsed_ms(now, last_prof_ms) >= 5000U) {
          last_prof_ms = now;
          const uint16_t gx10 = stat_agc_gain_x10.load(std::memory_order_relaxed);
          LATTER_PROF_LOGI(
              "[PROF:INTERCOM] tx=%lu rx=%lu rx_drop=%lu mic_drop=%lu aec=%d lock=%d conv=%d lat=%dms raw=%u post=%u rms=%u/%u sup=%u%% agc=%u.%ux int=%uKB psram=%uKB",
              static_cast<unsigned long>(tx_frames), static_cast<unsigned long>(rx_frames),
              static_cast<unsigned long>(rx_drops),
              static_cast<unsigned long>(mic_ring->dropped_samples()),
              aec_active.load(std::memory_order_relaxed) ? 1 : 0,
              stat_ref_hw_locked.load(std::memory_order_relaxed) ? 1 : 0,
              stat_aec_converged.load(std::memory_order_relaxed) ? 1 : 0,
              static_cast<int>(stat_ref_lat_ms.load(std::memory_order_relaxed)),
              static_cast<unsigned>(stat_raw_mic_rms.load(std::memory_order_relaxed)),
              static_cast<unsigned>(stat_post_aec_rms.load(std::memory_order_relaxed)),
              static_cast<unsigned>(stat_mic_rms.load(std::memory_order_relaxed)),
              static_cast<unsigned>(stat_spk_rms.load(std::memory_order_relaxed)),
              static_cast<unsigned>(stat_sup_gain_pct.load(std::memory_order_relaxed)),
              static_cast<unsigned>(gx10 / 10U), static_cast<unsigned>(gx10 % 10U),
              static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024U),
              static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024U));
        }
      }

      if (!link_ok || session_gen.load(std::memory_order_acquire) != start_gen) {
        if (link_ok && !stop_requested.load(std::memory_order_acquire)) {
          disc_reason = "url_chg";
        }
        LATTER_PROF_LOGI("[PROF:INTERCOM] disconnected reason=%s tx=%lu rx=%lu",
                         disc_reason, static_cast<unsigned long>(tx_frames),
                         static_cast<unsigned long>(rx_frames));
      }

      // Send clean RFC 6455 Close frame before tearing down transport (bounded <=40ms)
      const size_t close_len = ws_encode_client_frame(
          tx_ws_buf, kIntercomFrameTotalBytes + 16U, WsOpcode::Close, nullptr, 0U, esp_random());
      if (close_len > 0U) {
        (void)write_ws_frame_bounded(t, tx_ws_buf, close_len, kWsAudioTxMaxWaitMs);
      }
      esp_transport_close(t);
      esp_transport_destroy(t);
      connected.store(false, std::memory_order_release);
      if (!stop_requested.load(std::memory_order_acquire) &&
          session_gen.load(std::memory_order_acquire) == start_gen) {
        const uint32_t backoff_ms = compute_intercom_reconnect_backoff_ms(backoff_attempt);
        if (backoff_attempt < 8U) ++backoff_attempt;
        ++reconnects;
        stat_reconnects.store(reconnects, std::memory_order_relaxed);
        wait_reconnect_backoff(backoff_ms);
      }
    }

    aec.deinit();
    aec_active.store(false, std::memory_order_release);
    connected.store(false, std::memory_order_release);
    release_echo_ref();
    heap_caps_free(rx_tmp);
    heap_caps_free(tx_ws_buf);
    heap_caps_free(tx_pkt_buf);
    heap_caps_free(mic_pcm);
    heap_caps_free(ref_pcm);
    heap_caps_free(aec_out);
    heap_caps_free(spk_48k);
    heap_caps_free(rx_jitter);
  }

  static void task_entry(void *arg) {
    auto *self = static_cast<Impl *>(arg);
    self->task_handle.store(xTaskGetCurrentTaskHandle(), std::memory_order_release);
    for (;;) {
      while (self->stop_requested.load(std::memory_order_acquire)) {
        self->task_running.store(false, std::memory_order_release);
        // Block indefinitely on task notification so idle intercom causes ZERO
        // periodic wakeups during S3 light-sleep.
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      }
      self->task_running.store(true, std::memory_order_release);
      self->run_session();
      self->task_running.store(false, std::memory_order_release);
    }
  }
};

LatterIntercomClient::LatterIntercomClient() : impl_(new Impl()) {}
LatterIntercomClient::~LatterIntercomClient() {
  stop_and_wait(300U);
  delete impl_;
}

void LatterIntercomClient::bind_speaker_sink(IntercomSpeakerWriteFn write_fn,
                                             void *ctx,
                                             uint8_t out_channels) noexcept {
  if (impl_ == nullptr) return;
  impl_->spk_write_fn = write_fn;
  impl_->spk_ctx = ctx;
  impl_->spk_channels = (out_channels >= 2U) ? 2U : 1U;
}

bool LatterIntercomClient::start(std::string_view ws_url,
                                 IntercomDuplexMode duplex,
                                 bool muted,
                                 bool talking) noexcept {
  if (impl_ == nullptr || ws_url.empty() || !impl_->ensure_init()) return false;
  if (xSemaphoreTake(impl_->ctrl_mtx, pdMS_TO_TICKS(100)) != pdTRUE) return false;
  const bool same_url = (impl_->target_url == ws_url) &&
                        !impl_->stop_requested.load(std::memory_order_acquire);
  impl_->duplex_mode.store(static_cast<uint8_t>(duplex), std::memory_order_release);
  impl_->muted.store(muted, std::memory_order_release);
  impl_->talking.store(talking, std::memory_order_release);
  if (!same_url) {
    impl_->target_url.assign(ws_url.data(), ws_url.size());
    impl_->session_gen.fetch_add(1U, std::memory_order_acq_rel);
    impl_->stop_requested.store(false, std::memory_order_release);
  }
  if (!impl_->task_started) {
    bool ok = false;
#if defined(CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM)
    ok = impl_->static_task.create(
        &Impl::task_entry, "latter_ic", kIntercomTaskStackBytes, impl_,
        kIntercomTaskPriority, /*use_psram=*/true, kIntercomTaskCore);
#endif
    if (!ok) {
      ok = impl_->static_task.create(
          &Impl::task_entry, "latter_ic", kIntercomTaskStackBytes, impl_,
          kIntercomTaskPriority, /*use_psram=*/false, kIntercomTaskCore);
    }
    impl_->task_started = ok;
    if (!ok) {
      impl_->stop_requested.store(true, std::memory_order_release);
      xSemaphoreGive(impl_->ctrl_mtx);
      return false;
    }
    if (TaskHandle_t created = impl_->static_task.get_handle(); created != nullptr) {
      impl_->task_handle.store(created, std::memory_order_release);
    }
  } else if (TaskHandle_t h = impl_->task_handle.load(std::memory_order_acquire); h != nullptr) {
    xTaskNotifyGive(h);
  }
  xSemaphoreGive(impl_->ctrl_mtx);
  return true;
}

void LatterIntercomClient::update_controls(IntercomDuplexMode duplex,
                                           bool muted,
                                           bool talking) noexcept {
  if (impl_ == nullptr) return;
  impl_->duplex_mode.store(static_cast<uint8_t>(duplex), std::memory_order_release);
  impl_->muted.store(muted, std::memory_order_release);
  impl_->talking.store(talking, std::memory_order_release);
}

void LatterIntercomClient::stop() noexcept {
  if (impl_ == nullptr) return;
  impl_->stop_requested.store(true, std::memory_order_release);
  impl_->session_gen.fetch_add(1U, std::memory_order_acq_rel);
}

void LatterIntercomClient::stop_and_wait(uint32_t timeout_ms) noexcept {
  stop();
  if (impl_ == nullptr) return;
  const uint32_t wait_start_ms = ic_now_ms();
  while (impl_->task_running.load(std::memory_order_acquire) &&
         monotonic_elapsed_ms(ic_now_ms(), wait_start_ms) < timeout_ms) {
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

void LatterIntercomClient::on_mic_pcm16(const int16_t *samples,
                                        size_t count,
                                        int64_t capture_time_us) noexcept {
  if (impl_ == nullptr || impl_->mic_ring == nullptr || samples == nullptr || count == 0U) return;
  if (!impl_->task_running.load(std::memory_order_relaxed)) return;
  impl_->mic_ring->push_timed(samples, count, capture_time_us);
}

void LatterIntercomClient::on_speaker_played(uint32_t frames_48k,
                                             int64_t end_ts_us) noexcept {
  if (impl_ == nullptr || frames_48k == 0U || end_ts_us <= 0) return;
  if (!impl_->echo_ref_live.load(std::memory_order_acquire)) return;
  impl_->echo_ref_readers.fetch_add(1U, std::memory_order_acq_rel);
  if (impl_->echo_ref_live.load(std::memory_order_acquire) && impl_->echo_ref != nullptr) {
    impl_->echo_ref->on_speaker_played(frames_48k, end_ts_us);
  }
  impl_->echo_ref_readers.fetch_sub(1U, std::memory_order_release);
}

bool LatterIntercomClient::is_running() const noexcept {
  return impl_ != nullptr && impl_->task_running.load(std::memory_order_acquire);
}

bool LatterIntercomClient::is_connected() const noexcept {
  return impl_ != nullptr && impl_->connected.load(std::memory_order_acquire);
}

bool LatterIntercomClient::aec_active() const noexcept {
  return impl_ != nullptr && impl_->aec_active.load(std::memory_order_acquire);
}

IntercomAudioStats LatterIntercomClient::stats() const noexcept {
  IntercomAudioStats out{};
  if (impl_ == nullptr) return out;
  out.tx_frames = impl_->stat_tx_frames.load(std::memory_order_relaxed);
  out.rx_frames = impl_->stat_rx_frames.load(std::memory_order_relaxed);
  out.rx_drops = impl_->stat_rx_drops.load(std::memory_order_relaxed);
  out.mic_drops = impl_->stat_mic_drops.load(std::memory_order_relaxed);
  out.reconnects = impl_->stat_reconnects.load(std::memory_order_relaxed);
  out.last_raw_mic_rms = impl_->stat_raw_mic_rms.load(std::memory_order_relaxed);
  out.last_post_aec_rms = impl_->stat_post_aec_rms.load(std::memory_order_relaxed);
  out.last_mic_rms = impl_->stat_mic_rms.load(std::memory_order_relaxed);
  out.last_spk_rms = impl_->stat_spk_rms.load(std::memory_order_relaxed);
  out.last_agc_gain_x10 = impl_->stat_agc_gain_x10.load(std::memory_order_relaxed);
  out.last_sup_gain_pct = impl_->stat_sup_gain_pct.load(std::memory_order_relaxed);
  out.last_ref_lat_ms = impl_->stat_ref_lat_ms.load(std::memory_order_relaxed);
  out.ref_hw_locked = impl_->stat_ref_hw_locked.load(std::memory_order_relaxed);
  out.aec_converged = impl_->stat_aec_converged.load(std::memory_order_relaxed);
  out.running = is_running();
  out.connected = is_connected();
  out.aec_active = aec_active();
  return out;
}

#else  // Host test deterministic stub

struct LatterIntercomClient::Impl {
  bool running{false};
  bool connected{false};
  IntercomDuplexMode duplex{IntercomDuplexMode::Idle};
  bool muted{false};
  bool talking{false};
  std::string url{};
  IntercomSpeakerWriteFn spk_write_fn{nullptr};
  void *spk_ctx{nullptr};
  uint8_t spk_channels{1U};
  IntercomAudioStats stats{};
};

LatterIntercomClient::LatterIntercomClient() : impl_(new Impl()) {}
LatterIntercomClient::~LatterIntercomClient() { delete impl_; }

void LatterIntercomClient::bind_speaker_sink(IntercomSpeakerWriteFn write_fn,
                                             void *ctx,
                                             uint8_t out_channels) noexcept {
  if (impl_ == nullptr) return;
  impl_->spk_write_fn = write_fn;
  impl_->spk_ctx = ctx;
  impl_->spk_channels = (out_channels >= 2U) ? 2U : 1U;
}

bool LatterIntercomClient::start(std::string_view ws_url,
                                 IntercomDuplexMode duplex,
                                 bool muted,
                                 bool talking) noexcept {
  if (impl_ == nullptr || ws_url.empty()) return false;
  impl_->url.assign(ws_url.data(), ws_url.size());
  impl_->duplex = duplex;
  impl_->muted = muted;
  impl_->talking = talking;
  impl_->running = true;
  impl_->connected = true;
  return true;
}

void LatterIntercomClient::update_controls(IntercomDuplexMode duplex,
                                           bool muted,
                                           bool talking) noexcept {
  if (impl_ == nullptr) return;
  impl_->duplex = duplex;
  impl_->muted = muted;
  impl_->talking = talking;
}

void LatterIntercomClient::stop() noexcept {
  if (impl_ == nullptr) return;
  impl_->running = false;
  impl_->connected = false;
  impl_->duplex = IntercomDuplexMode::Idle;
  impl_->url.clear();
}

void LatterIntercomClient::stop_and_wait(uint32_t) noexcept {
  stop();
}

void LatterIntercomClient::on_mic_pcm16(const int16_t *, size_t, int64_t) noexcept {}

void LatterIntercomClient::on_speaker_played(uint32_t, int64_t) noexcept {}

bool LatterIntercomClient::is_running() const noexcept {
  return impl_ != nullptr && impl_->running;
}

bool LatterIntercomClient::is_connected() const noexcept {
  return impl_ != nullptr && impl_->connected;
}

bool LatterIntercomClient::aec_active() const noexcept {
  return false;
}

IntercomAudioStats LatterIntercomClient::stats() const noexcept {
  IntercomAudioStats out{};
  if (impl_ == nullptr) return out;
  out = impl_->stats;
  out.running = impl_->running;
  out.connected = impl_->connected;
  return out;
}

#endif  // LATTER_INTERCOM_ESP32_NET

LatterIntercomClient &intercom_audio_client() noexcept {
  static LatterIntercomClient inst{};
  return inst;
}

}  // namespace latter_core
