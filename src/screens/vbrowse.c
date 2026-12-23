// The video browser, opened from the Videos tab of the site switcher: a big banner with the first of
// what's trending, then rows (Trending, New, Top this month, Top of all time, Something random) of
// landscape cards, as the TV apps have them. A video plays in the Browser's own full view (the row
// handed to it: swipe for the next, □ saves it into the vault). Compiled inside main.c, after web.c.
//
// Each card's preview is decoded straight to the card's own pixels (190 x 107, the picture covered and
// cropped), and the banner's to the banner's: nothing larger is ever made or drawn.

static pthread_mutex_t vbmx = PTHREAD_MUTEX_INITIALIZER; // (the video browser's thread and its list of sources)
static int vb_src = -1;
typedef struct { const char *name, *site, *tags, *icon, *about; int blocked; } VSource;
static const VSource VSRC_BUILTIN[] = {
  // (whole episodes, 8-10 minutes and longer: kept as a favourite or made available offline.
  //  HentaiCity first, the default; the XVideos episode lists, Sakugabooru, Xbooru, hanime.tv and
  //  MissAV taken off the list, 2026-11; HentaiWorld back, Hentai Moon and Hentaigasm added, 2026-12)
  {"HentaiCity", "HentaiCity", "", "hentaicity", "Hentai episodes, 8 min+", 0},
  {"HentaiOcean", "HentaiOcean", "", "hentaiocean", "Hentai episodes, new each day", 0},
  {"HentaiCloud", "HentaiCloud", "", "hentaicloud", "Hentai episodes, English subs", 0},
  {"HentaiWorld", "HentaiWorld", "", "hentaiworld", "Hentai episodes, 480p", 0},
  {"Hentai Moon", "Hentai Moon", "", "hentaimoon", "Hentai episodes, new each week", 0},
  {"Hentaigasm", "Hentaigasm", "", "hentaigasm", "Hentai episodes and 3D, 720p", 0},
  {"MioHentai", "MioHentai", "", "miohentai", "Hentai episodes, 720p", 0},
  {"HentaiMama", "HentaiMama", "", "hentaimama", "Hentai episodes, 480p", 0},
  {"R34V Longest", "Rule34Video", "longest", "rule34video", "The longest hentai videos", 0},
  {"Rule34Video", "Rule34Video", "hentai", "rule34video", "Hentai animations", 0},
  {"Genshin Impact", "Rule34Video", "genshin-impact", "r34anime", "Genshin animations (Rule34Video)", 0},
  {"Blue Archive", "Rule34Video", "blue-archive", "r34anime", "Blue Archive animations (Rule34Video)", 0},
  {"Rule34", "Rule34", "video -furry -3d -real", "rule34", "Hentai videos (your API key)", 0},
  {"Gelbooru", "Gelbooru", "video", "gelbooru", "Anime and hentai clips (your API key)", 0},
  {"Danbooru", "Danbooru", "filetype:mp4", "danbooru", "Anime clips", 0},
};
#define NVSRC_BUILTIN ((int)(sizeof VSRC_BUILTIN / sizeof *VSRC_BUILTIN))
// The sources offered: the built-in ones that answer, the ones added (the site finder, web.c: saved
// in ux0:data/LWDV00001/video_sources.txt, "<site name>\t<tags>" a line), then the locked ones.
#define VSRC_MAX 32 // (the built-in ones, 16 now, and room for as many added: icon slots 32-63)
static VSource VSRC[VSRC_MAX];
static int NVSRC, vsrc_built, nvs_added;
static char vs_name[VSRC_MAX][48], vs_tags[VSRC_MAX][64], vs_title[VSRC_MAX][48]; // (vs_title: your own source's name; "" an added site's)
static void vsrc_build(void) {
  // (the video browser's thread reads the list, under its lock: rebuilt under it too)
  pthread_mutex_lock(&vbmx);
  vsrc_built = 2; // (2: rebuilt, vsource_site's answers forgotten)
  // (the switcher's icons are kept by place: the places may have moved)
  for (int k = 32; k < 32 + VSRC_MAX; k++) { if (site_tex[k]) release_tex(site_tex[k]); site_tex[k] = NULL; site_tex_tried[k] = 0; }
  NVSRC = 0;
  for (int k = 0; k < NVSRC_BUILTIN; k++) if (!VSRC_BUILTIN[k].blocked) VSRC[NVSRC++] = VSRC_BUILTIN[k];
  for (int k = 0; k < nvs_added && NVSRC < VSRC_MAX - 2; k++) {
    const char *ic = NULL;
    int gone = 0;
    for (int s = 0; s < LV_NSITES; s++) if (!strcmp(LV_SITES[s].name, vs_name[k])) { ic = LV_SITES[s].icon; gone = LV_SITES[s].hidden && LV_SITES[s].kind != BK_KVS; }
    if (gone) continue; // (a site no longer offered: AIBooru)
    VSRC[NVSRC++] = vs_title[k][0] ? (VSource){vs_title[k], vs_name[k], vs_tags[k], ic, "Yours: videos", 0}
                                   : (VSource){vs_name[k], vs_name[k], vs_tags[k], ic, "Added: videos", 0};
  }
  for (int k = 0; k < NVSRC_BUILTIN; k++) if (VSRC_BUILTIN[k].blocked && NVSRC < VSRC_MAX) VSRC[NVSRC++] = VSRC_BUILTIN[k];
  if (vb_src >= NVSRC) vb_src = -1; // (a source removed under the thread: it stops asking)
  pthread_mutex_unlock(&vbmx);
}
static void vsrc_load(void) {
  FILE *f = fopen(DATA "/video_sources.txt", "r");
  char ln[200];
  nvs_added = 0;
  while (f && fgets(ln, sizeof ln, f) && nvs_added < VSRC_MAX - NVSRC_BUILTIN) {
    ln[strcspn(ln, "\r\n")] = 0;
    char *t = strchr(ln, '\t');
    if (!t || t == ln) continue;
    *t = 0;
    char *t2 = strchr(t + 1, '\t'); // (a third part: your own source's name)
    if (t2) *t2 = 0;
    snprintf(vs_name[nvs_added], sizeof vs_name[0], "%s", ln);
    snprintf(vs_tags[nvs_added], sizeof vs_tags[0], "%s", t + 1);
    snprintf(vs_title[nvs_added], sizeof vs_title[0], "%s", t2 ? t2 + 1 : "");
    nvs_added++;
  }
  if (f) fclose(f);
  vsrc_build();
}
static void vsrc_save(void) {
  MemF f = {0};
  for (int k = 0; k < nvs_added; k++) { if (vs_title[k][0]) mf_printf(&f, "%s\t%s\t%s\n", vs_name[k], vs_tags[k], vs_title[k]); else mf_printf(&f, "%s\t%s\n", vs_name[k], vs_tags[k]); }
  file_save(DATA "/video_sources.txt", &f);
}
// 1: a source for that site is offered already
static int vsrc_has_site(const char *site) {
  if (!vsrc_built) vsrc_load();
  for (int k = 0; k < NVSRC; k++) if (VSRC[k].site && !strcmp(VSRC[k].site, site)) return 1;
  return 0;
}
static int vsrc_add(const char *site, const char *tags) {
  if (!vsrc_built) vsrc_load();
  if (nvs_added >= VSRC_MAX - NVSRC_BUILTIN || vsrc_has_site(site)) return -1;
  pthread_mutex_lock(&vbmx);
  snprintf(vs_name[nvs_added], sizeof vs_name[0], "%s", site);
  snprintf(vs_tags[nvs_added], sizeof vs_tags[0], "%s", tags);
  vs_title[nvs_added][0] = 0;
  nvs_added++;
  pthread_mutex_unlock(&vbmx);
  vsrc_save();
  vsrc_build();
  return 0;
}
// Your own: a site with videos and the tags to ask it for, under a name of yours (the same site can be
// several of these). -1 when there's no room, or one already has that name.
static int vsrc_add_own(const char *site, const char *tags, const char *title) {
  if (!vsrc_built) vsrc_load();
  if (nvs_added >= VSRC_MAX - NVSRC_BUILTIN || !title[0]) return -1;
  for (int k = 0; k < NVSRC; k++) if (VSRC[k].name && !strcmp(VSRC[k].name, title)) return -1;
  pthread_mutex_lock(&vbmx);
  snprintf(vs_name[nvs_added], sizeof vs_name[0], "%s", site);
  snprintf(vs_tags[nvs_added], sizeof vs_tags[0], "%s", tags);
  snprintf(vs_title[nvs_added], sizeof vs_title[0], "%s", title);
  for (char *c = vs_title[nvs_added]; *c; c++) if (*c == '\t') *c = ' ';
  for (char *c = vs_tags[nvs_added]; *c; c++) if (*c == '\t') *c = ' ';
  nvs_added++;
  pthread_mutex_unlock(&vbmx);
  vsrc_save();
  vsrc_build();
  return 0;
}
// (□ on an added one in the switcher: gone)
static int vsrc_is_added(int k) { return k >= 0 && k < NVSRC && (!strcmp(VSRC[k].about, "Added: videos") || !strcmp(VSRC[k].about, "Yours: videos")); }
static void vsrc_remove(int k) {
  pthread_mutex_lock(&vbmx);
  for (int j = 0; j < nvs_added; j++)
    if (!strcmp(vs_title[j][0] ? vs_title[j] : vs_name[j], VSRC[k].name)) {
      for (int m = j; m < nvs_added - 1; m++) { memcpy(vs_name[m], vs_name[m + 1], sizeof vs_name[0]); memcpy(vs_tags[m], vs_tags[m + 1], sizeof vs_tags[0]); memcpy(vs_title[m], vs_title[m + 1], sizeof vs_title[0]); }
      nvs_added--;
      break;
    }
  pthread_mutex_unlock(&vbmx);
  vsrc_save();
  vsrc_build();
}
static int nvsources(void) { if (!vsrc_built) vsrc_load(); return NVSRC; }
static const char *vsource_name(int k) { return k >= 0 && k < NVSRC && VSRC[k].name ? VSRC[k].name : ""; }
static const char *vsource_icon(int k) { return k >= 0 && k < NVSRC ? VSRC[k].icon : NULL; }
static const char *vsource_about(int k) { return k >= 0 && k < NVSRC && VSRC[k].about ? VSRC[k].about : ""; }
static const char *vsource_tags(int k) { return k >= 0 && k < NVSRC && VSRC[k].tags ? VSRC[k].tags : ""; }
static int vsource_blocked(int k) { return VSRC[k].blocked; }
static int vsource_site(int k) {
  if (k < 0 || k >= NVSRC) return -1;
  // (asked every frame: found by name once per source, until the list or the sites change)
  static int memo[VSRC_MAX], memo_n = -1, memo_sites = -1;
  if (memo_n != NVSRC || memo_sites != LV_NSITES || vsrc_built == 2) { for (int j = 0; j < VSRC_MAX; j++) memo[j] = -2; memo_n = NVSRC; memo_sites = LV_NSITES; if (vsrc_built == 2) vsrc_built = 1; }
  if (memo[k] != -2) return memo[k];
  int r = -1;
  for (int s = 0; VSRC[k].site && s < LV_NSITES; s++) if (!strcmp(LV_SITES[s].name, VSRC[k].site)) { r = s; break; }
  return memo[k] = r;
}

#define VB_ROWS 8 // (at most: the source's own, five orders or a New row and its genres)
#define VB_PER 24
#define VB_CW 236
#define VB_CH 133 // (bigger cards: fewer at a time, easier to see)
#define HERO_H 270
// A card's picture: as big as the card gets when it's the chosen one. At rest the card shows all of it
// but ten pixels at each side, so growing uncovers those: it's drawn pixel for pixel either way.
#define VB_PW 256
#define VB_PH 144
static Tray vb_tray;
// The banner's and the overview's: a card's looked at for a moment, made from the same file. Till it's
// here the card's own stands in, stretched, showing the same part.
#define VB_BW 608
#define VB_BH 342
// A row: its title, the order asked for and, for a genre, the words searched for with the source's
typedef struct { const char *title; int sort, span; const char *tag; } VRowDef;
static const VRowDef VROWS_ORDERS[] = {
  {"Trending now", LV_SORT_TOP, LV_SPAN_WEEK, ""}, {"New", LV_SORT_LATEST, 0, ""}, {"Top this month", LV_SORT_TOP, LV_SPAN_MONTH, ""},
  {"Top of all time", LV_SORT_TOP, LV_SPAN_ALL, ""}, {"Something random", LV_SORT_RANDOM, 0, ""},
};
// (the long-form sources, whose orders mostly come back the same: their newest, then genres, each a
//  search on the site itself. A genre the site has nothing for, or that repeats a row, isn't shown.)
static const VRowDef VROWS_GENRES[] = {
  {"New", LV_SORT_LATEST, 0, ""}, {"MILF", LV_SORT_LATEST, 0, "milf"},
  {"Elf", LV_SORT_LATEST, 0, "elf"}, {"Maid", LV_SORT_LATEST, 0, "maid"}, {"Big breasts", LV_SORT_LATEST, 0, "big_breasts"},
  {"Harem", LV_SORT_LATEST, 0, "harem"}, {"Romance", LV_SORT_LATEST, 0, "romance"},
};
static VRowDef VROWS[VB_ROWS];
static int vb_nrows = 5;
static int vsource_site(int k);
// (the rows for a source: genres for the long-form ones (episode sites, XVideos, Rule34Video's
//  hentai), the five orders for the rest)
static void vrows_for(int src) {
  int site = src >= 0 ? vsource_site(src) : -1, kind = site >= 0 ? LV_SITES[site].kind : -1;
  const char *tags = src >= 0 ? VSRC[src].tags : "";
  int genres = kind == BK_HWORLD || kind == BK_HCLOUD || kind == BK_HCITY || kind == BK_XV || kind == BK_HMOON || kind == BK_HGASM || kind == BK_MIO || kind == BK_HMAMA ||
               (kind == BK_KVS && tags && !strcmp(tags, "hentai"));
  const VRowDef *from = genres ? VROWS_GENRES : VROWS_ORDERS;
  vb_nrows = genres ? (int)(sizeof VROWS_GENRES / sizeof *VROWS_GENRES) : (int)(sizeof VROWS_ORDERS / sizeof *VROWS_ORDERS);
  if (vb_nrows > VB_ROWS) vb_nrows = VB_ROWS;
  for (int r = 0; r < VB_ROWS; r++) VROWS[r] = r < vb_nrows ? from[r] : (VRowDef){"", 0, 0, ""};
}
// (the words a row asks for: the source's and the row's genre; Rule34Video's tag page takes one tag,
//  the genre's in place of the source's)
static void vrow_tags(int src, int r, char *out, size_t cap) {
  const char *st = src >= 0 ? VSRC[src].tags : "", *gt = VROWS[r].tag ? VROWS[r].tag : "";
  int site = src >= 0 ? vsource_site(src) : -1;
  if (gt[0] && site >= 0 && LV_SITES[site].kind == BK_KVS) snprintf(out, cap, "%s", gt);
  else snprintf(out, cap, "%s%s%s", st ? st : "", st && st[0] && gt[0] ? " " : "", gt);
}
typedef struct {
  LvPost *p;
  int n, state; // 0 to ask, 1 asked, 2 here, 3 failed
  char err[96];
  PicRef pic[VB_PER];     // (per card: its picture, in vb_tray)
  signed char ts[VB_PER]; // per card: 0 nothing, 1 asked, 2 here, 3 failed
  int dup; // (the same videos as a row above: a source that orders them all alike; not shown)
  LvPost *ex; int nex;    // (an episode site: the other episodes of a show whose first is a card)
  short epc[VB_PER];      // (per card: how many episodes its show has here, 1 for one)
  unsigned at[VB_PER];    // (per card: the frame its picture came, for its fade-in)
  int rg;                 // (its cards' order changed (one hidden): pictures asked before are for other cards)
  int pv;                 // (pr worked out for this wres_ver)
  unsigned char pr[VB_PER]; // (per card: how far it was watched, 1-255; 0 not started)
} VRow;

#define VB_SHOW 14 // (cards in a row; the next place is its All tile: the whole of it in the Browser)
static VRow vrows[VB_ROWS];
// (a card's picture, to draw; one that's made room for others is asked for again)
static vita2d_texture *vb_tex(VRow *w, int k) {
  if (k < 0 || k >= VB_PER) return NULL;
  vita2d_texture *t = tray_tex(&vb_tray, w->pic[k]);
  if (!t && w->ts[k] == 2) w->ts[k] = 0;
  return t;
}
static struct { int r, k, rg, state; vita2d_texture *t; unsigned at, used; } vb_big[3]; // (state: 0 free, 1 asked, 2 here, 3 failed, 4 being made)
static int vb_row, vb_col[VB_ROWS + 1];
static float vb_y, vb_x[VB_ROWS + 1]; // (the view: how far down; each row: how far along; [VB_ROWS]: Up next)
// (where each source was left: its row and each row's card, put back when it's opened again)
static struct { int set, row, col[VB_ROWS + 1]; } vb_mem[VSRC_MAX];
static int upnext_n(void), upnext_state(int j), upnext_len(int j); // (favs.c: the favourite videos, "Up next")
static vita2d_texture *upnext_tex(int j, int w, int h);
static const char *upnext_title(int j);
static void upnext_play(int j), upnext_take(void);
static pthread_cond_t vbcv = PTHREAD_COND_INITIALIZER;
static volatile int vb_gen;
static int vb_thread_on;
// (the thread's work and results)
typedef struct { int row, card, gen, rg, big; LvPixels px; } VbDone; // (big: the banner's, not the card's)
static VbDone vb_done[16];
static int nvb_done;
static struct { int row, card; } vb_want[24];
static int nvb_want;
static struct { int row, gen; LvPost *p; int n; char err[96]; int ready, append; } vb_list; // (append: more of a row already shown)
// (the worker hands a row's posts to the drawing thread: the whole list, or a part to add to it)
static void vb_publish(int row, int gen, LvPost *p, int n, const char *err, int append) {
  pthread_mutex_lock(&vbmx);
  while (vb_list.ready && worker_run) pthread_cond_wait(&vbcv, &vbmx); // (woken when it's taken, not looking every 10 ms)
  vb_list.row = row; vb_list.gen = gen; vb_list.p = p; vb_list.n = n; vb_list.ready = 1; vb_list.append = append;
  snprintf(vb_list.err, sizeof vb_list.err, "%s", err ? err : "");
  pthread_mutex_unlock(&vbmx);
}

// (a row's search answered in the last minute, kept: the rows of a source that answers every order
//  with the same page (HentaiOcean's feed, 440 KB) fetch it once, not once a row)
static struct { char url[1024]; uint8_t *b; size_t n; uint64_t at; } vbc[2];
static pthread_mutex_t vbc_mx = PTHREAD_MUTEX_INITIALIZER;
static int vb_cache_get(const char *u, uint8_t **b, size_t *n) {
  int got = 0;
  uint64_t now = sceKernelGetProcessTimeWide();
  pthread_mutex_lock(&vbc_mx);
  for (int k = 0; k < 2 && !got; k++)
    if (vbc[k].b && now - vbc[k].at < 60000000ull && strlen(u) < sizeof vbc[k].url && !strcmp(vbc[k].url, u)) {
      uint8_t *c = malloc(vbc[k].n + 1);
      if (c) { memcpy(c, vbc[k].b, vbc[k].n + 1); *b = c; *n = vbc[k].n; got = 1; }
    }
  pthread_mutex_unlock(&vbc_mx);
  return got;
}
static void vb_cache_put(const char *u, const uint8_t *b, size_t n) {
  if (strlen(u) >= sizeof vbc[0].url || n > (2u << 20)) return;
  uint8_t *c = malloc(n + 1);
  if (!c) return;
  memcpy(c, b, n); c[n] = 0;
  pthread_mutex_lock(&vbc_mx);
  int k = vbc[0].at <= vbc[1].at ? 0 : 1; // (the older one goes)
  free(vbc[k].b);
  snprintf(vbc[k].url, sizeof vbc[k].url, "%s", u); vbc[k].b = c; vbc[k].n = n; vbc[k].at = sceKernelGetProcessTimeWide();
  pthread_mutex_unlock(&vbc_mx);
}
static void *vb_main(void *arg) {
  pin_to_core(2); // (off the drawing thread's core)
  // (the first thread: the rows' lists first, pictures when there are none to fetch; the other two:
  //  pictures only (the banner, the cards), never held up behind a list or an episode site's checks)
  int helper = arg != NULL;
  LvHttp *h = lv_http_new();
  LvHttp *h2 = lv_http_new(); // (a second connection: episode pages checked two at a time)
  while (worker_run) {
    pthread_mutex_lock(&vbmx);
    int job = -1, card = -2, big = 0, gen = vb_gen, src = vb_src;
    while (worker_run) {
      gen = vb_gen;
      src = vb_src;
      // the first row's list, then the banner, then the cards on screen, then the other rows' lists
      // (the row being looked at first): pictures show before every list is in (on an episode site
      // each list is a page check per episode)
      job = -1;
      if (!helper && src >= 0 && vrows[0].state == 0 && !vb_list.ready) { job = 0; vrows[0].state = 1; break; }
      for (int b = 0; b < 3 && !big; b++) if (vb_big[b].state == 1) { vb_big[b].state = 4; big = 1; job = vb_big[b].r; card = vb_big[b].k; }
      if (big) break;
      if (nvb_want) { job = vb_want[nvb_want - 1].row; card = vb_want[nvb_want - 1].card; nvb_want--; break; }
      // (the other rows' lists only while the video browser is on screen: not fetched and checked
      //  in the background while something else is looked at, or a video from it streams)
      int episodes = 0;
      { int st2 = src >= 0 ? vsource_site(src) : -1; episodes = st2 >= 0 && lv_site_checks_items(&LV_SITES[st2]); }
      (void)episodes;
      for (int d = 0; d < vb_nrows && src >= 0 && !vb_list.ready && screen == S_VIDEOS && !helper; d++) {
        int r = (vb_row < vb_nrows ? vb_row : 0) + d;
        if (r >= vb_nrows) r -= vb_nrows;
        if (vrows[r].state == 0) { job = r; vrows[r].state = 1; break; }
      }
      if (job >= 0) break;
      wait_work(&vbcv, &vbmx, h);
    }
    // the post's address, copied while held
    char url[1024] = "";
    if (card >= 0 && job >= 0 && vrows[job].p && card < vrows[job].n) snprintf(url, sizeof url, "%s", vrows[job].p[card].preview);
    int site = src >= 0 ? vsource_site(src) : -1;
    char key[200] = "", tags[200] = "";
    if (site >= 0) { snprintf(key, sizeof key, "%s", wkeys[site]); vrow_tags(src, job >= 0 ? job : 0, tags, sizeof tags); }
    int ratings = cfg.ratings;
    int rgen = job >= 0 && job < VB_ROWS ? vrows[job].rg : 0;
    pthread_mutex_unlock(&vbmx);
    if (!worker_run) break;
    if (card == -2) {
      // a row: its search
      if (site < 0) continue;
      char u[2048];
      LvSite sc = LV_SITES[site]; // (a copy: the list of sites can change on the drawing thread)
      lv_booru_url_ex(&sc, tags, ratings, VROWS[job].sort, VROWS[job].span, key, 1, u, sizeof u);
      uint8_t *b = NULL;
      size_t n = 0;
      const char *err = NULL;
      int st = vb_cache_get(u, &b, &n) ? 200 : -1;
      if (st != 200) { st = lv_http_get(h, u, &b, &n, 8u << 20, NULL, NULL, &err); if (st == 200 && b) vb_cache_put(u, b, n); }
      int count = 0;
      LvPost *got = st == 200 ? lv_booru_parse(&sc, (const char *)b, n, ratings, &count) : NULL;
      LOG("vb row %d: %s -> %d, %u bytes, %d posts\n", job, u, st, (unsigned)n, count);
      if (got && lv_site_checks_items(&sc)) {
        // (an episode site: each one's page is read first, a few at a time, and those that pass are
        //  shown as they come: the row's first cards after a few pages, not after all of them)
        int shown_n = 0;
        for (int pos = 0, step = 2; pos < count; pos += step, step = 4) {
          int m = count - pos < step ? count - pos : step; // (two first: something to see soonest)
          // (off screen: paused here until it's back, or another source is opened)
          pthread_mutex_lock(&vbmx);
          while (worker_run && gen == vb_gen && screen != S_VIDEOS && shown_n > 0) pthread_cond_wait(&vbcv, &vbmx);
          pthread_mutex_unlock(&vbmx);
          if (gen != vb_gen || shown_n >= VB_PER) { for (int k = pos; k < count; k++) { LvPost *q = &got[k]; free(q->preview); free(q->sample); free(q->file); free(q->page); free(q->source); free(q->tags); } break; }
          LvPost *part = malloc(m * sizeof *part);
          if (!part) { for (int k = pos; k < pos + m; k++) { LvPost *q = &got[k]; free(q->preview); free(q->sample); free(q->file); free(q->page); free(q->source); free(q->tags); } continue; }
          memcpy(part, got + pos, m * sizeof *part);
          int ok = check_items2(h, h2, &sc, part, m, &vb_gen, gen), kept = 0;
          LOG("vb row %d: checked %d of %d\n", job, ok, m);
          for (int k = 0; k < ok; k++) {
            if (lv_post_is_video(&part[k]) && shown_n + kept < VB_PER) part[kept++] = part[k];
            else { LvPost *q = &part[k]; free(q->preview); free(q->sample); free(q->file); free(q->page); free(q->source); free(q->tags); }
          }
          if (kept) { vb_publish(job, gen, part, kept, "", shown_n > 0); shown_n += kept; }
          else free(part);
        }
        free(got); // (the posts went on in parts, or were freed)
        if (!shown_n) vb_publish(job, gen, NULL, 0, st == 200 ? "Nothing here could be shown" : err && err[0] ? err : "No answer from the site", 0);
        free(b);
        continue;
      }
      // (videos only: some sites' video tags also have pictures)
      int kept = 0;
      for (int k = 0; got && k < count; k++) {
        if (lv_post_is_video(&got[k]) && kept < VB_PER) got[kept++] = got[k];
        else { LvPost *q = &got[k]; free(q->preview); free(q->sample); free(q->file); free(q->page); free(q->source); free(q->tags); }
      }
      const char *why = st == 200 ? (got ? "" : "The site's answer couldn't be read") : err && err[0] ? err : "No answer from the site";
      if (b && strstr((const char *)b, "Just a moment")) why = "The site is asking for a browser check";
      vb_publish(job, gen, got, kept, why, 0);
      free(b);
      continue;
    }
    if (!url[0]) { // (no picture to fetch: said so, not a loading card for ever)
      pthread_mutex_lock(&vbmx);
      if (gen == vb_gen && !big && card >= 0 && card < VB_PER && job >= 0 && job < VB_ROWS && vrows[job].rg == rgen) vrows[job].ts[card] = 3;
      if (big) for (int b = 0; b < 3; b++) if (vb_big[b].state == 4 && vb_big[b].r == job && vb_big[b].k == card) vb_big[b].state = 3;
      pthread_mutex_unlock(&vbmx);
      continue;
    }
    // a card's preview (or the banner's), at exactly its size
    uint8_t *b = NULL;
    size_t n = 0;
    VbDone d = {job, card, gen, rgen, big, {0}};
    int fetched = 0, st = pv_cache_get(url, &b, &n) ? 200 : -1; // (seen before: from the card)
    if (st != 200) { st = lv_http_get(h, url, &b, &n, 4u << 20, NULL, NULL, NULL); fetched = 1; }
    if (st == 200) {
      if (decode_exact(b, n, big ? VB_BW : VB_PW, big ? VB_BH : VB_PH, &d.px) != 0) d.px.rgba = NULL;
      else if (fetched) pv_cache_put(url, b, n);
    }
    free(b);
    pthread_mutex_lock(&vbmx);
    if (nvb_done < 16 && gen == vb_gen && vrows[job].rg == rgen) vb_done[nvb_done++] = d;
    else {
      free(d.px.rgba);
      if (big) for (int b = 0; b < 3; b++) if (vb_big[b].state == 4 && vb_big[b].r == job && vb_big[b].k == card) vb_big[b].state = 0;
      // (no room to hand it over: asked again later, not left loading for ever)
      if (gen == vb_gen && !big && card < VB_PER && vrows[job].rg == rgen && vrows[job].ts[card] == 1) vrows[job].ts[card] = 0;
    }
    pthread_mutex_unlock(&vbmx);
  }
  lv_http_free(h);
  if (h2) lv_http_free(h2);
  return NULL;
}
// ---- the last source's rows, kept: back to it, it's all there at once ----
// (its lists as they were, and its pictures while the other source's haven't needed their room; another
//  source opened after, or memory short, and they're let go)
static struct { int src; VRow rows[VB_ROWS]; } vb_kept = {-1};
static void vb_kept_drop(void) {
  if (vb_kept.src < 0) return;
  for (int r = 0; r < VB_ROWS; r++) {
    VRow *w = &vb_kept.rows[r];
    for (int k = 0; k < VB_PER; k++) tray_let(&vb_tray, w->pic[k]);
    lv_posts_free(w->p, w->n); lv_posts_free(w->ex, w->nex);
  }
  memset(vb_kept.rows, 0, sizeof vb_kept.rows); vb_kept.src = -1;
}
// (the banner's pictures let go: other rows, or memory needed)
static void vb_big_drop(void) {
  for (int b = 0; b < 3; b++) { release_tex(vb_big[b].t); memset(&vb_big[b], 0, sizeof vb_big[b]); }
}
static void vb_clear(void) {
  for (int r = 0; r < VB_ROWS; r++) {
    for (int k = 0; k < VB_PER; k++) { tray_let(&vb_tray, vrows[r].pic[k]); vrows[r].pic[k] = (PicRef){0}; vrows[r].ts[k] = 0; }
    lv_posts_free(vrows[r].p, vrows[r].n);
    lv_posts_free(vrows[r].ex, vrows[r].nex); vrows[r].ex = NULL; vrows[r].nex = 0;
    vrows[r].p = NULL; vrows[r].n = 0; vrows[r].state = 0; vrows[r].err[0] = 0;
    vb_col[r] = 0; vb_x[r] = 0;
  }
  vb_big_drop();
  vb_row = 0;
  vb_y = 0;
}
static int vb_key_src = -1; // (a source that needs your API key, asked for: opened once it's typed)
static void vbd_close(void);
// (short clips, not episodes: shown as the Browser's own grid, fast, as the photos are)
static int vsource_short(int k) {
  int site = vsource_site(k);
  if (site < 0) return 0;
  int kind = LV_SITES[site].kind;
  if (kind == BK_XV || kind == BK_HWORLD || kind == BK_HCLOUD || kind == BK_HCITY || kind == BK_HOCEAN || kind == BK_HMOON || kind == BK_HGASM || kind == BK_MIO || kind == BK_HMAMA) return 0;
  return !strstr(vsource_tags(k), "longest");
}
static int vb_last_clip = -1; // (the Clips kind: back to the source last looked at)
static int vb_pref_of(int want_short); // (browser_setup.c: the default chosen for that kind, -1 none)
static int vb_first_of(int want_short) {
  int n = nvsources();
  if (want_short && vb_last_clip >= 0 && vb_last_clip < n && vsource_short(vb_last_clip)) return vb_last_clip;
  { int p = vb_pref_of(want_short); if (p >= 0) return p; }
  for (int k = 0; k < n; k++) if (vsource_short(k) == want_short && !vsource_blocked(k)) return k;
  return -1;
}
static void vb_open_grid(int k) {
  int site = vsource_site(k);
  vb_last_clip = k;
  wq_stash_now(); // (the photo Browser's own search kept aside)
  wq_hidden = 1;
  wvgrid = k;
  vb_src = k; vb_cur = k;
  cfg.site = site;
  snprintf(cfg.wquery, sizeof cfg.wquery, "%s", vsource_tags(k));
  if (!LV_SITES[site].hot && cfg.wsort == LV_SORT_HOT) cfg.wsort = LV_SORT_LATEST;
  web_start();
  web_search();
  wscroll = wscroll_v = 0; wsel = 0;
  screen = S_WEB;
}
static void vb_open(int k) {
  vbd_close(); // (another source: no overview left open from the last)
  { int site = vsource_site(k);
    if (site >= 0 && LV_SITES[site].needs_key && !wkeys[site][0] && !ime_open) { // (its key first: your user ID, then the key)
      cfg.site = site; vb_key_src = k; sfx(SFX_OPEN);
      ime_start(10, "User ID (a number) for your API key", "", 0);
      return;
    } }
  if (vsource_short(k)) { vb_open_grid(k); return; }
  wvgrid = -1;
  lv_net_warm(); // (on a thread of its own; the rest on the worker that fetches)
  wlists_load();
  pthread_mutex_lock(&vbmx);
  vb_gen++;
  for (int i = 0; i < nvb_done; i++) free(vb_done[i].px.rgba);
  nvb_done = 0;
  nvb_want = 0;
  if (vb_list.ready) { lv_posts_free(vb_list.p, vb_list.n); vb_list.ready = 0; }
  if (vb_src >= 0 && vb_src < VSRC_MAX) { vb_mem[vb_src].set = 1; vb_mem[vb_src].row = vb_row; memcpy(vb_mem[vb_src].col, vb_col, sizeof vb_col); }
  // (back to the source kept: its rows taken out; the one left kept in its place)
  static VRow back[VB_ROWS]; int have_back = 0;
  if (vb_kept.src == k && k != vb_src) { memcpy(back, vb_kept.rows, sizeof back); have_back = 1; memset(vb_kept.rows, 0, sizeof vb_kept.rows); vb_kept.src = -1; }
  vb_kept_drop();
  if (vb_src >= 0 && vb_src != k && vrows[0].n) {
    for (int r = 0; r < VB_ROWS; r++) {
      VRow *w = &vrows[r];
      if (w->state == 1) w->state = 0; // (a list or pictures on their way: asked for again when it's back)
      for (int c = 0; c < VB_PER; c++) if (w->ts[c] == 1) w->ts[c] = 0;
    }
    memcpy(vb_kept.rows, vrows, sizeof vrows); vb_kept.src = vb_src;
    memset(vrows, 0, sizeof vrows);
  }
  vb_clear();
  vb_src = k;
  vrows_for(k);
  vb_cur = k;
  if (have_back) memcpy(vrows, back, sizeof vrows);
  if (k >= 0 && k < VSRC_MAX && vb_mem[k].set) { vb_row = vb_mem[k].row; memcpy(vb_col, vb_mem[k].col, sizeof vb_col); }
  pthread_cond_broadcast(&vbcv);
  pthread_mutex_unlock(&vbmx);
  if (!vb_thread_on) {
    pthread_t t;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 512 * 1024); // (it decodes previews)
    vb_thread_on = pthread_create(&t, &at, vb_main, NULL) == 0;
    if (vb_thread_on) { pthread_create(&t, &at, vb_main, (void *)1); pthread_create(&t, &at, vb_main, (void *)2); } // (two more: pictures only)
  }
  screen = S_VIDEOS;
}
// (on the drawing thread: lists and pictures in)
// (a row whose first videos are mostly those of a row above it: the source gives every order the same
//  list, so the row says nothing new and isn't shown. The first row is always shown.)
static int vb_same_post(const LvPost *a, const LvPost *b) {
  const char *x = a->page && a->page[0] ? a->page : a->file, *y = b->page && b->page[0] ? b->page : b->file;
  return x && y && !strcmp(x, y);
}
static void vb_dup_check(int r) {
  VRow *row = &vrows[r];
  row->dup = 0;
  if (r == 0 || row->n < 2) return;
  int m = row->n < 8 ? row->n : 8;
  for (int o = 0; o < r; o++) {
    VRow *up = &vrows[o];
    if (up->dup || up->state != 2 || !up->n) continue;
    int same = 0;
    for (int i = 0; i < m; i++) for (int j = 0; j < up->n && j < 24; j++) if (vb_same_post(&row->p[i], &up->p[j])) { same++; break; }
    if (same * 10 >= m * 6) { row->dup = 1; return; } // (six in ten or more: the same)
  }
}
// (a row's repeats taken out: the same video twice, or the same picture (a series' episodes a site
//  shows with one cover): one card for it, the row as short as it really is)
static void vb_dedupe(VRow *row) {
  int kept = 0;
  for (int i = 0; i < row->n; i++) {
    int rep = 0;
    for (int j = 0; j < kept && !rep; j++)
      rep = vb_same_post(&row->p[i], &row->p[j]) || (row->p[i].preview && row->p[j].preview && !strcmp(row->p[i].preview, row->p[j].preview));
    if (rep) { LvPost *q = &row->p[i]; free(q->preview); free(q->sample); free(q->file); free(q->page); free(q->source); free(q->tags); continue; }
    if (kept != i) row->p[kept] = row->p[i];
    kept++;
  }
  row->n = kept;
}
static void vb_title_of(const LvPost *p, char *out, size_t cap);
// A video's show and episode, from its name: "... Episode 8", "... Ep 3", "... Part 2", or on an
// episode site a plain number at its end. 0: not an episode.
static int vb_series(const LvPost *p, int episode_site, char *key, size_t cap, int *ep) {
  char t[200];
  vb_title_of(p, t, sizeof t);
  for (char *c = t; *c; c++) *c = (char)tolower((unsigned char)*c);
  size_t n = strlen(t);
  while (n && (t[n - 1] == ' ' || t[n - 1] == '-')) n--;
  size_t e = n;
  while (e && isdigit((unsigned char)t[e - 1])) e--;
  if (e == n || n - e > 3) return 0;
  int num = atoi(t + e);
  size_t k = e;
  while (k && (t[k - 1] == ' ' || t[k - 1] == '-')) k--;
  static const char *const WORD[] = {"episode", "ep.", "ep", "part", "#", NULL};
  int had = 0;
  for (int w = 0; WORD[w] && !had; w++) {
    size_t l = strlen(WORD[w]);
    if (k >= l && !strncmp(t + k - l, WORD[w], l) && (k == l || t[k - l - 1] == ' ')) { k -= l; had = 1; }
  }
  while (k && (t[k - 1] == ' ' || t[k - 1] == '-')) k--;
  if ((!had && !episode_site) || k < 3) return 0;
  snprintf(key, cap, "%.*s", (int)k, t);
  *ep = num;
  return 1;
}
static int vb_episode_site(void) { int st = vsource_site(vb_src); return st >= 0 && (lv_site_checks_items(&LV_SITES[st]) || LV_SITES[st].kind == BK_XV || LV_SITES[st].kind == BK_HMOON); }
// An episode site's row: one card a show, the others of it kept aside (from `from` on: what's new)
static void vb_group(VRow *row, int from) {
  int es = vb_episode_site();
  int kept = from;
  for (int i = from; i < row->n; i++) {
    char key[200], k2[200]; int ep, ep2, owner = -1;
    if (vb_series(&row->p[i], es, key, sizeof key, &ep))
      for (int j = 0; j < kept && owner < 0; j++) if (vb_series(&row->p[j], es, k2, sizeof k2, &ep2) && !strcmp(key, k2)) owner = j;
    if (owner >= 0) {
      LvPost *nx = realloc(row->ex, (row->nex + 1) * sizeof *nx);
      if (nx) { row->ex = nx; row->ex[row->nex++] = row->p[i]; if (owner < VB_PER) row->epc[owner]++; continue; }
    }
    if (kept != i) row->p[kept] = row->p[i];
    if (kept < VB_PER) row->epc[kept] = 1;
    kept++;
  }
  row->n = kept;
}
static int vb_row_shown(int r) { return r == VB_ROWS || (r < vb_nrows && !vrows[r].dup && !(vrows[r].state == 2 && !vrows[r].n && r > 0) && !(vrows[r].state == 3 && r > 0 && VROWS[r].tag && VROWS[r].tag[0])); }
static void vbh_filter(LvPost *p, int *n);
static void vb_take(void) {
  if (!vb_list.ready && !nvb_done) return; // (nothing come: no lock)
  pthread_mutex_lock(&vbmx);
  if (vb_list.ready) {
    if (vb_list.gen == vb_gen) vbh_filter(vb_list.p, &vb_list.n); // (those you've hidden: not shown)
    VRow *r = &vrows[vb_list.row];
    if (vb_list.gen == vb_gen && vb_list.append && r->p && vb_list.p) {
      // (more of a row: added at its end)
      LvPost *np = realloc(r->p, (r->n + vb_list.n) * sizeof *np);
      if (np) { int was = r->n; memcpy(np + r->n, vb_list.p, vb_list.n * sizeof *np); r->p = np; r->n += vb_list.n; free(vb_list.p); vb_dedupe(r); vb_group(r, was < r->n ? was : r->n); }
      else lv_posts_free(vb_list.p, vb_list.n);
      vb_dup_check(vb_list.row);
    } else if (vb_list.gen == vb_gen) {
      if (r->p) lv_posts_free(r->p, r->n);
      lv_posts_free(r->ex, r->nex); r->ex = NULL; r->nex = 0;
      r->p = vb_list.p; r->n = vb_list.n; r->state = vb_list.p ? 2 : 3;
      if (r->p) { vb_dedupe(r); vb_group(r, 0); }
      snprintf(r->err, sizeof r->err, "%s", vb_list.err);
      vb_dup_check(vb_list.row);
      for (int q = vb_list.row + 1; q < VB_ROWS; q++) if (vrows[q].state == 2) vb_dup_check(q); // (those below, again)
    } else lv_posts_free(vb_list.p, vb_list.n);
    vb_list.ready = 0;
    pthread_cond_broadcast(&vbcv);
  }
  // (four previews a frame at most: a row arriving at once is spread over a few frames, never one long one)
  int n = nvb_done < 4 ? nvb_done : 4;
  VbDone got[16];
  memcpy(got, vb_done, n * sizeof *got);
  memmove(vb_done, vb_done + n, (nvb_done - n) * sizeof *vb_done);
  nvb_done -= n;
  pthread_mutex_unlock(&vbmx);
  for (int k = 0; k < n; k++) {
    VbDone *d = &got[k];
    VRow *w = &vrows[d->row];
    int mine = d->gen == vb_gen && d->rg == w->rg; // (not for a card since hidden)
    if (d->big) {
      vita2d_texture *t = mine && d->px.rgba ? upload(&d->px) : NULL;
      pthread_mutex_lock(&vbmx);
      for (int b = 0; b < 3 && mine; b++) if (vb_big[b].state == 4 && vb_big[b].r == d->row && vb_big[b].k == d->card && vb_big[b].rg == d->rg) {
        vb_big[b].t = t; vb_big[b].state = t ? 2 : 3; vb_big[b].at = frame_no;
        t = NULL;
        break;
      }
      pthread_mutex_unlock(&vbmx);
      release_tex(t); // (nobody's any more)
    } else if (mine && d->card < VB_PER) {
      PicRef p = d->px.rgba ? tray_keep(&vb_tray, &d->px, VB_PH) : (PicRef){0};
      tray_let(&vb_tray, w->pic[d->card]);
      w->pic[d->card] = p; w->at[d->card] = frame_no;
      w->ts[d->card] = p.id ? 2 : d->px.rgba ? 0 : 3; // (no room just now: asked for again)
    }
    free(d->px.rgba);
  }
}
// The row a video was chosen from becomes the Browser's list, and the full view opens on it.
// Plays list[k] in the Browser's full view, the list (a row, or a show's episodes) its neighbours
static void vb_play_list(int r, const LvPost *list, int n, int k, int more);
static void vb_play(int r, int k) { vb_play_list(r, vrows[r].p, vrows[r].n, k, 1); }
static void vb_play_list(int r, const LvPost *list, int n, int k, int more) {
  int site = vsource_site(vb_src);
  if (site < 0 || k >= n || !list) return;
  pthread_mutex_lock(&wmx);
  wgen++;
  for (int i = 0; i < nwdone; i++) { free(wdone[i].px.rgba); free(wdone[i].a); free(wdone[i].b); }
  nwdone = 0;
  nwwant = 0;
  if (page_ready.ready) { lv_posts_free(page_ready.posts, page_ready.count); page_ready.ready = 0; page_ready.posts = NULL; }
  lv_posts_free(posts, nposts);
  posts = calloc(n + 1, sizeof *posts);
  signed char *ns = realloc(wstate, n + 1);
  short *nso = realloc(wslot_of, (n + 1) * sizeof *nso);
  if (ns) wstate = ns;
  if (nso) wslot_of = nso;
  nposts = 0;
  if (posts && ns && nso) {
    for (int i = 0; i < n; i++) { post_copy(&list[i], &posts[i]); wstate[i] = 0; wslot_of[i] = -1; }
    nposts = n;
  }
  grid_build(&wgrid, nposts, post_aspect);
  // (more of the same come as the grid scrolls, like any search)
  wq_stash_now(); // (the photo Browser's own search kept aside first)
  cfg.site = site;
  vrow_tags(vb_src, r, cfg.wquery, sizeof cfg.wquery);
  wq_hidden = 1; // (the row's own search: not shown in the Browser's search bar)
  cfg.wsort = VROWS[r].sort;
  cfg.wspan = VROWS[r].span;
  job_q.site = site; job_q.ratings = cfg.ratings; job_q.sort = cfg.wsort; job_q.span = cfg.wspan;
  snprintf(job_q.q, sizeof job_q.q, "%s", cfg.wquery);
  snprintf(job_q.key, sizeof job_q.key, "%s", wkeys[site]);
  snprintf(job_q.hidden, sizeof job_q.hidden, "%s", whidden);
  wpage = 1; wend = !more; werr[0] = 0; wloading = 0; list_want = 0; // (a show's episodes: those only, no more pages)
  big_cancel = 1;
  pthread_mutex_unlock(&wmx);
  web_start();
  web_clear_textures();
  wscroll = wscroll_v = 0;
  if (!nposts) return;
  wsel = k;
  wdetails = 0; wdetails_y = 0; wchrome_until = frame_no + 180;
  wv_back = S_VIDEOS;
  screen = S_WEBVIEW;
  wv_show(k);
}

// (the video browser left: the previews waiting dropped, asked again when it's back)
static void vb_drop_wants(void) {
  pthread_mutex_lock(&vbmx);
  for (int k = 0; k < nvb_want; k++) { int r = vb_want[k].row, c = vb_want[k].card; if (r >= 0 && r < VB_ROWS && c >= 0 && c < VB_PER && vrows[r].ts[c] == 1) vrows[r].ts[c] = 0; }
  nvb_want = 0;
  pthread_mutex_unlock(&vbmx);
}
// A card's picture asked for. The list is taken from its end (the last asked, first), so asking again
// for one still waiting moves it to the end: each frame asks in order of need, least first, and the
// one looked at comes first. Full: the least needed (the oldest) gives way.
static void vb_ask(int r, int k) {
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n || k >= VB_PER) return;
  if (vrows[r].ts[k] == 2 && !tray_find(&vb_tray, vrows[r].pic[k])) vrows[r].ts[k] = 0;
  if (vrows[r].ts[k] > 1 || (vb_tray.full_at && frame_no - vb_tray.full_at < 30)) return;
  pthread_mutex_lock(&vbmx);
  if (vrows[r].ts[k] == 1) { // (waiting: to the end)
    for (int i = 0; i < nvb_want - 1; i++)
      if (vb_want[i].row == r && vb_want[i].card == k) { memmove(vb_want + i, vb_want + i + 1, (nvb_want - 1 - i) * sizeof *vb_want); vb_want[nvb_want - 1].row = r; vb_want[nvb_want - 1].card = k; break; }
    pthread_mutex_unlock(&vbmx); // (no wake: it's already been asked; being fetched, or in the list)
    return;
  }
  if (nvb_want >= 24) {
    int r0 = vb_want[0].row, c0 = vb_want[0].card;
    if (r0 >= 0 && r0 < VB_ROWS && c0 >= 0 && c0 < VB_PER && vrows[r0].ts[c0] == 1) vrows[r0].ts[c0] = 0;
    memmove(vb_want, vb_want + 1, (nvb_want - 1) * sizeof *vb_want); nvb_want--;
  }
  vb_want[nvb_want].row = r; vb_want[nvb_want].card = k; nvb_want++; vrows[r].ts[k] = 1;
  pthread_cond_broadcast(&vbcv);
  pthread_mutex_unlock(&vbmx);
}
// (a row's cards from lo to hi asked for from the outside in: c, the one nearest the eye, asked last,
//  so fetched first, then its neighbours either side, and so on)
static void vb_ask_around(int r, int lo, int hi, int c) {
  if (r < 0 || r >= VB_ROWS) return;
  if (hi >= vrows[r].n) hi = vrows[r].n - 1;
  if (hi >= VB_PER) hi = VB_PER - 1;
  if (lo < 0) lo = 0;
  if (lo > hi) return;
  if (c < lo) c = lo;
  if (c > hi) c = hi;
  int far = c - lo > hi - c ? c - lo : hi - c;
  for (int d = far; d >= 1; d--) { if (c + d <= hi) vb_ask(r, c + d); if (c - d >= lo) vb_ask(r, c - d); }
  vb_ask(r, c);
}
// Each frame, every picture wanted, least needed first (so fetched last): the rows either side of the
// chosen one, ready before they're scrolled to; the chosen row's next cards out of sight; the other
// rows on screen, from the middle of the screen out; then the chosen row's cards on screen, from the
// chosen card out. hh: the banner's height, the rows under it unseen.
static void vb_plan(float hh) {
  int idx[VB_ROWS], n = 0, cur = -1;
  for (int r = 0; r < VB_ROWS; r++) { idx[r] = -1; if (vb_row_shown(r) && r < vb_nrows) { if (r == vb_row) cur = n; idx[r] = n++; } }
  const float step = VB_CW + 12, mid = W / 2.0f;
  // (the first cards a row shows: from where it's scrolled to)
  #define VB_FIRST(r) (vb_x[r] - 30 - VB_CW < 0 ? 0 : (int)((vb_x[r] - 30 - VB_CW) / step) + 1)

  #define VB_LAST(r) ((int)((vb_x[r] + W - 30) / step))
  // the neighbours, a screenful each
  for (int r = 0; r < VB_ROWS; r++) {
    if (idx[r] < 0 || vrows[r].state != 2 || cur < 0 || abs(idx[r] - cur) != 1) continue;
    vb_ask_around(r, VB_FIRST(r), VB_LAST(r), vb_col[r]);
  }
  for (int k = 0; k < 5; k++) vb_ask(0, 4 - k); // (the first row's first: the banner's when nothing's chosen)
  if (vb_row < VB_ROWS && vrows[vb_row].state == 2) for (int k = VB_LAST(vb_row) + 3; k > VB_LAST(vb_row); k--) vb_ask(vb_row, k);
  // the rows on screen
  for (int pass = 0; pass < 2; pass++)
    for (int r = 0; r < VB_ROWS; r++) {
      if (idx[r] < 0 || vrows[r].state != 2 || (pass == 0) == (r == vb_row)) continue;
      float ry = HERO_H - 4 + idx[r] * (VB_CH + 52) - vb_y;
      if (ry > H || ry + VB_CH + 40 < hh) continue;
      int c = r == vb_row ? vb_col[r] : (int)((vb_x[r] + mid - 30 - VB_CW / 2.0f) / step + 0.5f);
      vb_ask_around(r, VB_FIRST(r), VB_LAST(r), c);
    }
  #undef VB_FIRST
  #undef VB_LAST
}


// The banner's picture of a row's card asked for: the one drawn longest ago makes room (one being made
// is left alone)
static void vb_big_ask(int r, int k) {
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n) return;
  int to = -1;
  for (int b = 0; b < 3; b++) {
    if (vb_big[b].state && vb_big[b].r == r && vb_big[b].k == k && vb_big[b].rg == vrows[r].rg) return;
    if (vb_big[b].state != 4 && (to < 0 || vb_big[b].used < vb_big[to].used)) to = b;
  }
  if (to < 0 || (vb_big[to].t && frame_no - vb_big[to].used < 2)) return;
  pthread_mutex_lock(&vbmx);
  release_tex(vb_big[to].t);
  vb_big[to].t = NULL; vb_big[to].r = r; vb_big[to].k = k; vb_big[to].rg = vrows[r].rg; vb_big[to].used = frame_no; vb_big[to].state = 1;
  pthread_cond_broadcast(&vbcv);
  pthread_mutex_unlock(&vbmx);
}
// Drawn over a box, its own pixels one for one: a part of it, closer in by z (1 as it is) and moved across
// by pan (-1 to 1 of what's spare), the banner's slow drift. Just come, it fades in over the card's own
// picture, stretched to the same place. 0: neither's here.
static int vb_big_draw(int r, int k, float x, float y, float w, float h, float a, float z, float pan) {
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n) return 0;
  int b = 0;
  while (b < 3 && !(vb_big[b].state == 2 && vb_big[b].r == r && vb_big[b].k == k && vb_big[b].rg == vrows[r].rg)) b++;
  vita2d_texture *t[2] = {vb_tex(&vrows[r], k), b < 3 ? vb_big[b].t : NULL};
  float in_ = b < 3 ? fminf(1, (frame_no - vb_big[b].at) / 14.0f) : 0;
  if (b < 3) vb_big[b].used = frame_no;
  if (!t[0]) in_ = 1;
  if (BAD1(x) || BAD1(w) || BAD1(h)) return 1;
  float x1 = floorf(x + w + 0.5f);
  x = floorf(x + 0.5f); w = x1 - x;
  for (int j = 0; j < 2 && x < W && w >= 1 && h >= 1; j++) {
    if (!t[j] || (j == 0 && in_ >= 1 && t[1])) continue;
    float tw = vita2d_texture_get_width(t[j]), th = vita2d_texture_get_height(t[j]);
    float s = fmaxf(fmaxf(VB_BW / tw, VB_BH / th), fmaxf(w / tw, h / th)) * z, sx = (tw - w / s) / 2 * (1 + pan), sy = (th - h / s) * 0.3f;
    if (s == 1) { sx = floorf(sx); sy = floorf(sy); }
    vita2d_draw_texture_tint_part_scale(t[j], x, y, sx, sy, w / s, h / s, s, s, RGBA(255, 255, 255, (int)(255 * a * (j ? in_ : 1))));
  }
  return t[0] || t[1];
}

// (a video's name from its page's address: "/videos/some-title-1" as "Some title 1")
static void vb_title_of(const LvPost *p, char *out, size_t cap) {
  const char *pg = p && p->page ? p->page : "";
  size_t pl = strlen(pg); while (pl && pg[pl - 1] == '/') pl--;
  size_t ps = pl; while (ps && pg[ps - 1] != '/') ps--;
  // (an address ending in its language, ".../title/english", or a bare number: the part before)
  static const char *const LANG[] = {"english", "eng", "en", "raw", "sub", "dub", "subbed", "dubbed", "uncensored", NULL};
  for (int tries = 0; tries < 2 && ps > 1; tries++) {
    int skip = 1;
    for (size_t i = ps; i < pl; i++) if (!isdigit((unsigned char)pg[i])) skip = 0;
    for (int k = 0; LANG[k] && !skip; k++) if (pl - ps == strlen(LANG[k]) && !strncasecmp(pg + ps, LANG[k], pl - ps)) skip = 1;
    if (!skip) break;
    pl = ps - 1; ps = pl; while (ps && pg[ps - 1] != '/') ps--;
  }
  size_t j = 0;
  for (size_t i = ps; i < pl && j < cap - 1 && pg[i] != '?' && pg[i] != '.'; i++) out[j++] = pg[i] == '-' || pg[i] == '_' ? ' ' : pg[i];
  out[j] = 0;
  // (an address like /posts/123 or /video/123 names no title: then its first few tags, spelled out)
  static const char *const GENERIC[] = {"posts", "post", "video", "videos", "watch", "view", "show", "play", "index", "index php", "page", "embed", "v", "p", NULL};
  for (int k = 0; GENERIC[k]; k++) if (!strcasecmp(out, GENERIC[k])) { out[0] = 0; break; }
  if (!out[0] && p && p->tags) {
    char tg[400]; snprintf(tg, sizeof tg, "%s", p->tags);
    int n = 0; j = 0;
    for (char *t = strtok(tg, " "); t && n < 3; t = strtok(NULL, " ")) {
      if (strlen(t) < 3 || strchr(t, ':') || strstr(t, "video") || strstr(t, "sound") || strstr(t, "animated") || strstr(t, "res")) continue;
      for (const char *c = j ? ", " : ""; *c && j < cap - 1; c++) out[j++] = *c;
      for (const char *c = t; *c && j < cap - 1; c++) out[j++] = *c == '_' ? ' ' : *c;
      n++;
    }
    out[j] = 0;
  }
  if (out[0]) out[0] = (char)toupper((unsigned char)out[0]);
}
static int vb_all_row = -1; static float vb_all_scroll; static unsigned vb_all_at; // (All: the row's window, over the page)
static int vb_lock; static int vb_free; static float vb_vy; static int vb_free_x[VB_ROWS + 1]; // (a row moved by touch: stays where it was left until the D-pad moves in it) // (a touch: locked to across or down; scrolled freely by it)
static void draw_vb_all(void);
// ----- a video's overview, opened from its card: its picture, its name, its episodes (a show's, on an
//       episode site), and Play, Favourite, Save (or an Offline copy for a long one) -----
static int vbd_on, vbd_row, vbd_card, vbd_sel, vbd_focus, vbd_btn, vbd_n;
static unsigned vbd_at;
static LvPost *vbd_eps; // (copies: the episodes in order, or the one video)
static int vbd_epn[64];
static void vbd_close(void) { lv_posts_free(vbd_eps, vbd_n); vbd_eps = NULL; vbd_n = 0; vbd_on = 0; }
static void vb_detail_open(int r, int k) {
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n) return;
  vbd_close();
  VRow *row = &vrows[r];
  int es = vb_episode_site();
  char key[200], k2[200]; int ep;
  int is_show = vb_series(&row->p[k], es, key, sizeof key, &ep);
  // the show's episodes here: this card's, and those kept aside with the same name
  int cap = 1 + row->nex; LvPost *l = calloc(cap + 1, sizeof *l); int n = 0;
  if (!l) return;
  post_copy(&row->p[k], &l[n]); vbd_epn[n] = is_show ? ep : 0; n++;
  for (int i = 0; is_show && i < row->nex && n < 64; i++) { int e2; if (vb_series(&row->ex[i], es, k2, sizeof k2, &e2) && !strcmp(key, k2)) { post_copy(&row->ex[i], &l[n]); vbd_epn[n] = e2; n++; } }
  for (int a = 1; a < n; a++) for (int b = a; b > 0 && vbd_epn[b - 1] > vbd_epn[b]; b--) { // (in episode order)
    LvPost t = l[b]; l[b] = l[b - 1]; l[b - 1] = t; int te = vbd_epn[b]; vbd_epn[b] = vbd_epn[b - 1]; vbd_epn[b - 1] = te; }
  vbd_eps = l; vbd_n = n; vbd_row = r; vbd_card = k; vbd_sel = 0; vbd_focus = 0; vbd_btn = 0;
  vbd_on = 1; vbd_at = frame_no; sfx(SFX_OPEN);
}
// (a round Play button: its disc, light on top, the triangle; at: when it was tapped (0 not), from
//  which it swells and settles, a ring and a flash bursting out, the triangle leaping forward)
#define PLAY_POP 12
static void play_disc(float cx, float cy, float r, int pressed, unsigned at) {
  float pu = at ? fminf(1, (frame_no - at) / (float)PLAY_POP) : 1;
  float sc = pressed ? 0.88f : at ? 1 + 0.24f * sinf(pu * 3.14159f) * (1 - pu * 0.4f) : 1;
  if (at) {
    pop_ring_at(at, cx, cy, r, ACC);
    circle(cx, cy, r * (1 + pu * 1.6f), with_alpha(TEXT, (int)(70 * (1 - pu) * (1 - pu)))); // (the flash)
  }
  circle(cx, cy + 2, r * sc, RGBA(0, 0, 0, 90));
  circle(cx, cy, r * sc, at ? mix_col(ACC, TEXT, 0.25f * (1 - pu)) : ACC);
  circle(cx, cy - r * 0.3f * sc, r * 0.62f * sc, RGBA(255, 255, 255, 50));
  float lead = at ? 7 * sinf(pu * 3.14159f) : 0;
  vc_tri(cx - 3 + lead, cy, r * 0.5f * sc, RGBA(20, 12, 16, 255));
}
static unsigned vbd_play_at; // (the overview's Play tapped: it pops, then plays)
static void vbd_act(int b) {
  int site = vsource_site(vb_src);
  const LvPost *p = &vbd_eps[vbd_sel];
  if (b == 1) { if (site >= 0) fav_toggle_video(p, site); return; }
  int r = vbd_row, sel = vbd_sel, n = vbd_n;
  LvPost *l = vbd_eps; vbd_eps = NULL; vbd_n = 0; vbd_on = 0; // (handed to the full view as its list)
  vb_play_list(r, l, n, sel, 0);
  lv_posts_free(l, n);
  if (b == 2 && screen == S_WEBVIEW) { if (wv_is_long()) wv_offline(); else sw_open(); }
}
static void draw_vb_detail(void) {
  if (!vbd_eps || vbd_n <= 0) { vbd_close(); vbd_play_at = 0; return; }
  if (vbd_play_at && frame_no - vbd_play_at >= PLAY_POP) { vbd_play_at = 0; vbd_act(0); return; }
  const LvPost *p = &vbd_eps[vbd_sel];
  float e = fminf(1, (frame_no - vbd_at) / 16.0f); e = 1 - (1 - e) * (1 - e) * (1 - e);
  vita2d_draw_rectangle(0, 0, W, H, RGBA(8, 6, 10, 255));
  // the picture: the card's, over the right of the page, fading into it
  const float px0 = W * 0.40f, ph = 300;
  vb_big_ask(vbd_row, vbd_card);
  vb_big_draw(vbd_row, vbd_card, px0 + (1 - e) * 30, 0, W - px0, ph, e, 1, 0);
  grad(px0, 0, 240, ph, RGBA(8, 6, 10, 255), 255, 0, 1);
  grad(0, ph - 110, W, 110, RGBA(8, 6, 10, 255), 0, 255, 0);
  // back
  circle(36, 34, 20, with_alpha(SURF2, 220)); icon("back", 36, 34, TEXT);
  if (hit(10, 8, 56, 56)) { sfx(SFX_BACK); vbd_close(); return; }
  // its name (two lines), what it is
  char tt[200]; vb_title_of(p, tt, sizeof tt); if (!tt[0]) snprintf(tt, sizeof tt, "Video");
  { int maxw = (int)px0 - 20; char l1[200]; const char *rest = NULL;
    if (text_w(26, tt) <= maxw) snprintf(l1, sizeof l1, "%s", tt);
    else { size_t cut = 0; for (size_t i = 0; tt[i]; i++) if (tt[i] == ' ') { char tr[200]; snprintf(tr, sizeof tr, "%.*s", (int)i, tt); if (text_w(26, tr) > maxw) break; cut = i; }
           if (!cut) cut = strlen(tt);
           snprintf(l1, sizeof l1, "%.*s", (int)cut, tt); rest = tt[cut] ? tt + cut + 1 : NULL; }
    for (int o = 0; o < 2; o++) { text_fit(30 + o, 100, TEXT, 26, l1, maxw); if (rest) text_fit(30 + o, 132, TEXT, 26, rest, maxw); } }
  { char meta[160], len[24] = ""; int site = vsource_site(vb_src);
    if (p->duration > 0) { int d = p->duration; snprintf(len, sizeof len, d >= 3600 ? "%d:%02d:%02d" : "%d:%02d", d >= 3600 ? d / 3600 : d / 60, d >= 3600 ? d / 60 % 60 : d % 60, d % 60); }
    snprintf(meta, sizeof meta, "%s%s%s%s%s", vbd_n > 1 ? "" : "", len, len[0] ? "  ·  " : "", site >= 0 ? LV_SITES[site].name : "", "");
    if (vbd_n > 1) { char m2[200]; snprintf(m2, sizeof m2, "%d episodes  ·  %s", vbd_n, meta); text(30, 162, DIM, 15, m2); }
    else text(30, 162, DIM, 15, meta); }
  // the buttons: Play, Favourite, Save (Offline for a long one)
  int fav = fav_find(0, p->page) >= 0; // (0: a video)
  int site = vsource_site(vb_src), longv = site >= 0 && lv_is_long(&LV_SITES[site], p);
  const char *bl[3] = {vbd_n > 1 ? "Play this episode" : "Play", fav ? "♥ Favourite" : "♡ Favourite", longv ? "↓ Offline copy" : "↓ Save"};
  float bx = 30, by = 200;
  for (int b = 0; b < 3; b++) {
    int bw = text_w(16, bl[b]) + (b == 0 ? 64 : 36), on = vbd_focus == 0 && vbd_btn == b;
    float lift = (1 - e) * (20 + b * 10);
    unsigned bg = b == 0 ? ACC : fav && b == 1 ? mix_col(SURF2, ACC, 0.45f) : SURF2;
    // (Play, tapped: the pill swells and a glow runs out from it, the triangle leaps; then it plays)
    float pu = b == 0 && vbd_play_at ? fminf(1, (frame_no - vbd_play_at) / (float)PLAY_POP) : 0;
    float sw2 = b == 0 && vbd_play_at ? 6 * sinf(pu * 3.14159f) : 0;
    if (b == 0 && vbd_play_at) for (int g = 3; g >= 1; g--) rrect_round(bx - g * 5 * pu - sw2, by + lift - g * 5 * pu - sw2, bw + g * 10 * pu + 2 * sw2, 44 + g * 10 * pu + 2 * sw2, 22 + g * 5 * pu + sw2, with_alpha(ACC, (int)(60 * (1 - pu) / g)));
    rrect_round(bx - sw2, by + 3 + lift - sw2, bw + 2 * sw2, 44 + 2 * sw2, 22 + sw2, RGBA(0, 0, 0, 90));
    rrect_round(bx - sw2, by + lift - sw2, bw + 2 * sw2, 44 + 2 * sw2, 22 + sw2, b == 0 && vbd_play_at ? mix_col(bg, TEXT, 0.3f * (1 - pu)) : bg);
    rrect_round(bx + 3 - sw2, by + 2 + lift - sw2, bw - 6 + 2 * sw2, 16, 8, RGBA(255, 255, 255, 30));
    if (b == 0) vc_tri(bx + 26 + 8 * sinf(pu * 3.14159f), by + 22 + lift, 10, RGBA(20, 12, 16, 255));
    text(bx + (b == 0 ? 44 : 18), by + 29 + lift, b == 0 ? RGBA(20, 12, 16, 255) : TEXT, 16, bl[b]);
    if (on) focus_ring(bx, by + lift, bw, 44);
    if (!vbd_play_at && hit((int)bx, (int)by, bw, 44)) { vbd_focus = 0; vbd_btn = b; sfx(SFX_SELECT); if (b == 0) vbd_play_at = frame_no ? frame_no : 1; else { vbd_act(b); return; } }
    bx += bw + 12;
  }
  // the episodes: numbered pills, the chosen one lit
  if (vbd_n > 1) {
    text(30, 290, TEXT, 18, "Episodes");
    const int cols = 8, pw = 100, phh = 40, gx = 30, gy = 306;
    for (int i = 0; i < vbd_n; i++) {
      float x = gx + (i % cols) * (pw + 10), y = gy + (i / cols) * (phh + 10);
      if (y > H - 20) break;
      int on = i == vbd_sel;
      rrect_round(x, y, pw, phh, 14, on ? with_alpha(ACC, 230) : SURF2);
      char el[24]; if (vbd_epn[i] > 0) snprintf(el, sizeof el, "Ep %d", vbd_epn[i]); else snprintf(el, sizeof el, "%d", i + 1);
      text_center((int)(x + pw / 2), (int)y + 26, on ? RGBA(20, 12, 16, 255) : TEXT, 15, el);
      if (on && vbd_focus == 1) focus_ring(x, y, pw, phh);
      if (hit((int)x, (int)y, pw, phh)) { if (vbd_sel == i) { sfx(SFX_SELECT); vbd_act(0); return; } vbd_sel = i; vbd_focus = 1; sfx(SFX_TICK); }
    }
  }
  // the buttons on the pad
  if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_BACK); vbd_close(); return; }
  if (in.pressed & SCE_CTRL_DOWN && vbd_n > 1) { if (vbd_focus == 0) vbd_focus = 1; else if (vbd_sel + 8 < vbd_n) vbd_sel += 8; sfx(SFX_TICK); }
  if (in.pressed & SCE_CTRL_UP) { if (vbd_focus == 1 && vbd_sel >= 8) vbd_sel -= 8; else vbd_focus = 0; sfx(SFX_TICK); }
  if (in.pressed & SCE_CTRL_RIGHT) { int b0 = vbd_btn, s0 = vbd_sel; if (vbd_focus == 0) vbd_btn = vbd_btn < 2 ? vbd_btn + 1 : 2; else if (vbd_sel + 1 < vbd_n) vbd_sel++; if (b0 != vbd_btn || s0 != vbd_sel) sfx(SFX_TICK); else sfx_bump(); }
  if (in.pressed & SCE_CTRL_LEFT) { int b0 = vbd_btn, s0 = vbd_sel; if (vbd_focus == 0) vbd_btn = vbd_btn > 0 ? vbd_btn - 1 : 0; else if (vbd_sel > 0) vbd_sel--; if (b0 != vbd_btn || s0 != vbd_sel) sfx(SFX_TICK); else sfx_bump(); }
  if ((in.pressed & SCE_CTRL_CROSS) && !vbd_play_at) { sfx(SFX_SELECT); int b = vbd_focus == 1 ? 0 : vbd_btn; if (b == 0) vbd_play_at = frame_no ? frame_no : 1; else { vbd_act(b); return; } }
  if (in.pressed & SCE_CTRL_TRIANGLE) { vbd_act(1); }
}
// (how far a card's video was watched in the Browser: 1-255, 0 not started or its length not known)
static int vb_prog(VRow *row, int k) {
  if (row->pv != wres_ver) {
    row->pv = wres_ver;
    for (int i = 0; i < row->n && i < VB_PER; i++) {
      int w = wres_find(wres_key(&row->p[i]));
      long long f = w >= 0 && wres[w].dur > 0 ? 1 + 254LL * wres[w].secs / wres[w].dur : 0;
      row->pr[i] = (unsigned char)(f > 255 ? 255 : f);
    }
  }
  return k >= 0 && k < VB_PER && k < row->n ? row->pr[k] : 0;
}
// (a row's icon, by what it is: a genre, the newest, at random, the most liked this week, month, ever)
static const char *vb_row_icon(int r) {
  const VRowDef *d = &VROWS[r];
  if (d->tag && d->tag[0]) return "tag";
  if (d->sort == LV_SORT_LATEST) return "sparkle";
  if (d->sort == LV_SORT_RANDOM) return "shuffle";
  if (d->span == LV_SPAN_WEEK) return "flame";
  if (d->span == LV_SPAN_MONTH) return "calendar";
  return "crown";
}
// A row's heading: its icon, its name; the chosen row's also "See all ›" at the right (its All)
static int vb_row_head(int r, int ry, const char *ic, const char *title, int see_all) {
  int on = r == vb_row;
  unsigned col = on ? TEXT : DIM;
  icon_sc(ic, 41, ry + 13, 0.8f, on ? ACC : DIM);
  text(58, ry + 20, col, 18, title);
  if (!see_all) return 0;
  static int sa_row = -1; static unsigned sa_at;
  if (on && sa_row != r) { sa_row = r; sa_at = frame_no; }
  if (!on) return 0;
  float e = fminf(1, (frame_no - sa_at) / 12.0f); e = 1 - (1 - e) * (1 - e);
  const char *s = "See all";
  int sw = text_w(14, s), x = W - 30 - sw - 14 + (int)((1 - e) * 16);
  text(x, ry + 19, with_alpha(DIM, (int)(255 * e)), 14, s);
  icon_sc("chev_r", x + sw + 8, ry + 14, 0.6f, with_alpha(DIM, (int)(255 * e)));
  return hit(x - 10, ry, sw + 34, 30) && in.tap_y > 0;
}
// ---- videos hidden from the catalogue (ux0:data/LWDV00001/vb_hidden.txt: a hash of each one's
//      address a line, the newest last); never shown in its rows again ----
#define VBH_MAX 512
static unsigned vbh[VBH_MAX];
static int nvbh, vbh_loaded;
static unsigned vbh_hash(const LvPost *p) {
  unsigned h = 2166136261u;
  for (const char *c = wres_key(p); *c; c++) h = (h ^ (unsigned char)*c) * 16777619u;
  return h ? h : 1;
}
static void vbh_load(void) {
  if (vbh_loaded) return;
  vbh_loaded = 1;
  FILE *f = fopen(DATA "/vb_hidden.txt", "r");
  if (!f) return;
  char line[32];
  while (nvbh < VBH_MAX && fgets(line, sizeof line, f)) { unsigned h = (unsigned)strtoul(line, NULL, 16); if (h) vbh[nvbh++] = h; }
  fclose(f);
}
static int vbh_has(const LvPost *p) {
  vbh_load();
  if (!nvbh) return 0;
  unsigned h = vbh_hash(p);
  for (int i = 0; i < nvbh; i++) if (vbh[i] == h) return 1;
  return 0;
}
static void vbh_add(const LvPost *p) {
  if (vbh_has(p)) return;
  if (nvbh >= VBH_MAX) { memmove(vbh, vbh + 1, (VBH_MAX - 1) * sizeof *vbh); nvbh--; } // (full: the oldest forgotten)
  vbh[nvbh++] = vbh_hash(p);
  MemF f = {0};
  for (int i = 0; i < nvbh; i++) mf_printf(&f, "%08x\n", vbh[i]);
  file_save(DATA "/vb_hidden.txt", &f);
}
// (a list just come: the hidden ones taken out of it)
static void vbh_filter(LvPost *p, int *n) {
  vbh_load();
  if (!p || !nvbh) return;
  int kept = 0;
  for (int i = 0; i < *n; i++) {
    if (vbh_has(&p[i])) { LvPost *q = &p[i]; free(q->preview); free(q->sample); free(q->file); free(q->page); free(q->source); free(q->tags); continue; }
    if (kept != i) p[kept] = p[i];
    kept++;
  }
  *n = kept;
}
// (a card taken out of its row, there and then: its picture let go, those after it moved up)
static void vb_row_remove(int r, int k) {
  VRow *row = &vrows[r];
  if (k < 0 || k >= row->n) return;
  int j = 0;
  for (int i = 0; i < nvb_want; i++) if (vb_want[i].row != r) vb_want[j++] = vb_want[i]; // (its pictures asked: for other cards now)
  nvb_want = j;
  row->rg++;
  for (int c = 0; c < VB_PER; c++) if (row->ts[c] == 1) row->ts[c] = 0;
  LvPost *q = &row->p[k]; free(q->preview); free(q->sample); free(q->file); free(q->page); free(q->source); free(q->tags);
  memmove(row->p + k, row->p + k + 1, (row->n - k - 1) * sizeof *row->p);
  if (k < VB_PER) {
    tray_let(&vb_tray, row->pic[k]);
    int m = VB_PER - k - 1;
    memmove(row->pic + k, row->pic + k + 1, m * sizeof *row->pic); row->pic[VB_PER - 1] = (PicRef){0};
    memmove(row->ts + k, row->ts + k + 1, m * sizeof *row->ts); row->ts[VB_PER - 1] = 0;
    memmove(row->epc + k, row->epc + k + 1, m * sizeof *row->epc); row->epc[VB_PER - 1] = 1;
    memmove(row->at + k, row->at + k + 1, m * sizeof *row->at);
  }
  row->n--;
  row->pv = 0;
  vb_big_drop();
}
static void vb_hide(int r, int k) {
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n) return;
  LvPost key; memset(&key, 0, sizeof key);
  post_copy(&vrows[r].p[k], &key);
  vbh_add(&key);
  pthread_mutex_lock(&vbmx);
  for (int q = 0; q < VB_ROWS; q++) // (the same video in other rows too)
    for (int i = vrows[q].n - 1; i >= 0; i--) if (vb_same_post(&vrows[q].p[i], &key)) vb_row_remove(q, i);
  pthread_cond_broadcast(&vbcv);
  pthread_mutex_unlock(&vbmx);
  free(key.preview); free(key.sample); free(key.file); free(key.page); free(key.source); free(key.tags); // (a copy on the stack: its strings only)

  if (vb_col[r] > 0 && vb_col[r] >= vrows[r].n) vb_col[r] = vrows[r].n ? vrows[r].n - 1 : 0;
}
// ---- quick actions: a card held still (or △ on it): a sheet comes up with what can be done with it ----
static int vbq_on, vbq_row, vbq_card, vbq_sel; static unsigned vbq_at, vbq_close_at;
static void vb_quick_open(int r, int k) {
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n) return;
  vbq_on = 1; vbq_row = r; vbq_card = k; vbq_sel = 0; vbq_at = frame_no; vbq_close_at = 0;
  sfx(SFX_MORE);
}
static void vb_quick_close(void) { if (vbq_on && !vbq_close_at) { vbq_close_at = frame_no ? frame_no : 1; sfx(SFX_CLOSE); } }
// (what it does: 0 play, 1 overview, 2 favourite, 3 save, 4 hide)
static void vb_quick_act(int a) {
  int r = vbq_row, k = vbq_card, site = vsource_site(vb_src);
  vbq_on = 0; vbq_close_at = 0;
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n) return;
  switch (a) {
    case 0: sfx(SFX_SELECT); vb_play(r, k); break;
    case 1: vb_detail_open(r, k); break;
    case 2: if (site >= 0) { sfx(SFX_TOGGLE); fav_toggle_video(&vrows[r].p[k], site); } break;
    case 3: if (is_saved(&vrows[r].p[k])) { say("Already in your vault"); break; }
            sfx(SFX_SELECT); vb_play(r, k);
            if (screen == S_WEBVIEW) { if (wv_is_long()) wv_offline(); else sw_open(); }
            break;
    case 4: sfx(SFX_DELETE); vb_hide(r, k); say("Hidden: it won't be shown in the catalogue again"); break;
  }
}
static void draw_vb_quick(void) {
  if (!vbq_on) return;
  if (vbq_row < 0 || vbq_row >= VB_ROWS || vbq_card >= vrows[vbq_row].n) { vbq_on = 0; return; }
  float e = fminf(1, (frame_no - vbq_at) / 16.0f), ec = vbq_close_at ? fminf(1, (frame_no - vbq_close_at) / 10.0f) : 0;
  if (vbq_close_at && ec >= 1) { vbq_on = 0; vbq_close_at = 0; return; }
  float eo = 1 - (1 - e) * (1 - e) * (1 - e); // (coming up: eases out)
  float sp = e < 1 ? 1 + 0.06f * sinf(e * 3.14159f) * (1 - e) : 1; // (a little overshoot as it lands)
  float vis = eo * (1 - ec * ec);
  VRow *row = &vrows[vbq_row]; const LvPost *p = &row->p[vbq_card];
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(150 * vis)));
  const int n = 5, ih = 46, pw = 440;
  int saved = is_saved(p), fav = fav_find(0, p->page) >= 0;
  const char *lab[5] = {vb_prog(row, vbq_card) ? "Resume" : "Play", "Details", fav ? "Remove from Favourites" : "Add to Favourites", saved ? "In your vault" : "Save to vault", "Hide this video"};
  const char *ic[5] = {"play_fill", "info", fav ? "heart_fill" : "heart", saved ? "check" : "save", "eye_off"};
  float ph = 96 + n * ih + 14, px = (W - pw) / 2.0f, py = H - ph - 18 + (1 - vis) * (ph * 0.5f);
  // (the panel: glass, its picture and name at the top)
  float cx = px + pw / 2, cyy = py + ph / 2;
  float w2 = pw * sp, h2 = ph * sp;
  glass_ex(cx - w2 / 2, cyy - h2 / 2, w2, h2, 1, 22);
  vita2d_texture *t = vb_tex(row, vbq_card);
  if (t) draw_cover_round(t, px + 16, py + 14, 120, 68, 10, RGBA(255, 255, 255, (int)(255 * vis)));
  else rrect(px + 16, py + 14, 120, 68, 10, SURF);
  char tt[160]; vb_title_of(p, tt, sizeof tt); if (!tt[0]) snprintf(tt, sizeof tt, "Video");
  text_fade(150, (int)py + 42, TEXT, 18, tt, pw - 150, mix_col(SURF2, ACC, 0.32f), 2);
  { char sub[80] = ""; int site = vsource_site(vb_src);
    if (p->duration > 0) snprintf(sub, sizeof sub, "%d:%02d  \xc2\xb7  %s", p->duration / 60, p->duration % 60, site >= 0 ? LV_SITES[site].name : "");
    else snprintf(sub, sizeof sub, "%s", site >= 0 ? LV_SITES[site].name : "");
    text(150, (int)py + 66, DIM, 13, sub); }
  // (the actions: each slides in a moment after the one above)
  for (int i = 0; i < n; i++) {
    float ie = fminf(1, fmaxf(0, (frame_no - vbq_at - 3 - i * 2) / 12.0f)); ie = 1 - (1 - ie) * (1 - ie);
    float iy = py + 96 + i * ih + (1 - ie) * 14, a = ie * (1 - ec);
    int on = i == vbq_sel;
    if (on) rrect_round(px + 10, iy, pw - 20, ih - 6, 14, with_alpha(i == 4 ? ACC2 : ACC, (int)(60 * a)));
    unsigned col = with_alpha(i == 4 ? ACC2 : i == 3 && saved ? DIM : TEXT, (int)(255 * a));
    icon_sc(ic[i], px + 36, iy + (ih - 6) / 2.0f, 0.85f, i == 2 && fav ? with_alpha(ACC, (int)(255 * a)) : col);
    text(px + 62, (int)(iy + (ih - 6) / 2.0f + 6), col, 16, lab[i]);
    if (on && !in.touching) focus_ring(px + 10, iy, pw - 20, ih - 6);
    if (!vbq_close_at && e >= 1 && hit((int)px + 10, (int)iy, pw - 20, ih - 6)) { vbq_sel = i; vb_quick_act(i); return; }
  }
  if (vbq_close_at || e < 0.5f) return;
  if (in.tap && !(in.tap_x >= px && in.tap_x < px + pw && in.tap_y >= py && in.tap_y < py + ph)) { vb_quick_close(); return; } // (outside: closed)
  if (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE)) { vb_quick_close(); return; }
  if (in.pressed & SCE_CTRL_DOWN) { if (vbq_sel < n - 1) { vbq_sel++; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_UP) { if (vbq_sel > 0) { vbq_sel--; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_CROSS) vb_quick_act(vbq_sel);
}
static void draw_videos(void) {
  if (!VROWS[0].title) vrows_for(vb_src); // (the rows not made yet: this source's)
  Input vb_keep = in; // (All's window open: the page under it gets no input)
  if (vb_all_row >= 0 || vbq_on) { memset(&in, 0, sizeof in); in.now = vb_keep.now; }
  // (a touch: across a row, or up and down the page, whichever it moves along first)
  if (!in.touching) vb_lock = 0;
  else if (!vb_lock && (fabsf((float)(in.tx - in.down_x)) > 12 || fabsf((float)(in.ty - in.down_y)) > 12)) vb_lock = fabsf((float)(in.tx - in.down_x)) > fabsf((float)(in.ty - in.down_y)) ? 1 : 2;
  vb_take();
  upnext_take();
  { // (back on screen after being away: the worker carries on with what it paused)
    static unsigned seen;
    if (frame_no - seen > 2) { pthread_mutex_lock(&vbmx); pthread_cond_broadcast(&vbcv); pthread_mutex_unlock(&vbmx); }
    seen = frame_no;
  }
  if (vbd_on) { draw_vb_detail(); draw_bar(); in = vb_keep; return; } // (a video's overview, over the page)
  int nup = upnext_n();
  if (vb_row > VB_ROWS || (vb_row == VB_ROWS && !nup)) vb_row = 0;
  vita2d_draw_rectangle(0, 0, W, H, RGBA(8, 6, 10, 255));
  const VSource *src = &VSRC[vb_src < 0 ? 0 : vb_src];
  int site = vsource_site(vb_src);
  // where the view is: the chosen row in sight (the banner scrolls away as rows go down)
  int vis = 0; // (the chosen row's place among those shown)
  for (int r = 0; r < vb_row && r < VB_ROWS; r++) vis += vb_row_shown(r);
  float target = vb_row == 0 ? 0 : HERO_H - 4 + vis * (VB_CH + 52) - 196 - 6; // (the chosen row just under the banner)
  int nshown_rows = 0;
  for (int r = 0; r < VB_ROWS; r++) nshown_rows += vb_row_shown(r);
  float vmax = HERO_H - 4 + (nshown_rows + (nup ? 1 : 0)) * (VB_CH + 52) - (H - BAR) + 20;
  if (vmax < 0) vmax = 0;
  if (in.touching && vb_lock == 2) { vb_y -= in.drag_dy; vb_vy = 0; vb_free = 1; }
  else if (in.flicked && vb_lock == 2) vb_vy = -in.fvy * 1.2f;
  if (vb_free) {
    vb_y += vb_vy * ft; vb_vy *= decay(0.93f);
    if (vb_y < 0) { vb_y = 0; vb_vy = 0; } if (vb_y > vmax) { vb_y = vmax; vb_vy = 0; }
    // (the row nearest the middle of the view becomes the chosen one, for the buttons)
    if (!in.touching) { int best = 0, k = 0; float bd = 1e9f;
      for (int r = 0; r < VB_ROWS; r++) if (vb_row_shown(r)) { float ry = HERO_H - 4 + k * (VB_CH + 52) + VB_CH / 2 - vb_y; float d = fabsf(ry - H / 2); if (d < bd) { bd = d; best = r; } k++; }
      if (vb_y < 60) best = 0;
      vb_row = best; }
  } else { // (to the chosen row on a spring: it carries on a touch past and settles back)
    static float vb_sv;
    vb_sv = (vb_sv + (target - vb_y) * 0.045f * ft) * decay(0.8f);
    vb_y += vb_sv * ft;
    if (fabsf(target - vb_y) < 0.3f && fabsf(vb_sv) < 0.2f) { vb_y = target; vb_sv = 0; }
  }
  // (the banner stays at the top: as the rows go up it shrinks to HERO_MIN, then they pass under it)
  const float HERO_MIN = 196;
  float hh = HERO_H - floorf(fminf(fmaxf(vb_y, 0), HERO_H - HERO_MIN)), shrink = HERO_H - hh;
  float y0 = 0;
  // ---- the top: the chosen video, its picture over the right half (its own shape, not stretched),
  //      fading into the page at its left; its name big, its tags as glass chips, Play ----
  VRow *r0 = &vrows[0];
  VRow *hr = vb_row < VB_ROWS && vrows[vb_row].n ? &vrows[vb_row] : r0;
  int hk = vb_row < VB_ROWS && vrows[vb_row].n ? vb_col[vb_row] : 0;
  if (hk >= hr->n) hk = hr->n ? hr->n - 1 : 0;
  int hrow = hr == r0 ? 0 : vb_row;
  // ---- the rows ----
  int ry = (int)(-vb_y) + HERO_H - 4; // (the rows scroll; the banner over them stays)
  for (int r = 0; r < VB_ROWS; r++) {
    VRow *row = &vrows[r];
    if (!vb_row_shown(r)) continue; // (the same as a row above, a genre with nothing, or one this source hasn't)
    ry += VB_CH + 52;
    int ry0 = ry - (VB_CH + 52); // (this row's top)
    #define ry ry0
    if (ry > H || ry + VB_CH + 52 < hh) continue; // (below the screen, or wholly under the banner)
    if (vb_row_head(r, ry, vb_row_icon(r), VROWS[r].title, row->state == 2 && row->n > 0) && in.tap_y < H - BAR && in.tap_y > hh) { sfx(SFX_OPEN); vb_all_row = r; vb_all_scroll = 0; vb_all_at = frame_no; in.tap = 0; }
    if (row->state == 3) { text(30, ry + 60, FAINT, 14, row->err[0] ? row->err : "Nothing here"); continue; }
    if (row->state < 2) { for (int k = 0; k < 5; k++) skeleton(30 + k * (VB_CW + 12), ry + 32, VB_CW, VB_CH, 10); spinner(30 + VB_CW / 2, ry + 32 + VB_CH / 2, 12); if (r == vb_row && !in.touching) focus_ring(30, ry + 32, VB_CW, VB_CH); continue; } // (the ring on its first while it loads)
    if (!row->n) { text(30, ry + 60, FAINT, 14, "No videos here"); continue; }
    if (vb_col[r] > (row->n < VB_SHOW ? row->n : VB_SHOW)) vb_col[r] = row->n < VB_SHOW ? row->n : VB_SHOW; // (a remembered place past a shorter list; its last place is All)
    // (the chosen card kept in sight)
    float want = vb_col[r] * (VB_CW + 12) - (W - 60 - VB_CW) / 2.0f;
    if (want < 0) want = 0;
    int held = in.touching && vb_lock == 1 && in.down_y > fmaxf(ry, hh) && in.down_y < ry + VB_CH + 40;
    // (dragged across: it follows the finger; let go, it carries on and slows by itself, no snapping
    //  back; the card nearest the middle becomes the chosen one as it goes)
    static float vb_xv[VB_ROWS + 1];
    int mxc = row->n < VB_SHOW ? row->n : VB_SHOW;
    float xmax = mxc * (VB_CW + 12) - (W - 60 - VB_CW) / 2.0f; if (xmax < 0) xmax = 0;
    if (held) { vb_x[r] -= in.drag_dx; vb_xv[r] = -in.drag_dx / fmaxf(ft, 0.5f); vb_row = r; }
    else if (fabsf(vb_xv[r]) > 0.4f) {
      vb_x[r] += vb_xv[r] * ft; vb_xv[r] *= decay(0.93f);
      if (vb_x[r] < 0) { vb_x[r] = 0; vb_xv[r] = 0; } if (vb_x[r] > xmax) { vb_x[r] = xmax; vb_xv[r] = 0; }
    } else if (r == vb_row && in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_UP | SCE_CTRL_DOWN)) vb_xv[r] = 0;
    if (held || fabsf(vb_xv[r]) > 0.4f) { int c = (int)((vb_x[r] + (W - 60 - VB_CW) / 2.0f) / (VB_CW + 12) + 0.5f); vb_col[r] = c < 0 ? 0 : c > mxc ? mxc : c; vb_free_x[r] = 1; }
    else if (!vb_free_x[r] && (r == vb_row || vb_x[r] > want + W)) vb_x[r] += (want - vb_x[r]) * ease(0.25f);
    // (the chosen card lifts: it grows, a shadow under it, and its neighbours step aside to make room;
    //  each card eases up and down by itself, so moving along is a wave, not a jump)
    static float vb_lift[VB_ROWS + 1][VB_SHOW + 1];
    float lsum = 0, lpre = 0;
    for (int k = 0; k <= mxc; k++) {
      float tg = r == vb_row && k == vb_col[r] && !in.touching ? 1 : 0;
      vb_lift[r][k] += (tg - vb_lift[r][k]) * (eco_on ? 1 : ease(0.24f));
      if (fabsf(vb_lift[r][k] - tg) < 0.004f) vb_lift[r][k] = tg;
      lsum += vb_lift[r][k];
    }
    const float PART = 12; // (how far each neighbour steps aside)
    for (int k = 0; k < row->n && k < VB_SHOW; k++) {
      float L = vb_lift[r][k], shift = PART * (lpre - (lsum - lpre - L));
      lpre += L;
      float x0 = 30 + k * (VB_CW + 12) - floorf(vb_x[r] + 0.5f), x = x0 + shift;
      if (x > W + 20 || x + VB_CW < -20) continue;
      int on = r == vb_row && k == vb_col[r] && !in.touching;
      float cy0 = ry + 32, gx = (VB_PW - VB_CW) / 2.0f * L, gy = (VB_PH - VB_CH) / 2.0f * L; // (up to its picture's own size)
      float X = x - gx, Y = cy0 - gy - 2.5f * L, CW = VB_CW + 2 * gx, CH = VB_CH + 2 * gy, cy = Y;
      if (L > 0.01f) { // (its shadow: a soft one wide, a darker one close)
        rrect(X - 4 * L, Y + 10 * L, CW + 8 * L, CH, 16, RGBA(0, 0, 0, (int)(45 * L)));
        rrect(X + 2, Y + 6 * L, CW - 4, CH, 12, RGBA(0, 0, 0, (int)(90 * L)));
      }
      vita2d_texture *t = vb_tex(row, k);
      if (t) {
        // (just come: it fades in over its placeholder, settling from a touch smaller)
        float fa = fminf(1, (frame_no - row->at[k]) / 14.0f); fa = 1 - (1 - fa) * (1 - fa);
        if (eco_on) fa = 1;
        if (fa < 1) skeleton(X, Y, CW, CH, 10);
        float pop = 0.95f + 0.05f * fa, dw = CW * pop, dh = CH * pop;
        draw_cover(t, X + (CW - dw) / 2, Y + (CH - dh) / 2, dw, dh, RGBA(255, 255, 255, (int)(255 * fa)));
      } else if (k < VB_PER && row->ts[k] == 1) { skeleton(X, Y, CW, CH, 10); spinner(X + CW / 2, Y + CH / 2, 10); }
      else rrect(X, Y, CW, CH, 10, SURF);
      if (on && L > 0.5f) focus_ring(X, Y, CW, CH);
      // the play badge, the kind
      circle(X + 22, cy + CH - 20, 14, RGBA(0, 0, 0, 150));
      vc_tri(X + 21, cy + CH - 20, 7, TEXT); // (its triangle centred in the disc)
      char e[8];
      snprintf(e, sizeof e, "%s", row->p[k].ext);
      for (char *c = e; *c; c++) *c = (char)toupper((unsigned char)*c);
      rrect(X + CW - text_w(11, e) - 18, cy + 8, text_w(11, e) + 12, 18, 9, RGBA(0, 0, 0, 150));
      text(X + CW - text_w(11, e) - 12, cy + 21, TEXT, 11, e);
      if (k < VB_PER && row->epc[k] > 1) { char eb[24]; snprintf(eb, sizeof eb, "%d episodes", row->epc[k]); int ew = text_w(11, eb) + 14; rrect(X + CW - ew - 8, cy + CH - 28, ew, 20, 10, with_alpha(ACC, 220)); text(X + CW - ew - 1, cy + CH - 14, RGBA(20, 12, 16, 255), 11, eb); }
      // (already in the vault: a glass "In vault" badge at its top left)
      if (is_saved(&row->p[k])) {
        const char *iv = "In vault"; int iw = text_w(11, iv) + 30;
        glass_ex(X + 8, cy + 8, iw, 20, 1, 10);
        circle(X + 19, cy + 18, 6, ACC);
        icon_sc("check", X + 19, cy + 18, 0.42f, RGBA(20, 12, 16, 255));
        text(X + 29, cy + 22, TEXT, 11, iv);
      }
      // (watched part way in the Browser: how far, a bar along its foot)
      { int pr = vb_prog(row, k);
        if (pr) { float bw = CW - 24; rrect(X + 12, cy + CH - 6, bw, 3, 1.5f, RGBA(255, 255, 255, 60)); rrect(X + 12, cy + CH - 6, fmaxf(3, bw * pr / 255.0f), 3, 1.5f, ACC); } }
      // (held still on it: its quick actions)
      charge_at(vb_all_row < 0 && in.down_x >= x0 && in.down_x < x0 + VB_CW && in.down_y >= cy0 && in.down_y < cy0 + VB_CH && in.down_y > hh && in.down_y < H - BAR);
      if (in.touching && !in.moved && vb_all_row < 0 && frame_no - in.down_frame == 24 && in.down_x >= x0 && in.down_x < x0 + VB_CW && in.down_y >= cy0 && in.down_y < cy0 + VB_CH && in.down_y > hh && in.down_y < H - BAR) { charge_end(); in.moved = 1; vb_row = r; vb_col[r] = k; vb_quick_open(r, k); }
      if (hit((int)x0, (int)cy0, VB_CW, VB_CH) && in.tap_y < H - BAR && in.tap_y > hh) { vb_row = r; vb_col[r] = k; sfx(SFX_SELECT); vb_detail_open(r, k); return; }
    }
    // the All tile at the end: the whole row as a grid in the Browser
    {
      int k = row->n < VB_SHOW ? row->n : VB_SHOW;
      float x = 30 + k * (VB_CW + 12) - floorf(vb_x[r] + 0.5f) + PART * lpre, cy = ry + 32;

      if (x < W && x + VB_CW > 0) {
        int on = r == vb_row && vb_col[r] == k && !in.touching;
        glass_ex(x, cy, VB_CW, VB_CH, 1, 24); // (a squircle: gently rounded corners, not a pill's)
        circle(x + VB_CW / 2, cy + 38, 20, with_alpha(ACC, on ? 255 : 120));
        icon("grid", x + VB_CW / 2, cy + 38, on ? RGBA(20, 12, 16, 255) : TEXT);
        text_center((int)(x + VB_CW / 2), (int)cy + 80, TEXT, 16, "All");
        text_center((int)(x + VB_CW / 2), (int)cy + 98, FAINT, 11, VROWS[r].title);
        if (on) focus_ring(x, cy, VB_CW, VB_CH);
        if (hit((int)x, (int)cy, VB_CW, VB_CH) && in.tap_y < H - BAR && in.tap_y > hh) { vb_row = r; vb_col[r] = k; sfx(SFX_OPEN); vb_all_row = r; vb_all_scroll = 0; vb_all_at = frame_no; }
      }
    }
    #undef ry
  }
  // (ry: where Up next goes, below the last row shown)
  // ---- Up next: the favourite videos, after the rows ----
  if (nup) {
    const int r = VB_ROWS;
    if (ry < H && ry + VB_CH + 40 > hh) {
      vb_row_head(r, ry, "heart", "Up next \u00b7 your Favourites", 0);
      float want = vb_col[r] * (VB_CW + 12) - (W - 60 - VB_CW) / 2.0f;
      if (want < 0) want = 0;
      if (in.touching && vb_lock == 1 && in.down_y > ry && in.down_y < ry + VB_CH + 40) { vb_x[r] -= in.drag_dx; vb_row = r; if (in.moved) { int c = (int)((vb_x[r] + (W - 60 - VB_CW) / 2.0f) / (VB_CW + 12) + 0.5f); vb_col[r] = c < 0 ? 0 : c >= nup ? (nup ? nup - 1 : 0) : c; } }
      else if (r == vb_row) vb_x[r] += (want - vb_x[r]) * ease(0.25f);
      for (int k = 0; k < nup; k++) {
        float x = 30 + k * (VB_CW + 12) - floorf(vb_x[r] + 0.5f), cy = ry + 32;
        if (x > W || x + VB_CW < 0) continue;
        int on = r == vb_row && k == vb_col[r] && !in.touching;
        vita2d_texture *t = upnext_tex(k, VB_CW, VB_CH);
        if (t) draw_cover(t, x, cy, VB_CW, VB_CH, RGBA(255, 255, 255, 255));
        else if (upnext_state(k) == 3) rrect(x, cy, VB_CW, VB_CH, 10, SURF);
        else { skeleton(x, cy, VB_CW, VB_CH, 10); spinner(x + VB_CW / 2, cy + VB_CH / 2, 10); }
        grad(x, cy + VB_CH - 50, VB_CW, 50, RGBA(0, 0, 0, 255), 0, 200, 0);
        text_fit((int)x + 10, (int)cy + VB_CH - 12, TEXT, 13, upnext_title(k), VB_CW - 20);
        int len = upnext_len(k);
        if (len > 0) { char l[16]; snprintf(l, sizeof l, "%d:%02d", len / 60, len % 60); int lw = text_w(11, l) + 12; rrect(x + VB_CW - lw - 6, cy + 8, lw, 18, 9, RGBA(0, 0, 0, 160)); text(x + VB_CW - lw, cy + 21, TEXT, 11, l); }
        heart(x + 16, cy + 18, 6, ACC);
        if (on) focus_ring(x, cy, VB_CW, VB_CH);
        if (hit((int)x, (int)cy, VB_CW, VB_CH) && in.tap_y < H - BAR && in.tap_y > hh) { vb_row = r; vb_col[r] = k; sfx(SFX_SELECT); upnext_play(k); return; }
      }
    }
  }
  {
    vita2d_draw_rectangle(0, 0, W, hh, RGBA(8, 6, 10, 255)); // (the rows pass under it)
    const float px0 = 403, pw = W - px0;
    // (another one chosen: its picture fades in over the last one, drifting in a little from the right;
    //  the last one stays under it, as it was, until it's covered)
    // (rested on one: it slowly comes closer and drifts across, as if filmed; not with Battery saver)
    static int h_row = -1, h_k = -1, o_row = -1, o_k = -1; static unsigned h_at; static float o_z = 1, o_pan, c_z = 1, c_pan;
    if (h_row != hrow || h_k != hk) { o_row = h_row; o_k = h_k; o_z = c_z; o_pan = c_pan; h_row = hrow; h_k = hk; h_at = frame_no; }
    float he = fminf(1, (frame_no - h_at) / 18.0f); he = 1 - (1 - he) * (1 - he);
    { float kb = eco_on ? 0 : fminf(1, fmaxf(0, (frame_no - h_at - 90) / 720.0f)); kb = kb * kb * (3 - 2 * kb);
      c_z = 1 + 0.08f * kb; c_pan = (hk & 1 ? 0.7f : -0.7f) * kb; }
    if (frame_no - h_at > 14) vb_big_ask(hrow, hk); // (rested on: made the banner's size)
    int ot = he < 1 && vb_big_draw(o_row, o_k, px0, y0, pw, hh, 1, o_z, o_pan);
    if (!vb_big_draw(hrow, hk, px0 + (1 - he) * 24, y0, pw - (1 - he) * 24, hh, he, c_z, c_pan) && !ot) rrect(px0, y0, pw, hh, 0, RGBA(30, 20, 30, 255));
    grad(px0, y0, 220, hh, RGBA(8, 6, 10, 255), 255, 0, 1);       // (its left edge fading into the page)
    grad(0, y0 + hh - 60, W, 60, RGBA(8, 6, 10, 255), 0, 255, 0); // (and its foot)
    if (hr->n) { // (no source name over it: the source button says it already)
      char tt[160];
      vb_title_of(&hr->p[hk], tt, sizeof tt);
      if (!tt[0]) snprintf(tt, sizeof tt, "%s", VROWS[hrow].title);
      int two_lines = 0;
      // (its name on one line, a little lower; too long, its end fades into the page, no "…")
      { int maxw = (int)px0 - 30, fs = 27;
        float ty = y0 + 112;
        text_fade(30, (int)ty, TEXT, fs, tt, maxw, RGBA(8, 6, 10, 255), 3); }
      // its tags: glass chips, two lines at most
      { char tg[600]; snprintf(tg, sizeof tg, "%s", hr->p[hk].tags ? hr->p[hk].tags : "");
        int cx = 30, cy = (int)(y0 + 128), lines = 0, maxl = shrink > 30 ? 0 : two_lines ? 1 : 2; // (shrunk: no chips, the room is the title's)
        for (char *t = strtok(tg, " "); t && lines < maxl; t = strtok(NULL, " ")) {
          for (char *c = t; *c; c++) if (*c == '_') *c = ' ';
          if (strcasestr(tt, t) || strlen(t) < 3) continue; // (a word of its name isn't a tag)
          int cw = text_w(12, t) + 20;
          if (cw > 170) continue;
          if (cx + cw > px0 + 40) { cx = 30; cy += 30; lines++; if (lines >= maxl) break; }
          rrect(cx, cy, cw, 24, 12, with_alpha(TEXT, 26));
          rrect(cx + 1, cy + 1, cw - 2, 10, 5, with_alpha(TEXT, 14));
          text(cx + 10, cy + 17, DIM, 12, t);
          cx += cw + 6;
        } }
      // Play: a pink glass button, a glow beating behind it like a heart; its triangle centred
      float pcx = 60, pcy = y0 + hh - 42, pr = 24;
      // (tapped: it swells, a ring and a flash burst out of it and the triangle leaps forward; the
      //  video opens as that settles, a few frames on)
      static unsigned hp_at; static int hp_r, hp_k;
      if (hp_at && frame_no - hp_at >= PLAY_POP) { int rr = hp_r, kk = hp_k; hp_at = 0; vb_play(rr, kk); in = vb_keep; return; }
      int pressed = !hp_at && in.touching && hypotf(in.tx - pcx, in.ty - pcy) < pr + 6;
      float br = 0.5f - 0.5f * cosf(frame_no * 6.2832f / 180.0f); // (a slow breath, three seconds)
      for (int g = 4; g >= 1; g--) circle(pcx, pcy, pr + g * 4, with_alpha(ACC, (int)((10 + 10 * br) / g)));
      play_disc(pcx, pcy, pr, pressed, hp_at);
      { // (watched part way: "Resume" and where, a bar of how far under it)
        int w = wres_find(wres_key(&hr->p[hk])); char pl[32] = "Play";
        if (w >= 0 && wres[w].secs > 0) {
          int s = wres[w].secs; snprintf(pl, sizeof pl, "Resume %d:%02d", s / 60, s % 60);
          if (wres[w].dur > 0) { float bw = text_w(19, pl); rrect(pcx + 40, pcy + 14, bw, 3, 1.5f, RGBA(255, 255, 255, 50)); rrect(pcx + 40, pcy + 14, fmaxf(3, bw * fminf(1, (float)s / wres[w].dur)), 3, 1.5f, ACC); }
        }
        text(pcx + 40, pcy + 7, TEXT, 19, pl); }
      if (!hp_at && hit((int)(pcx - pr - 4), (int)(pcy - pr - 4), (int)(pr * 2 + 80), (int)(pr * 2 + 8))) { sfx(SFX_SELECT); hp_at = frame_no ? frame_no : 1; hp_r = hrow; hp_k = hk; }
    } else if (r0->state == 3) text_fit(30, y0 + 134, ACC2, 16, r0->err, 600);
    else if (site >= 0 && LV_SITES[site].needs_key && !wkeys[site][0]) text_fit(30, y0 + 134, ACC2, 16, "Needs your account's API key: the Browser's Filter → API key", 600);
    else spinner(60, y0 + 140, 16);
  }
  // (the rows under the banner: a soft shadow cast on them, deeper as they scroll under)
  { float sk = fminf(1, fmaxf(0, vb_y) / 60.0f);
    if (sk > 0) grad(0, hh, W, 22, RGBA(0, 0, 0, 255), (int)(150 * sk), 0, 0); }
  // ---- the top: back, the source (its tab of the site switcher) ----
  grad(0, 0, W, 70, RGBA(8, 6, 10, 255), 210, 0, 0);
  // (scrolled: a frosted bar comes in behind the source, a hairline under it)
  { float gk = fminf(1, fmaxf(0, vb_y - 20) / 80.0f);
    if (gk > 0) {
      vita2d_draw_rectangle(0, 0, W, 60, RGBA(20, 15, 24, (int)(175 * gk)));
      grad(0, 0, W, 26, TEXT, (int)(14 * gk), 0, 0); // (light from above)
      vita2d_draw_rectangle(0, 60, W, 1, with_alpha(TEXT, (int)(28 * gk)));
    } }
  // (no back button: this is the Browser while a video source is chosen; the source chip switches)
  int sw = source_chip(16, 9, 46, 32 + vb_src, src->icon, src->name, 230, mix_col(SURF2, TEXT, 0.12f), TEXT); // (its logo, then its name)
  if (hit(16, 7, sw, 50)) { sfx(SFX_OPEN); screen = S_WEB; sheet = SH_SITES; sites_return = S_VIDEOS; sites_tab = vb_src >= 0 && vsource_short(vb_src) ? 1 : 3; sheet_sel = 0; sites_scroll = 0; return; }
  int kbw = kind_buttons(16 + sw + 10, 10, 2);
  if (screen != S_VIDEOS) { in = vb_keep; return; }
  (void)kbw;
  // ---- the buttons ----
  int last_row = nup ? VB_ROWS : VB_ROWS - 1, cur_n;
  in.pressed |= stick_dirs(); // (the left stick as the D-pad)
  if (!vb_row_shown(vb_row)) vb_row = 0;
  if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) vb_free = 0; // (the D-pad: the view follows the chosen row again)
  if (in.pressed & SCE_CTRL_DOWN) { int r2 = vb_row + 1; while (r2 <= last_row && !vb_row_shown(r2)) r2++; if (r2 <= last_row) { vb_row = r2; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_UP) { int r2 = vb_row - 1; while (r2 > 0 && !vb_row_shown(r2)) r2--; if (r2 >= 0 && r2 != vb_row) { vb_row = r2; sfx(SFX_TICK); } }
  VRow *cur = vb_row < VB_ROWS ? &vrows[vb_row] : NULL;
  // (a row's places: its cards, up to 14, then All; Up next: its favourites)
  cur_n = cur ? (cur->state == 2 ? (cur->n < VB_SHOW ? cur->n : VB_SHOW) + 1 : 0) : nup;
  if (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT)) vb_free_x[vb_row] = 0; // (the D-pad: the row follows the chosen card again)
  if (in.pressed & SCE_CTRL_RIGHT) { if (vb_col[vb_row] < cur_n - 1) { vb_col[vb_row]++; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_LEFT) { if (vb_col[vb_row] > 0) { vb_col[vb_row]--; sfx(SFX_TICK); } else sfx_bump(); }
  if ((in.pressed & SCE_CTRL_CROSS) && cur_n) {
    if (cur && vb_col[vb_row] >= (cur->n < VB_SHOW ? cur->n : VB_SHOW)) { sfx(SFX_OPEN); vb_all_row = vb_row; vb_all_scroll = 0; vb_all_at = frame_no; return; }
    sfx(SFX_SELECT); if (cur) vb_detail_open(vb_row, vb_col[vb_row]); else upnext_play(vb_col[vb_row]); return;
  }
  if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_BACK); screen = S_LIBRARY; return; } // (nothing behind it: the Library)
  if (in.pressed & SCE_CTRL_START) { sfx(SFX_OPEN); screen = S_WEB; sheet = SH_SITES; sites_return = S_VIDEOS; sites_tab = vb_src >= 0 && vsource_short(vb_src) ? 1 : 3; sheet_sel = 0; sites_scroll = 0; return; }
  if (in.pressed & SCE_CTRL_TRIANGLE && cur && cur->state == 2 && vb_col[vb_row] < cur->n && vb_col[vb_row] < VB_SHOW) { vb_quick_open(vb_row, vb_col[vb_row]); return; } // (its quick actions)
  // the pictures wanted, in order of need
  vb_plan(hh);

  draw_bar();
  in = vb_keep;
  if (vb_all_row >= 0) draw_vb_all();
  else if (vbq_on) draw_vb_quick();
}

// All: a window a little smaller than the screen over the page, the row's videos as a grid in it,
// scrolling by touch or the D-pad; a card plays; ✕ or ○ closes it
static void draw_vb_all(void) {
  int r = vb_all_row;
  if (r < 0 || r >= VB_ROWS) { vb_all_row = -1; return; }
  VRow *row = &vrows[r];
  float u = fminf(1, (frame_no - vb_all_at) / 14.0f), e = 1 - (1 - u) * (1 - u) * (1 - u);
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(170 * e)));
  int wx = 24, wy = 18 + (int)((1 - e) * 60), ww = W - 48, wh = H - 36;
  rrect(wx, wy + 4, ww, wh, 24, RGBA(0, 0, 0, 100));
  rrect(wx, wy, ww, wh, 24, with_alpha(SURF, 250));
  rrect(wx + 2, wy + 2, ww - 4, 56, 22, with_alpha(TEXT, 8));
  icon("grid", wx + 30, wy + 30, ACC);
  text(wx + 52, wy + 38, TEXT, 21, VROWS[r].title);
  // ✕: a round glass button with the ○ key's badge, squeezed under a finger, a ring as it closes
  { float xc = wx + ww - 40, yc = wy + 31, r = 22;
    int pressed = in.touching && hypotf(in.tx - xc, in.ty - yc) < r + 10;
    float sc = pressed ? 0.88f : 1;
    circle(xc, yc + 2, r * sc + 1, RGBA(0, 0, 0, 70));
    circle(xc, yc, r * sc, with_alpha(TEXT, 34));
    circle(xc, yc, r * sc - 1.5f, mix_col(SURF2, ACC, pressed ? 0.45f : 0.22f));
    circle(xc, yc - r * 0.36f, r * 0.6f * sc, with_alpha(TEXT, 16)); // (light from above)
    icon_sc("xmark", xc, yc, 1.15f * sc, TEXT);
    text(wx + ww - 40 - 22 - text_w(13, "\u25cb Close") - 10, wy + 36, FAINT, 13, "\u25cb Close");
    if ((in.tap && hypotf(in.tap_x - xc, in.tap_y - yc) < r + 10) || (in.pressed & SCE_CTRL_CIRCLE)) { sfx(SFX_CLOSE); vb_all_row = -1; in.tap = 0; in.pressed = 0; return; } }
  const int cols = 4, gap = 12, cw = (ww - 40 - (cols - 1) * gap) / cols, ch = cw * 9 / 16, top = wy + 66;
  int n = row->n < VB_PER ? row->n : VB_PER, rows = (n + cols - 1) / cols;
  float vmax = rows * (ch + gap) - (wh - 76);
  if (vmax < 0) vmax = 0;
  // (scrolled by a finger, with a glide after it; by the stick; and by the D-pad: the chosen card
  //  brought into view)
  static int sel, last_r = -1, pad_used;
  static float vel;
  if (last_r != r || u < 0.1f) { if (last_r != r) { sel = 0; pad_used = 0; } last_r = r; vel = 0; }
  if (sel >= n) sel = n ? n - 1 : 0;
  int moved_sel = 0;
  if ((in.pressed & SCE_CTRL_RIGHT) && sel < n - 1) { sel++; moved_sel = 1; }
  if ((in.pressed & SCE_CTRL_LEFT) && sel > 0) { sel--; moved_sel = 1; }
  if ((in.pressed & SCE_CTRL_DOWN) && sel + cols < n) { sel += cols; moved_sel = 1; }
  else if ((in.pressed & SCE_CTRL_DOWN) && sel / cols < rows - 1) { sel = n - 1; moved_sel = 1; }
  if ((in.pressed & SCE_CTRL_UP) && sel - cols >= 0) { sel -= cols; moved_sel = 1; }
  if (moved_sel) { sfx(SFX_TICK); pad_used = 1; vel = 0; }
  if (in.touching && in.down_y > top && in.down_y < wy + wh) { vb_all_scroll -= in.drag_dy; vel = -in.drag_dy; pad_used = 0; }
  else { vb_all_scroll += vel * ft; vel *= decay(0.92f); if (fabsf(vel) < 0.3f) vel = 0; }
  if (in.ly) { vb_all_scroll += in.ly * 12 * ft; vel = 0; }
  if (pad_used && !in.touching) { // (the chosen card's row kept in the window)
    float sy = (sel / cols) * (ch + gap), view = wh - 76, want = vb_all_scroll;
    if (sy < want) want = sy;
    if (sy + ch > want + view) want = sy + ch - view;
    vb_all_scroll += (want - vb_all_scroll) * ease(0.3f);
  }
  if (vb_all_scroll < 0) { vb_all_scroll = 0; vel = 0; }
  if (vb_all_scroll > vmax) { vb_all_scroll = vmax; vel = 0; }
  vita2d_set_clip_rectangle(wx, top, wx + ww, wy + wh - 6);
  vita2d_enable_clipping();
  for (int k = 0; k < n; k++) {
    float x = wx + 20 + (k % cols) * (cw + gap), y = top + (k / cols) * (ch + gap) - vb_all_scroll;
    if (y > wy + wh || y + ch < top) continue;
    vb_ask(r, k);
    vita2d_texture *t = vb_tex(row, k);
    if (t) draw_cover_round(t, x, y, cw, ch, 10, RGBA(255, 255, 255, 255));
    else skeleton(x, y, cw, ch, 10);
    char tt[120];
    vb_title_of(&row->p[k], tt, sizeof tt);
    grad(x, y + ch - 40, cw, 40, RGBA(0, 0, 0, 255), 0, 190, 0);
    text_fit((int)x + 10, (int)(y + ch - 10), TEXT, 13, tt, cw - 20);
    if (k == sel && pad_used && !in.touching) focus_ring(x, y, cw, ch);
    if (hit((int)x, (int)y, cw, ch) && in.tap_y > top && in.tap_y < wy + wh - 6) { sel = k; sfx(SFX_SELECT); vb_all_row = -1; vb_play(r, k); vita2d_disable_clipping(); return; }
  }
  vita2d_disable_clipping();
  if ((in.pressed & SCE_CTRL_CROSS) && n) { sfx(SFX_SELECT); vb_all_row = -1; vb_play(r, sel); return; }
  in.pressed = 0; in.tap = 0;
}
