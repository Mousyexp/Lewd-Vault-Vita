#pragma once
// When each picture goes on the screen, and how much of a download is waited for: the player's sums
// (video.c), kept apart from it so they're tested on a PC (tests/pace_test.c).
#include <stdint.h>

#define LV_SCREEN_MS 16.68335 // (one screen: the Vita's shows 59.94 a second)

typedef struct {
  double ms;    // the video's time on the screen being drawn
  int64_t at;   // when that screen shows, in microseconds (0: nothing timed yet)
  double early; // how long before its time a picture may be shown: half a screen, give or take (lv_pace_pick)
  int waiting;  // (pictures that were ready last time and not yet due)
} LvPace;

// The clock for the screen shown at `at`, the sound's being at `raw` ms then. It goes on by exactly the
// screens that passed (when the wait for one woke, a little early or late, left out) and is eased
// toward the sound's, whose own steps, as its thread wakes, made pictures a screen early, then one late.
// still: the sound's clock stands (a pause, a seek, a wait): taken as it is.
static inline void lv_pace_clock(LvPace *p, double raw, int64_t at, int speed, int still) {
  if (still || !p->at) { p->ms = raw; p->at = at; return; }
  double dt = (double)(at - p->at) / 1000.0;
  int n = (int)(dt / LV_SCREEN_MS + 0.5);
  double off = dt - n * LV_SCREEN_MS;
  if (n >= 1 && off < 2.5 && off > -2.5) dt = n * LV_SCREEN_MS;
  double t = p->ms + dt * speed / 100.0, err = raw - t;
  p->ms = err > 150 || err < -150 ? raw : t + err * 0.04; // (far off: a jump, a stall; taken at once)
  p->at = at;
}

// Which of the pictures waiting (their times, ms, in the order they're shown) goes on this screen: the
// last one that's due, -1 none yet (the one before stays).
// Due is half a screen before its time. A 30 a second video whose pictures all fall right on that line
// had some shown a screen early and some a screen late, whichever way the clock's last fraction fell:
// judder, for as long as they did (a few seconds in every 17, or the whole of a 29.97 one). So the line
// is kept 1.5 ms clear of where the pictures fall, moving with them, up to 5 ms from the middle.
static inline int lv_pace_pick(LvPace *p, const int64_t *ms, int n, int speed) {
  const double MID = LV_SCREEN_MS / 2, CLEAR = 1.5, REACH = 5;
  double k100 = speed > 0 ? 100.0 / speed : 1; // (from the video's time to the screen's)
  if (p->early <= 0) p->early = MID;
  int k = -1;
  while (k + 1 < n && ((double)ms[k + 1] - p->ms) * k100 <= p->early) k++;
  if (k >= 0) {
    double e = ((double)ms[k] - p->ms) * k100; // (how early it's shown; below 0, late)
    if (e > -LV_SCREEN_MS) {                   // (later than a screen: the decoding's doing, not the line's)
      p->early += (MID - p->early) * 0.01;
      if (p->early < e + CLEAR) p->early = e + CLEAR;
      // (it was there a screen ago and not shown: the line's kept under where it was then)
      if (k < p->waiting && p->early > e + LV_SCREEN_MS - CLEAR) p->early = e + LV_SCREEN_MS - CLEAR;
      if (p->early > MID + REACH) p->early = MID + REACH;
      if (p->early < MID - REACH) p->early = MID - REACH;
    }
  }
  p->waiting = n - 1 - k;
  return k;
}

// How much of a download is waited for before playing (on), in ms of the video: just enough when it
// comes faster than it plays; when it comes slower, enough to play a good while before the next wait
// (three seconds each time meant stopping every few), but never much over a quarter of a minute of waiting.
//   again: it ran dry while playing (0: the start, or a seek)
//   per100: how fast it comes, in percent of how fast it plays (0: not known yet)
//   left: what's left to play, ms (0: not known)
static inline int lv_wait_need_ms(int again, int per100, int64_t left) {
  int need = again ? 3000 : 1500;
  if (per100 <= 0) return need;
  if (per100 >= 150) return again ? 1500 : 800;
  if (per100 >= 100) return need;
  int64_t all = left > 0 ? left * (100 - per100) / 100 * 11 / 10 : 12000, in15 = 15000LL * per100 / 100;
  if (all > in15) all = in15;
  if (all > 12000) all = 12000;
  return all > need ? (int)all : need;
}
