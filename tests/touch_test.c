// The screen's touches (src/app/touch.c): what the panel reports, 60 times a second, made up here, and what
// the app makes of it, frame by frame, at 60 frames a second, at 30 and at any mix with slow ones in between. What
// matters most: a tap is never lost, however short, whatever other finger rests on the glass; and nothing that isn't one is.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define W 960
#define H 544
#define SCE_TOUCH_MAX_REPORT 8
#define SCE_TOUCH_PORT_FRONT 0
typedef uint64_t SceUInt64; typedef uint32_t SceUInt32;
typedef struct { uint8_t id, force; int16_t x, y; uint8_t reserved[8]; uint16_t info; } SceTouchReport;
typedef struct { SceUInt64 timeStamp; SceUInt32 status, reportNum; SceTouchReport report[SCE_TOUCH_MAX_REPORT]; } SceTouchData;
static unsigned frame_no = 100; static float ft = 1;
static int stamps = 1, backwards; // (the reports have their times on them; the newest comes first)
static SceTouchData seen[64]; static int nseen; static uint64_t now = 1000000;
static int sceTouchPeek(SceUInt32 port, SceTouchData *d, SceUInt32 n) {
  int c = nseen < (int)n ? nseen : (int)n;
  (void)port;
  for (int k = 0; k < c; k++) d[backwards ? c - 1 - k : k] = seen[nseen - c + k];
  return c;
}
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/app/touch.c"

static int bad;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); if (++bad > 20) exit(1); } } while (0)
static unsigned rs = 77;
static int rnd(int n) { rs = rs * 1103515245u + 12345u; return (int)((rs >> 12) % (unsigned)n); }

// ---- the panel: fingers put down and lifted, and a report each sixtieth of a second ----
static struct { int on, id, x, y; } down[4];
static int last_id;
static int way, until_frame, waited; // (how the frames come: 0 every report, 1 every other, 2 as they please)
static struct { int taps, x, y, dbl, flicks, moved, touched, panic, was; float dx, dy, fvx; } got;
static void frame(void) {
  frame_no += (unsigned)waited; ft = (float)(waited > 4 ? 4 : waited); waited = 0;
  touch_front();
  got.taps += in.tap; got.dbl += in.dbl; got.flicks += in.flicked; got.panic += in.panic;
  if (in.tap) { got.x = in.tap_x; got.y = in.tap_y; }
  if (in.flicked) got.fvx = in.fvx;
  if (in.touching) { got.touched++; got.moved |= in.moved; got.dx += in.drag_dx; got.dy += in.drag_dy; }
}
static void report(void) {
  SceTouchData t = {0};
  now += 16683;
  t.timeStamp = stamps ? now : 0;
  for (int k = 0; k < 4; k++) if (down[k].on) { t.report[t.reportNum].id = (uint8_t)down[k].id; t.report[t.reportNum].x = (int16_t)(down[k].x * 2); t.report[t.reportNum++].y = (int16_t)(down[k].y * 2); }
  if (nseen == 64) memmove(seen, seen + 1, --nseen * sizeof *seen);
  seen[nseen++] = t;
  waited++;
  if (--until_frame <= 0) { frame(); until_frame = way == 0 ? 1 : way == 1 ? 2 : 1 + rnd(9) / (1 + rnd(4)); }
}
static void put(int k, int x, int y) { down[k].on = 1; down[k].id = last_id = last_id % 100 + 1; down[k].x = x; down[k].y = y; }
static void lift(int k) { down[k].on = 0; }
static void wait(int n) { while (n-- > 0) report(); }
static void clean(void) { for (int k = 0; k < 4; k++) down[k].on = 0; wait(40); memset(&got, 0, sizeof got); }

int main(void) {
  for (int m = 0; m < 5; m++) { // (3: the reports newest first; 4: with no time on them, only as it is now)
    way = m == 2 || m == 3 ? 2 : m == 1; backwards = m == 3; stamps = m != 4;
    for (int n = 0; n < 300; n++) {
      const int x = 60 + rnd(840), y = 40 + rnd(460);
      // a tap, short or slow
      clean(); put(0, x, y); wait(1 + rnd(50)); lift(0); wait(10);
      CHECK(got.taps == 1 && got.x == x && got.y == y && !got.flicks, "way %d: a tap: %d of them, %d flicks", m, got.taps, got.flicks);
      // one whose finger rolls a little
      clean(); put(0, x, y); wait(3); down[0].x += 8; wait(2); down[0].x += 7; down[0].y += 5; wait(3); down[0].x += 2; wait(4); lift(0); wait(10);
      CHECK(got.taps == 1 && !got.flicks, "way %d: a rolling tap: %d of them, %d flicks", m, got.taps, got.flicks);
      // two, one after the other
      clean(); put(0, x, y); wait(4); lift(0); wait(6); put(0, x + 9, y - 6); wait(4); lift(0); wait(10);
      if (way < 2) CHECK(got.taps == 2 && got.dbl == 1, "way %d: twice: %d taps, %d double", m, got.taps, got.dbl);
      else CHECK(got.taps >= 1, "way %d: twice: %d taps", m, got.taps); // (both in one slow frame: one)
      // two thumbs in turn, the second down before the first is up
      if (way < 2) {
        clean(); put(0, 100, y); wait(8); put(1, 800, y); wait(5); lift(0); wait(6); CHECK(got.taps == 1 && got.x == 100, "way %d: the first thumb: %d taps", m, got.taps);
        lift(1); wait(10); CHECK(got.taps == 2 && got.x == 800, "way %d: the second thumb: %d taps, at %d", m, got.taps, got.x);
      }
      // a hand resting on the edge, all the while
      clean(); put(0, rnd(2) ? rnd(30) : W - 1 - rnd(30), y); wait(50); got.taps = 0;
      for (int k = 0; k < 3; k++) { put(1, x, y); wait(5 + rnd(6)); lift(1); wait(12); }
      CHECK(got.taps == 3 && got.x == x, "way %d: with a hand on the edge: %d taps of 3", m, got.taps);
      got.dy = 0; put(1, x, 100); wait(3); for (int k = 0; k < 20; k++) { down[1].y += 9; wait(1); } lift(1); wait(10); // (and a page is dragged)
      CHECK(got.taps == 3 && got.dy > (way == 2 ? 90 : 120) && got.flicks == 1, "way %d: with a hand on the edge: dragged %.0f, %d flicks", m, got.dy, got.flicks);
      lift(0); wait(10); CHECK(got.taps == 3, "way %d: the hand lifted: a tap", m);
      // a drag, and a flick: no taps, and as far as the finger went
      clean(); put(0, x, 100); wait(2); for (int k = 0; k < 15; k++) { down[0].y += 12; wait(1); } lift(0); wait(10);
      CHECK(!got.taps && got.flicks == 1 && got.moved && got.dy <= 180.5f && got.dy > (way == 2 ? 60 : 150), "way %d: a drag: %d taps, %d flicks, %.0f far", m, got.taps, got.flicks, got.dy);
      clean(); put(0, x, 200); wait(1); for (int k = 0; k < 2; k++) { down[0].x += 11; wait(1); } lift(0); wait(10); // (short, and fast)
      CHECK(!got.taps || way, "way %d: a short flick is a tap", m);
      if (!way) CHECK(got.flicks == 1 && got.fvx > 6, "way %d: a short flick: %d, %.1f a frame", m, got.flicks, got.fvx);
      // held till something came of it, and held for long: no tap
      clean(); put(0, x, y); wait(30); touch_used(); wait(6); lift(0); wait(10); CHECK(!got.taps, "way %d: held, and used: a tap", m);
      clean(); put(0, x, y); wait(30); if (in.touching) { in.moved = 1; wait(12); lift(0); wait(10); CHECK(!got.taps, "way %d: held, and marked as moved: a tap", m); }
      clean(); put(0, x, y); wait(90); lift(0); wait(10); CHECK(!got.taps, "way %d: held for long: a tap", m);
      // two fingers: a pinch
      clean(); put(0, 400, 270); put(1, 520, 270); wait(3); CHECK(way == 2 || in.tcount == 2, "way %d: %d fingers", m, in.tcount);
      for (int k = 0; k < 12; k++) { down[0].x -= 7; down[1].x += 7; wait(1); } wait(10); CHECK(in.tcount == 2 && in.multi && in.moved && abs(in.tx - in.t2x) == 288, "way %d: a pinch: %d fingers, %d apart", m, in.tcount, abs(in.tx - in.t2x));
      lift(rnd(2)); wait(3); for (int k = 0; k < 4; k++) down[k].on = 0; wait(10); CHECK(!got.taps, "way %d: a pinch: %d taps", m, got.taps);
      // three together: the panic tap, and nothing else
      clean(); put(0, 200, 200); put(1, 500, 300); put(2, 800, 200); wait(10); for (int k = 0; k < 3; k++) lift(k); wait(10);
      CHECK(got.panic == 1 && !got.taps, "way %d: three fingers: %d, %d taps", m, got.panic, got.taps);
    }
    // whatever fingers do, nothing's left behind: then a tap is a tap
    for (int n = 0; n < 4000; n++) {
      const int k = rnd(4);
      if (rnd(3)) { if (down[k].on) { if (rnd(2)) lift(k); else { down[k].x = (down[k].x + rnd(60) + W - 30) % W; down[k].y = (down[k].y + rnd(60) + H - 30) % H; } } else put(k, rnd(W), rnd(H)); }
      wait(1 + rnd(6));
      CHECK(in.tcount >= 0 && in.tcount <= 4 && in.touching == (in.tcount > 0), "way %d: %d fingers, touching %d", m, in.tcount, in.touching);
      if (n % 40 == 39) { clean(); CHECK(!in.touching && !in.tcount, "way %d: %d fingers left", m, in.tcount); put(0, 300, 300); wait(3); lift(0); wait(10); CHECK(got.taps == 1, "way %d: after anything: %d taps", m, got.taps); }
    }
  }
  if (!bad) printf("touch: every tap found, and nothing else taken for one\n");
  return bad != 0;
}
