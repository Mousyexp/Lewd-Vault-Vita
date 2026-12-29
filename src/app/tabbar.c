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
  live();
  SOFT(1);
  if (f < 0) { fw = fmaxf(h * 2, w * 0.3f); fx = x + (w - fw) * (0.5f + 0.5f * sinf(turning(157) * 6.2831853f)); }
  else { // (it runs on to where it is, not in jumps as each piece comes in; never backwards, but to start again)
    f = follow(key_of(4, x, y) ^ (unsigned)w << 8, fminf(1, f));
    fw = fmaxf(f > 0 ? h : 0, w * f);
  }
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
static int lib_new;          // saved from the Browser since the Library was last looked at: its badge
static float bar_busy(void); // (favs.c) a save or conversion going: 0-1, 2 not known how far; -1 none
static void set_mode(int m); // (library_tools.c)
static void favs_open(int tab); // (favs.c)
static void ac_build(const char *q); // (web.c)
static void draw_onboarding(void);
static unsigned tab_again_at; // (the tab already chosen pressed again: when)
static int stats_back = S_SETTINGS; // (where ○ goes from Your stats: the Library's corner, or Settings)
static int browser_screen = S_WEB; // (the Browser tab: back to whichever of its screens was last open)
static int tab_of(int s) {
  switch (s) {
    case S_LIBRARY: case S_FAVS: return 0;
    case S_WEB: case S_VIDEOS: case S_MANGA: case S_COMICS: return 1;
    case S_SHOW: return 2;
    case S_STATS: case S_WIFI: return -1; // (pages of their own: none of the bar's is chosen there)
    case S_SETTINGS: case S_DRIVE: case S_HEALTH: case S_DUPES: return 3;
  }
  return -1;
}
// What a tab's icon does when it's pressed, t frames ago (0: just now); 0 back: nothing any more, it's drawn as it is.
// The Library's two cards are shuffled, the compass' needle swings round and settles, the Slideshow's play turns to a stop in its
// frame and back, the cog turns
static int nav_act(int k, float t, int on, float x, float y, unsigned c) {
  static int card = -2, back, hid, stop[10], pic[4][2];
  if (card == -2) {
    card = icon_find("nav_card"); back = icon_find("nav_back"); hid = icon_find("nav_hid");
    for (int j = 0; j < 10; j++) { char n[12]; snprintf(n, sizeof n, "nav_stop%d", j); stop[j] = icon_find(n); }
    pic[1][0] = icon_find("compass"); pic[1][1] = icon_find("compass_fill"); pic[3][0] = icon_find("gear"); pic[3][1] = icon_find("gear_fill");
  }
  static const float LAST[4] = {48, 66, 56, 40};
  if (t < 0 || t >= LAST[k] || (!on && (k == 0 || k == 2))) return 0;
  const float u = t / LAST[k];
  SOFT(1);
  if (k == 1) { icon_piece(pic[1][on], x, y, 1 + 0.10f * cv_bump(fminf(1, u * 2.2f)), 6.2832f * (1 - expf(-4.6f * u) * cosf(10.5f * u) * (1 - u)), c); return 1; }
  if (k == 3) { icon_piece(pic[3][on], x, y, 1 + 0.10f * cv_bump(fminf(1, u * 1.6f)), 2.3562f * cv_back(u), c); return 1; } // (three of its teeth)
  if (k == 2) {
    const float far = t < 14 ? cv_soft(t / 14) : t < LAST[2] - 14 ? 1 : cv_soft((LAST[2] - t) / 14);
    const int j = (int)(far * 10 + 0.5f);
    if (j < 1) return 0;
    icon_piece(stop[j - 1], x, y, 1 + 0.09f * far, 0, c);
    return 1;
  }
  // (twice: the front card goes out to the left and in behind, the other out to the right and in front)
  const float half = LAST[0] / 2, v = (t < half ? t : t - half) / half, e = cv_soft(v), out = sinf(3.14159f * v), px = ICONS[card].px / 24.f, f = cv_soft((v - 0.3f) / 0.4f);
  const unsigned a = c >> 24;
  for (int z = 0; z < 2; z++) {
    const int is_front = v < 0.5f ? z == 1 : z == 0; // (which of the two: the one that was in front when this round began)
    const float at = is_front ? e : 1 - e, fill = is_front ? 1 - f : f, side = is_front ? -1 : 1;
    const float cx = x + (-2.2f + 5.3f * at + side * 6.6f * out) * px, cy = y + (2 - 2.65f * at + (is_front ? 1 : -1) * 0.8f * out) * px, r = -0.14f * at + side * 0.30f * out;
    if (fill < 1) {
      icon_piece(back, cx, cy, 1, r, with_alpha(c, (int)(a * 0.6f * (1 - fill))));
      icon_piece(hid, cx, cy, 1, r, with_alpha(c, (int)(a * 0.6f * (1 - fill) * fminf(1, out * 1.6f))));
    }
    icon_piece(card, cx, cy, 1, r, with_alpha(c, (int)(a * fill)));
  }
  return 1;
}
static void draw_bar(void) {
  turn_old();   // (a page giving way to this one: under the bar)
  // (which stays where it is while the pages move and fade behind it. From a page without it, it comes up)
  static unsigned seen, up_at;
  if (fresh(&seen)) up_at = now_at();
  const float down = 86 * (1 - cv_out3(run(up_at, 20)));
  GROUP_TO(((Group){1, 0, down, 1}));
  // (tucked: a smaller pill, icons only. Between the two its edges are softened: it shrinks smoothly, not a pixel at a time)
  const float t = chrome_hide, pw = 600 - 300 * t, ph = 66 - 22 * t, px = (W - pw) / 2, py = H - ph - 10 + 4 * t, tw = pw / 4;
  bar_now = (Pill){px, py + down, pw, ph};
  SOFT(t > 0 && t < 1);
  // dark glass: a soft shadow under it, its body, light along its top
  glow_box(px, py + 4, pw, ph, ph / 2, 12, RGBA(0, 0, 0, 100));
  rrect_round(px, py, pw, ph, ph / 2, with_alpha(SURF2, 238));
  sheen(px, py, pw, ph, ph / 2, 0, 0.6f, 20); // (the light along its top)
  static const char *labels[] = {"Library", "Browser", "Slideshow", "Settings"};
  static const char *icons[][2] = {{"library", "library_fill"}, {"compass", "compass_fill"}, {"play", "play_fill"}, {"gear", "gear_fill"}};
  const int sel_tab = tab_of(screen);
  // The chosen tab's capsule goes to it on two springs, its front edge the stronger: it stretches on the way and
  // settles to its size there. (In tabs, not pixels: it shrinks with the pill and never lags outside it.) Gone
  // from the bar's tabs (Your stats), it closes on itself, and opens again where the bar is taken up.
  static Spring edge[2]; static float cap; static int was_tab = -1; static unsigned act_at[4];
  if (sel_tab >= 0) {
    if (was_tab < 0) { edge[0] = (Spring){sel_tab, 0}; edge[1] = (Spring){sel_tab + 1, 0}; }
    if (was_tab >= 0 && was_tab != sel_tab) act_at[sel_tab] = now_at();
    const int right = sel_tab > edge[0].x;
    spring(&edge[0], sel_tab, right ? 0.24f : 0.42f, 0.9f, 0.002f);
    spring(&edge[1], sel_tab + 1, right ? 0.42f : 0.24f, 0.9f, 0.002f);
    if (tab_again_at) { act_at[sel_tab] = tab_again_at; tab_again_at = 0; }
  }
  was_tab = sel_tab;
  glide(&cap, sel_tab >= 0, 0.24f, 0.01f);
  if (cap > 0.01f) {
    // (it fills the pill's height but for a thin rim, and reaches a little over its neighbours; at the pill's ends it lies in its curve)
    const float in_ = 2.5f, over = 5 - 2 * t, bl = fmaxf(px + in_, px + edge[0].x * tw - over), br = fminf(px + pw - in_, px + edge[1].x * tw + over), bh = ph - 2 * in_;
    SOFT(edge[0].v != 0 || edge[1].v != 0 || cap < 1);
    // (stretched, it's a little thinner: the same amount of glass)
    const float thin = fminf(4, fmaxf(0, (br - bl) - (tw + 2 * over)) * 0.06f);
    GROUP(0, 0, 0.7f + 0.3f * cap, (bl + br) / 2, py + ph / 2, cap);
    tab_bubble(bl, py + in_ + thin, br - bl, bh - 2 * thin);
  }
  if (sel_tab == 0 && screen == S_LIBRARY) lib_new = 0;
  // (held on a tab: its shortcut, Library: the Comics shelf, Browser: Favourites)
  static int long_fired;
  if (!in.touching) long_fired = 0;
  if (in.touching && !in.moved && !long_fired && frame_no - in.down_frame > 32 && in.down_y >= py - 10 && in.down_x >= px && in.down_x < px + 2 * tw) {
    long_fired = 1; touch_used();
    sfx(SFX_OPEN);
    if (in.down_x < px + tw) { screen = S_LIBRARY; set_mode(3); }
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
    const float cx = px + k * tw + tw / 2, iy = py + 25 + (ph / 2 - 25) * t;
    const int on = k == sel_tab;
    const unsigned c = on ? TEXT : with_alpha(TEXT, 200); // (the chosen one white on its bubble)
    // (one just pressed does what's its own, a little after the capsule sets out to it; under the finger, it sinks)
    if (act_at[k] && frame_no - act_at[k] > 110) act_at[k] = 0;
    const int held = in.touching && !in.moved && in.down_y >= py - 10 && in.down_x >= px + k * tw && in.down_x < px + (k + 1) * tw;
    {
      GROUP(0, 0, sink(key_of(3, k, 0), held), cx, iy, 1);
      if (!act_at[k] || !nav_act(k, run(act_at[k] + 2, 100) * 100, on, cx, iy, c)) icon(icons[k][on], cx, iy, c);
    }
    if (t < 0.5f) text_center(cx, py + ph - 11, with_alpha(c, (int)(255 * (1 - 2 * t))), 12, labels[k]);
    // (the Library: how many came in from the Browser since it was looked at)
    static float dot; // (it pops in, and goes the same way)
    if (k == 0) glide(&dot, lib_new > 0 && !on, 0.2f, 0.01f);
    if (k == 0 && dot > 0.01f) {
      // (a rose dot, ringed, with a soft beat: no number; it shrinks as the pill tucks)
      SOFT(1);
      const float sc = (1 - 0.3f * t) * cv_back(dot), d = 15 * sc, pulse = 0.5f + 0.5f * wave(0.09f, 0);
      const float dx = cx + 9 * (1 - 0.3f * t) + 7.5f, dy = iy - 13 * (1 - 0.3f * t);
      circle(dx, dy, d / 2 + 3 + pulse * 3, with_alpha(ACC2, (int)((70 * (1 - pulse) + 30) * dot)));
      circle(dx, dy, d / 2 + 2, SURF2);
      circle(dx, dy, d / 2, RGBA(220, 90, 128, 255));
      circle(dx - d * 0.12f, dy - d * 0.16f, d * 0.24f, RGBA(255, 220, 232, 140)); // (a glint)
    }
    // (the Browser: a ring round it while something's being saved or converted)
    if (k == 1) {
      static float shows; static Spring far;
      const float f = bar_busy();
      glide(&shows, f >= 0, 0.2f, 0.01f);
      if (shows > 0.01f) {
        GROUP(0, 0, 0.6f + 0.4f * cv_out2(shows), cx, iy, shows);
        ring(cx, iy, 17, 1.5f, with_alpha(TEXT, 40));
        if (f > 1.5f) { const float at = turning(72); arc(cx, iy, 17, 1.5f, at, at + 0.29f, ACC); far = (Spring){0}; } // (not known how far: a piece going round)
        else arc(cx, iy, 17, 1.5f, 0, spring(&far, f >= 0 ? fminf(1, f) : 1, 0.15f, 1, 0.001f), ACC);
      } else far = (Spring){0};
    }
    // (the whole quarter of the pill, and a little round it, is the tab's)
    if (in.tap && in.tap_x >= px + k * tw - (k == 0 ? 20 : 0) && in.tap_x < px + (k + 1) * tw + (k == 3 ? 20 : 0) && in.tap_y >= py - 10) {
      sfx(SFX_TAB);
      if (k == sel_tab) tab_again_at = now_at(); // (the one already chosen, pressed again: its icon does it again)
      if (k == 0) { screen = S_LIBRARY; if (query[0]) { query[0] = 0; refilter(); } }
      if (k == 1) screen = browser_screen;
      if (k == 2) { screen = S_SHOW; plan_sel = 0; }
      if (k == 3) screen = S_SETTINGS;
      in.tap = 0;
    }
  }
}
