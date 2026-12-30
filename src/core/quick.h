// The small sums everything drawn is made of, as a few instructions where they're used. The Vita's C library has each as a
// function of its own that asks another one twice what kind of numbers it was given: a third of the time a page took to draw
// was that. To the bit what the library's come to, a number that isn't one and -0 included (tests/quick_test.c).
#ifndef LV_QUICK_H
#define LV_QUICK_H
#include <math.h>

static inline float lv_maxf(float a, float b) { return a > b || b != b ? a : b; }
static inline float lv_minf(float a, float b) { return a < b || b != b ? a : b; }
// (from 2^23 on there are no fractions; what isn't a number comes back as it is, and so does -0: hence the sign put back)
static inline float lv_whole_as(float whole, float x) { return __builtin_copysignf(whole, x); }
static inline float lv_floorf(float x) {
  if (!(__builtin_fabsf(x) < 8388608.0f)) return x;
  const float w = (float)(int)x;
  return lv_whole_as(w > x ? w - 1 : w, x);
}
static inline float lv_ceilf(float x) {
  if (!(__builtin_fabsf(x) < 8388608.0f)) return x;
  const float w = (float)(int)x;
  return lv_whole_as(w < x ? w + 1 : w, x);
}
static inline float lv_roundf(float x) { // (a half goes away from 0. What's left over is exact, so 0.49999997 stays 0)
  if (!(__builtin_fabsf(x) < 8388608.0f)) return x;
  const float w = (float)(int)x, left = x - w;
  return lv_whole_as(left >= 0.5f ? w + 1 : left <= -0.5f ? w - 1 : w, x);
}
#ifndef LV_SLOW_MATHS
#define fmaxf(a, b) lv_maxf(a, b)
#define fminf(a, b) lv_minf(a, b)
#define floorf(x) lv_floorf(x)
#define ceilf(x) lv_ceilf(x)
#define roundf(x) lv_roundf(x)
#endif
#endif
