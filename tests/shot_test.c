// A picture out of a far video (src/media/shot.c): the right one, from few bytes of it, whatever kind of file it is; what's black
// passed over; two pictures told apart. shot_test DIR: tests/run.sh makes its videos there, each second of them of its own colour
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/media/shot.h"
static int bad;
#define CHECK(c, ...) do { if (!(c)) { bad++; printf("shot_test.c:%d: ", __LINE__); printf(__VA_ARGS__); putchar('\n'); } } while (0)
typedef struct { FILE *f; int64_t size; int fail; } From;
static long part(void *u, int64_t at, void *b, size_t n) {
  From *f = u;
  if (f->fail && !--f->fail) return -1;
  if (at >= f->size || fseek(f->f, (long)at, SEEK_SET)) return -1;
  return (long)fread(b, 1, n, f->f);
}
static int take(const char *dir, const char *name, LvPixels *px, LvShotOf *of, From *fr, int fail) {
  char p[500]; snprintf(p, sizeof p, "%s/%s", dir, name);
  *fr = (From){.f = fopen(p, "rb"), .fail = fail};
  if (!fr->f) { CHECK(0, "no %s", p); return -1; }
  fseek(fr->f, 0, SEEK_END); fr->size = ftell(fr->f);
  *of = (LvShotOf){.part = part, .u = fr, .most = of->most ? of->most : 4 << 20, .whole = of->whole};
  const int r = lv_shot(of, 246, 138, px);
  fclose(fr->f);
  return r;
}
// (which of the three colours it is: the videos are red, then green from 30 %, then blue from 45 %)
static int colour(const LvPixels *p) { const uint8_t *c = p->rgba + ((size_t)p->h / 2 * p->w + p->w / 3) * 4; return c[0] > c[1] && c[0] > c[2] ? 0 : c[1] > c[2] ? 1 : 2; }
int main(int argc, char **argv) {
  if (argc < 2) return 2;
  static const char *const N[] = {"front.mp4", "back.mp4", "ten.mp4", "vp9.webm", "wide.mkv", "old.avi"};
  for (int k = 0; k < 6; k++) {
    LvPixels p; LvShotOf of = {0}; From fr;
    const int r = take(argv[1], N[k], &p, &of, &fr, 0);
    CHECK(!r && p.w == 246 && p.h == 138, "%s: %d", N[k], r);
    if (!r) { CHECK(colour(&p) == 1, "%s: another moment of it (%d)", N[k], colour(&p)); CHECK(lv_shot_shows(&p), "%s: nothing to see", N[k]); }
    CHECK(of.took <= fr.size + (384 << 10) && of.asks <= 14, "%s: %lld of %lld bytes, %d asks", N[k], (long long)of.took, (long long)fr.size, of.asks);
    if (k == 4) CHECK(of.took * 4 < fr.size, "of a large one only a little: %lld of %lld", (long long)of.took, (long long)fr.size);
    printf("  %s: %lld of %lld KB, %d asks\n", N[k], (long long)of.took >> 10, (long long)fr.size >> 10, of.asks);
    free(p.rgba);
  }
  { // black at a third of it: from another place
    LvPixels p; LvShotOf of = {0}; From fr;
    CHECK(!take(argv[1], "dark.mp4", &p, &of, &fr, 0) && lv_shot_shows(&p) && colour(&p) == 2, "a black one taken"); free(p.rgba);
  }
  { // a piece of one (HLS)
    LvPixels p; LvShotOf of = {.whole = 1}; From fr;
    CHECK(!take(argv[1], "piece.ts", &p, &of, &fr, 0) && colour(&p) == 0, "a piece"); free(p.rgba);
  }
  for (int n = 1; n < 12; n++) { LvPixels p; LvShotOf of = {0}; From fr; const int r = take(argv[1], n & 1 ? "front.mp4" : "back.mp4", &p, &of, &fr, n); CHECK((r == 0) == (p.rgba != NULL), "broken off at ask %d", n); free(p.rgba); }
  { LvPixels p; LvShotOf of = {.most = 60 << 10}; From fr; const int r = take(argv[1], "wide.mkv", &p, &of, &fr, 0); CHECK(of.took <= 60 << 10 && (r == 0) == (p.rgba != NULL), "more than it may: %lld", (long long)of.took); free(p.rgba); }
  { LvPixels p; LvShotOf of = {0}; From fr; CHECK(take(argv[1], "huge.mp4", &p, &of, &fr, 0) < 0 && !p.rgba, "4K: not by the processor"); }
  { LvPixels p; LvShotOf of = {0}; From fr; CHECK(take(argv[1], "page.html", &p, &of, &fr, 0) < 0 && !p.rgba, "a page isn't a video"); }
  { int stop = 1; From fr = {.f = NULL}; LvShotOf of = {.part = part, .u = &fr, .stop = &stop, .most = 1 << 20}; LvPixels p; CHECK(lv_shot(&of, 246, 138, &p) < 0 && !of.asks, "stopped"); }
  { // two told apart
    LvPixels a = {malloc(246 * 138 * 4), 246, 138}, b = {malloc(246 * 138 * 4), 246, 138}, c = {malloc(320 * 180 * 4), 320, 180};
    for (int y = 0; y < 138; y++) for (int x = 0; x < 246; x++) for (int i = 0; i < 4; i++) {
      const int v = 90 + ((x * 5 / 246) * 37 + (y * 4 / 138) * 53) % 120;
      a.rgba[(y * 246 + x) * 4 + i] = (uint8_t)v; b.rgba[(y * 246 + x) * 4 + i] = (uint8_t)(90 + ((x * 7 / 246) * 71 + (y * 3 / 138) * 29) % 120);
    }
    srand(3);
    for (int y = 0; y < 180; y++) for (int x = 0; x < 320; x++) for (int i = 0; i < 4; i++) c.rgba[(y * 320 + x) * 4 + i] = (uint8_t)(90 + ((x * 5 / 320) * 37 + (y * 4 / 180) * 53) % 120 + rand() % 7 - 3); // (a at another size and quality)
    CHECK(lv_look_far(lv_look_of(&a), lv_look_of(&c)) <= LV_LIKE, "the same picture: %d", lv_look_far(lv_look_of(&a), lv_look_of(&c)));
    CHECK(lv_look_far(lv_look_of(&a), lv_look_of(&b)) > LV_LIKE, "two pictures: %d", lv_look_far(lv_look_of(&a), lv_look_of(&b)));
    LvPixels z = {calloc(246 * 138, 4), 246, 138}; CHECK(!lv_shot_shows(&z) && lv_shot_shows(&a) && lv_look_of(&z) == 1, "black"); free(z.rgba);
    free(a.rgba); free(b.rgba); free(c.rgba);
  }
  if (!bad) puts("shot: all good");
  return bad != 0;
}
