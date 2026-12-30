// A picture with round corners, as the points it's drawn from: first the picture itself, in rows as far in as the curve
// has cut them, then the pixels the curve only passes through, in three parts, each part as see-through as the other.
// The points lie from the picture's own top left corner on, so they're the same wherever it is on the screen: once
// made they're kept (LvRounds), and a page going by only says where to. (app/pools.c draws them; tests/rounded_test.c)
#ifndef LV_ROUNDED_H
#define LV_ROUNDED_H
#include <stdint.h>
#include <string.h>
#include "../core/quick.h"

// The curve of a round corner, r whole pixels, cut into the pixels it covers: for each row from the top,
// where the full ones begin, and the ones the curve only passes through, as runs of a quarter, a half and
// three quarters.
#define LV_CORNER_R 40
typedef struct { signed char row, from, to; } LvCornerRun;
typedef struct { uint8_t in, y0, y1; } LvCornerStep; // (rows alike: how far in, from which to which)
typedef struct { int r; float e; int steps, runs, points; LvCornerStep step[LV_CORNER_R]; LvCornerRun run[3][LV_CORNER_R * 2]; int n[3]; } LvCorner; // (points: no picture with these corners has more)
static void lv_corner_make(LvCorner *c, int r, float e) {
  if (r > LV_CORNER_R) r = LV_CORNER_R;
  memset(c, 0, sizeof *c);
  c->r = r; c->e = e;
  float p[LV_CORNER_R * 8]; // (how far along the curve's sum each eighth of a pixel is)
  for (int k = 0; k < r * 8; k++) { float d = 1 - (k + 0.5f) / (r * 8); p[k] = e == 2 ? d * d : powf(d, e); }
  for (int y = 0; y < r; y++) {
    int last = -1, full = r;
    for (int x = 0; x < r; x++) {
      int in = 0; // (of 64 points in the pixel, how many are inside the curve)
      for (int k = 0; k < 64; k++) in += p[x * 8 + k % 8] + p[y * 8 + k / 8] <= 1;
      if (in >= 56) { full = x; break; }
      int lv = (in + 8) / 16 - 1; // (0 a quarter, 1 a half, 2 three quarters)
      if (lv > 2) lv = 2;
      if (lv >= 0 && last == lv) c->run[lv][c->n[lv] - 1].to = (signed char)(x + 1);
      else if (lv >= 0 && c->n[lv] < LV_CORNER_R * 2) c->run[lv][c->n[lv]++] = (LvCornerRun){(signed char)y, (signed char)x, (signed char)(x + 1)};
      last = lv;
    }
    if (c->steps && c->step[c->steps - 1].in == full) c->step[c->steps - 1].y1 = (uint8_t)(y + 1);
    else c->step[c->steps++] = (LvCornerStep){(uint8_t)full, (uint8_t)y, (uint8_t)(y + 1)};
  }
  c->runs = c->n[0] + c->n[1] + c->n[2];
  c->points = (c->steps * 2 + 1) * 4 + c->runs * 16;
}

typedef struct { float x, y, z, u, v; } LvPoint; // (vita2d's own)
typedef struct { short strip, quads[3]; } LvRound; // (points of the picture itself, a strip; then of each part, four to a piece)
typedef struct { float w, h, sx, sy, k, iu, iv; } LvRoundOf; // (w x h, whole pixels; from sx, sy of its sheet on, k of its pixels to one; iu, iv: one over the sheet's size)

static LvRound lv_round_points(const LvCorner *q, const LvRoundOf *c, LvPoint *m) {
  #define U_(px) (c->sx + (px) * c->k) * c->iu
  #define V_(py) (c->sy + (py) * c->k) * c->iv
  LvRound o = {0};
  LvPoint *p = m;
  const float w = c->w, h = c->h, mid = h - 2 * q->r;
  // the rows: down the top corners, the middle, those of the bottom ones; rows alike as one
  struct { float in, y0, y1; } row[LV_CORNER_R * 2 + 1];
  int n = 0;
  for (int k = 0; k < q->steps; k++) { row[n].in = q->step[k].in; row[n].y0 = q->step[k].y0; row[n++].y1 = q->step[k].y1; }
  if (mid > 0) { if (n && row[n - 1].in == 0) row[n - 1].y1 = h - q->r; else { row[n].in = 0; row[n].y0 = q->r; row[n++].y1 = h - q->r; } }
  for (int k = q->steps - 1; k >= 0; k--) {
    const float in = q->step[k].in, y0 = h - q->step[k].y1, y1 = h - q->step[k].y0;
    if (n && row[n - 1].in == in) row[n - 1].y1 = y1; else { row[n].in = in; row[n].y0 = y0; row[n++].y1 = y1; }
  }
  for (int k = 0; k < n; k++) {
    const float x0 = row[k].in, x1 = w - row[k].in, u0 = U_(x0), u1 = U_(x1), v0 = V_(row[k].y0), v1 = V_(row[k].y1);
    *p++ = (LvPoint){x0, row[k].y0, 0.5f, u0, v0}; *p++ = (LvPoint){x1, row[k].y0, 0.5f, u1, v0};
    *p++ = (LvPoint){x0, row[k].y1, 0.5f, u0, v1}; *p++ = (LvPoint){x1, row[k].y1, 0.5f, u1, v1};
  }
  o.strip = (short)(p - m);
  for (int lv = 0; lv < 3; lv++) {
    for (int j = 0; j < q->n[lv]; j++) {
      const LvCornerRun *r = &q->run[lv][j];
      const float x[2][2] = {{r->from, r->to}, {w - r->to, w - r->from}}, y[2] = {r->row, h - 1 - r->row}; // (at the left, the right; at the top, the bottom)
      const float u[2][2] = {{U_(x[0][0]), U_(x[0][1])}, {U_(x[1][0]), U_(x[1][1])}};
      for (int foot = 0; foot < 2; foot++) {
        const float y0 = y[foot], y1 = y0 + 1, v0 = V_(y0), v1 = V_(y1);
        for (int s = 0; s < 2; s++) {
          *p++ = (LvPoint){x[s][0], y0, 0.5f, u[s][0], v0}; *p++ = (LvPoint){x[s][1], y0, 0.5f, u[s][1], v0};
          *p++ = (LvPoint){x[s][0], y1, 0.5f, u[s][0], v1}; *p++ = (LvPoint){x[s][1], y1, 0.5f, u[s][1], v1};
        }
      }
    }
    o.quads[lv] = (short)(q->n[lv] * 16);
  }
  #undef U_
  #undef V_
  return o;
}
// (which points make the two triangles of each four: the same for all there are)
static void lv_quads(uint16_t *o, int n) { for (int k = 0; k < n; k++, o += 6) { const uint16_t a = (uint16_t)(k * 4); o[0] = a; o[1] = o[3] = (uint16_t)(a + 1); o[2] = o[4] = (uint16_t)(a + 2); o[5] = (uint16_t)(a + 3); } }

// ---------- those kept ----------
// By what they're made of. One that's asked for a second time, in another frame, gets a place: one opening is another size in
// every frame, and would only push the others out. The place of one not drawn for a few frames is taken: the GPU's done with it
#define LV_ROUNDS 69
typedef struct { float w, h, sx, sy, k, iu, iv, e; int r; } LvRoundKey;
typedef struct { unsigned tag[LV_ROUNDS], used[LV_ROUNDS]; LvRoundKey key[LV_ROUNDS]; LvRound is[LV_ROUNDS]; unsigned seen[128], seen_at[128]; int hint; } LvRounds; // (tag: 0, nothing in it)
static unsigned lv_round_tag(const LvRoundKey *k) {
  uint32_t w[sizeof *k / 4], h = 2166136261u;
  memcpy(w, k, sizeof w);
  for (unsigned i = 0; i < sizeof w / sizeof *w; i++) { h = (h ^ w[i]) * 16777619u; h ^= h >> 15; }
  return h | 1;
}
// Its place, or -1: not to be kept, or no room. *fresh: it's to be put there now. places: how many there's memory for; now: the frame, from 8 on
static int lv_rounds_at(LvRounds *t, const LvRoundKey *k, int places, unsigned now, int *fresh) {
  const unsigned tag = lv_round_tag(k);
  *fresh = 0;
  for (int j = 0, i = t->hint < places ? t->hint : 0; j < places; j++, i = i + 1 < places ? i + 1 : 0) {
    if (t->tag[i] != tag || memcmp(&t->key[i], k, sizeof *k)) continue;
    t->used[i] = now; t->hint = i + 1;
    return i;
  }
  const unsigned s = tag >> 1 & 127, before = now - t->seen_at[s];
  const int again = t->seen[s] == tag && before >= 1 && before <= 2;
  if (t->seen[s] != tag || before) { t->seen[s] = tag; t->seen_at[s] = now; }
  if (!again) return -1;
  int at = -1;
  for (int i = 0; i < places; i++) { if (!t->tag[i]) { at = i; break; } if (now - t->used[i] > 4 && (at < 0 || t->used[i] < t->used[at])) at = i; }
  if (at < 0) return -1;
  t->tag[at] = tag; t->key[at] = *k; t->used[at] = now; t->hint = at + 1;
  *fresh = 1;
  return at;
}
#endif
