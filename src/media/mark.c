#include "mark.h"
#include "four.h"
#include "../core/quick.h"
#include <png.h>
#include <stdlib.h>
#include <string.h>
#include <webp/decode.h>

// ---------- planes and colours ----------
// (a sum of `all` of them divided, by a multiplication: to the last bit as long as `all` is below 256)
#define OVER(all) ((1u << 24) / (unsigned)(all) + 1)
static void blur_across(const uint8_t *restrict s, uint8_t *restrict d, int n, int r, unsigned over) {
  unsigned sum = 0;
  for (int k = 0; k <= r && k < n; k++) sum += s[k];
  for (int k = 0; k < n; k++) {
    d[k] = (uint8_t)(sum * over >> 24);
    if (k + r + 1 < n) sum += s[k + r + 1];
    if (k >= r) sum -= s[k - r];
  }
}
// (down: every column's sum kept, and gone through a row at a time, as they lie in memory)
static void blur_down(const uint8_t *restrict s, uint8_t *restrict d, int w, int h, int r, unsigned over, uint16_t *restrict sum) {
  memset(sum, 0, (size_t)w * sizeof *sum);
  for (int y = 0; y <= r && y < h; y++) for (int x = 0; x < w; x++) sum[x] = (uint16_t)(sum[x] + s[(size_t)y * w + x]);
  for (int y = 0; y < h; y++) {
    uint8_t *restrict to = d + (size_t)y * w;
    for (int x = 0; x < w; x++) to[x] = (uint8_t)(sum[x] * over >> 24);
    if (y + r + 1 < h) { const uint8_t *restrict in = s + (size_t)(y + r + 1) * w; for (int x = 0; x < w; x++) sum[x] = (uint16_t)(sum[x] + in[x]); }
    if (y >= r) { const uint8_t *restrict out = s + (size_t)(y - r) * w; for (int x = 0; x < w; x++) sum[x] = (uint16_t)(sum[x] - out[x]); }
  }
}
void lv_blur(uint8_t *a, int w, int h, int r, uint8_t *tmp) {
  enum { WIDEST = 1024 };
  uint16_t sum[WIDEST];
  if (r < 1 || r > 127 || w > WIDEST) return; // (a name's 448 wide, and blurred by three at most)
  const unsigned over = OVER(2 * r + 1);
  for (int pass = 0; pass < 3; pass++) {
    for (int y = 0; y < h; y++) blur_across(a + (size_t)y * w, tmp + (size_t)y * w, w, r, over);
    blur_down(tmp, a, w, h, r, over, sum);
  }
}
void lv_lay(uint8_t *px, const uint8_t *a, int w, int h, int dx, int dy, unsigned rgb, int much, int under) {
  const int c[3] = {(int)(rgb >> 16 & 255), (int)(rgb >> 8 & 255), (int)(rgb & 255)}, from = dx > 0 ? dx : 0, to = dx < 0 ? w + dx : w;
  for (int y = 0; y < h; y++) {
    const int sy = y - dy;
    if (sy < 0 || sy >= h) continue;
    const uint8_t *s = a + (size_t)sy * w - dx;
    uint8_t *d = px + ((size_t)y * w + from) * 4;
    for (int x = from; x < to; x++, d += 4) {
      if (!s[x]) continue; // (most of it)
      const int on = s[x] * much / 255;
      if (!on) continue;
      if (under) { const int room = 255 - d[3], add = on * room / 255; if (!add) continue; for (int k = 0; k < 3; k++) d[k] = (uint8_t)(d[k] + c[k] * add / 255); d[3] = (uint8_t)(d[3] + add); }
      else if (on == 255) { for (int k = 0; k < 3; k++) d[k] = (uint8_t)c[k]; d[3] = 255; }
      else { for (int k = 0; k < 3; k++) d[k] = (uint8_t)((c[k] * on + d[k] * (255 - on)) / 255); d[3] = (uint8_t)(on + d[3] * (255 - on) / 255); }
    }
  }
}
void lv_unpremultiply(uint8_t *px, size_t n) {
  for (size_t k = 0; k < n; k++, px += 4) {
    const int a = px[3];
    if (a == 0 || a == 255) continue;
    for (int c = 0; c < 3; c++) { const int v = (px[c] * 255 + a / 2) / a; px[c] = (uint8_t)(v > 255 ? 255 : v); }
  }
}
unsigned lv_tint_of(const uint8_t *px, int w, int h, unsigned none) {
  float much[24] = {0}, sum[24][3] = {{0}}, all = 0;
  for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4) {
    const uint8_t *p = px + ((size_t)y * w + x) * 4;
    const int r = p[0], g = p[1], b = p[2], hi = r > g ? r > b ? r : b : g > b ? g : b, lo = r < g ? r < b ? r : b : g < b ? g : b, d = hi - lo;
    all++;
    if (hi < 50 || d < 28) continue;
    float at = hi == r ? (g - b) / (float)d : hi == g ? 2 + (b - r) / (float)d : 4 + (r - g) / (float)d;
    if (at < 0) at += 6;
    // (skin is nearly all of some pictures, and says nothing about them)
    const int skin = r > g && g > b && at < 0.75f && d < 120 && hi > 120;
    const float m = d / 255.0f * (d / (float)hi) * (skin ? 0.12f : 1);
    const int k = (int)(at * 4) % 24;
    much[k] += m; sum[k][0] += r * m; sum[k][1] += g * m; sum[k][2] += b * m;
  }
  int best = 0;
  float top = 0;
  for (int k = 0; k < 24; k++) { const float v = much[k] + 0.6f * (much[(k + 1) % 24] + much[(k + 23) % 24]); if (v > top) { top = v; best = k; } }
  if (all < 1 || much[best] < 0.004f * all) return none;
  float c[3];
  for (int k = 0; k < 3; k++) c[k] = sum[best][k] / much[best];
  // (as bright as letters have to be, and not washed out)
  const float hi = fmaxf(c[0], fmaxf(c[1], c[2])), up = 255 / hi;
  float lo = 255;
  for (int k = 0; k < 3; k++) { c[k] *= up; lo = fminf(lo, c[k]); }
  const float pull = lo < 70 ? (70 - lo) / (255 - lo) : lo > 170 ? (170 - lo) / (255 - lo) : 0; // (toward white, or away from it)
  for (int k = 0; k < 3; k++) c[k] = fmaxf(0, fminf(255, c[k] + (255 - c[k]) * pull));
  return (unsigned)(c[0] + 0.5f) << 16 | (unsigned)(c[1] + 0.5f) << 8 | (unsigned)(c[2] + 0.5f);
}

// ---------- the picture, read a row at a time and made smaller as it is: never whole in memory ----------
typedef struct { int w, h, ow, oh, in; uint32_t *sum; uint8_t *out; } Down; // (each new pixel the average of a box of old ones, its colours times their cover)
static int down_begin(Down *s, int w, int h) {
  enum { MW = 1000, MH = 640 };
  const float k = fminf(1, fminf(MW / (float)w, MH / (float)h));
  *s = (Down){.w = w, .h = h, .ow = (int)fmaxf(1, w * k), .oh = (int)fmaxf(1, h * k)};
  s->sum = calloc((size_t)s->ow * 5, sizeof *s->sum);
  s->out = calloc((size_t)s->ow * s->oh, 4);
  return s->sum && s->out;
}
static void down_row(Down *s, const uint8_t *row) {
  const int y = s->in++, to = (int)((int64_t)y * s->oh / s->h), next = (int)((int64_t)(y + 1) * s->oh / s->h);
  for (int x = 0; x < s->w; x++, row += 4) {
    uint32_t *u = s->sum + (size_t)((int64_t)x * s->ow / s->w) * 5;
    const uint32_t a = row[3];
    u[4]++;
    if (a) { u[0] += row[0] * a; u[1] += row[1] * a; u[2] += row[2] * a; u[3] += a; }
  }
  if (next == to) return;
  uint8_t *d = s->out + (size_t)to * s->ow * 4;
  for (int x = 0; x < s->ow; x++, d += 4) {
    uint32_t *u = s->sum + (size_t)x * 5;
    if (u[4]) { for (int c = 0; c < 3; c++) d[c] = (uint8_t)(u[c] / 255 / u[4]); d[3] = (uint8_t)(u[3] / u[4]); }
    memset(u, 0, 5 * sizeof *u);
  }
}
typedef struct { const uint8_t *d; size_t n, at; } Mem;
static void mem_read(png_structp p, png_bytep o, png_size_t len) {
  Mem *m = png_get_io_ptr(p);
  if (len > m->n - m->at) png_error(p, "short");
  memcpy(o, m->d + m->at, len); m->at += len;
}
static void hush(png_structp p, png_const_charp s) { (void)p; (void)s; }
static int read_png(const uint8_t *d, size_t n, Down *s) {
  png_structp p = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, hush);
  png_infop info = p ? png_create_info_struct(p) : NULL;
  uint8_t *volatile row = NULL;
  png_bytep *volatile at = NULL;
  if (!info) { if (p) png_destroy_read_struct(&p, NULL, NULL); return 0; }
  if (setjmp(png_jmpbuf(p))) { free(row); free(at); png_destroy_read_struct(&p, &info, NULL); return 0; }
  Mem m = {d, n, 0};
  png_set_read_fn(p, &m, mem_read);
  png_read_info(p, info);
  const png_uint_32 w = png_get_image_width(p, info), h = png_get_image_height(p, info);
  const int ct = png_get_color_type(p, info), bd = png_get_bit_depth(p, info), clear = (ct & PNG_COLOR_MASK_ALPHA) || png_get_valid(p, info, PNG_INFO_tRNS), laced = png_get_interlace_type(p, info) != PNG_INTERLACE_NONE;
  if (!clear || w < 8 || h < 8 || w > 6000 || h > 6000 || (laced && w * h > 1500000)) png_error(p, "not one"); // (nothing of it is clear)
  if (bd == 16) png_set_strip_16(p);
  if (ct == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(p);
  if (ct == PNG_COLOR_TYPE_GRAY && bd < 8) png_set_expand_gray_1_2_4_to_8(p);
  if (png_get_valid(p, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(p);
  if (ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(p);
  if (laced) png_set_interlace_handling(p);
  png_read_update_info(p, info);
  if (png_get_rowbytes(p, info) != (png_size_t)w * 4 || !down_begin(s, (int)w, (int)h)) png_error(p, "memory");
  if (laced) { // (one that comes in seven goes: whole)
    row = malloc((size_t)w * h * 4);
    at = row ? malloc(h * sizeof *at) : NULL;
    if (!at) png_error(p, "memory");
    for (png_uint_32 y = 0; y < h; y++) at[y] = row + (size_t)y * w * 4;
    png_read_rows(p, at, NULL, h);
    for (int pass = 1; pass < 7; pass++) png_read_rows(p, at, NULL, h);
    for (png_uint_32 y = 0; y < h; y++) down_row(s, at[y]);
  } else {
    row = malloc((size_t)w * 4);
    if (!row) png_error(p, "memory");
    for (png_uint_32 y = 0; y < h; y++) { png_read_row(p, row, NULL); down_row(s, row); }
  }
  free(row); free(at);
  png_destroy_read_struct(&p, &info, NULL);
  return 1;
}
static int read_webp(const uint8_t *d, size_t n, Down *s) {
  WebPBitstreamFeatures f;
  if (WebPGetFeatures(d, n, &f) != VP8_STATUS_OK || !f.has_alpha || f.has_animation || f.width < 8 || f.height < 8 || (int64_t)f.width * f.height > 3000000) return 0;
  int w, h;
  uint8_t *b = WebPDecodeRGBA(d, n, &w, &h);
  const int ok = b && down_begin(s, w, h);
  for (int y = 0; ok && y < h; y++) down_row(s, b + (size_t)y * w * 4);
  WebPFree(b);
  return ok;
}

// ---------- into its place ----------
void lv_mark_box(const LvPixels *px, int *x, int *y, int *w, int *h) {
  int x0 = px->w, y0 = px->h, x1 = 0, y1 = 0;
  for (int j = 0; j < px->h; j++) for (int i = 0; i < px->w; i++) if (px->rgba[((size_t)j * px->w + i) * 4 + 3] > 40) { if (i < x0) x0 = i; if (i >= x1) x1 = i + 1; if (j < y0) y0 = j; y1 = j + 1; }
  *x = x1 ? x0 : 0; *y = x1 ? y0 : 0; *w = x1 ? x1 - x0 : 0; *h = x1 ? y1 - y0 : 0;
}
// (a box of the picture, x0 y0 bw x bh, into tw x th of `out` at x, y: averaged where it's made smaller, between its neighbours where it isn't)
static int place(const Down *s, int x0, int y0, int bw, int bh, uint8_t *out, int w, int x, int y, int tw, int th) {
  const float rx = bw / (float)tw, ry = bh / (float)th, wx = fmaxf(1, rx), wy = fmaxf(1, ry);
  // (how much each old column counts for a new one: the same in every row)
  const int most = (int)(2 * wx) + 2;
  typedef struct { int from, n; } Span;
  Span *col = malloc((size_t)tw * sizeof *col);
  float *share = malloc((size_t)tw * most * sizeof *share);
  if (!col || !share) { free(col); free(share); return 0; }
  for (int i = 0; i < tw; i++) {
    const float cx = (i + 0.5f) * rx - 0.5f;
    col[i] = (Span){(int)ceilf(cx - wx), 0};
    for (int a = col[i].from; a < cx + wx && col[i].n < most; a++) share[(size_t)i * most + col[i].n++] = 1 - fabsf(a - cx) / wx;
  }
  for (int j = 0; j < th; j++) {
    const float cy = (j + 0.5f) * ry - 0.5f;
    uint8_t *d = out + ((size_t)(y + j) * w + x) * 4;
    for (int i = 0; i < tw; i++, d += 4) {
      const float *mx = share + (size_t)i * most;
      Four v = four_all(0);
      float all = 0;
      for (int b = (int)ceilf(cy - wy); b < cy + wy; b++) {
        const float my = 1 - fabsf(b - cy) / wy;
        if (my <= 0) continue;
        const uint8_t *q = s->out + ((int64_t)(y0 + b) * s->ow + x0 + col[i].from) * 4;
        for (int k = 0, a = col[i].from; k < col[i].n; k++, a++, q += 4) {
          const float m = my * mx[k];
          if (m <= 0) continue;
          all += m;
          if (a >= 0 && b >= 0 && a < bw && b < bh) v = four_on(v, four_px(q), m);
        }
      }
      if (all > 0) four_share(d, v, all);
    }
  }
  free(col); free(share);
  return 1;
}
int lv_mark(const uint8_t *file, size_t n, int w, int h, LvPixels *out) {
  enum { RIM = 7 }; // (room round the letters, for a rim and a shadow)
  Down s = {0};
  memset(out, 0, sizeof *out);
  const int ok = n >= 16 && (!memcmp(file, "\x89PNG", 4) ? read_png(file, n, &s) : !memcmp(file, "RIFF", 4) && !memcmp(file + 8, "WEBP", 4) ? read_webp(file, n, &s) : 0);
  free(s.sum);
  if (!ok || s.in != s.h || w <= 4 * RIM || h <= 4 * RIM) { free(s.out); return -1; }
  const LvPixels all = {s.out, s.ow, s.oh};
  int x0, y0, bw, bh;
  lv_mark_box(&all, &x0, &y0, &bw, &bh);
  // (letters have gaps between them. A picture hasn't, but for its corners at most)
  size_t full = 0;
  for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) full += s.out[((size_t)(y0 + y) * s.ow + x0 + x) * 4 + 3] >= 128;
  const size_t all_ = (size_t)w * h;
  uint8_t *o = NULL, *a = NULL, *tmp = NULL, *d = NULL, *l = NULL;
  const int good = bw >= 24 && bh >= 8 && full >= 60 && full < (size_t)bw * bh * 97 / 100 && (o = calloc(all_, 4)) && (a = malloc(all_)) && (tmp = malloc(all_)) && (d = malloc(all_)) && (l = malloc(all_));
  if (!good) { free(o); free(a); free(tmp); free(d); free(l); free(s.out); return -1; }
  // as large as fits; a small one only a little larger than it is
  const float k = fminf(1.35f, fminf((w - 2 * RIM) / (float)bw, (h - 2 * RIM) / (float)bh));
  const int tw = (int)fmaxf(1, bw * k), th = (int)fmaxf(1, bh * k);
  const int laid = place(&s, x0, y0, bw, bh, o, w, RIM, h - RIM - th, tw, th);
  free(s.out);
  if (!laid) { free(o); free(a); free(tmp); free(d); free(l); return -1; }
  // dark letters on a dark page: a light rim close round them, where they're dark, and only there
  size_t dark = 0;
  for (size_t k2 = 0; k2 < all_; k2++) {
    const uint8_t *p = o + k2 * 4;
    a[k2] = l[k2] = p[3];
    d[k2] = p[3] > 40 && (p[0] * 2 + p[1] * 5 + p[2]) * 255 / p[3] < 84 * 8 ? p[3] : 0;
    dark += d[k2] != 0;
  }
  if (dark * 33 > (size_t)tw * th / 3) {
    lv_blur(d, w, h, 3, tmp); lv_blur(l, w, h, 3, tmp); // (how dark it is round about)
    lv_blur(a, w, h, 1, tmp);
    for (size_t k2 = 0; k2 < all_; k2++) {
      const float much = l[k2] > 2 ? (d[k2] / (float)l[k2] - 0.55f) / 0.25f : 0;
      a[k2] = (uint8_t)(fminf(255, a[k2] * 5) * fmaxf(0, fminf(1, much)));
    }
    lv_lay(o, a, w, h, 0, 0, 0xF4F0F6, 240, 1);
  }
  // (and a soft shadow, for a picture that's bright behind it)
  for (size_t k2 = 0; k2 < all_; k2++) a[k2] = o[k2 * 4 + 3];
  lv_blur(a, w, h, 2, tmp);
  lv_lay(o, a, w, h, 0, 2, 0x08060A, 170, 1);
  free(a); free(tmp); free(d); free(l);
  lv_unpremultiply(o, all_);
  *out = (LvPixels){o, w, h};
  return 0;
}
