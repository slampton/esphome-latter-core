#if __has_include("hal_art_loader.h")
#include "hal_art_loader.h"
#include "hal_video_stream.h"
#else
#include "../../include/hal_art_loader.h"
#include "../../include/hal_video_stream.h"
#endif

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif
#if __has_include("esphome/core/log.h")
#include "esphome/core/log.h"
#endif

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>

#if defined(USE_ESP32) && !defined(LATTER_HOST_TEST) && __has_include(<esp_http_client.h>) && \
    __has_include(<freertos/semphr.h>) && (defined(USE_HTTP_REQUEST) || LATTER_HAS_VIDEO_STREAM)
#define LATTER_ART_LOADER_ESP32_NET 1

#include <esp_err.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include "esphome/core/static_task.h"

#if __has_include(<esp_crt_bundle.h>) && defined(CONFIG_MBEDTLS_CERTIFICATE_BUNDLE)
#include <esp_crt_bundle.h>
#define LATTER_ART_LOADER_HAS_CRT_BUNDLE 1
#else
#define LATTER_ART_LOADER_HAS_CRT_BUNDLE 0
#endif

#if defined(USE_WIFI) && __has_include("esphome/components/wifi/wifi_component.h")
#include "esphome/components/wifi/wifi_component.h"
#define LATTER_ART_LOADER_HAS_WIFI 1
#else
#define LATTER_ART_LOADER_HAS_WIFI 0
#endif

#else
#define LATTER_ART_LOADER_ESP32_NET 0
#endif

namespace latter_core {

LATTER_NOINLINE bool fit_rgb565_to_bounds(const uint16_t *src, int src_w, int src_h,
                                          int max_w, int max_h,
                                          uint16_t *&out_px, int &out_w, int &out_h) noexcept {
  out_px = nullptr;
  out_w = 0;
  out_h = 0;
  if (src == nullptr || src_w <= 0 || src_h <= 0 || max_w <= 0 || max_h <= 0) {
    return false;
  }

  if (src_w <= max_w && src_h <= max_h) {
    const size_t bytes = static_cast<size_t>(src_w) * static_cast<size_t>(src_h) * sizeof(uint16_t);
    auto *dst = static_cast<uint16_t *>(psram_raw_alloc(bytes));
    if (dst == nullptr) return false;
    std::memcpy(dst, src, bytes);
    out_px = dst;
    out_w = src_w;
    out_h = src_h;
    return true;
  }

  int fit_w = max_w;
  int fit_h = static_cast<int>(
      (static_cast<int64_t>(src_h) * static_cast<int64_t>(max_w) + src_w / 2) / src_w);
  if (fit_h > max_h) {
    fit_h = max_h;
    fit_w = static_cast<int>(
        (static_cast<int64_t>(src_w) * static_cast<int64_t>(max_h) + src_h / 2) / src_h);
  }
  fit_w = std::clamp(fit_w, 1, max_w);
  fit_h = std::clamp(fit_h, 1, max_h);

  const size_t dst_bytes = static_cast<size_t>(fit_w) * static_cast<size_t>(fit_h) * sizeof(uint16_t);
  auto *dst = static_cast<uint16_t *>(psram_raw_alloc(dst_bytes));
  if (dst == nullptr) return false;

  // Q8 bilinear downsample in RGB565 (zero float, zero extra heap)
  for (int dy = 0; dy < fit_h; ++dy) {
    const int64_t sy_q8 =
        ((static_cast<int64_t>(dy) * 2 + 1) * static_cast<int64_t>(src_h) * 128) / fit_h - 128;
    const int sy0 = std::clamp(static_cast<int>(sy_q8 >> 8), 0, src_h - 1);
    const int sy1 = std::min(sy0 + 1, src_h - 1);
    const uint32_t wy = (sy_q8 <= 0) ? 0U : static_cast<uint32_t>(sy_q8 & 0xFF);
    const uint32_t iwy = 256U - wy;

    const uint16_t *row0 = src + static_cast<size_t>(sy0) * static_cast<size_t>(src_w);
    const uint16_t *row1 = src + static_cast<size_t>(sy1) * static_cast<size_t>(src_w);
    uint16_t *drow = dst + static_cast<size_t>(dy) * static_cast<size_t>(fit_w);

    for (int dx = 0; dx < fit_w; ++dx) {
      const int64_t sx_q8 =
          ((static_cast<int64_t>(dx) * 2 + 1) * static_cast<int64_t>(src_w) * 128) / fit_w - 128;
      const int sx0 = std::clamp(static_cast<int>(sx_q8 >> 8), 0, src_w - 1);
      const int sx1 = std::min(sx0 + 1, src_w - 1);
      const uint32_t wx = (sx_q8 <= 0) ? 0U : static_cast<uint32_t>(sx_q8 & 0xFF);
      const uint32_t iwx = 256U - wx;

      const uint32_t w00 = iwx * iwy;
      const uint32_t w10 = wx * iwy;
      const uint32_t w01 = iwx * wy;
      const uint32_t w11 = wx * wy;

      const uint32_t p00 = row0[sx0];
      const uint32_t p10 = row0[sx1];
      const uint32_t p01 = row1[sx0];
      const uint32_t p11 = row1[sx1];

      const uint32_t r = (((p00 >> 11) & 0x1FU) * w00 + ((p10 >> 11) & 0x1FU) * w10 +
                          ((p01 >> 11) & 0x1FU) * w01 + ((p11 >> 11) & 0x1FU) * w11 + 32768U) >> 16;
      const uint32_t g = (((p00 >> 5) & 0x3FU) * w00 + ((p10 >> 5) & 0x3FU) * w10 +
                          ((p01 >> 5) & 0x3FU) * w01 + ((p11 >> 5) & 0x3FU) * w11 + 32768U) >> 16;
      const uint32_t b = ((p00 & 0x1FU) * w00 + (p10 & 0x1FU) * w10 +
                          (p01 & 0x1FU) * w01 + (p11 & 0x1FU) * w11 + 32768U) >> 16;
      drow[dx] = static_cast<uint16_t>((r << 11) | (g << 5) | b);
    }
  }

  out_px = dst;
  out_w = fit_w;
  out_h = fit_h;
  return true;
}

namespace {

inline constexpr size_t slot_index(OnlineImgSlot slot) noexcept {
  const auto idx = static_cast<size_t>(slot);
  return (idx < kArtSlotCount) ? idx : 0U;
}

// Priority order when harvesting queued requests:
// 1. Doorbell / camera snapshot (real-time alert / live snapshot)
// 2. Remote album art (foreground music page)
// 3. Home wallpaper
// 4. Screensaver photo
constexpr OnlineImgSlot kArtFetchOrder[kArtSlotCount] = {
    OnlineImgSlot::CameraSnapshot,
    OnlineImgSlot::RemoteAlbum,
    OnlineImgSlot::HomeWallpaper,
    OnlineImgSlot::ScreensaverPhoto,
};

#if LATTER_ART_LOADER_ESP32_NET
constexpr const char *kArtLoaderTag = "latter_art";
constexpr uint32_t kArtTaskStackBytes = 16384U;
constexpr uint32_t kArtTaskFallbackSramStackBytes = 8192U;
constexpr int kArtHttpTimeoutMs = 3500;
constexpr int kArtHttpReadChunkBytes = 4096;
#ifdef tskIDLE_PRIORITY
constexpr UBaseType_t kArtTaskPriority = tskIDLE_PRIORITY + 1U;
#else
constexpr UBaseType_t kArtTaskPriority = 1U;
#endif

inline bool art_wifi_offline() noexcept {
#if LATTER_ART_LOADER_HAS_WIFI
  return esphome::wifi::global_wifi_component != nullptr &&
         !esphome::wifi::global_wifi_component->is_connected();
#else
  return false;
#endif
}
#endif

}  // namespace

struct LatterArtLoader::Impl {
  struct StagedResult {
    bool ready{false};
    bool ok{false};
    uint32_t gen{0U};
    uint16_t *px{nullptr};
    uint16_t w{0U};
    uint16_t h{0U};
  };

  std::string pending_urls[kArtSlotCount]{};
  uint32_t pending_gens[kArtSlotCount]{};
  StagedResult staged[kArtSlotCount]{};

#if LATTER_ART_LOADER_ESP32_NET
  SemaphoreHandle_t mtx{nullptr};
  esphome::StaticTask static_task{};
  TaskHandle_t task_handle{nullptr};
  bool task_started{false};

  bool ensure_mutex() noexcept {
    if (mtx == nullptr) {
      mtx = xSemaphoreCreateMutex();
    }
    return mtx != nullptr;
  }

  bool lock(uint32_t timeout_ms = 50U) noexcept {
    return ensure_mutex() && xSemaphoreTake(mtx, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
  }

  void unlock() noexcept {
    if (mtx != nullptr) xSemaphoreGive(mtx);
  }

  bool ensure_task_started(LatterArtLoader *owner) noexcept {
    if (!ensure_mutex()) return false;
    if (task_started) return true;
#if defined(CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM)
    task_started = static_task.create(&worker_entry, "latter_art", kArtTaskStackBytes,
                                      owner, kArtTaskPriority, /*use_psram=*/true);
#endif
    if (!task_started) {
      task_started = static_task.create(&worker_entry, "latter_art", kArtTaskFallbackSramStackBytes,
                                        owner, kArtTaskPriority, /*use_psram=*/false);
    }
    if (task_started) {
      task_handle = static_task.get_handle();
    } else {
      ESP_LOGE(kArtLoaderTag, "Failed to create latter_art worker task");
    }
    return task_started;
  }

  void notify_worker() noexcept {
    if (task_handle != nullptr) {
      xTaskNotifyGive(task_handle);
    }
  }
#else
  std::mutex host_mtx{};
  bool lock(uint32_t = 0U) noexcept {
    host_mtx.lock();
    return true;
  }
  void unlock() noexcept { host_mtx.unlock(); }
  bool ensure_task_started(LatterArtLoader *) noexcept { return true; }
  void notify_worker() noexcept {}
#endif

  void discard_staged_locked(size_t idx) noexcept {
    if (staged[idx].px != nullptr) {
      psram_raw_free(staged[idx].px);
      staged[idx].px = nullptr;
    }
    staged[idx] = StagedResult{};
  }

#if LATTER_ART_LOADER_ESP32_NET
  struct DecodeCancelCtx {
    const LatterArtLoader *loader;
    size_t idx;
    uint32_t expected_gen;
  };

  static bool is_decode_cancelled(void *raw) noexcept {
    const auto *c = static_cast<const DecodeCancelCtx *>(raw);
    if (c == nullptr || c->loader == nullptr) return true;
    return c->loader->paused_.load(std::memory_order_acquire) ||
           c->loader->slot_gen_[c->idx].load(std::memory_order_acquire) != c->expected_gen;
  }

  static LATTER_NOINLINE bool fetch_http_jpeg_into_psram(
      const char *url_cstr,
      const LatterArtLoader *owner,
      size_t idx,
      uint32_t expected_gen,
      uint8_t *&out_buf,
      size_t &out_len) noexcept {
    out_buf = nullptr;
    out_len = 0U;
    if (url_cstr == nullptr || url_cstr[0] == '\0' || art_wifi_offline()) {
      return false;
    }

    uint8_t *buf = static_cast<uint8_t *>(psram_raw_alloc(kMaxArtJpegBytes));
    if (buf == nullptr) return false;

    esp_http_client_config_t cfg{};
    cfg.url = url_cstr;
    cfg.method = HTTP_METHOD_GET;
    cfg.timeout_ms = kArtHttpTimeoutMs;
    cfg.buffer_size = 2048;
    cfg.buffer_size_tx = 512;
#if LATTER_ART_LOADER_HAS_CRT_BUNDLE
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
#endif

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == nullptr) {
      psram_raw_free(buf);
      return false;
    }

    bool ok = false;
    if (!owner->paused_.load(std::memory_order_acquire) &&
        owner->slot_gen_[idx].load(std::memory_order_acquire) == expected_gen &&
        esp_http_client_open(client, 0) == ESP_OK) {
      const int64_t content_len = esp_http_client_fetch_headers(client);
      const int status = esp_http_client_get_status_code(client);
      if (status == 200 && content_len <= static_cast<int64_t>(kMaxArtJpegBytes)) {
        size_t total = 0U;
        bool aborted = false;
        while (!owner->paused_.load(std::memory_order_acquire) &&
               owner->slot_gen_[idx].load(std::memory_order_acquire) == expected_gen) {
          const size_t space = kMaxArtJpegBytes - total;
          if (space == 0U) {
            char extra = 0;
            if (esp_http_client_read(client, &extra, 1) > 0) aborted = true;
            break;
          }
          const int want = static_cast<int>(std::min<size_t>(space, kArtHttpReadChunkBytes));
          const int r = esp_http_client_read(client, reinterpret_cast<char *>(buf + total), want);
          if (r > 0) {
            total += static_cast<size_t>(r);
            continue;
          }
          if (r == 0) break;
          aborted = true;
          break;
        }
        if (!aborted &&
            !owner->paused_.load(std::memory_order_acquire) &&
            owner->slot_gen_[idx].load(std::memory_order_acquire) == expected_gen &&
            (content_len <= 0 || total == static_cast<size_t>(content_len)) &&
            total >= 4U) {
          ok = true;
          out_len = total;
        }
      }
      esp_http_client_close(client);
    }
    esp_http_client_cleanup(client);

    if (!ok) {
      psram_raw_free(buf);
      return false;
    }
    out_buf = buf;
    return true;
  }

  static LATTER_NOINLINE void process_next_slot(LatterArtLoader *owner) noexcept {
    Impl *self = owner->impl_;
    if (self == nullptr || owner->paused_.load(std::memory_order_acquire)) return;

    OnlineImgSlot chosen_slot = OnlineImgSlot::COUNT;
    size_t idx = 0U;
    std::string url;
    uint32_t gen = 0U;

    if (!self->lock(50U)) return;
    const uint8_t req_mask = owner->pending_req_mask_.load(std::memory_order_acquire);
    for (OnlineImgSlot candidate : kArtFetchOrder) {
      const size_t ci = slot_index(candidate);
      const uint8_t bit = static_cast<uint8_t>(1U << ci);
      if ((req_mask & bit) != 0U && !self->pending_urls[ci].empty()) {
        chosen_slot = candidate;
        idx = ci;
        url = std::move(self->pending_urls[ci]);
        self->pending_urls[ci].clear();
        gen = self->pending_gens[ci];
        owner->pending_req_mask_.fetch_and(static_cast<uint8_t>(~bit), std::memory_order_acq_rel);
        break;
      }
    }
    self->unlock();

    if (chosen_slot == OnlineImgSlot::COUNT || gen == 0U) return;
    if (owner->paused_.load(std::memory_order_acquire) ||
        owner->slot_gen_[idx].load(std::memory_order_acquire) != gen) {
      return;
    }

    uint8_t *jpeg_buf = nullptr;
    size_t jpeg_len = 0U;
    uint16_t *decoded_px = nullptr;
    int decoded_w = 0;
    int decoded_h = 0;
    bool ok = false;

    if (fetch_http_jpeg_into_psram(url.c_str(), owner, idx, gen, jpeg_buf, jpeg_len)) {
      DecodeCancelCtx cctx{owner, idx, gen};
      ok = video_detail::video_decoder_decode_single_jpeg(
          jpeg_buf, jpeg_len,
          owner->target_width(chosen_slot), owner->target_height(chosen_slot),
          &is_decode_cancelled, &cctx,
          decoded_px, decoded_w, decoded_h);
      psram_raw_free(jpeg_buf);
      jpeg_buf = nullptr;
    }

    if (owner->paused_.load(std::memory_order_acquire) ||
        owner->slot_gen_[idx].load(std::memory_order_acquire) != gen) {
      if (decoded_px != nullptr) psram_raw_free(decoded_px);
      return;
    }

    if (self->lock(100U)) {
      if (!owner->paused_.load(std::memory_order_acquire) &&
          owner->slot_gen_[idx].load(std::memory_order_acquire) == gen) {
        self->discard_staged_locked(idx);
        self->staged[idx].ready = true;
        self->staged[idx].ok = ok && (decoded_px != nullptr) && decoded_w > 0 && decoded_h > 0;
        self->staged[idx].gen = gen;
        if (self->staged[idx].ok) {
          self->staged[idx].px = decoded_px;
          self->staged[idx].w = static_cast<uint16_t>(decoded_w);
          self->staged[idx].h = static_cast<uint16_t>(decoded_h);
          decoded_px = nullptr;
        }
        owner->completed_mask_.fetch_or(static_cast<uint8_t>(1U << idx), std::memory_order_release);
      }
      self->unlock();
    }
    if (decoded_px != nullptr) {
      psram_raw_free(decoded_px);
    }
  }

  static void worker_entry(void *arg) {
    auto *owner = static_cast<LatterArtLoader *>(arg);
    for (;;) {
      if (owner->paused_.load(std::memory_order_acquire) ||
          owner->pending_req_mask_.load(std::memory_order_acquire) == 0U) {
        owner->worker_active_.store(false, std::memory_order_release);
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        continue;
      }
      owner->worker_active_.store(true, std::memory_order_release);
      process_next_slot(owner);
    }
  }
#endif
};

LatterArtLoader::LatterArtLoader() noexcept {
  static Impl s_impl{};
  impl_ = &s_impl;
}

LatterArtLoader::~LatterArtLoader() noexcept {
  for (size_t i = 0U; i < kArtSlotCount; ++i) {
    free_live_slot_(i);
  }
}

void LatterArtLoader::configure_target_dims(uint16_t remote_w, uint16_t remote_h,
                                            uint16_t full_w, uint16_t full_h) noexcept {
  if (remote_w >= 16U && remote_h >= 16U) {
    remote_target_w_ = remote_w;
    remote_target_h_ = remote_h;
  }
  if (full_w >= 16U && full_h >= 16U) {
    full_target_w_ = full_w;
    full_target_h_ = full_h;
  }
}

uint16_t LatterArtLoader::target_width(OnlineImgSlot slot) const noexcept {
  return (slot == OnlineImgSlot::RemoteAlbum) ? remote_target_w_ : full_target_w_;
}

uint16_t LatterArtLoader::target_height(OnlineImgSlot slot) const noexcept {
  return (slot == OnlineImgSlot::RemoteAlbum) ? remote_target_h_ : full_target_h_;
}

void LatterArtLoader::free_live_slot_(size_t idx) noexcept {
  if (idx >= kArtSlotCount) return;
  uint16_t *old = slots_[idx].px;
  slots_[idx] = LiveSlot{};
  if (old != nullptr) {
    if (before_free_fn_ != nullptr) before_free_fn_(old);
    psram_raw_free(old);
  }
}

bool LatterArtLoader::request_fetch(OnlineImgSlot slot, std::string_view url) noexcept {
  const size_t idx = slot_index(slot);
  if (idx >= kArtSlotCount || url.empty() || paused_.load(std::memory_order_acquire) || impl_ == nullptr) {
    return false;
  }
  if (!impl_->ensure_task_started(this)) return false;

  uint32_t next_gen = slot_gen_[idx].fetch_add(1U, std::memory_order_acq_rel) + 1U;
  if (next_gen == 0U) {
    next_gen = slot_gen_[idx].fetch_add(1U, std::memory_order_acq_rel) + 1U;
  }
  const uint8_t bit = static_cast<uint8_t>(1U << idx);
  if (!impl_->lock(30U)) return false;
  impl_->discard_staged_locked(idx);
  completed_mask_.fetch_and(static_cast<uint8_t>(~bit), std::memory_order_acq_rel);
  impl_->pending_urls[idx].assign(url.data(), url.size());
  impl_->pending_gens[idx] = next_gen;
  pending_req_mask_.fetch_or(bit, std::memory_order_release);
  impl_->unlock();
  impl_->notify_worker();
  return true;
}

void LatterArtLoader::cancel_slot(OnlineImgSlot slot) noexcept {
  const size_t idx = slot_index(slot);
  if (idx >= kArtSlotCount || impl_ == nullptr) return;
  slot_gen_[idx].fetch_add(1U, std::memory_order_acq_rel);
  const uint8_t bit = static_cast<uint8_t>(1U << idx);
  pending_req_mask_.fetch_and(static_cast<uint8_t>(~bit), std::memory_order_acq_rel);
  completed_mask_.fetch_and(static_cast<uint8_t>(~bit), std::memory_order_acq_rel);
  if (impl_->lock(30U)) {
    impl_->pending_urls[idx].clear();
    impl_->pending_gens[idx] = 0U;
    impl_->discard_staged_locked(idx);
    impl_->unlock();
  }
}

void LatterArtLoader::abort_inflight_all() noexcept {
  for (size_t i = 0U; i < kArtSlotCount; ++i) {
    cancel_slot(static_cast<OnlineImgSlot>(i));
  }
}

void LatterArtLoader::release_slot(OnlineImgSlot slot) noexcept {
  const size_t idx = slot_index(slot);
  if (idx >= kArtSlotCount) return;
  cancel_slot(slot);
  free_live_slot_(idx);
}

void LatterArtLoader::evict_all_slots() noexcept {
  abort_inflight_all();
  for (size_t i = 0U; i < kArtSlotCount; ++i) {
    free_live_slot_(i);
  }
}

bool LatterArtLoader::pause_and_wait(uint32_t timeout_ms) noexcept {
  paused_.store(true, std::memory_order_release);
  abort_inflight_all();
#if LATTER_ART_LOADER_ESP32_NET
  uint32_t waited_ms = 0U;
  while (worker_active_.load(std::memory_order_acquire)) {
    if (waited_ms >= timeout_ms) {
      return false;
    }
    vTaskDelay(pdMS_TO_TICKS(5));
    waited_ms += 5U;
  }
#else
  (void)timeout_ms;
  worker_active_.store(false, std::memory_order_release);
#endif
  return true;
}

void LatterArtLoader::resume() noexcept {
  paused_.store(false, std::memory_order_release);
}

bool LatterArtLoader::is_quiesced() const noexcept {
  return !worker_active_.load(std::memory_order_acquire) &&
         pending_req_mask_.load(std::memory_order_acquire) == 0U;
}

LATTER_NOINLINE size_t LatterArtLoader::drain_events(
    ArtLoaderSlotEvent (&out)[kArtSlotCount]) noexcept {
  if (completed_mask_.load(std::memory_order_acquire) == 0U || impl_ == nullptr) {
    return 0U;
  }

  struct Harvested {
    bool present{false};
    bool ok{false};
    uint16_t *px{nullptr};
    uint16_t w{0U};
    uint16_t h{0U};
  };
  Harvested local[kArtSlotCount]{};

  if (!impl_->lock(20U)) return 0U;
  for (size_t i = 0U; i < kArtSlotCount; ++i) {
    const uint8_t bit = static_cast<uint8_t>(1U << i);
    if (!impl_->staged[i].ready) {
      completed_mask_.fetch_and(static_cast<uint8_t>(~bit), std::memory_order_acq_rel);
      continue;
    }
    const uint32_t cur_gen = slot_gen_[i].load(std::memory_order_acquire);
    if (impl_->staged[i].gen == cur_gen && !paused_.load(std::memory_order_acquire)) {
      local[i].present = true;
      local[i].ok = impl_->staged[i].ok;
      local[i].px = impl_->staged[i].px;
      local[i].w = impl_->staged[i].w;
      local[i].h = impl_->staged[i].h;
      impl_->staged[i].px = nullptr;
    }
    impl_->discard_staged_locked(i);
    completed_mask_.fetch_and(static_cast<uint8_t>(~bit), std::memory_order_acq_rel);
  }
  impl_->unlock();

  size_t count = 0U;
  for (size_t i = 0U; i < kArtSlotCount; ++i) {
    if (!local[i].present) continue;
    if (local[i].ok && local[i].px != nullptr) {
      free_live_slot_(i);
      slots_[i].px = local[i].px;
      slots_[i].w = local[i].w;
      slots_[i].h = local[i].h;
    } else if (local[i].px != nullptr) {
      psram_raw_free(local[i].px);
    }
    out[count++] = ArtLoaderSlotEvent{static_cast<OnlineImgSlot>(i), local[i].ok};
  }
  return count;
}

bool LatterArtLoader::read_slot(OnlineImgSlot slot,
                                const uint16_t *&out_px, int &out_w, int &out_h) const noexcept {
  const size_t idx = slot_index(slot);
  if (idx < kArtSlotCount && slots_[idx].px != nullptr && slots_[idx].w > 0U && slots_[idx].h > 0U) {
    out_px = slots_[idx].px;
    out_w = static_cast<int>(slots_[idx].w);
    out_h = static_cast<int>(slots_[idx].h);
    return true;
  }
  out_px = nullptr;
  out_w = 0;
  out_h = 0;
  return false;
}

const uint16_t *LatterArtLoader::slot_data(OnlineImgSlot slot) const noexcept {
  const size_t idx = slot_index(slot);
  return (idx < kArtSlotCount) ? slots_[idx].px : nullptr;
}

int LatterArtLoader::slot_width(OnlineImgSlot slot) const noexcept {
  const size_t idx = slot_index(slot);
  return (idx < kArtSlotCount && slots_[idx].px != nullptr) ? static_cast<int>(slots_[idx].w) : 0;
}

int LatterArtLoader::slot_height(OnlineImgSlot slot) const noexcept {
  const size_t idx = slot_index(slot);
  return (idx < kArtSlotCount && slots_[idx].px != nullptr) ? static_cast<int>(slots_[idx].h) : 0;
}

bool LatterArtLoader::complete_with_rgb565_for_test(
    OnlineImgSlot slot, const uint16_t *src_px, int src_w, int src_h) noexcept {
  const size_t idx = slot_index(slot);
  if (idx >= kArtSlotCount || impl_ == nullptr || paused_.load(std::memory_order_acquire)) {
    return false;
  }
  uint16_t *fitted_px = nullptr;
  int fw = 0;
  int fh = 0;
  if (!fit_rgb565_to_bounds(src_px, src_w, src_h,
                            static_cast<int>(target_width(slot)),
                            static_cast<int>(target_height(slot)),
                            fitted_px, fw, fh)) {
    return false;
  }
  uint32_t gen = slot_gen_[idx].load(std::memory_order_acquire);
  if (gen == 0U) {
    gen = 1U;
    slot_gen_[idx].store(gen, std::memory_order_release);
  }
  const uint8_t bit = static_cast<uint8_t>(1U << idx);
  if (!impl_->lock()) {
    psram_raw_free(fitted_px);
    return false;
  }
  impl_->pending_urls[idx].clear();
  pending_req_mask_.fetch_and(static_cast<uint8_t>(~bit), std::memory_order_acq_rel);
  impl_->discard_staged_locked(idx);
  impl_->staged[idx].ready = true;
  impl_->staged[idx].ok = true;
  impl_->staged[idx].gen = gen;
  impl_->staged[idx].px = fitted_px;
  impl_->staged[idx].w = static_cast<uint16_t>(fw);
  impl_->staged[idx].h = static_cast<uint16_t>(fh);
  completed_mask_.fetch_or(bit, std::memory_order_release);
  impl_->unlock();
  return true;
}

void LatterArtLoader::complete_with_error_for_test(OnlineImgSlot slot) noexcept {
  const size_t idx = slot_index(slot);
  if (idx >= kArtSlotCount || impl_ == nullptr || paused_.load(std::memory_order_acquire)) return;
  uint32_t gen = slot_gen_[idx].load(std::memory_order_acquire);
  if (gen == 0U) {
    gen = 1U;
    slot_gen_[idx].store(gen, std::memory_order_release);
  }
  const uint8_t bit = static_cast<uint8_t>(1U << idx);
  if (!impl_->lock()) return;
  impl_->pending_urls[idx].clear();
  pending_req_mask_.fetch_and(static_cast<uint8_t>(~bit), std::memory_order_acq_rel);
  impl_->discard_staged_locked(idx);
  impl_->staged[idx].ready = true;
  impl_->staged[idx].ok = false;
  impl_->staged[idx].gen = gen;
  completed_mask_.fetch_or(bit, std::memory_order_release);
  impl_->unlock();
}

std::string LatterArtLoader::queued_url_for_test(OnlineImgSlot slot) const {
  const size_t idx = slot_index(slot);
  if (idx >= kArtSlotCount || impl_ == nullptr) return {};
  if (!impl_->lock()) return {};
  std::string out = impl_->pending_urls[idx];
  impl_->unlock();
  return out;
}

bool LatterArtLoader::is_slot_inflight_for_test(OnlineImgSlot slot) const noexcept {
  const size_t idx = slot_index(slot);
  if (idx >= kArtSlotCount) return false;
  const uint8_t bit = static_cast<uint8_t>(1U << idx);
  return (pending_req_mask_.load(std::memory_order_acquire) & bit) != 0U;
}

void LatterArtLoader::reset_for_test() noexcept {
  paused_.store(false, std::memory_order_release);
  worker_active_.store(false, std::memory_order_release);
  evict_all_slots();
  remote_target_w_ = static_cast<uint16_t>(LATTER_SCREEN_W > 32 ? LATTER_SCREEN_W / 2 : 16);
  remote_target_h_ = static_cast<uint16_t>(LATTER_SCREEN_H > 32 ? LATTER_SCREEN_H / 2 : 16);
  full_target_w_ = static_cast<uint16_t>(LATTER_SCREEN_W);
  full_target_h_ = static_cast<uint16_t>(LATTER_SCREEN_H);
}

LatterArtLoader &art_loader() noexcept {
  static LatterArtLoader s_loader{};
  return s_loader;
}

}  // namespace latter_core
