// What answers a press at once: a heart that bursts, a plus that turns into a tick, an arrow that drops into its tray and
// becomes one, a card that lights up under the finger. All lines and discs, drawn anew each frame, and over within half a second.
// (part of main.c's one translation unit: #included there, in order; see main.c)

// How many of the screen's frames ago this one (key) went from one state to another; a long time, when it's just come into sight
#define LONG_AGO 1e6f
// (late: one that went on to more while a window was over it, half a minute ago at most, does so once it's back in sight: less than 0 till then)
static float flipped_late(unsigned key, int state, int late) {
  static struct { unsigned key, seen, at; int state; } f[64];
  const unsigned h = (key * 2654435761u) >> 26;
  int at = -1, old = (int)h;
  for (unsigned k = 0; k < 8; k++) {
    const int i = (int)((h + k) & 63);
    if (f[i].seen && f[i].key == key) { at = i; break; }
    if (f[i].seen < f[old].seen) old = i;
  }
  if (at < 0) { at = old; f[at].seen = 0; }
  if (!f[at].seen || drawn_no - f[at].seen > 2) {
    const int more = late && f[at].seen && drawn_no - f[at].seen < 1800 && state > f[at].state;
    f[at].key = key; f[at].state = state; f[at].at = more ? now_at() + 8 : 0;
  }
  f[at].seen = drawn_no;
  if (f[at].state != state) { f[at].state = state; f[at].at = now_at(); }
  if (!f[at].at) return LONG_AGO;
  const int n = (int)(now_at() - f[at].at);
  if (n < 60) live(); else f[at].at = 0;
  return (float)n;
}
static float flipped(unsigned key, int state) { return flipped_late(key, state, 0); }
// Up from nothing, a fifth past its size, and back: n frames in, of `of`
static float popped(float n, float of) { const float u = n / of; return u >= 1 ? 1 : u <= 0 ? 0 : 1 - expf(-7 * u) * cosf(12 * u); }

// ---------- a burst: a ring that opens and thins away, and tiny things flying out of it ----------
static struct { unsigned at; float x, y, r; unsigned col; int hearts; } sparks[6];
static void burst(float x, float y, float r, unsigned col, int hearts) { // (x, y in the group being drawn; r: how large what it comes out of is)
  int to = 0;
  for (int k = 0; k < COUNT(sparks); k++) { if (!sparks[k].at) { to = k; break; } if (sparks[k].at < sparks[to].at) to = k; }
  sparks[to] = (typeof(sparks[0])){now_at(), grp.x + grp.sc * x, grp.y + grp.sc * y, r * grp.sc, col, hearts};
}
static void bursts_draw(void) { // (over everything, once the page is drawn)
  for (int k = 0; k < COUNT(sparks); k++) {
    if (!sparks[k].at) continue;
    const float t = run(sparks[k].at, 30), r = sparks[k].r, x = sparks[k].x, y = sparks[k].y;
    if (t >= 1) { sparks[k].at = 0; continue; }
    SOFT(1);
    const unsigned c = sparks[k].col, pale = mix_col(c, TEXT, 0.6f), gold = mix_col(c, RGBA(255, 214, 130, 255), 0.75f);
    const float o = cv_part(t, 0, 0.42f);
    if (o < 1) { const float th = r * 0.3f * (1 - cv_out2(o)); if (th > 0.2f) ring(x, y, r * (0.35f + 1.25f * cv_out3(o)), th, with_alpha(mix_col(c, TEXT, 0.35f * (1 - o)), (int)(230 * (1 - o * o)))); }
    for (int i = 0; i < 9; i++) { // (in pairs: a large one, and a small one after it, a little aside)
      const float q = cv_part(t, 0.06f, 0.82f + 0.02f * (i * 5 % 9)), q2 = cv_part(t, 0.12f, 1);
      const float an = i * 0.6981317f - 1.45f, far = r * (0.85f + (1.25f + 0.09f * (i * 4 % 9)) * cv_out5(q)), far2 = r * (0.75f + 0.95f * cv_out5(q2));
      const float s = r * 0.17f * (1 - cv_in2(q)), s2 = r * 0.1f * (1 - cv_in2(q2)), drop = r * 0.35f * q * q;
      if (q > 0 && s > 0.3f) { if (sparks[k].hearts && i % 3 == 0) heart(x + cosf(an) * far, y + sinf(an) * far + drop, s * 1.9f, c); else circle(x + cosf(an) * far, y + sinf(an) * far + drop, s, i & 1 ? pale : c); }
      if (q2 > 0 && s2 > 0.25f) circle(x + cosf(an + 0.24f) * far2, y + sinf(an + 0.24f) * far2 + drop, s2, i & 1 ? c : gold);
    }
  }
}

// ---------- a heart ----------
// Empty, or full in the accent's colour: given, the outline shrinks to a point, the full one springs out of it, and it bursts;
// taken back, it lets go softly. s: as icon_sc's
static void heart_icon(unsigned key, float x, float y, float s, int on, unsigned ink) {
  const float n = flipped(key, on != 0);
  if (on) {
    if (n == 0) burst(x, y, 13 * s, ACC, 1);
    const float out = cv_part(n, 0, 5), in_ = popped(n - 3, 26);
    if (out < 1) icon_sc("heart", x, y, s * (1 - 0.75f * cv_in2(out)), with_alpha(ink, (int)((ink >> 24) * (1 - out))));
    if (in_ > 0.02f) icon_pop("heart_fill", x, y, s * in_, ACC);
  } else {
    const float out = cv_part(n, 0, 9), in_ = n >= LONG_AGO ? 1 : 1 - 0.22f * expf(-n / 5) * cosf(n / 4);
    if (out < 1) icon_sc("heart_fill", x, y + 3 * out, s * (1 - 0.35f * out), with_alpha(ACC, (int)(255 * (1 - out))));
    icon_pop("heart", x, y, s * in_, n >= LONG_AGO ? ink : with_alpha(ink, (int)((ink >> 24) * cv_part(n, 2, 9))));
  }
}

// ---------- lines that turn into a tick ----------
// Between two pairs of lines, u of the way (a spring's: it may go a little past). s: half as large as it is across
static void two_lines(const float a[8], const float b[8], float x, float y, float s, float u, float th, unsigned c) {
  float p[8];
  for (int k = 0; k < 8; k++) p[k] = (k & 1 ? y : x) + s * cv_mix(a[k], b[k], u);
  line(p[0], p[1], p[2], p[3], th, c); line(p[4], p[5], p[6], p[7], th, c);
}
static const float LINES_TICK[8] = {-0.72f, 0.06f, -0.2f, 0.56f, -0.2f, 0.56f, 0.76f, -0.5f};
// A plus: its arms swing round into a tick
static void plus_tick(float x, float y, float s, float u, unsigned c) {
  static const float PLUS[8] = {-0.72f, 0, 0.72f, 0, 0, 0.72f, 0, -0.72f};
  SOFT(u != 0 && u != 1);
  two_lines(PLUS, LINES_TICK, x, y, s, u, s * 0.13f, c);
}
// Kept for offline: 0 an arrow over its tray; 1 on its way, the arrow falling through it over and over, `far` of it here in a
// ring round it (less than 0: not known); 2 here: the arrow's head opens into a tick. s: as icon_sc's
static void save_icon(unsigned key, float x, float y, float s, int state, float far, unsigned ink) {
  static const float HEAD[8] = {-0.5f, -0.02f, 0, 0.46f, 0, 0.46f, 0.5f, -0.02f};
  const float n = flipped_late(key, state, 1), h = 12 * s, th = 1.05f * s;
  if (n < 0) state = 0;
  const unsigned done = with_alpha((ink & 255) + (ink >> 8 & 255) + (ink >> 16 & 255) < 220 ? ink : mix_col(ACC, TEXT, 0.12f), (int)(ink >> 24)); // (dark, on a disc of the accent's: dark still)
  if (state == 2) {
    const float u = popped(n, 24), gone = 1 - cv_part(n, 0, 6);
    if (n == 0) burst(x, y, 12 * s, ACC, 0);
    SOFT(n < 24);
    if (gone > 0) { const unsigned c = with_alpha(ink, (int)((ink >> 24) * gone)); line(x, y - 0.82f * h * gone, x, y + 0.46f * h, th, c); line(x - 0.72f * h * gone, y + 0.86f * h, x + 0.72f * h * gone, y + 0.86f * h, th, c); }
    two_lines(HEAD, LINES_TICK, x, y, h, u, th * (1 + 0.35f * cv_01(u)), mix_col4(ink, done, cv_01(u)));
    return;
  }
  // (just asked for, and for as long as it's coming: down through the tray, in again from above)
  float fall = 0, a = 1;
  if (state == 1) {
    const float t = eco_on ? 0 : fmodf(n >= LONG_AGO ? (float)(now_at() % 44) : n, 44) / 44; // (it goes on from where it was pressed)
    if (!eco_on) live();
    if (t < 0.32f) { fall = 0.75f * cv_in2(t / 0.32f); a = 1 - cv_part(t, 0.16f, 0.32f); } else if (t < 0.72f) { const float q = cv_part(t, 0.32f, 0.72f); fall = -0.8f * (1 - cv_back(q)); a = cv_01(q * 2.5f); }
    SOFT(1);
    if (far >= 0) { ring(x, y, h * 1.42f, 1.1f, with_alpha(ink, 46)); arc(x, y, h * 1.42f, 1.3f, 0, fmaxf(0.02f, follow_from(key ^ 0x5a5a, 0, cv_01(far), 0.15f)), ACC); }
  }
  const unsigned c = with_alpha(ink, (int)((ink >> 24) * a));
  const float f = fall * h, bow = state == 1 ? 0.12f * h * cv_part(fall, 0.35f, 0.75f) : 0; // (the tray gives as it lands)
  two_lines(HEAD, HEAD, x, y + f, h, 0, th, c); line(x, y - 0.82f * h + f, x, y + 0.46f * h + f, th, c);
  line(x - 0.72f * h, y + 0.86f * h, x, y + 0.86f * h + bow, th, ink); line(x, y + 0.86f * h + bow, x + 0.72f * h, y + 0.86f * h, th, ink);
}
// The tick a switch writes into its knob as that arrives, u of the way (r: the knob's)
static void knob_tick(float x, float y, float r, float u, unsigned c) {
  u = cv_01(u);
  if (u <= 0) return;
  const float *t = LINES_TICK, s = r * 0.62f, a = cv_part(u, 0, 0.4f), b = cv_part(u, 0.4f, 1);
  line(x + s * t[0], y + s * t[1], x + s * cv_mix(t[0], t[2], a), y + s * cv_mix(t[1], t[3], a), r * 0.11f, c);
  if (b > 0) line(x + s * t[4], y + s * t[5], x + s * cv_mix(t[4], t[6], b), y + s * cv_mix(t[5], t[7], b), r * 0.11f, c);
}

// ---------- under a finger ----------
// A card lights up the moment it's touched, and lets go of the light as the finger leaves (down: one's on it; r: its corners)
static void touch_film(unsigned key, int down, float x, float y, float w, float h, float r) {
  static struct { unsigned key, seen; float a; } on[6];
  int at = -1, room = 0;
  for (int k = 0; k < COUNT(on); k++) {
    if (on[k].key && drawn_no - on[k].seen > 2) on[k].key = 0;
    if (on[k].key == key) at = k;
    if (!on[k].key) room = k;
  }
  if (at < 0) { if (!down) return; at = room; on[at].key = key; on[at].a = 0; }
  on[at].seen = drawn_no;
  glide(&on[at].a, down ? 1 : 0, down ? 0.5f : 0.2f, 0.02f);
  if (on[at].a <= 0) { on[at].key = 0; return; }
  live();
  rrect_round(x, y, w, h, r, RGBA(255, 255, 255, (int)(30 * on[at].a)));
}
// Past its end: a soft light at the edge it's drawn away from, as strong as it's pulled (over: how far, less than 0 at the start; down: up and down, else across)
static void edge_light(float over, float x, float y, float w, float h, int down) {
  if (fabsf(over) < 1.5f) return;
  const int a = (int)(110 * cv_out2(fabsf(over) / 90));
  const float d = 10 + 0.45f * fminf(90, fabsf(over));
  if (down) { if (over < 0) grad(x, y, w, d, ACC, a, 0, 0); else grad(x, y + h - d, w, d, ACC, 0, a, 0); }
  else if (over < 0) grad(x, y, d, h, ACC, a, 0, 1); else grad(x + w - d, y, d, h, ACC, 0, a, 1);
}
