// A picture made half its size, each pixel the mean of four: what's bigger than the screen can show is made smaller so,
// as often as it takes, before it's drawn (video.c) or put down again (ready.c).
#pragma once
#include <stdint.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

// (d: w x h of them, from 2w x 2h of s's)
static inline void halve(uint8_t *restrict d, int dp, const uint8_t *restrict s, int sp, int w, int h) {
  for (int y = 0; y < h; y++, d += dp, s += 2 * sp) {
    const uint8_t *a = s, *b = s + sp;
    int x = 0;
#ifdef __ARM_NEON
    for (; x + 16 <= w; x += 16) {
      __builtin_prefetch(a + 2 * x + 256); __builtin_prefetch(b + 2 * x + 256);
      const uint16x8_t p = vpadalq_u8(vpaddlq_u8(vld1q_u8(a + 2 * x)), vld1q_u8(b + 2 * x)), q = vpadalq_u8(vpaddlq_u8(vld1q_u8(a + 2 * x + 16)), vld1q_u8(b + 2 * x + 16));
      vst1q_u8(d + x, vcombine_u8(vrshrn_n_u16(p, 2), vrshrn_n_u16(q, 2)));
    }
#endif
    for (; x < w; x++) d[x] = (uint8_t)((a[2 * x] + a[2 * x + 1] + b[2 * x] + b[2 * x + 1] + 2) >> 2);
  }
}
