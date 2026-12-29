// Manga: the covers of a source (MangaDex or E-Hentai), a book's page (its chapters), and the reader.
// Opened from the Manga tab of the sites window. Its lists, chapters and lists of pages come on one worker thread,
// newest wish first, the covers from app/netpics.c, the pages from comic_pages.c; the screen shows a spinner
// meanwhile. Covers are decoded to exactly a card's size, pages to exactly the screen's (twice that only when
// zoomed in). Compiled inside main.c, after vbrowse.c.

#define MG_CW 148
#define MG_CH 210
#define MG_PAD 14 // (the first row's ring clear of the header)
#define MG_BIG_W 196 // (a book's own page: its cover there)
#define MG_BIG_H 278
#define MG_MAX 900  // (books in a list)
static Tray mg_tray = {.fewer = 1};
static PicRef mg_cov[MG_MAX + 1]; // (each book's cover, there)
static int mg_moved;              // (how many books were put in at the front of the list since it began)
static unsigned mg_book_at, mg_big_at, mg_ch_at; // (a book opened, its big cover come, its chapters come: when)
static int mg_big_none; // (its big cover couldn't be had)

static const char *MD_ORDER[3] = {"Popular", "Latest", "New"};

static struct {
  int src, order;
  char query[128];
  LvBook *books;
  int nbooks, total, more, loading;
  char lerr[120], err[120]; // (the list's trouble; the book's, or its pages')
  int sel;
  float scroll;
  signed char *cstate; // per book, its cover: 0, 1 asked, 2 here, 3 failed
  // the book open
  int book;
  LvChapter *ch;
  int nch, ch_loading, ch_sel;
  float ch_scroll;
  vita2d_texture *big_cover;
  // the reader
  int chapter;          // (MangaDex: which; E-Hentai: 0)
  char **pages;         // their addresses (E-Hentai: the picture pages', looked at as they're read)
  int npages, pages_total, pages_loading, gallery_p;
  char list_url[600], small[8]; // (where that list came from; a gallery's: how its small pictures' addresses end)
  int page;
  vita2d_texture *ptex[PG_KEPT]; // the page shown, and those around it: mg_place
  int ptex_page[PG_KEPT], ptex_how[PG_KEPT]; // (whose, and made for which way of reading: rd_how)
  struct { float tall; short w; } *pinfo; // each page's height over its width, and its own width, once seen (0 till then)
  float tall;           // (the last tall one's shape: a guess at those not seen yet)
} mg = {.book = -1};
static int nmsources(void) { return MS_N; }
static const char *msource_name(int k) { return k >= 0 && k < MS_N ? LV_MSRC[k].name : ""; }
static const char *msource_icon(int k) { return k >= 0 && k < MS_N ? LV_MSRC[k].icon : NULL; }
static const char *msource_about(int k) { return k >= 0 && k < MS_N ? LV_MSRC[k].about : ""; }
static int msource_kind(int k) { return k >= 0 && k < MS_N ? LV_MSRC[k].kind : MK_MANGA; } // (its label on its tile)
// (a source whose books have chapters to choose from: MangaDex, the webtoon sites; the others are
//  read straight through, one gallery each)
static int mg_chapters(int src) { return src == MS_MANGADEX || (LV_MSRC[src].family == MF_SERIES && !LV_MSRC[src].single); }
static int mg_src_now(void) { return mg.src; }

// ---------- the worker ----------
enum { MJ_NONE, MJ_LIST, MJ_COVER, MJ_BIGCOVER, MJ_CHAPTERS, MJ_PAGES, MJ_AHEAD, MJ_PCOVER, MJ_LOW }; // (ahead: a list of pages before it's needed, mg_lists; low: a page's small picture)
#define PC_W 100 // (the Continue row's covers)
#define PC_H 142
// (moved: mg_moved when a, the book, was right; seq: which reading it's for)
typedef struct { int kind, a, b, gen, src, moved, seq; char url[600]; } MJob;
static MJob mjobs[32], mcov[32]; // (mcov: the covers, app/netpics.c's to fetch)
static volatile int nmjobs, nmcov; // (looked at without the lock: whether there's anything)
static volatile int mg_gen = 1;
static pthread_mutex_t mgmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t mgcv = PTHREAD_COND_INITIALIZER;
static int mg_thread_on;
typedef struct { int kind, a, b, gen, moved, seq; LvPixels px; LvBook *books; int n, total, left; LvChapter *ch; char **urls; char err[120]; } MDone; // (left: of a list, whether some of its books were left out)
enum { MDONE = 24 };
static MDone mdone[MDONE];
static volatile int nmdone;
static const NetPics mg_pics;
static int mg_on_kind; // (what kind of job is being done; under mgmx, as the two lists)
static volatile int mg_off; // (that one isn't wanted any more: it stops at once, and the next begins)
static int mg_shown; // (a page of what's being read has been there)
static int mg_seq; // (a new one for each chapter opened: a page still on its way from the last isn't taken for this one's)

static int mg_is_cover(int kind) { return kind == MJ_COVER || kind == MJ_BIGCOVER || kind == MJ_PCOVER || kind == MJ_LOW; }
static MJob *mg_put(int kind, int a, int b, const char *url) { // (mgmx held; NULL: no room)
  // (the newest wish goes first; the oldest cover goes if there are too many)
  const int cover = mg_is_cover(kind);
  if (cover && nmcov == 32) { for (int k = 0; k < nmcov; k++) if (mcov[k].kind == MJ_COVER) { memmove(&mcov[k], &mcov[k + 1], (--nmcov - k) * sizeof *mcov); break; } }
  if (cover ? nmcov >= 32 : nmjobs >= 32) return NULL;
  MJob *j = cover ? &mcov[nmcov++] : &mjobs[nmjobs++];
  j->kind = kind; j->a = a; j->b = b; j->gen = mg_gen; j->src = mg.src; j->moved = mg_moved; j->seq = mg_seq;
  snprintf(j->url, sizeof j->url, "%s", url ? url : "");
  return j;
}
static void mg_push(int kind, int a, int b, const char *url) {
  pthread_mutex_lock(&mgmx);
  mg_put(kind, a, b, url);
  if (mg_is_cover(kind)) np_wake(&mg_pics); else pthread_cond_signal(&mgcv);
  pthread_mutex_unlock(&mgmx);
}
// ---------- the Continue row's covers: a few kept by their address (the books may be from any source) ----------
enum { PC_N = 8 };
static struct { char url[400]; vita2d_texture *t; int state, gen; unsigned used, asked, at; } pcov[PC_N]; // (state: 0, 1 asked, 2 here (at: since when), 3 failed)
static int pc_hash(const char *s) { unsigned h = 2166136261u; while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; } return (int)(h & 0x7FFFFFFF); }
static void mg_push(int kind, int a, int b, const char *url);
static vita2d_texture *pcov_get(const char *url, unsigned *at, int *none) { // (none: there's none to be had)
  *none = !url || !url[0];
  if (*none) return NULL;
  int k = -1;
  for (int s = 0; s < PC_N && k < 0; s++) if (pcov[s].state && !strcmp(pcov[s].url, url)) k = s;
  if (k < 0) { // (the one used longest ago, not one being fetched)
    for (int s = 0; s < PC_N; s++) if (!(pcov[s].state == 1 && pcov[s].gen == mg_gen) && (k < 0 || pcov[s].used < pcov[k].used)) k = s;
    if (k < 0) return NULL;
    release_tex(pcov[k].t); pcov[k].t = NULL;
    snprintf(pcov[k].url, sizeof pcov[k].url, "%s", url);
    pcov[k].state = 0;
  }
  pcov[k].used = frame_no;
  // (its fetch dropped with a new list, or lost from a full queue: asked again)
  if (pcov[k].state == 1 && (pcov[k].gen != mg_gen || frame_no - pcov[k].asked > 900)) pcov[k].state = 0;
  if (pcov[k].state == 0) { pcov[k].state = 1; pcov[k].gen = mg_gen; pcov[k].asked = frame_no; mg_push(MJ_PCOVER, k, pc_hash(url), url); }
  *at = pcov[k].at; *none = pcov[k].state == 3;
  return pcov[k].state == 2 ? pcov[k].t : NULL;
}
static void pcov_done(int k, int hash, const LvPixels *px) {
  if (k < 0 || k >= PC_N || pcov[k].state != 1 || pc_hash(pcov[k].url) != hash) return; // (its slot gone to another since)
  release_tex(pcov[k].t);
  pcov[k].t = px->rgba ? upload(px) : NULL;
  pcov[k].state = pcov[k].t ? 2 : 3; pcov[k].at = now_at();
}
// (the Comics tab left: the covers waiting to be fetched dropped, asked again when it's back)
static void mg_drop_covers(void) {
  pthread_mutex_lock(&mgmx);
  int kept = 0;
  for (int k = 0; k < nmcov; k++) {
    if (mcov[k].kind == MJ_COVER) { int a = mcov[k].a + mg_moved - mcov[k].moved; if (mg.cstate && mcov[k].gen == mg_gen && a >= 0 && a < mg.nbooks) mg.cstate[a] = 0; }
    else mcov[kept++] = mcov[k];
  }
  nmcov = kept;
  pthread_mutex_unlock(&mgmx);
}
static void mg_done(MDone *d) {
  pthread_mutex_lock(&mgmx);
  while (nmdone == MDONE && worker_run) pthread_cond_wait(&mgcv, &mgmx); // (woken when some are taken, not looking every 5 ms)
  if (nmdone < MDONE) mdone[nmdone++] = *d; // (full still: the app's closing)
  pthread_mutex_unlock(&mgmx);
}
// (a list of books, of chapters or of pages: asked for again by itself, web.c's list_ask, as long as nothing else waits
//  for this thread. rq: more than a plain GET, or NULL)
static volatile int mg_again;
static int mg_english; // (below: English only)
static int mg_list_on(int g) { return mg_gen == g && !nmjobs && !mg_off; }
typedef struct { LvHttp *h; volatile int *off, *again; int (*on)(int); int gen, tries; } MgAsk; // (who asks: its own connection, what stops it, whether it's still wanted; tries: asked again that often at most)
static int mg_ask(const MgAsk *a, const char *url, const LvReq *rq, uint8_t **b, size_t *n, size_t max, const char **err) {
  const LvReq get = {.headers = MG_UA};
  return list_ask_n(a->tries, a->h, url, rq ? rq : &get, b, n, max, a->off, a->on, a->gen, a->again, err);
}
// A page of a source's list (url: E-Hentai's and MangaDex's answer in their own ways, the others' are pages): how many
// books, *books (the caller's to free); -1: *err says why. *total: how many there are in all, or a great many. *st: what the site answered
static int mg_ask_books(const MgAsk *a, int src, const char *url, LvBook **books, int *total, int *st, const char **err) {
  uint8_t *b = NULL; size_t n = 0;
  int got = -1;
  *books = NULL; *total = 1 << 30;
  if (src == MS_MANGADEX) {
    *st = mg_ask(a, url, NULL, &b, &n, 4u << 20, err);
    *books = calloc(40, sizeof **books);
    if (*st == 200 && *books) got = lv_md_parse_list((char *)b, n, *books, 40, total);
  } else if (src != MS_EHENTAI) {
    // the other sites: a page of their list, as HTML (or HentaiHand's JSON)
    *st = mg_ask(a, url, NULL, &b, &n, 6u << 20, err);
    *books = calloc(60, sizeof **books);
    if (*st == 200 && *books) got = LV_MSRC[src].family == MF_HHAND ? lv_hh_parse_list((char *)b, n, *books, 60) : lv_ms_parse_list(src, (char *)b, *books, 60);
    if (*st == 404) got = 0; // (past the last page)
    if (b && *st != 200 && lv_page_asks((char *)b)) *err = "The site is asking for a browser check";
    int kept = 0;
    for (int k = 0; *books && k < got; k++) if (!lv_ms_leave_out(lv_ai_hidden((*books)[k].title) || (mg_english && lv_ms_foreign(src, &(*books)[k])))) (*books)[kept++] = (*books)[k];
    if (got > 0) got = kept;
  } else {
    // E-Hentai: the list's galleries, then their details from its API
    *st = mg_ask(a, url, NULL, &b, &n, 4u << 20, err);
    long long gids[25];
    char toks[25][16];
    const int ng = *st == 200 ? lv_eh_parse_list((char *)b, gids, toks, 25) : 0;
    free(b); b = NULL;
    if (ng > 0) {
      char body[2000];
      lv_eh_gdata_body(gids, toks, ng, body, sizeof body);
      static const char *const hs[] = {"Content-Type: application/json", NULL};
      const LvReq rq = {.method = "POST", .headers = hs, .body = body, .body_len = strlen(body)};
      *st = mg_ask(a, LV_EH_API, &rq, &b, &n, 2u << 20, err);
      *books = calloc(25, sizeof **books);
      if (*st == 200 && *books) got = lv_eh_parse_gdata((char *)b, n, *books, 25);
    } else if (*st == 200) got = 0;
  }
  free(b);
  if (got < 0 && (*st == 200 || !*err || !**err)) *err = "The site's answer couldn't be read";
  return got;
}
// A book's chapters (of: its place on the site): how many, *ch; -1: *err
enum { MG_CHS = 500 }; // (that many at most)
static int mg_ask_chs(const MgAsk *a, int src, const char *of, LvChapter **ch, const char **err) {
  uint8_t *b = NULL; size_t n = 0;
  int got = -1, st;
  *ch = NULL;
  if (src == MS_MANGADEX) { // (a hundred at a time; no English one with its pages: every language's, then)
    for (int every_ = 0; every_ < 2 && got <= 0; every_++) for (int from = 0, total = 1; from < total && from < MG_CHS; from += 100) {
      char url[600];
      lv_md_feed_url_lang(of, 1 /* (always 18+) */, from, every_, url, sizeof url);
      st = mg_ask(a, url, NULL, &b, &n, 4u << 20, err);
      LvChapter *more = st == 200 ? realloc(*ch, (size_t)((got > 0 ? got : 0) + 100) * sizeof *more) : NULL;
      if (more) *ch = more;
      const int k = more ? lv_md_parse_feed((char *)b, n, more + (got > 0 ? got : 0), 100, &total) : -1;
      free(b); b = NULL;
      if (k < 0) { if (got <= 0) { if (st == 200) *err = NULL; every_ = 2; } break; } // (what's here is shown all the same)
      got = (got > 0 ? got : 0) + k;
    }
  } else {
    // a series' page (its chapters on it), or its WordPress "ajax/chapters/" list (POST)
    char url[700];
    lv_ms_url(src, of, url, sizeof url);
    if (LV_MSRC[src].ajax) {
      char ajax[760];
      snprintf(ajax, sizeof ajax, "%s%sajax/chapters/", url, url[strlen(url) - 1] == '/' ? "" : "/");
      const LvReq rq = {.method = "POST", .headers = MG_UA, .body = "", .body_len = 0};
      st = mg_ask(a, ajax, &rq, &b, &n, 4u << 20, err);
    } else st = mg_ask(a, url, NULL, &b, &n, 6u << 20, err);
    *ch = calloc(MG_CHS, sizeof **ch);
    if (st == 200 && *ch) got = lv_ms_parse_chapters(src, (char *)b, of, *ch, MG_CHS);
    if (got == -2) { got = -1; *err = "Not shown here: tagged as something never shown"; }
  }
  free(b);
  if (got < 0 && (!*err || !**err)) *err = "The chapters couldn't be read";
  return got;
}
// ----- the covers: app/netpics.c fetches them, the last asked for first (none while eight things wait to be taken) -----
static int mg_next(PicAsk *a) {
  int got = 0;
  pthread_mutex_lock(&mgmx);
  while (!got && nmcov && nmdone < 8) {
    const MJob *j = &mcov[--nmcov];
    if (j->gen != mg_gen) continue;
    if (!(a->url = strdup(j->url))) { nmcov++; break; }
    a->kind = j->kind; a->a = j->a; a->b = j->b; a->c = j->moved; a->gen = j->gen;
    a->w = j->kind == MJ_COVER ? MG_CW + 2 * CARD_GROW : j->kind == MJ_PCOVER ? PC_W : MG_BIG_W;
    a->h = j->kind == MJ_COVER ? MG_CH + 2 * CARD_GROW : j->kind == MJ_PCOVER ? PC_H : MG_BIG_H;
    if (j->kind == MJ_LOW) { a->h = 352; a->shape = 2; a->least = 100; a->most = 520; }
    got = 1;
  }
  pthread_mutex_unlock(&mgmx);
  return got;
}
static void mg_here(PicAsk *a, LvPixels *px) {
  pthread_mutex_lock(&mgmx);
  if (a->gen == mg_gen && nmdone < MDONE) { // (there's room always: eight, and the six there can be on their way)
    MDone *d = &mdone[nmdone++];
    memset(d, 0, sizeof *d);
    d->kind = a->kind; d->a = a->a; d->b = a->b; d->moved = a->c; d->gen = a->gen; d->px = *px;
    px->rgba = NULL;
  }
  pthread_mutex_unlock(&mgmx);
  free(px->rgba);
}
static int mg_wanted(const PicAsk *a) { return a->gen == mg_gen && (a->kind != MJ_LOW || a->b == mg_seq); }
// (a source's first list on its way: mg_first, whose; -1, none. Its number in pics_from: after the Browser's)
static volatile int mg_first = -1;
static int mg_warm(int me, char *url, size_t cap) {
  static int last[2];
  const int gen = mg_gen, src = mg_first;
  if (src < 0 || last[me & 1] == gen) return 0;
  last[me & 1] = gen;
  return pics_from(1000 + src, url, cap);
}
static const LvReq MG_ASK = {.headers = MG_UA};
static const NetPics mg_pics = {.next = mg_next, .here = mg_here, .wanted = mg_wanted, .warm = mg_warm, .rq = &MG_ASK};
static void *mg_main(void *arg) {
  (void)arg;
  pin_to_core(2);
  LvHttp *h = lv_http_new();
  while (worker_run) {
    pthread_mutex_lock(&mgmx);
    while (worker_run && !nmjobs) pthread_cond_wait(&mgcv, &mgmx);
    if (!worker_run) { pthread_mutex_unlock(&mgmx); break; }
    MJob j = mjobs[--nmjobs]; // (the newest first)
    mg_on_kind = j.kind;
    mg_off = 0;
    pthread_mutex_unlock(&mgmx);
    if (j.gen != mg_gen) continue;
    MDone d;
    memset(&d, 0, sizeof d);
    d.kind = j.kind; d.a = j.a; d.b = j.b; d.gen = j.gen; d.moved = j.moved; d.seq = j.seq;
    uint8_t *b = NULL;
    size_t n = 0;
    const char *err = NULL;
    int st;
    const MgAsk a = {h, &mg_off, &mg_again, mg_list_on, j.gen, 4};
    switch (j.kind) {
      case MJ_LIST:
        { const unsigned was = lv_ms_left_out();
          d.n = mg_ask_books(&a, j.src, j.url, &d.books, &d.total, &st, &err);
          d.left = lv_ms_left_out() != was; }
        if (d.n < 0) { snprintf(d.err, sizeof d.err, "%s", err); d.a = st != 200 && lv_http_passing(h); } // (a: it may work a little later)
        else if (d.n > 0) pics_seen(1000 + j.src, d.books[0].cover);
        break;
      case MJ_CHAPTERS:
        d.n = mg_ask_chs(&a, j.src, j.url, &d.ch, &err);
        if (d.n < 0) snprintf(d.err, sizeof d.err, "%s", err);
        break;
      case MJ_PAGES: case MJ_AHEAD:
        st = mg_ask(&a, j.url, NULL, &b, &n, 8u << 20, &err);
        if (st == 200 && j.src == MS_MANGADEX) d.n = lv_md_parse_pages((char *)b, n, &d.urls);
        else if (st == 200 && LV_MSRC[j.src].family == MF_GALLERY) d.n = lv_ms_parse_gallery(j.src, (char *)b, &d.urls);
        else if (st == 200 && LV_MSRC[j.src].family == MF_HHAND) d.n = lv_hh_parse_images((char *)b, n, &d.urls);
        else if (st == 200 && LV_MSRC[j.src].family == MF_SERIES) d.n = lv_ms_parse_pages(j.src, (char *)b, &d.urls);
        else if (st == 200) {
          // (the gallery's number, from its address: https://e-hentai.org/g/<gid>/<token>/)
          char gid[24] = "";
          const char *g = strstr(j.url, "/g/");
          if (g) snprintf(gid, sizeof gid, "%.*s", (int)strcspn(g + 3, "/"), g + 3);
          d.n = lv_eh_parse_gallery((char *)b, gid, &d.urls);
        }
        else d.n = -1;
        if (d.n == -2) { d.n = -1; err = "Not shown here: tagged as something never shown"; }
        if (d.n > 0 && LV_MSRC[j.src].kind == MK_HWEBTOON) d.n = mg_strips(&d.urls, d.n, &mg_off);
        if (d.n < 0) snprintf(d.err, sizeof d.err, "%s", err && err[0] ? err : "The pages couldn't be read");
        else if (LV_MSRC[j.src].family == MF_GALLERY) lv_ms_small_end((char *)b, d.err, 8); // (how its small pictures' addresses end)
        break;
    }
    free(b);
    if (j.gen == mg_gen && !mg_off) mg_done(&d);
    else { // (nobody waits for it now)
      free(d.px.rgba); free(d.books); free(d.ch); lv_strings_free(d.urls, d.n);
    }
  }
  lv_http_free(h);
  return NULL;
}
// ---------- a chapter (or a gallery) into the vault, as a comic ----------
// Its pages as pictures, as they come (not made smaller: they're pages to read), in the category
// Comics, tagged comic and with the book's tags, one collection for the chapter: the Library's Comics
// mode shows it as a book. On a thread of its own, so reading goes on meanwhile.
typedef struct { char id[200], label[80]; int part; } SChap; // (a whole series: its chapters, each saved in turn. part: some of it is in the vault)
typedef struct {
  int src, total;
  unsigned which;
  char **urls; int n;
  LvBook book;
  char coll[200], tags[1400];
  SChap *chaps; int nchaps; // (a series: chapter after chapter; else the pages above, one chapter)
  unsigned char *there; int nthere; // (saved in part before: a byte for each of its pages, 1 for those in the vault; or NULL)
} MSave;
typedef struct { LvNew nw; LvAdded added; char name[240], when[40], kind[8], coll[200], *src; int reads; } MSaved;
static volatile int msave_series_at, msave_series_n, msave_series_ok; // (a series: the chapter being saved, of how many; how many were)
static volatile int msave_short; // (some of its pages never came)
// (no characters a file name can't have, no doubled or trailing spaces)
static void coll_clean(char *s) {
  lv_utf8_whole(s); // (a long title, cut to fit)
  char *o = s;
  for (const char *c = s; *c; c++) {
    char ch = strchr("/\\:\"*?<>|", *c) ? ' ' : *c;
    if (ch == ' ' && (o == s || o[-1] == ' ')) continue;
    *o++ = ch;
  }
  while (o > s && o[-1] == ' ') o--;
  *o = 0;
}
static volatile int msave_on, msave_done, msave_total, msave_failed; static unsigned msave_ok_at; // (msave_ok_at: when one came through, whole)
static int msave_icon_state(void) { return msave_on ? 1 : msave_ok_at && now_at() - msave_ok_at < 150 ? 2 : 0; }
static float msave_far(void) { return msave_on && msave_total > 0 ? fminf(1, msave_done / (float)msave_total) : -1; }
static char msave_title[200];
static MSaved *msaved; // (pages written, waiting for the drawing thread)
static volatile int nmsaved; static int capmsaved;
static pthread_mutex_t msmx = PTHREAD_MUTEX_INITIALIZER;
static char msave_tags[1400], msave_coll[200]; // (the job's, for the loaded vault's copies)

static const char *pic_ext(const uint8_t *b, size_t n) {
  if (n >= 3 && b[0] == 0xFF && b[1] == 0xD8) return "jpg";
  if (n >= 8 && !memcmp(b, "\x89PNG", 4)) return "png";
  if (n >= 12 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WEBP", 4)) return "webp";
  if (n >= 6 && !memcmp(b, "GIF8", 4)) return "gif";
  return NULL;
}
// (its pages' files, some at once, each on a thread of its own: they come while one is made into its thumbnail and
//  written. MS_AHEAD of them in memory at most; one at a time while a video's watched, the page that's read is still
//  coming or memory's short)
enum { MS_FEEDERS = 3, MS_AHEAD = 5 };
typedef struct MsFeed_ {
  int src, n, on;       // (on: so many threads)
  char **urls;
  struct MsFeeder { struct MsFeed_ *f; LvHttp *h; pthread_t t; } by[MS_FEEDERS]; // (the first one's h is the caller's)
  pthread_mutex_t mx;
  pthread_cond_t cv;
  volatile int off;     // (no more are wanted)
  int next, taken;      // (the page to be fetched next; the one to be taken next)
  struct { int here, ok; uint8_t *b; size_t len; } page[MS_AHEAD]; // (page k's place: k % MS_AHEAD. ok: it's a picture)
} MsFeed;
// (before a save's request: without Wi-Fi it's waited for, two minutes at most, as a video's save does; after that long
//  without, not again for each page left. And what may be over in a moment is tried again 1, 2 and 4 seconds later; once
//  three in a row never came just once more, and after six the site's taken for gone: nothing more is asked for)
static volatile int ms_gone, ms_miss;
static int ms_again(int soon, int t, volatile int *off) { // (soon: what went wrong may be over in a moment; t: tried so far. 1: try, or try again)
  const int miss = flag_get(ms_miss);
  if (miss > 5 || (t && (t > 3 || ((!soon || miss > 2) && t > 1)))) return 0; // (not a passing thing: once more)
  for (int w = t && soon ? 5 << t : 0; w > 0 && !*off && worker_run; w--) sceKernelDelayThread(100000);
  for (int w = 0; !lv_net_online() && !*off && worker_run; w++) { if (flag_get(ms_gone) || w == 1200) { flag_set(ms_gone, 1); return 0; } sceKernelDelayThread(100000); }
  return !*off && worker_run;
}
static int ms_fetch(MsFeed *f, LvHttp *by, int k, uint8_t **b, size_t *n) {
  const char *err = NULL;
  int ok = 0, soon = 0, w = 0, h = 0, t = 0;
  *b = NULL; *n = 0;
  for (; !ok && ms_again(soon, t, &f->off); t++) {
    free(*b);
    ok = mg_fetch_page(by, f->src, f->urls[k], &f->off, b, n, &err);
    soon = ok || lv_http_passing(by);
    ok = ok && pic_ext(*b, *n) && lv_image_size(*b, *n, &w, &h); // (a page of the site's in its place: it has a moment, too)
  }
  if (t) flag_set(ms_miss, ok || !soon ? 0 : flag_get(ms_miss) + 1);
  return ok;
}
static int ms_get(LvHttp *h, const char *url, uint8_t **b, size_t *n) { // (a list of pages: 1, or 0)
  static volatile int off; // (never)
  const char *err = NULL;
  int ok = 0, t = 0;
  *b = NULL; *n = 0;
  for (; !ok && ms_again(lv_http_passing(h), t, &off); t++) { free(*b); ok = mg_get(h, url, b, n, 8u << 20, NULL, &err) == 200; }
  if (t) flag_set(ms_miss, ok || !lv_http_passing(h) ? 0 : flag_get(ms_miss) + 1);
  return ok;
}
static void *ms_feed_main(void *arg) {
  struct MsFeeder *me = arg;
  MsFeed *f = me->f;
  pin_to_core(2);
  pthread_mutex_lock(&f->mx);
  while (!f->off && f->next < f->n) {
    if (f->next >= f->taken + MS_AHEAD) { pthread_cond_wait(&f->cv, &f->mx); continue; }
    if (f->next > f->taken && (lv_net_watching || flag_get(pg_waited) || !heap_room(24u << 20))) { // (a moment)
      pthread_mutex_unlock(&f->mx);
      sceKernelDelayThread(100000);
      pthread_mutex_lock(&f->mx);
      continue;
    }
    const int k = f->next++, at = k % MS_AHEAD;
    pthread_mutex_unlock(&f->mx);
    uint8_t *b;
    size_t n;
    const int ok = ms_fetch(f, me->h, k, &b, &n);
    pthread_mutex_lock(&f->mx);
    f->page[at].b = b; f->page[at].len = n; f->page[at].ok = ok; f->page[at].here = 1;
    pthread_cond_broadcast(&f->cv);
  }
  pthread_mutex_unlock(&f->mx);
  return NULL;
}
static void ms_feed_begin(MsFeed *f, LvHttp *h, int src, char **urls, int n) {
  memset(f, 0, sizeof *f);
  f->src = src; f->urls = urls; f->n = n;
  f->by[0].h = h;
  pthread_mutex_init(&f->mx, NULL);
  pthread_cond_init(&f->cv, NULL);
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 256 * 1024);
  const int most = LV_MSRC[src].family == MF_EHENTAI ? 1 : MS_FEEDERS; // (it doesn't like more)
  for (int k = 0; k < most && k < n && n > 1; k++) {
    struct MsFeeder *w = &f->by[k];
    w->f = f;
    if (k) { w->h = lv_http_new(); lv_http_set_later(w->h, 1); }
    if (!w->h || pthread_create(&w->t, &at, ms_feed_main, w) != 0) { if (k) { lv_http_free(w->h); w->h = NULL; } break; }
    f->on++;
  }
  pthread_attr_destroy(&at);
}
static int ms_feed_next(MsFeed *f, int k, uint8_t **b, size_t *n) { // (page k: 1 and its file. In their order, each once)
  if (!f->on) return ms_fetch(f, f->by[0].h, k, b, n);
  const int at = k % MS_AHEAD;
  pthread_mutex_lock(&f->mx);
  while (!f->page[at].here) pthread_cond_wait(&f->cv, &f->mx);
  *b = f->page[at].b; *n = f->page[at].len;
  const int ok = f->page[at].ok;
  f->page[at].b = NULL; f->page[at].here = 0;
  f->taken = k + 1;
  pthread_cond_broadcast(&f->cv);
  pthread_mutex_unlock(&f->mx);
  return ok;
}
static void ms_feed_end(MsFeed *f) {
  pthread_mutex_lock(&f->mx);
  flag_set(f->off, 1);
  pthread_cond_broadcast(&f->cv);
  pthread_mutex_unlock(&f->mx);
  for (int k = 0; k < f->on; k++) { pthread_join(f->by[k].t, NULL); if (k) lv_http_free(f->by[k].h); }
  for (int k = 0; k < MS_AHEAD; k++) free(f->page[k].b);
  pthread_mutex_destroy(&f->mx);
  pthread_cond_destroy(&f->cv);
}
// A comic that's in the vault in part (pages that never came): its other pages only, each under its own number.
// Which page an item is, by its name ("<comic> 007.jpg"): 0 it isn't one of this comic's, -1 it is, under a name of its own
static int ms_page_of(const LvItem *it, const char *coll) {
  if (!it->collection || strcmp(it->collection, coll)) return 0;
  const size_t l = strlen(coll);
  const int no = it->name && !strncmp(it->name, coll, l) && it->name[l] == ' ' ? atoi(it->name + l + 1) : 0;
  return no > 0 ? no : -1;
}
// (there: a byte a page. How many it has, or -1: some can't be told, or are past the end, so it's left as it is)
static int ms_mark(const char *coll, unsigned char *there, int n, int from, int to, int has) {
  for (int i = from; i < to && has >= 0; i++) {
    const int no = ms_page_of(&vault.items[i], coll);
    if (no < 0 || no > n) return -1;
    if (no) { has += !there[no - 1]; there[no - 1] = 1; }
  }
  return has;
}
static void ms_only_new(MSave *j) {
  int m = 0;
  for (int k = 0; k < j->n; k++) if (k < j->nthere && j->there[k]) free(j->urls[k]); else j->urls[m++] = j->urls[k];
  j->n = m;
}
// (the chapters some pages of which never came, since the app was started: a series saved again gets those too. The
//  saving thread's; the drawing thread's while there's none)
static unsigned ms_lack[64];
static int ms_lacks(const char *coll) { const unsigned key = addr_key(coll); for (int k = 0; k < 64; k++) if (ms_lack[k] == key) return k; return -1; }
static void ms_lack_set(const char *coll, int on) {
  static int next;
  const int k = ms_lacks(coll);
  if (on && k < 0) { ms_lack[next] = addr_key(coll); next = (next + 1) % 64; }
  else if (!on && k >= 0) ms_lack[k] = 0;
}
static void *msave_main(void *arg) {
  MSave *j = arg;
  pin_to_core(1);
  LvHttp *h = lv_http_new();
  lv_http_set_later(h, 1);
  ms_gone = ms_miss = 0;
  // E-Hentai: every picture page of the gallery (the reader may have seen only the first few)
  if (j->src == MS_EHENTAI && h) {
    lv_strings_free(j->urls, j->n);
    j->urls = NULL; j->n = 0;
    char gid[24];
    snprintf(gid, sizeof gid, "%s", j->book.id);
    for (int p = 0; p < 60 && (j->n < j->total || !j->total); p++) {
      char url[600];
      lv_eh_gallery_url(&j->book, p, url, sizeof url);
      uint8_t *b = NULL; size_t n = 0;
      char **got = NULL;
      int m = ms_get(h, url, &b, &n) ? lv_eh_parse_gallery((char *)b, gid, &got) : -1;
      free(b);
      char **nu = m > 0 ? realloc(j->urls, (j->n + m) * sizeof *nu) : NULL;
      if (!nu) { if (m) msave_short = 1; lv_strings_free(got, m); break; } // (0: past its last page)
      j->urls = nu;
      memcpy(j->urls + j->n, got, m * sizeof *got);
      j->n += m;
      free(got);
    }
    if (j->total > j->n) msave_short = 1;
    if (j->there) ms_only_new(j);
    msave_total = j->n;
  }
  int nch = j->nchaps ? j->nchaps : 1, stop = 0;
  for (int c = 0; c < nch && h && !stop; c++) {
  if (j->nchaps) {
    // (a series: this chapter's pages, then they're saved as one comic of their own)
    lv_strings_free(j->urls, j->n);
    j->urls = NULL; j->n = 0;
    char url[600];
    if (j->src == MS_MANGADEX) lv_md_pages_url(j->chaps[c].id, url, sizeof url); else lv_ms_url(j->src, j->chaps[c].id, url, sizeof url);
    uint8_t *b = NULL; size_t n = 0;
    for (int t = 0; t < 2 && j->n <= 0; t++) { // (an answer that's no list: the site has a moment)
      if (t) sceKernelDelayThread(1500 * 1000);
      free(b);
      if (!ms_get(h, url, &b, &n)) break;
      j->n = j->src == MS_MANGADEX ? lv_md_parse_pages((char *)b, n, &j->urls) : LV_MSRC[j->src].family == MF_HHAND ? lv_hh_parse_images((char *)b, n, &j->urls) : lv_ms_parse_pages(j->src, (char *)b, &j->urls);
    }
    if (j->n > 0 && LV_MSRC[j->src].kind == MK_HWEBTOON) j->n = mg_strips(&j->urls, j->n, NULL);
    free(b);
    msave_series_at = c + 1;
    if (j->n <= 0) { j->n = 0; j->urls = NULL; continue; }
    snprintf(j->coll, sizeof j->coll, "%.150s \u2013 %.40s", j->book.title, j->chaps[c].label);
    coll_clean(j->coll);
    free(j->there); j->there = NULL; j->nthere = 0;
    if (j->chaps[c].part) {
      if (!(j->there = calloc(j->n, 1))) { msave_short = 1; continue; }
      int has = 0;
      for (Walk w = {.by = 256}; walk(&w);) { if (w.anew) { memset(j->there, 0, j->n); has = 0; } has = ms_mark(j->coll, j->there, j->n, w.from, w.to, has); }
      if (has < 0) continue;
      j->nthere = j->n;
      ms_only_new(j);
      if (!j->n) { ms_lack_set(j->coll, 0); msave_series_ok++; continue; }
    }
    msave_done = msave_failed = 0; msave_total = j->n;
  }
  MsFeed feed;
  ms_feed_begin(&feed, h, j->src, j->urls, j->n);
  for (int k = 0, no = 0; k < j->n; k++, no++) { // (no: the page's number, from 0; k, its place among those to be saved)
    while (no < j->nthere && j->there[no]) no++;
    uint8_t *b; size_t n;
    int ok = ms_feed_next(&feed, k, &b, &n);
    const char *ext = ok ? pic_ext(b, n) : NULL;
    int w = 0, hh = 0;
    if (!ext || !lv_image_size(b, n, &w, &hh)) { free(b); msave_failed++; msave_done++; continue; }
    // the thumbnail: the page decoded straight to card size
    uint8_t *th = NULL; size_t tn = 0; int tw = 0, tht = 0;
    if (hh > w * 1.6f) { // (a tall page, a webtoon's: its top, in a page's shape, not a sliver of the whole strip)
      LvPixels px;
      if (decode_exact(b, n, (int)(SAVED_TH_H * 0.7f), SAVED_TH_H, &px) == 0) { th = lv_encode_jpeg(&px, 85, &tn); tw = px.w; tht = px.h; free(px.rgba); }
    } else th = saved_thumb(b, n, &tn, &tw, &tht);
    MSaved d;
    memset(&d, 0, sizeof d);
    snprintf(d.name, sizeof d.name, "%.200s %03d.%s", j->coll, no + 1, ext);
    snprintf(d.kind, sizeof d.kind, "%s", strcmp(ext, "gif") ? "image" : "gif");
    now_iso(d.when, sizeof d.when);
    LvNew nw = {.name = d.name, .category = "Comics", .kind = d.kind, .tags = j->tags, .source = j->urls[k], .added = d.when,
                .nsfw = 9, .quality = 0, .width = w, .height = hh, .collection = j->coll};
    const char *why = NULL;
    int r = vault_bring_in(&nw, j->which, b, n, ext, th, tn, tw, tht, &d.added, &d.reads, &why);
    free(b); free(th);
    if (r != 0) {
      msave_failed += j->n - k; msave_done = j->n;
      snprintf(msave_title, sizeof msave_title, "%s", !why ? "it couldn't be written" : !strncmp(why, "Not saved: ", 11) ? why + 11 : why); // (msave_take puts "Not saved: " before it)
      stop = 1; // (no room, another vault: the rest of a series too)
      break;
    }
    d.nw = nw;
    snprintf(d.coll, sizeof d.coll, "%s", j->coll);
    d.src = strdup(j->urls[k]); // (without it, it isn't joined to the loaded vault: it's on the card, and there once that's opened again)
    pthread_mutex_lock(&msmx);
    if (nmsaved == capmsaved) { MSaved *nm = realloc(msaved, (capmsaved + 16) * sizeof *nm); if (nm) { msaved = nm; capmsaved += 16; } }
    if (nmsaved < capmsaved) msaved[nmsaved++] = d; else free(d.src);
    pthread_mutex_unlock(&msmx);
    msave_done++;
  }
  ms_feed_end(&feed);
  if (msave_done > msave_failed) {
    if (j->nchaps) msave_series_ok++;
    if (msave_failed) msave_short = 1;
    ms_lack_set(j->coll, msave_failed || (!j->nchaps && msave_short));
  }
  } // (the chapters)
  if (!h) { msave_failed = msave_total; snprintf(msave_title, sizeof msave_title, "there isn't enough memory just now"); }
  lv_http_free(h);
  lv_strings_free(j->urls, j->n);
  free(j->chaps); free(j->there);
  free(j);
  flag_set(msave_on, 0);
  return NULL;
}
// (the drawing thread: the pages written, into the loaded vault; then a word when it's all done)
static void msave_take(void) {
  static int was_on;
  if (msave_on == was_on && !nmsaved) return;
  // (the vault taken by the thread writing the next page: these wait for the next frame, the screen
  //  not held up meanwhile)
  if (!lock_now(&vmx)) return;
  const int on = flag_get(msave_on); // (before the pages: once it's over, none come after these)
  pthread_mutex_lock(&msmx);
  int n = nmsaved;
  MSaved *got = n ? malloc(n * sizeof *got) : NULL;
  if (got) { memcpy(got, msaved, n * sizeof *got); nmsaved = 0; } else n = 0;
  pthread_mutex_unlock(&msmx);
  int before = vault.n;
  for (int k = 0; k < n; k++) {
    MSaved *d = &got[k];
    if (d->src && d->reads == index_reads && loaded_vault) {
      d->nw.name = d->name; d->nw.kind = d->kind; d->nw.added = d->when; d->nw.category = "Comics";
      d->nw.tags = msave_tags; d->nw.source = d->src; d->nw.collection = d->coll;
      vault_join(&d->nw, &d->added);
    }
    free(d->src);
  }
  pthread_mutex_unlock(&vmx);
  if (vault.n > before) library_grew(before);
  free(got);
  if (was_on && !on) {
    char m[300];
    const int all = msave_series_n, okn = all ? msave_series_ok : msave_done - msave_failed;
    const char *what = all ? okn == 1 ? "chapter" : "chapters" : okn == 1 ? "page" : "pages";
    msave_series_n = 0;
    sfx(okn > 0 ? SFX_SAVED : SFX_ERROR);
    if (okn > 0) msave_ok_at = now_at();
    if (okn <= 0) snprintf(m, sizeof m, "Not saved: %s", msave_title[0] ? msave_title : all ? "the chapters didn't come" : "the pages didn't come");
    else if (msave_title[0]) snprintf(m, sizeof m, "%d %s saved, then it stopped: %s", okn, what, msave_title);
    else if (all > okn) snprintf(m, sizeof m, "%d of %d chapters saved: the others%s didn't come", okn, all, msave_short ? ", and some pages," : "");
    else if (msave_short) snprintf(m, sizeof m, "%d %s saved, but some pages didn't come: save it again to get those", okn, what);
    else snprintf(m, sizeof m, "%d %s saved: Library \u203a Comics", okn, what);
    say(m);
  }
  was_on = on;
}
// The vault's tags from the book's ("Big Breasts|female:sole female" → big_breasts female:sole_female)
static void book_tags(const char *in, char *out, size_t cap) {
  size_t o = 0;
  for (const char *p = in; *p && o + 2 < cap; p++) {
    char c = *p == '|' ? ' ' : *p == ' ' ? '_' : (char)tolower((unsigned char)*p);
    if (c == ',' || c == '"') continue;
    out[o++] = c;
  }
  out[o] = 0;
  snprintf(out + o, cap - o, "%scomic", o ? " " : "");
}
static void msave_start(void) {
  if (flag_get(msave_on) || nmsaved) { say("A chapter is being saved already"); return; }
  if (!loaded_vault) { sfx_nope(); say("Open a vault first: the pages go into it"); return; }
  if (!mg.npages || mg.book < 0) { sfx_nope(); say("The pages are still coming"); return; }
  MSave *j = calloc(1, sizeof *j);
  if (j) j->urls = calloc(mg.npages, sizeof *j->urls);
  if (!j || !j->urls) { free(j); sfx_nope(); say(NO_MEMORY); return; }
  j->src = mg.src; j->which = vault_no; j->book = mg.books[mg.book];
  j->total = mg.pages_total;
  for (int k = 0; k < mg.npages; k++) { j->urls[k] = strdup(mg.pages[k]); if (j->urls[k]) j->n++; else break; }
  if (j->n < mg.npages) { lv_strings_free(j->urls, j->n); free(j); sfx_nope(); say(NO_MEMORY); return; } // (never a comic with pages missing, unsaid)
  if (mg_chapters(mg.src) && mg.ch && mg.chapter < mg.nch) snprintf(j->coll, sizeof j->coll, "%.150s \u2013 %.40s", j->book.title, mg.ch[mg.chapter].label);
  else snprintf(j->coll, sizeof j->coll, "%.190s", j->book.title);
  coll_clean(j->coll);
  j->nthere = j->src == MS_EHENTAI && j->total > j->n ? j->total : j->n;
  j->there = calloc(j->nthere, 1);
  const int has = j->there ? ms_mark(j->coll, j->there, j->nthere, 0, vault.n, 0) : 0, lack = j->nthere - has;
  if (!j->there || has < 0 || has >= j->nthere) {
    const int none = !j->there;
    lv_strings_free(j->urls, j->n); free(j->there); free(j);
    sfx_nope(); say(none ? NO_MEMORY : "It's in the vault already (Library \u203a Comics)");
    return;
  }
  if (!has) { free(j->there); j->there = NULL; j->nthere = 0; }
  else if (j->src != MS_EHENTAI) ms_only_new(j); // (its list is put together by the thread first)
  book_tags(j->book.tags, j->tags, sizeof j->tags);
  snprintf(msave_tags, sizeof msave_tags, "%s", j->tags);
  snprintf(msave_coll, sizeof msave_coll, "%s", j->coll);
  msave_done = msave_failed = 0; msave_total = has ? lack : j->src == MS_EHENTAI && j->total ? j->total : j->n;
  msave_title[0] = 0; msave_short = 0;
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 512 * 1024); // (it decodes the thumbnails)
  msave_on = 1;
  char m[300];
  if (has) snprintf(m, sizeof m, "Saving the %d missing page%s of \u201c%.200s\u201d", lack, lack == 1 ? "" : "s", j->coll);
  else snprintf(m, sizeof m, "Saving \u201c%.200s\u201d into the vault", j->coll);
  if (pthread_create(&t, &at, msave_main, j) != 0) { msave_on = 0; lv_strings_free(j->urls, j->n); free(j->there); free(j); sfx(SFX_ERROR); say("It couldn't start"); return; }
  pthread_detach(t);
  sfx(SFX_OPEN);
  say(m);
}

// A whole series: every chapter of the book open that isn't in the vault yet, one after another, each a
// comic of its own ("Title – Chapter 3"), on the same thread as a chapter's save
static void msave_series_start(void) {
  if (flag_get(msave_on) || nmsaved) { say("Something's being saved already"); return; } // (over: ms_lack is as that left it, its pages are in the vault)
  if (!loaded_vault) { sfx_nope(); say("Open a vault first: the pages go into it"); return; }
  if (mg.book < 0 || !mg.nch || !mg.ch) { sfx_nope(); say("The chapters are still coming"); return; }
  MSave *j = calloc(1, sizeof *j);
  if (!j || !(j->chaps = calloc(mg.nch, sizeof *j->chaps))) { free(j); sfx_nope(); say(NO_MEMORY); return; }
  j->src = mg.src; j->which = vault_no; j->book = mg.books[mg.book];
  // (the vault's comics whose names begin as this book's do: the whole vault gone through once, not once a chapter)
  char pre[200];
  snprintf(pre, sizeof pre, "%.150s", j->book.title);
  coll_clean(pre);
  const size_t np = strlen(pre);
  struct { unsigned key; int i; } *there = NULL;
  int nthere = 0, cthere = 0;
  for (int i = 0; i < vault.n; i++) {
    const char *c = vault.items[i].collection;
    if (!c || strncmp(c, pre, np)) continue;
    const unsigned key = addr_key(c);
    if (nthere && there[nthere - 1].key == key) continue; // (its next page)
    if (nthere == cthere) {
      void *t = realloc(there, (cthere + 256) * sizeof *there);
      if (!t) { free(there); free(j->chaps); free(j); sfx_nope(); say(NO_MEMORY); return; }
      there = t; cthere += 256;
    }
    there[nthere].key = key; there[nthere++].i = i;
  }
  for (int c = 0; c < mg.nch; c++) {
    char coll[200];
    snprintf(coll, sizeof coll, "%.150s \u2013 %.40s", j->book.title, mg.ch[c].label);
    coll_clean(coll);
    const unsigned key = addr_key(coll);
    int have = 0;
    for (int i = 0; i < nthere && !have; i++) have = there[i].key == key && !strcmp(vault.items[there[i].i].collection, coll);
    if (have && ms_lacks(coll) < 0) continue;
    j->chaps[j->nchaps].part = have;
    snprintf(j->chaps[j->nchaps].id, sizeof j->chaps[0].id, "%s", mg.ch[c].id);
    snprintf(j->chaps[j->nchaps].label, sizeof j->chaps[0].label, "%s", mg.ch[c].label);
    j->nchaps++;
  }
  free(there);
  if (!j->nchaps) { free(j->chaps); free(j); sfx_nope(); say("Every chapter is in the vault already"); return; }
  book_tags(j->book.tags, j->tags, sizeof j->tags);
  snprintf(msave_tags, sizeof msave_tags, "%s", j->tags);
  msave_done = msave_failed = 0; msave_total = 0; msave_title[0] = 0;
  msave_series_n = j->nchaps; msave_series_at = msave_series_ok = msave_short = 0;
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 512 * 1024);
  msave_on = 1;
  char m[260];
  snprintf(m, sizeof m, "Saving %d chapter%s of \u201c%.150s\u201d into the vault", j->nchaps, j->nchaps == 1 ? "" : "s", j->book.title);
  if (pthread_create(&t, &at, msave_main, j) != 0) { msave_on = 0; msave_series_n = 0; free(j->chaps); free(j); sfx(SFX_ERROR); say("It couldn't start"); return; }
  pthread_detach(t);
  sfx(SFX_OPEN);
  say(m);
}
static void mg_start_thread(void) {
  if (mg_thread_on) return;
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 512 * 1024); // (it decodes pages)
  mg_thread_on = pthread_create(&t, &at, mg_main, NULL) == 0;
  np_start(&mg_pics);
}

// ---------- the lists ----------
static int mg_look = 1; // (the pages wanted looked over on the next frame; 2: a chapter just begun)
static uint64_t mg_pages_at; // (when the list of them came)
static void mg_drop_pages(void) {
  for (int k = 0; k < PG_KEPT; k++) { release_tex(mg.ptex[k]); mg.ptex[k] = NULL; mg.ptex_page[k] = -1; }
  if (!mg_look) mg_look = 1;
}
static void mg_drop_textures(void) {
  tray_forget(&mg_tray);
  memset(mg_cov, 0, sizeof mg_cov);
  mg_drop_pages();
  release_tex(mg.big_cover);
  mg.big_cover = NULL;
}
static int mg_english = 1; // (the Filter: English only; on to begin with. The gallery sites have every language: the word added to what's searched. A webtoon site is in English but for its "... Raw" ones: those left out)
static int mg_alone;       // (the list holds a book from elsewhere, not the source's own)
static int mg_fits(int src, const char *title, const char *words) { // (in the list: by its language, and, on a site whose own search finds everything, by the words)
  if (mg_english && LV_MSRC[src].family == MF_SERIES && lv_comic_raw(title)) return 0;
  if (!LV_MSRC[src].whole || !words[0]) return 1;
  char t[400], w[160];
  t[0] = ' '; lv_name_plain(title, t + 1, sizeof t - 1); lv_name_plain(words, w, sizeof w);
  for (char *p = strtok(w, " "); p; p = strtok(NULL, " ")) { char a[164]; snprintf(a, sizeof a, " %s", p); if (!strstr(t, a)) return 0; }
  return 1;
}
// Where a page of a source's list is: what has the words in it, or its newest (at: which page, from 0; MangaDex: from which book on)
static void mg_list_url(int src, const char *words, int order, int at, char *u, size_t cap) {
  char q[160];
  const int all = LV_MSRC[src].family == MF_GALLERY || LV_MSRC[src].family == MF_HHAND || src == MS_EHENTAI; // (it has every language)
  if (mg_english && all && !strstr(words, "english")) snprintf(q, sizeof q, "%s%s%s", words, words[0] ? " " : "", src == MS_EHENTAI ? "language:english" : "english");
  else snprintf(q, sizeof q, "%s", words);
  if (src == MS_MANGADEX) lv_md_list_url(q, 1 /* (always 18+) */, order, at, u, cap);
  else if (src == MS_EHENTAI) lv_eh_list_url(q, at, u, cap);
  else lv_ms_list_url(src, q, at + 1, u, cap);
}
static MoreAgain mg_more;
static void mg_list_more(void) {
  if (!mg.more && mg.lerr[0] && mg.nbooks && more_due(&mg_more)) { mg.more = 1; mg.lerr[0] = 0; mg_more.at = 0; } // (it couldn't be had a while ago)
  if (mg.loading || !mg.more) return;
  char url[1600];
  mg_list_url(mg.src, mg.query, mg.order, mg.src == MS_MANGADEX ? mg.total * LV_MD_PAGE : mg.total, url, sizeof url); // (total: how many pages have been read)
  mg.loading = 1; mg_first = mg.nbooks ? -1 : mg.src;
  mg_push(MJ_LIST, 0, 0, url);
}
static int mg_book_back = S_MANGA;   // (where ○ on a book goes: the list, or the Favourites)
static Flight bfly;                  // (a book's cover, between its card and its page)
static Flight rfly;                  // (the page read, out of that cover and back into it: reader.c)
static int mg_front;                 // (just opened from the book's page: its cover stands for the page until that's here)
static int mg_from_cont;             // (its card is the one in the Continue row)
static int mg_offline_pending;       // (opened to be made available offline: its pages saved once here)
static int msave_from_book;          // (that save: shown as its own screen over the reader, closed when done)
static int fav_toggle_comic(const LvBook *b, int src);
static int fav_find(int kind, const char *page);
// (the list let go, nothing asked for: a book from elsewhere is about to be put in it)
static void mg_search_cancel(void) {
  pthread_mutex_lock(&mgmx);
  mg_gen++;
  mg_off = 1;
  nmjobs = nmcov = 0;
  for (int k = 0; k < nmdone; k++) { free(mdone[k].px.rgba); free(mdone[k].books); free(mdone[k].ch); lv_strings_free(mdone[k].urls, mdone[k].n); }
  nmdone = 0;
  pthread_mutex_unlock(&mgmx);
  mg_drop_textures();
  free(mg.books); mg.books = NULL;
  free(mg.cstate); mg.cstate = NULL;
  mg.nbooks = 0; mg.total = 0; mg.more = 0; mg.loading = 0; mg_first = -1; mg.lerr[0] = mg.err[0] = 0; mg.sel = 0; mg.scroll = 0; mg_alone = 1;
}
static void mg_search(void) {
  pthread_mutex_lock(&mgmx);
  mg_gen++;
  mg_off = 1;
  nmjobs = nmcov = 0;
  for (int k = 0; k < nmdone; k++) { free(mdone[k].px.rgba); free(mdone[k].books); free(mdone[k].ch); lv_strings_free(mdone[k].urls, mdone[k].n); }
  nmdone = 0;
  pthread_mutex_unlock(&mgmx);
  mg_drop_textures();
  free(mg.books); mg.books = NULL;
  free(mg.cstate); mg.cstate = NULL;
  mg.nbooks = 0; mg.total = 0; mg.more = 1; mg.loading = 0; mg.lerr[0] = mg.err[0] = 0; mg.sel = 0; mg.scroll = 0;
  mg_more = (MoreAgain){0, 0}; mg_again = 0; mg_alone = 0;
  mg_list_more();
}
static void cm_open_page(void); // (comics.c)
static int mg_again_gen; // (the list a refresh began)
static int mg_again_how(void) { return screen != S_MANGA || mg_again_gen != mg_gen ? 2 : mg.loading ? 0 : mg.nbooks ? 1 : 2; }
static void manga_open(int src) {
  lv_net_warm(); // (on a thread of its own; the rest on the worker that fetches)
  mg_start_thread();
  if (src != mg.src || !mg.books || mg_alone) { mg.src = src; mg_search(); }
  screen = S_MANGA;
}
static struct { Stage s; int page, how, fine; } mg_in; // (a page on its way into its texture, a slice a frame)
static struct { int page, tries; uint64_t at; char err[120]; } mg_bad[4]; // (the pages that couldn't be had: tried again later)
static struct { int page, w, h, ask; } mg_fine; // (the page zoomed in on, asked for again as big as that: vfine's)
// ----- lists of pages asked for before they're needed (a book's own while its page is looked at, the next chapter's
//       towards the end of this one), and the last ones read, for when they're opened again -----
typedef struct { char url[600], small[8]; char **urls; int n, parts, gen, state; uint64_t at; } MList; // (state: 0 none, 1 asked for, 2 here, 3 not to be had for now. parts: of how many of its gallery pages, E-Hentai)
static MList mg_lists[3];
static void mg_list_drop(MList *l) { lv_strings_free(l->urls, l->n); memset(l, 0, sizeof *l); }
static int mg_list_ok(const MList *l) { // (a site's addresses run out: ten minutes. A bad one: ten seconds)
  const uint64_t age = sceKernelGetProcessTimeWide() - l->at;
  return l->state == 1 ? l->gen == mg_gen && age < 60000000 : l->state == 2 ? age < 600000000 : l->state == 3 && age < 10000000;
}
static MList *mg_list_of(const char *url) {
  for (int k = 0; k < 3; k++) if (mg_lists[k].state && !strcmp(mg_lists[k].url, url)) { if (mg_list_ok(&mg_lists[k])) return &mg_lists[k]; mg_list_drop(&mg_lists[k]); }
  return NULL;
}
static MList *mg_list_room(void) { // (the oldest goes, not one that's on its way)
  MList *l = NULL;
  for (int k = 0; k < 3; k++) if (!(mg_lists[k].state == 1 && mg_list_ok(&mg_lists[k])) && (!l || (l->state && (!mg_lists[k].state || mg_lists[k].at < l->at)))) l = &mg_lists[k];
  if (l) mg_list_drop(l);
  return l;
}
// ----- the pages' small pictures (the gallery sites have them), shown until the pages themselves are here -----
enum { MG_LOWS = 12 };
static struct { int page, state; vita2d_texture *t; } mg_lows[MG_LOWS]; // (page k's place: k % MG_LOWS. state: 0 none, 1 asked for, 2 here, 3 there's none)
static vita2d_texture *mg_rd_low(int k) { return k >= 0 && mg_lows[k % MG_LOWS].page == k ? mg_lows[k % MG_LOWS].t : NULL; }
static void mg_low_drop(void) { for (int k = 0; k < MG_LOWS; k++) { release_tex(mg_lows[k].t); mg_lows[k].t = NULL; mg_lows[k].state = 0; mg_lows[k].page = -1; } }
static void mg_low_ask(int page) {
  if (!mg.small[0] || page < 0 || page >= mg.npages) return;
  const int k = page % MG_LOWS;
  if (mg_lows[k].page == page && mg_lows[k].state) return;
  release_tex(mg_lows[k].t);
  mg_lows[k].t = NULL; mg_lows[k].page = page; mg_lows[k].state = 1;
  char url[600];
  const char *dot = strrchr(mg.pages[page], '.');
  if (!dot || (size_t)(dot - mg.pages[page]) + 12 > sizeof url) { mg_lows[k].state = 3; return; }
  snprintf(url, sizeof url, "%.*st.%s", (int)(dot - mg.pages[page]), mg.pages[page], mg.small);
  mg_push(MJ_LOW, page, mg_seq, url);
}
static void mg_free_pages(int on) { // (on: into another one, whose files may be on their way already)
  pthread_mutex_lock(&mgmx);
  mg_seq++;
  if (mg_on_kind == MJ_PAGES) mg_off = 1;
  int n = 0;
  for (int k = 0; k < nmjobs; k++) if (mjobs[k].kind != MJ_PAGES) mjobs[n++] = mjobs[k];
  nmjobs = n;
  n = 0;
  for (int k = 0; k < nmcov; k++) if (mcov[k].kind != MJ_LOW) mcov[n++] = mcov[k];
  nmcov = n;
  pthread_mutex_unlock(&mgmx);
  if (!on) pg_want(NULL, 0, 0);
  stage_drop(&mg_in.s);
  fine_drop(&vfine);
  mg_fine.ask = 0;
  MList *l = mg.npages && mg.list_url[0] && !mg_list_of(mg.list_url) ? mg_list_room() : NULL;
  if (l) { // (kept for a while: opened again, it's there at once)
    snprintf(l->url, sizeof l->url, "%s", mg.list_url); snprintf(l->small, sizeof l->small, "%s", mg.small);
    l->urls = mg.pages; l->n = mg.npages; l->parts = mg.gallery_p; l->state = 2; l->at = mg_pages_at;
  } else lv_strings_free(mg.pages, mg.npages);
  mg.pages = NULL;
  free(mg.pinfo); mg.pinfo = NULL;
  mg.npages = 0; mg.small[0] = mg.list_url[0] = 0;
  mg.tall = 0; mg_shown = 0;
  memset(mg_bad, 0, sizeof mg_bad);
  mg_drop_pages();
  mg_low_drop();
  mg_look = 2;
}
static void mg_ask_chapters(int k) { // (the open book's: its place on the site, the worker makes the address)
  mg.err[0] = 0;
  mg.ch_loading = mg_chapters(mg.src);
  if (mg.ch_loading) mg_push(MJ_CHAPTERS, k, 0, mg.books[k].id);
}
typedef struct { char src[32], id[200], title[160], cover[400], chid[200], chlabel[80], slug[240], token[16]; int page; long long at; int total; } Prog; // (where a book was left: below. total: its pages, 0 not known; slug: a comic of the catalogue's, comics.c; token: E-Hentai's key to it)
// A book's cover on its page: where, and how large (a comic of the catalogue's has it elsewhere on its page: comics.c)
static struct { float x, y, w, h; } bkc = {34, 64, MG_BIG_W, MG_BIG_H};
static int cb_on;                    // (comics.c: the page is that of a comic of the catalogue's,
static Prog *cb_noted(Prog *g);      //  and what's kept of the reading has its name)
static unsigned cb_key;              // (opened from the Comics page: what its card there is known by, or 0)
static int mg_stub;                  // (gone on with where it was left: only that chapter's known yet, all of them are asked for once its pages are here)
static int mg_play_pending;          // (to be read as soon as its chapters are here)
static int rd_over;                  // (the page the reader was opened straight from: it's behind it while the cover's on its way out)
static void draw_comic(void); static void cb_tick(void); static const char *cb_hop(void); static void cb_hop_anew(void); static vita2d_texture *cb_small(void);
static uintptr_t book_key(void) { return cb_key ? cb_key : addr_key(mg.books[mg.book].id); }
static void mg_book_begin(int k) {
  mg.book = k; mg_book_at = now_at(); mg_from_cont = mg_stub = mg_play_pending = rd_over = 0;
  fly_end(&bfly); fly_end(&rfly);
  free(mg.ch); mg.ch = NULL;
  mg.nch = 0; mg.ch_sel = 0; mg.ch_scroll = 0;
  release_tex(mg.big_cover); mg.big_cover = NULL; mg_big_none = 0;
  mg_push(MJ_BIGCOVER, k, 0, mg.books[k].cover);
  screen = S_BOOK;
}
static void mg_open_book(int k) {
  cb_on = 0; cb_key = 0; bkc = (typeof(bkc)){34, 64, MG_BIG_W, MG_BIG_H};
  mg_book_begin(k);
  mg_ask_chapters(k);
}
// Every chapter of a book gone on with, where only the one that's read was known (l is taken): it stays that one
static void mg_chs_come(LvChapter *l, int n) {
  const LvChapter was = mg.ch[0];
  const float no = lv_chapter_no(was.label);
  int at = -1;
  for (int k = 0; k < n && at < 0; k++) if (!strcmp(l[k].id, was.id)) at = k;
  for (int k = 0; k < n && at < 0 && no >= 0; k++) if (lv_chapter_no(l[k].label) == no) at = k; // (its address has changed)
  if (at < 0) { // (it isn't among them any more: put where it belongs)
    LvChapter *t = realloc(l, (size_t)(n + 1) * sizeof *l);
    if (!t) { free(l); return; }
    l = t; at = 0;
    while (at < n && (no < 0 || lv_chapter_no(l[at].label) < no)) at++;
    memmove(l + at + 1, l + at, (size_t)(n - at) * sizeof *l);
    l[at] = was; n++;
  }
  free(mg.ch); mg.ch = l; mg.nch = n;
  mg.chapter = mg.ch_sel = at;
  mg_stub = 0; mg_ch_at = now_at();
}
static int mg_dir = 1; // (which way the pages are turned: +1, -1)
static void mg_ahead_stop(void) { // (another one's wanted now: those asked for ahead are let go of)
  pthread_mutex_lock(&mgmx);
  int n = 0;
  for (int k = 0; k < nmjobs; k++) if (mjobs[k].kind != MJ_AHEAD) mjobs[n++] = mjobs[k];
  nmjobs = n;
  if (mg_on_kind == MJ_AHEAD) mg_off = 1;
  pthread_mutex_unlock(&mgmx);
  for (int k = 0; k < 3; k++) if (mg_lists[k].state == 1) mg_list_drop(&mg_lists[k]);
}
static void msave_start(void);
// (a list of pages, come: the reader's. E-Hentai: a gallery page adds its share of the picture pages)
static void mg_pages_come(char **urls, int n, const char *small) {
  mg.pages_loading = 0;
  char **np = realloc(mg.pages, (mg.npages + n) * sizeof *np);
  if (np) mg.pages = np;
  void *ni = np ? realloc(mg.pinfo, (mg.npages + n) * sizeof *mg.pinfo) : NULL;
  if (ni) {
    mg.pinfo = ni; memset(mg.pinfo + mg.npages, 0, n * sizeof *mg.pinfo);
    memcpy(mg.pages + mg.npages, urls, n * sizeof *np); mg.npages += n; free(urls);
    mg.gallery_p++;
    snprintf(mg.small, sizeof mg.small, "%s", small);
  } else { lv_strings_free(urls, n); snprintf(mg.err, sizeof mg.err, NO_MEMORY); }
  if (!mg_look) mg_look = 1;
  // (opened to be made available offline: saved now there's a list of pages)
  if (mg_offline_pending && mg.npages) { mg_offline_pending = 0; msave_from_book = 1; msave_start(); }
}
// Where a chapter's list of pages is (or the book's, when it has none); how many there are, 0 not said yet
static int mg_pages_url(int chapter, char *url, size_t cap) {
  const LvMSrc *ms = &LV_MSRC[mg.src];
  if (mg.src == MS_MANGADEX) { lv_md_pages_url(mg.ch[chapter].id, url, cap); return mg.ch[chapter].pages; }
  if (mg.src == MS_EHENTAI) { lv_eh_gallery_url(&mg.books[mg.book], 0, url, cap); return mg.books[mg.book].pages; }
  // the others: a gallery's page, HentaiHand's API, a series' chapter or a single gallery's page
  if (ms->family == MF_HHAND) snprintf(url, cap, "%s/api/comics/%s/images", ms->base, mg.books[mg.book].id);
  else lv_ms_url(mg.src, mg_chapters(mg.src) && mg.ch && chapter < mg.nch ? mg.ch[chapter].id : mg.books[mg.book].id, url, cap);
  return 0; // (counted when they come)
}
static int mg_list_take(const char *url, MList *l) { // (it's here: 1, and it's the caller's)
  MList *at = mg_list_of(url);
  if (!at || at->state != 2) return 0;
  *l = *at; memset(at, 0, sizeof *at);
  return 1;
}
static void mg_read(int chapter) {
  if (screen == S_BOOK && cfg.cintro && !mg_offline_pending && !msave_from_book && mg.book >= 0 && mg.book < mg.nbooks) { // (out of its cover)
    fly_end(&bfly);
    fly_out(&rfly, book_key());
    turn_own = mg_front = 1;
  } else if (screen == S_BOOK || chapter != mg.chapter) mg_front = 0;
  char url[600];
  const int total = mg_pages_url(chapter, url, sizeof url);
  MList l;
  int here = mg_list_take(url, &l);
  mg_free_pages(here);
  if (!here) here = mg_list_take(url, &l); // (read again: what was just let go of)
  snprintf(mg.list_url, sizeof mg.list_url, "%s", url);
  mg.chapter = chapter;
  mg.page = 0; mg_dir = 1;
  mg.err[0] = 0;
  mg.gallery_p = 0;
  mg.pages_loading = 1;
  mg.pages_total = total;
  screen = S_READER;
  if (here) {
    mg_pages_at = l.at;
    mg.gallery_p = l.parts > 1 ? l.parts - 1 : 0;
    mg_pages_come(l.urls, l.n, l.small);
  } else if (!mg_list_of(url) || mg_list_of(url)->state == 3) { mg_ahead_stop(); mg_push(MJ_PAGES, mg.book, chapter, url); } // (else it's on its way: MJ_AHEAD)
}
// A list of pages asked for before it's needed: 1 it's here, *l
static int mg_ahead(int chapter, MList **l) {
  char url[600];
  mg_pages_url(chapter, url, sizeof url);
  if ((*l = mg_list_of(url))) return (*l)->state == 2;
  if (!(*l = mg_list_room())) return 0;
  snprintf((*l)->url, sizeof (*l)->url, "%s", url);
  (*l)->state = 1; (*l)->gen = mg_gen; (*l)->at = sceKernelGetProcessTimeWide();
  mg_push(MJ_AHEAD, (int)(*l - mg_lists), pc_hash(url), url);
  return 0;
}
static void mg_file_want(PgWant *w, const char *url) { memset(w, 0, sizeof *w); w->src = mg.src; w->page = -1; snprintf(w->url, sizeof w->url, "%s", url); }
// The book whose page is looked at, a moment after it's opened: its list of pages, and the files of the two it opens at
static void mg_book_ahead(int chapter, int page) {
  MList *l;
  if (!mg_ahead(chapter, &l)) return;
  PgWant w[2];
  int n = 0;
  for (int k = page < l->n ? page : 0; k < l->n && n < 2; k++) mg_file_want(&w[n++], l->urls[k]);
  pg_want(w, n, 1); // (the one it opens at first, then the other)
}
// The next strip, cut ahead: while the pages of this one are read, the next one (a few pages on) is
// downloaded and cut on a thread of its own, so turning onto it doesn't wait seconds for the cut
static char strip_pf_url[640];
static volatile int strip_pf_busy;
static void *strip_pf_main(void *arg) {
  char *url = arg;
  char base[700];
  int k, rows, total;
  if (lv_band_of(url, base, sizeof base, &k, &rows, &total)) {
    LvHttp *h = lv_http_new();
    uint8_t *b = NULL; size_t n = 0; const char *err = NULL;
    if (h && mg_fetch_band(h, base, k, rows, total, NULL, &b, &n, &err)) free(b);
    LOG("strip cut ahead: %s\n", base);
    lv_http_free(h);
  }
  free(url);
  strip_pf_busy = 0;
  return NULL;
}
static void strip_prefetch(int page) {
  if (strip_pf_busy || page < 0 || page >= mg.npages) return;
  char cur[700], next[700];
  int k, rows, total;
  if (!lv_band_of(mg.pages[page], cur, sizeof cur, &k, &rows, &total)) return;
  for (int q = page + 1; q < mg.npages && q <= page + 40; q++) { // (from the strip's first page on: the next one is ready long before it's reached)
    if (!lv_band_of(mg.pages[q], next, sizeof next, &k, &rows, &total) || !strcmp(next, cur)) continue;
    if (!strcmp(next, strip_pf_url)) return; // (asked already)
    uint8_t *b = NULL; size_t n = 0;
    if (strip_copy(next, 0, &b, &n)) { free(b); return; } // (cut already)
    snprintf(strip_pf_url, sizeof strip_pf_url, "%s", next);
    char *url = strdup(mg.pages[q]);
    if (!url) return;
    strip_pf_busy = 1;
    pthread_t t;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 256 * 1024);
    if (pthread_create(&t, &at, strip_pf_main, url) == 0) pthread_detach(t);
    else { free(url); strip_pf_busy = 0; }
    return;
  }
}
// Where a page is kept: 0 the one shown, then those around it (pg_around); -1: nowhere
static int mg_two;
static const signed char *mg_around(void) { return pg_around(mg_two, mg_dir); }
static int mg_kept(void) { return pg_kept(rd_how(LV_MSRC[mg.src].kind == MK_HWEBTOON), mg.tall); }
static int mg_place(int page) {
  const signed char *at = mg_around();
  for (int k = 0, n = mg_kept(); k < n; k++) if (mg.page + at[k] == page) return k;
  return -1;
}
// (another page is shown: those kept each to its place from there, the others let go)
static void mg_replace(void) {
  vita2d_texture *t[PG_KEPT];
  int page[PG_KEPT], how[PG_KEPT];
  memcpy(t, mg.ptex, sizeof t); memcpy(page, mg.ptex_page, sizeof page); memcpy(how, mg.ptex_how, sizeof how);
  for (int k = 0; k < PG_KEPT; k++) { mg.ptex[k] = NULL; mg.ptex_page[k] = -1; }
  for (int j = 0; j < PG_KEPT; j++) {
    int k = t[j] ? mg_place(page[j]) : -1;
    if (k < 0) release_tex(t[j]);
    else { mg.ptex[k] = t[j]; mg.ptex_page[k] = page[j]; mg.ptex_how[k] = how[j]; }
  }
}
static vita2d_texture *mg_rd_full(int k) { const int p = mg_place(k); return p >= 0 && mg.ptex_page[p] == k ? mg.ptex[p] : NULL; }
static int mg_bad_of(int page) { for (int k = 0; k < 4; k++) if (mg_bad[k].tries && mg_bad[k].page == page) return k; return -1; }
static void mg_failed(int page, const char *err) {
  int k = mg_bad_of(page);
  if (k < 0) { k = 0; for (int j = 1; j < 4; j++) if (mg_bad[j].at < mg_bad[k].at) k = j; mg_bad[k].page = page; mg_bad[k].tries = 0; }
  mg_bad[k].tries++; mg_bad[k].at = sceKernelGetProcessTimeWide();
  snprintf(mg_bad[k].err, sizeof mg_bad[k].err, "%s", err);
}
// (here, going into its texture, or it failed a moment ago: not asked for)
static int mg_has(int page, int how) {
  const int k = mg_place(page), bad = mg_bad_of(page);
  if (k >= 0 && mg.ptex[k] && mg.ptex_page[k] == page && mg.ptex_how[k] == how) return 1;
  if (mg_in.s.t && !mg_in.fine && mg_in.page == page && mg_in.how == how) return 1;
  return bad >= 0 && sceKernelGetProcessTimeWide() - mg_bad[bad].at < 3000000ull << (mg_bad[bad].tries < 5 ? mg_bad[bad].tries - 1 : 4); // (3 s, 6, 12, .. 48)
}
// The pages wanted (comic_pages.c fetches and makes them): the one shown first, then those around it, then the files of
// those further on. Worked out afresh each time, so one turned past isn't fetched any more.
static void mg_ask_pages(int how) {
  enum { FILES = 8 }; // (that many pages on)
  static PgWant w[PG_WANTS];
  const signed char *at = mg_around();
  const int kept = mg_kept(), on = mg_two || how & 2 ? 2 : 1; // (on: how many are on the screen; read as a strip, the next one's top too)
  int n = 0, shown = 0, last = mg.page;
  memset(w, 0, sizeof w);
  for (int k = 0; k < PG_KEPT + FILES + 1 && n < PG_WANTS - 1; k++) {
    if (k == on && mg_fine.ask && mg_fine.ask == vfine.ask && mg_fine.page < mg.npages) { // (its file's here already: before the pages to come)
      mg_file_want(&w[n], mg.pages[mg_fine.page]);
      w[n].page = mg_fine.page; w[n].how = how; w[n].seq = mg_seq; w[n].pic = 1; w[n].w = mg_fine.w; w[n].h = mg_fine.h; w[n++].fine = mg_fine.ask;
    }
    const int pic = k < kept, p = pic ? mg.page + at[k] : last + mg_dir;
    if (pic ? mg_dir > 0 ? p > last : p < last : 1) last = p;
    if (p < 0 || p >= mg.npages || (p - mg.page) * mg_dir > FILES || (pic && mg_has(p, how))) continue;
    mg_file_want(&w[n], mg.pages[p]);
    if (pic) { w[n].page = p; w[n].how = how; w[n].seq = mg_seq; w[n].pic = 1; if (k < on && n == shown) shown++; }
    n++;
  }
  // (near its end: the next chapter's first page)
  MList *l;
  if (mg_chapters(mg.src) && mg.chapter + 1 < mg.nch && mg.npages && mg.page + 5 >= mg.npages && mg.npages >= mg.pages_total && mg_ahead(mg.chapter + 1, &l) && l->n) mg_file_want(&w[n++], l->urls[0]);
  pg_want(w, n, shown);
  // (their small ones: the page shown's at once, the others' once it's here)
  if (mg.small[0]) {
    if (mg_rd_full(mg.page)) for (int d = 8; d >= -2; d--) mg_low_ask(mg.page + d * mg_dir);
    mg_low_ask(mg.page);
  }
}
// (a page's picture, or the word that it can't be had)
static void mg_page_come(PgDone *d) {
  const PgWant *w = &d->of;
  if (!mg_look) mg_look = 1;
  if (w->seq == mg_seq && w->page >= 0 && w->page < mg.npages && (!w->fine || w->fine == vfine.ask)) { // (else another chapter's)
    int bad = mg_bad_of(w->page), here = d->px.rgba != NULL;
    if (w->fine) mg_fine.ask = 0;
    else if (here) {
      const float tall = mg.pinfo[w->page].tall = (float)d->px.h / d->px.w;
      if (tall > 0.9f) mg.tall = tall;
      mg_shown = 1;
      mg.pinfo[w->page].w = d->own < 32767 ? d->own : 32767;
      if (bad >= 0) mg_bad[bad].tries = 0;
    }
    if (here && (w->fine || mg_place(w->page) >= 0)) {
      here = stage_put(&mg_in.s, tex_raw(d->px.w, d->px.h), &d->px);
      mg_in.page = w->page; mg_in.how = w->how; mg_in.fine = w->fine;
    }
    if (!here && w->fine) fine_take(&vfine, NULL);
    else if (!here) mg_failed(w->page, d->px.rgba ? "No memory for this page" : d->err);
  }
  free(d->px.rgba);
}
static void mg_take(void) {
  if (mg_in.s.t) { // (the page shown gets more of the frame than one to come)
    vita2d_texture *t = stage_step(&mg_in.s, sceKernelGetProcessTimeWide(), !mg_in.fine && (mg_in.page == mg.page || !mg_rd_full(mg.page)) ? 4000 : 2000);
    int k = mg_place(mg_in.page);
    if (t && mg_in.fine && mg_in.fine == vfine.ask) fine_take(&vfine, t);
    else if (t && (mg_in.fine || k < 0)) release_tex(t); // (turned past meanwhile)
    else if (t) { release_tex(mg.ptex[k]); mg.ptex[k] = t; mg.ptex_page[k] = mg_in.page; mg.ptex_how[k] = mg_in.how; }
  }
  for (PgDone d; !mg_in.s.t && !frame_busy() && pg_take(&d);) mg_page_come(&d); // (a page at a time)
  if (!nmdone || !lock_now(&mgmx)) return; // (nothing come: no lock)
  int n = nmdone < 6 ? nmdone : 6;
  MDone got[16];
  memcpy(got, mdone, n * sizeof *got);
  memmove(mdone, mdone + n, (nmdone - n) * sizeof *mdone);
  nmdone -= n;
  if (n) { pthread_cond_broadcast(&mgcv); if (nmcov) np_wake(&mg_pics); } // (room again: a worker waiting to hand one over carries on)
  pthread_mutex_unlock(&mgmx);
  for (int k = 0; k < n; k++) {
    MDone *d = &got[k];
    // (this frame's done enough: the rest back at the front, for the next)
    if (k > 0 && frame_busy()) {
      pthread_mutex_lock(&mgmx);
      int rest = n - k;
      if (nmdone + rest <= MDONE) { memmove(mdone + rest, mdone, nmdone * sizeof *mdone); memcpy(mdone, got + k, rest * sizeof *got); nmdone += rest; pthread_mutex_unlock(&mgmx); break; }
      pthread_mutex_unlock(&mgmx); // (no room to put them back: done now after all)
    }
    if (d->gen != mg_gen) { free(d->px.rgba); free(d->books); free(d->ch); lv_strings_free(d->urls, d->n); continue; }
    switch (d->kind) {
      case MJ_LIST:
        mg.loading = 0; mg_first = -1;
        if (d->n < 0) { snprintf(mg.lerr, sizeof mg.lerr, "%s", d->err); mg.more = 0; more_failed(&mg_more, d->a); }
        else {
          mg_more = (MoreAgain){0, 0};
          LvBook *nb = realloc(mg.books, (mg.nbooks + d->n + 1) * sizeof *nb);
          signed char *nc = realloc(mg.cstate, mg.nbooks + d->n + 1);
          if (nb) mg.books = nb;
          if (nc) mg.cstate = nc;
          if (nb && nc) {
            int fresh = 0, left_out = 0;
            for (int i = 0; i < d->n && mg.nbooks < MG_MAX; i++) {
              if (!mg_fits(mg.src, d->books[i].title, mg.query)) { left_out++; continue; }
              int dup = 0; // (already in the list: a site that hands its last page out again past the end)
              for (int j = mg.nbooks - 1; j >= 0 && j >= mg.nbooks - 400 && !dup; j--) dup = !strcmp(mg.books[j].id, d->books[i].id);
              if (dup) continue;
              mg.books[mg.nbooks] = d->books[i]; mg_cov[mg.nbooks] = (PicRef){0}; mg.cstate[mg.nbooks++] = 0; fresh++;
            }
            if (!fresh && !left_out) d->n = 0; // (nothing new: treated as the end below)
            // (all of a page left out: the page after it's asked for, eight such in a row at most)
            static int bare;
            if (!mg.total++ || d->n) bare = 0;
            const int on = d->n > 0 || (d->left && ++bare < 8);
            if (mg.src == MS_MANGADEX) mg.more = on && mg.total * LV_MD_PAGE < d->total && mg.nbooks < MG_MAX;
            else {
              mg.more = on && mg.nbooks < MG_MAX;
              // (a source whose list or search is one page only)
              const LvMSrc *ms = &LV_MSRC[mg.src];
              if (mg.src != MS_EHENTAI && (mg.query[0] ? !strstr(ms->search, "%d") : !ms->list)) mg.more = 0;
              // (a page that brought nothing new: the site showing its first page again past its end)
              if (mg.src != MS_EHENTAI && d->n > 0 && !left_out && mg.nbooks >= d->n) {
                int fresh = 0;
                for (int i = 0; i < d->n && !fresh; i++) { fresh = 1; for (int q = 0; q < mg.nbooks - d->n && fresh; q++) if (!strcmp(mg.books[q].id, d->books[i].id)) fresh = 0; }
                if (!fresh) mg.more = 0;
              }
            }
          }
        }
        free(d->books);
        break;
      case MJ_COVER: {
        d->a += mg_moved - d->moved;
        if (!mg.cstate || d->a < 0 || d->a >= mg.nbooks) { free(d->px.rgba); break; }
        if (!d->px.rgba) { mg.cstate[d->a] = 3; break; }
        mg_cov[d->a] = tray_keep(&mg_tray, &d->px, MG_CH + 2 * CARD_GROW);
        mg.cstate[d->a] = mg_cov[d->a].id ? 2 : 0; // (no room just now: asked for again)
        free(d->px.rgba);
        break;
      }
      case MJ_BIGCOVER:
        if (d->a == mg.book && d->px.rgba) { release_tex(mg.big_cover); mg.big_cover = upload(&d->px); mg_big_at = now_at(); }
        if (d->a == mg.book) mg_big_none = !mg.big_cover;
        free(d->px.rgba);
        break;
      case MJ_PCOVER: pcov_done(d->a, d->b, &d->px); free(d->px.rgba); break;
      case MJ_CHAPTERS:
        mg.ch_loading = 0;
        if (d->a == mg.book && mg_stub && mg.nch) { if (d->n > 0) mg_chs_come(d->ch, d->n); else free(d->ch); } // (none: the one there is, still)
        else if (d->a == mg.book) {
          free(mg.ch); mg.ch = d->ch; mg.nch = d->n < 0 ? 0 : d->n; mg_ch_at = now_at();
          if (d->n < 0) snprintf(mg.err, sizeof mg.err, "%s", d->err);
        }
        else free(d->ch);
        break;
      case MJ_PAGES:
        if (d->seq != mg_seq || d->a != mg.book || screen != S_READER) { lv_strings_free(d->urls, d->n); break; }
        if (d->n <= 0) { mg.pages_loading = 0; snprintf(mg.err, sizeof mg.err, "%s", d->n < 0 ? d->err : "No pages"); lv_strings_free(d->urls, d->n); break; }
        if (!mg.npages) mg_pages_at = sceKernelGetProcessTimeWide();
        mg_pages_come(d->urls, d->n, d->err);
        break;
      case MJ_AHEAD: {
        MList *l = &mg_lists[d->a];
        if (l->state != 1 || pc_hash(l->url) != d->b) { lv_strings_free(d->urls, d->n); break; }
        l->at = sceKernelGetProcessTimeWide();
        l->state = d->n > 0 ? 2 : 3;
        if (d->n > 0) { l->urls = d->urls; l->n = d->n; l->parts = 1; snprintf(l->small, sizeof l->small, "%.7s", d->err); }
        else lv_strings_free(d->urls, d->n);
        if (screen == S_READER && mg.pages_loading && !mg.npages && !strcmp(mg.list_url, l->url)) { // (it's waited for by now)
          if (l->state == 3) mg_push(MJ_PAGES, mg.book, mg.chapter, mg.list_url);
          else { mg_pages_at = l->at; memset(l, 0, sizeof *l); mg_pages_come(d->urls, d->n, d->err); }
        }
        break;
      }
      case MJ_LOW: {
        const int k = d->a % MG_LOWS;
        if (d->b == mg_seq && mg_lows[k].page == d->a && mg_lows[k].state == 1) { mg_lows[k].t = d->px.rgba ? upload(&d->px) : NULL; mg_lows[k].state = mg_lows[k].t ? 2 : 3; }
        free(d->px.rgba);
        break;
      }
    }
  }
}

// ---------- the covers ----------
static vita2d_texture *mg_cover(int i) {
  vita2d_texture *t = tray_tex(&mg_tray, mg_cov[i]);
  if (!t && mg.cstate && mg.cstate[i] == 2) mg.cstate[i] = 0; // (it's made room for others)
  return t;
}
// A book's cover goes from its card to its place on the book's page, and home again: the card's own picture until the
// big one is here. (All of a cover: its shadow, its rim, the picture. g: where that place is meanwhile)
#define BK_X bkc.x
#define BK_Y bkc.y
static vita2d_texture *fav_cover(const char *page); // (favs.c: a favourite's, when it's here)
static vita2d_texture *book_small(void) {
  if (mg.book < 0 || mg.book >= mg.nbooks) return NULL;
  if (cb_on) return cb_small();
  vita2d_texture *t = mg_cover(mg.book);
  if (!t) t = fav_cover(mg.books[mg.book].id);
  for (int s = 0; s < PC_N && !t; s++) if (pcov[s].state == 2 && !strcmp(pcov[s].url, mg.books[mg.book].cover)) t = pcov[s].t;
  return t;
}
static void book_cover(Group g) {
  GROUP_TO(g);
  const float bw = bkc.w, bh = bkc.h;
  rrect(BK_X - 3, BK_Y + 5, bw + 6, bh + 4, 16, RGBA(0, 0, 0, 120));
  rrect(BK_X - 3, BK_Y - 3, bw + 6, bh + 6, 16, with_alpha(TEXT, 40));
  const float in_ = mg.big_cover ? cv_soft(run(mg_big_at, 16)) : 0;
  if (in_ < 1) {
    vita2d_texture *s = book_small();
    if (s) draw_cover_round(s, BK_X, BK_Y, bw, bh, 13, 0xFFFFFFFFu);
    else { blank_card(BK_X, BK_Y, bw, bh, 13, mg_big_none ? "No cover" : NULL); if (!mg.big_cover && !mg_big_none) spinner(BK_X + bw / 2, BK_Y + bh / 2, 16); }
  }
  if (mg.big_cover) draw_cover_round(mg.big_cover, BK_X, BK_Y, bw, bh, 13, RGBA(255, 255, 255, (int)(255 * in_)));
}
static Group book_at(const Place *p, float a) { // (that place, laid over p)
  const float sc = p->w / bkc.w;
  return (Group){sc, p->x + p->w / 2 - sc * (BK_X + bkc.w / 2), p->y + p->h / 2 - sc * (BK_Y + bkc.h / 2), a};
}
// (a book's just been opened from a card, r as it lies on the screen: its cover sets off from there)
static int book_soft; // (it comes up out of something else than its card: a banner)
static void book_fly(Rect r, int cont) {
  book_soft = 0;
  if (mg.book < 0 || mg.book >= mg.nbooks) return;
  mg_from_cont = cont;
  fly_out(&bfly, book_key());
  bfly.card = r; bfly.seen = drawn_no;
}
// On the book's page: in its place, or on its way (1; *p, where it is): then it's drawn over the page, once that is
static int book_put(Place *p) {
  *p = (Place){BK_X, BK_Y, bkc.w, bkc.h, 0, 1};
  if (bfly.phase == FLY_OUT) bfly.seen = drawn_no;
  const int flying = bfly.phase == FLY_OUT, away = fly_card(&rfly, book_key(), BK_X, BK_Y, bkc.w, bkc.h); // (away: in the reader, or on its way back from there)
  fly_place(&bfly, p);
  if (!flying && !away) book_cover(grp);
  return flying;
}
static void book_over(int flying, const Place *p) {
  if (flying) { // (over the page it came from, as that goes)
    turn_old();
    SOFT(1);
    book_cover(book_at(p, book_soft ? cv_soft(cv_part(bfly.u.x, 0.02f, 0.45f)) : 1));
  }
  if (!page_behind && rfly.phase == FLY_HOME) { // (the page read, into the cover)
    vita2d_texture *t = mg.big_cover ? mg.big_cover : book_small();
    fly_home_draw(&rfly, t, t ? vita2d_texture_get_width(t) : 0, t ? vita2d_texture_get_height(t) : 0);
  }
}
static void book_leave(int to, int home) { // (home: its cover goes back to its card there)
  sfx(SFX_BACK);
  pg_want(NULL, 0, 0);
  if (rfly.phase == FLY_HOME && rfly.now.w > 1) bfly.was = rfly.now; // (not there yet: on from where it is)
  fly_end(&rfly);
  if (home) { fly_home(&bfly, book_key(), NULL, NULL); bfly.dim = 0; }
  screen = to; mg_book_back = S_MANGA; mg_offline_pending = mg_play_pending = 0;
}
// Home, over the page its card is on (drawn just before the tab bar)
static void book_fly_draw(void) {
  if (bfly.phase != FLY_HOME) return;
  const int has = bfly.seen != 0; // (its card's in sight)
  const float g = run(bfly.at, has ? 22 : 15);
  if (g >= 1 || mg.book < 0) { fly_end(&bfly); return; }
  turn_old(); // (over the book's page, as that goes)
  const Place c = {bfly.card.x, bfly.card.y, bfly.card.w, bfly.card.h, 0, 1};
  Place p = bfly.was;
  if (has) p = place_mix(&bfly.was, &c, spring(&bfly.u, 1, 0.36f, 1, 0.001f));
  else { p.y += 26 * cv_in2(g); p.w *= 1 - 0.14f * cv_out2(g); p.x += (bfly.was.w - p.w) / 2; }
  SOFT(1);
  book_cover(book_at(&p, has ? 1 - cv_soft(cv_part(g, 0.72f, 1)) : 1 - cv_out2(g)));
}
// ---------- where each book was left: picked up again (ux0:data/LWDV00001/comic_progress.tsv) ----------
// A line each, the most recent first: the source, the book (its address, title, cover), the chapter
// (its address and label) and the page. Kept as reading goes, written a second after the last change.
#define PROG_MAX 60
static Prog *prog;
static int nprog, prog_loaded;
static unsigned prog_dirty_at, prog_ver; // (prog_ver: one more each time they change)
static int mg_resume_page = -1; // (a chapter opened to pick up from here: its page, once its pages are in)
static void prog_field(char *dst, size_t cap, const char *src) { snprintf(dst, cap, "%s", src); for (char *p = dst; *p; p++) if (*p == '\t' || *p == '\n' || *p == '\r') *p = ' '; }
static void prog_load(void) {
  if (prog_loaded) return;
  prog_loaded = 1; prog_ver++;
  prog = calloc(PROG_MAX, sizeof *prog);
  if (!prog) return;
  Lines f = kept_lines(DATA "/comic_progress.tsv");
  char line[1600];
  while (nprog < PROG_MAX && line_next(&f, line, sizeof line)) {
    line[strcspn(line, "\r\n")] = 0;
    char *c[11] = {0};
    int k = 0;
    for (char *p = line; k < 11; k++) { c[k] = p; p = strchr(p, '\t'); if (!p) { k++; break; } *p++ = 0; }
    if (k < 8) continue; // (a ninth, the pages, a tenth, the catalogue's name for it, and E-Hentai's key are new: a line without them still read)
    Prog *g = &prog[nprog++];
    snprintf(g->src, sizeof g->src, "%s", c[0]); snprintf(g->id, sizeof g->id, "%s", c[1]); snprintf(g->title, sizeof g->title, "%s", c[2]);
    snprintf(g->cover, sizeof g->cover, "%s", c[3]); snprintf(g->chid, sizeof g->chid, "%s", c[4]); snprintf(g->chlabel, sizeof g->chlabel, "%s", c[5]);
    g->page = atoi(c[6]); g->at = atoll(c[7]); g->total = c[8] ? atoi(c[8]) : 0;
    snprintf(g->slug, sizeof g->slug, "%s", c[9] ? c[9] : ""); snprintf(g->token, sizeof g->token, "%s", c[10] ? c[10] : "");
    if (g->page < 0) g->page = 0;
    if (g->total < 0 || g->total > 100000) g->total = 0;
  }
  lines_end(&f);
}
static void prog_write(void) {
  prog_dirty_at = 0;
  MemF f = {0};
  for (int k = 0; k < nprog; k++) mf_printf(&f, "%s\t%s\t%s\t%s\t%s\t%s\t%d\t%lld\t%d%s%s%s%s\n", prog[k].src, prog[k].id, prog[k].title, prog[k].cover, prog[k].chid, prog[k].chlabel, prog[k].page, prog[k].at, prog[k].total, prog[k].slug[0] || prog[k].token[0] ? "\t" : "", prog[k].slug, prog[k].token[0] ? "\t" : "", prog[k].token);
  file_save(DATA "/comic_progress.tsv", &f);
}
static int prog_find(const char *src, const char *id) {
  prog_load();
  for (int k = 0; k < nprog; k++) if (!strcmp(prog[k].src, src) && !strcmp(prog[k].id, id)) return k;
  return -1;
}
// (the reader's page: noted for its book, which goes to the front)
static void prog_note(void) {
  if (mg.book < 0 || mg.book >= mg.nbooks || (!prog_loaded && (prog_load(), !prog))) return;
  if (!prog) return;
  LvBook *b = &mg.books[mg.book];
  int k = prog_find(LV_MSRC[mg.src].name, b->id);
  Prog g;
  memset(&g, 0, sizeof g);
  if (k >= 0) g = prog[k];
  prog_field(g.src, sizeof g.src, LV_MSRC[mg.src].name); prog_field(g.id, sizeof g.id, b->id);
  prog_field(g.title, sizeof g.title, b->title); prog_field(g.cover, sizeof g.cover, b->cover); prog_field(g.token, sizeof g.token, b->token);
  if (mg_chapters(mg.src) && mg.ch && mg.chapter < mg.nch) { prog_field(g.chid, sizeof g.chid, mg.ch[mg.chapter].id); prog_field(g.chlabel, sizeof g.chlabel, mg.ch[mg.chapter].label); }
  else { g.chid[0] = 0; g.chlabel[0] = 0; }
  g.page = mg.page; g.at = (long long)time(NULL);
  g.total = mg.pages_total > 0 ? mg.pages_total : mg.npages;
  if (cb_on) { // (a comic of the catalogue's: its name there; read on another source before, it's here once)
    cb_noted(&g);
    for (int i = nprog - 1; i >= 0; i--) if (i != k && g.slug[0] && !strcmp(prog[i].slug, g.slug)) { memmove(prog + i, prog + i + 1, (size_t)(nprog - i - 1) * sizeof *prog); nprog--; if (i < k) k--; }
  }
  prog_ver++;
  if (k < 0) { k = nprog < PROG_MAX ? nprog++ : PROG_MAX - 1; }
  memmove(prog + 1, prog, k * sizeof *prog); // (to the front)
  prog[0] = g;
  prog_dirty_at = frame_no ? frame_no : 1;
}
// (a second after the last change, or at once when the app is put away: app/lifecycle.c's flush_settings)
static void prog_flush(int now) { if (prog_dirty_at && (now || frame_no - prog_dirty_at > 60)) prog_write(); }
// (E-Hentai's galleries need a key that wasn't kept with the place at first: one of those is looked for by its name. 1: it's one)
static int prog_lost(const Prog *g, int src) {
  if (src != MS_EHENTAI || g->token[0]) return 0;
  const LvCatShow c = {.title = g->title, .alt = ""};
  if (!lv_comic_words(&c, 0, mg.query, sizeof mg.query)) snprintf(mg.query, sizeof mg.query, "%.100s", g->title);
  lv_utf8_whole(mg.query);
  mg_alone = 1; // (another list than it had)
  sfx(SFX_SELECT);
  manga_open(src);
  say("Its link wasn't kept whole then: this is what E-Hentai has by that name");
  return 1;
}
// A book picked up from the Continue row: its source opened, the book put first in its list and opened
static void prog_open(int k) {
  if (k < 0 || k >= nprog) return;
  Prog g = prog[k];
  int src = -1;
  for (int i = 0; i < MS_N && src < 0; i++) if (!strcmp(LV_MSRC[i].name, g.src)) src = i;
  if (src < 0) { say("That source isn't here any more"); return; }
  if (prog_lost(&g, src)) return;
  if (src != mg.src || !mg.books || mg_alone) { mg.src = src; mg_search(); }
  if (mg.nbooks >= MG_MAX) mg.nbooks = MG_MAX - 1; // (a full list: its last one makes room)
  LvBook *nb = realloc(mg.books, (mg.nbooks + 1) * sizeof *nb);
  signed char *nc = realloc(mg.cstate, mg.nbooks + 1);
  if (nb) mg.books = nb;
  if (nc) mg.cstate = nc;
  if (!nb || !nc) { say("Not enough memory to open it"); return; }
  memmove(mg.books + 1, mg.books, mg.nbooks * sizeof *mg.books);
  memmove(mg.cstate + 1, mg.cstate, mg.nbooks);
  memmove(mg_cov + 1, mg_cov, mg.nbooks * sizeof *mg_cov);
  memset(&mg.books[0], 0, sizeof mg.books[0]);
  snprintf(mg.books[0].id, sizeof mg.books[0].id, "%s", g.id);
  snprintf(mg.books[0].title, sizeof mg.books[0].title, "%s", g.title);
  snprintf(mg.books[0].cover, sizeof mg.books[0].cover, "%s", g.cover);
  snprintf(mg.books[0].token, sizeof mg.books[0].token, "%s", g.token);
  mg.cstate[0] = 0; mg_cov[0] = (PicRef){0}; mg.nbooks++;
  pthread_mutex_lock(&mgmx); mg_moved++; pthread_mutex_unlock(&mgmx); // (covers on their way: each to its own book still)
  mg.sel = 0;
  sfx(SFX_SELECT);
  mg_book_back = S_MANGA;
  mg_open_book(0);
}
// From the book screen: its chapter (once the chapters are in), from its page
static int prog_continue(int k) {
  if (k < 0) return 0;
  if (mg_chapters(mg.src)) {
    if (!mg.nch) return 0;
    int c = -1;
    for (int i = 0; i < mg.nch && c < 0; i++) if (!strcmp(mg.ch[i].id, prog[k].chid)) c = i;
    if (c < 0) return 0;
    mg.ch_sel = c;
    mg_resume_page = prog[k].page;
    mg_read(c);
  } else { mg_resume_page = prog[k].page; mg_read(0); }
  return 1;
}

// (what's to come, until it does)
static void mg_ghosts(float a, float top) {
  GROUP(0, 0, 1, 0, 0, a);
  for (int i = 0; i < 12; i++) {
    const float x = (W - 6 * MG_CW - 60) / 2 + (i % 6) * (MG_CW + 12), y = top + (i / 6) * (MG_CH + 52);
    skeleton(x, y, MG_CW, MG_CH, 4);
    rrect_round(x + 2, y + MG_CH + 10, 96 + (i * 37) % 44, 11, 5, with_alpha(SURF2, 150));
  }
}
// (how far along a book in the Continue row is: a ring, the share of it read in it; a chapter's: its page, small, in a dark capsule)
static void cont_mark(const Prog *g, float x, float y) {
  const float f = g->total > 0 ? fminf(1, (g->page + 1) / (float)g->total) : -1;
  if (f >= 0 && !g->chlabel[0]) {
    const float rcx = x + PC_W - 18, rcy = y + PC_H - 18, rr = 11;
    circle(rcx, rcy, rr + 4, RGBA(0, 0, 0, 160));
    ring(rcx, rcy, rr, 1.5f, with_alpha(TEXT, 40));
    arc(rcx, rcy, rr, 1.5f, 0, follow_from(key_of(52, x, 3), 0, f, 0.1f), ACC); // (swept round as the page is opened)
    char pc[8]; if (f >= 1) snprintf(pc, sizeof pc, "\u2713"); else snprintf(pc, sizeof pc, "%d", (int)(f * 100));
    text_center((int)rcx, (int)rcy + 4, TEXT, f >= 1 ? 12 : 9, pc);
  } else {
    char pc[16]; snprintf(pc, sizeof pc, "p. %d", g->page + 1);
    const int pw = text_w(11, pc) + 14;
    rrect_round(x + PC_W - pw - 6, y + PC_H - 26, pw, 20, 10, RGBA(0, 0, 0, 170));
    text(x + PC_W - pw + 1, y + PC_H - 12, TEXT, 11, pc);
  }
}
static void draw_manga(void) {
  mg_take();
  // (the background: the frame is cleared to it already)
  static Cards cards; static int cards_gen; static float v; static Glide glide;
  const int cols = 6, gap = 12, x0 = (W - cols * MG_CW - (cols - 1) * gap) / 2, rowh = MG_CH + 52;
  const int rows = (mg.nbooks + cols - 1) / cols;
  // the Continue row: the books left part way, from any source (not while searching)
  prog_load();
  const int ncont = !mg.query[0] ? (nprog < 8 ? nprog : 8) : 0, cont_h = ncont ? PC_H + 80 : 0;
  const float view_h = H - TOP - BAR + 40, max_scroll = fmaxf(0, rows * rowh + MG_PAD + 10 + cont_h - view_h);
  const int anew = cards_gen != mg_gen;
  if (anew) { cards_gen = mg_gen; v = 0; glide.on = 0; }
  // moving: a finger, a flick after it, the rear pad, the stick or the D-pad (the chosen one's row glides into sight)
  if (in.touching && in.down_y > TOP && in.down_y < H - BAR) { scroll_drag(&mg.scroll, -in.drag_dy, max_scroll); v = 0; glide.on = 0; }
  if (in.flicked && in.down_y > TOP) v = -in.fvy * 1.6f;
  if (in.bdy) { scroll_drag(&mg.scroll, -in.bdy * 1.5f, max_scroll); v = 0; glide.on = 0; }
  in.pressed |= stick_dirs(); // (the left stick moves the selection, as the D-pad)
  enum { DIRS = SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_DOWN | SCE_CTRL_UP };
  if (mg.sel >= 0 && mg.nbooks && (in.pressed & DIRS) && !glide.on) {
    // (scrolled away from it: the first cover in sight is where the D-pad starts)
    float y = (mg.sel / cols) * rowh + cont_h;
    if (y + MG_CH < mg.scroll || y > mg.scroll + view_h - 40) {
      int row = (int)((mg.scroll - cont_h + MG_CH + 51) / rowh);
      if (row < 0) row = 0;
      int first = row * cols;
      if (first >= mg.nbooks) first = mg.nbooks - 1;
      mg.sel = first; in.pressed &= ~DIRS; sfx(SFX_TICK);
    }
  }
  const int before = mg.sel;
  if (mg.sel < 0) { // (in the Continue row: -1 its first)
    int c = -1 - mg.sel;
    if (in.pressed & SCE_CTRL_RIGHT) c = c + 1 < ncont ? c + 1 : c;
    if (in.pressed & SCE_CTRL_LEFT) c = c > 0 ? c - 1 : 0;
    mg.sel = -1 - c;
    if (in.pressed & SCE_CTRL_DOWN) mg.sel = 0;
    if (!ncont) mg.sel = 0;
  } else {
    if (in.pressed & SCE_CTRL_RIGHT) mg.sel++;
    if (in.pressed & SCE_CTRL_LEFT) mg.sel--;
    if (in.pressed & SCE_CTRL_DOWN) mg.sel += cols;
    if ((in.pressed & SCE_CTRL_UP) && mg.sel < cols && ncont) mg.sel = -1;
    else if (in.pressed & SCE_CTRL_UP) mg.sel -= cols;
    if (mg.sel >= mg.nbooks) mg.sel = mg.nbooks - 1;
    if (mg.sel < 0 && !(ncont && mg.sel == -1 && (in.pressed & SCE_CTRL_UP))) mg.sel = 0;
  }
  if (mg.sel == before && mg.nbooks && (in.pressed & DIRS)) sfx_bump(); // (already at the end that way)
  if (mg.sel != before) {
    sfx(SFX_TICK);
    if (mg.sel < 0) glide_see(&glide, mg.scroll, v, 0, cont_h, view_h, max_scroll);
    else { const float y = (mg.sel / cols) * rowh + cont_h; glide_see(&glide, mg.scroll, v, y, y + rowh, view_h, max_scroll); }
  }
  if (!glide_run(&glide, &mg.scroll, &v, max_scroll) && !in.touching && !in.bdy) scroll_run(&mg.scroll, &v, max_scroll);
  // pulled down past the top, and let go once the ring goes round: the list again
  if (pull_down(mg.scroll, TOP, mg.nbooks > 0)) { sfx(SFX_OPEN); mg_search(); mg_again_gen = mg_gen; say_going("Refreshing", "Refreshed", mg_again_how); }
  const float at = floorf(mg.scroll + 0.5f);
  int last = 0, open_ = -1, cont = -1; // (tapped: a card, one in the Continue row)
  {
    SCROLLED(0, at - mg.scroll);
    float fr_x = 0, fr_y = 0, fr_w = 0, fr_h = 0;
    if (ncont) {
      // the books left part way: their covers, how far along each is, the chapter or page under
      const float cy = TOP + 8 - at;
      if (cy + cont_h > TOP) {
        section_head(x0, cy + 19, "sec_book", "Continue reading", -1);
        const int step = PC_W + 14;
        for (int k = 0; k < ncont; k++) {
          const float x = x0 + k * step, y = cy + 32;
          if (x + PC_W > W - 4) break;
          const int on = mg.sel == -1 - k && !in.touching;
          if (mg_from_cont && fly_card(&bfly, addr_key(prog[k].id), x, y, PC_W, PC_H)) continue;
          const float lu = on_off(key_of(52, k, 1), on);
          GROUP(0, -4 * lu, sink(key_of(52, k, 2), touch_on(x, y, PC_W, PC_H + 40) && in.down_y > TOP), x + PC_W / 2, y + PC_H / 2, 1);
          rrect_round(x + 2, y + 4 + 3 * lu, PC_W - 4, PC_H, 4, RGBA(0, 0, 0, (int)(70 + 40 * lu)));
          unsigned came = 0; int none;
          vita2d_texture *t = pcov_get(prog[k].cover, &came, &none);
          const float in_ = t ? cv_soft(run(came, 16)) : 0;
          if (in_ < 1) { if (none) blank_card(x, y, PC_W, PC_H, 4, NULL); else skeleton(x, y, PC_W, PC_H, 4); icon("book", x + PC_W / 2, y + PC_H / 2, FAINT); }
          if (t) draw_cover_round(t, x, y, PC_W, PC_H, 4, RGBA(255, 255, 255, (int)(255 * in_)));
          cont_mark(&prog[k], x, y);
          text_fit((int)x, (int)(y + PC_H + 18), mix_col(DIM, TEXT, lu), 13, prog[k].title, PC_W);
          char sub[96];
          if (prog[k].chlabel[0]) snprintf(sub, sizeof sub, "%s", prog[k].chlabel);
          else if (prog[k].total > 0) snprintf(sub, sizeof sub, "Page %d of %d", prog[k].page + 1, prog[k].total);
          else snprintf(sub, sizeof sub, "Page %d", prog[k].page + 1);
          text_fit((int)x, (int)(y + PC_H + 34), FAINT, 11, sub, PC_W);
          if (on) { fr_x = x; fr_y = y - 4; fr_w = PC_W; fr_h = PC_H; }
          if (hit((int)x, (int)y, PC_W, PC_H + 40) && in.tap_y > TOP) cont = k;
        }
      }
    }
    cards_begin(&cards, (unsigned)mg_moved * 2 + (ncont > 0), anew);
    for (int i = at > cont_h + 10 ? (int)((at - cont_h - 10) / rowh) * cols : 0; i < mg.nbooks; i++) {
      const float x = x0 + (i % cols) * (MG_CW + gap), y = TOP + MG_PAD + cont_h + (i / cols) * rowh - at;
      if (y > H) break;
      if (y + rowh < TOP) continue;
      last = i;
      const LvBook *b = &mg.books[i];
      vita2d_texture *t = mg_cover(i);
      Pic *pic = t ? tray_find(&mg_tray, mg_cov[i]) : NULL;
      CardAt go;
      Card *card = card_here(&cards, addr_key(b->id), x, y, MG_CW, MG_CH, pic, 0, &go);
      if (!mg_from_cont && fly_card(&bfly, addr_key(b->id), x + go.dx, y + go.dy, MG_CW, MG_CH)) { card->lift = (Spring){0, 0}; continue; }
      const int on = i == mg.sel && !in.touching;
      const float lu = spring(&card->lift, on, 0.42f, 0.78f, 0.004f), g = roundf(3 * cv_01(lu)), in_ = t ? pic_in(pic) : 0;
      GROUP(go.dx, go.dy, go.sc * sink(key_of(52, i & 4095, 4), touch_on(x, y, MG_CW, MG_CH + 30) && in.down_y > TOP && in.down_y < H - BAR), x + MG_CW / 2, y + MG_CH / 2, go.a);
      {
        SCROLLED(0, -3 * lu); // (the chosen one lifts a little, a soft shadow under it)
        if (lu > 0.01f) rrect_round(x - g + 3, y - g + 9, MG_CW + 2 * g - 6, MG_CH + 2 * g, 4, RGBA(0, 0, 0, (int)(110 * cv_01(lu))));
        if (in_ < 1 && mg.cstate && mg.cstate[i] == 3) { rrect(x - g, y - g, MG_CW + 2 * g, MG_CH + 2 * g, 4, SURF); text_center(x + MG_CW / 2, y + MG_CH / 2, FAINT, 13, "No cover"); }
        else if (in_ < 1) {
          skeleton(x - g, y - g, MG_CW + 2 * g, MG_CH + 2 * g, 4);
          if (!t) spinner(x + MG_CW / 2, y + MG_CH / 2, 10);
          // (asked for once the list isn't moving fast: covers flown past aren't fetched for nothing)
          if (mg.cstate && mg.cstate[i] == 0 && b->cover[0] && fabsf(v) < 25 && !(in.touching && fabsf(in.drag_dy) > 25) && !(mg_tray.full_at && frame_no - mg_tray.full_at < 30)) { mg.cstate[i] = 1; mg_push(MJ_COVER, i, 0, b->cover); }
        }
        if (t) draw_cover_round(t, x - g, y - g, MG_CW + 2 * g, MG_CH + 2 * g, 4, RGBA(255, 255, 255, (int)(255 * in_)));
        // (started reading: a ribbon of the accent at its top left, where it was left at its foot)
        const int pk = prog_find(LV_MSRC[mg.src].name, b->id);
        if (pk >= 0) {
          grad(x, y + MG_CH - 40, MG_CW, 40, RGBA(0, 0, 0, 255), 0, 190, 0);
          const float rx = x + 10, rw = 18, rh = 28;
          ribbon((Rib[3]){{rx, y + rh / 2, 0, 1, rh / 2}, {rx + rw / 2, y + rh / 2 - 3, 0, 1, rh / 2 - 3}, {rx + rw, y + rh / 2, 0, 1, rh / 2}}, 3, ACC); // (its notch at the foot)
          vita2d_draw_rectangle(rx + 2, y, 2, rh - 8, RGBA(255, 255, 255, 70));
          char where[96];
          if (prog[pk].chlabel[0]) snprintf(where, sizeof where, "%s", prog[pk].chlabel);
          else snprintf(where, sizeof where, "Page %d", prog[pk].page + 1);
          text_fit(x + 8, y + MG_CH - 9, TEXT, 12, where, MG_CW - 16);
          if (!prog[pk].chlabel[0] && b->pages > 0) {
            const float f = fminf(1, (prog[pk].page + 1) / (float)b->pages);
            rrect(x + 6, y + MG_CH - 5, MG_CW - 12, 3, 1.5f, RGBA(255, 255, 255, 50));
            rrect(x + 6, y + MG_CH - 5, (MG_CW - 12) * f, 3, 1.5f, ACC);
          }
        }
        if (b->pages) {
          char p[16];
          snprintf(p, sizeof p, "%dp", b->pages);
          rrect(x + MG_CW - text_w(11, p) - 16, y + 6, text_w(11, p) + 10, 18, 9, RGBA(0, 0, 0, 160));
          text(x + MG_CW - text_w(11, p) - 11, y + 19, TEXT, 11, p);
        }
      }
      text_fit(x + 2, y + MG_CH + 20, on ? TEXT : DIM, 14, b->title, MG_CW - 4);
      if (on) { fr_x = x - 3; fr_y = y - 6; fr_w = MG_CW + 6; fr_h = MG_CH + 6; }
      if (hit((int)x, (int)y, MG_CW, MG_CH + 30) && in.tap_y > TOP && in.tap_y < H - BAR) open_ = i;
    }
    cards_end(&cards);
    if (fr_w > 0) focus_ring_round(fr_x, fr_y, fr_w, fr_h, 4);
    if ((in.pressed & SCE_CTRL_CROSS) && mg.sel < 0) cont = -1 - mg.sel;
    else if ((in.pressed & SCE_CTRL_CROSS) && mg.nbooks) open_ = mg.sel;
  }
  // more, before the end is reached
  if (last + cols * 4 >= mg.nbooks) mg_list_more(); // (asked for four rows ahead: never a wait at the end)
  {
    static unsigned load_at; static int load_gen;
    if (load_gen != mg_gen) { load_gen = mg_gen; load_at = now_at(); }
    const int waits = !mg.nbooks && mg.loading, off = waits && !online_now();
    const int failed = mg.nbooks && !mg.loading && mg.lerr[0];
    const float a = follow_from(key_of(52, 1, 5), 0, waits && !off && frame_no - load_at > 8, 0.2f), more = follow_from(key_of(52, 2, 5), 0, mg.nbooks && (mg.loading || failed) && last + cols >= mg.nbooks, 0.3f);
    if (a > 0.01f && (waits || !mg.nbooks)) mg_ghosts(a, TOP + MG_PAD + cont_h);
    if (off) { empty_mark("wifi", W / 2, TOP + 92 + cont_h / 2, DIM); title_center(W / 2, TOP + 166 + cont_h / 2, TEXT, 22, "Not connected"); text_center(W / 2, TOP + 192 + cont_h / 2, DIM, 14, "Turn on Wi-Fi in the Vita's settings"); }
    else if (waits) { spinner(W / 2, pull_ring_y(TOP + 150), 22); again_note(3, -1, TOP + 206, mg_again); }
    else if (!mg.nbooks) {
      if (!mg.lerr[0]) empty_mark("big_search", W / 2, TOP + 80 + cont_h / 2, ACC);
      text_center(W / 2, TOP + 150 + cont_h / 2, DIM, 17, mg.lerr[0] ? mg.lerr : "Nothing found");
      if (mg.lerr[0] && again_button(W / 2, TOP + 176 + cont_h / 2, 0)) { mg_search(); return; }
    }
    if (more > 0.01f && more_pill(more, failed, mg.lerr) && failed) { mg_more.at = now_at(); mg_list_more(); }
  }
  if (max_scroll > 0) { // (how far down the page: brighter while it moves)
    const float bh = fmaxf(30, view_h * view_h / (max_scroll + view_h)), by = TOP + (view_h - bh) * cv_01(mg.scroll / max_scroll);
    const float mv = follow(key_of(52, 3, 5), fabsf(v) > 0.5f || (in.touching && in.moved));
    SOFT(1);
    rrect_round(W - 6, by, 4, bh, 2, with_alpha(TEXT, (int)(50 + 100 * mv)));
  }

  // the top: the source (its tab of the sites window), the search, the order
  vita2d_draw_rectangle(0, 0, W, TOP, with_alpha(BG, 250));
  // (no back button: this is the Browser while a comics source is chosen; the source chip switches)
  int sw = source_chip(10, 9, 46, 64 + mg.src, LV_MSRC[mg.src].icon, LV_MSRC[mg.src].name, ACC, RGBA(20, 12, 16, 255)); // (its logo, then its name)
  if (hit(10, 6, sw, 52) || (in.pressed & SCE_CTRL_START)) { sites_open(2, S_MANGA); return; }
  int kbw = kind_buttons(KINDS_X, 10, 3);
  if (screen != S_MANGA) return;
  if (ai_moved) { ai_moved = 0; if (mg.nbooks && !mg_alone) mg_search(); } // (the Filter's switch was moved since this list was made)
  int rx = W - 16, hb;
  if (mg.src == MS_MANGADEX) { // (the order: MangaDex's own)
    rx -= head_button(rx, "sort", MD_ORDER[mg.order], SURF2, &hb) + 10;
    if (hb || (in.pressed & SCE_CTRL_TRIANGLE)) { sfx(SFX_TOGGLE); head_pop("sort"); mg.order = (mg.order + 1) % 3; mg_search(); }
  } else { // (the filter: English only, a glass button lit when on)
    const char *fl = mg_english ? "English" : "All languages";
    const float lit = on_off(key_of(52, 4, 5), mg_english);
    const int full = text_w(14, fl) + 46, fw = (int)roundf(follow_from(key_of(52, 5, 5), full, full, 0.3f)), fx = rx - fw;
    GROUP(0, 0, sink(key_of(1, 5, 7), touch_on(fx, 8, fw, 48)), fx + fw / 2.0f, 32, 1);
    glass(fx, 12, fw, 40, 0);
    if (lit > 0) { rrect(fx, 12, fw, 40, 20, with_alpha(ACC, (int)(150 * lit))); sheen(fx, 12, fw, 40, 20, 1, 0.6f, (int)(44 * lit)); }
    icon("sliders", fx + 20, 32, TEXT);
    text(fx + 34, 37, TEXT, 14, fl);
    if (hit(fx, 8, fw, 48) || (in.pressed & SCE_CTRL_TRIANGLE)) { mg_english = !mg_english; sfx_toggle(mg_english); mg_search(); }
    rx = fx - 10;
  }
  { // the search, in the same row: the room between
    int qx = KINDS_X + kbw + 8, qw = rx - qx;
    if (qw > 60) {
      GROUP(0, 0, sink(key_of(1, 6, 7), touch_on(qx, 8, qw, 48)), qx + qw / 2.0f, 32, 1);
      rrect(qx, 12, qw, 40, 20, SURF2);
      icon("search", qx + 20, 32, mg.query[0] ? TEXT : FAINT);
      text_fit(qx + 38, 38, mg.query[0] ? TEXT : FAINT, 15, mg.query[0] ? mg.query : "Search titles", qw - 48);
      if (hit(qx, 8, qw, 48) && !ime_open) ime_start(15, "Search", mg.query, 0);
    }
  }
  book_fly_draw(); // (a cover on its way home from its book's page)
  // (one opened: its cover goes along, from its card to its place on the book's page)
  if (cont >= 0 && cont < ncont) { const Rect r = on_screen(x0 + cont * (PC_W + 14), TOP + 34 - mg.scroll, PC_W, PC_H); prog_open(cont); if (screen == S_BOOK) book_fly(r, 1); return; }
  if (open_ >= 0 && open_ < mg.nbooks) {
    const Rect r = on_screen(x0 + (open_ % cols) * (MG_CW + gap), TOP + MG_PAD + cont_h + (open_ / cols) * rowh - mg.scroll, MG_CW, MG_CH);
    mg.sel = open_; sfx(SFX_SELECT); mg_open_book(open_); book_fly(r, 0); return;
  }
  if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_BACK); cm_open_page(); return; } // (a source's own list: back to the Comics page)
  draw_bar();
}

// ---------- a book ----------
static void draw_book(void) {
  if (cb_on) { draw_comic(); return; }
  mg_take();
  // (the background: the frame is cleared to it already)
  if (mg.book < 0 || mg.book >= mg.nbooks) { screen = S_MANGA; return; }
  LvBook *b = &mg.books[mg.book];
  #define BK_IN(d) cv_out3(run(mg_book_at + (d), 20)) // (what's on the page comes in a piece after another as it's opened; the way back from the reader it's all there)
  // (behind it all: its cover, the whole screen, dim, a wash of its colours; it comes up as the big cover does)
  const float wash = mg.big_cover ? cv_soft(run(mg_big_at, 30)) : 0;
  if (mg.big_cover) {
    draw_cover(mg.big_cover, 0, 0, W, H, RGBA(255, 255, 255, (int)(60 * wash)));
    vita2d_draw_rectangle(0, 0, W, H, with_alpha(BG, (int)(170 * wash)));
    grad(0, 0, W, 120, with_alpha(BG, 255), (int)(200 * wash), 0, 0);
  }
  // the cover on the left: rounded, lifted on a shadow, a glass rim (on its way from its card: over everything, below)
  Place at_;
  const int flying = book_put(&at_);
  {
    GROUP((1 - BK_IN(2)) * 30, 0, 1, 0, 0, BK_IN(2));
    { // the source and its kind, as a small glass pill, over the title
      char sk[80]; snprintf(sk, sizeof sk, "%s \u00b7 %s", LV_MSRC[mg.src].name, LV_MK_NAME[LV_MSRC[mg.src].kind]);
      int pw = text_w(12, sk) + 22;
      glass(276, 62, pw, 24, 0);
      text(287, 79, DIM, 12, sk);
    }
    title_fit(276, 112, TEXT, 25, b->title, W - 300);
  }
  {
    GROUP((1 - BK_IN(5)) * 30, 0, 1, 0, 0, BK_IN(5));
    char tags[400];
    snprintf(tags, sizeof tags, "%.390s", b->tags);
    for (char *p = tags; *p; p++) if (*p == '|') *p = ',';
    text_fit(276, 134, FAINT, 13, tags, W - 300);
  }
  int listy = 152;
  GROUP_AS(below, grp_with((1 - BK_IN(8)) * 30, 0, 1, 0, 0, BK_IN(8)));
  // (left part way: picked up again)
  int pk = prog_find(LV_MSRC[mg.src].name, b->id);
  if (pk >= 0 && (prog[pk].page > 0 || prog[pk].chid[0]) && !mg.ch_loading) {
    char cl[160];
    if (prog[pk].chid[0]) snprintf(cl, sizeof cl, "\u25b6  Continue \u00b7 %.60s, page %d", prog[pk].chlabel, prog[pk].page + 1);
    else snprintf(cl, sizeof cl, "\u25b6  Continue from page %d", prog[pk].page + 1);
    int cw = text_w(16, cl) + 40;
    if (cw > W - 306) cw = W - 306;
    GROUP(0, 0, sink(key_of(52, 6, 5), touch_on(276, listy - 4, cw, 42)), 276 + cw / 2.0f, listy + 17, 1);
    glass(276, listy - 4, cw, 42, 0);
    text_fit(296, listy + 22, TEXT, 16, cl, cw - 30);
    if (hit(276, listy - 4, cw, 42) && prog_continue(pk)) { sfx(SFX_SELECT); return; }
    if ((in.pressed & SCE_CTRL_RTRIGGER) && prog_continue(pk)) { sfx(SFX_SELECT); return; }
    text(276 + cw + 12, listy + 22, FAINT, 13, "R");
    listy += 50;
  }
  { // (looked at for a moment: what it opens at is on its way already)
    static int was; static unsigned at;
    int c = mg_chapters(mg.src) ? mg.nch && !mg.ch_loading ? mg.ch_sel : -1 : 0, page = 0;
    if (pk >= 0 && !mg_chapters(mg.src)) page = prog[pk].page;
    else if (pk >= 0 && c == 0) for (int i = 0; i < mg.nch; i++) if (!strcmp(mg.ch[i].id, prog[pk].chid)) { c = i; page = prog[pk].page; break; } // (none chosen yet: where it was left)
    const int key = (c + 1) * 8192 + page;
    if (was != key || run(mg_book_at, 20) < 1) { was = key; at = frame_no; }
    if (c >= 0 && !page_behind && !msave_on && frame_no - at >= 12 && every(6)) mg_book_ahead(c, page);
  }
  if (!mg_chapters(mg.src)) {
    char m[64];
    if (b->pages) snprintf(m, sizeof m, "%d pages", b->pages); else snprintf(m, sizeof m, "%s", LV_MK_NAME[LV_MSRC[mg.src].kind]);
    text(276, listy + 20, DIM, 16, m);
    {
      GROUP(0, 0, sink(key_of(52, 7, 5), touch_on(276, listy + 40, 180, 46)), 366, listy + 63, 1);
      const float glow_ = 0.5f + 0.5f * wave(0.06f, 0);
      glow_box(276, listy + 40, 180, 46, 23, 14, with_alpha(ACC, (int)(40 + 50 * glow_)));
      rrect(276, listy + 40, 180, 46, 23, ACC);
      sheen(276, listy + 40, 180, 46, 23, 1, 0.6f, 48);
      text_center(366, listy + 70, RGBA(20, 12, 16, 255), 18, "▶  Read");
    }
    if (hit(276, listy + 40, 180, 46) || (in.pressed & SCE_CTRL_CROSS)) { sfx(SFX_SELECT); mg_read(0); return; }
  } else if (mg.ch_loading) {
    for (int k = 0; k < 7 && listy + k * 48 < H - 40; k++) { GROUP(0, 0, 1, 0, 0, 1 - k * 0.13f); skeleton(276, listy + k * 48, W - 306, 42, 12); }
    spinner(560, 260, 20);
  } else if (!mg.nch && mg.err[0]) { text(276, listy + 30, ACC2, 16, mg.err); if (again_button(276 + again_w() / 2.0f, listy + 48, 1)) { mg_ask_chapters(mg.book); return; } }
  else if (!mg.nch) {
    // (nothing with its pages here, in any language: said, with the way on)
    rrect(276, listy + 6, W - 306, 194, 18, SURF);
    icon("book", 310, listy + 44, ACC);
    title(334, listy + 51, TEXT, 21, "No chapters to read here yet");
    text_fit(300, listy + 86, DIM, 15, "None of its chapters has its pages on this site, in any language.", W - 350);
    int next = mg.book + 1 < mg.nbooks ? mg.book + 1 : -1;
    int bx = 300, by = listy + 106;
    if (next >= 0) {
      int bw = text_w(17, "Next title") + 64;
      GROUP(0, 0, sink(key_of(52, 8, 5), touch_on(bx, by, bw, 48)), bx + bw / 2.0f, by + 24, 1);
      rrect(bx, by, bw, 48, 24, ACC);
      text(bx + 22, by + 31, RGBA(20, 12, 16, 255), 17, "Next title");
      icon("chev_r", bx + bw - 24, by + 24, RGBA(20, 12, 16, 255));
      if (hit(bx, by, bw, 48) || (in.pressed & SCE_CTRL_CROSS)) { sfx(SFX_SELECT); mg.sel = next; mg_open_book(next); return; }
      bx += bw + 12;
    }
    int lw = text_w(17, "Latest uploads") + 44;
    GROUP(0, 0, sink(key_of(52, 9, 5), touch_on(bx, by, lw, 48)), bx + lw / 2.0f, by + 24, 1);
    rrect(bx, by, lw, 48, 24, SURF2);
    text(bx + 22, by + 31, TEXT, 17, "Latest uploads");
    if (hit(bx, by, lw, 48) || (in.pressed & SCE_CTRL_TRIANGLE)) { sfx(SFX_TAB); mg.order = 1; mg_search(); screen = S_MANGA; return; }
    text(300, by + 76, FAINT, 13, next >= 0 ? "\u2715 next title   \u25b3 the latest uploads (scanlations, readable)   \u25cb back" : "\u25b3 the latest uploads (scanlations, readable)   \u25cb back");
  } else {
    // the chapters: a finger scrolls them and flicks them, ↑↓ go through them, the chosen one brought into sight
    enum { RH = 48 };
    static float v; static Glide glide; static unsigned of; static int sel_was;
    const float view = H - listy, hi = fmaxf(0, mg.nch * RH + 14 - view);
    if (of != mg_book_at) { of = mg_book_at; v = 0; glide.on = 0; sel_was = 0; }
    if (in.touching && in.down_x > 260 && in.down_y > listy) { scroll_drag(&mg.ch_scroll, -in.drag_dy, hi); v = 0; glide.on = 0; }
    if (in.flicked && in.down_x > 260 && in.down_y > listy) v = -in.fvy * 1.6f;
    if (in.pressed & SCE_CTRL_DOWN) { if (mg.ch_sel + 1 < mg.nch) { mg.ch_sel++; sfx(SFX_TICK); } else sfx_bump(); }
    if (in.pressed & SCE_CTRL_UP) { if (mg.ch_sel > 0) { mg.ch_sel--; sfx(SFX_TICK); } else sfx_bump(); }
    if (mg.ch_sel != sel_was) { sel_was = mg.ch_sel; glide_see(&glide, mg.ch_scroll, v, mg.ch_sel * RH, (mg.ch_sel + 1) * RH + 14, view, hi); } // (or the one read last, back from the reader)
    if (!glide_run(&glide, &mg.ch_scroll, &v, hi) && !in.touching) scroll_run(&mg.ch_scroll, &v, hi);
    const float at = floorf(mg.ch_scroll + 0.5f);
    int read = -1;
    {
      CLIP(270, listy - 4, W, H);
      SCROLLED(0, at - mg.ch_scroll);
      const int first = at > 0 ? (int)(at / RH) : 0;
      for (int k = first; k < mg.nch; k++) {
        const float y = listy + k * RH - at, e = cv_out3(run(mg_ch_at + (unsigned)(k - first < 9 ? k - first : 9) * 2, 18)); // (come: one after another)
        if (y > H) break;
        const float lit = on_off(key_of(52, k & 4095, 6), k == mg.ch_sel);
        GROUP((1 - e) * 24, 0, sink(key_of(52, k & 4095, 7), touch_on(276, y, W - 306, RH - 6) && in.down_y > listy), 276 + (W - 306) / 2, y + RH / 2 - 3, e);
        rrect(276, y, W - 306, RH - 6, 12, mix_col(SURF, SURF2, lit));
        if (lit > 0) rrect(276, y + (RH - 6) / 2 * (1 - lit), 5, (RH - 6) * lit, 3, ACC);
        text_fit(296, y + 28, TEXT, 16, mg.ch[k].label, W - 420);
        if (mg.ch[k].pages > 0) { // (the webtoon sites don't say: nothing shown, rather than "0 pages")
          char p[16];
          snprintf(p, sizeof p, "%d pages", mg.ch[k].pages);
          text(W - 46 - text_w(13, p), y + 28, FAINT, 13, p);
        }
        if (hit(276, (int)y, W - 306, RH - 6) && in.tap_y > listy) read = k;
      }
      if (hi > 0) { const float bh = fmaxf(30, view * view / (hi + view)); SOFT(1); rrect_round(W - 14, listy + (view - bh - 8) * cv_01(mg.ch_scroll / hi), 4, bh, 2, with_alpha(TEXT, 60)); }
    }
    if (in.pressed & SCE_CTRL_CROSS) read = mg.ch_sel;
    if (read >= 0) { mg.ch_sel = read; sfx(SFX_SELECT); mg_read(read); return; }
  }
  grp_back_to(&below);
  // ♥ Favorite (its link kept) and ↓ Offline (its pages into the vault), at the top right
  {
    int fav = fav_find(1, b->id) >= 0;
    char sl[48];
    if (msave_on && msave_series_n) snprintf(sl, sizeof sl, "Chapter %d/%d\u2026", msave_series_at ? msave_series_at : 1, msave_series_n);
    const char *ol = msave_on ? (msave_series_n ? sl : "Saving\u2026") : "\u2193 Offline";
    // (a book with chapters: all of them, one after another)
    const char *al = "\u2193 All";
    int series = mg_chapters(mg.src) && mg.nch > 1 && !mg.ch_loading && !msave_on;
    if (series) {
      const int aw = text_w(16, al) + 36, x3 = W - 16 - aw;
      GROUP(0, 0, sink(key_of(52, 10, 5), touch_on(x3, 8, aw, 48)), x3 + aw / 2.0f, 32, BK_IN(8));
      rrect(x3, 12, aw, 40, 20, SURF2);
      text(x3 + 18, 38, TEXT, 16, al);
      if (hit(x3, 8, aw, 48) || (in.pressed & SCE_CTRL_START)) { msave_series_start(); return; }
    }
    // Favourite and Offline: two big round glossy buttons under the cover, their words beneath
    static unsigned pop_at_[2]; static int lit_was[2], lit_of = -1;
    const float by = BK_Y + MG_BIG_H + 46, r = 30, fx = BK_X + MG_BIG_W / 2 - 48, ox = BK_X + MG_BIG_W / 2 + 48;
    if (lit_of != mg.book || !mg_book_at) { lit_of = mg.book; lit_was[0] = fav; lit_was[1] = msave_on; pop_at_[0] = pop_at_[1] = 0; }
    for (int k2 = 0; k2 < 2; k2++) {
      const float cx = k2 ? ox : fx, e = BK_IN(6 + k2 * 3);
      const int lit = k2 ? msave_on != 0 : fav, held = touch_on(cx - r, by - 34, 2 * r, 70) || (in.now & (k2 ? SCE_CTRL_TRIANGLE : SCE_CTRL_SQUARE)); // (its button held: squeezed too)
      if (lit != lit_was[k2]) { lit_was[k2] = lit; if (lit) pop_at_[k2] = now_at(); }
      const float on = on_off(key_of(52, k2, 8), lit);
      pop_ring_at(pop_at_[k2], cx, by, r, ACC);
      GROUP(0, 20 * (1 - e), 1, 0, 0, e);
      {
        GROUP(0, 0, sink(key_of(52, k2, 9), held != 0) * pop_sc_at(pop_at_[k2]), cx, by, 1);
        circle(cx, by + 3, r + 1, RGBA(0, 0, 0, 110));
        circle(cx, by, r, mix_col(mix_col(SURF2, ACC, 0.18f), ACC, on));
        gloss(cx, by, r, RGBA(255, 255, 255, (int)(60 + 60 * on)));
        const unsigned ink = mix_col(TEXT, RGBA(20, 12, 16, 255), cv_part(on, 0.4f, 0.6f));
        if (k2 == 0) heart(cx, by + 2, 10, ink);
        else save_icon(key_of(52, 2, 11), cx, by, 0.92f, msave_icon_state(), msave_far(), ink);
      }
      roll_text(key_of(52, k2, 10), cx, by + r + 20, DIM, 13, k2 ? ol : "Favourite", 0.5f);
    }
    int x1h = (int)(fx - r), x2h = (int)(ox - r);
    if (hit(x1h, (int)(by - 34), 64, 70) || (in.pressed & SCE_CTRL_SQUARE)) fav_toggle_comic(b, mg.src);
    if ((hit(x2h, (int)(by - 34), 64, 70) || (in.pressed & SCE_CTRL_TRIANGLE)) && !msave_on) {
      if (!mg_chapters(mg.src) || (mg.nch && !mg.ch_loading)) { mg_offline_pending = 1; sfx(SFX_OPEN); mg_read(!mg_chapters(mg.src) ? 0 : mg.ch_sel); return; }
      else { sfx_nope(); say(mg.ch_loading ? "The chapters are still coming" : "Nothing here to save"); }
    }
    // (opened from Favourites to be made available offline: as soon as there's something to save)
    if (mg_offline_pending && !page_behind && screen == S_BOOK && (!mg_chapters(mg.src) || (mg.nch && !mg.ch_loading))) { mg_read(!mg_chapters(mg.src) ? 0 : mg.ch_sel); return; }
    if (mg_offline_pending && mg_chapters(mg.src) && !mg.ch_loading && !mg.nch) mg_offline_pending = 0;
    if (mg_play_pending && !page_behind && !mg.ch_loading) { mg_play_pending = 0; if (mg.nch) { mg_read(mg.ch_sel); return; } } // (opened to be read)
  }
  { GROUP(0, 0, sink(key_of(1, 16, 7), touch_on(16, 12, 44, 36)), 38, 30, 1); rrect(16, 12, 44, 36, 18, SURF2); icon("back", 38, 30, TEXT); }
  const int back = hit(16, 12, 44, 36) || (in.pressed & SCE_CTRL_CIRCLE);
  book_over(flying, &at_);
  if (back) book_leave(mg_book_back, mg_book_back == S_MANGA || mg_book_back == S_FAVS || mg_book_back == S_COMICS);
  #undef BK_IN
}
// ---------- the reader ----------
// (no sounds as its pages go by: they came at each page's edge while it was scrolled, as if something had been pressed)
static void mg_turn(int d) {
  int np = mg.page + d;
  if (np < 0 || (np >= mg.npages && np >= mg.pages_total)) {
    // past the ends: the chapter before or after (MangaDex)
    if (mg_chapters(mg.src) && np >= mg.npages && mg.chapter + 1 < mg.nch) mg_read(mg.chapter + 1);
    else if (mg_chapters(mg.src) && np < 0 && mg.chapter > 0) mg_read(mg.chapter - 1);
    return;
  }
  if (np >= mg.npages) return; // (still coming)
  mg.page = np; mg_front = 0; mg_dir = d < 0 ? -1 : 1;
  mg_replace();
  fine_drop(&vfine);
}
// The Comics tab's chapter, as the reader's pages: the page shown and those around it are kept (ptex)
static vita2d_texture *mg_rd_tex(int k) { vita2d_texture *t = mg_rd_full(k); return t ? t : mg_rd_low(k); }
static float mg_rd_aspect(int k) {
  vita2d_texture *t = k >= 0 && k < mg.npages && !(mg.pinfo[k].tall > 0) ? mg_rd_low(k) : NULL; // (its small one's, else a guess)
  return t ? vita2d_texture_get_height(t) / fmaxf(1, vita2d_texture_get_width(t)) : k >= 0 && k < mg.npages && mg.pinfo[k].tall > 0 ? mg.pinfo[k].tall : mg.tall;
}
static int mg_rd_own(int k) { return k >= 0 && k < mg.npages ? mg.pinfo[k].w : 0; }
static const char *mg_rd_why(int k) { int b = mg_bad_of(k); return b >= 0 ? mg_bad[b].err : NULL; }
static void mg_rd_finer(int k, int w, int h) {
  static int asks;
  if (k < mg.page || k > mg.page + 1 || k >= mg.npages || !mg_rd_full(k)) { vfine.w = 0; return; } // (itself first)
  make_room((size_t)w * h * 4);
  vfine.ask = --asks; // (below 0: never one of ask_big's)
  mg_fine.page = k; mg_fine.w = w; mg_fine.h = h; mg_fine.ask = vfine.ask;
  if (!mg_look) mg_look = 1;
}
static void mg_rd_go(int k) { int d = k - mg.page; if (d) mg_turn(d); }
static int mg_rd_now(void) { return mg.page; }
static int mg_rd_part(void) { return mg.chapter; }
static vita2d_texture *mg_rd_front(int k) { return !mg_front || k != mg.page ? NULL : mg.big_cover ? mg.big_cover : book_small(); }
// (the book's page, drawn behind the one read: as it is, but nothing on it answers)
static float mg_behind(void) {
  const float u = fly_behind(&rfly);
  if (u <= 0 || mg.book < 0 || mg.book >= mg.nbooks) return 0;
  if (!rfly.id) rfly.id = book_key();
  if (rfly.phase != FLY_OUT) rd_over = 0;
  const Input keep = in;
  memset(&in, 0, sizeof in);
  screen = rd_over ? rd_over : S_BOOK; page_behind = 1;
  if (rd_over) { draw_comics(); rfly.seen = drawn_no; } else draw_book();
  page_behind = 0; screen = S_READER;
  in = keep;
  return u;
}
static void mg_rd_close(void) {
  if (mg.chapter < mg.nch) mg.ch_sel = mg.chapter;
  if (rfly.was.w > 1 && rfly.was.h > 1 && !msave_from_book && !mg_offline_pending && mg.book >= 0 && mg.book < mg.nbooks) { // (back into the cover)
    const int p = mg_place(mg.page);
    vita2d_texture *t = p >= 0 && mg.ptex_page[p] == mg.page ? mg.ptex[p] : NULL;
    if (t) { mg.ptex[p] = NULL; mg.ptex_page[p] = -1; rfly.was.q = rfly.was.w / vita2d_texture_get_width(t) * vita2d_texture_get_height(t) / rfly.was.h; }
    fly_home(&rfly, book_key(), t, NULL);
    rfly.ghost = bk.cmode == 1 || LV_MSRC[mg.src].kind == MK_HWEBTOON || rd_two(0);
    rfly.veil = t ? cfg.rdim * 0.1f : fminf(1, RD_DIM * rd.dim);
    turn_own = 1;
  } else fly_end(&rfly);
  mg_offline_pending = msave_from_book = rd_over = 0; // (its pages wouldn't come: ○ goes back to the book, not round to them again)
  mg_free_pages(0); screen = S_BOOK;
  if (mg_stub && !cb_on && !mg.ch_loading) mg_ask_chapters(mg.book); // (they couldn't be had before)
}
static void draw_reader(void) {
  if (rfly.phase == FLY_NONE && turn.kind == TURN_OWN) turn_stop();
  if (cb_on) cb_tick();
  mg_take();
  // (picked up where it was left: its page, once the pages are in)
  if (mg_resume_page >= 0 && mg.npages > mg_resume_page) { const int f = mg_front; if (mg_resume_page > 0) mg_rd_go(mg_resume_page); mg_resume_page = -1; mg_front = f; }
  else if (mg_resume_page >= 0 && !mg.pages_loading && mg.npages && mg.npages >= mg.pages_total) mg_resume_page = -1; // (fewer pages now)
  // (where it is, noted for the book: on each turn of a page)
  {
    static int last_page = -1, last_ch = -1, last_seq = -1;
    if (mg.npages && (mg.page != last_page || mg.chapter != last_ch || mg_seq != last_seq) && mg_resume_page < 0) {
      last_page = mg.page; last_ch = mg.chapter; last_seq = mg_seq;
      prog_note();
    }
    prog_flush(0);
  }
  // (gone on with where it was left: the other chapters, now that it's here, or is long in coming)
  if (mg_stub && !cb_on && !mg.ch_loading && !mg.err[0]) {
    static int asked = -1;
    if (asked != mg_seq && (mg.pages_loading ? frame_no - mg_book_at > 90 : mg.npages > 0)) { asked = mg_seq; mg_ask_chapters(mg.book); }
  }
  // (E-Hentai: the next gallery page of picture pages, before they run out)
  static unsigned gal_no; // (it couldn't be had: not asked for again at once)
  if (mg.npages && mg.err[0]) { gal_no = now_at(); mg.err[0] = 0; }
  const char *hop = cb_on ? cb_hop() : NULL; // (it can't be read here: the next source that has it)
  if (gal_no && frame_no - gal_no > 600) gal_no = 0;
  if (mg.src == MS_EHENTAI && !gal_no && !mg.pages_loading && mg.npages && mg.npages < mg.pages_total && mg.page + 10 >= mg.npages) {
    char url[600];
    lv_eh_gallery_url(&mg.books[mg.book], mg.gallery_p, url, sizeof url);
    mg.pages_loading = 1;
    mg_push(MJ_PAGES, mg.book, mg.chapter, url);
  }
  // the pages wanted, asked for (looked over when something's changed, and twice a second: not the queue under its lock every frame)
  {
    static int last_page = -1, last_how;
    int strip = LV_MSRC[mg.src].kind == MK_HWEBTOON, how = rd_how(strip), moved = mg.page != last_page || mg_look == 2;
    if (mg_two != rd_two(strip)) { mg_two = !mg_two; mg_replace(); mg_look = 1; }
    if (mg.npages && (moved || mg_look || how != last_how || every(30))) {
      last_page = mg.page; last_how = how; mg_look = 0;
      if (moved) strip_prefetch(mg.page);
      mg_ask_pages(how);
    }
  }
  // the pages, read as the reading options say (reader.c): this chapter's, as they come
  static ComicSrc src;
  src.n = mg.pages_total > mg.npages ? mg.pages_total : mg.npages;
  src.guess = src.n < 1;
  if (src.guess) src.n = 1;
  src.cur = mg.page; src.tex = mg_rd_tex; src.low = mg_rd_low; src.aspect = mg_rd_aspect; src.go = mg_rd_go; src.now = mg_rd_now; src.close = mg_rd_close; src.finer = mg_rd_finer; src.own = mg_rd_own; src.why = mg_rd_why; src.part = mg_rd_part; src.again = 1;
  src.fly = &rfly; src.behind = mg_behind; src.front = mg_rd_front;
  src.title = mg.book >= 0 && mg.book < mg.nbooks ? mg.books[mg.book].title : "";
  src.strip = LV_MSRC[mg.src].kind == MK_HWEBTOON; // (webtoons: one long strip, as they're made)
  char sl[64]; // (the save button's words)
  if (msave_on) snprintf(sl, sizeof sl, "Saving %d / %d", msave_done, msave_total);
  else snprintf(sl, sizeof sl, "Save %s  □", mg_chapters(mg.src) ? "chapter" : "gallery");
  int sbw = text_w(15, sl) + 48;
  src.room = sbw + 12;
  if (hop || (!mg.npages && mg.err[0])) {
    vita2d_texture *c = mg_rd_front(mg.page);
    rfly.phase = FLY_NONE;
    vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, 255));
    if (c) { // (its cover's there still, dimmer)
      const Rect r = rd_place(&src, mg.page, 0, 1);
      Place p = rd_there(r.x, r.y, r.w, r.h);
      fly_place(&rfly, &p);
      glide(&rd.dim, 1.25f, 0.1f, 0.004f);
      rd_front(c, &p);
    }
    if (hop) { spinner(W / 2, H / 2 - 62, 18); text_center(W / 2, H / 2 - 16, TEXT, 18, "Trying another source"); text_center(W / 2, H / 2 + 12, DIM, 15, hop); }
    else text_center(W / 2, H / 2 - 20, ACC2, 16, mg.err);
    { GROUP(0, 0, sink(key_of(35, 0, 0), touch_on(8, 4, 56, 52)), 34, 30, 1); rrect(12, 10, 44, 40, 20, RGBA(255, 255, 255, 26)); icon("back", 34, 30, TEXT); }
    if (!hop && again_button(W / 2, H / 2 + 4, 1)) { if (cb_on) cb_hop_anew(); mg_read(mg.chapter); }
    else if (hit(8, 4, 56, 52) || (in.pressed & SCE_CTRL_CIRCLE)) { sfx(SFX_BACK); mg_rd_close(); }
    return;
  }
  src.busy = msave_from_book || mg_offline_pending; // (it's here to be saved, not read yet)
  const Input all = in;
  if (msave_from_book) in_none();
  if (comic_reader(&src)) return;
  in = all;
  // (made available offline from the book: its own screen over the reader while it saves, a bar and a
  //  ring and the page it's on; done, back to the book by itself)
  if (msave_from_book) {
    static unsigned seen, done_at, pic_at; static const vita2d_texture *pic_was;
    if (fresh(&seen)) { done_at = 0; pic_was = NULL; }
    if (msave_on) done_at = 0; else if (!done_at) done_at = now_at();
    if (done_at && frame_no - done_at > 50) { done_at = 0; msave_from_book = 0; mg_rd_close(); return; }
    enum { ww = 460, wh = 250, wx = (W - ww) / 2, wy = (H - wh) / 2 };
    WINDOW(124, GO_BACK, wx, wy, ww, wh);
    popup_backdrop(150, win_up);
    rrect(wx, wy + 4, ww, wh, 24, RGBA(0, 0, 0, 110));
    rrect(wx, wy, ww, wh, 24, SURF);
    sheen(wx, wy, ww, wh, 24, 1, 70.0f / wh, 16);
    float f = msave_total > 0 ? fminf(1, msave_done / (float)msave_total) : 0;
    // the page just come, small, at the left
    vita2d_texture *pt = mg.ptex_page[0] >= 0 ? mg.ptex[0] : NULL;
    if (pt != pic_was) { pic_was = pt; pic_at = now_at(); }
    const float in_ = pt ? cv_soft(run(pic_at, 14)) : 0;
    if (in_ < 1) skeleton(wx + 24, wy + 66, 110, 156, 10);
    if (pt) draw_cover_round(pt, wx + 24, wy + 66, 110, 156, 10, RGBA(255, 255, 255, (int)(255 * in_)));
    title(wx + 24, wy + 37, TEXT, 21, msave_on ? "Saving for offline" : "Saved for offline");
    // the ring, and the count in it
    float rcx = wx + 210, rcy = wy + 128, rr = 40;
    ring(rcx, rcy, rr, 3, with_alpha(TEXT, 30));
    arc(rcx, rcy, rr, 3, 0, follow_from(key_of(52, 1, 11), 0, f, 0.15f), ACC);
    const float done_ = done_at ? run(done_at, 20) : 0; // (all of it: the count gives way to a check)
    if (done_ < 1) { char c[32]; snprintf(c, sizeof c, "%d%%", (int)(f * 100)); GROUP(0, 0, 1 - 0.4f * done_, rcx, rcy, 1 - done_); roll_text(key_of(52, 2, 11), rcx, rcy + 7, TEXT, 18, c, 0.5f); }
    if (done_at) { pop_ring_at(done_at, rcx, rcy, rr, ACC); SOFT(done_ < 1); circle(rcx, rcy, (rr - 8) * cv_back(done_), ACC); icon_pop("check", rcx, rcy, 1.3f * cv_back(cv_part(done_, 0.2f, 1)), RGBA(20, 12, 16, 255)); }
    char pg[48]; snprintf(pg, sizeof pg, "%d of %d pages", msave_done, msave_total);
    roll_text(key_of(52, 3, 11), wx + 272, wy + 120, DIM, 15, pg, 0);
    if (msave_series_n) { char sc[48]; snprintf(sc, sizeof sc, "Chapter %d of %d", msave_series_at ? msave_series_at : 1, msave_series_n); roll_text(key_of(52, 4, 11), wx + 272, wy + 144, FAINT, 13, sc, 0); }
    // the bar under it all
    pill_progress(wx + 24, wy + wh - 26, ww - 48, 12, msave_total > 0 ? f : -1, 255);
    win_done(24);
    if (in.pressed & SCE_CTRL_CIRCLE) { msave_from_book = 0; mg_rd_close(); } // (○: back; it carries on saving)
    in.pressed = 0; in.tap = 0;
    return;
  }
  // the save button, with the controls (or □)
  const float su = ro_open || !cfg.cintro ? 0 : follow_from(key_of(36, 0, 0), 0, (msave_on && rfly.phase == FLY_NONE) || rd_controls(&rfly), 0.3f);
  if (su > 0) {
    const int bx = W - 124 - sbw;
    GROUP(0, -40 * (1 - su), sink(key_of(36, 1, 0), in.touching && in.tx >= bx && in.tx < bx + sbw && in.ty < 54), bx + sbw / 2.0f, 30, su);
    rrect(bx, 10, sbw, 40, 20, RGBA(0, 0, 0, 170));
    if (msave_on) spinner(bx + 22, 30, 8); else icon("plus", bx + 22, 30, TEXT);
    roll_text(key_of(36, 2, 0), bx + 38, 36, TEXT, 15, sl, 0);
    if (hit(bx, 6, sbw, 48)) { in.tap = 0; if (!msave_on) msave_start(); }
  }
  if ((in.pressed & SCE_CTRL_SQUARE) && !msave_on && !ro_open) msave_start();
}
