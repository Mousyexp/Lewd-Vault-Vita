// The Episodes page's JAV part (core/jav.c), only with cfg.jav on: which films there are to watch (Eporner, by the studios'
// labels) and what each one is (JAV Database), read on a thread of its own while the page is open, a page a film, each once, and
// kept in ux0:data/LWDV00001/jav_db.tsv (not of an Untraceable vault). They join the catalogue's shows as they come. Included in
// main.c, after shows.c, before episodes.c.
#define JAV_FILE DATA "/jav_db.tsv"
#define JAV_FORM 1
#define JAV_MOST 1200 // (known in all, those that aren't shown too)
#define JAV_FIRST 30  // (so many looked at before the page has them the first time)
#define JAV_DAYS 3
static pthread_mutex_t jvmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t jvcv = PTHREAD_COND_INITIALIZER;
static LvJav *javs; static int njavs, jav_day; // (the thread's)
static volatile int jav_on, jav_due, jav_flip;  // (1 there's a thread, -1 none's to be had; the lists are to be looked at; it's been switched on or off)
static char jav_ask[96];                        // (jvmx: what was searched for)
static char jav_hits[20][LV_JAV_CODE]; static volatile int njav_hits; static unsigned jav_hits_of; // (jvmx: what the sites found for it, and what for: the page's own search goes by names alone)

static int jav_at(const char *code) { for (int k = 0; k < njavs; k++) if (!strcmp(javs[k].code, code)) return k; return -1; }
static LvJav *jav_add(const char *code) {
  if (!javs && !(javs = malloc(JAV_MOST * sizeof *javs))) return NULL;
  if (njavs >= JAV_MOST) return NULL;
  LvJav *j = &javs[njavs++];
  memset(j, 0, sizeof *j);
  snprintf(j->code, sizeof j->code, "%s", code);
  j->rank = 20000;
  return j;
}
static char *jav_joined(const char *pack) { return cfg.jav && njavs ? lv_jav_join(pack, javs, njavs, show_today()) : NULL; } // (shows.c's cat_put: catmx held)
static void jav_load(void) {
  char *t = no_traces ? NULL : file_text(JAV_FILE);
  int form = 0, day = 0;
  if (t && sscanf(t, "%d %d", &day, &form) == 2 && form == JAV_FORM) {
    pthread_mutex_lock(&catmx);
    for (char *p = strchr(t, '\n'); p && njavs < JAV_MOST; p = strchr(p, '\n')) { LvJav j; if (lv_jav_unline(++p, &j) && jav_at(j.code) < 0) { LvJav *o = jav_add(j.code); if (o) *o = j; } }
    jav_day = day;
    pthread_mutex_unlock(&catmx);
  }
  free(t);
}
static void jav_save(void) {
  MemF f = {0};
  char l[1000];
  if (no_traces) return;
  mf_printf(&f, "%d %d\n", jav_day, JAV_FORM);
  for (int k = 0; k < njavs; k++) { lv_jav_line(&javs[k], l, sizeof l); mf_printf(&f, "%s\n", l); }
  file_save(JAV_FILE, &f);
}
static int jav_waits(void) { return worker_run && cfg.jav && !jav_flip && screen != S_VIDEOS; } // (a video's on, or another page: nothing's read beside it)
static int jav_still(void) { return worker_run && cfg.jav && !jav_flip; }
// The pages of these, three at a time; those that are known already aren't asked for. The page is given them now and then. How many were read
static int jav_pages(LvMany *m, const LvJavSeen *l, int n, int first, volatile int *cancel, int asked) {
  int k = 0, read = 0, shown = 0, failed = 0, given = 0;
  while (jav_still() && (k < n || lv_many_running(m)) && failed < 6) {
    if (!asked && jav_ask[0]) break; // (something's been searched for: that first)
    if (jav_waits() && !lv_many_running(m)) { sceKernelDelayThread(300 * 1000); continue; }
    while (k < n && lv_many_room(m) && !jav_waits()) {
      char u[200];
      if (njavs + lv_many_running(m) >= JAV_MOST) { k = n; break; }
      if (jav_at(l[k].code) < 0) { lv_jav_page_url(l[k].code, u, sizeof u); if (!lv_many_add(m, u, NULL, 2u << 20, cancel, (void *)&l[k])) break; }
      k++;
    }
    LvGot g;
    if (!lv_many_next(m, 200, &g)) continue;
    const LvJavSeen *s = g.tag;
    LvJav j = {.rank = (int)(s - l) < 20000 ? (int)(s - l) : 20000};
    if (g.st == 200 && g.b && !lv_jav_page_read((const char *)g.b, s->code, &j)) j.no = 2;
    if (g.st == 404) { snprintf(j.code, sizeof j.code, "%s", s->code); j.no = 2; }
    if (g.st == 200 || g.st == 404) {
      if (asked) j.rank = 20000 + (int)(s - l);
      pthread_mutex_lock(&catmx);
      LvJav *o = jav_at(s->code) < 0 ? jav_add(s->code) : NULL;
      if (o) *o = j;
      pthread_mutex_unlock(&catmx);
      read++; shown += !j.no; failed = 0;
    } else failed++;
    free(g.b);
    if (shown - given >= (!given ? first : given < 100 ? 60 : 120)) { given = shown; cat_put(); jav_save(); }
  }
  LvGot g;
  while (lv_many_running(m)) if (lv_many_next(m, 200, &g)) free(g.b);
  if (shown > given) cat_put();
  if (read) jav_save();
  LOG("jav: %d pages read, %d of them to be shown; %d known\n", read, shown, njavs);
  return read;
}
static int by_views(const void *a, const void *b) { const LvJavSeen *p = a, *q = b; return p->views != q->views ? (p->views < q->views) - (p->views > q->views) : strcmp(p->code, q->code); }
// Which there are: the most watched of every label, and the newest. How many, into l
static int jav_lists(LvMany *m, LvJavSeen *l, int most, volatile int *cancel) {
  int n = 0, k = 0, heard = 0;
  static int at[2 * LV_JAV_LABELS];
  while (jav_still() && (k < COUNT(at) || lv_many_running(m))) {
    while (k < COUNT(at) && lv_many_room(m)) { char u[900]; at[k] = k; lv_jav_films_url(LV_JAV_LABEL[k % LV_JAV_LABELS], k >= LV_JAV_LABELS, u, sizeof u); if (!lv_many_add(m, u, NULL, 2u << 20, cancel, &at[k])) break; k++; }
    LvGot g;
    if (!lv_many_next(m, 200, &g)) continue;
    static LvJavSeen some[120];
    const int c = g.st == 200 && g.b ? lv_jav_films_read((const char *)g.b, g.n, LV_JAV_LABEL[*(int *)g.tag % LV_JAV_LABELS], some, COUNT(some)) : -1;
    free(g.b);
    heard += c >= 0;
    for (int i = 0; i < c; i++) { int is = 0; while (is < n && strcmp(l[is].code, some[i].code)) is++; if (is == n) { if (n < most) l[n++] = some[i]; } else if (some[i].views > l[is].views) l[is].views = some[i].views; }
  }
  if (n) qsort(l, (size_t)n, sizeof *l, by_views);
  LOG("jav: %d lists read, %d films in them\n", heard, n);
  return heard < LV_JAV_LABELS ? -n : n; // (below 0: not all of them, soon again)
}
static void jav_search(LvHttp *h, LvMany *m, const char *words, volatile int *cancel) {
  static LvJavSeen l[60];
  char u[900], c[LV_JAV_CODE];
  uint8_t *b = NULL; size_t bn = 0; const char *err = NULL;
  int n = 0;
  if (lv_jav_never(words)) return;
  if (lv_jav_code(words, c)) { snprintf(l[n].code, sizeof l[n].code, "%s", c); l[n++].views = 0; }
  for (int k = 0; k < 2 && jav_still(); k++) { // (what can be watched right away, then all there is)
    if (k) lv_jav_find_url(words, u, sizeof u); else lv_jav_films_url(words, 0, u, sizeof u);
    static LvJavSeen some[20];
    const int st = lv_http_get(h, u, &b, &bn, 2u << 20, cancel, NULL, &err);
    const int c_ = st == 200 && b ? k ? lv_jav_find_read((const char *)b, some, COUNT(some)) : lv_jav_films_read((const char *)b, bn, NULL, some, COUNT(some)) : 0;
    free(b); b = NULL;
    for (int i = 0; i < c_ && n < COUNT(l); i++) { int is = 0; while (is < n && strcmp(l[is].code, some[i].code)) is++; if (is == n) l[n++] = some[i]; }
  }
  if (n) jav_pages(m, l, n, 4, cancel, 1);
  int hits = 0;
  pthread_mutex_lock(&jvmx);
  for (int k = 0; k < n && hits < COUNT(jav_hits); k++) { const int at = jav_at(l[k].code); if (at >= 0 && !javs[at].no) strcpy(jav_hits[hits++], l[k].code); }
  njav_hits = hits; jav_hits_of = vbh_hash(words);
  pthread_mutex_unlock(&jvmx);
  cat_put();
}
static void *jav_main(void *arg) {
  (void)arg;
  pin_to_core(2);
  static volatile int cancel;
  jav_load();
  LvHttp *h = lv_http_new();
  LvMany *m = lv_many_new(3);
  static LvJavSeen *seen;
  if (njavs) cat_put();
  while (h && m && worker_run) {
    char words[96];
    pthread_mutex_lock(&jvmx);
    while (worker_run && !jav_flip && !(cfg.jav && (jav_due || jav_ask[0]))) pthread_cond_wait(&jvcv, &jvmx);
    const int flip = jav_flip;
    jav_flip = 0;
    snprintf(words, sizeof words, "%s", jav_ask); jav_ask[0] = 0;
    if (!words[0] && !flip) jav_due = 0;
    pthread_mutex_unlock(&jvmx);
    if (!worker_run) break;
    if (flip) { cat_put(); if (!cfg.jav) continue; }
    if (words[0]) { jav_search(h, m, words, &cancel); continue; }
    const int today = show_today();
    if (njavs && abs(today - jav_day) < JAV_DAYS) continue;
    enum { SEEN = 2000 };
    if (!seen && !(seen = malloc(SEEN * sizeof *seen))) continue;
    int n = jav_lists(m, seen, SEEN, &cancel);
    const int all = n > 0;
    n = abs(n);
    if (!n) continue;
    pthread_mutex_lock(&catmx);
    for (int k = 0; k < njavs; k++) { int at = 0; while (at < n && strcmp(seen[at].code, javs[k].code)) at++; javs[k].rank = at < n ? at : javs[k].rank < 20000 ? 10000 + javs[k].rank % 10000 : javs[k].rank; }
    pthread_mutex_unlock(&catmx);
    jav_pages(m, seen, n, JAV_FIRST, &cancel, 0);
    int left = 0;
    for (int k = 0; k < n && njavs < JAV_MOST && !left; k++) left = jav_at(seen[k].code) < 0;
    if (all && !left) { jav_day = today; jav_save(); free(seen); seen = NULL; }
    else if (jav_still() && jav_ask[0]) jav_due = 1; // (broken off for a search: on with it after that)
  }
  if (h) lv_http_free(h);
  if (m) lv_many_free(m);
  return NULL;
}
static void jav_wake(int due) { // (the page is opened. due: the lists are looked at again, if they're old)
  static int waits;
  if (!(waits |= due) || jav_on <= 0 || !lock_now(&jvmx)) return;
  waits = 0; jav_due = 1;
  pthread_cond_broadcast(&jvcv);
  pthread_mutex_unlock(&jvmx);
}
static void jav_start(void) { // (each frame of the page: nothing, once it's there)
  static Threads th = {.what = jav_main, .kb = 256, .many = 1};
  if (cfg.jav && !jav_on) { jav_on = 1; threads_begin(&th); jav_wake(1); }
  if (jav_on > 0 && threads_none(&th)) jav_on = -1;
  jav_wake(0);
}
static void jav_set(int on) {
  if (cfg.jav == on) return;
  cfg.jav = on;
  cfg_save();
  if (jav_on > 0) { pthread_mutex_lock(&jvmx); jav_flip = 1; if (on) jav_due = 1; pthread_cond_broadcast(&jvcv); pthread_mutex_unlock(&jvmx); }
}
static void jav_look_for(const char *words) { // (searched for: the sites are asked too, what they have is on the page once it's here)
  if (!cfg.jav || !words[0] || !lock_now(&jvmx)) return;
  snprintf(jav_ask, sizeof jav_ask, "%s", words);
  njav_hits = 0;
  pthread_cond_broadcast(&jvcv);
  pthread_mutex_unlock(&jvmx);
}
