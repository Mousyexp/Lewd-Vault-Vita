// Sound at twice the speed (src/media/stretch.h): as high as it was, as loud, no clicks, where the video is.
#include "../src/media/stretch.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static int bad;
#define CHECK(x, ...) do { if (!(x)) { printf("stretch: "); printf(__VA_ARGS__); printf("\n"); bad = 1; } } while (0)
#define PI 3.14159265358979
enum { CAP = 188 * LV_ST_BLOCK };
static int16_t ring[CAP * 2];
static double hz_of; static int noise;
static int16_t sound(int64_t t, int c) {
  if (noise) { const double w = 2 * PI * t / 48000; return (int16_t)((sin(w * 180) + .6 * sin(w * 363 + 1) + .4 * sin(w * 911 + 2)) * (5000 + 3000 * sin(w * 3)) * (c ? .8 : 1)); } // (a voice, more or less)
  return (int16_t)(9000 * sin(2 * PI * hz_of * t / 48000 + (c ? .5 : 0)));
}
// Plays `secs` of it at `rate` (it changes on the way with wave), the ring kept full as the player keeps it. How often it goes up through 0 a second, the largest step
static void run(double rate, double wave, double secs, double *hz, int *step, double *loud) {
  static LvStretch s;
  int16_t out[LV_ST_BLOCK * 2], was = 0;
  double want = 0, sum = 0; int64_t from = 0, end = 0; int r = 0, ups = 0, first = 1, lo = 1;
  *step = 0;
  lv_stretch_new(&s);
  const int blocks = (int)(secs * 48000 / LV_ST_BLOCK);
  for (int b = 0; b < blocks; b++) {
    const int64_t keep = (int64_t)want - LV_ST_LOOK - 100;
    if (keep > from) { r = (int)((r + keep - from) % CAP); from = keep; }
    for (; end < from + CAP; end++) { const int at = (int)((r + (end - from)) % CAP); ring[at * 2] = sound(end, 0); ring[at * 2 + 1] = sound(end, 1); }
    const LvSound in = {ring, CAP, r, (int)(end - from), from};
    if (!lv_stretch_block(&s, &in, (int64_t)want, out)) { CHECK(0, "nothing at block %d", b); return; }
    for (int k = 0; k < LV_ST_BLOCK; k++) {
      const int16_t v = out[k * 2];
      if (!first && abs(v - was) > *step) *step = abs(v - was);
      if (v > 500 && lo) { ups++; lo = 0; } else if (v < -500) lo = 1;
      was = v; first = 0; sum += (double)v * v;
    }
    want += LV_ST_BLOCK * (rate + wave * sin(b * .1));
  }
  *hz = ups / secs; *loud = sqrt(sum / ((double)blocks * LV_ST_BLOCK));
}
int main(void) {
  double hz, loud; int step;
  for (int k = 0; k < 6; k++) {
    hz_of = (double[]){90, 220, 440, 997, 2500, 6000}[k];
    for (int m = 0; m < 3; m++) {
      const double rate = (double[]){2, 1.6, 1}[m];
      run(rate, 0, 6, &hz, &step, &loud);
      const int most = (int)(9000 * 2 * PI * hz_of / 48000 * 1.25) + 40;
      CHECK(fabs(hz - hz_of) < hz_of * .012 + .5, "%.0f Hz at %.1f x comes out as %.1f", hz_of, rate, hz);
      CHECK(step <= most, "%.0f Hz at %.1f x: a click, %d (%d at most)", hz_of, rate, step, most);
      CHECK(loud > 9000 / 1.4142 * .93 && loud < 9000 / 1.4142 * 1.03, "%.0f Hz at %.1f x: %.0f loud", hz_of, rate, loud);
    }
  }
  noise = 1;
  run(1, 0, 6, &hz, &step, &loud); const double as = loud; const int own = step;
  run(2, 0, 6, &hz, &step, &loud);
  CHECK(loud > as * .9 && loud < as * 1.1 && step < own * 1.5, "a voice: %.0f loud, not %.0f; steps of %d, not %d", loud, as, step, own);
  run(1.5, .5, 8, &hz, &step, &loud);
  CHECK(loud > as * .88 && step < own * 1.5, "its speed going up and down: %.0f loud, steps of %d", loud, step);
  // (and back at the usual speed: no click there either, wherever that is)
  hz_of = 440; noise = 0;
  for (int from = 0; from < 40; from++) {
    static LvStretch q; int16_t o[LV_ST_BLOCK * 4], *const o2 = o + LV_ST_BLOCK * 2;
    for (int k = 0; k < CAP; k++) { ring[k * 2] = sound(k, 0); ring[k * 2 + 1] = sound(k, 1); }
    const LvSound all = {ring, CAP, 0, CAP, 0};
    lv_stretch_new(&q);
    for (int b = 0; b <= from % 4; b++) lv_stretch_block(&q, &all, b * 2 * LV_ST_BLOCK, o);
    lv_sound_copy(&all, 9000 + from * 13, o2, LV_ST_BLOCK);
    lv_stretch_over(&q, o2);
    int most = 0;
    for (int k = LV_ST_BLOCK - 20; k < LV_ST_BLOCK * 2 - 1; k++) { const int d = abs(o[k * 2 + 2] - o[k * 2]); if (d > most) most = d; }
    CHECK(most < 9000 * 2 * PI * 440 / 48000 * 1.5 && !q.runs, "back at the usual speed: a click, %d", most);
  }
  // (what isn't here isn't made up: too early, too late, at its very end)
  static LvStretch s; int16_t out[LV_ST_BLOCK * 2];
  const LvSound in = {ring, CAP, CAP - 700, 9000, 50000};
  lv_stretch_new(&s);
  CHECK(!lv_stretch_block(&s, &in, 40000, out) && !lv_stretch_block(&s, &in, 90000, out), "sound out of nowhere");
  CHECK(lv_stretch_block(&s, &in, 49900, out) && lv_stretch_block(&s, &in, 0, out) && !lv_stretch_block(&s, &in, 0, out), "its two blocks, then nothing");
  CHECK(lv_stretch_block(&s, &in, 59000 - LV_ST_ROOM + 300, out), "its very end");
  const LvSound none = {ring, CAP, 0, 0, 50000};
  lv_stretch_new(&s);
  CHECK(!lv_stretch_block(&s, &none, 50000, out), "an empty ring");
  if (!bad) printf("stretch: all good\n");
  return bad;
}
