// What's made up between two pictures of a video (src/media/tween.h), so that something new is on every screen: a made-up
// scene that slides, zooms, turns and has things crossing it, each picture between two known, and what's drawn compared with it, by
// the very triangles the app hands the GPU; two that are the same; a cut; every size and shape a video has, down to the smallest;
// and noise, with nothing read or written where it shouldn't be.
#include "../src/media/tween.h"
#include <math.h>
#include <stdio.h>
static int bad;
#define CHECK(ok, ...) do { if (!(ok)) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); bad = 1; } } while (0)

// ---- the scene ----
// (a cloth of soft waves of many sizes, endless and nowhere the same; the light at a place of it)
static double cloth(double x, double y) {
  return 128 + 30 * sin(x * 0.031 + 1.3 * sin(y * 0.011)) + 26 * sin(y * 0.043 + 1.7 * sin(x * 0.017)) + 16 * sin((x + y) * 0.093) * sin((x - 2 * y) * 0.037) + 12 * sin(x * 0.21 + y * 0.05) * sin(y * 0.17);
}
enum { SLIDES, SLIDES_FAR, ZOOMS, TURNS, CROSSES, UPWARD, KINDS };
static const char *const KIND[] = {"slides", "slides far", "zooms", "turns", "a ball crosses", "slides upward"};
static double scene(int kind, double t, double x, double y, int w, int h) { // (t: 0 the one before, 1 the one after)
  const double k = w > h ? w / 1920.0 : h / 1920.0, X = x / k, Y = y / k, cx = w / 2.0 / k, cy = h / 2.0 / k;
  if (kind == SLIDES) return cloth(X - 34 * t, Y + 9 * t);
  if (kind == SLIDES_FAR) return cloth(X + 170 * t, Y - 60 * t);
  if (kind == UPWARD) return cloth(X, Y + 48 * t);
  if (kind == ZOOMS) { const double z = 1 / (1 + 0.05 * t); return cloth(cx + (X - cx) * z, cy + (Y - cy) * z); }
  if (kind == TURNS) { const double a = 0.05 * t, c = cos(a), s = sin(a); return cloth(cx + (X - cx) * c + (Y - cy) * s, cy - (X - cx) * s + (Y - cy) * c); }
  const double bx = cx - 200 + 60 * t, by = cy + 20 * t, r = hypot(X - bx, Y - by), in = r > 262 ? 0 : r < 258 ? 1 : (262 - r) / 4;
  return cloth(X, Y) * (1 - in) + in * (255 - cloth(X - bx + 900, Y - by));
}
static void drawn(uint8_t *p, int kind, double t, int w, int h, int pitch) {
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { const double v = scene(kind, t, x + 0.5, y + 0.5, w, h); p[y * pitch + x] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v + 0.5); }
}
// ---- the GPU ----
static double seen(const uint8_t *p, int w, int h, int pitch, double u, double v) { // (between four of its pixels)
  u -= 0.5; v -= 0.5;
  if (u < 0) u = 0;
  if (v < 0) v = 0;
  if (u > w - 1.001) u = w - 1.001;
  if (v > h - 1.001) v = h - 1.001;
  const int x = (int)u, y = (int)v;
  const double a = u - x, b = v - y;
  const uint8_t *q = p + y * pitch + x;
  return (q[0] * (1 - a) + q[1] * a) * (1 - b) + (q[pitch] * (1 - a) + q[pitch + 1] * a) * b;
}
static float out[2000 * 1200]; static uint8_t met[2000 * 1200];
static double strip(const LvTweenPoint *p, int n, const uint8_t *tex, int w, int h, int pitch, double much) { // (over what's there, `much` of it; how much of the picture it covers)
  memset(met, 0, (size_t)w * (size_t)h);
  for (int k = 0; k + 2 < n; k++) {
    const LvTweenPoint *a = p + k, *b = a + 1, *c = a + 2;
    const double area = (double)(b->x - a->x) * (c->y - a->y) - (double)(c->x - a->x) * (b->y - a->y);
    if (area == 0) continue;
    const int x0 = (int)floor(fmin(a->x, fmin(b->x, c->x))), x1 = (int)ceil(fmax(a->x, fmax(b->x, c->x))), y0 = (int)floor(fmin(a->y, fmin(b->y, c->y))), y1 = (int)ceil(fmax(a->y, fmax(b->y, c->y)));
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
      const double X = x + 0.5, Y = y + 0.5, wb = ((X - a->x) * (c->y - a->y) - (c->x - a->x) * (Y - a->y)) / area, wc = ((b->x - a->x) * (Y - a->y) - (X - a->x) * (b->y - a->y)) / area, wa = 1 - wb - wc;
      if (wa < -1e-9 || wb < -1e-9 || wc < -1e-9 || x < 0 || y < 0 || x >= w || y >= h || met[y * w + x]) continue;
      met[y * w + x] = 1;
      const double l = seen(tex, w, h, pitch, wa * a->u + wb * b->u + wc * c->u, wa * a->v + wb * b->v + wc * c->v);
      out[y * w + x] = (float)(out[y * w + x] * (1 - much) + l * much);
    }
  }
  long all = 0;
  for (long k = 0; k < (long)w * h; k++) all += met[k];
  return (double)all / ((double)w * h);
}
static LvTweenPoint pts[LV_TW_POINTS];
static double db(double sum, double n) { return 10 * log10(65025 / (sum / n + 0.05)); }

static LvSmallPic s[2];
static LvTween t;
static uint8_t a[1200 * 2000], b[1200 * 2000];

static void moves(void) {
  static const struct { int w, h; } SIZE[] = {{960, 540}, {540, 960}, {640, 480}, {426, 240}};
  printf("what's between two, against what was there: dB (the one before again; the two mixed; made up)\n");
  for (int z = 0; z < 4; z++) for (int kind = 0; kind < KINDS; kind++) {
    const int w = SIZE[z].w, h = SIZE[z].h, pitch = (w + 15) & ~15;
    static LvTweens k;
    memset(&k, 0, sizeof k);
    drawn(a, kind, 0, w, h, pitch); drawn(b, kind, 1, w, h, pitch);
    if (!lv_small_pic(&s[0], a, pitch, w, h, 2) || !lv_small_pic(&s[1], b, pitch, w, h, 2)) { CHECK(0, "%d x %d: too small", w, h); continue; }
    lv_tween(&k, &s[0], &s[1], &t);
    CHECK(t.how == LV_TW_MOVES, "%d x %d, %s: taken for %d", w, h, KIND[kind], t.how);
    const int n = lv_tween_points(&t);
    double e[3] = {0};
    const double T = z & 1 ? 0.4 : 0.5;
    const int na = lv_tween_mesh(&t, (float)w, (float)h, (float)T, 0, pts);
    const double ca = strip(pts, na, a, w, h, pitch, 1);
    const int nb = lv_tween_mesh(&t, (float)w, (float)h, (float)T, 1, pts);
    const double cb = strip(pts, nb, b, w, h, pitch, T);
    CHECK(na == n && nb == n && n <= LV_TW_POINTS, "%d and %d points, %d said", na, nb, n);
    CHECK(ca == 1 && cb == 1, "%d x %d: %.4f and %.4f of the picture covered", w, h, ca, cb);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
      const double r = scene(kind, T, x + 0.5, y + 0.5, w, h), p[3] = {a[y * pitch + x], a[y * pitch + x] * (1 - T) + b[y * pitch + x] * T, out[y * w + x]};
      for (int q = 0; q < 3; q++) e[q] += (p[q] - r) * (p[q] - r);
    }
    for (int q = 0; q < 3; q++) e[q] = db(e[q], (double)w * h);
    if (!z) printf("  %-16s %5.1f  %5.1f  %5.1f\n", KIND[kind], e[0], e[1], e[2]);
    CHECK(e[2] > e[0] + (kind == CROSSES ? 2 : 6) && e[2] > e[1] + (kind == CROSSES ? 1 : 3) && e[2] > 23, "%d x %d, %s: %.1f dB made up, %.1f mixed, %.1f the one before", w, h, KIND[kind], e[2], e[1], e[0]);
  }
}
static void same_or_not(void) {
  static LvTweens k;
  const int w = 960, h = 540;
  drawn(a, SLIDES, 0, w, h, w);
  lv_small_pic(&s[0], a, w, w, h, 2); lv_small_pic(&s[1], a, w, w, h, 2);
  lv_tween(&k, &s[0], &s[1], &t);
  CHECK(t.how == LV_TW_STILL, "the same twice: %d", t.how);
  // (something else altogether)
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) b[y * w + x] = (uint8_t)((x / 40 + y / 30) & 1 ? 230 : 20);
  lv_small_pic(&s[1], b, w, w, h, 2);
  lv_tween(&k, &s[0], &s[1], &t);
  CHECK(t.how == LV_TW_CUT, "a cut: %d", t.how);
  // (a scene fading: mixed, nothing torn)
  for (int k2 = 0; k2 < w * h; k2++) b[k2] = (uint8_t)(a[k2] * 9 / 10);
  lv_small_pic(&s[1], b, w, w, h, 2);
  lv_tween(&k, &s[0], &s[1], &t);
  int most = 0;
  for (int q = 0; q < (t.gw + 1) * (t.gh + 1); q++) { if (abs(t.at[q].x) > most) most = abs(t.at[q].x); if (abs(t.at[q].y) > most) most = abs(t.at[q].y); }
  CHECK(t.how != LV_TW_CUT && most <= 6 * 16, "a fade: %d, moved by up to %.1f", t.how, most / 16.0);
}
// (every size there may be, on memory of just that size, and noise, whatever comes of it)
static void sizes(void) {
  static const int W_[] = {2, 16, 30, 62, 64, 66, 98, 128, 160, 176, 200, 256, 258, 320, 352, 426, 480, 512, 514, 640, 848, 854, 960, 1024, 1280, 1920}, H_[] = {2, 16, 48, 64, 90, 120, 144, 240, 272, 360, 480, 540, 720, 1080};
  static LvTweens k;
  int n = 0, none = 0;
  unsigned r = 7;
  for (unsigned x = 0; x < sizeof W_ / sizeof *W_; x++) for (unsigned y = 0; y < sizeof H_ / sizeof *H_; y++) for (int turn = 0; turn < 2; turn++) {
    const int w = turn ? H_[y] : W_[x], h = turn ? W_[x] : H_[y], pitch = (w + 15) & ~15;
    uint8_t *p[2];
    int there = 1;
    for (int q = 0; q < 2; q++) {
      const size_t size = (size_t)pitch * (size_t)h;
      p[q] = malloc(size);
      for (size_t i = 0; i < size; i++) { r = r * 1103515245u + 12345u; p[q][i] = (uint8_t)(r >> 20); }
      there &= lv_small_pic(&s[q], p[q], pitch, w, h, 1 + (int)(x & 1)) != 0;
    }
    if (there) {
      lv_tween(&k, &s[0], &s[1], &t);
      CHECK(t.gw >= 1 && t.gh >= 1 && t.gw * 8 * t.by <= w && t.gh * 8 * t.by <= h && t.gw <= LV_TW_SIDE && t.gh <= LV_TW_SIDE, "%d x %d: a grid of %d x %d by %d", w, h, t.gw, t.gh, t.by);
      const int m = lv_tween_mesh(&t, (float)w, (float)h, 0.3f, 1, pts);
      for (int i = 0; i < m; i++) if (!(pts[i].x >= 0 && pts[i].x <= (float)w && pts[i].y >= 0 && pts[i].y <= (float)h && pts[i].u >= 0 && pts[i].u <= (float)w && pts[i].v >= 0 && pts[i].v <= (float)h)) { CHECK(0, "%d x %d: a point outside: %f %f, %f %f", w, h, pts[i].x, pts[i].y, pts[i].u, pts[i].v); break; }
      n++;
    } else { none++; CHECK(w < 128 || h < 128 || w > h * 7 || h > w * 7, "%d x %d: nothing made", w, h); }
    free(p[0]); free(p[1]);
  }
  printf("  %d sizes and shapes, %d too small for it\n", n + none, none);
}
int main(void) {
  moves();
  same_or_not();
  sizes();
  printf(bad ? "tween: FAILED\n" : "tween: ok\n");
  return bad;
}
