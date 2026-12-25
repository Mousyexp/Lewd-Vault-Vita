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
    // (broken: every length cut short, and bytes changed here and there; any answer, but no crash)
    for (size_t cut = 0; cut < n; cut += 1 + cut / 7) lv_media_facts_mem(b, cut, &m);
    srand(7);
    for (int r = 0; r < 2000; r++) {
      unsigned char *c = malloc(n); memcpy(c, b, n);
      for (int x = 0; x < 4; x++) c[rand() % n] = (unsigned char)rand();
      lv_media_facts_mem(c, n, &m);
      free(c);
    }
    free(b);
  }
  near("missing", lv_media_facts_file("/nonexistent/file.mp4", &m), 0);
  // (more of them, with their sizes: NAME SECONDS WIDTH HEIGHT)
  for (int k = 2; k + 3 < argc; k += 4) { lv_media_facts_file(argv[k], &m); near(argv[k], m.secs, atof(argv[k + 1])); near(argv[k], m.w, atof(argv[k + 2])); near(argv[k], m.h, atof(argv[k + 3])); }
  printf(fails ? "mediainfo: %d failed\n" : "mediainfo: ok\n", fails);
  return fails != 0;
}
