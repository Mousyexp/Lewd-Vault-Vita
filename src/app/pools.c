// The Library's pictures as they're asked for and come, the screen buffers, drawing a picture as a card.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// (a picture of a tray's as a small texture of its own, maxs at most each way: kept when its place goes
//  to another, the downloads pane's thumbnails surviving a new search)
static vita2d_texture *pic_copy(vita2d_texture *c, int maxs) {
  int w = c ? (int)vita2d_texture_get_width(c) : 0, h = c ? (int)vita2d_texture_get_height(c) : 0;
  if (w <= 0 || h <= 0) return NULL;
  float s = fminf(1.0f, (float)maxs / (w > h ? w : h));
  int nw = (int)(w * s), nh = (int)(h * s);
  if (nw < 1) nw = 1;
  if (nh < 1) nh = 1;
  vita2d_texture *t = tex_new(nw, nh);
  LvShrink *sh = t ? lv_shrink_new(w, h, nw, nh, vita2d_texture_get_datap(t), vita2d_texture_get_stride(t)) : NULL;
  uint8_t *row = sh ? malloc((size_t)w * 4) : NULL;
  // (a row at a time out of video memory, which the processor reads slowly: each once)
  const uint8_t *src = vita2d_texture_get_datap(c);
  unsigned stride = vita2d_texture_get_stride(c);
  for (int y = 0; row && y < h; y++) { memcpy(row, src + (size_t)y * stride, (size_t)w * 4); lv_shrink_row(sh, row); }
  lv_shrink_end(sh);
  free(row);
  if (t && !row) { vita2d_free_texture(t); return NULL; } // (never drawn yet: freed at once)
  if (t) vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  return t;
}

// A window's backdrop: what was on screen, blurred, then dimmed. The frame on the display when the
// window opened is read once (a few ms), shrunk eight times by averaging, blurred once more there,
// and drawn stretched back with smooth filtering: a soft frosted copy behind it.
#define BLUR_W 240
#define BLUR_H 136
static vita2d_texture *blur_tex;
static unsigned blur_last;
static void blur_snap(void) {
  // (the frame the display was given last: a whole one, and nothing's drawn into it before this one is
  //  handed over. Not the last one drawn (vita2d_get_current_fb): the GPU may still be at it, the copy came
  //  out in bands, and it can't be waited for here, in the middle of a frame's drawing: sceGxmFinish isn't
  //  for there, and Vita3K then lost what the frame had drawn so far, and could crash)
  SceDisplayFrameBuf on;
  memset(&on, 0, sizeof on);
  on.size = sizeof on;
  if (sceDisplayGetFrameBuf(&on, SCE_DISPLAY_SETBUF_NEXTFRAME) < 0 || !on.base || on.width < W || on.height < H) return;
  const uint32_t *fb = on.base;
  const size_t stride = on.pitch; // (vita2d's: 960)
  // (the same screen as the last blur, as when a menu is opened again or Filter follows Sort: that
  //  blur, as it is; 256 pixels looked at to know)
  static uint32_t blur_fp;
  uint32_t fp = 2166136261u;
  for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) { fp ^= fb[(size_t)(y * 34 + 17) * stride + x * 60 + 30]; fp *= 16777619u; }
  if (blur_tex && fp == blur_fp) return;
  blur_fp = fp;
  if (!blur_tex) {
    blur_tex = tex_new(BLUR_W, BLUR_H);
    if (!blur_tex) return;
    vita2d_texture_set_filters(blur_tex, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  }
  // (a quarter each way, four pixels of each 4x4 block averaged (the display's memory isn't cached:
  //  reading all sixteen was most of the time this took); three box passes across and three down come
  //  out as a smooth Gaussian, no blocks or streaks when stretched back)
  static uint16_t ch[3][BLUR_W * BLUR_H], tmp[BLUR_W * BLUR_H];
  for (int by = 0; by < BLUR_H; by++) {
    const uint32_t *r1 = fb + (size_t)(by * 4 + 1) * stride, *r3 = r1 + 2 * stride;
    for (int bx = 0; bx < BLUR_W; bx++) {
      uint32_t c0 = r1[bx * 4], c1 = r1[bx * 4 + 2], c2 = r3[bx * 4 + 1], c3 = r3[bx * 4 + 3];
      unsigned r = (c0 & 255) + (c1 & 255) + (c2 & 255) + (c3 & 255);
      unsigned g = ((c0 >> 8) & 255) + ((c1 >> 8) & 255) + ((c2 >> 8) & 255) + ((c3 >> 8) & 255);
      unsigned b = ((c0 >> 16) & 255) + ((c1 >> 16) & 255) + ((c2 >> 16) & 255) + ((c3 >> 16) & 255);
      int i = by * BLUR_W + bx;
      ch[0][i] = (uint16_t)(r * 64); ch[1][i] = (uint16_t)(g * 64); ch[2][i] = (uint16_t)(b * 64); // (x256 fixed point)
    }
  }
  const int R = 3; // (each pass: 7 wide; the /7 below is a multiply)
  for (int c = 0; c < 3; c++) {
    uint16_t *a = ch[c];
    for (int it = 0; it < 3; it++) {
      for (int y = 0; y < BLUR_H; y++) { // across: a running sum
        const uint16_t *row = a + y * BLUR_W;
        unsigned sum = 0;
        for (int d = -R; d <= R; d++) sum += row[d < 0 ? 0 : d];
        for (int x = 0; x < BLUR_W; x++) {
          tmp[y * BLUR_W + x] = (uint16_t)(((uint64_t)sum * 9363) >> 16); // (/7: the Cortex-A9 has no divide instruction)
          int out = x - R < 0 ? 0 : x - R, in = x + R + 1 >= BLUR_W ? BLUR_W - 1 : x + R + 1;
          sum += row[in] - row[out];
        }
      }
      for (int x = 0; x < BLUR_W; x++) { // down
        unsigned sum = 0;
        for (int d = -R; d <= R; d++) sum += tmp[(d < 0 ? 0 : d) * BLUR_W + x];
        for (int y = 0; y < BLUR_H; y++) {
          a[y * BLUR_W + x] = (uint16_t)(((uint64_t)sum * 9363) >> 16);
          int out = y - R < 0 ? 0 : y - R, in = y + R + 1 >= BLUR_H ? BLUR_H - 1 : y + R + 1;
          sum += tmp[in * BLUR_W + x] - tmp[out * BLUR_W + x];
        }
      }
    }
  }
  uint8_t *d = vita2d_texture_get_datap(blur_tex);
  unsigned ds = vita2d_texture_get_stride(blur_tex);
  for (int y = 0; y < BLUR_H; y++) {
    uint32_t *o = (uint32_t *)(d + (size_t)y * ds);
    for (int x = 0; x < BLUR_W; x++) { int i = y * BLUR_W + x; o[x] = RGBA(ch[0][i] >> 8, ch[1][i] >> 8, ch[2][i] >> 8, 255); }
  }
}
// (call first thing when drawing a window, each frame it's up; a: how dark over the blur, 0-255;
//  fade: 0-1 as it comes in)
static int backdrop_light; // (set by a window for one call: half the blur, a third of the dim; the filter and sort menus)
static void popup_backdrop(int a, float fade) {
  if (frame_no - blur_last > 3) blur_snap(); // (just opened: what's behind it now. The display can be three frames behind: a window closed since then could still be on it)
  blur_last = frame_no;
  if (fade > 1) fade = 1;
  float bl = 1;
  if (backdrop_light) { bl = 0.45f; a /= 3; backdrop_light = 0; }
  if (blur_tex) vita2d_draw_texture_tint_scale(blur_tex, 0, 0, (float)W / BLUR_W, (float)H / BLUR_H, RGBA(255, 255, 255, (int)(255 * fade * bl)));
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(a * fade)));
}

static vita2d_texture *big_tex;
static vita2d_texture *upload(const LvPixels *px);
static void free_later(vita2d_texture *t);

// Screen-size pictures (the full views'): copied into one of three buffers made once, a view of exactly
// the picture's size onto it, wide or tall (no GPU memory made or freed per picture). Never one the GPU may
// still draw or one still shown; larger ones, and any when all three are busy, get a texture of their own.
static vita2d_texture *scr_buf[6];
static vita2d_texture scr_view[6];
static int scr_next[2];
static unsigned scr_used[6]; // (the frame each was last drawn in)
static void scr_stamp(const vita2d_texture *t) { if (t >= scr_view && t < scr_view + 6) scr_used[t - scr_view] = frame_no; }
static int scr_shown(const vita2d_texture *v);  // (the one shown, fading, or the Browser's)
static int scr_cached(const vita2d_texture *v); // (kept for later: the viewer's either side, the reader's pages)
static void scr_uncache(const vita2d_texture *v);
static int is_view(const vita2d_texture *t) { return t >= scr_view && t < scr_view + 6; }
static void release_tex(vita2d_texture *t) { if (t && !is_view(t)) free_later(t); }
// set: 0 the Library's full view, 1 the Browser's
static vita2d_texture *screen_tex(int set, int w, int h) {
  if (w <= 0 || h <= 0) return NULL;
  unsigned stride = (((unsigned)w + 7) & ~7u) * 4;
  if ((size_t)stride * h > (size_t)W * H * 4) return tex_new(w, h);
  // (a buffer drawn this frame or the last may still be read by the GPU, and one still shown or fading
  //  is never written; one only kept in a cache is taken back from it; none free: a texture of its own)
  int k = -1, kc = -1;
  for (int j = 0; j < 3; j++) {
    int c = set * 3 + (scr_next[set] + j) % 3;
    vita2d_texture *v = &scr_view[c];
    if (scr_buf[c] && (frame_no - scr_used[c] < 2 || scr_shown(v))) continue;
    if (!scr_buf[c] || !scr_cached(v)) { k = c; break; }
    if (kc < 0) kc = c;
  }
  if (k < 0) k = kc;
  if (k < 0) return tex_new(w, h);
  scr_next[set] = (k - set * 3 + 1) % 3;
  if (scr_buf[k]) scr_uncache(&scr_view[k]);
  if (!scr_buf[k]) {
    scr_buf[k] = tex_new(W, H);
    if (!scr_buf[k]) return tex_new(w, h);
  }
  vita2d_texture *v = &scr_view[k];
  *v = *scr_buf[k];
  sceGxmTextureInitLinearStrided(&v->gxm_tex, vita2d_texture_get_datap(scr_buf[k]), SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, w, h, stride);
  scr_used[k] = frame_no; // (spoken for while it's being filled)
  return v;
}
// A picture on its way into its texture, some rows a frame: a comic's page as wide as the screen is 5 MB,
// and copied in one go it held a frame up.
typedef struct { LvPixels px; vita2d_texture *t; int row; } Stage;
// Into t; the pixels are its own from then on. 0: no texture to be had, and they're still the caller's.
static int stage_put(Stage *s, vita2d_texture *t, LvPixels *px) {
  if (!t) return 0;
  *s = (Stage){*px, t, 0};
  px->rgba = NULL;
  return 1;
}
// More of it, until `us` have gone since t0: its texture once it's whole (the caller's then), NULL before.
static vita2d_texture *stage_step(Stage *s, uint64_t t0, unsigned us) {
  if (!s->t) return NULL;
  const LvPixels *px = &s->px;
  uint8_t *d = vita2d_texture_get_datap(s->t);
  size_t stride = (((size_t)px->w + 7) & ~(size_t)7) * 4, row = (size_t)px->w * 4;
  scr_stamp(s->t);
  while (s->row < px->h) {
    int end = s->row + 32 < px->h ? s->row + 32 : px->h;
    for (int y = s->row; y < end; y++) memcpy(d + y * stride, px->rgba + y * row, row);
    s->row = end;
    if (end < px->h && sceKernelGetProcessTimeWide() - t0 > us) return NULL;
  }
  vita2d_texture *t = s->t;
  vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  free(s->px.rgba);
  memset(s, 0, sizeof *s);
  return t;
}
static void stage_drop(Stage *s) { if (s->t) { release_tex(s->t); free(s->px.rgba); memset(s, 0, sizeof *s); } }
// The picture shown, made again at exactly the size it's drawn at: zoomed in, or small above its details.
// Asked for once it has been that size a moment, and drawn while it is.
typedef struct { vita2d_texture *t; int key, w, h, ask, still; unsigned at; float was, tw; } Fine; // (key: whose, from 1; w x h: the size asked for, at: when, ask: not here yet)
static Fine vfine, wfine; // (the Library's full view's, and the comic reader's; the Browser's)
static void fine_drop(Fine *f) { release_tex(f->t); memset(f, 0, sizeof *f); }
static void fine_take(Fine *f, vita2d_texture *t) {
  f->ask = 0;
  if (t && fabsf(vita2d_texture_get_width(t) - f->tw) <= 1) release_tex(t); // (no bigger to be had: the one at hand does)
  else if (t) { release_tex(f->t); f->t = t; }
}
static int fine_busy(const Fine *f) { return f->ask && frame_no - f->at < 600; }
// 1: time to ask for one, w x h. For a picture drawn dw x dh from a texture tw wide, its own pixels ow across (0: not known).
static int fine_due(Fine *f, int key, float tw, float dw, float dh, int ow, int *w, int *h) {
  if (f->key != key) { fine_drop(f); f->key = key; }
  f->still = fabsf(dw - f->was) < 0.3f ? f->still + 1 : 0;
  f->was = dw;
  if (f->still < 10 || fine_busy(f) || dw < 8 || dh < 8) return 0;
  float s = fminf(1, fminf(2048 / dw, 2048 / dh)); // (no bigger than it is itself, nor than 16 MB)
  if (ow > 0 && dw * s > ow) s = ow / dw;
  *w = (int)(dw * s + 0.5f); *h = (int)(dh * s + 0.5f);
  if (abs(*w - (int)tw) <= 1 || abs(*w - f->w) <= 1) return 0; // (the one at hand is that big, or it was asked for)
  f->w = *w; f->h = *h; f->at = frame_no; f->tw = tw;
  return 1;
}
// It, when it's nearer that size than the one at hand is; else NULL.
static vita2d_texture *fine_tex(const Fine *f, int key, float tw, float dw) {
  if (!f->t || f->key != key) return NULL;
  float fw = vita2d_texture_get_width(f->t);
  return fabsf(dw - fw) <= 1 || (dw > tw + 1 && fw > tw) ? f->t : NULL;
}
// Drawn as big as it is (a pixel more or less is only rounding), a picture goes on whole pixels: half of
// one over, each of its pixels was mixed with the next, and all of it was soft.
static int own_size(float tw, float th, float dw, float dh) { return fabsf(dw - tw) <= 1 && fabsf(dh - th) <= 1; }
static float on_px(float c, float n) { return roundf(c - n / 2) + n / 2; } // (the middle of n of them, moved onto whole ones)
static int big_item = -1, big_gen, big_failed, big_lost; // (lost: let go while another screen was up: asked for again once it's back)
// (the full view's pictures kept either side of the one shown: the one just left, and the next one,
//  decoded ahead; going to either is instant, nothing loaded again)
static vita2d_texture *bigc_tex[2]; static int bigc_item[2] = {-1, -1}; static int big_pref_item = -1, big_prefetching;
static int big_pref_gen; // (the ask that fetches it ahead: its own, so a picture swapped in meanwhile doesn't lose it)
static int big_pref_bad = -1; // (one fetched ahead that came back with nothing: not asked for again and again)
static int bigc_near[2] = {-1, -1}; // (the pictures either side of the one shown: never pushed out for another)
static void bigc_put(int item, vita2d_texture *t) {
  if (!t || item < 0) { release_tex(t); return; }
  int s = bigc_item[0] == item ? 0 : bigc_item[1] == item ? 1 : bigc_item[0] == -1 ? 0 : bigc_item[1] == -1 ? 1 : -1;
  if (s < 0) { // (both full: the one that isn't next to the picture shown goes; the older one if both are)
    int n0 = bigc_item[0] == bigc_near[0] || bigc_item[0] == bigc_near[1];
    int n1 = bigc_item[1] == bigc_near[0] || bigc_item[1] == bigc_near[1];
    if (n0 && n1 && item != bigc_near[0] && item != bigc_near[1]) { release_tex(t); return; }
    s = (n0 && !n1) ? 1 : 0;
  }
  if (bigc_tex[s] && bigc_tex[s] != t) release_tex(bigc_tex[s]);
  bigc_tex[s] = t; bigc_item[s] = item;
}
// (a slideshow that fades: the picture before stays a moment, fading out under the new one)
static vita2d_texture *fade_tex;
static unsigned fade_at;
static int xfade_wanted;

static short *slot_of; // per item: its picture in the tray, or -1 (no search through them for every card)
static void lib_gone(int i) {
  if (i >= vault.n || !tstate || !slot_of) return;
  if (tstate[i] == 2) tstate[i] = 0; // (1: asked for again already, a better one)
  slot_of[i] = -1;
}
static Tray lib_tray = {.gone = lib_gone};
static vita2d_texture *thumb_of(int i) {
  Pic *p = tray_pic(&lib_tray, slot_of, i);
  if (!p) return NULL;
  p->used = frame_no;
  return &p->tex;
}
// (how far it has come up from its loading card: 0 just come, 1 a moment later)
static float thumb_in(int i) { const Pic *p = tray_pic(&lib_tray, slot_of, i); return p && frame_no - p->at < 12 ? (frame_no - p->at) / 12.0f : 1; }
// The full view's picture: on its way into its texture, and there (t NULL: it couldn't be read)
static struct { Stage s; int item, gen, vgen; } big_in;
static Fine *big_fine; static int big_fine_w, big_fine_h; // (whose finer copy ask_big was asked for last, and how big)
static void big_here(int item, int gen, vita2d_texture *t) {
  if (big_fine && big_fine->ask == gen) fine_take(big_fine, t);
  else if (item == big_pref_item && gen == big_pref_gen) { // (the next one, fetched ahead: kept, not shown)
    big_pref_item = -1;
    if (t) bigc_put(item, t); else big_pref_bad = item;
  } else if (gen == big_gen) {
    if (xfade_wanted && big_tex && big_item != item) { release_tex(fade_tex); fade_tex = big_tex; fade_at = frame_no; }
    else if (big_tex && big_item >= 0 && big_item != item) bigc_put(big_item, big_tex); // (the one before: kept)
    else release_tex(big_tex);
    big_tex = t;
    big_item = item;
    LOG("big %d: tex=%p\n", item, (void *)big_tex);
    big_failed = !big_tex;
  } else release_tex(t); // (another's asked for since)
}
static void take_results(void) {
  if (big_in.s.t) {
    // (one waited for gets more of the frame than one fetched ahead)
    vita2d_texture *t = stage_step(&big_in.s, sceKernelGetProcessTimeWide(), big_in.gen == big_gen && big_pref_item < 0 ? 4000 : 2000);
    if (t && (big_in.vgen != vgen || big_in.item >= vault.n)) release_tex(t); // (that vault is gone)
    else if (t) big_here(big_in.item, big_in.gen, t);
  }
  if (!ndone) return; // (nothing decoded since: no lock taken)
  pthread_mutex_lock(&mx);
  // (at most six a frame, two while the grid is flung fast: the rest the next, so a flood of them
  //  never holds a frame up; and none more once this frame has spent 3 ms on them)
  int cap = fabsf(scroll_v) > 30 ? 2 : 6;
  int n = ndone < cap ? ndone : cap;
  for (int k = 0, big = big_in.s.t != NULL; k < n; k++) if (done[k].big && big++) n = k; // (the full view's one at a time)
  Done got[16];
  memcpy(got, done, n * sizeof *got);
  memmove(done, done + n, (ndone - n) * sizeof *done);
  ndone -= n;
  if (n && nwant) pthread_cond_signal(&cv); // (room again: the worker carries on)
  pthread_mutex_unlock(&mx);
  uint64_t t0 = sceKernelGetProcessTimeWide();
  for (int k = 0; k < n; k++) {
    Done *d = &got[k];
    if (k > 0 && !d->big && sceKernelGetProcessTimeWide() - t0 > 3000) {
      // (out of time: back to the front of the queue for the next frame)
      pthread_mutex_lock(&mx);
      int rest = n - k;
      if (ndone + rest <= 16) { memmove(done + rest, done, ndone * sizeof *done); memcpy(done, got + k, rest * sizeof *got); ndone += rest; }
      else for (int j = k; j < n; j++) { if (got[j].item < vault.n && got[j].item >= 0 && !got[j].big) tstate[got[j].item] = 0; free(got[j].px.rgba); }
      pthread_mutex_unlock(&mx);
      break;
    }
    if (d->vgen != vgen || d->item >= vault.n) { free(d->px.rgba); continue; }
    if (d->big) {
      int wanted = d->gen == big_gen || (d->item == big_pref_item && d->gen == big_pref_gen) || (big_fine && big_fine->ask == d->gen);
      if (wanted && !(d->px.rgba && stage_put(&big_in.s, screen_tex(0, d->px.w, d->px.h), &d->px))) big_here(d->item, d->gen, NULL);
      big_in.item = d->item; big_in.gen = d->gen; big_in.vgen = d->vgen;
    } else {
      Pic *had = tray_pic(&lib_tray, slot_of, d->item);
      int k2 = d->px.rgba ? tray_put(&lib_tray, d->item, &d->px, d->ah, d->coarse) : -1;
      if (k2 >= 0) {
        if (!had) tint_learn(vault.items[d->item].id, &d->px);
        slot_of[d->item] = (short)k2;
        tstate[d->item] = 2;
      } else if (had) { // (no better one to be had, or no room for it this moment: the one shown stays)
        if (!d->px.rgba) { had->ah = (short)d->ah; had->coarse = 0; }
        tstate[d->item] = 2;
      } else tstate[d->item] = d->px.rgba && lib_tray.sheet[0] ? 0 : 3; // (no room: asked for again)
    }
    free(d->px.rgba);
  }
}
// The size a card is drawn at, for its picture (the picture's own shape, whatever the card's: it covers it)
static void want_size(int item, float w, float h) {
  if (!tsize_h || item < 0 || item >= vault.n || w < 1 || h < 1) return;
  int ph = card_pic_h(w, h, pic_aspect(&vault.items[item]));
  tsize_h[item] = (unsigned short)(ph > 640 ? 640 : ph);
}
static unsigned char *tfine; // per item: 1 when its next picture is to be made from the picture itself
// Whether an item's picture is to be asked for: it has none, or (the one it has shown meanwhile) one made
// for another size of card, or one from a thumbnail smaller than its card, when the picture itself is wanted
static int thumb_due(int i) {
  if (tstate[i] == 0) return 1;
  const Pic *p = tstate[i] == 2 ? tray_pic(&lib_tray, slot_of, i) : NULL;
  return p && ((tsize_h[i] && !pic_fits(p, tsize_h[i])) || (p->coarse && tfine[i]));
}
// What a card of w x h still wants of its picture: 0 nothing (or it's on its way, or there's none to be
// had), 1 the picture, 2 one its own size (it has a smaller or a bigger one), 3 a finer one (from the
// picture itself: its thumbnail is smaller than the card)
static int thumb_wants(int i, float w, float h) {
  if (tstate[i] == 1 || tstate[i] == 3) return 0;
  const Pic *p = tray_pic(&lib_tray, slot_of, i);
  if (!p) return 1;
  int ph = card_pic_h(w, h, pic_aspect(&vault.items[i]));
  return !pic_fits(p, ph > 640 ? 640 : ph) ? 2 : p->coarse ? 3 : 0;
}
// (a card's picture put on the list of what's asked for, when it wants one)
static void thumb_ask(int i, float w, float h, int *list, int *n, int max) {
  if (i < 0 || i >= vault.n || *n >= max || tstate[i] == 3) return;
  const Pic *p = tray_pic(&lib_tray, slot_of, i);
  int ph = card_pic_h(w, h, pic_aspect(&vault.items[i]));
  if (p && pic_fits(p, ph > 640 ? 640 : ph)) return;
  want_size(i, w, h);
  list[(*n)++] = i;
}
// The cards the screen wants now; the ones asked for before and no longer wanted go back to "not
// asked" (only those few are looked at, not every item, every frame).
static void ask_thumbs(const int *items, int n) {
  // (the same list as last frame, the usual case: nothing to do, no lock)
  static int last[64], nlast = -1;
  if (n > 64) n = 64;
  if (lib_tray.full_at && frame_no - lib_tray.full_at < 30) n = 0; // (no room for more a moment ago)
  if (n == nlast && !memcmp(items, last, n * sizeof *items)) {
    int unasked = 0; // (one let go meanwhile, its request dropped: asked again)
    for (int k = 0; k < n && !unasked; k++) unasked = thumb_due(items[k]);
    if (!unasked) return;
  }
  nlast = n;
  memcpy(last, items, nlast * sizeof *items);
  pthread_mutex_lock(&mx);
  for (int k = 0; k < nwant; k++) if (tstate[want[k]] == 1) tstate[want[k]] = slot_of[want[k]] >= 0 ? 2 : 0;
  nwant = 0;
  int fresh = 0;
  for (int k = 0; k < n; k++) {
    if (thumb_due(items[k])) { tstate[items[k]] = 1; want_fine[nwant] = tfine[items[k]]; want[nwant++] = items[k]; fresh = 1; }
  }
  if (fresh) pthread_cond_signal(&cv); // (the worker woken only when there's something for it)
  pthread_mutex_unlock(&mx);
}
// The slideshow's next slide, known ahead so its picture is decoded before it's due (slideshow.c's session
// order; shuffle's random one picked now and kept; else the next)
static int ss_pre_k = -1, ss_pre_for = -1;
static int slide_next_k(void);
static int is_tall(const LvItem *it) { return it->width > 0 && it->height > it->width * 2.2f && strcmp(it->kind, "video"); }
static void big_box(int item, int *w, int *h); // (the size it's shown at: viewopt.c)
static void ask_big(int item) {
  big_lost = 0;
  // (the one being fetched ahead, wanted now: it's shown as it comes, not asked for again from the start)
  if (!big_fine_w && !big_prefetching && item >= 0 && big_pref_item == item && big_pref_gen == big_gen) {
    pthread_mutex_lock(&mx); big_pref_item = -1; pthread_mutex_unlock(&mx);
    big_failed = 0;
    return;
  }
  // (kept already: swapped in at once, the one shown kept in its place)
  if (!big_fine_w && big_pref_item != item) for (int c = 0; c < 2; c++) if (bigc_item[c] == item && bigc_tex[c]) {
    vita2d_texture *t = bigc_tex[c]; bigc_tex[c] = NULL; bigc_item[c] = -1;
    if (xfade_wanted && big_tex && big_item != item) { release_tex(fade_tex); fade_tex = big_tex; fade_at = frame_no; } // (a fading slideshow: it fades out under the new one, as one decoded now does)
    else if (big_tex && big_item >= 0) bigc_put(big_item, big_tex); else release_tex(big_tex);
    big_tex = t; big_item = item; big_failed = 0;
    pthread_mutex_lock(&mx); big_gen++; pthread_mutex_unlock(&mx);
    return;
  }
  pthread_mutex_lock(&mx); // (the loader reads the ask under it: lost with the cache above, it raced)
  if (!big_prefetching && !big_fine_w) big_pref_item = -1; // (asked for to be shown: not one fetched ahead)
  big_gen++;
  if (big_prefetching) big_pref_gen = big_gen;
  big_ask.item = item;
  big_ask.gen = big_gen;
  if (big_fine_w) { big_fine->ask = big_gen; big_ask.max_w = big_fine_w; big_ask.max_h = big_fine_h; }
  else big_box(item, &big_ask.max_w, &big_ask.max_h);
  // (the decode and its copy must leave the heap under 95%: else the screen's size, which always fits)
  if (!heap_room((size_t)big_ask.max_w * big_ask.max_h * 8)) { big_ask.max_w = big_ask.max_w < W ? big_ask.max_w : W; big_ask.max_h = big_ask.max_h < H ? big_ask.max_h : H; }
  big_failed = 0;
  pthread_cond_signal(&cv);
  pthread_mutex_unlock(&mx);
}
static void ask_fine(Fine *f, int item, int w, int h) { big_fine = f; big_fine_w = w; big_fine_h = h; ask_big(item); big_fine_w = 0; }
static void drop_textures(void) {
  vita2d_wait_rendering_done();
  stage_drop(&big_in.s);
  for (int c = 0; c < 2; c++) { if (bigc_tex[c]) release_tex(bigc_tex[c]); bigc_tex[c] = NULL; bigc_item[c] = -1; }
  big_pref_item = -1;
  tray_forget(&lib_tray); // (its sheets stay)
  if (big_tex && !is_view(big_tex)) vita2d_free_texture(big_tex);
  big_tex = NULL;
  big_item = -1;
  if (fade_tex && !is_view(fade_tex)) vita2d_free_texture(fade_tex);
  fade_tex = NULL;
  pthread_mutex_lock(&fmx);
  for (int k = 0; k < npending; k++) vita2d_free_texture(pending_free[k]);
  npending = 0;
  pthread_mutex_unlock(&fmx);
}

// Draws a texture to cover a box (cropped to fill it, like object-fit: cover).
static float cover_src_w, cover_src_h; // (set: the picture's own size in the texture, a video frame's in its wider buffer)
// Where on the screen and from which part of the picture: the box on whole pixels, and a picture made for
// it (tray.c: a few pixels bigger than its card) pixel for pixel, those few cut off, not squeezed in. (One
// that's growing or shrinking goes over to that smoothly.)
typedef struct { float x, y, w, h, sx, sy, s; } Cover; // (from (sx, sy) on, drawn s times its size)
static Cover cover_fit(const vita2d_texture *t, float x, float y, float w, float h) {
  float tw = cover_src_w > 0 ? cover_src_w : vita2d_texture_get_width(t), th = cover_src_h > 0 ? cover_src_h : vita2d_texture_get_height(t);
  float x1 = floorf(x + w + 0.5f), y1 = floorf(y + h + 0.5f);
  x = floorf(x + 0.5f); y = floorf(y + 0.5f);
  w = fmaxf(1, x1 - x); h = fmaxf(1, y1 - y);
  float s = fmaxf(w / tw, h / th);
  if (!(cover_src_w > 0) && s > 0.7f && s < 1) s = s >= 0.88f ? 1 : 0.7f + (s - 0.7f) * (0.3f / 0.18f);
  float ex = tw - w / s, ey = th - h / s, sx = ex / 2, sy = ey > 12 ? ey * 0.3f : ey / 2; // (faces tend to be near the top)
  if (s == 1) { sx = floorf(sx); sy = floorf(sy); }
  return (Cover){x, y, w, h, sx, sy, s};
}
static void draw_cover(vita2d_texture *t, float x, float y, float w, float h, unsigned tint) {
  DRAW_GUARD(x, y, w, h);
  Cover c = cover_fit(t, x, y, w, h);
  vita2d_draw_texture_tint_part_scale(t, c.x, c.y, c.sx, c.sy, c.w / c.s, c.h / c.s, c.s, c.s, tint);
}

// The curve of a round corner, r whole pixels, cut into the pixels it covers: for each row from the top,
// where the full ones begin, and the ones the curve only passes through, as runs of a quarter, a half and
// three quarters. (Kept: the same few corners are drawn all the time.)
#define CORNER_R 40
typedef struct { signed char row, from, to; } CornerRun;
typedef struct { int r; float e; unsigned char full[CORNER_R]; CornerRun run[3][CORNER_R * 2]; int n[3]; } Corner;
static const Corner *corner_of(int r, float e) {
  static Corner kept[12];
  static int next;
  if (r > CORNER_R) r = CORNER_R;
  for (int k = 0; k < 12; k++) if (kept[k].r == r && kept[k].e == e) return &kept[k];
  Corner *c = &kept[next];
  next = (next + 1) % 12;
  memset(c, 0, sizeof *c);
  c->r = r; c->e = e;
  float p[CORNER_R * 8]; // (how far along the curve's sum each eighth of a pixel is)
  for (int k = 0; k < r * 8; k++) { float d = 1 - (k + 0.5f) / (r * 8); p[k] = e == 2 ? d * d : powf(d, e); }
  for (int y = 0; y < r; y++) {
    int last = -1;
    c->full[y] = (unsigned char)r;
    for (int x = 0; x < r; x++) {
      int in = 0; // (of 64 points in the pixel, how many are inside the curve)
      for (int k = 0; k < 64; k++) in += p[x * 8 + k % 8] + p[y * 8 + k / 8] <= 1;
      if (in >= 56) { c->full[y] = (unsigned char)x; break; }
      int lv = (in + 8) / 16 - 1; // (0 a quarter, 1 a half, 2 three quarters)
      if (lv > 2) lv = 2;
      if (lv >= 0 && last == lv) c->run[lv][c->n[lv] - 1].to = (signed char)(x + 1);
      else if (lv >= 0 && c->n[lv] < CORNER_R * 2) c->run[lv][c->n[lv]++] = (CornerRun){(signed char)y, (signed char)x, (signed char)(x + 1)};
      last = lv;
    }
  }
  return c;
}

// draw_cover with rounded (squircle) corners, their edge smooth: the picture as one mesh, each row of the
// corners cut in by the curve, then the pixels the curve passes through, part see-through. Nothing behind
// it needs painting over (a picture over a picture).
static float round_exp = 3.5f; // (the corners' curve: 3.5 a squircle; 2 a circle, as the focus ring's)
static void draw_cover_round(vita2d_texture *t, float x, float y, float w, float h, float r, unsigned tint) {
  DRAW_GUARD(x, y, w, h);
  Cover c = cover_fit(t, x, y, w, h);
  r = floorf(fminf(r * 1.25f, fminf(c.w, c.h) / 2) + 0.01f);
  if (r < 2) { draw_cover(t, x, y, w, h, tint); return; }
  const Corner *q = corner_of((int)r, round_exp);
  const float iu = 1.0f / vita2d_texture_get_width(t), iv = 1.0f / vita2d_texture_get_height(t), k = 1 / c.s;
  #define CV_AT(px, py) (vita2d_texture_vertex){c.x + (px), c.y + (py), 0.5f, (c.sx + (px) * k) * iu, (c.sy + (py) * k) * iv}
  vita2d_texture_vertex *m = vita2d_pool_memalign((unsigned)(q->r * 2 + 1) * 4 * sizeof *m, 16);
  if (!m) return;
  int n = 0;
  for (int j = 0; j < q->r * 2 + 1; j++) { // (the rows down the top corners, the middle, those of the bottom ones; rows alike as one)
    int up = j < q->r, mid = j == q->r;
    float in_ = mid ? 0 : q->full[up ? j : q->r * 2 - j], y0 = up ? j : mid ? q->r : c.h - (q->r * 2 + 1 - j), y1 = mid ? c.h - q->r : y0 + 1;
    if (y1 <= y0) continue;
    if (n && m[n - 2].x == c.x + in_) { m[n - 2] = CV_AT(in_, y1); m[n - 1] = CV_AT(c.w - in_, y1); continue; }
    m[n++] = CV_AT(in_, y0); m[n++] = CV_AT(c.w - in_, y0);
    m[n++] = CV_AT(in_, y1); m[n++] = CV_AT(c.w - in_, y1);
  }
  vita2d_draw_array_textured(t, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, m, (size_t)n, tint);
  for (int lv = 0; lv < 3; lv++) {
    if (!q->n[lv]) continue;
    vita2d_texture_vertex *p = vita2d_pool_memalign((unsigned)q->n[lv] * 24 * sizeof *p, 16);
    if (!p) return;
    int at = 0;
    for (int j = 0; j < q->n[lv]; j++) for (int side = 0; side < 4; side++) {
      const CornerRun *u = &q->run[lv][j];
      float y0 = side & 2 ? c.h - 1 - u->row : u->row, x0 = side & 1 ? c.w - u->to : u->from, x1 = side & 1 ? c.w - u->from : u->to;
      p[at] = CV_AT(x0, y0); p[at + 1] = p[at + 3] = CV_AT(x1, y0); p[at + 2] = p[at + 4] = CV_AT(x0, y0 + 1); p[at + 5] = CV_AT(x1, y0 + 1);
      at += 6;
    }
    vita2d_draw_array_textured(t, SCE_GXM_PRIMITIVE_TRIANGLES, p, (size_t)at, with_alpha(tint, (int)((tint >> 24) * (lv + 1) / 4)));
  }
  #undef CV_AT
}
