// Video lengths from headers (src/core/mediainfo.c): MP4 with its moov at the end and at the front,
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
int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : "tests/media";
  const char *names[] = {"tail.mp4", "front.mp4", "short.webm"};
  double want[] = {3.5, 3.5, 12.25};
  for (int k = 0; k < 3; k++) {
    char p[512]; snprintf(p, sizeof p, "%s/%s", dir, names[k]);
    near(names[k], lv_media_duration(p), want[k]);
    size_t n; unsigned char *b = slurp(p, &n);
    if (!b) { printf("FAIL %s: not read\n", p); fails++; continue; }
    near(names[k], lv_media_duration_mem(b, n), want[k]);
    // (broken: every length cut short, and bytes changed here and there; any answer, but no crash)
    for (size_t cut = 0; cut < n; cut += 1 + cut / 7) lv_media_duration_mem(b, cut);
    srand(7);
    for (int r = 0; r < 2000; r++) {
      unsigned char *c = malloc(n); memcpy(c, b, n);
      for (int x = 0; x < 4; x++) c[rand() % n] = (unsigned char)rand();
      lv_media_duration_mem(c, n);
      free(c);
    }
    free(b);
  }
  near("missing", lv_media_duration("/nonexistent/file.mp4"), 0);
  printf(fails ? "mediainfo: %d failed\n" : "mediainfo: ok\n", fails);
  return fails != 0;
}
