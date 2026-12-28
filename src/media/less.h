// A decoded picture into what the GPU draws, no bigger than the screen can show: its own size, or half or a quarter of it each
// way, each pixel the mean of those it stands for; in eight bits whatever it has; and its colours half as wide and as high as
// its light, whatever they were. So a 1080p or 4K video decoded by the processor becomes as big as the screen on its way out of
// the decoder: a quarter of the memory to write (slow: the GPU's own), a quarter for the GPU to read, and room for four times
// as many pictures ahead. (video.c; and ready.c, for one that's put down again)
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

// How often a picture of w x h is halved so that it's still about as big as the screen shows it, whichever way it lies: 0, 1 or 2
static inline int lv_less_by(int w, int h) {
  const int a = w > h ? w : h, b = w > h ? h : w; // (the Vita is turned for the tall ones)
  int by = 0;
  // (it fills the screen one way: that's the size it's seen in. A thirtieth short of it doesn't show)
  while (by < 2 && ((a >> (by + 1)) * 31 >= 960 * 30 || (b >> (by + 1)) * 31 >= 544 * 30)) by++;
  return by;
}
// The planes of a picture: light, blue, red; how far apart their rows are (bytes); whether the colours are half as wide
// and half as high as the light; how many bits there are above eight (then each value takes two bytes). No colours: p[1] NULL
typedef struct LvPlanes { const uint8_t *p[3]; int pitch[3]; int cw, ch, deep; } LvPlanes;

static inline void row_copy(uint8_t *restrict d, const uint8_t *restrict s, int n) {
#ifdef __ARM_NEON
  for (; n >= 64; n -= 64, d += 64, s += 64) {
    __builtin_prefetch(s + 256);
    uint8x16_t a = vld1q_u8(s), b = vld1q_u8(s + 16), c = vld1q_u8(s + 32), e = vld1q_u8(s + 48);
    vst1q_u8(d, a); vst1q_u8(d + 16, b); vst1q_u8(d + 32, c); vst1q_u8(d + 48, e);
  }
#endif
  memcpy(d, s, (size_t)n);
}
// (two rows of colour, blue's and red's, woven into one)
static inline void row_weave(uint8_t *restrict d, const uint8_t *restrict b, const uint8_t *restrict r, int n) {
#ifdef __ARM_NEON
  for (; n >= 16; n -= 16, d += 32, b += 16, r += 16) {
    __builtin_prefetch(b + 128); __builtin_prefetch(r + 128);
    uint8x16x2_t x = {{vld1q_u8(b), vld1q_u8(r)}};
    vst2q_u8(d, x);
  }
#endif
  for (; n > 0; n--) { *d++ = *b++; *d++ = *r++; }
}
// One row of n pixels, each the mean of a block of 1 << bx by 1 << by of s's (rows `pitch` bytes apart; bx 2 and by 3 at
// most). at: which row it is: more than eight bits are rounded up or down in turn, by a pattern of four, so that a soft slope of them
// doesn't become steps
static inline void lv_less_row(uint8_t *restrict d, const uint8_t *restrict s, int pitch, int n, int bx, int by, int deep, int at) {
  if (!(bx | by | deep)) { row_copy(d, s, n); return; }
  static const uint8_t TURN[2][2] = {{0, 2}, {3, 1}};
  const int rows = 1 << by, down = bx + by + deep;
  const int e[2] = {deep ? ((2 * TURN[at & 1][0] + 1) << down) >> 3 : (1 << down) >> 1, deep ? ((2 * TURN[at & 1][1] + 1) << down) >> 3 : (1 << down) >> 1};
  int x = 0;
#ifdef __ARM_NEON
  const uint16x8_t add = vreinterpretq_u16_u32(vdupq_n_u32((uint32_t)e[0] | (uint32_t)e[1] << 16));
  const int16x8_t by_ = vdupq_n_s16((int16_t)-down);
  if (!deep && bx == 1) for (; x + 16 <= n; x += 16) {
    uint16x8_t p = vdupq_n_u16(0), q = p;
    const uint8_t *r = s + 2 * x;
    for (int k = 0; k < rows; k++, r += pitch) { __builtin_prefetch(r + 256); p = vpadalq_u8(p, vld1q_u8(r)); q = vpadalq_u8(q, vld1q_u8(r + 16)); }
    vst1q_u8(d + x, vcombine_u8(vmovn_u16(vshlq_u16(vaddq_u16(p, add), by_)), vmovn_u16(vshlq_u16(vaddq_u16(q, add), by_))));
  }
  else if (!deep && bx == 2) for (; x + 8 <= n; x += 8) {
    uint16x8_t p = vdupq_n_u16(0), q = p;
    const uint8_t *r = s + 4 * x;
    for (int k = 0; k < rows; k++, r += pitch) { __builtin_prefetch(r + 256); p = vpadalq_u8(p, vld1q_u8(r)); q = vpadalq_u8(q, vld1q_u8(r + 16)); }
    const uint16x8_t t = vcombine_u16(vpadd_u16(vget_low_u16(p), vget_high_u16(p)), vpadd_u16(vget_low_u16(q), vget_high_u16(q)));
    vst1_u8(d + x, vmovn_u16(vshlq_u16(vaddq_u16(t, add), by_)));
  }
  else if (!deep) for (; x + 8 <= n; x += 8) {
    uint16x8_t p = add;
    const uint8_t *r = s + x;
    for (int k = 0; k < rows; k++, r += pitch) p = vaddw_u8(p, vld1_u8(r));
    vst1_u8(d + x, vmovn_u16(vshlq_u16(p, by_)));
  }
  else for (; x + 8 <= n; x += 8) { // (each value in two bytes)
    uint16x8_t p = add;
    const uint8_t *r = s + ((size_t)x << (bx + 1));
    for (int k = 0; k < rows; k++, r += pitch) {
      const uint16_t *v = (const uint16_t *)(const void *)r;
      __builtin_prefetch(r + 256);
      if (bx == 0) p = vaddq_u16(p, vld1q_u16(v));
      else {
        const uint16x8_t a = vld1q_u16(v), b = vld1q_u16(v + 8);
        uint16x8_t t = vcombine_u16(vpadd_u16(vget_low_u16(a), vget_high_u16(a)), vpadd_u16(vget_low_u16(b), vget_high_u16(b)));
        if (bx == 2) {
          const uint16x8_t c = vld1q_u16(v + 16), f = vld1q_u16(v + 24), u = vcombine_u16(vpadd_u16(vget_low_u16(c), vget_high_u16(c)), vpadd_u16(vget_low_u16(f), vget_high_u16(f)));
          t = vcombine_u16(vpadd_u16(vget_low_u16(t), vget_high_u16(t)), vpadd_u16(vget_low_u16(u), vget_high_u16(u)));
        }
        p = vaddq_u16(p, t);
      }
    }
    vst1_u8(d + x, vqmovn_u16(vshlq_u16(p, by_)));
  }
#endif
  for (; x < n; x++) {
    unsigned t = (unsigned)e[x & 1];
    const uint8_t *r = s + ((size_t)x << (bx + !!deep));
    for (int k = 0; k < rows; k++, r += pitch) for (int j = 0; j < 1 << bx; j++) t += deep ? ((const uint16_t *)(const void *)r)[j] : r[j];
    t >>= down;
    d[x] = t > 255 ? 255 : (uint8_t)t;
  }
}
// The size it comes out at. Its colours have to come out even: a last odd row or column is left out where it's not taken as it is
static inline void lv_less_size(const LvPlanes *s, int w, int h, int by, int *ow, int *oh) {
  const int as_is = !by && !s->deep && s->cw && s->ch;
  *ow = as_is ? w : (w >> by) & ~1; *oh = as_is ? h : (h >> by) & ~1;
}
// Whether the sums hold (they're of sixteen bits: twelve of 2 x 4 are the most)
static inline int lv_less_can(const LvPlanes *s, int by) { return by + !s->cw <= 2 && (!s->deep || 2 * by + !s->cw + !s->ch + s->deep <= 7); }
// All of it, ow x oh, into light and colours woven, rows `pitch` bytes apart, `rows` of them (the colours' half as many). Its last
// column and row once more where there's room beyond them: the GPU mixes those in at its edges
static inline void lv_less(uint8_t *y, uint8_t *c, int pitch, int rows, int ow, int oh, const LvPlanes *s, int by) {
  for (int k = 0; k < rows && k <= oh; k++) {
    uint8_t *d = y + (size_t)k * (size_t)pitch;
    const int at = k < oh ? k : oh - 1;
    lv_less_row(d, s->p[0] + ((ptrdiff_t)at << by) * s->pitch[0], s->pitch[0], ow, by, by, s->deep, at);
    if (pitch > ow) memset(d + ow, d[ow - 1], (size_t)(pitch - ow));
  }
  const int cw = (ow + 1) / 2, ch = (oh + 1) / 2, bx = by + !s->cw, bh = by + !s->ch;
  uint8_t two[2][1024 + 16];
  for (int k = 0; k < rows / 2 && k <= ch; k++) {
    const ptrdiff_t at = (ptrdiff_t)(k < ch ? k : ch - 1) << bh;
    uint8_t *d = c + (size_t)k * (size_t)pitch;
    if (!s->p[1]) { memset(d, 128, (size_t)pitch); continue; } // (black and white)
    const uint8_t *p[2];
    for (int q = 0; q < 2; q++) {
      p[q] = s->p[q + 1] + at * s->pitch[q + 1];
      if (bx | bh | s->deep) { lv_less_row(two[q], p[q], s->pitch[q + 1], cw, bx, bh, s->deep, k); p[q] = two[q]; }
    }
    row_weave(d, p[0], p[1], cw);
    for (int x = cw * 2; x < pitch; x += 2) { d[x] = p[0][cw - 1]; d[x + 1] = p[1][cw - 1]; }
  }
}
