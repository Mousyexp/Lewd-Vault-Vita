// The picture decoder (src/media/image.c) and the shrinking it ends in (src/media/resize.c) on this PC: saved JPEG (baseline and progressive), PNG and
// WebP (lossy and lossless) come out the right size, the right way round and the right colours, at
// their own size and fitted smaller; a tall strip read as rows and as bands; a JPEG made from pixels
// reads back. Shrunk, a plain colour stays that colour, a slope stays the slope and fine lines keep their
// weight, wherever they fall. Then broken copies of every file (cut short, bytes changed) through every reader: none
// may read or write out of bounds (run it under ASan). Needs libpng, libjpeg-turbo and libwebp.
//   cc tests/image_test.c src/media/image.c src/media/resize.c -lm -lpng -lturbojpeg -ljpeg -lwebp -o image_test && ./image_test tests/image
#include "../src/media/image.h"
#include "../src/media/resize.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint8_t *slurp(const char *dir, const char *name, size_t *n) {
  char path[512];
  snprintf(path, sizeof path, "%s/%s", dir, name);
  FILE *f = fopen(path, "rb");
  if (!f) { *n = 0; return NULL; }
  fseek(f, 0, SEEK_END);
  long len = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *b = malloc(len > 0 ? (size_t)len : 1);
  *n = b ? fread(b, 1, (size_t)len, f) : 0;
  fclose(f);
  return b;
}
static int near(int a, int b) { return abs(a - b) <= 40; }
// the colour at (fx, fy), as fractions of the picture's size, is about r, g, b
static void colour_at(const LvPixels *p, float fx, float fy, int r, int g, int b, const char *what) {
  int x = (int)(fx * p->w), y = (int)(fy * p->h);
  const uint8_t *q = p->rgba + ((size_t)y * p->w + x) * 4;
  CHECK(near(q[0], r) && near(q[1], g) && near(q[2], b), "%s: (%d,%d) of %dx%d is %d,%d,%d, not about %d,%d,%d", what, x, y, p->w, p->h, q[0], q[1], q[2], r, g, b);
}
// the four quarters: red, green / blue, white
static void quarters(const LvPixels *p, const char *what) {
  colour_at(p, 0.25f, 0.25f, 230, 20, 20, what);
  colour_at(p, 0.75f, 0.25f, 20, 200, 40, what);
  colour_at(p, 0.25f, 0.75f, 30, 40, 220, what);
  colour_at(p, 0.75f, 0.75f, 250, 250, 250, what);
}
typedef struct { int n, bad, grey_ok; int band_h; } Bands;
static int on_band(void *ctx, int k, LvPixels *px) {
  Bands *b = ctx;
  if (k != b->n) b->bad = 1;
  // (band k starts at row k * band_h of the strip, whose rows go grey in steps of 12 every 100)
  if (px->rgba && px->w > 0 && px->h > 0) {
    int row = k * b->band_h + 10, want = (row / 100) * 12;
    if (!near(px->rgba[(size_t)10 * px->w * 4 / (px->h > 10 ? 1 : 1000000)], want) && px->h > 10) b->grey_ok = 0;
  }
  free(px->rgba);
  b->n++;
  return 0;
}
static int on_band_quiet(void *ctx, int k, LvPixels *px) { (void)k; free(px->rgba); return ++*(int *)ctx > 64; }

static unsigned rs = 777;
static unsigned rnd(void) { rs = rs * 1103515245u + 12345u; return rs >> 8; }
// every reader on these bytes, whatever they are; nothing is checked but that nothing strays
static void all_readers(const uint8_t *b, size_t n) {
  LvPixels p;
  int w, h, nb = 0;
  memset(&p, 0, sizeof p); if (lv_decode(b, n, 64, 64, &p) == 0) free(p.rgba);
  memset(&p, 0, sizeof p); if (lv_decode_lowmem(b, n, 64, 64, &p) == 0) free(p.rgba);
  memset(&p, 0, sizeof p); if (lv_decode_rows(b, n, 3, 40, 64, 64, &p) == 0) free(p.rgba);
  lv_decode_bands(b, n, 32, 64, on_band_quiet, &nb);
  lv_image_size(b, n, &w, &h);
  lv_jpeg_size(b, n, &w, &h);
}

// A w x h picture whose pixels f makes, shrunk to ow x oh, with room to spare round it that must stay as it was
static uint8_t *shrunk(int w, int h, int ow, int oh, void (*f)(uint8_t *px, int x, int y, int w, int h)) {
  size_t in = (size_t)w * 4 + 12, os = (size_t)ow * 4 + 16;
  uint8_t *a = malloc(in * h), *o = malloc(os * (oh + 1)), *r = malloc((size_t)ow * oh * 4);
  memset(o, 0xA5, os * (oh + 1));
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) f(a + y * in + (size_t)x * 4, x, y, w, h);
  CHECK(lv_shrink(a, in, w, h, o, os, ow, oh) == 0, "%dx%d to %dx%d: not done", w, h, ow, oh);
  int stray = 0;
  for (int y = 0; y <= oh; y++) for (size_t k = y < oh ? (size_t)ow * 4 : 0; k < os; k++) stray += o[y * os + k] != 0xA5;
  CHECK(!stray, "%dx%d to %dx%d: %d bytes written outside it", w, h, ow, oh, stray);
  for (int y = 0; y < oh; y++) memcpy(r + (size_t)y * ow * 4, o + y * os, (size_t)ow * 4);
  free(a); free(o);
  return r;
}
static void px_plain(uint8_t *p, int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; p[0] = 201; p[1] = 7; p[2] = 118; p[3] = 255; }
static void px_slope(uint8_t *p, int x, int y, int w, int h) { p[0] = (uint8_t)(x * 200 / (w - 1) + 20); p[1] = (uint8_t)(y * 200 / (h - 1) + 20); p[2] = 0; p[3] = 255; }
static void px_noise(uint8_t *p, int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; unsigned v = rnd(); p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(64 + (v >> 16) % 128); p[3] = 255; }
static void px_lines(uint8_t *p, int x, int y, int w, int h) { (void)y; (void)w; (void)h; p[0] = p[1] = p[2] = x % 20 == 7 ? 0 : 255; p[3] = 255; } // (a black line a pixel wide every twenty)
static void shrinking(void) {
  static const int S[][4] = {{160, 120, 160, 120}, {160, 120, 159, 119}, {1920, 40, 960, 20}, {300, 300, 168, 168}, {1000, 37, 333, 37}, {37, 1000, 37, 111}, {640, 360, 236, 133}, {5, 5, 1, 1}, {1, 9, 1, 2}, {2000, 3, 7, 3}};
  for (unsigned k = 0; k < sizeof S / sizeof *S; k++) {
    int w = S[k][0], h = S[k][1], ow = S[k][2], oh = S[k][3], off = 0;
    uint8_t *o = shrunk(w, h, ow, oh, px_plain);
    for (int i = 0; i < ow * oh; i++) off += o[i * 4] != 201 || o[i * 4 + 1] != 7 || o[i * 4 + 2] != 118 || o[i * 4 + 3] != 255;
    CHECK(!off, "%dx%d to %dx%d: %d pixels of a plain colour aren't it", w, h, ow, oh, off);
    free(o);
    if (ow < 20 || oh < 20) continue;
    o = shrunk(w, h, ow, oh, px_slope); // (not shifted: each new pixel is what the slope is at its middle)
    int most = 0;
    for (int y = 3; y < oh - 3; y++) for (int x = 3; x < ow - 3; x++) {
      float sx = ((x + 0.5f) * w / ow - 0.5f) * 200 / (w - 1) + 19.5f, sy = ((y + 0.5f) * h / oh - 0.5f) * 200 / (h - 1) + 19.5f;
      int dx = abs(o[(y * ow + x) * 4] - (int)(sx + 0.5f)), dy = abs(o[(y * ow + x) * 4 + 1] - (int)(sy + 0.5f));
      if (dx > most) most = dx;
      if (dy > most) most = dy;
    }
    CHECK(most <= 2, "%dx%d to %dx%d: a slope is off by %d", w, h, ow, oh, most);
    free(o);
  }
  // (its own size: itself, to the last bit)
  unsigned was = rs;
  uint8_t *o = shrunk(61, 43, 61, 43, px_noise), px[4];
  int off = 0;
  rs = was;
  for (int i = 0; i < 61 * 43; i++) { px_noise(px, 0, 0, 0, 0); off += memcmp(px, o + i * 4, 4) != 0; }
  CHECK(!off, "at its own size, %d pixels changed", off);
  free(o);
  // (lines a pixel wide, at 0.85 of the size: each as dark as the next, wherever it falls between the new pixels)
  o = shrunk(400, 30, 340, 26, px_lines);
  float least = 1e9f, most = 0;
  for (int l = 1; l < 19; l++) {
    float ink = 0, at = (l * 20 + 7.5f) * 340 / 400;
    for (int x = (int)at - 5; x <= (int)at + 5; x++) ink += 255 - o[(13 * 340 + x) * 4];
    if (ink < least) least = ink;
    if (ink > most) most = ink;
  }
  CHECK(most - least < 40 && least > 190 && most < 245, "lines weigh %.0f to %.0f of 217", (double)least, (double)most);
  free(o);
}
// How far an encoded picture of thin red and blue lines is off, its colour kept whole (card) or at half the size
static long line_colours(int card) {
  LvPixels p = {.w = 64, .h = 64, .rgba = malloc(64 * 64 * 4)}, q = {0};
  for (int k = 0; k < 64 * 64; k++) { int x = k % 64; uint8_t c[4] = {x % 4 < 2 ? 220 : 30, 40, x % 4 < 2 ? 30 : 220, 255}; memcpy(p.rgba + k * 4, c, 4); }
  size_t n = 0;
  uint8_t *j = card ? lv_encode_card(&p, &n) : lv_encode_jpeg(&p, 88, &n);
  long off = -1;
  if (j && lv_decode(j, n, 64, 64, &q) == 0 && q.w == 64 && q.h == 64) { off = 0; for (int k = 0; k < 64 * 64 * 4; k++) off += abs(p.rgba[k] - q.rgba[k]); off /= 64 * 64; }
  free(j); free(q.rgba); free(p.rgba);
  return off;
}

int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : "tests/image";
  int iters = argc > 2 ? atoi(argv[2]) : 600;
  const char *pics[] = {"quarters.jpg", "quarters_prog.jpg", "quarters.png", "quarters_alpha.png", "quarters.webp", "quarters_lossless.webp", "quarters_anim.webp"}; // (the last moves: its first frame)
  for (int k = 0; k < 7; k++) {
    size_t n;
    uint8_t *b = slurp(dir, pics[k], &n);
    CHECK(b && n, "%s: not read", pics[k]);
    if (!b) continue;
    int w = 0, h = 0;
    CHECK(lv_image_size(b, n, &w, &h) && w == 160 && h == 120, "%s: size %dx%d, not 160x120", pics[k], w, h);
    LvPixels p = {0};
    CHECK(lv_decode(b, n, 1000, 1000, &p) == 0 && p.w == 160 && p.h == 120, "%s: whole: %dx%d (never larger than itself)", pics[k], p.w, p.h);
    if (p.rgba) quarters(&p, pics[k]);
    // a JPEG of it reads back the same
    if (k == 2 && p.rgba) {
      size_t jn = 0;
      uint8_t *j = lv_encode_jpeg(&p, 90, &jn);
      LvPixels q = {0};
      CHECK(j && lv_jpeg_size(j, jn, &w, &h) && w == 160 && h == 120, "encoded JPEG: %dx%d", w, h);
      CHECK(j && lv_decode(j, jn, 1000, 1000, &q) == 0, "encoded JPEG: doesn't decode");
      if (q.rgba) quarters(&q, "encoded JPEG");
      free(q.rgba); free(j);
    }
    free(p.rgba);
    memset(&p, 0, sizeof p);
    CHECK(lv_decode(b, n, 40, 40, &p) == 0 && p.w <= 40 && p.h <= 40 && p.w >= 38 && p.h >= 28, "%s: fitted in 40x40: %dx%d", pics[k], p.w, p.h);
    if (p.rgba) quarters(&p, pics[k]);
    free(p.rgba);
    memset(&p, 0, sizeof p);
    CHECK(lv_decode_lowmem(b, n, 80, 80, &p) == 0 && p.w <= 80 && p.h <= 80 && p.w >= 78, "%s: lowmem in 80x80: %dx%d", pics[k], p.w, p.h);
    if (p.rgba) quarters(&p, pics[k]);
    free(p.rgba);
    free(b);
  }
  { size_t n; // (as grey alone, one byte each: the icons)
    int w = 0, h = 0;
    uint8_t *b = slurp(dir, "strip.png", &n), *g = b ? lv_decode_grey(b, n, &w, &h) : NULL;
    LvPixels p = {0};
    CHECK(g && lv_decode(b, n, 4000, 4000, &p) == 0 && p.w == w && p.h == h, "grey: %dx%d, not %dx%d", w, h, p.w, p.h);
    int off = 0;
    for (long i = 0; g && p.rgba && i < (long)w * h; i++) if (abs(g[i] - p.rgba[i * 4]) > 1) off++;
    CHECK(!off, "grey: %d pixels unlike the picture's", off);
    for (size_t cut = 0; b && cut < n; cut += n / 7 + 1) { int cw, ch; free(lv_decode_grey(b, cut, &cw, &ch)); } // (cut short: nothing, or what's there)
    free(p.rgba); free(g); free(b);
  }
  shrinking();
  { long card = line_colours(1), half = line_colours(0);
    CHECK(card >= 0 && half > 0 && card * 5 < half, "thin coloured lines are off by %ld kept whole, %ld at half the size", card, half); }
  // the tall strip: rows 500 to 700 (greys 60 then 72), and bands of 300 rows
  const char *strips[] = {"strip.jpg", "strip.png"};
  for (int k = 0; k < 2; k++) {
    size_t n;
    uint8_t *b = slurp(dir, strips[k], &n);
    CHECK(b && n, "%s: not read", strips[k]);
    if (!b) continue;
    LvPixels p = {0};
    CHECK(lv_decode_rows(b, n, 500, 700, 64, 1000, &p) == 0 && p.w == 64 && p.h == 200, "%s: rows 500-700: %dx%d", strips[k], p.w, p.h);
    if (p.rgba && p.h == 200) { colour_at(&p, 0.5f, 0.2f, 60, 60, 60, strips[k]); colour_at(&p, 0.5f, 0.8f, 72, 72, 72, strips[k]); }
    free(p.rgba);
    Bands bd = {0, 0, 1, 300};
    int got = lv_decode_bands(b, n, 300, 64, on_band, &bd);
    CHECK(got == 7 && bd.n == 7 && !bd.bad, "%s: bands of 300: %d (%d called), not 7", strips[k], got, bd.n);
    CHECK(bd.grey_ok, "%s: a band's rows aren't its own", strips[k]);
    free(b);
  }
  // broken copies through every reader
  const char *all[] = {"quarters.jpg", "quarters_prog.jpg", "quarters.png", "quarters_alpha.png", "quarters.webp", "quarters_lossless.webp", "quarters_anim.webp", "strip.jpg", "strip.png"};
  for (int k = 0; k < 9; k++) {
    size_t n;
    uint8_t *b = slurp(dir, all[k], &n);
    if (!b) continue;
    for (size_t cut = 0; cut < n; cut += n > 300 ? n / 300 : 1) all_readers(b, cut);
    uint8_t *c = malloc(n);
    for (int it = 0; it < iters; it++) {
      memcpy(c, b, n);
      int changes = 1 + rnd() % 6;
      for (int j = 0; j < changes; j++) { size_t at = rnd() % n; c[at] = rnd() % 2 ? (uint8_t)rnd() : (uint8_t)(c[at] ^ (1u << (rnd() % 8))); }
      all_readers(c, n);
    }
    free(c);
    free(b);
  }
  if (fails) { printf("image: %d failed\n", fails); return 1; }
  printf("image: all passed\n");
  return 0;
}
