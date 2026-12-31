// The Episodes and Comics pages' sources: how fast each one is, and the list they're ordered, turned on and off in: in a
// window of the page's own, and on the Browser's source window's two tabs for them. Compiled inside main.c, after episodes.c.

// ---------- how fast they are (ux0:data/LWDV00001/source_speed.txt: "<name>\t<answer, ms>\t<KB a second>\t<day>" a line) ----------
#define SRS_N 64
#define SRS_MOST (1280 * 1024) // (as much of a video as is asked for to tell)
typedef struct { char name[48]; int ms, kbps; long day; } Speed; // (ms: its list and what goes with it; kbps: of a video; -1: it didn't answer, or has none that plays)
static Speed srs[SRS_N];
static int nsrs, srs_read;
static Speed *srs_of(const char *name, int make) {
  if (!srs_read) {
    srs_read = 1;
    Lines f = kept_lines(DATA "/source_speed.txt");
    char ln[120];
    while (nsrs < SRS_N && line_next(&f, ln, sizeof ln)) {
      char *t = strchr(ln, '\t');
      Speed s = {0};
      if (!t) continue;
      *t = 0;
      if (sscanf(t + 1, "%d\t%d\t%ld", &s.ms, &s.kbps, &s.day) != 3) continue;
      snprintf(s.name, sizeof s.name, "%s", ln);
      srs[nsrs++] = s;
    }
    lines_end(&f);
  }
  for (int k = 0; k < nsrs; k++) if (!strcmp(srs[k].name, name)) return &srs[k];
  if (!make || nsrs >= SRS_N) return NULL;
  Speed *s = &srs[nsrs++];
  *s = (Speed){0};
  snprintf(s->name, sizeof s->name, "%s", name);
  return s;
}
static int srs_ok(int ms, int kbps, int comics) { return ms >= 0 && (comics || kbps >= 0); }
static void srs_save(void) {
  MemF f = {0};
  for (int k = 0; k < nsrs; k++) mf_printf(&f, "%s\t%d\t%d\t%ld\n", srs[k].name, srs[k].ms, srs[k].kbps, srs[k].day);
  file_save(DATA "/source_speed.txt", &f);
}
static void es_told(int id, int ms) { // (a search it answered: its time counts too, a little)
  Speed *s = ms > 0 && id >= 0 && id < nes_tab ? srs_of(es_tab[id].name, 0) : NULL;
  if (s && s->ms > 0) s->ms += (ms - s->ms) / 8;
}
// The better of two: how much of the page's titles each has, times how fast it is (a video's speed up to what plays without a
// stop, then who answers first): a fast one that has little is asked in vain most of the time
static int srs_worth(int id) {
  const Speed *s = srs_of(es_tab[id].name, 0);
  const int has = es_has(es_tab[id].name);
  return !s ? 1 : lv_source_worth(s->ms, cp->comics ? 0 : s->kbps, has || !cp->comics ? has : 10); // (a comic site it isn't known of: as most of them)
}
static void es_sort(void) { // (those that are on first)
  for (int k = 1; k < nes; k++)
    for (int j = k; j > 0; j--) {
      const int a = es_ord[j - 1], b = es_ord[j];
      if (es_use(a) > es_use(b) || (es_use(a) == es_use(b) && srs_worth(a) >= srs_worth(b))) break;
      es_ord[j - 1] = b; es_ord[j] = a;
    }
  es_lead();
  es_save();
}

// ---------- measuring: one after another, so that none takes from the other; nothing of it while a video plays ----------
typedef struct { char name[48]; int comics, place, site, svc; } SpdJob; // (svc: Debrid, by that service)
static struct {
  pthread_mutex_t mx;
  SpdJob job[ES_MAX], now; // (now: the one being measured; name "": none)
  int n, all, busy;        // (busy: the thread's running)
  volatile int off, gen;
  struct { char name[48]; int ms, kbps, comics; } done[ES_MAX];
  int ndone, page, self, good; // (page: whose; self: it started by itself; good: how many answered)
} spj = {.mx = PTHREAD_MUTEX_INITIALIZER};
typedef struct { uint64_t t0, at; size_t n; } Meter;
static int srs_comes(void *u, const uint8_t *b, size_t n) {
  Meter *m = u;
  (void)b;
  const uint64_t t = sceKernelGetProcessTimeWide();
  if (!m->t0) m->t0 = t; else m->n += n; // (the first piece says when it began)
  m->at = t;
  return !spj.off && m->n < SRS_MOST && t - m->t0 < 4000000;
}
static int srs_begins(void *u, int64_t at, int64_t all, int part, const char *url) { (void)u; (void)at; (void)all; (void)part; (void)url; return 1; }
static int srs_video(LvMany *m, const char *url, const char *page) { // (KB a second; -1: nothing came)
  Meter e = {0};
  const LvFlow f = {.begins = srs_begins, .comes = srs_comes, .u = &e};
  if (!lv_many_flow(m, url, page, 0, SRS_MOST + 65536, &f, &spj.off, &e)) return -1;
  LvGot g;
  for (int k = 0; k < 150 && !spj.off; k++) if (lv_many_next(m, 100, &g)) { free(g.b); break; }
  lv_many_stop(m, &e);
  if (e.n < 32768) return -1;
  const uint64_t took = e.at - e.t0;
  return (int)fminf(99999, e.n / 1.024f / (took < 1000 ? 1 : took / 1000.0f));
}
static void srs_measure(LvHttp *h, LvMany *m, const SpdJob *j, int *ms, int *kbps) {
  uint8_t *b = NULL; size_t bn = 0;
  const char *err = NULL;
  char u[2048];
  *ms = *kbps = -1;
  const uint64_t t0 = sceKernelGetProcessTimeWide();
  if (j->comics) { // (its list, and a cover where the list names them: what it takes to see something of it)
    const int md = LV_MSRC[j->place].family == MF_MANGADEX, eh = LV_MSRC[j->place].family == MF_EHENTAI;
    if (md) lv_md_list_url("", 1, 0, 0, u, sizeof u); else if (eh) lv_eh_list_url("", 0, u, sizeof u); else lv_ms_list_url(j->place, "", 1, u, sizeof u);
    int st = lv_http_get(h, u, &b, &bn, 4u << 20, &spj.off, NULL, &err), n = 0;
    LvBook *k = st == 200 && b && !eh ? calloc(60, sizeof *k) : NULL; // (all of its first page: the first few might be left out)
    const unsigned was = lv_ms_left_out();
    if (k) n = md ? lv_md_parse_list((char *)b, bn, k, 60, &st) : LV_MSRC[j->place].family == MF_HHAND ? lv_hh_parse_list((char *)b, bn, k, 60) : lv_ms_parse_list(j->place, (char *)b, k, 60);
    free(b); b = NULL;
    int good = eh ? st == 200 : n > 0 || (k && lv_ms_left_out() != was);
    if (n > 0 && k[0].cover[0]) { lv_http_set_referer(h, LV_MSRC[j->place].base); good = lv_http_get(h, k[0].cover, &b, &bn, 6u << 20, &spj.off, NULL, &err) == 200; lv_http_set_referer(h, NULL); free(b); }
    free(k);
    if (good) { *ms = (int)((sceKernelGetProcessTimeWide() - t0) / 1000); *kbps = 0; }
    return;
  }
  pthread_mutex_lock(&wmx);
  const LvSite s = LV_SITES[j->site];
  char key[128];
  snprintf(key, sizeof key, "%s", wkeys[j->site]);
  pthread_mutex_unlock(&wmx);
  lv_booru_url_ex(&s, "", LV_R_ALL, LV_SORT_LATEST, 0, key, 1, u, sizeof u);
  int n = 0;
  LvPost *p = NULL;
  if (lv_http_get(h, u, &b, &bn, 4u << 20, &spj.off, NULL, &err) == 200 && b) p = lv_booru_parse(&s, (char *)b, bn, LV_R_ALL, &n);
  free(b);
  if (n > 0) *ms = (int)((sceKernelGetProcessTimeWide() - t0) / 1000);
  if (j->svc) { // (its speed, by a file the service has for that: nothing's put into the account. Not to be had: it's taken to be fast enough)
    if (!lv_debrid_sample(h, j->svc, u, sizeof u, &spj.off, &err)) *kbps = srs_video(m, u, "");
    if (*ms < 0) *ms = 2000;
    if (*kbps < 0) *kbps = 500;
    lv_posts_free(p, n);
    return;
  }
  for (int k = 0, tried = 0; k < n && tried < 3 && *kbps < 0 && !spj.off; k++) { // (the first that has a file: what it says to show counts as anywhere)
    if (!lv_post_is_video(&p[k])) continue;
    if (lv_site_checks_items(&s)) {
      if (lv_http_get(h, p[k].page, &b, &bn, 3u << 20, &spj.off, NULL, &err) != 200 || !b) { free(b); b = NULL; tried++; continue; }
      const int ok = lv_item_check(&s, &p[k], (char *)b);
      free(b); b = NULL;
      if (!ok) { if (k >= 12) break; continue; } // (left out: that's nothing against the site)
    }
    int kind = s.kind;
    char file[1200];
    snprintf(file, sizeof file, "%s", p[k].file);
    tried++;
    const int no = paged_kind(kind) ? page_video(h, p[k].page, file, sizeof file, &spj.off, &err, &kind) : 0;
    if (no) { tried -= no == -2 && k < 12; continue; }
    if (strncmp(file, "http", 4)) continue;
    *kbps = srs_video(m, file, p[k].page);
  }
  lv_posts_free(p, n);
}
static void *srs_main(void *arg) {
  (void)arg;
  pin_to_core(2);
  LvHttp *h = lv_http_new();
  LvMany *m = lv_many_new(1);
  for (;;) {
    pthread_mutex_lock(&spj.mx);
    if (!h || !m || !worker_run || spj.off || !spj.n) { spj.busy = 0; spj.n = 0; spj.now.name[0] = 0; pthread_mutex_unlock(&spj.mx); break; }
    spj.now = spj.job[0];
    memmove(spj.job, spj.job + 1, (size_t)--spj.n * sizeof *spj.job);
    const SpdJob j = spj.now;
    pthread_mutex_unlock(&spj.mx);
    int ms, kbps;
    srs_measure(h, m, &j, &ms, &kbps);
    LOG("sources: %s: %d ms, %d KB/s\n", j.name, ms, kbps);
    pthread_mutex_lock(&spj.mx);
    if (!spj.off && spj.ndone < ES_MAX) {
      snprintf(spj.done[spj.ndone].name, sizeof spj.done[0].name, "%s", j.name);
      spj.done[spj.ndone].ms = ms; spj.done[spj.ndone].kbps = kbps; spj.done[spj.ndone++].comics = j.comics;
      spj.good += srs_ok(ms, kbps, j.comics);
    }
    pthread_mutex_unlock(&spj.mx);
  }
  if (m) lv_many_free(m);
  if (h) lv_http_free(h);
  return NULL;
}
static void srs_none(void *arg) { (void)arg; pthread_mutex_lock(&spj.mx); spj.n = 0; spj.busy = 0; pthread_mutex_unlock(&spj.mx); }
static void srs_stop(void) { spj.off = 1; }
// Whether this page's source is to be measured. days: 0 each is; else only one that's on, and wasn't in that many days
static int srs_due(int id, int days) {
  const long day = (long)(time(NULL) / 86400);
  const Speed *s = srs_of(es_tab[id].name, 0);
  if (es_place(id) < 0 || (!cp->comics && (es_site(id) < 0 || es_locked(id)))) return 0;
  return !days || (es_tab[id].on && !(s && s->day && day - s->day < days && day >= s->day));
}
static void srs_start(int days) { // (this page's)
  es_look();
  if (!lock_now(&spj.mx)) return;
  if (!spj.busy) {
    spj.n = spj.ndone = spj.good = 0; spj.off = 0; spj.page = cp->comics; spj.self = days == 7;
    for (int k = 0; k < nes; k++) {
      const int id = es_ord[k];
      if (!srs_due(id, days)) continue;
      SpdJob *j = &spj.job[spj.n++];
      *j = (SpdJob){.comics = cp->comics, .place = es_place(id), .site = cp->comics ? 0 : es_site(id)};
      if (es_debrid(id)) j->svc = lv_debrid_svc(wkeys[j->site]);
      snprintf(j->name, sizeof j->name, "%s", es_tab[id].name);
    }
    spj.all = spj.n;
    if (spj.n) { spj.busy = 1; aside_big(srs_main, NULL, 256, srs_none); }
  }
  pthread_mutex_unlock(&spj.mx);
}
// Whose list is on the screen: 1 the comics', 0 the episodes', -1 neither
static int es_shown(const CatPage *own) { return es_on ? own->comics : screen == S_WEB && sheet == SH_SITES && sites_tab >= 2 ? sites_tab == 2 : -1; }
static int srs_left(void) { return spj.busy && spj.page == cp->comics ? spj.n + 1 : 0; }
// ---------- the best order: asked for with a button, here or as the Browser's set up. Those that are on are measured, unless they
// were today; then the one that's best by what it has and how fast it is leads, the others behind it in the same way ----------
static struct { int want, said[2]; } best; // (want: a bit each page: it's asked for, and not there yet; said: how it went, 1 it's set, -1 none of them answered)
static void best_set(void) { // (this page's, by what's known)
  char l[120];
  int on = 0;
  best.want &= ~(1 << cp->comics); best.said[cp->comics] = 1;
  cp->es_auto = 1; // (and it's kept so: your own order again once one's moved by hand)
  es_sort();
  es_sel = 0; es_scroll = 0; ep_stale = 1;
  for (int k = 0; k < nes; k++) on += es_use(es_ord[k]);
  snprintf(l, sizeof l, on > 1 ? "%s leads, the next best behind it: %d in all" : "%s leads", nes ? es_tab[es_ord[0]].name : "", on);
  sfx(SFX_SAVED); say(l);
}
static void best_ask(int comics) { // (once more: it's given up)
  CatPage *const keep = cp;
  cp = &cat_pages[comics != 0];
  es_look();
  const int bit = 1 << cp->comics;
  int due = 0;
  for (int k = 0; k < nes; k++) due += srs_due(es_ord[k], 1);
  if (best.want & bit) { best.want &= ~bit; if (spj.busy && spj.page == cp->comics) srs_stop(); sfx(SFX_CLOSE); }
  else if (!due) best_set();
  else if (!lv_net_online()) { sfx_nope(); say("No Wi-Fi: the sources can't be measured"); }
  else { best.want |= bit; best.said[cp->comics] = 0; sfx(SFX_MORE); }
  cp = keep;
}
// How it's going, in words for the button. 0 it isn't asked for, 1 it's being measured (*part: how far), 2 it's set
static int best_told(int comics, char *o, size_t cap, float *part) {
  CatPage *const keep = cp;
  cp = &cat_pages[comics != 0];
  const int on = best.want >> cp->comics & 1, left = srs_left(), r = on ? 1 : best.said[cp->comics] > 0 ? 2 : 0;
  *part = on && left && spj.all ? 1 - (float)left / spj.all : r == 2;
  if (r == 1 && left) snprintf(o, cap, "Measuring %s\u2026 %d of %d", spj.now.name, spj.all - left + 1, spj.all);
  else if (r == 1) snprintf(o, cap, !lv_net_online() ? "Waiting for the Wi-Fi" : spj.busy ? "Next, after the others\u2026" : "Measuring\u2026");
  else if (r == 2) {
    es_look();
    size_t n = (size_t)snprintf(o, cap, "%s leads", nes ? es_tab[es_ord[0]].name : "");
    int more = 0, k = 1;
    for (; k < nes && es_use(es_ord[k]); k++) { if (k < 3 && n < cap) n += (size_t)snprintf(o + n, cap - n, "%s%s", k == 1 ? ", then " : ", ", es_tab[es_ord[k]].name); else more++; }
    if (more && n < cap) snprintf(o + n, cap - n, " and %d more", more);
  } else o[0] = 0;
  cp = keep;
  return r;
}
static void es_by_hand(int comics) { cat_pages[comics != 0].es_auto = 0; best.want &= ~(1 << (comics != 0)); best.said[comics != 0] = 0; } // (the main one's chosen by hand: it stays that)
// Each frame: what's been measured noted, the list put in order when it's all there; stopped for a video or a chapter.
// Once a week, a page that keeps the best first measures those that are on by itself, when nothing else is going on
static void srs_step(void) {
  static int was, tried; static unsigned calm;
  const int page = screen == S_VIDEOS || screen == S_COMICS || (screen == S_WEB && (sheet == SH_SITES || best.want));
  if (spj.busy && !page) srs_stop(); // (what's still wanted goes on once it's back)
  if ((spj.ndone || spj.busy != was) && lock_now(&spj.mx)) {
    const int n = spj.ndone, over = was && !spj.busy;
    for (int k = 0; k < n; k++) {
      Speed *s = srs_of(spj.done[k].name, 1);
      if (s) { s->ms = spj.done[k].ms; s->kbps = spj.done[k].kbps; s->day = srs_ok(s->ms, s->kbps, spj.done[k].comics) ? (long)(time(NULL) / 86400) : 0; } // (no answer: asked again the next time the app's open)
    }
    const int none = over && !spj.good && spj.all > 1; // (not one of them: that's the connection, not the sources)
    spj.ndone = 0;
    was = spj.busy;
    pthread_mutex_unlock(&spj.mx);
    if (n) srs_save();
    if (over && !spj.off) {
      CatPage *const keep = cp;
      cp = &cat_pages[spj.page];
      if (none) {
        for (int k = 0; k < nes; k++) { Speed *s = srs_of(es_tab[es_ord[k]].name, 0); if (s && !s->day) s->ms = s->kbps = 0; }
        srs_save();
        if (best.want >> spj.page & 1) { best.want &= ~(1 << spj.page); best.said[spj.page] = -1; spj.self = 0; }
        if (!spj.self) { sfx_nope(); say("None of them answered: is the Wi-Fi's internet working?"); }
      } else if (best.want >> spj.page & 1) best_set();
      else {
        const int id = es_sel >= 0 && es_sel < nes ? es_ord[es_sel] : -1;
        if (cp->es_auto) es_sort();
        if (es_shown(keep) == spj.page) for (int k = 0; k < nes; k++) if (es_ord[k] == id) { es_sel = k; break; } // (the chosen one's still the chosen one, wherever it went)
        if (!spj.self) { sfx(SFX_SAVED); say(cp->es_auto ? "Measured: the best are first now" : "Measured"); }
      }
      cp = keep;
    }
  }
  for (int k = 0; best.want && !spj.busy && !spj.ndone && page && (!sp.on || es_on) && lv_net_online() && k < 2; k++) if (best.want >> k & 1) { // (one page's after the other's)
    CatPage *const keep = cp;
    cp = &cat_pages[k];
    int due = 0;
    es_look();
    for (int i = 0; i < nes; i++) due += srs_due(es_ord[i], 1);
    if (due) srs_start(1); else best_set();
    cp = keep;
    break;
  }
  { // (Debrid's key come after the best order was asked for: once more, with it. Those measured today aren't again)
    static int had = -1, late;
    const int has = debrid_usable();
    if (has && !had && (best.want & 1 || best.said[0] > 0)) late = 1;
    had = has;
    if (late && !(best.want & 1) && !spj.busy && !spj.ndone) { late = 0; if (best.said[0] > 0) best_ask(0); }
  }
  if (screen == S_VIDEOS) { static int had; const int has = debrid_usable(); if (has && !had) tried &= ~1; had = has; } // (Debrid's just come to them)
  if ((screen != S_VIDEOS && screen != S_COMICS) || ep_window() || sp.on || in.touching || in.pressed || !lv_net_online()) calm = now_at();
  if (cp->es_auto && !eco_on && !lean() && !spj.busy && !(tried & 1 << cp->comics) && now_at() - calm > 480) { tried |= 1 << cp->comics; srs_start(7); }
}

// ---------- the list ----------
static int es_top = -1; // (the arrows are on what's over the rows: 0 the best order, 1 Check speed, 2 Debrid (Episodes' only), 3 the switch, 4 JAV's, under those (Episodes' only); -1: on a row)
static void es_open(void) { es_on = 1; es_sel = 0; es_top = -1; es_scroll = 0; sfx(SFX_MORE); }
static void es_browse(int id) { // (its own list, on its own)
  const int v = es_place(id);
  if (v < 0) return;
  sfx(SFX_SELECT);
  if (cp->comics) manga_open(v); else vb_open_grid(v);
}
// (how fast it is: four bars and a number; being measured: a spinner)
static void es_speed(const char *name, float x, float y) {
  const Speed *s = srs_of(name, 0);
  char l[32];
  const int has = es_has(name);
  if (srs_left() && !strcmp(spj.now.name, name)) { spinner(x + 12, y + (has ? 1 : -5), 8); text(x + 30, y + (has ? 6 : 0), with_alpha(TEXT, 170), 13, "Measuring\u2026"); return; }
  const int known = s && (s->ms || s->kbps), bad = known && (s->ms < 0 || (!cp->comics && s->kbps < 0));
  const int bars = !known || bad ? 0 : cp->comics ? (s->ms < 1200 ? 4 : s->ms < 2500 ? 3 : s->ms < 5000 ? 2 : 1) : (s->kbps >= 2000 ? 4 : s->kbps >= 900 ? 3 : s->kbps >= 350 ? 2 : 1);
  const float up = follow_from(key_of(PK(31), (int)addr_key(name) & 0xffff, 5), 0, bars, 0.2f);
  for (int k = 0; k < 4; k++) rrect_round(x + k * 6, y - 4 - k * 3.5f, 4, 4 + k * 3.5f, 2, mix_col4(with_alpha(TEXT, 50), bars > 2 ? RGBA(90, 214, 120, 255) : bars > 1 ? RGBA(240, 200, 90, 255) : ACC2, cv_01(up - k)));
  if (!known) snprintf(l, sizeof l, "Not measured");
  else if (bad) snprintf(l, sizeof l, "No answer");
  else if (cp->comics) snprintf(l, sizeof l, "%.1f s", s->ms / 1000.0f);
  else if (s->kbps >= 1000) snprintf(l, sizeof l, "%.1f MB/s", s->kbps / 1000.0f);
  else snprintf(l, sizeof l, "%d KB/s", s->kbps);
  text(x + 30, y, with_alpha(TEXT, known && !bad ? 220 : 140), 13, l);
  if (has) { if (cp->comics && has < 5) snprintf(l, sizeof l, "Its own comics"); else snprintf(l, sizeof l, cp->comics ? "%d %% of comics" : "%d %% of episodes", has); text(x + 30, y + 16, with_alpha(TEXT, 150), 12, l); } // (as much of the page's titles as it had when that was measured)
}
#define ES_ROW 50
#define ES_BAR 46 // (what's over the rows)
#define ES_JAV_H 48 // (and, of the Episodes, JAV's own row under that)
static int es_over(void) { return es_top >= 0; }
static const char *es_top_says(void) {
  return !es_top ? cp->comics ? "\u2715 Measures them: the one with the most comics and a quick answer leads" : "\u2715 Measures them: the one with the most episodes and a good speed leads"
       : es_top == 4 ? "\u2715 On or off: they have a tab of their own on the page, and are never among the other shows"
       : es_top == 1 ? "\u2715 Measures every one of them again" : es_top == 2 ? "\u2715 Torrents, streamed by your own account: whose, its key, and which are wanted" : "\u2715 Measured again once a week, and put in order by themselves";
}
// Two buttons and a switch, then `fit` rows of the sources. The first is the main one; ✕ on or off, L and R up and down.
// 1: the chosen one's own list was asked for
static int es_list(float x, float y, float w, int fit) {
  es_look();
  if (!nes) return 0;
  if (es_sel >= nes) es_sel = nes - 1;
  const int ih = ES_ROW, seen = nes < fit ? nes : fit;
  int up = -1, down = -1, flip = -1, browse = 0, check = 0, order = 0, bestof = 0, debrid = 0, jav = 0;
  // The best order, Check speed, Debrid's window, and the switch that keeps the best first
  {
    char l[64]; float far; const char *const chk = "Check speed";
    const int left = srs_left(), wanted = best.want >> cp->comics & 1;
    best_told(cp->comics, l, sizeof l, &far);
    if (wanted && left) snprintf(l, sizeof l, "Measuring\u2026 %d left", left); else snprintf(l, sizeof l, wanted ? "Waiting\u2026" : "\u25b3 Best order");
    const int bx = x + 14, bw = 176, cx = bx + bw + 10, cw = 150;
    { GROUP(0, 0, sink(key_of(PK(31), 902, 1), touch_on(bx, y, bw, 38)), bx + bw / 2, y + 19, 1);
      rrect_round(bx, y, bw, 38, 19, ACC);
      sheen(bx, y, bw, 38, 19, 0, 0.55f, 34);
      if (wanted) { const float part = follow(key_of(PK(31), 902, 2), far); arc(bx + 20, y + 19, 9, 3, 0, 1, with_alpha(TEXT, 70)); arc(bx + 20, y + 19, 9, 3, 0, part, TEXT); if (!left) live(); }
      text_center(bx + bw / 2 + (wanted ? 10 : 0), y + 24, TEXT, 14, l);
      if (es_top == 0 && !touch_mode) focus_ring_round(bx, y, bw, 38, 19); }
    if (left && !wanted) snprintf(l, sizeof l, "%d left", left); else snprintf(l, sizeof l, "%s", chk);
    { GROUP(0, 0, sink(key_of(PK(31), 900, 1), touch_on(cx, y, cw, 38)), cx + cw / 2, y + 19, 1);
      rrect_round(cx, y, cw, 38, 19, mix_col(SURF2, TEXT, 0.08f));
      if (left && !wanted) { const float part = follow(key_of(PK(31), 900, 2), spj.all ? 1 - (float)left / spj.all : 0); arc(cx + 20, y + 19, 9, 3, 0, 1, with_alpha(TEXT, 50)); arc(cx + 20, y + 19, 9, 3, 0, part, ACC); }
      text_center(cx + cw / 2 + (left && !wanted ? 10 : 0), y + 24, TEXT, 14, l);
      if (es_top == 1 && !touch_mode) focus_ring_round(cx, y, cw, 38, 19); }
    if (hit(bx, (int)y - 4, bw + 4, 46)) { bestof = 1; in.tap = 0; }
    if (hit(cx - 4, (int)y - 4, cw + 4, 46)) { check = 1; in.tap = 0; }
    if (!cp->comics) { // (Debrid: its account's window. A dot says how it stands)
      const int dx = cx + cw + 10, dw_ = 122;
      const unsigned dot = !dk_key()[0] ? DK_AMBER : dk.st == DK_REFUSED || dk.st == DK_UNPAID ? DK_RED : dk.st == DK_GOOD ? DK_GREEN : with_alpha(TEXT, 130);
      GROUP(0, 0, sink(key_of(PK(31), 903, 1), touch_on(dx, y, dw_, 38)), dx + dw_ / 2, y + 19, 1);
      rrect_round(dx, y, dw_, 38, 19, mix_col(SURF2, TEXT, 0.08f));
      icon_sc("key", dx + 24, y + 19, 0.72f, TEXT);
      text(dx + 42, y + 24, TEXT, 14, "Debrid");
      circle(dx + dw_ - 18, y + 19, 5, dot);
      if (es_top == 2 && !touch_mode) focus_ring_round(dx, y, dw_, 38, 19);
      if (hit(dx - 4, (int)y - 4, dw_ + 8, 46)) { debrid = 1; in.tap = 0; }
    }
    const int sx = x + w - 84;
    pill_switch(31, sx, y + 5, 50, 28, cp->es_auto);
    text(sx - 12 - text_w(14, "Keep the best first"), y + 24, cp->es_auto ? TEXT : DIM, 14, "Keep the best first");
    if (es_top == 3 && !touch_mode) focus_ring_round(sx - 3, y + 2, 56, 34, 17);
    if (hit(sx - 144, (int)y - 4, 214, 46)) { order = 1; in.tap = 0; }
  }
  if (!cp->comics) { // (JAV, on or off)
    const float jy = y + ES_BAR - 2, on = on_off(key_of(PK(31), 905, 2), cfg.jav);
    GROUP(0, 0, sink(key_of(PK(31), 905, 1), touch_on(x + 14, jy, w - 28, ES_JAV_H - 6)), x + w / 2, jy + ES_JAV_H / 2, 1);
    rrect_round(x + 14, jy, w - 28, ES_JAV_H - 6, 14, mix_col4(RGBA(255, 255, 255, 16), with_alpha(ACC, 50), on));
    draw_logo(ES_JAV_SLOT, "jav", "JAV", x + 27, jy + 5, 32, 255);
    text_fit(x + 72, jy + 19, mix_col(DIM, TEXT, on), 16, "JAV films", 300);
    text_fit(x + 72, jy + 35, with_alpha(TEXT, 150), 12, !cfg.jav ? "Off. Real films from Japan, on a tab of their own" : !jav_good ? jav_st > 1 ? "They couldn't be had just now: tried again on their tab, beside Home" : "On: the first ones are on their way, on a tab beside Home" : debrid_usable() ? "On Eporner, JAVGG and through Debrid. What they are: JAV Database" : "On Eporner and JAVGG; more with Debrid. What they are: JAV Database", w - 220);
    pill_switch(29, x + w - 84, jy + 7, 50, 28, cfg.jav);
    if (es_top == 4 && !touch_mode) focus_ring_round(x + 14, jy, w - 28, ES_JAV_H - 6, 14);
    if (hit((int)x + 14, (int)jy, (int)w - 28, ES_JAV_H - 6)) { jav = 1; in.tap = 0; }
  }
  const float ly = y + ES_BAR + (cp->comics ? 0 : ES_JAV_H), most = fmaxf(0, (nes - fit) * ih);
  if (!cp->comics) debrid_step(1);
  static int drag = -1;
  if (in.touching && in.down_y > ly && in.down_y < ly + seen * ih && in.moved) { drag = 1; scroll_drag(&es_scroll, -in.drag_dy, most); }
  else { if (!in.touching) drag = -1; if (drag < 0 && !touch_mode) { const float top = es_sel * ih; if (top < es_scroll) glide(&es_scroll, top, 0.3f, 0.1f); else if (top > es_scroll + (fit - 1) * ih) glide(&es_scroll, top - (fit - 1) * ih, 0.3f, 0.1f); } }
  if (es_scroll > most) es_scroll = most;
  {
    CLIP((int)x, (int)ly - 4, (int)(x + w), (int)ly + seen * ih + 2);
    for (int k = 0; k < nes; k++) {
      const int id = es_ord[k], on = es_use(id), v = es_place(id), lock = es_debrid(id) && es_locked(id);
      unsigned lc = 0; const char *label = lock ? debrid_label(&lc) : NULL;
      if (lock && !dk_key()[0]) label = NULL; // ("Add key", at its right, says that)
      const float ry = follow_from(key_of(PK(31), id, 1), k * ih, k * ih, 0.3f) + ly - floorf(es_scroll);
      if (ry < ly - ih || ry > ly + seen * ih) continue;
      const float e = win_item(k < 8 ? k : 8);
      GROUP(0, 12 * (1 - e), 1, 0, 0, e);
      if (lock) rrect_round(x + 14, ry, w - 28, ih - 4, 14, with_alpha(lc, 34)); // (it stands out: nothing's asked of it till its key is there)
      if (k == es_sel && es_top < 0 && !touch_mode) rrect_round(x + 14, ry, w - 28, ih - 4, 14, with_alpha(ACC, 40));
      if (k) { char l[8]; snprintf(l, sizeof l, "%d", k + 1); text_center(x + 38, ry + 29, with_alpha(TEXT, 150), 15, l); } else icon_sc("star", x + 38, ry + 23, 0.7f, ACC);
      es_logo(id, x + 58, ry + 6, 34);
      text_fit(x + 104, ry + 22, on ? TEXT : DIM, 16, es_tab[id].name, w - 480);
      text_fit(x + 104, ry + 38, with_alpha(TEXT, 150), 12, !k ? es_debrid(id) ? "The main source \u00b7 torrents from sukebei.nyaa.si" : "The main source" : lock ? "Torrents. Off until your account's key is in" : cp->comics ? LV_MSRC[v].about : vsource_about(v), w - 480);
      if (lock) { if (label) key_label(x + w - 356, ry + 11, label, lc); }
      else if (es_debrid(id)) { // (whose account, and for how long)
        char l[90], pl[64]; debrid_plan(pl, sizeof pl);
        circle(x + w - 350, ry + 23, 4, dk.st == DK_GOOD ? DK_GREEN : with_alpha(TEXT, 110));
        if (pl[0]) { text_fit(x + w - 338, ry + 20, TEXT, 13, debrid_service(), 120); snprintf(l, sizeof l, "%s", pl); text_fit(x + w - 338, ry + 36, with_alpha(TEXT, 170), 12, l, 120); }
        else text_fit(x + w - 338, ry + 28, TEXT, 13, debrid_service(), 120);
      }
      else es_speed(es_tab[id].name, x + w - 356, ry + (es_has(es_tab[id].name) ? 21 : 28));
      const float ux = x + w - 196, dx = ux + 46;
      if (k) { GROUP(0, 0, sink(key_of(PK(31), id, 2), touch_on(ux - 20, ry, 40, ih)), ux, ry + 23, 1); icon_turned(icon_find("chev_r"), ux, ry + 23, -1.5707963f, DIM); }
      if (k < nes - 1) { GROUP(0, 0, sink(key_of(PK(31), id, 3), touch_on(dx - 20, ry, 40, ih)), dx, ry + 23, 1); icon_turned(icon_find("chev_r"), dx, ry + 23, 1.5707963f, DIM); }
      if (lock) { // (no switch: there's nothing to be switched on yet)
        const char *l = wkeys[debrid_site()][0] ? "Fix it" : "Add key";
        GROUP(0, 0, sink(key_of(PK(31), id, 4), touch_on(x + w - 112, ry, 98, ih)), x + w - 63, ry + 23, 1);
        rrect_round(x + w - 104, ry + 8, 82, 30, 15, lc);
        text_center(x + w - 63, ry + 28, RGBA(24, 14, 6, 255), 14, l);
      }
      else if (k) pill_switch(id % 31, x + w - 84, ry + 9, 50, 28, on); else text(x + w - 34 - text_w(14, "Main"), ry + 28, ACC, 14, "Main");
      if (k == es_sel && es_top < 0) focus_ring_round(x + 14, ry, w - 28, ih - 4, 14);
      if (win_up > 0.5f && in.tap && in.tap_y > ly && in.tap_y < ly + seen * ih && hit((int)x + 14, (int)ry, (int)w - 28, ih - 4)) {
        es_sel = k; es_top = -1;
        if (k && fabsf(in.tap_x - ux) < 23) up = k; else if (k < nes - 1 && fabsf(in.tap_x - dx) < 23) down = k; else if (k && in.tap_x > x + w - 100) flip = k; else sfx(SFX_TICK);
        in.tap = 0;
      }
    }
  }
  if (win_up <= 0.5f) return 0;
  in.pressed |= stick_dirs();
  if (es_top >= 0) { // (over the rows: none of the rows' buttons)
    const unsigned p = in.pressed;
    in.pressed &= SCE_CTRL_TRIANGLE | SCE_CTRL_CIRCLE | SCE_CTRL_START;
    if (es_top == 4 && (p & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT))) { if (((p & SCE_CTRL_RIGHT) != 0) != cfg.jav) jav = 1; else sfx_bump(); }
    else if (p & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) { const int d = p & SCE_CTRL_RIGHT ? 1 : -1, to = es_top + d == 2 && cp->comics ? es_top + 2 * d : es_top + d; if (to >= 0 && to < 4) { es_top = to; sfx(SFX_TICK); } else sfx_bump(); }
    if (p & SCE_CTRL_DOWN) { es_top = !cp->comics && es_top != 4 ? 4 : -1; sfx(SFX_TICK); }
    if (p & SCE_CTRL_UP) { if (es_top == 4) { es_top = 0; sfx(SFX_TICK); } else sfx_bump(); }
    if (p & SCE_CTRL_CROSS) { if (es_top == 4) jav = 1; else if (!es_top) bestof = 1; else if (es_top == 1) check = 1; else if (es_top == 2) debrid = 1; else order = 1; }
  } else if (!es_sel && (in.pressed & SCE_CTRL_UP)) { es_top = cp->comics ? 0 : 4; in.pressed &= ~(unsigned)SCE_CTRL_UP; sfx(SFX_TICK); }
  if (in.pressed & SCE_CTRL_TRIANGLE) bestof = 1;
  if (in.pressed & SCE_CTRL_LTRIGGER) up = es_sel;
  if (in.pressed & SCE_CTRL_RTRIGGER) down = es_sel;
  if (in.pressed & SCE_CTRL_SQUARE) browse = 1;
  const int c = row_pick(&es_sel, nes);
  if (c >= 0) flip = c;
  if (jav) { jav_set(!cfg.jav); sfx_toggle(cfg.jav); ep_stale = 1; }
  if (check) { if (spj.busy) { srs_stop(); sfx(SFX_CLOSE); } else if (!lv_net_online()) { sfx_nope(); say("No Wi-Fi: the sources can't be measured"); } else { srs_start(0); sfx(SFX_MORE); } }
  if (bestof) best_ask(cp->comics);
  if (debrid) { debrid_open(); return 0; }
  if (order) { cp->es_auto = !cp->es_auto; sfx_toggle(cp->es_auto); if (cp->es_auto) { es_sort(); es_sel = 0; } else es_save(); }
  if (up > 0 || (down >= 0 && down < nes - 1)) { // (by hand: it's your order from now on)
    if (cp->es_auto) { es_by_hand(cp->comics); say("Your own order now. \u25b3 puts the best first again"); }
    if (up > 0) { es_move(up, -1); es_sel = up - 1; } else { es_move(down, 1); es_sel = down + 1; }
    sfx(SFX_TICK);
  } else if (up == 0 || down >= 0) sfx_bump();
  if (browse && es_debrid(es_ord[es_sel])) { browse = 0; debrid_open(); }
  if (flip >= 0 && es_debrid(es_ord[flip]) && es_locked(es_ord[flip])) debrid_open();
  else if (flip > 0) { es_tab[es_ord[flip]].on = !es_tab[es_ord[flip]].on; sfx_toggle(es_tab[es_ord[flip]].on); es_save(); }
  else if (!flip) { sfx_bump(); say("The main source is always on: move another one to the top instead"); }
  return browse;
}
// The page's own window with it
static void draw_ep_sources(void) {
  es_look();
  const int fit = 6, seen = nes < fit ? nes : fit, w = 760, h = 76 + ES_BAR + (cp->comics ? 0 : ES_JAV_H) + seen * ES_ROW + 40, x = (W - w) / 2, y = (H - h) / 2;
  if (!nes) { es_on = 0; return; }
  WINDOW(125, GO_BACK, x, y, w, h);
  popup_backdrop(120, win_up);
  glass_ex(x, y, w, h, 1, 24);
  bold(x + 28, y + 38, TEXT, 22, cp->comics ? "Comic sources" : "Episode sources", w - 60);
  text_fit(x + 28, y + 60, with_alpha(TEXT, 190), 14, "The main one is searched first, then those that are on, in this order.", w - 56);
  int browse = es_list(x, y + 76, w, fit);
  text_center(W / 2, y + h - 15, with_alpha(TEXT, 170), 13, es_over() ? es_top_says() : es_debrid(es_ord[es_sel]) ? es_locked(es_ord[es_sel]) ? "\u2715 Your API key: Debrid stays off without one" : "\u2715 On or off    \u24c1 \u24c7 Move up or down    \u25a1 Your account" : "\u2715 On or off    \u24c1 \u24c7 Move up or down    \u25a1 Browse this source");
  if (win_up > 0.5f && hit(W / 2 + 20, y + h - 38, 200, 36)) { browse = 1; in.tap = 0; }
  win_done(24);
  if (away(x, y, w, h) || (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_START))) { es_on = 0; ep_stale = 1; sfx(SFX_CLOSE); if (sp.on) sp.news = -1; return; }
  if (browse) { es_on = 0; es_browse(es_ord[es_sel]); }
}
// The Browser's source window, its Episodes or Comics tab: the same list in place of the tiles, and a way to the page.
// 1: it has gone somewhere
static int es_tab_draw(int comics, float x, float y, float w, float h) {
  CatPage *const keep = cp;
  cp = &cat_pages[comics != 0];
  static int seen = -1;
  if (seen != comics) { seen = comics; es_sel = 0; es_top = -1; es_scroll = 0; }
  int gone = 0;
  const int browse = es_list(x, y, w, comics ? 5 : 4);
  // (the way in: tall, to a little over the window's foot)
  const float bh = 60, bw = 252, bx = x + w - 14 - bw, by = y + h - 8 - bh, mid = by + bh / 2;
  text_fit(x + 28, mid + 5, with_alpha(TEXT, 170), 13, es_over() ? es_top_says() : es_debrid(es_ord[es_sel]) ? es_locked(es_ord[es_sel]) ? "\u2715 Your API key: Debrid stays off without one" : "\u2715 On or off    \u24c1 \u24c7 Move    \u25a1 Your account" : "\u2715 On or off    \u24c1 \u24c7 Move    \u25a1 Browse this source", w - bw - 60);
  { GROUP(0, 0, sink(key_of(PK(31), 901, 1), touch_on(bx, by, bw, bh)), bx + bw / 2, mid, 1);
    const char *const l = comics ? "Open Comics" : "Open Episodes";
    const int tw = text_w(19, l);
    const float lx = bx + (bw - tw - 38) / 2;
    glow_box(bx, by, bw, bh, 22, 12, with_alpha(ACC, 70));
    rrect(bx, by, bw, bh, 18, ACC);
    sheen(bx, by, bw, bh, 18, 1, 0.55f, 40);
    icon_sc(comics ? "kind_book" : "kind_camera", lx + 14, mid, 1, TEXT);
    bold(lx + 38, mid + 7, TEXT, 19, l, tw + 8); }
  const int go = win_up > 0.5f && (hit((int)bx, (int)by - 4, (int)bw, (int)bh + 10) || (in.pressed & SCE_CTRL_START));
  if (browse) { es_browse(es_ord[es_sel]); gone = 1; }
  else if (go) { sfx(SFX_SELECT); if (comics) cm_open_page(); else ep_open_page(); return 1; } // (that page's own)
  cp = keep;
  return gone;
}
