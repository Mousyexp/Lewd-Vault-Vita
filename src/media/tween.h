// The pictures between two of a video's own: where everything in the one went by the other, so the screen can show it on
// its way there, sixty times a second whatever the video has (24, 25, 30, or every other one of its 60 where the decoder has no
// time for more). The sums alone, kept apart from the player (video.c) and the drawing (screens/viewopt.c) so they're
// tested on a PC (tests/tween_test.c).
//
// How: each picture is made small (256 across at most, its light alone). For every 8 x 8 of those, as they'll be on
// the picture BETWEEN the two, the way is looked for along which the one before and the one after look most alike: as far
// back into the first as on into the second. (Looked for on the picture between, there's one for every place on it: no holes, and
// nothing drawn twice.) First a coarse look at everything, on pictures a quarter that size; then finely, from what the
// neighbours have, what was found there the last time, and the coarse one. The GPU then draws the first picture with every
// corner of that grid moved back along its way, and the second, moved the rest of it, over that, as much as is due.
// Two that have nothing to do with each other (a cut) aren't mixed: the one stays until the other's due.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

#define LV_TW_LONG 256 // (the small picture's long side, at most)
#define LV_TW_CELL 8   // (its squares, each with a way of its own)
#define LV_TW_PAD 24   // (its edges go on so far: something can come in from outside)
#define LV_TW_MOST 38  // (the longest way there is, in its pixels: half of it to each side, and the look around it, stay within the edges)
#define LV_TW_LOST 7   // (so much light apart, along the best way there is: another thing altogether)
#define LV_TW_SIDE (LV_TW_LONG / LV_TW_CELL)
#define LV_TW_ROW (LV_TW_LONG + 2 * LV_TW_PAD)

typedef struct {
  int w, h, by;  // (its size; how many of the picture's own pixels one of its is, each way)
  uint8_t px[LV_TW_ROW * LV_TW_ROW];
  uint8_t q[(LV_TW_LONG / 4 + 16) * (LV_TW_LONG / 4 + 16)]; // (a quarter of that, each way, its edges going on for 8)
} LvSmallPic;
#define LV_TW_AT(s, x, y) ((s)->px + ((y) + LV_TW_PAD) * LV_TW_ROW + (x) + LV_TW_PAD)
#define LV_TW_QROW (LV_TW_LONG / 4 + 16)
#define LV_TW_QAT(s, x, y) ((s)->q + ((y) + 8) * LV_TW_QROW + (x) + 8)

typedef struct { int16_t x, y; } LvWay; // (in sixteenths of a small pixel, from the picture before to the one after)
enum { LV_TW_NONE, LV_TW_STILL, LV_TW_MOVES, LV_TW_CUT }; // (not known; nothing moves; it does; the two have nothing to do with each other)
typedef struct LvTween {
  int how, by, w, h, gw, gh;  // (by, w, h: the small picture's; the squares, across and down)
  int off, was;               // (how unlike the two are along their ways, and as they are; a small pixel's light, in sixteenths)
  int lost;                   // (percent of the squares nothing like them was found for: what's made up there is seen to bend)
  LvWay at[(LV_TW_SIDE + 1) * (LV_TW_SIDE + 1)]; // (the grid's corners: gw + 1 of them across, gh + 1 down)
} LvTween;
// (what's needed to work one out, kept from one to the next)
typedef struct { LvWay v[LV_TW_SIDE * LV_TW_SIDE], out[LV_TW_SIDE * LV_TW_SIDE]; uint16_t cost[LV_TW_SIDE * LV_TW_SIDE]; LvWay c[LV_TW_SIDE / 2 * LV_TW_SIDE]; int gw, gh, had; } LvTweens;

// ---- the small picture ----
// (one row of n pixels made of by times as many, the mean of each. Read in big pieces: it's memory the processor has no
//  copy of, where every read takes as long as sixteen)
static inline void lv_tw_row(uint8_t *restrict d, const uint8_t *restrict s, int n, int by) {
  int x = 0;
#ifdef __ARM_NEON
  if (by == 8) for (; x + 8 <= n; x += 8, s += 64) {
    const uint8x16_t a = vld1q_u8(s), b = vld1q_u8(s + 16), c = vld1q_u8(s + 32), e = vld1q_u8(s + 48);
    const uint16x8_t p = vcombine_u16(vpadd_u16(vget_low_u16(vpaddlq_u8(a)), vget_high_u16(vpaddlq_u8(a))), vpadd_u16(vget_low_u16(vpaddlq_u8(b)), vget_high_u16(vpaddlq_u8(b))));
    const uint16x8_t q = vcombine_u16(vpadd_u16(vget_low_u16(vpaddlq_u8(c)), vget_high_u16(vpaddlq_u8(c))), vpadd_u16(vget_low_u16(vpaddlq_u8(e)), vget_high_u16(vpaddlq_u8(e))));
    vst1_u8(d + x, vrshrn_n_u16(vcombine_u16(vpadd_u16(vget_low_u16(p), vget_high_u16(p)), vpadd_u16(vget_low_u16(q), vget_high_u16(q))), 3));
  }
  else if (by == 4) for (; x + 8 <= n; x += 8, s += 32) {
    const uint16x8_t a = vpaddlq_u8(vld1q_u8(s)), b = vpaddlq_u8(vld1q_u8(s + 16));
    vst1_u8(d + x, vrshrn_n_u16(vcombine_u16(vpadd_u16(vget_low_u16(a), vget_high_u16(a)), vpadd_u16(vget_low_u16(b), vget_high_u16(b))), 2));
  }
  else if (by == 2) for (; x + 8 <= n; x += 8, s += 16) vst1_u8(d + x, vrshrn_n_u16(vpaddlq_u8(vld1q_u8(s)), 1));
#endif
  const unsigned k = (65536u + (unsigned)by - 1) / (unsigned)by;
  for (; x < n; x++, s += by) {
    unsigned t = (unsigned)by / 2;
    for (int j = 0; j < by; j++) t += s[j];
    d[x] = (uint8_t)(t * k >> 16);
  }
}
static inline void lv_tw_far(uint8_t *restrict to, const uint8_t *restrict from, int n) {
#ifdef __ARM_NEON
  for (; n >= 64; n -= 64, to += 64, from += 64) {
    const uint8x16_t a = vld1q_u8(from), b = vld1q_u8(from + 16), c = vld1q_u8(from + 32), d = vld1q_u8(from + 48);
    vst1q_u8(to, a); vst1q_u8(to + 16, b); vst1q_u8(to + 32, c); vst1q_u8(to + 48, d);
  }
#endif
  memcpy(to, from, (size_t)n);
}
// (a w x h of pixels, its middle in (8, 8) steps of row on; its edges go on for `pad`)
static inline void lv_tw_edges(uint8_t *at, int row, int w, int h, int pad) {
  for (int y = 0; y < h; y++) { uint8_t *r = at + y * row; memset(r - pad, r[0], (size_t)pad); memset(r + w, r[w - 1], (size_t)pad); }
  for (int k = 1; k <= pad; k++) { memcpy(at - k * row - pad, at - pad, (size_t)(w + 2 * pad)); memcpy(at + (h - 1 + k) * row - pad, at + (h - 1) * row - pad, (size_t)(w + 2 * pad)); }
}
// The picture (its light: w x h at y, pitch from row to row), made small. lines: how many of the rows that one of its is made
// of are read, 1 or 2 (reading them is most of the work). 0: it's too small, or too odd a shape, to be worth it
static inline int lv_small_pic(LvSmallPic *s, const uint8_t *y, int pitch, int w, int h, int lines) {
  uint8_t line[2][2048], two[LV_TW_LONG];
  const int most = w > h ? w : h;
  int by = (most + LV_TW_LONG - 1) / LV_TW_LONG;
  if (by < 1) by = 1;
  s->by = by; s->w = w / by & ~7; s->h = h / by & ~7; // (whole squares: what's left over at the edge goes with them)
  if (s->w < 32 || s->h < 32 || w > 2048) return s->w = 0;
  for (int r = 0; r < s->h; r++) {
    const int from = r * by, a = by > 2 && lines > 1 ? by / 4 : by / 2, b = by > 2 ? by - 1 - by / 4 : by - 1, both = lines > 1 && by > 1;
    uint8_t *d = LV_TW_AT(s, 0, r);
    lv_tw_far(line[0], y + (from + a) * pitch, s->w * by);
    lv_tw_row(d, line[0], s->w, by);
    if (!both || a == b) continue;
    lv_tw_far(line[1], y + (from + b) * pitch, s->w * by);
    lv_tw_row(two, line[1], s->w, by);
    int x = 0;
#ifdef __ARM_NEON
    for (; x + 8 <= s->w; x += 8) vst1_u8(d + x, vrhadd_u8(vld1_u8(d + x), vld1_u8(two + x)));
#endif
    for (; x < s->w; x++) d[x] = (uint8_t)((d[x] + two[x] + 1) >> 1);
  }
  lv_tw_edges(LV_TW_AT(s, 0, 0), LV_TW_ROW, s->w, s->h, LV_TW_PAD);
  const int qw = s->w / 4, qh = s->h / 4;
  for (int r = 0; r < qh; r++) {
    uint8_t *d = LV_TW_QAT(s, 0, r);
    const uint8_t *f = LV_TW_AT(s, 0, r * 4);
    for (int x = 0; x < qw; x++, f += 4) {
#ifdef __ARM_NEON
      uint32x2_t t = vdup_n_u32(0), u = vdup_n_u32(0);
      t = vld1_lane_u32((const uint32_t *)(const void *)f, t, 0); t = vld1_lane_u32((const uint32_t *)(const void *)(f + LV_TW_ROW), t, 1);
      u = vld1_lane_u32((const uint32_t *)(const void *)(f + 2 * LV_TW_ROW), u, 0); u = vld1_lane_u32((const uint32_t *)(const void *)(f + 3 * LV_TW_ROW), u, 1);
      const uint16x4_t p = vpaddl_u8(vreinterpret_u8_u32(t)), q = vpaddl_u8(vreinterpret_u8_u32(u));
      const uint32x2_t e = vpaddl_u16(vadd_u16(p, q));
      d[x] = (uint8_t)((vget_lane_u32(e, 0) + vget_lane_u32(e, 1) + 8) >> 4);
#else
      unsigned t = 8;
      for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) t += f[j * LV_TW_ROW + i];
      d[x] = (uint8_t)(t >> 4);
#endif
    }
  }
  lv_tw_edges(LV_TW_QAT(s, 0, 0), LV_TW_QROW, qw, qh, 8);
  return 1;
}

// ---- how unlike two pieces are ----
// (8 x 8)
static inline unsigned lv_tw_sad8(const uint8_t *a, const uint8_t *b, int row) {
#ifdef __ARM_NEON
  uint16x8_t t = vabdl_u8(vld1_u8(a), vld1_u8(b));
  #pragma GCC unroll 8
  for (int k = 1; k < 8; k++) { a += row; b += row; t = vabal_u8(t, vld1_u8(a), vld1_u8(b)); }
  const uint16x4_t u = vadd_u16(vget_low_u16(t), vget_high_u16(t)), w = vpadd_u16(u, u);
  return (unsigned)vget_lane_u16(vpadd_u16(w, w), 0);
#else
  unsigned t = 0;
  for (int y = 0; y < 8; y++, a += row, b += row) for (int x = 0; x < 8; x++) t += (unsigned)abs(a[x] - b[x]);
  return t;
#endif
}
// (16 x 16 around the square, every other row of it)
static inline unsigned lv_tw_sad16(const uint8_t *a, const uint8_t *b) {
#ifdef __ARM_NEON
  uint8x16_t p = vld1q_u8(a), q = vld1q_u8(b);
  uint16x8_t t = vabdl_u8(vget_low_u8(p), vget_low_u8(q)), u = vabdl_u8(vget_high_u8(p), vget_high_u8(q));
  #pragma GCC unroll 8
  for (int k = 1; k < 8; k++) {
    a += 2 * LV_TW_ROW; b += 2 * LV_TW_ROW;
    p = vld1q_u8(a); q = vld1q_u8(b);
    t = vabal_u8(t, vget_low_u8(p), vget_low_u8(q)); u = vabal_u8(u, vget_high_u8(p), vget_high_u8(q));
  }
  t = vaddq_u16(t, u);
  const uint16x4_t v = vadd_u16(vget_low_u16(t), vget_high_u16(t)), w = vpadd_u16(v, v);
  return (unsigned)vget_lane_u16(vpadd_u16(w, w), 0);
#else
  unsigned t = 0;
  for (int y = 0; y < 8; y++, a += 2 * LV_TW_ROW, b += 2 * LV_TW_ROW) for (int x = 0; x < 16; x++) t += (unsigned)abs(a[x] - b[x]);
  return t;
#endif
}
// (the square whose corner is (x, y) on the picture between: its way (vx, vy), half of it behind and half before)
static inline unsigned lv_tw_off(const LvSmallPic *a, const LvSmallPic *b, int x, int y, int vx, int vy) {
  const int bx = vx >> 1, by = vy >> 1;
  return lv_tw_sad16(LV_TW_AT(a, x - 4 - bx, y - 4 - by), LV_TW_AT(b, x - 4 + vx - bx, y - 4 + vy - by));
}
static inline int lv_tw_mid(int a, int b, int c) { return a > b ? (b > c ? b : a > c ? c : a) : (a > c ? a : b > c ? c : b); }
static inline int lv_tw_in(int v) { return v < -LV_TW_MOST ? -LV_TW_MOST : v > LV_TW_MOST ? LV_TW_MOST : v; }

// ---- where everything went ----
// (the coarse look: every way there is, on pictures a quarter the size; the squares are 32 of the small picture's wide there, one at every 16)
static inline void lv_tw_coarse(LvTweens *k, const LvSmallPic *a, const LvSmallPic *b, int cw, int ch) {
  enum { R = 8 };
  const int qw = a->w / 4, qh = a->h / 4;
  for (int cy = 0; cy < ch; cy++) for (int cx = 0; cx < cw; cx++) {
    int x = cx * 4 - 2, y = cy * 4 - 2, bx = 0, by = 0;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > qw - 8) x = qw - 8;
    if (y > qh - 8) y = qh - 8;
    const unsigned zero = lv_tw_sad8(LV_TW_QAT(a, x, y), LV_TW_QAT(b, x, y), LV_TW_QROW);
    unsigned best = zero;
    if (best > 64) { // (hardly anything moved there: no need to look)
      best = best > 40 ? best - 40 : 0;
      // (nor where it goes on the way it went the last time)
      const LvWay o = k->v[(cy * 2 + (cy * 2 + 1 < k->gh)) * k->gw + cx * 2 + (cx * 2 + 1 < k->gw)];
      const int ox = (o.x + (o.x < 0 ? -2 : 2)) / 4, oy = (o.y + (o.y < 0 ? -2 : 2)) / 4;
      if ((ox || oy) && abs(ox) <= R && abs(oy) <= R) {
        const int hx = ox >> 1, hy = oy >> 1;
        const unsigned c = lv_tw_sad8(LV_TW_QAT(a, x - hx, y - hy), LV_TW_QAT(b, x + ox - hx, y + oy - hy), LV_TW_QROW);
        if (c < best) { best = c; bx = ox; by = oy; }
        if (c <= 96 || c * 4 <= zero) { k->c[cy * cw + cx] = (LvWay){(int16_t)(bx * 4), (int16_t)(by * 4)}; continue; }
      }
      // (every other one first, then those around the best)
      for (int step = 2, fx = 0, fy = 0, r = R; step; step--, fx = bx, fy = by, r = 1)
        for (int vy = fy - r; vy <= fy + r; vy += step) for (int vx = fx - r; vx <= fx + r; vx += step) {
          if (abs(vx) > R || abs(vy) > R) continue;
          const int hx = vx >> 1, hy = vy >> 1;
          const unsigned c = lv_tw_sad8(LV_TW_QAT(a, x - hx, y - hy), LV_TW_QAT(b, x + vx - hx, y + vy - hy), LV_TW_QROW) + (unsigned)(abs(vx) + abs(vy)) * 2;
          if (c < best) { best = c; bx = vx; by = vy; }
        }
    }
    k->c[cy * cw + cx] = (LvWay){(int16_t)(bx * 4), (int16_t)(by * 4)};
  }
}
static inline int lv_tw_part(int lo, int mid, int hi) { // (between two of its steps, where it's least: in sixteenths)
  const int d = lo - 2 * mid + hi;
  if (d <= 0) return 0;
  const int t = 8 * (lo - hi) / d;
  return t > 8 ? 8 : t < -8 ? -8 : t;
}
// From a to b, into *t. k: what was found the last time (all 0 at first)
static inline void lv_tween(LvTweens *k, const LvSmallPic *a, const LvSmallPic *b, LvTween *t) {
  const int gw = a->w / LV_TW_CELL, gh = a->h / LV_TW_CELL;
  t->how = LV_TW_NONE; t->lost = 0; t->by = a->by; t->w = a->w; t->h = a->h; t->gw = gw; t->gh = gh;
  if (!a->w || a->w != b->w || a->h != b->h || a->by != b->by) { k->had = 0; return; }
  if (k->gw != gw || k->gh != gh) { k->gw = gw; k->gh = gh; k->had = 0; }
  if (!k->had) memset(k->v, 0, sizeof k->v);
  const int cw = gw / 2, ch = gh / 2;
  // (nothing moved at all: drawn on twos and threes, as animation is, every other pair is two of the same)
  long same = 0;
  for (int gy = 0; gy < gh; gy++) for (int gx = 0; gx < gw; gx++) same += k->cost[gy * gw + gx] = (uint16_t)lv_tw_off(a, b, gx * 8, gy * 8, 0, 0);
  t->was = (int)(same * 16 / ((long)gw * gh * 128));
  t->off = t->was;
  if (t->was <= 3) { // (a fifth of a step of light, on average... and no square of it by itself much more)
    int more = 0;
    for (int n = 0; n < gw * gh; n++) more += k->cost[n] > 128;
    if (!more) { t->how = LV_TW_STILL; memset(t->at, 0, sizeof t->at); return; }
  }
  lv_tw_coarse(k, a, b, cw, ch);
  // (from the top down, then from the bottom up: what one square has found goes on to those after it)
  long sum = 0;
  for (int pass = 0; pass < 2; pass++) {
    sum = 0;
    for (int n = 0; n < gw * gh; n++) {
      const int m = pass ? gw * gh - 1 - n : n, gx = m % gw, gy = m / gw, d = pass ? -1 : 1, x = gx * 8, y = gy * 8;
      const int zero = (int)lv_tw_off(a, b, x, y, 0, 0);
      int best = zero - 32, vx = 0, vy = 0; // (standing still, unless it's clearly better)
      const int l = gx - d, u = gy - d, left = l >= 0 && l < gw, up = u >= 0 && u < gh;
      LvWay c[10];
      int nc = 0;
      // (what's beside it has now; what was here the last time; what the coarse look says of here, and around)
      if (left) c[nc++] = k->v[gy * gw + l];
      if (up) { c[nc++] = k->v[u * gw + gx]; if (gx + d >= 0 && gx + d < gw) c[nc++] = k->v[u * gw + gx + d]; }
      c[nc++] = k->v[m];
      if (!pass) {
        const int cx = gx / 2 < cw ? gx / 2 : cw - 1, cy = gy / 2 < ch ? gy / 2 : ch - 1, ox = gx & 1 ? 1 : -1, oy = gy & 1 ? 1 : -1;
        c[nc++] = k->c[cy * cw + cx];
        if (cx + ox >= 0 && cx + ox < cw) c[nc++] = k->c[cy * cw + cx + ox];
        if (cy + oy >= 0 && cy + oy < ch) c[nc++] = k->c[(cy + oy) * cw + cx];
      } else {
        if (gx + d >= 0 && gx + d < gw) c[nc++] = k->v[gy * gw + gx + d];
        if (gy + d >= 0 && gy + d < gh) c[nc++] = k->v[(gy + d) * gw + gx];
      }
      // (what those beside it do: going another way than they do has to be worth it)
      const int near = left || up, nx = left && up ? (k->v[gy * gw + l].x + k->v[u * gw + gx].x) / 2 : left ? k->v[gy * gw + l].x : up ? k->v[u * gw + gx].x : 0,
                ny = left && up ? (k->v[gy * gw + l].y + k->v[u * gw + gx].y) / 2 : left ? k->v[gy * gw + l].y : up ? k->v[u * gw + gx].y : 0;
#define LV_TW_APART(x_, y_) (near ? (abs((x_) - nx) + abs((y_) - ny)) * 5 / 2 : 0)
      best += LV_TW_APART(0, 0);
      for (int q = 0; q < nc; q++) {
        int have = !c[q].x && !c[q].y;
        for (int r = 0; r < q && !have; r++) have = c[r].x == c[q].x && c[r].y == c[q].y;
        if (have) continue;
        const int s = (int)lv_tw_off(a, b, x, y, c[q].x, c[q].y) + LV_TW_APART(c[q].x, c[q].y);
        if (s < best) { best = s; vx = c[q].x; vy = c[q].y; }
      }
      // (and around the best of them: further while that's better, then a step at a time)
      static const int8_t AROUND[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
      if (best > 96) for (int far = pass ? 1 : 2; far; far >>= 1)
        for (int again = 0, moved = 1; moved && again < 3; again++) {
          const int ox = vx, oy = vy;
          moved = 0;
          for (int q = 0; q < (far > 1 ? 4 : 8); q++) {
            const int tx = lv_tw_in(ox + AROUND[q][0] * far), ty = lv_tw_in(oy + AROUND[q][1] * far), s = (int)lv_tw_off(a, b, x, y, tx, ty) + LV_TW_APART(tx, ty);
            if (s < best) { best = s; vx = tx; vy = ty; moved = 1; }
          }
        }
      k->v[m] = (LvWay){(int16_t)vx, (int16_t)vy};
      const int off = (int)lv_tw_off(a, b, x, y, vx, vy);
      k->cost[m] = (uint16_t)(off > 65535 ? 65535 : off);
      sum += off;
    }
  }
#undef LV_TW_APART
  k->had = 1;
  t->off = (int)(sum * 16 / ((long)gw * gh * 128));
  // (a cut: along the best ways there are most of it is still nothing like it)
  int lost = 0;
  for (int n = 0; n < gw * gh; n++) lost += k->cost[n] > 128 * 12;
  int far = 0;
  for (int n = 0; n < gw * gh; n++) far += k->cost[n] > 128 * LV_TW_LOST;
  t->lost = far * 100 / (gw * gh);
  if (t->off > 16 * 13 && lost * 5 > gw * gh * 2) { t->how = LV_TW_CUT; k->had = 0; memset(t->at, 0, sizeof t->at); return; }
  // each one's way to a fraction of a step; and one that's unlike all those around it, and no good, goes with them
  for (int gy = 0; gy < gh; gy++) for (int gx = 0; gx < gw; gx++) {
    const int n = gy * gw + gx, x = gx * 8, y = gy * 8;
    const LvWay v = k->v[n];
    int fx = v.x * 16, fy = v.y * 16;
    const int here = k->cost[n];
    if (here > 40) {
      const int l = lv_tw_in(v.x - 1), r = lv_tw_in(v.x + 1), u = lv_tw_in(v.y - 1), d = lv_tw_in(v.y + 1);
      fx += lv_tw_part((int)lv_tw_off(a, b, x, y, l, v.y), here, (int)lv_tw_off(a, b, x, y, r, v.y));
      fy += lv_tw_part((int)lv_tw_off(a, b, x, y, v.x, u), here, (int)lv_tw_off(a, b, x, y, v.x, d));
    }
    k->out[n] = (LvWay){(int16_t)fx, (int16_t)fy};
  }
  for (int gy = 0; gy < gh; gy++) for (int gx = 0; gx < gw; gx++) {
    const int n = gy * gw + gx;
    if (k->cost[n] < 128 * 5) continue;
    const LvWay *o = k->out, c = o[n], l = o[gx ? n - 1 : n], r = o[gx < gw - 1 ? n + 1 : n], u = o[gy ? n - gw : n], d = o[gy < gh - 1 ? n + gw : n];
    // (the middle one of its neighbours' and its own)
    const int mx = lv_tw_mid(lv_tw_mid(l.x, r.x, c.x), lv_tw_mid(u.x, d.x, c.x), c.x), my = lv_tw_mid(lv_tw_mid(l.y, r.y, c.y), lv_tw_mid(u.y, d.y, c.y), c.y);
    k->out[n] = (LvWay){(int16_t)mx, (int16_t)my};
  }
  // the grid's corners: each the mean of the squares that meet there, those that are sure of it counting for more
  for (int gy = 0; gy <= gh; gy++) for (int gx = 0; gx <= gw; gx++) {
    int x = 0, y = 0, all = 0;
    for (int q = 0; q < 4; q++) {
      const int cx = gx - (q & 1), cy = gy - (q >> 1);
      if (cx < 0 || cy < 0 || cx >= gw || cy >= gh) continue;
      const int m = cy * gw + cx, w = 4096 / (64 + k->cost[m] / 4) + 1;
      x += k->out[m].x * w; y += k->out[m].y * w; all += w;
    }
    t->at[gy * (gw + 1) + gx] = (LvWay){(int16_t)(x / all), (int16_t)(y / all)};
  }
  // (where nothing goes anywhere, and it's another picture yet, light or colours changing: mixed as they are)
  t->how = LV_TW_MOVES;
}

// ---- to draw it ----
// One of the two pictures (second: the one after) as a strip of triangles: where on the picture (w x h) each point of it is, and
// which place of that picture goes there, `at` along the way (0 to 1). To p: how many points, LV_TW_POINTS at most
typedef struct { float x, y, u, v; } LvTweenPoint;
#define LV_TW_POINTS (LV_TW_SIDE * ((LV_TW_SIDE + 1) * 2 + 2))
static inline int lv_tween_points(const LvTween *t) { return t->gh * (t->gw + 1) * 2 + (t->gh - 1) * 2; }
static inline float lv_tw_inside(float at, float moved, float most) { return moved == 0 ? at : at + moved < 0.5f ? 0.5f : at + moved > most - 0.5f ? most - 0.5f : at + moved; }
static inline int lv_tween_mesh(const LvTween *t, float w, float h, float at, int second, LvTweenPoint *p) {
  const float cell = (float)(LV_TW_CELL * t->by), k = (second ? 1 - at : -at) * (float)t->by / 16;
  int n = 0;
  for (int r = 0; r < t->gh; r++) for (int c = 0; c <= t->gw; c++) for (int d = 0; d < 2; d++) {
    // (what's left of the picture past its last whole squares goes with those)
    const LvWay o = t->at[(r + d) * (t->gw + 1) + c];
    LvTweenPoint q;
    q.x = c == t->gw ? w : (float)c * cell; q.y = r + d == t->gh ? h : (float)(r + d) * cell;
    q.u = lv_tw_inside(q.x, k * (float)o.x, w); q.v = lv_tw_inside(q.y, k * (float)o.y, h);
    if (r && !c && !d) { p[n] = p[n - 1]; n++; p[n++] = q; } // (on to the next row: two triangles of nothing between)
    p[n++] = q;
  }
  return n;
}
