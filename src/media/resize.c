#include "resize.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

typedef struct { int n, *at; int16_t *w; } Weights; // (n for each new pixel, from old pixel at[k] on; 1 << 14 in all)
struct LvShrink {
  int w, h, ow, oh;
  int bx, by, mw, mh;   // (a much bigger one: bx x by pixels averaged into one first, mw x mh of them)
  Weights across, down;
  uint32_t *sum; int nsum; // (that averaging: the rows so far)
  uint8_t *mid;
  int16_t *ring;        // (the last down.n rows, already narrow: 64 times their value)
  int in, got, done;    // (rows given; rows put in the ring; new rows made)
  uint8_t *out;
  size_t ostride;
};

static float cubic(float x) {
  const float A = -0.6f; // (how hard it pushes back past the nearest ones: -0.5 a little soft, -0.75 with rims)
  x = fabsf(x);
  if (x < 1) return ((A + 2) * x - (A + 3)) * x * x + 1;
  if (x < 2) return ((A * x - 5 * A) * x + 8 * A) * x - 4 * A;
  return 0;
}
// the weights that make `to` pixels of `from`, each old one `box` real ones
static int weigh(Weights *t, double size, int from, int to, int box) {
  double r = size / to / box, wide = r > 1 ? r : 1;
  int n = (int)ceil(4 * wide);
  if (n > from) n = from;
  t->n = n;
  t->at = malloc((size_t)to * sizeof *t->at);
  t->w = malloc((size_t)to * n * sizeof *t->w);
  float *f = malloc((size_t)n * sizeof *f);
  if (!t->at || !t->w || !f) { free(f); return -1; }
  for (int k = 0; k < to; k++) {
    double c = (k + 0.5) * r - 0.5;
    int at = (int)ceil(c - 2 * wide);
    if (at > from - n) at = from - n;
    if (at < 0) at = 0;
    float all = 0;
    for (int j = 0; j < n; j++) all += f[j] = cubic((float)((at + j - c) / wide));
    int16_t *w = t->w + (size_t)k * n;
    int left = 1 << 14, top = 0;
    for (int j = 0; j < n; j++) { w[j] = (int16_t)lrintf(f[j] / all * (1 << 14)); left -= w[j]; if (w[j] > w[top]) top = j; }
    w[top] = (int16_t)(w[top] + left); // (to the last bit: a flat colour stays that colour)
    t->at[k] = at;
  }
  free(f);
  return 0;
}

// a row made narrow
static void across_row(const LvShrink *s, const uint8_t *src, int16_t *to) {
  const int n = s->across.n;
  const int16_t *w = s->across.w;
  for (int x = 0; x < s->ow; x++, to += 4, w += n) {
    const uint8_t *p = src + (size_t)s->across.at[x] * 4;
#ifdef __ARM_NEON
    int32x4_t a = vdupq_n_s32(0);
    int j = 0;
    for (; j + 4 <= n; j += 4) {
      uint8x16_t q = vld1q_u8(p + j * 4);
      int16x8_t lo = vreinterpretq_s16_u16(vmovl_u8(vget_low_u8(q))), hi = vreinterpretq_s16_u16(vmovl_u8(vget_high_u8(q)));
      int16x4_t c = vld1_s16(w + j);
      a = vmlal_lane_s16(a, vget_low_s16(lo), c, 0);
      a = vmlal_lane_s16(a, vget_high_s16(lo), c, 1);
      a = vmlal_lane_s16(a, vget_low_s16(hi), c, 2);
      a = vmlal_lane_s16(a, vget_high_s16(hi), c, 3);
    }
    for (; j < n; j++) {
      uint32x2_t one = vld1_dup_u32((const uint32_t *)(const void *)(p + j * 4));
      a = vmlal_n_s16(a, vget_low_s16(vreinterpretq_s16_u16(vmovl_u8(vreinterpret_u8_u32(one)))), w[j]);
    }
    vst1_s16(to, vrshrn_n_s32(a, 8));
#else
    int a[4] = {128, 128, 128, 128};
    for (int j = 0; j < n; j++) for (int c = 0; c < 4; c++) a[c] += p[j * 4 + c] * w[j];
    for (int c = 0; c < 4; c++) to[c] = (int16_t)(a[c] >> 8);
#endif
  }
}
// a new row: the rows in the ring, mixed
static void down_row(LvShrink *s) {
  const int n = s->down.n, vals = s->ow * 4;
  const int16_t *w = s->down.w + (size_t)s->done * n, *row[64];
  for (int j = 0; j < n; j++) row[j] = s->ring + (size_t)((s->down.at[s->done] + j) % n) * vals;
  uint8_t *o = s->out + (size_t)s->done * s->ostride;
  int x = 0;
#ifdef __ARM_NEON
  for (; x + 8 <= vals; x += 8) {
    int16x8_t q = vld1q_s16(row[0] + x);
    int32x4_t a = vmull_n_s16(vget_low_s16(q), w[0]), b = vmull_n_s16(vget_high_s16(q), w[0]);
    for (int j = 1; j < n; j++) {
      q = vld1q_s16(row[j] + x);
      int16x4_t c = vld1_dup_s16(w + j);
      a = vmlal_s16(a, vget_low_s16(q), c);
      b = vmlal_s16(b, vget_high_s16(q), c);
    }
    vst1_u8(o + x, vqrshrun_n_s16(vcombine_s16(vqrshrn_n_s32(a, 16), vqrshrn_n_s32(b, 16)), 4));
  }
#endif
  for (; x < vals; x++) {
    int a = 1 << 15;
    for (int j = 0; j < n; j++) a += row[j][x] * w[j];
    a = ((a >> 16) + 8) >> 4;
    o[x] = (uint8_t)(a < 0 ? 0 : a > 255 ? 255 : a);
  }
  s->done++;
}
static void one_row(LvShrink *s, const uint8_t *src) {
  across_row(s, src, s->ring + (size_t)(s->got % s->down.n) * s->ow * 4);
  s->got++;
  while (s->done < s->oh && s->down.at[s->done] + s->down.n <= s->got) down_row(s);
}
// (a much bigger picture: its pixels averaged in boxes first, so four to eight old ones are left to
//  weigh for each new one, however big it was)
static void averages(const uint32_t *sum, int px, uint32_t of, uint8_t *to) {
  uint64_t inv = ((1ull << 32) + of - 1) / of; // (a multiply, not a divide, for each)
  for (int k = 0; k < px * 4; k++) to[k] = (uint8_t)((sum[k] + of / 2) * inv >> 32);
}
static void box_done(LvShrink *s) {
  int last = s->mw - 1; // (which may be of fewer)
  averages(s->sum, last, (uint32_t)(s->bx * s->nsum), s->mid);
  averages(s->sum + last * 4, 1, (uint32_t)((s->w - last * s->bx) * s->nsum), s->mid + last * 4);
  memset(s->sum, 0, (size_t)s->mw * 4 * sizeof *s->sum);
  s->nsum = 0;
  one_row(s, s->mid);
}
void lv_shrink_row(LvShrink *s, const uint8_t *src) {
  if (!s || s->in >= s->h) return;
  s->in++;
  if (s->bx == 1 && s->by == 1) { one_row(s, src); return; }
  uint32_t *a = s->sum;
  for (int x = 0; x < s->mw; x++, a += 4) {
    int n = x < s->mw - 1 ? s->bx : s->w - x * s->bx, j = 0;
#ifdef __ARM_NEON
    uint16x8_t two = vdupq_n_u16(0); // (two pixels at a time; 256 of them fit)
    for (; j + 2 <= n && j < 256; j += 2, src += 8) two = vaddw_u8(two, vld1_u8(src));
    vst1q_u32(a, vaddw_u16(vaddw_u16(vld1q_u32(a), vget_low_u16(two)), vget_high_u16(two)));
#endif
    for (; j < n; j++, src += 4) { a[0] += src[0]; a[1] += src[1]; a[2] += src[2]; a[3] += src[3]; }
  }
  if (++s->nsum == s->by || s->in == s->h) box_done(s);
}
static void done_with(LvShrink *s) {
  free(s->across.at); free(s->across.w); free(s->down.at); free(s->down.w);
  free(s->sum); free(s->mid); free(s->ring); free(s);
}
LvShrink *lv_shrink_new(int w, int h, int ow, int oh, uint8_t *out, size_t ostride) {
  if (w < 1 || h < 1 || ow < 1 || oh < 1 || ow > w || oh > h || !out) return NULL;
  LvShrink *s = calloc(1, sizeof *s);
  if (!s) return NULL;
  s->w = w; s->h = h; s->ow = ow; s->oh = oh; s->out = out; s->ostride = ostride;
  s->bx = w / ow / 2 > 1 ? w / ow / 2 : 1;
  s->by = h / oh / 2 > 1 ? h / oh / 2 : 1;
  s->mw = (w + s->bx - 1) / s->bx; s->mh = (h + s->by - 1) / s->by;
  if (weigh(&s->across, w, s->mw, ow, s->bx) || weigh(&s->down, h, s->mh, oh, s->by) || s->down.n > 64) { done_with(s); return NULL; }
  s->ring = malloc((size_t)s->down.n * ow * 4 * sizeof *s->ring);
  if (s->bx > 1 || s->by > 1) { s->sum = calloc((size_t)s->mw * 4, sizeof *s->sum); s->mid = malloc((size_t)s->mw * 4); }
  if (!s->ring || ((s->bx > 1 || s->by > 1) && (!s->sum || !s->mid))) { done_with(s); return NULL; }
  return s;
}
int lv_shrink_end(LvShrink *s) {
  if (!s) return 0;
  int n = s->done;
  done_with(s);
  return n;
}
int lv_shrink(const uint8_t *rgba, size_t stride, int w, int h, uint8_t *out, size_t ostride, int ow, int oh) {
  LvShrink *s = lv_shrink_new(w, h, ow, oh, out, ostride);
  if (!s) return -1;
  for (int y = 0; y < h; y++) lv_shrink_row(s, rgba + (size_t)y * stride);
  return lv_shrink_end(s) == oh ? 0 : -1;
}
