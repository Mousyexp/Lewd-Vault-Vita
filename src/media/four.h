// A pixel's four values at once, as floats: NEON's on the Vita, plain sums elsewhere, the same to the bit
#pragma once
#include <stdint.h>
#include <string.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
typedef float32x4_t Four;
static inline Four four_of(float a, float b, float c, float d) { const float v[4] = {a, b, c, d}; return vld1q_f32(v); }
static inline Four four_all(float a) { return vdupq_n_f32(a); }
static inline Four four_at(const float *p) { return vld1q_f32(p); }
static inline Four four_px(const uint8_t *p) { return vcvtq_f32_u32(vmovl_u16(vget_low_u16(vmovl_u8(vreinterpret_u8_u32(vld1_dup_u32((const uint32_t *)(const void *)p)))))); }
static inline Four four_add(Four a, Four b) { return vaddq_f32(a, b); }
static inline Four four_on(Four a, Four b, float k) { return vmlaq_n_f32(a, b, k); }                      // a + b * k (each step rounded, as in C)
static inline Four four_mix(Four a, Four b, float u) { return vmlaq_n_f32(a, vsubq_f32(b, a), u); }       // a + (b - a) * u
// (to the nearest, 0 to 255; full: its cover whole)
static inline void four_put(uint8_t *to, Four v) {
  const uint32x4_t w = vcvtq_u32_f32(vmaxq_f32(vdupq_n_f32(0), vminq_f32(vdupq_n_f32(255), vaddq_f32(v, vdupq_n_f32(0.5f)))));
  const uint16x4_t h = vmovn_u32(w);
  vst1_lane_u32((uint32_t *)(void *)to, vorr_u32(vreinterpret_u32_u8(vmovn_u16(vcombine_u16(h, h))), vdup_n_u32(0xFF000000u)), 0);
}
// (all four of them, each its part of `all`; NEON has no division as exact as C's)
static inline void four_share(uint8_t *to, Four v, float all) {
  float f[4];
  vst1q_f32(f, v);
  for (int k = 0; k < 4; k++) { const float w = f[k] / all + 0.5f; to[k] = (uint8_t)(w > 255 ? 255 : w); }
}
#else
typedef struct { float v[4]; } Four;
static inline Four four_of(float a, float b, float c, float d) { return (Four){{a, b, c, d}}; }
static inline Four four_all(float a) { return (Four){{a, a, a, a}}; }
static inline Four four_at(const float *p) { Four r; memcpy(r.v, p, sizeof r.v); return r; }
static inline Four four_px(const uint8_t *p) { return (Four){{p[0], p[1], p[2], p[3]}}; }
static inline Four four_add(Four a, Four b) { for (int k = 0; k < 4; k++) a.v[k] += b.v[k]; return a; }
static inline Four four_on(Four a, Four b, float u) { for (int k = 0; k < 4; k++) a.v[k] += b.v[k] * u; return a; }
static inline Four four_mix(Four a, Four b, float u) { for (int k = 0; k < 4; k++) a.v[k] += (b.v[k] - a.v[k]) * u; return a; }
static inline void four_put(uint8_t *to, Four v) {
  for (int k = 0; k < 3; k++) { const float w = v.v[k] + 0.5f; to[k] = (uint8_t)(w < 0 ? 0 : w > 255 ? 255 : w); }
  to[3] = 255;
}
static inline void four_share(uint8_t *to, Four v, float all) { for (int k = 0; k < 4; k++) { const float w = v.v[k] / all + 0.5f; to[k] = (uint8_t)(w > 255 ? 255 : w); } }
#endif
