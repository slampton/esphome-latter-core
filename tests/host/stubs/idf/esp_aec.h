#pragma once
#include <cstdint>
typedef enum {
  AEC_MODE_SR_LOW_COST = 0,
  AEC_MODE_FD_LOW_COST = 5,
  AEC_MODE_FD_HIGH_PERF = 6,
} aec_mode_t;
typedef enum {
  AEC_NLP_LEVEL_NORMAL = 0,
  AEC_NLP_LEVEL_AGGR = 1,
  AEC_NLP_LEVEL_VERYAGGR = 2,
} aec_nlp_level_t;
typedef enum {
  AEC_DR_MODE_ENABLED = 0,
  AEC_DR_MODE_DR_ONLY = 1,
  AEC_DR_MODE_AEC_ONLY = 2,
} aec_dr_mode_t;
typedef struct {
  int mic_num;
  int ref_num;
  int out_num;
  int filter_length;
  int sample_rate;
  uint32_t caps;
  aec_mode_t mode;
  aec_nlp_level_t nlp_level;
  int dr_filter_length;
  int dr_delay;
  aec_dr_mode_t dr_mode;
} aec_config_t;
typedef struct aec_handle_t { int dummy; } aec_handle_t;
inline aec_handle_t *aec_create_from_config(const aec_config_t *) {
  return reinterpret_cast<aec_handle_t *>(1);
}
inline int aec_get_chunksize(const aec_handle_t *) { return 256; }
inline void aec_process(const aec_handle_t *, int16_t *, int16_t *, int16_t *) {}
inline void aec_destroy(aec_handle_t *) {}
