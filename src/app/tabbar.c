// The floating tab bar.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- the tab bar: a pill floating over the bottom, as on iOS ----------
// The chosen tab's bubble: glass with the accent's colour in it. A soft glow round it, a light rim,
// its body, a sheen across its top half and a bright glint near the top: light on a curved surface.
static unsigned mix_col(unsigned a, unsigned b, float t) { // (a to b; alpha from a)
  int r = (int)((a & 255) * (1 - t) + (b & 255) * t), g = (int)(((a >> 8) & 255) * (1 - t) + ((b >> 8) & 255) * t);
  int bl = (int)(((a >> 16) & 255) * (1 - t) + ((b >> 16) & 255) * t);
  return RGBA(r, g, bl, (a >> 24) & 255);
}
// A progress pill: an indented track (shadow inside its top, a lit lip at its foot), the done part
// the accent with diagonal stripes running along it and light on its top; f < 0: not known how
// far, a striped part sliding to and fro.
static void pill_progress(float x, float y, float w, float h, float f, int a) {
  const unsigned black = RGBA(0, 0, 0, 255);
  float r = h / 2;
  // the track, pressed in
  rrect_round(x - 1, y - 1, w + 2, h + 2, r + 1, with_alpha(black, a * 70 / 255));
  rrect_round(x, y, w, h, r, with_alpha(mix_col(BG, black, 0.35f), a));
  shade_box(roundf(x), roundf(y), roundf(w), roundf(h), r, 0, h * 0.6f, with_alpha(black, a * 90 / 255), 0); // (its shadow inside)
  vita2d_draw_rectangle(x + r, y + h - 2, w - r * 2, 1, with_alpha(TEXT, a * 22 / 255));                    // (the lip lit below)
  float fx = x, fw;
  if (f < 0) { float run = 0.5f + 0.5f * sinf(frame_no / 60.0f * 2.4f); fw = fmaxf(h * 2, w * 0.3f); fx = x + (w - fw) * run; }
  else fw = fmaxf(f > 0 ? h : 0, w * fminf(1, f));
  if (fw <= 0) return;
  rrect_round(fx, y, fw, h, r, with_alpha(ACC, a));
  if (fw > h) stripes(fx + r * 0.7f, y, fw - r * 1.4f, h, frame_no * 0.6f * h / 64, with_alpha(mix_col(ACC, TEXT, 0.35f), a * 90 / 255)); // (along the straight part: the ends stay plain)
  sheen(fx, y, fw, h, r, 0, 0.6f, a * 80 / 255);
}
static void glass_ex(float x, float y, float w, float h, int round, float r);
static void glass(float x, float y, float w, float h, int round) { glass_ex(x, y, w, h, round, round ? h / 2 : h * 0.42f); }
// Liquid glass, as iOS has it: the chosen thing in a lens of glass, a breath of the accent in it, a
// faint even rim, light from above, a faint shadow under it. round: a pill (the tab bar); else squircle corners (segments).
static void glass_ex(float x, float y, float w, float h, int round, float r) {
  void (*rr)(float, float, float, float, float, unsigned) = round ? rrect_round : rrect;
  rr(x, y + 1.5f, w, h, r, RGBA(0, 0, 0, 36));                                     // (its shadow)
  rr(x, y, w, h, r, with_alpha(TEXT, 30));                                         // (its rim: faint, even, all round)
  rr(x + 1, y + 1, w - 2, h - 2, r - 1, with_alpha(mix_col(SURF2, ACC, 0.32f), 235)); // (the glass, a little of the accent in it)
  sheen(x + 1, y + 1, w - 2, h - 2, r - 1, !round, 0.62f, 30);                       // (light from above)
}
// (the chosen tab's capsule: the glass bubble, as before)
static void tab_bubble(float x, float y, float w, float h) { if (w < h) w = h; glass(x, y, w, h, 1); }
// (the screens leave BAR at the bottom free when scrolled to the end; meanwhile they show through
// around the pill)
#define PILL_W 600
#define PILL_H 62
static float pill_sel_x = -1, pill_sel_r = -1; // (the capsule's two edges, in tabs along the pill: the leading one moves faster;
                                               //  in tabs, not pixels, so it shrinks with the pill and never lags outside it)
static int lib_new;          // saved from the Browser since the Library was last looked at: its badge
static float bar_busy(void); // (favs.c) a save or conversion going: 0-1, 2 not known how far; -1 none
static void set_mode(int m); // (library_tools.c)
static void favs_open(int tab); // (favs.c)
static void ac_build(const char *q); // (web.c)
static void draw_onboarding(void);
static int tab_prev = -1; static unsigned tab_at; // (the tab switched from, and when: the slide)
static int stats_back = S_SETTINGS; // (where ○ goes from Your stats: the Library's corner, or Settings)
static int browser_screen = S_WEB; // (the Browser tab: back to whichever of its screens was last open)
static int tab_of_screen(void) {
  switch (screen) {
    case S_LIBRARY: case S_FAVS: return 0;
    case S_WEB: case S_VIDEOS: case S_MANGA: return 1;
    case S_SHOW: return 2;
    case S_STATS: case S_WIFI: return -1; // (pages of their own: none of the bar's is chosen there)
    case S_SETTINGS: case S_DRIVE: case S_HEALTH: case S_DUPES: return 3;
  }
  return -1;
}
static int last_tab_seen = -1;
static void draw_bar(void) {
  // a tab changed (a tap, ○, a shortcut): the new one slides in from its side, a curtain of the
  // background drawing back over the first few frames (nothing of the old screen is kept)
  {
    static int last_tab = -1;
    int now_tab = tab_of_screen();
    if (now_tab >= 0 && last_tab >= 0 && now_tab != last_tab) { tab_prev = last_tab; tab_at = frame_no; }
    last_tab = now_tab;
    unsigned age = frame_no - tab_at;
    if (tab_prev >= 0 && now_tab >= 0 && age < 14) {
      float p = age / 14.0f, e = 1 - (1 - p) * (1 - p) * (1 - p);
      float cover = W * (1 - e);
      int a = (int)(255 * (1 - e * 0.6f));
      if (now_tab > tab_prev) { // (from the right: the left part covered, drawing back to the left)
        vita2d_draw_rectangle(0, 0, cover, H, with_alpha(BG, a));
        grad(cover, 0, 80, H, BG, a, 0, 1);
      } else {
        vita2d_draw_rectangle(W - cover, 0, cover, H, with_alpha(BG, a));
        grad(W - cover - 80, 0, 80, H, BG, 0, a, 1);
      }
    } else tab_prev = -1;
    // (another page within the same tab: Settings › Wi-Fi, Library › Favourites, Browser › Videos…
    //  the new one rises in, the background's curtain lifting from the bottom up)
    static int last_scr = -1; static unsigned sub_at;
    if (last_scr >= 0 && screen != last_scr && now_tab >= 0 && now_tab == last_tab_seen) sub_at = frame_no ? frame_no : 1;
    last_scr = screen; last_tab_seen = now_tab;
    unsigned sage = frame_no - sub_at;
    if (sub_at && sage < 16 && tab_prev < 0) {
      float p = sage / 16.0f, e = 1 - (1 - p) * (1 - p) * (1 - p);
      float top = H * e; // (the covered part shrinks downwards)
      int a = (int)(255 * (1 - e * 0.5f));
      grad(0, top - 90, W, 90, BG, 0, a, 0);
      vita2d_draw_rectangle(0, top, W, H - top, with_alpha(BG, a));
    }
  }
  // (tucked: a smaller pill, icons only)
  float t = chrome_hide;
  int pw = (int)(PILL_W - 300 * t), ph = (int)(PILL_H - 20 * t);
  int px = (W - pw) / 2, py = H - ph - (int)(10 - 4 * t), tw = pw / 4;
#undef PILL_W
#undef PILL_H
#define PILL_W pw
#define PILL_H ph
  // dark glass: a soft shadow under it, its body, light along its top
  glow_box(px, py + 4, PILL_W, PILL_H, PILL_H / 2, 12, RGBA(0, 0, 0, 100));
  rrect_round(px, py, PILL_W, PILL_H, PILL_H / 2, with_alpha(SURF2, 238));
  sheen(px, py, PILL_W, PILL_H, PILL_H / 2, 0, 0.6f, 20); // (the light along its top)
  static const char *labels[] = {"Library", "Browser", "Slideshow", "Settings"};
  static const char *icons[][2] = {{"library", "library_fill"}, {"compass", "compass_fill"}, {"play", "play_fill"}, {"gear", "gear_fill"}};
  int sel_tab = tab_of_screen();
  // the selected tab's capsule morphs to it: its leading edge goes first, the other follows, so it
  // stretches on the way and settles to its size there
  if (sel_tab >= 0) {
    float tl = sel_tab, tr = sel_tab + 1;
    if (pill_sel_x < 0) { pill_sel_x = tl; pill_sel_r = tr; }
    int right = tl > pill_sel_x;
    pill_sel_x += (tl - pill_sel_x) * (right ? 0.18f : 0.38f);
    pill_sel_r += (tr - pill_sel_r) * (right ? 0.38f : 0.18f);
    if (fabsf(tl - pill_sel_x) < 0.004f) pill_sel_x = tl;
    if (fabsf(tr - pill_sel_r) < 0.004f) pill_sel_r = tr;
    float bl = px + pill_sel_x * tw + 6, br = px + pill_sel_r * tw - 6;
    tab_bubble(bl, py + 5, br - bl, PILL_H - 10);
  }
  if (sel_tab == 0 && screen == S_LIBRARY) lib_new = 0;
  // (held on a tab: its shortcut, Library: the Comics shelf, Browser: Favourites)
  static int long_fired;
  if (!in.touching) long_fired = 0;
  if (in.touching && !in.moved && !long_fired && frame_no - in.down_frame > 32 && in.down_y >= py - 10 && in.down_x >= px && in.down_x < px + 2 * tw) {
    long_fired = 1;
    sfx(SFX_OPEN);
    if (in.down_x < px + tw) { screen = S_LIBRARY; set_mode(3); say("Comics"); }
    else { favs_open(0); }
  }
  if (long_fired) in.tap = 0;
  // the right stick, flicked across: the next tab or the one before
  if (in.r_flick && sel_tab >= 0 && screen != S_DRIVE && screen != S_WIFI && screen != S_HEALTH && screen != S_DUPES) {
    int k = (sel_tab + in.r_flick + 4) % 4;
    sfx(SFX_TAB);
    if (k == 0) screen = S_LIBRARY;
    if (k == 1) screen = browser_screen;
    if (k == 2) { screen = S_SHOW; plan_sel = 0; }
    if (k == 3) screen = S_SETTINGS;
    in.r_flick = 0;
  }
  for (int k = 0; k < 4; k++) {
    int cx = px + k * tw + tw / 2;
    int on = k == sel_tab;
    unsigned c = on ? TEXT : with_alpha(TEXT, 200); // (the chosen one white on its bubble)
    icon(icons[k][on], cx, t > 0.5f ? py + PILL_H / 2 : py + 23, c);
    if (t < 0.5f) text_center(cx, py + PILL_H - 9, with_alpha(c, (int)(255 * (1 - 2 * t))), 12, labels[k]);
    int iy = t > 0.5f ? py + PILL_H / 2 : py + 23;
    // (the Library: how many came in from the Browser since it was looked at)
    if (k == 0 && lib_new > 0 && !on) {
      // (a rose dot, ringed, with a soft beat: no number; it shrinks as the pill tucks)
      float sc = 1 - 0.3f * t, d = 15 * sc;
      float pulse = 0.5f + 0.5f * sinf(frame_no * 0.09f);
      float dx = cx + 9 * sc + d / 2, dy = iy - 13 * sc;
      circle(dx, dy, d / 2 + 3 + pulse * 3, with_alpha(ACC2, (int)(70 * (1 - pulse) + 30)));
      circle(dx, dy, d / 2 + 2, SURF2);
      circle(dx, dy, d / 2, RGBA(220, 90, 128, 255));
      circle(dx - d * 0.12f, dy - d * 0.16f, d * 0.24f, RGBA(255, 220, 232, 140)); // (a glint)
    }
    // (the Browser: a ring round it while something's being saved or converted)
    if (k == 1) {
      float f = bar_busy();
      if (f >= 0) {
        ring(cx, iy, 17, 1.5f, with_alpha(TEXT, 40));
        if (f > 1.5f) { float at = frame_no % 72 / 72.0f; arc(cx, iy, 17, 1.5f, at, at + 0.29f, ACC); } // (not known how far: a piece going round)
        else arc(cx, iy, 17, 1.5f, 0, fminf(1, f), ACC);
      }
    }
    // (the button that leads here: ○ goes round Library, Browser, Slideshow, Settings)
    int next = sel_tab >= 0 && k == (sel_tab + 1) % 4 && screen != S_DRIVE && screen != S_WIFI && screen != S_STATS && screen != S_HEALTH;
    (void)next; // (no ring by it: the Library's badge is the only mark on the bar)
    // (the whole quarter of the pill, and a little round it, is the tab's)
    if (in.tap && in.tap_x >= px + k * tw - (k == 0 ? 20 : 0) && in.tap_x < px + (k + 1) * tw + (k == 3 ? 20 : 0) && in.tap_y >= py - 10) {
      sfx(SFX_TAB);
      if (k == sel_tab) { tab_prev = k; tab_at = frame_no; } // (the one already chosen, pressed again: its animation plays again)
      if (k == 0) { screen = S_LIBRARY; if (query[0]) { query[0] = 0; refilter(); } }
      if (k == 1) screen = browser_screen;
      if (k == 2) { screen = S_SHOW; plan_sel = 0; }
      if (k == 3) screen = S_SETTINGS;
      in.tap = 0;
    }
  }
}
#undef PILL_W
#undef PILL_H
#define PILL_W 600
#define PILL_H 62
