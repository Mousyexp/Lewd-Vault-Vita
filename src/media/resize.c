#include "resize.h"
#include "../core/quick.h"
#include <stdlib.h>
#include <string.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

typedef struct { int n, *at, same; int16_t *w; } Weights; // (n for each new pixel, from old pixel at[k] on; 1 << 14 in all. same: as many as there were, each its own)
struct LvShrink {
  int w, h, ow, oh, ch; // (ch: a pixel's values, four of RGBA or a plane's one)
  int bx, by, mw, mh;   // (a much bigger one: bx x by pixels averaged into one first, mw x mh of them)
  Weights across, down;
  uint32_t *sum; int nsum; // (that averaging: the rows so far)
  uint8_t *mid;
  int16_t *ring; int cap; // (the last cap rows, already narrow: 64 times their value)
  int in, got, done;      // (rows given; rows put in the ring; new rows made)
  uint8_t *out;           // (NULL: a plane's, mixed when all of them are ready)
  size_t ostride;
};

static float cubic(float x) {
  const float A = -0.6f; // (how hard it pushes back past the nearest ones: -0.5 a little soft, -0.75 with rims)
  x = fabsf(x);
  if (x < 1) return ((A + 2) * x - (A + 3)) * x * x + 1;
  if (x < 2) return ((A * x - 5 * A) * x + 8 * A) * x - 4 * A;
  return 0;
}
// the weights that make `to` pixels of `from`, each old one `box` real ones, `size` of which they stand for; by: how
// many are taken at a time
static int weigh(Weights *t, double size, int from, int to, int box, int by) {
  double r = size / to / box, wide = r > 1 ? r : 1;
  t->same = from == to && box == 1 && size == to;
  int n = t->same ? 1 : ((int)ceil(4 * wide) + by - 1) / by * by;
  if (n > from) n = from;
  t->n = n;
  t->at = malloc((size_t)to * sizeof *t->at);
  t->w = malloc((size_t)to * n * sizeof *t->w);
  float *f = malloc((size_t)n * sizeof *f);
  if (!t->at || !t->w || !f) { free(f); return -1; }
  for (int k = 0; k < to; k++) {
    double c = (k + 0.5) * r - 0.5;
    int at = t->same ? k : (int)ceil(c - 2 * wide);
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

// a row made narrow: RGBA's
static void across_rgba(const LvShrink *s, const uint8_t *src, int16_t *to) {
  const int n = s->across.n, *at = s->across.at;
  const int16_t *w = s->across.w;
#ifdef __ARM_NEON
  for (int x = s->ow; x > 0; x--, to += 4) {
    const uint8_t *p = src + (size_t)*at++ * 4;
    int32x4_t a = vdupq_n_s32(0);
    int j = n;
    for (; j >= 4; j -= 4, p += 16, w += 4) {
      const uint8x16_t q = vld1q_u8(p);
      const int16x8_t lo = vreinterpretq_s16_u16(vmovl_u8(vget_low_u8(q))), hi = vreinterpretq_s16_u16(vmovl_u8(vget_high_u8(q)));
      const int16x4_t c = vld1_s16(w);
      a = vmlal_lane_s16(a, vget_low_s16(lo), c, 0);
      a = vmlal_lane_s16(a, vget_high_s16(lo), c, 1);
      a = vmlal_lane_s16(a, vget_low_s16(hi), c, 2);
      a = vmlal_lane_s16(a, vget_high_s16(hi), c, 3);
    }
    if (j >= 2) {
      const int16x8_t q = vreinterpretq_s16_u16(vmovl_u8(vld1_u8(p)));
      a = vmlal_s16(a, vget_low_s16(q), vld1_dup_s16(w));
      a = vmlal_s16(a, vget_high_s16(q), vld1_dup_s16(w + 1));
      j -= 2; p += 8; w += 2;
    }
    if (j) { // (a picture a few pixels wide)
      const uint32x2_t one = vld1_dup_u32((const uint32_t *)(const void *)p);
      a = vmlal_s16(a, vget_low_s16(vreinterpretq_s16_u16(vmovl_u8(vreinterpret_u8_u32(one)))), vld1_dup_s16(w));
      w++;
    }
    vst1_s16(to, vrshrn_n_s32(a, 8));
  }
#else
  for (int x = 0; x < s->ow; x++, to += 4, w += n) {
    const uint8_t *p = src + (size_t)at[x] * 4;
    int a[4] = {128, 128, 128, 128};
    for (int j = 0; j < n; j++) for (int c = 0; c < 4; c++) a[c] += p[j * 4 + c] * w[j];
    for (int c = 0; c < 4; c++) to[c] = (int16_t)(a[c] >> 8);
  }
#endif
}
// and a plane's
static void across_plane(const LvShrink *s, const uint8_t *src, int16_t *to) {
  const int n = s->across.n, *at = s->across.at;
  const int16_t *w = s->across.w;
  int x = s->ow;
  if (s->across.same) {
#ifdef __ARM_NEON
    for (; x >= 8; x -= 8, src += 8, to += 8) vst1q_s16(to, vreinterpretq_s16_u16(vshll_n_u8(vld1_u8(src), 6)));
#endif
    for (; x > 0; x--) *to++ = (int16_t)(*src++ << 6);
    return;
  }
#ifdef __ARM_NEON
  // (four new ones at a time, each of eight old ones or of four)
#define SUM8(k) ({ const int16x8_t q_ = vreinterpretq_s16_u16(vmovl_u8(vld1_u8(src + at[k]))), c_ = vld1q_s16(w + (k) * 8); \
    const int32x4_t a_ = vmlal_s16(vmull_s16(vget_low_s16(q_), vget_low_s16(c_)), vget_high_s16(q_), vget_high_s16(c_)); \
    vpadd_s32(vget_low_s32(a_), vget_high_s32(a_)); })
#define SUM4(k) ({ const uint32x2_t p_ = vld1_dup_u32((const uint32_t *)(const void *)(src + at[k])); \
    const int32x4_t a_ = vmull_s16(vget_low_s16(vreinterpretq_s16_u16(vmovl_u8(vreinterpret_u8_u32(p_)))), vld1_s16(w + (k) * 4)); \
    vpadd_s32(vget_low_s32(a_), vget_high_s32(a_)); })
#define FOUR(SUM) { const int32x2_t a = SUM(0), b = SUM(1), c = SUM(2), d = SUM(3); \
    vst1_s16(to, vrshrn_n_s32(vcombine_s32(vpadd_s32(a, b), vpadd_s32(c, d)), 8)); }
  if (n == 8) for (; x >= 4; x -= 4, at += 4, w += 32, to += 4) FOUR(SUM8)
  else if (n == 4) for (; x >= 4; x -= 4, at += 4, w += 16, to += 4) FOUR(SUM4)
  else if (!(n & 3)) for (; x > 0; x--, to++) {
    const uint8_t *p = src + *at++;
    int32x4_t a = vdupq_n_s32(0);
    for (int j = n; j > 0; j -= 4, p += 4, w += 4) a = vmlal_s16(a, vget_low_s16(vreinterpretq_s16_u16(vmovl_u8(vreinterpret_u8_u32(vld1_dup_u32((const uint32_t *)(const void *)p))))), vld1_s16(w));
    const int32x2_t b = vadd_s32(vget_low_s32(a), vget_high_s32(a));
    vst1_lane_s16(to, vrshrn_n_s32(vcombine_s32(vpadd_s32(b, b), b), 8), 0);
  }
#endif
  for (; x > 0; x--, w += n) {
    const uint8_t *p = src + *at++;
    int a = 128;
    for (int j = 0; j < n; j++) a += p[j] * w[j];
    *to++ = (int16_t)(a >> 8);
  }
}
// new row y: the rows in the ring, mixed
static void mix_row(const LvShrink *s, int y, uint8_t *o) {
  const int n = s->down.n, vals = s->ow * s->ch;
  const int16_t *w = s->down.w + (size_t)y * n, *row[64];
  for (int j = 0; j < n; j++) row[j] = s->ring + (size_t)((s->down.at[y] + j) % s->cap) * vals;
  int x = 0;
#ifdef __ARM_NEON
  // (sixteen values of all its rows at a time)
  for (; x + 16 <= vals; x += 16) {
    int32x4_t a = vdupq_n_s32(0), b = a, c = a, d = a;
    for (int j = 0; j < n; j++) {
      const int16_t *r = row[j] + x;
      const int16x4_t by = vld1_dup_s16(w + j);
      const int16x8_t p = vld1q_s16(r), q = vld1q_s16(r + 8);
      a = vmlal_s16(a, vget_low_s16(p), by);
      b = vmlal_s16(b, vget_high_s16(p), by);
      c = vmlal_s16(c, vget_low_s16(q), by);
      d = vmlal_s16(d, vget_high_s16(q), by);
    }
    const uint8x8_t lo = vqrshrun_n_s16(vcombine_s16(vqrshrn_n_s32(a, 16), vqrshrn_n_s32(b, 16)), 4), hi = vqrshrun_n_s16(vcombine_s16(vqrshrn_n_s32(c, 16), vqrshrn_n_s32(d, 16)), 4);
    vst1q_u8(o + x, vcombine_u8(lo, hi));
  }
#endif
  for (; x < vals; x++) {
    int a = 1 << 15;
    for (int j = 0; j < n; j++) a += row[j][x] * w[j];
    a = ((a >> 16) + 8) >> 4;
    o[x] = (uint8_t)(a < 0 ? 0 : a > 255 ? 255 : a);
  }
}
static int row_ready(const LvShrink *s, int y) { return s->down.at[y] + s->down.n <= s->got; }
static void one_row(LvShrink *s, const uint8_t *src) {
  (s->ch == 1 ? across_plane : across_rgba)(s, src, s->ring + (size_t)(s->got % s->cap) * s->ow * s->ch);
  s->got++;
  if (s->out) for (; s->done < s->oh && row_ready(s, s->done); s->done++) mix_row(s, s->done, s->out + (size_t)s->done * s->ostride);
}
// (a much bigger picture: its pixels averaged in boxes first, so four to eight old ones are left to
//  weigh for each new one, however big it was)
static void averages(const uint32_t *sum, int vals, uint32_t of, uint8_t *to) {
  uint64_t inv = ((1ull << 32) + of - 1) / of; // (a multiply, not a divide, for each)
  for (int k = 0; k < vals; k++) to[k] = (uint8_t)((sum[k] + of / 2) * inv >> 32);
}
static void box_done(LvShrink *s) {
  const int last = s->mw - 1, ch = s->ch; // (which may be of fewer)
  averages(s->sum, last * ch, (uint32_t)(s->bx * s->nsum), s->mid);
  averages(s->sum + last * ch, ch, (uint32_t)((s->w - last * s->bx) * s->nsum), s->mid + last * ch);
  memset(s->sum, 0, (size_t)s->mw * ch * sizeof *s->sum);
  s->nsum = 0;
  one_row(s, s->mid);
}
void lv_shrink_row(LvShrink *s, const uint8_t *src) {
  if (!s || s->in >= s->h) return;
  s->in++;
  if (s->bx == 1 && s->by == 1) { one_row(s, src); return; }
  uint32_t *a = s->sum;
  if (s->ch == 1) for (int x = 0; x < s->mw; x++, a++) for (int n = x < s->mw - 1 ? s->bx : s->w - x * s->bx; n > 0; n--) *a += *src++;
  else for (int x = 0; x < s->mw; x++, a += 4) {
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
  if (!s) return;
  free(s->across.at); free(s->across.w); free(s->down.at); free(s->down.w);
  free(s->sum); free(s->mid); free(s->ring); free(s);
}
// (all but its ring: how many rows that has to hold isn't known yet)
static LvShrink *shrink_of(int ch, int w, int h, double sw, double sh, int ow, int oh) {
  LvShrink *s = calloc(1, sizeof *s);
  if (!s) return NULL;
  s->w = w; s->h = h; s->ow = ow; s->oh = oh; s->ch = ch;
  s->bx = w / ow / 2 > 1 ? w / ow / 2 : 1;
  s->by = h / oh / 2 > 1 ? h / oh / 2 : 1;
  s->mw = (w + s->bx - 1) / s->bx; s->mh = (h + s->by - 1) / s->by;
  if (weigh(&s->across, sw, s->mw, ow, s->bx, ch == 1 ? 4 : 2) || weigh(&s->down, sh, s->mh, oh, s->by, 1) || s->down.n > 64) { done_with(s); return NULL; }
  if (s->bx > 1 || s->by > 1) {
    s->sum = calloc((size_t)s->mw * ch, sizeof *s->sum); s->mid = malloc((size_t)s->mw * ch);
    if (!s->sum || !s->mid) { done_with(s); return NULL; }
  }
  return s;
}
static int ring_of(LvShrink *s, int cap) { s->cap = cap; return (s->ring = malloc((size_t)cap * s->ow * s->ch * sizeof *s->ring)) != NULL; }
LvShrink *lv_shrink_new(int w, int h, int ow, int oh, uint8_t *out, size_t ostride) {
  if (w < 1 || h < 1 || ow < 1 || oh < 1 || ow > w || oh > h || !out) return NULL;
  LvShrink *s = shrink_of(4, w, h, w, h, ow, oh);
  if (!s) return NULL;
  s->out = out; s->ostride = ostride;
  if (!ring_of(s, s->down.n)) { done_with(s); return NULL; }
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

// ---------- a picture in planes ----------
struct LvPlanes {
  int n, video, ow, oh, done;
  LvShrink *s[3];
  uint8_t *line; // (a new row of each, before it's RGBA)
  uint8_t *out;
  size_t ostride;
};
// A row of brightness and colour as RGBA: 64 times their value on the way (b, r: how far from 128)
static int part_of(int v, int by) { return (v * by + (1 << 14)) >> 15; }
static uint8_t level(int v) { v = (v + 32) >> 6; return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }
static void row_rgba(const uint8_t *y, const uint8_t *cb, const uint8_t *cr, int video, uint8_t *o, int n) {
#ifdef __ARM_NEON
  const int16x8_t mid = vdupq_n_s16(128);
  uint8x8x4_t px;
  px.val[3] = vdup_n_u8(255);
  for (; n >= 8; n -= 8, y += 8, cb += 8, cr += 8, o += 32) {
    int16x8_t l = vreinterpretq_s16_u16(vmovl_u8(vld1_u8(y)));
    const int16x8_t b = vshlq_n_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vld1_u8(cb))), mid), 6), r = vshlq_n_s16(vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vld1_u8(cr))), mid), 6);
    if (video) {
      l = vshlq_n_s16(vsubq_s16(l, vdupq_n_s16(16)), 6);
      l = vaddq_s16(l, vqrdmulhq_n_s16(l, 5387));
      px.val[0] = vqrshrun_n_s16(vqaddq_s16(l, vaddq_s16(r, vqrdmulhq_n_s16(r, 19531))), 6);
      px.val[1] = vqrshrun_n_s16(vsubq_s16(vsubq_s16(l, vqrdmulhq_n_s16(b, 12837)), vqrdmulhq_n_s16(r, 26639)), 6);
      px.val[2] = vqrshrun_n_s16(vqaddq_s16(l, vaddq_s16(vaddq_s16(b, b), vqrdmulhq_n_s16(b, 565))), 6);
    } else {
      l = vshlq_n_s16(l, 6);
      px.val[0] = vqrshrun_n_s16(vaddq_s16(l, vaddq_s16(r, vqrdmulhq_n_s16(r, 13173))), 6);
      px.val[1] = vqrshrun_n_s16(vsubq_s16(vsubq_s16(l, vqrdmulhq_n_s16(b, 11277)), vqrdmulhq_n_s16(r, 23401)), 6);
      px.val[2] = vqrshrun_n_s16(vaddq_s16(l, vaddq_s16(b, vqrdmulhq_n_s16(b, 25297))), 6);
    }
    vst4_u8(o, px);
  }
#endif
  for (; n > 0; n--, o += 4) {
    const int b = (*cb++ - 128) * 64, r = (*cr++ - 128) * 64;
    int l = *y++ * 64;
    if (video) {
      l -= 16 * 64; l += part_of(l, 5387);
      o[0] = level(l + r + part_of(r, 19531)); o[1] = level(l - part_of(b, 12837) - part_of(r, 26639)); o[2] = level(l + 2 * b + part_of(b, 565));
    } else { o[0] = level(l + r + part_of(r, 13173)); o[1] = level(l - part_of(b, 11277) - part_of(r, 23401)); o[2] = level(l + b + part_of(b, 25297)); }
    o[3] = 255;
  }
}
static void row_grey(const uint8_t *y, int video, uint8_t *o, int n) {
#ifdef __ARM_NEON
  if (!video) for (; n >= 8; n -= 8, y += 8, o += 32) { const uint8x8_t l = vld1_u8(y); const uint8x8x4_t px = {{l, l, l, vdup_n_u8(255)}}; vst4_u8(o, px); }
#endif
  for (; n > 0; n--, o += 4) {
    int l = *y++;
    if (video) { l = (l - 16) * 64; l = level(l + part_of(l, 5387)); }
    o[0] = o[1] = o[2] = (uint8_t)l; o[3] = 255;
  }
}
// (how many of its rows are in the ring once `rows` of them have been given)
static int narrow_after(const LvShrink *s, long long rows) { return rows >= s->h ? s->mh : (int)rows / s->by; }
LvPlanes *lv_planes_new(int n, const LvPlane *p, int video, int ow, int oh, uint8_t *out, size_t ostride) {
  if ((n != 1 && n != 3) || ow < 1 || oh < 1 || !out) return NULL;
  LvPlanes *s = calloc(1, sizeof *s);
  if (!s) return NULL;
  s->n = n; s->video = video; s->ow = ow; s->oh = oh; s->out = out; s->ostride = ostride;
  int ok = (s->line = malloc((size_t)ow * n)) != NULL;
  for (int k = 0; k < n && ok; k++) ok = p[k].w > 0 && p[k].h > 0 && p[k].step > 0 && (s->s[k] = shrink_of(1, p[k].w, p[k].h, p[k].sw, p[k].sh, ow, oh)) != NULL;
  // (a new row is made once every plane has what it takes: how many rows each of them has to hold until then)
  int cap[3] = {1, 1, 1};
  long long fed = 0;
  for (int y = 0; y < oh && ok; y++) {
    for (int k = 0; k < n; k++) while (narrow_after(s->s[k], fed * p[k].step) < s->s[k]->down.at[y] + s->s[k]->down.n) fed++;
    for (int k = 0; k < n; k++) { const int c = narrow_after(s->s[k], fed * p[k].step) - s->s[k]->down.at[y]; if (c > cap[k]) cap[k] = c; }
  }
  for (int k = 0; k < n && ok; k++) ok = ring_of(s->s[k], cap[k]);
  if (!ok) { lv_planes_end(s); return NULL; }
  return s;
}
void lv_planes_feed(LvPlanes *s, const uint8_t *const at[3], const size_t stride[3], const int rows[3]) {
  for (int k = 0; k < s->n; k++) for (int y = 0; y < rows[k]; y++) lv_shrink_row(s->s[k], at[k] + (size_t)y * stride[k]);
  for (; s->done < s->oh; s->done++) {
    for (int k = 0; k < s->n; k++) if (!row_ready(s->s[k], s->done)) return;
    uint8_t *l = s->line, *o = s->out + (size_t)s->done * s->ostride;
    for (int k = 0; k < s->n; k++) mix_row(s->s[k], s->done, l + (size_t)k * s->ow);
    if (s->n == 1) row_grey(l, s->video, o, s->ow); else row_rgba(l, l + s->ow, l + 2 * (size_t)s->ow, s->video, o, s->ow);
  }
}
int lv_planes_end(LvPlanes *s) {
  if (!s) return 0;
  const int n = s->done;
  for (int k = 0; k < 3; k++) done_with(s->s[k]);
  free(s->line); free(s);
  return n;
}
