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
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, 160));
  const int w = 560, rh = 46, x = (W - w) / 2, y = 4, h = RO_N * rh + 66;
  rrect(x, y, w, h, 22, SURF);
  icon("book", x + 30, y + 30, ACC);
  text(x + 50, y + 37, TEXT, 20, "Reading comics");
  text(x + w - 24 - text_w(13, "←→ change  ·  ○ done"), y + 36, FAINT, 13, "←→ change  ·  ○ done");
  int d = 0;
  for (int k = 0; k < RO_N; k++) {
    int ry = y + 56 + k * rh, on = k == ro_sel;
    if (on) rrect(x + 10, ry, w - 20, rh - 6, 14, SURF2);
    int cy = ry + (rh - 6) / 2;
    rrect(x + 22, cy - 16, 32, 32, 10, with_alpha(ACC, on ? 255 : 45));
    icon(RO_ICON[k], x + 38, cy, on ? RGBA(20, 12, 16, 255) : ACC);
    text(x + 68, cy + 6, TEXT, 17, RO_NAME[k]);
    if (ro_book_key(k)) text(x + 76 + text_w(17, RO_NAME[k]), cy + 6, FAINT, 13, "this book");
    const char *v = ro_text(k);
    int vw = text_w(16, v);
    text(x + w - 54 - vw, cy + 6, ACC, 16, v);
    text(x + w - 40, cy + 7, on ? ACC : FAINT, 20, "›");
    if (on) focus_ring(x + 10, ry, w - 20, rh - 6);
    if (hit(x, ry, w, rh)) { ro_sel = k; d = in.tap_x < x + w / 2 ? -1 : 1; }
  }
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
  const void *who;               // (the source it was showing: its state starts afresh for another)
  float zoom, pan_x, pan_y;      // (pages: zoomed in, and where)
  float swipe;                   // (pages: a page being dragged along)
  float off, vel;                // (strip: where the page shown starts down the screen, and its fling)
  int anim_dir, anim_from;       // (pages: the turn being animated, and the page before)
  unsigned anim_at, chrome_until;
  float back_sw;                 // (the rear touchpad's swipe so far)
  float fitw;                    // (pages: the zoom at which the page shown fills the width)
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
static void rd_go(ComicSrc *s, int k) { s->go(k); s->cur = s->now(); }
// ----- two pages side by side (landscape, pages one at a time, not zoomed) -----
static int rd_two(int strip) { return bk.cspread && !rd_portrait() && bk.cmode == 0 && !strip; }
static int rd_spread_on(ComicSrc *s) { return rd_two(s->strip) && rd.zoom < 1.01f && s->n > 1; }
static int rd_wide(ComicSrc *s, int k) { // (a page wider than tall, a scan of two: shown alone)
  vita2d_texture *t = s->tex(k);
  float a = t ? vita2d_texture_get_height(t) / fmaxf(1, vita2d_texture_get_width(t)) : s->aspect(k);
  return a > 0 && a < 0.9f;
}
// (how many show from page k: two, or one for the cover (when alone), the last, or a wide page)
static int rd_pair(ComicSrc *s, int k) {
  if (k < 0 || k + 1 >= s->n || (bk.cspread == 2 && k == 0)) return 1;
  return rd_wide(s, k) || rd_wide(s, k + 1) ? 1 : 2;
}
static void rd_turn(ComicSrc *s, int dir) { // (dir: +1 the next page, -1 the one before)
  int k = s->cur + dir, was = s->cur;
  if (rd_spread_on(s)) { // (a spread at a time: on past both, or back by the one before's size)
    if (dir > 0) k = s->cur + rd_pair(s, s->cur);
    else { k = s->cur - 2; if (k < 0 || rd_pair(s, k) < 2) k = s->cur - 1; if (k < 0) k = -1; }
  }
  rd_go(s, k); // (past the ends, the source may go on to another chapter)
  if (s->cur == was) return;
  rd.anim_from = was; rd.anim_dir = dir; rd.anim_at = frame_no;
  rd.zoom = 1; rd.pan_x = rd.pan_y = 0; rd.swipe = 0;
  sfx(SFX_TICK);
}
// What the reader's own input does, in reading terms. Returns 1 when the reader was closed.
// ---- the first comic: a glass window asking the three things that matter most, once ----
// How to hold the Vita (landscape, or on its side for a tall page), pages one at a time or a strip
// scrolled, and which way the pages go (manga: right to left). Changed later in the reading options.
static unsigned ci_at; static int ci_row, ci_closing; static unsigned ci_close_at;
static float ci_knob[3] = {-1, -1, -1};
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
// a choice of two: a glass track, the chosen side a lit capsule sliding to it
static int ci_switch(int row, float x, float y, float w, const char *a, const char *b, int *val, int focus, int alpha) {
  float h = 38, half = w / 2;
  if (ci_knob[row] < 0) ci_knob[row] = (float)*val;
  ci_knob[row] += (*val - ci_knob[row]) * ease(0.28f);
  rrect_round(x, y, w, h, h / 2, with_alpha(RGBA(0, 0, 0, 255), alpha * 90 / 255));
  shade_box(roundf(x), roundf(y), w, h, h / 2, 0, h * 0.6f, RGBA(0, 0, 0, alpha * 70 / 255), 0); // (pressed in: shade at its top)
  float kx = x + 3 + ci_knob[row] * (half - 3);
  rrect_round(kx, y + 3, half - 3, h - 6, (h - 6) / 2, with_alpha(ACC, alpha * (focus ? 255 : 215) / 255));
  sheen(kx, y + 3, half - 3, h - 6, (h - 6) / 2, 0, 0.6f, alpha * 70 / 255);
  for (int k = 0; k < 2; k++) {
    float on = k ? ci_knob[row] : 1 - ci_knob[row];
    unsigned c = mix_col(with_alpha(TEXT, alpha), RGBA(20, 12, 16, alpha), on);
    text_center((int)(x + half * k + half / 2), (int)y + 25, c, 15, k ? b : a);
  }
  if (focus) focus_ring(x - 2, y - 2, w + 4, h + 4);
  if (hit((int)x, (int)y - 4, (int)w, (int)h + 8)) { int nv = in.tap_x >= x + half; if (nv != *val) { *val = nv; sfx_toggle(nv); } ci_row = row; return 1; }
  return 0;
}
static int comic_intro(ComicSrc *s) {
  if (!ci_at) { ci_at = frame_no ? frame_no : 1; ci_row = 0; ci_closing = 0; for (int k = 0; k < 3; k++) ci_knob[k] = -1; }
  float in_t = fminf(1, (frame_no - ci_at) / 18.0f), e = 1 - (1 - in_t) * (1 - in_t) * (1 - in_t);
  float out_t = ci_closing ? fminf(1, (frame_no - ci_close_at) / 12.0f) : 0;
  float vis = e * (1 - out_t);
  // behind: the first page, dimmed and darkened, as frosted
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, 255));
  vita2d_texture *pg = s->n > 0 ? s->tex(s->cur) : NULL;
  if (pg) draw_cover(pg, 0, 0, W, H, RGBA(255, 255, 255, (int)(110 * (1 - out_t) + 255 * out_t)));
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(150 * vis)));
  int a = (int)(255 * vis);
  float pw = 560, ph = 372, px = (W - pw) / 2, py = (H - ph) / 2 + (1 - e) * 40 + out_t * 30;
  float sc = 0.92f + 0.08f * e;
  float cw = pw * sc, chh = ph * sc, cx = px + (pw - cw) / 2, cy = py + (ph - chh) / 2;
  glass_panel(cx, cy, cw, chh, 30, a);
  // its icon: a little Vita, turning as orientation is chosen
  float ix = cx + 46, iy = cy + 46, ang = (ci_knob[0] < 0 ? cfg.corient : ci_knob[0]) * 1.5708f;
  for (int k = 0; k < 2; k++) {
    float ca = cosf(ang), sa = sinf(ang), hw = k ? 15 : 22, hh2 = k ? 9 : 13;
    float pts[4][2] = {{-hw, -hh2}, {hw, -hh2}, {hw, hh2}, {-hw, hh2}};
    for (int q = 0; q < 4; q++) { float px2 = pts[q][0], py2 = pts[q][1]; pts[q][0] = ix + px2 * ca - py2 * sa; pts[q][1] = iy + px2 * sa + py2 * ca; }
    for (int q = 0; q < 4; q++) { const float *p = pts[q], *t = pts[(q + 1) % 4]; line(p[0], p[1], t[0], t[1], k ? 1.0f : 1.6f, with_alpha(k ? TEXT : ACC, a)); }
  }
  text(cx + 86, cy + 44, with_alpha(TEXT, a), 22, "Before you read");
  text(cx + 86, cy + 66, with_alpha(DIM, a), 13, "Three things, set once. They're in the reading options too.");
  static const char *lab[3] = {"Hold the Vita", "Read", "Pages go"};
  int *vals[3] = {&cfg.corient, &cfg.cmode, &cfg.cdir};
  static const char *opt[3][2] = {{"Landscape", "Portrait"}, {"Page by page", "As a strip"}, {"Left \u2192 right", "Right \u2190 left"}};
  for (int r = 0; r < 3; r++) {
    float ry = cy + 100 + r * 66 * sc;
    text(cx + 34, ry + 25, with_alpha(r == ci_row ? TEXT : DIM, a), 16, lab[r]);
    int v = *vals[r] ? 1 : 0;
    if (!ci_closing && ci_switch(r, cx + cw - 34 - 300, ry, 300, opt[r][0], opt[r][1], &v, r == ci_row, a)) *vals[r] = v;
    else if (ci_closing) ci_switch(r, cx + cw - 34 - 300, ry, 300, opt[r][0], opt[r][1], &v, 0, a);
  }
  // the button: a lit capsule
  float bw = 220, bh = 46, bx = cx + (cw - bw) / 2, by = cy + chh - bh - 26;
  int bfocus = ci_row == 3;
  float pulse = bfocus ? 0.5f + 0.5f * sinf(frame_no * 0.12f) : 0;
  if (bfocus) rrect_round(bx - 4 - pulse * 3, by - 4 - pulse * 3, bw + 8 + pulse * 6, bh + 8 + pulse * 6, bh / 2 + 4, with_alpha(ACC, a * 60 / 255));
  rrect_round(bx, by + 3, bw, bh, bh / 2, with_alpha(RGBA(0, 0, 0, 255), a * 90 / 255));
  rrect_round(bx, by, bw, bh, bh / 2, with_alpha(ACC, a));
  sheen(bx, by, bw, bh, bh / 2, 0, 0.6f, a * 90 / 255);
  text_center((int)(bx + bw / 2), (int)by + 30, RGBA(20, 12, 16, a), 17, "Start reading");
  if (ci_closing) { if (out_t >= 1) { ci_at = 0; return 1; } return 0; }
  // the buttons: ↑↓ between the rows and the button, ←→ (or ✕) change, ✕ on the button starts
  if (in.pressed & SCE_CTRL_DOWN) { if (ci_row < 3) { ci_row++; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_UP) { if (ci_row > 0) { ci_row--; sfx(SFX_TICK); } else sfx_bump(); }
  if (ci_row < 3 && (in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_CROSS))) {
    int nv = (in.pressed & SCE_CTRL_LEFT) ? 0 : (in.pressed & SCE_CTRL_RIGHT) ? 1 : !*vals[ci_row];
    if (nv != (*vals[ci_row] ? 1 : 0)) { *vals[ci_row] = nv; sfx_toggle(nv); }
  }
  int go = (ci_row == 3 && (in.pressed & SCE_CTRL_CROSS)) || hit((int)bx, (int)by, (int)bw, (int)bh) || (in.pressed & (SCE_CTRL_START | SCE_CTRL_CIRCLE));
  if (go) { sfx(SFX_DONE); cfg.cintro = 1; cfg_save(); ci_closing = 1; ci_close_at = frame_no; }
  in.pressed = 0; in.tap = 0; in.touching = 0; in.flicked = 0;
  return 0;
}
static int comic_reader(ComicSrc *s) {
  if (rd.who != s->title || strcmp(bk_title, s->title ? s->title : "")) { memset(&rd, 0, sizeof rd); fine_drop(&vfine); rd.who = s->title; rd.zoom = 1; rd.chrome_until = frame_no + 180; bk_open(s->title); }
  if (!bk_own) { bk.cmode = cfg.cmode; bk.cdir = cfg.cdir; bk.cspread = cfg.cspread; } // (no setup of its own: the settings', as they change)
  if (!cfg.cintro || ci_closing) { if (!comic_intro(s)) return 0; ci_closing = 0; rd.chrome_until = frame_no + 180; }
  if (ro_open) { draw_reading_options(); return 0; }
  const float RW = rd_rw(), RH = rd_rh();
  int por = rd_portrait(), rtl = bk.cdir == 1;
  // the input, turned into reading space
  float rdx = por ? in.drag_dy : in.drag_dx, rdy = por ? -in.drag_dx : in.drag_dy;
  float rfx = por ? in.fvy : in.fvx, rfy = por ? -in.fvx : in.fvy;
  float rtx = por ? in.tap_y : in.tap_x, rty = por ? W - in.tap_x : in.tap_y;
  float rmx = por ? in.ty - in.down_y : in.tx - in.down_x, rmy = por ? in.down_x - in.tx : in.ty - in.down_y;
  // the buttons, as the reader holds the Vita: in portrait the D-pad's Down is their right
  unsigned b_next = por ? SCE_CTRL_DOWN : SCE_CTRL_RIGHT, b_prev = por ? SCE_CTRL_UP : SCE_CTRL_LEFT;
  unsigned b_down = por ? SCE_CTRL_LEFT : SCE_CTRL_DOWN, b_up = por ? SCE_CTRL_RIGHT : SCE_CTRL_UP;
  if (rtl) { unsigned x = b_next; b_next = b_prev; b_prev = x; }
  float stick = por ? -in.lx : in.ly;
  int top_band = in.tap && in.tap_y < 56 && frame_no < rd.chrome_until; // (the controls' own taps)

  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, 255));
  if (bk.cmode == 1 || s->strip) {
    // ===== a continuous strip =====
    if (in.touching) { rd.off += rdy; rd.vel = 0; }
    else if (in.flicked && fabsf(rfy) > fabsf(rfx)) rd.vel = rfy * 1.5f;
    rd.off += (rd.vel - stick * 18) * ft;
    rd.vel *= decay(0.94f);
    if (fabsf(rd.vel) < 0.2f) rd.vel = 0;
    if (in.pressed & b_down) rd.vel = -RH * 0.06f;
    if (in.pressed & b_up) rd.vel = RH * 0.06f;
    // the page shown follows: the next once this one's mostly gone up, the one before once it's low
    for (int g = 0; g < 4; g++) {
      float len = rd_len(s, s->cur);
      int was = s->cur;
      if (rd.off + len < RH * 0.35f && s->cur < s->n - 1) { rd_go(s, s->cur + 1); if (s->cur != was) rd.off += len + RD_GAP; else break; }
      else if (rd.off > RH * 0.65f && s->cur > 0) { rd_go(s, s->cur - 1); if (s->cur != was) rd.off -= rd_len(s, s->cur) + RD_GAP; else break; }
      else break;
    }
    // (not past the first page's top, nor the last's foot)
    float lenc = rd_len(s, s->cur);
    if (s->cur == 0 && rd.off > 0) { rd.off *= in.touching ? 1 : 0.7f; if (!in.touching) rd.vel = 0; }
    if (s->cur == s->n - 1) { float lo = lenc > RH ? RH - lenc : 0; if (rd.off < lo) { rd.off = in.touching ? rd.off : lo + (rd.off - lo) * 0.7f; if (!in.touching) rd.vel = 0; } }
    // the pages: this one, those after it down the screen, those before it up
    float y = roundf(rd.off);
    for (int k = s->cur; k < s->n && y < RH; k++) {
      float len = rd_len(s, k);
      vita2d_texture *t = s->tex(k);
      if (t) rd_draw(t, 0, y, RW, len, 255);
      else rd_wait(s, k, 20, y, RW - 40, len, 255);
      y += len + RD_GAP;
    }
    y = roundf(rd.off);
    for (int k = s->cur - 1; k >= 0 && y > 0; k--) {
      float len = rd_len(s, k);
      y -= len + RD_GAP;
      vita2d_texture *t = s->tex(k);
      if (t) rd_draw(t, 0, y, RW, len, 255);
      else rd_wait(s, k, 20, y, RW - 40, len, 255);
    }
    if (in.tap && !top_band) rd.chrome_until = frame_no < rd.chrome_until ? frame_no : frame_no + 240;
    if (in.pressed & (SCE_CTRL_RTRIGGER)) { rd.off = 0; rd_go(s, s->cur + 1); }
    if (in.pressed & (SCE_CTRL_LTRIGGER)) { rd.off = 0; rd_go(s, s->cur - 1); }
  } else {
    // ===== pages, one at a time =====
    vita2d_texture *t = s->tex(s->cur);
    float e = 1;
    if (rd.anim_at && cfg.canim != 3) { float p = fminf(1, (frame_no - rd.anim_at) / 14.0f); e = 1 - (1 - p) * (1 - p) * (1 - p); if (p >= 1) rd.anim_at = 0; }
    else rd.anim_at = 0;
    // the turn's direction on screen: the next comes from the right (from the left right to left)
    float side = (rd.anim_dir > 0 ? 1 : -1) * (rtl ? -1 : 1);
    // the page before, going out
    if (rd.anim_at && rd.anim_from != s->cur) {
      vita2d_texture *o = s->tex(rd.anim_from);
      if (o) {
        float ow = vita2d_texture_get_width(o), oh = vita2d_texture_get_height(o), os = fminf(RW / ow, RH / oh);
        float dw = ow * os, dh = oh * os, ox = (RW - dw) / 2, oy = (RH - dh) / 2;
        if (cfg.canim == 0) rd_draw(o, ox - side * RW * e, oy, dw, dh, 255);
        else rd_draw(o, ox, oy, dw, dh, (int)(255 * (1 - e)));
      }
    }
    int spread = t && rd_spread_on(s) && rd_pair(s, s->cur) == 2;
    if (spread) {
      // two pages meeting at the middle, each fitted into its half (right to left: the first at the right)
      float sx = rd.swipe, alpha_f = 1, half = RW / 2 - 2;
      if (rd.anim_at) { if (cfg.canim == 0) sx += side * RW * (1 - e); else alpha_f = e; }
      for (int p = 0; p < 2; p++) {
        int k = s->cur + p, right = rtl ? p == 0 : p == 1;
        vita2d_texture *pt = s->tex(k);
        float a = pt ? vita2d_texture_get_height(pt) / fmaxf(1, vita2d_texture_get_width(pt)) : s->aspect(k);
        if (a < 0.2f || a > 30) a = 1.45f;
        float sc = fminf(half, RH / a), dw = sc, dh = sc * a;
        float x = (right ? RW / 2 + 2 : RW / 2 - 2 - dw) + sx, y = (RH - dh) / 2;
        if (pt) rd_draw(pt, x, y, dw, dh, (int)(255 * alpha_f));
        else rd_wait(s, k, x, y, dw, dh, (int)(255 * alpha_f));
      }
      vita2d_draw_rectangle(RW / 2 - 1 + sx, 0, 2, RH, RGBA(0, 0, 0, 120)); // (the fold)
      rd.fitw = 1;
    } else if (t) {
      float tw = vita2d_texture_get_width(t), th = vita2d_texture_get_height(t);
      int tall = th > tw * 2.2f;
      float fit = tall ? RW / tw : fminf(RW / tw, RH / th);
      rd.fitw = fmaxf(1, (RW / tw) / fit);
      float sc = fit * rd.zoom;
      float dw = tw * sc, dh = th * sc;
      // (zoomed in: made again at that size once it has been it a moment)
      if (rd.zoom > 1.01f) {
        int w, h;
        if (fine_due(&vfine, s->cur + 1, tw, dw, dh, s->own(s->cur), &w, &h)) s->finer(s->cur, w, h);
        vita2d_texture *f = fine_tex(&vfine, s->cur + 1, tw, dw);
        if (f) t = f;
      }
      float mx = fmaxf(0, (dw - RW) / 2), my = fmaxf(0, (dh - RH) / 2);
      rd.pan_x = fminf(mx, fmaxf(-mx, rd.pan_x));
      rd.pan_y = fminf(my, fmaxf(-my, rd.pan_y));
      float x = (RW - dw) / 2 + rd.pan_x + rd.swipe, y = (RH - dh) / 2 + rd.pan_y;
      int alpha = 255;
      if (rd.anim_at) {
        if (cfg.canim == 0) x += side * RW * (1 - e);
        else if (cfg.canim == 1) alpha = (int)(255 * e);
        else if (cfg.canim == 2) { float z = 0.9f + 0.1f * e; x += dw * (1 - z) / 2; y += dh * (1 - z) / 2; dw *= z; dh *= z; alpha = (int)(255 * e); }
      }
      rd_draw(t, x, y, dw, dh, alpha);
      // a tall page: the stick and ↑↓ go down it
      if (tall && rd.zoom < 1.01f) { rd.pan_y -= stick * 16; if (in.pressed & b_down) rd.pan_y -= RH * 0.7f; if (in.pressed & b_up) rd.pan_y += RH * 0.7f; }
    } else if (s->why(s->cur)) rd_wait(s, s->cur, RW * 0.1f, RH * 0.1f, RW * 0.8f, RH * 0.8f, 255);
    else spinner(W / 2, H / 2, 24);
    // touch: drag the page along to turn it, drag when zoomed, pinch
    static float pd0, z0;
    if (in.touching && in.tcount >= 2) {
      float d = hypotf(in.t2x - in.tx, in.t2y - in.ty);
      if (pd0 == 0) { pd0 = d; z0 = rd.zoom; } else rd.zoom = fminf(4, fmaxf(1, z0 * d / pd0));
    } else if (in.touching) {
      pd0 = 0;
      if (rd.zoom > 1.01f) { rd.pan_x += rdx; rd.pan_y += rdy; }
      else if (fabsf(rmx) > fabsf(rmy)) rd.swipe += rdx;
      else rd.pan_y += rdy;
    } else {
      pd0 = 0;
      int fw = rtl ? -1 : 1;
      if (rd.swipe < -110) { rd.swipe = 0; rd_turn(s, fw); }
      else if (rd.swipe > 110) { rd.swipe = 0; rd_turn(s, -fw); }
      rd.swipe *= decay(0.6f);
      if (rd.zoom < 1.01f) rd.zoom = 1;
    }
    // taps: as chosen
    // (fit width: the page's width the screen's, from its top: a page's panels at a readable size)
    if (in.dbl && cfg.cdbl == 2) { rd.zoom = rd.zoom > 1.01f ? 1 : rd.fitw; rd.pan_x = 0; rd.pan_y = 1e5f; }
    else if (in.dbl && cfg.cdbl == 0) { rd.zoom = rd.zoom > 1.5f ? 1 : 2.5f; rd.pan_x = (RW / 2 - rtx) * (rd.zoom - 1); rd.pan_y = (RH / 2 - rty) * (rd.zoom - 1); }
    else if (in.tap && !top_band && rd.zoom < 1.01f) {
      int fw = rtl ? -1 : 1;
      if (cfg.ctap == 0 && rtx < RW / 3) rd_turn(s, -fw);
      else if (cfg.ctap == 0 && rtx > RW * 2 / 3) rd_turn(s, fw);
      else if (cfg.ctap == 1 && rtx < RW / 5) rd_turn(s, -1); // (anywhere: the next; the very edge, back)
      else if (cfg.ctap == 1) rd_turn(s, 1);
      else rd.chrome_until = frame_no < rd.chrome_until ? frame_no : frame_no + 240;
    }
    if (in.pressed & b_next) rd_turn(s, 1);
    if (in.pressed & b_prev) rd_turn(s, -1);
    if (in.pressed & SCE_CTRL_RTRIGGER) rd_turn(s, 1);
    if (in.pressed & SCE_CTRL_LTRIGGER) rd_turn(s, -1);
    if (in.pressed & SCE_CTRL_CROSS) {
      if (cfg.cdbl == 2) { rd.zoom = rd.zoom > 1.01f ? 1 : rd.fitw; rd.pan_x = 0; rd.pan_y = 1e5f; }
      else { rd.zoom = rd.zoom > 1.5f ? 1 : 2; rd.pan_x = rd.pan_y = 0; }
    }
    if (rd.zoom > 1.01f) { rd.pan_x -= (por ? -in.ly : in.lx) * 12; rd.pan_y -= stick * 12; }
  }
  // the rear touchpad: a swipe along it turns the page (or scrolls the strip)
  if (cfg.cback == 0) {
    if (in.back_on) rd.back_sw += por ? in.bdy : in.bdx; else rd.back_sw = 0;
    if (fabsf(rd.back_sw) > 150) {
      int dir = rd.back_sw < 0 ? 1 : -1;
      rd.back_sw = 0;
      if (bk.cmode == 1 || s->strip) rd.vel = -dir * RH * 0.05f; else rd_turn(s, rtl ? -dir : dir);
    }
  }
  // (dimmer and warmer, for reading at night: a dark veil and an amber one over the pages)
  if (cfg.rdim > 0) vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, cfg.rdim * 10 * 255 / 100));
  if (cfg.rwarm > 0) vita2d_draw_rectangle(0, 0, W, H, RGBA(255, 140, 40, cfg.rwarm * 16));
  // the controls, along the top for a while after a tap (not turned: read in either hold)
  if (frame_no < rd.chrome_until) {
    int a = frame_no + 30 > rd.chrome_until ? (int)((rd.chrome_until - frame_no) * 8) : 240;
    if (a > 240 || a < 0) a = 240;
    grad(0, 0, W, 64, RGBA(0, 0, 0, 255), 64 * a / 300, 0, 0);
    rrect(12, 10, 44, 40, 20, RGBA(0, 0, 0, a / 2));
    icon("back", 34, 30, with_alpha(TEXT, a));
    if (hit(8, 4, 56, 52)) { sfx(SFX_BACK); s->close(); return 1; }
    char pn[64];
    if (rd_spread_on(s) && rd_pair(s, s->cur) == 2) snprintf(pn, sizeof pn, "%d-%d / %d", s->cur + 1, s->cur + 2, s->n);
    else snprintf(pn, sizeof pn, "%d / %d", s->cur + 1, s->n);
    text_fit(70, 36, with_alpha(TEXT, a), 16, s->title ? s->title : "", W - 360 - s->room);
    text_center(W - 170 - s->room, 36, with_alpha(DIM, a), 15, pn);
    rrect(W - 112, 10, 100, 40, 20, RGBA(0, 0, 0, a / 2));
    icon("sliders", W - 92, 30, with_alpha(ACC, a));
    text(W - 76, 36, with_alpha(TEXT, a), 14, "Options");
    if (hit(W - 116, 4, 108, 52)) { sfx(SFX_OPEN); ro_open = 1; ro_in_book = 1; in.tap = 0; }
  } else {
    // (just the page, faint, at the foot)
    char pn[32];
    if (rd_spread_on(s) && rd_pair(s, s->cur) == 2) snprintf(pn, sizeof pn, "%d-%d / %d", s->cur + 1, s->cur + 2, s->n);
    else snprintf(pn, sizeof pn, "%d / %d", s->cur + 1, s->n);
    int pw = text_w(13, pn) + 20;
    rrect(W / 2 - pw / 2, H - 28, pw, 22, 11, RGBA(0, 0, 0, 140));
    text_center(W / 2, H - 12, DIM, 13, pn);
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
  if (frame_no - last_drawn > 1 || how != rd_how(0)) lc_forget();
  last_drawn = frame_no; how = rd_how(0);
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
  src.n = nshown; src.cur = vk; src.tex = lc_tex; src.aspect = lc_aspect; src.go = lc_go; src.now = lc_now; src.close = lc_close; src.finer = lc_finer; src.own = lc_own; src.why = lc_why;
  src.title = lf.coll[0] ? lf.coll : vault.items[shown[vk]].collection;
  comic_reader(&src);
}
