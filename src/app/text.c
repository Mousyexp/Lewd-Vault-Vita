// Text: the font, measuring, drawing, wrapping.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- text ----------
// A font per size, all reading the one copy of font.ttf in memory: vita2d's font keeps each letter
// once, at the first size it was drawn, and scales that for every other size (blurry big text,
// ragged small text, its neighbours in the atlas bleeding in round the edges). One per size, each
// letter is drawn at its own size, pixel for pixel. Made the first time a size is used.
static vita2d_font *font; // (the first one made: for anything that wants "the" font)
static uint8_t *font_mem;
static size_t font_mem_n;
#define FONT_SIZES 200
static vita2d_font *font_sz[FONT_SIZES];
static vita2d_font *font_at(int size) {
  if (size < 6) size = 6;
  if (size >= FONT_SIZES) size = FONT_SIZES - 1;
  if (!font_sz[size]) {
    if (!font_mem) font_mem = lv_read_all("app0:font.ttf", NULL, &font_mem_n);
    font_sz[size] = font_mem ? vita2d_load_font_mem(font_mem, (unsigned)font_mem_n) : vita2d_load_font_file("app0:font.ttf");
    if (!font_sz[size]) return font; // (out of memory: the one there is, scaled)
    if (!font) font = font_sz[size];
  }
  return font_sz[size];
}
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
  return vita2d_font_text_width(font_at(size), size, s);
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
// A drawing given a coordinate that isn't a number, or is absurdly far off: not drawn (NaN or a huge
// value reaching the GPU draws garbage over the whole screen). Debug builds say who asked.
static unsigned bad_draws;
#define BAD1(v) (!isfinite(v) || fabsf(v) > 20000.0f)
#define DRAW_GUARD(...) do { \
    float g_[] = {__VA_ARGS__}; \
    for (unsigned g_i = 0; g_i < sizeof g_ / sizeof *g_; g_i++) { \
      if (!BAD1(g_[g_i])) continue; \
      if (bad_draws++ < 40) { LOG("bad draw in %s from %p: arg %u = %f\n", __func__, __builtin_return_address(0), g_i, (double)g_[g_i]); } \
      return; \
    } \
  } while (0)
static void text(int x, int y, unsigned col, int size, const char *s) {
  if (x < -4000 || x > 4000 || y < -4000 || y > 4000 || !s) return; // (off anywhere sensible: a bad number)
  if (y < -100 || y > H + 100 || x > W + 4 || !*s) return; // (off the screen: its glyphs not walked, as long lists scroll)
  size = TS(size);
  if (pgf && has_wide(s)) vita2d_pgf_draw_text(pgf, x, y, col, size / 17.0f, s);
  else vita2d_font_draw_text(font_at(size), x, y, col, size, s);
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

// Circles and round corners from one small anti-aliased disc texture: a single quad each, where
// vita2d's own filled circle is a fan of 100 triangles out of its per-frame vertex pool (a busy
// screen of cards and chips would ask for hundreds of those every frame).
static vita2d_texture *disc;
#define DISC 64
static void make_disc(void) {
  disc = tex_new(DISC, DISC);
  if (!disc) return;
  uint8_t *d = vita2d_texture_get_datap(disc);
  unsigned stride = vita2d_texture_get_stride(disc);
  for (int y = 0; y < DISC; y++)
    for (int x = 0; x < DISC; x++) {
      float dx = x + 0.5f - DISC / 2.0f, dy = y + 0.5f - DISC / 2.0f;
      float a = DISC / 2.0f - sqrtf(dx * dx + dy * dy) + 0.5f; // (one pixel of soft edge)
      uint8_t *p = d + y * stride + x * 4;
      p[0] = p[1] = p[2] = 255;
      p[3] = a <= 0 ? 0 : a >= 1 ? 255 : (uint8_t)(a * 255);
    }
  vita2d_texture_set_filters(disc, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
}
static void circle(float cx, float cy, float r, unsigned c) {
  DRAW_GUARD(cx, cy, r);
  if (r <= 0) return;
  if (!disc) { vita2d_draw_fill_circle(cx, cy, r, c); return; }
  float s = r * 2 / DISC;
  vita2d_draw_texture_tint_scale(disc, cx - r, cy - r, s, s, c);
}
// The squircle's corner: a superellipse (|x|^3.5 + |y|^3.5 = 1) quarter, the continuous curve of iOS's
// buttons, where a circle's quarter meets the straight edge with a corner you can see.
static vita2d_texture *sqdisc;
static void make_sqdisc(void) {
  sqdisc = tex_new(DISC, DISC);
  if (!sqdisc) return;
  uint8_t *d = vita2d_texture_get_datap(sqdisc);
  unsigned stride = vita2d_texture_get_stride(sqdisc);
  const float R = DISC / 2.0f;
  for (int y = 0; y < DISC; y++)
    for (int x = 0; x < DISC; x++) {
      // (4 x 4 samples a pixel: a smooth edge)
      int in = 0;
      for (int sy = 0; sy < 4; sy++)
        for (int sx = 0; sx < 4; sx++) {
          float dx = fabsf(x + (sx + 0.5f) / 4 - R) / R, dy = fabsf(y + (sy + 0.5f) / 4 - R) / R;
          in += powf(dx, 3.5f) + powf(dy, 3.5f) <= 1; // (3.5: rounder than iOS's 5, still not a circle's 2)
        }
      uint8_t *p = d + y * stride + x * 4;
      p[0] = p[1] = p[2] = 255;
      p[3] = (uint8_t)(in * 255 / 16);
    }
  vita2d_texture_set_filters(sqdisc, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
}
// A disc pulled apart to fill a rectangle: its quarters at the corners, r across, its middle in between.
// One draw, a strip of triangles over the nine parts, where it was three rectangles and four pictures:
// each card, chip, bar and button is one or more of these, a hundred and more on a busy screen.
static void stretched(const vita2d_texture *t, float x, float y, float w, float h, float r, unsigned c) {
  enum { N = 3 * 8 + 2 * 2 }; // (three rows of eight points, and two more between rows: triangles of no size)
  vita2d_texture_vertex *m = vita2d_pool_memalign(N * sizeof *m, 16);
  if (!m) return;
  const float xs[4] = {x, x + r, x + w - r, x + w}, ys[4] = {y, y + r, y + h - r, y + h}, uv[4] = {0, 0.5f, 0.5f, 1};
  for (int j = 0; j < 3; j++) {
    if (j) {
      *m++ = (vita2d_texture_vertex){xs[3], ys[j], 0.5f, 1, uv[j]};
      *m++ = (vita2d_texture_vertex){xs[0], ys[j], 0.5f, 0, uv[j]};
    }
    for (int i = 0; i < 4; i++) for (int k = 0; k < 2; k++) *m++ = (vita2d_texture_vertex){xs[i], ys[j + k], 0.5f, uv[i], uv[j + k]};
  }
  vita2d_draw_array_textured(t, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, m - N, N, c);
}
// A rounded rectangle with circular corners: the tab bar's pill and its bubble, which are round
static void rrect_round(float x, float y, float w, float h, float r, unsigned c);
// A rounded rectangle, its corners squircles. A pill (a chip, a button rounded right round) is made a
// squircle-cornered box: it reads as the box you can press, its corners no longer cut away.
static void rrect(float x, float y, float w, float h, float r, unsigned c) {
  if (r * 2 >= h - 0.5f && w > h * 1.25f && h >= 16) r = h * 0.42f;
  else r *= 1.25f; // (rounder corners all round)
  if (!sqdisc) { rrect_round(x, y, w, h, r, c); return; }
  DRAW_GUARD(x, y, w, h, r);
  if (r * 2 > h) r = h / 2;
  if (r * 2 > w) r = w / 2;
  if (r < 1) { vita2d_draw_rectangle(x, y, w, h, c); return; }
  stretched(sqdisc, x, y, w, h, r, c);
}
static void rrect_round(float x, float y, float w, float h, float r, unsigned c) {
  DRAW_GUARD(x, y, w, h, r);
  if (r * 2 > h) r = h / 2;
  if (r * 2 > w) r = w / 2;
  if (r < 1 || !disc) { vita2d_draw_rectangle(x, y, w, h, c); return; }
  stretched(disc, x, y, w, h, r, c);
}
// A rounded outline (a ring 64 px across, 3 px thick, radius 16), drawn 9-sliced to any size: the
// focus ring, on top of whatever it marks (it never covers the cards next to it while it moves).
static unsigned frame_no;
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
static vita2d_texture *ring_tex;
static void make_ring(void) {
  const int S = 64, R = 16, T = 3;
  ring_tex = tex_new(S, S);
  if (!ring_tex) return;
  uint8_t *d = vita2d_texture_get_datap(ring_tex);
  unsigned stride = vita2d_texture_get_stride(ring_tex);
  for (int y = 0; y < S; y++)
    for (int x = 0; x < S; x++) {
      // the distance to the rounded rectangle's edge, inside it
      float px = x + 0.5f, py = y + 0.5f;
      float cx = px < R ? R : px > S - R ? S - R : px, cy = py < R ? R : py > S - R ? S - R : py;
      float dist = R - sqrtf((px - cx) * (px - cx) + (py - cy) * (py - cy)); // (0 at the edge, R inside)
      if (px >= R && px <= S - R) dist = fminf(py, S - py);
      if (py >= R && py <= S - R) dist = fminf(dist, fminf(px, S - px));
      float a = fminf(fminf(dist + 0.5f, 1.0f), fminf(T + 0.5f - dist, 1.0f));
      uint8_t *p = d + y * stride + x * 4;
      p[0] = p[1] = p[2] = 255;
      p[3] = a <= 0 ? 0 : (uint8_t)(a * 255);
    }
  vita2d_texture_set_filters(ring_tex, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
}
static void ring9(float x, float y, float w, float h, unsigned c) {
  DRAW_GUARD(x, y, w, h);
  if (!ring_tex || w < 34 || h < 34) { rrect(x, y, w, 3, 1, c); rrect(x, y + h - 3, w, 3, 1, c); return; }
  const float q = 16, S = 64;
  vita2d_draw_texture_tint_part_scale(ring_tex, x, y, 0, 0, q, q, 1, 1, c);
  vita2d_draw_texture_tint_part_scale(ring_tex, x + w - q, y, S - q, 0, q, q, 1, 1, c);
  vita2d_draw_texture_tint_part_scale(ring_tex, x, y + h - q, 0, S - q, q, q, 1, 1, c);
  vita2d_draw_texture_tint_part_scale(ring_tex, x + w - q, y + h - q, S - q, S - q, q, q, 1, 1, c);
  vita2d_draw_texture_tint_part_scale(ring_tex, x + q, y, q, 0, 1, q, w - 2 * q, 1, c);
  vita2d_draw_texture_tint_part_scale(ring_tex, x + q, y + h - q, q, S - q, 1, q, w - 2 * q, 1, c);
  vita2d_draw_texture_tint_part_scale(ring_tex, x, y + q, 0, q, q, 1, 1, h - 2 * q, c);
  vita2d_draw_texture_tint_part_scale(ring_tex, x + w - q, y + q, S - q, q, q, 1, 1, h - 2 * q, c);
}
// The focus: one ring, the same on every screen, gliding to whatever is chosen (with the D-pad) and
// breathing a little. Called after drawing, with the chosen thing's rectangle.
static struct { float x, y, w, h; int scr; unsigned at; } fring = {0, 0, 0, 0, -1, 0};
static int screen_now(void);
// (the screen touched: the ring hides until a button or the stick is used again, as the PS Vita's
//  own menus do: it's for finding your place with the buttons, not in the way of a finger)
static int touch_mode;
static void focus_ring(float x, float y, float w, float h) {
  if (touch_mode) return;
  DRAW_GUARD(x, y, w, h);
  int scr = screen_now();
  if (fring.scr != scr || frame_no - fring.at > 3) { fring.x = x; fring.y = y; fring.w = w; fring.h = h; fring.scr = scr; }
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
static vita2d_texture *ui_icon(const char *name);
static void heart(float cx, float cy, float s, unsigned c) {
  DRAW_GUARD(cx, cy, s);
  // (the icon's filled heart, scaled: one quad, not two circles and a dozen one-pixel lines)
  vita2d_texture *hf = s > 9 ? ui_icon("heart_big") : NULL; // (a big one: drawn from a big picture, crisp)
  if (hf) { float sc = s * 2.3f / vita2d_texture_get_width(hf); vita2d_draw_texture_tint_scale(hf, cx - s * 1.15f, cy - s * 1.15f, sc, sc, c); return; }
  hf = ui_icon("heart_fill");
  if (hf) { float sc = s * 2.3f / vita2d_texture_get_width(hf); vita2d_draw_texture_tint_scale(hf, cx - s * 1.15f, cy - s * 1.1f, sc, sc, c); return; }
  circle(cx - s * 0.5f, cy - s * 0.2f, s * 0.55f, c);
  circle(cx + s * 0.5f, cy - s * 0.2f, s * 0.55f, c);
  for (int i = 0; i < (int)(s * 1.3f); i++) {
    float t = i / (s * 1.3f), half = s * 1.02f * (1 - t);
    vita2d_draw_rectangle(cx - half, cy - s * 0.1f + i, half * 2, 1, c);
  }
}
