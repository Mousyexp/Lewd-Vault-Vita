// What a video goes on from, and what comes after it: the pop-up that says from where it was carried on, the short
// memory of clips swiped past, and the window for the next episode. Both full views (the Library's, the Browser's) use it.
// (part of main.c's one translation unit: #included there, in order; see main.c)

// ----- clips swiped past -----
// An episode's place is kept on the card (viewer.c, web.c); a clip starts at its start, always, but for one: swiped away
// from and come back to soon after, it goes on from there. Only here, and only while the full view's open.
#define PASSED_FOR (120 * 60) // (soon: within two minutes)
static struct { uint64_t key; int64_t pos; unsigned at; } passed_[6];
static uint64_t passed_key(const char *s) { uint64_t h = 1469598103934665603ull; for (; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ull; return h | 1; }
static void passed_forget(void) { memset(passed_, 0, sizeof passed_); }
static void passed_note(const char *of, int64_t pos, int64_t dur) { // (it's being swiped away from)
  const uint64_t key = passed_key(of);
  int k = 0;
  for (int i = 0; i < COUNT(passed_); i++) if (passed_[i].key == key) { k = i; break; } else if (passed_[i].at < passed_[k].at) k = i;
  if (pos < 2000 || dur <= 0 || pos > dur - 1500) { if (passed_[k].key == key) passed_[k].key = 0; return; } // (hardly begun, or all but over)
  passed_[k].key = key; passed_[k].pos = pos; passed_[k].at = now_at();
}
static int64_t passed_take(const char *of) { // (where it was, or -1. Once)
  const uint64_t key = passed_key(of);
  for (int i = 0; i < COUNT(passed_); i++) if (passed_[i].key == key) { passed_[i].key = 0; return now_at() - passed_[i].at < PASSED_FOR ? passed_[i].pos : -1; }
  return -1;
}

// ----- carried on from where it was -----
static unsigned resumed_at; static char resumed_msg[48]; // (when, and from where)
static void resumed_say(int64_t from) {
  char a[16];
  fmt_time((uint64_t)from, a, sizeof a);
  snprintf(resumed_msg, sizeof resumed_msg, "Carrying on from %s", a);
  resumed_at = frame_no ? frame_no : 1;
}
// (one glass box, at the top, clear of the bar: from where, and its right part starts from the beginning)
static void resumed_draw(LvVideo *v) {
  if (!v || !resumed_at || frame_no - resumed_at >= 300) { resumed_at = 0; return; }
  const char *l2 = "\u21ba From the start";
  const int w1 = text_w(15, resumed_msg) + 28, w2 = text_w(15, l2) + 28, bw = w1 + w2, bx = W / 2 - bw / 2, by = 76;
  const float u = cv_back(run(resumed_at, 18)), out = cv_in2(frame_no - resumed_at > 280 ? run(resumed_at + 280, 20) : 0);
  GROUP(0, -(1 - u) * 26 - out * 20, 1, 0, 0, fminf(1, u) * (1 - out));
  glass(bx, by, bw, 42, 0);
  text(bx + 14, by + 27, TEXT, 15, resumed_msg);
  vita2d_draw_rectangle(bx + w1, by + 8, 1, 26, with_alpha(TEXT, 60));
  rrect(bx + w1 + 4, by + 4, w2 - 8, 34, 17, with_alpha(ACC, 150));
  text(bx + w1 + 14, by + 27, TEXT, 15, l2);
  if (hit(bx + w1, by, w2, 42)) { lv_video_seek(v, 0); resumed_at = 0; sfx(SFX_SELECT); in.tap = 0; }
}

// ----- the next episode -----
// An episode isn't swiped past, nor left with one press: L and R only ask, with this window, and near its end it comes up
// by itself and counts down to it. (Nothing of the next one is fetched before it's gone to, but its picture)
#define NU_W 474
#define NU_H 150
#define NU_PW 224
#define NU_TX (W - NU_W - 18 + 12 + NU_PW + 16.0f)
#define NU_TW (NU_W - 12 - NU_PW - 16 - 14)
#define NU_B1 88
#define NU_B2 (NU_TW - NU_B1 - 8)
#define NU_EARLY 20000 // (so long before its end, ms)
#define NU_LEAST 8     // (counted down for so many seconds at least, however late it came up)
typedef struct { int can, by_itself; char show[120], line[64], tag[40]; vita2d_texture *pic; float in; } NextUp; // (can: there is one; by_itself: it's this one's next episode, so it may go on to it)
static struct { unsigned of, at, asked; int on, dir, manual, no; float least, all; char show[120], line[64], tag[40]; Spring u; } nu;
static void nu_shut(void) { nu.on = 0; if (!nu.manual) nu.no = 1; sfx(SFX_CLOSE); }
// A frame of it. of: which video it's about (0: none that has a next one); ask: 1 or -1, L or R was pressed; what: tells
// of the one that way. 1 or -1: that one, now
static NextUp nu_n; static float nu_y, nu_count; static int nu_ready;
static int nu_held(void) { return nu.on && in.touching && in.down_x >= W - NU_W - 18 && in.down_y >= nu_y && in.down_y < nu_y + NU_H; } // (a finger on it isn't for the video)
static int nu_counting(void) { return nu.on && !nu.manual; } // (it's about to go on to the next)
static int next_up(LvVideo *v, unsigned of, int ask, int loops, void (*what)(int dir, NextUp *n)) {
  if (nu.of != of) { memset(&nu, 0, sizeof nu); nu.of = of; }
  if (!of) return 0;
  const int64_t dur = v ? (int64_t)lv_video_duration(v) : 0, pos = v ? (int64_t)lv_video_pos(v) : 0;
  const int over = v && dur > 0 && lv_video_ended(v) && pos > dur - 5000, sp = v ? lv_video_speed(v) : 100;
  const float left = over ? 0 : (float)(dur - pos) / 1000 * 100 / (sp > 0 ? sp : 100);
  int go = 0;
  if (ask) {
    memset(&nu_n, 0, sizeof nu_n); what(ask, &nu_n);
    if (nu_n.can) { if (!nu.on) nu.at = now_at(); nu.on = nu.manual = 1; nu.dir = ask; nu.no = 0; nu.asked = now_at(); sfx(SFX_OPEN); }
    else { sfx_bump(); say(ask > 0 ? "This is the last one here" : "This is the first one here"); }
  }
  const int near = dur > 60000 && pos > dur / 2 && dur - pos < NU_EARLY;
  if (dur > 0 && !near) { nu.no = 0; if (nu.on && !nu.manual && !over) nu.on = 0; } // (gone back in it: asked again when it comes to that)
  if ((near || over) && !nu.on && !nu.no && !loops && !lv_video_paused(v)) {
    memset(&nu_n, 0, sizeof nu_n); what(1, &nu_n);
    if (nu_n.can && nu_n.by_itself) { nu.on = 1; nu.manual = 0; nu.dir = 1; nu.at = now_at(); nu.least = NU_LEAST; nu.all = fmaxf(NU_LEAST, left); sfx(SFX_OPEN); }
    else nu.no = 1;
  }
  if (nu.on && nu.manual && now_at() - nu.asked > 480) nu.on = 0;
  if (nu.on || nu.u.x > 0) { memset(&nu_n, 0, sizeof nu_n); what(nu.dir, &nu_n); if (!nu_n.can) nu.on = 0; else { // (each frame, on its way out too: its picture may have been let go of)
    memcpy(nu.show, nu_n.show, sizeof nu.show); memcpy(nu.line, nu_n.line, sizeof nu.line); memcpy(nu.tag, nu_n.tag, sizeof nu.tag); } }
  nu_ready = nu.on && now_at() - nu.at > 14;
  const int still = v && lv_video_paused(v);
  if (nu_counting() && !still) nu.least -= ft / 60;
  nu_count = nu.manual ? 0 : fmaxf(left, nu.least);
  if (nu_counting() && (over || left < 0.12f) && nu.least <= 0) go = 1;
  int act = 0;
  const float x = W - NU_W - 18, y = nu_y, by = y + NU_H - 46;
  if (nu_ready && !go) {
    if (hit((int)x + 12, (int)y + 12, NU_PW, NU_H - 24) || hit((int)NU_TX, (int)by, NU_B1, 34)) act = 1;
    else if (hit((int)NU_TX + NU_B1 + 8, (int)by, NU_B2, 34)) act = 2;
    // (a press meant for the video as the window came up isn't an answer to it)
    if ((in.pressed & SCE_CTRL_CROSS) && now_at() - nu.at > 45) act = 1;
    if (in.pressed & SCE_CTRL_CIRCLE) act = 2;
    if (act) { in.pressed &= ~(SCE_CTRL_CROSS | SCE_CTRL_CIRCLE); in.tap = in.dbl = 0; }
    else if (in.tap && in.tap_x >= x && in.tap_y >= y && in.tap_y < y + NU_H) in.tap = in.dbl = 0; // (on the window, not on the video under it)
  }
  if (act == 2) nu_shut();
  if (act == 1) go = nu.dir;
  if (go) { nu.on = 0; nu.no = 1; sfx(SFX_SELECT); }
  return go;
}
// (lift: how far in the player's controls are: it stays clear of them)
static void next_up_draw(const LvVideo *v, float lift) {
  const float u = spring(&nu.u, nu.on, nu.on ? 0.3f : 0.24f, nu.on ? 0.78f : 1, 0.004f);
  const float x = W - NU_W - 18, y = nu_y = H - NU_H - 18 - 104 * cv_01(lift);
  const int still = v && lv_video_paused(v);
  if (u <= 0.004f) return;
  GROUP((1 - u) * 70, 0, 0.94f + 0.06f * u, x + NU_W, y + NU_H / 2, cv_01(u));
  glow_box(x, y + 6, NU_W, NU_H, 26, 30, RGBA(0, 0, 0, 120));
  glass_ex(x, y, NU_W, NU_H, 1, 26);
  // ---- its picture, a ring on it that fills ----
  const float px = x + 12, py = y + 12, pw = NU_PW, ph = NU_H - 24;
  round_exp = 2;
  if (!nu_n.pic || nu_n.in < 1) skeleton(px, py, pw, ph, 16);
  if (nu_n.pic) draw_cover_round(nu_n.pic, px, py, pw, ph, 16, RGBA(255, 255, 255, (int)(255 * cv_01(nu_n.in))));
  rrect(px, py, pw, ph, 16, RGBA(0, 0, 0, 70));
  round_exp = 3.5f;
  const float cx = px + pw / 2, cy = py + ph / 2, press = sink(key_of(97, 1, 1), touch_on(px, py, pw, ph)), beat = nu.manual || still ? 0 : cv_bump(cv_01(1 - (nu_count - floorf(nu_count)) * 3)) * 0.05f;
  { GROUP(0, 0, press * (1 + beat), cx, cy, 1);
    circle(cx, cy, 29, RGBA(0, 0, 0, 130));
    ring(cx, cy, 29, 3.5f, RGBA(255, 255, 255, 60));
    if (!nu.manual) arc(cx, cy, 29, 3.5f, 0, cv_01(1 - nu_count / fmaxf(1, nu.all)), ACC);
    if (nu.dir > 0) vc_tri(cx + 2, cy, 12, 0xFFFFFFFFu); else icon_sc("back", cx - 1, cy, 1.1f, 0xFFFFFFFFu); }
  // ---- which it is, and when ----
  const float tx = NU_TX; const int tw = NU_TW;
  text_fit(tx, y + 30, ACC, 12, nu.tag, tw - 30);
  title_fit(tx, y + 54, TEXT, 19, nu.line, tw);
  text_fit(tx, y + 74, with_alpha(TEXT, 170), 13, nu.show, tw);
  if (nu.manual) text_fit(tx, y + 95, with_alpha(TEXT, 210), 13, "Go to it?", tw);
  else { char s[40]; const int secs = (int)ceilf(nu_count); snprintf(s, sizeof s, still ? "Waiting: paused" : secs > 0 ? "Playing in %d s" : "Playing now", secs); roll_text(key_of(97, 2, 1), tx, y + 95, with_alpha(TEXT, 225), 14, s, 0); }
  // ---- what can be done: play it, or not ----
  const float by = y + NU_H - 46, b1 = NU_B1, b2 = NU_B2;
  { GROUP(0, 0, sink(key_of(97, 3, 1), touch_on(tx, by, b1, 34)), tx + b1 / 2, by + 17, 1);
    rrect(tx, by, b1, 34, 17, 0xFFFFFFFFu);
    text(tx + (b1 - text_w(14, "\u2715 Play")) / 2, by + 22, RGBA(16, 10, 14, 255), 14, "\u2715 Play"); }
  { GROUP(0, 0, sink(key_of(97, 4, 1), touch_on(tx + b1 + 8, by, b2, 34)), tx + b1 + 8 + b2 / 2, by + 17, 1);
    rrect(tx + b1 + 8, by, b2, 34, 17, RGBA(255, 255, 255, 40));
    text(tx + b1 + 8 + (b2 - text_w(14, "\u25cb Not now")) / 2, by + 22, TEXT, 14, "\u25cb Not now"); }
}
