#pragma once

// ==============================================================================
// Latter Core Background PSRAM StaticTask JPEG Art Loader (include/hal_art_loader.h)
// ==============================================================================
// Replaces ESPHome's synchronous `loopTask` `online_image` decoders for:
//   0: RemoteAlbum      (${sendspin_art_resize})
//   1: HomeWallpaper    (${art_resize})
//   2: ScreensaverPhoto (${art_resize})
//   3: CameraSnapshot   (${art_resize})
// (Local Sendspin `album_art` in modules/audio_pipeline.yaml remains untouched.)
//
// Thread-affinity & zero-stall contract:
//   - HTTP/HTTPS download, JPEG decode (ESP32-P4 HW JPEG DMA / ESP32-S3 background
//     software decode), and aspect-preserving target-bounds fit run exclusively on
//     the dedicated PSRAM-stacked `latter_art` StaticTask (`0 ms` loopTask stall).
//   - Live `slots_[s]` buffers are swapped/freed exclusively on `loopTask` inside
//     `drain_events()`, `release_slot()`, and `evict_all_slots()`, calling the
//     bound `ArtBeforeFreeFn` (`art_canvas_drop`) prior to freeing any PSRAM buffer.
// ==============================================================================

#if __has_include("esphome/core/defines.h")
#include "esphome/core/defines.h"
#endif

#include "hal_manifest.h"
#include "latter_runtime_iface.h"
#include "state/state_common.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace latter_core {

inline constexpr size_t kArtSlotCount = static_cast<size_t>(OnlineImgSlot::COUNT);
inline constexpr size_t kMaxArtJpegBytes =
    LATTER_HAS_HW_JPEG ? (384U * 1024U) : (192U * 1024U);

using ArtBeforeFreeFn = void (*)(const void *px) noexcept;

// Pure C++20 aspect-preserving RGB565 downsampler into PSRAM (`psram_raw_alloc`).
// Keeps `(src_w, src_h)` unchanged when already within `(max_w, max_h)`; otherwise
// scales aspect-preservingly to fit inside `(max_w, max_h)` using bilinear Q8 filtering.
bool fit_rgb565_to_bounds(const uint16_t *src, int src_w, int src_h,
                          int max_w, int max_h,
                          uint16_t *&out_px, int &out_w, int &out_h) noexcept;

struct ArtLoaderSlotEvent {
  OnlineImgSlot slot{OnlineImgSlot::RemoteAlbum};
  bool ok{false};
};

class LatterArtLoader {
 public:
  LatterArtLoader() noexcept;
  ~LatterArtLoader() noexcept;

  LatterArtLoader(const LatterArtLoader &) = delete;
  LatterArtLoader &operator=(const LatterArtLoader &) = delete;

  void configure_target_dims(uint16_t remote_w, uint16_t remote_h,
                             uint16_t full_w, uint16_t full_h) noexcept;

  void bind_before_free_hook(ArtBeforeFreeFn fn) noexcept { before_free_fn_ = fn; }

  uint16_t target_width(OnlineImgSlot slot) const noexcept;
  uint16_t target_height(OnlineImgSlot slot) const noexcept;

  // Queue an asynchronous HTTP/HTTPS JPEG fetch+decode on the `latter_art` worker.
  // Supersedes any prior queued/in-flight request for the same slot via atomic generation bump.
  bool request_fetch(OnlineImgSlot slot, std::string_view url) noexcept;

  // Cancel any queued or in-flight request for `slot` without freeing the currently displayed buffer.
  void cancel_slot(OnlineImgSlot slot) noexcept;

  // Cancel any queued or in-flight requests across all 4 slots (retaining live buffers).
  void abort_inflight_all() noexcept;

  // Cancel `slot`, notify `before_free_fn_` (`art_canvas_drop`), and free its PSRAM buffer.
  void release_slot(OnlineImgSlot slot) noexcept;

  // Evict all 4 decoded PSRAM art buffers and cancel any in-flight downloads.
  void evict_all_slots() noexcept;

  // Abort all in-flight downloads, latch pause guard, and wait for the PSRAM-stacked
  // worker task to park cleanly (required before OTA flash writes or deep-sleep entry).
  bool pause_and_wait(uint32_t timeout_ms = 600U) noexcept;
  void resume() noexcept;
  bool is_paused() const noexcept { return paused_.load(std::memory_order_acquire); }

  // True when no slot download/decode is queued or executing on the background task.
  bool is_quiesced() const noexcept;

  // Fast O(1) atomic check on `loopTask` for completed slot results.
  bool has_pending_events() const noexcept {
    return completed_mask_.load(std::memory_order_acquire) != 0U;
  }

  // Harvest completed background decode/error results onto `loopTask`, atomically
  // swapping new PSRAM buffers into `slots_` and freeing superseded buffers.
  size_t drain_events(ArtLoaderSlotEvent (&out)[kArtSlotCount]) noexcept;

  // Lock-free main-loop (`loopTask`) reader for UI frame composition.
  bool read_slot(OnlineImgSlot slot, const uint16_t *&out_px, int &out_w, int &out_h) const noexcept;
  const uint16_t *slot_data(OnlineImgSlot slot) const noexcept;
  int slot_width(OnlineImgSlot slot) const noexcept;
  int slot_height(OnlineImgSlot slot) const noexcept;

  // Deterministic host unit-test seam (exercises full resize, staging, swap, eviction & abort paths).
  bool complete_with_rgb565_for_test(OnlineImgSlot slot,
                                     const uint16_t *src_px, int src_w, int src_h) noexcept;
  void complete_with_error_for_test(OnlineImgSlot slot) noexcept;
  std::string queued_url_for_test(OnlineImgSlot slot) const;
  bool is_slot_inflight_for_test(OnlineImgSlot slot) const noexcept;
  void reset_for_test() noexcept;

 private:
  struct LiveSlot {
    uint16_t *px{nullptr};
    uint16_t w{0U};
    uint16_t h{0U};
  };

  void free_live_slot_(size_t idx) noexcept;

  uint16_t remote_target_w_{static_cast<uint16_t>(LATTER_SCREEN_W > 32 ? LATTER_SCREEN_W / 2 : 16)};
  uint16_t remote_target_h_{static_cast<uint16_t>(LATTER_SCREEN_H > 32 ? LATTER_SCREEN_H / 2 : 16)};
  uint16_t full_target_w_{static_cast<uint16_t>(LATTER_SCREEN_W)};
  uint16_t full_target_h_{static_cast<uint16_t>(LATTER_SCREEN_H)};

  ArtBeforeFreeFn before_free_fn_{nullptr};
  LiveSlot slots_[kArtSlotCount]{};

  std::atomic<uint32_t> slot_gen_[kArtSlotCount]{};
  std::atomic<uint8_t> pending_req_mask_{0U};
  std::atomic<uint8_t> completed_mask_{0U};
  std::atomic<bool> worker_active_{false};
  std::atomic<bool> paused_{false};

  struct Impl;
  Impl *impl_{nullptr};
};

LatterArtLoader &art_loader() noexcept;

}  // namespace latter_core
