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
static void vc_tri(float cx, float cy, float s, unsigned c) { // (a play triangle, pointing right)
  for (int k = 0; k < (int)(s * 1.6f); k++) vita2d_draw_rectangle(cx - s * 0.55f + k, cy - s * 0.8f + k / 2.0f, 1, s * 1.6f - k, c);
}
// (a play mark with soft round corners, pointing right: s is its half height)
static void round_tri(float cx, float cy, float s, unsigned c) {
  float rr = s * 0.28f; // (the corners' roundness)
  float ax = cx - s * 0.62f + rr, ay = cy - s + rr * 1.6f, bx = ax, by = cy + s - rr * 1.6f, tx = cx + s * 0.9f - rr * 1.3f;
  // (the inside, then the edges walked with discs: rounded corners, smooth sides)
  for (float x = ax; x <= tx; x += 1) { float f = (x - ax) / (tx - ax), h = (by - ay) * (1 - f); vita2d_draw_rectangle(x, cy - h / 2, 1.2f, h, c); }
  float P[3][2] = {{ax, ay}, {tx, cy}, {bx, by}};
  for (int e = 0; e < 3; e++) {
    float *p0 = P[e], *p1 = P[(e + 1) % 3];
    int steps = (int)(hypotf(p1[0] - p0[0], p1[1] - p0[1]) / 1.5f) + 1;
    for (int k = 0; k <= steps; k++) { float t = k / (float)steps; circle(p0[0] + (p1[0] - p0[0]) * t, p0[1] + (p1[1] - p0[1]) * t, rr, c); }
  }
}
// (a round arrow, open at the top, its head on the side it turns to, "10" inside: as the system players)
static float vc_spin(int dir); // (a skip just tapped: its arrow goes round once)
static void vc_skip_icon(float cx, float cy, int dir, unsigned c) {
  const float r = 24, rot = vc_spin(dir), cr = cosf(rot), sr = sinf(rot);
  for (int k = 0; k <= 40; k++) { // (from the top, round the long way to just short of the top again)
    float t = k / 40.0f, ang = -1.5708f + dir * (0.35f + t * 5.6f) + rot;
    circle(cx + cosf(ang) * r, cy + sinf(ang) * r, 2.2f, c);
  }
  // (its head: at the top, pointing the way round; turned with the arrow)
  for (int k = 0; k < 9; k++) for (int sd = -1; sd <= 1; sd += 2) {
    float px = dir * 3.0f - dir * k * 0.95f, py = -r + sd * k * 0.8f;
    circle(cx + px * cr - py * sr, cy + px * sr + py * cr, 2.0f, c);
  }
  text_center(cx, cy + 7, c, 18, "10");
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
// thick, growing under a finger (dragged: the picture follows on letting go); the title over it at the
// left, a download button at the right; back ten, play/pause, on ten in the middle; the volume at the
// top right. have: the share downloaded (0-1), or negative for all of it.
#define VC_BAR_Y (H - 60) // (everything here about 1.6x the old size: easy to hit on the small screen)
#define VC_BAND 46       // (the bar's touch band, either side of it)
static int vc_scrub; static float vc_scrub_f;
static vita2d_texture *vc_frame; static int vc_fw, vc_fh;
// ----- the scrub strip: a row of small frames along the video, shown over the bar while it's dragged -----
// Each slot is a seventh of the video; a frame shown while the video is in a slot's middle (playing,
// or moved there by the drag) is copied, small, into it. Read from the frame on the CPU, a few
// thousand pixels once a slot: the decoder's ABGR, or the system player's YVU 4:2:0.
enum { VS_N = 7, VS_W = 112, VS_H = 64 };
static vita2d_texture *vs_tex[VS_N];
static unsigned char vs_have[VS_N];
static uint64_t vs_dur; static unsigned vs_seek_at;
static void vs_feed(const LvVideo *v, vita2d_texture *t, int fw, int fh) {
  uint64_t d = v ? lv_video_duration(v) : 0;
  if (!v || !t || d < 4000 || fw < 16 || fh < 16) return;
  if (vs_of != v || vs_dur != d) { vs_of = v; vs_dur = d; memset(vs_have, 0, sizeof vs_have); }
  if (frame_no - vs_seek_at < 14 || lv_video_buffering(v)) return; // (just moved: the frame may still be the one before)
  uint64_t q = lv_video_pos(v);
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
  // (the frame fitted into the slot, cut at the sides or the top and bottom, as a cover)
  float sc = fmaxf((float)VS_W / fw, (float)VS_H / fh), ox = (fw - VS_W / sc) / 2, oy = (fh - VS_H / sc) / 2;
  if (fmt == SCE_GXM_TEXTURE_FORMAT_A8B8G8R8) {
    unsigned stride = sceGxmTextureGetType(g) == SCE_GXM_TEXTURE_LINEAR_STRIDED ? sceGxmTextureGetStride(g) : ((tw + 7) & ~7u) * 4;
    for (int y = 0; y < VS_H; y++) {
      unsigned sy = (unsigned)(oy + (y + 0.5f) / sc); if (sy >= (unsigned)fh) sy = fh - 1;
      const uint32_t *row = (const uint32_t *)(src + (size_t)sy * stride);
      for (int x = 0; x < VS_W; x++) { unsigned sx = (unsigned)(ox + (x + 0.5f) / sc); if (sx >= (unsigned)fw) sx = fw - 1; dst[y * dstr + x] = row[sx] | 0xFF000000u; }
    }
  } else if (fmt == SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC1) {
    // (Y a byte a pixel, then V and U together at half the size each way; every read kept inside the
    //  smallest the frame can be, whatever its rows' real length)
    size_t stride = (tw + 15) & ~15u, lim = (size_t)tw * th * 3 / 2;
    for (int y = 0; y < VS_H; y++) {
      unsigned sy = (unsigned)(oy + (y + 0.5f) / sc); if (sy >= (unsigned)fh) sy = fh - 1;
      for (int x = 0; x < VS_W; x++) {
        unsigned sx = (unsigned)(ox + (x + 0.5f) / sc); if (sx >= (unsigned)fw) sx = fw - 1;
        size_t yi = (size_t)sy * stride + sx, ci = stride * th + (size_t)(sy / 2) * stride + (sx & ~1u);
        if (yi >= lim || ci + 1 >= lim) { dst[y * dstr + x] = 0xFF000000u; continue; }
        int Y = src[yi] - 16, V = src[ci] - 128, U = src[ci + 1] - 128;
        int r = (298 * Y + 409 * V + 128) >> 8, gg = (298 * Y - 100 * U - 208 * V + 128) >> 8, b = (298 * Y + 516 * U + 128) >> 8;
        r = r < 0 ? 0 : r > 255 ? 255 : r; gg = gg < 0 ? 0 : gg > 255 ? 255 : gg; b = b < 0 ? 0 : b > 255 ? 255 : b;
        dst[y * dstr + x] = 0xFF000000u | (unsigned)b << 16 | (unsigned)gg << 8 | (unsigned)r;
      }
    }
  } else return; // (another kind of frame: its slot stays a blank)
  vs_have[j] = 1;
}
// The strip, centred over the bar at y; the slot under the drag lit
static void vs_draw(const LvVideo *v, float y, float f, int a) {
  uint64_t d = lv_video_duration(v);
  if (vs_of != v || vs_dur != d) { vs_of = v; vs_dur = d; memset(vs_have, 0, sizeof vs_have); }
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
// a small padlock: its shackle (open when unlocked), its body
static void padlock(float cx, float cy, int open, unsigned c) {
  for (int k = 0; k <= 16; k++) { float an = 3.14159f + k / 16.0f * 3.14159f; float ox = open ? 5 : 0; circle(cx + ox + cosf(an) * 6, cy - 3 + sinf(an) * 6, 1.4f, c); }
  if (!open) { rrect(cx - 7, cy - 4, 2, 5, 1, c); }
  rrect(cx + 5 + (open ? 5 : 0), cy - 4, 2, 5, 1, c);
  rrect(cx - 9, cy, 18, 13, 3, c);
  circle(cx, cy + 6, 2, RGBA(20, 12, 16, 255));
}
static void vctl_draw(const LvVideo *v, int a, float have) {
  if (!v) return;
  uint64_t d = lv_video_duration(v), q = lv_video_pos(v);
  float f = d ? fminf(1, q / (float)d) : 0;
  grad(0, H - 150, W, 150, RGBA(0, 0, 0, 255), 0, 150 * a / 240, 0);
  grad(0, 0, W, 70, RGBA(0, 0, 0, 255), 90 * a / 240, 0, 0);
  unsigned ink = with_alpha(TEXT, a);
  // the middle: back ten, play/pause, on ten (bare, white, as the reference: no discs behind)
  // (a soft dark shadow under each, so they read on a light picture too)
  unsigned sh = RGBA(0, 0, 0, 110 * a / 240);
  // (each icon's shadow is the icon itself, faint, drawn a little around and below it: a soft edge
  //  that follows its shape, not a disc behind it)
  static const float sho[][2] = {{-2, 1}, {2, 1}, {0, 3}}; // (three passes: soft enough, and light to draw every frame)
  sh = RGBA(0, 0, 0, 60 * a / 240);
  // (play and pause turn into each other: one shrinks and fades as the other grows in)
  static float pz = 1;
  pz += ((lv_video_paused(v) ? 0.0f : 1.0f) - pz) * ease(0.3f);
  float tri_s = 34 * (0.55f + 0.45f * (1 - pz)), bar_h = 70 * (0.55f + 0.45f * pz);
  for (int o = 0; o < 3; o++) {
    float ox = sho[o][0], oy = sho[o][1];
    if (pz < 0.5f) { if (o == 2) round_tri(W / 2 + 2 + ox, VC_BTN_Y + oy, tri_s, sh); } // (the rounded one's shadow: once, below)
    else { rrect(W / 2 - 24 + ox, VC_BTN_Y - bar_h / 2 + oy, 17, bar_h, 6, sh); rrect(W / 2 + 7 + ox, VC_BTN_Y - bar_h / 2 + oy, 17, bar_h, 6, sh); }
    vc_skip_icon(W / 2 - VC_SKIP_DX + ox, VC_BTN_Y + oy, -1, sh); vc_skip_icon(W / 2 + VC_SKIP_DX + ox, VC_BTN_Y + oy, 1, sh);
  }
  if (pz < 0.98f) round_tri(W / 2 + 2, VC_BTN_Y, tri_s, with_alpha(TEXT, (int)(a * (1 - pz)))); // (rounded corners; its middle on the button's)
  if (pz > 0.02f) { unsigned bi = with_alpha(TEXT, (int)(a * pz)); rrect(W / 2 - 24, VC_BTN_Y - bar_h / 2, 17, bar_h, 6, bi); rrect(W / 2 + 7, VC_BTN_Y - bar_h / 2, 17, bar_h, 6, bi); }
  vc_skip_icon(W / 2 - VC_SKIP_DX, VC_BTN_Y, -1, ink);
  vc_skip_icon(W / 2 + VC_SKIP_DX, VC_BTN_Y, 1, ink);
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
    rrect(sx - 12, vy - 6, 8, 12, 2, ink);
    for (int k = 0; k < 9; k++) vita2d_draw_rectangle(sx - 4 + k, vy - 6 - k, 1, 12 + k * 2, ink);
    // (its waves: as many as it's loud, three at most; held, they pulse outwards)
    for (int w2 = 1; w2 <= 3; w2++) {
      float on_w = fminf(1, fmaxf(0, fv * 3 - (w2 - 1)));
      if (on_w <= 0) break;
      float rr = 7 * w2 + vgrow * 1.6f * sinf(frame_no * 0.25f - w2 * 0.9f);
      for (int j = -5; j <= 5; j++) { float an = j * 0.15f; circle(sx + 7 + cosf(an) * rr, vy + sinf(an) * rr, 1.3f, with_alpha(TEXT, (int)(a * on_w))); }
    } }
  if (vctl_can_lock) { // the lock: a glass button under the back button
    circle(VC_LOCK_X, VC_LOCK_Y + 2, 31, RGBA(0, 0, 0, a / 3));
    circle(VC_LOCK_X, VC_LOCK_Y, 30, with_alpha(SURF2, a * 3 / 4));
    padlock(VC_LOCK_X, VC_LOCK_Y - 1, 1, ink);
  }
  // the title over the bar, at the left: what it's from, small, then its name, bold, with ›
  if (vctl_sub[0]) text_fit(28, VC_BAR_Y - 54, with_alpha(TEXT, a * 200 / 255), 15, vctl_sub, W / 2);
  if (vctl_title[0]) { char t[180]; snprintf(t, sizeof t, "%s \u203a", vctl_title); text_fit(29, VC_BAR_Y - 26, ink, 22, t, W - 220); text_fit(28, VC_BAR_Y - 26, ink, 22, t, W - 220); }
  // the download button at the right, over the bar
  if (vctl_can_save) {
    float dx = W - 60, dy = VC_BAR_Y - VC_DL_UP; // (well clear of the bar)
    circle(dx, dy, 28, vctl_saved ? with_alpha(ACC, a) : with_alpha(TEXT, a / 5));
    icon_sc(vctl_saved ? "check" : "save", dx, dy, 1.35f, vctl_saved ? RGBA(20, 12, 16, a) : ink);
  }
  // the bar: thick, the whole, what's here, what's played; under a finger it grows and follows it
  const float bx = 28, bw = W - 56;
  static float vc_grow; vc_grow += ((vc_scrub ? 1.0f : 0.0f) - vc_grow) * ease(0.3f);
  float th = 22 + vc_grow * 14, by = VC_BAR_Y - th / 2;
  float shown_f = vc_scrub ? vc_scrub_f : f;
  rrect(bx, by, bw, th, th / 2, with_alpha(TEXT, a / 4));
  if (have >= 0) rrect(bx, by, bw * fminf(1, have), th, th / 2, with_alpha(TEXT, a * 2 / 5));
  if (have >= 0 && have < 0.995f) { // (still coming: a shimmer runs along the part not here yet)
    float h0 = bx + bw * fmaxf(0, have), span = bx + bw - h0, ph = fmodf(frame_no / 70.0f, 1.0f), sw = fminf(60, span);
    float sx0 = h0 + (span - sw) * ph;
    for (int g = 0; g < 6; g++) rrect(sx0 + g * sw / 6, by, sw / 6 + 1, th, th / 3, with_alpha(TEXT, (int)(a / 5 * sinf((g + 0.5f) / 6 * 3.14159f))));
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
  // (dragging: a small picture of where it is floats over the finger. The video itself is moved there
  //  now and then while dragging (twice a second, and only for a real change), not every frame)
  if (vc_scrub && d) {
    static unsigned seek_at; static float seek_f = -1;
    if (frame_no - seek_at > 30 && fabsf(vc_scrub_f - seek_f) * d > 2000) { seek_at = vs_seek_at = frame_no; seek_f = vc_scrub_f; lv_video_seek((LvVideo *)v, (int64_t)(d * vc_scrub_f)); }
    // (the strip of frames along the video just over the bar; the picture of where it is above that)
    int strip = d >= 4000 && v == vs_of;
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
  // (dragging the bar: the place follows the finger; let go, it plays from there)
  if (in.touching && in.down_y > VC_BAR_Y - VC_BAND + 8 && in.down_y < VC_BAR_Y + VC_BAND && d && !vc_in_pill(in.down_x, in.down_y)) { vc_scrub = 1; vc_scrub_f = fminf(1, fmaxf(0, (in.tx - bx) / bw)); }
  else if (vc_scrub) { vc_scrub = 0; vs_seek_at = frame_no; lv_video_seek((LvVideo *)v, (int64_t)(d * vc_scrub_f)); }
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
