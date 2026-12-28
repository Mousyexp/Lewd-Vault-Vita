// The pages of a comic that's read. From its site: their files, several on their way at once, the page shown first, kept
// for a while; from the vault: read from the card. And their pictures, made by two threads of their own. What's wanted
// is said anew whenever that changes (pg_want): what isn't in the list any more is let go of. And a webtoon's strips,
// cut into its pages. Compiled inside main.c, before the two readers' screens (reader.c, manga_ui.c).
#include "../core/manga.h"
static void rd_box(int how, float tall, int *w, int *h); // (reader.c)

static const char *const MG_UA[] = {"User-Agent: LewdVaultVita/1.0 (PS Vita)", NULL};
// (off: isn't wanted any more once it's 1, or NULL)
static int mg_get(LvHttp *h, const char *url, uint8_t **b, size_t *n, size_t max, volatile int *off, const char **err) {
  LvReq rq = {.headers = MG_UA};
  return lv_http_req(h, url, &rq, b, n, max, off, err);
}
// ----- a webtoon's strip (700 x 23000, a chapter in three or four): cut into page-sized bands once,
//       top to bottom, each kept as a small JPEG; the reader and Save ask for one band at a time -----
typedef struct { char url[640]; int nb; uint8_t **jpg; size_t *len; } Strip;
static Strip strips[2];   // (the last two strips cut: a chapter's pages go strip by strip)
static int strip_next;
static pthread_mutex_t strip_mx = PTHREAD_MUTEX_INITIALIZER;     // (the two above)
static pthread_mutex_t strip_cut_mx = PTHREAD_MUTEX_INITIALIZER; // (one strip cut at a time: the most memory it takes)
// (how the cutting has gone: the test kit's report)
static struct { int cuts; float ms, ms_max; unsigned store_kb; } strip_stats;
#ifdef LV_TESTKIT
static void strip_stats_reset(void) { memset(&strip_stats, 0, sizeof strip_stats); }
#endif
static void strip_free(Strip *s) {
  for (int k = 0; k < s->nb && s->jpg; k++) free(s->jpg[k]);
  free(s->jpg); free(s->len);
  memset(s, 0, sizeof *s);
}
// band k of a strip cut already: 1 copied, -1 the strip's here without it, 0 not cut
static int strip_copy(const char *url, int k, uint8_t **b, size_t *n) {
  int r = 0;
  pthread_mutex_lock(&strip_mx);
  for (int i = 0; i < 2 && !r; i++) {
    Strip *s = &strips[i];
    if (!s->jpg || strcmp(s->url, url)) continue;
    r = -1;
    if (k < s->nb && s->jpg[k] && (*b = malloc(s->len[k]))) { memcpy(*b, s->jpg[k], s->len[k]); *n = s->len[k]; r = 1; }
  }
  pthread_mutex_unlock(&strip_mx);
  return r;
}
static int strip_has(const char *url) {
  int r = 0;
  pthread_mutex_lock(&strip_mx);
  for (int i = 0; i < 2; i++) r |= strips[i].jpg && !strcmp(strips[i].url, url);
  pthread_mutex_unlock(&strip_mx);
  return r;
}
static int strip_band(void *ctx, int k, LvPixels *px) {
  Strip *s = ctx;
  if (k < s->nb) s->jpg[k] = lv_encode_jpeg(px, 90, &s->len[k]);
  free(px->rgba);
  return k + 1 >= s->nb;
}
static int mg_fetch_band(LvHttp *h, const char *url, int k, int rows, int total, volatile int *off, uint8_t **b, size_t *n, const char **err) {
  int r = strip_copy(url, k, b, n);
  if (r) return r > 0;
  pthread_mutex_lock(&strip_cut_mx);
  r = strip_copy(url, k, b, n); // (cut while this waited: the other thread asked for the same strip)
  if (r) { pthread_mutex_unlock(&strip_cut_mx); return r > 0; }
  uint8_t *raw = NULL; size_t rn = 0;
  int iw = 0, ih = 0;
  if (mg_get(h, url, &raw, &rn, 24u << 20, off, err) != 200 || !lv_image_size(raw, rn, &iw, &ih) || iw < 1 || ih < 1) {
    free(raw); pthread_mutex_unlock(&strip_cut_mx); return 0;
  }
  // (cut a few bands at a time: never the whole strip's pixels; a progressive JPEG's coefficients
  //  kept compressed, ~a quarter of a byte a pixel, image.c)
  if (!heap_room((size_t)iw * ih / 2 + (12u << 20))) {
    free(raw); pthread_mutex_unlock(&strip_cut_mx); *err = "Not enough memory for this strip"; return 0;
  }
  // (the bands as the page measured them, in the file's own rows)
  int br = total > 0 ? (int)(((long long)rows * ih + total - 1) / total) : rows;
  if (br < 16) br = 16;
  Strip s;
  memset(&s, 0, sizeof s);
  snprintf(s.url, sizeof s.url, "%s", url);
  s.nb = (ih + br - 1) / br;
  s.jpg = calloc(s.nb, sizeof *s.jpg);
  s.len = calloc(s.nb, sizeof *s.len);
  uint64_t cut0 = sceKernelGetProcessTimeWide();
  int got = s.jpg && s.len ? lv_decode_bands(raw, rn, br, W, strip_band, &s) : -1;
  free(raw);
  {
    float ms = (sceKernelGetProcessTimeWide() - cut0) / 1000.0f;
    unsigned kb = (unsigned)(lv_jpeg_store_peak() >> 10);
    strip_stats.cuts++; strip_stats.ms += ms; if (ms > strip_stats.ms_max) strip_stats.ms_max = ms;
    if (kb > strip_stats.store_kb) strip_stats.store_kb = kb;
  }
  LOG("strip %s: %dx%d, %d bands of %d rows -> %d (coefficients held %u KB)\n", url, iw, ih, s.nb, br, got, strip_stats.store_kb);
  if (got <= 0) { strip_free(&s); pthread_mutex_unlock(&strip_cut_mx); *err = "This strip couldn't be read"; return 0; }
  pthread_mutex_lock(&strip_mx);
  strip_free(&strips[strip_next]);
  strips[strip_next] = s;
  strip_next ^= 1;
  pthread_mutex_unlock(&strip_mx);
  pthread_mutex_unlock(&strip_cut_mx);
  return strip_copy(url, k, b, n) > 0;
}
// ----- strips whose page doesn't say how big they are: the first few kilobytes of each say it, four at a time. So they're
//       cut too: a strip of 1440 x 10000 as one page was too small to read, or more than the memory has -----
typedef struct { uint8_t b[6144]; size_t n; } Head;
static int head_begins(void *u, int64_t at, int64_t all, int part, const char *url) { (void)u; (void)all; (void)part; (void)url; return at == 0; }
static int head_comes(void *u, const uint8_t *b, size_t n) {
  Head *h = u;
  const size_t room = sizeof h->b - h->n, k = n < room ? n : room;
  memcpy(h->b + h->n, b, k); h->n += k;
  return n <= room; // (more than was asked for: the site sends whole files only, that's enough of it)
}
static int mg_strips(char ***urls, int n, volatile int *off) { // (how many pages there are then)
  enum { AT_ONCE = 4, MOST = 400 };
  for (int k = 0; k < n; k++) if (strchr((*urls)[k], '#')) return n; // (it said so)
  if (n < 1 || n > MOST) return n;
  int (*size)[2] = calloc((size_t)n, sizeof *size), at[AT_ONCE], next = 0, out = 0;
  Head *h = calloc(AT_ONCE, sizeof *h);
  LvMany *m = size && h ? lv_many_new(AT_ONCE) : NULL;
  LvFlow f[AT_ONCE];
  for (int i = 0; i < AT_ONCE; i++) at[i] = -1;
  const uint64_t t0 = sceKernelGetProcessTimeWide();
  while (m && worker_run && !(off && *off) && (next < n || out) && sceKernelGetProcessTimeWide() - t0 < 8000000) {
    for (int i = 0; i < AT_ONCE && next < n; i++) {
      if (at[i] >= 0 || !lv_many_room(m)) continue;
      h[i].n = 0; f[i] = (LvFlow){head_begins, head_comes, &h[i], NULL};
      if (lv_many_flow(m, (*urls)[next], NULL, 0, sizeof h->b, &f[i], NULL, &h[i])) { at[i] = next; out++; }
      next++;
    }
    LvGot g;
    if (!lv_many_next(m, 50, &g)) continue;
    const int i = (int)((Head *)g.tag - h);
    free(g.b);
    if (at[i] < 0) continue;
    if (!lv_image_size(h[i].b, h[i].n, &size[at[i]][0], &size[at[i]][1])) size[at[i]][0] = size[at[i]][1] = 0;
    at[i] = -1; out--;
  }
  lv_many_free(m);
  if (m) n = lv_strips_cut(urls, n, (const int (*)[2])size);
  free(h); free(size);
  return n;
}

// A page's file, here and now. E-Hentai: the picture page first, for the picture's address; a picture server
// that doesn't answer: the page again, asking for another server (its "reload"), twice at most.
// Stops as soon as *off is 1.
static int mg_fetch_page(LvHttp *h, int src, const char *url, volatile int *off, uint8_t **b, size_t *n, const char **err) {
  *b = NULL; *n = 0;
  {
    char base[640];
    int bk, brows, btot;
    if (lv_band_of(url, base, sizeof base, &bk, &brows, &btot)) return mg_fetch_band(h, base, bk, brows, btot, off, b, n, err);
  }
  if (src != MS_EHENTAI) {
    if (mg_get(h, url, b, n, 16u << 20, off, err) == 200) return 1;
    // (a gallery site's page that isn't the kind its thumbnail was: the others tried)
    if (LV_MSRC[src].family != MF_GALLERY || (off && *off)) return 0;
    static const char *const EXT[] = {"webp", "jpg", "png", "gif"};
    char alt[700];
    const char *dot = strrchr(url, '.');
    if (!dot) return 0;
    for (int k = 0; k < 4 && !(off && *off); k++) {
      if (!strcmp(dot + 1, EXT[k])) continue;
      free(*b); *b = NULL;
      snprintf(alt, sizeof alt, "%.*s.%s", (int)(dot - url), url, EXT[k]);
      if (mg_get(h, alt, b, n, 16u << 20, off, err) == 200) return 1;
    }
    return 0;
  }
  char img[600], page_url[700];
  snprintf(page_url, sizeof page_url, "%s", url);
  for (int attempt = 0; attempt < 3 && !(off && *off); attempt++) {
    img[0] = 0;
    char nl[64] = "";
    if (mg_get(h, page_url, b, n, 1u << 20, off, err) == 200) { lv_eh_parse_page((char *)*b, img, sizeof img); lv_eh_parse_reload((char *)*b, nl, sizeof nl); }
    free(*b); *b = NULL;
    if (img[0] && mg_get(h, img, b, n, 16u << 20, off, err) == 200) return 1;
    free(*b); *b = NULL;
    if (!nl[0]) break;
    snprintf(page_url, sizeof page_url, "%s%snl=%s", url, strchr(url, '?') ? "&" : "?", nl);
  }
  return 0;
}

// ---------- the pages being read ----------
enum { PG_WANTS = 16, PG_FILES = 28, PG_AT_ONCE = 3, PG_MAKERS = 2, PG_OUT = 2, PG_CARD = -1 }; // (PG_CARD: src of a page that's in the vault)
#define PG_ROOM (24u << 20)    // (of files kept)
#define PG_BIGGEST (16u << 20) // (one of them)
typedef struct {
  int page, how, seq; // (the asker's own: which, read which way (rd_how), of which reading)
  int src, pic;       // (pic: made into a picture; else only its file, for when it's turned to)
  int w, h, fine;     // (fine, its ask's number: made as big as w x h; 0: as big as it's shown, rd_box)
  int had;            // (that picture's been taken)
  char url[600];      // (PG_CARD: none; page is its item, seq the vault's vgen)
} PgWant;
static int lc_file(const PgWant *w, uint8_t **b, size_t *n); // (its file, read here and now: reader.c)
typedef struct { PgWant of; LvPixels px; int own; char err[120]; } PgDone; // (px.rgba NULL: it couldn't be had, err says why. own: how wide the file's own picture is)
enum { PF_NONE, PF_COMING, PF_HERE, PF_BAD, PF_LEFT }; // (left: not wanted any more, but its picture's still being made)
typedef struct {
  char url[600];
  int state, src;
  uint8_t *b;
  size_t n, cap, all;     // (all: how big it will be, 0 not known)
  int users;              // (pictures being made of it now: it stays where it is)
  unsigned used;          // (wanted last: pg_turn then)
  int ahead, told;        // (couldn't be had: while it was only a page to come; the asker knows)
  char err[96];
  // the fetching thread's:
  uint64_t since, came;   // (asked for at; a bad one: not again before. How fast it comes: from came on,
  size_t from;            //  when this much of it was here; 0: its first tenth of a second)
  int rank, held, flows;  // (its place in the list; waits for the page shown; it can be read from its top down as it comes: -1 not known)
  int asks, tries, broke; // (E-Hentai: its page is asked, not its picture; other servers asked for; how often it broke off)
  int had, kind;          // (a gallery's: the endings tried, a bit each; the one being tried)
  size_t skip;            // (a site that sends it from its start again: what's here of it already)
  char at[760], nl[64];
  LvFlow flow;
} PgFile;
static PgFile pg_file[PG_FILES];
static PgWant pg_list[PG_WANTS];
static int pg_n, pg_shown; // (the first pg_shown of them are waited for on the screen)
static unsigned pg_turn;
static struct { PgWant w; int on, cuts; volatile int off; } pg_making[PG_MAKERS]; // (cuts: a strip isn't cut yet, it's fetched and cut first)
static PgDone pg_out[PG_OUT];
static volatile int pg_nout;
static pthread_mutex_t pgmx = PTHREAD_MUTEX_INITIALIZER; // (all of the above; held for moments only: no file, no connection, no picture under it)
static pthread_cond_t pgcv = PTHREAD_COND_INITIALIZER;
static volatile int pg_waited; // (the page shown is still coming: a save gives way)
static int pg_threads;

static int pg_is_band(const char *url) { char b[700]; int k, r, t; return lv_band_of(url, b, sizeof b, &k, &r, &t); }
static int pg_same(const PgWant *a, const PgWant *b) { return a->page == b->page && a->how == b->how && a->seq == b->seq && a->fine == b->fine && a->src == b->src && !strcmp(a->url, b->url); }
static int pg_rank(const char *url) { for (int k = 0; k < pg_n; k++) if (!strcmp(pg_list[k].url, url)) return k; return -1; }
static PgFile *pf_find(const char *url) { for (int k = 0; k < PG_FILES; k++) if (pg_file[k].state != PF_NONE && pg_file[k].state != PF_LEFT && !strcmp(pg_file[k].url, url)) return &pg_file[k]; return NULL; }
static void pf_clear(PgFile *f) { free(f->b); memset(f, 0, sizeof *f); }
static void pf_unuse(PgFile *f) { // (its picture's made)
  if (--f->users) return;
  if (f->state == PF_LEFT) pf_clear(f);
  else if (f->state == PF_BAD) { free(f->b); f->b = NULL; f->n = 0; }
}
// (one that's not in the list and that nobody uses, the one wanted longest ago)
static PgFile *pf_oldest(int here) {
  PgFile *o = NULL;
  for (int k = 0; k < PG_FILES; k++) { PgFile *f = &pg_file[k]; if ((f->state == PF_HERE || (!here && f->state == PF_BAD)) && !f->users && pg_rank(f->url) < 0 && (!o || (int)(f->used - o->used) < 0)) o = f; }
  return o;
}
static PgFile *pf_slot(void) {
  for (int k = 0; k < PG_FILES; k++) if (pg_file[k].state == PF_NONE) return &pg_file[k];
  PgFile *f = pf_oldest(0);
  if (f) pf_clear(f);
  return f;
}
static void pf_room(size_t room) {
  size_t all = 0;
  for (int k = 0; k < PG_FILES; k++) all += pg_file[k].b ? pg_file[k].cap : 0;
  for (PgFile *f; all > room && (f = pf_oldest(1));) { all -= f->cap; pf_clear(f); }
}

// ----- the files -----
static const char *const PG_END[] = {"webp", "jpg", "png", "gif"};
static int pg_end = -1, pg_ends; // (a gallery's page that isn't the kind its thumbnail was: what it was then, and how many in a row)
static int pg_begins(void *u, int64_t at, int64_t all, int part, const char *url) {
  PgFile *f = u;
  (void)part; (void)url;
  if (all > (int64_t)PG_BIGGEST || at > (int64_t)f->n || (f->b && f->all && all > 0 && (size_t)all != f->all)) return 0; // (or another file by now)
  f->skip = f->n - (size_t)at;
  f->came = 0; f->from = 0;
  if (f->b) return 1;
  const size_t cap = all > 0 ? (size_t)all : 512u << 10;
  uint8_t *b = malloc(cap + 1);
  pthread_mutex_lock(&pgmx);
  f->b = b; f->cap = cap; f->all = all > 0 ? (size_t)all : 0;
  pthread_mutex_unlock(&pgmx);
  return b != NULL;
}
static int pg_comes(void *u, const uint8_t *b, size_t n) {
  PgFile *f = u;
  const size_t no = n < f->skip ? n : f->skip;
  f->skip -= no; b += no; n -= no;
  if (!n) return 1;
  if (f->n + n > f->cap) { // (how big it is wasn't said: it grows. Nobody reads that one before it's whole)
    size_t cap = f->cap * 2;
    while (cap < f->n + n) cap *= 2;
    uint8_t *nb = f->all || cap > PG_BIGGEST ? NULL : realloc(f->b, cap + 1);
    if (!nb) return 0;
    pthread_mutex_lock(&pgmx);
    f->b = nb; f->cap = cap;
    pthread_mutex_unlock(&pgmx);
  }
  memcpy(f->b + f->n, b, n);
  const size_t had = f->n;
  const uint64_t t = sceKernelGetProcessTimeWide();
  if (!f->came) f->came = t;
  else if (!f->from && t - f->came > 100000) { f->came = t; f->from = had + n; } // (what was waiting in the connection's window came at once)
  const int flows = f->flows < 0 && f->all ? lv_jpeg_flows(f->b, had + n) : f->flows;
  pthread_mutex_lock(&pgmx);
  f->n = had + n; f->flows = flows;
  if (f->users || (f->flows > 0 && f->rank < pg_shown)) pthread_cond_broadcast(&pgcv);
  pthread_mutex_unlock(&pgmx);
  return 1;
}
static const LvReq PG_ASK = {.headers = MG_UA};
static int pg_ask(LvMany *m, PgFile *f) { return f->asks ? lv_many_req(m, f->at, NULL, &PG_ASK, NULL, 1u << 20, NULL, f) : lv_many_flow(m, f->at, NULL, (int64_t)f->n, 0, &f->flow, NULL, f); }
// The next address to try for it: 0, there's none left
static int pg_address(PgFile *f) {
  const char *dot = strrchr(f->url, '.');
  if (LV_MSRC[f->src].family != MF_GALLERY || !dot) { if (f->had) return 0; f->had = 1; snprintf(f->at, sizeof f->at, "%s", f->url); return 1; }
  int said = 4;
  for (int k = 0; k < 4; k++) if (!strcmp(dot + 1, PG_END[k])) said = k;
  const int sure = pg_ends > 1, at[6] = {sure ? pg_end : said, sure ? said : pg_end, 0, 1, 2, 3};
  for (int i = 0; i < 6; i++) {
    const int k = at[i];
    if (k < 0 || f->had >> k & 1) continue;
    f->had |= 1 << k; f->kind = k == said ? -1 : k;
    if (k == said) snprintf(f->at, sizeof f->at, "%s", f->url); else snprintf(f->at, sizeof f->at, "%.*s.%s", (int)(dot - f->url), f->url, PG_END[k]);
    return 1;
  }
  return 0;
}
static void pg_lost(PgFile *f, const char *err, int wait) {
  pthread_mutex_lock(&pgmx);
  f->state = PF_BAD; f->told = 0; f->ahead = 1;
  for (int k = 0; k < pg_n; k++) if (pg_list[k].pic && !strcmp(pg_list[k].url, f->url)) f->ahead = 0;
  f->since = sceKernelGetProcessTimeWide() + (uint64_t)(wait > 2 ? wait : 2) * 1000000 + 500000;
  snprintf(f->err, sizeof f->err, "%s", err && err[0] ? err : "This page couldn't be loaded");
  if (!f->users) { free(f->b); f->b = NULL; f->n = 0; }
  pthread_cond_broadcast(&pgcv);
  pthread_mutex_unlock(&pgmx);
}
// (from its start again, of another address: what came of it so far is no use. The one to go on with: not one that's being
//  read, that one's left to who reads it; or NULL)
static PgFile *pf_anew(PgFile *f) {
  pthread_mutex_lock(&pgmx);
  PgFile *to = f;
  if (f->users) {
    f->state = PF_LEFT;
    if ((to = pf_slot())) { *to = *f; to->users = 0; to->flow.u = to; to->state = PF_COMING; }
    pthread_cond_broadcast(&pgcv);
  } else free(f->b);
  if (to) { to->b = NULL; to->n = to->cap = to->all = 0; to->flows = -1; }
  pthread_mutex_unlock(&pgmx);
  return to;
}
// (one of them is over)
static void pg_got(LvMany *m, PgFile *f, LvGot *g) {
  const int family = LV_MSRC[f->src].family, ok = g->st == 200 || g->st == 206;
  if (f->asks) { // (E-Hentai's page: where its picture is)
    char img[600] = "";
    f->nl[0] = 0;
    if (ok && g->b) { lv_eh_parse_page((char *)g->b, img, sizeof img); lv_eh_parse_reload((char *)g->b, f->nl, sizeof f->nl); }
    if (img[0]) { f->asks = 0; snprintf(f->at, sizeof f->at, "%s", img); if (pg_ask(m, f)) return; }
  } else if (ok && f->n && (!f->all || f->n == f->all)) {
    f->b[f->n] = 0;
    if (family == MF_GALLERY) { if (f->kind < 0) pg_ends = 0; else if (f->kind == pg_end) pg_ends++; else { pg_end = f->kind; pg_ends = 1; } }
    if (!f->held) load_took(LD_COMIC, f->since);
    pthread_mutex_lock(&pgmx);
    f->all = f->n; f->state = PF_HERE;
    pf_room(PG_ROOM);
    pthread_cond_broadcast(&pgcv);
    pthread_mutex_unlock(&pgmx);
    return;
  } else if (f->n && (ok || g->again) && f->broke++ < 3 && pg_ask(m, f)) return; // (broken off: on from where it stopped)
  if (family == MF_EHENTAI && f->nl[0] && f->tries < 2) { // (its picture's server doesn't answer: another one's asked for)
    if (!(f = pf_anew(f))) return;
    f->tries++; f->asks = 1;
    snprintf(f->at, sizeof f->at, "%s%snl=%s", f->url, strchr(f->url, '?') ? "&" : "?", f->nl);
    if (pg_ask(m, f)) return;
  } else if (family == MF_GALLERY && g->st >= 400 && g->st < 500 && g->st != 429) {
    if (!(f = pf_anew(f))) return;
    if (pg_address(f) && pg_ask(m, f)) return;
  }
  pg_lost(f, g->err, g->wait);
}
// (a file that's all but here: within a third of a second, as fast as it's been coming)
static int pg_nearly(const PgFile *f, uint64_t t) {
  return f->all && !f->asks && (f->n > f->all / 8 * 7 || (f->from && t - f->came > 100000 && (double)(f->all - f->n) * (t - f->came) < 330000.0 * (f->n - f->from)));
}
static void *pg_fetch_main(void *arg) {
  (void)arg;
  pin_to_core(2);
  LvMany *m = lv_many_new(PG_AT_ONCE);
  while (m && worker_run) {
    PgFile *off[PG_AT_ONCE + 1], *go = NULL;
    int noff = 0, on = 0, far = 0, shown = 0, first = 0, wait = 60; // (far: how many aren't nearly here. first: the page shown has all of the Wi-Fi. wait: how many seconds, with nothing to do)
    const int room = lv_many_room(m);
    pthread_mutex_lock(&pgmx);
    const uint64_t t = sceKernelGetProcessTimeWide();
    for (int k = 0; k < PG_FILES; k++) {
      PgFile *f = &pg_file[k];
      if (f->state != PF_COMING) continue;
      f->rank = pg_rank(f->url);
      if (f->rank < 0) { f->state = PF_LEFT; off[noff++] = f; } // (turned past)
      else { const int n = !pg_nearly(f, t); on++; far += n; if (f->rank < pg_shown) { shown = 1; first |= n; } }
    }
    for (int k = 0; k < pg_n && !go; k++) { // (the next to be asked for)
      const PgWant *w = &pg_list[k];
      PgFile *f = pf_find(w->url);
      if (w->src < 0 || (f && f->state != PF_BAD) || pg_is_band(w->url)) continue;
      if (f && t < f->since && !(w->pic && f->ahead)) { const int s = (int)((f->since - t) / 1000000) + 1; if (s < wait) wait = s; continue; }
      if (k >= pg_shown && (first || far > 1)) break; // (one more would only make those before it come later; even held it takes some of the Wi-Fi)
      if (k >= pg_shown && !heap_room(32u << 20)) { wait = 2; continue; } // (memory short: none fetched ahead only to be thrown away)
      if (on >= (LV_MSRC[w->src].family == MF_EHENTAI ? 2 : PG_AT_ONCE)) { // (no room: the page shown takes the place of the last of those to come)
        PgFile *last = NULL;
        for (int i = 0; i < PG_FILES; i++) if (pg_file[i].state == PF_COMING && (!last || pg_file[i].rank > last->rank)) last = &pg_file[i];
        if (k < pg_shown && last && last->rank >= pg_shown) { last->state = PF_LEFT; off[noff++] = last; }
        break;
      }
      if (room < 1) break;
      if (f) pf_clear(f); else if (!(f = pf_slot())) break;
      snprintf(f->url, sizeof f->url, "%s", w->url);
      f->src = w->src; f->used = pg_turn; f->since = t; f->rank = k; f->flows = -1; f->kind = -1;
      f->flow = (LvFlow){pg_begins, pg_comes, f, NULL};
      f->state = PF_COMING;
      go = f;
      shown |= k < pg_shown;
    }
    if (noff) pthread_cond_broadcast(&pgcv);
    flag_set(pg_waited, shown);
    const int first_behind = pg_shown;
    if (!on && !go && !noff) { // (nothing to do. Nothing read for a minute: the files kept go too)
      struct timespec until;
      clock_gettime(CLOCK_REALTIME, &until); until.tv_sec += wait;
      const unsigned was = pg_turn;
      if (pthread_cond_timedwait(&pgcv, &pgmx, &until) != 0 && !pg_n && was == pg_turn) pf_room(0);
      pthread_mutex_unlock(&pgmx);
      continue;
    }
    pthread_mutex_unlock(&pgmx);
    for (int k = 0; k < noff; k++) lv_many_stop(m, off[k]);
    if (noff) { pthread_mutex_lock(&pgmx); for (int k = 0; k < noff; k++) if (!off[k]->users) pf_clear(off[k]); pthread_mutex_unlock(&pgmx); }
    if (go) {
      go->asks = LV_MSRC[go->src].family == MF_EHENTAI;
      if (!pg_address(go) || !pg_ask(m, go)) pg_lost(go, NULL, 0);
    }
    // (while the page shown comes, those to come wait: it gets all of the Wi-Fi. They're asked for already, so they go on at once)
    for (int k = 0; k < PG_FILES; k++) if (pg_file[k].state == PF_COMING && !pg_file[k].asks) { const int h = shown && pg_file[k].rank >= first_behind; if (h) pg_file[k].held = 1; lv_many_hold(m, &pg_file[k], h); }
    LvGot g;
    if (lv_many_next(m, go || noff ? 0 : 16, &g)) { if (g.tag) pg_got(m, g.tag, &g); free(g.b); }
  }
  lv_many_free(m);
  return NULL;
}

// ----- the pictures -----
// (pgmx held: the next one to be made, its place in the list, and its file unless it's a strip's; -1, none for now)
static int pg_next(int me, PgFile **file) {
  for (int k = 0; k < pg_n; k++) {
    const PgWant *w = &pg_list[k];
    int on = !w->pic || w->had, cuts = 0;
    for (int i = 0; i < PG_MAKERS; i++) if (i != me && pg_making[i].on) { on |= pg_same(&pg_making[i].w, w); cuts |= pg_making[i].cuts; }
    for (int i = 0; i < pg_nout; i++) on |= pg_same(&pg_out[i].of, w);
    if (on) continue;
    *file = NULL;
    if (w->src < 0) return k;
    PgFile *f = *file = pf_find(w->url);
    if (f && (f->state == PF_HERE || (f->state == PF_BAD && !f->told && !f->ahead))) return k;
    if (f && f->state == PF_COMING && k < pg_shown && f->flows > 0) return k; // (as it comes)
    char base[700];
    int b, rows, all;
    if (!f && lv_band_of(w->url, base, sizeof base, &b, &rows, &all)) { // (one strip cut at a time: a second thread would only wait for that)
      const int cut = strip_has(base);
      if (!cut && cuts) continue;
      pg_making[me].cuts = !cut;
      return k;
    }
  }
  return -1;
}
// (LvComing: there's more of a file, or there won't be. Turned past while it was still coming: made later, once it's
//  here, so that this thread is free for the page shown now)
static size_t pg_more(void *u, size_t have) {
  PgFile *f = u;
  pthread_mutex_lock(&pgmx);
  while (worker_run && f->state == PF_COMING && f->n <= have && (unsigned)pg_rank(f->url) < (unsigned)pg_shown) pthread_cond_wait(&pgcv, &pgmx);
  const size_t n = f->state == PF_COMING || f->state == PF_HERE ? f->n : 0;
  pthread_mutex_unlock(&pgmx);
  return n > have ? n : 0;
}
static void pg_make(const PgWant *w, const uint8_t *b, size_t n, const LvComing *as, PgDone *d) {
  // (as big as it's shown, however it's read: rd_box; or as big as asked for, zoomed in)
  int iw = 0, ih = 0, bw = w->w, bh = w->h;
  const float tall = lv_image_size(b, n, &iw, &ih) && iw > 0 ? (float)ih / iw : 0;
  d->own = iw;
  if (!w->fine) rd_box(w->how, tall, &bw, &bh);
  if (!heap_room((size_t)bw * bh * 8)) { bw = bw < W ? bw : W; bh = bh < H ? bh : H; } // (keeping the heap under 95%)
  if ((as ? lv_decode_coming(as, bw, bh, &d->px) : lv_decode(b, n, bw, bh, &d->px)) != 0) d->px.rgba = NULL;
}
static void *pg_make_main(void *arg) {
  const int me = (int)(intptr_t)arg;
  pin_to_core(1 + me);
  LvHttp *h = NULL; // (the strips': fetched and cut in one go)
  pthread_mutex_lock(&pgmx);
  while (worker_run) {
    PgFile *f = NULL;
    pg_making[me].cuts = 0;
    const int k = pg_nout < PG_OUT ? pg_next(me, &f) : -1;
    if (k < 0) { pthread_cond_wait(&pgcv, &pgmx); continue; }
    PgDone d;
    memset(&d, 0, sizeof d);
    d.of = pg_list[k];
    if (f && f->state == PF_BAD) { f->told = 1; snprintf(d.err, sizeof d.err, "%s", f->err); pg_out[pg_nout] = d; flag_set(pg_nout, pg_nout + 1); continue; }
    pg_making[me].w = d.of; pg_making[me].on = 1; pg_making[me].off = 0;
    if (f) f->users++;
    const LvComing as = f ? (LvComing){f->b, f->all, pg_more, f} : (LvComing){0};
    const int comes = f && f->state == PF_COMING;
    const size_t n = f ? f->n : 0;
    pthread_mutex_unlock(&pgmx);
    const char *err = NULL;
    if (f) pg_make(&d.of, f->b, n, comes ? &as : NULL, &d);
    else if (d.of.src < 0) {
      uint8_t *b = NULL;
      size_t len = 0;
      if (lc_file(&d.of, &b, &len)) pg_make(&d.of, b, len, NULL, &d);
      free(b);
    } else {
      char base[700];
      int band, rows, all;
      uint8_t *b = NULL;
      size_t len = 0;
      if (!h) h = lv_http_new();
      if (h && lv_band_of(d.of.url, base, sizeof base, &band, &rows, &all) && mg_fetch_band(h, base, band, rows, all, &pg_making[me].off, &b, &len, &err)) pg_make(&d.of, b, len, NULL, &d);
      free(b);
    }
    pthread_mutex_lock(&pgmx);
    pg_making[me].on = pg_making[me].cuts = 0;
    int left = 0;
    if (f) {
      left = f->state == PF_LEFT || (!d.px.rgba && f->state == PF_COMING);
      if (!d.px.rgba && f->state == PF_HERE) { // (it's no picture: fetched again, should it be asked for again)
        f->state = PF_BAD; f->err[0] = 0; f->since = sceKernelGetProcessTimeWide() + 2500000;
      }
      if (f->state == PF_BAD) { f->told = 1; snprintf(d.err, sizeof d.err, "%s", f->err); }
      pf_unuse(f);
    }
    if (!d.px.rgba && !d.err[0]) snprintf(d.err, sizeof d.err, "%s", err && err[0] ? err : "This page couldn't be loaded");
    pthread_cond_broadcast(&pgcv); // (a file nobody uses now; a strip that's cut)
    int on = 0;
    for (;;) { // (still wanted? Handed over, once there's room)
      on = 0;
      for (int i = 0; i < pg_n; i++) on |= pg_list[i].pic && !pg_list[i].had && pg_same(&pg_list[i], &d.of);
      if (!on || left || pg_nout < PG_OUT || !worker_run) break;
      pthread_cond_wait(&pgcv, &pgmx);
    }
    if (on && !left && worker_run) { pg_out[pg_nout] = d; flag_set(pg_nout, pg_nout + 1); }
    else free(d.px.rgba);
  }
  pthread_mutex_unlock(&pgmx);
  lv_http_free(h);
  return NULL;
}

// ----- the drawing thread's side -----
// Which pages are kept, from the one shown: those around it, the nearest on the way it's read first (dir: +1, -1. A strip
// still shows the foot of the one before; two side by side: the next two as well)
#define PG_KEPT 7
static const signed char *pg_around(int two, int dir) {
  static const signed char AT[2][2][PG_KEPT] = {{{0, 1, 2, -1, 3, -2, 4}, {0, -1, -2, 1, -3, 2, -4}}, {{0, 1, 2, 3, -1, -2, 4}, {0, 1, -1, -2, 2, 3, -3}}};
  return AT[two != 0][dir < 0];
}
static int pg_kept(int how, float tall) { // (as many as fit in some megabytes)
  int w, h;
  rd_box(how, tall > 0 ? tall : 1.45f, &w, &h);
  const int kb = w * h / 256;
  return kb < 1500 && !lean() ? PG_KEPT : kb < 3000 && !lean() ? 5 : 4;
}
static int pg_taken; // (the drawing thread's: one was handed over since the list was last said)
// What's wanted now, the most urgent first, the first `shown` of them on the screen this moment. One that was handed over and is
// still in the list couldn't be kept (no memory for its texture just then): it's made again
static void pg_want(const PgWant *w, int n, int shown) {
  static PgWant was[PG_WANTS];
  static int nwas, swas;
  if (!pg_taken && n == nwas && shown == swas && (!n || !memcmp(w, was, (size_t)n * sizeof *w))) return; // (nothing new: no lock)
  pg_taken = 0;
  if (n) memcpy(was, w, (size_t)n * sizeof *w);
  nwas = n; swas = shown;
  if (n && pg_threads < 1 + PG_MAKERS) {
    pthread_attr_t at;
    pthread_t t;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 512 * 1024); // (they decode pages)
    while (pg_threads < 1 + PG_MAKERS && pthread_create(&t, &at, pg_threads ? pg_make_main : pg_fetch_main, (void *)(intptr_t)(pg_threads - 1)) == 0) { pthread_detach(t); pg_threads++; }
    pthread_attr_destroy(&at);
    if (pg_threads < 1 + PG_MAKERS) nwas = -1; // (the memory's short for a moment: tried again next time)
  }
  pthread_mutex_lock(&pgmx);
  if (n) memcpy(pg_list, w, (size_t)n * sizeof *w);
  pg_n = n; pg_shown = shown; pg_turn++;
  if (!n) while (pg_nout) { free(pg_out[pg_nout - 1].px.rgba); flag_set(pg_nout, pg_nout - 1); } // (nobody's to take them)
  for (int k = 0; k < PG_FILES; k++) if (pg_file[k].state != PF_NONE && pg_rank(pg_file[k].url) >= 0) pg_file[k].used = pg_turn;
  for (int i = 0; i < PG_MAKERS; i++) { // (a strip being fetched for a page turned past: let go of, unless another of its pages is wanted)
    if (!pg_making[i].on) continue;
    char a[700], b[700];
    int k_, r_, t_, on = 0;
    if (!lv_band_of(pg_making[i].w.url, a, sizeof a, &k_, &r_, &t_)) continue;
    for (int k = 0; k < n && !on; k++) on = lv_band_of(w[k].url, b, sizeof b, &k_, &r_, &t_) && !strcmp(a, b);
    flag_set(pg_making[i].off, !on);
  }
  pthread_cond_broadcast(&pgcv);
  pthread_mutex_unlock(&pgmx);
}
// The next picture that's made (or couldn't be), the one shown first: 1. Those nobody wants any more are let go of
static int pg_take(PgDone *d) {
  if (!flag_get(pg_nout) || !lock_now(&pgmx)) return 0; // (none: no lock)
  int best = -1, at = PG_WANTS;
  for (int i = 0; i < pg_nout; i++) {
    int k = 0;
    while (k < pg_n && !(pg_list[k].pic && !pg_list[k].had && pg_same(&pg_list[k], &pg_out[i].of))) k++;
    if (k < pg_n) { if (k < at) { at = k; best = i; } continue; }
    free(pg_out[i].px.rgba);
    pg_out[i--] = pg_out[pg_nout - 1]; flag_set(pg_nout, pg_nout - 1);
  }
  if (best >= 0) { *d = pg_out[best]; pg_out[best] = pg_out[pg_nout - 1]; flag_set(pg_nout, pg_nout - 1); pg_list[at].had = 1; pg_taken = 1; }
  pthread_cond_broadcast(&pgcv);
  pthread_mutex_unlock(&pgmx);
  return best >= 0;
}
// (memory's short: the files kept, but for those wanted now. Never a wait for it)
static void pg_shed(void) { if (lock_now(&pgmx)) { pf_room(0); pthread_mutex_unlock(&pgmx); } }
