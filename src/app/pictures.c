// Pictures decoded on a worker thread, and each picture's colour.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- pictures, decoded on a worker thread ----------
// The worker takes what the screen wants most (the big picture first, then the cards in view, then
// the ones about to scroll in) and hands back pixels; this thread turns them into textures.
// Thumbnails are cached small as WebP in ux0:data/LWDV00001/cache (encrypted for an Untraceable
// vault, with its key), so a card costs a few milliseconds after the first time.
typedef struct { int item; vita2d_texture *tex; unsigned used, at; } Slot; // (at: when its picture came, for its fade-in)
static unsigned lib_fill_at, lib_sel_at, lib_pop_at, pick_anim_at; static int lib_pop_item = -1, pick_anim_item = -1; // (pick_anim: the card just chosen or let go, its squeeze and its check popping)
static void pick_anim(int i) { pick_anim_item = i; pick_anim_at = frame_no; }
// // (the grid's animations: filling, the chosen one, one just saved)
static Slot slots[SLOTS];
static signed char *tstate; // per item: 0 nothing, 1 asked, 2 in a slot, 3 failed
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
// The vault and the thumbnail thread: the thread holds vmx while it reads an item; whatever changes
// the loaded vault (opening, closing, a save from the Browser) holds it too. vgen counts the vaults
// opened: work for one that's gone is dropped, never used.
static pthread_mutex_t vmx = PTHREAD_MUTEX_INITIALIZER;
static volatile int vgen = 1;

static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int want[64], nwant;
static struct { int item, gen, max_w, max_h; } big_ask = {-1, 0, 0, 0};
typedef struct { int item, big, gen, vgen; LvPixels px; } Done;
static Done done[16];
static int ndone;
static volatile int worker_run = 1;
static char cache_dir[600];

static unsigned long fnv(const char *s) {
  unsigned long h = 2166136261u;
  while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
  return h;
}
// ---------- each picture's colour ----------
// Its thumbnail's average colour, kept by its id once it's been seen: a card still loading is that
// colour, not grey, so a grid coming in already looks like itself. Kept in the vault's cache folder
// (tints.txt) between sessions, read when the vault opens and written when it closes; not for a vault
// with a password (nothing about its pictures left on the card in the clear).
static uint32_t *tint_k, *tint_v; // (an open table: id hash (never 0) -> 0xRRGGBB)
static unsigned tint_cap, tint_n;
static int tint_dirty;
static uint32_t tint_hash(const char *id) { uint32_t h = (uint32_t)fnv(id); return h ? h : 1; }
static int tint_get(const char *id, unsigned *rgb) {
  if (!tint_cap || !id || !id[0]) return 0;
  uint32_t h = tint_hash(id);
  for (unsigned k = h & (tint_cap - 1);; k = (k + 1) & (tint_cap - 1)) {
    if (!tint_k[k]) return 0;
    if (tint_k[k] == h) { *rgb = tint_v[k]; return 1; }
  }
}
static void tint_put_h(uint32_t h, uint32_t rgb) {
  if ((tint_n + 1) * 2 > tint_cap) { // (half full at most: grown, twice the size)
    unsigned nc = tint_cap ? tint_cap * 2 : 1024;
    if (nc > (1u << 18)) return; // (a quarter of a million: enough)
    uint32_t *nk = calloc(nc, 4), *nv = malloc(nc * 4);
    if (!nk || !nv) { free(nk); free(nv); return; }
    for (unsigned k = 0; k < tint_cap; k++) if (tint_k[k]) {
      unsigned j = tint_k[k] & (nc - 1);
      while (nk[j]) j = (j + 1) & (nc - 1);
      nk[j] = tint_k[k]; nv[j] = tint_v[k];
    }
    free(tint_k); free(tint_v);
    tint_k = nk; tint_v = nv; tint_cap = nc;
  }
  unsigned k = h & (tint_cap - 1);
  while (tint_k[k] && tint_k[k] != h) k = (k + 1) & (tint_cap - 1);
  if (tint_k[k] == h && tint_v[k] == rgb) return;
  if (!tint_k[k]) tint_n++;
  tint_k[k] = h; tint_v[k] = rgb;
  tint_dirty = 1;
}
// (from a thumbnail just come: 64 of its pixels, evenly spread)
static void tint_learn(const char *id, const LvPixels *px) {
  if (!id || !id[0] || !px->rgba || px->w < 1 || px->h < 1) return;
  unsigned r = 0, g = 0, b = 0;
  for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
    const uint8_t *p = px->rgba + ((size_t)((y * 2 + 1) * px->h / 16) * px->w + (x * 2 + 1) * px->w / 16) * 4;
    r += p[0]; g += p[1]; b += p[2];
  }
  tint_put_h(tint_hash(id), (r >> 6) << 16 | (g >> 6) << 8 | (b >> 6));
}
static void tint_free(void) { free(tint_k); free(tint_v); tint_k = tint_v = NULL; tint_cap = tint_n = 0; tint_dirty = 0; }
static void tint_load(const char *dir) {
  tint_free();
  char p[700];
  snprintf(p, sizeof p, "%s/tints.txt", dir);
  FILE *f = fopen(p, "r");
  if (!f) return;
  char line[40];
  while (fgets(line, sizeof line, f)) {
    char *e = NULL;
    unsigned long h = strtoul(line, &e, 16), c = e && *e == ' ' ? strtoul(e + 1, NULL, 16) : 0;
    if (h && e && *e == ' ') tint_put_h((uint32_t)h, (uint32_t)(c & 0xFFFFFF));
  }
  fclose(f);
  tint_dirty = 0;
}
static void tint_save(const char *dir, int keyed) {
  if (!tint_dirty || keyed || !dir[0]) return;
  tint_dirty = 0;
  MemF m = {0};
  for (unsigned k = 0; k < tint_cap; k++) if (tint_k[k]) mf_printf(&m, "%08x %06x\n", (unsigned)tint_k[k], (unsigned)tint_v[k]);
  char p[700];
  snprintf(p, sizeof p, "%s/tints.txt", dir);
  file_save(p, &m);
}

// The size to decode a thumbnail at: whole, inside a cell (the grid keeps each picture's shape).
static void cover_size(const uint8_t *b, size_t n, int *mw, int *mh) {
  (void)b; (void)n;
  *mw = CELL_W;
  *mh = CELL_H;
}

static int cache_broken, cache_proven; // (the encoder found wrong, or found right three times)
// The average difference of a sample of pixels, small enough for a lossy copy of the same picture.
static int pixels_close(const LvPixels *a, const LvPixels *b) {
  long long diff = 0, n = 0;
  size_t total = (size_t)a->w * a->h;
  for (size_t k = 0; k < total; k += 7, n++)
    for (int c = 0; c < 3; c++) diff += abs(a->rgba[k * 4 + c] - b->rgba[k * 4 + c]);
  return n && diff / (n * 3) < 24;
}

// A picture decoded to exactly w x h: made just big enough to cover it, then cropped (a little above
// the middle, where faces tend to be). A picture smaller than that stays its own size, cropped to the
// shape: the GPU stretches it, nothing is made up.
static int decode_exact(const uint8_t *b, size_t n, int w, int h, LvPixels *out) {
  int iw = 0, ih = 0;
  if (!lv_image_size(b, n, &iw, &ih) || iw <= 0 || ih <= 0) return -1;
  float s = fmaxf(w / (float)iw, h / (float)ih);
  int dw = s < 1 ? (int)ceilf(iw * s) : iw, dh = s < 1 ? (int)ceilf(ih * s) : ih;
  LvPixels px;
  if (lv_decode(b, n, dw, dh, &px) != 0) return -1;
  // the crop: the card's shape, at most the card's size
  float sh = fminf(px.w / (float)w, px.h / (float)h);
  int cw = (int)(w * sh), ch = (int)(h * sh);
  if (cw > px.w) cw = px.w;
  if (ch > px.h) ch = px.h;
  if (cw < 1 || ch < 1) { free(px.rgba); return -1; }
  int ox = (px.w - cw) / 2, oy = (int)((px.h - ch) * 0.3f);
  uint8_t *o = malloc((size_t)cw * ch * 4);
  if (!o) { free(px.rgba); return -1; }
  for (int y = 0; y < ch; y++) memcpy(o + (size_t)y * cw * 4, px.rgba + ((size_t)(y + oy) * px.w + ox) * 4, (size_t)cw * 4);
  free(px.rgba);
  out->rgba = o;
  out->w = cw;
  out->h = ch;
  return 0;
}

// The size each item's card wants its thumbnail at (0: a cell's), set as the screen asks for it
static unsigned short *tsize_w, *tsize_h;
// (what a picture's decoding needs, copied holding the vault, so the slow part, reading the card and
//  decoding, runs without it: the drawing thread, which takes it to add a saved picture, never waits)
typedef struct { char cp[800]; char *path; int moving, has_key; uint8_t key[32]; } ThumbSnap;
static int thumb_snap(int i, ThumbSnap *t, int want_w, int want_h) { // (vmx held)
  LvItem *it = &vault.items[i];
  int cw = want_w > 0 ? want_w : CELL_W, ch = want_h > 0 ? want_h : CELL_H;
  snprintf(t->cp, sizeof t->cp, "%s/%08lx%08lx-%dx%d.jpg", cache_dir, fnv(it->thumb), fnv(it->id), cw, ch);
  t->moving = is_video(it) || is_gif(it);
  t->path = it->path ? strdup(it->path) : NULL;
  const uint8_t *k = lv_key(&vault);
  t->has_key = k != NULL;
  if (k) memcpy(t->key, k, 32);
  return 0;
}
// (vmx not held; the thumbnail itself read taking it a moment)
static int thumb_pixels(int i, int my_vgen, const ThumbSnap *t, LvPixels *px, int want_w, int want_h) {
  const uint8_t *key = t->has_key ? t->key : NULL;
  const char *cp = t->cp;
  // (exactly the card's pixels: the card's size, the picture covering it and cropped; cached at it)
  int cw = want_w > 0 ? want_w : CELL_W, ch = want_h > 0 ? want_h : CELL_H;
  size_t n = 0;
  uint8_t *b = lv_read_all(cp, key, &n);
  if (b) {
    int r = lv_decode(b, n, cw, ch, px);
    free(b);
    if (r == 0) return 0;
  }
  b = NULL;
  pthread_mutex_lock(&vmx);
  if (my_vgen == vgen && loaded_vault && i < vault.n) b = lv_thumb_bytes(&vault, &vault.items[i], &n);
  pthread_mutex_unlock(&vmx);
  if (!b && t->path && !t->moving) b = lv_read_all(t->path, key, &n); // (no thumbnail: the picture itself)
  if (!b) return -1;
  int sw = 0, shh = 0, small = lv_image_size(b, n, &sw, &shh) && sw <= cw * 3 / 2 && shh <= ch * 3 / 2;
  int r = decode_exact(b, n, cw, ch, px);
  free(b);
  if (r != 0) return -1;
  if (small) return 0; // (already card-sized, like the Browser's saves: nothing to gain from a copy)
  // Kept small for next time, once the copy is known to come back right: it is decoded again and
  // compared, and if the encoder ever gets it wrong (Vita3K's does) nothing more is cached.
  if (!cache_broken) {
    size_t en = 0;
    uint8_t *enc = lv_encode_jpeg(px, 85, &en);
    if (enc && cache_proven >= 3) lv_write_all(cp, key, enc, en); // (the encoder's been right: no decoding again to check)
    else {
      LvPixels back;
      if (enc && lv_decode(enc, en, px->w, px->h, &back) == 0) {
        int ok = back.w == px->w && back.h == px->h && pixels_close(px, &back);
        free(back.rgba);
        if (ok) { lv_write_all(cp, key, enc, en); cache_proven++; }
        else cache_broken = 1;
      }
    }
    free(enc);
  }
  return 0;
}

static void *worker(void *arg) {
  pin_to_core(1); // (off the drawing thread's core)
  while (worker_run) {
    pthread_mutex_lock(&mx);
    // (asleep with nothing to do, or while its finished ones haven't been taken: the drawing thread
    //  wakes it when it takes some, rather than it looking every few milliseconds)
    while (worker_run && big_ask.item < 0 && (nwant == 0 || ndone >= (int)(sizeof done / sizeof *done))) pthread_cond_wait(&cv, &mx);
    if (!worker_run) { pthread_mutex_unlock(&mx); break; }
    int item = -1, big = 0, gen = 0, mw = 0, mh = 0;
    if (big_ask.item >= 0) {
      item = big_ask.item; gen = big_ask.gen; mw = big_ask.max_w; mh = big_ask.max_h; big = 1;
      big_ask.item = -1;
    } else {
      item = want[0];
      memmove(want, want + 1, --nwant * sizeof *want);
      if (tsize_w && item >= 0 && item < vault.n) { mw = tsize_w[item]; mh = tsize_h[item]; }
    }
    int full = ndone >= (int)(sizeof done / sizeof *done);
    int my_vgen = vgen;
    pthread_mutex_unlock(&mx);
    if (full) { sceKernelDelayThread(4000); pthread_mutex_lock(&mx); if (!big && my_vgen == vgen && item < vault.n) tstate[item] = 0; pthread_mutex_unlock(&mx); continue; }
    LvPixels px = {0};
    int r = -1;
    ThumbSnap ts;
    pthread_mutex_lock(&vmx);
    if (my_vgen != vgen || !loaded_vault || item < 0 || item >= vault.n) { pthread_mutex_unlock(&vmx); continue; } // (that vault is gone)
    thumb_snap(item, &ts, mw, mh);
    pthread_mutex_unlock(&vmx);
    if (big) {
      // (a video's or a GIF's own file isn't a picture to decode: reading it whole, maybe hundreds of
      //  megabytes, only to fail was slow and could run the memory out; its thumbnail is the picture)
      size_t n = 0;
      const uint8_t *key = ts.has_key ? ts.key : NULL;
      uint8_t *b = ts.path && !ts.moving ? lv_read_all(ts.path, key, &n) : NULL;
      if (b) { r = lv_decode(b, n, mw, mh, &px); free(b); }
      if (r != 0) {
        b = NULL;
        pthread_mutex_lock(&vmx);
        if (my_vgen == vgen && loaded_vault && item < vault.n) b = lv_thumb_bytes(&vault, &vault.items[item], &n);
        pthread_mutex_unlock(&vmx);
        if (b) { r = lv_decode(b, n, mw, mh, &px); free(b); }
      }
    } else {
      r = thumb_pixels(item, my_vgen, &ts, &px, mw, mh);
    }
    free(ts.path);
    memset(ts.key, 0, sizeof ts.key);
    pthread_mutex_lock(&mx);
    if (my_vgen != vgen) { free(px.rgba); }
    else if (r == 0) done[ndone++] = (Done){item, big, gen, my_vgen, px};
    else if (!big) tstate[item] = 3;
    else done[ndone++] = (Done){item, big, gen, my_vgen, {NULL, 0, 0}};
    pthread_mutex_unlock(&mx);
  }
  return NULL;
}

// Textures are freed at the start of the next frame, once the GPU is done with the last one: never
// while a frame is being put together (it may already use them). The list grows as it must.
static vita2d_texture **pending_free;
static unsigned *pending_at; // (the frame each was let go in)
static int npending, cappending;
static pthread_mutex_t fmx = PTHREAD_MUTEX_INITIALIZER; // (a video closing on its own thread frees too)
static unsigned free_backdate; // (a part off screen for 3 frames or more: its textures can go at once)
static void free_later(vita2d_texture *t) {
  if (!t) return;
  pthread_mutex_lock(&fmx);
  if (npending == cappending) {
    int cap = cappending ? cappending * 2 : 64;
    vita2d_texture **p = realloc(pending_free, cap * sizeof *p);
    if (p) pending_free = p;
    unsigned *pa = p ? realloc(pending_at, cap * sizeof *pa) : NULL;
    if (pa) pending_at = pa;
    if (!p || !pa) { pthread_mutex_unlock(&fmx); return; } // (a leak, not a crash)
    cappending = cap;
  }
  pending_at[npending] = frame_no - free_backdate;
  pending_free[npending++] = t;
  pthread_mutex_unlock(&fmx);
}
// textures let go three frames ago or more: the GPU is done with them (vita2d has two frames in
// flight at most), so they're freed without waiting for it
static void free_due(void) {
  pthread_mutex_lock(&fmx);
  int kept = 0;
  for (int k = 0; k < npending; k++) {
    if (frame_no - pending_at[k] >= 3) vita2d_free_texture(pending_free[k]);
    else { pending_free[kept] = pending_free[k]; pending_at[kept++] = pending_at[k]; }
  }
  npending = kept;
  pthread_mutex_unlock(&fmx);
}
static vita2d_texture *upload(const LvPixels *px) {
  vita2d_texture *t = tex_new(px->w, px->h);
  if (!t) return NULL;
  uint8_t *d = vita2d_texture_get_datap(t);
  unsigned stride = vita2d_texture_get_stride(t);
  for (int y = 0; y < px->h; y++) memcpy(d + (size_t)y * stride, px->rgba + (size_t)y * px->w * 4, (size_t)px->w * 4);
  vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  return t;
}

// The cards' thumbnails live in a few big atlas textures, 30 card-sized cells each, made once: no
// texture is made or freed while scrolling (the GPU's memory doesn't fragment over a long session).
// Each cell is a texture of its own as far as drawing goes: a view onto its part of the atlas
// (sceGxmTextureInitLinearStrided).
#define ACOLS 3
#define AROWS 6
#define CELLS_PER_ATLAS (ACOLS * AROWS)
#define ATLASES 8 // (cells 0-71 the Library's, 72-143 the Browser's: WSLOTS, web.c, is 72)
static vita2d_texture *atlas[ATLASES];
static vita2d_texture cells[ATLASES * CELLS_PER_ATLAS];
// (each atlas made the first time a cell of it is used: the Browser's four, 16 MB of video memory,
//  only once the Browser shows something)
static void atlas_make(int a) {
  if (a < 0 || a >= ATLASES || atlas[a]) return;
  {
    atlas[a] = tex_new(1024, 1024);
    if (!atlas[a]) return;
    uint8_t *d = vita2d_texture_get_datap(atlas[a]);
    unsigned stride = vita2d_texture_get_stride(atlas[a]);
    for (int k = 0; k < CELLS_PER_ATLAS; k++) {
      int x = (k % ACOLS) * (CELL_W + 2), y = (k / ACOLS) * (CELL_H + 2);
      vita2d_texture *c = &cells[a * CELLS_PER_ATLAS + k];
      memset(c, 0, sizeof *c);
      sceGxmTextureInitLinearStrided(&c->gxm_tex, d + (size_t)y * stride + (size_t)x * 4, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, CELL_W, CELL_H, stride);
      sceGxmTextureSetMinFilter(&c->gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
      sceGxmTextureSetMagFilter(&c->gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
    }
  }
}
