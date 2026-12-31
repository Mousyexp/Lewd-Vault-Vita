// The Episodes page's JAV part (core/jav.c), only with cfg.jav on: which films there are to watch (Eporner, by the studios'
// labels, and JAVGG's most watched and newest) and what each one is (JAV Database). Five hundred and more come with the app (decor/jav_start.tsv, tools/jav-start.sh: read
// and looked through as they would be here), so every row is full the first time it's seen. The rest are read on a thread of its own
// while nothing else is on its way, a page a film, each once, and kept in ux0:data/LWDV00001/jav_db.tsv (not of an Untraceable vault).
// They join the catalogue while its tab isn't looked at, behind those that are there: nothing on the page changes its place.
// Included in main.c, after shows.c, before episodes.c.
#define JAV_FILE DATA "/jav_db.tsv"
#define JAV_OWN "app0:decor/jav_start.tsv"
#define JAV_FORM 2
#define JAV_MOST 1800 // (known in all, those that aren't shown too)
#define JAV_SOME 240  // (so many that can be shown are looked for while its tab isn't open; the rest once somebody's in there)
#define JAV_FRESH 40  // (and so many new ones besides, each time the lists are looked at)
#define JAV_FIRST 6   // (so many that can be shown before the page has them the first time: a few seconds)
#define JAV_START 60  // (so many looked at of the best known labels' most watched, before every label's asked for its list)
#define JAV_DAYS 3
#define JAV_LATE LV_JAV_LATE // (the rank of one that came since the app was started, and up: behind all that were there)
static pthread_mutex_t jvmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t jvcv = PTHREAD_COND_INITIALIZER;
static LvJav *javs; static int njavs, jav_day, jav_all; // (the thread's. all: there's no more to be read of what the lists had that day)
static volatile int jav_st, jav_seen_n, jav_good; // (what the page says while it has none: 0 nothing yet, 1 being looked for, 2 those that say which there are didn't answer, 3 JAV Database didn't; how many were looked at, and how many of them can be shown)
static volatile int jav_tab;                     // (its tab's the one that's open: the page says so in every frame)
static volatile int jav_new;                     // (more are known than the page has: it's given them once its tab isn't looked at)
static volatile int jav_on, jav_due, jav_flip;  // (1 there's a thread, -1 none's to be had; the lists are to be looked at; it's been switched on or off)
static char jav_ask[96];                        // (jvmx: what was searched for)
static char jav_hits[20][LV_JAV_CODE]; static volatile int njav_hits; static unsigned jav_hits_of; // (jvmx: what the sites found for it, and what for: the page's own search goes by names alone)

static short jav_slot[4096]; // (where each is, 1 and up, by its code: nobody's ever taken out)
static unsigned jav_hash(const char *c) { unsigned h = 2166136261u; for (; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u; return h ^ h >> 15; }
static int jav_at(const char *code) {
  for (unsigned s = jav_hash(code); ; s++) { const int k = jav_slot[s % COUNT(jav_slot)] - 1; if (k < 0 || !strcmp(javs[k].code, code)) return k; }
}
static LvJav *jav_add(const char *code) {
  if (!javs && !(javs = malloc(JAV_MOST * sizeof *javs))) return NULL;
  if (njavs >= JAV_MOST) return NULL;
  LvJav *j = &javs[njavs++];
  memset(j, 0, sizeof *j);
  snprintf(j->code, sizeof j->code, "%s", code);
  j->rank = JAV_LATE;
  unsigned s = jav_hash(j->code);
  while (jav_slot[s % COUNT(jav_slot)]) s++;
  jav_slot[s % COUNT(jav_slot)] = (short)njavs;
  return j;
}
static char *jav_joined(const char *pack) { return cfg.jav && njavs ? lv_jav_join(pack, javs, njavs, show_today()) : NULL; } // (shows.c's cat_put: catmx held)
// (what's kept of them joins the catalogue as that's read, in one go: by shows.c's thread before it says that the catalogue's
//  there, or by its own once that's been said, when it's been switched on since)
static int jav_read;
static void jav_load(void) {
  if (jav_read) return;
  jav_read = 1;
  for (int own = no_traces != 0; own < 2; own++) { // (what was read here, then what comes with the app)
    char *t = file_text(own ? JAV_OWN : JAV_FILE);
    int form = 0, day = 0, all = 1;
    if (t && sscanf(t, "%d %d %d", &day, &form, &all) >= 2 && (form == JAV_FORM || form == 1)) { // (1: the ranks were places in the lists)
      pthread_mutex_lock(&catmx);
      for (char *p = strchr(t, '\n'); p && njavs < JAV_MOST; p = strchr(p, '\n')) { LvJav j; if (lv_jav_unline(++p, &j) && jav_at(j.code) < 0) { LvJav *o = jav_add(j.code); if (o) *o = j; if (o && form == 1) o->rank = o->next = j.rank < 1600 ? j.rank * LV_JAV_STEP : JAV_LATE - 1; } }
      if (!own || !jav_day) { jav_day = day; jav_all = all; }
      pthread_mutex_unlock(&catmx);
    }
    free(t);
  }
  for (int k = 0; k < njavs; k++) jav_good += !javs[k].no;
  LOG("jav: %d known at the start, %d of them to be shown\n", njavs, jav_good);
}
static void jav_save(void) {
  MemF f = {0};
  char l[1000];
  if (no_traces) return;
  mf_printf(&f, "%d %d %d\n", jav_day, JAV_FORM, jav_all);
  for (int k = 0; k < njavs; k++) { lv_jav_line(&javs[k], l, sizeof l); mf_printf(&f, "%s\n", l); }
  file_save(JAV_FILE, &f);
}
// (a video's on, or another page: nothing's read beside it. And nothing beside what's looked at: the pictures come first, all of
//  them, then a while of nothing on its way. Only with hardly any known yet, and its tab open, is it what's looked at itself, one
//  page at a time then if pictures are still coming; and those few go on on the Browser's quiet pages)
static int jav_waits(int on_way) { // (on_way: so many of its own already)
  const int s = screen, few = jav_good < 24;
  if (!worker_run || !cfg.jav || jav_flip) return 0;
  if (s != S_VIDEOS && !(few && (s == S_WEB || s == S_SETTINGS))) return 1;
  const unsigned quiet = np_quiet();
  if (few && s == S_VIDEOS && jav_tab) return quiet < 200 && on_way > 0;
  return on_way > 0 || quiet < 1000;
}
// (the page has them joined into it: not while its pictures are coming, nor while they're looked at, but for the first ones there are)
static int jav_joins(int first) { return first || (!jav_tab && np_quiet() > 1000); }
static int jav_enough(int read) { return jav_good >= JAV_SOME && read >= JAV_FRESH && !(screen == S_VIDEOS && jav_tab); }
static int jav_still(void) { return worker_run && cfg.jav && !jav_flip; }
// The pages of these, three at a time at most (jav_waits); those that are known already aren't asked for. The page is given them now and then. How many were read
static int jav_pages(LvMany *m, const LvJavSeen *l, int n, int first, volatile int *cancel, int asked) {
  int k = 0, read = 0, shown = 0, failed = 0, given = 0;
  while (jav_still() && (k < n || lv_many_running(m)) && failed < 6) {
    if (!asked && jav_ask[0]) break; // (something's been searched for: that first)
    if (!asked && jav_enough(read) && !lv_many_running(m)) break;
    if (!asked && jav_waits(0) && !lv_many_running(m)) { sceKernelDelayThread(100 * 1000); continue; }
    while (k < n && lv_many_room(m) && (asked || (!jav_waits(lv_many_running(m)) && !jav_enough(read + lv_many_running(m))))) {
      char u[200];
      if (njavs + lv_many_running(m) >= JAV_MOST) { k = n; break; }
      if (jav_at(l[k].code) < 0) { lv_jav_page_url(l[k].code, u, sizeof u); if (!lv_many_add(m, u, NULL, 2u << 20, cancel, (void *)&l[k])) break; }
      k++;
    }
    LvGot g;
    if (!lv_many_next(m, 200, &g)) continue;
    const LvJavSeen *s = g.tag;
    LvJav j = {.rank = 0};
    if (g.st == 200 && g.b && !lv_jav_page_read((const char *)g.b, s->code, &j)) j.no = 2;
    if (g.st == 404) { snprintf(j.code, sizeof j.code, "%s", s->code); j.no = 2; }
    if (g.st == 200 || g.st == 404) {
      // (behind all there are, for now; from the next start on where it belongs. The first few of all: right there)
      j.next = asked ? JAV_LATE - 1 : lv_jav_place(l, (int)(s - l), javs, njavs);
      j.rank = jav_good < 24 && !asked ? j.next : JAV_LATE + njavs;
      pthread_mutex_lock(&catmx);
      LvJav *o = jav_at(s->code) < 0 ? jav_add(s->code) : NULL;
      if (o) *o = j;
      pthread_mutex_unlock(&catmx);
      read++; shown += !j.no; failed = 0; jav_seen_n++; jav_good += !j.no;
    } else failed++;
    free(g.b);
    if (shown - given >= (!given ? first : given < 24 ? 9 : given < 100 ? 40 : 120) && (asked || jav_joins(jav_good < 24))) { given = shown; cat_put(); jav_save(); }
  }
  LvGot g;
  while (lv_many_running(m)) if (lv_many_next(m, 200, &g)) free(g.b);
  if (shown > given) { if (asked || jav_joins(jav_good < 24)) cat_put(); else jav_new = 1; }
  if (read) jav_save();
  LOG("jav: %d pages read, %d of them to be shown; %d known\n", read, shown, njavs);
  return read;
}
static int by_views(const void *a, const void *b) { const LvJavSeen *p = a, *q = b; return p->views != q->views ? (p->views < q->views) - (p->views > q->views) : strcmp(p->code, q->code); }
// Which there are: the most watched of every label, and the newest. How many, into l
static int jav_lists(LvMany *m, LvJavSeen *l, int most, int lists, volatile int *cancel) { // (lists: so many of them. The labels' most watched come first)
  int n = 0, k = 0, heard = 0;
  static int at[2 * LV_JAV_LABELS + LV_JAVGG_LISTS];
  while (jav_still() && (k < lists || lv_many_running(m))) {
    if (jav_waits(0) && !lv_many_running(m)) { sceKernelDelayThread(100 * 1000); continue; }
    while (k < lists && lv_many_room(m) && !jav_waits(lv_many_running(m))) { char u[900]; at[k] = k; if (k >= 2 * LV_JAV_LABELS) lv_javgg_list_url(k - 2 * LV_JAV_LABELS, u, sizeof u); else lv_jav_films_url(LV_JAV_LABEL[k % LV_JAV_LABELS], k >= LV_JAV_LABELS, u, sizeof u); if (!lv_many_add(m, u, NULL, 2u << 20, cancel, &at[k])) break; k++; }
    LvGot g;
    if (!lv_many_next(m, 200, &g)) continue;
    static LvJavSeen some[120];
    const int gg = *(int *)g.tag >= 2 * LV_JAV_LABELS;
    const int c = g.st != 200 || !g.b ? -1 : gg ? lv_javgg_list_read((const char *)g.b, some, COUNT(some)) : lv_jav_films_read((const char *)g.b, g.n, LV_JAV_LABEL[*(int *)g.tag % LV_JAV_LABELS], some, COUNT(some));
    free(g.b);
    heard += c >= 0 && !gg;
    for (int i = 0; gg && i < c; i++) some[i].views = -1 - i - 1000 * (*(int *)g.tag - 2 * LV_JAV_LABELS); // (in the order it has them: how often they're watched it doesn't say)
    for (int i = 0; i < c; i++) { int is = 0; while (is < n && strcmp(l[is].code, some[i].code)) is++; if (is == n) { if (n < most) l[n++] = some[i]; } else if (some[i].views > l[is].views) l[is].views = some[i].views; }
  }
  if (n) qsort(l, (size_t)n, sizeof *l, by_views);
  // (JAVGG's, most of them out for a few weeks: one after every three of the others, not behind them all)
  int own = 0;
  while (own < n && l[own].views >= 0) own++;
  LvJavSeen *const was = own && own < n ? malloc((size_t)n * sizeof *was) : NULL;
  if (was) {
    memcpy(was, l, (size_t)n * sizeof *was);
    for (int i = 0, a = 0, b = own; i < n; i++) l[i] = b < n && (i % 4 == 3 || a >= own) ? was[b++] : was[a++];
    free(was);
  }
  LOG("jav: %d lists read, %d films in them\n", heard, n);
  return heard < (lists < LV_JAV_LABELS ? lists : LV_JAV_LABELS) ? -n : n; // (below 0: not all of them, soon again)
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
// The posters its page's rows begin with, onto the card while nothing else is on its way: there at once when it's opened. Which those
// are is worked out as the page does it (ep_build): the most watched, the newest, and of each kind the first that no row above has
#define JAV_ROW 14 // (episodes.c's ER_SHOW)
static const LvJav *jav_by;
static int jav_by_rank(const void *a, const void *b) { const LvJav *p = &jav_by[*(const short *)a], *q = &jav_by[*(const short *)b]; return p->rank != q->rank ? p->rank - q->rank : q->date - p->date; }
static int jav_by_day(const void *a, const void *b) { const LvJav *p = &jav_by[*(const short *)a], *q = &jav_by[*(const short *)b]; return (p->rank >= JAV_LATE) != (q->rank >= JAV_LATE) || p->date == q->date ? p->rank - q->rank : q->date - p->date; }
static void jav_covers(LvMany *m, volatile int *cancel) {
  static int done;
  enum { MOST = (2 + LV_JSECTS) * JAV_ROW };
  if (done || no_traces || !njavs) return;
  short *by = malloc((size_t)njavs * sizeof *by), want[MOST];
  char *had = calloc((size_t)njavs, 1);
  int n = 0, nw = 0, k = 0, got = 0, there = 0, failed = 0;
  for (int i = 0; by && i < njavs; i++) if (!javs[i].no && javs[i].cover[0]) by[n++] = (short)i;
  jav_by = javs;
  for (int row = 0; by && had && row < 2 + LV_JSECTS; row++) {
    const char *const kind = row > 1 ? LV_JSECT[row - 2].tag + sizeof LV_JAV_ALL + 1 : ""; // ("JAV: Nurse")
    const size_t l = strlen(kind);
    if (row != 2) qsort(by, (size_t)n, sizeof *by, row == 1 ? jav_by_day : jav_by_rank);
    for (int i = 0, in_ = 0; i < n && in_ < JAV_ROW; i++) {
      int is = row < 2;
      for (const char *g = javs[by[i]].genres; !is && *g; g += strcspn(g, "|"), g += *g == '|') is = !strncmp(g, kind, l) && (!g[l] || g[l] == '|');
      if (!is || (row > 1 && had[by[i]])) continue;
      if (!had[by[i]]) { had[by[i]] = 1; want[nw++] = by[i]; }
      in_++;
    }
    if (row == 1) qsort(by, (size_t)n, sizeof *by, jav_by_rank);
  }
  free(by); free(had);
  while (jav_still() && !jav_ask[0] && (k < nw || lv_many_running(m)) && failed < 6) {
    const int waits = screen != S_VIDEOS || np_quiet() < 600; // (whatever's looked at first)
    if (waits && !lv_many_running(m)) { sceKernelDelayThread(100 * 1000); continue; }
    while (k < nw && !waits && lv_many_room(m)) {
      char u[200], p[200]; SceIoStat st;
      lv_jav_cover(javs[want[k]].cover, 160, u, sizeof u); pv_path(u, p, sizeof p);
      if (sceIoGetstat(p, &st) >= 0) there++; else if (!lv_many_add(m, u, NULL, 256u << 10, cancel, &want[k])) break;
      k++;
    }
    LvGot g;
    if (!lv_many_next(m, 200, &g)) continue;
    if (g.st == 200 && g.b && g.tag) { char u[200]; lv_jav_cover(javs[*(const short *)g.tag].cover, 160, u, sizeof u); pv_cache_put(u, g.b, g.n); got++; failed = 0; } else failed++;
    free(g.b);
  }
  LvGot g;
  while (lv_many_running(m)) if (lv_many_next(m, 200, &g)) free(g.b);
  done = k >= nw;
  LOG("jav: %d posters fetched ahead, %d were here, of %d\n", got, there, nw);
}
static void *jav_main(void *arg) {
  (void)arg;
  pin_to_core(2);
  static volatile int cancel;
  for (int k = 0; k < 200 && worker_run && !cat_state; k++) sceKernelDelayThread(100 * 1000); // (the catalogue first)
  if (!jav_read) { jav_load(); if (njavs) cat_put(); }
  LvHttp *h = lv_http_new();
  LvMany *m = lv_many_new(3);
  static LvJavSeen *seen; int nseen = 0, seen_all = 0, seen_day = 0;
  while (h && m && worker_run) {
    char words[96];
    pthread_mutex_lock(&jvmx);
    while (worker_run && !jav_flip && !(cfg.jav && (jav_due || jav_ask[0] || (jav_new && !jav_tab)))) pthread_cond_wait(&jvcv, &jvmx);
    const int flip = jav_flip;
    jav_flip = 0;
    snprintf(words, sizeof words, "%s", jav_ask); jav_ask[0] = 0;
    if (!words[0] && !flip) jav_due = 0;
    pthread_mutex_unlock(&jvmx);
    if (!worker_run) break;
    if (flip) { cat_put(); if (!cfg.jav) continue; }
    if (words[0]) { jav_search(h, m, words, &cancel); continue; }
    if (jav_new && !jav_tab) { jav_new = 0; cat_put(); }
    if (njavs) { jav_covers(m, &cancel); if (jav_ask[0]) { jav_due = 1; continue; } }
    const int today = show_today();
    if (njavs && abs(today - jav_day) < JAV_DAYS && (jav_all || !(screen == S_VIDEOS && jav_tab))) continue;
    enum { SEEN = 2000 };
    if (!seen && !(seen = malloc(SEEN * sizeof *seen))) continue;
    if (jav_good < 24) { // (none yet, or hardly any: a few lists alone, and the first films of them right away)
      jav_st = 1; nseen = 0;
      const int few = abs(jav_lists(m, seen, SEEN, 3, &cancel));
      if (!few) { if (jav_still()) jav_st = 2; continue; }
      const int had = jav_good;
      if (!jav_pages(m, seen, few < JAV_START ? few : JAV_START, JAV_FIRST, &cancel, 0) && !had && jav_still() && !jav_ask[0]) { jav_st = 3; continue; }
      if (!jav_still() || jav_ask[0]) { jav_due = 1; continue; }
    }
    if (!nseen || seen_day != today) { // (else they were read a moment ago, before the tab was opened)
      const int n = jav_lists(m, seen, SEEN, 2 * LV_JAV_LABELS + LV_JAVGG_LISTS, &cancel);
      seen_all = n > 0; nseen = abs(n); seen_day = seen_all ? today : 0;
      if (!nseen) { if (!jav_good && jav_still()) jav_st = 2; continue; }
    }
    jav_pages(m, seen, nseen, JAV_FIRST, &cancel, 0);
    int left = 0;
    for (int k = 0; k < nseen && njavs < JAV_MOST && !left; k++) left = jav_at(seen[k].code) < 0;
    if (seen_all && (!left || !(screen == S_VIDEOS && jav_tab))) { jav_day = today; jav_all = !left; jav_save(); if (!left) { free(seen); seen = NULL; nseen = 0; } }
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
// (couldn't be had: asked again now, or by itself a little later, ever later)
static void jav_again(int now) {
  static unsigned at; static int goes;
  if (jav_st < 2) { at = 0; if (jav_good) goes = 0; return; }
  if (!at) at = now_at();
  if (!now && (int)(now_at() - at) < 60 * (goes < 4 ? 5 << goes : 60)) return;
  at = 0; goes = now ? 0 : goes + 1; jav_st = 1;
  jav_wake(1);
}
static void jav_start(void) { // (each frame of the page: nothing, once it's there)
  static int was;
  if (jav_tab != was) { was = jav_tab; if (was || jav_new) jav_wake(1); } // (its tab's opened: on with those that were left for then. Left: what's come meanwhile joins the page)
  static Threads th = {.what = jav_main, .kb = 256, .many = 1};
  if (cfg.jav && !jav_on) { jav_on = 1; threads_begin(&th); jav_wake(1); }
  if (jav_on > 0 && threads_none(&th)) jav_on = -1;
  jav_wake(0);
  jav_again(0);
}
static void jav_set(int on) {
  if (cfg.jav == on) return;
  cfg.jav = on;
  cfg_save();
  if (on) { jav_st = 1; jav_start(); say("JAV is on: its tab is beside Home, on the Episodes page"); }
  if (jav_on > 0) { pthread_mutex_lock(&jvmx); jav_flip = 1; if (on) jav_due = 1; pthread_cond_broadcast(&jvcv); pthread_mutex_unlock(&jvmx); }
}
static void jav_look_for(const char *words) { // (searched for: the sites are asked too, what they have is on the page once it's here)
  if (!cfg.jav || !words[0] || !lock_now(&jvmx)) return;
  snprintf(jav_ask, sizeof jav_ask, "%s", words);
  njav_hits = 0;
  pthread_cond_broadcast(&jvcv);
  pthread_mutex_unlock(&jvmx);
}
