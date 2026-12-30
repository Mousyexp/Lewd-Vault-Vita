// The pictures with round corners (src/media/rounded.h): the very triangles they were first made of, point for point, for
// every size, corner and place they come in; and those kept: never one changed that the GPU may still be reading, and what's
// in a place always what was asked for.
#include "../src/media/rounded.h"
#include <stdio.h>
#include <stdlib.h>

// ---------- as it was first written ----------
typedef struct { float x, y, w, h, sx, sy, s; } Cover;
typedef struct { int r; float e; unsigned char full[LV_CORNER_R]; LvCornerRun run[3][LV_CORNER_R * 2]; int n[3]; } Corner;
static void was_corner(Corner *c, int r, float e) {
  memset(c, 0, sizeof *c);
  c->r = r; c->e = e;
  float p[LV_CORNER_R * 8];
  for (int k = 0; k < r * 8; k++) { float d = 1 - (k + 0.5f) / (r * 8); p[k] = e == 2 ? d * d : powf(d, e); }
  for (int y = 0; y < r; y++) {
    int last = -1;
    c->full[y] = (unsigned char)r;
    for (int x = 0; x < r; x++) {
      int in = 0;
      for (int k = 0; k < 64; k++) in += p[x * 8 + k % 8] + p[y * 8 + k / 8] <= 1;
      if (in >= 56) { c->full[y] = (unsigned char)x; break; }
      int lv = (in + 8) / 16 - 1;
      if (lv > 2) lv = 2;
      if (lv >= 0 && last == lv) c->run[lv][c->n[lv] - 1].to = (signed char)(x + 1);
      else if (lv >= 0 && c->n[lv] < LV_CORNER_R * 2) c->run[lv][c->n[lv]++] = (LvCornerRun){(signed char)y, (signed char)x, (signed char)(x + 1)};
      last = lv;
    }
  }
}
static int was_strip(const Corner *q, Cover c, float iu, float iv, LvPoint *m) {
  const float k = 1 / c.s;
  #define CV_AT(px, py) (LvPoint){c.x + (px), c.y + (py), 0.5f, (c.sx + (px) * k) * iu, (c.sy + (py) * k) * iv}
  int n = 0;
  for (int j = 0; j < q->r * 2 + 1; j++) {
    int up = j < q->r, mid = j == q->r;
    float in_ = mid ? 0 : q->full[up ? j : q->r * 2 - j], y0 = up ? j : mid ? q->r : c.h - (q->r * 2 + 1 - j), y1 = mid ? c.h - q->r : y0 + 1;
    if (y1 <= y0) continue;
    if (n && m[n - 2].x == c.x + in_) { m[n - 2] = CV_AT(in_, y1); m[n - 1] = CV_AT(c.w - in_, y1); continue; }
    m[n++] = CV_AT(in_, y0); m[n++] = CV_AT(c.w - in_, y0);
    m[n++] = CV_AT(in_, y1); m[n++] = CV_AT(c.w - in_, y1);
  }
  return n;
}
static int was_part(const Corner *q, Cover c, float iu, float iv, int lv, LvPoint *p) {
  const float k = 1 / c.s;
  int at = 0;
  for (int j = 0; j < q->n[lv]; j++) for (int side = 0; side < 4; side++) {
    const LvCornerRun *u = &q->run[lv][j];
    float y0 = side & 2 ? c.h - 1 - u->row : u->row, x0 = side & 1 ? c.w - u->to : u->from, x1 = side & 1 ? c.w - u->from : u->to;
    p[at] = CV_AT(x0, y0); p[at + 1] = p[at + 3] = CV_AT(x1, y0); p[at + 2] = p[at + 4] = CV_AT(x0, y0 + 1); p[at + 5] = CV_AT(x1, y0 + 1);
    at += 6;
  }
  return at;
}

static int bad;
static int same(const LvPoint *was, LvPoint is, float x, float y) { is.x += x; is.y += y; return !memcmp(was, &is, sizeof is); }
static void compare(void) {
  static const float E[] = {2, 3.5f};
  static uint16_t quads[256 * 6];
  static LvPoint a[4096], b[1200];
  long pics = 0, points = 0;
  lv_quads(quads, 256);
  for (int e = 0; e < 2; e++) for (int r = 2; r <= LV_CORNER_R; r++) {
    Corner q; LvCorner c;
    was_corner(&q, r, E[e]); lv_corner_make(&c, r, E[e]);
    if (memcmp(q.run, c.run, sizeof q.run) || memcmp(q.n, c.n, sizeof q.n) || c.points > 1024) { printf("corner %d %g: another\n", r, (double)E[e]); bad++; }
    for (int t = 0; t < 400; t++) {
      Cover v = {rand() % 1200 - 200, rand() % 800 - 200, 2 * r + (t < 40 ? t % 4 : rand() % 400), 2 * r + (t < 40 ? t / 4 % 4 : rand() % 300), rand() % 900 / (t & 1 ? 1.0f : 7.0f), rand() % 900 / (t & 2 ? 1.0f : 3.0f), t % 3 ? 1 : 0.4f + rand() % 1000 / 700.0f};
      const float iu = 1.0f / (t & 4 ? 1024 : 160), iv = 1.0f / (t & 4 ? 1024 : 226);
      const LvRound m = lv_round_points(&c, &(LvRoundOf){v.w, v.h, v.sx, v.sy, 1 / v.s, iu, iv}, b);
      const int n = was_strip(&q, v, iu, iv, a);
      int no = n != m.strip || n % 4 || m.strip + m.quads[0] + m.quads[1] + m.quads[2] > c.points;
      for (int k = 0; k < n && !no; k++) no = !same(&a[k], b[k], v.x, v.y);
      for (int lv = 0, from = m.strip; lv < 3 && !no; from += m.quads[lv++]) {
        const int w = was_part(&q, v, iu, iv, lv, a);
          no = w != m.quads[lv] / 4 * 6;
        for (int k = 0; k < w && !no; k++) no = !same(&a[k], b[quads[from / 4 * 6 + k]], v.x, v.y);
        points += w;
      }
      if (no && bad++ < 5) printf("r %d e %g, %g x %g: another shape\n", r, (double)E[e], (double)v.w, (double)v.h);
      pics++; points += n;
    }
  }
  printf("%ld pictures, %ld points: as they were first made\n", pics, points);
}

static void said(long kept, long made, long not_) { printf("%ld from what's kept, %ld of them made for it, %ld made as they're drawn\n", kept, made, not_); }
// (cards on a page that's scrolled, a few of them growing, now and then another page: against what's in each place)
static void keep(void) {
  static LvRounds t;
  static LvRoundKey in[LV_ROUNDS]; static unsigned drawn[LV_ROUNDS];
  long kept = 0, made = 0, not_ = 0;
  for (unsigned now = 8; now < 40000; now++) { // (first with room for all of them, then with too little)
    const int page = (int)(now / 700), first = (int)(now % 700) / 6, places = now < 20000 ? LV_ROUNDS : 23;
    if (now == 20000) { said(kept, made, not_); if (kept < not_ * 30 || made > kept / 20) { printf("too few are kept\n"); bad++; } memset(&t, 0, sizeof t); memset(drawn, 0, sizeof drawn); kept = made = not_ = 0; }
    for (int k = 0; k < 34; k++) {
      LvRoundKey key = {100, 150, (float)((first + k) * 104), (float)page, 1, 1 / 1024.0f, 1 / 1024.0f, 2, 12};
      if (k == 7 && now % 50 < 16) key.w += now % 50;                 // (one that's opening)
      if (k == 9) key.sx -= 104;                                      // (the same picture twice in a frame)
      int fresh; const int at = lv_rounds_at(&t, &key, places, now, &fresh);
      if (at < 0) { not_++; continue; }
      if (at >= places) bad++;
      if (fresh) { if (drawn[at] && now - drawn[at] <= 4) bad++; in[at] = key; made++; }
      else if (memcmp(&in[at], &key, sizeof key)) { if (bad++ < 5) printf("frame %u: a place has another's\n", now); }
      drawn[at] = now; kept++;
    }
  }
  said(kept, made, not_);
  if (kept < 19900 * 20) { printf("too few are kept\n"); bad++; }
}
int main(void) {
  compare();
  keep();
  if (bad) { printf("%d BAD\n", bad); return 1; }
  printf("ok\n");
  return 0;
}
