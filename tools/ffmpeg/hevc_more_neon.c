/*
 * HEVC on a 32-bit ARM: what FFmpeg has no NEON code for there. Of eight bits: the colours' motion (all of it), blocks taken
 * whole into the mean of two, and everything weighted (x265's P pictures are, all of them). Of ten bits: all motion, the
 * smoothing of the blocks' edges and the sample adaptive offsets. Each comes to exactly what the C code comes to
 * (FFmpeg's own checkasm: hevc_pel, hevc_deblock, hevc_sao). Put in by tools/build-ffmpeg.sh; part of FFmpeg then, under
 * its licence (LGPL 2.1 or later).
 */
#include <arm_neon.h>
#include <string.h>
#include "libavutil/attributes.h"
#include "libavutil/common.h"
#include "libavutil/mem_internal.h"
#include "libavcodec/hevc/dsp.h"
#include "libavcodec/hevc/hevc.h"
#include "hevcdsp_arm.h"

#define TMP (MAX_PB_SIZE) /* from one row of the 14-bit values between to the next */
#define PUT_ARGS int16_t *dst, const uint8_t *src, ptrdiff_t stride, int height, intptr_t mx, intptr_t my, int width

/* ---- the filters: into 14-bit values, TMP apart ---- */
static av_always_inline int16x8_t less(int32x4_t l, int32x4_t h, const int by)
{
    return by == 2 ? vcombine_s16(vshrn_n_s32(l, 2), vshrn_n_s32(h, 2)) : vcombine_s16(vshrn_n_s32(l, 6), vshrn_n_s32(h, 6));
}
static av_always_inline int16x8_t four(int16x8_t a, int16x8_t b, int16x8_t c, int16x8_t d, int16x4_t k, const int by)
{
    int32x4_t l = vmull_lane_s16(vget_low_s16(a), k, 0), h = vmull_lane_s16(vget_high_s16(a), k, 0);
    l = vmlal_lane_s16(l, vget_low_s16(b), k, 1); h = vmlal_lane_s16(h, vget_high_s16(b), k, 1);
    l = vmlal_lane_s16(l, vget_low_s16(c), k, 2); h = vmlal_lane_s16(h, vget_high_s16(c), k, 2);
    l = vmlal_lane_s16(l, vget_low_s16(d), k, 3); h = vmlal_lane_s16(h, vget_high_s16(d), k, 3);
    return less(l, h, by);
}
static av_always_inline int16x8_t eight(const int16x8_t v[8], int16x4_t k, int16x4_t m, const int by)
{
    int32x4_t l = vmull_lane_s16(vget_low_s16(v[0]), k, 0), h = vmull_lane_s16(vget_high_s16(v[0]), k, 0);
    l = vmlal_lane_s16(l, vget_low_s16(v[1]), k, 1); h = vmlal_lane_s16(h, vget_high_s16(v[1]), k, 1);
    l = vmlal_lane_s16(l, vget_low_s16(v[2]), k, 2); h = vmlal_lane_s16(h, vget_high_s16(v[2]), k, 2);
    l = vmlal_lane_s16(l, vget_low_s16(v[3]), k, 3); h = vmlal_lane_s16(h, vget_high_s16(v[3]), k, 3);
    l = vmlal_lane_s16(l, vget_low_s16(v[4]), m, 0); h = vmlal_lane_s16(h, vget_high_s16(v[4]), m, 0);
    l = vmlal_lane_s16(l, vget_low_s16(v[5]), m, 1); h = vmlal_lane_s16(h, vget_high_s16(v[5]), m, 1);
    l = vmlal_lane_s16(l, vget_low_s16(v[6]), m, 2); h = vmlal_lane_s16(h, vget_high_s16(v[6]), m, 2);
    l = vmlal_lane_s16(l, vget_low_s16(v[7]), m, 3); h = vmlal_lane_s16(h, vget_high_s16(v[7]), m, 3);
    return less(l, h, by);
}
/* (its outer two take away, its inner two add: always so, in all seven of them) */
static av_always_inline int16x8_t four8(uint8x8_t a, uint8x8_t b, uint8x8_t c, uint8x8_t d, const uint8x8_t *k)
{
    uint16x8_t t = vmull_u8(b, k[1]);
    t = vmlal_u8(t, c, k[2]); t = vmlsl_u8(t, a, k[0]); t = vmlsl_u8(t, d, k[3]);
    return vreinterpretq_s16_u16(t);
}
#define PUT8(at, v) do { if (width - (at) >= 8) vst1q_s16(dst + (at), v); else { int16x4_t h_ = vget_low_s16(v); int n_ = width - (at), o_ = at; if (n_ >= 4) { vst1_s16(dst + o_, h_); h_ = vget_high_s16(v); o_ += 4; n_ -= 4; } if (n_ >= 2) vst1_lane_s32((int32_t *)(void *)(dst + o_), vreinterpret_s32_s16(h_), 0); } } while (0)
#define FOUR8 const int8_t *f = ff_hevc_epel_filters[0]; uint8x8_t k[4]
#define FOUR8_AT(m) do { for (int q = 0; q < 4; q++) k[q] = vdup_n_u8((uint8_t)FFABS(f[(m) * 4 + q])); } while (0)

static av_always_inline void epel_h_8(int16_t *dst, const uint8_t *src, ptrdiff_t stride, int height, intptr_t mx, int width)
{
    FOUR8;
    FOUR8_AT(mx);
    for (; height > 0; height--, dst += TMP, src += stride)
        for (int x = 0; x < width; x += 8) {
            const uint8x16_t s = vld1q_u8(src + x - 1);
            const int16x8_t v = four8(vget_low_u8(s), vget_low_u8(vextq_u8(s, s, 1)), vget_low_u8(vextq_u8(s, s, 2)), vget_low_u8(vextq_u8(s, s, 3)), k);
            PUT8(x, v);
        }
}
static void put_epel_h_8(PUT_ARGS) { epel_h_8(dst, src, stride, height, mx, width); }
static void put_epel_v_8(PUT_ARGS)
{
    FOUR8;
    FOUR8_AT(my);
    for (; height > 0; height--, dst += TMP, src += stride)
        for (int x = 0; x < width; x += 8) {
            const int16x8_t v = four8(vld1_u8(src + x - stride), vld1_u8(src + x), vld1_u8(src + x + stride), vld1_u8(src + x + 2 * stride), k);
            PUT8(x, v);
        }
}
/* (down through 14-bit values, `by` 6: rows of them TMP apart) */
static av_always_inline void down4(int16_t *dst, const int16_t *t, const ptrdiff_t row, int height, intptr_t my, int width, const int by)
{
    const int16x4_t k = vget_low_s16(vmovl_s8(vreinterpret_s8_s32(vld1_dup_s32((const int32_t *)(const void *)ff_hevc_epel_filters[my]))));
    for (; height > 0; height--, dst += TMP, t += row)
        for (int x = 0; x < width; x += 8) {
            const int16x8_t v = four(vld1q_s16(t + x - row), vld1q_s16(t + x), vld1q_s16(t + x + row), vld1q_s16(t + x + 2 * row), k, by);
            PUT8(x, v);
        }
}
static av_always_inline void down8(int16_t *dst, const int16_t *t, const ptrdiff_t row, int height, intptr_t my, int width, const int by)
{
    const int16x8_t c = vmovl_s8(vld1_s8(ff_hevc_qpel_filters[my]));
    const int16x4_t k = vget_low_s16(c), m = vget_high_s16(c);
    for (int x = 0; x < width; x += 8) { /* (a strip at a time: each row is read once) */
        const int16_t *s = t + x - 3 * row;
        int16_t *d = dst + x;
        int16x8_t v[8];
        for (int q = 0; q < 7; q++, s += row) v[q] = vld1q_s16(s);
        for (int y = 0; y < height; y++, s += row, d += TMP) {
            int16x8_t r;
            v[7] = vld1q_s16(s);
            r = eight(v, k, m, by);
            if (width - x >= 8) vst1q_s16(d, r);
            else {
                int16x4_t e = vget_low_s16(r);
                int16_t *o = d;
                int n = width - x;
                if (n >= 4) { vst1_s16(o, e); e = vget_high_s16(r); o += 4; n -= 4; }
                if (n >= 2) vst1_lane_s32((int32_t *)(void *)o, vreinterpret_s32_s16(e), 0);
            }
            v[0] = v[1]; v[1] = v[2]; v[2] = v[3]; v[3] = v[4]; v[4] = v[5]; v[5] = v[6]; v[6] = v[7];
        }
    }
}
static void put_epel_hv_8(PUT_ARGS)
{
    LOCAL_ALIGNED_16(int16_t, t, [(MAX_PB_SIZE + 3) * TMP]);
    epel_h_8(t, src - stride, stride, height + 3, mx, width);
    down4(dst, t + TMP, TMP, height, my, width, 6);
}
/* ---- ten bits ---- */
static av_always_inline void epel_h_10(int16_t *dst, const uint8_t *src, ptrdiff_t stride, int height, intptr_t mx, int width)
{
    const int16x4_t k = vget_low_s16(vmovl_s8(vreinterpret_s8_s32(vld1_dup_s32((const int32_t *)(const void *)ff_hevc_epel_filters[mx]))));
    for (; height > 0; height--, dst += TMP, src += stride) {
        const int16_t *s = (const int16_t *)(const void *)src;
        for (int x = 0; x < width; x += 8) {
            const int16x8_t a = vld1q_s16(s + x - 1), e = vcombine_s16(vld1_s16(s + x + 7), vdup_n_s16(0));
            const int16x8_t v = four(a, vextq_s16(a, e, 1), vextq_s16(a, e, 2), vextq_s16(a, e, 3), k, 2);
            PUT8(x, v);
        }
    }
}
static void put_epel_h_10(PUT_ARGS) { epel_h_10(dst, src, stride, height, mx, width); }
static void put_epel_v_10(PUT_ARGS) { down4(dst, (const int16_t *)(const void *)src, stride >> 1, height, my, width, 2); }
static void put_epel_hv_10(PUT_ARGS)
{
    LOCAL_ALIGNED_16(int16_t, t, [(MAX_PB_SIZE + 3) * TMP]);
    epel_h_10(t, src - stride, stride, height + 3, mx, width);
    down4(dst, t + TMP, TMP, height, my, width, 6);
}
static av_always_inline void qpel_h_10(int16_t *dst, const uint8_t *src, ptrdiff_t stride, int height, intptr_t mx, int width)
{
    const int16x8_t c = vmovl_s8(vld1_s8(ff_hevc_qpel_filters[mx]));
    const int16x4_t k = vget_low_s16(c), m = vget_high_s16(c);
    for (; height > 0; height--, dst += TMP, src += stride) {
        const int16_t *s = (const int16_t *)(const void *)src - 3;
        int16x8_t a = vld1q_s16(s);
        for (int x = 0; x < width; x += 8) {
            const int16x8_t e = vld1q_s16(s + x + 8);
            const int16x8_t v[8] = {a, vextq_s16(a, e, 1), vextq_s16(a, e, 2), vextq_s16(a, e, 3), vextq_s16(a, e, 4), vextq_s16(a, e, 5), vextq_s16(a, e, 6), vextq_s16(a, e, 7)};
            const int16x8_t r = eight(v, k, m, 2);
            PUT8(x, r);
            a = e;
        }
    }
}
static void put_qpel_h_10(PUT_ARGS) { qpel_h_10(dst, src, stride, height, mx, width); }
static void put_qpel_v_10(PUT_ARGS) { down8(dst, (const int16_t *)(const void *)src, stride >> 1, height, my, width, 2); }
static void put_qpel_hv_10(PUT_ARGS)
{
    LOCAL_ALIGNED_16(int16_t, t, [(MAX_PB_SIZE + 7) * TMP]);
    qpel_h_10(t, src - 3 * stride, stride, height + 7, mx, width);
    down8(dst, t + 3 * TMP, TMP, height, my, width, 6);
}
/* ---- blocks as they are ---- */
static void put_pel_8(PUT_ARGS)
{
    for (; height > 0; height--, dst += TMP, src += stride)
        for (int x = 0; x < width; x += 8) { const int16x8_t v = vreinterpretq_s16_u16(vshll_n_u8(vld1_u8(src + x), 6)); PUT8(x, v); }
}
static void put_pel_10(PUT_ARGS)
{
    for (; height > 0; height--, dst += TMP, src += stride)
        for (int x = 0; x < width; x += 8) { const int16x8_t v = vshlq_n_s16(vld1q_s16((const int16_t *)(const void *)src + x), 4); PUT8(x, v); }
}
#define PUT_8(x_, v_) do { const uint8x8_t v = v_; const int n = width - (x_); if (n >= 8) vst1_u8(dst + (x_), v); else { uint8x8_t h = v; int o = x_, l = n; if (l >= 4) { vst1_lane_u32((uint32_t *)(void *)(dst + o), vreinterpret_u32_u8(h), 0); h = vext_u8(h, h, 4); o += 4; l -= 4; } if (l >= 2) vst1_lane_u16((uint16_t *)(void *)(dst + o), vreinterpret_u16_u8(h), 0); } } while (0)
#define PUT_10(x_, v_) do { const int16x8_t v = v_; const int n = width - (x_); int16_t *to = (int16_t *)(void *)dst + (x_); if (n >= 8) vst1q_s16(to, v); else { int16x4_t h = vget_low_s16(v); int l = n; if (l >= 4) { vst1_s16(to, h); h = vget_high_s16(v); to += 4; l -= 4; } if (l >= 2) vst1_lane_s32((int32_t *)(void *)to, vreinterpret_s32_s16(h), 0); } } while (0)
#define UNI_ARGS uint8_t *dst, ptrdiff_t dststride, const uint8_t *src, ptrdiff_t stride, int height, intptr_t mx, intptr_t my, int width
static void uni_pel_8(UNI_ARGS)
{
    for (; height > 0; height--, dst += dststride, src += stride) {
        int x = 0;
        for (; x + 16 <= width; x += 16) vst1q_u8(dst + x, vld1q_u8(src + x));
        for (; x < width; x += 8) PUT_8(x, vld1_u8(src + x));
    }
}
static void uni_pel_10(UNI_ARGS)
{
    for (; height > 0; height--, dst += dststride, src += stride)
        for (int x = 0; x < width; x += 8) PUT_10(x, vld1q_s16((const int16_t *)(const void *)src + x));
}
/* ---- from those 14-bit values to a picture's ---- */
static av_always_inline int16x8_t ten(int16x8_t v) { return vminq_s16(vmaxq_s16(v, vdupq_n_s16(0)), vdupq_n_s16(1023)); }
#define OUT_8(v14) PUT_8(x, vqrshrun_n_s16(v14, 6))
#define OUT_10(v14) PUT_10(x, ten(vrshrq_n_s16(v14, 4)))
#define OUT2_8(a, b) PUT_8(x, vqrshrun_n_s16(vqaddq_s16(a, b), 7))
#define OUT2_10(a, b) PUT_10(x, ten(vrshrq_n_s16(vqaddq_s16(a, b), 5)))
#define FIN_8(v) PUT_8(x, vqmovun_s16(v))
#define FIN_10(v) PUT_10(x, ten(v))
#define OUTS(bits)                                                                                                          \
static av_always_inline void out_uni_##bits(uint8_t *dst, ptrdiff_t dststride, const int16_t *t, int height, int width)      \
{                                                                                                                           \
    for (; height > 0; height--, dst += dststride, t += TMP)                                                                \
        for (int x = 0; x < width; x += 8) OUT_##bits(vld1q_s16(t + x));                                                     \
}                                                                                                                           \
static av_always_inline void out_bi_##bits(uint8_t *dst, ptrdiff_t dststride, const int16_t *t, const int16_t *o, int height, int width) \
{                                                                                                                           \
    for (; height > 0; height--, dst += dststride, t += TMP, o += TMP)                                                       \
        for (int x = 0; x < width; x += 8) OUT2_##bits(vld1q_s16(t + x), vld1q_s16(o + x));                                  \
}                                                                                                                           \
static av_always_inline void out_uni_w_##bits(uint8_t *dst, ptrdiff_t dststride, const int16_t *t, int height, int width, int denom, int wx, int ox) \
{                                                                                                                           \
    const int32x4_t by = vdupq_n_s32(-(denom + 14 - bits)), add = vdupq_n_s32(ox * (1 << (bits - 8)));                       \
    const int16x4_t w = vdup_n_s16((int16_t)wx);                                                                            \
    if (wx == 1 << denom && !ox) { out_uni_##bits(dst, dststride, t, height, width); return; }                               \
    for (; height > 0; height--, dst += dststride, t += TMP)                                                                \
        for (int x = 0; x < width; x += 8) {                                                                                \
            const int16x8_t a = vld1q_s16(t + x);                                                                           \
            const int32x4_t l = vaddq_s32(vrshlq_s32(vmull_s16(vget_low_s16(a), w), by), add), h = vaddq_s32(vrshlq_s32(vmull_s16(vget_high_s16(a), w), by), add); \
            FIN_##bits(vcombine_s16(vqmovn_s32(l), vqmovn_s32(h)));                                                          \
        }                                                                                                                   \
}                                                                                                                           \
static av_always_inline void out_bi_w_##bits(uint8_t *dst, ptrdiff_t dststride, const int16_t *t, const int16_t *o, int height, int width, int denom, int wx0, int wx1, int ox0, int ox1) \
{                                                                                                                           \
    const int log2Wd = denom + 14 - bits;                                                                                   \
    const int32x4_t by = vdupq_n_s32(-(log2Wd + 1)), add = vdupq_n_s32((int)((unsigned)(ox0 * (1 << (bits - 8)) + ox1 * (1 << (bits - 8)) + 1) << log2Wd)); \
    const int16x4_t w0 = vdup_n_s16((int16_t)wx0), w1 = vdup_n_s16((int16_t)wx1);                                            \
    if (wx0 == 1 << denom && wx1 == wx0 && !(ox0 | ox1)) { out_bi_##bits(dst, dststride, t, o, height, width); return; }     \
    for (; height > 0; height--, dst += dststride, t += TMP, o += TMP)                                                       \
        for (int x = 0; x < width; x += 8) {                                                                                \
            const int16x8_t a = vld1q_s16(t + x), b = vld1q_s16(o + x);                                                      \
            const int32x4_t l = vshlq_s32(vmlal_s16(vmlal_s16(add, vget_low_s16(a), w1), vget_low_s16(b), w0), by), h = vshlq_s32(vmlal_s16(vmlal_s16(add, vget_high_s16(a), w1), vget_high_s16(b), w0), by); \
            FIN_##bits(vcombine_s16(vqmovn_s32(l), vqmovn_s32(h)));                                                          \
        }                                                                                                                   \
}
OUTS(8)
OUTS(10)

/* (a filter's: the block into 14-bit values, and from there into each of the four kinds) */
#define T LOCAL_ALIGNED_16(int16_t, t, [MAX_PB_SIZE * TMP])
#define KINDS(name, put, bits)                                                                                              \
static void uni_##name(UNI_ARGS) { T; put(t, src, stride, height, mx, my, width); out_uni_##bits(dst, dststride, t, height, width); } \
KINDS_MORE(name, put, bits)
#define KINDS_MORE(name, put, bits)                                                                                         \
static void bi_##name(uint8_t *dst, ptrdiff_t dststride, const uint8_t *src, ptrdiff_t stride, const int16_t *o, int height, intptr_t mx, intptr_t my, int width) \
{ T; put(t, src, stride, height, mx, my, width); out_bi_##bits(dst, dststride, t, o, height, width); }                       \
WEIGHTED(name, put, bits)
#define WEIGHTED(name, put, bits)                                                                                           \
static void uni_w_##name(uint8_t *dst, ptrdiff_t dststride, const uint8_t *src, ptrdiff_t stride, int height, int denom, int wx, int ox, intptr_t mx, intptr_t my, int width) \
{ T; put(t, src, stride, height, mx, my, width); out_uni_w_##bits(dst, dststride, t, height, width, denom, wx, ox); }        \
static void bi_w_##name(uint8_t *dst, ptrdiff_t dststride, const uint8_t *src, ptrdiff_t stride, const int16_t *o, int height, int denom, int wx0, int wx1, int ox0, int ox1, intptr_t mx, intptr_t my, int width) \
{ T; put(t, src, stride, height, mx, my, width); out_bi_w_##bits(dst, dststride, t, o, height, width, denom, wx0, wx1, ox0, ox1); }
KINDS(epel_h_8, put_epel_h_8, 8)
KINDS(epel_v_8, put_epel_v_8, 8)
KINDS(epel_hv_8, put_epel_hv_8, 8)
KINDS(epel_h_10, put_epel_h_10, 10)
KINDS(epel_v_10, put_epel_v_10, 10)
KINDS(epel_hv_10, put_epel_hv_10, 10)
KINDS(qpel_h_10, put_qpel_h_10, 10)
KINDS(qpel_v_10, put_qpel_v_10, 10)
KINDS(qpel_hv_10, put_qpel_hv_10, 10)
KINDS_MORE(pel_8, put_pel_8, 8)
KINDS_MORE(pel_10, put_pel_10, 10)
/* (the light's of eight bits: FFmpeg's own into the 14-bit values) */
void ff_hevc_put_qpel_neon_wrapper(int16_t *dst, const uint8_t *src, ptrdiff_t srcstride, int height, intptr_t mx, intptr_t my, int width);
WEIGHTED(qpel_8, ff_hevc_put_qpel_neon_wrapper, 8)

/* ---- the smoothing of the blocks' edges, ten bits: four lines at a time, p3 to q3 across the edge ---- */
static av_always_inline int16x4_t near(int16x4_t v, int16x4_t from, int16_t by) /* (no further from it than that) */
{
    return vmax_s16(vmin_s16(v, vadd_s16(from, vdup_n_s16(by))), vsub_s16(from, vdup_n_s16(by)));
}
static av_always_inline int16x4_t within(int16x4_t v, int16_t by) { return vmax_s16(vmin_s16(v, vdup_n_s16(by)), vdup_n_s16(-by)); }
static av_always_inline int16x4_t ten4(int16x4_t v) { return vmin_s16(vmax_s16(v, vdup_n_s16(0)), vdup_n_s16(1023)); }
/* (whether, and how, from the first and the last of the four, as the standard has it: 0 not, 1 a little, | 2 and | 4 p1 and q1 too, 8 strongly) */
static av_always_inline int how_much(const int16_t *a, const int16_t *b, const ptrdiff_t x, int beta, int tc)
{
    const int dp0 = FFABS(a[-3 * x] - 2 * a[-2 * x] + a[-x]), dq0 = FFABS(a[2 * x] - 2 * a[x] + a[0]);
    const int dp3 = FFABS(b[-3 * x] - 2 * b[-2 * x] + b[-x]), dq3 = FFABS(b[2 * x] - 2 * b[x] + b[0]);
    const int d0 = dp0 + dq0, d3 = dp3 + dq3, beta_3 = beta >> 3, tc25 = (tc * 5 + 1) >> 1, side = (beta + (beta >> 1)) >> 3;
    if (d0 + d3 >= beta) return 0;
    if (FFABS(a[-4 * x] - a[-x]) + FFABS(a[3 * x] - a[0]) < beta_3 && FFABS(a[-x] - a[0]) < tc25 &&
        FFABS(b[-4 * x] - b[-x]) + FFABS(b[3 * x] - b[0]) < beta_3 && FFABS(b[-x] - b[0]) < tc25 &&
        (d0 << 1) < beta >> 2 && (d3 << 1) < beta >> 2) return 8;
    return 1 | (dp0 + dp3 < side) << 1 | (dq0 + dq3 < side) << 2;
}
static av_always_inline void smooth(int16x4_t v[8], int how, int16_t tc, int no_p, int no_q)
{
    const int16x4_t p3 = v[0], p2 = v[1], p1 = v[2], p0 = v[3], q0 = v[4], q1 = v[5], q2 = v[6], q3 = v[7];
    if (how == 8) {
        const int16_t t = (int16_t)(tc * 2);
        const int16x4_t m = vadd_s16(p0, q0);
        if (!no_p) {
            const int16x4_t u = vadd_s16(vadd_s16(p2, p1), m); /* p2 + p1 + p0 + q0 */
            v[3] = near(vrshr_n_s16(vadd_s16(vadd_s16(u, vadd_s16(p1, m)), q1), 3), p0, t);
            v[2] = near(vrshr_n_s16(u, 2), p1, t);
            v[1] = near(vrshr_n_s16(vadd_s16(u, vshl_n_s16(vadd_s16(p3, p2), 1)), 3), p2, t);
        }
        if (!no_q) {
            const int16x4_t u = vadd_s16(vadd_s16(q2, q1), m);
            v[4] = near(vrshr_n_s16(vadd_s16(vadd_s16(u, vadd_s16(q1, m)), p1), 3), q0, t);
            v[5] = near(vrshr_n_s16(u, 2), q1, t);
            v[6] = near(vrshr_n_s16(vadd_s16(u, vshl_n_s16(vadd_s16(q3, q2), 1)), 3), q2, t);
        }
    } else {
        const int16x4_t a = vsub_s16(q0, p0), b = vsub_s16(q1, p1);
        const int16x4_t d0 = vrshr_n_s16(vsub_s16(vmul_n_s16(a, 9), vmul_n_s16(b, 3)), 4);
        const uint16x4_t on = vclt_s16(vabs_s16(d0), vdup_n_s16((int16_t)(10 * tc)));
        const int16x4_t d = within(d0, tc);
        if (!no_p) v[3] = vbsl_s16(on, ten4(vadd_s16(p0, d)), p0);
        if (!no_q) v[4] = vbsl_s16(on, ten4(vsub_s16(q0, d)), q0);
        if (!no_p && how & 2) v[2] = vbsl_s16(on, ten4(vadd_s16(p1, within(vshr_n_s16(vadd_s16(vsub_s16(vrhadd_s16(p2, p0), p1), d), 1), tc >> 1))), p1);
        if (!no_q && how & 4) v[5] = vbsl_s16(on, ten4(vadd_s16(q1, within(vshr_n_s16(vsub_s16(vsub_s16(vrhadd_s16(q2, q0), q1), d), 1), tc >> 1))), q1);
    }
}
static av_always_inline void turn4(int16x4_t *a, int16x4_t *b, int16x4_t *c, int16x4_t *d)
{
    const int16x4x2_t x = vtrn_s16(*a, *b), y = vtrn_s16(*c, *d);
    const int32x2x2_t l = vtrn_s32(vreinterpret_s32_s16(x.val[0]), vreinterpret_s32_s16(y.val[0])), h = vtrn_s32(vreinterpret_s32_s16(x.val[1]), vreinterpret_s32_s16(y.val[1]));
    *a = vreinterpret_s16_s32(l.val[0]); *b = vreinterpret_s16_s32(h.val[0]); *c = vreinterpret_s16_s32(l.val[1]); *d = vreinterpret_s16_s32(h.val[1]);
}
static void h_luma_10(uint8_t *pix, ptrdiff_t stride, int beta, const int32_t *tcs, const uint8_t *no_p, const uint8_t *no_q)
{
    const ptrdiff_t x = stride >> 1;
    for (int j = 0; j < 2; j++) {
        int16_t *p = (int16_t *)(void *)pix + 4 * j;
        const int tc = tcs[j] << 2, how = how_much(p, p + 3, x, beta << 2, tc);
        int16x4_t v[8];
        if (!how) continue;
        for (int k = 0; k < 8; k++) v[k] = vld1_s16(p + (k - 4) * x);
        smooth(v, how, (int16_t)tc, no_p[j], no_q[j]);
        for (int k = 1; k < 7; k++) vst1_s16(p + (k - 4) * x, v[k]);
    }
}
static void v_luma_10(uint8_t *pix, ptrdiff_t stride, int beta, const int32_t *tcs, const uint8_t *no_p, const uint8_t *no_q)
{
    const ptrdiff_t y = stride >> 1;
    for (int j = 0; j < 2; j++) {
        int16_t *p = (int16_t *)(void *)pix + 4 * j * y;
        const int tc = tcs[j] << 2, how = how_much(p, p + 3 * y, 1, beta << 2, tc);
        int16x4_t v[8];
        if (!how) continue;
        for (int k = 0; k < 4; k++) { const int16x8_t r = vld1q_s16(p - 4 + k * y); v[k] = vget_low_s16(r); v[4 + k] = vget_high_s16(r); }
        turn4(&v[0], &v[1], &v[2], &v[3]); turn4(&v[4], &v[5], &v[6], &v[7]);
        smooth(v, how, (int16_t)tc, no_p[j], no_q[j]);
        turn4(&v[0], &v[1], &v[2], &v[3]); turn4(&v[4], &v[5], &v[6], &v[7]);
        for (int k = 0; k < 4; k++) vst1q_s16(p - 4 + k * y, vcombine_s16(v[k], v[4 + k]));
    }
}
static av_always_inline void smooth_colour(int16x4_t p1, int16x4_t *p0, int16x4_t *q0, int16x4_t q1, int16_t tc, int no_p, int no_q)
{
    const int16x4_t d = within(vrshr_n_s16(vadd_s16(vshl_n_s16(vsub_s16(*q0, *p0), 2), vsub_s16(p1, q1)), 3), tc);
    if (!no_p) *p0 = ten4(vadd_s16(*p0, d));
    if (!no_q) *q0 = ten4(vsub_s16(*q0, d));
}
static void h_chroma_10(uint8_t *pix, ptrdiff_t stride, const int32_t *tcs, const uint8_t *no_p, const uint8_t *no_q)
{
    const ptrdiff_t x = stride >> 1;
    for (int j = 0; j < 2; j++) {
        int16_t *p = (int16_t *)(void *)pix + 4 * j;
        int16x4_t a = vld1_s16(p - x), b = vld1_s16(p);
        if (tcs[j] <= 0) continue;
        smooth_colour(vld1_s16(p - 2 * x), &a, &b, vld1_s16(p + x), (int16_t)(tcs[j] << 2), no_p[j], no_q[j]);
        vst1_s16(p - x, a); vst1_s16(p, b);
    }
}
static void v_chroma_10(uint8_t *pix, ptrdiff_t stride, const int32_t *tcs, const uint8_t *no_p, const uint8_t *no_q)
{
    const ptrdiff_t y = stride >> 1;
    for (int j = 0; j < 2; j++) {
        int16_t *p = (int16_t *)(void *)pix + 4 * j * y - 2;
        int16x4_t v[4];
        if (tcs[j] <= 0) continue;
        for (int k = 0; k < 4; k++) v[k] = vld1_s16(p + k * y);
        turn4(&v[0], &v[1], &v[2], &v[3]);
        smooth_colour(v[0], &v[1], &v[2], v[3], (int16_t)(tcs[j] << 2), no_p[j], no_q[j]);
        turn4(&v[0], &v[1], &v[2], &v[3]);
        for (int k = 0; k < 4; k++) vst1_s16(p + k * y, v[k]);
    }
}
/* ---- the sample adaptive offsets, ten bits ---- */
static void sao_band_10(uint8_t *dst, const uint8_t *src, ptrdiff_t dststride, ptrdiff_t stride, const int16_t *val, int left, int width, int height)
{
    int8_t table[32] = {0};
    int8x8x4_t t;
    for (int k = 0; k < 4; k++) table[(k + left) & 31] = (int8_t)val[k + 1];
    for (int k = 0; k < 4; k++) t.val[k] = vld1_s8(table + 8 * k);
    for (; height > 0; height--, dst += dststride, src += stride)
        for (int x = 0; x < width; x += 8) {
            const uint16x8_t s = vld1q_u16((const uint16_t *)(const void *)src + x);
            PUT_10(x, ten(vaddw_s8(vreinterpretq_s16_u16(s), vtbl4_s8(t, vreinterpret_s8_u8(vand_u8(vshrn_n_u16(s, 5), vdup_n_u8(31)))))));
        }
}
static void sao_edge_10(uint8_t *dst, const uint8_t *src, ptrdiff_t dststride, const int16_t *val, int eo, int width, int height)
{
    static const int8_t POS[4][2] = {{1, 0}, {0, 1}, {1, 1}, {-1, 1}};
    const ptrdiff_t stride = (2 * MAX_PB_SIZE + AV_INPUT_BUFFER_PADDING_SIZE) >> 1, to = POS[eo][0] + POS[eo][1] * stride;
    const int8_t table[8] = {(int8_t)val[1], (int8_t)val[2], (int8_t)val[0], (int8_t)val[3], (int8_t)val[4], 0, 0, 0};
    const int8x8_t t = vld1_s8(table);
    const int16_t *from = (const int16_t *)(const void *)src;
    for (; height > 0; height--, dst += dststride, from += stride)
        for (int x = 0; x < width; x += 8) {
            const int16x8_t s = vld1q_s16(from + x), a = vld1q_s16(from + x - to), b = vld1q_s16(from + x + to);
            /* (a comparison that holds is -1) */
            const int16x8_t d = vaddq_s16(vsubq_s16(vreinterpretq_s16_u16(vcltq_s16(s, a)), vreinterpretq_s16_u16(vcgtq_s16(s, a))), vsubq_s16(vreinterpretq_s16_u16(vcltq_s16(s, b)), vreinterpretq_s16_u16(vcgtq_s16(s, b))));
            PUT_10(x, ten(vaddw_s8(s, vtbl1_s8(t, vadd_s8(vmovn_s16(d), vdup_n_s8(2))))));
        }
}

void ff_hevc_dsp_init_more_neon(HEVCDSPContext *c, const int bit_depth);
av_cold void ff_hevc_dsp_init_more_neon(HEVCDSPContext *c, const int bit_depth)
{
#define ALL(tab, down, across, f) for (int x = 0; x < 10; x++) c->tab[x][down][across] = f
#define FILTER(tab, n)                                                                                                      \
    ALL(put_hevc_##tab, 0, 1, put_##tab##_h_##n);  ALL(put_hevc_##tab, 1, 0, put_##tab##_v_##n);  ALL(put_hevc_##tab, 1, 1, put_##tab##_hv_##n); \
    ALL(put_hevc_##tab##_uni, 0, 1, uni_##tab##_h_##n); ALL(put_hevc_##tab##_uni, 1, 0, uni_##tab##_v_##n); ALL(put_hevc_##tab##_uni, 1, 1, uni_##tab##_hv_##n); \
    ALL(put_hevc_##tab##_bi, 0, 1, bi_##tab##_h_##n); ALL(put_hevc_##tab##_bi, 1, 0, bi_##tab##_v_##n); ALL(put_hevc_##tab##_bi, 1, 1, bi_##tab##_hv_##n); \
    ALL(put_hevc_##tab##_uni_w, 0, 1, uni_w_##tab##_h_##n); ALL(put_hevc_##tab##_uni_w, 1, 0, uni_w_##tab##_v_##n); ALL(put_hevc_##tab##_uni_w, 1, 1, uni_w_##tab##_hv_##n); \
    ALL(put_hevc_##tab##_bi_w, 0, 1, bi_w_##tab##_h_##n); ALL(put_hevc_##tab##_bi_w, 1, 0, bi_w_##tab##_v_##n); ALL(put_hevc_##tab##_bi_w, 1, 1, bi_w_##tab##_hv_##n)
#define WHOLE(tab, n)                                                                                                       \
    ALL(put_hevc_##tab, 0, 0, put_pel_##n); ALL(put_hevc_##tab##_uni, 0, 0, uni_pel_##n); ALL(put_hevc_##tab##_bi, 0, 0, bi_pel_##n); \
    ALL(put_hevc_##tab##_uni_w, 0, 0, uni_w_pel_##n); ALL(put_hevc_##tab##_bi_w, 0, 0, bi_w_pel_##n)
    if (bit_depth == 8) {
        FILTER(epel, 8);
        WHOLE(epel, 8);
        ALL(put_hevc_qpel_bi, 0, 0, bi_pel_8); ALL(put_hevc_qpel_uni_w, 0, 0, uni_w_pel_8); ALL(put_hevc_qpel_bi_w, 0, 0, bi_w_pel_8);
        for (int x = 3; x < 10; x++) {
            if (x == 4) continue; /* (12 across: FFmpeg's has none of those) */
            for (int k = 1; k < 4; k++) { c->put_hevc_qpel_uni_w[x][k >> 1][k & 1] = uni_w_qpel_8; c->put_hevc_qpel_bi_w[x][k >> 1][k & 1] = bi_w_qpel_8; }
        }
    }
    if (bit_depth == 10) {
        FILTER(epel, 10);
        WHOLE(epel, 10);
        FILTER(qpel, 10);
        WHOLE(qpel, 10);
        c->hevc_h_loop_filter_luma = h_luma_10;
        c->hevc_v_loop_filter_luma = v_luma_10;
        c->hevc_h_loop_filter_chroma = h_chroma_10;
        c->hevc_v_loop_filter_chroma = v_chroma_10;
        for (int k = 0; k < 5; k++) { c->sao_band_filter[k] = sao_band_10; c->sao_edge_filter[k] = sao_edge_10; }
    }
}
