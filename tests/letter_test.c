// A show's logo made to fit a banner (src/media/mark.c) and the names lettered for shows that have none (src/media/letter.c),
// on this PC. Logos made up here, as PNGs (plain, interlaced, with a palette) and WebPs: trimmed to their letters, at the left and
// the foot, their colours kept, dark ones given a light rim, posters and next to nothing refused. Then every face lettering short,
// long and impossible names: inside the picture, readable in size, the same each time; a font that's broken; and all of it with
// files cut short and bytes changed (run it under ASan). Needs libpng, libwebp and FreeType.
//   cc -I/usr/include/freetype2 tests/letter_test.c src/media/mark.c src/media/letter.c -lpng -lwebp -lfreetype -lm -o letter_test && ./letter_test tools/fonts/letters
#include "../src/media/mark.h"
#include "../src/media/letter.h"
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <webp/encode.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { uint8_t *b; size_t n; } Buf;
static void put_(png_structp p, png_bytep d, png_size_t n) { Buf *o = png_get_io_ptr(p); o->b = realloc(o->b, o->n + n); memcpy(o->b + o->n, d, n); o->n += n; }
static void flush_(png_structp p) { (void)p; }
static Buf png_of(const uint8_t *px, int w, int h, int laced, int alpha) {
  Buf o = {0};
  png_structp p = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
  png_infop i = png_create_info_struct(p);
  png_set_write_fn(p, &o, put_, flush_);
  png_set_IHDR(p, i, (png_uint_32)w, (png_uint_32)h, 8, alpha ? PNG_COLOR_TYPE_RGBA : PNG_COLOR_TYPE_RGB, laced ? PNG_INTERLACE_ADAM7 : PNG_INTERLACE_NONE, 0, 0);
  png_write_info(p, i);
  if (!alpha) png_set_filler(p, 0, PNG_FILLER_AFTER);
  png_bytep *rows = malloc((size_t)h * sizeof *rows);
  for (int y = 0; y < h; y++) rows[y] = (png_bytep)px + (size_t)y * w * 4;
  png_write_image(p, rows);
  png_write_end(p, i);
  png_destroy_write_struct(&p, &i);
  free(rows);
  return o;
}
static Buf webp_of(const uint8_t *px, int w, int h) { Buf o = {0}; uint8_t *b = NULL; o.n = WebPEncodeLosslessRGBA(px, w, h, w * 4, &b); o.b = malloc(o.n); memcpy(o.b, b, o.n); WebPFree(b); return o; }
// A made-up logo: bars for letters, in the middle of a picture that's clear elsewhere
static uint8_t *logo(int w, int h, int x0, int y0, int x1, int y1, unsigned rgb) {
  uint8_t *p = calloc((size_t)w * h, 4);
  for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) if ((x - x0) / 12 % 2 == 0 || y - y0 < 10) {
    uint8_t *d = p + ((size_t)y * w + x) * 4;
    d[0] = (uint8_t)(rgb >> 16); d[1] = (uint8_t)(rgb >> 8); d[2] = (uint8_t)rgb; d[3] = 255;
  }
  return p;
}
static void sum(const LvPixels *o, unsigned *r, unsigned *g, unsigned *b, unsigned *light) { // (the mean colour where it's solid; light: how many pixels are nearly white)
  unsigned long long s[3] = {0}, n = 0; *light = 0;
  for (size_t k = 0; k < (size_t)o->w * o->h; k++) { const uint8_t *d = o->rgba + k * 4; if (d[3] < 250) continue; n++; for (int c = 0; c < 3; c++) s[c] += d[c]; *light += d[0] > 200 && d[1] > 200 && d[2] > 200; }
  if (!n) n = 1;
  *r = (unsigned)(s[0] / n); *g = (unsigned)(s[1] / n); *b = (unsigned)(s[2] / n);
}
static void marks(void) {
  enum { W = 448, H = 118 };
  for (int how = 0; how < 3; how++) { // (PNG, interlaced PNG, WebP: the same comes out)
    uint8_t *p = logo(900, 500, 200, 150, 800, 300, 0xE04080);
    Buf f = how == 2 ? webp_of(p, 900, 500) : png_of(p, 900, 500, how, 1);
    LvPixels o = {0};
    CHECK(lv_mark(f.b, f.n, W, H, &o) == 0 && o.w == W && o.h == H && o.rgba, "a logo, %d", how);
    if (o.rgba) {
      int x, y, w, h; unsigned r, g, b, l;
      lv_mark_box(&o, &x, &y, &w, &h);
      CHECK(x <= 14 && y + h >= H - 14 && y + h <= H && x + w <= W, "at its left and foot: %d %d %d %d", x, y, w, h);
      CHECK(w > 380 && abs(w * 150 - h * 600) < 600 * 26, "as large as fits, its shape kept: %d x %d", w, h);
      sum(&o, &r, &g, &b, &l);
      CHECK(abs((int)r - 0xE0) < 12 && abs((int)g - 0x40) < 14 && abs((int)b - 0x80) < 12, "its colour: %u %u %u", r, g, b);
      int clear = 0; for (int k = 0; k < W; k++) clear += o.rgba[k * 4 + 3] == 0;
      CHECK(clear == W, "clear at its rim: %d", clear);
    }
    free(o.rgba); free(f.b); free(p);
  }
  { // (a dark one gets a light rim; a light one none)
    unsigned r, g, b, dark, pale;
    uint8_t *p = logo(600, 200, 20, 20, 580, 180, 0x100C14), *q = logo(600, 200, 20, 20, 580, 180, 0xC09040);
    Buf f = png_of(p, 600, 200, 0, 1), k = png_of(q, 600, 200, 0, 1);
    LvPixels o = {0}, e = {0};
    CHECK(lv_mark(f.b, f.n, W, H, &o) == 0 && lv_mark(k.b, k.n, W, H, &e) == 0, "dark and light");
    if (o.rgba && e.rgba) {
      sum(&o, &r, &g, &b, &dark); sum(&e, &r, &g, &b, &pale);
      unsigned rim = 0; for (size_t i = 0; i < (size_t)W * H; i++) { const uint8_t *d = o.rgba + i * 4; rim += d[3] > 60 && d[0] + d[1] + d[2] > 480; }
      CHECK(rim > 1500 && pale == 0, "a rim round the dark one alone: %u, %u", rim, pale);
    }
    free(o.rgba); free(e.rgba); free(f.b); free(k.b); free(p); free(q);
  }
  { // (a picture that's nowhere clear, one with a speck, and one with nothing)
    LvPixels o = {0};
    uint8_t *p = malloc(300 * 200 * 4); for (int k = 0; k < 300 * 200 * 4; k++) p[k] = (uint8_t)(k * 7);
    Buf f = png_of(p, 300, 200, 0, 0);
    CHECK(lv_mark(f.b, f.n, W, H, &o) != 0 && !o.rgba, "a photo is no logo"); free(f.b);
    for (int k = 0; k < 300 * 200; k++) p[k * 4 + 3] = 255;
    f = png_of(p, 300, 200, 0, 1); CHECK(lv_mark(f.b, f.n, W, H, &o) != 0 && !o.rgba, "one with an alpha that's all there"); free(f.b);
    memset(p, 0, 300 * 200 * 4); f = png_of(p, 300, 200, 0, 1); CHECK(lv_mark(f.b, f.n, W, H, &o) != 0 && !o.rgba, "nothing on it"); free(f.b);
    p[(100 * 300 + 150) * 4 + 3] = 255; f = png_of(p, 300, 200, 0, 1); CHECK(lv_mark(f.b, f.n, W, H, &o) != 0 && !o.rgba, "a speck"); free(f.b); free(p);
    CHECK(lv_mark((const uint8_t *)"<html>", 6, W, H, &o) != 0 && !o.rgba, "a page"); CHECK(lv_mark(NULL, 0, W, H, &o) != 0 && !o.rgba, "no file");
  }
  // (cut short, bytes changed: refused or drawn, never past an end)
  uint8_t *p = logo(320, 160, 20, 20, 300, 140, 0x30A0E0);
  for (int how = 0; how < 3; how++) {
    Buf f = how == 2 ? webp_of(p, 320, 160) : png_of(p, 320, 160, how, 1);
    unsigned s = 77;
    for (int go = 0; go < 260; go++) {
      const size_t n = go < 60 ? f.n * (size_t)go / 60 : f.n;
      uint8_t *c = malloc(n + 1); memcpy(c, f.b, n);
      if (go >= 60) for (int k = 0; k < 1 + go % 5 && n; k++) { s = s * 1103515245u + 12345; c[(s >> 8) % n] = (uint8_t)(s >> 3); }
      LvPixels o = {0}; lv_mark(c, n, W, H, &o); free(o.rgba); free(c);
    }
    free(f.b);
  }
  free(p);
}
static void tints(void) {
  uint8_t *p = malloc(64 * 48 * 4);
  for (int k = 0; k < 64 * 48; k++) { const int blue = k % 64 > 40; p[k * 4] = blue ? 20 : 90; p[k * 4 + 1] = blue ? 60 : 88; p[k * 4 + 2] = blue ? 200 : 92; p[k * 4 + 3] = 255; }
  const unsigned t = lv_tint_of(p, 64, 48, 0x123456);
  CHECK((t & 255) > (t >> 16 & 255) + 60 && (t & 255) > 180, "the blue of it, bright: %06x", t);
  for (int k = 0; k < 64 * 48; k++) p[k * 4] = p[k * 4 + 1] = p[k * 4 + 2] = (uint8_t)(k % 64 * 3);
  CHECK(lv_tint_of(p, 64, 48, 0x123456) == 0x123456, "grey has none");
  free(p);
}
static Buf file_of(const char *dir, const char *name) {
  char path[400]; Buf o = {0};
  snprintf(path, sizeof path, "%s/%s.ttf", dir, name);
  FILE *f = fopen(path, "rb");
  if (!f) return o;
  o.b = malloc(100000); o.n = fread(o.b, 1, 100000, f); fclose(f);
  return o;
}
static void letters(const char *dir) {
  static const char *const NAME[] = {"Sora", "The Hill Road", "Kaze no Tani: Yoake Mae no Uta", "A Very Long Name of a Show That Goes on and on: The Animation 2nd Season", "Ao!? x Kuro's (R-18) & \"2.5\"", "I", "SSIS-100", "Himari Aoki, Rin Mori: ABC-123"};
  static const int SIZE[][2] = {{448, 118}, {288, 100}};
  for (int s = 0; s < LV_LETTER_STYLES; s++) {
    CHECK(lv_letter_font(s) != NULL, "a face for style %d", s);
    Buf f = file_of(dir, lv_letter_font(s));
    CHECK(f.n > 5000 && f.n < 80 * 1024, "its file, of a size the app reads whole: %s, %zu", lv_letter_font(s), f.n);
    for (size_t k = 0; f.n && k < sizeof NAME / sizeof *NAME; k++) for (int z = 0; z < 2; z++) {
      LvPixels o = {0}, e = {0};
      const int w = SIZE[z][0], h = SIZE[z][1], r = lv_letter(f.b, f.n, s, NAME[k], 0xFF80C0, w, h, &o);
      if (k != 3) CHECK(r == 0, "%s letters \"%s\" in %d x %d", lv_letter_font(s), NAME[k], w, h);
      if (r) { CHECK(!o.rgba, "nothing's left of what didn't work"); continue; }
      int x, y, bw, bh;
      lv_mark_box(&o, &x, &y, &bw, &bh);
      CHECK(o.w == w && o.h == h && x >= 0 && y >= 0 && x + bw <= w && y + bh <= h && bh > 22 && x < 20 && y + bh > h - 24, "%s \"%s\": inside, at its left and foot: %d %d %d %d of %d x %d", lv_letter_font(s), NAME[k], x, y, bw, bh, w, h);
      int edge = 0; for (int j = 0; j < h; j++) edge += o.rgba[((size_t)j * w + w - 1) * 4 + 3] > 40; // (nothing cut off at its right)
      CHECK(!edge, "%s \"%s\" ends before the edge", lv_letter_font(s), NAME[k]);
      if (k < 2) { CHECK(lv_letter(f.b, f.n, s, NAME[k], 0xFF80C0, w, h, &e) == 0 && !memcmp(o.rgba, e.rgba, (size_t)w * h * 4), "the same each time"); free(e.rgba); }
      free(o.rgba);
    }
    LvPixels o = {0};
    CHECK(lv_letter(f.b, f.n, s, "\xe9\xa2\xa8\xe3\x81\xae\xe8\xb0\xb7", 0xFFFFFF, 448, 118, &o) != 0 && !o.rgba, "no Japanese in %s", lv_letter_font(s));
    CHECK(lv_letter(f.b, f.n, s, "", 0xFFFFFF, 448, 118, &o) != 0 && !o.rgba, "no name");
    if (s < 3) { // (a font that's damaged)
      unsigned q = 5;
      for (int go = 0; go < 60; go++) {
        const size_t n = go < 20 ? f.n * (size_t)go / 20 : f.n;
        uint8_t *c = malloc(n + 1); memcpy(c, f.b, n);
        if (go >= 20) for (int k = 0; k < 6; k++) { q = q * 1103515245u + 12345; c[(q >> 8) % n] = (uint8_t)(q >> 3); }
        lv_letter(c, n, s, "The Hill Road", 0x80FF80, 448, 118, &o); free(o.rgba); o.rgba = NULL; free(c);
      }
    }
    free(f.b);
  }
  CHECK(!lv_letter_font(-1) && !lv_letter_font(LV_LETTER_STYLES), "no face beyond the last");
  int seen[LV_LETTER_STYLES] = {0}, kinds = 0; // (shows told apart by their names; one's always the same)
  char n[40];
  for (int k = 0; k < 400; k++) { snprintf(n, sizeof n, "Made-up show %d", k); const int s = lv_letter_style(k & 1 ? "Fantasy, Elf" : "Romance", n); CHECK(s >= 0 && s < LV_LETTER_STYLES && s == lv_letter_style(k & 1 ? "Fantasy, Elf" : "Romance", n), "a style: %d", s); if (s >= 0 && s < LV_LETTER_STYLES) seen[s] = 1; }
  for (int s = 0; s < LV_LETTER_STYLES; s++) kinds += seen[s];
  CHECK(kinds >= 5, "more than a few looks: %d", kinds);
  char a[100], b[100];
  lv_letter_split("Kaze no Tani: Yoake", a, sizeof a, b, sizeof b); CHECK(!strcmp(a, "Kaze no Tani") && !strcmp(b, "Yoake"), "\"%s\" / \"%s\"", a, b);
  lv_letter_split("Sora", a, sizeof a, b, sizeof b); CHECK(!strcmp(a, "Sora") && !b[0], "\"%s\" / \"%s\"", a, b);
}
int main(int argc, char **argv) {
  marks(); tints(); letters(argc > 1 ? argv[1] : "tools/fonts/letters");
  printf(fails ? "letters: %d FAILED\n" : "logos and letters: all good\n", fails);
  return fails != 0;
}
