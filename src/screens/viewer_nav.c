// Opening and closing the full view: the hero card flying in and out.
// (part of main.c's one translation unit: #included there, in order; see main.c)
static void draw_in_rect(vita2d_texture *t, float tw, float th, float x, float y, float w, float h, float cover, unsigned tint) {
  DRAW_GUARD(tw, th, x, y, w, h, cover);
  float sc = fminf(w / tw, h / th), sv = fmaxf(w / tw, h / th), s = sc + (sv - sc) * cover;
  float pw = fminf(tw, w / s), ph = fminf(th, h / s);
  vita2d_draw_texture_tint_part_scale(t, x + (w - pw * s) / 2, y + (h - ph * s) / 2, (tw - pw) / 2, (th - ph) / 2, pw, ph, s, s, tint);
}
// Swipe down to close: the picture follows the finger, smaller, the black behind it thinning; let go
// far enough and it flies back into its card in the grid (the "hero"), else springs back.
typedef struct { float drag; int closing; unsigned at; float x, y, w, h; } HeroClose;
static int hero_drag(HeroClose *hc, int may) {
  // (call while touching; 1 while this gesture is a swipe down)
  if (!may) return 0;
  float dy = in.ty - in.down_y, dx = in.tx - in.down_x;
  if (hc->drag > 0 || (dy > 26 && dy > fabsf(dx) * 1.3f)) { hc->drag = fmaxf(0, dy); return 1; }
  return 0;
}
static int hero_release(HeroClose *hc) {
  // (call when not touching: 1 when it should start flying home)
  if (hc->drag > 110 && !hc->closing) { hc->closing = 1; hc->at = frame_no; return 1; }
  hc->drag *= decay(0.6f);
  if (hc->drag < 1) hc->drag = 0;
  return 0;
}
// where the picture is drawn this frame, from where it would be (x, y, w, h) and the card (cx..ch)
static float hero_place(HeroClose *hc, float *x, float *y, float *w, float *h, Rect card, int has_card) {
  if (hc->closing) {
    float p = fminf(1, (frame_no - hc->at) / 12.0f), e = 1 - (1 - p) * (1 - p) * (1 - p);
    float fx = hc->x, fy = hc->y, fw = hc->w, fh = hc->h;
    float tx = has_card ? card.x : W / 2 - 40, ty = has_card ? card.y : H / 2 - 40, tw = has_card ? card.w : 80, th = has_card ? card.h : 80;
    *x = fx + (tx - fx) * e; *y = fy + (ty - fy) * e; *w = fw + (tw - fw) * e; *h = fh + (th - fh) * e;
    return e; // (0 to 1: how far home; also how much it covers its card)
  }
  if (hc->drag > 0) {
    float k = 1 - fminf(0.45f, hc->drag / (float)H * 0.7f);
    float cx = *x + *w / 2, cy = *y + *h / 2 + hc->drag;
    *w *= k; *h *= k; *x = cx - *w / 2; *y = cy - *h / 2;
  }
  hc->x = *x; hc->y = *y; hc->w = *w; hc->h = *h;
  return 0;
}
static int hero_done(const HeroClose *hc) { return hc->closing && frame_no - hc->at >= 12; }
// how dark the screen behind is: thinning as it's dragged, gone as it flies home
static int hero_backdrop(const HeroClose *hc) {
  if (hc->closing) return (int)(255 * (1 - fminf(1, (frame_no - hc->at) / 12.0f)));
  return (int)(255 * (1 - fminf(0.85f, hc->drag / 300.0f)));
}

static HeroClose vhero; // (the Library's full view, swiped down to close)
static unsigned vopen_at; static Rect vopen_card; static int vopen_has; // (opened from a card: it grows out of it)
static void vhero_reset(void) { if (!vhero.closing) memset(&vhero, 0, sizeof vhero); }
// Where a card is in the Library's grid once the full view closes (it scrolls there if it's out of sight)
static int lib_card_target(int k, Rect *o) {
  if (k < 0 || k >= lgrid.n) return 0;
  Rect r = lgrid.r[k];
  float sc = scroll;
  if (r.y < sc || r.y + r.h > sc + H - TOP - BAR) sc = r.y - 40;
  o->x = r.x; o->y = TOP + LIB_PAD + r.y - sc; o->w = r.w; o->h = r.h;
  return 1;
}
static void open_viewer(int k, int show) {
  LOG("open_viewer %d show=%d\n", k, show);
  if (k >= 0 && k < nshown && is_locked(shown[k]) && !show) {
    sfx_nope();
    char m[80];
    snprintf(m, sizeof m, "Locked until the slideshow reaches level %d", vault.items[shown[k]].nsfw);
    say(m);
    return;
  }
  slideshow = show;
  memset(&vhero, 0, sizeof vhero);
  vopen_has = !show && lib_card_target(k, &vopen_card); vopen_at = frame_no ? frame_no : 1;
  details = 0;
  details_y = 0;
  swipe_x = 0;
  chrome_until = frame_no + 360;
  screen = S_VIEWER;
  PT("open_viewer start");
  show_item(k);
  PT("show_item");
}
static int close_quiet; // (its sound already played: the picture flew home first)
static void close_viewer(void) {
  if (!close_quiet) sfx(SFX_BACK);
  close_quiet = 0;
  // (a slideshow running when the full view closes ends now, and says so now: not left on, to be
  //  announced as stopped whenever a picture is next opened)
  if (slideshow) { slideshow = 0; say(ss.on ? "Slideshow paused \u00b7 the session carries on" : "Slideshow ended"); }
  PT("close start");
  // (the edits made in it: written once things are still, as any (edits_at), not as it closes)
  account_time();
  stop_video();
  PT("stop_video");
  resume_save();
  PT("resume_save");
  views_save_async();
  PT("views_save_async");
  screen = S_LIBRARY;
  sel = vk;
  if (sel >= 0 && sel < lgrid.n) {
    Rect r = lgrid.r[sel];
    if (r.y < scroll || r.y + r.h > scroll + H - TOP - BAR) scroll = r.y - 40;
  }
  book_back_to_all(); // (a book opened from All: back there, at its card)
}
// (leaving a picture: it shrinks back into its card, as it grew out of it; a video, a slideshow or a
//  zoomed picture just closes)
static void view_leave(void) {
  if (!slideshow && !vid && vhero.w > 1 && !vhero.closing && zoom < 1.05f && vk >= 0 && vk < nshown && !is_video(&vault.items[shown[vk]])) {
    sfx(SFX_BACK); close_quiet = 1;
    vhero.drag = 0; vhero.closing = 1; vhero.at = frame_no;
    return;
  }
  close_viewer();
}

static void fmt_time(uint64_t ms, char *o, size_t n) { int s = (int)(ms / 1000); snprintf(o, n, "%d:%02d", s / 60, s % 60); }

static int tall_fit; static float tall_my;
static int lv_por; static float lv_mx, lv_my, lv_mag = 1, lv_aw = W, lv_ah = H; // (how the full view shows this one: viewopt.c)
