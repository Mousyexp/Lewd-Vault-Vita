#include <ctype.h>
// The Browser: boorus (booru.c) in the same grid as the Library, a full view, and saving into the
// vault. Compiled as part of main.c (one translation unit, so it shares the
// screens' helpers and the compiler can inline across both).
//
// Light on the card and the network: the grid loads the sites' small previews (150-360 px), the full
// view their samples (~850 px, made for screens), never the originals. A save keeps a JPEG sample
// as it is when it fits 1920 x 1088 (the most a Vita shows, zoomed), and otherwise makes a JPEG of
// it at that size; its thumbnail is a card-sized JPEG; its row is appended to index.csv.
//
// Threads: one reads result pages, one fetches the full view's sample (and what's likely next), one saves;
// the previews come from app/netpics.c. Everything they hand back carries the search's generation: a new search makes
// whatever is still on its way from the old one go to waste instead of into the new grid.
#include "../core/booru.h"
#include "../core/net.h"

#define MAX_POSTS 2000
#define BOX_LONG 1920
#define BOX_SHORT 1088

static const int RATING_NSFW[4] = {1, 4, 7, 9}; // general, sensitive, questionable, explicit (as Discover)
static const char *RATING_NAMES[4] = {"General", "Sensitive", "Questionable", "Explicit"};

static LvPost *posts;
static int nposts;
static volatile signed char *wstate; // per post: 0 nothing, 1 asked, 2 in the tray, 3 failed (the pictures' threads say so too, under wmx: a mere look elsewhere)
static short *wslot_of;     // per post: its picture in the tray (app/tray.c), or -1
static void web_gone(int p) {
  if (p >= nposts || !wstate || !wslot_of) return;
  if (wstate[p] >= 2) wstate[p] = 0;
  wslot_of[p] = -1;
}
static Tray web_tray = {.gone = web_gone};
static float post_aspect(int k) { return posts[k].width > 0 && posts[k].height > 0 ? (float)posts[k].width / posts[k].height : 0.75f; }
static float post_shape(int k) { return clamp_aspect(post_aspect(k)); } // (as its card shows it)
static int vsource_listed(int k), debrid_site(void); // (vbrowse.c)
static int debrid_usable(void), debrid_shown(void); static const char *debrid_service(void); static const char *debrid_label(unsigned *col); static float key_label(float x, float y, const char *l, unsigned col), key_label_w(const char *l); static void debrid_open(void), debrid_step(int look), draw_debrid(void), debrid_key_set(const char *got), tmdb_key_set(const char *got); static volatile int dk_again; // (debrid_ui.c)
static pthread_mutex_t wmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wcv = PTHREAD_COND_INITIALIZER;
static volatile int wgen = 1;
static volatile int list_cancel;
// (the full view's next picture, fetched ahead while it's looked at: its bytes, kept until it's shown)
static uint8_t *pf_raw; static size_t pf_n; static int pf_post = -1, pf_gen, pf_want = -1, pf_busy = -1;
static LvPixels pf_px; static int pf_w, pf_h, pf_mw, pf_mh; // (... and the picture made of them, for a box of pf_mw x pf_mh; pf_w x pf_h: the box to make it for)
static void pf_drop(void) { free(pf_raw); pf_raw = NULL; free(pf_px.rgba); pf_px.rgba = NULL; pf_post = -1; }
static void view_box(int video, int iw, int ih, int *w, int *h); // (viewopt.c)
// (its next one, holding wmx)
static void pf_ask(int k) { pf_want = k; view_box(0, posts[k].width, posts[k].height, &pf_w, &pf_h); pthread_cond_broadcast(&wcv); }
static uint8_t *pb_raw; static size_t pb_n; static int pb_post = -1, pb_gen; // (the one just left: swiping back is at once, not fetched again)
static volatile int pf_cancel; // (a new search: the one being fetched is dropped at once)
static volatile float pf_progress;
static int wpage, wend, wloading, list_want;
static char werr[160];
static int wwant[48]; static volatile int nwwant;
static volatile int wv; // (the post shown in the full view; netpics.c's threads look at it too)
static short wwant_h[48]; // (the height its card wants each at: card_pic_h)
// a page of results from the list thread, waiting to be added to the grid
static struct { volatile int ready; int page, count, may, left; LvPost *posts; char err[160]; } page_ready; // (may: couldn't be had, but might be a little later; left: some of its posts were left out)
static MoreAgain wmore;

enum { WD_PREVIEW, WD_SAMPLE, WD_SAVE };
typedef struct {
  int kind, post, gen, reads; // (reads: a save's, vault_bring_in)
  LvPixels px;
  LvAdded added; // (a save: what was written, for the loaded vault)
  LvNew nw;
  char name[96], cat[192], when[40];
  uint8_t *a, *b; // sample: its raw bytes; save: the file and its thumbnail
  size_t an, bn;
  int w, h, tw, th;
  char ext[8];
  char err[96];
  int cut, may; // (a video that broke off, most of it there; what went wrong may be over in a while)
  char why[96]; // (and what that was)
  int seq; // (which save: WSave's)
  int ah;  // (a preview: the height it was asked for at)
  int larger; // (and the site's larger one of it)
  int fine; // (a sample: made again for wfine, its ask; 0: the one to show)
  GifPlay *gif; // (a sample that's a GIF: made ready to play)
} WDone;
static WDone wdone[24];
static volatile int nwdone; // (looked at without the lock: whether there's anything)
// (each step of a save written to the card as it happens, in the Test build only: ux0:data/LWDV00001/save_trail.txt.
//  After a crash its last line says how far the save got. Started afresh with each save)
static int trail_frames;
// (both trails written by a thread of their own: the drawing thread only queues the line. Written in
//  place, each save's eight lines, each forced onto the card, and the frames after it, held the app up
//  a moment every save; a short clip going round again did the same each time. A full queue drops a
//  line, never waits.)
#define TRQ_N 64
static struct { char b[400]; short n; char video, fresh; } trq[TRQ_N];
static int trq_n, trq_on;
static pthread_mutex_t trq_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t trq_cv = PTHREAD_COND_INITIALIZER;
static void trail_write(int video, int fresh, const char *b, int n) {
  if (video) {
    SceIoStat st;
    int big = sceIoGetstat(DATA "/video_trail.txt", &st) >= 0 && st.st_size > 48 * 1024;
    SceUID f = sceIoOpen(DATA "/video_trail.txt", SCE_O_WRONLY | SCE_O_CREAT | (big ? SCE_O_TRUNC : SCE_O_APPEND), 0666);
    if (f >= 0) { sceIoWrite(f, b, n); sceIoClose(f); }
  } else {
    SceUID f = sceIoOpen(DATA "/save_trail.txt", SCE_O_WRONLY | SCE_O_CREAT | (fresh ? SCE_O_TRUNC : SCE_O_APPEND), 0666);
    if (f >= 0) { sceIoWrite(f, b, n); sceIoSyncByFd(f, 0); sceIoClose(f); } // (on the card for sure, even if the Vita itself goes down)
  }
}
static void *trq_main(void *a) {
  (void)a;
  pin_to_core(1);
  static struct { char b[400]; short n; char video, fresh; } out[TRQ_N];
  for (;;) {
    pthread_mutex_lock(&trq_mx);
    while (!trq_n) pthread_cond_wait(&trq_cv, &trq_mx);
    int n = trq_n;
    memcpy(out, trq, n * sizeof *trq);
    trq_n = 0;
    pthread_mutex_unlock(&trq_mx);
    for (int k = 0; k < n; k++) trail_write(out[k].video, out[k].fresh, out[k].b, out[k].n);
  }
  return NULL;
}
static void trail_put(int video, int fresh, const char *b, int n) {
  pthread_mutex_lock(&trq_mx);
  if (!trq_on) { pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 32 * 1024); trq_on = pthread_create(&t, &at, trq_main, NULL) == 0 ? 1 : -1; }
  if (trq_on != 1) { pthread_mutex_unlock(&trq_mx); trail_write(video, fresh, b, n); return; } // (no thread: as before)
  if (trq_n < TRQ_N) { memcpy(trq[trq_n].b, b, n); trq[trq_n].n = (short)n; trq[trq_n].video = (char)video; trq[trq_n].fresh = (char)fresh; trq_n++; }
  pthread_cond_signal(&trq_cv);
  pthread_mutex_unlock(&trq_mx);
}
static void save_trail(int fresh, const char *fmt, ...) {
#ifndef LV_DEBUG
  (void)fresh; (void)fmt; return; // (off in the app: only the Test build keeps the save trail)
#endif
  char b[240];
  struct tm l; lv_local_tm(time(NULL), &l);
  int n = snprintf(b, sizeof b, "%02d:%02d:%02d f%u ", l.tm_hour, l.tm_min, l.tm_sec, *(volatile unsigned *)&frame_no);
  va_list ap; va_start(ap, fmt); n += vsnprintf(b + n, sizeof b - n - 1, fmt, ap); va_end(ap);
  if (n > (int)sizeof b - 2) n = (int)sizeof b - 2;
  b[n++] = '\n';
  trail_put(0, fresh, b, n);
}

// (Test build: each video fetched, written to the card as it happens: ux0:data/LWDV00001/video_trail.txt, kept short)
static void vid_trail(const char *fmt, ...) {
#ifndef LV_DEBUG
  (void)fmt; return; // (off in the app, like the save trail: only the Test build keeps it)
#endif
  char b[400];
  struct tm l; lv_local_tm(time(NULL), &l);
  int n = snprintf(b, sizeof b, "%02d:%02d:%02d f%u ", l.tm_hour, l.tm_min, l.tm_sec, *(volatile unsigned *)&frame_no);
  va_list ap; va_start(ap, fmt); n += vsnprintf(b + n, sizeof b - n - 1, fmt, ap); va_end(ap);
  if (n > (int)sizeof b - 2) n = (int)sizeof b - 2;
  b[n++] = '\n';
  trail_put(1, 0, b, n);
}
// A downloaded "video" that's really one: an MP4's boxes or a WebM's header at its start, and more
// than a stub's size (a site that won't hand it over sends a page, or a tiny placeholder clip)
static int video_file_ok(int slot, long long least, char *why, size_t cap) {
  const char *path = lv_stream_path(slot);
  const long long size = lv_stream_size(slot) > 0 ? lv_stream_size(slot) : lv_stream_have(slot);
  uint8_t h[16] = {0};
  SceUID f = sceIoOpen(path, SCE_O_RDONLY, 0);
  if (f < 0) { snprintf(why, cap, "The video wasn't written"); return 0; }
  int n = lv_stream_read(slot, f, 0, h, sizeof h);
  sceIoClose(f);
  int mp4 = n >= 8 && (!memcmp(h + 4, "ftyp", 4) || !memcmp(h + 4, "moov", 4) || !memcmp(h + 4, "mdat", 4) || !memcmp(h + 4, "free", 4) || !memcmp(h + 4, "wide", 4) || !memcmp(h + 4, "skip", 4));
  int webm = n >= 4 && h[0] == 0x1A && h[1] == 0x45 && h[2] == 0xDF && h[3] == 0xA3;
  vid_trail("  file %s: %lld bytes, starts %02x%02x%02x%02x %02x%02x%02x%02x (%s)", path, size, h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7], mp4 ? "mp4" : webm ? "webm" : "not a video");
  if (!mp4 && !webm && !lv_stream_pieces(slot)) { snprintf(why, cap, "The site sent a page, not the video"); return 0; } // (one in pieces has been looked at as they came)
  if (size < least) { snprintf(why, cap, "The site sent only a stub of the video"); return 0; }
  return 1;
}

// the full view's job: a sample to fetch (or one made again at another size, from the copy of its bytes in raw)
static struct { int post, gen, site, w, h, fine; uint8_t *raw; size_t rawn; } big_job = {.post = -1, .site = -1}; // (w x h: made to fit in it; fine: wfine's ask, from the bytes in raw)
// the search a page is for, copied when asked (the settings may change while it loads)
static struct { int site, ratings, sort, span; char q[128], key[200], hidden[512]; } job_q;
static int saving;
static volatile int save_inflight;
// (a save's own job, on a thread of its own (save_main): the post copied when asked, so moving on, swiping
//  or a new search neither replaces it nor cancels it, nor waits for it; only the Saves pane's ✕ stops it.
//  Those asked for while one goes wait their turn)
typedef struct { int pending, seq, post, gen, full, site, nsfw, stars, notags; unsigned which; LvPost p; uint8_t *raw; size_t rawn; char cat[192], own[512]; vita2d_texture *thumb; } WSave;
static WSave save_job, saveq[16];
static int nsaveq, save_seq; // (save_seq: the one going, or the last that did)
static char save_key[600]; // (which post is being saved: wres_key's)
static volatile float save_progress;
static char sw_own[512]; // (your own tags for the next save, picked in the save page: before the site's)
static volatile int save_cancel;
static const char *save_category(void);
static const char *save_category_for(int site);

// ---------- what's kept: recent searches, bookmarks, hidden tags, account keys ----------
// (ux0:data/LWDV00001/web_recent.txt and web_marks.txt: "#<how many sites are built in>", then "<site>\t<search>" a line; web_hidden.txt:
// the hidden tags on one line; web_keys.txt: "<site name>\t<user id> <api key>" a line)
typedef struct { int site; char q[128]; } WSearch;
static WSearch wrecent[10], wmarks[30];
static int nwrecent, nwmarks, wlists_loaded;
static char whidden[512];
static char wkeys[LV_MAX_SITES][200]; // (per site)
static char wkey_user[80];
static int wkey_ask;
static int wlist_base = 33; // (how many sites were built in for a list that doesn't say)
static void wlist_load(const char *path, WSearch *a, int cap, int *n) {
  int base = wlist_base;
  *n = 0;
  Lines f = kept_lines(path);
  char ln[200];
  while (*n < cap && line_next(&f, ln, sizeof ln)) {
    ln[strcspn(ln, "\r\n")] = 0;
    if (ln[0] == '#' && atoi(ln + 1) > 0) base = atoi(ln + 1);
    char *t = strchr(ln, '\t');
    if (!t) continue;
    *t = 0;
    int s = atoi(ln);
    if (s >= base && base < LV_NBUILTIN) s += LV_NBUILTIN - base; // (one of your own: after the built-in ones, however many there are now)
    if (s < 0 || s >= LV_NSITES) continue;
    a[*n].site = s;
    snprintf(a[*n].q, sizeof a[*n].q, "%s", t + 1);
    (*n)++;
  }
  lines_end(&f);
}
static void wlist_save(const char *path, const WSearch *a, int n) { // (each search: written by the saver thread)
  MemF f = {0};
  mf_printf(&f, "#%d\n", LV_NBUILTIN);
  for (int k = 0; k < n; k++) mf_printf(&f, "%d\t%s\n", a[k].site, a[k].q);
  file_save(path, &f);
}
static void hidden_save(void) {
  MemF f = {0};
  mf_printf(&f, "%s\n", whidden);
  file_save(DATA "/web_hidden.txt", &f);
}
static void wkeys_save(void) {
  MemF f = {0};
  for (int k = 0; k < LV_NSITES; k++) if (wkeys[k][0]) mf_printf(&f, "%s\t%s\n", LV_SITES[k].name, wkeys[k]);
  file_save(DATA "/web_keys.txt", &f);
}
static void wlists_load(void) {
  if (wlists_loaded) return;
  wlists_loaded = 1;
  wlist_load(DATA "/web_recent.txt", wrecent, 10, &nwrecent);
  wlist_load(DATA "/web_marks.txt", wmarks, 30, &nwmarks);
  Lines f = kept_lines(DATA "/web_hidden.txt");
  if (line_next(&f, whidden, sizeof whidden)) whidden[strcspn(whidden, "\r\n")] = 0;
  lines_end(&f);
  f = kept_lines(DATA "/web_keys.txt");
  char ln[300];
  while (line_next(&f, ln, sizeof ln)) {
    ln[strcspn(ln, "\r\n")] = 0;
    char *t = strchr(ln, '\t');
    if (!t) continue;
    *t = 0;
    for (int k = 0; k < LV_NSITES; k++) if (!strcmp(LV_SITES[k].name, ln)) snprintf(wkeys[k], sizeof wkeys[k], "%s", t + 1);
  }
  lines_end(&f);
}
static int wsearch_find(const WSearch *a, int n, int site, const char *q) {
  for (int k = 0; k < n; k++) if (a[k].site == site && !strcmp(a[k].q, q)) return k;
  return -1;
}
static void recent_add(int site, const char *q) {
  if (!q[0]) return;
  int k = wsearch_find(wrecent, nwrecent, site, q);
  if (k == 0) return;
  if (k < 0) k = nwrecent < 10 ? nwrecent++ : 9;
  memmove(&wrecent[1], &wrecent[0], k * sizeof *wrecent);
  wrecent[0].site = site;
  snprintf(wrecent[0].q, sizeof wrecent[0].q, "%s", q);
  wlist_save(DATA "/web_recent.txt", wrecent, nwrecent);
}
static void wsearch_drop(WSearch *a, int *n, int k, const char *path) {
  if (k < 0 || k >= *n) return;
  memmove(&a[k], &a[k + 1], (*n - k - 1) * sizeof *a);
  (*n)--;
  wlist_save(path, a, *n);
}
// a post with one of the hidden tags (a whole tag, any case)
static int has_hidden(const char *tags, const char *hidden) {
  const char *h = hidden;
  while (*h) {
    while (*h == ' ') h++;
    const char *e = h;
    while (*e && *e != ' ') e++;
    size_t n = (size_t)(e - h);
    for (const char *t = tags; n && *t;) {
      while (*t == ' ') t++;
      const char *te = t;
      while (*te && *te != ' ') te++;
      if ((size_t)(te - t) == n && !strncasecmp(t, h, n)) return 1;
      t = te;
    }
    h = e;
  }
  return 0;
}
static volatile float big_progress;
static volatile int big_cancel;
static volatile int web_started;

// the vault's sources, to show what's saved already (and not save it twice): a table of their hashes, found with a look or
// two (asked for every card on the screen, every frame)
static uint64_t *saved_tab;
static unsigned saved_mask, nsaved;
static int saved_vgen, saved_reads; // (the vault it was filled from, as it was)
static int saved_at(uint64_t h, unsigned *at) { // (1: it's there; at: where, or where it would go)
  unsigned k = (unsigned)(h ^ h >> 32) & saved_mask;
  while (saved_tab[k] && saved_tab[k] != h) k = (k + 1) & saved_mask;
  *at = k;
  return saved_tab[k] != 0;
}
static void saved_put(uint64_t h) {
  unsigned at;
  if (h && saved_tab && nsaved * 2 <= saved_mask && !saved_at(h, &at)) { saved_tab[at] = h; nsaved++; }
}
static void saved_build(void) {
  unsigned cap = 1024;
  while (cap < (unsigned)(vault.n + 512) * 2) cap *= 2;
  free(saved_tab);
  saved_tab = calloc(cap, sizeof *saved_tab); // (no room for it: no ✓ marks then, rather than a crash)
  saved_mask = cap - 1; nsaved = 0;
  saved_vgen = vgen; saved_reads = vault_reads;
  for (int i = 0; i < vault.n; i++) saved_put(vault.hot[i].src);
}
// (again once another vault was opened or something was deleted: what's gone can be saved again)
static void saved_look(void) { if (loaded_vault && (!saved_tab || saved_vgen != vgen || saved_reads != vault_reads || nsaved * 2 > saved_mask)) saved_build(); }
static int is_saved(const LvPost *p) {
  unsigned at;
  saved_look();
  return saved_tab && p->page[0] && saved_at(lv_hash64(p->page), &at);
}
static void saved_add(const char *src) { if (src && src[0]) saved_put(lv_hash64(src)); }

// ---------- the threads ----------

// The episode sites: each one's own page read before it's shown (lv_item_check: never-shown words,
// its MP4); the ones that fail, or don't answer, are left out. Stops when *gen moves on from gen.
// (each episode's answer kept for the session: the rows of the video browser overlap, and a page is
//  ~55 KB, slow to fetch again and again on the Vita's Wi-Fi)
#define ICHECK_N 512
static struct { unsigned long long h; signed char ok; char *file; LvPost p; } icheck[ICHECK_N]; // (file: what was found; p: what else its page said, where the list says nothing itself: page_says)
static pthread_mutex_t icmx = PTHREAD_MUTEX_INITIALIZER;
static unsigned long long page_hash(const char *s) { unsigned long long h = 1469598103934665603ull; while (*s) h = (h ^ (unsigned char)*s++) * 1099511628211ull; return h | 1; }
// (one item's check: its page read and looked through, or the answer kept from before. 1 keep, 0 not)
// HentaiMama: an episode's MP4: its page (for its players' number), its players asked for (a form
// posted, as its own page does), then its MP4 player's page, which names the files
static int hmama_video(LvHttp *h, const char *page, char *mp4, size_t cap, volatile int *cancel, const char **err) {
  uint8_t *b = NULL;
  size_t n = 0;
  char id[24] = "", body[64], embed[1000] = "", ref[600];
  int ok = lv_http_get(h, page, &b, &n, 3u << 20, cancel, NULL, err) == 200 && b && lv_hmama_post((char *)b, id, sizeof id) == 0;
  free(b); b = NULL;
  if (!ok) return -1;
  snprintf(body, sizeof body, "action=get_player_contents&a=%s", id);
  snprintf(ref, sizeof ref, "Referer: %s", page);
  const char *hd[] = {"Content-Type: application/x-www-form-urlencoded", "X-Requested-With: XMLHttpRequest", ref, NULL};
  LvReq rq;
  memset(&rq, 0, sizeof rq);
  rq.method = "POST"; rq.headers = hd; rq.body = body; rq.body_len = strlen(body);
  ok = lv_http_req(h, "https://hentaimama.io/wp-admin/admin-ajax.php", &rq, &b, &n, 1u << 20, cancel, err) == 200 && b && lv_hmama_embed((char *)b, embed, sizeof embed) == 0;
  free(b); b = NULL;
  if (!ok) { if (err) *err = "The episode has no player"; return -1; }
  lv_http_set_referer(h, page);
  ok = lv_http_get(h, embed, &b, &n, 2u << 20, cancel, NULL, err) == 200 && b && lv_hmama_file((char *)b, mp4, cap) == 0;
  lv_http_set_referer(h, NULL);
  free(b);
  if (!ok && err) *err = "The episode has no file";
  return ok ? 0 : -1;
}
// JAVGG: the film's page has gone into its address with its number at the player that says where it is; where that doesn't
// know it any more, the page is read again: it may have another by now
static int javgg_video(LvHttp *h, const char *page, char *url, size_t cap, volatile int *cancel, const char **err) {
  char at[600], body[120];
  snprintf(at, sizeof at, "%s", page);
  for (int go = 0; go < 2; go++) {
    uint8_t *b = NULL;
    size_t n = 0;
    if (go) {
      char id[LV_JAVGG_ID] = "";
      at[strcspn(at, "#")] = 0;
      const int is = lv_http_get(h, at, &b, &n, 3u << 20, cancel, NULL, err) == 200 && b && lv_javgg_id((char *)b, id, sizeof id);
      free(b); b = NULL; n = 0;
      const char *const was = strchr(page, '#');
      if (!is || (was && !strcmp(was + 1, id))) break;
      snprintf(at + strlen(at), sizeof at - strlen(at), "#%s", id);
    }
    if (!lv_javgg_body(at, body, sizeof body)) continue;
    static const char *const hd[] = {"Content-Type: application/json", NULL};
    const LvReq rq = {.method = "POST", .headers = hd, .body = body, .body_len = strlen(body)};
    const int is = lv_http_req(h, LV_JAVGG_API, &rq, &b, &n, 256u << 10, cancel, err) == 200 && b && lv_javgg_file((char *)b, n, url, cap);
    free(b);
    if (is) return 0;
    if (cancel && *cancel) break;
  }
  if (!(cancel && *cancel)) *err = "The film isn't there any more";
  return -1;
}
// (those whose list says next to nothing of a post, or whose tags are on its own page: all of it is kept)
static int page_says(int kind) { return kind == BK_NOZOMI || kind == BK_KUSO || kind == BK_BOORUORG || kind == BK_CARDS; }
static int post_copy(const LvPost *s, LvPost *d);
// (what's known of it from before: 1 it passes, -1 it doesn't, 0 not looked at yet)
static int check_known(LvPost *q) {
  const unsigned long long ph = page_hash(q->page);
  const int slot = (int)(ph % ICHECK_N);
  int r = 0;
  pthread_mutex_lock(&icmx);
  if (icheck[slot].h == ph) {
    r = icheck[slot].ok ? 1 : -1;
    LvPost whole;
    if (r > 0 && icheck[slot].p.page) { if (post_copy(&icheck[slot].p, &whole)) { lv_post_let(q); *q = whole; } else r = 0; }
    else if (r > 0 && icheck[slot].file) { char *f = strdup(icheck[slot].file); if (f) { free(q->file); q->file = f; } else r = 0; }
  }
  pthread_mutex_unlock(&icmx);
  return r;
}
// Redgifs answers whoever has a token of its own, which anyone's given: asked for once, and again when it has run out
static int rgifs_token(LvHttp *h, int anew, volatile int *cancel) {
  static volatile int had;
  if (flag_get(had) && !anew) return 1;
  uint8_t *b = NULL;
  size_t n = 0;
  char t[1100];
  const char *err = NULL;
  if (anew) lv_http_set_bearer(NULL, NULL);
  const int ok = lv_http_get(h, LV_RGIFS_TOKEN, &b, &n, 64 * 1024, cancel, NULL, &err) == 200 && b && lv_rgifs_token((char *)b, n, t, sizeof t) == 0;
  free(b);
  if (ok) { lv_http_set_bearer(LV_RGIFS_HOST, t); flag_set(had, 1); }
  return ok;
}
// The posts of a list, each one's own page read, up to four at a time over connections that are kept, and
// told about in the list's order: which pass is known of the first few long before the last is read.
typedef struct {
  LvMany *m;
  const LvSite *s;
  LvPost *p;
  int n;
  volatile int *gen; // (they're wanted as long as this is g)
  int g;
  signed char *ok;   // (one each: 1 passes, -1 doesn't, 0 not known yet)
  int next, seen;    // (asked for up to here, known up to here)
  volatile int off;
} Checks;
static int checks_begin(Checks *c, LvMany *m, const LvSite *s, LvPost *p, int n, volatile int *gen, int g) {
  *c = (Checks){m, s, p, n, gen, g, calloc((size_t)n + 1, 1), 0, 0, 0};
  return c->ok && m;
}
// How many, from the first, are known about: once that's more than before, or when it won't be any more.
// hold: no more are asked for, just now.
static int checks_more(Checks *c, int hold) {
  const int before = c->seen;
  for (;;) {
    if (*c->gen != c->g) c->off = 1;
    while (!hold && !c->off && c->next < c->n) {
      const int k = c->next;
      if (!c->ok[k]) c->ok[k] = (signed char)check_known(&c->p[k]);
      if (!c->ok[k]) {
        if (lv_many_room(c->m) <= 0) break;
        char ask[600];
        if (!lv_many_add(c->m, lv_page_ask(c->p[k].page, ask, sizeof ask), NULL, 2u << 20, &c->off, (void *)(intptr_t)k)) c->ok[k] = -1;
      }
      c->next++;
    }
    while (c->seen < c->n && c->ok[c->seen]) c->seen++;
    if (c->seen > before || !lv_many_running(c->m)) return c->seen;
    LvGot g;
    if (!lv_many_next(c->m, 100, &g)) continue;
    const int k = (int)(intptr_t)g.tag, ok = g.st == 200 && g.b && lv_item_check(c->s, &c->p[k], (char *)g.b);
    free(g.b);
    c->ok[k] = ok ? 1 : -1;
    // (kept only when the page answered: one that didn't may answer next time)
    if (g.st != 200) continue;
    const unsigned long long ph = page_hash(c->p[k].page);
    const int slot = (int)(ph % ICHECK_N);
    pthread_mutex_lock(&icmx);
    free(icheck[slot].file);
    lv_post_let(&icheck[slot].p);
    icheck[slot].h = ph; icheck[slot].ok = (signed char)ok; icheck[slot].file = ok ? strdup(c->p[k].file) : NULL;
    if (ok && page_says(c->s->kind) && !post_copy(&c->p[k], &icheck[slot].p)) icheck[slot].h = 0;
    pthread_mutex_unlock(&icmx);
  }
}
// (all of them: those that pass at the front, in their order, the rest freed)
static int check_items(LvMany *m, const LvSite *s, LvPost *p, int n, volatile int *gen, int g) {
  Checks c;
  if (checks_begin(&c, m, s, p, n, gen, g)) while (checks_more(&c, 0) < n && !c.off) {}
  c.off = 1;
  while (lv_many_running(m)) checks_more(&c, 1);
  int kept = 0;
  for (int k = 0; k < n; k++) { if (c.ok && c.ok[k] == 1 && *gen == g) p[kept++] = p[k]; else lv_post_let(&p[k]); }
  free(c.ok);
  return kept;
}
// (what a list's pictures are tagged with, where that's asked for by itself: booru.h, lv_list_asks. 0: it isn't to be had, and
//  the list isn't shown)
static int list_tags(LvMany *m, const LvSite *s, LvPost *p, int *n, volatile int *gen, int g) {
  enum { URL = 2000, MOST = 40 }; // (that many times: PornGifs' tag lists go back a few hundred GIFs at a time)
  char *u = malloc(4 * URL);
  volatile int off = 0;
  int ok = u && m, asked = 1;
  for (int k = 0; ok && asked && k < MOST; k++) {
    asked = 0;
    while (asked < 4 && lv_list_asks(s, p, *n, asked, u + asked * URL, URL) && lv_many_add(m, u + asked * URL, NULL, 2u << 20, &off, u + asked * URL)) asked++;
    for (LvGot got; lv_many_running(m); free(got.b)) {
      if (*gen != g) off = 1;
      if (!lv_many_next(m, 100, &got)) { got.b = NULL; continue; }
      const char *said = got.st == 200 ? (char *)got.b : got.st == 404 || got.st == 410 ? "" : NULL; // (gone: only that one's left out)
      ok = ok && !off && said && lv_list_hears(s, got.tag, p, n, said) == 0;
      off |= !ok;
    }
  }
  free(u);
  ok = ok && !asked;
  if (ok) lv_list_sift(s, p, n);
  return ok;
}

// A list asked for, and again by itself when what went wrong may be over in a moment: the site busy (429, 5xx), no
// answer, the line dropped; without Wi-Fi, once that's back. 1, 2, 3 and 4 s later, none of it more than 20 s in.
// (most: how many times again. on: it's still wanted. again: how many times so far, for the page to say so. rq: more than a plain GET, or NULL)
static int list_ask_n(int most, LvHttp *h, const char *url, const LvReq *rq, uint8_t **b, size_t *n, size_t max, volatile int *cancel, int (*on)(int g), int g, volatile int *again, const char **err) {
  const uint64_t t0 = sceKernelGetProcessTimeWide();
  *again = 0;
  for (int k = 1;; k++) {
    while (!lv_net_online() && on(g) && worker_run) sceKernelDelayThread(250000);
    *b = NULL; *n = 0;
    const int st = rq ? lv_http_req(h, url, rq, b, n, max, cancel, err) : lv_http_get(h, url, b, n, max, cancel, NULL, err);
    if (*b && lv_page_asks((const char *)*b)) { *err = "The site is asking for a browser check"; return 403; } // (whatever it's sent as)
    if (st == 200) load_took(LD_LIST, t0);
    if (st == 200 || !lv_http_passing(h) || k > most || !on(g) || sceKernelGetProcessTimeWide() - t0 > 20000000) return st;
    LOG("list: %d, again (%d): %s\n", st, k, url);
    *again = k;
    for (int w = 0; w < k * 10 && on(g) && !(cancel && *cancel); w++) sceKernelDelayThread(100000);
    if (!on(g)) return st;
    free(*b);
  }
}
static int list_ask(LvHttp *h, const char *url, const LvReq *rq, uint8_t **b, size_t *n, size_t max, volatile int *cancel, int (*on)(int g), int g, volatile int *again, const char **err) {
  return list_ask_n(4, h, url, rq, b, n, max, cancel, on, g, again, err);
}
static volatile int list_again; // (the search's: said under its ring)
static int list_on(int g) { return wgen == g; }
static void again_note(int k, float x, float y, int times) { // (k: whose; x < 0: in the middle)
  const float e = follow_from(key_of(9, k, 1), 0, times > 0, 0.2f);
  if (e < 0.01f) return;
  static const char m[] = "No answer yet: trying again\u2026";
  GROUP(0, 8 * (1 - e), 1, 0, 0, e);
  if (x < 0) text_center(W / 2, y, DIM, 14, m); else text((int)x, (int)y, DIM, 14, m);
}

static void *list_main(void *arg) {
  pin_to_core(2); // (off the drawing thread's core)
  LvHttp *h = lv_http_new();
  LvMany *m = lv_many_new(4);
  while (worker_run) {
    pthread_mutex_lock(&wmx);
    while (worker_run && !list_want) pthread_cond_wait(&wcv, &wmx);
    int page = list_want, gen = wgen, ratings = job_q.ratings;
    const int site = job_q.site;
    list_want = 0;
    list_cancel = 0;
    // (the site copied while held: the list of sites can change on the drawing thread)
    LvSite site_copy = LV_SITES[site < LV_NSITES ? site : 0];
    const LvSite *s = &site_copy;
    char q[128], key[200];
    snprintf(q, sizeof q, "%s", job_q.q);
    snprintf(key, sizeof key, "%s", job_q.key);
    int sort = job_q.sort, span = job_q.span;
    char hidden[512];
    snprintf(hidden, sizeof hidden, "%s", job_q.hidden);
    pthread_mutex_unlock(&wmx);
    if (!worker_run) break;
    uint8_t *b = NULL;
    size_t n = 0;
    const char *err = NULL;
    // e-shuushuu searches by a tag's number: the word looked up first
    char w[128] = "";
    if (s->kind == BK_ESHUU && sscanf(q, "%127s", w) == 1 && w[0] != '#' && w[0] != '-') {
      char tu[600], idq[24] = "";
      lv_esh_tag_url(s, w, tu, sizeof tu);
      if (lv_http_get(h, tu, &b, &n, 1u << 20, NULL, NULL, &err) == 200 && b) lv_esh_tag_id((char *)b, n, w, idq, sizeof idq);
      free(b); b = NULL; n = 0;
      snprintf(q, sizeof q, "%s", idq[0] ? idq : "#0"); // (no such tag: #0, which finds nothing)
    }
    char url[2048];
    lv_booru_url_ex(s, q, ratings, sort, span, key[0] ? key : NULL, page, url, sizeof url);
    if (s->kind == BK_RGIFS) rgifs_token(h, 0, &list_cancel);
    // (no address: the site has no more pages. An answer that can't be read, cut short on its way: once more)
    int st = 200, count = 0;
    LvPost *got = NULL;
    const unsigned was = lv_left_out();
    for (int k = 0; k < 2 && !got && st == 200 && gen == wgen; k++) {
      free(b); b = NULL; n = 0;
      if (url[0]) st = list_ask(h, url, NULL, &b, &n, 8 * 1024 * 1024, &list_cancel, list_on, gen, &list_again, &err);
      if (st == 401 && s->kind == BK_RGIFS && !k && rgifs_token(h, 1, &list_cancel)) { st = 200; continue; } // (its token had run out)
      if (!url[0]) { b = (uint8_t *)strdup(s->kind == BK_BOORUIO ? "{\"data\":[]}" : "[]"); n = b ? strlen((char *)b) : 0; }
      if (st == 200) got = lv_booru_parse(s, (const char *)b, n, ratings, &count);
    }
    const int came = count;
    if (got && lv_site_asks_more(s) && !list_tags(m, s, got, &count, &wgen, gen)) { lv_posts_free(got, count); got = NULL; count = 0; st = -1; err = "What its GIFs are tagged with didn't come"; }
    if (got && lv_site_checks_items(s)) count = check_items(m, s, got, count, &wgen, gen);
    // (the hidden tags: those posts never reach the grid)
    if (got && hidden[0]) {
      int kept = 0;
      for (int k = 0; k < count; k++) {
        if (has_hidden(got[k].tags, hidden)) { lv_post_let(&got[k]); continue; }
        got[kept++] = got[k];
      }
      // (a page all hidden still counts as a page: more come)
      count = kept;
    }
    if (got && count) pics_seen(site, got[0].preview);
    // handed over: only the drawing thread changes the list it draws (see web_take_results)
    pthread_mutex_lock(&wmx);
    if (gen == wgen && !page_ready.ready) {
      page_ready.ready = 1;
      page_ready.page = page;
      page_ready.posts = got;
      page_ready.count = count;
      page_ready.left = lv_left_out() != was || count < came;
      page_ready.may = st != 200 && lv_http_passing(h);
      page_ready.err[0] = 0;
      if (st != 200 || !got) {
        snprintf(page_ready.err, sizeof page_ready.err, "%s", st == 200 ? "The site's answer couldn't be read" : err && err[0] ? err : "No answer from the site");
        // (Cloudflare's "checking your browser" page: say so)
        if (b && lv_page_asks((const char *)b)) snprintf(page_ready.err, sizeof page_ready.err, "The site is asking for a browser check: try again later");
      }
      got = NULL;
    }
    pthread_mutex_unlock(&wmx);
    if (got) lv_posts_free(got, count);
    free(b);
  }
  lv_http_free(h);
  lv_many_free(m);
  return NULL;
}

// ----- the grid's previews: app/netpics.c fetches them -----
// (a preview that can't be had or read: the same picture's larger one, then its file, if that's a picture)
static int addr_moves(const char *u) { // (a video's)
  const char *q = u + strcspn(u, "?#");
  return q - u > 5 && (!strncasecmp(q - 4, ".mp4", 4) || !strncasecmp(q - 5, ".webm", 5) || !strncasecmp(q - 4, ".mkv", 4) || !strncasecmp(q - 4, ".zip", 4) || !strncasecmp(q - 4, ".swf", 4));
}
static const char *preview_addr(const LvPost *p, int alt) { const char *u = alt == 0 ? p->preview : alt == 1 ? p->sample : p->file; return u && !lv_file_asks(u) ? u : ""; }
static int preview_other(LvPost *p) {
  while (p->pv_alt < 2 && !lv_post_is_video(p)) {
    const char *u = preview_addr(p, ++p->pv_alt);
    if (strncmp(u, "http", 4) || addr_moves(u)) continue;
    int same = 0;
    for (int k = 0; k < p->pv_alt; k++) same |= !strcmp(preview_addr(p, k), u);
    if (!same) return 1;
  }
  return 0;
}
// A big card's: a preview is 150 to 360 pixels on most sites, and the largest layout stretched it to twice that. Once the
// screen's at rest and all of its cards have their small one, those it's too small for get the site's larger one: its
// middle size if it has one, else the sample (kept on the card, so the full view has it at once: pic_get). Two at a time:
// the small ones of what's scrolled to go first
static short wlarge[24], wlarge_h[24]; static int nwlarge; // (those wanted, and how high; under wmx)
static volatile int wlarge_on, wlarge_from, wlarge_to;     // (how many are on their way; the posts in sight)
static int post_gif(const LvPost *p) { return !strcmp(p->ext, "gif") || (!strcmp(p->ext, "webp") && tagged(p->tags, "animated")); } // (or a WebP that moves)
static const char *preview_larger(const LvPost *p) {       // (NULL: it hasn't one)
  if (p->mid) return p->mid;
  const char *u = p->sample;
  if (lv_post_is_video(p) || post_gif(p) || !u || strncmp(u, "http", 4) || addr_moves(u) || !p->preview || !strcmp(u, p->preview)) return NULL;
  return p->file && !strcmp(u, p->file) && !p->guess && (float)p->width * p->height > 3e6f ? NULL : u; // (no copy made for screens: not the whole scan)
}
static float web_soft(void) { return cfg.wsize == 3 ? 1.12f : 1.5f; } // (stretched by more than that, it's too small)
static int web_next(PicAsk *a) {
  int got = 0;
  pthread_mutex_lock(&wmx);
  // (none while 16 finished ones wait to be taken: np_wake as they are. Nor while a video is watched and still
  //  coming: it has the Wi-Fi to itself, but for its own preview)
  while (!got && nwwant && nwdone < 16 && !(screen == S_WEBVIEW && lv_net_watching && wwant[0] != wv)) {
    const int p = wwant[0], ah = wwant_h[0];
    memmove(wwant, wwant + 1, --nwwant * sizeof *wwant);
    memmove(wwant_h, wwant_h + 1, nwwant * sizeof *wwant_h);
    if (p >= nposts) continue;
    // (the larger one was had, and is on the card: straight to it)
    const char *big = posts[p].larger == 2 && !no_traces && posts[p].pv_h && ah > posts[p].pv_h * web_soft() ? preview_larger(&posts[p]) : NULL;
    // (the address copied whole: signed CDN links run past a fixed buffer, and cut short never loaded)
    if (!(a->url = strdup(big ? big : preview_addr(&posts[p], posts[p].pv_alt)))) { wstate[p] = 0; break; } // (asked again later)
    a->a = p; a->b = big ? 2 : 0; a->gen = wgen; a->h = ah; a->w = card_pic_w(ah, post_shape(p));
    a->shape = posts[p].guess || posts[p].width <= 0 || posts[p].height <= 0; // (its site doesn't say its size: its preview does, and may have bars at its sides to cut)
    got = 1;
  }
  while (!got && nwlarge && wlarge_on < 2 && nwdone < 16 && screen == S_WEB && !lv_net_watching) {
    const int p = wlarge[0], ah = wlarge_h[0];
    flag_set(nwlarge, nwlarge - 1);
    memmove(wlarge, wlarge + 1, (size_t)nwlarge * sizeof *wlarge);
    memmove(wlarge_h, wlarge_h + 1, (size_t)nwlarge * sizeof *wlarge_h);
    if (p >= nposts || posts[p].larger != 1) continue;
    const char *big = preview_larger(&posts[p]);
    if (!big) { flag_set(posts[p].larger, 3); continue; }
    if (!(a->url = strdup(big))) { flag_set(posts[p].larger, 0); break; }
    a->a = p; a->b = 1; a->gen = wgen; a->h = ah; a->w = card_pic_w(ah, post_shape(p)); a->cap = 2u << 20;
    a->shape = posts[p].guess != 0;
    flag_set(wlarge_on, wlarge_on + 1);
    got = 1;
  }
  pthread_mutex_unlock(&wmx);
  return got;
}
static int web_wanted(const PicAsk *a) { return a->gen == wgen && (a->b != 1 || (screen == S_WEB && a->a >= wlarge_from && a->a < wlarge_to)); }
static void web_here(PicAsk *a, LvPixels *px) {
  pthread_mutex_lock(&wmx);
  if (a->b == 1) flag_set(wlarge_on, wlarge_on - 1);
  if (a->gen == wgen && a->a < nposts) {
    LvPost *p = &posts[a->a];
    if (px->rgba && nwdone < 24) { WDone d; memset(&d, 0, sizeof d); d.kind = WD_PREVIEW; d.post = a->a; d.gen = a->gen; d.px = *px; d.ah = a->h; d.larger = a->b; if (a->shape && !a->b) { d.w = a->iw; d.h = a->ih; } wdone[nwdone++] = d; px->rgba = NULL; }
    else if (a->b == 1) flag_set(p->larger, px->rgba || !web_wanted(a) ? 0 : 3); // (no room for it now, or it was let go of: asked for again)
    else if (a->b) { flag_set(p->larger, 0); flag_set(wstate[a->a], 0); } // (gone from the card and not to be had now: the small one, then)
    else flag_set(wstate[a->a], px->rgba || preview_other(p) ? 0 : 3);
  }
  pthread_mutex_unlock(&wmx);
  free(px->rgba);
}
// (a search's first page on its way: where its pictures will come from is known from the last time)
static int web_warm(int me, char *url, size_t cap) {
  static int last[2] = {-1, -1};
  pthread_mutex_lock(&wmx);
  const int go = wloading && !nposts && last[me & 1] != wgen, site = job_q.site;
  if (go) last[me & 1] = wgen;
  pthread_mutex_unlock(&wmx);
  return go && pics_from(site, url, cap);
}
static const NetPics web_pics = {.next = web_next, .here = web_here, .wanted = web_wanted, .warm = web_warm};

static char *sdup0(const char *s) { return strdup(s ? s : ""); }
static void push_wdone_locked(WDone *d) {
  if (nwdone < 24) { wdone[nwdone++] = *d; return; }
  if (d->kind != WD_PREVIEW) {
    for (int k = 0; k < nwdone; k++) {
      if (wdone[k].kind == WD_PREVIEW) {
        if (wdone[k].gen == wgen && wdone[k].post >= 0 && wdone[k].post < nposts) wstate[wdone[k].post] = 0;
        free(wdone[k].px.rgba); free(wdone[k].a); free(wdone[k].b); gif_free(wdone[k].gif);
        memmove(wdone + k, wdone + k + 1, (nwdone - k - 1) * sizeof *wdone);
        wdone[nwdone - 1] = *d;
        return;
      }
    }
  }
  free(d->px.rgba); free(d->a); free(d->b); gif_free(d->gif);
  if (d->kind == WD_SAVE) { free((char *)d->nw.tags); free((char *)d->nw.source); }
}

// (another list's coming, wmx held: the pictures come for the last one let go. Never a save that's just been made: it's
//  on the card, and thrown away the app would think it still going, every save after it waiting for ever)
static void wdone_drop(void) {
  int keep = 0;
  for (int k = 0; k < nwdone; k++) {
    if (wdone[k].kind == WD_SAVE) wdone[keep++] = wdone[k];
    else { free(wdone[k].px.rgba); free(wdone[k].a); free(wdone[k].b); gif_free(wdone[k].gif); }
  }
  nwdone = keep;
  nwwant = 0;
}

// (all of it, or 0 and nothing, memory being short: one half copied would be fetched from nowhere, or saved without its tags)
static int post_copy(const LvPost *s, LvPost *d) {
  *d = *s;
  d->preview = sdup0(s->preview); d->sample = sdup0(s->sample); d->file = sdup0(s->file);
  d->page = sdup0(s->page); d->source = sdup0(s->source); d->tags = sdup0(s->tags);
  d->mid = s->mid ? strdup(s->mid) : NULL; d->clip = s->clip ? strdup(s->clip) : NULL; d->from = s->from ? strdup(s->from) : NULL; d->pv_h = 0; d->larger = 0; // (a card's own: its copy starts anew)
  if (d->preview && d->sample && d->file && d->page && d->source && d->tags) return 1;
  lv_post_let(d);
  return 0;
}

// (a post's file, where its address may be that of what says what it's called: that's read first)
static int file_get(LvHttp *h, const char *url, uint8_t **b, size_t *n, size_t max, volatile int *cancel, volatile float *progress, const char **err) {
  char real[1000];
  if (lv_file_asks(url)) {
    uint8_t *said = NULL; size_t sn = 0;
    const int st = lv_http_get(h, url, &said, &sn, 3u << 20, cancel, NULL, err), ok = st == 200 && said && !lv_file_find(url, (const char *)said, real, sizeof real);
    free(said);
    if (!ok) return st == 200 ? 404 : st;
    url = real;
  }
  return lv_http_get(h, url, b, n, max, cancel, progress, err);
}
// A save: the file as the Vita wants it, and a card-sized thumbnail.
static void prepare_save(LvHttp *h, const LvPost *p, uint8_t *raw, size_t rawn, WDone *d, int full) {
  int video = lv_post_is_video(p), gif = !strcmp(p->ext, "gif") || (post_gif(p) && lv_webp_moves(raw, rawn, &(int){0}, &(int){0}));
  int w = 0, hh = 0;
  if (!video && (!raw || !rawn)) {
    snprintf(d->err, sizeof d->err, "The picture didn't download");
    free(raw);
    return;
  }
  if (video || gif) {
    // as it is (the Vita can't make these smaller; a video straight from its file); the thumbnail
    // from the preview
    d->a = raw; d->an = rawn; raw = NULL;
    snprintf(d->ext, sizeof d->ext, "%s", p->ext[0] ? p->ext : (video ? "mp4" : "gif"));
    if (!p->guess) { d->w = p->width; d->h = p->height; } // (a guess isn't written down: what the file itself says is, or nothing)
    // (the one its card was made from, kept on the memory card; else asked for)
    for (int k = 0; k < 2 && p->preview && p->preview[0] && !d->b; k++) {
      uint8_t *b = NULL;
      size_t n = 0;
      if (k ? lv_http_get(h, p->preview, &b, &n, 4 * 1024 * 1024, &save_cancel, NULL, NULL) == 200 : pv_cache_get(p->preview, &b, &n)) d->b = saved_thumb(b, n, &d->bn, &d->tw, &d->th);
      free(b);
    }
    if (gif && !d->b) d->b = saved_thumb(d->a, d->an, &d->bn, &d->tw, &d->th); // (none to be had: its own first frame)
    return;
  }
  int landscape = lv_image_size(raw, rawn, &w, &hh) && w >= hh;
  int mw = landscape ? BOX_LONG : BOX_SHORT, mh = landscape ? BOX_SHORT : BOX_LONG;
  snprintf(d->ext, sizeof d->ext, "jpg");
  if (full) {
    // the original as it is, its own format (the PC opens it at its full size)
    d->a = raw; d->an = rawn; d->w = w; d->h = hh; raw = NULL;
    const char *ext = rawn > 12 && !memcmp(d->a, "\x89PNG", 4) ? "png" : rawn > 12 && !memcmp(d->a, "\xFF\xD8", 2) ? "jpg" : p->ext[0] ? p->ext : "jpg"; // (what it is: the list may not have said)
    snprintf(d->ext, sizeof d->ext, "%s", !strcmp(ext, "jpeg") ? "jpg" : ext);
  } else if (lv_jpeg_size(raw, rawn, &w, &hh) && w <= mw && hh <= mh) {
    // a JPEG that fits: kept byte for byte (no second compression)
    d->a = raw; d->an = rawn; d->w = w; d->h = hh; raw = NULL;
  } else {
    LvPixels px;
    if (lv_decode(raw, rawn, mw, mh, &px) != 0) { snprintf(d->err, sizeof d->err, "This picture can't be read"); free(raw); return; }
    d->a = lv_encode_jpeg(&px, 90, &d->an);
    d->w = px.w; d->h = px.h;
    free(px.rgba);
    if (!d->a) { snprintf(d->err, sizeof d->err, "This picture couldn't be made into a JPEG"); free(raw); return; }
  }
  // the thumbnail: the picture again, decoded straight to card size
  if (d->a && d->an) d->b = saved_thumb(d->a, d->an, &d->bn, &d->tw, &d->th);
  free(raw);
}

static int save_slot = -1; static SceUID save_fd = -1; // (a video save's file: its whole download, stream.c's; the save thread's alone)
static LvRemux *save_mp4; // (one that came in pieces: made an MP4 as it's written)
static int64_t save_pieces(void *u, int64_t at, uint8_t *b, int n) { (void)u; return lv_stream_read_packed(save_slot, save_fd, at, b, n); }
static int64_t save_size(void) { return save_mp4 ? lv_remux_size(save_mp4) : lv_stream_size(save_slot); }
static long save_tell(void *u, uint64_t at, uint8_t *b, size_t n) { // (its bytes: they aren't in order in that file)
  (void)u;
  if (save_mp4) return save_cancel ? -1 : lv_remux_read(save_mp4, (int64_t)at, b, (int)n);
  const long k = lv_stream_read(save_slot, save_fd, (int64_t)at, b, (int)n);
  return k || (int64_t)at >= lv_stream_size(save_slot) ? k : -1;
}

static long long room_ux0(void) { return free_room("ux0:"); }

// A video, as stream.c is asked for it: its file's address known, or named on its page (that page read
// first, its full tags checked, and its cookie sent with the file on the same connection). -2: it's never shown.
static const char *wres_key(const LvPost *p);
static LvDebridWait debrid_wait = {.most = 1800, .patient = 1}; // (the video being opened: the full view says how far it is)
// An address that was read from its page a moment ago, to look at how large the video is (episodes.c): kept for whoever opens
// it next, once (they run out), so that it doesn't start any later for it
static struct { char *page, *url; uint64_t at; } found_at[6];
static pthread_mutex_t found_mx = PTHREAD_MUTEX_INITIALIZER;
static void found_keep(const char *page, const char *url) {
  int k = 0;
  pthread_mutex_lock(&found_mx);
  for (int j = 1; j < COUNT(found_at); j++) if (found_at[j].at < found_at[k].at) k = j;
  free(found_at[k].page); free(found_at[k].url);
  found_at[k].page = strdup(page); found_at[k].url = strdup(url); found_at[k].at = sceKernelGetProcessTimeWide();
  pthread_mutex_unlock(&found_mx);
}
static int found_take(const char *page, char *url, size_t cap) {
  int is = 0;
  pthread_mutex_lock(&found_mx);
  for (int k = 0; k < COUNT(found_at) && !is; k++) {
    if (!found_at[k].page || !found_at[k].url || strcmp(found_at[k].page, page)) continue;
    is = sceKernelGetProcessTimeWide() - found_at[k].at < 120000000 && strlen(found_at[k].url) < cap;
    if (is) snprintf(url, cap, "%s", found_at[k].url);
    free(found_at[k].page); free(found_at[k].url);
    found_at[k].page = found_at[k].url = NULL; found_at[k].at = 0;
  }
  pthread_mutex_unlock(&found_mx);
  return is;
}
// (what a video is tagged with, where only its own page says so (Rule34.xyz): kept when that's read, taken by the drawing
//  thread for the one that's looked at or saved)
static struct { char *page, *tags; } ptags[6];
static int ptags_n;
static void page_tags_keep(int kind, const char *page, const char *html) {
  char *t = malloc(6000);
  if (t && lv_page_tags(kind, html, t, 6000) == 0) {
    pthread_mutex_lock(&found_mx);
    int k = 0;
    while (k < COUNT(ptags) && !(ptags[k].page && !strcmp(ptags[k].page, page))) k++;
    if (k == COUNT(ptags)) k = ptags_n++ % COUNT(ptags);
    free(ptags[k].page); free(ptags[k].tags);
    ptags[k].page = strdup(page); ptags[k].tags = strdup(t);
    pthread_mutex_unlock(&found_mx);
  }
  free(t);
}
static char *page_tags_of(const char *page) { // (malloc'd, or NULL)
  char *t = NULL;
  pthread_mutex_lock(&found_mx);
  for (int k = 0; k < COUNT(ptags) && !t; k++) if (ptags[k].page && ptags[k].tags && !strcmp(ptags[k].page, page)) t = strdup(ptags[k].tags);
  pthread_mutex_unlock(&found_mx);
  return t;
}
// Where the torrent the full view waits for is, in a line (stage: DW_...)
static void debrid_says(int stage, char *m, size_t cap) {
  const char *who = debrid_service();
  const LvDebridWait *w = &debrid_wait;
  const int kbs = w->kbs, left = w->left;
  if (w->lost) { snprintf(m, cap, "%s can't be reached: trying again\u2026", who); return; }
  if (stage != DW_FETCH) {
    snprintf(m, cap, stage == DW_FIND ? "Looking for people who share it\u2026" : stage == DW_QUEUE ? "In the queue of %s\u2026" : stage == DW_MOVE ? "All there: %s is putting it in place\u2026" : stage == DW_OPEN ? "Ready: opening it\u2026" : "Asking %s for it\u2026", who);
    return;
  }
  int n = snprintf(m, cap, "%d %%", w->percent);
  if (kbs >= 1000) n += snprintf(m + n, cap - (size_t)n, "  \u00b7  %d.%d MB/s", kbs / 1000, kbs / 100 % 10); else if (kbs > 0) n += snprintf(m + n, cap - (size_t)n, "  \u00b7  %d KB/s", kbs);
  if (left >= 3600) snprintf(m + n, cap - (size_t)n, "  \u00b7  about %d h %d min left", left / 3600, left / 60 % 60);
  else if (left >= 90) snprintf(m + n, cap - (size_t)n, "  \u00b7  about %d min left", (left + 30) / 60);
  else if (left >= 0) snprintf(m + n, cap - (size_t)n, "  \u00b7  about a minute left");
}
static int page_video(LvHttp *h, const char *page, char *url, size_t cap, volatile int *cancel, const char **err, void *u) {
  int kind = *(const int *)u, nev = 0;
  if (found_take(page, url, cap)) return 0;
  if (kind == BK_DEBRID) { // (by the account's own key)
    char key[LV_WHY] = "";
    pthread_mutex_lock(&wmx);
    for (int k = 0; k < LV_NBUILTIN; k++) if (LV_SITES[k].kind == BK_DEBRID) snprintf(key, sizeof key, "%s", wkeys[k]);
    pthread_mutex_unlock(&wmx);
    // (one its service hasn't got yet is waited for as long as it gets further; a save, with others behind it, two minutes)
    const int seen = cancel != &save_cancel;
    LvDebridWait less = {.most = 120}, *w = seen ? &debrid_wait : &less;
    if (seen) w->most = cfg.dwait > 0 ? cfg.dwait : 1800;
    w->only = cfg.donly;
    const int r = lv_debrid_link(h, key, page, url, cap, w, cancel, err);
    if (r == -1 && !(cancel && *cancel)) flag_set(dk_again, 1); // (is the account still good?)
    memset(key, 0, sizeof key);
    return r;
  }
  if (kind == BK_HMAMA) { if (hmama_video(h, page, url, cap, cancel, err) == 0) return 0; }
  else if (kind == BK_JAVGG) { if (javgg_video(h, page, url, cap, cancel, err) == 0) return 0; }
  else {
    uint8_t *b = NULL;
    size_t n = 0;
    char ask[600];
    int ok = lv_http_get(h, lv_page_ask(page, ask, sizeof ask), &b, &n, 3u << 20, cancel, NULL, err) == 200 && b && lv_page_video(kind, (char *)b, url, cap, &nev, 0) == 0;
    if (ok) page_tags_keep(kind, page, (char *)b);
    if (!ok && b && lv_page_asks((char *)b)) *err = "The site is asking for a browser check";
    free(b);
    if (ok) return 0;
  }
  if (nev) *err = "Not shown (its tags)";
  else if (!*err || !(*err)[0]) *err = "The video's page couldn't be read";
  return nev ? -2 : -1;
}
static int paged_kind(int kind) { return kind == BK_KVS || kind == BK_XV || kind == BK_HMOON || kind == BK_HMAMA || kind == BK_DEBRID || kind == BK_R34X || kind == BK_EPORN || kind == BK_JAVGG; }
static LvWant video_want(const LvPost *p, int *kind) {
  return (LvWant){.key = wres_key(p), .page = p->page, .file = p->file, .find = paged_kind(*kind) ? page_video : NULL, .u = kind, .other = lv_video_fallback, .ext = p->ext};
}

// The save's files, written here on the save thread: the vault is locked only while it's touched.
static long save_look(void *u, int64_t at, void *b, size_t n) { (void)u; return save_mp4 ? lv_remux_read(save_mp4, at, b, (int)n) : lv_stream_read(save_slot, save_fd, at, b, (int)n); } // (for its header)
static void write_save(const LvPost *post, WDone *d, unsigned which, const char *cat, int nsfw, int stars, int notags, int site_idx, const char *own) {
  int video = lv_post_is_video(post), gif = !strcmp(post->ext, "gif");
  const char *sname = (site_idx >= 0 && site_idx < LV_NSITES) ? LV_SITES[site_idx].name : "web";
  snprintf(d->name, sizeof d->name, "%s %lld.%s", sname, post->id, d->ext[0] ? d->ext : "jpg");
  snprintf(d->cat, sizeof d->cat, "%s", cat && cat[0] ? cat : sname);
  now_iso(d->when, sizeof d->when);
  int ri = post->rating == LV_R_EXPLICIT ? 3 : post->rating == LV_R_QUESTIONABLE ? 2 : post->rating == LV_R_SENSITIVE ? 1 : 0;
  char *const paged = !notags && post->tags && !post->tags[0] && post->page ? page_tags_of(post->page) : NULL; // (its list said none: its own page did)
  const char *ptags0 = (notags || !post->tags) ? "" : paged ? paged : post->tags;
  // (your own tags first: they're what shows and is searched first)
  char *both = own && own[0] ? malloc(strlen(own) + strlen(ptags0) + 2) : NULL;
  if (both) sprintf(both, "%s%s%s", own, ptags0[0] ? " " : "", ptags0);
  else if (own && own[0]) { snprintf(d->err, sizeof d->err, "Not enough memory to save it"); free(paged); return; }
  if (both) free(paged); else both = paged; // (whoever has them lets them go below)
  if (!strcmp(d->ext, "webp") && post_gif(post) && !tagged(both ? both : ptags0, "animated")) { // (what tells it from a still: vault_state.c, is_gif)
    const char *had = both ? both : ptags0;
    char *t = malloc(strlen(had) + 10);
    if (t) { sprintf(t, "%s%sanimated", had, had[0] ? " " : ""); free(both); both = t; }
  }
  const char *ptags = both ? both : ptags0;
  const char *ppage = post->page ? post->page : "";
  // (a video: how long it is and its picture's size as its own header has them. Many a site doesn't say the size)
  LvMedia m = {0};
  if (video && !d->a) lv_media_facts(save_look, NULL, save_size(), &m);
  if (m.w > 0) { d->w = m.w; d->h = m.h; }
  LvNew nw = {.name = d->name, .category = d->cat, .kind = video ? "video" : gif ? "gif" : "image", .tags = ptags,
              .source = ppage, .added = d->when, .nsfw = nsfw >= 0 ? nsfw : RATING_NSFW[ri], .quality = stars, .width = d->w, .height = d->h,
              .tell = d->a ? NULL : save_tell, .duration = post->duration > 0 ? post->duration : m.secs};
  if (!d->a) d->an = (size_t)save_size();
  const char *why = NULL;
  save_trail(0, "worker: writing %s (%u bytes) to '%s'", d->name, (unsigned)d->an, d->cat);
  int r = vault_bring_in(&nw, which, d->a, d->an, d->ext, d->b, d->bn, d->tw, d->th, &d->added, &d->reads, &why);
  save_trail(0, "worker: written r=%d uid %s", r, r == 0 ? d->added.uid : "-");
  if (r != 0) { snprintf(d->err, sizeof d->err, "%s", why ? why : "It couldn't be saved"); free(both); return; }
  // what the loaded vault needs, kept on the result without pointing at this frame's stack
  d->nw = nw;
  d->nw.name = NULL; d->nw.category = NULL; d->nw.added = NULL; d->nw.tell = NULL; d->nw.collection = NULL;
  d->nw.tags = both ? both : sdup0(ptags); d->nw.source = sdup0(ppage);
}

// One save: what it needs fetched, made ready and written into the vault
static void save_one(LvHttp *h, WSave *j, WDone *d) {
  const LvPost *post = &j->p;
  int kind = j->site >= 0 && j->site < LV_NSITES ? LV_SITES[j->site].kind : -1, kept = -1;
  uint8_t *raw = j->raw; size_t rawn = j->rawn;
  if (lv_post_is_video(post)) {
    // (the file it plays from, the rest of it fetched first. Only a whole one is copied: cut short by a
    //  swipe, that was a broken file in the vault)
    LvWant want = video_want(post, &kind);
    const char *err = NULL;
    char why[96];
    int slot;
    vid_trail("save: %s", want.key);
    int st = lv_stream_get(h, &want, &save_cancel, &save_progress, &slot, &err);
    vid_trail("  -> %d, %lld bytes, '%s'", st, (long long)lv_stream_have(slot), err ? err : "");
    if (st != 200) snprintf(d->err, sizeof d->err, "%s", save_cancel ? "Cancelled" : err && err[0] ? err : "The video didn't download");
    else {
      int ok = video_file_ok(slot, paged_kind(kind) ? 300 * 1024 : 4 * 1024, why, sizeof why);
      if (ok) { lv_stream_keep(kept = slot, 1); save_slot = slot; save_fd = sceIoOpen(lv_stream_path(slot), SCE_O_RDONLY, 0); }
      else snprintf(d->err, sizeof d->err, "%s", why);
      lv_stream_checked(slot, ok);
      if (ok && lv_stream_pieces(slot) && !(save_mp4 = lv_remux_open(save_pieces, NULL, lv_stream_packed(slot), &save_cancel, &err)))
        snprintf(d->err, sizeof d->err, "%s", save_cancel ? "Cancelled" : err);
    }
  } else {
    // (saved from the grid: nothing downloaded yet, the picture's sample fetched here first, falling back on 4xx)
    if (!raw) {
      const char *urls[3] = {post->sample, post->file, post->preview};
      int st = -1;
      for (int u = 0; u < 3 && !raw && !save_cancel; u++) {
        if (!urls[u] || !urls[u][0]) continue;
        if (u > 0 && urls[0] && !strcmp(urls[u], urls[0])) continue;
        uint8_t *b = NULL;
        size_t n = 0;
        st = file_get(h, urls[u], &b, &n, 32u * 1024 * 1024, &save_cancel, &save_progress, NULL);
        if (st == 200 && n) { raw = b; rawn = n; }
        else { free(b); if (u == 0 && (st < 400 || st >= 500)) break; }
      }
      if (!raw) snprintf(d->err, sizeof d->err, "%s", save_cancel ? "Cancelled" : "The picture didn't download");
    }
    // full size: the original instead of the sample (pictures; GIFs are whole anyway)
    if (!d->err[0] && !save_cancel && j->full && !post_gif(post) && post->file[0] && strcmp(post->file, post->sample)) {
      uint8_t *b = NULL;
      size_t n = 0;
      const char *err = NULL;
      // (only with room for it beside the sample: else the sample is what's saved, as when it fails)
      if (heap_room(rawn + (56u << 20)) && file_get(h, post->file, &b, &n, 48u * 1024 * 1024, &save_cancel, &save_progress, &err) == 200 && n) { free(raw); raw = b; rawn = n; }
      else { free(b); j->full = 0; }
    }
  }
  if (!d->err[0] && save_cancel) snprintf(d->err, sizeof d->err, "Cancelled");
  save_trail(0, "worker: downloaded %u bytes, err '%s'", (unsigned)rawn, d->err);
  if (!d->err[0]) prepare_save(h, post, raw, rawn, d, j->full);
  else free(raw);
  save_trail(0, "worker: prepared %dx%d thumb %u bytes, err '%s'", d->w, d->h, (unsigned)d->bn, d->err);
  if (!d->err[0]) write_save(post, d, j->which, j->cat, j->nsfw, j->stars, j->notags, j->site, j->own);
  lv_remux_close(save_mp4); save_mp4 = NULL;
  if (kept >= 0) { if (save_fd >= 0) sceIoClose(save_fd); save_fd = -1; lv_stream_keep(kept, 0); }
  // (the file is on the card now: its bytes needn't wait in memory)
  free(d->a); d->a = NULL;
  free(d->b); d->b = NULL;
}
// The saves, one after the other, on a thread of their own: a video's can take minutes, and what's
// looked at next doesn't wait for it.
static void *save_main(void *arg) {
  (void)arg;
  pin_to_core(2); // (off the drawing thread's core)
  LvHttp *h = lv_http_new();
  lv_http_set_later(h, 1); // (a video being watched comes first)
  while (worker_run) {
    pthread_mutex_lock(&wmx);
    while (worker_run && !save_job.pending) pthread_cond_wait(&wcv, &wmx);
    if (!worker_run) { pthread_mutex_unlock(&wmx); break; }
    WSave j = save_job;
    memset(&save_job, 0, sizeof save_job);
    save_cancel = 0;
    pthread_mutex_unlock(&wmx);
    save_trail(0, "worker: started post %d", j.post);
    WDone d;
    memset(&d, 0, sizeof d);
    d.kind = WD_SAVE; d.seq = j.seq; d.post = j.post; d.gen = j.gen;
    save_one(h, &j, &d);
    lv_post_let(&j.p);
    pthread_mutex_lock(&wmx);
    save_inflight = 0;
    push_wdone_locked(&d);
    pthread_mutex_unlock(&wmx);
    save_trail(0, "worker: handed over, err '%s'", d.err);
  }
  lv_http_free(h);
  return NULL;
}

// A picture made as it comes: when its last byte is here, so is most of the picture. (A JPEG stored from its top
// down, if its length is known; any other, once it's all here.) Its bytes are told by whichever thread reads that
// server (onw_comes) and read on a thread of their own (onw_main); the one that asked waits for that (onw_end).
static pthread_mutex_t onw_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t onw_cv = PTHREAD_COND_INITIALIZER;
static struct { int there, run, state, no, w, h; const uint8_t *b; size_t n, all; LvPixels px; } onw; // (run: 1 asked for, 2 being made, 3 made; state: 0 coming, 1 all here, 2 no more of it)
static size_t onw_more(void *u, size_t have) {
  (void)u;
  pthread_mutex_lock(&onw_mx);
  while (worker_run && onw.state == 0 && onw.n <= have) pthread_cond_wait(&onw_cv, &onw_mx);
  const size_t n = worker_run && onw.state < 2 ? onw.n : 0;
  pthread_mutex_unlock(&onw_mx);
  return n > have ? n : 0;
}
static void *onw_main(void *arg) {
  (void)arg;
  pin_to_core(1);
  pthread_mutex_lock(&onw_mx);
  while (worker_run) {
    if (onw.run != 1) { pthread_cond_wait(&onw_cv, &onw_mx); continue; }
    onw.run = 2;
    const LvComing as = {onw.b, onw.all, onw_more, NULL};
    const int w = onw.w, h = onw.h;
    LvPixels px;
    pthread_mutex_unlock(&onw_mx);
    if (lv_decode_coming(&as, w, h, &px) != 0) px.rgba = NULL;
    pthread_mutex_lock(&onw_mx);
    onw.px = px; onw.run = 3;
    pthread_cond_broadcast(&onw_cv);
  }
  onw.there = 0;
  pthread_cond_broadcast(&onw_cv);
  pthread_mutex_unlock(&onw_mx);
  return NULL;
}
// (its bytes all here, or no more of them: 1 and its pixels, once it's done with them)
static int onw_end(int here, LvPixels *px) {
  memset(px, 0, sizeof *px);
  pthread_mutex_lock(&onw_mx);
  if (onw.run) {
    onw.state = here ? 1 : 2;
    pthread_cond_broadcast(&onw_cv);
    while (onw.run == 2 || (onw.run == 1 && onw.there)) pthread_cond_wait(&onw_cv, &onw_mx);
    if (onw.run == 3) *px = onw.px;
    onw.run = 0; onw.px.rgba = NULL;
  }
  onw.no = 1;
  pthread_mutex_unlock(&onw_mx);
  if (!here) { free(px->rgba); px->rgba = NULL; }
  return px->rgba != NULL;
}
static void onw_comes(void *u, const uint8_t *b, size_t n, size_t all) {
  (void)u;
  LvPixels px;
  if (!b) { onw_end(0, &px); return; }
  pthread_mutex_lock(&onw_mx);
  if (onw.run) onw.n = n;
  else if (!onw.no) {
    const int flows = lv_jpeg_flows(b, n);
    if (flows == 0 || (flows > 0 && n > all - all / 8)) onw.no = 1; // (or it's as good as here)
    else if (flows > 0) { onw.b = b; onw.n = n; onw.all = all; onw.state = 0; onw.run = 1; }
  }
  if (onw.run) pthread_cond_broadcast(&onw_cv);
  pthread_mutex_unlock(&onw_mx);
}
// A picture fetched, as lv_http_get does, and made for a box of w x ht if that can be done meanwhile (px->rgba: it is)
static int pic_get(LvHttp *h, const char *url, int w, int ht, uint8_t **b, size_t *n, LvPixels *px, size_t max, volatile int *cancel, volatile float *progress, const char **err) {
  int iw, ih;
  memset(px, 0, sizeof *px);
  if (pv_cache_get(url, b, n)) { // (its card had it already, being a big one: ask_larger)
    if (lv_image_size(*b, *n, &iw, &ih)) return 200;
    free(*b); *b = NULL; *n = 0;
  }
  pthread_mutex_lock(&onw_mx);
  onw.w = w; onw.h = ht; onw.no = !onw.there || onw.run || !heap_room((size_t)w * ht * 8);
  pthread_mutex_unlock(&onw_mx);
  lv_http_set_comes(h, onw_comes, NULL);
  const int st = lv_http_get(h, url, b, n, max, cancel, progress, err);
  lv_http_set_comes(h, NULL, NULL);
  onw_end(st == 200, px);
  return st;
}
static void *sample_main(void *arg) {
  pin_to_core(2); // (off the drawing thread's core)
  sceKernelChangeThreadPriority(sceKernelGetThreadId(), LV_PRIO); // (it downloads the video being watched: not after the threads decoding it)
  LvHttp *h = lv_http_new();
  while (worker_run) {
    pthread_mutex_lock(&wmx);
    while (worker_run && big_job.post < 0 && pf_want < 0) pthread_cond_wait(&wcv, &wmx);
    if (!worker_run) { pthread_mutex_unlock(&wmx); break; }
    if (big_job.post < 0) {
      // nothing asked for: the next picture ahead of time (a picture's sample only; if memory is
      // short, not at all: the one shown comes first)
      int q = pf_want, qgen = wgen, qw = pf_w, qh = pf_h; pf_want = -1;
      char *url = q >= 0 && q < nposts && posts[q].sample && !lv_post_is_video(&posts[q]) ? strdup(posts[q].sample) : NULL;
      const int card_too = url && posts[q].larger < 2 && posts[q].pv_h && cfg.wsize == 3 && preview_larger(&posts[q]) == posts[q].sample; // (its card will want it as well: kept for that)
      flag_set(pf_busy, url ? q : -1); pf_cancel = 0;
      lv_http_progress_reset(&pf_progress);
      pthread_mutex_unlock(&wmx);
      if (!url) continue;
      uint8_t *b = NULL; size_t n = 0;
      LvPixels px = {0};
      int st = heap_room(40u << 20) ? pic_get(h, url, qw, qh, &b, &n, &px, 16u * 1024 * 1024, &pf_cancel, &pf_progress, NULL) : -1;
      if (st == 200 && !px.rgba && !pf_cancel && heap_room((size_t)qw * qh * 8 + (24u << 20)) && lv_decode(b, n, qw, qh, &px) != 0) px.rgba = NULL;
      if (card_too && st == 200 && px.rgba && big_job.post < 0) pv_cache_put(url, b, n);
      free(url);
      pthread_mutex_lock(&wmx);
      flag_set(pf_busy, -1);
      if (st == 200 && b && n && qgen == wgen) { pf_drop(); pf_raw = b; pf_n = n; pf_post = q; pf_gen = qgen; b = NULL; pf_px = px; pf_mw = qw; pf_mh = qh; px.rgba = NULL; }
      pthread_mutex_unlock(&wmx);
      free(b); free(px.rgba);
      continue;
    }
    int p = big_job.post, gen = big_job.gen, bw = big_job.w, bh = big_job.h, fine = big_job.fine, site = big_job.site >= 0 && big_job.site < LV_NSITES ? big_job.site : job_q.site;
    uint8_t *raw = big_job.raw; size_t rawn = big_job.rawn;
    LvPost post;
    big_job.post = -1; big_job.fine = 0; big_job.raw = NULL;
    const int have = p >= 0 && p < nposts, whole = have && post_copy(&posts[p], &post);
    int site_kind = site >= 0 && site < LV_NSITES ? LV_SITES[site].kind : -1;
    volatile int *cancelp = &big_cancel;
    big_cancel = 0;
    lv_http_progress_reset(&big_progress);
    pthread_mutex_unlock(&wmx);
    if (!have) { free(raw); continue; }
    WDone d;
    memset(&d, 0, sizeof d);
    d.post = p;
    d.gen = gen;
    d.fine = fine;
    d.kind = WD_SAMPLE;
    if (!whole) { free(raw); d.may = 1; snprintf(d.err, sizeof d.err, NO_MEMORY); }
    else {
      int video = lv_post_is_video(&post);
      const char *err = NULL;
      uint8_t *b = NULL;
      size_t n = 0;
      int st;
      if (fine) {
        // the sample again at another size, from the bytes already here
        b = raw; raw = NULL; n = rawn;
        st = 200;
      } else if (video) {
        // a video: onto the card (it never has to fit in memory), where it's played as it comes and
        // copied into the vault from by a save. What's there of it already (as far as it had come when it
        // was left) is gone on from: stream.c
        LvWant want = video_want(&post, &site_kind);
        static char vwhy[96];
        int slot;
        vid_trail("view: %s", want.key);
        st = lv_stream_get(h, &want, cancelp, &big_progress, &slot, &err);
        np_wake(&web_pics); // (the grid's previews waited for it: web_next)
        const LvGrow *all = lv_stream_of(want.key, NULL, 0);
        int64_t came = all ? all->have : 0;
        vid_trail("  -> %d, %lld bytes, '%s'", st, (long long)came, err ? err : "");
        // (broken off for good after most of a megabyte: what came plays, up to there)
        d.cut = st != 200 && !(*cancelp) && came >= 1024 * 1024;
        d.may = st >= 500 || st == 429 || (st == -1 && lv_stream_passing(slot));
        if (st != 200) snprintf(d.why, sizeof d.why, "%s", err ? err : "");
        if (st == 200 || d.cut) {
          int ok = video_file_ok(slot, paged_kind(site_kind) ? 300 * 1024 : 4 * 1024, vwhy, sizeof vwhy);
          if (st == 200) lv_stream_checked(slot, ok);
          st = ok ? 200 : -2;
          if (!ok) { err = vwhy; d.cut = 0; }
        }
      } else {
        // (fetched ahead already: its bytes, at once)
        pthread_mutex_lock(&wmx);
        if (pf_raw && pf_post == p && pf_gen == gen) {
          b = pf_raw; n = pf_n; pf_raw = NULL; st = 200;
          if (pf_px.rgba && pf_mw == bw && pf_mh == bh) { d.px = pf_px; pf_px.rgba = NULL; }
          pf_drop();
        }
        else if (pb_raw && pb_post == p && pb_gen == gen) { b = pb_raw; n = pb_n; pb_raw = NULL; pb_post = -1; st = 200; }
        else st = -1;
        pthread_mutex_unlock(&wmx);
        if (st != 200) st = pic_get(h, post.sample, bw, bh, &b, &n, &d.px, 32u * 1024 * 1024, cancelp, &big_progress, &err);
        // (that copy not there (404, 403, 410): the picture itself, then the preview, before an error)
        const char *alts[2] = {post.file, post.preview};
        for (int a2 = 0; a2 < 2 && st >= 400 && st < 500 && !(*cancelp); a2++)
          if (alts[a2] && alts[a2][0] && strcmp(alts[a2], post.sample ? post.sample : "")) { free(b); b = NULL; n = 0; st = file_get(h, alts[a2], &b, &n, 32u * 1024 * 1024, cancelp, &big_progress, &err); }
        d.may = st != 200 && lv_http_passing(h);
      }
      if (st != 200) {
        snprintf(d.err, sizeof d.err, "%s", err && err[0] ? err : "It didn't download");
        free(b);
      } else if (video) {
        snprintf(d.ext, sizeof d.ext, "%s", post.ext);
      } else {
        d.a = b; d.an = n;
        if ((!strcmp(post.ext, "gif") || !strcmp(post.ext, "webp")) && heap_room(n + (8u << 20))) { uint8_t *c = malloc(n ? n : 1); if (c) d.gif = gif_play_ready(memcpy(c, b, n), n); } // (b itself may be saved)
        if (!d.px.rgba && !heap_room((size_t)bw * bh * 8)) { bw = bw < W ? bw : W; bh = bh < H ? bh : H; } // (memory short: the screen's size at most)
        if (!d.px.rgba && lv_decode(b, n, bw, bh, &d.px) != 0) {
          // (a GIF, or something else the Vita can't decode: the preview stands in)
          snprintf(d.err, sizeof d.err, "%s", !strcmp(post.ext, "gif") ? "GIF: the preview is shown" : "This picture can't be shown");
        }
      }
    }
    if (whole) lv_post_let(&post);
    if (d.err[0] && big_cancel) { free(d.px.rgba); free(d.a); gif_free(d.gif); continue; } // (let go of part way: nothing to tell)
    pthread_mutex_lock(&wmx);
    push_wdone_locked(&d);
    pthread_mutex_unlock(&wmx);
  }
  lv_http_free(h);
  return NULL;
}

static void custom_sites_load(void);
// (the Browser's workers made by a helper: making a thread takes a while, and the drawing
//  thread doesn't wait for them; the grid shows at once and fills as they start)
static void *web_spawn(void *arg) {
  (void)arg;
  lv_stream_room = room_ux0;
  lv_stream_memory = heap_room;
  lv_stream_start(DATA);
  sceIoRemove(DATA "/saving.mp4"); // (an older version's, if it was closed as it saved)
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 512 * 1024); // (they decode pictures)
  // (a thread that won't start, the memory being short for a moment: tried again next time)
  if (pthread_create(&t, &at, list_main, NULL) != 0) { web_started = 0; return NULL; }
  np_start(&web_pics);
  onw.there = pthread_create(&t, &at, onw_main, NULL) == 0;
  if (pthread_create(&t, &at, sample_main, NULL) != 0) LOG("the sample thread didn't start\n");
  lv_heads_judge = head_judge; lv_heads_memory = heap_room;
  pthread_attr_setstacksize(&at, 192 * 1024);
  for (int k = 0; k < 2; k++) if (pthread_create(&t, &at, head_main, NULL) != 0) LOG("a thread for the previews didn't start\n");
  return NULL;
}
static void web_start(void) {
  if (web_started) return;
  web_started = 1;
  custom_sites_load();
  wlists_load(); // (the keys too: a source that takes one can be asked before anything's been searched for)
  lv_net_warm(); // (on a thread of its own; the rest on the worker that fetches)
  if (!aside(web_spawn, NULL, 32)) web_spawn(NULL); // (no helper: made here, as before)
}

// ---------- searches ----------

static Grid wgrid;
#define WEB_PAD 14 // (its first row's ring clear of the header, as the Library's)
// (the Browser's cards: three sizes as the Library's, pinched bigger or smaller)
static const int WSIZE_H[] = {120, 168, 220};
static void web_regrid(void) {
  int keep = ROW_H, sz = cfg.wsize >= 1 && cfg.wsize <= 3 ? cfg.wsize - 1 : 1;
  ROW_H = WSIZE_H[sz];
  grid_build(&wgrid, nposts, post_aspect);
  ROW_H = keep;
}
static float wscroll, wscroll_v;
static int wsel;
// A post's real shape, told by its preview (2) or by the video itself (0), where its site doesn't say: the grid is
// laid out anew a moment later, several at once, the card that's looked at staying where it is on the screen
static unsigned wshapes_at;
static void post_sized(int k, int w, int h, int guess) {
  LvPost *p = &posts[k];
  if (w <= 0 || h <= 0 || (guess && p->guess != 1 && p->width > 0 && p->height > 0)) return;
  const float was = post_shape(k);
  p->width = w; p->height = h; p->guess = guess;
  if (fabsf(post_shape(k) / was - 1) > 0.03f && !wshapes_at) wshapes_at = now_at();
}
static void web_reshape(int wait) { // (wait: not while a finger's on it, nor before the others that are on their way)
  if (!wshapes_at || (wait && (in.touching || frame_no - wshapes_at < 12))) return;
  wshapes_at = 0;
  int k = grid_first(&wgrid, wscroll);
  if (wsel >= 0 && wsel < wgrid.n && wgrid.r[wsel].y + wgrid.r[wsel].h > wscroll && wgrid.r[wsel].y < wscroll + H - TOP - BAR) k = wsel;
  const float y = k < wgrid.n ? wgrid.r[k].y : 0;
  web_regrid();
  if (k < wgrid.n && wscroll > 0) wscroll = fmaxf(0, wscroll + wgrid.r[k].y - y);
}
// picking up where the Browser was: the pages to load again and the post to go back to (-1: none)
static int resume_pages, resume_sel = -1, resume_checked;
static void web_clear_textures(void) { tray_forget(&web_tray); } // (its sheets stay: only whose the pictures are is forgotten)
static int wq_hidden; // (the search the video browser put there for a row: not shown, gone when the source changes)
// (memory short: the picture fetched ahead and the one kept behind let go; app/memory.c's shed_here)
static void web_shed(void) {
  pthread_mutex_lock(&wmx);
  pf_drop(); pf_want = -1; if (pf_busy >= 0) pf_cancel = 1;
  free(pb_raw); pb_raw = NULL; pb_post = -1;
  pthread_mutex_unlock(&wmx);
}
// Each site's own order, time span and ratings, remembered: going back to a site brings back how it
// was last looked at. Kept in the app's data (a line a site: its name, then the three numbers).
#define SITE_PREFS DATA "/site_prefs.txt"
static struct { char name[40]; int sort, span, ratings; } sprefs[64];
static int nsprefs, sprefs_read, sprefs_site = -1;
static int sprefs_find(const char *nm) {
  for (int k = 0; k < nsprefs; k++) if (!strcmp(sprefs[k].name, nm)) return k;
  return -1;
}
static void sprefs_load(void) {
  if (sprefs_read) return;
  sprefs_read = 1;
  Lines f = kept_lines(SITE_PREFS);
  char ln[128];
  while (nsprefs < 64 && line_next(&f, ln, sizeof ln)) {
    char *tab = strchr(ln, '\t');
    if (!tab || tab == ln || tab - ln >= (int)sizeof sprefs[0].name) continue;
    int so, sp, ra;
    if (sscanf(tab + 1, "%d %d %d", &so, &sp, &ra) != 3) continue;
    if (so < 0 || so >= LV_NSORTS || sp < 0 || sp >= LV_NSPANS || !(ra & LV_R_ALL)) continue;
    *tab = 0;
    if (sprefs_find(ln) >= 0) continue;
    snprintf(sprefs[nsprefs].name, sizeof sprefs[0].name, "%s", ln);
    sprefs[nsprefs].sort = so; sprefs[nsprefs].span = sp; sprefs[nsprefs].ratings = ra & LV_R_ALL;
    nsprefs++;
  }
  lines_end(&f);
}
static void sprefs_save(void) {
  MemF f = {0};
  for (int k = 0; k < nsprefs; k++) mf_printf(&f, "%s\t%d %d %d\n", sprefs[k].name, sprefs[k].sort, sprefs[k].span, sprefs[k].ratings);
  file_save(SITE_PREFS, &f);
}
// (on every search: a site just come to gets its own back; then what it's searched with is kept for it)
static void sprefs_sync(void) {
  if (wq_hidden || cfg.site < 0 || cfg.site >= LV_NSITES) return; // (a clip source's row: not the Browser's own)
  sprefs_load();
  const char *nm = LV_SITES[cfg.site].name;
  int k = sprefs_find(nm);
  if (cfg.site != sprefs_site && k >= 0) {
    cfg.wsort = sprefs[k].sort; cfg.wspan = sprefs[k].span; cfg.ratings = sprefs[k].ratings;
    if (!LV_SITES[cfg.site].hot && cfg.wsort == LV_SORT_HOT) cfg.wsort = LV_SORT_LATEST;
  }
  sprefs_site = cfg.site;
  if (k < 0) {
    if (nsprefs == 64) { memmove(sprefs, sprefs + 1, sizeof sprefs[0] * 63); nsprefs--; }
    k = nsprefs++;
    snprintf(sprefs[k].name, sizeof sprefs[0].name, "%s", nm);
    sprefs[k].sort = -1;
  }
  if (sprefs[k].sort != cfg.wsort || sprefs[k].span != cfg.wspan || sprefs[k].ratings != cfg.ratings) {
    sprefs[k].sort = cfg.wsort; sprefs[k].span = cfg.wspan; sprefs[k].ratings = cfg.ratings;
    sprefs_save();
  }
}
static void web_search(void) {
  pthread_mutex_lock(&wmx);
  wgen++;
  list_cancel = 1;
  pf_drop(); pf_want = -1; pf_cancel = 1; // (and a picture fetched ahead)
  free(pb_raw); pb_raw = NULL; pb_post = -1; // (and the one kept behind)
  wdone_drop();
  if (page_ready.ready) { lv_posts_free(page_ready.posts, page_ready.count); page_ready.ready = 0; page_ready.posts = NULL; }
  lv_posts_free(posts, nposts);
  posts = NULL;
  nposts = 0;
  wgrid.n = 0;
  wgrid.height = 0;
  wpage = 0;
  wend = 0;
  werr[0] = 0; wmore = (MoreAgain){0, 0};
  wloading = 1;
  list_want = 1; list_again = 0;
  big_cancel = 1;
  sprefs_sync();
  job_q.site = cfg.site;
  job_q.ratings = cfg.ratings;
  job_q.sort = cfg.wsort;
  job_q.span = lv_booru_has_spans(&LV_SITES[cfg.site]) ? cfg.wspan : 0;
  snprintf(job_q.q, sizeof job_q.q, "%s", cfg.wquery);
  wlists_load();
  snprintf(job_q.key, sizeof job_q.key, "%s", wkeys[cfg.site]);
  snprintf(job_q.hidden, sizeof job_q.hidden, "%s", whidden);
  if (!wq_hidden) recent_add(cfg.site, cfg.wquery); // (a clip source's own search isn't one of yours, and isn't written to the card as it opens)
  if (LV_SITES[cfg.site].needs_key == 1 && !wkeys[cfg.site][0]) {
    // (no key: nothing asked, and the grid says where to get one)
    list_want = 0;
    wloading = 0;
    wend = 1;
    snprintf(werr, sizeof werr, "%s needs your account's API key: \u25a1 Filter \u2192 API key", LV_SITES[cfg.site].name);
  }
  pthread_cond_broadcast(&wcv);
  pthread_mutex_unlock(&wmx);
  web_clear_textures();
  wscroll = wscroll_v = 0;
  wsel = 0;
  cfg_save();
}
static void web_more(void) {
  if (wend && werr[0] && nposts && more_due(&wmore)) { wend = 0; werr[0] = 0; wmore.at = 0; } // (it couldn't be had a while ago)
  if (wloading || wend || !nposts || !lock_now(&wmx)) return;
  if (!wloading && !wend && nposts) { wloading = 1; list_want = wpage + 1; pthread_cond_broadcast(&wcv); }
  pthread_mutex_unlock(&wmx);
}

// ---------- the full view ----------
static int wv_back = S_WEB;  // (where the full view goes back to: the grid, or the video browser)
static vita2d_texture *wv_tex;
static Stage wv_in; static int wv_in_fine; // (it, or its copy at another size (wfine), on its way into its texture)
static int wv_tex_post = -1, wv_loading, wv_failed;
static uint64_t wv_since; // (when the one shown was opened, until it's there: how long it took goes into the averages)
static char wv_err[200];
static uint8_t *wv_raw;      // the sample's bytes (for a save)
static size_t wv_rawn;
static int wv_raw_post = -1;
static char wv_ext[8];
static int fav_toggle_video(const LvPost *p, int site); // (favs.c)
static void sw_open(void);
static void wv_offline(void);
static int fav_find(int kind, const char *page);
static LvVideo *wv_vid;
static GifPlay *wv_gif; // (an animated GIF playing in the full view)
static int wv_vid_post = -1; // (the post it plays)
static LvGrow *wv_stream; // (the player's download)
// (the video's player, as asked for of the closer's thread: its download and its file; wv_asked: 0 not
//  yet, 1 as it comes, 2 with all of it here, 3 the system player)
static LvGrow *wv_grow;
static char wv_path[160];
static int wv_asked, wv_how; // (wv_how: another way than the usual (viewer.c, OPEN_...), where that one failed)
static int wv_dir = 1; // (which way the last swipe went: the next picture that way is fetched ahead)
static float wzoom = 1, wpan_x, wpan_y;
static int wdetails;
static Spring wdet_sp, wchrome; // (its details, pulled up, and its controls: how far in they are, 0 to 1)
static unsigned wchrome_until;
static struct { vita2d_texture *t; int post; } waside = {NULL, -1}; // (the picture just left, its own while it's still on its way off)
static void waside_drop(void) { release_tex(waside.t); waside.t = NULL; waside.post = -1; }

// ---------- where each Browser video was left (ux0:data/LWDV00001/web_resume.tsv) ----------
// A line each, the most recent first: the seconds and the post's address. Noted when a video is
// closed more than 10 s in and more than 10 s from its end (nearer the end: forgotten), and gone
// back to once the same post's video opens again. An episode's only: a clip starts at its start.
typedef struct { int secs, dur; char key[300]; } WResume; // (dur: the video's length, for a bar of how far; 0 not known)
static int wres_ver = 1; // (changed when a place is noted: what shows them, worked out again)
#define WRES_MAX 200
static WResume *wres;
static int nwres, wres_loaded;
static int64_t wv_resume_to = -1; // (the open video: where to go once its length is known)
static int64_t wv_on_from = -1;   // (it's opened anew: on from there)
static int wv_on_quiet, wv_on_still; // (without a word; and it was stopped by hand: it's stopped there again)
static int wv_rounds = -1;        // (its player told to go round and round, or not; -1: not told since it opened)
static const char *wres_key(const LvPost *p) { return p->page && p->page[0] ? p->page : p->file ? p->file : ""; }
static void wres_load(void) {
  if (wres_loaded) return;
  wres_loaded = 1;
  wres = calloc(WRES_MAX, sizeof *wres);
  if (!wres) return;
  Lines f = kept_lines(DATA "/web_resume.tsv");
  char line[360];
  while (nwres < WRES_MAX && line_next(&f, line, sizeof line)) {
    line[strcspn(line, "\r\n")] = 0;
    char *tab = strchr(line, '\t');
    if (!tab || !tab[1]) continue;
    *tab = 0;
    wres[nwres].secs = atoi(line);
    { char *cm = strchr(line, ','); wres[nwres].dur = cm ? atoi(cm + 1) : 0; } // ("secs,length"; older lines just the seconds)
    snprintf(wres[nwres].key, sizeof wres[nwres].key, "%s", tab + 1);
    nwres++;
  }
  lines_end(&f);
}
static int wres_find(const char *key) {
  wres_load();
  for (int k = 0; key[0] && k < nwres; k++) if (!strcmp(wres[k].key, key)) return k;
  return -1;
}
static void wres_write(void) { // (a video closed: written by the saver thread)
  MemF f = {0};
  for (int k = 0; k < nwres; k++) { if (wres[k].dur > 0) mf_printf(&f, "%d,%d\t%s\n", wres[k].secs, wres[k].dur, wres[k].key); else mf_printf(&f, "%d\t%s\n", wres[k].secs, wres[k].key); }
  file_save(DATA "/web_resume.tsv", &f);
}
// (the closing video's place: noted, or forgotten if it was at the start or the end)
static void wres_note(const char *key, uint64_t pos, uint64_t dur) {
  wres_load();
  if (!wres || !key[0] || strlen(key) >= sizeof wres[0].key || strpbrk(key, "\t\n\r")) return;
  int k = wres_find(key), keep = pos > 10000 && is_episode_len(dur / 1000.0) && pos + 10000 < dur;
  if (!dur) return; // (its player hadn't got that far: what's known of it stays)
  if (!keep && k < 0) return;
  if (k >= 0) { memmove(wres + k, wres + k + 1, (nwres - k - 1) * sizeof *wres); nwres--; }
  if (keep) {
    if (nwres >= WRES_MAX) nwres = WRES_MAX - 1;
    memmove(wres + 1, wres, nwres * sizeof *wres);
    wres[0].secs = (int)(pos / 1000);
    wres[0].dur = (int)(dur / 1000);
    snprintf(wres[0].key, sizeof wres[0].key, "%s", key);
    nwres++;
  }
  wres_ver++;
  wres_write();

}
// (a video just opened for post wv: where it was left, if anywhere)
static int wv_is_long(void);
static void wres_arm(void) {
  wv_resume_to = -1;
  if (wv < 0 || wv >= nposts) return;
  int k = wres_find(wres_key(&posts[wv]));
  if (k >= 0 && wres[k].secs > 0 && (wres[k].dur ? is_episode_len(wres[k].dur) : wv_is_long())) wv_resume_to = (int64_t)wres[k].secs * 1000;
  else if (!wv_is_long()) wv_resume_to = passed_take(wres_key(&posts[wv])); // (a clip: only one swiped past a moment ago)
}

// An Untraceable vault's files stay encrypted on the card; a video played from the Browser is
// downloaded plain (the player reads it as it comes), so once nothing is using it, it's deleted: when
// its view closes, when the app is put away and when the vault locks. Saved copies go into the vault
// encrypted (lv_vault_add_files with the vault's key), never as these files.
static volatile int plain_wipe_due;
static int is_saving(const LvPost *p) { // (this one's being saved, or waits its turn)
  const char *k = wres_key(p);
  if (saving && !strcmp(k, save_key)) return 1;
  for (int i = 0; i < nsaveq; i++) if (!strcmp(k, wres_key(&saveq[i].p))) return 1;
  return 0;
}
static void plain_wipe_try(void) {
  if (!plain_wipe_due || wv_vid || saving) return;
  plain_wipe_due = !lv_stream_wipe(); // (one in use still: next time)
}
static void *plain_wipe_main(void *arg) { (void)arg; if (!lv_stream_wipe()) plain_wipe_due = 1; return NULL; }
static void plain_wipe_soon(void) { // (the same while the app goes on: not on the drawing thread)
  if (!plain_wipe_due || wv_vid || saving) return;
  plain_wipe_due = 0;
  if (!aside(plain_wipe_main, NULL, 32)) plain_wipe_due = 1;
}
static void plain_wipe_ask(void) { if (loaded_vault && vault.untraceable) plain_wipe_due = 1; }

static void ep_watched(int k, uint64_t pos, uint64_t dur); // (episodes.c)
static void wv_note(void) { // (where its video is: for next time)
  if (wv_vid && wv_vid_post >= 0 && wv_vid_post < nposts && wv_resume_to < 0) {
    wres_note(wres_key(&posts[wv_vid_post]), lv_video_pos(wv_vid), lv_video_duration(wv_vid));
    if (!is_episode_len(lv_video_duration(wv_vid) / 1000.0)) passed_note(wres_key(&posts[wv_vid_post]), (int64_t)lv_video_pos(wv_vid), (int64_t)lv_video_duration(wv_vid));
    ep_watched(wv_vid_post, lv_video_pos(wv_vid), lv_video_duration(wv_vid));
  }
}
static void wv_drop(void) {
  // (what's still downloading for this view: stopped, it isn't wanted any more; not begun yet, not begun.
  //  A save goes on: its cancel is its own)
  pthread_mutex_lock(&wmx);
  big_cancel = 1;
  if (big_job.post >= 0) { big_job.post = -1; free(big_job.raw); big_job.raw = NULL; big_job.fine = 0; }
  pthread_mutex_unlock(&wmx);
  wv_note();
  wv_resume_to = wv_on_from = -1;
  video_open_cancel();
  if (wv_vid) { video_close_later(wv_vid); wv_vid = NULL; }
  wv_vid_post = -1;
  if (wv_gif) { gif_play_close(wv_gif); wv_gif = NULL; }
  plain_wipe_ask();
  wv_stream = NULL;
  wv_asked = 0;
  stage_drop(&wv_in);
  fine_drop(&wfine);
  release_tex(wv_tex);
  wv_tex = NULL;
  wv_tex_post = -1;
  // (a picture's bytes: kept as the one behind, if memory allows, for a swipe back)
  if (wv_raw && wv_raw_post >= 0 && wv_raw_post < nposts && !lean() && !lv_post_is_video(&posts[wv_raw_post]) && heap_room(wv_rawn + (48u << 20))) {
    pthread_mutex_lock(&wmx);
    free(pb_raw); pb_raw = wv_raw; pb_n = wv_rawn; pb_post = wv_raw_post; pb_gen = wgen;
    pthread_mutex_unlock(&wmx);
    wv_raw = NULL;
  }
  free(wv_raw);
  wv_raw = NULL;
  wv_rawn = 0;
  wv_raw_post = -1;
}
// (its download, when it broke off or never got through: so often asked for again, how much was here then, with
//  no Wi-Fi since, its player stopped at the end of what came, and when that was; whether that may be over in a
//  while, and what it was; in how many seconds it's asked for again, 0: now, -1: it isn't; and that it's given up)
static struct { int tries, off, ran, may, in, told; int64_t had; unsigned at; char why[96]; } wv_broke;
// (the one shown: asked of the worker)
static void wv_fetch(void) {
  wv_loading = 1;
  wv_failed = 0;
  wv_err[0] = 0;
  pthread_mutex_lock(&wmx);
  big_cancel = 1; // (the one before stops)
  if (pf_busy != wv) pf_cancel = 1; // (a picture being fetched ahead gives way, unless it's this one: then it's waited for)
  pf_want = -1;
  for (int i = 1; i < nwwant; i++) if (wwant[i] == wv) { // (its preview's waiting still: it's the next to come)
    short ph = wwant_h[i];
    memmove(wwant + 1, wwant, i * sizeof *wwant); memmove(wwant_h + 1, wwant_h, i * sizeof *wwant_h);
    wwant[0] = wv; wwant_h[0] = ph;
    break;
  }
  big_job.post = wv;
  big_job.gen = wgen;
  free(big_job.raw); big_job.raw = NULL; big_job.fine = 0;
  view_box(lv_post_is_video(&posts[wv]), posts[wv].width, posts[wv].height, &big_job.w, &big_job.h);
  // (its own site: a video site's post is its page, the MP4 read from it; left at 0, every video was
  //  taken for the first site's and its page downloaded as the video: "the site sent a page")
  big_job.site = posts[wv].site1 > 0 && posts[wv].site1 <= LV_NSITES ? posts[wv].site1 - 1 : job_q.site;
  pthread_cond_broadcast(&wcv);
  np_wake(&web_pics);
  pthread_mutex_unlock(&wmx);
}
// The picture of the card a finger is on, or that's been rested on a moment, fetched ahead (k: that card, -1: none; now:
// a finger's on it): once it's opened, it's here, or well on its way. A picture, never a video; left for another card,
// it's let go of. Each once
static void web_ahead(int k, int now) {
  static int at = -1, gen, asked; static unsigned since;
  if (k != at || gen != wgen) {
    if (asked && at != k && gen == wgen) { pthread_mutex_lock(&wmx); if (pf_want == at) pf_want = -1; if (pf_busy == at) pf_cancel = 1; pthread_mutex_unlock(&wmx); }
    at = k; gen = wgen; since = frame_no; asked = 0;
  }
  if (k < 0 || asked || k >= nposts || lv_post_is_video(&posts[k]) || !posts[k].sample || (!now && (eco_on || frame_no - since < 20 || nwwant > 0)) || !ahead_ok()) return;
  asked = 1;
  pthread_mutex_lock(&wmx);
  if (pf_post != k && pf_busy != k && big_job.post < 0) { if (pf_busy >= 0) pf_cancel = 1; pf_ask(k); }
  pthread_mutex_unlock(&wmx);
}
// The one at hand (t), or a copy made at exactly the size it's about to be drawn at (dw x dh)
static uintptr_t web_key(int k) { return ((uintptr_t)(wgen & 0x7FFF) << 16) | (unsigned)(k + 1); } // (a post's card, for as long as its search is up: never 0)
static vita2d_texture *wv_exact(vita2d_texture *t, float dw, float dh) {
  static int asks;
  if (!t || t != wv_tex || wv_tex_post != wv) return t;
  float tw = vita2d_texture_get_width(t);
  int w, h;
  if (!wv_in.t && wv_raw_post == wv && wv_raw && fine_due(&wfine, wv + 1, tw, dw, dh, posts[wv].width, &w, &h)) {
    make_room((size_t)w * h * 4);
    uint8_t *copy = malloc(wv_rawn);
    if (copy) {
      memcpy(copy, wv_raw, wv_rawn);
      pthread_mutex_lock(&wmx);
      free(big_job.raw);
      big_job.post = wv; big_job.gen = wgen; big_job.w = w; big_job.h = h; big_job.raw = copy; big_job.rawn = wv_rawn;
      big_job.fine = wfine.ask = ++asks;
      pthread_cond_broadcast(&wcv);
      pthread_mutex_unlock(&wmx);
    }
  }
  vita2d_texture *f = fine_tex(&wfine, wv + 1, tw, dw);
  return f ? f : t;
}
static int web_slept; // (it was playing as the app was put away)
static void wv_show(int k) {
  if (!nposts) return;
  wv_drop();
  wv_on_still = 0;
  wv_dir = k == wv - 1 ? -1 : 1;
  wv = (k % nposts + nposts) % nposts;
  wv_how = 0; show_no++;
  wv_since = sceKernelGetProcessTimeWide();
  wzoom = 1; wpan_x = wpan_y = 0;
  page_rest(&wmove);
  memset(&wv_broke, 0, sizeof wv_broke);
  wv_fetch();
}
// What broke off, or never got through, is asked for again by itself: at once when the Wi-Fi's back, else after
// five seconds, ten, twenty, forty and eighty, twice. A video waits where it ran out (LvGrow's again) and goes on
// from there; after the last try it plays as far as it came.
static void wv_again(void) {
  static const unsigned char in_s[] = {5, 10, 20, 40, 80, 80};
  enum { MOST = sizeof in_s };
  LvGrow *g = wv_vid && wv_stream && !wv_stream->done ? wv_stream : NULL;
  if (vc_more) { vc_more = 0; if (g && g->failed == 2 && wv_broke.tries >= MOST) { wv_broke.tries = 0; wv_broke.at = 0; } }
  const int room = g && g->failed == 1; // (there's no room for it: another try won't help)
  wv_broke.in = -1;
  if (g) g->again = !room && wv_broke.tries < MOST;
  if (g && !g->failed && wv_broke.ran) { wv_broke.ran = 0; lv_video_seek(wv_vid, (int64_t)lv_video_pos(wv_vid)); }
  if (g ? !g->failed : wv_vid || !wv_err[0] || !wv_broke.may) { wv_broke.at = 0; return; }
  if (wv_loading) { wv_broke.in = 0; return; }
  if (!online_now()) { wv_broke.off = 1; wv_broke.tries = 0; wv_broke.at = 0; return; }
  if (!wv_broke.at) {
    wv_broke.at = now_at();
    if (g && g->have > wv_broke.had + 1024 * 1024) wv_broke.tries = 0; // (it got a good way further since)
    if (g) wv_broke.had = g->have;
  }
  if (room || wv_broke.tries >= MOST) {
    if (g && !wv_broke.told) {
      char m[150];
      snprintf(m, sizeof m, "%s: it plays as far as it came", room && wv_broke.why[0] ? wv_broke.why : "The download broke off");
      say(m);
      g->wake(g);
      wv_broke.told = 1;
    }
    return;
  }
  const unsigned wait = wv_broke.off ? 0 : in_s[wv_broke.tries] * 60u, gone = frame_no - wv_broke.at;
  if (gone < wait) { wv_broke.in = (int)(wait - gone + 59) / 60; return; }
  if (g) wv_broke.ran = lv_video_ended(wv_vid); else wv_asked = 0;
  wv_broke.off = wv_broke.told = 0; wv_broke.at = 0; wv_broke.tries++; wv_broke.in = 0;
  wv_fetch();
}
// The full view opened on a post, from the page that's up (back: where it goes when it closes): out of its card
// The Vita slept, and a video here with it: its decoder, its file and its connection are gone. Opened anew on what's there of
// it, and on from where it was: the place is taken from its player as it's let go of, or, should it have had no time to
// get there, from where it was going
static void web_woke(void) {
  const int64_t at = wv_vid && wv_resume_to < 0 ? (int64_t)lv_video_pos(wv_vid) : wv_resume_to >= 0 ? wv_resume_to : wv_on_from;
  const int still = wv_vid ? lv_video_paused(wv_vid) && !web_slept : wv_on_still;
  web_slept = 0;
  LOG("woke: a video at %lld ms\n", (long long)at);
  wv_show(wv);
  wv_on_from = at > 500 ? at : -1; wv_on_still = still;
}
static void web_view(int k, int back) {
  if (!nposts) return;
  passed_forget();
  const int from = screen;
  loops_yield(); // (the Wi-Fi's for this one now, and the decoder)
  wdetails = 0; wdet_sp = wchrome = (Spring){0, 0}; wchrome_until = frame_no + 180;
  wv_back = back; screen = S_WEBVIEW;
  waside_drop();
  wv_show(k);
  fly_end(&wfly);
  if (from == back) { fly_out(&wfly, web_key(wv)); turn_own = 1; }
}
// ---------- the downloads pane: the edge tab at the right, or a swipe in from it ----------
// What's being saved and what was, newest first: its preview, its name, how big, how fast, and a
// progress pill while it comes. The same size as the Library's tags pane. A tap beside it, the arrow,
// a swipe right or ○ close it.
typedef struct { char name[96], site[40]; int post, video; unsigned gen; int state; vita2d_texture *thumb; int64_t have, total, seen_have, last_have; float speed; unsigned t0, t1, moved_at, last_at; char why[80]; } DlItem;
#define DL_MAX 20
static DlItem dls[DL_MAX];
static int ndl;
static int dlp_open, dlp_seen; // (open; the downloads looked at: the tab's dot for new ones)
static float dlp_t, dlp_scroll, dlp_v; static Spring dlp_sp; // (how far in it is, 0 to 1; its list, and a flick's speed)
static unsigned dl_new_at; // (one more in the list: when)
static void ev_notice(const char *ic, unsigned col, const char *fmt, ...);
static vita2d_texture *preview_of(int k);
static void dl_begin(const WSave *j) {
  lv_http_progress_reset(&save_progress);
  if (ndl == DL_MAX && dls[DL_MAX - 1].thumb) free_later(dls[DL_MAX - 1].thumb);
  memmove(dls + 1, dls, (DL_MAX - 1) * sizeof *dls);
  if (ndl < DL_MAX) ndl++;
  dl_new_at = now_at();
  DlItem *d = &dls[0];
  memset(d, 0, sizeof *d);
  d->thumb = j->thumb; // (its own: kept when the search changes)
  const LvPost *pp = &j->p;
  const char *f = pp->file ? strrchr(pp->file, '/') : NULL;
  snprintf(d->name, sizeof d->name, "%s", f && f[1] ? f + 1 : pp->page ? pp->page : "a post");
  d->name[strcspn(d->name, "?#")] = 0;
  snprintf(d->site, sizeof d->site, "%s", LV_SITES[j->site >= 0 && j->site < LV_NSITES ? j->site : cfg.site].name);
  d->post = j->post; d->gen = j->gen; d->video = lv_post_is_video(pp); d->t0 = d->moved_at = d->last_at = frame_no;
  ev_notice("save", ACC, "Saving\u2026");
}
static void dl_end(int ok, const char *why) {
  if (!ndl || dls[0].state) return;
  dls[0].state = ok ? 1 : 2;
  dls[0].t1 = frame_no;
  if (dls[0].total <= 0) dls[0].total = dls[0].have;
  if (why) snprintf(dls[0].why, sizeof dls[0].why, "%s", why);
  if (ok) ev_notice("check", ACC, "Saved");
  else ev_notice("xmark", ACC2, "Didn't save");
}
// (each frame: the one going, its bytes and speed)
static void dlq_next(void);
static void dl_cancel(void);
static void dl_tick(void) {
  if (!ndl || dls[0].state) { dlq_next(); return; }
  if (!saving && !save_inflight) { dls[0].state = 2; dls[0].t1 = frame_no; return; } // (nothing behind it any more: ended)
  DlItem *d = &dls[0];
  int64_t now = 0, total = 0;
  lv_http_progress_bytes(&save_progress, &now, &total);
  { // (a video: all that's there of it, the full view's download too)
    const LvGrow *g = d->video ? lv_stream_of(save_key, NULL, 0) : NULL;
    if (g) { now = g->have; total = g->total; if (!d->have) d->last_have = now; }
  }
  if (now < d->last_have) d->last_have = now; // (another transfer behind the same pointer: from its start)
  if (frame_no - d->last_at >= 30) {
    float sp = (float)(now - d->last_have) * 60.0f / (float)(frame_no - d->last_at ? frame_no - d->last_at : 1);
    d->speed = d->speed > 0 ? d->speed * 0.6f + sp * 0.4f : sp;
    d->last_have = now; d->last_at = frame_no;
  }
  d->have = now; if (total > 0) d->total = total;
  // (a video off Wi-Fi: its download waits for it, two minutes at most, and says so itself if it gives up)
  if (d->have != d->seen_have || (d->video && !online_now())) { d->seen_have = d->have; d->moved_at = frame_no; }
  else if ((d->have > 0 && frame_no - d->moved_at > 3600) || (d->have == 0 && frame_no - d->moved_at > 5400)) {
    dl_cancel();
    snprintf(d->why, sizeof d->why, "It stopped coming");
    return;
  }
}
static void fmt_bytes(int64_t b, char *o, size_t n) {
  if (b >= 1024 * 1024) snprintf(o, n, "%.1f MB", b / 1048576.0);
  else snprintf(o, n, "%d KB", (int)(b / 1024));
}
static int dl_going(void) { return ndl && !dls[0].state; }
static float saving_far(const LvPost *p) { return saving && dl_going() && dls[0].total > 0 && !strcmp(wres_key(p), save_key) ? fminf(1, (float)dls[0].have / dls[0].total) : -1; } // (how much of this one's here: 0 to 1; -1, it waits its turn)
static void *save_main(void *arg);
static void save_start(WSave *j) { // (handed to the saves' thread, its post and its bytes with it)
  static int started;
  if (!started) {
    pthread_t t;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 512 * 1024); // (it decodes pictures)
    started = pthread_create(&t, &at, save_main, NULL) == 0;
    if (started) pthread_detach(t);
  }
  if (!started) { lv_post_let(&j->p); free(j->raw); if (j->thumb) free_later(j->thumb); say("It couldn't be saved: memory is short"); return; }
  snprintf(save_key, sizeof save_key, "%s", wres_key(&j->p));
  saving = 1;
  j->seq = ++save_seq;
  dl_begin(j);
  pthread_mutex_lock(&wmx);
  save_inflight = 1;
  save_job = *j;
  save_job.pending = 1;
  pthread_cond_broadcast(&wcv);
  pthread_mutex_unlock(&wmx);
}
// (the next one waiting, once the one before has ended)
static void dlq_next(void) {
  if (!nsaveq || saving || save_inflight) return;
  WSave j = saveq[0];
  nsaveq--;
  memmove(saveq, saveq + 1, (size_t)nsaveq * sizeof *saveq);
  save_start(&j);
}
static void dl_cancel(void) { // (the one going, stopped: ✕ in the pane)
  if (!dl_going()) return;
  pthread_mutex_lock(&wmx); save_cancel = 1;
  if (save_job.pending) { save_job.pending = 0; lv_post_let(&save_job.p); free(save_job.raw); save_job.raw = NULL; save_inflight = 0; } // (not started yet: dropped)
  pthread_mutex_unlock(&wmx);
  dls[0].state = 2; dls[0].t1 = frame_no; snprintf(dls[0].why, sizeof dls[0].why, "Cancelled");
  saving = 0; sfx(SFX_CLOSE);
}
// (the edge tab: a download icon and the arrow, a dot when something's come since it was looked at; the pane pushes it out)
static void draw_dlp_tab(void) {
  int tx = W - 40, ty = H / 2 - 64, tw = 48, th = 128;
  GROUP(50 * dlp_t, 0, 1, 0, 0, 1 - dlp_t);
  glass(tx, ty, tw, th, 0);
  icon("save", tx + 20, ty + 34, dl_going() ? ACC : TEXT);
  text_center(tx + 20, ty + 66, TEXT, 11, "Saves");
  icon("chev_l", tx + 20, ty + 96, DIM);
  const float gone = dl_going() ? 0 : 1, going = 1 - follow_from(key_of(24, 10, 10), gone, gone, 0.3f);
  if (going > 0.01f) {
    float f = follow(key_of(24, 11, 11), dls[0].total > 0 ? fminf(1, (float)dls[0].have / dls[0].total) : 0);
    rrect_round(tx + 8, ty + th - 18, 24, 5, 2.5f, with_alpha(TEXT, (int)(40 * going)));
    SOFT(1);
    if (f > 0) rrect_round(tx + 8, ty + th - 18, fmaxf(5, 24 * f), 5, 2.5f, with_alpha(ACC, (int)(255 * going)));
  }
  const float dot = on_off(key_of(24, 12, 12), !dl_going() && ndl > dlp_seen);
  if (dot > 0.01f) { SOFT(1); circle(tx + 34, ty + 18, 6 * cv_back(cv_01(dot)), ACC2); }
}
static int dlp_gesture(void) {
  if (dlp_open) return 0; // (the caller: only with no sheet up)
  if (hit(W - 44, H / 2 - 70, 44, 140)) { dlp_open = 1; dlp_scroll = dlp_v = 0; dlp_seen = ndl; sfx(SFX_OPEN); return 1; }
  if (in.touching && in.down_x > W - 30 && in.down_y > TOP && in.down_y < H - BAR && in.down_x - in.tx > 46 && abs(in.down_x - in.tx) > 2 * abs(in.ty - in.down_y)) { dlp_open = 1; dlp_scroll = dlp_v = 0; dlp_seen = ndl; sfx(SFX_OPEN); return 1; }
  return 0;
}
static vita2d_texture *preview_of(int k);
// (it slides in, and out again: then it's a picture only, and the page has the input already)
static void draw_dlp(void) {
  dlp_t = spring(&dlp_sp, dlp_open, dlp_open ? 0.27f : 0.34f, 1, 0.002f);
  if (dlp_t <= 0) { dlp_sp = (Spring){0, 0}; dlp_t = 0; return; }
  const Input keep = in;
  const int has_in = dlp_open;
  if (!has_in) in_none();
  const int pw = 340, x = W - pw; // (the tags pane's width)
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(SIDE_DIM * dlp_t)));
  GROUP((1 - dlp_t) * pw, 0, 1, 0, 0, 1);
  vita2d_draw_rectangle(x, 0, pw, H, SURF);
  vita2d_draw_rectangle(x, 0, 2, H, with_alpha(TEXT, 20));
  if (!ndl) {
    empty_mark("big_tray", x + pw / 2, H / 2 - 86, ACC);
    text_center(x + pw / 2, H / 2 - 10, DIM, 16, "Nothing saved yet");
    text_center(x + pw / 2, H / 2 + 16, FAINT, 13, "What you save shows here as it comes");
  }
  const int rh = 96, top = 62;
  float maxs = fmaxf(0, ndl * rh - (H - top - 10));
  int clear_now = 0;
  if (in.touching && in.down_x > x && in.ty > top) { scroll_drag(&dlp_scroll, -in.drag_dy, maxs); dlp_v = 0; }
  else {
    if (in.flicked && in.down_x > x && fabsf(in.fvy) > fabsf(in.fvx)) dlp_v = -in.fvy * 1.6f;
    if (fabsf(in.ly) > 0.1f) { scroll_drag(&dlp_scroll, in.ly * 10 * ft, maxs); dlp_v = 0; }
    else scroll_run(&dlp_scroll, &dlp_v, maxs);
  }
  {
    const float at = floorf(dlp_scroll + 0.5f), came = dl_new_at ? cv_out3(run(dl_new_at, 22)) : 1; // (a new one drops in at the top, the others making room)
    CLIP(x + 2, top - 4, W, H);
    SCROLLED(0, at - dlp_scroll);
    for (int k = 0; k < ndl; k++) {
      DlItem *d = &dls[k];
      int y = top + k * rh - (int)at;
      if (y + rh < top || y > H + rh) continue;
      GROUP(0, -(1 - came) * rh, 1, 0, 0, k ? 1 : came);
      rrect(x + 12, y, pw - 24, rh - 8, 16, SURF2);
      // its preview (while the search it came from is still the one shown), else an icon
      vita2d_texture *pv = d->gen == wgen && d->post >= 0 && d->post < nposts ? preview_of(d->post) : NULL;
      if (!d->thumb && pv) d->thumb = pic_copy(pv, 96);
      if (d->thumb) pv = d->thumb;
      if (pv) draw_cover_round(pv, x + 22, y + 10, 68, 68, 12, RGBA(255, 255, 255, 255));
      else { rrect(x + 22, y + 10, 68, 68, 12, with_alpha(ACC, 40)); icon("image", x + 56, y + 44, ACC); }
      text_fit(x + 102, y + 26, TEXT, 15, d->name, pw - 130);
      char a[48], b[48], line_[140];
      fmt_bytes(d->have, a, sizeof a);
      fmt_bytes(d->total, b, sizeof b);
      if (d->state == 0) {
        char sp[32];
        fmt_bytes((int64_t)d->speed, sp, sizeof sp - 2);
        strcat(sp, "/s");
        if (!online_now()) snprintf(sp, sizeof sp, "no Wi-Fi"); // (it waits for it)
        if (k == 0) { // (✕: stop it)
          GROUP(0, 0, sink(key_of(1, x + pw - 36, y & 4095), in.touching && !in.moved && in.down_x >= x + pw - 56 && in.down_x < x + pw - 16 && in.down_y >= y + 6 && in.down_y < y + 46), x + pw - 36, y + 26, 1);
          circle(x + pw - 36, y + 26, 14, with_alpha(ACC2, 160)); icon("xmark", x + pw - 36, y + 26, TEXT);
          if (hit(x + pw - 56, y + 6, 40, 40)) { dl_cancel(); in.tap = 0; }
        }
        if (d->total > 0) snprintf(line_, sizeof line_, "%s of %s  ·  %s", a, b, sp);
        else snprintf(line_, sizeof line_, "%s  ·  %s", a, sp);
        text_fit(x + 102, y + 48, DIM, 13, line_, pw - 130);
        pill_progress(x + 102, y + 60, pw - 140, 10, d->total > 0 ? fminf(1, (float)d->have / d->total) : -1, 255);
      } else { // (its end: the mark pops, the line rolls up into its place)
        const float e = cv_out3(run(d->t1, 20));
        const unsigned c = d->state == 1 ? ACC : ACC2;
        float secs = (d->t1 - d->t0) / 60.0f;
        if (d->state == 1) snprintf(line_, sizeof line_, "Saved  ·  %s  ·  %s  ·  %.0f s", d->total > 0 ? b : a, d->site, secs < 1 ? 1 : secs);
        else snprintf(line_, sizeof line_, "%s", d->why[0] ? d->why : "It didn't save");
        pop_ring_at(d->t1, x + 109, y + 43, 8, c);
        icon_sc(d->state == 1 ? "check" : "xmark", x + 109, y + 43, 0.75f * pop_sc_at(d->t1), c);
        GROUP(0, 10 * (1 - e), 1, 0, 0, e);
        text_fit(x + 122, y + 48, c, 13, line_, pw - 150);
      }
      if (d->state) text_fit(x + 102, y + 68, FAINT, 12, d->site, pw - 130);
      else if (nsaveq) { char w[32]; snprintf(w, sizeof w, "%d more waiting", nsaveq); text_fit(x + 102, y + 84, FAINT, 12, w, pw - 130); }
    }
  }
  // (the heading over the list, on its own ground: rows scroll under it, not over it)
  vita2d_draw_rectangle(x + 2, 0, pw - 2, top - 4, SURF);
  grad(x + 2, top - 4, pw - 2, 10, SURF, 255, 0, 0);
  icon("save", x + 28, 30, ACC);
  title(x + 48, 38, TEXT, 22, "Downloads");
  if (ndl) { // (Clear: the finished ones taken off the list; one still coming stays)
    int cw = text_w(14, "Clear") + 28, cx = x + pw - cw - 14;
    GROUP(0, 0, sink(key_of(1, cx, 12), in.touching && !in.moved && in.down_x >= cx && in.down_x < cx + cw && in.down_y < 52), cx + cw / 2, 30, 1);
    rrect_round(cx, 12, cw, 36, 18, SURF2);
    text_center(cx + cw / 2, 35, TEXT, 14, "Clear");
    if (hit(cx, 8, cw, 44) || (in.pressed & SCE_CTRL_SQUARE)) clear_now = 1;
  }
  if (clear_now) {
    int m = 0;
    for (int k = 0; k < ndl; k++) { if (!dls[k].state) dls[m++] = dls[k]; else if (dls[k].thumb) free_later(dls[k].thumb); }
    ndl = m; dlp_scroll = dlp_v = 0; sfx(SFX_DELETE); in.tap = 0;
  }
  if ((in.tap && in.tap_x < x) || (in.pressed & SCE_CTRL_CIRCLE) ||
      (in.flicked && in.fvx > 0 && in.down_x > x && fabsf(in.fvx) > fabsf(in.fvy))) { dlp_open = 0; sfx(SFX_CLOSE); }
  dlp_seen = ndl;
  if (has_in) in_none(); else in = keep;
}
static int sw_nsfw = 5, sw_stars = 1, sw_notags; // (a save's level and stars, unless chosen: 5 and one star)
static char sw_cat[192];
static const char *save_category(void);
// ---------- the grid's quick menu: △ on a card, or a finger held on it ----------
// The card lifts out, a third bigger, over the others (dimmed), with a menu beside it: Save (straight
// to the vault, as the full view's Save does, with the usual choices) and Find similar. ↑↓ choose,
// ✕ do it, ○ or △ close; a tap on a row does it, a tap elsewhere closes.
static int qm_open, qm_post, qm_sel;
static unsigned qm_at;
static Spring qm_s; // (0 to 1: the card out of its place, and back)
static int wv_similar(const LvPost *p);
// (a save from the grid: the same job as the full view's, the picture fetched by the save itself)
// A save asked for: the post copied, the choices with it. 1: it has begun, and has the bytes; 0: not, or
// it waits its turn (its bytes fetched again then)
static int save_ask(int k, uint8_t *raw, size_t rawn) {
  const LvPost *p = &posts[k];
  save_trail(1, "asked: post %d of %d, %s, raw %u bytes, screen %d", k, nposts, p->ext, (unsigned)rawn, screen);
  if (is_saved(p)) { sfx_nope(); say("Already in your vault"); return 0; }
  if (is_saving(p)) { sfx_nope(); say("It's being saved already"); return 0; }
  if (!loaded_vault) { say("Open a vault first"); return 0; }
  int wait = saving || save_inflight;
  if (wait && nsaveq == (int)(sizeof saveq / sizeof *saveq)) { sfx_nope(); say("Enough are waiting to be saved: try again in a moment"); return 0; }
  WSave j;
  memset(&j, 0, sizeof j);
  if (!post_copy(p, &j.p)) { sfx_nope(); say("It couldn't be saved: memory is short"); return 0; }
  j.post = k; j.gen = wgen; j.which = vault_no; j.full = cfg.wfull;
  j.site = p->site1 > 0 && p->site1 <= LV_NSITES ? p->site1 - 1 : job_q.site;
  snprintf(j.cat, sizeof j.cat, "%s", sw_cat[0] ? sw_cat : save_category_for(j.site));
  j.nsfw = sw_nsfw; j.stars = sw_stars; j.notags = sw_notags;
  snprintf(j.own, sizeof j.own, "%s", sw_own);
  sw_nsfw = 5; sw_stars = 1; sw_own[0] = 0; // (the next save starts from the defaults again: level 5, one star)
  j.thumb = pic_copy(preview_of(k), 96);
  if (wait) { saveq[nsaveq++] = j; sfx(SFX_TICK); say("Queued: it saves after the one going"); return 0; }
  j.raw = raw; j.rawn = rawn;
  save_start(&j);
  return 1;
}
static void grid_save(int k) {
  if (k < 0 || k >= nposts || !save_ask(k, NULL, 0)) return;
  sfx(SFX_SAVED);
  say("Saving\u2026 (the Saves pane at the right edge shows it)");
}
static void qm_show(int k) { if (k < 0 || k >= nposts) return; qm_open = 1; qm_post = k; qm_sel = 0; qm_at = now_at(); sfx(SFX_OPEN); }
static int qm_has(int k) { return qm_s.x > 0.004f && k == qm_post && qm_post < nposts; } // (its card: out of its place)
// (over the grid, while it's up or on its way out; it has the input only while it's up)
static void draw_qm(float scroll) {
  if (qm_post < 0 || qm_post >= nposts || qm_post >= wgrid.n) { qm_open = 0; qm_s = (Spring){0, 0}; return; }
  const float t = spring(&qm_s, qm_open, qm_open ? 0.27f : 0.36f, qm_open ? 0.72f : 1, 0.003f), tt = cv_01(t);
  if (t <= 0 && !qm_open) return;
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(150 * tt)));
  // the card, lifted: a third bigger about its own middle, kept on the screen; it goes back into its place
  const Rect r = wgrid.r[qm_post];
  const float gx = r.x, gy = TOP + WEB_PAD + r.y - scroll, w = r.w * 1.3f, h = r.h * 1.3f;
  float x = gx + r.w / 2 - w / 2, y = gy + r.h / 2 - h / 2;
  // (the menu's room beside it: right if it fits, else left)
  const float mw = 236, mh = 2 * 58 + 16;
  int right = x + w + 14 + mw < W - 10;
  float minx = 10, maxx = W - 10 - w - (right ? mw + 14 : 0);
  if (!right) minx = 10 + mw + 14;
  if (x < minx) x = minx;
  if (x > maxx) x = maxx;
  if (y < 10) y = 10;
  if (y + h > H - 10) y = H - 10 - h;
  x = roundf(x); y = roundf(y);
  vita2d_texture *pv = preview_of(qm_post);
  {
    const float px = cv_mix(gx, x, t), py = cv_mix(gy, y, t), pw = cv_mix(r.w, w, t), ph = cv_mix(r.h, h, t);
    SOFT(t != 1);
    glow_box(px, py + 6, pw, ph, 14, 22, RGBA(0, 0, 0, (int)(150 * tt)));
    if (pv) { round_exp = 2; draw_cover_round(pv, px, py, pw, ph, 11.2f, RGBA(255, 255, 255, 255)); round_exp = 3.5f; }
    else if (qm_post < 0 || qm_post >= nposts || wstate[qm_post] == 3) blank_card(px, py, pw, ph, 12, "No preview");
    else skeleton(px, py, pw, ph, 12);
    ring9(px - 3, py - 3, pw + 6, ph + 6, with_alpha(ACC, (int)(255 * tt)));
  }
  // the menu: glass, two rows with icons, growing out from beside the card, its rows one after the other
  float mx = right ? x + w + 14 : x - 14 - mw, my = roundf(y + h / 2 - mh / 2);
  if (my < 10) my = 10;
  if (my + mh > H - 10) my = H - 10 - mh;
  const LvPost *pp = &posts[qm_post];
  int saved = is_saved(pp);
  const char *lab[2] = {saved ? "Saved" : is_saving(pp) ? "Saving…" : "Save", "Find similar"};
  const char *ic[2] = {"save", "search"};
  int act = -1;
  {
    GROUP((right ? -30 : 30) * (1 - t), 0, 0.86f + 0.14f * t, right ? mx : mx + mw, my + mh / 2, tt);
    rrect(mx - 1, my + 3, mw + 2, mh, 18, RGBA(0, 0, 0, 110));
    rrect(mx, my, mw, mh, 18, with_alpha(SURF, 250));
    sheen(mx, my, mw, mh, 18, 1, 0.5f, 20);
    { // (the light on the chosen row glides to it)
      const float ly = follow_from(key_of(24, 13, 13), my + 8 + qm_sel * 58, my + 8 + qm_sel * 58, 0.42f);
      SOFT(ly != floorf(ly));
      glass(mx + 8, ly, mw - 16, 50, 0);
    }
    for (int k = 0; k < 2; k++) {
      const float ry = my + 8 + k * 58, e = qm_open ? cv_out3(run(qm_at + 3 + k * 4, 16)) : 1, lit = on_off(key_of(24, 14, k), k == qm_sel);
      GROUP((right ? -1 : 1) * 24 * (1 - e), 0, 1, 0, 0, e);
      circle(mx + 36, ry + 25, 17, with_alpha(ACC, (int)(60 + 195 * lit)));
      icon(ic[k], mx + 36, ry + 25, mix_col(ACC, RGBA(20, 12, 16, 255), lit));
      text(mx + 64, ry + 31, k == 0 && saved ? DIM : TEXT, 17, lab[k]);
      if (qm_open && in.tap && in.tap_x >= mx && in.tap_x < mx + mw && in.tap_y >= ry && in.tap_y < ry + 54) { qm_sel = k; act = k; }
    }
    text_center((int)(mx + mw / 2), (int)(my + mh + 20), FAINT, 12, "✕ do it  ·  ○ close");
  }
  if (!qm_open) return;
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) { qm_sel ^= 1; sfx(SFX_TICK); }
  if (in.pressed & SCE_CTRL_CROSS) act = qm_sel;
  const int on_card = in.tap && act < 0 && in.tap_x >= x && in.tap_x < x + w && in.tap_y >= y && in.tap_y < y + h;
  int close = (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE)) || (in.tap && act < 0 && !on_card);
  if (on_card) { // (the lifted card tapped: its full view)
    qm_open = 0; qm_s = (Spring){0, 0}; wsel = qm_post; sfx(SFX_SELECT); web_view(qm_post, S_WEB);
  } else if (act == 0) { qm_open = 0; grid_save(qm_post); }
  else if (act == 1) { qm_open = 0; wv_similar(pp); }
  else if (close) { qm_open = 0; sfx(SFX_CLOSE); }
  in.pressed = 0; in.tap = 0; in.touching = 0; in.flicked = 0; in.ly = 0; in.lx = 0;
}
// (the save page's choices; -1 level: from the post's rating; "" category: the usual one)
// (the save page's choices: sw_nsfw, sw_stars, sw_notags, sw_cat, declared above)
static void wv_save(void) {
  if (wv >= nposts) return;
  // (a video needn't be here yet: its save goes on with the download, whatever is looked at meanwhile)
  int video = lv_post_is_video(&posts[wv]);
  if (!video && (wv_raw_post != wv || !wv_raw) && !is_saved(&posts[wv])) { say("Still loading\u2026"); return; }
  if (!save_ask(wv, video ? NULL : wv_raw, video ? 0 : wv_rawn)) return;
  if (!video) { wv_raw = NULL; wv_raw_post = -1; } // (the bytes handed over: the full view doesn't need them once shown)
  say(video ? "Saving\u2026 (it goes on whatever you watch meanwhile)" : "Saving\u2026");
}

static void library_grew(int before); // (app/lifecycle.c: the Library's per-item arrays follow the vault)
static void lib_locate(const char *page);
static void draw_bar(void);

// (a source of art that's mostly mild: its saves go to Softcore; the rest to Hentai)
static int site_mild(int site) {
  if (site < 0 || site >= LV_NSITES) return 0;
  static const char *MILD[] = {"Danbooru", "Yande.re", "Konachan", "Safebooru", "E-Shuushuu", "Sakugabooru", "Danbooru Comics"};
  for (unsigned k = 0; k < sizeof MILD / sizeof *MILD; k++) if (!strcmp(LV_SITES[site].name, MILD[k])) return 1;
  return 0;
}
static const char *save_category_for(int site) {
  if (cfg.save_cat[0]) return cfg.save_cat;
  return site_mild(site) ? "Softcore" : "Hentai";
}
static const char *save_category(void) {
  int site = wv >= 0 && wv < nposts && posts[wv].site1 > 0 && posts[wv].site1 <= LV_NSITES ? posts[wv].site1 - 1 : cfg.site;
  return save_category_for(site);
}

static void web_take_results(void) {
  // (the full view's picture: copied into its texture a slice a frame, then shown)
  if (wv_in.t) {
    vita2d_texture *t = stage_step(&wv_in, sceKernelGetProcessTimeWide(), wv_in_fine ? 2000 : 4000);
    if (t && wv_in_fine) fine_take(&wfine, t);
    else if (t) { release_tex(wv_tex); wv_tex = t; wv_tex_post = wv; if (wv_since && wv < nposts && !lv_post_is_video(&posts[wv])) { load_took(LD_PICTURE, wv_since); wv_since = 0; } }
  }
  dl_tick();
  if (trail_frames) { trail_frames--; save_trail(0, "main: a frame on, screen %d, %d items", screen, vault.n); } // (after a save: the frames after it)
  if ((!page_ready.ready && !nwdone) || !lock_now(&wmx)) return; // (nothing come: no lock taken, a look at two numbers)
  if (page_ready.ready) {
    LvPost *got = page_ready.posts;
    int count = page_ready.count, next = 0;
    if (page_ready.err[0] || !got) { snprintf(werr, sizeof werr, "%s", page_ready.err[0] ? page_ready.err : "No answer from the site"); wend = 1; more_failed(&wmore, page_ready.may); }
    else {
      wmore = (MoreAgain){0, 0};
      // (all of a page left out: the page after it's asked for, below, eight such in a row at most)
      static int bare;
      if (count || page_ready.page <= 1) bare = 0;
      if (count == 0 && (!page_ready.left || ++bare >= 8)) wend = 1;
      next = !count && !wend;
      // (one that's in the list already: the site's pages moved along by the ones added since, or they overlap)
      if (page_ready.page > 1 && nposts) {
        int kept = 0;
        for (int k = 0; k < count; k++) {
          int been = 0;
          for (int m = nposts - 1; m >= 0 && m >= nposts - 160 && !been; m--) been = posts[m].id == got[k].id && posts[m].site1 == got[k].site1;
          if (been) { lv_post_let(&got[k]); memset(&got[k], 0, sizeof got[k]); } else { if (kept != k) { got[kept] = got[k]; memset(&got[k], 0, sizeof got[k]); } kept++; }
        }
        static int same; // (all of them: the page after it, twice at most)
        if (kept || !count) same = 0; else if (++same < 3) next = 1; else { same = 0; wend = 1; }
        count = kept;
      }
      if (count > MAX_POSTS - nposts) count = MAX_POSTS - nposts;
      LvPost *np = realloc(posts, (nposts + count + 1) * sizeof *np);
      signed char *ns = realloc((void *)wstate, nposts + count + 1);
      short *nso = realloc(wslot_of, (nposts + count + 1) * sizeof *nso);
      if (np) posts = np;
      if (ns) wstate = ns;
      if (nso) wslot_of = nso;
      if (np && ns && nso) {
        for (int k = 0; k < count; k++) { posts[nposts + k] = got[k]; wstate[nposts + k] = 0; wslot_of[nposts + k] = -1; }
        // (the ones not taken: freed with the array below)
        if (count < page_ready.count) { for (int k = count; k < page_ready.count; k++) lv_post_let(&got[k]); }
        nposts += count;
        web_regrid();

        if (nposts > 0 && count && page_ready.page > 1) sfx(SFX_MORE);
        free(got);
        got = NULL;
        wpage = page_ready.page;
        if (nposts >= MAX_POSTS) { wend = 1; say("The first 2,000 are shown: a narrower search finds the rest"); }
      } else { wend = 1; snprintf(werr, sizeof werr, NO_MEMORY); more_failed(&wmore, 1); }
    }
    if (got) lv_posts_free(got, page_ready.count);
    page_ready.ready = 0;
    page_ready.posts = NULL;
    wloading = 0;
    // picking up where it was: more pages until the post it was on, then back to it
    if (resume_sel >= 0) {
      if (resume_sel < nposts && resume_sel < wgrid.n) {
        wsel = resume_sel;
        Rect r = wgrid.r[wsel];
        wscroll = r.y - 40 > 0 ? r.y - 40 : 0;
        resume_sel = -1;
      } else if (!wend && wpage < resume_pages) { wloading = 1; list_want = wpage + 1; pthread_cond_broadcast(&wcv); }
      else resume_sel = -1;
    }
    if (next && !wend && !wloading) { wloading = 1; list_want = wpage + 1; pthread_cond_broadcast(&wcv); }
  }
  // (at most six a frame, two while the grid is flung fast: the rest the next)
  int wcap = fabsf(wscroll_v) > 30 ? 2 : 6;
  int n = nwdone < wcap ? nwdone : wcap;
  static WDone got[24];
  memcpy(got, wdone, n * sizeof *got);
  memmove(wdone, wdone + n, (nwdone - n) * sizeof *wdone);
  nwdone -= n;
  if (n && nwwant) np_wake(&web_pics); // (room again for more of them)
  pthread_mutex_unlock(&wmx);
  for (int k = 0; k < n; k++) {
    WDone *d = &got[k];
    // (this frame's done enough: the rest back at the front, for the next)
    if (k > 0 && frame_busy()) {
      pthread_mutex_lock(&wmx);
      int rest = n - k;
      if (nwdone + rest <= 24) { memmove(wdone + rest, wdone, nwdone * sizeof *wdone); memcpy(wdone, got + k, rest * sizeof *got); nwdone += rest; pthread_mutex_unlock(&wmx); break; }
      pthread_mutex_unlock(&wmx); // (no room to put them back: done now after all)
    }
    // (a save is on the card whatever the search: only its vault matters, below)
    if (d->gen != wgen && d->kind != WD_SAVE) { free(d->px.rgba); free(d->a); free(d->b); gif_free(d->gif); continue; }
    // (a save going into the loaded vault, the vault taken by a thread writing a file with it: it and
    //  the rest back at the front for the next frame, the screen not held up waiting)
    int vlock = 0;
    if (d->kind == WD_SAVE && !d->err[0] && d->added.uid[0] && d->reads == index_reads && loaded_vault) {
      vlock = pthread_mutex_trylock(&vmx) == 0;
      if (!vlock) {
        pthread_mutex_lock(&wmx);
        int rest = n - k;
        if (nwdone + rest <= 24) { memmove(wdone + rest, wdone, nwdone * sizeof *wdone); memcpy(wdone, got + k, rest * sizeof *got); nwdone += rest; pthread_mutex_unlock(&wmx); break; }
        pthread_mutex_unlock(&wmx);
        pthread_mutex_lock(&vmx); vlock = 1; // (no room to put them back: waited for after all)
      }
    }
    if (d->kind == WD_PREVIEW) {
      if (d->post < nposts) {
        LvPost *p = &posts[d->post];
        if (d->w > 0) post_sized(d->post, d->w, d->h, 2);
        const int small = !d->larger && d->px.h + 1 < d->ah; // (a picture smaller than its card stays its own size: decode_exact)
        if (!d->larger) p->pv_h = small ? (short)d->px.h : 0;
        int s = tray_put(&web_tray, d->post, &d->px, d->ah, small);
        if (s >= 0) wslot_of[d->post] = (short)s;
        if (d->larger) p->larger = s >= 0 ? 2 : 0;
        wstate[d->post] = s >= 0 || tray_pic(&web_tray, wslot_of, d->post) ? 2 : web_tray.sheet[0] ? 0 : 3; // (no room this moment: asked for again)
      }
    } else if (d->kind == WD_SAMPLE && d->fine) {
      if (d->fine != wfine.ask) {} // (another picture's shown by now)
      else if (d->px.rgba && !wv_in.t && stage_put(&wv_in, screen_tex(1, d->px.w, d->px.h), &d->px)) wv_in_fine = 1;
      else fine_take(&wfine, NULL);
    } else if (d->kind == WD_SAMPLE) {
      if (d->post == wv) {
        wv_loading = 0;
        // (shown: the next one fetched ahead, if it's a picture and isn't already; a video never is)
        { int nx = wv + wv_dir;
          if (nx >= 0 && nx < nposts && ahead_ok() && !lv_post_is_video(&posts[nx])) { pthread_mutex_lock(&wmx); if (pf_post != nx && pf_busy != nx) pf_ask(nx); pthread_mutex_unlock(&wmx); } }
        wv_broke.may = d->may; snprintf(wv_broke.why, sizeof wv_broke.why, "%s", d->why);
        // (of a video being watched: wv_again's to say)
        if (d->err[0] && !(wv_vid && wv_stream && wv_stream->failed)) { snprintf(wv_err, sizeof wv_err, "%s", d->err); wv_failed = !(d->px.rgba); }
        if (d->px.rgba) { stage_drop(&wv_in); wv_in_fine = 0; stage_put(&wv_in, screen_tex(1, d->px.w, d->px.h), &d->px); }
        free(wv_raw);
        wv_raw = d->a; d->a = NULL;
        wv_rawn = d->an;
        wv_raw_post = d->post;
        snprintf(wv_ext, sizeof wv_ext, "%s", d->ext);
        // (a GIF: played, its frames on a thread of their own; the preview meanwhile)
        if (wv < nposts && (d->gif || post_gif(&posts[wv])) && wv_raw && !wv_gif) {
          wv_gif = gif_play_go(d->gif); d->gif = NULL;
          LOG("gif %dx%d -> %p\n", wv_gif ? wv_gif->w : 0, wv_gif ? wv_gif->h : 0, (void *)wv_gif);
          if (wv_gif) { wv_err[0] = 0; wv_failed = 0; }
          else snprintf(wv_err, sizeof wv_err, "This GIF couldn't be played: its preview is shown");
        }
      }
    } else if (d->kind == WD_SAVE) {
      save_trail(0, "main: result, err '%s', screen %d", d->err, screen);
      int mine = d->seq == save_seq; // (else: one stopped by hand, and the next has begun)
      if (mine) saving = 0;
      if (mine && ndl && dls[0].have <= 0 && d->added.path[0]) dls[0].have = d->added.size; // (too quick for the progress: the file's own size)
      if (mine) dl_end(!d->err[0] && d->added.uid[0], d->err[0] ? d->err : NULL);
      if (d->err[0] || !d->added.uid[0]) { if (mine) { sfx(SFX_ERROR); say(d->err[0] ? d->err : "It couldn't be saved"); } }
      else if (d->reads == index_reads && loaded_vault) {
        // Re-point LvNew's fixed buffers at d (the save thread's copy is gone by now).
        d->nw.name = d->name;
        d->nw.category = d->cat;
        d->nw.added = d->when;
        d->nw.collection = NULL;
        // on the card already (the save thread wrote it): now into the loaded vault
        int before = vault.n;
        if (!vlock) pthread_mutex_lock(&vmx); // (taken above)
        vlock = 0;
        int ok = d->nw.tags && d->nw.source && vault_join(&d->nw, &d->added) == 0; // (no memory for its tags: on the card with them, and not here without)
        pthread_mutex_unlock(&vmx);
        save_trail(0, "main: into the Library ok=%d (%d items)", ok, vault.n);
        if (ok) library_grew(before);
        save_trail(0, "main: library_grew");
        saved_add(d->nw.source);
        // (your own tags were picked in the save page, before it: no window after)
        save_trail(0, "main: tags window %s", cfg.notags ? "off" : "opened");
        char m[160];
        snprintf(m, sizeof m, "Saved to %s (%u KB)%s", d->cat, (unsigned)(d->an / 1024), ok ? "" : ": it shows when the vault is opened again");
        save_trail(0, "main: message made");
        sfx(SFX_SAVED);
        save_trail(0, "main: sound");
        say(m);
        save_trail(0, "main: said");
      }
      save_trail(0, "main: handled");
      trail_frames = 12;
      free((char *)d->nw.tags); d->nw.tags = NULL;
      free((char *)d->nw.source); d->nw.source = NULL;
    }
    free(d->px.rgba); gif_free(d->gif);
    free(d->a);
    free(d->b);
  }
}

static vita2d_texture *preview_of(int p) {
  Pic *q = p >= 0 && p < nposts ? tray_pic(&web_tray, wslot_of, p) : NULL;
  if (!q) return NULL;
  q->used = drawn_no;
  return &q->tex;
}
// The full view's picture till its own is here: the Browser's preview of it, or, opened from another page, its card's there
static vita2d_texture *ep_pic_of(int k), *fav_pic_of(int k); // (episodes.c, favs.c)
static vita2d_texture *small_of(int k) {
  vita2d_texture *t = preview_of(k);
  if (!t && wv_back != S_WEB) t = ep_pic_of(k);
  if (!t && wv_back != S_WEB) t = fav_pic_of(k);
  return t;
}
// (the height a post's card wants its picture at)
static int post_pic_h(int p) {
  if (p >= wgrid.n) return THUMB_H;
  int h = card_pic_h(wgrid.r[p].w, wgrid.r[p].h, post_shape(p));
  return h > 640 ? 640 : h;
}
// (whether one's to be asked for: it has none, or one made for another size of card)
static int preview_due(int p) {
  if (p < 0 || p >= nposts || wstate[p] == 1 || wstate[p] == 3) return 0;
  const Pic *q = tray_pic(&web_tray, wslot_of, p);
  return !q || !pic_fits(q, post_pic_h(p));
}
static void ask_previews(const int *list, int n) {
  if (web_tray.full_at && frame_no - web_tray.full_at < 30) n = 0; // (no room for more a moment ago)
  static int last[48], nlast = -1, last_gen = -1;
  if (n == nlast && last_gen == wgen && !memcmp(list, last, n * sizeof *list)) { // (as last frame)
    int unasked = 0;
    for (int k = 0; k < n && !unasked; k++) unasked = preview_due(list[k]);
    if (!unasked) return;
  }
  nlast = n < 48 ? n : 48; last_gen = wgen;
  memcpy(last, list, nlast * sizeof *list);
  // (the ones nearest the middle of the screen asked for first: what's being looked at comes first. In the full
  //  view they come in that order already, the one shown first: beside a video only its own is let through)
  int ord[48]; float dist[48]; int m = 0;
  float mid = wscroll + (H - TOP - BAR) / 2.0f;
  for (int k = 0; k < n && m < 48; k++) {
    float dd = screen == S_WEBVIEW ? k : list[k] < wgrid.n ? fabsf(wgrid.r[list[k]].y + wgrid.r[list[k]].h / 2 - mid) : 1e9f;
    int j = m++;
    while (j > 0 && dist[j - 1] > dd) { dist[j] = dist[j - 1]; ord[j] = ord[j - 1]; j--; }
    dist[j] = dd; ord[j] = list[k];
  }
  list = ord; n = m;
  if (!lock_now(&wmx)) { nlast = -1; return; }
  for (int k = 0; k < nwwant; k++) if (wwant[k] < nposts && wstate[wwant[k]] == 1) wstate[wwant[k]] = wslot_of[wwant[k]] >= 0 ? 2 : 0;
  nwwant = 0;
  for (int k = 0; k < n && nwwant < 48; k++)
    if (preview_due(list[k])) { wstate[list[k]] = 1; wwant_h[nwwant] = (short)post_pic_h(list[k]); wwant[nwwant++] = list[k]; }
  if (nwwant) np_wake(&web_pics);
  pthread_mutex_unlock(&wmx);
}

// The larger ones for the cards in sight, k first of n: those nearest the middle first, once it's all at rest
static void ask_larger(const int *list, int n, int from, int to) {
  static float at; static unsigned still;
  if (at != wscroll || in.touching || from != wlarge_from || to != wlarge_to) { at = wscroll; still = frame_no; }
  flag_set(wlarge_from, from); flag_set(wlarge_to, to);
  const int now = frame_no - still > 18 && !eco_on && !lean() && online_now();
  if (!n && !flag_get(nwlarge)) return;
  if (!lock_now(&wmx)) return;
  for (int k = 0; k < nwlarge; k++) if (wlarge[k] < nposts && posts[wlarge[k]].larger == 1) posts[wlarge[k]].larger = 0;
  nwlarge = 0;
  const float mid = wscroll + (H - TOP - BAR) / 2.0f;
  float far_[24];
  for (int j = 0; now && !nwwant && j < n && nwlarge < 24; j++) {
    const int k = list[j];
    if (k >= wgrid.n || posts[k].larger == 1 || posts[k].larger == 3) continue; // (on its way, or not to be had)
    if (pf_busy == k && preview_larger(&posts[k]) == posts[k].sample) continue;   // (the full view's fetching it ahead: from the card in a moment)
    const float d = k == wsel ? -1 : fabsf(wgrid.r[k].y + wgrid.r[k].h / 2 - mid);
    int i = nwlarge++;
    for (; i > 0 && far_[i - 1] > d; i--) { far_[i] = far_[i - 1]; wlarge[i] = wlarge[i - 1]; }
    far_[i] = d; wlarge[i] = (short)k;
  }
  for (int i = 0; i < nwlarge; i++) { posts[wlarge[i]].larger = 1; wlarge_h[i] = (short)post_pic_h(wlarge[i]); }
  if (nwlarge && wlarge_on < 2) np_wake(&web_pics);
  pthread_mutex_unlock(&wmx);
}

// ---------- the three kinds: pictures, videos, comics ----------
// Three small glass squares by the source button: the kind showing looks pressed in; another opens
// that kind's first source. Returns the room they took. active: 0 pictures, 1 videos, 2 comics.
static void vb_open(int k);
static int vb_src;
static void vb_open_grid(int k);
static void manga_open(int src);
static int mg_src_now(void);
static int sites_visible(int *vis), wv_site_now(void);
// (one whose list said no tags: its page's, once that has been read)
static void tags_from_page(int k) {
  if (k < 0 || k >= nposts || !posts[k].tags || posts[k].tags[0] || !posts[k].page || LV_SITES[wv_site_now()].kind != BK_R34X) return;
  char *t = page_tags_of(posts[k].page);
  if (!t) return;
  pthread_mutex_lock(&wmx);
  free(posts[k].tags); posts[k].tags = t;
  pthread_mutex_unlock(&wmx);
}
static void web_search(void), vb_open(int k), vb_open_grid(int k);
static int src_failing(int tab, const char *name), vsource_jav(int k), vsource_short(int k), vsource_listed(int k), vsource_site(int k), nvsources(void);
static const char *vsource_name(int k);
static int wvgrid, sheet, kind_up(void);
// "Taking long: try <next>?" with a countdown; ✕ or a tap switches now, it switches by itself at 0
static void src_next_offer(int y) {
  static unsigned shown_at, was_at; static int for_gen = -1;
  if (for_gen != (int)wgen) { for_gen = (int)wgen; shown_at = now_at(); }
  if (sheet != 0) shown_at += now_at() - was_at; // (a window's open over it: it waits)
  was_at = now_at();
  // (the next of the same kind: clips after clips, pictures after pictures; not one that didn't answer when they were checked, nor one whose key isn't there)
  const int video = wvgrid >= 0, kind = video && vsource_short(wvgrid);
  int vis[LV_MAX_SITES], nv = video ? nvsources() : sites_visible(vis), at = 0, next = -1;
  for (int k = 0; k < nv; k++) if (video ? k == wvgrid : vis[k] == cfg.site) at = k;
  for (int pass = 0; pass < 2 && next < 0; pass++) for (int j = 1; j < nv && next < 0; j++) {
    const int k = (at + j) % nv, site = video ? vsource_site(k) : vis[k];
    if (site < 0 || (video && (vsource_short(k) != kind || !vsource_listed(k) || site == cfg.site)) || (LV_SITES[site].needs_key == 1 && !wkeys[site][0])) continue;
    if (!pass && src_failing(video, video ? vsource_name(k) : LV_SITES[site].name)) continue;
    next = k;
  }
  if (next < 0) return;
  int left = 5 - (int)((now_at() - shown_at) / 60);
  char l[120];
  snprintf(l, sizeof l, "Try %s instead?  (%d)", video ? vsource_name(next) : LV_SITES[vis[next]].name, left < 0 ? 0 : left);
  int bw = text_w(16, l) + 48, bx = W / 2 - bw / 2;
  const float e = cv_out3(run(shown_at, 18));
  GROUP(0, 20 * (1 - e), (0.94f + 0.06f * e) * sink(key_of(1, bx, y), in.touching && !in.moved && in.down_x >= bx && in.down_x < bx + bw && in.down_y >= y && in.down_y < y + 44), W / 2, y + 22, e);
  glass(bx, y, bw, 44, 0);
  text_center(W / 2, y + 28, TEXT, 16, l);
  { SOFT(1); rrect(bx + 16, y + 38, (bw - 32) * run(shown_at, 300), 3, 1, ACC); } // (the countdown, filling)
  if (hit(bx, y, bw, 44) || (in.pressed & SCE_CTRL_CROSS) || left <= 0) {
    in.pressed = 0; sfx(SFX_OPEN); for_gen = -1;
    if (video) { if (kind) vb_open(next); else vb_open_grid(next); return; }
    cfg.site = vis[next];
    if (!LV_SITES[cfg.site].hot && cfg.wsort == LV_SORT_HOT) cfg.wsort = LV_SORT_LATEST;
    web_search();
  }
}
static int wvgrid = -1; // (declared above. A short-video source shown as the Browser's own fast grid, its videos as cards: its index; -1 the photo Browser)
// (the photo Browser's own search, site and order, kept aside while a video row's are in their place:
//  back when the Browser is gone to on its own, never the row's category left in its search bar)
static struct { char q[sizeof cfg.wquery]; int site, sort, span, on; } wq_stash;
static void wq_stash_now(void) {
  if (wq_hidden || wq_stash.on) return;
  snprintf(wq_stash.q, sizeof wq_stash.q, "%s", cfg.wquery);
  wq_stash.site = cfg.site; wq_stash.sort = cfg.wsort; wq_stash.span = cfg.wspan; wq_stash.on = 1;
}
// (the settings file gets the Browser's own, not the row's; read only: it may be written from the
//  power callback's thread)
static void wq_config_values(char *q, size_t cap, int *site, int *sort, int *span) {
  int own = wq_hidden && wq_stash.on;
  snprintf(q, cap, "%s", own ? wq_stash.q : wq_hidden ? "" : cfg.wquery);
  *site = own ? wq_stash.site : cfg.site; *sort = own ? wq_stash.sort : cfg.wsort; *span = own ? wq_stash.span : cfg.wspan;
}
static void wq_unhide(void) {
  wvgrid = -1;
  if (!wq_hidden) return;
  wq_hidden = 0;
  if (wq_stash.on) { snprintf(cfg.wquery, sizeof cfg.wquery, "%s", wq_stash.q); cfg.site = wq_stash.site; cfg.wsort = wq_stash.sort; cfg.wspan = wq_stash.span; }
  else cfg.wquery[0] = 0;
  wq_stash.on = 0;
}
static void ep_open_page(void);         // (episodes.c)
static void cm_open_page(void), cm_main_from(int k); // (comics.c)
static int vb_first_of(int want_short); // (vbrowse.c: the first video source of that length)
static int vsource_short(int k);
// the Browser's kinds, side by side: Pictures, Clips (short videos), Episodes (long ones), Comics
static unsigned kind_said_at; static float kind_said_x, kind_said_y; static const char *kind_said; // (the kind just chosen: its name, for a moment, as the Library's modes)
static void kind_name(void) { // (over the page, once that's drawn)
  static SaidName s;
  if (!kind_said || !(screen == S_WEB || screen == S_VIDEOS || screen == S_MANGA || screen == S_COMICS)) { kind_said = NULL; return; }
  GROUP(0, 0, 1, 0, 0, 1 - chrome_hide);
  if (!said_name(&s, kind_said, kind_said_at, kind_said_x, 8, kind_said_y)) kind_said = NULL;
}
// (what's at the header's left is always as wide as "yande.re" needs, a source's button or a page's name, so the kinds beside it
//  are at one place on all four pages)
static int head_left_w(void) { static int w, of; const int t = text_w(17, "yande.re"); if (of != t) { of = t; w = 5 + 36 + 9 + t + 30; } return w; }
#define KINDS_X (10 + head_left_w() + 8)
static int kind_buttons(int x, int y, int active) {
  static const char *const NAMES[4] = {"Pictures", "Clips", "Episodes", "Comics"};
  static const char *ic[4] = {"kind_image", "kind_clip", "kind_camera", "kind_book"}; // (filled, 28 px)
  const int s = 50, h = 44, gap = 6; // (wider than high: easier to hit)
  // (the pressed-in well glides from the kind left to the one chosen; that one pops as it lands,
  //  its icon springing up and a ring of the accent spreading from it)
  static Spring wl, wr; static int last = -1; static unsigned land_at; // (its two sides: the one ahead goes faster, so it stretches on the way)
  const float to = x + active * (s + gap);
  if (last < 0 || fabsf(wl.x - to) > 4 * (s + gap)) { wl = (Spring){to, 0}; wr = (Spring){to + s, 0}; }
  if (active != last) { if (last >= 0) { land_at = kind_said_at = now_at(); kind_said = NAMES[active & 3]; } last = active; }
  if (kind_said) { kind_said_x = x + active * (s + gap) + s / 2.0f; kind_said_y = y + h + 2; }
  { const int right = to > wl.x; spring(&wl, to, right ? 0.26f : 0.42f, 1, 0.2f); spring(&wr, to + s, right ? 0.42f : 0.26f, 1, 0.2f); }
  for (int k = 0; k < 4; k++) { // (the raised buttons)
    int bx = x + k * (s + gap);
    rrect(bx, y + 2, s, h, 13, RGBA(0, 0, 0, 70));
    rrect(bx, y, s, h, 13, SURF2);
    sheen(bx, y, s, h, 13, 1, 0.55f, 24);
  }
  if (active >= 0 && active < 4) { // (the well, where it is on its way)
    const float bx = wl.x, bw = wr.x - wl.x;
    SOFT(wl.x != to || wr.x != to + s);
    rrect(bx, y, bw, h, 13, mix_col(SURF2, RGBA(0, 0, 0, 255), 0.45f));
    shade_box(roundf(bx) + 1, y + 1, roundf(bw) - 2, h - 2, 15, 1, h * 0.5f, RGBA(0, 0, 0, 100), 0);
    rrect(bx + 6, y + h - 3, bw - 12, 1.5f, 0.75f, with_alpha(ACC, 160));
  }
  for (int k = 0; k < 4; k++) {
    int bx = x + k * (s + gap), on = k == active;
    float cx = bx + s / 2.0f, cy = y + h / 2.0f + (on ? 1 : 0);
    if (on) pop_ring_at(land_at, cx, cy, h / 2.0f, ACC);
    const float lit = on_off(key_of(24, 22, k), on);
    GROUP(0, 0, (on ? 2 - pop_sc_at(land_at) : 1) * sink(key_of(1, bx, y), !on && in.touching && !in.moved && in.down_x >= bx && in.down_x < bx + s && in.down_y >= y - 4 && in.down_y < y + h + 4), cx, cy, 1); // (springing up past its size, then settling)
    icon(ic[k], cx, cy, mix_col(DIM, ACC, cv_01(lit)));
    if ((!on || (k == 2 && screen == S_WEB) || (k == 3 && screen == S_MANGA)) && hit(bx, y - 4, s, h + 8)) { // (a source's own list: back to the page)
      sfx(SFX_TAB); in.tap = 0;
      if (k == 0) { screen = S_WEB; if (wq_hidden || wvgrid >= 0) { wq_unhide(); web_search(); } }
      else if (k == 1) { int v = vb_first_of(1); if (v >= 0) vb_open(v); }
      else if (k == 2) ep_open_page();
      else cm_open_page();
    }
  }
  return 4 * s + 3 * gap;
}

// ---------- sheets: the sites, and the filter ----------

enum { SH_NONE, SH_SITES, SH_FILTER, SH_SEARCH, SH_FIND };
static int sheet, sheet_sel;

// (the video sources: vbrowse.c)
static int nvsources(void);
static const char *vsource_name(int k);
static const char *vsource_icon(int k);
static const char *vsource_about(int k);
static int vsource_blocked(int k);
static int vsource_short(int k);
static void vb_open(int k);
static int vsrc_has_site(const char *site);
static int vsrc_add(const char *site, const char *tags);
static int vsrc_is_added(int k);
static const char *vsource_tags(int k);
static int vsource_site(int k);
static void vsrc_remove(int k);
// (the manga sources: manga_ui.c)
static const char *msource_name(int k);
static const char *msource_icon(int k);
static const char *msource_about(int k);
static int nmsources(void);
static int msource_kind(int k);
static int mg_src_now(void);
static void manga_open(int src);
static int vb_cur = -1;
// sites added by hand (ux0:data/LWDV00001/web_sites.txt: "<name>\t<kind>\t<address>" a line)
// The sites offered (not the hidden ones), in order: tile k is site vis[k]
static int sites_visible(int *vis) {
  int n = 0;
  // (the boorus first, then the image sites)
  // (Yande.re first: the default)
  // (then Konachan, so it's always in sight on the first page)
  for (int k = 0; k < LV_NSITES; k++) if (!LV_SITES[k].hidden && !strcmp(LV_SITES[k].name, "Yande.re")) vis[n++] = k;
  for (int k = 0; k < LV_NSITES; k++) if (!LV_SITES[k].hidden && !strcmp(LV_SITES[k].name, "Konachan")) vis[n++] = k;
  for (int pass = 0; pass < 2; pass++)
    for (int k = 0; k < LV_NSITES; k++) if (!LV_SITES[k].hidden && lv_site_is_booru(&LV_SITES[k]) == !pass && strcmp(LV_SITES[k].name, "Yande.re") && strcmp(LV_SITES[k].name, "Konachan")) vis[n++] = k;
  return n;
}
static void custom_sites_load(void) {
  Lines f = kept_lines(DATA "/web_sites.txt");
  char ln[300];
  while (line_next(&f, ln, sizeof ln)) {
    ln[strcspn(ln, "\r\n")] = 0;
    char *a = strchr(ln, '\t'), *b = a ? strchr(a + 1, '\t') : NULL;
    if (!a || !b) continue;
    *a = 0; *b = 0;
    lv_booru_add_site(ln, atoi(a + 1), b + 1);
  }
  lines_end(&f);
  // (more sites are built in now: your own moved along, in the config and in the lists of searches)
  if (site_base < LV_NBUILTIN) {
    if (cfg.site >= site_base) cfg.site += LV_NBUILTIN - site_base;
    wlist_base = site_base;
    wlists_load();
    wlist_save(DATA "/web_recent.txt", wrecent, nwrecent);
    wlist_save(DATA "/web_marks.txt", wmarks, nwmarks);
    site_base = LV_NBUILTIN;
    cfg_save();
  }
  if (cfg.site >= LV_NSITES || LV_SITES[cfg.site].hidden) cfg.site = 1; // (Yande.re: the default)
}
static void custom_sites_save(void) {
  MemF f = {0};
  for (int k = LV_NBUILTIN; k < LV_NSITES; k++) mf_printf(&f, "%s\t%d\t%s\n", LV_SITES[k].name, LV_SITES[k].kind, LV_SITES[k].base);
  file_save(DATA "/web_sites.txt", &f);
}
// One taken out: those after it are a place further up, and so is what's kept by their numbers
static void custom_site_remove(int gone) {
  wlists_load();
  pthread_mutex_lock(&wmx);
  if (lv_booru_remove_site(gone) != 0) { pthread_mutex_unlock(&wmx); return; }
  memmove(wkeys + gone, wkeys + gone + 1, (size_t)(LV_MAX_SITES - 1 - gone) * sizeof *wkeys);
  wkeys[LV_MAX_SITES - 1][0] = 0;
  if (job_q.site > gone) job_q.site--;
  for (int k = 0; k < nposts; k++) if (posts[k].site1 > gone + 1) posts[k].site1--;
  pthread_mutex_unlock(&wmx);
  for (int l = 0; l < 2; l++) {
    WSearch *a = l ? wmarks : wrecent;
    int *n = l ? &nwmarks : &nwrecent, left = 0;
    for (int k = 0; k < *n; k++) if (a[k].site != gone) { WSearch s = a[k]; if (s.site > gone) s.site--; a[left++] = s; }
    *n = left;
  }
  wlist_save(DATA "/web_recent.txt", wrecent, nwrecent);
  wlist_save(DATA "/web_marks.txt", wmarks, nwmarks);
  wkeys_save();
  custom_sites_save();
  if (wq_stash.on) { if (wq_stash.site > gone) wq_stash.site--; else if (wq_stash.site == gone) { wq_stash.site = 1; wq_stash.q[0] = 0; } }
  if (cfg.site > gone) cfg.site--;
  else if (cfg.site == gone) { if (wq_hidden && wq_stash.on) wq_unhide(); else { cfg.site = 1; wq_unhide(); } web_search(); } // (the one that was open: Yande.re, the default)
  cfg_save();
}
// Adding one: which of the four kinds answers at the address (on a thread of its own)
static char add_base[160];
static volatile int add_state; // 0 idle, 1 asking, 2 found (add_kind), 3 none
static volatile int add_kind;
static void *add_main(void *arg) {
  (void)arg;
  LvMany *m = lv_many_new(4);
  static const int order[4] = {BK_E621, BK_DANBOORU, BK_MOEBOORU, BK_GELBOORU};
  int is[4] = {-1, -1, -1, -1}, asked = 0, found = -1; // (is: 1 that kind answers, 0 it doesn't, -1 not known yet)
  while (m && found < 0) {
    while (asked < 4 && lv_many_room(m) > 0) {
      char url[300];
      lv_booru_probe_url(order[asked], add_base, url, sizeof url);
      if (!lv_many_add(m, url, NULL, 2u << 20, NULL, (void *)(intptr_t)(asked + 1))) is[asked] = 0;
      asked++;
    }
    LvGot g;
    if (lv_many_next(m, 200, &g)) {
      const int k = (int)(intptr_t)g.tag - 1;
      is[k] = g.st == 200 && g.b && lv_booru_probe(order[k], (const char *)g.b, g.n);
      free(g.b);
    }
    // (the first of them that fits, all before it known not to)
    int k = 0;
    while (k < 4 && is[k] == 0) k++;
    if (k == 4) break;
    if (is[k] == 1) found = order[k];
  }
  lv_many_free(m);
  add_kind = found;
  flag_set(add_state, found >= 0 ? 2 : 3);
  return NULL;
}
static void add_site_start(const char *typed) {
  if (add_state == 1) return;
  char b[160];
  snprintf(b, sizeof b, "%s%s", strncmp(typed, "http", 4) ? "https://" : "", typed);
  size_t n = strlen(b);
  while (n && (b[n - 1] == '/' || b[n - 1] == ' ')) b[--n] = 0;
  snprintf(add_base, sizeof add_base, "%s", b);
  add_state = 1;
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 256 * 1024);
  if (pthread_create(&t, &at, add_main, NULL) == 0) pthread_detach(t);
  else add_state = 3;
  say("Looking at the site…");
}
// (once a frame from the Browser: a site found is added and opened)
static void add_site_poll(void) {
  const int st = flag_get(add_state);
  if (st < 2) return;
  if (st == 2) {
    // its name: the address without https:// and www.
    const char *h = strstr(add_base, "://");
    h = h ? h + 3 : add_base;
    if (!strncmp(h, "www.", 4)) h += 4;
    char name[48];
    snprintf(name, sizeof name, "%.*s", (int)strcspn(h, "/"), h);
    if (lv_booru_add_site(name, add_kind, add_base) == 0) {
      custom_sites_save();
      cfg.site = LV_NSITES - 1;
      sfx(SFX_DONE);
      say("Site added");
      web_search();
    } else { sfx_nope(); say("No room for more sites"); }
  } else { sfx(SFX_ERROR); say("That address doesn't answer like a booru (Danbooru, Moebooru, Gelbooru or e621 kinds)"); }
  add_state = 0;
}

// ---------- finding sources: the lists other booru tools keep, read on the Vita ----------
// gallery-dl's supported sites, the "booru" library's sites.json and Grabber's site lists
// (discover.c), merged; each site found then asked once, as the Browser would (does it answer, and
// with videos?). Pictures: the sites not here yet. Videos: those, and the sites here with videos that
// the video browser hasn't got yet. One press adds one.
typedef struct {
  LvCand c;
  int site;   // (one of LV_SITES already: its place; -1 a new one)
  int state;  // 0 to ask, 1 asking, 2 answers, 3 doesn't answer (why), 4 added (pictures), 5 added (videos)
  int videos; // (of the latest 40)
  char why[40];
} FRow;
#define FROWS 48
static FRow frows[FROWS];
static int nfrows;
static volatile int find_state; // 0 not yet, 1 reading the lists, 2 asking the sites, 3 done
static volatile int find_lists;  // (the lists read)
static volatile int find_cached; // (none read: the last look's, from the card)
#define FIND_LISTS 6
static int find_tab, find_sel;
static float find_scroll;
static pthread_mutex_t fdmx = PTHREAD_MUTEX_INITIALIZER;
static const char *video_tags_for(int kind) { return kind == BK_DANBOORU ? "filetype:mp4" : kind == BK_GELBOORU ? "video" : ""; }
static void draw_letter_icon(int x, int y, int sz, const char *name);
static const char *KIND_NAMES[] = {"Danbooru", "Gelbooru", "Moebooru", "e621"};
static LvSite find_sites[LV_MAX_SITES];
static int find_nsites;
static void find_read(int k, const uint8_t *b, size_t bn, LvCand *c, int *n) { // (list k's sites added to those in c)
  if (k < 0 || k >= FIND_LISTS) return;
  if (k == 0) lv_disc_gallerydl((char *)b, bn, c, n, 160);
  else if (k == 1) lv_disc_boorujs((char *)b, bn, c, n, 160);
  else if (k == 2) lv_disc_pybooru((char *)b, bn, c, n, 160);
  else lv_disc_lines((char *)b, bn, LV_GRABBER_KINDS[k - 3], c, n, 160);
}
// (one site being asked, its latest 40 first, then for its videos)
typedef struct { int k, pass, videos, state; const char *key; LvSite site; FRow r; char why[40]; } FindOn;
static int find_ask(LvMany *m, FindOn *o) {
  char url[600];
  lv_booru_url_ex(&o->site, o->pass ? video_tags_for(o->site.kind) : "", LV_R_ALL, LV_SORT_LATEST, 0, o->key, 0, url, sizeof url);
  return lv_many_add(m, url, NULL, 4u << 20, NULL, o);
}
static void find_told(const FindOn *o) {
  pthread_mutex_lock(&fdmx);
  frows[o->k].state = o->state; frows[o->k].videos = o->videos;
  snprintf(frows[o->k].why, sizeof frows[o->k].why, "%s", o->why);
  pthread_mutex_unlock(&fdmx);
}
static void *find_main(void *arg) {
  (void)arg;
  LvMany *m = lv_many_new(4);
  static LvCand c[160];
  int n = 0;
  // the lists (each from GitHub, else jsDelivr's copy of it), several at once, then read in their order
  uint8_t *body[FIND_LISTS] = {0};
  size_t bodyn[FIND_LISTS] = {0};
  for (int attempt = 0; attempt < 2 && m; attempt++) {
    int next = 0;
    while (next < FIND_LISTS || lv_many_running(m)) {
      while (next < FIND_LISTS && lv_many_room(m) > 0) {
        const int k = next++;
        char url[300], mirror[300];
        if (k == 0) snprintf(url, sizeof url, "%s", LV_INDEX_GALLERYDL);
        else if (k == 1) snprintf(url, sizeof url, "%s", LV_INDEX_BOORUJS);
        else if (k == 2) snprintf(url, sizeof url, "%s", LV_INDEX_PYBOORU);
        else snprintf(url, sizeof url, "%s%s/sites.txt", LV_INDEX_GRABBER, LV_GRABBER_DIRS[k - 3]);
        lv_disc_mirror(url, mirror, sizeof mirror);
        if (!body[k] && (!attempt || mirror[0])) lv_many_add(m, attempt ? mirror : url, NULL, 4u << 20, NULL, (void *)(intptr_t)(k + 1));
      }
      LvGot g;
      if (!lv_many_next(m, 200, &g)) continue;
      const int k = (int)(intptr_t)g.tag - 1;
      int good = g.st == 200 && g.b && g.n > 10;
      // (the big lists answering with nothing readable count as not read: the mirror is tried)
      if (good && k < 2) { static LvCand look[160]; good = 0; find_read(k, g.b, g.n, look, &good); }
      if (good) { body[k] = g.b; bodyn[k] = g.n; find_lists++; } else free(g.b);
    }
  }
  for (int k = 0; k < FIND_LISTS; k++) if (body[k]) { find_read(k, body[k], bodyn[k], c, &n); free(body[k]); }
  // what was found, kept for next time; nothing read: what was found last time
  {
    static char buf[24000];
    if (n >= 3) {
      size_t len = lv_disc_save(c, n, buf, sizeof buf);
      FILE *f = fopen(DATA "/finder_cache.txt", "w");
      if (f) { fwrite(buf, 1, len, f); fclose(f); }
    } else {
      FILE *f = fopen(DATA "/finder_cache.txt", "r");
      if (f) { size_t len = fread(buf, 1, sizeof buf - 1, f); buf[len] = 0; fclose(f); if (lv_disc_load(buf, c, &n, 160) > 0) find_cached = 1; }
    }
  }
  // the rows: the sites found that aren't here; then the ones here, for their videos (from the copy
  // of the sites made when the finder opened: the list can change on the drawing thread meanwhile)
  static FRow made[FROWS];
  int nm = 0;
  memset(made, 0, sizeof made);
  for (int k = 0; k < n && nm < FROWS; k++) {
    int here = 0;
    for (int s = 0; s < find_nsites && !here; s++) here = lv_disc_same_site(find_sites[s].base, c[k].base) && !find_sites[s].preset;
    if (here) continue;
    FRow *r = &made[nm++];
    r->c = c[k]; r->site = -1;
  }
  for (int s = 0; s < find_nsites && nm < FROWS; s++) {
    const LvSite *st = &find_sites[s];
    if (st->hidden || st->preset || st->kind == BK_E621 || vsrc_has_site(st->name)) continue;
    FRow *r = &made[nm++];
    snprintf(r->c.name, sizeof r->c.name, "%s", st->name);
    snprintf(r->c.base, sizeof r->c.base, "%s", st->base);
    r->c.kind = st->kind; r->site = s;
  }
  pthread_mutex_lock(&fdmx);
  memcpy(frows, made, sizeof made[0] * (size_t)nm); nfrows = nm;
  find_state = 2;
  pthread_mutex_unlock(&fdmx);
  // each asked, as the Browser would: the latest 40, and how many are videos. Four at a time
  FindOn on[4];
  memset(on, 0, sizeof on);
  for (int i = 0; i < 4; i++) on[i].k = -1;
  lv_many_set_apart(m, 1);
  int next = 0;
  while (m && (next < nfrows || lv_many_running(m))) {
    while (next < nfrows && lv_many_room(m) > 0) {
      int i = 0;
      while (i < 3 && on[i].k >= 0) i++;
      FindOn *o = &on[i];
      memset(o, 0, sizeof *o);
      o->k = next++;
      pthread_mutex_lock(&fdmx);
      o->r = frows[o->k];
      frows[o->k].state = 1;
      pthread_mutex_unlock(&fdmx);
      o->site = (LvSite){.name = o->r.c.name, .kind = o->r.c.kind, .base = o->r.c.base};
      if (o->r.site >= 0) o->site = find_sites[o->r.site];
      o->key = o->r.site >= 0 && wkeys[o->r.site][0] ? wkeys[o->r.site] : NULL;
      o->state = 3;
      snprintf(o->why, sizeof o->why, o->site.needs_key == 1 && !o->key ? "needs an account key" : "doesn't answer");
      if ((o->site.needs_key == 1 && !o->key) || !find_ask(m, o)) { find_told(o); o->k = -1; }
    }
    LvGot g;
    if (!lv_many_next(m, 200, &g)) continue;
    FindOn *o = g.tag;
    int np = 0;
    LvPost *p = g.st == 200 && g.b ? lv_booru_parse(&o->site, (char *)g.b, g.n, LV_R_ALL, &np) : NULL;
    if (!o->pass) {
      if (p && np > 0) o->state = 2;
      else if (g.st == 403 || g.st == 503 || (g.b && lv_page_asks((char *)g.b))) snprintf(o->why, sizeof o->why, "browser check (Cloudflare)");
      else if (g.st == 200) snprintf(o->why, sizeof o->why, "answers, but not as a booru");
    } else for (int q = 0; q < np; q++) o->videos += lv_post_is_video(&p[q]);
    lv_posts_free(p, np);
    free(g.b);
    if (o->state == 2 && !o->pass++ && find_ask(m, o)) continue;
    find_told(o);
    o->k = -1;
  }
  lv_many_free(m);
  flag_set(find_state, 3);
  return NULL;
}
static void find_open(int tab) {
  find_tab = tab; find_sel = 0; find_scroll = 0;
  sheet = SH_FIND;
  if (find_state == 1 || find_state == 2) return; // (still going)
  find_state = 1; find_lists = 0; find_cached = 0;
  memcpy(find_sites, LV_SITES, sizeof find_sites); find_nsites = LV_NSITES;
  nvsources(); // (the video sources read here, on this thread: the finder's thread only looks at them)
  pthread_mutex_lock(&fdmx); nfrows = 0; pthread_mutex_unlock(&fdmx);
  lv_net_warm(); // (on a thread of its own; the rest on the worker that fetches)
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 256 * 1024);
  if (pthread_create(&t, &at, find_main, NULL) == 0) pthread_detach(t);
  else { find_state = 3; say("It couldn't start"); }
}
// the rows a tab shows (into list: places in frows)
static int find_rows(int tab, int *list) {
  int m = 0;
  for (int k = 0; k < nfrows; k++) {
    const FRow *r = &frows[k];
    if (tab == 0 && r->site < 0) list[m++] = k;
    else if (tab == 1 && (r->state <= 1 || r->videos > 0 || r->state == 5) && (r->state != 3)) list[m++] = k;
  }
  return m;
}
static void find_add(int k) {
  FRow *r = &frows[k];
  if (r->state != 2) {
    if (r->state < 2) say("Still asking that site…");
    else if (r->state == 3) { sfx(SFX_ERROR); char m[96]; snprintf(m, sizeof m, "%s %s", r->c.name, r->why); say(m); }
    return;
  }
  int site = r->site;
  if (site < 0) {
    for (int s = 0; s < LV_NSITES; s++) if (lv_disc_same_site(LV_SITES[s].base, r->c.base) && !LV_SITES[s].preset) site = s;
    if (site < 0) {
      if (lv_booru_add_site(r->c.name, r->c.kind, r->c.base) != 0) { sfx_nope(); say("No room for more sites (□ in the switcher removes one)"); return; }
      custom_sites_save();
      site = LV_NSITES - 1;
    }
  }
  if (find_tab == 1) {
    if (vsrc_add(LV_SITES[site].name, video_tags_for(LV_SITES[site].kind)) != 0) { sfx_nope(); say("It's there already, or there's no room for more"); return; }
    r->state = 5;
    sfx(SFX_DONE);
    char m[96]; snprintf(m, sizeof m, "%s added to the video sources", LV_SITES[site].name); say(m);
  } else {
    r->state = 4;
    sfx(SFX_DONE);
    char m[96]; snprintf(m, sizeof m, "%s added to the sites", LV_SITES[site].name); say(m);
  }
  r->site = site;
}
// ---------- your own video source: a site, its tags, a name ----------
// (from the finder's Videos side: ←→ the site, ✕ on Tags or Name to type, then Add; it's a source
//  like the others, with its rows, and □ in the switcher removes it)
static int own_open, own_sel;
static char own_tags[64], own_title[48];
static char own_addr[160]; static int own_kind; // (your own source: its address and how it answers)
static int vsrc_add_own(const char *site, const char *tags, const char *title);
static void own_window_open(void) { own_open = 1; own_sel = 0; own_tags[0] = 0; own_title[0] = 0; own_addr[0] = 0; own_kind = 1; sfx(SFX_OPEN); }
static void draw_own_window(void) {
  static const char *const PROTO[4] = {"Danbooru", "Gelbooru", "Moebooru (yande.re-like)", "e621"};
  const int ww = 640, wh = 420, wx = (W - ww) / 2, wy = (H - wh) / 2;
  WINDOW(114, GO_DOWN, wx, wy, ww, wh);
  popup_backdrop(130, win_up);
  rrect(wx, wy + 4, ww, wh, 24, RGBA(0, 0, 0, 90));
  rrect(wx, wy, ww, wh, 24, SURF);
  sheen(wx, wy, ww, wh, 24, 1, 80.0f / wh, 16);
  icon("plus", wx + 32, wy + 32, ACC);
  title(wx + 54, wy + 40, TEXT, 23, "Your own source");
  text(wx + 24, wy + 82, DIM, 14, "Any site that answers like one of these: its name, its address, how it answers.");
  const char *lab[4] = {"1  Name", "2  Address", "3  Answers as", "4  Tags"};
  char val[4][160];
  snprintf(val[0], 160, "%s", own_title[0] ? own_title : "\u2715 to type (what it's called)");
  snprintf(val[1], 160, "%s", own_addr[0] ? own_addr : "\u2715 to type (like https://example.booru.org)");
  snprintf(val[2], 160, "\u2039  %s  \u203a", PROTO[own_kind]);
  snprintf(val[3], 160, "%s", own_tags[0] ? own_tags : "\u2715 to type (optional: video, or what it's about)");
  for (int k = 0; k < 4; k++) {
    int ry = wy + 98 + k * 58, empty = (k == 0 && !own_title[0]) || (k == 1 && !own_addr[0]) || (k == 3 && !own_tags[0]);
    const float e = win_item(k + 1);
    GROUP(0, 24 * (1 - e), 1, 0, 0, e);
    rrect(wx + 16, ry, ww - 32, 50, 16, with_alpha(SURF2, 150));
    if (!k) { const float to = wy + 98 + own_sel * 58, gy = follow_from(key_of(25, 12, 1), to, to, 0.42f); SOFT(gy != to); glass(wx + 16, gy, ww - 32, 50, 0); } // (the light on the chosen row, gliding to it)
    text(wx + 34, ry + 32, DIM, 15, lab[k]);
    text_fit(wx + 170, ry + 32, empty ? FAINT : TEXT, 16, val[k], ww - 210);
    if (hit(wx + 16, ry, ww - 32, 50)) {
      own_sel = k;
      if (k == 2) { own_kind = (own_kind + (in.tap_x < wx + ww / 2 ? 3 : 1)) % 4; sfx(SFX_TICK); }
      else in.pressed |= SCE_CTRL_CROSS;
    }
  }
  int ok = own_title[0] && !strncmp(own_addr, "http", 4);
  int bw = 180, bx = wx + ww - 16 - bw, by = wy + wh - 62;
  rrect_round(bx, by, bw, 46, 23, ok ? ACC : with_alpha(SURF2, 200));
  text_center(bx + bw / 2, by + 30, ok ? RGBA(20, 12, 16, 255) : FAINT, 17, "Save source");
  text(wx + 24, by + 30, FAINT, 13, ok ? "Ready: Save source (\u24c8)" : !own_title[0] ? "1: its name (\u2715 to type)" : "2: its address, starting https://");
  int add = (hit(bx, by, bw, 46) || (in.pressed & SCE_CTRL_START)) && ok;
  if (in.pressed & SCE_CTRL_DOWN) { own_sel = (own_sel + 1) % 4; sfx(SFX_TICK); }
  if (in.pressed & SCE_CTRL_UP) { own_sel = (own_sel + 3) % 4; sfx(SFX_TICK); }
  if (own_sel == 2 && (in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT))) { own_kind = (own_kind + ((in.pressed & SCE_CTRL_RIGHT) ? 1 : 3)) % 4; sfx(SFX_TICK); }
  if ((in.pressed & SCE_CTRL_CROSS) && !ime_open) {
    if (own_sel == 0) ime_start(21, "The source's name", own_title, 0);
    else if (own_sel == 1) ime_start(24, "Its address (https://...)", own_addr[0] ? own_addr : "https://", 0);
    else if (own_sel == 3) ime_start(20, "Tags to ask it for (optional)", own_tags, 0);
  }
  if (add) {
    static const int KIND[4] = {BK_DANBOORU, BK_GELBOORU, BK_MOEBOORU, BK_E621};
    int have = 0;
    for (int k = 0; k < LV_NSITES; k++) if (!strcmp(LV_SITES[k].name, own_title)) have = 1;
    if (!have && lv_booru_add_site(own_title, KIND[own_kind], own_addr) == 0) custom_sites_save();
    if (vsrc_add_own(own_title, own_tags[0] ? own_tags : "video", own_title) == 0) { sfx(SFX_DONE); say("Added: it's with the video sources, and the picture sites"); own_open = 0; }
    else { sfx_nope(); say("No room, or one has that name already"); }
  }
  win_done(24);
  if ((in.pressed & SCE_CTRL_CIRCLE) || (in.tap && !(in.tap_x >= wx && in.tap_x < wx + ww && in.tap_y >= wy && in.tap_y < wy + wh))) { own_open = 0; sfx(SFX_CLOSE); }
  in.pressed = 0; in.tap = 0; in.touching = 0;
}
static void draw_find_sheet(void) {
  const int wx = 60, wy = 18, ww = W - 120, wh = H - 36 - BAR + 40;
  WINDOW(113, GO_BACK, wx, wy, ww, wh);
  popup_backdrop(120, win_up);
  rrect(wx, wy, ww, wh, 26, SURF);
  title(wx + 24, wy + 40, TEXT, 24, "Find sources");
  // the tabs
  static const char *tabs[] = {"Pictures", "Videos", "Comics"};
  static const char *tab_icons[] = {"image", "film", "book"};
  int segw = 390, tw3 = segw / 3, segx = wx + ww - segw - 20, segy = wy + 14;
  rrect(segx, segy, segw, 40, 20, SURF2);
  {
    const float to = segx + 3 + find_tab * tw3, gx = follow_from(key_of(25, 9, 1), to, to, 0.32f);
    SOFT(gx != to);
    glass(gx, segy + 3, tw3 - 6, 34, 0);
  }
  for (int t = 0; t < 3; t++) {
    unsigned c = mix_col(DIM, TEXT, cv_01(on_off(key_of(25, 10, t), t == find_tab)));
    int lw = text_w(16, tabs[t]) + 30, lx = segx + t * tw3 + (tw3 - lw) / 2;
    icon(tab_icons[t], lx + 11, segy + 20, c);
    text(lx + 28, segy + 26, c, 16, tabs[t]);
    if (hit(segx + t * tw3, segy, tw3, 40) && find_tab != t) { find_tab = t; find_sel = 0; find_scroll = 0; sfx(SFX_TAB); }
  }
  if (in.pressed & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) { find_tab = (find_tab + ((in.pressed & SCE_CTRL_RTRIGGER) ? 1 : 2)) % 3; find_sel = 0; find_scroll = 0; sfx(SFX_TAB); }
  pthread_mutex_lock(&fdmx);
  int list[FROWS], m = find_tab < 2 ? find_rows(find_tab, list) : 0;
  int asking = 0, total = nfrows;
  for (int k = 0; k < nfrows; k++) asking += frows[k].state <= 1;
  // the line under the title: where it's at
  char st[160];
  if (find_state == 1) snprintf(st, sizeof st, "Reading the lists of boorus (gallery-dl, booru, Pybooru, Grabber)\u2026 %d of %d", find_lists, FIND_LISTS);
  else if (find_state == 2) snprintf(st, sizeof st, "Asking each site, as the Browser would… %d of %d", total - asking, total);
  else if (!find_lists && find_cached) snprintf(st, sizeof st, "The lists couldn't be read: what the last look found, asked again now");
  else if (!find_lists) snprintf(st, sizeof st, "The lists couldn't be read: is the Vita online?");
  else snprintf(st, sizeof st, "From %d lists: %d sites of the kinds the Browser reads (anime and hentai only)", find_lists, total);
  text_fit(wx + 24, wy + 72, FAINT, 14, st, ww - 48);
  if (find_state == 1 || find_state == 2) spinner(wx + ww - 34, wy + 66, 9);
  int top = wy + 90, rh = 66, vis = (wh - 150) / rh;
  if (find_tab == 2) {
    static const char *lines[] = {
      "The Comics tab reads MangaDex and E-Hentai: their own APIs and pages, which no list describes",
      "for other sites (each reader site is a program of its own, not a kind like the boorus).",
      "So there's nothing to add here yet: open Comics in the switcher for both.",
      "Comics already on the PC or in Google Drive show in the Library's Comics mode as they are."};
    for (int k = 0; k < 4; k++) text_fit(wx + 30, top + 40 + k * 30, k == 2 ? TEXT : DIM, 16, lines[k], ww - 60);
  } else {
    if (find_sel >= m) find_sel = m ? m - 1 : 0;
    if (find_sel < find_scroll) find_scroll = find_sel;
    if (find_sel >= find_scroll + vis) find_scroll = find_sel - vis + 1;
    if (in.touching && in.down_y > top) { static float acc; acc += in.drag_dy; if (acc < -50 && find_scroll + vis < m) { find_scroll++; acc = 0; } if (acc > 50 && find_scroll > 0) { find_scroll--; acc = 0; } }
    const float to_ = find_scroll * rh, sat = follow_from(key_of(25, 11, find_tab), to_, to_, 0.32f), at = floorf(sat + 0.5f); // (the list glides there)
    CLIP(wx, top - 4, wx + ww, top + vis * rh);
    SCROLLED(0, at - sat);
    if (m) row_light(12, wx + 14, top + find_sel * rh, -at, ww - 28, rh - 6, 16, SURF2);
    for (int j = 0; j < m; j++) {
      int k = list[j];
      FRow *r = &frows[k];
      int y = top + j * rh - (int)at;
      if (y + rh < top - 4) continue;
      if (y > top + vis * rh) break;
      draw_letter_icon(wx + 24, y + 8, 44, r->c.name);
      text_fit(wx + 80, y + 28, TEXT, 18, r->c.name, ww - 330);
      char sub[220];
      const char *host = strstr(r->c.base, "://");
      snprintf(sub, sizeof sub, "%s · %s%s", host ? host + 3 : r->c.base, KIND_NAMES[r->c.kind & 3], r->site >= 0 && find_tab == 1 && r->state < 4 ? " · in your sites" : "");
      if (find_tab == 1 && r->state == 2) { size_t o = strlen(sub); snprintf(sub + o, sizeof sub - o, " · %d of the latest 40 are videos", r->videos); }
      text_fit(wx + 80, y + 50, FAINT, 13, sub, ww - 330);
      // the button
      int bx = wx + ww - 200, by = y + 12;
      if (r->state <= 1) { spinner(bx + 150, by + 18, 9); text(bx + 40, by + 24, FAINT, 14, "asking…"); }
      else if (r->state == 3) text_fit(bx - 20, by + 24, ACC2, 13, r->why, 200);
      else { // (its plus turns into a tick as it's added)
        const int in_ = r->state >= 4;
        const float n = flipped(key_of(25, k & 4095, 15), in_), u = in_ ? popped(n, 24) : 0, c = cv_01(u);
        if (in_ && n == 0) burst(bx + 66, by + 18, 11, ACC, 0);
        GROUP(0, 0, sink(key_of(25, k & 4095, 16), touch_on(bx + 40, by, 140, 36)), bx + 110, by + 18, 1);
        rrect_round(bx + 40, by, 140, 36, 18, mix_col(ACC, SURF2, c));
        const unsigned ink = mix_col(RGBA(20, 12, 16, 255), TEXT, c);
        plus_tick(bx + 66, by + 18, 9, u, mix_col(ink, ACC, c));
        roll_text(key_of(25, k & 4095, 17), bx + 82, by + 24, ink, 15, in_ ? "Added" : "Add", 0);
        if (!in_ && hit(bx + 40, by, 140, 36)) { find_sel = j; in.pressed |= SCE_CTRL_CROSS; }
      }
      if (hit(wx + 14, y, ww - 260, rh - 6)) find_sel = j;
    }
    if (!m && find_state == 3) text_center(W / 2, top + 80, DIM, 17, find_tab ? "No more sites with videos found" : "Every site the lists know (of the kinds the Browser reads) is here already");
    if (in.pressed & SCE_CTRL_DOWN) { if (find_sel + 1 < m) { find_sel++; sfx(SFX_TICK); } else sfx_bump(); }
    if (in.pressed & SCE_CTRL_UP) { if (find_sel > 0) { find_sel--; sfx(SFX_TICK); } else sfx_bump(); }
    if ((in.pressed & SCE_CTRL_CROSS) && m) find_add(list[find_sel]);
  }
  pthread_mutex_unlock(&fdmx);
  // the foot: by its address instead (the old way), and closing
  int fy = wy + wh - 52, bw = text_w(15, "Type an address") + 50;
  rrect(wx + 20, fy, bw, 38, 19, SURF2);
  icon("search", wx + 42, fy + 19, TEXT);
  text(wx + 58, fy + 25, TEXT, 15, "Type an address");
  text(wx + 40 + bw, fy + 25, FAINT, 13, find_tab ? "□ type an address  △ your own  ○ close" : "□ type an address   ○ close");
  if (find_tab) {
    // (your own: a site and its tags, as a video source; △)
    int ox = wx + ww - 20 - (text_w(15, "Your own source") + 50);
    int ow = text_w(15, "Your own source") + 50;
    rrect_round(ox, fy, ow, 38, 19, with_alpha(ACC, 200));
    icon("plus", ox + 22, fy + 19, RGBA(20, 12, 16, 255));
    text(ox + 38, fy + 25, RGBA(20, 12, 16, 255), 15, "Your own source");
    if ((hit(ox, fy, ow, 38) || (in.pressed & SCE_CTRL_TRIANGLE)) && !ime_open) { sheet = SH_NONE; own_window_open(); in.pressed = 0; in.tap = 0; return; }
  }
  win_done(26);
  if ((hit(wx + 20, fy, bw, 38) || (in.pressed & SCE_CTRL_SQUARE)) && !ime_open) { sheet = SH_NONE; ime_start(14, "The site's address (like booru.example.org)", "", 0); }
  else if ((in.pressed & SCE_CTRL_CIRCLE) || (in.tap && !(in.tap_x >= wx && in.tap_x < wx + ww && in.tap_y >= wy && in.tap_y < wy + wh))) { sfx(SFX_CLOSE); sheet = SH_SITES; }
  in.pressed = 0;
  in.tap = 0;
}

// The site switcher: a window with two tabs, Pictures (the sites, and + to add one) and Videos (the
// video sources, opening the video browser); each with its icon (sites/*.png).
static int sites_tab;      // 0 pictures, 1 clips (short videos), 2 manga, 3 episodes (long videos)
static int sites_return;   // (opened from the videos or the comics: closed without a pick, back there; 0 the Browser's own)
static float sites_scroll;
// (the icons by slot: the sites 0-30, the add tile 31, the video sources 32-63, the comics' 64-95, the sites past 30 from 96)
// (the sites from the 32nd on: slots 96 and up)
#define SITE_SLOT(k) ((k) < 31 ? (k) : 96 + (k) - 31)
#define VSRC_MAX 96
#define VS_SLOT(k) (96 + LV_MAX_SITES + (k)) // (the video sources', vbrowse.c)
#define ES_JAV_SLOT VS_SLOT(VSRC_MAX) // (JAV's own, ep_sources.c)
#define LOGO_SLOTS (ES_JAV_SLOT + 1)
// The logos (app0:sites/, 112 px), each made at the very size it's shown: LOGO_BIG in the sites window, about
// half that on a chip or a pill. (In main memory: 20 KB, not a 256 KB granule of video memory, each.)
#define LOGO_BIG 70
// Read and made on a thread of their own, there while there are some to make: 10 to 20 ms each on the Vita.
typedef struct { short slot, k, px; unsigned no; char name[40]; LvPixels o; } LogoJob;
#define LOGOS 4 // (of each: a big one, and three small ones: the same source stands on a chip, in a row and in a window at once, each its own size)
static struct { vita2d_texture *t[LOGOS]; short px[LOGOS]; unsigned char st[LOGOS]; unsigned no, at[LOGOS], used[LOGOS]; } site_logo[LOGO_SLOTS]; // (st: 1 being made, 2 there: t, or NULL, it has none; no: one more each time another source has its place; at: when it came; used: when it was last drawn)
static pthread_mutex_t lomx = PTHREAD_MUTEX_INITIALIZER;
static LogoJob lo_ask[2 * LOGO_SLOTS], lo_got[8]; // (asked for: a ring; made)
static int lo_from, lo_n, lo_on; static volatile int lo_made; // (lomx held. lo_on: its thread's there)
static pthread_cond_t lo_room = PTHREAD_COND_INITIALIZER; // (one of lo_got taken)
static LvPixels logo_pixels(const char *name, int px) { // (rgba NULL: there's none)
  char path[96];
  snprintf(path, sizeof path, "app0:sites/%s.png", name);
  size_t n = 0;
  uint8_t *b = lv_read_all(path, NULL, &n);
  LvPixels p = {0}, o = {.w = px, .h = px};
  const int bad = !b || lv_decode(b, n, 4096, 4096, &p) != 0 || !p.rgba;
  free(b);
  if (bad) return (LvPixels){0};
  if (p.w <= px || p.h <= px || !(o.rgba = malloc((size_t)px * px * 4))) return p;
  // (each colour counts for as much as it's seen: what's see-through would show as a dark rim)
  for (uint8_t *q = p.rgba, *end = q + (size_t)p.w * p.h * 4; q < end; q += 4) for (int c = 0; c < 3; c++) q[c] = (uint8_t)((q[c] * q[3] + 127) / 255);
  if (lv_shrink(p.rgba, (size_t)p.w * 4, p.w, p.h, o.rgba, (size_t)px * 4, px, px)) { free(o.rgba); o = (LvPixels){0}; }
  else for (uint8_t *q = o.rgba, *end = q + (size_t)px * px * 4; q < end; q += 4) for (int c = 0; c < 3 && q[3]; c++) { int v = q[c] * 255 / q[3]; q[c] = (uint8_t)(v > 255 ? 255 : v); }
  free(p.rgba);
  return o;
}
static void *logo_main(void *arg) {
  (void)arg;
  pin_to_core(1);
  pthread_mutex_lock(&lomx);
  while (lo_n) {
    LogoJob j = lo_ask[lo_from];
    lo_from = (lo_from + 1) % (int)(sizeof lo_ask / sizeof *lo_ask); lo_n--;
    pthread_mutex_unlock(&lomx);
    j.o = logo_pixels(j.name, j.px);
    pthread_mutex_lock(&lomx);
    while (lo_made >= (int)(sizeof lo_got / sizeof *lo_got)) pthread_cond_wait(&lo_room, &lomx);
    lo_got[lo_made++] = j;
  }
  lo_on = 0;
  pthread_mutex_unlock(&lomx);
  return NULL;
}
static void logos_take(void) { // (each frame: three of them at most)
  LogoJob got[3];
  if (!lo_made || !lock_now(&lomx)) return;
  const int n = lo_made < 3 ? lo_made : 3;
  memcpy(got, lo_got, n * sizeof *got);
  lo_made -= n;
  memmove(lo_got, lo_got + n, lo_made * sizeof *got);
  if (n) pthread_cond_signal(&lo_room);
  pthread_mutex_unlock(&lomx);
  for (int i = 0; i < n; i++) {
    LogoJob *j = &got[i];
    const int k = j->k;
    if (site_logo[j->slot].no == j->no && site_logo[j->slot].px[k] == j->px) {
      site_logo[j->slot].t[k] = j->o.rgba ? upload(&j->o) : NULL;
      site_logo[j->slot].st[k] = 2;
      site_logo[j->slot].at[k] = now_at();
    }
    free(j->o.rgba);
  }
}
// slot's logo, px across: NULL while it's still to come (*wait 1), or when there's none (0)
static int logo_place(int slot, int px) { // (where that size of it is, or is to go: in place of the small one not drawn for the longest)
  int k = 1;
  if (px >= LOGO_BIG * 3 / 4) return 0;
  for (int i = 1; i < LOGOS; i++) {
    if (site_logo[slot].px[i] == px) return i;
    if (site_logo[slot].px[k] && (!site_logo[slot].px[i] || (int)(site_logo[slot].used[i] - site_logo[slot].used[k]) < 0)) k = i;
  }
  return k;
}
static vita2d_texture *site_icon_named(int slot, const char *name, int px, int *wait) {
  *wait = 0;
  if (slot < 0 || slot >= LOGO_SLOTS || !name) return NULL;
  const int k = logo_place(slot, px);
  site_logo[slot].used[k] = now_at();
  if (site_logo[slot].px[k] != px && lock_now(&lomx)) {
    const int max = sizeof lo_ask / sizeof *lo_ask, room = lo_n < max;
    if (room) {
      LogoJob *j = &lo_ask[(lo_from + lo_n) % max];
      *j = (LogoJob){.slot = (short)slot, .k = (short)k, .px = (short)px, .no = site_logo[slot].no};
      snprintf(j->name, sizeof j->name, "%s", name);
      lo_n++;
      if (!lo_on) { lo_on = aside(logo_main, NULL, 128); if (!lo_on) lo_n--; }
    }
    const int asked = room && lo_on;
    pthread_mutex_unlock(&lomx);
    if (asked) {
      release_tex(site_logo[slot].t[k]);
      site_logo[slot].t[k] = NULL; site_logo[slot].px[k] = (short)px; site_logo[slot].st[k] = 1;
    }
  }
  *wait = site_logo[slot].st[k] != 2 || site_logo[slot].px[k] != px;
  return *wait ? NULL : site_logo[slot].t[k];
}
static void site_logo_forget(int slot) { // (another source has its place)
  site_logo[slot].no++;
  for (int k = 0; k < LOGOS; k++) { release_tex(site_logo[slot].t[k]); site_logo[slot].t[k] = NULL; site_logo[slot].px[k] = 0; site_logo[slot].st[k] = 0; }
}
// a site of its own, with no picture: a rounded square in a colour from its name, its first letter
static void draw_letter_icon(int x, int y, int sz, const char *name) {
  unsigned h = 2166136261u;
  for (const char *p = name; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
  unsigned col = RGBA(90 + h % 120, 70 + (h >> 8) % 110, 110 + (h >> 16) % 120, 255);
  rrect(x, y, sz, sz, sz / 4, col);
  sheen(x, y, sz, sz, sz / 4, 1, 0.7f, 50);
  char l[2] = {(char)toupper((unsigned char)name[0]), 0};
  text_center(x + sz / 2, y + sz / 2 + sz / 5, TEXT, sz / 2, l);
}
// a source's logo, px across, its top left corner at x, y; a: of 255
static void draw_logo(int slot, const char *ic, const char *name, float x, float y, int px, int a) {
  int wait;
  vita2d_texture *t = site_icon_named(slot, ic, px, &wait);
  x = roundf(x); y = roundf(y);
  if (t) a = (int)(a * cv_out2(run(site_logo[slot].at[logo_place(slot, px)], 9))); // (come late: in it fades)
  if (t) { const float sc = px / (float)vita2d_texture_get_width(t); vita2d_draw_texture_tint_scale(t, x, y, sc, sc, RGBA(255, 255, 255, a)); }
  else if (!wait) draw_letter_icon((int)x, (int)y, px, name);
}
// The source's button at the top of the Browser's pages: its logo first, then its name; a name
// too long for the room fades out at the end. Always as wide, whatever it's called (head_left_w). Returns its width.
static int source_chip(int x, int y, int h, int slot, const char *ic, const char *name, unsigned bg, unsigned fg) {
  const int fs = 17, isz = h - 10, nw = text_w(fs, name), w = head_left_w();
  // (its window opening: a ring of its colour goes out from it, its arrow turns; another source in it: its logo and
  //  name roll in)
  static unsigned open_at, new_at; static int was_open, was_slot = -1;
  const int open = sheet == SH_SITES;
  if (open && !was_open) open_at = now_at();
  was_open = open;
  if (slot != was_slot) { if (was_slot >= 0) new_at = now_at(); was_slot = slot; }
  const float u = run(open_at, 22), nu = cv_out3(run(new_at, 20));
  if (u < 1) { const float g = 18 * cv_out3(u); SOFT(1); rrect_round(x - g, y - g, w + 2 * g, h + 2 * g, h / 2.0f + g, with_alpha(bg == ACC ? ACC : TEXT, (int)(130 * (1 - u) * (1 - u)))); }
  GROUP(0, 0, sink(key_of(1, x, y), in.touching && !in.moved && in.down_x >= x && in.down_x < x + w && in.down_y >= y - 4 && in.down_y < y + h + 4) * (u < 1 ? pop_sc_at(open_at) : 1), x + w / 2.0f, y + h / 2.0f, 1);
  rrect(x, y, w, h, h / 2, bg);
  { GROUP(0, 0, 0.6f + 0.4f * nu, x + 5 + isz / 2.0f, y + h / 2.0f, nu); draw_logo(slot, ic, name, x + 5, y + 5, isz, 255); }
  int tx = x + 5 + isz + 9, room = x + w - 28 - tx;
  if (room > 8) {
    CLIP(tx, y, tx + room, y + h);
    { GROUP(0, 16 * (1 - nu), 1, 0, 0, nu); text(tx, y + h / 2 + 6, fg, fs, name); }
    if (nw > room) grad(tx + room - 26, y + 2, 26, h - 4, bg, 0, 255, 1); // (the end of a long name fading into the button)
  }
  {
    static int mark = -2; if (mark == -2) mark = icon_find("chev_r");
    icon_turned(mark, x + w - 17, y + h / 2, on_off(key_of(24, 21, y), open) * 1.5708f, fg);
  }
  return w;
}
// (which kind the list on the screen is of, whatever way it was come to: 0 pictures, 1 clips, 3 episodes)
static int kind_up(void) {
  if (wvgrid >= 0) return vsource_short(wvgrid) ? 1 : 3;
  return cfg.site >= 0 && cfg.site < LV_NSITES && LV_SITES[cfg.site].hidden ? (lv_site_episodes(&LV_SITES[cfg.site]) ? 3 : 1) : 0;
}
static void sites_open(int tab, int from) { // (on the source that's up; from: the videos' or the comics' page: it stays, behind the window)
  sfx(SFX_OPEN);
  sheet = SH_SITES; sites_tab = tab; sheet_sel = -1; sites_scroll = 0; sites_return = from;
  if (from) { screen = S_WEB; turn_own = 1; }
}
// ---------- Check sources: each source of a tab asked once; the ones that don't answer go grey, last ----------
// (kept by name, for the next launch too: ux0:data/LWDV00001/source_status.txt, "<tab>\t<name>\t<0/1>")
typedef struct { char name[48]; int tab, st; } SrcStat; // st: 1 asking, 2 answers, 3 doesn't
static SrcStat srcstat[128];
static int nsrcstat, srcstat_loaded;
static pthread_mutex_t ssmx = PTHREAD_MUTEX_INITIALIZER;
static volatile int check_left; // (still to ask)
static SrcStat *srcstat_of(int tab, const char *name, int make) {
  for (int k = 0; k < nsrcstat; k++) if (srcstat[k].tab == tab && !strcmp(srcstat[k].name, name)) return &srcstat[k];
  if (!make || nsrcstat >= COUNT(srcstat)) return NULL;
  SrcStat *s = &srcstat[nsrcstat++];
  memset(s, 0, sizeof *s);
  snprintf(s->name, sizeof s->name, "%s", name);
  s->tab = tab;
  return s;
}
static void srcstat_load(void) {
  srcstat_loaded = 1;
  Lines f = kept_lines(DATA "/source_status.txt");
  char ln[120];
  while (line_next(&f, ln, sizeof ln)) {
    ln[strcspn(ln, "\r\n")] = 0;
    char *a = strchr(ln, '\t'), *b = a ? strchr(a + 1, '\t') : NULL;
    if (!a || !b) continue;
    *a = 0; *b = 0;
    SrcStat *s = srcstat_of(atoi(ln), a + 1, 1);
    if (s) { int v = atoi(b + 1); s->st = v == 4 ? 4 : v ? 2 : 3; }
  }
  lines_end(&f);
}
static void srcstat_save(void) {
  MemF f = {0};
  pthread_mutex_lock(&ssmx);
  for (int k = 0; k < nsrcstat; k++) if (srcstat[k].st >= 2) mf_printf(&f, "%d\t%s\t%d\n", srcstat[k].tab, srcstat[k].name, srcstat[k].st == 2 ? 1 : srcstat[k].st == 4 ? 4 : 0);
  pthread_mutex_unlock(&ssmx);
  file_save(DATA "/source_status.txt", &f);
}
// (read on the drawing thread while the checking thread writes: under its lock)
static int src_state(int tab, const char *name) {
  if (!srcstat_loaded) srcstat_load();
  // (the sources window asks three or four times per tile per frame: the states copied once a frame
  //  under the lock, then looked up in the copy)
  static SrcStat snap[64];
  static int nsnap;
  static unsigned at = ~0u;
  if (at != frame_no && lock_now(&ssmx)) {
    at = frame_no;
    nsnap = nsrcstat;
    memcpy(snap, srcstat, nsnap * sizeof *snap);
    pthread_mutex_unlock(&ssmx);
  }
  for (int k = 0; k < nsnap; k++) if (snap[k].tab == tab && !strcmp(snap[k].name, name)) return snap[k].st;
  return 0;
}
static int src_failing(int tab, const char *name) { return src_state(tab, name) == 3; }
typedef struct { int tab, kind, msrc, nokey; char name[48], url[1200]; LvSite site; } CheckJob;
static CheckJob *check_jobs;
static int ncheck_jobs;
static void *check_main(void *arg) {
  (void)arg;
  LvMany *m = lv_many_new(4); // (four at a time, each a site of its own)
  lv_many_set_apart(m, 1);
  int next = 0;
  while (next < ncheck_jobs || lv_many_running(m)) {
    CheckJob *j = NULL;
    LvGot g;
    memset(&g, 0, sizeof g);
    while (!j && next < ncheck_jobs && (!m || lv_many_room(m) > 0)) {
      CheckJob *q = &check_jobs[next++];
      if (!m || !lv_many_add(m, q->url, NULL, 6u << 20, NULL, q)) { j = q; g.st = -1; } // (it couldn't be asked)
    }
    if (!j && !lv_many_next(m, 200, &g)) continue;
    if (!j) j = g.tag;
    int ok = 0;
    const unsigned was = lv_left_out() + lv_ms_left_out();
    if (g.st == 200 && g.b) {
      if (j->tab == 2 && j->msrc == MS_MANGADEX) { LvBook *bk = calloc(40, sizeof *bk); int tot = 0; ok = bk && lv_md_parse_list((char *)g.b, g.n, bk, 40, &tot) > 0; free(bk); }
      else if (j->tab == 2 && j->msrc == MS_EHENTAI) { long long gi[25]; char t[25][16]; ok = lv_eh_parse_list((char *)g.b, gi, t, 25) > 0; }
      else if (j->tab == 2) {
        LvBook *bk = calloc(60, sizeof *bk);
        ok = bk && (LV_MSRC[j->msrc].family == MF_HHAND ? lv_hh_parse_list((char *)g.b, g.n, bk, 60) : lv_ms_parse_list(j->msrc, (char *)g.b, bk, 60)) > 0;
        free(bk);
      }
      else if (j->site.kind == BK_RGIFS) { char t[1100]; ok = lv_rgifs_token((char *)g.b, g.n, t, sizeof t) == 0; }
      else { int np = 0; LvPost *p = lv_booru_parse(&j->site, (char *)g.b, g.n, LV_R_ALL, &np); ok = np > 0; lv_posts_free(p, np); }
      ok |= lv_left_out() + lv_ms_left_out() != was; // (all it has there is left out: it does answer)
    }
    free(g.b);
    pthread_mutex_lock(&ssmx);
    SrcStat *s = srcstat_of(j->tab, j->name, 1);
    // (one that wants an account's API key and wasn't given one, or turned the key down: "API key
    //  required" (4), not "no answer": it answered, it wants the key)
    if (s) s->st = ok ? 2 : (j->site.needs_key == 1 && (j->nokey || g.st == 401 || g.st == 403 || g.st == 200)) ? 4 : 3;
    pthread_mutex_unlock(&ssmx);
    if (check_left > 1) check_left--; // (the last one's counted once all this is over: another check may start then)
  }
  lv_many_free(m);
  free(check_jobs); check_jobs = NULL; ncheck_jobs = 0;
  srcstat_save();
  flag_set(check_left, 0);
  return NULL;
}
static void check_sources(int tab) {
  if (flag_get(check_left) > 0) return;
  if (!srcstat_loaded) srcstat_load();
  int vis[LV_MAX_SITES], nvis = sites_visible(vis);
  int n = tab == 2 ? nmsources() : tab ? nvsources() : nvis;
  CheckJob *jobs = calloc(n + 1, sizeof *jobs);
  if (!jobs) return;
  int m = 0;
  for (int k = 0; k < n; k++) {
    CheckJob *j = &jobs[m];
    j->tab = tab;
    if (tab == 2) {
      j->msrc = k;
      snprintf(j->name, sizeof j->name, "%s", msource_name(k));
      if (k == MS_MANGADEX) lv_md_list_url("", 1, 0, 0, j->url, sizeof j->url);
      else if (k == MS_EHENTAI) lv_eh_list_url("", 0, j->url, sizeof j->url);
      else lv_ms_list_url(k, "", 1, j->url, sizeof j->url);
    } else {
      int site = tab ? vsource_site(k) : vis[k];
      snprintf(j->name, sizeof j->name, "%s", tab ? vsource_name(k) : LV_SITES[site].name);
      if (site < 0) { // (the locked ones: they don't answer an app)
        SrcStat *s = srcstat_of(tab, j->name, 1);
        if (s) s->st = 3;
        continue;
      }
      j->site = LV_SITES[site];
      if (lv_site_shows_only(&j->site)) continue;
      if (j->site.kind == BK_RGIFS) { snprintf(j->url, sizeof j->url, "%s", LV_RGIFS_TOKEN); SrcStat *s = srcstat_of(tab, j->name, 1); if (s) s->st = 1; m++; continue; } // (it answers when it gives out what lets it be asked)
      // (one that wants a key is asked all the same: without one, as the Browser would ask it)
      lv_booru_url_ex(&j->site, tab ? vsource_tags(k) : "", LV_R_ALL, LV_SORT_LATEST, 0, wkeys[site][0] ? wkeys[site] : NULL, 1, j->url, sizeof j->url);
      j->nokey = j->site.needs_key == 1 && !wkeys[site][0];
    }
    SrcStat *s = srcstat_of(tab, j->name, 1);
    if (s) s->st = 1;
    m++;
  }
  check_jobs = jobs; ncheck_jobs = m; check_left = m;
  lv_net_warm(); // (on a thread of its own; the rest on the worker that fetches)
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 256 * 1024);
  if (pthread_create(&t, &at, check_main, NULL) == 0) { pthread_detach(t); sfx(SFX_OPEN); say("Checking each source\u2026"); }
  else { free(jobs); check_jobs = NULL; ncheck_jobs = 0; check_left = 0; say("It couldn't start"); }
}

// A switch: a rounded track and its knob gliding across on a spring, a little past and back (key: which
// switch it is, so each keeps its own motion)
static void pill_switch(int key, float x, float y, float w, float h, int on) {
  static Spring kp[64]; static unsigned kseen[64];
  key &= 63;
  if (!kseen[key] || drawn_no - kseen[key] > 2) kp[key] = (Spring){on, 0}; // (just come into sight: there already)
  kseen[key] = drawn_no;
  spring(&kp[key], on, 0.34f, 0.6f, 0.002f);
  const float kpos = fminf(1.12f, fmaxf(-0.12f, kp[key].x)), mixv = cv_01(kp[key].x);
  SOFT(kp[key].v != 0);
  rrect_round(x, y, w, h, h / 2, mix_col(mix_col(SURF2, TEXT, 0.14f), ACC, mixv));
  sheen(x, y, w, h, h / 2, 0, 0.6f, 30);
  float kx = x + h / 2 + kpos * (w - h);
  const float kr = h / 2 - 3, sq = 1 + fminf(0.3f, fabsf(kp[key].v) * 1.6f); // (drawn out while it's on its way)
  rrect_round(kx - kr * sq, y + 4.5f, 2 * kr * sq, 2 * kr, kr, RGBA(0, 0, 0, 80));
  rrect_round(kx - kr * sq, y + 3, 2 * kr * sq, 2 * kr, kr, RGBA(250, 246, 248, 255));
  knob_tick(kx, y + h / 2, kr, (kp[key].x - 0.5f) * 2, mix_col(ACC, RGBA(20, 12, 16, 255), 0.25f)); // (on: a tick writes itself into it)
}
// (the tabs as shown, left to right, and what each lists)
static const int STAB_ORDER[4] = {0, 1, 3, 2};
static int stab_pos(int t) { for (int i = 0; i < 4; i++) if (STAB_ORDER[i] == t) return i; return 0; }
static int stab_kind(int t) { return t == 3 ? 1 : t; } // (0 pictures, 1 videos, 2 comics: the sources' own lists)
static int stab_has(int t, int k) { return t == 1 ? vsource_short(k) : t == 3 ? !vsource_short(k) && !vsource_jav(k) : 1; }
static int stab_count(int t, int nvis) {
  int raw = t == 2 ? nmsources() : stab_kind(t) == 1 ? nvsources() : nvis, n = 0;
  for (int k = 0; k < raw; k++) n += stab_has(t, k);
  return n;
}
// (shut: the window goes up and away over the page it was opened from, which has been behind it all along)
static void sites_close(void) {
  sheet = SH_NONE;
  if (sites_return) { screen = sites_return; sites_return = 0; turn_own = 1; win_along = 1; }
}
// What a tile's edge says of its source: a small label, its middle or its end at x
static void tile_label(float x, float y, const char *s, unsigned bg, unsigned fg) { const int w = text_w(11, s) + 14; rrect(x, y, w, 20, 10, bg); text_center((int)(x + w / 2), (int)y + 15, fg, 11, s); }
static int src_is_up(int vt, int k, const int *vis) { // (the source that's up now: the k-th of the pictures' (0), videos' or comics')
  return vt == 2 ? (screen == S_MANGA || sites_return == S_MANGA) && k == mg_src_now() : vt ? k == vb_cur : vis[k] == cfg.site;
}
static int es_tab_draw(int comics, float x, float y, float w, float h), es_over(void); // (ep_sources.c)
static void draw_sites_sheet(void) {
  // (a new tab: its tiles come in from the side it lies on)
  static int seen_tab = -1, dir; static unsigned tab_at;
  if (seen_tab != sites_tab) { dir = seen_tab < 0 ? 0 : stab_pos(sites_tab) > stab_pos(seen_tab) ? 1 : -1; if (seen_tab >= 0) tab_at = now_at(); seen_tab = sites_tab; }
  const int cols = 6, tw = 142, th = 136, gap = 10;
  int vis[LV_MAX_SITES], nvis = sites_visible(vis);
  int vt = stab_kind(sites_tab);
  int n = stab_count(sites_tab, nvis) + 1; // (+ the add tile)
  int rows = (n + cols - 1) / cols, vis_rows = rows < 2 ? rows : 2;
  int pages = (rows + 1) / 2; // (pages of two rows: twelve tiles a page, every tab alike)
  const int segh = 76, top_gap = 14 + segh + 14; // (the tabs' row, then the tiles)
  const int list = stab_pos(sites_tab) >= 2, body = 2 * th + gap + 44 + (list ? 28 : 0); // (Episodes, Comics: their sources as a list, not tiles, and a tall button under it)
  int foot = pages > 1 ? 56 : 18;                  // (the pages' dots under the tiles, when there are pages)
  int ww = cols * tw + (cols - 1) * gap + 36, wh = list ? top_gap + body + 12 : top_gap + vis_rows * th + (vis_rows - 1) * gap + foot; // (every tile inside it)
  int wx = (W - ww) / 2, wy = 14;
  const int opened = win_in.id != 110 || drawn_no - win_in.seen > 2; // (this very frame)
  WINDOW(110, GO_UP, wx, wy, ww, wh);
  popup_backdrop(110, win_up);
  const float hh = opened ? wh : follow_from(key_of(25, 1, 1), wh, wh, 0.36f); // (another tab with fewer rows: it closes up to them)
  SOFT(hh != wh);
  rrect(wx, wy + 4, ww, hh, 26, RGBA(0, 0, 0, 90));
  rrect(wx, wy, ww, hh, 26, SURF);
  // the tabs: a liquid-glass pill, its lens gliding to the chosen one, stretched on the way (twice the old buttons' height)
  static const char *tabs[4] = {"Pictures", "Clips", "Episodes", "Comics"};
  static const char *tab_icons[4] = {"kind_image_l", "kind_clip_l", "kind_camera_l", "kind_book_l"};
  int segw = 540, tw4 = segw / 4, segx = wx + 18, segy = wy + 14; // (at the left: Check sources and ✕ share the row at the right)
  {
    const float want = segx + 4 + stab_pos(sites_tab) * tw4;
    static Spring l, r;
    if (opened) { l = (Spring){want, 0}; r = (Spring){want + tw4 - 8, 0}; }
    const int right = want > l.x;
    spring(&l, want, right ? 0.3f : 0.46f, 1, 0.2f); spring(&r, want + tw4 - 8, right ? 0.46f : 0.3f, 1, 0.2f);
    rrect_round(segx - 1, segy - 1, segw + 2, segh + 2, (segh + 2) / 2.0f, RGBA(0, 0, 0, 120));
    rrect_round(segx, segy, segw, segh, segh / 2.0f, mix_col(SURF2, BG, 0.25f));
    SOFT(l.x != want || r.x != want + tw4 - 8);
    glass(l.x, segy + 4, r.x - l.x, segh - 8, 1);
  }
  if (opened) in.tap = 0; // (the tap that opened it isn't one in it: "Pictures" lies where the button for it does, and was gone to at once, whatever it was opened on)
  for (int p = 0; p < 4; p++) {
    int t = STAB_ORDER[p];
    const float on = on_off(key_of(25, 2, p), t == sites_tab);
    int cx = segx + p * tw4 + tw4 / 2;
    GROUP(0, 0, sink(key_of(1, segx + p * tw4, segy), in.touching && !in.moved && in.down_x >= segx + p * tw4 && in.down_x < segx + p * tw4 + tw4 && in.down_y >= segy && in.down_y < segy + segh), cx, segy + segh / 2, 1);
    icon_sc(tab_icons[p], cx, segy + 31, 1 + 0.1f * cv_bump(cv_01(on)), mix_col(DIM, ACC, cv_01(on))); // (the icon the main thing, its name small under it)
    text_center(cx, segy + 66, mix_col(DIM, TEXT, cv_01(on)), 12, tabs[p]);
    if (hit(segx + p * tw4, segy, tw4, segh)) { if (sites_tab != t) { sites_tab = t; sheet_sel = 0; sites_scroll = 0; sfx(SFX_TAB); } in.tap = 0; }
  }
  // (a way out, staying on the source: the ✕ at the top right, large and of glass, a tap outside the window, or ○)
  const float xr = 28, xcx = wx + ww - 18 - xr, xcy = segy + segh / 2.0f;
  {
    GROUP(0, 0, sink(key_of(1, xcx, xcy), in.touching && hypotf(in.tx - xcx, in.ty - xcy) < xr + 6), xcx, xcy, 1);
    circle(xcx, xcy + 2, xr + 1, RGBA(0, 0, 0, 90));                                 // (its shadow)
    circle(xcx, xcy, xr + 1, with_alpha(TEXT, 34));                                 // (a faint rim)
    circle(xcx, xcy, xr, with_alpha(mix_col(SURF2, ACC, 0.22f), 240));              // (the glass)
    gloss(xcx, xcy, xr, with_alpha(TEXT, 50));                                     // (light from above)
    icon("xmark", xcx, xcy + 1, TEXT);
  }
  if ((in.tap && (hypotf(in.tap_x - xcx, in.tap_y - xcy) < xr + 8 || in.tap_y > wy + wh || in.tap_x < wx || in.tap_x > wx + ww)) || (in.pressed & SCE_CTRL_CIRCLE)) {
    win_done(26);
    in.tap = 0; in.pressed = 0; sfx(SFX_CLOSE); sites_close(); return;
  }
  if (!list && (in.pressed & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER))) {
    sites_tab = STAB_ORDER[(stab_pos(sites_tab) + ((in.pressed & SCE_CTRL_RTRIGGER) ? 1 : 3)) % 4];
    sheet_sel = 0; sites_scroll = 0; sfx(SFX_TAB);
  } else if (list && !es_over() && (in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT))) { // (there L and R move a source)
    sites_tab = STAB_ORDER[(stab_pos(sites_tab) + ((in.pressed & SCE_CTRL_RIGHT) ? 1 : 3)) % 4];
    sheet_sel = 0; sites_scroll = 0; sfx(SFX_TAB);
  }
  if (stab_pos(sites_tab) >= 2) {
    if (!list) { win_done(26); in.pressed = 0; in.tap = 0; return; } // (its size is this tab's from the next frame on)
    if (es_tab_draw(sites_tab == 2, wx, wy + top_gap - 4, ww, body + 12)) { sites_return = 0; sheet = SH_NONE; }
    win_done(26);
    in.pressed = 0; in.tap = 0;
    return;
  }
  vt = stab_kind(sites_tab);
  // (the tab may have changed, by L/R or a tap: its own count, its list loaded)
  n = stab_count(sites_tab, nvis) + 1;
  rows = (n + cols - 1) / cols;
  if (sheet_sel >= n) sheet_sel = n - 1;
  // the order: the sources that answered (or weren't checked) first, the ones that didn't last
  int ord[64];
  {
    int m = 0;
    int raw = vt == 2 ? nmsources() : vt ? nvsources() : nvis;
    for (int pass = 0; pass < 2; pass++)
      for (int k = 0; k < raw && m < 63; k++) {
        if (!stab_has(sites_tab, k)) continue;
        const char *nm = vt == 2 ? msource_name(k) : vt ? vsource_name(k) : LV_SITES[vis[k]].name;
        if (src_failing(vt, nm) == pass) ord[m++] = k;
      }
    n = m + 1;
    ord[m] = n - 1;
    if (sheet_sel < 0) { sheet_sel = 0; for (int k = 0; k < m; k++) if (src_is_up(vt, ord[k], vis)) sheet_sel = k; }
  }
  // Check sources, top right
  {
    char cl[48];
    if (check_left > 0) snprintf(cl, sizeof cl, "Checking\u2026 %d", check_left); else snprintf(cl, sizeof cl, "Check sources");
    // (on the tabs' row, centred in the room between the tabs' pill and the ✕)
    int bw = text_w(15, cl) + 54, bh = 48, by = segy + (segh - bh) / 2;
    int room_l = segx + segw, room_r = (int)(xcx - xr), bx = (room_l + room_r) / 2 - bw / 2;
    if (bx < room_l + 8) bx = room_l + 8; // (a long label: kept off the pill)
    GROUP(0, 0, sink(key_of(1, 3, by), in.touching && !in.moved && in.down_x >= bx && in.down_x < bx + bw && in.down_y >= by - 4 && in.down_y < by + bh + 4), bx + bw / 2, by + bh / 2, 1);
    rrect_round(bx, by + 2, bw, bh, bh / 2.0f, RGBA(0, 0, 0, 70));
    rrect_round(bx, by, bw, bh, bh / 2.0f, SURF2);
    sheen(bx, by, bw, bh, bh / 2.0f, 0, 0.55f, 24);
    if (check_left > 0) spinner(bx + 24, by + bh / 2, 8); else icon("refresh", bx + 24, by + bh / 2, TEXT);
    text(bx + 42, by + bh / 2 + 6, TEXT, 15, cl);
    if (hit(bx, by - 4, bw, bh + 8) || (in.pressed & SCE_CTRL_TRIANGLE)) { check_sources(vt); in.tap = 0; in.pressed &= ~SCE_CTRL_TRIANGLE; }
  }
  // (the chosen tile's page shown; a new one: its tiles come in from the side it was turned to)
  int srow = sheet_sel / cols;
  sites_scroll = (float)(srow / 2 * 2);
  { static int seen_page = -1, page_tab = -1; const int pg = srow / 2;
    if (page_tab == sites_tab && seen_page >= 0 && seen_page != pg) { dir = pg > seen_page ? 1 : -1; tab_at = now_at(); }
    seen_page = pg; page_tab = sites_tab; }
  int top = wy + top_gap;
  {
  CLIP(wx + 2, top - 12, wx + ww - 2, top + 2 * th + gap + 12);
  for (int k = 0; k < n; k++) {
    int r = k / cols - (int)sites_scroll;
    if (r < 0 || r >= vis_rows) continue;
    int x = wx + 18 + (k % cols) * (tw + gap), y = top + r * (th + gap);
    int on = k == sheet_sel;
    const char *name, *about, *ic;
    int blocked = 0, add = k == n - 1, slot;
    const int src = ord[k]; // (the k-th tile shows this source)
    int site = !vt && src < nvis ? vis[src] : -1;
    if (add) { name = vt == 2 ? "More comics" : vt ? "Add a source" : "Add a site"; about = vt == 2 ? "Found for you, one press" : "Type its address"; ic = "add"; slot = 31; }
    else if (vt == 2) { name = msource_name(src); about = msource_about(src); ic = msource_icon(src); slot = 64 + src; }
    else if (vt) { name = vsource_name(src); about = vsource_about(src); ic = vsource_icon(src); blocked = vsource_blocked(src); slot = VS_SLOT(src); }
    else { name = LV_SITES[site].name; about = LV_SITES[site].about; ic = LV_SITES[site].icon; slot = SITE_SLOT(site); }
    const int cur = !add && src_is_up(vt, src, vis);
    // (they come in one after another as it opens; from a side, the nearest to it first, as the tab or the page turns)
    const int c = k % cols;
    const float e = tab_at && tab_at > win_in.at ? cv_out3(run(tab_at + (unsigned)(dir >= 0 ? c : cols - 1 - c), 16)) : win_item(c + r * 2);
    const int side = tab_at && tab_at > win_in.at;
    const float lit = follow_from(key_of(25, 3, k % 12), 0, on, 0.36f);
    GROUP(side ? dir * 90 * (1 - e) : 0, side ? 0 : 26 * (1 - e), (side ? 1 : 0.9f + 0.1f * e) * sink(key_of(25, 4, k), in.touching && !in.moved && in.down_x >= x && in.down_x < x + tw && in.down_y >= y && in.down_y < y + th), x + tw / 2, y + th / 2, e);
    rrect(x, y, tw, th, 18, with_alpha(SURF2, (int)(140 + 115 * cv_01(lit))));
    if (on) focus_ring_box(x, y, tw, th, 18);
    draw_logo(slot, ic, name, x + tw / 2 - LOGO_BIG / 2, y + 10, LOGO_BIG, blocked ? 110 : 255);
    text_fit(x + 10, y + 100, cur ? ACC : TEXT, 15, name, tw - 20);
    if (about) text_fit(x + 10, y + 122, FAINT, 12, about, tw - 16);
    if (cur) { circle(x + tw - 16, y + 16, 10, ACC); text_center(x + tw - 16, y + 21, RGBA(20, 12, 16, 255), 13, "✓"); }
    if (vt == 1 && !add && vsrc_is_added(src)) tile_label(x + 8, y + 8, "\u25a1 off", RGBA(0, 0, 0, 160), DIM);
    // (a comic source: what it has, in a colour each; an image site, not a booru: said so on its tile)
    if (vt == 2 && !add) {
      static const unsigned KC[MK_N] = {RGBA(70, 150, 220, 230), RGBA(232, 70, 130, 230), RGBA(150, 90, 230, 230), RGBA(232, 150, 40, 230)};
      tile_label(x + 8, y + 8, LV_MK_NAME[msource_kind(src)], KC[msource_kind(src)], TEXT);
    }
    if (!vt && !add && site >= 0 && !lv_site_is_booru(&LV_SITES[site])) tile_label(x + 8, y + 8, "IMAGE SITE", RGBA(70, 150, 220, 220), TEXT);
    const int its = add ? -1 : !vt ? site : vt == 1 && !vsrc_is_added(src) ? vsource_site(src) : -1;
    const int nokey = its >= 0 && LV_SITES[its].needs_key == 1 && !wkeys[its][0];
    if (nokey) tile_label(x + 8, y + 8, "API KEY NEEDED", RGBA(255, 190, 70, 255), RGBA(24, 14, 6, 255));
    if (blocked) tile_label(x + 8, y + 8, "locked", RGBA(0, 0, 0, 170), DIM);
    // (a source that didn't answer when checked: grey; one being asked: a small spinner)
    const int st = add ? 0 : src_state(vt, name);
    const float grey = follow(key_of(25, 5, k % 12), st == 4 ? 110 : st == 3 ? 170 : 0);
    if (grey > 1) rrect(x, y, tw, th, 18, RGBA(20, 16, 22, (int)grey));
    if (st == 4 && !nokey) { const char *l = "key refused"; tile_label(x + tw - text_w(11, l) - 22, y + 8, l, RGBA(0, 0, 0, 190), RGBA(240, 200, 90, 255)); }
    else if (st == 3) { const char *l = "no answer"; tile_label(x + tw - text_w(11, l) - 22, y + 8, l, RGBA(0, 0, 0, 190), ACC2); }
    else if (st == 1) spinner(x + tw - 18, y + 18, 7);
    const float ok = on_off(key_of(25, 6, k % 12), st == 2);
    if (ok > 0.01f) circle(x + tw - 16, y + 95, 5 * cv_back(cv_01(ok)), RGBA(90, 214, 120, 255));
    if (hit(x, y, tw, th)) { sheet_sel = k; in.pressed |= SCE_CTRL_CROSS; }
  }
  }
  if (pages > 1) {
    // the pages: a dot each, arrows either side; a swipe sideways across the tiles turns the page
    // (under the tiles, in the middle of the window's foot; the page's own dot is a pill, and glides)
    int page = (int)sites_scroll / 2, dy = wy + wh - foot / 2 - 2, dw = pages * 18, lx = wx + ww / 2 - (dw + 92) / 2;
    int turn_ = 0;
    int rx = lx + 46 + dw + 6;
    for (int s = 0; s < 2; s++) {
      const int bx = s ? rx : lx, can = s ? page < pages - 1 : page > 0;
      GROUP(0, 0, sink(key_of(1, bx, dy), can && in.touching && !in.moved && in.down_x >= bx && in.down_x < bx + 36 && in.down_y >= dy - 20 && in.down_y < dy + 20), bx + 18, dy, 1);
      rrect(bx, dy - 18, 36, 36, 18, can ? SURF2 : with_alpha(SURF2, 80));
      icon(s ? "chev_r" : "chev_l", bx + 18, dy, can ? TEXT : FAINT);
    }
    for (int p = 0; p < pages; p++) {
      circle(lx + 46 + p * 18 + 9, dy, 4, with_alpha(TEXT, 70));
      if (hit(lx + 46 + p * 18, dy - 16, 18, 32)) { sheet_sel = p * 12 < n ? p * 12 : sheet_sel; in.tap = 0; sfx(SFX_TICK); }
    }
    {
      const float to = lx + 46 + page * 18 + 9;
      static Spring a, b;
      if (opened || fabsf(a.x - to) > 200) { a = (Spring){to - 6, 0}; b = (Spring){to + 6, 0}; }
      const int right = to - 6 > a.x;
      spring(&a, to - 6, right ? 0.26f : 0.5f, 1, 0.1f); spring(&b, to + 6, right ? 0.5f : 0.26f, 1, 0.1f);
      SOFT(a.x != to - 6 || b.x != to + 6);
      rrect_round(a.x, dy - 6, b.x - a.x, 12, 6, ACC);
    }
    if (hit(lx, dy - 20, 36, 40)) { turn_ = -1; in.tap = 0; }
    if (hit(rx, dy - 20, 36, 40)) { turn_ = 1; in.tap = 0; }
    if (in.flicked && in.down_y > top && fabsf(in.fvx) > 12 && fabsf(in.fvx) > 2 * fabsf(in.fvy)) turn_ = in.fvx < 0 ? 1 : -1;
    if (turn_ && page + turn_ >= 0 && page + turn_ < pages) {
      int np = page + turn_, k = np * 12 + sheet_sel % 12;
      sheet_sel = k < n ? k : n - 1;
      sfx(SFX_TICK);
    }
  }
  win_done(26);
  int col = sheet_sel % cols, row = sheet_sel / cols;
  if (in.pressed & SCE_CTRL_RIGHT) sheet_sel = sheet_sel + 1 < n ? sheet_sel + 1 : 0;
  if (in.pressed & SCE_CTRL_LEFT) sheet_sel = sheet_sel > 0 ? sheet_sel - 1 : n - 1;
  if (in.pressed & SCE_CTRL_DOWN) { row = (row + 1) % rows; sheet_sel = row * cols + col < n ? row * cols + col : col; }
  if (in.pressed & SCE_CTRL_UP) { row = (row + rows - 1) % rows; while (row * cols + col >= n) row--; sheet_sel = row * cols + col; }
  if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP | SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) sfx(SFX_TICK);
  int pick = sheet_sel >= 0 && sheet_sel < n ? ord[sheet_sel] : 0; // (the source the chosen tile shows)
  if ((in.pressed & SCE_CTRL_CROSS) && sheet_sel == n - 1) { // (the + tile: an address typed in, no searching)
    sfx(SFX_OPEN);
    if (vt == 2) find_open(vt);
    else if (vt == 1) { sheet = SH_NONE; own_window_open(); }
    else if (!ime_open) { sheet = SH_NONE; ime_start(14, "The site's address (like booru.example.org)", "", 0); }
    in.pressed = 0; in.tap = 0; return;
  }
  else if ((in.pressed & SCE_CTRL_SQUARE) && vt == 1 && vsrc_is_added(pick)) { vsrc_remove(pick); sfx(SFX_DELETE); say("Video source removed"); }
  else if (in.pressed & SCE_CTRL_CROSS) {
    const int from = sites_return;
    sites_return = 0; // (a pick: wherever it goes)
    if (vt == 2) { sfx(SFX_SELECT); sheet = SH_NONE; if (from == S_MANGA) manga_open(pick); else { cm_main_from(pick); cm_open_page(); } } // (from a source's own list: that one's; else the page, with it as its main one)
    else if (vt) {
      if (vsource_blocked(pick)) { sfx_nope(); say("This site only answers after a browser check (Cloudflare), so the Vita can't reach it"); }
      else { sfx(SFX_SELECT); sheet = SH_NONE; vb_open(pick); }
    } else { int st = vis[pick]; sfx(SFX_SELECT); if (from) { turn_start(from, S_WEB); win_forget(); } sites_close(); if (st != cfg.site || wq_hidden) { wq_unhide(); cfg.site = st; if (!LV_SITES[cfg.site].hot && cfg.wsort == LV_SORT_HOT) cfg.wsort = LV_SORT_LATEST; web_search(); } }
  }
  // □ on a site added by hand: removed
  else if ((in.pressed & SCE_CTRL_SQUARE) && !vt && pick < nvis && vis[pick] >= LV_NBUILTIN) {
    custom_site_remove(vis[pick]);
    sfx(SFX_DELETE);
    say("Site removed");
  }
  else if ((in.pressed & SCE_CTRL_CIRCLE) || (in.tap && !(in.tap_x >= wx && in.tap_x < wx + ww && in.tap_y >= wy && in.tap_y < wy + wh))) { sfx(SFX_CLOSE); sites_close(); in.tap = 0; }
  in.pressed = 0;
  in.tap = 0;
}

static int ai_moved; // (the switch for what's AI-made was: the comics' list is made again when it's next seen)
static void open_search_sheet(void);
static void filter_says(float cx, const char *s) { // (what the row chosen is for, at the foot: on a pill of its own, over the bar)
  const int tw = text_w(13, s);
  rrect_round(cx - tw / 2.0f - 16, H - 40, tw + 32, 30, 15, SURF);
  text_center((int)cx, H - 20, DIM, 13, s);
}
static void draw_filter_sheet(void) {
  // (the Library's filter strip: thin, tall, very rounded, two columns of big icons (three with an API key's), their names and
  //  values in small type; ←→↑↓ move, ✕ or a tap the next value, ← / → on a value the one before or after)
  int needs_key = LV_SITES[cfg.site].needs_key;
  enum { R_SEARCH, R_G, R_S, R_Q, R_E, R_SPAN, R_CAT, R_FULL, R_HIDDEN, R_AI, R_KEY, R_N };
  static const char *const IC[R_N] = {"search", "eye", "eye_off", "info", "flame", "history", "album", "save", "tag", "sparkle", "gear"};
  int nrows = needs_key ? R_N : R_N - 1;
  if (sheet_sel < 0 || sheet_sel >= nrows) sheet_sel = 0;
  const int cols = nrows > 10 ? 3 : 2, cw = 116, ch = 92, pad = 12, rows = (nrows + cols - 1) / cols;
  const int w = cols * cw + 2 * pad, h = rows * ch + 2 * pad, x = W - w - 12, y = (H - h) / 2;
  WINDOW(111, GO_RIGHT, x, y, w, h);
  popup_dim(SIDE_DIM, win_up);
  rrect_round(x, y + 4, w, h, 34, RGBA(0, 0, 0, 90));
  rrect_round(x, y, w, h, 34, SURF);
  for (int k = 0; k < nrows; k++) {
    int cx = x + pad + (k % cols) * cw, cy = y + pad + (k / cols) * ch, on = k == sheet_sel;
    char v[160];
    const char *name = "", *val = "";
    int lit = 0, dim = 0;
    if (k == R_SEARCH) { name = "Search"; val = cfg.wquery; lit = cfg.wquery[0] != 0; }
    else if (k <= R_E) {
      int bit = 1 << (k - R_G);
      name = RATING_NAMES[k - R_G];
      lit = (cfg.ratings & bit) != 0; dim = !lit;
      val = lit ? "Shown" : "Hidden";
    } else switch (k) {
      case R_SPAN: name = "Top of"; val = lv_booru_has_spans(&LV_SITES[cfg.site]) ? LV_SPAN_NAMES[cfg.wspan] : "All time"; dim = cfg.wsort != LV_SORT_TOP; break;
      case R_CAT: name = "Save into"; snprintf(v, sizeof v, "%s", save_category()); val = v; break;
      case R_FULL: name = "Saves"; val = cfg.wfull ? "Full size" : "Vita size"; break;
      case R_HIDDEN: {
        int nh = 0;
        for (const char *p = whidden; *p;) { while (*p == ' ') p++; if (*p) nh++; while (*p && *p != ' ') p++; }
        name = "Hidden tags";
        if (nh) snprintf(v, sizeof v, "%d", nh); else snprintf(v, sizeof v, "none");
        val = v; lit = nh > 0;
        break;
      }
      case R_AI: name = "Hide AI-made"; lit = cfg.noai; break; // (a switch below its name, and no word)
      case R_KEY: name = "API key"; val = wkeys[cfg.site][0] ? "set" : "needed"; lit = !wkeys[cfg.site][0]; break;
    }
    unsigned ic_col = on || lit ? ACC : dim ? FAINT : TEXT;
    const float e = win_item(k), big = on_off(key_of(8, k, 1), on), lt = on_off(key_of(25, 7, k), on || lit);
    GROUP(0, (1 - e) * 22, 0.7f + 0.3f * e, cx + cw / 2, cy + 38, e); // (one after another, as it opens)
    const int sw = k == R_AI;
    icon_sc(IC[k], cx + cw / 2, cy + (sw ? 24 : val[0] ? 30 : 36), (sw ? 1.2f : 1.45f) + 0.2f * big, lt > 0 && lt < 1 ? mix_col(dim ? FAINT : TEXT, ACC, lt) : ic_col);
    int nw = text_w(13, name); if (nw > cw - 12) nw = cw - 12;
    if (sw) pill_switch(30, cx + cw / 2 - 23, cy + 62, 46, 24, cfg.noai);
    text_fit(cx + (cw - nw) / 2, cy + (sw ? 54 : val[0] ? 64 : 72), on ? TEXT : DIM, 13, name, cw - 12);
    if (val[0]) { int vw = text_w(12, val); if (vw > cw - 14) vw = cw - 14; text_fit(cx + (cw - vw) / 2, cy + 82, lit ? ACC : FAINT, 12, val, cw - 14); }
    if (hit(cx, cy, cw, ch)) { sheet_sel = k; in.pressed |= SCE_CTRL_CROSS; }
  }
  win_done(34);
  { int s0 = sheet_sel;
    if (in.pressed & SCE_CTRL_DOWN) sheet_sel = sheet_sel + cols < nrows ? sheet_sel + cols : sheet_sel;
    if (in.pressed & SCE_CTRL_UP) sheet_sel = sheet_sel - cols >= 0 ? sheet_sel - cols : sheet_sel;
    // (← → move across; on a value that goes round, they're its before and after)
    int cyc = sheet_sel == R_SPAN || sheet_sel == R_CAT;
    if (!cyc && (in.pressed & SCE_CTRL_RIGHT)) { sheet_sel = sheet_sel + 1 < nrows ? sheet_sel + 1 : sheet_sel; in.pressed &= ~SCE_CTRL_RIGHT; }
    if (!cyc && (in.pressed & SCE_CTRL_LEFT)) { sheet_sel = sheet_sel > 0 ? sheet_sel - 1 : 0; in.pressed &= ~SCE_CTRL_LEFT; }
    if (s0 != sheet_sel) sfx(SFX_TICK); }
  int d = (in.pressed & SCE_CTRL_RIGHT) ? 1 : (in.pressed & SCE_CTRL_LEFT) ? -1 : (in.pressed & SCE_CTRL_CROSS) ? 1 : 0;
  if (d) {
    if (sheet_sel == R_SEARCH && (in.pressed & SCE_CTRL_CROSS)) { in.pressed = 0; open_search_sheet(); return; }
    else if (sheet_sel >= R_G && sheet_sel <= R_E && (in.pressed & SCE_CTRL_CROSS)) {
      int bit = 1 << (sheet_sel - R_G);
      if ((cfg.ratings & ~bit) & LV_R_ALL || !(cfg.ratings & bit)) { cfg.ratings ^= bit; sfx_toggle((cfg.ratings & bit) != 0); web_search(); }
      else { sfx_nope(); say("At least one rating stays on"); }
    } else if (sheet_sel == R_SPAN) {
      if (!lv_booru_has_spans(&LV_SITES[cfg.site])) { sfx_nope(); say("This site can't pick a time span"); }
      else {
        sfx(SFX_TOGGLE);
        cfg.wspan = (cfg.wspan + d + LV_NSPANS) % LV_NSPANS;
        if (cfg.wsort != LV_SORT_TOP) cfg.wsort = LV_SORT_TOP;
        web_search();
      }
    } else if (sheet_sel == R_CAT) {
      // the site's name, then the vault's categories
      int cur = -1;
      for (int c = 0; c < vault.ncats; c++) if (!strcmp(vault.cats[c], cfg.save_cat)) cur = c;
      int nx = cfg.save_cat[0] ? cur + d : (d > 0 ? 0 : vault.ncats - 1);
      if (nx < 0 || nx >= vault.ncats) cfg.save_cat[0] = 0;
      else snprintf(cfg.save_cat, sizeof cfg.save_cat, "%s", vault.cats[nx]);
      sfx(SFX_TOGGLE);
      cfg_save();
    } else if (sheet_sel == R_FULL && (in.pressed & SCE_CTRL_CROSS)) { cfg.wfull = !cfg.wfull; sfx_toggle(cfg.wfull); cfg_save(); }
    else if (sheet_sel == R_AI && (in.pressed & SCE_CTRL_CROSS)) { cfg.noai = !cfg.noai; lv_hide_ai(cfg.noai); ai_moved = 1; sfx_toggle(cfg.noai); cfg_save(); web_search(); }
    else if (sheet_sel == R_HIDDEN && (in.pressed & SCE_CTRL_CROSS) && !ime_open) { sheet = SH_NONE; ime_start(9, "Hidden tags (spaces between)", whidden, 0); }
    else if (sheet_sel == R_KEY && (in.pressed & SCE_CTRL_CROSS) && !ime_open) { sheet = SH_NONE; ime_start(10, "User ID (a number)", "", 0); }
  }
  if (sheet_sel == R_KEY && needs_key) filter_says(W / 2 - w / 2 - 6, !strcmp(LV_SITES[cfg.site].name, "Rule34") ? "rule34.xxx → My Account → Options: API Access Credentials" : "gelbooru.com → My Account → Options: API Access Credentials");
  if (sheet_sel == R_AI) filter_says(W / 2 - w / 2 - 6, cfg.noai ? "What's tagged or named as AI-made is left out, on every source" : "What's AI-made is shown like the rest");
  if (sheet_sel == R_HIDDEN) filter_says(W / 2 - w / 2 - 6, "Posts with any of these tags never show");
  if ((in.pressed & SCE_CTRL_CIRCLE) || (in.pressed & SCE_CTRL_SQUARE) || (in.tap && !(in.tap_x >= x && in.tap_x < x + w && in.tap_y >= y && in.tap_y < y + h))) { sfx(SFX_CLOSE); sheet = SH_NONE; }
  in.pressed = 0;
  in.tap = 0;
}

// ---------- the search sheet: type one, bookmark it, the tags in these results, recent, bookmarks ----------
typedef struct { char t[48]; int n; } WTagCount;
static WTagCount wtags[12];
static int nwtags;
// The tags most found in the loaded posts (not those already searched for)
static void wcount_tags(void) {
  enum { CAP = 4096 };
  static WTagCount tab[CAP]; // (one table kept, cleared each time: not 200 KB asked of the heap for every count)
  memset(tab, 0, sizeof tab);
  nwtags = 0;
  for (int k = 0; k < nposts; k++) {
    for (const char *t = posts[k].tags; t && *t;) {
      while (*t == ' ') t++;
      const char *e = t;
      while (*e && *e != ' ') e++;
      size_t n = (size_t)(e - t);
      if (n && n < 48) {
        unsigned h = 2166136261u;
        for (size_t i = 0; i < n; i++) h = (h ^ (unsigned char)t[i]) * 16777619u;
        for (unsigned i = h & (CAP - 1), probes = 0; probes < 64; i = (i + 1) & (CAP - 1), probes++) {
          if (!tab[i].n) { memcpy(tab[i].t, t, n); tab[i].t[n] = 0; tab[i].n = 1; break; }
          if (strlen(tab[i].t) == n && !memcmp(tab[i].t, t, n)) { tab[i].n++; break; }
        }
      }
      t = e;
    }
  }
  for (int i = 0; i < CAP; i++) {
    if (tab[i].n < 2 || has_hidden(tab[i].t, cfg.wquery)) continue;
    // (kept: the 12 most found, in order)
    int at = nwtags < 12 ? nwtags++ : 11;
    if (at == 11 && nwtags == 12 && tab[i].n <= wtags[11].n) continue;
    wtags[at] = tab[i];
    while (at > 0 && wtags[at].n > wtags[at - 1].n) { WTagCount x = wtags[at]; wtags[at] = wtags[at - 1]; wtags[at - 1] = x; at--; }
  }
}
enum { SR_TYPE, SR_MARK, SR_CLEAR, SR_HEAD, SR_TAG, SR_RECENT, SR_BMARK, SR_CHIPS, SR_AC };
// ---- completing the last word typed: the tags it could be (from these results' tags and the words of
// past searches), shown after the keyboard closes: in the sheet and as chips over the grid ----
static char ac_list[10][48];
static int nac, ac_chip;
static unsigned ac_until; // (the chips over the grid: until then)
static void wcount_tags(void);
static void ac_build(const char *q) {
  nac = 0;
  const char *w = strrchr(q, ' ');
  w = w ? w + 1 : q;
  if (*w == '-' || *w == '~') w++;
  size_t n = strlen(w);
  if (n < 2) return;
  wcount_tags();
  const char *cand[64];
  int nc = 0;
  for (int k = 0; k < nwtags && nc < 64; k++) cand[nc++] = wtags[k].t;
  // (the words of past searches)
  static char words[48][48];
  int nw = 0;
  for (int k = 0; k < nwrecent && nw < 48; k++) {
    char b[160];
    snprintf(b, sizeof b, "%s", wrecent[k].q);
    for (char *s = strtok(b, " "); s && nw < 48; s = strtok(NULL, " ")) { if (*s == '-' || *s == '~') s++; snprintf(words[nw++], 48, "%s", s); }
  }
  for (int k = 0; k < nw && nc < 64; k++) cand[nc++] = words[k];
  // starting with it first, then containing it; not itself; once each
  for (int pass = 0; pass < 2; pass++)
    for (int k = 0; k < nc && nac < 10; k++) {
      const char *c = cand[k];
      if (!strcasecmp(c, w)) continue;
      int ok = pass == 0 ? !strncasecmp(c, w, n) : strncasecmp(c, w, n) && strcasestr(c, w) != NULL;
      if (!ok) continue;
      int dup = 0;
      for (int j = 0; j < nac; j++) dup |= !strcmp(ac_list[j], c);
      if (!dup) snprintf(ac_list[nac++], 48, "%s", c);
    }
  ac_chip = 0;
  ac_until = nac ? frame_no + 600 : 0;
}
// the last word put in place of one of them, and searched again
static void ac_apply(int k) {
  if (k < 0 || k >= nac) return;
  char q[128];
  snprintf(q, sizeof q, "%s", cfg.wquery);
  char *w = strrchr(q, ' ');
  w = w ? w + 1 : q;
  if (*w == '-' || *w == '~') w++;
  *w = 0;
  snprintf(cfg.wquery, sizeof cfg.wquery, "%s%s", q, ac_list[k]);
  nac = 0; ac_until = 0;
  sfx(SFX_SELECT);
  web_search();
}
// chips: a row of them from x, at most to x + w; the one chosen (sel, or -1) ringed. Returns the one
// tapped, or -1.
static int chips_row(int x, int y, int w, const char *const *labels, int n, int sel) {
  int cx = x, got = -1;
  for (int k = 0; k < n; k++) {
    int cw = text_w(15, labels[k]) + 26;
    if (cx + cw > x + w) break;
    rrect(cx, y, cw, 30, 15, k == sel ? with_alpha(ACC, 230) : SURF2);
    text(cx + 13, y + 21, k == sel ? RGBA(20, 12, 16, 255) : TEXT, 15, labels[k]);
    if (hit(cx, y, cw, 30)) got = k;
    cx += cw + 8;
  }
  return got;
}
typedef struct { int kind, i; } SRow;
static float ssheet_scroll;
static void web_add_tag(const char *t, int minus) {
  char q[160];
  snprintf(q, sizeof q, "%s%s%s%s", cfg.wquery, cfg.wquery[0] ? " " : "", minus ? "-" : "", t);
  char clean[128];
  snprintf(cfg.wquery, sizeof cfg.wquery, "%s", lv_booru_clean(q, clean, sizeof clean));
}
static void draw_search_sheet(void) {
  const int w = 520, x = W - w - 12, y = 46, rh = 44, view = H - BAR - y - 10;
  WINDOW(112, GO_RIGHT, x, y, w, view);
  popup_backdrop(130, win_up);
  SRow rows[64];
  int n = 0;
  rows[n++] = (SRow){SR_TYPE, 0};
  if (nac && cfg.wquery[0]) rows[n++] = (SRow){SR_AC, 0};
  // (the recent searches on this site, as chips under it)
  const char *chip_l[8];
  int chip_i[8], nchip = 0;
  for (int k = 0; k < nwrecent && nchip < 8; k++) if (wrecent[k].site == cfg.site && wrecent[k].q[0]) { chip_i[nchip] = k; chip_l[nchip++] = wrecent[k].q; }
  if (nchip) rows[n++] = (SRow){SR_CHIPS, 0};
  if (cfg.wquery[0]) { rows[n++] = (SRow){SR_MARK, 0}; rows[n++] = (SRow){SR_CLEAR, 0}; }
  if (nwtags) { rows[n++] = (SRow){SR_HEAD, 0}; for (int k = 0; k < nwtags; k++) rows[n++] = (SRow){SR_TAG, k}; }
  if (nwrecent) { rows[n++] = (SRow){SR_HEAD, 1}; for (int k = 0; k < nwrecent && n < 60; k++) rows[n++] = (SRow){SR_RECENT, k}; }
  if (nwmarks) { rows[n++] = (SRow){SR_HEAD, 2}; for (int k = 0; k < nwmarks && n < 64; k++) rows[n++] = (SRow){SR_BMARK, k}; }
  if (sheet_sel >= n) sheet_sel = n - 1;
  while (sheet_sel > 0 && rows[sheet_sel].kind == SR_HEAD) sheet_sel--;
  rrect(x, y, w, view, 16, SURF);
  // (the chosen row kept in sight)
  float want = sheet_sel * rh;
  if (want - ssheet_scroll > view - rh * 2) ssheet_scroll = want - (view - rh * 2);
  if (want - ssheet_scroll < rh) ssheet_scroll = want - rh;
  if (ssheet_scroll < 0) ssheet_scroll = 0;
  int marked = cfg.wquery[0] && wsearch_find(wmarks, nwmarks, cfg.site, cfg.wquery) >= 0;
  const float to_ = roundf(ssheet_scroll), sat = follow_from(key_of(25, 8, w), to_, to_, 0.32f), at = floorf(sat + 0.5f); // (it glides there)
  {
  CLIP(x, y + 4, x + w, y + view - 4);
  SCROLLED(0, at - sat);
  row_light(11, x + 6, y + 8 + sheet_sel * rh, -at, w - 12, rh - 4, 10, SURF2);
  for (int k = 0; k < n; k++) {
    int ry = y + 8 + k * rh - (int)at;
    if (ry + rh < y || ry > y + view) continue;
    SRow r = rows[k];
    const float e = k < 12 ? win_item(k) : 1; // (its rows come in one after another as it opens)
    GROUP(40 * (1 - e), 0, 1, 0, 0, e);
    if (r.kind == SR_HEAD) {
      static const char *heads[] = {"Tags in these results  (✕ add, □ leave out)", "Recent  (□ forgets one)", "Bookmarks  (□ removes one)"};
      text(x + 20, ry + 28, FAINT, 14, heads[r.i]);
      continue;
    }
    char b[200];
    switch (r.kind) {
      case SR_TYPE: text(x + 20, ry + 27, TEXT, 17, "Search"); text_fit(x + 110, ry + 27, cfg.wquery[0] ? ACC : FAINT, 15, cfg.wquery[0] ? cfg.wquery : "type tags, like blue_hair smile", w - 130); break;
      case SR_MARK: text(x + 20, ry + 27, TEXT, 17, marked ? "★ Bookmarked (✕ to remove)" : "☆ Bookmark this search"); break;
      case SR_CLEAR: text(x + 20, ry + 27, TEXT, 17, "Clear the search"); break;
      case SR_CHIPS: {
        static int chip_sel;
        if (chip_sel >= nchip) chip_sel = nchip - 1;
        if (k == sheet_sel && (in.pressed & SCE_CTRL_RIGHT)) { if (chip_sel < nchip - 1) { chip_sel++; sfx(SFX_TICK); } else sfx_bump(); }
        if (k == sheet_sel && (in.pressed & SCE_CTRL_LEFT)) { if (chip_sel > 0) { chip_sel--; sfx(SFX_TICK); } else sfx_bump(); }
        int t = chips_row(x + 20, ry + 6, w - 40, chip_l, nchip, k == sheet_sel ? chip_sel : -1);
        if (t >= 0) { chip_sel = t; sheet_sel = k; in.pressed |= SCE_CTRL_CROSS; in.tap = 0; }
        r.i = chip_i[chip_sel < 0 ? 0 : chip_sel];
        rows[k].i = r.i;
        break;
      }
      case SR_AC: {
        const char *l[10];
        for (int j = 0; j < nac; j++) l[j] = ac_list[j];
        if (k == sheet_sel && (in.pressed & SCE_CTRL_RIGHT)) { if (ac_chip < nac - 1) { ac_chip++; sfx(SFX_TICK); } else sfx_bump(); }
        if (k == sheet_sel && (in.pressed & SCE_CTRL_LEFT)) { if (ac_chip > 0) { ac_chip--; sfx(SFX_TICK); } else sfx_bump(); }
        int t = chips_row(x + 20, ry + 6, w - 40, l, nac, k == sheet_sel ? ac_chip : -1);
        if (t >= 0) { ac_chip = t; sheet_sel = k; in.pressed |= SCE_CTRL_CROSS; in.tap = 0; }
        break;
      }
      case SR_TAG: text(x + 30, ry + 27, TEXT, 17, wtags[r.i].t); snprintf(b, sizeof b, "%d", wtags[r.i].n); text(x + w - 26 - text_w(14, b), ry + 27, FAINT, 14, b); break;
      case SR_RECENT: case SR_BMARK: {
        const WSearch *s = r.kind == SR_RECENT ? &wrecent[r.i] : &wmarks[r.i];
        text_fit(x + 30, ry + 27, TEXT, 17, s->q, w - 170);
        text(x + w - 26 - text_w(13, LV_SITES[s->site].name), ry + 27, FAINT, 13, LV_SITES[s->site].name);
        break;
      }
    }
    if (r.kind != SR_CHIPS && r.kind != SR_AC && hit(x, ry, w, rh)) { sheet_sel = k; in.pressed |= SCE_CTRL_CROSS; }
  }
  }
  win_done(16);
  if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) sfx(SFX_TICK);
  if (in.pressed & SCE_CTRL_DOWN) do sheet_sel = (sheet_sel + 1) % n; while (rows[sheet_sel].kind == SR_HEAD);
  if (in.pressed & SCE_CTRL_UP) do sheet_sel = (sheet_sel + n - 1) % n; while (rows[sheet_sel].kind == SR_HEAD);
  SRow r = rows[sheet_sel];
  int go = (in.pressed & SCE_CTRL_CROSS) != 0, sq = (in.pressed & SCE_CTRL_SQUARE) != 0;
  if (go || sq) {
    switch (r.kind) {
      case SR_TYPE: if (go && !ime_open) { sheet = SH_NONE; ime_start(3, "Search tags", cfg.wquery, 0); } break;
      case SR_MARK:
        if (!go) break;
        if (marked) wsearch_drop(wmarks, &nwmarks, wsearch_find(wmarks, nwmarks, cfg.site, cfg.wquery), DATA "/web_marks.txt");
        else if (nwmarks < 30) { wmarks[nwmarks].site = cfg.site; snprintf(wmarks[nwmarks].q, sizeof wmarks[nwmarks].q, "%s", cfg.wquery); nwmarks++; wlist_save(DATA "/web_marks.txt", wmarks, nwmarks); }
        sfx(marked ? SFX_CLOSE : SFX_DONE);
        break;
      case SR_CLEAR: if (go) { sfx(SFX_CLOSE); cfg.wquery[0] = 0; sheet = SH_NONE; web_search(); } break;
      case SR_TAG: sfx(SFX_SELECT); web_add_tag(wtags[r.i].t, sq); sheet = SH_NONE; web_search(); break;
      case SR_AC: if (go) { sheet = SH_NONE; ac_apply(ac_chip); } break;
      case SR_CHIPS: r.kind = SR_RECENT; // (a chip: a recent search, as its row would be)
      /* fall through */
      case SR_RECENT: case SR_BMARK: {
        WSearch *a = r.kind == SR_RECENT ? wrecent : wmarks;
        int *na = r.kind == SR_RECENT ? &nwrecent : &nwmarks;
        if (sq) { sfx(SFX_DELETE); wsearch_drop(a, na, r.i, r.kind == SR_RECENT ? DATA "/web_recent.txt" : DATA "/web_marks.txt"); break; }
        sfx(SFX_SELECT);
        WSearch s = a[r.i];
        cfg.site = s.site;
        snprintf(cfg.wquery, sizeof cfg.wquery, "%s", s.q);
        if (!LV_SITES[cfg.site].hot && cfg.wsort == LV_SORT_HOT) cfg.wsort = LV_SORT_LATEST;
        sheet = SH_NONE;
        web_search();
        break;
      }
    }
  }
  if ((in.pressed & SCE_CTRL_CIRCLE) || (in.tap && in.tap_x < x)) { sfx(SFX_CLOSE); sheet = SH_NONE; }
  in.pressed = 0;
  in.tap = 0;
}
static void open_search_sheet(void) {
  wlists_load();
  wcount_tags();
  sheet = SH_SEARCH;
  sheet_sel = 0;
  ssheet_scroll = 0;
  sfx(SFX_OPEN);
}

// ---------- the grid ----------

static int bs_active(void);          // (browser_setup.c: the first start's window, defaults chosen)
static void draw_browser_setup(void);
// (the page loading, nothing of it here yet: cards still empty, in rows as they'll be, a light passing over them;
//  a: how much of them shows)
static float ghost_shape(int k) { static const float A[] = {0.72f, 1.5f, 0.8f, 1.33f, 0.66f, 0.9f, 1.78f, 0.7f, 1.4f, 0.75f, 1.0f, 0.68f, 1.6f, 0.8f, 0.72f, 1.3f}; return A[k & 15]; }
static void web_ghosts(float a) {
  static Grid g; static int made_h;
  const int h = WSIZE_H[cfg.wsize >= 1 && cfg.wsize <= 3 ? cfg.wsize - 1 : 1];
  if (made_h != h || !g.n) { const int keep = ROW_H; ROW_H = h; grid_build(&g, 16, ghost_shape); ROW_H = keep; made_h = h; }
  GROUP(0, 0, 1, 0, 0, a);
  for (int k = 0; k < g.n; k++) {
    const Rect r = g.r[k];
    if (TOP + WEB_PAD + r.y > H) break;
    skeleton(r.x, TOP + WEB_PAD + r.y, r.w, r.h, 8);
  }
}
// (a post on its way into the vault: how far, round its corner; and once it's there, a check on a disc)
static void web_card_saved(const LvPost *p, Card *card, float x, float y, float cw, float ch, int saved) {
  const float in_ = spring(&card->pick, saved, 0.4f, 0.42f, 0.004f), a = cv_01(in_);
  if (a > 0.01f) { // (the card dimmed a touch; the disc springs in as the save's done)
    rrect(x, y, cw, ch, 10, RGBA(0, 0, 0, (int)(70 * a)));
    const float cx = x + 20, cy = y + 20;
    GROUP(0, 0, 0.5f + 0.5f * in_, cx, cy, a);
    circle(cx, cy + 1.5f, 14, RGBA(0, 0, 0, 120));
    circle(cx, cy, 13, mix_col(SURF2, ACC, 0.3f));
    circle(cx, cy, 11.5f, ACC);
    sheen(cx - 11.5f, cy - 11.5f, 23, 23, 11.5f, 0, 0.6f, 60); // (light on its top)
    icon_sc("check", cx, cy, 1.2f, RGBA(20, 12, 16, 255));
    if (card->was_pick) pop_ring_at(card->pick_at, cx, cy, 12, ACC);
  } else if ((saving || nsaveq) && is_saving(p)) {
    const float cx = x + 22, cy = y + 22;
    circle(cx, cy, 15, RGBA(0, 0, 0, 150));
    if (saving && dl_going() && dls[0].total > 0 && !strcmp(wres_key(p), save_key)) {
      ring(cx, cy, 11, 2.5f, with_alpha(TEXT, 50));
      SOFT(1);
      arc(cx, cy, 11, 2.5f, 0, follow_from(key_of(24, 3, 3), 0, fminf(1, (float)dls[0].have / dls[0].total), 0.15f), ACC);
      icon_sc("save", cx, cy, 0.7f, TEXT);
    } else spinner(cx, cy, 8);
  }
}
// (a video of 1080p or more, heavy going for the Vita: a turtle and how large it is, in the card's upper corner. busy: a check
//  or a save's ring is in the other one. It slides under that where there's no room for both)
static void web_card_res(const LvPost *p, int k, float x, float y, float cw, int busy) {
  const char *res = lv_post_res(p);
  if (!res) return;
  const int small = cw < 84, fs = small ? 11 : 12, t = small ? 17 : 20, from = small ? 22 : 28; // (from: where its words begin)
  const float w = from + text_w(fs, res) + (small ? 5 : 7), px = x + cw - w - 4, py = y + 6, u = run(p->told, 18);
  const float down = cw < w + 44 ? 31 * follow_from(key_of(76, k, 0), busy, busy, 0.22f) : 0;
  GROUP(0, down, 0.7f + 0.3f * cv_back(u), px + w / 2, py + 10, cv_01(u * 2));
  rrect(px, py, w, 20, 10, RGBA(0, 0, 0, 150));
  icon_sc("turtle", px + (small ? 3 : 5) + t / 2.0f, py + 10, t / 20.0f, RGBA(170, 226, 138, 255));
  icon_sc("turtle_shell", px + (small ? 3 : 5) + t / 2.0f, py + 10, t / 20.0f, RGBA(79, 174, 90, 255));
  text(px + from, py + 15, TEXT, fs, res);
}
static int web_card_at(float px, float py) {
  for (int k = grid_first(&wgrid, wscroll - 8); k < nposts && k < wgrid.n; k++) {
    const Rect r = wgrid.r[k];
    const float y = TOP + WEB_PAD + r.y - wscroll;
    if (y > H) break;
    if (px >= r.x && px < r.x + r.w && py >= y && py < y + r.h) return k;
  }
  return -1;
}
static void web_fly_draw(void);
static int again_gen; // (the search a refresh began)
static int web_again_how(void) { return screen != S_WEB || again_gen != wgen ? 2 : wloading || (!nposts && !werr[0]) ? 0 : nposts ? 1 : 2; }
static void draw_web(void) {
  PT("web in");
  web_start();
  PT("web_start");
  const int bs_live = !page_behind && bs_active();
  Input bs_in = in; // (the first start's window up: it has the input, the Browser none)
  if (bs_live) { in_none(); ring_off = 1; }
  if (!page_behind) add_site_poll();
  saved_look();
  PT("saved_build");
  if (!nposts && !wloading && !wend && !werr[0] && !page_behind) {
    web_search();
    if (!resume_checked) { resume_checked = 1; resume_pages = cfg.wpages; resume_sel = cfg.wpages > 0 ? cfg.wsel : -1; }
  }
  // (remembered as it goes, for next time)
  cfg.wpages = wpage;
  cfg.wsel = wsel;
  float content = wgrid.height + WEB_PAD + 54;
  float view_h = H - TOP - BAR;
  float max_scroll = fmaxf(0, content - view_h);
  int sheet_open = sheet != SH_NONE && !page_behind;
  if (!sheet_open && !dlp_open) dlp_gesture();
  int pane_input = dlp_open; // (the pane open: the grid takes no input)
  Input pane_saved = in;
  Input qm_saved = in; // (the quick menu, when it's up, has the input: the grid none)
  const int qm_open_was = qm_open;
  if (qm_open || own_open || pane_input) in_none();

  // (two fingers pinched apart or together: the cards a size bigger or smaller; the card between the
  //  fingers stays where it is)
  {
    static float pd0;
    if (!sheet_open && in.tcount >= 2) {
      float d = hypotf(in.t2x - in.tx, in.t2y - in.ty);
      if (pd0 <= 0) pd0 = d;
      else if (d > pd0 * 1.35f || d < pd0 * 0.74f) {
        int cur = cfg.wsize >= 1 && cfg.wsize <= 3 ? cfg.wsize - 1 : 1, ns = cur + (d > pd0 ? 1 : -1);
        pd0 = d;
        if (ns >= 0 && ns <= 2) {
          float mx = (in.tx + in.t2x) / 2.0f, my = (in.ty + in.t2y) / 2.0f, ay = my;
          int anchor = web_card_at(mx, my);
          if (anchor >= 0) ay = TOP + WEB_PAD + wgrid.r[anchor].y - wscroll;
          else anchor = wsel;
          cfg.wsize = ns + 1;
          cfg_save();
          web_regrid();
          if (anchor >= 0 && anchor < wgrid.n) { wscroll = TOP + WEB_PAD + wgrid.r[anchor].y - ay; wsel = anchor; }
          sfx(SFX_TOGGLE);
          static const char *const NM[] = {"Small", "Medium", "Large"};
          say(NM[ns]);
        }
      }
      in.touching = 0; in.tap = 0; in.flicked = 0; // (a pinch isn't a scroll or a tap)
    } else if (in.tcount < 2) pd0 = 0;
  }
  web_reshape(!page_behind);
  static Hold whold;
  static Glide wglide; // (the page on its way to the chosen card)
  if (!sheet_open && !page_behind) {
    if (in.touching && in.ty > TOP && in.ty < H - BAR) { scroll_drag(&wscroll, -in.drag_dy, max_scroll); wscroll_v = 0; }
    if (in.flicked && in.down_y > TOP) wscroll_v = -in.fvy * 1.6f;
    if (in.bdy) scroll_drag(&wscroll, -in.bdy * 1.5f, max_scroll);
    in.pressed |= stick_dirs(); // (the left stick moves the selection, as the D-pad)
    if (whold.on) in.pressed &= ~(SCE_CTRL_UP | SCE_CTRL_DOWN); // (held up or down: hold_run, below)
    if (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_DOWN | SCE_CTRL_UP)) {
      int v = sel_in_view(&wgrid, wsel, wscroll, view_h);
      if (v >= 0 && v != wsel) { wsel = v; in.pressed &= ~(SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_DOWN | SCE_CTRL_UP); sfx(SFX_TICK); }
    }
    int before = wsel;
    if (in.pressed & SCE_CTRL_RIGHT) wsel++;
    if (in.pressed & SCE_CTRL_LEFT) wsel--;
    if (wsel >= nposts) wsel = nposts - 1;
    if (wsel < 0) wsel = 0;
    if (in.pressed & SCE_CTRL_DOWN) wsel = grid_move(&wgrid, wsel, 1);
    if (in.pressed & SCE_CTRL_UP) wsel = grid_move(&wgrid, wsel, -1);
    // (the chosen card brought into sight by gliding the page there, not a jump)
    if (wsel == before && nposts && (in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_UP | SCE_CTRL_RIGHT))) sfx_bump(); // (already at the end that way; ↓ at the bottom loads more)
    if (wsel != before && wsel < wgrid.n) {
      sfx(SFX_TICK);
      const Rect r = wgrid.r[wsel];
      glide_see(&wglide, wscroll, wscroll_v, r.y, r.y + r.h + 10, view_h, max_scroll);
      if (before >= 0 && before < wgrid.n && fabsf(r.y - wgrid.r[before].y) > 8) chrome_lead(r.y > wgrid.r[before].y ? 1 : -1, max_scroll);
    }
    if (in.touching) wglide.on = 0;
    {
      const int was = wsel;
      wsel = hold_run(&whold, &wgrid, wsel, bs_live || qm_open || own_open || pane_input ? 0 : hold_push(), &wscroll, &wscroll_v, view_h, max_scroll, &wglide);
      if (wsel != was) { sfx(SFX_TICK); chrome_lead(whold.dir, max_scroll); }
    }
    // (by a spring: held down, the D-pad moves the page on without a stop at every row)
    if (!whold.on && !glide_run(&wglide, &wscroll, &wscroll_v, max_scroll) && !in.touching && !in.bdy) scroll_run(&wscroll, &wscroll_v, max_scroll);
    // pulled down past the top, and let go once the ring goes round: a fresh search
    if (pull_down(wscroll, TOP, nposts > 0)) { sfx(SFX_OPEN); web_search(); again_gen = wgen; say_going("Refreshing", "Refreshed", web_again_how); }
  }
  if (!page_behind) {
    static float last;
    if (!sheet_open) chrome_follow(wscroll - last, wscroll); else chrome_target = 0;
    last = wscroll;
  }

  int first = grid_first(&wgrid, wscroll - 8);
  static int wlast_top_row = -1;
  // (a row going by: a tick, while the stick moves the page or it's been flung; the ticks follow the
  //  speed (sfx.c), and a fast run that stops gets one soft landing tick)
  if (!page_behind) {
    int coasting = !in.touching && !whold.on && fabsf(wscroll_v) > 3;
    if (first < wgrid.n && wgrid.row[first] != wlast_top_row) { if (wlast_top_row >= 0 && coasting) sfx(SFX_TICK); wlast_top_row = wgrid.row[first]; }
    if (!in.ly && !coasting && !in.touching) sfx_scroll_settle();
  }
  int wanted[48], nw = 0, last = first;
  // (a tap on the "Did you mean" strip is the strip's, not the cards' under it)
  int strip_on = nac && !sheet_open && !page_behind && (frame_no < ac_until || (!nposts && !wloading));
  int strip_tap = strip_on && in.tap && in.tap_y >= TOP + 2 && in.tap_y < TOP + 44;
  if (strip_tap) in.tap = 0;
  int flinging = fabsf(wscroll_v) > 30; // (flung fast: no previews asked for in passing; rings shown)
  float fr_x = -9, fr_y = 0, fr_w = 0, fr_h = 0;
  int better[48], nb = 0; // (those whose picture was made for another size of card, after those with none)
  int small[24], ns = 0, bare = 0; // (those whose preview's too small for their card and could be had larger; those with none yet)
  LoopSeen seen[LOOP_SEEN + LOOP_NEXT]; int nseen = 0; // (the videos in sight, then the next ones)
  static Cards cards; static unsigned cards_gen;
  const int anew = cards_gen != (unsigned)wgen; // (another search: what was there goes, and what's found comes in, one after another)
  cards_gen = wgen;
  { // (what's to come, until it does; it goes as the cards come in over it)
    static unsigned load_at; static int load_gen = -1;
    const int waits = !nposts && wloading && lv_net_online();
    if (load_gen != (int)wgen) { load_gen = (int)wgen; load_at = now_at(); }
    const float a = follow_from(key_of(24, 4, 4), 0, waits && frame_no - load_at > 8, 0.2f);
    if (a > 0.01f) web_ghosts(a);
  }
  const float at = floorf(wscroll + 0.5f); // (everything on whole pixels, sharp at rest, and moved by the fraction left while it scrolls)
  GROUP_AS(scrolled, grp_with(0, at - wscroll, 1, 0, 0, 1));
  cards_begin(&cards, wgrid.built, anew);
  for (int k = first; k < nposts && k < wgrid.n; k++) {
    Rect rc = wgrid.r[k];
    float x = rc.x, y = TOP + WEB_PAD + rc.y - at, cw = rc.w, ch = rc.h;
    if (y > H) break;
    last = k + 1;
    if (y + ch < TOP - 4) continue;
    LvPost *p = &posts[k];
    vita2d_texture *t = preview_of(k);
    const int saved = is_saved(p), video = lv_post_is_video(p);
    CardAt go;
    Card *card = card_here(&cards, web_key(k), x, y, cw, ch, t ? tray_pic(&web_tray, wslot_of, k) : NULL, saved, &go);
    const int st = flag_get(wstate[k]);
    if (!t && st != 3 && !flinging && nw < 48) wanted[nw++] = k;
    else if (t && !flinging && nb < 48 && preview_due(k)) better[nb++] = k;
    bare += !t && st != 3;
    if (t && ns < 24 && flag_get(p->larger) != 3 && p->pv_h) { const Pic *q = tray_pic(&web_tray, wslot_of, k); if (q && q->coarse && q->ah > p->pv_h * web_soft() && preview_larger(p)) small[ns++] = k; }
    // (its picture's in the full view, or on its way there or back, or lifted out by the quick menu: its place is empty)
    if (fly_card(&wfly, web_key(k), x + go.dx, y + go.dy, cw, ch) || qm_has(k)) { card->lift = (Spring){0, 0}; continue; }
    const int on = k == wsel && !in.touching && !sheet_open && !qm_open;
    // (the chosen one lifts a little, a soft shadow under it, and the one it was before settles back; under a finger, pressed in)
    const float lu = spring(&card->lift, on, 0.42f, 0.78f, 0.004f), g = roundf(3 * cv_01(lu));
    const float sc = sink(key_of(11, k & 4095, 3), !sheet_open && in.touching && !in.moved && in.down_y > TOP && in.down_y < H - BAR && in.down_x >= x && in.down_x < x + cw && in.down_y >= y && in.down_y < y + ch);
    GROUP(go.dx, go.dy - 3 * lu, go.sc * sc, x + cw / 2, y + ch / 2, go.a);
    if (lu > 0.01f) rrect_round(x - g + 3, y - g + 9, cw + 2 * g - 6, ch + 2 * g, 10, RGBA(0, 0, 0, (int)(110 * cv_01(lu))));
    if (on) { fr_x = x - 3; fr_y = y - 6; fr_w = cw + 6; fr_h = ch + 6; }
    // (a video that moves (loops.c, web_loops.c): over its still, and once it's all to be seen without that)
    Loop *lp = video && st != 3 ? loop_on(1, web_key(k), !cfg.oneprev || on) : NULL;
    if (video && nseen < LOOP_SEEN && (!cfg.oneprev || on)) seen[nseen++] = (LoopSeen){web_key(k), k};
    if (t && lp && lp->a >= 1) {}
    else if (t) {
      draw_cover_lift(t, x - g, y - g, cw + 2 * g, ch + 2 * g, g / 3, on, RGBA(255, 255, 255, 255));
      const float come = pic_in(tray_pic(&web_tray, wslot_of, k)); // (its picture just come: fading up from the loading card)
      if (come < 1) vita2d_draw_rectangle(x - g, y - g, cw + 2 * g, ch + 2 * g, with_alpha(SURF, (int)(255 * (1 - come))));
    } else if (st == 3) { rrect(x - g, y - g, cw + 2 * g, ch + 2 * g, 8, SURF); text_center(x + cw / 2, y + ch / 2, FAINT, 14, "No preview"); }
    else {
      skeleton(x - g, y - g, cw + 2 * g, ch + 2 * g, 8);
      spinner(x + cw / 2, y + ch / 2, 8); // (a loading ring: the grid never waits for its preview)
    }
    if (lp) loop_draw(lp, x - g, y - g, cw + 2 * g, ch + 2 * g, g / 3, on);
    char vlen[16] = "";
    if (video && p->duration > 0) { int d = p->duration; snprintf(vlen, sizeof vlen, d >= 3600 ? "%d:%02d:%02d" : "%d:%02d", d >= 3600 ? d / 3600 : d / 60, d >= 3600 ? d / 60 % 60 : d % 60, d % 60); }
    const char *badge = video ? (vlen[0] ? vlen : "VIDEO") : post_gif(p) ? "GIF" : NULL;
    if (wvgrid >= 0 && video && !(lp && lp->a >= 1)) round_tri(x + cw / 2 + 1, y + ch / 2, 15 * (1 + 0.16f * cv_01(lu)), RGBA(255, 255, 255, (int)(255 * (1 - (lp ? cv_soft(lp->a) : 0))))); // (a video grid: a play mark in the middle, just a rounded triangle, no ring round it. It goes once the video moves)
    if (badge) {
      int tw = text_w(12, badge);
      rrect(x + cw - tw - 16, y + ch - 26, tw + 12, 20, 10, RGBA(0, 0, 0, 150));
      text(x + cw - tw - 10, y + ch - 11, TEXT, 12, badge);
    }
    if (video) web_card_res(p, k, x, y, cw, saved || ((saving || nsaveq) && is_saving(p)));
    web_card_saved(p, card, x, y, cw, ch, saved);
    touch_film(key_of(11, k & 4095, 8), !sheet_open && touch_on(x, y, cw, ch) && in.down_y > TOP && in.down_y < H - BAR, x - g, y - g, cw + 2 * g, ch + 2 * g, 10);
    if (!sheet_open && !qm_open && hit((int)x, (int)y, (int)cw, (int)ch) && in.tap_y > TOP && in.tap_y < H - BAR) {
      wsel = k;
      if (saved && !video) { lib_locate(p->page); return; } // (saved already: shown in the Library)
      sfx(SFX_SELECT); web_view(k, S_WEB); return;
    }
  }
  cards_end(&cards);
  if (fr_x >= -2) focus_ring(fr_x, fr_y, fr_w, fr_h);
  // the quick menu: △ on the chosen card, or a finger held still on one for half a second
  if (!sheet_open && !qm_open && !pane_input && !page_behind) {
    if ((in.pressed & SCE_CTRL_TRIANGLE) && nposts) { qm_show(wsel); in.pressed &= ~SCE_CTRL_TRIANGLE; }
    static int held_fired;
    if (!in.touching) held_fired = 0;
    if (in.touching && !in.moved && !held_fired && in.down_y > TOP && in.down_y < H - BAR) {
      const int fires = frame_no - in.down_frame > 30, k = fires || just(in.down_frame, 6) ? web_card_at(in.down_x, in.down_y) : -1;
      if (k >= 0 && !fires) charge_at(1);
      else if (k >= 0) { held_fired = 1; touch_used(); wsel = k; charge_end(); qm_show(k); }
    }
    if (held_fired) in.tap = 0; // (the finger lifting isn't a tap on the card)
    if (!in.tap) {
      const int finger = in.touching && !in.moved && in.down_y > TOP && in.down_y < H - BAR;
      web_ahead(finger ? (frame_no - in.down_frame >= 3 ? web_card_at(in.down_x, in.down_y) : -1) : in.touching || touch_mode || fabsf(wscroll_v) >= 1 ? -1 : wsel, finger);
    }
  }
  PT("web: cards");
  web_fly_draw(); // (a picture on its way home from the full view: over the cards, under the header and the bar)
  // (the next screenful the way it's going)
  if (!page_behind) {
    if (!flinging) {
      for (int j = 0; j < nb && nw < 48; j++) wanted[nw++] = better[j];
      int up = wscroll_v < -1 || in.ly < -0.2f || (in.touching && in.drag_dy > 2), ahead = tray_ahead(&web_tray, 18);
      for (int j = 0; j < ahead && nw < 48; j++) {
        int k = up ? first - 1 - j : last + j;
        if (k < 0 || k >= nposts) break;
        if (wstate[k] == 1 || preview_due(k)) wanted[nw++] = k;
      }
    } else if (!in.touching) { // (flung: where it'll stop is known from the start: the cards there are asked for now, none in passing)
      const float land = fminf(fmaxf(wscroll + wscroll_v / 0.06f, 0), max_scroll);
      for (int k = grid_first(&wgrid, land - 8); k < nposts && k < wgrid.n && nw < 48; k++) {
        if (TOP + WEB_PAD + wgrid.r[k].y - land > H) break;
        if (wstate[k] == 1 || preview_due(k)) wanted[nw++] = k;
      }
    }
    ask_previews(wanted, nw);
    ask_larger(small, bare || nb || flinging ? 0 : ns, first, last);
    // (the videos in sight move once it has all of that, the chosen one first)
    for (int k = 1; k < nseen; k++) if (seen[k].at == wsel) { const LoopSeen s = seen[k]; memmove(seen + 1, seen, (size_t)k * sizeof *seen); seen[0] = s; }
    lv_stream_rest(flinging || bare || nwwant > 0);
    // (and the next ones the way it's going get their first moment, once those in sight have it)
    int nnext = 0, unasked = 0;
    const int back = wscroll_v < -1 || in.ly < -0.2f || (in.touching && in.drag_dy > 2);
    for (int k = back ? first - 1 : last, m = 0; k >= 0 && k < nposts && k < wgrid.n && m < 40 && nnext < LOOP_NEXT; k += back ? -1 : 1, m++)
      if (lv_post_is_video(&posts[k]) && wstate[k] != 3) seen[nseen + nnext++] = (LoopSeen){web_key(k), k};
    for (int j = 0; j < nwwant && j < 48; j++) unasked |= wwant[j] >= first && wwant[j] < last; // (a still in sight that nobody has asked for yet)
    const int clear = !sheet_open && !qm_open && !dlp_open && !own_open && !bs_live && wfly.phase == FLY_NONE;
    loops_seen(1, seen, nseen, nnext, (float)WSIZE_H[cfg.wsize >= 1 && cfg.wsize <= 3 ? cfg.wsize - 1 : 1],
      (bare || nwwant ? 0 : 2) | (clear && !flinging && !unasked ? 4 : 0) | (clear && !in.touching && fabsf(wscroll_v) < 0.5f && !whold.on && !wglide.on && !bare && !nwwant && !wloading));
    // the next page, before the end is reached
    if (last + (last - first + 1) * 2 + 12 >= nposts) web_more(); // (two screens before the end: rarely a wait at the bottom)
  }
  grp_back_to(&scrolled);
  // (the last word typed could be one of these: chips over the grid for a while, or while there's
  //  nothing found)
  {
    const float su = follow_from(key_of(24, 5, 5), 0, strip_on, 0.3f);
    if (strip_on && strip_tap) in.tap = 1;
    if (su > 0.01f && nac) {
      const char *l[10];
      for (int j = 0; j < nac; j++) l[j] = ac_list[j];
      int y = TOP + 8;
      int lw = text_w(14, "Did you mean") + 24;
      GROUP(0, -40 * (1 - su), 1, 0, 0, su);
      rrect(14, y - 4, W - 28, 38, 19, with_alpha(SURF, 235));
      text(28, y + 19, DIM, 14, "Did you mean");
      const Input keep = in; if (!strip_on) in.tap = 0; // (on its way out it's only a picture)
      int t = chips_row(14 + lw, y, W - 28 - lw - 40, l, nac, -1);
      rrect(W - 52, y, 30, 30, 15, SURF2);
      icon_sc("xmark", W - 37, y + 15, 0.62f, DIM); // (a way to shut it, not the button)
      const int shut = hit(W - 56, y - 4, 40, 38);
      if (!strip_on) in = keep;
      if (shut) { nac = 0; ac_until = 0; in.tap = 0; }
      else if (t >= 0) { in.tap = 0; ac_apply(t); return; }
    }
  }
  if (!nposts) {
    if (!lv_net_online()) { empty_mark("wifi", W / 2, TOP + 92, DIM); title_center(W / 2, TOP + 166, TEXT, 22, "Not connected"); text_center(W / 2, TOP + 192, DIM, 14, "Turn on Wi-Fi in the Vita's settings"); }
    else if (wloading) {
      spinner(W / 2, pull_ring_y(TOP + 150), 22);
      again_note(1, -1, TOP + 206, list_again);
      // (still nothing after 15 s: the next source offered)
      static unsigned load_at; static int load_gen = -1;
      if (load_gen != (int)wgen) { load_gen = (int)wgen; load_at = frame_no; }
      if (frame_no - load_at > 900 && !page_behind) src_next_offer(TOP + 236);
    } else {
      decor_draw(DEC_CROPTOP, W - 150, H - BAR + 6, 240, 255);
      if (!werr[0]) { // (no results: a magnifying glass)
        empty_mark("big_search", W / 2, TOP + 92, ACC);
        title_center(W / 2, TOP + 160, TEXT, 22, "No results");
        text_center(W / 2, TOP + 186, DIM, 14, "Try other tags or ratings");
      } else text_center(W / 2, TOP + 150, DIM, 18, werr);
      // (a button to ask again, but where it's the key that's missing; \u25a1 too when it's the site that said no)
      if (werr[0] && !page_behind && !(LV_SITES[cfg.site].needs_key == 1 && !wkeys[cfg.site][0]) && again_button(W / 2, TOP + 176, strstr(werr, "answered") != NULL)) { web_search(); return; }
      // (an error of any kind: the next source of pictures offered, and taken by itself after 5 s)
      if (werr[0] && !page_behind) src_next_offer(TOP + 236);
    }
  } else { // (at the end: more coming, or why there's none)
    const int failed = wend && werr[0];
    const float mu = follow_from(key_of(24, 6, 6), 0, (wloading || failed) && last >= nposts, 0.3f);
    if (mu > 0.01f && more_pill(mu, failed, werr) && failed) { wmore.at = now_at(); web_more(); }
  }
  if (max_scroll > 0) { // (how far down the page: brighter while it moves)
    const float bh = fmaxf(30, view_h * view_h / content), by = TOP + (view_h - bh) * cv_01(wscroll / max_scroll);
    const float mv = follow(key_of(24, 7, 7), fabsf(wscroll_v) > 0.5f || (in.touching && in.moved));
    SOFT(1);
    rrect_round(W - 6, by, 4, bh, 2, with_alpha(TEXT, (int)(50 + 100 * mv)));
  }
  { // (a site being looked at, to be added)
    const float au = follow_from(key_of(24, 8, 8), 0, add_state == 1, 0.3f);
    if (au > 0.01f) { GROUP(0, 30 * (1 - au), 1, 0, 0, au); rrect(W - 210, H - BAR - 52, 194, 40, 20, with_alpha(SURF2, 240)); spinner(W - 186, H - BAR - 32, 10); text(W - 166, H - BAR - 26, DIM, 14, "Looking at the site\u2026"); }
  }

  PT("web: under the cards");
  // --- the top: one row: the site (the tab button), the search, the filter, the sort, the light ---
  { const float hu = wfly.phase == FLY_HOME ? cv_out2(run(wfly.at, 16)) : 1; grp_push(grp_with(-turn_aside(), -30 * (1 - hu), 1, 0, 0, hu)); } // (back from the full view: it comes in again)
  int hy = HDR_Y;
  vita2d_draw_rectangle(0, hy, W, TOP_FULL, with_alpha(BG, 250));
  char site[80];
  snprintf(site, sizeof site, "%s", wvgrid >= 0 ? vsource_name(wvgrid) : LV_SITES[cfg.site].name);
  int chip_slot = wvgrid >= 0 ? VS_SLOT(wvgrid) : SITE_SLOT(cfg.site);
  const char *chip_ic = wvgrid >= 0 ? vsource_icon(wvgrid) : LV_SITES[cfg.site].icon;
  const int ws = source_chip(10, hy + 9, 46, chip_slot, chip_ic, site, ACC, RGBA(20, 12, 16, 255));
  if (!sheet_open && hit(10, hy + 8, ws, 48)) sites_open(kind_up(), 0);
  // filter, sort and the light on the right
  char filt[40];
  int nr = 0;
  for (int k = 0; k < 4; k++) nr += (cfg.ratings >> k) & 1;
  if (nr == 4) snprintf(filt, sizeof filt, "Filter");
  else { snprintf(filt, sizeof filt, "Filter:"); for (int k = 0; k < 4; k++) if (cfg.ratings & (1 << k)) { char c[3] = {' ', RATING_NAMES[k][0], 0}; strcat(filt, c); } }
  int rx = W - 12, hb;
  rx -= online_button(rx) + 8;
  rx -= head_button(rx, "sort", LV_SORT_NAMES[cfg.wsort], SURF2, &hb) + 8;
  // (the order: each tap the next; the search only once the taps stop for half a second, so going
  //  through them quickly doesn't start one search after another that never finish)
  static unsigned sort_tap_at;
  if (!sheet_open && hb) {
    sfx(SFX_TOGGLE); head_pop("sort");
    do cfg.wsort = (cfg.wsort + 1) % LV_NSORTS; while (cfg.wsort == LV_SORT_HOT && !LV_SITES[cfg.site].hot);
    sort_tap_at = frame_no ? frame_no : 1;
  }
  if (sort_tap_at && frame_no - sort_tap_at > 30 && !page_behind) { sort_tap_at = 0; web_search(); }
  rx -= head_button(rx, "sliders", filt, nr == 4 ? SURF2 : with_alpha(ACC, 110), &hb) + 8;
  if (!sheet_open && (hb || (in.pressed & SCE_CTRL_SQUARE))) { sfx(SFX_OPEN); head_pop("sliders"); sheet = SH_FILTER; sheet_sel = 0; in.pressed &= ~SCE_CTRL_SQUARE; in.tap = 0; } // (the tap that opened it isn't also a tap outside it: that closed it at once)
  int kx = KINDS_X;
  { const Input keep = in; if (sheet_open) in_none(); kx += kind_buttons(kx, hy + 10, kind_up() == 3 ? 2 : kind_up()) + 8; if (sheet_open) in = keep; }
  // the search field: the room between, less a round ✕ while something's typed
  int qshow = cfg.wquery[0] && !wq_hidden;
  const float qcl = follow(key_of(24, 9, 9), qshow);
  int qx = kx, wq = rx - qx - (int)roundf(48 * qcl);
  {
    GROUP(0, 0, sink(key_of(1, qx, hy), !sheet_open && in.touching && !in.moved && in.down_x >= qx && in.down_x < qx + wq && in.down_y >= hy + 8 && in.down_y < hy + 56), qx + wq / 2.0f, hy + 32, 1);
    rrect(qx, hy + 12, wq, 40, 20, SURF2);
    icon("search", qx + 22, hy + 32, qshow ? TEXT : FAINT);
    text_fit(qx + 40, hy + 38, qshow ? TEXT : FAINT, 16, qshow ? cfg.wquery : "Search tags", wq - 50);
  }
  if (!sheet_open && hit(qx, hy + 8, wq, 48) && !ime_open) { sfx(SFX_OPEN); ime_start(3, "Search tags", cfg.wquery, 0); } // (typed at once; the tag list is under Filter)
  if (qcl > 0.01f) {
    int cx = rx - 42;
    GROUP(0, 0, cv_01(qcl) * sink(key_of(1, cx, hy + 1), in.touching && !in.moved && in.down_x >= cx && in.down_x < cx + 40 && in.down_y >= hy + 8 && in.down_y < hy + 56), cx + 20, hy + 32, qcl);
    rrect(cx, hy + 12, 40, 40, 20, SURF2);
    icon("xmark", cx + 20, hy + 32, DIM);
    if (qshow && !sheet_open && hit(cx, hy + 8, 40, 48)) { cfg.wquery[0] = 0; web_search(); }
  }

  if (!sheet_open) {
    // (no sideways flick to the next site: a swipe with the finger only scrolls; L / R change site)
    // the sites are tabs: L / R go through them
    if ((in.pressed & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) && wvgrid >= 0) { // (a video grid: the next source of its kind)
      int n = nvsources(), d = (in.pressed & SCE_CTRL_RTRIGGER) ? 1 : n - 1, k = wvgrid, kind = vsource_short(k);
      for (int t = 0; t < n; t++) { k = (k + d) % n; if (vsource_short(k) == kind && vsource_listed(k)) break; }
      in.pressed &= ~(SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER);
      if (k != wvgrid) { sfx(SFX_TAB); if (kind) vb_open(k); else vb_open_grid(k); say(vsource_name(k)); }
    }
    if (in.pressed & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) {
      sfx(SFX_TAB);
      { // (in the sites window's order: the boorus, then the image sites)
        int vis[LV_MAX_SITES], nv = sites_visible(vis), at = 0;
        for (int k = 0; k < nv; k++) if (vis[k] == cfg.site) at = k;
        wq_unhide();
        if (nv) cfg.site = vis[(at + ((in.pressed & SCE_CTRL_RTRIGGER) ? 1 : nv - 1)) % nv];
      }
      if (!LV_SITES[cfg.site].hot && cfg.wsort == LV_SORT_HOT) cfg.wsort = LV_SORT_LATEST;
      web_search();
      char m[80];
      snprintf(m, sizeof m, "%s", LV_SITES[cfg.site].name);
      say(m);
    }
    if ((in.pressed & SCE_CTRL_CROSS) && nposts) { sfx(SFX_SELECT); web_view(wsel, S_WEB); return; }
    if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_TAB); screen = S_SHOW; plan_sel = 0; }
    if (in.pressed & SCE_CTRL_START) sites_open(kind_up(), 0);
  }
  { // (the sources window open: a tap anywhere is the window's first (outside it closes it), never the bar's)
    int keep_tap = in.tap; if (sheet == SH_SITES) in.tap = 0;
    draw_bar();
    in.tap = keep_tap; }
  if (!sheet_open) draw_dlp_tab();
  if (pane_input) in = pane_saved;
  PT("web: top");
  draw_dlp();
  if (qm_open && qm_open_was) in = qm_saved; // (up since before this frame: the input's its own)
  if (qm_open || qm_s.x > 0) draw_qm(wscroll);
  if (page_behind) return; // (under a full view: nothing over it but that)
  if (own_open) { in = qm_saved; draw_own_window(); }
  if (sheet == SH_SITES) { if (debrid_shown()) draw_debrid(); else draw_sites_sheet(); }
  else if (sheet == SH_FILTER) draw_filter_sheet();
  else if (sheet == SH_SEARCH) draw_search_sheet();
  else if (sheet == SH_FIND) draw_find_sheet();
  if (wkey_ask && !ime_open) { wkey_ask = 0; ime_start(11, "API key", "", 0); }
  if (bs_live) { in = bs_in; ring_off = 0; draw_browser_setup(); }
}

// ---------- the full view's drawing ----------


// ---------- the save page: a few steps, each the whole screen, then an overview ----------
// Opened by Save (or □) in the Browser's full view: 1 how explicit (the level, 0-10), 2 the
// category, 3 stars and the site's tags, then the overview (a tap on a row goes back to its step)
// and Save. The picture stays on the left all along. ← → change, ✕ next, ○ back, △ save now.
static int sw_on, sw_step, sw_catsel, sw_tagsel;
typedef struct { short x, y, w, row; } SwChip;
static SwChip sw_lie[84]; static int sw_nlie, sw_free, sw_nmoved; // (free: scrolled by hand; nmoved: the chosen one has been gone to)
static float sw_sy, sw_sv;
static unsigned sw_open_at; // (when this save's steps were opened)
static Spring sw_sp; static unsigned sw_step_at; static int sw_dir;
#define SW_NSTEPS 5
// (the categories offered: the usual one first, Hentai and Softcore always, the vault's own, a name
//  just typed, then + New; none twice)
static const char *sw_list[80];
static int sw_nlist;
static void sw_cats_build(void) {
  sw_nlist = 0;
  const char *cand[4] = {save_category(), "Hentai", "Softcore", NULL};
  for (int k = 0; k < 3; k++) sw_list[sw_nlist++] = cand[k];
  for (int c = 0; loaded_vault && c < vault.ncats && sw_nlist < 77; c++) sw_list[sw_nlist++] = vault.cats[c];
  if (sw_cat[0]) sw_list[sw_nlist++] = sw_cat;
  // (none twice: the first of each kept)
  int m = 0;
  for (int k = 0; k < sw_nlist; k++) {
    int dup = 0;
    for (int j = 0; j < m; j++) if (!strcasecmp(sw_list[j], sw_list[k])) dup = 1;
    if (!dup) sw_list[m++] = sw_list[k];
  }
  sw_nlist = m;
  sw_list[sw_nlist++] = "+ New category";
}
static int sw_ncats(void) { sw_cats_build(); return sw_nlist; }
static const char *sw_cat_name(int k) { if (!sw_nlist) sw_cats_build(); return k >= 0 && k < sw_nlist ? sw_list[k] : ""; }
static int sw_paused; // (a video was playing: it goes on when the page closes)
static void sw_open(void) {
  if (wv >= nposts) return;
  if (is_saved(&posts[wv])) { sfx_nope(); say("Already in your vault"); return; }
  if (is_saving(&posts[wv])) { sfx_nope(); say("It's being saved already"); return; }
  if (!loaded_vault) { say("Open a vault first"); return; }
  sw_nsfw = 5; sw_stars = 1; // (unless chosen: level 5, one star)
  sw_cat[0] = 0; sw_catsel = 0; sw_cats_build();
  otag_load(); memset(otag_pick, 0, sizeof otag_pick); sw_tagsel = 0; sw_own[0] = 0;
  sw_step = 0; sw_on = 1; sw_open_at = sw_step_at = now_at(); sw_dir = 1; sw_sy = sw_sv = 0; sw_free = sw_nmoved = 0;
  sw_paused = wv_vid && !lv_video_paused(wv_vid);
  if (sw_paused) lv_video_pause(wv_vid, 1);
  sfx(SFX_OPEN);
}
static void sw_close(void) {
  sw_on = 0;
  if (sw_paused && wv_vid) lv_video_pause(wv_vid, 0);
  sw_paused = 0;
}
// (the tags picked in the save page: into the save, and to the front of your list for next time)
static void sw_take_tags(void) {
  size_t n = 0;
  sw_own[0] = 0;
  for (int k = 0; k < otag_n; k++) if (otag_pick[k]) n += snprintf(sw_own + n, sizeof sw_own - n < 1 ? 1 : sizeof sw_own - n, "%s%s", n ? " " : "", otag_list[k]);
  if (n >= sizeof sw_own) sw_own[sizeof sw_own - 1] = 0;
  if (!n) return;
  char keep[40][48]; int nk = 0;
  for (int k = 0; k < otag_n; k++) if (otag_pick[k]) snprintf(keep[nk++], 48, "%s", otag_list[k]);
  for (int k = 0; k < otag_n; k++) if (!otag_pick[k]) snprintf(keep[nk++], 48, "%s", otag_list[k]);
  memcpy(otag_list, keep, sizeof keep); memset(otag_pick, 0, sizeof otag_pick); otag_save();
}
static int wv_site_now(void) { return wv < nposts && posts[wv].site1 > 0 && posts[wv].site1 <= LV_NSITES ? posts[wv].site1 - 1 : cfg.site; }
static void sw_do_save(void) {
  sw_close();
  sw_take_tags();
  wv_save();
}
static int big_btn(int x, int y, int w, int h, const char *label, unsigned bg, unsigned fg) {
  GROUP(0, 0, sink(key_of(1, x, y), in.touching && !in.moved && in.down_x >= x && in.down_x < x + w && in.down_y >= y - 4 && in.down_y < y + h + 4), x + w / 2.0f, y + h / 2.0f, 1);
  rrect(x, y, w, h, h / 2, bg);
  text_center(x + w / 2, y + h / 2 + 7, fg, 19, label);
  return hit(x, y - 4, w, h + 8);
}
// (its page: the picture goes from its place in the full view to the left, the questions come in from the right; and
//  back the same way as it closes, over a full view that's live again)
static Place wv_at; // (where the picture was last at rest in the full view, and how its texture was shown)
static void sw_go(int k) { sw_dir = k > sw_step ? 1 : -1; sw_step = k; sw_step_at = now_at(); sw_sy = sw_sv = 0; sw_free = sw_nmoved = 0; }
// The categories, and your tags: chips in rows, as many as there are. Where each lies is worked out first, so the D-pad (and
// the left stick) goes along a row and up or down to the nearest one of the next, and what doesn't fit is scrolled to
#define SW_TOP 158 // (between these two)
#define SW_FOOT (H - 98)
static void sw_lay(int k, int w, int rowh, int gap, int x0, int xr) { // (the k-th, w wide; the first one: from the top)
  if (k >= COUNT(sw_lie)) return;
  SwChip *c = &sw_lie[k];
  if (w > xr - x0) w = xr - x0;
  if (!k) *c = (SwChip){(short)x0, 0, (short)w, 0};
  else {
    const SwChip *b = c - 1;
    const int x = b->x + b->w + gap, down = x + w > xr;
    *c = (SwChip){(short)(down ? x0 : x), (short)(b->y + (down ? rowh : 0)), (short)w, (short)(b->row + down)};
  }
  sw_nlie = k + 1;
}
static void sw_chips_move(int *sel, int rowh) { // (what's pressed: another one; and the page along with it, or by a finger)
  const int n = sw_nlie, high = SW_FOOT - SW_TOP;
  if (n < 1) return;
  if (*sel >= n) *sel = n - 1;
  if (*sel < 0) *sel = 0;
  const int was = *sel;
  if (in.pressed & SCE_CTRL_RIGHT) *sel = (*sel + 1) % n;
  else if (in.pressed & SCE_CTRL_LEFT) *sel = (*sel + n - 1) % n;
  else if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) {
    const SwChip *o = &sw_lie[*sel];
    const int to = o->row + (in.pressed & SCE_CTRL_DOWN ? 1 : -1);
    float near_ = 1e9f;
    for (int k = 0; k < n; k++) if (sw_lie[k].row == to) { const float d = fabsf(sw_lie[k].x + sw_lie[k].w / 2.0f - o->x - o->w / 2.0f); if (d < near_) { near_ = d; *sel = k; } }
  }
  if (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_UP | SCE_CTRL_DOWN)) { sw_free = 0; if (*sel != was) sfx(SFX_TICK); else sfx_bump(); }
  const float hi = fmaxf(0, sw_lie[n - 1].y + rowh - high);
  if (in.touching && in.down_x > 360 && in.down_y > SW_TOP && in.down_y < SW_FOOT && in.moved) { scroll_drag(&sw_sy, -in.drag_dy, hi); sw_sv = 0; sw_free = 1; }
  else if (in.flicked && sw_free) sw_sv = -in.fvy * 1.6f;
  if (sw_free) { if (!in.touching) scroll_run(&sw_sy, &sw_sv, hi); return; }
  const float y = sw_lie[*sel].y;
  float go = sw_sy;
  if (y - rowh * 0.6f < go) go = y - rowh * 0.6f;
  if (y + rowh * 1.6f > go + high) go = y + rowh * 1.6f - high;
  static Spring s;
  s.x = sw_sy;
  if (!sw_nmoved) { s.v = 0; s.x = sw_sy = fmaxf(0, fminf(go, hi)); sw_nmoved = 1; }
  sw_sy = spring(&s, fmaxf(0, fminf(go, hi)), 0.2f, 1, 0.1f);
}
static int sw_chip_seen(int k, int h) { const float y = SW_TOP + sw_lie[k].y - sw_sy; return y < SW_FOOT && y + h > SW_TOP - 6; }
static int sw_chip_hit(int k, int h) { return in.tap_y > SW_TOP - 6 && in.tap_y < SW_FOOT && hit(sw_lie[k].x, (int)(SW_TOP + sw_lie[k].y - sw_sy), sw_lie[k].w, h); }
static int sw_chip_held(int k, int h) { const SwChip *c = &sw_lie[k]; const float y = SW_TOP + c->y - sw_sy; return in.touching && !in.moved && in.down_x >= c->x && in.down_x < c->x + c->w && in.down_y >= y && in.down_y < y + h && in.down_y < SW_FOOT; }
static void sw_chips_edges(int rowh) { // (there's more, over or under what shows: it runs out into the page)
  const float hi = sw_nlie ? sw_lie[sw_nlie - 1].y + rowh - (SW_FOOT - SW_TOP) : 0;
  if (sw_sy > 1) grad(361, SW_TOP - 8, W - 361, 26, BG, (int)(255 * fminf(1, sw_sy / 30)), 0, 0);
  if (sw_sy < hi - 1) grad(361, SW_FOOT - 26, W - 361, 26, BG, 0, (int)(255 * fminf(1, (hi - sw_sy) / 30)), 0);
}
// The k-th thing of a step: they come in one after another, from the side the step lies on
static float sw_in(int k) { return cv_out3(run(sw_step_at + (unsigned)k * 2, 16)); }
#define SW_ITEM(k) const float in_e = sw_in(k); GROUP(sw_dir * 46 * (1 - in_e), 0, 1, 0, 0, in_e)
static void draw_save_wizard(void) {
  const LvPost *p = &posts[wv];
  const float up = spring(&sw_sp, sw_on, sw_on ? 0.24f : 0.3f, 1, 0.002f);
  if (!sw_on) { if (up <= 0) sw_sp = (Spring){0, 0}; in_none(); }
  else if (up < 0.5f) in_none(); // (still coming: the press that opened it isn't its own)
  // the picture, on the left (a video: the frame it stands at)
  vita2d_texture *t = wv_vid ? lv_video_frame(wv_vid) : NULL;
  const int film = t != NULL;
  if (!t && wv_gif) t = gif_play_frame(wv_gif);
  if (!t) t = wv_tex_post == wv && wv_tex ? wv_tex : small_of(wv);
  const int PW = 360;
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, 255));
  if (t) {
    float tw = film ? lv_video_width(wv_vid) : vita2d_texture_get_width(t), th = film ? lv_video_height(wv_vid) : vita2d_texture_get_height(t);
    const float sc = fminf((PW - 24) / tw, (H - 24) / th);
    float dw = tw * sc, dh = th * sc;
    if (up == 1 && !film) {
      t = wv_exact(t, dw, dh);
      tw = vita2d_texture_get_width(t); th = vita2d_texture_get_height(t);
      if (own_size(tw, th, dw, dh)) { dw = tw; dh = th; }
    }
    Place at = {PW / 2 - dw / 2, H / 2 - dh / 2, dw, dh, 0, 1};
    if (up == 1) { at.x = roundf(at.x); at.y = roundf(at.y); }
    else if (wv_at.w > 0) at = place_mix(&wv_at, &at, up);
    draw_place(t, tw, th, &at, 0, RGBA(255, 255, 255, 255));
  } else if (wv_err[0]) blank_card(12, H / 2 - 120, PW - 24, 240, 14, "No preview");
  else spinner(PW / 2, H / 2, 20);
  GROUP((1 - up) * (W - PW), 0, 1, 0, 0, 1);
  vita2d_draw_rectangle(PW, 0, W - PW, H, BG);
  // the step's place: a stripe each, filled as far as it's come, and its name
  int x0 = PW + 36, xr = W - 30;
  {
    const float at = follow_from(key_of(26, 1, 1), sw_step, sw_step, 0.3f);
    for (int k = 0; k < SW_NSTEPS; k++) {
      const float f = cv_01(at - k + 1);
      rrect_round(x0 + k * 56, 26, 46, 8, 4, SURF2);
      if (f > 0.02f) { SOFT(f < 1); rrect_round(x0 + k * 56, 26, fmaxf(8, 46 * f), 8, 4, with_alpha(ACC, 120 + (int)(135 * cv_01(1 - fabsf(at - k))))); }
      if (hit(x0 + k * 56, 10, 46, 40) && k < sw_step) { sw_go(k); sfx(SFX_TICK); }
    }
  }
  char st[64];
  snprintf(st, sizeof st, "Step %d of %d", sw_step + 1, SW_NSTEPS);
  roll_text(key_of(26, 2, 2), x0, 64, FAINT, 14, st, 0);
  // save now, top right (steps before the overview)
  if (sw_step < SW_NSTEPS - 1) {
    int bw = text_w(16, "Save now") + 40;
    {
      GROUP(0, 0, sink(key_of(1, xr - bw, 14), in.touching && !in.moved && in.down_x >= xr - bw && in.down_x < xr && in.down_y >= 10 && in.down_y < 58), xr - bw / 2.0f, 34, 1);
      rrect(xr - bw, 14, bw, 40, 20, SURF2);
      text(xr - bw + 20, 40, TEXT, 16, "Save now");
    }
    if (hit(xr - bw, 10, bw, 48) || (in.pressed & SCE_CTRL_TRIANGLE)) { sw_do_save(); in.pressed = 0; in.tap = 0; return; }
  }
  int y = 110;
  static const char *TITLES[SW_NSTEPS] = {"How explicit is it?", "Which category?", "How good is it?", "Your tags for it", "Ready to save"};
  { SW_ITEM(0); title(x0, y, TEXT, 30, TITLES[sw_step]); }
  switch (sw_step) {
    case 0: { // the level
      { SW_ITEM(1); text(x0, y + 30, DIM, 15, "0 is safe for anyone, 10 is as explicit as it gets"); }
      const int bw = 72, bh = 64;
      for (int k = 0; k <= 10; k++) {
        SW_ITEM(2 + k % 6 + k / 6);
        rrect(x0 + (k % 6) * (bw + 12), y + 60 + (k / 6) * (bh + 14), bw, bh, 18, SURF2);
      }
      { // (the chosen one's colour goes over to the next one)
        const float tx = x0 + (sw_nsfw % 6) * (bw + 12), ty = y + 60 + (sw_nsfw / 6) * (bh + 14);
        const float gx = follow_from(key_of(26, 3, 1), tx, tx, 0.4f), gy = follow_from(key_of(26, 3, 2), ty, ty, 0.4f);
        SW_ITEM(2 + sw_nsfw % 6 + sw_nsfw / 6);
        SOFT(gx != tx || gy != ty);
        rrect(gx, gy, bw, bh, 18, ACC);
      }
      for (int k = 0; k <= 10; k++) {
        int bx = x0 + (k % 6) * (bw + 12), by = y + 60 + (k / 6) * (bh + 14);
        const float on = on_off(key_of(26, 4, k), k == sw_nsfw);
        SW_ITEM(2 + k % 6 + k / 6);
        char n[4];
        snprintf(n, sizeof n, "%d", k);
        text_center(bx + bw / 2, by + bh / 2 + 10, mix_col(TEXT, RGBA(20, 12, 16, 255), cv_01(on)), 28, n);
        if (hit(bx, by, bw, bh)) { sw_nsfw = k; sfx(SFX_TICK); }
      }
      static const char *words[] = {"Safe", "Safe", "Mild", "Mild", "Suggestive", "Suggestive", "Lewd", "Lewd", "Explicit", "Explicit", "Extreme"};
      char m[80];
      snprintf(m, sizeof m, "%s  ·  the site rates it %s", words[sw_nsfw < 0 ? 0 : sw_nsfw > 10 ? 10 : sw_nsfw],
               RATING_NAMES[p->rating == LV_R_EXPLICIT ? 3 : p->rating == LV_R_QUESTIONABLE ? 2 : p->rating == LV_R_SENSITIVE ? 1 : 0]);
      { SW_ITEM(9); text(x0, y + 230, DIM, 16, m); }
      if (in.pressed & SCE_CTRL_RIGHT) { if (sw_nsfw < 10) { sw_nsfw++; sfx(SFX_TICK); } else sfx_bump(); }
      if (in.pressed & SCE_CTRL_LEFT) { if (sw_nsfw > 0) { sw_nsfw--; sfx(SFX_TICK); } else sfx_bump(); }
      if (in.pressed & SCE_CTRL_DOWN) { sw_nsfw = sw_nsfw + 6 > 10 ? 10 : sw_nsfw + 6; sfx(SFX_TICK); }
      if (in.pressed & SCE_CTRL_UP) { sw_nsfw = sw_nsfw - 6 < 0 ? 0 : sw_nsfw - 6; sfx(SFX_TICK); }
      break;
    }
    case 1: { // the category
      { SW_ITEM(1); text(x0, y + 30, DIM, 15, "Where it shows in the Library"); }
      const int n = sw_ncats();
      char lb[80];
#define SW_CAT(k) snprintf(lb, sizeof lb, "%s%s", sw_cat_name(k), (k) == 0 ? "  (usual)" : "")
      for (int k = 0; k < n; k++) { SW_CAT(k); sw_lay(k, text_w(17, lb) + 44, 58, 10, x0, xr); }
      sw_chips_move(&sw_catsel, 58);
      {
        CLIP(361, SW_TOP - 8, W, SW_FOOT);
        for (int k = 0; k < n; k++) {
          if (!sw_chip_seen(k, 48)) continue;
          SW_CAT(k);
          const float on = cv_01(on_off(key_of(26, 5, k), k == sw_catsel)), cx = sw_lie[k].x, cy = SW_TOP + sw_lie[k].y - sw_sy, w = sw_lie[k].w;
          {
            SW_ITEM(2 + (k < 14 ? k : 14));
            GROUP(0, 0, sink(key_of(26, 6, k), sw_chip_held(k, 48)), cx + w / 2, cy + 24, 1);
            rrect(cx, cy, w, 48, 24, mix_col4(k == n - 1 ? with_alpha(SURF2, 160) : SURF2, ACC, on));
            text_fit(cx + 22, cy + 31, mix_col(TEXT, RGBA(20, 12, 16, 255), cv_part(on, 0.4f, 0.6f)), 17, lb, (int)w - 34);
          }
          if (sw_chip_hit(k, 48)) { sw_catsel = k; sfx(SFX_TICK); if (k == n - 1 && !ime_open) ime_start(16, "The new category's name", "", 0); }
        }
        sw_chips_edges(58);
      }
#undef SW_CAT
      if (sw_catsel == n - 1 && (in.pressed & SCE_CTRL_CROSS) && !ime_open) { ime_start(16, "The new category's name", "", 0); in.pressed &= ~SCE_CTRL_CROSS; }
      if (sw_catsel > 0 && sw_catsel < n - 1) { char c[64]; snprintf(c, sizeof c, "%s", sw_cat_name(sw_catsel)); snprintf(sw_cat, sizeof sw_cat, "%s", c); }
      else if (sw_catsel == 0) sw_cat[0] = 0;
      break;
    }
    case 2: { // stars, and the site's tags
      // (three, the most: the stars breathe through the accent's colours, each in turn, and hop once)
      static int was5; static unsigned five_at;
      if (sw_stars == 3 && !was5) five_at = now_at();
      was5 = sw_stars == 3;
      const float all = follow_from(key_of(26, 7, 1), sw_stars == 3, sw_stars == 3, 0.2f);
      for (int k = 1; k <= 3; k++) {
        int bx = x0 + (k - 1) * 84, by = y + 44;
        SW_ITEM(k);
        const float lit = on_off(key_of(26, 8, k), k <= sw_stars);
        unsigned c = mix_col(FAINT, ACC, cv_01(lit)), bg = mix_col4(SURF2, with_alpha(ACC, 50), cv_01(lit));
        float lift = 0;
        if (all > 0.01f) {
          const float a = cv_01(all), s = wave(0.09f, -k * 0.55f), w = 0.5f + 0.5f * s;
          c = mix_col(c, mix_col(mix_col(ACC, RGBA(255, 214, 110, 255), w), RGBA(255, 255, 255, 255), 0.25f * w), a);
          bg = mix_col4(bg, with_alpha(mix_col(ACC, RGBA(255, 200, 90, 255), w), 60 + (int)(40 * w)), a);
          lift = s * 3 * a;
          const float u = run(five_at + (unsigned)(k - 1) * 4, 18); // (the moment it's the most: a hop in turn and a ring out)
          if (sw_stars == 3 && u > 0 && u < 1) { lift -= sinf(u * 3.14159f) * 14; SOFT(1); rrect_round(bx - u * 10, by - u * 10, 72 + u * 20, 72 + u * 20, 20 + u * 10, with_alpha(ACC, (int)(120 * (1 - u)))); }
        }
        GROUP(0, lift, (1 + 0.12f * cv_bump(cv_01(lit))) * sink(key_of(26, 9, k), in.touching && !in.moved && in.down_x >= bx && in.down_x < bx + 72 && in.down_y >= by && in.down_y < by + 72), bx + 36, by + 36, 1);
        rrect_round(bx, by, 72, 72, 20, bg);
        text_center(bx + 36, by + 50, c, 36, "\u2605");
        if (hit(bx, by, 72, 72)) { sw_stars = k; sfx(SFX_TICK); }
      }
      if (all > 0.01f) { GROUP(0, 10 * (1 - all), 1, 0, 0, cv_01(all)); text(x0, y + 140, mix_col(ACC, RGBA(255, 214, 110, 255), 0.5f + 0.5f * wave(0.09f, 0)), 16, "A favourite"); }
      if (in.pressed & SCE_CTRL_RIGHT) { if (sw_stars < 3) { sw_stars++; sfx(SFX_TICK); } else sfx_bump(); }
      if (in.pressed & SCE_CTRL_LEFT) { if (sw_stars > 1) { sw_stars--; sfx(SFX_TICK); } else sfx_bump(); }
      // the site's tags: kept or not (a rounded switch, its knob gliding across)
      int ty = y + 160;
      int ntags = 0;
      for (const char *c = p->tags; *c; c++) if (*c != ' ' && (c == p->tags || c[-1] == ' ')) ntags++;
      SW_ITEM(5);
      rrect_round(x0, ty, xr - x0, 56, 28, SURF2);
      text(x0 + 24, ty + 35, TEXT, 18, "Keep the site's tags");
      char tn[32];
      snprintf(tn, sizeof tn, "%d tags", ntags);
      text(x0 + 224, ty + 35, FAINT, 14, tn);
      pill_switch(1, xr - 80, ty + 12, 60, 32, !sw_notags);
      if (hit(x0, ty, xr - x0, 56) || (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN))) { sw_notags = !sw_notags; sfx_toggle(!sw_notags); }
      const float kept = cv_01(on_off(key_of(26, 10, 1), !sw_notags));
      if (kept > 0.01f) {
        char tl[260];
        snprintf(tl, sizeof tl, "%.250s", p->tags);
        for (char *c = tl; *c; c++) if (*c == '_') *c = ' ';
        GROUP(0, -10 * (1 - kept), 1, 0, 0, kept);
        text_fit(x0 + 4, ty + 84, FAINT, 13, tl, xr - x0 - 8);
      }
      break;
    }
    case 3: { // your own tags: the ones given before as chips, + New to type one
      { SW_ITEM(1); text(x0, y + 30, DIM, 15, otag_n ? "Pick any: they come before the site's" : "None yet: + New to give it your first"); }
      // (the focus ring only once the D-pad is used here: before that it sat on + New as if it were
      //  picked, which it isn't)
      static int pad_used; static unsigned pad_open;
      if (pad_open != sw_open_at) { pad_open = sw_open_at; pad_used = 0; }
      if (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_UP | SCE_CTRL_SQUARE)) pad_used = 1;
      char lab[56];
#define SW_TAG(place) do { if (!(place)) snprintf(lab, sizeof lab, "+ New"); else { snprintf(lab, sizeof lab, "%s", otag_list[(place) - 1]); for (char *c = lab; *c; c++) if (*c == '_') *c = ' '; } } while (0)
      for (int k = 0; k <= otag_n; k++) { SW_TAG(k); sw_lay(k, text_w(16, lab) + (k ? 52 : 34), 50, 8, x0, xr); }
      sw_chips_move(&sw_tagsel, 50);
      {
        CLIP(361, SW_TOP - 8, W, SW_FOOT);
        for (int place = 0; place <= otag_n; place++) {
          if (!sw_chip_seen(place, 40)) continue;
          SW_TAG(place);
          const float picked = cv_01(on_off(key_of(26, 11, place), place && otag_pick[place - 1])), cx = sw_lie[place].x, cy = SW_TOP + sw_lie[place].y - sw_sy, cw = sw_lie[place].w;
          {
            SW_ITEM(2 + (place < 14 ? place : 14));
            if (place == sw_tagsel && pad_used) focus_ring_round(cx, cy, cw, 40, 20);
            GROUP(0, 0, (1 + 0.1f * cv_bump(picked)) * sink(key_of(26, 12, place), sw_chip_held(place, 40)), cx + cw / 2, cy + 20, 1);
            rrect_round(cx, cy, cw, 40, 20, mix_col4(!place ? with_alpha(ACC, 50) : SURF2, ACC, picked));
            const int is = place && otag_pick[place - 1];
            const float n = flipped(key_of(26, 13, place), is), turn_ = is ? popped(n, 24) : 1 - cv_out3(n / 12);
            const unsigned ink = mix_col(TEXT, RGBA(20, 12, 16, 255), cv_part(picked, 0.4f, 0.6f)); // (at once, in the middle: it'd be as its ground is, else)
            if (is && n == 0) burst(cx + 21, cy + 20, 10, ACC, 0);
            if (place) plus_tick(cx + 21, cy + 20, 7.5f, turn_, with_alpha(ink, 150 + (int)(105 * picked)));
            text_fit(cx + (place ? 35 : 17), cy + 26, ink, 16, lab, (int)cw - (place ? 42 : 24));
          }
          if (sw_chip_hit(place, 40)) { sw_tagsel = place; if (!place) { if (!ime_open) ime_start(22, "A tag of your own", "", 0); } else { otag_pick[place - 1] ^= 1; sfx_toggle(otag_pick[place - 1]); } }
        }
        sw_chips_edges(50);
      }
#undef SW_TAG
      if (in.pressed & SCE_CTRL_SQUARE) { // (□ picks or drops the chosen one; ✕ goes on)
        if (sw_tagsel == 0) { if (!ime_open) ime_start(22, "A tag of your own", "", 0); }
        else { otag_pick[sw_tagsel - 1] ^= 1; sfx_toggle(otag_pick[sw_tagsel - 1]); }
      }
      break;
    }
    default: { // the overview
      const char *labels[4] = {"Level", "Category", "Stars", "Your tags"};
      char vals[4][160];
      snprintf(vals[0], sizeof vals[0], "%d of 10", sw_nsfw);
      snprintf(vals[1], sizeof vals[1], "%s", sw_cat[0] ? sw_cat : save_category());
      snprintf(vals[2], sizeof vals[2], "%d \u2605  \u00b7  %s", sw_stars, sw_notags ? "no site tags" : "the site's tags");
      { size_t n = 0; vals[3][0] = 0; for (int k = 0; k < otag_n && n < sizeof vals[3] - 50; k++) if (otag_pick[k]) n += snprintf(vals[3] + n, sizeof vals[3] - n, "%s%s", n ? ", " : "", otag_list[k]); if (!n) snprintf(vals[3], sizeof vals[3], "None"); }
      for (int k = 0; k < 4; k++) {
        int ry = y + 36 + k * 60;
        SW_ITEM(1 + k * 2);
        GROUP(0, 0, sink(key_of(26, 13, k), in.touching && !in.moved && in.down_x >= x0 && in.down_y >= ry && in.down_y < ry + 52), (x0 + xr) / 2.0f, ry + 26, 1);
        rrect_round(x0, ry, xr - x0, 52, 26, SURF2);
        text(x0 + 22, ry + 33, DIM, 16, labels[k]);
        text_fit(x0 + 190, ry + 33, TEXT, 18, vals[k], xr - x0 - 260);
        icon("chev_r", xr - 26, ry + 26, FAINT);
        if (hit(x0, ry, xr - x0, 52)) { sw_go(k); sfx(SFX_TICK); }
      }
      char sz[80];
      snprintf(sz, sizeof sz, "%s  \u00b7  %s", lv_post_is_video(p) ? "Video, as it is" : cfg.wfull ? "Full size" : "Vita size (Filter \u2192 Saves)", LV_SITES[wv_site_now()].name);
      SW_ITEM(9);
      text(x0, y + 290, FAINT, 14, sz);
      break;
    }
  }
  // the foot: back and next (or save)
  int fy = H - 76;
  int bk = big_btn(x0, fy, 150, 56, sw_step ? "Back" : "Cancel", SURF2, TEXT);
  int last = SW_NSTEPS - 1;
  int nx = big_btn(xr - 200, fy, 200, 56, sw_step == last ? "Save" : "Next", ACC, RGBA(20, 12, 16, 255));
  text(x0, fy - 14, FAINT, 13, sw_step == last ? "\u2715 save   \u25cb back" : sw_step == 3 ? "\u2723 choose   \u25a1 pick   \u2715 next   \u25cb back   \u25b3 save now" : sw_step < 2 ? "\u2723 change   \u2715 next   \u25cb back   \u25b3 save now" : "\u2194 change   \u2715 next   \u25cb back   \u25b3 save now");
  if (bk || (in.pressed & SCE_CTRL_CIRCLE)) { sfx(SFX_BACK); if (sw_step) sw_go(sw_step - 1); else sw_close(); }
  else if (nx || (in.pressed & SCE_CTRL_CROSS)) {
    if (sw_step == last) { sfx(SFX_SELECT); sw_do_save(); }
    else { sfx(SFX_TICK); sw_go(sw_step + 1); }
  }
  in.pressed = 0; in.tap = 0;
}
// The full view's buttons at the top right: a long video (an episode) gets ♥ Favorite (its link
// kept) and ↓ Offline (downloaded into the vault); anything else, Save.
static int wv_site(void) { return wv < nposts && posts[wv].site1 > 0 && posts[wv].site1 <= LV_NSITES ? posts[wv].site1 - 1 : cfg.site; }
static int wv_is_long(void) { return wv < nposts && lv_is_long(&LV_SITES[wv_site()], &posts[wv]); }
// (it goes round and round: a clip, by its own length once that's known, by the site's word till then)
static int wv_short(void) {
  const double s = wv_vid && lv_video_duration(wv_vid) > 0 ? lv_video_duration(wv_vid) / 1000.0 : wv < nposts ? posts[wv].duration : 0;
  return s > 0 ? !is_episode_len(s) : !wv_is_long();
}
static int wv_round(void) { return vc_loops(wv_short()); } // (or as the button under its bar says)
static void wv_labels(const char **l1, const char **l2) {
  const LvPost *p = &posts[wv];
  int saved = is_saved(p);
  if (!wv_is_long()) { *l1 = NULL; *l2 = saved ? "\u2713 Saved" : is_saving(p) ? "Saving\u2026" : "\u2193 Save"; return; }
  *l1 = fav_find(0, p->page) >= 0 ? "\u2665 Favorite" : "\u2661 Favorite";
  *l2 = saved ? "\u2713 Offline" : is_saving(p) ? "Saving\u2026" : "\u2193 Offline";
}
static int wv_por; static float wv_mx, wv_my, wv_aw = W, wv_ah = H; // (how the full view shows this one: viewopt.c)
static void wv_btns(int *x1, int *w1, int *x2, int *w2);
// (the Viewing button's right edge: left of the Save / Favourite buttons)
static int wv_view_rx(void) { int x1, w1, x2, w2; wv_btns(&x1, &w1, &x2, &w2); return (w1 ? x1 : x2) - 8; }
static void wv_btns(int *x1, int *w1, int *x2, int *w2) {
  const char *l1, *l2;
  wv_labels(&l1, &l2);
  // (a picture saves from its big round button, a video from the player's own button at the bottom
  //  left: no second Save or Offline up here; an episode keeps ♥ Favorite, with △ on it)
  (void)l2;
  *w2 = 0;
  *x2 = W - 76;
  *w1 = l1 ? text_w(16, l1) + 44 : 0;
  *x1 = *x2 - 8 - *w1;
}
// ---------- an offline copy made the Vita's size by a conversion service ----------
// (the Vita can't re-encode video: the original's address goes to one of your services, which makes an
//  H.264 MP4 of at most 960 pixels each way (960 x 540, a tall one 540 x 960); the Vita downloads that into the vault. Each service with a key is tried in turn.)
typedef struct { char src[1500], page[600], preview[600], name[200], cat[192], *tags; int w, h, nsfw; unsigned which; } ConvJob; // (tags: behind it, in its block)
typedef struct { LvNew nw; LvAdded added; char *words; int reads; } ConvDone; // (words: what nw's point to)
static volatile int conv_on;
static char conv_msg[200];
static volatile unsigned conv_msg_seq;
static ConvDone conv_done;
static volatile int conv_done_ready;
static void conv_say(const char *m) { snprintf(conv_msg, sizeof conv_msg, "%s", m); conv_msg_seq++; }
static void *conv_main(void *arg) {
  ConvJob *j = arg;
  pin_to_core(1);
  LvHttp *h = lv_http_new();
  char result[4096] = "";
  for (int s = 0; s < CV_N && h && !result[0]; s++) {
    if (!conv_keys[s][0]) continue;
    char url[300], hdr[3][300], id[200], m[200];
    static char body[16384]; // (a long signed address fits)
    lv_conv_start(s, conv_keys[s], j->src, url, sizeof url, body, sizeof body, hdr);
    const char *hs[3] = {hdr[0], hdr[1], NULL};
    LvReq rq = {.method = "POST", .headers = hs, .body = body, .body_len = strlen(body)};
    uint8_t *b = NULL;
    size_t n = 0;
    const char *err = NULL;
    snprintf(m, sizeof m, "Making it the Vita's size on %s\u2026", lv_conv_name(s));
    conv_say(m);
    int st = lv_http_req(h, url, &rq, &b, &n, 1u << 20, NULL, &err);
    // (no answer, busy or too many: asked again twice, a few seconds apart, before the next service)
    for (int tries = 0; tries < 2 && (st < 0 || st == 429 || (st >= 500 && st <= 599)) && worker_run; tries++) {
      free(b); b = NULL; n = 0;
      sceKernelDelayThread((tries + 1) * 3 * 1000 * 1000);
      st = lv_http_req(h, url, &rq, &b, &n, 1u << 20, NULL, &err);
    }
    int ok = (st == 200 || st == 201) && b && lv_conv_parse_start(s, (char *)b, n, id, sizeof id) == 0;
    free(b);
    if (!ok) { snprintf(m, sizeof m, "%s didn't take it (%d): trying the next", lv_conv_name(s), st); conv_say(m); continue; }
    // (asked every five seconds, for forty minutes at most)
    const char *hg[2] = {hdr[0], NULL};
    LvReq get = {.headers = hg};
    char purl[300];
    lv_conv_poll_url(s, id, purl, sizeof purl);
    int r = 0;
    for (int t = 0; t < 480 && r == 0 && worker_run; t++) {
      sceKernelDelayThread(5 * 1000 * 1000);
      b = NULL; n = 0;
      st = lv_http_req(h, purl, &get, &b, &n, 4u << 20, NULL, &err);
      if (st == 200 && b) r = lv_conv_parse_poll(s, (char *)b, n, result, sizeof result);
      else if (st == 401 || st == 403 || st == 404) r = -1;
      free(b);
    }
    if (r != 1) { result[0] = 0; snprintf(m, sizeof m, "%s couldn't make it: trying the next", lv_conv_name(s)); conv_say(m); }
  }
  lv_http_free(h);
  if (!result[0]) { conv_say("No conversion service could make it smaller (Settings \u203a Video conversion)"); free(j); conv_on = 0; return NULL; }
  // the copy: down onto the card (a new connection: the result's address needs no key)
  conv_say("Downloading the copy for the Vita\u2026");
  LvHttp *d = lv_http_new();
  lv_http_set_later(d, 1);
  size_t n = 0;
  const char *err = NULL;
  char path[] = DATA "/conv960.mp4";
  long long room = free_room("ux0:");
  size_t cap = room > 0 && room - 96ll * 1024 * 1024 > 0 ? (size_t)(room - 96ll * 1024 * 1024 < 1536ll * 1024 * 1024 ? room - 96ll * 1024 * 1024 : 1536ll * 1024 * 1024) : 400u * 1024 * 1024;
  int st = d ? lv_http_get_file(d, result, path, &n, cap, NULL, NULL, &err) : -1;
  // its thumbnail: the post's preview, at a card's size
  uint8_t *thumb = NULL, *pb = NULL;
  size_t tn = 0, pn = 0;
  int tw = 0, th = 0;
  if (st == 200 && (pv_cache_get(j->preview, &pb, &pn) || lv_http_get(d, j->preview, &pb, &pn, 4u << 20, NULL, NULL, NULL) == 200)) thumb = saved_thumb(pb, pn, &tn, &tw, &th);
  free(pb);
  lv_http_free(d);
  if (st != 200) { conv_say(err && err[0] ? err : "The copy for the Vita didn't download"); free(thumb); free(j); conv_on = 0; return NULL; }
  // its size: its own, else the original's, fitted in 960 x 960 (even numbers, as the service makes them)
  LvMedia m;
  lv_media_facts_file(path, &m);
  double sc = j->w > 0 && j->h > 0 ? fmin(1.0, fmin(960.0 / j->w, 960.0 / j->h)) : 1.0;
  ConvDone c;
  memset(&c, 0, sizeof c);
  char when[40];
  now_iso(when, sizeof when);
  LvNew nw = {.name = j->name, .category = j->cat, .kind = "video", .tags = j->tags, .source = j->page, .added = when, .nsfw = j->nsfw,
              .quality = 3, .width = m.w > 0 ? m.w : ((int)(j->w * sc)) & ~1, .height = m.w > 0 ? m.h : ((int)(j->h * sc)) & ~1, .from = path, .spare = 1};
  const char *why = NULL;
  int ok = vault_bring_in(&nw, j->which, NULL, n, "mp4", thumb, tn, tw, th, &c.added, &c.reads, &why) == 0;
  free(thumb);
  remove(path);
  if (!ok) { conv_say(why ? why : "It couldn't be saved"); free(j); conv_on = 0; return NULL; }
  c.nw = nw;
  if ((c.words = lv_new_keep(&c.nw))) { conv_done = c; flag_set(conv_done_ready, 1); }
  else conv_say("Saved at the Vita's size: it shows when the vault is opened again");
  free(j);
  conv_on = 0;
  return NULL;
}
// (the drawing thread: its messages as they come, and the saved copy into the loaded vault)
static void conv_take(void) {
  static unsigned seen;
  if (seen != conv_msg_seq) { seen = conv_msg_seq; say(conv_msg); }
  if (!conv_done_ready || !flag_get(conv_done_ready)) return;
  ConvDone *c = &conv_done;
  if (c->reads == index_reads && loaded_vault) {
    int before = vault.n;
    if (pthread_mutex_trylock(&vmx) != 0) return; // (the vault busy with a file being written: next frame)
    int ok = vault_join(&c->nw, &c->added) == 0;
    pthread_mutex_unlock(&vmx);
    if (ok) library_grew(before);
    saved_add(c->nw.source);
    sfx(SFX_SAVED);
    say("Saved at the Vita's size: available offline");
  }
  free(c->words); c->words = NULL;
  conv_done_ready = 0;
}
static void conv_start(const LvPost *p, int site) {
  if (conv_on) { say("Another video is being made smaller: one at a time"); return; }
  const char *tags = p->tags ? p->tags : "";
  const size_t tags_n = strlen(tags) + 1;
  ConvJob *j = calloc(1, sizeof *j + tags_n);
  if (!j) { say("Not enough memory for that right now"); return; }
  j->tags = memcpy(j + 1, tags, tags_n);
  snprintf(j->src, sizeof j->src, "%s", p->file);
  snprintf(j->page, sizeof j->page, "%s", p->page);
  snprintf(j->preview, sizeof j->preview, "%s", p->preview);
  snprintf(j->name, sizeof j->name, "%s %lld (Vita).mp4", LV_SITES[site].name, p->id);
  snprintf(j->cat, sizeof j->cat, "%s", save_category());
  int ri = p->rating == LV_R_EXPLICIT ? 3 : p->rating == LV_R_QUESTIONABLE ? 2 : p->rating == LV_R_SENSITIVE ? 1 : 0;
  j->nsfw = RATING_NSFW[ri];
  j->w = p->width; j->h = p->height; j->which = vault_no;
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 512 * 1024); // (it decodes the thumbnail)
  conv_on = 1;
  if (pthread_create(&t, &at, conv_main, j) != 0) { conv_on = 0; free(j); say("It couldn't start"); return; }
  pthread_detach(t);
  sfx(SFX_OPEN);
}

static void wv_offline(void) {
  if (wv >= nposts) return;
  if (is_saved(&posts[wv])) { say("It's in your vault already"); return; }
  if (is_saving(&posts[wv])) { say("It's on its way into the vault"); return; }
  // (the episode sites give a file of 480p to 720p; a booru keeps only the original, and says its size: up to 720p
  //  that's taken as it is, the Vita plays it and it's as sharp as the screen. Bigger ones stay favourites)
  {
    const LvPost *p = &posts[wv];
    int w = p->width, h = p->height, small_side = w < h ? w : h;
    if (lv_site_is_booru(&LV_SITES[wv_site()]) && small_side > 720) {
      // (made the Vita's size by one of your conversion services; with none, it stays a favourite)
      if (conv_any_key()) { conv_start(p, wv_site()); return; }
      sfx_nope();
      char m[200];
      snprintf(m, sizeof m, "Only at %dx%d here: keep it as a favourite (or turn on Settings \u203a Video conversion)", w, h);
      say(m);
      return;
    }
  }
  sw_open(); // (it needn't be here yet: the save goes on with its download)
}
// A seek in the video: to where nothing of it is here yet too, if it can be fetched from there
static void wv_seek(int64_t ms) {
  if (!wv_vid) return;
  if (ms < 0) ms = 0;
  const int64_t to = vc_can(wv_vid, ms);
  if (to < ms - 500) { vc_more = 1; say("The download broke off: only as far as it came"); }
  lv_video_seek(wv_vid, to);
  vc_in_turn(wv_vid, to);
}
// The card of the one shown, in sight (the grid goes there, if it isn't)
static void web_bring(int k) {
  if (k < 0 || k >= nposts) return;
  wsel = k;
  if (k >= wgrid.n) return;
  const Rect r = wgrid.r[k];
  if (r.y < wscroll || r.y + r.h > wscroll + H - TOP - BAR) wscroll = fmaxf(0, floorf(r.y - 40));
  wscroll_v = 0;
}
// (on whichever page it was opened from)
static void ep_bring(int k), fav_bring(int k);
static void page_bring(int k) { if (wv_back == S_WEB) web_bring(k); else if (wv_back == S_VIDEOS) ep_bring(k); else fav_bring(k); }
// Leaving the full view (○, ‹, pulled down): the picture, or the video's, goes back into its card, as it came out of it
static void wv_leave(void) {
  if (nposts && wv < nposts && wfly.was.w > 1) {
    LvVideo *v = wv_vid && lv_video_width(wv_vid) > 0 && !lv_video_failed(wv_vid) ? wv_vid : NULL;
    vita2d_texture *t = NULL;
    if (v) { wv_note(); wv_vid = NULL; wv_vid_post = -1; } // (its player goes with it, and is closed once it's there)
    else if (wv_tex && wv_tex_post == wv && !wv_gif) { t = wv_tex; wv_tex = NULL; wv_tex_post = -1; }
    page_bring(wv);
    fly_home(&wfly, web_key(wv), t, v);
    turn_own = 1;
  }
  wv_drop(); waside_drop(); wsel = wv; screen = wv_back;
}
// (over the page it was opened from, once that's drawn)
static void web_fly_draw(void) {
  if (wfly.phase != FLY_HOME) return;
  vita2d_texture *t = small_of(wv);
  scr_stamp(wfly.tex);
  fly_home_draw(&wfly, t, t ? vita2d_texture_get_width(t) : 0, t ? vita2d_texture_get_height(t) : 0);
}
// That page, drawn behind the picture: as it is, but nothing on it answers
static void draw_videos(void);
static void draw_favs(void);
static void web_behind(void) {
  const Input keep = in;
  const int s_ = screen;
  memset(&in, 0, sizeof in);
  screen = wv_back;
  page_behind = 1;
  if (wv_back == S_WEB) draw_web();
  else if (wv_back == S_VIDEOS) draw_videos();
  else if (wv_back == S_FAVS) draw_favs();
  else draw_library();
  page_behind = 0;
  screen = s_;
  in = keep;
}
// "Similar to this": a search for what this post is most about (similar_tags, screens/viewer.c), on its site
static int wv_similar(const LvPost *p) {
  char q[160];
  similar_tags(p->tags, NULL, q, sizeof q);
  if (!q[0]) { sfx_nope(); say("No tags here to go by"); return 0; }
  // (only the one that says most what it is: a site's search wants every tag asked for, and two
  //  specific ones together seldom find anything but this)
  q[strcspn(q, " ")] = 0;
  sfx(SFX_SELECT);
  snprintf(cfg.wquery, sizeof cfg.wquery, "%s", q);
  wv_drop();
  wdetails = 0;
  screen = S_WEB;
  web_search();
  char m[200];
  snprintf(m, sizeof m, "Like this: %s", q);
  say(m);
  return 1;
}
static void wv_cant(void) { vc_cant(wv_err, sizeof wv_err, " (it can still be saved)"); }
// The video's player: asked for as soon as any of its file is here, and opened on the closer's thread,
// where it waits for what it needs. One that didn't open as it came (its index is still to come, and the
// site doesn't send parts of files) is tried once more when all of it is here, before it's given up.
static void wv_video_ask(void) {
  int failed = flag_get(vopen_fail_gen) == vopen_gen && vopen_fail_web, never = 0; // (the last one asked for)
  if (wv_err[0] || (wv_asked && !failed)) return;
  if (wv_asked) lv_video_why(&never);
  if (wv_asked >= 2 || never) { wv_cant(); return; }
  char path[sizeof wv_path];
  LvGrow *g = lv_stream_look(wres_key(&posts[wv]), path, sizeof path);
  if (!g) return;
  int all = g->done;
  if (wv_asked && !all) {
    if (g->failed && !wv_loading) snprintf(wv_err, sizeof wv_err, "The download broke off before the video could start");
    return;
  }
  if (!all && g->failed && wv_loading) return; // (left broken off before, and the worker isn't back at it yet)
  wv_grow = g;
  snprintf(wv_path, sizeof wv_path, "%s", path);
  wv_asked = all ? 2 : 1;
  web_video_open_async(wv_path, g, wv_round(), wv, wv_how);
}
// The Save pill: big, at the foot on the right, always there for a picture or a GIF (its own ✕□ too),
// dimmer while the controls are hidden. Not for an episode (its ♥ Favorite and ↓ Offline) or a video
// (its controls are along the foot).
static int wv_save_pill(int *x, int *y, int *w, int *h) {
  if (wv >= nposts || wv_is_long() || lv_post_is_video(&posts[wv]) || sw_on || wdetails) return 0;
  *h = 76; *w = 76; *x = W - 22 - *w; *y = H - 22 - *h; // (a big round button)
  return 1;
}
static int wv_save_pill_hit(void) {
  int x, y, w, h;
  return wv_save_pill(&x, &y, &w, &h) && in.tap_x >= x - 8 && in.tap_x < x + w + 8 && in.tap_y >= y - 8 && in.tap_y < y + h + 8;
}
// (shown: how far in the controls are; in_: the button itself)
static void wv_save_pill_draw(float shown_, float in_) {
  int x, y, w, h;
  if (!wv_save_pill(&x, &y, &w, &h) || in_ <= 0.01f) return;
  const int saved = is_saved(&posts[wv]), going = !saved && is_saving(&posts[wv]), a = 190 + (int)(65 * cv_01(shown_));
  static int was = -1, of = -1; static unsigned done_at;
  if (of == wv && saved && !was) done_at = now_at(); // (saved while it's looked at: a pop, sparks, and its check)
  of = wv; was = saved;
  const float cx = x + w / 2.0f, cy = y + h / 2.0f, r = w / 2.0f, pu = run(done_at, 34);
  const float done = follow_from(key_of(23, 4, wv & 1), saved, saved, 0.24f), busy = follow_from(key_of(23, 5, wv & 1), going, going, 0.24f);
  GROUP(0, (1 - in_) * 30, (0.6f + 0.4f * in_) * sink(key_of(19, 6, 1), (in.touching && !in.moved && hypotf(in.down_x - cx, in.down_y - cy) < r + 8) || (in.now & SCE_CTRL_TRIANGLE)) * (pu < 1 ? 1 + (pop_sc_at(done_at) - 1) * 0.5f : 1), cx, cy, cv_01(in_)); // (△ held: squeezed too)
  // (round glass: a shadow, its colour (the accent; saved: glass with a check), light from above, a rim)
  circle(cx, cy + 3, r + 1, RGBA(0, 0, 0, a / 3));
  circle(cx, cy, r, mix_col4(with_alpha(ACC, a), with_alpha(mix_col(SURF2, ACC, 0.25f), a * 220 / 255), done));
  gloss(cx, cy, r, RGBA(255, 255, 255, a / 3));
  const unsigned ink = with_alpha(mix_col(RGBA(20, 12, 16, 255), TEXT, cv_part(done, 0.4f, 0.6f)), a);
  save_icon(key_of(23, 6, (int)(addr_key(wres_key(&posts[wv])) & 4095)), cx, cy - 7, 0.92f, saved ? 2 : going, going ? saving_far(&posts[wv]) : -1, ink); // (its arrow falls into the tray while it comes, and turns into a tick)
  text_center(cx, cy + 22, ink, 13, saved ? "Saved" : "Save");
  if (busy < 0.99f && done < 0.99f) { GROUP(0, 0, 1, 0, 0, 1 - fmaxf(busy, done)); tri_badge(cx + r * 0.72f, cy - r * 0.72f, 12, a); } // (its button on the Vita)
}
// (what's under a picture while it comes: how much of it there is. In once it's been a moment, out when it's here)
static void wv_coming(int on, float cy) {
  static Spring s; static unsigned from; static float f; static char m[80];
  if (!on) from = 0;
  else if (!from) from = now_at() + 14;
  if (on) {
    int64_t got = 0, all = 0;
    char a1[24], a2[24];
    volatile float *of = flag_get(pf_busy) == wv ? &pf_progress : &big_progress; // (it was being fetched ahead: that goes on)
    f = *of;
    lv_http_progress_bytes(of, &got, &all);
    fmt_bytes(got, a1, sizeof a1); fmt_bytes(all, a2, sizeof a2);
    if (all > 0) snprintf(m, sizeof m, "%s of %s", a1, a2);
    else snprintf(m, sizeof m, "Loading\u2026");
  }
  const float u = spring(&s, from && frame_no >= from, 0.26f, 1, 0.004f);
  if (from && frame_no < from) live();
  if (u <= 0.004f) return;
  // (a striped pill under the middle, up where the eye is, not at the very foot)
  GROUP(0, 14 * (1 - u), 0.94f + 0.06f * u, W / 2, cy + 51, u);
  pill_progress(W / 2 - 160, roundf(cy) + 40, 320, 22, on ? f > 0 ? f : -1 : 1, 255);
  text_center(W / 2, cy + 88, DIM, 16, m);
}
static int wv_filmed; // (a video's picture was on the screen in the last frame)
static struct { int on, dir; float vel; } wv_to; // (the next one, or the one before, to be shown: done as the next frame begins, so this one's drawn whole)
static Touches wtouch = {&wmove, &wfly, &wzoom, &wpan_x, &wpan_y, NULL, &wdetails, &wdet_sp, 0, -1, 0, 0, 0, 0, 0};
static void wv_go(int dir, float vel) { sfx(SFX_TICK); wv_to.on = 1; wv_to.dir = dir; wv_to.vel = vel; in.pressed = 0; in.tap = in.dbl = 0; }
static void wv_gone(void) {
  wv_to.on = 0;
  const int was = wv, dir = wv_to.dir, next = ((was + dir) % nposts + nposts) % nposts, film = wv_filmed, por = wv_por;
  const Spring go = wmove.go;
  Place at = wfly.was;
  if (por) at.y += go.x; else at.x += go.x;
  vita2d_texture *left = NULL, *back = NULL;
  if (next != was && wv_tex && wv_tex_post == was) { left = wv_tex; wv_tex = NULL; wv_tex_post = -1; } // (it's still seen on its way off)
  if (waside.t && waside.post == next) { back = waside.t; waside.t = NULL; }
  waside_drop();
  if (left) { waside.t = left; waside.post = was; }
  wv_show(was + dir);
  if (back) { wv_tex = back; wv_tex_post = wv; } // (back to the one just left: there it is)
  if (wv == was) return;
  wmove.go = go;
  if (film) page_keep(&wmove, &at);
  page_turned(&wmove, dir, was, por, wv_to.vel);
  touch_spent(&wtouch);
}
static void wv_beside(int k, float off, int por) {
  if (nposts < 2) return;
  k = (k % nposts + nposts) % nposts;
  const LvPost *p = &posts[k];
  view_aside(waside.t && waside.post == k ? waside.t : small_of(k), lv_post_is_video(p), p->guess ? 0 : p->width, p->guess ? 0 : p->height, 0, off, por);
}
// A post's name from its page's address: "/videos/some-title-episode-1" as "Some title episode 1"
static void post_name(const LvPost *p, char *o, size_t cap) {
  const char *pg = p->page ? p->page : "";
  size_t pl = strlen(pg); while (pl && pg[pl - 1] == '/') pl--;
  size_t ps = pl; while (ps && pg[ps - 1] != '/') ps--;
  size_t j = 0;
  for (size_t i = ps; i < pl && j < cap - 1 && pg[i] != '?'; i++) o[j++] = pg[i] == '-' || pg[i] == '_' ? ' ' : pg[i];
  o[j] = 0;
  if (o[0]) o[0] = (char)toupper((unsigned char)o[0]);
}
// (what comes after it, or before: of its show, episodes.c; else the next in the list it was opened from, never gone on to by itself)
static int ep_next_of(int dir, NextUp *n), ep_next_go(int dir);
static void wv_next_of(int dir, NextUp *n) {
  if (ep_next_of(dir, n)) return;
  const int k = wv + dir;
  if (k < 0 || k >= nposts) return;
  n->can = 1;
  snprintf(n->tag, sizeof n->tag, "%s", dir > 0 ? "NEXT IN THE LIST" : "BEFORE IT IN THE LIST");
  char name[120];
  post_name(&posts[k], name, sizeof name);
  char show[120];
  const int ep = lv_show_split(name, show, sizeof show);
  if (ep > 0 && show[0]) { snprintf(n->line, sizeof n->line, "Episode %d", ep); snprintf(n->show, sizeof n->show, "%s", show); }
  else { snprintf(n->line, sizeof n->line, "%.*s", (int)sizeof n->line - 1, name); lv_utf8_whole(n->line); snprintf(n->show, sizeof n->show, "%s", LV_SITES[posts[k].site1 > 0 && posts[k].site1 <= LV_NSITES ? posts[k].site1 - 1 : cfg.site].name); }
  n->pic = small_of(k); n->in = 1;
}
static int wv_next_go(int dir) { // (1: this view's been left for it)
  const int went = ep_next_go(dir);
  if (!went && wv + dir >= 0 && wv + dir < nposts) wv_go(dir, 0);
  return went > 0;
}
static void draw_webview(void) {
  if (!nposts) { fly_end(&wfly); wv_to.on = 0; screen = wv_back; return; }
  if (wv >= nposts) wv = nposts - 1;
  if (wv_to.on) wv_gone();
  if (!sw_on && (in.pressed || in.tap)) sw_sp = (Spring){0, 0}; // (its window's still on its way out: what's pressed meanwhile is for the picture)
  if (sw_on || sw_sp.x > 0) { wfly.phase = FLY_NONE; draw_save_wizard(); if (sw_on || sw_sp.x > 0) return; }
  LvPost *p = &posts[wv];
  const int isv = lv_post_is_video(p);
  tags_from_page(wv);
  if (!wv_vid && isv) wv_video_ask();
  if (vopen_ready && vopen_ready_web && !wv_vid) {
    pthread_mutex_lock(&cmx);
    if (vopen_ready && vopen_ready_web && vopen_ready_gen == vopen_gen && vopen_ready_post == wv) {
      wv_vid = vopen_ready; vopen_ready = NULL;
      wv_vid_post = wv;
      wv_stream = wv_grow;
      wv_loading = 0;
      lv_video_set_volume(wv_vid, cfg.volume * 32768 / 100);
      wres_arm();
      wv_on_quiet = 0;
      if (wv_on_from >= 0) { wv_resume_to = wv_on_from; wv_on_quiet = 1; } // (the same one, on from where it was: nothing to say)
      wv_on_from = -1;
      wv_rounds = -1;
    }
    pthread_mutex_unlock(&cmx);
  }
  // (near the end of what's come: more of it, so there's a next one when it's gone to)
  if (!wend && wv + 8 >= nposts) web_more();
  { // (the previews of this one and of those either side: what's seen of them until they're here, or as they pass)
    static const signed char D[] = {0, 1, -1, 2, -2};
    int want[5], n = 0;
    for (int j = 0; j < 5; j++) { const int k = wv + D[j] * wv_dir; if (k >= 0 && k < nposts && !preview_of(k) && wstate[k] != 3) want[n++] = k; }
    if (n && !wfly.phase) ask_previews(want, n);
  }
  // (coming out of its card, or pulled down: the page it's from shows behind it)
  if (wfly.phase == FLY_NONE && turn.kind == TURN_OWN) turn_stop();
  const float behind = fly_behind(&wfly);
  if (behind > 0) web_behind();
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(255 * (1 - behind) + 0.5f)));
  const float go = page_run(&wmove, wtouch.paging && in.touching), span = page_span(wv_por);
  if (go == 0 && waside.t && !is_view(waside.t)) waside_drop(); // (one bigger than the screen isn't kept for the way back)
  zoom_run(&wmove, &wzoom, &wpan_x, &wpan_y, in.touching);
  vita2d_texture *t = NULL;
  int is_frame = 0;
  if (wv_vid && lv_video_duration(wv_vid) > 0 && wv_rounds != wv_round()) lv_video_set_loop(wv_vid, wv_rounds = wv_round());
  // (a clip goes round and round: if its player stopped at the end anyway (the system's player), it's
  //  opened again from the start, once it's all here)
  if (wv_vid && wv_round() && !lv_video_sys(wv_vid) && lv_video_ended(wv_vid)) lv_video_seek(wv_vid, 0); // (ours, told it's a clip only once it was read to its end: back at once)
  else if (wv_vid && wv_round() && !lv_video_paused(wv_vid) && lv_video_ended(wv_vid) && (!wv_stream || lv_grow_over(wv_stream))) {
    static unsigned relooped_at;
    if (frame_no - relooped_at > 90) {
      relooped_at = frame_no;
      vid_trail("clip ended: round again");
      video_close_later(wv_vid); wv_vid = NULL;
      wv_asked = 2;
      web_video_open_async(wv_path, wv_grow, 1, wv, wv_how);
    }
  }
  if (wv_vid) { t = lv_video_frame(wv_vid); is_frame = t != NULL; }
  if (wv_since && wv_vid && (is_frame || lv_video_making(wv_vid))) { if (is_frame) load_took(LD_VIDEO, wv_since); wv_since = 0; } // (one made ready for the Vita first says nothing of the Wi-Fi)
  // (one that can't go on, or shows nothing: on from there another way, while there is one. The system's player, stuck
  //  where the network left it: opened anew)
  const int blind = vc_blind(wv_vid, is_frame);
  if (wv_vid && (blind || lv_video_failed(wv_vid) || vc_ours_now(wv_vid))) {
    const int64_t at = wv_resume_to >= 0 ? wv_resume_to : (int64_t)lv_video_pos(wv_vid); // (it hadn't got there yet: there)
    const int ours = vc_ours_now(wv_vid), how = ours ? OPEN_USUAL : vc_other_way(wv_vid);
    if (how >= 0) {
      vid_trail("the player stalled (pos %lld ms%s): way %d next", (long long)at, blind ? ", no picture" : "", how);
      wres_note(wres_key(p), at, lv_video_duration(wv_vid));
      ep_watched(wv, at, lv_video_duration(wv_vid));
      video_close_later(wv_vid); wv_vid = NULL; t = NULL; is_frame = 0;
      wv_asked = 3; wv_how = how; wv_resume_to = -1;
      wv_on_from = at > 0 ? at : -1;
      if (how || ours) web_video_open_async(wv_path, wv_grow, wv_round(), wv, how); else wv_cant();
    }
  }
  int buffering = wv_vid && lv_video_buffering(wv_vid); // (a spinner over it, drawn below)
  vc_frame = is_frame ? t : NULL; if (is_frame) { vc_fw = lv_video_width(wv_vid); vc_fh = lv_video_height(wv_vid); vs_feed(wv_vid, t, vc_fw, vc_fh); } // (the scrub preview's: this video's, never one closed before)
  if (wv_vid) vs_whose(wv_vid, no_traces || cache_broken ? 0 : lv_keep_name("web strip", wres_key(p), NULL), NULL); // (nothing that was browsed is left on the card)
  if (!t && wv_gif) t = gif_play_frame(wv_gif);
  if (is_frame && p->guess && lv_video_width(wv_vid) > 0) { // (its card's shape, for when it's back there; its size, too, unless it's a lighter copy that plays)
    int vw = lv_video_width(wv_vid), vh = lv_video_height(wv_vid);
    const int own = lv_video_file_size(wv_vid, &vw, &vh);
    post_sized(wv, vw, vh, own ? 0 : 2);
  }
  // (picked up where it was left: once its length is known, and while downloading once that far is here)
  if (wv_vid && wv_resume_to >= 0 && lv_video_duration(wv_vid) > 0) {
    uint64_t d = lv_video_duration(wv_vid);
    if ((uint64_t)wv_resume_to >= d) wv_resume_to = -1;
    else if (vc_can(wv_vid, wv_resume_to) == wv_resume_to) {
      // (its site only sends it in its turn, and it hasn't come that far: it's waited for, and how far it is is shown.
      //  It played from its beginning meanwhile, as if the place had been forgotten)
      lv_video_seek(wv_vid, wv_resume_to);
      if (lv_video_in_turn(wv_vid, wv_resume_to)) vc_in_turn(wv_vid, wv_resume_to);
      if (wv_on_still) lv_video_pause(wv_vid, 1);
      if (!wv_on_quiet) resumed_say(wv_resume_to);
      wv_on_quiet = wv_on_still = 0;
      wv_resume_to = -1;
      wchrome_until = frame_no + 150;
    }
  }
  vita2d_texture *small = small_of(wv);
  if (!t && wv_tex_post == wv) t = wv_tex;
  if (!t) t = small;
  const float wdetails_y = fmaxf(0, wdet_sp.x), avail_h = H - wdetails_y * 300;
  if (t && is_frame && (lv_video_width(wv_vid) < 1 || lv_video_height(wv_vid) < 1)) t = small, is_frame = 0; // (no size yet)
  if (t && (vita2d_texture_get_width(t) < 1 || vita2d_texture_get_height(t) < 1)) t = NULL;
  wv_filmed = is_frame;
  // (a video on its way, or opened and not showing yet: its preview goes dark, and the ring of dots comes over it)
  const int waits = isv && !is_frame && !wv_err[0] && (wv_loading || wv_vid || vopen_want || vopen_gen != flag_get(vopen_fail_gen));
  static Spring dark; static int dark_of = -1; static unsigned dark_gen;
  if (dark_of != wv || dark_gen != wgen) { dark_of = wv; dark_gen = wgen; dark = (Spring){0, 0}; }
  // (how it's shown: Viewing's size and orientation, for a video or a picture)
  view_tall = p->height > p->width * 1.15f;
  if (wv_vid && lv_video_width(wv_vid) > 0) view_tall = lv_video_height(wv_vid) > lv_video_width(wv_vid) * 1.15f; // (a video: its own frames' shape)
  wv_por = view_portrait(isv); wv_mx = wv_my = 0;
  wv_aw = wv_por ? avail_h : W; wv_ah = wv_por ? W : avail_h;
  // (the ones beside it, while it's off its place)
  if (go != 0) {
    const int back = go > 0 ? -1 : 1; // (the side that shows)
    if (!page_screen(&wmove)) wv_beside(wmove.from > 0 && (go > 0) == (wmove.dir > 0) ? wmove.from - 1 : wv + back, go + back * span, wv_por);
    if (fabsf(go) > span - 1) wv_beside(wv + 2 * back, go + 2 * back * span, wv_por);
  }
  if (t) {
    float tw = is_frame ? lv_video_width(wv_vid) : vita2d_texture_get_width(t);
    float th = is_frame ? lv_video_height(wv_vid) : vita2d_texture_get_height(t);
    const float all_w = tw, all_h = th;
    const int cut = !is_frame && t == small && !p->guess && view_cut(isv, &tw, &th, p->width, p->height);
    float sx, sy;
    view_fit(view_mode(isv), tw, th, is_frame ? tw : p->width, is_frame ? th : p->height, wv_aw, wv_ah, &sx, &sy);
    sx *= wzoom; sy *= wzoom;
    float dw = tw * sx, dh = th * sy;
    const float here = page_here(&wmove, wv, t != small); // (coming up over its preview)
    if (waits || here >= 1) spring(&dark, waits, 0.17f, 1, 0.004f);
    const int lum = (int)(255 * (1 - cv_01(dark.x)) + 0.5f);
    // (the way round changed: it turns a quarter, growing or shrinking to its new fit)
    static int turn_of = -1;
    if (turn_of != wv || go != 0) { turn_of = wv; wmove.turn = (Spring){wv_por, 0}; }
    const float turned = spring(&wmove.turn, wv_por, 0.28f, 0.9f, 0.002f);
    const int still = wfly.phase == FLY_NONE && turned == wv_por && go == 0;
    if (!is_frame && still) {
      t = wv_exact(t, dw, dh);
      tw = vita2d_texture_get_width(t); th = vita2d_texture_get_height(t); sx = dw / tw; sy = dh / th;
    }
    if (own_size(tw, th, dw, dh)) { sx = sy = 1; dw = tw; dh = th; } // (each of its pixels one of the screen's)
    const float mx = fmaxf(0, (dw - wv_aw) / 2), my = fmaxf(0, (dh - wv_ah) / 2);
    wv_mx = mx; wv_my = my;
    wpan_x = fminf(mx, fmaxf(-mx, wpan_x));
    wpan_y = fminf(my, fmaxf(-my, wpan_y));
    // (its box, about its middle: across the screen, or lengthwise with it turned)
    Place at = {(W - dw) / 2 + wpan_x, (avail_h - dh) / 2 + wpan_y, dw, dh, 0, sx / sy};
    if (sx == 1 && sy == 1) { at.x = roundf(at.x); at.y = roundf(at.y); }
    if (wv_por) { at.x = W / 2.0f - wpan_y - dw / 2; at.y = avail_h / 2 + wpan_x - dh / 2; at.turn = 1; }
    if (turned != wv_por) { // (between the two ways round: from the one's size to the other's)
      const float sL = fminf(W / tw, avail_h / th), sP = fminf(avail_h / tw, W / th), sc = sL + (sP - sL) * cv_01(turned);
      at = (Place){(W - tw * sc) / 2, (avail_h - th * sc) / 2, tw * sc, th * sc, turned, 1};
    }
    if (still) wv_at = at; // (where the save window takes it from)
    if (cut) at.q = 1;
    GROUP(wv_por ? 0 : go, wv_por ? go : 0, 1, 0, 0, 1);
    const float cover = fly_place(&wfly, &at);
    if (wfly.phase && at.turn < 0.02f && wfly.py.x > 0) glow_box(at.x, at.y + 4, at.w, at.h, 6, 20, RGBA(0, 0, 0, 110));
    if (here < 1 && small) { // (its preview, under it)
      const float ow = vita2d_texture_get_width(small), oh = vita2d_texture_get_height(small);
      Place u = at; u.q = 1;
      draw_place(small, ow, oh, &u, 1, RGBA(lum, lum, lum, 255));
    }
    const int own = t == small ? lum : 255;
    const unsigned tint = RGBA(own, own, own, (int)(255 * here + 0.5f));
    if (cut) draw_place(t, all_w, all_h, &at, 1, tint);
    else if (!still || cover > 0) draw_place(t, tw, th, &at, cover, tint);
    else if (is_frame && tint == 0xFFFFFFFFu) view_film(wv_vid, t, wv_por, tw, th, wv_por ? wpan_x : at.x, wv_por ? wpan_y : at.y, sx, sy, avail_h);
    else if (wv_por) view_draw(t, 1, tw, th, wpan_x, wpan_y, sx, sy, avail_h, tint);
    else if (tint == 0xFFFFFFFFu) vita2d_draw_texture_part_scale(t, at.x, at.y, 0, 0, tw, th, sx, sy);
    else vita2d_draw_texture_tint_part_scale(t, at.x, at.y, 0, 0, tw, th, sx, sy, tint);
  } else {
    wfly.phase = FLY_NONE; wfly.was = (Place){0};
    spring(&dark, waits, 0.17f, 1, 0.004f);
  }
  if (dark.x > 0.01f && !is_frame) {
    GROUP(wv_por ? 0 : go, wv_por ? go : 0, 0.8f + 0.2f * dark.x, W / 2, avail_h / 2, cv_part(dark.x, 0.35f, 1));
    dot_ring(W / 2, avail_h / 2, 34, 10);
    const float off = follow_from(key_of(23, 1, 1), 0, !lv_net_online(), 0.2f);
    if (off > 0.01f) text_center(W / 2, avail_h / 2 + 74, with_alpha(DIM, (int)(255 * off)), 16, "Waiting for Wi-Fi\u2026");
    // (a torrent that its service has to fetch first: how far it is, and that it starts by itself. One that's there
    //  already is asked for in a moment: nothing's said of that)
    static unsigned asked_at; static int was_stage; static float seen;
    int stage = waits && strchr(p->page ? p->page : "", '#') ? debrid_wait.stage : 0;
    if (stage == DW_ASK && was_stage != DW_ASK) asked_at = now_at();
    was_stage = stage;
    const int fetch = lv_net_online() && stage && (stage == DW_ASK ? now_at() - asked_at > 80 : stage != DW_OPEN || seen > 0.01f);
    const float fe = seen = follow_from(key_of(98, 1, 9), 0, fetch, 0.16f);
    if (fe > 0.01f) {
      static int st, slow; static char m[120];
      if (fetch) { st = stage; slow = debrid_wait.still >= 40 && !debrid_wait.lost && st <= DW_FETCH ? debrid_wait.seeds == 0 ? 2 : 1 : 0; debrid_says(st, m, sizeof m); }
      const int known = st >= DW_FETCH;
      const float much = follow_from(key_of(98, 2, 9), 0, st > DW_FETCH ? 100 : st == DW_FETCH ? debrid_wait.percent : 0, 0.08f) / 100, bw = 340, cy = avail_h / 2 + 58;
      GROUP(0, 12 * (1 - fe), 1, 0, 0, fe);
      char t[80]; snprintf(t, sizeof t, "Waiting for %s to load the video", debrid_service());
      const char *low = slow == 2 ? "Nobody's sharing it right now: another source may be quicker" : slow ? "It hasn't got any further for a while: another source may be quicker" : "It starts by itself once it's there";
      char from[120]; const int tor = lv_torrent_from(p->page, p->from, from, sizeof from);
      const float tw = fmaxf(fmaxf(bw, text_w(17, t)), fmaxf(text_w(13, low), tor ? fminf(text_w(13, from), 560) : 0)) + 48;
      const float wide = follow_from(key_of(98, 3, 9), tw, tw, 0.2f);
      rrect_round(W / 2 - wide / 2, cy, wide, tor ? 130 : 108, 20, RGBA(0, 0, 0, 170));
      text_center(W / 2, cy + 29, TEXT, 17, t);
      rrect_round(W / 2 - bw / 2, cy + 42, bw, 6, 3, RGBA(255, 255, 255, 50));
      if (known && much > 0.005f) rrect_round(W / 2 - bw / 2, cy + 42, fmaxf(6, bw * cv_01(much)), 6, 3, ACC);
      if (!known) { // (nobody knows how long yet: a piece of it goes to and fro)
        const float go2 = 0.5f - 0.5f * cosf((float)(now_at() % 150) / 150 * 6.2831853f);
        rrect_round(W / 2 - bw / 2 + (bw - 90) * go2, cy + 42, 90, 6, 3, ACC);
      }
      text_center(W / 2, cy + 71, TEXT, 15, m);
      text_center(W / 2, cy + 94, slow ? ACC2 : with_alpha(TEXT, 170), 13, low);
      if (tor) text_fit(W / 2 - fminf(text_w(13, from), 560) / 2, cy + 116, with_alpha(TEXT, 130), 13, from, 560); // (which torrent)
    }
  }
  wv_coming(wv_loading && !isv, avail_h / 2);
  if (wv_err[0]) {
    static unsigned said, at; if (fresh(&said)) at = now_at();
    const float u = cv_out3(run(at, 16));
    GROUP(0, 10 * (1 - u), 1, 0, 0, u);
    char m[sizeof wv_err + 40]; snprintf(m, sizeof m, "%s", wv_err);
    if (wv_broke.in > 0) snprintf(m, sizeof m, "%s \u00b7 trying again in %d s", wv_err, wv_broke.in);
    const float tw = fminf(W - 24, text_w(15, m) + 30);
    rrect_round(W / 2 - tw / 2, (int)avail_h - 69, tw, 28, 14, RGBA(0, 0, 0, 160)); // (on a dark plate: read on any picture)
    text_fit(W / 2 - tw / 2 + 15, (int)avail_h - 50, ACC2, 15, m, (int)tw - 30);
  }

  if (vo_open) { draw_view_options(); return; } // (Viewing: its panel over it)
  const int epi = wv_is_long() || (wv_vid && is_episode_len(lv_video_duration(wv_vid) / 1000.0)); // (an episode isn't swiped past, next_up.c)
  const int fast = vc_fast_hold(wv_vid, !nu.on && wdetails_y < 0.05f && wzoom < 1.01f && !wfly.phase, frame_no < wchrome_until, go);
  if (fast && frame_no < wchrome_until) wchrome_until = frame_no;
  // --- touch: swipe, pinch, drag when zoomed, tap for the controls ---
  if (fast || nu_held()) wtouch.paging = 0;
  else if (wv_vid && vctl_owns_touch(frame_no < wchrome_until || lv_video_paused(wv_vid))) { wtouch.paging = 0; wchrome_until = frame_no + 180; } // (the bar or the volume: theirs alone, and the controls stay while it's held)
  else {
    float vel;
    const int held = wfly.pulled, what = view_touch(&wtouch, &(ViewNow){wv_por, 0, epi ? -1 : nposts > 1, 1, 1, wv_aw, wv_ah, wv_mx, wv_my}, &vel);
    if (wfly.pulled && !held) { wfly.id = web_key(wv); page_bring(wv); } // (its card brought into sight behind it, as it's first seen)
    if (what == T_HOME) { sfx(SFX_BACK); wv_leave(); return; }
    if (what != T_NONE) wv_go(what == T_NEXT ? 1 : -1, vel);
  }
  if (epi || nu.of) { // (L and R only ask)
    const int ask = !epi || wdetails ? 0 : in.pressed & SCE_CTRL_RTRIGGER ? 1 : in.pressed & SCE_CTRL_LTRIGGER ? -1 : 0;
    if (epi) in.pressed &= ~(SCE_CTRL_RTRIGGER | SCE_CTRL_LTRIGGER);
    const int to = next_up(wv_vid, epi ? (unsigned)show_no | 1u << 30 : 0, ask, wv_round(), wv_next_of);
    if (to && wv_next_go(to)) return;
  }
  int64_t vseek = INT64_MIN;
  int quiet = 0; // (a double tap's skip: the controls stay as they are)
  if (vc_tap_due() && wv_vid) wchrome_until = frame_no < wchrome_until ? frame_no : frame_no + 240;
  const int shown_ = frame_no < wchrome_until, vchrome = shown_ || (wv_vid && lv_video_paused(wv_vid));
  if (in.tap && wv_save_pill_hit()) { if (!is_saved(p) && !is_saving(p)) sw_open(); else sfx(SFX_TICK); return; }
  else if (in.dbl && wv_vid && wdetails_y < 0.5f && vctl_dbl_side(in.tap_x)) {
    int sd = vctl_dbl_side(in.tap_x);
    vseek = lv_video_bar(wv_vid) + sd * 10000;
    vflash(sd);
    quiet = !shown_;
  }
  else if (in.dbl) { float ox, oy; view_tap_off(wv_por, wv_aw, wv_ah, &ox, &oy); if (wzoom > 1.5f) zoom_go(&wmove, wzoom, wpan_x, wpan_y, 1, 0, 0); else zoom_go(&wmove, wzoom, wpan_x, wpan_y, 2.5f, ox * 1.5f, oy * 1.5f); }
  else if (in.tap && wdetails_y < 0.5f) {
    // (a tap on the video's bar: there)
    if (wv_vid && vchrome && in.tap_y > 70 && vctl_tap(wv_vid, in.tap_x, in.tap_y, &vseek)) wchrome_until = frame_no + 180;
    else if (shown_ && res_info_tap()) wchrome_until = frame_no + 600;
    else if (shown_ && fv_back_hit()) { sfx(SFX_BACK); wv_leave(); return; }
    else if (shown_ && in.tap_x > W - 70 && in.tap_y < 64) wdetails = 1;
    else if (shown_ && view_btn_hit(isv, wv_view_rx())) { view_options_open(isv); return; }
    else if (shown_ && in.tap_y < 64 && in.tap_x < W - 64 && in.tap_x > W - 420) {
      int x1, w1, x2, w2;
      wv_btns(&x1, &w1, &x2, &w2);
      if (w1 && in.tap_x >= x1 - 4) fav_toggle_video(p, wv_site());
    }
    else if (wv_vid && vctl_dbl_side(in.tap_x)) vc_tap_wait();
    else wchrome_until = shown_ ? frame_no : frame_no + 240;
  }

  // --- buttons ---
  // (a video: ←→ ten seconds back or on, as the system's player; L / R the next or the one before)
  if (wv_vid && lv_video_duration(wv_vid) > 0 && (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT)) && wzoom < 1.01f) {
    const int sd = vc_pad_skip();
    if (sd) { vseek = lv_video_bar(wv_vid) + sd * 10000; vflash(sd); wchrome_until = frame_no + 150; }
    in.pressed &= ~(SCE_CTRL_RIGHT | SCE_CTRL_LEFT);
  }
  if (!epi && (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_RTRIGGER))) wv_go(1, 0);
  if (!epi && (in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_LTRIGGER))) wv_go(-1, 0);
  if (!epi && !wdetails && wzoom < 1.01f) { // (the left stick across: the same, a video too)
    const int st = stick_step_past(view_dx(wv_por, in.lx, in.ly), view_dy(wv_por, in.lx, in.ly), wpan_x, wv_vid ? 0 : wv_mx);
    if (st) wv_go(st, 0);
  }
  if ((in.pressed & SCE_CTRL_UP) && !wv_vid && !wdetails && !isv && wzoom < 1.01f) { view_options_open(0); return; } // (↑ on a picture: Viewing)
  if (in.pressed & SCE_CTRL_CIRCLE) { if (wdetails) { sfx(SFX_CLOSE); wdetails = 0; } else { sfx(SFX_BACK); wv_leave(); return; } }
  // △: Save (an episode: ♥ Favorite); □: the details; START: an episode's Offline
  if (in.pressed & SCE_CTRL_SQUARE) { sfx(wdetails ? SFX_CLOSE : SFX_OPEN); wdetails = !wdetails; }
  if (in.pressed & SCE_CTRL_TRIANGLE) { if (wv_is_long()) fav_toggle_video(p, wv_site()); else sw_open(); wchrome_until = frame_no + 120; }
  if ((in.pressed & SCE_CTRL_START) && wv_is_long()) { wv_offline(); wchrome_until = frame_no + 120; }
  if ((in.pressed & SCE_CTRL_CROSS) && wdetails) { if (wv_similar(p)) return; }
  else if (in.pressed & SCE_CTRL_CROSS) {
    if (wv_vid) vc_play_flip(wv_vid);
    else if (wzoom > 1.5f) zoom_go(&wmove, wzoom, wpan_x, wpan_y, 1, 0, 0);
    else zoom_go(&wmove, wzoom, wpan_x, wpan_y, 2.5f, 0, 0);
  }
  if (wzoom > 1.01f || ((wv_mx > 1 || wv_my > 1) && !wv_vid)) { wpan_x -= view_dx(wv_por, in.lx, in.ly) * 12 * ft; wpan_y -= view_dy(wv_por, in.lx, in.ly) * 12 * ft; }
  // (a video: the right stick scrubs, further for a harder push; ↑ faster, ↓ round and round or not, as in the Library)
  else if (wv_vid && lv_video_duration(wv_vid) > 0) {
    if (vctl_stick(wv_vid)) wchrome_until = frame_no + 120;
    if ((in.pressed & SCE_CTRL_UP) && !wdetails) {
      vc_faster(wv_vid);
      wchrome_until = frame_no + 150;
    }
    if ((in.pressed & SCE_CTRL_DOWN) && !wdetails) { vc_loop_flip(wv_vid, wv_short()); wv_rounds = wv_round(); wchrome_until = frame_no + 240; }
  }
  if (vseek != INT64_MIN && wv_vid) { wv_seek(vseek < 0 ? 0 : vseek); if (!quiet) wchrome_until = frame_no + 150; }

  // (paused by hand: the whole of the controls stays, the top row too, so they come and go together)
  if (wv_vid && lv_video_paused(wv_vid) && (int)(wchrome_until - frame_no) < 40) wchrome_until = frame_no + 40;
  // --- the controls on top: in from the screen's edges, and away to them again ---
  const int landing = wfly.phase == FLY_HELD || (wfly.phase == FLY_OUT && wfly.u.x < 0.8f), show = (frame_no < wchrome_until || wdetails) && !landing;
  const float cu = spring(&wchrome, show, show ? 0.36f : 0.25f, 1, 0.004f), off = 1 - cu;
  static Spring pill_in; // (the save button: there without the controls too, but not while the picture's between its card and here)
  spring(&pill_in, !landing, 0.3f, 0.72f, 0.004f);
  wv_save_pill_draw(cu, pill_in.x);
  if (cu > 0.01f) {
    const int a = 240;
    { GROUP(0, 0, 1, 0, 0, cu); grad(0, 0, W, 74, RGBA(0, 0, 0, 255), 64 * a / 400, 0, 0); }
    GROUP(0, -30 * off, 1, 0, 0, cu);
    fv_back_draw(a);
    res_badge(p->width, p->height, a); // (its resolution's rank)
    char pos[80];
    snprintf(pos, sizeof pos, "%s  ·  %d of %d%s", LV_SITES[wv_site()].name, wv + 1, nposts, wend ? "" : "+");
    char from[120];
    const int tor = lv_torrent_from(p->page, p->from, from, sizeof from); // (Debrid: and under it the torrent it is)
    roll_text(key_of(23, 2, 1), W / 2, tor ? 30 : 36, with_alpha(TEXT, a), 16, pos, 0.5f);
    if (tor) text_fit(W / 2 - fminf(text_w(12, parts_fit(from, 12, 330)), 330) / 2, 49, with_alpha(TEXT, a * 3 / 4), 12, from, 330);
    const char *l1, *l2;
    int x1, w1, x2, w2;
    wv_labels(&l1, &l2);
    wv_btns(&x1, &w1, &x2, &w2);
    view_btn_draw(isv, a, wv_view_rx());
    if (l1) { // (♥ Favorite: it pops as it's given, and its glass goes over to the accent)
      static int was = -1, of = -1; static unsigned pop;
      const int fav = fav_find(0, p->page) >= 0;
      if (of == wv && fav > was) pop = now_at();
      of = wv; was = fav;
      const float lit = follow_from(key_of(23, 3, wv & 1), fav, fav, 0.3f);
      GROUP(0, 0, sink(key_of(19, 4, 1), in.touching && !in.moved && in.down_y < 64 && in.down_x >= x1 && in.down_x < x1 + w1) * (1 + (pop_sc_at(pop) - 1) * 0.3f), x1 + w1 / 2.0f, 31, 1);
      SOFT(run(pop, 34) < 1);
      rrect(x1, 12, w1, 38, 19, mix_col4(with_alpha(SURF2, a), with_alpha(ACC, a), lit));
      sheen(x1, 12, w1, 38, 19, 1, 0.6f, a / 7); // (glass light along its top)
      text(x1 + 14, 37, with_alpha(mix_col(TEXT, RGBA(20, 12, 16, 255), cv_part(lit, 0.4f, 0.6f)), a), 16, l1);
      tri_badge(x1 + w1 - 15, 31, 10, a); // (△ on the pad: the same)
    }
    {
      GROUP(0, 0, sink(key_of(19, 3, 1), in.touching && !in.moved && in.down_x > W - 70 && in.down_y < 60), W - 38, 30, 1);
      circle(W - 38, 30, 13, with_alpha(TEXT, a));
      circle(W - 38, 30, 11, RGBA(0, 0, 0, a));
      text_center(W - 38, 36, with_alpha(TEXT, a), 15, "i");
    }
  }
  wv_again();
  { // (waiting for more of it)
    const int seen = is_frame || (wv_vid && lv_video_making(wv_vid)), on = seen && buffering, off = on && wv_stream && !wv_stream->done && !lv_net_online(), broke = on && !off && wv_broke.in >= 0;
    char m[40];
    if (broke && wv_broke.in) snprintf(m, sizeof m, "Trying again in %d s", wv_broke.in);
    vc_waits_draw(wv_vid, on, seen, avail_h / 2, off ? "Waiting for Wi-Fi\u2026" : !broke ? NULL : wv_broke.in ? m : "Trying again\u2026");
  }
  const float vcu = cu * cv_01(1 - wdetails_y * 2); // (not under its details)
  subs_look(wv_vid ? p->page : NULL, p->file);
  if (wv_vid) subs_draw(wv_vid, vcu);
  if (vcu > 0.01f && wv_vid) {
    post_name(p, vctl_title, sizeof vctl_title);
    snprintf(vctl_sub, sizeof vctl_sub, "%s", LV_SITES[wv_site()].name);
    if (lv_torrent_from(p->page, p->from, vctl_from, sizeof vctl_from)) snprintf(vctl_sub, sizeof vctl_sub, "%s \u00b7 played by %s", LV_SITES[wv_site()].name, debrid_service());
    vctl_subs = subs_there() ? 2 - cfg.nosubs : 0;
    vctl_can_save = 1; vctl_saved = is_saved(p); vctl_save_tri = !wv_is_long(); // (△: an episode's is ♥)
    vctl_loop = wv_round();
    vctl_draw(wv_vid, vcu);
  }
  if (vctl_subs_tapped) { vctl_subs_tapped = 0; subs_flip(); }
  if (vctl_loop_tapped) { vctl_loop_tapped = 0; if (wv_vid) { vc_loop_flip(wv_vid, wv_short()); wv_rounds = wv_round(); } }
  if (vctl_save_tapped) { vctl_save_tapped = 0; if (wv_is_long()) wv_offline(); else if (!is_saved(p)) sw_open(); }
  if (wv_vid) vctl_flash_draw();
  resumed_draw(wv_vid);
  next_up_draw(wv_vid, cu);

  // --- the details, pulled up ---
  if (wtouch.pull0 < 0) spring(&wdet_sp, wdetails != 0, 0.29f, wdetails ? 0.84f : 1, 0.002f);
  const float dy = fmaxf(0, wdet_sp.x);
  if (dy > 0.01f) {
    const float top = H - 300;
    GROUP(0, 300 * (1 - dy), 1, 0, 0, 1);
    rrect(0, top, W, 330, 20, with_alpha(SURF, 250));
    rrect(W / 2 - 24, top + 8, 48, 5, 3, with_alpha(TEXT, 60));
    // (what's in it comes up a little after it, line by line)
#define LATER(k) GROUP(0, fmaxf(0, 1 - dy) * (26 + (k) * 16), 1, 0, 0, cv_part(dy, 0.1f * (k), 0.5f + 0.1f * (k)))
    const int ready = wdetails && dy > 0.6f; // (up: it answers a tap)
    char line[300];
    {
      LATER(0);
      snprintf(line, sizeof line, "%s #%lld", LV_SITES[wv_site()].name, p->id);
      text(30, top + 46, TEXT, 22, line);
    }
    {
      LATER(1);
      // ≈ Similar (✕ while the details are up)
      GROUP_TO(grp_with(0, 0, sink(key_of(19, 5, 1), in.touching && !in.moved && in.down_x > W - 200 && in.down_x < W - 30 && in.down_y > top + 22 && in.down_y < top + 58), W - 115, top + 40, 1));
      rrect(W - 200, top + 22, 170, 36, 18, ACC);
      text_center(W - 115, (int)top + 46, RGBA(20, 12, 16, 255), 16, "\u2248 Similar  \u2715");
    }
    if (ready && hit(W - 200, (int)top + 22, 170, 36)) { if (wv_similar(p)) return; }
    {
      LATER(2);
      int ri = p->rating == LV_R_EXPLICIT ? 3 : p->rating == LV_R_QUESTIONABLE ? 2 : p->rating == LV_R_SENSITIVE ? 1 : 0;
      snprintf(line, sizeof line, "%s  ·  %s  ·  score %d  ·  %d × %d", RATING_NAMES[ri], p->ext, p->score, p->width, p->height);
      text(30, top + 76, DIM, 15, line);
      char from[120];
      if (lv_torrent_from(p->page, p->from, from, sizeof from)) text_fit(30, top + 100, FAINT, 13, from, W - 60);
      else if (p->page) text_fit(30, top + 100, FAINT, 13, p->page, W - 60);
    }
    LATER(3);
    float tx = 30, ty = top + 116;
    char tags[4096];
    snprintf(tags, sizeof tags, "%s", p->tags ? p->tags : "");
    for (char *s = strtok(tags, " "); s; s = strtok(NULL, " ")) {
      int w = text_w(14, s) + 22;
      if (tx + w > W - 30) { tx = 30; ty += 32; }
      if (ty > H - 30) break;
      rrect(tx, ty, w, 26, 13, SURF2);
      text(tx + 11, ty + 18, TEXT, 14, s);
      if (ready && hit((int)tx, (int)ty, w, 26)) {
        // a tag: a new search for it
        snprintf(cfg.wquery, sizeof cfg.wquery, "%s", s);
        sfx(SFX_SELECT);
        wv_drop(); waside_drop();
        screen = S_WEB;
        web_search();
        return;
      }
      tx += w + 6;
    }
#undef LATER
  }
}
