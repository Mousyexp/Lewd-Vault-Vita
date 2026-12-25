#pragma once
// When each picture goes on the screen, and how much of a download is waited for: the player's sums
// (video.c), kept apart from it so they're tested on a PC (tests/pace_test.c).
#include <stdint.h>

#define LV_SCREEN_MS 16.68335 // (one screen: the Vita's shows 59.94 a second)

typedef struct {
  double ms;    // the video's time on the screen being drawn
  int64_t at;   // when that screen shows, in microseconds (0: nothing timed yet)
  double early; // how long before its time a picture may be shown: half a screen, give or take (lv_pace_pick)
  double usual; // (how early they've been shown lately, on average: where they fall, without its small ups and downs)
  int since;    // (for how many pictures now)
  int waiting;  // (pictures that were ready last time and not yet due)
  int64_t on;   // the picture on the screen: its time (lv_pace_mix), and
  int uneven;   // for how many more it counts that they don't last a whole number of screens
} LvPace;

// The clock for the screen shown at `at`, the sound's being at `raw` ms then. It goes on by exactly the
// screens that passed (when the wait for one woke, a little early or late, left out) and is eased
// toward the sound's, whose own steps, as its thread wakes, made pictures a screen early, then one late.
// still: the sound's clock stands (a pause, a seek, a wait): taken as it is.
//   speed, here and below: how fast it plays, in percent
static inline void lv_pace_clock(LvPace *p, double raw, int64_t at, double speed, int still) {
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
// is kept 1.5 ms clear of where the pictures fall, moving with them, as long as they fall up to 5 ms from the
// middle on average, 3 in the first two seconds. (A 60 a second video's fall in the same place from start to
// end, and where that was just at the 5 ms, one a little off after half a minute left a picture out. So a
// place that's nearly too far is left as it begins, and never after.)
static inline int lv_pace_pick(LvPace *p, const int64_t *ms, int n, double speed) {
  const double MID = LV_SCREEN_MS / 2, CLEAR = 1.5, REACH = p->since < 120 ? 3 : 5, MOST = 6.5;
  double k100 = speed > 0 ? 100.0 / speed : 1; // (from the video's time to the screen's)
  if (p->early <= 0) p->early = MID;
  int k = -1;
  while (k + 1 < n && ((double)ms[k + 1] - p->ms) * k100 <= p->early) k++;
  if (k >= 0) {
    double e = ((double)ms[k] - p->ms) * k100; // (how early it's shown; below 0, late)
    if (e > -LV_SCREEN_MS) {                   // (later than a screen: the decoding's doing, not the line's)
      p->early += (MID - p->early) * 0.01;
      if (e - p->usual > MID || p->usual - e > MID) { p->usual = e; p->since = 0; } // (a start, a seek, one left out or shown twice)
      else { p->usual += (e - p->usual) * 0.05; p->since++; }
      if (p->early < e + CLEAR) p->early = e + CLEAR;
      // (it was there a screen ago and not shown: the line's kept under where it was then)
      if (k < p->waiting && p->early > e + LV_SCREEN_MS - CLEAR) p->early = e + LV_SCREEN_MS - CLEAR;
      const double up = p->usual > MID + REACH ? REACH : MOST, down = p->usual + LV_SCREEN_MS < MID - REACH ? REACH : MOST;
      if (p->early > MID + up) p->early = MID + up;
      if (p->early < MID - down) p->early = MID - down;
    }
  }
  p->waiting = n - 1 - k;
  return k;
}

// Even motion. A film's pictures (24 a second, 25, 48, 50) don't last a whole number of screens: one stays
// for three, the next for two, and whatever moves in them moves in uneven steps. So on a screen in the
// middle of which the picture changes, both are shown, each by as much as it has of that screen: every
// one of them lasts equally long then. (30 and 60 a second go into the screen's 60: nothing's mixed.)
//   prev, now, next: the times (ms) of the picture picked for this screen, of the one before it and of
//   the one that comes after; below 0: there's none. Returns which is mixed in with it: -1 the one
//   before, 1 the one after, 0 neither; *much: how much of what's seen is that one's, 0 to 1.
static inline int lv_pace_mix(LvPace *p, int64_t prev, int64_t now, int64_t next, double speed, double *much) {
  const double LEAST = 0.08;                    // (less of one isn't worth drawing it)
  double screen = LV_SCREEN_MS * speed / 100.0; // (in the video's time)
  *much = 0;
  if (now != p->on) {
    double n = (double)(now - p->on) / screen, off = n - (int)(n + 0.5);
    if (n > 1.1 && n < 12 && (off > 0.1 || off < -0.1)) p->uneven = 12;
    else if (p->uneven) p->uneven--;
    p->on = now;
  }
  if (!p->uneven) return 0;
  // (where in this screen it begins, and where the next one does: the ones before and after it, if they
  //  last more than a screen: any less and pictures are being left out, not mixed)
  double begins = ((double)now - p->ms) / screen, ends = ((double)next - p->ms) / screen;
  double before = prev < 0 ? 0 : (double)(now - prev) / screen, lasts = (double)(next - now) / screen;
  if (begins >= LEAST) {
    if (begins >= 1 || before < 1.1 || before > 12) return 0;
    *much = begins;
    return -1;
  }
  if (ends <= 0 || ends > 1 - LEAST || lasts < 1.1 || lasts > 12) return 0;
  *much = 1 - ends;
  return 1;
}

// The screen shows 59.94 pictures a second, not 60, so a video of 60, or 30, slips by one against it every
// 17 seconds (24 and 25: their mixing wanders). One whose pictures come at such a whole rate is played a
// thousandth slower, sound and all, as American television always showed films: nobody hears it (a
// sixtieth of a semitone), and its pictures fall on the screen's beat from start to end.
//   num / den: pictures a second. How many samples of sound a second of the video then takes, at 48000 a second
static inline int lv_pace_samples(int64_t num, int64_t den) {
  if (num <= 0 || den <= 0) return 48000;
  int64_t whole = (num + den / 2) / den, off = num - whole * den;
  return whole >= 10 && whole <= 60 && (off < 0 ? -off : off) * 5000 <= num ? 48048 : 48000;
}
