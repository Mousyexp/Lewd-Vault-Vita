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
  for (int k = 32; k < 32 + VSRC_MAX; k++) site_logo_forget(k);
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
  Lines f = kept_lines(DATA "/video_sources.txt");
  char ln[200];
  nvs_added = 0;
  while (nvs_added < VSRC_MAX - NVSRC_BUILTIN && line_next(&f, ln, sizeof ln)) {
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
  lines_end(&f);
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
#define VB_CW 268
#define VB_CH 150 // (big enough for a poster to be read)
#define VB_ROW_H (VB_CH + 50) // (from a row to the next)
#define VB_AW 116 // (the All tile)
#define VB_NARROW 100 // (a poster's; (a portrait video's card is narrower: this at least, its badges want the room)
#define HERO_H 270
// A card's picture: as big as the card gets when it's the chosen one. At rest the card shows all of it
// but ten pixels at each side, so growing uncovers those: it's drawn pixel for pixel either way.
#define VB_PW 288
#define VB_PH 162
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
  int n;
  volatile int state; // 0 to ask, 1 asked, 2 here, 3 failed (looked at without the lock too)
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
  short show[VB_PER];     // (per card: its show, in shows.c, and one more; 0 not looked for, -1 none)
  unsigned char poster[VB_PER], pg[VB_PER]; // (per card: its picture is the show's poster; one more when it's become another)
} VRow;

// The All window's grid
#define VBA_CH 150 // (its rows about as high: posters, or three landscape cards, in one)
#define VBA_H (H - 36 - 76)
static unsigned vb_built = 1; // (one more as cards come or go: those that stay glide to their new places)
#define VB_SHOW 14 // (cards in a row; the next place is its All tile: the whole of it in the Browser)
static VRow vrows[VB_ROWS];
// (a card's picture, to draw; one that's made room for others is asked for again)
static vita2d_texture *vb_tex(VRow *w, int k) {
  if (k < 0 || k >= VB_PER) return NULL;
  vita2d_texture *t = tray_tex(&vb_tray, w->pic[k]);
  if (!t && w->ts[k] == 2) w->ts[k] = 0;
  return t;
}
static struct { int r, k, rg, stale, banner; volatile int state; vita2d_texture *t; unsigned at, used; } vb_big[3]; // (stale: there's a better one to be had, this one stands in) (state: 0 free, 1 asked, 2 here, 3 failed, 4 being made)
static int vb_shows_seen = -1; // (shows_ver, as it was when the cards' shows were last looked for)
static volatile int vb_row; // (its threads look at it: that row's list goes first)
static int vb_col[VB_ROWS + 1];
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
typedef struct { int row, card, gen, rg, big, iw, ih; LvPixels px; } VbDone; // (big: the banner's, not the card's: its place in vb_big and one more)
static VbDone vb_done[16];
static volatile int nvb_done; // (looked at without the lock: whether there's anything)
static struct { int row, card; } vb_want[24];
static volatile int nvb_want;
static struct { int row, gen; LvPost *p; int n; char err[96]; volatile int ready; int append; } vb_list; // (append: more of a row already shown)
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
static char vbc_on[2][1024]; // (what each of the two workers is fetching: asked for by the other too, that one waits for it)
static pthread_mutex_t vbc_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t vbc_cv = PTHREAD_COND_INITIALIZER;
static int vb_cache_get(int me, const char *u, uint8_t **b, size_t *n) { // (0: it's `me`'s to fetch and to put, whatever comes)
  int got = 0;
  pthread_mutex_lock(&vbc_mx);
  while (worker_run && u[0] && !strcmp(vbc_on[me ^ 1], u)) pthread_cond_wait(&vbc_cv, &vbc_mx);
  uint64_t now = sceKernelGetProcessTimeWide();
  for (int k = 0; k < 2 && !got; k++)
    if (vbc[k].b && now - vbc[k].at < 60000000ull && strlen(u) < sizeof vbc[k].url && !strcmp(vbc[k].url, u)) {
      uint8_t *c = malloc(vbc[k].n + 1);
      if (c) { memcpy(c, vbc[k].b, vbc[k].n + 1); *b = c; *n = vbc[k].n; got = 1; }
    }
  if (!got) snprintf(vbc_on[me], sizeof vbc_on[me], "%s", strlen(u) < sizeof vbc_on[me] ? u : "");
  pthread_mutex_unlock(&vbc_mx);
  return got;
}
static void vb_cache_put(int me, const char *u, const uint8_t *b, size_t n) {
  uint8_t *c = b && strlen(u) < sizeof vbc[0].url && n <= (2u << 20) ? malloc(n + 1) : NULL;
  if (c) { memcpy(c, b, n); c[n] = 0; }
  pthread_mutex_lock(&vbc_mx);
  if (c) {
    int k = vbc[0].at <= vbc[1].at ? 0 : 1; // (the older one goes)
    free(vbc[k].b);
    snprintf(vbc[k].url, sizeof vbc[k].url, "%s", u); vbc[k].b = c; vbc[k].n = n; vbc[k].at = sceKernelGetProcessTimeWide();
  }
  vbc_on[me][0] = 0;
  pthread_cond_broadcast(&vbc_cv);
  pthread_mutex_unlock(&vbc_mx);
}
// ----- its pictures: app/netpics.c fetches them. The banner's first, then the cards', the last asked for first -----
// (a card's show, if it's known. Its poster and its banner stand in for the site's own pictures, stills mostly)
static int vb_show_no(const VRow *row, int k) { return k >= 0 && k < VB_PER ? row->show[k] - 1 : -1; }
static const char *vb_url(const VRow *row, int k, int big) {
  const char *s = big ? show_banner(vb_show_no(row, k)) : k < VB_PER && row->poster[k] ? show_poster(vb_show_no(row, k)) : NULL;
  return s ? s : row->p[k].preview ? row->p[k].preview : ""; // (none: said to have failed, not a loading card for ever)
}
// (which picture was asked for: the row's cards may have moved since, or this one has another now)
static int vb_which(const VRow *row, int k, int big) { return row->rg << 8 | (big || k >= VB_PER ? 0 : row->pg[k]); }
static int vb_card_w(const VRow *row, int k) {
  const LvPost *p = &row->p[k];
  if (k < VB_PER && row->poster[k]) return VB_NARROW;
  return p->guess == 1 || p->width <= 0 || p->height <= 0 ? VB_CW : card_w(VB_CH, (float)p->width / p->height, VB_NARROW, VB_CW);
}
static int vb_pic_w(int w) { return w == VB_CW ? VB_PW : (w * VB_PH + VB_CH / 2) / VB_CH; } // (a card's picture: as big as it is lifted)
static int vb_next(PicAsk *a) {
  int got = 0;
  pthread_mutex_lock(&vbmx);
  if (nvb_done < 8) { // (none while eight wait to be taken)
    int r = -1, c = 0, big = 0;
    for (int b = 0; b < 3 && !big; b++) if (vb_big[b].state == 1) { vb_big[b].state = 4; big = b + 1; r = vb_big[b].r; c = vb_big[b].k; }
    if (!big && nvb_want) { r = vb_want[nvb_want - 1].row; c = vb_want[nvb_want - 1].card; nvb_want--; }
    if (r >= 0 && r < VB_ROWS) {
      const VRow *row = &vrows[r];
      const LvPost *q = row->p && c >= 0 && c < row->n ? &row->p[c] : NULL;
      const int poster = q && c < VB_PER && row->poster[c];
      pthread_mutex_lock(&shmx);
      a->url = strdup(q ? vb_url(row, c, big) : "");
      pthread_mutex_unlock(&shmx);
      a->kind = big; a->a = r; a->b = c; a->c = vb_which(row, c, big); a->gen = vb_gen;
      a->w = big ? VB_BW : vb_pic_w(q ? vb_card_w(row, c) : VB_CW); a->h = big ? VB_BH : VB_PH;
      if (!big && q && !poster && (q->guess || q->width <= 0 || q->height <= 0)) { a->shape = 1; a->w = VB_PW; a->least = vb_pic_w(VB_NARROW); a->most = VB_PW; }
      got = 1;
    }
  }
  pthread_mutex_unlock(&vbmx);
  return got;
}
static int vb_same(const PicAsk *a) { return a->gen == vb_gen && a->b >= 0 && vb_which(&vrows[a->a], a->b, a->kind) == a->c; }
static void vb_here(PicAsk *a, LvPixels *px) {
  pthread_mutex_lock(&vbmx);
  const int same = vb_same(a);
  if (same && nvb_done < 16) { vb_done[nvb_done++] = (VbDone){a->a, a->b, a->gen, a->c, a->kind, a->shape ? a->iw : 0, a->ih, *px}; px->rgba = NULL; }
  else {
    if (a->kind && vb_big[a->kind - 1].state == 4 && vb_big[a->kind - 1].r == a->a && vb_big[a->kind - 1].k == a->b) vb_big[a->kind - 1].state = 0;
    // (no room to hand it over: asked again later, not left loading for ever)
    if (same && !a->kind && a->b < VB_PER && vrows[a->a].ts[a->b] == 1) vrows[a->a].ts[a->b] = 0;
  }
  pthread_mutex_unlock(&vbmx);
  free(px->rgba);
}
static int vb_wanted(const PicAsk *a) {
  pthread_mutex_lock(&vbmx);
  const int same = vb_same(a);
  pthread_mutex_unlock(&vbmx);
  return same;
}
// (a source's first list on its way)
static int vb_warm(int me, char *url, size_t cap) {
  static int last[2] = {-1, -1};
  pthread_mutex_lock(&vbmx);
  const int go = vb_src >= 0 && vrows[0].state == 1 && last[me & 1] != vb_gen, site = go ? vsource_site(vb_src) : -1;
  if (go) last[me & 1] = vb_gen;
  pthread_mutex_unlock(&vbmx);
  return go && pics_from(site, url, cap);
}
static const NetPics vb_pics = {.next = vb_next, .here = vb_here, .wanted = vb_wanted, .warm = vb_warm};
// (two of these: a row's list each, two rows at once)
static volatile int vb_again[2]; // (the rows' lists asked for again: list_ask, by which of the two)
static volatile int vb_off[2];   // (another source chosen: what each of the two is fetching stops at once)
static void vb_retry(int r) { // (a row whose list couldn't be had, or with r < 0 each of them: asked for anew)
  pthread_mutex_lock(&vbmx);
  for (int q = 0; q < VB_ROWS; q++) if ((r < 0 || q == r) && vrows[q].state == 3) { vrows[q].state = 0; vrows[q].err[0] = 0; }
  pthread_cond_broadcast(&vbcv);
  pthread_mutex_unlock(&vbmx);
}
static int vb_list_on(int g) { return vb_gen == g; }
static void *vb_main(void *arg) {
  const int me = (int)(intptr_t)arg;
  pin_to_core(1 + me); // (off the drawing thread's core)
  LvHttp *h = lv_http_new();
  LvMany *m = lv_many_new(3); // (episodes' pages)
  while (worker_run) {
    pthread_mutex_lock(&vbmx);
    int job = -1, gen = vb_gen, src = vb_src;
    while (worker_run) {
      gen = vb_gen;
      src = vb_src;
      // the first row's list, then the others', the row being looked at first. Those only while the video browser
      // is on screen: not fetched and checked in the background while something else is looked at, or a video from
      // it streams
      if (src >= 0 && vrows[0].state == 0) job = 0;
      const int at = vb_row;
      for (int d = 0; job < 0 && d < vb_nrows && src >= 0 && screen == S_VIDEOS; d++) {
        int r = (at < vb_nrows ? at : 0) + d;
        if (r >= vb_nrows) r -= vb_nrows;
        if (vrows[r].state == 0) job = r;
      }
      if (job >= 0) { vrows[job].state = 1; vb_off[me] = 0; break; }
      pthread_cond_wait(&vbcv, &vbmx);
    }
    int site = src >= 0 ? vsource_site(src) : -1;
    char key[200] = "", tags[200] = "";
    if (site >= 0) { snprintf(key, sizeof key, "%s", wkeys[site]); vrow_tags(src, job >= 0 ? job : 0, tags, sizeof tags); }
    const VRowDef def = VROWS[job >= 0 ? job : 0]; // (copied here: another source chosen changes them)
    int ratings = cfg.ratings;
    pthread_mutex_unlock(&vbmx);
    if (!worker_run) break;
    // a row: its search
    if (site < 0) continue;
    char u[2048];
    LvSite sc = LV_SITES[site]; // (a copy: the list of sites can change on the drawing thread)
    lv_booru_url_ex(&sc, tags, ratings, def.sort, def.span, key, 1, u, sizeof u);
    uint8_t *b = NULL;
    size_t n = 0;
    const char *err = NULL;
    int st = vb_cache_get(me, u, &b, &n) ? 200 : -1;
    const int mine = st != 200;
    int count = 0;
    LvPost *got = st == 200 ? lv_booru_parse(&sc, (const char *)b, n, ratings, &count) : NULL;
    for (int k = 0; u[0] && k < 2 && !got && gen == vb_gen && (!k || st == 200); k++) { // (one that can't be read, cut short on its way: once more)
      free(b); b = NULL; n = 0;
      st = list_ask(h, u, NULL, &b, &n, 8u << 20, &vb_off[me], vb_list_on, gen, &vb_again[me], &err);
      if (st == 200) got = lv_booru_parse(&sc, (const char *)b, n, ratings, &count);
    }
    if (mine) vb_cache_put(me, u, got ? b : NULL, n); // (whatever came of it: the other one may be waiting for this)
    LOG("vb row %d: %s -> %d, %u bytes, %d posts\n", job, u, st, (unsigned)n, count);
    if (got && lv_site_checks_items(&sc)) {
      // (an episode site: each one's page is read first, a few at a time, and those that pass are shown as
      //  soon as they and all before them are known: the row's first cards after a page or two, not after all)
      int shown_n = 0, from = 0;
      Checks c;
      if (checks_begin(&c, m, &sc, got, count, &vb_gen, gen)) while (from < count && shown_n < VB_PER && gen == vb_gen) {
        // (off screen: what's on its way is seen to its end, and no more asked for until it's back, or another
        //  source is opened)
        const int away = screen != S_VIDEOS && shown_n > 0;
        if (away && !lv_many_running(m)) {
          pthread_mutex_lock(&vbmx);
          while (worker_run && gen == vb_gen && screen != S_VIDEOS) pthread_cond_wait(&vbcv, &vbmx);
          pthread_mutex_unlock(&vbmx);
          if (!worker_run) break;
          continue;
        }
        const int upto = checks_more(&c, away);
        LvPost *part = upto > from ? malloc((size_t)(upto - from) * sizeof *part) : NULL;
        int kept = 0;
        for (; from < upto; from++) {
          if (part && c.ok[from] == 1 && lv_post_is_video(&got[from]) && shown_n + kept < VB_PER) part[kept++] = got[from];
          else post_drop(&got[from]);
        }
        LOG("vb row %d: %d of %d looked at, %d more\n", job, upto, count, kept);
        if (kept) { pics_seen(site, part[0].preview); vb_publish(job, gen, part, kept, "", shown_n > 0); shown_n += kept; }
        else free(part);
      }
      c.off = 1;
      while (lv_many_running(m)) checks_more(&c, 1);
      for (; from < count; from++) post_drop(&got[from]);
      free(c.ok);
      free(got); // (the posts went on in parts, or were freed)
      if (!shown_n) vb_publish(job, gen, NULL, 0, st == 200 ? "Nothing here could be shown" : err && err[0] ? err : "No answer from the site", 0);
      free(b);
      continue;
    }
    // (videos only: some sites' video tags also have pictures)
    int kept = 0;
    for (int k = 0; got && k < count; k++) {
      if (lv_post_is_video(&got[k]) && kept < VB_PER) got[kept++] = got[k];
      else post_drop(&got[k]);
    }
    const char *why = st == 200 ? (got ? "" : "The site's answer couldn't be read") : err && err[0] ? err : "No answer from the site";
    if (b && strstr((const char *)b, "Just a moment")) why = "The site is asking for a browser check";
    if (got && kept) pics_seen(site, got[0].preview);
    vb_publish(job, gen, got, kept, why, 0);
    free(b);
  }
  lv_http_free(h);
  lv_many_free(m);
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
    memset(vrows[r].show, 0, sizeof vrows[r].show); memset(vrows[r].poster, 0, sizeof vrows[r].poster);
    vb_col[r] = 0; vb_x[r] = 0;
  }
  vb_big_drop();
  vb_row = 0;
  vb_y = 0;
}
static int vb_key_src = -1; // (a source that needs your API key, asked for: opened once it's typed)
static void vbd_free(void);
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
  pthread_mutex_lock(&vbmx); // (its threads look at it)
  vb_src = k;
  pthread_mutex_unlock(&vbmx);
  vb_cur = k;
  cfg.site = site;
  snprintf(cfg.wquery, sizeof cfg.wquery, "%s", vsource_tags(k));
  if (!LV_SITES[site].hot && cfg.wsort == LV_SORT_HOT) cfg.wsort = LV_SORT_LATEST;
  web_start();
  web_search();
  wscroll = wscroll_v = 0; wsel = 0;
  screen = S_WEB;
}
static void vb_open(int k) {
  vbd_free(); // (another source: no overview left open from the last)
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
  vb_gen++; vb_again[0] = vb_again[1] = 0; vb_off[0] = vb_off[1] = 1;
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
  vb_shows_seen = -1;
  if (k >= 0 && k < VSRC_MAX && vb_mem[k].set) { vb_row = vb_mem[k].row; memcpy(vb_col, vb_mem[k].col, sizeof vb_col); }
  pthread_cond_broadcast(&vbcv);
  pthread_mutex_unlock(&vbmx);
  if (!vb_thread_on) {
    pthread_t t;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 256 * 1024);
    vb_thread_on = pthread_create(&t, &at, vb_main, NULL) == 0;
    if (vb_thread_on) pthread_create(&t, &at, vb_main, (void *)1);
    np_start(&vb_pics);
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
    if (rep) { post_drop(&row->p[i]); continue; }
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
  return lv_show_key(t, episode_site, key, cap, ep) && *ep > 0;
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
// ----- how wide each card is, and where that puts it along its row -----
static float vb_at(int r, int k);
static int vb_w(int r, int k);
static void vb_sized(int r, int k, int w, int h) { // (a card's shape, told by its preview: those after it move along, those in sight stay)
  LvPost *p = &vrows[r].p[k];
  if (p->guess == 2 && p->width > 0) return; // (known already)
  const int was = vb_w(r, k);
  p->width = w; p->height = h; p->guess = 2;
  shape_seen(p->preview, (float)w / h);
  const int by = vb_w(r, k) - was;
  if (!by) return;
  vb_built++;
  if (30 + vb_at(r, k) + was < vb_x[r]) vb_x[r] = fmaxf(0, vb_x[r] + by);
}
static void vb_shapes(VRow *row) { // (a list just come: those seen before)
  for (int k = 0; k < row->n; k++) {
    LvPost *p = &row->p[k];
    const float a = p->guess == 1 || p->width <= 0 || p->height <= 0 ? shape_of(p->preview) : 0;
    if (a > 0) { p->width = (int)(a * 1000); p->height = 1000; p->guess = 2; }
  }
}
// The cards' shows looked for, and those known now given their posters (vbmx held)
static int vb_series(const LvPost *p, int episode_site, char *key, size_t cap, int *ep);
static void vb_row_remove(int r, int k);
static int vb_in_window(void);
static void vb_shows_look(void) {
  const int es = vb_episode_site();
  int later = 0;
  vb_shows_seen = shows_ver;
  if (!es) return;
  for (int r = 0; r < VB_ROWS; r++) {
    VRow *row = &vrows[r];
    for (int k = 0; row->p && k < row->n && k < VB_PER; k++) {
      if (!row->show[k] && !cfg.noshows) {
        char t[200], key[128]; int ep;
        vb_title_of(&row->p[k], t, sizeof t);
        const int no = lv_show_key(t, 1, key, sizeof key, &ep) ? show_of(key) : -1;
        if (no == -2) later = 1; else row->show[k] = (short)(no < 0 ? -1 : no + 1);
      }
      if (show_never(vb_show_no(row, k)) && vb_in_window()) later = 1; // (a window over the page is about a card by its place: once it's shut)
      else if (show_never(vb_show_no(row, k))) { // (what it's about says it's never to be shown: gone, and its other episodes)
        char key[128], k2[128]; int ep;
        const int many = vb_series(&row->p[k], es, key, sizeof key, &ep);
        for (int i = row->nex - 1; many && i >= 0; i--) if (vb_series(&row->ex[i], es, k2, sizeof k2, &ep) && !strcmp(key, k2)) { post_drop(&row->ex[i]); memmove(row->ex + i, row->ex + i + 1, (size_t)(row->nex - 1 - i) * sizeof *row->ex); row->nex--; }
        vb_row_remove(r, k--);
        if (vb_col[r] > k + 1) vb_col[r]--;
        continue;
      }
      const int poster = show_poster(vb_show_no(row, k)) != NULL, banner = show_banner(vb_show_no(row, k)) != NULL;
      for (int b = 0; b < 3; b++) if (vb_big[b].state && vb_big[b].r == r && vb_big[b].k == k && vb_big[b].rg == row->rg && vb_big[b].state != 1 && vb_big[b].banner != banner) { if (vb_big[b].state == 3) vb_big[b].state = 0; else vb_big[b].stale = 1; }
      if (poster == row->poster[k]) continue;
      // (its picture from now on: the one it has is drawn, cut to the new shape, until that's here)
      int j = 0;
      for (int i = 0; i < nvb_want; i++) if (vb_want[i].row != r || vb_want[i].card != k) vb_want[j++] = vb_want[i];
      nvb_want = j;
      const int was = vb_w(r, k);
      row->poster[k] = (unsigned char)poster; row->pg[k]++; row->ts[k] = 0;
      if (k < VB_SHOW && 30 + vb_at(r, k) + was < vb_x[r]) vb_x[r] = fmaxf(0, vb_x[r] + vb_w(r, k) - was); // (those in sight stay)
      vb_built++;
    }
  }
  if (later) vb_shows_seen = shows_ver - 1;
}
static void vbh_filter(LvPost *p, int *n);
static void vb_take(void) {
  if ((!vb_list.ready && !nvb_done && vb_shows_seen == shows_ver) || !lock_now(&vbmx)) return; // (nothing come: no lock)
  if (vb_list.ready) {
    if (vb_list.gen == vb_gen) vb_built++;
    if (vb_list.gen == vb_gen) vbh_filter(vb_list.p, &vb_list.n); // (those you've hidden: not shown)
    VRow *r = &vrows[vb_list.row];
    if (vb_list.gen == vb_gen && vb_list.append && r->p && vb_list.p) {
      // (more of a row: added at its end)
      LvPost *np = realloc(r->p, (r->n + vb_list.n) * sizeof *np);
      if (np) { int was = r->n; memcpy(np + r->n, vb_list.p, vb_list.n * sizeof *np); r->p = np; r->n += vb_list.n; free(vb_list.p); vb_dedupe(r); vb_group(r, was < r->n ? was : r->n); vb_shapes(r); }
      else lv_posts_free(vb_list.p, vb_list.n);
      vb_dup_check(vb_list.row);
    } else if (vb_list.gen == vb_gen) {
      if (r->p) lv_posts_free(r->p, r->n);
      lv_posts_free(r->ex, r->nex); r->ex = NULL; r->nex = 0;
      r->p = vb_list.p; r->n = vb_list.n; r->state = vb_list.p ? 2 : 3;
      if (r->p) { vb_dedupe(r); vb_group(r, 0); vb_shapes(r); }
      snprintf(r->err, sizeof r->err, "%s", vb_list.err);
      vb_dup_check(vb_list.row);
      for (int q = vb_list.row + 1; q < VB_ROWS; q++) if (vrows[q].state == 2) vb_dup_check(q); // (those below, again)
    } else lv_posts_free(vb_list.p, vb_list.n);
    vb_list.ready = 0;
    vb_shows_seen = -1;
    pthread_cond_broadcast(&vbcv);
  }
  if (vb_shows_seen != shows_ver) vb_shows_look();
  // (four previews a frame at most: a row arriving at once is spread over a few frames, never one long one)
  int n = nvb_done < 4 ? nvb_done : 4;
  VbDone got[16];
  memcpy(got, vb_done, n * sizeof *got);
  memmove(vb_done, vb_done + n, (nvb_done - n) * sizeof *vb_done);
  nvb_done -= n;
  if (n) np_wake(&vb_pics); // (room again for more of them)
  pthread_mutex_unlock(&vbmx);
  for (int k = 0; k < n; k++) {
    VbDone *d = &got[k];
    VRow *w = &vrows[d->row];
    int mine = d->gen == vb_gen && d->card >= 0 && d->rg == vb_which(w, d->card, d->big); // (not for a card since hidden, nor one that has its poster now)
    if (d->big) {
      vita2d_texture *t = mine && d->px.rgba ? upload(&d->px) : NULL;
      pthread_mutex_lock(&vbmx);
      const int b = d->big - 1;
      if (mine && vb_big[b].state == 4 && vb_big[b].r == d->row && vb_big[b].k == d->card && vb_big[b].rg == w->rg) {
        const int sh = vb_show_no(w, d->card);
        vb_big[b].t = t; vb_big[b].state = t ? 2 : 3; vb_big[b].at = now_at();
        if (!t && !d->px.rgba && show_banner(sh)) { shows[sh]->nobanner = 1; vb_big[b].state = 0; } // (no such picture: the video's own)
        t = NULL;
      }
      pthread_mutex_unlock(&vbmx);
      release_tex(t); // (nobody's any more)
    } else if (mine && d->card < VB_PER) {
      const int sh = vb_show_no(w, d->card);
      if (!d->px.rgba && w->poster[d->card] && show_poster(sh)) { shows[sh]->noposter = 1; vb_shows_seen = -1; w->ts[d->card] = 0; continue; } // (no such picture: the video's own)
      PicRef p = d->px.rgba ? tray_keep(&vb_tray, &d->px, VB_PH) : (PicRef){0};
      tray_let(&vb_tray, w->pic[d->card]);
      w->pic[d->card] = p; w->at[d->card] = frame_no;
      w->ts[d->card] = p.id ? 2 : d->px.rgba ? 0 : 3; // (no room just now: asked for again)
      if (d->iw > 0 && d->card < w->n) vb_sized(d->row, d->card, d->iw, d->ih);
    }
    free(d->px.rgba);
  }
}
// The row a video was chosen from becomes the Browser's list, and the full view opens on it.
// Plays list[k] in the Browser's full view, the list (a row, or a show's episodes) its neighbours
// (card: whose episodes they are; -1: the row itself)
static int vb_list_row = -1, vb_list_card = -1; static unsigned vb_list_gen; // (what the full view's list was, and which of its lists)
static int vb_from; // (the picture it opened with grew out of: 0 a card, 1 the banner, 2 the overview)
static void vb_play_list(int r, int card, const LvPost *list, int n, int k);
static void vb_play(int r, int k) { vb_from = 0; vb_play_list(r, -1, vrows[r].p, vrows[r].n, k); }
static void vb_play_list(int r, int card, const LvPost *list, int n, int k) {
  int site = vsource_site(vb_src);
  if (site < 0 || k >= n || !list) return;
  pthread_mutex_lock(&wmx);
  wgen++;
  list_cancel = 1; // (a search still on its way isn't wanted: the Wi-Fi's the video's)
  wdone_drop();
  if (page_ready.ready) { lv_posts_free(page_ready.posts, page_ready.count); page_ready.ready = 0; page_ready.posts = NULL; }
  lv_posts_free(posts, nposts);
  posts = calloc(n + 1, sizeof *posts);
  signed char *ns = realloc((void *)wstate, n + 1);
  short *nso = realloc(wslot_of, (n + 1) * sizeof *nso);
  if (ns) wstate = ns;
  if (nso) wslot_of = nso;
  nposts = 0;
  if (posts && ns && nso) {
    int i = 0;
    for (; i < n && post_copy(&list[i], &posts[i]); i++) { wstate[i] = 0; wslot_of[i] = -1; }
    if (i == n) nposts = n;
    else while (i) lv_posts_free_one(&posts[--i]);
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
  wpage = 1; wend = card >= 0; werr[0] = 0; wloading = 0; list_want = 0; // (a show's episodes: those only, no more pages)
  big_cancel = 1;
  pthread_mutex_unlock(&wmx);
  web_start();
  web_clear_textures();
  wscroll = wscroll_v = 0;
  if (!nposts) { sfx_nope(); say(NO_MEMORY); return; }
  vb_list_row = r; vb_list_card = card; vb_list_gen = (unsigned)wgen;
  wsel = k;
  web_view(k, S_VIDEOS);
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
static int vb_has; // (vbmx: 1 vb_plan has it and lets go of it at its end, 2 it couldn't be had this time)
static void vb_ask(int r, int k) {
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n || k >= VB_PER) return;
  if (vrows[r].ts[k] == 2 && !tray_find(&vb_tray, vrows[r].pic[k])) vrows[r].ts[k] = 0;
  if (vrows[r].ts[k] > 1 || (vb_tray.full_at && frame_no - vb_tray.full_at < 30)) return;
  if (!vb_has) vb_has = lock_now(&vbmx) ? 1 : 2;
  if (vb_has == 2) return;
  if (vrows[r].ts[k] == 1) { // (waiting: to the end)
    for (int i = 0; i < nvb_want - 1; i++)
      if (vb_want[i].row == r && vb_want[i].card == k) { memmove(vb_want + i, vb_want + i + 1, (nvb_want - 1 - i) * sizeof *vb_want); vb_want[nvb_want - 1].row = r; vb_want[nvb_want - 1].card = k; break; }
    return; // (no wake: it's already been asked; being fetched, or in the list)
  }
  if (nvb_want >= 24) {
    int r0 = vb_want[0].row, c0 = vb_want[0].card;
    if (r0 >= 0 && r0 < VB_ROWS && c0 >= 0 && c0 < VB_PER && vrows[r0].ts[c0] == 1) vrows[r0].ts[c0] = 0;
    memmove(vb_want, vb_want + 1, (nvb_want - 1) * sizeof *vb_want); nvb_want--;
  }
  vb_want[nvb_want].row = r; vb_want[nvb_want].card = k; nvb_want++; vrows[r].ts[k] = 1;
  np_wake(&vb_pics);
}
static void vb_asked(void) { if (vb_has == 1) pthread_mutex_unlock(&vbmx); vb_has = 0; } // (after a frame's last vb_ask)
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
static int upnext_w(int j); static float upnext_at_x(int j); // (favs.c)
static int vb_w(int r, int k) { return r == VB_ROWS ? upnext_w(k) : k < vrows[r].n && k < VB_SHOW ? vb_card_w(&vrows[r], k) : VB_AW; } // (past its cards: All)
static float vb_at(int r, int k) { // (its left edge, from the first's)
  if (r == VB_ROWS) return upnext_at_x(k);
  float x = 0;
  for (int j = 0; j < k; j++) x += vb_w(r, j) + 12;
  return x;
}
// (along a row, x from its first's left edge: the first that isn't all before it, the last that begins before it, and
//  the one whose middle's nearest)
static int vb_first(int r, float x) { int k = 0; for (float at = 0; at + vb_w(r, k) <= x && k < 4000; k++) at += vb_w(r, k) + 12; return k; }
static int vb_last(int r, float x) { int k = 0; for (float at = vb_w(r, 0) + 12; at <= x && k < 4000; k++) at += vb_w(r, k + 1) + 12; return k; }
static int vb_near(int r, float x) { int k = 0; for (float at = 0; at + vb_w(r, k) + 6 < x && k < 4000; k++) at += vb_w(r, k) + 12; return k; }
static void vb_plan(float hh) {
  int idx[VB_ROWS], n = 0, cur = -1;
  for (int r = 0; r < VB_ROWS; r++) { idx[r] = -1; if (vb_row_shown(r) && r < vb_nrows) { if (r == vb_row) cur = n; idx[r] = n++; } }
  // (the first cards a row shows: from where it's scrolled to)
  #define VB_FIRST(r) vb_first(r, vb_x[r] - 30)
  #define VB_LAST(r) vb_last(r, vb_x[r] + W - 30)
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
      float ry = HERO_H - 4 + idx[r] * VB_ROW_H - vb_y;
      if (ry > H || ry + VB_CH + 40 < hh) continue;
      int c = r == vb_row ? vb_col[r] : vb_near(r, vb_x[r] + W / 2.0f - 30);
      vb_ask_around(r, VB_FIRST(r), VB_LAST(r), c);
    }
  vb_asked();
  #undef VB_FIRST
  #undef VB_LAST
}


// The banner's picture of a row's card asked for: the one drawn longest ago makes room (one being made
// is left alone)
static void vb_big_ask(int r, int k) {
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n) return;
  int to = -1;
  for (int b = 0; b < 3; b++) {
    if (vb_big[b].state && vb_big[b].r == r && vb_big[b].k == k && vb_big[b].rg == vrows[r].rg && !vb_big[b].stale) return;
    if (vb_big[b].state != 4 && (to < 0 || vb_big[b].used < vb_big[to].used)) to = b;
  }
  if (to < 0 || (vb_big[to].t && drawn_no - vb_big[to].used < 2) || !lock_now(&vbmx)) return;
  release_tex(vb_big[to].t);
  vb_big[to].t = NULL; vb_big[to].stale = 0; vb_big[to].banner = show_banner(vb_show_no(&vrows[r], k)) != NULL; vb_big[to].r = r; vb_big[to].k = k; vb_big[to].rg = vrows[r].rg; vb_big[to].used = drawn_no; vb_big[to].state = 1;
  np_wake(&vb_pics);
  pthread_mutex_unlock(&vbmx);
}
// Drawn over a box, its own pixels one for one: a part of it, closer in by z (1 as it is) and moved across
// by pan (-1 to 1 of what's spare), the banner's slow drift. Just come, it fades in over the card's own
// picture, stretched to the same place. 0: neither's here.
static int vb_big_draw(int r, int k, float x, float y, float w, float h, float a, float z, float pan) {
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n) return 0;
  int b = 3, was = 3;
  for (int j = 0; j < 3; j++) if (vb_big[j].state == 2 && vb_big[j].r == r && vb_big[j].k == k && vb_big[j].rg == vrows[r].rg) { if (vb_big[j].stale) was = j; else b = j; }
  if (was < 3) vb_big[was].used = drawn_no;
  vita2d_texture *t[2] = {was < 3 ? vb_big[was].t : vb_tex(&vrows[r], k), b < 3 ? vb_big[b].t : NULL};
  const float under = was == 3 && k < VB_PER && vrows[r].poster[k] ? 0.4f : 1; // (a poster, that much bigger: only a hint of it till the banner's here)
  float in_ = b < 3 ? run(vb_big[b].at, 14) : 0;
  if (b < 3) vb_big[b].used = drawn_no;
  if (!t[0]) in_ = 1;
  if (BAD1(x) || BAD1(w) || BAD1(h)) return 1;
  float x1 = floorf(x + w + 0.5f);
  x = floorf(x + 0.5f); w = x1 - x;
  for (int j = 0; j < 2 && x < W && w >= 1 && h >= 1; j++) {
    if (!t[j] || (j == 0 && in_ >= 1 && t[1])) continue;
    float tw = vita2d_texture_get_width(t[j]), th = vita2d_texture_get_height(t[j]);
    float s = fmaxf(fmaxf(VB_BW / tw, VB_BH / th), fmaxf(w / tw, h / th)) * z, sx = (tw - w / s) / 2 * (1 + pan), sy = (th - h / s) * 0.3f;
    if (s == 1) { sx = floorf(sx); sy = floorf(sy); }
    vita2d_draw_texture_tint_part_scale(t[j], x, y, sx, sy, w / s, h / s, s, s, RGBA(255, 255, 255, (int)(255 * a * (j ? in_ : under))));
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
// What a video's called where there's room to say it: its show's name, which episode it is and what's known of it,
// what it's about (p: the row's k-th, or another episode of its show; many: how many there are here)
static void vb_names(const VRow *row, int k, const LvPost *p, int many, char *name, size_t nc, char *sub, size_t sc, char *about, size_t ac) {
  const LvShow *s = show_at(vb_show_no(row, k));
  char t[200], key[128]; int ep = 0;
  vb_title_of(p, t, sizeof t);
  const int es = vb_episode_site(), has = vb_series(p, es, key, sizeof key, &ep);
  if (has && !s) key[0] = (char)toupper((unsigned char)key[0]);
  snprintf(name, nc, "%s", s ? s->title : has ? key : t);
  size_t n = 0;
  sub[0] = about[0] = 0;
#define SAY(...) do { if (n && n < sc) n += (size_t)snprintf(sub + n, sc - n, "  \u00b7  "); if (n < sc) n += (size_t)snprintf(sub + n, sc - n, __VA_ARGS__); } while (0)
  if (many > 1) SAY("%d episodes", many); else if (has) SAY("Episode %d", ep);
  if (p->duration > 0) { if (p->duration >= 60) SAY("%d min", (p->duration + 30) / 60); else SAY("%d s", p->duration); }
  if (s && s->year) SAY("%d", s->year);
  if (s && s->score) SAY("\u2605 %d%%", s->score);
#undef SAY
  if (s && s->genres[0]) { snprintf(about, ac, "%s", s->genres); return; }
  if (ac < 8) return;
  // (no show: its first tags, but for the words of its name)
  char tg[600]; snprintf(tg, sizeof tg, "%s", p->tags ? p->tags : "");
  size_t a = 0; int c = 0;
  for (char *w = strtok(tg, " "); w && c < 4 && a < ac; w = strtok(NULL, " ")) {
    for (char *q = w; *q; q++) if (*q == '_') *q = ' ';
    if (strlen(w) < 3 || strlen(w) > 24 || strcasestr(name, w)) continue;
    a += (size_t)snprintf(about + a, ac - a, "%s%s", c++ ? " \u00b7 " : "", w);
  }
}
static int vb_name_px(const char *s, int w) { return text_w(27, s) <= w ? 27 : text_w(22, s) <= w ? 22 : 20; }
// ---------- the page's own: what's over its rows, and how they move ----------
#define VB_BG RGBA(8, 6, 10, 255)
#define HERO_MIN 196          // (the banner, once the rows have gone up: as small as it gets)
static int vb_all_row = -1; static float vb_all_scroll, vb_all_v; static int vb_all_sel, vb_all_pad; // (All: the row's window, over the page; how far down, what's left of a flick; its chosen card, by the D-pad)
static int vb_lock, vb_held = -1; // (a touch: locked to across, 1, or down, 2; the row it's moving)
static int vb_free; static float vb_vy; static Spring vb_go; // (the page moved by a finger; how fast it still goes; on its way to the chosen row)
static int vb_free_x[VB_ROWS + 1]; static float vb_vx[VB_ROWS + 1]; static Spring vb_xs[VB_ROWS + 1]; // (the same of each row: it stays where it was left until the D-pad moves in it)
static struct { int what, r, k; } vb_do; // (asked for while the page is drawn, done once it all is: VB_DO_...)
enum { VB_DO_OPEN = 1, VB_DO_ALL, VB_DO_PLAY, VB_DO_QUICK };
static void draw_vb_all(void);
static void vb_all_open(int r) { vb_all_row = r; vb_all_scroll = vb_all_v = 0; vb_all_sel = vb_all_pad = 0; sfx(SFX_OPEN); }
// ----- a video's overview, opened from its card: its picture, its name, its episodes (a show's, on an
//       episode site), and Play, Favourite, Save (or an Offline copy for a long one) -----
// Its picture grows out of the card as the page goes dark behind it, and what's said of it comes in line by line; it
// goes back the same way. A video played from it grows out of that picture.
static int vbd_on, vbd_row, vbd_card, vbd_sel, vbd_focus, vbd_btn, vbd_n; // (vbd_on: 1 open; 2 behind a video opened from it, still growing; 0 closed, or on its way back)
static Spring vbd_s; static unsigned vbd_at, vbd_sel_at, vbd_play_at;     // (how far in it is, 0 to 1; since when; another episode chosen, its Play tapped: when)
static Rect vbd_from; static unsigned vbd_from_no;                        // (its card, where the page had it last, and in which frame)
static LvPost *vbd_eps; // (copies: the episodes in order, or the one video)
static int vbd_epn[64];
static void vbd_free(void) { lv_posts_free(vbd_eps, vbd_n); vbd_eps = NULL; vbd_n = 0; vbd_on = 0; vbd_s = (Spring){0, 0}; }
static void vb_detail_open(int r, int k) {
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n) return;
  vbd_free();
  VRow *row = &vrows[r];
  int es = vb_episode_site();
  char key[200], k2[200]; int ep;
  int is_show = vb_series(&row->p[k], es, key, sizeof key, &ep);
  // the show's episodes here: this card's, and those kept aside with the same name
  int cap = 1 + row->nex; LvPost *l = calloc(cap + 1, sizeof *l); int n = 0;
  if (!l) return;
  if (!post_copy(&row->p[k], &l[n])) { free(l); sfx_nope(); say(NO_MEMORY); return; }
  vbd_epn[n] = is_show ? ep : 0; n++;
  for (int i = 0; is_show && i < row->nex && n < 64; i++) { int e2; if (vb_series(&row->ex[i], es, k2, sizeof k2, &e2) && !strcmp(key, k2) && post_copy(&row->ex[i], &l[n])) { vbd_epn[n] = e2; n++; } }
  for (int a = 1; a < n; a++) for (int b = a; b > 0 && vbd_epn[b - 1] > vbd_epn[b]; b--) { // (in episode order)
    LvPost t = l[b]; l[b] = l[b - 1]; l[b - 1] = t; int te = vbd_epn[b]; vbd_epn[b] = vbd_epn[b - 1]; vbd_epn[b - 1] = te; }
  vbd_eps = l; vbd_n = n; vbd_row = r; vbd_card = k; vbd_sel = 0; vbd_focus = 0; vbd_btn = 0;
  vbd_on = 1; vbd_at = now_at(); vbd_sel_at = vbd_play_at = vbd_from_no = 0; sfx(SFX_OPEN);
}
// (a round Play button: its disc, light on top, the triangle; sc: its size, sunk under a finger; at: when it was
//  tapped (0 not), from which it swells and settles, a ring and a flash bursting out, the triangle leaping forward)
#define PLAY_POP 16
static void play_disc(float cx, float cy, float r, float sc, unsigned at) {
  const float pu = run(at, PLAY_POP), left = 1 - pu;
  if (pu < 1) {
    pop_ring_at(at, cx, cy, r, ACC);
    SOFT(1);
    circle(cx, cy, r * (1 + pu * 1.6f), with_alpha(TEXT, (int)(70 * left * left))); // (the flash)
    sc *= 1 + 0.24f * sinf(pu * 3.14159f) * (1 - pu * 0.4f);
  }
  GROUP(0, 0, sc, cx, cy, 1);
  circle(cx, cy + 2, r, RGBA(0, 0, 0, 90));
  circle(cx, cy, r, pu < 1 ? mix_col(ACC, TEXT, 0.25f * left) : ACC);
  gloss(cx, cy, r, RGBA(255, 255, 255, 80));
  vc_tri(cx - 3 + (pu < 1 ? 7 * sinf(pu * 3.14159f) : 0), cy, r * 0.5f, RGBA(20, 12, 16, 255));
}
// (what's asked of it: 0 play, 1 favourite, 2 save)
static void vbd_act(int b) {
  const int site = vsource_site(vb_src);
  if (b == 1) { if (site >= 0) fav_toggle_video(&vbd_eps[vbd_sel], site); return; }
  vbd_on = 2; vb_from = 2;
  vb_play_list(vbd_row, vbd_card, vbd_eps, vbd_n, vbd_sel);
  if (screen != S_WEBVIEW) { vbd_on = 1; return; }
  if (b == 2) { if (wv_is_long()) wv_offline(); else sw_open(); }
}
// Its picture on its way between its card (a) and its place in the overview (b): all of what the one shows of it,
// little by little all of what the other does
static void vb_big_between(int r, int k, const Rect *a, const Rect *b, float u, float al) {
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n) return;
  vita2d_texture *card = vb_tex(&vrows[r], k), *big = NULL;
  for (int j = 0; j < 3; j++) if (vb_big[j].state == 2 && vb_big[j].r == r && vb_big[j].k == k && vb_big[j].rg == vrows[r].rg && (!big || !vb_big[j].stale)) { big = vb_big[j].t; vb_big[j].used = drawn_no; }
  // (a poster isn't a part of the banner, as a card's still is: the banner grows under it as it fades)
  const int poster = k < VB_PER && vrows[r].poster[k] && big;
  for (int j = poster ? 0 : 1; j < 2; j++) {
    vita2d_texture *t = j ? card ? card : big : big;
    const float a1 = !poster || !j ? al : al * (1 - cv_part(u, 0.1f, 0.7f));
    if (!t || (poster && j && !card) || a1 <= 0) continue;
    const float tw = vita2d_texture_get_width(t), th = vita2d_texture_get_height(t);
    const float s0 = fmaxf(a->w / tw, a->h / th), s1 = fmaxf(fmaxf(VB_BW / tw, VB_BH / th), fmaxf(b->w / tw, b->h / th));
    const float w0 = a->w / s0, h0 = a->h / s0, w1 = b->w / s1, h1 = b->h / s1, sw = cv_mix(w0, w1, u), sh = cv_mix(h0, h1, u);
    const float w = cv_mix(a->w, b->w, u), h = cv_mix(a->h, b->h, u);
    DRAW_GUARD(w, h, sw, sh);
    if (w < 1 || h < 1 || sw < 1 || sh < 1) return;
    vita2d_draw_texture_tint_part_scale(t, cv_mix(a->x, b->x, u), cv_mix(a->y, b->y, u), cv_mix((tw - w0) / 2, (tw - w1) / 2, u), cv_mix((th - h0) / 2, (th - h1) * 0.3f, u), sw, sh, w / sw, h / sh, RGBA(255, 255, 255, (int)(255 * a1)));
  }
}
static float vbd_in(int k, float u) { return vbd_on == 1 ? cv_out3(run(vbd_at + 5 + k * 3, 18)) : vbd_on ? 1 : cv_part(u, 0.45f, 0.95f); } // (the k-th line of it, coming in; all of them together as it goes)
#define VBD_LINE(k) const float NAMED(e_, __LINE__) = vbd_in(k, u); GROUP(0, 22 * (1 - NAMED(e_, __LINE__)), 1, 0, 0, NAMED(e_, __LINE__))
// (u: how far in it is, 0 to 1. The page under it is drawn before)
static void draw_vb_detail(float u) {
  const LvPost *p = &vbd_eps[vbd_sel];
  const int whole = u == 1;
  const Rect to = {W * 0.40f, 0, W * 0.60f, 300};
  vita2d_draw_rectangle(0, 0, W, H, whole ? VB_BG : RGBA(8, 6, 10, (int)(255 * cv_soft(cv_part(u, 0, 0.75f)))));
  // the picture: the card's, over the right of the page, fading into it
  vb_big_ask(vbd_row, vbd_card);
  Rect now = to; // (where it is, on its way)
  if (!(vbd_on == 2 && fly_card(&wfly, wfly.id, to.x, to.y, to.w, to.h))) {
    if (whole) vb_big_draw(vbd_row, vbd_card, to.x, to.y, to.w, to.h, 1, 1, 0);
    else {
      const int has = vbd_from_no && drawn_no - vbd_from_no <= 1;
      const Rect from = has ? vbd_from : (Rect){to.x + to.w * 0.1f, to.y + to.h * 0.1f, to.w * 0.8f, to.h * 0.8f};
      now = (Rect){cv_mix(from.x, to.x, u), cv_mix(from.y, to.y, u), cv_mix(from.w, to.w, u), cv_mix(from.h, to.h, u)};
      SOFT(1);
      vb_big_between(vbd_row, vbd_card, &from, &to, u, has ? 1 : cv_01(u));
    }
  }
  const float edge = whole ? 1 : cv_part(u, 0.45f, 1);
  if (edge > 0) { // (its left edge and its foot fade into the page, wherever it is)
    grad(now.x - 1, now.y - 1, 240 * now.w / to.w, now.h + 2, VB_BG, (int)(255 * edge), 0, 1);
    grad(now.x - 1, now.y + now.h * (1 - 110 / to.h), now.w + 2, now.h * 110 / to.h + 1, VB_BG, 0, (int)(255 * edge), 0);
  }
  int back;
  { // back
    const float e = vbd_in(0, u), sc = sink(key_of(28, 40, 1), touch_on(10, 8, 56, 56));
    GROUP(-16 * (1 - e), 0, sc, 36, 34, e);
    circle(36, 34, 20, with_alpha(SURF2, 220)); icon("back", 36, 34, TEXT);
    back = hit(10, 8, 56, 56);
  }
  { // its name (two lines), what it is; another episode's coming in as it's chosen
    static char tt[200], l1[200], sub[120], about[120]; static const char *rest; static unsigned of_at; static int of_sel = -1, of_ver; // (cut in two once, not each frame)
    const int maxw = (int)to.x - 20;
    if (of_at != vbd_at || of_sel != vbd_sel || of_ver != shows_ver) {
      of_at = vbd_at; of_sel = vbd_sel; of_ver = shows_ver; rest = NULL;
      vb_names(&vrows[vbd_row], vbd_card, p, 1, tt, sizeof tt, sub, sizeof sub, about, sizeof about); if (!tt[0]) snprintf(tt, sizeof tt, "Video");
      if (text_w(26, tt) <= maxw) snprintf(l1, sizeof l1, "%s", tt);
      else { size_t cut = 0; for (size_t i = 0; tt[i]; i++) if (tt[i] == ' ') { char tr[200]; snprintf(tr, sizeof tr, "%.*s", (int)i, tt); if (text_w(26, tr) > maxw) break; cut = i; }
             if (!cut) cut = strlen(tt);
             snprintf(l1, sizeof l1, "%.*s", (int)cut, tt); rest = tt[cut] ? tt + cut + 1 : NULL; }
    }
    const float se = cv_out3(run(vbd_sel_at, 14));
    GROUP(16 * (1 - se), 0, 1, 0, 0, se);
    const int y = rest ? 132 : 108; // (its last line)
    { VBD_LINE(0); for (int o = 0; o < 2; o++) text_fit(30 + o, rest ? 100 : 108, TEXT, 26, l1, maxw); }
    if (rest) { VBD_LINE(1); for (int o = 0; o < 2; o++) text_fit(30 + o, 132, TEXT, 26, rest, maxw); }
    const int site = vsource_site(vb_src);
    char meta[200]; snprintf(meta, sizeof meta, "%s%s%s", sub, sub[0] ? "  \u00b7  " : "", site >= 0 ? LV_SITES[site].name : "");
    { VBD_LINE(2); text_fit(30, y + 26, DIM, 15, meta, maxw + 30); }
    if (about[0]) { VBD_LINE(3); text_fit(30, y + 49, FAINT, 14, about, maxw); }
  }
  // the buttons: Play, Favourite, Save (Offline for a long one)
  int fav = fav_find(0, p->page) >= 0; // (0: a video)
  int site = vsource_site(vb_src), longv = site >= 0 && lv_is_long(&LV_SITES[site], p), act = -1;
  const char *bl[3] = {vbd_n > 1 ? "Play this episode" : "Play", fav ? "♥ Favourite" : "♡ Favourite", longv ? "↓ Offline copy" : "↓ Save"};
  float bx = 30, by = 200;
  for (int b = 0; b < 3; b++) {
    const int bw = text_w(16, bl[b]) + (b == 0 ? 64 : 36);
    const float pu = b == 0 ? run(vbd_play_at, PLAY_POP) : 1, out = pu < 1 ? 6 * sinf(pu * 3.14159f) : 0, lit = b == 1 ? on_off(key_of(28, 42, 1), fav) : 0;
    const unsigned bg = b == 0 ? ACC : mix_col(SURF2, ACC, 0.45f * lit);
    VBD_LINE(3 + b);
    GROUP(0, 0, sink(key_of(28, 44 + b, 1), vbd_on == 1 && touch_on(bx, by, bw, 44)), bx + bw / 2.0f, by + 22, 1);
    // (Play, tapped: the pill swells and a glow runs out from it, the triangle leaps)
    if (out > 0) glow_box(bx - out, by - out, bw + 2 * out, 44 + 2 * out, 22 + out, 4 + 20 * pu, with_alpha(ACC, (int)(110 * (1 - pu))));
    rrect_round(bx - out, by + 3 - out, bw + 2 * out, 44 + 2 * out, 22 + out, RGBA(0, 0, 0, 90));
    rrect_round(bx - out, by - out, bw + 2 * out, 44 + 2 * out, 22 + out, pu < 1 ? mix_col(bg, TEXT, 0.3f * (1 - pu)) : bg);
    sheen(bx - out, by - out, bw + 2 * out, 44 + 2 * out, 22 + out, 0, 0.6f, 44);
    if (b == 0) vc_tri(bx + 26 + (pu < 1 ? 8 * sinf(pu * 3.14159f) : 0), by + 22, 10, RGBA(20, 12, 16, 255));
    text(bx + (b == 0 ? 44 : 18), by + 29, b == 0 ? RGBA(20, 12, 16, 255) : TEXT, 16, bl[b]);
    if (vbd_focus == 0 && vbd_btn == b && vbd_on == 1) focus_ring_round(bx, by, bw, 44, 22);
    if (hit((int)bx, (int)by, bw, 44)) { vbd_focus = 0; vbd_btn = b; act = b; }
    bx += bw + 12;
  }
  // the episodes: numbered pills, the chosen one lit
  const int was = vbd_sel;
  if (vbd_n > 1) {
    { VBD_LINE(6); text(30, 290, TEXT, 18, "Episodes"); textf(38 + text_w(18, "Episodes"), 290, FAINT, 14, "%d", vbd_n); }
    static unsigned char seen[64]; static unsigned seen_at; static int seen_ver = -1; // (how far each was watched)
    if (seen_at != vbd_at || seen_ver != wres_ver) {
      seen_at = vbd_at; seen_ver = wres_ver;
      for (int i = 0; i < vbd_n && i < 64; i++) { const int w = wres_find(wres_key(&vbd_eps[i])); seen[i] = w >= 0 && wres[w].dur > 0 && wres[w].secs > 0 ? (unsigned char)fmaxf(1, fminf(255, 255.0f * wres[w].secs / wres[w].dur)) : 0; }
    }
    const int cols = 8, pw = 100, phh = 40, gx = 30, gy = 306;
    for (int i = 0; i < vbd_n; i++) {
      const float x = gx + (i % cols) * (pw + 10), y = gy + (i / cols) * (phh + 10), lit = on_off(key_of(28, 100 + i, 2), i == vbd_sel);
      if (y > H - 20) break;
      VBD_LINE(6 + (i < 10 ? i : 10));
      GROUP(0, 0, sink(key_of(28, 200 + i, 1), vbd_on == 1 && touch_on(x, y, pw, phh)), x + pw / 2.0f, y + phh / 2.0f, 1);
      rrect_round(x, y, pw, phh, 14, mix_col4(SURF2, with_alpha(ACC, 230), lit));
      char el[24]; if (vbd_epn[i] > 0) snprintf(el, sizeof el, "Ep %d", vbd_epn[i]); else snprintf(el, sizeof el, "%d", i + 1);
      text_center((int)(x + pw / 2), (int)y + 26, mix_col(TEXT, RGBA(20, 12, 16, 255), lit), 15, el);
      if (i < 64 && seen[i]) { rrect(x + 16, y + phh - 7, pw - 32, 3, 1.5f, mix_col4(RGBA(255, 255, 255, 50), RGBA(20, 12, 16, 70), lit)); rrect(x + 16, y + phh - 7, fmaxf(3, (pw - 32) * seen[i] / 255.0f), 3, 1.5f, mix_col(ACC, RGBA(20, 12, 16, 255), lit)); }
      if (i == vbd_sel && vbd_focus == 1 && vbd_on == 1) focus_ring_round(x, y, pw, phh, 14);
      if (hit((int)x, (int)y, pw, phh)) { if (vbd_sel == i) act = 0; else { vbd_sel = i; vbd_focus = 1; sfx(SFX_TICK); } }
    }
  }
  if (vbd_on != 1) return;
  // the buttons on the pad
  if (back || (in.pressed & SCE_CTRL_CIRCLE)) { sfx(SFX_BACK); vbd_on = 0; return; }
  if (in.pressed & SCE_CTRL_DOWN && vbd_n > 1) { if (vbd_focus == 0) vbd_focus = 1; else if (vbd_sel + 8 < vbd_n) vbd_sel += 8; sfx(SFX_TICK); }
  if (in.pressed & SCE_CTRL_UP) { if (vbd_focus == 1 && vbd_sel >= 8) vbd_sel -= 8; else vbd_focus = 0; sfx(SFX_TICK); }
  if (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT)) {
    const int d = in.pressed & SCE_CTRL_RIGHT ? 1 : -1, b0 = vbd_btn, s0 = vbd_sel;
    if (vbd_focus == 0) vbd_btn = vbd_btn + d < 0 ? 0 : vbd_btn + d > 2 ? 2 : vbd_btn + d;
    else if (vbd_sel + d >= 0 && vbd_sel + d < vbd_n) vbd_sel += d;
    if (b0 != vbd_btn || s0 != vbd_sel) sfx(SFX_TICK); else sfx_bump();
  }
  if (vbd_sel != was) vbd_sel_at = now_at();
  if (in.pressed & SCE_CTRL_CROSS) act = vbd_focus == 1 ? 0 : vbd_btn;
  if (in.pressed & SCE_CTRL_TRIANGLE) act = 1;
  if (act >= 0) { if (act != 1) sfx(SFX_SELECT); if (act == 0) vbd_play_at = now_at(); vbd_act(act); }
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
// A row's heading: its name, over its first card's edge; the chosen row's lit, with "See all ›" at the right (its All)
// (its chosen card lifts: it makes a little room)
static int vb_row_head(int r, float ry, const char *title, int see_all, int cards) {
  const float on = on_off(key_of(28, 20 + r, 1), r == vb_row);
  GROUP(0, -2 * on_off(key_of(28, 30 + r, 1), r == vb_row && cards && !in.touching), 1, 0, 0, 1);
  text(30, ry + 20, mix_col(DIM, TEXT, on), 18, title);
  const float e = see_all ? on : 0;
  if (e < 0.01f) return 0;
  const char *s = "See all";
  const int sw = text_w(14, s), x = W - 30 - sw - 14;
  GROUP(16 * (1 - e), 0, 1, 0, 0, e);
  text(x, ry + 19, DIM, 14, s);
  icon_sc("chev_r", x + sw + 8, ry + 14, 0.6f, DIM);
  return hit(x - 10, (int)ry - 2, sw + 34, 32) && in.tap_y > 0;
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
  Lines f = kept_lines(DATA "/vb_hidden.txt");
  char line[32];
  while (nvbh < VBH_MAX && line_next(&f, line, sizeof line)) { unsigned h = (unsigned)strtoul(line, NULL, 16); if (h) vbh[nvbh++] = h; }
  lines_end(&f);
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
    if (vbh_has(&p[i])) { post_drop(&p[i]); continue; }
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
  post_drop(&row->p[k]);
  memmove(row->p + k, row->p + k + 1, (row->n - k - 1) * sizeof *row->p);
  if (k < VB_PER) {
    tray_let(&vb_tray, row->pic[k]);
    int m = VB_PER - k - 1;
    memmove(row->pic + k, row->pic + k + 1, m * sizeof *row->pic); row->pic[VB_PER - 1] = (PicRef){0};
    memmove(row->ts + k, row->ts + k + 1, m * sizeof *row->ts); row->ts[VB_PER - 1] = 0;
    memmove(row->epc + k, row->epc + k + 1, m * sizeof *row->epc); row->epc[VB_PER - 1] = 1;
    memmove(row->at + k, row->at + k + 1, m * sizeof *row->at);
    memmove(row->show + k, row->show + k + 1, m * sizeof *row->show); row->show[VB_PER - 1] = 0;
    memmove(row->poster + k, row->poster + k + 1, m); row->poster[VB_PER - 1] = 0;
    vb_shows_seen = -1;
  }
  row->n--; vb_built++;
  row->pv = 0;
  vb_big_drop();
}
static int vb_hide(int r, int k) {
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n) return 0;
  LvPost key;
  if (!post_copy(&vrows[r].p[k], &key)) return 0;
  vbh_add(&key);
  pthread_mutex_lock(&vbmx);
  for (int q = 0; q < VB_ROWS; q++) // (the same video in other rows too)
    for (int i = vrows[q].n - 1; i >= 0; i--) if (vb_same_post(&vrows[q].p[i], &key)) vb_row_remove(q, i);
  pthread_cond_broadcast(&vbcv);
  pthread_mutex_unlock(&vbmx);
  lv_posts_free_one(&key);
  if (vb_col[r] > 0 && vb_col[r] >= vrows[r].n) vb_col[r] = vrows[r].n ? vrows[r].n - 1 : 0;
  return 1;
}
// ---- quick actions: a card held still (or △ on it): a sheet comes up with what can be done with it ----
static int vbq_on, vbq_row, vbq_card, vbq_sel; static Rect vbq_from; static unsigned vbq_from_no; // (vbq_from: its card, where the page has it)
static void vb_quick_open(int r, int k) {
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n) return;
  vbq_on = 1; vbq_row = r; vbq_card = k; vbq_sel = 0; vbq_from_no = 0;
  sfx(SFX_MORE);
}
static int vb_in_window(void) { return vbd_on || vbq_on || vb_all_row >= 0; }
static void vb_quick_close(void) { if (vbq_on) { vbq_on = 0; sfx(SFX_CLOSE); } }
// (what it does: 0 play, 1 overview, 2 favourite, 3 save, 4 hide)
static void vb_quick_act(int a) {
  int r = vbq_row, k = vbq_card, site = vsource_site(vb_src);
  vbq_on = 0;
  if (r < 0 || r >= VB_ROWS || k < 0 || k >= vrows[r].n) return;
  switch (a) {
    case 0: sfx(SFX_SELECT); vb_play(r, k); break;
    case 1: vb_detail_open(r, k); break;
    case 2: if (site >= 0) { sfx(SFX_TOGGLE); fav_toggle_video(&vrows[r].p[k], site); } break;
    case 3: if (is_saved(&vrows[r].p[k])) { say("Already in your vault"); break; }
            sfx(SFX_SELECT); vb_play(r, k);
            if (screen == S_WEBVIEW) { if (wv_is_long()) wv_offline(); else sw_open(); }
            break;
    case 4: if (vb_hide(r, k)) { sfx(SFX_DELETE); say("Hidden: it won't be shown in the catalogue again"); } else { sfx_nope(); say(NO_MEMORY); } break;
  }
}
static void draw_vb_quick(void) {
  if (vbq_row < 0 || vbq_row >= VB_ROWS || vbq_card >= vrows[vbq_row].n) { vbq_on = 0; return; }
  VRow *row = &vrows[vbq_row]; const LvPost *p = &row->p[vbq_card];
  const int n = 5, ih = 46, pw = 440, ph = 96 + n * ih + 14, px = (W - pw) / 2, py = H - ph - 18;
  int saved = is_saved(p), fav = fav_find(0, p->page) >= 0;
  const char *lab[5] = {vb_prog(row, vbq_card) ? "Resume" : "Play", "Details", fav ? "Remove from Favourites" : "Add to Favourites", saved ? "In your vault" : "Save to vault", "Hide this video"};
  const char *ic[5] = {"play_fill", "info", fav ? "heart_fill" : "heart", saved ? "check" : "save", "eye_off"};
  WINDOW(115, GO_DOWN, px, py, pw, ph);
  popup_backdrop(110, win_up);
  // (the panel: glass, its picture and name at the top)
  glass_ex(px, py, pw, ph, 1, 22);
  { // (the picture comes out of the card, into its place here)
    const Rect at = on_screen(px + 16, py + 14, 120, 68), from = vbq_from_no ? vbq_from : at;
    const float u = win_in.s.x;
    const Rect b = {cv_mix(from.x, at.x, u), cv_mix(from.y, at.y, u), cv_mix(from.w, at.w, u), cv_mix(from.h, at.h, u)};
    vita2d_texture *t = vb_tex(row, vbq_card);
    GROUP_NONE();
    SOFT(u != 1);
    if (t) draw_cover_round(t, b.x, b.y, b.w, b.h, 10, RGBA(255, 255, 255, 255));
    else rrect(b.x, b.y, b.w, b.h, 10, SURF);
  }
  char tt[160], ts[4], ta[4]; vb_names(row, vbq_card, p, 1, tt, sizeof tt, ts, sizeof ts, ta, sizeof ta); if (!tt[0]) snprintf(tt, sizeof tt, "Video");
  const int tx = px + 150; // (beside its picture)
  { const float e = win_item(0);
    GROUP(16 * (1 - e), 0, 1, 0, 0, e);
    text_fade(tx, py + 42, TEXT, 18, tt, pw - 166, mix_col(SURF2, ACC, 0.32f), 2);
    int site = vsource_site(vb_src); const char *sn = site >= 0 ? LV_SITES[site].name : "";
    if (p->duration > 0) textf(tx, py + 66, DIM, 13, "%d:%02d  \xc2\xb7  %s", p->duration / 60, p->duration % 60, sn); else text(tx, py + 66, DIM, 13, sn); }
  // (the actions: each slides in a moment after the one above; the light goes to the chosen one)
  int act = -1;
  { const float ly = py + 96 + follow_from(key_of(28, 50, 1), vbq_sel, vbq_sel, 0.42f) * ih, bad = on_off(key_of(28, 51, 1), vbq_sel == 4);
    SOFT(ly != floorf(ly));
    rrect_round(px + 10, ly, pw - 20, ih - 6, 14, with_alpha(mix_col(ACC, ACC2, bad), (int)(60 * win_item(1)))); }
  for (int i = 0; i < n; i++) {
    const float iy = py + 96 + i * ih, e = win_item(1 + i);
    GROUP(0, 14 * (1 - e), sink(key_of(28, 52 + i, 1), touch_on(px + 10, iy, pw - 20, ih - 6)), px + pw / 2.0f, iy + ih / 2.0f, e);
    const unsigned col = i == 4 ? ACC2 : i == 3 && saved ? DIM : TEXT;
    icon_sc(ic[i], px + 36, iy + (ih - 6) / 2.0f, 0.85f, i == 2 && fav ? ACC : col);
    text(px + 62, (int)(iy + (ih - 6) / 2.0f + 6), col, 16, lab[i]);
    if (i == vbq_sel && !in.touching) focus_ring_round(px + 10, iy, pw - 20, ih - 6, 14);
    if (win_up > 0.5f && hit(px + 10, (int)iy, pw - 20, ih - 6)) { vbq_sel = i; act = i; }
  }
  win_done(22);
  if (act < 0) {
    if (in.tap && !(in.tap_x >= px && in.tap_x < px + pw && in.tap_y >= py && in.tap_y < py + ph)) { vb_quick_close(); return; } // (outside: closed)
    if (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE)) { vb_quick_close(); return; }
    if (in.pressed & SCE_CTRL_DOWN) { if (vbq_sel < n - 1) { vbq_sel++; sfx(SFX_TICK); } else sfx_bump(); }
    if (in.pressed & SCE_CTRL_UP) { if (vbq_sel > 0) { vbq_sel--; sfx(SFX_TICK); } else sfx_bump(); }
    if (in.pressed & SCE_CTRL_CROSS) act = vbq_sel;
  }
  if (act >= 0) vb_quick_act(act);
}

// ---------- the full view, opened from here: whose card its picture came out of, and goes back to ----------
// The card that stands for the k-th of the full view's list (the row it's in: *r), or -1
static int upnext_is(int j, const char *page); // (favs.c)
static int vb_card_of(int k, int *r) {
  *r = vb_list_row;
  if (*r < 0 || vb_list_gen != (unsigned)wgen || k < 0 || k >= nposts) return -1;
  if (*r == VB_ROWS) return upnext_is(k, posts[k].page) ? k : -1;
  if (vb_list_card >= 0) return vb_list_card < vrows[*r].n ? vb_list_card : -1; // (a show's episodes: all of them its card's)
  return k < vrows[*r].n && vb_same_post(&vrows[*r].p[k], &posts[k]) ? k : -1;
}
static vita2d_texture *vb_pic_of(int k) { int r; const int c = vb_card_of(k, &r); return c < 0 || r >= VB_ROWS ? NULL : vb_tex(&vrows[r], c); }
// (whether a card's picture is the one in the full view, or on its way there or back)
static int vb_flies(int r, int k) {
  if (!wfly.phase || wv_back != S_VIDEOS || (wfly.phase == FLY_OUT && vb_from)) return 0;
  int q;
  return vb_card_of(wv, &q) == k && q == r;
}

// ---------- the rows ----------
static int vb_cards_in(int r) { return r == VB_ROWS ? upnext_n() : vrows[r].n < VB_SHOW ? vrows[r].n : VB_SHOW; } // (the cards a row shows)
static int vb_places(int r) { return r == VB_ROWS ? upnext_n() : vrows[r].state == 2 && vrows[r].n ? vb_cards_in(r) + 1 : 0; } // (and its last place, All)
static float vb_along(int r, int k) { return k < 0 ? 0 : fmaxf(0, vb_at(r, k) - (W - 60 - vb_w(r, k)) / 2.0f); } // (how far along a row is with its k-th place in the middle)
static float vb_down(int r) { // (how far down the page is with a row just under the banner)
  int n = 0;
  for (int q = 0; q < r && q < VB_ROWS; q++) n += vb_row_shown(q);
  return r == 0 ? 0 : HERO_H - 4 + n * VB_ROW_H - HERO_MIN - 6;
}
// (the All window's grid: justified rows, as the Browser's. Its x from the window's own edge)
static Grid vba_grid;
static int vba_row;
static float vba_aspect(int k) { if (vrows[vba_row].poster[k]) return 2 / 3.0f; const LvPost *p = &vrows[vba_row].p[k]; return p->guess == 1 || p->width <= 0 || p->height <= 0 ? 16 / 9.0f : fmaxf(0.7f, fminf(16 / 9.0f, (float)p->width / p->height)); }
static void vba_lay(int r) {
  static unsigned built; static int gen = -1;
  const int n = vrows[r].n < VB_PER ? vrows[r].n : VB_PER;
  if (vba_grid.r && vba_row == r && built == vb_built && gen == vb_gen && vba_grid.n == n) return;
  const float lpad = grid_lpad, tpad = grid_tpad;
  const int rh = ROW_H;
  vba_row = r; built = vb_built; gen = vb_gen;
  grid_lpad = 72; grid_tpad = 0; ROW_H = VBA_CH; // (872 across: the window's inside)
  grid_build(&vba_grid, n, vba_aspect);
  grid_lpad = lpad; grid_tpad = tpad; ROW_H = rh;
}
// The card of the one shown in the full view, in sight: what's seen of the page as its picture goes back to it
static void vb_bring(int k) {
  int r; const int c = vb_card_of(k, &r);
  if (c < 0) return;
  if (vb_all_row >= 0 && vb_all_row == r) {
    vba_lay(r);
    if (c >= vba_grid.n) return;
    const float y = vba_grid.r[c].y;
    if (y < vb_all_scroll || y + vba_grid.r[c].h > vb_all_scroll + VBA_H) vb_all_scroll = fmaxf(0, floorf(y - 60));
    vb_all_v = 0; vb_all_sel = c;
    return;
  }
  const int last = vb_places(r) - 1;
  vb_row = r; vb_col[r] = c < last ? c : last < 0 ? 0 : last;
  const float x = 30 + vb_at(r, vb_col[r]) - vb_x[r], y = vb_down(r);
  if (x < 0 || x + vb_w(r, vb_col[r]) > W) vb_x[r] = vb_along(r, vb_col[r]);
  vb_vx[r] = vb_vy = 0;
  if (r ? fabsf(vb_y - y) > 150 : vb_y > 60) { vb_y = y; vb_free = 0; }
}
static Cards vb_cards; static int vb_cards_gen = -1;
static struct { float x, y, w, h; int on; } vb_ring; // (the chosen one, for the ring: drawn over them all)
// (whose card it is, wherever it is among them)
static uintptr_t upnext_key(int j); static Pic *upnext_pic(int j); // (favs.c)
static uintptr_t vb_card_key(int r, int k) { return r == VB_ROWS ? upnext_key(k) : (uintptr_t)(vrows[r].p[k].page ? vrows[r].p[k].page : vrows[r].p[k].preview); }
static Pic *vb_card_pic(int r, int k) { return r == VB_ROWS ? upnext_pic(k) : k < VB_PER ? tray_find(&vb_tray, vrows[r].pic[k]) : NULL; }
static void vb_len_pill(float right, float y, int secs) {
  char l[16];
  snprintf(l, sizeof l, secs >= 3600 ? "%d:%02d:%02d" : "%d:%02d", secs >= 3600 ? secs / 3600 : secs / 60, secs >= 3600 ? secs / 60 % 60 : secs % 60, secs % 60);
  const int lw = text_w(11, l) + 12;
  rrect(right - lw, y, lw, 18, 9, RGBA(0, 0, 0, 160)); text(right - lw + 6, y + 13, TEXT, 11, l);
}
// (the dark at a card's foot its name is read on: inside its round corners)
static void foot_shade(float x, float y, float w, float h, float d) {
  grad(x, y + h - d, w, d - 12, RGBA(0, 0, 0, 255), 0, 150, 0);
  rrect_foot(x, y + h - 12, w, 12, 12, RGBA(0, 0, 0, 150));
}
// One card, at x, y (whole pixels); by: moved aside by a chosen one's growing; L: how far it's lifted itself
static void vb_draw_card(Card *c, const CardAt *go, int r, int k, float x, float y, float by, float hh) {
  const int up = r == VB_ROWS;
  VRow *row = up ? NULL : &vrows[r];
  const int cw = vb_w(r, k);
  const float L = c->lift.x, gx = (vb_pic_w(cw) - cw) / 2.0f * L; // (up to its picture's own size, sideways and down: its row's heading is right above)
  const float X = x - gx, Y = y - 2 * L, CW = cw + 2 * gx, CH = VB_CH + (VB_PH - VB_CH) * L;
  // (its picture's in the full view or the overview, or on its way there or back: its place is empty)
  if (vb_flies(r, k) && fly_card(&wfly, wfly.id, X + by + go->dx, Y + go->dy, CW, CH)) { if (wfly.phase != FLY_OUT) c->lift = (Spring){0, 0}; return; }
  if (vbd_eps && !up && r == vbd_row && k == vbd_card) { vbd_from = on_screen(X + by + go->dx, Y + go->dy, CW, CH); vbd_from_no = drawn_no; return; }
  if (vbq_on && !up && r == vbq_row && k == vbq_card) { vbq_from = on_screen(X + by + go->dx, Y + go->dy, CW, CH); vbq_from_no = drawn_no; }
  const int mine = in.down_x >= x && in.down_x < x + cw && in.down_y >= y && in.down_y < y + VB_CH && in.down_y > hh && in.down_y < H - BAR;
  GROUP(go->dx + by, go->dy, go->sc * sink(key_of(11, r << 9 | (k & 511), 4), mine && in.touching && !in.moved), x + cw / 2.0f, y + VB_CH / 2.0f, go->a);
  if (L > 0.01f) { // (its shadow: a soft one wide, a darker one close)
    rrect(X - 4 * L, Y + 10 * L, CW + 8 * L, CH, 16, RGBA(0, 0, 0, (int)(45 * cv_01(L))));
    rrect(X + 2, Y + 6 * L, CW - 4, CH, 12, RGBA(0, 0, 0, (int)(90 * cv_01(L))));
  }
  vita2d_texture *t = up ? upnext_tex(k, vb_pic_w(cw), VB_PH) : vb_tex(row, k);
  if (t) {
    const float in_ = pic_in(vb_card_pic(r, k)); // (just come: it fades in over its placeholder, settling from a touch smaller)
    if (in_ < 1) skeleton(X, Y, CW, CH, 10);
    GROUP(0, 0, 0.95f + 0.05f * in_, X + CW / 2, Y + CH / 2, in_);
    round_exp = 2; draw_cover_round(t, X, Y, CW, CH, 9.6f, RGBA(255, 255, 255, 255)); round_exp = 3.5f;
  } else if (up ? upnext_state(k) != 3 : k < VB_PER && row->ts[k] == 1) { skeleton(X, Y, CW, CH, 10); spinner(X + CW / 2, Y + CH / 2, 10); }
  else blank_card(X, Y, CW, CH, 10, up || (k < VB_PER && row->ts[k] == 3) ? "No preview" : NULL);
  if (r == vb_row && k == vb_col[r] && !in.touching && L > 0.3f) { vb_ring = (typeof(vb_ring)){X + by, Y, CW, CH, 1}; }
  if (up) {
    foot_shade(X, Y, CW, CH, 54);
    text_fit(X + 10, Y + CH - 12, TEXT, 13, upnext_title(k), cw - 20);
    if (upnext_len(k) > 0) vb_len_pill(X + CW - 6, Y + 8, upnext_len(k));
    heart(X + 16, Y + 18, 6, ACC);
  } else {
    // (a poster says what it is; a still needs its name)
    const int still = k >= VB_PER || !row->poster[k], many = k < VB_PER ? row->epc[k] : 1;
    if (still && t) {
      char n[160], b[4], c[4];
      vb_names(row, k, &row->p[k], 1, n, sizeof n, b, sizeof b, c, sizeof c);
      foot_shade(X, Y, CW, CH, 54);
      text_fit(X + 10, Y + CH - 12, TEXT, 13, n, (int)cw - 20);
    }
    // (how many episodes, or how long)
    if (many > 1) { char eb[24]; snprintf(eb, sizeof eb, "%d ep", many); const int bw = text_w(11, eb) + 12; rrect(X + CW - bw - 7, Y + 7, bw, 18, 9, RGBA(0, 0, 0, 170)); text(X + CW - bw - 1, Y + 20, TEXT, 11, eb); }
    else if (row->p[k].duration > 0) vb_len_pill(X + CW - 7, Y + 7, row->p[k].duration);
    // (already in the vault: a check at its top left)
    if (is_saved(&row->p[k])) { circle(X + 17, Y + 17, 10, RGBA(0, 0, 0, 120)); circle(X + 17, Y + 17, 8, ACC); icon_sc("check", X + 17, Y + 17, 0.5f, RGBA(20, 12, 16, 255)); }
    // (watched part way in the Browser: how far, a bar along its foot)
    const int pr = vb_prog(row, k);
    if (pr) { const float bw = CW - 24; rrect(X + 12, Y + CH - 6, bw, 3, 1.5f, RGBA(255, 255, 255, 60)); rrect(X + 12, Y + CH - 6, fmaxf(3, bw * pr / 255.0f), 3, 1.5f, ACC); }
  }
  // (held still on it: its quick actions)
  if (!up) {
    charge_at(mine);
    if (mine && in.touching && !in.moved && just(in.down_frame, 24)) { charge_end(); touch_used(); in.moved = 1; vb_row = r; vb_col[r] = k; vb_do.what = VB_DO_QUICK; vb_do.r = r; vb_do.k = k; }
  }
  if (hit((int)x, (int)y, cw, VB_CH) && in.tap_y < H - BAR && in.tap_y > hh) { vb_row = r; vb_col[r] = k; vb_do.what = up ? VB_DO_PLAY : VB_DO_OPEN; vb_do.r = r; vb_do.k = k; }
}
// A row: its heading, its cards, its All. y: its top (whole pixels); hh: the banner's foot; lock: which way a finger just let go was moving
static void vb_draw_row(int r, float y, float hh, int lock) {
  const int up = r == VB_ROWS, held = in.touching && vb_lock == 1 && in.down_y > fmaxf(y, hh) && in.down_y < y + VB_CH + 40;
  VRow *row = up ? NULL : &vrows[r];
  if (vb_row_head(r, y, up ? "Up next \u00b7 your Favourites" : VROWS[r].title, !up && row->state == 2 && row->n > 0, up || (row->state == 2 && row->n > 0)) && in.tap_y < H - BAR && in.tap_y > hh) { vb_do.what = VB_DO_ALL; vb_do.r = r; }
  if (!up) {
    // (loading: the shapes of what's to come, which go as it comes in over them)
    const float g = follow_from(key_of(28, 60 + r, 1), row->state < 2, row->state < 2, 0.2f);
    if (g > 0.01f) { GROUP(0, 0, 1, 0, 0, g); for (int k = 0; k < 4; k++) skeleton(30 + k * (VB_CW + 12), y + 32, VB_CW, VB_CH, 10); if (row->state < 2) spinner(30 + VB_CW / 2, y + 32 + VB_CH / 2, 12); }
    if (row->state < 2) { if (r == vb_row && !in.touching) { vb_ring.x = 30; vb_ring.y = y + 32; vb_ring.w = VB_CW; vb_ring.h = VB_CH; vb_ring.on = 1; } return; } // (the ring on its first while it loads)
    if (row->state == 3 || !row->n) {
      GROUP(0, 0, 1, 0, 0, 1 - g);
      text(30, y + 60, FAINT, 14, row->state != 3 ? "No videos here" : row->err[0] ? row->err : "Nothing here");
      if (row->state == 3 && r > 0 && again_button(30 + again_w() / 2.0f, y + 76, 0) && in.tap_y < H - BAR) vb_retry(r); // (the first row's is in the banner)
      return;
    }
  }
  const int n = vb_cards_in(r), places = vb_places(r);
  if (vb_col[r] > places - 1) vb_col[r] = places > 0 ? places - 1 : 0; // (a remembered place past a shorter list)
  // (dragged across: it follows the finger, and past its ends less than half as far; let go, it carries on and slows
  //  by itself, no snapping back; the card nearest the middle becomes the chosen one as it goes)
  const float hi = vb_along(r, places - 1);
  if (held) { scroll_drag(&vb_x[r], -in.drag_dx, hi); vb_vx[r] = 0; vb_row = r; vb_free_x[r] = vb_free = 1; vb_held = r; }
  else if (vb_held == r) { vb_held = -1; if (in.flicked && lock == 1) vb_vx[r] = -in.fvx * 1.4f; }
  if (!held && vb_free_x[r]) scroll_run(&vb_x[r], &vb_vx[r], hi);
  else if (!held && (r == vb_row || vb_x[r] > vb_along(r, vb_col[r]) + W)) { vb_xs[r].x = vb_x[r]; vb_x[r] = spring(&vb_xs[r], vb_along(r, vb_col[r]), 0.28f, 1, 0.1f); }
  if (held || vb_vx[r] != 0) { const int c = vb_near(r, vb_x[r] + (W - 60) / 2.0f); vb_col[r] = c > places - 1 ? places - 1 : c; if (vb_col[r] < 0) vb_col[r] = 0; }
  const float at = floorf(vb_x[r] + 0.5f);
  SCROLLED(at - vb_x[r], 0);
  // (the chosen card lifts: it grows, a shadow under it, and its neighbours step aside to make room; each comes and
  //  goes by itself, so moving along is a wave, not a jump)
  const float PART = 12; // (how far each neighbour steps aside)
  struct { Card *c; CardAt go; float x; } v[12];
  int nv = 0;
  const int k0 = vb_first(r, at - 30 - 20);
  float sum = 0, pre = 0;
  vb_cards.nth = 0; // (each row's come in from its first on)
  float vx = 30 + vb_at(r, k0) - at;
  for (int k = k0; k < n && nv < 12 && vx < W + 20; k++, nv++) {
    v[nv].x = vx; vx += vb_w(r, k) + 12;
    v[nv].c = card_here(&vb_cards, vb_card_key(r, k), v[nv].x, y + 32, vb_w(r, k), VB_CH, vb_card_pic(r, k), 0, &v[nv].go);
    sum += spring(&v[nv].c->lift, r == vb_row && k == vb_col[r] && !in.touching, 0.3f, 0.78f, 0.004f);
  }
  for (int j = 0; j < nv; j++) {
    const float L = v[j].c->lift.x;
    vb_draw_card(v[j].c, &v[j].go, r, k0 + j, v[j].x, y + 32, PART * (pre - (sum - pre - L)), hh);
    pre += L;
  }
  // the All tile at the end: the whole row, in a window over the page
  if (up) return;
  const float x = 30 + vb_at(r, n) - at, cy = y + 32;
  if (x >= W || x + VB_AW <= 0) return;
  const int on = r == vb_row && vb_col[r] == n && !in.touching;
  const float lit = on_off(key_of(28, 80 + r, 1), on), mx = x + VB_AW / 2;
  GROUP(PART * pre, -2 * lit, sink(key_of(11, r << 9 | 511, 4), touch_on(x, cy, VB_AW, VB_CH)), mx, cy + VB_CH / 2.0f, 1);
  // (a card like the others, plain: how many there are, and an arrow on; chosen, it takes on the accent)
  if (lit > 0.01f) rrect_round(x + 2, cy + 8, VB_AW - 4, VB_CH, 12, RGBA(0, 0, 0, (int)(90 * lit)));
  rrect_round(x, cy, VB_AW, VB_CH, 12, mix_col(mix_col(SURF, TEXT, 0.10f), ACC, 0.35f * lit)); // (its rim)
  rrect_round(x + 1, cy + 1, VB_AW - 2, VB_CH - 2, 11, mix_col(SURF, mix_col(SURF2, ACC, 0.22f), lit));
  circle(mx, cy + 52, 22, mix_col(mix_col(SURF2, TEXT, 0.06f), ACC, lit));
  icon_sc("chev_r", mx + 1 + 3 * lit, cy + 52, 0.9f, mix_col(TEXT, RGBA(20, 12, 16, 255), lit));
  text_center((int)mx, (int)cy + 104, TEXT, 16, "See all");
  { char c[24]; snprintf(c, sizeof c, "%d videos", row->n); text_center((int)mx, (int)cy + 124, mix_col(FAINT, DIM, lit), 12, c); }
  if (on) vb_ring = (typeof(vb_ring)){x + PART * pre, cy - 2 * lit, VB_AW, VB_CH, 1};
  if (hit((int)x, (int)cy, VB_AW, VB_CH) && in.tap_y < H - BAR && in.tap_y > hh) { vb_row = r; vb_col[r] = n; vb_do.what = VB_DO_ALL; vb_do.r = r; }
}

// ---------- the banner: the chosen video, its picture over the right half (its own shape, not stretched), fading into
//            the page at its left; its name big, its tags as glass chips, Play ----------
// (foot: how far down it goes, between pixels while the rows move)
static void vb_draw_banner(float foot) {
  VRow *r0 = &vrows[0], *hr = vb_row < VB_ROWS && vrows[vb_row].n ? &vrows[vb_row] : r0;
  const int hrow = hr == r0 ? 0 : vb_row;
  int hk = vb_row < VB_ROWS && vrows[vb_row].n ? vb_col[vb_row] : 0;
  if (hk >= hr->n) hk = hr->n ? hr->n - 1 : 0;
  const float hh = floorf(foot + 0.5f), px0 = 403, pw = W - px0;
  vita2d_draw_rectangle(0, 0, W, hh, VB_BG); // (the rows pass under it)
  // (another one chosen: its picture fades in over the last one, drifting in from the side it was chosen from; the
  //  last one stays under it, as it was, until it's covered. Rested on, it slowly comes closer and drifts across, as
  //  if filmed; not with Battery saver)
  static int h_row = -1, h_k = -1, o_row = -1, o_k = -1, side = 1; static unsigned h_at; static float o_z = 1, o_pan, c_z = 1, c_pan;
  static char o_name[160], name[160], sub[96], about[120]; static int said;
  if (h_row != hrow || h_k != hk) {
    if (run(h_at, 26) > 0.3f || o_row < 0) { o_row = h_row; o_k = h_k; o_z = c_z; o_pan = c_pan; } // (gone on before it was half in: the one it was coming in over stays under)
    side = h_row == hrow && hk < h_k ? -1 : 1;
    h_row = hrow; h_k = hk; h_at = now_at();
    snprintf(o_name, sizeof o_name, "%s", name); name[0] = 0;
  }
  const float he = cv_out3(run(h_at, 26)), rest = eco_on ? 0 : cv_01((frame_no - h_at - 90) / 720.0f) * (frame_no - h_at > 90), kb = cv_soft(rest);
  if (rest > 0 && rest < 1) float_no = drawn_no;
  c_z = 1 + 0.08f * kb; c_pan = (hk & 1 ? 0.7f : -0.7f) * kb;
  if (frame_no - h_at > 14) vb_big_ask(hrow, hk); // (rested on: made the banner's size)
  if (!(wfly.phase == FLY_OUT && vb_from == 1 && wv_back == S_VIDEOS && fly_card(&wfly, wfly.id, px0, 0, pw, hh))) { // (on its way into the full view: not here)
    const int ot = he < 1 && vb_big_draw(o_row, o_k, px0, 0, pw, hh, 1, o_z, o_pan);
    int nt;
    { GROUP(side * 30 * (1 - he), 0, 1, 0, 0, he); nt = vb_big_draw(hrow, hk, px0, 0, pw, hh, 1, c_z, c_pan); }
    if (!nt && !ot) rrect(px0, 0, pw, hh, 0, RGBA(30, 20, 30, 255));
  }
  grad(px0, 0, 220, hh, VB_BG, 255, 0, 1);       // (its left edge fading into the page)
  grad(0, hh - 60, W, 60, VB_BG, 0, 255, 0);     // (and its foot)
  if (!hr->n) {
    const int site = vsource_site(vb_src);
    if (r0->state == 3) { text_fit(30, 134, ACC2, 16, r0->err, 600); if (again_button(30 + again_w() / 2.0f, 156, 0)) vb_retry(-1); }
    else if (site >= 0 && LV_SITES[site].needs_key && !wkeys[site][0]) text_fit(30, 134, ACC2, 16, "Needs your account's API key: the Browser's Filter → API key", 600);
    else if (!online_now()) text_fit(30, 134, ACC2, 16, "Offline: turn on Wi-Fi in the Vita's settings", 600);
    else { spinner(60, 140, 16); again_note(2, 90, 146, vb_again[0] + vb_again[1]); }
    return;
  }
  // (no source name over it: the source button says it already)
  if (!name[0] || said != shows_ver) { // (its show found meanwhile: called by its name)
    said = shows_ver;
    vb_names(hr, hk, &hr->p[hk], hk < VB_PER ? hr->epc[hk] : 1, name, sizeof name, sub, sizeof sub, about, sizeof about);
    if (!name[0]) snprintf(name, sizeof name, "%s", VROWS[hrow].title);
  }
  // (its name on one line, smaller if it's long; still too long, its end fades into the page, no "…". The last one's goes as it comes)
  const int maxw = (int)px0 - 10;
  const float ne = cv_out3(run(h_at, 16)), oe = cv_out2(run(h_at, 8)), ce = 1 - cv_part(HERO_H - foot, 14, 40), ty = 98 + 20 * ce; // (ce: the rows aren't up: there's room)
  SOFT(ce > 0 && ce < 1);
  if (oe < 1 && o_name[0]) { GROUP(-side * 18 * oe, 0, 1, 0, 0, 1 - oe); text_fade(30, ty, TEXT, vb_name_px(o_name, maxw), o_name, maxw, VB_BG, 3); }
  { GROUP(side * 24 * (1 - ne), 0, 1, 0, 0, ne); text_fade(30, ty, TEXT, vb_name_px(name, maxw), name, maxw, VB_BG, 3); text_fit(30, ty + 23, DIM, 15, sub, maxw); }
  // (what it's about: a line, a moment after)
  if (ce > 0 && about[0]) { const float e = cv_out3(run(h_at + 5, 16)); GROUP(side * 14 * (1 - e), 0, 1, 0, 0, e * ce); text_fit(30, ty + 46, FAINT, 14, about, maxw); }
  // Play: a pink glass button, a glow breathing behind it; its triangle centred. Tapped, it swells, and the picture grows out of the banner's
  const float pcx = 60, pcy = hh - 42, pr = 24;
  static unsigned hp_at;
  SCROLLED(0, foot - hh);
  glow(pcx, pcy, pr + 22, with_alpha(ACC, (int)(110 + 30 * wave(6.2831853f / 180, 0)))); // (a slow breath, three seconds)
  play_disc(pcx, pcy, pr, sink(key_of(28, 2, 1), in.touching && !in.moved && hypotf(in.down_x - pcx, in.down_y - pcy) < pr + 6), hp_at);
  { // (watched part way: "Resume" and where, a bar of how far under it)
    const int w = wres_find(wres_key(&hr->p[hk])); char pl[32] = "Play";
    if (w >= 0 && wres[w].secs > 0) {
      const int s = wres[w].secs; snprintf(pl, sizeof pl, "Resume %d:%02d", s / 60, s % 60);
      if (wres[w].dur > 0) { const float bw = text_w(19, pl); rrect(pcx + 40, pcy + 14, bw, 3, 1.5f, RGBA(255, 255, 255, 50)); rrect(pcx + 40, pcy + 14, fmaxf(3, bw * fminf(1, (float)s / wres[w].dur) * ne), 3, 1.5f, ACC); }
    }
    text(pcx + 40, pcy + 7, TEXT, 19, pl); }
  if (hit((int)(pcx - pr - 4), (int)(pcy - pr - 4), (int)(pr * 2 + 80), (int)(pr * 2 + 8))) { hp_at = now_at(); vb_do.what = VB_DO_PLAY; vb_do.r = hrow; vb_do.k = hk; vb_from = 1; }
}

static void draw_videos(void) {
  if (!VROWS[0].title) vrows_for(vb_src); // (the rows not made yet: this source's)
  const Input keep = in; // (something over the page: that has the input, the page under it none)
  if (vb_all_row >= 0 || vbq_on || vbd_on) { in_none(); ring_off = 1; }
  // (a touch: across a row, or up and down the page, whichever it moves along first)
  const int lock = vb_lock;
  if (!in.touching) vb_lock = 0;
  else if (!vb_lock && (abs(in.tx - in.down_x) > 12 || abs(in.ty - in.down_y) > 12)) vb_lock = abs(in.tx - in.down_x) > abs(in.ty - in.down_y) ? 1 : 2;
  vb_take();
  upnext_take();
  if (!page_behind) { // (back on screen after being away: the worker carries on with what it paused)
    static unsigned seen;
    if (fresh(&seen)) { pthread_mutex_lock(&vbmx); pthread_cond_broadcast(&vbcv); pthread_mutex_unlock(&vbmx); shows_wake(); }
  }
  // a video's overview, over the page: once it's all in, that alone
  if (vbd_on == 2 && !(page_behind && wfly.phase == FLY_OUT)) vbd_free();
  const float vd = !vbd_eps ? 0 : vbd_on == 2 ? 1 : spring(&vbd_s, vbd_on, vbd_on ? 0.25f : 0.33f, 1, 0.002f);
  if (vbd_eps && !vbd_on && vd <= 0) vbd_free();
  if (vbd_eps && vd == 1) { in = keep; ring_off = 0; draw_vb_detail(1); draw_bar(); return; }
  const int nup = upnext_n(), last_row = nup ? VB_ROWS : VB_ROWS - 1;
  if (vb_row > last_row || !vb_row_shown(vb_row)) vb_row = 0;
  // where the view is: the chosen row in sight (the banner shrinks as rows go up); moved by a finger, where that leaves it
  int nshown_rows = 0;
  for (int r = 0; r <= last_row; r++) nshown_rows += vb_row_shown(r);
  int end_row = last_row; // (the last one there is to see: the ones after it may be the same as a row above, or have nothing)
  while (end_row > 0 && !vb_row_shown(end_row)) end_row--;
  const float vmax = fmaxf(0, fmaxf(HERO_H - 4 + nshown_rows * VB_ROW_H - (H - BAR) + 20, vb_down(end_row)));
  if (in.touching && vb_lock == 2) { scroll_drag(&vb_y, -in.drag_dy, vmax); vb_vy = 0; vb_free = 1; }
  else if (in.flicked && lock == 2) vb_vy = -in.fvy * 1.6f;
  if (vb_free) {
    if (!in.touching) {
      const int went = vb_vy != 0 || lock == 2;
      scroll_run(&vb_y, &vb_vy, vmax);
      if (went) { // (the row nearest the middle of the view becomes the chosen one, for the buttons)
        float best = 1e9f, y = HERO_H - 4 + VB_CH / 2 - vb_y;
        for (int r = 0; r <= last_row; r++) if (vb_row_shown(r)) { const float d = fabsf(y - H / 2); if (d < best) { best = d; vb_row = r; } y += VB_ROW_H; }
        if (vb_y < 60) vb_row = 0;
      }
    }
    vb_go.v = 0;
  } else { vb_go.x = vb_y; vb_y = spring(&vb_go, vb_down(vb_row), 0.2f, 0.82f, 0.1f); } // (to the chosen row on a spring: it carries on a touch past and settles back)
  // (the banner stays at the top: as the rows go up it shrinks to HERO_MIN, then they pass under it; pulled down, it grows with them)
  const float at = floorf(vb_y + 0.5f), foot = HERO_H - fminf(vb_y, HERO_H - HERO_MIN), hh = floorf(foot + 0.5f);
  vita2d_draw_rectangle(0, 0, W, H, VB_BG);
  {
    SCROLLED(0, at - vb_y); // (on whole pixels, sharp at rest, moved by the fraction left while it scrolls)
    vb_ring.on = 0;
    cards_begin(&vb_cards, vb_built, vb_cards_gen != vb_gen);
    vb_cards_gen = vb_gen;
    float y = HERO_H - 4 - at;
    for (int r = 0; r <= last_row; r++) {
      if (!vb_row_shown(r)) continue; // (the same as a row above, a genre with nothing, or one this source hasn't)
      if (y <= H && y + VB_ROW_H >= hh) vb_draw_row(r, y, hh, lock);
      y += VB_ROW_H;
    }
    cards_end(&vb_cards);
    if (vb_ring.on) focus_ring_round(vb_ring.x, vb_ring.y, vb_ring.w, vb_ring.h, 12);
  }
  vb_draw_banner(foot);
  // (the rows under the banner: a soft shadow cast on them, deeper as they scroll under)
  { const float sk = cv_01(vb_y / 60.0f);
    if (sk > 0) grad(0, hh, W, 22, RGBA(0, 0, 0, 255), (int)(150 * sk), 0, 0); }
  if (vb_all_row < 0) web_fly_draw(); // (a picture on its way home from the full view: over them all, under the bars)
  // ---- the top: the source (its tab of the site switcher), the Browser's kinds ----
  int open_sites = 0;
  {
    const float hu = wfly.phase == FLY_HOME && vb_all_row < 0 ? cv_out2(run(wfly.at, 16)) : 1; // (back from the full view: it comes in again)
    GROUP(0, -30 * (1 - hu), 1, 0, 0, hu);
    grad(0, 0, W, 70, VB_BG, 210, 0, 0);
    // (scrolled: a frosted bar comes in behind the source, a hairline under it)
    const float gk = cv_01((vb_y - 20) / 80.0f);
    if (gk > 0) {
      vita2d_draw_rectangle(0, 0, W, 60, RGBA(20, 15, 24, (int)(175 * gk)));
      grad(0, 0, W, 26, TEXT, (int)(14 * gk), 0, 0); // (light from above)
      vita2d_draw_rectangle(0, 60, W, 1, with_alpha(TEXT, (int)(28 * gk)));
    }
    // (no back button: this is the Browser while a video source is chosen; the source chip switches)
    const VSource *src = &VSRC[vb_src < 0 ? 0 : vb_src];
    const int sw = source_chip(16, 9, 46, 32 + vb_src, src->icon, src->name, 230, mix_col(SURF2, TEXT, 0.12f), TEXT); // (its logo, then its name)
    if (hit(16, 7, sw, 50)) open_sites = 1;
    kind_buttons(16 + sw + 10, 10, 2);
    if (screen != S_VIDEOS) { in = keep; ring_off = 0; return; }
  }
  draw_bar();
  if (vbd_eps) { if (vbd_on) { in = keep; ring_off = 0; } draw_vb_detail(vd); draw_bar(); in = keep; ring_off = 0; return; } // (on its way in, or back into its card)
  // what's over the page
  if (vb_all_row >= 0) { in = keep; ring_off = 0; draw_vb_all(); return; }
  if (page_behind) return;
  if (vbq_on) { in = keep; ring_off = 0; draw_vb_quick(); return; }
  // ---- the buttons ----
  if (!vb_do.what) {
    in.pressed |= stick_dirs(); // (the left stick as the D-pad)
    if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) { if (vb_free) vb_go.v = vb_vy; vb_free = 0; vb_vy = 0; } // (the D-pad: the view follows the chosen row again)
    if (in.pressed & SCE_CTRL_DOWN) { int r2 = vb_row + 1; while (r2 <= last_row && !vb_row_shown(r2)) r2++; if (r2 <= last_row) { vb_row = r2; sfx(SFX_TICK); } else sfx_bump(); }
    if (in.pressed & SCE_CTRL_UP) { int r2 = vb_row - 1; while (r2 > 0 && !vb_row_shown(r2)) r2--; if (r2 >= 0 && r2 != vb_row) { vb_row = r2; sfx(SFX_TICK); } }
    // (a row's places: its cards, up to 14, then All; Up next: its favourites)
    const int r = vb_row, places = vb_places(r), up = r == VB_ROWS;
    if (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT)) {
      if (vb_free_x[r]) { vb_xs[r].v = vb_vx[r]; vb_free_x[r] = 0; vb_vx[r] = 0; } // (the D-pad: the row follows the chosen card again)
      const int to = vb_col[r] + (in.pressed & SCE_CTRL_RIGHT ? 1 : -1);
      if (to >= 0 && to < places) { vb_col[r] = to; sfx(SFX_TICK); } else sfx_bump();
    }
    const int k = vb_col[r], card = k < vb_cards_in(r) && places;
    if ((in.pressed & SCE_CTRL_CROSS) && places) { vb_do.what = !card ? VB_DO_ALL : up ? VB_DO_PLAY : VB_DO_OPEN; vb_do.r = r; vb_do.k = k; }
    else if ((in.pressed & SCE_CTRL_TRIANGLE) && card && !up) { vb_do.what = VB_DO_QUICK; vb_do.r = r; vb_do.k = k; } // (its quick actions)
    else if (in.pressed & SCE_CTRL_START) open_sites = 1;
    else if (in.pressed & SCE_CTRL_CIRCLE) { sfx(SFX_BACK); screen = S_LIBRARY; return; } // (nothing behind it: the Library)
  }
  // the pictures wanted, in order of need
  vb_plan(hh);
  // what was asked for, now that the page is all drawn
  const int what = vb_do.what, r = vb_do.r, k = vb_do.k;
  vb_do.what = 0;
  if (what == VB_DO_OPEN) vb_detail_open(r, k);
  else if (what == VB_DO_ALL) vb_all_open(r);
  else if (what == VB_DO_QUICK) vb_quick_open(r, k);
  else if (what == VB_DO_PLAY) {
    sfx(SFX_SELECT);
    if (r != VB_ROWS) { const int from = vb_from; vb_play(r, k); vb_from = from; }
    else { upnext_play(k); vb_from = 0; vb_list_row = VB_ROWS; vb_list_card = -1; vb_list_gen = (unsigned)wgen; }
  } else if (open_sites) sites_open(vb_src >= 0 && vsource_short(vb_src) ? 1 : 3, S_VIDEOS);
  if (what != VB_DO_PLAY) vb_from = 0;
}

// All: a window a little smaller than the screen over the page, the row's videos as a grid in it,
// scrolling by touch or the D-pad; a card plays, its picture growing out of it, and going back into it; ✕ or ○ closes it
static void draw_vb_all(void) {
  const int r = vb_all_row;
  if (r < 0 || r >= VB_ROWS) { vb_all_row = -1; return; }
  VRow *row = &vrows[r];
  const int wx = 24, wy = 18, ww = W - 48, wh = H - 36, top = wy + 66, view = VBA_H;
  if (page_behind || wfly.phase == FLY_HOME) win_there(116, GO_BACK); // (it's been there all along, under the full view)
  WINDOW(116, GO_BACK, wx, wy, ww, wh);
  popup_dim(170, win_up);
  rrect(wx, wy + 4, ww, wh, 24, RGBA(0, 0, 0, 100));
  rrect(wx, wy, ww, wh, 24, with_alpha(SURF, 250));
  sheen(wx, wy, ww, wh, 24, 1, 76.0f / wh, 16);
  text(wx + 24, wy + 38, TEXT, 21, VROWS[r].title);
  { char c[24]; snprintf(c, sizeof c, "%d", row->n); text(wx + 34 + text_w(21, VROWS[r].title), wy + 38, FAINT, 15, c); }
  // ✕: a round glass button with the ○ key's badge, squeezed under a finger
  const float xc = wx + ww - 40, yc = wy + 31, xr = 22;
  {
    const int pressed = in.touching && hypotf(in.tx - xc, in.ty - yc) < xr + 10;
    const float lit = on_off(key_of(28, 90, 1), pressed);
    GROUP(0, 0, sink(key_of(28, 91, 1), pressed), xc, yc, 1);
    circle(xc, yc + 2, xr + 1, RGBA(0, 0, 0, 70));
    circle(xc, yc, xr, with_alpha(TEXT, 34));
    circle(xc, yc, xr - 1.5f, mix_col(SURF2, ACC, 0.22f + 0.23f * lit));
    gloss(xc, yc, xr, with_alpha(TEXT, 50)); // (light from above)
    icon_sc("xmark", xc, yc, 1.15f, TEXT);
  }
  text(wx + ww - 72 - text_w(13, "\u25cb Close"), wy + 36, FAINT, 13, "\u25cb Close");
  vba_lay(r);
  const Grid *g = &vba_grid;
  const int n = g->n;
  const float vmax = fmaxf(0, g->height - view);
  // (scrolled by a finger, with a glide after it; and by the D-pad or the stick: the chosen card brought into view)
  static Spring go;
  if (vb_all_sel >= n) vb_all_sel = n ? n - 1 : 0;
  const int was = vb_all_sel;
  if ((in.pressed & SCE_CTRL_RIGHT) && vb_all_sel < n - 1) vb_all_sel++;
  if ((in.pressed & SCE_CTRL_LEFT) && vb_all_sel > 0) vb_all_sel--;
  if ((in.pressed & SCE_CTRL_DOWN) && n) vb_all_sel = grid_move(g, vb_all_sel, 1);
  if ((in.pressed & SCE_CTRL_UP) && n) vb_all_sel = grid_move(g, vb_all_sel, -1);
  if (was != vb_all_sel) { sfx(SFX_TICK); vb_all_pad = 1; vb_all_v = 0; }
  if (in.touching && in.down_y > top) { scroll_drag(&vb_all_scroll, -in.drag_dy, vmax); vb_all_v = 0; vb_all_pad = 0; }
  else if (in.flicked && in.down_y > top) vb_all_v = -in.fvy * 1.6f;
  if (vb_all_pad && !in.touching && n) { // (the chosen card's row kept in the window)
    const float sy = g->r[vb_all_sel].y, ch = g->r[vb_all_sel].h;
    float want = vb_all_scroll;
    if (sy < want) want = sy; else if (sy + ch > want + view) want = sy + ch - view;
    want = floorf(fminf(fmaxf(want, 0), vmax));
    go.x = vb_all_scroll; vb_all_scroll = spring(&go, want, 0.26f, 1, 0.1f);
  } else if (!in.touching) { scroll_run(&vb_all_scroll, &vb_all_v, vmax); go.v = 0; }
  const float at = floorf(vb_all_scroll + 0.5f);
  int act = -1;
  {
    CLIP(wx, top, wx + ww, wy + wh - 6);
    SCROLLED(0, at - vb_all_scroll);
    const int first = grid_first(g, at);
    float fx = 0, fy = 0, fw = 0, fh = 0; int ring = 0;
    for (int k = first; k < n; k++) {
      const float x = wx - 60 + g->r[k].x, y = top + g->r[k].y - at, cw = g->r[k].w, ch = g->r[k].h;
      if (y > wy + wh) break;
      if (!page_behind) { vb_ask(r, k); vb_asked(); }
      if (vb_flies(r, k) && fly_card(&wfly, wfly.id, x, y, cw, ch)) continue;
      const float e = cv_out3(run(win_in.at + 3 + (k - first), 16));
      GROUP(0, 26 * (1 - e), (0.92f + 0.08f * e) * sink(key_of(11, k, 5), touch_on(x, y, cw, ch) && in.down_y > top), x + cw / 2.0f, y + ch / 2.0f, e);
      vita2d_texture *t = vb_tex(row, k);
      const float in_ = t ? pic_in(vb_card_pic(r, k)) : 0;
      if (in_ < 1) { if (k < VB_PER && row->ts[k] == 3) blank_card(x, y, cw, ch, 10, "No preview"); else skeleton(x, y, cw, ch, 10); }
      if (t) { round_exp = 2; draw_cover_round(t, x, y, cw, ch, 9.6f, RGBA(255, 255, 255, (int)(255 * in_))); round_exp = 3.5f; }
      if (k >= VB_PER || !row->poster[k]) { // (a poster has its name on it)
        char tt[160], b[4], c[4];
        vb_names(row, k, &row->p[k], 1, tt, sizeof tt, b, sizeof b, c, sizeof c);
        foot_shade(x, y, cw, ch, 48);
        text_fit((int)x + 10, (int)(y + ch - 10), TEXT, 13, tt, cw - 20);
      }
      if (k == vb_all_sel && vb_all_pad && !in.touching) { ring = 1; fx = x; fy = y; fw = cw; fh = ch; }
      if (hit((int)x, (int)y, cw, ch) && in.tap_y > top && in.tap_y < wy + wh - 6) { vb_all_sel = k; act = k; }
    }
    if (ring) focus_ring_round(fx, fy, fw, fh, 12);
  }
  win_done(24);
  web_fly_draw(); // (a picture on its way home: over it all)
  if (page_behind) return;
  if ((in.tap && act < 0 && hypotf(in.tap_x - xc, in.tap_y - yc) < xr + 10) || (in.pressed & SCE_CTRL_CIRCLE)) { sfx(SFX_CLOSE); vb_all_row = -1; return; }
  if ((in.pressed & SCE_CTRL_CROSS) && n) act = vb_all_sel;
  if (act >= 0) { sfx(SFX_SELECT); vb_from = 0; vb_play(r, act); }
}
