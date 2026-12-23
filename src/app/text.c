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
// Text size (Settings: 90% to 125%): every size the screens ask for, scaled here, where it's measured
// and drawn
static int text_pct = 100;
#define TS(size) (((size) * text_pct + 50) / 100)
static int text_w_raw(int size, const char *s) {
  size = TS(size);
  if (pgf && has_wide(s)) return vita2d_pgf_text_width(pgf, size / 17.0f, s);
  return ink_text_w(0, size, s);
}
static int text_w(int size, const char *s) {
  size_t n = strlen(s);
  if (n >= 160) return text_w_raw(size, s);
  unsigned h = 2166136261u ^ (unsigned)size ^ ((unsigned)text_pct << 20); // (another text size: measured anew)
  for (size_t k = 0; k < n; k++) h = (h ^ (unsigned char)s[k]) * 16777619u;
  int at = h & (TW_CACHE - 1);
  if (tw_cache[at].h == h && tw_cache[at].size == size && !strcmp(tw_cache[at].s, s)) return tw_cache[at].w;
  int w = text_w_raw(size, s);
  tw_cache[at].h = h; tw_cache[at].size = (short)size; tw_cache[at].w = (short)w;
  memcpy(tw_cache[at].s, s, n + 1);
  return w;
}
static void text(int x, int y, unsigned col, int size, const char *s) {
  if (x < -4000 || x > 4000 || y < -4000 || y > 4000 || !s) return; // (off anywhere sensible: a bad number)
  if (y < -100 || y > H + 100 || x > W + 4 || !*s) return; // (off the screen: its glyphs not walked, as long lists scroll)
  size = TS(size);
  if (pgf && has_wide(s)) vita2d_pgf_draw_text(pgf, x, y, col, size / 17.0f, s);
  else ink_text(0, x, y, col, size, s);
}
static void textf(int x, int y, unsigned col, int size, const char *fmt, ...) {
  char b[512];
  va_list a;
  va_start(a, fmt);
  vsnprintf(b, sizeof b, fmt, a);
  va_end(a);
  text(x, y, col, size, b);
}
static void grad(float x, float y, float w, float h, unsigned c, int a0, int a1, int horiz);
// one line cut at max_w, its end fading into the colour behind it (bg), no "…"; passes: drawn that
// many times a pixel apart (1 plain, 3 the bold look of the big titles)
static void text(int x, int y, unsigned col, int size, const char *s);
static int text_w(int size, const char *s);
static void text_fade(int x, int y, unsigned col, int size, const char *s, int max_w, unsigned bg, int passes) {
  int fits = text_w(size, s) <= max_w;
  if (!fits) { vita2d_set_clip_rectangle(x, y - size - 6, x + max_w, y + size / 2 + 6); vita2d_enable_clipping(); }
  for (int o = 0; o < passes; o++) text(x + (o == 1), y + (o == 2), col, size, s);
  if (!fits) {
    vita2d_disable_clipping();
    int fw = size * 2 + 10;
    grad(x + max_w - fw, y - size - 4, fw, size + size / 2 + 8, bg, 0, 255, 1);
  }
}
// cut to fit max_w, with an ellipsis
static void text_fit(int x, int y, unsigned col, int size, const char *s, int max_w) {
  if (text_w(size, s) <= max_w) { text(x, y, col, size, s); return; }
  char b[512];
  size_t n = strlen(s);
  // (where it's cut, remembered: the same line cut the same way every frame was measured anew)
  static struct { unsigned h; short size, maxw, cut; } fit_cache[64];
  unsigned h = 2166136261u ^ (unsigned)size * 31u ^ (unsigned)max_w * 131u ^ ((unsigned)text_pct << 22);
  for (size_t k = 0; k < n; k++) h = (h ^ (unsigned char)s[k]) * 16777619u;
  int slot = h & 63;
  if (fit_cache[slot].h == h && fit_cache[slot].size == size && fit_cache[slot].maxw == max_w && (size_t)fit_cache[slot].cut <= n) {
    size_t lo = (size_t)fit_cache[slot].cut;
    if (lo > sizeof b - 4) lo = sizeof b - 4;
    memcpy(b, s, lo);
    memcpy(b + lo, "\u2026", 4);
    text(x, y, col, size, b);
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
    if (text_w_raw(size, b) <= max_w) lo = mid; else hi = mid - 1;
  }
  while (lo > 0 && ((unsigned char)s[lo] & 0xC0) == 0x80) lo--;
  fit_cache[slot].h = h; fit_cache[slot].size = (short)size; fit_cache[slot].maxw = (short)max_w; fit_cache[slot].cut = (short)lo;
  memcpy(b, s, lo);
  memcpy(b + lo, "…", 4);
  text(x, y, col, size, b);
}
static void text_center(int cx, int y, unsigned col, int size, const char *s) { text(cx - text_w(size, s) / 2, y, col, size, s); }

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
  if (frame_no % 60) return;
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
// How long the last frame took, in 60ths of a second (1 at 60 fps; 2 for a frame that took two): the
// motion goes by the clock, not by frames, so a slow frame moves things as far as two quick ones
// would, never a stutter backwards or a slowed animation.
static float ft = 1;
static float frame_len_ms = 16.667f; // (the last frame's length, uncapped)
static int idle_beat; // (the last frame waited a beat more on purpose: idle; not a slow frame)
static uint64_t frame_t0; // (when this frame's work began)
// Whether this frame has done enough: pictures that came in wait for the next one, so a batch of
// them never makes one frame late (the first each frame always goes in: they keep coming)
static int frame_busy(void) { return sceKernelGetProcessTimeWide() - frame_t0 > 5000; }
static float ease(float k) { return ft == 1 ? k : 1 - powf(1 - k, ft); }  // (x += (target - x) * ease(k))
static float decay(float d) { return ft == 1 ? d : powf(d, ft); }         // (v *= decay(d))
// The focus: one ring, the same on every screen, gliding to whatever is chosen (with the D-pad) and
// breathing a little. Called after drawing, with the chosen thing's rectangle.
static struct { float x, y, w, h; int scr; unsigned at; } fring = {0, 0, 0, 0, -1, 0};
static int screen_now(void);
// (the screen touched: the ring hides until a button or the stick is used again, as the PS Vita's
//  own menus do: it's for finding your place with the buttons, not in the way of a finger)
static int touch_mode;
static int ring_off; // (a page drawn under an open window: the ring is the window's, not torn between the two)
static void focus_ring(float x, float y, float w, float h) {
  if (touch_mode || ring_off) return;
  DRAW_GUARD(x, y, w, h);
  int scr = screen_now();
  if (fring.scr != scr || frame_no - fring.at > 3) { fring.x = x; fring.y = y; fring.w = w; fring.h = h; fring.scr = scr; }
  else if (fabsf(x - fring.x) + fabsf(y - fring.y) + fabsf(w - fring.w) + fabsf(h - fring.h) < 1) { fring.x = x; fring.y = y; fring.w = w; fring.h = h; } // (there)
  else { fring.x += (x - fring.x) * ease(0.35f); fring.y += (y - fring.y) * ease(0.35f); fring.w += (w - fring.w) * ease(0.35f); fring.h += (h - fring.h) * ease(0.35f); }
  fring.at = frame_no;
  float br = 0.5f + 0.5f * sinf(frame_no * 0.1f);
  ring9(fring.x - 6, fring.y - 6, fring.w + 12, fring.h + 12, with_alpha(ACC, (int)(60 + 50 * br)));
  ring9(fring.x - 3, fring.y - 3, fring.w + 6, fring.h + 6, ACC);
}
// A card still loading: its shape, with a light passing over it (and its ring, small, in the middle)
static void grad(float x, float y, float w, float h, unsigned col, int a0, int a1, int across);
static unsigned mix_col(unsigned a, unsigned b, float t);
static void skeleton_c(float x, float y, float w, float h, float r, unsigned base) {
  DRAW_GUARD(x, y, w, h);
  rrect(x, y, w, h, r, mix_col(base, TEXT, 0.035f * (1 + sinf(frame_no * 0.07f + x * 0.01f + y * 0.013f)))); // (breathing softly)
  float band = fmaxf(40, w * 0.4f), span = w + band;
  float p = fmodf(frame_no * 6.0f + x * 0.7f + y * 0.3f, span * 1.6f) - band;
  float b0 = fmaxf(x, x + p), mid = x + p + band / 2, b1 = fminf(x + w, x + p + band);
  if (mid > b0 && mid < x + w) grad(b0, y + 2, fminf(mid, x + w) - b0, h - 4, TEXT, 0, 26, 1);
  if (b1 > mid && mid > x) grad(fmaxf(mid, x), y + 2, b1 - fmaxf(mid, x), h - 4, TEXT, 26, 0, 1);
}
static void skeleton(float x, float y, float w, float h, float r) { skeleton_c(x, y, w, h, r, SURF); }
static void heart(float cx, float cy, float s, unsigned c) {
  DRAW_GUARD(cx, cy, s);
  static int big = -2, small;
  if (big == -2) { big = icon_find("heart_big"); small = icon_find("heart_fill"); }
  icon_at(s > 9 ? big : small, 0, cx, s > 9 ? cy : cy + s * 0.05f, s * 2.3f, c); // (a big one's rounder)
}
