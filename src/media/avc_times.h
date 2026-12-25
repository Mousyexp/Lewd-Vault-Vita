#pragma once
// Whose picture is it? The times of the pictures sent to the H.264 hardware and not yet handed back, and which
// of them the next one out has. Kept apart from the player (video.c) so it's tested on a PC (tests/pace_test.c).
//
// A video with B-frames is sent in another order than it's shown in: 0 4 2 1 3 8 6 5 7. A decoder can hand its
// pictures back in the order they're shown, or each as soon as it's decoded; and put each one's own time on it,
// the time of whatever was sent last, or none. Taken for the wrong one of those, pictures are shown at each
// other's times: a jump ahead, back, old ones, and on, several times a second, with the sound just right.
#include <stdint.h>
#include <string.h>

enum { AVC_UNSAID, AVC_OWN, AVC_SHOWN, AVC_SENT }; // (how: not known; by the time it carries; the earliest there is; the one sent first)
#define AVC_KEPT 32
typedef struct {
  int how;
  int64_t t[AVC_KEPT]; int n;          // (sent, and not yet out: in the order sent)
  int64_t stale[AVC_KEPT]; int nstale; // (...from before a seek: those come out first, and are dropped)
  int64_t log[AVC_KEPT]; int nlog;     // (the last ones sent, out or not: the newest last)
  int64_t last;                        // (the last one's out)
  int wrong, unlike;                   // (times that can't be, so far; pictures with a time never sent)
  int seen, least, base;               // (how many stay in there: the fewest of the last few dozen, and of the first)
} LvAvcTimes;

static inline void lv_avc_cut(int64_t *a, int *n, int k) { memmove(a + k, a + k + 1, (size_t)(--*n - k) * sizeof *a); }
static inline void lv_avc_push(int64_t *a, int *n, int64_t t) { if (*n == AVC_KEPT) lv_avc_cut(a, n, 0); a[(*n)++] = t; }
static inline uint32_t lv_avc_as(int64_t t) { return (uint32_t)(t < 0 ? 0 : t); } // (a time as the hardware is given it)

static inline void lv_avc_new(LvAvcTimes *s, int how) { memset(s, 0, sizeof *s); s->how = how; s->last = INT64_MIN; s->base = -1; s->least = AVC_KEPT; }
// (the decoder goes on from another place)
static inline void lv_avc_moved(LvAvcTimes *s) {
  for (int k = 0; k < s->n; k++) lv_avc_push(s->stale, &s->nstale, s->t[k]);
  s->n = s->nlog = s->seen = 0; s->base = -1; s->least = AVC_KEPT; s->last = INT64_MIN;
}
static inline void lv_avc_sent(LvAvcTimes *s, int64_t t) {
  lv_avc_push(s->t, &s->n, t);
  lv_avc_push(s->log, &s->nlog, t);
  // (one to be shown before what's already out: then it doesn't hand them over in the order they're shown.
  //  Twice, and it's taken for one that hands each over as it's decoded: those still in there are the last sent)
  if ((s->how == AVC_SHOWN || s->how == AVC_UNSAID) && t < s->last && ++s->wrong >= 2) {
    s->how = AVC_SENT;
    memcpy(s->t, s->log + s->nlog - (s->n < s->nlog ? s->n : s->nlog), (size_t)(s->n < s->nlog ? s->n : s->nlog) * sizeof *s->t);
    if (s->n > s->nlog) s->n = s->nlog;
    s->seen = 0; s->base = -1; s->least = AVC_KEPT;
  }
}
// (the last one sent was turned down: no picture comes of it)
static inline void lv_avc_refused(LvAvcTimes *s) { if (s->n) s->n--; if (s->nlog) s->nlog--; }
// One is out, with `said` on it (0xFFFFFFFF: nothing). 1: *t is its time; 0: it's from before a seek
static inline int lv_avc_out(LvAvcTimes *s, uint32_t said, int64_t *t) {
  int m = -1, st = -1;
  if (said != 0xFFFFFFFFu && s->how != AVC_SHOWN && s->how != AVC_SENT) {
    for (int k = 0; k < s->n; k++) if (lv_avc_as(s->t[k]) == said && (m < 0 || s->t[k] < s->t[m])) m = k;
    for (int k = 0; k < s->nstale && m < 0 && st < 0; k++) if (lv_avc_as(s->stale[k]) == said) st = k;
    if (m < 0 && st < 0 && !s->nstale && ++s->unlike >= 8) s->how = AVC_SHOWN; // (they aren't its own after all)
  }
  if (m < 0 && s->nstale) { lv_avc_cut(s->stale, &s->nstale, st < 0 ? 0 : st); return 0; }
  if (!s->n) return 0;
  if (m < 0) {
    m = 0;
    if (s->how != AVC_SENT) { for (int k = 1; k < s->n; k++) if (s->t[k] < s->t[m]) m = k; }
    // (one the hardware lost: from then on every picture would have the time of the one before it. As many stay
    //  in there all the time, handed over as they're sent, so when more do for thirty pictures on end, one's let go)
    else if (s->n - 1 < s->least) s->least = s->n - 1;
    if (s->how == AVC_SENT && ++s->seen == 30) {
      if (s->base < 0 || s->least < s->base) s->base = s->least;
      else if (s->least > s->base) lv_avc_cut(s->t, &s->n, 0);
      s->seen = 0; s->least = AVC_KEPT;
    }
  }
  *t = s->last = s->t[m];
  lv_avc_cut(s->t, &s->n, m);
  // (those it will never hand back: let go of, or the list fills)
  for (int k = 0; k < s->n && s->how == AVC_OWN;) if (s->t[k] < *t - 2000) lv_avc_cut(s->t, &s->n, k); else k++;
  return 1;
}
// What the hardware does, from how it handed over pictures it was tried on: which each was (nth of those shown),
// and the time on it (nth's own: 100 * nth); all `of` of them were sent in the order `sent`
static inline int lv_avc_does(const int *nth, const uint32_t *said, int n, const uint8_t *sent, int of) {
  int own = 1, shown = 1, as_sent = 1;
  if (n < of / 2) return AVC_UNSAID; // (too few came out to say)
  for (int k = 0; k < n; k++) {
    if (said[k] != 100u * (uint32_t)nth[k]) own = 0;
    if (k && nth[k] <= nth[k - 1]) shown = 0;
    if (nth[k] != sent[k]) as_sent = 0;
  }
  return own ? AVC_OWN : shown ? AVC_SHOWN : as_sent ? AVC_SENT : AVC_UNSAID;
}
