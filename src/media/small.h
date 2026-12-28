// A video's picture made as small as its card, for the previews that move (app/loops.c): cut to that shape round its
// middle, and each pixel the mean of the part of it that it stands for. (Four of its pixels picked out instead, as it
// was, made thin lines flicker as they moved.)
// First the rows a small one stands for go into one (and there two, four or eight neighbours into one, where it's more than
// seven to a pixel); those are then weighed by how much of each it covers.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

typedef struct {
  const uint8_t *y, *u, *v; // (YUV with a quarter of the colour, as the decoders give it. v NULL: both colours are in u, in turn (NV12). u NULL too: y is RGBA)
  int yp, cp;               // (bytes from one row to the next)
  int w, h;
  int slow;                 // (in memory the processor reads slowly: a row's read once, in one go, and of those a small one stands for no more than three)
  int deep;                 // (so many bits more than eight, each number in two bytes, the low one first)
  int wide, high;           // (its colours are as wide, or as high, as it is, not half of it)
} LvWhole;
typedef struct LvSmall { uint8_t *y, *u, *v; int w, h; } LvSmall; // (w x h of each, rows without a gap; w in fours, at most LV_SMALL_MOST)

enum { LV_SMALL_MOST = 512, SMALL_ROWS = 10 };
#define LV_SMALL_ROOM(w) (sizeof(SmallWork) + (size_t)((w) + 64) * 14) // (what lv_small wants to work in, for a picture that wide: bytes)

typedef struct { int n, row[SMALL_ROWS]; unsigned by[SMALL_ROWS]; } SmallRows; // (the rows, and how much of each: `all` together)
static inline void small_rows(SmallRows *r, int64_t from, int64_t k, int h, int most, unsigned all) {
  r->n = 0;
  if (k > (int64_t)most << 16) { // (too many: some of them, evenly spaced)
    for (int j = 0; j < most; j++) { r->row[j] = (int)((from + k * (2 * j + 1) / (2 * most)) >> 16); r->by[j] = all * (unsigned)(j + 1) / (unsigned)most - all * (unsigned)j / (unsigned)most; }
    r->n = most;
  } else if (k < 0x10000) { // (made bigger: between the two it's nearest to)
    const int64_t mid = from + k / 2 - 32768;
    const unsigned f = mid < 0 ? 0 : (unsigned)(((mid & 0xFFFF) * all) >> 16);
    r->row[0] = mid < 0 ? 0 : (int)(mid >> 16); r->by[0] = all - f; r->n = 1;
    if (f) { r->row[1] = r->row[0] + 1; r->by[1] = f; r->n = 2; }
  } else {
    unsigned had = 0;
    const int first = (int)(from >> 16), f = (int)(from & 0xFFFF);
    const double each = (double)all / (double)k;
    for (int at = 0; had < all && r->n < SMALL_ROWS; at++) {
      const double upto = ((at + 1) * 65536.0 - f) * each;
      const unsigned u = upto > all - 0.5 ? all : (unsigned)(upto + 0.5);
      if (u > had) { r->row[r->n] = first + at; r->by[r->n++] = u - had; had = u; }
    }
  }
  for (int j = 0; j < r->n; j++) if (r->row[j] > h - 1) r->row[j] = h - 1;
}
#ifdef __ARM_NEON
// (the next 16 of each of n rows, n known while compiling: their sums, two times eight; or, neighbours in pairs, eight)
static inline __attribute__((always_inline)) void small_16(const uint8_t **at, const uint8x8_t *by, int n, uint16x8_t *a, uint16x8_t *b) {
  uint8x16_t c = vld1q_u8(at[0]);
  uint16x8_t s = vmull_u8(vget_low_u8(c), by[0]), t = vmull_u8(vget_high_u8(c), by[0]);
  at[0] += 16;
  for (int k = 1; k < n; k++) { c = vld1q_u8(at[k]); at[k] += 16; s = vmlal_u8(s, vget_low_u8(c), by[k]); t = vmlal_u8(t, vget_high_u8(c), by[k]); }
  *a = s; *b = t;
}
static inline __attribute__((always_inline)) uint16x8_t small_pairs(const uint8_t **at, const uint16x4_t *by, int n) {
  uint16x8_t s = vmulq_lane_u16(vpaddlq_u8(vld1q_u8(at[0])), by[0], 0);
  at[0] += 16;
  for (int k = 1; k < n; k++) { s = vmlaq_lane_u16(s, vpaddlq_u8(vld1q_u8(at[k])), by[k], 0); at[k] += 16; }
  return s;
}
static inline __attribute__((always_inline)) int small_n(uint8_t *restrict to, const uint8_t *const *row, const SmallRows *r, int n, int p, int rows) {
  const uint8_t *at[4] = {row[0], row[rows > 1], row[rows > 2 ? 2 : 0], row[rows > 3 ? 3 : 0]};
  uint8x8_t b8[4];
  uint16x4_t b16[4];
  int x = 0;
  for (int k = 0; k < 4; k++) { const unsigned m = k < rows ? r->by[k] : 0; b8[k] = vdup_n_u8((uint8_t)m); b16[k] = vdup_n_u16((uint16_t)m); }
  if (p == 0) for (; x + 16 <= n; x += 16) { uint16x8_t a, b; small_16(at, b8, rows, &a, &b); vst1q_u8(to, vcombine_u8(vrshrn_n_u16(a, 6), vrshrn_n_u16(b, 6))); to += 16; }
  else if (p == 1) for (; x * 2 + 16 <= n; x += 8) { vst1_u8(to, vrshrn_n_u16(small_pairs(at, b16, rows), 7)); to += 8; }
  else if (p == 2) for (; x * 4 + 32 <= n; x += 8) {
    const uint16x8_t a = small_pairs(at, b16, rows), b = small_pairs(at, b16, rows);
    vst1_u8(to, vrshrn_n_u16(vcombine_u16(vpadd_u16(vget_low_u16(a), vget_high_u16(a)), vpadd_u16(vget_low_u16(b), vget_high_u16(b))), 8)); to += 8;
  } else for (; x * 8 + 32 <= n; x += 4) {
    const uint16x8_t a = small_pairs(at, b16, rows), b = small_pairs(at, b16, rows);
    const uint16x4_t c = vpadd_u16(vpadd_u16(vget_low_u16(a), vget_high_u16(a)), vpadd_u16(vget_low_u16(b), vget_high_u16(b)));
    vst1_u8(to, vrshrn_n_u16(vcombine_u16(c, c), 8)); to += 4;
  }
  return x;
}
#endif
// Rows of n numbers into one of so many times fewer (1 << p): their mean
static inline int small_down(uint8_t *restrict to, const uint8_t *const *row, const SmallRows *r, int n, int p) {
  const int m = (n + (1 << p) - 1) >> p, sh = p < 2 ? 6 + p : 8;
  int x = 0;
#ifdef __ARM_NEON
#define WITH(p) (r->n == 1 ? small_n(to, row, r, n, p, 1) : r->n == 2 ? small_n(to, row, r, n, p, 2) : r->n == 3 ? small_n(to, row, r, n, p, 3) : small_n(to, row, r, n, p, 4))
  if (r->n <= 4) x = p == 0 ? WITH(0) : p == 1 ? WITH(1) : p == 2 ? WITH(2) : WITH(3);
#undef WITH
  // (more of them, of a picture decoded by the processor: that takes so long that this is nothing)
  else if (p == 0) for (; x + 16 <= n; x += 16) {
    uint16x8_t a = vdupq_n_u16(0), b = a;
    for (int k = 0; k < r->n; k++) { const uint8x16_t c = vld1q_u8(row[k] + x); const uint8x8_t w = vdup_n_u8((uint8_t)r->by[k]); a = vmlal_u8(a, vget_low_u8(c), w); b = vmlal_u8(b, vget_high_u8(c), w); }
    vst1q_u8(to + x, vcombine_u8(vrshrn_n_u16(a, 6), vrshrn_n_u16(b, 6)));
  } else for (; (x << p) + 32 <= n; x += 32 >> p) {
    uint16x8_t a = vdupq_n_u16(0), b = a;
    for (int k = 0; k < r->n; k++) { const uint8_t *q = row[k] + (x << p); const uint16x4_t w = vdup_n_u16((uint16_t)r->by[k]); a = vmlaq_lane_u16(a, vpaddlq_u8(vld1q_u8(q)), w, 0); b = vmlaq_lane_u16(b, vpaddlq_u8(vld1q_u8(q + 16)), w, 0); }
    if (p == 1) { vst1q_u8(to + x, vcombine_u8(vrshrn_n_u16(a, 7), vrshrn_n_u16(b, 7))); continue; }
    uint16x4_t c = vpadd_u16(vget_low_u16(a), vget_high_u16(a)), d = vpadd_u16(vget_low_u16(b), vget_high_u16(b));
    if (p == 3) c = d = vpadd_u16(c, d);
    vst1_u8(to + x, vrshrn_n_u16(vcombine_u16(c, d), 8));
  }
#endif
  for (; x < m; x++) {
    unsigned s = 0;
    for (int k = 0; k < r->n; k++) { unsigned t = 0; for (int j = x << p; j < (x + 1) << p; j++) t += row[k][j < n ? j : n - 1]; s += t * r->by[k]; }
    to[x] = (uint8_t)((s + (1u << (sh - 1))) >> sh);
  }
  memset(to + m, to[m - 1], 16); // (what's past its end is its end again)
  return m;
}
// (what each pixel is made of: up to eight numbers in a row, 256 parts in all. Where four do, four pixels' at a time)
typedef union {
  struct { uint8_t at[16], by[16]; uint16_t from; } four;
  struct { uint8_t by[4][8]; uint16_t from[4]; } eight;
} SmallTaps;
static inline void small_taps(SmallTaps *t, int64_t f, int64_t k, int w, int m, int most) {
  for (int x = 0; x < w; x += 4, t++) for (int j = 0; j < 4; j++) {
    int64_t from = f + k * (x + j);
    int by[8] = {0, 0, 0, 0, 0, 0, 0, 0}, i;
    if (k < 0x10000) {
      from += k / 2 - 32768;
      if (from < 0) from = 0;
      i = (int)(from >> 16); by[1] = (int)(from & 0xFFFF) >> 8; by[0] = 256 - by[1];
    } else {
      i = (int)(from >> 16);
      const int64_t end = from + k < (int64_t)(i + most) << 16 ? from + k : (int64_t)(i + most) << 16, all = end - from;
      for (int c = 0, had = 0; c < most && had < 256; c++) {
        const int64_t e = (int64_t)(i + c + 1) << 16 < end ? (int64_t)(i + c + 1) << 16 : end;
        const int upto = (int)(((e - from) * 256 + all / 2) / all);
        by[c] = upto - had; had = upto;
      }
    }
    if (by[0] > 255) { by[0] = 255; by[1] = 1; }
    if (i > m - 1) i = m - 1;
    if (most == 8) { t->eight.from[j] = (uint16_t)i; for (int c = 0; c < 8; c++) t->eight.by[j][c] = (uint8_t)by[c]; continue; }
    if (!j) t->four.from = (uint16_t)i;
    for (int c = 0; c < 4; c++) { const int a = (i + c < m ? i + c : m - 1) - t->four.from; t->four.at[j * 4 + c] = (uint8_t)(a > 15 ? 15 : a); t->four.by[j * 4 + c] = (uint8_t)by[c]; }
  }
}
#ifdef __ARM_NEON
static inline uint16x4_t small_four4(const uint8_t *p, uint8x16_t at, uint8x16_t by) {
  const uint8x8x2_t s = {{vld1_u8(p), vld1_u8(p + 8)}};
  const uint16x8_t a = vmull_u8(vtbl2_u8(s, vget_low_u8(at)), vget_low_u8(by)), b = vmull_u8(vtbl2_u8(s, vget_high_u8(at)), vget_high_u8(by));
  return vpadd_u16(vpadd_u16(vget_low_u16(a), vget_high_u16(a)), vpadd_u16(vget_low_u16(b), vget_high_u16(b)));
}
static inline uint16x4_t small_four8(const uint8_t *from, const SmallTaps *t) {
  const uint8x16_t w0 = vld1q_u8(t->eight.by[0]), w1 = vld1q_u8(t->eight.by[2]);
  const uint16x8_t a = vmull_u8(vld1_u8(from + t->eight.from[0]), vget_low_u8(w0)), b = vmull_u8(vld1_u8(from + t->eight.from[1]), vget_high_u8(w0));
  const uint16x8_t c = vmull_u8(vld1_u8(from + t->eight.from[2]), vget_low_u8(w1)), d = vmull_u8(vld1_u8(from + t->eight.from[3]), vget_high_u8(w1));
  const uint16x4_t e = vpadd_u16(vpadd_u16(vget_low_u16(a), vget_high_u16(a)), vpadd_u16(vget_low_u16(b), vget_high_u16(b)));
  return vpadd_u16(e, vpadd_u16(vpadd_u16(vget_low_u16(c), vget_high_u16(c)), vpadd_u16(vget_low_u16(d), vget_high_u16(d))));
}
static inline void small_put4(uint8_t *to, uint16x4_t a) { vst1_lane_u32((uint32_t *)(void *)to, vreinterpret_u32_u8(vrshrn_n_u16(vcombine_u16(a, a), 8)), 0); }
#endif
// (one row, or (b) two at once)
static inline void small_across(uint8_t *restrict a, uint8_t *restrict b, const uint8_t *restrict p, const uint8_t *restrict q, const SmallTaps *t, int w, int most) {
#ifdef __ARM_NEON
  int x = 0;
  if (most == 8) {
    for (; x + 8 <= w; x += 8, t += 2) {
      vst1_u8(a + x, vrshrn_n_u16(vcombine_u16(small_four8(p, t), small_four8(p, t + 1)), 8));
      if (b) vst1_u8(b + x, vrshrn_n_u16(vcombine_u16(small_four8(q, t), small_four8(q, t + 1)), 8));
    }
    if (x < w) { small_put4(a + x, small_four8(p, t)); if (b) small_put4(b + x, small_four8(q, t)); }
  } else if (b) {
    for (; x + 8 <= w; x += 8, t += 2) {
      const uint8x16_t at = vld1q_u8(t->four.at), by = vld1q_u8(t->four.by), at2 = vld1q_u8(t[1].four.at), by2 = vld1q_u8(t[1].four.by);
      const unsigned f = t->four.from, g = t[1].four.from;
      vst1_u8(a + x, vrshrn_n_u16(vcombine_u16(small_four4(p + f, at, by), small_four4(p + g, at2, by2)), 8));
      vst1_u8(b + x, vrshrn_n_u16(vcombine_u16(small_four4(q + f, at, by), small_four4(q + g, at2, by2)), 8));
    }
    if (x < w) { small_put4(a + x, small_four4(p + t->four.from, vld1q_u8(t->four.at), vld1q_u8(t->four.by))); small_put4(b + x, small_four4(q + t->four.from, vld1q_u8(t->four.at), vld1q_u8(t->four.by))); }
  } else {
    for (; x + 8 <= w; x += 8, t += 2) vst1_u8(a + x, vrshrn_n_u16(vcombine_u16(small_four4(p + t->four.from, vld1q_u8(t->four.at), vld1q_u8(t->four.by)), small_four4(p + t[1].four.from, vld1q_u8(t[1].four.at), vld1q_u8(t[1].four.by))), 8));
    if (x < w) small_put4(a + x, small_four4(p + t->four.from, vld1q_u8(t->four.at), vld1q_u8(t->four.by)));
  }
#else
  for (int x = 0; x < w; x += 4, t++) for (int j = 0; j < 4; j++) {
    unsigned s = 128, r = 128;
    if (most == 8) for (int c = 0; c < 8; c++) { const int i = t->eight.from[j] + c; s += (unsigned)p[i] * t->eight.by[j][c]; if (b) r += (unsigned)q[i] * t->eight.by[j][c]; }
    else for (int c = 0; c < 4; c++) { const int i = t->four.from + t->four.at[j * 4 + c]; s += (unsigned)p[i] * t->four.by[j * 4 + c]; if (b) r += (unsigned)q[i] * t->four.by[j * 4 + c]; }
    a[x + j] = (uint8_t)(s >> 8);
    if (b) b[x + j] = (uint8_t)(r >> 8);
  }
#endif
}
static inline void small_apart(uint8_t *restrict a, uint8_t *restrict b, const uint8_t *restrict p, int n) { // (two in turn: each on its own)
  int x = 0;
#ifdef __ARM_NEON
  for (; x + 16 <= n; x += 16) { const uint8x16x2_t c = vld2q_u8(p + 2 * x); vst1q_u8(a + x, c.val[0]); vst1q_u8(b + x, c.val[1]); }
#endif
  for (; x < n; x++) { a[x] = p[2 * x]; b[x] = p[2 * x + 1]; }
}
static inline void small_shallow(uint8_t *restrict to, const uint8_t *restrict from, int n, int deep) { // (of each number its first eight bits)
  const uint16_t *p = (const uint16_t *)(const void *)from;
  int x = 0;
#ifdef __ARM_NEON
  const int16x8_t by = vdupq_n_s16((int16_t)-deep);
  for (; x + 16 <= n; x += 16) vst1q_u8(to + x, vcombine_u8(vqmovn_u16(vshlq_u16(vld1q_u16(p + x), by)), vqmovn_u16(vshlq_u16(vld1q_u16(p + x + 8), by))));
#endif
  for (; x < n; x++) { const int v = p[x] >> deep; to[x] = (uint8_t)(v > 255 ? 255 : v); }
}
typedef struct { int sw, sh, w, h, is; SmallTaps taps[2][LV_SMALL_MOST / 4 + 1]; } SmallWork; // (for pictures of that size, from one to the next)
// One plane, or (b) two of the same size: in one if there's no q
static inline void small_plane(uint8_t *a, uint8_t *b, int w, int h, const uint8_t *p, const uint8_t *q, int pitch, int pw, int ph, int64_t fx, int64_t fy, int64_t k, int64_t ky, int slow, int deep, SmallTaps *taps, int anew, uint8_t *work) {
  const int two = b && !q, copy = slow || two || deep, x0 = (int)(fx >> 16), planes = b ? 2 : 1, wide = (pw + 47) & ~15;
  const int64_t need = ((fx & 0xFFFF) + k * w + 0xFFFF) >> 16;
  const int n = need < pw - x0 ? (int)need : pw - x0;
  int ex = 0;
  while (ex < 3 && k >> ex > 7 << 16) ex++;
  const int most = copy ? 3 : 8, each = k >> ex > 3 << 16 ? 8 : 4;
  uint8_t *line = work, *other = line + wide, *kept = other + wide;
  int there[SMALL_ROWS];
  for (int j = 0; j < SMALL_ROWS; j++) there[j] = -1;
  if (anew) small_taps(taps, (fx & 0xFFFF) >> ex, k >> ex, w, (n + (1 << ex) - 1) >> ex, each);
  for (int y = 0; y < h; y++, a += w, b += b ? w : 0) {
    SmallRows r;
    small_rows(&r, fy + ky * y, ky, ph, most, ex == 3 ? 32 : 64);
    const uint8_t *row[2][SMALL_ROWS];
    for (int j = 0; j < r.n; j++) {
      const uint8_t *s = p + (size_t)r.row[j] * (size_t)pitch + (size_t)x0 * (two || deep ? 2 : 1), *t = b && q ? q + (size_t)r.row[j] * (size_t)pitch + (size_t)x0 * (deep ? 2 : 1) : NULL;
      if (copy) { // (the last of one and the first of the next may be the same)
        const int at = ky > (int64_t)most << 16 ? j : r.row[j] % 5;
        uint8_t *c = kept + at * wide * planes, *d = c + wide;
        if (there[at] != r.row[j]) { there[at] = r.row[j]; if (two) small_apart(c, d, s, n); else if (deep) { small_shallow(c, s, n, deep); if (t) small_shallow(d, t, n, deep); } else { memcpy(c, s, (size_t)n); if (t) memcpy(d, t, (size_t)n); } }
        s = c; t = d;
      }
      row[0][j] = s; row[1][j] = t;
    }
    small_down(line, row[0], &r, n, ex);
    if (b) small_down(other, row[1], &r, n, ex);
    small_across(a, b, line, other, taps, w, each);
  }
}
// (RGBA, as some of the Vita's decoders give it: made YUV as a JPEG's is, all the way from 0 to 255. Two rows at most)
static inline void small_rgba(const LvWhole *s, const LvSmall *d, int64_t fx, int64_t fy, int64_t k, uint8_t *work) {
  const int x0 = (int)(fx >> 16);
  int n = (int)((fx + k * d->w) >> 16) + 1 - x0;
  if (n > s->w - x0) n = s->w - x0;
  uint32_t *row = (uint32_t *)(void *)work;
  for (int y = 0; y < d->h; y++) {
    const int64_t top = fy + k * y;
    const int rows = k > 0x18000 ? 2 : 1;
    int R[LV_SMALL_MOST] = {0}, G[LV_SMALL_MOST] = {0}, B[LV_SMALL_MOST] = {0};
    for (int r = 0; r < rows; r++) {
      int at = (int)((top + k * (2 * r + 1) / (2 * rows)) >> 16);
      if (at > s->h - 1) at = s->h - 1;
      memcpy(row, s->y + (size_t)at * (size_t)s->yp + (size_t)x0 * 4, (size_t)n * 4);
      for (int x = 0; x < d->w; x++) {
        int a = (int)(((fx & 0xFFFF) + k * x + 32768) >> 16), b = (int)(((fx & 0xFFFF) + k * (x + 1) + 32768) >> 16);
        if (b <= a) b = a + 1;
        if (b > n) { b = n; if (a >= b) a = b - 1; }
        uint32_t rb = 0, g = 0; // (red and blue at once)
        for (int j = a; j < b; j++) { rb += row[j] & 0xFF00FF; g += row[j] >> 8 & 255; }
        const uint32_t each = 65536u / (unsigned)(b - a);
        R[x] += (int)((rb & 0xFFFF) * each >> 8); G[x] += (int)(g * each >> 8); B[x] += (int)((rb >> 16) * each >> 8);
      }
    }
    uint8_t *l = d->y + (size_t)y * (size_t)d->w, *u = d->u + (size_t)y * (size_t)d->w, *v = d->v + (size_t)y * (size_t)d->w;
    for (int x = 0; x < d->w; x++) {
      const int e = R[x] / rows, f = G[x] / rows, g = B[x] / rows, a = (77 * e + 150 * f + 29 * g + 32768) >> 16, b = (-43 * e - 85 * f + 128 * g + 32768 + (128 << 16)) >> 16, c = (128 * e - 107 * f - 21 * g + 32768 + (128 << 16)) >> 16;
      l[x] = (uint8_t)(a > 255 ? 255 : a); u[x] = (uint8_t)(b > 255 ? 255 : b); v[x] = (uint8_t)(c > 255 ? 255 : c);
    }
  }
}
// work: LV_SMALL_ROOM(s->w) bytes, as calloc gives them; the same ones for the next picture
static inline void lv_small(const LvWhole *s, const LvSmall *d, void *work) {
  SmallWork *z = work;
  uint8_t *rest = (uint8_t *)(z + 1);
  const int is = 1 | (s->slow || !s->v) << 1 | (s->deep > 0) << 2 | (s->wide != 0) << 3 | (s->high != 0) << 4, anew = z->sw != s->w || z->sh != s->h || z->w != d->w || z->h != d->h || z->is != is;
  z->sw = s->w; z->sh = s->h; z->w = d->w; z->h = d->h; z->is = is;
  const double kx = (double)s->w / d->w, ky = (double)s->h / d->h, each = kx < ky ? kx : ky;
  const int64_t k = (int64_t)(each * 65536), fx = (int64_t)((s->w - d->w * each) * 32768), fy = (int64_t)((s->h - d->h * each) * 32768);
  if (!s->u) { small_rgba(s, d, fx, fy, k, rest); z->w = 0; return; }
  const int x = s->wide ? 0 : 1, y = s->high ? 0 : 1; // (its colours: half of that, or all)
  small_plane(d->y, NULL, d->w, d->h, s->y, NULL, s->yp, s->w, s->h, fx, fy, k, k, s->slow, s->deep, z->taps[0], anew, rest);
  small_plane(d->u, d->v, d->w, d->h, s->u, s->v, s->cp, (s->w + x) >> x, (s->h + y) >> y, fx >> x, fy >> y, k >> x, k >> y, s->slow, s->deep, z->taps[1], anew, rest);
}

// One made of a video that's to be shown turned a quarter (way: 1 clockwise, -1 the other way), as wide as `to` is high: into `to`
static inline void lv_small_turn(const LvSmall *lies, const LvSmall *to, int way) {
  const uint8_t *const from[3] = {lies->y, lies->u, lies->v};
  uint8_t *const at[3] = {to->y, to->u, to->v};
  for (int k = 0; k < 3; k++) for (int q = 0; q < lies->h; q++) { // (a row of the one, a column of the other)
    const uint8_t *s = from[k] + (size_t)q * (size_t)lies->w;
    uint8_t *d = at[k] + (way > 0 ? to->w - 1 - q : q) + (way > 0 ? 0 : (size_t)(to->h - 1) * (size_t)to->w);
    const ptrdiff_t next = way > 0 ? to->w : -to->w;
    for (int p = 0; p < lies->w; p++, d += next) *d = s[p];
  }
}
