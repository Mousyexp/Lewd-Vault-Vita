// One page giving way to the next, a window going away, and the blur behind a window: each made from a copy of
// what the screen showed last.
// (part of main.c's one translation unit: #included there, in order; see main.c)
#include <psp2/kernel/dmac.h>
static int tab_of(int s); // (tabbar.c)

// ---------- what was on the screen, copied ----------
// The frame the display was given last (a whole one, the GPU done with it, and not drawn into again before this
// one is handed over; never the one being drawn, which can't be waited for in the middle of a frame's drawing),
// copied by the system's own copier: 2 MB in 2 to 3 ms, where the processor, reading video memory, takes
// thirty. NULL where there's none to be had: memory short, or an emulator that keeps the screen to itself.
typedef struct { vita2d_texture *mem, v; unsigned used; int busy; } Grab;
static Grab grabs[2]; // (the second only when the GPU may still be reading the first)
static vita2d_texture *grab_rows(int y0, int y1) {
  SceDisplayFrameBuf on;
  memset(&on, 0, sizeof on);
  on.size = sizeof on;
  if (lean() || sceDisplayGetFrameBuf(&on, SCE_DISPLAY_SETBUF_NEXTFRAME) < 0 || !on.base || on.width < W || on.height < H || on.pitch < W || (on.pitch & 7)) return NULL;
  Grab *g = NULL;
  for (int k = 0; k < 2 && !g; k++) if (!grabs[k].busy && (!grabs[k].mem || drawn_no - grabs[k].used > 2)) g = &grabs[k];
  if (!g) return NULL;
  if (g->mem && vita2d_texture_get_width(g->mem) != on.pitch) { free_later(g->mem); g->mem = NULL; }
  if (!g->mem && !(g->mem = tex_raw(on.pitch, H))) return NULL;
  if (y0 < 0) y0 = 0;
  if (y1 > H) y1 = H;
  const uint32_t *from = on.base;
  uint32_t *to = vita2d_texture_get_datap(g->mem);
  int lit = 0;
  for (int k = 0; k < 64 && !lit; k++) lit = (from[(size_t)(k / 8 * 66 + 41) * on.pitch + k % 8 * 118 + 67] & 0xFFFFFF) != 0;
  if (!lit || y1 <= y0 || sceDmacMemcpy(to + (size_t)y0 * on.pitch, from + (size_t)y0 * on.pitch, (size_t)(y1 - y0) * on.pitch * 4) < 0) return NULL;
  g->v = *g->mem;
  // (its fourth byte is what's left of the drawing, not how much of it shows)
  if (sceGxmTextureInitLinearStrided(&g->v.gxm_tex, to, SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR, W, H, on.pitch * 4) < 0) return NULL;
  vita2d_texture_set_filters(&g->v, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  g->used = drawn_no;
  return &g->v;
}
static void grab_drawn(const vita2d_texture *t) { for (int k = 0; k < 2; k++) if (t == &grabs[k].v) grabs[k].used = drawn_no; }
static Grab *grab_of(const vita2d_texture *t) { return t == &grabs[0].v ? &grabs[0] : &grabs[1]; }

// What stood in one part of the page (*was: a grab_rows of it), going as something else comes in there: u: how far
// that has come, 0 to 1; dx: how far along the old goes on its way out
static void old_part(vita2d_texture **was, float u, float dx, float x, float y, float w, float h) {
  if (!*was || u >= 1) { *was = NULL; return; }
  CLIP(x, y, x + w, y + h);
  GROUP(dx * cv_out3(u), 0, 1, 0, 0, 1 - cv_out3(cv_part(u, 0, 0.75f)));
  vita2d_draw_texture_tint_part(*was, x, y, x, y, w, h, 0xFFFFFFFFu);
  grab_drawn(*was);
}

// ---------- a window's backdrop ----------
// What was on screen, blurred, then dimmed. It's blurred on a thread of its own (some 30 ms of work: on the drawing
// thread it was two frames lost just as a window began to open) and comes up under the window a moment after the dim.
#define BLUR_W 240
#define BLUR_H 136
static struct { pthread_mutex_t m; pthread_cond_t c; int th; volatile int state; const uint32_t *src; size_t pitch; vita2d_texture *from; uint32_t *out; } blur_job = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, 0, 0, NULL, 0, NULL, NULL}; // (state: 1 to do, 2 being done, 3 done)
static vita2d_texture *blur_tex, *blur_two[2];
static unsigned blur_last, blur_at, dim_last; // (the backdrop: when it was last drawn, and when the blur in it came; when a plain dim was)
// (a quarter each way, four pixels of each 4x4 block averaged; three box passes across and three down come out as a
//  smooth Gaussian, no blocks or streaks when stretched back)
static void blur_make(const uint32_t *fb, size_t stride, uint32_t *out) {
  static uint16_t ch[3][BLUR_W * BLUR_H], tmp[BLUR_W * BLUR_H];
  for (int by = 0; by < BLUR_H; by++) {
    const uint32_t *r1 = fb + (size_t)(by * 4 + 1) * stride, *r3 = r1 + 2 * stride;
    for (int bx = 0; bx < BLUR_W; bx++) {
      uint32_t c0 = r1[bx * 4], c1 = r1[bx * 4 + 2], c2 = r3[bx * 4 + 1], c3 = r3[bx * 4 + 3];
      unsigned r = (c0 & 255) + (c1 & 255) + (c2 & 255) + (c3 & 255);
      unsigned g = ((c0 >> 8) & 255) + ((c1 >> 8) & 255) + ((c2 >> 8) & 255) + ((c3 >> 8) & 255);
      unsigned b = ((c0 >> 16) & 255) + ((c1 >> 16) & 255) + ((c2 >> 16) & 255) + ((c3 >> 16) & 255);
      int i = by * BLUR_W + bx;
      ch[0][i] = (uint16_t)(r * 64); ch[1][i] = (uint16_t)(g * 64); ch[2][i] = (uint16_t)(b * 64); // (x256 fixed point)
    }
  }
  const int R = 3; // (each pass: 7 wide; the /7 below is a multiply)
  for (int c = 0; c < 3; c++) {
    uint16_t *a = ch[c];
    for (int it = 0; it < 3; it++) {
      for (int y = 0; y < BLUR_H; y++) { // across: a running sum
        const uint16_t *row = a + y * BLUR_W;
        unsigned sum = 0;
        for (int d = -R; d <= R; d++) sum += row[d < 0 ? 0 : d];
        for (int x = 0; x < BLUR_W; x++) {
          tmp[y * BLUR_W + x] = (uint16_t)(((uint64_t)sum * 9363) >> 16); // (/7: the Cortex-A9 has no divide instruction)
          int from = x - R < 0 ? 0 : x - R, to = x + R + 1 >= BLUR_W ? BLUR_W - 1 : x + R + 1;
          sum += row[to] - row[from];
        }
      }
      for (int x = 0; x < BLUR_W; x++) { // down
        unsigned sum = 0;
        for (int d = -R; d <= R; d++) sum += tmp[(d < 0 ? 0 : d) * BLUR_W + x];
        for (int y = 0; y < BLUR_H; y++) {
          a[y * BLUR_W + x] = (uint16_t)(((uint64_t)sum * 9363) >> 16);
          int from = y - R < 0 ? 0 : y - R, to = y + R + 1 >= BLUR_H ? BLUR_H - 1 : y + R + 1;
          sum += tmp[to * BLUR_W + x] - tmp[from * BLUR_W + x];
        }
      }
    }
  }
  for (int i = 0; i < BLUR_W * BLUR_H; i++) out[i] = RGBA(ch[0][i] >> 8, ch[1][i] >> 8, ch[2][i] >> 8, 255);
}
static void *blur_main(void *arg) {
  (void)arg;
  pin_to_core(1);
  pthread_mutex_lock(&blur_job.m);
  for (;;) {
    while (blur_job.state != 1) pthread_cond_wait(&blur_job.c, &blur_job.m);
    blur_job.state = 2;
    pthread_mutex_unlock(&blur_job.m);
    blur_make(blur_job.src, blur_job.pitch, blur_job.out);
    pthread_mutex_lock(&blur_job.m);
    flag_set(blur_job.state, 3);
  }
  return NULL;
}
static int blur_state(void) { return flag_get(blur_job.state); }
// (each frame: a blur that's done goes into its picture, 128 KB)
static void blur_take(void) {
  if (!blur_job.th || blur_state() != 3) return;
  vita2d_texture **t = blur_tex == blur_two[0] && blur_two[0] ? &blur_two[1] : &blur_two[0]; // (never the one on screen)
  if (!*t && (*t = tex_new(BLUR_W, BLUR_H))) vita2d_texture_set_filters(*t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  if (*t) {
    uint8_t *d = vita2d_texture_get_datap(*t);
    const unsigned ds = vita2d_texture_get_stride(*t);
    for (int y = 0; y < BLUR_H; y++) memcpy(d + (size_t)y * ds, blur_job.out + y * BLUR_W, BLUR_W * 4);
    blur_tex = *t; blur_at = now_at();
  }
  grab_of(blur_job.from)->busy = 0;
  flag_set(blur_job.state, 0); // (its thread waits for a 1)
}
// (the copy it's made from back, when there is a new one)
static vita2d_texture *blur_snap(void) {
  // (the same screen as the last blur, as when a menu is opened again or Filter follows Sort: that blur, as it is;
  //  256 pixels looked at to know)
  static uint32_t was;
  SceDisplayFrameBuf on;
  memset(&on, 0, sizeof on);
  on.size = sizeof on;
  if (sceDisplayGetFrameBuf(&on, SCE_DISPLAY_SETBUF_NEXTFRAME) >= 0 && on.base && on.width >= W && on.height >= H) {
    uint32_t fp = 2166136261u;
    for (int k = 0; k < 256; k++) { fp ^= ((const uint32_t *)on.base)[(size_t)(k / 16 * 34 + 17) * on.pitch + k % 16 * 60 + 30]; fp *= 16777619u; }
    if (blur_tex && fp == was) return NULL;
    was = fp;
  }
  blur_tex = NULL; blur_at = 0;
  static Threads th = {.what = blur_main, .kb = 32, .many = 1};
  if (blur_job.th && threads_none(&th)) threads_begin(&th); // (it couldn't be begun: the window has the dim alone, and it's tried again)
  if (blur_job.th && blur_state()) return NULL; // (the last one's still being made: this window has the dim alone)
  vita2d_texture *t = grab_rows(0, H);
  if (!t || (!blur_job.out && !(blur_job.out = malloc(BLUR_W * BLUR_H * 4)))) return t;
  threads_begin(&th);
  blur_job.th = 1;
  Grab *g = grab_of(t);
  g->busy = 1;
  pthread_mutex_lock(&blur_job.m);
  blur_job.from = t; blur_job.src = vita2d_texture_get_datap(g->mem); blur_job.pitch = vita2d_texture_get_width(g->mem);
  blur_job.state = 1;
  pthread_cond_signal(&blur_job.c);
  pthread_mutex_unlock(&blur_job.m);
  return t;
}
static struct { int dim; float blur; } back; // (as it was drawn last: a window going away takes it along)
static void backdrop_draw(float a) {
  const float in_ = blur_at ? cv_soft(run(blur_at, 12)) : 0;
  if (blur_tex && back.blur > 0 && in_ > 0) vita2d_draw_texture_tint_scale(blur_tex, 0, 0, (float)W / BLUR_W, (float)H / BLUR_H, RGBA(255, 255, 255, (int)(255 * a * back.blur * in_)));
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(back.dim * a)));
}
// (call first thing when drawing a window, each frame it's up; a: how dark over the blur, 0-255;
//  fade: 0-1 as it comes in)
static void popup_backdrop(int a, float fade) {
  GROUP_NONE();
  if (drawn_no - blur_last > 3) blur_snap(); // (just opened: what's behind it now. The display can be three frames behind: a window closed since then could still be on it)
  blur_last = drawn_no;
  back.dim = a; back.blur = 1;
  backdrop_draw(cv_01(fade));
}
// (a window with nothing drawn under it, its page left out for being hidden: that page as it was stands in for it
//  until the blur has come up over it)
static vita2d_texture *still;
static void popup_alone(int a, float fade) {
  if (drawn_no - blur_last > 3) {
    still = blur_snap();
    if (!still) still = grab_rows(0, H);
    blur_last = drawn_no;
  }
  if (still && blur_tex && run(blur_at, 12) >= 1 && fade >= 1) still = NULL;
  if (still) { GROUP_NONE(); vita2d_draw_texture(still, 0, 0); grab_drawn(still); }
  popup_backdrop(a, fade);
}
// (over a video that plays on, or a full picture: only darker. And over a list the window's about, which stays in sight
//  behind it: as dark as the Library's tags and the Browser's saves have it)
#define SIDE_DIM 120
static void popup_dim(int a, float fade) {
  GROUP_NONE();
  dim_last = drawn_no;
  back.dim = a; back.blur = 0;
  backdrop_draw(cv_01(fade));
}

// ---------- a window coming in ----------
enum { GO_BACK, GO_DOWN, GO_RIGHT, GO_LEFT, GO_UP }; // (where it comes from and goes to: grown from a little smaller, or in from a side)
static struct { int id, how; unsigned seen, at; Spring s; float x, y, w, h; } win_in;
static float win_up; // (how far in the window being drawn is, 0 to 1: for its backdrop)
static Group win_open(int id, int how, float x, float y, float w, float h) {
  if (win_in.id != id || drawn_no - win_in.seen > 2) { win_in.id = id; win_in.how = how; win_in.s = (Spring){0, 0}; win_in.at = frame_no > 1 ? frame_no - 1 : 1; }
  win_in.seen = drawn_no;
  win_in.x = x; win_in.y = y; win_in.w = w; win_in.h = h;
  const float u = spring(&win_in.s, 1, 0.27f, how == GO_BACK ? 0.74f : 0.86f, 0.0015f), off = 1 - u, a = cv_out2(run(win_in.at, 9));
  win_up = cv_out2(run(win_in.at, 14));
  switch (how) {
    case GO_RIGHT: return grp_with(off * fminf(260, W - x), 0, 1, 0, 0, a);
    case GO_LEFT: return grp_with(-off * fminf(260, x + w), 0, 1, 0, 0, a);
    case GO_DOWN: return grp_with(0, off * fminf(160, H - y), 1, 0, 0, a);
    case GO_UP: return grp_with(0, -off * fminf(90, y + h), 1, 0, 0, a);
  }
  return grp_with(0, off * 10, 1 - 0.14f * off, x + w / 2, y + h / 2, a);
}
// All of a window, to the end of the block it's in (WINDOW first, then its backdrop, by win_up)
#define WINDOW(id, how, x, y, w, h) GROUP_TO(win_open(id, how, x, y, w, h))
// (the k-th thing in it, on its way in after it: 0 to 1, each a moment after the one before)
static float win_item(int k) { return cv_out3(run(win_in.at + 2 + k * 2, 18)); }

// ---------- a window going away ----------
// Each window says where it lies once it's all drawn (win_done). In the first frame it doesn't, it's gone: its
// picture, as it was last on the screen, goes away over the page, and its backdrop clears.
typedef struct { int id, how, scr; float x, y, w, h, r; } Win;
static Win win_now, win_was;
static struct { Win w; unsigned at; vita2d_texture *t; int back; } win_gone;
static int win_along; // (the page changes as this window goes, to the one that has been behind it all along: it goes away over that)
static void win_forget(void) { win_was.id = win_now.id = 0; } // (it's part of a page that's giving way: it goes with that)
static void win_here(int id, int how, float x, float y, float w, float h, float r) { win_now = (Win){id, how, screen, x, y, w, h, r}; }
static void win_done(float r) { win_here(win_in.id, win_in.how, win_in.x, win_in.y, win_in.w, win_in.h, r); }
// A part of a picture the size of the screen, in a box with round corners, moved and grown by its group
static void part_round(vita2d_texture *t, float x, float y, float w, float h, float r, unsigned tint) {
  DRAW_GUARD(x, y, w, h, r);
  r = fminf(r, fminf(w, h) / 2);
  enum { Q = 8 };
  vita2d_texture_vertex *v = vita2d_pool_memalign((Q + 1) * 4 * sizeof *v, 16);
  if (!v) return;
  // (strips across: down the top corners, then the bottom ones)
  int n = 0;
  for (int half = 0; half < 2; half++) for (int k = 0; k <= Q; k++) {
    const float an = 1.5707963f * (half ? k : Q - k) / Q, in_ = r * (1 - cosf(an)), dy = r * (1 - sinf(an)), py = half ? y + h - r + r * sinf(an) : y + dy;
    v[n++] = (vita2d_texture_vertex){x + in_, py, 0.5f, (x + in_) / W, py / H};
    v[n++] = (vita2d_texture_vertex){x + w - in_, py, 0.5f, (x + w - in_) / W, py / H};
  }
  vita2d_draw_array_textured(t, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v, (size_t)n, tint);
}
// (at the end of a frame's drawing; turned: the page itself has changed, and takes the window along)
static void win_end(int turned) {
  enum { LONG = 13 };
  if (win_along) { win_now.scr = win_was.scr = screen; win_along = 0; }
  else if (turned) win_gone.at = 0;
  else if (win_was.id && win_was.id != win_now.id && win_was.scr == screen) {
    win_gone.w = win_was; win_gone.at = now_at();
    win_gone.back = (drawn_no - blur_last <= 2 || (dim_last && drawn_no - dim_last <= 2)) && !win_now.id;
    win_gone.t = grab_rows((int)win_was.y - 2, (int)(win_was.y + win_was.h) + 3);
  }
  if (win_gone.at && win_gone.w.scr == screen) {
    const float u = run(win_gone.at, LONG), e = cv_in2(u) * 0.4f + cv_out2(u) * 0.6f, a = 1 - cv_out2(u);
    const Win *w = &win_gone.w;
    if (u < 1) {
      if (win_gone.back) backdrop_draw(1 - u);
      if (win_gone.t) {
        static const signed char DX[] = {0, 0, 1, -1, 0}, DY[] = {0, 1, 0, 0, -1};
        const int side = w->how != GO_BACK;
        GROUP(DX[w->how] * e * 90, side ? DY[w->how] * e * 70 : e * 8, side ? 1 : 1 - 0.07f * e, w->x + w->w / 2, w->y + w->h / 2, a);
        part_round(win_gone.t, w->x, w->y, w->w, w->h, w->r, 0xFFFFFFFFu);
        grab_drawn(win_gone.t);
      }
    } else win_gone.at = 0;
  } else win_gone.at = 0;
  win_was = win_now;
  win_now.id = 0;
}

// ---------- one page giving way to the next ----------
// Between the bar's tabs, and the Browser's kinds, the pages pass sideways, the way the bar's capsule goes; a page
// further in comes up from a little behind and the way back is the reverse. The new page is drawn as always, on
// its way to its place; the old one, a picture now, is over it, going and thinning away. The cover, the calculator, the
// PIN pad and an untraceable vault's lock are there at once, with nothing of what was. On the way back from them the cover
// is lifted off, as a phone's lock screen is; the others are gone, and the page comes up out of the background.
enum { TURN_NONE, TURN_SIDE, TURN_IN, TURN_OUT, TURN_CIRCLE, TURN_CIRCLE_BACK, TURN_LIFT, TURN_THROUGH, TURN_OWN }; // (THROUGH: the loading screen, gone through; OWN: the new page has a way in of its own)
#define TURN_LONG 20
typedef struct { float x, y, w, h; } Pill;
static Pill bar_now; // (the tab bar's pill, where it was drawn last: tabbar.c)
static struct { int kind, dir, bar, bare, kinds; unsigned at, over, shut; vita2d_texture *old; Pill pill; } turn; // (over: the frame the old page was drawn in last; pill: the bar's in it; shut: when Your stats last closed into its button; kinds: from one
// of the Browser's kinds to another: what's at the top of both stays where it is, the kinds' buttons above all)
static int turn_own; // (set before a change of page: the next page has a way in of its own)
static int page_private(int s) { return s == S_COVER || s == S_CALC || s == S_PIN || s == S_LOCKED; }
static int page_depth(int s) {
  switch (s) {
    case S_LIBRARY: case S_WEB: case S_VIDEOS: case S_MANGA: case S_COMICS: case S_SHOW: case S_SETTINGS: case S_PICK: return 0;
    case S_VIEWER: case S_WEBVIEW: case S_READER: return 2;
  }
  return 1;
}
static void turn_start(int from, int to) {
  turn.at = 0; turn.old = NULL; turn.bare = 0;
  const int own = turn_own;
  turn_own = 0;
  if (from == to || from < 0 || page_private(to) || to == S_TEST || from == S_TEST) return;
  const int fd = page_depth(from), td = page_depth(to), ft_ = tab_of(from), tt = tab_of(to);
  turn.dir = 1; turn.bar = turn.kinds = 0;
  if (page_private(from) && from != S_COVER) { turn.kind = TURN_IN; turn.at = frame_no > 1 ? frame_no - 1 : 1; return; }
  if (from == S_COVER) turn.kind = TURN_LIFT;
  else if (from == S_UNLOCKING) turn.kind = TURN_THROUGH;
  else if (own) turn.kind = TURN_OWN;
  else if (from == S_LIBRARY && to == S_STATS) turn.kind = TURN_CIRCLE;
  else if (from == S_STATS && to == S_LIBRARY) turn.kind = TURN_CIRCLE_BACK;
  else if (!fd && !td && ft_ >= 0 && tt >= 0) {
    // (the Browser's kinds stand side by side too: pictures, videos, comics)
    const int a = ft_ * 4 + (from == S_VIDEOS ? 1 : from == S_COMICS ? 2 : from == S_MANGA ? 3 : 0), b = tt * 4 + (to == S_VIDEOS ? 1 : to == S_COMICS ? 2 : to == S_MANGA ? 3 : 0);
    turn.kind = TURN_SIDE; turn.dir = b > a ? 1 : -1; turn.bar = 1; turn.pill = bar_now; turn.kinds = ft_ == tt && from != S_SHOW && to != S_SHOW;
  } else turn.kind = td < fd ? TURN_OUT : TURN_IN;
  turn.old = grab_rows(0, H);
  turn.at = frame_no > 1 ? frame_no - 1 : 1; // (on its way in its very first frame)
}
// (the loading screen over it goes: the page comes up from behind, nothing else over it)
static void turn_rise(void) { turn.kind = TURN_THROUGH; turn.old = NULL; turn.bare = 1; turn.at = now_at(); }
// (Your stats opens in a circle about its button in the Library's corner, from rest, with some way on it, and a long
//  glide to its end; and goes back into it. The rim's distance from that corner, u of the way)
enum { ROUND_LONG = 62, ROUND_BACK = 46, ROUND_R0 = 69, ROUND_R1 = 1120 };
static float round_go(float u, int back) { return cv_glide(u, back ? 5 : 6.6f); }
static float round_r(float u, int back) { const float e = round_go(u, back); return ROUND_R0 + (ROUND_R1 - ROUND_R0) * (back ? 1 - e : e); }
static int round_when(float d) { int f = 0; while (f < ROUND_LONG && round_r((float)f / ROUND_LONG, 0) < d) f++; return f; } // (in how many frames it gets that far, opening)
static float turn_u(void) { return turn.at ? run(turn.at, turn.kind == TURN_CIRCLE ? ROUND_LONG : turn.kind == TURN_CIRCLE_BACK ? ROUND_BACK : TURN_LONG) : 1; }
// The new page's place, for the whole of its drawing
static Group turn_page(void) {
  const float u = turn_u();
  if (u >= 1) return grp;
  const float left = 1 - cv_out5(u);
  switch (turn.kind) {
    case TURN_SIDE: return grp_with(turn.dir * 70 * left, 0, 1, 0, 0, 1);
    case TURN_IN: return grp_with(0, 0, 1 - 0.045f * left, W / 2, H / 2, 1);
    case TURN_LIFT: case TURN_THROUGH: return grp_with(0, 0, 1 - 0.07f * left, W / 2, H / 2, 1);
    case TURN_OUT: return grp_with(0, 0, 1 + 0.035f * left, W / 2, H / 2, 1);
    case TURN_CIRCLE: return grp_with(0, 0, 1 - 0.08f * (1 - round_go(u, 0)), W, 0, 1);      // (it spreads out from the corner as it opens...
    case TURN_CIRCLE_BACK: return grp_with(0, 0, 1 + 0.07f * (1 - round_go(u, 1)), W, 0, 1); //  ...and what was pushed aside comes back)
  }
  return grp;
}
// How far aside that has the page's top, where that's to stay in its place
static float turn_aside(void) { const float u = turn_u(); return u < 1 && turn.kind == TURN_SIDE && turn.kinds ? turn.dir * 70 * (1 - cv_out5(u)) : 0; }
// (the old page, d pixels aside by now, all but the tab bar's pill in it, which stays where it is: a hole of its shape,
//  under the bar. What would show of the hole, its rim and where the page's moving brings it out from under the bar, is
//  filled with the page beside it, mirrored)
static void turn_picture(float a, float d) {
  enum { N = 20, ROW = (N + 1) * 2 };
  const unsigned tint = RGBA(255, 255, 255, (int)(255 * a));
  const Pill p = turn.pill;
  const float r = p.h / 2, foot = p.y + p.h;
  vita2d_texture_vertex *v = turn.bar && r > 0 ? vita2d_pool_memalign(ROW * 4 * sizeof *v, 16) : NULL;
  if (!v) { vita2d_draw_texture_tint(turn.old, 0, 0, tint); return; }
  const float a0 = acosf(r / (r + 1)); // (a pixel outside its round ends, which are soft)
  for (int k = 0; k <= N; k++) {
    const float an = a0 + (3.1415927f - 2 * a0) * k / N, c = cosf(an), y = p.y + r - (r + 1) * c, out = (r + 1) * sinf(an), l = p.x + r - out, q = p.x + p.w - r + out;
    const float rim = 3 + 7 * c * c, ml = rim + fmaxf(0, -d), mr = rim + fmaxf(0, d);
    const float at[8] = {0, l, q, W, l, l + ml, q - mr, q}, of[8] = {0, l, q, W, l, l - ml, q + mr, q};
    for (int j = 0; j < 8; j++) v[j / 2 * ROW + k * 2 + (j & 1)] = (vita2d_texture_vertex){at[j], y, 0.5f, of[j] / W, y / H};
  }
  vita2d_draw_texture_tint_part(turn.old, 0, 0, 0, 0, W, p.y, tint);
  for (int j = 0; j < 4; j++) vita2d_draw_array_textured(turn.old, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v + j * ROW, ROW, tint);
  if (foot < H) vita2d_draw_texture_tint_part(turn.old, 0, foot, 0, foot, W, H - foot, tint);
}
// The old page outside a circle (back: inside it, and drawn in with it as it closes: less and less towards the tab bar,
// which stays where it is, the one in the old page too) about the Library's corner; the circle's shadow on what's
// around it, its bright rim, and a fainter one following it
static void turn_circle(float u, int back) {
  enum { N = 56, RINGS = 7, SHADE = 84 };
  const float cx = W, cy = -2, r = round_r(u, back), e = round_go(u, back), a = back ? 0 : r, b = back ? r : fmaxf(1120, r + 60), much = back ? -0.1f * e : 0;
  const int lum = back ? 255 : 255 - (int)(80 * e);
  vita2d_texture_vertex *v = vita2d_pool_memalign((N + 1) * 2 * RINGS * sizeof *v, 16);
  vita2d_color_vertex *dim = vita2d_pool_memalign((N + 1) * 2 * sizeof *dim, 16);
  if (!v || !dim) return;
  for (int k = 0; k <= N; k++) {
    const float an = 1.5607963f + 1.5907963f * k / N, co = cosf(an), s = sinf(an);
    for (int j = 0; j <= RINGS; j++) {
      const float q = a + (b - a) * j / RINGS, sc = 1 + much * (1 - cv_soft((cy + s * q - 290) / 175));
      const vita2d_texture_vertex p = {cx + co * q, cy + s * q, 0.5f, (cx + co * q / sc) / W, (cy + s * q / sc) / H};
      if (j < RINGS) v[(j * (N + 1) + k) * 2] = p;
      if (j) v[((j - 1) * (N + 1) + k) * 2 + 1] = p;
    }
    for (int j = 0; j < 2; j++) { const float z = r + j * SHADE; dim[k * 2 + j] = (vita2d_color_vertex){cx + co * z, cy + s * z, 0.5f, RGBA(0, 0, 0, j ? 0 : 120)}; }
  }
  for (int j = 0; j < RINGS; j++) vita2d_draw_array_textured(turn.old, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v + j * (N + 1) * 2, (N + 1) * 2, RGBA(lum, lum, lum, 255));
  vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, dim, (N + 1) * 2);
  SOFT(1);
  arc(cx, cy, r, 3, 0.49f, 0.76f, with_alpha(ACC, 215));
  if (!back && u < 0.6f) arc(cx, cy, r * (0.82f + 0.1f * u), 1.6f, 0.49f, 0.76f, with_alpha(ACC, (int)(90 * (1 - u / 0.6f))));
}
// The old page over the new one: called where the tab bar's about to be drawn, or at the end of the page
static void turn_old(void) {
  if (!turn.at || turn.over == drawn_no || turn.kind == TURN_OWN || turn.bare) return;
  const float u = turn_u();
  turn.over = drawn_no;
  if (u >= 1) { if (turn.kind == TURN_CIRCLE_BACK) turn.shut = now_at(); turn.at = 0; turn.old = NULL; return; }
  GROUP_NONE();
  if (!turn.old) { vita2d_draw_rectangle(0, 0, W, H, with_alpha(BG, (int)(255 * (1 - cv_out3(u))))); return; } // (no copy to be had: the new page comes up out of the background)
  const float e = cv_out5(u);
  if (turn.kind == TURN_CIRCLE || turn.kind == TURN_CIRCLE_BACK) {
    turn_circle(u, turn.kind == TURN_CIRCLE_BACK);
  } else if (turn.kind == TURN_LIFT) { // (up and away, the page under it dark at first)
    const float up = H * cv_mix(cv_soft(u), cv_out3(u), 0.6f);
    vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(150 * (1 - cv_out2(u)))));
    GROUP(0, -up, 1, 0, 0, 1);
    vita2d_draw_texture(turn.old, 0, 0);
    grad(0, H, W, 36, RGBA(0, 0, 0, 255), 110, 0, 0);
  } else {
    const float d = turn.kind == TURN_SIDE && !turn.kinds ? -turn.dir * 50 * e : 0;
    GROUP(d, 0, turn.kind == TURN_IN ? 1 + 0.04f * e : turn.kind == TURN_THROUGH ? 1 + 0.16f * e : turn.kind == TURN_OUT ? 1 - 0.045f * e : 1, W / 2, H / 2, 1);
    turn_picture(1 - cv_out3(cv_part(u, 0, 0.8f)), d);
  }
  grab_drawn(turn.old);
}
// (the page changed while the old one was being drawn, which may have been left half done: what the screen
//  showed last goes over it, whole, and the change begins with the next frame)
static void turn_hold(void) {
  if (!turn.old) return;
  GROUP_NONE();
  vita2d_draw_texture(turn.old, 0, 0);
  grab_drawn(turn.old);
  turn.at = now_at();
}
static void turn_stop(void) { turn.at = 0; turn.old = NULL; }
// (memory short: the copies go, but for one the blur's being made from)
static void turns_free(void) {
  turn_stop();
  win_gone.at = 0; win_gone.t = still = NULL;
  for (int k = 0; k < 2; k++) if (grabs[k].mem && !grabs[k].busy) { free_later(grabs[k].mem); grabs[k].mem = NULL; }
}
