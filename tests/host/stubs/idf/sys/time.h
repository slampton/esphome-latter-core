#pragma once
#include <ctime>
#ifdef _WIN32
struct timeval { time_t tv_sec; long tv_usec; };
inline int settimeofday(const struct timeval *, const void *) { return 0; }
inline struct tm *gmtime_r(const time_t *t, struct tm *out) {
  return gmtime_s(out, t) == 0 ? out : nullptr;
}
#else
#include_next <sys/time.h>
#endif
