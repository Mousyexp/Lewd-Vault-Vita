// The first start: the welcome cards.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ----- the first start: four steps (the vault, the gestures, Wi-Fi, a few choices), then the vault list -----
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
// The choices the welcome page offers, by id: on the gestures step (double tap, rear touchpad, touch
// lock) and the setup step (PIN, saves, decorations, battery saver)
enum { OC_PIN, OC_SAVES, OC_REAR, OC_DECOR, OC_ECO, OC_DBL, OC_TLOCK, OC_N };
static unsigned ob_chg_at[OC_N]; // (when each last changed: its ripple, its icon's bounce, its value's swap)
static int ob_choice_on(int m) { // (on, for its colour and its switch)
  switch (m) {
    case OC_PIN: return pin.on;
    case OC_SAVES: return cfg.wfull;
    case OC_REAR: return !(rear_of(0) == 6 && rear_of(1) == 6);
    case OC_DECOR: return !cfg.nodecor && !cfg.eco;
    case OC_ECO: return cfg.eco;
    default: return 1; // (double tap and the touch lock: always something)
  }
}
static void onb_choose(int m) { // (one of them changed)
  ob_chg_at[m] = frame_no ? frame_no : 1;
  if (m == OC_PIN && !pin.on && !ime_open) { ime_number = 1; ime_start(12, "A new PIN (4 to 6 digits)", "", 1); }
  if (m == OC_SAVES) cfg.wfull = !cfg.wfull;
  if (m == OC_REAR) { int off = rear_of(0) == 6 /* REAR_OFF (rear.c) */; cfg.rear_l = cfg.rear_r = off ? 2 /* REAR_SCROLL */ : 6 /* REAR_OFF (rear.c) */; }
  if (m == OC_DECOR) cfg.nodecor = !cfg.nodecor;
  if (m == OC_ECO) { cfg.eco = !cfg.eco; apply_power(cfg.eco); apply_theme(); }
  if (m == OC_DBL) cfg.dbltap = !cfg.dbltap;
  if (m == OC_TLOCK) cfg.tlock = ((cfg.tlock & 3) + 1) & 3;
  if (m == OC_DBL || m == OC_TLOCK) sfx(SFX_TOGGLE);
  else sfx_toggle(ob_choice_on(m)); // (turned on: a little higher; off: lower and duller)
  cfg_save();
}
// (the rounded corners on the card's right, put back over what was drawn past them: the accent and the
//  girl are clipped to the card's box, and its corners are cut here, the background painted round them)
static void ob_corner_mask(float x1, float y0, float y1, float r, unsigned bg) {
  for (int i = 0; i < (int)r; i++) {
    float dy = r - i - 0.5f, dx = sqrtf(fmaxf(0, r * r - dy * dy)), cut = r - dx;
    if (cut < 0.5f) continue;
    vita2d_draw_rectangle(x1 - cut, y0 + i, cut, 1, bg);        // (top right)
    vita2d_draw_rectangle(x1 - cut, y1 - 1 - i, cut, 1, bg);    // (bottom right)
  }
}
// A 3D button (the welcome page's): a face standing on its side, with a shadow under it, the light
// caught all the way round its edge and a sheen along its top that follows its corners. Its press, in
// stages: held, the face sinks onto its side and the shadow tightens under it (a low click); let go, it
// springs back up a little past where it rests, flashes, a halo and a ring of light go out from it and
// its icon gives a nudge; then, as that settles, the press counts (1 back, about 8 frames after).
static void ob_btn_kick(ObBtn *b) { // (let go, or ✕ pressed: the release and what follows)
  if (b->fire) return;
  b->rel_at = frame_no ? frame_no : 1;
  b->dv -= 3.2f;
  b->fire = frame_no + 8;
}
static int ob_press3d(ObBtn *b, float x, float y, float w, float h, int style, int a, int focus, float *face_y) {
  const float D = 6, R = h > 60 ? 14 : 9; // (its depth, and its corners: rounded a little, not a pill)
  int live = a > 200;
  int held = live && in.touching && !in.moved && in.down_x >= x && in.down_x < x + w && in.down_y >= y - 4 && in.down_y < y + h + D + 4;
  if (held && !b->was_held) sfx_ex(SFX_TICK, 196, 60, 0, 150); // (pressed in: a low, soft click)
  b->was_held = held;
  float target = held ? D - 1 : 0;
  b->dv = (b->dv + (target - b->d) * 0.34f * ft) * decay(0.68f); // (a spring: back up past its rest, and settling)
  b->d += b->dv * ft;
  if (b->d > D) { b->d = D; b->dv = 0; }
  if (b->d < -3) b->d = -3;
  if (live && hit((int)x, (int)y - 4, (int)w, (int)(h + D + 8))) { in.tap = 0; ob_btn_kick(b); }
  int fired = 0;
  if (b->fire && (int)(frame_no - b->fire) >= 0) { b->fire = 0; fired = 1; }
  float u = b->rel_at ? (frame_no - b->rel_at) / 26.0f : 1;
  if (u >= 1) { b->rel_at = 0; u = 1; }
  unsigned face = style == 1 ? ACC : style == 2 ? mix_col(SURF2, ACC, 0.22f) : mix_col(SURF2, TEXT, 0.07f);
  unsigned side = mix_col(face, RGBA(0, 0, 0, 255), 0.45f);
  unsigned rim = mix_col(face, RGBA(255, 255, 255, 255), style == 1 ? 0.5f : 0.2f);
  float fy = y + b->d; // (the face's top: pushed down while pressed)
  unsigned glow = style == 0 ? TEXT : ACC;
  if (u < 1) { // (released: a halo and a ring of light going out from it, fading)
    float e = ob_out(u), g = 3 + 18 * e;
    rrect_round(x - g, fy - g, w + 2 * g, h + D + 2 * g, R + g, with_alpha(glow, (int)(46 * (1 - u) * a / 255)));
    ring9(x - g, fy - g, w + 2 * g, h + 2 * g, with_alpha(glow, (int)(170 * (1 - u) * (1 - u) * a / 255)));
  }
  float rest = 1 - fmaxf(0, b->d) / D; // (1 standing, 0 pressed flat)
  rrect_round(x + 4 - 3 * rest, y + D + 1 + 4 * rest, w - 8 + 6 * rest, h, R, RGBA(0, 0, 0, (int)((36 + 44 * rest) * a / 255))); // (its shadow)
  rrect_round(x, y + D, w, h, R, with_alpha(side, a));                                    // (its side: the depth)
  rrect_round(x, fy, w, h, R, with_alpha(rim, a));                                        // (the light round its edge)
  rrect_round(x + 1.5f, fy + 1.5f, w - 3, h - 3, R - 1.5f, with_alpha(face, a));           // (its face)
  rrect_round(x + 3, fy + 3, w - 6, fminf(h * 0.44f, 30), R - 3, RGBA(255, 255, 255, (style == 1 ? 40 : 18) * a / 255)); // (the sheen, round its corners)
  grad(x + R, fy + h * 0.56f, w - 2 * R, h * 0.4f, RGBA(0, 0, 0, 255), 0, 30 * a / 255, 0); // (a little darker to its foot)
  if (u < 0.4f) rrect_round(x + 1.5f, fy + 1.5f, w - 3, h - 3, R - 1.5f, RGBA(255, 255, 255, (int)(120 * (1 - u / 0.4f) * a / 255))); // (the flash)
  if (focus) focus_ring(x, fy, w, h + D - b->d);
  if (face_y) *face_y = fy;
  return fired;
}
static int ob_button(ObBtn *b, float x, float y, float w, float h, const char *label, const char *ic, int primary, int a, int focus) {
  float fy;
  int fired = ob_press3d(b, x, y, w, h, primary ? 1 : 0, a, focus, &fy);
  float u = b->rel_at ? (frame_no - b->rel_at) / 26.0f : 1;
  float nudge = u < 1 ? sinf(u * 3.14159f) * 6 : 0; // (its icon: a nudge on the way)
  unsigned ink = primary ? RGBA(20, 12, 16, 255) : TEXT;
  int tw = text_w(18, label);
  float cx = x + w / 2 - (ic ? 12 : 0);
  text((int)(cx - tw / 2.0f), (int)(fy + h / 2 + 6), with_alpha(ink, a), 18, label);
  if (ic) icon_sc(ic, cx + tw / 2.0f + 20 + nudge, fy + h / 2, 0.95f, with_alpha(ink, a));
  return fired;
}
// Confetti of little hearts, burst from a point (Get started on the welcome page): pink shades, each
// thrown out on its own line, slowing, falling a little, turning as it goes and fading. Drawn over
// every screen (main.c), so it keeps going as the welcome page gives way to the next.
#define OB_NCF 64
static struct { float x, y, vx, vy, s, spin; unsigned col; } ob_cf[OB_NCF];
static unsigned ob_cf_at;
static void ob_confetti(float x, float y) {
  static const unsigned C[5] = {RGBA(255, 120, 170, 255), RGBA(255, 170, 200, 255), RGBA(240, 84, 140, 255), RGBA(255, 214, 228, 255), RGBA(214, 80, 130, 255)};
  for (int k = 0; k < OB_NCF; k++) {
    float an = k * 2.39996f + (k % 7) * 0.13f, sp = 4 + (k * 37 % 50) / 7.0f; // (spread round evenly, speeds mixed)
    ob_cf[k].x = x; ob_cf[k].y = y;
    ob_cf[k].vx = cosf(an) * sp; ob_cf[k].vy = sinf(an) * sp - 3;
    ob_cf[k].s = 5 + (k % 5) * 1.6f; ob_cf[k].spin = (k % 2 ? 1 : -1) * (0.04f + (k % 4) * 0.02f);
    ob_cf[k].col = C[k % 5];
  }
  ob_cf_at = frame_no ? frame_no : 1;
}
static void ob_confetti_draw(void) {
  if (!ob_cf_at) return;
  float age = frame_no - ob_cf_at;
  if (age > 90) { ob_cf_at = 0; return; }
  for (int k = 0; k < OB_NCF; k++) {
    ob_cf[k].vx *= powf(0.955f, ft); ob_cf[k].vy = ob_cf[k].vy * powf(0.955f, ft) + 0.16f * ft; // (slowing, then falling)
    ob_cf[k].x += ob_cf[k].vx * ft; ob_cf[k].y += ob_cf[k].vy * ft;
    float life = 1 - age / 90.0f, wob = sinf(age * ob_cf[k].spin * 3 + k); // (a flutter: narrowing and back as it turns)
    float sc = ob_cf[k].s * (0.6f + 0.4f * life);
    heart(ob_cf[k].x + wob * 2, ob_cf[k].y, sc * (0.75f + 0.25f * fabsf(wob)), with_alpha(ob_cf[k].col, (int)(255 * fminf(1, life * 1.6f))));
  }
}
// The first start: one card, in the app's own colours. At its left the words: a kicker in the accent,
// the step's number big beside its title, a few short lines, the steps as a row of circles (done ones
// filled and checked, this one ringed), the 3D buttons (ob_button). At its right, inside the card, the
// accent coming in from its edge and fading out before the words, and one of the girls standing still
// on it (turned to the accent, as everywhere; on the steps with choices, a different one for each one
// the cursor is on, crossfading). They're the page's pictures, not decorations: shown with those off too.
static void draw_onboarding(void) {
  enum { NP = 4 };
  static int page, shown_page = -1, osel = 5;
  static float slide;
  static unsigned page_at, born, leave_at;
  if (!born) born = frame_no ? frame_no : 1;
  if (leave_at) { in.pressed = 0; in.tap = 0; in.touching = 0; } // (going: nothing more taken)
  static const struct { const char *kicker, *kic, *title, *step; int girl; } CARDS[NP] = {
    {"WELCOME", "sec_heart", "Your vault", "Vault", DEC_WINK},
    {"HOW IT MOVES", "sec_swipe", "Gestures", "Moves", DEC_GYM},
    {"FROM ANYWHERE", "sec_wifi", "Over Wi-Fi", "Wi-Fi", DEC_DEVIL},
    {"SET UP", "sec_sliders", "Choices", "Setup", DEC_SHORTS},
  };
  static const struct { const char *icon, *text; } LINES[3][5] = {
    {{"photos", "Pictures, videos and comics, on the memory card"},
     {"refresh", "The same vault as on the PC, kept in sync"},
     {"lock", "A PIN locks it; a decoy PIN opens a harmless one"},
     {NULL, NULL}},
    {{NULL, NULL}}, // (the gestures step: choices, not lines)
    {{"wifi", "Settings · Wi-Fi transfer shows an address"},
     {"compass", "Open it in a browser on the same Wi-Fi"},
     {"plus", "Drop pictures and videos in: they land here"},
     {"bookmark", "The Browser finds more to save"},
     {NULL, NULL}},
  };
  static const int ROWS1[] = {OC_DBL, OC_REAR, OC_TLOCK}, ROWS3[] = {OC_PIN, OC_SAVES, OC_DECOR, OC_ECO};
  static const int GIRLS1[] = {DEC_WINK, DEC_DEVIL, DEC_SHORTS, DEC_GYM}, GIRLS3[] = {DEC_DEVIL, DEC_WINK, DEC_GYM, DEC_WINK, DEC_SHORTS};
  // ---- input: a swipe or flick between the steps, the D-pad, the shoulders ----
  static int was_touching;
  if (in.touching) slide -= in.drag_dx / (float)(W - 120);
  else {
    if (was_touching) { if (in.flicked && fabsf(in.fvx) > 6) page += in.fvx < 0 ? 1 : -1; else page = (int)roundf(slide); }
    if (page < 0) page = 0;
    if (page > NP - 1) page = NP - 1;
    slide += (page - slide) * ease(0.2f);
  }
  if (slide < -0.3f) slide = -0.3f;
  if (slide > NP - 0.7f) slide = NP - 0.7f;
  was_touching = in.touching;
  int done = 0;
  static ObBtn b_next, b_back;
  const int *prow = page == 1 ? ROWS1 : page == NP - 1 ? ROWS3 : NULL; // (this step's choices, if it has any)
  int pn = page == 1 ? 3 : page == NP - 1 ? 4 : 0;
  if (prow && page == shown_page) { // (the choices: up and down through them and the button, X changes one or presses it)
    if (in.pressed & SCE_CTRL_UP) { if (osel > 0) { osel--; sfx(SFX_TICK); } else sfx_bump(); }
    if (in.pressed & SCE_CTRL_DOWN) { if (osel < pn) { osel++; sfx(SFX_TICK); } else sfx_bump(); }
    if (in.pressed & SCE_CTRL_CROSS) { if (osel >= pn) ob_btn_kick(&b_next); else onb_choose(prow[osel]); }
  } else if (in.pressed & SCE_CTRL_CROSS) ob_btn_kick(&b_next); // (✕: the button pressed, as a tap does)
  if ((in.pressed & SCE_CTRL_START) && page == NP - 1) done = 1;
  if (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_RTRIGGER)) {
    if (page < NP - 1) { page++; sfx(SFX_TICK); }
  }
  if ((in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_LTRIGGER | SCE_CTRL_CIRCLE)) && page > 0) { page--; sfx(SFX_TICK); }
  int cur = (int)roundf(slide);
  if (cur < 0) cur = 0;
  if (cur > NP - 1) cur = NP - 1;
  if (cur != shown_page) { shown_page = cur; page_at = frame_no; osel = cur == 1 ? 3 : 4; } // (the cursor on the button)
  const int *rows = cur == 1 ? ROWS1 : cur == NP - 1 ? ROWS3 : NULL;
  int nrows = cur == 1 ? 3 : cur == NP - 1 ? 4 : 0;
  if (osel > nrows) osel = nrows;
  float life = ob_out((frame_no - born) / 30.0f);                  // (the whole screen fading in, once)
  float go = leave_at ? ob_out((frame_no - leave_at) / 22.0f) : 0; // (and out, when started)
  life *= 1 - go;
  int A = (int)(255 * life);
  float age = frame_no - page_at;
  #define OB_IN(d) ob_out((age - (d)) / 14.0f)
  float drift = (cur - slide) * 70; // (the words follow a finger a little as it swipes)
  // ---- behind: the background, and the card ----
  vita2d_draw_rectangle(0, 0, W, H, BG);
  const float cx0 = 28, cy0 = 20 + (1 - life) * 16 * (go > 0 ? -1 : 1), cw = W - 56, ch = H - 40;
  rrect_round(cx0, cy0, cw, ch, 28, with_alpha(SURF, A));
  // ---- its right, inside it: the accent, strongest at its edge, fading out before the words; the girl on it ----
  const float pw = 330, px = cx0 + cw - pw - 12;
  {
    vita2d_set_clip_rectangle((int)cx0, (int)cy0, (int)(cx0 + cw), (int)(cy0 + ch));
    vita2d_enable_clipping();
    grad(px - 90, cy0, 250, ch, ACC, 0, 50 * A / 255, 1);
    grad(px + 160, cy0, cx0 + cw - px - 160, ch, ACC, 50 * A / 255, 150 * A / 255, 1);
    // (which girl: the step's; on a step with choices, the one for the row the cursor is on)
    int want = cur == 1 ? GIRLS1[osel] : cur == NP - 1 ? GIRLS3[osel] : CARDS[cur].girl;
    static int g_cur = -1, g_prev = -1; static unsigned g_at;
    if (want != g_cur) { g_prev = g_cur; g_cur = want; g_at = frame_no; }
    float t = ob_out((frame_no - g_at) / 12.0f); // (a crossfade: the new one in as the last goes; neither moves)
    dec_always = 1; // (not decorations here: with those off too)
    dec_get(DEC_WINK); dec_get(DEC_GYM); dec_get(DEC_DEVIL); dec_get(DEC_SHORTS); // (made ahead: no wait when one's chosen)
    int decor_on = 1;
    float gx = px + pw / 2 + 10, gb = cy0 + ch + 4, gh = ch - 26;
    if (decor_on && g_prev >= 0 && t < 1 && dec_get(g_prev) && A * (1 - t) >= 1) decor_draw(g_prev, gx, gb, gh, -(int)(A * (1 - t)));
    if (decor_on && dec_get(g_cur) && A * t >= 1) decor_draw(g_cur, gx, gb, gh, -(int)(A * t)); // (a negative alpha: still)
    dec_always = 0;
    vita2d_disable_clipping();
    ob_corner_mask(cx0 + cw, cy0, cy0 + ch, 28, BG);
  }
  // ---- its left: the words ----
  const float tx = cx0 + 40 - drift, tw = px - tx - 32 + drift;
  int a0 = (int)(A * OB_IN(0)), a1 = (int)(A * OB_IN(3)), a2 = (int)(A * OB_IN(6));
  { // the kicker: its icon and the word, in the accent
    icon_sc(CARDS[cur].kic, tx + 10, cy0 + 50, 0.9f, with_alpha(ACC, a0));
    text((int)tx + 26, (int)cy0 + 56, with_alpha(ACC, a0), 14, CARDS[cur].kicker);
  }
  { // the step's number, big, and its title beside it, as big
    char num[4]; snprintf(num, sizeof num, "%d", cur + 1);
    int nw = text_w(56, num);
    text((int)tx - 2, (int)cy0 + 128, with_alpha(ACC, a1), 56, num);
    text_fit((int)tx + nw + 18, (int)cy0 + 128, with_alpha(TEXT, a1), 56, CARDS[cur].title, (int)(tw - nw - 18));
  }
  float list_y = cy0 + 160;
  if (!rows) { // the lines: each on a row of its own, its icon in a disc of the accent, the words bright
    for (int m = 0; m < 5 && LINES[cur][m].icon; m++) {
      float e = OB_IN(8 + m * 4), ry = list_y + m * 47;
      int la = (int)(A * e);
      float pop = 0.6f + 0.4f * ob_back(e); // (each icon pops in as its line comes)
      rrect_round(tx - 6, ry - 2, tw + 6, 40, 12, with_alpha(SURF2, la));
      circle(tx + 17, ry + 19, 16 * pop, RGBA(0, 0, 0, 50 * la / 255));
      circle(tx + 17, ry + 18, 16 * pop, with_alpha(ACC, la));
      circle(tx + 17, ry + 13, 9 * pop, RGBA(255, 255, 255, 34 * la / 255)); // (a little light on it)
      icon_sc(LINES[cur][m].icon, tx + 17, ry + 18, 0.9f * pop, RGBA(20, 12, 16, la));
      text_fit((int)(tx + 44 + (1 - e) * 16), (int)ry + 24, with_alpha(TEXT, la), 17, LINES[cur][m].text, (int)tw - 50);
    }
    if (cur == 0) { // the panic button, impossible to miss: a lit card with the SELECT key on it
      float e = OB_IN(22), ry = list_y + 3 * 47 - 3, bh = 50;
      int la = (int)(A * e);
      float pulse = 0.5f + 0.5f * sinf(frame_no * 0.09f);
      rrect_round(tx - 10 - pulse * 2, ry - 4 - pulse * 2, tw + 14 + pulse * 4, bh + 8 + pulse * 4, 18, with_alpha(ACC, (int)(la * (0.18f + 0.22f * pulse))));
      rrect_round(tx - 6, ry, tw + 6, bh, 15, with_alpha(mix_col(SURF2, ACC, 0.28f), la));
      // the key: SELECT, as on the Vita
      float kw = 74, kh = 30, kx = tx + 4, ky = ry + (bh - kh) / 2 + (1 - ob_back(e)) * 6;
      rrect_round(kx, ky + 3, kw, kh, kh / 2, RGBA(0, 0, 0, 90 * la / 255));
      rrect_round(kx, ky, kw, kh, kh / 2, with_alpha(RGBA(34, 26, 32, 255), la));
      rrect_round(kx + 2, ky + 2, kw - 4, kh * 0.45f, kh / 2 - 2, RGBA(255, 255, 255, 26 * la / 255));
      text_center((int)(kx + kw / 2), (int)ky + 21, with_alpha(TEXT, la), 13, "SELECT");
      float wx = kx + kw + 14;
      text((int)wx, (int)ry + 22, with_alpha(ACC, la), 17, "Panic button");
      text((int)wx + text_w(17, "Panic button") + 10, (int)ry + 22, with_alpha(DIM, la), 13, "press it anywhere");
      text_fit((int)wx, (int)ry + 41, with_alpha(TEXT, la), 13, cfg.hide ? "A calculator covers everything \u00b7 SELECT again: back"
                                                                         : "A clock covers everything \u00b7 SELECT again: back", (int)(tx + tw - wx - 6));
    }
  } else { // the choices: a row each, an icon, its name and a switch or its value
    static float kp[OC_N], kv[OC_N]; static int kinit;
    if (!kinit) { kinit = 1; for (int m = 0; m < OC_N; m++) kp[m] = ob_choice_on(m); }
    static const char *const L[OC_N] = {"PIN lock", "Saves kept as", "Rear touchpad", "Decorations", "Battery saver", "Double tap a picture", "Hold L + R: touch lock"};
    static const char *const IC[OC_N] = {"lock", "save", "touchpad", "sparkle", "eco", "tap", "sec_lock"};
    static const unsigned ONC[OC_N] = {RGBA(246, 196, 76, 255), RGBA(110, 196, 255, 255), RGBA(96, 214, 236, 255), RGBA(255, 206, 72, 255), RGBA(92, 206, 112, 255), RGBA(255, 120, 170, 255), RGBA(255, 152, 82, 255)};
    const float RH = cur == 1 ? 46 : 38, RS = cur == 1 ? 54 : 42, rx = tx - 8, rw = tw + 8;
    { // (the cursor: a lit pill behind the row it's on, sliding there on a spring, a bar of the accent at its left)
      static float cy_, cv_, ca_;
      float ty = list_y - 16 + (osel < nrows ? osel : nrows - 1) * RS;
      if (ca_ <= 0.01f) cy_ = ty;
      cv_ = (cv_ + (ty - cy_) * 0.3f * ft) * decay(0.66f); cy_ += cv_ * ft;
      ca_ += ((osel < nrows ? 1.0f : 0.0f) - ca_) * ease(0.25f);
      float st = fminf(6, fabsf(cv_) * 0.5f); // (stretched a little while it moves)
      int ka = (int)(ca_ * A);
      rrect_round(rx - 3, cy_ - 3 - st / 2, rw + 6, RH + 6 + st, RH / 2 + 2, with_alpha(ACC, 40 * ka / 255));
      rrect_round(rx - 1, cy_ + 6 - st / 2, 4, RH - 12 + st, 2, with_alpha(ACC, ka));
    }
    for (int r = 0; r < nrows; r++) {
      int m = rows[r], onm = ob_choice_on(m);
      float e = OB_IN(8 + r * 4), ry = list_y - 16 + r * RS;
      int la = (int)(A * e);
      int held = in.touching && !in.moved && in.down_x >= rx && in.down_x < rx + rw && in.down_y >= ry && in.down_y < ry + RH;
      float cu = ob_chg_at[m] ? (frame_no - ob_chg_at[m]) / 30.0f : 2; // (just changed: 0..1)
      // (stage 1: held, it sinks in; changed, it squeezes and springs back out)
      float sq = held ? 2.5f : cu < 1 ? sinf(fminf(1, cu * 2.5f) * 3.14159f) * 3 * (1 - cu) : 0;
      unsigned col = onm ? ONC[m] : DIM;
      rrect_round(rx + sq, ry + sq * 0.5f, rw - 2 * sq, RH - sq, RH / 2 - sq * 0.5f, with_alpha(held ? mix_col(SURF2, ACC, 0.2f) : SURF2, la));
      // (stage 2: a sweep of its colour across the row, from the icon, fading)
      if (cu < 1) rrect_round(rx + sq, ry + sq * 0.5f, fmaxf(RH, (rw - 2 * sq) * ob_out(cu * 1.4f)), RH - sq, RH / 2, with_alpha(onm ? col : ACC, (int)(70 * (1 - cu) * la / 255)));
      float icx = rx + 22, icy = ry + RH / 2;
      if (cu < 1) { // (stage 3: a ring and a burst of sparks out from the icon, in its new colour)
        float e2 = ob_out(cu);
        circle(icx, icy, 12 + 20 * e2, with_alpha(col, (int)(70 * (1 - cu) * la / 255)));
        circle(icx, icy, 10 + 18 * e2, with_alpha(SURF2, (int)(255 * (1 - cu) * la / 255)));
        for (int q = 0; q < 8; q++) {
          float an = q * 0.785f + 0.39f, d = 8 + 26 * e2;
          circle(icx + cosf(an) * d, icy + sinf(an) * d, 2.6f * (1 - cu), with_alpha(col, (int)(255 * (1 - cu) * la / 255)));
        }
      }
      // (stage 4: its icon pops, past full size and back)
      float ipop = cu < 1 ? 1 + 0.55f * sinf(fminf(1, cu * 1.6f) * 3.14159f) * (1 - cu * 0.6f) : 1;
      icon_sc(IC[m], icx, icy, 0.95f * ipop, with_alpha(col, la)); // (on: its own colour, as in Settings)
      text((int)rx + 46, (int)(ry + RH / 2 + 6), with_alpha(TEXT, la), 17, L[m]);
      if (m == OC_SAVES || m == OC_REAR || m == OC_DBL || m == OC_TLOCK) { // (words, not on and off: a small pill with the value, popping as it changes)
        const char *v = m == OC_SAVES ? (cfg.wfull ? "Original" : "Vita-sized") : m == OC_REAR ? (onm ? "Scrolls" : "Off")
                      : m == OC_DBL ? (cfg.dbltap ? "Hearts it" : "Zooms in") : TL_NAMES[cfg.tlock & 3];
        float vp = cu < 1 ? 1 + 0.18f * sinf(fminf(1, cu * 2) * 3.14159f) : 1;
        int vw = text_w(14, v) + 22;
        float pcx = rx + rw - 8 - vw / 2.0f, pwid = vw * vp, phh = 26 * vp;
        rrect_round(pcx - pwid / 2, ry + RH / 2 - phh / 2, pwid, phh, phh / 2, with_alpha(mix_col(SURF2, ACC, cu < 1 ? 0.4f + 0.4f * (1 - cu) : 0.4f), la));
        text_center((int)pcx, (int)(ry + RH / 2 + 5), with_alpha(TEXT, la), 14, v);
      } else ob_switch(rx + rw - 8 - 50, ry + RH / 2 - 14, onm, &kp[m], &kv[m], la);
      if (page == cur && hit((int)rx, (int)ry, (int)rw, (int)RH)) { if (osel != r) sfx(SFX_TICK); osel = r; in.tap = 0; onb_choose(m); }
    }
    if (cur == 1) { // (under them: where they are later, faint)
      float e = OB_IN(22);
      icon_sc("gear", rx + 22, list_y - 16 + nrows * RS + 14, 0.7f, with_alpha(FAINT, (int)(A * e)));
      text_fit((int)rx + 40, (int)(list_y - 16 + nrows * RS + 19), with_alpha(FAINT, (int)(A * e)), 14, "Swipe down closes a picture \u00b7 pinch the Library to resize", (int)rw - 48);
    }
  }
  // ---- the steps: a circle each with its name under it; done ones filled and checked, this one ringed ----
  {
    float sy = cy0 + ch - 128, gap = 74;
    unsigned ink = RGBA(20, 12, 16, a2);
    for (int k = 0; k < NP; k++) {
      float cx = tx + 16 + k * gap;
      if (k < NP - 1) rrect_round(cx + 16, sy - 1.5f, gap - 32, 3, 1.5f, with_alpha(k < cur ? ACC : SURF2, a2)); // (the line to the next)
      if (k < cur) { circle(cx, sy, 15, with_alpha(ACC, a2)); icon_sc("check", cx, sy, 0.75f, ink); }
      else if (k == cur) { circle(cx, sy, 15, with_alpha(ACC, a2)); circle(cx, sy, 12.5f, with_alpha(SURF, a2)); circle(cx, sy, 6, with_alpha(ACC, a2)); }
      else { circle(cx, sy, 15, with_alpha(SURF2, a2)); }
      text_center((int)cx, (int)sy + 34, with_alpha(k == cur ? TEXT : DIM, a2), 13, CARDS[k].step);
      if (hit((int)(cx - gap / 2), (int)sy - 22, (int)gap, 64) && k != page) { page = k; sfx(SFX_TICK); in.tap = 0; }
    }
  }
  // ---- the buttons: the accent's (Next, Get started) and the grey one beside it (Skip, then Back) ----
  {
    float by = cy0 + ch - 72, bh = 46;
    int last = cur == NP - 1;
    const char *btn = last ? "Get started" : "Next";
    float bw = text_w(18, btn) + 84;
    if (ob_button(&b_next, tx, by, bw, bh, btn, last ? "check" : "chev_r", 1, a2, rows && osel == nrows && page == cur)) {
      if (cur == NP - 1) { done = 1; ob_confetti(tx + bw / 2, by + bh / 2); } else if (page < NP - 1) { page++; sfx(SFX_TICK); }
    }
    const char *ln = cur == 0 ? "Skip" : "Back";
    float lw = text_w(18, ln) + 48;
    if (ob_button(&b_back, tx + bw + 16, by, lw, bh, ln, NULL, 0, a2, 0)) {
      if (cur == 0) done = 1; else if (page > 0) { page--; sfx(SFX_TICK); }
    }
  }
  #undef OB_IN
  if (done && !leave_at) { sfx(SFX_DONE); leave_at = frame_no; }
  if (leave_at && frame_no - leave_at >= 22) { cfg.onboarded = 1; cfg_save(); }
}
