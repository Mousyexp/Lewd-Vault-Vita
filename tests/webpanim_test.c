// The moving WebPs (src/media/webpanim.c): each picture as another reader (Pillow, by libwebp's own) makes it, and broken copies.
//   webpanim_test <folder>: thin.webp (see-through pictures laid over each other, some cleared after, some covering) and solid.webp, 40 x 30, six pictures, their .rgb beside them
#include "../src/media/webpanim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static uint8_t *read_all(const char *dir, const char *name, size_t *n) {
  char p[500];
  snprintf(p, sizeof p, "%s/%s", dir, name);
  FILE *f = fopen(p, "rb");
  if (!f) { printf("FAIL: no %s\n", p); exit(1); }
  uint8_t *b = malloc(100000);
  *n = fread(b, 1, 100000, f);
  fclose(f);
  return realloc(b, *n); // (no longer than it is: a byte read past its end is seen)
}
static void as_it_should(const char *dir, const char *name) {
  static const int MS[6] = {100, 40, 60, 80, 100, 120}; // (5 ms, the first's, is as good as none said)
  char a[40], c[40];
  snprintf(a, sizeof a, "%s.webp", name); snprintf(c, sizeof c, "%s.rgb", name);
  size_t n, m;
  int w = 0, h = 0;
  uint8_t *b = read_all(dir, a, &n), *want = read_all(dir, c, &m);
  CHECK(lv_webp_moves(b, n, &w, &h) && w == 40 && h == 30 && m == 6 * 40 * 30 * 3, "%s: %d x %d", name, w, h);
  LvWebpAnim *g = lv_webpa_open(b, n);
  for (int round = 0; g && round < 2; round++, lv_webpa_rewind(g)) {
    for (int k = 0; k < 6; k++) {
      const int ms = lv_webpa_next(g);
      int worst = 0, thin = 0;
      const uint8_t *p = lv_webpa_px(g), *q = want + k * 40 * 30 * 3;
      for (int i = 0; i < 40 * 30; i++) { for (int x = 0; x < 3; x++) { const int d = abs(p[i * 4 + x] - q[i * 3 + x]); if (d > worst) worst = d; } thin |= p[i * 4 + 3] != 255; }
      CHECK(ms == MS[k] && worst <= 1 && !thin, "%s, picture %d: %d ms, off by %d%s", name, k, ms, worst, thin ? ", see-through" : "");
    }
    CHECK(lv_webpa_next(g) == 0, "%s: more than there are", name);
  }
  CHECK(g != NULL, "%s: not opened", name);
  lv_webpa_close(g);
  // (cut short anywhere, and with its bytes changed: whatever comes of it, nothing past its ends)
  unsigned r = 77;
  for (size_t cut = 0; cut < n + 3000; cut++) {
    const size_t l = cut < n ? cut : n;
    uint8_t *t = malloc(l ? l : 1);
    memcpy(t, b, l);
    for (int k = 0; cut >= n && k < 1 + (int)(cut % 5); k++) { r = r * 1103515245u + 12345u; t[12 + (r >> 8) % (n - 12)] = (uint8_t)(r >> 20); }
    if (lv_webp_moves(t, l, &w, &h) && w <= 400 && h <= 400 && (g = lv_webpa_open(t, l))) {
      for (int k = 0; k < 20 && lv_webpa_next(g) > 0; k++) {}
      lv_webpa_close(g);
    }
    free(t);
  }
  free(b); free(want);
}
int main(int argc, char **argv) {
  if (argc < 2) return 2;
  as_it_should(argv[1], "thin");
  as_it_should(argv[1], "solid");
  size_t n;
  int w, h;
  uint8_t *b = read_all(argv[1], "still.webp", &n);
  CHECK(!lv_webp_moves(b, n, &w, &h) && !lv_webpa_open(b, n) && !lv_webp_moves(NULL, 0, &w, &h), "a still doesn't move");
  free(b);
  lv_webpa_close(NULL);
  printf(fails ? "webpanim: %d FAILED\n" : "webpanim: ok\n", fails);
  return fails != 0;
}
