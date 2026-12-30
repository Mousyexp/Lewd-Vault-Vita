#include "wide.h"
#include "four.h"
#include "../app/curves.h"
#include <stdlib.h>

typedef struct { float u, a, pu; short at, pat; } Column; // (of the wide one's: between which two dabs of colour, how much of the poster there is, and between which two of its columns)

int lv_wide_made(LvPixels *px, int w, int h, int pw, int fade) {
  enum { BW = 16, BH = 9 };
  const int x0 = w - pw;
  uint8_t *o = malloc((size_t)w * h * 4);
  Column *col = malloc((size_t)w * sizeof *col);
  if (!o || !col || px->w < 2 || px->h < 2) { free(o); free(col); return 0; }
  float bg[BH][BW][4]; // (the poster's middle, as a few big dabs of colour)
  for (int y = 0; y < BH; y++) for (int x = 0; x < BW; x++) {
    const int ax = x * px->w / BW, bx = (x + 1) * px->w / BW, ay = px->h / 10 + y * (px->h * 6 / 10) / BH, by = px->h / 10 + (y + 1) * (px->h * 6 / 10) / BH;
    int r = 0, g = 0, b = 0, n = 0;
    for (int j = ay; j < by || j == ay; j += 3) for (int i = ax; i < bx || i == ax; i += 3) { const uint8_t *q = px->rgba + ((size_t)j * px->w + i) * 4; r += q[0]; g += q[1]; b += q[2]; n++; }
    bg[y][x][0] = (float)r / n * 0.42f; bg[y][x][1] = (float)g / n * 0.40f; bg[y][x][2] = (float)b / n * 0.44f; bg[y][x][3] = 0;
  }
  const float sc = (float)px->w / pw;
  const int same = px->w == pw, top = (int)fmaxf(0, (px->h - h * sc) * 0.16f); // (faces tend to be near the top)
  int from = w, full = w; // (where the poster begins to be seen, where it's all there is)
  for (int x = w - 1; x >= 0; x--) {
    Column *c = &col[x];
    c->a = x < x0 ? 0 : x - x0 >= fade ? 1 : cv_soft((x - x0) / (float)fade);
    const float fx = fminf(BW - 1.001f, fmaxf(0, (x + 0.5f) * BW / w - 0.5f)), sx = fmaxf(0, fminf(px->w - 1.001f, (x - x0 + 0.5f) * sc - 0.5f));
    c->at = (short)fx; c->u = cv_soft(fx - c->at); c->pat = (short)sx; c->pu = sx - c->pat;
    if (c->a > 0) from = x;
    if (c->a >= 1) full = x;
  }
  for (int y = 0; y < h; y++) {
    uint8_t *d = o + (size_t)y * w * 4;
    const float fy = fminf(BH - 1.001f, fmaxf(0, (y + 0.5f) * BH / h - 0.5f)); const int iy = (int)fy; const float ty = cv_soft(fy - iy);
    Four line[BW];
    for (int x = 0; x < BW; x++) line[x] = four_mix(four_at(bg[iy][x]), four_at(bg[iy + 1][x]), ty);
    float sy = top + (same ? y : (y + 0.5f) * sc - 0.5f);
    sy = fmaxf(0, fminf(px->h - 1.001f, sy));
    const int jy = (int)sy; const float uy = same ? 0 : sy - jy;
    const uint8_t *r0 = px->rgba + (size_t)jy * px->w * 4, *r1 = jy + 1 < px->h ? r0 + (size_t)px->w * 4 : r0;
    unsigned grain = (unsigned)y * 2654435761u;
    for (int x = 0; x < full; x++, d += 4) {
      const Column *c = &col[x];
      grain = grain * 1664525u + 1013904223u; // (a touch of grain: no steps in the dark)
      Four v = four_add(four_mix(line[c->at], line[c->at + 1], c->u), four_all((grain >> 24) / 255.0f - 0.5f));
      if (x >= from) {
        const uint8_t *p = r0 + (same ? x - x0 : c->pat) * 4, *q = r1 + c->pat * 4;
        v = four_mix(v, same ? four_px(p) : four_mix(four_mix(four_px(p), four_px(p + 4), c->pu), four_mix(four_px(q), four_px(q + 4), c->pu), uy), c->a);
      }
      four_put(d, v);
    }
    if (same) { // (all of the poster and nothing else: its own pixels)
      const uint8_t *p = r0 + (size_t)(full - x0) * 4;
      memcpy(d, p, (size_t)(w - full) * 4);
      for (int x = full; x < w; x++, d += 4) d[3] = 255;
    } else for (int x = full; x < w; x++, d += 4) {
      const uint8_t *p = r0 + col[x].pat * 4, *q = r1 + col[x].pat * 4;
      four_put(d, four_mix(four_mix(four_px(p), four_px(p + 4), col[x].pu), four_mix(four_px(q), four_px(q + 4), col[x].pu), uy));
    }
  }
  free(col); free(px->rgba);
  *px = (LvPixels){o, w, h};
  return 1;
}

// (each of n pixels its own colour as far as a says, `to` for the rest of it; its cover as it is)
static void toward(uint8_t *d, const float *side, int n, float foot, float top, const uint8_t to[3]) {
  int x = 0;
#ifdef __ARM_NEON
  for (; x + 8 <= n; x += 8) { // (eight at a time, a colour after another)
    uint8x8x4_t p = vld4_u8(d + x * 4);
    const float32x4_t a = vmulq_n_f32(vmulq_n_f32(vld1q_f32(side + x), foot), top), b = vmulq_n_f32(vmulq_n_f32(vld1q_f32(side + x + 4), foot), top);
    for (int c = 0; c < 3; c++) {
      const uint16x8_t v = vmovl_u8(p.val[c]);
      const float32x4_t t = vdupq_n_f32(to[c]);
      const float32x4_t l = vmlaq_f32(t, vsubq_f32(vcvtq_f32_u32(vmovl_u16(vget_low_u16(v))), t), a), h = vmlaq_f32(t, vsubq_f32(vcvtq_f32_u32(vmovl_u16(vget_high_u16(v))), t), b);
      p.val[c] = vmovn_u16(vcombine_u16(vmovn_u32(vcvtq_u32_f32(l)), vmovn_u32(vcvtq_u32_f32(h))));
    }
    vst4_u8(d + x * 4, p);
  }
#endif
  for (; x < n; x++) { const float a = foot * side[x] * top; for (int c = 0; c < 3; c++) d[x * 4 + c] = (uint8_t)cv_mix(to[c], d[x * 4 + c], a); }
}
void lv_wide_shade(LvPixels *px, int what, int own) {
  static const uint8_t PAGE[3] = {8, 6, 10}, NONE[3] = {0, 0, 0}; // (VB_BG)
  const int w = px->w, h = px->h, banner = what == LV_SHADE_BANNER;
  float some[1024], *side = w <= 1024 ? some : malloc((size_t)w * sizeof *side); // (none is wider)
  if (!side) return;
  for (int x = 0; x < w; x++) {
    const float u = (x + 0.5f) / w;
    side[x] = banner ? 0.12f + 0.88f * cv_soft(cv_part(u, 0.12f, 0.72f)) : what != LV_SHADE_CARD ? 1 : own ? 0.62f + 0.38f * cv_soft(cv_part(u, 0, 0.6f)) : 0.26f + 0.74f * cv_soft(cv_part(u, 0.15f, 0.85f));
  }
  for (int y = 0; y < h; y++) {
    const float v = (y + 0.5f) / h, top = banner ? 0.55f + 0.45f * cv_part(v, 0, 0.3f) : 1,
      foot = banner ? 1 - cv_soft(cv_part(v, 0.45f, 0.93f)) : what == LV_SHADE_WATCHED ? 1 - 0.8f * cv_soft(cv_part(v, 0.4f, 0.95f)) : what == LV_SHADE_TALL ? 1 - 0.88f * cv_soft(cv_part(v, 0.42f, 0.84f)) : own ? 1 - 0.9f * cv_soft(cv_part(v, 0.28f, 0.98f)) : 1 - 0.35f * cv_part(v, 0.4f, 1);
    if (foot == 1 && (what == LV_SHADE_WATCHED || what == LV_SHADE_TALL)) continue; // (as it is)
    toward(px->rgba + (size_t)y * w * 4, side, w, foot, top, banner ? PAGE : NONE);
  }
  if (side != some) free(side);
}
