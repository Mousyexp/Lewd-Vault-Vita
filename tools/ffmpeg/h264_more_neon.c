/*
 * H.264 of ten bits a colour (Hi10P) on a 32-bit ARM: FFmpeg has NEON code for eight bits only, and the Vita's own decoder
 * can't do these at all. Motion, weights, transforms, and the smoothing of the blocks' edges. Each comes to exactly what
 * the C code comes to (FFmpeg's own checkasm: h264qpel, h264chroma, h264dsp). Put in by tools/build-ffmpeg.sh; part of
 * FFmpeg then, under its licence (LGPL 2.1 or later).
 */
#include <arm_neon.h>
#include <string.h>
#include "libavutil/attributes.h"
#include "libavutil/common.h"
#include "libavutil/mem_internal.h"
#include "libavcodec/h264_parse.h"
#include "libavcodec/h264chroma.h"
#include "libavcodec/h264dsp.h"
#include "libavcodec/h264qpel.h"

#define AT(p) ((int16_t *)(void *)(p))
#define FROM(p) ((const int16_t *)(const void *)(p))
static av_always_inline int16x8_t ten(int16x8_t v) { return vminq_s16(vmaxq_s16(v, vdupq_n_s16(0)), vdupq_n_s16(1023)); }
static av_always_inline int16x8_t mean(int16x8_t a, int16x8_t b) { return vreinterpretq_s16_u16(vrhaddq_u16(vreinterpretq_u16_s16(a), vreinterpretq_u16_s16(b))); }
/* (a row's next eight, or the four or the two that are left of it) */
static av_always_inline int16x8_t get(const int16_t *s, const int n)
{
    if (n >= 8) return vld1q_s16(s);
    if (n >= 4) return vcombine_s16(vld1_s16(s), vdup_n_s16(0));
    return vreinterpretq_s16_s32(vld1q_lane_s32((const int32_t *)(const void *)s, vdupq_n_s32(0), 0));
}
static av_always_inline void put(int16_t *d, int16x8_t v, const int n)
{
    if (n >= 8) vst1q_s16(d, v);
    else if (n >= 4) vst1_s16(d, vget_low_s16(v));
    else vst1q_lane_s32((int32_t *)(void *)d, vreinterpretq_s32_s16(v), 0);
}

/* ---- the colours' motion ---- */
static av_always_inline void chroma(uint8_t *to, const uint8_t *from, ptrdiff_t stride, int h, int x, int y, const int w, const int avg)
{
    const uint16_t A = (uint16_t)((8 - x) * (8 - y)), B = (uint16_t)(x * (8 - y)), C = (uint16_t)((8 - x) * y), D = (uint16_t)(x * y);
    const ptrdiff_t by = stride >> 1, step = C ? by : 1;
    int16_t *d = AT(to);
    const int16_t *s = FROM(from);
    for (; h > 0; h--, d += by, s += by) {
        uint16x8_t v = vreinterpretq_u16_s16(get(s, w));
        if (D) {
            v = vmulq_n_u16(v, A);
            v = vmlaq_n_u16(v, vreinterpretq_u16_s16(get(s + 1, w)), B);
            v = vmlaq_n_u16(v, vreinterpretq_u16_s16(get(s + by, w)), C);
            v = vmlaq_n_u16(v, vreinterpretq_u16_s16(get(s + by + 1, w)), D);
            v = vrshrq_n_u16(v, 6);
        } else if (B | C) v = vrshrq_n_u16(vmlaq_n_u16(vmulq_n_u16(v, A), vreinterpretq_u16_s16(get(s + step, w)), (uint16_t)(B + C)), 6);
        if (avg) v = vrhaddq_u16(v, vreinterpretq_u16_s16(get(d, w)));
        put(d, vreinterpretq_s16_u16(v), w);
    }
}
#define CHROMA(w, op, avg) static void op##_chroma##w(uint8_t *d, const uint8_t *s, ptrdiff_t stride, int h, int x, int y) { chroma(d, s, stride, h, x, y, w, avg); }
CHROMA(8, put, 0) CHROMA(4, put, 0) CHROMA(2, put, 0)
CHROMA(8, avg, 1) CHROMA(4, avg, 1) CHROMA(2, avg, 1)

/* ---- the light's: halves by six pictures' points, quarters between those ---- */
/* (six points weighed, 16 bits: -10230 to 42966, so only right to the 65536; from there rounded and by 32) */
static av_always_inline uint16x8_t six(int16x8_t a, int16x8_t b, int16x8_t c, int16x8_t d, int16x8_t e, int16x8_t f)
{
    const uint16x8_t o = vreinterpretq_u16_s16(vaddq_s16(a, f)), m = vreinterpretq_u16_s16(vaddq_s16(b, e)), i = vreinterpretq_u16_s16(vaddq_s16(c, d));
    return vmlsq_n_u16(vmlaq_n_u16(o, i, 20), m, 5);
}
static av_always_inline int16x8_t half(uint16x8_t v)
{
    return ten(vsubq_s16(vreinterpretq_s16_u16(vshrq_n_u16(vaddq_u16(v, vdupq_n_u16(10240 + 16)), 5)), vdupq_n_s16(320)));
}
static av_always_inline uint16x8_t across(const int16_t *s, const int w) /* (s: two before the first) */
{
    const int16x8_t a = vld1q_s16(s), e = w >= 8 ? vld1q_s16(s + 8) : vcombine_s16(vld1_s16(s + 8), vdup_n_s16(0));
    return six(a, vextq_s16(a, e, 1), vextq_s16(a, e, 2), vextq_s16(a, e, 3), vextq_s16(a, e, 4), vextq_s16(a, e, 5));
}
static av_always_inline uint16x8_t down(const int16_t *s, const ptrdiff_t by, const int w)
{
    return six(get(s - 2 * by, w), get(s - by, w), get(s, w), get(s + by, w), get(s + 2 * by, w), get(s + 3 * by, w));
}
static av_always_inline int32x4_t both4(int16x4_t a, int16x4_t b, int16x4_t c, int16x4_t d, int16x4_t e, int16x4_t f) /* (six, in 32 bits) */
{
    const int32x4_t v = vmlal_n_s16(vmlal_n_s16(vaddl_s16(a, f), c, 20), d, 20);
    return vmlsl_n_s16(vmlsl_n_s16(v, b, 5), e, 5);
}
static av_always_inline void qpel(uint8_t *to, const uint8_t *from, ptrdiff_t stride, const int w, const int x, const int y, const int avg)
{
    const ptrdiff_t by = stride >> 1;
    int16_t *d = AT(to);
    const int16_t *s = FROM(from);
    LOCAL_ALIGNED_16(int16_t, t, [21 * 16]);
    if (x == 2 || y == 2)
        if (x && y) /* (across, all of 16 bits, less 16384: down from these) */
            for (int r = 0; r < w + 5; r++)
                for (int c = 0; c < w; c += 8) vst1q_s16(t + r * 16 + c, vreinterpretq_s16_u16(vsubq_u16(across(s + (r - 2) * by + c - 2, w), vdupq_n_u16(16384))));
    for (int r = 0; r < w; r++, d += by, s += by)
        for (int c = 0; c < w; c += 8) {
            int16x8_t v;
            if (!x && !y) v = get(s + c, w);
            else if (!y) { v = half(across(s + c - 2, w)); if (x != 2) v = mean(v, get(s + c + (x == 3), w)); }
            else if (!x) { v = half(down(s + c, by, w)); if (y != 2) v = mean(v, get(s + c + (y == 3 ? by : 0), w)); }
            else if (x != 2 && y != 2) v = mean(half(across(s + c - 2 + (y == 3 ? by : 0), w)), half(down(s + c + (x == 3), by, w)));
            else {
                const int16_t *m = t + r * 16 + c;
                const int16x8_t p0 = vld1q_s16(m), p1 = vld1q_s16(m + 16), p2 = vld1q_s16(m + 32), p3 = vld1q_s16(m + 48), p4 = vld1q_s16(m + 64), p5 = vld1q_s16(m + 80);
                const int32x4_t back = vdupq_n_s32(16384 * 32 + 512);
                const int32x4_t l = vaddq_s32(both4(vget_low_s16(p0), vget_low_s16(p1), vget_low_s16(p2), vget_low_s16(p3), vget_low_s16(p4), vget_low_s16(p5)), back);
                const int32x4_t h = vaddq_s32(both4(vget_high_s16(p0), vget_high_s16(p1), vget_high_s16(p2), vget_high_s16(p3), vget_high_s16(p4), vget_high_s16(p5)), back);
                v = ten(vcombine_s16(vshrn_n_s32(l, 10), vshrn_n_s32(h, 10)));
                if (x != 2) v = mean(v, half(down(s + c + (x == 3), by, w)));
                else if (y != 2) v = mean(v, half(across(s + c - 2 + (y == 3 ? by : 0), w)));
            }
            if (avg) v = mean(v, get(d + c, w));
            put(d + c, v, w);
        }
}
#define QPEL1(w, op, avg, x, y) static void op##_qpel##w##_##x##y(uint8_t *d, const uint8_t *s, ptrdiff_t stride) { qpel(d, s, stride, w, x, y, avg); }
#define QPEL4(w, op, avg, y) QPEL1(w, op, avg, 0, y) QPEL1(w, op, avg, 1, y) QPEL1(w, op, avg, 2, y) QPEL1(w, op, avg, 3, y)
#define QPEL(w, op, avg) QPEL4(w, op, avg, 0) QPEL4(w, op, avg, 1) QPEL4(w, op, avg, 2) QPEL4(w, op, avg, 3)
QPEL(16, put, 0) QPEL(8, put, 0) QPEL(4, put, 0)
QPEL(16, avg, 1) QPEL(8, avg, 1) QPEL(4, avg, 1)

/* ---- the weights ---- */
static av_always_inline void weight(uint8_t *block, ptrdiff_t stride, int height, int log2, int weight, int offset, const int w)
{
    int16_t *b = AT(block);
    const int32x4_t by = vdupq_n_s32(-log2), add = vdupq_n_s32((int)((unsigned)offset << (log2 + 2)) + (log2 ? 1 << (log2 - 1) : 0));
    for (; height > 0; height--, b += stride >> 1)
        for (int x = 0; x < w; x += 8) {
            const int16x8_t v = get(b + x, w);
            put(b + x, ten(vcombine_s16(vqmovn_s32(vshlq_s32(vmlal_n_s16(add, vget_low_s16(v), (int16_t)weight), by)), vqmovn_s32(vshlq_s32(vmlal_n_s16(add, vget_high_s16(v), (int16_t)weight), by)))), w);
        }
}
static av_always_inline void biweight(uint8_t *dst, uint8_t *src, ptrdiff_t stride, int height, int log2, int wd, int ws, int offset, const int w)
{
    int16_t *d = AT(dst);
    const int16_t *s = FROM(src);
    const int32x4_t by = vdupq_n_s32(-(log2 + 1)), add = vdupq_n_s32((int)((unsigned)((int)(((unsigned)offset << 2) + 1) | 1) << log2));
    for (; height > 0; height--, d += stride >> 1, s += stride >> 1)
        for (int x = 0; x < w; x += 8) {
            const int16x8_t a = get(s + x, w), b = get(d + x, w);
            const int32x4_t l = vmlal_n_s16(vmlal_n_s16(add, vget_low_s16(a), (int16_t)ws), vget_low_s16(b), (int16_t)wd), h = vmlal_n_s16(vmlal_n_s16(add, vget_high_s16(a), (int16_t)ws), vget_high_s16(b), (int16_t)wd);
            put(d + x, ten(vcombine_s16(vqmovn_s32(vshlq_s32(l, by)), vqmovn_s32(vshlq_s32(h, by)))), w);
        }
}
#define WEIGHT(w) \
static void weight##w(uint8_t *b, ptrdiff_t stride, int height, int log2, int we, int offset) { weight(b, stride, height, log2, we, offset, w); } \
static void biweight##w(uint8_t *d, uint8_t *s, ptrdiff_t stride, int height, int log2, int wd, int ws, int offset) { biweight(d, s, stride, height, log2, wd, ws, offset, w); }
WEIGHT(16) WEIGHT(8) WEIGHT(4) WEIGHT(2)

/* ---- the transforms (their coefficients are of 32 bits here) ---- */
static av_always_inline void pass4(int32x4_t v[4])
{
    const int32x4_t z0 = vaddq_s32(v[0], v[2]), z1 = vsubq_s32(v[0], v[2]), z2 = vsubq_s32(vshrq_n_s32(v[1], 1), v[3]), z3 = vsraq_n_s32(v[1], v[3], 1);
    v[0] = vaddq_s32(z0, z3); v[1] = vaddq_s32(z1, z2); v[2] = vsubq_s32(z1, z2); v[3] = vsubq_s32(z0, z3);
}
static av_always_inline void turn(int32x4_t v[4])
{
    const int32x4x2_t a = vtrnq_s32(v[0], v[1]), b = vtrnq_s32(v[2], v[3]);
    v[0] = vcombine_s32(vget_low_s32(a.val[0]), vget_low_s32(b.val[0])); v[1] = vcombine_s32(vget_low_s32(a.val[1]), vget_low_s32(b.val[1]));
    v[2] = vcombine_s32(vget_high_s32(a.val[0]), vget_high_s32(b.val[0])); v[3] = vcombine_s32(vget_high_s32(a.val[1]), vget_high_s32(b.val[1]));
}
static av_always_inline void pass8(int32x4_t v[8])
{
    const int32x4_t a0 = vaddq_s32(v[0], v[4]), a2 = vsubq_s32(v[0], v[4]), a4 = vsubq_s32(vshrq_n_s32(v[2], 1), v[6]), a6 = vsraq_n_s32(v[2], v[6], 1);
    const int32x4_t b0 = vaddq_s32(a0, a6), b2 = vaddq_s32(a2, a4), b4 = vsubq_s32(a2, a4), b6 = vsubq_s32(a0, a6);
    const int32x4_t a1 = vsubq_s32(vsubq_s32(v[5], v[3]), vsraq_n_s32(v[7], v[7], 1)), a3 = vsubq_s32(vaddq_s32(v[1], v[7]), vsraq_n_s32(v[3], v[3], 1));
    const int32x4_t a5 = vaddq_s32(vsubq_s32(v[7], v[1]), vsraq_n_s32(v[5], v[5], 1)), a7 = vaddq_s32(vaddq_s32(v[3], v[5]), vsraq_n_s32(v[1], v[1], 1));
    const int32x4_t b1 = vsraq_n_s32(a1, a7, 2), b3 = vsraq_n_s32(a3, a5, 2), b5 = vsubq_s32(vshrq_n_s32(a3, 2), a5), b7 = vsubq_s32(a7, vshrq_n_s32(a1, 2));
    v[0] = vaddq_s32(b0, b7); v[7] = vsubq_s32(b0, b7); v[1] = vaddq_s32(b2, b5); v[6] = vsubq_s32(b2, b5);
    v[2] = vaddq_s32(b4, b3); v[5] = vsubq_s32(b4, b3); v[3] = vaddq_s32(b6, b1); v[4] = vsubq_s32(b6, b1);
}
static av_always_inline int16x4_t by64(int32x4_t v) { return vqmovn_s32(vshrq_n_s32(v, 6)); }
static void idct_add(uint8_t *dst, int16_t *block, int stride)
{
    int32_t *b = (int32_t *)(void *)block;
    int16_t *d = AT(dst);
    const int32x4_t none = vdupq_n_s32(0);
    int32x4_t v[4];
    b[0] += 32;
    for (int k = 0; k < 4; k++) { v[k] = vld1q_s32(b + 4 * k); vst1q_s32(b + 4 * k, none); }
    pass4(v); turn(v); pass4(v);
    for (int k = 0; k < 4; k += 2, d += stride) {
        const int16x8_t r = ten(vqaddq_s16(vcombine_s16(vld1_s16(d), vld1_s16(d + (stride >> 1))), vcombine_s16(by64(v[k]), by64(v[k + 1]))));
        vst1_s16(d, vget_low_s16(r)); vst1_s16(d + (stride >> 1), vget_high_s16(r));
    }
}
static void idct8_add(uint8_t *dst, int16_t *block, int stride)
{
    int32_t *b = (int32_t *)(void *)block;
    int16_t *d = AT(dst);
    const int32x4_t none = vdupq_n_s32(0);
    int32x4_t l[8], r[8], u[8], o[8];
    b[0] += 32;
    for (int k = 0; k < 8; k++) { l[k] = vld1q_s32(b + 8 * k); r[k] = vld1q_s32(b + 8 * k + 4); vst1q_s32(b + 8 * k, none); vst1q_s32(b + 8 * k + 4, none); }
    pass8(l); pass8(r);
    turn(l); turn(l + 4); turn(r); turn(r + 4);
    for (int k = 0; k < 4; k++) { u[k] = l[k]; u[k + 4] = r[k]; o[k] = l[k + 4]; o[k + 4] = r[k + 4]; }
    pass8(u); pass8(o);
    for (int k = 0; k < 8; k++, d += stride >> 1) vst1q_s16(d, ten(vqaddq_s16(vld1q_s16(d), vcombine_s16(by64(u[k]), by64(o[k])))));
}
static av_always_inline void dc_add(uint8_t *dst, int16_t *block, int stride, const int w)
{
    int32_t *b = (int32_t *)(void *)block;
    int16_t *d = AT(dst);
    const int16x8_t dc = vdupq_n_s16(av_clip_int16((b[0] + 32) >> 6));
    b[0] = 0;
    for (int k = 0; k < w; k++, d += stride >> 1) put(d, ten(vqaddq_s16(get(d, w), dc)), w);
}
static void idct_dc_add(uint8_t *dst, int16_t *block, int stride) { dc_add(dst, block, stride, 4); }
static void idct8_dc_add(uint8_t *dst, int16_t *block, int stride) { dc_add(dst, block, stride, 8); }
#define DC(i) (((const int32_t *)(const void *)block)[(i) * 16])
static void idct_add16(uint8_t *dst, const int *at, int16_t *block, int stride, const uint8_t nnzc[5 * 8])
{
    for (int i = 0; i < 16; i++) {
        const int nnz = nnzc[scan8[i]];
        if (nnz == 1 && DC(i)) idct_dc_add(dst + at[i], block + i * 32, stride);
        else if (nnz) idct_add(dst + at[i], block + i * 32, stride);
    }
}
static void idct_add16intra(uint8_t *dst, const int *at, int16_t *block, int stride, const uint8_t nnzc[5 * 8])
{
    for (int i = 0; i < 16; i++)
        if (nnzc[scan8[i]]) idct_add(dst + at[i], block + i * 32, stride);
        else if (DC(i)) idct_dc_add(dst + at[i], block + i * 32, stride);
}
static void idct8_add4(uint8_t *dst, const int *at, int16_t *block, int stride, const uint8_t nnzc[5 * 8])
{
    for (int i = 0; i < 16; i += 4) {
        const int nnz = nnzc[scan8[i]];
        if (nnz == 1 && DC(i)) idct8_dc_add(dst + at[i], block + i * 32, stride);
        else if (nnz) idct8_add(dst + at[i], block + i * 32, stride);
    }
}
static void idct_add8(uint8_t **dest, const int *at, int16_t *block, int stride, const uint8_t nnzc[15 * 8])
{
    for (int j = 1; j < 3; j++)
        for (int i = j * 16; i < j * 16 + 4; i++)
            if (nnzc[scan8[i]]) idct_add(dest[j - 1] + at[i], block + i * 32, stride);
            else if (DC(i)) idct_dc_add(dest[j - 1] + at[i], block + i * 32, stride);
}

/* ---- the blocks' edges: eight lines at a time, p3 to q3 across them ---- */
static av_always_inline uint16x8_t under(int16x8_t a, int16x8_t b, int most) { return vcltq_s16(vabdq_s16(a, b), vdupq_n_s16((int16_t)most)); }
static av_always_inline int16x8_t within(int16x8_t v, int16x8_t by) { return vmaxq_s16(vminq_s16(v, by), vnegq_s16(by)); }
static av_always_inline uint16x8_t there(const int16x8_t v[8], int alpha, int beta) { return vandq_u16(under(v[3], v[4], alpha), vandq_u16(under(v[2], v[3], beta), under(v[5], v[4], beta))); }
static av_always_inline int some(uint16x8_t m) { const uint32x2_t o = vreinterpret_u32_u16(vorr_u16(vget_low_u16(m), vget_high_u16(m))); return (vget_lane_u32(o, 0) | vget_lane_u32(o, 1)) != 0; }
static av_always_inline int16x8_t step(const int16x8_t v[8], int16x8_t tc) /* (((q0 - p0) * 4 + p1 - q1 + 4) >> 3, within tc) */
{
    return within(vrshrq_n_s16(vaddq_s16(vshlq_n_s16(vsubq_s16(v[4], v[3]), 2), vsubq_s16(v[2], v[5])), 3), tc);
}
static av_always_inline int edge(int16x8_t v[8], int alpha, int beta, int16x8_t tc0) /* (0: nothing to do) */
{
    const uint16x8_t on = vandq_u16(there(v, alpha, beta), vcgeq_s16(tc0, vdupq_n_s16(0)));
    if (!some(on)) return 0;
    const uint16x8_t p = vandq_u16(on, under(v[1], v[3], beta)), q = vandq_u16(on, under(v[6], v[4], beta));
    const int16x8_t m = vrhaddq_s16(v[3], v[4]), d = step(v, vsubq_s16(vsubq_s16(tc0, vreinterpretq_s16_u16(p)), vreinterpretq_s16_u16(q)));
    const int16x8_t p1 = vaddq_s16(v[2], within(vsubq_s16(vhaddq_s16(v[1], m), v[2]), tc0)), q1 = vaddq_s16(v[5], within(vsubq_s16(vhaddq_s16(v[6], m), v[5]), tc0));
    v[2] = vbslq_s16(p, p1, v[2]); v[5] = vbslq_s16(q, q1, v[5]);
    v[3] = vbslq_s16(on, ten(vaddq_s16(v[3], d)), v[3]); v[4] = vbslq_s16(on, ten(vsubq_s16(v[4], d)), v[4]);
    return 1;
}
static av_always_inline int edge_intra(int16x8_t v[8], int alpha, int beta)
{
    const uint16x8_t on = there(v, alpha, beta), strong = vandq_u16(on, under(v[3], v[4], (alpha >> 2) + 2));
    if (!some(on)) return 0;
    const uint16x8_t p = vandq_u16(strong, under(v[1], v[3], beta)), q = vandq_u16(strong, under(v[6], v[4], beta));
    const int16x8_t p3 = v[0], p2 = v[1], p1 = v[2], p0 = v[3], q0 = v[4], q1 = v[5], q2 = v[6], q3 = v[7], m = vaddq_s16(p0, q0);
    const int16x8_t a = vaddq_s16(vaddq_s16(p2, p1), m), b = vaddq_s16(vaddq_s16(q2, q1), m); /* p2 + p1 + p0 + q0, q2 + q1 + q0 + p0 */
    const int16x8_t wp = vrshrq_n_s16(vaddq_s16(vaddq_s16(vaddq_s16(p1, p1), p0), q1), 2), wq = vrshrq_n_s16(vaddq_s16(vaddq_s16(vaddq_s16(q1, q1), q0), p1), 2);
    v[3] = vbslq_s16(p, vrshrq_n_s16(vaddq_s16(a, vaddq_s16(vaddq_s16(p1, m), q1)), 3), vbslq_s16(on, wp, p0));
    v[2] = vbslq_s16(p, vrshrq_n_s16(a, 2), p1);
    v[1] = vbslq_s16(p, vrshrq_n_s16(vaddq_s16(a, vshlq_n_s16(vaddq_s16(p3, p2), 1)), 3), p2);
    v[4] = vbslq_s16(q, vrshrq_n_s16(vaddq_s16(b, vaddq_s16(vaddq_s16(q1, m), p1)), 3), vbslq_s16(on, wq, q0));
    v[5] = vbslq_s16(q, vrshrq_n_s16(b, 2), q1);
    v[6] = vbslq_s16(q, vrshrq_n_s16(vaddq_s16(b, vshlq_n_s16(vaddq_s16(q3, q2), 1)), 3), q2);
    return 1;
}
static av_always_inline void turn8(int16x8_t v[8])
{
    const int16x8x2_t a = vtrnq_s16(v[0], v[1]), b = vtrnq_s16(v[2], v[3]), c = vtrnq_s16(v[4], v[5]), d = vtrnq_s16(v[6], v[7]);
    const int32x4x2_t e = vtrnq_s32(vreinterpretq_s32_s16(a.val[0]), vreinterpretq_s32_s16(b.val[0])), f = vtrnq_s32(vreinterpretq_s32_s16(a.val[1]), vreinterpretq_s32_s16(b.val[1]));
    const int32x4x2_t g = vtrnq_s32(vreinterpretq_s32_s16(c.val[0]), vreinterpretq_s32_s16(d.val[0])), h = vtrnq_s32(vreinterpretq_s32_s16(c.val[1]), vreinterpretq_s32_s16(d.val[1]));
#define LO(x, y) vreinterpretq_s16_s32(vcombine_s32(vget_low_s32(x), vget_low_s32(y)))
#define HI(x, y) vreinterpretq_s16_s32(vcombine_s32(vget_high_s32(x), vget_high_s32(y)))
    v[0] = LO(e.val[0], g.val[0]); v[1] = LO(f.val[0], h.val[0]); v[2] = LO(e.val[1], g.val[1]); v[3] = LO(f.val[1], h.val[1]);
    v[4] = HI(e.val[0], g.val[0]); v[5] = HI(f.val[0], h.val[0]); v[6] = HI(e.val[1], g.val[1]); v[7] = HI(f.val[1], h.val[1]);
}
static av_always_inline int16x8_t tc_of(int a, int b) { return vcombine_s16(vdup_n_s16((int16_t)(a * 4)), vdup_n_s16((int16_t)(b * 4))); }
static void v_luma(uint8_t *pix, ptrdiff_t stride, int alpha, int beta, int8_t *tc0)
{
    const ptrdiff_t by = stride >> 1;
    for (int j = 0; j < 2; j++) {
        int16_t *p = AT(pix) + 8 * j;
        int16x8_t v[8];
        if ((tc0[2 * j] & tc0[2 * j + 1]) < 0) continue;
        for (int k = 1; k < 7; k++) v[k] = vld1q_s16(p + (k - 4) * by);
        if (edge(v, alpha << 2, beta << 2, tc_of(tc0[2 * j], tc0[2 * j + 1]))) for (int k = 2; k < 6; k++) vst1q_s16(p + (k - 4) * by, v[k]);
    }
}
static void h_luma(uint8_t *pix, ptrdiff_t stride, int alpha, int beta, int8_t *tc0)
{
    const ptrdiff_t by = stride >> 1;
    for (int j = 0; j < 2; j++) {
        int16_t *p = AT(pix) + 8 * j * by - 4;
        int16x8_t v[8];
        if ((tc0[2 * j] & tc0[2 * j + 1]) < 0) continue;
        for (int k = 0; k < 8; k++) v[k] = vld1q_s16(p + k * by);
        turn8(v);
        if (!edge(v, alpha << 2, beta << 2, tc_of(tc0[2 * j], tc0[2 * j + 1]))) continue;
        turn8(v);
        for (int k = 0; k < 8; k++) vst1q_s16(p + k * by, v[k]);
    }
}
static void v_luma_intra(uint8_t *pix, ptrdiff_t stride, int alpha, int beta)
{
    const ptrdiff_t by = stride >> 1;
    for (int j = 0; j < 2; j++) {
        int16_t *p = AT(pix) + 8 * j;
        int16x8_t v[8];
        for (int k = 0; k < 8; k++) v[k] = vld1q_s16(p + (k - 4) * by);
        if (edge_intra(v, alpha << 2, beta << 2)) for (int k = 1; k < 7; k++) vst1q_s16(p + (k - 4) * by, v[k]);
    }
}
static void h_luma_intra(uint8_t *pix, ptrdiff_t stride, int alpha, int beta)
{
    const ptrdiff_t by = stride >> 1;
    for (int j = 0; j < 2; j++) {
        int16_t *p = AT(pix) + 8 * j * by - 4;
        int16x8_t v[8];
        for (int k = 0; k < 8; k++) v[k] = vld1q_s16(p + k * by);
        turn8(v);
        if (!edge_intra(v, alpha << 2, beta << 2)) continue;
        turn8(v);
        for (int k = 0; k < 8; k++) vst1q_s16(p + k * by, v[k]);
    }
}
/* (the colours': two lines to each of its four; only the two nearest the edge change. tc0: NULL, those of a key picture) */
static av_always_inline void colour(int16x8_t v[8], int alpha, int beta, const int8_t *tc0)
{
    uint16x8_t on = there(v, alpha, beta);
    if (tc0) {
        const int8x8_t t = vreinterpret_s8_s32(vld1_dup_s32((const int32_t *)(const void *)tc0));
        const int16x8_t tc = vaddq_s16(vshlq_n_s16(vsubq_s16(vmovl_s8(vzip_s8(t, t).val[0]), vdupq_n_s16(1)), 2), vdupq_n_s16(1)), d = step(v, tc);
        on = vandq_u16(on, vcgtq_s16(tc, vdupq_n_s16(0)));
        v[3] = vbslq_s16(on, ten(vaddq_s16(v[3], d)), v[3]); v[4] = vbslq_s16(on, ten(vsubq_s16(v[4], d)), v[4]);
    } else {
        const int16x8_t p1 = v[2], p0 = v[3], q0 = v[4], q1 = v[5];
        v[3] = vbslq_s16(on, vrshrq_n_s16(vaddq_s16(vaddq_s16(vaddq_s16(p1, p1), p0), q1), 2), p0);
        v[4] = vbslq_s16(on, vrshrq_n_s16(vaddq_s16(vaddq_s16(vaddq_s16(q1, q1), q0), p1), 2), q0);
    }
}
static av_always_inline void v_colour(uint8_t *pix, ptrdiff_t stride, int alpha, int beta, const int8_t *tc0)
{
    int16_t *p = AT(pix);
    const ptrdiff_t by = stride >> 1;
    int16x8_t v[8];
    for (int k = 2; k < 6; k++) v[k] = vld1q_s16(p + (k - 4) * by);
    colour(v, alpha << 2, beta << 2, tc0);
    vst1q_s16(p - by, v[3]); vst1q_s16(p, v[4]);
}
static av_always_inline void h_colour(uint8_t *pix, ptrdiff_t stride, int alpha, int beta, const int8_t *tc0)
{
    int16_t *p = AT(pix) - 2;
    const ptrdiff_t by = stride >> 1;
    int16x8_t v[8], r[4];
    for (int k = 0; k < 4; k++) r[k] = vcombine_s16(vld1_s16(p + k * by), vld1_s16(p + (k + 4) * by));
    const int16x8x2_t a = vtrnq_s16(r[0], r[1]), b = vtrnq_s16(r[2], r[3]);
    const int32x4x2_t e = vtrnq_s32(vreinterpretq_s32_s16(a.val[0]), vreinterpretq_s32_s16(b.val[0])), f = vtrnq_s32(vreinterpretq_s32_s16(a.val[1]), vreinterpretq_s32_s16(b.val[1]));
    v[2] = vreinterpretq_s16_s32(e.val[0]); v[3] = vreinterpretq_s16_s32(f.val[0]); v[4] = vreinterpretq_s16_s32(e.val[1]); v[5] = vreinterpretq_s16_s32(f.val[1]);
    colour(v, alpha << 2, beta << 2, tc0);
    const int16x8x2_t z = vzipq_s16(v[3], v[4]); /* (p0 and q0 of each line, next to each other) */
    const int32x4_t l = vreinterpretq_s32_s16(z.val[0]), h = vreinterpretq_s32_s16(z.val[1]);
#define LINE(k, from, n) vst1q_lane_s32((int32_t *)(void *)(p + 1 + (k) * by), from, n)
    LINE(0, l, 0); LINE(1, l, 1); LINE(2, l, 2); LINE(3, l, 3); LINE(4, h, 0); LINE(5, h, 1); LINE(6, h, 2); LINE(7, h, 3);
}
static void v_chroma(uint8_t *pix, ptrdiff_t stride, int alpha, int beta, int8_t *tc0) { v_colour(pix, stride, alpha, beta, tc0); }
static void h_chroma(uint8_t *pix, ptrdiff_t stride, int alpha, int beta, int8_t *tc0) { h_colour(pix, stride, alpha, beta, tc0); }
static void v_chroma_intra(uint8_t *pix, ptrdiff_t stride, int alpha, int beta) { v_colour(pix, stride, alpha, beta, NULL); }
static void h_chroma_intra(uint8_t *pix, ptrdiff_t stride, int alpha, int beta) { h_colour(pix, stride, alpha, beta, NULL); }

void ff_h264dsp_init_more_neon(H264DSPContext *c, int bit_depth, int chroma_format_idc);
void ff_h264chroma_init_more_neon(H264ChromaContext *c, int bit_depth);
void ff_h264qpel_init_more_neon(H264QpelContext *c, int bit_depth);
av_cold void ff_h264dsp_init_more_neon(H264DSPContext *c, int bit_depth, int chroma_format_idc)
{
    if (bit_depth != 10) return;
    c->weight_pixels_tab[0] = weight16; c->weight_pixels_tab[1] = weight8; c->weight_pixels_tab[2] = weight4; c->weight_pixels_tab[3] = weight2;
    c->biweight_pixels_tab[0] = biweight16; c->biweight_pixels_tab[1] = biweight8; c->biweight_pixels_tab[2] = biweight4; c->biweight_pixels_tab[3] = biweight2;
    c->idct_add = idct_add; c->idct_dc_add = idct_dc_add; c->idct8_add = idct8_add; c->idct8_dc_add = idct8_dc_add;
    c->idct_add16 = idct_add16; c->idct_add16intra = idct_add16intra; c->idct8_add4 = idct8_add4;
    c->v_loop_filter_luma = v_luma; c->h_loop_filter_luma = h_luma;
    c->v_loop_filter_luma_intra = v_luma_intra; c->h_loop_filter_luma_intra = h_luma_intra;
    c->v_loop_filter_chroma = v_chroma; c->v_loop_filter_chroma_intra = v_chroma_intra;
    if (chroma_format_idc <= 1) { c->idct_add8 = idct_add8; c->h_loop_filter_chroma = h_chroma; c->h_loop_filter_chroma_intra = h_chroma_intra; }
}
av_cold void ff_h264chroma_init_more_neon(H264ChromaContext *c, int bit_depth)
{
    if (bit_depth != 10) return;
    c->put_h264_chroma_pixels_tab[0] = put_chroma8; c->put_h264_chroma_pixels_tab[1] = put_chroma4; c->put_h264_chroma_pixels_tab[2] = put_chroma2;
    c->avg_h264_chroma_pixels_tab[0] = avg_chroma8; c->avg_h264_chroma_pixels_tab[1] = avg_chroma4; c->avg_h264_chroma_pixels_tab[2] = avg_chroma2;
}
av_cold void ff_h264qpel_init_more_neon(H264QpelContext *c, int bit_depth)
{
    if (bit_depth != 10) return;
#define TAB1(op, k, w, x, y) c->op##_h264_qpel_pixels_tab[k][x + 4 * y] = op##_qpel##w##_##x##y
#define TAB4(op, k, w, y) TAB1(op, k, w, 0, y); TAB1(op, k, w, 1, y); TAB1(op, k, w, 2, y); TAB1(op, k, w, 3, y)
#define TAB(op, k, w) TAB4(op, k, w, 0); TAB4(op, k, w, 1); TAB4(op, k, w, 2); TAB4(op, k, w, 3)
    TAB(put, 0, 16); TAB(put, 1, 8); TAB(put, 2, 4);
    TAB(avg, 0, 16); TAB(avg, 1, 8); TAB(avg, 2, 4);
}
