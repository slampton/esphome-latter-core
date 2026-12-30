// ==============================================================================
// Host-Test Software PPA & Cache-Coherency Backend Implementation
// (tests/host/host_ppa_backend.cpp)
// Compiled ONLY into host test binaries (never ESP32 firmware).
// ==============================================================================

#include "../../include/ui_gfx.h"

#if defined(LATTER_HOST_TEST) && !defined(USE_ESP32) && defined(LATTER_FB_PPA) && (LATTER_FB_PPA != 0)
#include "host_ppa_backend.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace latter_ui {

struct ppa_client_t {
  ppa_operation_t oper_type = PPA_OPERATION_SRM;
  ppa_event_callbacks_t cbs{};
};

namespace {

PpaHostMockStats &host_ppa_stats_mut() noexcept {
  static PpaHostMockStats s{0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, true};
  return s;
}

}  // namespace

int64_t esp_timer_get_time() noexcept {
  static int64_t tick = 1000LL;
  tick += 50LL;
  return tick;
}

void esp_rom_delay_us(uint32_t) noexcept {}

esp_err_t esp_cache_msync(void *addr, size_t size, int flags) noexcept {
  if (addr == nullptr || size == 0U) return ESP_ERR_INVALID_ARG;
  if ((flags & ESP_CACHE_MSYNC_FLAG_DIR_C2M) != 0) ++host_ppa_stats_mut().writeback_calls;
  if ((flags & ESP_CACHE_MSYNC_FLAG_DIR_M2C) != 0) {
    auto &st = host_ppa_stats_mut();
    ++st.invalidate_calls;
    const uintptr_t lo = reinterpret_cast<uintptr_t>(addr);
    const uintptr_t hi = lo + size;
    constexpr uintptr_t kAlignMask = static_cast<uintptr_t>(kPsramCacheLineAlign - 1U);
    if ((lo & kAlignMask) != 0U || (size & kAlignMask) != 0U) ++st.m2c_unaligned_calls;
    st.last_m2c_lo = lo;
    st.last_m2c_hi = hi;
  }
  return ESP_OK;
}

esp_err_t ppa_register_client(const ppa_client_config_t *cfg, ppa_client_handle_t *out) noexcept {
  if (cfg == nullptr || out == nullptr) return ESP_ERR_INVALID_ARG;
  auto *c = new ppa_client_t{};
  c->oper_type = cfg->oper_type;
  *out = c;
  return ESP_OK;
}

esp_err_t ppa_client_register_event_callbacks(ppa_client_handle_t handle,
                                              const ppa_event_callbacks_t *cbs) noexcept {
  if (handle == nullptr || cbs == nullptr) return ESP_ERR_INVALID_ARG;
  handle->cbs = *cbs;
  return ESP_OK;
}

esp_err_t ppa_do_fill(ppa_client_handle_t handle, const ppa_fill_oper_config_t *cfg) noexcept {
  if (handle == nullptr || cfg == nullptr || cfg->out.buffer == nullptr) return ESP_ERR_INVALID_ARG;
  ++host_ppa_stats_mut().fill_calls;
  const uint32_t v = cfg->fill_argb_color.val;
  const uint16_t r5 = static_cast<uint16_t>((v >> 19) & 0x1FU);
  const uint16_t g6 = static_cast<uint16_t>((v >> 10) & 0x3FU);
  const uint16_t b5 = static_cast<uint16_t>((v >> 3) & 0x1FU);
  const uint16_t rgb565 = static_cast<uint16_t>((r5 << 11) | (g6 << 5) | b5);
  auto *dst = static_cast<uint16_t *>(cfg->out.buffer);
  const size_t max_px = static_cast<size_t>(cfg->out.buffer_size) / sizeof(uint16_t);
  for (uint32_t y = 0U; y < cfg->fill_block_h; ++y) {
    const size_t row_off = static_cast<size_t>(cfg->out.block_offset_y + y) * static_cast<size_t>(cfg->out.pic_w) +
                           static_cast<size_t>(cfg->out.block_offset_x);
    if (row_off + cfg->fill_block_w > max_px) return ESP_ERR_INVALID_ARG;
    for (uint32_t x = 0U; x < cfg->fill_block_w; ++x) dst[row_off + x] = rgb565;
  }
  if (cfg->mode == PPA_TRANS_MODE_NON_BLOCKING && handle->cbs.on_trans_done != nullptr) {
    ppa_event_data_t ev{};
    (void)handle->cbs.on_trans_done(handle, &ev, nullptr);
  }
  return ESP_OK;
}

esp_err_t ppa_do_scale_rotate_mirror(ppa_client_handle_t handle,
                                     const ppa_srm_oper_config_t *cfg) noexcept {
  if (handle == nullptr || cfg == nullptr || cfg->in.buffer == nullptr || cfg->out.buffer == nullptr) {
    return ESP_ERR_INVALID_ARG;
  }
  constexpr uintptr_t kCacheMask = static_cast<uintptr_t>(kPsramCacheLineAlign - 1U);
  if (((reinterpret_cast<uintptr_t>(cfg->in.buffer) |
        reinterpret_cast<uintptr_t>(cfg->out.buffer)) & kCacheMask) != 0U) {
    return ESP_ERR_INVALID_ARG;
  }
  if (cfg->scale_x <= 0.0f || cfg->scale_y <= 0.0f) return ESP_ERR_INVALID_ARG;
  ++host_ppa_stats_mut().srm_calls;
  const auto *src = static_cast<const uint16_t *>(cfg->in.buffer);
  auto *dst = static_cast<uint16_t *>(cfg->out.buffer);
  const uint32_t new_w = static_cast<uint32_t>(static_cast<float>(cfg->in.block_w) * cfg->scale_x + 1e-4f);
  const uint32_t new_h = static_cast<uint32_t>(static_cast<float>(cfg->in.block_h) * cfg->scale_y + 1e-4f);
  const size_t max_dst_px = static_cast<size_t>(cfg->out.buffer_size) / sizeof(uint16_t);
  for (uint32_t dy = 0U; dy < new_h; ++dy) {
    const uint32_t sy = std::min<uint32_t>(
        cfg->in.block_h - 1U, static_cast<uint32_t>(static_cast<float>(dy) / cfg->scale_y));
    const size_t src_row = static_cast<size_t>(cfg->in.block_offset_y + sy) * static_cast<size_t>(cfg->in.pic_w) +
                           static_cast<size_t>(cfg->in.block_offset_x);
    const size_t dst_row = static_cast<size_t>(cfg->out.block_offset_y + dy) * static_cast<size_t>(cfg->out.pic_w) +
                           static_cast<size_t>(cfg->out.block_offset_x);
    if (dst_row + new_w > max_dst_px) return ESP_ERR_INVALID_ARG;
    for (uint32_t dx = 0U; dx < new_w; ++dx) {
      const uint32_t sx = std::min<uint32_t>(
          cfg->in.block_w - 1U, static_cast<uint32_t>(static_cast<float>(dx) / cfg->scale_x));
      dst[dst_row + dx] = src[src_row + sx];
    }
  }
  return ESP_OK;
}

esp_err_t ppa_do_blend(ppa_client_handle_t handle, const ppa_blend_oper_config_t *cfg) noexcept {
  if (handle == nullptr || cfg == nullptr || cfg->in_bg.buffer == nullptr ||
      cfg->in_fg.buffer == nullptr || cfg->out.buffer == nullptr) {
    return ESP_ERR_INVALID_ARG;
  }
  constexpr uintptr_t kCacheMask = static_cast<uintptr_t>(kPsramCacheLineAlign - 1U);
  if (((reinterpret_cast<uintptr_t>(cfg->in_bg.buffer) | reinterpret_cast<uintptr_t>(cfg->in_fg.buffer) |
        reinterpret_cast<uintptr_t>(cfg->out.buffer)) & kCacheMask) != 0U) {
    return ESP_ERR_INVALID_ARG;
  }
  ++host_ppa_stats_mut().blend_calls;
  const auto *bg = static_cast<const uint16_t *>(cfg->in_bg.buffer);
  const auto *fg_a = static_cast<const uint8_t *>(cfg->in_fg.buffer);
  auto *dst = static_cast<uint16_t *>(cfg->out.buffer);
  const uint32_t bw = cfg->in_bg.block_w;
  const uint32_t bh = cfg->in_bg.block_h;
  const uint32_t fr8 = cfg->fg_fix_rgb_val.r;
  const uint32_t fg8 = cfg->fg_fix_rgb_val.g;
  const uint32_t fb8 = cfg->fg_fix_rgb_val.b;
  for (uint32_t y = 0U; y < bh; ++y) {
    const size_t bg_row = static_cast<size_t>(cfg->in_bg.block_offset_y + y) * static_cast<size_t>(cfg->in_bg.pic_w) +
                          static_cast<size_t>(cfg->in_bg.block_offset_x);
    const size_t fg_row = static_cast<size_t>(cfg->in_fg.block_offset_y + y) * static_cast<size_t>(cfg->in_fg.pic_w) +
                          static_cast<size_t>(cfg->in_fg.block_offset_x);
    const size_t out_row = static_cast<size_t>(cfg->out.block_offset_y + y) * static_cast<size_t>(cfg->out.pic_w) +
                           static_cast<size_t>(cfg->out.block_offset_x);
    for (uint32_t x = 0U; x < bw; ++x) {
      uint32_t a8 = 0U;
      if (cfg->fg_alpha_update_mode == PPA_ALPHA_FIX_VALUE) {
        a8 = std::min<uint32_t>(255U, cfg->fg_alpha_fix_val);
      } else {
        uint8_t raw_a = 255U;
        if (cfg->in_fg.blend_cm == PPA_BLEND_COLOR_MODE_A8) {
          raw_a = fg_a[fg_row + x];
        } else if (cfg->in_fg.blend_cm == PPA_BLEND_COLOR_MODE_A4) {
          const size_t idx = fg_row + x;
          const uint8_t byte = fg_a[idx >> 1];
          const uint8_t nib = ((idx & 1U) == 0U) ? (byte & 0x0FU) : (byte >> 4);
          raw_a = static_cast<uint8_t>((nib << 4) | nib);
        }
        a8 = (cfg->fg_alpha_update_mode == PPA_ALPHA_SCALE)
                 ? std::min<uint32_t>(255U, static_cast<uint32_t>(static_cast<float>(raw_a) * cfg->fg_alpha_scale_ratio + 0.5f))
                 : raw_a;
      }
      const uint16_t px = bg[bg_row + x];
      const uint32_t br8 = ((px >> 11) & 0x1FU) << 3;
      const uint32_t bg8 = ((px >> 5) & 0x3FU) << 2;
      const uint32_t bb8 = (px & 0x1FU) << 3;
      const uint32_t inv = 255U - a8;
      const uint32_t or8 = (br8 * inv + fr8 * a8 + 127U) / 255U;
      const uint32_t og8 = (bg8 * inv + fg8 * a8 + 127U) / 255U;
      const uint32_t ob8 = (bb8 * inv + fb8 * a8 + 127U) / 255U;
      dst[out_row + x] = static_cast<uint16_t>(((or8 >> 3) << 11) | ((og8 >> 2) << 5) | (ob8 >> 3));
    }
  }
  return ESP_OK;
}

PpaHostMockStats ppa_host_mock_stats() noexcept {
  return host_ppa_stats_mut();
}

void ppa_host_mock_reset() noexcept {
  auto &s = host_ppa_stats_mut();
  s.writeback_calls = 0U;
  s.invalidate_calls = 0U;
  s.fill_calls = 0U;
  s.srm_calls = 0U;
  s.blend_calls = 0U;
  s.m2c_unaligned_calls = 0U;
  s.last_m2c_lo = 0U;
  s.last_m2c_hi = 0U;
  s.active = true;
}

}  // namespace latter_ui

#elif defined(LATTER_HOST_TEST) && !defined(USE_ESP32)

namespace latter_ui {

PpaHostMockStats ppa_host_mock_stats() noexcept { return PpaHostMockStats{}; }
void ppa_host_mock_reset() noexcept {}

}  // namespace latter_ui

#endif
