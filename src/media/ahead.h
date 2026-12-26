// How long what's here of a video still downloading will last, and whether that's enough to play on with.
// Nothing of FFmpeg or of the Vita in here: video.c asks before each block of sound, tests/buffer_test.c with
// made-up videos on made-up lines.
#pragma once
#include <stdlib.h>
#include "video.h"

// Where a video's times are in its file: so many places along it, each with how far the file has to be here
// for all that's played up to then
enum { LV_PLACES = 256 };
typedef struct { int n; int64_t pos[LV_PLACES]; int32_t ms[LV_PLACES]; } LvPlaces;
static inline int64_t lv_places_ms(const LvPlaces *p, int64_t pos) { // (how far it plays with the file up to byte pos)
  int lo = 0, hi = p->n - 1;
  if (hi < 1 || pos <= p->pos[0]) return p->n ? p->ms[0] : 0;
  if (pos >= p->pos[hi]) return p->ms[hi];
  while (lo + 1 < hi) { int m = (lo + hi) / 2; if (p->pos[m] <= pos) lo = m; else hi = m; }
  const int64_t a = p->pos[lo], b = p->pos[hi];
  return p->ms[lo] + (b > a ? (int64_t)((double)(pos - a) * (p->ms[hi] - p->ms[lo]) / (double)(b - a)) : 0);
}
static inline int64_t lv_places_pos(const LvPlaces *p, int64_t ms) { // (and how much of the file that takes)
  int lo = 0, hi = p->n - 1;
  if (hi < 1 || ms <= p->ms[0]) return p->n ? p->pos[0] : 0;
  if (ms >= p->ms[hi]) return p->pos[hi];
  while (lo + 1 < hi) { int m = (lo + hi) / 2; if (p->ms[m] <= ms) lo = m; else hi = m; }
  const int a = p->ms[lo], b = p->ms[hi];
  return p->pos[lo] + (b > a ? (int64_t)((double)(ms - a) * (double)(p->pos[hi] - p->pos[lo]) / (b - a)) : 0);
}

typedef struct {
  int64_t lead, left; // (ms: how long what's here lasts from where it's played; how long all of it does)
  int64_t spare;      // (ms: how much before it's wanted the latest of the rest will be here, going by the speed; below 0: too late)
  int64_t dry;        // (ms: how long it would play before it ran dry, going by the speed; `left`: it wouldn't)
  int speed, gap;     // (LvGrow's)
  int need;           // (bytes of it a second takes: over the next half a minute, or all that's left, whichever is more)
  int64_t later;      // (LvGrow's)
  int again, waited;  // (the caller's: how often it has run dry already; for how long it's been waiting now, ms)
  int made;           // (it's being made here (ready.h), not downloaded: it's only a matter of time)
} LvAhead;

static inline int64_t lv_missing(int64_t (*ab)[2], int n, int64_t from, int64_t to) { // (of those bytes, so many aren't here)
  int64_t m = to > from ? to - from : 0;
  for (int k = 0; k < n && m > 0; k++) {
    const int64_t a = ab[k][0] > from ? ab[k][0] : from, b = ab[k][1] < to ? ab[k][1] : to;
    if (b > a) m -= b - a;
  }
  return m;
}
// pl: the places, of the pictures and the sound together, or (two) of each by itself, when they're far apart
// in the file; at: up to where each has been read; clock: where it plays; dur: how long it is; pct: how fast it
// plays, in percent (what's here lasts half as long at 200)
static inline void lv_ahead_look(LvAhead *a, LvGrow *g, const LvPlaces *pl, int two, const int64_t *at, int64_t clock, int64_t dur, int pct) {
  int64_t r[2] = {0, 0}, ab[LV_PIECES][2];
  int n = g->here(g, ab, LV_PIECES);
  if (n < 0 && a->left > 0) return; // (not to be said just now: as it was a moment ago)
  if (n < 0) n = 0;
  a->left = dur > clock ? (dur - clock) * 100 / pct : 0;
  a->lead = a->left;
  a->speed = g->speed; a->gap = g->gap; a->later = -1;
  int64_t ms_[2] = {0, 0};
  for (int k = 0; k <= two; k++) {
    r[k] = g->reach(g, at[k]);
    ms_[k] = ((g->total > 0 && r[k] >= g->total ? dur : lv_places_ms(&pl[k], r[k])) - clock) * 100 / pct;
    if (ms_[k] < a->lead) a->lead = ms_[k] > 0 ? ms_[k] : 0;
  }
  if (two && a->lead < 10000 && llabs(ms_[0] - ms_[1]) > 1500) a->later = at[ms_[1] > ms_[0]];
  a->spare = a->dry = a->left;
  const double per = a->speed > 0 ? 1000.0 / a->speed : 0;
  for (int k = 0; k < pl[0].n && per > 0; k++) {
    const int64_t ms = (pl[0].ms[k] - clock) * 100 / pct;
    if (ms <= a->lead) continue;
    int64_t miss = lv_missing(ab, n, r[0], pl[0].pos[k]);
    if (two) miss += lv_missing(ab, n, r[1], lv_places_pos(&pl[1], pl[0].ms[k]));
    const int64_t s = ms - (int64_t)((double)miss * per);
    if (s < a->spare) a->spare = s;
    if (s < 0 && ms < a->dry) a->dry = ms;
  }
  double most = 0;
  for (int k = 0; k < 2; k++) {
    const int64_t to = k && clock + 30000 < dur ? clock + 30000 : dur;
    double b = 0;
    for (int j = 0; j <= two; j++) b += (double)(lv_places_pos(&pl[j], to) - lv_places_pos(&pl[j], clock));
    if (to - clock > 1000 && b * 1000 / (double)(to - clock) > most) most = b * 1000 / (double)(to - clock);
  }
  most = most * pct / 100;
  a->need = most < 1e9 ? (int)most : 1000000000;
}

// Enough to play (on)? Once the rest comes in time, by the speed it has come at, with some to spare: more of it
// each time it has run dry, and where it comes by fits and starts. When it can't come in time (it's slower than
// the video plays) it's waited for as long as that helps, or until it plays for a good while, and never for too
// long: then it's played on what there is
// (one that's being made waits until the rest will be there in time, however long that takes: it's worked out how long,
//  some to spare in case what's left is harder. So much ahead of time the last of it has to be, ms)
static inline int64_t lv_ahead_goal(const LvAhead *a) { const int64_t g = 800 + a->left * 13 / 100; return a->again ? g * 2 : g; }
static inline int lv_ahead_long(int again) { return again > 2 ? 26000 : 8000 + 6000 * again; } // (that long at most: longer each time, rather than ever so often)
static inline int lv_ahead_enough(const LvAhead *a) {
  const int n = a->again > 4 ? 4 : a->again, gap = a->gap > 3000 ? 3000 : a->gap;
  if (a->lead >= a->left) return 1; // (all the rest)
  if (a->made) return a->speed > 0 && a->left < INT64_MAX && a->lead >= 1500 && a->spare >= lv_ahead_goal(a);
  if (a->speed <= 0) return a->lead >= (n ? 3000 : 1500);
  if (a->lead < 500 + 1000 * n + (n ? gap : gap / 2)) return 0;
  if (a->spare >= 500 + 400 * n || a->lead >= 20000 || (a->spare < -12000 && a->dry >= (n ? 60000 : 20000))) return 1;
  return a->waited >= lv_ahead_long(n);
}
// How near that is, 0 to 1, for whoever watches it wait. spare: what that was as the wait began
static inline float lv_ahead_share(const LvAhead *a, int64_t spare) {
  const int n = a->again > 4 ? 4 : a->again, gap = a->gap > 3000 ? 3000 : a->gap;
  const float least = 500 + 1000 * n + (n ? gap : gap / 2), goal = 500 + 400 * n, waited = (float)a->waited / lv_ahead_long(n);
  float u = a->speed > 0 ? a->lead / least : a->lead / (n ? 3000.0f : 1500.0f), w = a->lead / 20000.0f;
  if (a->lead >= a->left) return 1;
  if (a->made) { const double rest = (double)(lv_ahead_goal(a) - a->spare); return a->speed <= 0 ? 0 : rest <= 0 ? 1 : (float)(a->waited / (a->waited + rest)); }
  if (a->speed > 0) {
    if (a->spare >= goal) w = 1; else if (goal > spare && a->spare > spare && (a->spare - spare) / (goal - spare) > w) w = (a->spare - spare) / (goal - spare);
    if (a->spare < -12000 && a->dry / (n ? 60000.0f : 20000.0f) > w) w = a->dry / (n ? 60000.0f : 20000.0f);
    if (waited > w) w = waited;
    if (w < u) u = w;
  }
  return u < 0 ? 0 : u > 1 ? 1 : u;
}
