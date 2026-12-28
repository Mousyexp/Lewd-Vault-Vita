// Text: the font, measuring, drawing, wrapping.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- text ----------
static vita2d_pgf *pgf; // the system's font (Japanese and more), where the firmware has it
static int has_wide(const char *s) {
  for (; *s; s++) if ((unsigned char)*s >= 0xE3) return 1;
  return 0;
}
// Widths measured once: the same labels are measured every frame (the headers, the buttons, the
// chips), and measuring walks the font's glyphs. A small table by the text and its size.
#define TW_CACHE 512
static struct { unsigned h; short size, w; char s[160]; } tw_cache[TW_CACHE]; // (hints are long: kept too)
// Two faces: the text's (0), and the titles', rounded and bold (TITLE: every page's name, every section's, every window's)
#define TITLE 2
#define FACED(f, size) ((size) + (f) * 1000) // (a face and a size, as one number)
// Text size (Settings: 90% to 125%): every size the screens ask for, scaled here, where it's measured
// and drawn
static int text_pct = 100;
#define TS(size) (((size) * text_pct + 50) / 100)
static int face_w_raw(int f, int size, const char *s) {
  size = TS(size);
  if (pgf && has_wide(s)) return vita2d_pgf_text_width(pgf, size / 17.0f, s);
  return ink_text_w(f, size, s);
}
static int face_w(int f, int size, const char *s) {
  size_t n = strlen(s);
  if (n >= 160) return face_w_raw(f, size, s);
  const int of = FACED(f, size);
  unsigned h = 2166136261u ^ (unsigned)of ^ ((unsigned)text_pct << 20); // (another text size: measured anew)
  for (size_t k = 0; k < n; k++) h = (h ^ (unsigned char)s[k]) * 16777619u;
  int at = h & (TW_CACHE - 1);
  if (tw_cache[at].h == h && tw_cache[at].size == of && !strcmp(tw_cache[at].s, s)) return tw_cache[at].w;
  int w = face_w_raw(f, size, s);
  tw_cache[at].h = h; tw_cache[at].size = (short)of; tw_cache[at].w = (short)w;
  memcpy(tw_cache[at].s, s, n + 1);
  return w;
}
static int text_w(int size, const char *s) { return face_w(0, size, s); }
static int title_w(int size, const char *s) { return face_w(TITLE, size, s); }
// (on whole pixels; between them only as it moves, SOFT)
static void face_text(int f, float x, float y, unsigned col, int size, const char *s) {
  if (!(x > -4000 && x < 4000 && y > -4000 && y < 4000) || !s) return; // (off anywhere sensible: a bad number)
  if (!soft_on) { x = (int)x; y = (int)y; }
  if (y < -100 || y > H + 100 || x > W + 4 || !*s) return; // (off the screen: its glyphs not walked, as long lists scroll)
  size = TS(size);
  if (pgf && has_wide(s)) vita2d_pgf_draw_text(pgf, x, y, col, size / 17.0f, s);
  else ink_text(f, x, y, col, size, s);
}
static void text(float x, float y, unsigned col, int size, const char *s) { face_text(0, x, y, col, size, s); }
static void title(float x, float y, unsigned col, int size, const char *s) { face_text(TITLE, x, y, col, size, s); }
static void textf(float x, float y, unsigned col, int size, const char *fmt, ...) {
  char b[512];
  va_list a;
  va_start(a, fmt);
  vsnprintf(b, sizeof b, fmt, a);
  va_end(a);
  text(x, y, col, size, b);
}
static void grad(float x, float y, float w, float h, unsigned c, int a0, int a1, int horiz);
// cut to fit max_w, with an ellipsis
static void face_fit(int f, float x, float y, unsigned col, int size, const char *s, int max_w) {
  if (face_w(f, size, s) <= max_w) { face_text(f, x, y, col, size, s); return; }
  const int of = FACED(f, size);
  char b[512];
  size_t n = strlen(s);
  // (where it's cut, remembered: the same line cut the same way every frame was measured anew)
  static struct { unsigned h; short size, maxw, cut; } fit_cache[64];
  unsigned h = 2166136261u ^ (unsigned)of * 31u ^ (unsigned)max_w * 131u ^ ((unsigned)text_pct << 22);
  for (size_t k = 0; k < n; k++) h = (h ^ (unsigned char)s[k]) * 16777619u;
  int slot = h & 63;
  if (fit_cache[slot].h == h && fit_cache[slot].size == of && fit_cache[slot].maxw == max_w && (size_t)fit_cache[slot].cut <= n) {
    size_t lo = (size_t)fit_cache[slot].cut;
    if (lo > sizeof b - 4) lo = sizeof b - 4;
    memcpy(b, s, lo);
    memcpy(b + lo, "\u2026", 4);
    face_text(f, x, y, col, size, b);
    return;
  }
  if (n > sizeof b - 4) n = sizeof b - 4;
  // (the longest start that fits with "…" after it: found by halving, a few measures, not one per
  //  letter; whole UTF-8 characters)
  size_t lo = 0, hi = n;
  while (lo < hi) {
    size_t mid = (lo + hi + 1) / 2, m = mid;
    while (m > 0 && ((unsigned char)s[m] & 0xC0) == 0x80) m--;
    memcpy(b, s, m);
    memcpy(b + m, "…", 4);
    if (face_w_raw(f, size, b) <= max_w) lo = mid; else hi = mid - 1;
  }
  while (lo > 0 && ((unsigned char)s[lo] & 0xC0) == 0x80) lo--;
  fit_cache[slot].h = h; fit_cache[slot].size = (short)of; fit_cache[slot].maxw = (short)max_w; fit_cache[slot].cut = (short)lo;
  memcpy(b, s, lo);
  memcpy(b + lo, "…", 4);
  face_text(f, x, y, col, size, b);
}
static void text_fit(float x, float y, unsigned col, int size, const char *s, int max_w) { face_fit(0, x, y, col, size, s, max_w); }
static void title_fit(float x, float y, unsigned col, int size, const char *s, int max_w) { face_fit(TITLE, x, y, col, size, s, max_w); }
// A line of parts ("a \u00b7 b \u00b7 c") that has to fit max_w: the last ones left out whole rather than the line cut inside a word
static char *parts_fit(char *s, int size, int max_w) {
  for (char *q; text_w(size, s) > max_w;) {
    char *last = NULL;
    for (q = s; (q = strstr(q, " \u00b7 ")); q++) last = q;
    if (!last || strstr(s, " \u00b7 ") == last) break; // (the first two stay)
    *last = 0;
  }
  return s;
}
static void face_center(int f, float cx, float y, unsigned col, int size, const char *s) {
  if (!soft_on) cx = (int)cx;
  face_text(f, cx - face_w(f, size, s) / 2, y, col, size, s);
}
static void text_center(float cx, float y, unsigned col, int size, const char *s) { face_center(0, cx, y, col, size, s); }
static void title_center(float cx, float y, unsigned col, int size, const char *s) { face_center(TITLE, cx, y, col, size, s); }

// Lean: for ~10 s after memory was still short with every part off screen already let go (janitor,
// below), nothing is fetched ahead and the screen shown keeps only what it draws.
static unsigned lean_until;
static int lean(void) { return (int)(lean_until - frame_no) > 0; }
static int eco_on; // (the battery saver, as set now: cfg.eco, kept here for what comes before cfg)
// (the clocks: at the system's usual steps in the battery saver (the CPU 333 MHz, the bus 222, the GPU
//  and its crossbar 111), else the highest a game is given (444, 222, 222, 166; not overclocked))
static void apply_power(int eco) {
  eco_on = eco;
  scePowerSetArmClockFrequency(eco ? 333 : 444);
  scePowerSetBusClockFrequency(222);
  scePowerSetGpuClockFrequency(eco ? 111 : 222);
  scePowerSetGpuXbarClockFrequency(eco ? 111 : 166);
}
// (once a second: set again if the system has put them back, as it can after a sleep or a look at the
//  LiveArea. They were only set at the start: from then on everything ran at two thirds of the speed,
//  and videos that had been smooth stuttered, until the app was started again)
static void power_watch(void) {
  if (!every(60)) return;
  int cpu = eco_on ? 333 : 444, gpu = eco_on ? 111 : 222, xbar = eco_on ? 111 : 166;
  if (scePowerGetArmClockFrequency() >= cpu - 5 && scePowerGetBusClockFrequency() >= 217 && scePowerGetGpuClockFrequency() >= gpu - 5 && scePowerGetGpuXbarClockFrequency() >= xbar - 5) return;
  LOG("clocks: they were %d %d %d %d MHz, set again\n", scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(), scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency());
  apply_power(eco_on);
}
// Whether a picture may be fetched ahead (one that may never be looked at): not while lean, and only
// with room to spare in the heap and in video memory (where it's kept, up to twice the screen).
static int ahead_ok(void) {
  if (lean() || eco_on || !heap_room(8u << 20)) return 0;
  int fu = 0, fc = 0;
  return mem_free(&fu, &fc) != 0 || (size_t)fc >= RESERVE_CDRAM + (16u << 20) || (size_t)fu >= RESERVE_USER + (24u << 20);
}
// The focus: one ring, the same on every screen, going to whatever is chosen (with the D-pad) and breathing a
// little. Its edges are each on a spring of their own, the one in front stronger: it stretches on its way and
// closes round the next one. Come up, it lands from a little further out. Called after drawing, with the chosen
// thing's rectangle.
static struct { Spring e[4], r; int scr; unsigned at, born; } fring = {.scr = -1};
static int screen_now(void);
// (the screen touched: the ring hides until a button or the stick is used again, as the PS Vita's
//  own menus do: it's for finding your place with the buttons, not in the way of a finger)
static int touch_mode;
static int ring_off; // (a page drawn under an open window: the ring is the window's, not torn between the two)
// (it follows the shape of what it's round: r, its corners' radius; sq: they're rrect's. On its way from one to
//  another its corners go over too)
static void focus_ring_as(float x, float y, float w, float h, float r, int sq) {
  if (touch_mode || ring_off) return;
  DRAW_GUARD(x, y, w, h, r);
  r = fminf(r, fminf(w, h) / 2);
  const float to[4] = {x, y, x + w, y + h};
  const int scr = screen_now();
  if (fring.scr != scr || drawn_no - fring.at > 3) {
    for (int k = 0; k < 4; k++) fring.e[k] = (Spring){to[k], 0};
    fring.r = (Spring){r, 0};
    fring.scr = scr; fring.born = now_at();
  }
  int moving = 0;
  for (int k = 0; k < 4; k++) {
    const int front = (to[k] > fring.e[k].x) == (k >= 2);
    spring(&fring.e[k], to[k], front ? 0.5f : 0.33f, 1, 0.2f);
    moving |= fring.e[k].x != to[k];
  }
  spring(&fring.r, r, 0.4f, 1, 0.2f);
  moving |= fring.r.x != r;
  fring.at = drawn_no;
  const float u = run(fring.born, 16), out = (1 - cv_out3(u)) * 12, a = cv_out2(u), br = 0.5f + 0.5f * wave(0.1f, 0);
  SOFT(moving || u < 1);
  x = fring.e[0].x - out; y = fring.e[1].x - out; w = fring.e[2].x + out - x; h = fring.e[3].x + out - y;
  ring_r(x - 6, y - 6, w + 12, h + 12, fring.r.x + 6, sq, with_alpha(ACC, (int)((60 + 50 * br) * a)));
  ring_r(x - 3, y - 3, w + 6, h + 6, fring.r.x + 3, sq, with_alpha(ACC, (int)(255 * a)));
}
static void focus_ring(float x, float y, float w, float h) { focus_ring_as(x, y, w, h, 13, 0); }                        // round a card
static void focus_ring_round(float x, float y, float w, float h, float r) { focus_ring_as(x, y, w, h, r, 0); }          // round what rrect_round draws
static void focus_ring_box(float x, float y, float w, float h, float r) { focus_ring_as(x, y, w, h, rrect_r(w, h, r), 1); } // round what rrect draws
// A card still loading: its shape, with a light passing over it (and its ring, small, in the middle)
static void grad(float x, float y, float w, float h, unsigned col, int a0, int a1, int across);
static unsigned mix_col(unsigned a, unsigned b, float t);
static void skeleton_c(float x, float y, float w, float h, float r, unsigned base) {
  DRAW_GUARD(x, y, w, h);
  live();
  rrect(x, y, w, h, r, mix_col(base, TEXT, 0.035f * (1 + sinf(frame_no * 0.07f + x * 0.01f + y * 0.013f)))); // (breathing softly)
  float band = fmaxf(40, w * 0.4f), span = w + band;
  float p = fmodf(frame_no * 6.0f + x * 0.7f + y * 0.3f, span * 1.6f) - band;
  float b0 = fmaxf(x, x + p), mid = x + p + band / 2, b1 = fminf(x + w, x + p + band);
  if (mid > b0 && mid < x + w) grad(b0, y + 2, fminf(mid, x + w) - b0, h - 4, TEXT, 0, 26, 1);
  if (b1 > mid && mid > x) grad(fmaxf(mid, x), y + 2, b1 - fmaxf(mid, x), h - 4, TEXT, 26, 0, 1);
}
static void skeleton(float x, float y, float w, float h, float r) { skeleton_c(x, y, w, h, r, SURF); }
// (one there's no picture for: its shape, still, and what it is)
static void blank_card(float x, float y, float w, float h, float r, const char *what) { rrect(x, y, w, h, r, SURF); if (what) text_center(x + w / 2, floorf(y + h / 2) + 4, FAINT, w < 200 ? 12 : 14, what); }
static void heart(float cx, float cy, float s, unsigned c) {
  DRAW_GUARD(cx, cy, s);
  static int big = -2, small;
  if (big == -2) { big = icon_find("heart_big"); small = icon_find("heart_fill"); }
  icon_at(s > 9 ? big : small, 0, cx, s > 9 ? cy : cy + s * 0.05f, s * 2.3f, c); // (a big one's rounder)
}
