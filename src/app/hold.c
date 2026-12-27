// Going through lists with the left stick or the D-pad: a push is a step; held, it goes on by itself, as it began for a
// second and a half, then faster and faster, softly.
// (part of main.c's one translation unit: #included there, in order; see main.c)
static float hold_pace(float t) { const float u = cv_01((t - 1.6f) / 3.6f); return 1 + 4.5f * u * u * (3 - 2 * u); } // (t: the seconds it's been held)

// The left stick as the D-pad: a push is a press, held it repeats (sooner the further it's pushed), so it moves the
// selection as the D-pad does. (Asked again in the same frame, it says the same)
static unsigned stick_dir(void) { // (which way it's pushed: the way it's pushed furthest, if far enough)
  if (fmaxf(fabsf(in.lx), fabsf(in.ly)) <= 0.42f) return 0;
  return fabsf(in.ly) >= fabsf(in.lx) ? (in.ly < 0 ? SCE_CTRL_UP : SCE_CTRL_DOWN) : in.lx < 0 ? SCE_CTRL_LEFT : SCE_CTRL_RIGHT;
}
static unsigned stick_since; // (when it was pushed; or a grid it had been moving came to an end: hold_run)
static unsigned stick_press(void) {
  static unsigned held;
  static float due; // (how much of the way to its next press)
  const unsigned d = stick_dir();
  if (!d) { held = 0; return 0; }
  if (d != held) { held = d; stick_since = now_at(); due = 0; return d; }
  const float t = (now_at() - stick_since) / 60.0f, m = fmaxf(fabsf(in.lx), fabsf(in.ly));
  if (t < 0.2f) return 0;
  due += (6 + 5 * (m - 0.5f) * 2) * fminf(2.5f, hold_pace(t)) * ft / 60;
  if (due < 1) return 0;
  due = 0;
  return d;
}
static unsigned stick_dirs(void) {
  static unsigned at, was;
  if (at == drawn_no && (was || !stick_dir())) return stick_dir() ? was : 0;
  at = drawn_no;
  return was = stick_press();
}
// The same across, where one thing's shown at a time (the full views, a comic's pages): side, how far it's pushed that
// way, along the other. 1 the next, -1 the one before, 0 no step this frame. Pushed already as it's first asked: none
// till it's been let go of
static int stick_step(float side, float along) {
  static int held, first;
  static unsigned at, seen;
  static float due;
  const int d = fabsf(side) > (held ? 0.35f : 0.55f) && fabsf(side) > fabsf(along) * 1.2f ? side > 0 ? 1 : -1 : 0;
  if (drawn_no - seen > 1) { held = d; first = 1; }
  seen = drawn_no;
  if (!d) { held = first = 0; return 0; }
  if (d != held) { held = d; first = 0; at = now_at(); due = 0; return d; }
  if (first || now_at() - at < 27) return 0;
  due += 4 * fminf(2, hold_pace((now_at() - at) / 60.0f)) * ft / 60;
  if (due < 1) return 0;
  due = 0;
  return d;
}
// (over a picture there's more of than the screen shows that way (mx to either side, panned to pan), it moves the
//  picture first, and steps once it's at that edge)
static int stick_step_past(float side, float along, float pan, float mx) { return mx > 1 && (side > 0 ? pan > -mx + 1 : pan < mx - 1) ? 0 : stick_step(side, along); }
// (the selection scrolled out of sight by a touch or a flick: a D-pad press starts from the first
//  card in view instead of jumping back to it)
static int sel_in_view(const void *grid, int sel, float scroll, float view_h) {
  const Grid *g = grid;
  if (sel < 0 || sel >= g->n) return -1;
  Rect r = g->r[sel];
  if (r.y + r.h > scroll + 4 && r.y < scroll + view_h - 4) return sel;
  // (the first card whose top is in sight)
  for (int k = grid_first(g, scroll); k < g->n; k++) if (g->r[k].y >= scroll - 2) return k;
  return grid_first(g, scroll);
}

// ---------- a grid while up or down is held ----------
// After its first step the page goes on by itself, evenly, with the chosen card near its middle, not from row to row.
// Let go of, it's soon stopped, on whichever card it has come to.
typedef struct { int dir, on; unsigned at, seen; float v, x, y; } Hold; // (which way, since when; on: going, at v pixels a frame; x, y: where in the grid)
static float hold_push(void) { // (how far down it's held: 1 all the way, -1 up, 0 not)
  if (in.now & (SCE_CTRL_UP | SCE_CTRL_DOWN)) return in.now & SCE_CTRL_DOWN ? 1 : -1;
  return stick_dir() & (SCE_CTRL_UP | SCE_CTRL_DOWN) ? in.ly : 0;
}
// (the card of the row at y that's nearest to x)
static int hold_card(const Grid *g, float x, float y) {
  int k = grid_first(g, y);
  if (k >= g->n) k = g->n - 1;
  while (k > 0 && g->row[k - 1] == g->row[k]) k--;
  int best = k;
  for (int j = k; j < g->n && g->row[j] == g->row[k]; j++) if (fabsf(g->r[j].x + g->r[j].w / 2 - x) < fabsf(g->r[best].x + g->r[best].w / 2 - x)) best = j;
  return best;
}
// A frame of it. k: the card chosen (its new one's returned), push: hold_push's; pos, v, hi: the page's place, speed and last
// place; view: how much of it is seen; gl: what brings its chosen card into sight at the end
static int hold_run(Hold *h, const Grid *g, int k, float push, float *pos, float *v, float view, float hi, Glide *gl) {
  const int dir = push > 0 ? 1 : push < 0 ? -1 : 0;
  if (drawn_no - h->seen > 1 || k < 0 || k >= g->n || in.touching) { if (h->on) *v = 0; memset(h, 0, sizeof *h); }
  h->seen = drawn_no;
  if (k < 0 || k >= g->n || in.touching) return k;
  if (!h->on) {
    if (dir != h->dir) { h->dir = dir; h->at = now_at(); return k; }                 // (pushed just now: a step, taken by the list itself)
    if (!dir || now_at() - h->at < 10 || grid_move(g, k, dir) == k) return k;        // (nothing further that way: what's beyond the grid is the list's too)
    const Rect r = g->r[k];
    h->on = 1; h->x = r.x + r.w / 2; h->y = r.y + r.h / 2; h->v = fmaxf(0, dir * (gl->on ? gl->s.v : *v));
    gl->on = 0;
  }
  if (dir != h->dir) h->at = now_at(); // (pushed again before it's stopped: on from there, no faster than at first)
  const float base = 8.5f * (ROW_H + GAP) / 60, want = dir == h->dir ? base * hold_pace((now_at() - h->at) / 60.0f) * (0.4f + 0.6f * cv_01((fminf(1, fabsf(push)) - 0.42f) / 0.5f)) : 0;
  h->v += (want - h->v) * ease(want > h->v ? 0.24f : 0.3f);
  const Rect a = g->r[0], z = g->r[g->n - 1];
  const float y0 = a.y + a.h / 2, y1 = z.y + z.h / 2, was = *pos;
  int over = !want && h->v < 0.8f;
  // the page: still while the chosen one's in its first part, then with it, a little faster while it's further on than
  // the middle (a few pixels at a time, so that it's as steady fast as slow)
  for (float left = h->v * ft; left > 0; left -= 16) {
    const float by = h->dir * fminf(left, 16), at = (h->y + by - *pos) / view, u = fmaxf(0, fminf(1.7f, ((h->dir > 0 ? at : 1 - at) - 0.25f) / 0.3f));
    h->y += by;
    *pos = fmaxf(0, fminf(fmaxf(0, hi), *pos + by * u * u * (1.6f - 0.6f * u)));
  }
  if (h->dir > 0 ? h->y >= y1 : h->y <= y0) { h->y = h->dir > 0 ? y1 : y0; over = 1; }
  *v = (*pos - was) / ft;
  k = hold_card(g, h->x, h->y);
  live();
  if (over) {
    const Rect r = g->r[k];
    glide_see(gl, *pos, *v, r.y, r.y + r.h + 10, view, hi);
    *v = 0; h->on = 0; h->at = stick_since = now_at(); h->dir = dir;
  }
  return k;
}
