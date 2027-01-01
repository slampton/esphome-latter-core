#if __has_include("audio_router.h")
#include "audio_router.h"
#include "state/device_runtime_state.h"
#else
#include "../../include/audio_router.h"
#include "../../include/state/device_runtime_state.h"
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
#include <string>
#include <string_view>

#if defined(USE_ESP32) && !defined(LATTER_HOST_TEST) && __has_include(<esp_http_client.h>) && \
    __has_include(<freertos/semphr.h>) && (defined(USE_HTTP_REQUEST) || LATTER_HAS_VIDEO_STREAM)
#define LATTER_VA_ASSET_ESP32_NET 1

#include <esp_err.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include "esphome/core/static_task.h"

#if __has_include(<esp_crt_bundle.h>) && defined(CONFIG_MBEDTLS_CERTIFICATE_BUNDLE)
#include <esp_crt_bundle.h>
#define LATTER_VA_ASSET_HAS_CRT_BUNDLE 1
#else
#define LATTER_VA_ASSET_HAS_CRT_BUNDLE 0
#endif

#if defined(USE_WIFI) && __has_include("esphome/components/wifi/wifi_component.h")
#include "esphome/components/wifi/wifi_component.h"
#define LATTER_VA_ASSET_HAS_WIFI 1
#else
#define LATTER_VA_ASSET_HAS_WIFI 0
#endif

#else
#define LATTER_VA_ASSET_ESP32_NET 0
#endif

namespace latter_core {

namespace {

constexpr uint32_t compute_va_asset_retry_backoff_ms(uint8_t attempt) noexcept {
  if (attempt == 0U) return 2000U;
  if (attempt == 1U) return 5000U;
  return 15000U;
}

bool wants_va_jazzy_asset(const PersistedDevicePrefs &prefs,
                          const DeviceRuntimeState &rs,
                          const AreaContextState &ac,
                          uint32_t now_ms) noexcept {
  if (rs.nav.ota_in_progress || rs.nav.is_hibernating || rs.nav.is_restarting) {
    return false;
  }
  if (ac.va_asset_url.empty()) {
    return false;
  }
  const bool persisted_jazzy = (std::string_view(pref_va_visual_profile_cstr(prefs)) == "jazzy");
  const bool effective_jazzy = (std::string_view(effective_va_visual_profile_cstr(prefs, rs, now_ms)) == "jazzy");
  return persisted_jazzy || effective_jazzy;
}

bool is_va_visual_currently_on_screen(const DeviceRuntimeState &rs, uint32_t now_ms) noexcept {
  if (rs.nav.display_power_state != 0 || rs.nav.is_hibernating || rs.nav.ota_in_progress) {
    return false;
  }
  return rs.voice.active || !rs.voice.status_text.empty() || rs.showcase.has_va_preview(now_ms);
}

}  // namespace

#if LATTER_VA_ASSET_ESP32_NET

namespace {
constexpr const char *kVaAssetTag = "latter_va_lpk";
constexpr uint32_t kVaAssetTaskStackBytes = 6144U;
constexpr int kVaAssetHttpTimeoutMs = 5000;
constexpr int kVaAssetReadChunkBytes = 4096;
#ifdef tskIDLE_PRIORITY
constexpr UBaseType_t kVaAssetTaskPriority = tskIDLE_PRIORITY + 1U;
#else
constexpr UBaseType_t kVaAssetTaskPriority = 1U;
#endif

inline bool va_asset_wifi_offline() noexcept {
#if LATTER_VA_ASSET_HAS_WIFI
  return esphome::wifi::global_wifi_component != nullptr &&
         !esphome::wifi::global_wifi_component->is_connected();
#else
  return false;
#endif
}
}  // namespace

struct VaAssetLoader::Impl {
  SemaphoreHandle_t mtx{nullptr};
  esphome::StaticTask static_task{};
  TaskHandle_t task_handle{nullptr};
  bool task_started{false};

  std::atomic<uint32_t> target_gen{0U};
  std::atomic<bool> result_ready{false};

  std::string pending_url{};
  uint32_t result_gen{0U};
  uint8_t *result_buf{nullptr};
  size_t result_len{0U};
  bool result_ok{false};

  bool ensure_started() noexcept {
    if (mtx == nullptr) {
      mtx = xSemaphoreCreateMutex();
      if (mtx == nullptr) return false;
    }
    if (task_started) return true;
#if defined(CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM)
    task_started = static_task.create(&worker_entry, "latter_va_lpk", kVaAssetTaskStackBytes,
                                      this, kVaAssetTaskPriority, /*use_psram=*/true);
#endif
    if (!task_started) {
      task_started = static_task.create(&worker_entry, "latter_va_lpk", kVaAssetTaskStackBytes,
                                        this, kVaAssetTaskPriority, /*use_psram=*/false);
    }
    if (task_started) {
      task_handle = static_task.get_handle();
    } else {
      ESP_LOGE(kVaAssetTag, "Failed to create latter_va_lpk worker task");
    }
    return task_started;
  }

  void discard_unclaimed_result_locked() noexcept {
    if (result_buf != nullptr) {
      psram_raw_free(result_buf);
      result_buf = nullptr;
    }
    result_len = 0U;
    result_ok = false;
    result_gen = 0U;
    result_ready.store(false, std::memory_order_release);
  }

  bool request_download(uint32_t gen, std::string_view url) noexcept {
    if (!ensure_started()) return false;
    if (xSemaphoreTake(mtx, pdMS_TO_TICKS(20)) != pdTRUE) return false;
    discard_unclaimed_result_locked();
    pending_url.assign(url.data(), url.size());
    target_gen.store(gen, std::memory_order_release);
    xSemaphoreGive(mtx);
    if (task_handle != nullptr) {
      xTaskNotifyGive(task_handle);
    }
    return true;
  }

  void cancel_inflight(uint32_t next_gen) noexcept {
    target_gen.store(next_gen, std::memory_order_release);
    if (mtx != nullptr && xSemaphoreTake(mtx, pdMS_TO_TICKS(20)) == pdTRUE) {
      pending_url.clear();
      discard_unclaimed_result_locked();
      xSemaphoreGive(mtx);
    }
  }

  static LATTER_NOINLINE bool fetch_http_into_psram(const char *url_cstr,
                                                    uint32_t expected_gen,
                                                    const std::atomic<uint32_t> &target_gen,
                                                    uint8_t *&out_buf,
                                                    size_t &out_len) noexcept {
    out_buf = nullptr;
    out_len = 0U;
    if (url_cstr == nullptr || url_cstr[0] == '\0' || va_asset_wifi_offline()) {
      return false;
    }

    uint8_t *buf = static_cast<uint8_t *>(psram_raw_alloc(kMaxVaLpk2AssetBytes));
    if (buf == nullptr) return false;

    esp_http_client_config_t cfg{};
    cfg.url = url_cstr;
    cfg.method = HTTP_METHOD_GET;
    cfg.timeout_ms = kVaAssetHttpTimeoutMs;
    cfg.buffer_size = 1024;
    cfg.buffer_size_tx = 512;
#if LATTER_VA_ASSET_HAS_CRT_BUNDLE
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
#endif

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == nullptr) {
      psram_raw_free(buf);
      return false;
    }

    bool ok = false;
    if (esp_http_client_open(client, 0) == ESP_OK) {
      const int64_t content_len = esp_http_client_fetch_headers(client);
      const int status = esp_http_client_get_status_code(client);
      if (status == 200 && content_len <= static_cast<int64_t>(kMaxVaLpk2AssetBytes)) {
        size_t total = 0U;
        bool aborted = false;
        while (target_gen.load(std::memory_order_acquire) == expected_gen) {
          const size_t space = kMaxVaLpk2AssetBytes - total;
          if (space == 0U) {
            // Probe 1 extra byte to detect oversized (>48 KB) body without stack buffer.
            char extra = 0;
            const int extra_n = esp_http_client_read(client, &extra, 1);
            if (extra_n > 0) aborted = true;
            break;
          }
          const int want = static_cast<int>(std::min<size_t>(space, kVaAssetReadChunkBytes));
          const int r = esp_http_client_read(client, reinterpret_cast<char *>(buf + total), want);
          if (r > 0) {
            total += static_cast<size_t>(r);
            continue;
          }
          if (r == 0) {
            break;
          }
          aborted = true;
          break;
        }
        if (!aborted &&
            target_gen.load(std::memory_order_acquire) == expected_gen &&
            (content_len <= 0 || total == static_cast<size_t>(content_len)) &&
            validate_lpk2_asset_bytes(buf, total)) {
          // Shrink SPIRAM allocation to exact pack size so zero slack remains in PSRAM.
          uint8_t *exact = static_cast<uint8_t *>(psram_raw_alloc(total));
          if (exact != nullptr) {
            std::memcpy(exact, buf, total);
            psram_raw_free(buf);
            buf = exact;
          }
          out_buf = buf;
          out_len = total;
          buf = nullptr;
          ok = true;
        }
      }
      (void)esp_http_client_close(client);
    }
    (void)esp_http_client_cleanup(client);
    if (buf != nullptr) psram_raw_free(buf);
    return ok;
  }

  static void worker_entry(void *arg) {
    auto *self = static_cast<Impl *>(arg);
    uint32_t last_handled_gen = 0U;
    std::string local_url;
    for (;;) {
      (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
      const uint32_t gen = self->target_gen.load(std::memory_order_acquire);
      if (gen == 0U || gen == last_handled_gen) {
        continue;
      }
      local_url.clear();
      if (xSemaphoreTake(self->mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (self->target_gen.load(std::memory_order_acquire) == gen) {
          local_url = self->pending_url;
        }
        xSemaphoreGive(self->mtx);
      }
      last_handled_gen = gen;
      if (local_url.empty()) {
        continue;
      }

      uint8_t *dl_buf = nullptr;
      size_t dl_len = 0U;
      const bool ok = fetch_http_into_psram(local_url.c_str(), gen, self->target_gen, dl_buf, dl_len);

      if (xSemaphoreTake(self->mtx, portMAX_DELAY) == pdTRUE) {
        if (self->target_gen.load(std::memory_order_acquire) == gen) {
          self->discard_unclaimed_result_locked();
          self->result_gen = gen;
          self->result_buf = dl_buf;
          self->result_len = dl_len;
          self->result_ok = ok;
          self->result_ready.store(true, std::memory_order_release);
          dl_buf = nullptr;
        }
        xSemaphoreGive(self->mtx);
      }
      if (dl_buf != nullptr) {
        psram_raw_free(dl_buf);
      }
    }
  }
};

#else

struct VaAssetLoader::Impl {};

#endif  // LATTER_VA_ASSET_ESP32_NET

VaAssetLoader::VaAssetLoader() noexcept = default;

VaAssetLoader::~VaAssetLoader() noexcept {
  evict();
  delete impl_;
  impl_ = nullptr;
}

void VaAssetLoader::release_active_on_loop_() noexcept {
  auto &rs = runtime_state();
  const bool was_loaded = (active_buf_ != nullptr) || (rs.voice.dynamic_lpk2_data != nullptr);
  rs.voice.dynamic_lpk2_data = nullptr;
  rs.voice.dynamic_lpk2_len = 0U;
  if (active_buf_ != nullptr) {
    psram_raw_free(active_buf_);
    active_buf_ = nullptr;
  }
  active_len_ = 0U;
  loaded_url_.clear();
  if (was_loaded && is_va_visual_currently_on_screen(rs, hal_millis_now())) {
    (void)ui_bridge().invalidate_band(UiBandTarget::DirtyFullOnly);
    (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
  }
}

void VaAssetLoader::publish_validated_buffer_on_loop_(uint8_t *buf,
                                                      size_t len,
                                                      std::string_view url,
                                                      uint32_t now_ms) noexcept {
  release_active_on_loop_();
  active_buf_ = buf;
  active_len_ = len;
  loaded_url_.assign(url.data(), url.size());
  requested_url_ = loaded_url_;
  inflight_ = false;
  fail_count_ = 0U;
  retry_after_ms_ = 0U;

  auto &rs = runtime_state();
  rs.voice.dynamic_lpk2_data = active_buf_;
  rs.voice.dynamic_lpk2_len = static_cast<uint32_t>(active_len_);
  if (is_va_visual_currently_on_screen(rs, now_ms)) {
    (void)ui_bridge().invalidate_band(UiBandTarget::DirtyFullOnly);
    (void)ui_bridge().invalidate_band(UiBandTarget::FullNow);
  }
}

void VaAssetLoader::evict() noexcept {
  ++active_gen_;
  if (active_gen_ == 0U) active_gen_ = 1U;
#if LATTER_VA_ASSET_ESP32_NET
  if (impl_ != nullptr) {
    impl_->cancel_inflight(active_gen_);
  }
#endif
  inflight_ = false;
  requested_url_.clear();
  retry_after_ms_ = 0U;
  fail_count_ = 0U;
  release_active_on_loop_();
}

void VaAssetLoader::sync(uint32_t now_ms) noexcept {
  const auto &prefs = persisted_prefs();
  const auto &rs = runtime_state();
  const auto &ac = area_ctx_state();

  if (!wants_va_jazzy_asset(prefs, rs, ac, now_ms)) {
    if (active_buf_ != nullptr || inflight_ || !requested_url_.empty() ||
        rs.voice.dynamic_lpk2_data != nullptr) {
      evict();
    }
    return;
  }

  const std::string_view target_url(ac.va_asset_url);
  if (active_buf_ != nullptr && loaded_url_ == target_url) {
    // Already loaded and published for current va_asset_url.
    auto &mut_rs = runtime_state();
    mut_rs.voice.dynamic_lpk2_data = active_buf_;
    mut_rs.voice.dynamic_lpk2_len = static_cast<uint32_t>(active_len_);
    return;
  }

  // URL changed: immediately invalidate any stale pack before fetching the replacement.
  if (active_buf_ != nullptr && loaded_url_ != target_url) {
    release_active_on_loop_();
    retry_after_ms_ = 0U;
    fail_count_ = 0U;
  }

  if (inflight_ && requested_url_ == target_url) {
    return;
  }

  if (requested_url_ != target_url) {
    retry_after_ms_ = 0U;
    fail_count_ = 0U;
  } else if (retry_after_ms_ != 0U && static_cast<int32_t>(now_ms - retry_after_ms_) < 0) {
    return;
  }

  ++active_gen_;
  if (active_gen_ == 0U) active_gen_ = 1U;
  requested_url_.assign(target_url.data(), target_url.size());

#if LATTER_VA_ASSET_ESP32_NET
  if (impl_ == nullptr) {
    impl_ = new Impl();
  }
  if (impl_->request_download(active_gen_, target_url)) {
    inflight_ = true;
  } else {
    inflight_ = false;
    const uint32_t backoff = compute_va_asset_retry_backoff_ms(fail_count_);
    if (fail_count_ < 10U) ++fail_count_;
    retry_after_ms_ = (now_ms + backoff == 0U) ? 1U : (now_ms + backoff);
  }
#else
  // On host / non-HTTP builds, mark request pending for deterministic test injection.
  inflight_ = true;
#endif
}

void VaAssetLoader::poll_loop(uint32_t now_ms) noexcept {
#if LATTER_VA_ASSET_ESP32_NET
  if (impl_ != nullptr && impl_->result_ready.load(std::memory_order_acquire)) {
    uint32_t res_gen = 0U;
    uint8_t *res_buf = nullptr;
    size_t res_len = 0U;
    bool res_ok = false;
    if (impl_->mtx != nullptr && xSemaphoreTake(impl_->mtx, 0) == pdTRUE) {
      if (impl_->result_ready.load(std::memory_order_relaxed)) {
        res_gen = impl_->result_gen;
        res_buf = impl_->result_buf;
        res_len = impl_->result_len;
        res_ok = impl_->result_ok;
        impl_->result_buf = nullptr;
        impl_->result_len = 0U;
        impl_->result_ok = false;
        impl_->result_ready.store(false, std::memory_order_release);
      }
      xSemaphoreGive(impl_->mtx);
    }
    if (res_gen != 0U) {
      if (res_gen == active_gen_ && res_ok && validate_lpk2_asset_bytes(res_buf, res_len) &&
          wants_va_jazzy_asset(persisted_prefs(), runtime_state(), area_ctx_state(), now_ms) &&
          requested_url_ == area_ctx_state().va_asset_url) {
        publish_validated_buffer_on_loop_(res_buf, res_len, requested_url_, now_ms);
        res_buf = nullptr;
      } else {
        if (res_gen == active_gen_) {
          inflight_ = false;
          const uint32_t backoff = compute_va_asset_retry_backoff_ms(fail_count_);
          if (fail_count_ < 10U) ++fail_count_;
          retry_after_ms_ = (now_ms + backoff == 0U) ? 1U : (now_ms + backoff);
        }
      }
      if (res_buf != nullptr) {
        psram_raw_free(res_buf);
      }
    }
  }
#endif
  sync(now_ms);
}

bool VaAssetLoader::inject_downloaded_bytes_for_test(std::string_view url,
                                                     const uint8_t *bytes,
                                                     size_t len,
                                                     uint32_t now_ms) noexcept {
  sync(now_ms);
  if (!wants_va_jazzy_asset(persisted_prefs(), runtime_state(), area_ctx_state(), now_ms)) {
    return false;
  }
  if (url != area_ctx_state().va_asset_url || !validate_lpk2_asset_bytes(bytes, len)) {
    inflight_ = false;
    const uint32_t backoff = compute_va_asset_retry_backoff_ms(fail_count_);
    if (fail_count_ < 10U) ++fail_count_;
    retry_after_ms_ = (now_ms + backoff == 0U) ? 1U : (now_ms + backoff);
    return false;
  }
  uint8_t *copy = static_cast<uint8_t *>(psram_raw_alloc(len));
  if (copy == nullptr) return false;
  std::memcpy(copy, bytes, len);
  publish_validated_buffer_on_loop_(copy, len, url, now_ms);
  return true;
}

VaAssetLoader &va_asset_loader() noexcept {
  static VaAssetLoader loader{};
  return loader;
}

}  // namespace latter_core
