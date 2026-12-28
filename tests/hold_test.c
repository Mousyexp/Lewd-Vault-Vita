// A grid gone through with up or down held (src/app/hold.c): evenly for a second and a half, then faster and faster and never
// in a jump; let go of, to a rest on a card in sight; both ways, to either end, at 60 frames a second and at 30.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/gxm.h>
enum { SCE_GXM_STENCIL_FUNC_NEVER, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_ZERO, SCE_GXM_STENCIL_OP_REPLACE };
static uint64_t now_us;
uint64_t sceKernelGetProcessTimeWide(void) { return now_us; }
float _vita2d_ortho_matrix[16];
void vita2d_draw_rectangle(float x, float y, float w, float h, unsigned c) { (void)x; (void)y; (void)w; (void)h; (void)c; }
#define vita2d_get_context() ((SceGxmContext *)0)
static void sceGxmSetFrontStencilRef(SceGxmContext *g, unsigned ref) { (void)g; (void)ref; }
static void sceGxmSetFrontStencilFunc(SceGxmContext *g, int f, int a, int b, int c, int m, int w) { (void)g; (void)f; (void)a; (void)b; (void)c; (void)m; (void)w; }
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/app/motion.c"
enum { SCE_CTRL_UP = 0x10, SCE_CTRL_RIGHT = 0x20, SCE_CTRL_DOWN = 0x40, SCE_CTRL_LEFT = 0x80 };
#define W 960
#define GAP 8
static struct { float lx, ly; unsigned now; int touching; } in;
#include "../src/app/grid.c"
#include "../src/app/hold.c"

static int bad;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); if (++bad > 20) exit(1); } } while (0)
static unsigned rs = 77;
static int dice(int n) { rs = rs * 1103515245u + 12345u; return (int)((rs >> 16) & 0x7fff) % n; }
static float shape(int k) { static const float A[] = {0.7f, 1.5f, 0.66f, 1.78f, 1, 0.75f, 2.4f, 0.4f}; return A[(k * 2654435761u >> 13) & 7]; }
static void frame(int screens) { now_us += (uint64_t)(screens * BEAT_US + 0.5); clock_on(now_us); grp_reset(); clip_reset(); }
enum { VIEW = 404 };
// The list as the Library has it: a push is a step, then hold_run has it
static Grid g; static Hold h; static Glide gl; static float pos, v; static int sel;
static float hi(void) { return fmaxf(0, g.height + 6 - VIEW); }
static void list(void) {
  unsigned b = stick_dirs();
  if (h.on) b &= ~(SCE_CTRL_UP | SCE_CTRL_DOWN);
  const int before = sel;
  if (b & SCE_CTRL_DOWN) sel = grid_move(&g, sel, 1);
  if (b & SCE_CTRL_UP) sel = grid_move(&g, sel, -1);
  if (sel != before) { const Rect r = g.r[sel]; glide_see(&gl, pos, v, r.y, r.y + r.h + 10, VIEW, hi()); }
  sel = hold_run(&h, &g, sel, hold_push(), &pos, &v, VIEW, hi(), &gl);
  if (!h.on && !glide_run(&gl, &pos, &v, hi())) scroll_run(&pos, &v, hi());
}
static int in_sight(void) { const Rect r = g.r[sel]; return r.y >= pos - 1 && r.y + r.h <= pos + VIEW + 1; }

int main(void) {
  frame(1);
  for (int way = 0; way < 2; way++) for (int size = 0; size < 3; size++) {
    ROW_H = (const int[]){112, 168, 240}[size];
    const int by = way + 1, sec = 60 / by; // (screens a frame, frames a second)
    grid_build(&g, 3000, shape);
    memset(&h, 0, sizeof h); memset(&gl, 0, sizeof gl); pos = v = 0; sel = 0; in.ly = 0;
    for (int k = 0; k < 30; k++) { frame(by); list(); }
    // a short push: one row and no more
    in.ly = 1; for (int k = 0; k < 8 / by; k++) { frame(by); list(); } in.ly = 0;
    for (int k = 0; k < sec; k++) { frame(by); list(); }
    CHECK(g.row[sel] == 1 && in_sight() && pos == floorf(pos), "a short push went to row %d, at %.2f", g.row[sel], pos);
    // held for eight seconds
    float was = pos, wv = 0, at2 = 0, at1 = 0, most = 0; int wsel = sel, late = 0;
    in.ly = 1;
    for (int k = 0; k < 8 * sec; k++) {
      frame(by); list();
      const float sp = (pos - was) / by, t = (float)k / sec;
      CHECK(sp >= -0.01f, "it went back %.2f at %.2f s", -sp, t);
      if (t > 0.5f) CHECK(fabsf(sp - wv) < 2.6f * by, "size %d: from %.1f to %.1f pixels a frame at %.2f s", size, wv, sp, t);
      if (t > 0.7f && t < 1.6f) { if (!at1) at1 = sp; CHECK(fabsf(sp - at1) < 0.06f * at1 + 0.5f, "size %d: %.1f after %.1f in the even part, at %.2f s", size, sp, at1, t); }
      const Rect r = g.r[sel]; // (most of it in sight all along: it goes by a row at a time, the page evenly)
      const float seen = (fminf(r.y + r.h, pos + VIEW) - fmaxf(r.y, pos)) / r.h;
      if (t > 1) CHECK(seen > (size < 2 ? 0.75f : 0.5f), "size %d: %.0f %% of the chosen one in sight at %.2f s", size, seen * 100, t);
      if (t > 3 && sp < wv - 0.2f) late++;
      if (t > 3.9f && !at2) at2 = sp;
      if (sp > most) most = sp;
      if (g.row[sel] < g.row[wsel]) CHECK(0, "from row %d back to %d", g.row[wsel], g.row[sel]);
      was = pos; wv = sp; wsel = sel;
    }
    const float rows = at1 * 60 / (ROW_H + GAP);
    CHECK(rows > 7.5f && rows < 9.5f && at2 > at1 * 1.7f && most > at1 * 5 && most < at1 * 6 && late < 2, "size %d: %.1f rows a second, %.1f times that after 4 s, %.1f at most, slower again %d times", size, rows, at2 / at1, most / at1, late);
    // let go: soon at rest, on a card in sight, on a whole pixel, not far on
    in.ly = 0; was = pos;
    for (int k = 0; k < sec * 3 / 2; k++) { const float p = pos; frame(by); list(); CHECK(pos >= p - 260 && pos <= p + most * by + 1, "let go: from %.1f to %.1f", p, pos); }
    CHECK(!h.on && v == 0 && in_sight() && pos == floorf(pos) && pos - was < most * 8, "let go: %.0f on, %d, %.2f, in sight %d", pos - was, h.on, v, in_sight());
    // slow and let go: at most a row further on
    sel = 900; { const Rect r = g.r[sel]; pos = floorf(r.y - 100); } in.ly = 1; for (int k = 0; k < sec; k++) { frame(by); list(); } in.ly = 0; wsel = sel;
    for (int k = 0; k < sec; k++) { frame(by); list(); }
    CHECK(g.row[sel] - g.row[wsel] <= 1 && in_sight(), "let go in its even part: %d rows on", g.row[sel] - g.row[wsel]);
    // turned round while it's going: it stops, then goes the other way
    in.ly = 1; for (int k = 0; k < 4 * sec; k++) { frame(by); list(); } in.ly = -1; wsel = sel; was = pos;
    for (int k = 0; k < 2 * sec; k++) { const float p = pos; frame(by); list(); CHECK(fabsf(pos - p) < most * by, "turned: %.1f in a frame", pos - p); }
    CHECK(g.row[sel] < g.row[wsel] && pos < was + 400, "turned round: from row %d to %d", g.row[wsel], g.row[sel]);
    // up to the top, on, and down to the end
    in.ly = -1; for (int k = 0; k < 40 * sec && g.row[sel]; k++) { frame(by); list(); } for (int k = 0; k < sec; k++) { frame(by); list(); }
    CHECK(g.row[sel] == 0 && pos == 0 && !h.on, "the top: row %d at %.1f", g.row[sel], pos);
    in.ly = 0.8f; for (int k = 0; k < 60 * sec && g.row[sel] != g.row[g.n - 1]; k++) { frame(by); list(); } for (int k = 0; k < sec; k++) { frame(by); list(); }
    CHECK(g.row[sel] == g.row[g.n - 1] && pos == floorf(hi()) && !h.on, "the end: row %d of %d at %.1f of %.1f", g.row[sel], g.row[g.n - 1], pos, hi());
    // (more of it come: it goes on, slowly again)
    grid_build(&g, 3300, shape); was = pos; for (int k = 0; k < sec; k++) { frame(by); list(); }
    CHECK(pos > was + 100 && pos < was + 2200, "more came: %.0f further", pos - was);
    in.ly = 0;
  }
  // anything at all, on lists of any length that change on the way
  for (int run = 0; run < 400; run++) {
    ROW_H = (const int[]){112, 168, 240}[dice(3)];
    grid_build(&g, dice(4) ? dice(400) : dice(4), shape);
    memset(&h, 0, sizeof h); memset(&gl, 0, sizeof gl); pos = v = 0; sel = 0;
    for (int k = 0; k < 300; k++) {
      if (!dice(25)) in.ly = (const float[]){0, 1, -1, 0.6f, -0.7f}[dice(5)];
      if (!dice(60)) in.now = (const unsigned[]){0, SCE_CTRL_UP, SCE_CTRL_DOWN}[dice(3)];
      in.touching = !dice(40);
      if (!dice(80)) { grid_build(&g, dice(400), shape); if (sel >= g.n) sel = g.n - 1; if (sel < 0) sel = 0; if (pos > hi()) pos = hi(); }
      frame(1 + (dice(5) == 0));
      if (g.n) list();
      CHECK((!g.n || (sel >= 0 && sel < g.n)) && isfinite(pos) && isfinite(v) && isfinite(h.v) && h.v >= 0, "run %d: %d of %d, %f, %f", run, sel, g.n, pos, v);
    }
    in.ly = 0; in.now = 0; in.touching = 0;
    if (g.n) { for (int k = 0; k < 150; k++) { frame(1); list(); } CHECK(!h.on && v == 0 && pos == floorf(pos) && pos >= 0 && pos <= hi() + 1, "run %d: no rest: %d, %f, %f", run, h.on, v, pos); }
  }
  // a side: one step, then after half a second a few a second; none while it was pushed before it was first asked
  int n = 0;
  for (int k = 0; k < 40; k++) { frame(1); n += abs(stick_step(1, 0)); } CHECK(!n, "pushed already: %d steps", n);
  frame(1); stick_step(0, 0);
  for (int k = 0; k < 24; k++) { frame(1); n += stick_step(0.9f, 0.2f); } CHECK(n == 1, "a push: %d steps", n);
  for (int k = 0; k < 60; k++) { frame(1); n += stick_step(0.9f, 0.2f); } CHECK(n >= 4 && n <= 6, "held a second and a half: %d steps", n);
  n = 0; frame(1); stick_step(0.1f, 0); for (int k = 0; k < 10; k++) { frame(1); n += stick_step(-1, 0); } CHECK(n == -1, "the other way: %d", n);
  n = 0; for (int k = 0; k < 40; k++) { frame(1); n += abs(stick_step(0.6f, 0.9f)); } CHECK(!n, "along more than across: %d", n);
  if (bad) return 1;
  printf("hold: ok\n");
  return 0;
}
