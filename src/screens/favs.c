// Favourites: long videos and comics kept as links, not files (ux0:data/LWDV00001/favorites.tsv, a
// line each: kind, site, title, page, preview, extra, length). A favourite plays as it downloads, or
// reads page by page; "Make available offline" puts it in the vault like any save. The Favourites
// screen has two tabs, Videos and Comics. Compiled inside main.c, after manga_ui.c.

enum { FAV_VIDEO, FAV_COMIC };
typedef struct {
  int kind;
  char site[48], title[200], page[600], preview[600], extra[200];
  int length; // (a video's seconds; a comic's pages)
} Fav;
#define FAV_MAX 2000
static Fav *favs;
static int nfavs, capfavs, favs_loaded;
static unsigned favs_ver; // (one more each time they change: what's worked out from them is kept till then)

static void fav_clean(char *s) {
  for (char *c = s; *c; c++) if (*c == '\t' || *c == '\n' || *c == '\r') *c = ' ';
  lv_utf8_whole(s); // (cut to fit)
}
static int favs_room(int n) { // (room for n of them: 1, or 0 and as they were)
  if (n <= capfavs) return 1;
  Fav *t = n <= FAV_MAX ? realloc(favs, (size_t)(n + 32) * sizeof *t) : NULL;
  if (!t) return 0;
  favs = t; capfavs = n + 32;
  return 1;
}
// (the list, out of its file's text: taken apart in place. 0: too many for this app, or no memory, and the list as it was)
static int favs_read(char *text) {
  int lines = 1;
  for (const char *p = text; p && (p = strchr(p, '\n')); p++) lines++;
  if (!favs_room(lines)) return 0;
  favs_loaded = 1;
  favs_ver++;
  nfavs = 0;
  for (char *ln = text, *nl; ln && *ln && nfavs < FAV_MAX; ln = nl) {
    if ((nl = strchr(ln, '\n'))) *nl++ = 0;
    ln[strcspn(ln, "\r")] = 0;
    char *p[7] = {0};
    int n = 0;
    for (char *t = ln; n < 7; ) { p[n++] = t; char *tab = strchr(t, '\t'); if (!tab) break; *tab = 0; t = tab + 1; }
    if (n < 7) continue;
    Fav *v = &favs[nfavs];
    memset(v, 0, sizeof *v);
    v->kind = atoi(p[0]) == FAV_COMIC ? FAV_COMIC : FAV_VIDEO;
    snprintf(v->site, sizeof v->site, "%s", p[1]);
    snprintf(v->title, sizeof v->title, "%s", p[2]);
    snprintf(v->page, sizeof v->page, "%s", p[3]);
    snprintf(v->preview, sizeof v->preview, "%s", p[4]);
    snprintf(v->extra, sizeof v->extra, "%s", p[5]);
    v->length = atoi(p[6]);
    // (checked once, here: one AI-made by its title, kept from before that was checked, is left out;
    //  new ones come from posts already checked)
    if (v->page[0] && !lv_ai_made(v->title)) nfavs++;
  }
  return 1;
}
static void favs_load(void) {
  char *t = kept_text(DATA "/favorites.tsv");
  if (!favs_read(t)) { unread(DATA "/favorites.tsv", 1); favs_loaded = 1; } // (what's there isn't to be written over)
  free(t);
}
static void favs_save(void) {
  favs_ver++;
  MemF f = {0};
  for (int k = 0; k < nfavs; k++) {
    Fav *v = &favs[k];
    fav_clean(v->title); fav_clean(v->site); fav_clean(v->page); fav_clean(v->preview); fav_clean(v->extra);
    mf_printf(&f, "%d\t%s\t%s\t%s\t%s\t%s\t%d\n", v->kind, v->site, v->title, v->page, v->preview, v->extra, v->length);
  }
  file_save(DATA "/favorites.tsv", &f);
}
static int fav_find(int kind, const char *page) {
  if (!favs_loaded) favs_load();
  // (the full view asks for the same post's page several times a frame: the last answer kept until
  //  the favourites change or another page is asked about)
  static char m_page[600]; static int m_kind = -1, m_ans; static unsigned m_ver = ~0u;
  if (kind == m_kind && m_ver == favs_ver && !strcmp(page, m_page)) return m_ans; // (one compare, not one per favourite)
  snprintf(m_page, sizeof m_page, "%s", page); m_kind = kind; m_ver = favs_ver;
  for (int k = 0; k < nfavs; k++) if (favs[k].kind == kind && !strcmp(favs[k].page, page)) return m_ans = k;
  return m_ans = -1;
}
static void fav_pics_shift(int at, int by); // (their pictures are kept by their places in the list)
static void fav_remove(int k) {
  if (k < 0 || k >= nfavs) return;
  fav_pics_shift(k, -1);
  memmove(&favs[k], &favs[k + 1], (nfavs - k - 1) * sizeof *favs);
  nfavs--; favs_ver++;
  favs_save();
}
// (newest first)
static Fav *fav_add(void) {
  if (!favs_loaded) favs_load();
  if (!favs_room(nfavs + 1)) { sfx_nope(); say(nfavs >= FAV_MAX ? "Two thousand favourites at most" : "Not enough memory for another"); return NULL; }
  fav_pics_shift(0, 1);
  memmove(&favs[1], &favs[0], nfavs * sizeof *favs);
  nfavs++; favs_ver++;
  memset(&favs[0], 0, sizeof *favs);
  return &favs[0];
}
// A video of the Browser's: in or out of the favourites. 1 now in.
// (a favourite added: a burst of small hearts from where it was tapped, a big one popping in the middle)
static unsigned fav_pop_at; static float fav_pop_x, fav_pop_y;
static void fav_pop_start(void) { fav_pop_at = now_at(); fav_pop_x = in.tap ? in.tap_x : W / 2; fav_pop_y = in.tap ? in.tap_y : H / 2; }
static void fav_pop_draw(void) {
  if (!fav_pop_at) return;
  const float p = run(fav_pop_at, 44);
  if (p >= 1) { fav_pop_at = 0; return; }
  SOFT(1);
  pop_ring_at(fav_pop_at, fav_pop_x, fav_pop_y, 16, ACC);
  { // (the big one: up past its size and back, then away upwards)
    const float up = cv_back(cv_part(p, 0, 0.4f)), gone = cv_in2(cv_part(p, 0.6f, 1));
    heart(fav_pop_x, fav_pop_y - 14 * gone, 14 * up * (1 - 0.3f * gone), with_alpha(ACC, (int)(255 * (1 - gone))));
  }
  for (int k = 0; k < 9; k++) { // (the small ones: each its own way and speed, slowing down, then falling a little)
    static const signed char FAR[9] = {54, 40, 62, 46, 58, 38, 60, 44, 50};
    const float q = cv_part(p, 0.06f + (k % 3) * 0.04f, 0.9f + (k % 2) * 0.1f), an = k * 0.698f + 0.3f, d = 12 + cv_out3(q) * FAR[k];
    if (q > 0 && q < 1) heart(fav_pop_x + cosf(an) * d, fav_pop_y + sinf(an) * d + 18 * q * q, 5.5f * (1 - 0.6f * q), with_alpha(mix_col(ACC, TEXT, (k & 1) * 0.4f), (int)(230 * (1 - cv_in2(q)))));
  }
}
static int fav_toggle_video(const LvPost *p, int site) {
  int k = fav_find(FAV_VIDEO, p->page);
  if (k >= 0) { fav_remove(k); sfx(SFX_CLOSE); say("Taken out of Favourites"); return 0; }
  Fav *v = fav_add();
  if (!v) return 0;
  fav_pop_start();
  v->kind = FAV_VIDEO;
  snprintf(v->site, sizeof v->site, "%s", LV_SITES[site].name);
  // (a title: the site's words for it, else its tags)
  snprintf(v->title, sizeof v->title, "%.190s", p->tags);
  snprintf(v->page, sizeof v->page, "%s", p->page);
  snprintf(v->preview, sizeof v->preview, "%s", p->preview);
  // (the file itself, where it isn't found on the page each time: a booru's)
  snprintf(v->extra, sizeof v->extra, "%s", strcmp(p->file, p->page) && strlen(p->file) < sizeof v->extra ? p->file : "");
  v->length = p->duration;
  favs_save();
  sfx(SFX_DONE);
  say("In Favourites: Library › Videos › ♥");
  return 1;
}
static int fav_toggle_comic(const LvBook *b, int src) {
  int k = fav_find(FAV_COMIC, b->id);
  if (k >= 0) { fav_remove(k); sfx(SFX_CLOSE); say("Taken out of Favourites"); return 0; }
  Fav *v = fav_add();
  if (!v) return 0;
  fav_pop_start();
  v->kind = FAV_COMIC;
  snprintf(v->site, sizeof v->site, "%s", LV_MSRC[src >= 0 && src < MS_N ? src : 0].name);
  snprintf(v->title, sizeof v->title, "%s", b->title);
  snprintf(v->page, sizeof v->page, "%s", b->id);
  snprintf(v->preview, sizeof v->preview, "%s", b->cover);
  snprintf(v->extra, sizeof v->extra, "%s", b->token);
  v->length = b->pages;
  favs_save();
  sfx(SFX_DONE);
  say("In Favourites: Library › Comics › ♥");
  return 1;
}

// ---------- the screen ----------
static int fav_tab, fav_sel, fav_back = S_LIBRARY;
static float fav_scroll, fav_v; // (how far down; what's left of a flick)
// previews, made to the card's size: app/netpics.c fetches them
#define FAV_CW 216
#define FAV_CH 122
#define FAV_LEAST(h) ((h) * 3 / 4) // (a portrait video's card: at least as wide as this, for a card h high)
#define FAV_MOST(h) ((h) * 16 / 9)
#define FAV_BW 140
#define FAV_BH 200
typedef struct { char url[600]; int w, h, shape, slot, gen; } FavJob;
static FavJob fav_jobs[24];
static volatile int nfav_jobs;
static volatile int fav_gen = 1;
static struct { int slot, gen, h, iw, ih; LvPixels px; } fav_done[16];
static volatile int nfav_done; // (looked at without the lock: whether there's anything)
static pthread_mutex_t fvmx = PTHREAD_MUTEX_INITIALIZER;
static Tray fav_tray = {.fewer = 1};
static PicRef fav_pic[FAV_MAX];     // (each one's picture, there)
static signed char fav_ts[FAV_MAX]; // 0, 1 asked, 2 here, 3 failed
static int fav_next(PicAsk *a) { // (the last asked for first)
  int got = 0;
  pthread_mutex_lock(&fvmx);
  if (nfav_jobs && nfav_done < 8 && (a->url = strdup(fav_jobs[nfav_jobs - 1].url))) { // (none while eight wait to be taken)
    const FavJob *j = &fav_jobs[--nfav_jobs];
    a->w = j->w; a->h = j->h; a->a = j->slot; a->gen = j->gen; a->shape = j->shape; a->least = FAV_LEAST(j->h); a->most = FAV_MOST(j->h);
    got = 1;
  }
  pthread_mutex_unlock(&fvmx);
  return got;
}
static void fav_here(PicAsk *a, LvPixels *px) {
  pthread_mutex_lock(&fvmx);
  if (a->gen == fav_gen) {
    if (nfav_done < 16) { fav_done[nfav_done].slot = a->a; fav_done[nfav_done].gen = a->gen; fav_done[nfav_done].h = a->h; fav_done[nfav_done].iw = a->shape ? a->iw : 0; fav_done[nfav_done].ih = a->ih; fav_done[nfav_done].px = *px; nfav_done++; px->rgba = NULL; }
    else if (fav_ts[a->a] == 1) fav_ts[a->a] = 0; // (no room to hand it over: asked again later, not left loading for ever)
  }
  pthread_mutex_unlock(&fvmx);
  free(px->rgba);
}
static int fav_wanted(const PicAsk *a) { return a->gen == fav_gen; }
static const NetPics fav_pics = {.next = fav_next, .here = fav_here, .wanted = fav_wanted};
static void fav_drop_textures(void) {
  pthread_mutex_lock(&fvmx);
  fav_gen++;
  nfav_jobs = 0;
  for (int k = 0; k < nfav_done; k++) free(fav_done[k].px.rgba);
  nfav_done = 0;
  pthread_mutex_unlock(&fvmx);
  for (int k = 0; k < FAV_MAX; k++) { tray_let(&fav_tray, fav_pic[k]); fav_pic[k] = (PicRef){0}; fav_ts[k] = 0; }
}
// (one taken out of the list at `at`, by -1, or put in there, 1: those after it go along, and what was asked for by
//  its place is asked for again)
static void fav_pics_shift(int at, int by) {
  pthread_mutex_lock(&fvmx);
  fav_gen++;
  nfav_jobs = 0;
  for (int k = 0; k < nfav_done; k++) free(fav_done[k].px.rgba);
  nfav_done = 0;
  pthread_mutex_unlock(&fvmx);
  if (by < 0) tray_let(&fav_tray, fav_pic[at]);
  const int from = by < 0 ? at + 1 : at, n = FAV_MAX - 1 - at;
  memmove(&fav_pic[from + by], &fav_pic[from], n * sizeof *fav_pic); memmove(&fav_ts[from + by], &fav_ts[from], n * sizeof *fav_ts);
  const int empty = by < 0 ? FAV_MAX - 1 : at;
  fav_pic[empty] = (PicRef){0}; fav_ts[empty] = 0;
  for (int k = 0; k < FAV_MAX; k++) if (fav_ts[k] == 1) fav_ts[k] = 0;
}
// A video's shape, known once its preview's been seen (0: not yet, its card's a landscape one). Looked up anew for them
// all only when the list changes
static float fav_shape[FAV_MAX];
static unsigned fav_shape_ver; // (one more with each that's come to be known)
static float fav_aspect(int k) {
  static unsigned ver; static int any;
  if (!any || ver != favs_ver) { any = 1; ver = favs_ver; for (int j = 0; j < nfavs; j++) fav_shape[j] = favs[j].kind == FAV_VIDEO ? shape_of(favs[j].preview) : 0; fav_shape_ver++; }
  return k >= 0 && k < nfavs ? fav_shape[k] : 0;
}
// One's picture for a card of w x h, or NULL; asked for when it isn't here, or was made for a card of
// another size (Favourites, the video browser's row and the Library's each have their own)
static vita2d_texture *fav_tex(int k, int w, int h) {
  if (k < 0 || k >= nfavs) return NULL;
  vita2d_texture *t = tray_tex(&fav_tray, fav_pic[k]);
  if (fav_ts[k] == 2 && (!t || !pic_fits(&fav_tray.p[fav_pic[k].at], h))) fav_ts[k] = 0;
  if (fav_ts[k] || !favs[k].preview[0] || (fav_tray.full_at && frame_no - fav_tray.full_at < 30)) return t;
  if (!lock_now(&fvmx)) return t;
  if (nfav_jobs < 24) {
    FavJob *j = &fav_jobs[nfav_jobs++];
    snprintf(j->url, sizeof j->url, "%s", favs[k].preview);
    j->w = w; j->h = h; j->slot = k; j->gen = fav_gen; j->shape = favs[k].kind == FAV_VIDEO;
    fav_ts[k] = 1;
    np_wake(&fav_pics);
  }
  pthread_mutex_unlock(&fvmx);
  return t;
}
// (Favourites and the video browser left: the previews waiting dropped)
static void fav_drop_wants(void) {
  pthread_mutex_lock(&fvmx);
  for (int k = 0; k < nfav_jobs; k++) { int sl = fav_jobs[k].slot; if (sl >= 0 && sl < FAV_MAX && fav_ts[sl] == 1) fav_ts[sl] = 0; }
  nfav_jobs = 0;
  pthread_mutex_unlock(&fvmx);
}
static void fav_take(void) {
  if (!nfav_done || !lock_now(&fvmx)) return; // (nothing come: no lock)
  int n = nfav_done < 3 ? nfav_done : 3; // (three a frame: the scroll never waits)
  typeof(fav_done[0]) got[3];
  memcpy(got, fav_done, n * sizeof *got);
  memmove(fav_done, fav_done + n, (nfav_done - n) * sizeof *fav_done);
  nfav_done -= n;
  if (n && nfav_jobs) np_wake(&fav_pics); // (room again for more of them)
  pthread_mutex_unlock(&fvmx);
  for (int k = 0; k < n; k++) {
    int s = got[k].slot;
    if (got[k].gen == fav_gen && s >= 0 && s < FAV_MAX) {
      PicRef p = got[k].px.rgba ? tray_keep(&fav_tray, &got[k].px, got[k].h) : (PicRef){0};
      if (p.id) { tray_let(&fav_tray, fav_pic[s]); fav_pic[s] = p; }
      fav_ts[s] = p.id ? 2 : got[k].px.rgba ? 0 : 3;
      if (got[k].iw > 0 && s < nfavs && !fav_aspect(s)) { fav_shape[s] = (float)got[k].iw / got[k].ih; shape_seen(favs[s].preview, fav_shape[s]); fav_shape_ver++; }
    }
    free(got[k].px.rgba);
  }
}
static float bar_busy(void) {
  if (msave_on && msave_total > 0) return fminf(1, msave_done / (float)msave_total);
  if (conv_on) return 2;
  if (saving) return ndl && dls[0].total > 0 ? fminf(1, (float)dls[0].have / (float)dls[0].total) : 2;
  return -1;
}
static void fav_thread_start(void) {
  static int on;
  if (on) return;
  on = 1;
  lv_net_warm(); // (on a thread of its own; the rest on the worker that fetches)
  np_start(&fav_pics);
}
static int fav_list(int tab, int *out);
static void fav_play(int at, int offline);
// ---- the video browser's "Up next" row: the favourite videos (vbrowse.c) ----
// (the list made again only when the favourites change, not each frame)
static int upnext_list[FAV_MAX], nupnext;
static unsigned upnext_ver = ~0u;
static int upnext_n(void) {
  if (!favs_loaded) favs_load();
  if (upnext_ver != favs_ver) { upnext_ver = favs_ver; nupnext = fav_list(0, upnext_list); }
  return nupnext;
}
static int upnext_at(int j) { int m = upnext_n(); return j >= 0 && j < m ? upnext_list[j] : -1; }
// (how wide each card of the row is, and where it begins)
static int upnext_w(int j) { const int k = upnext_at(j); return k < 0 ? VB_CW : card_w(VB_CH, fav_aspect(k), VB_NARROW, VB_CW); }
static float upnext_at_x(int j) {
  static float x[FAV_MAX + 1];
  static unsigned ver = ~0u, shape = ~0u;
  const int n = upnext_n();
  fav_aspect(0);
  if (ver != favs_ver || shape != fav_shape_ver) { ver = favs_ver; shape = fav_shape_ver; x[0] = 0; for (int k = 0; k < n; k++) x[k + 1] = x[k] + upnext_w(k) + 12; }
  return x[j < 0 ? 0 : j > n ? n : j];
}
static vita2d_texture *upnext_tex(int j, int w, int h) {
  int k = upnext_at(j);
  if (k < 0) return NULL;
  fav_thread_start();
  return fav_tex(k, w, h);
}
static int upnext_state(int j) { int k = upnext_at(j); return k < 0 ? 3 : fav_ts[k]; }
static const char *upnext_title(int j) { int k = upnext_at(j); return k < 0 ? "" : favs[k].title; }
static int upnext_len(int j) { int k = upnext_at(j); return k < 0 ? 0 : favs[k].length; }
static void upnext_play(int j) { int k = upnext_at(j); if (k < 0) return; fav_play(k, 0); }
static void upnext_take(void) { fav_take(); }
// ---- their cards, on whichever page: whose is whose, and whose picture is the one in the full view ----
static uintptr_t fav_key(int k) { return addr_key(favs[k].page); } // (its own, wherever it is in the list)
static Pic *fav_card_pic(int k) { return tray_find(&fav_tray, fav_pic[k]); }
static uintptr_t upnext_key(int j) { const int k = upnext_at(j); return k < 0 ? 0 : fav_key(k); }
static Pic *upnext_pic(int j) { const int k = upnext_at(j); return k < 0 ? NULL : fav_card_pic(k); }
static int upnext_is(int j, const char *page) { const int k = upnext_at(j); return k >= 0 && page && !strcmp(favs[k].page, page); }
// (the favourite that a post of the full view's list is, or -1)
static int fav_of_post(int k) {
  if (k < 0 || k >= nposts || !posts[k].page || !favs) return -1;
  const long long at = posts[k].id - 1000000; // (as fav_play gave it)
  return at >= 0 && at < nfavs && !strcmp(favs[at].page, posts[k].page) ? (int)at : fav_find(FAV_VIDEO, posts[k].page);
}
static vita2d_texture *fav_cover(const char *page) { const int f = fav_find(FAV_COMIC, page); return f < 0 ? NULL : tray_tex(&fav_tray, fav_pic[f]); }
static vita2d_texture *fav_pic_of(int k) { const int f = fav_of_post(k); return f < 0 ? NULL : tray_tex(&fav_tray, fav_pic[f]); }
static int fav_flies(int f) { return wfly.phase && wv_back == screen && fav_of_post(wv) == f; } // (asked by the page being drawn)
static void favs_open(int tab) {
  if (!favs_loaded) favs_load();
  fav_drop_textures();
  fav_tab = tab; fav_sel = 0; fav_scroll = fav_v = 0;
  fav_back = screen == S_FAVS ? fav_back : screen;
  fav_thread_start();
  screen = S_FAVS;
}
// (the favourites of the tab, in order: their places in favs)
static int fav_list(int tab, int *out) {
  int m = 0;
  for (int k = 0; k < nfavs; k++) if (favs[k].kind == (tab ? FAV_COMIC : FAV_VIDEO)) out[m++] = k;
  return m;
}
static int site_named(const char *name) {
  for (int s = 0; s < LV_NSITES; s++) if (!strcmp(LV_SITES[s].name, name)) return s;
  return -1;
}
// A video favourite: every video favourite becomes the Browser's list (swipe for the next), and the
// full view opens on this one, played as it downloads.
static void fav_play(int at, int offline) {
  int list[FAV_MAX], m = fav_list(0, list);
  if (!m) return;
  web_start();
  pthread_mutex_lock(&wmx);
  wgen++;
  list_cancel = 1; // (a search still on its way isn't wanted: the Wi-Fi's the video's)
  wdone_drop();
  if (page_ready.ready) { lv_posts_free(page_ready.posts, page_ready.count); page_ready.ready = 0; page_ready.posts = NULL; }
  lv_posts_free(posts, nposts);
  posts = calloc(m + 1, sizeof *posts);
  signed char *ns = realloc((void *)wstate, m + 1);
  short *nso = realloc(wslot_of, (m + 1) * sizeof *nso);
  if (ns) wstate = ns;
  if (nso) wslot_of = nso;
  nposts = 0;
  int open_at = 0;
  for (int i = 0; posts && ns && nso && i < m; i++) {
    const Fav *v = &favs[list[i]];
    LvPost *p = &posts[nposts];
    int site = site_named(v->site);
    p->id = 1000000 + list[i];
    p->preview = strdup(v->preview); p->sample = strdup(v->preview);
    p->file = strdup(v->extra[0] ? v->extra : v->page);
    p->page = strdup(v->page); p->source = strdup(""); p->tags = strdup(v->title);
    snprintf(p->ext, sizeof p->ext, "mp4");
    p->width = 1280; p->height = 720; p->guess = 1; p->rating = LV_R_EXPLICIT; p->duration = v->length;
    p->site1 = site >= 0 ? site + 1 : 0;
    if (!p->preview || !p->sample || !p->file || !p->page || !p->source || !p->tags) { free(p->preview); free(p->sample); free(p->file); free(p->page); free(p->source); free(p->tags); memset(p, 0, sizeof *p); continue; }
    if (list[i] == at) open_at = nposts;
    wstate[nposts] = 0; wslot_of[nposts] = -1;
    nposts++;
  }
  grid_build(&wgrid, nposts, post_aspect);
  wend = 1; werr[0] = 0; wloading = 0; list_want = 0;
  big_cancel = 1;
  pthread_mutex_unlock(&wmx);
  web_clear_textures();
  if (!nposts) { sfx_nope(); say(NO_MEMORY); return; }
  wsel = open_at;
  web_view(open_at, screen == S_LIBRARY || screen == S_VIDEOS ? screen : S_FAVS);
  if (offline) wv_offline();
}
// A comic favourite: its book opens (the list holds it alone), as from the Comics tab.
static void fav_read(int at, int offline) {
  const Fav *v = &favs[at];
  int src = MS_MANGADEX;
  for (int k = 0; k < MS_N; k++) if (!strcmp(v->site, LV_MSRC[k].name)) src = k; // (by its name, as kept)
  lv_net_warm(); // (on a thread of its own; the rest on the worker that fetches)
  mg_start_thread();
  mg.src = src;
  mg_search_cancel();
  LvBook *b = calloc(1, sizeof *b);
  signed char *c = calloc(1, 1);
  if (!b || !c) { free(b); free(c); sfx_nope(); say(NO_MEMORY); return; }
  snprintf(b->id, sizeof b->id, "%s", v->page);
  snprintf(b->token, sizeof b->token, "%s", v->extra);
  snprintf(b->title, sizeof b->title, "%s", v->title);
  snprintf(b->cover, sizeof b->cover, "%s", v->preview);
  b->pages = v->length;
  mg.books = b; mg.cstate = c; mg.nbooks = 1; mg.more = 0;
  mg_book_back = S_FAVS;
  mg_open_book(0);
  if (offline) mg_offline_pending = 1;
}

// Two-way Favourites (drive.c): Drive's list folded in once it's here, with what changed here
// meanwhile (from any screen: the main loop calls it)
static int favs_sync_loud; // (asked for with the button: says how it went, even when nothing changed)
// (put together on a thread, four files read. st: 1 being done, 2 there: now, our list with Drive's in it; its: what's in Drive)
static struct { volatile int st; unsigned ver; char *now, *its; } fav_in;
static void *fav_in_main(void *arg) {
  (void)arg;
  if (lv_favs_merge(DRIVE_FAV_LOCAL, DRIVE_FAV_MERGED, DRIVE_FAV_START, DRIVE_FAV_NOW, NULL, NULL) == 0) { fav_in.now = file_text(DRIVE_FAV_NOW); fav_in.its = file_text(DRIVE_FAV_MERGED); }
  flag_set(fav_in.st, 2);
  return NULL;
}
static void favs_drive_take(void) {
  const int st = flag_get(drive_favs_state);
  if (st == 3) { if (favs_sync_loud) { sfx(SFX_ERROR); say(drive_favs_msg); } drive_favs_state = 0; favs_sync_loud = 0; return; }
  if (st != 2) return;
  if (!fav_in.st) {
    if (!saver_idle()) return; // (a newer list still being written: once it's on the card)
    if (!favs_loaded) favs_load();
    fav_in.ver = favs_ver; fav_in.st = 1;
    if (!aside(fav_in_main, NULL, 48)) fav_in_main(NULL);
    return;
  }
  if (flag_get(fav_in.st) != 2) return;
  char *now = fav_in.now, *its = fav_in.its;
  fav_in.now = fav_in.its = NULL; fav_in.st = 0;
  if (now && its && fav_in.ver != favs_ver) { free(now); free(its); return; } // (one taken in or out here meanwhile: again, with that)
  drive_favs_state = 0;
  MemF list = {.s = now && its ? strdup(now) : NULL};
  if (!list.s || !favs_read(now)) { free(list.s); free(now); free(its); if (favs_sync_loud) say("The favourites couldn't be put together"); }
  else {
    // (our list first, then what's in Drive, next time's base: with only that one on the card, what's new from Drive
    //  would count as taken out here)
    free(now);
    file_save(DRIVE_FAV_LOCAL, &list);
    file_save(DRIVE_FAV_BASE, &(MemF){.s = its});
    fav_drop_textures();
    char m[120];
    int ad = drive_favs_added, rm = drive_favs_removed;
    if (ad || rm) { snprintf(m, sizeof m, "Favourites from Drive: %d new, %d taken out", ad, rm); ev_notice("heart", ACC, "%s", m); }
    else if (favs_sync_loud) say("Favourites: the same as in Drive");
  }
  favs_sync_loud = 0;
}
// (its grid: the videos' cards, or the comics')
#define FAV_TOP 64
#define FAV_PAD 14 // (the first row's ring clear of the header when it's lifted)
#define FAV_GAP 12
#define FAV_H(tab) ((tab) ? FAV_BH : FAV_CH)
#define FAV_ROW(tab) (FAV_H(tab) + 54)
// (the tab's list and where each lies: made again only when the favourites, a shape or the tab change. Every card's as
//  high as the others and as wide as its video's shape; what's left of a row goes between them)
static int fv_list[FAV_MAX], fv_n;
static Grid fv_grid;
static void fav_lay(void) {
  static int tab = -1; static unsigned ver, shape;
  fav_aspect(0);
  if (tab == fav_tab && ver == favs_ver && shape == fav_shape_ver) return;
  tab = fav_tab; ver = favs_ver; shape = fav_shape_ver;
  fv_n = fav_list(tab, fv_list);
  if (!grid_room(&fv_grid, fv_n)) { fv_n = 0; tab = -1; return; }
  const int h = FAV_H(tab), room = W - 24;
  int row = 0;
  for (int k = 0; k < fv_n; row++) {
    const int from = k;
    int all = 0;
    for (; k < fv_n; k++) {
      const int w = tab ? FAV_BW : card_w(FAV_CH, fav_aspect(fv_list[k]), FAV_LEAST(FAV_CH), FAV_CW);
      if (k > from && all + FAV_GAP * (k - from) + w > room) break;
      fv_grid.r[k] = (Rect){0, row * FAV_ROW(tab), w, h}; fv_grid.row[k] = (short)row;
      all += w;
    }
    const float gap = k < fv_n && k - from > 1 ? fminf(2.5f * FAV_GAP, (float)(room - all) / (k - from - 1)) : FAV_GAP;
    float x = k < fv_n ? (W - all - gap * (k - from - 1)) / 2 : 12;
    if (tab) x = (W - (room + FAV_GAP) / (FAV_BW + FAV_GAP) * (FAV_BW + FAV_GAP) + FAV_GAP) / 2;
    for (int j = from; j < k; j++) { fv_grid.r[j].x = floorf(x); x += fv_grid.r[j].w + (tab ? FAV_GAP : gap); }
  }
  fv_grid.height = row * FAV_ROW(tab);
}
static void draw_favs(void) {
  fav_take();
  if (!favs_loaded) favs_load();
  if (!page_behind) { static unsigned last_in; if (fresh(&last_in) && drive_signed_in() && lv_net_online() && saver_idle()) drive_favs_sync(); } // (opened: Drive's asked)
  // (the background: the frame is cleared to it already)
  static Cards cards; static int cards_tab = -1;
  fav_lay();
  const Grid *g = &fv_grid;
  const int m = fv_n, *list = fv_list, comic = fav_tab == 1, ch = FAV_H(comic), rowh = FAV_ROW(comic), top = FAV_TOP, view = H - top - BAR;
  const float maxs = fmaxf(0, g->height + 76 - view); // (its last row clear of the buttons at the foot)
  if (fav_sel >= m) fav_sel = m ? m - 1 : 0;
  // moving: a finger, a flick after it, the D-pad (the chosen card's row glides into sight)
  static Glide glide;
  if (in.touching && in.down_y > top && in.down_y < H - BAR) { scroll_drag(&fav_scroll, -in.drag_dy, maxs); fav_v = 0; }
  if (in.flicked && in.down_y > top) fav_v = -in.fvy * 1.6f;
  if (!page_behind) in.pressed |= stick_dirs(); // (the left stick as the D-pad)
  const int was = fav_sel;
  if (in.pressed & SCE_CTRL_RIGHT) { if (fav_sel + 1 < m) fav_sel++; else sfx_bump(); }
  if (in.pressed & SCE_CTRL_LEFT) { if (fav_sel > 0) fav_sel--; else sfx_bump(); }
  if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) { const int to = grid_move(g, fav_sel, in.pressed & SCE_CTRL_DOWN ? 1 : -1); if (to != fav_sel) fav_sel = to; else sfx_bump(); }
  if (was != fav_sel) {
    sfx(SFX_TICK);
    glide_see(&glide, fav_scroll, fav_v, g->r[fav_sel].y, g->r[fav_sel].y + rowh + 66, view, maxs);
  }
  if (in.touching) glide.on = 0;
  if (!glide_run(&glide, &fav_scroll, &fav_v, maxs) && !in.touching) scroll_run(&fav_scroll, &fav_v, maxs);
  // the cards
  int act = -1;
  {
    const float at = floorf(fav_scroll + 0.5f);
    float fr_x = 0, fr_y = 0, fr_w = 0; int ring = 0;
    SCROLLED(0, at - fav_scroll);
    cards_begin(&cards, g->built, cards_tab != fav_tab);
    cards_tab = fav_tab;
    for (int i = grid_first(g, at - rowh + ch); i < m; i++) {
      const int k = list[i];
      const Fav *v = &favs[k];
      const float x = g->r[i].x, y = top + FAV_PAD + g->r[i].y - at;
      const int cw = (int)g->r[i].w;
      if (y > H) break;
      if (y + rowh < top) continue;
      vita2d_texture *t = fav_tex(k, cw + 2 * CARD_GROW, ch + 2 * CARD_GROW); // (with what more of it shows while it's lifted)
      CardAt go;
      Card *card = card_here(&cards, fav_key(k), x, y, cw, ch, fav_card_pic(k), 0, &go);
      if ((fav_flies(k) && fly_card(&wfly, wfly.id, x + go.dx, y + go.dy, cw, ch)) || (comic && fly_card(&bfly, fav_key(k), x + go.dx, y + go.dy, cw, ch))) { card->lift = (Spring){0, 0}; continue; }
      const int on = i == fav_sel && !in.touching;
      const float lu = spring(&card->lift, on, 0.42f, 0.78f, 0.004f), g = roundf(3 * cv_01(lu));
      GROUP(go.dx, go.dy, go.sc * sink(key_of(11, k, 6), touch_on(x, y, cw, ch + 40) && in.down_y > top && in.down_y < H - BAR), x + cw / 2.0f, y + ch / 2.0f, go.a);
      {
        SCROLLED(0, -3 * lu); // (the chosen one lifts a little, a soft shadow under it)
        if (lu > 0.01f) rrect_round(x - g + 3, y - g + 9, cw + 2 * g - 6, ch + 2 * g, 10, RGBA(0, 0, 0, (int)(110 * cv_01(lu))));
        const float in_ = t ? pic_in(fav_card_pic(k)) : 0;
        if (in_ < 1 && (fav_ts[k] == 3 || !v->preview[0])) { rrect(x - g, y - g, cw + 2 * g, ch + 2 * g, 10, SURF); text_center(x + cw / 2, y + ch / 2, FAINT, 13, "No preview"); }
        else if (in_ < 1) { skeleton(x - g, y - g, cw + 2 * g, ch + 2 * g, 10); if (!t) spinner(x + cw / 2, y + ch / 2, 8); }
        if (t) draw_cover_lift(t, x - g, y - g, cw + 2 * g, ch + 2 * g, g / 3, on, RGBA(255, 255, 255, (int)(255 * in_)));
        char len[24] = "";
        if (!comic && v->length > 0) snprintf(len, sizeof len, v->length >= 3600 ? "%d:%02d:%02d" : "%d:%02d", v->length >= 3600 ? v->length / 3600 : v->length / 60, v->length >= 3600 ? v->length / 60 % 60 : v->length % 60, v->length % 60);
        if (comic && v->length > 0) snprintf(len, sizeof len, "%d p", v->length);
        if (len[0]) { int tw = text_w(12, len); rrect(x + cw - tw - 16, y + ch - 24, tw + 12, 18, 9, RGBA(0, 0, 0, 170)); text(x + cw - tw - 10, y + ch - 10, TEXT, 12, len); }
        heart(x + 16, y + 16, 6, ACC);
      }
      text_fit(x, y + ch + 20, TEXT, 14, v->title[0] ? v->title : v->page, cw);
      text_fit(x, y + ch + 38, FAINT, 12, v->site, cw);
      if (on) { ring = 1; fr_x = x - 3; fr_y = y - 6; fr_w = cw + 6; }
      if (hit((int)x, (int)y, cw, ch + 40) && in.tap_y > top && in.tap_y < H - BAR) { fav_sel = i; act = 0; }
    }
    cards_end(&cards);
    if (ring) focus_ring(fr_x, fr_y, fr_w, ch + 6);
  }
  if (!m) {
    decor_draw(comic ? DEC_SUIT : DEC_BIKINI, W - 120, H - BAR + 6, 280, 255);
    empty_mark("big_heart", W / 2, H / 2 - 100, ACC);
    text_center(W / 2, H / 2 - 20, DIM, 20, comic ? "No favourite comics yet" : "No favourite videos yet");
    text_center(W / 2, H / 2 + 12, FAINT, 15, comic ? "♥ Favorite on a comic keeps its link here, without downloading it" : "♥ Favorite on a long video keeps its link here, without downloading it");
  }
  web_fly_draw(); // (a picture on its way home from the full view: over the cards, under the bars)
  const float hu = wfly.phase == FLY_HOME ? cv_out2(run(wfly.at, 16)) : 1; // (back from the full view: the bars come in again)
  // the top: back, the title, the tabs
  int leave = 0, to_tab = fav_tab, sync = 0;
  {
    GROUP(0, -30 * (1 - hu), 1, 0, 0, hu);
    vita2d_draw_rectangle(0, 0, W, top, with_alpha(BG, 250));
    { GROUP(0, 0, sink(key_of(1, 10, 6), touch_on(10, 6, 48, 48)), 34, 30, 1); rrect(10, 10, 48, 40, 20, SURF2); icon("back", 34, 30, TEXT); }
    leave = hit(10, 6, 48, 48);
    heart(84, 30, 9, ACC);
    text(100, 38, TEXT, 22, "Favourites");
    static const char *tabs[2] = {"Videos", "Comics"};
    static const char *ticons[2] = {"film", "book"};
    const int segw = 300, tw2 = segw / 2, segx = W - segw - 14;
    rrect(segx, 10, segw, 40, 20, SURF2);
    static Slide lens;
    { SOFT(slide_to(&lens, segx + 3 + fav_tab * tw2, tw2 - 6)); glass(lens.l.x, 13, lens.r.x - lens.l.x, 34, 0); }
    for (int t = 0; t < 2; t++) {
      const unsigned c = mix_col(DIM, TEXT, on_off(key_of(29, t, 1), t == fav_tab));
      const int lw = text_w(16, tabs[t]) + 28, lx = segx + t * tw2 + (tw2 - lw) / 2;
      icon(ticons[t], lx + 10, 30, c);
      text(lx + 26, 36, c, 16, tabs[t]);
      if (hit(segx + t * tw2, 6, tw2, 48)) to_tab = t;
    }
    // with Drive (signed in): the button left of the tabs, or SELECT
    if (drive_signed_in()) {
      const int sx = segx - 54, busy = drive_favs_state == 1;
      GROUP(0, 0, sink(key_of(1, sx, 6), touch_on(sx, 6, 44, 48)), sx + 22, 30, 1);
      rrect(sx, 10, 44, 40, 20, SURF2);
      if (busy) spinner(sx + 22, 30, 9);
      else icon("refresh", sx + 22, 30, TEXT);
      text(sx - 8 - text_w(12, "SELECT"), 34, FAINT, 12, "SELECT");
      sync = hit(sx, 6, 44, 48) && !busy;
      if ((in.pressed & SCE_CTRL_SELECT) && !busy) sync = 1;
    }
  }
  // the chosen one's actions, along the foot, each with its button: open, available offline, remove
  const float fu = follow_from(key_of(29, 3, 1), 0, m > 0, 0.22f) * hu;
  if (fu > 0.01f) {
    foot_is(58);
    const char *lab[3] = {comic ? "✕  Read" : "✕  Play", "△  Make available offline", "□  Remove"};
    int w[3], all = 24;
    for (int b = 0; b < 3; b++) all += w[b] = text_w(16, lab[b]) + 48;
    const int by = H - BAR - 56;
    int bx = (W - all) / 2;
    GROUP(0, 70 * (1 - fu), 1, 0, 0, fu);
    rrect(bx - 8, by - 6, all + 16, 52, 26, with_alpha(SURF, 235));
    for (int b = 0; b < 3; b++) {
      GROUP(0, 0, sink(key_of(29, 10 + b, 1), touch_on(bx, by - 4, w[b], 48)), bx + w[b] / 2.0f, by + 20, 1);
      rrect(bx, by, w[b], 40, 20, b ? SURF2 : ACC);
      text(bx + 24, by + 26, b == 0 ? RGBA(20, 12, 16, 255) : b == 1 ? TEXT : ACC2, 16, lab[b]);
      if (m && hit(bx, by - 4, w[b], 48)) act = b;
      bx += w[b] + 12;
    }
  }
  book_fly_draw(); // (or a book's cover, back from its page)
  draw_bar();
  if (page_behind) return;
  if (in.pressed & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) to_tab = !fav_tab;
  if (to_tab != fav_tab) { fav_tab = to_tab; fav_sel = 0; fav_scroll = fav_v = 0; glide.on = 0; sfx(SFX_TAB); return; }
  if (sync) {
    if (drive_favs_sync() == 0) { favs_sync_loud = 1; sfx(SFX_OPEN); say("Favourites: in step with Drive…"); }
    else { sfx_nope(); say("Drive is busy: in a moment"); }
  }
  if (leave || (in.pressed & SCE_CTRL_CIRCLE)) { sfx(SFX_BACK); fav_drop_textures(); screen = fav_back; return; }
  if (!m) return;
  if (in.pressed & SCE_CTRL_CROSS) act = 0; else if (in.pressed & SCE_CTRL_TRIANGLE) act = 1; else if (in.pressed & SCE_CTRL_SQUARE) act = 2;
  const int k = list[fav_sel];
  if (act == 2) { fav_remove(k); sfx(SFX_DELETE); say("Taken out of Favourites"); }
  else if (act >= 0) { sfx(act ? SFX_OPEN : SFX_SELECT); if (comic) { const Rect r = on_screen(g->r[fav_sel].x, top + FAV_PAD + g->r[fav_sel].y - fav_scroll, g->r[fav_sel].w, ch); fav_read(k, act); if (screen == S_BOOK) book_fly(r, 0); } else fav_play(k, act); }
}
// ---- the Library's "Favorited" row (screens/library.c) ----
static unsigned frow_ver(void) { if (!favs_loaded) favs_load(); return favs_ver; }
// (mode: the Library's, 0 everything (videos, then comics), 2 clips, 4 episodes (a video by its
//  length, as the Library splits its own: is_episode_len), 3 comics; 1 pictures: none)
static int frow_list(int mode, int *out, int max) {
  if (!favs_loaded) favs_load();
  int m = 0;
  for (int pass = 0; pass < 2; pass++) {
    int kind = pass ? FAV_COMIC : FAV_VIDEO;
    if (((mode == 2 || mode == 4) && kind != FAV_VIDEO) || (mode == 3 && kind != FAV_COMIC) || mode == 1) continue;
    for (int k = 0; k < nfavs && m < max; k++) {
      if (favs[k].kind != kind) continue;
      if (mode == 2 && is_episode_len(favs[k].length)) continue;
      if (mode == 4 && !is_episode_len(favs[k].length)) continue;
      out[m++] = k;
    }
  }
  return m;
}
static vita2d_texture *frow_tex(int k, int w, int h) {
  if (k < 0 || k >= nfavs) return NULL;
  fav_thread_start();
  return fav_tex(k, w, h);
}
static int frow_state(int k) { return k >= 0 && k < nfavs && favs[k].preview[0] ? fav_ts[k] : 3; }
static int frow_is_video(int k) { return k >= 0 && k < nfavs && favs[k].kind == FAV_VIDEO; }
static int frow_len(int k) { return k >= 0 && k < nfavs ? favs[k].length : 0; }
static void frow_take(void) { fav_take(); }
static void frow_open(int k) {
  if (k < 0 || k >= nfavs) return;
  if (favs[k].kind == FAV_VIDEO) fav_play(k, 0);
  else { fav_read(k, 0); mg_book_back = S_LIBRARY; }
}
// The card of the one shown in the full view, in sight: here or in the Library's row, whichever page is up behind it
static void fav_bring(int k) {
  const int f = fav_of_post(k);
  if (f < 0) return;
  if (wv_back == S_FAVS) {
    fav_lay();
    for (int j = 0; j < fv_n; j++) if (fv_list[j] == f) fav_sel = j;
    const float y = fav_sel < fv_n ? fv_grid.r[fav_sel].y : 0;
    if (y < fav_scroll || y + FAV_ROW(fav_tab) > fav_scroll + H - FAV_TOP - BAR) fav_scroll = fmaxf(0, floorf(y - 40));
    fav_v = 0;
  } else if (wv_back == S_LIBRARY) {
    float x = 0, all = -12;
    for (int j = 0; j < nfrow; j++) all += frow_cw(frow[j]) + 12;
    for (int j = 0; j < nfrow; j++) {
      const float cw = frow_cw(frow[j]);
      if (frow[j] == f && (x < frow_x || x + cw > frow_x + LIB_AW)) frow_x = floorf(fmaxf(0, fminf(x - (LIB_AW - cw) / 2, all - LIB_AW)));
      x += cw + 12;
    }
    frow_v = 0;
    if (scroll > FROW_CH / 2) scroll = 0;
  }
}
static void frow_manage(int k) { favs_open(k >= 0 && k < nfavs && favs[k].kind == FAV_COMIC); fav_back = S_LIBRARY; }
