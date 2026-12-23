// When pictures go on the screen (src/media/pace.h): each rate of video on the Vita's 59.94 Hz screen,
// from every starting point, with a clock and a screen wait as uneven as the real ones. What's counted
// is judder: a picture up for a number of screens its rate doesn't give (30 a second: 2 each; 24 a
// second: 2 and 3 in turn). A video whose rate isn't exactly the screen's has to slip a screen now and
// then to stay with its sound; what it mustn't do is go back and forth at that point.
#include "../src/media/pace.h"
#include <stdio.h>
#include <stdlib.h>

static int bad;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); bad = 1; } } while (0)

static unsigned rs = 12345;
static double rnd(void) { rs = rs * 1103515245u + 12345u; return ((rs >> 16) & 0x7fff) / 32767.0; } // 0..1

typedef struct { int shown, odd, skipped; double early, late; } Run;
// One playing of `secs` of video at `fps`, its pictures `phase` ms off the screens. Its pattern of
// screens a picture repeats every `rep` pictures (30 a second: every 1, two screens each; 24: every 2;
// 25: every 5): each time it doesn't is counted. simple: the plain rule (shown from 8 ms before its
// time), to compare.
static Run play(double fps, int rep, double phase, double secs, int speed, int simple) {
  Run r = {0, 0, 0, 0, 0};
  LvPace p = {0};
  double period = 1000.0 / fps, sm = 0;
  int next = 0, last_at = -1, last_pic = -1, lens[8] = {0}, nl = 0;
  int64_t sm_at = 0;
  for (int s = 0; s * LV_SCREEN_MS < secs * 1000; s++) {
    double t = s * LV_SCREEN_MS;
    int64_t at = 1000000 + (int64_t)(t * 1000 + rnd() * 400);        // (the wait for the screen wakes up to 0.4 ms late)
    double raw = t * speed / 100.0 + phase + (rnd() - 0.5) * 2.0;    // (the sound's clock: a millisecond either way)
    int64_t ms[8];
    int n = 0;
    for (; n < 5; n++) ms[n] = (int64_t)((next + n) * period + 0.5); // (five decoded ahead, their times in whole ms)
    int k = -1;
    if (simple) {
      if (!sm_at) sm = raw;
      else { double pred = sm + (double)(at - sm_at) * speed / 100000.0; sm = pred + (raw - pred) * 0.04; }
      sm_at = at;
      while (k + 1 < n && ms[k + 1] <= (int64_t)sm + 8) k++;
    } else {
      lv_pace_clock(&p, raw, at, speed, 0);
      k = lv_pace_pick(&p, ms, n, speed);
    }
    if (k < 0) continue;
    int pic = next + k;
    double e = (pic * period - (t * speed / 100.0 + phase)) * 100.0 / speed;
    if (s > 60) {
      if (e > r.early) r.early = e;
      if (-e > r.late) r.late = -e;
      int len = s - last_at, skip = pic - last_pic - 1;
      r.skipped += skip;
      if ((nl >= rep && len != lens[(nl - rep) % 8]) || skip) r.odd++;
      lens[nl++ % 8] = len;
      r.shown++;
    }
    last_at = s; last_pic = pic;
    next = pic + 1;
  }
  return r;
}

// How long each picture is seen, in screens, for `secs` of video at `fps`: the shortest and the longest
// time (mix: with lv_pace_mix), and on how many of a hundred screens two are seen
static void seen(double fps, double phase, int speed, int mix, double secs, double *least, double *most, double *mixed) {
  static double on[8000];
  LvPace p = {0};
  double period = 1000.0 / fps;
  int next = 0, n = (int)(secs * 1000 / LV_SCREEN_MS), two = 0, shown = -1;
  for (int k = 0; k < 8000; k++) on[k] = 0;
  for (int s = 0; s < n; s++) {
    double t = s * LV_SCREEN_MS;
    lv_pace_clock(&p, t * speed / 100.0 + phase + (rnd() - 0.5) * 2.0, 1000000 + (int64_t)(t * 1000 + rnd() * 400), speed, 0);
    int64_t ms[5];
    for (int k = 0; k < 5; k++) ms[k] = (int64_t)((next + k) * period + 0.5);
    int k = lv_pace_pick(&p, ms, 5, speed);
    if (k >= 0) { shown = next + k; next = shown + 1; }
    if (shown < 0) continue;
    double much = 0;
    int w = mix ? lv_pace_mix(&p, shown ? (int64_t)((shown - 1) * period + 0.5) : -1, (int64_t)(shown * period + 0.5), (int64_t)((shown + 1) * period + 0.5), speed, &much) : 0;
    CHECK(much >= 0 && much < 1 && (w != 0) == (much > 0), "%.3f a second: %d, %f", fps, w, much);
    on[shown] += 1 - much;
    if (w) { on[shown + w] += much; two++; }
  }
  *least = 1e9; *most = 0;
  for (int k = (int)(3 * fps); k < next - 3; k++) { if (on[k] < *least) *least = on[k]; if (on[k] > *most) *most = on[k]; }
  *mixed = 100.0 * two / n;
}

int main(void) {
  static const struct { double fps; int rep; } RATES[] = {{23.976, 2}, {24, 2}, {25, 5}, {29.97, 1}, {30, 1}, {50, 5}, {59.94, 1}, {60, 1}};
  const double secs = 60;
  printf("uneven pictures a minute:\n%8s | %-26s | %-26s | fewest possible\n", "a second", "shown from 8 ms before", "lv_pace_pick");
  for (unsigned f = 0; f < sizeof RATES / sizeof *RATES; f++) {
    double fps = RATES[f].fps, early = 0, late = 0;
    int rep = RATES[f].rep, odd[2] = {0, 0}, worst[2] = {0, 0}, n = 0;
    for (double ph = 0; ph < LV_SCREEN_MS; ph += 0.4, n++)
      for (int simple = 0; simple < 2; simple++) {
        Run r = play(fps, rep, ph, secs, 100, simple);
        odd[simple] += r.odd;
        if (r.odd > worst[simple]) worst[simple] = r.odd;
        if (simple) continue;
        if (r.early > early) early = r.early;
        if (r.late > late) late = r.late;
        CHECK(fps > 59.94 || r.skipped == 0, "%.3f a second, %.1f ms: %d pictures skipped", fps, ph, r.skipped);
      }
    // (as the pattern and its rate drift a screen apart, each of its pictures has to slip once: two uneven ones each)
    double per = rep * 1000.0 / fps / LV_SCREEN_MS, off = per - (int)(per + 0.5), slips = (off < 0 ? -off : off) * secs * fps;
    printf("%8.3f | avg %6.1f, worst %4d   | avg %6.1f, worst %4d   | %5.1f   (%.1f ms early to %.1f late)\n", fps,
           (double)odd[1] / n, worst[1], (double)odd[0] / n, worst[0], 2 * slips, early, late);
    CHECK(worst[0] <= 2 * slips * 1.3 + 4, "%.3f a second: %d uneven pictures a minute, %.1f needed", fps, worst[0], 2 * slips);
    CHECK(early < 15 && late < 17, "%.3f a second: %.1f ms early, %.1f late", fps, early, late);
  }
  // faster than it was made: 2 and 4 times
  for (int sp = 200; sp <= 400; sp *= 2) {
    Run r = play(30, 1, 3, 20, sp, 0);
    CHECK(r.late < 17 && r.early < 15, "%dx: %.1f ms early, %.1f late", sp / 100, r.early, r.late);
  }
  // even motion: at each rate, from every starting point, how long a picture is seen
  printf("screens a picture is seen for:\n%8s | even is | %-13s | %-13s | screens with two\n", "a second", "as they are", "lv_pace_mix");
  {
    static const struct { double fps; int speed, mixes; } M[] = {{23.976, 100, 1}, {24, 100, 1}, {25, 100, 1}, {48, 100, 1}, {50, 100, 1}, {18, 100, 1}, {12.5, 100, 1}, {24, 200, 1}, {30, 150, 1},
      {29.97, 100, 0}, {30, 100, 0}, {59.94, 100, 0}, {60, 100, 0}, {20, 100, 0}, {15, 100, 0}, {12, 100, 0}, {10, 100, 0}, {30, 200, 0}, {60, 200, 0}, {60, 150, 0}, {24, 400, 0}, {30, 50, 0}, {24, 50, 0}};
    for (unsigned f = 0; f < sizeof M / sizeof *M; f++) {
      double even = 59.94 / M[f].fps * 100 / M[f].speed, lo[2] = {1e9, 1e9}, hi[2] = {0, 0}, two = 0;
      for (double ph = 0; ph < LV_SCREEN_MS; ph += 1.1)
        for (int mix = 0; mix < 2; mix++) {
          double a, b, c;
          seen(M[f].fps, ph, M[f].speed, mix, 40, &a, &b, &c);
          if (a < lo[mix]) lo[mix] = a;
          if (b > hi[mix]) hi[mix] = b;
          if (c > two) two = c;
        }
      printf("%8.3f | %7.2f | %4.2f to %4.2f  | %4.2f to %4.2f  | %3.0f %%%s\n", M[f].fps, even, lo[0], hi[0], lo[1], hi[1], two, M[f].speed == 100 ? "" : M[f].speed == 50 ? "  (at half speed)" : M[f].speed == 150 ? "  (at 1.5x)" : "  (at 2x)");
      if (M[f].mixes) CHECK(lo[1] > even - 0.25 && hi[1] < even + 0.25 && two > 0, "%.3f a second: seen for %.2f to %.2f screens, %.2f is even", M[f].fps, lo[1], hi[1], even);
      else CHECK(two == 0, "%.3f a second goes into the screen's rate: mixed all the same", M[f].fps);
    }
    // (nothing's mixed over a jump, nor with a picture that isn't there)
    LvPace p = {0};
    double much;
    p.uneven = 5; p.on = 41;
    p.ms = 75; CHECK(lv_pace_mix(&p, 41, 83, 125, 100, &much) == -1 && much > 0.45 && much < 0.52, "the one before, by half: %f", much);
    p.ms = 75; CHECK(lv_pace_mix(&p, -1, 83, 125, 100, &much) == 0, "no picture before it");
    p.ms = 9995; CHECK(lv_pace_mix(&p, 83, 10003, 10045, 100, &much) == 0, "a seek in between");
    p.ms = 116; CHECK(lv_pace_mix(&p, 41, 83, 125, 100, &much) == 1 && much > 0.4 && much < 0.5, "the one after, by half: %f", much);
    p.ms = 116; CHECK(lv_pace_mix(&p, 41, 83, -1, 100, &much) == 0, "the one after isn't decoded yet");
  }
  // the clock: still while the sound's is, taken at once after a jump
  {
    LvPace p = {0};
    lv_pace_clock(&p, 500, 1000000, 100, 0);
    CHECK(p.ms == 500, "first time %f", p.ms);
    for (int k = 1; k < 30; k++) lv_pace_clock(&p, 500 + k * LV_SCREEN_MS, 1000000 + (int64_t)(k * LV_SCREEN_MS * 1000), 100, 0);
    CHECK(p.ms > 983 && p.ms < 984.5, "after 29 screens: %f", p.ms);
    lv_pace_clock(&p, 900, 1500000, 100, 1);
    CHECK(p.ms == 900, "still: %f", p.ms);
    lv_pace_clock(&p, 5000, 1516683, 100, 0);
    CHECK(p.ms == 5000, "a jump: %f", p.ms);
  }
  // nothing due, everything due, one long late
  {
    LvPace p = {0};
    int64_t a[3] = {1000, 1033, 1067};
    p.ms = 900; CHECK(lv_pace_pick(&p, a, 3, 100) == -1, "none due");
    CHECK(p.waiting == 3, "waiting %d", p.waiting);
    p.ms = 2000; CHECK(lv_pace_pick(&p, a, 3, 100) == 2, "all due: the last");
    CHECK(p.early > 8 && p.early < 8.7, "a late picture moved the line: %f", p.early);
    CHECK(lv_pace_pick(&p, a, 0, 100) == -1, "none there");
  }
  // how much of a download is waited for
  {
    CHECK(lv_wait_need_ms(0, 0, 0) == 1500 && lv_wait_need_ms(1, 0, 0) == 3000, "speed not known");
    CHECK(lv_wait_need_ms(0, 400, 600000) == 800 && lv_wait_need_ms(1, 400, 600000) == 1500, "a fast one");
    CHECK(lv_wait_need_ms(0, 110, 600000) == 1500, "just fast enough");
    CHECK(lv_wait_need_ms(1, 90, 600000) == 12000, "a little slow, much left: %d", lv_wait_need_ms(1, 90, 600000));
    CHECK(lv_wait_need_ms(1, 50, 600000) == 7500, "half as fast as it plays: %d", lv_wait_need_ms(1, 50, 600000));
    CHECK(lv_wait_need_ms(1, 90, 20000) == 3000, "nearly at the end: %d", lv_wait_need_ms(1, 90, 20000));
    CHECK(lv_wait_need_ms(1, 5, 600000) == 3000, "very slow: %d", lv_wait_need_ms(1, 5, 600000));
  }
  printf(bad ? "pace: FAILED\n" : "pace: ok\n");
  return bad;
}
