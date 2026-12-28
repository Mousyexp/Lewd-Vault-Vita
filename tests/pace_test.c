// When pictures go on the screen (src/media/pace.h): each rate of video on the Vita's 59.94 Hz screen,
// from every starting point, with a clock and a screen wait as uneven as the real ones. What's counted
// is judder: a picture up for a number of screens its rate doesn't give (30 a second: 2 each; 24 a
// second: 2 and 3 in turn). A video whose rate isn't exactly the screen's has to slip a screen now and
// then to stay with its sound; what it mustn't do is go back and forth at that point.
#include "../src/media/avc_times.h"
#include "../src/media/pace.h"
#include <stdio.h>
#include <math.h>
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

// ---- whose time each picture of the H.264 hardware has (avc_times.h) ----
// A film with none, one, two or three B-frames between the others (in their own order: a pyramid), sent to a made-up
// decoder that hands its pictures over in the order they're shown (keep of them held back) or as they're decoded, with
// its own time on each, the last one sent's, or none; with seeks, packets turned down and pictures lost on the way
static unsigned ars = 5;
static int arnd(int n) { ars = ars * 1103515245u + 12345u; return (int)((ars >> 12) % (unsigned)n); }
static int avc_run(int bs, int at_once, int said, int how, int seeks, int lost, int *late) {
  static const int GOP[4][4] = {{0}, {1, 0}, {2, 0, 1}, {3, 1, 0, 2}}; // (the last one first, then those before it)
  LvAvcTimes a;
  int64_t in[64]; int own[64], nin = 0, wrong = 0, run = 0, from = 0, out_n = 0;
  lv_avc_new(&a, how);
  for (int g = 0; g < 400; g++) {
    if (seeks && g % 40 == 39) { lv_avc_new(&a, how); nin = 0; from = run += 1 + arnd(500); out_n = 0; }
    for (int k = 0; k <= bs; k++) {
      const int64_t t = (int64_t)(run + GOP[bs][k]) * 1000 / 30;
      lv_avc_sent(&a, t);
      if (seeks && arnd(60) == 0) { lv_avc_refused(&a); continue; }
      if (lost && arnd(200) == 0 && k) continue; // (taken, and never handed back)
      in[nin] = t; own[nin++] = run >= from;
      for (;;) {
        int m = 0, keep = at_once ? 0 : bs == 3 ? 3 : bs ? 2 : 0;
        if (nin <= keep) break;
        if (!at_once) for (int j = 1; j < nin; j++) if (in[j] < in[m]) m = j;
        const int64_t is = in[m]; int64_t got = -1;
        const int mine = lv_avc_out(&a, said == 0 ? 0xFFFFFFFFu : said == 1 ? lv_avc_as(is) : lv_avc_as(t), &got);
        (void)own;
        memmove(in + m, in + m + 1, (size_t)(--nin - m) * sizeof *in);
        if (mine) { out_n++; if (got != is) { wrong++; if (out_n > 12) (*late)++; } }
        if (nin > 60) nin = 0;
      }
    }
    run += bs + 1;
  }
  return wrong;
}
static void avc_all(void) {
  for (int bs = 0; bs < 4; bs++) for (int at_once = 0; at_once < 2; at_once++) for (int said = 0; said < 3; said++) for (int seeks = 0; seeks < 2; seeks++) {
    // (tried, so it's known what it does: never a wrong one)
    const int does = said == 1 ? AVC_OWN : at_once ? AVC_SENT : AVC_SHOWN;
    int late = 0, w = avc_run(bs, at_once, said, does, seeks && said == 1, 0, &late);
    CHECK(w == 0, "%d B-frames, at once %d, times %d, seeks %d: %d pictures with another's time", bs, at_once, said, seeks, w);
    // (not known: found out from the first few, if the times on them say so or one comes out ahead of its turn)
    if (said != 2) { late = 0; avc_run(bs, at_once, said, AVC_UNSAID, 0, 0, &late); CHECK(late == 0, "not known; %d B-frames, at once %d, times %d: %d wrong after the first few", bs, at_once, said, late); }
  }
  // (pictures lost in there: with its own times on them never a wrong one; without, right again before long)
  int late = 0, w = avc_run(2, 1, 1, AVC_OWN, 1, 1, &late);
  CHECK(w == 0, "lost, its own times: %d wrong", w);
  // what it does, from what it was tried on
  static const uint8_t sent[9] = {0, 4, 2, 1, 3, 8, 6, 5, 7};
  int in_order[9], as_sent[9]; uint32_t own_o[9], own_s[9], none[9], last[9];
  for (int k = 0; k < 9; k++) { in_order[k] = k; as_sent[k] = sent[k]; own_o[k] = 100u * (unsigned)k; own_s[k] = 100u * sent[k]; none[k] = 0xFFFFFFFFu; last[k] = 100u * sent[k < 7 ? k + 2 : 8]; }
  CHECK(lv_avc_does(in_order, own_o, 9, sent, 9) == AVC_OWN && lv_avc_does(as_sent, own_s, 9, sent, 9) == AVC_OWN, "its own times");
  CHECK(lv_avc_does(in_order, none, 9, sent, 9) == AVC_SHOWN && lv_avc_does(in_order, last, 7, sent, 9) == AVC_SHOWN, "in the order shown");
  CHECK(lv_avc_does(as_sent, none, 9, sent, 9) == AVC_SENT, "in the order sent");
  CHECK(lv_avc_does(in_order, own_o, 3, sent, 9) == AVC_UNSAID, "too few to say");
}

// ---- something new on every screen (lv_pace_between) ----
// (a video on a screen of 59.94 a second, drawn now a little sooner, now a little later: the moment of it that's seen goes on by one
//  screen every screen. even: its pictures go into the screens a whole number of times, and are shown themselves, on their own)
static void between_all(void) {
  static const struct { double fps, speed; int even; } V[] = {{24000 / 1001.0, 100, 0}, {24 / 1.001, 100, 0}, {25 / 1.001, 100, 0}, {30000 / 1001.0, 100, 1}, {30 / 1.001, 100, 1}, {15 / 1.001, 100, 1}, {20 / 1.001, 100, 1}, {12 / 1.001, 100, 1}, {48 / 1.001, 100, 0}, {50 / 1.001, 100, 0},
    {60 / 1.001, 100, 1}, {30 / 1.001, 50, 1}, {24 / 1.001, 50, 0}, {60 / 1.001, 50, 1}, {30 / 1.001, 200, 1}, {24 / 1.001, 150, 0}, {8, 100, 0}, {10 / 1.001, 100, 1}};
  for (unsigned k = 0; k < sizeof V / sizeof *V; k++) {
    LvPace p = {0};
    int64_t at[3000], on = -1;
    for (int n = 0; n < 3000; n++) at[n] = (int64_t)(n * 1000.0 / V[k].fps + 0.5); // (whole milliseconds, as the player has them)
    int next = 0, own = 0, still = 0, off = 0, made = 0, all = 0;
    double last = -1, worst = 0;
    const double screen = LV_SCREEN_MS * V[k].speed / 100;
    for (int s = 0; s < 1200; s++) {
      lv_pace_clock(&p, s * screen + (s % 7 == 3 ? 1.5 : 0), 1000000 + (int64_t)(s * LV_SCREEN_MS * 1000), V[k].speed, 0);
      const int pick = lv_pace_pick(&p, at + next, 6, V[k].speed);
      if (pick >= 0) { on = at[next + pick]; next += pick + 1; }
      if (on < 0) continue;
      const double t = lv_pace_between(&p, on, at[next], V[k].speed), is = (double)on + t * (double)(at[next] - on);
      CHECK(t >= 0 && t < 1, "%.2f a second: %f of the way", V[k].fps, t);
      if (s > 60) {
        const double d = is - last;
        all++; own += t == 0; made += t > 0; still += d < 0.5; off += fabs(d - screen) > 0.2 * screen;
        if (fabs(d - screen) > worst) worst = fabs(d - screen);
      }
      last = is;
    }
    CHECK(!still && !off, "%.2f a second at %.0f%%: %d of %d screens with nothing new, %d uneven, by %.1f ms at worst", V[k].fps, V[k].speed, still, all, off, worst);
    const double each = V[k].fps * V[k].speed / 100 / (1000 / LV_SCREEN_MS); // (pictures of its own a screen)
    if (V[k].even) CHECK(own >= all * (each < 1 ? each : 1) - 2, "%.2f a second: only %d of %d screens have one of its own", V[k].fps, own, all);
    CHECK(each < 0.95 ? made > 0 : !made, "%.2f a second at %.0f%%: %d made up", V[k].fps, V[k].speed, made);
  }
  // (too far apart to be a movement; a jump)
  LvPace p = {0};
  p.ms = 1100;
  CHECK(lv_pace_between(&p, 1000, 1400, 100) == 0, "made up between two that are 400 ms apart");
  CHECK(lv_pace_between(&p, 1093, 1110, 100) == 0, "between two a screen apart");
}

// ---- a decoder that can't keep up (LvThin) ----
// A video on a made-up decoder that takes `cost` ms for a picture others are decoded from and nine tenths of that for the
// rest, with room for ten decoded ahead. pats: what lies between two of its pictures, a stretch each, over and over:
// "bBb" three, the middle one of which others are decoded from; "" none
typedef struct { double shown, load, uneven; int late, changes, by, most; } Thin;
static int by_time(const void *a, const void *b) { const int64_t x = *(const int64_t *)a, y = *(const int64_t *)b; return x < y ? -1 : x > y; }
static double thin_hard; // (ms more for each picture in five seconds of every fifteen)
static Thin thin_run(const char *const *pats, int np, double fps, double cost, int speed, double secs, int thin) {
  enum { ROOM = 10, MOST = 20000 };
  static int64_t seen[MOST];
  LvThin t;
  Thin r = {0};
  int64_t due[ROOM];
  int nq = 0, idx = 0, ns = 0, by = 0;
  double now = 0, start = -1, busy = 0; // (start: when it began to play)
  lv_thin_new(&t, 1000.0 / fps, 0);
#define CLOCK (start < 0 ? -1000.0 : (now - start) * speed / 100.0)
#define GONE for (int q = 0; q < nq; ) if ((double)due[q] <= CLOCK) due[q] = due[--nq]; else q++
  for (int g = 0; ; g++) {
    const char *p = pats[g % np];
    const int bs = (int)strlen(p);
    int nth[8], spare[8], n = 0;
    nth[n] = idx + bs; spare[n++] = 0;
    for (int k = 0; k < bs; k++) if (p[k] == 'B') { nth[n] = idx + k; spare[n++] = 0; }
    for (int k = 0; k < bs; k++) if (p[k] == 'b') { nth[n] = idx + k; spare[n++] = 1; }
    idx += bs + 1;
    for (int k = 0; k < n; k++) {
      const int64_t ms = (int64_t)(nth[k] * 1000.0 / fps + 0.5);
      if ((double)ms > secs * 1000) goto end;
      if (nq == ROOM) { // (no frame free: until the first of them has been shown)
        int64_t m = due[0];
        for (int q = 1; q < nq; q++) if (due[q] < m) m = due[q];
        const double w = start + (double)m * 100.0 / speed;
        if (w > now) now = w + 0.01;
      }
      GONE;
      const double late = CLOCK - (double)ms;
      if (thin) lv_thin_look(&t, (int64_t)(now * 1000) + 1, ms, speed, -late, 1);
      const int what = lv_thin_came(&t, ms, spare[k]);
      if (t.by != by) { by = t.by; r.changes++; }
      if (what == LV_LEAVE_OUT || (spare[k] && late > 50)) continue;
      const double took = (cost + (ms / 5000 % 3 == 2 ? thin_hard : 0)) * (spare[k] ? 0.9 : 1) * (0.85 + 0.3 * rnd());
      now += took; busy += took;
      lv_thin_took(&t, spare[k], took);
      if (what == LV_UNSEEN) continue;
      if (nq < ROOM) due[nq++] = ms;
      if (start < 0 && nq == 4) start = now;
      const int seen_late = (double)ms < CLOCK - 9;
      if (ms > 4000) { r.late += seen_late; if (!seen_late && ns < MOST) seen[ns++] = ms; }
    }
  }
end:
  qsort(seen, (size_t)ns, sizeof *seen, by_time);
  const double step = 1000.0 / fps;
  int usual[8] = {0}, all = 0, best = 0;
  for (int k = 1; k < ns; k++) { int d = (int)((double)(seen[k] - seen[k - 1]) / step + 0.5); if (d > r.most) r.most = d; usual[d < 7 ? d : 7]++; all++; }
  for (int k = 1; k < 8; k++) if (usual[k] > usual[best]) best = k;
  r.uneven = all ? 100.0 * (all - usual[best]) / all : 100; // (how many of a hundred lie another way apart than most)
  r.load = busy / now; r.by = t.by; r.shown = ns / (secs - 4);
  return r;
}
static void thin_all(void) {
  static const char *const PYR[] = {"bBb"}, *const FLAT[] = {"bbb"}, *const TWO[] = {"bb"},
    *const MIX[] = {"bBb", "bBb", "b", "bBb", "", "bBb", "bb", "bBb", "bBb", "b", "b", "bBb"}; // (as an encoder finds them best: what real ones look like)
  static const struct { const char *what; const char *const *p; int n; } P[] = {{"b B b", PYR, 1}, {"b b b", FLAT, 1}, {"b b", TWO, 1}, {"mixed", MIX, 12}};
  printf("60 pictures a second, a decoder that takes so long for one: seen a second, uneven ones of a hundred, the longest gap\n%5s |", "ms");
  for (unsigned k = 0; k < sizeof P / sizeof *P; k++) printf(" %-35s |", P[k].what);
  puts("");
  for (double c = 11; c < 31; c += c < 14 ? 3 : c < 20 ? 1.5 : 3) {
    printf("%5.1f |", c);
    for (unsigned k = 0; k < sizeof P / sizeof *P; k++) {
      const Thin was = thin_run(P[k].p, P[k].n, 60, c, 100, 60, 0), is = thin_run(P[k].p, P[k].n, 60, c, 100, 60, 1);
      printf(" %4.1f %3.0f%% %3d, thinned %4.1f %3.0f%% %3d |", was.shown, was.uneven, was.most, is.shown, is.uneven, is.most);
      if (c < 16) CHECK(is.shown > 59.5 && !is.changes, "%.1f ms, %s: thinned with time for all", c, P[k].what);
      else if (c < 18) CHECK(is.shown > 29.5 && is.uneven < 2 && is.most <= 2 && !is.late && is.changes <= 1, "%.1f ms, %s: %.1f a second, %.0f%% uneven, %d late, %d changes", c, P[k].what, is.shown, is.uneven, is.late, is.changes);
      else if (c < 24) CHECK(is.shown > 29.5 && is.uneven < 2 && is.most <= 3 && !is.late && is.changes == 1, "%.1f ms, %s: %.1f a second, %.0f%% uneven, %d late, %d changes", c, P[k].what, is.shown, is.uneven, is.late, is.changes);
      else CHECK(is.shown > 19 && is.most <= 4 && is.changes <= 2, "%.1f ms, %s: %.1f a second, %d the longest gap", c, P[k].what, is.shown, is.most);
    }
    puts("");
  }
  // right at the edge, for five minutes; one with a hard stretch every fifteen seconds; twice as fast as it was made
  for (double c = 15.5; c < 18.1; c += 0.25) {
    const Thin r = thin_run(MIX, 12, 60, c, 100, 300, 1);
    CHECK(r.changes <= 5 && r.late < 20 && r.most <= 3, "at %.2f ms: %d changes in five minutes, %d late, %d the longest gap", c, r.changes, r.late, r.most);
  }
  thin_hard = 6;
  const Thin h = thin_run(PYR, 1, 60, 13, 100, 300, 1);
  thin_hard = 0;
  CHECK(h.changes <= 9 && h.late < 40, "hard stretches: %d changes in five minutes, %d late", h.changes, h.late);
  const Thin f = thin_run(PYR, 1, 30, 20, 200, 60, 1);
  CHECK(f.by == 1 && f.shown > 14.7 && f.uneven < 2 && !f.late, "at twice the speed: %.1f a second of the video, %.0f%% uneven", f.shown, f.uneven);
  // (nothing of it where every picture's decoded from the one before)
  static const char *const NONE[] = {""};
  CHECK(thin_run(NONE, 1, 60, 20, 100, 30, 1).by == 0, "none can be left out, and every other one was hidden all the same");
  printf("at the edge and in hard stretches: %d changes in five minutes\n", h.changes);
}

// ---- what's played as it is, and what's made ready first ----
static void load_all(void) {
  // (one: what a picture of it took to decode on one core of a Vita, counted; three share it, so about 0.65 of that)
  static const struct { const char *name; double w, h, fps, one, eased, share, secs; int ready; double wait; } M[] = {
    {"480p VP9", 854, 480, 30, 40, 0.87, 0, 30, 0, 0}, {"1080p AV1", 1920, 1080, 30, 44, 0.66, 0.1, 30, 0, 0}, {"1080p AV1 of sixty, upright", 1080, 1920, 60, 28, 0.75, 0.1, 15, 0, 0},
    {"720p HEVC, an episode", 1280, 720, 24, 50, 0.7, 0.5, 1440, 0, 0}, {"1080p HEVC, an episode", 1920, 1080, 24, 109, 0.7, 0.5, 1440, 0, 0},
    {"1440p VP9 of sixty", 1440, 2072, 60, 90, 0.87, 0, 6, 1, 35}, {"4K VP9 of sixty", 3808, 2108, 60, 272, 0.87, 0, 5.5, 1, 75}, {"1080p HEVC", 1920, 1080, 30, 109, 0.7, 0.5, 30, 1, 70},
    {"1440p H.264 of sixty", 2214, 1510, 60, 142, 0.65, 0.5, 8, 1, 30}, {"4K H.264 of sixty", 2160, 3840, 60, 242, 0.65, 0.5, 6, 1, 35}, {"4K H.264, two minutes", 2160, 3840, 30, 242, 0.65, 0.5, 120, 0, 0}};
  for (unsigned k = 0; k < sizeof M / sizeof *M; k++) {
    LvLoad l = {.px = M[k].w * M[k].h, .step = 1000 / M[k].fps, .each = M[k].one * 0.65, .eased = M[k].eased, .share = M[k].share, .dur = M[k].secs * 1000};
    const int ready = lv_load_ready(&l);
    CHECK(ready == M[k].ready, "%s, %.0f s: %s", M[k].name, M[k].secs, ready ? "made ready first" : "played as it is");
    if (ready) CHECK(lv_load_wait(&l) < M[k].wait * 1000, "%s: %.0f s to wait", M[k].name, lv_load_wait(&l) / 1000);
    // (what's between its pictures made up: at once wherever those that have to be decoded are done in time, and enough of them)
    LvLoad s = l; s.smooth = 1;
    const double kept = s.each * s.eased * lv_load_without(&s, s.share);
    CHECK(lv_load_ready(&s) <= ready && (!lv_load_ready(&s) || s.share < 0.1 || kept > s.step * 0.9), "%s: waited for, with %.0f ms for a picture and %.0f there are", M[k].name, kept, s.step);
    // (one that's done in time never is, nor one that isn't said how long it is; and a longer one is never waited for less)
    LvLoad e = l; e.each = l.step * 0.8 / l.eased; CHECK(!lv_load_ready(&e), "%s: made ready where there's time for it", M[k].name);
    e = l; e.dur = 0; CHECK(!lv_load_ready(&e), "%s: made ready with no end in sight", M[k].name);
    e = l; e.dur = l.dur * 1.1; e.share = 0; l.share = 0; CHECK(lv_load_wait(&e) >= lv_load_wait(&l) * 0.6, "%s: a longer one's done sooner", M[k].name);
    for (int half = 0; half < 2; half++) CHECK(lv_load_make(&l, half) > 0 && lv_load_make(&l, half) <= lv_load_make(&l, 0) + 1e-9, "%s: every other one takes longer than all", M[k].name);
  }
  // (HEVC in full HD of thirty a second, two of three pictures none is decoded from: seconds of waiting, or none)
  LvLoad h = {.px = 1920 * 1080, .step = 1000 / 30.0, .each = 109 * 0.65, .eased = 0.7, .share = 0.6, .dur = 30000};
  CHECK(lv_load_ready(&h), "1080p HEVC with nothing made up: not made ready");
  h.smooth = 1;
  CHECK(!lv_load_ready(&h), "1080p HEVC: made to wait for");
  h.step = 1000 / 60.0; h.smooth = 1;
  CHECK(lv_load_half(&h), "sixty a second made ready: all of them");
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
  between_all();
  avc_all();
  thin_all();
  load_all();
  printf(bad ? "pace: FAILED\n" : "pace: ok\n");
  return bad;
}
