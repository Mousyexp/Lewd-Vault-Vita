// The picture decoder (src/media/image.c) on this PC: saved JPEG (baseline and progressive), PNG and
// WebP (lossy and lossless) come out the right size, the right way round and the right colours, at
// their own size and fitted smaller; a tall strip read as rows and as bands; a JPEG made from pixels
// reads back. Then broken copies of every file (cut short, bytes changed) through every reader: none
// may read or write out of bounds (run it under ASan). Needs libpng, libjpeg-turbo and libwebp.
//   cc tests/image_test.c src/media/image.c -lpng -lturbojpeg -ljpeg -lwebp -o image_test && ./image_test tests/image
#include "../src/media/image.h"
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

int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : "tests/image";
  int iters = argc > 2 ? atoi(argv[2]) : 600;
  const char *pics[] = {"quarters.jpg", "quarters_prog.jpg", "quarters.png", "quarters_alpha.png", "quarters.webp", "quarters_lossless.webp"};
  for (int k = 0; k < 6; k++) {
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
  const char *all[] = {"quarters.jpg", "quarters_prog.jpg", "quarters.png", "quarters_alpha.png", "quarters.webp", "quarters_lossless.webp", "strip.jpg", "strip.png"};
  for (int k = 0; k < 8; k++) {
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
