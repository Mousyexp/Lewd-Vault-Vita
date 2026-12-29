// Sound played faster than it was made, at its own pitch. Pieces of it, each as long as two blocks that go out, taken from
// where the video is by then: what lies between two of them is left out. Where one ends and the next begins, the next is
// moved by a few milliseconds to where its waves run on from the last one's, and faded in over it: played without that each
// seam's a click, thirty a second. It goes after the video's clock, whatever that does (it slows down where the pictures can't
// keep up), so it's never ahead or behind. stretch_test.c; video.c, sw_fast_sound.
#pragma once
#include <stdint.h>
#include <string.h>

enum { LV_ST_BLOCK = 1024, LV_ST_PIECE = 2 * LV_ST_BLOCK, LV_ST_FADE = 384, LV_ST_LOOK = 600,
       LV_ST_SPAN = 2 * LV_ST_LOOK + LV_ST_FADE }; // (samples, at 48000 a second)
#define LV_ST_ROOM (LV_ST_PIECE + LV_ST_FADE)
typedef struct {
  int16_t piece[LV_ST_ROOM * 2]; // (the piece that's going out, and what comes after it: faded out under the next)
  int left;                      // (blocks of it still to go out)
  int runs;                      // (there was one before: the next follows it)
  int mono[LV_ST_SPAN]; int16_t some[LV_ST_SPAN * 2]; // (what's looked through for the next one's beginning)
} LvStretch;
static inline void lv_stretch_new(LvStretch *s) { s->left = s->runs = 0; }
// What's here of the sound, as it lies in a ring: `cap` frames of two samples, `n` of them here from `r` on, the first of them for `from`
typedef struct { const int16_t *ring; int cap, r, n; int64_t from; } LvSound;
static inline void lv_sound_copy(const LvSound *s, int64_t at, int16_t *out, int n) { // (all of it has to be here)
  int p = s->r + (int)(at - s->from);
  if (p >= s->cap) p -= s->cap;
  const int a = s->cap - p < n ? s->cap - p : n;
  memcpy(out, s->ring + p * 2, (size_t)a * 4);
  if (a < n) memcpy(out + a * 2, s->ring, (size_t)(n - a) * 4);
}
// How well b runs on from a: the more the better (both sides together, every fourth sample; against how loud b is, or the
// loudest place always won)
static inline float lv_st_like(const int *a, const int *b) {
  int64_t with = 0, own = 1;
  for (int k = 0; k < LV_ST_FADE; k += 4) { with += (int64_t)a[k] * b[k]; own += (int64_t)b[k] * b[k]; }
  return with <= 0 ? 0 : (float)with / (float)own * (float)with;
}
// The next block, of what's played at `want`. 1; 0: it isn't here (silence, and it begins afresh once it is)
static int lv_stretch_block(LvStretch *s, const LvSound *in, int64_t want, int16_t *out) {
  if (!s->left) {
    const int64_t end = in->from + in->n;
    int64_t lo = want - LV_ST_LOOK, hi = want + LV_ST_LOOK;
    if (lo < in->from) lo = in->from;
    if (hi > end - LV_ST_ROOM) hi = end - LV_ST_ROOM;
    if (hi < lo || lo > want + LV_ST_LOOK) { s->runs = 0; return 0; }
    int64_t at = want < lo ? lo : want > hi ? hi : want;
    int16_t was[LV_ST_FADE * 2];
    if (s->runs) {
      int *const mono = s->mono, tail[LV_ST_FADE];
      int16_t *const some = s->some;
      const int n = (int)(hi - lo);
      lv_sound_copy(in, lo, some, n + LV_ST_FADE);
      for (int k = 0; k < n + LV_ST_FADE; k++) mono[k] = some[k * 2] + some[k * 2 + 1];
      memcpy(was, s->piece + LV_ST_PIECE * 2, sizeof was);
      for (int k = 0; k < LV_ST_FADE; k++) tail[k] = was[k * 2] + was[k * 2 + 1];
      int best = (int)(at - lo); float much = lv_st_like(tail, mono + best);
      const int first = best;
      for (int k = 0; k <= n; k += 6) { const float l = lv_st_like(tail, mono + k); if (l > much) { much = l; best = k; } }
      if (best != first) for (int k = best - 5, to = best + 5; k <= to; k++) if (k >= 0 && k <= n) { const float l = lv_st_like(tail, mono + k); if (l > much) { much = l; best = k; } }
      at = lo + best;
    }
    lv_sound_copy(in, at, s->piece, LV_ST_ROOM);
    if (s->runs) for (int k = 0; k < LV_ST_FADE; k++) for (int c = 0; c < 2; c++) s->piece[k * 2 + c] = (int16_t)((s->piece[k * 2 + c] * k + was[k * 2 + c] * (LV_ST_FADE - k)) / LV_ST_FADE);
    s->left = LV_ST_PIECE / LV_ST_BLOCK; s->runs = 1;
  }
  memcpy(out, s->piece + (LV_ST_PIECE / LV_ST_BLOCK - s->left) * LV_ST_BLOCK * 2, LV_ST_BLOCK * 4);
  s->left--;
  return 1;
}
// Back at the usual speed: its first block comes in over what would have been heard next
static void lv_stretch_over(LvStretch *s, int16_t *out) {
  const int16_t *was = s->piece + (LV_ST_PIECE / LV_ST_BLOCK - s->left) * LV_ST_BLOCK * 2;
  if (s->runs) for (int k = 0; k < 256; k++) for (int c = 0; c < 2; c++) out[k * 2 + c] = (int16_t)((out[k * 2 + c] * k + was[k * 2 + c] * (256 - k)) / 256);
  lv_stretch_new(s);
}
