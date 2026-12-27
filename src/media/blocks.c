// DXT1 (blocks.h). Quick, not the last bit of quality: a video's small pictures, a couple of milliseconds each. The
// two colours a block is mixed from are the ends of the line its pixels lie along, a little in from the furthest.
#include "blocks.h"
#include <stdlib.h>
#include <string.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

static unsigned to565(const int *c) { return (unsigned)((c[0] * 31 + 127) / 255) << 11 | (unsigned)((c[1] * 63 + 127) / 255) << 5 | (unsigned)((c[2] * 31 + 127) / 255); }
static void of565(unsigned v, int *c) {
  const int r = (int)(v >> 11), g = (int)(v >> 5 & 63), b = (int)(v & 31);
  c[0] = r << 3 | r >> 2; c[1] = g << 2 | g >> 4; c[2] = b << 3 | b >> 2;
}
static int to_byte(float x) { return x < 0 ? 0 : x > 255 ? 255 : (int)(x + 0.5f); }
static void put_ends(uint8_t *to, unsigned a, unsigned b) { to[0] = (uint8_t)a; to[1] = (uint8_t)(a >> 8); to[2] = (uint8_t)b; to[3] = (uint8_t)(b >> 8); }
// (the 16 pixels of a block, red, green and blue; sum: of all sixteen)
typedef struct { int16_t c[3][16]; int sum[3]; } Px;
// (which of the four each is: how far along from the one colour (0) to the other, in thirds, the nearest)
static void line_picks(const Px *p, const int *a, const int *b, uint8_t third[16]) {
  const int d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]}, all = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], at0 = b[0] * d[0] + b[1] * d[1] + b[2] * d[2];
#ifdef __ARM_NEON
  const int32x4_t from = vdupq_n_s32(-at0), one = vdupq_n_s32((all + 5) / 6), two = vdupq_n_s32((all + 1) / 2), three = vdupq_n_s32((5 * all + 5) / 6);
  uint16x4_t n[4];
  for (int k = 0; k < 4; k++) {
    int32x4_t t = vmlal_n_s16(from, vld1_s16(p->c[0] + 4 * k), (int16_t)d[0]);
    t = vmlal_n_s16(t, vld1_s16(p->c[1] + 4 * k), (int16_t)d[1]); t = vmlal_n_s16(t, vld1_s16(p->c[2] + 4 * k), (int16_t)d[2]);
    n[k] = vmovn_u32(vaddq_u32(vaddq_u32(vcgeq_s32(t, one), vcgeq_s32(t, two)), vcgeq_s32(t, three))); // (all ones is one less than none)
  }
  vst1q_u8(third, vcombine_u8(vreinterpret_u8_s8(vneg_s8(vreinterpret_s8_u8(vmovn_u16(vcombine_u16(n[0], n[1]))))), vreinterpret_u8_s8(vneg_s8(vreinterpret_s8_u8(vmovn_u16(vcombine_u16(n[2], n[3])))))));
#else
  const int one = (all + 5) / 6, two = (all + 1) / 2, three = (5 * all + 5) / 6;
  for (int k = 0; k < 16; k++) {
    const int t = p->c[0][k] * d[0] + p->c[1][k] * d[1] + p->c[2][k] * d[2] - at0;
    third[k] = (uint8_t)((t >= one) + (t >= two) + (t >= three));
  }
#endif
}
// The line the pixels lie nearest to, its ends a little in from the furthest; then, each pixel having its place on it,
// the ends that suit those places best. (All of which a sixth of the blocks need: half as far off as a guess at the line.)
static void put_line(uint8_t to[8], const Px *p) {
  int cv[6] = {0, 0, 0, 0, 0, 0}, mean[3] = {(p->sum[0] + 8) >> 4, (p->sum[1] + 8) >> 4, (p->sum[2] + 8) >> 4};
#ifdef __ARM_NEON
  int32x4_t rr = vdupq_n_s32(0), rg = rr, rb = rr, gg = rr, gb = rr, bb = rr;
  for (int k = 0; k < 16; k += 4) {
    const int16x4_t r = vsub_s16(vld1_s16(p->c[0] + k), vdup_n_s16((int16_t)mean[0])), g = vsub_s16(vld1_s16(p->c[1] + k), vdup_n_s16((int16_t)mean[1])), b = vsub_s16(vld1_s16(p->c[2] + k), vdup_n_s16((int16_t)mean[2]));
    rr = vmlal_s16(rr, r, r); rg = vmlal_s16(rg, r, g); rb = vmlal_s16(rb, r, b); gg = vmlal_s16(gg, g, g); gb = vmlal_s16(gb, g, b); bb = vmlal_s16(bb, b, b);
  }
#define ALL(a) vpadd_s32(vget_low_s32(a), vget_high_s32(a))
  vst1_s32(cv, vpadd_s32(ALL(rr), ALL(rg))); vst1_s32(cv + 2, vpadd_s32(ALL(rb), ALL(gg))); vst1_s32(cv + 4, vpadd_s32(ALL(gb), ALL(bb)));
#undef ALL
#else
  for (int k = 0; k < 16; k++) {
    const int r = p->c[0][k] - mean[0], g = p->c[1][k] - mean[1], b = p->c[2][k] - mean[2];
    cv[0] += r * r; cv[1] += r * g; cv[2] += r * b; cv[3] += g * g; cv[4] += g * b; cv[5] += b * b;
  }
#endif
  // (its direction: what a few turns through how they vary together make of any other)
  const float m[6] = {(float)cv[0], (float)cv[1], (float)cv[2], (float)cv[3], (float)cv[4], (float)cv[5]};
  float x = m[0], y = m[1], z = m[2];
  if (m[3] > m[0] && m[3] >= m[5]) { x = m[1]; y = m[3]; z = m[4]; } else if (m[5] > m[0]) { x = m[2]; y = m[4]; z = m[5]; }
  for (int k = 0; k < 4; k++) {
    const float s = (x < 0 ? -x : x) + (y < 0 ? -y : y) + (z < 0 ? -z : z);
    if (s < 1) break;
    const float n = 1 / s, u = x * n, v = y * n, w = z * n;
    x = m[0] * u + m[1] * v + m[2] * w; y = m[1] * u + m[3] * v + m[4] * w; z = m[2] * u + m[4] * v + m[5] * w;
  }
  const float s = (x < 0 ? -x : x) + (y < 0 ? -y : y) + (z < 0 ? -z : z);
  int a[3] = {mean[0], mean[1], mean[2]}, b[3] = {mean[0], mean[1], mean[2]};
  if (s >= 1) {
    const int d[3] = {(int)(x * (1024 / s)), (int)(y * (1024 / s)), (int)(z * (1024 / s))};
    int lo = 0, hi = 0;
    for (int k = 0; k < 16; k++) {
      const int t = (p->c[0][k] - mean[0]) * d[0] + (p->c[1][k] - mean[1]) * d[1] + (p->c[2][k] - mean[2]) * d[2];
      if (t < lo) lo = t;
      if (t > hi) hi = t;
    }
    const int in = (hi - lo) >> 4, all = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
    const float f = all ? 1.0f / (float)all : 0, h = (float)(hi - in) * f, l = (float)(lo + in) * f;
    for (int c = 0; c < 3; c++) { a[c] = to_byte((float)mean[c] + (float)d[c] * h); b[c] = to_byte((float)mean[c] + (float)d[c] * l); }
  }
  unsigned ca = to565(a), cb = to565(b);
  uint8_t third[16];
  for (int turn = 0;; turn++) {
    if (ca < cb) { const unsigned t = ca; ca = cb; cb = t; } // (the greater first: four colours, none of them clear)
    put_ends(to, ca, cb);
    if (ca == cb) { memset(to + 4, 0, 4); return; }
    of565(ca, a); of565(cb, b);
    line_picks(p, a, b, third);
    if (turn) break;
    int aa = 0, ab = 0, bb2 = 0, s1[3] = {0, 0, 0};
    for (int k = 0; k < 16; k++) { const int t = third[k], o = 3 - t; aa += t * t; ab += t * o; bb2 += o * o; s1[0] += t * p->c[0][k]; s1[1] += t * p->c[1][k]; s1[2] += t * p->c[2][k]; }
    const int det = aa * bb2 - ab * ab;
    if (!det) break;
    const float f = 3.0f / (float)det;
    for (int c = 0; c < 3; c++) { const int s2 = 3 * p->sum[c] - s1[c]; a[c] = to_byte((float)(s1[c] * bb2 - s2 * ab) * f); b[c] = to_byte((float)(s2 * aa - s1[c] * ab) * f); }
    const unsigned na = to565(a), nb = to565(b);
    if ((na == ca && nb == cb) || (na == cb && nb == ca)) break;
    ca = na; cb = nb;
  }
  static const uint8_t PICK[4] = {1, 3, 2, 0};
  for (int k = 0; k < 4; k++) to[4 + k] = (uint8_t)(PICK[third[k * 4]] | PICK[third[k * 4 + 1]] << 2 | PICK[third[k * 4 + 2]] << 4 | PICK[third[k * 4 + 3]] << 6);
}
void lv_block_put(uint8_t to[8], const uint8_t *rgba, size_t stride) {
  Px p = {.sum = {0, 0, 0}};
  for (int k = 0; k < 16; k++) {
    const uint8_t *q = rgba + (size_t)(k >> 2) * stride + (size_t)(k & 3) * 4;
    for (int c = 0; c < 3; c++) { p.c[c][k] = q[c]; p.sum[c] += q[c]; }
  }
  put_line(to, &p);
}
void lv_block_get(const uint8_t t[8], uint8_t rgba[64]) {
  const unsigned ca = t[0] | (unsigned)t[1] << 8, cb = t[2] | (unsigned)t[3] << 8;
  int c[4][3];
  of565(ca, c[0]); of565(cb, c[1]);
  for (int k = 0; k < 3; k++) {
    c[2][k] = ca > cb ? (2 * c[0][k] + c[1][k]) / 3 : (c[0][k] + c[1][k]) / 2;
    c[3][k] = ca > cb ? (c[0][k] + 2 * c[1][k]) / 3 : 0;
  }
  for (int k = 0; k < 16; k++) {
    const int i = t[4 + (k >> 2)] >> (2 * (k & 3)) & 3;
    for (int j = 0; j < 3; j++) rgba[k * 4 + j] = (uint8_t)c[i][j];
    rgba[k * 4 + 3] = ca <= cb && i == 3 ? 0 : 255;
  }
}

// ---------- a video's small pictures ----------
// Mostly the pixels of a block differ in light alone: then the line they lie along is known, no search for it. Where
// they hardly differ at all it's one colour, and that's put between two of the 65,536 a block can name, so that a soft
// shade doesn't turn into steps. The rest are made RGB, and the line is looked for.
typedef struct { uint8_t least[256], most[256], far[256]; } Row; // (a row of blocks: from what to what each one's numbers go, and how far the furthest is from what it was)
struct LvLook {
  int w, h, first;
  uint8_t *y, *u, *v; // (as they were when each block was last made)
  uint8_t *b, *bits;
  Row ry, ru, rv;
};
enum { LK_LIGHT = 3, LK_COLOUR = 4 }; // (nobody sees less than that change)
static uint8_t one5[256][2], one6[256][2]; // (for each shade: the two whose first third from the one to the other comes nearest)
static void ones(uint8_t to[256][2], int bits) {
  const int n = 1 << bits;
  for (int c = 0; c < 256; c++) {
    int best = 1 << 30;
    for (int a = 0; a < n; a++) for (int b = 0; b < n; b++) {
      const int ea = a << (8 - bits) | a >> (2 * bits - 8), eb = b << (8 - bits) | b >> (2 * bits - 8), d = (2 * ea + eb) / 3 - c, far = ea > eb ? ea - eb : eb - ea;
      const int off = (d < 0 ? -d : d) * 100 + far * 3; // (and near each other: how a GPU mixes them isn't said to the last bit)
      if (off < best) { best = off; to[c][0] = (uint8_t)a; to[c][1] = (uint8_t)b; }
    }
  }
}
LvLook *lv_look_new(int w, int h) {
  if (w < 4 || h < 4 || w > 1024 || h > 1024 || (w | h) & 3) return NULL;
  static int made;
  if (!made) { ones(one5, 5); ones(one6, 6); __sync_synchronize(); made = 1; }
  const size_t px = (size_t)w * (size_t)h, n = px / 16;
  LvLook *l = malloc(sizeof *l + 3 * px + n * 8 + (n + 7) / 8 + 64);
  if (!l) return NULL;
  l->w = w; l->h = h; l->first = 1;
  l->y = (uint8_t *)(((uintptr_t)(l + 1) + 15) & ~(uintptr_t)15);
  l->u = l->y + px; l->v = l->u + px; l->b = l->v + px; l->bits = l->b + n * 8;
  return l;
}
void lv_look_free(LvLook *l) { free(l); }
const uint8_t *lv_look_blocks(const LvLook *l) { return l->b; }
const uint8_t *lv_look_changed(const LvLook *l) { return l->bits; }

typedef struct { int ky, yo, rv, gu, gv, bu; } Mix; // (YUV to RGB, in 256ths)
static int to8(int x) { return x < 0 ? 0 : x > 65535 ? 255 : x >> 8; }
static void to_rgb(const Mix *m, int y, int u, int v, int *c) { // (u and v from their middle)
  const int l = (y - m->yo) * m->ky + 128;
  c[0] = to8(l + m->rv * v); c[1] = to8(l - m->gu * u - m->gv * v); c[2] = to8(l + m->bu * u);
}
// (which of the four each pixel is, by its light: t[] are where the 2nd, 3rd and 4th begin. The brightest end is the first
//  colour, or (turned) the second)
static void put_picks(uint8_t *to, const uint8_t *y, int pitch, const int t[3], int turned) {
#ifdef __ARM_NEON
  uint32x4_t r = vdupq_n_u32(0);
  r = vld1q_lane_u32((const uint32_t *)(const void *)y, r, 0);
  r = vld1q_lane_u32((const uint32_t *)(const void *)(y + pitch), r, 1);
  r = vld1q_lane_u32((const uint32_t *)(const void *)(y + 2 * pitch), r, 2);
  r = vld1q_lane_u32((const uint32_t *)(const void *)(y + 3 * pitch), r, 3);
  const uint8x16_t p = vreinterpretq_u8_u32(r), a = vcgeq_u8(p, vdupq_n_u8((uint8_t)t[0])), b = vcgeq_u8(p, vdupq_n_u8((uint8_t)t[1])), c = vcgeq_u8(p, vdupq_n_u8((uint8_t)t[2]));
  // (darkest 1, then 3, 2, 0: the low bit is "not yet the third", the high one "the second or third")
  static const uint8_t LOW[16] = {1, 4, 16, 64, 1, 4, 16, 64, 1, 4, 16, 64, 1, 4, 16, 64}, HIGH[16] = {2, 8, 32, 128, 2, 8, 32, 128, 2, 8, 32, 128, 2, 8, 32, 128};
  const uint8x16_t low = turned ? b : vmvnq_u8(b), at = vorrq_u8(vandq_u8(low, vld1q_u8(LOW)), vandq_u8(vbicq_u8(a, c), vld1q_u8(HIGH)));
  uint8x8_t s = vpadd_u8(vget_low_u8(at), vget_high_u8(at));
  s = vpadd_u8(s, s);
  vst1_lane_u32((uint32_t *)(void *)to, vreinterpret_u32_u8(s), 0);
#else
  for (int j = 0; j < 4; j++, y += pitch) {
    unsigned at = 0;
    for (int k = 0; k < 4; k++) {
      const int a = y[k] >= t[0], b = y[k] >= t[1], c = y[k] >= t[2];
      at |= (unsigned)((turned ? b : !b) | (a && !c) << 1) << (2 * k);
    }
    to[j] = (uint8_t)at;
  }
#endif
}
static void row_look(Row *r, const uint8_t *now, const uint8_t *was, int w) {
  int x = 0;
#ifdef __ARM_NEON
  for (; x + 32 <= w; x += 32) {
    uint8x16_t lo[2], hi[2], d[2];
    for (int k = 0; k < 2; k++) {
      const uint8_t *p = now + x + 16 * k, *q = was + x + 16 * k;
      const uint8x16_t a = vld1q_u8(p), b = vld1q_u8(p + w), c = vld1q_u8(p + 2 * w), e = vld1q_u8(p + 3 * w);
      lo[k] = vminq_u8(vminq_u8(a, b), vminq_u8(c, e)); hi[k] = vmaxq_u8(vmaxq_u8(a, b), vmaxq_u8(c, e));
      d[k] = vmaxq_u8(vmaxq_u8(vabdq_u8(a, vld1q_u8(q)), vabdq_u8(b, vld1q_u8(q + w))), vmaxq_u8(vabdq_u8(c, vld1q_u8(q + 2 * w)), vabdq_u8(e, vld1q_u8(q + 3 * w))));
    }
#define FOLD(op, a) op(op(vget_low_u8(a[0]), vget_high_u8(a[0])), op(vget_low_u8(a[1]), vget_high_u8(a[1])))
    vst1_u8(r->least + x / 4, FOLD(vpmin_u8, lo)); vst1_u8(r->most + x / 4, FOLD(vpmax_u8, hi)); vst1_u8(r->far + x / 4, FOLD(vpmax_u8, d));
#undef FOLD
  }
#endif
  for (; x < w; x += 4) {
    int lo = 255, hi = 0, far = 0;
    for (int j = 0; j < 4; j++) for (int k = 0; k < 4; k++) {
      const int a = now[j * w + x + k], d = a - was[j * w + x + k];
      if (a < lo) lo = a;
      if (a > hi) hi = a;
      if (d > far) far = d;
      if (-d > far) far = -d;
    }
    r->least[x / 4] = (uint8_t)lo; r->most[x / 4] = (uint8_t)hi; r->far[x / 4] = (uint8_t)far;
  }
}
static int of_block(const uint8_t *p, int w) { // (all sixteen of them)
  int s = 0;
  for (int k = 0; k < 4; k++, p += w) s += p[0] + p[1] + p[2] + p[3];
  return s;
}
static void block_mixed(uint8_t *to, const uint8_t *y, const uint8_t *u, const uint8_t *v, int w, const Mix *m) {
  Px p;
#ifdef __ARM_NEON
  const int16x4_t half = vdup_n_s16(128);
  int32x4_t sr = vdupq_n_s32(0), sg = sr, sb = sr;
  for (int k = 0; k < 4; k++, y += w, u += w, v += w) {
#define FOUR(a) vget_low_s16(vreinterpretq_s16_u16(vmovl_u8(vreinterpret_u8_u32(vld1_lane_u32((const uint32_t *)(const void *)(a), vdup_n_u32(0), 0)))))
    const int16x4_t uu = vsub_s16(FOUR(u), half), vv = vsub_s16(FOUR(v), half);
    const int32x4_t l = vmull_n_s16(vsub_s16(FOUR(y), vdup_n_s16((int16_t)m->yo)), (int16_t)m->ky);
#undef FOUR
#define BYTE(a) vreinterpret_s16_u16(vmin_u16(vqrshrun_n_s32(a, 8), vdup_n_u16(255)))
    const int16x4_t r = BYTE(vmlal_n_s16(l, vv, (int16_t)m->rv)), g = BYTE(vmlsl_n_s16(vmlsl_n_s16(l, uu, (int16_t)m->gu), vv, (int16_t)m->gv)), b = BYTE(vmlal_n_s16(l, uu, (int16_t)m->bu));
#undef BYTE
    vst1_s16(p.c[0] + 4 * k, r); vst1_s16(p.c[1] + 4 * k, g); vst1_s16(p.c[2] + 4 * k, b);
    sr = vaddw_s16(sr, r); sg = vaddw_s16(sg, g); sb = vaddw_s16(sb, b);
  }
  const int32x2_t a = vpadd_s32(vget_low_s32(sr), vget_high_s32(sr)), c = vpadd_s32(vget_low_s32(sg), vget_high_s32(sg)), d = vpadd_s32(vget_low_s32(sb), vget_high_s32(sb));
  vst1_s32(p.sum, vpadd_s32(a, c)); p.sum[2] = vget_lane_s32(vpadd_s32(d, d), 0);
#else
  p.sum[0] = p.sum[1] = p.sum[2] = 0;
  for (int k = 0; k < 16; k++) {
    const int i = (k >> 2) * w + (k & 3);
    int c[3];
    to_rgb(m, y[i], u[i] - 128, v[i] - 128, c);
    for (int j = 0; j < 3; j++) { p.c[j][k] = (int16_t)c[j]; p.sum[j] += c[j]; }
  }
#endif
  put_line(to, &p);
}
int lv_look_next(LvLook *l, const uint8_t *y, const uint8_t *u, const uint8_t *v, int hd, int full, int anew) {
  const Mix m = {full ? 256 : 298, full ? 0 : 16, hd ? (full ? 403 : 459) : full ? 359 : 409, hd ? (full ? 48 : 55) : full ? 88 : 100, hd ? (full ? 120 : 136) : full ? 183 : 208, hd ? (full ? 475 : 541) : full ? 454 : 516};
  const int w = l->w, h = l->h, all = anew || l->first;
  int made = 0, bit = 0;
  uint8_t *b = l->b;
  l->first = 0;
  memset(l->bits, 0, (size_t)(w * h / 16 + 7) / 8);
  for (int j = 0; j < h; j += 4) {
    const size_t at = (size_t)j * (size_t)w;
    row_look(&l->ry, y + at, l->y + at, w); row_look(&l->ru, u + at, l->u + at, w); row_look(&l->rv, v + at, l->v + at, w);
    for (int x = 0; x < w; x += 4, b += 8, bit++) {
      const int k = x / 4;
      if (!all && l->ry.far[k] <= LK_LIGHT && l->ru.far[k] <= LK_COLOUR && l->rv.far[k] <= LK_COLOUR) continue;
      const uint8_t *p = y + at + x, *pu = u + at + x, *pv = v + at + x;
      for (int r = 0; r < 4; r++) { const size_t o = at + (size_t)(r * w + x); memcpy(l->y + o, y + o, 4); memcpy(l->u + o, u + o, 4); memcpy(l->v + o, v + o, 4); }
      l->bits[bit >> 3] |= (uint8_t)(1 << (bit & 7));
      made++;
      if (l->ru.most[k] - l->ru.least[k] > 6 || l->rv.most[k] - l->rv.least[k] > 6) { block_mixed(b, p, pu, pv, w, &m); continue; }
      const int lo = l->ry.least[k], hi = l->ry.most[k], range = hi - lo, us = of_block(pu, w) - 128 * 16, vs = of_block(pv, w) - 128 * 16;
      int c[3], d[3];
      if (range <= 4) { // (one colour)
        const int t = of_block(p, w) * m.ky / 16 - m.yo * m.ky + 128;
        c[0] = to8(t + m.rv * vs / 16); c[1] = to8(t - (m.gu * us + m.gv * vs) / 16); c[2] = to8(t + m.bu * us / 16);
        unsigned e = (unsigned)(one5[c[0]][0] << 11 | one6[c[1]][0] << 5 | one5[c[2]][0]), f = (unsigned)(one5[c[0]][1] << 11 | one6[c[1]][1] << 5 | one5[c[2]][1]);
        const int turned = e < f;
        if (turned) { const unsigned g = e; e = f; f = g; }
        put_ends(b, e, f);
        memset(b + 4, turned ? 0xFF : 0xAA, 4); // (two thirds of the first colour, or one)
        continue;
      }
      // (its light from the one end to the other, both a little in)
      const int in = range >> 4, ya = hi - in, yb = lo + in, um = (us + (us > 0 ? 8 : -8)) / 16, vm = (vs + (vs > 0 ? 8 : -8)) / 16;
      to_rgb(&m, ya, um, vm, c); to_rgb(&m, yb, um, vm, d);
      unsigned e = to565(c), f = to565(d);
      if (e == f) { put_ends(b, e, f); memset(b + 4, 0, 4); continue; }
      const int turned = e < f, r = ya - yb, t[3] = {yb + (r + 5) / 6, yb + (r + 1) / 2, yb + (5 * r + 5) / 6};
      if (turned) { const unsigned g = e; e = f; f = g; }
      put_ends(b, e, f);
      put_picks(b + 4, p, w, t, turned);
    }
  }
  return made;
}

void lv_blocks_into(uint8_t *tex, int side, int x, int y, const uint8_t *b, int w, int h) {
  uint32_t ax[256]; // (where in the texture each column's blocks are: every other bit of it is x's)
  const unsigned x0 = (unsigned)x / 4, y0 = (unsigned)y / 4, bw = (unsigned)w / 4, bh = (unsigned)h / 4, bs = (unsigned)side / 4;
  for (unsigned k = 0; k < bw; k++) ax[k] = (uint32_t)lv_block_at(x0 + k, 0, bs, bs) * 8;
  for (unsigned j = 0; j < bh; j++) {
    uint8_t *row = tex + lv_block_at(0, y0 + j, bs, bs) * 8;
    for (unsigned k = 0; k < bw; k++, b += 8) {
#ifdef __ARM_NEON
      vst1_u8(row + ax[k], vld1_u8(b));
#else
      memcpy(row + ax[k], b, 8);
#endif
    }
  }
}
