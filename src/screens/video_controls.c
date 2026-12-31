// The video controls (both full views) and the scrub strip.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ----- the video controls, the same in both full views (the Library's and the Browser's) -----
// A play/pause button in the middle with ten seconds back and on either side; the bar at the foot
// with what has downloaded as a lighter part, the time gone, and a pill with the time left. A skip
// (by a button, a double tap at a side, or ↑↓/←→) flashes a ripple at that side even when the
// controls are hidden.
static unsigned vflash_at;
static int vc_aside;            // (something else has the middle of the screen: its buttons make room)
static int vflash_big;          // (a double tap's: large, at its side. Else it's the controls' own button that shows it)
static int vflash_dir, vflash_n; // (which way, and how many one after another: they add up)
static Spring vkick[2];          // (and how far each is knocked aside)
static int vspin_to[2];          // (how many times each round arrow has gone round, or is on its way to)
static void vflash(int dir, int big) {
  vflash_big = big;
  vflash_n = dir == vflash_dir && vflash_at && frame_no - vflash_at < 48 ? vflash_n + 1 : 1;
  vflash_at = now_at(); vflash_dir = dir;
  vspin_to[dir > 0]++;
  vkick[dir > 0].v += 8; // (its button's knocked the way it goes, and springs back)
  // (two notes, up for on and down for back; each more, a little further along)
  const int k = vflash_n < 9 ? vflash_n : 9, a = dir > 0 ? k - 1 : 5 - k, b = dir > 0 ? k + 6 : -2 - k;
  sfx_ex(SFX_TICK, (int)(256 * powf(2, a / 12.0f)), 80, 0, 0); sfx_ex(SFX_SELECT, (int)(256 * powf(2, b / 12.0f)), 45, 55, 40);
}
// (the pad's ← and →: ten seconds; held, on and on, four times a second)
static int vc_pad_skip(void) {
  static unsigned last;
  const int d = in.pressed & SCE_CTRL_RIGHT ? 1 : in.pressed & SCE_CTRL_LEFT ? -1 : 0;
  if (!d || (in.held_ms[__builtin_ctz(d > 0 ? SCE_CTRL_RIGHT : SCE_CTRL_LEFT)] > 200 && now_at() - last < 14)) return 0;
  last = now_at();
  return d;
}
// Round and round, or once to its end: the button under the bar, ↓ on the pad. It's kept for the videos to come: the
// Library's and the Browser's clips go round unless it's off, the Browser's episodes (usual 0) only once it's on
static int vc_loops(int usual) { return usual ? !(cfg.vloop & 1) : (cfg.vloop & 2) != 0; }
static int vctl_loop, vctl_loop_tapped; // (what the button says; tapped)
static unsigned vc_loop_at;
static void vc_loop_flip(LvVideo *v, int usual) {
  cfg.vloop ^= usual ? 1 : 2;
  const int on = vc_loops(usual);
  vc_loop_at = now_at();
  if (v) lv_video_set_loop(v, on);
  sfx_toggle(on);
  cfg_save();
}
// (✕, or a tap in the middle: stopped, on; at its end, from the start again)
static void vc_play_flip(LvVideo *v) {
  slept_playing = 0;
  if (lv_video_ended(v)) { lv_video_seek(v, 0); lv_video_pause(v, 0); sfx_toggle(1); return; }
  lv_video_pause(v, !lv_video_paused(v));
  sfx_toggle(!lv_video_paused(v));
}
#define VC_BTN_Y (H / 2)
// ----- the marks: play, pause, the round arrows, the padlock, the speaker -----
// Each is drawn once, by how far each pixel is from its outline, into a small picture of its own (white,
// its edge soft; for one that lies on a video, a soft shadow round it), and is one quad from then on. They
// were put together from discs and one-pixel columns every frame: a play mark was a hundred draws, the
// controls over seven hundred. Made as the app starts (marks_make), so that no frame has to.
typedef struct {
  float (*out)(float x, float y, float s); // (how far outside its outline a point is, negative inside; 0, 0 its middle)
  float s;                                 // (its size, as out takes it)
  short w, h;
  float shadow;                            // (how dark the shadow is, 0 to 1)
  vita2d_texture *t;
} Mark;
static float line_out(float x, float y, float ax, float ay, float bx, float by) { // (how far from the line between two points)
  float dx = bx - ax, dy = by - ay, t = ((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy);
  t = t < 0 ? 0 : t > 1 ? 1 : t;
  dx = x - ax - dx * t; dy = y - ay - dy * t;
  return sqrtf(dx * dx + dy * dy);
}
static float box_out(float x, float y, float hw, float hh, float r) { // (a box round 0, 0, its corners of radius r)
  float qx = fabsf(x) - hw + r, qy = fabsf(y) - hh + r, ox = fmaxf(qx, 0), oy = fmaxf(qy, 0);
  return sqrtf(ox * ox + oy * oy) + fminf(fmaxf(qx, qy), 0) - r;
}
static float point_right_out(float x, float y, float left, float half, float tip) { // (a triangle: its left side at left, half high either way, its tip on the right)
  y = fabsf(y);
  float d = fminf(line_out(x, y, left, 0, left, half), line_out(x, y, left, half, tip, 0));
  return x > left && y * (tip - left) < half * (tip - x) ? -d : d;
}
static float play_out(float x, float y, float s) { return point_right_out(x, y, -s * 0.55f, s * 0.8f, s * 1.05f); }
static float round_play_out(float x, float y, float s) { // (its corners round: a smaller one, grown by their radius)
  float r = s * 0.28f;
  return point_right_out(x, y, -s * 0.62f + r, s - r * 1.6f, s * 0.9f - r * 1.3f) - r;
}
static float pause_out(float x, float y, float s) { return box_out(fabsf(x) - 15.5f, y, 8.5f, s, 6.5f); }
// Play on its way to being pause (s: 0 play, 1 pause): the triangle cut in two across its middle, each half drawn out
// into a bar of its own
static float turn_out(float x, float y, float s) {
  static float of = -1, c[2][4], r;
  if (of != s) { // (each half: its left side's x and half height, its right side's)
    const float play[2][4] = {{-9.56f, 18.77f, 5.33f, 9.385f}, {5.33f, 9.385f, 20.22f, 0}}, bars[2][4] = {{-17.5f, 28.5f, -13.5f, 28.5f}, {13.5f, 28.5f, 17.5f, 28.5f}};
    for (int h = 0; h < 2; h++) for (int k = 0; k < 4; k++) c[h][k] = cv_mix(play[h][k], bars[h][k], s);
    r = cv_mix(9.52f, 6.5f, s); of = s;
  }
  y = fabsf(y);
  float best = 1e9f;
  for (int h = 0; h < 2; h++) {
    const float x0 = c[h][0], h0 = c[h][1], x1 = c[h][2], h1 = c[h][3];
    float d = fminf(line_out(x, y, x0, 0, x0, h0), line_out(x, y, x0, h0, x1, h1));
    if (h1 > 0) d = fminf(d, line_out(x, y, x1, 0, x1, h1));
    if (x > x0 && x < x1 && y < h0 + (h1 - h0) * (x - x0) / (x1 - x0)) d = -d;
    best = fminf(best, d);
  }
  return best - r;
}
static float dot_out(float x, float y, float px, float py) { x -= px; y -= py; return sqrtf(x * x + y * y); }
static float arrow_out(float x, float y, float s) { // (a round arrow, open at the top; s its radius, below 0: turning back)
  if (s < 0) { s = -s; x = -x; }
  const float from = 0.35f, to = 5.95f; // (round the long way, from just past the top to just short of it)
  float a = atan2f(x, -y);
  if (a < 0) a += 6.2832f;
  float ring = a >= from && a <= to ? fabsf(dot_out(x, y, 0, 0) - s) : fminf(dot_out(x, y, sinf(from) * s, -cosf(from) * s), dot_out(x, y, sinf(to) * s, -cosf(to) * s));
  float head = fminf(line_out(x, y, 3, -s, -4.6f, -s - 6.4f), line_out(x, y, 3, -s, -4.6f, -s + 6.4f));
  return fminf(ring - 2.2f, head - 2);
}
static float padlock_out(float x, float y, float s) { // (s: how far aside its shackle is: open)
  float d = fminf(y < -3 ? fabsf(dot_out(x, y, s, -3) - 6) : 99, line_out(x, y, s + 6, -3, s + 6, 1));
  if (s == 0) d = fminf(d, line_out(x, y, -6, -3, -6, 1));
  return fminf(d - 1.3f, box_out(x, y - 6.5f, 9, 6.5f, 3.5f));
}
static float speaker_out(float x, float y, float s) { // (its box and its cone)
  (void)s;
  return fminf(box_out(x + 8, y, 4, 6, 2), fmaxf(fmaxf(-6 - x, x - 5), (fabsf(y) - 10 - x) * 0.7071f));
}
static float wave_out(float x, float y, float s) { // (a wave of sound: a piece of a circle of radius s round 0, 0, 0.75 of a radian either way)
  y = fabsf(y);
  return (y <= x * 0.9316f ? fabsf(dot_out(x, y, 0, 0) - s) : dot_out(x, y, 0.7317f * s, 0.6816f * s)) - 1.3f;
}
static float pad_tri_out(float x, float y, float s) { // (the pad's △, in line; s the radius of the button it's on)
  float r = s * 0.54f;
  x = fabsf(x);
  return fminf(line_out(x, y, 0, -r, r * 0.866f, r * 0.5f), line_out(x, y, 0, r * 0.5f, r * 0.866f, r * 0.5f)) - s / 10;
}
static Mark M_PLAY[] = {{play_out, 7, 18, 16}, {play_out, 10, 26, 20}, {play_out, 12, 30, 24}, {play_out, 15, 36, 28}};
static Mark M_RPLAY[] = {{round_play_out, 15, 32, 32}, {round_play_out, 34, 80, 88, 0.6f}};
static Mark M_PAUSE = {pause_out, 35, 64, 88, 0.6f};
static Mark M_TURN[] = {{turn_out, 0.14f, 80, 88, 0.6f}, {turn_out, 0.28f, 80, 88, 0.6f}, {turn_out, 0.42f, 80, 88, 0.6f}, {turn_out, 0.56f, 80, 88, 0.6f}, {turn_out, 0.7f, 80, 88, 0.6f}, {turn_out, 0.85f, 80, 88, 0.6f}};
static Mark M_BACK10 = {arrow_out, -24, 72, 82, 0.6f}, M_ON10 = {arrow_out, 24, 72, 82, 0.6f};
static Mark M_BACK_L = {arrow_out, -38, 96, 108, 0}, M_ON_L = {arrow_out, 38, 96, 108, 0}; // (a skip's own, large)
static Mark M_LOCK = {padlock_out, 0, 32, 32}, M_UNLOCK = {padlock_out, 5, 32, 32};
static Mark M_SPEAKER = {speaker_out, 0, 28, 32};
static Mark M_WAVE[3] = {{wave_out, 7, 20, 20}, {wave_out, 14, 34, 34}, {wave_out, 21, 48, 48}};
static Mark M_PAD_TRI[] = {{pad_tri_out, 10, 16, 16}, {pad_tri_out, 12, 18, 18}};
static void mark_make(Mark *m) {
  vita2d_texture *t = tex_new(m->w, m->h);
  if (!t) return;
  uint8_t *d = vita2d_texture_get_datap(t);
  unsigned stride = vita2d_texture_get_stride(t);
  static float above[3][96]; // (how far out the two rows above were: the shadow is the outline two pixels up)
  for (int j = -2; j < m->h; j++)
    for (int i = 0; i < m->w && i < 96; i++) {
      float x = i + 0.5f - m->w / 2.0f, y = j + 0.5f - m->h / 2.0f, o = 0, dark = 0;
      if (j >= 0 || m->shadow > 0) o = above[(j + 3) % 3][i] = m->out(x, y, m->s);
      if (j < 0) continue;
      float c = 0.5f - o;
      c = c < 0 ? 0 : c > 1 ? 1 : c;
      if (c < 1 && m->shadow > 0) { float k = 1 - fmaxf(0, above[(j + 1) % 3][i]) / 6; dark = k > 0 ? m->shadow * k * k * (1 - c) : 0; } // (a little below it, gone 6 px out)
      uint8_t *p = d + j * stride + i * 4;
      p[0] = p[1] = p[2] = dark > 0 ? (uint8_t)(c / (c + dark) * 255) : 255;
      p[3] = (uint8_t)((c + dark) * 255);
    }
  vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  m->t = t;
}
// m with its middle at cx, cy, sx and sy times its size, turned by turn
static void mark(Mark *m, float cx, float cy, float sx, float sy, float turn, unsigned c) {
  DRAW_GUARD(cx, cy, sx, sy, turn);
  if (!m->t) mark_make(m);
  if (m->t) vita2d_draw_texture_tint_scale_rotate(m->t, cx, cy, sx, sy, turn, c);
}
// (the one of its size, exactly as it was made; while it grows or shrinks, the next bigger one, smaller)
static void mark_sized(Mark *m, int n, float cx, float cy, float s, unsigned c) {
  while (n > 1 && m->s < s - 0.01f) m++, n--;
  mark(m, cx, cy, s / m->s, s / m->s, 0, c);
}
static void marks_make(void) {
  Mark *one[] = {&M_PAUSE, &M_BACK10, &M_ON10, &M_BACK_L, &M_ON_L, &M_LOCK, &M_UNLOCK, &M_SPEAKER};
  for (int k = 0; k < COUNT(one); k++) mark_make(one[k]);
  for (int k = 0; k < COUNT(M_PLAY); k++) mark_make(&M_PLAY[k]);
  for (int k = 0; k < COUNT(M_RPLAY); k++) mark_make(&M_RPLAY[k]);
  for (int k = 0; k < COUNT(M_TURN); k++) mark_make(&M_TURN[k]);
  for (int k = 0; k < COUNT(M_WAVE); k++) mark_make(&M_WAVE[k]);
  for (int k = 0; k < COUNT(M_PAD_TRI); k++) mark_make(&M_PAD_TRI[k]);
}
static void vc_tri(float cx, float cy, float s, unsigned c) { mark_sized(M_PLAY, COUNT(M_PLAY), cx, cy, s, c); } // (a play triangle, pointing right)
static void round_tri(float cx, float cy, float s, unsigned c) { mark_sized(M_RPLAY, COUNT(M_RPLAY), cx, cy, s, c); } // (the same with round corners: s is its half height)
static void round_tip(float cx, float cy, float s, unsigned c) { Mark *m = &M_RPLAY[0]; mark(m, cx, cy, s / m->s, s / m->s, -1.5708f, c); } // (the same, pointing up: a bubble's tip)
// (a round arrow, open at the top, its head on the side it turns to, "10" inside: as the system players)
static float vc_spin(int dir); // (a skip just tapped: its arrow goes round once)
static float vc_knocked(int side) { static unsigned at[2]; if (at[side] != drawn_no) { at[side] = drawn_no; spring(&vkick[side], 0, 0.42f, 0.34f, 0.05f); } return vkick[side].x; } // (how far aside it is: always to the right, for the arrow back it's to the left)
// Play (0) and pause (1), and all that's between: the two steps next to it, one over the other
static void play_pause(float cx, float cy, float u, unsigned c) {
  const int n = COUNT(M_TURN);
  if (u <= 0.02f) { round_tri(cx + 2, cy, 34, c); return; } // (its middle on the button's)
  if (u >= 0.98f) { mark(&M_PAUSE, cx, cy, 1, 1, 0, c); return; }
  int k = 0;
  while (k < n && M_TURN[k].s < u) k++;
  const float a = k ? M_TURN[k - 1].s : 0, b = k < n ? M_TURN[k].s : 1, f = (u - a) / (b - a);
  // (the lower whole, the upper coming in over it: nothing shows through between them)
  if (k) mark(&M_TURN[k - 1], cx, cy, 1, 1, 0, f < 0.5f ? c : with_alpha(c, (int)((c >> 24) * 2 * (1 - f)))); else round_tri(cx + 2, cy, 34, f < 0.5f ? c : with_alpha(c, (int)((c >> 24) * 2 * (1 - f))));
  const unsigned over = f < 0.5f ? with_alpha(c, (int)((c >> 24) * 2 * f)) : c;
  if (k < n) mark(&M_TURN[k], cx, cy, 1, 1, 0, over); else mark(&M_PAUSE, cx, cy, 1, 1, 0, over);
}
static void vc_skip_icon(float cx, float cy, int dir, int a, int n) { // (n: how many tens it says)
  char t[12]; snprintf(t, sizeof t, "%d", n * 10);
  mark(dir < 0 ? &M_BACK10 : &M_ON10, cx, cy, 1, 1, vc_spin(dir), with_alpha(TEXT, a));
  text_center(cx, cy + 9, RGBA(0, 0, 0, 110 * a / 240), n > 9 ? 15 : 18, t);
  text_center(cx, cy + 7, with_alpha(TEXT, a), n > 9 ? 15 : 18, t);
}
// (a button's key on the Vita: a small black disc with the green triangle, as on the pad; r its radius)
static void tri_badge(float bx, float by, float r, int a) {
  circle(bx, by + 1.5f, r + 1, RGBA(0, 0, 0, a / 2));
  circle(bx, by, r, RGBA(24, 24, 28, a));
  circle(bx, by, r, with_alpha(TEXT, a / 10));
  mark_sized(M_PAD_TRI, COUNT(M_PAD_TRI), bx, by, r, with_alpha(PAD_COL[PAD_TRIANGLE] | 0xFF000000u, a)); // (its own green)
}
// (what the controls say: set by the screen that plays before it draws them)
static char vctl_title[160], vctl_sub[80], vctl_from[120]; // (vctl_from: under what it's from, where that has it from: a torrent, for Debrid)
static int vctl_can_save, vctl_saved, vctl_save_tri; static int vctl_save_tapped, vctl_subs, vctl_subs_tapped; // (subs: it has subtitles, 1 they're off, 2 on; a download button: shown, done, tapped)
static float vc_spin(int dir) { // (round once for each, a little past the top and back; two quickly: both, one after the other)
  static Spring s[2]; static unsigned stepped[2]; // (the controls' button and the flash both show it: a step a frame, whoever asks)
  const int k = dir > 0;
  if (stepped[k] != drawn_no) {
    if (drawn_no - stepped[k] > 1) s[k] = (Spring){vspin_to[k] - (vflash_at && now_at() - vflash_at < 3), 0};
    stepped[k] = drawn_no; spring(&s[k], vspin_to[k], 0.2f, 0.66f, 0.002f);
  }
  const float at = s[k].x;
  return dir * (at - floorf(at)) * 6.2831853f;
}
// A skip, at its side: that side of the screen swells with light, its edge a wave that comes in; the arrow goes round, knocked the way
// it points, how far in its middle; and three marks run out ahead of it, one after another. Skipped again while it's there, all of it
// goes again from where it is, and the seconds add up
static void vctl_flash_draw(void) {
  if (!vflash_at) return;
  const float p = run(vflash_at, 54);
  if (p >= 1) { vflash_at = 0; return; }
  if (!vflash_big) return;
  static int turn; static unsigned of;
  const int d = vflash_dir;
  if (vflash_n == 1 && of != vflash_at) turn++; // (another row of them: its number begins anew, it doesn't roll on from the last)
  of = vflash_at;
  const float cx = d > 0 ? W - 172 : 172, cy = H / 2, in_ = vflash_n > 1 ? 1 : cv_out3(cv_part(p, 0, 0.13f)), a = in_ * (1 - cv_in2(cv_part(p, 0.62f, 1))), e = cv_out3(cv_part(p, 0, 0.6f)), hit_ = cv_bump(cv_part(p, 0, 0.3f));
  SOFT(1);
  { const float r = 420, ex = d > 0 ? W + r - 268 - 34 * e : -r + 268 + 34 * e; // (the side's light, a great disc's edge; another behind it, thinner, further in)
    circle(ex, cy, r, with_alpha(TEXT, (int)((20 + 26 * hit_) * a)));
    circle(ex - d * 46 * e, cy, r, with_alpha(TEXT, (int)(24 * a * (1 - e)))); }
  ring(cx, cy, 62 + 62 * e, 3.5f * (1 - e) + 0.4f, with_alpha(TEXT, (int)(170 * a * (1 - e))));
  const float knock = d * vc_knocked(d > 0);
  for (int k = 0; k < 3; k++) { // (out of the disc and on, each catching the light as it goes, and gone)
    const float u = cv_part(p, 0.03f + 0.075f * k, 0.5f + 0.075f * k), g = cv_out3(u), lit = cv_01(u * 6) * (1 - cv_in2(cv_part(u, 0.55f, 1)));
    const float x = cx + knock * 0.6f + d * (58 + (20 + 26 * k) * g), s = 0.85f + 0.14f * k * g + 0.2f * cv_bump(u);
    if (lit > 0.01f) mark(&M_RPLAY[0], x, cy, s, s, d > 0 ? 0 : 3.14159265f, with_alpha(TEXT, (int)(255 * lit * a)));
  }
  GROUP(knock, 0, (0.7f + 0.3f * (vflash_n > 1 ? 1 : cv_back(cv_part(p, 0, 0.24f)))) * (1 + 0.13f * hit_), cx, cy, a);
  circle(cx, cy + 2, 60, RGBA(0, 0, 0, 60));
  circle(cx, cy, 58, mix_col4(RGBA(10, 6, 10, 175), with_alpha(mix_col(ACC, RGBA(20, 8, 16, 255), 0.35f), 215), hit_));
  gloss(cx, cy, 58, with_alpha(TEXT, 34));
  mark(d < 0 ? &M_BACK_L : &M_ON_L, cx, cy, 1, 1, vc_spin(d), TEXT);
  char t[16]; snprintf(t, sizeof t, "%d", 10 * vflash_n);
  roll_text(key_of(30, 40 + (turn & 63), d > 0), cx, cy + 7, TEXT, 25, t, 0.5f);
  text_center(cx, cy + 22, with_alpha(TEXT, 190), 12, "sec");
}
// The controls drawn at alpha a (0-240), laid out as a phone's player: the time bar across the foot,
// thick, growing under a finger (dragged: the picture follows it); the title over it at the
// left, a download button at the right; back ten, play/pause, on ten in the middle; the volume at the
// top right. have: the share downloaded (0-1), or negative for all of it.
#define VC_BAR_Y (H - 60) // (everything here about 1.6x the old size: easy to hit on the small screen)
#define VC_BAR_X 28
#define VC_BAR_W (W - 56)
#define VC_BAND 46       // (the bar's touch band, either side of it)
static int vc_on_skip(void) { return hypotf(fabsf(in.tap_x - W / 2) - 190, in.tap_y - VC_BTN_Y) < 60; } // (on one of the two buttons)
#define VC_SKIP_DX 190   // (back ten and on ten: this far either side of play)
#define VC_VOL_Y 92      // (the volume's row, top right)
#define VC_LOOP_Y (VC_BAR_Y + 36) // (loop on, loop off: a button under the bar)
#define VC_LOOP_W 124
#define VC_LOOP_HIT(x, y) (fabsf((x) - W / 2.0f) < VC_LOOP_W / 2 + 14 && (y) > VC_BAR_Y + 17)
// (what it goes at, in words: 1.6×, where that's all this video can be decoded in time for; looked at twice a second, it wanders)
static void vc_speed_said(const LvVideo *v, char *s, size_t n) {
  static unsigned of, at; static int sp, said;
  if (of != lv_video_id(v) || sp != lv_video_speed(v)) { of = lv_video_id(v); sp = said = lv_video_speed(v); at = now_at() + 90; } // (what it's measured over still has the time before in it)
  if ((int)(now_at() - at) >= 45) { at = now_at(); const int r = lv_video_rate(v); said = r * 100 < sp * 93 ? (r + 5) / 10 * 10 : sp; }
  if (said % 100) snprintf(s, n, "%d.%d\u00d7", said / 100, said / 10 % 10); else snprintf(s, n, "%d\u00d7", said / 100);
}
static int vc_scrub; static float vc_scrub_f; // (moved along the bar: by a finger (1) or the left stick (2); where to)
static unsigned vc_of, vc_from;               // (the video the controls are for, by its number; the frame it came)
static float vc_grow;                         // (0-1: the bar grows as it's moved, and what its pictures would cover fades out)
// (another video: whatever was moving the last one doesn't move it. Before, the next one went to the place
//  under a finger still on the bar, or to where the last one had been let go of)
static void vc_meet(const LvVideo *v) { if (vc_of != lv_video_id(v)) { vc_of = lv_video_id(v); vc_from = frame_no; vc_scrub = 0; } }
static vita2d_texture *vc_frame; static int vc_fw, vc_fh;
// ----- the scrub strip: a row of small frames along the video, shown over the bar while it's dragged -----
// Each slot is a seventh of the video. Kept on the memory card (app/strips.c), they're there as it opens; those that aren't
// are taken as it goes: a frame shown while the video is in a slot's middle (playing, or moved there by the drag) is
// copied, small, into it. Read from the frame on the CPU, a quarter of it on each of four screens: the CPU is slow to read
// the GPU's memory, and all at once took long enough to miss a screen, seven times a video.
static vita2d_texture *vs_tex[VS_N];
static uint32_t vs_px[VS_N * VS_W * VS_H]; // (the same, one after the other, in memory that's quick to read: what's kept is made of it)
static unsigned char vs_have[VS_N]; static unsigned vs_at[VS_N]; // (which are here, and since when)
static uint64_t vs_dur; static unsigned vs_of, vs_seek_at; // (vs_of: the video they're of)
static struct { uint64_t name; uint8_t key[32]; int has_key; unsigned kept, up, new_at; } vs_own; // (what it's kept under, 0: it isn't; those there; those read, still to go into their textures; when the last new one came)
static unsigned vs_mask(void) { unsigned m = 0; for (int k = 0; k < VS_N; k++) m |= (unsigned)vs_have[k] << k; return m; }
static void vs_keep(void) { // (the new ones written down)
  const unsigned m = vs_mask() & ~vs_own.up;
  if (!vs_own.name || !(m & ~vs_own.kept) || cache_broken) return;
  uint32_t *px = malloc(sizeof vs_px);
  if (!px) return;
  for (int k = 0; k < VS_N; k++) for (int y = 0; y < VS_H; y++) memcpy(px + y * VS_ROW + k * VS_W, vs_px + (k * VS_H + y) * VS_W, VS_W * 4);
  if (strip_job(strip_write_main, vs_own.name, vs_own.has_key ? vs_own.key : NULL, (uint8_t *)px, m)) vs_own.kept = m;
}
static void vs_new(const LvVideo *v, uint64_t d) {
  if (vs_of == lv_video_id(v) && vs_dur == d) return;
  if (vs_of == lv_video_id(v) && vs_dur > d / 50 * 49 && vs_dur < d / 49 * 50) { vs_dur = d; return; } // (only told more exactly how long it is)
  vs_keep();
  vs_of = lv_video_id(v); vs_dur = d; memset(vs_have, 0, sizeof vs_have);
  memset(&vs_own, 0, sizeof vs_own);
}
static int vs_place(int k) { // (a slot's pixels into its texture)
  if (!vs_tex[k] && !(vs_tex[k] = tex_new(VS_W, VS_H))) return 0;
  uint8_t *d = vita2d_texture_get_datap(vs_tex[k]);
  const unsigned stride = vita2d_texture_get_stride(vs_tex[k]);
  for (int y = 0; d && y < VS_H; y++) memcpy(d + (size_t)y * stride, vs_px + (k * VS_H + y) * VS_W, VS_W * 4);
  return d != NULL;
}
// Whose they are: the video that plays, what its frames are kept under (0: they aren't), and the vault's key. As it's drawn
static void vs_whose(const LvVideo *v, uint64_t name, const uint8_t *key) {
  const uint64_t d = lv_video_duration(v);
  if (d < 4000) return;
  vs_new(v, d);
  if (name && !vs_own.name) {
    vs_own.name = name;
    if ((vs_own.has_key = key != NULL)) memcpy(vs_own.key, key, 32);
    strip_job(strip_read_main, name, key, NULL, 0);
  }
  StripJob *j = strip_in ? __atomic_exchange_n(&strip_in, NULL, __ATOMIC_ACQ_REL) : NULL;
  if (j && j->px && j->name == vs_own.name) {
    vs_own.kept = j->have;
    vs_own.up = j->have & ~vs_mask();
    for (int k = 0; k < VS_N; k++) if (vs_own.up >> k & 1) for (int y = 0; y < VS_H; y++) memcpy(vs_px + (k * VS_H + y) * VS_W, j->px + ((size_t)y * VS_ROW + k * VS_W) * 4, VS_W * 4);
  }
  strip_over(j);
  // (one a screen into its texture)
  for (int k = 0; k < VS_N; k++) if (vs_own.up >> k & 1) { if (vs_place(k)) { vs_have[k] = 1; vs_at[k] = 0; } vs_own.up &= ~(1u << k); break; }
  if (vs_own.new_at && now_at() - vs_own.new_at > 600) { vs_own.new_at = 0; vs_keep(); } // (ten seconds without another: written)
}
static void vs_feed(const LvVideo *v, vita2d_texture *t, int fw, int fh) {
  uint64_t d = v ? lv_video_duration(v) : 0;
  if (v) vc_meet(v);
  if (!v || !t || d < 4000 || fw < 16 || fh < 16) return;
  vs_new(v, d);
  if (frame_no - vs_seek_at < 14 || lv_video_shown(v) < 0) return; // (the system player just moved: the frame may still be the one before)
  uint64_t q = (uint64_t)lv_video_shown(v);
  int j = (int)(q * VS_N / d);
  if (j < 0 || j >= VS_N || vs_have[j] || vs_own.up >> j & 1) return;
  uint64_t mid = d * (2 * j + 1) / (2 * VS_N);
  if ((q > mid ? q - mid : mid - q) > d / (VS_N * 3)) return; // (near the slot's middle only)
  const SceGxmTexture *g = &t->gxm_tex;
  const unsigned char *src = sceGxmTextureGetData(g);
  unsigned tw = sceGxmTextureGetWidth(g), th = sceGxmTextureGetHeight(g);
  SceGxmTextureFormat fmt = sceGxmTextureGetFormat(g);
  if (!src || tw < 16 || th < 16) return;
  if ((unsigned)fw > tw) fw = tw;
  if ((unsigned)fh > th) fh = th;
  uint32_t *dst = vs_px + j * VS_W * VS_H;
  const unsigned dstr = VS_W;
  static int slot = -1, rows; static unsigned of; // (the one being made, and how much of it is)
  if (slot != j || of != vs_of) { slot = j; of = vs_of; rows = 0; }
  int from = rows, to = rows + VS_H / 4;
  // (the frame fitted into the slot, cut at the sides or the top and bottom, as a cover)
  float sc = fmaxf((float)VS_W / fw, (float)VS_H / fh), ox = (fw - VS_W / sc) / 2, oy = (fh - VS_H / sc) / 2;
  if (fmt == SCE_GXM_TEXTURE_FORMAT_A8B8G8R8) {
    unsigned stride = sceGxmTextureGetType(g) == SCE_GXM_TEXTURE_LINEAR_STRIDED ? sceGxmTextureGetStride(g) : ((tw + 7) & ~7u) * 4;
    for (int y = from; y < to; y++) {
      unsigned sy = (unsigned)(oy + (y + 0.5f) / sc); if (sy >= (unsigned)fh) sy = fh - 1;
      const uint32_t *row = (const uint32_t *)(src + (size_t)sy * stride);
      for (int x = 0; x < VS_W; x++) { unsigned sx = (unsigned)(ox + (x + 0.5f) / sc); if (sx >= (unsigned)fw) sx = fw - 1; dst[y * dstr + x] = row[sx] | 0xFF000000u; }
    }
  } else if (fmt == SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC1 || fmt == SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC0) {
    // (Y a byte a pixel, then blue's and red's together at half the size each way, blue's first: they
    //  were taken the other way round, and the strip's people came out blue. The Y is read in place, a
    //  colour for each two pixels across. Every read kept inside the smallest the frame can be,
    //  whatever its rows' real length)
    int hd = fmt == SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC1; // (BT.709's colours, else BT.601's)
    int rv = hd ? 459 : 409, gu = hd ? 55 : 100, gv = hd ? 136 : 208, bu = hd ? 541 : 516;
    size_t stride = (tw + 15) & ~15u, lim = (size_t)tw * th * 3 / 2;
    for (int y = from; y < to; y++) {
      unsigned sy = (unsigned)(oy + (y + 0.5f) / sc); if (sy >= (unsigned)fh) sy = fh - 1;
      int U = 0, V = 0;
      for (int x = 0; x < VS_W; x++) {
        unsigned sx = (unsigned)(ox + (x + 0.5f) / sc); if (sx >= (unsigned)fw) sx = fw - 1;
        size_t yi = (size_t)sy * stride + sx, ci = stride * th + (size_t)(sy / 2) * stride + (sx & ~1u);
        if (yi >= lim || ci + 1 >= lim) { dst[y * dstr + x] = 0xFF000000u; continue; }
        if (!(x & 1)) { unsigned c = *(const uint16_t *)(src + ci); U = (int)(c & 255) - 128; V = (int)(c >> 8) - 128; }
        int Y = 298 * (src[yi] - 16) + 128;
        int r = (Y + rv * V) >> 8, gg = (Y - gu * U - gv * V) >> 8, b = (Y + bu * U) >> 8;
        r = r < 0 ? 0 : r > 255 ? 255 : r; gg = gg < 0 ? 0 : gg > 255 ? 255 : gg; b = b < 0 ? 0 : b > 255 ? 255 : b;
        dst[y * dstr + x] = 0xFF000000u | (unsigned)b << 16 | (unsigned)gg << 8 | (unsigned)r;
      }
    }
  } else return; // (another kind of frame: its slot stays a blank)
  rows = to;
  if (rows < VS_H) return;
  rows = 0;
  if (!vs_place(j)) return;
  vs_have[j] = 1; vs_at[j] = vs_own.new_at = now_at();
  if (vs_mask() == VS_ALL) { vs_own.new_at = 0; vs_keep(); }
}
// The strip, centred over the bar at y; the slot under the drag lit
static void vs_draw(const LvVideo *v, float y, float f, int a) {
  uint64_t d = lv_video_duration(v);
  vs_new(v, d);
  const int gap = 6, tot = VS_N * VS_W + (VS_N - 1) * gap;
  float x0 = (W - tot) / 2.0f;
  int cur = (int)(f * VS_N); if (cur >= VS_N) cur = VS_N - 1;
  rrect_round(x0 - 8, y - 8, tot + 16, VS_H + 16, 16, RGBA(0, 0, 0, 110 * a / 255));
  { // (the light glides from the one left to the one it's in)
    const float to = x0 + cur * (VS_W + gap) - 3, lx = follow_from(key_of(30, 1, 1), to, to, 0.36f);
    SOFT(lx != to);
    rrect_round(lx, y - 3, VS_W + 6, VS_H + 6, 10, with_alpha(ACC, a)); }
  for (int j = 0; j < VS_N; j++) {
    float x = x0 + j * (VS_W + gap);
    const float in_ = vs_have[j] && vs_tex[j] ? vs_at[j] ? run(vs_at[j], 12) : 1 : 0; // (kept ones are just there)
    if (in_ < 1) {
      rrect_round(x, y, VS_W, VS_H, 8, with_alpha(SURF2, a * 200 / 255));
      char tl[16]; fmt_time(d * (2 * j + 1) / (2 * VS_N), tl, sizeof tl);
      text_center((int)(x + VS_W / 2), (int)(y + VS_H / 2 + 5), with_alpha(FAINT, a), 12, tl);
    }
    if (in_ > 0) vita2d_draw_texture_tint(vs_tex[j], x, y, RGBA(255, 255, 255, (int)(in_ * a * (0.67f + 0.33f * on_off(key_of(30, 2 + j, 1), j == cur)))));
  }
}
// It plays, and no picture comes: three seconds of that, and it's no better than one that failed
static int vc_blind(LvVideo *v, int pic) {
  static unsigned since, of;
  if (!v || pic || of != lv_video_id(v) || !lv_video_pos(v) || lv_video_paused(v) || lv_video_seeking(v) || lv_video_buffering(v)) { since = now_at(); of = lv_video_id(v); return 0; }
  return now_at() - since > 180;
}
// One that failed, or shows nothing: how it's played next (viewer.c, OPEN_...), from where it was: by the system's player, then
// by ours without the hardware; or the same way again, where it has played for a good while (the network left it stuck).
// 0: none is left; below 0: not just yet
static int vc_other_way(const LvVideo *v) {
  static unsigned of, at; static int how;
  const int went = lv_video_pos(v) > 0, first = of != show_no;
  if (first) how = lv_video_sys(v) ? went ? OPEN_SYS : OPEN_SOFT : lv_video_height(v) > 736 ? OPEN_SOFT : OPEN_SYS; // (tall ones stutter in the system's)
  else if (went && now_at() - at > 300) ;
  else if (how != OPEN_SOFT) how = OPEN_SOFT;
  else return went ? -1 : 0;
  of = show_no; at = now_at();
  return how;
}
// (why the last one can't be played, for a line of its own)
static void vc_cant(char *to, size_t cap, const char *then) {
  const char *why = lv_video_why(NULL);
  snprintf(to, cap, "This video can't be played on the Vita%s%s%s", why[0] ? ": " : "", why, then);
}
// Waiting for more of a video, or for it to be made ready (media/ready.h): the ring comes up over the picture, its dots lit one
// after another as there's more of what it needs, and goes as it plays on. Under it what it waits for: `said`, or after a
// second how far that is
static void vc_waits_draw(LvVideo *v, int on, int shown_, float cy, const char *said) {
  static Spring hold, plate; static unsigned since; static float near_; static char w[64], w2[64];
  const int at = v ? lv_video_waits(v) : -1, making = v ? lv_video_making(v) : 0;
  if (!on) since = 0; else if (!since) { since = now_at(); near_ = 0; }
  if (on && at >= 0) glide(&near_, at / 100.0f, 0.18f, 0.002f);
  const int told = on && (said || making || (at >= 0 && now_at() - since > 72));
  if (told) w2[0] = 0;
  if (on && said) snprintf(w, sizeof w, "%s", said);
  else if (on && making) {
    snprintf(w, sizeof w, "Getting it ready for the Vita \u00b7 %d%%", (int)(near_ * 100));
    snprintf(w2, sizeof w2, making == 1 ? "It's too heavy as it is. Next time it starts at once" : "It's too heavy as it is");
  } else if (told) snprintf(w, sizeof w, "Buffering %d%%", (int)(near_ * 100));
  const float u = spring(&hold, on, 0.24f, 1, 0.004f), pu = spring(&plate, told, 0.24f, 0.8f, 0.004f);
  if (u <= 0.01f || !shown_) return;
  GROUP(0, 0, 0.8f + 0.2f * u, W / 2, cy, u);
  dot_ring_part(W / 2, cy, 26, 8, near_);
  if (pu > 0.01f) { // (on a dark plate: read on any picture. Two lines of it over the ring, where the filmstrip isn't)
    const int two = w2[0] != 0, to = two ? -1 : 1;
    const float tw = fmaxf(text_w(15, w), two ? text_w(13, w2) : 0) + 28, h = two ? 50 : 28, y = two ? cy - 46 - h : cy + 43;
    GROUP(0, to * 8 * (1 - pu), 0.85f + 0.15f * pu, W / 2, y + h / 2, cv_01(pu));
    rrect_round(W / 2 - tw / 2, y, tw, h, 14, RGBA(0, 0, 0, 160));
    text_center(W / 2, y + 19 + two, TEXT, 15, w);
    if (two) text_center(W / 2, y + 39, DIM, 13, w2);
  }
}
static int vc_locked, vctl_can_lock; static unsigned vc_lock_seen; // (the lock: the screen's touches do nothing)
// Faster, by the app's own player: the system's has one speed. One it plays because ours didn't come up at first is opened
// again in ours, and goes on from there that fast (vc_ours: the one that's to be; the screen that plays it sees to that)
static unsigned vc_ours; static int vc_ours_sp; static unsigned vc_ours_at;
static int vc_speed_to(LvVideo *v, int sp) { // (0: it's the system's by choice)
  if (!lv_video_sys(v)) { lv_video_set_speed(v, sp); return 1; }
  if (cfg.vsys) return 0;
  if (sp > 100 && vc_ours != lv_video_id(v)) { vc_ours = lv_video_id(v); vc_ours_sp = sp; vc_ours_at = now_at(); }
  return 1;
}
static int vc_ours_now(const LvVideo *v) { return v && vc_ours && vc_ours == lv_video_id(v); }
static void vc_ours_due(LvVideo *v) { // (it's here: as fast as was asked for)
  if (!vc_ours_sp || !v || lv_video_id(v) == vc_ours || lv_video_duration(v) <= 0 || !lv_video_pos(v)) return;
  if (lv_video_sys(v)) { // (and why: what to send along)
    char s[128];
    snprintf(s, sizeof s, "This one only plays at its own speed%s%s%s", *lv_video_chip() ? " (" : "", lv_video_chip(), *lv_video_chip() ? ")" : "");
    say(s);
  } else if (now_at() - vc_ours_at < 1200) lv_video_set_speed(v, vc_ours_sp);
  vc_ours_sp = 0; vc_ours = 0;
}
static void vc_faster(LvVideo *v) { // (up)
  const int sp = lv_video_speed(v) == 100 ? 200 : lv_video_speed(v) == 200 ? 400 : 100;
  sfx(SFX_TOGGLE);
  if (vc_speed_to(v, sp)) say(sp == 100 ? "Normal speed" : sp == 200 ? "2\u00d7" : "4\u00d7 (no sound)");
  else say("The system player has one speed. Settings, Video player: Smooth");
}
// Held on the right half: twice as fast for as long as the finger's there. shown: its controls are up, and it's nowhere on
// those (they go, then). go: how far the page has come along with it. A finger isn't still: a pixel or two of the way it
// drifts was taken for the start of a swipe, and in the Library, where there's always one to swipe to, hardly any hold
// was one. Until it has gone further than a tap may, it's a hold. (may: nothing else is going on that a finger could be for.)
// 1 while it is; whoever plays it lets go of the page then
#define VC_HOLD_GO 30
static int vc_fast_hold(LvVideo *v, int may, int shown, float go) {
  static unsigned of, at, gone; static int was = 100;
  const int one = in.touching && in.tcount == 1;
  if (fabsf(go) > VC_HOLD_GO || (shown && (in.down_y < VC_VOL_Y + 40 || in.down_y > VC_BAR_Y - 150 || hypotf(in.down_x - (W / 2 + VC_SKIP_DX), in.down_y - VC_BTN_Y) < 66 || hypotf(in.down_x - W / 2, in.down_y - VC_BTN_Y) < 76))) may = 0;
  if (of && (!v || of != lv_video_id(v))) of = 0;
  vc_ours_due(v);
  if (!of && v && may && one && !in.moved && in.down_x > W / 2 && frame_no - in.down_frame >= (vflash_at && run(vflash_at, 54) < 1 ? 26 : 13) && frame_no - in.down_frame < 90 && !lv_video_paused(v) && lv_video_duration(v) > 0 && lv_video_speed(v) < 200 && !lv_video_seeking(v)) {
    was = lv_video_speed(v);
    if (lv_video_sys(v)) { vc_faster(v); touch_used(); return 0; }
    lv_video_set_speed(v, 200); of = lv_video_id(v); at = now_at(); touch_used(); sfx(SFX_TICK);
  }
  if (of && !in.touching) { lv_video_set_speed(v, was); of = 0; gone = now_at(); in.tap = in.dbl = in.flicked = 0; }
  static Spring up;
  const float u = spring(&up, of != 0, of ? 0.32f : 0.4f, of ? 0.72f : 1, 0.004f);
  if (u > 0.01f && (of || gone)) {
    GROUP(0, -18 * (1 - u), 0.8f + 0.2f * u, W / 2, 44, cv_01(u));
    rrect_round(W / 2 - 58, 26, 116, 38, 19, RGBA(0, 0, 0, 165));
    { char sl[12] = "2\u00d7"; if (of) vc_speed_said(v, sl, sizeof sl); text(W / 2 - (strlen(sl) > 4 ? 48 : 40), 52, TEXT, 20, sl); }
    for (int k = 0; k < 3; k++) mark(&M_RPLAY[0], W / 2 + 6 + k * 15, 45, 0.55f, 0.55f, 0, with_alpha(ACC, (int)(110 + 145 * cv_bump(fmodf((now_at() - at) / 42.0f + 1 - k * 0.22f, 1)))));
    live();
  }
  return of != 0;
}
static float vc_dim; // (darker, from a drag on the left: 0 to 0.7)
#define VC_CC_X (W - 60 - (vctl_can_save ? 70 : 0)) // (the subtitles' button)
#define VC_DL_UP 74 // (the download button: this far over the bar's middle)
#define VC_LOCK_X 44
#define VC_LOCK_Y 108
// a small padlock: its shackle (open when unlocked), its body, its keyhole
static void padlock(float cx, float cy, int open, unsigned c) {
  mark(open ? &M_UNLOCK : &M_LOCK, cx, cy, 1, 1, 0, c);
  circle(cx, cy + 6, 2, RGBA(20, 12, 16, 255));
}
// What's here of a video that's still downloading: so many pieces (0: all of it, or it isn't one of those;
// below 0: not known yet), and how the bar shows them, each growing along to where it has got to; one that
// reaches the next goes on as one with it
static struct { unsigned of; int n, ns; int32_t ms[LV_PIECES][2]; struct { float a, b; } s[LV_PIECES + 1]; } vc_here;
static int vc_pieces(const LvVideo *v) {
  int32_t ms[LV_PIECES][2];
  if (vc_here.of != lv_video_id(v)) { memset(&vc_here, 0, sizeof vc_here); vc_here.of = lv_video_id(v); vc_here.n = -1; }
  const int n = lv_video_parts((LvVideo *)v, ms, LV_PIECES);
  if (n > 0) memcpy(vc_here.ms, ms, sizeof ms);
  if (n >= 0) vc_here.n = n; // (else what it was the last time still goes)
  return vc_here.n;
}
// The nearest place to ms it can go to: any, or, when the rest of it doesn't come any more, one in what's here,
// with a second and a half to go on with
static int64_t vc_can(const LvVideo *v, int64_t ms) {
  if (lv_video_anywhere(v)) return ms;
  const int n = vc_pieces(v);
  const int64_t all = (int64_t)lv_video_duration(v);
  int64_t best = -1;
  for (int k = 0; k < n; k++) {
    const int64_t a = vc_here.ms[k][0], b = vc_here.ms[k][1] >= all ? all : vc_here.ms[k][1] - 1500 > a ? vc_here.ms[k][1] - 1500 : a, c = ms < a ? a : ms > b ? b : ms;
    if (best < 0 || llabs(c - ms) < llabs(best - ms)) best = c;
  }
  return n ? best < 0 ? (int64_t)lv_video_pos(v) : best : ms;
}
static int vc_more; // (the finger, or the stick, wanted further than a download that broke off for good has come: asked for once more (web.c, wv_again))
// (gone to where the site only sends it in its turn: said, or it looks stuck)
static void vc_in_turn(const LvVideo *v, int64_t ms) { if (lv_video_in_turn((LvVideo *)v, ms)) say("This site only sends it in order: it plays on once it has come that far"); }
static float vc_can_f(const LvVideo *v, uint64_t d, float f) {
  f = cv_01(f);
  if (lv_video_anywhere(v)) return f;
  const float can = (float)((double)vc_can(v, (int64_t)((double)f * d)) / (double)d);
  if (f > can + 0.02f) vc_more = 1;
  return can;
}
// (the lighter parts of the bar: what's here. What isn't, after where it plays, has a shimmer running along it)
static void vc_here_draw(const LvVideo *v, float at, float bx, float by, float bw, float th, int a) {
  const uint64_t d = lv_video_duration(v);
  const int n = d ? vc_pieces(v) : 0;
  const float lit = follow_from(key_of(30, 20, (int)(vc_of & 511)), n > 0, n > 0, 0.07f); // (all here: it goes over into the bar itself)
  if (lit < 0.004f) return;
  float to[LV_PIECES + 1][2];
  int nt = n > 0 ? n : 1, m = 0;
  for (int k = 0; k < nt; k++) { to[k][0] = n > 0 ? vc_here.ms[k][0] / (float)d : 0; to[k][1] = n > 0 ? fminf(1, vc_here.ms[k][1] / (float)d) : 1; }
  // (those there were: each on to the end of the piece it's in now; one no piece holds any more is gone)
  for (int k = 0; k < vc_here.ns; k++) {
    float x = vc_here.s[k].a, e = vc_here.s[k].b, end = -1;
    for (int j = 0; j < nt; j++) if (x >= to[j][0] - 0.0005f && x < to[j][1]) end = to[j][1];
    if (end < 0) continue;
    glide(&e, end, 0.12f, 0.0004f);
    if (m && x <= vc_here.s[m - 1].b) { if (e > vc_here.s[m - 1].b) vc_here.s[m - 1].b = e; }
    else { vc_here.s[m].a = x; vc_here.s[m++].b = e; }
  }
  // (and new ones, in their places among them)
  for (int j = 0; j < nt; j++) {
    int k = 0, had = 0;
    for (int i = 0; i < m; i++) had |= vc_here.s[i].a >= to[j][0] - 0.0005f && vc_here.s[i].a < to[j][1];
    if (had || m > LV_PIECES) continue;
    while (k < m && vc_here.s[k].a < to[j][0]) k++;
    memmove(vc_here.s + k + 1, vc_here.s + k, (size_t)(m - k) * sizeof *vc_here.s);
    vc_here.s[k].a = vc_here.s[k].b = to[j][0];
    m++;
  }
  vc_here.ns = m;
  const unsigned c = with_alpha(TEXT, (int)(a * 2 / 5 * lit));
  float gap = 0, until = 1; // (where what isn't here yet begins, after where it plays, and ends)
  for (int k = 0; k < m; k++) {
    const float x = vc_here.s[k].a;
    float e = vc_here.s[k].b;
    while (k + 1 < m && (vc_here.s[k + 1].a - e) * bw < 2) e = vc_here.s[++k].b; // (too little between them to be seen)
    if (x <= at + 0.002f) gap = e; else if (x < until && x > gap) until = x;
    if ((e - x) * bw >= 1) rrect(bx + bw * x, by, bw * (e - x), th, fminf(th, bw * (e - x)) / 2, c);
  }
  if (gap < at) gap = at;
  const float span = bw * (until - gap);
  if (n > 0 && span > 4) {
    const float ph = fmodf(frame_no / 70.0f, 1.0f), sw = fminf(60, span), x = bx + bw * gap + (span - sw) * ph;
    const int sa = (int)(a / 5 * cv_bump(ph));
    grad(x, by, sw / 2, th, TEXT, 0, sa, 1); grad(x + sw / 2, by, sw / 2, th, TEXT, sa, 0, 1);
  }
}
// The right stick: on or back along the video, further the harder it's pushed (at most all of it in six
// seconds, and 80 seconds of it a second), the picture following as it does a finger on the bar; let go,
// it plays from there. 1 while it's pushed: the controls stay up (they do the moving)
static int vctl_stick(const LvVideo *v) {
  uint64_t d = lv_video_duration(v);
  float p = (fabsf(in.rx) - 0.4f) / 0.6f;
  if (v) vc_meet(v);
  if (p <= 0 || !d || vc_scrub == 1) return 0;
  if (!vc_scrub) { vc_scrub = 2; vc_scrub_f = fminf(1, lv_video_pos(v) / (float)d); }
  p = (0.08f + 0.92f * p * p) * fminf(1 / 6.0f, 80000.0f / d) * ft / 60;
  vc_scrub_f = vc_can_f(v, d, vc_scrub_f + (in.rx > 0 ? p : -p));
  return 1;
}
// (u: how much they're there, 0 to 1. What's at the foot comes up into its place, what's at the top comes down, and
//  the middle swells into it)
static void vctl_draw(const LvVideo *v, float u) {
  if (!v || u <= 0.004f) return;
  vc_meet(v);
  const int a = 240;
  uint64_t d = lv_video_duration(v), q = (uint64_t)lv_video_bar((LvVideo *)v);
  float f = d ? fminf(1, q / (float)d) : 0;
  {
    GROUP(0, 0, 1, 0, 0, u);
    grad(0, H - 150, W, 150, RGBA(0, 0, 0, 255), 0, 150 * a / 240, 0);
    grad(0, 0, W, 70, RGBA(0, 0, 0, 255), 90 * a / 240, 0, 0);
  }
  unsigned ink = with_alpha(TEXT, a);
  static Spring grow;
  vc_grow = spring(&grow, vc_scrub != 0, vc_scrub ? 0.34f : 0.26f, vc_scrub ? 0.72f : 1, 0.004f); // (0 to 1, a little past it as it's taken hold of)
  const float rest = cv_01(1 - vc_grow); // (what its pictures would cover goes meanwhile)
  const int ra = (int)(a * rest);
  // the middle: back ten, play/pause, on ten (bare, white, as the reference: no discs behind; each has a
  // soft shadow of its own shape, so it reads on a light picture too)
  // (play and pause turn into each other, the triangle drawn out into two bars. Waiting, neither: the ring of dots
  //  goes round there)
  const float room = follow_from(key_of(30, 88, 1), vc_aside, vc_aside, 0.3f);
  if (ra > 3 && room < 0.99f) {
    GROUP(0, 0, 0.88f + 0.12f * u, W / 2, VC_BTN_Y, u * rest * (1 - room));
    const float pz = follow_from(key_of(30, 10, 1), !lv_video_paused(v) && !lv_video_ended(v), !lv_video_paused(v) && !lv_video_ended(v), 0.34f), wait = follow_from(key_of(30, 11, 1), lv_video_buffering(v), lv_video_buffering(v), 0.3f);
#define VC_DOWN_ON(x, r) (in.touching && !in.moved && hypotf(in.down_x - (x), in.down_y - VC_BTN_Y) < (r))
    if (wait < 0.99f) {
      GROUP(0, 0, sink(key_of(30, 12, 1), VC_DOWN_ON(W / 2, 70)) * (1 - 0.3f * wait), W / 2, VC_BTN_Y, 1 - wait);
      play_pause(W / 2, VC_BTN_Y, cv_01(pz), ink);
    }
    for (int s = -1; s <= 1; s += 2) {
      const float sx = W / 2 + s * VC_SKIP_DX;
      const float off_ = vc_knocked(s > 0);
      GROUP(s * off_, 0, sink(key_of(30, 14 + s, 1), VC_DOWN_ON(sx, 60)) * (1 + 0.012f * fabsf(off_)), sx, VC_BTN_Y, 1);
      const float p = vflash_at && vflash_dir == s ? run(vflash_at, 54) : 1;
      if (p >= 1) { vc_skip_icon(sx, VC_BTN_Y, s, a, 1); continue; }
      SOFT(1);
      if (vflash_big) { vc_skip_icon(sx, VC_BTN_Y, s, (int)(a * cv_part(p, 0.75f, 1)), 1); continue; } // (the large one's there instead: never two)
      // (skipped by it: it swells and lights up, a ring and three marks go out from it, and it says how far in all)
      const float hit_ = cv_bump(cv_part(p, 0, 0.36f)), e = cv_out3(cv_part(p, 0, 0.6f)), gone = 1 - cv_in2(cv_part(p, 0.6f, 1));
      glow(sx, VC_BTN_Y, 62 + 14 * hit_, with_alpha(ACC, (int)(150 * gone * a / 255)));
      ring(sx, VC_BTN_Y, 38 + 34 * e, 3.5f * (1 - e) + 0.3f, with_alpha(TEXT, (int)(a * 0.8f * (1 - e))));
      for (int k = 0; k < 3; k++) {
        const float q = cv_part(p, 0.03f + 0.075f * k, 0.5f + 0.075f * k), lit = cv_01(q * 6) * (1 - cv_in2(cv_part(q, 0.55f, 1)));
        if (lit > 0.01f) mark(&M_RPLAY[0], sx + s * (46 + (8 + 17 * k) * cv_out3(q)), VC_BTN_Y, 0.7f, 0.7f, s > 0 ? 0 : 3.14159265f, with_alpha(TEXT, (int)(a * lit)));
      }
      GROUP(0, 0, 1 + 0.26f * hit_, sx, VC_BTN_Y, 1);
      vc_skip_icon(sx, VC_BTN_Y, s, a, p < 0.8f ? vflash_n : 1);
    }
  }
  // the volume, top right: a bar and a speaker
  { float vx = W - 250, vy = VC_VOL_Y, vw = 180, fv = fminf(1, cfg.volume / 100.0f);
    GROUP(0, -26 * (1 - u), 1, 0, 0, u);
    int vtouch = in.touching && in.down_y > VC_VOL_Y - 34 && in.down_y < VC_VOL_Y + 34 && in.down_x > W - 290;
    if (vtouch) { fv = fminf(1, fmaxf(0, (in.tx - vx) / vw)); cfg.volume = (int)(fv * 100 + 0.5f); lv_video_set_volume((LvVideo *)v, cfg.volume * 32768 / 100); }
    static Spring vg;
    const float vgrow = spring(&vg, vtouch, vtouch ? 0.34f : 0.26f, vtouch ? 0.72f : 1, 0.004f);
    if (!vtouch) fv = follow_from(key_of(30, 16, 1), fv, fv, 0.35f); // (tapped, or by a button: it glides there; under a finger, it's right there)
    else follow_from(key_of(30, 16, 1), fv, fv, 9);
    const float vt = 20 + vgrow * 14;
    SOFT(vgrow != 0);
    unsigned heat = mix_col(ACC, TEXT, 0.25f); // (the same pink as the time bar's played part)
    rrect(vx, vy - vt / 2, vw, vt, vt / 2, with_alpha(TEXT, a / 3));
    rrect(vx, vy - vt / 2, fmaxf(vt, vw * fv), vt, vt / 2, with_alpha(heat, a));
    circle(vx + vw * fv, vy, 12 + vgrow * 8, with_alpha(TEXT, a));
    float sx = vx + vw + 30; // (the speaker: its box, its cone, two waves)
    mark(&M_SPEAKER, sx, vy, 1, 1, 0, ink);
    // (its waves: as many as it's loud, three at most; held, they pulse outwards)
    for (int w2 = 1; w2 <= 3; w2++) {
      float on_w = fminf(1, fmaxf(0, fv * 3 - (w2 - 1)));
      if (on_w <= 0) break;
      float grown = 1 + (vgrow > 0 ? vgrow * 1.6f * wave(0.25f, -w2 * 0.9f) / M_WAVE[w2 - 1].s : 0);
      mark(&M_WAVE[w2 - 1], sx + 7, vy, grown, grown, 0, with_alpha(TEXT, (int)(a * on_w)));
    } }
  if (vctl_can_lock) { // the lock: a glass button under the back button
    GROUP(-26 * (1 - u), 0, sink(key_of(30, 17, 1), in.touching && !in.moved && hypotf(in.down_x - VC_LOCK_X, in.down_y - VC_LOCK_Y) < 38), VC_LOCK_X, VC_LOCK_Y, u);
    circle(VC_LOCK_X, VC_LOCK_Y + 2, 31, RGBA(0, 0, 0, a / 3));
    circle(VC_LOCK_X, VC_LOCK_Y, 30, with_alpha(SURF2, a * 3 / 4));
    padlock(VC_LOCK_X, VC_LOCK_Y - 1, 1, ink);
  }
  GROUP(0, 34 * (1 - u), 1, 0, 0, u);
  // the title over the bar, at the left: what it's from, small, then its name, bold, with ›
  if (vctl_sub[0] && ra > 3) text_fit(28, VC_BAR_Y - (vctl_from[0] ? 73 : 54), with_alpha(TEXT, ra * 200 / 255), 15, vctl_sub, W / 2);
  if (vctl_from[0] && ra > 3) text_fit(28, VC_BAR_Y - 54, with_alpha(TEXT, ra * 160 / 255), 13, vctl_from, W - 220);
  if (vctl_title[0] && ra > 3) { char t[180]; snprintf(t, sizeof t, "%s \u203a", vctl_title); text_fit(29, VC_BAR_Y - 26, with_alpha(TEXT, ra), 22, t, W - 220); text_fit(28, VC_BAR_Y - 26, with_alpha(TEXT, ra), 22, t, W - 220); }
  // the download button at the right, over the bar; saved, its check springs up in a disc that fills
  if (vctl_can_save && ra > 3) {
    float dx = W - 60, dy = VC_BAR_Y - VC_DL_UP; // (well clear of the bar)
    static unsigned done_at, done_of; static int was;
    if (done_of != vc_of) { done_of = vc_of; was = vctl_saved; done_at = 0; }
    if (vctl_saved != was) { was = vctl_saved; done_at = vctl_saved ? now_at() : 0; }
    const float on = on_off(key_of(30, 18, 1), vctl_saved);
    GROUP(0, 0, sink(key_of(30, 19, 1), in.touching && !in.moved && hypotf(in.down_x - dx, in.down_y - dy) < 36) * pop_sc_at(done_at), dx, dy, rest);
    circle(dx, dy, 28, mix_col4(with_alpha(TEXT, a / 5), with_alpha(ACC, a), on));
    save_icon(key_of(30, 26, (int)(vc_of & 4095)), dx, dy, 1.05f, vctl_saved ? 2 : 0, -1, mix_col4(ink, RGBA(20, 12, 16, a), on)); // (its arrow turns into a tick)
    if (vctl_save_tri && on < 1) { GROUP(0, 0, 1 - 0.5f * on, dx + 22, dy + 20, 1 - on); tri_badge(dx + 22, dy + 20, 11, a); } // (the pad's button for it)
  }
  if (vctl_subs && ra > 3) { // (its subtitles, on or off: beside that)
    const float dx = VC_CC_X, dy = VC_BAR_Y - VC_DL_UP, on = on_off(key_of(30, 24, 1), vctl_subs == 2);
    GROUP(0, 0, sink(key_of(30, 25, 1), in.touching && !in.moved && hypotf(in.down_x - dx, in.down_y - dy) < 34), dx, dy, rest);
    circle(dx, dy, 28, mix_col4(with_alpha(TEXT, a / 5), with_alpha(ACC, a), on));
    const unsigned c = mix_col4(ink, RGBA(20, 12, 16, a), on);
    ring_r(dx - 16, dy - 11, 32, 22, 6, 0, c);
    title(dx - title_w(13, "CC") / 2.0f, dy + 5, c, 13, "CC");
  }
  // the bar: thick, the whole, what's here, what's played; under a finger it grows and follows it
  const float bx = VC_BAR_X, bw = VC_BAR_W;
  float th = 22 + vc_grow * 14, by = VC_BAR_Y - th / 2;
  // (let go, or skipped along: the bar glides to where it plays from. Playing, it's right there)
  static Spring at_sp; static unsigned at_seen, at_of;
  static float hop_from; static unsigned hop_at; // (skipped along: from where, and when)
  if (vflash_at && vflash_at != hop_at) { if (run(hop_at, 40) >= 1 || !hop_at) hop_from = at_sp.x; hop_at = vflash_at; }
  const float to_f = vc_scrub ? vc_scrub_f : f;
  if (fresh(&at_seen) || at_of != vc_of || vc_scrub == 1) { at_sp = (Spring){to_f, 0}; at_of = vc_of; }
  else if (fabsf(to_f - at_sp.x) * bw < 1.5f && at_sp.v == 0) at_sp.x = to_f; // (by itself: a part of a pixel a frame)
  else spring(&at_sp, to_f, 0.34f, 1, 0.0008f);
  const float shown_f = cv_01(at_sp.x);
  SOFT(vc_grow != 0);
  rrect(bx, by, bw, th, th / 2, with_alpha(TEXT, a / 4));
  vc_here_draw(v, shown_f, bx, by, bw, th, a);
  rrect(bx, by, fmaxf(th, bw * shown_f), th, th / 2, with_alpha(mix_col(ACC, TEXT, 0.25f), a)); // (played: a touch of pink)
  sheen(bx, by, fmaxf(th, bw * shown_f), th, th / 2, 1, 0.6f, a * 2 / 5);
  const float hop = hop_at && !vc_scrub ? run(hop_at, 40) : 1;
  if (hop < 1) { // (what's been skipped lights up, and draws in to where it is now)
    const float g = cv_soft(cv_part(hop, 0.25f, 1)), h0 = cv_01(cv_mix(hop_from, shown_f, g)), l = bx + bw * fminf(h0, shown_f), w = bw * fabsf(shown_f - h0);
    if (w > 1) rrect(l, by, fmaxf(th, w), th, th / 2, with_alpha(TEXT, (int)(a * 0.85f * (1 - cv_in2(hop)))));
    ring(bx + bw * shown_f, VC_BAR_Y, 14 + 20 * cv_out3(hop), 3 * (1 - hop) + 0.3f, with_alpha(TEXT, (int)(a * (1 - hop))));
  } else hop_at = 0;
  circle(bx + bw * shown_f, VC_BAR_Y, (14 + vc_grow * 8) * (1 + 0.32f * cv_bump(cv_part(hop, 0, 0.6f)) * (hop < 1)), ink);
  char t1[16], t2[20];
  uint64_t at = vc_scrub ? (uint64_t)(d * vc_scrub_f) : q;
  fmt_time(at, t1, sizeof t1);
  fmt_time(d > at ? d - at : 0, t2 + 1, sizeof t2 - 1);
  t2[0] = '-';
  text(bx, VC_BAR_Y + 40, with_alpha(TEXT, a * 200 / 255), 17, t1);
  text(bx + bw - text_w(17, t2), VC_BAR_Y + 40, with_alpha(TEXT, a * 200 / 255), 17, t2);
  // (under the bar, in its middle: whether it goes round and round. Either side of it what the pad does, and the speed: when
  //  it isn't 1×, that's said in the accent, springing up as it changes)
  { static int was = 100; static unsigned sp_at;
    const int sp = lv_video_speed(v);
    if (sp != was) { was = sp; sp_at = now_at(); }
    const float cy = VC_LOOP_Y, on = follow_from(key_of(30, 22, (int)(vc_of & 511)), vctl_loop, vctl_loop, 0.3f);
    char sl[12];
    vc_speed_said(v, sl, sizeof sl);
    GROUP(0, 0, 1, 0, 0, cv_01(1 - vc_grow)); // (gone while it's moved along the bar)
    {
      GROUP(0, 0, sink(key_of(30, 23, 1), VC_LOOP_HIT(in.down_x, in.down_y) && in.touching && !in.moved) * (1 + (pop_sc_at(vc_loop_at) - 1) * 0.35f), W / 2, cy, 1);
      SOFT(run(vc_loop_at, 34) < 1);
      rrect(W / 2 - VC_LOOP_W / 2, cy - 15, VC_LOOP_W, 30, 15, mix_col4(with_alpha(TEXT, a / 6), with_alpha(ACC, a * 7 / 8), on));
      const unsigned c = mix_col4(with_alpha(TEXT, a * 7 / 8), RGBA(20, 12, 16, a), on);
      icon_turned(icon_find("loop"), W / 2 - VC_LOOP_W / 2 + 22, cy, (1 - cv_out3(run(vc_loop_at, 26))) * -3.14159265f, c);
      text(W / 2 - VC_LOOP_W / 2 + 40, cy + 5, c, 15, vctl_loop ? "Loop on" : "Loop off");
    }
    text(W / 2 + VC_LOOP_W / 2 + 14, cy + 5, with_alpha(DIM, a), 13, "\u21e9");
    text(W / 2 - VC_LOOP_W / 2 - 14 - text_w(13, "\u2194 10 s"), cy + 5, with_alpha(DIM, a), 13, "\u2194 10 s");
    text(W / 2 + VC_LOOP_W / 2 + 46, cy + 5, with_alpha(DIM, a), 13, "\u21e7");
    { const float sx = W / 2 + VC_LOOP_W / 2 + 46 + text_w(13, "\u21e7 "); GROUP(0, 0, pop_sc_at(sp_at), sx + 12, cy, 1); text(sx, cy + 5, with_alpha(sp != 100 ? ACC : DIM, a), sp != 100 ? 15 : 13, sl); } }
  // (dragging: a small picture of where it is floats over the finger: it swells up out of the bar as that's taken
  //  hold of, and goes back into it. The video itself goes there too, a key frame at a time as they're ready. The
  //  system player can't: it's moved now and then instead, twice a second, and only for a real change)
  if (vc_scrub && d) {
    static unsigned seek_at; static float seek_f = -1;
    if (!lv_video_scrub((LvVideo *)v, (int64_t)(d * vc_scrub_f)) && frame_no - seek_at > 30 && fabsf(vc_scrub_f - seek_f) * d > 2000) { seek_at = vs_seek_at = frame_no; seek_f = vc_scrub_f; lv_video_seek((LvVideo *)v, (int64_t)(d * vc_scrub_f)); }
  }
  if (vc_grow > 0.02f && d) {
    const float g = cv_01(vc_grow), kx = bx + bw * shown_f;
    // (the strip of frames along the video just over the bar; the picture of where it is above that)
    int strip = d >= 4000 && vs_of == lv_video_id(v);
    float sy0 = VC_BAR_Y - VC_BAND - VS_H - 6;
    if (strip) { GROUP(0, 30 * (1 - g), 1, 0, 0, g); vs_draw(v, sy0, shown_f, a); }
    float pw = 192, ph = 108, pcx = roundf(fminf(W - 20 - pw / 2, fmaxf(20 + pw / 2, kx))), py = (strip ? sy0 - 14 : VC_BAR_Y - VC_BAND) - ph;
    { GROUP(0, 0, 0.3f + 0.7f * vc_grow, kx, VC_BAR_Y, g);
    rrect_round(pcx - pw / 2 - 3, py - 3 + 4, pw + 6, ph + 6, 14, RGBA(0, 0, 0, 120));
    rrect_round(pcx - pw / 2 - 3, py - 3, pw + 6, ph + 6, 14, with_alpha(TEXT, a));
    rrect_round(pcx - pw / 2, py, pw, ph, 11, RGBA(0, 0, 0, 255));
    if (vc_frame && vc_fw > 0 && vc_fh > 0) {
      float sc = fminf(pw / vc_fw, ph / vc_fh);
      vita2d_draw_texture_part_scale(vc_frame, pcx - vc_fw * sc / 2, py + ph / 2 - vc_fh * sc / 2, 0, 0, vc_fw, vc_fh, sc, sc);
    }
    // (dragged to where nothing of it is here yet: the picture goes dark, and the ring says it comes from there)
    int here = vc_here.n <= 0;
    for (int k = 0; k < vc_here.n; k++) here |= d * shown_f >= vc_here.ms[k][0] - 400 && d * shown_f <= vc_here.ms[k][1] + 400;
    const float away = follow_from(key_of(30, 21, 1), !here, !here, 0.3f);
    if (away > 0.01f) { rrect_round(pcx - pw / 2, py, pw, ph, 11, RGBA(0, 0, 0, (int)(190 * away))); GROUP(0, 0, 0.7f + 0.3f * away, pcx, py + ph / 2 - 8, away); dot_ring(pcx, py + ph / 2 - 8, 15, 4.5f); }
    char pt[16]; fmt_time((uint64_t)(d * shown_f), pt, sizeof pt);
    int tw = text_w(15, pt) + 22;
    for (int b = 0; b < 3; b++) circle(kx + (pcx - kx) * (0.15f + b * 0.3f) * 0.3f, py + ph + 8 + b * 7, 3 - b * 0.6f, with_alpha(TEXT, a * (3 - b) / 4)); // (a little tail from the picture down to the knob, beads of the accent)
    ob_glass(pcx - tw / 2, py + ph - 32, tw, 28, 14, a); // (its time in a glass capsule)
    text_center((int)pcx, (int)(py + ph - 12), with_alpha(TEXT, a), 15, pt); }
  }
  // (dragging the bar: the place follows the finger; let go, it plays from there)
  if (in.touching && (int)(in.down_frame - vc_from) >= 0 && in.down_y > VC_BAR_Y - VC_BAND + 8 && in.down_y < VC_BAR_Y + VC_BAND && d && !VC_LOOP_HIT(in.down_x, in.down_y)) {
    static int told;
    if (vc_scrub != 1) { vc_scrub = 1; told = 0; }
    const float to = cv_01((in.tx - bx) / bw), can = vc_can_f(v, d, to);
    if (to > can + 0.02f && !told) { told = 1; say("The download broke off: only as far as it came"); }
    vc_scrub_f = can;
  }
  else if (vc_scrub == 1 || (vc_scrub && fabsf(in.rx) <= 0.4f)) { vc_scrub = 0; vs_seek_at = frame_no; lv_video_seek((LvVideo *)v, (int64_t)(d * vc_scrub_f)); vc_in_turn(v, (int64_t)(d * vc_scrub_f)); }
}
// (a touch that began on the bar or the volume while the controls show: theirs, nothing else moves)
static int vctl_owns_touch(int shown) {
  if (!in.touching || !shown) return 0;
  return (in.down_y > VC_BAR_Y - VC_BAND + 8 && in.down_y < VC_BAR_Y + VC_BAND) || (in.down_y > VC_VOL_Y - 34 && in.down_y < VC_VOL_Y + 34 && in.down_x > W - 290);
}
// A tap while the controls show: 1 if it was theirs (play/pause, a skip, the bar, the volume, download)
static int vctl_tap(LvVideo *v, int x, int y, int64_t *seek_to) {
  if (!v) return 0;
  if (hypotf(x - W / 2, y - VC_BTN_Y) < 70) { vc_play_flip(v); return 1; }
  if (VC_LOOP_HIT(x, y)) { vctl_loop_tapped = 1; return 1; }
  if (vctl_can_lock && hypotf(x - VC_LOCK_X, y - VC_LOCK_Y) < 38) { vc_locked = 1; vc_lock_seen = frame_no; sfx_toggle(1); say("Screen locked: hold the padlock to unlock"); return 1; }
  for (int s = -1; s <= 1; s += 2)
    if (hypotf(x - (W / 2 + s * VC_SKIP_DX), y - VC_BTN_Y) < 60) { *seek_to = lv_video_bar((LvVideo *)v) + s * 10000; vflash(s, 0); return 2; }
  if (vctl_subs && hypotf(x - VC_CC_X, y - (VC_BAR_Y - VC_DL_UP)) < 35) { vctl_subs_tapped = 1; return 1; }
  if (vctl_can_save && hypotf(x - (W - 60), y - (VC_BAR_Y - VC_DL_UP)) < 36) { vctl_save_tapped = 1; return 1; } // (before the bar: it sits just over it)
  if (y > VC_BAR_Y - VC_BAND + 8 && y < VC_BAR_Y + VC_BAND) return 2; // (the bar: dragged, handled as it's drawn)
  if (y > VC_VOL_Y - 34 && y < VC_VOL_Y + 34 && x > W - 290) { // (the volume: where it's tapped)
    float fv = fminf(1, fmaxf(0, (x - (W - 250)) / 180.0f));
    cfg.volume = (int)(fv * 100 + 0.5f); lv_video_set_volume(v, cfg.volume * 32768 / 100); sfx(SFX_TICK); return 1;
  }
  return 0;
}
// A double tap on a video: at the left or right third, ten seconds back or on (1 / -1), else 0
static int vctl_dbl_side(int x) { return x < W / 3 ? -1 : x > W * 2 / 3 ? 1 : 0; }
// A tap at a side may be the first of two: the controls come, or go, only once no second one has followed it, so ten
// seconds on or back leave them as they were. (Nor is one that comes right after a skip a call for them)
static unsigned vc_tap_at, vc_tap_of;
static void vc_tap_wait(void) { if (!vflash_at || frame_no - vflash_at > 44) { vc_tap_at = frame_no ? frame_no : 1; vc_tap_of = show_no; } }
static int vc_tap_due(void) { // (1: it was one alone)
  if (vc_tap_at && (in.dbl || vc_tap_of != show_no)) vc_tap_at = 0;
  if (!vc_tap_at || frame_no - vc_tap_at < 18) return 0;
  vc_tap_at = 0;
  return 1;
}

// A picture drawn in a rectangle: contained (cover 0) to covering it, cropped (cover 1)
