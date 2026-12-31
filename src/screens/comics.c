// The Comics page, which episodes.c draws as it does its own, and a comic's page. What there is to read comes from
// AniList's adult manga and webtoons (core/comics.h): only what's looked at is asked for, the home page's rows in three
// questions, a section's next page, a search. What the sites have besides it, galleries above all, has rows of its own
// there: a site's newest, and what it has of a search. A comic's chapters are looked for by its names on the sources:
// the main one, then the backups that are on, in their order; it's read as any book is (manga_ui.c).
// Compiled inside main.c, after favs.c.

// ---------- what's asked for, and what has come ----------
#define CM_FORM 1   // (how the rows kept on the card are written)
#define CM_HOURS 12 // (older than that they're asked for anew, once they're in sight)
#define CM_BOOKS 20 // (a site's galleries of one comic, at most)
typedef struct { unsigned word, at; int st, more, page, n, cap, old, fails; int *l; } CFeed; // (a section's comics, a site's row's. st: 0 not asked for, 1 on its way, 2 here, 3 not to be had for now; page: 0 only the home page's few of it; word: what it was asked with)
static CFeed cfeed[SEC_END];
static const short CM_HOME[3][LV_CROWS] = { // (the home page's rows, a question each)
  {SEC_TREND, SEC_NEW, SEC_POP, SEC_TOP}, {SEC_GENRE, SEC_GENRE + 1, SEC_GENRE + 2, SEC_GENRE + 3, SEC_GENRE + 4, SEC_GENRE + 5, SEC_GENRE + 6, SEC_GENRE + 7, SEC_GENRE + 8},
  {SEC_GENRE + 9, SEC_GENRE + 10, SEC_GENRE + 11, SEC_GENRE + 12, SEC_GENRE + 13},
};
static struct { int st, old, fails; unsigned at; } chome[3];
static volatile int cm_kept; // (what's kept of them on the card has been looked at)
static int cm_ids_out, cm_ids_ok; static char cm_ids[480]; // (details of some are on their way, of these; the last of them came)
static int cm_what(int code) { return code == SEC_TREND ? LV_CQ_TREND : code == SEC_NEW ? LV_CQ_NEW : code == SEC_POP ? LV_CQ_POP : code == SEC_TOP ? LV_CQ_TOP : code == SEC_TAG ? LV_CQ_TAG : code == SEC_FGRID ? LV_CQ_FIND : LV_CQ_SECT + code - SEC_GENRE; }
static int cm_code(int what) { return what == LV_CQ_TREND ? SEC_TREND : what == LV_CQ_NEW ? SEC_NEW : what == LV_CQ_POP ? SEC_POP : what == LV_CQ_TOP ? SEC_TOP : what >= LV_CQ_SECT && what < LV_CQ_SECT + LV_CSECTS ? SEC_GENRE + what - LV_CQ_SECT : 0; }
static int cm_home_of(int code) { return code == SEC_TREND || code == SEC_NEW || code == SEC_POP || code == SEC_TOP ? 0 : sec_genre(code) ? 1 + (code - SEC_GENRE) / LV_CROWS : -1; }
static int cm_src(int code) { return code >= SEC_FSRC ? code - SEC_FSRC : code >= SEC_SRC ? code - SEC_SRC : -1; } // (whose row it is)

enum { CJ_HOME, CJ_PAGE, CJ_IDS, SJ_ROW, SJ_FIND }; // (the database's: the home page's rows, a section's page, what these are; a site's: a row of its own, a comic to be found there)
typedef struct { int kind, code, page; unsigned word; char words[480]; } CJob;
typedef struct { int kind, src, code, id, gen, alts, names; unsigned word; char words[128], book[200], token[16], title[256], alt[600]; } SJob; // (src: -1: the two front pages'. book: which one it is, known already; names: that many of its names are tried)
typedef struct CGot { struct CGot *next; int kind, code, page, id, gen, ok, old, alts, kept; unsigned word; LvComics c; LvBook *b; int n; LvChapter *ch; int nch; char err[72]; } CGot;
static pthread_mutex_t cgmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cacv = PTHREAD_COND_INITIALIZER, cscv = PTHREAD_COND_INITIALIZER;
static CJob cjobs[8]; static int ncjobs;
static SJob csjobs[ES_MAX + 16]; static int ncsjobs;
static CGot *volatile cgot[2]; // (come: for the page; for a comic's page)
static void cg_give(int find, CGot *g) {
  pthread_mutex_lock(&cgmx);
  CGot *e = cgot[find];
  if (!e) cgot[find] = g; else { while (e->next) e = e->next; e->next = g; }
  pthread_mutex_unlock(&cgmx);
}
static CGot *cg_take(int find) {
  if (!cgot[find] || !lock_now(&cgmx)) return NULL;
  CGot *g = cgot[find];
  cgot[find] = g->next;
  pthread_mutex_unlock(&cgmx);
  return g;
}
static void cg_drop(CGot *g) { lv_comics_free(&g->c); free(g->b); free(g->ch); free(g); }

// ----- the database's thread -----
static int cm_today(void) { const time_t t = time(NULL); struct tm m; localtime_r(&t, &m); return (m.tm_year + 1900) * 10000 + (m.tm_mon + 1) * 100 + m.tm_mday; }
static int cm_hour(void) { return (int)(time(NULL) / 3600); }
static int cm_on(int g) { (void)g; return screen == S_COMICS || screen == S_BOOK || screen == S_READER; }
static volatile int cm_again, cm_cancel;
#define CM_FRONT 3 // (that file: what two sites show large)
static void cm_keep(int p, const char *pack) { // (a question's rows, onto the card)
  char f[64]; MemF m = {0};
  snprintf(f, sizeof f, DATA "/comics_%d.tsv", p);
  mf_printf(&m, "%d %d\n", cm_hour(), CM_FORM);
  for (const char *c = pack; *c; ) { const char *e = strchr(c, '\n'); const int l = e ? (int)(e + 1 - c) : (int)strlen(c); mf_printf(&m, "%.*s", l, c); c += l; }
  file_save(f, &m);
}
static int cm_least(void); // (how much less it opens with: cm_net, below)
static void *cm_ani_main(void *arg) {
  (void)arg;
  pin_to_core(2);
  for (int p = 0; p <= CM_FRONT && !no_traces && cm_least() < 2; p++) { // (as they were the last time: there at once)
    char f[64]; int hour = 0, form = 0;
    snprintf(f, sizeof f, DATA "/comics_%d.tsv", p);
    lv_trail("reads the rows kept of the last time", NULL);
    char *t = file_text(f), *e = t ? strchr(t, '\n') : NULL;
    CGot *g = e && sscanf(t, "%d %d", &hour, &form) == 2 && form == CM_FORM ? calloc(1, sizeof *g) : NULL;
    if (!g) { free(t); continue; }
    memmove(t, e + 1, strlen(e + 1) + 1);
    g->kind = p == CM_FRONT ? SJ_ROW : CJ_HOME; g->code = p == CM_FRONT ? SEC_FEAT : p; g->old = abs(cm_hour() - hour) >= CM_HOURS;
    g->ok = lv_comics_split(t, &g->c) > 0; g->kept = 1;
    if (g->ok) cg_give(0, g); else free(g);
  }
  flag_set(cm_kept, 1);
  lv_trail(NULL, NULL);
  enum { BODY = 32768, A_MINUTE = 24 }; // (it answers thirty a minute)
  LvHttp *h = lv_http_new();
  char *body = malloc(BODY);
  uint64_t asked[A_MINUTE] = {0}, after = 0;
  int ai = 0;
  while (h && body && worker_run) {
    pthread_mutex_lock(&cgmx);
    while (worker_run && !ncjobs) pthread_cond_wait(&cacv, &cgmx);
    if (!worker_run) { pthread_mutex_unlock(&cgmx); break; }
    const CJob j = cjobs[--ncjobs]; // (the newest first)
    pthread_mutex_unlock(&cgmx);
    CGot *g = calloc(1, sizeof *g);
    if (!g) continue; // (cm_tick has it asked for again)
    g->kind = j.kind; g->code = j.code; g->page = j.page; g->word = j.word;
    LvComicAsk q[LV_CROWS];
    int n = 0, count = 0, st = -1;
    if (j.kind == CJ_HOME) for (; n < LV_CROWS && CM_HOME[j.code][n]; n++) q[n] = (LvComicAsk){cm_what(CM_HOME[j.code][n]), "", 1, 18};
    else q[n++] = (LvComicAsk){j.kind == CJ_IDS ? LV_CQ_IDS : cm_what(j.code), j.words, j.page, 50};
    const size_t len = lv_comics_ask(body, BODY, q, n, j.kind == CJ_HOME && !j.code, cm_today());
    uint64_t now = sceKernelGetProcessTimeWide();
    for (; worker_run && cm_on(0) && (now < after || (asked[ai] && now - asked[ai] < 61000000)); now = sceKernelGetProcessTimeWide()) sceKernelDelayThread(100000);
    static const char *const HEAD[] = {"Content-Type: application/json", "Accept: application/json", NULL};
    const LvReq rq = {.method = "POST", .headers = HEAD, .body = body, .body_len = len};
    uint8_t *b = NULL; size_t bn = 0; const char *err = NULL;
    lv_trail("asks AniList for comics", NULL);
    if (len && cm_on(0)) { asked[ai] = now; ai = (ai + 1) % A_MINUTE; st = list_ask_n(0, h, LV_ANILIST, &rq, &b, &bn, 2u << 20, &cm_cancel, cm_on, 0, &cm_again, &err); }
    char *p = st == 200 && b ? lv_comics_pack((const char *)b, bn, q, n, &count) : NULL;
    free(b);
    LOG("comics: %s %d, page %d, asked of AniList -> %d, %d comics\n", j.kind == CJ_HOME ? "home" : j.kind == CJ_IDS ? "details" : "section", j.code, j.page, st, count);
    if (st == 429) after = sceKernelGetProcessTimeWide() + 60000000;
    lv_trail("puts AniList's comics in order", NULL);
    if (p && j.kind == CJ_HOME && !no_traces) cm_keep(j.code, p);
    g->ok = p && (lv_comics_split(p, &g->c) > 0 || j.kind == CJ_IDS); // (none of those asked for by their number: said, too)
    if (!g->ok && cm_on(0)) snprintf(g->err, sizeof g->err, "%s", st == 200 ? "AniList's answer couldn't be read" : err && err[0] ? err : "AniList didn't answer");
    cg_give(0, g);
    lv_trail(NULL, NULL);
  }
  free(body);
  if (h) lv_http_free(h);
  return NULL;
}

// ----- the sites' threads: two, a site each -----
static volatile int cs_gen = 1; // (one more once a comic's page is left: what's still looked for isn't wanted)
static volatile int cs_off[2], cs_again[2];
static int cs_kind[2];          // (what each is doing; under cgmx)
static int cs_on(int g) { return g ? cs_gen == g : screen == S_COMICS; }
// What a site has of a comic: a series with its chapters, or galleries. 1: it's been looked for (g has them, if there are any), 0: no answer
static int cs_find(const MgAsk *a, const SJob *j, CGot *g, const char **err) {
  const LvCatShow c = {.title = j->title, .alt = j->alt};
  const int series = mg_chapters(j->src), known = j->book[0] != 0;
  LvBook was;
  int heard = 0;
  memset(&was, 0, sizeof was);
  snprintf(was.id, sizeof was.id, "%s", j->book); snprintf(was.token, sizeof was.token, "%s", j->token); snprintf(was.title, sizeof was.title, "%s", j->title);
  if (known && series) {
    if (!(g->b = malloc(sizeof *g->b))) { *err = NO_MEMORY; return 0; }
    *g->b = was; g->n = heard = 1;
  }
  for (int nth = 0; !g->n && nth < (LV_MSRC[j->src].whole ? 1 : j->names) && cs_on(j->gen); nth++) {
    char w[128], u[1600]; int total, st, m = 0; float best = 0;
    if (!lv_comic_words(&c, nth, w, sizeof w)) break;
    mg_list_url(j->src, LV_MSRC[j->src].whole ? "" : w, 0, 0, u, sizeof u);
    LvBook *b = NULL;
    const int n = mg_ask_books(a, j->src, u, &b, &total, &st, err);
    if (n < 0) { free(b); if (!heard && !known) return 0; break; }
    heard = 1;
    for (int k = 0; k < n; k++) {
      const float like = lv_comic_like(&c, b[k].title, !series);
      if (like < LV_SHOW_SAME || !lv_comic_book_ok(&b[k]) || (mg_english && lv_comic_raw(b[k].title))) continue;
      if (series) { if (!m || like > best) { best = like; if (k) b[0] = b[k]; m = 1; } } // (the likest one)
      else if (m < CM_BOOKS) { if (m != k) b[m] = b[k]; m++; }
    }
    LOG("comics: \"%s\" on %s -> %d books, %d of them it\n", w, LV_MSRC[j->src].name, n, m);
    if (m) { LvBook *t = realloc(b, (size_t)m * sizeof *b); g->b = t ? t : b; g->n = m; } else free(b);
  }
  if (!cs_on(j->gen)) return 0;
  if (known && !series) { // (the gallery it's been read in: always among them)
    int in_ = 0;
    for (int k = 0; k < g->n && !in_; k++) in_ = !strcmp(g->b[k].id, was.id);
    LvBook *t = in_ ? NULL : realloc(g->b, (size_t)(g->n + 1) * sizeof *t);
    if (t) { memmove(t + 1, t, (size_t)g->n * sizeof *t); t[0] = was; g->b = t; g->n++; }
    heard = 1;
  }
  if (series && g->n && (g->nch = mg_ask_chs(a, j->src, g->b->id, &g->ch, err)) < 0) { g->nch = 0; return 0; }
  return heard;
}
// What two sites show large on their front pages. Each one's cover is named on its own page only: read once, and kept with the rest. A site that doesn't answer: the other's alone
static int cs_fronts(const MgAsk *a, CGot *g, const char **err) {
  enum { MOST = 20 };
  LvFront *f = malloc(MOST * 2 * sizeof *f);
  char *was = f && !no_traces ? file_text(DATA "/comics_3.tsv") : NULL;
  int n = 0, all = 1, heard = 0;
  if (!f) { *err = NO_MEMORY; return 0; }
  for (int s = 0; s < LV_FRONTS && cs_on(a->gen); s++) {
    uint8_t *b = NULL; size_t bn = 0;
    const int st = mg_ask(a, LV_FRONT[s].url, NULL, &b, &bn, 4u << 20, err), m = st == 200 && b ? lv_comics_front(LV_FRONT[s].src, (char *)b, f + n, MOST) : 0;
    free(b);
    LOG("comics: %s's front page -> %d, %d with a wide picture\n", LV_MSRC[LV_FRONT[s].src].name, st, m);
    n += m; all &= m > 0; heard |= st == 200;
  }
  for (int k = 0; k < n && cs_on(a->gen); k++) {
    char slug[280]; uint8_t *b = NULL; size_t bn = 0; const char *no = NULL;
    snprintf(slug, sizeof slug, "%s/%s", LV_MSRC[f[k].src].name, f[k].id);
    if (was && lv_comics_poster(was, slug, f[k].poster, sizeof f[k].poster)) continue;
    if (mg_ask(a, f[k].page, NULL, &b, &bn, 4u << 20, &no) != 200 || !b || !lv_wide_of((char *)b, f[k].poster, sizeof f[k].poster)) all = 0;
    free(b);
  }
  if (!cs_on(a->gen)) n = 0;
  char *p = n ? lv_comics_fronts(SEC_FEAT, f, n) : NULL;
  if (p && !no_traces && (all || !was)) cm_keep(CM_FRONT, p); // (half of it doesn't take the place of all that's kept)
  free(f); free(was);
  if (n && !p) *err = NO_MEMORY; else if (heard && !n) *err = "No comics on the front pages";
  return p && lv_comics_split(p, &g->c) > 0;
}
static void *cm_site_main(void *arg) {
  const int me = (int)(intptr_t)arg;
  pin_to_core(2);
  LvHttp *h = lv_http_new();
  while (h && worker_run) {
    pthread_mutex_lock(&cgmx);
    cs_kind[me] = -1;
    while (worker_run && !ncsjobs) pthread_cond_wait(&cscv, &cgmx);
    if (!worker_run) { pthread_mutex_unlock(&cgmx); break; }
    int at = 0;
    while (at < ncsjobs && csjobs[at].kind != SJ_FIND) at++;
    if (at == ncsjobs) at = 0;
    const SJob j = csjobs[at];
    memmove(csjobs + at, csjobs + at + 1, (size_t)(--ncsjobs - at) * sizeof *csjobs);
    cs_off[me] = 0; cs_kind[me] = j.kind;
    pthread_mutex_unlock(&cgmx);
    CGot *g = calloc(1, sizeof *g);
    if (!g) continue;
    g->kind = j.kind; g->code = j.code; g->word = j.word; g->id = j.id; g->gen = j.gen; g->alts = j.alts;
    const MgAsk a = {h, &cs_off[me], &cs_again[me], cs_on, j.gen, 2};
    const char *err = NULL;
    if (j.kind == SJ_FIND) g->ok = cs_find(&a, &j, g, &err);
    else if (j.src < 0) g->ok = cs_fronts(&a, g, &err);
    else {
      char u[1600]; LvBook *b = NULL; int total, st, m = 0;
      mg_list_url(j.src, j.words, j.src == MS_MANGADEX && !j.words[0], 0, u, sizeof u);
      const int n = mg_ask_books(&a, j.src, u, &b, &total, &st, &err);
      for (int k = 0; k < n; k++) if (mg_fits(j.src, b[k].title, j.words)) { if (m != k) b[m] = b[k]; m++; }
      if (n >= 0) g->ok = lv_comics_split(lv_comics_books(j.src, LV_CROW_SRC + j.src, b, m, n > 0), &g->c) > 0;
      free(b);
      LOG("comics: %s's %s%s -> %d, %d books\n", LV_MSRC[j.src].name, j.words[0] ? "answer to " : "newest", j.words, st, m);
    }
    if (!g->ok && cs_on(j.gen)) snprintf(g->err, sizeof g->err, "%s", err && err[0] ? err : "No answer"); // (nothing said: it was given up, not asked for in vain)
    cg_give(j.kind == SJ_FIND, g);
    lv_trail(NULL, NULL);
  }
  if (h) lv_http_free(h);
  return NULL;
}
// ----- a net under the page -----
// Comics closed the whole app on a real Vita as it was opened (December 2026), and nothing tried here made it do that. So the
// first opening of each session is watched over. While it goes on, what each thread's at, where the page has got to and how much
// memory is left are written down on the card (core/trail.h), and so is that it was opened, with how far it came; that's taken
// back once the page has stood for half a minute, or been left. Not taken back, it closed the app: the next start says what
// was going on (closed_ui.c), and Comics opens with one step less, for a week (cm_least):
//   1: without the names as they write them themselves, or lettered here (cm_untitled): plain ones. It had been fine till those came
//   2: the plain way too (plain_way): no banner, no large textures kept from page to page, nothing read of the last time's rows
//   3: and nothing of the sites: AniList's rows alone
//   4: not that page at all: the main source's own list of books
// Where an older app of ours was closed by it, it begins at 3, and has a step more each time it's come back to, or at the next
// start, if it went well
// (2: it was the system's semaphores, used up by the locks of twenty sites' connections: core/locks.c. 3: it still did, now a moment later)
#define CM_NET 4 // (one more when what closed it is put right: those written down till then don't count any more. 4: a comic being read taken for one of the catalogue, ep_build_feats)
static struct { int read, on, least, got, held, stood, back; unsigned at; } cm_net; // (least: how much less it opens with; on: 1, this opening's being looked at, 2, it's over; got: how far it came; held: the day since when it's no more than that, 0: it's on its way up; stood: it was looked at for a moment; back: it has just come a step up)
static volatile int cm_trailing; // (cm_trail_main's at it)
static int cm_least(void) { return cm_net.least; }
static void cm_net_note(int open) {
  if (no_traces) return;
  MemF m = {0};
  mf_printf(&m, "%d %d %d %d %d\n", CM_NET, cm_net.least, cm_net.got, cm_net.held, open);
  file_save(DATA "/comics_open.txt", &m);
}
static void cm_net_read(void) { // (before anything of the page's is begun)
  if (cm_net.read) return;
  cm_net.read = 1;
  char *t = kept_text(DATA "/comics_open.txt");
  int form = 0, least = 0, got = 0, held = 0, open = 0;
  const int n = t ? sscanf(t, "%d %d %d %d %d", &form, &least, &got, &held, &open) : 0, today = cm_hour() / 24;
  free(t);
  if (n >= 2 && form == 2 && least > 0) { cm_net.least = 3; return; }
  if (n < 5 || form != CM_NET) return;
  if (open) { least++; held = today; }
  else if (least > 0 && (!held || abs(today - held) >= 7)) { least--; held = 0; cm_net.back = 1; }
  cm_net.least = least < 0 ? 0 : least > 4 ? 4 : least; cm_net.held = held;
  if (open && cm_net.least > 3) cm_net_note(0); // (that isn't watched over: said now)
}
static void cm_retry(void);
static void cm_net_again(void) { if (cm_net.on == 2) { cm_net.on = 0; cm_retry(); } } // (the next opening is looked at as this session's first was)
static void cm_net_more(void) { // (as the page is come back to: a step more, if the last one went well)
  if (cm_net.on != 2 || !cm_net.least || cm_net.held || flag_get(cm_trailing)) return;
  if (cm_net.stood) { cm_net.least--; cm_net.back = 1; }
  cm_net_again();
}
static void cm_net_whole(void) { cm_net.least = cm_net.held = 0; cm_net_note(0); if (!flag_get(cm_trailing)) cm_net_again(); } // (closed_ui.c: everything again, whatever happened)
static void cm_step(int got) { // (this session's first opening has come that far)
  if (cm_net.on != 1 || got <= cm_net.got) return;
  cm_net.got = got;
  cm_net_note(1);
}
static void *cm_trail_main(void *arg) { // (where the page is, and the memory, as long as it's watched over; the threads say theirs themselves)
  (void)arg;
  const char *said = NULL; char l[LV_TRAIL_LINE];
  for (int k = 0; k < 200 && !flag_get(closed_read); k++) sceKernelDelayThread(10000); // (the last time's is still to be read)
  if (!lv_trail_begin(CLOSED_TRAIL)) { flag_set(cm_trailing, 0); return NULL; }
  for (int k = 0; worker_run && *(volatile int *)&cm_net.on == 1; k++) {
    const char *const now = lv_trail_step;
    const unsigned in_ = frame_no - cm_net.at;
    if (now != said) { said = now; snprintf(l, sizeof l, "Comics, picture %u, past: %.60s", in_, now ? now : "nothing yet"); lv_trail_at(0, l); }
    if (k % 24 == 0) {
      int user = 0, cdram = 0;
      mem_free(&user, &cdram);
      snprintf(l, sizeof l, "Picture %u: %d of %d MB, %d + %d MB free", in_, heap_start ? (int)(((char *)sbrk(0) - heap_start) >> 20) : 0, (int)(_newlib_heap_size_user >> 20), user >> 20, cdram >> 20);
      lv_trail_at(1, l);
    }
    sceKernelDelayThread(in_ < 240 ? 10000 : 60000);
  }
  if (!worker_run) { flag_set(cm_trailing, 0); return NULL; }
  lv_trail_end();
  sceIoRemove(CLOSED_TRAIL); // (nothing happened)
  flag_set(cm_trailing, 0);
  return NULL;
}
static void cm_net_open(void) {
  if (cm_net.on) return;
  cm_net.on = 1; cm_net.at = frame_no;
  if (cm_net.least || cm_net.back) {
    static const char *const LESS[] = {"", "Comics closed the app, so its custom titles are off for now", "Comics closed the app, so it opens without its banner and custom titles for now", "Comics closed the app, so it shows AniList's rows alone for now"};
    static const char *const UP[] = {"Step 4 of 4: Comics has its custom titles again", "Step 3 of 4: Comics has its banner again. Come back to it for custom titles", "Step 2 of 4: Comics has the sites again. Come back to it for its banner", "Step 1 of 4, as Comics closed the app before: AniList's rows. Come back to it for more"};
    say((cm_net.held ? LESS : UP)[cm_net.least]);
    message_until = frame_no + 420;
  }
  cm_net.back = 0;
  cm_net.got = 0;
  cm_net_note(1);
  flag_set(cm_trailing, !no_traces);
  if (!no_traces && !aside(cm_trail_main, NULL, 64)) flag_set(cm_trailing, 0);
}
static int cm_net_wait(void) { // (nothing's asked for nor taken in before that's on the card: a few frames, once a session)
  const unsigned in_ = frame_no - cm_net.at;
  return cm_net.on == 1 && ((in_ < 12 && !saver_idle()) || (in_ < 40 && !no_traces && !lv_trail_is));
}
static void cm_net_over(void) { cm_net.stood = frame_no - cm_net.at >= 240; cm_net.on = 2; cm_net_note(0); }
static void cm_net_tick(void) { // (every frame, whatever's shown)
  plain_way = cm_net.least > 1 && cm_on(0); // (Episodes and the rest keep theirs)
  if (cm_net.on == 1 && (screen != S_COMICS || frame_no - cm_net.at >= 1800)) cm_net_over();
}
static void cm_net_away(void) { if (cm_net.on == 1) cm_net_over(); } // (the PS button: closed from there, it hasn't closed itself)
static int cm_threads; // (1: the database's, and how many of the sites')
static Threads cm_ani = {.what = cm_ani_main, .kb = 256, .many = 1}, cm_sites = {.what = cm_site_main, .kb = 256, .many = 2};
static void cm_start(void) {
  cm_net_read();
  if (!cm_threads) { cm_threads = 3; threads_begin(&cm_ani); threads_begin(&cm_sites); }
  else if (threads_none(&cm_ani)) cm_threads = 0; // (tried again at the next look)
  else if (threads_none(&cm_sites)) cm_threads = 1;
}
// (from the Browser, nothing going on there: Episodes' threads, then Comics', begun, and what the card keeps for them read. Opened
//  for the first time, the page had all of that to do in its first two screens. Nobody goes online until it's opened)
static void pages_ready(void) {
  static int done;
  if (done == 0) shows_start();
  if (done == 1) cm_start();
  if (done < 2) done++;
}
static int cm_ask(int kind, int code, int page, unsigned word, const char *words) { // (1: it's on its way)
  if (!cm_threads || !lock_now(&cgmx)) return 0;
  if (ncjobs == COUNT(cjobs)) { // (the oldest goes: it's asked for again when it's looked at)
    if (cjobs[0].kind == CJ_HOME) { chome[cjobs[0].code].st = 0; for (int k = 0; k < LV_CROWS; k++) if (CM_HOME[cjobs[0].code][k] && cfeed[CM_HOME[cjobs[0].code][k]].st == 1) cfeed[CM_HOME[cjobs[0].code][k]].st = 0; }
    else if (cjobs[0].kind == CJ_PAGE) cfeed[cjobs[0].code].st = cfeed[cjobs[0].code].n ? 2 : 0;
    else cm_ids_out = 0;
    memmove(cjobs, cjobs + 1, (size_t)--ncjobs * sizeof *cjobs);
  }
  CJob *j = &cjobs[ncjobs++];
  j->kind = kind; j->code = code; j->page = page; j->word = word;
  snprintf(j->words, sizeof j->words, "%s", words);
  pthread_cond_signal(&cacv);
  pthread_mutex_unlock(&cgmx);
  return 1;
}

// ---------- the page's side of it (the drawing thread's) ----------
static int ms_named(const char *name) { for (int k = 0; k < MS_N; k++) if (!strcmp(name, LV_MSRC[k].name)) return k; return -1; }
static unsigned cm_word(int code) { return (code == SEC_TAG ? (unsigned)addr_key(ep_tag_name) : code == SEC_FGRID || code >= SEC_FSRC ? (unsigned)addr_key(ep_words) : 0) ^ (code >= SEC_SRC ? (unsigned)mg_english : 0); }
static CFeed *cm_feed(int code) { // (what it holds is of other words: afresh)
  CFeed *f = &cfeed[code];
  const unsigned w = cm_word(code);
  if (f->word != w) { f->word = w; f->st = f->more = f->page = f->n = f->old = f->fails = 0; }
  return f;
}
static int cm_due(int fails, unsigned at) { return frame_no - at >= 600u << (fails < 5 ? fails - (fails > 0) : 4); } // (10 seconds after the first time, 20, 40 …)
static int cm_state(int code) {
  if (code == SEC_HOME || code == SEC_FAVS || code == SEC_SRCS || code == SEC_FOUND) return 0;
  const CFeed *f = cm_feed(code);
  return f->st == 2 ? 0 : f->st == 3 ? 2 : 1;
}
static int cm_more(int code) { return code == SEC_FAVS || code == SEC_HOME ? 0 : cm_feed(code)->more; }
static void cm_out_look(int k) { // (hidden, itself or by its categories: as cat_outs does for them all)
  char p[280]; int h = 0;
  snprintf(p, sizeof p, "%s%s", cp->kind, cat_.l[k].slug);
  for (int i = 0; i < cat_.l[k].ntags && !h; i++) h = cat_.hid[cat_.l[k].tag[i]];
  cat_.out[k] = (char)(vbh_has_key(p) | (h ? 2 : 0));
}
// What's come, into the catalogue: each comic once, where it stays; and room for what the page keeps of each. 0: no memory for it, and it's let go of
static int cm_take_in(LvComics *c) {
  const int n0 = cpool.n, t0 = cpool.tags.n;
  char *o = realloc(cat_.out, (size_t)(n0 + c->n) + 1), *h = realloc(cat_.hid, (size_t)(t0 + c->tags.n) + 1);
  if (o) cat_.out = o;
  if (h) cat_.hid = h;
  if (!o || !h || lv_pool_take(&cpool, c)) { lv_comics_free(c); return 0; }
  cat_.l = cpool.l; cat_.n = cpool.n; cat_.tags = cpool.tags;
  memset(cat_.out + n0, 0, (size_t)(cat_.n - n0)); memset(cat_.hid + t0, 0, (size_t)(cat_.tags.n - t0));
  ehid_load(); vbh_load();
  if (cat_.tags.n > t0) {
    for (int k = 0; k < nehid; k++) { const int t = tag_at(ehid[k]); if (t >= t0) cat_.hid[t] = 1; }
    for (int k = 0; k < LV_CSECTS; k++) cat_.sec[k] = LV_CSECT[k].tag ? tag_at(LV_CSECT[k].tag) : LV_CSECT[k].genre ? tag_at(LV_CSECT[k].genre) : -1;
  }
  for (int k = n0; k < cat_.n; k++) cm_out_look(k);
  for (int r = 0; r < c->nrow; r++) for (int k = 0; k < c->row[r].n; k++) if (c->row[r].at[k] < n0) cm_out_look(c->row[r].at[k]); // (more may be known of it now)
  return 1;
}
static void cm_fill(CFeed *f, const LvComicRow *r, int page, int old) {
  if (page < 2) f->n = 0;
  if (f->n + r->n > f->cap) { int *t = realloc(f->l, (size_t)(f->n + r->n + 32) * sizeof *t); if (t) { f->l = t; f->cap = f->n + r->n + 32; } }
  for (int k = 0; k < r->n && f->n < f->cap; k++) { int in_ = 0; for (int i = 0; i < f->n && !in_; i++) in_ = f->l[i] == r->at[k]; if (!in_) f->l[f->n++] = r->at[k]; }
  f->st = 2; f->more = r->more; f->page = page; f->old = old; f->fails = 0; f->at = frame_no;
}
static void cm_not(CFeed *f, int tried) { f->st = tried ? 3 : f->n ? 2 : 0; f->fails += tried; f->at = frame_no; } // (it hasn't come; tried: it was asked for in vain, not given up)
static char cm_err[72]; // (why nothing came, the last time)
static void cm_put(CGot *g) {
  const int tried = g->err[0] != 0, ok = g->ok && (!g->c.n || cm_take_in(&g->c));
  if (!ok && tried) snprintf(cm_err, sizeof cm_err, "%s", g->err);
  if (g->kind == CJ_IDS) { // (those it doesn't give, or that are never to be shown, aren't)
    cm_ids_out = 0; cm_ids_ok = ok;
    for (const char *p = cm_ids; ok && *p; p += strcspn(p, ","), p += *p == ',') {
      char s[32]; snprintf(s, sizeof s, "al/%.*s", (int)strcspn(p, ","), p);
      const int k = lv_pool_find(&cpool, s);
      if (k >= 0 && cpool.l[k].going == LV_NAME_ONLY) cpool.l[k].going = LV_NAME_NEVER;
    }
  } else if (g->kind == CJ_HOME) {
    chome[g->code].st = ok ? 2 : tried ? 3 : 0; chome[g->code].old = ok && g->old; chome[g->code].at = frame_no; chome[g->code].fails = ok ? 0 : chome[g->code].fails + tried;
    for (int k = 0; k < LV_CROWS && CM_HOME[g->code][k]; k++) {
      CFeed *f = cm_feed(CM_HOME[g->code][k]);
      const LvComicRow *r = NULL;
      for (int i = 0; ok && i < g->c.nrow; i++) if (cm_code(g->c.row[i].code) == CM_HOME[g->code][k]) r = &g->c.row[i];
      if (f->page) continue; // (opened as a section since: it has more than that)
      if (r) cm_fill(f, r, 0, 0); else if (f->st != 2) cm_not(f, tried || ok);
    }
  } else if (g->code > 0 && g->code < SEC_END) {
    CFeed *f = cm_feed(g->code);
    if (f->word != g->word) ; // (other words since)
    else if (ok && g->c.nrow) cm_fill(f, &g->c.row[0], g->page, g->old);
    else cm_not(f, tried || ok);
  }
  if (ok) lv_comics_free(&g->c);
  ep_stale = 1;
}
static void cm_ask_site(int code, CFeed *f) {
  if (cm_least() > 2) { f->st = 3; f->at = frame_no; f->fails = 5; snprintf(cm_err, sizeof cm_err, "The sites aren't asked: see Settings, Closed by itself"); return; }
  if (cm_threads < 2 || !lock_now(&cgmx)) return;
  if (ncsjobs < COUNT(csjobs)) {
    SJob *j = &csjobs[ncsjobs++];
    memset(j, 0, sizeof *j);
    j->kind = SJ_ROW; j->src = cm_src(code); j->code = code; j->word = f->word;
    if (code >= SEC_FSRC) snprintf(j->words, sizeof j->words, "%s", ep_words);
    f->st = 1; f->at = frame_no;
    pthread_cond_signal(&cscv);
  }
  pthread_mutex_unlock(&cgmx);
}
static void cm_ask_names(void);
static unsigned cm_sec_at; static int cm_sec_was; // (the section that's open, since when)
static void cm_want(int code, int grid) {
  if (code == SEC_FAVS) { cm_ask_names(); return; }
  if (code == SEC_HOME || code == SEC_SRCS || code == SEC_FOUND || !flag_get(cm_kept) || cm_net_wait()) return;
  CFeed *f = cm_feed(code);
  if (f->st == 1 || (f->st == 3 && !cm_due(f->fails, f->at))) return;
  if (code >= SEC_SRC || code == SEC_FEAT) { if (f->st != 2 || f->old) cm_ask_site(code, f); return; }
  const int p = cm_home_of(code);
  if (!grid && p >= 0) { // (its row: with the others of its question)
    if (chome[p].st == 1 || (chome[p].st == 2 && !chome[p].old) || (chome[p].st == 3 && !cm_due(chome[p].fails, chome[p].at)) || !cm_ask(CJ_HOME, p, 1, 0, "")) return;
    chome[p].st = 1;
    for (int k = 0; k < LV_CROWS && CM_HOME[p][k]; k++) { CFeed *q = cm_feed(CM_HOME[p][k]); if (q->st != 2) { q->st = 1; q->at = frame_no; } }
    return;
  }
  if (f->st == 2 && f->page && !f->more) return;
  if (grid && now_at() - cm_sec_at < 18) return; // (only looked at in passing)
  if (cm_ask(CJ_PAGE, code, f->st == 2 || f->n ? f->page + 1 : 1, f->word, code == SEC_TAG ? ep_tag_name : code == SEC_FGRID ? ep_words : "")) { f->st = 1; f->at = frame_no; }
}

// ----- the favourites: the catalogue's (comic_favs.tsv), then the sites' own books among the Browser's (favorites.tsv) -----
static void cm_names(void) { // (those the catalogue hasn't got yet, by what's kept of them: some a frame)
  static unsigned ver; static int from;
  efavs_load();
  if (!favs_loaded) favs_load();
  const unsigned v = (favs_ver * 4099 + (unsigned)nefavs) ^ (nefavs ? (unsigned)addr_key(efavs[0].slug) : 0) ^ (cpool.at.cap ? 0 : 1);
  if (ver != v) { ver = v; from = 0; }
  const int all = nefavs + nfavs;
  if (from >= all) return;
  enum { A_TIME = 32 };
  LvComicName nm[A_TIME]; LvBook *bk = NULL;
  int n = 0, src = -1;
  for (int seen = 0; from < all && n < A_TIME && seen < 400; from++, seen++) {
    if (from < nefavs) { const EFav *e = &efavs[from]; if (lv_pool_find(&cpool, e->slug) < 0) nm[n++] = (LvComicName){e->slug, e->title, e->poster}; continue; }
    if (n && src < 0) break;
    const Fav *f = &favs[from - nefavs];
    const int s = f->kind == FAV_COMIC ? ms_named(f->site) : -1;
    if (s < 0) continue;
    if (n && s != src) break; // (one site's at a time)
    char slug[280];
    snprintf(slug, sizeof slug, "%s/%s", f->site, f->page);
    if (lv_pool_find(&cpool, slug) >= 0 || (!bk && !(bk = calloc(A_TIME, sizeof *bk)))) continue;
    LvBook *b = &bk[n++];
    src = s;
    snprintf(b->id, sizeof b->id, "%s", f->page); snprintf(b->token, sizeof b->token, "%s", f->extra); snprintf(b->title, sizeof b->title, "%s", f->title); snprintf(b->cover, sizeof b->cover, "%s", f->preview);
    b->pages = f->length;
  }
  LvComics c;
  if (n && lv_comics_split(bk ? lv_comics_books(src, 0, bk, n, 0) : lv_comics_names(0, nm, n), &c) > 0 && cm_take_in(&c)) { lv_comics_free(&c); ep_stale = 1; }
  free(bk);
}
static int cm_ask_ids(const char *ids) {
  if (cm_ids_out || !cm_ask(CJ_IDS, SEC_FAVS, 1, 0, ids)) return 0;
  cm_ids_out = 1; cm_ids_ok = 0;
  snprintf(cm_ids, sizeof cm_ids, "%s", ids);
  return 1;
}
static void cm_ask_names(void) { // (and what the database says of those of which only the name is known)
  static int tries; static unsigned at;
  if (cm_ids_out || tries >= 4 || (tries && frame_no - at < 1800) || !flag_get(cm_kept)) return;
  char ids[480]; size_t n = 0; int many = 0;
  for (int k = 0; k < nefavs && many < 50 && n + 16 < sizeof ids; k++) {
    const int p = lv_pool_find(&cpool, efavs[k].slug);
    if (p >= 0 && cpool.l[p].going == LV_NAME_ONLY && !strncmp(efavs[k].slug, "al/", 3)) { n += (size_t)snprintf(ids + n, sizeof ids - n, "%s%.10s", n ? "," : "", efavs[k].slug + 3); many++; }
  }
  if (n && cm_ask_ids(ids)) { tries++; at = frame_no; }
}
static const char *own_id(const char *slug) { const char *s = strchr(slug, '/'); return s ? s + 1 : slug; }
static int cm_own_fav(const char *slug) { if (!favs_loaded) favs_load(); return fav_find(FAV_COMIC, own_id(slug)) >= 0; }
static const char *cm_whole(const LvCatShow *s) { return s->alt && s->alt[0] ? s->alt : s->title; } // (a site's book's: its title there, all of it)
static void cm_own_fav_flip(const char *slug) {
  const int k = lv_pool_find(&cpool, slug);
  char site[48];
  snprintf(site, sizeof site, "%.*s", (int)strcspn(slug, "/"), slug);
  const int src = ms_named(site);
  LvBook b;
  memset(&b, 0, sizeof b);
  snprintf(b.id, sizeof b.id, "%s", own_id(slug));
  if (k >= 0) { const LvCatShow *s = &cpool.l[k]; snprintf(b.title, sizeof b.title, "%s", cm_whole(s)); snprintf(b.cover, sizeof b.cover, "%s", s->poster); snprintf(b.token, sizeof b.token, "%s", s->by); b.pages = s->episodes; }
  if (src >= 0 && (k >= 0 || cm_own_fav(slug))) fav_toggle_comic(&b, src);
}

// ----- the rows and sections -----
static int cm_srcs(int *o) { // (the sources that are on: the main one, then those with things of their own, galleries and short comics, then the others)
  int n = 0;
  for (int pass = 0; pass < 3; pass++) for (int k = 0; k < nes; k++) {
    const int id = es_ord[k], s = es_msrc(id);
    if (s >= 0 && es_tab[id].on && (!k ? 0 : mg_chapters(s) ? 2 : 1) == pass) o[n++] = s;
  }
  return n;
}
static int cm_row(int c) {
  static short rows[ER_MAX]; static int n;
  if (!c) {
    int s[ES_MAX]; const int ns = cm_srcs(s);
    int at = 0;
    n = 0;
#define ROW(code) do { if (n < ER_MAX) rows[n++] = (short)(code); } while (0)
    if (ep_sec == SEC_SRCS) for (; at < ns; at++) ROW(SEC_SRC + s[at]);
    else if (ep_sec == SEC_FOUND) { ROW(SEC_FGRID); for (; at < ns; at++) ROW(SEC_FSRC + s[at]); }
    else {
      ROW(SEC_HOME); ROW(SEC_TREND); ROW(SEC_FEAT); ROW(SEC_NEW); if (at < ns) ROW(SEC_SRC + s[at++]);
      ROW(SEC_POP); if (at < ns) ROW(SEC_SRC + s[at++]);
      ROW(SEC_TOP); ROW(SEC_FAVS); if (at < ns) ROW(SEC_SRC + s[at++]);
      for (int k = 0; k < LV_CSECTS; k++) { if (!sec_off(k)) ROW(SEC_GENRE + k); if (k % 2 && at < ns) ROW(SEC_SRC + s[at++]); }
    }
#undef ROW
  }
  return c < n ? rows[c] : -1;
}
static const char *cm_name(int code) {
  static char b[80];
  if (code >= SEC_SRC) { snprintf(b, sizeof b, "%s %s", code >= SEC_FSRC ? "On" : "New on", msource_name(cm_src(code))); return b; }
  return code == SEC_HOME ? "Continue reading" : code == SEC_FOUND ? ep_words : code == SEC_FGRID ? "In the catalogue" : code == SEC_TREND ? "Trending" : code == SEC_FEAT ? "Featured" : code == SEC_NEW ? "New comics" : code == SEC_POP ? "Popular" : code == SEC_TOP ? "Top rated"
    : code == SEC_FAVS ? "Your favourites" : code == SEC_SRCS ? "On the sources" : code == SEC_TAG ? ep_tag_name : LV_CSECT[code - SEC_GENRE].name;
}
static const char *cm_icon(int code) { return code == SEC_HOME ? "sec_book" : code == SEC_FOUND || code == SEC_FGRID ? "search" : code == SEC_TREND ? "flame" : code == SEC_FEAT ? "layers" : code == SEC_NEW ? "newest" : code == SEC_POP ? "crown" : code == SEC_TOP ? "star" : code == SEC_FAVS ? "sec_heart" : code >= SEC_SRC || code == SEC_SRCS ? "layers" : "tag"; }
static int cm_list(int code, int *o, int most) {
  int n = 0;
  if (code == SEC_HOME || code == SEC_FOUND || code == SEC_SRCS) return 0;
  if (code == SEC_FAVS) {
    efavs_load();
    if (!favs_loaded) favs_load();
    for (int k = 0; k < nefavs && n < most; k++) { const int c = cat_slug(efavs[k].slug); if (c >= 0 && !cat_out(c)) o[n++] = c; }
    for (int k = 0; k < nfavs && n < most; k++) if (favs[k].kind == FAV_COMIC) { char s[280]; snprintf(s, sizeof s, "%s/%s", favs[k].site, favs[k].page); const int c = cat_slug(s); if (c >= 0 && !cat_out(c)) o[n++] = c; }
    return n;
  }
  const CFeed *f = cm_feed(code);
  for (int k = 0; k < f->n && n < most; k++) if (!cat_out(f->l[k])) o[n++] = f->l[k];
  // (and, once that's all of it, or while it's on its way, what's here already and belongs there: of a search, of a category)
  const int find = code == SEC_FGRID, tag = code != ep_sec ? -1 : code == SEC_TAG ? ep_tag : sec_genre(code) ? cat_.sec[code - SEC_GENRE] : -1;
  if (find || (tag >= 0 && (f->st != 2 || (f->page && !f->more)))) {
    static int l[96]; const int have = n, m = find ? lv_cat_search(cat_.l, cat_.n, ep_words, l, COUNT(l)) : cat_.n;
    for (int k = 0; k < m && n < most; k++) {
      const int c = find ? l[k] : k;
      if (cat_out(c) || (find ? cat_.l[c].src != 0 : !lv_cat_has(&cat_.l[c], tag))) continue;
      int in_ = 0;
      for (int i = 0; i < have && !in_; i++) in_ = o[i] == c;
      if (!in_) o[n++] = c;
    }
  }
  return n;
}
static int cm_tag_uses(int *u) { for (int k = 0; k < cat_.n; k++) for (int i = 0; i < cat_.l[k].ntags; i++) u[cat_.l[k].tag[i]]++; return cat_.tags.n; }
static void cm_all(int code) { // (that site's own list: its newest, or what it has of the words searched for)
  const char *w = code >= SEC_FSRC ? ep_words : "";
  if (strcmp(mg.query, w)) { snprintf(mg.query, sizeof mg.query, "%s", w); mg_alone = 1; } // (another list than it had)
  if (cm_src(code) == MS_MANGADEX && mg.order != !w[0]) { mg.order = !w[0]; mg_alone = 1; }
  sfx(SFX_SELECT);
  manga_open(cm_src(code));
}

// ----- those being read (manga_ui.c's prog, the last read first) -----
static int cm_reads(void) { prog_load(); return prog ? nprog : 0; }
static const char *cm_read_slug(int w) {
  static char b[4][280]; static int at;
  if (prog[w].slug[0]) return prog[w].slug;
  at = (at + 1) & 3;
  snprintf(b[at], sizeof b[0], "%s/%s", prog[w].src, prog[w].id);
  return b[at];
}
static int cm_reading(const char *slug) {
  prog_load();
  const char *id = own_id(slug); const int own = strncmp(slug, "al/", 3) != 0;
  for (int k = 0; k < nprog; k++) if (own ? !prog[k].slug[0] && !strcmp(prog[k].id, id) && !strncmp(slug, prog[k].src, (size_t)(id - slug - 1)) : !strcmp(prog[k].slug, slug)) return k;
  return -1;
}
static const char *cm_read_title(int w) { static char o[200]; lv_comic_short(prog[w].title, o, sizeof o); return o; } // (for its tile: good till the next one's asked for)
static unsigned cm_read_ver(void) { prog_load(); return prog_ver; }
static const char *cm_read_poster(int w) { return prog[w].cover; }
static float cm_read_far(int w) { return prog[w].total > 0 ? fminf(1, (prog[w].page + 1) / (float)prog[w].total) : 0.02f; }
static void cm_read_words(int w, char *o, size_t cap) { // "Chapter 12 · page 5 of 30"
  const Prog *g = &prog[w];
  char c[64] = "", p[40];
  if (g->chlabel[0]) { const float no = lv_chapter_no(g->chlabel); if (no >= 0) snprintf(c, sizeof c, "Chapter %g", no); else snprintf(c, sizeof c, "%.40s", g->chlabel); lv_utf8_whole(c); }
  if (g->total > 0) snprintf(p, sizeof p, "%s %d of %d", c[0] ? "page" : "Page", g->page + 1, g->total); else snprintf(p, sizeof p, "%s %d", c[0] ? "page" : "Page", g->page + 1);
  snprintf(o, cap, "%s%s%s", c, c[0] ? " \u00b7 " : "", p);
}
static void cm_read_drop(int w) {
  if (w < 0 || w >= nprog) return;
  memmove(prog + w, prog + w + 1, (size_t)(nprog - w - 1) * sizeof *prog); nprog--;
  prog_ver++; prog_write(); ep_stale = 1;
}

// ---------- a comic looked for on the sources ----------
typedef struct { int st, alt; unsigned since; LvBook *b; int n; LvChapter *ch; int nch; char err[72]; } CmAt; // (alt: its other names were known then)
typedef struct { unsigned key, used; CmAt at[ES_MAX]; } CmFound;
static CmFound cfound[4]; // (the last comics looked at)
static int cm_ver;        // (one more with each answer)
static CmFound *cm_found(unsigned key) {
  CmFound *old = &cfound[0];
  for (int k = 0; k < COUNT(cfound); k++) { if (cfound[k].key == key) { cfound[k].used = drawn_no; return &cfound[k]; } if (!cfound[k].key || (old->key && cfound[k].used < old->used)) old = &cfound[k]; }
  for (int k = 0; k < ES_MAX; k++) { free(old->at[k].b); free(old->at[k].ch); }
  memset(old, 0, sizeof *old);
  old->key = key; old->used = drawn_no;
  return old;
}
static int cm_has(const CmAt *a, int id) { return a->st == FS_GOT && (mg_chapters(es_msrc(id)) ? a->nch : a->n) > 0; }
static int cm_count(const CmAt *a, int id) { return mg_chapters(es_msrc(id)) ? a->nch : a->n; }
static void cm_find(CmFound *f, int id, const char *title, const char *alt, const Prog *g, int names) { // (g: the book it's read in there, or NULL)
  CmAt *a = &f->at[id];
  const int src = es_msrc(id);
  if (src < 0 || cm_threads < 2) { a->st = FS_FAILED; snprintf(a->err, sizeof a->err, "%s", src < 0 ? "Not there any more" : NO_MEMORY); return; }
  if (!lock_now(&cgmx)) return; // (next frame)
  if (ncsjobs < COUNT(csjobs)) {
    SJob *j = &csjobs[ncsjobs++];
    memset(j, 0, sizeof *j);
    j->kind = SJ_FIND; j->src = src; j->id = id; j->gen = cs_gen; j->word = f->key; j->alts = alt[0] != 0; j->names = names;
    snprintf(j->title, sizeof j->title, "%s", title); snprintf(j->alt, sizeof j->alt, "%s", alt); lv_utf8_whole(j->alt);
    if (g) { snprintf(j->book, sizeof j->book, "%s", g->id); snprintf(j->token, sizeof j->token, "%s", g->token); }
    a->st = FS_ASKED; a->alt = j->alts; a->since = now_at();
    for (int k = 0; k < 2; k++) if (cs_kind[k] == SJ_ROW) cs_off[k] = 1; // (a row on its way gives way: asked for again when the page is back)
    pthread_cond_signal(&cscv);
  }
  pthread_mutex_unlock(&cgmx);
}
static void cm_find_stop(void) {
  pthread_mutex_lock(&cgmx);
  cs_gen = cs_gen < 1000000000 ? cs_gen + 1 : 1;
  int n = 0;
  for (int k = 0; k < ncsjobs; k++) if (csjobs[k].kind != SJ_FIND) { if (n != k) csjobs[n] = csjobs[k]; n++; }
  ncsjobs = n;
  for (int k = 0; k < 2; k++) if (cs_kind[k] == SJ_FIND) cs_off[k] = 1;
  pthread_mutex_unlock(&cgmx);
  for (int f = 0; f < COUNT(cfound); f++) for (int k = 0; k < ES_MAX; k++) if (cfound[f].at[k].st == FS_ASKED) cfound[f].at[k].st = FS_NOT;
}
static void cm_answers(void) { // (what they said, each to its comic)
  for (CGot *g; (g = cg_take(1)); cg_drop(g), cm_ver++) {
    CmAt *a = NULL;
    for (int k = 0; k < COUNT(cfound); k++) if (cfound[k].key && cfound[k].key == g->word) a = &cfound[k].at[g->id];
    if (!a || a->st != FS_ASKED || (!g->ok && g->gen != cs_gen)) continue;
    free(a->b); free(a->ch);
    a->st = g->ok ? FS_GOT : g->err[0] ? FS_FAILED : FS_NOT; // (nothing said: it was given up, not looked for in vain)
    a->b = g->b; a->n = g->n; a->ch = g->ch; a->nch = g->nch; a->alt = g->alts;
    snprintf(a->err, sizeof a->err, "%s", g->err);
    g->b = NULL; g->ch = NULL;
  }
}

// ---------- the page, a frame of it: before it's drawn ----------
static void cm_begin(void) { cm_start(); ep_stale = 1; }
static void cm_tick(int still) {
  if (cm_threads) cm_start(); // (whether they could be begun)
  if (cm_sec_was != ep_sec) { cm_sec_was = ep_sec; cm_sec_at = now_at(); }
  cm_answers();
  cm_net_open();
  if (!still || cm_net_wait()) return;
  CGot *g = ep_stale && cat_.n ? NULL : cg_take(0); // (one a frame, and the page put together in the next)
  if (g) { if (g->ok) cm_step(g->kept ? CN_KEPT : CN_ROWS); cm_put(g); cg_drop(g); cm_put_at = frame_no; }
  cm_names();
}
static void cm_afresh(void) { // (thousands looked through: let go of, and begun again)
  lv_pool_free(&cpool);
  for (int k = 0; k < SEC_END; k++) free(cfeed[k].l);
  memset(cfeed, 0, sizeof cfeed); memset(chome, 0, sizeof chome);
  cat_.l = NULL; cat_.n = 0; memset(&cat_.tags, 0, sizeof cat_.tags); cat_ver++; // (what's been kept by where their texts lay)
  for (int k = 0; k < LV_SECTIONS; k++) cat_.sec[k] = -1;
  nep_rows = nep_grid = nep_feat = 0; ep_was_hero = -1; ep_stale = 1;
}
static void cm_open_page(void) {
  cp = &cat_pages[1];
  es_look();
  cm_net_read(); cm_net_more();
  plain_way = cm_least() > 1;
  if (cm_least() > 3) { // (whichever source is the main one, else the first there is)
    const int src = nes ? es_msrc(es_ord[0]) : -1;
    manga_open(src >= 0 ? src : MS_MANGADEX);
    say("Comics closed the app each time: this is the source's own list. Settings, Closed by itself, has all of it again"); message_until = frame_no + 420;
    return;
  }
  if (cpool.n > 3000) cm_afresh();
  lv_net_warm();
  screen = S_COMICS;
}
static void cm_retry(void) { // (what couldn't be had: asked for again at once)
  for (int k = 0; k < 3; k++) if (chome[k].st == 3) chome[k].st = chome[k].fails = 0;
  for (int k = 0; k < SEC_END; k++) if (cfeed[k].st == 3) cfeed[k].st = cfeed[k].fails = 0;
  ep_stale = 1;
}
// (nothing's here yet, or nothing at all: in the banner's place where there are rows, else where the section's comics would be)
static void cm_empty(float at) {
  static unsigned seen, from; static int of;
  const int rows = ep_has_rows(), home = ep_sec == SEC_HOME;
  int waits = 0, failed = 0;
  if (rows ? nep_feat || at > 340 : nep_grid || cm_state(ep_sec) == 1) return;
  if (home) { waits = chome[0].st < 2; failed = chome[0].st == 3; }
  else if (rows) for (int c = 0, code; (code = cm_row(c)) >= 0; c++) { const int s = cm_state(code); waits |= s == 1; failed |= s == 2; }
  else failed = cm_state(ep_sec) == 2;
  if (drawn_no - seen > 2 || of != ep_sec * 4 + waits * 2 + failed) { from = now_at(); of = ep_sec * 4 + waits * 2 + failed; }
  seen = drawn_no;
  const float e = cv_out3(run(from, 20)), y = rows ? 150 - at : ep_rows_y() + 10 - at;
  const int off = !online_now();
  char l[160];
  GROUP(0, 20 * (1 - e), 1, 0, 0, e * (rows ? 1 - cv_01(at / 300) : 1));
  if (waits) {
    spinner(46, y - 6, 15);
    if (off) snprintf(l, sizeof l, "Waiting for Wi-Fi\u2026"); else if (ep_sec == SEC_FOUND) snprintf(l, sizeof l, "Looking for \u201c%.90s\u201d\u2026", ep_words); else snprintf(l, sizeof l, "%s", home ? "Getting the comics\u2026" : "Asking the sources\u2026");
    lv_utf8_whole(l);
    text_fit(76, y, DIM, 17, l, 700);
    return;
  }
  if (failed) {
    bold(28, y, TEXT, 26, home || !rows ? "The comics couldn't be had" : "The sources didn't answer", 700);
    text_fit(28, y + 30, DIM, 16, off ? "Offline: turn on Wi-Fi in the Vita's settings." : cm_err[0] ? cm_err : "No answer.", 700);
    if (again_button(28 + again_w() / 2.0f, y + 52, 0) || (!page_behind && ep_zone != EZ_TABS && !nep_rows && (in.pressed & SCE_CTRL_CROSS))) { cm_retry(); in.pressed = 0; in.tap = 0; sfx(SFX_SELECT); }
    return;
  }
  const char *what = ep_sec == SEC_FAVS ? "No favourite comics yet: hold one, or press the heart on it" : ep_sec == SEC_SRCS ? "None of the sources is on: \u24c8" : ep_sec == SEC_FOUND || ep_sec == SEC_FGRID ? "No comic by that name" : home ? "" : "Nothing here";
  if (rows) { bold(28, y, TEXT, 24, what, 760); return; }
  icon_sc(ep_sec == SEC_FAVS ? "big_heart" : "big_search", W / 2, y + 34, 0.7f, FAINT);
  text_center(W / 2, y + 88, DIM, 16, what);
}

// ---------- a comic's page: what it is at the left; at the right its story and its chapters, or the books a gallery site
//            has of it. The sources that have it stand over them: one's shown, L R go through them ----------
#define CB_X 344
#define CB_W 592
#define CB_TOP 66
enum { CB_READ, CB_FAV, CB_OFF, CB_WHERE, CB_MORE };
enum { CF_LIST, CF_LEFT, CF_STORY }; // (where the buttons are)
enum { CW_OFF = 1, CW_WHERE };       // (its windows)
static struct {
  int k, src, gal;                    // (its place in the catalogue, or -1; the source that's shown, its place in es_tab, or -1; that one has galleries: books, no chapters)
  int picked, moved, all, play, off;  // (a source's been chosen, or read; the list's been gone through; every source is asked; to be read, or to be kept offline, as soon as it's found)
  int foc, btn, free, opened, lines, win, wsel; // (free: a finger moves the list; opened: the whole story, of so many lines)
  int ask, gone;                      // (1: its details are to be asked for, 2: they have been; gone: it's not to be shown)
  int busy, others;                   // (the source being asked, or -1; how many are off and haven't been)
  int was, next, from, end, page, total, known; unsigned news; // (the chapter, or book, it was left in, or -1; the one to be read next, and its page; it was read to its end; page, total: how far; what was known when that was worked out)
  int eps, score; char land[3];
  int want;                           // (the source whose tile it was opened from, or -1: asked first, by the book it is there)
  unsigned key, at;
  float y, v; Glide g;
  char slug[240], title[200], poster[400], genres[200], facts[80], tags[1200], *alt, *story;
} cb;
static Prog cb_there; // (which book it is on that one: its number there and its key)
static short cb_ends[48]; // (its story's lines: where each ends)
static CmAt *cb_at(int id) { return &cm_found(cb.key)->at[id]; }
static int cb_n(void) { return cb.src < 0 ? 0 : cb.gal ? cb_at(cb.src)->n : mg.nch; }
static float cb_rh(void) { return cb.gal ? 98 : 54; }
static const Prog *cb_prog(int id) { const int w = cm_reading(cb.slug); return w >= 0 && (id < 0 || !strcmp(prog[w].src, es_tab[id].name)) ? &prog[w] : NULL; } // (what's kept of its reading; id: only if that was there)
static vita2d_texture *cb_small(void) { CatPage *was = cp; cp = &cat_pages[1]; vita2d_texture *t = ep_small(cb.poster); cp = was; return t; }
static Prog *cb_noted(Prog *g) { prog_field(g->slug, sizeof g->slug, cb.slug); prog_field(g->title, sizeof g->title, cb.title); prog_field(g->cover, sizeof g->cover, cb.poster); return g; }
static int cb_over(void) { return cb.busy < 0 && (!cb.ask || now_at() - cb.at > 240); } // (nothing more is on its way)
static void cb_details(int k) { // (what the catalogue says of it)
  const LvCatShow *s = &cat_.l[k];
  cb.k = k;
  snprintf(cb.title, sizeof cb.title, "%s", s->title); lv_utf8_whole(cb.title);
  snprintf(cb.poster, sizeof cb.poster, "%s", s->poster);
  snprintf(cb.genres, sizeof cb.genres, "%s", s->genres); lv_utf8_whole(cb.genres);
  ep_facts(s, cb.facts, sizeof cb.facts);
  size_t n = 0;
  cb.tags[0] = 0;
  for (int i = 0; i < s->ntags && n + 80 < sizeof cb.tags; i++) n += (size_t)snprintf(cb.tags + n, sizeof cb.tags - n, "%s%.70s", n ? "|" : "", cat_.tags.name[s->tag[i]]);
  free(cb.alt); free(cb.story);
  cb.alt = strdup(s->alt ? s->alt : ""); cb.story = strdup(s->story ? s->story : ""); cb.lines = -1;
  cb.eps = s->episodes; cb.score = s->score; snprintf(cb.land, sizeof cb.land, "%s", s->land);
}
static void cb_from(int k, const Prog *g) { // (a comic of the catalogue's; k < 0: one being read, which it hasn't got here)
  free(cb.alt); free(cb.story);
  memset(&cb, 0, sizeof cb);
  cb.k = cb.src = cb.busy = cb.was = cb.want = -1; cb.lines = -1; cb.at = now_at();
  if (g) { snprintf(cb.slug, sizeof cb.slug, "%s", g->slug); snprintf(cb.title, sizeof cb.title, "%s", g->title); snprintf(cb.poster, sizeof cb.poster, "%s", g->cover); }
  if (k >= 0) { snprintf(cb.slug, sizeof cb.slug, "%s", cat_.l[k].slug); cb_details(k); }
  cb.ask = k < 0 || cat_.l[k].going == LV_NAME_ONLY;
  cb.key = slug_key(cb.slug);
  cb_on = 1; cb_key = cb.key; bkc = (typeof(bkc)){86, 22, 148, 210};
  CmFound *f = cm_found(cb.key);
  for (int i = 0; i < ES_MAX; i++) if (f->at[i].st == FS_FAILED) f->at[i].st = FS_NOT; // (one that didn't answer the last time is asked again)
}
static void cb_cover(char *u, size_t cap) { const LvCatShow s = {.poster = cb.poster}; ep_poster(&s, EP_POSTER, u, cap); } // (its address, no larger than it's shown)
// What's read, as the reader and the saving know it: the series that source has, or the c-th of its books
static void cb_book(int c) {
  const CmAt *a = cb_at(cb.src);
  LvBook *b = &mg.books[0];
  const LvBook *q = c < a->n ? &a->b[c] : NULL;
  if (!q) return;
  *b = *q;
  if (!cb.gal) snprintf(b->title, sizeof b->title, "%s", cb.title);
  if (!b->tags[0]) snprintf(b->tags, sizeof b->tags, "%s", cb.tags);
  cb_cover(b->cover, sizeof b->cover);
}
static int cb_order(int *o) { // (the sources in the order they're asked in: the one it was opened from, or it's been read on, the main one, the backups that are on, then the others)
  const Prog *g = cb_prog(-1);
  const int mine = cb.want >= 0 ? cb.want : g ? es_id(g->src) : -1;
  int n = 0;
  for (int pass = 0; pass < 3; pass++) for (int k = 0; k < nes; k++) if (pass ? es_ord[k] != mine && (es_tab[es_ord[k]].on != 0) == (pass == 1) : es_ord[k] == mine) o[n++] = es_ord[k];
  return n;
}
static int cb_whole(int id) { // (it has all of it, as far as is known: a gallery site, of a long one, seldom)
  const CmAt *a = cb_at(id);
  const int n = cm_count(a, id);
  return !cm_has(a, id) ? 0 : mg_chapters(es_msrc(id)) ? cb.eps < 5 || n >= cb.eps * 0.8f : cb.eps > 0 && cb.eps <= (n > 3 ? n : 3);
}
static int cb_best(void) { // (the one to be shown: where it's been read; the first that has all of it; the one that has the most)
  int o[ES_MAX], best = -1, many = 0;
  for (int k = 0, n = cb_order(o); k < n; k++) {
    if (!cm_has(cb_at(o[k]), o[k])) continue;
    if (cb_whole(o[k]) || (!k && (o[k] == cb.want || cb_prog(o[k])))) return o[k];
    const int c = cm_count(cb_at(o[k]), o[k]) + (mg_chapters(es_msrc(o[k])) ? 100000 : 0);
    if (c > many) { many = c; best = o[k]; }
  }
  return best;
}
static void cb_look(void) { // (where it was left, and so what's read next: worked out when something's changed)
  const unsigned news = (((unsigned)cm_ver * 31 + prog_ver) * 1009 + (unsigned)(cb.src + 1)) * 4099 + mg_ch_at * 7 + (unsigned)mg.nch;
  if (cb.known && cb.news == news) return;
  cb.known = 1; cb.news = news;
  cb.was = -1; cb.next = cb.from = cb.end = cb.page = cb.total = 0;
  const Prog *g = cb_prog(-1);
  const int n = cb_n();
  if (g && n) {
    const int same = !strcmp(g->src, es_tab[cb.src].name);
    if (cb.gal) { const LvBook *b = cb_at(cb.src)->b; for (int k = 0; same && k < n && cb.was < 0; k++) if (!strcmp(b[k].id, g->id)) cb.was = k; }
    else {
      for (int k = 0; same && k < n && cb.was < 0; k++) if (!strcmp(mg.ch[k].id, g->chid)) cb.was = k;
      const float no = cb.was < 0 ? lv_chapter_no(g->chlabel) : -1; // (read on another one: the chapter by its number, from its beginning)
      if (no >= 0) for (int k = 0; k < n && cb.was < 0; k++) if (lv_chapter_no(mg.ch[k].label) == no) cb.was = k;
    }
    if (cb.was >= 0) {
      if (same) { cb.page = g->page; cb.total = g->total; }
      cb.end = g->total > 0 && g->page + 1 >= g->total;
      cb.next = cb.was; cb.from = cb.end ? 0 : cb.page;
      if (cb.end && !cb.gal && cb.was + 1 < n) cb.next++;
    }
  }
  if (!cb.moved) mg.ch_sel = cb.next;
}
static float cb_story_h(void) { // (how much room its story has)
  if (!cb.story || !cb.story[0]) return follow_from(key_of(75, 100, 1), 6, 6, 0.28f);
  if (cb.lines < 0) cb.lines = in_lines(0, cb.story, 14, CB_W - 12, COUNT(cb_ends), cb_ends);
  const float h = cb.lines < 5 ? cb.lines * 20 + 16 : (cb.opened ? cb.lines : 3) * 20 + 40;
  return follow_from(key_of(75, 100, 1), now_at() - cb.at < 30 ? h : 6, h, 0.28f);
}
static void cb_show(int id) { // (that source's chapters, or books: the chosen one stays the same, by its number)
  const CmAt *a = cb_at(id);
  const int src = es_msrc(id), gal = src >= 0 && !mg_chapters(src);
  if (src < 0 || !cm_has(a, id)) return;
  const float no = cb.src >= 0 && !cb.gal && mg.ch_sel >= 0 && mg.ch_sel < mg.nch ? lv_chapter_no(mg.ch[mg.ch_sel].label) : -1;
  LvChapter *l = gal ? NULL : malloc((size_t)a->nch * sizeof *l);
  if (!gal && !l) { sfx_nope(); say(NO_MEMORY); return; }
  if (l) memcpy(l, a->ch, (size_t)a->nch * sizeof *l);
  mg_ahead_stop(); pg_want(NULL, 0, 0);
  free(mg.ch); mg.ch = l; mg.nch = l ? a->nch : 0;
  mg.src = src; mg.ch_sel = 0; mg_stub = 0; mg.err[0] = 0;
  cb.src = id; cb.gal = gal; cb.known = 0;
  cb_book(0);
  mg_ch_at = now_at();
  cb_look();
  if (cb.moved) { mg.ch_sel = cb.next; for (int k = 0; no >= 0 && k < mg.nch; k++) if (lv_chapter_no(mg.ch[k].label) == no) { mg.ch_sel = k; break; } }
  const float sh = cb_story_h(), top = sh + mg.ch_sel * cb_rh();
  cb.y = mg.ch_sel > 1 ? fmaxf(0, fminf(top - 130, sh + cb_n() * cb_rh() + 20 - (H - CB_TOP))) : 0;
  cb.v = 0; cb.g.on = 0; cb.free = 0;
  if (cb.foc == CF_STORY) cb.foc = CF_LIST;
}
static int cb_names(int src) { // (how many of its names are tried on that one: all of them where it's likely to be)
  const int strip = LV_MSRC[src].kind == MK_HWEBTOON, korea = !strcmp(cb.land, "KR") || !strcmp(cb.land, "CN") || !strcmp(cb.land, "TW");
  return src == MS_MANGADEX || !cb.land[0] || strip == korea ? 4 : 1;
}
static void cb_ask_at(int id) { const int src = es_msrc(id); cm_find(cm_found(cb.key), id, cb.title, cb.alt ? cb.alt : "", id == cb.want && !cb_prog(id) ? &cb_there : cb_prog(id), src < 0 ? 1 : cb_names(src)); }
// Who's asked next: one after another, the next as soon as the one before has said it hasn't got it (or hasn't got all of
// it), or nothing for a second; to look everywhere: all of them, two at a time
static void cb_step(void) {
  int o[ES_MAX], out = 0, whole = 0;
  const int n = cb_order(o);
  cb.busy = -1; cb.others = 0;
  for (int k = 0; k < n; k++) { whole |= cb_whole(o[k]); cb.others += !es_tab[o[k]].on && cb_at(o[k])->st == FS_NOT; }
  if (whole && !cb.all) return;
  for (int k = 0; k < n; k++) {
    const int id = o[k];
    CmAt *a = cb_at(id);
    if (a->st == FS_GOT && !cm_has(a, id) && !a->alt && cb.alt && cb.alt[0]) a->st = FS_NOT; // (its other names weren't known then)
    if (a->st == FS_NOT) { if (!es_tab[id].on && !cb.all && id != cb.want && !cb_prog(id)) continue; cb_ask_at(id); }
    if (a->st == FS_ASKED) { if (cb.busy < 0) cb.busy = id; if (!cb.all && (++out > 1 || now_at() - a->since < 60)) return; }
  }
}
static void cb_read(int c, int page) { // (a chapter, or one of the books, from that page on)
  const CmAt *a = cb.src >= 0 ? cb_at(cb.src) : NULL;
  if (!a || c < 0 || c >= cb_n()) { sfx_bump(); return; }
  cb.picked = 1; cb.play = cb.off = 0;
  mg.ch_sel = c;
  cb_hop_anew();
  if (a->n) cb_book(cb.gal ? c : 0); // (gone on with before it was looked for: it's there already)
  mg_resume_page = page > 0 ? page : -1;
  mg_read(cb.gal ? 0 : c);
}
// ----- it can't be read on that source (its list of pages, or the page it opens at): the same chapter on the next one that
//       has it, in the order they're asked in, without leaving the reader -----
static struct { uint64_t tried; float no, part; int on, wait; unsigned since; char say[160]; } cbh; // (tried: a bit each. part: how far in it was. wait: whose answer is waited for)
static void cb_hop_anew(void) { memset(&cbh, 0, sizeof cbh); cbh.wait = -1; }
static int cb_hop_lost(void) {
  if (!mg.npages) return mg.err[0] != 0;
  if (mg_resume_page >= 0) return 0;
  const int bad = mg_bad_of(mg.page);
  if (bad < 0 || mg_bad[bad].tries < 2 || mg_shown) return 0; // (some of it has been shown: only that page is missing)
  return !mg_rd_full(mg.page);
}
static const char *cb_hop(void) { // (what's to be said while it looks; NULL: nothing's wrong, or there's no other)
  if (mg.npages && mg_shown) { if (cbh.tried) cb_hop_anew(); return NULL; } // (it's read)
  if (mg.npages && cbh.part > 0 && mg_resume_page < 0) { mg_resume_page = (int)(cbh.part * mg.npages); cbh.part = 0; } // (about where it was: another site cuts it up its own way)
  if (cb.src < 0 || msave_from_book || mg_offline_pending || (!cbh.on && !cb_hop_lost())) return NULL;
  if (!cbh.on) {
    if (!online_now()) return NULL;
    if (!cbh.tried) {
      cbh.no = !cb.gal && mg.ch && mg.chapter < mg.nch ? lv_chapter_no(mg.ch[mg.chapter].label) : -1;
      cbh.part = mg.npages > 1 ? (float)mg.page / mg.npages : cb.total > 1 && cb.page > 0 ? (float)cb.page / cb.total : 0;
    }
    cbh.on = 1; cbh.wait = -1;
    cbh.tried |= 1ull << cb.src;
  }
  int o[ES_MAX];
  const int n = cb_order(o);
  for (int k = 0; k < n; k++) {
    const int id = o[k];
    CmAt *a = cb_at(id);
    if (cbh.tried >> id & 1 || (!es_tab[id].on && !cm_has(a, id))) continue;
    if (cbh.wait != id) { cbh.wait = id; cbh.since = now_at(); }
    if (a->st == FS_NOT) cb_ask_at(id);
    if ((a->st == FS_NOT || a->st == FS_ASKED) && now_at() - cbh.since < 480) {
      snprintf(cbh.say, sizeof cbh.say, "%s couldn't open it. Looking on %s", es_tab[cb.src].name, es_tab[id].name);
      return cbh.say;
    }
    cbh.tried |= 1ull << id;
    if (!cm_has(a, id)) continue;
    int c = -1;
    if (mg_chapters(es_msrc(id))) {
      for (int i = 0; i < a->nch && c < 0; i++) if (cbh.no >= 0 && lv_chapter_no(a->ch[i].label) == cbh.no) c = i;
      if (c < 0 && (a->nch == 1 || (cbh.no < 0 && cb.eps < 2))) c = 0; // (one that's only one chapter long)
    } else if (cbh.no <= 1 && (cbh.no < 0 || cb.eps < 2)) c = 0;
    if (c < 0) continue;
    const int was = cb.src;
    cb_show(id);
    if (cb.src != id) continue; // (no memory for its chapters)
    cbh.on = 0; cbh.wait = -1;
    const typeof(cbh) kept = cbh;
    cb_read(c, 0);
    cbh = kept;
    snprintf(cbh.say, sizeof cbh.say, "%s couldn't open it: on %s now", es_tab[was].name, es_tab[id].name);
    say(cbh.say);
    return NULL;
  }
  cbh.on = 0; cbh.wait = -1; // (none of the others has it: what went wrong is said, and Try again starts over)
  if (!mg.err[0] && !mg.npages) snprintf(mg.err, sizeof mg.err, "The pages couldn't be read");
  return NULL;
}
static void cb_keep(int c, int all) { // (chapter c, or all of them, into the vault)
  if (msave_on) { sfx_nope(); say("Something's being saved already"); return; }
  if (!loaded_vault) { sfx_nope(); say("Open a vault first: the pages go into it"); return; }
  const CmAt *a = cb_at(cb.src);
  char own[200] = "";
  if (!cb.gal && a->n) { // (some of it there already under that site's own name for it: the rest goes with them)
    char pre[200];
    snprintf(pre, sizeof pre, "%.150s", a->b->title); coll_clean(pre);
    const size_t n = strlen(pre);
    for (int i = 0; n && !own[0] && i < vault.n; i++) { const char *q = vault.items[i].collection; if (q && !strncmp(q, pre, n) && !strncmp(q + n, " \u2013 ", 5)) snprintf(own, sizeof own, "%s", a->b->title); }
  }
  if (all) {
    cb_book(0);
    if (own[0]) snprintf(mg.books[0].title, sizeof mg.books[0].title, "%s", own);
    msave_series_start();
    cb_book(0);
    return;
  }
  mg_offline_pending = 1;
  sfx(SFX_OPEN);
  cb.picked = 1; cb.play = cb.off = 0; mg.ch_sel = c;
  cb_book(cb.gal ? c : 0);
  if (own[0]) snprintf(mg.books[0].title, sizeof mg.books[0].title, "%s", own);
  mg_read(cb.gal ? 0 : c);
}
static void cb_offline(void) { // (a book: at once. A series: which of it)
  if (cb.src < 0 || !cb_n()) { if (cb_over()) sfx_bump(); else { cb.off = 1; sfx(SFX_SELECT); } return; }
  cb.off = 0;
  if (cb.gal || mg.nch < 2) cb_keep(mg.ch_sel < 0 ? 0 : mg.ch_sel, 0);
  else { cb.win = CW_OFF; cb.wsel = 0; in.pressed = 0; in.tap = 0; sfx(SFX_MORE); }
}
// A frame of it, on its page or while it's read: what's come, who's asked next, which source is shown
static void cb_tick(void) {
  cp = &cat_pages[1];
  const int reading = screen == S_READER;
  cm_answers();
  if (cb.ask) { // (only its name was known here)
    CGot *g = cg_take(0);
    if (g) { cm_put(g); cg_drop(g); }
    const int k = lv_pool_find(&cpool, cb.slug);
    if (k >= 0 && cpool.l[k].going == LV_NAME_NEVER) { cb.ask = 0; cb.gone = 1; }
    else if (k >= 0 && cpool.l[k].going != LV_NAME_ONLY) { cb_details(k); cb.ask = 0; }
    else if (cb.ask == 1) { if (strncmp(cb.slug, "al/", 3)) cb.ask = 0; else if (cm_ask_ids(cb.slug + 3)) cb.ask = 2; }
    else if (!cm_ids_out) { cb.ask = 0; cb.gone = cm_ids_ok; }
  }
  if (cb.gone) { if (reading) { mg_rd_close(); return; } cb.gone = 0; say("This comic isn't shown"); book_leave(S_COMICS, 0); return; }
  if (reading && (!mg_stub || !mg.npages)) return; // (while it's read nothing's looked for, but the other chapters of one that was gone on with)
  if (mg_stub && cb.src >= 0) {
    const CmAt *a = cb_at(cb.src);
    if (a->st == FS_NOT) cb_ask_at(cb.src);
    else if (cm_has(a, cb.src)) { LvChapter *l = malloc((size_t)a->nch * sizeof *l); if (l) { memcpy(l, a->ch, (size_t)a->nch * sizeof *l); mg_chs_come(l, a->nch); } else mg_stub = 0; cb.known = 0; }
    else if (a->st != FS_ASKED) { mg_stub = 0; cb.picked = 0; } // (it can't say what else there is of it: another may)
    if (reading) return;
  }
  cb_step();
  if (!cb.picked) { const int best = cb_best(); if (best >= 0 && best != cb.src) cb_show(best); }
  cb_look();
  if ((!cb.play && !cb.off) || cb.win || es_on || now_at() - cb.at < 2) return;
  if (cb.src >= 0 && cb_n()) { if (cb.off) cb_offline(); else { sfx(SFX_SELECT); cb_read(cb.next, cb.from); } }
  else if (cb_over()) {
    cb.play = cb.off = 0;
    sfx_nope();
    if (!online_now()) say("Offline: turn on Wi-Fi in the Vita's settings");
    else if (cb.others) { say("Not on your sources: the others can be searched"); cb.foc = CF_LEFT; cb.btn = CB_MORE; }
    else say("This comic isn't on any of the sources");
  }
}
static int cb_shown(int b) { return b != CB_MORE || (cb.others && !cb.all && cb_over() && (cb.src < 0 || !cb_whole(cb.src))); }
static void cb_act(int b) {
  switch (b) {
    case CB_READ: if (cb.src >= 0 && cb_n()) { sfx(SFX_SELECT); cb_read(cb.next, cb.from); } else if (!cb_over()) { cb.play = 1; sfx(SFX_SELECT); } else { cb.win = CW_WHERE; cb.wsel = 0; sfx(SFX_MORE); } break;
    case CB_FAV: efav_toggle(cb.slug, cb.title, cb.poster); break;
    case CB_OFF: cb_offline(); break;
    case CB_WHERE: cb.win = CW_WHERE; cb.wsel = 0; sfx(SFX_MORE); break;
    case CB_MORE: cb.all = 1; cb.foc = CF_LIST; sfx(SFX_SELECT); break;
  }
}
static int cb_haves(int *o) { int n = 0; for (int k = 0; k < nes; k++) if (cm_has(cb_at(es_ord[k]), es_ord[k])) o[n++] = es_ord[k]; return n; } // (those that have it, in their order)
static void cb_pick(int id) { if (id == cb.src) { sfx_bump(); return; } cb.picked = 1; cb_show(id); sfx(SFX_TAB); }

// ----- its drawing -----
static void cb_chapter(int k, float y, int ok) {
  const int on = cb.foc == CF_LIST && mg.ch_sel == k, read = cb.was >= 0 && (k < cb.was || (k == cb.was && cb.end)), here = k == cb.was && !cb.end;
  const float x = CB_X, h = cb_rh(), lit = on_off(key_of(70, k & 4095, 1), on && !touch_mode), at = k - (int)(cb.y / h);
  const float in_ = cv_out3(run(mg_ch_at + (unsigned)(at < 0 ? 0 : at > 9 ? 9 : at) * 2, 18));
  GROUP(0, 20 * (1 - in_), sink(key_of(70, k & 4095, 2), touch_on(x, y, CB_W, h)), x + CB_W / 2, y + h / 2, in_);
  if (lit > 0.01f) rrect_round(x - 12, y + 2, CB_W + 16, h - 4, 14, with_alpha(SURF2, (int)(150 * lit)));
  if (k) rrect_round(x, y, CB_W - 8, 1, 0.5f, RGBA(255, 255, 255, (int)(16 * (1 - lit))));
  char l[64];
  float rx = x + CB_W - 14;
  if (here && cb.total > 0) {
    snprintf(l, sizeof l, "Page %d of %d", cb.page + 1, cb.total);
    const int w = text_w(14, l); rx -= w; text(rx, y + 26, ACC, 14, l);
    ep_bar_to(key_of(75, 110, 1), rx, y + 35, w, (cb.page + 1) / (float)cb.total);
  } else {
    if (read) { rx -= 14; icon_sc("check", rx + 7, y + h / 2, 0.55f, with_alpha(ACC, 170)); rx -= 6; }
    if (mg.ch[k].pages > 0) { snprintf(l, sizeof l, "%d page%s", mg.ch[k].pages, mg.ch[k].pages == 1 ? "" : "s"); const int w = text_w(13, l); rx -= w; text(rx, y + h / 2 + 5, FAINT, 13, l); }
  }
  text_fit(x + 2, y + h / 2 + 6, read && !on ? DIM : TEXT, 17, mg.ch[k].label, (int)(rx - x) - 22);
  if (on) ep_ring = (typeof(ep_ring)){x - 12, y + 2, CB_W + 16, h - 4, 14, 1};
  if (ok && in.tap && in.tap_y > CB_TOP - 8 && hit((int)x - 12, (int)y, CB_W + 16, (int)h)) { in.tap = 0; cb.foc = CF_LIST; cb.moved = 1; mg.ch_sel = k; sfx(SFX_SELECT); cb_read(k, here ? cb.page : 0); }
}
static void cb_volume(int k, float y, int ok) { // (one of a gallery site's books)
  const LvBook *b = &cb_at(cb.src)->b[k];
  const int on = cb.foc == CF_LIST && mg.ch_sel == k, here = k == cb.was;
  const float x = CB_X, h = cb_rh(), lit = on_off(key_of(70, k & 4095, 1), on && !touch_mode), tx = x + 78;
  const float in_ = cv_out3(run(mg_ch_at + (unsigned)(k < 6 ? k : 6) * 2, 18));
  GROUP(0, 20 * (1 - in_), sink(key_of(70, k & 4095, 2), touch_on(x, y, CB_W, h)), x + CB_W / 2, y + h / 2, in_);
  if (lit > 0.01f) rrect_round(x - 12, y + 2, CB_W + 16, h - 4, 14, with_alpha(SURF2, (int)(150 * lit)));
  EPic *e = epic(b->cover, EP_POSTER, 0, on ? 2 : 1);
  vita2d_texture *t = epic_tex(e);
  round_exp = 2;
  epic_under(e, x, y + 8, 56, 82, 7);
  if (t) draw_cover_round(t, x, y + 8, 56, 82, 7, RGBA(255, 255, 255, (int)(255 * epic_in(e))));
  round_exp = 3.5f;
  short en[2]; const int n = in_lines(0, b->title, 16, CB_W - 100, 2, en);
  char l[220];
  for (int i = 0, a = 0; i < n; a = en[i++] + 1) { if (i == 1) snprintf(l, sizeof l, "%s", b->title + a); else snprintf(l, sizeof l, "%.*s", en[i] - a, b->title + a); text_fit(tx, y + 30 + i * 20, TEXT, 16, l, CB_W - 100); }
  const float fy = y + 36 + (n < 1 ? 1 : n) * 20;
  if (here && cb.total > 0) { snprintf(l, sizeof l, cb.end ? "Read" : "Page %d of %d", cb.page + 1, cb.total); text(tx, fy, ACC, 14, l); ep_bar_to(key_of(75, 110, 1), x + 5, y + 82, 46, (cb.page + 1) / (float)cb.total); }
  else if (b->pages > 0) { snprintf(l, sizeof l, "%d page%s", b->pages, b->pages == 1 ? "" : "s"); text(tx, fy, DIM, 14, l); }
  if (on) ep_ring = (typeof(ep_ring)){x - 12, y + 2, CB_W + 16, h - 4, 14, 1};
  if (ok && in.tap && in.tap_y > CB_TOP - 8 && hit((int)x - 12, (int)y, CB_W + 16, (int)h)) { in.tap = 0; cb.foc = CF_LIST; cb.moved = 1; mg.ch_sel = k; sfx(SFX_SELECT); cb_read(k, here && !cb.end ? cb.page : 0); }
}
static void cb_tale(float y, float h, int ok) { // (its story: three lines, or all of it)
  if (cb.lines < 1) return;
  const float e = cv_out3(run(cb.at + 8, 20));
  const int more = cb.lines > 4;
  GROUP(0, 16 * (1 - e), 1, 0, 0, e);
  for (int i = 0, at = 0; i < cb.lines; at = cb_ends[i++] + 1) {
    const float ly = y + 16 + i * 20, a = cv_01((h - 6 - (more ? 34 : 0) - i * 20) / 20.0f); // (a line that's only partly in: not yet)
    if (a <= 0) break;
    char l[256]; snprintf(l, sizeof l, "%.*s", cb_ends[i] - at, cb.story + at);
    text(CB_X, ly, with_alpha(DIM, (int)(255 * a)), 14, l);
  }
  if (!more) return;
  const float fy = y + h - 20, u = on_off(key_of(75, 101, 1), cb.opened);
  text(CB_X, fy, ACC, 14, cb.opened ? "Less" : "More");
  icon_turned(icon_find("chev_r"), CB_X + text_w(14, "More") + 12, fy - 5, 1.5707963f * (1 - 2 * u), ACC);
  if (cb.foc == CF_STORY) ep_ring = (typeof(ep_ring)){CB_X - 12, y - 4, CB_W + 16, h - 6, 14, 1};
  if (ok && in.tap && in.tap_y > CB_TOP - 8 && hit(CB_X - 12, (int)y - 4, CB_W + 16, (int)h - 4)) { in.tap = 0; cb.opened = !cb.opened; sfx(cb.opened ? SFX_MORE : SFX_CLOSE); }
}
static int cb_chips(void) { // (the sources that have it, over its chapters; which one's been touched, or -1)
  int o[ES_MAX], hitat = -1;
  const int n = cb_haves(o);
  int at = 0;
  for (int k = 0; k < n; k++) if (o[k] == cb.src) at = k;
  const int most = 5, from = n <= most || at < 3 ? 0 : at > n - 3 ? n - most : at - 2;
  float x = W - 24;
  const int looks = cb.busy >= 0;
  const float bz = on_off(key_of(75, 200, 1), looks);
  if (bz > 0.01f) { // (one's still being asked)
    char l[80]; const char *who = looks ? es_name(cb.busy) : "";
    if (!n) { snprintf(l, sizeof l, "Looking on %s\u2026", who); const int w = text_w(14, l); text_fit(x - w, 39, with_alpha(DIM, (int)(255 * bz)), 14, l, 330); x -= w + 18; }
    else x -= 14;
    GROUP(0, 0, 1, 0, 0, cv_01(bz)); spinner(x, 34, 7);
    x -= 20;
  }
  for (int k = n > from + most ? from + most - 1 : n - 1; k >= from; k--) {
    const int id = o[k], on = id == cb.src;
    char c[8], l[64]; snprintf(c, sizeof c, "%d", cm_count(cb_at(id), id));
    if (on) snprintf(l, sizeof l, "%s \u00b7 %s", es_name(id), c); else snprintf(l, sizeof l, "%s", c);
    const float full = 34 + fminf(text_w(14, l), 190) + 14, w = follow_from(key_of(75, 210 + id, 1), full * 0.6f, full, 0.3f), lit = on_off(key_of(75, 210 + id, 2), on), a = follow_from(key_of(75, 210 + id, 3), 0, 1, 0.25f);
    x -= w;
    GROUP(0, 0, sink(key_of(75, 210 + id, 4), touch_on(x, 12, w, 44)), x + w / 2, 34, cv_01(a));
    rrect_round(x, 18, w, 32, 16, mix_col4(RGBA(255, 255, 255, 30), with_alpha(ACC, 84), lit));
    es_logo(id, x + 5, 23, 22);
    { CLIP((int)x, 0, (int)(x + w - 8), 60); text_fit(x + 34, 39, mix_col(DIM, TEXT, lit), 14, l, 192); }
    if (in.tap && hit((int)x, 10, (int)w, 48)) { hitat = id; in.tap = 0; }
    x -= 8;
  }
  return hitat;
}
static int cb_none(float u) { // (nowhere yet: what's next. 1: the others are to be searched, 2: again, 3: the window)
  int asked = 0, failed = 0;
  for (int k = 0; k < nes; k++) { const int st = cb_at(es_ord[k])->st; asked += st == FS_GOT || st == FS_FAILED; failed += st == FS_FAILED; }
  const int off = !online_now(), dead = failed && failed == asked, cx = CB_X + CB_W / 2;
  const float e = cv_out3(u);
  GROUP(0, 24 * (1 - e), 0.95f + 0.05f * e, cx, 240, e);
  icon_sc("big_search", cx, 176, 0.8f, FAINT);
  title_center(cx, 246, TEXT, 23, off && dead ? "You're offline" : dead ? "The sources didn't answer" : cb.others ? "Not on your sources" : "Not on any of the sources");
  char l[160];
  if (off && dead) snprintf(l, sizeof l, "Turn on Wi-Fi in the Vita's settings.");
  else if (dead) snprintf(l, sizeof l, "They may be busy: try again in a moment.");
  else snprintf(l, sizeof l, "%d of them looked through by %s.", asked, cb.alt && cb.alt[0] ? "all of its names" : "its name");
  text_center(cx, 274, DIM, 15, l);
  const char *lab = cb.others && !dead ? "Search the other sources" : "Try again";
  const int w = text_w(17, lab) + 72, x = cx - w / 2, y = 298, on = cb.foc == CF_LIST && !touch_mode;
  { GROUP(0, 0, sink(key_of(75, 120, 1), touch_on(x, y, w, 48)), cx, y + 24, 1);
    rrect(x, y, w, 48, 14, ACC); icon_sc("big_search", x + 26, y + 24, 0.36f, RGBA(20, 12, 16, 255)); text(x + 46, y + 30, RGBA(20, 12, 16, 255), 17, lab);
    if (on) focus_ring_box(x, y, w, 48, 14); }
  text_center(cx, y + 78, FAINT, 13, "\u25b3 which sources there are, or one of them searched by hand");
  return hit(x, y - 4, w, 56) || (on && !page_behind && (in.pressed & SCE_CTRL_CROSS)) ? (cb.others && !dead ? 1 : 2) : 0;
}
static void cb_again(void) { // (all of them, afresh)
  CmFound *f = cm_found(cb.key);
  for (int k = 0; k < ES_MAX; k++) if (f->at[k].st == FS_FAILED || (f->at[k].st == FS_GOT && !cm_has(&f->at[k], k))) f->at[k].st = FS_NOT;
  sfx(SFX_SELECT);
}
static void cb_read_words(char *o, size_t cap) {
  if (cb.src < 0 || !cb_n()) { snprintf(o, cap, "%s", !cb_over() ? "Looking for it\u2026" : "Not found"); return; }
  if (cb.gal) { if (cb.was < 0) snprintf(o, cap, "Read"); else if (cb.end) snprintf(o, cap, "Read again"); else snprintf(o, cap, "Continue \u00b7 page %d", cb.page + 1); return; }
  const float no = lv_chapter_no(mg.ch[cb.next < mg.nch ? cb.next : 0].label);
  if (no >= 0) snprintf(o, cap, "%s chapter %g", cb.was < 0 || cb.end ? "Read" : "Continue \u00b7", no); else snprintf(o, cap, "%s", cb.was < 0 ? "Read" : "Continue");
}
static void draw_cb_off(void) { // (which of its chapters go into the vault)
  const int w = 480, ih = 62, h = 90 + 2 * ih + 18, x = (W - w) / 2, y = (H - h) / 2, c = mg.ch_sel < 0 || mg.ch_sel >= mg.nch ? 0 : mg.ch_sel;
  if (cb.src < 0 || cb.gal || !mg.nch) { cb.win = 0; return; }
  WINDOW(129, GO_BACK, x, y, w, h);
  popup_backdrop(120, win_up);
  glass_ex(x, y, w, h, 1, 24);
  bold(x + 28, y + 40, TEXT, 22, "Make available offline", w - 56);
  text_fit(x + 28, y + 64, with_alpha(TEXT, 180), 14, "Into the vault: they're in the Library, under Comics", w - 56);
  int pick = -1;
  for (int k = 0; k < 2; k++) {
    const float ry = y + 84 + k * ih, i = win_item(k + 1);
    char a[160], b[80];
    if (k) { snprintf(a, sizeof a, "All %d chapters", mg.nch); snprintf(b, sizeof b, "Those that aren't in it yet, one after another"); } else { snprintf(a, sizeof a, "%s", mg.ch[c].label); snprintf(b, sizeof b, "The chosen one"); }
    GROUP(0, 12 * (1 - i), sink(key_of(75, 130 + k, 1), touch_on(x + 14, ry, w - 28, ih - 6)), x + w / 2, ry + ih / 2, i);
    const float lit = on_off(key_of(75, 130 + k, 2), k == cb.wsel && !touch_mode);
    rrect_round(x + 14, ry, w - 28, ih - 6, 14, with_alpha(ACC, (int)(44 * lit)));
    icon_sc(k ? "layers" : "save", x + 42, ry + 28, 0.8f, ACC);
    text_fit(x + 70, ry + 25, TEXT, 17, a, w - 110); text_fit(x + 70, ry + 44, with_alpha(TEXT, 150), 13, b, w - 110);
    if (k == cb.wsel) focus_ring_round(x + 14, ry, w - 28, ih - 6, 14);
    if (win_up > 0.5f && hit(x + 14, (int)ry, w - 28, ih - 6)) { cb.wsel = pick = k; in.tap = 0; }
  }
  win_done(24);
  if (away(x, y, w, h) || (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_SQUARE))) { cb.win = 0; in.tap = 0; sfx(SFX_CLOSE); return; }
  if (pick < 0) pick = row_pick(&cb.wsel, 2);
  if (pick >= 0) { cb.win = 0; cb_keep(c, pick); }
}
static void cb_by_hand(int id) { // (that source's own list, its name looked for in it)
  const int src = es_msrc(id);
  const LvCatShow c = {.title = cb.title, .alt = ""};
  char w[128];
  if (src < 0) return;
  if (!lv_comic_words(&c, 0, w, sizeof w)) snprintf(w, sizeof w, "%.100s", cb.title);
  snprintf(mg.query, sizeof mg.query, "%s", w); lv_utf8_whole(mg.query);
  mg.order = 0; mg_alone = 1; cb.win = 0;
  sfx(SFX_SELECT);
  manga_open(src);
}
static void draw_cb_where(void) { // (every source, and what it said: one that has it is shown, another's asked)
  const int ih = 44, fit = 8, seen = nes < fit ? nes : fit, w = 540, h = 70 + seen * ih + 44, x = (W - w) / 2, y = (H - h) / 2;
  if (!nes) { cb.win = 0; return; }
  if (cb.wsel >= nes) cb.wsel = nes - 1;
  WINDOW(130, GO_BACK, x, y, w, h);
  popup_backdrop(120, win_up);
  glass_ex(x, y, w, h, 1, 24);
  bold(x + 26, y + 40, TEXT, 20, "Which source", 300);
  static float scroll;
  const float hi = fmaxf(0, (nes - fit) * ih), top = cb.wsel * ih, ly = y + 60;
  static unsigned up; if (fresh(&up)) scroll = 0;
  if (in.touching && in.moved && in.down_y > ly) scroll_drag(&scroll, -in.drag_dy, hi);
  else if (!touch_mode) { const float want = top < scroll ? top : top > scroll + (fit - 1) * ih ? top - (fit - 1) * ih : scroll; if (want != scroll) glide(&scroll, want, 0.3f, 0.1f); }
  if (!in.touching) scroll = fmaxf(0, fminf(scroll, hi));
  int pick = -1, hand = 0;
  {
    CLIP(x, (int)ly - 4, x + w, (int)ly + seen * ih + 2);
    SCROLLED(0, floorf(scroll + 0.5f) - scroll);
    for (int k = 0; k < nes; k++) {
      const float ry = ly + k * ih - floorf(scroll + 0.5f);
      if (ry < ly - ih || ry > ly + seen * ih) continue;
      const int id = es_ord[k], has = cm_has(cb_at(id), id), mine = id == cb.src;
      const CmAt *a = cb_at(id);
      const float i = win_item(k < 8 ? k : 8);
      GROUP(0, 12 * (1 - i), 1, 0, 0, i);
      if (k == cb.wsel && !touch_mode) rrect_round(x + 14, ry, w - 28, ih - 4, 13, with_alpha(ACC, 40));
      es_logo(id, x + 26, ry + 5, 30);
      text_fit(x + 68, ry + 26, has ? TEXT : DIM, 16, es_name(id), 200);
      char l[80];
      if (has) { const int n = cm_count(a, id); snprintf(l, sizeof l, "%d %s%s", n, mg_chapters(es_msrc(id)) ? "chapter" : "book", n == 1 ? "" : "s"); }
      else snprintf(l, sizeof l, "%s", a->st == FS_GOT ? "Hasn't got it" : a->st == FS_FAILED ? a->err : a->st == FS_ASKED ? "Looking\u2026" : "Look there");
      const int lw = text_w(14, l) < 210 ? text_w(14, l) : 210;
      text_fit(x + w - 30 - (mine ? 24 : 0) - lw, ry + 25, has ? ACC : a->st == FS_NOT ? TEXT : with_alpha(TEXT, 150), 14, l, 212);
      if (mine) icon_sc("check", x + w - 38, ry + 20, 0.7f, ACC);
      if (k == cb.wsel) focus_ring_round(x + 14, ry, w - 28, ih - 4, 13);
      if (win_up > 0.5f && in.tap && in.tap_y > ly && in.tap_y < ly + seen * ih && hit(x + 14, (int)ry, w - 28, ih - 4)) { cb.wsel = k; pick = k; in.tap = 0; }
    }
  }
  text_center(W / 2, y + h - 17, with_alpha(TEXT, 170), 13, "\u2715 Choose, or look there    \u25a1 Search it by hand    \u24c8 Their order");
  win_done(24);
  if (away(x, y, w, h) || (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE))) { cb.win = 0; in.tap = 0; sfx(SFX_CLOSE); return; }
  if (in.pressed & SCE_CTRL_START) { cb.win = 0; es_open(); in.pressed = 0; return; }
  if (in.pressed & SCE_CTRL_SQUARE) hand = 1;
  if (pick < 0) pick = row_pick(&cb.wsel, nes);
  const int id = es_ord[cb.wsel];
  if (hand) { cb_by_hand(id); return; }
  if (pick < 0) return;
  CmAt *a = cb_at(id);
  if (cm_has(a, id)) { cb.win = 0; if (id != cb.src) { cb.picked = 1; cb_show(id); } sfx(SFX_DONE); }
  else if (a->st != FS_ASKED) { a->st = FS_NOT; cb_ask_at(id); sfx(SFX_SELECT); }
  else sfx_bump();
}
static void draw_comic(void) {
  cp = &cat_pages[1];
  if (mg.book < 0 || mg.book >= mg.nbooks) { cb_on = 0; screen = S_COMICS; return; }
  es_look();
  if (!page_behind) { cb_tick(); if (screen != S_BOOK) return; } // (read as soon as it's found, or not to be shown)
  mg_take();
  epics_take(); epics_rest(0);
  const int covered = (cb.win || es_on) && !page_behind;
  const Input keep = in;
  if (covered) { in_none(); ring_off = 1; }
  #define CB_IN(d) cv_out3(run(cb.at + (d), 20))
  vita2d_draw_rectangle(0, 0, W, H, VB_BG);
  { // (its cover's colours, behind it all, at the left)
    vita2d_texture *t = cb_small(), *big = mg.big_cover;
    if (big || t) { draw_cover(t ? t : big, 0, 0, 320, H, RGBA(74, 70, 78, (int)(255 * CB_IN(0)))); grad(120, 0, 201, H, VB_BG, 0, 255, 1); grad(0, 200, 320, H - 199, VB_BG, 0, 255, 0); } }
  vita2d_draw_rectangle(320, 24, 1, H - 48, RGBA(255, 255, 255, (int)(26 * CB_IN(4))));
  Place at_;
  const int flying = book_put(&at_);
  ep_ring.on = 0;
  // ---- its story and its chapters, under their heading ----
  const int n = cb_n(), listed = n > 0;
  const float sh = cb_story_h(), rh = cb_rh(), maxy = fmaxf(0, listed ? sh + n * rh + 20 - (H - CB_TOP) : 0);
  static int lock; const int was = lock;
  if (!in.touching) lock = 0; else if (!lock && (abs(in.ty - in.down_y) > 12 || abs(in.tx - in.down_x) > 12)) lock = abs(in.tx - in.down_x) > abs(in.ty - in.down_y) ? 1 : 2;
  if (in.touching && lock == 2 && in.down_x > 320) { scroll_drag(&cb.y, -in.drag_dy, maxy); cb.v = 0; cb.free = 1; cb.g.on = 0; }
  else if (in.flicked && was == 2 && in.down_x > 320) cb.v = -in.fvy * 1.6f;
  if (!cb.free && listed && cb.foc != CF_LEFT) {
    const float a = cb.foc == CF_STORY || mg.ch_sel < 1 ? 0 : sh + mg.ch_sel * rh - 36, b = cb.foc == CF_STORY ? sh : sh + (mg.ch_sel + 1) * rh + 36;
    glide_see(&cb.g, cb.y, cb.v, a, b, H - CB_TOP, maxy);
  }
  if (!glide_run(&cb.g, &cb.y, &cb.v, maxy) && !in.touching) scroll_run(&cb.y, &cb.v, maxy);
  const float at = floorf(cb.y + 0.5f);
  const int ok = !page_behind && !covered;
  int none = 0;
  {
    SCROLLED(0, at - cb.y);
    if (CB_TOP - at + sh > 0) cb_tale(CB_TOP - at, sh, ok);
    if (listed) {
      const int first = (int)((at - sh) / rh) - 1;
      for (int k = first < 0 ? 0 : first; k < n; k++) {
        const float y = CB_TOP + sh + k * rh - at;
        if (y > H) break;
        if (y > -rh) { if (cb.gal) cb_volume(k, y, ok); else cb_chapter(k, y, ok); }
        if (screen != S_BOOK) break; // (one's being read)
      }
    } else if (!cb_over() || cb.src >= 0) for (int k = 0; k < 8 && CB_TOP + sh + k * 54 < H; k++) { GROUP(0, 0, 1, 0, 0, (1 - k * 0.12f) * CB_IN(6)); skeleton(CB_X, CB_TOP + sh + 8 + k * 54, 200 + (k * 97) % 160, 18, 9); skeleton(CB_X + CB_W - 84, CB_TOP + sh + 10 + k * 54, 64, 14, 7); }
    if (ep_ring.on && !cb.free) focus_ring_round(ep_ring.x, ep_ring.y, ep_ring.w, ep_ring.h, ep_ring.r);
  }
  if (screen != S_BOOK) { in = keep; ring_off = 0; return; }
  if (!listed && cb_over() && cb.src < 0) { static unsigned none_at, seen; if (fresh(&seen)) none_at = now_at(); none = cb_none(run(none_at, 20)); }
  { // (they go under the heading, fading into the page)
    vita2d_draw_rectangle(322, 0, W - 322, 48, VB_BG); grad(322, 48, W - 322, 22, VB_BG, 255, 0, 0);
    GROUP(40 * (1 - CB_IN(3)), 0, 1, 0, 0, CB_IN(3));
    bold(CB_X, 41, TEXT, 22, cb.src >= 0 && cb.gal ? "Books" : "Chapters", 160);
    const int id = cb_chips();
    if (id >= 0) cb_pick(id);
  }
  if (maxy > 0) { const float view = H - CB_TOP, bh = fmaxf(30, view * view / (maxy + view)); SOFT(1); rrect_round(W - 10, CB_TOP + (view - bh - 8) * cv_01(cb.y / maxy), 4, bh, 2, with_alpha(TEXT, 50)); }
  // ---- what it is, and what to do with it ----
  int act = -1;
  {
    const int x = 24, w = 272;
    char l[200];
    float y = 262;
    {
      GROUP((1 - CB_IN(2)) * -30, 0, 1, 0, 0, CB_IN(2));
      short e[2]; const int m = in_lines(TITLE, cb.title, 20, w, 2, e);
      for (int i = 0, a = 0; i < m; a = e[i++] + 1, y += 25) { if (i == m - 1) snprintf(l, sizeof l, "%s", cb.title + a); else snprintf(l, sizeof l, "%.*s", e[i] - a, cb.title + a); bold(x, y, TEXT, 20, l, w); }
      if (cb.score > 0) snprintf(l, sizeof l, "%s%s\u2605 %d%%", cb.facts, cb.facts[0] ? " \u00b7 " : "", cb.score); else snprintf(l, sizeof l, "%s", cb.facts);
      y -= 3;
      if (l[0]) { text_fit(x, y, TEXT, 14, l, w); y += 20; }
      if (cb.genres[0]) { text_fit(x, y, DIM, 13, cb.genres, w); y += 18; }
    }
    const float made = follow_from(key_of(75, 140, 1), y, y, 0.25f) - y; // (its details came later: the buttons, on their way down)
    GROUP((1 - CB_IN(5)) * -30, made, 1, 0, 0, CB_IN(5));
    const float by = floorf(y - 2);
    const int none_ = cb.src < 0 && cb_over(), waits = !none_ && !n;
    { GROUP(0, 0, sink(key_of(75, 141, 1), touch_on(x, by, w, 46)), x + w / 2, by + 23, 1);
      const float lit = 1 - on_off(key_of(75, 142, 1), none_);
      rrect(x, by, w, 46, 13, RGBA(255, 255, 255, 60 + (int)(195 * cv_01(lit))));
      cb_read_words(l, sizeof l);
      const int tw = (int)fminf(text_w(17, l), w - 60) + 28, tx = x + (w - tw) / 2; const unsigned ink = mix_col(TEXT, RGBA(16, 10, 14, 255), cv_01(lit));
      if (waits) spinner(tx + 8, by + 23, 8); else icon_sc("book", tx + 8, by + 23, 0.7f, ink);
      text_fit(tx + 28, by + 29, ink, 17, l, w - 60); text_fit(tx + 29, by + 29, ink, 17, l, w - 60);
      if (cb.foc == CF_LEFT && cb.btn == CB_READ) focus_ring_box(x, by, w, 46, 13);
      if (hit(x, (int)by, w, 46)) act = CB_READ; }
    static const char *IC[3] = {"heart", "save", "layers"};
    const float sy = by + 57; const int fav = efav_of(cb.slug) >= 0;
    char sv[48] = "Offline";
    if (msave_on && msave_series_n) snprintf(sv, sizeof sv, "Chapter %d/%d", msave_series_at ? msave_series_at : 1, msave_series_n); else if (msave_on) snprintf(sv, sizeof sv, "Saving\u2026");
    const char *NM[3] = {"Favourite", sv, "Sources"};
    for (int b = 0; b < 3; b++) {
      const float bx = x + b * 94;
      const int on = cb.foc == CF_LEFT && cb.btn == CB_FAV + b;
      GROUP(0, 0, sink(key_of(75, 143 + b, 1), touch_on(bx, sy, 84, 44)), bx + 42, sy + 22, 1);
      rrect(bx, sy, 84, 44, 13, RGBA(255, 255, 255, 34));
      if (!b) ep_heart(key_of(75, 150, 1), bx + 42, sy + 22, 0.85f, fav); else if (b == 1) save_icon(key_of(75, 150, 2), bx + 42, sy + 22, 0.85f, msave_icon_state(), -1, TEXT); else icon_sc(IC[b], bx + 42, sy + 22, 0.85f, TEXT);
      if (on) focus_ring_box(bx, sy, 84, 44, 13);
      roll_text(key_of(75, 143 + b, 2), bx + 42, sy + 60, on ? TEXT : FAINT, 12, NM[b], 0.5f);
      if (hit((int)bx, (int)sy, 84, 60)) act = CB_FAV + b;
    }
    const float my = sy + 74, more = on_off(key_of(75, 151, 1), cb_shown(CB_MORE));
    if (more > 0.01f && my + 40 < H) { // (not all of it is on the sources that are on)
      GROUP(-20 * (1 - more), 0, sink(key_of(75, 152, 1), touch_on(x, my, w, 40)), x + w / 2, my + 20, more);
      rrect(x, my, w, 40, 13, with_alpha(ACC, 58)); icon_sc("search", x + 24, my + 20, 0.72f, ACC);
      text_fit(x + 44, my + 25, TEXT, 15, "Search the other sources", w - 54);
      if (cb.foc == CF_LEFT && cb.btn == CB_MORE) focus_ring_box(x, my, w, 40, 13);
      if (cb_shown(CB_MORE) && hit(x, (int)my, w, 40)) act = CB_MORE;
    }
  }
  { const float s = sink(key_of(75, 153, 1), touch_on(10, 8, 56, 56)); GROUP(0, 0, s, 40, 36, CB_IN(0)); circle(40, 36, 20, with_alpha(SURF2, 220)); icon("back", 40, 36, TEXT); }
  const int back = hit(8, 6, 62, 60);
  book_over(flying, &at_);
  epics_ask();
  if (covered) {
    in = keep; ring_off = 0;
    if (cb.win == CW_OFF) draw_cb_off(); else if (cb.win == CW_WHERE) draw_cb_where(); else draw_ep_sources();
    return;
  }
  if (page_behind) return;
  { // (looked at for a moment: what it opens at is on its way already)
    static int key_was; static unsigned at0;
    const int c = listed && mg.ch_sel >= 0 && mg.ch_sel < n ? mg.ch_sel : -1, page = c >= 0 && c == cb.was && !cb.end ? cb.page : 0, key = (int)(cb.key * 31u + (unsigned)(cb.src + 1) * 100000u + (unsigned)(c + 1) * 8192u + (unsigned)page);
    if (key_was != key || in.touching || cb.v != 0) { key_was = key; at0 = frame_no; }
    if (c >= 0 && !msave_on && !mg_stub && frame_no - at0 >= 12 && every(6)) { if (cb.gal && strcmp(mg.books[0].id, cb_at(cb.src)->b[c].id)) cb_book(c); mg_book_ahead(cb.gal ? 0 : c, page); }
  }
  // ---- the buttons ----
  if (back || (in.pressed & SCE_CTRL_CIRCLE)) { in.tap = 0; book_leave(S_COMICS, 1); return; }
  if (none == 1) { cb_act(CB_MORE); in.pressed = 0; return; }
  if (none == 2) { cb_again(); in.pressed = 0; return; }
  if (act >= 0) { in.tap = 0; cb.foc = CF_LEFT; cb.btn = act; cb_act(act); return; }
  in.pressed |= stick_dirs();
  if (cb.foc == CF_LEFT && !cb_shown(cb.btn)) cb.btn = CB_WHERE;
  const int tale = cb.lines > 4;
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) {
    const int d = in.pressed & SCE_CTRL_DOWN ? 1 : -1, foc = cb.foc, btn = cb.btn, sel_ = mg.ch_sel;
    if (cb.foc == CF_LEFT) { const int to = cb.btn == CB_READ ? (d > 0 ? CB_FAV : -1) : cb.btn == CB_MORE ? (d < 0 ? CB_FAV : -1) : d < 0 ? CB_READ : cb_shown(CB_MORE) ? CB_MORE : -1; if (to >= 0) cb.btn = to; }
    else if (cb.foc == CF_STORY) { if (d > 0) cb.foc = CF_LIST; }
    else if (listed) {
      if (cb.free) { // (from what's in sight on)
        const int a = (int)ceilf((cb.y - sh) / rh), b = (int)((cb.y - sh + H - CB_TOP) / rh) - 1;
        if (mg.ch_sel < a) mg.ch_sel = a - (d > 0); else if (mg.ch_sel > b) mg.ch_sel = b + (d < 0);
      }
      if (mg.ch_sel + d >= 0 && mg.ch_sel + d < n) { mg.ch_sel += d; cb.moved = cb.picked = 1; } else if (d < 0 && tale) cb.foc = CF_STORY;
      if (mg.ch_sel < 0) mg.ch_sel = 0;
      if (mg.ch_sel >= n) mg.ch_sel = n - 1;
    }
    cb.free = 0;
    if (foc != cb.foc || btn != cb.btn || sel_ != mg.ch_sel) sfx(SFX_TICK); else sfx_bump();
  }
  if (in.pressed & SCE_CTRL_LEFT) { if (cb.foc != CF_LEFT) { cb.foc = CF_LEFT; cb.btn = CB_READ; sfx(SFX_TICK); } else if (cb.btn > CB_FAV && cb.btn < CB_MORE) { cb.btn--; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_RIGHT) { if (cb.foc == CF_LEFT) { if (cb.btn >= CB_FAV && cb.btn < CB_WHERE) cb.btn++; else cb.foc = CF_LIST; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) { // (the source before, or after, among those that have it)
    int o[ES_MAX], i = -1; const int m = cb_haves(o), d = in.pressed & SCE_CTRL_RTRIGGER ? 1 : -1;
    for (int k = 0; k < m; k++) if (o[k] == cb.src) i = k;
    if (m > 1 && i >= 0) cb_pick(o[(i + d + m) % m]); else sfx_bump();
  }
  if (in.pressed & SCE_CTRL_CROSS) {
    if (cb.foc == CF_LEFT) cb_act(cb.btn);
    else if (cb.foc == CF_STORY) { cb.opened = !cb.opened; sfx(cb.opened ? SFX_MORE : SFX_CLOSE); }
    else if (listed) { sfx(SFX_SELECT); cb_read(mg.ch_sel, mg.ch_sel == cb.was && !cb.end ? cb.page : 0); }
    else if (!cb_over()) cb_act(CB_READ);
  } else if (in.pressed & SCE_CTRL_SQUARE) cb_offline();
  else if (in.pressed & SCE_CTRL_TRIANGLE) cb_act(CB_WHERE);
  else if (in.pressed & SCE_CTRL_START) { es_open(); }
  #undef CB_IN
}

// ---------- opened from the page ----------
static int cm_alone(int src, const LvBook *b) { // (the comic sites' list: that book alone. 1: it's there)
  lv_net_warm();
  mg_start_thread();
  mg.src = src;
  mg_search_cancel();
  LvBook *l = malloc(sizeof *l); signed char *c = calloc(1, 1);
  if (!l || !c) { free(l); free(c); sfx_nope(); say(NO_MEMORY); return 0; }
  *l = *b;
  mg.books = l; mg.cstate = c; mg.nbooks = 1; mg.more = 0;
  return 1;
}
static void cm_into(void) { // (the reader, straight out of the card)
  mg_read(0);
  if (rfly.phase == FLY_OUT && ep_from_at == drawn_no) { rfly.card = ep_from; rfly.seen = drawn_no; rd_over = S_COMICS; }
}
static void cm_resume(int w) {
  if (w < 0 || w >= nprog) return;
  const Prog g = prog[w];
  const int src = ms_named(g.src), cat = g.slug[0] != 0, k = cat ? cat_slug(g.slug) : -1;
  if (src < 0) { if (cat) cm_open(k >= 0 ? k : -1 - w, 0, 0); else { sfx_nope(); say("That source isn't here any more"); } return; }
  if (prog_lost(&g, src)) return;
  LvBook b;
  memset(&b, 0, sizeof b);
  snprintf(b.id, sizeof b.id, "%s", g.id); snprintf(b.token, sizeof b.token, "%s", g.token); snprintf(b.title, sizeof b.title, "%s", g.title); snprintf(b.cover, sizeof b.cover, "%s", g.cover);
  char slug[280]; snprintf(slug, sizeof slug, "%s", cm_read_slug(w));
  if (cat) { cb_from(k, &g); cb_cover(b.cover, sizeof b.cover); snprintf(b.tags, sizeof b.tags, "%s", cb.tags); }
  else { cb_on = 0; bkc = (typeof(bkc)){34, 64, MG_BIG_W, MG_BIG_H}; cb_key = slug_key(slug); }
  if (!cm_alone(src, &b)) { cb_on = 0; return; }
  mg_book_begin(0);
  mg_book_back = S_COMICS;
  if (cat) { cb.src = es_id(g.src); cb.gal = !mg_chapters(src); cb.picked = 1; }
  if (mg_chapters(src)) { // (only that chapter: the others once its pages are here)
    if (!g.chid[0] || !(mg.ch = calloc(1, sizeof *mg.ch))) { if (!cat) mg_ask_chapters(0); else cb.src = -1; return; }
    snprintf(mg.ch->id, sizeof mg.ch->id, "%s", g.chid); snprintf(mg.ch->label, sizeof mg.ch->label, "%s", g.chlabel); mg.ch->pages = g.total;
    mg.nch = 1; mg_stub = 1;
  }
  sfx(SFX_SELECT);
  mg_resume_page = g.page > 0 ? g.page : -1;
  cm_into();
}
static void cm_open(int k, int play, int off) {
  PN0();
  const LvCatShow *tile = k >= 0 ? &cat_.l[k] : NULL;
  int from = -1;
  if (tile && tile->src > 0 && mg_chapters(tile->src - 1) && cm_reading(tile->slug) < 0) { // (a site's series that the catalogue has by the same name: its page, with that site asked first)
    const int same = lv_pool_known(&cpool, tile->title), id = es_id(LV_MSRC[tile->src - 1].name);
    if (same >= 0 && id >= 0 && !cat_out(same)) { k = same; from = id; }
  }
  const int w = k < 0 ? -1 - k : cm_reading(cat_.l[k].slug);
  const LvCatShow *s = k >= 0 ? &cat_.l[k] : NULL;
  if (!s && (w < 0 || w >= nprog)) return;
  if (play && w >= 0) { cm_resume(w); return; }
  LvBook b;
  memset(&b, 0, sizeof b);
  if (s ? s->src > 0 : !prog[w].slug[0]) { // (a site's own: the page any book of its has)
    char slug[280];
    int src;
    if (s) {
      src = s->src - 1;
      snprintf(slug, sizeof slug, "%s", s->slug);
      snprintf(b.id, sizeof b.id, "%s", own_id(slug)); snprintf(b.token, sizeof b.token, "%s", s->by); snprintf(b.title, sizeof b.title, "%s", cm_whole(s)); lv_utf8_whole(b.title); snprintf(b.cover, sizeof b.cover, "%s", s->poster); b.pages = s->episodes;
      for (int i = 0, n = 0; i < s->ntags && n + 80 < (int)sizeof b.tags; i++) n += snprintf(b.tags + n, sizeof b.tags - (size_t)n, "%s%.70s", n ? "|" : "", cat_.tags.name[s->tag[i]]);
    } else {
      const Prog *g = &prog[w];
      src = ms_named(g->src);
      snprintf(slug, sizeof slug, "%s", cm_read_slug(w));
      snprintf(b.id, sizeof b.id, "%s", g->id); snprintf(b.token, sizeof b.token, "%s", g->token); snprintf(b.title, sizeof b.title, "%s", g->title); snprintf(b.cover, sizeof b.cover, "%s", g->cover);
    }
    if (src < 0 || src >= MS_N) { sfx_nope(); say("That source isn't here any more"); return; }
    if (!cm_alone(src, &b)) return;
    sfx(SFX_SELECT);
    mg_book_back = S_COMICS;
    mg_open_book(0);
    cb_key = slug_key(slug);
    if (off) mg_offline_pending = 1;
    else if (play && !mg_chapters(src)) { cm_into(); return; }
    else if (play) mg_play_pending = 1;
    if (ep_from_at == drawn_no) { book_fly(ep_from, 0); book_soft = ep_from_soft; }
    return;
  }
  PN("a comic opened: which");
  cb_from(k, s ? NULL : &prog[w]);
  PN("a comic opened: what it is");
  if (from >= 0) {
    cb.want = from; cb_key = slug_key(tile->slug); // (its cover flies out of that tile, and back to it)
    memset(&cb_there, 0, sizeof cb_there);
    snprintf(cb_there.src, sizeof cb_there.src, "%s", es_tab[from].name); prog_field(cb_there.id, sizeof cb_there.id, own_id(tile->slug)); prog_field(cb_there.token, sizeof cb_there.token, tile->by ? tile->by : "");
  }
  if (k >= 0 && cat_never(k)) { cb_on = 0; cb_key = 0; sfx_nope(); say("This comic isn't shown"); return; }
  snprintf(b.id, sizeof b.id, "%s", cb.slug); snprintf(b.title, sizeof b.title, "%s", cb.title); cb_cover(b.cover, sizeof b.cover);
  if (!cm_alone(nes && es_msrc(es_ord[0]) >= 0 ? es_msrc(es_ord[0]) : MS_MANGADEX, &b)) { cb_on = 0; return; }
  PN("a comic opened: its book");
  sfx(SFX_SELECT);
  mg_book_begin(0);
  PN("a comic opened: begun");
  mg_book_back = S_COMICS;
  cb.play = play; cb.off = off;
  if (ep_from_at == drawn_no) { book_fly(ep_from, 0); book_soft = ep_from_soft; }
}
