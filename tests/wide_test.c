// The wide pictures (src/media/wide.c) and the names' blur, laying and placing (src/media/mark.c) against how they were first
// written, a pixel and a colour at a time: to the bit the same, on made-up pictures of every size the app asks for and some odd
// ones. Below, the first ones are kept as they were.
#include "../src/media/mark.c"
#include "../src/media/wide.c"
#include <stdio.h>

enum { EP_POSTER, EP_CARD, EP_HERO, EP_CONT, EP_STILL, EP_TALL, EP_LOGO, EP_MARK };
#define W 960
#define EPO_W 100
#define EPO_H 150
#define EPW_W 352
#define EPW_H 198
#define EPT_W 156
#define EPT_H 234
#define EHP_H 400
#define EPG_W 448
#define EPG_H 118
#define EPM_W 288
#define EPM_H 100
static const struct { short w, h, pw, fade, from; } EP_SIZE[] = {
  {EPO_W, EPO_H, 0, 0, 160}, {EPW_W, EPW_H, 232, 110, 320}, {W, EHP_H, 440, 220, 480}, {312, 158, 200, 90, 320}, {246, 138, 164, 76, 320}, {EPT_W, EPT_H, 0, 0, 320}, {EPG_W, EPG_H, 0, 0, 0}, {EPM_W, EPM_H, 0, 0, 0},
};
// ---------- as they were ----------
static int ep_made(LvPixels *px, int size) {
  enum { BW = 16, BH = 9 };
  const int w = EP_SIZE[size].w, h = EP_SIZE[size].h, pw = EP_SIZE[size].pw, fade = EP_SIZE[size].fade, x0 = w - pw;
  uint8_t *o = malloc((size_t)w * h * 4);
  if (!o || px->w < 2 || px->h < 2) { free(o); return 0; }
  float bg[BH][BW][3]; // (the poster's middle, as a few big dabs of colour)
  for (int y = 0; y < BH; y++) for (int x = 0; x < BW; x++) {
    const int ax = x * px->w / BW, bx = (x + 1) * px->w / BW, ay = px->h / 10 + y * (px->h * 6 / 10) / BH, by = px->h / 10 + (y + 1) * (px->h * 6 / 10) / BH;
    float r = 0, g = 0, b = 0; int n = 0;
    for (int j = ay; j < by || j == ay; j += 3) for (int i = ax; i < bx || i == ax; i += 3) { const uint8_t *q = px->rgba + ((size_t)j * px->w + i) * 4; r += q[0]; g += q[1]; b += q[2]; n++; }
    bg[y][x][0] = r / n * 0.42f; bg[y][x][1] = g / n * 0.40f; bg[y][x][2] = b / n * 0.44f;
  }
  const float sc = (float)px->w / pw;
  const int same = px->w == pw, top = (int)fmaxf(0, (px->h - h * sc) * 0.16f); // (faces tend to be near the top)
  for (int y = 0; y < h; y++) {
    uint8_t *d = o + (size_t)y * w * 4;
    const float fy = fminf(BH - 1.001f, fmaxf(0, (y + 0.5f) * BH / h - 0.5f)); const int iy = (int)fy; const float ty = cv_soft(fy - iy);
    float line[BW][3];
    for (int x = 0; x < BW; x++) for (int c = 0; c < 3; c++) line[x][c] = cv_mix(bg[iy][x][c], bg[iy + 1][x][c], ty);
    float sy = top + (same ? y : (y + 0.5f) * sc - 0.5f);
    sy = fmaxf(0, fminf(px->h - 1.001f, sy));
    const int jy = (int)sy; const float uy = same ? 0 : sy - jy;
    const uint8_t *r0 = px->rgba + (size_t)jy * px->w * 4, *r1 = jy + 1 < px->h ? r0 + (size_t)px->w * 4 : r0;
    unsigned grain = (unsigned)y * 2654435761u;
    for (int x = 0; x < w; x++, d += 4) {
      float v[3] = {0};
      const float a = x < x0 ? 0 : x - x0 >= fade ? 1 : cv_soft((x - x0) / (float)fade);
      if (a < 1) {
        const float fx = fminf(BW - 1.001f, fmaxf(0, (x + 0.5f) * BW / w - 0.5f)); const int ix = (int)fx; const float tx = cv_soft(fx - ix);
        grain = grain * 1664525u + 1013904223u; // (a touch of grain: no steps in the dark)
        const float g = (grain >> 24) / 255.0f - 0.5f;
        for (int c = 0; c < 3; c++) v[c] = cv_mix(line[ix][c], line[ix + 1][c], tx) + g;
      }
      if (a > 0) {
        float p[3];
        if (same) { const uint8_t *q = r0 + (x - x0) * 4; p[0] = q[0]; p[1] = q[1]; p[2] = q[2]; }
        else {
          const float sx = fmaxf(0, fminf(px->w - 1.001f, (x - x0 + 0.5f) * sc - 0.5f)); const int i = (int)sx; const float ux = sx - i;
          for (int c = 0; c < 3; c++) p[c] = cv_mix(cv_mix(r0[i * 4 + c], r0[i * 4 + 4 + c], ux), cv_mix(r1[i * 4 + c], r1[i * 4 + 4 + c], ux), uy);
        }
        if (a >= 1) memcpy(v, p, sizeof v); else for (int c = 0; c < 3; c++) v[c] = cv_mix(v[c], p[c], a);
      }
      for (int c = 0; c < 3; c++) d[c] = (uint8_t)fmaxf(0, fminf(255, v[c] + 0.5f));
      d[3] = 255;
    }
  }
  free(px->rgba);
  *px = (LvPixels){o, w, h};
  return 1;
}
static void ep_shade(LvPixels *px, int size, int own) { // (own: a wide picture as it came, not one made of a poster)
  const int w = px->w, h = px->h;
  if (size != EP_CARD && size != EP_CONT && size != EP_HERO && size != EP_TALL) return;
  for (int y = 0; y < h; y++) {
    uint8_t *d = px->rgba + (size_t)y * w * 4;
    const float v = (y + 0.5f) / h, foot = size == EP_HERO ? 1 - cv_soft(cv_part(v, 0.45f, 0.93f)) : size == EP_CONT ? 1 - 0.8f * cv_soft(cv_part(v, 0.4f, 0.95f)) : size == EP_TALL ? 1 - 0.88f * cv_soft(cv_part(v, 0.42f, 0.84f)) : own ? 1 - 0.9f * cv_soft(cv_part(v, 0.28f, 0.98f)) : 1 - 0.35f * cv_part(v, 0.4f, 1), top = size == EP_HERO ? 0.55f + 0.45f * cv_part(v, 0, 0.3f) : 1;
    for (int x = 0; x < w; x++, d += 4) {
      const float u = (x + 0.5f) / w, side = size == EP_HERO ? 0.12f + 0.88f * cv_soft(cv_part(u, 0.12f, 0.72f)) : size == EP_CARD ? own ? 0.62f + 0.38f * cv_soft(cv_part(u, 0, 0.6f)) : 0.26f + 0.74f * cv_soft(cv_part(u, 0.15f, 0.85f)) : 1, a = foot * side * top;
      if (size == EP_HERO) { d[0] = (uint8_t)cv_mix(8, d[0], a); d[1] = (uint8_t)cv_mix(6, d[1], a); d[2] = (uint8_t)cv_mix(10, d[2], a); } // (VB_BG)
      else for (int c = 0; c < 3; c++) d[c] = (uint8_t)(d[c] * a);
    }
  }
}
static void blur_line(const uint8_t *s, uint8_t *d, int n, int step, int r) {
  const int all = 2 * r + 1;
  int sum = 0;
  for (int k = 0; k <= r && k < n; k++) sum += s[k * step];
  for (int k = 0; k < n; k++) {
    d[k * step] = (uint8_t)(sum / all);
    if (k + r + 1 < n) sum += s[(k + r + 1) * step];
    if (k - r >= 0) sum -= s[(k - r) * step];
  }
}
static void was_blur(uint8_t *a, int w, int h, int r, uint8_t *tmp) {
  if (r < 1) return;
  for (int pass = 0; pass < 3; pass++) {
    for (int y = 0; y < h; y++) blur_line(a + (size_t)y * w, tmp + (size_t)y * w, w, 1, r);
    for (int x = 0; x < w; x++) blur_line(tmp + x, a + x, h, w, r);
  }
}
static void was_lay(uint8_t *px, const uint8_t *a, int w, int h, int dx, int dy, unsigned rgb, int much, int under) {
  const int c[3] = {(int)(rgb >> 16 & 255), (int)(rgb >> 8 & 255), (int)(rgb & 255)};
  for (int y = 0; y < h; y++) {
    const int sy = y - dy;
    if (sy < 0 || sy >= h) continue;
    uint8_t *d = px + (size_t)y * w * 4;
    for (int x = 0; x < w; x++, d += 4) {
      const int sx = x - dx, on = sx < 0 || sx >= w ? 0 : a[(size_t)sy * w + sx] * much / 255;
      if (!on) continue;
      if (under) { const int room = 255 - d[3], add = on * room / 255; for (int k = 0; k < 3; k++) d[k] = (uint8_t)(d[k] + c[k] * add / 255); d[3] = (uint8_t)(d[3] + add); }
      else { for (int k = 0; k < 3; k++) d[k] = (uint8_t)((c[k] * on + d[k] * (255 - on)) / 255); d[3] = (uint8_t)(on + d[3] * (255 - on) / 255); }
    }
  }
}
static void was_place(const Down *s, int x0, int y0, int bw, int bh, uint8_t *out, int w, int x, int y, int tw, int th) {
  const float rx = bw / (float)tw, ry = bh / (float)th, wx = fmaxf(1, rx), wy = fmaxf(1, ry);
  for (int j = 0; j < th; j++) {
    const float cy = (j + 0.5f) * ry - 0.5f;
    for (int i = 0; i < tw; i++) {
      const float cx = (i + 0.5f) * rx - 0.5f;
      float v[4] = {0}, all = 0;
      for (int b = (int)ceilf(cy - wy); b < cy + wy; b++) {
        const float my = 1 - fabsf(b - cy) / wy;
        if (my <= 0) continue;
        for (int a = (int)ceilf(cx - wx); a < cx + wx; a++) {
          const float m = my * (1 - fabsf(a - cx) / wx);
          if (m <= 0) continue;
          all += m;
          if (a < 0 || b < 0 || a >= bw || b >= bh) continue;
          const uint8_t *q = s->out + ((size_t)(y0 + b) * s->ow + x0 + a) * 4;
          for (int c = 0; c < 4; c++) v[c] += q[c] * m;
        }
      }
      uint8_t *d = out + ((size_t)(y + j) * w + x + i) * 4;
      for (int c = 0; c < 4 && all > 0; c++) d[c] = (uint8_t)fminf(255, v[c] / all + 0.5f);
    }
  }
}

// ---------- against each other ----------
static unsigned seed = 7;
static unsigned any(void) { seed = seed * 1664525u + 1013904223u; return seed >> 8; }
// (kind: 0 noise, 1 soft slopes, 2 flat)
static LvPixels made_up(int w, int h, int kind) {
  LvPixels p = {malloc((size_t)w * h * 4), w, h};
  const int a = any() % 256, b = any() % 256;
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
    uint8_t *d = p.rgba + ((size_t)y * w + x) * 4;
    for (int c = 0; c < 4; c++) d[c] = (uint8_t)(kind == 0 ? any() : kind == 1 ? (unsigned)((x * a / w + y * b / h) * (c + 1) / 4) : (unsigned)(a * (c + 1)));
    if (kind) d[3] = 255;
  }
  return p;
}
static LvPixels copy_of(const LvPixels *p) { LvPixels q = {malloc((size_t)p->w * p->h * 4), p->w, p->h}; memcpy(q.rgba, p->rgba, (size_t)p->w * p->h * 4); return q; }
static int far(const uint8_t *a, const uint8_t *b, size_t n, const char *what, int x, int y, int z) {
  for (size_t k = 0; k < n; k++) if (a[k] != b[k]) { printf("%s %d %d %d: at %zu: %d, not %d\n", what, x, y, z, k, a[k], b[k]); return 1; }
  return 0;
}
int main(void) {
  int bad = 0, n = 0;
  static const int WIDE[] = {EP_CARD, EP_HERO, EP_CONT, EP_STILL}, SHADED[][2] = {{EP_CARD, LV_SHADE_CARD}, {EP_HERO, LV_SHADE_BANNER}, {EP_CONT, LV_SHADE_WATCHED}, {EP_TALL, LV_SHADE_TALL}};
  for (int s = 0; s < 4; s++) for (int kind = 0; kind < 3; kind++) for (int k = 0; k < 6; k++) { // (a poster as wide as it's drawn there, as it mostly is, or not; hardly high enough, very high)
    const int size = WIDE[s], pw = EP_SIZE[size].pw, w = k < 3 ? pw : k == 3 ? 160 : k == 4 ? pw * 2 / 3 : 3, h = k == 1 ? EP_SIZE[size].h / 2 : k == 2 ? pw * 3 : w * 3 / 2;
    LvPixels a = made_up(w, h, kind), b = copy_of(&a);
    if (ep_made(&a, size) != lv_wide_made(&b, EP_SIZE[size].w, EP_SIZE[size].h, pw, EP_SIZE[size].fade) || a.w != b.w || a.h != b.h) { printf("made: %d %d %d\n", size, w, h); bad++; }
    else bad += far(b.rgba, a.rgba, (size_t)a.w * a.h * 4, "made", size, w, h);
    free(a.rgba); free(b.rgba); n++;
  }
  for (int s = 0; s < 4; s++) for (int own = 0; own < 2; own++) for (int kind = 0; kind < 3; kind++) for (int k = 0; k < 3; k++) {
    const int size = SHADED[s][0];
    LvPixels a = made_up(k == 0 ? EP_SIZE[size].w : k == 1 ? EP_SIZE[size].w - 3 : 5, k == 2 ? 9 : EP_SIZE[size].h, kind), b = copy_of(&a);
    ep_shade(&a, size, own); lv_wide_shade(&b, SHADED[s][1], own);
    bad += far(b.rgba, a.rgba, (size_t)a.w * a.h * 4, "shaded", size, own, a.w);
    free(a.rgba); free(b.rgba); n++;
  }
  for (int r = 1; r <= 9; r++) for (int k = 0; k < 4; k++) {
    const int w = k == 0 ? EPG_W : k == 1 ? 5 : 1 + (int)(any() % 300), h = k == 0 ? EPG_H : k == 2 ? 4 : 1 + (int)(any() % 90);
    uint8_t *a = malloc((size_t)w * h), *b = malloc((size_t)w * h), *t = malloc((size_t)w * h);
    for (int i = 0; i < w * h; i++) a[i] = b[i] = (uint8_t)(k == 3 ? 255 : any() % 3 ? 0 : any());
    was_blur(a, w, h, r, t); lv_blur(b, w, h, r, t);
    bad += far(b, a, (size_t)w * h, "blurred", r, w, h);
    for (int under = 0; under < 2; under++) for (int much = 90; much <= 255; much += 55) for (int d = -2; d <= 3; d++) {
      LvPixels p = made_up(w, h, 0), q = copy_of(&p);
      const unsigned rgb = any() & 0xFFFFFF;
      was_lay(p.rgba, a, w, h, d, d / 2, rgb, much, under); lv_lay(q.rgba, a, w, h, d, d / 2, rgb, much, under);
      bad += far(q.rgba, p.rgba, (size_t)w * h * 4, "laid", under, much, d);
      free(p.rgba); free(q.rgba); n++;
    }
    free(a); free(b); free(t);
  }
  for (int k = 0; k < 24; k++) { // (a name made smaller, and a little larger)
    const int bw = 24 + (int)(any() % 700), bh = 8 + (int)(any() % 200), x0 = (int)(any() % 9), y0 = (int)(any() % 9);
    LvPixels p = made_up(x0 + bw + (int)(any() % 9), y0 + bh + (int)(any() % 9), k & 1);
    const Down s = {.ow = p.w, .oh = p.h, .out = p.rgba};
    const float z = fminf(1.35f, fminf((EPG_W - 14) / (float)bw, (EPG_H - 14) / (float)bh));
    const int tw = (int)fmaxf(1, bw * z), th = (int)fmaxf(1, bh * z);
    uint8_t *a = calloc(EPG_W * EPG_H, 4), *b = calloc(EPG_W * EPG_H, 4);
    was_place(&s, x0, y0, bw, bh, a, EPG_W, 7, EPG_H - 7 - th, tw, th);
    if (!place(&s, x0, y0, bw, bh, b, EPG_W, 7, EPG_H - 7 - th, tw, th)) bad++;
    bad += far(b, a, EPG_W * EPG_H * 4, "placed", bw, bh, tw);
    free(a); free(b); free(p.rgba); n++;
  }
  if (bad) { printf("wide: %d of %d differ\n", bad, n); return 1; }
  printf("wide: %d pictures to the bit as they were first made\n", n);
  return 0;
}
