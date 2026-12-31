// The Episodes page, and the Comics page, which is the same one with another catalogue. What's on them comes from a
// database, not from the sites: hentaidb.xyz's (screens/shows.c), or AniList's adult comics (screens/comics.c). A banner
// that scrolls away with the page, sections to choose from, rows of posters. A show opens its own page, its episodes at
// the right; the sources are only looked through for those: the main one, then the backups that are on, in their order.
// (A comic's page is comics.c's.) Compiled inside main.c, after vbrowse.c.

static int site_named(const char *name); // (favs.c)
// (the Comics page's own, comics.c: a row's or a section's code is one of SEC_…)
static int cm_row(int c);                        // (the c-th row of the section that's open; -1: that's all)
static const char *cm_name(int code), *cm_icon(int code);
static int cm_list(int code, int *o, int most);  // (its comics: places in the catalogue)
static int cm_state(int code);                   // (0: it's here, 1: to be asked for, or on its way, 2: it couldn't be had)
static int cm_more(int code);                    // (there's more of it than what's here)
static void cm_want(int code, int grid);         // (it's in sight, or soon will be; grid: as a section, a page after another)
static void cm_all(int code);                    // (a site's row: all of it, in that site's own list)
static void cm_open(int k, int play, int off);   // (a comic's page. play: read as soon as it's found; off: made available offline)
static void cm_resume(int w);                    // (one being read: on from there)
static int cm_reads(void), cm_reading(const char *slug); // (those being read: how many; its place there, -1)
static const char *cm_read_slug(int w), *cm_read_title(int w), *cm_read_poster(int w);
static unsigned cm_read_ver(void); // (one more each time they change)
static float cm_read_far(int w); static void cm_read_words(int w, char *o, size_t cap); static void cm_read_drop(int w);
static void cm_empty(float at);
static void book_fly_draw(void); static Flight bfly; // (manga_ui.c: a comic's cover, between its card and its page)
static int cm_tag_uses(int *u);                  // (how many of those here each category has)
static int cm_own_fav(const char *slug); static void cm_own_fav_flip(const char *slug); // (a site's own book: whether it's among the Browser's favourites)

// ---------- what each of the two has of its own; cp: whose turn it is ----------
#define ES_MAX 64   // (sources)
#define EHID_MAX 1200
#define EFAV_MAX 400
#define ER_SHOW 14
#define ER_MAX 48   // (rows)
#define EP_SECS 40  // (sections)
#define FEATS 6
enum { EZ_HERO, EZ_TABS, EZ_ROWS };
typedef struct { char slug[160], title[160], poster[200]; } EFav;
typedef struct {
  int code, n, l[ER_SHOW], more, wait; // (code: the section it's of; SEC_HOME: what's being watched. l: shows, or places in watch; more: there's a last tile, the whole section; wait: it's on its way still)
  int col, free_x; float x, vx;  // (the chosen one; how far along)
  Spring xs, room, lift[ER_SHOW];
  float pull, grip; // (a finger draws it along: how fast, and at which of its cards)
  Spring off; float from; unsigned off_at; // (its heading, on its way from where it was: as the cards go; since when)
} ERow;
typedef struct {
  const int comics; const char *const f_src, *const f_hid, *const f_fav, *const kind; // (its files on the card, all in DATA; what the key of one that's hidden begins with)
  struct { char name[48]; signed char on, dead, quiet; } es_tab[ES_MAX]; // (one keeps its place here for as long as the app runs: what was found on it is known by that)
  int nes_tab, es_ord[ES_MAX], nes; // (nes: those there are now)
  int es_seen, es_sites, es_again, es_read, es_auto; unsigned es_ver; // (es_auto: the best first, by what each has and how fast it is; 0: in your own order)
  struct { char *pack; LvCatShow *l; int n; int *show; char *out; LvCatTags tags; char *hid; int sec[SECTS], own; unsigned *in, vbh, *key; int tagged; } cat_; // (show: its place in shows[] and 2 more; 0 not looked for, 1 not to be. out: 1 hidden itself, 2 of a hidden category. hid: which categories are. sec: where LV_SECTION's are among them, or -1; in: a bit for each of those a show's in. vbh, tagged: what out was last made of)
  int *cat_pop, *cat_new; // (their order: the most popular first, the newest first)
  int ep_stale;           // (what's on the page is to be put together again)
  char (*ehid)[48]; int nehid, ehid_read; // (the categories hidden here)
  EFav *efavs; int nefavs, efavs_read;
  struct { const char *name; int code; } ep_secs[EP_SECS];
  int nep_secs, ep_sec;    // (ep_sec: the code of the one chosen)
  char ep_words[96];       // (what was searched for)
  char ep_tag_name[48]; int ep_tag; // (SEC_TAG's, and where it is in this catalogue)
  ERow ep_rows[ER_MAX];
  int nep_rows, *ep_grid, nep_grid, ep_grid_sel;
  unsigned char *ep_used; int nep_used; // (ep_build's: those that have a row already; how many ep_grid has room for)
  unsigned ep_built;
  int ep_feat[FEATS], nep_feat, ep_hero, ep_was_hero, ep_hero_dir; unsigned ep_hero_at; // (those the banner shows, one after another; the one before)
  float ep_hero_from, ep_pull, ep_pull0; int ep_pulled; // (how far a finger had it on its way already; how far one has it now, from where; one's on it)
  int ep_zone, ep_btn, ep_row, ep_open, ep_catb; // (ep_catb: on the button before the sections; where the buttons are; ep_open: the chosen card is opened: not while a finger moves the page)
  unsigned ep_in_at; int ep_in_dir; // (the page is coming in from the one beside it: since when, and from which side)
  float ep_y, ep_vy, ep_tx, ep_tvx; Spring ep_go, ep_txs; int ep_free, ep_tfree, ep_fresh_list; // (how far down; the sections, how far along)
  Spring ep_tl, ep_tr; int ep_tseen; // (the line under the one chosen)
  Cards ep_cards;
  unsigned ep_drawn, ep_idle; int ep_ver;
} CatPage;
static CatPage cat_pages[2] = {
  {.f_src = "/episode_sources.txt", .f_hid = "/episode_hidden.txt", .f_fav = "/episode_favs.tsv", .kind = "show:", .es_auto = 1, .es_seen = -1, .es_sites = -1, .ep_stale = 1, .ep_tag = -1, .ep_built = 1, .ep_was_hero = -1, .ep_open = 1, .ep_fresh_list = 1},
  {.comics = 1, .f_src = "/comic_sources.txt", .f_hid = "/comic_hidden.txt", .f_fav = "/comic_favs.tsv", .kind = "comic:", .es_seen = -1, .es_sites = -1, .ep_stale = 1, .ep_tag = -1, .ep_built = 1, .ep_was_hero = -1, .ep_open = 1, .ep_fresh_list = 1},
}, *cp = cat_pages;
// (how far Comics got as it was opened; cm_plain: it's opened the plain way: comics.c, cm_net)
enum { CN_OPEN, CN_KEPT, CN_ROWS, CN_WIDE, CN_NAME, CNS };
static void cm_step(int got); static int cm_least(void);
#define cm_plain (cp->comics && plain_way)
#define cm_untitled (cp->comics && cm_least() > 0) // (and with plain names: that's the last it gets back)
#define es_tab cp->es_tab
#define nes_tab cp->nes_tab
#define es_ord cp->es_ord
#define nes cp->nes
#define cat_ cp->cat_
#define cat_pop cp->cat_pop
#define cat_new cp->cat_new
#define ep_stale cp->ep_stale
#define ehid cp->ehid
#define nehid cp->nehid
#define ehid_read cp->ehid_read
#define efavs cp->efavs
#define nefavs cp->nefavs
#define efavs_read cp->efavs_read
#define ep_secs cp->ep_secs
#define nep_secs cp->nep_secs
#define ep_sec cp->ep_sec
#define ep_words cp->ep_words
#define ep_tag_name cp->ep_tag_name
#define ep_tag cp->ep_tag
#define ep_rows cp->ep_rows
#define nep_rows cp->nep_rows
#define ep_grid cp->ep_grid
#define nep_grid cp->nep_grid
#define ep_grid_sel cp->ep_grid_sel
#define ep_built cp->ep_built
#define ep_feat cp->ep_feat
#define nep_feat cp->nep_feat
#define ep_hero cp->ep_hero
#define ep_was_hero cp->ep_was_hero
#define ep_hero_dir cp->ep_hero_dir
#define ep_hero_at cp->ep_hero_at
#define ep_hero_from cp->ep_hero_from
#define ep_pull cp->ep_pull
#define ep_zone cp->ep_zone
#define ep_btn cp->ep_btn
#define ep_row cp->ep_row
#define ep_open cp->ep_open
#define ep_catb cp->ep_catb
#define ep_y cp->ep_y
#define ep_vy cp->ep_vy
#define ep_tx cp->ep_tx
#define ep_tvx cp->ep_tvx
#define ep_go cp->ep_go
#define ep_txs cp->ep_txs
#define ep_free cp->ep_free
#define ep_tfree cp->ep_tfree
#define ep_fresh_list cp->ep_fresh_list
#define ep_cards cp->ep_cards
#define PK(n) ((n) + 40 * cp->comics) // (the first of a key's numbers: each page's things have keys of their own)

// ---------- the sources: their order, and which are on (ux0:data/LWDV00001/episode_sources.txt: "<name>\t<0 or 1>"
//            a line, the main one first) ----------
// (where a JAV film is looked for, in that order: asked for those alone, and not among the sources there are to choose from.
//  Eporner, a site of clips, has most of them whole, and is ten times as fast as JAVGG, that has the newest)
static const char *const ES_JAV[] = {"Eporner", "JAVGG"};
static int es_jav(int id) { for (int k = 0; id >= 0 && k < COUNT(ES_JAV); k++) if (!strcmp(es_tab[id].name, ES_JAV[k])) return 1; return 0; }
static int es_vsrc(int id) { // (looked for by its name once, until the list or the sites are others: it's asked for many times in a frame)
  static struct { unsigned ver; int at; } was[2][ES_MAX];
  if (id < 0 || id >= ES_MAX) return -1;
  const int n = nvsources();
  const unsigned ver = vsrc_ver * 4096 + (unsigned)LV_NSITES + 1;
  typeof(was[0][0]) *p = &was[cp->comics][id];
  if (p->ver == ver) return p->at;
  int at = -1;
  for (int k = 0; k < n && at < 0; k++) if ((!vsource_short(k) || es_jav(id)) && !strcmp(vsource_name(k), es_tab[id].name)) at = k;
  p->at = at; p->ver = ver;
  return at;
}
static int es_site(int id) { return vsource_site(es_vsrc(id)); }
// (it takes a key of yours, and there's none, or Debrid's service turns it down: it's never asked, whatever its switch says)
static int es_locked(int id) { const int s = es_site(id); return s >= 0 && LV_SITES[s].needs_key == 1 && (LV_SITES[s].kind == BK_DEBRID ? !debrid_usable() : !wkeys[s][0]); }
static int es_use(int id) { return es_tab[id].on && !es_locked(id); }
static int es_debrid(int id) { return !cp->comics && id >= 0 && es_site(id) == debrid_site(); }
// (the first is the main one: always on, and none that's locked)
static void es_lead(void) {
  int k = 0;
  while (k < nes && es_locked(es_ord[k])) k++;
  if (k && k < nes) { const int id = es_ord[k]; memmove(es_ord + 1, es_ord, (size_t)k * sizeof *es_ord); es_ord[0] = id; }
  if (nes) es_tab[es_ord[0]].on = 1;
}
static int es_id(const char *name) { for (int k = 0; k < nes_tab; k++) if (!strcmp(es_tab[k].name, name)) return k; return -1; }
static int es_add(const char *name, int on) {
  if (nes_tab >= ES_MAX || !name[0]) return -1;
  snprintf(es_tab[nes_tab].name, sizeof es_tab[0].name, "%s", name);
  es_tab[nes_tab].on = (signed char)(on != 0);
  return nes_tab++;
}
static const char *ep_file(const char *name) { static char p[96]; snprintf(p, sizeof p, DATA "%s", name); return p; }
static int es_msrc(int id) { for (int k = 0; id >= 0 && k < MS_N; k++) if (!strcmp(LV_MSRC[k].name, es_tab[id].name)) return k; return -1; }
static int es_place(int id) { return cp->comics ? es_msrc(id) : es_vsrc(id); } // (where it is among the sites of its kind now; -1: it isn't any more)
static const char *es_nth(int k) { return cp->comics ? LV_MSRC[k].name : vsource_name(k); }
static void es_save(void) {
  MemF f = {0};
  mf_printf(&f, "*auto\t%d\n", cp->es_auto);
  for (int k = 0; k < nes; k++) mf_printf(&f, "%s\t%d\n", es_tab[es_ord[k]].name, es_tab[es_ord[k]].on);
  file_save(ep_file(cp->f_src), &f);
  if (nes) { char *b = cp->comics ? cfg.bcomic : cfg.bep; snprintf(b, sizeof cfg.bep, "%s", es_tab[es_ord[0]].name); cfg_save(); }
}
static void es_put(int id) { // (once, at the end, if there's such a source)
  if (id < 0 || nes >= ES_MAX || (!cp->comics && es_jav(id)) || es_place(id) < 0) return;
  for (int k = 0; k < nes; k++) if (es_ord[k] == id) return;
  es_ord[nes++] = id;
}
// (as it was saved; those new since then after them, off. The first time: SHOWS_FIRST's order. The comics': the sites with
//  whole series in chapters, then a few with galleries)
typedef struct { const char *name; int on, has; } First; // (has: how much of the catalogue it has, of 100, in December 2026: the episodes of 211 of its shows; of 120 of its comics, those that are there from beginning to end, and the part that's there of the others; 0: not known)
static const First SHOWS_FIRST[] = { // (what adds the most to those before it for its time first)
  {"Hentai Moon", 1, 43}, {"HentaiSea", 1, 38}, {"Hentai.yoga", 1, 48}, {"MioHentai", 1, 49}, {"Hentaigasm", 1, 22}, {"HentaiWorld", 1, 15}, {"Hentai Uncensored", 1, 13}, {"HentaiOcean", 1, 12}, {"HentaiPlay", 1, 39}, {"HentaiMama", 1, 45},
  {"HentaiBros", 1, 28}, {"HStream", 1, 29}, {"Hentaverse", 1, 16},
  {"AnimeSex", 1, 0}, {"HentaiCity", 0, 19}, {"HentaiPRN", 0, 17}, {"HentaiCloud", 0, 8}, {"Hanimu", 0, 0}, {"Debrid", 0, 75}}, // (AnimeSex answered with a page that checks the browser half the time. Hentai.yoga's, HentaiBros', HStream's and Hentaverse's: of 71 shows. Hanimu lists 71, the most of any without a key; but of ten episodes tried on 2026-12-29 none came further than its first seconds)
  COMICS_FIRST[] = {{"MangaDistrict", 1, 57}, {"Manga18fx", 1, 60}, {"Manhwa18", 1, 60}, {"MangaDex", 1, 36}, {"Hentai18", 1, 46}, {"Hentai20", 1, 49}, {"TOONTOP", 1, 43}, {"RawDEX", 1, 31}, {"Omega Scans", 1, 19}, {"ManhwaDen", 1, 10}, {"HentaiZap", 1, 15}, {"E-Hentai", 1, 8}, {"Multporn", 1, 1},
  {"HentaiFox", 0, 18}, {"HentaiRox", 0, 15}, {"HentaiEnvy", 0, 15}, {"AsmHentai", 0, 16}, {"3Hentai", 0, 11}, {"EAHentai", 0, 7}, {"HenTalk", 0, 4}, {"2Hentai", 0, 0}, {"HentaiManga", 0, 1}, {"HentaiWebtoon", 0, 1}, {"HentaiEra", 0, 1}, {"nhentai.xxx", 0, 1}, {"ComicPorn", 0, 1}, {"FreeAdultComix", 0, 1}, {"HentaiHand", 0, 0}}; // (HentaiHand and 2Hentai didn't let themselves be measured)
static int es_at_first(const char *name) { for (int k = 0; !cp->comics && k < COUNT(SHOWS_FIRST); k++) if (!strcmp(SHOWS_FIRST[k].name, name)) return SHOWS_FIRST[k].on; return 0; } // (one that's new since the list was saved)
static int es_has(const char *name) { // (this page's)
  const First *const F = cp->comics ? COMICS_FIRST : SHOWS_FIRST;
  for (int k = 0; k < (cp->comics ? COUNT(COMICS_FIRST) : COUNT(SHOWS_FIRST)); k++) if (!strcmp(F[k].name, name))
    return !cp->comics && !strcmp(name, "Debrid") && !lv_debrid_tells(lv_debrid_svc(wkeys[debrid_site()])) ? F[k].has / 2 : F[k].has; // (most services don't say what they have ready: often it'd have to be waited for)
  return 0;
}
// What a show can come from, in the order they're asked: all of these; a JAV film from its own (ES_JAV) and Debrid's torrents
static int srcs_n(int jav) { return jav ? COUNT(ES_JAV) + (es_id("Debrid") >= 0) : nes; }
static int srcs_at(int jav, int k) {
  if (!jav) return es_ord[k];
  if (k >= COUNT(ES_JAV)) return es_id("Debrid");
  const int id = es_id(ES_JAV[k]);
  return id >= 0 ? id : (k = es_add(ES_JAV[k], 1)) >= 0 ? k : es_id("Debrid");
}
static int srcs_on(int jav, int id) { return es_tab[id].on || (jav && (es_debrid(id) || es_jav(id))); } // (asked by itself. A film has few places: Debrid's asked for it wherever it stands among the episodes' sources, once it has a key)
static void es_look(void) {
  const int n = cp->comics ? MS_N : nvsources();
  if (!cp->comics && cp->es_read && cp->es_ver == vsrc_ver && cp->es_sites == LV_NSITES) return;
  int sum = 0;
  for (int k = 0; k < n && (!cp->comics || !cp->es_read); k++) sum = sum * 31 + (int)addr_key(es_nth(k));
  cp->es_ver = vsrc_ver;
  if (cp->comics && cp->es_read) return; // (always the same ones)
  if (cp->es_read && cp->es_seen == sum && cp->es_sites == LV_NSITES) return;
  cp->es_seen = sum; cp->es_sites = LV_NSITES;
  if (!cp->es_read) {
    const First *const FIRST = cp->comics ? COMICS_FIRST : SHOWS_FIRST;
    cp->es_read = 1;
    Lines f = kept_lines(ep_file(cp->f_src));
    char ln[80];
    while (line_next(&f, ln, sizeof ln)) {
      char *t = strchr(ln, '\t');
      if (!t) continue;
      *t = 0;
      if (!strcmp(ln, "*auto")) { cp->es_auto = atoi(t + 1) != 0; continue; }
      if (es_id(ln) < 0) { es_add(ln, atoi(t + 1)); cp->es_again = 1; }
    }
    lines_end(&f);
    if (!cp->es_again) {
      const char *mine = cp->comics ? cfg.bcomic : cfg.bep; // (the one chosen when the Browser was set up: the main one, or, a comic site without series, one of those that are on)
      int series = 1;
      if (cp->comics) { series = 0; for (int k = 0; k < MS_N; k++) if (!strcmp(LV_MSRC[k].name, mine)) series = k == MS_MANGADEX || (LV_MSRC[k].family == MF_SERIES && !LV_MSRC[k].single); }
      if (mine[0] && series) es_add(mine, 1);
      for (int k = 0; k < (cp->comics ? COUNT(COMICS_FIRST) : COUNT(SHOWS_FIRST)); k++) if (es_id(FIRST[k].name) < 0) es_add(FIRST[k].name, FIRST[k].on);
      if (mine[0] && es_id(mine) < 0) es_add(mine, 1);
    }
  }
  int was[ES_MAX], nwas = nes;
  memcpy(was, es_ord, sizeof was);
  nes = 0;
  for (int k = 0; k < nwas; k++) es_put(was[k]);
  for (int k = 0; k < nes_tab; k++) es_put(k);
  for (int k = 0; k < n; k++) if (cp->comics || (!vsource_short(k) && !vsource_blocked(k))) { int id = es_id(es_nth(k)); if (id < 0) id = es_add(es_nth(k), es_at_first(es_nth(k))); es_put(id); }
  es_lead();
}
static void es_move(int at, int by) { // (one up or down; the first is the main one, and always on)
  const int to = at + by;
  if (at < 0 || to < 0 || at >= nes || to >= nes) return;
  const int t = es_ord[at]; es_ord[at] = es_ord[to]; es_ord[to] = t;
  es_lead();
  es_save();
}
static void es_main_is(const char *name) {
  es_look();
  for (int k = 0; k < nes; k++) if (!strcmp(es_tab[es_ord[k]].name, name)) {
    const int id = es_ord[k];
    if (es_locked(id)) return;
    memmove(es_ord + 1, es_ord, (size_t)k * sizeof *es_ord); es_ord[0] = id; es_tab[id].on = 1;
    es_save();
    return;
  }
}
static int ep_main_src(void) { cp = &cat_pages[0]; es_look(); return nes ? es_vsrc(es_ord[0]) : -1; }
static void ep_main_from(int k) { cp = &cat_pages[0]; es_main_is(vsource_name(k)); }
static int cm_main_src(void) { cp = &cat_pages[1]; es_look(); return nes ? es_msrc(es_ord[0]) : 0; }
static void cm_main_from(int k) { cp = &cat_pages[1]; es_main_is(LV_MSRC[k].name); }
static const char *es_name(int id) { return id >= 0 ? es_tab[id].name : ""; }

static void es_told(int id, int ms); // (ep_sources.c: how fast each is, and their window)
static void es_open(void);
static void draw_ep_sources(void);
// ---------- a show's episodes looked for on the sources: three threads, a source each. Only pages are read: no video,
//            and no episode's shown that the site's own words for it rule out ----------
enum { FS_NOT, FS_ASKED, FS_GOT, FS_FAILED };
typedef struct { int st, alt; unsigned since; LvPost *p; int *ep; int n; char err[72]; } FoundAt; // (alt: its other name was known when it was looked for)
typedef struct { unsigned key, used; FoundAt at[ES_MAX]; } Found;
static Found founds[8]; // (the last shows looked at; the drawing thread's)
typedef struct { unsigned key; int id, site, gen; char title[200], alt[320]; int size; long long post; char *page, *file; int ep; } FindJob; // (size: not the show, but how large that post's video is; 2: a picture out of it, for that episode)
typedef struct FindDone { struct FindDone *next; unsigned key; int id, n, ok, dead, ms; LvPost *p; int *ep; char err[72]; int size, w, h, dub, brief; long long post; int of; } FindDone; // (dub: its sound isn't the original. size: LvPost's sized, 0: it was given up)
static pthread_mutex_t efmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t efcv = PTHREAD_COND_INITIALIZER;
#define EF_N 3
static FindJob ef_jobs[ES_MAX], ef_now[EF_N]; // (those waiting; the one each thread is at, key 0: none)
static int nef_jobs, ef_on;
static volatile int ef_gen, ef_cancel[EF_N];
static FindDone *volatile ef_done;
static volatile int ef_again[EF_N];
static int ef_still(int g) { return ef_gen == g; }
// (each page is asked for twice at most: another source may have it)
// What a site has of a show: its names searched for, then the first few words of each when that finds nothing. *n of them, in order, each one's page read where the site says too little of it in its lists. -1: it can't
// say; -2: no answer at all
static int ef_ready(LvHttp *h, const char *key, LvPost *p, int n, volatile int *cancel) { // (torrents: those the account's service has ready before the others, or they alone. How many there are now)
  char (*hash)[41] = calloc((size_t)n, sizeof *hash);
  signed char *has = calloc((size_t)n, 1);
  LvPost *q = malloc((size_t)n * sizeof *q);
  if (hash && has && q) {
    for (int k = 0; k < n; k++) { const char *f = p[k].page ? strchr(p[k].page, '#') : NULL; snprintf(hash[k], sizeof *hash, "%.40s", f ? f + 1 : ""); }
    if (n > 90) memset(has, 0, (size_t)n);
    if (!lv_debrid_ready(h, key, (const char (*)[41])hash, n, has, cancel)) {
      int at = 0;
      for (int k = 0; k < n; k++) if (has[k]) q[at++] = p[k];
      for (int k = 0, to = at; k < n; k++) if (!has[k]) q[to++] = p[k];
      memcpy(p, q, (size_t)n * sizeof *p);
      for (int k = 0; k < n; k++) p[k].ready = k < at ? 1 : -1;
      if (cfg.donly && lv_debrid_tells(lv_debrid_svc(key))) { for (int k = at; k < n; k++) lv_post_let(&p[k]); n = at; }
    }
  }
  free(hash); free(has); free(q);
  return n;
}
static int ef_ask(int me, LvHttp *h, LvMany *m, const FindJob *j, LvPost **out, int **epn, const char **err) {
  pthread_mutex_lock(&wmx); // (the list of sites can change on the drawing thread)
  const LvSite s = LV_SITES[j->site];
  char ukey[128];
  snprintf(ukey, sizeof ukey, "%s", wkeys[j->site]);
  pthread_mutex_unlock(&wmx);
  int heard = 0;
  *out = NULL; *epn = NULL;
  if (lv_jav_is(j->alt)) { // (a JAV film: by its code, once)
    char code[LV_JAV_CODE], u[900];
    uint8_t *b = NULL; size_t bn = 0; int n = 0;
    lv_jav_code_of(j->alt, code);
    if (!lv_jav_ask_url(&s, code, u, sizeof u)) return 0;
    const int st = list_ask_n(1, h, u, NULL, &b, &bn, 4u << 20, &ef_cancel[me], ef_still, j->gen, &ef_again[me], err);
    LvPost *p = st == 200 && b ? lv_jav_ask_read(&s, (const char *)b, bn, code, &n) : NULL;
    LOG("episodes: %s on %s -> %d, %d posts\n", code, s.name, st, n);
    free(b);
    if (st != 200) return st <= 0 && lv_net_online() ? -2 : -1;
    int *ep = p ? calloc((size_t)n + 1, sizeof *ep) : NULL;
    if (!ep) { lv_posts_free(p, n); return 0; }
    if (s.kind == BK_DEBRID && !(n = ef_ready(h, ukey, p, n, &ef_cancel[me]))) { free(p); free(ep); return 0; }
    for (int k = 1; k < n; k++) lv_post_let(&p[k]); // (the first: the most watched, or the torrent that's the best to be had)
    ep[0] = 1; *out = p; *epn = ep;
    return 1;
  }
  {
    char w[128], u[2048];
    for (int nth = 0; nth < LV_SHOW_ASKS && lv_show_search(j->title, j->alt, nth, w, sizeof w); nth++) {
      uint8_t *b = NULL; size_t bn = 0;
      LvPost *p = NULL; int n = 0;
      if (!ef_still(j->gen)) return -1;
      if (s.kind == BK_HMAMA) lv_hmama_show_url(u, sizeof u, w); else lv_booru_url_ex(&s, w, LV_R_ALL, LV_SORT_LATEST, 0, ukey, 1, u, sizeof u);
      int st = list_ask_n(1, h, u, NULL, &b, &bn, 4u << 20, &ef_cancel[me], ef_still, j->gen, &ef_again[me], err);
      if (st == 200 && b && s.kind == BK_HMAMA) {
        const int there = !lv_hmama_show_page((const char *)b, j->title, j->alt[0] ? j->alt : NULL, u, sizeof u);
        free(b); b = NULL; bn = 0;
        if (there) { st = list_ask_n(1, h, u, NULL, &b, &bn, 4u << 20, &ef_cancel[me], ef_still, j->gen, &ef_again[me], err); if (st == 200 && b) p = lv_hmama_episodes((const char *)b, &n); }
      } else if (st == 200 && b) p = lv_booru_parse(&s, (const char *)b, bn, LV_R_ALL, &n);
      LOG("episodes: \"%s\" on %s -> %d, %d posts\n", w, s.name, st, n);
      const int cut = st == 200 && b && s.kind == BK_HYOGA && lv_hyoga_cut((const char *)b);
      free(b);
      if (st == 404) { heard = 1; continue; } // (nothing by that name)
      if (st == 403 && heard) return -1; // (it has had enough of being asked, or wants a browser: no more of it)
      if (st != 200) { if (st < 0 || !heard) return st <= 0 && lv_net_online() ? -2 : -1; continue; }
      heard = 1;
      int *ep = p ? calloc((size_t)n + 1, sizeof *ep) : NULL;
      if (!ep) { lv_posts_free(p, n); continue; }
      if (s.kind == BK_DEBRID && n) n = ef_ready(h, ukey, p, n, &ef_cancel[me]);
      n = lv_show_episodes(j->title, j->alt[0] ? j->alt : NULL, p, n, ep);
      if (n && cut && !lv_hyoga_show_url(p[0].page, u, sizeof u)) { // (its search shows no more than that: all of them, from the show's own page)
        b = NULL; bn = 0;
        int all = 0;
        LvPost *q = list_ask_n(1, h, u, NULL, &b, &bn, 4u << 20, &ef_cancel[me], ef_still, j->gen, &ef_again[me], err) == 200 && b ? lv_booru_parse(&s, (const char *)b, bn, LV_R_ALL, &all) : NULL;
        LOG("episodes: %s -> %d posts\n", u, all);
        free(b);
        int *eq = q ? calloc((size_t)all + 1, sizeof *eq) : NULL;
        if (eq) all = lv_show_episodes(j->title, j->alt[0] ? j->alt : NULL, q, all, eq);
        if (eq && all >= n) { lv_posts_free(p, n); free(ep); p = q; ep = eq; n = all; } else { lv_posts_free(q, all); free(eq); }
      }
      if (n && lv_site_checks_items(&s)) { n = check_items(m, &s, p, n, &ef_gen, j->gen); if (n) n = lv_show_episodes(j->title, j->alt[0] ? j->alt : NULL, p, n, ep); }
      if (n) { *out = p; *epn = ep; return n; }
      lv_posts_free(p, 0); free(ep);
    }
  }
  return heard ? 0 : -1;
}
// How large an episode's video is, by the header of its file: two or three pieces of it, 16 KB each, nothing more of it
typedef struct { LvHttp *h; const char *url; volatile int *cancel; int st; } FarFile;
static long far_part(void *u, int64_t at, void *b, size_t n) {
  FarFile *f = u;
  char range[72];
  const char *const head[] = {range, NULL}, *err = NULL;
  const LvReq rq = {.headers = head};
  uint8_t *p = NULL; size_t got = 0;
  snprintf(range, sizeof range, "Range: bytes=%lld-%lld", (long long)at, (long long)at + (long long)n - 1);
  f->st = lv_http_req(f->h, f->url, &rq, &p, &got, n, f->cancel, &err);
  const long is = f->st == 206 && p ? (long)(got < n ? got : n) : -1;
  if (is > 0) memcpy(b, p, (size_t)is);
  free(p);
  return is;
}
static void ef_size(int me, LvHttp *h, const FindJob *j, FindDone *d) {
  pthread_mutex_lock(&wmx);
  int kind = LV_SITES[j->site].kind;
  pthread_mutex_unlock(&wmx);
  char url[2048], other[2048];
  const char *err = NULL;
  LvMedia m = {0};
  snprintf(url, sizeof url, "%s", j->file ? j->file : "");
  const int paged = paged_kind(kind), no = paged ? page_video(h, j->page ? j->page : "", url, sizeof url, &ef_cancel[me], &err, &kind) : 0;
  FarFile f = {h, url, &ef_cancel[me], 0};
  d->size = no == -2 ? 3 : 4;
  if (!no && !strncmp(url, "http", 4)) {
    lv_http_set_referer(h, j->page);
    lv_media_facts_far(far_part, &f, &m);
    if ((f.st == 403 || f.st == 404 || f.st == 410) && lv_video_fallback(url, other, sizeof other) == 0) { snprintf(url, sizeof url, "%s", other); lv_media_facts_far(far_part, &f, &m); }
    lv_http_set_referer(h, NULL);
    d->size = f.st == 404 || f.st == 410 ? 3 : m.w > 0 || f.st == 206 ? 2 : 4;
    d->w = m.w; d->h = m.h; d->dub = lv_lang_dub(m.lang); d->brief = m.secs > 0 && m.secs < LV_BRIEF;
    if (paged && d->size == 2) found_keep(j->page, url);
  }
  if (d->size != 2 && ef_gen != j->gen) d->size = 0;
  LOG("episodes: a video of source %d: %dx%d (%d)\n", j->id, d->w, d->h, f.st);
}
static void shot_came(unsigned key, int ep, int ok);
#define SHOT_W 320
#define SHOT_H 180
static void shot_url(const char *slug, int ep, char *out, size_t cap) { snprintf(out, cap, LV_OWN "episode/%s/%d", slug, ep); }
// A picture out of an episode's video, at a third of it, where no source has one of that very episode (media/shot.h): a few hundred KB of it
static long shot_mem(void *u, int64_t at, void *b, size_t n) {
  const LvGot *g = u;
  if (at >= (int64_t)g->n) return -1;
  if (n > g->n - (size_t)at) n = g->n - (size_t)at;
  memcpy(b, g->b + at, n);
  return (long)n;
}
static int shot_hls(int me, LvHttp *h, char *url, size_t cap, LvPixels *px) { // (it comes in pieces: the one that's played then)
  char pics[2048], sound[2048]; const char *err = NULL, *why = NULL; int rate = 0, r = -1;
  LvGot g = {0};
  if (lv_http_get(h, url, &g.b, &g.n, 1u << 20, &ef_cancel[me], NULL, &err) != 200 || !g.b) { free(g.b); return -1; }
  if (lv_hls_pick((char *)g.b, url, 480, pics, sound, sizeof pics, &rate) == 1) {
    snprintf(url, cap, "%s", pics);
    free(g.b); g = (LvGot){0};
    if (lv_http_get(h, url, &g.b, &g.n, 1u << 20, &ef_cancel[me], NULL, &err) != 200 || !g.b) { free(g.b); return -1; }
  }
  LvHls *l = lv_hls_new((char *)g.b, url, NULL, NULL, rate, &why);
  free(g.b); g = (LvGot){0};
  for (int t = 0; l && t < 2 && r < 0 && !ef_cancel[me]; t++) {
    const int k = lv_hls_when(l, lv_hls_ms(l) * (t ? 11 : 7) / 20);
    char piece[2048]; uint8_t *key = NULL; size_t nk = 0;
    if (!lv_hls_url(l, 0, k, piece, sizeof piece)) break;
    const char *lock = lv_hls_locked(l, 0, k);
    if (lock && (lv_http_get(h, lock, &key, &nk, 4096, &ef_cancel[me], NULL, &err) != 200 || nk != 16)) { free(key); break; }
    if (lv_http_get(h, piece, &g.b, &g.n, 6u << 20, &ef_cancel[me], NULL, &err) == 200 && g.b && lv_hls_open(l, 0, k, key, g.b, &g.n) == 0) {
      LvShotOf of = {.part = shot_mem, .u = &g, .stop = &ef_cancel[me], .most = 8 << 20, .whole = 1};
      r = lv_shot(&of, SHOT_W, SHOT_H, px);
      if (!r && !t && !lv_shot_shows(px)) { free(px->rgba); px->rgba = NULL; r = -1; }
    }
    free(key); free(g.b); g = (LvGot){0};
  }
  if (l) lv_hls_free(l);
  return r;
}
static void ef_shot(int me, LvHttp *h, const FindJob *j, FindDone *d) {
  pthread_mutex_lock(&wmx);
  int kind = LV_SITES[j->site].kind;
  pthread_mutex_unlock(&wmx);
  char url[2048], other[2048];
  const char *err = NULL;
  LvPixels px = {0};
  int r = -1; int64_t took = 0;
  const uint64_t t0 = sceKernelGetProcessTimeWide();
  snprintf(url, sizeof url, "%s", j->file ? j->file : "");
  if (paged_kind(kind) && page_video(h, j->page ? j->page : "", url, sizeof url, &ef_cancel[me], &err, &kind)) url[0] = 0;
  if (!strncmp(url, "http", 4)) {
    if (paged_kind(kind)) found_keep(j->page, url); // (its address, for when it's played in a moment)
    lv_http_set_referer(h, j->page);
    if (lv_hls_is(url)) r = shot_hls(me, h, url, sizeof url, &px);
    else {
      FarFile f = {h, url, &ef_cancel[me], 0};
      LvShotOf of = {.part = far_part, .u = &f, .stop = &ef_cancel[me], .most = 5 << 20};
      r = lv_shot(&of, SHOT_W, SHOT_H, &px);
      if (r < 0 && !of.took && (f.st == 403 || f.st == 404 || f.st == 410) && lv_video_fallback(url, other, sizeof other) == 0) { snprintf(url, sizeof url, "%s", other); r = lv_shot(&of, SHOT_W, SHOT_H, &px); }
      took = of.took;
    }
    lv_http_set_referer(h, NULL);
  }
  size_t n = 0;
  uint8_t *b = r ? NULL : lv_encode_jpeg(&px, 90, &n);
  free(px.rgba);
  if (b) { char own[300]; shot_url(j->title, j->ep, own, sizeof own); own_put(own, b, n); }
  d->ok = b != NULL;
  LOG("episodes: a picture out of episode %d of source %d: %s, %d KB, %d ms\n", j->ep, j->id, b ? "had" : "none", (int)(took >> 10), (int)((sceKernelGetProcessTimeWide() - t0) / 1000));
}
static void *ef_main(void *arg) {
  const int me = (int)(intptr_t)arg;
  pin_to_core(2);
  LvHttp *h = lv_http_new();
  LvMany *m = lv_many_new(3);
  while (h && m && worker_run) {
    pthread_mutex_lock(&efmx);
    while (worker_run && !nef_jobs) pthread_cond_wait(&efcv, &efmx);
    if (!worker_run) { pthread_mutex_unlock(&efmx); break; }
    const FindJob j = ef_jobs[0];
    memmove(ef_jobs, ef_jobs + 1, (size_t)--nef_jobs * sizeof *ef_jobs);
    ef_cancel[me] = 0; ef_now[me] = j;
    pthread_mutex_unlock(&efmx);
    FindDone *d = calloc(1, sizeof *d);
    if (!d) { if (j.size) { free(j.page); free(j.file); } pthread_mutex_lock(&efmx); ef_now[me].key = 0; pthread_mutex_unlock(&efmx); continue; }
    const char *err = NULL;
    const uint64_t t0 = sceKernelGetProcessTimeWide();
    d->key = j.key; d->id = j.id; d->post = j.size ? j.post : -1; d->of = j.ep;
    if (j.size == 2) { d->size = 2; ef_shot(me, h, &j, d); free(j.page); free(j.file); }
    else if (j.size) { ef_size(me, h, &j, d); free(j.page); free(j.file); }
    else {
      const int n = ef_ask(me, h, m, &j, &d->p, &d->ep, &err);
      d->ms = (int)((sceKernelGetProcessTimeWide() - t0) / 1000);
      d->dead = n == -2 && ef_gen == j.gen;
      d->n = n > 0 ? n : 0; d->ok = n >= 0;
      if (n < 0) snprintf(d->err, sizeof d->err, "%s", ef_gen != j.gen ? "" : err ? err : "No answer");
    }
    pthread_mutex_lock(&efmx);
    ef_now[me].key = 0;
    d->next = ef_done; ef_done = d;
    pthread_mutex_unlock(&efmx);
  }
  if (h) lv_http_free(h);
  if (m) lv_many_free(m);
  return NULL;
}
static Found *ef_of(unsigned key) { // (one let go of for it, if need be: the one looked at longest ago)
  Found *old = &founds[0];
  for (int k = 0; k < COUNT(founds); k++) { if (founds[k].key == key) { founds[k].used = drawn_no; return &founds[k]; } if (!founds[k].key || (old->key && founds[k].used < old->used)) old = &founds[k]; }
  for (int k = 0; k < ES_MAX; k++) { lv_posts_free(old->at[k].p, old->at[k].n); free(old->at[k].ep); }
  memset(old, 0, sizeof *old);
  old->key = key; old->used = drawn_no;
  return old;
}
// (whether it's among the sources that are asked; to: 1 or 0 makes it so, -1 leaves it. The main one, switched off, leaves its place to the next)
static int ep_debrid_use(int to) {
  CatPage *const keep = cp;
  cp = &cat_pages[0];
  es_look();
  const int id = es_id("Debrid");
  int on = id >= 0 && es_tab[id].on;
  if (id >= 0 && to >= 0 && on != to) {
    if (!to && nes && es_ord[0] == id) {
      int k = 1;
      while (k < nes && es_locked(es_ord[k])) k++;
      if (k < nes) { const int next = es_ord[k]; memmove(es_ord + 1, es_ord, (size_t)k * sizeof *es_ord); es_ord[0] = next; es_tab[next].on = 1; } else to = 1; // (there's no other)
    }
    es_tab[id].on = (signed char)to; on = to;
    es_save();
  }
  cp = keep;
  return on;
}
static void ep_debrid_on(void) { ep_debrid_use(1); } // (its key's just been given)
static int ef_ver; // (one more with each answer)
static void ep_debrid_anew(void) { // (another key, or none, or it's not taken any more: what was found with the one before is let go of)
  CatPage *const keep = cp;
  cp = &cat_pages[0];
  es_look();
  es_lead();
  const int id = es_id("Debrid");
  for (int k = 0; id >= 0 && k < COUNT(founds); k++) {
    FoundAt *a = &founds[k].at[id];
    if (a->st == FS_ASKED) continue;
    lv_posts_free(a->p, a->n); free(a->ep);
    memset(a, 0, sizeof *a);
  }
  ef_ver++;
  cp = keep;
}
// A source that doesn't answer at all, while others do: to the end of the list, still on (it may only be down for now)
static void es_down(void) {
  int moved = 0;
  for (int k = 0, left = nes; k < left; ) {
    const int id = es_ord[k];
    if (!es_tab[id].dead) { k++; continue; }
    es_tab[id].dead = 0;
    if (k == nes - 1) break;
    memmove(es_ord + k, es_ord + k + 1, (size_t)(nes - 1 - k) * sizeof *es_ord); es_ord[nes - 1] = id;
    left--; moved++;
    LOG("episodes: %s doesn't answer: to the end\n", es_tab[id].name);
  }
  if (!moved) return;
  int k = 0; // (one that's switched off isn't made the main one by that)
  while (k < nes && !es_use(es_ord[k])) k++;
  if (k && k < nes) { const int id = es_ord[k]; memmove(es_ord + 1, es_ord, (size_t)k * sizeof *es_ord); es_ord[0] = id; }
  es_lead();
  es_save();
}
static void ef_take(void) {
  int heard = 0;
  if (!ef_done || !lock_now(&efmx)) return;
  FindDone *l = ef_done;
  ef_done = NULL;
  pthread_mutex_unlock(&efmx);
  while (l) {
    FindDone *d = l;
    l = d->next;
    Found *f = NULL;
    for (int k = 0; k < COUNT(founds); k++) if (founds[k].key == d->key) f = &founds[k];
    FoundAt *a = f ? &f->at[d->id] : NULL;
    if (d->of) { shot_came(d->key, d->of, d->ok); free(d); continue; } // (a picture out of one)
    if (d->post >= 0) { // (how large one is)
      for (int k = 0; a && a->st == FS_GOT && k < a->n; k++) if (a->p[k].id == d->post && (a->p[k].sized == 1 || a->p[k].sized == 4)) { a->p[k].sized = (signed char)d->size; a->p[k].dub = (signed char)d->dub; a->p[k].brief = (signed char)d->brief; if (d->w > 0) { a->p[k].own_w = d->w; a->p[k].own_h = d->h; } }
      free(d);
      ef_ver++;
      continue;
    }
    if (d->id < nes_tab) { if (d->dead) es_tab[d->id].dead = 1; else if (d->ok) { es_tab[d->id].dead = es_tab[d->id].quiet = 0; heard = 1; es_told(d->id, d->ms); } }
    if (a && a->st == FS_ASKED) {
      a->st = d->ok ? FS_GOT : d->err[0] ? FS_FAILED : FS_NOT; // (nothing said: it was given up, not looked for in vain)
      a->p = d->p; a->ep = d->ep; a->n = d->n;
      snprintf(a->err, sizeof a->err, "%s", d->err);
      d->p = NULL; d->ep = NULL;
    }
    lv_posts_free(d->p, d->p ? d->n : 0); free(d->ep); free(d);
    ef_ver++;
  }
  if (heard) es_down();
}
static void ef_quiet(int over);
static void ef_want(Found *f, int id, const char *title, const char *alt) {
  FoundAt *a = &f->at[id];
  const int site = es_site(id);
  if (a->st == FS_GOT && !a->n && !a->alt && alt[0]) a->st = FS_NOT; // (not found by the one name, and now there's another)
  if (a->st == FS_ASKED || a->st == FS_GOT) return;
  if (site < 0) { a->st = FS_FAILED; snprintf(a->err, sizeof a->err, "Not there any more"); return; }
  if (es_locked(id)) { a->st = FS_FAILED; snprintf(a->err, sizeof a->err, "Needs your API key"); return; }
  static Threads th = {.what = ef_main, .kb = 256, .many = EF_N};
  if (ef_on && threads_none(&th)) { ef_on = 0; a->st = FS_FAILED; snprintf(a->err, sizeof a->err, NO_MEMORY); return; }
  if (!ef_on) { ef_on = 1; threads_begin(&th); }
  if (!lock_now(&efmx)) return; // (next frame)
  if (nef_jobs < ES_MAX) {
    FindJob *j = &ef_jobs[nef_jobs++];
    *j = (FindJob){.key = f->key, .id = id, .site = site, .gen = ef_gen};
    snprintf(j->title, sizeof j->title, "%s", title);
    snprintf(j->alt, sizeof j->alt, "%s", alt);
    a->st = FS_ASKED; a->alt = alt[0] != 0; a->since = now_at();
    pthread_cond_signal(&efcv);
  }
  pthread_mutex_unlock(&efmx);
}
// How large the i-th of a source's is, asked for: ahead of what's looked for elsewhere. 1: it's on its way
static int ef_want_size(Found *f, int id, int i) {
  LvPost *p = &f->at[id].p[i];
  const int site = es_site(id);
  if (p->sized) return p->sized == 1;
  if (site < 0 || es_debrid(id) || !ef_on) { p->sized = 2; ef_ver++; return 0; } // (a torrent's name says it; its file's address isn't asked for: that puts it into the account)
  if (!lock_now(&efmx)) return 1; // (next frame)
  if (nef_jobs < ES_MAX) {
    memmove(ef_jobs + 1, ef_jobs, (size_t)nef_jobs++ * sizeof *ef_jobs);
    ef_jobs[0] = (FindJob){.key = f->key, .id = id, .site = site, .gen = ef_gen, .size = 1, .post = p->id, .page = strdup(p->page ? p->page : ""), .file = strdup(p->file ? p->file : "")};
    p->sized = 1;
    pthread_cond_signal(&efcv);
  }
  pthread_mutex_unlock(&efmx);
  return 1;
}
// A picture out of the i-th of a source's, for that episode, after all else. 1: it's asked for
static int ef_want_shot(Found *f, int id, int i, const char *slug, int ep) {
  const LvPost *p = &f->at[id].p[i];
  const int site = es_site(id);
  int ok = 0;
  if (site < 0 || es_debrid(id) || !ef_on || !lock_now(&efmx)) return 0;
  if (!nef_jobs) {
    FindJob *j = &ef_jobs[nef_jobs++];
    *j = (FindJob){.key = f->key, .id = id, .site = site, .gen = ef_gen, .size = 2, .post = p->id, .ep = ep, .page = strdup(p->page ? p->page : ""), .file = strdup(p->file ? p->file : "")};
    snprintf(j->title, sizeof j->title, "%s", slug);
    pthread_cond_signal(&efcv);
    ok = 1;
  }
  pthread_mutex_unlock(&efmx);
  return ok;
}
// (all that are known of the show from there are 1080p: so are the others, most likely)
static int ef_big(const FoundAt *a) {
  int big = 0;
  for (int k = 0; a->st == FS_GOT && k < a->n; k++) { const int l = lv_post_lines(&a->p[k]); if (l >= 1080) big = 1; else if (l) return 0; }
  return big;
}
// One that has said nothing while others answered: for eight seconds, it's given up, and goes to the end; for two, as
// the search is over without it, the third time in a row
static void ef_quiet(int over) {
  int down = 0;
  for (int f = 0; f < COUNT(founds); f++) {
    if (!founds[f].key || founds[f].used < drawn_no - 2) continue;
    int others = 0;
    for (int k = 0; k < nes; k++) others += founds[f].at[es_ord[k]].st == FS_GOT;
    for (int k = 0; k < nes && others; k++) {
      const int id = es_ord[k]; FoundAt *a = &founds[f].at[id];
      const unsigned long_ = now_at() - a->since;
      if (a->st != FS_ASKED || long_ < (over ? 120 : 480)) continue;
      if (over && ++es_tab[id].quiet < 3) continue;
      int me = -1;
      pthread_mutex_lock(&efmx);
      for (int t = 0; t < EF_N; t++) if (ef_now[t].key == founds[f].key && ef_now[t].id == id) me = t;
      if (me >= 0) ef_cancel[me] = 1;
      pthread_mutex_unlock(&efmx);
      if (me < 0) continue; // (it wasn't its turn yet)
      if (!over) { a->st = FS_FAILED; snprintf(a->err, sizeof a->err, "No answer"); ef_ver++; }
      es_tab[id].quiet = 0; es_tab[id].dead = 1; down = 1;
    }
  }
  if (down) es_down();
}
// (nothing more looked for: a video's about to play, or the show's been left. ef_drop: it's another that's looked for now)
static unsigned ef_ahead; // (the show looked for before its page is open, 0: none)
static void ef_drop(void) {
  ef_ahead = 0;
  pthread_mutex_lock(&efmx);
  ef_gen++;
  for (int k = 0; k < nef_jobs; k++) for (int f = 0; f < COUNT(founds); f++) if (founds[f].key == ef_jobs[k].key && founds[f].at[ef_jobs[k].id].st == FS_ASKED) founds[f].at[ef_jobs[k].id].st = FS_NOT;
  for (int k = 0; k < nef_jobs; k++) if (ef_jobs[k].size) {
    if (ef_jobs[k].size == 1) for (int f = 0; f < COUNT(founds); f++) if (founds[f].key == ef_jobs[k].key) { FoundAt *a = &founds[f].at[ef_jobs[k].id]; for (int i = 0; a->st == FS_GOT && i < a->n; i++) if (a->p[i].id == ef_jobs[k].post && a->p[i].sized == 1) a->p[i].sized = 0; }
    free(ef_jobs[k].page); free(ef_jobs[k].file);
  }
  nef_jobs = 0;
  for (int k = 0; k < EF_N; k++) ef_cancel[k] = 1;
  pthread_mutex_unlock(&efmx);
}
static void ef_stop(void) { ef_quiet(1); ef_drop(); }

// ---------- its pictures: each made as big as it's drawn (app/netpics.c fetches them). A show's poster, and wide ones:
//            its banner or an episode's still, or with neither, made of the poster: sharp at the right, running out into
//            a dark blur of itself ----------
enum { EP_POSTER, EP_CARD, EP_HERO, EP_CONT, EP_STILL, EP_TALL, EP_LOGO, EP_MARK };
#define EPO_W 100 // (a poster's card)
#define EPO_H 150
#define EPW_W 352 // (the chosen one, opened)
#define EPW_H 198
#define EPT_W 156 // (the chosen one of a section: upright still, only larger)
#define EPT_H 234
#define EHP_H 400 // (the banner's picture)
#define EPG_W 448 // (a name's logo, on the banner)
#define EPG_H 118
#define EPM_W 288 // (and on a show's own page)
#define EPM_H 100
#define EPG_RIM 8 // (the clear edge round either: mark.c, letter.c)
static const struct { short w, h, pw, fade, from; } EP_SIZE[] = { // (pw: how wide the poster is in one made of it; fade: how far its edge runs out; from: the width it's fetched at)
  {EPO_W, EPO_H, 0, 0, 160}, {EPW_W, EPW_H, 232, 110, 320}, {W, EHP_H, 440, 220, 480}, {312, 158, 200, 90, 320}, {246, 138, 164, 76, 320}, {EPT_W, EPT_H, 0, 0, 320}, {EPG_W, EPG_H, 0, 0, 0}, {EPM_W, EPM_H, 0, 0, 0},
};
#define EPICS 224
// (tint: a banner's strongest colour, 0xRRGGBB. top, wide: a logo's: how far down it begins, how wide it came out)
typedef struct { char *url; unsigned key; volatile signed char st; signed char size, made, held; PicRef ref; vita2d_texture *t; unsigned at, used, failed, since; unsigned tint; short top, wide; uint64_t look; } EPic; // (since: first asked for. made: 1 of a poster at its right, 2 cut out of the poster, as wide as it is. held: a poster that came as a wide picture, not shown before `at`: an upright one from elsewhere may take its place.) (t: the banner's, a texture of its own, and when it came; st: 0 to be asked for, 1 asked, 4 on its way, 2 here, 3 not to be had)
static EPic epics[EPICS];
static Tray ep_tray;
static pthread_mutex_t epmx = PTHREAD_MUTEX_INITIALIZER;
static short ep_asked[72], ep_want[72]; // (this frame's, the first the most wanted; what the picture threads were told)
static int nep_asked, nep_want;
static short ep_names[16]; static int nep_names; // (and its names' logos and letters: after all that's in sight, ep_names_ask)
static volatile int ep_named; static int ep_naming; // (1 + the chosen one's logo; whose name is being asked for: 0 one that's drawn, 1 the chosen one's, 2 one's beside it, ep_names_near)
static struct { int at, flat; unsigned key, tint; short top, wide; uint64_t look; LvPixels px; } ep_got[8]; // (look: of an episode's still, media/shot.h)
static volatile int nep_got;
#define EP_NAMES 2 // (so many logos on their way at once, no more, and one besides if it's the chosen one's: each is looked up on a page or two first, slowly at times, and the posters would wait behind it. What's lettered here waits for nobody)
#define EP_TITLE "title:" // (a name that's lettered: ep_letter)
static int is_logo(const EPic *e) { return e->size == EP_LOGO || e->size == EP_MARK; }
static int is_lettered(const EPic *e) { return !strncmp(e->url, EP_TITLE, sizeof EP_TITLE - 1); }
static int ep_next(PicAsk *a) {
  int got = 0, names = 0;
  pthread_mutex_lock(&epmx);
  for (int k = 0; k < EPICS; k++) names += epics[k].st == 4 && epics[k].url && is_logo(&epics[k]) && !is_lettered(&epics[k]);
  for (int k = 0; k < nep_want && nep_got < 6 && !got; k++) {
    EPic *e = &epics[ep_want[k]];
    if (e->st != 1 || !e->url || (is_logo(e) && !is_lettered(e) && names >= EP_NAMES + (ep_want[k] == ep_named - 1)) || !(a->url = strdup(e->url))) continue;
    const int s = e->size;
    e->st = 4;
    a->a = ep_want[k]; a->c = (int)e->key; a->kind = e->made;
    a->w = e->made == 1 ? EP_SIZE[s].pw : EP_SIZE[s].w; a->h = e->made == 2 ? a->w * 4 / 3 : e->made ? a->w * 3 / 2 : EP_SIZE[s].h;
    a->mark = s == EP_LOGO || s == EP_MARK;
    if (e->made) { a->fw = EP_SIZE[s].w; a->fh = EP_SIZE[s].h; } else if (s == EP_POSTER || s == EP_TALL) a->fw = -1; // (the catalogue has a wide picture of some shows where the poster should be: that's the wide one then, whole)
    if (!e->made && (s == EP_STILL || s == EP_CONT)) { a->uw = EP_SIZE[s].pw; a->uh = EP_SIZE[s].pw * 3 / 2; } // (some sites have a poster where an episode's still should be: made into a wide one, not cut to its middle)
    got = 1;
  }
  pthread_mutex_unlock(&epmx);
  return got;
}
// The wide picture out of a poster (px, replaced by it; media/wide.c): 0 and px as it was when there's no memory for it
static int ep_made(LvPixels *px, int size) { return lv_wide_made(px, EP_SIZE[size].w, EP_SIZE[size].h, EP_SIZE[size].pw, EP_SIZE[size].fade); }
// The same, cut out of it: a comic's cover is drawn large enough for that, and it's a picture as wide as a banner's
static int ep_cut(LvPixels *px, int size) {
  const int band = px->w * EP_SIZE[size].h / EP_SIZE[size].w;
  if (band < 2 || band >= px->h) return band >= px->h;
  const int from = lv_cut_from(px->rgba, px->w, px->h, band);
  memmove(px->rgba, px->rgba + (size_t)from * px->w * 4, (size_t)band * px->w * 4);
  px->h = band;
  return 1;
}
static void ep_shade(LvPixels *px, int size, int own) { // (darker where words are drawn on it, once and for all. own: a wide picture as it came, not one made of a poster)
  if (size == EP_CARD || size == EP_CONT || size == EP_HERO || size == EP_TALL) lv_wide_shade(px, size == EP_CARD ? LV_SHADE_CARD : size == EP_CONT ? LV_SHADE_WATCHED : size == EP_HERO ? LV_SHADE_BANNER : LV_SHADE_TALL, own);
}
// A name that's lettered here, not fetched (media/letter.c), asked for by an address like any picture: "title:STYLE:COLOUR|The name"
static int ep_letter(PicAsk *a, LvPixels *px) {
  int style; unsigned tint; char f[64];
  const char *name = strncmp(a->url, EP_TITLE, sizeof EP_TITLE - 1) ? NULL : strchr(a->url, '|');
  if (!name) return 0;
  if (sscanf(a->url + sizeof EP_TITLE - 1, "%d:%x", &style, &tint) != 2 || !lv_letter_font(style)) return 1;
  snprintf(f, sizeof f, "app0:letters/%s.ttf", lv_letter_font(style));
  FILE *in_ = fopen(f, "rb");
  enum { MOST = 80 * 1024 };
  uint8_t *b = in_ ? malloc(MOST) : NULL;
  const size_t n = b ? fread(b, 1, MOST, in_) : 0;
  if (in_) fclose(in_);
  if (n) lv_letter(b, n, style, name + 1, tint, a->w, a->h, px);
  free(b);
  return 1;
}
static void ep_here(PicAsk *a, LvPixels *px) {
  const int size = epics[a->a].size;
  unsigned tint = 0; int top = 0, wide = 0;
  if (px->rgba && a->mark) { int x, w, h; lv_mark_box(px, &x, &top, &w, &h); wide = x + w; }
  if (px->rgba && ((a->kind && !a->flat) || a->up) && !(a->kind == 2 && !a->up ? ep_cut : ep_made)(px, epics[a->a].size)) { free(px->rgba); px->rgba = NULL; }
  if (px->rgba && (size == EP_HERO || size == EP_CARD)) tint = lv_tint_of(px->rgba, px->w, px->h, 0xFFD2E2);
  const uint64_t look = px->rgba && size == EP_STILL ? lv_look_of(px) : 0;
  if (px->rgba) ep_shade(px, size, (!a->kind || a->flat) && !a->up);
  pthread_mutex_lock(&epmx);
  EPic *e = &epics[a->a];
  if (e->key == (unsigned)a->c && e->st == 4) {
    if (nep_got < COUNT(ep_got)) { ep_got[nep_got].at = a->a; ep_got[nep_got].flat = a->flat || !px->rgba; ep_got[nep_got].key = e->key; ep_got[nep_got].tint = tint; ep_got[nep_got].top = (short)top; ep_got[nep_got].wide = (short)wide; ep_got[nep_got].look = look; ep_got[nep_got].px = *px; nep_got++; px->rgba = NULL; }
    else e->st = 0; // (no room to hand it over: asked for again)
  }
  pthread_mutex_unlock(&epmx);
  free(px->rgba);
}
static int ep_wanted(const PicAsk *a) {
  pthread_mutex_lock(&epmx);
  const EPic *e = &epics[a->a];
  const int yes = e->key == (unsigned)a->c && e->st == 4 && (!is_logo(e) || (int)(drawn_no - e->used) < 40) && (screen == S_VIDEOS || screen == S_LIBRARY || screen == S_WEBVIEW || screen == S_COMICS || screen == S_BOOK || screen == S_READER) && (int)(drawn_no - e->used) < 240; // (just drawn anew, it may be a frame ahead)
  pthread_mutex_unlock(&epmx);
  return yes;
}
static int ep_warm(int me, char *url, size_t cap) { // (while the catalogue's being read: the connections its first pictures come over)
  static int done[2];
  if (screen != S_VIDEOS || cfg.noshows || me > 1 || done[me]) return 0;
  done[me] = 1;
  snprintf(url, cap, "%s", me ? LV_HSTREAM "/robots.txt" : LV_HDB "/robots.txt");
  return 1;
}
static char *ep_far[8]; static int nep_far; // (posters far down the page, for the card alone: ep_far_ask. Under epmx)
static int ep_far_next(PicAsk *a) {
  pthread_mutex_lock(&epmx);
  const int got = nep_far > 0;
  if (got) { a->url = ep_far[0]; memmove(ep_far, ep_far + 1, (size_t)--nep_far * sizeof *ep_far); }
  pthread_mutex_unlock(&epmx);
  return got;
}
static const NetPics ep_pics = {.next = ep_next, .far = ep_far_next, .here = ep_here, .wanted = ep_wanted, .warm = ep_warm, .make = ep_letter};
// (a banner's memory, kept for the next one, whatever size that comes in: taking a megabyte and a half anew each time was a frame missed)
enum { EP_BANNERS = 8, EP_LOGOS = 26 }; // (three a page, Episodes' and Comics', and a show's own as it's opened and closed. And how many logos are kept)
static vita2d_texture *ep_big[EP_BANNERS]; // (those pieces, each as large as the widest banner)
static struct { vita2d_texture *t; unsigned at; } ep_spare[EP_BANNERS]; // (and the ones nothing's in)
static int is_banner(const vita2d_texture *t) { for (int k = 0; t && k < EP_BANNERS; k++) if (ep_big[k] == t) return 1; return 0; }
static void banner_let(vita2d_texture *t) {
  if (!t) return;
  if (is_banner(t)) for (int k = 0; k < COUNT(ep_spare); k++) if (!ep_spare[k].t) { ep_spare[k].t = t; ep_spare[k].at = drawn_no; return; }
  release_tex(t);
}
static vita2d_texture *banner_new(void) { // (one more of them; NULL: they're all there, or there's no room)
  for (int k = 0; k < EP_BANNERS; k++) if (!ep_big[k]) return ep_big[k] = tex_raw(W, EHP_H);
  return NULL;
}
static vita2d_texture *banner_tex(int w, int h) {
  vita2d_texture *t = NULL;
  if (((w + 7) & ~7) * h > W * EHP_H) return tex_raw(w, h);
  for (int k = 0; k < COUNT(ep_spare) && !t; k++) if (ep_spare[k].t && drawn_no - ep_spare[k].at >= 4) { t = ep_spare[k].t; ep_spare[k].t = NULL; } // (the GPU may still be reading a later one)
  if (!t) t = banner_new();
  if (!t) { // (else that of the one out of sight the longest: the page left a moment ago has some)
    EPic *e = NULL;
    for (int k = 0; k < EPICS; k++) { EPic *q = &epics[k]; if (q->t && q->st == 2 && drawn_no - q->used > 30 && (!e || (int)(q->used - e->used) < 0) && is_banner(q->t)) e = q; }
    if (e) { t = e->t; e->t = NULL; e->st = 0; }
  }
  if (!t) return tex_raw(w, h);
  tex_over(t, vita2d_texture_get_datap(t), (unsigned)w, (unsigned)h);
  return t;
}
// (the next one's memory isn't there, but it's on its way: a banner that came waits those one or two frames, no longer than a quarter of a second)
static int banner_soon(void) {
  static unsigned from, last;
  int all = 1;
  for (int k = 0; k < COUNT(ep_spare); k++) if (ep_spare[k].t && drawn_no - ep_spare[k].at >= 4) return 0;
  for (int k = 0; k < EP_BANNERS; k++) all &= ep_big[k] != NULL;
  if (all || !big_comes(BIG_BANNER)) return 0;
  if (drawn_no - last > 1) from = drawn_no;
  last = drawn_no;
  return drawn_no - from < 15;
}
static int banners_ready(void) { // (under the loading screen, or from the Browser, nothing going on there: one at a time. 1: they're there)
  _Static_assert(EHP_H == 400, "BIG_OF's");
  int all = 1;
  for (int k = 0; k < EP_BANNERS; k++) all &= ep_big[k] != NULL;
  if (all) return 1;
  if (big_comes(BIG_BANNER)) return 0; // (a helper's at it)
  vita2d_texture *t = banner_new();
  if (t) banner_let(t);
  return !t;
}
// A logo's: with as many here as are kept, the one out of sight the longest goes
static vita2d_texture *logo_tex(int w, int h) {
  EPic *e = NULL;
  int n = 0;
  for (int k = 0; k < EPICS; k++) { EPic *q = &epics[k]; if (q->t && is_logo(q)) { n++; if (drawn_no - q->used > 30 && (!e || (int)(q->used - e->used) < 0)) e = q; } }
  if (n >= EP_LOGOS && e) { release_tex(e->t); e->t = NULL; e->st = 0; }
  vita2d_texture *t = tex_raw(w, h);
  if (t) vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  return t;
}
// (Episodes' and Comics' first sheet of posters, then their banners' memory, as long as there's plenty. 1: all there)
static int cat_room(void) {
  if (mem_short(48u << 20)) return 0;
  if (!tray_sheets(&ep_tray)) { tray_ready(&ep_tray, 1); return 0; }
  return banners_ready();
}
// One of them, asked for if it isn't here (ask), its place in the line as early as it's called for. NULL: none like it, and no room for one
// (where each is, by its key: every picture on the page is looked up in every frame)
static short epic_at[512];
static void epic_index(void) {
  memset(epic_at, 0, sizeof epic_at);
  for (int k = 0; k < EPICS; k++) if (epics[k].url) { unsigned h = epics[k].key * 2654435769u >> 23; while (epic_at[h]) h = (h + 1) & 511; epic_at[h] = (short)(k + 1); }
}
static EPic *epic_here(unsigned addr, int size, int made) { // (addr: its address' key)
  const unsigned key = addr * 31 + (unsigned)(size * 3 + made) * 2;
  for (unsigned h = key * 2654435769u >> 23; epic_at[h]; h = (h + 1) & 511) if (epics[epic_at[h] - 1].key == key) return &epics[epic_at[h] - 1];
  return NULL;
}
static EPic *epic_by(unsigned addr, const char *url, int size, int made, int ask) { // (url: only looked at when there's none like it yet)
  const unsigned key = addr * 31 + (unsigned)(size * 3 + made) * 2;
  EPic *e = epic_here(addr, size, made);
  if (!e) {
    if (!ask || !url || !lock_now(&epmx)) return NULL;
    for (int k = 0; k < EPICS; k++) {
      EPic *q = &epics[k];
      if (!q->url) { e = q; break; }
      if (q->st != 4 && drawn_no - q->used > 4 && (!e || q->used < e->used)) e = q;
    }
    char *u = e ? strdup(url) : NULL;
    if (u) { tray_let(&ep_tray, e->ref); banner_let(e->t); free(e->url); *e = (EPic){.url = u, .key = key, .size = (signed char)size, .made = (signed char)made}; epic_index(); }
    pthread_mutex_unlock(&epmx);
    if (!u) return NULL;
  }
  e->used = drawn_no;
  if (e->st == 2 && !e->t && !tray_find(&ep_tray, e->ref)) e->st = 0; // (its room was given to another)
  if (e->st == 3 && frame_no - e->failed > 1800) e->st = 0; // (half a minute later: tried again)
  if (ask && e->st < 2) { // (2: before all the others)
    const short at = (short)(e - epics);
    int in_ = 0;
    if (is_logo(e)) { // (never before a picture)
      if (ep_naming == 1 && !is_lettered(e)) ep_named = at + 1;
      for (int k = 0; k < nep_names; k++) in_ |= ep_names[k] == at;
      if (!in_ && nep_names < COUNT(ep_names)) ep_names[nep_names++] = at;
      return e;
    }
    for (int k = 0; k < nep_asked; k++) in_ |= ep_asked[k] == at;
    if (!in_ && nep_asked < COUNT(ep_asked)) { if (ask > 1) { memmove(ep_asked + 1, ep_asked, (size_t)nep_asked * sizeof *ep_asked); ep_asked[0] = at; } else ep_asked[nep_asked] = at; nep_asked++; }
  }
  return e;
}
static EPic *epic(const char *url, int size, int made, int ask) { return url && url[0] ? epic_by((unsigned)addr_key(url), url, size, made, ask) : NULL; }
static vita2d_texture *epic_tex(EPic *e) { return !e || e->st != 2 || (e->held && (int)(now_at() - e->at) < 0) ? NULL : e->t ? e->t : tray_tex(&ep_tray, e->ref); }
static Pic *epic_pic(EPic *e) { return e ? tray_find(&ep_tray, e->ref) : NULL; }
// It's long in coming (n of the screen's pictures since it was first asked for), or it didn't come at all the last time: what else there
// is to show is looked for and shown meanwhile, and stays if it never does. (One was waited for as long as it was "on its way", and one
// that couldn't be had was on its way again half a minute later: a card that loaded for ever)
static int epic_late(const EPic *e, int n) { return e && e->st != 2 && e->since && (e->failed || now_at() - e->since > (unsigned)n); }
static float epic_in(EPic *e) { return e->t || e->held ? cv_soft(run(e->at, 24)) : pic_in(epic_pic(e)); }
static struct { Stage s; int at; unsigned key, tint; } ep_in; // (a banner on its way into its texture, a slice a frame: a megabyte and a half at once was a screen missed)
static unsigned hero_drawn[2]; // (Episodes' banner, Comics': the frame it was last drawn in)
static void epics_rest(int all) { // (banners not drawn for a while: a megabyte and a half each. Not what a banner showed as its page was left: there at once on the way back. all: the pictures' memory given back)
  if (all || every(8)) for (int k = 0; k < EPICS; k++) if (epics[k].t && (all || (drawn_no - epics[k].used > 240 && !is_logo(&epics[k]) && epics[k].used != hero_drawn[0] && epics[k].used != hero_drawn[1]))) { banner_let(epics[k].t); epics[k].t = NULL; epics[k].st = 0; }
  if (all && ep_in.s.t) { if (epics[ep_in.at].key == ep_in.key) epics[ep_in.at].st = 0; stage_drop(&ep_in.s); }
  if (all) { tray_release(&ep_tray); for (int k = 0; k < COUNT(ep_spare); k++) { release_tex(ep_spare[k].t); ep_spare[k].t = NULL; } memset(ep_big, 0, sizeof ep_big); }
}
static int poster_odd(const char *url); // (not upright, or not to be had: 1, another one's looked for)
static void epics_take(void) { // (those that came: a big one or three small a frame)
  if (ep_in.s.t) {
    vita2d_texture *t = stage_step(&ep_in.s, sceKernelGetProcessTimeWide(), 1500);
    EPic *e = &epics[ep_in.at];
    if (t && e->key == ep_in.key && e->st == 4) { banner_let(e->t); e->t = t; e->tint = ep_in.tint; e->at = now_at(); e->st = 2; } else banner_let(t);
  }
  if (!nep_got || !lock_now(&epmx)) return;
  int n = 0, banner = ep_in.s.t != NULL; size_t px = 0;
  while (n < nep_got && n < 3) {
    const size_t is = (size_t)ep_got[n].px.w * ep_got[n].px.h;
    if ((n && px + is > 100000) || (epics[ep_got[n].at].size == EP_HERO && (banner++ || banner_soon()))) break; // (one banner at a time)
    px += is; n++;
  }
  if (!n) { pthread_mutex_unlock(&epmx); return; }
  typeof(ep_got[0]) g[3];
  memcpy(g, ep_got, (size_t)n * sizeof *g);
  memmove(ep_got, ep_got + n, (size_t)(nep_got - n) * sizeof *ep_got);
  nep_got -= n;
  if (nep_want) np_wake(&ep_pics); // (room again)
  pthread_mutex_unlock(&epmx);
  for (int k = 0; k < n; k++) {
    EPic *e = &epics[g[k].at];
    if (e->key == g[k].key && e->st == 4) {
      e->held = 0;
      if (g[k].flat && !e->made && (e->size == EP_POSTER || e->size == EP_TALL) && poster_odd(e->url)) { e->held = 1; e->at = now_at() + 90; }
      if (!g[k].px.rgba) { e->st = 3; e->failed = frame_no; }
      else if (e->size == EP_HERO) { if (stage_put(&ep_in.s, banner_tex(g[k].px.w, g[k].px.h), &g[k].px)) { ep_in.at = g[k].at; ep_in.key = e->key; ep_in.tint = g[k].tint; } else { e->st = 3; e->failed = frame_no; } }
      else if (is_logo(e)) { // (clear round its letters: a picture of its own, not one of a sheet)
        const LvPixels *p = &g[k].px;
        vita2d_texture *t = logo_tex(p->w, p->h);
        if (t) {
          uint8_t *to = vita2d_texture_get_datap(t); const size_t row = vita2d_texture_get_stride(t);
          for (int y = 0; y < p->h; y++) memcpy(to + (size_t)y * row, p->rgba + (size_t)y * p->w * 4, (size_t)p->w * 4);
          banner_let(e->t); e->t = t; e->top = g[k].top; e->wide = g[k].wide; e->at = now_at(); e->st = 2;
        } else e->st = 0;
      }
      else { e->tint = g[k].tint; e->look = g[k].look; e->ref = tray_keep(&ep_tray, &g[k].px, g[k].px.h); e->st = e->ref.id ? 2 : 0; }
    }
    free(g[k].px.rgba);
  }
}
static void ep_names_ask(void) { // (all in sight has asked: now its names)
  for (int k = 0; k < nep_names; k++) { int in_ = 0; for (int i = 0; i < nep_asked; i++) in_ |= ep_asked[i] == ep_names[k]; if (!in_ && nep_asked < COUNT(ep_asked)) ep_asked[nep_asked++] = ep_names[k]; }
  nep_names = 0;
}
static void epics_ask(void) { // (once all that's drawn has been: what of it isn't here yet)
  ep_names_ask();
  int same = nep_asked == nep_want && !memcmp(ep_asked, ep_want, (size_t)nep_asked * sizeof *ep_asked);
  for (int k = 0; same && k < nep_asked; k++) same = epics[ep_asked[k]].st != 0;
  if (ep_tray.full_at && frame_no - ep_tray.full_at < 30) { nep_asked = 0; return; } // (no room for more a moment ago)
  if (!same && lock_now(&epmx)) {
    int news = 0;
    for (int k = 0; k < nep_want; k++) if (epics[ep_want[k]].st == 1) epics[ep_want[k]].st = 0;
    for (int k = 0; k < nep_asked; k++) { EPic *e = &epics[ep_asked[k]]; if (e->st == 0) { e->st = 1; news = 1; if (!e->since) e->since = now_at() | 1; } }
    memcpy(ep_want, ep_asked, sizeof ep_want); nep_want = nep_asked;
    if (news) np_wake(&ep_pics);
    pthread_mutex_unlock(&epmx);
  }
  nep_asked = 0;
}
static void ep_drop_wants(void) { // (the page left)
  pthread_mutex_lock(&epmx);
  for (int k = 0; k < nep_want; k++) if (epics[ep_want[k]].st == 1) epics[ep_want[k]].st = 0;
  nep_want = 0;
  pthread_mutex_unlock(&epmx);
}

// ---------- the catalogue, as the page has it ----------
static LvComicPool cpool; // (the comics that have come so far: comics.c)
static int tag_at(const char *name) { if (cp->comics) return cpool.tagat.cap ? smap_get(&cpool.tagat, name) : -1; for (int k = 0; k < cat_.tags.n; k++) if (!strcmp(cat_.tags.name[k], name)) return k; return -1; }
static const char *poster_other(const char *path);
static void ep_poster(const LvCatShow *s, int size, char *u, size_t cap) {
  if (!strncmp(s->poster, "jav:", 4)) { lv_jav_cover(s->poster, size == EP_POSTER ? 160 : 480, u, cap); return; } // (the front of its jacket)
  if (!cp->comics) {
    const char *t = size == EP_POSTER || size == EP_TALL ? poster_other(s->poster) : NULL;
    if (t) snprintf(u, cap, "%s", t); else lv_cat_poster(s, size == EP_HERO && strstr(s->poster, "/cover.") ? 640 : EP_SIZE[size].from, u, cap); // (those called so are often wide: as large as there is)
    return;
  }
  // (a comic's: its address as it is; AniList has them 230 wide too, enough for all but the banner)
  static const char L[] = "/cover/large/", M[] = "/cover/medium/";
  const char *b = size == EP_HERO ? NULL : strstr(s->poster, L);
  if (b) snprintf(u, cap, "%.*s%s%s", (int)(b - s->poster), s->poster, M, b + sizeof L - 1); else snprintf(u, cap, "%s", s->poster);
}
static unsigned cat_ver = 1; // (one more with each catalogue: the shows' places are other ones)
static void cat_take(void) { // (a newer one than the page has, if it's come)
  CatMade c;
  if (!shows_cat_take(&c)) return;
  CatMade *was = cat_.n ? calloc(1, sizeof *was) : NULL, old = {.pack = cat_.pack, .l = cat_.l, .n = cat_.n, .tags = cat_.tags, .pop = cat_pop, .fresh = cat_new, .show = cat_.show, .in = cat_.in, .out = cat_.out, .hid = cat_.hid, .key = cat_.key};
  if (was) { *was = old; if (!aside(cat_let_main, was, 32)) { cat_let(was); free(was); } } else cat_let(&old);
  cat_ver++;
  cat_.pack = c.pack; cat_.l = c.l; cat_.n = c.n; cat_.tags = c.tags; cat_.show = c.show; cat_.in = c.in; cat_.out = c.out; cat_.hid = c.hid; cat_.key = c.key; cat_.own = c.own; cat_pop = c.pop; cat_new = c.fresh;
  memcpy(cat_.sec, c.sec, sizeof c.sec);
  cat_.vbh = 0; cat_.tagged = 0;
  ep_stale = 1;
}
static int cat_slug(const char *slug) {
  if (cp->comics) return lv_pool_find(&cpool, slug);
  char p[300];
  snprintf(p, sizeof p, "show:%s", slug);
  const unsigned h = vbh_hash(p);
  for (int k = 0; k < cat_.n; k++) if (cat_.key[k] == h && !strcmp(cat_.l[k].slug, slug)) return k;
  return -1;
}
// What AniList or HentaiMama says of it, asked for the first time it's looked at; NULL till it's known, or when it's nobody's
static const LvShow *cat_info(int k) { // (a comic's own entry says it all)
  if (k < 0 || k >= cat_.n || cp->comics || cfg.noshows) return NULL;
  if (!cat_.show[k]) {
    char key[96]; int ep;
    if (!lv_show_key(cat_.l[k].title, 0, key, sizeof key, &ep)) cat_.show[k] = 1;
    else { const int i = show_of(key, cat_.l[k].slug); if (i >= 0) cat_.show[k] = i + 2; else if (i == -1) cat_.show[k] = 1; }
  }
  return show_at(cat_.show[k] - 2);
}
static int cat_show(int k) { cat_info(k); return k >= 0 && k < cat_.n && cat_.show[k] > 1 ? cat_.show[k] - 2 : -1; } // (its place in shows[])
static int cat_told(int k) { const int i = cat_show(k); return cfg.noshows || pics_on <= 0 || (i < 0 ? k >= 0 && k < cat_.n && cat_.show[k] == 1 : show_pics_told(i)); } // (whether hstream.moe has stills of it)
// A picture that was drawn to be a banner, for the carousel; NULL: it has none, or not that anybody knows yet (cat_proper_told)
static unsigned wide_bad[48]; static int nwide_bad; // (a comic's that couldn't be had, till the page is opened again)
static int cat_jav(int k) { return !cp->comics && k >= cat_.own && k < cat_.n; }
static const char *jav_wide(int k) { // (its whole jacket. Written out once: it's asked for in every frame, as are the stills below)
  static struct { int k; unsigned ver; char u[200]; } at[16];
  typeof(at[0]) *p = &at[k & 15];
  if (p->ver != cat_ver || p->k != k) { p->ver = cat_ver; p->k = k; lv_jav_cover(cat_.l[k].banner, 960, p->u, sizeof p->u); }
  return p->u;
}
static const char *cat_proper(int k) {
  if (cat_jav(k)) return jav_wide(k);
  if (!cp->comics) return show_proper(cat_show(k));
  if (k < 0 || k >= cat_.n || !cat_.l[k].banner[0]) return NULL;
  const unsigned key = vbh_hash(cat_.l[k].banner);
  for (int i = 0; i < nwide_bad && i < COUNT(wide_bad); i++) if (wide_bad[i] == key) return NULL;
  return cat_.l[k].banner;
}
static int cat_proper_told(int k) { return cp->comics || cfg.noshows || cat_.show[k] == 1 || (cat_.show[k] > 1 && show_proper_told(cat_.show[k] - 2)); }
static const char *cat_banner(int k, int size) { // (its wide picture, one that's large enough for this)
  if (cp->comics) return k >= 0 && k < cat_.n && cat_.l[k].banner[0] ? cat_.l[k].banner : NULL;
  if (cat_jav(k)) return jav_wide(k);
  if (size == EP_HERO) { const char *b = cat_proper(k); if (b) return b; }
  return show_banner(cat_show(k), size == EP_HERO ? 900 : 300);
}
static int cat_settled(int k) { return cp->comics || cfg.noshows || cat_.show[k] == 1 || (cat_.show[k] > 1 && show_told(cat_.show[k] - 2)); } // (whether it has a banner is known, or won't be)
static const char *cat_still(int k, int ep) { // (a still of one of its episodes, for one whose site gives none)
  static struct { int k, ep; unsigned cat, shows; char u[200]; } at[64];
  typeof(at[0]) *o = &at[(unsigned)(k * 8 + ep) & 63];
  const unsigned shows = (unsigned)flag_get(shows_ver);
  if (o->cat == cat_ver && o->shows == shows && o->k == k && o->ep == ep && !cp->comics && !cfg.noshows) return o->u;
  const LvShowPics *p = cp->comics ? NULL : show_pics(cat_show(k));
  if (!p || !p->name[0] || ep < 1 || ep > 32 || !(p->eps >> (ep - 1) & 1)) return NULL;
  lv_pics_url(p->ocean ? LV_PIC_OCEAN : LV_PIC_WIDE, p->name, ep, o->u, sizeof o->u);
  o->k = k; o->ep = ep; o->shows = shows; o->cat = o->u[0] ? cat_ver : 0;
  return o->cat ? o->u : NULL;
}
// The stills of the shows looked at last (lv_stills_put): a show's page has them at once the next time, before any source has answered
#define STILLS_KEEP 60
static char *stills_all; static signed char stills_read;
static const char *stills_kept(void) {
  if (no_traces) return NULL;
  if (!stills_read) { stills_read = 1; stills_all = kept_text(DATA "/episode_stills.tsv"); }
  return stills_all;
}
static void stills_keep(const char *slug, const LvStill *s, int n) {
  if (no_traces) return;
  char *t = lv_stills_put(stills_kept(), slug, s, n, STILLS_KEEP);
  if (!t) return;
  if (stills_all && !strcmp(t, stills_all)) { free(t); return; }
  free(stills_all); stills_all = t;
  MemF f = {0};
  for (const char *c = t; *c; ) { const char *e = strchr(c, '\n'); const int l = e ? (int)(e + 1 - c) : (int)strlen(c); mf_printf(&f, "%.*s", l, c); c += l; }
  file_save(DATA "/episode_stills.tsv", &f);
}
// The posters that turned out to be wide pictures, or couldn't be had: AniList's or another site's cover is shown instead.
// By their place in the catalogue's addresses; which show it's of is looked up once
static struct { unsigned key; int k; unsigned of; } podd[1024];
static int npodd;
static int poster_odd(const char *url) {
  static const char FROM[] = LV_HDB "/i/";
  const char *p = strncmp(url, FROM, sizeof FROM - 1) ? NULL : strchr(url + sizeof FROM - 1, '/');
  if (!p || cfg.noshows) return 0;
  const unsigned key = (unsigned)addr_key(p);
  for (int i = 0; i < 8; i++) { const int at = (int)((key + (unsigned)i) & 1023); if (podd[at].key == key) return 1; if (!podd[at].key) { podd[at].key = key; podd[at].of = 0; npodd++; return 1; } }
  return 0;
}
static int poster_is_odd(const char *path) {
  if (!npodd || !path[0] || cfg.noshows) return 0;
  const unsigned key = (unsigned)addr_key(path);
  for (int i = 0; i < 8; i++) { const unsigned is = podd[(key + (unsigned)i) & 1023].key; if (is == key) return 1; if (!is) return 0; }
  return 0;
}
static const char *poster_other(const char *path) {
  if (!npodd || !path[0] || cfg.noshows) return NULL;
  const unsigned key = (unsigned)addr_key(path);
  for (int i = 0; i < 8; i++) {
    const int at = (int)((key + (unsigned)i) & 1023);
    if (!podd[at].key) return NULL;
    if (podd[at].key != key) continue;
    if (podd[at].of != cat_ver) { podd[at].of = cat_ver; podd[at].k = -1; for (int k = 0; k < cat_.n; k++) if (!strcmp(cat_.l[k].poster, path)) { podd[at].k = k; break; } }
    return podd[at].k < 0 ? NULL : show_tall(cat_show(podd[at].k));
  }
  return NULL;
}
static unsigned slug_key(const char *slug) { return (unsigned)addr_key(slug); }
// What's asked of each show on the page a few times in every frame, worked out of its texts once: by where they lie, for as long
// as this catalogue's here
static unsigned show_key(int k) { // (its slug's)
  static struct { const char *of; unsigned cat, key; } at[512];
  const char *slug = cat_.l[k].slug;
  typeof(at[0]) *p = &at[(unsigned)(uintptr_t)slug * 2654435769u >> 23];
  if (p->of != slug || p->cat != cat_ver) { p->of = slug; p->cat = cat_ver; p->key = slug_key(slug); }
  return p->key;
}
// The k-th show's poster (as: at the size its site has for that), without writing out its address, which is what cost the most.
// (one that another site's stands in for: for as long as what's known of the shows is what it was. none: there's none to stand in
//  for it yet, which is asked each time)
static EPic *ep_pic(int k, int as, int size, int made, int ask) {
  static struct { const char *of; unsigned cat, odd, shows, addr, used; short as, none; } at[512]; // (each in one of two places: with one, some took turns in it, and were written out in every frame)
  const LvCatShow *s = &cat_.l[k];
  const unsigned odd = (unsigned)npodd * 2 + (cfg.noshows != 0), shows = (unsigned)flag_get(shows_ver) * 2 + 1;
  const unsigned to = ((unsigned)(uintptr_t)s->poster + (unsigned)as) * 2654435769u >> 23;
  typeof(at[0]) *p = &at[to], *const q = &at[to ^ 1];
  if ((q->of == s->poster && q->as == as) || (!(p->of == s->poster && p->as == as) && (int)(q->used - p->used) < 0)) p = q;
  p->used = drawn_no;
  if (p->of == s->poster && p->as == as && p->cat == cat_ver && p->odd == odd && (!p->shows || p->shows == shows) && !(p->none && poster_other(s->poster))) {
    EPic *e = epic_here(p->addr, size, made);
    if (e || !ask) return e ? epic_by(p->addr, NULL, size, made, ask) : NULL;
  }
  char u[300];
  ep_poster(s, as, u, sizeof u);
  if (!u[0]) return NULL;
  const int other = !cp->comics && (as == EP_POSTER || as == EP_TALL) && poster_is_odd(s->poster), none = other && !poster_other(s->poster);
  *p = (typeof(*p)){s->poster, cat_ver, odd, other && !none ? shows : 0, (unsigned)addr_key(u), drawn_no, (short)as, (short)none};
  return epic_by(p->addr, u, size, made, ask);
}
static const char *cat_title(int k) { const LvShow *i = cat_info(k); return i && i->title[0] ? i->title : cat_.l[k].title; }
static int cat_score(int k) { const LvShow *i = cat_info(k); return cp->comics ? cat_.l[k].score : i && i->score > 0 ? i->score : 0; }
static int cat_never(int k) { return cp->comics ? cat_.l[k].going == LV_NAME_NEVER : cat_.show[k] > 1 && show_never(cat_.show[k] - 2); }
static int cat_out(int k) { return cat_.out[k] || cat_never(k) || (!cfg.jav && cat_jav(k)); } // (never to be shown, or hidden)
// The categories hidden here (episode_hidden.txt: a name a line; this Vita's own): their shows aren't on the page
static void ehid_load(void) {
  if (ehid_read || !(ehid = calloc(EHID_MAX, sizeof *ehid))) return;
  ehid_read = 1;
  Lines f = kept_lines(ep_file(cp->f_hid));
  char ln[128];
  while (nehid < EHID_MAX && line_next(&f, ln, sizeof ln)) { ln[strcspn(ln, "\r\n")] = 0; if (ln[0] && strlen(ln) < sizeof *ehid) snprintf(ehid[nehid++], sizeof *ehid, "%s", ln); }
  lines_end(&f);
}
static int ehid_flip(int tag) { // (hidden, or shown again: 1 if it's done)
  ehid_load();
  const char *nm = cat_.tags.name[tag];
  int at = -1;
  if (!ehid || strlen(nm) >= sizeof *ehid) return 0;
  for (int k = 0; k < nehid; k++) if (!strcmp(ehid[k], nm)) at = k;
  if (at >= 0) { memmove(ehid + at, ehid + at + 1, (size_t)(nehid - at - 1) * sizeof *ehid); nehid--; }
  else if (nehid >= EHID_MAX) return 0;
  else snprintf(ehid[nehid++], sizeof *ehid, "%s", nm);
  cat_.tagged = 0;
  MemF f = {0};
  for (int k = 0; k < nehid; k++) mf_printf(&f, "%s\n", ehid[k]);
  file_save(ep_file(cp->f_hid), &f);
  return 1;
}
static void cat_outs(void) { // (which are hidden: looked up only once something's been changed)
  if (cat_.vbh != vbh_ver || !vbh_loaded) {
    vbh_load(); cat_.vbh = vbh_ver;
    if (cat_.key) for (int k = 0; k < cat_.n; k++) cat_.out[k] = (char)((cat_.out[k] & 2) | vbh_has_hash(cat_.key[k]));
    else for (int k = 0; k < cat_.n; k++) { char p[300]; snprintf(p, sizeof p, "%s%s", cp->kind, cat_.l[k].slug); cat_.out[k] = (char)((cat_.out[k] & 2) | vbh_has_key(p)); }
  }
  if (!cat_.tagged) {
    ehid_load(); cat_.tagged = 1;
    if (cat_.tags.n) memset(cat_.hid, 0, (size_t)cat_.tags.n);
    for (int k = 0; k < nehid; k++) { const int t = tag_at(ehid[k]); if (t >= 0) cat_.hid[t] = 1; }
    for (int k = 0; k < cat_.n; k++) { int h = 0; for (int i = 0; i < cat_.l[k].ntags && !h; i++) h = cat_.hid[cat_.l[k].tag[i]]; cat_.out[k] = (char)((cat_.out[k] & 1) | (h ? 2 : 0)); }
  }
}

// ---------- the favourite shows (episode_favs.tsv: slug, title, poster a line, the newest first; this Vita's own) ----------
static void efavs_load(void) {
  if (efavs_read) return;
  if (!(efavs = calloc(EFAV_MAX, sizeof *efavs))) return;
  efavs_read = 1;
  Lines f = kept_lines(ep_file(cp->f_fav));
  char ln[600];
  while (nefavs < EFAV_MAX && line_next(&f, ln, sizeof ln)) {
    ln[strcspn(ln, "\r\n")] = 0;
    char *t = strchr(ln, '\t'), *u = t ? strchr(t + 1, '\t') : NULL;
    if (!u || t == ln) continue;
    *t = *u = 0;
    EFav *v = &efavs[nefavs++];
    snprintf(v->slug, sizeof v->slug, "%s", ln); snprintf(v->title, sizeof v->title, "%s", t + 1); snprintf(v->poster, sizeof v->poster, "%s", u + 1);
  }
  lines_end(&f);
}
static int efav_of(const char *slug) { efavs_load(); for (int k = 0; k < nefavs; k++) if (!strcmp(efavs[k].slug, slug)) return k; return -1; }
static int slug_own(const char *slug) { return cp->comics && strncmp(slug, "al/", 3); } // (a site's own book, not one of the catalogue's)
static int ep_is_fav(const char *slug) { return slug_own(slug) ? cm_own_fav(slug) : efav_of(slug) >= 0; }
static void efav_toggle(const char *slug, const char *title, const char *poster) {
  if (slug_own(slug)) { cm_own_fav_flip(slug); ep_stale = 1; return; }
  const int at = efav_of(slug);
  if (at >= 0) { memmove(efavs + at, efavs + at + 1, (size_t)(nefavs - at - 1) * sizeof *efavs); nefavs--; sfx(SFX_CLOSE); say(cp->comics ? "Taken out of your favourite comics" : "Taken out of your favourite shows"); }
  else if (!efavs || nefavs >= EFAV_MAX) { sfx_nope(); say(!efavs ? NO_MEMORY : cp->comics ? "Four hundred favourite comics at most" : "Four hundred favourite shows at most"); return; }
  else {
    memmove(efavs + 1, efavs, (size_t)nefavs * sizeof *efavs); nefavs++;
    memset(efavs, 0, sizeof *efavs);
    snprintf(efavs->slug, sizeof efavs->slug, "%s", slug); snprintf(efavs->title, sizeof efavs->title, "%s", title); snprintf(efavs->poster, sizeof efavs->poster, "%s", poster);
    sfx(SFX_DONE); say(cp->comics ? "In your favourite comics" : "In your favourite shows");
  }
  MemF f = {0};
  for (int k = 0; k < nefavs; k++) mf_printf(&f, "%s\t%s\t%s\n", efavs[k].slug, efavs[k].title, efavs[k].poster);
  file_save(ep_file(cp->f_fav), &f);
  ep_stale = 1;
}

// ---------- what's being watched (watching.tsv, a line a show, the last watched first) ----------
#define WATCH_MAX 24
typedef struct { char slug[160], title[160], poster[200], site[48], page[400], file[400], still[400]; int ep, eps, secs, dur; } Watch;
static Watch *watch;
static int nwatch, watch_read;
static unsigned watch_ver; // (one more each time they change)
static void watch_load(void) {
  if (watch_read) return;
  if (!(watch = calloc(WATCH_MAX, sizeof *watch))) return;
  watch_read = 1;
  Lines f = kept_lines(DATA "/watching.tsv");
  char ln[2200];
  while (nwatch < WATCH_MAX && line_next(&f, ln, sizeof ln)) {
    ln[strcspn(ln, "\r\n")] = 0;
    char *p[11]; int n = 0;
    for (char *t = ln; n < 11; ) { p[n++] = t; if (!(t = strchr(t, '\t'))) break; *t++ = 0; }
    if (n < 11 || !p[0][0] || !p[1][0]) continue;
    Watch *w = &watch[nwatch++];
    memset(w, 0, sizeof *w);
    snprintf(w->slug, sizeof w->slug, "%s", p[0]); snprintf(w->title, sizeof w->title, "%s", p[1]); snprintf(w->poster, sizeof w->poster, "%s", p[2]);
    w->ep = atoi(p[3]); w->eps = atoi(p[4]); w->secs = atoi(p[5]); w->dur = atoi(p[6]);
    snprintf(w->site, sizeof w->site, "%s", p[7]); snprintf(w->page, sizeof w->page, "%s", p[8]); snprintf(w->file, sizeof w->file, "%s", p[9]); snprintf(w->still, sizeof w->still, "%s", p[10]);
    if (w->ep < 1) w->ep = 1;
    if (w->secs < 0 || w->dur < 0 || w->secs > w->dur) w->secs = 0;
  }
  lines_end(&f);
}
static void watch_save(void) {
  watch_ver++;
  if (no_traces) return;
  MemF f = {0};
  for (int k = 0; k < nwatch; k++) {
    const Watch *w = &watch[k];
    mf_printf(&f, "%s\t%s\t%s\t%d\t%d\t%d\t%d\t%s\t%s\t%s\t%s\n", w->slug, w->title, w->poster, w->ep, w->eps, w->secs, w->dur, w->site, w->page, w->file, w->still);
  }
  file_save(DATA "/watching.tsv", &f);
}
static int watch_of(const char *slug) { watch_load(); for (int k = 0; k < nwatch; k++) if (!strcmp(watch[k].slug, slug)) return k; return -1; }
static void watch_drop(int k) {
  if (k < 0 || k >= nwatch) return;
  memmove(watch + k, watch + k + 1, (size_t)(nwatch - k - 1) * sizeof *watch); nwatch--;
  watch_save(); ep_stale = 1;
}

// ---------- the full view's list: a show's episodes that were found, or the one being watched ----------
#define EPL_MAX 64
static struct { unsigned gen; int n, from; Watch w[EPL_MAX]; } *epl; // (gen: whose list; from: 0 a show's page, 1 the row of those being watched, 2 the Library's, 3 the small window that looked for it)
static int epl_is(int k) { return epl && epl->gen == (unsigned)wgen && k >= 0 && k < epl->n && k < nposts; }
// (a video of it left, or gone on from: how far it was. Near its end, the next one's what's to be watched)
static void ep_watched(int k, uint64_t pos, uint64_t dur) {
  cp = &cat_pages[0];
  if (!epl_is(k) || dur < 1000 || no_traces) return;
  watch_load();
  if (!watch) return;
  Watch w = epl->w[k];
  const int at = watch_of(w.slug), s = (int)(pos / 1000), d = (int)(dur / 1000), end = d - s < 20 || d - s < d / 20;
  if (s < 10 && at < 0) return; // (only looked at)
  w.secs = s; w.dur = d;
  if (end) {
    if (w.ep >= w.eps && !(k + 1 < epl->n)) { watch_drop(at); return; } // (that was the last)
    const int next = w.ep + 1;
    if (k + 1 < epl->n && epl->w[k + 1].ep == next) w = epl->w[k + 1]; else { w.ep = next; w.page[0] = w.file[0] = w.still[0] = w.site[0] = 0; }
    w.secs = w.dur = 0;
  }
  if (at >= 0) memmove(watch + 1, watch, (size_t)at * sizeof *watch);
  else { if (nwatch < WATCH_MAX) nwatch++; memmove(watch + 1, watch, (size_t)(nwatch - 1) * sizeof *watch); }
  watch[0] = w;
  watch_save(); ep_stale = 1;
}
// (of the shows being watched, or the comics being read, whichever page it is: how many, where one's there, what's said of it)
static int ew_n(void) { return cp->comics ? cm_reads() : (watch_load(), nwatch); }
static int ew_of(const char *slug) { return cp->comics ? cm_reading(slug) : watch_of(slug); }
static int ew_at(int k) { // (of the k-th show: looked through the list once)
  static struct { unsigned key, ver; short at; } seen[2][256];
  if (!cp->comics) watch_load();
  const unsigned key = show_key(k), ver = cp->comics ? cm_read_ver() * 2 + 1 : watch_ver * 4 + (watch_read != 0) * 2 + 1;
  typeof(seen[0][0]) *p = &seen[cp->comics][key * 2654435769u >> 24];
  if (p->key != key || p->ver != ver) { p->key = key; p->ver = ver; p->at = (short)ew_of(cat_.l[k].slug); }
  return p->at;
}
static const char *ew_slug(int w) { return cp->comics ? cm_read_slug(w) : watch[w].slug; }
static const char *ew_title(int w) { return cp->comics ? cm_read_title(w) : watch[w].title; }
static const char *ew_poster(int w) { return cp->comics ? cm_read_poster(w) : watch[w].poster; }
static float ew_far(int w) { return cp->comics ? cm_read_far(w) : watch[w].dur > 0 ? watch[w].secs / (float)watch[w].dur : 0; }
static void left_words(int secs, int dur, char *o, size_t cap) { if (dur > secs) snprintf(o, cap, "%d min left", (dur - secs + 59) / 60); else o[0] = 0; }
static void ew_words(int w, char *o, size_t cap) { // "Episode 3 · 8 min left", "Chapter 12 · page 5"
  if (cp->comics) { cm_read_words(w, o, cap); return; }
  char m[32]; left_words(watch[w].secs, watch[w].dur, m, sizeof m);
  if (lv_jav_is(watch[w].slug)) { snprintf(o, cap, "%s", m[0] ? m : "Film"); return; }
  snprintf(o, cap, "Episode %d%s%s", watch[w].ep, m[0] ? " \u00b7 " : "", m);
}
static char *tidy(char *s) { for (char *c = s; *c; c++) if ((unsigned char)*c < 32) *c = ' '; return s; }
// The full view opened on a list of episodes (w: what's known of each; src: its post, or NULL and it's made of that)
static int ep_play_list(Watch *w, const LvPost *const *src, int n, int k, int from) {
  if (n < 1 || k < 0 || k >= n || n > EPL_MAX || (!epl && !(epl = calloc(1, sizeof *epl)))) { sfx_nope(); say(NO_MEMORY); return 0; }
  ef_stop();
  web_start();
  wq_stash_now(); wq_hidden = 1; wvgrid = -1; // (the photo Browser's own search is back when it's gone to: this list isn't its)
  pthread_mutex_lock(&wmx);
  wgen++;
  list_cancel = 1; // (a search still on its way isn't wanted: the Wi-Fi's the video's)
  wdone_drop();
  if (page_ready.ready) { lv_posts_free(page_ready.posts, page_ready.count); page_ready.ready = 0; page_ready.posts = NULL; }
  lv_posts_free(posts, nposts);
  posts = calloc((size_t)n + 1, sizeof *posts);
  signed char *ns = realloc((void *)wstate, (size_t)n + 1);
  short *nso = realloc(wslot_of, ((size_t)n + 1) * sizeof *nso);
  if (ns) wstate = ns;
  if (nso) wslot_of = nso;
  nposts = 0;
  int i = 0;
  for (; posts && ns && nso && i < n; i++) {
    LvPost *p = &posts[i];
    if (src) { if (!post_copy(src[i], p)) break; }
    else {
      p->id = (long long)addr_key(w[i].page);
      p->preview = strdup(w[i].still); p->sample = strdup(w[i].still); p->page = strdup(w[i].page); p->source = strdup("");
      p->file = strdup(w[i].file[0] ? w[i].file : w[i].page); p->tags = strdup(w[i].title);
      snprintf(p->ext, sizeof p->ext, "mp4");
      p->width = 1280; p->height = 720; p->guess = 1; p->rating = LV_R_EXPLICIT; p->duration = w[i].dur;
      if (!p->preview || !p->sample || !p->file || !p->page || !p->source || !p->tags) { lv_post_let(p); break; }
    }
    p->site1 = site_named(w[i].site) + 1;
    wstate[i] = 0; wslot_of[i] = -1;
  }
  if (i == n) nposts = n; else while (i > 0) lv_post_let(&posts[--i]);
  grid_build(&wgrid, nposts, post_aspect);
  wend = 1; werr[0] = 0; wloading = 0; list_want = 0;
  big_cancel = 1;
  pthread_mutex_unlock(&wmx);
  web_clear_textures();
  if (!nposts) { sfx_nope(); say(NO_MEMORY); return 0; }
  epl->gen = (unsigned)wgen; epl->n = n; epl->from = from;
  memmove(epl->w, w, (size_t)n * sizeof *w);
  wsel = k;
  web_view(k, from == 2 ? S_LIBRARY : S_VIDEOS);
  return 1;
}

// ---------- what's on the page: the sections to choose from, and of the one chosen its rows (Home) or its shows ----------
enum { SEC_HOME, SEC_FOUND, SEC_NEW, SEC_POP, SEC_FAVS, SEC_TAG, SEC_GENRE, // (SEC_TAG: any category, chosen from them all)
       // (the comics' besides: the sites' own, a row a site; all the catalogue has of a search; a site's newest, and what
       //  it has of a search: + its number, LV_MSRC)
       SEC_TREND = 60, SEC_TOP, SEC_SRCS, SEC_FGRID,
       SEC_JAV, SEC_JPOP, SEC_JNEW, // (JAV: its page of rows, the most watched, the newest. Its kinds are sections too, after the shows')
       SEC_FEAT, // (the comics': what two sites show large on their front pages, core/comics.h)
       SEC_SRC, SEC_FSRC = SEC_SRC + 32, SEC_END = SEC_FSRC + 32 };
static int sec_genre(int code) { return code >= SEC_GENRE && code < SEC_TREND; }
static int jav_n(void) { return cp->comics || !cfg.jav ? 0 : cat_.n - cat_.own; } // (how many films there are)
static int sec_jav(int code) { return !cp->comics && ((code >= SEC_JAV && code <= SEC_JNEW) || (sec_genre(code) && code >= SEC_GENRE + LV_SECTIONS)); }
static int ep_genres(void) { return cp->comics ? LV_CSECTS : SECTS; }
static const char *ep_genre_name(int k) { return cp->comics ? LV_CSECT[k].name : k < LV_SECTIONS ? LV_SECTION[k].name : LV_JSECT[k - LV_SECTIONS].name; }
static int ep_has_rows(void) { return ep_sec == SEC_HOME || (!cp->comics && ep_sec == SEC_JAV) || (cp->comics && (ep_sec == SEC_SRCS || ep_sec == SEC_FOUND)); } // (and not a grid)
static const char *sec_name(int code) { return cp->comics ? cm_name(code) : code == SEC_HOME ? "Continue watching" : code == SEC_FOUND ? ep_words : code == SEC_NEW ? "New episodes" : code == SEC_POP ? "Popular" : code == SEC_FAVS ? "Your favourites" : code == SEC_TAG ? ep_tag_name : code == SEC_JAV ? "JAV" : code == SEC_JPOP ? "Popular JAV" : code == SEC_JNEW ? "New JAV" : ep_genre_name(code - SEC_GENRE); }
static const char *genre_icon(const char *name) {
  static const char *const G[][2] = {{"Fantasy", "g_fantasy"}, {"Romance", "g_romance"}, {"Comedy", "g_comedy"}, {"Harem", "g_harem"}, {"MILF", "g_milf"}, {"Maids", "g_maids"}, {"Vanilla", "g_vanilla"}, {"Yuri", "g_yuri"}, {"Monsters", "g_monsters"}, {"Office", "g_office"}, {"Elves", "g_elves"},
    {"Nurses", "g_nurses"}, {"Action", "g_action"}, {"Supernatural", "g_supernatural"}, {"Horror", "g_horror"}, {"Sci-Fi", "g_scifi"}, {"Webtoons", "g_webtoons"}, {"Manga", "g_manga"}, {"Netorare", "g_netorare"}, {"Isekai", "g_isekai"}, {"Femdom", "g_femdom"}, {"Drama", "g_drama"},
    {"Mature", "g_milf"}, {"Married women", "g_romance"}, {"Office ladies", "g_office"}, {"Beauties", "g_vanilla"}, {"Threesomes", "g_harem"}, {"Cosplay", "g_maids"}, {"Cowgirl", "g_femdom"}, {"Massage", "g_supernatural"}, {"Slender", "g_elves"}, {"Big tits", "g_milf"}};
  for (int k = 0; k < COUNT(G); k++) if (!strcmp(G[k][0], name)) return G[k][1];
  return "tag";
}
static const char *sec_icon(int code) { return sec_genre(code) ? genre_icon(ep_genre_name(code - SEC_GENRE)) : cp->comics ? cm_icon(code) : code == SEC_HOME ? "sec_play" : code == SEC_FOUND ? "search" : code == SEC_NEW || code == SEC_JNEW ? "newest" : code == SEC_POP || code == SEC_JPOP ? "flame" : code == SEC_FAVS ? "sec_heart" : "tag"; }
static int sec_at(int code) { if (code == SEC_FGRID) code = SEC_FOUND; for (int k = 0; k < nep_secs; k++) if (ep_secs[k].code == code) return k; return 0; }
static int sec_list(int code, int *o, int most, const unsigned char *used) { // (its shows, in its order. used: for a genre's row, those that are in another row already: it's gone through only till the row's full of others, and there's one more)
  int n = 0;
  if (cp->comics) return cm_list(code, o, most);
  if (code == SEC_FAVS) { efavs_load(); for (int k = 0; k < nefavs && n < most; k++) { const int c = cat_slug(efavs[k].slug); if (c >= 0 && !cat_out(c)) o[n++] = c; } return n; }
  if (code == SEC_FOUND) { int l[96]; const int m = lv_cat_search(cat_.l, cat_.n, ep_words, l, COUNT(l)); for (int k = 0; k < m && n < most; k++) if (!cat_out(l[k])) o[n++] = l[k];
    if (jav_n() && njav_hits && jav_hits_of == vbh_hash(ep_words) && lock_now(&jvmx)) { // (what the sites found for it, by more than their names)
      for (int k = 0; k < njav_hits && n < most; k++) {
        char slug[24] = LV_JAV_SLUG; size_t e = strlen(slug); for (const char *c = jav_hits[k]; *c && e + 1 < sizeof slug; c++) slug[e++] = (char)tolower((unsigned char)*c); slug[e] = 0;
        const int s = cat_slug(slug); int is = s < 0 || cat_out(s); for (int i = 0; i < n && !is; i++) is = o[i] == s;
        if (!is) o[n++] = s;
      }
      pthread_mutex_unlock(&jvmx);
    }
    return n; }
  const int *from = code == SEC_NEW || code == SEC_JNEW ? cat_new : cat_pop, tag = code == SEC_TAG ? ep_tag : sec_genre(code) ? cat_.sec[code - SEC_GENRE] : -1;
  if ((code == SEC_TAG || sec_genre(code)) && tag < 0) return 0;
  const int early = code == SEC_NEW || code == SEC_POP; // (nothing there to watch yet: not where one looks for something to watch)
  const int to = code == SEC_TAG || sec_jav(code) ? cat_.own + jav_n() : cat_.own; // (the JAV ones are the last in both, and aren't among the others unless a category's asked for that has them)
  int fresh_ = 0;
  for (int k = sec_jav(code) ? cat_.own : 0; k < to && n < most && !(used && fresh_ >= ER_SHOW && n > ER_SHOW); k++) {
    const int s = from[k];
    if ((sec_genre(code) ? cat_.in[s] >> (code - SEC_GENRE) & 1 : tag < 0 || lv_cat_has(&cat_.l[s], tag)) && !cat_out(s) && !(early && lv_cat_soon(&cat_.l[s]))) { o[n++] = s; if (used) fresh_ += !used[s]; }
  }
  return n;
}
static int sec_off(int k) { return cat_.n && cat_.sec[k] >= 0 && cat_.hid[cat_.sec[k]]; } // (hidden)
static void feat_put(int s, int wide) { // (one more for the banner. wide: only if it has one that was drawn to be that)
  if (nep_feat >= FEATS || s < 0 || s >= cat_.n || !cat_.l[s].poster[0] || cat_out(s) || (wide && !cat_proper(s))) return;
  for (int k = 0; k < nep_feat; k++) if (ep_feat[k] == s) return;
  ep_feat[nep_feat++] = s;
}
// For the banner: those with a proper one of their own, no still of an episode and no poster, out of these, in this order. What isn't known yet of a dozen of
// them is asked for; the page is made again as that comes, till there are enough
static int ep_feat_more, ep_feat_due; // (some of them aren't known yet; more's known since)
static void feat_from(int (*nth)(int k), int n) {
  int waits = 0;
  ep_feat_more = 0;
  for (int k = 0; k < n && nep_feat < FEATS && waits < 12; k++) {
    const int s = nth(k);
    if (s < 0 || !cat_.l[s].poster[0] || cat_out(s)) continue;
    feat_put(s, 1);
    if (!cat_proper_told(s)) waits++;
  }
  ep_feat_more = waits > 0 && nep_feat < FEATS;
}
static int feat_jav(int k) { return k < jav_n() ? cat_pop[cat_.own + (k + show_today() * 5) % (jav_n() < 30 ? jav_n() : 30)] : -1; }
static int feat_home(int k) { // (the popular ones, each day from another place on; none that isn't out yet)
  const int m = cat_.own < 160 ? cat_.own : 160;
  const int s = k < m ? cat_pop[k < 48 && m >= 48 ? (k + show_today() * 7) % 48 : k] : -1;
  return s >= 0 && lv_cat_soon(&cat_.l[s]) ? -1 : s;
}
static int feat_sec(int k) { return k < nep_grid ? ep_grid[k] : -1; }
static float er_h(const ERow *r, float room);
static float ep_rows_y(void);
static void ep_build_feats(void);
static void ep_build(void) {
  static ERow was[ER_MAX];
  static float wy[ER_MAX]; { float y = 0; for (int r = 0; r < nep_rows; r++) { wy[r] = y + ep_rows[r].from * ep_rows[r].off.x; y += er_h(&ep_rows[r], ep_rows[r].room.x); } }
  const int nwas = nep_rows, wk = ep_row < nwas ? ep_rows[ep_row].code : -1;
  ep_stale = 0; ep_built++;
  nep_secs = 0;
  if (cat_.n) {
    cat_outs();
    ep_tag = ep_tag_name[0] ? tag_at(ep_tag_name) : -1;
    if (ep_tag >= 0 && cat_.hid[ep_tag]) { ep_tag = -1; ep_tag_name[0] = 0; }
    if (ep_tag < 0 && !cp->comics) ep_tag_name[0] = 0;
    // (the section that's open has just been hidden, or isn't there any more)
    if (ep_sec == SEC_TAG ? ep_tag < 0 && (!cp->comics || !ep_tag_name[0]) : (sec_genre(ep_sec) && sec_off(ep_sec - SEC_GENRE)) || (sec_jav(ep_sec) && (!cfg.jav || (ep_sec != SEC_JAV && !jav_n())))) { ep_sec = SEC_HOME; ep_zone = EZ_HERO; ep_fresh_list = 1; ep_grid_sel = 0; }
  }
#define SEC(nm, c) (ep_secs[nep_secs].name = (nm), ep_secs[nep_secs++].code = (c))
  SEC("Home", SEC_HOME); if (ep_words[0]) SEC("Search", SEC_FOUND);
  if (ep_tag_name[0]) SEC(ep_tag_name, SEC_TAG);
  if (!cp->comics && cfg.jav) SEC("JAV", SEC_JAV); // (from the moment it's switched on, whether there's anything in it yet or not)
  if (cp->comics) { SEC("Trending", SEC_TREND); SEC("Featured", SEC_FEAT); }
  SEC("New", SEC_NEW); SEC("Popular", SEC_POP); if (cp->comics) SEC("Top rated", SEC_TOP); SEC("Favourites", SEC_FAVS);
  if (cp->comics) SEC("On the sources", SEC_SRCS);
  const int jav = sec_jav(ep_sec); // (then the kinds of whichever of the two is looked at)
  if (jav && jav_n()) { SEC("Popular JAV", SEC_JPOP); SEC("New JAV", SEC_JNEW); }
  for (int k = 0; k < ep_genres(); k++) if (!sec_off(k) && (cp->comics || (k >= LV_SECTIONS) == jav) && (!jav || jav_n())) SEC(ep_genre_name(k), SEC_GENRE + k);
#undef SEC
  memcpy(was, ep_rows, sizeof was);
  nep_rows = nep_grid = 0;
  if (!cat_.n && !cp->comics) return; // (the comics have rows before there's anything in them)
  if (cp->nep_used < cat_.n || !cp->ep_used) { const size_t m = (size_t)cat_.n + 512; unsigned char *u = realloc(cp->ep_used, m); int *g = u ? realloc(ep_grid, m * sizeof *g) : NULL; if (u) cp->ep_used = u; if (g) ep_grid = g; if (!u || !g) return; cp->nep_used = (int)m; }
  unsigned char *const used = cp->ep_used;
  memset(used, 0, (size_t)cat_.n);
  if (ep_has_rows()) {
    for (int c = 0; nep_rows < ER_MAX; c++) {
      const int code = cp->comics ? cm_row(c) : jav ? c == 0 ? SEC_JPOP : c == 1 ? SEC_JNEW : c < 2 + LV_JSECTS ? SEC_GENRE + LV_SECTIONS + c - 2 : -1
                     : c == 0 ? SEC_HOME : c == 1 ? SEC_NEW : c == 2 ? SEC_POP : c == 3 ? SEC_JPOP : c == 4 ? SEC_FAVS : c < 5 + LV_SECTIONS ? SEC_GENRE + c - 5 : -1;
      if (code < 0) break;
      ERow *r = &ep_rows[nep_rows];
      memset(r, 0, sizeof *r);
      r->code = code;
      if (r->code == SEC_HOME) { for (int k = 0; k < ew_n() && r->n < ER_SHOW; k++) { const int s = cat_slug(ew_slug(k)); if (s < 0 || !cat_out(s)) r->l[r->n++] = k; } }
      else {
        const int most = sec_genre(r->code) ? (ER_MAX + 2) * ER_SHOW : ER_SHOW + 1, m = sec_list(r->code, ep_grid, most < cat_.n ? most : cat_.n, sec_genre(r->code) ? used : NULL); // (as many as a row takes, not all thousands)
        // (a genre's row: those no row above has first, so the page isn't the same few over and over)
        for (int pass = 0; pass < 2; pass++) for (int k = 0; k < m && r->n < ER_SHOW; k++) { const int s = ep_grid[k]; if (!sec_genre(r->code) ? !pass : (used[s] != 0) == pass) { if (r->n && pass && sec_genre(r->code) && r->n >= 8) break; r->l[r->n++] = s; } }
        if (jav && sec_genre(r->code) && r->n < 6) continue; // (a kind there are only a few of: that's no row)
        for (int k = 0; k < r->n; k++) if (r->code != SEC_FAVS) used[r->l[k]] = 1;
        r->more = m > r->n || (r->n && cp->comics && cm_more(r->code));
        r->wait = !r->n && cp->comics && cm_state(r->code) == 1;
      }
      if (!r->n && !r->wait) continue;
      for (int w = 0; w < nwas; w++) if (was[w].code == r->code) { // (as it was: how far along it is, what's opened)
        const ERow *o = &was[w];
        r->x = o->x; r->room = o->room; r->xs = o->xs; r->free_x = o->free_x; r->col = o->col <= r->n - 1 + r->more ? o->col : r->n - 1;
        if (r->col < 0 || (r->code == SEC_HOME && memcmp(o->l, r->l, sizeof o->l))) r->col = 0;
        for (int k = 0; k < r->n; k++) for (int j = 0; j < o->n; j++) if (o->l[j] == r->l[k]) { r->lift[k] = o->lift[j]; if (j == o->col && r->code != SEC_HOME) r->col = k; }
      }
      nep_rows++;
    }
    ep_row = 0;
    float y = 0, by = 0;
    if (ep_free && nwas) { // (scrolled by hand: what's in sight stays where it is when rows come in over it)
      const float top = ep_y - ep_rows_y();
      int o = 0, n = -1;
      while (o + 1 < nwas && wy[o] + er_h(&was[o], was[o].room.x) < top) o++;
      for (float a = 0; n < nep_rows - 1 && by == 0;) { n++; if (ep_rows[n].code == was[o].code) { by = a - wy[o]; break; } a += er_h(&ep_rows[n], ep_rows[n].room.x); }
      if (top < 0) by = 0;
      ep_y = fmaxf(0, ep_y + by);
    }
    for (int r = 0; r < nep_rows; r++) {
      if (ep_rows[r].code == wk) ep_row = r;
      int o = -1;
      for (int w = 0; w < nwas; w++) if (was[w].code == ep_rows[r].code) o = w;
      ep_rows[r].from = o >= 0 ? wy[o] + by - y : 40; ep_rows[r].off = (Spring){nwas > 0 && fabsf(ep_rows[r].from) > 0.5f, 0}; ep_rows[r].off_at = now_at();
      y += er_h(&ep_rows[r], ep_rows[r].room.x);
    }
  } else {
    nep_grid = sec_list(ep_sec, ep_grid, cat_.n, NULL);
    if (ep_grid_sel >= nep_grid) ep_grid_sel = nep_grid ? nep_grid - 1 : 0;
  }
  ep_build_feats();
}
static void ep_build_feats(void) {
  if (!cat_.n || cm_plain) { nep_feat = ep_feat_more = 0; return; }
  // the banner's: another few each day of the most popular; elsewhere the section's first
  const int cur = ep_hero < nep_feat ? ep_feat[ep_hero] : -1;
  nep_feat = 0; ep_feat_more = 0;
  if (!cp->comics && ep_sec == SEC_JAV && !jav_n()) return; // (none of them yet: no other's banner over that)
  if (!ep_has_rows()) { // (none of this section's: others that have one)
    feat_from(feat_sec, nep_grid);
    if (!nep_feat && !ep_feat_more) { if (cp->comics) for (int k = 0; k < cat_.n && nep_feat < FEATS; k++) feat_put(k, 1); else feat_from(feat_home, 170); }
  }
  else if (!cp->comics) feat_from(ep_sec == SEC_JAV ? feat_jav : feat_home, 170);
  if (cp->comics && ep_has_rows()) { // (the trending and the popular ones with a banner, then the other rows'; elsewhere the first of each row, then the second)
    const int home = ep_sec == SEC_HOME;
    const ERow *tr = NULL, *fr = NULL; // (at home: a trending one and one the sites show large, in turn; those others every day)
    for (int r = 0; home && r < nep_rows; r++) { if (ep_rows[r].code == SEC_TREND) tr = &ep_rows[r]; if (ep_rows[r].code == SEC_FEAT) fr = &ep_rows[r]; }
    for (int i = 0, t = 0; fr && i < fr->n && nep_feat < FEATS; i++) {
      for (const int had = nep_feat; tr && t < tr->n && nep_feat == had; t++) feat_put(tr->l[t], 1);
      feat_put(fr->l[(i + show_today() * (FEATS / 2)) % fr->n], 1);
    }
    for (int pass = home ? 0 : 1; pass < 2; pass++) for (int k = 0; k < ER_SHOW * ER_MAX && nep_feat < FEATS; k++) {
      const ERow *r = &ep_rows[home ? k / ER_SHOW : k % ER_MAX];
      const int i = home ? k % ER_SHOW : k / ER_MAX;
      if (r - ep_rows < nep_rows && i < r->n && (pass ? r->code != SEC_HOME : r->code == SEC_TREND || r->code == SEC_POP)) feat_put(r->l[i], 1);
    }
    for (int k = 0; k < cat_.n && nep_feat < 2; k++) feat_put(k, 1); // (any there is)
  }
  if (cp->comics) for (int k = 0; k < nep_grid && !nep_feat; k++) feat_put(ep_grid[k], 0);
  for (int r = 0; r < nep_rows && cp->comics && !nep_feat; r++) for (int i = 0; ep_rows[r].code != SEC_HOME && i < ep_rows[r].n && nep_feat < FEATS; i++) feat_put(ep_rows[r].l[i], 0); // (nobody has one, the sites' newest alone being here: their covers. Continue reading's numbers are places in that list, not here: with few comics here yet they were past the last of them, and the app closed)
  if (!nep_feat && !cp->comics && !ep_feat_more) { // (nothing to be had of any of them just now: posters)
    for (int k = 0; k < cat_.n && !nep_feat; k++) if (cat_.l[cat_pop[k]].poster[0] && !cat_out(cat_pop[k])) ep_feat[nep_feat++] = cat_pop[k];
    unsigned seed = (unsigned)show_today() * 2654435761u;
    for (int t = 0; t < 60 && nep_feat < FEATS; t++) {
      seed = seed * 1664525u + 1013904223u;
      const int s = cat_pop[(seed >> 16) % (unsigned)(cat_.n < 40 ? cat_.n : 40)];
      int in_ = !cat_.l[s].poster[0] || cat_out(s);
      for (int k = 0; k < nep_feat; k++) in_ |= ep_feat[k] == s;
      if (!in_) ep_feat[nep_feat++] = s;
    }
  }
  int still_ = 0;
  for (int k = 0; k < nep_feat; k++) if (ep_feat[k] == cur) { ep_hero = k; still_ = 1; }
  if (!still_) { ep_hero = 0; ep_hero_at = now_at(); ep_was_hero = cur; ep_hero_from = 0; ep_pull = 0; }
}
static void ep_sec_go(int code) {
  if (code == ep_sec) return;
  ep_hero_dir = sec_at(code) > sec_at(ep_sec) ? 1 : -1;
  ep_sec = code; ep_grid_sel = 0; ep_stale = 1; ep_fresh_list = 1; ep_tfree = 0;
  if (ep_zone == EZ_ROWS) ep_row = 0;
  sfx(SFX_TAB);
}
static void ep_tag_go(int tag) { // (any category's shows; one with a section of its own: that)
  for (int k = 0; k < ep_genres(); k++) if (cat_.sec[k] == tag) { ep_sec_go(SEC_GENRE + k); return; }
  if (ep_sec == SEC_TAG && tag == ep_tag) return;
  snprintf(ep_tag_name, sizeof ep_tag_name, "%s", cat_.tags.name[tag]);
  if (ep_sec == SEC_TAG) ep_sec = SEC_FOUND; // (from another one: afresh)
  ep_sec_go(SEC_TAG);
}
static int ep_screen(void) { return cp->comics ? S_COMICS : S_VIDEOS; }
static void ep_search(const char *words) {
  if (screen == S_COMICS || screen == S_VIDEOS) cp = &cat_pages[screen == S_COMICS];
  snprintf(ep_words, sizeof ep_words, "%s", words);
  lv_utf8_whole(ep_words);
  if (screen == S_VIDEOS) jav_look_for(ep_words);
  if (!ep_words[0]) { if (ep_sec == SEC_FOUND) ep_sec_go(SEC_HOME); ep_stale = 1; return; }
  ep_sec = SEC_FOUND; ep_grid_sel = 0; ep_stale = ep_fresh_list = 1; ep_tfree = 0;
  ep_zone = EZ_ROWS; ep_free = 0; ep_open = 1; ep_row = 0;
  screen = ep_screen();
}
static void ep_hero_go(int to, int dir) {
  if (nep_feat < 2) return;
  ep_was_hero = ep_feat[ep_hero];
  ep_hero = (to + nep_feat) % nep_feat; ep_hero_dir = dir; ep_hero_at = now_at(); ep_hero_from = 0; ep_pull = 0;
}

// ---------- words and small things ----------
static void bold(float x, float y, unsigned c, int size, const char *s, int w) { title_fit(x, y, c, size, s, w); }
// (lines of it, at most, each at most so wide: ends[k], where the k-th ends. How many)
static int in_lines(int f, const char *s, int size, int w, int most, short *ends) { // (f: the text's face, or TITLE)
  int n = 0; const char *from = s, *cut = NULL;
  for (const char *p = s; n < most; p++) {
    if (*p && *p != ' ') continue;
    char t[256];
    if (p - from >= (int)sizeof t) break;
    snprintf(t, sizeof t, "%.*s", (int)(p - from), from);
    if (face_w(f, size, t) > w && cut && cut > from) { ends[n++] = (short)(cut - s); from = cut + 1; if (n == most) break; snprintf(t, sizeof t, "%.*s", (int)(p - from), from); }
    cut = p;
    if (!*p) { if (n < most) ends[n++] = (short)(p - s); break; }
  }
  return n;
}
static void ep_name_of(const char *slug, int ep, char *o, size_t cap) { if (lv_jav_is(slug)) snprintf(o, cap, "Full film"); else snprintf(o, cap, "Episode %d", ep); }
static void ep_facts(const LvCatShow *s, char *o, size_t cap) { // "4 episodes · 2014"; "71 chapters · 2017", "24 pages · E-Hentai"
  size_t n = 0; o[0] = 0;
  if (cp->comics) {
    if (s->episodes > 0) n = (size_t)snprintf(o, cap, "%d %s%s", s->episodes, s->src ? "page" : "chapter", s->episodes == 1 ? "" : "s");
    else if (s->going == 1) n = (size_t)snprintf(o, cap, "Ongoing");
    if (s->src && n < cap) snprintf(o + n, cap - n, "%s%s", n ? " \u00b7 " : "", LV_MSRC[s->src - 1].name);
    else if (s->year > 0 && n < cap) snprintf(o + n, cap - n, "%s%d", n ? " \u00b7 " : "", s->year);
    return;
  }
  if (lv_jav_is(s->slug)) n = (size_t)snprintf(o, cap, "Film");
  else if (lv_cat_soon(s)) n = (size_t)snprintf(o, cap, "Not out yet, only a trailer");
  else if (s->episodes > 0) n = (size_t)snprintf(o, cap, "%d episode%s", s->episodes, s->episodes == 1 ? "" : "s");
  if (s->year > 0 && n < cap) snprintf(o + n, cap - n, "%s%d", n ? " \u00b7 " : "", s->year);
}
static void ep_bar(float x, float y, float w, float u) { rrect_round(x, y, w, 3, 1.5f, RGBA(255, 255, 255, 64)); rrect_round(x, y, fmaxf(3, w * cv_01(u)), 3, 1.5f, ACC); }
// (it fills up to where it is; key: whose it is)
static void ep_bar_to(unsigned key, float x, float y, float w, float u) { ep_bar(x, y, w, follow_from(key, 0, cv_01(u), 0.12f)); }
static void ep_heart(unsigned key, float x, float y, float s, int fav) { heart_icon(key, x, y, s, fav, TEXT); }
static int touch_disc(float cx, float cy, float r) { return in.touching && !in.moved && hypotf(in.down_x - cx, in.down_y - cy) < r + 4; }
static void white_play(float cx, float cy, float r, float sc) {
  if (cp->comics) return; // (a comic's cover is left as it is)
  GROUP(0, 0, sc, cx, cy, 1);
  circle(cx, cy + 2, r, RGBA(0, 0, 0, 90)); circle(cx, cy, r, RGBA(255, 255, 255, 255));
  vc_tri(cx + r * 0.06f, cy, r * 0.42f, RGBA(16, 10, 14, 255));
}
static void ring_btn(float cx, float cy, float r, const char *ic, unsigned col, float sc) { // (a round one, dark glass with a light edge)
  GROUP(0, 0, sc, cx, cy, 1);
  circle(cx, cy, r, RGBA(12, 8, 12, 150)); ring(cx, cy, r, 1.5f, RGBA(255, 255, 255, 150));
  if (ic) icon_sc(ic, cx, cy, r / 25, col);
}
static void square_btn(float x, float y, float s, const char *ic, unsigned col, int down, int on) {
  GROUP(0, 0, sink(key_of(PK(28), x, y), down), x + s / 2, y + s / 2, 1);
  rrect(x, y, s, s, 13, RGBA(255, 255, 255, 38)); if (ic) icon_sc(ic, x + s / 2, y + s / 2, 0.85f, col);
  if (on) focus_ring_box(x, y, s, s, 13);
}
// A show's wide picture: its banner; the one made of its poster only where it's known to have none, or that can't be
// had. (That one stood in for a banner that wasn't here yet: a poster, a blur of it, then the banner, each time one
// was opened)
static EPic *ep_cut_of(int k, const char *poster, int size, int ask) {
  if (k >= 0) return ep_pic(k, EP_HERO, size, 2, ask);
  char u[300];
  const LvCatShow s = {.poster = poster};
  ep_poster(&s, EP_HERO, u, sizeof u); // (the large one: it's as wide as the card)
  return epic(u, size, 2, ask);
}
static EPic *ep_wide(int k, const char *poster, int size, int ask) {
  if (cm_plain) { // (only a poster, for one being read)
    if (size != EP_CONT || !poster) return NULL;
    char u[300]; const LvCatShow s = {.poster = poster};
    ep_poster(&s, EP_POSTER, u, sizeof u);
    return epic(u, EP_POSTER, 0, ask);
  }
  const char *b = k >= 0 ? cat_banner(k, size) : NULL;
  EPic *w = b ? epic(b, size, 0, ask) : NULL;
  if (w && w->st == 3 && !cp->comics && show_banner_bad(cat_show(k), b)) { b = cat_banner(k, size); w = b ? epic(b, size, 0, ask) : NULL; } // (it can't be had: the next source's)
  if (w && w->st == 2) { if (cp->comics) cm_step(CN_WIDE); return w; }
  if (w && w->st == 3 && cp->comics && size == EP_HERO && online_now() && nwide_bad < COUNT(wide_bad) && cat_proper(k)) { wide_bad[nwide_bad++] = vbh_hash(b); ep_stale = 1; } // (another one for the carousel)
  if (cp->comics && size != EP_HERO) { // (a comic's: cut out of its cover where it has none, till then where it's long in coming)
    EPic *c = !w || w->st == 3 || (w->since && now_at() - w->since > 30) ? ep_cut_of(k, poster, size, ask) : NULL;
    return c && (c->st == 2 || !w || w->st == 3) ? c : w ? w : c;
  }
  const int waits = w && w->st != 3 && !epic_late(w, size == EP_CARD || size == EP_HERO ? 240 : 150); // (it's worth waiting for)
  if (waits && (size == EP_CARD || size == EP_HERO)) return w;
  if (!b && k >= 0 && !cat_settled(k) && (size == EP_CARD || size == EP_HERO)) return NULL;
  EPic *m;
  if (k >= 0) m = ep_pic(k, size, size, 1, waits ? 0 : ask);
  else { char u[300]; const LvCatShow s = {.poster = poster}; ep_poster(&s, size, u, sizeof u); m = epic(u, size, 1, waits ? 0 : ask); }
  return m && m->st == 2 ? m : w && w->st != 3 ? w : m;
}
static vita2d_texture *ep_small(const char *poster) { char u[300]; const LvCatShow s = {.poster = poster}; ep_poster(&s, EP_POSTER, u, sizeof u); return epic_tex(epic(u, EP_POSTER, 0, 0)); }

// asked for while the page is drawn, done once it all is
enum { DO_SHOW = 1, DO_PLAY, DO_OFF, DO_MENU, DO_WATCH, DO_WMENU, DO_SEC, DO_FAV, DO_PAGE };
static struct { int what, k; } ep_do;
static struct { float x, y, w, h, r; int on; } ep_ring;
#define EP_R (cp->comics ? 4.0f : 10.0f) // (a poster's corners: a book has hardly any)
static int ep_from_soft; // (it's the banner it sets off from: its cover comes up out of that)
static Rect ep_from; static unsigned ep_from_at; // (where the opened card's poster is on the screen, and when it was drawn there: a comic's cover sets off from it to its page)
static void ep_ask(int what, int k) { ep_do.what = what; ep_do.k = k; }
// A show's picture is one thing, on its card (or the banner) and at the head of its own page: it goes from one to the other, and home
// again. Meanwhile its place on the card is empty. Where the banner's and the opened card's are on the screen, whose, when drawn there
enum { SPOT_NO, SPOT_HERO, SPOT_CARD, SPOT_TALL };
typedef struct { Rect r; unsigned key, at; } Spot;
static void hero_words(int k, float in_, float dx, float at, int ask, int named); static int hero_buttons(int k, float at, int still);
typedef struct { float left, high, wide; int foreign; } Named; // (high, wide: how large the letters are, 0 for none; foreign: they're Japanese)
static Named ep_name(int k, float x, float y, int size, int ask);
// The page coming in: its banner first, then what's on it, then what's under it, one after another. How far the k-th of them is
static float ep_come(int k) { return cp->ep_in_at ? cv_out3(run(cp->ep_in_at + 1 + (unsigned)k * 2, 20)) : 1; }
static Spot ep_spot[3]; // (the banner's, an opened card's, one's of a section)
static struct { int kind; unsigned key; int on; } ep_flight; // (on: as long as that page's up or on its way)
static int ep_flies(unsigned key, int kind) { return ep_flight.on && ep_flight.kind == kind && ep_flight.key == key; }
// (each draws where it is; near: the very one that set out, a show can be in several rows. 1: its picture's away)
static int ep_spot_put(int kind, unsigned key, int chosen, float x, float y, float w, float h) {
  Spot *s = &ep_spot[kind - 1];
  const Rect r = on_screen(x, y, w, h);
  const int away = ep_flies(key, kind) && (chosen || fabsf(r.y - s->r.y) < 60);
  if (chosen || away) *s = (Spot){r, key, drawn_no};
  return away;
}

// ---------- a card: a poster; the chosen one opened into a wide one, with what can be done with it ----------
static int ep_top(void) { return (int)(64 * (1 - chrome_hide)); } // (the header's foot: nothing above it is tapped)
static int ep_tap(float x, float y, float w, float h) { return in.tap && in.tap_y > ep_top() && in.tap_y < H - BAR && hit((int)x, (int)y, (int)w, (int)h); }
// (a comic's a book: the edges of its pages at its foot and its right side)
static void ep_pages(float x, float y, float w, float h, float r, float a) {
  if (!cp->comics || a <= 0) return;
  rrect_round(x + 4, y + 4, w, h, r, RGBA(176, 168, 162, (int)(255 * a)));
  rrect_round(x + 3, y + 3, w, h, r, RGBA(74, 68, 70, (int)(255 * a)));
  rrect_round(x + 2, y + 2, w, h, r, RGBA(226, 219, 210, (int)(255 * a)));
  rrect_round(x + 0.75f, y + 0.75f, w, h, r, RGBA(24, 18, 24, (int)(255 * a)));
}
static void ep_card_words(int k, float x, float y, float w, float h, float L, int chosen);
static void ep_card(int k, float x, float y, float w, float h, float L, int chosen, float dim) {
  const LvCatShow *s = &cat_.l[k];
  if (!cp->comics && (chosen || ep_flight.on) && !page_behind && ep_spot_put(SPOT_CARD, show_key(k), chosen, x, y, w, h)) { rrect_round(x, y, w, h, EP_R, RGBA(255, 255, 255, 10)); return; }
  EPic *p = ep_pic(k, EP_POSTER, EP_POSTER, 0, 1), *wd = L > 0.02f || chosen ? ep_wide(k, NULL, EP_CARD, chosen ? 2 : 0) : NULL;
  vita2d_texture *t = epic_tex(p), *wt = epic_tex(wd);
  const float r = EP_R, full = wt ? cv_01(L * 1.6f) * epic_in(wd) : 0, lit = 1 - 0.55f * dim;
  round_exp = 2;
  if (L > 0.01f) { rrect_round(x - 3 * L, y + 8 * L, w + 6 * L, h, 16, RGBA(0, 0, 0, (int)(70 * cv_01(L)))); }
  if (t) ep_pages(x, y, w, h, r, epic_in(p) * (1 - cv_01(L * 1.6f)) * lit);
  if (full < 1) {
    if (t) {
      const float in_ = epic_in(p);
      if (in_ < 1) skeleton(x, y, w, h, r);
      const int c = (int)(255 * lit * (wt && epic_in(wd) >= 1 ? 1 : 1 - 0.62f * cv_01(L))); // (the wide one's here: straight into it, no dark in between)
      draw_cover_round(t, x, y, w, h, r, RGBA(c, c, c, (int)(255 * in_)));
      if (L > 0.05f && !(wt && epic_in(wd) >= 1)) { const float pw = floorf(h * 2 / 3); draw_cover_round(t, x + w - pw, y, pw, h, r, RGBA(255, 255, 255, (int)(255 * cv_part(L, 0.05f, 0.6f)))); } // (the poster itself, till the wide one's here)
    } else if (p && p->st != 3) skeleton(x, y, w, h, r);
    else { // (no poster: its name)
      rrect_round(x, y, w, h, r, SURF);
      if (L < 0.5f) { short e[5]; const int n = in_lines(0, s->title, 13, (int)w - 16, 5, e); for (int i = 0, at = 0; i < n; at = e[i++] + 1) { char l[80]; snprintf(l, sizeof l, "%.*s", e[i] - at, s->title + at); text_center(x + w / 2, y + h / 2 - n * 8 + 12 + i * 17, DIM, 13, l); } }
    }
  }
  vita2d_texture *under = full > 0 && cp->comics && !wd->made && epic_in(wd) < 1 ? epic_tex(ep_cut_of(k, NULL, EP_CARD, 0)) : NULL; // (its banner's come: over what was there till then)
  if (under) draw_cover_round(under, x, y, w, h, r, RGBA(255, 255, 255, (int)(255 * cv_01(L * 1.6f))));
  if (full > 0) draw_cover_round(wt, x, y, w, h, r, RGBA(255, 255, 255, (int)(255 * full)));
  round_exp = 3.5f;
  const int at = ew_at(k);
  if (at >= 0 && ew_far(at) > 0 && L < 0.5f) ep_bar_to(key_of(PK(34), show_key(k) & 4095, 1), x + 8, y + h - 9, w - 16, ew_far(at));
  if (chosen && cp->comics && !page_behind) { const float pw = floorf(h * 2 / 3); ep_from = on_screen(x + w - pw, y, pw, h); ep_from_at = drawn_no; ep_from_soft = 0; fly_card(&bfly, show_key(k), x + w - pw, y, pw, h); }
  if (L >= 0.5f) ep_card_words(k, x, y, w, h, L, chosen);
}
#define EPC_W 156 // (its name's, on a card: under half of its width and a quarter of its height, at its left foot, the picture clear beside it)
#define EPC_H 50
static void ep_card_words(int k, float x, float y, float w, float h, float L, int chosen) { // (what's written on an opened one, and its buttons)
  const LvCatShow *s = &cat_.l[k];
  const int at = ew_at(k);
  const float a = cv_part(L, 0.5f, 1);
  GROUP(-14 * (1 - a), 0, 1, 0, 0, a);
  const int score = cat_score(k);
  const float bx = x + w - 34, b2 = y + h - 34, b1 = b2 - 52;
  const char *title = cat_title(k);
  short e[2]; const int n = in_lines(TITLE, title, 17, 220, 2, e); // (two lines if it needs them)
  char l[200], f[64];
  // (its own logo, or its name lettered in its style, as the banner and its page have it: asked for before the card's open, ep_names_near; plain letters till it's here)
  Named nm = {1, 0, 0, 0};
  {
    static Spring fit; static unsigned of; // (it's made as large as its page has it)
    const float lx = x + 16, ly = y + h - 52;
    const unsigned key = show_key(k);
    if (of != key) { of = key; fit = (Spring){(float)EPC_W / (EPM_W - 2 * EPG_RIM), 0}; }
    GROUP(0, 0, fit.x, lx, ly, 1);
    nm = ep_name(k, lx, ly, EP_MARK, chosen && !page_behind ? 1 : 0);
    if (nm.wide > 0 && nm.high > 0) fit.x = fminf(1, fminf(EPC_W / nm.wide, EPC_H / nm.high));
  }
  {
  GROUP(0, 0, 1, 0, 0, nm.left);
  if (nm.left <= 0) {}
  else if (n == 2) { snprintf(l, sizeof l, "%.*s", e[0], title); bold(x + 16, y + h - 75, TEXT, 17, l, 224); bold(x + 16, y + h - 55, TEXT, 17, title + e[0] + 1, 224); }
  else bold(x + 16, y + h - 57, TEXT, 17, title, 224);
  }
  ep_facts(s, f, sizeof f);
  if (at >= 0) ew_words(at, l, sizeof l); else snprintf(l, sizeof l, "%s", f);
  text_fit(x + 16, y + h - 34, TEXT, 14, l, (int)w - 84);
  { const float sc = follow_from(key_of(PK(34), show_key(k) & 4095, 5), score > 0, score > 0, 0.25f);
    int sw = 0;
    if (score > 0) { snprintf(l, sizeof l, "\u2605 %d%%", score); sw = text_w(14, l) + 8; text(x + 16, y + h - 14, with_alpha(mix_col(ACC, TEXT, 0.45f), (int)(255 * cv_01(sc))), 14, l); }
    GROUP(sw * (sc - 1), 0, 1, 0, 0, 1);
    text_fit(x + 16 + sw, y + h - 14, DIM, 14, s->genres, (int)w - 84 - sw); }
  const int fav = ep_is_fav(s->slug);
  { const float sc = sink(key_of(PK(28), 8, 1), touch_disc(bx, b1, 21)); ring_btn(bx, b1, 21, NULL, 0, sc); GROUP(0, 0, sc, bx, b1, 1); ep_heart(key_of(PK(34), show_key(k) & 4095, 4), bx, b1, 0.84f, fav); }
  ring_btn(bx, b2, 21, "save", TEXT, sink(key_of(PK(28), 9, 1), touch_disc(bx, b2, 21)));
  if (!chosen) return;
  if (ep_tap(bx - 24, b1 - 24, 48, 48)) { in.tap = 0; ep_ask(DO_FAV, k); }
  else if (ep_tap(bx - 24, b2 - 24, 48, 48)) { in.tap = 0; ep_ask(DO_OFF, k); }
}
// ...and in a section, where there's no room to open: upright still, only larger, the few things that matter at its foot
static void ep_tall_words(int k, float x, float y, float w, float h, float a);
static void ep_card_tall(int k, float x, float y, float w, float h, float L) {
  if (!cp->comics && !page_behind && ep_spot_put(SPOT_TALL, show_key(k), 1, x, y, w, h)) { rrect_round(x, y, w, h, EP_R, RGBA(255, 255, 255, 10)); return; }
  EPic *p = ep_pic(k, EP_POSTER, EP_POSTER, 0, 1), *g = ep_pic(k, EP_TALL, EP_TALL, 0, 2);
  vita2d_texture *t = epic_tex(p), *gt = epic_tex(g);
  const float full = gt ? cv_01(L * 1.5f) * epic_in(g) : 0, a = cv_part(L, 0.4f, 1);
  round_exp = 2;
  rrect_round(x - 3 * L, y + 8 * L, w + 6 * L, h, 16, RGBA(0, 0, 0, (int)(110 * cv_01(L))));
  if (t) ep_pages(x, y, w, h, EP_R, epic_in(p));
  if (full < 1) {
    if (t) { const int c = (int)(255 * (1 - 0.35f * cv_01(L))); draw_cover_round(t, x, y, w, h, EP_R, RGBA(c, c, c, (int)(255 * epic_in(p)))); }
    else if (p && p->st != 3) skeleton(x, y, w, h, EP_R);
    else rrect_round(x, y, w, h, EP_R, SURF);
  }
  if (full > 0) draw_cover_round(gt, x, y, w, h, EP_R, RGBA(255, 255, 255, (int)(255 * full)));
  round_exp = 3.5f;
  if (cp->comics && !page_behind) { ep_from = on_screen(x, y, w, h); ep_from_at = drawn_no; ep_from_soft = 0; fly_card(&bfly, show_key(k), x, y, w, h); }
  if (a > 0) ep_tall_words(k, x, y, w, h, a);
}
static void ep_tall_words(int k, float x, float y, float w, float h, float a) {
  const LvCatShow *s = &cat_.l[k];
  GROUP(0, 12 * (1 - a), 1, 0, 0, a);
  // its name, running out into the dark at the right
  const char *nm = cat_title(k);
  const float ty = y + h - 66, tw = w - 22;
  if (title_w(17, nm) <= tw) title(x + 11, ty, TEXT, 17, nm);
  else for (int i = 0; i < 5; i++) {
    const float x0 = i ? x + 11 + tw - 60 + i * 12 : x + 11, x1 = x + 11 + tw - 48 + i * 12;
    CLIP((int)x0, (int)(ty - 20), (int)x1, (int)(ty + 8));
    title(x + 11, ty, with_alpha(TEXT, 255 - 48 * i), 17, nm);
  }
  const float by = y + h - 30, fx = x + w - 66, sx = x + w - 26;
  { const int score = cat_score(k); char l[16]; if (score > 0) { snprintf(l, sizeof l, "\u2605 %d%%", score); text(x + 11, by + 5, mix_col(ACC, TEXT, 0.45f), 14, l); } }
  { const float sc = sink(key_of(PK(28), 18, 1), touch_disc(fx, by, 16)); ring_btn(fx, by, 16, NULL, 0, sc); GROUP(0, 0, sc, fx, by, 1); ep_heart(key_of(PK(34), show_key(k) & 4095, 4), fx, by, 0.64f, ep_is_fav(s->slug)); }
  ring_btn(sx, by, 16, "save", TEXT, sink(key_of(PK(28), 19, 1), touch_disc(sx, by, 16)));
  if (ep_tap(fx - 20, by - 22, 40, 44)) { in.tap = 0; ep_ask(DO_FAV, k); }
  else if (ep_tap(sx - 20, by - 22, 40, 44)) { in.tap = 0; ep_ask(DO_OFF, k); }
}
// (its frame: it opens and closes with the card, so the two never come apart)
static void ep_card_ring(float x, float y, float w, float h, float L) {
  if (touch_mode || ring_off || L <= 0.02f) return;
  const float a = cv_01(L), br = 0.5f + 0.5f * wave(0.1f, 0);
  ring_r(x - 6, y - 6, w + 12, h + 12, EP_R + 6, 0, with_alpha(ACC, (int)((60 + 50 * br) * a)));
  ring_r(x - 3, y - 3, w + 6, h + 6, EP_R + 3, 0, with_alpha(ACC, (int)(255 * a)));
}
// (held still on one: what can be done with it)
static int ep_held(float x, float y, float w, float h) {
  const int mine = in.down_x >= x && in.down_x < x + w && in.down_y >= y && in.down_y < y + h && in.down_y > ep_top() && in.down_y < H - BAR;
  charge_at(mine);
  if (!mine || !in.touching || in.moved || !just(in.down_frame, 24)) return 0;
  charge_end(); touch_used(); in.moved = 1;
  return 1;
}

// ---------- the rows ----------
#define ER_AT 30
static float er_w(const ERow *r) { return r->code == SEC_HOME ? 312 : EPO_W; }
static float er_gap(const ERow *r) { return r->code == SEC_HOME ? 20 : 12; }
static float er_h(const ERow *r, float room) { return r->code == SEC_HOME ? 234 : 202 + (EPW_H - EPO_H) * room; }
static int er_places(const ERow *r) { return r->n + r->more; }
static float er_along(const ERow *r, int k, int open) { // (how far along, for its k-th place to be in the middle)
  const float w = er_w(r), g = er_gap(r), wide = r->code != SEC_HOME && open && k < r->n ? EPW_W : w, all = er_places(r) * (w + g) - g + (wide - w), room = W - 2 * ER_AT;
  return fmaxf(0, fminf(k * (w + g) - (room - wide) / 2, all - room));
}
static float ep_rows_y(void) { return cm_plain ? 144 : 352; } // (where they begin, under the sections; plain: with no banner over them)
static float er_y(int r, int open) { float y = ep_rows_y(); for (int k = 0; k < r; k++) y += er_h(&ep_rows[k], open ? 0 : ep_rows[k].room.x); return y; }
static int ep_lock, ep_held_row = -1; // (a touch: across, 1, or down, 2; the row it moves)
static uintptr_t er_key(const ERow *r, int k) { return r->code == SEC_HOME ? addr_key(ew_slug(r->l[k])) ^ 0x5A5A5A5Au : show_key(r->l[k]) + (unsigned)(r->code + 1) * 0x9E3779B1u; }
static int epl_flies(const char *slug, int ep, int from) { // (its picture's in the full view, or on its way there or back)
  return wfly.phase && wv_back == S_VIDEOS && epl_is(wv) && epl->from == from && !strcmp(epl->w[wv].slug, slug) && (ep < 0 || epl->w[wv].ep == ep);
}
// (what's under a picture till it's in: a light passing over while it's on its way; one that can't be had is a plain
//  shape, and the page comes to rest)
static void epic_under(EPic *e, float x, float y, float w, float h, float r) {
  if (epic_tex(e) ? epic_in(e) < 1 : e && e->st != 3) skeleton(x, y, w, h, r);
  else if (!epic_tex(e)) rrect_round(x, y, w, h, r, SURF);
}
// The picture of one being watched: hstream.moe's still of that episode where its own site has none, or only a poster; else its own; else the show's
static int watch_place(const Watch *w) { // (in the catalogue, which is long: looked up once)
  static struct { unsigned key, ver; int k; } at[32];
  const unsigned key = slug_key(w->slug);
  typeof(at[0]) *p = &at[key & 31];
  if (p->key != key || p->ver != cat_ver + 1) { p->key = key; p->ver = cat_ver + 1; p->k = cat_slug(w->slug); }
  return p->k;
}
// (the best that's here; the next best is asked for once a better one is long in coming, and makes room for it when it does. *under: what
//  was there till then, for it to come up over)
static EPic *watch_still_on(const Watch *w, int size, int ask, EPic **under) {
  const int k = watch_place(w);
  const char *u = strncmp(w->still, LV_HSTREAM, sizeof LV_HSTREAM - 1) && (!w->still[0] || lv_still_worth(w->site) < 2) ? cat_still(k, w->ep) : NULL;
  EPic *e = u ? epic(u, size, 0, ask) : NULL;
  if (epic_tex(e) && epic_in(e) >= 1) return e;
  EPic *own = w->still[0] ? epic(w->still, size, 0, !e || e->st == 3 || epic_late(e, 150) ? ask : 0) : NULL;
  if (own && epic_tex(own) && epic_in(own) >= 1 && !epic_tex(e)) return own;
  EPic *const it[] = {e, own, ep_wide(k, w->poster, size, (!e || e->st == 3 || epic_late(e, 150)) && (!own || own->st == 3 || epic_late(own, 150)) ? ask : 0)};
  EPic *here = NULL, *comes = NULL;
  for (int i = 0; i < 3; i++) {
    if (!it[i] || it[i]->st == 3) continue;
    if (!epic_tex(it[i])) { if (!comes) comes = it[i]; continue; }
    if (!here) { here = it[i]; if (epic_in(here) >= 1) break; } else { it[i]->used = drawn_no; if (under) *under = it[i]; break; }
  }
  return here ? here : comes;
}
static EPic *watch_still(const Watch *w, int size, int ask) { return watch_still_on(w, size, ask, NULL); }
static EPic *watch_pic(int k, int ask, EPic **under) {
  if (cp->comics) return ep_wide(cat_slug(cm_read_slug(k)), cm_read_poster(k), EP_CONT, ask);
  return watch_still_on(&watch[k], EP_CONT, ask, under);
}
static void er_watch(ERow *r, int ri, int k, float x, float y, const CardAt *go, int on) {
  const int w = r->l[k];
  const char *slug = ew_slug(w);
  const float L = spring(&r->lift[k], on, 0.3f, 0.8f, 0.004f), cw = 312, ch = 158;
  if (!cp->comics && epl_flies(slug, -1, 1) && fly_card(&wfly, wfly.id, x + go->dx, y + go->dy, cw, ch)) return;
  GROUP(go->dx, go->dy - 2 * L, go->sc * sink(key_of(PK(29), ri, k), touch_on(x, y, cw, ch)), x + cw / 2, y + ch / 2, go->a);
  EPic *was = NULL, *e = watch_pic(w, on ? 2 : 1, &was);
  vita2d_texture *t = epic_tex(e), *wt = epic_tex(was);
  round_exp = 2;
  if (wt) draw_cover_round(wt, x, y, cw, ch, 18, RGBA(255, 255, 255, 255)); else epic_under(e, x, y, cw, ch, 18);
  if (t) draw_cover_round(t, x, y, cw, ch, 18, RGBA(255, 255, 255, (int)(255 * epic_in(e))));
  round_exp = 3.5f;
  char l[96];
  enum { CO_W = 92, CO_H = 138 }; // (a comic's cover, whole and sharp, on what's made of it)
  const float tx = cp->comics ? x + 10 + CO_W + 16 : x + 18, tw = x + cw - 18 - tx;
  if (cp->comics) {
    const int s = cat_slug(slug);
    EPic *p;
    if (s >= 0) p = ep_pic(s, EP_POSTER, EP_POSTER, 0, on ? 2 : 1);
    else { char u[300]; const LvCatShow own = {.poster = (char *)ew_poster(w)}; ep_poster(&own, EP_POSTER, u, sizeof u); p = epic(u, EP_POSTER, 0, on ? 2 : 1); }
    vita2d_texture *c = epic_tex(p);
    const float px = x + 10, py = y + 10;
    round_exp = 2;
    rrect_round(x, y, cw, ch, 18, RGBA(8, 6, 10, 120));
    rrect_round(px - 2, py + 4, CO_W + 4, CO_H, EP_R + 1, RGBA(0, 0, 0, 90));
    if (!c || epic_in(p) < 1) skeleton(px, py, CO_W, CO_H, EP_R);
    if (c) draw_cover_round(c, px, py, CO_W, CO_H, EP_R, RGBA(255, 255, 255, (int)(255 * epic_in(p))));
    round_exp = 3.5f;
  }
  if (!cp->comics && watch[w].eps <= 1 && watch[w].dur > watch[w].secs) left_words(watch[w].secs, watch[w].dur, l, sizeof l); // (the only one there is)
  else ew_words(w, l, sizeof l);
  if (cp->comics) { // (its name in two lines, if it needs them, over how far it's been read)
    const char *nm = ew_title(w);
    short b[2]; char one[160];
    const int n = in_lines(TITLE, nm, 18, (int)tw, 2, b);
    text_fit(tx, y + ch - 20, DIM, 14, l, (int)tw);
    if (n == 2) { snprintf(one, sizeof one, "%.*s", b[0], nm); bold(tx, y + ch - 68, TEXT, 18, one, (int)tw); bold(tx, y + ch - 45, TEXT, 18, nm + b[0] + 1, (int)tw); }
    else bold(tx, y + ch - 45, TEXT, 18, nm, (int)tw);
  } else {
    text_fit(tx, y + ch - 39, TEXT, 14, l, (int)tw);
    bold(tx, y + ch - 16, TEXT, 19, ew_title(w), (int)tw);
  }
  if (on) { ep_ring = (typeof(ep_ring)){x, y - 2 * L, cw, ch, 18, 1}; }
  ep_bar_to(key_of(PK(34), slug_key(slug) & 4095, 2), x + 18, y + ch + 14, cw - 36, ew_far(w));
  const int tapped = ep_tap(x, y, cw, ch);
  if (cp->comics && !page_behind && (on || tapped)) { ep_from = on_screen(x + 10, y + 10, CO_W, CO_H); ep_from_at = drawn_no; ep_from_soft = 0; } // (its cover sets off from there)
  if (ep_held(x, y, cw, ch)) { ep_zone = EZ_ROWS; ep_row = ri; r->col = k; ep_ask(DO_WMENU, r->l[k]); }
  else if (tapped) { ep_zone = EZ_ROWS; ep_row = ri; r->col = k; in.tap = 0; ep_ask(DO_WATCH, r->l[k]); }
}
static short ep_later[56]; static int nep_later; // (out of sight still: their posters asked for after those in sight, the nearest first. They take a third of what the tray holds)
static void later_put(int k) { if (nep_later < COUNT(ep_later)) ep_later[nep_later++] = (short)k; }
static void er_later(int ri) { // (a row's, those that'll be in sight of it)
  if (ri < 0 || ri >= nep_rows || ep_rows[ri].code == SEC_HOME) return;
  const ERow *r = &ep_rows[ri];
  for (int k = r->x > 0 ? (int)(r->x / (EPO_W + 12)) : 0, n = 0; n < 9 && k < r->n; k++, n++) later_put(r->l[k]);
}
static float er_head(const ERow *r, float y, int mine) { // (its name, and that there's more of it. Where that ends)
  const float lit = on_off(key_of(PK(29), 200 + r->code, 1), mine), he = section_head(ER_AT, y + 22, sec_icon(r->code), sec_name(r->code), -1);
  if (r->more) icon_sc("chev_r", he + 14 + 2 * lit, y + 15, 0.66f, mix_col(FAINT, TEXT, lit));
  return he;
}
static void er_draw(int ri, float y, int lock) {
  ERow *r = &ep_rows[ri];
  const int home = r->code == SEC_HOME, mine = ep_zone == EZ_ROWS && ri == ep_row, places = er_places(r), open = mine && ep_open && r->col < r->n;
  const float cw = er_w(r), ch = home ? 158 : EPO_H, gap = er_gap(r), cy = y + 36 + (home ? 0 : (EPW_H - EPO_H) / 2 * r->room.x);
  // its name, and a way to all of it
  if (r->off.x > 0 && now_at() - r->off_at > 30) r->off = (Spring){0, 0}; // (it was out of sight as the rows changed: scrolled to later, it's in its place)
  const float off = spring(&r->off, 0, 0.25f, 1, 0.0015f);
  GROUP(0, r->from * off, 1, 0, 0, r->from == 40 ? 1 - cv_01(off) : 1);
  const float he = er_head(r, y, mine);
  if (r->more && ep_tap(ER_AT, y - 4, he + 28 - ER_AT, 34)) { in.tap = 0; ep_ask(DO_SEC, r->code); }
  // along: by a finger, on by itself, or after the chosen one
  const int held = in.touching && ep_lock == 1 && in.down_y > y + 28 && in.down_y < y + er_h(r, r->room.x) && in.down_y > ep_top() && in.down_y < H - BAR;
  const float hi = fmaxf(0, places * (cw + gap) - gap - (W - 2 * ER_AT) + (r->col < r->n ? (EPW_W - EPO_W) * r->lift[r->col].x * !home : 0));
  if (held) { scroll_drag(&r->x, -in.drag_dx, hi); r->vx = 0; r->free_x = 1; ep_held_row = ri; ep_free = 1; }
  else if (ep_held_row == ri) { ep_held_row = -1; if (in.flicked && lock == 1) r->vx = -in.fvx * 1.4f; }
  if (!held && r->free_x) scroll_run(&r->x, &r->vx, hi);
  else if (!held) { r->xs.x = r->x; r->x = spring(&r->xs, er_along(r, r->col, open), 0.26f, 1, 0.1f); }
  if (!page_behind) spring(&r->room, open && !home, 0.27f, 1, 0.003f);
  const float at = floorf(r->x + 0.5f);
  SCROLLED(at - r->x, 0);
  // (the cards hang on the one under the finger: those further off come after it, and close up again as it slows)
  if (held) r->grip = (in.tx - ER_AT + at) / (cw + gap);
  { const float to = held || r->free_x ? fmaxf(-3, fminf(3, (held ? -in.drag_dx : r->vx) * 0.11f)) : 0; if (r->pull != to) glide(&r->pull, to, held ? 0.3f : 0.16f, 0.02f); }
  edge_light(r->x < 0 ? r->x : r->x > hi ? r->x - hi : 0, 0, cy, W, ch, 0);
  float x = ER_AT - at;
  int moving = (r->room.x > 0 && r->room.x < 1) || r->pull != 0;
  for (int k = 0; k < r->n; k++) {
    const int on = open && k == r->col;
    if (home) {
      if (x > -cw - 8 && x < W + 8) { CardAt go; card_here(&ep_cards, er_key(r, k), x, cy, cw, ch, epic_pic(watch_pic(r->l[k], 0, NULL)), 0, &go); go.dx += r->pull * fminf(6, fabsf(k + 0.5f - r->grip)); er_watch(r, ri, k, x, cy, &go, mine && k == r->col && !ep_free); }
      x += cw + gap;
      continue;
    }
    const float L = page_behind ? r->lift[k].x : spring(&r->lift[k], on, 0.27f, 0.9f, 0.003f), w = floorf(cw + (EPW_W - EPO_W) * L + 0.5f), h = floorf(ch + (EPW_H - EPO_H) * L + 0.5f), Y = floorf(cy - (EPW_H - EPO_H) / 2 * L + 0.5f);
    moving |= L > 0 && L < 1;
    if (x + w > -8 && x < W + 8) {
      CardAt go;
      card_here(&ep_cards, er_key(r, k), x, Y, w, h, epic_pic(ep_pic(r->l[k], EP_POSTER, EP_POSTER, 0, 0)), 0, &go);
      GROUP(go.dx + r->pull * fminf(6, fabsf(k + 0.5f - r->grip)), go.dy, go.sc * (L < 0.5f ? sink(key_of(PK(29), ri, k), touch_on(x, Y, w, h)) : 1), x + w / 2, Y + h / 2, go.a);
      SOFT(moving);
      ep_card(r->l[k], x, Y, w, h, L, on, 0);
      touch_film(key_of(PK(29), 100 + ri, k), L < 0.5f && touch_on(x, Y, w, h) && in.down_y > ep_top() && in.down_y < H - BAR, x, Y, w, h, EP_R);
      ep_card_ring(x, Y, w, h, L);
      if (ep_held(x, Y, w, h)) { ep_zone = EZ_ROWS; ep_row = ri; r->col = k; ep_ask(DO_MENU, r->l[k]); }
      else if (ep_tap(x, Y, w, h)) { // (a tap opens it, where it is; another, its page)
        in.tap = 0;
        if (on) ep_ask(DO_SHOW, r->l[k]);
        else { ep_zone = EZ_ROWS; ep_row = ri; r->col = k; ep_open = 1; r->free_x = 0; ep_free = 0; sfx(SFX_TICK); }
      }
    } else if (x < W + 340 && x + w > -240) later_put(r->l[k]);
    x += w + gap;
  }
  for (int k = 0; r->wait && k < 8; k++, x += cw + gap) { GROUP(0, 0, 1, 0, 0, 1 - k * 0.1f); skeleton(x, cy, cw, ch, EP_R); } // (on its way)
  if (r->more && x < W + 8 && x > -cw - 8) { // the last tile: all of them
    const int on = mine && ep_open && r->col == r->n;
    const float lt = on_off(key_of(PK(29), 200 + r->code, 2), on);
    GROUP(0, 0, sink(key_of(PK(29), ri, 90), touch_on(x, cy, cw, ch)), x + cw / 2, cy + ch / 2, 1);
    rrect_round(x, cy, cw, ch, EP_R, mix_col(mix_col(SURF, TEXT, 0.10f), ACC, 0.35f * lt));
    rrect_round(x + 1, cy + 1, cw - 2, ch - 2, EP_R - 1, mix_col(SURF, mix_col(SURF2, ACC, 0.22f), lt));
    circle(x + cw / 2, cy + 58, 21, mix_col(mix_col(SURF2, TEXT, 0.06f), ACC, lt));
    icon_sc("chev_r", x + cw / 2 + 1 + 3 * lt, cy + 58, 0.85f, mix_col(TEXT, RGBA(20, 12, 16, 255), lt));
    text_center(x + cw / 2, cy + 108, TEXT, 15, "See all");
    if (on) ep_ring = (typeof(ep_ring)){x, cy, cw, ch, EP_R, 1};
    if (ep_tap(x, cy, cw, ch)) { in.tap = 0; ep_zone = EZ_ROWS; ep_row = ri; r->col = r->n; ep_ask(DO_SEC, r->code); }
  }
}
// ---------- a section: its shows, eight across; the chosen one opens over those beside it ----------
#define EG_COLS 8
#define EG_X 38
#define EG_ROW 168
static float eg_top(void) { return ep_rows_y() + 26; }
static int eg_wait(void) { return cp->comics && cm_state(ep_sec) == 1 ? nep_grid ? EG_COLS : 3 * EG_COLS : 0; } // (how many more are on their way, as far as is shown)
static int eg_rows(void) { return (nep_grid + eg_wait() + EG_COLS - 1) / EG_COLS; }
static void eg_draw(float at) {
  if (cp->comics) { // (its next page, some way before its end)
    if (!page_behind && (!nep_grid || (cm_more(ep_sec) && at + H > eg_top() + (eg_rows() - 5) * EG_ROW))) cm_want(ep_sec, 1);
    for (int k = nep_grid, n = nep_grid + eg_wait(); k < n; k++) {
      const float y = eg_top() + k / EG_COLS * EG_ROW - at;
      if (y > H) break;
      if (y + EPO_H > 0) skeleton(EG_X + k % EG_COLS * (EPO_W + 12), y, EPO_W, EPO_H, EP_R);
    }
  }
  const int first = (int)((at + ep_top() - eg_top()) / EG_ROW) - 1;
  int over = -1; float ox = 0, oy = 0; Card *oc = NULL; CardAt og = {0};
  for (int k = first < 0 ? 0 : first * EG_COLS; k < nep_grid; k++) {
    const float x = EG_X + k % EG_COLS * (EPO_W + 12), y = eg_top() + k / EG_COLS * EG_ROW - at;
    if (y > H + 5 * EG_ROW) break;
    if (y > H + 8) { later_put(ep_grid[k]); continue; }
    const int on = ep_zone == EZ_ROWS && ep_open && k == ep_grid_sel;
    CardAt go;
    Card *c = card_here(&ep_cards, show_key(ep_grid[k]), x, y, EPO_W, EPO_H, epic_pic(ep_pic(ep_grid[k], EP_POSTER, EP_POSTER, 0, 0)), 0, &go);
    if (!page_behind) spring(&c->lift, on, 0.27f, 0.9f, 0.003f);
    if (on) { over = k; ox = x; oy = y; oc = c; og = go; continue; } // (drawn last, over the others)
    const float L = c->lift.x;
    if (y + EPO_H < -8 && L <= 0) continue;
    const float w = EPO_W + (EPT_W - EPO_W) * L * 0.6f, h = EPO_H + (EPT_H - EPO_H) * L * 0.6f; // (the one left: soon small again)
    GROUP(go.dx, go.dy, go.sc * sink(key_of(PK(29), 40, k & 1023), touch_on(x, y, EPO_W, EPO_H)), x + EPO_W / 2, y + EPO_H / 2, go.a);
    if (!(ep_flight.on && !page_behind && ep_spot_put(SPOT_TALL, show_key(ep_grid[k]), 0, x + (EPO_W - w) / 2, y + (EPO_H - h) / 2, w, h))) ep_card(ep_grid[k], x + (EPO_W - w) / 2, y + (EPO_H - h) / 2, w, h, 0, 0, 0);
    touch_film(key_of(PK(29), 41, k & 1023), touch_on(x, y, EPO_W, EPO_H), x, y, EPO_W, EPO_H, EP_R);
    if (ep_held(x, y, EPO_W, EPO_H)) { ep_zone = EZ_ROWS; ep_grid_sel = k; ep_ask(DO_MENU, ep_grid[k]); }
  }
  if (over >= 0) {
    const float L = oc->lift.x, cx = fmaxf(12 + EPT_W / 2, fminf(W - 12 - EPT_W / 2, ox + EPO_W / 2)), mx = cv_mix(ox + EPO_W / 2, cx, L), w = floorf(EPO_W + (EPT_W - EPO_W) * L + 0.5f), h = floorf(EPO_H + (EPT_H - EPO_H) * L + 0.5f);
    const float x = floorf(mx - w / 2 + 0.5f), y = floorf(oy + EPO_H / 2 - h / 2 + 0.5f);
    GROUP(og.dx, og.dy, og.sc, x + w / 2, y + h / 2, og.a);
    SOFT(L < 1);
    ep_card_tall(ep_grid[over], x, y, w, h, L);
    ep_card_ring(x, y, w, h, L);
    if (ep_held(x, y, w, h)) ep_ask(DO_MENU, ep_grid[over]);
    else if (ep_tap(x, y, w, h)) { in.tap = 0; ep_ask(DO_SHOW, ep_grid[over]); }
  }
  for (int k = first < 0 ? 0 : first * EG_COLS; k < nep_grid && in.tap; k++) { // (the others, under it)
    const float x = EG_X + k % EG_COLS * (EPO_W + 12), y = eg_top() + k / EG_COLS * EG_ROW - at;
    if (y > H) break;
    if (ep_tap(x, y, EPO_W, EPO_H)) { in.tap = 0; ep_zone = EZ_ROWS; ep_grid_sel = k; ep_open = 1; ep_free = 0; sfx(SFX_TICK); }
  }
}

// ---------- a show's page: what it is at the left, its episodes at the right ----------
#define SP_X 344
#define SP_W 592
#define SP_ROW 162
#define SP_Y 70
enum { SB_PLAY, SB_FAV, SB_OFF, SB_WHERE, SB_MORE };
static struct {
  int jav; // (a JAV film: srcs_at)
  int on, k, eps, n, sel, foc, btn, all, play, off, free; // (k: its place in the catalogue, or -1; eps: how many the catalogue has; n: how many are listed; foc: 1 the buttons at the left; all: every source is asked; play: the episode to begin once it's found, off: to be kept offline)
  int quick, hunt; // (quick: only the small window that looks for the one to play, ep_play.c; hunt: the episode the other sources are asked for, one after another till one has it)
  int busy, missing, news;     // (the source being asked, or -1; an episode's not found yet; what was known when that was worked out)
  unsigned key, at, sel_at;
  int grown; unsigned grown_at; // (the episodes from this one on turned up later, and when)
  int less, less_e, less_big, sel_was; unsigned less_at; // (sp_less: what it said last, of which episode; it's 1080p at the first; since when it's been at it)
  Spring u; float y, v; Glide g;
  char slug[160], title[200], poster[200], name[200], alt[320], sub[96], genres[96], story[440];
  signed char pick[EPL_MAX + 1]; // (a source chosen for an episode, + 1)
  signed char src[EPL_MAX + 1], ix[EPL_MAX + 1]; // (the source each episode's to come from, + 1, and which of its posts)
  signed char still[EPL_MAX + 1], stix[EPL_MAX + 1], stay[EPL_MAX + 1]; // (the source with the best picture of it, + 1, and which of its posts; which of sp_still's it has been shown with, + 1)
  int seek, seeks, sought; // (better pictures may come; how many sources have been asked for those alone; that's over)
  signed char same[EPL_MAX + 1], shot[EPL_MAX + 1]; // (what it's shown with is another episode's picture too; one out of its video: 1 asked for, 2 there, 3 not to be had)
  signed char dull[ES_MAX]; int nohad, nocat, shot_gen; // (sources that have the same picture for several; those of the last time, or hstream.moe's, are such ones; as of when it was asked for)
  struct { short at, from; unsigned key, from_key; } pic[EPL_MAX + 1]; // (what it's drawn with, as epics' place + 1, and what it was before: that stays under it till it's here)
} sp;
static char *sp_had; // (the stills it had the last time: its line of episode_stills.tsv)
static int ew_on, ew_sel; static unsigned ew_seen; // (the window with an episode's sources; the one with their order: es_on)
static int es_on, es_sel; static float es_scroll;
static int eq_on, eq_kind, eq_sel; static char eq_slug[260]; // (the menu of a card: 1 a show's, 2 of one being watched)
static int ec_on; // (the categories: see draw_ep_cats)
static unsigned ep_win_up; // (when a window of this page was last drawn)
static int ep_window(void) { return debrid_shown() || ew_on || es_on || eq_on || ec_on || sp.quick; }
static void sq_open(int k, const Watch *w, int ep, int off); static void sq_missed(void); static int sq_found(void); static void sq_behind(void); static void draw_ep_quick(void); // (ep_play.c)
static Watch *sp_watch(void) { const int w = watch_of(sp.slug); return w >= 0 ? &watch[w] : NULL; }
// Which source has each episode: the first that does, in their order (those that are off, if they've been asked, after those that are on),
// but one of 1080p only when none has it smaller, then a torrent that Debrid's service would have to fetch first, then a file that's gone. One that's dubbed: never, but chosen by hand
static const LvPost *sp_post(int e);
static int sp_late(int e) { const LvPost *p = sp_post(e); return p && (p->ready < 0 || p->sized == 3) && !sp.pick[e]; }
static void sp_sort(void) {
  Found *f = ef_of(sp.key);
  int n = sp.eps;
  signed char big[ES_MAX];
  memset(sp.src, 0, sizeof sp.src); memset(sp.still, 0, sizeof sp.still);
  for (int id = 0; id < ES_MAX; id++) big[id] = (signed char)ef_big(&f->at[id]);
  for (int rank = LV_EP_GOOD; rank <= LV_EP_GONE; rank++) for (int pass = 0; pass < 2; pass++) for (int k = 0; k < srcs_n(sp.jav); k++) {
    const int id = srcs_at(sp.jav, k); const FoundAt *a = &f->at[id];
    if (srcs_on(sp.jav, id) == pass || a->st != FS_GOT || es_locked(id)) continue;
    for (int i = 0; i < a->n && i < 127; i++) {
      const int e = a->ep[i];
      if (e < 1 || e > EPL_MAX) continue;
      if (!pass && e > n) n = e;
      if (lv_episode_rank(&a->p[i], big[id]) != rank) continue;
      if (!sp.src[e]) { sp.src[e] = (signed char)(id + 1); sp.ix[e] = (signed char)i; }
    }
  }
  for (int e = 1; e <= EPL_MAX; e++) if (sp.pick[e]) { // (one chosen for it goes before them all)
    const FoundAt *a = &f->at[sp.pick[e] - 1];
    for (int i = 0; a->st == FS_GOT && i < a->n && i < 127; i++) if (a->ep[i] == e) { sp.src[e] = sp.pick[e]; sp.ix[e] = (signed char)i; }
  }
  n = n < 1 ? 1 : n > EPL_MAX ? EPL_MAX : n;
  if (n > sp.n && now_at() - sp.at > 30) { sp.grown = sp.n; sp.grown_at = now_at(); }
  sp.n = n;
  sp.missing = 0;
  for (int e = 1; e <= sp.n; e++) sp.missing += !sp.src[e] || sp_late(e); // (another may have it to play at once)
  signed char best[EPL_MAX + 1] = {0}; // (whose picture of each is the best: a real still before a small one before a poster; among equals its own source's)
  for (int k = 0; k < srcs_n(sp.jav); k++) {
    const int id = srcs_at(sp.jav, k), worth = 2 * (sp.dull[id] ? 0 : lv_still_worth(es_name(id))) + 1; const FoundAt *a = &f->at[id];
    for (int i = 0; a->st == FS_GOT && i < a->n && i < 127; i++) {
      const int e = a->ep[i], w = e >= 1 && e <= sp.n ? worth + (sp.src[e] == id + 1) : 0;
      if (w > best[e < 1 || e > sp.n ? 0 : e] && a->p[i].preview && !strncmp(a->p[i].preview, "http", 4)) { best[e] = (signed char)w; sp.still[e] = (signed char)(id + 1); sp.stix[e] = (signed char)i; }
    }
  }
}
static const LvPost *sp_post(int e) { return e >= 1 && e <= sp.n && sp.src[e] ? &ef_of(sp.key)->at[sp.src[e] - 1].p[(int)sp.ix[e]] : NULL; }
static int sp_worth(int e) { return sp.still[e] ? sp.dull[sp.still[e] - 1] ? 0 : lv_still_worth(es_name(sp.still[e] - 1)) : -1; } // (what the sources' best picture of it is; -1: they have none)
// An episode's still, the best there is: 0 hstream.moe's of that very one (960 across, and known before any source has answered), 1 the one it had
// the last time, 2 the best of the sources', 3 one out of its own video. A poster or a small one only once there's nothing better to come
static const char *sp_still(int e, int which) {
  static char u[400], own[300];
  if (e < 1 || e > sp.n) return NULL;
  if (which == 0) return sp.nocat ? NULL : cat_still(sp.k, e);
  if (which == 3) { if (sp.shot[e] != 2) return NULL; shot_url(sp.slug, e, own, sizeof own); return own; }
  if (which == 1) return sp_had && !sp.nohad && lv_stills_get(sp_had, sp.slug, e, u, sizeof u) ? u : NULL;
  if (!sp.still[e] || (sp.seek && sp_worth(e) < 2 && !sp.same[e])) return NULL;
  return ef_of(sp.key)->at[sp.still[e] - 1].p[(int)sp.stix[e]].preview;
}
static EPic *sp_pic(int e, int ask) { // (the one that's been shown stays, whatever comes after it; one that can't be had makes room for the next)
  static const signed char ORDER[] = {0, 1, 3, 2};
  const int was = sp.stay[e] - 1;
  EPic *comes = NULL;
  for (int k = was < 0 ? 0 : -1; k < 4; k++) {
    const int which = k < 0 ? was : ORDER[k];
    if (k >= 0 && which == was) continue;
    const char *u = sp_still(e, which);
    EPic *p = u ? epic(u, EP_STILL, 0, ask) : NULL;
    if (!p || p->st == 3) continue;
    if (epic_tex(p) && (which != 2 || sp_worth(e) > 0)) sp.stay[e] = (signed char)(which + 1);
    if (epic_tex(p) || (which != 3 && !epic_late(p, 240))) return comes && !epic_tex(p) ? comes : p;
    if (!comes) comes = p; // (till it's here, the one there was)
  }
  return comes;
}
// Several episodes shown with one and the same picture (many a site has the show's poster, or its first episode's still, for all of them): that source's count for
// nothing from then on, and better ones are looked for once more
static void sp_twins(void) {
  uint64_t look[EPL_MAX + 1];
  signed char by[EPL_MAX + 1];
  int found = 0;
  if (sp.n < 2 || sp.jav || !every(15)) return;
  for (int e = 1; e <= sp.n; e++) {
    // (looked at again with each other place they come from: the next one may well have but one picture too)
    const int which = sp.stay[e] ? sp.stay[e] - 1 : 2, known = which == 2 && sp.still[e] && sp.dull[sp.still[e] - 1];
    const char *u = which == 3 || known ? NULL : sp_still(e, which);
    EPic *p = u && !is_own(u) ? epic(u, EP_STILL, 0, 0) : NULL;
    look[e] = p && epic_tex(p) ? p->look : 0; by[e] = (signed char)which;
  }
  for (int e = 1; e <= sp.n; e++) for (int g = 1; look[e] && g <= sp.n; g++) {
    if (g == e || !look[g] || lv_look_far(look[e], look[g]) > LV_LIKE) continue;
    if (by[e] == 0) sp.nocat = 1; else if (by[e] == 1) sp.nohad = 1; else if (sp.still[e]) sp.dull[sp.still[e] - 1] = 1;
    sp.same[e] = 1; sp.stay[e] = 0; found = 1;
    break;
  }
  if (found) { sp.news = -1; sp.sought = 0; }
}
static void shot_came(unsigned key, int ep, int ok) { if (sp.key == key && ep >= 1 && ep <= EPL_MAX && sp.shot[ep] == 1) sp.shot[ep] = ok ? 2 : 3; }
static int sp_gone(int e) { const EPic *p = epic(sp_still(e, 2), EP_STILL, 0, 0); return p && p->st == 3; } // (the sources' picture of it can't be had)
// One that has none of its own, once nothing better can come: taken out of its video, one after another, those in sight first
static void sp_shots(Found *f) {
  if (sp.shot_gen != ef_gen) { sp.shot_gen = ef_gen; for (int e = 1; e <= sp.n; e++) if (sp.shot[e] == 1) sp.shot[e] = 0; } // (given up: something else was wanted)
  if (sp.quick || sp.seek || sp.play || sp.less || sp.busy >= 0 || now_at() - sp.at < 60 || eco_on || !online_now() || !every(6) || lean() || mem_short(24u << 20)) return;
  for (int e = 1; e <= sp.n; e++) if (sp.shot[e] == 1) return;
  const int first = (int)(sp.y / SP_ROW) + 1;
  for (int e = first < 1 ? 1 : first; e <= sp.n && e < first + 4; e++) {
    if (sp.shot[e] || sp.stay[e] || sp_still(e, 0) || sp_still(e, 1) || (sp_worth(e) > 0 && !sp_gone(e)) || !sp.src[e] || sp_late(e)) continue;
    const LvPost *p = sp_post(e);
    if (!p || lv_post_brief(p) || !ef_want_shot(f, sp.src[e] - 1, sp.ix[e], sp.slug, e)) { if (es_debrid(sp.src[e] - 1)) sp.shot[e] = 3; continue; }
    sp.shot[e] = 1;
    return;
  }
}
static void sp_keep(void) { // (its page left, or one begun: the sources' stills it has are there at once the next time. hstream.moe's needn't be kept: their address is made of the name)
  LvStill s[16]; char u[16][400];
  int n = 0, news = 0;
  if (cp->comics || !sp.slug[0]) return;
  for (int e = 1; e <= sp.n && n < COUNT(s); e++) {
    const int st = sp.stay[e];
    const char *a = st == 3 && sp_worth(e) < 1 ? NULL : st > 1 ? sp_still(e, st - 1) : NULL;
    if (!a || strlen(a) >= sizeof u[0]) continue;
    strcpy(u[n], a); s[n].ep = e; s[n].url = u[n]; n++; news |= st >= 3;
  }
  if (news) stills_keep(sp.slug, s, n);
}
// Episodes with nothing but a poster or a small picture, or none at all: another source that's on and has real stills is asked for the show, for those alone, beside
// one that has none (it's known to have none before it has answered). One at a time and three at most. 1: better ones may come
static int sp_seek(Found *f) {
  const int t = (int)(now_at() - sp.at);
  int miss = 0;
  if (sp.quick || sp.sought || t > 900 || eco_on || !online_now()) return 0;
  for (int e = 1; e <= sp.n; e++) miss += sp_worth(e) < 2 && !sp.stay[e] && !sp_still(e, 0) && !sp_still(e, 1);
  if (!miss) return 0;
  if (sp.k >= 0 && t < 60 && !cat_told(sp.k)) return 1; // (whether hstream.moe has it isn't known yet)
  if (sp.play || (sp.busy >= 0 && lv_still_worth(es_name(sp.busy)) == 2)) return 1; // (that first)
  for (int k = 0; k < srcs_n(sp.jav); k++) {
    const int id = srcs_at(sp.jav, k); const FoundAt *a = &f->at[id];
    if (!es_tab[id].on || es_locked(id) || lv_still_worth(es_name(id)) < 2) continue;
    if (a->st == FS_ASKED) return 1;
    if (a->st != FS_NOT || sp.seeks >= 3) continue;
    ef_want(f, id, sp.title, sp.alt);
    sp.seeks += a->st == FS_ASKED;
    return 1;
  }
  sp.sought = 1;
  return 0;
}
static const char *sp_lines(const LvPost *p, char *o, size_t cap) { const int l = lv_post_lines(p); if (l >= 2160) snprintf(o, cap, "4K"); else if (l) snprintf(o, cap, "%dp", l); else o[0] = 0; return o; } // (how large its video is, "": that isn't known)
static int sp_others(void) { int n = 0; const Found *f = ef_of(sp.key); for (int k = 0; k < srcs_n(sp.jav); k++) { const int id = srcs_at(sp.jav, k); n += !srcs_on(sp.jav, id) && f->at[id].st == FS_NOT && !es_locked(id); } return n; } // (sources that are off, and haven't been asked)
static void sp_begin(int e, int off, int from) { // (all its episodes that were found, this one first shown)
  Watch *w = calloc((size_t)sp.n, sizeof *w); const LvPost *src[EPL_MAX];
  int n = 0, at = 0;
  if (!w) { sfx_nope(); say(NO_MEMORY); return; }
  sp_keep();
  for (int i = 1; i <= sp.n; i++) {
    const LvPost *p = sp_post(i);
    if (!p) continue;
    Watch *q = &w[n];
    const int site = es_site(sp.src[i] - 1);
    if (site < 0) continue;
    snprintf(q->slug, sizeof q->slug, "%s", sp.slug); snprintf(q->title, sizeof q->title, "%s", sp.name); snprintf(q->poster, sizeof q->poster, "%s", sp.poster);
    snprintf(q->site, sizeof q->site, "%s", LV_SITES[site].name);
    snprintf(q->page, sizeof q->page, "%s", p->page ? p->page : ""); snprintf(q->file, sizeof q->file, "%s", p->file ? p->file : ""); { // (its picture)
      const char *u = NULL;
      for (int k = sp.stay[i] ? -1 : 0; k < 4 && !u; k++) { u = sp_still(i, k < 0 ? sp.stay[i] - 1 : k == 2 ? 3 : k == 3 ? 2 : k); const EPic *had = u ? epic(u, EP_STILL, 0, 0) : NULL; if (had && had->st == 3) u = NULL; }
      if (!u && p->preview) u = p->preview;
      snprintf(q->still, sizeof q->still, "%s", u ? u : "");
    }
    q->ep = i; q->eps = sp.n; q->dur = p->duration;
    if (i == e) at = n;
    src[n++] = p;
  }
  sfx(SFX_SELECT);
  if (n && ep_play_list(w, src, n, at, from) && off) { if (wv_is_long()) wv_offline(); else sw_open(); }
  free(w);
}
static void sp_open(int k, const Watch *w, int play, int off) { // (a show of the catalogue's, or, k < 0, one it hasn't any more)
  PN0();
  memset(&sp, 0, sizeof sp);
  sp.on = 1; sp.k = k; sp.busy = -1; sp.news = -1; sp.play = play; sp.off = off; sp.at = sp.sel_at = now_at();
  const LvCatShow *s = k >= 0 ? &cat_.l[k] : NULL;
  snprintf(sp.slug, sizeof sp.slug, "%s", s ? s->slug : w->slug); snprintf(sp.title, sizeof sp.title, "%s", s ? s->title : w->title);
  snprintf(sp.poster, sizeof sp.poster, "%s", s ? s->poster : w->poster); snprintf(sp.genres, sizeof sp.genres, "%s", s ? s->genres : "");
  snprintf(sp.name, sizeof sp.name, "%s", sp.title);
  tidy(sp.name);
  sp.eps = s ? s->episodes : w->eps;
  if (sp.eps < 1) sp.eps = 1;
  if (sp.eps > EPL_MAX) sp.eps = EPL_MAX;
  sp.n = sp.eps;
  if (s) ep_facts(s, sp.sub, sizeof sp.sub);
  sp.key = slug_key(sp.slug); sp.grown = EPL_MAX;
  sp.jav = lv_jav_is(sp.slug);
  if (sp.jav) { snprintf(sp.alt, sizeof sp.alt, "%s", sp.slug); if (s && s->story) snprintf(sp.story, sizeof sp.story, "%s", s->story); lv_utf8_whole(sp.story); } // (its slug is what the sources are asked by: ef_ask)
  if (ef_ahead && ef_ahead != sp.key) ef_drop();
  ef_ahead = 0;
  PN("a show opened: what it is");
  free(sp_had); sp_had = lv_stills_show(stills_kept(), sp.slug);
  PN("a show opened: its stills");
  const Watch *at = sp_watch();
  sp.sel = (play ? play : at ? at->ep : 1) - 1;
  if (sp.sel >= sp.n) sp.sel = sp.n - 1;
  if (sp.sel < 0) sp.sel = 0;
  sp.y = fmaxf(0, fminf(sp.sel * SP_ROW - 120, sp.n * SP_ROW - (H - SP_Y - 16)));
  // (one that didn't answer the last time is asked again)
  Found *f = ef_of(sp.key);
  for (int i = 0; i < ES_MAX; i++) if (f->at[i].st == FS_FAILED) f->at[i].st = FS_NOT;
  // (its picture sets out from where it is on the page: the banner, or its card)
  ep_flight.on = 0; ep_flight.kind = SPOT_NO;
  if (ep_zone == EZ_HERO && !play && !off) { if (ep_spot[0].key == sp.key && drawn_no - ep_spot[0].at <= 1 && ep_y < 200) ep_flight.kind = SPOT_HERO; }
  else for (int i = SPOT_CARD; i <= SPOT_TALL; i++) if (ep_spot[i - 1].key == sp.key && drawn_no - ep_spot[i - 1].at <= 1) ep_flight.kind = i;
  ep_flight.key = sp.key; ep_flight.on = ep_flight.kind != SPOT_NO;
  PN("a show opened");
  lv_net_warm();
  sfx(SFX_OPEN);
}
static void sp_close(void) { sp_keep(); sp.on = 0; sp.play = 0; ef_stop(); sfx(SFX_BACK); }
// An episode about to be played (or chosen on its page for a moment): how large is it where it was found? 720p and less starts sooner
// over Wi-Fi and is easy for the Vita. If it's 1080p there, the other sources that are on are asked too, and the first that has it
// smaller is taken; none, or none within ten seconds: that one after all. 0: nothing to wait for, 1: its size is on its way, 2: it's
// 1080p so far, and there are others to hear from
static int sp_less(Found *f, int e) {
  if (sp.less_e != e) { sp.less_e = e; sp.less_at = 0; sp.less_big = 0; }
  const LvPost *p = e ? sp_post(e) : NULL;
  if (!p || sp.pick[e] || sp_late(e)) return 0;
  if (!sp.less_at) sp.less_at = now_at() | 1;
  const int over = now_at() - sp.less_at > 600;
  int left = 0;
  for (int k = 0; k < srcs_n(sp.jav); k++) {
    const int id = srcs_at(sp.jav, k); FoundAt *a = &f->at[id];
    if (!srcs_on(sp.jav, id) || es_locked(id)) continue;
    left |= a->st == FS_NOT || a->st == FS_ASKED;
    for (int i = 0; a->st == FS_GOT && i < a->n && i < 127; i++) {
      LvPost *q = &a->p[i];
      if (a->ep[i] != e || q->ready < 0 || (lv_post_lines(q) && q != p)) continue; // (the one that would be played is looked at whatever its size: it may be dubbed)
      if (over) { if (q->sized == 1) { q->sized = 4; ef_ver++; } } // (it's slow to come: no better than what's there)
      else if (q == p || sp.less_big) left |= ef_want_size(f, id, i);
    }
  }
  if (over) return 0;
  if (p->sized == 1) return 1;
  const int rank = lv_episode_rank(p, ef_big(&f->at[sp.src[e] - 1]));
  if (rank != LV_EP_BIG) return 0;
  sp.less_big = 1;
  return left ? 2 : 0;
}
// A frame of looking for them: the main source, then, as long as one's missing, the others that are on, each in its
// turn, three at a time at most, the next after 1.2 s without a word; asked to look everywhere, all of them at once
static int sp_brief(int e) { const Found *f = ef_of(sp.key); for (int id = 0; id < ES_MAX; id++) for (int i = 0; f->at[id].st == FS_GOT && i < f->at[id].n; i++) if (f->at[id].ep[i] == e && lv_post_brief(&f->at[id].p[i])) return 1; return 0; } // (somewhere there's a trailer of it)
static int sp_dubbed(int e) { const Found *f = ef_of(sp.key); for (int id = 0; id < ES_MAX; id++) for (int i = 0; f->at[id].st == FS_GOT && i < f->at[id].n; i++) if (f->at[id].ep[i] == e && f->at[id].p[i].dub) return 1; return 0; }
static void sp_names(const LvShow *i, const char *title, char *o, size_t cap) { const int own = strcmp(i->title, title) != 0; snprintf(o, cap, "%s%s%s", own ? i->title : "", i->alt[0] && own ? "|" : "", i->alt); } // (what else it's called)
static void sp_step(void) {
  if (page_behind) return;
  const LvShow *i = cat_info(sp.k);
  if (cat_.n && sp.k >= 0 && cat_out(sp.k)) { sp_close(); say("This show isn't shown"); return; }
  if (i && !sp.alt[0]) {
    sp_names(i, sp.title, sp.alt, sizeof sp.alt);
    if (i->title[0]) { snprintf(sp.name, sizeof sp.name, "%s", i->title); tidy(sp.name); }
    if (i->genres[0]) snprintf(sp.genres, sizeof sp.genres, "%s", i->genres);
    snprintf(sp.story, sizeof sp.story, "%s", i->story);
  }
  Found *f = ef_of(sp.key);
  const int news = ef_ver * 64 + sp.all;
  if (sp.news != news) { sp.news = news; sp_sort(); }
  sp.busy = -1;
  ef_quiet(0);
  int out = 0; // (asked, and not answered yet)
  if (sp.hunt && (sp.hunt > sp.n || sp.src[sp.hunt])) sp.hunt = 0;
  if (sp.sel != sp.sel_was) { sp.sel_was = sp.sel; sp.sel_at = now_at(); }
  sp.less = online_now() ? sp_less(f, sp.play ? sp.play <= sp.n ? sp.play : 0 : sp.on && !ep_window() && now_at() - sp.sel_at > 24 ? sp.sel + 1 : 0) : 0;
  if (sp.news != ef_ver * 64 + sp.all) { sp.news = ef_ver * 64 + sp.all; sp_sort(); }
  for (int pass = 0; pass < 1 + (sp.all || sp.hunt) && (sp.missing || sp.all || sp.less == 2); pass++) for (int k = 0; k < srcs_n(sp.jav); k++) {
    const int id = srcs_at(sp.jav, k); FoundAt *a = &f->at[id];
    if (srcs_on(sp.jav, id) == pass || es_locked(id)) continue;
    const int renamed = a->st == FS_GOT && !a->n && !a->alt && sp.alt[0];
    if ((a->st == FS_GOT && !renamed) || a->st == FS_FAILED) continue;
    if (a->st != FS_ASKED) ef_want(f, id, sp.title, sp.alt);
    if (a->st == FS_ASKED) { if (sp.busy < 0) sp.busy = id; if (!sp.all && (++out >= EF_N || (sp.less != 2 && now_at() - a->since < 72))) { k = srcs_n(sp.jav); pass = 2; } }
  }
  sp_twins();
  sp.seek = sp_seek(f);
  sp_shots(f);
  const int waits = sp.busy < 0 && sp.k >= 0 && !cfg.noshows && !cat_.show[sp.k] && frame_no - sp.at < 240; // (its other name may be on its way still)
  if (sp.play && !sp.less && (sp.quick || !ep_window())) { // (less: it's there, but there may be a smaller one)
    if (sp.play <= sp.n && sp.src[sp.play] && (sp.busy < 0 || !sp_late(sp.play))) { const int from = sp.quick ? 3 : 0; if (from && !sq_found()) return; sp.quick = 0; const int e = sp.play, off = sp.off; sp.play = sp.off = 0; sp_begin(e, off, from); }
    else if (sp.busy < 0 && !waits && sp.quick) { sp.play = sp.hunt = 0; sq_missed(); }
    else if (sp.busy < 0 && !waits) {
      sfx_nope();
      if (!online_now()) say("Offline: turn on Wi-Fi in the Vita's settings");
      else if (sp_others()) { say("Not on your sources: the others can be searched"); sp.foc = 1; sp.btn = SB_MORE; }
      else say(sp_brief(sp.play) ? "It isn't out yet, it seems: there's only a trailer of it (\u25a1 lists it)" : sp_dubbed(sp.play) ? "Only dubbed ones found: \u25a1 lists them" : "This episode isn't on any of the sources");
      sp.play = sp.off = 0;
    }
  }
}
static void sp_want(int e, int off) { sp.play = e; sp.off = off; sp.less_at = 0; if (!sp.src[e <= EPL_MAX ? e : 0]) sfx(SFX_SELECT); }
static int sp_play_ep(void) { const Watch *w = sp_watch(); return w ? w->ep : 1; }
static int sp_shown(int b) { return b != SB_MORE || (sp.missing && sp.busy < 0 && sp_others() && !sp.all); }
static void ep_where(void) { ew_on = 1; ew_sel = 0; in.pressed = 0; in.tap = 0; sfx(SFX_MORE); } // (what opened it isn't for the window too)
static void sp_act(int b) {
  const int e = sp.sel + 1;
  switch (b) {
    case SB_PLAY: sp.sel = sp_play_ep() - 1; if (sp.sel >= sp.n) sp.sel = sp.n - 1; sp_want(sp.sel + 1, 0); break;
    case SB_FAV: efav_toggle(sp.slug, sp.name, sp.poster); break;
    case SB_OFF: sp_want(e, 1); break;
    case SB_WHERE: ep_where(); break;
    case SB_MORE: sp.all = 1; sp.news = -1; sp.foc = 0; sfx(SFX_SELECT); break;
  }
}
static void sp_story(float x, float y, float w, float foot) { // (as many lines as there's room for, the last one going out if there's more)
  static short e[24]; static int n; static unsigned of; static const char *was;
  if (of != sp.at || was != sp.story || (n == 0 && sp.story[0])) { of = sp.at; was = sp.story; n = in_lines(0, sp.story, 14, (int)w, COUNT(e), e); }
  const int fit = (int)((foot - y) / 19) + 1;
  for (int i = 0, at = 0; i < n && i < fit; at = e[i++] + 1) {
    char l[200]; snprintf(l, sizeof l, "%.*s", e[i] - at, sp.story + at);
    text(x, y + i * 19, i == fit - 1 && n > fit ? FAINT : DIM, 14, l);
  }
}
static int sp_tap(float x, float y, float w, float h) { return in.tap && in.tap_y > SP_Y - 8 && hit((int)x, (int)y, (int)w, (int)h); } // (what's under the heading; the page has no bars)
static void sp_row(int i, float y, int tapped_ok) {
  const int e = i + 1, on = sp.foc == 0 && sp.sel == i;
  const LvPost *p = sp_post(e);
  const float got = on_off(key_of(30, i, 5), p != NULL), gin = p ? cv_01(got) : 1 - cv_01(got);
  const float x = SP_X, h = 150, ph = 138, pw = 246, lit = on_off(key_of(30, i, 1), on && !touch_mode), ty = x + pw + 26;
  const float in_ = i >= sp.grown ? cv_out3(run(sp.grown_at + (i - sp.grown) * 3, 18)) : cv_out3(run(sp.at + 4 + (i - (int)(sp.y / SP_ROW)) * 3, 18));
  // (one's about to play: the others step back)
  const float others = cv_01(on_off(key_of(PK(35), i, 40), sp.play && !sp.off && sp.play != e));
  GROUP(34 * (1 - in_), 14 * (1 - in_), sink(key_of(30, i, 2), touch_on(x, y, SP_W, h)) * (1 - 0.02f * others), x + SP_W / 2, y + h / 2, in_ * (1 - 0.62f * others));
  if (lit > 0.01f) rrect_round(x - 6, y, SP_W + 6, h, 14, with_alpha(SURF2, (int)(150 * lit)));
  EPic *w = sp_pic(e, on ? 2 : 1), *under = w && epic_tex(w) && epic_in(w) >= 1 ? NULL : ep_wide(sp.k, sp.poster, EP_STILL, 1); // (till its still's here: the show's picture, which it comes up out of)
  if (!w || (!epic_tex(w) && epic_tex(under))) { w = under; under = NULL; }
  if (epic_tex(w)) { // (a better one than there was comes up over that)
    typeof(sp.pic[0]) *q = &sp.pic[e];
    if (q->key != w->key) { q->from = q->at; q->from_key = q->key; q->at = (short)(w - epics + 1); q->key = w->key; }
    EPic *was = q->from && epic_in(w) < 1 && epics[q->from - 1].key == q->from_key ? &epics[q->from - 1] : NULL;
    if (epic_tex(was)) { was->used = drawn_no; under = was; }
  }
  vita2d_texture *t = epic_tex(w), *ut = epic_tex(under);
  if (!(epl_flies(sp.slug, e, 0) && fly_card(&wfly, wfly.id, x, y + 6, pw, ph))) {
    const int c = 110 + (int)(100 * cv_01(on_off(key_of(30, i, 6), p || sp.busy >= 0)) + 45 * cv_01(got)); // (dark only when it's nowhere to be had)
    round_exp = 2; epic_under(ut ? under : w, x, y + 6, pw, ph, 10); if (ut) draw_cover_round(ut, x, y + 6, pw, ph, 10, RGBA(c, c, c, (int)(255 * epic_in(under)))); if (t) draw_cover_round(t, x, y + 6, pw, ph, 10, RGBA(c, c, c, (int)(255 * epic_in(w)))); round_exp = 3.5f;
    if (sp.play == e) { circle(x + pw / 2, y + h / 2, 26, RGBA(0, 0, 0, 150)); spinner(x + pw / 2, y + h / 2, 14); }
    else if (p && lit > 0.01f) white_play(x + pw / 2, y + h / 2, 22 * lit * cv_01(got), 1);
  }
  char l[160], m[40];
  const Watch *at = sp_watch();
  int secs = 0, dur = 0;
  if (p) { const int r = wres_find(wres_key(p)); if (r >= 0) { secs = wres[r].secs; dur = wres[r].dur; } }
  if (!secs && at && at->ep == e) { secs = at->secs; dur = at->dur; }
  ep_name_of(sp.slug, e, l, sizeof l);
  bold(ty, y + 38, mix_col(DIM, TEXT, 0.2f + 0.8f * cv_01(got)), 20, l, 200);
  const int bx = SP_X + SP_W - 34;
  GROUP(0, 10 * (1 - gin), 1, 0, 0, gin);
  if (p) {
    const int waits = sp.less && sp.play == e; // (Play's been pressed)
    char big[12]; sp_lines(p, big, sizeof big);
    if (waits) snprintf(l, sizeof l, sp.less == 2 ? "%s there: looking for a smaller one\u2026" : "Found, checking its size\u2026", big[0] ? big : "Large");
    else if (p->duration >= 60) snprintf(l, sizeof l, "%d min \u00b7 %s", (p->duration + 30) / 60, es_name(sp.src[e] - 1)); else snprintf(l, sizeof l, "%s%s", es_name(sp.src[e] - 1), p->ready > 0 ? " \u00b7 ready to play" : p->ready < 0 ? " \u00b7 fetched first" : "");
    if (!waits && big[0] && !es_debrid(sp.src[e] - 1)) { const size_t n = strlen(l); snprintf(l + n, sizeof l - n, " \u00b7 %s", big); }
    char from[120];
    const int tor = lv_torrent_from(p->page, p->from, from, sizeof from), up = tor ? 5 : 0; // (Debrid: under it the torrent it truly comes from)
    const float turn = 20 * follow_from(key_of(PK(35), i, 1), waits, waits, 0.2f);
    if (turn > 1) spinner(ty + 8, y + 59 - up, 7 * turn / 20);
    text_fit(ty + turn, y + 64 - up, DIM, 15, l, bx - 30 - (int)(ty + turn));
    if (tor) text_fit(ty, y + 79, FAINT, 13, parts_fit(from, 13, bx - 30 - (int)ty), bx - 30 - (int)ty);
    if (is_saved(p)) { icon_sc("check", ty + 7, y + 85 + 2 * up, 0.55f, ACC); text(ty + 20, y + 90 + 2 * up, DIM, 14, "In your vault"); }
    if (dur > 0 && secs > 5) {
      left_words(secs, dur, m, sizeof m);
      const int done = dur - secs < 20 || dur - secs < dur / 20;
      const float ly = y + 117 + (tor && is_saved(p) ? 4 : 0);
      if (!done) vc_tri(ty + 6, ly - 5, 5, ACC);
      text(ty + (done ? 0 : 18), ly, done ? FAINT : ACC, 15, done ? "Watched" : m);
      ep_bar_to(key_of(PK(34), i, 3), x + 12, y + ph - 6, pw - 24, done ? 1 : secs / (float)dur);
    }
    { const float sc = sink(key_of(30, i, 3), touch_disc(bx, y + h / 2, 21)); ring_btn(bx, y + h / 2, 21, NULL, 0, sc);
      GROUP(0, 0, sc, bx, y + h / 2, 1);
      const int kept = is_saved(p), going = !kept && ((sp.off && sp.play == e) || is_saving(p));
      save_icon(key_of(PK(35), i, 41), bx, y + h / 2, 0.84f, kept ? 2 : going, going ? saving_far(p) : -1, TEXT); }
    if (tapped_ok && sp_tap(bx - 26, y + h / 2 - 26, 52, 52)) { in.tap = 0; sp.sel = i; sp.foc = 0; sp_want(e, 1); }
  } else {
    const FoundAt *main_ = srcs_n(sp.jav) ? &ef_of(sp.key)->at[srcs_at(sp.jav, 0)] : NULL;
    if (sp.busy >= 0) { spinner(ty + 8, y + 60, 7); snprintf(l, sizeof l, "Looking on %s\u2026", es_name(sp.busy)); text_fit(ty + 26, y + 65, DIM, 15, l, 280); }
    else if (!online_now()) text(ty, y + 65, ACC2, 15, "Offline");
    else if (main_ && main_->st == FS_FAILED && !sp_others()) text_fit(ty, y + 65, ACC2, 15, main_->err, 300);
    else text(ty, y + 65, FAINT, 15, sp_others() && !sp.all ? "Not on your sources" : "Not found on any source");
  }
  touch_film(key_of(30, i, 42), touch_on(x, y, SP_W, h) && !touch_disc(bx, y + h / 2, 21), x - 6, y, SP_W + 6, h, 14);
  if (on && in_ > 0.9f) ep_ring = (typeof(ep_ring)){x - 6, y, SP_W + 6, h, 14, 1};
  if (tapped_ok && sp_tap(x, y, SP_W, h)) { in.tap = 0; sp.sel = i; sp.foc = 0; if (p || sp.busy >= 0) sp_want(e, 0); else if (sp_others() && !sp.all) sp_act(SB_MORE); else ep_where(); }
}
// What of the page the banner covers on its way: over it, going as it sets off and there again as it lands
static int ep_header(float at); static void ep_draw_tabs(float at, int lock); static void hero_pills(void);
static void ep_over_hero(float u) {
  const float w = 1 - cv_part(u, 0.02f, 0.4f), at = floorf(ep_y + 0.5f);
  if (w <= 0) return;
  const Input keep = in; const int ring_was = ring_off;
  in_none(); ring_off = 1;
  GROUP(0, 0, 1, 0, 0, w);
  { GROUP(0, -at, 1, 0, 0, 1 - cv_01((at - 60) / 200)); hero_pills(); }
  ep_draw_tabs(at, 0);
  if (ep_has_rows() && nep_rows) er_head(&ep_rows[0], floorf(ep_rows_y() - at + 0.5f), ep_zone == EZ_ROWS && !ep_row);
  ep_header(at);
  in = keep; ring_off = ring_was;
}
#define SP_HEAD 176 // (how high its picture is, at the head of the left side)
#define SP_NAME 146 // (where its name stands)
// Its picture, on its way there out of its card or the banner, or home again; and what's written on that, which goes at once.
// What it came from, while it's on its way
static int sp_head(float u) {
  EPic *e = ep_wide(sp.k, sp.poster, EP_CARD, 2);
  vita2d_texture *t = epic_tex(e), *from = NULL;
  float fa = 1;
  Place p = {0, 0, 320, SP_HEAD, 0, 1};
  if (u >= 1 && ep_flight.on && !lean()) { // (what it goes home as is kept, however long the page is up)
    if (ep_flight.kind == SPOT_HERO) { ep_wide(sp.k, NULL, EP_HERO, 0); GROUP(0, 0, 1, 0, 0, 0); ep_name(sp.k, 0, 0, EP_LOGO, 0); }
    else if (ep_flight.kind == SPOT_TALL) { char b[300]; const LvCatShow l = {.poster = sp.poster}; ep_poster(&l, EP_TALL, b, sizeof b); epic(b, EP_TALL, 0, 0); }
  }
  const Spot *s = ep_flight.on && u < 1 ? &ep_spot[ep_flight.kind - 1] : NULL;
  const int kind = s && s->key == sp.key && drawn_no - s->at <= 1 ? ep_flight.kind : SPOT_NO;
  float r = 0, a = u;
  if (kind) {
    const Place c = {s->r.x, s->r.y, s->r.w, s->r.h, 0, 1};
    p = place_mix(&c, &p, u);
    r = kind == SPOT_HERO ? 0 : EP_R * (1 - u); a = 1;
    if (kind == SPOT_HERO) { EPic *h = ep_wide(sp.k, NULL, EP_HERO, 0); from = epic_tex(h); fa = from ? epic_in(h) : 1; }
    else if (kind == SPOT_TALL) {
      char b[300]; const LvCatShow l = {.poster = sp.poster};
      ep_poster(&l, EP_TALL, b, sizeof b); from = epic_tex(epic(b, EP_TALL, 0, 0));
      if (!from) from = ep_small(sp.poster);
    }
  } else { p.y -= 14 * (1 - u); p.h += 14 * (1 - u); }
  SOFT(u < 1);
  round_exp = 2;
  GROUP(0, 0, 1, 0, 0, a);
  const float over = t ? epic_in(e) * (from ? cv_soft(cv_part(u, 0.25f, 0.8f)) : 1) : 0;
  if (from && over < 1) draw_cover_round(from, p.x, p.y, p.w, p.h, r, RGBA(255, 255, 255, (int)(255 * fa)));
  else if (over < 1) { vita2d_texture *sm = ep_small(sp.poster); if (sm) draw_cover_round(sm, p.x, p.y, p.w, p.h, r, RGBA(120, 114, 124, 255)); }
  if (over > 0) draw_cover_round(t, p.x, p.y, p.w, p.h, r, RGBA(255, 255, 255, (int)(255 * over)));
  round_exp = 3.5f;
  // (at rest it runs out into the page, below and at its side)
  const int out = (int)(255 * cv_part(u, 0.3f, 1));
  if (out > 0) {
    grad(p.x, p.y + p.h * 0.3f, p.w, p.h * 0.7f + 1, VB_BG, 0, out, 0);
    grad(p.x + p.w - 90, p.y, 91, p.h, VB_BG, 0, out, 1);
  }
  if (kind == SPOT_HERO) ep_over_hero(u);
  const float w = 1 - cv_part(u, 0, 0.3f);
  if (kind && w > 0 && sp.k >= 0) { // (what stood on it, going along)
    const Input keep = in; const int ring_was = ring_off;
    in_none(); ring_off = 1;
    if (kind == SPOT_HERO) {
      hero_words(sp.k, w, -30 * u, -s->r.y, 0, 0);
      GROUP(0, 0, 1, 0, 0, w);
      hero_buttons(sp.k, -s->r.y, 0);
    } else {
      GROUP(p.x, p.y, p.w / s->r.w, 0, 0, w);
      if (kind == SPOT_CARD) ep_card_words(sp.k, 0, 0, s->r.w, s->r.h, 1, 0); else ep_tall_words(sp.k, 0, 0, s->r.w, s->r.h, 1);
    }
    in = keep; ring_off = ring_was;
  }
  return kind;
}
// Its name over that, as the banner has it; from there, it goes along, smaller as it goes
static int sp_named(float u, int fly) {
  static float hero_w = 0, mark_w = 0; // (how wide each is)
  const float x = 24, y = SP_NAME;
  const float a = fly == SPOT_HERO ? cv_part(u, 0.3f, 0.75f) : cv_part(u, 0.2f, 0.9f);
  const float k = hero_w > 1 && mark_w > 1 ? mark_w / hero_w : (float)EPM_W / EPG_W;
  if (fly == SPOT_HERO && u < 1) {
    const float hy = 168 + ep_spot[0].r.y;
    SOFT(1);
    GROUP(cv_mix(28, x, u), cv_mix(hy, y, u), cv_mix(1, k, u), 0, 0, 1 - cv_part(u, 0.25f, 0.7f));
    hero_w = ep_name(sp.k, 0, 0, EP_LOGO, 0).wide;
  }
  SOFT(u < 1);
  Named nm;
  if (fly == SPOT_HERO && u < 1) { GROUP(cv_mix(28, x, u), cv_mix(168 + ep_spot[0].r.y, y, u), cv_mix(1 / k, 1, u), 0, 0, a); nm = ep_name(sp.k, 0, 0, EP_MARK, 2); }
  else { GROUP(0, 18 * (1 - a), 1, 0, 0, a); nm = ep_name(sp.k, x, y, EP_MARK, 2); }
  mark_w = nm.wide;
  if (nm.left > 0.01f) {
    GROUP(0, 18 * (1 - a), 1, 0, 0, a * nm.left);
    short e[3]; const int n = in_lines(TITLE, sp.name, 24, 272, 3, e);
    float ly = y - 4 - 29 * (n - 1);
    for (int i = 0, at = 0; i < n; at = e[i++] + 1, ly += 29) { char l[200]; if (i == n - 1) snprintf(l, sizeof l, "%s", sp.name + at); else snprintf(l, sizeof l, "%.*s", e[i] - at, sp.name + at); bold(x, ly, TEXT, 24, l, 272); }
  }
  return nm.foreign;
}
static void draw_show(float u) {
  const float maxy = fmaxf(0, sp.n * SP_ROW - (H - SP_Y - 16));
  vita2d_draw_rectangle(0, 0, W, H, u >= 1 ? VB_BG : with_alpha(VB_BG, (int)(255 * cv_out2(u))));
  const int fly = u < 1 ? sp_head(u) : sp_head(1);
  vita2d_draw_rectangle(320, 24, 1, H - 48, RGBA(255, 255, 255, (int)(26 * u)));
  // ---- its episodes, under their heading ----
  const int first = (int)(sp.y / SP_ROW) - 1;
  static int lock; const int was = lock;
  if (!in.touching) lock = 0; else if (!lock && (abs(in.ty - in.down_y) > 12 || abs(in.tx - in.down_x) > 12)) lock = abs(in.tx - in.down_x) > abs(in.ty - in.down_y) ? 1 : 2;
  if (in.touching && lock == 2 && in.down_x > 320) { scroll_drag(&sp.y, -in.drag_dy, maxy); sp.v = 0; sp.free = 1; sp.g.on = 0; }
  else if (in.flicked && was == 2 && in.down_x > 320) sp.v = -in.fvy * 1.6f;
  if (!sp.free) glide_see(&sp.g, sp.y, sp.v, fmaxf(0, sp.sel * SP_ROW - 60), sp.sel * SP_ROW + SP_ROW + 60, H - SP_Y, maxy);
  if (!glide_run(&sp.g, &sp.y, &sp.v, maxy) && !in.touching) scroll_run(&sp.y, &sp.v, maxy);
  const float at = floorf(sp.y + 0.5f);
  {
    GROUP(60 * (1 - u), at - sp.y, 1, 0, 0, u);
    int i = first < 0 ? 0 : first;
    for (; i < sp.n; i++) { const float y = SP_Y + i * SP_ROW - at; if (y > H) break; if (y > -SP_ROW) sp_row(i, y, sp.on && u > 0.8f); }
    if (sp.on && !page_behind && !lean() && !eco_on) for (int k = 0; k < 4 && i < sp.n; k++, i++) sp_pic(i + 1, 1); // (the next ones: here before they're scrolled to)
    if (ep_ring.on && sp.foc == 0) focus_ring_round(ep_ring.x, ep_ring.y, ep_ring.w, ep_ring.h, ep_ring.r);
  }
  { // (they go under the heading, fading into the page)
    { GROUP(0, 0, 1, 0, 0, fly ? cv_part(u, 0.8f, 1) : u); vita2d_draw_rectangle(322, 0, W - 322, 50, VB_BG); grad(322, 50, W - 322, 26, VB_BG, 255, 0, 0); } // (not over its picture as that flies by)
    GROUP(60 * (1 - u), 0, 1, 0, 0, u);
    bold(SP_X, 40, TEXT, 22, "Episodes", 200);
    int have = 0; for (int e = 1; e <= sp.n; e++) have += sp.src[e] != 0;
    char l[80];
    const float bz = on_off(key_of(30, 9, 40), sp.busy >= 0), ba = sp.busy >= 0 ? cv_01(bz) : 1 - cv_01(bz);
    GROUP(0, 8 * (1 - ba), 1, 0, 0, ba);
    if (sp.busy >= 0) { snprintf(l, sizeof l, "Looking on %s\u2026", es_name(sp.busy)); const int w = text_w(14, l); spinner(W - 30 - w - 18, 33, 7); text(W - 30 - w, 38, DIM, 14, l); }
    else { snprintf(l, sizeof l, "%d of %d found", have, sp.n); text(W - 30 - text_w(14, l), 38, FAINT, 14, l); }
  }
  // ---- what it is, and what to do with it ----
  int act = -1;
  {
    const int foreign = sp_named(u, fly);
    const float col = cv_part(u, 0.15f, 1); // (after its picture, from below)
    GROUP(0, 26 * (1 - col), 1, 0, 0, col);
    const int x = 24, w = 272;
    { const float s = sink(key_of(30, 1, 40), touch_on(10, 8, 56, 56)); GROUP(0, 0, s, 40, 36, 1); circle(40, 36, 20, with_alpha(SURF2, 220)); icon("back", 40, 36, TEXT); }
    float y = SP_NAME + 25;
    if (foreign) { text_fit(x, y - 2, TEXT, 16, sp.name, w); y += 22; }
    const LvShow *info = cat_info(sp.k);
    char l[160];
    if (info && info->score > 0) snprintf(l, sizeof l, "%s%s\u2605 %d%%", sp.sub, sp.sub[0] ? " \u00b7 " : "", info->score); else snprintf(l, sizeof l, "%s", sp.sub);
    y -= 2; { const float ly = follow_from(key_of(30, 10, 40), y, y, 0.25f); GROUP(0, ly - y, 1, 0, 0, 1); text_fit(x, y, foreign ? with_alpha(TEXT, 205) : TEXT, 15, l, w); y += 22;
    if (sp.genres[0]) { text_fit(x, y, DIM, 14, sp.genres, w); y += 20; } }
    const float made = follow_from(key_of(30, 11, 40), y, y, 0.25f) - y; // (the buttons, still on their way there)
    GROUP(0, made, 1, 0, 0, 1);
    // Play
    const Watch *wt = sp_watch(); const int pe = sp_play_ep();
    const float by = floorf(y); // (its top)
    { GROUP(0, 0, sink(key_of(30, 2, 40), touch_on(x, by, w, 46)), x + w / 2, by + 23, 1);
      rrect(x, by, w, 46, 13, RGBA(255, 255, 255, 255));
      if (wt && wt->secs > 0) snprintf(l, sizeof l, sp.jav ? "Resume" : "Resume episode %d", pe); else if (sp.n == 1) snprintf(l, sizeof l, "Play"); else snprintf(l, sizeof l, "Play episode %d", pe);
      const int tw = text_w(17, l) + 24, tx = x + (w - tw) / 2;
      vc_tri(tx + 6, by + 23, 7, RGBA(16, 10, 14, 255)); text(tx + 24, by + 29, RGBA(16, 10, 14, 255), 17, l); text(tx + 25, by + 29, RGBA(16, 10, 14, 255), 17, l);
      if (sp.foc && sp.btn == SB_PLAY) focus_ring_box(x, by, w, 46, 13);
      if (hit((int)x, (int)by, (int)w, 46)) act = SB_PLAY; }
    // the three beside each other: favourite, this episode offline, where it's from
    static const char *IC[3] = {"heart", "save", "layers"}, *NM[3] = {"Favourite", "Offline", "Sources"};
    const float sy = by + 58; const int fav = efav_of(sp.slug) >= 0;
    for (int b = 0; b < 3; b++) {
      const float bx = x + b * 94;
      const int on = sp.foc && sp.btn == SB_FAV + b;
      GROUP(0, 0, sink(key_of(30, 3 + b, 40), touch_on(bx, sy, 84, 44)), bx + 42, sy + 22, 1);
      rrect(bx, sy, 84, 44, 13, RGBA(255, 255, 255, 34));
      if (b) icon_sc(IC[b], bx + 42, sy + 22, 0.85f, TEXT); else ep_heart(key_of(30, 12, 40), bx + 42, sy + 22, 0.85f, fav);
      if (on) focus_ring_box(bx, sy, 84, 44, 13);
      text_center(bx + 42, sy + 61, on ? TEXT : FAINT, 12, NM[b]);
      if (hit((int)bx, (int)sy, 84, 62)) act = SB_FAV + b;
    }
    y = sy + 82;
    const float more = on_off(key_of(30, 8, 40), sp_shown(SB_MORE));
    if (more > 0.01f) { // (not all of it is on the sources that are on: the others)
      GROUP(-20 * (1 - more), 0, sink(key_of(30, 7, 40), touch_on(x, y - 4, w, 44)), x + w / 2, y + 18, more);
      rrect(x, y - 4, w, 44, 13, with_alpha(ACC, 58)); icon_sc("search", x + 24, y + 18, 0.75f, ACC);
      text_fit(x + 44, y + 23, TEXT, 15, "Search the other sources", w - 54);
      if (sp.foc && sp.btn == SB_MORE) focus_ring_box(x, y - 4, w, 44, 13);
      if (sp_shown(SB_MORE) && hit((int)x, (int)y - 4, (int)w, 44)) act = SB_MORE;
    }
    y += floorf(54 * more + 0.5f) + 10;
    const float st = on_off(key_of(30, 13, 40), sp.story[0] != 0);
    if (sp.story[0]) { GROUP(0, 14 * (1 - cv_01(st)), 1, 0, 0, cv_01(st)); sp_story(x, y, w, H - 24); } // (the words come from a database: only shown)
  }
  if (!sp.on) return;
  if (act >= 0) { in.tap = 0; sp.foc = 1; sp.btn = act; sp_act(act); return; }
  if ((in.tap && hit(10, 8, 60, 56)) || (in.pressed & SCE_CTRL_CIRCLE)) { in.tap = 0; sp_close(); return; }
  if (u < 0.8f) return;
  // ---- the buttons ----
  in.pressed |= stick_dirs();
  if (sp.foc && !sp_shown(sp.btn)) sp.btn = SB_WHERE;
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) {
    const int d = in.pressed & SCE_CTRL_DOWN ? 1 : -1;
    sp.free = 0;
    if (!sp.foc) { if (sp.sel + d >= 0 && sp.sel + d < sp.n) { sp.sel += d; sfx(SFX_TICK); } else sfx_bump(); }
    else { const int to = sp.btn == SB_PLAY ? (d > 0 ? SB_FAV : -1) : sp.btn == SB_MORE ? (d < 0 ? SB_FAV : -1) : d < 0 ? SB_PLAY : sp_shown(SB_MORE) ? SB_MORE : -1; if (to >= 0) { sp.btn = to; sfx(SFX_TICK); } else sfx_bump(); }
  }
  if (in.pressed & SCE_CTRL_LEFT) { if (!sp.foc) { sp.foc = 1; sp.btn = SB_PLAY; sfx(SFX_TICK); } else if (sp.btn > SB_FAV && sp.btn < SB_MORE) { sp.btn--; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_RIGHT) { if (sp.foc) { if (sp.btn >= SB_FAV && sp.btn < SB_WHERE) sp.btn++; else sp.foc = 0; sfx(SFX_TICK); } else sfx_bump(); }
  if (in.pressed & SCE_CTRL_CROSS) { if (sp.foc) sp_act(sp.btn); else if (!sp_post(sp.sel + 1) && sp.busy < 0 && sp_others() && !sp.all) { sp.play = sp.sel + 1; sp_act(SB_MORE); } else sp_want(sp.sel + 1, 0); }
  else if (in.pressed & SCE_CTRL_SQUARE) sp_want(sp.sel + 1, 1);
  else if (in.pressed & SCE_CTRL_TRIANGLE) sp_act(SB_WHERE);
}

// ---------- windows ----------
static int row_pick(int *sel, int n) { // (up and down a window's list)
  in.pressed |= stick_dirs();
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) { const int to = *sel + (in.pressed & SCE_CTRL_DOWN ? 1 : -1); if (to >= 0 && to < n) { *sel = to; sfx(SFX_TICK); } else sfx_bump(); }
  return in.pressed & SCE_CTRL_CROSS ? *sel : -1;
}
static int away(float x, float y, float w, float h) { return in.tap && !(in.tap_x >= x && in.tap_x < x + w && in.tap_y >= y && in.tap_y < y + h); }
static void es_logo(int id, float x, float y, float s) { const int v = es_place(id); if (v >= 0) draw_logo(cp->comics ? 64 + v : VS_SLOT(v), cp->comics ? LV_MSRC[v].icon : vsource_icon(v), es_tab[id].name, (int)x, (int)y, (int)s, 255); }
// Where an episode's to be had: each source and what it said; one that has it can be chosen for it, another's asked. And
// two large buttons: all those not asked yet at once, or one after another till one has it
static void draw_ep_where(void) {
  es_look();
  Found *f = ef_of(sp.key);
  const int e = sp.sel + 1, ih = 58, fit = 6, seen = srcs_n(sp.jav) < fit ? srcs_n(sp.jav) : fit, w = 640, h = 84 + seen * ih + 78, x = (W - w) / 2, y = (H - h) / 2;
  if (!srcs_n(sp.jav)) { ew_on = 0; return; }
  if (ew_sel >= srcs_n(sp.jav) + 2) ew_sel = srcs_n(sp.jav) + 1;
  static float at_; static int drag;
  if (fresh(&ew_seen)) { at_ = 0; drag = 0; }
  WINDOW(126, GO_BACK, x, y, w, h);
  popup_backdrop(120, win_up);
  glass_ex(x, y, w, h, 1, 26);
  int left = 0, has_ = 0, busy = 0;
  for (int k = 0; k < srcs_n(sp.jav); k++) { const FoundAt *a = &f->at[srcs_at(sp.jav, k)]; left += (a->st == FS_NOT || a->st == FS_FAILED) && !es_locked(srcs_at(sp.jav, k)); busy += a->st == FS_ASKED; for (int j = 0; a->st == FS_GOT && j < a->n; j++) if (a->ep[j] == e) { has_++; break; } }
  { char l[64]; if (sp.jav) snprintf(l, sizeof l, "Choose a source"); else snprintf(l, sizeof l, "Episode %d: choose a source", e); bold(x + 28, y + 38, TEXT, 22, l, w - 60);
    if (busy) snprintf(l, sizeof l, "Looking on %d\u2026", busy); else if (has_) snprintf(l, sizeof l, has_ == 1 ? "1 source has it" : "%d sources have it", has_); else snprintf(l, sizeof l, "None found so far");
    if (busy) spinner(x + 36, y + 58, 7);
    text(x + (busy ? 52 : 28), y + 63, with_alpha(TEXT, 180), 14, l); }
  const float most = fmaxf(0, (srcs_n(sp.jav) - fit) * ih), ly = y + 80;
  if (in.touching && in.moved && in.down_y > ly && in.down_y < ly + seen * ih) { drag = 1; scroll_drag(&at_, -in.drag_dy, most); }
  else { if (!in.touching && drag) drag = 2; if (!touch_mode) drag = 0; if (!drag && ew_sel < srcs_n(sp.jav)) { const float top = ew_sel * ih; if (top < at_) glide(&at_, top, 0.3f, 0.1f); else if (top > at_ + (fit - 1) * ih) glide(&at_, top - (fit - 1) * ih, 0.3f, 0.1f); } }
  if (at_ > most) at_ = most;
  int pick = -1;
  {
    CLIP(x, (int)ly - 4, x + w, (int)ly + seen * ih + 2);
    for (int k = 0; k < srcs_n(sp.jav); k++) {
      const float ry = ly + k * ih - floorf(at_);
      if (ry < ly - ih || ry > ly + seen * ih) continue;
      const int id = srcs_at(sp.jav, k); const FoundAt *a = &f->at[id];
      const float i = win_item(k < 7 ? k : 7);
      int has = -1;
      const int lock_ = es_locked(id);
      for (int j = 0; a->st == FS_GOT && !lock_ && j < a->n; j++) if (a->ep[j] == e) { has = j; if (a->p[j].ready) break; }
      const float got = follow_from(key_of(43, id, 1), has >= 0, has >= 0, 0.2f);
      GROUP(0, 12 * (1 - i), sink(key_of(43, id, 2), touch_on(x + 14, ry, w - 28, ih - 6)), W / 2, ry + ih / 2 - 3, i);
      rrect_round(x + 14, ry, w - 28, ih - 6, 15, mix_col4(RGBA(255, 255, 255, k == ew_sel && !touch_mode ? 26 : 12), with_alpha(ACC, 54), got));
      es_logo(id, x + 24, ry + 6, 40);
      char from[120];
      const int tor = has >= 0 && lv_torrent_from(a->p[has].page, a->p[has].from, from, sizeof from);
      const float two = follow_from(key_of(43, id, 4), tor, tor, 0.2f); // (Debrid: under its name the torrent's own source)
      text_fit(x + 78, ry + 32 - 8 * two, has >= 0 ? TEXT : with_alpha(TEXT, 190), 17, es_tab[id].name, 230);
      if (tor) text_fit(x + 78, ry + 42, with_alpha(TEXT, (int)(170 * two)), 13, parts_fit(from, 13, w - 78 - 236), w - 78 - 236);
      char l[72];
      if (has >= 0) {
        const LvPost *q = &a->p[has]; char big[12]; sp_lines(q, big, sizeof big);
        if (q->duration >= 60) snprintf(l, sizeof l, "%d min", (q->duration + 30) / 60); else snprintf(l, sizeof l, "%s", q->ready > 0 ? "Ready to play" : q->ready < 0 ? "Fetched first" : q->dub ? "Dubbed" : lv_post_brief(q) ? "Only a trailer" : q->sized == 3 ? "Its file is gone" : big[0] ? "" : "Has it");
        if (big[0] && !tor) { const size_t n = strlen(l); snprintf(l + n, sizeof l - n, "%s%s", n ? " \u00b7 " : "", big); }
      }
      else snprintf(l, sizeof l, "%s", a->st == FS_GOT ? "Hasn't got it" : a->st == FS_FAILED ? a->err : a->st == FS_ASKED ? "Looking\u2026" : "Tap to look");
      const int mine = sp.src[e] == id + 1, lw = text_w(15, l) < 210 ? text_w(15, l) : 210;
      const float rx = x + w - 34;
      unsigned kc = 0; const char *kl = !lock_ ? NULL : es_debrid(id) ? debrid_label(&kc) : "API KEY NEEDED";
      if (kl) key_label(rx + 6 - key_label_w(kl), ry + 14, kl, kc ? kc : RGBA(255, 190, 70, 255));
      else if (mine) { circle(rx - 6, ry + 26, 13, ACC); icon_sc("check", rx - 6, ry + 26, 0.6f, TEXT); }
      else if (has >= 0) vc_tri(rx - 6, ry + 26, 7, TEXT);
      else if (a->st == FS_ASKED) spinner(rx - 6, ry + 26, 8);
      else if (a->st != FS_GOT) icon_sc("search", rx - 6, ry + 26, 0.62f, DIM);
      if (!kl) text_fit(rx - 30 - lw, ry + 31, has >= 0 ? TEXT : with_alpha(TEXT, 160), 15, l, 210);
      if (k == ew_sel) focus_ring_round(x + 14, ry, w - 28, ih - 6, 15);
      if (win_up > 0.5f && in.tap && in.tap_y > ly && in.tap_y < ly + seen * ih && hit(x + 14, (int)ry, w - 28, ih - 6)) { ew_sel = k; pick = k; in.tap = 0; }
    }
  }
  static const char *const IC[2] = {"all", "search"}, *const NM[2] = {"Search them all", "Search until found"};
  for (int b = 0; b < 2; b++) {
    const float bw = (w - 28 - 12) / 2.0f, bx = x + 14 + b * (bw + 12), by = y + h - 66, can = left && !(b && has_) ? 1 : 0.4f, i = win_item(7 + b);
    GROUP(0, 12 * (1 - i), sink(key_of(43, b, 3), touch_on(bx, by, bw, 50)), bx + bw / 2, by + 25, i * can);
    rrect(bx, by, bw, 50, 15, b ? RGBA(255, 255, 255, 255) : RGBA(255, 255, 255, 40));
    const unsigned c = b ? RGBA(16, 10, 14, 255) : TEXT; const int tw = text_w(17, NM[b]) + 28; const float tx = bx + (bw - tw) / 2;
    if (b && sp.hunt) spinner(tx + 9, by + 25, 8); else icon_sc(IC[b], tx + 9, by + 25, 0.78f, c);
    text(tx + 28, by + 31, c, 17, NM[b]);
    if (ew_sel == srcs_n(sp.jav) + b) focus_ring_box(bx, by, bw, 50, 15);
    if (win_up > 0.5f && hit((int)bx, (int)by, (int)bw, 50)) { ew_sel = srcs_n(sp.jav) + b; pick = srcs_n(sp.jav) + b; in.tap = 0; }
  }
  win_done(26);
  if (away(x, y, w, h) || (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE))) { ew_on = 0; sfx(SFX_CLOSE); return; }
  in.pressed |= stick_dirs();
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) { // (the two buttons lie side by side, under the list)
    const int to = ew_sel >= srcs_n(sp.jav) ? (in.pressed & SCE_CTRL_UP ? srcs_n(sp.jav) - 1 : -1) : in.pressed & SCE_CTRL_DOWN ? ew_sel + 1 : ew_sel - 1;
    if (to < 0) sfx_bump(); else { ew_sel = to; drag = 0; sfx(SFX_TICK); }
  }
  if (in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) { if (ew_sel < srcs_n(sp.jav)) sfx_bump(); else { ew_sel = srcs_n(sp.jav) + ((in.pressed & SCE_CTRL_RIGHT) != 0); sfx(SFX_TICK); } }
  if (in.pressed & SCE_CTRL_CROSS) pick = ew_sel;
  if (pick < 0) return;
  if (pick >= srcs_n(sp.jav)) {
    if (!left || (pick > srcs_n(sp.jav) && has_)) { sfx_bump(); return; }
    for (int k = 0; k < srcs_n(sp.jav); k++) if (f->at[srcs_at(sp.jav, k)].st == FS_FAILED && !es_locked(srcs_at(sp.jav, k))) f->at[srcs_at(sp.jav, k)].st = FS_NOT; // (those that said nothing, once more)
    if (pick > srcs_n(sp.jav)) sp.hunt = e; else sp.all = 1;
    sp.news = -1; sfx(SFX_SELECT);
    return;
  }
  const int id = srcs_at(sp.jav, pick); FoundAt *a = &f->at[id];
  if (es_debrid(id) && es_locked(id)) { debrid_open(); return; } // (its key first)
  int has = 0;
  for (int j = 0; a->st == FS_GOT && j < a->n; j++) has |= a->ep[j] == e;
  if (has) { sp.pick[e] = (signed char)(id + 1); sp.news = -1; ew_on = 0; sfx(SFX_DONE); }
  else if (a->st == FS_NOT || a->st == FS_FAILED) { a->st = FS_NOT; ef_want(f, id, sp.title, sp.alt); sfx(SFX_SELECT); }
  else sfx_bump();
}
// Every category of the catalogue: opened from here, hidden or shown again. In the order of how many shows each has,
// or of the alphabet; or those that are hidden, and the shows that are. (What's never to be shown isn't among them)
enum { EC_MOST, EC_NAMES, EC_HIDDEN };
static int ec_tab, ec_sel, ec_n, ec_free, ec_dir, ec_changed, ec_nhid; static int *ec_l, *ec_uses; static float ec_y, ec_v; static Spring ec_go; static unsigned ec_at; // (ec_l: a category, or ~ a show)
#define EC_COLS 3
#define EC_H 52
#define EC_SEEN 372
static int by_uses(const void *a, const void *b) { const int p = *(const int *)a, q = *(const int *)b; return ec_uses[p] != ec_uses[q] ? ec_uses[q] - ec_uses[p] : strcasecmp(cat_.tags.name[p], cat_.tags.name[q]); }
static int by_name(const void *a, const void *b) { return strcasecmp(cat_.tags.name[*(const int *)a], cat_.tags.name[*(const int *)b]); }
static void ec_list(int tab, int dir) {
  cat_outs();
  ec_tab = tab; ec_dir = dir; ec_at = now_at(); ec_n = ec_sel = ec_free = 0; ec_y = ec_v = 0; ec_go = (Spring){0, 0};
  for (int k = 0; k < cat_.tags.n; k++) if ((ec_uses[k] || (cp->comics && tab == EC_NAMES)) && (tab != EC_HIDDEN || cat_.hid[k])) ec_l[ec_n++] = k; // (all of the comics' names, those none has yet too)
  qsort(ec_l, (size_t)ec_n, sizeof *ec_l, tab == EC_NAMES ? by_name : by_uses);
  if (tab == EC_HIDDEN) for (int k = 0; k < cat_.n; k++) if ((cat_.out[k] & 1) && !cat_never(k)) ec_l[ec_n++] = ~k;
}
static void ec_count(void) { ec_nhid = 0; if (cp->comics) { ec_nhid = nehid; return; } for (int k = 0; k < cat_.n; k++) ec_nhid += cat_.out[k] && !cat_never(k); }
static void ec_open(void) {
  if (!cat_.n || !cat_.tags.n) { sfx_bump(); return; }
  int *l = realloc(ec_l, (size_t)(cat_.tags.n + cat_.n) * sizeof *l); if (l) ec_l = l;
  int *u = realloc(ec_uses, (size_t)cat_.tags.n * sizeof *u); if (u) ec_uses = u;
  if (!l || !u) { say(NO_MEMORY); return; }
  memset(u, 0, (size_t)cat_.tags.n * sizeof *u);
  if (cp->comics) { cm_tag_uses(u); for (int k = 0; k < cat_.tags.n; k++) if (cat_.hid[k] && !u[k]) u[k] = 1; }
  else for (int k = 0; k < cat_.n; k++) if (!cat_never(k)) for (int i = 0; i < cat_.l[k].ntags; i++) u[cat_.l[k].tag[i]]++;
  ec_list(ec_tab == EC_HIDDEN ? EC_MOST : ec_tab, 0); ec_count();
  ec_at = 0; ec_changed = 0; ec_on = 1; sfx(SFX_MORE);
}
static int ec_hidden(int e) { return e < 0 ? cat_.out[~e] & 1 : cat_.hid[e]; }
static void ec_flip(int e) {
  if (e < 0) { char p[300]; snprintf(p, sizeof p, "%s%s", cp->kind, cat_.l[~e].slug); if (ec_hidden(e)) vbh_drop_key(p); else vbh_add_key(p); }
  else if (!ehid_flip(e)) { sfx_nope(); say(NO_MEMORY); return; }
  cat_outs(); ec_count(); ec_changed = 1;
  sfx_toggle(!ec_hidden(e));
}
static void draw_ep_cats(void) {
  if (!cat_.n || !ec_l) { ec_on = 0; return; }
  const int w = 880, h = 484, x = (W - w) / 2, y = (H - h) / 2, rows = (ec_n + EC_COLS - 1) / EC_COLS;
  const float ly = y + 70, cw = 270, hi = fmaxf(0, rows * EC_H - 6 - EC_SEEN);
  if (ec_sel >= ec_n) ec_sel = ec_n ? ec_n - 1 : 0;
  WINDOW(127, GO_BACK, x, y, w, h);
  popup_backdrop(120, win_up);
  glass_ex(x, y, w, h, 1, 24);
  bold(x + 28, y + 36, TEXT, 22, "Categories", 200);
  { char l[64]; const int all = cp->comics ? cat_.tags.n : cat_.n; const char *of = cp->comics ? "categories" : "shows";
    if (ec_nhid) snprintf(l, sizeof l, "%d %s, %d hidden", all - ec_nhid, of, ec_nhid); else snprintf(l, sizeof l, "%d %s, none hidden", all, of);
    text_fit(x + 28, y + 57, with_alpha(TEXT, 180), 13, l, 300); }
  // the three lists
  const char *const TAB[3] = {cp->comics ? "Common" : "Most shows", "A to Z", "Hidden"};
  int to = -1, flip = -1, go = -1;
  { static Slide s;
    float tx = x + w - 24 - 3 * 118;
    rrect_round(tx, y + 18, 3 * 118, 38, 19, with_alpha(TEXT, 22));
    SOFT(slide_to(&s, tx + ec_tab * 118, 118)); rrect_round(s.l.x + 3, y + 21, s.r.x - s.l.x - 6, 32, 16, ACC);
    for (int k = 0; k < 3; k++, tx += 118) {
      text_center(tx + 59, y + 42, mix_col(TEXT, RGBA(20, 12, 16, 255), on_off(key_of(PK(33), k, 1), k == ec_tab)), 15, TAB[k]);
      if (win_up > 0.5f && hit((int)tx, y + 12, 118, 48)) { to = k; in.tap = 0; }
    } }
  // (a finger, or the buttons)
  static int mine;
  const int held = in.touching && in.moved && in.down_y > ly && in.down_y < ly + EC_SEEN;
  if (held) { scroll_drag(&ec_y, -in.drag_dy, hi); ec_v = 0; ec_free = mine = 1; }
  else if (mine) { mine = 0; if (in.flicked) ec_v = -in.fvy * 1.6f; }
  if (!held && ec_free) scroll_run(&ec_y, &ec_v, hi);
  else if (!held) {
    const float top = ec_sel / EC_COLS * EC_H, at = ec_y;
    float want = at < top - EC_SEEN + EC_H + EC_H / 2 ? top - EC_SEEN + EC_H + EC_H / 2 : at > top - EC_H / 2 ? top - EC_H / 2 : at;
    want = floorf(fmaxf(0, fminf(want, hi)));
    ec_go.x = ec_y; ec_y = spring(&ec_go, want, 0.26f, 1, 0.1f);
  }
  {
    CLIP(x, (int)ly - 4, x + w, (int)ly + EC_SEEN + 2);
    const float u = ec_at ? cv_out3(run(ec_at, 18)) : 1, oy = floorf(ec_y + 0.5f);
    SCROLLED(0, oy - ec_y);
    GROUP(ec_dir * 46 * (1 - u), 0, 1, 0, 0, u);
    if (!ec_n) { icon_sc("eye", W / 2, ly + 150, 1.4f, with_alpha(TEXT, 110)); text_center(W / 2, ly + 200, with_alpha(TEXT, 180), 16, "Nothing's hidden"); }
    const int first = (int)(oy / EC_H) * EC_COLS;
    for (int k = first < 0 ? 0 : first; k < ec_n; k++) {
      const float cx = x + 24 + k % EC_COLS * (cw + 11), cy = ly + k / EC_COLS * EC_H - oy, ch = EC_H - 6;
      if (cy > ly + EC_SEEN) break;
      const int e = ec_l[k], tag = e >= 0 ? e : cat_.tags.n + ~e, down = touch_on(cx, cy, cw, ch), eye = in.down_x > cx + cw - 56;
      const float i = win_item((k - first) / EC_COLS + k % EC_COLS), off = on_off(key_of(PK(33), tag, 2), ec_hidden(e));
      GROUP(0, 12 * (1 - i), sink(key_of(PK(33), tag, 3), down && !eye), cx + cw / 2, cy + ch / 2, i);
      rrect_round(cx, cy, cw, ch, 14, with_alpha(TEXT, (int)(24 - 12 * off)));
      { char l[12]; if (e < 0) snprintf(l, sizeof l, cp->comics ? "Comic" : "Show"); else if (cp->comics) l[0] = 0; else snprintf(l, sizeof l, "%d", ec_uses[e]); // (of the comics, no more are known than were looked at)
        const int lw = text_w(13, l);
        text_fit(cx + 15, cy + 29, with_alpha(TEXT, (int)(255 - 125 * off)), 16, e < 0 ? cat_.l[~e].title : cat_.tags.name[e], (int)cw - 52 - 15 - 8 - lw);
        text(cx + cw - 52 - lw, cy + 28, with_alpha(TEXT, (int)(150 - 50 * off)), 13, l); }
      { GROUP(0, 0, sink(key_of(PK(33), tag, 4), down && eye), cx + cw - 26, cy + ch / 2, 1);
        if (off < 1) icon_sc("eye", cx + cw - 26, cy + ch / 2, 0.75f, with_alpha(TEXT, (int)(150 * (1 - off))));
        if (off > 0) icon_sc("eye_off", cx + cw - 26, cy + ch / 2, 0.75f + 0.2f * sinf(3.14159f * off), with_alpha(ACC2, (int)(255 * off))); }
      if (k == ec_sel && !ec_free) focus_ring_round(cx, cy, cw, ch, 14);
      if (win_up > 0.5f && in.tap && in.tap_y > ly && in.tap_y < ly + EC_SEEN && hit((int)cx, (int)cy, (int)cw, (int)ch)) { ec_sel = k; if (in.tap_x > cx + cw - 56) flip = k; else go = k; in.tap = 0; }
    }
  }
  if (hi > 0) { const float bh = fmaxf(36, EC_SEEN * EC_SEEN / (hi + EC_SEEN)); rrect_round(x + w - 13, ly + (EC_SEEN - bh) * cv_01(ec_y / hi), 4, bh, 2, with_alpha(TEXT, 80)); }
  text_center(W / 2, y + h - 15, with_alpha(TEXT, 170), 13, "\u2715 Open    \u25a1 Hide or show    \u25b3 Next list    \u24c1 \u24c7 Jump");
  win_done(24);
  if (go < 0 && flip < 0 && to < 0 && (away(x, y, w, h) || (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_START)))) { ec_on = 0; in.tap = 0; ep_stale |= ec_changed; ep_fresh_list |= ec_changed; sfx(SFX_CLOSE); return; }
  in.pressed |= stick_dirs();
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_CROSS | SCE_CTRL_SQUARE)) {
    if (ec_free && ec_n) { // (from what's in sight on)
      const int a = (int)ceilf(ec_y / EC_H) * EC_COLS, b = (int)((ec_y + EC_SEEN) / EC_H) * EC_COLS - 1;
      if (ec_sel < a) ec_sel = a; else if (ec_sel > b) ec_sel = b;
      if (ec_sel >= ec_n) ec_sel = ec_n - 1;
      if (ec_sel < 0) ec_sel = 0;
      ec_go.v = ec_v; ec_free = 0; ec_v = 0;
    }
    int s = ec_sel;
    if (in.pressed & SCE_CTRL_UP) s = s >= EC_COLS ? s - EC_COLS : s;
    else if (in.pressed & SCE_CTRL_DOWN) s = s / EC_COLS < rows - 1 ? s + EC_COLS : s;
    else if (in.pressed & SCE_CTRL_LEFT) s = s % EC_COLS ? s - 1 : s;
    else if (in.pressed & SCE_CTRL_RIGHT) s = s % EC_COLS < EC_COLS - 1 && s + 1 < ec_n ? s + 1 : s;
    else if (in.pressed & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) {
      const int d = in.pressed & SCE_CTRL_RTRIGGER ? 1 : -1;
#define EC_FIRST(k) toupper((unsigned char)cat_.tags.name[ec_l[k]][0])
      if (ec_tab != EC_NAMES || !ec_n) s += d * 7 * EC_COLS;
      else if (d > 0) { while (s < ec_n - 1 && EC_FIRST(s) == EC_FIRST(ec_sel)) s++; } // (to the next letter, or the start of this one or of the one before)
      else { if (s > 0) s--; while (s > 0 && EC_FIRST(s - 1) == EC_FIRST(s)) s--; }
#undef EC_FIRST
    } else if (ec_n) { if (in.pressed & SCE_CTRL_CROSS) go = ec_sel; else flip = ec_sel; }
    if (s >= ec_n) s = ec_n - 1;
    if (s < 0) s = 0;
    if (s != ec_sel) { ec_sel = s; sfx(SFX_TICK); } else if (go < 0 && flip < 0) sfx_bump();
  } else if (in.pressed & SCE_CTRL_TRIANGLE) to = (ec_tab + 1) % 3;
  if (to >= 0 && to != ec_tab) { ec_list(to, to > ec_tab ? 1 : -1); sfx(SFX_TAB); }
  else if (flip >= 0) ec_flip(ec_l[flip]);
  else if (go >= 0) {
    const int e = ec_l[go];
    if (ec_hidden(e)) { sfx_bump(); say("It's hidden: \u25a1, or its eye, shows it again"); return; }
    ec_on = 0; ep_stale |= ec_changed; ep_fresh_list |= ec_changed;
    if (e < 0) { sfx(SFX_SELECT); ep_ask(DO_SHOW, ~e); return; }
    ep_tag_go(e); ep_zone = EZ_ROWS; ep_open = 1; ep_free = 0;
  }
}
// A card held still (or △ on it): what can be done with it
static void draw_ep_menu(void) {
  const int k = cat_slug(eq_slug), w = ew_of(eq_slug);
  if ((eq_kind == 1 && k < 0) || (eq_kind == 2 && w < 0)) { eq_on = 0; return; }
  const char *poster = k >= 0 ? cat_.l[k].poster : ew_poster(w), *title = k >= 0 ? cat_title(k) : ew_title(w);
  enum { M_PLAY_, M_PAGE, M_FAV, M_OFF, M_HIDE, M_GONE };
  static const int SETS[2][6] = {{M_PLAY_, M_PAGE, M_FAV, M_OFF, M_HIDE, -1}, {M_PLAY_, M_PAGE, M_FAV, M_GONE, -1}};
  const int *set = SETS[eq_kind - 1], fav = ep_is_fav(eq_slug);
  int n = 0; while (n < 6 && set[n] >= 0) n++;
  const int ih = 46, pw = 440, ph = 100 + n * ih + 14, px = (W - pw) / 2, py = H - ph - 18;
  WINDOW(115, GO_DOWN, px, py, pw, ph);
  popup_backdrop(110, win_up);
  glass_ex(px, py, pw, ph, 1, 22);
  { vita2d_texture *t = ep_small(poster); round_exp = 2; if (t) draw_cover_round(t, px + 18, py + 14, 52, 76, 8, 0xFFFFFFFFu); else rrect_round(px + 18, py + 14, 52, 76, 8, SURF); round_exp = 3.5f; }
  { const float e = win_item(0); GROUP(16 * (1 - e), 0, 1, 0, 0, e);
    bold(px + 86, py + 46, TEXT, 18, title, pw - 106);
    char l[96];
    if (w >= 0) ew_words(w, l, sizeof l); else ep_facts(&cat_.l[k], l, sizeof l);
    text_fit(px + 86, py + 70, with_alpha(TEXT, 180), 14, l, pw - 106); }
  int act = -1;
  { const float ly = py + 100 + follow_from(key_of(PK(28), 50, 1), eq_sel, eq_sel, 0.42f) * ih;
    SOFT(ly != floorf(ly)); rrect_round(px + 10, ly, pw - 20, ih - 6, 14, with_alpha(set[eq_sel] >= M_HIDE ? ACC2 : ACC, (int)(60 * win_item(1)))); }
  for (int i = 0; i < n; i++) {
    const int cm = cp->comics;
    const char *const IC[] = {cm ? "book" : "play_fill", "info", "heart", "save", "eye_off", "xmark"};
    const char *lab[] = {cm ? w >= 0 ? "Go on reading" : "Read" : w >= 0 ? "Resume" : "Play", cm ? "Chapters and details" : "Episodes and details", fav ? "Remove from Favourites" : "Add to Favourites", "Make available offline", cm ? "Hide this comic" : "Hide this show", cm ? "Remove from Continue reading" : "Remove from Continue watching"};
    const float iy = py + 100 + i * ih, e = win_item(1 + i);
    const unsigned col = set[i] >= M_HIDE ? ACC2 : TEXT;
    GROUP(0, 14 * (1 - e), sink(key_of(PK(28), 52 + i, 1), touch_on(px + 10, iy, pw - 20, ih - 6)), px + pw / 2.0f, iy + ih / 2.0f, e);
    icon_sc(set[i] == M_FAV && fav ? "heart_fill" : IC[set[i]], px + 36, iy + (ih - 6) / 2.0f, 0.85f, set[i] == M_FAV && fav ? ACC : col);
    text(px + 62, iy + 26, col, 16, lab[set[i]]);
    if (i == eq_sel) focus_ring_round(px + 10, iy, pw - 20, ih - 6, 14);
    if (win_up > 0.5f && hit(px + 10, (int)iy, pw - 20, ih - 6)) { eq_sel = i; act = i; }
  }
  win_done(22);
  if (act < 0 && (away(px, py, pw, ph) || (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE)))) { eq_on = 0; sfx(SFX_CLOSE); return; }
  if (act < 0) act = row_pick(&eq_sel, n);
  if (act < 0) return;
  eq_on = 0; in.tap = 0;
  switch (set[act]) {
    case M_PLAY_: if (eq_kind == 2) ep_ask(DO_WATCH, w); else ep_ask(DO_PLAY, k); break;
    case M_PAGE: if (cp->comics) ep_ask(DO_PAGE, k >= 0 ? k : -1 - w); else sp_open(k, w >= 0 ? &watch[w] : NULL, 0, 0); break;
    case M_FAV: efav_toggle(eq_slug, title, poster); break;
    case M_OFF: ep_ask(DO_OFF, k); break;
    case M_HIDE: { char p[300]; snprintf(p, sizeof p, "%s%s", cp->kind, eq_slug); vbh_add_key(p); ep_stale = 1; sfx(SFX_DELETE); say("Hidden. It's in Categories, under Hidden"); break; }
    case M_GONE: if (cp->comics) cm_read_drop(w); else watch_drop(w); sfx(SFX_DELETE); break;
  }
}

// ---------- the banner, the sections, the top ----------
static float hero_here = 1; // (how much of it has taken the place of what stood there till it was known)
static int hero_btn(int b, float x, float y, float w, const char *ic) { // (one of the square ones beside Play)
  const float c = ep_come(4 + b) * cv_part(hero_here, 0.12f * b, 1);
  GROUP(0, 16 * (1 - c), 0.8f + 0.2f * c, x + w / 2, y + w / 2, c);
  square_btn(x, y, w, b == 1 ? NULL : ic, TEXT, touch_on(x, y, w, w), ep_zone == EZ_HERO && ep_btn == b && !ep_free);
  if (b == 1 && nep_feat) ep_heart(key_of(PK(34), show_key(ep_feat[ep_hero]) & 4095, 6), x + w / 2, y + w / 2, 0.85f, ep_is_fav(cat_.l[ep_feat[ep_hero]].slug));
  return ep_tap(x, y, w, w);
}
static void hero_picture(int k, float x, float y, float a, int ask) {
  if (k < 0 || a <= 0) return;
  EPic *e = ep_wide(k, NULL, EP_HERO, ask);
  vita2d_texture *t = epic_tex(e), *s = t && epic_in(e) >= 1 ? NULL : ep_small(cat_.l[k].poster);
  GROUP(0, 0, 1, 0, 0, a);
  if (s) { // (till it's here: its poster, large and dark, as a hint of it)
    draw_cover(s, W - 560 + x, y, 560, EHP_H, RGBA(110, 105, 115, 255));
    grad(W - 560 + x, y, 400, EHP_H, VB_BG, 255, 0, 1); grad(W - 560 + x, y + EHP_H - 230, 560, 231, VB_BG, 0, 255, 0);
  }
  if (t) draw_cover(t, x, y, W, EHP_H, RGBA(255, 255, 255, (int)(255 * epic_in(e)))); // (whatever size it came in)
}
// ----- its name, as it writes it itself -----
// Where the logo its makers gave it is to be had: 0, nowhere that's known. *foreign: it's in Japanese letters: its name is said beside it
static int ep_logo_at(int k, char *u, size_t cap, int *foreign) {
  *foreign = 0;
  if (cat_jav(k)) return 0;
  const LvCatShow *s = &cat_.l[k];
  const LvShow *i = cat_info(k);
  const int id = cp->comics ? strncmp(s->slug, "al/", 3) ? 0 : atoi(s->slug + 3) : i ? i->id : 0;
  if (lv_logo_known(id, u, cap, foreign)) return 1;
  const char *page = cp->comics ? s->logo : i ? i->site : NULL;
  if ((!page || !page[0]) && !cp->comics && tmdb_on() && !cat_never(k)) { // (looked up by its names, as many as fit: core/tmdb.h)
    size_t n = (size_t)snprintf(u, cap, LV_TMDB "%d|%s", i && i->year ? i->year : s->year, cat_title(k));
    for (const char *a = i && n < cap ? i->alt : ""; *a; ) {
      const size_t l = strcspn(a, "|");
      if (l && n + l + 1 < cap) { u[n++] = '|'; memcpy(u + n, a, l); n += l; u[n] = 0; }
      a += l; if (*a) a++;
    }
    return n < cap;
  }
  if (!page || !page[0]) return 0;
  *foreign = !cp->comics;
  return (size_t)snprintf(u, cap, "%s" LV_LOGO_OF, page) < cap;
}
static void ep_title_at(int k, unsigned tint, char *u, size_t cap) { // (the address of one lettered for it: ep_letter)
  const LvCatShow *s = &cat_.l[k];
  char t[200], code[LV_JAV_CODE];
  snprintf(t, sizeof t, "%s", cat_title(k));
  if (cat_jav(k)) { // (a film's: who's in it, its code under that)
    lv_jav_code_of(s->slug, code);
    const char *who = strncmp(s->title, code, strlen(code)) ? s->title : s->title + strlen(code);
    while (*who == ' ') who++;
    snprintf(t, sizeof t, "%s%s%s", who, *who ? ": " : "", code);
  }
  lv_utf8_whole(t);
  snprintf(u, cap, EP_TITLE "%d:%06x|%s", lv_letter_style(s->genres, t), tint, t);
}
// (both, worked out once and kept: they're texts of a few hundred letters, and one's name is drawn in every frame. For as long as
//  what's known of the shows, and the page's list, are what they were)
typedef struct { unsigned of, cat, shows, built, tint, used, tmdb, logo_key, white_key, own_key; int comics, foreign; char logo[300], white[420], own[420]; } NameAt; // (logo: "" where none's to be had. white, own: lettered in white, in that tint)
static const NameAt *ep_name_at(int k, unsigned tint) {
  static NameAt kept[24]; // (the banner's three, the chosen one and those round it, on two pages)
  const unsigned of = show_key(k), shows = (unsigned)flag_get(shows_ver), built = ep_built;
  NameAt *n = &kept[0];
  for (int i = 0; i < COUNT(kept); i++) {
    NameAt *q = &kept[i];
    if (q->used && q->of == of && q->comics == cp->comics && q->cat == cat_ver && q->shows == shows && q->built == built && q->tmdb == tmdb_ver) { n = q; break; }
    if ((int)(q->used - n->used) < 0) n = q;
  }
  if (!n->used || n->of != of || n->comics != cp->comics || n->cat != cat_ver || n->shows != shows || n->built != built || n->tmdb != tmdb_ver) {
    *n = (NameAt){.of = of, .cat = cat_ver, .shows = shows, .built = built, .tmdb = tmdb_ver, .comics = cp->comics};
    if (!ep_logo_at(k, n->logo, sizeof n->logo, &n->foreign)) n->logo[0] = 0;
    ep_title_at(k, 0xFFFFFF, n->white, sizeof n->white);
    n->logo_key = (unsigned)addr_key(n->logo); n->white_key = (unsigned)addr_key(n->white);
  }
  if (tint && n->tint != tint) { n->tint = tint; ep_title_at(k, tint, n->own, sizeof n->own); n->own_key = (unsigned)addr_key(n->own); }
  n->used = drawn_no | 1;
  return n;
}
// Which card is chosen, and whether it's one of many on the way to another: the D-pad held, a card every few frames
static struct { unsigned key, at, before; int dx, dy, row, col; } ep_on_card;
static int ep_passing(void) { return ep_on_card.at - ep_on_card.before < 14 && now_at() - ep_on_card.at < 9; }
// That logo; or, with none to be had, one lettered in its banner's own colour, in white till that's here: drawn with its left foot at
// x, y. What's there first is shown first, and gives way softly to what's better. How much is left for its plain name to show
static Named ep_name(int k, float x, float y, int size, int ask) { // (ask: 1 on a card, whose plain name stays till one of them is here, 2 where it's the page's heading)
  const unsigned WAIT = size != EP_MARK ? 50 : ask == 1 ? 40 : 24;
  Named o = {1, 0, 0, 0};
  if (k < 0 || k >= cat_.n || lean() || cm_untitled) return o;
  const unsigned key = show_key(k) & 4095;
  const int h = EP_SIZE[size].h;
  const NameAt *at = ep_name_at(k, 0);
  const int foreign = at->foreign;
  EPic *is[3] = {0};
  const int passed = ask == 1 && size == EP_MARK && at->logo[0] && ep_passing(); // (on the way to another: no logo's looked up for that)
  if (at->logo[0]) is[0] = epic_by(at->logo_key, at->logo, size, 0, passed ? 0 : ask);
  const int waits = is[0] ? is[0]->st != 2 && is[0]->st != 3 && (!is[0]->since || now_at() - is[0]->since < WAIT) : passed;
  const int soon = ask && (!waits || (is[0] && is[0]->since && now_at() - is[0]->since > 12)); // (lettered meanwhile: there as soon as the wait's over)
  if (!is[0] || is[0]->st != 2 || epic_in(is[0]) < 1) {
    const EPic *pic = ep_wide(k, NULL, EP_HERO, 0);
    if (size == EP_MARK && !(pic && pic->st == 2 && pic->tint)) pic = ep_wide(k, NULL, EP_CARD, 0);
    const unsigned tint = pic && pic->st == 2 ? pic->tint : 0;
    if (tint) { const NameAt *own = ep_name_at(k, tint); is[1] = epic_by(own->own_key, own->own, size, 0, soon); }
    // (one beside the chosen one has time: its colour first, if its picture's on the way)
    const int colour = ep_naming == 2 && pic && pic->st != 3 && (!pic->since || now_at() - pic->since < 90);
    if (!is[1] || is[1]->st != 2 || epic_in(is[1]) < 1) is[2] = epic_by(at->white_key, at->white, size, 0, soon && !tint && !colour);
  }
  const float show = on_off(key_of(PK(35), key, size), !waits && !(is[0] && is[0]->st == 2));
  for (int i = 0; i < 3 && o.left > 0; i++) {
    vita2d_texture *t = epic_tex(is[i]);
    if (!t) continue;
    if (cp->comics) cm_step(CN_NAME);
    const float a = epic_in(is[i]) * (i ? cv_01(show) : 1);
    if (!o.high && a > 0) { o.high = h - EPG_RIM - is[i]->top; o.wide = is[i]->wide - EPG_RIM; o.foreign = !i && foreign; }
    vita2d_draw_texture_tint(t, x - EPG_RIM, y - h + EPG_RIM, RGBA(255, 255, 255, (int)(255 * a * o.left)));
    o.left *= 1 - a;
  }
  const EPic *last = is[1] ? is[1] : is[2];
  const int never = !waits && (!last || last->st == 3 || (last->st != 2 && last->since && now_at() - last->since > WAIT));
  const unsigned since = is[0] ? is[0]->since : last ? last->since : 0;
  const int slow = size == EP_MARK && (ask == 1 || (since && now_at() - since > 14)); // (a show's page opened quickly: its plain name meanwhile, not a gap)
  o.left *= cv_01(on_off(key_of(PK(35), key, size + 16), (never || slow) && !o.high));
  return o;
}

// How long each stays, by itself, and how long the next is on its way
#define HERO_STAY 360
#define HERO_LONG 42
static float hero_far(void) { const float u = run(ep_hero_at, ep_hero_from > 0 ? 26 : HERO_LONG); return ep_hero_from > 0 ? cv_mix(ep_hero_from, 1, cv_out3(u)) : cv_glide(u, 5.5f); }
static EPic *hero_next(void) { return nep_feat > 1 ? ep_wide(ep_feat[(ep_hero + 1) % nep_feat], NULL, EP_HERO, 0) : NULL; }
static float hero_time(void) { // (how much of its time is up)
  const unsigned a = frame_no - cp->ep_idle, b = frame_no - ep_hero_at;
  return eco_on || nep_feat < 2 ? 1 : cv_01((a < b ? a : b) / (float)HERO_STAY);
}
// What stands on the banner: its name and what it is. in_: how much of it's here; dx: how far along
static void hero_words(int k, float in_, float dx, float at, int ask, int named) { // (named: 0, its name's drawn elsewhere)
  if (k < 0 || k >= cat_.n || in_ <= 0) return;
  const LvCatShow *s = &cat_.l[k];
  const char *title = cat_title(k);
  const int score = cat_score(k), maxw = 620;
  const float x = 28, y = 168, a = in_ * (1 - cv_01((at - 60) / 200));
  Named nm = {0};
  if (named) {
    const float c = ep_come(1);
    GROUP(dx + 46 * cp->ep_in_dir * (1 - c), -at, 1, 0, 0, a * c);
    nm = ep_name(k, x, y, EP_LOGO, ask);
    if (nm.left > 0.01f) { // (plain, as large as fits; two lines of the smallest)
      GROUP(0, 0, 1, 0, 0, nm.left);
      const int px = title_w(40, title) <= 560 ? 40 : title_w(32, title) <= 560 ? 32 : 26;
      short en[2]; const int n = px > 26 ? 1 : in_lines(TITLE, title, 26, 560, 2, en);
      if (n == 2) { char l[200]; snprintf(l, sizeof l, "%.*s", en[0], title); bold(x, y - 34, TEXT, 26, l, 560); bold(x, y - 4, TEXT, 26, title + en[0] + 1, 560); }
      else bold(x, y - 5, TEXT, px, title, 560);
    }
  }
  const float c = ep_come(3);
  GROUP(dx * 1.25f + 46 * cp->ep_in_dir * (1 - c), -at, 1, 0, 0, a * a * c);
  char l[200], f[64];
  float to = x;
  if (nm.foreign) { const float w = fminf(300, title_w(16, title)); bold(to, y + 21, TEXT, 16, title, 300); to += w + 14; }
  ep_facts(s, f, sizeof f);
  if (score > 0) snprintf(l, sizeof l, "%s%s\u2605 %d%%", f, f[0] ? " \u00b7 " : "", score); else snprintf(l, sizeof l, "%s", f);
  text_fit(to, y + 21, nm.foreign ? with_alpha(TEXT, 205) : TEXT, 16, l, x + maxw - to); to += text_w(16, l) + (l[0] ? 14 : 0);
  if (x + maxw - to > 60) text_fit(to, y + 21, DIM, 15, s->genres, x + maxw - to);
}
// Play, and what else can be done with it: what's pressed, or -1 (still: it isn't on its way to another)
static int hero_buttons(int k, float at, int still) {
  const int x = 28, wk = ew_at(k);
  const float by = 204;
  char l[160];
  if (cp->comics) snprintf(l, sizeof l, "%s", wk >= 0 ? "Go on reading" : "Read");
  else if (wk >= 0) snprintf(l, sizeof l, lv_jav_is(watch[wk].slug) ? "Resume" : "Resume episode %d", watch[wk].ep); else snprintf(l, sizeof l, "Play");
  static char was[48]; static unsigned was_at;
  if (strcmp(was, l)) { was_at = was[0] ? now_at() : 0; snprintf(was, sizeof was, "%.47s", l); }
  const int bw = (int)(follow_from(key_of(PK(28), 62, 1), text_w(18, l) + 72, text_w(18, l) + 72, 0.34f) + 0.5f); // (they stay where they are, whatever goes by: only Play's words may be others)
  {
    const float in_ = ep_come(4) * hero_here;
    GROUP(0, 16 * (1 - in_), sink(key_of(PK(28), 60, 1), touch_on(x, by, bw, 48)) * (0.9f + 0.1f * in_), x + bw / 2, by + 24, in_);
    rrect(x, by, bw, 48, 13, RGBA(255, 255, 255, 255));
    if (cp->comics) icon_sc("book", x + 28, by + 24, 0.78f, RGBA(16, 10, 14, 255)); else vc_tri(x + 27, by + 24, 7.5f, RGBA(16, 10, 14, 255));
    const unsigned c = RGBA(16, 10, 14, (int)(255 * cv_out2(run(was_at, 16))));
    text(x + 48, by + 30, c, 18, l); text(x + 49, by + 30, c, 18, l);
    if (ep_zone == EZ_HERO && ep_btn == 0 && !ep_free) focus_ring_box(x, by, bw, 48, 13);
  }
  // (a tap: where it's drawn, moved with the page)
  static const char *IC[4] = {"", "heart", "save", "chev_r"};
  int act = -1;
  in.tap_y += (int)at; in.down_y += (int)at;
  if (in.tap && in.tap_y - at > ep_top() && hit(x, (int)by, bw, 48)) act = 0;
  for (int b = 1; b < 4; b++) if (hero_btn(b, x + bw + 10 + (b - 1) * 58, by, 48, IC[b])) act = b;
  if (act < 0 && in.tap && in.tap_y - at > ep_top() + 8 && in.tap_y < by - 8 && still) act = 3; // (the picture itself: its page)
  in.tap_y -= (int)at; in.down_y -= (int)at;
  return act;
}
static void hero_pills(void) { // (which of them it is, and how much of its time is up)
  if (nep_feat < 2) return;
  static float up; static int of;
  const float t = hero_time();
  if (of != ep_hero + (cp->comics ? 64 : 0) || t >= up) up = of != ep_hero + (cp->comics ? 64 : 0) ? 0 : t; else glide(&up, t, 0.25f, 0.01f);
  of = ep_hero + (cp->comics ? 64 : 0);
  float px = 28;
  for (int i = 0; i < nep_feat; i++) {
    const float on = cv_01(on_off(key_of(PK(28), 70 + i, 1), i == ep_hero)), w = 7 + 21 * on;
    rrect_round(px, 272, w, 5, 2.5f, RGBA(255, 255, 255, 70));
    if (on > 0.02f) rrect_round(px, 272, fmaxf(5, w * (i == ep_hero ? up : 1)), 5, 2.5f, RGBA(255, 255, 255, (int)(230 * on)));
    px += w + 7;
  }
}
static void ep_draw_hero(float at) { // (it goes away with the page, its picture a little slower)
  if (at > 420) return;
  hero_drawn[cp->comics] = drawn_no;
  const float py = at > 0 ? -floorf(at * 0.6f) : 0, gone = cv_01(at / 380);
  hero_here = cv_01(on_off(key_of(PK(28), 77, 1), nep_feat > 0));
  if (hero_here < 1 && (nep_feat || ep_feat_more) && !cp->comics) { // (which of them have a banner is being asked)
    GROUP(0, -at, 1, 0, 0, (1 - cv_01((at - 60) / 200)) * (1 - hero_here));
    skeleton(28, 92, 400, 60, 9); skeleton(28, 174, 230, 15, 7); skeleton(28, 206, 118, 48, 13);
  }
  if (!nep_feat) return;
  // from the one before, or, under a finger, from this one to the one it's drawing in: how far, and which way
  const int k = ep_feat[ep_hero], n = nep_feat;
  int from = ep_was_hero < cat_.n ? ep_was_hero : -1, to = k, dir = ep_hero_dir < 0 ? -1 : 1;
  float p = hero_far();
  if (ep_pull != 0 && n > 1) { from = k; dir = ep_pull < 0 ? 1 : -1; to = ep_feat[(ep_hero + dir + n) % n]; p = cv_01(fabsf(ep_pull) / W); }
  if (from == to) from = -1;
  {
    // (drawn down past the page's top, it grows; coming in, it settles back into its size; under a finger, it comes a little nearer)
    const float near = 1 + (at < 0 ? -at / EHP_H : 0) + 0.09f * (1 - ep_come(0)) + 0.014f * cv_01(on_off(key_of(PK(28), 63, 1), touch_on(0, ep_top(), W, 190 - at)));
    SOFT(p < 1 || near != 1);
    GROUP(0, 0, near, W / 2, at < 0 ? 0 : py + EHP_H / 2, 1);
    const int away = !page_behind && ep_spot_put(SPOT_HERO, show_key(to), 1, 0, py, W, EHP_H) && !cp->comics;
    if (away) ;
    else if (p >= 1) hero_picture(to, 0, py, 1 - gone, 2);
    else if (from < 0) hero_picture(to, 0, py, cv_out2(p) * (1 - gone), 2);
    else { // (side by side, the right one over the left: that one's left behind at a third of its speed, going dark, under a soft edge)
      const int over = dir > 0 ? to : from, under = dir > 0 ? from : to;
      const float q = dir > 0 ? p : 1 - p, x = W * (1 - q);
      hero_picture(under, -0.34f * W * q, py, (1 - gone) * (1 - 0.62f * q), under == to ? 2 : 0);
      grad(x - 150, py, 150, EHP_H, VB_BG, 0, 255, 1); vita2d_draw_rectangle(x, py, W - x, EHP_H, VB_BG);
      hero_picture(over, x, py, 1 - gone, over == to ? 2 : 0);
    }
  }
  {
    SOFT(p < 1);
    // (their words go faster than they do: out first, then in, the name ahead of the rest)
    if (p < 1 && from >= 0) hero_words(from, 1 - cv_part(p, 0, 0.42f), -dir * 0.62f * W * p, at, 0, 1);
    hero_words(to, p >= 1 ? 1 : cv_soft(cv_part(p, 0.3f, 0.86f)), p >= 1 ? 0 : dir * 300 * (1 - p), at, 2, 1);
  }
  GROUP(0, -at, 1, 0, 0, 1 - cv_01((at - 60) / 200));
  const int act = hero_buttons(k, at, p >= 1);
  hero_pills();
  ep_from_soft = 0;
  if (cp->comics && !page_behind && (ep_zone == EZ_HERO || act >= 0) && p >= 1) { ep_from = on_screen(W - 292, 24 - at * 0.6f, 204, 291); ep_from_at = drawn_no; ep_from_soft = 1; }
  if (act >= 0) { in.tap = 0; ep_zone = EZ_HERO; if (act < 4) ep_btn = act; ep_ask(act == 0 ? DO_PLAY : act == 1 ? DO_FAV : act == 2 ? DO_OFF : DO_SHOW, k); }
}
// A finger drawn across it takes it along, and lets it go on, or back
static void hero_pull(int lock, int may) {
  const int mine = nep_feat > 1 && in.down_y < 290 - ep_y && in.down_y > ep_top();
  if (may && in.touching && ep_lock == 1 && mine) {
    if (!cp->ep_pulled) { cp->ep_pulled = 1; cp->ep_pull0 = (ep_pull != 0 ? ep_pull : ep_hero_dir * (1 - hero_far()) * W) - (in.tx - in.down_x); }
    const float x = cp->ep_pull0 + in.tx - in.down_x;
    ep_pull = fmaxf(-W + 1, fminf(W - 1, x == 0 ? 0.01f : x));
    live();
  } else if (cp->ep_pulled) {
    cp->ep_pulled = 0;
    const int dir = ep_pull < 0 ? 1 : -1, fast = fabsf(in.fvx) > 4 ? in.fvx < 0 ? 1 : -1 : 0;
    const float far = cv_01(fabsf(ep_pull) / W);
    if (may && in.flicked && lock == 1 && (fast ? fast == dir : far > 0.3f)) { ep_hero_go(ep_hero + dir, dir); ep_hero_from = fmaxf(0.001f, far); sfx(SFX_TICK); }
  }
  if (!cp->ep_pulled && ep_pull != 0) { glide(&ep_pull, 0, 0.28f, 0.5f); if (ep_pull == 0) ep_hero_at = now_at() - HERO_LONG; }
}
static void ep_draw_tabs(float at, int lock) {
  const float y = ep_rows_y() - 34 - at, come = ep_come(6);
  if (y > H || y < -40) return;
  GROUP(0, 18 * (1 - come), 1, 0, 0, come);
  static float xs[COUNT(ep_secs) + 1];
  const float cw = text_w(15, "Categories") + 50; // (the button before them all)
  float all = cw + 22;
  for (int k = 0; k < nep_secs; k++) { xs[k] = all; all += text_w(17, ep_secs[k].name) + 28 + (sec_genre(ep_secs[k].code) ? 27 : 0); }
  xs[nep_secs] = all;
  const int cur = sec_at(ep_sec), held = in.touching && ep_lock == 1 && in.down_y > y - 22 && in.down_y < y + 26;
  const float hi = fmaxf(0, all - 28 + 56 - W);
  static int mine;
  if (held) { scroll_drag(&ep_tx, -in.drag_dx, hi); ep_tvx = 0; ep_tfree = mine = 1; }
  else if (mine) { mine = 0; if (in.flicked && lock == 1) ep_tvx = -in.fvx * 1.4f; }
  if (!held && ep_tfree) scroll_run(&ep_tx, &ep_tvx, hi);
  else if (!held) { ep_txs.x = ep_tx; ep_tx = spring(&ep_txs, ep_catb && ep_zone == EZ_TABS ? 0 : fmaxf(0, fminf(xs[cur] - 300, hi)), 0.26f, 1, 0.1f); }
  const float x0 = 28 - floorf(ep_tx + 0.5f);
  Spring l = cp->ep_tl, r = cp->ep_tr;
  const float tl = xs[cur], tr = xs[cur + 1] - 28;
  if (!cp->ep_tseen) { l = (Spring){tl, 0}; r = (Spring){tr, 0}; cp->ep_tseen = 1; }
  { const int right = tl > l.x; spring(&l, tl, right ? 0.24f : 0.4f, 1, 0.2f); spring(&r, tr, right ? 0.4f : 0.24f, 1, 0.2f); }
  cp->ep_tl = l; cp->ep_tr = r;
  if (cat_.tags.n && x0 + cw > 0) {
    const float on = on_off(key_of(PK(28), 299, 1), ec_on);
    GROUP(0, 0, sink(key_of(PK(28), 299, 2), touch_on(x0, y - 18, cw, 36)), x0 + cw / 2, y, 1);
    rrect_round(x0, y - 17, cw, 34, 17, mix_col4(RGBA(255, 255, 255, 34), ACC, on));
    icon_sc("tag", x0 + 21, y, 0.62f, mix_col(TEXT, RGBA(20, 12, 16, 255), cv_part(on, 0.4f, 0.6f))); text(x0 + 36, y + 5, mix_col(TEXT, RGBA(20, 12, 16, 255), cv_part(on, 0.4f, 0.6f)), 15, "Categories");
    if (ep_catb && ep_zone == EZ_TABS && !ep_free) ep_ring = (typeof(ep_ring)){x0, y - 17, cw, 34, 17, 1};
    if (ep_tap(x0, y - 22, cw, 46)) { in.tap = 0; ec_open(); }
  }
  for (int k = 0; k < nep_secs; k++) {
    const float x = x0 + floorf(follow_from(key_of(PK(28), 400 + ep_secs[k].code, 1), xs[k], xs[k], 0.3f) + 0.5f), w = xs[k + 1] - xs[k] - 28;
    if (x > W || x + w < 0) continue;
    const float on = on_off(key_of(PK(28), 300 + ep_secs[k].code, 1), k == cur);
    const float tx = sec_genre(ep_secs[k].code) ? x + 27 : x;
    if (tx > x) icon_sc(sec_icon(ep_secs[k].code), x + 10, y, 0.95f + 0.08f * on, mix_col(DIM, ACC, on));
    text(tx, y + 6, mix_col(DIM, TEXT, on), 17, ep_secs[k].name);
    if (on > 0.4f) text(tx + 1, y + 6, with_alpha(TEXT, (int)(255 * cv_01(on))), 17, ep_secs[k].name);
    if (k == cur && ep_zone == EZ_TABS && !ep_catb && !ep_free) ep_ring = (typeof(ep_ring)){x - 12, y - 18, w + 24, 36, 14, 1};
    if (ep_tap(x - 12, y - 22, w + 24, 46)) { in.tap = 0; ep_zone = EZ_TABS; ep_sec_go(ep_secs[k].code); }
  }
  SOFT(l.x != tl || r.x != tr);
  rrect_round(x0 + l.x, y + 14, r.x - l.x, 3, 1.5f, ACC);
}
static void ep_ask_words(void) { sfx(SFX_OPEN); ime_start(25, cp->comics ? "Search the comics" : "Search the episodes", ep_words, 0); }
static int ep_header(float at) { // (1: the page has changed)
  const float hy = -72 * chrome_hide, hu = wfly.phase == FLY_HOME && !sp.on ? cv_out2(run(wfly.at, 16)) : 1; // (back from the full view: it comes in again)
  if (chrome_hide >= 1) return 0;
  PN0();
  GROUP(-turn_aside(), hy - 30 * (1 - hu), 1, 0, 0, hu);
  const float gk = cv_01((at - 20) / 80.0f);
  if (gk > 0) { vita2d_draw_rectangle(0, 0, W, 64, RGBA(16, 12, 18, (int)(228 * gk))); vita2d_draw_rectangle(0, 64, W, 1, with_alpha(TEXT, (int)(24 * gk))); }
  { // (its name, as Settings has its own, in the room a source's button has on the other pages)
    const char *const name = cp->comics ? "Comics" : "Episodes";
    int ts = 34;
    while (ts > 20 && text_w(ts, name) > KINDS_X - 34) ts--;
    page_title_ts(18, 41, ts, name, cp->comics ? 3 : 2, -1, 0, 255);
  }
  PN("page: its name");
  kind_buttons(KINDS_X, 10, cp->comics ? 3 : 2);
  PN("page: kinds");
  if (screen != ep_screen()) return 1;
  const int bx = W - 16 - 46, sx = bx - 54;
  { // (the main source: its logo, small; the window with all of them behind it)
    GROUP(0, 0, sink(key_of(PK(28), 61, 2), touch_on(sx, 9, 46, 46)), sx + 23, 32, 1);
    rrect(sx, 9, 46, 46, 13, mix_col(SURF2, TEXT, 0.06f));
    if (nes && es_place(es_ord[0]) >= 0) es_logo(es_ord[0], sx + 9, 18, 28); else icon("gear", sx + 23, 32, TEXT);
  }
  if (hit(sx - 4, 5, 54, 54) && in.tap_y < 62) { in.tap = 0; es_open(); }
  { GROUP(0, 0, sink(key_of(PK(28), 61, 1), touch_on(bx, 9, 46, 46)), bx + 23, 32, 1); rrect(bx, 9, 46, 46, 13, mix_col(SURF2, TEXT, 0.06f)); icon("search", bx + 23, 32, TEXT); }
  if (hit(bx - 4, 5, 54, 54) && in.tap_y < 62 && !ime_open) { in.tap = 0; ep_ask_words(); }
  return 0;
}

// ---------- the page ----------
static void ep_open_page(void) { // (from the Browser's kinds, or a source chosen as the main one)
  cp = &cat_pages[0];
  es_look();
  wvgrid = -1;
  vb_cur = nes ? es_vsrc(es_ord[0]) : -1;
  lv_net_warm();
  screen = S_VIDEOS;
}
static float ep_height(void) { // (its last place)
  const float all = ep_has_rows() ? er_y(nep_rows, 0) : eg_top() + eg_rows() * EG_ROW + 24;
  return fmaxf(0, all + 40 - H + 20);
}
static float ep_place(void) { // (how far down the page is for what the buttons are on)
  if (ep_zone != EZ_ROWS) return 0;
  const float view = (64 + H - 60) / 2.0f;
  if (ep_has_rows()) { if (!nep_rows) return 0; const ERow *r = &ep_rows[ep_row]; return fmaxf(0, fminf(floorf(ep_height()), floorf(er_y(ep_row, 1) + er_h(r, ep_open && r->col < r->n) / 2 - view))); }
  return fmaxf(0, fminf(floorf(ep_height()), floorf(eg_top() + ep_grid_sel / EG_COLS * EG_ROW + EPO_H / 2 - view)));
}
static void ep_run(void) { // (what was asked for, now that it's all drawn)
  const int what = ep_do.what, k = ep_do.k;
  ep_do.what = 0;
  if (cp->comics) switch (what) { // (a comic's page, a site's own list: comics.c's)
    case DO_SHOW: case DO_PLAY: case DO_OFF: cm_open(k, what == DO_PLAY, what == DO_OFF); return;
    case DO_PAGE: cm_open(k, 0, 0); return;
    case DO_WATCH: cm_resume(k); return;
    case DO_SEC: if (k >= SEC_SRC) { cm_all(k); return; } break;
  }
  switch (what) {
    case DO_SHOW: sp_open(k, NULL, 0, 0); break;
    case DO_PLAY: { const int w = watch_of(cat_.l[k].slug); sq_open(k, NULL, w >= 0 ? watch[w].ep : 1, 0); break; }
    case DO_OFF: { const int w = watch_of(cat_.l[k].slug); sq_open(k, NULL, w >= 0 ? watch[w].ep : 1, 1); break; }
    case DO_FAV: efav_toggle(cat_.l[k].slug, cat_.l[k].title, cat_.l[k].poster); break;
    case DO_MENU: case DO_WMENU: eq_on = 1; eq_sel = 0; eq_kind = what == DO_MENU ? 1 : 2; snprintf(eq_slug, sizeof eq_slug, "%s", what == DO_MENU ? cat_.l[k].slug : ew_slug(k)); sfx(SFX_MORE); break;
    case DO_SEC: ep_sec_go(k == SEC_JPOP && ep_sec == SEC_HOME ? SEC_JAV : k); // (Home's row of them: to their own page)
      ep_zone = EZ_ROWS; ep_open = 1; ep_free = 0; ep_row = 0; break;
    case DO_WATCH: { // (right on; the next one of it, not looked for yet: its page looks)
      Watch *w = &watch[k];
      if (w->page[0] && site_named(w->site) >= 0) { Watch one = *w; sfx(SFX_SELECT); ep_play_list(&one, NULL, 1, 0, 1); }
      else sq_open(cat_slug(w->slug), w, w->ep, 0);
      break;
    }
  }
}
static void ep_keys(void) {
  in.pressed |= stick_dirs();
  const int dirs = SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT, home = ep_has_rows();
  if ((in.pressed & dirs) && (ep_free || !ep_open)) { // (the view's with the chosen one again)
    if (ep_free) ep_go.v = ep_vy;
    ep_free = 0; ep_vy = 0; ep_open = 1; ep_tfree = 0;
    for (int r = 0; r < nep_rows; r++) ep_rows[r].free_x = 0;
  }
  if (ep_zone != EZ_TABS) ep_catb = 0;
  if (in.pressed & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) {
    ep_catb = 0;
    const int to = sec_at(ep_sec) + (in.pressed & SCE_CTRL_RTRIGGER ? 1 : -1);
    ep_sec_go(ep_secs[(to + nep_secs) % nep_secs].code);
    return;
  }
  const int d = in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_RIGHT) ? 1 : -1;
  if (in.pressed & (SCE_CTRL_UP | SCE_CTRL_DOWN)) {
    const int z = ep_zone, r = ep_row, g = ep_grid_sel;
    if (ep_zone == EZ_HERO) { if (d > 0) ep_zone = EZ_TABS; }
    else if (ep_zone == EZ_TABS) { if (d < 0) ep_zone = EZ_HERO; else if (home ? nep_rows : nep_grid) { ep_zone = EZ_ROWS; if (home) ep_row = 0; } }
    else if (home) { if (ep_row + d < 0) ep_zone = EZ_TABS; else if (ep_row + d < nep_rows) ep_row += d; }
    else if (d < 0 && ep_grid_sel < EG_COLS) ep_zone = EZ_TABS;
    else if (d < 0) ep_grid_sel -= EG_COLS;
    else if (ep_grid_sel / EG_COLS < (nep_grid - 1) / EG_COLS) { ep_grid_sel += EG_COLS; if (ep_grid_sel >= nep_grid) ep_grid_sel = nep_grid - 1; }
    if (z != ep_zone || r != ep_row || g != ep_grid_sel) { sfx(SFX_TICK); chrome_lead(ep_zone != EZ_ROWS ? -1 : d, 1000); } else sfx_bump();
  }
  if (in.pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) {
    if (ep_zone == EZ_HERO) {
      const int to = ep_btn + d;
      if (to >= 0 && to < 4) ep_btn = to; else { ep_hero_go(ep_hero + d, d); ep_btn = d > 0 ? 0 : 3; }
      sfx(SFX_TICK);
    } else if (ep_zone == EZ_TABS && ep_catb) { if (d > 0) { ep_catb = 0; sfx(SFX_TICK); } else sfx_bump(); }
    else if (ep_zone == EZ_TABS) { const int to = sec_at(ep_sec) + d; if (to < 0 && cat_.tags.n) { ep_catb = 1; sfx(SFX_TICK); } else if (to >= 0 && to < nep_secs) ep_sec_go(ep_secs[to].code); else sfx_bump(); }
    else {
      int *at = home ? &ep_rows[ep_row].col : &ep_grid_sel;
      const int n = home ? er_places(&ep_rows[ep_row]) : nep_grid;
      if (*at + d >= 0 && *at + d < n) { *at += d; sfx(SFX_TICK); } else sfx_bump();
    }
  }
  int k = -1, w = -1; // (the show, or the one being watched, the buttons are on)
  if (ep_zone == EZ_HERO) k = nep_feat ? ep_feat[ep_hero] : -1;
  else if (ep_zone == EZ_ROWS && home && nep_rows) { const ERow *r = &ep_rows[ep_row]; if (r->col < r->n) { if (r->code == SEC_HOME) w = r->l[r->col]; else k = r->l[r->col]; } else if (in.pressed & SCE_CTRL_CROSS) ep_ask(DO_SEC, r->code); }
  else if (ep_zone == EZ_ROWS && !home && nep_grid) k = ep_grid[ep_grid_sel];
  if (in.pressed & SCE_CTRL_CROSS) {
    if (ep_zone == EZ_TABS && ep_catb) ec_open();
    else if (ep_zone == EZ_TABS) { if (home ? nep_rows : nep_grid) { ep_zone = EZ_ROWS; if (home) ep_row = 0; sfx(SFX_TICK); } }
    else if (w >= 0) ep_ask(DO_WATCH, w);
    else if (k >= 0) ep_ask(ep_zone == EZ_HERO ? (ep_btn == 0 ? DO_PLAY : ep_btn == 1 ? DO_FAV : ep_btn == 2 ? DO_OFF : DO_SHOW) : DO_SHOW, k);
  } else if ((in.pressed & SCE_CTRL_SQUARE) && (k >= 0 || w >= 0)) ep_ask(w >= 0 ? DO_WATCH : DO_PLAY, w >= 0 ? w : k);
  else if (in.pressed & SCE_CTRL_TRIANGLE) {
    if (ep_zone == EZ_ROWS && (k >= 0 || w >= 0)) ep_ask(w >= 0 ? DO_WMENU : DO_MENU, w >= 0 ? w : k);
    else if (!ime_open) ep_ask_words();
  } else if (in.pressed & SCE_CTRL_START) { es_open(); }
  else if (in.pressed & SCE_CTRL_CIRCLE) {
    if (ep_sec == SEC_FGRID) { ep_sec_go(SEC_FOUND); ep_zone = EZ_ROWS; ep_free = 0; sfx(SFX_BACK); } // (all of the catalogue's: back to the search)
    else if (ep_zone == EZ_ROWS || ep_y > 60) { ep_zone = ep_sec == SEC_HOME ? EZ_HERO : EZ_TABS; ep_free = 0; chrome_lead(-1, 1000); sfx(SFX_BACK); } // (to the top first)
    else if (sec_jav(ep_sec) && ep_sec != SEC_JAV) ep_sec_go(SEC_JAV);
    else if (ep_sec != SEC_HOME) { ep_sec_go(SEC_HOME); ep_zone = EZ_HERO; }
    else { sfx(SFX_BACK); screen = S_LIBRARY; }
  }
}
static void ep_empty(float at) { // (no catalogue yet, or nothing in this section)
  if (cp->comics) { cm_empty(at); return; }
  const float y = ep_rows_y() - at;
  if (cat_.n && ep_sec == SEC_JAV && !jav_n()) { // (JAV just switched on: being looked for, or not to be had)
    static unsigned seen, from; static float far_;
    const int no = jav_st > 1 || jav_on < 0, n = jav_good, off = !online_now();
    if (drawn_no - seen > 2) { from = now_at(); far_ = 0; }
    seen = drawn_no;
    const float e = cv_out3(run(from, 20)), top = 150 - at;
    glide(&far_, no ? 0 : fminf(1, n / (float)JAV_FIRST), 0.08f, 0.002f);
    GROUP(0, 24 * (1 - e), 0.96f + 0.04f * e, W / 2, top + 90, e);
    draw_logo(ES_JAV_SLOT, "jav", "JAV", W / 2 - 32, top, 64, 255);
    const char *const head = no ? "The films couldn't be had" : "Getting the films";
    title(W / 2 - title_w(24, head) / 2, top + 104, TEXT, 24, head);
    char l[120];
    if (off) snprintf(l, sizeof l, "Offline: turn on Wi-Fi in the Vita's settings");
    else if (no) snprintf(l, sizeof l, jav_on < 0 ? "The Vita is short of memory: close the app and open it again" : "%s didn't answer. It's tried again by itself", jav_st == 3 ? "JAV Database" : "Eporner and JAVGG");
    else if (jav_seen_n) snprintf(l, sizeof l, "%d looked at, %d for the page. The first ones are here in a moment", jav_seen_n, n);
    else snprintf(l, sizeof l, "Which there are from Eporner and JAVGG, what they are from JAV Database");
    text_center(W / 2, top + 132, DIM, 15, l);
    if (no && !off) { if (again_button(W / 2, top + 156, 0) || (ep_zone == EZ_ROWS && !page_behind && !ep_window() && (in.pressed & SCE_CTRL_CROSS))) { in.pressed = 0; jav_again(1); } }
    else { rrect_round(W / 2 - 130, top + 156, 260, 6, 3, with_alpha(TEXT, 40)); rrect_round(W / 2 - 130, top + 156, fmaxf(6, 260 * far_), 6, 3, ACC); }
    if (!no) for (int k = 0; k < 8; k++) skeleton(ER_AT + k * 112, y + 36, EPO_W, EPO_H, EP_R);
    return;
  }
  if (cat_.n) {
    static unsigned seen, from; static int of;
    if (ep_has_rows() || nep_grid) return;
    if (drawn_no - seen > 2 || of != ep_sec) { from = now_at(); of = ep_sec; }
    seen = drawn_no;
    const float e = cv_out3(run(from, 20));
    GROUP(0, 24 * (1 - e), 0.94f + 0.06f * e, W / 2, y + 70, e);
    icon_sc(ep_sec == SEC_FOUND ? "big_search" : "big_heart", W / 2, y + 34, 0.7f, FAINT);
    text_center(W / 2, y + 88, DIM, 16, ep_sec == SEC_FOUND ? "No show by that name in the catalogue" : ep_sec == SEC_FAVS ? "No favourite shows yet: hold one, or press the heart on it" : "Nothing here");
    if (ep_sec == SEC_FOUND && nes) {
      char l[96]; snprintf(l, sizeof l, "Search %s for it", es_name(es_ord[0]));
      const int w = text_w(16, l) + 44, x = (W - w) / 2;
      rrect_round(x, y + 104, w, 42, 21, ACC); text_center(W / 2, y + 131, RGBA(20, 12, 16, 255), 16, l);
      if (ep_tap(x, y + 104, w, 42) || (ep_zone == EZ_ROWS && !page_behind && (in.pressed & SCE_CTRL_CROSS))) { in.tap = 0; in.pressed = 0; sfx(SFX_SELECT); int v = -1; for (int k = 0; k < nes && v < 0; k++) { v = es_vsrc(es_ord[k]); if (v >= 0 && !vsource_listed(v)) v = -1; } if (v >= 0) { vb_open_grid(v); snprintf(cfg.wquery, sizeof cfg.wquery, "%s", ep_words); web_search(); } }
    }
    return;
  }
  if (cat_state != 2) {
    for (int k = 0; k < 8; k++) skeleton(ER_AT + k * 112, y + 36, EPO_W, EPO_H, EP_R);
    spinner(60, 150, 16); text(90, 156, DIM, 16, online_now() ? "Getting the catalogue\u2026" : "Waiting for Wi-Fi\u2026");
    return;
  }
  bold(28, 130, TEXT, 26, "The catalogue couldn't be had", 700);
  text_fit(28, 160, DIM, 16, online_now() ? "hentaidb.xyz, where the shows come from, didn't answer." : "Offline: turn on Wi-Fi in the Vita's settings.", 700);
  if (again_button(28 + again_w() / 2.0f, 184, 0) || (!page_behind && !ep_window() && (in.pressed & SCE_CTRL_CROSS))) { cat_state = 0; shows_wake(1); in.pressed = 0; }
  text(28, 262, FAINT, 14, "The sources can still be browsed on their own: \u24c8");
}
// The chosen one's neighbours: their wide pictures are here before they're chosen (n: how many of those nearest to it),
// and those of the rows above and below
// The chosen show looked for while its card is only looked at: on the main source, and, where that has no real stills and hstream.moe hasn't either, on the first that
// has. Pages alone are read, as when it's opened (no video, nothing of a debrid account), and it's given up when another is chosen
static const char *ef_still_of(const Found *f, int e) { // (the best real still they have of an episode, as sp_sort has it)
  const char *u = NULL;
  int best = 0;
  for (int k = 0; k < nes; k++) {
    const int id = es_ord[k], worth = lv_still_worth(es_name(id)); const FoundAt *a = &f->at[id];
    for (int i = 0; worth > best && a->st == FS_GOT && i < a->n && i < 127; i++) if (a->ep[i] == e && a->p[i].preview && !strncmp(a->p[i].preview, "http", 4)) { best = worth; u = a->p[i].preview; }
  }
  return u;
}
static Found *ep_look_ahead(int k, int still) { // (still: its page has one to begin with)
  const LvCatShow *s = &cat_.l[k];
  const unsigned key = show_key(k);
  if (cat_out(k) || !online_now()) return NULL;
  if (ef_ahead && ef_ahead != key) ef_drop();
  ef_ahead = key;
  const LvShow *info = cat_info(k);
  char alt[sizeof sp.alt] = "";
  const int jav = lv_jav_is(s->slug);
  if (jav) snprintf(alt, sizeof alt, "%s", s->slug);
  if (info) sp_names(info, s->title, alt, sizeof alt);
  Found *f = ef_of(key);
  int main_ = -1, more = -1;
  for (int i = 0; i < srcs_n(jav); i++) {
    const int id = srcs_at(jav, i);
    if (!es_use(id) || es_debrid(id)) continue;
    if (main_ < 0) main_ = id;
    if (more < 0 && lv_still_worth(es_name(id)) == 2) more = id;
  }
  if (main_ >= 0 && f->at[main_].st == FS_NOT) ef_want(f, main_, s->title, alt);
  if (more >= 0 && more != main_ && !still && lv_still_worth(es_name(main_)) < 2 && f->at[more].st == FS_NOT) ef_want(f, more, s->title, alt);
  return f;
}
static void ep_stills_ahead(int k, int look) { // (the stills the chosen show's page begins with: there before it's opened)
  if (cp->comics || k < 0 || k >= cat_.n) return;
  const LvCatShow *s = &cat_.l[k];
  const int at = watch_of(s->slug), first = at >= 0 && watch[at].ep > 2 ? watch[at].ep - 1 : 1;
  static int was = -1; static unsigned ver, since; static char had[4][400]; // (looked up once for each)
  if (was != k || ver != cat_ver + 1) { was = k; ver = cat_ver + 1; since = now_at(); char *l = lv_stills_show(stills_kept(), s->slug); for (int i = 0; i < 4; i++) lv_stills_get(l, s->slug, first + i, had[i], sizeof had[i]); free(l); }
  if (now_at() - since < 15) return; // (only passed by)
  if (!ep_has_rows() || ep_zone != EZ_ROWS) { GROUP(0, 0, 1, 0, 0, 0); ep_name(k, 0, 0, EP_MARK, 1); } // (and its name, as that page has it. Of a card in a row it's there already)
  const int known = cat_told(k) || now_at() - since > 60;
  const Found *f = look && now_at() - since > 30 && known ? ep_look_ahead(k, cat_still(k, first) || had[0][0]) : NULL;
  for (int i = 0; i < 4 && (i == 0 || first + i <= s->episodes || f); i++) { const char *u = cat_still(k, first + i); if (!u && had[i][0]) u = had[i]; if (!u && f) u = ef_still_of(f, first + i); if (u) epic(u, EP_STILL, 0, 1); }
}
// The chosen card's own title, asked for in the very frame a button sends the choice there, before the card has begun to open; then the
// titles of those it can go to from there, the way it's going first: right, left, below, above (the card each of those rows has chosen).
// A section's cards have theirs in plain letters
static void ep_names_near(void) {
  ep_named = 0;
  if (!ep_has_rows() || !nep_rows || ep_free || !ep_open || lean() || cm_plain) return;
  const int row = ep_zone == EZ_ROWS ? ep_row : 0;
  if (row >= nep_rows) return;
  const ERow *r = &ep_rows[row];
  const int here = r->code != SEC_HOME && r->col < r->n ? r->l[r->col] : -1;
  const unsigned key = (here < 0 ? 1 : show_key(here)) + (unsigned)(row * 97 + r->col) * 0x9E3779B1u;
  if (ep_on_card.key != key) {
    ep_on_card.dy = (row > ep_on_card.row) - (row < ep_on_card.row); ep_on_card.dx = ep_on_card.dy ? 0 : r->col < ep_on_card.col ? -1 : 1;
    ep_on_card.key = key; ep_on_card.row = row; ep_on_card.col = r->col;
    ep_on_card.before = ep_on_card.at; ep_on_card.at = now_at();
  }
  GROUP(0, 0, 1, 0, 0, 0); // (asked for, not shown: that's its card's)
  if (here >= 0) { ep_naming = 1; ep_name(here, 0, 0, EP_MARK, 1); }
  ep_naming = 2;
  if (!ep_passing() && !eco_on) for (int i = 0; i < 4; i++) {
    static const signed char ACROSS[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}}, DOWN[4][2] = {{0, 1}, {0, -1}, {1, 0}, {-1, 0}};
    const signed char *d = ep_on_card.dy ? DOWN[i] : ACROSS[i];
    const int back = ep_on_card.dy ? ep_on_card.dy : ep_on_card.dx < 0 ? -1 : 1, to = row + d[1] * (ep_on_card.dy ? back : 1);
    if (to < 0 || to >= nep_rows) continue;
    const ERow *q = &ep_rows[to];
    const int c = q->col + d[0] * (ep_on_card.dy ? 1 : back);
    if (q->code != SEC_HOME && c >= 0 && c < q->n) ep_name(q->l[c], 0, 0, EP_MARK, 1);
  }
  ep_naming = 0;
}
static void ep_ahead(int from, int to) {
  static const signed char NEAR[] = {0, 1, -1, 2, 3, -2, 4, 5, 6};
  if (lean() || eco_on) return;
  const int turns = ep_zone != EZ_ROWS && ep_has_rows() && frame_no - cp->ep_idle > HERO_STAY; // (the banner going on by itself: nobody's looking for those)
  if (from) ep_stills_ahead(ep_zone != EZ_ROWS ? ep_has_rows() && nep_feat && ep_y < 200 ? ep_feat[ep_hero] : -1 : !ep_has_rows() ? ep_grid_sel >= 0 && ep_grid_sel < nep_grid ? ep_grid[ep_grid_sel] : -1
    : ep_row < nep_rows && ep_rows[ep_row].code != SEC_HOME && ep_rows[ep_row].col < ep_rows[ep_row].n ? ep_rows[ep_row].l[ep_rows[ep_row].col] : -1, !turns);
  if (!from && nep_feat > 1 && ep_y < 200) for (int d = 1; d >= -1; d -= 2) { const int k = ep_feat[(ep_hero + d + nep_feat) % nep_feat]; ep_wide(k, NULL, EP_HERO, 1); GROUP(0, 0, 1, 0, 0, 0); ep_name(k, 0, 0, EP_LOGO, 1); } // (the banner's next and the one before: there before they're turned to)
  if (!ep_has_rows()) {
    static const signed char ROUND[] = {1, -1, EG_COLS, -EG_COLS, 2, -2, EG_COLS + 1, EG_COLS - 1, 0};
    for (int i = from; i < to; i++) { const int k = ep_grid_sel + ROUND[i]; if (k >= 0 && k < nep_grid) ep_pic(ep_grid[k], EP_TALL, EP_TALL, 0, 1); }
    return;
  }
  const int mine = ep_zone == EZ_ROWS ? ep_row : 0;
  if (mine < nep_rows && ep_rows[mine].code != SEC_HOME) { const ERow *r = &ep_rows[mine]; for (int i = from; i < to; i++) { const int k = r->col + NEAR[i]; if (k >= 0 && k < r->n) ep_wide(r->l[k], NULL, EP_CARD, 1); } }
  for (int d = -1; d <= 2 && !from; d++) {
    if (!d || mine + d < 0 || mine + d >= nep_rows) continue;
    const ERow *r = &ep_rows[mine + d];
    if (r->code != SEC_HOME && r->col < r->n) ep_wide(r->l[r->col], NULL, EP_CARD, 1);
  }
}
// All the other rows' posters, with everything about here there: onto the card, so that however far one goes at once, they're
// only read (netpics.c, far). Each once a run
static void ep_far_ask(void) {
  static uint64_t done[128]; // (by their addresses: two that share a place, and the second's left out, hardly any)
  static unsigned built; static int at;
  if (no_traces || lean() || eco_on || !ep_has_rows() || !nep_rows || nep_far >= COUNT(ep_far) || !every(4) || !lock_now(&epmx)) return;
  if (built != ep_built) { built = ep_built; at = 0; }
  int news = 0;
  for (int look = 0; look < 12 && nep_far < COUNT(ep_far) && at < 2 * nep_rows * ER_SHOW; look++, at++) {
    const int half = at / (nep_rows * ER_SHOW), k = at % ER_SHOW; const ERow *r = &ep_rows[at / ER_SHOW % nep_rows]; // (what each shows first, then what's further along it)
    if (r->code == SEC_HOME || k >= r->n || (k >= 9) != half) continue;
    char u[300];
    ep_poster(&cat_.l[r->l[k]], EP_POSTER, u, sizeof u);
    const unsigned key = (unsigned)addr_key(u) * 2654435769u >> 19;
    if (strncmp(u, "http", 4) || (done[key >> 6] >> (key & 63) & 1) || !(ep_far[nep_far] = strdup(u))) continue;
    done[key >> 6] |= 1ull << (key & 63);
    nep_far++; news = 1;
  }
  pthread_mutex_unlock(&epmx);
  if (news) np_wake(&ep_pics);
}
static void cm_begin(void); static void cm_tick(int still); // (comics.c. still: nothing's in the way of what's come being taken)
static unsigned cm_put_at; // (comics.c: a list of comics was taken in, in this frame)
static void draw_cat_page(void) {
  const Input keep = in;
  const int me = ep_screen();
  PN0();
  es_look();
  if (page_behind && !cp->comics) sq_behind();
  if (!page_behind && fresh(&cp->ep_drawn)) { if (cp->comics) { nwide_bad = 0; cm_begin(); } else { shows_wake(1); jav_wake(1); } np_start(&ep_pics); ep_go.v = ep_vy = 0;
    ep_hero_at = now_at() - HERO_LONG; ep_hero_from = 0; ep_pull = 0; cp->ep_idle = frame_no; // (the banner stays for its whole time again: not on to the next as one's just back)
    cp->ep_in_at = turn.at && turn.kind == TURN_SIDE && !lean() ? now_at() : 0; cp->ep_in_dir = turn.dir; if (cp->ep_in_at) ep_fresh_list = 1; }
  if (!cp->comics) { jav_tab = sec_jav(ep_sec) && !page_behind; shows_start(); shows_wake(0); jav_start(); if (sp.on || frame_no - cp->ep_idle < 30) np_busy(); } // (somebody's going about: nothing's read beside that)
  PN("page: threads");
  if (cp->comics) cm_tick(!ep_window() && !page_behind);
  else if (!sp.on && sp.u.x <= 0 && !ep_window() && !wfly.phase && !page_behind) cat_take();
  if (!cp->comics) { const int news = flag_get(shows_ver); if (cp->ep_ver != news) { cp->ep_ver = news; for (int k = 0; k < cat_.n; k++) if (cat_.show[k] > 1 && show_never(cat_.show[k] - 2)) { ep_stale = 1; break; } if (ep_feat_more) ep_feat_due = 1; } } // (what's just been found out of one: not to be shown)
  if (!cp->comics) ef_take();
  PN("page: lists");
  epics_take(); epics_rest(0);
  PN("page: pictures");
  if (ep_stale && !eq_on && !ec_on && !(cp->comics && cm_put_at == frame_no)) { const int anew = ep_fresh_list; ep_build(); ep_fresh_list = anew; ep_feat_due = 0; }
  else if (ep_feat_due && !eq_on && !ec_on && !cp->comics && every(6)) { ep_feat_due = 0; ep_build_feats(); } // (the shows' facts come a few at a time, for seconds: only the banner stands on them, not every row)
  PN("page: rows made");
  // a show's page, over it; once it's all in, that alone
  const float u = !cp->comics && (sp.on || sp.u.x > 0) ? spring(&sp.u, sp.on, sp.on ? 0.25f : 0.33f, 1, 0.002f) : 0;
  if (!sp.on && sp.u.x <= 0) ep_flight.on = 0; // (home with this very frame: the page draws it itself again)
  // (a window's up, the blur behind it all in: what's under that isn't drawn)
  const int hid = ep_window() && !page_behind && win_up >= 1 && ep_win_up == drawn_no - 1 && blur_tex && blur_at && run(blur_at, 14) >= 1 && drawn_no - blur_last <= 1;
  if (hid) cp->ep_idle = frame_no;
  const int show = !cp->comics && sp.on, alone = (show && u >= 1) || hid, under = ep_window() || show;
  nep_later = 0;
  if (!alone) {
    if (under) { in_none(); ring_off = 1; }
    // (a touch: along a row, or up and down the page, whichever it moves first)
    const int lock = ep_lock;
    if (!in.touching) ep_lock = 0;
    else if (!ep_lock && (abs(in.tx - in.down_x) > 12 || abs(in.ty - in.down_y) > 12)) ep_lock = abs(in.tx - in.down_x) > abs(in.ty - in.down_y) ? 1 : 2;
    const float hi = ep_height(), was = ep_y;
    if (in.touching && ep_lock == 2) { scroll_drag(&ep_y, -in.drag_dy, hi); ep_vy = 0; ep_free = 1; ep_open = 0; }
    else if (in.flicked && lock == 2) ep_vy = -in.fvy * 1.6f;
    if (ep_free) {
      if (!in.touching) scroll_run(&ep_y, &ep_vy, hi);
      if (!under && ep_open == 0) { // (for the buttons: what's nearest the middle of the view)
        if (ep_y < 60) ep_zone = EZ_HERO;
        else if (ep_has_rows() && nep_rows) { float best = 1e9f, y = ep_rows_y(); ep_zone = EZ_ROWS; for (int r = 0; r < nep_rows; r++) { const float h = er_h(&ep_rows[r], ep_rows[r].room.x), d = fabsf(y + h / 2 - ep_y - H / 2); if (d < best) { best = d; ep_row = r; } y += h; } }
        else if (nep_grid) { ep_zone = EZ_ROWS; int g = (int)((ep_y + H / 2 - eg_top()) / EG_ROW) * EG_COLS; ep_grid_sel = g < 0 ? 0 : g >= nep_grid ? nep_grid - 1 : g; }
      }
    } else { ep_go.x = ep_y; ep_y = spring(&ep_go, ep_place(), 0.2f, 0.86f, 0.1f); }
    if (show || (!page_behind && !under && !(ep_has_rows() ? nep_rows : nep_grid))) { chrome_target = 0; chrome_led = 0; } // (nothing here to go down to: the search and all that are at hand)
    else if (!page_behind && !under) chrome_follow(ep_free ? ep_y - was : 0, ep_y);
    // the banner goes on to the next by itself, when nothing's being done with the page
    { if (in.touching || in.pressed || under || page_behind || ep_y > 60) cp->ep_idle = frame_no; if (!eco_on && nep_feat > 1 && hero_time() >= 1) { const EPic *n = hero_next(); if (!n || n->st == 2 || n->st == 3 || frame_no - ep_hero_at > HERO_STAY * 2) ep_hero_go(ep_hero + 1, 1); } } // (its picture there: it's a picture that comes in, not a hole)
    // (and by a finger drawn across it)
    hero_pull(lock, !under && !page_behind);
    const float at = floorf(ep_y + 0.5f);
    vita2d_draw_rectangle(0, 0, W, H, VB_BG);
    ep_ring.on = 0;
    {
      SCROLLED(0, at - ep_y);
      PN("page: scroll");
      ep_draw_hero(at);
      PN("page: banner");
      ep_draw_tabs(at, lock);
      PN("page: tabs");
      cards_begin(&ep_cards, ep_built, ep_fresh_list);
      ep_fresh_list = 0;
      if (ep_has_rows()) {
        float y = ep_rows_y() - at;
        int first = nep_rows, last = -1; // (in sight)
        for (int r = 0; r < nep_rows; r++) {
          const float h = er_h(&ep_rows[r], ep_rows[r].room.x);
          if (cp->comics && !page_behind && y < H + 260 && y + h > -4) cm_want(ep_rows[r].code, 0);
          if (y < H + 4 && y + h > -4) { if (first > r) first = r; last = r; er_draw(r, floorf(y + 0.5f), lock); }
          else {
            if (!page_behind) { spring(&ep_rows[r].room, 0, 0.27f, 1, 0.003f); for (int k = 0; k < ep_rows[r].n; k++) ep_rows[r].lift[k] = (Spring){0, 0}; }
          }
          y += h;
        }
        er_later(last + 1); er_later(last + 2); er_later(first - 1); // (some two screens on, one back)
        for (int d = 3; d < 7; d++) er_later(last + d);
      } else if (cat_.n || cp->comics) eg_draw(at);
      cards_end(&ep_cards);
      PN("page: cards");
      if (!under) ep_empty(at); else { const unsigned p = in.pressed; in.pressed = 0; ep_empty(at); in.pressed = p; }
      if (ep_ring.on && !ep_free && !(page_behind && epl && epl->from == 3 && wfly.phase == FLY_OUT)) focus_ring_round(ep_ring.x, ep_ring.y, ep_ring.w, ep_ring.h, ep_ring.r);
    }
    if (screen != me) { in = keep; ring_off = 0; return; }
    PN("page: what's missing, the ring");
    { const float hi_ = ep_height(); if (ep_free && ep_y > hi_) edge_light(ep_y - hi_, 0, 0, W, H - BAR * (1 - chrome_hide), 1); }
    if (cp->comics) book_fly_draw(); // (a cover on its way home from its comic's page)
    else if (!sp.on) web_fly_draw(); // (a picture on its way home from the full view: under the bars)
    PN("page: flights");
    if (ep_header(at)) { in = keep; ring_off = 0; return; }
    PN("page: heading");
    draw_bar();
    PN("page: bars");
    if (under) { in = keep; ring_off = 0; }
  }
  if (screen != me) return;
  ep_ring.on = 0;
  if (show || u > 0) {
    const int covered = ep_window();
    if (covered) { in_none(); ring_off = 1; }
    if (sp.on) sp_step();
    if (screen == S_VIDEOS && !hid) { draw_show(u); web_fly_draw(); }
    if (covered) { in = keep; ring_off = 0; }
    PN("page: a show's");
  }
  if (!page_behind && screen == me) {
    if (ep_window()) ep_win_up = drawn_no;
    if (debrid_shown()) draw_debrid(); else if (sp.quick) draw_ep_quick(); else if (es_on) draw_ep_sources(); else if (ec_on) draw_ep_cats(); else if (ew_on && show) draw_ep_where(); else if (eq_on) draw_ep_menu();
    else if (!show && !ep_do.what && u <= 0) ep_keys();
    PN("page: a window, its keys");
    if (ep_do.what && screen == me) { ep_run(); PN("page: what was pressed"); }
  }
  if (!show) ew_on = 0;
  PN("page: windows, keys");
  // the pictures wanted: those in sight have asked; then those just out of it
  const int ahead = !page_behind && !under && !alone && cat_.n;
  ep_names_ask();
  if (ahead) { ep_names_near(); ep_names_ask(); ep_ahead(0, 3); }
  for (int k = 0, n = tray_ahead(&ep_tray, nep_later); k < n && !page_behind; k++) if (ep_later[k] < cat_.n) ep_pic(ep_later[k], EP_POSTER, EP_POSTER, 0, 1);
  if (ahead) ep_ahead(3, 9);
  if (ahead && !nep_asked) ep_far_ask();
  epics_ask();
  PN("page: asking");
}
static void draw_videos(void) { cp = &cat_pages[0]; draw_cat_page(); }
static void draw_comics(void) {
  cp = &cat_pages[1];
  if (sp.on || sp.quick || sp.u.x > 0) { sp.on = sp.quick = 0; sp.u = (Spring){0, 0}; ew_on = 0; } // (a show's page left open on the other page)
  draw_cat_page();
}

// ---------- the full view, opened from here ----------
static vita2d_texture *ep_pic_of(int k) { // (its picture till the video's here: the card's it came out of)
  cp = &cat_pages[0];
  if (!epl_is(k)) return NULL;
  const Watch *w = &epl->w[k];
  const int size = epl->from == 1 ? EP_CONT : epl->from == 3 ? EP_CARD : EP_STILL;
  EPic *e = size != EP_CARD ? watch_still(w, size, 0) : NULL;
  if (!epic_tex(e)) e = ep_wide(cat_slug(w->slug), w->poster, size, 0);
  return epic_tex(e) ? epic_tex(e) : size == EP_CARD ? ep_small(w->poster) : NULL;
}
// The next episode of the show that's playing (dir 1), or the one before: for the full view's window (next_up.c). 0: it isn't a show's
static int ep_next_at(int dir) { for (int k = 0; k < epl->n && k < nposts; k++) if (epl->w[k].ep == epl->w[wv].ep + dir && !strcmp(epl->w[k].slug, epl->w[wv].slug)) return k; return -1; }
static int ep_next_of(int dir, NextUp *n) {
  cp = &cat_pages[0];
  if (!epl_is(wv)) return 0;
  const Watch *w = &epl->w[wv];
  const int ep = w->ep + dir, k = ep_next_at(dir);
  if (k < 0 && (ep < 1 || ep > w->eps)) return 1; // (there's none)
  n->can = 1; n->by_itself = dir > 0;
  snprintf(n->tag, sizeof n->tag, "%s", dir > 0 ? "NEXT EPISODE" : "PREVIOUS EPISODE");
  snprintf(n->line, sizeof n->line, "Episode %d", ep);
  snprintf(n->show, sizeof n->show, "%s", w->title);
  n->pic = k >= 0 ? preview_of(k) : NULL; n->in = 1;
  if (n->pic) return 1;
  // (its own still, where one's known; else the show's picture)
  static unsigned seen;
  static Watch q;
  if (fresh(&seen) || q.ep != ep || strcmp(q.slug, w->slug)) {
    np_start(&ep_pics);
    q = k >= 0 ? epl->w[k] : *w; q.ep = ep;
    if (k < 0) { q.still[0] = 0; lv_stills_get(stills_kept(), w->slug, ep, q.still, sizeof q.still); }
  }
  EPic *e = watch_still(&q, EP_STILL, 1);
  n->pic = epic_tex(e); n->in = n->pic ? epic_in(e) : 0;
  if (nep_asked || nep_got) { epics_take(); epics_ask(); }
  return 1;
}
static void sq_open(int k, const Watch *w, int ep, int off);
// (gone to: here in the list, 0 for the view to do; or it's still to be looked for on the sources: the small window does, 1)
static int ep_next_go(int dir) {
  cp = &cat_pages[0];
  if (!epl_is(wv)) return 0;
  const int k = ep_next_at(dir);
  if (k == wv + dir) return 0;
  if (k >= 0) { wv_show(k); return -1; }
  Watch one = epl->w[wv];
  one.ep += dir; one.secs = one.dur = 0; one.page[0] = one.file[0] = one.still[0] = one.site[0] = 0;
  wv_drop(); waside_drop(); fly_end(&wfly);
  ep_open_page();
  sq_open(cat_slug(one.slug), &one, one.ep, 0);
  return 1;
}
static void ep_bring(int k) { // (another one's shown there now: its card in sight here)
  cp = &cat_pages[0];
  if (!epl_is(k) || epl->from || !sp.on) return;
  const int i = epl->w[k].ep - 1;
  if (i < 0 || i >= sp.n) return;
  sp.sel = i; sp.foc = 0; sp.free = 0; sp.g.on = 0; sp.v = 0;
  const float y = i * SP_ROW, maxy = fmaxf(0, sp.n * SP_ROW - (H - SP_Y - 16));
  if (y < sp.y || y + SP_ROW > sp.y + H - SP_Y) sp.y = floorf(fmaxf(0, fminf(y - 60, maxy)));
}
static void ep_let_go(int comics) { ep_drop_wants(); if (!comics) ef_stop(); } // (the page left)
