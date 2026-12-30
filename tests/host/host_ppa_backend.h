#pragma once

// ==============================================================================
// Host-Test Software PPA & Cache-Coherency Backend Header
// (tests/host/host_ppa_backend.h)
// Included by components/latter_ui/ui_gfx.cpp ONLY when building the host
// P4_PPA_MOCK matrix (LATTER_HOST_TEST && !USE_ESP32 && LATTER_FB_PPA != 0).
// Production ESP32-P4 firmware never sees this file; it includes <driver/ppa.h>.
// ==============================================================================

#include <cstddef>
#include <cstdint>

namespace latter_ui {

using esp_err_t = int;
inline constexpr esp_err_t ESP_OK = 0;
inline constexpr esp_err_t ESP_ERR_INVALID_ARG = -1;
#ifndef IRAM_ATTR
#define IRAM_ATTR
#endif
inline constexpr int ESP_CACHE_MSYNC_FLAG_DIR_C2M = 1;
inline constexpr int ESP_CACHE_MSYNC_FLAG_DIR_M2C = 2;

enum ppa_operation_t { PPA_OPERATION_SRM = 0, PPA_OPERATION_BLEND = 1, PPA_OPERATION_FILL = 2 };
enum ppa_trans_mode_t { PPA_TRANS_MODE_BLOCKING = 0, PPA_TRANS_MODE_NON_BLOCKING = 1 };
enum ppa_fill_color_mode_t { PPA_FILL_COLOR_MODE_RGB565 = 0 };
enum ppa_srm_color_mode_t { PPA_SRM_COLOR_MODE_RGB565 = 0 };
enum ppa_srm_rotation_angle_t { PPA_SRM_ROTATION_ANGLE_0 = 0 };
enum ppa_blend_color_mode_t {
  PPA_BLEND_COLOR_MODE_RGB565 = 0,
  PPA_BLEND_COLOR_MODE_A8 = 1,
  PPA_BLEND_COLOR_MODE_A4 = 2
};
enum ppa_alpha_update_mode_t {
  PPA_ALPHA_NO_CHANGE = 0,
  PPA_ALPHA_FIX_VALUE = 1,
  PPA_ALPHA_SCALE = 2
};

struct ppa_client_t;
using ppa_client_handle_t = ppa_client_t *;

struct ppa_event_data_t {
  int dummy = 0;
};
using ppa_event_cb_t = bool (*)(ppa_client_handle_t, ppa_event_data_t *, void *);
struct ppa_event_callbacks_t {
  ppa_event_cb_t on_trans_done = nullptr;
};
struct ppa_client_config_t {
  ppa_operation_t oper_type = PPA_OPERATION_SRM;
  uint32_t max_pending_trans_num = 1U;
};
struct ppa_out_pic_blk_config_t {
  void *buffer = nullptr;
  uint32_t buffer_size = 0U;
  uint32_t pic_w = 0U;
  uint32_t pic_h = 0U;
  uint32_t block_offset_x = 0U;
  uint32_t block_offset_y = 0U;
  int fill_cm = 0;
  int srm_cm = 0;
  int blend_cm = 0;
};
struct ppa_in_pic_blk_config_t {
  const void *buffer = nullptr;
  uint32_t pic_w = 0U;
  uint32_t pic_h = 0U;
  uint32_t block_w = 0U;
  uint32_t block_h = 0U;
  uint32_t block_offset_x = 0U;
  uint32_t block_offset_y = 0U;
  int srm_cm = 0;
  int blend_cm = 0;
};
struct ppa_fill_argb_t {
  uint32_t val = 0U;
};
struct ppa_fill_oper_config_t {
  ppa_out_pic_blk_config_t out{};
  uint32_t fill_block_w = 0U;
  uint32_t fill_block_h = 0U;
  ppa_fill_argb_t fill_argb_color{};
  ppa_trans_mode_t mode = PPA_TRANS_MODE_BLOCKING;
};
struct ppa_srm_oper_config_t {
  ppa_in_pic_blk_config_t in{};
  ppa_out_pic_blk_config_t out{};
  ppa_srm_rotation_angle_t rotation_angle = PPA_SRM_ROTATION_ANGLE_0;
  float scale_x = 1.0f;
  float scale_y = 1.0f;
  ppa_alpha_update_mode_t alpha_update_mode = PPA_ALPHA_NO_CHANGE;
  ppa_trans_mode_t mode = PPA_TRANS_MODE_BLOCKING;
};
struct ppa_rgb_val_t {
  uint8_t r = 0U;
  uint8_t g = 0U;
  uint8_t b = 0U;
};
struct ppa_blend_oper_config_t {
  ppa_in_pic_blk_config_t in_bg{};
  ppa_in_pic_blk_config_t in_fg{};
  ppa_out_pic_blk_config_t out{};
  ppa_alpha_update_mode_t bg_alpha_update_mode = PPA_ALPHA_FIX_VALUE;
  uint32_t bg_alpha_fix_val = 255U;
  ppa_alpha_update_mode_t fg_alpha_update_mode = PPA_ALPHA_NO_CHANGE;
  uint32_t fg_alpha_fix_val = 0U;
  float fg_alpha_scale_ratio = 1.0f;
  ppa_rgb_val_t fg_fix_rgb_val{};
  ppa_trans_mode_t mode = PPA_TRANS_MODE_BLOCKING;
};

int64_t esp_timer_get_time() noexcept;
void esp_rom_delay_us(uint32_t us) noexcept;
esp_err_t esp_cache_msync(void *addr, size_t size, int flags) noexcept;
esp_err_t ppa_register_client(const ppa_client_config_t *cfg, ppa_client_handle_t *out) noexcept;
esp_err_t ppa_client_register_event_callbacks(ppa_client_handle_t handle,
                                              const ppa_event_callbacks_t *cbs) noexcept;
esp_err_t ppa_do_fill(ppa_client_handle_t handle, const ppa_fill_oper_config_t *cfg) noexcept;
esp_err_t ppa_do_scale_rotate_mirror(ppa_client_handle_t handle,
                                     const ppa_srm_oper_config_t *cfg) noexcept;
esp_err_t ppa_do_blend(ppa_client_handle_t handle, const ppa_blend_oper_config_t *cfg) noexcept;

}  // namespace latter_ui
