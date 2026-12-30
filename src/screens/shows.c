// The shows of the Episodes page (core/shows.c): hentaidb.xyz's whole catalogue, fetched once a week and kept in
// ux0:data/LWDV00001/shows_db.tsv; and what AniList, or HentaiMama, says of the ones that are looked at (a wide banner,
// a score, the story), asked for on this thread, several in one question, and kept in shows2.tsv. A wide picture or a cover
// they lack comes from hstream.moe, HentaiOcean, HentaiWorld, HentaiPlay, HentaiMama, or, for the older ones above all, Hentai Moon or
// HentaiSea (a thread of its own, show_pics2.tsv). None of it is kept for an
// Untraceable vault. Only a show's name is sent. Included in main.c, before episodes.c, whose page they're for.

#define SHOWS_MAX 768 // (in one session; one's never let go of: the cards know them by their place here)
#define SHOWS_KEEP 500 // (on the card, the last ones)
#define SHOWS_FILE DATA "/shows2.tsv"
// (state: 0 to ask for, 1 asked, 2 known (s.id 0: nobody has it), 3 couldn't be asked. p: its pictures from elsewhere;
//  pst: 0 to be looked for, 1 it isn't there by this name, its others are waited for, 2 known; want: when its pictures were
//  first wanted, 0 they weren't. pick: whose wide picture it has, 1 AniList's, 2 another's; bad: those that couldn't be had)
typedef struct { char key[96], slug[96]; volatile int state; int day, tries; LvShow s; LvShowPics p; volatile int pst, want; int pday, ptries; signed char pick, bad; } Show;
static pthread_mutex_t shmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t shcv = PTHREAD_COND_INITIALIZER;
static Show *shows[SHOWS_MAX];
static volatile int nshows, shows_read, shows_on; // (shows_read: what was kept is in)
static volatile int cat_due = 1;                  // (the catalogue's to be looked at)
static volatile int shows_open;                   // (Episodes has been opened: before that its threads only read what's kept on the card, nobody goes online)
static volatile int shows_ver;                    // (one more with each answer, once it's there: the cards look again)
static void shows_news(void) { flag_set(shows_ver, shows_ver + 1); pthread_cond_broadcast(&shcv); } // (shmx held)
static volatile int pics_on, pics_due = 1; // (the pictures' own thread: 1 there is one, -1 there's none to be had; the sites' lists are to be looked at)

static unsigned show_hash[SHOWS_MAX]; // (each one's key, hashed, side by side: the keys themselves lie all over the memory, and the page's first frame asks for some two hundred)
static unsigned vbh_hash(const char *key); // (vbrowse.c)
static int show_find(const char *key) {
  const unsigned h = vbh_hash(key);
  for (int k = 0, n = flag_get(nshows); k < n; k++) if (show_hash[k] == h && !strcmp(shows[k]->key, key)) return k;
  return -1;
}
static int show_add(const char *key) { // (shmx held)
  Show *s = nshows < SHOWS_MAX && strlen(key) < sizeof s->key ? calloc(1, sizeof *s) : NULL;
  if (!s) return -1;
  strcpy(s->key, key);
  const int k = nshows;
  shows[k] = s; show_hash[k] = vbh_hash(key);
  flag_set(nshows, k + 1);
  return k;
}
static void shows_wake(int anew) { // (the page is back on screen: those that couldn't be asked for have another go. Called each frame, as nothing's waited for)
  static int due;
  if (!(due |= anew) || !lock_now(&shmx)) return;
  due = 0;
  for (int k = 0; k < nshows; k++) if (shows[k]->state == 3) { shows[k]->tries = 0; shows[k]->state = 0; }
  for (int k = 0; k < nshows; k++) { shows[k]->bad = 0; if (shows[k]->pst == 2 && !shows[k]->pday) { shows[k]->ptries = 0; shows[k]->pst = 0; } } // (its pictures too)
  cat_due = pics_due = shows_open = 1;
  pthread_cond_broadcast(&shcv);
  pthread_mutex_unlock(&shmx);
}
// What's known of the i-th, or NULL
static const LvShow *show_at(int i) { return i >= 0 && i < nshows && !cfg.noshows && flag_get(shows[i]->state) == 2 && shows[i]->s.id > 0 ? &shows[i]->s : NULL; }
static int show_never(int i) { return i >= 0 && i < nshows && flag_get(shows[i]->state) == 2 && shows[i]->s.id == LV_SHOW_NEVER; } // (a never-shown word among its tags)
static void show_want(Show *s) { static int turn; if (!s->want && lock_now(&shmx)) { s->want = ++turn; pthread_cond_broadcast(&shcv); pthread_mutex_unlock(&shmx); } }
// Its pictures from elsewhere, asked for the first time they're wanted; NULL till they're known
static const LvShowPics *show_pics(int i) {
  if (i < 0 || i >= nshows || cfg.noshows || show_never(i)) return NULL;
  if (flag_get(shows[i]->pst) == 2) return &shows[i]->p;
  show_want(shows[i]);
  return NULL;
}
// Whether hstream.moe has it by its own name: known from its list as soon as it's wanted. (By another of its names it may still, once those are known)
static int show_pics_told(int i) { return i >= 0 && i < nshows && (show_pics(i) || flag_get(shows[i]->pst) > 0 || show_never(i)); }
// The i-th's wide picture, for one drawn so wide: AniList's banner; or, if that has none or hasn't answered yet, a still of its
// first episode from elsewhere. The one that's been shown stays, whatever comes after it. NULL: none, or not known yet
static const char *show_banner(int i, int wide) {
  if (i < 0 || i >= nshows || cfg.noshows || show_never(i)) return NULL;
  Show *s = shows[i];
  const LvShow *a = show_at(i);
  const char *b = a && a->banner[0] && !(s->bad & 1) ? a->banner : NULL;
  if (b && s->pick != 2) { s->pick = 1; return b; }
  const LvShowPics *p = show_pics(i);
  if (p && p->wide[0] && !(s->bad & 2) && (!p->ww || p->ww >= wide)) { s->pick = 2; return p->wide; }
  return b;
}
// The one that was drawn to be a banner (AniList's, or what it goes on from), for the carousel: a still of an episode, as large, isn't one
static const char *show_proper(int i) {
  const LvShow *a = show_never(i) ? NULL : show_at(i);
  return a && a->banner[0] && !(shows[i]->bad & 1) ? a->banner : NULL;
}
static int show_proper_told(int i) { return i >= 0 && i < nshows && (show_never(i) || flag_get(shows[i]->state) >= 2); } // (whether it has one is known, or can't be asked for just now)
// (that picture couldn't be had: the next one's then. 1: it was this show's)
static int show_banner_bad(int i, const char *url) {
  if (i < 0 || i >= nshows) return 0;
  Show *s = shows[i];
  const int which = !strcmp(url, s->s.banner) ? 1 : flag_get(s->pst) == 2 && !strcmp(url, s->p.wide) ? 2 : 0;
  if (!which || (s->bad & which)) return 0;
  s->bad |= which; if (s->pick == which) s->pick = 0;
  return 1;
}
static const char *show_tall(int i) { // (an upright one: AniList's, or a cover from elsewhere)
  const LvShow *a = show_at(i);
  if (a && a->poster[0]) return a->poster;
  const LvShowPics *p = show_pics(i);
  return p && p->tall[0] ? p->tall : NULL;
}
static int show_told(int i) { // (whether it has a wide picture is known, or can't be asked for just now)
  return i >= 0 && i < nshows && (shows[i]->pick || show_never(i) || (flag_get(shows[i]->state) >= 2 && (flag_get(shows[i]->pst) == 2 || pics_on < 0)));
}

// (the setting turned over: the cards look again)
static void shows_changed(void) { pthread_mutex_lock(&shmx); shows_news(); pthread_cond_broadcast(&shcv); pthread_mutex_unlock(&shmx); }

static int show_today(void) { return (int)(time(NULL) / 86400); }
static void shows_load(void) {
  char *t = no_traces ? NULL : file_text(SHOWS_FILE);
  sceIoRemove(DATA "/shows.tsv"); // (as it was before a show without a banner had that of what it goes on from: all of them are asked for anew)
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
  file_save(SHOWS_FILE, &f);
}
// The pictures from elsewhere, a show a line (show_pics2.tsv), for the shows of shows2.tsv
#define PICS_FILE DATA "/show_pics2.tsv"
#define PICS_OLD DATA "/show_pics.tsv"
static void pics_load(void) {
  char *t = no_traces ? NULL : file_text(PICS_FILE);
  const int old = !t && !no_traces && (t = file_text(PICS_OLD)); // (from before Hentai Moon and HentaiSea were asked: those that had none are looked for again now)
  const int today = show_today();
  Lines l = {t, t};
  char ln[900], key[96];
  LvShowPics p; int day;
  pthread_mutex_lock(&shmx);
  while (line_next(&l, ln, sizeof ln)) {
    if (!lv_pics_unline(ln, key, sizeof key, &p, &day) || abs(today - day) > (p.wide[0] ? 90 : old ? -1 : 3)) continue; // (those that had none are looked for again soon: the newest get theirs with their episodes)
    const int k = show_find(key);
    if (k >= 0 && shows[k]->pst != 2) { shows[k]->p = p; shows[k]->pday = day; flag_set(shows[k]->pst, 2); }
  }
  shows_news();
  pthread_mutex_unlock(&shmx);
  lines_end(&l);
}
static void pics_save(void) {
  if (no_traces) return;
  MemF f = {0};
  char ln[900];
  pthread_mutex_lock(&shmx);
  int n = 0;
  for (int k = 0; k < nshows; k++) n += shows[k]->pst == 2 && shows[k]->pday > 0;
  for (int k = 0; k < nshows; k++) {
    if (shows[k]->pst != 2 || shows[k]->pday <= 0 || n-- > SHOWS_KEEP) continue;
    lv_pics_line(ln, sizeof ln, shows[k]->key, &shows[k]->p, shows[k]->pday);
    mf_printf(&f, "%s", ln);
  }
  pthread_mutex_unlock(&shmx);
  file_save(PICS_FILE, &f);
  sceIoRemove(PICS_OLD);
}
// What each site has: hstream.moe's list of all its episodes, HentaiMama's of its shows, HentaiOcean's, HentaiWorld's and
// HentaiPlay's of their episodes, made small and kept (shows_hs.tsv and so on: its day in the first line), fetched anew after
// a week, HentaiOcean's (7 kB, and the newest are in it) each day. Nothing's sent for them but the page's address
enum { PL_HSTREAM, PL_HMAMA, PL_OCEAN, PL_WORLD, PL_PLAY, PL_N, PL_MOON = PL_N, PL_SEA, PL_ALL }; // (the last two have no list that is read: they're asked)
static struct { char *text; int day, read; uint64_t off; } pic_list[PL_N]; // (off: it couldn't be had; not asked again until then)
static char *pics_sitemap(LvHttp *h, int k) { // (made small; NULL: it couldn't be had)
  static const char *const URL[PL_N] = {LV_HSTREAM "/sitemap.xml", LV_HMAMA "/wp-sitemap-posts-tvshows-1.xml", LV_HOCEAN "/sitemap.xml", LV_HWORLD "/sitemap-videos.xml", LV_HPLAY "/sitemap_index.xml"};
  uint8_t *b = NULL, *c = NULL; size_t bn = 0, cn = 0; const char *err = NULL;
  int n = 0, st = lv_http_get(h, URL[k], &b, &bn, 4u << 20, NULL, NULL, &err);
  if (k == PL_PLAY && st == 200 && b) { // (a list of lists, a thousand episodes each: the last two, the newest)
    static const char PAGE[] = "<loc>" LV_HPLAY "/post-sitemap";
    int last = 0;
    for (const char *p = (const char *)b; (p = strstr(p, PAGE)); ) { p += sizeof PAGE - 1; const int no = *p == '.' ? 1 : atoi(p); if (no > last && no < 1000) last = no; }
    free(b); b = NULL; bn = 0;
    st = 0;
    for (int no = last > 1 ? last - 1 : last; no >= 1 && no <= last; no++) {
      char u[120], num[8] = "";
      if (no > 1) snprintf(num, sizeof num, "%d", no);
      snprintf(u, sizeof u, LV_HPLAY "/post-sitemap%s.xml", num);
      const int s2 = lv_http_get(h, u, &c, &cn, 2u << 20, NULL, NULL, &err);
      uint8_t *both = s2 == 200 && c ? realloc(b, bn + cn + 1) : NULL;
      if (both) { b = both; memcpy(b + bn, c, cn); bn += cn; b[bn] = 0; st = 200; }
      free(c); c = NULL;
    }
  }
  char *p = st == 200 && b ? lv_pics_pack((const char *)b, &n) : NULL;
  free(b);
  LOG("shows: the list of pictures %d -> %d, %d shows\n", k, st, n);
  return p;
}
static void pics_list(LvHttp *h, int k, int fetch) {
  static const char *const KEPT[PL_N] = {DATA "/shows_hs.tsv", DATA "/shows_hm.tsv", DATA "/shows_ho.tsv", DATA "/shows_hw.tsv", DATA "/shows_hp.tsv"};
  const int today = show_today();
  if (!pic_list[k].read && !no_traces) {
    char *t = file_text(KEPT[k]), *e = t ? strchr(t, '\n') : NULL;
    if (e && atoi(t) > 0) { pic_list[k].day = atoi(t); memmove(t, e + 1, strlen(e + 1) + 1); pic_list[k].text = t; } else free(t);
  }
  pic_list[k].read = 1;
  if (!fetch || (pic_list[k].text && abs(today - pic_list[k].day) < (k == PL_OCEAN ? 1 : 7)) || (pic_list[k].off && sceKernelGetProcessTimeWide() < pic_list[k].off)) return;
  char *p = pics_sitemap(h, k);
  pic_list[k].off = p ? 0 : sceKernelGetProcessTimeWide() + 120 * 1000000ull;
  if (!p) return; // (the one that's here does)
  free(pic_list[k].text); pic_list[k].text = p; pic_list[k].day = today;
  if (no_traces) return;
  MemF f = {0};
  mf_printf(&f, "%d\n", today);
  for (const char *c = p; *c; ) { const char *e = strchr(c, '\n'); const int l = e ? (int)(e + 1 - c) : (int)strlen(c); mf_printf(&f, "%.*s", l, c); c += l; }
  file_save(KEPT[k], &f);
}
static int pics_next(void) { // (shmx held: the one wanted last. One that isn't there by its first name: once AniList has said its others)
  int at = -1;
  if (screen != S_VIDEOS || cfg.noshows) return -1;
  for (int k = 0; k < nshows; k++) { const Show *s = shows[k]; if (s->want && (s->pst == 0 || (s->pst == 1 && s->state >= 2)) && (at < 0 || s->want > shows[at]->want)) at = k; }
  return at;
}
// (its wide picture's address is known: looked at here, for how large it is only it says. 0: it's none, or can't be had just now (*ok))
static int pics_look(LvHttp *h, LvShowPics *p, int *ok) {
  uint8_t *b = NULL; size_t n = 0; const char *err = NULL;
  int w = 0, hi = 0;
  const int st = lv_http_get(h, p->wide, &b, &n, 1u << 20, NULL, NULL, &err);
  const int is = st == 200 && b && pic_size(b, n, &w, &hi) && w >= 320 && w * 10 > hi * 12;
  if (is) { p->ww = (short)(w < 30000 ? w : 30000); pv_cache_put(p->wide, b, n); } else { p->wide[0] = 0; *ok &= st >= 200 && st < 500; }
  free(b);
  return is;
}
// Nobody's list has it, as with most from before 2012: the two video sites that have those are asked for it, and a still of its first
// episode there is taken. (December 2026: 343 of 833 shows had no wide picture; of 60 of those Hentai Moon had 43, HentaiSea 4 more)
static int pics_video(LvHttp *h, const char *site, const char *key, const char *alt, LvShowPics *p, int *ok) {
  const LvSite *s = NULL;
  for (int k = 0; k < LV_NSITES && !s; k++) if (!strcmp(LV_SITES[k].name, site)) s = &LV_SITES[k];
  char words[200], u[1200];
  for (int w = 0; s && w < 2 && worker_run && !p->wide[0] && lv_show_search(key, alt, w, words, sizeof words); w++) {
    uint8_t *b = NULL; size_t bn = 0; const char *err = NULL;
    lv_booru_url(s, words, LV_R_ALL, LV_SORT_LATEST, 1, u, sizeof u);
    const int st = lv_http_get(h, u, &b, &bn, 1u << 20, NULL, NULL, &err);
    int n = 0, m = 0;
    LvPost *l = st == 200 && b ? lv_booru_parse(s, (const char *)b, bn, LV_R_ALL, &n) : NULL;
    int *ep = n > 0 ? calloc((size_t)n, sizeof *ep) : NULL;
    if (ep) { m = lv_show_episodes(key, alt, l, n, ep); n = m; }
    if (m > 0) snprintf(p->wide, sizeof p->wide, "%s", l[0].mid ? l[0].mid : l[0].preview ? l[0].preview : "");
    free(ep); free(b);
    lv_posts_free(l, n);
    *ok &= st == 200 || st == 404;
    if (p->wide[0]) pics_look(h, p, ok);
    sceKernelDelayThread(300 * 1000); // (gently)
  }
  return p->wide[0] != 0;
}
static int pics_first(unsigned eps) { int e = 1; while (eps && e < 32 && !(eps >> (e - 1) & 1)) e++; return e; } // (the lowest of those there are)
static void *pics_main(void *arg) {
  (void)arg;
  pin_to_core(1);
  pthread_mutex_lock(&shmx);
  while (worker_run && !flag_get(shows_read)) pthread_cond_wait(&shcv, &shmx);
  pthread_mutex_unlock(&shmx);
  pics_load();
  LvHttp *h = lv_http_new();
  if (!h) { pics_on = -1; return NULL; }
  for (int l = 0; l < PL_N; l++) pics_list(h, l, 0);
  pthread_mutex_lock(&shmx);
  while (worker_run && !shows_open) pthread_cond_wait(&shcv, &shmx);
  pthread_mutex_unlock(&shmx);
  if (worker_run && !pic_list[PL_HSTREAM].text) pics_list(h, PL_HSTREAM, 1); // (the first time: before anything's looked for in it)
  int fresh_n = 0;
  while (worker_run) {
    int k;
    pthread_mutex_lock(&shmx);
    while (worker_run && (k = pics_next()) < 0) {
      if (pics_due && screen == S_VIDEOS && !cfg.noshows) { pics_due = 0; pthread_mutex_unlock(&shmx); for (int l = 0; l < PL_N && worker_run; l++) pics_list(h, l, 1); pthread_mutex_lock(&shmx); continue; }
      if (fresh_n) { fresh_n = 0; pthread_mutex_unlock(&shmx); pics_save(); pthread_mutex_lock(&shmx); continue; }
      pthread_cond_wait(&shcv, &shmx);
    }
    if (!worker_run) { pthread_mutex_unlock(&shmx); break; }
    Show *s = shows[k];
    const int told = s->state >= 2, has = told && s->state == 2 && s->s.id > 0 && s->s.banner[0], never = s->state == 2 && s->s.id == LV_SHOW_NEVER;
    char key[96], slug[96], alt[450];
    strcpy(key, s->key); strcpy(slug, s->slug);
    alt[0] = 0;
    if (told && s->state == 2 && s->s.id > 0) snprintf(alt, sizeof alt, "%s|%s", s->s.title, s->s.alt);
    pthread_mutex_unlock(&shmx);
    LvShowPics p = {0};
    int asked = 0, ok = 1;
    int by = -1; // (whose list it was in)
    if (!never && lv_pics_find(pic_list[PL_HSTREAM].text, slug, key, alt, p.name, sizeof p.name, &p.eps)) {
      const int ep = pics_first(p.eps);
      by = PL_HSTREAM;
      lv_pics_url(LV_PIC_WIDE, p.name, ep, p.wide, sizeof p.wide); lv_pics_url(LV_PIC_TALL, p.name, ep, p.tall, sizeof p.tall);
    } else if (!never && !told) { // (not by this name)
      pthread_mutex_lock(&shmx); if (s->pst == 0) s->pst = 1; pthread_mutex_unlock(&shmx);
      continue;
    } else if (!never) {
      // (the others' lists, those with the largest pictures first. HentaiOcean's stills are its episodes' too)
      unsigned e;
      if (!pic_list[PL_OCEAN].text) pics_list(h, PL_OCEAN, 1);
      if (lv_pics_find(pic_list[PL_OCEAN].text, slug, key, alt, p.name, sizeof p.name, &p.eps)) {
        p.ocean = 1; by = PL_OCEAN;
        lv_pics_url(LV_PIC_OCEAN, p.name, p.eps ? pics_first(p.eps) : 0, p.wide, sizeof p.wide);
      }
      for (int l = PL_WORLD; l <= PL_PLAY && !has && !p.wide[0]; l++) {
        char nm[96];
        if (!pic_list[l].text) pics_list(h, l, 1);
        if (lv_pics_find(pic_list[l].text, slug, key, alt, nm, sizeof nm, &e) && lv_pics_own(pic_list[l].text, nm, p.wide, sizeof p.wide)) { by = l; p.ww = l == PL_PLAY ? 700 : 0; }
      }
      if (!has && !p.wide[0]) { // (HentaiMama's page of it; its picture is looked at here: how large it is, only it says)
        if (!pic_list[PL_HMAMA].text) pics_list(h, PL_HMAMA, 1);
        char nm[96], u[200];
        uint8_t *b = NULL; size_t bn = 0; const char *err = NULL;
        if (lv_pics_find(pic_list[PL_HMAMA].text, slug, key, alt, nm, sizeof nm, &e)) {
          lv_pics_url(LV_PIC_PAGE, nm, 0, u, sizeof u);
          asked = 1; by = PL_HMAMA;
          const int st = lv_http_get(h, u, &b, &bn, 1u << 20, NULL, NULL, &err);
          if (st == 200 && b) lv_pics_hmama((const char *)b, p.wide, sizeof p.wide, p.tall, sizeof p.tall);
          ok = st == 200 || st == 404;
          free(b);
          if (p.wide[0]) pics_look(h, &p, &ok);
        }
        for (int l = PL_MOON; l <= PL_SEA && !p.wide[0]; l++) { asked = 1; if (pics_video(h, l == PL_MOON ? "Hentai Moon" : "HentaiSea", key, alt, &p, &ok)) by = l; }
      }
    }
    static const char *const BY[PL_ALL] = {"by hstream", "by HentaiMama", "by HentaiOcean", "by HentaiWorld", "by HentaiPlay", "by Hentai Moon", "by HentaiSea"};
    LOG("shows: \"%s\": pictures %s%s%s\n", key, by >= 0 ? BY[by] : "nowhere else", p.tall[0] ? ", a cover" : "", ok ? "" : " (couldn't be asked)");
    pthread_mutex_lock(&shmx);
    if (ok || ++s->ptries >= 3) { s->p = p; s->pday = ok && pic_list[PL_HSTREAM].text && (p.name[0] || p.wide[0] || (pic_list[PL_HMAMA].text && pic_list[PL_OCEAN].text) || has) ? show_today() : 0; fresh_n += s->pday > 0; flag_set(s->pst, 2); shows_news(); }
    pthread_mutex_unlock(&shmx);
    if (asked) sceKernelDelayThread((ok ? 300 : 2000) * 1000); // (gently)
  }
  lv_http_free(h);
  return NULL;
}
// The catalogue, made small: kept in shows_db.tsv (its day, then how it's written, in the first line), fetched anew
// after a week. What's here is on the page at once; a newer one is, once the page is opened again
#define CAT_FORM 4
// (what the page goes by, made here, on the thread that read it: thousands of shows sorted twice, looked through for each
//  section and hashed took the page's first frame three screens' time and more)
#define SECTS (LV_SECTIONS + LV_JSECTS) // (the shows' sections, then the JAV ones')
typedef struct {
  char *pack; LvCatShow *l; int n; LvCatTags tags;
  int *pop, *fresh, *show;          // (their order: the most popular first, the newest first; show: a place in shows[] and 2 more, of those known to be never shown)
  unsigned *in; char *out, *hid;    // (which sections each is in; the page's own, empty)
  unsigned *key;                    // (vbh_hash's, of each)
  int sec[SECTS], own;              // (own: how many of them are hentaidb's; in pop and fresh the JAV ones come after those)
} CatMade;
static CatMade cat_ready; // (shmx: for the page to take)
static void cat_let(CatMade *c) { free(c->pack); free(c->l); lv_cat_tags_free(&c->tags); free(c->pop); free(c->fresh); free(c->show); free(c->in); free(c->out); free(c->hid); free(c->key); memset(c, 0, sizeof *c); }
static const LvCatShow *cat_by; // (while they're sorted)
static int cat_owns; // (of those being sorted, as CatMade.own)
#define JAV_LAST(a, b) if ((*(const int *)(a) < cat_owns) != (*(const int *)(b) < cat_owns)) return *(const int *)(a) < cat_owns ? -1 : 1
static int by_rank(const void *a, const void *b) { JAV_LAST(a, b); const LvCatShow *p = &cat_by[*(const int *)a], *q = &cat_by[*(const int *)b]; return p->rank != q->rank ? (p->rank > q->rank) - (p->rank < q->rank) : p->year != q->year ? (p->year < q->year) - (p->year > q->year) : *(const int *)a - *(const int *)b; }
static int by_day(const void *a, const void *b) {
  JAV_LAST(a, b);
  const LvCatShow *p = &cat_by[*(const int *)a], *q = &cat_by[*(const int *)b];
  if (*(const int *)a >= cat_owns && (p->rank >= LV_JAV_LATE) != (q->rank >= LV_JAV_LATE)) return p->rank >= LV_JAV_LATE ? 1 : -1; // (come since the app was started: behind)
  const int x = p->days > 0 ? p->days : 30000, y = q->days > 0 ? q->days : 30000;
  return x != y ? (x > y) - (x < y) : p->year != q->year ? (p->year < q->year) - (p->year > q->year) : p->rank != q->rank ? (p->rank > q->rank) - (p->rank < q->rank) : *(const int *)a - *(const int *)b;
}
static int cat_make(CatMade *c) {
  const int n = c->n;
  c->pop = malloc((size_t)n * sizeof *c->pop); c->fresh = malloc((size_t)n * sizeof *c->fresh); c->show = calloc((size_t)n, sizeof *c->show);
  c->in = calloc((size_t)n, sizeof *c->in); c->out = calloc((size_t)n, 1); c->hid = calloc((size_t)c->tags.n + 1, 1); c->key = malloc((size_t)n * sizeof *c->key);
  if (!c->pop || !c->fresh || !c->show || !c->in || !c->out || !c->hid || !c->key) return 0;
  for (int k = 0; k < SECTS; k++) {
    const char *const tag = k < LV_SECTIONS ? LV_SECTION[k].tag : LV_JSECT[k - LV_SECTIONS].tag;
    c->sec[k] = -1;
    for (int t = 0; t < c->tags.n && c->sec[k] < 0; t++) if (!strcmp(c->tags.name[t], tag)) c->sec[k] = t;
    for (int i = 0; i < n && c->sec[k] >= 0; i++) if (lv_cat_has(&c->l[i], c->sec[k])) c->in[i] |= 1u << k;
  }
  c->own = n;
  while (c->own && lv_jav_is(c->l[c->own - 1].slug)) c->own--; // (they're the last)
  for (int i = c->own; i < n; i++) c->show[i] = 1; // (nobody's asked about those: their own entry says it all)
  int nv = 0;
  for (int i = 0, m = flag_get(nshows); i < m; i++) nv += show_never(i);
  for (int k = 0; k < n; k++) {
    char p[300], key[96]; int ep;
    snprintf(p, sizeof p, "show:%s", c->l[k].slug);
    c->key[k] = vbh_hash(p); c->pop[k] = c->fresh[k] = k;
    // (what's known already to be never shown isn't, before anything's drawn)
    if (nv && k < c->own && lv_show_key(c->l[k].title, 0, key, sizeof key, &ep)) { const int i = show_find(key); if (i >= 0 && show_never(i)) c->show[k] = i + 2; }
  }
  cat_by = c->l; cat_owns = c->own;
  qsort(c->pop, (size_t)n, sizeof *c->pop, by_rank);
  qsort(c->fresh, (size_t)n, sizeof *c->fresh, by_day);
  return 1;
}
static volatile int cat_state; // (0 looked for, 1 one's been handed over, 2 there's none here and none to be had just now)
static int cat_day;
static pthread_mutex_t catmx = PTHREAD_MUTEX_INITIALIZER; // (held while one's made: by the shows' thread, or the JAV ones')
static char *cat_raw; // (hentaidb's, as lv_hdb_pack made it: what the JAV ones are added to)
static char *jav_joined(const char *pack); // (jav.c: with them; NULL: there are none)
static void jav_load(void);                // (and what's kept of them)
static void cat_put(void) { // (what's known, for the page to take. Of JAV alone only when there's no catalogue to be had)
  if (!cat_raw && !cat_state) return;
  pthread_mutex_lock(&catmx);
  char *pack = jav_joined(cat_raw);
  if (!pack && cat_raw) pack = strdup(cat_raw);
  CatMade c = {.pack = pack};
  c.n = pack ? lv_cat_split(pack, &c.l, &c.tags) : 0;
  const int ok = c.n && cat_make(&c);
  if (!ok && cat_state != 1) cat_state = 2;
  pthread_mutex_unlock(&catmx);
  if (!ok) { cat_let(&c); return; }
  pthread_mutex_lock(&shmx);
  CatMade was = cat_ready;
  cat_ready = c;
  cat_state = 1;
  pthread_mutex_unlock(&shmx);
  cat_let(&was);
}
static int cat_give(char *pack) { // (pack's its own from here on. 0: it's none)
  pthread_mutex_lock(&catmx);
  char *const was = cat_raw;
  cat_raw = pack;
  pthread_mutex_unlock(&catmx);
  free(was);
  cat_put();
  return cat_state == 1;
}
// (the page's: one that's ready, its own from now on: how many it has, or 0)
static int shows_cat_take(CatMade *c) {
  if (!cat_ready.n || !lock_now(&shmx)) return 0;
  *c = cat_ready;
  memset(&cat_ready, 0, sizeof cat_ready);
  pthread_mutex_unlock(&shmx);
  return c->n;
}
static void *cat_let_main(void *arg) { cat_let(arg); free(arg); return NULL; } // (the one before: megabytes in thousands of pieces, on a thread of its own)
static void cat_look(LvHttp *h) {
  static int read;
  const int today = show_today();
  if (!read && !no_traces) {
    char *t = file_text(DATA "/shows_db.tsv");
    int day = 0, form = 0;
    char *e = t ? strchr(t, '\n') : NULL;
    // (an older app's is on the page at once too, till the new one's here: it only lacks how long the episodes are)
    if (e && sscanf(t, "%d %d", &day, &form) == 2 && (form == CAT_FORM || form == 3)) { memmove(t, e + 1, strlen(e + 1) + 1); if (cat_give(t)) cat_day = form == CAT_FORM ? day : 0; }
    else free(t);
  }
  read = 1;
  if (!flag_get(shows_open) || (cat_raw && cat_state == 1 && abs(today - cat_day) < 7)) return;
  uint8_t *b = NULL; size_t bn = 0; const char *err = NULL;
  char u[200], *p = NULL; int n = 0;
  snprintf(u, sizeof u, "%s/", LV_HDB);
  int st = lv_http_get(h, u, &b, &bn, 2u << 20, NULL, NULL, &err);
  const int there = st == 200 && b && !lv_hdb_cat((const char *)b, u, sizeof u);
  free(b); b = NULL;
  if (there) { st = lv_http_get(h, u, &b, &bn, 4u << 20, NULL, NULL, &err); if (st == 200 && b) p = lv_hdb_pack((const char *)b, &n); free(b); }
  LOG("shows: hentaidb's catalogue -> %d, %d series\n", st, n);
  if (!p) { if (cat_state != 1) { cat_state = 2; cat_put(); } return; } // (the one that's here does)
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
static void shows_got(const int *w, const LvShow *got, int *known, int n, int *fresh) { // (what's known by now is there at once: nothing waits for the rest of them)
  const int today = show_today();
  int news = 0;
  pthread_mutex_lock(&shmx);
  for (int k = 0; k < n; k++) if (known[k] == 1) { Show *s = shows[w[k]]; s->s = got[k]; s->day = today; flag_set(s->state, 2); known[k] = 2; ++*fresh; news = 1; }
  if (news) shows_news();
  pthread_mutex_unlock(&shmx);
}
static void *shows_main(void *arg) {
  (void)arg;
  pin_to_core(2);
  shows_load();
  if (cfg.jav) jav_load();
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
    int known[LV_SHOWS_AT_ONCE] = {0}, asked[LV_SHOWS_AT_ONCE] = {0}, down = 0; // (known: 1 one has it, or both have answered; 2 it has been given out)
    memset(got, 0, sizeof got);
    uint8_t *b = NULL; size_t bn = 0; const char *err = NULL;
    if (sceKernelGetProcessTimeWide() >= ani_after) {
      char ask[2560];
      const LvReq rq = {.method = "POST", .headers = HEAD, .body = ask, .body_len = lv_anilist_ask(ask, sizeof ask, kp, n)};
      const int st = rq.body_len ? lv_http_req(h, LV_ANILIST, &rq, &b, &bn, 1u << 20, NULL, &err) : -1;
      const int ok = st == 200 && b && !lv_anilist_read((const char *)b, bn, kp, n, got);
      LOG("shows: %d asked of AniList -> %d, %s\n", n, st, ok ? "read" : err ? err : "not read");
      free(b); b = NULL;
      for (int k = 0; k < n; k++) { asked[k] = 1; if (got[k].id && ok) known[k] = 1; }
      if (!ok) { memset(got, 0, sizeof got); down = st < 0; if (st >= 0) ani_after = sceKernelGetProcessTimeWide() + (st == 429 ? 60 : 600) * 1000000ull; }
    }
    shows_got(w, got, known, n, &fresh_n);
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
      if (ok) { known[k] = 1; shows_got(w, got, known, n, &fresh_n); } else { memset(&got[k], 0, sizeof got[k]); if (st < 0) down = 1; }
      sceKernelDelayThread(300 * 1000); // (gently)
    }
    pthread_mutex_lock(&shmx);
    for (int k = 0; k < n; k++) if (!known[k]) { Show *s = shows[w[k]]; s->state = (s->tries += asked[k]) < 3 ? 0 : 3; } // (no way through: a few times, then without)
    shows_news();
    pthread_mutex_unlock(&shmx);
    for (int k = 0; k < 50 && down && worker_run; k++) sceKernelDelayThread(100 * 1000);
  }
  if (h) lv_http_free(h);
  return NULL;
}
static void shows_start(void) { // (from the Browser as nothing goes on there; then each frame of the page: nothing, once they're there)
  static Threads th = {.what = shows_main, .kb = 256, .many = 1}, th_pics = {.what = pics_main, .kb = 256, .many = 1};
  if (!shows_on) { shows_on = pics_on = 1; threads_begin(&th); threads_begin(&th_pics); }
  if (shows_on > 0 && threads_none(&th)) { shows_on = -1; cat_state = 2; } // (no thread to be had: no page)
  if (pics_on > 0 && threads_none(&th_pics)) pics_on = -1; // (none: AniList's alone)
}
// The place of a show here: asked for if it's new. -1: none; -2: not known yet, to be looked for again. The drawing thread's; it never waits
static int show_of(const char *key, const char *slug) { // (slug: its name in the catalogue's addresses)
  if (!flag_get(shows_read)) return shows_on > 0 ? -2 : -1;
  int k = show_find(key);
  if (k < 0 && !lock_now(&shmx)) return -2;
  if (k < 0) { k = show_add(key); pthread_cond_broadcast(&shcv); pthread_mutex_unlock(&shmx); }
  if (k >= 0 && !shows[k]->slug[0] && strlen(slug) < sizeof shows[k]->slug && lock_now(&shmx)) { strcpy(shows[k]->slug, slug); pthread_mutex_unlock(&shmx); }
  return k;
}
