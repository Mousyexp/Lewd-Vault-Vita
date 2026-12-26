// The Wi-Fi check: a window over the Library or the Browser, opened from the Wi-Fi button's bubble (app/widgets.c). It
// measures the connection as it opens (about ten seconds: how soon it's answered, then down, then up), shows what comes
// and goes from moment to moment on a graph, how long things took to load on average, how well the router is heard and
// whether the Wi-Fi Turbo plugin is there. One of the girls says what it comes to. (What it shows: app/speed.c)
// Compiled inside main.c.
enum { WC_ID = 128, WC_W = 760, WC_H = 452, WC_X = (W - WC_W) / 2, WC_Y = (H - WC_H) / 2, WC_SECS = 20 };
// (told apart by colour-blind eyes too, on each of the app's backgrounds: the same in every theme)
#define WC_DOWN RGBA(0x33, 0x8c, 0xed, 255)
#define WC_UP RGBA(0xe7, 0x66, 0x24, 255)
#define WC_GOOD RGBA(90, 214, 120, 255)
#define WC_FAIR RGBA(250, 178, 25, 255)
static struct {
  int up, begun, stage, used; // (begun: the check has, by itself; stage: the one last seen; used: MB it took)
  unsigned at, said_at, in0, out0;
  float top, down, sent;      // (the graph's top; the two speeds just now, evened out)
  char said[140];
  Input in;                   // (what's pressed and touched, kept from the page under it)
  ObBtn again;
} wc;

static void *turbo_main(void *arg) { (void)arg; flag_set(turbo, turbo_look()); return NULL; }
static void wc_open(void) {
  memset(&wc, 0, sizeof wc);
  wc.up = 1; wc.at = now_at();
  net_state_cached = -1;
  if (flag_get(turbo) == TURBO_ASK) aside(turbo_main, NULL, 64);
  sfx(SFX_OPEN);
}
static void wc_shut(void) {
  if (!wc.up) return;
  wc.up = 0;
  spd.stop = 1;
  if (loads_new) { loads_new = 0; cfg_save(); }
}
// (before the page under it is drawn: what's pressed and touched is the window's)
static void wc_input(void) {
  if (!wc.up) return;
  wc.in = in;
  in_none(); in.now = 0;
}

static void wc_mbit(char out[16], float v) { snprintf(out, 16, v >= 99.95f ? "%.0f" : "%.1f", v); }
static void wc_time(char out[16], float ms) {
  if (ms < 999.5f) snprintf(out, 16, "%.0f ms", ms);
  else if (ms < 59950) snprintf(out, 16, "%.1f s", ms / 1000);
  else snprintf(out, 16, "%.1f min", ms / 60000);
}
// (what this connection is good for, in her words. The app's largest streams: 720p of 2 to 5 Mbit/s, 1080p of 5 to 12)
static void wc_verdict(char *out, size_t cap) {
  const int heard = lv_net_signal(), far_ = heard >= 0 && heard < 45, asleep = flag_get(turbo) == TURBO_NONE;
  const float d = spd.down;
  snprintf(out, cap, "%s%s",
           d >= 14 ? "Great! Every video streams and skips here without waiting." :
           d >= 7 ? "Good! Even most 1080p videos stream fine here." :
           d >= 3.5f ? "Alright: 720p streams fine, 1080p has to wait now and then." :
           d >= 1.5f ? "A bit slow: 480p is fine, bigger videos stop to load." : "Very slow: videos will stop to load.",
           d >= 7 ? "" : far_ ? " The router's far away: go closer." : asleep ? " Wi-Fi Turbo may help." : "");
}
// What she says, or the line in her place with her hidden: another one melts in over the last
static void wc_say(const char *s, float x, float y, float w, float h, int bubble) {
  if (strncmp(s, wc.said, sizeof wc.said - 1)) { snprintf(wc.said, sizeof wc.said, "%s", s); wc.said_at = now_at(); }
  const float e = cv_out3(run(wc.said_at, 16));
  if (bubble) {
    const unsigned c = mix_col(SURF2, TEXT, 0.10f);
    rrect_round(x, y, w, h, 14, c);
    round_tri(x + w + 3, y + h / 2, 8, c); // (its point, at her)
  }
  const int lines = sign_wrap_lines(s, 14, (int)w - 28);
  GROUP(0, 5 * (1 - e), 1, 0, 0, e);
  text_wrap((int)x + (bubble ? 14 : 0), (int)(y + h / 2 + (lines > 1 ? -4 : 5)), TEXT, 14, s, (int)w - (bubble ? 28 : 0), 18);
}
// One of the three figures. key: its line's colour on the graph (0: none); part: how far it's been measured (below 0: it isn't being)
static void wc_figure(int k, float x, float y, float w, const char *name, unsigned key, const char *big, const char *unit, const char *foot, float part) {
  const float e = win_item(k), h = 74;
  GROUP(0, (1 - e) * 12, 1, 0, 0, e);
  const float on = on_off(key_of(54, 1, k), part >= 0);
  rrect_round(x - 1, y - 1, w + 2, h + 2, 15, with_alpha(key ? key : ACC, (int)(150 * cv_01(on))));
  rrect_round(x, y, w, h, 14, mix_col(SURF, SURF2, 0.75f));
  if (key) rrect_round(x + 14, y + 13, 14, 4, 2, key);
  text(x + (key ? 35 : 14), y + 20, DIM, 13, name);
  const int bw = text_w(26, big);
  if (part >= 0) text(x + 14, y + 47, TEXT, 26, big); else roll_text(key_of(54, 2, k), x + 14, y + 47, TEXT, 26, big, 0);
  if (unit) text(x + 14 + bw + 6, y + 47, DIM, 13, unit);
  text_fit(x + 14, y + 65, FAINT, 12, foot, (int)w - 28);
  if (on > 0.01f) { // (how far it is, along its foot)
    const float f = follow(key_of(54, 3, k), part >= 0 ? part : 1);
    rrect_round(x + 14, y + h - 4, fmaxf(4, (w - 28) * f), 3, 1.5f, with_alpha(key ? key : ACC, (int)(255 * cv_01(on))));
  }
}
// What came and went over the last twenty seconds, running to the left, one scale for both
static void wc_graph(float x, float y, float w, float h) {
  enum { STEP = 4, MOST = 200 };
  static Rib p[2][MOST];
  static const unsigned COL[2] = {WC_DOWN, WC_UP};
  const float left = x + 38, right = x + w - 16, top = y + 34, foot = y + h - 12;
  const int n = (int)((right - left) / STEP) + 1;
  float most = 0;
  rrect_round(x, y, w, h, 14, mix_col(SURF, RGBA(0, 0, 0, 255), 0.22f));
  for (int s = 0; s < 2; s++) for (int k = 0; k < n; k++) {
    const float px = right - (n - 1 - k) * STEP;
    p[s][k] = (Rib){px, tally_rate(s ? tally.outs : tally.ins, (right - px) * WC_SECS * 10 / (right - left)), 0, 0, 1};
    most = fmaxf(most, p[s][k].y);
  }
  // (three lines across, at round numbers; the scale runs on to a new one, not in a jump)
  static const float STEPS[] = {1, 2, 3, 5, 10, 15, 20, 30, 50, 100, 200, 400};
  int st = 0;
  while (st < 11 && STEPS[st] * 3 < most * 1.06f) st++;
  const float want = STEPS[st] * 3;
  if (wc.top <= 0) wc.top = want;
  glide(&wc.top, want, 0.12f, 0.01f);
  for (int k = 0; k <= 3; k++) {
    const float ly = foot - (foot - top) * STEPS[st] * k / wc.top;
    if (ly < top - 4) continue;
    vita2d_draw_rectangle(left, roundf(ly), right - left, 1, with_alpha(TEXT, k ? 20 : 44));
    char m[16];
    snprintf(m, sizeof m, "%.0f", STEPS[st] * k);
    text(left - 7 - text_w(11, m), ly + 4, FAINT, 11, m);
  }
  text(x + 14, y + 20, FAINT, 12, "Mbit/s, the last 20 seconds");
  for (int s = 0; s < 2; s++) {
    for (int k = 0; k < n; k++) p[s][k].y = foot - (foot - top) * fminf(p[s][k].y / wc.top, 1.04f);
    for (int k = 0; k < n; k++) { // (straight across the line, there)
      const Rib *a = &p[s][k ? k - 1 : 0], *b = &p[s][k < n - 1 ? k + 1 : k];
      const float dx = b->x - a->x, dy = b->y - a->y, l = sqrtf(dx * dx + dy * dy);
      p[s][k].nx = -dy / l; p[s][k].ny = dx / l;
    }
    area_under(p[s], n, foot, foot - top, with_alpha(COL[s], 58), with_alpha(COL[s], 6));
  }
  for (int s = 1; s >= 0; s--) {
    ribbon(p[s], n, COL[s]);
    circle(right, p[s][n - 1].y, 5.5f, mix_col(SURF, RGBA(0, 0, 0, 255), 0.22f)); // (where it is now)
    circle(right, p[s][n - 1].y, 3.5f, COL[s]);
  }
  // (which is which, and what they are now)
  float rx = right;
  for (int s = 1; s >= 0; s--) {
    char m[16];
    wc_mbit(m, s ? wc.sent : wc.down);
    text(rx - text_w(13, m), y + 20, TEXT, 13, m);
    rx -= 40; // (the same room for any number: the words stand still)
    const char *of = s ? "Up now" : "Down now";
    text(rx - text_w(12, of), y + 20, DIM, 12, of);
    rx -= text_w(12, of) + 20;
    rrect_round(rx, y + 14, 14, 4, 2, COL[s]);
    rx -= 18;
  }
}
static void wc_draw(void) {
  if (!wc.up) return;
  const Input kept = in;
  in = wc.in;
  if ((screen != S_LIBRARY && screen != S_WEB) || (win_now.id && win_now.id != WC_ID) || going_away) { in = kept; wc_shut(); return; } // (the page has gone, or has a window of its own)
  const int x = WC_X, y = WC_Y, on = online_now(), her = !cfg.nodecor && !cfg.eco;
  int stage = flag_get(spd.stage);
  if (on && !wc.begun && run(wc.at, 20) >= 1 && spd_start()) { wc.begun = 1; wc.in0 = lv_net_in; wc.out0 = lv_net_out; stage = SPD_ASK; } // (once it's there)
  if (!wc.begun) stage = SPD_NONE; // (the last window's)
  const int runs = stage >= SPD_ASK && stage <= SPD_UP;
  if (stage != wc.stage) {
    if (stage == SPD_DONE) { sfx(SFX_DONE); dec_bounce_at[DEC_PEACE] = now_at(); }
    else if (stage == SPD_FAILED) sfx(SFX_ERROR);
    else if (stage == SPD_UP) sfx(SFX_TICK);
    if (stage == SPD_DONE || stage == SPD_FAILED) wc.used = (int)(((lv_net_in - wc.in0) + (float)(lv_net_out - wc.out0)) / 1e6f + 0.5f);
    wc.stage = stage;
  }
  SOFT(1); // (the graph runs on)
  WINDOW(WC_ID, GO_UP, x, y, WC_W, WC_H);
  popup_backdrop(110, win_up);
  rrect(x, y + 4, WC_W, WC_H, 26, RGBA(0, 0, 0, 90));
  rrect(x, y, WC_W, WC_H, 26, SURF);

  // its name, what she says, and the way out
  char m[160], a[16], b[16];
  icon("wifi", x + 36, y + 33, on ? WC_GOOD : ACC2);
  title(x + 56, y + 41, TEXT, 24, "Wi-Fi check");
  if (!on) snprintf(m, sizeof m, "There's no Wi-Fi just now. Turn it on in the Vita's settings.");
  else if (stage == SPD_DONE) wc_verdict(m, sizeof m);
  else if (stage == SPD_FAILED) snprintf(m, sizeof m, "That didn't work: %.90s", spd.why);
  else snprintf(m, sizeof m, "%s", stage == SPD_UP ? "Now the other way: sending as much as I can\u2026" : stage == SPD_DOWN ? "Getting as much as I can\u2026" : "Let's see how quick this Wi-Fi is\u2026");
  wc_say(m, x + 200, y + 12, her ? 372 : 470, 44, her);
  const float xr = 22, xcx = x + WC_W - 18 - xr, xcy = y + 34;
  {
    GROUP(0, 0, sink(key_of(1, xcx, xcy), in.touching && hypotf(in.tx - xcx, in.ty - xcy) < xr + 6), xcx, xcy, 1);
    circle(xcx, xcy + 2, xr + 1, RGBA(0, 0, 0, 90));
    circle(xcx, xcy, xr + 1, with_alpha(TEXT, 34));
    circle(xcx, xcy, xr, with_alpha(mix_col(SURF2, ACC, 0.22f), 240));
    gloss(xcx, xcy, xr, with_alpha(TEXT, 50));
    icon("xmark", xcx, xcy + 1, TEXT);
  }

  // the three figures: as it's measured what it is right then, then what it came to
  glide(&wc.down, tally_rate(tally.ins, 0), 0.25f, 0.005f);
  glide(&wc.sent, tally_rate(tally.outs, 0), 0.25f, 0.005f);
  const float room = her ? 560 : WC_W - 40, fw = (room - 20) / 3;
  for (int k = 0; k < 3; k++) {
    static const char *const NAME[3] = {"Download", "Upload", "Answers in"};
    const int now_ = k == 0 ? stage == SPD_DOWN : k == 1 ? stage == SPD_UP : stage == SPD_ASK;
    const float v = k == 0 ? spd.down : k == 1 ? spd.up : spd.ping, best = k == 0 ? spd.down_top : spd.up_top;
    const int kind = k == 0 ? LD_DOWN : k == 1 ? LD_UP : LD_PING, n = cfg.load_n[kind], known = wc.begun && v > 0;
    char big[16] = "\u2013", foot[64] = "";
    if (k < 2 && now_) wc_mbit(big, k ? wc.sent : wc.down);
    else if (known && k < 2) wc_mbit(big, v);
    else if (known) snprintf(big, sizeof big, "%.0f", v);
    if (k < 2) { wc_mbit(a, best); wc_mbit(b, cfg.load_ms[kind]); } else snprintf(b, sizeof b, "%.0f ms", cfg.load_ms[kind]);
    if (now_) snprintf(foot, sizeof foot, "measuring\u2026");
    else if (k < 2 && known) snprintf(foot, sizeof foot, n > 1 ? "best %s \u00b7 usually %s" : "best %s", a, b);
    else if (n) snprintf(foot, sizeof foot, "usually %s", b);
    wc_figure(k, x + 20 + k * (fw + 10), y + 64, fw, NAME[k], k == 0 ? WC_DOWN : k == 1 ? WC_UP : 0, big, k < 2 ? now_ || known ? "Mbit/s" : NULL : known ? "ms" : NULL, foot, now_ ? spd.part : -1);
  }

  // the graph, and her standing on it
  {
    const float e = win_item(3);
    GROUP(0, (1 - e) * 12, 1, 0, 0, e);
    wc_graph(x + 20, y + 148, WC_W - 40, 152);
  }
  if (her) { const float e = win_item(4); GROUP(0, (1 - e) * 30, 1, 0, 0, e); decor_draw(DEC_PEACE, x + 646, y + 149, PEACE_H, 255); }

  // how long things take
  static const struct { int kind; const char *ic, *what; } LOADS[5] = {
    {LD_VIDEO, "kind_clip_l", "Video starts"}, {LD_PICTURE, "kind_image_l", "Picture opens"}, {LD_PREVIEW, "grid", "Preview"},
    {LD_LIST, "layers", "List of posts"}, {LD_COMIC, "kind_book_l", "Comic page"}};
  text(x + 22, y + 323, DIM, 13, "How long things take to load, on average");
  for (int k = 0; k < 5; k++) {
    const float e = win_item(5 + k), w = (WC_W - 40 - 4 * 8) / 5.0f, lx = x + 20 + k * (w + 8), ly = y + 332;
    GROUP(0, (1 - e) * 12, 1, 0, 0, e);
    rrect_round(lx, ly, w, 54, 14, mix_col(SURF, SURF2, 0.75f));
    icon_sc(LOADS[k].ic, lx + 23, ly + 27, 0.8f, DIM);
    if (cfg.load_n[LOADS[k].kind]) wc_time(a, cfg.load_ms[LOADS[k].kind]); else snprintf(a, sizeof a, "\u2013");
    roll_text(key_of(54, 4, k), lx + 43, ly + 25, TEXT, 18, a, 0);
    text_fit(lx + 43, ly + 43, FAINT, 12, LOADS[k].what, (int)w - 46);
  }

  // how well the router's heard, the plugin, and once more
  const int heard = on ? lv_net_signal() : -1, plug = flag_get(turbo), fy = y + 420;
  float fx = x + 22;
  if (heard >= 0) {
    for (int k = 0; k < 4; k++) rrect_round(fx + k * 6, fy - 5 - k * 4 + 8, 4, 5 + k * 4, 1.5f, heard >= 15 + k * 20 ? heard >= 45 ? WC_GOOD : WC_FAIR : with_alpha(TEXT, 40));
    snprintf(m, sizeof m, "Signal %d %%", heard);
    text(fx + 31, fy + 5, TEXT, 14, m);
    fx += 31 + text_w(14, m) + 26;
  }
  if (plug != TURBO_ASK) {
    static const char *const SAYS[] = {"", "Wi-Fi Turbo isn't installed", "Wi-Fi Turbo is installed, but switched off", "Wi-Fi Turbo is installed and on"};
    icon_sc(plug == TURBO_ON ? "check" : plug == TURBO_OFF ? "alert" : "xmark", fx + 8, fy, 0.72f, plug == TURBO_ON ? WC_GOOD : plug == TURBO_OFF ? WC_FAIR : DIM);
    text_fit(fx + 23, fy + 5, plug == TURBO_NONE ? DIM : TEXT, 14, SAYS[plug], (int)(x + WC_W - 230 - fx - 23));
  }
  const float bw = 176, bx = x + WC_W - 20 - bw, by = y + 396;
  if (runs || (on && !wc.begun)) pill_progress(bx, by + 14, bw, 16, !runs ? 0 : stage == SPD_ASK ? 0.12f * spd.part : stage == SPD_DOWN ? 0.12f + 0.46f * spd.part : 0.58f + 0.42f * spd.part, 255);
  else if (on) {
    float face;
    if (in.pressed & SCE_CTRL_CROSS) ob_btn_kick(&wc.again);
    const int again = ob_press3d(&wc.again, bx, by, bw, 38, 0, 255, 0, &face);
    text_center(bx + bw / 2 + 12, face + 25, TEXT, 16, "Test again");
    icon_sc("refresh", bx + bw / 2 - text_w(16, "Test again") / 2 - 10, face + 19, 0.8f, ACC);
    if (again && spd_start()) { wc.in0 = lv_net_in; wc.out0 = lv_net_out; wc.stage = SPD_NONE; }
    if (stage == SPD_DONE && wc.used) { snprintf(m, sizeof m, "it took %d MB", wc.used); text(bx - 14 - text_w(12, m), fy + 5, FAINT, 12, m); }
  }

  if ((in.tap && (hypotf(in.tap_x - xcx, in.tap_y - xcy) < xr + 8 || in.tap_y < y || in.tap_y > y + WC_H || in.tap_x < x || in.tap_x > x + WC_W)) || (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE))) {
    sfx(SFX_CLOSE);
    wc_shut();
  }
  win_done(26);
  in_none();
}
