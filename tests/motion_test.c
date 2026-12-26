// What everything on the screen moves by (src/app/curves.h, src/app/motion.c): the curves and the spring,
// the clock that counts the screen's frames whether each was drawn or not, lists that scroll, the groups
// and the parts drawn in alone. What matters most is asked of all of them: the same way at 60 frames a
// second, at 30 and at any mix of the two, always to a rest, and never a number that isn't one.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/gxm.h>
// (the little of vita2d and of the graphics that motion.c calls: noted down, or nothing)
enum { SCE_GXM_STENCIL_FUNC_NEVER, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_ZERO, SCE_GXM_STENCIL_OP_REPLACE };
static uint64_t now_us;
uint64_t sceKernelGetProcessTimeWide(void) { return now_us; }
float _vita2d_ortho_matrix[16] = {[0] = 2 / 960.0f, [5] = -2 / 544.0f, [12] = -1, [13] = 1};
static float drawn[4]; static unsigned drawn_col; static int stencil, wiped;
void vita2d_draw_rectangle(float x, float y, float w, float h, unsigned c) { drawn[0] = x; drawn[1] = y; drawn[2] = w; drawn[3] = h; drawn_col = c; }
#define vita2d_get_context() ((SceGxmContext *)0)
static void sceGxmSetFrontStencilRef(SceGxmContext *g, unsigned ref) { (void)g; stencil = (int)ref; }
static void sceGxmSetFrontStencilFunc(SceGxmContext *g, int f, int a, int b, int c, int m, int w) { (void)g; (void)b; (void)c; (void)m; (void)w; if (f == SCE_GXM_STENCIL_FUNC_NEVER && a == SCE_GXM_STENCIL_OP_ZERO) wiped++; if (f == SCE_GXM_STENCIL_FUNC_ALWAYS) stencil = 0; }
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/app/motion.c"

static int bad;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); if (++bad > 20) exit(1); } } while (0)
static unsigned rs = 4242;
static double rnd(void) { rs = rs * 1103515245u + 12345u; return ((rs >> 16) & 0x7fff) / 32768.0; } // 0..1
// A frame of the app: `screens` of the screen's since the one before
static void frame(int screens) { now_us += (uint64_t)(screens * BEAT_US + 0.5); clock_on(now_us); grp_reset(); clip_reset(); }
// (how the frames come: 0 every one, 1 every other one, 2 three in four, 3 as they please)
static int how_long(int way, int k) { return way == 0 ? 1 : way == 1 ? 2 : way == 2 ? 1 + (k % 4 == 3) : 1 + (int)(rnd() * 4); }

static void curves(void) {
  static const struct { const char *name; float (*f)(float); int up; } C[] = {{"out2", cv_out2, 1}, {"out3", cv_out3, 1}, {"out5", cv_out5, 1}, {"in2", cv_in2, 1}, {"soft", cv_soft, 1}, {"01", cv_01, 1}, {"back", cv_back, 0}};
  for (int k = 0; k < 7; k++) {
    CHECK(fabsf(C[k].f(0)) < 1e-6f && fabsf(C[k].f(1) - 1) < 1e-6f, "%s goes from %f to %f", C[k].name, C[k].f(0), C[k].f(1));
    CHECK(C[k].f(-3) == C[k].f(0) && C[k].f(7) == C[k].f(1), "%s goes on outside 0 to 1", C[k].name);
    CHECK(isfinite(C[k].f(NAN)), "%s of what isn't a number", C[k].name);
    float was = C[k].f(0), most = 0;
    for (int i = 1; i <= 1000; i++) { float v = C[k].f(i / 1000.0f); if (C[k].up) CHECK(v >= was - 1e-6f, "%s goes back at %d", C[k].name, i); was = v; if (v > most) most = v; }
    CHECK(C[k].up ? most <= 1 : most > 1.05f && most < 1.15f, "%s goes to %f", C[k].name, most);
  }
  CHECK(cv_bump(0) == 0 && cv_bump(1) == 0 && cv_bump(0.5f) == 1, "the bump");
  CHECK(cv_part(0.3f, 0.2f, 0.4f) > 0.49f && cv_part(0.3f, 0.2f, 0.4f) < 0.51f && cv_part(0.1f, 0.2f, 0.4f) == 0, "a part of the way");
}

static void springs(void) {
  static const float W_[] = {0.05f, 0.15f, 0.3f, 0.55f}, Z[] = {1, 0.9f, 0.7f, 0.42f};
  for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) {
    const float w = W_[i], z = Z[j];
    Spring a = {0, 0}, b = {0, 0};
    float most = 0;
    for (int k = 0; k < 400; k++) { // (one frame at a time, and four at once: the same way)
      const float was = a.x;
      spring_step(&a, 100, w, z, 1);
      if (a.x > most) most = a.x;
      if (k % 4 == 3) { spring_step(&b, 100, w, z, 4); CHECK(fabsf(a.x - b.x) < 0.02f && fabsf(a.v - b.v) < 0.02f, "w %.2f z %.2f: %f in steps of 1, %f in steps of 4", w, z, a.x, b.x); }
      if (z >= 1) CHECK(a.x >= was - 1e-3f, "straight there, it went back at %d", k);
    }
    CHECK(fabsf(a.x - 100) < 0.05f || w < 0.06f, "w %.2f z %.2f: %f after 400 frames", w, z, a.x);
    CHECK(z >= 1 ? most < 100.01f : most < 125 && (z > 0.85f || most > 103), "w %.2f z %.2f: as far as %f", w, z, most);
    Spring c = {5, -3}; // (a very long frame)
    spring_step(&c, 1, w, z, 100000);
    CHECK(isfinite(c.x) && isfinite(c.v) && fabsf(c.x - 1) < 0.01f, "w %.2f z %.2f: a long frame ends at %f", w, z, c.x);
  }
}

static void clock_(void) {
  for (int k = 0; k < 10; k++) frame(1);
  // (ten minutes of a screen's frames, each waking a little late, one in fifty taking two: counted right all along)
  unsigned from = frame_no, n = 0; const uint64_t t0 = now_us;
  for (int k = 0; k < 36000; k++) {
    const int took = rnd() < 0.02 ? 2 : 1;
    n += (unsigned)took;
    now_us = t0 + (uint64_t)(n * BEAT_US + rnd() * 1500);
    clock_on(now_us);
    CHECK(abs((int)(frame_no - from - n)) <= 1, "after %u of the screen's frames it counts %u", n, frame_no - from);
    CHECK(beats >= 1 && beats <= 4 && ft == (float)beats, "%u beats in a frame", beats);
  }
  from = frame_no; now_us += 90000000; clock_on(now_us);
  CHECK(frame_no - from <= 4, "a minute and a half asleep: %u frames at once", frame_no - from);
  from = frame_no; now_us -= 50000000; clock_on(now_us);
  CHECK(frame_no - from <= 4, "the clock set back: %u frames at once", frame_no - from);
  // (frames that don't wait for the screen: what each falls short by is made up for by the next ones)
  from = frame_no; for (int k = 0; k < 1000; k++) { now_us += (uint64_t)(1.3 * BEAT_US); clock_on(now_us); }
  CHECK(abs((int)(frame_no - from) - 1300) <= 1, "a thousand frames of 1.3 of the screen's count as %u", frame_no - from);
  // every(n) and just(at, n): once each, however long the frames are
  for (int way = 0; way < 4; way++) {
    unsigned f0 = frame_no, hits = 0, once = 0, at = frame_no, last = 0;
    for (int k = 0; k < 3000; k++) {
      frame(how_long(way, k));
      if (every(30)) hits++;
      if (just(at, 24)) { once++; last = frame_no; }
    }
    const unsigned due = frame_no / 30 - f0 / 30;
    CHECK(hits == due, "way %d: every(30) came %u times, not %u", way, hits, due);
    CHECK(once == 1 && last - at >= 24 && last - at < 28, "way %d: just() came %u times, at %u", way, once, last - at);
  }
  CHECK(run(0, 20) == 1 && run(frame_no + 5, 20) == 0 && run(frame_no - 40, 20) == 1 && run(frame_no - 10, 20) == 0.5f, "how far something has come");
  unsigned seen = 0;
  CHECK(fresh(&seen) == 1, "never drawn: fresh");
  frame(1); CHECK(fresh(&seen) == 0, "drawn in the frame before: not fresh");
  frame(4); CHECK(fresh(&seen) == 0, "drawn in the (long) frame before: not fresh");
  frame(1); frame(1); frame(1); CHECK(fresh(&seen) == 1, "gone for three frames: fresh");
}

static void lists(void) {
  float end[4][3];
  for (int way = 0; way < 4; way++) {
    // a flick, in the middle and past the end
    for (int c = 0; c < 3; c++) {
      float pos = c == 2 ? -80 : 100, v = c == 1 ? 90 : c == 0 ? 20 : 0;
      const float hi = 700;
      int k = 0;
      for (; k < 2000; k++) {
        frame(how_long(way, k));
        const float was = pos;
        scroll_run(&pos, &v, hi);
        CHECK(isfinite(pos) && pos > -200 && pos < hi + 400, "way %d: scrolled to %f", way, pos);
        if (v == 0 && pos == was) break;
      }
      CHECK(k < 400, "way %d, case %d: still scrolling after %d frames", way, c, k);
      CHECK(pos == floorf(pos) && pos >= 0 && pos <= hi, "way %d, case %d: at rest at %f", way, c, pos);
      end[way][c] = pos;
      CHECK(fabsf(end[way][c] - end[0][c]) < 6, "case %d: %f at 60 frames a second, %f in way %d", c, end[0][c], pos, way);
    }
    // (and on the way there: as far along at the same moment)
    if (way) {
      float a = 0, va = 30, b = 0, vb = 30; const unsigned t0 = frame_no;
      unsigned at[64]; float was[64]; int n = 0;
      for (int k = 0; k < 40; k++) { frame(how_long(way, k)); scroll_run(&b, &vb, 5000); at[n] = frame_no - t0; was[n++] = b; }
      const unsigned t1 = frame_no;
      for (int k = 0, j = 0; j < n; k++) { frame(1); scroll_run(&a, &va, 5000); if (frame_no - t1 == at[j]) { CHECK(fabsf(a - was[j]) < 1.5f, "way %d: %u frames on, %f instead of %f", way, at[j], was[j], a); j++; } }
    }
    float pos = 50, v = NAN; // (a speed that isn't a number: no harm)
    frame(1); scroll_run(&pos, &v, 100); CHECK(pos == 50 && v == 0, "a flick of what isn't a number: %f", pos);
    pos = 30; v = 0; frame(1); for (int k = 0; k < 200; k++) { frame(1); scroll_run(&pos, &v, -60); } CHECK(pos == 0, "a list shorter than its view rests at %f", pos);
    // a strip that comes to rest on one of its things: the one said as it's let go of, however it's let go of
    static const struct { float pos, v; int to; } S[] = {{140, 0, 2}, {150, 0, 2}, {180, 0, 3}, {210, 9, 5}, {700, -12, 7}, {350, 28, 12}, {60, -40, 0}, {-50, 0, 0}, {-50, 20, 4}, {2700, 60, 39}, {2790, 3, 39}, {0, NAN, 0}};
    for (unsigned c = 0; c < sizeof S / sizeof *S; c++) {
      const float step = 70; const int n = 40, to = strip_to(S[c].pos, S[c].v, step, n);
      CHECK(to == S[c].to, "strip %u: to %d", c, to);
      pos = S[c].pos; v = strip_aim(pos, S[c].v, step, n, to);
      CHECK(isfinite(v) && (!isfinite(S[c].v) || fabsf(v - S[c].v) < 36 * 0.06f + 0.01f || S[c].pos < 0), "strip %u: let go at %f, it goes at %f", c, S[c].v, v);
      int j = 0; float gone = pos;
      for (; j < 600; j++) { frame(how_long(way, j)); if (!strip_run(&pos, &v, step, n, to)) break; CHECK(fabsf(pos - gone) < 200, "strip %u: from %f to %f", c, gone, pos); gone = pos; }
      CHECK(pos == to * step && j < 300, "way %d, strip %u: at %f after %d frames, not at %d", way, c, pos, j, to);
    }
    // (aimed at another than the one it would have come to: a locked one passed over)
    pos = 210; v = strip_aim(pos, 9, 70, 40, 6); for (int j = 0; j < 600 && (frame(how_long(way, j)), strip_run(&pos, &v, 70, 40, 6)); j++) {}
    CHECK(pos == 420, "way %d: aimed at the seventh, it's at %f", way, pos);
    // brought into sight
    Glide g = {0}; pos = 0; v = 0;
    glide_see(&g, pos, v, 900, 1000, 400, 1200);
    int k = 0; for (; k < 400 && (frame(how_long(way, k)), glide_run(&g, &pos, &v, 1200)); k++) {}
    CHECK(pos == 600 && !g.on, "way %d: brought to %f", way, pos);
    glide_see(&g, pos, v, 650, 700, 400, 1200); CHECK(!g.on, "already in sight, it moved");
    glide_see(&g, pos, v, 5000, 5100, 400, 1200); CHECK(g.to == 1200, "past the last place: %f", g.to);
    frame(1); glide_run(&g, &pos, &v, 800); CHECK(!g.on, "a list made shorter: still on its way to where it no longer goes");
  }
}

static void numbers(void) {
  for (int way = 0; way < 4; way++) {
    float x = 0; int k = 0;
    for (; k < 1000 && x != 100; k++) { frame(how_long(way, k)); glide(&x, 100, 0.2f, 0.01f); }
    CHECK(x == 100 && k < 100, "way %d: glides to %f in %d frames", way, x, k);
    // two hundred bars at once, each its own number (more than there's room for: no harm, and no mix-up of those kept)
    for (int f = 0; f < 200; f++) { frame(1); for (int b = 0; b < 60; b++) { float s = follow_from(key_of(4, (float)b, 7), 0, (float)b, 0.2f); CHECK(s >= -0.01f && s <= b + 0.01f, "bar %d shows %f", b, s); } }
    for (int b = 0; b < 60; b++) { float s = follow_from(key_of(4, (float)b, 7), 0, (float)b, 0.2f); CHECK(fabsf(s - b) < 0.05f * (b + 1), "bar %d rests at %f", b, s); }
    for (int f = 0; f < 50; f++) { frame(1); for (int b = 0; b < 300; b++) CHECK(isfinite(follow_from(key_of(5, (float)b, 7), 0, (float)b, 0.2f)), "too many bars"); }
    // the light behind the chosen one
    Slide s = {0};
    frame(1); slide_to(&s, 10, 50); frame(1);
    float widest = 0;
    for (k = 0; k < 400; k++) { frame(how_long(way, k)); const int going = slide_to(&s, 300, 50); if (s.r.x - s.l.x > widest) widest = s.r.x - s.l.x; CHECK(s.r.x - s.l.x > 40, "the light is %f wide", s.r.x - s.l.x); if (!going) break; }
    CHECK(s.l.x == 300 && s.r.x == 350 && widest > 60 && k < 120, "way %d: the light at %f to %f, at its widest %f, after %d", way, s.l.x, s.r.x, widest, k);
    // pressed and let go, more of them than there's room for
    for (int f = 0; f < 30; f++) { frame(1); for (int b = 0; b < 20; b++) CHECK(isfinite(sink(key_of(1, (float)b, 0), 1)), "pressed"); }
    frame(1); float low = sink(key_of(1, 3, 0), 1);
    for (int f = 0; f < 200; f++) { frame(how_long(way, f)); sink(key_of(1, 3, 0), 0); }
    CHECK(low <= 1 && sink(key_of(1, 3, 0), 0) == 1, "let go of, it rests at %f", sink(key_of(1, 3, 0), 0));
  }
}

static void groups(void) {
  frame(1);
  float rest[16]; memcpy(rest, _vita2d_ortho_matrix, sizeof rest);
  {
    GROUP(10.5f, -4, 0.5f, 100, 100, 0.5f);
    CHECK(grp_soft(), "between pixels: its edges are to be soft");
    const float *m = _vita2d_ortho_matrix;
    // (the group's middle stays where it is, moved by 10.5 and -4)
    CHECK(fabsf((m[0] * 100 + m[12]) - (rest[0] * 110.5f + rest[12])) < 1e-5f && fabsf((m[5] * 100 + m[13]) - (rest[5] * 96 + rest[13])) < 1e-5f, "a group's middle");
    CHECK(grp_col(0xFF112233u) == 0x80112233u, "half there: %08x", grp_col(0xFF112233u));
    vita2d_draw_rectangle(0, 0, 20, 1, 0xFFFFFFFFu);
    CHECK(drawn[3] == 2 && drawn_col >> 24 == 0x80, "a line of a pixel in a group half the size is drawn %f high", drawn[3]);
    { GROUP(0, 0, 1, 0, 0, 0); drawn_col = 7; vita2d_draw_rectangle(0, 0, 9, 9, 0xFFFFFFFFu); CHECK(drawn_col == 7, "nothing of it shows, and it's drawn"); }
    { GROUP(NAN, 0, 1, 0, 0, 1); CHECK(grp.sc == 0.5f && isfinite(grp.x), "a group moved by what isn't a number"); }
    { GROUP_NONE(); CHECK(!memcmp(_vita2d_ortho_matrix, rest, sizeof rest), "out of every group"); }
  }
  CHECK(!memcmp(_vita2d_ortho_matrix, rest, sizeof rest) && grp_n == 0, "the group's end puts everything back");
  for (int k = 0; k < 40; k++) grp_push(grp_with(1, 0, 1, 0, 0, 1)); // (deeper than there's room for)
  for (int k = 0; k < 60; k++) grp_pop();
  CHECK(!memcmp(_vita2d_ortho_matrix, rest, sizeof rest) && grp_n == 0, "forty groups deep, and out again");
  grp_push(grp_with(3, 0, 1, 0, 0, 1)); frame(1);
  CHECK(!memcmp(_vita2d_ortho_matrix, rest, sizeof rest), "one left over is gone by the next frame");
  // parts drawn in alone, one in another
  {
    CLIP(10, 10, 100, 100);
    CHECK(stencil == 1 && drawn[0] == 10 && drawn[2] == 90, "a part's mark");
    { CLIP(50, 0, 200, 60); CHECK(stencil == 2 && drawn[0] == 50 && drawn[1] == 10 && drawn[2] == 50 && drawn[3] == 50, "a part inside a part: %f %f %f %f", drawn[0], drawn[1], drawn[2], drawn[3]); }
    CHECK(stencil == 3 && drawn[2] == 90, "back to the outer one: mark %d", stencil);
  }
  CHECK(stencil == 0 && cut_n == 0, "and to none");
  for (int k = 0; k < 600; k++) { CLIP(0, 0, 10, 10); CHECK(stencil >= 1 && stencil <= 250, "mark %d", stencil); }
  CHECK(wiped == 2, "600 marks in a frame: wiped %d times", wiped);
  for (int k = 0; k < 20; k++) clip_to(0, 0, 10, 10);
  for (int k = 0; k < 20; k++) clip_off();
  CHECK(cut_n == 0, "twenty deep, and out again");
}

int main(void) {
  curves(); springs(); clock_(); lists(); numbers(); groups();
  if (!bad) printf("motion: ok (the same at 60, 45, 30 and mixed frames a second)\n");
  return bad != 0;
}
