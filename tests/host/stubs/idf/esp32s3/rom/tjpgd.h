#pragma once
#include <cstdint>
typedef unsigned int UINT;
typedef uint8_t BYTE;
typedef enum { JDR_OK = 0 } JRESULT;
typedef struct { uint16_t left; uint16_t right; uint16_t top; uint16_t bottom; } JRECT;
typedef struct { uint16_t width; uint16_t height; void *device; } JDEC;
inline JRESULT jd_prepare(JDEC *, UINT (*)(JDEC *, BYTE *, UINT), void *, UINT, void *) { return JDR_OK; }
inline JRESULT jd_decomp(JDEC *, int (*)(JDEC *, void *, JRECT *), BYTE) { return JDR_OK; }
