// The strip of previews along the foot of the full view, moved by a finger, as on a phone: as far as the finger goes, on
// after a flick, and to rest on one of them. The one in its middle is what the page shows: by its preview alone while the
// strip's on the move (nothing's opened, nor counted as looked at), and opened as soon as it's known to stay.
// (part of main.c's one translation unit: #included there, in order; see main.c)
#define FILM_STEP 70 // (from the middle of one to the next's)
#define FILM_LIFT 118 // (over a video it rides higher: above its title and its bar)
#define FILM_BAND 90 // (how high a finger finds it)
static struct {
  int on, held;     // (it moves by itself, not along with the pages; a finger's on it)
  int passing;      // (the one in the middle isn't opened yet)
  int to;           // (let go of: the one it comes to rest on)
  int n, up;        // (how many there were as it set off; it rides over a video's controls)
  float pos, v;     // (where it is, in pixels from the first; what's left of a flick, in pixels a frame)
  unsigned since;   // (when another came to the middle)
  unsigned theirs;  // (the touch that came down on it but goes up or down: the page's)
  float at;         // (where it was drawn last, in items)
  Spring lift;      // (how high it rides, 0 to 1)
} film;

static void view_go(int k, int dir, float vel); // (viewer_draw.c)

// (it goes along with the pages again; what's in the middle is what was opened, or is about to be)
static void film_off(void) { film.on = film.held = film.passing = 0; film.v = 0; }
static void film_opens(int k) { film.passing = 0; if (k != vk) film_off(); } // (show_item: whoever asks for it)
// Opened: what's in the middle
static void film_open(void) { if (!film.passing) return; film.passing = 0; show_item(vk); }
static void film_stop(void) { film_open(); film_off(); }
// Another one's in the middle
static void film_pass(int k) {
  static unsigned ticked;
  if (k == vk || k < 0 || k >= nshown || is_locked(shown[k])) return;
  if (!film.passing) { account_time(); stop_video(); } // (the one that was open: its time counted, its place in the video kept)
  film.passing = 1;
  view_anew(); page_rest(&lmove);
  vk = k; film.since = now_at();
  if (frame_no - ticked >= 5) { sfx(SFX_TICK); ticked = now_at(); }
}
// The finger, before anything else on the page looks at it (there: the strip's in sight). Held: it's the strip's alone
static void film_finger(int there) {
  if (!in.touching) {
    if (!film.held) return;
    film.held = 0;
    const float v = in.flicked ? -in.fvx * 1.4f : 0; // (as the app's other rows)
    const int to = strip_to(film.pos, v, FILM_STEP, nshown);
    for (int d = 0; d < nshown; d++) { // (the nearest that isn't locked)
      if (to + d < nshown && !is_locked(shown[to + d])) { film.to = to + d; break; }
      if (to - d >= 0 && !is_locked(shown[to - d])) { film.to = to - d; break; }
    }
    film.v = strip_aim(film.pos, v, FILM_STEP, nshown, film.to);
    if (film.to != vk) big_ahead(shown[film.to]); // (decoded on the way there)
    return;
  }
  const float foot = H - FILM_LIFT * film.lift.x;
  if (!film.held) {
    const float dx = fabsf(in.tx - in.down_x), dy = fabsf(in.ty - in.down_y);
    if (!there || in.tcount > 1 || film.theirs == in.down_frame || in.down_y < foot - FILM_BAND || in.down_y >= foot) { if (film.on) film_stop(); return; } // (put anywhere else while it's going: it stays there)
    if (film.on) touch_used(); // (put on it while it's going: it's stopped, and nothing's tapped)
    else if (dx <= 2 || dx <= dy) { if (dy > 12) film.theirs = in.down_frame; return; }
    if (!film.on) { film.on = 1; film.n = nshown; film.pos = film.at * FILM_STEP; film.since = now_at(); }
    film.held = 1; film.v = 0;
  }
  scroll_drag(&film.pos, -in.drag_dx, (nshown - 1) * FILM_STEP);
}
// A frame of it, before the page is drawn
static void film_run(int there) {
  if (film.on && (film.n != nshown || !there || (in.pressed & ~(SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_CIRCLE)))) film_stop();
  film_finger(there);
  if (!film.on) return;
  live(); chrome_until = frame_no + 240;
  if (!film.held && !strip_run(&film.pos, &film.v, FILM_STEP, nshown, film.to)) { film_pass(film.to); film_stop(); return; }
  film_pass((int)fminf(nshown - 1, fmaxf(0, roundf(film.pos / FILM_STEP))));
  // (let go, the one it's going to is opened the moment it's in the middle; held still on one, that one)
  if (film.held ? frame_no - film.since >= 24 : vk == film.to) film_open();
}
// Where it is, each frame of the page's, in sight or not: by itself, or along with the pages (a swipe moves it too; a
// jump glides). along: how far the page is off its place, in pages; opening: a video's still being opened
static void film_place(float along, int opening) {
  static Spring off; static int of = -1; // (gliding from where it was, for which one)
  if (!film.on && !opening) film.up = vid && !vid_clip;
  spring(&film.lift, film.up, 0.26f, 0.9f, 0.002f);
  if (film.on) { film.at = film.pos / FILM_STEP; of = -1; return; }
  if (of != vk) { off.x = fmaxf(-5, fminf(5, film.at - vk + along)); of = vk; }
  spring(&off, 0, 0.3f, 1, 0.003f);
  film.at = vk - along + off.x;
}
// (a: how much of it is seen, 0 to 1; off: how far the controls are gone; taps: it answers them)
static void film_draw(float a, float off, int taps) {
  const float lift = film.lift.x * FILM_LIFT, al = 240 * (1 - (vid && !vid_clip ? vc_grow : 0)); // (a video's bar moved along: its own strip is there)
  { GROUP(0, 0, 1, 0, 0, a); grad(0, H - 90, W, 90, RGBA(0, 0, 0, 255), 0, 90 * 240 / 300, 0); }
  if (al <= 1) return;
  GROUP(0, 40 * off, 1, 0, 0, a);
  // (the ones near the middle grow as they come to it, and the highlight gives a little bounce as it lands on another)
  static int last = -1; static unsigned changed;
  if (last != vk) { last = vk; changed = now_at(); }
  const float pu = run(changed, 24), pop = pu < 1 ? sinf(pu * 3.14159f) * (1 - pu) * 0.12f : 0;
  SOFT(pu < 1 || film.at != vk || (lift != 0 && lift != FILM_LIFT));
  // the highlight: in the middle, a rounded ring of the accent (a glow behind it), springing
  {
    const float hs = 66 * (1 + pop), hx = W / 2.0f - hs / 2, hy = H - 14 - 66 / 2.0f - hs / 2 - lift;
    rrect(hx - 7, hy - 7, hs + 14, hs + 14, 16, with_alpha(ACC, (int)(al * 50 / 255)));
    rrect(hx - 3, hy - 3, hs + 6, hs + 6, 13, with_alpha(ACC, (int)al));
  }
  const int c0 = (int)floorf(film.at + 0.5f);
  for (int k = c0 - 7; k <= c0 + 7; k++) {
    if (k < 0 || k >= nshown) continue;
    const float gap = k - film.at, dist = fminf(1, fabsf(gap)), cx = W / 2.0f + gap * FILM_STEP;
    if (cx < -40 || cx > W + 40) continue;
    const float sz = (66 - 8 * dist) * (k == vk ? 1 + pop : 1), x = cx - sz / 2, y = H - 14 - 66 / 2.0f - sz / 2 - (1 - dist) * 2 - lift;
    vita2d_texture *t = thumb_of(shown[k]);
    const int ta = (int)(al * (1 - 0.3f * dist) * (1 - fminf(1, fabsf(gap) / 8) * 0.6f));
    const float in_ = t ? thumb_in(shown[k]) : 0;
    if (t) draw_cover_round(t, x, y, sz, sz, 9, RGBA(255, 255, 255, (int)(ta * in_)));
    if (in_ < 1) rrect(x, y, sz, sz, 9, with_alpha(SURF2, (int)(ta * (1 - in_))));
    if (is_locked(shown[k])) rrect(x, y, sz, sz, 9, RGBA(14, 10, 14, 220));
    else if (is_video(&vault.items[shown[k]])) { // (a video: a faint play sign over it)
      static int sign = -2; if (sign == -2) sign = icon_find("play_fill");
      const float d = sz * 0.42f;
      rrect_round(cx - d / 2, y + (sz - d) / 2, d, d, d / 2, RGBA(0, 0, 0, ta * 95 / 255));
      icon_at(sign, 0, cx + d * 0.04f, y + sz / 2, d * 0.62f, RGBA(255, 255, 255, ta * 200 / 255));
    }
    if (taps && k != vk && in.tap && in.tap_x >= x && in.tap_x < x + sz && in.tap_y >= y && in.tap_y < y + sz) { sfx(SFX_TICK); view_go(k, k > vk ? 1 : -1, 0); }
  }
}
