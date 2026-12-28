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
  // the pictures between two (lv_pace_between):
  double lead; int led; // (how far ahead of the clock they're made for; it has begun)
  int64_t from; double from_ms; int evens; // (which one it's on the way from, the clock as that came up, and how many in a row went evenly into the screens)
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

// Faster than usual (2x, 4x): as fast as its pictures come, and no faster. A decoder with just enough time for a video
// as it is hasn't got twice that; the clock ran away from it all the same, and what was shown were pictures from
// here and there, each long too late, a few a second. So the clock goes by how many are ready ahead of it: full speed
// while there are plenty, slower as they get fewer, and what's seen moves evenly whatever the video takes.
//   have, most: how many are ready, and how many there's room for; speed: what's asked for, percent
//   far: how far it could go at all (1), less where a download only just keeps ahead of it
typedef struct { double at, now; } LvRate; // (what it has settled at, and what it goes at on this screen, percent)
static inline void lv_rate_new(LvRate *r) { r->at = r->now = 100; }
static inline double lv_rate_step(LvRate *r, int have, int most, double speed, double far) {
  const double x = most > 1 ? (have < most ? (double)have / most : 1) * 2 - 1 : have ? 1 : -1; // (-1 none, 0 half of them, 1 all)
  r->at *= 1 + (x > 0 ? 0.05 : 0.025) * x;
  if (!have) r->at *= 0.96;
  const double top = 100 + (speed - 100) * (far < 0 ? 0 : far > 1 ? 1 : far);
  if (r->at > top) r->at = top;
  if (r->at < 40) r->at = 40;
  double to = r->at * (1 + 0.35 * (x < 0 ? x : 0));
  r->now += (to - r->now) * 0.2;
  if (r->now > top) r->now = top;
  return r->now;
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

// Something new on every screen. Where a picture stays for more than a screen, what's shown on those after its first is
// made up, on the way from it to the next (tween.h): how far along that way this screen is, from 0 (it, as it is) to 1.
//   now, next: the times (ms) of the picture picked for this screen, and of the one after it
// The pictures of a video that go evenly into the screens (30 a second, 20, 15; sixty with every other one left out) are
// shown themselves, each on its first screen, sharp as they are. The others' (24, 25, 50) fall anywhere between two
// screens: so each of those shows the moment it is itself, all of them the same way off the clock.
#define LV_BETWEEN_MOST 200.0 // (ms: further apart than that and it's one picture after another, not a movement)
static inline double lv_pace_between(LvPace *p, int64_t now, int64_t next, double speed) {
  const double screen = LV_SCREEN_MS * speed / 100.0, gap = (double)(next - now), n = gap / screen;
  const int whole = (int)(n + 0.5);
  const double off = n - whole, want = p->early > 0 ? p->early : LV_SCREEN_MS / 2, d = want - p->lead;
  if (now != p->from) { p->evens = off < 0.1 && off > -0.1 ? p->evens + 1 : 0; p->from = now; p->from_ms = p->ms; }
  // (the clock goes ahead of itself by as much as the line they're picked by, which moves a little at times: not all at once)
  if (!p->led) { p->lead = want; p->led = 1; } else p->lead += d > 0.5 ? 0.5 : d < -0.5 ? -0.5 : d;
  if (n < 1.1 || gap > LV_BETWEEN_MOST * (speed > 100 ? speed / 100.0 : 1)) return 0;
  if (p->evens > 1) { const int k = (int)((p->ms - p->from_ms) / screen + 0.5); return (double)(k < whole ? k : whole - 1) / whole; }
  const double t = (p->ms + p->lead * speed / 100.0 - (double)now) / gap;
  return t * gap < 1.2 ? 0 : (1 - t) * gap < 1.2 ? 1 - 1.2 / gap : t; // (that near one of its own: that one)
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

// ---------- a decoder that can't keep up ----------
// A video can have more pictures than the decoder has time for: 60 a second of 720p, or 1080p. Left to
// itself it falls behind, leaves out whatever is late by then, catches up and falls behind again: pictures
// in fits and starts, a quarter of them at worst. So how long they take is measured, and where all of them can't
// be had, every other one is shown: thirty even ones a second, each at its time. The rest aren't decoded at all,
// but for those that others are decoded from.
typedef struct {
  int by;                 // 0 every picture's shown, 1 every other one, 2 only those that others are decoded from
  int64_t at, stay;       // (when that last changed, us, and how long it stays so at least)
  double took[2], step;   // (what one takes that others are decoded from, and one that none is; from one to the next. ms)
  double spare, odd, are[2]; // (how many of them none is decoded from, 0 to 1; how many of the last of those are odd ones; and how many of all are both, the even ones and the odd ones)
  int n, nt[2];           // (how many came, and how many of each were measured)
  double load, busy; int64_t t0; int in; // (the decoder's time against the video's; this stretch's, from t0 on)
  int64_t top; int itop;  // (the latest shown of those that came, and which one it is, counted from the start)
  int show, from;         // (which of two is shown, the even or the odd ones; up to `from` it was the others)
  int supposed;           // (that they take too long is only a guess so far)
  double ease;            // (the caller's: what would be left of that time by easing the decoder first, 0 to 1; 0: there's no such way)
} LvThin;
enum { LV_SHOW, LV_LEAVE_OUT, LV_UNSEEN }; // (what's done with one. LV_UNSEEN: decoded, not shown)
#define LV_THIN_STAY 8000000

// (a new video, pictures `step` ms apart (0: not known) that take about `guess` ms each (0: not known))
static inline void lv_thin_new(LvThin *t, double step, double guess) {
  *t = (LvThin){.step = step, .stay = LV_THIN_STAY, .top = INT64_MIN, .t0 = INT64_MIN, .from = -1, .odd = 0.5};
  t->took[0] = t->took[1] = guess;
  t->by = guess > 0 && step > 0 && guess > step;
}
// (a jump in it: the times start anew, what's known of the decoder stays)
static inline void lv_thin_jump(LvThin *t) { t->top = t->t0 = INT64_MIN; t->busy = 0; t->in = 0; t->from = -1; }
// (another speed: seen anew at the next picture)
static inline void lv_thin_speed(LvThin *t) { t->by = 0; t->at = 0; t->stay = LV_THIN_STAY; lv_thin_jump(t); }

// Every picture as it comes to be decoded, for ms: what's done with it. spare: none is decoded from it
static inline int lv_thin_came(LvThin *t, int64_t ms, int spare) {
  int k = t->itop;
  if (t->top != INT64_MIN && t->step > 0) {
    const double d = (double)(ms - t->top) / t->step;
    k += d > 1000 || d < -1000 ? (ms > t->top) : (int)(d < 0 ? d - 0.5 : d + 0.5);
    if (k == t->itop && ms > t->top) k++;
  }
  if (t->n < 1 << 30) t->n++;
  t->spare += ((spare ? 1 : 0) - t->spare) / (t->n < 48 ? t->n : 48);
  if (spare) t->odd += ((k & 1) - t->odd) / 8;
  for (int e = 0; e < 2; e++) t->are[e] += ((spare && (k & 1) == e ? 1 : 0) - t->are[e]) / (t->n < 96 ? t->n : 96);
  if (t->by == 1 && t->from < t->itop && (t->show ? t->odd > 0.8 : t->odd < 0.2)) { t->show = !t->show; t->from = t->itop > k ? t->itop : k; } // (the ones that needn't be decoded are the others by now)
  if (t->top == INT64_MIN || ms > t->top) { t->top = ms; t->itop = k; }
  if (!t->by || t->step <= 0) return LV_SHOW;
  if (t->by > 1) return spare ? LV_LEAVE_OUT : LV_SHOW;
  return (k & 1) == (k <= t->from ? !t->show : t->show) ? LV_SHOW : spare ? LV_LEAVE_OUT : LV_UNSEEN;
}
// (decoded: it took that long, all told, ms)
static inline void lv_thin_took(LvThin *t, int spare, double took) {
  const int k = spare ? 1 : 0;
  if (took > t->took[k] * 4 && t->nt[k] > 8) took = t->took[k] * 4; // (held up by something else)
  t->took[k] += (took - t->took[k]) / (t->nt[k] < 40 ? t->nt[k] + 1 : 40);
  if (t->nt[k] < 1 << 30) t->nt[k]++;
  t->busy += took;
}
// (what all of them would take, ms each)
static inline double lv_thin_all(const LvThin *t) {
  const double a = t->nt[0] || !t->nt[1] ? t->took[0] : t->took[1], b = t->nt[1] ? t->took[1] : a;
  return a * (1 - t->spare) + b * t->spare;
}
// (and with every other one shown: those of the others that needn't be decoded gone from that)
static inline double lv_thin_half(const LvThin *t) {
  return lv_thin_all(t) - (t->nt[1] ? t->took[1] : t->took[0]) * (t->are[0] > t->are[1] ? t->are[0] : t->are[1]);
}
// Asked at each picture, for ms, before lv_thin_came: how it goes on. speed: in percent; lead: how far ahead of the
// sound that one is, ms; more: packets are waiting (else it's them that come too slowly, not the decoding)
static inline void lv_thin_look(LvThin *t, int64_t now, int64_t ms, double speed, double lead, int more) {
  if (t->t0 == INT64_MIN) { t->t0 = t->top != INT64_MIN ? t->top : ms; t->busy = 0; t->in = 0; }
  t->in++;
  const double lasts = t->top != INT64_MIN ? (double)(t->top - t->t0) : 0;
  if (t->in >= 24 && lasts > 300) { // (half a second or so of them: how long they took, against how long they last)
    if (lasts < 5000) { const double s = lasts / t->in; t->step += (s - t->step) * (t->step > 0 ? 0.25 : 1); }
    t->load = t->busy / (lasts * 100.0 / speed);
    t->t0 = t->top; t->busy = 0; t->in = 0;
  }
  const double each = t->step * 100.0 / speed, all = lv_thin_all(t) * (t->ease > 0 ? t->ease : 1);
  // (a dozen of them say enough where they take far longer than there is, or far less than was thought: the first second
  //  of it isn't lost to finding out)
  const int far = t->n >= 12 && (all > each * 1.15 || t->supposed);
  if ((t->n < 24 && !far) || each <= 0 || all <= 0) return;
  const int behind = more && lead < each * 1.5;
  if (t->supposed && t->nt[0] + t->nt[1] >= 8) { t->supposed = 0; if (t->by && all < each * 0.85) { t->by = 0; t->at = now; return; } }
  int by = t->by;
  if (by == 0) by = t->spare > 0.1 && (all > each || (behind && all > each * 0.85));
  else if (by == 1 && now - t->at > 1000000 && behind && t->load > 0.9) by = 2;
  // (nor is there time for half of them, as they are: known from what they take, with a while of stutter saved)
  if (by == 1 && t->spare > 0.1 && t->nt[0] >= 6 && lv_thin_half(t) * (t->ease > 0 ? t->ease : 1) > each * (t->by == 1 ? 0.97 : 1.05) && (t->by == 0 || t->supposed == 0) && behind) by = 2;
  // (more of them again: once there's clearly time for them, and later each time it turned out there wasn't)
  if (by && by == t->by && now - t->at > t->stay && lead > each * 4 && (by == 2 ? lv_thin_half(t) * (t->ease > 0 ? t->ease : 1) < each * 0.8 : all < each * 0.9)) by--;
  if (by == t->by) return;
  if (by > t->by && t->at) t->stay = now - t->at < 20000000 ? (t->stay < 75000000 ? t->stay * 4 : 300000000) : LV_THIN_STAY;
  if (by == 1 && !t->by) { t->show = t->odd <= 0.5; t->from = -1; }
  t->by = by; t->at = now;
}

// ---------- and one that can't, whatever's left out ----------
// Some videos are more than a Vita can decode in time: 4K, 1440p of sixty pictures a second, HEVC in full HD. Those
// are made ready first (ready.h): decoded once, as fast as that goes, each picture made as big as the screen shows it,
// and put down again as something that's played easily. That's waited for, once, so it's done where it's worth it.
typedef struct {
  double px, step;      // (how many pixels a picture has; from one to the next, ms)
  double each, eased;   // (how long one takes to decode, all told, ms; and what's left of that without the smoothing of its blocks' edges, 0 to 1)
  double share;         // (how many of them none is decoded from, 0 to 1)
  double dur;           // (how long it is, ms)
  int smooth;           // (what's missing between its pictures is made up: tween.h)
} LvLoad;
#define LV_SCREENFUL (960 * 544)
// (what decoding takes of what it takes in full, with so many of all the pictures left out that none is decoded from:
//  one of those takes three quarters of what another does)
static inline double lv_load_without(const LvLoad *l, double out) { return 1 - 0.75 * out / (1 - 0.25 * l->share); }
// (made ready, half: every other one of them: from one picture to the next, ms. It's decoded on all cores; made smaller;
//  and put down on one of them, beside the decoding of the next)
static inline double lv_load_make(const LvLoad *l, int half) {
  const double small = l->px < LV_SCREENFUL ? l->px : LV_SCREENFUL, out = half ? l->share < 0.5 ? l->share : 0.5 : 0;
  return l->each * (l->px >= LV_SCREENFUL * 3.0 ? l->eased : 1) * lv_load_without(l, out) + (l->px * 1.2e-6 + small * 85e-6) * (half ? 0.5 : 1);
}
// (sixty a second and more: every other one is as smooth on a Vita as most videos are, where all of them would take
//  long. Sooner so where the others needn't be decoded, which is half the work)
static inline int lv_load_half(const LvLoad *l) { return l->step > 0 && l->step < 21 && (l->smooth || l->dur / l->step * lv_load_make(l, 0) > (l->share > 0.3 ? 30000 : 90000)); }
static inline double lv_load_wait(const LvLoad *l) { const double w = l->dur / l->step * lv_load_make(l, lv_load_half(l)) - l->dur; return w > 0 ? w : 0; } // (before it plays, about; ms)
// 1: it's made ready; 0: it's played as it is
static inline int lv_load_ready(const LvLoad *l) {
  const double e = l->each * l->eased, wait = l->step > 0 && l->dur > 0 ? lv_load_wait(l) : 0;
  if (l->step <= 0 || l->dur <= 0 || e <= l->step * 0.9) return 0;
  if (l->step < 21 && l->share > 0.3 && e * lv_load_without(l, l->share < 0.5 ? l->share : 0.5) <= l->step * 0.9) return 0; // (thirty even ones a second: LvThin)
  // (with what can be left out left out it's done in time, and what's missing is made up: it plays at once, then, and nobody
  //  waits for it. Unless hardly anything would be left to make it up from)
  if (l->smooth && l->share > 0.1 && l->step / (1.0001 - l->share) < 130 && e * lv_load_without(l, l->share) <= l->step * 0.92) return 0;
  // (a long one is played as it is, with fewer pictures, where there are some that can be left out and enough are left)
  return wait <= (l->share < 0.1 || e * lv_load_without(l, l->share) * 0.35 > l->step ? 360000 : 90000);
}
