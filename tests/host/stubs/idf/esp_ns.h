#pragma once
#include <cstdint>
typedef void *ns_handle_t;
inline ns_handle_t ns_create(int) { return reinterpret_cast<ns_handle_t>(1); }
inline void ns_process(ns_handle_t, int16_t *, int16_t *) {}
inline void ns_destroy(ns_handle_t) {}
