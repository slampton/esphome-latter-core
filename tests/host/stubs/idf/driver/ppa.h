#pragma once
#include <cstdint>
#include "esp_err.h"
typedef void *ppa_client_handle_t;
typedef struct {} ppa_event_data_t;
typedef enum {
  PPA_OPERATION_SRM = 0,
  PPA_OPERATION_BLEND = 1,
  PPA_OPERATION_FILL = 2,
} ppa_operation_t;
typedef enum { PPA_SRM_ROTATION_ANGLE_0 = 0 } ppa_srm_rotation_angle_t;
typedef enum { PPA_SRM_COLOR_MODE_RGB565 = 1 } ppa_srm_color_mode_t;
typedef enum {
  PPA_BLEND_COLOR_MODE_RGB565 = 1,
  PPA_BLEND_COLOR_MODE_A8 = 2,
  PPA_BLEND_COLOR_MODE_A4 = 3,
} ppa_blend_color_mode_t;
typedef enum { PPA_FILL_COLOR_MODE_RGB565 = 1 } ppa_fill_color_mode_t;
typedef enum {
  PPA_ALPHA_NO_CHANGE = 0,
  PPA_ALPHA_FIX_VALUE = 1,
  PPA_ALPHA_SCALE = 2,
  PPA_ALPHA_INVERT = 3,
} ppa_alpha_update_mode_t;
typedef enum {
  PPA_TRANS_MODE_BLOCKING = 0,
  PPA_TRANS_MODE_NON_BLOCKING = 1,
} ppa_trans_mode_t;
typedef struct {
  uint8_t b;
  uint8_t g;
  uint8_t r;
  uint32_t val;
} color_pixel_rgb888_data_t;
typedef struct { ppa_operation_t oper_type; uint32_t max_pending_trans_num; } ppa_client_config_t;
typedef struct { bool (*on_trans_done)(ppa_client_handle_t, ppa_event_data_t *, void *); } ppa_event_callbacks_t;
typedef struct {
  const void *buffer;
  uint32_t pic_w;
  uint32_t pic_h;
  uint32_t block_w;
  uint32_t block_h;
  uint32_t block_offset_x;
  uint32_t block_offset_y;
  ppa_srm_color_mode_t srm_cm;
  ppa_blend_color_mode_t blend_cm;
  ppa_fill_color_mode_t fill_cm;
  uint32_t cm;
} ppa_in_pic_blk_config_t;
typedef struct {
  void *buffer;
  uint32_t buffer_size;
  uint32_t pic_w;
  uint32_t pic_h;
  uint32_t block_offset_x;
  uint32_t block_offset_y;
  ppa_srm_color_mode_t srm_cm;
  ppa_blend_color_mode_t blend_cm;
  ppa_fill_color_mode_t fill_cm;
  uint32_t cm;
} ppa_out_pic_blk_config_t;
typedef struct {
  ppa_in_pic_blk_config_t in;
  ppa_out_pic_blk_config_t out;
  ppa_srm_rotation_angle_t rotation_angle;
  float scale_x;
  float scale_y;
  bool mirror_x;
  bool mirror_y;
  bool rgb_swap;
  bool byte_swap;
  ppa_alpha_update_mode_t alpha_update_mode;
  uint32_t alpha_fix_val;
  float alpha_scale_ratio;
  ppa_trans_mode_t mode;
  void *user_data;
} ppa_srm_oper_config_t;
typedef struct {
  ppa_in_pic_blk_config_t in_bg;
  ppa_in_pic_blk_config_t in_fg;
  ppa_out_pic_blk_config_t out;
  bool bg_rgb_swap;
  bool bg_byte_swap;
  ppa_alpha_update_mode_t bg_alpha_update_mode;
  uint32_t bg_alpha_fix_val;
  float bg_alpha_scale_ratio;
  bool fg_rgb_swap;
  bool fg_byte_swap;
  ppa_alpha_update_mode_t fg_alpha_update_mode;
  uint32_t fg_alpha_fix_val;
  float fg_alpha_scale_ratio;
  color_pixel_rgb888_data_t fg_fix_rgb_val;
  bool bg_ck_en;
  bool fg_ck_en;
  ppa_trans_mode_t mode;
  void *user_data;
} ppa_blend_oper_config_t;
typedef struct {
  ppa_out_pic_blk_config_t out;
  uint32_t fill_block_w;
  uint32_t fill_block_h;
  struct { uint32_t val; } fill_argb_color;
  ppa_trans_mode_t mode;
} ppa_fill_oper_config_t;
inline esp_err_t ppa_register_client(const ppa_client_config_t *, ppa_client_handle_t *out) {
  if (out) *out = reinterpret_cast<void *>(1);
  return ESP_OK;
}
inline esp_err_t ppa_client_register_event_callbacks(ppa_client_handle_t, const ppa_event_callbacks_t *) {
  return ESP_OK;
}
inline esp_err_t ppa_do_scale_rotate_mirror(ppa_client_handle_t, const ppa_srm_oper_config_t *) { return ESP_OK; }
inline esp_err_t ppa_do_blend(ppa_client_handle_t, const ppa_blend_oper_config_t *) { return ESP_OK; }
inline esp_err_t ppa_do_fill(ppa_client_handle_t, const ppa_fill_oper_config_t *) { return ESP_OK; }
