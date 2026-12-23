// The video controls (both full views) and the scrub strip.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ----- the video controls, the same in both full views (the Library's and the Browser's) -----
// A play/pause button in the middle with ten seconds back and on either side; the bar at the foot
// with what has downloaded as a lighter part, the time gone, and a pill with the time left. A skip
// (by a button, a double tap at a side, or ↑↓/←→) flashes a ripple at that side even when the
// controls are hidden.
static unsigned vflash_at;
static int vflash_dir;
static void vflash(int dir) { vflash_at = frame_no ? frame_no : 1; vflash_dir = dir; }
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
static Mark M_BACK10 = {arrow_out, -24, 72, 82, 0.6f}, M_ON10 = {arrow_out, 24, 72, 82, 0.6f};
static Mark M_LOCK = {padlock_out, 0, 32, 32}, M_UNLOCK = {padlock_out, 5, 32, 32};
static Mark M_SPEAKER = {speaker_out, 0, 28, 32};
static Mark M_WAVE[3] = {{wave_out, 7, 20, 20}, {wave_out, 14, 34, 34}, {wave_out, 21, 48, 48}};
static Mark M_PAD_TRI[] = {{pad_tri_out, 10, 16, 16}, {pad_tri_out, 12, 18, 18}};
#define COUNT(a) ((int)(sizeof a / sizeof *a))
static void mark_make(Mark *m) {
  vita2d_texture *t = tex_new(m->w, m->h);
  if (!t) return;
  uint8_t *d = vita2d_texture_get_datap(t);
  unsigned stride = vita2d_texture_get_stride(t);
  for (int j = 0; j < m->h; j++)
    for (int i = 0; i < m->w; i++) {
      float x = i + 0.5f - m->w / 2.0f, y = j + 0.5f - m->h / 2.0f, c = 0.5f - m->out(x, y, m->s), dark = 0;
      c = c < 0 ? 0 : c > 1 ? 1 : c;
      if (c < 1 && m->shadow > 0) { float k = 1 - fmaxf(0, m->out(x, y - 2, m->s)) / 6; dark = k > 0 ? m->shadow * k * k * (1 - c) : 0; } // (a little below it, gone 6 px out)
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
  Mark *one[] = {&M_PAUSE, &M_BACK10, &M_ON10, &M_LOCK, &M_UNLOCK, &M_SPEAKER};
  for (int k = 0; k < COUNT(one); k++) mark_make(one[k]);
  for (int k = 0; k < COUNT(M_PLAY); k++) mark_make(&M_PLAY[k]);
  for (int k = 0; k < COUNT(M_RPLAY); k++) mark_make(&M_RPLAY[k]);
  for (int k = 0; k < COUNT(M_WAVE); k++) mark_make(&M_WAVE[k]);
  for (int k = 0; k < COUNT(M_PAD_TRI); k++) mark_make(&M_PAD_TRI[k]);
}
static void vc_tri(float cx, float cy, float s, unsigned c) { mark_sized(M_PLAY, COUNT(M_PLAY), cx, cy, s, c); } // (a play triangle, pointing right)
static void round_tri(float cx, float cy, float s, unsigned c) { mark_sized(M_RPLAY, COUNT(M_RPLAY), cx, cy, s, c); } // (the same with round corners: s is its half height)
// (a round arrow, open at the top, its head on the side it turns to, "10" inside: as the system players)
static float vc_spin(int dir); // (a skip just tapped: its arrow goes round once)
static void vc_skip_icon(float cx, float cy, int dir, int a) {
  mark(dir < 0 ? &M_BACK10 : &M_ON10, cx, cy, 1, 1, vc_spin(dir), with_alpha(TEXT, a));
  text_center(cx, cy + 9, RGBA(0, 0, 0, 110 * a / 240), 18, "10");
  text_center(cx, cy + 7, with_alpha(TEXT, a), 18, "10");
}
// (what the controls say: set by the screen that plays before it draws them)
static char vctl_title[160], vctl_sub[80];
static int vctl_can_save, vctl_saved; static int vctl_save_tapped; // (a download button: shown, done, tapped)
static float vc_spin(int dir) {
  if (!vflash_at || vflash_dir != dir) return 0;
  float p = fminf(1, (frame_no - vflash_at) / 20.0f); p = 1 - (1 - p) * (1 - p) * (1 - p);
  return dir * p * 6.2832f;
}
// the ripple of a skip, at its side
static void vctl_flash_draw(void) {
  if (!vflash_at) return;
  unsigned age = frame_no - vflash_at;
  if (age > 36) { vflash_at = 0; return; }
  float p = age / 36.0f, a = 1 - p;
  float cx = vflash_dir > 0 ? W - 150 : 150;
  circle(cx, H / 2, 70 + 60 * p, with_alpha(TEXT, (int)(60 * a)));
  circle(cx, H / 2, 48, RGBA(0, 0, 0, (int)(190 * a)));
  text_center(cx, H / 2 + 7, with_alpha(TEXT, (int)(255 * a)), 20, vflash_dir > 0 ? "+10 s" : "−10 s");
}
// The controls drawn at alpha a (0-240), laid out as a phone's player: the time bar across the foot,
// thick, growing under a finger (dragged: the picture follows it); the title over it at the
// left, a download button at the right; back ten, play/pause, on ten in the middle; the volume at the
// top right. have: the share downloaded (0-1), or negative for all of it.
#define VC_BAR_Y (H - 60) // (everything here about 1.6x the old size: easy to hit on the small screen)
#define VC_BAR_X 28
#define VC_BAR_W (W - 56)
#define VC_BAND 46       // (the bar's touch band, either side of it)
static int vc_scrub; static float vc_scrub_f; // (moved along the bar: by a finger (1) or the left stick (2); where to)
static unsigned vc_of, vc_from;               // (the video the controls are for, by its number; the frame it came)
static float vc_grow;                         // (0-1: the bar grows as it's moved, and what its pictures would cover fades out)
// (another video: whatever was moving the last one doesn't move it. Before, the next one went to the place
//  under a finger still on the bar, or to where the last one had been let go of)
static void vc_meet(const LvVideo *v) { if (vc_of != lv_video_id(v)) { vc_of = lv_video_id(v); vc_from = frame_no; vc_scrub = 0; } }
static vita2d_texture *vc_frame; static int vc_fw, vc_fh;
// ----- the scrub strip: a row of small frames along the video, shown over the bar while it's dragged -----
// Each slot is a seventh of the video; a frame shown while the video is in a slot's middle (playing,
// or moved there by the drag) is copied, small, into it. Read from the frame on the CPU, a quarter of
// it on each of four screens: the CPU is slow to read the GPU's memory, and all at once took long
// enough to miss a screen, seven times a video.
enum { VS_N = 7, VS_W = 112, VS_H = 64 };
static vita2d_texture *vs_tex[VS_N];
static unsigned char vs_have[VS_N];
static uint64_t vs_dur; static unsigned vs_of, vs_seek_at; // (vs_of: the video they're of)
static void vs_new(const LvVideo *v, uint64_t d) { if (vs_of != lv_video_id(v) || vs_dur != d) { vs_of = lv_video_id(v); vs_dur = d; memset(vs_have, 0, sizeof vs_have); } }
static void vs_feed(const LvVideo *v, vita2d_texture *t, int fw, int fh) {
  uint64_t d = v ? lv_video_duration(v) : 0;
  if (v) vc_meet(v);
  if (!v || !t || d < 4000 || fw < 16 || fh < 16) return;
  vs_new(v, d);
  if (frame_no - vs_seek_at < 14 || lv_video_shown(v) < 0) return; // (the system player just moved: the frame may still be the one before)
  uint64_t q = (uint64_t)lv_video_shown(v);
  int j = (int)(q * VS_N / d);
  if (j < 0 || j >= VS_N || vs_have[j]) return;
  uint64_t mid = d * (2 * j + 1) / (2 * VS_N);
  if ((q > mid ? q - mid : mid - q) > d / (VS_N * 3)) return; // (near the slot's middle only)
  if (!vs_tex[j] && !(vs_tex[j] = tex_new(VS_W, VS_H))) return;
  const SceGxmTexture *g = &t->gxm_tex;
  const unsigned char *src = sceGxmTextureGetData(g);
  unsigned tw = sceGxmTextureGetWidth(g), th = sceGxmTextureGetHeight(g);
  SceGxmTextureFormat fmt = sceGxmTextureGetFormat(g);
  if (!src || tw < 16 || th < 16) return;
  if ((unsigned)fw > tw) fw = tw;
  if ((unsigned)fh > th) fh = th;
  uint32_t *dst = vita2d_texture_get_datap(vs_tex[j]);
  unsigned dstr = vita2d_texture_get_stride(vs_tex[j]) / 4;
  if (!dst) return;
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
  if (rows >= VS_H) { rows = 0; vs_have[j] = 1; }
}
// The strip, centred over the bar at y; the slot under the drag lit
static void vs_draw(const LvVideo *v, float y, float f, int a) {
  uint64_t d = lv_video_duration(v);
  vs_new(v, d);
  const int gap = 6, tot = VS_N * VS_W + (VS_N - 1) * gap;
  float x0 = (W - tot) / 2.0f;
  int cur = (int)(f * VS_N); if (cur >= VS_N) cur = VS_N - 1;
  rrect_round(x0 - 8, y - 8, tot + 16, VS_H + 16, 16, RGBA(0, 0, 0, 110 * a / 255));
  for (int j = 0; j < VS_N; j++) {
    float x = x0 + j * (VS_W + gap);
    if (j == cur) rrect_round(x - 3, y - 3, VS_W + 6, VS_H + 6, 10, with_alpha(ACC, a));
    if (vs_have[j] && vs_tex[j]) vita2d_draw_texture_tint(vs_tex[j], x, y, RGBA(255, 255, 255, j == cur ? a : a * 170 / 255));
    else {
      rrect_round(x, y, VS_W, VS_H, 8, with_alpha(SURF2, a * 200 / 255));
      char tl[16]; fmt_time(d * (2 * j + 1) / (2 * VS_N), tl, sizeof tl);
      text_center((int)(x + VS_W / 2), (int)(y + VS_H / 2 + 5), with_alpha(FAINT, a), 12, tl);
    }
  }
}
// (sound for a while and still no picture: its picture is in a format the Vita's player can't show)
static void no_picture_note(const LvVideo *v) {
  if (lv_video_pos(v) < 4000 || lv_video_paused(v)) return;
  const char *l1 = "This video's picture can't be shown on the Vita", *l2 = "Only its sound plays: its format is one the Vita's player doesn't have (Video conversion makes a 480p copy that plays)";
  int bw = text_w(15, l2) + 40; if (bw > W - 40) bw = W - 40;
  glass(W / 2 - bw / 2, H / 2 - 44, bw, 76, 0);
  text_center(W / 2, H / 2 - 16, TEXT, 17, l1);
  text_fit(W / 2 - bw / 2 + 20, H / 2 + 12, DIM, 13, l2, bw - 40);
} // (the video's picture this frame: the scrub preview shows it small)
static int vc_locked, vctl_can_lock; static unsigned vc_lock_seen; // (the lock: the screen's touches do nothing)
static float vc_dim; // (darker, from a drag on the left: 0 to 0.7)
#define VC_PILL_X (W / 2 - 44)
#define VC_PILL_Y (VC_BAR_Y + 18)
static int vc_in_pill(int x, int y) { (void)x; (void)y; return 0; } // (the speed pill is gone: ↑ on the pad still changes it)
#define VC_DL_UP 74 // (the download button: this far over the bar's middle)
#define VC_LOCK_X 44
#define VC_LOCK_Y 108
#define VC_SKIP_DX 190 // (back ten and on ten: this far either side of play)
#define VC_VOL_Y 92    // (the volume's row, top right)
// a small padlock: its shackle (open when unlocked), its body, its keyhole
static void padlock(float cx, float cy, int open, unsigned c) {
  mark(open ? &M_UNLOCK : &M_LOCK, cx, cy, 1, 1, 0, c);
  circle(cx, cy + 6, 2, RGBA(20, 12, 16, 255));
}
// How far along it can go: as far as it has downloaded, less a second and a half to go on with (have:
// the share that has, or negative for all of it)
static float vc_most(uint64_t d, float have) { return have < 0 ? 1 : fmaxf(0, fminf(1, have) - 1500.0f / d); }
// The left stick: on or back along the video, further the harder it's pushed (at most all of it in six
// seconds, and 80 seconds of it a second), the picture following as it does a finger on the bar; let go,
// it plays from there. 1 while it's pushed: the controls stay up (they do the moving)
static int vctl_stick(const LvVideo *v, float have) {
  uint64_t d = lv_video_duration(v);
  float p = (fabsf(in.lx) - 0.4f) / 0.6f;
  if (v) vc_meet(v);
  if (p <= 0 || !d || vc_scrub == 1) return 0;
  if (!vc_scrub) { vc_scrub = 2; vc_scrub_f = fminf(1, lv_video_pos(v) / (float)d); }
  p = (0.08f + 0.92f * p * p) * fminf(1 / 6.0f, 80000.0f / d) * ft / 60;
  vc_scrub_f = fmaxf(0, fminf(vc_most(d, have), vc_scrub_f + (in.lx > 0 ? p : -p)));
  return 1;
}
static void vctl_draw(const LvVideo *v, int a, float have) {
  if (!v) return;
  vc_meet(v);
  uint64_t d = lv_video_duration(v), q = lv_video_pos(v);
  float f = d ? fminf(1, q / (float)d) : 0;
  grad(0, H - 150, W, 150, RGBA(0, 0, 0, 255), 0, 150 * a / 240, 0);
  grad(0, 0, W, 70, RGBA(0, 0, 0, 255), 90 * a / 240, 0, 0);
  unsigned ink = with_alpha(TEXT, a);
  vc_grow += ((vc_scrub ? 1.0f : 0.0f) - vc_grow) * ease(0.3f);
  if (vc_grow < 0.01f) vc_grow = 0;
  const int ra = (int)(a * (1 - vc_grow));
  // the middle: back ten, play/pause, on ten (bare, white, as the reference: no discs behind; each has a
  // soft shadow of its own shape, so it reads on a light picture too)
  // (play and pause turn into each other: one shrinks and fades as the other grows in. Waiting, neither:
  //  the ring of dots goes round there)
  static float pz = 1;
  pz += ((lv_video_paused(v) ? 0.0f : 1.0f) - pz) * ease(0.3f);
  if (!lv_video_buffering(v) && ra > 3) {
    if (pz < 0.98f) round_tri(W / 2 + 2, VC_BTN_Y, 34 * (0.55f + 0.45f * (1 - pz)), with_alpha(TEXT, (int)(ra * (1 - pz)))); // (its middle on the button's)
    if (pz > 0.02f) mark(&M_PAUSE, W / 2, VC_BTN_Y, 1, 0.55f + 0.45f * pz, 0, with_alpha(TEXT, (int)(ra * pz)));
  }
  if (ra > 3) { vc_skip_icon(W / 2 - VC_SKIP_DX, VC_BTN_Y, -1, ra); vc_skip_icon(W / 2 + VC_SKIP_DX, VC_BTN_Y, 1, ra); }
  // the volume, top right: a bar and a speaker
  { float vx = W - 250, vy = VC_VOL_Y, vw = 180, fv = fminf(1, cfg.volume / 100.0f);
    static float vgrow;
    int vtouch = in.touching && in.down_y > VC_VOL_Y - 34 && in.down_y < VC_VOL_Y + 34 && in.down_x > W - 290;
    if (vtouch) { fv = fminf(1, fmaxf(0, (in.tx - vx) / vw)); cfg.volume = (int)(fv * 100 + 0.5f); lv_video_set_volume((LvVideo *)v, cfg.volume * 32768 / 100); }
    vgrow += ((vtouch ? 1.0f : 0.0f) - vgrow) * ease(0.3f);
    float vt = 20 + vgrow * 14;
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
      float grown = 1 + vgrow * 1.6f * sinf(frame_no * 0.25f - w2 * 0.9f) / M_WAVE[w2 - 1].s;
      mark(&M_WAVE[w2 - 1], sx + 7, vy, grown, grown, 0, with_alpha(TEXT, (int)(a * on_w)));
    } }
  if (vctl_can_lock) { // the lock: a glass button under the back button
    circle(VC_LOCK_X, VC_LOCK_Y + 2, 31, RGBA(0, 0, 0, a / 3));
    circle(VC_LOCK_X, VC_LOCK_Y, 30, with_alpha(SURF2, a * 3 / 4));
    padlock(VC_LOCK_X, VC_LOCK_Y - 1, 1, ink);
  }
  // the title over the bar, at the left: what it's from, small, then its name, bold, with ›
  if (vctl_sub[0] && ra > 3) text_fit(28, VC_BAR_Y - 54, with_alpha(TEXT, ra * 200 / 255), 15, vctl_sub, W / 2);
  if (vctl_title[0] && ra > 3) { char t[180]; snprintf(t, sizeof t, "%s \u203a", vctl_title); text_fit(29, VC_BAR_Y - 26, with_alpha(TEXT, ra), 22, t, W - 220); text_fit(28, VC_BAR_Y - 26, with_alpha(TEXT, ra), 22, t, W - 220); }
  // the download button at the right, over the bar
  if (vctl_can_save && ra > 3) {
    float dx = W - 60, dy = VC_BAR_Y - VC_DL_UP; // (well clear of the bar)
    circle(dx, dy, 28, vctl_saved ? with_alpha(ACC, ra) : with_alpha(TEXT, ra / 5));
    icon_sc(vctl_saved ? "check" : "save", dx, dy, 1.35f, vctl_saved ? RGBA(20, 12, 16, ra) : with_alpha(TEXT, ra));
  }
  // the bar: thick, the whole, what's here, what's played; under a finger it grows and follows it
  const float bx = VC_BAR_X, bw = VC_BAR_W;
  float th = 22 + vc_grow * 14, by = VC_BAR_Y - th / 2;
  float shown_f = vc_scrub ? vc_scrub_f : f;
  rrect(bx, by, bw, th, th / 2, with_alpha(TEXT, a / 4));
  if (have >= 0) rrect(bx, by, bw * fminf(1, have), th, th / 2, with_alpha(TEXT, a * 2 / 5));
  if (have >= 0 && have < 0.995f) { // (still coming: a shimmer runs along the part not here yet)
    float h0 = bx + bw * fmaxf(0, have), span = bx + bw - h0, ph = fmodf(frame_no / 70.0f, 1.0f), sw = fminf(60, span);
    float sx0 = h0 + (span - sw) * ph;
    grad(sx0, by, sw / 2, th, TEXT, 0, a / 5, 1); grad(sx0 + sw / 2, by, sw / 2, th, TEXT, a / 5, 0, 1);
  }
  rrect(bx, by, fmaxf(th, bw * shown_f), th, th / 2, with_alpha(mix_col(ACC, TEXT, 0.25f), a)); // (played: a touch of pink)
  rrect(bx + 2, by + 1, fmaxf(th, bw * shown_f) - 4, th * 0.4f, th * 0.2f, with_alpha(TEXT, a / 4));
  circle(bx + bw * shown_f, VC_BAR_Y, 14 + vc_grow * 8, ink);
  char t1[16], t2[20];
  uint64_t at = vc_scrub ? (uint64_t)(d * vc_scrub_f) : q;
  fmt_time(at, t1, sizeof t1);
  fmt_time(d > at ? d - at : 0, t2 + 1, sizeof t2 - 1);
  t2[0] = '-';
  text(bx, VC_BAR_Y + 40, with_alpha(TEXT, a * 200 / 255), 17, t1);
  text(bx + bw - text_w(17, t2), VC_BAR_Y + 40, with_alpha(TEXT, a * 200 / 255), 17, t2);
  // (the speed: no button any more; when it isn't 1×, a small mark under the bar says so)
  { int sp = lv_video_speed(v); if (sp != 100) { char sl[8]; snprintf(sl, sizeof sl, "%d\u00d7", sp / 100); text_center(W / 2, VC_BAR_Y + 40, with_alpha(ACC, a), 17, sl); } }
  // (dragging: a small picture of where it is floats over the finger. The video itself goes there too, a
  //  key frame at a time as they're ready. The system player can't: it's moved now and then instead,
  //  twice a second, and only for a real change)
  if (vc_scrub && d) {
    static unsigned seek_at; static float seek_f = -1;
    if (!lv_video_scrub((LvVideo *)v, (int64_t)(d * vc_scrub_f)) && frame_no - seek_at > 30 && fabsf(vc_scrub_f - seek_f) * d > 2000) { seek_at = vs_seek_at = frame_no; seek_f = vc_scrub_f; lv_video_seek((LvVideo *)v, (int64_t)(d * vc_scrub_f)); }
    // (the strip of frames along the video just over the bar; the picture of where it is above that)
    int strip = d >= 4000 && vs_of == lv_video_id(v);
    float sy0 = VC_BAR_Y - VC_BAND - VS_H - 6;
    if (strip) vs_draw(v, sy0, vc_scrub_f, a);
    float pw = 192, ph = 108, pcx = fminf(W - 20 - pw / 2, fmaxf(20 + pw / 2, bx + bw * vc_scrub_f)), py = (strip ? sy0 - 14 : VC_BAR_Y - VC_BAND) - ph;
    rrect_round(pcx - pw / 2 - 3, py - 3 + 4, pw + 6, ph + 6, 14, RGBA(0, 0, 0, 120));
    rrect_round(pcx - pw / 2 - 3, py - 3, pw + 6, ph + 6, 14, with_alpha(TEXT, a));
    rrect_round(pcx - pw / 2, py, pw, ph, 11, RGBA(0, 0, 0, 255));
    if (vc_frame && vc_fw > 0 && vc_fh > 0) {
      float sc = fminf(pw / vc_fw, ph / vc_fh);
      vita2d_draw_texture_part_scale(vc_frame, pcx - vc_fw * sc / 2, py + ph / 2 - vc_fh * sc / 2, 0, 0, vc_fw, vc_fh, sc, sc);
    }
    char pt[16]; fmt_time((uint64_t)(d * vc_scrub_f), pt, sizeof pt);
    int tw = text_w(15, pt) + 22;
    float kx = bx + bw * vc_scrub_f; // (a little tail from the picture down to the knob, beads of the accent)
    for (int g = 0; g < 3; g++) circle(kx + (pcx - kx) * (0.15f + g * 0.3f) * 0.3f, py + ph + 8 + g * 7, 3 - g * 0.6f, with_alpha(TEXT, a * (3 - g) / 4));
    ob_glass(pcx - tw / 2, py + ph - 32, tw, 28, 14, a); // (its time in a glass capsule)
    text_center((int)pcx, (int)(py + ph - 12), with_alpha(TEXT, a), 15, pt);
  }
  // (dragging the bar: the place follows the finger, as far as it has downloaded; let go, it plays from there)
  if (in.touching && (int)(in.down_frame - vc_from) >= 0 && in.down_y > VC_BAR_Y - VC_BAND + 8 && in.down_y < VC_BAR_Y + VC_BAND && d && !vc_in_pill(in.down_x, in.down_y)) {
    static int told;
    if (vc_scrub != 1) { vc_scrub = 1; told = 0; }
    float to = (in.tx - bx) / bw, most = vc_most(d, have);
    if (to > most + 0.02f && most < 1 && !told) { told = 1; say("Only as far as it has downloaded"); }
    vc_scrub_f = fmaxf(0, fminf(most, to));
  }
  else if (vc_scrub == 1 || (vc_scrub && fabsf(in.lx) <= 0.4f)) { vc_scrub = 0; vs_seek_at = frame_no; lv_video_seek((LvVideo *)v, (int64_t)(d * vc_scrub_f)); }
}
// (a touch that began on the bar or the volume while the controls show: theirs, nothing else moves)
static int vctl_owns_touch(int shown) {
  if (!in.touching || !shown) return 0;
  return (in.down_y > VC_BAR_Y - VC_BAND + 8 && in.down_y < VC_BAR_Y + VC_BAND) || (in.down_y > VC_VOL_Y - 34 && in.down_y < VC_VOL_Y + 34 && in.down_x > W - 290);
}
// A tap while the controls show: 1 if it was theirs (play/pause, a skip, the bar, the volume, download)
static int vctl_tap(LvVideo *v, int x, int y, int64_t *seek_to) {
  if (!v) return 0;
  if (hypotf(x - W / 2, y - VC_BTN_Y) < 70) { lv_video_pause(v, !lv_video_paused(v)); sfx_toggle(!lv_video_paused(v)); return 1; }
  if (vctl_can_lock && hypotf(x - VC_LOCK_X, y - VC_LOCK_Y) < 38) { vc_locked = 1; vc_lock_seen = frame_no; sfx_toggle(1); say("Screen locked: hold the padlock to unlock"); return 1; }
  for (int s = -1; s <= 1; s += 2)
    if (hypotf(x - (W / 2 + s * VC_SKIP_DX), y - VC_BTN_Y) < 60) { *seek_to = (int64_t)lv_video_pos(v) + s * 10000; vflash(s); return 2; }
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

// A picture drawn in a rectangle: contained (cover 0) to covering it, cropped (cover 1)
