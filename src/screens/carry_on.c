// The Library's Continue watching and Continue reading, for what isn't in the vault: the episodes and comics left part way
// in the Browser (episodes.c's watching.tsv, manga_ui.c's comic_progress.tsv), beside the vault's own (library.c).
// (part of main.c's one translation unit: #included there, in order; see main.c)
static unsigned away_ver(void) { prog_load(); watch_load(); wres_load(); return watch_ver * 1000003u + prog_ver * 1009u + (unsigned)wres_ver; }
static int away_list(int comic, int *out, int max) { // (the last one first, as they're kept)
  int n = 0;
  const int all = comic ? cm_reads() : (watch_load(), nwatch);
  for (int k = 0; k < all && n < max; k++) out[n++] = k;
  return n;
}
static void away_words(int comic, int k, char *name, size_t nc, char *at, size_t ac, float *far_) {
  if (comic) {
    snprintf(name, nc, "%.*s", (int)nc - 1, cm_read_title(k));
    *far_ = cm_read_far(k);
    const char *ch = prog[k].chlabel;
    if (ch[0]) { const int long_ = !strncasecmp(ch, "Chapter ", 8); snprintf(at, ac, "%s%.*s", long_ ? "Ch. " : "", (int)ac - 5, ch + (long_ ? 8 : 0)); } // (a small card: its number's to be seen)
    else if (prog[k].total > 0) snprintf(at, ac, "%d/%d", prog[k].page + 1, prog[k].total);
    else snprintf(at, ac, "p. %d", prog[k].page + 1);
    lv_utf8_whole(at);
  } else {
    snprintf(name, nc, "%.*s", (int)nc - 1, watch[k].title);
    *far_ = watch[k].dur > 0 ? watch[k].secs / (float)watch[k].dur : 0;
    if (watch[k].eps > 1) snprintf(at, ac, "Episode %d", watch[k].ep); else left_words(watch[k].secs, watch[k].dur, at, ac);
  }
  lv_utf8_whole(name);
}
static EPic *away_pic(int comic, int k, EPic **under) {
  if (comic) { char u[300]; const LvCatShow s = {.poster = prog[k].cover}; ep_poster(&s, EP_POSTER, u, sizeof u); return epic(u, EP_POSTER, 0, 1); }
  return watch_still_on(&watch[k], EP_STILL, 1, under);
}
static int away_n(int comic) { return comic ? nprog : nwatch; }
static vita2d_texture *away_tex(int comic, int k, float *in_, vita2d_texture **under) { // (in_: how far it has come up, over what was there before it)
  static unsigned seen;
  cp = &cat_pages[comic];
  if (k >= away_n(comic)) return NULL;
  if (fresh(&seen)) np_start(&ep_pics);
  EPic *was = NULL, *e = away_pic(comic, k, &was);
  vita2d_texture *t = epic_tex(e);
  *under = epic_tex(was);
  *in_ = t ? epic_in(e) : 0;
  return t;
}
static int away_state(int comic, int k) { if (k >= away_n(comic)) return 3; EPic *e = away_pic(comic, k, NULL); return e ? e->st : 3; }
static int away_flies(int comic, int k) { return !comic && k < nwatch && wfly.phase && wv_back == S_LIBRARY && epl_is(wv) && epl->from == 2 && !strcmp(epl->w[wv].slug, watch[k].slug); }
static void away_ask(void) { if (nep_asked || nep_got) { epics_take(); epics_ask(); } } // (once the page is drawn)
static void away_open(int comic, int k) {
  if (k < 0 || k >= away_n(comic)) return;
  cp = &cat_pages[comic];
  es_look();
  lv_net_warm();
  if (comic) {
    cm_begin();
    cm_resume(k);
    if (screen == S_BOOK || screen == S_READER) mg_book_back = S_LIBRARY;
    return;
  }
  Watch one = watch[k];
  if (one.page[0] && site_named(one.site) >= 0) { sfx(SFX_SELECT); ep_play_list(&one, NULL, 1, 0, 2); return; }
  ep_open_page(); // (its next one, not looked for yet: its page looks)
  sp_open(cat_slug(one.slug), &one, one.ep, 0);
}
