// The video sources: which there are, those added, and what's hidden. Clips are shown as the Browser's own grid;
// the Episodes page (screens/episodes.c) looks through the long ones for a show's episodes. Compiled inside main.c,
// after web.c.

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
  {"HentaiWorld", "HentaiWorld", "", "hentaiworld", "Hentai episodes, up to 720p", 0},
  {"Hentai Moon", "Hentai Moon", "", "hentaimoon", "Hentai episodes, new each week", 0},
  {"Hentaigasm", "Hentaigasm", "", "hentaigasm", "Hentai episodes and 3D, 720p", 0},
  {"MioHentai", "MioHentai", "", "miohentai", "Hentai episodes, 720p", 0},
  {"HentaiMama", "HentaiMama", "", "hentaimama", "Hentai episodes, 480p", 0},
  {"HentaiSea", "HentaiSea", "", "hentaisea", "Hentai episodes, 480p", 0},
  {"AnimeSex", "AnimeSex", "", "animesex", "Hentai episodes, 1080p", 0},
  {"HentaiPlay", "HentaiPlay", "", "hentaiplay", "Hentai episodes, new each week", 0},
  {"Hentai Uncensored", "Hentai Uncensored", "", "hentaiuncensored", "Hentai episodes, uncensored", 0},
  {"HentaiPRN", "HentaiPRN", "", "hentaiprn", "Hentai episodes, a slow server", 0},
  // (added 2026-12-29)
  {"HStream", "HStream", "", "hstream", "Hentai episodes, 720p, subtitles", 0},
  {"Hentaverse", "Hentaverse", "", "hentaverse", "Hentai episodes, 720p, subtitles", 0},
  {"HentaiBros", "HentaiBros", "", "hentaibros", "Hentai episodes, new each day", 0},
  {"Hentai.yoga", "Hentai.yoga", "", "hentaiyoga", "Hentai episodes, 720p", 0},
  {"Hanimu", "Hanimu", "", "hanimu", "Hentai episodes, many, a slow server", 0},
  {"Debrid", "Debrid", "", "debrid", "Torrents from sukebei.nyaa.si", 0},
  {"JAVGG", "JAVGG", "", "javgg", "Whole JAV films, 720p", 0}, // (for those alone: vsource_jav)
  // (Rule34Video's four taken off, 2026-12: its host shows a certificate that isn't its own, to everybody, so nothing
  //  gets through to it. Rule34.xyz has the same animations, each at 480p or 720p and with a few small seconds of it)
  {"Rule34.xyz", "Rule34.xyz", "hentai", "rule34xyz", "Hentai animations, 720p", 0},
  {"R34 Longer", "Rule34.xyz", "hentai longer_than_one_minute", "rule34xyz", "Over a minute long (Rule34.xyz)", 0},
  {"R34 2D", "Rule34.xyz", "2d_animation", "rule34xyz", "Drawn animations (Rule34.xyz)", 0},
  {"Genshin Impact", "Rule34.xyz", "genshin_impact_(series)", "r34anime", "Genshin animations (Rule34.xyz)", 0},
  {"Redgifs", "Redgifs", "", "redgifs", "Short hentai clips, 480p", 0},
  {"Free-Hentai", "Free-Hentai", "", "freehentai", "Hentai clips, 480p", 0},
  {"Eporner", "Eporner", "", "eporner", "Hentai videos of every length", 0},
  {"Rule34s", "Rule34s", "", "rule34s", "Hentai and game animations", 0},
  {"Rule34", "Rule34", "video -furry -3d -real", "rule34", "Hentai videos (your API key)", 0},
  {"Gelbooru", "Gelbooru", "video", "gelbooru", "Anime and hentai clips", 0},
  {"Danbooru", "Danbooru", "filetype:mp4", "danbooru", "Anime clips", 0},
  // (moving pictures: a few seconds each)
  {"PornoGifs", "PornoGifs", "", "pornogifs", "Very short hentai clips", 0},
  {"GifPornTube", "GifPornTube", "", "gifporntube", "Very short hentai clips", 0},
  {"ThatPervert", "ThatPervert", "", "thatpervert", "Hentai GIFs, as clips", 0},
  {"HardcoreGify", "HardcoreGify", "", "hardcoregify", "Uncensored hentai GIFs", 0},
  {"HentaiGifz", "HentaiGifz", "", "hentaigifz", "Hentai GIFs", 0},
  {"Whentai", "Whentai", "", "whentai", "Hentai GIFs by their artists", 0},
  {"HentaiGif", "HentaiGif", "", "hentaigif", "Hentai GIFs", 0},
  {"PornGifs", "PornGifs", "", "porngifs", "Hentai GIFs", 0},
};
#define NVSRC_BUILTIN ((int)(sizeof VSRC_BUILTIN / sizeof *VSRC_BUILTIN))
// The sources offered: the built-in ones that answer, the ones added (the site finder, web.c: saved
// in ux0:data/LWDV00001/video_sources.txt, "<site name>\t<tags>" a line), then the locked ones.
// (VSRC_MAX: the built-in ones and as many added as there's room for. web.c, with their icons' slots)
static VSource VSRC[VSRC_MAX];
static int NVSRC, vsrc_built, nvs_added;
static unsigned vsrc_ver; // (one more each time the list's put together: what's been worked out of it holds till then)
static char vs_name[VSRC_MAX][48], vs_tags[VSRC_MAX][64], vs_title[VSRC_MAX][48]; // (vs_title: your own source's name; "" an added site's)
static void vsrc_build(void) {
  // (the video browser's thread reads the list, under its lock: rebuilt under it too)
  pthread_mutex_lock(&vbmx);
  vsrc_built = 2; // (2: rebuilt, vsource_site's answers forgotten)
  vsrc_ver++;
  // (the switcher's icons are kept by place: the places may have moved)
  for (int k = 0; k < VSRC_MAX; k++) site_logo_forget(VS_SLOT(k));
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

#define VB_BG RGBA(8, 6, 10, 255) // (the Episodes page's)
static int vb_key_src = -1; // (a source that needs your API key, asked for: opened once it's typed)
// (short clips, not episodes: shown as the Browser's own grid, fast, as the photos are)
static int vsource_short(int k) {
  int site = vsource_site(k);
  if (site < 0) return 0;
  return !lv_site_episodes(&LV_SITES[site]);
}
static int vsource_jav(int k) { const int s = vsource_site(k); return s >= 0 && LV_SITES[s].kind == BK_JAVGG; } // (nothing but JAV films: never among those there are to choose from)
// (Debrid, Hentai.yoga and Hanimu have no list to look through: the shows of the catalogue are looked for on them, no more)
static int vsource_listed(int k) { const int s = vsource_site(k); return !vsource_blocked(k) && (s < 0 || !lv_site_shows_only(&LV_SITES[s])); }
static int debrid_site(void) { static int at = -1; if (at < 0) for (int k = 0; k < LV_NBUILTIN; k++) if (LV_SITES[k].kind == BK_DEBRID) at = k; return at; }
static int vb_last_clip = -1; // (the Clips kind: back to the source last looked at)
static int vb_pref_of(int want_short); // (browser_setup.c: the default chosen for that kind, -1 none)
static int vb_first_of(int want_short) {
  int n = nvsources();
  if (want_short && vb_last_clip >= 0 && vb_last_clip < n && vsource_short(vb_last_clip)) return vb_last_clip;
  { int p = vb_pref_of(want_short); if (p >= 0) return p; }
  for (int k = 0; k < n; k++) if (vsource_short(k) == want_short && vsource_listed(k)) return k;
  return -1;
}
static void vb_open_grid(int k) {
  int site = vsource_site(k);
  if (!vsource_listed(k)) { sfx_bump(); char m[96]; snprintf(m, sizeof m, "%s has no list of its own: open a show", vsource_name(k)); say(m); return; }
  if (vsource_short(k)) vb_last_clip = k;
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
static void ep_main_from(int k), ep_open_page(void); static int ep_main_src(void); // (screens/episodes.c)
static void vb_open(int k) { // (a clips source's grid; an episode source is the page's main one from now on)
  const int site = vsource_site(k);
  if (site >= 0 && LV_SITES[site].kind == BK_DEBRID && !debrid_usable()) { debrid_open(); return; }
  if (site >= 0 && LV_SITES[site].needs_key == 1 && !wkeys[site][0] && !ime_open) { // (its key first: your user ID, then the key)
    cfg.site = site; vb_key_src = k; sfx(SFX_OPEN);
    ime_start(10, "User ID (a number) for your API key", "", 0);
    return;
  }
  if (vsource_short(k)) { vb_open_grid(k); return; }
  ep_main_from(k);
  ep_open_page();
}

// ---- what's hidden (ux0:data/LWDV00001/vb_hidden.txt: a hash of each one's address, or of a show's name in the
//      catalogue, a line, the newest last); never shown on the page again ----
#define VBH_MAX 2048
static unsigned vbh[VBH_MAX];
static int nvbh, vbh_loaded; static unsigned vbh_ver = 1; // (vbh_ver: another each time it's changed)
static unsigned vbh_hash(const char *key) {
  unsigned h = 2166136261u;
  for (const char *c = key; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u;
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
static int vbh_has_hash(unsigned h) { for (int i = 0; i < nvbh; i++) if (vbh[i] == h) return 1; return 0; }
static int vbh_has_key(const char *key) {
  vbh_load();
  return nvbh ? vbh_has_hash(vbh_hash(key)) : 0;
}
static void vbh_save(void) {
  MemF f = {0};
  vbh_ver++;
  for (int i = 0; i < nvbh; i++) mf_printf(&f, "%08x\n", vbh[i]);
  file_save(DATA "/vb_hidden.txt", &f);
}
static void vbh_add_key(const char *key) {
  if (vbh_has_key(key)) return;
  if (nvbh >= VBH_MAX) { memmove(vbh, vbh + 1, (VBH_MAX - 1) * sizeof *vbh); nvbh--; } // (full: the oldest forgotten)
  vbh[nvbh++] = vbh_hash(key);
  vbh_save();
}
static void vbh_drop_key(const char *key) { // (to be shown again)
  vbh_load();
  const unsigned h = vbh_hash(key);
  int n = 0;
  for (int i = 0; i < nvbh; i++) if (vbh[i] != h) vbh[n++] = vbh[i];
  if (n != nvbh) { nvbh = n; vbh_save(); }
}
