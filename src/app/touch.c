// The front panel's fingers: what's touched, dragged, flicked and tapped.
// (part of main.c's one translation unit: #included there, in order; see main.c. Tested by tests/touch_test.c)
// ---------- input ----------
typedef struct {
  unsigned now, pressed, held_ms[32];
  float lx, ly;
  float rx; int r_flick; // the right stick across; a flick of it this frame (-1, 1)
  int touching, tx, ty, tcount, t2x, t2y;
  int multi; // (this touch has had two fingers on at some point: a pinch, not a swipe)
  int tap, tap_x, tap_y, dbl;
  float drag_dx, drag_dy; // since the last frame
  int down_x, down_y, moved, flicked;
  float fvx, fvy;
  unsigned down_frame, last_tap_frame;
  int last_tap_x, last_tap_y;
  float bdx, bdy; // the rear touchpad: how far a finger on it moved since the last frame
  int back_on, back_x0;
  int panic; // (three fingers tapped together: the calculator, at once)
} Input;
static Input in;
static unsigned still_frames; // (since anything was last pressed, touched or still gliding)
static void in_none(void) { in.pressed = 0; in.tap = 0; in.touching = 0; in.flicked = 0; in.ly = 0; in.lx = 0; in.tcount = 0; in.dbl = 0; in.drag_dx = in.drag_dy = 0; in.bdx = in.bdy = 0; } // (something else has the input this frame)

// ---------- fingers on the screen ----------
// Each finger is followed by itself, from where it came down. One of them is what the app sees (tx, ty, a drag, a
// flick); any of them can tap: two thumbs typing in turn each count, the second down before the first is up.
#define TOUCH_BACK 16  // (how much of what the panel saw is looked back at: a quarter of a second)
#define TAP_STILL 12   // (this far from where it came down it's a drag, for what follows a finger...)
#define TAP_ROLL 24    // (...but a short press that rolled this far at most, and wasn't going anywhere, is still a tap)
#define TAP_LONG 60    // (frames: longer isn't one. What's done by holding marks the touch as used: in.moved)
typedef struct { int id, on, x, y, x0, y0, far, used, grip; unsigned at; float vx, vy; } Finger; // (far: how far it's been; used: no tap from it; grip: a hand resting there; vx, vy: its speed, in pixels a frame of the screen's)
static Finger fingers[SCE_TOUCH_MAX_REPORT];
static int finger_main = -1; // (the one the app sees)
static unsigned seen_no;     // (the time of what's being looked at: up to a slow frame before this one's)
static int crowd, pinch;     // (three fingers or more in this touch; two that went somewhere)
// (a finger held has done something by that: nothing more comes of it when it lifts)
static void touch_used(void) { if (finger_main >= 0) fingers[finger_main].used = 1; }

static void finger_tap(const Finger *f, int crowd) {
  const unsigned held = seen_no - f->at;
  const int rolled = f->far > TAP_STILL;
  if (f->used || f->grip || crowd || held >= TAP_LONG || f->far > TAP_ROLL) return;
  if (rolled && (held > 15 || hypotf(f->vx, f->vy) > 6)) return; // (dragged slowly a little way, or flicked)
  if (in.tap) return; // (one a frame)
  in.tap = 1; in.tap_x = f->x; in.tap_y = f->y;
  if (seen_no - in.last_tap_frame < 18 && abs(f->x - in.last_tap_x) < 40 && abs(f->y - in.last_tap_y) < 40) { in.dbl = 1; in.last_tap_frame = 0; }
  else { in.last_tap_frame = seen_no; in.last_tap_x = f->x; in.last_tap_y = f->y; }
}
// What the panel saw at one moment, dt frames of the screen's after the one before
static void touch_seen(const SceTouchData *t, float dt) {
  const float keep = powf(0.5f, dt);
  static int main_was; // (the app saw one a moment ago. Not in.touching: whatever has the input to itself clears that)
  const int c = t->reportNum < SCE_TOUCH_MAX_REPORT ? (int)t->reportNum : SCE_TOUCH_MAX_REPORT;
  static int prev_c;
  // the panic tap: three fingers, landing together (within ~150 ms), apart from each other (not a
  // palm), staying put, never a fourth, lifted within half a second. Anything else isn't it, and a
  // touch of three or more fingers is never a tap either.
  {
    static unsigned g0, tri_at;
    static int maxc, tri_ok, px[3], py[3];
    if (c > 0 && !prev_c) { g0 = seen_no; maxc = 0; tri_ok = 1; tri_at = 0; }
    if (c > maxc) maxc = c;
    if (c > 3) tri_ok = 0;
    if (c == 3 && !tri_at) {
      if (seen_no - g0 > 9) tri_ok = 0;
      tri_at = seen_no;
      for (int k = 0; k < 3; k++) { px[k] = t->report[k].x / 2; py[k] = t->report[k].y / 2; }
      for (int a = 0; a < 3; a++)
        for (int b = a + 1; b < 3; b++)
          if (abs(px[a] - px[b]) + abs(py[a] - py[b]) < 40) tri_ok = 0;
    } else if (c == 3 && tri_at) {
      // (each finger near one of where they landed: the reports' order can change)
      for (int k = 0; k < 3; k++) {
        int near = 0;
        for (int j = 0; j < 3; j++) near |= abs(t->report[k].x / 2 - px[j]) < 24 && abs(t->report[k].y / 2 - py[j]) < 24;
        if (!near) tri_ok = 0;
      }
    }
    if (c == 0 && prev_c && tri_at && tri_ok && maxc == 3 && seen_no - g0 <= 30) in.panic = 1;
    prev_c = c;
  }
  // those lifted
  int up = -1;
  for (int k = 0; k < SCE_TOUCH_MAX_REPORT; k++) {
    Finger *f = &fingers[k];
    if (!f->on) continue;
    int here = 0;
    for (int j = 0; j < c; j++) here |= t->report[j].id == f->id;
    if (here) continue;
    f->on = 0;
    // (two that came down together, or one of which went somewhere: a pinch, not taps)
    int with = crowd || pinch;
    for (int j = 0; j < SCE_TOUCH_MAX_REPORT; j++) if (j != k && fingers[j].on && !fingers[j].grip && (fingers[j].far > TAP_STILL || abs((int)(fingers[j].at - f->at)) < 5)) { with = 1; fingers[j].used = 1; }
    finger_tap(f, with);
    if (k == finger_main) { up = k; in.fvx = f->vx; in.fvy = f->vy; }
  }
  if (up >= 0) finger_main = -1;
  // those there, and those just down
  int fresh = -1;
  for (int j = 0; j < c; j++) {
    const int x = t->report[j].x / 2, y = t->report[j].y / 2;
    int at = -1, room = -1;
    for (int k = 0; k < SCE_TOUCH_MAX_REPORT; k++) { if (fingers[k].on && fingers[k].id == t->report[j].id) at = k; else if (!fingers[k].on && room < 0) room = k; }
    if (at < 0) {
      if (room < 0) continue;
      fingers[room] = (Finger){.id = t->report[j].id, .on = 1, .x = x, .y = y, .x0 = x, .y0 = y, .at = seen_no};
      fresh = room;
      continue;
    }
    Finger *f = &fingers[at];
    if (at == finger_main) { in.drag_dx += x - f->x; in.drag_dy += y - f->y; }
    f->vx = f->vx * keep + (x - f->x) / dt * (1 - keep);
    f->vy = f->vy * keep + (y - f->y) / dt * (1 - keep);
    f->x = x; f->y = y;
    const int off = abs(x - f->x0) > abs(y - f->y0) ? abs(x - f->x0) : abs(y - f->y0);
    if (off > f->far) f->far = off;
  }
  // (the hand that holds the Vita, a thumb or a palm resting on its edge, isn't what's meant once another finger
  //  comes: it's left out until it lifts. It took every tap with it)
  if (fresh >= 0 && finger_main >= 0) {
    Finger *f = &fingers[finger_main];
    if (f->far <= TAP_STILL && seen_no - f->at > 30 && (f->x0 < 40 || f->x0 >= W - 40 || f->y0 < 24 || f->y0 >= H - 24)) { f->grip = 1; finger_main = -1; }
  }
  // the one the app sees: the same as before while it's there, else the one that's been there longest
  int now = 0, other = -1;
  for (int k = 0; k < SCE_TOUCH_MAX_REPORT; k++) if (fingers[k].on && !fingers[k].grip) now++;
  if (finger_main < 0)
    for (int k = 0; k < SCE_TOUCH_MAX_REPORT; k++) {
      if (!fingers[k].on || fingers[k].grip || (finger_main >= 0 && (int)(fingers[k].at - fingers[finger_main].at) >= 0)) continue;
      finger_main = k;
    }
  if (now >= 3) crowd = 1;
  if (finger_main < 0) {
    if (main_was && up >= 0 && (fingers[up].far > TAP_STILL || pinch) && !in.tap) in.flicked = 1;
    main_was = crowd = pinch = 0;
    return;
  }
  Finger *f = &fingers[finger_main];
  if (finger_main + 1 != main_was || up >= 0) { // (another one than before, or the first)
    in.down_x = f->x0; in.down_y = f->y0; in.down_frame = f->at;
    if (!main_was) in.multi = 0;
    main_was = finger_main + 1;
    in.drag_dx = in.drag_dy = 0; // (no jump from one's place to the other's)
  }
  for (int k = 0; k < SCE_TOUCH_MAX_REPORT; k++) if (k != finger_main && fingers[k].on && !fingers[k].grip) other = k;
  if (other >= 0) {
    if (!in.multi) f->vx = f->vy = 0;
    in.multi = 1;
    if (f->far > TAP_STILL || fingers[other].far > TAP_STILL) pinch = 1;
  }
}

// The front panel, once a frame: everything it saw since the last one, oldest first, not only how it is now. A tap
// shorter than a slow frame came and went unseen
static void touch_front(void) {
  static SceTouchData ts[TOUCH_BACK], t;
  static SceUInt64 seen_to;
  // (whatever the finger did marked its touch as moved: nothing more comes of it)
  if (finger_main >= 0 && in.moved && fingers[finger_main].far <= TAP_STILL && !pinch) fingers[finger_main].used = 1;
  in.tap = in.dbl = in.flicked = 0;
  in.panic = 0;
  in.drag_dx = in.drag_dy = 0;
  memset(ts, 0, sizeof ts);
  int n = sceTouchPeek(SCE_TOUCH_PORT_FRONT, ts, TOUCH_BACK), did = 0;
  if (n > TOUCH_BACK) n = TOUCH_BACK;
  for (int k = 1; k < n; k++) // (whichever way round they're given)
    for (int j = k; j > 0 && ts[j].timeStamp < ts[j - 1].timeStamp; j--) { t = ts[j]; ts[j] = ts[j - 1]; ts[j - 1] = t; }
  if (n > 0 && ts[n - 1].timeStamp < seen_to) { ts[0] = ts[n - 1]; n = 1; seen_to = 0; } // (its clock set back: as it is now)
  for (int k = 0; k < n; k++) if (ts[k].timeStamp > seen_to) {
    const float dt = (float)(ts[k].timeStamp - seen_to) / 16683.35f;
    seen_no = frame_no - (unsigned)((ts[n - 1].timeStamp - ts[k].timeStamp + 8341) / 16683);
    touch_seen(&ts[k], fminf(4, fmaxf(0.25f, dt)));
    seen_to = ts[k].timeStamp; did = 1;
  }
  if (!did && n > 0 && !ts[n - 1].timeStamp) { seen_no = frame_no; touch_seen(&ts[n - 1], ft); } // (no times on them: as it is now)
  // what the app sees of it (all of it said again each frame: a screen that keeps the input from another clears it)
  const int m = finger_main;
  in.touching = m >= 0; in.tcount = 0;
  if (m < 0) return;
  in.fvx = fingers[m].vx; in.fvy = fingers[m].vy;
  in.tx = fingers[m].x; in.ty = fingers[m].y;
  in.moved = fingers[m].far > TAP_STILL || fingers[m].used || pinch;
  for (int k = 0; k < SCE_TOUCH_MAX_REPORT; k++) {
    if (!fingers[k].on || fingers[k].grip) continue;
    in.tcount++;
    if (k != m) { in.t2x = fingers[k].x; in.t2y = fingers[k].y; }
  }
}
// (a few pixels of slack all round: a finger is wider than a cursor. More round something small)
static int slack(int w) { return w >= 48 ? 5 : w > 28 ? 5 + (48 - w) / 4 : 10; }
static int hit(int x, int y, int w, int h) { return in.tap && in.tap_x >= x - slack(w) && in.tap_x < x + w + slack(w) && in.tap_y >= y - slack(h) && in.tap_y < y + h + slack(h); }
