// Texture pools: covers and cards in shared atlases, the screen buffers.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- pools: covers and cards in shared atlases, not a texture each ----------
// The comics' covers, the video browser's cards and Favourites' covers: each was a texture of its own,
// made and freed as they scrolled (a 256 KiB granule of video memory each, and the memory manager
// asked every time). A pool cuts 1024 x 1024 atlases into cells of one size; a picture goes into a free
// cell (shrunk to fit, if it's bigger), and its "texture" is a view onto that cell. A cell let go is
// used again only three frames on (the GPU may still be drawing the old picture).
#define POOL_ATL 8
#define MG_POOL_W 148 // (the comics' covers: MG_CW x MG_CH, manga_ui.c)
#define MG_POOL_H 210
#define VB_POOL_W 190 // (the video browser's cards: VB_CW x VB_CH, vbrowse.c)
#define VB_POOL_H 107
#define FAV_POOL_W 216 // (Favourites: a video's card or a comic's cover, whichever's bigger each way)
#define FAV_POOL_H 210
#define POOL_CELLS 256
typedef struct {
  int cw, ch, cols, per;                 // (a cell's size; cells across and in each atlas)
  vita2d_texture *at[POOL_ATL];
  vita2d_texture cell[POOL_CELLS];
  unsigned char used[POOL_CELLS];
  unsigned freed_at[POOL_CELLS];
} Pool;
static Pool pool_covers = {MG_POOL_W, MG_POOL_H}, pool_cards = {VB_POOL_W, VB_POOL_H}, pool_favs = {FAV_POOL_W, FAV_POOL_H};
static int pool_owns(const Pool *p, const vita2d_texture *t) { return t >= p->cell && t < p->cell + POOL_CELLS; }
static vita2d_texture *pool_put(Pool *p, const LvPixels *px) {
  if (!px->rgba || px->w <= 0 || px->h <= 0) return NULL;
  if (!p->per) { p->cols = 1024 / (p->cw + 2); p->per = p->cols * (1024 / (p->ch + 2)); }
  int n = p->per * POOL_ATL < POOL_CELLS ? p->per * POOL_ATL : POOL_CELLS, k = -1;
  for (int i = 0; i < n && k < 0; i++) if (!p->used[i] && frame_no - p->freed_at[i] >= 3) k = i;
  if (k < 0) return upload(px); // (full: a texture of its own, as before)
  int a = k / p->per, c = k % p->per;
  if (!p->at[a] && !(p->at[a] = tex_new(1024, 1024))) return upload(px);
  unsigned stride = vita2d_texture_get_stride(p->at[a]);
  uint8_t *d = (uint8_t *)vita2d_texture_get_datap(p->at[a]) + (size_t)((c / p->cols) * (p->ch + 2)) * stride + (size_t)((c % p->cols) * (p->cw + 2)) * 4;
  float s = fminf(1.0f, fminf((float)p->cw / px->w, (float)p->ch / px->h));
  int w = (int)(px->w * s), h = (int)(px->h * s);
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  for (int y = 0; y < h; y++) {
    int yy = s == 1.0f ? y : (int)((y + 0.5f) / s);
    if (yy >= px->h) yy = px->h - 1;
    const uint32_t *srow = (const uint32_t *)(px->rgba + (size_t)yy * px->w * 4);
    uint32_t *drow = (uint32_t *)(d + (size_t)y * stride);
    if (s == 1.0f) { memcpy(drow, srow, (size_t)w * 4); continue; }
    for (int x = 0; x < w; x++) { int xx = (int)((x + 0.5f) / s); drow[x] = srow[xx < px->w ? xx : px->w - 1]; }
  }
  vita2d_texture *t = &p->cell[k];
  memset(t, 0, sizeof *t);
  sceGxmTextureInitLinearStrided(&t->gxm_tex, d, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, w, h, stride);
  sceGxmTextureSetMinFilter(&t->gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetMagFilter(&t->gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
  p->used[k] = 1;
  return t;
}
static int pool_free(Pool *p, vita2d_texture *t) {
  if (!pool_owns(p, t)) return 0;
  int k = (int)(t - p->cell);
  p->used[k] = 0; p->freed_at[k] = frame_no;
  return 1;
}
static int pool_free_any(vita2d_texture *t) { return pool_free(&pool_covers, t) || pool_free(&pool_cards, t) || pool_free(&pool_favs, t); }
// (a part let go: its pool's atlases too; its owner has forgotten its cells)
static void pool_release(Pool *p) {
  for (int a = 0; a < POOL_ATL; a++) if (p->at[a]) { free_later(p->at[a]); p->at[a] = NULL; }
  memset(p->used, 0, sizeof p->used);
}
static void atlas_init(void) { atlas_make(0); } // (the first of the Library's at the start; the rest as needed)
// A thumbnail into its cell, whole: it was decoded to fit CELL_W x CELL_H, so it's copied as it is
// (scaled down only if it somehow isn't), and the cell's view takes its size.
static vita2d_texture *put_cell(int cell, const LvPixels *px) {
  if (cell < 0 || cell >= ATLASES * CELLS_PER_ATLAS) return NULL; // (never past the atlases: it used to be)
  atlas_make(cell / CELLS_PER_ATLAS);
  vita2d_texture *at = atlas[cell / CELLS_PER_ATLAS];
  if (!at || !px->rgba || px->w <= 0 || px->h <= 0) return NULL;
  int k = cell % CELLS_PER_ATLAS;
  unsigned stride = vita2d_texture_get_stride(at);
  uint8_t *d = (uint8_t *)vita2d_texture_get_datap(at) + (size_t)((k / ACOLS) * (CELL_H + 2)) * stride + (size_t)((k % ACOLS) * (CELL_W + 2)) * 4;
  float s = fminf(1.0f, fminf((float)CELL_W / px->w, (float)CELL_H / px->h));
  int w = (int)(px->w * s), h = (int)(px->h * s);
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  for (int y = 0; y < h; y++) {
    int yy = s == 1.0f ? y : (int)((y + 0.5f) / s);
    if (yy >= px->h) yy = px->h - 1;
    const uint32_t *srow = (const uint32_t *)(px->rgba + (size_t)yy * px->w * 4);
    uint32_t *drow = (uint32_t *)(d + (size_t)y * stride);
    if (s == 1.0f) { for (int x = 0; x < w; x++) drow[x] = srow[x] | 0xFF000000u; continue; }
    for (int x = 0; x < w; x++) {
      int xx = (int)((x + 0.5f) / s);
      drow[x] = srow[xx < px->w ? xx : px->w - 1] | 0xFF000000u;
    }
  }
  vita2d_texture *c = &cells[cell];
  sceGxmTextureInitLinearStrided(&c->gxm_tex, d, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, w, h, stride);
  sceGxmTextureSetMinFilter(&c->gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetMagFilter(&c->gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
  return c;
}
// (a cell's picture as a small texture of its own: kept when the cell goes to another, the
//  downloads pane's thumbnails surviving a new search)
static vita2d_texture *cell_copy(vita2d_texture *c, int maxs) {
  if (!c || c < cells || c >= cells + ATLASES * CELLS_PER_ATLAS) return NULL;
  int cell = (int)(c - cells);
  vita2d_texture *at = atlas[cell / CELLS_PER_ATLAS];
  if (!at) return NULL;
  unsigned sstride = vita2d_texture_get_stride(at);
  int w = (int)vita2d_texture_get_width(c), h = (int)vita2d_texture_get_height(c);
  if (w <= 0 || h <= 0) return NULL;
  float s = fminf(1.0f, (float)maxs / (w > h ? w : h));
  int nw = (int)(w * s), nh = (int)(h * s);
  if (nw < 1) nw = 1;
  if (nh < 1) nh = 1;
  vita2d_texture *t = tex_new(nw, nh);
  if (!t) return NULL;
  const uint8_t *src = vita2d_texture_get_datap(c);
  uint8_t *dst = vita2d_texture_get_datap(t);
  unsigned dstride = vita2d_texture_get_stride(t);
  for (int y = 0; y < nh; y++) {
    const uint32_t *sr = (const uint32_t *)(src + (size_t)(int)((y + 0.5f) / s < h ? (y + 0.5f) / s : h - 1) * sstride);
    uint32_t *dr = (uint32_t *)(dst + (size_t)y * dstride);
    for (int x = 0; x < nw; x++) { int xx = (int)((x + 0.5f) / s); dr[x] = sr[xx < w ? xx : w - 1]; }
  }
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
// the picture's size onto it (no GPU memory made or freed per picture). Never one the GPU may still draw
// or one still shown; larger ones (zoomed in), and any when all three are busy, get a texture of their own.
static vita2d_texture *scr_buf[6];
static vita2d_texture scr_view[6];
static int scr_next[2];
static unsigned scr_used[6]; // (the frame each was last drawn in)
static void scr_stamp(const vita2d_texture *t) { if (t >= scr_view && t < scr_view + 6) scr_used[t - scr_view] = frame_no; }
static int scr_shown(const vita2d_texture *v);  // (the one shown, fading, or the Browser's)
static int scr_cached(const vita2d_texture *v); // (kept for later: the viewer's either side, the reader's pages)
static void scr_uncache(const vita2d_texture *v);
static int is_view(const vita2d_texture *t) { return t >= scr_view && t < scr_view + 6; }
static int pool_free_any(vita2d_texture *t);
static void release_tex(vita2d_texture *t) { if (t && !is_view(t) && !pool_free_any(t)) free_later(t); }
// set: 0 the Library's full view, 1 the Browser's
static vita2d_texture *screen_upload(int set, const LvPixels *px) {
  if (!px->rgba || px->w <= 0 || px->h <= 0) return NULL;
  if (px->w > W || px->h > H) return upload(px);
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
  if (k < 0) return upload(px);
  scr_next[set] = (k - set * 3 + 1) % 3;
  if (scr_buf[k]) scr_uncache(&scr_view[k]);
  if (!scr_buf[k]) {
    scr_buf[k] = tex_new(W, H);
    if (!scr_buf[k]) return upload(px);
  }
  unsigned stride = vita2d_texture_get_stride(scr_buf[k]);
  uint8_t *d = vita2d_texture_get_datap(scr_buf[k]);
  for (int y = 0; y < px->h; y++) memcpy(d + (size_t)y * stride, px->rgba + (size_t)y * px->w * 4, (size_t)px->w * 4);
  vita2d_texture *v = &scr_view[k];
  *v = *scr_buf[k];
  sceGxmTextureInitLinearStrided(&v->gxm_tex, d, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, px->w, px->h, stride);
  sceGxmTextureSetMinFilter(&v->gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetMagFilter(&v->gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
  return v;
}
static int big_item = -1, big_gen, big_failed;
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

static short *slot_of; // per item: its slot, or -1 (no search through the slots for every card)
static vita2d_texture *thumb_of(int i) {
  int k = slot_of[i];
  if (tstate[i] == 2 && k >= 0 && slots[k].item == i && slots[k].tex) { slots[k].used = frame_no; return slots[k].tex; }
  return NULL;
}
static void take_results(void) {
  if (!ndone) return; // (nothing decoded since: no lock taken)
  pthread_mutex_lock(&mx);
  // (at most six a frame, two while the grid is flung fast: the rest the next, so a flood of them
  //  never holds a frame up; and none more once this frame has spent 3 ms on them)
  int cap = fabsf(scroll_v) > 30 ? 2 : 6;
  int n = ndone < cap ? ndone : cap;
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
      if (d->item == big_pref_item && d->gen == big_pref_gen) { // (the next one, fetched ahead: kept, not shown)
        big_pref_item = -1;
        if (d->px.rgba) bigc_put(d->item, screen_upload(0, &d->px)); else big_pref_bad = d->item;
      } else if (d->gen == big_gen) {
        if (xfade_wanted && big_tex && big_item != d->item) { release_tex(fade_tex); fade_tex = big_tex; fade_at = frame_no; }
        else if (big_tex && big_item >= 0 && big_item != d->item) bigc_put(big_item, big_tex); // (the one before: kept)
        else release_tex(big_tex);
        big_tex = d->px.rgba ? screen_upload(0, &d->px) : NULL;
        big_item = d->item;
        LOG("big %d: %dx%d tex=%p\n", d->item, d->px.w, d->px.h, (void *)big_tex);
        big_failed = !big_tex;
      }
    } else {
      // the slot used longest ago
      int best = 0;
      for (int s = 1; s < SLOTS; s++) if (slots[s].used < slots[best].used) best = s;
      if (slots[best].tex && slots[best].item >= 0 && slots[best].item < vault.n) { tstate[slots[best].item] = 0; slot_of[slots[best].item] = -1; }
      slots[best].tex = put_cell(best, &d->px);
      if (slots[best].tex && d->item < vault.n) tint_learn(vault.items[d->item].id, &d->px);
      slots[best].item = d->item;
      slot_of[d->item] = (short)best;
      slots[best].used = frame_no;
      slots[best].at = frame_no;
      tstate[d->item] = slots[best].tex ? 2 : 3;
    }
    free(d->px.rgba);
  }
}
// The cards the screen wants now; the ones asked for before and no longer wanted go back to "not
// asked" (only those few are looked at, not every item, every frame).
// The size a card is drawn at, for its thumbnail (at most a cell's; the same shape)
static void want_size(int item, float w, float h) {
  if (!tsize_w || item < 0 || item >= vault.n || w < 1 || h < 1) return;
  float s = fminf(1, fminf(CELL_W / w, CELL_H / h));
  tsize_w[item] = (unsigned short)(w * s + 0.5f);
  tsize_h[item] = (unsigned short)(h * s + 0.5f);
}
static void ask_thumbs(const int *items, int n) {
  // (the same list as last frame, the usual case: nothing to do, no lock)
  static int last[64], nlast = -1;
  if (n == nlast && !memcmp(items, last, n * sizeof *items)) {
    int unasked = 0; // (one let go meanwhile, its request dropped: asked again)
    for (int k = 0; k < n && !unasked; k++) unasked = tstate[items[k]] == 0;
    if (!unasked) return;
  }
  nlast = n < 64 ? n : 64;
  memcpy(last, items, nlast * sizeof *items);
  pthread_mutex_lock(&mx);
  for (int k = 0; k < nwant; k++) if (tstate[want[k]] == 1) tstate[want[k]] = 0;
  nwant = 0;
  int fresh = 0;
  for (int k = 0; k < n && nwant < 64; k++) {
    if (tstate[items[k]] == 0) { tstate[items[k]] = 1; want[nwant++] = items[k]; fresh = 1; }
  }
  if (fresh) pthread_cond_signal(&cv); // (the worker woken only when there's something for it)
  pthread_mutex_unlock(&mx);
}
static int big_hi, big_hi_item = -1;
// The slideshow's next slide, known ahead so its picture is decoded before it's due (slideshow.c's session
// order; shuffle's random one picked now and kept; else the next)
static int ss_pre_k = -1, ss_pre_for = -1;
static int slide_next_k(void);
static int is_tall(const LvItem *it) { return it->width > 0 && it->height > it->width * 2.2f && strcmp(it->kind, "video"); }
static void ask_big(int item) {
  // (the one being fetched ahead, wanted now: it's shown as it comes, not asked for again from the start)
  if (!big_hi && !big_prefetching && item >= 0 && big_pref_item == item && big_pref_gen == big_gen) {
    pthread_mutex_lock(&mx); big_pref_item = -1; pthread_mutex_unlock(&mx);
    big_failed = 0;
    return;
  }
  // (kept already: swapped in at once, the one shown kept in its place)
  if (!big_hi && big_pref_item != item) for (int c = 0; c < 2; c++) if (bigc_item[c] == item && bigc_tex[c]) {
    vita2d_texture *t = bigc_tex[c]; bigc_tex[c] = NULL; bigc_item[c] = -1;
    if (xfade_wanted && big_tex && big_item != item) { release_tex(fade_tex); fade_tex = big_tex; fade_at = frame_no; } // (a fading slideshow: it fades out under the new one, as one decoded now does)
    else if (big_tex && big_item >= 0) bigc_put(big_item, big_tex); else release_tex(big_tex);
    big_tex = t; big_item = item; big_failed = 0;
    pthread_mutex_lock(&mx); big_gen++; pthread_mutex_unlock(&mx);
    return;
  }
  pthread_mutex_lock(&mx); // (the loader reads the ask under it: lost with the cache above, it raced)
  if (!big_prefetching) big_pref_item = -1; // (asked for to be shown: not one fetched ahead)
  big_gen++;
  if (big_prefetching) big_pref_gen = big_gen;
  big_ask.item = item;
  big_ask.gen = big_gen;
  big_ask.max_w = big_hi ? 1920 : W; // (the screen's pixels; twice that only once zoomed in)
  big_ask.max_h = big_hi ? 1920 : H;
  // (a tall page, a webtoon's strip: read at the screen's width, scrolling down, so it's decoded to
  //  that width, as tall as a texture can be)
  if (item >= 0 && item < vault.n && is_tall(&vault.items[item])) { big_ask.max_w = W; big_ask.max_h = 4096; }
  // (the decode and its copy must leave the heap under 95%: else the screen's size, which always fits)
  if ((size_t)big_ask.max_w * big_ask.max_h * 8 > 0 && !heap_room((size_t)big_ask.max_w * big_ask.max_h * 8)) { big_ask.max_w = W; big_ask.max_h = H; }
  big_failed = 0;
  pthread_cond_signal(&cv);
  pthread_mutex_unlock(&mx);
}
static void drop_textures(void) {
  vita2d_wait_rendering_done();
  for (int c = 0; c < 2; c++) { if (bigc_tex[c]) release_tex(bigc_tex[c]); bigc_tex[c] = NULL; bigc_item[c] = -1; }
  big_pref_item = -1;
  for (int k = 0; k < SLOTS; k++) { slots[k].tex = NULL; slots[k].item = -1; slots[k].used = 0; } // (the cells stay: the atlases are for good)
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
static void draw_cover(vita2d_texture *t, float x, float y, float w, float h, unsigned tint) {
  DRAW_GUARD(x, y, w, h);
  float tw = cover_src_w > 0 ? cover_src_w : vita2d_texture_get_width(t), th = cover_src_h > 0 ? cover_src_h : vita2d_texture_get_height(t);
  float s = fmaxf(w / tw, h / th);
  float sw = w / s, sh = h / s;
  float sx = (tw - sw) / 2, sy = (th - sh) * 0.3f; // (faces tend to be near the top)
  vita2d_draw_texture_tint_part_scale(t, x, y, sx, sy, sw, sh, s, s, tint);
}

// draw_cover with rounded (squircle) corners: the picture drawn in strips, each row of the corners cut
// in by the curve, so nothing behind it needs painting over (a picture over a picture)
static float round_exp = 3.5f; // (the corners' curve: 3.5 a squircle; 2 a circle, as the focus ring's)
static void draw_cover_round(vita2d_texture *t, float x, float y, float w, float h, float r, unsigned tint) {
  DRAW_GUARD(x, y, w, h);
  x = floorf(x + 0.5f); y = floorf(y + 0.5f); w = floorf(w + 0.5f); h = floorf(h + 0.5f); // (whole pixels: no seams between the rows)
  float tw = cover_src_w > 0 ? cover_src_w : vita2d_texture_get_width(t), th = cover_src_h > 0 ? cover_src_h : vita2d_texture_get_height(t);
  float s = fmaxf(w / tw, h / th);
  float sw = w / s, sh = h / s;
  float sx = (tw - sw) / 2, sy = (th - sh) * 0.3f;
  r *= 1.25f;
  if (r > w / 2) r = w / 2;
  if (r > h / 2) r = h / 2;
  int rows = (int)ceilf(r);
  for (int i = 0; i < rows; i++) {
    float v = fmaxf(0, 1 - (i + 0.5f) / r); // (how far up the corner's curve this row is)
    float in_ = r - r * powf(1 - powf(v, round_exp), 1 / round_exp);
    float cw = w - in_ * 2;
    if (cw <= 0) continue;
    // (the row at the top, then its mirror at the bottom)
    in_ = floorf(in_ + 0.5f); cw = w - in_ * 2;
    vita2d_draw_texture_tint_part_scale(t, x + in_, y + i, sx + in_ / s, sy + i / s, cw / s, 1 / s, s, s, tint);
    vita2d_draw_texture_tint_part_scale(t, x + in_, y + h - i - 1, sx + in_ / s, sy + (h - i - 1) / s, cw / s, 1 / s, s, s, tint);
  }
  if (h - rows * 2 > 0)
    vita2d_draw_texture_tint_part_scale(t, x, y + rows, sx, sy + rows / s, sw, (h - rows * 2) / s, s, s, tint);
}
