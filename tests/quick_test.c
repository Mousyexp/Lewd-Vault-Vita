// The small sums of src/core/quick.h against the C library's own, to the bit
#define LV_SLOW_MATHS
#include "../src/core/quick.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int bad;
static float of(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static int same(float a, float b) { return (a != a && b != b) || bits(a) == bits(b); }
static void one(float x) {
  volatile float v = x;
  if (!same(lv_floorf(x), floorf(v)) || !same(lv_ceilf(x), ceilf(v)) || !same(lv_roundf(x), roundf(v))) { if (bad++ < 10) printf("one: %.9g (%08x): %.9g %.9g %.9g\n", x, bits(x), lv_floorf(x), lv_ceilf(x), lv_roundf(x)); }
}
// (newlib's, word for word: of two that are equal, 0 and -0, it's the second. This computer's library may choose the other)
static float was_max(float x, float y) { if (isnan(x)) return y; if (isnan(y)) return x; return x > y ? x : y; }
static float was_min(float x, float y) { if (isnan(x)) return y; if (isnan(y)) return x; return x < y ? x : y; }
static void two(float a, float b) {
  if (!same(lv_maxf(a, b), was_max(a, b)) || !same(lv_minf(a, b), was_min(a, b))) { if (bad++ < 10) printf("two: %.9g %.9g: %.9g %.9g\n", a, b, lv_maxf(a, b), lv_minf(a, b)); }
}
int main(void) {
  const float odd[] = {0, -0.0f, 1, -1, 0.5f, -0.5f, 0.49999997f, -0.49999997f, 1.5f, 2.5f, -2.5f, 8388607.5f, 8388608, -8388607.5f, 1e30f, -1e30f, 1e-40f, INFINITY, -INFINITY, NAN, -NAN};
  const int n = (int)(sizeof odd / sizeof *odd);
  for (int a = 0; a < n; a++) { one(odd[a]); for (int b = 0; b < n; b++) two(odd[a], odd[b]); }
  // (every 97th number there is; the pairs: whatever comes)
  uint32_t s = 1; unsigned tried = 0;
  for (uint64_t u = 0; u < 1ull << 32; u += 97) { one(of((uint32_t)u)); s = s * 1664525u + 1013904223u; two(of((uint32_t)u), of(s)); tried++; }
  for (int k = -4000000; k <= 4000000; k++) { one(k / 1024.0f); one(k + 0.5f); }
  if (bad) { printf("quick: %d differ\n", bad); return 1; }
  printf("quick: %u numbers and pairs as the C library has them\n", tried);
  return 0;
}
