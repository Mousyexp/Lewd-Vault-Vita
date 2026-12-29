// The little anime girls of the PC and the phones (art/decor, made Vita-sized by tools/make-decor.py
// into app0:decor; the animated one by tools/make-girl.py): standing beside empty screens and peeking from corners, breathing gently, and a
// bounce when one is tapped. Drawn in rose, they're turned to the accent's colour the way the PC turns
// them (CSS hue-rotate's matrix), greys for a grey accent; made again when the accent changes.
// Settings › Decorations turns them off. Compiled inside main.c.
// (gym, wink, devil and shorts: the welcome page's, cut out by tools/make-decor-cutouts.py, a little taller)
enum { DEC_BIKINI, DEC_CORSET, DEC_CROPTOP, DEC_SONICO, DEC_SUIT, DEC_TEARJU, DEC_YORUICHI, DEC_PEACE,
       DEC_GYM, DEC_WINK, DEC_DEVIL, DEC_SHORTS, DEC_N };
static const char *const DEC_FILE[DEC_N] = {"bikini", "corset", "croptop", "sonico", "suit", "tearju", "yoruichi", "peace",
                                           "gym", "wink", "devil", "shorts"};
static vita2d_texture *dec_tex[DEC_N], *dec_was[DEC_N]; // (was: in the accent before, while the new one comes in over it)
static unsigned dec_acc[DEC_N], dec_came[DEC_N], dec_seen[DEC_N]; // (came: when; seen: last)
static unsigned dec_bounce_at[DEC_N];
static int dec_failed[DEC_N];
static int dec_always; // (set while the welcome page draws: its girls aren't decorations, shown with them off too)
// (the accent's hue against rose's, 349°: how far to turn; grey: -1000)
static float dec_turn(unsigned acc) {
  float r = (acc & 255) / 255.f, g = ((acc >> 8) & 255) / 255.f, b = ((acc >> 16) & 255) / 255.f;
  float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b)), d = mx - mn, h = 0;
  if (d > 0) h = mx == r ? fmodf((g - b) / d, 6) : mx == g ? (b - r) / d + 2 : (r - g) / d + 4;
  h = fmodf(h * 60 + 360, 360);
  float l = (mx + mn) / 2, s = d > 0 ? d / (1 - fabsf(2 * l - 1)) : 0;
  if (s < 0.2f) return -1000;
  float t = fmodf(h - 349 + 540, 360) - 180;
  return fabsf(t) < 6 ? 0 : t;
}
static void dec_tint(LvPixels *px, unsigned acc) {
  float t = dec_turn(acc);
  if (t == 0) return;
  float m[9];
  if (t <= -999) { // (grey, as CSS grayscale(1))
    const float g[9] = {0.2126f, 0.7152f, 0.0722f, 0.2126f, 0.7152f, 0.0722f, 0.2126f, 0.7152f, 0.0722f};
    memcpy(m, g, sizeof m);
  } else {
    float a = cosf(t * 3.14159265f / 180), b = sinf(t * 3.14159265f / 180);
    const float h[9] = {0.213f + 0.787f * a - 0.213f * b, 0.715f - 0.715f * a - 0.715f * b, 0.072f - 0.072f * a + 0.928f * b,
                        0.213f - 0.213f * a + 0.143f * b, 0.715f + 0.285f * a + 0.140f * b, 0.072f - 0.072f * a - 0.283f * b,
                        0.213f - 0.213f * a - 0.787f * b, 0.715f - 0.715f * a + 0.715f * b, 0.072f + 0.928f * a + 0.072f * b};
    memcpy(m, h, sizeof m);
  }
  for (size_t i = 0, n = (size_t)px->w * px->h; i < n; i++) {
    uint8_t *p = px->rgba + i * 4;
    if (!p[3]) continue;
    float r = p[0], g = p[1], b = p[2];
    float nr = m[0] * r + m[1] * g + m[2] * b, ng = m[3] * r + m[4] * g + m[5] * b, nb = m[6] * r + m[7] * g + m[8] * b;
    p[0] = (uint8_t)(nr < 0 ? 0 : nr > 255 ? 255 : nr);
    p[1] = (uint8_t)(ng < 0 ? 0 : ng > 255 ? 255 : ng);
    p[2] = (uint8_t)(nb < 0 ? 0 : nb > 255 ? 255 : nb);
  }
}
// (made on a thread: the file read, decoded and turned to the accent there, only the upload here; the
//  first frames go without her rather than the screen stopping for it)
static pthread_mutex_t dec_mx = PTHREAD_MUTEX_INITIALIZER;
static volatile int dec_busy;
static int dec_job_k;
static unsigned dec_job_acc;
static LvPixels dec_done_px; static vita2d_texture *dec_done_t; // (her picture; as a texture already, if there was the memory for it)
static volatile int dec_done_k = -1; static int dec_done_fail;
static unsigned dec_done_acc;
// The animated one: a sheet of 8 x 8 pictures, one for each of the screen's as she swings her arm up to her eye, made at the
// very size she's shown, so that she's drawn pixel for pixel (tools/make-girl.py). Up there for a moment (a quarter less
// than in the GIF she's from: 41 pictures, with the few before and after that are all but the same), then down and at once up again: she slows down at the peace sign only. The sheet comes to rest at its beginning,
// too: the first few pictures, her arm all the way down and all but still, are left out.
enum { PEACE_ACROSS = 8, PEACE_N = 64, PEACE_FIRST = 5, PEACE_W = 111, PEACE_H = 106, PEACE_WAY = 62, PEACE_UP = 32 };
static int peace_now(void) { // (which of them now. She begins as her page comes)
  static unsigned seen, from;
  if (fresh(&seen)) from = now_at();
  const int t = (int)((now_at() - from) % (PEACE_WAY * 2 + PEACE_UP));
  const float u = t < PEACE_WAY ? (float)t / PEACE_WAY : t < PEACE_WAY + PEACE_UP ? 1 : (float)(PEACE_WAY * 2 + PEACE_UP - t) / PEACE_WAY;
  return (int)(PEACE_FIRST + (PEACE_N - 1 - PEACE_FIRST) * u * (1.35f + u * (0.3f - 0.65f * u)) + 0.5f); // (from full speed at 0 to rest at 1)
}
// (stretched out, her arm goes on past the picture's left edge: it runs out softly there, not cut off. Up to the picture where it's
//  all inside)
static void peace_edge(LvPixels *px) {
  enum { SOFT_W = 18, INSIDE = 27 };
  for (int f = 0; f < INSIDE; f++) {
    const int x0 = f % PEACE_ACROSS * (PEACE_W + 2) + 1, y0 = f / PEACE_ACROSS * (PEACE_H + 2) + 1, w = SOFT_W * (INSIDE - f < 6 ? INSIDE - f : 6) / 6;
    if (x0 + PEACE_W > px->w || y0 + PEACE_H > px->h) return;
    for (int y = 0; y < PEACE_H; y++) for (int x = 0; x < w; x++) { uint8_t *p = px->rgba + ((size_t)(y0 + y) * px->w + x0 + x) * 4; p[3] = (uint8_t)(p[3] * cv_soft((x + 0.5f) / w)); }
  }
}
static void *dec_main(void *arg) {
  (void)arg;
  int k = dec_job_k; unsigned acc = dec_job_acc;
  char path[64];
  snprintf(path, sizeof path, "app0:decor/%s.webp", DEC_FILE[k]);
  size_t n = 0;
  uint8_t *b = lv_read_all(path, NULL, &n);
  LvPixels px;
  memset(&px, 0, sizeof px);
  int lim = k == DEC_PEACE ? 1024 : 512;
  int fail = !b || lv_decode(b, n, lim, lim, &px) != 0 || !px.rgba;
  free(b);
  if (!fail) dec_tint(&px, acc);
  if (!fail && k == DEC_PEACE) peace_edge(&px);
  // (three megabytes for the animated one: taken and filled here, not by the drawing thread as her page comes)
  vita2d_texture *t = fail ? NULL : upload(&px);
  if (t) { free(px.rgba); px.rgba = NULL; }
  pthread_mutex_lock(&dec_mx);
  dec_done_t = t;
  dec_done_px = px; dec_done_k = k; dec_done_acc = acc; dec_done_fail = fail;
  pthread_mutex_unlock(&dec_mx);
  dec_busy = 0;
  return NULL;
}
static vita2d_texture *dec_get(int k) {
  if (k < 0 || k >= DEC_N || dec_failed[k]) return NULL;
  dec_seen[k] = frame_no;
  const unsigned acc = acc_goal ? acc_goal : ACC;
  if (dec_tex[k] && dec_acc[k] == acc) return dec_tex[k];
  // (one finished: uploaded)
  if (dec_done_k >= 0 && lock_now(&dec_mx)) {
    int dk = dec_done_k; dec_done_k = -1;
    if (dec_done_fail) dec_failed[dk] = 1;
    else {
      vita2d_texture *t = dec_done_t ? dec_done_t : upload(&dec_done_px);
      dec_done_t = NULL;
      if (dec_was[dk]) free_later(dec_was[dk]);
      dec_was[dk] = dec_tex[dk]; dec_tex[dk] = t; dec_acc[dk] = dec_done_acc; dec_came[dk] = now_at();
    }
    free(dec_done_px.rgba);
    dec_done_px.rgba = NULL;
    pthread_mutex_unlock(&dec_mx);
  }
  if (dec_tex[k] && dec_acc[k] == acc) return dec_tex[k];
  if (!dec_busy && dec_done_k < 0) {
    dec_busy = 1; dec_job_k = k; dec_job_acc = acc;
    if (!aside(dec_main, NULL, 128)) dec_busy = 0;
  }
  return dec_tex[k]; // (the one made for the accent before, meanwhile, if there is one)
}
// (one picture of her, or of her sheet, where each has a pixel of nothing around it: at x, y, sx and sy times its size)
static void dec_pic(vita2d_texture *t, int f, float x, float y, float sx, float sy, float a) {
  const unsigned tint = RGBA(255, 255, 255, (int)(255 * cv_01(a) + 0.5f));
  if (f < 0) { vita2d_draw_texture_tint_scale(t, x, y, sx, sy, tint); return; }
  vita2d_draw_texture_tint_part_scale(t, x, y, f % PEACE_ACROSS * (PEACE_W + 2) + 1, f / PEACE_ACROSS * (PEACE_H + 2) + 1, PEACE_W, PEACE_H, sx, sy, tint);
}
// (six times a second: those not seen for half a minute are let go of; read again when they're wanted)
static void decor_rest(void) {
  for (int k = 0; k < DEC_N; k++) {
    if (!dec_tex[k] || frame_no - dec_seen[k] < 1800) continue;
    free_later(dec_tex[k]); dec_tex[k] = NULL;
    if (dec_was[k]) { free_later(dec_was[k]); dec_was[k] = NULL; }
  }
}
// One standing with her feet at (cx, bottom): breathing, a bounce when tapped (a tap on her says 1).
// A negative alpha: still, no breathing, bobbing or bounce.
// h: how tall (her picture's height is 340); clip_y: nothing of her drawn below it (a peek: 0 none).
static int decor_draw(int k, float cx, float bottom, float h, int alpha) {
  if ((cfg.nodecor || cfg.eco) && !dec_always) return 0; // (hidden, or the battery saver on)
  vita2d_texture *t = dec_get(k);
  if (!t) return 0;
  float tw = vita2d_texture_get_width(t), th = vita2d_texture_get_height(t);
  const int sheet = k == DEC_PEACE; // (an animation)
  const int frozen = alpha < 0, still = frozen || sheet; // (drawn still on purpose, no bounce when tapped either; the animated one moves by itself)
  if (alpha < 0) alpha = -alpha;
  if (sheet) { tw = PEACE_W; th = PEACE_H; }
  const float sc = h / th;
  const float breath = still ? 1 : 1 + 0.012f * wave(1.6f / 60, k); // (a slow breath: taller and back)
  const float bob = still ? 0 : wave(1.1f / 60, k * 1.7f) * 2.5f;
  float hop = 0, squash = 1;
  if (frozen) dec_bounce_at[k] = 0;
  if (dec_bounce_at[k]) {
    const float u = run(dec_bounce_at[k], 36);       // (a hop: up, down, a little squash as she lands)
    if (u >= 1) dec_bounce_at[k] = 0;
    else { hop = sinf(u * 3.14159f) * 26 * (1 - u * 0.3f); squash = 1 + 0.06f * sinf(u * 6.28318f) * (1 - u); }
  }
  const float w = tw * sc / squash, hh = th * sc * breath * squash;
  float x = cx - w / 2, y = bottom - hh - hop + bob;
  if (sheet && !hop) { x = floorf(x + 0.5f); y = floorf(y + 0.5f); } // (pixel for pixel)
  // (come in softly once her picture's read; turned to another accent, over how she was)
  const float in_ = run(dec_came[k], 18), a = alpha / 255.0f;
  if (in_ >= 1 && dec_was[k]) { free_later(dec_was[k]); dec_was[k] = NULL; }
  SOFT(!still);
  for (int j = dec_was[k] ? 0 : 1; j < 2; j++) {
    vita2d_texture *p = j ? t : dec_was[k];
    const float pa = j ? a * cv_soft(in_) : a;
    dec_pic(p, sheet ? peace_now() : -1, x, y, w / tw, hh / th, pa);
  }
  if (!frozen && in.tap && in.tap_x >= x && in.tap_x < x + w && in.tap_y >= y && in.tap_y < bottom) {
    dec_bounce_at[k] = now_at();
    sfx(SFX_TICK);
    in.tap = 0;
    return 1;
  }
  return 0;
}
