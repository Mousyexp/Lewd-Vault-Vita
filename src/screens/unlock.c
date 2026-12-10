// An Untraceable vault's password, and the loading screen.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ----- an Untraceable vault: the password -----
static void draw_locked(void) {
  float cx = W / 2.0f;
  circle(cx, 170, 48, with_alpha(ACC, 60));
  rrect(cx - 22, 160, 44, 36, 6, ACC);
  circle(cx, 158, 16, ACC);
  circle(cx, 158, 9, BG);
  vita2d_draw_rectangle(cx - 9, 158, 18, 4, ACC);
  text_center(cx, 260, TEXT, 26, "This vault is Untraceable");
  text_center(cx, 292, DIM, 17, "Its files stay encrypted on the card. Enter its password to open it.");
  rrect(cx - 140, 330, 280, 52, 26, ACC);
  text_center(cx, 363, RGBA(20, 12, 16, 255), 20, "Enter the password");
  rrect(cx - 140, 396, 280, 44, 22, SURF);
  text_center(cx, 424, DIM, 17, "Another vault");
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
  if (!ime_open && ((in.pressed & SCE_CTRL_CIRCLE) || hit(cx - 140, 396, 280, 44))) { find_vaults(); screen = S_PICK; }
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
static void draw_splash(const char *line, int alpha) {
  make_flask();
  float t = frame_no / 60.0f;
  // (the launch picture's and the LiveArea poster's colours: a deep plum fading to near-black, the
  //  liquid their rose, so moving from one to the other isn't a jump)
  const unsigned SP_TOP = RGBA(64, 26, 50, 255), SP_BOT = RGBA(22, 12, 22, 255), SP_ROSE = RGBA(208, 104, 125, 255), SP_DEEP = RGBA(125, 48, 84, 255);
  unsigned keep_acc = ACC, keep_text = TEXT; ACC = SP_ROSE; TEXT = RGBA(255, 226, 234, 255); // (everything on it in those colours, the bar too)
  vita2d_draw_rectangle(0, 0, W, H, with_alpha(SP_BOT, alpha));
  grad(0, 0, W, H, SP_TOP, alpha, 0, 0);
  // the heart comes in (rising, a little spring), then beats now and then, softly
  float in_t = fminf(1.0f, frame_no / 30.0f);
  float spring = 1.0f - expf(-5.0f * in_t) * cosf(7.0f * in_t);
  // (the heart, the pill and the line together, centred down the screen)
  float ox = W / 2.0f - FL_W / 2.0f, oy = 74 + (1 - spring) * 30;
  int fa = (int)(alpha * fminf(1, in_t * 1.6f));
  // (how far along: the bar and, with the icon, how full it is. It eases towards full while the vault
  //  opens, and goes all the way once it's open)
  static float shown_f;
  { float target = alpha < 255 ? 1.0f : 0.92f * (1 - expf(-t / 1.4f));
    shown_f += (target - shown_f) * (alpha < 255 ? 0.25f : 0.08f); }
  pk_stripes_over(t, with_alpha(SP_ROSE, 9 * alpha / 255)); // (the picker's stripes, barely there)
  if (fl_tex && fl_logo) {
    float cx = ox + FL_W / 2.0f;
    float beat = fmaxf(0, sinf(t * 2.4f)), bs = 1 + 0.015f * beat * beat * beat;
    // (a glow of the rose behind it, breathing)
    for (int g = 4; g >= 1; g--) circle(cx, oy + fl_tip * 0.55f, 90 + g * 18 * bs, with_alpha(SP_ROSE, (int)(fa * (0.05f + 0.03f * beat) / g)));
    // empty: the icon dark, as glass with nothing in it
    vita2d_draw_texture_tint_scale(fl_tex, cx - FL_W * bs / 2, oy + FL_H / 2.0f - FL_H * bs / 2, bs, bs, RGBA(70, 34, 54, fa * 230 / 255));
    // the fill: the icon in its own colours below the wave, a darker wave just behind it
    float span = fl_tip - fl_top_y, level = fl_tip - span * (0.08f + 0.92f * shown_f);
    float tilt = 0.06f * sinf(t * 1.7f);
    for (int x = 0; x < FL_W; x++) {
      if (fl_in_top[x] < 0) continue;
      float wb = level - 6 + 5 * sinf(0.040f * x - t * 2.6f + 1.3f) + tilt * 0.7f * (x - FL_W / 2.0f);
      float wf = level + 6 * sinf(0.034f * x + t * 3.1f) - tilt * (x - FL_W / 2.0f);
      float tb = fmaxf(0, floorf(wb)), tf = fmaxf(0, floorf(wf));
      float px = cx - FL_W * bs / 2 + x * bs, py = oy + FL_H / 2.0f - FL_H * bs / 2;
      if (tb < tf) vita2d_draw_texture_tint_part_scale(fl_tex, px, py + tb * bs, x, tb, 1, tf - tb, bs, bs, with_alpha(mix_col(SP_DEEP, TEXT, 0.15f), fa));
      if (tf < FL_H) vita2d_draw_texture_tint_part_scale(fl_tex, px, py + tf * bs, x, tf, 1, FL_H - tf, bs, bs, RGBA(255, 255, 255, fa));
      // (the wave's crest, lit)
      if (wf > fl_in_top[x] + 1 && wf < fl_in_bot[x] - 1) vita2d_draw_rectangle(px, py + wf * bs, bs, 1.5f, RGBA(255, 230, 238, fa * 150 / 255));
    }
    // bubbles rising through the filled part
    for (int k = 0; k < 7; k++) {
      float sp = 0.32f + 0.08f * k, ph = fmodf(t * sp + k * 0.37f, 1.0f);
      float bx = cx + sinf(k * 2.1f) * 50 + sinf(t * 2 + k) * 4, by = oy + fl_tip - 20 - ph * (fl_tip - level - 10);
      if (by > oy + level + 6) circle(bx, by, 2.5f + (k % 3), RGBA(255, 255, 255, (int)(fa * 0.35f * sinf(ph * 3.14159f))));
    }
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
  int ta = (int)(alpha * fminf(1.0f, fmaxf(0.0f, (frame_no - 12) / 20.0f)));
  { // the bar: a slim glass track, the fill running from the deep rose to the light pink, a bright
    //  head glowing at its end, a glint sweeping along it now and then
    float pw = 360, ph = 14, px = W / 2.0f - pw / 2, py = oy + FL_H + 26;
    rrect_round(px - 3, py - 3, pw + 6, ph + 6, ph / 2 + 3, with_alpha(SP_ROSE, ta * 30 / 255));
    rrect_round(px, py, pw, ph, ph / 2, RGBA(14, 6, 12, ta * 220 / 255));
    rrect_round(px + 1, py + ph - 2, pw - 2, 1.5f, 0.75f, RGBA(255, 220, 232, ta * 30 / 255));
    float fw = fmaxf(ph, pw * fminf(1, shown_f));
    rrect_round(px, py, fw, ph, ph / 2, with_alpha(SP_ROSE, ta));
    grad(px + ph / 2, py, fw - ph, ph, RGBA(255, 196, 216, 255), 0, ta * 200 / 255, 1); // (lighter towards its head)
    rrect_round(px + 2, py + 1.5f, fw - 4, ph * 0.4f, ph * 0.2f, RGBA(255, 255, 255, ta * 60 / 255));
    float gl = fmodf(t * 0.55f, 1.6f);
    if (gl < 1 && fw > 40) rrect_round(px + 4 + gl * (fw - 30), py + 2, 22, ph - 4, (ph - 4) / 2, RGBA(255, 255, 255, (int)(ta * 0.35f * sinf(gl * 3.14159f))));
    float hx = px + fw - ph / 2, hy = py + ph / 2, hb = 0.5f + 0.5f * sinf(t * 5);
    for (int g = 3; g >= 1; g--) circle(hx, hy, ph / 2 + g * (3 + 2 * hb), RGBA(255, 196, 216, ta * 22 / 255 / g * 2));
    circle(hx, hy, ph / 2 - 1, RGBA(255, 236, 242, ta));
    char pc[8]; snprintf(pc, sizeof pc, "%d%%", (int)(fminf(1, shown_f) * 100 + 0.5f));
    text((int)(px + pw + 14), (int)(py + 12), with_alpha(TEXT, ta * 180 / 255), 15, pc);
  }
  splash_restore_acc = keep_acc; splash_restore_text = keep_text;
  char msg[96];
  snprintf(msg, sizeof msg, "%s", line);
  size_t n = strlen(msg);
  if (n >= 3 && !strcmp(msg + n - 3, "\u2026")) msg[n - 3] = 0;
  int w = text_w(24, msg), dots = (int)(t * 2.5f) % 4;
  float lx = W / 2.0f - (w + 40) / 2.0f, ly = oy + FL_H + 88;
  text((int)lx, (int)ly, with_alpha(TEXT, ta), 24, msg);
  for (int k = 0; k < 3; k++) {
    float on = k < dots ? 1 : 0.25f;
    circle(lx + w + 12 + k * 13, ly - 7, 4.0f, with_alpha(TEXT, (int)(ta * on)));
  }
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
  draw_splash(stage ? "Opening the vault\u2026" : "Checking the password\u2026", 255);
}

static int set_sel, plan_sel;
static int wf_return;      // (wifi.c: the screen to go back to,
static char wf_last[160];  //  and the last file, or why it stopped)
