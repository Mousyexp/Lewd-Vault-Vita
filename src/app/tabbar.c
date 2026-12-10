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
// Liquid glass, as iOS has it: the chosen thing in a lens of glass, a breath of the accent in it, a
// faint even rim, light from above as a soft gradient, a faint shadow under it. round: a pill (the tab bar); else squircle corners (segments).
// A progress pill: an indented track (shadow inside its top, a lit lip at its foot), the done part
// the accent with diagonal stripes running along it and a glass sheen on top; f < 0: not known how
// far, a striped part sliding to and fro. The stripes are a small repeating texture.
static vita2d_texture *stripe_tex;
static void make_stripes(void) {
  if (stripe_tex) return;
  stripe_tex = tex_new(64, 64);
  if (!stripe_tex) return;
  uint8_t *d = vita2d_texture_get_datap(stripe_tex);
  unsigned stride = vita2d_texture_get_stride(stripe_tex);
  for (int y = 0; y < 64; y++)
    for (int x = 0; x < 64; x++) {
      float u = fmodf(x + y + 0.5f, 32.0f), edge = fminf(fabsf(u - 8), fabsf(u - 24)); // (a band 16 wide every 32)
      float a = u > 8 && u < 24 ? 1.0f : 0.0f;
      a = fminf(1, fmaxf(0, edge < 0.7f ? 0.5f + (a > 0 ? edge : -edge) / 1.4f : a));
      uint8_t *p = d + y * stride + x * 4;
      p[0] = p[1] = p[2] = 255; p[3] = (uint8_t)(a * 255);
    }
  vita2d_texture_set_filters(stripe_tex, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetUAddrMode(&stripe_tex->gxm_tex, SCE_GXM_TEXTURE_ADDR_REPEAT);
  sceGxmTextureSetVAddrMode(&stripe_tex->gxm_tex, SCE_GXM_TEXTURE_ADDR_REPEAT);
}
static void rrect_round(float x, float y, float w, float h, float r, unsigned c);
static void pill_progress(float x, float y, float w, float h, float f, int a) {
  make_stripes();
  float r = h / 2;
  // the track, pressed in
  rrect_round(x - 1, y - 1, w + 2, h + 2, r + 1, with_alpha(RGBA(0, 0, 0, 255), a * 70 / 255));
  rrect_round(x, y, w, h, r, with_alpha(mix_col(BG, RGBA(0, 0, 0, 255), 0.35f), a));
  rrect_round(x + 1, y + 1, w - 2, h * 0.45f, fminf(r - 1, h * 0.22f), with_alpha(RGBA(0, 0, 0, 255), a * 60 / 255)); // (its shadow inside)
  rrect_round(x + r * 0.6f, y + h - 2.5f, w - r * 1.2f, 1.5f, 0.75f, with_alpha(TEXT, a * 22 / 255));                  // (the lip lit below)
  float fx = x, fw;
  if (f < 0) { float run = 0.5f + 0.5f * sinf(frame_no / 60.0f * 2.4f); fw = fmaxf(h * 2, w * 0.3f); fx = x + (w - fw) * run; }
  else fw = fmaxf(f > 0 ? h : 0, w * fminf(1, f));
  if (fw <= 0) return;
  rrect_round(fx, y, fw, h, r, with_alpha(ACC, a));
  // the stripes, along the straight part (the ends stay plain), running
  if (stripe_tex && fw > h) {
    float sc = h / 64.0f, off = fmodf(frame_no * 0.6f, 32.0f);
    float sx = fx + r * 0.7f, sw = fw - r * 1.4f;
    vita2d_draw_texture_tint_part_scale(stripe_tex, sx, y, -off, 0, sw / sc, 64, sc, sc, with_alpha(mix_col(ACC, TEXT, 0.35f), a * 90 / 255));
  }
  rrect_round(fx + 2, y + 1.5f, fw - 4, h * 0.42f, fminf(r - 1.5f, h * 0.21f), with_alpha(TEXT, a * 55 / 255)); // (glass on top)
}
static void glass_ex(float x, float y, float w, float h, int round, float r);
static void glass(float x, float y, float w, float h, int round) { glass_ex(x, y, w, h, round, round ? h / 2 : h * 0.42f); }
// (the same glass with corners of a radius of its own: a squircle-like tile, not a pill)
static void glass_ex(float x, float y, float w, float h, int round, float r) {
  void (*rr)(float, float, float, float, float, unsigned) = round ? rrect_round : rrect;
  rr(x, y + 1.5f, w, h, r, RGBA(0, 0, 0, 36));                                     // (its shadow)
  rr(x, y, w, h, r, with_alpha(TEXT, 30));                                         // (its rim: faint, even, all round)
  rr(x + 1, y + 1, w - 2, h - 2, r - 1, with_alpha(mix_col(SURF2, ACC, 0.32f), 235)); // (the glass, a little of the accent in it)
  // (light from above: a soft gradient, a few faint layers, no edge of its own)
  // (each layer inset from the ends by as much as its corners are tighter than the bubble's, so its
  //  top edge stays inside the bubble's curve: nothing sticks out at the corners)
  for (int k = 0; k < 4; k++) {
    float hh = (h - 2) * (0.62f - k * 0.13f), lr = fminf(r - 1, hh / 2), in = fmaxf(0, r - 1 - lr);
    if (w - 2 - 2 * in < 2 * lr) continue;
    rr(x + 1 + in, y + 1, w - 2 - 2 * in, hh, lr, with_alpha(TEXT, 7));
  }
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
  // dark glass, as the old pill's colour, built up in layers: a soft stacked shadow, a dark outer edge,
  // (the earlier colouring: a soft shadow, the glassy body, a light rim along its top)
  rrect_round(px - 4, py + 2, PILL_W + 8, PILL_H + 8, (PILL_H + 8) / 2, RGBA(0, 0, 0, 50));
  rrect_round(px - 1, py + 3, PILL_W + 2, PILL_H + 2, (PILL_H + 2) / 2, RGBA(0, 0, 0, 70));
  rrect_round(px, py, PILL_W, PILL_H, PILL_H / 2, with_alpha(SURF2, 238));
  { // (the light along its top: its ends drawn in as far as the pill's own curve, so they stay inside it)
    float hh = PILL_H / 2.0f, lr = hh / 2, in_ = PILL_H / 2.0f - lr;
    rrect_round(px + in_, py + 1.5f, PILL_W - 2 * in_, hh, lr, with_alpha(TEXT, 12));
  }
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
        int dots = 24;
        for (int d = 0; d < dots; d++) {
          float a = -1.5708f + d * 6.2832f / dots;
          int lit = f > 1.5f ? ((d - (int)(frame_no / 3)) % dots + dots) % dots < 7 : d < (int)(f * dots + 0.5f);
          circle(cx + cosf(a) * 17, iy + sinf(a) * 17, 1.6f, lit ? ACC : with_alpha(TEXT, 40));
        }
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
