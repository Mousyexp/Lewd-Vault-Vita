// The pictures the pages ask for by address: the Browser's previews, the cards of the videos' page, the
// favourites', the comics' covers. Two threads for all of them, each with up to three on their way at
// once, that make them as big as they're drawn. (Every page had threads of its own, seven in all, and each
// of those fetched one, decoded it and only then asked for the next.) What a page wants, and what
// becomes of it, is the page's own (NetPics). Compiled inside main.c.

typedef struct NetPics NetPics;
typedef struct {
  char *url;            // (malloc'd)
  int w, h;             // (as big as it's drawn: decode_exact)
  int kind, a, b, c, gen; // (the page's own: which one it is)
  const NetPics *of;
  volatile int cancel;
  int tries;
  uint64_t at;          // (when it was asked for; one that's to be asked for again: when)
} PicAsk;
struct NetPics {
  int (*next)(PicAsk *p);                // the next it wants: 1 and all of the above but the last four, 0: nothing for now
  void (*here)(PicAsk *p, LvPixels *px); // here (px->rgba is the page's now), or not to be had (NULL)
  int (*wanted)(const PicAsk *p);        // whether it's still what the page is after
  int (*warm)(int me, char *url, size_t cap); // (or NULL) 1, once for each thread, when a list is on its way: pics_from where its pictures will be
  const LvReq *rq;                       // (or NULL: what's said along with it)
};

// ----- their copies on the card (PREVIEWS: pictures.c), a file per address (its hash). Not for an
//       Untraceable vault: nothing of what was browsed is left on the card plain -----
static void pv_path(const char *url, char *out, size_t cap) { lv_keep_path(&PREVIEWS, lv_keep_name(url, NULL, NULL), NULL, out, cap); }
static int pv_cache_get(const char *url, uint8_t **b, size_t *n) {
  if (no_traces || !url[0]) return 0;
  char p[200]; pv_path(url, p, sizeof p);
  SceUID fd = sceIoOpen(p, SCE_O_RDONLY, 0);
  if (fd < 0) return 0;
  SceOff len = sceIoLseek(fd, 0, SCE_SEEK_END);
  sceIoLseek(fd, 0, SCE_SEEK_SET);
  uint8_t *d = len > 0 && len < (4 << 20) ? malloc((size_t)len + 1) : NULL;
  int ok = d && sceIoRead(fd, d, (SceSize)len) == (int)len;
  sceIoClose(fd);
  if (!ok) { free(d); return 0; }
  d[len] = 0; *b = d; *n = (size_t)len;
  return 1;
}
static void pv_cache_put(const char *url, const uint8_t *b, size_t n) {
  if (no_traces || !url[0] || n < 64 || n > (1 << 20)) return;
  char p[200], t[210]; pv_path(url, p, sizeof p);
  snprintf(t, sizeof t, "%s.%u", p, (unsigned)sceKernelGetThreadId());
  SceUID fd = sceIoOpen(t, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
  if (fd < 0) { lv_keep_folder(&PREVIEWS, lv_keep_name(url, NULL, NULL)); fd = sceIoOpen(t, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666); }
  if (fd < 0) return;
  int ok = sceIoWrite(fd, b, (SceSize)n) == (int)n;
  sceIoClose(fd);
  if (!ok || sceIoRename(t, p) < 0) sceIoRemove(t); // (written whole, then put in place: never half a file)
}

// ----- the threads -----
enum { NP_THREADS = 2, NP_AT_ONCE = 3, NP_PAGES = 4, NP_LATE = 32 };
static const NetPics *np_page[NP_PAGES];
static int np_on;
static volatile int np_pages, np_front; // (np_front: whose page asked last, the one on screen: served first)
static volatile unsigned np_asked;    // (one more with each np_wake)
static pthread_mutex_t np_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t np_cv = PTHREAD_COND_INITIALIZER;
static PicAsk np_late[NP_LATE];       // (those the network let down: asked for again when it's time)
static int np_nlate;
static pthread_mutex_t np_late_mx = PTHREAD_MUTEX_INITIALIZER;

// It wants something (any thread, its own lock held or not)
static void np_wake(const NetPics *page) {
  pthread_mutex_lock(&np_mx);
  for (int k = 0; k < np_pages; k++) if (np_page[k] == page) np_front = k;
  np_asked++;
  pthread_cond_broadcast(&np_cv);
  pthread_mutex_unlock(&np_mx);
}
// Where a source's pictures come from, as its last list said (from: the page's own number for the source).
// While its next list is on its way, the connection to there is made already.
static struct { int from; char url[600]; } np_from[8];
static int np_nfrom;
static void pics_seen(int from, const char *url) {
  if (!url || strncmp(url, "http", 4) || strlen(url) >= sizeof np_from[0].url) return;
  pthread_mutex_lock(&np_mx);
  int k = 0;
  while (k < 8 && !(np_from[k].url[0] && np_from[k].from == from)) k++;
  if (k == 8) { k = np_nfrom; np_nfrom = (np_nfrom + 1) & 7; }
  np_from[k].from = from;
  snprintf(np_from[k].url, sizeof np_from[k].url, "%s", url);
  pthread_mutex_unlock(&np_mx);
}
static int pics_from(int from, char *url, size_t cap) {
  int got = 0;
  pthread_mutex_lock(&np_mx);
  for (int k = 0; k < 8 && !got; k++) if (np_from[k].url[0] && np_from[k].from == from) { snprintf(url, cap, "%s", np_from[k].url); got = 1; }
  pthread_mutex_unlock(&np_mx);
  return got;
}

static void np_over(PicAsk *p, LvPixels *px) { p->of->here(p, px); free(p->url); memset(p, 0, sizeof *p); }
// (its bytes: made into a picture and handed over. The copy on the card after that, nobody waits for it)
static void np_came(PicAsk *p, const uint8_t *b, size_t n, int fetched) {
  LvPixels px = {0};
  const int ok = b && decode_exact(b, n, p->w, p->h, &px) == 0;
  if (!ok) px.rgba = NULL;
  char *url = p->url;
  p->url = NULL;
  np_over(p, &px);
  if (ok && fetched) pv_cache_put(url, b, n); // (only a picture that reads: an error page kept would never load again)
  else if (!ok && !fetched) { char cp[200]; pv_path(url, cp, sizeof cp); sceIoRemove(cp); } // (a kept one that no longer reads: gone)
  free(url);
}
// (it didn't come. The network's or the site's fault: asked for again in 2 seconds, in 5 and in 12, the time
//  without Wi-Fi not counted, and only then said to have failed)
static void np_failed(PicAsk *p, int st) {
  if ((st < 0 || st == 429 || st >= 500) && p->tries < 3 && p->of->wanted(p)) {
    PicAsk again = *p;
    again.cancel = 0;
    again.at = sceKernelGetProcessTimeWide() + (p->tries == 0 ? 2000000ull : p->tries == 1 ? 5000000ull : 12000000ull);
    if (lv_net_online()) again.tries++;
    pthread_mutex_lock(&np_late_mx);
    const int room = np_nlate < NP_LATE;
    if (room) np_late[np_nlate++] = again;
    pthread_mutex_unlock(&np_late_mx);
    if (room) { memset(p, 0, sizeof *p); return; }
  }
  LvPixels none = {0};
  np_over(p, &none);
}
// (one of those whose time has come, or that nobody wants any more: 1 and it's out of the list. *in: in how
//  many seconds the next one's time comes, -1 when none is waiting)
static int np_again(PicAsk *p, int *in) {
  int got = 0;
  *in = -1;
  pthread_mutex_lock(&np_late_mx);
  const uint64_t t = np_nlate ? sceKernelGetProcessTimeWide() : 0;
  const int on = np_nlate && lv_net_online();
  for (int k = 0; k < np_nlate && !got; k++) {
    PicAsk *q = &np_late[k];
    if ((q->at > t || !on) && q->of->wanted(q)) { const int s = q->at > t ? (int)((q->at - t) / 1000000) + 1 : 2; if (*in < 0 || s < *in) *in = s; continue; }
    *p = *q;
    memmove(q, q + 1, (size_t)(--np_nlate - k) * sizeof *q);
    got = 1;
  }
  pthread_mutex_unlock(&np_late_mx);
  return got;
}
// The next to be fetched: what the pages want, the one on screen first, else one to be asked for again
static int np_next(PicAsk *p, int *in) {
  const int pages = flag_get(np_pages), front = np_front;
  for (int k = 0; k < pages; k++) {
    const NetPics *of = np_page[(front + k) % pages];
    memset(p, 0, sizeof *p);
    if (of->next(p)) { p->of = of; return 1; }
  }
  while (np_again(p, in)) {
    if (p->of->wanted(p)) return 1;
    LvPixels none = {0};
    np_over(p, &none);
  }
  return 0;
}
static void *np_main(void *arg) {
  const int me = (int)(intptr_t)arg;
  static const LvReq HEAD = {.method = "HEAD"};
  pin_to_core(1 + me); // (a core each, off the drawing thread's)
  LvMany *m = lv_many_new(NP_AT_ONCE);
  PicAsk on[NP_AT_ONCE];
  memset(on, 0, sizeof on);
  while (worker_run) {
    const unsigned seen = np_asked;
    int took = 0, in = -1;
    PicAsk p;
    while (lv_many_room(m) > 0 && np_next(&p, &in)) {
      took = 1;
      uint8_t *b = NULL;
      size_t n = 0;
      if (!p.url || !p.url[0]) { np_failed(&p, 404); continue; }
      if (pv_cache_get(p.url, &b, &n)) { np_came(&p, b, n, 0); free(b); if (lv_many_running(m)) break; continue; } // (seen before: from the card)
      int k = 0;
      while (k < NP_AT_ONCE - 1 && on[k].of) k++;
      on[k] = p;
      on[k].at = sceKernelGetProcessTimeWide();
      if (!lv_many_req(m, on[k].url, NULL, p.of->rq, NULL, 4u << 20, &on[k].cancel, &on[k])) np_failed(&on[k], -1);
    }
    if (!took && !lv_many_running(m)) { // (a list on its way: the connection its pictures will come over made meanwhile)
      char url[600];
      for (int k = 0, pages = flag_get(np_pages); k < pages && !took; k++) if (np_page[k]->warm && np_page[k]->warm(me, url, sizeof url) && lv_net_idle(url) <= me) took = lv_many_req(m, url, NULL, &HEAD, NULL, 4096, NULL, NULL);
    }
    if (lv_many_running(m)) {
      LvGot g;
      if (lv_many_next(m, took ? 0 : 40, &g)) {
        PicAsk *q = g.tag;
        if (q && g.st == 200 && g.b && g.n) np_came(q, g.b, g.n, 1);
        else if (q) np_failed(q, g.st == 200 ? 404 : g.st);
        free(g.b);
      }
      // (another search, another page: what's still on its way for the last one is let go of, unless it's all but here)
      const uint64_t t = sceKernelGetProcessTimeWide();
      for (int k = 0; k < NP_AT_ONCE; k++) if (on[k].of && !on[k].cancel && t - on[k].at > 700000 && !on[k].of->wanted(&on[k])) on[k].cancel = 1;
      continue;
    }
    if (took) continue;
    pthread_mutex_lock(&np_mx);
    if (seen == np_asked && worker_run) {
      struct timespec until;
      if (in >= 0) { clock_gettime(CLOCK_REALTIME, &until); until.tv_sec += in; pthread_cond_timedwait(&np_cv, &np_mx, &until); }
      else pthread_cond_wait(&np_cv, &np_mx);
    }
    pthread_mutex_unlock(&np_mx);
  }
  lv_many_free(m);
  return NULL;
}
// (a page's first look: its pictures are fetched from now on)
static void np_start(const NetPics *page) {
  pthread_mutex_lock(&np_mx);
  int there = 0;
  for (int k = 0; k < np_pages; k++) there |= np_page[k] == page;
  if (!there && np_pages < NP_PAGES) { np_page[np_pages] = page; flag_set(np_pages, np_pages + 1); }
  if (np_on < NP_THREADS) {
    pthread_t t;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 512 * 1024); // (they decode pictures)
    // (a thread that won't start, the memory being short for a moment: tried again next time)
    while (np_on < NP_THREADS && pthread_create(&t, &at, np_main, (void *)(intptr_t)np_on) == 0) { pthread_detach(t); np_on++; }
    pthread_attr_destroy(&at);
  }
  pthread_mutex_unlock(&np_mx);
}
