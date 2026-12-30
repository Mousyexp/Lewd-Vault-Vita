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
  if (t && !row) { tex_gone(t); return NULL; } // (never drawn yet: freed at once)
  if (t) vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  return t;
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
static void scr_stamp(const vita2d_texture *t) { if (t >= scr_view && t < scr_view + 6) scr_used[t - scr_view] = drawn_no; }
static int scr_shown(const vita2d_texture *v);  // (the one shown, fading, or the Browser's)
static int scr_cached(const vita2d_texture *v); // (kept for later: the viewer's either side, the reader's pages)
static void scr_uncache(const vita2d_texture *v);
static int is_view(const vita2d_texture *t) { return t >= scr_view && t < scr_view + 6; }
static void release_tex(vita2d_texture *t) { if (t && !is_view(t)) free_later(t); }
// set: 0 the Library's full view, 1 the Browser's
static vita2d_texture *screen_tex(int set, int w, int h) {
  if (w <= 0 || h <= 0) return NULL;
  unsigned stride = (((unsigned)w + 7) & ~7u) * 4;
  if ((size_t)stride * h > (size_t)W * H * 4) return tex_raw(w, h);
  // (a buffer drawn this frame or the last may still be read by the GPU, and one still shown or fading
  //  is never written; one only kept in a cache is taken back from it; none free: a texture of its own)
  int k = -1, kc = -1;
  for (int j = 0; j < 3; j++) {
    int c = set * 3 + (scr_next[set] + j) % 3;
    vita2d_texture *v = &scr_view[c];
    if (scr_buf[c] && (drawn_no - scr_used[c] < 2 || scr_shown(v))) continue;
    if (!scr_buf[c] || !scr_cached(v)) { k = c; break; }
    if (kc < 0) kc = c;
  }
  if (k < 0) k = kc;
  if (k < 0) return tex_raw(w, h);
  scr_next[set] = (k - set * 3 + 1) % 3;
  if (scr_buf[k]) scr_uncache(&scr_view[k]);
  if (!scr_buf[k]) {
    scr_buf[k] = tex_raw(W, H);
    if (!scr_buf[k]) return tex_raw(w, h);
  }
  vita2d_texture *v = &scr_view[k];
  *v = *scr_buf[k];
  sceGxmTextureInitLinearStrided(&v->gxm_tex, vita2d_texture_get_datap(scr_buf[k]), SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, w, h, stride);
  scr_used[k] = drawn_no; // (spoken for while it's being filled)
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
static unsigned char *tfine; // per item: 1 when its next picture is to be made from the picture itself
static void lib_gone(int i) {
  if (i >= vault.n || !tstate || !slot_of) return;
  if (tstate[i] == 2) tstate[i] = 0; // (1: asked for again already, a better one)
  slot_of[i] = -1;
}
static Tray lib_tray = {.gone = lib_gone};
static vita2d_texture *thumb_of(int i) {
  Pic *p = tray_pic(&lib_tray, slot_of, i);
  if (!p) return NULL;
  p->used = drawn_no;
  return &p->tex;
}
// (how far it has come up from its loading card: 0 just come, 1 a moment later)
static float pic_in(const Pic *p) { return p ? cv_soft(run(p->at, 16)) : 1; }
static float thumb_in(int i) { return pic_in(tray_pic(&lib_tray, slot_of, i)); }
// (each item's key: the list of its cells, that goes with it wherever it's moved in the vault's list)
static uintptr_t item_key(int i) { return (uintptr_t)vault.items[i].cells; }
static void item_keys(int from) {
  tkeys = vault.n;
  for (int i = from; i < vault.n; i++) tkey[i] = item_key(i);
}
// Room for n items and some more in every list that has one entry an item: made before one's put in the vault's, never
// after. They stay that big until another vault's opened, so a delete taken back needs none. (0: no memory for it, and
// they're as they were. The drawing thread's)
static int item_room(int n) {
  if (n <= tcap) return 1;
  const int cap = n + n / 8 + 64;
  int ok = 1;
  pthread_mutex_lock(&mx);
#define GROW(p, none) do { \
    void *g = ok ? realloc((void *)(p), (cap + 1) * sizeof *(p)) : NULL; \
    if (g) { (p) = g; for (int i = tcap ? tcap + 1 : 0; i <= cap; i++) (p)[i] = (none); } else ok = 0; \
  } while (0)
  GROW(tstate, 0); GROW(slot_of, -1); GROW(tsize_h, 0); GROW(tfine, 0); GROW(tkey, 0);
  if (picked) GROW(picked, 0);
#undef GROW
  if (ok) tcap = cap;
  pthread_mutex_unlock(&mx);
  return ok;
}
static void item_lists_free(void) {
  free(tstate); free(slot_of); free((void *)tsize_h); free(tfine); free(tkey); free(picked);
  tstate = NULL; slot_of = NULL; tsize_h = NULL; tfine = NULL; tkey = NULL; picked = NULL;
  tcap = tkeys = npicked = selecting = 0;
}
// Choosing many begins, with this one (0: no memory)
static int pick_start(int i) {
  if (!picked) picked = calloc(tcap + 1, 1);
  if (!picked) return 0;
  selecting = 1; picked[i] = 1; npicked = 1;
  return 1;
}
static void picks_clear(void) { if (picked) memset(picked, 0, tcap + 1); npicked = 0; }
static void picks_moved(const int *to, int n0) { // (the vault's items moved, or some went: those chosen stay chosen. Each goes to a place at or before its own, or, some back, at or after it)
  if (!npicked) return;
  unsigned char *p = to ? calloc(tcap + 1, 1) : NULL;
  if (!p) { picks_clear(); return; }
  npicked = 0;
  for (int j = 0; j < n0; j++) if (picked[j] && to[j] >= 0) { p[to[j]] = 1; npicked++; }
  free(picked);
  picked = p;
}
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
  if (!ndone || !lock_now(&mx)) return; // (nothing decoded since: no lock taken)
  // (at most six a frame, two while the grid is flung fast: the rest the next, so a flood of them
  //  never holds a frame up; and none more once this frame has spent 3 ms on them)
  int cap = fabsf(scroll_v) > 30 ? 2 : DONE_TAKE;
  int n = ndone < cap ? ndone : cap;
  for (int k = 0, big = big_in.s.t != NULL; k < n; k++) if (done[k].big && big++) n = k; // (the full view's one at a time)
  Done got[DONE_TAKE];
  done_take(got, n);
  if (n && (nwant || big_ask.item >= 0)) pthread_cond_broadcast(&cv); // (room again: the workers carry on)
  pthread_mutex_unlock(&mx);
  uint64_t t0 = sceKernelGetProcessTimeWide();
  for (int k = 0; k < n; k++) {
    Done *d = &got[k];
    if (k > 0 && !d->big && sceKernelGetProcessTimeWide() - t0 > 3000) {
      // (out of time: back to the front of the queue for the next frame)
      pthread_mutex_lock(&mx);
      int rest = n - k;
      if (!done_back(got + k, rest)) for (int j = k; j < n; j++) { if (got[j].item < vault.n && got[j].item >= 0 && !got[j].big) tstate[got[j].item] = 0; free(got[j].px.rgba); }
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
// An item can be on the screen twice: in Continue watching, and in the grid under it, at another size. There's one
// picture for both, made for the bigger. (Each asked for its own size, so it was made again and again, big, small,
// big, and the card jumped with it.) How high each of the row's few was wanted, in the row and in the grid, and when
static struct { int item; unsigned seen[2]; short h[2]; } twice[16];
static void twice_at(int k, int item) { if (twice[k & 15].item != item) { memset(&twice[k & 15], 0, sizeof *twice); twice[k & 15].item = item; } }
static int card_wants_h(int item, float w, float h, int in_row) {
  const int own = card_pic_h(w, h, pic_aspect(&vault.items[item])), ph = own > 640 ? 640 : own;
  for (int k = 0; k < 16; k++) {
    if (twice[k].item != item || !(twice[k].seen[0] | twice[k].seen[1] | (unsigned)in_row)) continue;
    twice[k].h[in_row] = (short)ph; twice[k].seen[in_row] = drawn_no;
    const int o = !in_row;
    return twice[k].seen[o] && drawn_no - twice[k].seen[o] <= 2 && twice[k].h[o] > ph ? twice[k].h[o] : ph;
  }
  return ph;
}
// The size a card is drawn at, for its picture (the picture's own shape, whatever the card's: it covers it)
static void want_size(int item, float w, float h) {
  if (!tsize_h || item < 0 || item >= vault.n || w < 1 || h < 1) return;
  tsize_h[item] = (unsigned short)card_wants_h(item, w, h, 0);
}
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
  return !pic_fits(p, card_wants_h(i, w, h, 0)) ? 2 : p->coarse ? 3 : 0;
}
// ---------- those decoded ahead (ahead.c) ----------
// A card without its picture, or with one of another size, and it's been decoded already: into the tray at once, some
// milliseconds' worth of them a frame, and for those not in sight yet what's left of one. 1: it's there; -1: it's decoded,
// and its turn comes in a frame or two. (Not faded in: nobody has seen its place empty but for a frame or two)
static int near_later; // (1: those asked for now aren't in sight yet)
static int near_put_in(int i, int h) {
  static unsigned at; static uint64_t spent;
  if (!nnear) return 0;
  if (at != drawn_no) { at = drawn_no; spent = 0; }
  if (lib_tray.full_at && frame_no - lib_tray.full_at < 30) return 0;
  const int not_now = spent > (near_later ? 1000 : 3000) || (near_later && frame_busy());
  const Want w = card_want(i, h, 0);
  if (!lock_now(&mx)) return 0;
  int k = -1;
  for (int j = 0; j < nnear && k < 0; j++) if (key_is(nears[j].k, w.k) && nears[j].h + 1 >= h && nears[j].h <= h + h / 8 + 2) k = j;
  Near n = {0};
  if (k >= 0 && !not_now) { n = nears[k]; nears[k].px.rgba = NULL; near_drop(k); }
  pthread_mutex_unlock(&mx);
  if (k < 0) return 0;
  if (not_now) return -1;
  const uint64_t t0 = sceKernelGetProcessTimeWide();
  Pic *had = tray_pic(&lib_tray, slot_of, i);
  const int was = had != NULL, p = tray_put(&lib_tray, i, &n.px, n.h, n.coarse && w.own);
  if (p >= 0) {
    if (!was) { tint_learn(vault.items[i].id, &n.px); lib_tray.p[p].at = frame_no - 60; }
    slot_of[i] = (short)p; tstate[i] = 2;
  }
  free(n.px.rgba);
  spent += sceKernelGetProcessTimeWide() - t0;
  return p >= 0;
}
static int near_here(int i, float w, float h) { return i >= 0 && i < vault.n && tstate[i] != 3 && w >= 1 && h >= 1 && near_put_in(i, card_wants_h(i, w, h, 0)); }
// What to go on with once the cards wanted are there: the screens around the one shown (from its first card up to `last`), three
// of those it's going to for one it comes from, as many as there's memory for; and with those done and the page still, the
// copies of cards that have none yet
static void near_ask(int first, int last, int up) {
  static struct { int first, last, up, n, vgen; unsigned built, at; } was = {-1, 0, 0, 0, 0, 0, 0};
  static struct { int at, n, vgen; unsigned built; } made;
  static Want next[FAR];
  if (frame_no - was.at < 4 || lean()) return;
  const int same = was.first == first && was.last == last && was.up == up && was.n == nshown && was.vgen == vgen && was.built == lgrid.built;
  if (!same) lib_busy_at = frame_no;
  const int most = eco_on ? 30 : FAR;
  int n = 0;
  if (!same || frame_no - was.at > 180) {
    size_t bytes = 0;
    for (int turn = 0, a = 0, b = 0, out = 0; n < most && out != 3 && bytes < NEAR_BYTES / 10 * 9; turn++) {
      const int back = (out & 1) || (turn % 4 == 3 && !(out & 2)), on = back ? b++ : a++, k = back != up ? first - 1 - on : last + on;
      if (k < 0 || k >= nshown || k >= lgrid.n) { out |= back ? 2 : 1; continue; }
      const int i = shown[k], own = card_pic_h(lgrid.r[k].w, lgrid.r[k].h, pic_aspect(&vault.items[i])), h = own > 640 ? 640 : own;
      const Pic *p = tray_pic(&lib_tray, slot_of, i);
      if ((p && pic_fits(p, h)) || tstate[i] == 3) continue;
      next[n] = card_want(i, h, 0);
      bytes += (size_t)next[n].w * h * 4; n++;
    }
    if (!lock_now(&mx)) return;
    memcpy(fars, next, (size_t)n * sizeof *next);
    nfar = n; far_at = far_none = 0; far_turn++;
    was.first = first; was.last = last; was.up = up; was.n = nshown; was.vgen = vgen; was.built = lgrid.built; was.at = frame_no;
    if (n) pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mx);
    return;
  }
  if (made.n != nshown || made.vgen != vgen || made.built != lgrid.built) { made.at = 0; made.n = nshown; made.vgen = vgen; made.built = lgrid.built; }
  if (made.at >= nshown || eco_on || cache_broken || frame_no - lib_busy_at < 300 || !every(20) || !lock_now(&mx)) return;
  if (!nwant && !far_on() && makes_at >= nmakes) {
    nmakes = makes_at = 0;
    for (; made.at < nshown && made.at < lgrid.n && nmakes < 40; made.at++) {
      const Rect r = lgrid.r[made.at];
      const int h = card_pic_h(r.w, r.h, pic_aspect(&vault.items[shown[made.at]]));
      if (kept_h(h)) makes[nmakes++] = card_want(shown[made.at], h, 0);
    }
    if (nmakes) pthread_cond_broadcast(&cv);
  }
  pthread_mutex_unlock(&mx);
}
// (a card's picture put on the list of what's asked for, when it wants one)
static void thumb_ask_in(int i, float w, float h, int *list, int *n, int max, int in_row) {
  if (i < 0 || i >= vault.n || *n >= max || tstate[i] == 3 || w < 1 || h < 1) return;
  const Pic *p = tray_pic(&lib_tray, slot_of, i);
  const int ph = card_wants_h(i, w, h, in_row);
  if (p && pic_fits(p, ph)) return;
  if (near_put_in(i, ph)) return;
  if (tsize_h) tsize_h[i] = (unsigned short)ph;
  list[(*n)++] = i;
}
static void thumb_ask(int i, float w, float h, int *list, int *n, int max) { thumb_ask_in(i, w, h, list, n, max, 0); }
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
  if (!lock_now(&mx)) { nlast = -1; return; }
  for (int k = 0; k < nwant; k++) if (tstate[want[k].item] == 1) tstate[want[k].item] = slot_of[want[k].item] >= 0 ? 2 : 0;
  nwant = 0;
  int fresh = 0;
  for (int k = 0; k < n; k++) {
    if (thumb_due(items[k])) { tstate[items[k]] = 1; want[nwant++] = card_want(items[k], tsize_h[items[k]], tfine[items[k]]); fresh = 1; }
  }
  if (fresh) { pthread_cond_broadcast(&cv); lib_busy_at = frame_no; } // (the workers woken only when there's something for them)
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
  pthread_cond_broadcast(&cv);
  pthread_mutex_unlock(&mx);
}
// One decoded ahead, there at once if it's gone to: a picture, not a video or a tall page, while there's room to spare
static int is_locked(int i); // (slideshow.c)
static void big_ahead(int i) {
  const LvItem *it = &vault.items[i];
  if (i == big_item || i == bigc_item[0] || i == bigc_item[1] || i == big_pref_bad || is_video(it) || is_gif(it) || is_tall(it) || !it->path || is_locked(i) || !ahead_ok()) return;
  big_pref_item = i; big_prefetching = 1; ask_big(i); big_prefetching = 0;
}
static void ask_fine(Fine *f, int item, int w, int h) { big_fine = f; big_fine_w = w; big_fine_h = h; ask_big(item); big_fine_w = 0; }
static void drop_textures(void) { // (in the middle of a frame too: what the GPU may still draw from goes a few frames later)
  stage_drop(&big_in.s);
  for (int c = 0; c < 2; c++) { if (bigc_tex[c]) release_tex(bigc_tex[c]); bigc_tex[c] = NULL; bigc_item[c] = -1; }
  big_pref_item = -1;
  tray_forget(&lib_tray); // (its sheets stay)
  release_tex(big_tex);
  big_tex = NULL;
  big_item = -1;
  release_tex(fade_tex);
  fade_tex = NULL;
}

// Draws a texture to cover a box (cropped to fill it, like object-fit: cover).
static float cover_src_w, cover_src_h; // (set: the picture's own size in the texture, a video frame's in its wider buffer)
static float cover_at_x, cover_at_y;   // (...and where in it, one of a sheet's: loops.c)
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
  return (Cover){x, y, w, h, sx + cover_at_x, sy + cover_at_y, s};
}
static void draw_cover(vita2d_texture *t, float x, float y, float w, float h, unsigned tint) {
  DRAW_GUARD(x, y, w, h);
  Cover c = cover_fit(t, x, y, w, h);
  vita2d_draw_texture_tint_part_scale(t, c.x, c.y, c.sx, c.sy, c.w / c.s, c.h / c.s, c.s, c.s, tint);
}

// The curve of a round corner, r whole pixels (kept: the same few corners are drawn all the time)
static const LvCorner *corner_of(int r, float e) {
  static LvCorner kept[12];
  static int next;
  if (r > LV_CORNER_R) r = LV_CORNER_R;
  for (int k = 0; k < 12; k++) if (kept[k].r == r && kept[k].e == e) return &kept[k];
  LvCorner *c = &kept[next];
  next = (next + 1) % 12;
  lv_corner_make(c, r, e);
  return c;
}
// Memory the GPU reads such pictures' points from (media/rounded.h): a few pieces, each for some of them, as they're
// needed; and the list of which points make a triangle, one for them all
_Static_assert(sizeof(LvPoint) == sizeof(vita2d_texture_vertex), "vita2d's points");
#define ROUND_MOST 276  // (points: a poster's corner has as many. Those with more, a few large ones, are made as they're drawn)
#define ROUND_LOT 23    // (in a piece of 128 KB)
#define ROUND_QUADS 256 // (fours of points, the most there can be)
_Static_assert(LV_ROUNDS % ROUND_LOT == 0, "whole pieces");
static LvRounds rounds;
static vita2d_texture *round_mem[LV_ROUNDS / ROUND_LOT];
static LvPoint *round_place(int at) { // (NULL: no memory for it)
  vita2d_texture **m = &round_mem[at / ROUND_LOT];
  static unsigned no;
  if (!*m) { if (no && frame_no - no < 120) return NULL; if (!(*m = tex_raw(256, (ROUND_LOT * ROUND_MOST * sizeof(LvPoint) + 1023) / 1024))) { no = frame_no | 1; return NULL; } }
  return (LvPoint *)vita2d_texture_get_datap(*m) + (size_t)(at % ROUND_LOT) * ROUND_MOST;
}
static const uint16_t *round_quads(void) {
  static vita2d_texture *kept;
  static uint16_t *q; static unsigned of, no;
  if (kept) return q;
  if (!no || frame_no - no > 120) {
    if ((kept = tex_raw(64, ROUND_QUADS * 12 / 256))) { q = vita2d_texture_get_datap(kept); lv_quads(q, ROUND_QUADS); return q; }
    no = frame_no | 1;
  }
  if (of != drawn_no) { q = vita2d_pool_memalign(ROUND_QUADS * 12, 16); of = drawn_no; if (q) lv_quads(q, ROUND_QUADS); } // (for this frame alone)
  return q;
}
// Its points drawn: the picture as vita2d draws any; what the curve passes through from the same points, texture and place, so of
// all vita2d says to the GPU for a draw only what's another each time is said again: how see-through they are
extern SceGxmContext *_vita2d_context; // (vita2d's own)
extern const SceGxmProgramParameter *_vita2d_textureTintColorParam, *_vita2d_textureWvpParam;
static void round_draw(vita2d_texture *t, const LvPoint *p, const LvRound *m, const uint16_t *quads, unsigned tint) {
  if (!(grp_col(tint) >> 24)) return;
  vita2d_draw_array_textured(t, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, (const vita2d_texture_vertex *)p, (size_t)m->strip, tint);
  for (int lv = 0, from = m->strip; lv < 3; from += m->quads[lv++]) {
    const unsigned c = grp_col(with_alpha(tint, (int)((tint >> 24) * (unsigned)(lv + 1) / 4)));
    if (!m->quads[lv] || !(c >> 24)) continue;
    const float col[4] = {(c & 255) / 255.0f, (c >> 8 & 255) / 255.0f, (c >> 16 & 255) / 255.0f, (c >> 24) / 255.0f};
    void *u = NULL;
    sceGxmReserveVertexDefaultUniformBuffer(_vita2d_context, &u);
    if (u) sceGxmSetUniformDataF(u, _vita2d_textureWvpParam, 0, 16, _vita2d_ortho_matrix);
    void *f = NULL;
    sceGxmReserveFragmentDefaultUniformBuffer(_vita2d_context, &f);
    if (!u || !f) return;
    sceGxmSetUniformDataF(f, _vita2d_textureTintColorParam, 0, 4, col);
    sceGxmDraw(_vita2d_context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, quads + from / 4 * 6, (unsigned)m->quads[lv] / 4 * 6);
#ifdef LV_DEBUG
    gpu_now.draws += marks_on != 0;
#endif
  }
}

// draw_cover with rounded (squircle) corners, their edge smooth: the picture as one mesh, each row of the
// corners cut in by the curve, then the pixels the curve passes through, part see-through. Nothing behind
// it needs painting over (a picture over a picture).
static float round_exp = 3.5f; // (the corners' curve: 3.5 a squircle; 2 a circle, as the focus ring's)
static void draw_cover_round(vita2d_texture *t, float x, float y, float w, float h, float r, unsigned tint) {
  DRAW_GUARD(x, y, w, h);
  const Cover c = cover_fit(t, x, y, w, h);
  r = floorf(fminf(r * 1.25f, fminf(c.w, c.h) / 2) + 0.01f);
  if (r < 2) { draw_cover(t, x, y, w, h, tint); return; }
  const LvCorner *q = corner_of((int)r, round_exp);
  const uint16_t *quads = round_quads();
  if (!quads || q->points > ROUND_QUADS * 4) return;
  const LvRoundOf of = {c.w, c.h, c.sx, c.sy, 1 / c.s, 1.0f / vita2d_texture_get_width(t), 1.0f / vita2d_texture_get_height(t)};
  GROUP_TO(((Group){grp.sc, grp.x + grp.sc * c.x, grp.y + grp.sc * c.y, grp.a})); // (the points begin at its corner)
  int fresh = 0, at = -1;
  if (q->points <= ROUND_MOST) at = lv_rounds_at(&rounds, &(LvRoundKey){of.w, of.h, of.sx, of.sy, of.k, of.iu, of.iv, q->e, q->r}, LV_ROUNDS, drawn_no + 8, &fresh);
  LvPoint *p = at >= 0 ? round_place(at) : NULL;
  if (at >= 0 && !p) rounds.tag[at] = 0;
  if (p) { if (fresh) rounds.is[at] = lv_round_points(q, &of, p); round_draw(t, p, &rounds.is[at], quads, tint); return; }
  if (!(p = vita2d_pool_memalign((unsigned)q->points * sizeof *p, 16))) return;
  const LvRound m = lv_round_points(q, &of, p);
  round_draw(t, p, &m, quads, tint);
}
// A card's picture: square at rest; lifted (u, 0 to 1), its corners go round as the focus ring's, so nothing of it
// shows outside that. under: its edge a pixel under the ring's (one drawn at its own size would blur: there its corners
// are only a little tighter than the ring's, so no gap shows)
static void draw_cover_lift(vita2d_texture *t, float x, float y, float w, float h, float u, int under, unsigned tint) {
  u = roundf(3 * fmaxf(0, fminf(1, u))) / 3; // (three steps: few curves to work out)
  if (u <= 0) { draw_cover(t, x, y, w, h, tint); return; }
  const float o = under ? 1 : 0;
  round_exp = 2; draw_cover_round(t, x - o, y - o, w + 2 * o, h + 2 * o, (under ? 11.2f : 9.6f) * u, tint); round_exp = 3.5f;
}
