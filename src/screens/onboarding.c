// The first start: the welcome cards.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ----- the first start: three cards (the vault, the gestures, Wi-Fi), then the vault list -----
// Lines of text, broken at spaces to fit w; returns the y after the last
static int text_wrap(int x, int y, unsigned c, int size, const char *s, int w, int lh) {
  char line[256];
  int n = 0;
  const char *p = s;
  while (*p) {
    const char *e = p;
    while (*e && *e != ' ' && *e != '\n') e++;
    int wl = (int)(e - p);
    char trial[256];
    snprintf(trial, sizeof trial, "%.*s%s%.*s", n, line, n ? " " : "", wl, p);
    if (n && text_w(size, trial) > w) { line[n] = 0; text(x, y, c, size, line); y += lh; n = 0; snprintf(trial, sizeof trial, "%.*s", wl, p); }
    n = snprintf(line, sizeof line, "%s", trial);
    if (n >= (int)sizeof line) n = sizeof line - 1;
    if (*e == '\n') { line[n] = 0; text(x, y, c, size, line); y += lh; n = 0; }
    p = *e ? e + 1 : e;
  }
  if (n) { line[n] = 0; text(x, y, c, size, line); y += lh; }
  return y;
}
// the three cards' pictures, drawn (no image files): k the card, in the panel at (x, y, w, h)
static void onboard_art(int k, float x, float y, float w, float h) {
  float cx = x + w / 2, cy = y + h / 2, t = frame_no * 0.03f;
  // the panel: the accent's two colours, soft circles floating in it
  rrect(x, y, w, h, 22, with_alpha(ACC, 255));
  grad(x, y, w, h, ACC2, 0, 230, 1);
  grad(x, y + h * 0.4f, w, h * 0.6f, RGBA(0, 0, 0, 255), 0, 90, 0);
  circle(x + w * 0.18f + sinf(t) * 6, y + h * 0.22f, 46, RGBA(255, 255, 255, 26));
  circle(x + w * 0.85f, y + h * 0.8f + cosf(t * 0.8f) * 6, 64, RGBA(255, 255, 255, 20));
  unsigned ink = RGBA(255, 255, 255, 255), shade = RGBA(0, 0, 0, 60);
  if (k == 0) {
    // a vault: three cards fanned, a heart on the front one, a lock on its corner
    for (int c = 2; c >= 0; c--) {
      float ox = (c - 1) * 34, oy = c == 1 ? -10 : 6;
      rrect(cx - 60 + ox + 4, cy - 70 + oy + 6, 120, 150, 16, shade);
      rrect(cx - 60 + ox, cy - 70 + oy, 120, 150, 16, c == 1 ? ink : RGBA(255, 255, 255, 150 + c * 20));
    }
    rrect(cx - 46, cy - 66, 92, 86, 10, with_alpha(ACC, 90));
    circle(cx - 18, cy - 40, 9, RGBA(255, 255, 255, 220));
    heart(cx - 34, cy + 54, 8, ACC);
    rrect(cx - 10, cy + 46, 50, 8, 4, with_alpha(ACC, 120));
    circle(cx + 52, cy - 70, 22, RGBA(20, 12, 16, 230));
    rrect(cx + 44, cy - 72, 16, 13, 3, ink);
    circle(cx + 52, cy - 74, 6, ink);
    circle(cx + 52, cy - 74, 3, RGBA(20, 12, 16, 230));
  } else if (k == 1) {
    // a Vita: its screen with a finger swiping across, and three dots for the three-finger tap
    rrect(cx - 120 + 4, cy - 62 + 6, 240, 124, 40, shade);
    rrect(cx - 120, cy - 62, 240, 124, 40, RGBA(20, 12, 16, 235));
    rrect(cx - 78, cy - 46, 156, 92, 8, with_alpha(ink, 40));
    circle(cx - 100, cy - 10, 8, with_alpha(ink, 90));
    circle(cx + 100, cy - 10, 8, with_alpha(ink, 90));
    float sw = fmodf(t * 30, 90);
    circle(cx - 40 + sw, cy - 8, 13, with_alpha(ink, 230));
    for (int d = 1; d < 4; d++) circle(cx - 40 + sw - d * 12, cy - 8, 6 - d, with_alpha(ink, 90 - d * 20));
    for (int d = 0; d < 3; d++) circle(cx - 28 + d * 28, cy + 26, 7, with_alpha(ink, 160 + 30 * (((int)(t * 2) + d) % 3 == 0)));
  } else {
    // a phone sending to the Vita over Wi-Fi
    rrect(cx - 128 + 3, cy - 64 + 5, 74, 128, 14, shade);
    rrect(cx - 128, cy - 64, 74, 128, 14, ink);
    rrect(cx - 120, cy - 52, 58, 96, 6, with_alpha(ACC, 120));
    rrect(cx + 20 + 4, cy - 40 + 6, 120, 70, 24, shade);
    rrect(cx + 20, cy - 40, 120, 70, 24, RGBA(20, 12, 16, 235));
    rrect(cx + 44, cy - 30, 72, 50, 5, with_alpha(ink, 50));
    // the waves between, moving
    for (int d = 0; d < 3; d++) {
      float p = fmodf(t * 0.6f + d / 3.0f, 1.0f);
      circle(cx - 36 + p * 50, cy - 4, 5, with_alpha(ink, (int)(230 * (1 - p))));
    }
    icon("wifi", cx - 16, cy - 56, ink);
  }
}
// (the first start's animation curves: u 0..1 eased out, and eased out a little past and back)
static float ob_out(float u) { u = fminf(1, fmaxf(0, u)); return 1 - (1 - u) * (1 - u) * (1 - u); }
static float ob_back(float u) { u = fminf(1, fmaxf(0, u)); float v = u - 1; return 1 + 2.7f * v * v * v + 1.7f * v * v; }
// (liquid glass: see-through, the colours behind showing, a bright rim and light from above)
static void ob_glass(float x, float y, float w, float h, float r, int a) {
  rrect_round(x, y + 6, w, h, r, RGBA(0, 0, 0, 40 * a / 255));
  rrect_round(x, y, w, h, r, with_alpha(TEXT, 46 * a / 255));
  rrect_round(x + 1.5f, y + 1.5f, w - 3, h - 3, r - 1.5f, with_alpha(mix_col(SURF, ACC, 0.10f), 200 * a / 255));
  for (int k = 0; k < 4; k++) {
    float hh = (h - 3) * (0.5f - k * 0.11f), lr = fminf(r - 1.5f, hh / 2), in = fmaxf(0, r - 1.5f - lr);
    if (w - 3 - 2 * in < 2 * lr) continue;
    rrect_round(x + 1.5f + in, y + 1.5f, w - 3 - 2 * in, hh, lr, with_alpha(TEXT, 6 * a / 255));
  }
  rrect_round(x + r, y + 1.5f, w - 2 * r, 2, 1, with_alpha(TEXT, 40 * a / 255)); // (the light caught on its top edge)
}
// (an icon in a small glass bubble, bobbing gently; e: how far in it is)
static void ob_bubble(const char *ic, float cx, float cy, float e, int k, int a) {
  float bob = sinf(frame_no * 0.05f + k * 1.3f) * 2.0f, s = 0.6f + 0.4f * ob_back(e);
  float r = 19 * s;
  circle(cx, cy + bob + 3, r, RGBA(0, 0, 0, 40 * a / 255));
  circle(cx, cy + bob, r, with_alpha(mix_col(SURF2, ACC, 0.35f), 235 * a / 255));
  circle(cx, cy + bob - r * 0.35f, r * 0.62f, with_alpha(TEXT, 14 * a / 255));
  icon_pop(ic, cx, cy + bob, s, with_alpha(ACC, a)); // (sharp once it has landed)
}
// (the first start's switch: the knob on a spring, a little past and back)
static void ob_switch(float x, float y, int on, float *kp, float *kv, int a) {
  *kv = (*kv + ((on ? 1.0f : 0.0f) - *kp) * 0.09f * ft) * decay(0.74f);
  *kp += *kv * ft;
  const float sw = 50, sh = 28;
  float kpos = fminf(1.12f, fmaxf(-0.12f, *kp)), mix = fminf(1, fmaxf(0, *kp));
  rrect_round(x, y, sw, sh, sh / 2, with_alpha(mix_col(SURF2, ACC, mix), a));
  rrect_round(x + 2, y + 1, sw - 4, sh * 0.45f, sh * 0.22f, with_alpha(TEXT, 18 * a / 255));
  float kx = x + sh / 2 + kpos * (sw - sh), sq = 1 + 0.25f * fabsf(*kv) * 4; // (stretched as it moves: liquid)
  rrect_round(kx - (sh / 2 - 3) * sq, y + 4.5f, (sh - 6) * sq, sh - 6, sh / 2 - 3, RGBA(0, 0, 0, 70 * a / 255));
  rrect_round(kx - (sh / 2 - 3) * sq, y + 3, (sh - 6) * sq, sh - 6, sh / 2 - 3, RGBA(250, 246, 248, a));
  float ck = ob_back(fminf(1, fmaxf(0, (*kp - 0.55f) / 0.45f))); // (on: a check mark pops into the knob)
  if (ck > 0.02f) icon_sc("check", kx, y + sh / 2, 0.62f * ck, with_alpha(ACC, (int)(a * fminf(1, ck))));
}
static void ob_backdrop(float par, int A) { // (the background, slow liquid blobs of the accent's two colours drifting, small lights rising)
  float t = frame_no * 0.016f;
  vita2d_draw_rectangle(0, 0, W, H, BG);
  for (int b = 0; b < 6; b++) {
    float px = -par * (30 + b * 14);
    float bx = W * (0.12f + 0.16f * b) + sinf(t * (0.5f + b * 0.11f) + b * 2.1f) * 70 + px;
    float bY = H * (b % 2 ? 0.72f : 0.28f) + cosf(t * (0.42f + b * 0.07f) + b) * 60;
    float r = 120 + 40 * sinf(t * 0.6f + b * 1.7f) + (b % 3) * 30;
    unsigned c = b % 2 ? ACC2 : ACC;
    circle(bx, bY, r, with_alpha(c, 34 * A / 255));
    circle(bx + 10, bY - 8, r * 0.6f, with_alpha(c, 30 * A / 255));
  }
  for (int k = 0; k < 18; k++) { // (small lights rising, twinkling)
    float ph = fmodf(t * (0.05f + (k % 5) * 0.012f) + k * 0.137f, 1.0f);
    float sx = fmodf(k * 151.0f - par * 20 * (1 + k % 3), (float)W + 40); if (sx < -20) sx += W + 40;
    float sy = H + 10 - ph * (H + 20), tw = 0.5f + 0.5f * sinf(t * 4 + k);
    circle(sx + sinf(ph * 9 + k) * 8, sy, 1.5f + (k % 3), with_alpha(TEXT, (int)(70 * tw * sinf(ph * 3.14159f) * A / 255)));
  }
}
static unsigned ob_chg_at[5]; // (when each choice last changed: its ripple, its icon's bounce, its value's swap)
static void onb_choose(int m) { // (a choice on the last card changed)
  sfx(SFX_TOGGLE); ob_chg_at[m] = frame_no ? frame_no : 1;
  if (m == 0 && !pin.on && !ime_open) { ime_number = 1; ime_start(12, "A new PIN (4 to 6 digits)", "", 1); }
  if (m == 1) cfg.wfull = !cfg.wfull;
  if (m == 2) { int off = rear_of(0) == 6 /* REAR_OFF (rear.c) */; cfg.rear_l = cfg.rear_r = off ? 2 /* REAR_SCROLL */ : 6 /* REAR_OFF (rear.c) */; }
  if (m == 3) cfg.nodecor = !cfg.nodecor;
  if (m == 4) { cfg.eco = !cfg.eco; apply_power(cfg.eco); apply_theme(); }
  cfg_save();
}
static void draw_onboarding(void) {
  enum { NP = 4 };
  static int page, shown_page = -1, osel = 5;
  static float slide, dot_a, dot_b; // (the page indicator's two ends: the leading one quicker, so it stretches)
  static unsigned page_at, born, leave_at;
  if (!born) born = frame_no ? frame_no : 1;
  if (leave_at) { in.pressed = 0; in.tap = 0; in.touching = 0; } // (going: nothing more taken)
  static const struct { const char *kicker, *kic, *title; } CARDS[NP] = {
    {"WELCOME", "sec_heart", "Your vault"},
    {"HOW IT MOVES", "sec_swipe", "Gestures"},
    {"FROM ANYWHERE", "sec_wifi", "Send from a phone or PC"},
    {"SET UP", "sec_sliders", "A few choices"},
  };
  static const struct { const char *icon, *text; } LINES[3][5] = {
    {{"photos", "Pictures, videos and comics, kept in a folder on the memory card"},
     {"refresh", "The same vault as on the PC and the phones: it moves between them as it is"},
     {"lock", "A PIN can lock it, and a decoy PIN opens a harmless one"},
     {"calc", "Panic: three fingers or SELECT, and a calculator covers it at once"},
     {"chev_r", "Next, pick a vault or start a new one"}},
    {{"swipe", "Swipe across: the next one. Swipe down: close it"},
     {"zoom", "Pinch the Library: bigger or smaller cards"},
     {"tap", "Double tap a video's side: ten seconds back or on"},
     {"eye_off", "Panic: three fingers, or SELECT: the calculator covers it"},
     {"touchpad", "Hold L and R: touch lock"}},
    {{"wifi", "Settings · Wi-Fi transfer shows an address"},
     {"compass", "Open it in a browser on the same Wi-Fi"},
     {"plus", "Drop pictures and videos in: they land in the vault"},
     {"bookmark", "The Browser finds more; Favourites keeps long videos as links"}, {NULL, NULL}},
  };
  // ---- input: a swipe or flick between the cards, the D-pad, the shoulders ----
  static int was_touching;
  if (in.touching) slide -= in.drag_dx / (float)(W - 120);
  else {
    if (was_touching) { if (in.flicked && fabsf(in.fvx) > 6) page += in.fvx < 0 ? 1 : -1; else page = (int)roundf(slide); }
    if (page < 0) page = 0;
    if (page > NP - 1) page = NP - 1;
    slide += (page - slide) * ease(0.16f);
  }
  was_touching = in.touching;
  int done = 0;
  if (page == NP - 1) { // (the choices: ↑↓ through them and the button, ✕ changes one or starts)
    if (in.pressed & SCE_CTRL_UP) { if (osel > 0) { osel--; sfx(SFX_TICK); } else sfx_bump(); }
    if (in.pressed & SCE_CTRL_DOWN) { if (osel < 5) { osel++; sfx(SFX_TICK); } else sfx_bump(); }
    if (in.pressed & SCE_CTRL_CROSS) { if (osel == 5) done = 1; else onb_choose(osel); }
    if (in.pressed & SCE_CTRL_START) done = 1;
  }
  if (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_RTRIGGER | (page < NP - 1 ? SCE_CTRL_CROSS : 0))) {
    if (page < NP - 1) { page++; sfx(SFX_TICK); }
  }
  if ((in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_LTRIGGER | SCE_CTRL_CIRCLE)) && page > 0) { page--; sfx(SFX_TICK); }
  int cur = (int)roundf(slide);
  if (cur != shown_page) { shown_page = cur; page_at = frame_no; if (cur == NP - 1) osel = 5; }
  float t = frame_no * 0.016f, life = ob_out((frame_no - born) / 40.0f); // (the whole screen fading in, once)
  float go = leave_at ? ob_out((frame_no - leave_at) / 22.0f) : 0; // (and out, when started: up and away)
  life *= 1 - go;
  int A = (int)(255 * life);
  // ---- behind: the background, slow liquid blobs of the accent's two colours drifting (moving against the cards) ----
  ob_backdrop(slide, A);
  // ---- the cards ----
  const int cw = W - 100, ch = 410, cy = 24;
  for (int k = 0; k < NP; k++) {
    float off = k - slide;
    float x = W / 2 - cw / 2 + off * (cw + 50);
    if (x > W || x + cw < 0) continue;
    float nr = 1 - fminf(1, fabsf(off)); // (1: the card in view)
    float sc = (0.94f + 0.06f * nr) * (1 + 0.06f * go), sy = cy + (1 - life) * 30 * (go > 0 ? -1 : 1) + (1 - nr) * 14;
    int a = (int)(A * (0.55f + 0.45f * nr));
    float cxw = cw * sc, chh = ch * sc, cx0 = x + (cw - cxw) / 2;
    ob_glass(cx0, sy, cxw, chh, 30, a);
    // (the picture's panel: floating, drifting a little against the card as it slides)
    float pw = cw * 0.42f, bob = sinf(t * 1.6f + k) * 4;
    onboard_art(k, cx0 + 16 - off * 40, sy + 16 + bob, pw, chh - 32);
    rrect_round(cx0 + 16 - off * 40, sy + 16 + bob, pw, (chh - 32) * 0.35f, 22, with_alpha(TEXT, 10)); // (its glass sheen)
    // ---- the words: each piece in, one after another, when the card comes ----
    float tx = cx0 + pw + 44, tw = cxw - pw - 74;
    float age = k == cur ? (frame_no - page_at) : 0;
    #define OB_IN(d) (k == cur ? ob_out((age - (d)) / 16.0f) : nr)
    float e0 = OB_IN(0), e1 = OB_IN(4), e2 = OB_IN(8);
    { // the kicker: an icon and the word, in a glass capsule
      int kw = text_w(13, CARDS[k].kicker) + 50;
      float ky = sy + 34 + (1 - e0) * 14;
      int ka = (int)(a * e0);
      rrect_round(tx, ky, kw, 30, 15, with_alpha(mix_col(SURF2, ACC, 0.3f), 220 * ka / 255));
      rrect_round(tx + 2, ky + 1, kw - 4, 12, 6, with_alpha(TEXT, 14 * ka / 255));
      float beat = powf(fmaxf(0, sinf(t * 2.6f + k)), 8);
      icon_pop(CARDS[k].kic, tx + 18, ky + 15, (1 + 0.15f * beat) * (0.5f + 0.5f * ob_back(e0)), with_alpha(ACC, ka));
      text(tx + 33, ky + 20, with_alpha(ACC, ka), 13, CARDS[k].kicker);
    }
    text(tx - (1 - e1) * 30, sy + 104, with_alpha(TEXT, (int)(a * e1)), 32, CARDS[k].title);
    rrect_round(tx, sy + 118, 8 + 52 * e2, 4, 2, with_alpha(ACC, (int)(a * e2))); // (the stroke under it, drawn out)
    if (k < NP - 1) {
      for (int m = 0; m < 5 && LINES[k][m].icon; m++) {
        int nl = 0; while (nl < 5 && LINES[k][nl].icon) nl++;
        float e = OB_IN(10 + m * 5), ry = sy + 146 + m * (nl == 5 ? 48 : 58);
        int la = (int)(a * fminf(1, e * 1.3f));
        float hl = fmodf((frame_no - page_at) / 70.0f, (float)nl + 1.5f) - m; // (each line in turn, gently lit)
        if (k == cur && hl > 0 && hl < 1 && age > 60) {
          float g = sinf(hl * 3.14159f);
          rrect_round(tx - 4, ry - 2, tw + 4, 40, 20, with_alpha(ACC, (int)(28 * g * la / 255)));
          circle(tx + 20, ry + 18, 19 + 6 * g, with_alpha(ACC, (int)(50 * g * la / 255)));
        }
        ob_bubble(LINES[k][m].icon, tx + 20, ry + 18, e, m, la);
        text_wrap(tx + 52 + (1 - e) * 40, ry + 14, with_alpha(DIM, la), 15, LINES[k][m].text, tw - 52, 19);
      }
    } else { // the choices: a glass row each, an icon, its name and a switch or its value
      static float kp[5], kv[5]; static int kinit;
      int on[5] = {pin.on, cfg.wfull, !(rear_of(0) == 6 && rear_of(1) == 6), !cfg.nodecor && !cfg.eco, cfg.eco};
      if (!kinit) { kinit = 1; for (int m = 0; m < 5; m++) kp[m] = on[m]; }
      static const char *const L[5] = {"PIN lock", "Saves kept as", "Rear touchpad", "Decorations", "Battery saver"};
      static const char *const IC[5] = {"lock", "save", "touchpad", "sparkle", "eco"};
      for (int m = 0; m < 5; m++) {
        float e = OB_IN(10 + m * 5), ry = sy + 132 + m * 54, rx = tx - 6 + (1 - ob_back(e)) * 50;
        int la = (int)(a * fminf(1, e * 1.3f));
        int held = in.touching && !in.moved && in.down_x >= tx - 6 && in.down_x < tx + tw && in.down_y >= ry - 4 && in.down_y < ry + 48;
        float pr = held ? 4 : 0; // (pressed: it sinks in a little)
        ob_glass(rx + pr, ry - 4 + pr / 2, tw + 6 - 2 * pr, 52 - pr, 26 - pr / 2, la);
        float cu = ob_chg_at[m] ? (frame_no - ob_chg_at[m]) / 24.0f : 2; // (just changed: 0..1)
        if (cu < 1) { // (a ripple of the accent spreading from the icon through the row, fading)
          float rw2 = (tw + 6) * ob_out(cu);
          rrect_round(rx, ry - 4, fmaxf(52, rw2), 52, 26, with_alpha(ACC, (int)(70 * (1 - cu) * la / 255)));
          circle(rx + 26, ry + 22, 19 + 22 * ob_out(cu), with_alpha(ACC, (int)(60 * (1 - cu) * la / 255)));
        }
        { float bo = cu < 1 ? sinf(cu * 3.14159f * 2) * (1 - cu) * 0.35f : 0; // (its icon bounces)
          ob_bubble(IC[m], rx + 26, ry + 22 - bo * 10, e * (1 + bo), m, la); }
        text(rx + 54, ry + 28, with_alpha(TEXT, la), 17, L[m]);
        if (m == 1 || m == 2) { // (two words, not on and off: a small glass pill with the value)
          const char *v = m == 1 ? (cfg.wfull ? "Original" : "Vita-sized") : (on[2] ? "Scrolls" : "Off");
          static float vw_now[5];
          int vw = text_w(14, v) + 24;
          if (vw_now[m] < 1) vw_now[m] = vw;
          vw_now[m] += (vw - vw_now[m]) * ease(0.25f); // (the pill grows or shrinks to the new word)
          float pu = cu < 1 ? ob_out(cu * 1.6f) : 1, pop = cu < 1 ? sinf(cu * 3.14159f) * 0.12f : 0;
          float pw2 = vw_now[m] * (1 + pop), ph2 = 28 * (1 + pop * 0.5f), pcx = rx + tw - 8 - vw_now[m] / 2;
          rrect_round(pcx - pw2 / 2, ry + 22 - ph2 / 2, pw2, ph2, ph2 / 2, with_alpha(mix_col(SURF2, ACC, 0.45f + pop * 2), la));
          rrect_round(pcx - pw2 / 2 + 2, ry + 22 - ph2 / 2 + 1, pw2 - 4, ph2 * 0.4f, ph2 * 0.2f, with_alpha(TEXT, 16 * la / 255));
          text_center((int)pcx, (int)(ry + 27 + (1 - pu) * 8), with_alpha(TEXT, (int)(la * pu)), 14, v); // (the new word rises in)
        } else ob_switch(rx + tw - 58, ry + 8, on[m], &kp[m], &kv[m], la);
        if (k == cur && page == NP - 1 && hit((int)tx - 6, (int)ry - 4, (int)tw + 6, 52)) { osel = m; in.tap = 0; onb_choose(m); }
        if (k == cur && osel == m && age > 20) focus_ring(tx - 6, ry - 4, tw + 6, 52);
      }
    }
    #undef OB_IN
  }
  // ---- below: back, the page indicator, the button (all big enough for a thumb: 56 px tall) ----
  int by = cy + ch + 16;
  const float mid = by + 28; // (their middles, in a line)
  float ba = A / 255.0f;
  { // the indicator: a capsule that stretches from dot to dot like a drop, its lead end quicker; a dot tapped goes there
    dot_a += (slide - dot_a) * ease(0.35f);
    dot_b += (slide - dot_b) * ease(0.14f);
    const float gap = 34, x0 = W / 2 - gap * (NP - 1) / 2.0f;
    for (int k = 0; k < NP; k++) circle(x0 + k * gap, mid, 6, with_alpha(TEXT, (int)(60 * ba)));
    float l = fminf(dot_a, dot_b), r = fmaxf(dot_a, dot_b);
    rrect_round(x0 + l * gap - 11, mid - 8, (r - l) * gap + 22, 16, 8, with_alpha(ACC, (int)(255 * ba)));
    rrect_round(x0 + l * gap - 9, mid - 7, (r - l) * gap + 18, 6, 3, with_alpha(TEXT, (int)(50 * ba)));
    for (int k = 0; k < NP; k++) if (hit((int)(x0 + k * gap - gap / 2), by, (int)gap, 56) && k != page) { page = k; sfx(SFX_TICK); in.tap = 0; }
  }
  if (slide > 0.05f) { // back: a glass circle with an arrow, fading in after the first card
    float ea = fminf(1, slide), bxc = 88;
    int held = in.touching && hypotf(in.down_x - bxc, in.down_y - mid) < 36;
    float r = held ? 25 : 28;
    circle(bxc, mid + 3, r, RGBA(0, 0, 0, (int)(40 * ea * ba)));
    circle(bxc, mid, r, with_alpha(TEXT, (int)(46 * ea * ba)));
    circle(bxc, mid, r - 1.5f, with_alpha(mix_col(SURF, ACC, 0.18f), (int)(220 * ea * ba)));
    circle(bxc, mid - r * 0.35f, r * 0.6f, with_alpha(TEXT, (int)(14 * ea * ba)));
    icon_sc("chev_l", bxc - sinf(t * 5) * 1.5f, mid, 1.2f, with_alpha(TEXT, (int)(255 * ea * ba)));
    if (in.tap && hypotf(in.tap_x - bxc, in.tap_y - mid) < 42 && page > 0) { page--; sfx(SFX_TICK); in.tap = 0; }
  } else { // the first card: Skip, a glass capsule
    int sw = text_w(17, "Skip") + 60, sa = (int)(A * (1 - slide));
    int held = in.touching && in.down_x >= 58 && in.down_x < 58 + sw && in.down_y >= by;
    float pr = held ? 3 : 0;
    ob_glass(58 + pr, by + pr / 2, sw - 2 * pr, 56 - pr, 28 - pr / 2, sa);
    text(82, mid + 6, with_alpha(DIM, sa), 17, "Skip");
    icon_sc("chev_r", 58 + sw - 24, mid, 0.85f, with_alpha(DIM, sa));
    if (hit(58, by, sw, 56)) done = 1;
  }
  { // the button: the accent, breathing a glow; its words change as the last card comes, with an icon
    float last = fminf(1, fmaxf(0, slide - (NP - 2)));
    const char *btn = last > 0.5f ? "Get started" : "Next";
    int bw0 = text_w(19, "Next") + 96, bw1 = text_w(19, "Get started") + 96;
    float bw = bw0 + (bw1 - bw0) * ob_out(last);
    int held = in.touching && !in.moved && in.down_x >= W - 60 - bw && in.down_y >= by && in.down_y < by + 56;
    float s = held ? 0.95f : 1, bwh = bw * s, bh = 56 * s, bx = W - 60 - bw + (bw - bwh) / 2, byy = by + (56 - bh) / 2;
    float glow = 0.5f + 0.5f * sinf(t * 3.2f);
    rrect_round(bx - 6, byy - 6, bwh + 12, bh + 12, bh / 2 + 6, with_alpha(ACC, (int)((30 + 40 * glow) * ba)));
    rrect_round(bx, byy + 3, bwh, bh, bh / 2, RGBA(0, 0, 0, (int)(60 * ba)));
    rrect_round(bx, byy, bwh, bh, bh / 2, with_alpha(ACC, (int)(255 * ba)));
    grad(bx + bh / 2, byy, bwh - bh, bh, ACC2, 0, (int)(110 * ba), 1);
    rrect_round(bx + 4, byy + 2, bwh - 8, bh * 0.42f, bh * 0.2f, RGBA(255, 255, 255, (int)(40 * ba))); // (its glass sheen)
    // (a glint running across now and then)
    float gl = fmodf(t * 0.45f, 1.6f);
    if (gl < 1) rrect_round(bx + 10 + gl * (bwh - 40), byy + 3, 20, bh - 6, 10, RGBA(255, 255, 255, (int)(40 * sinf(gl * 3.14159f) * ba)));
    unsigned ink = RGBA(20, 12, 16, (int)(255 * ba));
    text(bx + 30, byy + bh / 2 + 7, ink, 19, btn);
    if (last > 0.5f) icon_sc("check", bx + bwh - 34, byy + bh / 2, 1.05f + 0.1f * glow, ink);
    else icon_sc("chev_r", bx + bwh - 34 + sinf(t * 6) * 2.5f, byy + bh / 2, 1.2f, ink);
    if (page == NP - 1 && osel == 5 && cur == NP - 1) focus_ring(bx - 2, byy - 2, bwh + 4, bh + 4);
    static unsigned rip_at; static float rip_x;
    if (rip_at && frame_no - rip_at < 20) { float u = (frame_no - rip_at) / 20.0f;
      rrect_round(fmaxf(bx, rip_x - 80 * u), byy, fminf(bwh, 160 * u + 10), bh, bh / 2, RGBA(255, 255, 255, (int)(70 * (1 - u) * ba))); }
    if (hit((int)(W - 60 - bw), by, (int)bw, 56)) { in.tap = 0; rip_at = frame_no; rip_x = in.tap_x; if (page == NP - 1) done = 1; else { page++; sfx(SFX_TICK); } }
  }
  if (done && !leave_at) { sfx(SFX_DONE); leave_at = frame_no; }
  if (leave_at && frame_no - leave_at >= 22) { cfg.onboarded = 1; cfg_save(); }
}
