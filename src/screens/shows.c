// The shows of the Episodes page (core/shows.c): hentaidb.xyz's whole catalogue, fetched once a week and kept in
// ux0:data/LWDV00001/shows_db.tsv; and what AniList, or HentaiMama, says of the ones that are looked at (a wide banner,
// a score, the story), asked for on this thread, several in one question, and kept in shows.tsv. Neither is kept for an
// Untraceable vault. Only a show's name is sent. Included in main.c, before episodes.c, whose page they're for.

#define SHOWS_MAX 768 // (in one session; one's never let go of: the cards know them by their place here)
#define SHOWS_KEEP 500 // (on the card, the last ones)
typedef struct { char key[96]; volatile int state; int day, tries, nobanner; LvShow s; } Show; // (state: 0 to ask for, 1 asked, 2 known (s.id 0: nobody has it), 3 couldn't be asked)
static pthread_mutex_t shmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t shcv = PTHREAD_COND_INITIALIZER;
static Show *shows[SHOWS_MAX];
static volatile int nshows, shows_read, shows_on; // (shows_read: what was kept is in)
static volatile int cat_due = 1;                  // (the catalogue's to be looked at)
static volatile int shows_ver;                    // (one more with each answer, once it's there: the cards look again)
static void shows_news(void) { flag_set(shows_ver, shows_ver + 1); } // (shmx held)

static int show_find(const char *key) { for (int k = 0, n = flag_get(nshows); k < n; k++) if (!strcmp(shows[k]->key, key)) return k; return -1; }
static int show_add(const char *key) { // (shmx held)
  Show *s = nshows < SHOWS_MAX && strlen(key) < sizeof s->key ? calloc(1, sizeof *s) : NULL;
  if (!s) return -1;
  strcpy(s->key, key);
  const int k = nshows;
  shows[k] = s;
  flag_set(nshows, k + 1);
  return k;
}
static void shows_wake(void) { // (the page is back on screen: those that couldn't be asked for have another go)
  pthread_mutex_lock(&shmx);
  for (int k = 0; k < nshows; k++) if (shows[k]->state == 3) { shows[k]->tries = 0; shows[k]->state = 0; }
  cat_due = 1;
  pthread_cond_broadcast(&shcv);
  pthread_mutex_unlock(&shmx);
}
// What's known of the i-th, or NULL
static const LvShow *show_at(int i) { return i >= 0 && i < nshows && !cfg.noshows && flag_get(shows[i]->state) == 2 && shows[i]->s.id > 0 ? &shows[i]->s : NULL; }
static int show_never(int i) { return i >= 0 && i < nshows && flag_get(shows[i]->state) == 2 && shows[i]->s.id == LV_SHOW_NEVER; } // (a never-shown word among its tags)
static int show_told(int i) { return i >= 0 && i < nshows && flag_get(shows[i]->state) >= 2; } // (known, or not to be asked for just now)
static const char *show_banner(int i) { const LvShow *s = show_at(i); return s && s->banner[0] && !shows[i]->nobanner ? s->banner : NULL; }

// (the setting turned over: the cards look again)
static void shows_changed(void) { pthread_mutex_lock(&shmx); shows_news(); pthread_cond_broadcast(&shcv); pthread_mutex_unlock(&shmx); }

static int show_today(void) { return (int)(time(NULL) / 86400); }
static void shows_load(void) {
  char *t = no_traces ? NULL : file_text(DATA "/shows.tsv");
  const int today = show_today();
  Lines l = {t, t};
  char ln[2200], key[96];
  LvShow s; int day;
  pthread_mutex_lock(&shmx);
  while (nshows < SHOWS_KEEP && line_next(&l, ln, sizeof ln)) {
    if (!lv_show_unline(ln, key, sizeof key, &s, &day) || show_find(key) >= 0) continue;
    if (!s.id && abs(today - day) > 14) continue; // (nobody had it two weeks ago: asked again)
    const int k = show_add(key);
    if (k >= 0) { shows[k]->s = s; shows[k]->day = day; shows[k]->state = 2; }
  }
  flag_set(shows_read, 1);
  shows_news();
  pthread_mutex_unlock(&shmx);
  lines_end(&l);
}
static void shows_save(void) {
  if (no_traces) return;
  MemF f = {0};
  char ln[2200];
  pthread_mutex_lock(&shmx);
  int n = 0;
  for (int k = 0; k < nshows; k++) n += shows[k]->state == 2 && shows[k]->day > 0;
  for (int k = 0; k < nshows; k++) {
    if (shows[k]->state != 2 || shows[k]->day <= 0 || n-- > SHOWS_KEEP) continue;
    lv_show_line(ln, sizeof ln, shows[k]->key, &shows[k]->s, shows[k]->day);
    mf_printf(&f, "%s", ln);
  }
  pthread_mutex_unlock(&shmx);
  file_save(DATA "/shows.tsv", &f);
}
// The catalogue, made small: kept in shows_db.tsv (its day, then how it's written, in the first line), fetched anew
// after a week. What's here is on the page at once; a newer one is, once the page is opened again
#define CAT_FORM 3
static struct { char *pack; LvCatShow *l; int n; LvCatTags tags; } cat_ready; // (shmx: for the page to take)
static volatile int cat_state; // (0 looked for, 1 one's been handed over, 2 there's none here and none to be had just now)
static int cat_day;
static void cat_give(char *pack) { // (pack's the page's from here on)
  LvCatShow *l = NULL; LvCatTags t = {0};
  const int n = pack ? lv_cat_split(pack, &l, &t) : 0;
  if (!n) { free(l); free(pack); lv_cat_tags_free(&t); return; }
  pthread_mutex_lock(&shmx);
  free(cat_ready.pack); free(cat_ready.l); lv_cat_tags_free(&cat_ready.tags);
  cat_ready.pack = pack; cat_ready.l = l; cat_ready.n = n; cat_ready.tags = t;
  cat_state = 1;
  pthread_mutex_unlock(&shmx);
}
// (the page's: one that's ready, its own from now on: how many it has, or 0)
static int shows_cat_take(char **pack, LvCatShow **l, LvCatTags *t) {
  if (!cat_ready.n || !lock_now(&shmx)) return 0;
  const int n = cat_ready.n;
  *pack = cat_ready.pack; *l = cat_ready.l; *t = cat_ready.tags;
  memset(&cat_ready, 0, sizeof cat_ready);
  pthread_mutex_unlock(&shmx);
  return n;
}
static void cat_look(LvHttp *h) {
  static int read;
  const int today = show_today();
  if (!read && !no_traces) {
    char *t = file_text(DATA "/shows_db.tsv");
    int day = 0, form = 0;
    char *e = t ? strchr(t, '\n') : NULL;
    if (e && sscanf(t, "%d %d", &day, &form) == 2 && form == CAT_FORM) { memmove(t, e + 1, strlen(e + 1) + 1); cat_give(t); if (cat_state == 1) cat_day = day; } // (another form: an older app's)
    else free(t);
  }
  read = 1;
  if (cat_state == 1 && abs(today - cat_day) < 7) return;
  uint8_t *b = NULL; size_t bn = 0; const char *err = NULL;
  char u[200], *p = NULL; int n = 0;
  snprintf(u, sizeof u, "%s/", LV_HDB);
  int st = lv_http_get(h, u, &b, &bn, 2u << 20, NULL, NULL, &err);
  const int there = st == 200 && b && !lv_hdb_cat((const char *)b, u, sizeof u);
  free(b); b = NULL;
  if (there) { st = lv_http_get(h, u, &b, &bn, 4u << 20, NULL, NULL, &err); if (st == 200 && b) p = lv_hdb_pack((const char *)b, &n); free(b); }
  LOG("shows: hentaidb's catalogue -> %d, %d series\n", st, n);
  if (!p) { if (cat_state != 1) cat_state = 2; return; } // (the one that's here does)
  cat_day = today;
  if (!no_traces) {
    MemF f = {0};
    mf_printf(&f, "%d %d\n", today, CAT_FORM);
    for (const char *c = p; *c; ) { const char *e = strchr(c, '\n'); const int l = e ? (int)(e + 1 - c) : (int)strlen(c); mf_printf(&f, "%.*s", l, c); c += l; }
    file_save(DATA "/shows_db.tsv", &f);
  }
  cat_give(p);
}
static int shows_wanted(int *which, int most) { // (shmx held)
  int n = 0;
  if (screen != S_VIDEOS || cfg.noshows) return 0;
  for (int k = nshows - 1; k >= 0 && n < most; k--) if (shows[k]->state == 0) which[n++] = k; // (the last come first: what's looked at)
  return n;
}
static void *shows_main(void *arg) {
  (void)arg;
  pin_to_core(2);
  shows_load();
  LvHttp *h = lv_http_new();
  if (h) { cat_due = 0; cat_look(h); }
  static const char *const HEAD[] = {"Content-Type: application/json", "Accept: application/json", NULL};
  uint64_t ani_after = 0; // (the first of them isn't answering: not asked again before then)
  int fresh_n = 0;
  while (h && worker_run) {
    int w[LV_SHOWS_AT_ONCE], n = 0;
    char keys[LV_SHOWS_AT_ONCE][96]; const char *kp[LV_SHOWS_AT_ONCE];
    pthread_mutex_lock(&shmx);
    while (worker_run && !(n = shows_wanted(w, LV_SHOWS_AT_ONCE))) {
      if (cat_due) { cat_due = 0; pthread_mutex_unlock(&shmx); cat_look(h); pthread_mutex_lock(&shmx); continue; }
      if (fresh_n) { fresh_n = 0; pthread_mutex_unlock(&shmx); shows_save(); pthread_mutex_lock(&shmx); continue; }
      pthread_cond_wait(&shcv, &shmx);
    }
    for (int k = 0; worker_run && k < n; k++) { shows[w[k]]->state = 1; strcpy(keys[k], shows[w[k]]->key); kp[k] = keys[k]; }
    pthread_mutex_unlock(&shmx);
    if (!worker_run) break;
    LvShow got[LV_SHOWS_AT_ONCE];
    int known[LV_SHOWS_AT_ONCE] = {0}, asked[LV_SHOWS_AT_ONCE] = {0}, down = 0; // (known: one has it, or both have answered)
    memset(got, 0, sizeof got);
    uint8_t *b = NULL; size_t bn = 0; const char *err = NULL;
    if (sceKernelGetProcessTimeWide() >= ani_after) {
      char ask[2048];
      const LvReq rq = {.method = "POST", .headers = HEAD, .body = ask, .body_len = lv_anilist_ask(ask, sizeof ask, kp, n)};
      const int st = rq.body_len ? lv_http_req(h, LV_ANILIST, &rq, &b, &bn, 1u << 20, NULL, &err) : -1;
      const int ok = st == 200 && b && !lv_anilist_read((const char *)b, bn, kp, n, got);
      LOG("shows: %d asked of AniList -> %d, %s\n", n, st, ok ? "read" : err ? err : "not read");
      free(b); b = NULL;
      for (int k = 0; k < n; k++) { asked[k] = 1; if (got[k].id && ok) known[k] = 1; }
      if (!ok) { memset(got, 0, sizeof got); down = st < 0; if (st >= 0) ani_after = sceKernelGetProcessTimeWide() + (st == 429 ? 60 : 600) * 1000000ull; }
    }
    // (those it hasn't got: HentaiMama, a show at a time)
    for (int k = 0; k < n && worker_run && !down && screen == S_VIDEOS; k++) {
      if (got[k].id) continue;
      char u[400];
      lv_hmama_show_url(u, sizeof u, keys[k]);
      const int st = lv_http_get(h, u, &b, &bn, 1u << 20, NULL, NULL, &err);
      const int ok = st == 200 && b && !lv_hmama_show_read((const char *)b, keys[k], &got[k]);
      asked[k] = 1;
      LOG("shows: \"%s\" asked of HentaiMama -> %d, %s\n", keys[k], st, ok ? got[k].id ? got[k].title : "nobody's" : "not read");
      free(b); b = NULL;
      if (ok) known[k] = 1; else { memset(&got[k], 0, sizeof got[k]); if (st < 0) down = 1; }
      sceKernelDelayThread(300 * 1000); // (gently)
    }
    const int today = show_today();
    pthread_mutex_lock(&shmx);
    for (int k = 0; k < n; k++) {
      Show *s = shows[w[k]];
      if (known[k]) { s->s = got[k]; s->day = today; flag_set(s->state, 2); fresh_n++; }
      else s->state = (s->tries += asked[k]) < 3 ? 0 : 3; // (no way through: a few times, then without)
    }
    shows_news();
    pthread_mutex_unlock(&shmx);
    for (int k = 0; k < 50 && down && worker_run; k++) sceKernelDelayThread(100 * 1000);
  }
  if (h) lv_http_free(h);
  return NULL;
}
static void shows_start(void) {
  if (!shows_on) {
    pthread_t t; pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 256 * 1024);
    shows_on = pthread_create(&t, &at, shows_main, NULL) == 0 ? 1 : -1; // (no thread to be had: no page)
    pthread_attr_destroy(&at);
    if (shows_on < 0) cat_state = 2;
  }
}
// The place of a show here: asked for if it's new. -1: none; -2: not known yet, to be looked for again. The drawing thread's; it never waits
static int show_of(const char *key) {
  if (!flag_get(shows_read)) return shows_on > 0 ? -2 : -1;
  int k = show_find(key);
  if (k < 0 && !lock_now(&shmx)) return -2;
  if (k < 0) { k = show_add(key); pthread_cond_broadcast(&shcv); pthread_mutex_unlock(&shmx); }
  return k;
}
