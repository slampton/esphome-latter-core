#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#define MALLOC_CAP_SPIRAM (1 << 10)
#define MALLOC_CAP_INTERNAL (1 << 11)
#define MALLOC_CAP_8BIT (1 << 2)
#define MALLOC_CAP_DMA (1 << 3)
typedef struct {
  size_t total_free_bytes;
  size_t total_allocated_bytes;
  size_t largest_free_block;
  size_t minimum_free_bytes;
  size_t allocated_blocks;
  size_t free_blocks;
  size_t total_blocks;
} multi_heap_info_t;
inline void *heap_caps_malloc(size_t sz, uint32_t) { return std::malloc(sz); }
inline void *heap_caps_calloc(size_t n, size_t sz, uint32_t) { return std::calloc(n, sz); }
inline void *heap_caps_aligned_alloc(size_t, size_t sz, uint32_t) { return std::malloc(sz); }
inline void heap_caps_free(void *p) { std::free(p); }
inline void heap_caps_get_info(multi_heap_info_t *info, uint32_t) { if (info) *info = {}; }
inline size_t heap_caps_get_free_size(uint32_t) { return 0; }
inline size_t heap_caps_get_minimum_free_size(uint32_t) { return 0; }
inline size_t heap_caps_get_largest_free_block(uint32_t) { return 0; }
