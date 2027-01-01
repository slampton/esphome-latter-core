#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include "esp_err.h"
typedef void *jpeg_decoder_handle_t;
typedef struct { int intr_priority; int timeout_ms; } jpeg_decode_engine_cfg_t;
typedef enum { JPEG_DEC_ALLOC_INPUT_BUFFER = 0, JPEG_DEC_ALLOC_OUTPUT_BUFFER = 1 } jpeg_dec_buffer_alloc_direction_t;
typedef struct { jpeg_dec_buffer_alloc_direction_t buffer_direction; } jpeg_decode_memory_alloc_cfg_t;
typedef enum {
  JPEG_DOWN_SAMPLING_YUV420 = 0,
  JPEG_DOWN_SAMPLING_YUV422 = 1,
  JPEG_DOWN_SAMPLING_YUV444 = 2,
  JPEG_DOWN_SAMPLING_GRAY = 3,
} jpeg_down_sampling_type_t;
typedef struct {
  uint32_t width;
  uint32_t height;
  jpeg_down_sampling_type_t sample_method;
} jpeg_decode_picture_info_t;
typedef enum { JPEG_DECODE_OUT_FORMAT_RGB565 = 0 } jpeg_dec_output_format_t;
typedef enum { JPEG_DEC_RGB_ELEMENT_ORDER_BGR = 0 } jpeg_dec_rgb_element_order_t;
typedef enum { JPEG_YUV_RGB_CONV_STD_BT601 = 0 } jpeg_yuv_rgb_conv_std_t;
typedef struct {
  jpeg_dec_output_format_t output_format;
  jpeg_dec_rgb_element_order_t rgb_order;
  jpeg_yuv_rgb_conv_std_t conv_std;
} jpeg_decode_cfg_t;
inline esp_err_t jpeg_new_decoder_engine(const jpeg_decode_engine_cfg_t *, jpeg_decoder_handle_t *out) {
  if (out) *out = reinterpret_cast<void *>(1);
  return ESP_OK;
}
inline esp_err_t jpeg_del_decoder_engine(jpeg_decoder_handle_t) { return ESP_OK; }
inline void *jpeg_alloc_decoder_mem(size_t sz, const jpeg_decode_memory_alloc_cfg_t *, size_t *out_sz) {
  if (out_sz) *out_sz = sz;
  return std::malloc(sz);
}
inline esp_err_t jpeg_decoder_get_info(const uint8_t *, uint32_t, jpeg_decode_picture_info_t *) { return ESP_OK; }
inline esp_err_t jpeg_decoder_process(jpeg_decoder_handle_t, const jpeg_decode_cfg_t *, const uint8_t *, uint32_t, uint8_t *, uint32_t, uint32_t *out_sz) {
  if (out_sz) *out_sz = 0;
  return ESP_OK;
}
