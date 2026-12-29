// The subtitles of a streamed episode, or of one saved from such a site (core/subs.c): hstream.moe and hentaverse.com have them in
// a file beside the video, not in its picture. Fetched as its viewer opens, on a thread, and kept in ux0:data/LWDV00001/subs, so
// one that's saved has them without Wi-Fi too (not of an Untraceable vault: only read). Drawn over the video, on or off by the
// button over the bar or in Settings. Included in main.c, after video_controls.c.
#define SUBS_DIR DATA "/subs"
#define SUBS_MOST 300
static LvSubs *subs; static uintptr_t subs_of; static int subs_st, subs_tries; static unsigned subs_at; // (the drawing thread's: of which page; 0 not asked for, 1 on their way, 2 here, 3 none)
static struct { char page[400], file[800]; uintptr_t key; LvSubs *s; int quiet; volatile int st; } sj; // (st: 0 nothing, 1 a thread's at it, 2 it's done)
static int site_named(const char *name); // (favs.c)
static int in_lines(int f, const char *s, int size, int w, int most, short *ends); // (episodes.c)

static void subs_path(const char *page, char *o, size_t cap) { snprintf(o, cap, SUBS_DIR "/%016llx.txt", (unsigned long long)lv_hash64(page)); }
static void subs_less(void) { // (a third of them gone, once there are many: they're to be had again)
  char l[SUBS_MOST / 3][40]; int n = 0, gone = 0;
  const SceUID d = sceIoDopen(SUBS_DIR);
  SceIoDirent e;
  if (d < 0) return;
  while (memset(&e, 0, sizeof e), sceIoDread(d, &e) > 0) { if (n < COUNT(l) && strlen(e.d_name) < sizeof l[0]) strcpy(l[n], e.d_name); n++; }
  sceIoDclose(d);
  if (n <= SUBS_MOST) return;
  for (; gone < COUNT(l); gone++) { char p[120]; snprintf(p, sizeof p, SUBS_DIR "/%s", l[gone]); sceIoRemove(p); }
}
static void *subs_main(void *arg) {
  (void)arg;
  char path[120], u[900] = "";
  subs_path(sj.page, path, sizeof path);
  char *t = sj.quiet ? NULL : file_text(path);
  sj.s = t ? lv_subs_read(t, strlen(t)) : NULL;
  free(t);
  LvHttp *h = sj.s ? NULL : lv_http_new();
  if (h) {
    uint8_t *b = NULL; size_t n = 0; const char *err = NULL;
    if (!lv_subs_url(sj.file, u, sizeof u)) { // (a saved one: where its file was, its page says)
      const int site = strstr(sj.page, "hentaverse") ? site_named("Hentaverse") : site_named("HStream");
      LvPost p = {0};
      p.page = strdup(sj.page);
      if (site >= 0 && p.page && lv_http_get(h, sj.page, &b, &n, 3u << 20, NULL, NULL, &err) == 200 && b && lv_item_check(&LV_SITES[site], &p, (const char *)b) == 1) lv_subs_url(p.file, u, sizeof u);
      lv_post_let(&p);
      free(b); b = NULL;
    }
    if (u[0] && lv_http_get(h, u, &b, &n, 3u << 20, NULL, NULL, &err) == 200 && b) sj.s = lv_subs_read((const char *)b, n);
    if (sj.s && !sj.quiet) {
      static int looked;
      MemF f = {0};
      sceIoMkdir(SUBS_DIR, 0777);
      if (!looked) { looked = 1; subs_less(); }
      mf_printf(&f, "%s", (const char *)b);
      file_save(path, &f);
    }
    free(b);
    lv_http_free(h);
  }
  LOG("subtitles: %d lines\n", sj.s ? sj.s->n : 0);
  flag_set(sj.st, 2);
  return NULL;
}
// Each frame of a video that's on: which page it's of (NULL: none that has them), and its file's address, "" where that isn't known
static void subs_look(const char *page, const char *file) {
  const int may = lv_subs_may(page);
  const uintptr_t key = may ? addr_key(page) : 0;
  if (key != subs_of) { lv_subs_free(subs); subs = NULL; subs_of = key; subs_st = 0; subs_tries = 0; }
  if (flag_get(sj.st) == 2) {
    if (sj.key == subs_of && subs_st == 1) { subs = sj.s; subs_st = subs ? 2 : 3; subs_at = now_at(); subs_tries++; } else lv_subs_free(sj.s);
    sj.s = NULL; sj.st = 0;
  }
  if (!key || subs_st == 1 || subs_st == 2 || flag_get(sj.st) || (subs_st == 3 && (subs_tries > 3 || now_at() - subs_at < 900 || !online_now()))) return;
  snprintf(sj.page, sizeof sj.page, "%s", page); snprintf(sj.file, sizeof sj.file, "%s", file ? file : "");
  sj.key = key; sj.s = NULL; sj.quiet = no_traces; sj.st = 1;
  if (aside(subs_main, NULL, 96)) subs_st = 1; else sj.st = 0;
}
static int subs_there(void) { return subs != NULL; }
static void subs_flip(void) { cfg.nosubs = !cfg.nosubs; sfx_toggle(!cfg.nosubs); cfg_save(); }
static void subs_word(float x, float y, unsigned a, const char *s) { // (white, black all round it: read on whatever's behind it)
  static const signed char AT[8][2] = {{-2, 0}, {2, 0}, {0, -2}, {0, 2}, {-1, -1}, {1, -1}, {-1, 1}, {2, 2}};
  for (int k = 0; k < 8; k++) title(x + AT[k][0], y + AT[k][1], RGBA(0, 0, 0, a * 220 / 255), 26, s);
  title(x, y, RGBA(255, 255, 255, a), 26, s);
}
// (up: how much the controls are there, 0 to 1: it stands over them)
static void subs_draw(LvVideo *v, float up) {
  const float on = on_off(key_of(30, 40, 1), !cfg.nosubs);
  int l[3];
  if (!v || !subs || on <= 0.01f) return;
  const int n = lv_subs_at(subs, (int)lv_video_pos(v), l, COUNT(l)), size = 26, step = 32;
  float low = H - 26 - 134 * cv_01(up), high = 44 + 34 * cv_01(up);
  for (int i = n - 1; i >= 0; i--) { // (the last one lowest)
    const LvSub *c = &subs->l[l[i]];
    char rows[6][160]; int m = 0;
    for (const char *p = c->text; *p && m < COUNT(rows); ) { // (its own rows, and those too long for the screen in more)
      char one[400]; const size_t k = strcspn(p, "\n"); short en[4];
      snprintf(one, sizeof one, "%.*s", (int)k, p); lv_utf8_whole(one);
      const int c_ = in_lines(TITLE, one, size, W - 90, 3, en);
      for (int j = 0, a = 0; j < c_ && m < COUNT(rows); a = en[j++] + 1, m++) { if (j == c_ - 1) snprintf(rows[m], sizeof rows[0], "%s", one + a); else snprintf(rows[m], sizeof rows[0], "%.*s", en[j] - a, one + a); lv_utf8_whole(rows[m]); }
      p += k + (p[k] == '\n');
    }
    float y = c->top ? high : low - (m - 1) * step;
    if (c->top) high += m * step; else low -= m * step + 6;
    for (int k = 0; k < m; k++, y += step) subs_word(floorf((W - fminf(title_w(size, rows[k]), W - 40)) / 2), floorf(y), (unsigned)(255 * on), rows[k]);
  }
}
