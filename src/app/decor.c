// The little anime girls of the PC and the phones (art/decor, made Vita-sized by tools/make-decor.py
// into app0:decor): standing beside empty screens and peeking from corners, breathing gently, and a
// bounce when one is tapped. Drawn in rose, they're turned to the accent's colour the way the PC turns
// them (CSS hue-rotate's matrix), greys for a grey accent; made again when the accent changes.
// Settings › Decorations turns them off. Compiled inside main.c.
// (gym, wink, devil and shorts: the welcome page's, cut out by tools/make-decor-cutouts.py, a little taller)
enum { DEC_BIKINI, DEC_CORSET, DEC_CROPTOP, DEC_SONICO, DEC_SUIT, DEC_TEARJU, DEC_YORUICHI, DEC_PEACE,
       DEC_GYM, DEC_WINK, DEC_DEVIL, DEC_SHORTS, DEC_N };
static const char *const DEC_FILE[DEC_N] = {"bikini", "corset", "croptop", "sonico", "suit", "tearju", "yoruichi", "peace",
                                           "gym", "wink", "devil", "shorts"};
static vita2d_texture *dec_tex[DEC_N];
static unsigned dec_acc[DEC_N];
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
static LvPixels dec_done_px;
static int dec_done_k = -1, dec_done_fail;
static unsigned dec_done_acc;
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
  pthread_mutex_lock(&dec_mx);
  dec_done_px = px; dec_done_k = k; dec_done_acc = acc; dec_done_fail = fail;
  pthread_mutex_unlock(&dec_mx);
  dec_busy = 0;
  return NULL;
}
static vita2d_texture *dec_get(int k) {
  if (k < 0 || k >= DEC_N || dec_failed[k]) return NULL;
  if (dec_tex[k] && dec_acc[k] == ACC) return dec_tex[k];
  // (one finished: uploaded)
  pthread_mutex_lock(&dec_mx);
  if (dec_done_k >= 0) {
    int dk = dec_done_k; dec_done_k = -1;
    if (dec_done_fail) dec_failed[dk] = 1;
    else { vita2d_texture *t = upload(&dec_done_px); if (dec_tex[dk]) free_later(dec_tex[dk]); dec_tex[dk] = t; dec_acc[dk] = dec_done_acc; }
    free(dec_done_px.rgba); dec_done_px.rgba = NULL;
  }
  pthread_mutex_unlock(&dec_mx);
  if (dec_tex[k] && dec_acc[k] == ACC) return dec_tex[k];
  if (!dec_busy) {
    dec_busy = 1; dec_job_k = k; dec_job_acc = ACC;
    pthread_t th; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 128 * 1024);
    if (pthread_create(&th, &at, dec_main, NULL) == 0) pthread_detach(th); else dec_busy = 0;
  }
  return dec_tex[k]; // (the one made for the accent before, meanwhile, if there is one)
}
// One standing with her feet at (cx, bottom): breathing, a bounce when tapped (a tap on her says 1).
// A negative alpha: still, no breathing, bobbing or bounce.
// h: how tall (her picture's height is 340); clip_y: nothing of her drawn below it (a peek: 0 none).
static int decor_draw(int k, float cx, float bottom, float h, int alpha) {
  if ((cfg.nodecor || cfg.eco) && !dec_always) return 0; // (hidden, or the battery saver on)
  vita2d_texture *t = dec_get(k);
  if (!t) return 0;
  float tw = vita2d_texture_get_width(t), th = vita2d_texture_get_height(t);
  int sheet = k == DEC_PEACE; // (an animation: 25 frames in a 5 x 5 sheet, 70 ms each)
  float fx = 0, fy = 0;
  if (sheet) { int f = (int)(frame_no * 1000 / 60 / 70) % 25; tw /= 5; th /= 5; fx = (f % 5) * tw; fy = (f / 5) * th; }
  float sc = h / th;
  int alpha_in = alpha;
  int still = alpha < 0 || k == DEC_PEACE; // (a negative alpha: drawn still, no breathing, bobbing or bounce; the animated one moves by itself)
  if (alpha < 0) alpha = -alpha;
  float t_s = still ? 0 : frame_no / 60.0f;
  float breath = 1 + 0.012f * sinf(t_s * 1.6f + k);       // (a slow breath: taller and back)
  float bob = still ? 0 : sinf(t_s * 1.1f + k * 1.7f) * 2.5f;
  if (still) breath = 1;
  int frozen = alpha_in < 0; // (drawn still on purpose: no bounce when tapped either)
  float hop = 0, squash = 1;
  if (frozen) dec_bounce_at[k] = 0;
  if (dec_bounce_at[k]) {
    float u = (frame_no - dec_bounce_at[k]) / 36.0f;       // (a hop: up, down, a little squash as she lands)
    if (u >= 1) dec_bounce_at[k] = 0;
    else { hop = sinf(u * 3.14159f) * 26 * (1 - u * 0.3f); squash = 1 + 0.06f * sinf(u * 6.28318f) * (1 - u); }
  }
  float w = tw * sc / squash, hh = th * sc * breath * squash;
  float x = cx - w / 2, y = bottom - hh - hop + bob;
  if (sheet) { // (each frame read a pixel and a half inside its own square: smoothed, the next frame's arm along the
               //  shared edge bled in as a flicker down her right side)
    const float in = 1.5f, sx = w / tw, sy = hh / th;
    vita2d_draw_texture_tint_part_scale(t, x + in * sx, y + in * sy, fx + in, fy + in, tw - 2 * in, th - 2 * in, sx, sy, RGBA(255, 255, 255, alpha));
  }
  else vita2d_draw_texture_tint_scale(t, x, y, w / tw, hh / th, RGBA(255, 255, 255, alpha));
  if (!frozen && in.tap && in.tap_x >= x && in.tap_x < x + w && in.tap_y >= y && in.tap_y < bottom) {
    dec_bounce_at[k] = frame_no ? frame_no : 1;
    sfx(SFX_TICK);
    in.tap = 0;
    return 1;
  }
  return 0;
}
