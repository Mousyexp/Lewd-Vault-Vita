// Motion: the clock everything moves by, and whole parts of a screen moved, grown or faded as one.
// (part of main.c's one translation unit: #included there, in order; see main.c)
#include "curves.h"
#include <psp2/gxm.h>
// ---------- the clock ----------
// Everything goes by the screen's own frames, 60 a second (59.94), whether the app drew one for each of them or
// not: a frame that took two moves things twice as far, and nothing is ever slowed down or cut short by it.
#define BEAT_US 16683.35
static unsigned frame_no;  // the screen's frames gone by: the time, for all that moves and for every timer
static unsigned drawn_no;  // the frames drawn: for what's about the drawing itself (what the GPU may still read)
static unsigned beats = 1; // how many of the screen's the last one drawn took: 1 at full speed, never more than 4
static float ft = 1;       // (the same, to reckon with)
static float frame_len_ms = 16.667f; // (the last frame's length, uncapped)
static int idle_beat;      // (the last frame waited a beat more on purpose: idle; not a slow frame)
static uint64_t frame_t0;  // (when this frame's work began)
static void clock_on(uint64_t now) {
  static uint64_t last;
  static double over; // (what the whole frames counted so far fell short by, or went past: made up for by the next ones)
  const double gone = last && now > last ? (double)(now - last) : BEAT_US; // (a clock set back: as one frame)
  double n = fmin(4, gone / BEAT_US + over); // (a long wait, a sleep: as one slow frame, not a jump)
  const int k = n < 1 ? 1 : (int)(n + 0.5);
  over = fmin(0.5, fmax(-0.5, n - k));
  frame_len_ms = gone / 1000.0 - (idle_beat ? 16.667 : 0); // (as it was: the test kit's measures)
  last = frame_t0 = now;
  beats = (unsigned)k; ft = (float)k;
  *(volatile unsigned *)&frame_no = frame_no + beats; drawn_no++; // (in one go: the debug build's other threads look at it)
}
// Whether this frame has done enough: pictures that came in wait for the next one, so a batch of
// them never makes one frame late (the first each frame always goes in: they keep coming)
static int frame_busy(void) { return sceKernelGetProcessTimeWide() - frame_t0 > 5000; }
// Once every n of the screen's frames (never skipped over by a frame that took two)
static int every(unsigned n) { return frame_no / n != (frame_no - beats) / n; }
// n of the screen's frames gone by since `at`, as of this very frame: a finger held that long, once
static int just(unsigned at, unsigned n) { unsigned a = frame_no - at; return a >= n && a < n + beats; }
// Whether something drawn only now and then wasn't drawn in the frame before: it has just come up
static int fresh(unsigned *seen) { int f = !*seen || drawn_no - *seen > 2; *seen = drawn_no; return f; }

// (whether anything moved in the frame drawn: as long as something does, every one of the screen's frames is
//  drawn. What only breathes or floats, for ever, doesn't count: the battery saver doesn't draw more for it)
static unsigned live_no;
static void live(void) { live_no = drawn_no; }
// How far something begun at `at` (0: never) and n frames long has come, 0 to 1. One that's to begin later: 0.
static float run(unsigned at, float n) {
  if (!at) return 1;
  int a = (int)(frame_no - at);
  if (a >= n) return 1;
  live();
  return a <= 0 ? 0 : a / n;
}
static unsigned now_at(void) { return frame_no ? frame_no : 1; } // (when something begins: never 0, which is "not at all")
// Up and down for ever, -1 to 1: a breath, something floating. `by`: how much of a turn (6.28) each frame
static float wave(float by, float from) { return sinf(fmodf(frame_no * by, 6.2831853f) + from); }
// Up and back down for `n` frames, then still until `each` frames have gone by since it began: a heart that beats now and then
static float beat(float each, float n) { return cv_bump(fmodf((float)frame_no, each) / n); }
// On and on for ever, `by` each frame, from 0 again at `round`: stripes sliding, hearts rising
static float drift(double by, double round) { return (float)fmod(frame_no * by, round); }
// Round and round, 0 to 1, once every n frames: a wait, a shine passing
static float turning(float n) { live(); return fmodf((float)frame_no, n) / n; }

static float ease(float k) { return ft == 1 ? k : 1 - powf(1 - k, ft); }  // (x += (target - x) * ease(k))
static float decay(float d) { return ft == 1 ? d : powf(d, ft); }         // (v *= decay(d))
// *x on toward `to`, k of what's left each frame; there once it's as near as `near`
static float glide(float *x, float to, float k, float near) {
  if (*x == to) return to;
  *x += (to - *x) * ease(k);
  if (!(fabsf(to - *x) >= near)) *x = to;
  live();
  return *x;
}
// The same by a spring (curves.h): it sets off softly, and keeps its speed when it's sent elsewhere on the way
static float spring(Spring *s, float to, float w, float z, float near) {
  if (s->x == to && s->v == 0) return to;
  spring_step(s, to, w, z, ft);
  if (!(fabsf(to - s->x) >= near || fabsf(s->v) >= near)) *s = (Spring){to, 0};
  live();
  return s->x;
}

// ---------- lists that scroll ----------
// Dragged past an end, a list follows the finger less than half as far; flicked past it, it's soon stopped; let go,
// it comes back. It moves by fractions of a pixel, and comes to rest on a whole one, where everything's sharp.
static void scroll_drag(float *pos, float by, float hi) {
  if ((*pos < 0 && by < 0) || (*pos > fmaxf(0, hi) && by > 0)) by *= 0.45f;
  *pos += by;
}
static void scroll_rest(float *pos, float hi) {
  if (hi < 0) hi = 0;
  const float to = *pos < 0 ? 0 : *pos > hi ? floorf(hi) : floorf(*pos + 0.5f);
  if (*pos != to) glide(pos, to, *pos < 0 || *pos > hi ? 0.2f : 0.3f, 0.05f);
}
// (a frame of one not held: *v what's left of a flick, in pixels a frame; hi: its last place)
static void scroll_run(float *pos, float *v, float hi) {
  if (!isfinite(*v)) *v = 0;
  if (*v != 0) {
    const float k = *pos < 0 || *pos > fmaxf(0, hi) ? 0.7f : 0.94f, left = decay(k);
    *pos += *v * (1 - left) / (1 - k); // (each of the screen's frames as if it had been drawn)
    *v *= left;
    if (fabsf(*v) < 0.25f) *v = 0;
    live();
  }
  if (*v == 0 || *pos < 0 || *pos > fmaxf(0, hi)) scroll_rest(pos, hi);
}
// A strip with one of its n things always in the middle, `step` pixels from each to the next. Let go of at v pixels a
// frame: the one it'll come to rest on
static int strip_to(float pos, float v, float step, int n) {
  const float end = (pos + (isfinite(v) ? v : 0) / (1 - 0.94f)) / step;
  return end <= 0 || n < 1 ? 0 : end >= n - 1 ? n - 1 : (int)(end + 0.5f);
}
// (how fast it has to be going to rest there. Past an end it's the finger's speed that counts: it goes over, and comes back)
static float strip_aim(float pos, float v, float step, int n, int to) {
  const float end = pos + v / (1 - 0.94f);
  return to == strip_to(pos, v, step, n) && (end < 0 || end > (n - 1) * step) ? v : (to * step - pos) * (1 - 0.94f);
}
// (a frame of it, on its way to that one: 1 it's still moving, 0 it lies on it)
static int strip_run(float *pos, float *v, float step, int n, int to) {
  if (*v != 0) scroll_run(pos, v, (n - 1) * step);
  else if (*pos == to * step) return 0;
  else glide(pos, to * step, 0.22f, 0.3f);
  return 1;
}
// What's drawn in such a list lies on whole pixels, at `at`; this group moves it all by the rest
#define SCROLLED(dx, dy) GROUP(dx, dy, 1, 0, 0, 1)

// A list brought to where something in it is in sight, by a spring: held down, the D-pad moves it on without a stop at every row
typedef struct { int on; float to; Spring s; } Glide;
// (y0 to y1 of the list to be seen, in a view so high; v: how fast it's going; hi: its last place)
static void glide_see(Glide *g, float pos, float v, float y0, float y1, float view, float hi) {
  const float from = g->on ? g->to : pos, to = y0 < from ? y0 : y1 > from + view ? y1 - view : -1;
  if (to < 0) return;
  if (!g->on) g->s.v = v;
  g->on = 1; g->to = floorf(fminf(to, hi));
}
// (a frame of it: 0 when there's nothing of the kind going on)
static int glide_run(Glide *g, float *pos, float *v, float hi) {
  if (g->to > hi) g->on = 0; // (the list's shorter now)
  if (!g->on) return 0;
  g->s.x = *pos; *pos = spring(&g->s, g->to, 0.17f, 1, 0.12f); *v = 0;
  if (*pos == g->to) g->on = 0;
  return 1;
}

// ---------- numbers on their way ----------
// How far a bar has come, a count: shown on its way to where it is now. Kept by a key of its own for as long as
// it's drawn; one not drawn the frame before begins at `from`.
typedef struct { unsigned key, seen; Spring s; } Follow;
static float follow_from(unsigned key, float from, float to, float w) {
  static Follow f[256]; // (looked for in eight places from where its key says: a window of forty lights has room, and is quick)
  const unsigned h = (key * 2654435761u) >> 24;
  int at = -1, old = (int)h;
  for (unsigned k = 0; k < 8; k++) {
    const int i = (int)((h + k) & 255);
    if (f[i].seen && f[i].key == key) { at = i; break; }
    if (f[i].seen < f[old].seen) old = i;
  }
  if (at < 0) { at = old; f[at].seen = 0; }
  if (!f[at].seen || drawn_no - f[at].seen > 2) f[at] = (Follow){key, 0, {from, 0}};
  f[at].seen = drawn_no;
  return spring(&f[at].s, to, w, 1, fmaxf(0.0005f, fabsf(to) * 0.0005f));
}
static float follow(unsigned key, float to) { return follow_from(key, to, to, 0.15f); }
static float on_off(unsigned key, int on) { return follow_from(key, on, on, 0.3f); } // (a light, 0 to 1, as something's chosen or let go of)

// ---------- the light behind the chosen one of a few, side by side ----------
// On its way to another its front edge goes first, so it stretches, and it draws together again as it gets there.
typedef struct { Spring l, r; unsigned seen; } Slide; // (its two sides)
static int slide_to(Slide *s, float x, float w) { // (1 while it's on its way)
  const int here = s->seen && drawn_no - s->seen <= 2, right = x + w > s->r.x;
  s->seen = drawn_no;
  if (!here) { s->l = (Spring){x, 0}; s->r = (Spring){x + w, 0}; return 0; }
  spring(&s->l, x, right ? 0.26f : 0.42f, 1, 0.2f); spring(&s->r, x + w, right ? 0.42f : 0.26f, 1, 0.2f);
  return s->l.x != x || s->r.x != x + w;
}

// ---------- pressed ----------
// How much something under the finger has sunk: 1 at rest, less while it's held, a little past its own size and
// back as it's let go. By a key of its own; at rest it costs a look through the few that aren't.
static float sink(unsigned key, int down) {
  static struct { unsigned key, seen; Spring s; } on[12];
  int at = -1, room = 0;
  for (int k = 0; k < 12; k++) {
    if (on[k].key && drawn_no - on[k].seen > 3) on[k].key = 0;
    if (on[k].key == key) at = k;
    if (!on[k].key) room = k;
  }
  if (!key) return 1;
  if (at < 0) {
    if (!down) return 1;
    at = room; on[at].key = key; on[at].s = (Spring){1, 0};
  }
  on[at].seen = drawn_no;
  const float x = spring(&on[at].s, down ? 0.94f : 1, down ? 0.55f : 0.42f, down ? 1 : 0.42f, 0.0015f);
  if (!down && x == 1 && on[at].s.v == 0) on[at].key = 0;
  return x;
}
// (a key from where something is, and what kind of thing)
static unsigned key_of(int kind, float x, float y) { return 0x80000000u | (unsigned)(kind & 127) << 24 | ((unsigned)(int)x & 4095) << 12 | ((unsigned)(int)y & 4095); }

// ---------- groups ----------
// What's drawn inside a group is moved, grown and faded as one thing, by fractions of a pixel. It costs
// nothing to draw: vita2d gives every shape one matrix from its own places to the screen's, and it's that
// matrix that changes. At rest nothing is changed at all, and everything lies on whole pixels.
extern float _vita2d_ortho_matrix[16]; // (vita2d's, copied by it into each draw)
typedef struct { float sc, x, y, a; } Group; // (sc times its size, then x, y along; a: how much of it shows)
#define GROUPS 16
static Group grp = {1, 0, 0, 1}, grp_in[GROUPS];
static int grp_n;
static void grp_use(void) {
  static float sx, sy, x0, y0;
  float *m = _vita2d_ortho_matrix;
  if (sx == 0) { sx = m[0]; sy = m[5]; x0 = m[12]; y0 = m[13]; }
  m[0] = sx * grp.sc; m[5] = sy * grp.sc; m[12] = x0 + sx * grp.x; m[13] = y0 + sy * grp.y;
}
static void grp_push(Group g) { if (grp_n < GROUPS) grp_in[grp_n] = grp; grp_n++; grp = g; grp_use(); }
static void grp_pop(void) {
  if (grp_n <= 0) return;
  if (--grp_n < GROUPS) { grp = grp_in[grp_n]; grp_use(); }
}
static void grp_back_to(int *n) { while (grp_n > *n) grp_pop(); }
// (the group now, moved by dx, dy, grown sc times about cx, cy, and faded to a)
static Group grp_with(float dx, float dy, float sc, float cx, float cy, float a) {
  if (!isfinite(dx + dy + sc + cx + cy + a)) return grp;
  return (Group){grp.sc * sc, grp.x + grp.sc * (dx + cx * (1 - sc)), grp.y + grp.sc * (dy + cy * (1 - sc)), grp.a * cv_01(a)};
}
// From here to the end of the block it's in, however that's left: all of it moved by dx, dy, grown sc times
// about cx, cy, faded to a. (GROUP_AS: one with a name, to be ended sooner: grp_back_to(&name))
#define NAMED_(a, b) a##b
#define NAMED(a, b) NAMED_(a, b)
#define GROUP_AS(name, g) int name __attribute__((cleanup(grp_back_to))) = grp_n; grp_push(g)
#define GROUP_TO(g) GROUP_AS(NAMED(grp_was_, __COUNTER__), g)
#define GROUP(dx, dy, sc, cx, cy, a) GROUP_TO(grp_with(dx, dy, sc, cx, cy, a))
#define GROUP_NONE() GROUP_TO(((Group){1, 0, 0, 1})) // (out of every group: what stays where it is while its page moves)
// Whether what's drawn now lies between pixels: its edges are softened then, or they'd be seen to step from one
// pixel to the next as it goes. Something whose own place moves by fractions, in no group, says so: SOFT(it moves)
static int soft_on;
static int grp_soft(void) { return soft_on || grp.sc != 1 || grp.x != floorf(grp.x) || grp.y != floorf(grp.y); }
static void soft_back_to(int *was) { soft_on = *was; }
#define SOFT(yes) int NAMED(soft_was_, __COUNTER__) __attribute__((cleanup(soft_back_to))) = soft_on; if (yes) soft_on = 1
// (a frame begins: none left over)
static void grp_reset(void) { if (grp_n || grp.sc != 1 || grp.x != 0 || grp.y != 0 || grp.a != 1) { grp_n = 0; grp = (Group){1, 0, 0, 1}; grp_use(); } }
// A colour as the group shows it
static inline unsigned grp_col(unsigned c) { return grp.a >= 1 ? c : (c & 0x00FFFFFFu) | (unsigned)((c >> 24) * grp.a + 0.5f) << 24; }

// (debug builds count what the GPU's given in a frame: how many draws, and how many pixels they cover, on the screen)
#ifdef LV_DEBUG
typedef struct { unsigned draws; double px; } Gpu;
static Gpu gpu_now, gpu_sum, gpu_most;
static void gpu_box(float x, float y, float w, float h) {
  if (!marks_on) return;
  if (w < 0) { x += w; w = -w; }
  if (h < 0) { y += h; h = -h; }
  const float x0 = fmaxf(0, grp.x + grp.sc * x), y0 = fmaxf(0, grp.y + grp.sc * y), x1 = fminf(960, grp.x + grp.sc * (x + w)), y1 = fminf(544, grp.y + grp.sc * (y + h));
  gpu_now.draws++;
  if (x1 > x0 && y1 > y0) gpu_now.px += (double)(x1 - x0) * (y1 - y0);
}
static void gpu_points(const void *v, size_t each, int strip, size_t n) { // (triangles, their first two numbers where each point is)
  double a = 0;
  if (!marks_on) return;
  gpu_now.draws++;
  for (size_t k = 0; k + 2 < n; k += strip ? 1 : 3) {
    const float *p = (const float *)((const char *)v + k * each), *q = (const float *)((const char *)v + (k + 1) * each), *r = (const float *)((const char *)v + (k + 2) * each);
    const float x0 = grp.x + grp.sc * fminf(p[0], fminf(q[0], r[0])), x1 = grp.x + grp.sc * fmaxf(p[0], fmaxf(q[0], r[0])), y0 = grp.y + grp.sc * fminf(p[1], fminf(q[1], r[1])), y1 = grp.y + grp.sc * fmaxf(p[1], fmaxf(q[1], r[1]));
    if (x1 > 0 && x0 < 960 && y1 > 0 && y0 < 544) a += fabs((double)(q[0] - p[0]) * (r[1] - p[1]) - (double)(r[0] - p[0]) * (q[1] - p[1])) / 2;
  }
  gpu_now.px += fmin(a * grp.sc * grp.sc, 960.0 * 544);
}
typedef vita2d_texture T_;
#define TW_(t) (float)vita2d_texture_get_width(t)
#define TH_(t) (float)vita2d_texture_get_height(t)
static void n_vita2d_draw_rectangle(float x, float y, float w, float h, unsigned c) { gpu_box(x, y, w, h); vita2d_draw_rectangle(x, y, w, h, c); }
static void n_vita2d_draw_texture(const T_ *t, float x, float y) { gpu_box(x, y, TW_(t), TH_(t)); vita2d_draw_texture(t, x, y); }
static void n_vita2d_draw_texture_tint(const T_ *t, float x, float y, unsigned c) { gpu_box(x, y, TW_(t), TH_(t)); vita2d_draw_texture_tint(t, x, y, c); }
static void n_vita2d_draw_texture_scale(const T_ *t, float x, float y, float sx, float sy) { gpu_box(x, y, TW_(t) * sx, TH_(t) * sy); vita2d_draw_texture_scale(t, x, y, sx, sy); }
static void n_vita2d_draw_texture_tint_scale(const T_ *t, float x, float y, float sx, float sy, unsigned c) { gpu_box(x, y, TW_(t) * sx, TH_(t) * sy); vita2d_draw_texture_tint_scale(t, x, y, sx, sy, c); }
static void n_vita2d_draw_texture_tint_part(const T_ *t, float x, float y, float tx, float ty, float tw, float th, unsigned c) { gpu_box(x, y, tw, th); vita2d_draw_texture_tint_part(t, x, y, tx, ty, tw, th, c); }
static void n_vita2d_draw_texture_part_scale(const T_ *t, float x, float y, float tx, float ty, float tw, float th, float sx, float sy) { gpu_box(x, y, tw * sx, th * sy); vita2d_draw_texture_part_scale(t, x, y, tx, ty, tw, th, sx, sy); }
static void n_vita2d_draw_texture_tint_part_scale(const T_ *t, float x, float y, float tx, float ty, float tw, float th, float sx, float sy, unsigned c) { gpu_box(x, y, tw * sx, th * sy); vita2d_draw_texture_tint_part_scale(t, x, y, tx, ty, tw, th, sx, sy, c); }
static void n_vita2d_draw_texture_scale_rotate(const T_ *t, float x, float y, float sx, float sy, float r) { gpu_box(x - TW_(t) * sx / 2, y - TH_(t) * sy / 2, TW_(t) * sx, TH_(t) * sy); vita2d_draw_texture_scale_rotate(t, x, y, sx, sy, r); }
static void n_vita2d_draw_texture_tint_scale_rotate(const T_ *t, float x, float y, float sx, float sy, float r, unsigned c) { gpu_box(x - TW_(t) * sx / 2, y - TH_(t) * sy / 2, TW_(t) * sx, TH_(t) * sy); vita2d_draw_texture_tint_scale_rotate(t, x, y, sx, sy, r, c); }
static void n_vita2d_draw_texture_part_tint_scale_rotate(const T_ *t, float x, float y, float tx, float ty, float tw, float th, float sx, float sy, float r, unsigned c) { gpu_box(x - tw * sx / 2, y - th * sy / 2, tw * sx, th * sy); vita2d_draw_texture_part_tint_scale_rotate(t, x, y, tx, ty, tw, th, sx, sy, r, c); }
static void n_vita2d_draw_array_textured(const T_ *t, SceGxmPrimitiveType mode, const vita2d_texture_vertex *v, size_t n, unsigned c) { gpu_points(v, sizeof *v, mode == SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, n); vita2d_draw_array_textured(t, mode, v, n, c); }
static void n_vita2d_draw_array(SceGxmPrimitiveType mode, const vita2d_color_vertex *v, size_t n) { gpu_points(v, sizeof *v, mode == SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, n); vita2d_draw_array(mode, v, n); }
#define DRAWN(f) n_##f
#else
#define DRAWN(f) (f)
#endif
// Every draw of the app goes through these: in its group's colours, and nothing at all when it wouldn't be seen
#define GRP_DRAW(call, col) do { const unsigned c_ = grp_col(col); if (c_ >> 24) call; } while (0)
static inline void grp_rect(float x, float y, float w, float h, unsigned col) {
  col = grp_col(col);
  if (!(col >> 24)) return;
  if (grp.sc < 1) { // (a line a pixel wide stays one as its page is made smaller, or it would come and go)
    const float least = 1 / grp.sc;
    if (w > 0 && w < least) w = least;
    if (h > 0 && h < least) h = least;
  }
  DRAWN(vita2d_draw_rectangle)(x, y, w, h, col);
}
#define vita2d_draw_rectangle(x, y, w, h, col) grp_rect(x, y, w, h, col)
#define vita2d_draw_texture_tint(t, x, y, col) GRP_DRAW(DRAWN(vita2d_draw_texture_tint)(t, x, y, c_), col)
#define vita2d_draw_texture_tint_scale(t, x, y, sx, sy, col) GRP_DRAW(DRAWN(vita2d_draw_texture_tint_scale)(t, x, y, sx, sy, c_), col)
#define vita2d_draw_texture_tint_part(t, x, y, tx, ty, tw, th, col) GRP_DRAW(DRAWN(vita2d_draw_texture_tint_part)(t, x, y, tx, ty, tw, th, c_), col)
#define vita2d_draw_texture_tint_part_scale(t, x, y, tx, ty, tw, th, sx, sy, col) GRP_DRAW(DRAWN(vita2d_draw_texture_tint_part_scale)(t, x, y, tx, ty, tw, th, sx, sy, c_), col)
#define vita2d_draw_texture_tint_scale_rotate(t, x, y, sx, sy, r, col) GRP_DRAW(DRAWN(vita2d_draw_texture_tint_scale_rotate)(t, x, y, sx, sy, r, c_), col)
#define vita2d_draw_texture_part_tint_scale_rotate(t, x, y, tx, ty, tw, th, sx, sy, r, col) GRP_DRAW(DRAWN(vita2d_draw_texture_part_tint_scale_rotate)(t, x, y, tx, ty, tw, th, sx, sy, r, c_), col)
#define GRP_PLAIN(plain, tinted) do { if (grp.a >= 1) plain; else tinted; } while (0) // (no colour of its own: only faded with its group)
#define vita2d_draw_texture(t, x, y) GRP_PLAIN(DRAWN(vita2d_draw_texture)(t, x, y), vita2d_draw_texture_tint(t, x, y, 0xFFFFFFFFu))
#define vita2d_draw_texture_scale(t, x, y, sx, sy) GRP_PLAIN(DRAWN(vita2d_draw_texture_scale)(t, x, y, sx, sy), vita2d_draw_texture_tint_scale(t, x, y, sx, sy, 0xFFFFFFFFu))
#define vita2d_draw_texture_part_scale(t, x, y, tx, ty, tw, th, sx, sy) GRP_PLAIN(DRAWN(vita2d_draw_texture_part_scale)(t, x, y, tx, ty, tw, th, sx, sy), vita2d_draw_texture_tint_part_scale(t, x, y, tx, ty, tw, th, sx, sy, 0xFFFFFFFFu))
#define vita2d_draw_texture_scale_rotate(t, x, y, sx, sy, r) GRP_PLAIN(DRAWN(vita2d_draw_texture_scale_rotate)(t, x, y, sx, sy, r), vita2d_draw_texture_tint_scale_rotate(t, x, y, sx, sy, r, 0xFFFFFFFFu))
#define vita2d_draw_array_textured(t, mode, v, n, col) GRP_DRAW(DRAWN(vita2d_draw_array_textured)(t, mode, v, n, c_), col)
#define vita2d_pgf_draw_text(f, x, y, col, size, s) GRP_DRAW((void)(vita2d_pgf_draw_text)(f, x, y, c_, size, s), col)
// (vita2d_draw_array has its colours in its points: light.c, the only one to use it, asks grp_col for them)
#define vita2d_draw_array(mode, v, n) DRAWN(vita2d_draw_array)(mode, v, n)

// ---------- a part of the screen drawn in alone ----------
// (vita2d's own way clears a mark over the whole screen first, twice each time: here each part has a mark of
//  its own, and only the part itself is gone over)
typedef struct { float x0, y0, x1, y1; } Cut; // (as it lies on the screen, its group's move and size in it)
#define CUTS 8
static Cut cut_in[CUTS];
static int cut_n, cut_mark;
static void clip_mark(void) {
  SceGxmContext *g = vita2d_get_context();
  const Cut *c = &cut_in[cut_n - 1];
  GROUP_NONE();
  if (++cut_mark > 250) { // (all used, as no frame does: every one wiped)
    sceGxmSetFrontStencilFunc(g, SCE_GXM_STENCIL_FUNC_NEVER, SCE_GXM_STENCIL_OP_ZERO, SCE_GXM_STENCIL_OP_ZERO, SCE_GXM_STENCIL_OP_ZERO, 0xFF, 0xFF);
    (vita2d_draw_rectangle)(0, 0, 960, 544, 0);
    cut_mark = 1;
  }
  sceGxmSetFrontStencilRef(g, (unsigned)cut_mark);
  sceGxmSetFrontStencilFunc(g, SCE_GXM_STENCIL_FUNC_NEVER, SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
  if (c->x1 > c->x0 && c->y1 > c->y0) (vita2d_draw_rectangle)(c->x0, c->y0, c->x1 - c->x0, c->y1 - c->y0, 0);
  sceGxmSetFrontStencilFunc(g, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
}
static void clip_none(void) { sceGxmSetFrontStencilFunc(vita2d_get_context(), SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF); }
// (what's drawn from here on shows only between x0, y0 and x1, y1, and inside the part already on, if there is one)
static void clip_to(float x0, float y0, float x1, float y1) {
  if (cut_n >= CUTS) return;
  Cut c = {x0 * grp.sc + grp.x, y0 * grp.sc + grp.y, x1 * grp.sc + grp.x, y1 * grp.sc + grp.y};
  if (cut_n) { const Cut *o = &cut_in[cut_n - 1]; c = (Cut){fmaxf(c.x0, o->x0), fmaxf(c.y0, o->y0), fminf(c.x1, o->x1), fminf(c.y1, o->y1)}; }
  cut_in[cut_n++] = c;
  clip_mark();
}
static void clip_off(void) { if (cut_n > 0 && --cut_n) clip_mark(); else clip_none(); }
static void clip_back_to(int *n) { while (cut_n > *n) clip_off(); }
// From here to the end of the block it's in
#define CLIP(x0, y0, x1, y1) int cut_was_ __attribute__((cleanup(clip_back_to))) = cut_n; clip_to(x0, y0, x1, y1)
// (a frame begins: its marks all clear, as every scene starts)
static void clip_reset(void) { if (cut_n) { cut_n = 0; clip_none(); } cut_mark = 0; }
