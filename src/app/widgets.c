// Shared widgets: gradients, spinners, header buttons, the connection light, the stick as a D-pad, pops.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- gradients: one stretched, tinted ramp each (not a rectangle per line) ----------
// ramps[0] alpha 0->255 down, [1] 255->0 down, [2] 0->255 across, [3] 255->0 across (white)
static vita2d_texture *ramps[4];
static void ramps_init(void) {
  for (int k = 0; k < 4; k++) {
    int across = k >= 2;
    ramps[k] = tex_new(across ? 256 : 1, across ? 1 : 256);
    if (!ramps[k]) continue;
    uint32_t *d = vita2d_texture_get_datap(ramps[k]);
    unsigned stride = vita2d_texture_get_stride(ramps[k]) / 4;
    for (int i = 0; i < 256; i++) {
      unsigned a = (k & 1) ? 255 - i : i;
      d[across ? i : i * stride] = RGBA(255, 255, 255, a);
    }
    vita2d_texture_set_filters(ramps[k], SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  }
}
// (x, y, w, h) in col's colour, its alpha going from a0 to a1 (down, or across)
static void grad(float x, float y, float w, float h, unsigned col, int a0, int a1, int across) {
  DRAW_GUARD(x, y, w, h);
  if (!ramps[0]) ramps_init();
  if (a0 < 0) a0 = 0;
  if (a0 > 255) a0 = 255;
  if (a1 < 0) a1 = 0;
  if (a1 > 255) a1 = 255;
  if (w <= 0 || h <= 0 || (a0 == 0 && a1 == 0)) return;
  int up = a0 <= a1;
  vita2d_texture *t = ramps[(across ? 2 : 0) + (up ? 0 : 1)];
  if (!t) return;
  // the part of the ramp from a0 to a1 (on the falling one, 255 - a)
  int p0 = up ? a0 : 255 - a0, p1 = up ? a1 : 255 - a1;
  float span = p1 - p0 < 1 ? 1 : p1 - p0;
  unsigned c = (col & 0x00FFFFFF) | 0xFF000000u;
  if (across) vita2d_draw_texture_tint_part_scale(t, x, y, p0, 0, span, 1, w / span, h, c);
  else vita2d_draw_texture_tint_part_scale(t, x, y, 0, p0, 1, span, w, h / span, c);
}
// A loading circle: eight dots going round (anything that takes a while shows one)
// Eight dots round a ring, the lit one going round: it's the biggest and the brightest, those behind it
// smaller and paler, fading out (the video's loading screen; nothing else with it)
static void dot_ring_part(float cx, float cy, float R, float dr, float f) { // (f of it done: those dots stay lit)
  const float ph = turning(50) * 8; // (once round in 50 frames, under a second)
  SOFT(1);
  for (int i = 0; i < 8; i++) {
    const float d = fmodf(ph - i + 8, 8), lit = cv_01(f * 8 - i); // (how far behind the lit one: 0 is it)
    const float t = d < 7 ? d / 7 : 8 - d, a = fmaxf(1 - t * 0.92f, 0.62f * lit), sz = dr * fmaxf(1 - t * 0.38f, 0.8f * lit); // (each lights up over a moment as its turn comes, and fades over the rest)
    float ang = i * 0.785398f - 1.5708f;
    unsigned c = mix_col(ACC, RGBA(255, 228, 236, 255), t * 0.7f);
    circle(cx + cosf(ang) * R, cy + sinf(ang) * R, sz, with_alpha(c, (int)(255 * a)));
  }
}
static void dot_ring(float cx, float cy, float R, float dr) { dot_ring_part(cx, cy, R, dr, 0); }
// (f of it there: its dots come one after another)
static void spinner_part(float cx, float cy, float r, float f) {
  DRAW_GUARD(cx, cy, r, f);
  const float at = turning(52) * 6.2831853f;
  SOFT(1);
  for (int k = 0; k < 8; k++) {
    const float e = f >= 1 ? 1 : cv_back(cv_01(f * 8 - k)), a = at + k * 0.7853982f;
    if (e > 0) circle(cx + cosf(a) * r, cy + sinf(a) * r, (r * 0.13f + k * r * 0.022f) * e, with_alpha(ACC, 70 + k * 22));
  }
}
static void spinner(float cx, float cy, float r) { spinner_part(cx, cy, r, 1); }
// A header button: a capsule 36 high with an icon (or none) and a label; its width. x is its right edge.
static const char *hpop_ic; static unsigned hpop_at; // (a header button just pressed: it pops, its name rolls in)
static void head_pop(const char *ic) { hpop_ic = ic; hpop_at = now_at(); }
// fixed_w: the width it always has (0: as wide as its label), a label too long for it cut short with
// an ellipsis, so a long name never moves the buttons beside it
static int head_button_w(int right, const char *ic, const char *label, unsigned bg, int fixed_w, int *hit_out) {
  // (the Library's row: 46 tall, a bigger icon; others 40)
  int big = screen == S_LIBRARY, bh = big ? 46 : 40, ts = big ? 17 : 16;
  int pad = ic ? (big ? 58 : 50) : 32;
  int w = fixed_w > 0 ? fixed_w : text_w(ts, label) + pad;
  int x = right - w, y = HDR_Y + (TOP_FULL - bh) / 2 - 8;
  int pressed = in.touching && !in.moved && in.down_x >= x && in.down_x < x + w && in.down_y >= y + 4 && in.down_y < y + bh + 12;
  int popping = ic && hpop_ic && !strcmp(ic, hpop_ic) && frame_no - hpop_at < 40;
  if (popping) { // (a glow of the accent spreading from its edge)
    const float p = run(hpop_at, 34), g = 16 * cv_out3(p);
    SOFT(1);
    rrect_round(x - g, y + 8 - g, w + 2 * g, bh + 2 * g, bh / 2.0f + g, with_alpha(ACC, (int)(110 * (1 - p) * (1 - p))));
  }
  // (under the finger it sinks, let go it springs back, all of it as one)
  GROUP(0, 0, sink(key_of(1, right, w), pressed) * (popping ? pop_sc_at(hpop_at) : 1), x + w / 2.0f, y + 8 + bh / 2.0f, 1);
  if (bg == SURF2) {
    // (a plain one: glass; pressed: sunk a little, darker)
    if (pressed) rrect_round(x + 1, y + 9, w - 2, bh - 2, (bh - 2) / 2.0f, mix_col(SURF2, RGBA(0, 0, 0, 255), 0.25f));
    else glass(x, y + 8, w, bh, 1);
  } else {
    rrect(x, y + 8, w, bh, bh / 2.0f, pressed ? mix_col(bg, RGBA(0, 0, 0, 255), 0.25f) : bg);
    sheen(x, y + 8, w, bh, bh / 2.0f, 1, 0.55f, 24); // (light on a tinted one)
  }
  int cy = y + 8 + bh / 2;
  float roll = 0; int la = 255; // (its name rolling up into place, the icon giving a turn)
  if (popping) { const float p = run(hpop_at, 22); roll = 12 * (1 - cv_out3(p)); la = (int)(255 * cv_out2(p)); }
  float isc = popping ? 1 + 0.25f * cv_bump(cv_out2(run(hpop_at, 26))) : 1;
  SOFT(popping);
  if (ic) { if (big || popping) icon_sc(ic, x + (big ? 25 : 22), cy, (big ? 1.25f : 1) * isc, TEXT); else icon(ic, x + 22, cy, TEXT); }
  int lx = x + (ic ? (big ? 44 : 38) : 16);
  if (fixed_w > 0) text_fit(lx, cy + 6 + roll, with_alpha(TEXT, la), ts, label, w - (lx - x) - 14);
  else text(lx, cy + 6 + roll, with_alpha(TEXT, la), ts, label);
  *hit_out = hit(x, y + 4, w, bh + 8);
  if (*hit_out && ic) head_pop(ic); // (a tap; a button that does the same pops it too, where it's handled)
  return w;
}
static int head_button(int right, const char *ic, const char *label, unsigned bg, int *hit_out) { return head_button_w(right, ic, label, bg, 0, hit_out); }
// (following the scroll: down a little way tucks the header and the bar away, up brings them back)
// (and the chosen one moved by the left stick or the D-pad: at once, whether the page has to scroll for it or not)
static unsigned chrome_led; // (when it last was; 0: a finger or the right stick has it, or it's going back up)
static void chrome_lead(int dir, float max_scroll) {
  if (dir > 0 && max_scroll < 40) return; // (all of it's in sight: nothing to make room for)
  chrome_target = dir > 0;
  chrome_led = now_at();
}
static void chrome_follow(float dscroll, float pos) {
  // (a new target is kept a moment: the page moving as the bar tucks doesn't flip it straight back)
  static unsigned set_at;
  float was = chrome_target;
  if (in.touching || in.bdy) chrome_led = 0;
  if (chrome_led && frame_no - chrome_led < 24) return; // (the page glides after the chosen one, maybe still from the press before)
  if (chrome_led && chrome_target && pos < 40) return;  // (led down and still near the top: it stays away)
  if (pos < 40) chrome_target = 0;
  else if (frame_no - set_at < 8) return; // (short: fast swipes up and down follow at once)
  else if (dscroll > 2.5f) chrome_target = 1;
  else if (dscroll < -2.5f) chrome_target = 0;
  if (chrome_target != was) set_at = frame_no;
}
// The connection's light: green online, red not; a tap says which (and what to do)
static int net_state_cached = -1;
static unsigned net_state_at;
static int online_now(void) {
  if (net_state_cached < 0 || frame_no - net_state_at > 90) { net_state_cached = lv_net_online(); net_state_at = frame_no; }
  return net_state_cached;
}
// The connection's speed, measured when a Wi-Fi button is tapped: about 2 MB from Cloudflare's speed
// test (a thread), timed; the answer as a notice. Only while online, one at a time.
static void ev_notice(const char *ic, unsigned col, const char *fmt, ...);
static char otag_list[40][48], otag_pick[40]; // (your own tags, newest first, and which are picked for a save: screens/own_tags.c)
static int otag_n;
static void otag_load(void), otag_save(void), otag_add(const char *t);
static volatile int speed_state; // 0 idle, 1 measuring, 2 done, 3 failed
static volatile float speed_mbit;
static void *speed_main(void *arg) {
  (void)arg;
  LvHttp *h = lv_http_new();
  uint8_t *b = NULL; size_t n = 0; const char *err = NULL;
  uint64_t t0 = sceKernelGetProcessTimeWide();
  int st = h ? lv_http_get(h, "https://speed.cloudflare.com/__down?bytes=2000000", &b, &n, 3u << 20, NULL, NULL, &err) : -1;
  uint64_t dt = sceKernelGetProcessTimeWide() - t0;
  if (h) lv_http_free(h);
  free(b);
  if (st == 200 && n > 100000 && dt > 0) { speed_mbit = n * 8.0f / (dt / 1e6f) / 1e6f; flag_set(speed_state, 2); } else flag_set(speed_state, 3);
  return NULL;
}
static void speed_tap(int on) {
  sfx(SFX_TICK); net_state_cached = -1;
  if (!on) { say("Offline: turn on Wi-Fi in the Vita's settings (the Library still works)"); return; }
  if (speed_state == 1) { say("Still measuring\u2026"); return; }
  pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 128 * 1024);
  speed_state = 1;
  if (pthread_create(&t, &at, speed_main, NULL) == 0) { pthread_detach(t); say("Online \u00b7 measuring the speed\u2026"); } else { speed_state = 0; say("Online"); }
}
static void speed_poll(void) { // (each frame: the answer, once)
  const int st = flag_get(speed_state);
  if (st == 2) { speed_state = 0; ev_notice("wifi", RGBA(90, 214, 120, 255), "Connection: %.1f Mbit/s (%.1f MB/s)", speed_mbit, speed_mbit / 8); }
  else if (st == 3) { speed_state = 0; ev_notice("wifi", ACC2, "The speed couldn't be measured"); }
}
// The Wi-Fi button's bubble (the Library's and the Browser's): two choices under it, Wi-Fi transfer
// (its own screen, an address to open from a phone or a PC) and the speed test. It takes the input
// before the screen under it does (wm_input, each frame before the screens draw) and is drawn over
// everything (wm_draw, after them).
static unsigned wm_at;
static Spring wm_sp; // (how far open it is, 0 to 1)
static int wm_open_, wm_sel, wm_online;
static float wm_x, wm_y; // (the button's foot, its middle)
static void wm_open(float cx, float foot, int on) {
  if (wm_open_) { wm_open_ = 0; sfx(SFX_CLOSE); return; }
  wm_open_ = 1; wm_at = now_at(); wm_sel = 0; wm_online = on; wm_x = cx; wm_y = foot;
  net_state_cached = -1;
  sfx(SFX_OPEN);
}
enum { WM_W = 340, WM_RH = 56 };
static void wm_box(float *x, float *y) {
  *x = fminf(W - 12 - WM_W, fmaxf(12, wm_x - WM_W / 2.0f));
  *y = wm_y + 10;
}
static void wm_do(int k) {
  wm_open_ = 0;
  if (k == 0) { sfx(SFX_OPEN); wf_return = screen; wf_last[0] = 0; screen = S_WIFI; }
  else speed_tap(wm_online);
}
static void wm_input(void) {
  if (!wm_open_) return;
  if (screen != S_LIBRARY && screen != S_WEB) { wm_open_ = 0; return; }
  float x, y; wm_box(&x, &y);
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) { int k = in.pressed & SCE_CTRL_DOWN ? 1 : 0; if (k == wm_sel) sfx_bump(); else { wm_sel = k; sfx(SFX_TICK); } }
  if (in.pressed & SCE_CTRL_CROSS) wm_do(wm_sel);
  else if (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE)) { wm_open_ = 0; sfx(SFX_CLOSE); }
  else if (in.tap) {
    int k = -1;
    for (int j = 0; j < 2; j++) if (hit((int)x + 8, (int)(y + 8 + j * WM_RH), WM_W - 16, WM_RH)) k = j;
    if (k >= 0) { wm_sel = k; wm_do(k); }
    else { wm_open_ = 0; sfx(SFX_CLOSE); }
  }
  // (nothing else taken while it's up: the screen under it sees no input this frame)
  in.pressed = 0; in.tap = 0; in.touching = 0; in.moved = 0; in.flicked = 0; in.drag_dx = in.drag_dy = 0;
}
// (a glass orb: a deeper rim, the colour, a glow low in it, a gloss on top, the mark white on it)
static void glass_orb(float cx, float cy, float r, unsigned col, const char *ic, float isc, int a) {
  const unsigned white = RGBA(255, 255, 255, 255);
  glow(cx, cy + 3, r * 1.3f, RGBA(0, 0, 0, 150 * a / 255));
  circle(cx, cy, r, with_alpha(mix_col(col, RGBA(0, 0, 0, 255), 0.4f), a));
  circle(cx, cy, r - 1.5f, with_alpha(col, a));
  glow(cx, cy + r * 0.35f, r * 0.65f, with_alpha(mix_col(col, white, 0.5f), 190 * a / 255));
  gloss(cx, cy, r, with_alpha(white, 130 * a / 255));
  glow(cx - r * 0.38f, cy - r * 0.5f, r * 0.26f, with_alpha(white, 220 * a / 255)); // (a glint)
  icon_sc(ic, cx, cy + 1.5f, isc, RGBA(0, 0, 0, 80 * a / 255));
  icon_sc(ic, cx, cy, isc, RGBA(255, 255, 255, a));
}
static void wm_draw(void) {
  if (screen != S_LIBRARY && screen != S_WEB) { wm_open_ = 0; wm_sp = (Spring){0}; return; }
  const float u = spring(&wm_sp, wm_open_, wm_open_ ? 0.27f : 0.36f, wm_open_ ? 0.76f : 1, 0.004f);
  if (u <= 0.004f) return;
  const int a = 255;
  float x, y; wm_box(&x, &y);
  const float sc = 1, w = WM_W, hh = 16 + 2 * WM_RH, bx = x, by = y;
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(90 * cv_01(u))));
  GROUP(0, 0, 0.8f + 0.2f * u, wm_x, y - 9, u * 1.6f); // (growing out of the button, everything in it with it)
  rrect_round(bx, by + 6, w, hh, 20, RGBA(0, 0, 0, 80 * a / 255));
  rrect_round(bx - 1, by - 1, w + 2, hh + 2, 21, with_alpha(mix_col(SURF2, TEXT, 0.12f), a));
  rrect_round(bx, by, w, hh, 20, with_alpha(SURF, a));
  // (its point, up at the button)
  for (int i = 0; i < 9; i++) vita2d_draw_rectangle(wm_x - i, by - 9 + i, 2 * i + 1, 1, with_alpha(SURF, a));
  static const char *const IC[2] = {"sec_wifi", "hourglass"};
  static const char *const T1[2] = {"Transfer over Wi-Fi", "Speed test"};
  const char *t2[2] = {"An address to open on a phone or PC", wm_online ? "How fast this Wi-Fi is" : "Offline: turn Wi-Fi on first"};
  unsigned cols[2] = {RGBA(80, 160, 255, 255), RGBA(70, 200, 110, 255)};
  const float sy_ = follow(key_of(2, 0, 0), wm_sel); // (the chosen one's place, going from one to the other)
  SOFT(sy_ != wm_sel);
  rrect_round(bx + 8, by + 8 + sy_ * WM_RH, w - 16, WM_RH - 4, 16, mix_col(SURF2, ACC, 0.25f));
  for (int j = 0; j < 2; j++) {
    const float e2 = cv_out3(run(wm_at + 2 + j * 4, 18)), ry = by + 8 + j * WM_RH, ra = a;
    GROUP(0, (1 - e2) * -10, 1, 0, 0, e2); // (one after the other)
    float mid = ry + (WM_RH / 2.0f - 2) * sc;
    glass_orb(bx + 36 * sc, mid, 19 * sc, cols[j], IC[j], 0.85f * sc, (int)ra);
    float tx = bx + 64 * sc;
    text(tx, ry + 24, TEXT, 17, T1[j]);
    text_fit(tx, ry + 44, DIM, 13, t2[j], (int)(w - 80));
  }
}
static int online_button(int right) {
  int on = online_now(), x = right - 44, y = HDR_Y + HDR_PAD;
  rrect(x, y + 8, 44, 40, 20, SURF2);
  icon("wifi", x + 22, y + 26, on ? RGBA(90, 214, 120, 255) : RGBA(240, 84, 84, 255));
  circle(x + 22, y + 39, 3, on ? RGBA(90, 214, 120, 255) : RGBA(240, 84, 84, 255));
  if (hit(x, y + 4, 44, 48)) { in.tap = 0; wm_open(x + 22, y + 52, on); }
  return 44;
}

// The left stick as the D-pad: a push is a press, held it repeats (sooner the further it's pushed), so it moves the
// selection as the D-pad does. (Asked again in the same frame, it says the same)
static unsigned stick_dir(void) { // (which way it's pushed: the way it's pushed furthest, if far enough)
  if (fmaxf(fabsf(in.lx), fabsf(in.ly)) <= 0.5f) return 0;
  return fabsf(in.ly) >= fabsf(in.lx) ? (in.ly < 0 ? SCE_CTRL_UP : SCE_CTRL_DOWN) : in.lx < 0 ? SCE_CTRL_LEFT : SCE_CTRL_RIGHT;
}
static unsigned stick_press(void) {
  static unsigned held, next_at;
  const unsigned d = stick_dir();
  if (!d) { held = 0; return 0; }
  float m = fmaxf(fabsf(in.lx), fabsf(in.ly));
  if (d != held) { held = d; next_at = frame_no + 16; return d; }
  if (frame_no >= next_at) { next_at = frame_no + (unsigned)(12 - 8 * (m - 0.5f) * 2); return d; }
  return 0;
}
static unsigned stick_dirs(void) {
  static unsigned at, was;
  if (at == drawn_no && (was || !stick_dir())) return stick_dir() ? was : 0;
  at = drawn_no;
  return was = stick_press();
}
// (the selection scrolled out of sight by a touch or a flick: a D-pad press starts from the first
//  card in view instead of jumping back to it)
static int sel_in_view(const void *grid, int sel, float scroll, float view_h) {
  const Grid *g = grid;
  if (sel < 0 || sel >= g->n) return -1;
  Rect r = g->r[sel];
  if (r.y + r.h > scroll + 4 && r.y < scroll + view_h - 4) return sel;
  // (the first card whose top is in sight)
  for (int k = grid_first(g, scroll); k < g->n; k++) if (g->r[k].y >= scroll - 2) return k;
  return grid_first(g, scroll);
}
// A line with a number in it: when it changes, only the part of it that did rolls over to the new one, up for more
// and down for less. Kept by a key of its own; x is where it begins (align 0), its middle (0.5) or its end (1).
static void roll_text(unsigned key, float x, float y, unsigned col, int size, const char *s, float align) {
  typedef struct { unsigned key, seen, at; int up; char now[96], was[96]; } Roll;
  static Roll r[16];
  int at = -1, old = 0;
  for (int k = 0; k < 16; k++) { if (r[k].seen && r[k].key == key) at = k; if (r[k].seen < r[old].seen) old = k; }
  if (at < 0 || drawn_no - r[at].seen > 2) { if (at < 0) at = old; memset(&r[at], 0, sizeof r[at]); r[at].key = key; snprintf(r[at].now, sizeof r[at].now, "%s", s); }
  Roll *o = &r[at];
  o->seen = drawn_no;
  if (strncmp(o->now, s, sizeof o->now - 1)) { memcpy(o->was, o->now, sizeof o->was); snprintf(o->now, sizeof o->now, "%s", s); o->up = atoi(o->now) >= atoi(o->was) ? 1 : -1; o->at = now_at(); }
  const float u = run(o->at, 15);
  if (u >= 1) { o->at = 0; text((int)x - (int)(text_w(size, s) * align), y, col, size, s); return; }
  const char *n = o->now, *w = o->was;
  size_t nn = strlen(n), nw = strlen(w), p = 0, q = 0; // (p: as many the same from its start; q: from its end; whole letters)
  while (p < nn && p < nw && n[p] == w[p]) p++;
  while (p && ((unsigned char)n[p] & 0xC0) == 0x80) p--;
  while (q < nn - p && q < nw - p && n[nn - 1 - q] == w[nw - 1 - q]) q++;
  while (q && ((unsigned char)n[nn - q] & 0xC0) == 0x80) q--;
  char a[96], b[96], c[96];
  snprintf(a, sizeof a, "%.*s", (int)p, n); snprintf(b, sizeof b, "%.*s", (int)(nn - p - q), n + p); snprintf(c, sizeof c, "%.*s", (int)(nw - p - q), w + p);
  const float e = cv_out3(u), wa = text_w(size, a), wm = cv_mix(text_w(size, c), text_w(size, b), e), lift = size * 0.75f * o->up;
  SOFT(1);
  x -= (wa + wm + text_w(size, n + nn - q)) * align;
  text(x, y, col, size, a);
  { GROUP(0, -lift * e, 1, 0, 0, 1 - e); text(x + wa, y, col, size, c); }
  { GROUP(0, lift * (1 - e), 1, 0, 0, e); text(x + wa, y, col, size, b); }
  text(x + wa + wm, y, col, size, n + nn - q);
}
// A code, its letters popping in one after another since `at`
static void code_text(unsigned at, float x, float y, unsigned col, int size, const char *s) {
  const int n = (int)strlen(s);
  if (run(at, 16 + n * 3) >= 1) { text(x, y, col, size, s); return; }
  SOFT(1);
  for (int k = 0; k < n; k++) { // (letters and digits only: a byte each)
    char c[2] = {s[k], 0};
    const float w = text_w(size, c), u = run(at + (unsigned)(k * 3), 16);
    { GROUP(0, 0, 0.4f + 0.6f * cv_back(u), x + w / 2, y - size * 0.36f, cv_01(u * 2)); text(x, y, col, size, c); }
    x += w;
  }
}
// (a small button pressed: it squeezes in, springs back a little past its size and settles, and a ring
//  of its colour spreads out from it and fades)
static unsigned pop_at[8];
static void pop_hit(int id) { pop_at[id] = now_at(); }
static float pop_sc_at(unsigned at) {
  const float p = run(at, 38);
  if (p >= 1) return 1;
  if (p < 0.15f) return 1 - 0.2f * cv_out2(p / 0.15f);
  float q = p - 0.15f;
  return 1 - 0.2f * expf(-q * 7) * cosf(q * 16);
}
// ---------- a page pulled down past its top ----------
// The loading ring's dots come one by one as it's pulled; far enough, it pops, and let go then, the page is asked for
// again: the ring goes on round, on its way to where it says the page is loading.
#define PULL_FAR 46 // (a finger's 100 pixels: past the top the page follows it less than half as far)
static struct { int armed; unsigned at, let_at; float y; } pull;
static void pop_ring_at(unsigned at, float cx, float cy, float r, unsigned c);
// (pos: the page's scroll; top: where it begins; may: it can be asked for. 1: let go far enough)
static int pull_down(float pos, float top, int may) {
  if (in.touching && may && pos < -1) {
    const float f = cv_01(-pos / PULL_FAR);
    if (f >= 1 && !pull.armed) { pull.armed = 1; pull.at = now_at(); sfx(SFX_TICK); }
    else if (f < 0.85f) pull.armed = 0;
    pull.y = top + 4 - pos / 2;
    if (pull.armed) pop_ring_at(pull.at, W / 2, pull.y, 14, ACC);
    GROUP(0, 0, (0.6f + 0.4f * f) * (pull.armed ? pop_sc_at(pull.at) : 1), W / 2, pull.y, 1);
    spinner_part(W / 2, pull.y, 14, f);
  } else if (!in.touching && pull.armed) { pull.armed = 0; pull.let_at = now_at(); return 1; }
  return 0;
}
static int touch_on(float x, float y, float w, float h) { return in.touching && !in.moved && in.down_x >= x && in.down_x < x + w && in.down_y >= y && in.down_y < y + h; } // (a finger resting on it)
// (what couldn't be had, asked for again: "Try again", its middle at cx; square: \u25a1 presses it too)
static int again_w(void) { return text_w(16, "Try again") + 64; }
static int again_button(float cx, float y, int square) {
  const int bw = again_w(), bx = (int)(cx - bw / 2.0f), by = (int)y;
  GROUP(0, 0, sink(key_of(9, bx, by), touch_on(bx, by, bw, 44)), cx, by + 22, 1);
  rrect_round(bx, by, bw, 44, 22, ACC);
  icon("refresh", bx + 26, by + 22, RGBA(20, 12, 16, 255));
  text(bx + 44, by + 28, RGBA(20, 12, 16, 255), 16, "Try again");
  if (!hit(bx, by, bw, 44) && !(square && (in.pressed & SCE_CTRL_SQUARE))) return 0;
  sfx(SFX_OPEN); in.tap = 0; in.pressed = 0;
  return 1;
}
// (more of a list that couldn't be had: asked for again by itself 10, 20, 40, 80 s later, while its end is on screen)
typedef struct { unsigned at; int tries; } MoreAgain;
static void more_failed(MoreAgain *m, int may) { m->at = may ? now_at() + (600u << (m->tries < 3 ? m->tries : 3)) : 0; m->tries++; }
static int more_due(const MoreAgain *m) { return m->at && (int)(frame_no - m->at) >= 0; }
// (more of a list, at its foot: on its way, or, couldn't be had, tapped to ask again; 1 then. a: how far in it is)
static int more_pill(float a, int failed, const char *why) {
  char l[200];
  if (failed) snprintf(l, sizeof l, "%.120s \u00b7 Try again", why && why[0] ? why : "No answer");
  else snprintf(l, sizeof l, "%s", online_now() ? "Loading more\u2026" : "Waiting for Wi-Fi\u2026");
  const int tw = text_w(14, l), bw = tw + 58 > W - 40 ? W - 40 : tw + 58, bx = W / 2 - bw / 2, by = H - BAR - 40;
  GROUP(0, 24 * (1 - a), failed ? sink(key_of(9, bx, by), touch_on(bx, by - 6, bw, 44)) : 1, W / 2, by + 16, a);
  rrect_round(bx, by, bw, 32, 16, with_alpha(SURF2, 235));
  if (failed) icon_at(icon_find("refresh"), 0, bx + 21, by + 16, 18, ACC); else spinner(bx + 20, by + 16, 8);
  text_fit(bx + 38, by + 21, failed ? TEXT : DIM, 14, l, bw - 50);
  if (!failed || !hit(bx, by - 6, bw, 44)) return 0;
  sfx(SFX_OPEN); in.tap = 0;
  return 1;
}
// (where the page's loading ring is now, on its way to `to`)
static float pull_ring_y(float to) { return follow_from(key_of(24, 1, 1), pull.let_at && frame_no - pull.let_at < 8 ? pull.y : to, to, 0.17f); }
static float pop_sc(int id) { return pop_sc_at(pop_at[id]); }
static void pop_ring_at(unsigned at, float cx, float cy, float r, unsigned c) {
  const float p = run(at, 30), e = cv_out3(p);
  if (p >= 1) return;
  SOFT(1);
  ring(cx, cy, r + 16 * e, 1.6f * (1 - p) + 0.4f, with_alpha(c, (int)(200 * (1 - p))));
  circle(cx, cy, r * (0.6f + 0.4f * e), with_alpha(c, (int)(50 * (1 - p))));
}
static void pop_ring(int id, float cx, float cy, float r, unsigned c) { pop_ring_at(pop_at[id], cx, cy, r, c); }
// (the Library's small round buttons: 42 across in its taller row, pressed in; pressed, they pop)
#define INSET_D 42
static void inset_well(float cx, float cy, float d, unsigned c) {
  circle(cx, cy, d / 2 + 1, RGBA(0, 0, 0, 80));
  circle(cx, cy, d / 2, mix_col(SURF2, RGBA(0, 0, 0, 255), 0.45f));
  shade_box(cx - d / 2 + 0.5f, cy - d / 2 + 0.5f, d - 1, d - 1, d, 0, d * 0.6f, RGBA(0, 0, 0, 100), 0); // (shadow inside its top)
  glow(cx, cy, d * 0.5f, with_alpha(c, 70));                                         // (its colour glowing in it)
}
static int online_inset(int right) {
  int on = online_now(), d = INSET_D, x = right - d, y = HDR_Y + HDR_PAD + 7;
  unsigned c = on ? RGBA(90, 214, 120, 255) : RGBA(240, 84, 84, 255);
  float sc = pop_sc(0), cx = x + d / 2.0f, cy = y + d / 2.0f;
  pop_ring(0, cx, cy, d / 2.0f, c);
  inset_well(cx, cy, d * sc, c);
  { static int mark = -2; if (mark == -2) mark = icon_find("sec_wifi"); icon_at(mark, 0, cx, cy - 1, 30 * sc, c); }
  if (hit(x - 4, y - 6, d + 8, d + 12)) { in.tap = 0; pop_hit(0); wm_open(cx, y + d + 4, on); }
  if (speed_state == 1) { SOFT(1); const float an = turning(42) * 6.2831853f; circle(cx + cosf(an) * 18, cy + sinf(an) * 18, 2.2f, c); } // (measuring: a dot going round)
  return d;
}
// The Library's corner: a quarter circle in the screen's top right, Your stats behind it (its bars),
// and the connection's light on it, green or red, so the corner does both in the room of one button
static int stats_corner(void) {
  const float R = 64; // (the taller row: the corner grows with it)
  int y0 = HDR_Y - 2; // (the header's top: tucked away with it)
  int on = online_now();
  circle(W, y0, R + 2, with_alpha(BG, 200));
  circle(W, y0, R, SURF2);
  // (glossy: a bright rim, a deeper rose body, darker towards the corner, light pooled up its curve)
  circle(W, y0, R - 1, mix_col(mix_col(with_alpha(SURF2, 255), ACC, 0.30f), RGBA(255, 255, 255, 255), 0.16f));
  circle(W, y0, R - 2, mix_col(with_alpha(SURF2, 255), ACC, 0.26f));
  glow(W, y0, R - 4, with_alpha(mix_col(SURF2, BG, 0.5f), 80));
  glow(W - R * 0.58f, y0 + R * 0.24f, R * 0.36f, RGBA(255, 255, 255, 46)); // (the shine)
  (void)on;
  { // (three rounded bars, rising: the stats)
    unsigned ink = mix_col(ACC, RGBA(255, 255, 255, 255), 0.12f);
    float bx0 = W - 36, base = y0 + 36.5f, bw = 6.8f, sp = 9.5f; // (centred on what shows of the corner: higher and to the right of its middle)
    static const float bh[3] = {12, 24, 17.5f};
    for (int k = 0; k < 3; k++) {
      rrect_round(bx0 + k * sp, base - bh[k], bw, bh[k], bw / 2, ink);
      sheen(bx0 + k * sp, base - bh[k], bw, bh[k], bw / 2, 0, 0.7f, 100); // (each bar's gloss)
    }
  }
  // (its own touch: the corner, a little more than drawn)
  if (in.tap && in.tap_x >= W - R - 4 && in.tap_y < y0 + R + 4 && hypotf(W - in.tap_x, in.tap_y - y0) < R + 8) {
    sfx(SFX_OPEN); stats_back = S_LIBRARY; screen = S_STATS; in.tap = 0;
  }
  return (int)R + 2;
}
static int cats_x; // (where the categories' list opens)
static void favs_open(int tab); // (favs.c)
