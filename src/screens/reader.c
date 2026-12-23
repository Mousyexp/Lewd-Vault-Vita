// The comic reader: one engine for the Library's books and the Comics tab's chapters (compiled inside
// main.c, after slideshow.c). Each gives it its pages (ComicSrc); it draws them and takes the buttons and
// touch, as the reading options say (cfg.c*):
//   Reading      pages, one at a time / a continuous strip, scrolled
//   Orientation  landscape / portrait (the Vita held on its side: its right edge up)
//   Page turn    slide / fade / zoom / none
//   Direction    left to right / right to left (manga)
//   Taps         the sides turn pages / anywhere: the next / only the controls
//   Double tap   zoom / nothing
//   Rear pad     a swipe on the back turns pages / nothing
// Everything is worked out in "reading" coordinates (what the reader sees as across and down) and
// turned onto the screen only when drawn, so portrait is the same code.

typedef struct {
  int n, cur;                      // the pages, and the one shown
  vita2d_texture *(*tex)(int k);   // its picture, or NULL (not here yet)
  vita2d_texture *(*low)(int k);   // (its small one, shown until then; NULL: it has none)
  float (*aspect)(int k);          // its height over its width, 0 not known
  void (*go)(int k);               // k becomes the page shown (its picture asked for)
  int (*now)(void);                // the page shown now (a source may not have moved: pages still coming)
  void (*close)(void);
  void (*finer)(int k, int w, int h); // (page k again, w x h, into vfine: it's zoomed in)
  int (*own)(int k);               // how wide its own picture is, 0 not known
  const char *(*why)(int k);       // why it can't be shown, NULL: it's on its way
  const char *title;
  int strip;                       // (a webtoon's: read as a continuous strip, whatever the setting)
  int room;                        // (how wide its own button is, left of Options: the page's number goes beside it)
  int again;                       // (a page that can't be shown is tried again by itself)
  int busy;                        // (a window of its owner's is over it, or about to be: no guide now)
  int (*part)(void);               // (which of its chapters it is: going past an end may go on to another; NULL: it's all one)
} ComicSrc;

static const char *const RD_MODE[] = {"Pages", "Continuous strip"};
static const char *const RD_ORIENT[] = {"Landscape", "Portrait (on its side)"};
static const char *const RD_ANIM[] = {"Slide", "Fade", "Zoom", "None"};
static const char *const RD_DIR[] = {"Left to right", "Right to left (manga)"};
static const char *const RD_TAP[] = {"Sides turn pages", "Anywhere: the next", "Only the controls"};
static const char *const RD_DBL[] = {"Zoom", "Nothing", "Fit width"};
static const char *const RD_BACK[] = {"Swipe turns pages", "Nothing"};
static const char *const RD_SPREAD[] = {"Off", "On", "On, cover alone"};
enum { RO_MODE, RO_SPREAD, RO_ORIENT, RO_ANIM, RO_DIR, RO_TAP, RO_DBL, RO_BACK, RO_DIM, RO_WARM, RO_N };
static const char *const RO_ICON[RO_N] = {"pages", "book", "rotate", "swipe", "direction", "tap", "zoom", "touchpad", "eye", "flame"};
static const char *const RO_NAME[RO_N] = {"Reading", "Two pages (landscape)", "Orientation", "Page turn", "Direction", "Taps", "Double tap", "Rear touchpad", "Dimmer", "Warmth (for the night)"};
// Each book keeps its own reading (pages or strip), direction and two pages once they're changed while
// reading it (DATA/book_modes.tsv: title, mode, direction, spread); the others follow the settings.
#define BOOK_MODES DATA "/book_modes.tsv"
static struct { int cmode, cdir, cspread; } bk; // (the book open: its own, else the settings')
static char bk_title[200];
static int bk_own, ro_in_book; // (it has its own; the options were opened from the reader)
static void bk_open(const char *title) {
  snprintf(bk_title, sizeof bk_title, "%s", title ? title : "");
  bk_own = 0;
  if (bk_title[0]) saver_flush(); // (a setup just changed for another book: written first)
  FILE *f = bk_title[0] ? fopen(BOOK_MODES, "r") : NULL;
  char ln[320];
  while (f && fgets(ln, sizeof ln, f)) {
    ln[strcspn(ln, "\r\n")] = 0;
    char *t = strrchr(ln, '\t'); if (!t) continue; *t = 0; int sp = atoi(t + 1);
    char *u = strrchr(ln, '\t'); if (!u) continue; *u = 0; int dir = atoi(u + 1);
    char *v = strrchr(ln, '\t'); if (!v) continue; *v = 0; int mode = atoi(v + 1);
    if (strcmp(ln, bk_title)) continue;
    bk.cmode = mode == 1; bk.cdir = dir == 1; bk.cspread = sp >= 0 && sp <= 2 ? sp : 0; bk_own = 1;
  }
  if (f) fclose(f);
}
static void bk_save(void) {
  if (!bk_title[0]) return;
  MemF m = {0};
  FILE *f = fopen(BOOK_MODES, "r");
  char ln[320];
  int kept = 0;
  while (f && fgets(ln, sizeof ln, f) && kept < 400) { // (the newest 400 books)
    char key[320]; snprintf(key, sizeof key, "%s", ln);
    char *t = strchr(key, '\t'); if (!t) continue; *t = 0;
    if (!strcmp(key, bk_title)) continue;
    mf_printf(&m, "%s", ln); kept++;
  }
  if (f) fclose(f);
  char clean[200]; snprintf(clean, sizeof clean, "%s", bk_title);
  for (char *c = clean; *c; c++) if (*c == '\t' || *c == '\n' || *c == '\r') *c = ' ';
  MemF all = {0};
  mf_printf(&all, "%s\t%d\t%d\t%d\n%s", clean, bk.cmode, bk.cdir, bk.cspread, m.s ? m.s : "");
  free(m.s);
  file_save(BOOK_MODES, &all);
}
static int ro_book_key(int k) { return ro_in_book && (k == RO_MODE || k == RO_DIR || k == RO_SPREAD); }
static int *ro_val(int k) {
  if (ro_book_key(k)) return k == RO_MODE ? &bk.cmode : k == RO_DIR ? &bk.cdir : &bk.cspread;
  switch (k) {
    case RO_MODE: return &cfg.cmode; case RO_ORIENT: return &cfg.corient; case RO_ANIM: return &cfg.canim;
    case RO_DIR: return &cfg.cdir; case RO_TAP: return &cfg.ctap; case RO_DBL: return &cfg.cdbl; case RO_DIM: return &cfg.rdim; case RO_WARM: return &cfg.rwarm;
    case RO_SPREAD: return &cfg.cspread; default: return &cfg.cback;
  }
}
static int ro_count(int k) { static const int N[RO_N] = {2, 3, 2, 4, 2, 3, 3, 2, 7, 6}; return N[k]; } // (dimmer: off, 10..60 %; warmth: off, 20..100 %)
static const char *ro_text(int k) {
  int v = *ro_val(k);
  switch (k) {
    case RO_MODE: return RD_MODE[v]; case RO_ORIENT: return RD_ORIENT[v]; case RO_ANIM: return RD_ANIM[v];
    case RO_DIR: return RD_DIR[v]; case RO_TAP: return RD_TAP[v]; case RO_DBL: return RD_DBL[v]; case RO_SPREAD: return RD_SPREAD[v];
    case RO_DIM: case RO_WARM: { static char b[16]; if (!v) return "Off"; snprintf(b, sizeof b, "%d%%", v * (k == RO_DIM ? 10 : 20)); return b; }
    default: return RD_BACK[v];
  }
}

// ----- the reading options: a panel, from the reader (△ or its button) or from Settings -----
static int ro_open, ro_sel;
static void draw_reading_options(void) {
  const int w = 560, rh = 46, x = (W - w) / 2, y = 4, h = RO_N * rh + 66;
  WINDOW(117, GO_BACK, x, y, w, h);
  popup_alone(110, win_up);
  rrect(x, y, w, h, 22, SURF);
  icon("book", x + 30, y + 30, ACC);
  text(x + 50, y + 37, TEXT, 20, "Reading comics");
  text(x + w - 24 - text_w(13, "←→ change  ·  ○ done"), y + 36, FAINT, 13, "←→ change  ·  ○ done");
  int d = 0;
  row_light(31, x + 10, y + 56 + ro_sel * rh, 0, w - 20, rh - 6, 14, SURF2);
  for (int k = 0; k < RO_N; k++) {
    const int ry = y + 56 + k * rh, on = k == ro_sel, cy = ry + (rh - 6) / 2;
    const float e = win_item(k), lit = on_off(key_of(32, 0, k), on);
    GROUP(0, 14 * (1 - e), 1, 0, 0, e);
    rrect(x + 22, cy - 16, 32, 32, 10, with_alpha(ACC, (int)(45 + 210 * lit)));
    icon(RO_ICON[k], x + 38, cy, mix_col(ACC, RGBA(20, 12, 16, 255), lit));
    text(x + 68, cy + 6, TEXT, 17, RO_NAME[k]);
    if (ro_book_key(k)) text(x + 76 + text_w(17, RO_NAME[k]), cy + 6, FAINT, 13, "this book");
    roll_text(key_of(32, 1, k), x + w - 54, cy + 6, ACC, 16, ro_text(k), 1);
    text(x + w - 40, cy + 7, mix_col(FAINT, ACC, lit), 20, "›");
    if (on) focus_ring(x + 10, ry, w - 20, rh - 6);
    if (hit(x, ry, w, rh)) { ro_sel = k; d = in.tap_x < x + w / 2 ? -1 : 1; }
  }
  win_done(22);
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) sfx(SFX_TICK);
  if (in.pressed & SCE_CTRL_DOWN) ro_sel = (ro_sel + 1) % RO_N;
  if (in.pressed & SCE_CTRL_UP) ro_sel = (ro_sel + RO_N - 1) % RO_N;
  if (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_CROSS)) d = 1;
  if (in.pressed & SCE_CTRL_LEFT) d = -1;
  if (d) { int *v = ro_val(ro_sel), n = ro_count(ro_sel); *v = (*v + d + n) % n; sfx(SFX_TOGGLE); if (ro_book_key(ro_sel)) { bk_own = 1; bk_save(); } else cfg_save(); }
  if ((in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE)) || (in.tap && (in.tap_x < x || in.tap_x > x + w || in.tap_y > y + h))) { sfx(SFX_CLOSE); ro_open = 0; }
  in.pressed = 0; in.tap = 0; in.touching = 0; in.dbl = 0; in.flicked = 0;
}
// ----- the engine -----
static struct {
  int open;                      // (a book's been read since it was all cleared)
  float zoom, pan_x, pan_y;      // (pages: zoomed in, and where)
  int top;                       // (a tall page is at its top, till it's moved)
  FullMove m;                    // (pages: the turn under way, a zoom going by itself, a page flung: flight.c)
  struct { float zoom, x, y; } was; // (how the page it came from lay: it goes out so)
  unsigned soft_at; int soft_from, soft_dir; // (a turn that fades instead: since when, from which page, which way)
  int paging;                    // (the finger that's down takes the pages along)
  unsigned caught, spent;        // (which finger that is; one that's done with: it was down as a button turned the page)
  float d0, z0, mx, my;          // (a pinch: how far apart and how big it was then, and the middle of the fingers)
  float off, vel;                // (strip: where the page shown starts down the screen, and its fling)
  Spring by;                     // (strip, a tall page: how far a button has it still to go)
  float push;                    // (and how fast the stick has it going)
  unsigned chrome_until; Spring chrome; // (the controls: until when they're shown, and how far they're in)
  float back_sw; int back_done;  // (the rear touchpad's swipe so far; it has turned its page)
} rd;
#define RD_GAP (s->strip ? 0 : 8) // (between pages in a strip; a webtoon's bands meet)
static int rd_portrait(void) { return cfg.corient == 1; }
static float rd_rw(void) { return rd_portrait() ? H : W; } // (the reading space: across)
static float rd_rh(void) { return rd_portrait() ? W : H; } // (and down)
// The size a page is made at, so each of its pixels is one of the screen's: as wide as it's read in a strip,
// or for a tall one (scrolled down); else whole on the screen. how: which way it's read (rd_how), so that one
// made for another way is made again. aspect: its height over its width, 0 not known.
static int rd_how(int strip) { return rd_portrait() | (strip || bk.cmode == 1) << 1; }
static void rd_box(int how, float aspect, int *w, int *h) {
  *w = how & 1 ? H : W; *h = how & 1 ? W : H;
  if (how & 2 || aspect > 2.2f) *h = aspect > 0 ? (int)fminf(4096, *w * aspect + 1.5f) : 4096;
}
// a picture into a rectangle of the reading space, turned onto the screen
static void rd_draw(vita2d_texture *t, float rx, float ry, float rw, float rh, int alpha) {
  if (!t || rw < 1 || rh < 1) return;
  float tw = vita2d_texture_get_width(t), th = vita2d_texture_get_height(t);
  if (tw < 1 || th < 1) return;
  if (own_size(tw, th, rw, rh)) { rx = roundf(rx); ry = roundf(ry); rw = tw; rh = th; } // (each of its pixels one of the screen's)
  unsigned tint = RGBA(255, 255, 255, alpha);
  if (!rd_portrait()) { vita2d_draw_texture_tint_scale(t, rx, ry, rw / tw, rh / th, tint); return; }
  // (portrait: across the reading space is down the screen, down it is leftwards)
  float cx = W - (ry + rh / 2), cy = rx + rw / 2;
  vita2d_draw_texture_tint_scale_rotate(t, cx, cy, rw / tw, rh / th, 1.5707963f, tint);
}
// (its height over its width: its picture's, or what's known of it)
static float rd_shape(ComicSrc *s, int k) {
  vita2d_texture *t = s->tex(k);
  float a = t ? vita2d_texture_get_height(t) / fmaxf(1, vita2d_texture_get_width(t)) : s->aspect(k);
  return a < 0.2f || a > 30 ? 1.45f : a;
}
// a page's height in the strip, in whole pixels: its texture's, made as wide as the strip (so one page meets
// the next with no line between them); else worked out from its shape, not a stand-in's when it's known (a
// thumbnail's is some pixels off: the pages under it jumped as it came)
static float rd_len(ComicSrc *s, int k) {
  vita2d_texture *t = s->tex(k);
  float a = s->aspect(k);
  if (t) {
    float tw = fmaxf(1, vita2d_texture_get_width(t)), th = vita2d_texture_get_height(t);
    if (tw == rd_rw()) return th;
    if (a <= 0 || fabsf(th / tw - a) > 0.03f * a) a = th / tw;
  }
  if (a < 0.2f || a > 30) a = 1.45f;
  return roundf(rd_rw() * a);
}
// a page not here yet: its place, turned as the pages are, and why if it can't be had
static void rd_wait(ComicSrc *s, int k, float rx, float ry, float rw, float rh, int alpha) {
  float y0 = fmaxf(0, ry), y1 = fminf(rd_rh(), ry + rh), cx = rx + rw / 2, cy = (y0 + y1) / 2; // (the middle of what shows of it)
  if (y1 - y0 < 1) return;
  if (rd_portrait()) { float x = W - (ry + rh), y = rx, sx = W - cy; rrect(x, y, rh, rw, 12, RGBA(30, 26, 32, alpha)); cy = cx; cx = sx; }
  else rrect(rx, ry, rw, rh, 12, RGBA(30, 26, 32, alpha));
  const char *no = s->why(k);
  if (!no) { spinner((int)cx, (int)cy, 16); return; }
  text_center((int)cx, (int)cy - 4, with_alpha(ACC2, alpha), 15, no);
  if (s->again) text_center((int)cx, (int)cy + 20, with_alpha(DIM, alpha), 13, "Tried again in a moment");
}
// A page into its box: its picture, coming up over what there was of it until now (its small one, or its empty
// place with a ring turning in it)
static void rd_page(ComicSrc *s, int k, vita2d_texture *t, float x, float y, float w, float h) {
  const float here = on_off(key_of(33, k, 0), t != NULL);
  if (here < 1) { GROUP(0, 0, 1, 0, 0, 1 - here); rd_wait(s, k, x, y, w, h, 255); }
  if (!t) return;
  vita2d_texture *low = s->low ? s->low(k) : NULL;
  const float full = on_off(key_of(33, k, 1), t != low);
  GROUP(0, 0, 1, 0, 0, here);
  if (low && low != t && full < 1) { rd_draw(low, x, y, w, h, 255); rd_draw(t, x, y, w, h, (int)(255 * full)); }
  else rd_draw(t, x, y, w, h, 255);
}
static void rd_go(ComicSrc *s, int k) { s->go(k); s->cur = s->now(); }
// ----- two pages side by side (landscape, pages one at a time) -----
static int rd_two(int strip) { return bk.cspread && !rd_portrait() && bk.cmode == 0 && !strip; }
static int rd_spread_on(ComicSrc *s) { return rd_two(s->strip) && s->n > 1; }
static int rd_alone(ComicSrc *s, int k) { const float a = rd_shape(s, k); return a < 0.9f || a > 2.2f; } // (a page wider than tall, a scan of two; one so tall that it's scrolled down)
// (how many show from page k: two, or one for the cover (when alone), the last, or a wide page)
static int rd_pair(ComicSrc *s, int k) {
  if (!rd_spread_on(s) || k < 0 || k + 1 >= s->n || (bk.cspread == 2 && k == 0)) return 1;
  return rd_alone(s, k) || rd_alone(s, k + 1) ? 1 : 2;
}
// (the page to go to, dir: +1 the next, -1 the one before: below 0, or past the last, there's none)
static int rd_next(ComicSrc *s, int dir) { // (a spread at a time: on past both, or back by the one before's size)
  if (dir > 0) return s->cur + rd_pair(s, s->cur);
  const int k = s->cur - 2;
  return rd_spread_on(s) && k >= 0 && rd_pair(s, k) == 2 ? k : s->cur - 1;
}
// Where a page lies in the reading space when it's whole: by itself in the middle, as big as fits (a tall one: as wide
// as the screen); or j-th of two, each in its half, meeting at the middle (right to left: the first at the right)
static Rect rd_place(ComicSrc *s, int k, int j, int of) {
  const float RW = rd_rw(), RH = rd_rh(), a = rd_shape(s, k), w = of < 2 ? (a > 2.2f ? RW : fminf(RW, RH / a)) : fminf(RW / 2 - 2, RH / a);
  const float x = of < 2 ? (RW - w) / 2 : (j == 0) == (bk.cdir == 1) ? RW / 2 + 2 : RW / 2 - 2 - w;
  return (Rect){x, (RH - w * a) / 2, w, w * a};
}
// (how far from the middle the page, or the two, may be moved at this size, either way)
static void rd_room(ComicSrc *s, float zoom, float *mx, float *my) {
  const float RW = rd_rw(), RH = rd_rh();
  const int n = rd_pair(s, s->cur);
  *mx = *my = 0;
  for (int j = 0; j < n; j++) {
    const Rect p = rd_place(s, s->cur + j, j, n);
    *mx = fmaxf(*mx, fmaxf(RW / 2 - p.x, p.x + p.w - RW / 2) * zoom - RW / 2);
    *my = fmaxf(*my, p.h * zoom / 2 - RH / 2);
  }
}
static float rd_in(float v, float most) { return fminf(most, fmaxf(-most, v)); }
static void rd_zoom_to(ComicSrc *s, float z, float px, float py) {
  float mx, my;
  rd_room(s, z, &mx, &my);
  zoom_go(&rd.m, rd.zoom, rd.pan_x, rd.pan_y, z, rd_in(px, mx), rd_in(py, my));
  rd.top = 0;
}
// (in on a point of the screen, or out again; fit: as wide as the screen, from its top)
static void rd_zoom_at(ComicSrc *s, float x, float y, int fit) {
  const float RW = rd_rw(), RH = rd_rh();
  if (rd.zoom > 1.01f) { rd_zoom_to(s, 1, 0, rd.pan_y / rd.zoom); return; }
  if (!fit) { rd_zoom_to(s, 2.5f, (RW / 2 - x) * 1.5f, rd.pan_y * 2.5f + (RH / 2 - y) * 1.5f); return; }
  const int n = rd_pair(s, s->cur);
  Rect p = rd_place(s, s->cur, 0, n);
  if (n == 2) { const Rect q = rd_place(s, s->cur + 1, 1, 2); if (fabsf(x - q.x - q.w / 2) < fabsf(x - p.x - p.w / 2)) p = q; }
  const float z = fminf(4, RW / fmaxf(1, p.w));
  if (z > 1.01f) rd_zoom_to(s, z, (RW / 2 - p.x - p.w / 2) * z, 1e5f);
}
// To the next page (dir: +1) or the one before (-1). vel: how fast a finger sent it (0: a button did)
static void rd_turn(ComicSrc *s, int dir, float vel) {
  FullMove *m = &rd.m;
  const int was = s->cur, part = s->part ? s->part() : 0, por = rd_portrait(), way = bk.cdir == 1 ? -dir : dir; // (way: the side it comes in from: 1 the right)
  const int by_hand = m->go.x != 0, to = rd_next(s, dir);
  if (to < 0 || to >= s->n) page_keep(m, &(Place){0, 0, W, H, 0, 0}); // (past the end the source may go on to another chapter, and this one's pages go: how the screen was)
  rd_go(s, to);
  const int other = s->part && s->part() != part;
  if (s->cur == was && !other) { // (there's none that way: a nudge)
    m->scr = NULL;
    if (!by_hand && cfg.canim != 3) m->go.v = way * -11;
    sfx_bump();
    return;
  }
  if (!s->part) sfx(SFX_TICK); // (one with chapters has its own)
  rd.was.zoom = rd.zoom; rd.was.x = rd.pan_x; rd.was.y = rd.pan_y;
  rd.soft_at = 0;
  if (cfg.canim == 3) page_rest(m); // (none wanted)
  else if (other || cfg.canim == 0 || by_hand) page_turned(m, way, was, por, vel);
  else { page_rest(m); rd.soft_at = now_at(); rd.soft_from = was; rd.soft_dir = dir; }
  m->zooming = 0; m->vx = m->vy = 0;
  if (!other) m->scr = NULL;
  else { m->from = 0; rd.chrome = (Spring){0, 0}; rd.chrome_until = frame_no + 180; } // (it slides out as it was; the new one's name comes in)
  rd.zoom = 1; rd.pan_x = rd.pan_y = 0; rd.top = 1; rd.by = (Spring){0, 0}; rd.off = rd.vel = 0;
  rd.spent = in.touching ? in.down_frame : 0; rd.paging = 0;
}
// The input as the reader sees it: across, down, and the buttons (in portrait the D-pad's Down is their right)
typedef struct { float dx, dy, fx, fy, tx, ty, mx, my, stick, side; unsigned next, prev, down, up; int top_band; } RdIn;
static RdIn rd_input(void) {
  const int por = rd_portrait();
  RdIn i;
  i.dx = por ? in.drag_dy : in.drag_dx; i.dy = por ? -in.drag_dx : in.drag_dy;
  i.fx = por ? in.fvy : in.fvx; i.fy = por ? -in.fvx : in.fvy;
  i.tx = por ? in.tap_y : in.tap_x; i.ty = por ? W - in.tap_x : in.tap_y;
  i.mx = por ? in.ty - in.down_y : in.tx - in.down_x; i.my = por ? in.down_x - in.tx : in.ty - in.down_y;
  i.stick = por ? -in.lx : in.ly; i.side = por ? in.ly : in.lx;
  i.next = por ? SCE_CTRL_DOWN : SCE_CTRL_RIGHT; i.prev = por ? SCE_CTRL_UP : SCE_CTRL_LEFT;
  i.down = por ? SCE_CTRL_LEFT : SCE_CTRL_DOWN; i.up = por ? SCE_CTRL_RIGHT : SCE_CTRL_UP;
  if (bk.cdir == 1) { const unsigned x = i.next; i.next = i.prev; i.prev = x; }
  i.top_band = in.tap && in.tap_y < 56 && frame_no < rd.chrome_until; // (the controls' own taps)
  return i;
}
static void rd_chrome_flip(void) { rd.chrome_until = frame_no < rd.chrome_until ? frame_no : frame_no + 240; }

// ----- a continuous strip -----
static void rd_strip(ComicSrc *s, const RdIn *i) {
  const float RW = rd_rw(), RH = rd_rh();
  const int por = rd_portrait();
  // how far it may go from here, up (lo) and down (hi): only near its ends is there an end to it
  const float lenc = rd_len(s, s->cur), hi = s->cur == 0 ? 0 : 1e9f, lo = s->cur == s->n - 1 ? fminf(0, RH - lenc) : -1e9f;
  if (in.touching && in.down_frame != rd.spent) {
    if ((rd.off > hi && i->dy > 0) || (rd.off < lo && i->dy < 0)) rd.off += i->dy * 0.45f; else rd.off += i->dy;
    rd.vel = 0; rd.by = (Spring){0, 0};
  } else {
    if (in.flicked && fabsf(i->fy) > fabsf(i->fx)) rd.vel = i->fy;
    if (in.pressed & i->down) rd.by.x -= RH * 0.8f;
    if (in.pressed & i->up) rd.by.x += RH * 0.8f;
    if (in.pressed & SCE_CTRL_RTRIGGER) { // (to the next page's top; past the last, the source may have another chapter)
      if (s->cur < s->n - 1) rd.by.x = -(rd.off + lenc + RD_GAP); else rd_turn(s, 1, 0);
    }
    if (in.pressed & SCE_CTRL_LTRIGGER) { // (to this one's top, then the one before's)
      if (s->cur == 0 && rd.off > -RH * 0.2f) rd_turn(s, -1, 0);
      else rd.by.x = rd.off < -RH * 0.2f ? -rd.off : rd_len(s, s->cur - 1) + RD_GAP - rd.off;
    }
    const float goes = rd.by.x;
    rd.off += goes - spring(&rd.by, 0, 0.24f, 1, 0.3f);
    glide(&rd.push, -i->stick * 18, 0.3f, 0.05f);
    rd.off += rd.push * ft;
    if (rd.vel != 0) {
      const float past = rd.off > hi || rd.off < lo, k = past ? 0.7f : 0.96f, left = decay(k);
      rd.off += rd.vel * (1 - left) / (1 - k);
      rd.vel *= left;
      if (fabsf(rd.vel) < 0.25f) rd.vel = 0;
      live();
    }
    const float to = rd.off > hi ? hi : rd.off < lo ? lo : roundf(rd.off);
    if (rd.off > hi || rd.off < lo) { rd.by = (Spring){0, 0}; glide(&rd.off, to, 0.2f, 0.05f); }
    else if (rd.vel == 0 && rd.by.x == 0 && rd.push == 0 && rd.off != to) glide(&rd.off, to, 0.3f, 0.05f);
  }
  // the page shown follows: the next once this one's mostly gone up, the one before once it's low
  for (int g = 0; g < 4; g++) {
    const float len = rd_len(s, s->cur);
    const int was = s->cur;
    if (rd.off + len < RH * 0.35f && s->cur < s->n - 1) { rd_go(s, s->cur + 1); if (s->cur != was) rd.off += len + RD_GAP; else break; }
    else if (rd.off > RH * 0.65f && s->cur > 0) { rd_go(s, s->cur - 1); if (s->cur != was) rd.off -= rd_len(s, s->cur) + RD_GAP; else break; }
    else break;
  }
  // the pages: this one, those after it down the screen, those before it up; on whole pixels, all of them moved by the rest
  const float go = page_run(&rd.m, 0), at = roundf(rd.off), rest = rd.off - at; // (go: another chapter's, coming in from the side)
  GROUP(por ? -rest : go, por ? go : rest, 1, 0, 0, 1);
  float y = at;
  for (int k = s->cur; k < s->n && y < RH + 1; k++) {
    const float len = rd_len(s, k);
    vita2d_texture *t = s->tex(k);
    if (y + len > -1) { if (t) rd_page(s, k, t, 0, y, RW, len); else rd_page(s, k, NULL, 20, y, RW - 40, len); }
    y += len + RD_GAP;
  }
  y = at;
  for (int k = s->cur - 1; k >= 0 && y > -1; k--) {
    const float len = rd_len(s, k);
    y -= len + RD_GAP;
    vita2d_texture *t = s->tex(k);
    if (t) rd_page(s, k, t, 0, y, RW, len); else rd_page(s, k, NULL, 20, y, RW - 40, len);
  }
  if (in.tap && !i->top_band) rd_chrome_flip();
}

// ----- pages, one at a time (or two) -----
// The page k, or the two from it: `off` along from its place, zoom times its size and moved by px, py. shown: it's the
// one read (zoomed in, it's made again at that size once it has been it a moment: the page of the two that fills more of the screen)
static void rd_sheet(ComicSrc *s, int k, float off, float zoom, float px, float py, int shown_) {
  const float RW = rd_rw(), RH = rd_rh();
  const int por = rd_portrait(), n = rd_pair(s, k);
  if (k < 0 || k >= s->n || fabsf(off) >= RW + PAGE_GAP) return;
  const float ax = roundf(px), ay = roundf(py), rx = off + px - ax, ry = py - ay;
  GROUP(por ? -ry : rx, por ? rx : ry, 1, 0, 0, 1);
  Rect at[2]; int most = 0; float seen[2] = {0, 0};
  for (int j = 0; j < n; j++) {
    const Rect p = rd_place(s, k + j, j, n);
    at[j] = (Rect){RW / 2 + (p.x - RW / 2) * zoom + ax, RH / 2 + (p.y - RH / 2) * zoom + ay, p.w * zoom, p.h * zoom};
    seen[j] = fmaxf(0, fminf(RW, at[j].x + at[j].w) - fmaxf(0, at[j].x)) * fmaxf(0, fminf(RH, at[j].y + at[j].h) - fmaxf(0, at[j].y));
    if (seen[j] > seen[most] + 1) most = j;
  }
  for (int j = 0; j < n; j++) {
    if (seen[j] <= 0 && zoom > 1) continue;
    vita2d_texture *t = s->tex(k + j);
    if (t && shown_ && zoom > 1.01f && j == most) {
      const float tw = vita2d_texture_get_width(t);
      int w, h;
      if (fine_due(&vfine, k + j + 1, tw, at[j].w, at[j].h, s->own(k + j), &w, &h)) s->finer(k + j, w, h);
      vita2d_texture *f = fine_tex(&vfine, k + j + 1, tw, at[j].w);
      if (f) t = f;
    }
    rd_page(s, k + j, t, at[j].x, at[j].y, at[j].w, at[j].h);
  }
}
static void rd_pages(ComicSrc *s, const RdIn *i) {
  FullMove *m = &rd.m;
  const float RW = rd_rw(), RH = rd_rh(), vel = i->fx;
  const int por = rd_portrait(), fw = bk.cdir == 1 ? -1 : 1, held = in.touching && in.down_frame != rd.spent;
  int tall = rd_pair(s, s->cur) == 1 && rd_shape(s, s->cur) > 2.2f;
  float mx, my;
  rd_room(s, rd.zoom, &mx, &my);
  if (rd.top) rd.pan_y = tall ? my : 0;
  // --- the fingers: along to the next page, about when it's zoomed in or tall, two to zoom ---
  if (held && in.tcount >= 2) {
    const float x1 = por ? in.ty : in.tx, y1 = por ? W - in.tx : in.ty, x2 = por ? in.t2y : in.t2x, y2 = por ? W - in.t2x : in.t2y;
    const float d = fmaxf(20, hypotf(x2 - x1, y2 - y1)), cx = (x1 + x2) / 2 - RW / 2, cy = (y1 + y2) / 2 - RH / 2;
    if (rd.d0 == 0) { rd.d0 = d; rd.z0 = rd.zoom; rd.mx = cx; rd.my = cy; }
    float z = rd.z0 * d / rd.d0;
    if (z < 1) z = 1 - (1 - z) * 0.4f; else if (z > 4) z = 4 + (z - 4) * 0.25f;
    rd.pan_x = cx - (rd.mx - rd.pan_x) / rd.zoom * z; rd.pan_y = cy - (rd.my - rd.pan_y) / rd.zoom * z; // (what's under them stays there)
    rd.zoom = z; rd.mx = cx; rd.my = cy;
    rd.top = rd.paging = 0; rd.by = (Spring){0, 0};
    live();
  } else if (held) {
    rd.d0 = 0;
    if (in.down_frame != rd.caught) { rd.caught = in.down_frame; rd.paging = fabsf(m->go.x) > 3; } // (put on the pages as they go: held there)
    const int across = fabsf(i->mx) > fabsf(i->my);
    if (!rd.paging && (rd.zoom > 1.01f || (tall && !across))) {
      rd.pan_x += (rd.pan_x > mx && i->dx > 0) || (rd.pan_x < -mx && i->dx < 0) ? i->dx * 0.35f : i->dx;
      rd.pan_y += (rd.pan_y > my && i->dy > 0) || (rd.pan_y < -my && i->dy < 0) ? i->dy * 0.35f : i->dy;
      if (rd.zoom <= 1.01f) rd.pan_x = 0;
      if (i->dx != 0 || i->dy != 0) rd.top = 0;
      rd.by = (Spring){0, 0};
    } else if ((rd.paging || across) && !in.multi && i->dx != 0) {
      const float to = m->go.x + i->dx;
      const int k = rd_next(s, (to > 0 ? -1 : 1) * fw);
      m->go = (Spring){m->go.x + i->dx * (k >= 0 && k < s->n ? 1 : 0.35f), 0};
      rd.paging = 1;
      live();
    }
  } else {
    rd.d0 = 0;
    if (rd.paging) {
      rd.paging = 0;
      const int way = page_let_go(m, vel);
      if (way) rd_turn(s, way * fw, vel); else m->go.v = vel;
    } else if (in.flicked && !in.multi && (rd.zoom > 1.01f || tall)) { m->vx = rd.zoom > 1.01f ? i->fx : 0; m->vy = i->fy; }
    if (!m->zooming && (rd.zoom < 1 || rd.zoom > 4)) rd_zoom_to(s, rd.zoom < 1 ? 1 : 4, rd.pan_x, rd.pan_y);
    else if (!m->zooming && rd.zoom < 1.01f) rd.zoom = 1;
  }
  // --- taps, as chosen ---
  if (in.dbl && !i->top_band && cfg.cdbl != 1) rd_zoom_at(s, i->tx, i->ty, cfg.cdbl == 2);
  else if (in.tap && !i->top_band) {
    if (rd.zoom > 1.01f) rd_chrome_flip();
    else if (cfg.ctap == 0 && i->tx < RW / 3) rd_turn(s, -fw, 0);
    else if (cfg.ctap == 0 && i->tx > RW * 2 / 3) rd_turn(s, fw, 0);
    else if (cfg.ctap == 1 && i->tx < RW / 5) rd_turn(s, -1, 0); // (anywhere: the next; the very edge, back)
    else if (cfg.ctap == 1) rd_turn(s, 1, 0);
    else rd_chrome_flip();
  }
  // --- the buttons ---
  if (in.pressed & (i->next | SCE_CTRL_RTRIGGER)) rd_turn(s, 1, 0);
  if (in.pressed & (i->prev | SCE_CTRL_LTRIGGER)) rd_turn(s, -1, 0);
  if (in.pressed & SCE_CTRL_CROSS) { // (two pages: the one that's read first, not the fold between them)
    const Rect p = rd_place(s, s->cur, 0, rd_pair(s, s->cur));
    rd_zoom_at(s, p.x + p.w / 2, RH / 2, cfg.cdbl == 2);
  }
  tall = rd_pair(s, s->cur) == 1 && rd_shape(s, s->cur) > 2.2f;
  if (rd.zoom > 1.01f && !m->zooming) { rd.pan_x -= i->side * 12 * ft; rd.pan_y -= i->stick * 12 * ft; }
  else if (tall && rd.zoom < 1.01f) { // (a tall page: the stick and ↑↓ go down it)
    if (in.pressed & i->down) rd.by.x -= RH * 0.7f;
    if (in.pressed & i->up) rd.by.x += RH * 0.7f;
    glide(&rd.push, -i->stick * 16, 0.3f, 0.05f);
    if (rd.push != 0 || rd.by.x != 0) rd.top = 0;
    const float goes = rd.by.x;
    rd.pan_y += goes - spring(&rd.by, 0, 0.24f, 1, 0.3f) + rd.push * ft;
  }
  // --- on by itself: a zoom, a page flung, one come past its edge ---
  zoom_run(m, &rd.zoom, &rd.pan_x, &rd.pan_y, held);
  if (!held && !m->zooming) {
    rd_room(s, rd.zoom, &mx, &my);
    if (rd.top) rd.pan_y = tall ? my : 0;
    const float tx = fabsf(rd.pan_x) > mx ? rd_in(rd.pan_x, mx) : m->vx == 0 && i->side == 0 ? roundf(rd.pan_x) : rd.pan_x;
    const float ty = fabsf(rd.pan_y) > my ? rd_in(rd.pan_y, my) : m->vy == 0 && i->stick == 0 && rd.by.x == 0 && rd.push == 0 ? roundf(rd.pan_y) : rd.pan_y;
    if (fabsf(rd.pan_x) > mx) m->vx = 0;
    if (fabsf(rd.pan_y) > my) { m->vy = 0; rd.by = (Spring){0, 0}; }
    if (rd.pan_x != tx) glide(&rd.pan_x, tx, 0.3f, 0.05f);
    if (rd.pan_y != ty) glide(&rd.pan_y, ty, 0.3f, 0.05f);
  }
  // --- the pages: this one, and the one beside it as they go by ---
  const float go = page_run(m, rd.paging && in.touching), span = page_span(por);
  const float u = run(rd.soft_at, 15), e = cv_out3(u);
  if (u >= 1) rd.soft_at = 0;
  if (rd.soft_at && rd.soft_from < s->n) { // (a turn that fades: the page before stays under this one as it comes up)
    const int same = fabsf(rd_shape(s, rd.soft_from) - rd_shape(s, s->cur)) < 0.02f && rd_pair(s, rd.soft_from) == rd_pair(s, s->cur);
    const float grown = cfg.canim == 2 ? 1 + 0.05f * rd.soft_dir * e : 1;
    GROUP(0, 0, grown, W / 2, H / 2, same && cfg.canim == 1 ? 1 : 1 - e);
    rd_sheet(s, rd.soft_from, 0, rd.was.zoom, rd.was.x, rd.was.y, 0);
  }
  if (go != 0 && !m->scr) {
    const int back = go > 0 ? -1 : 1;
    if (m->from > 0 && (go > 0) == (m->dir > 0)) rd_sheet(s, m->from - 1, go + back * span, rd.was.zoom, rd.was.x, rd.was.y, 0);
    else rd_sheet(s, rd_next(s, back * fw), go + back * span, 1, 0, 0, 0);
  }
  GROUP(0, 0, rd.soft_at && cfg.canim == 2 ? 1 - 0.1f * rd.soft_dir * (1 - e) : 1, W / 2, H / 2, rd.soft_at ? e : 1);
  rd_sheet(s, s->cur, go, rd.zoom, rd.pan_x, rd.pan_y, 1);
}
// ---- the first comic: a glass window asking the three things that matter most, once ----
// How to hold the Vita (landscape, or on its side for a tall page), pages one at a time or a strip
// scrolled, and which way the pages go (manga: right to left). Changed later in the reading options.
static int ci_on, ci_row; // (it's up; the row chosen, 3: its button)
static Slide ci_knob[3]; static Spring ci_turn;
static void glass_panel(float x, float y, float w, float h, float r, int a) {
  const unsigned WHITE = RGBA(255, 255, 255, 255), BLACK = RGBA(0, 0, 0, 255);
  glow_box(x, y + 12, w, h, r, 26, with_alpha(BLACK, a * 110 / 255));
  rrect_round(x - 1, y - 1, w + 2, h + 2, r + 1, with_alpha(WHITE, a * 70 / 255));                          // (the rim)
  rrect_round(x, y, w, h, r, with_alpha(mix_col(SURF2, BG, 0.15f), a * 200 / 255));                          // (the body: the page faintly through)
  rrect_round(x, y, w, h, r, with_alpha(mix_col(ACC, RGBA(160, 180, 220, 255), 0.6f), a * 18 / 255));        // (a cool tint)
  sheen(x, y, w, h, r, 0, 0.42f, a * 32 / 255);                                                              // (light from above)
  grad(x + r, y, w / 2 - r, 1, WHITE, 0, a * 130 / 255, 1); grad(x + w / 2, y, w / 2 - r, 1, WHITE, a * 130 / 255, 0, 1); // (the top edge's highlight)
  vita2d_draw_rectangle(x + r, y + h - 2, w - 2 * r, 1, with_alpha(WHITE, a * 22 / 255));                     // (light caught at the foot)
}
// a choice of two: a glass track, the chosen side a lit capsule stretching over to it
static int ci_switch(int row, float x, float y, float w, const char *a, const char *b, int *val, int focus) {
  const float h = 38, half = w / 2;
  rrect_round(x, y, w, h, h / 2, RGBA(0, 0, 0, 90));
  shade_box(roundf(x), roundf(y), w, h, h / 2, 0, h * 0.6f, RGBA(0, 0, 0, 70), 0); // (pressed in: shade at its top)
  Slide *k = &ci_knob[row];
  const float x0 = x + 3, on_ = (slide_to(k, x0 + *val * (half - 3), half - 3), cv_01((k->l.x + k->r.x - 2 * x0 - half + 3) / 2 / (half - 3)));
  const float kx = k->l.x, kw = fmaxf(h, k->r.x - k->l.x), lit = on_off(key_of(34, 0, row), focus);
  SOFT(kx != floorf(kx));
  rrect_round(kx, y + 3, kw, h - 6, (h - 6) / 2, with_alpha(ACC, (int)(215 + 40 * lit)));
  sheen(kx, y + 3, kw, h - 6, (h - 6) / 2, 0, 0.6f, 70);
  for (int j = 0; j < 2; j++) text_center((int)(x + half * j + half / 2), (int)y + 25, mix_col(TEXT, RGBA(20, 12, 16, 255), j ? on_ : 1 - on_), 15, j ? b : a);
  if (focus) focus_ring(x - 2, y - 2, w + 4, h + 4);
  if (hit((int)x, (int)y - 4, (int)w, (int)h + 8)) { int nv = in.tap_x >= x + half; if (nv != *val) { *val = nv; sfx_toggle(nv); } ci_row = row; return 1; }
  return 0;
}
static void comic_intro(void) {
  if (!ci_on) { ci_on = 1; ci_row = 0; ci_turn = (Spring){cfg.corient ? 1 : 0, 0}; memset(ci_knob, 0, sizeof ci_knob); }
  const float w = 560, h = 372, x = (W - w) / 2, y = (H - h) / 2;
  WINDOW(118, GO_BACK, x, y, w, h);
  popup_alone(150, win_up);
  glass_panel(x, y, w, h, 30, 255);
  // its icon: a little Vita, turning as it's to be held
  const float ix = x + 46, iy = y + 46, ang = spring(&ci_turn, cfg.corient ? 1 : 0, 0.22f, 0.5f, 0.002f) * 1.5708f;
  for (int k = 0; k < 2; k++) {
    float ca = cosf(ang), sa = sinf(ang), hw = k ? 15 : 22, hh2 = k ? 9 : 13;
    float pts[4][2] = {{-hw, -hh2}, {hw, -hh2}, {hw, hh2}, {-hw, hh2}};
    for (int q = 0; q < 4; q++) { float px2 = pts[q][0], py2 = pts[q][1]; pts[q][0] = ix + px2 * ca - py2 * sa; pts[q][1] = iy + px2 * sa + py2 * ca; }
    for (int q = 0; q < 4; q++) { const float *p = pts[q], *t = pts[(q + 1) % 4]; line(p[0], p[1], t[0], t[1], k ? 1.0f : 1.6f, k ? TEXT : ACC); }
  }
  text(x + 86, y + 44, TEXT, 22, "Before you read");
  text(x + 86, y + 66, DIM, 13, "Three things, set once. They're in the reading options too.");
  static const char *lab[3] = {"Hold the Vita", "Read", "Pages go"};
  int *vals[3] = {&cfg.corient, &cfg.cmode, &cfg.cdir};
  static const char *opt[3][2] = {{"Landscape", "Portrait"}, {"Page by page", "As a strip"}, {"Left \u2192 right", "Right \u2190 left"}};
  for (int r = 0; r < 3; r++) {
    const float ry = y + 100 + r * 66, e = win_item(r);
    GROUP(0, 16 * (1 - e), 1, 0, 0, e);
    text(x + 34, ry + 25, mix_col(DIM, TEXT, on_off(key_of(34, 1, r), r == ci_row)), 16, lab[r]);
    int v = *vals[r] ? 1 : 0;
    if (ci_switch(r, x + w - 34 - 300, ry, 300, opt[r][0], opt[r][1], &v, r == ci_row)) *vals[r] = v;
  }
  // the button: a lit capsule
  const float bw = 220, bh = 46, bx = x + (w - bw) / 2, by = y + h - bh - 26, e = win_item(3), lit = on_off(key_of(34, 2, 0), ci_row == 3);
  {
    GROUP(0, 16 * (1 - e), sink(key_of(34, 3, 0), in.touching && in.tx >= bx && in.tx < bx + bw && in.ty >= by && in.ty < by + bh), bx + bw / 2, by + bh / 2, e);
    if (lit > 0) { const float p = (0.5f + 0.5f * wave(0.12f, 0)) * 3; rrect_round(bx - 4 - p, by - 4 - p, bw + 8 + 2 * p, bh + 8 + 2 * p, bh / 2 + 4, with_alpha(ACC, (int)(60 * lit))); }
    rrect_round(bx, by + 3, bw, bh, bh / 2, RGBA(0, 0, 0, 90));
    rrect_round(bx, by, bw, bh, bh / 2, ACC);
    sheen(bx, by, bw, bh, bh / 2, 0, 0.6f, 90);
    text_center((int)(bx + bw / 2), (int)by + 30, RGBA(20, 12, 16, 255), 17, "Start reading");
  }
  win_done(30);
  // the buttons: ↑↓ between the rows and the button, ←→ (or ✕) change, ✕ on the button starts
  if (in.pressed & SCE_CTRL_DOWN) { if (ci_row < 3) { ci_row++; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_UP) { if (ci_row > 0) { ci_row--; sfx(SFX_TICK); } else sfx_bump(); }
  if (ci_row < 3 && (in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_CROSS))) {
    int nv = (in.pressed & SCE_CTRL_LEFT) ? 0 : (in.pressed & SCE_CTRL_RIGHT) ? 1 : !*vals[ci_row];
    if (nv != (*vals[ci_row] ? 1 : 0)) { *vals[ci_row] = nv; sfx_toggle(nv); }
  }
  const int go = (ci_row == 3 && (in.pressed & SCE_CTRL_CROSS)) || hit((int)bx, (int)by, (int)bw, (int)bh) || (in.pressed & (SCE_CTRL_START | SCE_CTRL_CIRCLE));
  if (go) { sfx(SFX_DONE); cfg.cintro = 1; cfg_save(); ci_on = 0; }
  in.pressed = 0; in.tap = 0; in.touching = 0; in.flicked = 0;
}
static int comic_reader(ComicSrc *s) {
  static unsigned seen;
  const int came = fresh(&seen), other = !rd.open || strncmp(bk_title, s->title ? s->title : "", sizeof bk_title - 1);
  if (came || other) { // (opened, or gone on into another book: that one from its first page's top, and with a setup of its own)
    const float off = other ? 0 : rd.off;
    if (came) { memset(&rd, 0, sizeof rd); rd.off = off; rd.zoom = 1; rd.top = 1; }
    if (other) { fine_drop(&vfine); bk_open(s->title); }
    rd.open = 1; rd.chrome_until = frame_no + 180;
  }
  if (!bk_own) { bk.cmode = cfg.cmode; bk.cdir = cfg.cdir; bk.cspread = cfg.cspread; } // (no setup of its own: the settings', as they change)
  if (!cfg.cintro && !s->busy) { comic_intro(); rd.chrome_until = frame_no + 180; return 0; }
  if (ro_open) { draw_reading_options(); return 0; }
  const int por = rd_portrait(), rtl = bk.cdir == 1, strip = bk.cmode == 1 || s->strip;
  const RdIn i = rd_input();
  rd.m.turn = (Spring){por, 0};
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, 255));
  if (strip) rd_strip(s, &i); else rd_pages(s, &i);
  // the rear touchpad: a swipe along it turns the page (or scrolls the strip)
  if (cfg.cback == 0) {
    if (!in.back_on) rd.back_sw = rd.back_done = 0;
    else if (!rd.back_done) rd.back_sw += por ? in.bdy : in.bdx;
    if (fabsf(rd.back_sw) > 150) {
      const int dir = rd.back_sw < 0 ? 1 : -1;
      rd.back_sw = 0; rd.back_done = !strip; // (one swipe, one page; a strip goes on for as long as the finger does)
      if (strip) rd.by.x -= dir * rd_rh() * 0.7f; else rd_turn(s, rtl ? -dir : dir, 0);
    }
  }
  // (dimmer and warmer, for reading at night: a dark veil and an amber one over the pages)
  if (cfg.rdim > 0) vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, cfg.rdim * 10 * 255 / 100));
  if (cfg.rwarm > 0) vita2d_draw_rectangle(0, 0, W, H, RGBA(255, 140, 40, cfg.rwarm * 16));
  if (rd.m.scr) page_screen(&rd.m); // (the chapter before's last page, going: as the screen was, its veils in it)
  // the controls, in from the top for a while after a tap (not turned: read in either hold); without them, just the page, faint, at the foot
  const int show = frame_no < rd.chrome_until;
  const float u = cv_01(spring(&rd.chrome, show, show ? 0.34f : 0.25f, 1, 0.003f)), k = s->cur + 1.0f;
  char pn[64];
  if (rd_pair(s, s->cur) == 2 && !strip) snprintf(pn, sizeof pn, "%d-%d / %d", s->cur + 1, s->cur + 2, s->n); else snprintf(pn, sizeof pn, "%d / %d", s->cur + 1, s->n);
  if (u > 0) {
    GROUP(0, -40 * (1 - u), 1, 0, 0, u);
    grad(0, 0, W, 76, RGBA(0, 0, 0, 255), 170, 0, 0); // (dark enough for its words over a white page)
    {
      GROUP(0, 0, sink(key_of(35, 0, 0), in.touching && in.tx < 64 && in.ty < 56), 34, 30, 1);
      rrect(12, 10, 44, 40, 20, RGBA(0, 0, 0, 120));
      icon("back", 34, 30, TEXT);
    }
    text_fit(70, 36, TEXT, 16, s->title ? s->title : "", W - 360 - s->room);
    roll_text(key_of(35, 1, 0), W - 170 - s->room, 36, DIM, 15, pn, 0.5f);
    {
      GROUP(0, 0, sink(key_of(35, 2, 0), in.touching && in.tx > W - 116 && in.ty < 56), W - 62, 30, 1);
      rrect(W - 112, 10, 100, 40, 20, RGBA(0, 0, 0, 120));
      icon("sliders", W - 92, 30, ACC);
      text(W - 76, 36, TEXT, 14, "Options");
    }
  }
  if (u > 0) { // (how far through it is, along the foot)
    const float w = W * cv_01(follow(key_of(35, 3, 0), s->n > 1 ? k / s->n : 1));
    GROUP(0, 4 * (1 - u), 1, 0, 0, u);
    vita2d_draw_rectangle(0, H - 4, W, 4, RGBA(0, 0, 0, 120));
    vita2d_draw_rectangle(rtl && !strip ? W - w : 0, H - 3, w, 3, ACC);
  }
  if (u < 1) {
    GROUP(0, 12 * u, 1, 0, 0, 1 - u);
    const float pw = follow(key_of(35, 4, 0), text_w(13, pn) + 20);
    SOFT(pw != floorf(pw));
    rrect(W / 2 - pw / 2, H - 28, pw, 22, 11, RGBA(0, 0, 0, 140));
    roll_text(key_of(35, 5, 0), W / 2, H - 12, DIM, 13, pn, 0.5f);
  }
  if (show) {
    if (hit(8, 4, 56, 52)) { sfx(SFX_BACK); s->close(); return 1; }
    if (hit(W - 116, 4, 108, 52)) { sfx(SFX_OPEN); ro_open = 1; ro_in_book = 1; in.tap = 0; }
  }
  if (in.pressed & SCE_CTRL_TRIANGLE) { sfx(SFX_OPEN); ro_open = 1; ro_in_book = 1; ro_sel = 0; }
  if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_BACK); s->close(); return 1; }
  return 0;
}
// ===== the Library's books =====
// Their pages are the Library's list (a book open); the full-size pictures come one at a time from
// the thumbnail thread (ask_big), four kept: the page shown, the next two and the one before it (in a strip
// it still shows its foot), or the next spread's. The one wanted least makes way for a new one.
#define LC_KEPT 4
static const int LC_AT[2][LC_KEPT] = {{0, 1, -1, 2}, {0, 1, 2, 3}}; // (the pages wanted, from the one shown, the soonest first; [1]: two side by side)
static struct { int item; vita2d_texture *t; } lc_cache[LC_KEPT];
static int lc_asked = -1;
static int lc_bad[4], lc_nbad; // (the last pages whose file couldn't be read, from 1: their thumbnail stays, and the others are asked for)
static int lc_cant(int item) { for (int k = 0; k < 4; k++) if (lc_bad[k] == item + 1) return 1; return 0; }
static unsigned lc_asked_gen, lc_asked_at;
static vita2d_texture *lc_find(int item) {
  vita2d_texture *t = NULL;
  for (int k = 0; k < LC_KEPT; k++) if (lc_cache[k].item == item && lc_cache[k].t) t = lc_cache[k].t;
  return t;
}
static int lc_coming(int item) { return lc_find(item) || lc_asked == item; } // (here, or on its way: not asked for again as it's turned to)
static int lc_rank(int item) { // (how soon it's wanted: 0 the page shown; 9 not at all)
  for (int j = 0; j < LC_KEPT; j++) { int k = vk + LC_AT[rd_two(0)][j]; if (k >= 0 && k < nshown && shown[k] == item) return j; }
  return 9;
}
static void lc_take(void) {
  // (a full picture come for the viewer: kept here)
  if (big_tex && big_item >= 0) {
    int k = 0, most = -1;
    for (int j = 0; j < LC_KEPT; j++) {
      int d = lc_cache[j].item == big_item ? 11 : !lc_cache[j].t ? 10 : lc_rank(lc_cache[j].item); // (its own place, or an empty one)
      if (d > most) { most = d; k = j; }
    }
    if (lc_cache[k].t && lc_cache[k].t != big_tex) release_tex(lc_cache[k].t);
    lc_cache[k].item = big_item; lc_cache[k].t = big_tex;
    big_tex = NULL; // (the reader's now: not let go when the next comes)
    if (lc_asked == big_item) lc_asked = -1;
  }
  if (lc_asked >= 0 && big_failed && lc_asked_gen == (unsigned)big_gen) { lc_bad[lc_nbad++ & 3] = lc_asked + 1; lc_asked = -1; }
  else if (lc_asked >= 0 && frame_no - lc_asked_at > 1200) lc_asked = -1; // (lost)
}
static void lc_forget(void) {
  for (int k = 0; k < LC_KEPT; k++) { if (lc_cache[k].t) release_tex(lc_cache[k].t); lc_cache[k].t = NULL; lc_cache[k].item = -1; }
  lc_asked = -1;
  memset(lc_bad, 0, sizeof lc_bad);
}
static vita2d_texture *lc_tex(int k) {
  if (k < 0 || k >= nshown) return NULL;
  vita2d_texture *t = lc_find(shown[k]);
  if (t) { scr_stamp(t); return t; } // (drawn: its buffer not written over meanwhile)
  return thumb_of(shown[k]);
}
static float lc_aspect(int k) {
  if (k < 0 || k >= nshown) return 0;
  const LvItem *it = &vault.items[shown[k]];
  return it->width > 0 && it->height > 0 ? (float)it->height / it->width : 0;
}
static void lc_go(int k) {
  if (k < 0 || k >= nshown || k == vk) return;
  int asks = !lc_coming(shown[k]);
  show_item(k); // (counted as looked at, as any page; it asks for its picture)
  if (asks) { lc_asked = shown[k]; lc_asked_gen = big_gen; lc_asked_at = frame_no; }
}
static void lc_close(void) { lc_forget(); fine_drop(&vfine); close_viewer(); }
static int lc_now(void) { return vk; }
static vita2d_texture *lc_low(int k) { return k >= 0 && k < nshown ? thumb_of(shown[k]) : NULL; }
static int lc_own(int k) { return k >= 0 && k < nshown ? vault.items[shown[k]].width : 0; }
static const char *lc_why(int k) { return k >= 0 && k < nshown && lc_cant(shown[k]) ? "This page can't be read" : NULL; }
static void lc_finer(int k, int w, int h) {
  if (k < 0 || k >= nshown || !lc_find(shown[k]) || lc_asked >= 0) { vfine.w = 0; return; } // (the pages on their way first)
  make_room((size_t)w * h * 4);
  ask_fine(&vfine, shown[k], w, h);
}
static int lib_reading_comic(void) { return !slideshow && vk >= 0 && vk < nshown && is_comic(shown[vk]); }
static void draw_lib_comic(void) {
  // (back after being away: what's kept may have been drawn over in the shared buffers since)
  static unsigned last_drawn;
  static int how; // (and read another way since: every page at another size)
  if (drawn_no - last_drawn > 1 || how != rd_how(0)) lc_forget();
  last_drawn = drawn_no; how = rd_how(0);
  lc_take();
  // the pictures wanted, one at a time
  if (lc_asked < 0 && !fine_busy(&vfine)) {
    for (int j = 0; j < LC_KEPT; j++) {
      int k = vk + LC_AT[rd_two(0)][j];
      if (k < 0 || k >= nshown || lc_find(shown[k]) || lc_cant(shown[k])) continue;
      ask_big(shown[k]); lc_asked = shown[k]; lc_asked_gen = big_gen; lc_asked_at = frame_no;
      break;
    }
  }
  // (and the thumbnails of those around, to show meanwhile)
  int want[6], nw = 0;
  for (int d = -1; d <= 3 && nw < 6; d++) { int k = vk + d; if (k >= 0 && k < nshown && !thumb_of(shown[k]) && tstate[shown[k]] != 3) want[nw++] = shown[k]; }
  if (nw) ask_thumbs(want, nw);
  static ComicSrc src;
  src.n = nshown; src.cur = vk; src.tex = lc_tex; src.low = lc_low; src.aspect = lc_aspect; src.go = lc_go; src.now = lc_now; src.close = lc_close; src.finer = lc_finer; src.own = lc_own; src.why = lc_why;
  src.title = lf.coll[0] ? lf.coll : vault.items[shown[vk]].collection;
  comic_reader(&src);
}
