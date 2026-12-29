// Video lengths and sizes from headers (src/core/mediainfo.c): MP4 with its moov at the end and at the front,
// WebM; and broken copies (cut short, bytes changed) without crashing.
#include "../src/core/mediainfo.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int fails;
static void near(const char *what, double got, double want) {
  if (fabs(got - want) > 0.1) { printf("FAIL %s: %.3f, not %.3f\n", what, got, want); fails++; }
}
static unsigned char *slurp(const char *p, size_t *n) {
  FILE *f = fopen(p, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); rewind(f);
  unsigned char *b = malloc(*n);
  if (fread(b, 1, *n, f) != *n) { free(b); b = NULL; }
  fclose(f);
  return b;
}
// (as a site gives it: any part of the file, and how often it's asked)
typedef struct { const unsigned char *b; size_t n; int asked; } Site;
static long site_read(void *u, int64_t at, void *b, size_t n) {
  Site *s = u;
  s->asked++;
  if (at >= (int64_t)s->n) return -1;
  if (n > s->n - (size_t)at) n = s->n - (size_t)at;
  memcpy(b, s->b + at, n);
  return (long)n;
}
static void from_afar(const char *what, const unsigned char *b, size_t n, int most) {
  LvMedia near_, far_;
  Site s = {b, n, 0};
  lv_media_facts_mem(b, n, &near_); lv_media_facts_far(site_read, &s, &far_);
  if (near_.w != far_.w || near_.h != far_.h || fabs(near_.secs - far_.secs) > 0.001 || s.asked > most) { printf("FAIL %s from afar: %dx%d, %.2f s, asked %d times\n", what, far_.w, far_.h, far_.secs, s.asked); fails++; }
}
static size_t box(unsigned char *o, const char *is, const void *in, size_t n) { const size_t all = n + 8; o[0] = (unsigned char)(all >> 24); o[1] = (unsigned char)(all >> 16); o[2] = (unsigned char)(all >> 8); o[3] = (unsigned char)all; memcpy(o + 4, is, 4); if (in) memmove(o + 8, in, n); return all; }
// (half an hour's MP4: its sound's track first, its tables 300 KB long, and all of it behind the pictures)
static void long_one(void) {
  static unsigned char f[2u << 20], a[1u << 20], t[700000], v[4096], x[256];
  size_t n, m = 0, k;
  memset(x, 0, sizeof x); x[14] = 3; x[15] = 232; x[17] = 27; x[18] = 119; x[19] = 64; // (1000 a second, 1800000 of them)
  m += box(a, "mvhd", x, 100);
  for (int video = 0; video < 2; video++) {
    unsigned char *o = video ? v : t;
    memset(x, 0, sizeof x); if (video) { x[76] = 7; x[77] = 128; x[80] = 4; x[81] = 56; } // (1920 x 1080)
    k = box(o, "tkhd", x, 84);
    unsigned char d[128]; memset(x, 0, sizeof x); x[20] = 0x4A; x[21] = 0xB3; size_t dn = box(d, "mdhd", x, 24); // ("rus")
    memset(x, 0, sizeof x); memcpy(x + 8, video ? "vide" : "soun", 4); dn += box(d + dn, "hdlr", x, 24);
    if (!video) { const size_t at = k; memcpy(o + at + 8, d, dn); memset(o + at + 8 + dn, 0, 300000); box(o + at + 8 + dn, "minf", NULL, 300000 - 8); k += box(o + at, "mdia", NULL, dn + 300000); }
    else k += box(o + k, "mdia", d, dn);
    memmove(a + m + 8, o, k); m += box(a + m, "trak", NULL, k);
  }
  n = box(f, "ftyp", "isom0000", 8); n += box(f + n, "mdat", NULL, 1000000); n += box(f + n, "moov", a, m);
  LvMedia got; lv_media_facts_mem(f, n, &got);
  near("a long one", got.secs, 1800); near("its width", got.w, 1920); near("its height", got.h, 1080);
  from_afar("a long one", f, n, 3);
  if (strcmp(got.lang, "rus") || !lv_lang_dub(got.lang) || lv_lang_dub("jpn") || lv_lang_dub("eng") || lv_lang_dub("") || !lv_lang_japanese("ja") || !lv_lang_japanese("ja-JP") || !lv_lang_japanese("jpn") || lv_lang_japanese("jav")) { printf("FAIL its sound's language: %s\n", got.lang); fails++; }
}
int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : "tests/media";
  const char *names[] = {"tail.mp4", "front.mp4", "short.webm"};
  double want[] = {3.5, 3.5, 12.25};
  LvMedia m;
  for (int k = 0; k < 3; k++) {
    char p[512]; snprintf(p, sizeof p, "%s/%s", dir, names[k]);
    lv_media_facts_file(p, &m); near(names[k], m.secs, want[k]);
    size_t n; unsigned char *b = slurp(p, &n);
    if (!b) { printf("FAIL %s: not read\n", p); fails++; continue; }
    lv_media_facts_mem(b, n, &m); near(names[k], m.secs, want[k]);
    from_afar(names[k], b, n, 3);
    // (broken: every length cut short, and bytes changed here and there; any answer, but no crash)
    for (size_t cut = 0; cut < n; cut += 1 + cut / 7) lv_media_facts_mem(b, cut, &m);
    srand(7);
    for (int r = 0; r < 2000; r++) {
      unsigned char *c = malloc(n); memcpy(c, b, n);
      for (int x = 0; x < 4; x++) c[rand() % n] = (unsigned char)rand();
      lv_media_facts_mem(c, n, &m);
      if (r % 10 == 0) { Site s = {c, n, 0}; lv_media_facts_far(site_read, &s, &m); }
      free(c);
    }
    free(b);
  }
  long_one();
  near("missing", lv_media_facts_file("/nonexistent/file.mp4", &m), 0);
  // (more of them, with their sizes: NAME SECONDS WIDTH HEIGHT)
  for (int k = 2; k + 3 < argc; k += 4) { lv_media_facts_file(argv[k], &m); near(argv[k], m.secs, atof(argv[k + 1])); near(argv[k], m.w, atof(argv[k + 2])); near(argv[k], m.h, atof(argv[k + 3])); }
  printf(fails ? "mediainfo: %d failed\n" : "mediainfo: ok\n", fails);
  return fails != 0;
}
