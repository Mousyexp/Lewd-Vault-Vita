// An Untraceable vault's password, and the loading screen.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ----- an Untraceable vault: the password -----
static unsigned locked_bad; // (a wrong password: since when)
static void draw_locked(void) {
  enum { cx = W / 2 };
  static unsigned seen, at;
  if (fresh(&seen)) at = now_at();
  #define LK_IN(d) cv_out3(run(at + (d), 20))
  const float bad = locked_bad ? 1 - run(locked_bad, 32) : 0, shake = bad > 0 ? sinf((1 - bad) * 20) * 15 * bad * bad : 0;
  { // (a padlock, its shackle coming down shut; a wrong password: it shakes its head)
    const float e = LK_IN(0), up = 11 * (1 - cv_back(run(at + 14, 14)));
    const unsigned c = bad > 0 ? mix_col(ACC, RGBA(255, 86, 96, 255), cv_01(bad * 2)) : ACC;
    GROUP(shake, 16 * (1 - e), 0.8f + 0.2f * cv_back(run(at, 22)), cx, 170, e);
    SOFT(1);
    glow(cx, 172, 84 + 6 * wave(0.045f, 0), with_alpha(c, 60));
    circle(cx, 170, 48, with_alpha(c, 60));
    arc(cx, 158 - up, 12.5f, 3.5f, 0.75f, 1.25f, c);
    rrect_round(cx - 16, 158 - up, 7, 10 + up, 3, c); rrect_round(cx + 9, 158 - up, 7, 10, 3, c);
    rrect(cx - 22, 162, 44, 36, 6, c);
    circle(cx, 177, 4.5f, with_alpha(BG, 230)); rrect_round(cx - 1.75f, 178, 3.5f, 11, 1.7f, with_alpha(BG, 230));
  }
  { const float e = LK_IN(5); GROUP(0, 16 * (1 - e), 1, 0, 0, e); title_center(cx, 260, TEXT, 28, "This vault is Untraceable"); text_center(cx, 292, DIM, 17, "Its files stay encrypted on the card. Enter its password to open it."); }
  for (int b = 0; b < 2; b++) {
    const int y = b ? 396 : 330, h = b ? 44 : 52, down = in.touching && !in.moved && in.down_x >= cx - 140 && in.down_x < cx + 140 && in.down_y >= y && in.down_y < y + h;
    const float e = LK_IN(10 + b * 4);
    GROUP(0, 16 * (1 - e), sink(key_of(49, b, 1), down), cx, y + h / 2, e);
    rrect(cx - 140, y, 280, h, h / 2, b ? SURF : ACC);
    if (!b) sheen(cx - 140, y, 280, h, h / 2, 1, 0.55f, 40);
    text_center(cx, y + h / 2 + (b ? 6 : 7), b ? DIM : RGBA(20, 12, 16, 255), b ? 17 : 20, b ? "Another vault" : "Enter the password");
  }
  #undef LK_IN
#ifdef LV_DEBUG
  // (debug builds only: the emulator's keyboard can't be typed into by a script)
  FILE *dp = fopen(DATA "/debug_password.txt", "r");
  if (dp) {
    if (fgets(password, sizeof password, dp)) { password[strcspn(password, "\r\n")] = 0; screen = S_UNLOCKING; }
    fclose(dp);
    if (screen == S_UNLOCKING) return;
  }
#endif
  if (!ime_open && ((in.pressed & SCE_CTRL_CROSS) || hit(cx - 140, 330, 280, 52))) ime_start(1, "Vault password", "", 1);
  if (!ime_open && ((in.pressed & SCE_CTRL_CIRCLE) || hit(cx - 140, 396, 280, 44))) { find_vaults_soon(0); screen = S_PICK; }
}
// ----- the loading screen: at start (while the vault opens behind it) and while a vault unlocks -----
static vita2d_texture *splash_tex;
static unsigned splash_until = 96; // (frames: at least about a second and a half at start)
// The loading screen: the app's icon itself (splash.png, the logo sized for it by tools/make-logo.py),
// dark and empty at first, filling from the bottom with its own colours as the vault opens, a wave on
// top and a darker one behind it. Without splash.png: a heart drawn as a glass vessel, its liquid (the accent) sloshing, a darker
// wave behind it, bubbles rising through it and drifting up inside, and a line with dots that count.
// Without splash.png, a heart's outline is drawn once into a texture from a distance field instead. The liquid is drawn as one-pixel columns between the wave and the heart's inside, its top
// edge softened, so the whole of it fades out with the screen.
static unsigned mix_col(unsigned a, unsigned b, float t);
static void pill_progress(float x, float y, float w, float h, float f, int a);
#define FL_W 280
#define FL_H 270
#define FL_T 6.0f    // (the outline's thickness: thin, a fifth more than it was)
#define FL_S 200.0f  // (the heart's size: its distance field's unit, in pixels)
#define FL_TIP 246.0f // (the heart's point, in the texture)
#define FL_ROUND 10.0f // (how much rounder than the bare shape: its corners and point softened)
static vita2d_texture *fl_tex;
static short fl_in_top[FL_W], fl_in_bot[FL_W]; // (each column's inside: top and bottom; -1 none)
static float fl_top_y; // (the heart's highest inside point: bubbles fade before it)
// (a heart's distance field, Inigo Quilez's: the point at the origin, the lobes above; < 0 inside)
static float sd_heart(float x, float y) {
  x = fabsf(x);
  if (y + x > 1.0f) { float dx = x - 0.25f, dy = y - 0.75f; return sqrtf(dx * dx + dy * dy) - 0.35355339f; }
  float d1 = x * x + (y - 1.0f) * (y - 1.0f);
  float m = 0.5f * fmaxf(x + y, 0.0f), d2 = (x - m) * (x - m) + (y - m) * (y - m);
  return sqrtf(fminf(d1, d2)) * (x - y > 0 ? 1.0f : -1.0f);
}
// (in the texture's pixels, the heart rounded a little: < 0 inside)
static float fl_shape(float px, float py) {
  float u = (px - FL_W / 2.0f) / FL_S, v = (FL_TIP - py) / FL_S;
  return sd_heart(u, v + FL_ROUND / FL_S * 0.6f) * FL_S - FL_ROUND;
}
static float fl_tip = FL_TIP; // (the inside's lowest point: the liquid's level is measured from it)
static int fl_logo; // (splash.png read: the icon, filled; else the drawn heart)
static void make_flask(void) {
  if (fl_tex) return;
  if (splash_tex && vita2d_texture_get_width(splash_tex) == FL_W && vita2d_texture_get_height(splash_tex) == FL_H) {
    // (the icon: each column's inside is where it's solid)
    fl_tex = splash_tex; fl_logo = 1;
    vita2d_texture_set_filters(fl_tex, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
    const uint8_t *d = vita2d_texture_get_datap(fl_tex);
    unsigned stride = vita2d_texture_get_stride(fl_tex);
    #define FL_A(x, y) d[(y) * stride + (x) * 4 + 3]
    fl_top_y = FL_H; fl_tip = 0;
    for (int x = 0; x < FL_W; x++) {
      int y = 0, t = -1, b = -1;
      while (y < FL_H && FL_A(x, y) < 128) y++;  // (above the heart)
      if (y < FL_H) t = y;
      y = FL_H - 1;
      while (y >= 0 && FL_A(x, y) < 128) y--;
      if (y >= 0) b = y + 1;
      if (t < 0 || b <= t) { fl_in_top[x] = fl_in_bot[x] = -1; continue; }
      fl_in_top[x] = (short)t; fl_in_bot[x] = (short)b;
      if (t < fl_top_y) fl_top_y = t;
      if (b > fl_tip) fl_tip = b;
    }
    #undef FL_A
    return;
  }
  fl_tex = tex_new(FL_W, FL_H);
  if (!fl_tex) return;
  uint8_t *d = vita2d_texture_get_datap(fl_tex);
  unsigned stride = vita2d_texture_get_stride(fl_tex);
  for (int y = 0; y < FL_H; y++)
    for (int x = 0; x < FL_W; x++) {
      float o = fabsf(fl_shape(x + 0.5f, y + 0.5f)) - FL_T / 2; // (the outline: a band along the edge)
      float al = fminf(fmaxf(0.5f - o, 0), 1);
      uint8_t *q = d + y * stride + x * 4;
      q[0] = q[1] = q[2] = 255;
      q[3] = (uint8_t)(al * 255);
    }
  vita2d_texture_set_filters(fl_tex, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  // each column's inside: where the liquid can be (just under the outline's inner edge)
  fl_top_y = FL_H;
  for (int x = 0; x < FL_W; x++) {
    int t = -1, bo = -1;
    for (int y = 0; y < FL_H; y++) {
      if (fl_shape(x + 0.5f, y + 0.5f) < -FL_T / 2 + 1.0f) { if (t < 0) t = y; bo = y + 1; }
    }
    fl_in_top[x] = (short)t; fl_in_bot[x] = (short)bo;
    if (t >= 0 && t < fl_top_y) fl_top_y = t;
  }
}
// (a band of liquid: from the wave down to the heart's inside, column by column; the wave's edge
//  softened with a part-covered pixel above it)
static void fl_liquid(float ox, float oy, float level, float amp, float k, float ph, float tilt, unsigned col) {
  float cx = FL_W / 2.0f;
  unsigned a = (col >> 24) & 255;
  for (int x = 0; x < FL_W; x++) {
    if (fl_in_top[x] < 0) continue;
    float wy = level + amp * sinf(k * x + ph) + tilt * (x - cx);
    float top = fmaxf(wy, fl_in_top[x]), bot = fl_in_bot[x];
    if (top >= bot) continue;
    float ft = floorf(top), cover = 1 - (top - ft);
    if (ft + 1 < bot) vita2d_draw_rectangle(ox + x, oy + ft + 1, 1, bot - ft - 1, col);
    if (top > fl_in_top[x]) vita2d_draw_rectangle(ox + x, oy + ft, 1, 1, with_alpha(col, (int)(a * cover)));
  }
}
static unsigned splash_restore_acc, splash_restore_text;
// The icon, filled: from a wave down to its foot, as one shape (it was a draw for each column, 560 a frame). y0: how high
// it stands; amp, k, ph: the wave; tilt: how much it leans; sc: the icon's size
static float fl_wave(float x, float y0, float amp, float k, float ph, float tilt) { return fminf(FL_H, fmaxf(0, y0 + amp * sinf(k * x + ph) + tilt * (x - FL_W / 2.0f))); }
static void fl_fill(float ox, float oy, float sc, float y0, float amp, float k, float ph, float tilt, unsigned c) {
  enum { STEP = 5, N = FL_W / STEP + 1 };
  vita2d_texture_vertex *v = vita2d_pool_memalign(N * 2 * sizeof *v, 16);
  if (!v) return;
  for (int j = 0; j < N; j++) {
    const float x = j * STEP, y = fl_wave(x, y0, amp, k, ph, tilt);
    v[j * 2] = (vita2d_texture_vertex){ox + x * sc, oy + y * sc, 0.5f, x / FL_W, y / FL_H};
    v[j * 2 + 1] = (vita2d_texture_vertex){ox + x * sc, oy + FL_H * sc, 0.5f, x / FL_W, 1};
  }
  vita2d_draw_array_textured(fl_tex, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, v, N * 2, c);
}
// (and the light on its crest, where that's inside the icon)
static void fl_crest(float ox, float oy, float sc, float y0, float amp, float k, float ph, float tilt, unsigned c) {
  static Rib p[FL_W / 5 + 1];
  int n = 0;
  for (int x = 0; x <= FL_W; x += 5) {
    const int in_ = x < FL_W ? x : FL_W - 1;
    const float y = fl_wave(x, y0, amp, k, ph, tilt), on = fl_in_top[in_] < 0 ? 0 : cv_01((y - fl_in_top[in_] - 1) / 6) * cv_01((fl_in_bot[in_] - 1 - y) / 6);
    if (on > 0) p[n++] = (Rib){ox + x * sc, oy + y * sc, 0, 1, 0.9f * on};
    else if (n > 1) break;
    else n = 0;
  }
  if (n > 1) ribbon(p, n, c);
}
// (the launch picture's and the LiveArea poster's colours: a deep plum fading to near-black, the liquid their rose, so
//  moving from one to the other isn't a jump)
#define SP_TOP RGBA(64, 26, 50, 255)
#define SP_BOT RGBA(22, 12, 22, 255)
#define SP_ROSE RGBA(208, 104, 125, 255)
#define SP_DEEP RGBA(125, 48, 84, 255)
#define SP_TEXT RGBA(255, 226, 234, 255)
static float splash_f; // (how full it is: the bar and, with the icon, the heart)
// Its ground: with the picker's stripes, barely there
static void splash_ground(float a) {
  vita2d_draw_rectangle(0, 0, W, H, with_alpha(SP_BOT, (int)(255 * a)));
  grad(0, 0, W, H, SP_TOP, (int)(255 * a), 0, 0);
  pk_stripes_over(frame_no / 60.0f, with_alpha(SP_ROSE, (int)(9 * a)));
}
// The icon filling up: the middle of its picture at cx, cy, sc times its size
static void splash_heart(float cx, float cy, float sc, float a, float lit) {
  const float t = frame_no / 60.0f, beat = fmaxf(0, sinf(t * 2.4f)), bs = sc * (1 + 0.015f * beat * beat * beat);
  const int fa = (int)(255 * a);
  if (fa <= 0) return;
  const float fx = cx - FL_W * bs / 2, fy = cy - FL_H * bs / 2;
  // (a glow of the rose behind it, breathing)
  glow(cx, cy + (fl_tip * 0.55f - FL_H / 2.0f) * sc, 190 * bs, with_alpha(SP_ROSE, (int)(255 * lit * (0.22f + 0.08f * beat))));
  // empty: the icon dark, as glass with nothing in it
  vita2d_draw_texture_tint_scale(fl_tex, fx, fy, bs, bs, RGBA(70, 34, 54, fa * 230 / 255));
  // the fill: the icon in its own colours below the wave, a darker wave just behind it
  const float level = fl_tip - (fl_tip - fl_top_y) * (0.08f + 0.92f * splash_f), tilt = 0.06f * sinf(t * 1.7f);
  fl_fill(fx, fy, bs, level - 6, 5, 0.040f, 1.3f - t * 2.6f, tilt * 0.7f, with_alpha(mix_col(SP_DEEP, SP_TEXT, 0.15f), fa));
  fl_fill(fx, fy, bs, level, 6, 0.034f, t * 3.1f, -tilt, RGBA(255, 255, 255, fa));
  fl_crest(fx, fy, bs, level, 6, 0.034f, t * 3.1f, -tilt, RGBA(255, 230, 238, fa * 170 / 255));
  // bubbles rising through the filled part
  for (int k = 0; k < 7; k++) {
    const float sp = 0.32f + 0.08f * k, ph = fmodf(t * sp + k * 0.37f, 1.0f);
    const float bx = sinf(k * 2.1f) * 50 + sinf(t * 2 + k) * 4, by = fl_tip - 20 - ph * (fl_tip - level - 10);
    if (by > level + 6) circle(cx + bx * bs, cy + (by - FL_H / 2.0f) * bs, (2.5f + (k % 3)) * bs, RGBA(255, 255, 255, (int)(fa * 0.35f * sinf(ph * 3.14159f))));
  }
}
#define SP_OY 74.0f           // (the heart's picture, the bar and the line together, centred down the screen: its top,
#define SP_BAR_W 360.0f       //  the bar's width
#define SP_BAR_H 14.0f        //  and height,
#define SP_BAR_Y (SP_OY + FL_H + 26) // and top)
// The bar, its top at py: a slim glass track, the fill running from the deep rose to the light pink, a bright head glowing
// at its end, a glint sweeping along it now and then
static void splash_bar(float py, int ta) {
  const float t = frame_no / 60.0f;
  const float pw = SP_BAR_W, ph = SP_BAR_H, px = W / 2.0f - pw / 2;
  rrect_round(px - 3, py - 3, pw + 6, ph + 6, ph / 2 + 3, with_alpha(SP_ROSE, ta * 30 / 255));
  rrect_round(px, py, pw, ph, ph / 2, RGBA(14, 6, 12, ta * 220 / 255));
  rrect_round(px + 1, py + ph - 2, pw - 2, 1.5f, 0.75f, RGBA(255, 220, 232, ta * 30 / 255));
  float fw = fmaxf(ph, pw * fminf(1, splash_f));
  rrect_round(px, py, fw, ph, ph / 2, with_alpha(SP_ROSE, ta));
  grad(px + ph / 2, py, fw - ph, ph, RGBA(255, 196, 216, 255), 0, ta * 200 / 255, 1); // (lighter towards its head)
  sheen(px, py, fw, ph, ph / 2, 0, 0.6f, ta * 90 / 255);
  float gl = fmodf(t * 0.55f, 1.6f);
  if (gl < 1 && fw > 40) rrect_round(px + 4 + gl * (fw - 30), py + 2, 22, ph - 4, (ph - 4) / 2, RGBA(255, 255, 255, (int)(ta * 0.35f * sinf(gl * 3.14159f))));
  float hx = px + fw - ph / 2, hy = py + ph / 2, hb = 0.5f + 0.5f * sinf(t * 5);
  glow(hx, hy, ph / 2 + 12 + 6 * hb, RGBA(255, 196, 216, ta * 150 / 255));
  circle(hx, hy, ph / 2 - 1, RGBA(255, 236, 242, ta));
  }
// (how far along, beside the bar, and the line under it; `by` lower than they rest)
static void splash_words(const char *line, float by, int ta) {
  char pc[8], msg[96];
  if (ta <= 0) return;
  snprintf(pc, sizeof pc, "%d%%", (int)(fminf(1, splash_f) * 100 + 0.5f));
  text(roundf(W / 2.0f + SP_BAR_W / 2 + 14), roundf(SP_BAR_Y + by + 12), with_alpha(SP_TEXT, ta * 180 / 255), 15, pc);
  snprintf(msg, sizeof msg, "%s", line);
  size_t n = strlen(msg);
  if (n >= 3 && !strcmp(msg + n - 3, "\u2026")) msg[n - 3] = 0;
  const int w = text_w(24, msg);
  const float lx = W / 2.0f - (w + 40) / 2.0f, ly = SP_OY + FL_H + 88 + by;
  text(roundf(lx), roundf(ly), with_alpha(SP_TEXT, ta), 24, msg);
  for (int k = 0; k < 3; k++) { // (three dots, each hopping up and lighting in its turn)
    const float on = cv_bump(cv_part(fmodf(frame_no / 60.0f * 0.9f, 1), k * 0.16f, 0.42f + k * 0.16f));
    circle(lx + w + 12 + k * 13, ly - 7 - 5 * on, 4.0f, with_alpha(SP_TEXT, (int)(ta * (0.3f + 0.7f * on))));
  }
}
// (done: the vault is open, the bar goes all the way; the whole of it fades with its group)
static void draw_splash(const char *line, int done) {
  enum { alpha = 255 };
  make_flask();
  live();
  float t = frame_no / 60.0f;
  unsigned keep_acc = ACC, keep_text = TEXT; ACC = SP_ROSE; TEXT = SP_TEXT; // (everything on it in those colours, the bar too)
  splash_ground(1);
  // the heart comes in (rising, a little spring), then beats now and then, softly
  float in_t = fminf(1.0f, frame_no / 30.0f);
  SOFT(1);
  float spring = 1.0f - expf(-5.0f * in_t) * cosf(7.0f * in_t);
  float ox = W / 2.0f - FL_W / 2.0f, oy = SP_OY + (1 - spring) * 30;
  int fa = (int)(alpha * fminf(1, in_t * 1.6f));
  // (how far along: it eases towards full while the vault opens, and goes all the way once it's open)
  { float target = done ? 1.0f : 0.92f * (1 - expf(-t / 1.4f));
    splash_f += (target - splash_f) * ease(done ? 0.25f : 0.08f); }
  if (fl_tex && fl_logo) {
    splash_heart(ox + FL_W / 2.0f, oy + FL_H / 2.0f, 1, fa / 255.0f, fa / 255.0f);
  } else if (fl_tex) {
    // the liquid: a darker wave behind, the accent in front; both slosh, tilting against each other
    float tilt = 0.09f * sinf(t * 1.7f), level = fl_tip - 112 + 4 * sinf(t * 1.1f);
    fl_liquid(ox, oy, level - 7, 6, 0.040f, -t * 2.6f + 1.3f, tilt * 0.7f, with_alpha(SP_DEEP, fa));
    fl_liquid(ox, oy, level, 7, 0.034f, t * 3.1f, -tilt, with_alpha(SP_ROSE, fa));
    float cx = ox + FL_W / 2.0f;
    // bubbles: rising through the liquid (light) ...
    for (int k = 0; k < 7; k++) {
      float sp = 0.32f + 0.08f * k, ph = fmodf(t * sp + k * 0.37f, 1.0f);
      float bx = cx + sinf(k * 2.1f) * 40 + sinf(t * 2 + k) * 4, by = oy + fl_tip - 40 - ph * 70;
      circle(bx, by, 3.5f + (k % 3), with_alpha(mix_col(SP_ROSE, TEXT, 0.45f), (int)(fa * 0.55f * sinf(ph * 3.14159f))));
    }
    // ... and from its top, drifting up inside the heart, fading before its top
    float rise = level - fl_top_y - 26;
    for (int k = 0; k < 5; k++) {
      float sp = 0.38f + 0.07f * k, ph = fmodf(t * sp + k * 0.23f, 1.0f);
      float bx = cx + (k - 2) * 26 + sinf(k * 1.7f + ph * 5) * 7, by = oy + level - 10 - ph * rise;
      circle(bx, by, 5.0f - (k % 2) * 1.5f - ph * 2, with_alpha(SP_ROSE, (int)(fa * (1 - ph) * (1 - ph))));
    }
    // the heart, beating gently: its outline drawn a touch bigger on each beat
    float beat = fmaxf(0, sinf(t * 2.4f)), bs = 1 + 0.015f * beat * beat * beat;
    vita2d_draw_texture_tint_scale(fl_tex, cx - FL_W * bs / 2, oy + FL_H / 2.0f - FL_H * bs / 2, bs, bs, RGBA(255, 196, 216, fa)); // (the logo's light pink)
  } else heart(W / 2.0f, 200, 60, with_alpha(ACC, alpha));
  // a big striped pill under the heart, filling as the vault opens (it eases towards full while it
  //  works, and goes all the way once it's open), and the line under it, larger
  const int ta = (int)(alpha * cv_01(((int)frame_no - 12) / 20.0f));
  splash_bar(oy + FL_H + 26, ta);
  splash_restore_acc = keep_acc; splash_restore_text = keep_text;
  splash_words(line, oy - SP_OY, ta);
  ACC = splash_restore_acc; TEXT = splash_restore_text; // (the app's own colours back)
}

static void spinner(float cx, float cy, float r);
static int pin_was_shown; // (the PIN pad has been on screen: the heart's loading screen isn't shown again)
static void draw_unlocking(int stage) {
  if (pin_was_shown) { // (after the PIN: a quiet ring on the background, not the heart a second time)
    vita2d_draw_rectangle(0, 0, W, H, BG);
    spinner(W / 2, H / 2 - 10, 18);
    text_center(W / 2, H / 2 + 40, DIM, 16, stage ? "Opening the vault\u2026" : "Checking the password\u2026");
    return;
  }
  draw_splash(stage ? "Opening the vault\u2026" : "Checking the password\u2026", 0);
}

static int set_sel, plan_sel;
static int wf_debrid;      // (it was opened for Debrid's key, 2 for TMDB's: the code leads to that part of the page)
static int wf_return;      // (wifi.c: the screen to go back to,
static char wf_last[160];  //  and the last file, or why it stopped)
