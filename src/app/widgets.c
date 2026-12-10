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
static void dot_ring(float cx, float cy, float R, float dr) {
  float ph = frame_no * 0.16f; // (once round in 50 frames, under a second)
  for (int i = 0; i < 8; i++) {
    float d = fmodf(ph - i + 64, 8); // (how far behind the lit one: 0 is it)
    float t = d / 8, a = 1 - t * 0.92f, sz = dr * (1 - t * 0.38f);
    float ang = i * 0.785398f - 1.5708f;
    unsigned c = mix_col(ACC, RGBA(255, 228, 236, 255), t * 0.7f);
    circle(cx + cosf(ang) * R, cy + sinf(ang) * R, sz, with_alpha(c, (int)(255 * a)));
  }
}
static void spinner(float cx, float cy, float r) {
  DRAW_GUARD(cx, cy, r);
  for (int k = 0; k < 8; k++) {
    float a = frame_no * 0.12f + k * 0.785f;
    circle(cx + cosf(a) * r, cy + sinf(a) * r, r * 0.13f + k * r * 0.022f, with_alpha(ACC, 70 + k * 22));
  }
}
// A header button: a capsule 36 high with an icon (or none) and a label; its width. x is its right edge.
static const char *hpop_ic; static unsigned hpop_at; // (a header button just pressed: it pops, its name rolls in)
static void head_pop(const char *ic) { hpop_ic = ic; hpop_at = frame_no ? frame_no : 1; }
// fixed_w: the width it always has (0: as wide as its label), a label too long for it cut short with
// an ellipsis, so a long name never moves the buttons beside it
static int head_button_w(int right, const char *ic, const char *label, unsigned bg, int fixed_w, int *hit_out) {
  // (the Library's row: 46 tall, a bigger icon; others 40)
  int big = screen == S_LIBRARY, bh = big ? 46 : 40, ts = big ? 17 : 16;
  int pad = ic ? (big ? 58 : 50) : 32;
  int w = fixed_w > 0 ? fixed_w : text_w(ts, label) + pad;
  int x = right - w, y = HDR_Y + (TOP_FULL - bh) / 2 - 8;
  int pressed = in.touching && !in.moved && in.down_x >= x && in.down_x < x + w && in.down_y >= y + 4 && in.down_y < y + bh + 12;
  int popping = ic && hpop_ic && !strcmp(ic, hpop_ic) && frame_no - hpop_at < 30;
  float sq = pressed ? 0.96f : popping ? pop_sc_at(hpop_at) : 1; // (pressed: squeezed a little; just pressed: it springs back)
  if (popping) { // (a glow of the accent spreading from its edge)
    float p = (frame_no - hpop_at) / 30.0f, g = 14 * (1 - (1 - p) * (1 - p));
    rrect_round(x - g, y + 8 - g, w + 2 * g, bh + 2 * g, bh / 2.0f + g, with_alpha(ACC, (int)(110 * (1 - p))));
  }
  float bx = x + w * (1 - sq) / 2, bw = w * sq, by = y + 8 + bh * (1 - sq) / 2, bhh = bh * sq;
  if (bg == SURF2) {
    // (a plain one: glass; pressed: sunk a little, darker)
    if (pressed) rrect_round(bx + 1, by + 1, bw - 2, bhh - 2, (bhh - 2) / 2, mix_col(SURF2, RGBA(0, 0, 0, 255), 0.25f));
    else glass(bx, by, bw, bhh, 1);
  } else {
    rrect(bx, by, bw, bhh, bhh / 2, pressed ? mix_col(bg, RGBA(0, 0, 0, 255), 0.25f) : bg);
    rrect_round(bx + 3, by + 1, bw - 6, bhh * 0.4f, bhh * 0.2f, with_alpha(TEXT, 14)); // (a sheen on a tinted one)
  }
  int cy = y + 8 + bh / 2;
  float roll = 0; int la = 255; // (its name rolling up into place, the icon giving a turn)
  if (popping) { float p = fminf(1, (frame_no - hpop_at) / 14.0f); roll = 10 * (1 - p) * (1 - p); la = (int)(255 * p); }
  float isc = popping ? 1 + 0.25f * sinf(fminf(1, (frame_no - hpop_at) / 20.0f) * 3.14159f) : 1;
  if (ic) { if (big || popping) icon_sc(ic, x + (big ? 25 : 22), cy, (big ? 1.25f : 1) * isc, TEXT); else icon(ic, x + 22, cy, TEXT); }
  int lx = x + (ic ? (big ? 44 : 38) : 16);
  if (fixed_w > 0) text_fit(lx, (int)(cy + 6 + roll), with_alpha(TEXT, la), ts, label, w - (lx - x) - 14);
  else text(lx, cy + 6 + roll, with_alpha(TEXT, la), ts, label);
  *hit_out = hit(x, y + 4, w, bh + 8);
  if (*hit_out && ic) head_pop(ic); // (a tap; a button that does the same pops it too, where it's handled)
  return w;
}
static int head_button(int right, const char *ic, const char *label, unsigned bg, int *hit_out) { return head_button_w(right, ic, label, bg, 0, hit_out); }
// (following the scroll: down a little way tucks the header and the bar away, up brings them back)
static void chrome_follow(float dscroll, float pos) {
  // (a new target is kept a moment: the page moving as the bar tucks doesn't flip it straight back)
  static unsigned set_at;
  float was = chrome_target;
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
  if (st == 200 && n > 100000 && dt > 0) { speed_mbit = n * 8.0f / (dt / 1e6f) / 1e6f; speed_state = 2; } else speed_state = 3;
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
  if (speed_state == 2) { speed_state = 0; ev_notice("wifi", RGBA(90, 214, 120, 255), "Connection: %.1f Mbit/s (%.1f MB/s)", speed_mbit, speed_mbit / 8); }
  else if (speed_state == 3) { speed_state = 0; ev_notice("wifi", ACC2, "The speed couldn't be measured"); }
}
// The Wi-Fi button's bubble (the Library's and the Browser's): two choices under it, Wi-Fi transfer
// (its own screen, an address to open from a phone or a PC) and the speed test. It takes the input
// before the screen under it does (wm_input, each frame before the screens draw) and is drawn over
// everything (wm_draw, after them).
static unsigned wm_at, wm_close_at;
static int wm_open_, wm_sel, wm_online;
static float wm_x, wm_y; // (the button's foot, its middle)
static void wm_open(float cx, float foot, int on) {
  if (wm_open_) { wm_open_ = 0; wm_close_at = frame_no; sfx(SFX_CLOSE); return; }
  wm_open_ = 1; wm_at = frame_no ? frame_no : 1; wm_close_at = 0; wm_sel = 0; wm_online = on; wm_x = cx; wm_y = foot;
  net_state_cached = -1;
  sfx(SFX_OPEN);
}
enum { WM_W = 340, WM_RH = 56 };
static void wm_box(float *x, float *y) {
  *x = fminf(W - 12 - WM_W, fmaxf(12, wm_x - WM_W / 2.0f));
  *y = wm_y + 10;
}
static void wm_do(int k) {
  wm_open_ = 0; wm_close_at = frame_no;
  if (k == 0) { sfx(SFX_OPEN); wf_return = screen; wf_last[0] = 0; screen = S_WIFI; }
  else speed_tap(wm_online);
}
static void wm_input(void) {
  if (!wm_open_) return;
  if (screen != S_LIBRARY && screen != S_WEB) { wm_open_ = 0; return; }
  float x, y; wm_box(&x, &y);
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) { int k = in.pressed & SCE_CTRL_DOWN ? 1 : 0; if (k == wm_sel) sfx_bump(); else { wm_sel = k; sfx(SFX_TICK); } }
  if (in.pressed & SCE_CTRL_CROSS) wm_do(wm_sel);
  else if (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE)) { wm_open_ = 0; wm_close_at = frame_no; sfx(SFX_CLOSE); }
  else if (in.tap) {
    int k = -1;
    for (int j = 0; j < 2; j++) if (hit((int)x + 8, (int)(y + 8 + j * WM_RH), WM_W - 16, WM_RH)) k = j;
    if (k >= 0) { wm_sel = k; wm_do(k); }
    else { wm_open_ = 0; wm_close_at = frame_no; sfx(SFX_CLOSE); }
  }
  // (nothing else taken while it's up: the screen under it sees no input this frame)
  in.pressed = 0; in.tap = 0; in.touching = 0; in.moved = 0; in.flicked = 0; in.drag_dx = in.drag_dy = 0;
}
// (a glass orb: a deeper rim, the colour, a glow low in it, a gloss on top, the mark white on it)
static void glass_orb(float cx, float cy, float r, unsigned col, const char *ic, float isc, int a) {
  circle(cx, cy + 2, r + 1, RGBA(0, 0, 0, 70 * a / 255));
  circle(cx, cy, r, with_alpha(mix_col(col, RGBA(0, 0, 0, 255), 0.4f), a));
  circle(cx, cy, r - 1.5f, with_alpha(col, a));
  circle(cx, cy + r * 0.3f, r * 0.62f, with_alpha(mix_col(col, RGBA(255, 255, 255, 255), 0.3f), 110 * a / 255));
  circle(cx, cy + r * 0.45f, r * 0.38f, with_alpha(mix_col(col, RGBA(255, 255, 255, 255), 0.45f), 70 * a / 255));
  circle(cx, cy - r * 0.42f, r * 0.62f, RGBA(255, 255, 255, 40 * a / 255));
  circle(cx, cy - r * 0.52f, r * 0.42f, RGBA(255, 255, 255, 45 * a / 255));
  circle(cx - r * 0.38f, cy - r * 0.5f, r * 0.14f, RGBA(255, 255, 255, 140 * a / 255)); // (a glint)
  icon_sc(ic, cx, cy + 1.5f, isc, RGBA(0, 0, 0, 80 * a / 255));
  icon_sc(ic, cx, cy, isc, RGBA(255, 255, 255, a));
}
static void wm_draw(void) {
  float u;
  if (wm_open_) u = fminf(1, (frame_no - wm_at) / 12.0f);
  else if (wm_close_at && frame_no - wm_close_at < 8) u = 1 - (frame_no - wm_close_at) / 8.0f;
  else return;
  // (no overshoot, and everything in it moved with the box as one: nothing wobbles as it opens)
  float e = ob_out(u);
  int a = (int)(255 * fminf(1, u * 1.5f));
  float x, y; wm_box(&x, &y);
  float h = 16 + 2 * WM_RH, sc = 0.92f + 0.08f * e, w = WM_W * sc, hh = h * sc;
  float bx = wm_x + (x - wm_x) * sc, by = y - (1 - e) * 8; // (growing out of the button)
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, 90 * a / 255));
  rrect_round(bx, by + 6, w, hh, 20, RGBA(0, 0, 0, 80 * a / 255));
  rrect_round(bx - 1, by - 1, w + 2, hh + 2, 21, with_alpha(mix_col(SURF2, TEXT, 0.12f), a));
  rrect_round(bx, by, w, hh, 20, with_alpha(SURF, a));
  // (its point, up at the button)
  for (int i = 0; i < 9; i++) vita2d_draw_rectangle(wm_x - i, by - 9 + i, 2 * i + 1, 1, with_alpha(SURF, a));
  static const char *const IC[2] = {"sec_wifi", "hourglass"};
  static const char *const T1[2] = {"Transfer over Wi-Fi", "Speed test"};
  const char *t2[2] = {"An address to open on a phone or PC", wm_online ? "How fast this Wi-Fi is" : "Offline: turn Wi-Fi on first"};
  unsigned cols[2] = {RGBA(80, 160, 255, 255), RGBA(70, 200, 110, 255)};
  static float sy_; if (u < 0.2f) sy_ = wm_sel;
  sy_ += (wm_sel - sy_) * ease(0.3f);
  rrect_round(bx + 8, by + 8 + sy_ * WM_RH * sc, w - 16, WM_RH * sc - 4, 16, with_alpha(mix_col(SURF2, ACC, 0.25f), (int)(a * e)));
  for (int j = 0; j < 2; j++) {
    float e2 = wm_open_ ? ob_out((frame_no - wm_at - 3 - j * 3) / 10.0f) : 1, ry = by + (8 + j * WM_RH) * sc, ra = a * e2;
    float mid = ry + (WM_RH / 2.0f - 2) * sc;
    glass_orb(bx + 36 * sc, mid, 19 * sc, cols[j], IC[j], 0.85f * sc, (int)ra);
    float tx = bx + 64 * sc;
    text((int)(tx + 0.5f), (int)(ry + 24 * sc + 0.5f), with_alpha(TEXT, (int)ra), 17, T1[j]);
    text_fit((int)(tx + 0.5f), (int)(ry + 44 * sc + 0.5f), with_alpha(DIM, (int)ra), 13, t2[j], (int)(w - 80));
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

// The left stick as the D-pad, for the grids: a push is a press, held it repeats (sooner the further
// it's pushed), so it moves the selection as the D-pad does
static unsigned stick_dirs(void) {
  static unsigned held, next_at;
  unsigned d = 0;
  if (in.ly < -0.5f) d = SCE_CTRL_UP; else if (in.ly > 0.5f) d = SCE_CTRL_DOWN;
  else if (in.lx < -0.5f) d = SCE_CTRL_LEFT; else if (in.lx > 0.5f) d = SCE_CTRL_RIGHT;
  if (!d) { held = 0; return 0; }
  float m = fmaxf(fabsf(in.lx), fabsf(in.ly));
  if (d != held) { held = d; next_at = frame_no + 16; return d; }
  if (frame_no >= next_at) { next_at = frame_no + (unsigned)(12 - 8 * (m - 0.5f) * 2); return d; }
  return 0;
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
// (the Wi-Fi mark, drawn: three arcs and a dot, centred on (cx, cy) as a whole)
static void wifi_mark_s(float cx, float cy, unsigned c, float sc) {
  float by = cy + 6.5f * sc; // (the dot: the arcs' centre)
  circle(cx, by, 2.2f * sc, c);
  for (int k = 1; k <= 3; k++) {
    float r = 4.6f * k * sc, thick = 1.25f * sc;
    int n = 6 + k * 5;
    for (int j = 0; j <= n; j++) { float an = -2.36f + 1.57f * j / n; circle(cx + cosf(an) * r, by + sinf(an) * r, thick, c); }
  }
}
// a small bin: its lid and handle, its body narrowing to the foot, three grooves
static void bin_mark_s(float cx, float cy, unsigned c, float sc) {
  rrect(cx - 3 * sc, cy - 10 * sc, 6 * sc, 3 * sc, 1, c);              // (the handle)
  rrect(cx - 8 * sc, cy - 8 * sc, 16 * sc, 2.5f * sc, 1, c);          // (the lid)
  int rows = (int)(13 * sc + 0.5f);
  for (int k = 0; k < rows; k++) { float inset = k * 0.18f; vita2d_draw_rectangle(cx - 6.5f * sc + inset, cy - 4 * sc + k, 13 * sc - 2 * inset, 1, c); }
  unsigned g = RGBA(20, 12, 16, 200);
  for (int k = -1; k <= 1; k++) vita2d_draw_rectangle(cx + k * 3.5f * sc - 0.5f, cy - 2 * sc, 1.2f * sc, 9 * sc, g);
}
// (a small button pressed: it squeezes in, springs back a little past its size and settles, and a ring
//  of its colour spreads out from it and fades)
static unsigned pop_at[8];
static void pop_hit(int id) { pop_at[id] = frame_no ? frame_no : 1; }
static float pop_sc_at(unsigned at) {
  unsigned a = frame_no - at;
  if (!at || a > 30) return 1;
  float p = a / 30.0f;
  if (p < 0.15f) return 1 - 0.2f * p / 0.15f;
  float q = p - 0.15f;
  return 1 - 0.2f * expf(-q * 7) * cosf(q * 16);
}
static float pop_sc(int id) { return pop_sc_at(pop_at[id]); }
static void ring_dots(float cx, float cy, float r, float th, unsigned c) {
  int n = (int)(r * 1.1f) + 8;
  for (int j = 0; j < n; j++) { float an = j * 6.2832f / n; circle(cx + cosf(an) * r, cy + sinf(an) * r, th, c); }
}
static void pop_ring_at(unsigned at, float cx, float cy, float r, unsigned c) {
  unsigned a = frame_no - at;
  if (!at || a > 22) return;
  float p = a / 22.0f, e = 1 - (1 - p) * (1 - p);
  ring_dots(cx, cy, r + 14 * e, 1.6f * (1 - p) + 0.4f, with_alpha(c, (int)(200 * (1 - p))));
  circle(cx, cy, r * (0.6f + 0.4f * e), with_alpha(c, (int)(50 * (1 - p))));
}
static void pop_ring(int id, float cx, float cy, float r, unsigned c) { pop_ring_at(pop_at[id], cx, cy, r, c); }
// (the Library's small round buttons: 42 across in its taller row, pressed in; pressed, they pop)
#define INSET_D 42
static void inset_well(float cx, float cy, float d, unsigned c) {
  float x = cx - d / 2, y = cy - d / 2;
  rrect_round(x - 1, y - 1, d + 2, d + 2, d / 2 + 1, with_alpha(RGBA(0, 0, 0, 255), 80));
  rrect_round(x, y, d, d, d / 2, mix_col(SURF2, RGBA(0, 0, 0, 255), 0.45f));
  rrect_round(x + 1, y + 1, d - 2, d * 0.45f, d * 0.22f, RGBA(0, 0, 0, 70));       // (shadow inside its top)
  circle(cx, cy, d * 0.38f, with_alpha(c, 34));                                      // (its colour glowing in it)
}
static int online_inset(int right) {
  int on = online_now(), d = INSET_D, x = right - d, y = HDR_Y + HDR_PAD + 7;
  unsigned c = on ? RGBA(90, 214, 120, 255) : RGBA(240, 84, 84, 255);
  float sc = pop_sc(0), cx = x + d / 2.0f, cy = y + d / 2.0f;
  pop_ring(0, cx, cy, d / 2.0f, c);
  inset_well(cx, cy, d * sc, c);
  wifi_mark_s(cx, cy - 1, c, 1.22f * sc);
  if (hit(x - 4, y - 6, d + 8, d + 12)) { in.tap = 0; pop_hit(0); wm_open(cx, y + d + 4, on); }
  if (speed_state == 1) { float an = frame_no * 0.15f; circle(cx + cosf(an) * 18, cy + sinf(an) * 18, 2.2f, c); } // (measuring: a dot going round)
  return d;
}
// The Library's corner: a quarter circle in the screen's top right, Your stats behind it (its bars),
// and the connection's light on it, green or red, so the corner does both in the room of one button
static unsigned stats_open_at; // (Your stats opened from the corner: when, for its opening)
static int stats_corner(void) {
  const float R = 64; // (the taller row: the corner grows with it)
  int y0 = HDR_Y - 2; // (the header's top: tucked away with it)
  int on = online_now();
  circle(W, y0, R + 2, with_alpha(BG, 200));
  circle(W, y0, R, SURF2);
  // (glossy: a deeper rose body, a bright rim, light pooled up its curve, a sheen across the top)
  circle(W, y0, R - 1, mix_col(with_alpha(SURF2, 255), ACC, 0.30f));
  circle(W, y0, R - 1, with_alpha(RGBA(255, 255, 255, 255), 40));
  circle(W, y0, R - 2.5f, mix_col(with_alpha(SURF2, 255), ACC, 0.26f));
  for (int k = 0; k < 5; k++) circle(W, y0, R - 4 - k * 5, with_alpha(mix_col(SURF2, BG, 0.5f), 10)); // (darker towards the corner: depth)
  for (int k = 0; k < 4; k++) circle(W - R * 0.58f, y0 + R * 0.24f, R * (0.30f - k * 0.06f), with_alpha(RGBA(255, 255, 255, 255), 9)); // (the shine)
  (void)on;
  { // (three rounded bars, rising: the stats)
    unsigned ink = mix_col(ACC, RGBA(255, 255, 255, 255), 0.12f);
    float bx0 = W - 36, base = y0 + 36.5f, bw = 6.8f, sp = 9.5f; // (centred on what shows of the corner: higher and to the right of its middle)
    static const float bh[3] = {12, 24, 17.5f};
    for (int k = 0; k < 3; k++) {
      rrect_round(bx0 + k * sp, base - bh[k], bw, bh[k], bw / 2, ink);
      rrect_round(bx0 + k * sp + 1.2f, base - bh[k] + 1.2f, bw * 0.42f, bh[k] * 0.55f, bw * 0.21f, RGBA(255, 255, 255, 70)); // (each bar's gloss)
    }
  }
  // (its own touch: the corner, a little more than drawn)
  if (in.tap && in.tap_x >= W - R - 4 && in.tap_y < y0 + R + 4 && hypotf(W - in.tap_x, in.tap_y - y0) < R + 8) {
    sfx(SFX_OPEN); stats_back = S_LIBRARY; screen = S_STATS; in.tap = 0; stats_open_at = frame_no ? frame_no : 1;
  }
  return (int)R + 2;
}
static int cats_x; // (where the categories' list opens)
static void favs_open(int tab); // (favs.c)
