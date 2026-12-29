// Pictures decoded on a worker thread, and each picture's colour.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- pictures, decoded on threads of their own ----------
// The workers take what the screen wants most (the big picture first, then the cards in view, then
// the ones about to scroll in, then the screens around it: ahead.c) and hand back pixels; this thread turns
// them into textures. The cards' are kept small, as JPEGs, on the vault's shelf in ux0:data/LWDV00001/shelf
// (core/shelf.h; encrypted for an Untraceable vault, with its key).
static unsigned lib_sel_at, lib_pop_at; static int lib_pop_item = -1; // (when the chosen card was last another; one just saved: its bounce)
static signed char *tstate; // per item: 0 nothing, 1 asked, 2 in the tray (slot_of, pools.c), 3 failed
static uintptr_t *tkey; static int tkeys; // per item: a key of its own that stays its own when others go or come back (library_shrank), and how many
static unsigned char *picked; static int npicked, selecting; // per item: chosen, with others (pick_start: NULL until then); how many; choosing them
// The vault and the thumbnail thread: the thread holds vmx while it reads an item; whatever changes
// the loaded vault (opening, closing, a save from the Browser) holds it too. vgen counts the vaults
// opened: work for one that's gone is dropped, never used.
static pthread_mutex_t vmx = PTHREAD_MUTEX_INITIALIZER;
static volatile int vgen = 1;
static volatile unsigned vault_no; // (which vault it is: one more when another's opened, not when the same one is read again, after a sync or a lock)
static volatile int vault_reads; // (one more each time one's let go of, vmx held: pointers into its strings are for nothing then)
static volatile int index_reads; // (one more each time an index.csv is read, ixmx held: what was written into it before that is in its list)

static Want want[64]; static int nwant;
static struct { int item, gen, max_w, max_h; } big_ask = {-1, 0, 0, 0};
static volatile int worker_run = 1;
// The copies kept on the card, each in many small folders, its oldest going when it's past its share
// (core/card.h, thumb_cache.c): the Library's cards made to size as they were kept before the shelf (only read now), the Browser's pictures
static const LvKeep CARDS = {DATA "/cards", 64, 384ll << 20};
static const LvKeep PREVIEWS = {DATA "/previews", 32, 96ll << 20};
static const LvKeep STRIPS = {DATA "/strips", 8, 48ll << 20}; // (the frames over a video's bar: strips.c. Some 25 KB each)
static const LvKeep READY = {DATA "/ready", 1, 256ll << 20}; // (videos made ready for the Vita: media/ready.h)
static const LvKeep LOOPS = {DATA "/loops7", 8, 384ll << 20}; // (videos that move on their cards: loops.c. The Library's ...
static const LvKeep WLOOPS = {DATA "/loops7w", 8, 128ll << 20}; //  ... and the Browser's, by themselves: an evening there had the Library's let go of, all to be made again)
static char cache_dir[600]; // (the vault's: its pictures' colours)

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

// The heights a card's picture is kept at in the cache: a little over each card size's tallest row, so
// one copy does whichever row it lands in (what's shown is made from it, to the row's own height)
static int kept_h(int h) { return h <= 166 ? 166 : h <= 224 ? 224 : h <= 290 ? 290 : 0; } // (bigger, a peek's: not kept)
// The size of a save's own thumbnail (it goes in the vault): the largest cards', whole, any shape
#define SAVED_TH_W 576
#define SAVED_TH_H 288
// (a GIF too, its first frame: gifplay.c)
static int gif_size(const uint8_t *b, size_t n, int *w, int *h);
static int gif_still(const uint8_t *b, size_t n, int max_w, int max_h, LvPixels *out);
static int pic_size(const uint8_t *b, size_t n, int *w, int *h) { return lv_image_size(b, n, w, h) || gif_size(b, n, w, h); }
static int pic_decode(const uint8_t *b, size_t n, int max_w, int max_h, LvPixels *px) {
  int w, h;
  return gif_size(b, n, &w, &h) ? gif_still(b, n, max_w, max_h, px) : lv_decode(b, n, max_w, max_h, px);
}
// A save's thumbnail made from its picture's file: a small JPEG (NULL when it can't be read)
static uint8_t *saved_thumb(const uint8_t *b, size_t n, size_t *tn, int *tw, int *th) {
  LvPixels px;
  if (!b || pic_decode(b, n, SAVED_TH_W, SAVED_TH_H, &px) != 0) return NULL;
  uint8_t *t = lv_encode_jpeg(&px, 85, tn);
  *tw = px.w; *th = px.h;
  free(px.rgba);
  return t;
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
  if (!pic_size(b, n, &iw, &ih) || iw <= 0 || ih <= 0) return -1;
  float s = fmaxf(w / (float)iw, h / (float)ih);
  int dw = s < 1 ? (int)ceilf(iw * s) : iw, dh = s < 1 ? (int)ceilf(ih * s) : ih;
  LvPixels px;
  if (pic_decode(b, n, dw, dh, &px) != 0) return -1;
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

// The height each item's card wants its picture at (0: the usual), set as the screen asks for it
static volatile unsigned short *tsize_h;
#define THUMB_H 216
// (its shape: the picture's own, a very long one cut to the card's)
static float pic_aspect(const LvItem *it) { return clamp_aspect(it->width > 0 && it->height > 0 ? (float)it->width / it->height : 0.75f); }
static int card_pic_w(int h, float aspect); // (tray.c)
// (what a picture's decoding needs, copied holding the vault, so the slow part, reading the card and
//  decoding, runs without it: the drawing thread, which takes it to add a saved picture, never waits)
typedef struct { char cp[200]; LvShelfKey k; char *path; int w, h, kw, kh, moving, has_key, has_th; uint8_t key[32]; LvThumbAt th; } ThumbSnap; // (w x h what's wanted, kw x kh what's kept: k, its name on the shelf, cp, as it was before; th: its thumbnail in the vault)
static LvShelfKey card_key(const LvItem *it, int kh, int kw) { return (LvShelfKey){lv_keep_name(vault.root, it->thumb, it->id), kh ? (uint32_t)kh << 16 | (uint32_t)(is_video(it) ? kw : 0) : 0}; } // (0: none's kept)
static Want card_want(int i, int h, int fine) { // (the drawing thread's: what's asked for, so that whoever makes it needn't look at the vault)
  const LvItem *it = &vault.items[i];
  const float a = pic_aspect(it);
  if (h <= 0) h = THUMB_H;
  const int kh = kept_h(h);
  return (Want){i, (unsigned char)(fine != 0), (unsigned char)(it->path && !is_video(it) && !is_gif(it)), (short)card_pic_w(h, a), (short)h, card_key(it, kh, card_pic_w(kh, a))};
}
static int thumb_snap(int i, ThumbSnap *t, int want_h) { // (vmx held)
  LvItem *it = &vault.items[i];
  float a = pic_aspect(it);
  t->h = want_h > 0 ? want_h : THUMB_H; t->w = card_pic_w(t->h, a);
  t->kh = kept_h(t->h); t->kw = card_pic_w(t->kh ? t->kh : t->h, a);
  char end[32];
  if (is_video(it)) snprintf(end, sizeof end, "-h%dw%d.jpg", t->kh, t->kw); // (its shape may turn out another: dur_fill_tick)
  else snprintf(end, sizeof end, "-h%d.jpg", t->kh);
  t->k = card_key(it, t->kh, t->kw);
  lv_keep_path(&CARDS, t->k.name, end, t->cp, sizeof t->cp);
  t->moving = is_video(it) || is_gif(it);
  t->path = it->path ? strdup(it->path) : NULL;
  t->has_th = lv_thumb_at(&vault, it, &t->th);
  const uint8_t *k = lv_key(&vault);
  t->has_key = k != NULL;
  if (k) memcpy(t->key, k, 32);
  return 0;
}
// Kept small for next time, once the copy is known to come back right: it is decoded again and
// compared, and if the encoder ever gets it wrong (Vita3K's does) nothing more is cached.
static void thumb_keep(const ThumbSnap *t, LvShelf *s, const LvPixels *px) {
  if (cache_broken || !s) return;
  size_t en = 0;
  uint8_t *enc = lv_encode_card(px, &en);
  if (enc && cache_proven >= 3) lv_shelf_put(s, t->k, enc, en); // (the encoder's been right: no decoding again to check)
  else {
    LvPixels back;
    if (enc && lv_decode(enc, en, px->w, px->h, &back) == 0) {
      int ok = back.w == px->w && back.h == px->h && pixels_close(px, &back);
      free(back.rgba);
      if (ok) { lv_shelf_put(s, t->k, enc, en); cache_proven++; }
      else cache_broken = 1;
    }
  }
  free(enc);
}
// The picture itself for its card, when its thumbnail is smaller than the card (one saved on the Vita by
// an earlier version: 168 rows, for cards up to 275): only what decodes in a moment
static uint8_t *thumb_file(const ThumbSnap *t, size_t *n) {
  if (!t->path || t->moving) return NULL;
  SceIoStat st;
  if (sceIoGetstat(t->path, &st) < 0 || st.st_size > (8 << 20) || !heap_room((size_t)st.st_size + (24u << 20))) return NULL;
  uint8_t *b = lv_read_all(t->path, t->has_key ? t->key : NULL, n);
  int w = 0, h = 0;
  if (b && !lv_jpeg_size(b, *n, &w, &h) && (!lv_image_size(b, *n, &w, &h) || (long long)w * h > 2600000)) { free(b); b = NULL; } // (a JPEG is decoded small; the rest whole)
  return b;
}
// (vmx not held: the card is read, 5 to 20 ms, and the drawing thread would wait. fine: from the picture itself;
//  *coarse: made from a thumbnail too small for it, the picture itself would be crisper)
static int thumb_pixels(const ThumbSnap *t, LvShelf *s, int fine, LvPixels *px, int *coarse) {
  const uint8_t *key = t->has_key ? t->key : NULL;
  *coarse = 0;
  size_t n = 0;
  uint8_t *b = t->kh && cards_old ? lv_read_all(t->cp, key, &n) : NULL; // (kept as it was before)
  if (b) {
    int r = decode_exact(b, n, t->w, t->h, px);
    if (r == 0 && s) lv_shelf_put(s, t->k, b, n);
    free(b);
    if (r == 0) return 0;
  }
  b = fine ? thumb_file(t, &n) : NULL;
  int own = b != NULL; // (from the picture itself)
  if (!b) {
    if (t->has_th) b = lv_thumb_read(&t->th, key, &n);
    if (!b && !fine && t->path && !t->moving) { b = lv_read_all(t->path, key, &n); own = 1; } // (no thumbnail)
  }
  if (!b) return -1;
  int sw = 0, sh = 0;
  float covers = lv_image_size(b, n, &sw, &sh) ? fminf((float)sw / t->w, (float)sh / t->h) : 4; // (under 1: the card stretches it)
  int r;
  if (covers <= 1.5f && !own) { // (already card-sized, like the Browser's saves: one made of it would be no better. As it is, then)
    r = decode_exact(b, n, t->w, t->h, px);
    if (r == 0 && s && !fine && n <= (256u << 10)) lv_shelf_put(s, (LvShelfKey){t->k.name, KIND_RAW}, b, n);
    *coarse = covers < 0.95f && !fine && t->path && !t->moving;
    free(b);
    return r;
  }
  r = decode_exact(b, n, t->kw, t->kh ? t->kh : t->h, px);
  free(b);
  if (r != 0) return -1;
  if (t->kh) thumb_keep(t, s, px);
  // (kept a little bigger than it's wanted: now to its card's own size)
  if (px->w > t->w && px->h > t->h) {
    uint8_t *o = malloc((size_t)t->w * t->h * 4);
    if (!o || lv_shrink(px->rgba, (size_t)px->w * 4, px->w, px->h, o, (size_t)t->w * 4, t->w, t->h) != 0) { free(o); return 0; }
    free(px->rgba);
    *px = (LvPixels){.rgba = o, .w = t->w, .h = t->h};
  }
  return 0;
}

// A card's copy brought into memory, and those of the cards after it along with it: they lie together, a screenful is a
// read or two. (Another thread may be bringing it already, then it's only waited for)
static void cards_bring(LvShelf *s, const Want *w, int ahead) {
  LvShelfKey k[96];
  int n = 0;
  if (lv_shelf_has(s, w->k) == LV_SHELF_HERE || lv_shelf_has(s, (LvShelfKey){w->k.name, KIND_RAW}) == LV_SHELF_HERE) return;
  pthread_mutex_lock(&mx);
  for (int j = -1, m = ahead ? nfar - far_at : nwant; j < m && n + 2 <= 96; j++) {
    const Want *o = j < 0 ? w : ahead ? &fars[far_at + j] : &want[j];
    k[n++] = o->k; k[n++] = (LvShelfKey){o->k.name, KIND_RAW};
  }
  pthread_mutex_unlock(&mx);
  lv_shelf_bring(s, k, n, NULL);
}
// A card's picture from the shelf: 0. -1: it isn't there
static int shelf_pixels(LvShelf *s, const Want *w, LvPixels *px, int *coarse) {
  *coarse = 0;
  for (int raw = 0; raw < (w->fine ? 1 : 2); raw++) {
    const LvShelfKey k = {w->k.name, raw ? KIND_RAW : w->k.kind};
    size_t n; void *hold;
    const uint8_t *b = k.kind ? lv_shelf_get(s, k, &n, &hold) : NULL;
    if (!b) continue;
    const int r = decode_exact(b, n, w->w, w->h, px);
    int sw = 0, sh = 0;
    if (raw && lv_image_size(b, n, &sw, &sh)) *coarse = w->own && fminf((float)sw / w->w, (float)sh / w->h) < 0.95f;
    lv_shelf_done(s, hold);
    if (r == 0) return 0;
    lv_shelf_drop(s, k);
  }
  return -1;
}
// A card: from the shelf, else made (the vault looked at only then). r: 0 there it is, -1 it can't be had, -2 its vault's gone
static int card_pixels(const Want *w, int ahead, int gen, LvPixels *px, int *coarse) {
  LvShelf *s = shelf_take();
  int r = -1;
  if (s) { cards_bring(s, w, ahead); r = shelf_pixels(s, w, px, coarse); shelf_give(s); }
  if (r == 0) return 0;
  // (the shelf let go of before vmx is waited for: who opens a vault has that, and waits for the last one's shelf)
  ThumbSnap ts;
  int there = 0;
  if (w->item < 0) return -2;
  pthread_mutex_lock(&vmx);
  there = gen == vgen && loaded_vault && w->item < vault.n;
  s = NULL;
  if (there) { thumb_snap(w->item, &ts, w->h); s = shelf_take(); }
  pthread_mutex_unlock(&vmx);
  if (!there) return -2;
  r = thumb_pixels(&ts, s, w->fine, px, coarse);
  shelf_give(s);
  free(ts.path);
  memset(ts.key, 0, sizeof ts.key);
  return r;
}
// (the copies of cards further down, one at a time and in no hurry, with nothing else to be done: 1. The last thread's)
static void card_make(const Want *w, int gen) {
  LvShelf *s = shelf_take();
  const int is = !s || lv_shelf_has(s, w->k) || lv_shelf_has(s, (LvShelfKey){w->k.name, KIND_RAW});
  shelf_give(s);
  if (is) return;
  LvPixels px = {0}; int coarse;
  if (card_pixels(w, 0, gen, &px, &coarse) == 0) free(px.rgba);
  sceKernelDelayThread(60 * 1000);
}
static void *worker(void *arg) {
  const int me = (int)(intptr_t)arg, last = me == WORKERS - 1;
  pin_to_core(1); // (off the drawing thread's core)
  if (last) sceKernelChangeThreadPriority(sceKernelGetThreadId(), LV_PRIO + 12);
#define DONE_FULL (ndone >= DONE_GO)
#define BIG_DUE (big_ask.item >= 0 && ndone <= DONE_GO) // (one more, for what's being looked at)
  while (worker_run) {
    pthread_mutex_lock(&mx);
    doing[me] = (LvShelfKey){0, 0};
    // (asleep with nothing to do, or while the finished ones haven't been taken: the drawing thread
    //  wakes them when it takes some, rather than their looking every few milliseconds)
    while (worker_run && (last || (!BIG_DUE && (nwant == 0 || DONE_FULL))) && !far_on() && !(last && makes_at < nmakes && flag_get(far_go))) pthread_cond_wait(&cv, &mx);
    if (!worker_run) { pthread_mutex_unlock(&mx); break; }
    const int my_vgen = vgen;
    const unsigned turn = far_turn;
    LvPixels px = {0};
    int coarse = 0;
    Want w;
    if (!last && BIG_DUE) {
      const int item = big_ask.item, gen = big_ask.gen, mw = big_ask.max_w, mh = big_ask.max_h;
      big_ask.item = -1;
      pthread_mutex_unlock(&mx);
      int r = -1;
      ThumbSnap ts;
      pthread_mutex_lock(&vmx);
      if (my_vgen != vgen || !loaded_vault || item < 0 || item >= vault.n) { pthread_mutex_unlock(&vmx); continue; } // (that vault is gone)
      thumb_snap(item, &ts, 0);
      pthread_mutex_unlock(&vmx);
      // (a video's or a GIF's own file isn't a picture to decode: reading it whole, maybe hundreds of
      //  megabytes, only to fail was slow and could run the memory out; its thumbnail is the picture)
      size_t n = 0;
      const uint8_t *key = ts.has_key ? ts.key : NULL;
      uint8_t *b = ts.path && !ts.moving ? lv_read_all(ts.path, key, &n) : NULL;
      if (b) { r = lv_decode(b, n, mw, mh, &px); free(b); }
      if (r != 0) {
        b = ts.has_th ? lv_thumb_read(&ts.th, key, &n) : NULL;
        if (b) { r = lv_decode(b, n, mw, mh, &px); free(b); }
      }
      free(ts.path);
      memset(ts.key, 0, sizeof ts.key);
      pthread_mutex_lock(&mx);
      if (my_vgen != vgen) free(px.rgba);
      else done_put((Done){item, 1, gen, my_vgen, r == 0 ? px : (LvPixels){NULL, 0, 0}, ts.h, 0});
      pthread_mutex_unlock(&mx);
    } else if (!last && nwant && !DONE_FULL) {
      w = want[0];
      memmove(want, want + 1, --nwant * sizeof *want);
      doing[me] = w.k;
      pthread_mutex_unlock(&mx);
      const int r = card_pixels(&w, 0, my_vgen, &px, &coarse);
      pthread_mutex_lock(&mx);
      if (my_vgen != vgen || r == -2) free(px.rgba);
      else done_put((Done){w.item, 0, 0, my_vgen, r == 0 ? px : (LvPixels){NULL, 0, 0}, w.h, coarse});
      pthread_mutex_unlock(&mx);
    } else if (far_on()) {
      const int is = far_next(&w);
      if (is > 0) doing[me] = w.k;
      pthread_mutex_unlock(&mx);
      if (is <= 0) continue;
      if (card_pixels(&w, 1, my_vgen, &px, &coarse) != 0) px.rgba = NULL;
      pthread_mutex_lock(&mx);
      near_put(&w, &px, coarse, turn);
      pthread_mutex_unlock(&mx);
    } else {
      const int is = last && makes_at < nmakes;
      if (is) w = makes[makes_at++];
      pthread_mutex_unlock(&mx);
      if (is) card_make(&w, my_vgen);
    }
  }
  return NULL;
}
static void workers_start(void) {
  for (int k = 0; k < WORKERS; k++) {
    pthread_t th; pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 512 * 1024); // (they decode pictures and make JPEGs)
    if (pthread_create(&th, &at, worker, (void *)(intptr_t)k) != 0) LOG("a thumbnail thread didn't start\n");
    pthread_attr_destroy(&at);
  }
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
  pending_at[npending] = drawn_no - free_backdate;
  pending_free[npending++] = t;
  pthread_mutex_unlock(&fmx);
}
// textures let go three frames ago or more: the GPU is done with them (vita2d has two frames in
// flight at most), so they're freed without waiting for it
// (all: at once, there's need of the memory. Else as many as go in a millisecond: a page left lets go of a dozen pieces of
//  four megabytes each, and all of them in one frame was a screen missed)
static void free_due(int all) {
  const uint64_t from = sceKernelGetProcessTimeWide();
  Gone *g = all ? NULL : malloc(sizeof *g); // (the large ones: a helper gives them back)
  if (g) g->n = 0;
  pthread_mutex_lock(&fmx);
  int kept = 0;
  for (int k = 0; k < npending; k++) {
    if (g && g->n < COUNT(g->t) && drawn_no - pending_at[k] >= 3 && !in_lot(pending_free[k])) { if (!big_keep(pending_free[k])) g->t[g->n++] = pending_free[k]; }
    else if (drawn_no - pending_at[k] >= 3 && (all || npending - k > 400 || sceKernelGetProcessTimeWide() - from < 1000)) {
#ifdef LV_DEBUG
      const uint64_t was = sceKernelGetProcessTimeWide(); const unsigned tw = vita2d_texture_get_width(pending_free[k]), th = vita2d_texture_get_height(pending_free[k]);
#endif
      tex_gone(pending_free[k]);
#ifdef LV_DEBUG
      if (sceKernelGetProcessTimeWide() - was > 2000) LOG("pn   given back %ux%u %.1fms\n", tw, th, (sceKernelGetProcessTimeWide() - was) / 1000.0);
#endif
    }
    else { pending_free[kept] = pending_free[k]; pending_at[kept++] = pending_at[k]; }
  }
  npending = kept;
  pthread_mutex_unlock(&fmx);
  if (g && (!g->n || !aside_idle(gone_main, g))) gone_main(g); // (nobody there for it: here, then)
}
static vita2d_texture *upload(const LvPixels *px) {
  vita2d_texture *t = tex_raw(px->w, px->h);
  if (!t) return NULL;
  uint8_t *d = vita2d_texture_get_datap(t);
  unsigned stride = vita2d_texture_get_stride(t);
  for (int y = 0; y < px->h; y++) memcpy(d + (size_t)y * stride, px->rgba + (size_t)y * px->w * 4, (size_t)px->w * 4);
  vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  return t;
}
