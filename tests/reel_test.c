// The Library's and the Browser's moving previews as they're kept on the card (src/media/reel.c): read back they're what
// was written, encrypted or not, whatever the size of a picture; one that's cut off, damaged or somebody else's file is
// taken for none, or for a part that can't be had, never for more than it holds; and nothing's left of one given up.
#include "../src/media/reel.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int bad;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); bad = 1; } } while (0)
static char path[600], part[610];
static int there(const char *p) { return access(p, F_OK) == 0; }
static size_t size_of(const char *p) { FILE *f = fopen(p, "rb"); if (!f) return 0; fseek(f, 0, SEEK_END); const long n = ftell(f); fclose(f); return (size_t)n; }

typedef struct { int all, bytes; uint8_t *blocks, *bits; } Made; // (n pictures: each one's blocks, and which changed)
static Made make(int cw, int ch, int n, int share) {
  Made m = {cw * ch / 16, (cw * ch / 16 + 7) / 8, NULL, NULL};
  m.blocks = malloc((size_t)(n * m.all * 8)); m.bits = calloc((size_t)n, (size_t)m.bytes);
  for (int k = 0; k < n; k++) {
    uint8_t *b = m.blocks + k * m.all * 8;
    if (k) memcpy(b, b - m.all * 8, (size_t)m.all * 8);
    for (int j = 0; j < m.all; j++) if (!k || rand() % 100 < share) { m.bits[k * m.bytes + (j >> 3)] |= (uint8_t)(1 << (j & 7)); for (int c = 0; c < 8; c++) b[j * 8 + c] = (uint8_t)rand(); }
  }
  return m;
}
static LvReel reel(int cw, int ch, int n) {
  static LvReel r;
  r = (LvReel){.cw = cw, .ch = ch, .n = n, .whole = n & 1, .vw = n & 2 ? 1920 : 0, .vh = n & 2 ? 1080 : 0};
  for (int k = 0; k < n; k++) for (int f = 0; f < LV_REEL_LOOK; f++) r.look[k][f] = (uint8_t)rand();
  for (int k = 0; k <= n; k++) r.at[k] = (uint16_t)(k * 33 + k / 3);
  r.ms = r.at[n];
  return r;
}
static int write_it(const Made *m, const LvReel *r, const uint8_t *key) {
  LvReelOut *o = lv_reel_new(path, key, r->cw, r->ch);
  if (!o) return -1;
  for (int k = 0; k < r->n; k++) lv_reel_add(o, m->blocks + k * m->all * 8, m->bits + k * m->bytes);
  return lv_reel_end(o, r);
}
// (all of it read back; how many pictures were as they should be)
static int read_it(const Made *m, const LvReel *r, const uint8_t *key, int from) {
  LvReelIn in;
  if (lv_reel_open(&in, path, key) != 0) return -1;
  int same = 0;
  if (r && (in.r.cw != r->cw || in.r.ch != r->ch || in.r.n != r->n || in.r.ms != r->ms || in.r.whole != r->whole || in.r.vw != r->vw || in.r.vh != r->vh || memcmp(in.r.look, r->look, (size_t)r->n * sizeof *r->look) || memcmp(in.r.at, r->at, (size_t)(r->n + 1) * 2))) { lv_reel_close(&in); return -2; }
  const int per = lv_reel_per(in.r.cw, in.r.ch), all = in.r.cw * in.r.ch / 16;
  uint8_t *b = malloc((size_t)all * 8);
  for (int p = from; p < in.parts; p++) {
    size_t n = 0;
    uint8_t *s = lv_reel_part(&in, p, &n);
    if (!s) continue;
    const uint8_t *at = s;
    for (int k = p * per; k < in.r.n && k < (p + 1) * per; k++) {
      if (!lv_reel_next(&at, s + n, k == p * per, b, in.r.cw, in.r.ch)) break;
      if (r && at > s + n) same = -1000000;
      if (r && !memcmp(b, m->blocks + k * m->all * 8, (size_t)all * 8)) same++;
    }
    if (r && at != s + n) same = -1000000; // (nothing over)
    free(s);
  }
  free(b);
  lv_reel_close(&in);
  return same;
}
int main(void) {
  const char *dir = getenv("TMPDIR");
  snprintf(path, sizeof path, "%s/lv-reel-%d.lvr", dir ? dir : "/tmp", (int)getpid());
  snprintf(part, sizeof part, "%s.part", path);
  uint8_t key[32];
  for (int k = 0; k < 32; k++) key[k] = (uint8_t)(k * 11);
  srand(3);
  static const int is[][4] = {{256, 144, 225, 30}, {84, 148, 240, 60}, {340, 192, 31, 100}, {44, 24, 2, 0}, {1024, 1024, 3, 50}, {144, 144, 49, 1}, {148, 100, 60, 25}};
  for (unsigned t = 0; t < sizeof is / sizeof *is; t++) for (int enc = 0; enc < 2; enc++) {
    const Made m = make(is[t][0], is[t][1], is[t][2], is[t][3]);
    const LvReel r = reel(is[t][0], is[t][1], is[t][2]);
    CHECK(write_it(&m, &r, enc ? key : NULL) == 0, "%dx%d: not written", is[t][0], is[t][1]);
    CHECK(!there(part), "something's left beside it");
    int n = read_it(&m, &r, enc ? key : NULL, 0);
    CHECK(n == is[t][2], "%dx%d: %d of %d as they were", is[t][0], is[t][1], n, is[t][2]);
    if (is[t][2] > 60) { n = read_it(&m, &r, enc ? key : NULL, 1); CHECK(n > 0 && n < is[t][2], "its second part on its own: %d", n); }
    if (enc) { CHECK(read_it(&m, &r, NULL, 0) == -1, "read without its key"); key[0]++; CHECK(read_it(&m, &r, key, 0) == -1, "read with another's"); key[0]--; }
    if (is[t][3] == 30) CHECK(size_of(path) < (size_t)(is[t][2] * m.all * 8) / 2, "%zu bytes: what's as it was is kept again", size_of(path));
    // (cut off anywhere, or with something else in it: nothing worse than not having it)
    const size_t len = size_of(path);
    uint8_t *was = malloc(len), *now = malloc(len);
    FILE *f = fopen(path, "rb");
    CHECK(fread(was, 1, len, f) == len, "?");
    fclose(f);
    for (int k = 0; k < 60; k++) {
      size_t to = k < 20 ? len - 1 - (size_t)k * 7 % len : k < 30 ? (size_t)(k - 20) * 5 % len : len;
      memcpy(now, was, len);
      if (k >= 30) for (int j = 0; j < 1 + k % 5; j++) now[k & 1 && len > 9000 ? len - 1 - (size_t)rand() % 7000 : (size_t)rand() % len] ^= (uint8_t)(1 + rand() % 255);
      f = fopen(path, "wb");
      fwrite(now, 1, to, f);
      fclose(f);
      const int got = read_it(&m, NULL, enc ? key : NULL, 0);
      if (k < 30) CHECK(got == -1, "cut off at %zu of %zu: taken for whole", to, len);
    }
    free(was); free(now);
    // (given up half-way: the one before stays, nothing's left of it)
    CHECK(write_it(&m, &r, NULL) == 0, "not written over a broken one");
    LvReelOut *o = lv_reel_new(path, NULL, is[t][0], is[t][1]);
    CHECK(o != NULL, "?");
    lv_reel_add(o, m.blocks, m.bits);
    CHECK(there(part), "?");
    CHECK(lv_reel_end(o, NULL) == -1 && !there(part), "given up: something's left");
    CHECK(read_it(&m, &r, NULL, 0) == is[t][2], "the one before has gone");
    remove(path);
    free(m.blocks); free(m.bits);
  }
  // (more pictures than it holds: those over are left out, and one whose count isn't what's written isn't kept)
  const Made m = make(16, 16, LV_REEL_MOST + 5, 10);
  LvReel r = reel(16, 16, LV_REEL_MOST);
  LvReelOut *o = lv_reel_new(path, key, 16, 16);
  for (int k = 0; k < LV_REEL_MOST + 5; k++) lv_reel_add(o, m.blocks + k * m.all * 8, m.bits + k * m.bytes);
  CHECK(lv_reel_end(o, &r) == 0 && read_it(&m, &r, key, 0) == LV_REEL_MOST, "more than it holds");
  r.n--; r.ms = r.at[r.n];
  CHECK(write_it(&m, &r, NULL) == 0, "?");
  o = lv_reel_new(path, NULL, 16, 16); lv_reel_add(o, m.blocks, m.bits);
  CHECK(lv_reel_end(o, &r) != 0 && read_it(&m, &r, NULL, 0) == r.n, "kept with fewer pictures than it says");
  remove(path);
  // (a card that takes no more)
  if (there("/dev/full")) {
    CHECK(symlink("/dev/full", part) == 0, "?");
    CHECK(write_it(&m, &r, NULL) != 0 && !there(path), "a full card: said to be there");
    remove(part);
  }
  CHECK(lv_reel_new("/nowhere/at/all", NULL, 16, 16) == NULL, "written nowhere");
  free(m.blocks); free(m.bits);
  printf("reel: %s\n", bad ? "wrong" : "ok");
  return bad;
}
