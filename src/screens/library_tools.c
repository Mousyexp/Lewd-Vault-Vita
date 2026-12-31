// ----- the library -----
static void open_viewer(int k, int slideshow);
static uintptr_t row_key; // (viewer_nav.c)
static int show_pool; // (the slideshow's own list is the one shown: library_tools.c, mode_pass)
// The slideshow's list made the one shown; returns where item (an item number) is in it, else 0
static int show_pool_on(int item) {
  show_pool = 1;
  refilter();
  for (int k = 0; k < nshown; k++) if (shown[k] == item) return k;
  return 0;
}
// The Library's own tools, as the phone has them: filters (type, NSFW up to, stars, smart albums,
// collections, card size), saved filters, the tags panel, quick
// actions on a card (hold ✕ or press and hold), selecting many, and editing in the full view's
// details (stars, the level dial, category, tags, delete). Edits are written to index.csv whole (after
// the day's backup), a moment after the last one. Compiled inside main.c.

#define NALBUMS 7
static int resume_of(const LvItem *it); // (slideshow.c)
static int is_episode_len(double secs);
// (stopped part way, and an episode: a clip isn't something to go on with. One whose length isn't known yet is
//  taken for as long as it was watched)
static int left_episode(int i) {
  const LvItem *it = &vault.items[i];
  return vault.hot[i].left && vault.hot[i].kind == LV_VIDEO && is_episode_len(it->duration > 0 ? it->duration : resume_of(it));
}
static const char *SIZES[] = {"Small", "Medium", "Large"};
static const int SIZE_H[] = {120, 168, 220};
static struct { int nsfw_max, stars_min, album, size; char coll[64]; } lf = {0, 0, 0, 1, ""};
static LvSearch lsearch;
static char forgotten_key[16]; // ("forgotten": last seen before this, yyyymmdd...)
static unsigned edits_at;       // (an edit waiting to be written: when the last one was)

static void side_set(int open);
static void edited(void) { edits_at = frame_no ? frame_no : 1; }
// Videos without a length (sent from the PC or a phone, or saved from a site that didn't say), and those whose size
// may be made up (a video site doesn't say it: its videos were all saved as 1280 x 720, or as what that is made to fit
// the Vita, and a portrait one had a landscape card): both read from their headers in the background, a batch at a time.
// Then each of the others, once: a size is taken from whatever wrote it, and only the file itself knows.
#define DUR_BATCH 24
static struct { char uid[16]; char path[1024]; uint8_t key[32]; int has_key; LvMedia m; int item; } dur_job[DUR_BATCH];
static volatile int dur_state; // 0 idle, 1 reading, 2 done (results waiting)
static int dur_n, dur_from, dur_pass, dur_vgen = -1, dur_of_vgen; // (dur_of_vgen: the vault the batch is from; dur_pass: 0 those that need it, 1 the others)
static uint64_t dur_seen[1024]; static unsigned dur_nseen; // (those looked at since the app started)
// Those whose header has been read, with the size the list has since: not read again. A table of their hashes; kept on
// the card between runs, except an Untraceable vault's. The drawing thread's; the job's while it runs (dur_state 1)
#define SIZES_KEPT DATA "/video_sizes.bin"
static struct { uint64_t *k; int n, cap, on_card, read; } szs;
static int szs_put(uint64_t h) { // (1: it's new)
  if (!h) h = 1;
  if (szs.n * 2 >= szs.cap) {
    const int cap = szs.cap ? szs.cap * 2 : 1024;
    uint64_t *t = cap <= 65536 ? calloc((size_t)cap, sizeof *t) : NULL;
    if (!t && szs.n + 1 >= szs.cap) return 0;
    if (t) {
      for (int i = 0; i < szs.cap; i++) if (szs.k[i]) { unsigned at = (unsigned)(szs.k[i] >> 20) & (cap - 1); while (t[at]) at = (at + 1) & (cap - 1); t[at] = szs.k[i]; }
      free(szs.k); szs.k = t; szs.cap = cap;
    }
  }
  unsigned at = (unsigned)(h >> 20) & (szs.cap - 1);
  while (szs.k[at] && szs.k[at] != h) at = (at + 1) & (szs.cap - 1);
  if (szs.k[at]) return 0;
  szs.k[at] = h; szs.n++;
  return 1;
}
static int szs_has(uint64_t h) {
  if (!szs.cap) return 0;
  if (!h) h = 1;
  unsigned at = (unsigned)(h >> 20) & (szs.cap - 1);
  while (szs.k[at] && szs.k[at] != h) at = (at + 1) & (szs.cap - 1);
  return szs.k[at] != 0;
}
static uint64_t size_key(const LvItem *it) { return (lv_hash64(it->uid) ^ ((uint64_t)(unsigned)it->width << 32 | (unsigned)it->height)) * 0x9E3779B97F4A7C15ull; }
static void szs_card(void) { // (the job's thread: read once, and written when there's more of it)
  if (no_traces) return;
  if (!szs.read) {
    szs.read = 1;
    size_t n = 0;
    uint8_t *b = lv_read_all(SIZES_KEPT, NULL, &n);
    uint64_t h;
    for (size_t at = 0; b && at + 8 <= n; at += 8) { memcpy(&h, b + at, 8); szs_put(h); }
    free(b);
    szs.on_card = szs.n;
  } else if (szs.n != szs.on_card) {
    uint64_t *o = malloc((size_t)szs.n * 8);
    int n = 0;
    for (int i = 0; o && i < szs.cap; i++) if (szs.k[i]) o[n++] = szs.k[i];
    if (o) lv_write_all(SIZES_KEPT, NULL, o, (size_t)n * 8);
    free(o);
    szs.on_card = szs.n; // (one that couldn't be written: with the next)
  }
}
static int made_up(const LvItem *it) {
  static const short S[][2] = {{1280, 720}, {960, 540}, {854, 480}, {852, 480}, {320, 180}, {640, 360}, {268, 394}, {276, 460}};
  if (it->width <= 0 || it->height <= 0) return 1;
  for (int k = 0; k < (int)(sizeof S / sizeof *S); k++) if (it->width == S[k][0] && it->height == S[k][1]) return 1;
  return 0;
}
// The list's size is of quite another shape than the file's (an upright video down as a wide one)
static int shape_off(const LvItem *it, int w, int h) { return it->width <= 0 || it->height <= 0 || fabsf(logf((float)it->width / it->height / ((float)w / h))) > 0.12f; }
static long dur_read(void *u, int64_t at, void *b, size_t n) { return (long)lv_read_at(u, (uint64_t)at, b, n); }
static void *dur_main(void *arg) {
  (void)arg;
  if (!dur_n) szs_card();
  for (int k = 0; k < dur_n; k++) {
    LvFile f;
    memset(&dur_job[k].m, 0, sizeof dur_job[k].m);
    if (k) sceKernelDelayThread(20 * 1000); // (a few small reads each: a video that plays isn't kept from the card)
    if (lv_open(&f, dur_job[k].path, dur_job[k].has_key ? dur_job[k].key : NULL) == 0) { lv_media_facts(dur_read, &f, (int64_t)f.len, &dur_job[k].m); lv_close(&f); }
    memset(dur_job[k].key, 0, sizeof dur_job[k].key);
  }
  flag_set(dur_state, 2);
  return NULL;
}
static void dur_fill_tick(void) {
  if (!loaded_vault) return;
  const int ds_ = flag_get(dur_state);
  if (ds_ == 1) return;
  if (ds_ == 2) {
    // (one whose picture is being made right now, cut to the shape it had: once that's here, for it to be made again)
    static int waited;
    for (int k = 0; k < dur_n && waited < 300; k++) {
      const int i = dur_job[k].item;
      if (dur_job[k].m.w > 0 && i < vault.n && tstate[i] == 1 && (made_up(&vault.items[i]) || shape_off(&vault.items[i], dur_job[k].m.w, dur_job[k].m.h))) { waited++; return; }
    }
    if (!lock_now(&vmx)) return;
    waited = 0;
    int shapes = 0;
    for (int k = 0; k < dur_n && dur_of_vgen == (int)vgen; k++) {
      const LvMedia *m = &dur_job[k].m;
      int i = dur_job[k].item; // (where it was; looked for if the list has moved)
      if (i >= vault.n || strcmp(vault.items[i].uid, dur_job[k].uid)) for (i = 0; i < vault.n && strcmp(vault.items[i].uid, dur_job[k].uid); i++) {}
      if (i >= vault.n) continue;
      const LvItem *it = &vault.items[i];
      char v[32];
      if (m->secs > 0 && !(it->duration > 0)) { lv_num_or_empty(round(m->secs * 10) / 10, v, sizeof v); if (lv_item_set(&vault, i, "duration", v) == 0) edited(); }
      if (m->w > 0 && ((made_up(it) && (it->width != m->w || it->height != m->h)) || shape_off(it, m->w, m->h))) {
        const int same = it->width > 0 && it->height > 0 && fabsf((float)it->width / it->height / ((float)m->w / m->h) - 1) < 0.02f;
        const int w0 = it->width;
        snprintf(v, sizeof v, "%d", m->w);
        if (lv_item_set(&vault, i, "width", v) != 0) continue;
        snprintf(v, sizeof v, "%d", m->h);
        if (lv_item_set(&vault, i, "height", v) != 0) { snprintf(v, sizeof v, "%d", w0); lv_item_set(&vault, i, "width", v); continue; } // (no room for both: neither)
        edited();
        if (!same) { shapes++; tstate[i] = tstate[i] == 1 ? 1 : 0; } // (its picture cut to the old shape: made again)
      }
      if (m->w > 0 && !no_traces) szs_put(size_key(it));
    }
    pthread_mutex_unlock(&vmx);
    if (shapes) refilter_wanted = 1; // (the cards laid out anew, gliding to their places)
    dur_state = 0; dur_n = 0;
    return;
  }
  if (!every(30)) return; // (looked for twice a second)
  if (dur_vgen != (int)vgen) { dur_vgen = (int)vgen; dur_from = dur_pass = 0; }
  if (dur_from >= vault.n && dur_pass) {
    if (szs.n == szs.on_card || no_traces) return;
    dur_from = vault.n; // (through: what it has read is kept, below, with nothing to read)
  } else if (dur_from >= vault.n) { dur_from = 0; dur_pass = 1; }
  if (dur_pass && dur_from < vault.n && (in.touching || lv_video_any())) return; // (there's no hurry for these)
  dur_n = 0; dur_of_vgen = (int)vgen;
  const uint8_t *key = lv_key(&vault);
  int i = szs.read || no_traces ? dur_from : 0;
  for (int most = 400; i < vault.n && dur_n < DUR_BATCH && (szs.read || no_traces) && most; i++) {
    const LvItem *it = &vault.items[i];
    if (vault.hot[i].kind != LV_VIDEO || (!dur_pass && it->duration > 0 && !made_up(it)) || !it->path || !it->uid[0]) continue;
    most--;
    if (szs_has(size_key(it))) continue;
    const uint64_t id = lv_hash64(it->path);
    int seen = 0;
    for (int k = 0; k < 1024 && !seen; k++) seen = dur_seen[k] == id;
    if (seen) continue;
    dur_seen[dur_nseen++ & 1023] = id;
    snprintf(dur_job[dur_n].uid, sizeof dur_job[dur_n].uid, "%s", it->uid);
    snprintf(dur_job[dur_n].path, sizeof dur_job[dur_n].path, "%s", it->path);
    if ((dur_job[dur_n].has_key = key != NULL)) memcpy(dur_job[dur_n].key, key, 32);
    dur_job[dur_n++].item = i;
  }
  const int kept_too = !no_traces && (!szs.read || (i >= vault.n && dur_pass && szs.n != szs.on_card)); // (the table read, or written: the job does it when it has no videos)
  dur_from = i;
  if (!dur_n && !kept_too) return;
  dur_state = 1;
  if (!aside(dur_main, NULL, 64)) { dur_state = 0; dur_n = 0; dur_nseen = 0; memset(dur_seen, 0, sizeof dur_seen); dur_from = 0; }
}
static void save_edits_now(void) {
  if (!vault.index_dirty) { edits_at = 0; return; }
  if (undo.tr) { edited(); return; } // (a delete that may still be taken back is in it: once that's settled, in a few seconds)
  index_save_async();
  edits_at = 0;
}
// An item's detail changed (index.csv is written soon): 1, or 0 and said.
static int item_put(int i, const char *col, const char *to) {
  pthread_mutex_lock(&vmx);
  const int r = lv_item_set(&vault, i, col, to);
  pthread_mutex_unlock(&vmx);
  if (r == 0) { edited(); return 1; }
  sfx(SFX_ERROR);
  say("Not enough memory to change that");
  return 0;
}

// ---------- which items show ----------
// What the search says of an item stays in its hot record (found: 1 no, 2 yes) until the search or the item's
// words change: another order, or an item more, while there's a search doesn't read every word again.
static char found_for[sizeof query];
static int found_of(int i) {
  LvHot *h = &vault.hot[i];
  if (!h->found) h->found = lv_search_match(&lsearch, &vault.items[i]) ? 2 : 1;
  return h->found == 2;
}
static int lib_pass(int i) {
  const LvHot *h = &vault.hot[i]; // (all there is to read for most of them: the item itself only when a filter needs it)
  if (cfg.lmode == 3) {} // (Comics: pages are pictures whatever the type filter says)
  else if (cfg.kind == 1 && h->kind != LV_IMAGE) return 0;
  if (cfg.kind == 2 && h->kind != LV_GIF && !is_gif(&vault.items[i])) return 0;
  if (cfg.kind == 3 && h->kind != LV_VIDEO) return 0;
  const LvItem *it = &vault.items[i];
  if (lf.nsfw_max && h->nsfw > lf.nsfw_max) return 0;
  if (lf.stars_min && h->quality < lf.stars_min) return 0;
  if (lf.coll[0] && strcmp(it->collection, lf.coll)) return 0;
  switch (lf.album) {
    case 1: if (views_at(h->view) > 0) return 0; break;
    case 2: {
      if (views_at(h->view) == 0) return 0;
      const char *last = vault.views[h->view].last;
      if (!last[0] || strncmp(last, forgotten_key, 10) >= 0) return 0;
      break;
    }
    case 3: if (h->kind != LV_VIDEO || it->duration < 300) return 0; break;
    case 4: if (likes_at(h->view) < 2) return 0; break;
    case 5: if (h->quality != 1) return 0; break;
    case 6: if (!left_episode(i)) return 0; break;
  }
  return !lsearch.n || found_of(i);
}
static long long smart_since; // (milked this month, new this week: since then)
static long long days_ago(int days) { // (yyyymmddhhmmss of that many days ago, as hot.added has it)
  time_t t = time(NULL) - (time_t)days * 86400;
  struct tm g;
  gmtime_r(&t, &g);
  return (long long)(g.tm_year + 1900) * 10000000000LL + (long long)(g.tm_mon + 1) * 100000000LL + g.tm_mday * 1000000LL + g.tm_hour * 10000 + g.tm_min * 100 + g.tm_sec;
}
static void lib_prepare(void) {
  lv_search_compile(query, &lsearch);
  if (strcmp(found_for, query)) { snprintf(found_for, sizeof found_for, "%s", query); for (int i = 0; i < vault.n; i++) vault.hot[i].found = 0; }
  time_t t = time(NULL) - 60 * 86400;
  struct tm g;
  gmtime_r(&t, &g);
  strftime(forgotten_key, sizeof forgotten_key, "%Y-%m-%d", &g);
  smart_since = days_ago(smart == 2 ? 30 : 7);
  ROW_H = SIZE_H[lf.size < 0 || lf.size > 2 ? 1 : lf.size];
}

// The search was changed: the list anew, from its top. In a big vault reading every item's words takes longer than a
// frame, so it's done 3 ms at a time, and the list stands as it was until then (nothing in it is pressed meanwhile).
static int search_on, search_at;
static void search_step(void) {
  if (!search_on) return;
  const uint64_t till = sceKernelGetProcessTimeWide() + 3000;
  for (; loaded_vault && lsearch.n && search_at < vault.n; search_at++) {
    found_of(search_at);
    if ((search_at & 15) == 15 && sceKernelGetProcessTimeWide() > till) { search_at++; live(); return; }
  }
  search_on = 0;
  if (loaded_vault) refilter();
  sel = 0; scroll = scroll_v = 0;
}
static void search_changed(void) {
  lib_prepare();
  search_on = 1; search_at = 0;
  search_step();
}

// The cards made a new size: only laid out again, not filtered and sorted again (the same ones)
static void relayout(void) {
  ROW_H = SIZE_H[lf.size < 0 || lf.size > 2 ? 1 : lf.size];
  if (book_shelf && ROW_H < 220) ROW_H = 220;
  lgrid_build();
}

// ---------- the modes: everything, pictures, clips, episodes, comics ----------
// A comic is a collection whose pages are marked as one: the category Comics (or Manga, Doujinshi,
// Webtoon, Manhwa), or one of those words as a tag. Pages saved from the Manga tab are made that way.
// Pictures leaves comics' pages out; Comics shows one card per book (its first page, its pages
// counted), and a book opens at its first page, or where it was left. Videos are split as the
// Browser's kinds are: Clips (short) and Episodes (long, EPISODE_SECS or more).
// (the numbers are kept in config.txt: 2 was "Videos" and is Clips now, Episodes came after as 4; the
//  control shows them in MODE_ORDER, as the Browser has its kinds)
#define LMODE_N 5
#define EPISODE_SECS 600 // (ten minutes or longer: an episode; shorter, or its length not known yet: a clip)
static const char *LMODES[LMODE_N] = {"All", "Pictures", "Clips", "Comics", "Episodes"};
static const char *LMODE_ICONS[LMODE_N] = {"all", "image", "clip", "book", "camera"};
static const int MODE_ORDER[LMODE_N] = {0, 1, 2, 4, 3};
static int mode_pos(int m) { for (int p = 0; p < LMODE_N; p++) if (MODE_ORDER[p] == m) return p; return 0; }
static int is_episode_len(double secs) { return secs >= EPISODE_SECS; }
// (which items are its pages: vault.c, hot_page, as an item comes or is edited)
static unsigned char *comic_flag; // per item: 1 a comic's page, 2 its book's cover (its first page)
static int *cover_pages;          // per item (a cover): its book's pages
static int *comic_at, comic_m;    // (every comic's pages, book after book, each book's as they're read)
static int comic_n = -1, comic_vgen, comic_due; // (the items they were worked out for, as the vault was; 1: a page went, the covers are looked for again)
static int is_comic(int i) { return i < comic_n && comic_flag[i]; }
// The slideshow's own list: what the Pictures tab has (pictures and GIFs, no comic pages) and clips of
// half a minute or less; not longer videos, not books. On while the Slideshow page or a slideshow is up.
#define SHOW_CLIP_SECS 30
static int mode_pass(int i) {
  if (show_pool) {
    if (is_comic(i)) return 0;
    if (vault.hot[i].kind != LV_VIDEO) return 1;
    double d = vault.items[i].duration;
    return d > 0 && d <= SHOW_CLIP_SECS;
  }
  switch (cfg.lmode) {
    case 0: return i >= comic_n || comic_flag[i] != 1; // (All: a book once, as its cover; its pages in Comics)
    case 1: return vault.hot[i].kind != LV_VIDEO && !is_comic(i);
    case 2: return vault.hot[i].kind == LV_VIDEO && !is_episode_len(vault.items[i].duration);
    case 3: return is_comic(i);
    case 4: return vault.hot[i].kind == LV_VIDEO && is_episode_len(vault.items[i].duration);
  }
  return 1;
}
// "page 2" before "page 10": runs of digits compared as numbers
static int natcmp(const char *a, const char *b) {
  while (*a && *b) {
    if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
      while (*a == '0') a++;
      while (*b == '0') b++;
      const char *x = a, *y = b;
      while (isdigit((unsigned char)*x)) x++;
      while (isdigit((unsigned char)*y)) y++;
      if (x - a != y - b) return (int)((x - a) - (y - b));
      int c = strncmp(a, b, (size_t)(x - a));
      if (c) return c;
      a = x; b = y;
      continue;
    }
    int c = tolower((unsigned char)*a) - tolower((unsigned char)*b);
    if (c) return c;
    a++; b++;
  }
  return (unsigned char)*a - (unsigned char)*b;
}
static const char *page_key(const LvItem *it) { return it->name && it->name[0] ? it->name : it->file; }
static int cmp_pages(const void *x, const void *y) {
  const LvItem *a = &vault.items[*(const int *)x], *b = &vault.items[*(const int *)y];
  int c = strcmp(a->collection, b->collection);
  if (c) return c;
  c = natcmp(page_key(a), page_key(b));
  return c ? c : *(const int *)x - *(const int *)y;
}
// (where a book's pages end, that starts at k: in a list of pages in order)
static int book_end(const int *at, int m, int k) {
  const char *c = vault.items[at[k]].collection;
  int e = k + 1;
  while (e < m && !strcmp(vault.items[at[e]].collection, c)) e++;
  return e;
}
// (its cover: the page chosen (collection_cover, set on the PC), else its first)
static int cover_of(const int *at, int k, int e) {
  for (int j = k; j < e; j++) if (vault.items[at[j]].cover) return at[j];
  return at[k];
}
// The comics' pages brought up to date: only what came or was changed since is looked at and put in its place.
// (All of them were sorted anew at each change: with some thousand pages that held the screen up)
static void comics_scan(void) {
  static unsigned seen; // (LvVault.news: nothing new, nothing to look for)
  const int n = vault.n, all = comic_n < 0 || comic_n > n || comic_vgen != vgen;
  int ni = 0, out = 0;
  if (!all && comic_n == n && !comic_due && seen == vault.news) return;
  seen = vault.news;
  if (all || comic_n < n) {
    const int from = all ? 0 : comic_n;
    unsigned char *f = realloc(comic_flag, n + 1);
    if (f) comic_flag = f;
    int *p = realloc(cover_pages, (n + 1) * sizeof *p), *a = realloc(comic_at, (n + 1) * sizeof *a);
    if (p) cover_pages = p;
    if (a) comic_at = a;
    if (!f || !p || !a) { comic_n = -1; return; } // (no room: pages are plain pictures until there is)
    memset(comic_flag + from, 0, n + 1 - from); memset(cover_pages + from, 0, (n + 1 - from) * sizeof *p);
    if (all) comic_m = 0;
    comic_n = n; comic_vgen = vgen;
  }
  for (int i = 0; i < n; i++) if ((all || vault.hot[i].news) && comic_flag[i]) { comic_flag[i] = 3; out++; } // (in the list: taken out, and back in where it belongs now)
  if (out) {
    int w = 0;
    for (int k = 0; k < comic_m; k++) if (comic_flag[comic_at[k]] != 3) comic_at[w++] = comic_at[k];
    comic_m = w;
  }
  int *in = comic_at + comic_m;
  for (int i = 0; i < n; i++) if (all || vault.hot[i].news) {
    vault.hot[i].news = 0;
    comic_flag[i] = 0; cover_pages[i] = 0;
    if (vault.hot[i].page) in[ni++] = i;
  }
  if (!out && !ni && !comic_due) return;
  if (ni) {
    qsort(in, ni, sizeof *in, cmp_pages);
    int *t = comic_m ? malloc(ni * sizeof *t) : NULL;
    if (t) { // (from the last on: each moves what comes after it up)
      memcpy(t, in, ni * sizeof *t);
      for (int b = ni - 1, e = comic_m; b >= 0; b--) {
        int lo = 0, hi = e;
        while (lo < hi) { const int m = (lo + hi) / 2; if (cmp_pages(&comic_at[m], &t[b]) < 0) lo = m + 1; else hi = m; }
        memmove(&comic_at[lo + b + 1], &comic_at[lo], (e - lo) * sizeof *t);
        comic_at[lo + b] = t[b];
        e = lo;
      }
      free(t);
    } else if (comic_m) qsort(comic_at, comic_m + ni, sizeof *in, cmp_pages);
    comic_m += ni;
  }
  comic_due = 0;
  for (int k = 0; k < comic_m; k++) { comic_flag[comic_at[k]] = 1; cover_pages[comic_at[k]] = 0; }
  for (int k = 0, e; k < comic_m; k = e) {
    e = book_end(comic_at, comic_m, k);
    const int c = cover_of(comic_at, k, e);
    comic_flag[c] = 2; cover_pages[c] = e - k;
  }
}
// (the vault's items moved: to[] says where each of n0 is now, -1 gone; NULL: not known, all of it anew at the next look)
static void comics_moved(const int *to, int n0) {
  const int n = vault.n;
  unsigned char *f = to && comic_n >= 0 && comic_n <= n0 && comic_vgen == vgen - 1 ? calloc(n + 1, 1) : NULL;
  int *p = f ? calloc(n + 1, sizeof *p) : NULL, *a = p ? malloc((n + 1) * sizeof *a) : NULL, w = 0;
  if (!a) { free(f); free(p); comic_n = -1; return; }
  for (int k = 0; k < comic_m; k++) {
    const int j = comic_at[k], i = to[j];
    if (i < 0) { comic_due = 1; continue; }
    a[w++] = i; f[i] = comic_flag[j]; p[i] = cover_pages[j];
  }
  free(comic_flag); free(cover_pages); free(comic_at);
  comic_flag = f; cover_pages = p; comic_at = a;
  comic_m = w; comic_n = n; comic_vgen = vgen;
}
static int is_cover_in_all(int i) { return cfg.lmode == 0 && i < comic_n && comic_flag[i] == 2; }
static int *book_count; // per item (a book's first page): its pages
static int *book_read;  // per item (a book's first page): the page last looked at, 1.. (0: not opened)
static int nbook_count;
static unsigned char *book_new; // per item (a book's first page): pages added in the last three days that come after where it was read
// The Comics mode's list: the books (one card each), or the pages of the book open. 0: not that mode.
static int lib_books(void) {
  comics_scan();
  book_shelf = book_inside = 0;
  if (cfg.lmode != 3 || show_pool) return 0;
  int m = 0;
  for (int k = 0; k < (comic_n < 0 ? 0 : comic_m); k++) { // (they're in order already)
    const int i = comic_at[k];
    if ((cat < 0 || vault.hot[i].cat == cat) && lib_pass(i)) shown[m++] = i;
  }
  if (lf.coll[0]) { nshown = m; book_inside = 1; return 1; } // (a book: its pages, first to last)
  if (nbook_count < vault.n + 1) {
    int *nb = realloc(book_count, (vault.n + 1) * sizeof *nb);
    if (!nb) { nshown = m; return 1; }
    book_count = nb;
    int *nr = realloc(book_read, (vault.n + 1) * sizeof *nr);
    if (!nr) { nshown = m; return 1; }
    book_read = nr;
    unsigned char *nn = realloc(book_new, vault.n + 1);
    if (!nn) { nshown = m; return 1; }
    book_new = nn; nbook_count = vault.n + 1;
  }
  nshown = 0;
  struct tm l;
  lv_local_tm(time(NULL) - 3 * 86400, &l);
  const int64_t since = ((l.tm_year + 1900) * 10000LL + (l.tm_mon + 1) * 100 + l.tm_mday) * 1000000LL;
  for (int k = 0, e; k < m; k = e) {
    e = book_end(shown, m, k);
    const int cv = cover_of(shown, k, e);
    book_count[cv] = e - k;
    // (how far it's been read: the page looked at last)
    const char *best = "";
    int at = 0;
    for (int j = k; j < e; j++) {
      const int v = vault.hot[shown[j]].view;
      if (v >= 0 && vault.views[v].last && strcmp(vault.views[v].last, best) > 0) { best = vault.views[v].last; at = j - k + 1; }
    }
    book_read[cv] = at;
    // (a new chapter: a page added in the last three days, past the page read)
    int nw = 0;
    for (int j = k + at; j < e && !nw; j++) nw = vault.hot[shown[j]].added >= since;
    book_new[cv] = (unsigned char)nw;
    shown[nshown++] = cv;
  }
  book_shelf = 1;
  if (ROW_H < 220) ROW_H = 220; // (covers big enough to tell apart)
  sort_shown(cfg.sort == 5 || cfg.sort == 6 ? 0 : cfg.sort);
  return 1;
}
// Opening a book from the shelf: its pages, at the one after the page last looked at (unless that was
// the last).
static int shelf_sel; static float shelf_scroll;
static int book_carry(const int *at, int n) { // (which of its pages it opens at)
  int j = 0;
  const char *best = "";
  for (int k = 0; k < n; k++) {
    const LvItem *p = &vault.items[at[k]];
    if (p->view >= 0 && vault.views[p->view].last && strcmp(vault.views[p->view].last, best) > 0) { best = vault.views[p->view].last; j = k; }
  }
  return best[0] && j < n - 1 ? j : 0;
}
static int book_opens_at(int cover) { // (from its card: that page's item)
  for (int k = 0; k < comic_m; k++) if (comic_at[k] == cover) return comic_at[k + book_carry(comic_at + k, cover_pages[cover])];
  return cover;
}
static void open_book(int k) {
  const LvItem *it = &vault.items[shown[k]];
  shelf_sel = k; shelf_scroll = scroll;
  snprintf(lf.coll, sizeof lf.coll, "%s", it->collection);
  refilter();
  const int at = book_carry(shown, nshown);
  if (at) {
    char m[64];
    snprintf(m, sizeof m, "Carrying on at page %d of %d", at + 1, nshown);
    say(m);
  }
  sel = at; scroll = 0;
  if (nshown) open_viewer(at, 0);
}
// A book opened from All: read as from the Comics shelf, and back to All (at its card) after
static int book_from_all, from_all_item;
static float from_all_scroll;
static void open_book_from_all(int item) {
  from_all_item = item; from_all_scroll = scroll;
  cfg.lmode = 3; lf.coll[0] = 0;
  refilter();
  for (int k = 0; k < nshown; k++)
    if (shown[k] == item) { book_from_all = 1; open_book(k); return; }
  // (not on the shelf, filtered out there: just its cover)
  cfg.lmode = 0; refilter();
  for (int k = 0; k < nshown; k++) if (shown[k] == item) { open_viewer(k, 0); return; }
}
static void book_back_to_all(void) {
  if (!book_from_all) return;
  book_from_all = 0;
  lf.coll[0] = 0; cfg.lmode = 0;
  refilter();
  sel = 0;
  for (int k = 0; k < nshown; k++) if (shown[k] == from_all_item) { sel = k; break; }
  scroll = from_all_scroll;
}
// The cover a book's being opened from, and where that lay on the screen: its page comes out of it (reader.c)
static Rect lib_card_of(int i, int row); // (library.c)
static struct { int item; Rect at; } from_cover = {-1, {0, 0, 0, 0}};
// A card opened: a book on the shelf or in All, else the full view
static void lib_open(int k) {
  if (k < 0 || k >= nshown) return;
  const int i = shown[k];
  if (book_shelf || is_cover_in_all(i)) {
    from_cover.item = i; from_cover.at = lib_card_of(i, row_key == item_key(i));
    row_key = 0;
    sfx(SFX_OPEN);
    if (book_shelf) open_book(k); else open_book_from_all(i);
    from_cover.item = -1;
  } else { sfx(SFX_SELECT); open_viewer(k, 0); }
}
static void close_book(void) {
  lf.coll[0] = 0;
  refilter();
  sel = shelf_sel < nshown ? shelf_sel : 0;
  scroll = shelf_scroll;
}
static int mode_said = -1; static unsigned mode_said_at; // (the one just chosen, and when)
static void round_tip(float cx, float cy, float s, unsigned c); // (video_controls.c)
static void set_mode(int m) {
  if (m == cfg.lmode) return;
  sfx(SFX_TAB);
  if (cfg.lmode == 3 && book_inside) lf.coll[0] = 0;
  cfg.lmode = m;
  cfg_save();
  refilter();
  sel = 0; scroll = 0; scroll_v = 0;
  mode_said = m; mode_said_at = now_at();
}
// The modes, as one control: an icon each (as the Browser's kinds), every one the same width, so the
// row beside it never moves; the chosen one's name hangs under it for a moment (mode_name). Returns its width.
#define MODE_SEG 51 // (wider than high: easier to hit)
static int draw_modes(int x, int y) {
  const int x0 = x, tot = LMODE_N * MODE_SEG, to = mode_pos(cfg.lmode);
  const float cy = y + LB_H / 2.0f;
  rrect(x, y, tot + 8, LB_H, LB_H / 2.0f, SURF2);
  x += 4;
  const int down = in.touching && !in.moved && in.down_y >= y && in.down_y < y + LB_H && in.down_x >= x && in.down_x < x + tot ? (in.down_x - x) / MODE_SEG : -1;
  // (the lens over the chosen one: larger than its place, over the switch's own edge. Gone to another it's a drop: its front edge is off at
  //  once and its back one after it, it's drawn out thin, a bead of it stays behind on a neck that thins and is drawn in; there it runs
  //  together, too far, and wobbles. What it passes over is larger through it)
  enum { OVER = 6, TALL = LB_H + 6 };
  static Spring edge[2], high; static int was = -1; static float bead = 1, bead_x;
  const float tx = x + to * MODE_SEG - OVER, tr = tx + MODE_SEG + 2 * OVER;
  if (was < 0) { edge[0] = (Spring){tx, 0}; edge[1] = (Spring){tr, 0}; high = (Spring){TALL, 0}; }
  else if (was != cfg.lmode) { bead = 0; bead_x = (edge[0].x + edge[1].x) / 2; }
  was = cfg.lmode;
  const int right = tr > edge[1].x;
  const float l = spring(&edge[0], tx, right ? 0.24f : 0.44f, 0.58f, 0.1f), r = spring(&edge[1], tr, right ? 0.44f : 0.24f, 0.58f, 0.1f);
  const float w = fmaxf(30, r - l), wide = w / (tr - tx), mid = l + w / 2;
  spring(&high, TALL / (1 + 0.5f * (wide - 1)), 0.5f, 0.4f, 0.1f); // (as much lower as it's longer; and that swings too)
  const float h = fminf(TALL + 7, fmaxf(24, high.x));
  {
    SOFT(l != tx || r != tr || h != TALL || bead < 1);
    const unsigned body = with_alpha(mix_col(SURF2, ACC, 0.32f), 235);
    glide(&bead, 1, 0.13f, 0.01f);
    if (bead < 1) {
      const float bx = cv_mix(bead_x, mid, cv_in2(bead)), br = 15 * (1 - bead * bead), nh = 20 * (1 - cv_part(bead, 0, 0.6f)), bl = fminf(bx, mid), bw = fabsf(mid - bx);
      if (nh > 1 && bw > 1) rrect_round(bl, cy - nh / 2, bw, nh, nh / 2, body); // (the neck between them)
      if (br > 1) circle(bx, cy, br, body);
    }
    GROUP(0, 0, sink(key_of(15, 90, 1), down == to), mid, cy, 1);
    glow_box(l, cy - h / 2 + 2, w, h, fminf(h, w) * 0.42f, 9, RGBA(0, 0, 0, 80));
    glass_ex(l, cy - h / 2, w, h, 0, fminf(h, w) * 0.42f);
    glow(mid, cy + h * 0.32f, w * 0.42f, with_alpha(ACC, 46)); // (the light that gathers at its foot)
  }
  pop_ring_at(mode_said_at, x + (to + 0.5f) * MODE_SEG, cy, 21, ACC);
  for (int p = 0; p < LMODE_N; p++) {
    const int k = MODE_ORDER[p], on = k == cfg.lmode, far_ = p - to;
    const float cx = x + p * MODE_SEG + MODE_SEG / 2.0f, held = on_off(key_of(15, 40 + p, y), down == p && !on);
    const float lit = cv_01((fminf(r, cx + 16) - fmaxf(l, cx - 16)) / 32); // (how much of it is under the lens)
    if (held > 0) rrect(cx - MODE_SEG / 2.0f + 2, y + 5, MODE_SEG - 4, LB_H - 10, 15, with_alpha(TEXT, (int)(22 * held)));
    // (the chosen one pops; the others make room for it, one after another, and come back)
    const float shove = far_ && mode_said_at ? 5.5f * cv_bump(run(mode_said_at + 3 * (unsigned)abs(far_), 20)) * (far_ > 0 ? 1.0f : -1) / abs(far_) : 0;
    const float sc = (on ? pop_sc_at(mode_said_at) : 1) * sink(key_of(15, p, y), down == p);
    icon_sc(LMODE_ICONS[k], cx + shove, cy, (1.2f + 0.24f * lit) * sc, mix_col(DIM, TEXT, lit));
    if (hit(x + p * MODE_SEG, y, MODE_SEG, LB_H)) set_mode(k);
  }
  return x + tot + 4 - x0;
}
// The name of the one just chosen, for a moment, on a small glass that hangs from the switch under its icon: another
// chosen meanwhile, it goes along to that one, the old name out ahead of the new. x, y: where the switch is
typedef struct { Spring at, wide, drop; const char *was, *old; float cx; int dir; unsigned seen, new_at; } SaidName;
static int said_name(SaidName *s, const char *nm, unsigned said, float cx, float left, float foot) { // (said: when it was chosen; cx: its icon's middle; foot: the switch's. 0: it's gone again)
  enum { STAY = 66, AWAY = 12 };
  const int a = (int)(frame_no - said);
  if (a >= STAY + AWAY) return 0;
  live();
  const float w = title_w(17, nm) + 34, h = 33;
  if (fresh(&s->seen)) { s->at = (Spring){cx, 0}; s->wide = (Spring){w, 0}; s->drop = (Spring){0, 0}; s->was = nm; s->cx = cx; s->old = NULL; }
  else if (s->was != nm) { s->old = s->was; s->dir = cx > s->cx ? 1 : -1; s->was = nm; s->new_at = now_at(); }
  s->cx = cx;
  spring(&s->at, cx, 0.34f, 0.78f, 0.2f); spring(&s->wide, w, 0.36f, 0.86f, 0.3f); spring(&s->drop, 1, 0.34f, 0.62f, 0.004f);
  const float gone = cv_in2(cv_part(a, STAY, STAY + AWAY)), u = s->drop.x, px = fmaxf(left, s->at.x - s->wide.x / 2), py = foot + 11;
  SOFT(1);
  GROUP(0, -9 * (1 - u) - 7 * gone, (0.6f + 0.4f * u) * (1 - 0.12f * gone), s->at.x, foot, cv_01(u * 1.6f) * (1 - gone));
  rrect_round(px - 2, py, s->wide.x + 4, h + 4, h / 2 + 2, RGBA(0, 0, 0, 90));
  round_tip(s->at.x, py - 1.5f, 7.5f, mix_col(mix_col(SURF2, ACC, 0.32f), TEXT, 0.1f)); // (up at its icon)
  glass_ex(px, py, s->wide.x, h, 1, h / 2);
  const float in_ = s->old ? cv_out3(run(s->new_at, 13)) : 1, mid = px + s->wide.x / 2;
  if (in_ < 1) { GROUP(-s->dir * 26 * in_, 0, 1, 0, 0, cv_01(1 - in_ * 1.8f)); title_center(mid, py + 22.5f, TEXT, 17, s->old); }
  { GROUP(s->dir * 26 * (1 - in_), 0, 1, 0, 0, in_); title_center(mid, py + 22.5f, TEXT, 17, nm); }
  return 1;
}
static void mode_name(int x, int y) {
  static SaidName s;
  if (mode_said < 0 || !mode_said_at) return;
  if (!said_name(&s, LMODES[mode_said], mode_said_at, x + 4 + (mode_pos(mode_said) + 0.5f) * MODE_SEG, x + 1, y + LB_H)) mode_said = -1;
}
// the next mode along, as the control shows them (dir: 1 the one to the right, -1 the left), round
static int mode_step(int dir) { return MODE_ORDER[(mode_pos(cfg.lmode) + dir + LMODE_N) % LMODE_N]; }

// ---------- saved filters (ux0:data/LWDV00001/filters.txt) ----------
typedef struct { char name[40], query[128], coll[64]; int kind, nsfw, stars, album; } Saved;
static Saved saved[16];
static int nsaved_f, saved_loaded;
static void saved_load(void) {
  saved_loaded = 1;
  Lines f = kept_lines(DATA "/filters.txt");
  char line[400];
  while (nsaved_f < 16 && line_next(&f, line, sizeof line)) {
    line[strcspn(line, "\r\n")] = 0;
    Saved s;
    memset(&s, 0, sizeof s);
    char *p[8] = {0};
    int n = 0;
    for (char *t = line; n < 8; ) { p[n++] = t; char *tab = strchr(t, '\t'); if (!tab) break; *tab = 0; t = tab + 1; }
    if (n < 7) continue;
    snprintf(s.name, sizeof s.name, "%.39s", p[0]);
    snprintf(s.query, sizeof s.query, "%s", p[1]);
    s.kind = atoi(p[2]); s.nsfw = atoi(p[3]); s.stars = atoi(p[4]); s.album = atoi(p[5]); if (s.album < 0 || s.album >= NALBUMS) s.album = 0;
    snprintf(s.coll, sizeof s.coll, "%s", p[6]);
    saved[nsaved_f++] = s;
  }
  lines_end(&f);
}
static void saved_write(void) {
  MemF f = {0};
  for (int k = 0; k < nsaved_f; k++)
    mf_printf(&f, "%s\t%s\t%d\t%d\t%d\t%d\t%s\n", saved[k].name, saved[k].query, saved[k].kind, saved[k].nsfw, saved[k].stars, saved[k].album, saved[k].coll);
  file_save(DATA "/filters.txt", &f);
}
static void saved_add_current(const char *name) {
  if (nsaved_f >= 16) { sfx_nope(); say("Sixteen saved filters at most"); return; }
  Saved s;
  memset(&s, 0, sizeof s);
  snprintf(s.name, sizeof s.name, "%.39s", name);
  snprintf(s.query, sizeof s.query, "%s", query);
  snprintf(s.coll, sizeof s.coll, "%s", lf.coll);
  s.kind = cfg.kind; s.nsfw = lf.nsfw_max; s.stars = lf.stars_min; s.album = lf.album;
  for (char *c = s.name; *c; c++) if (*c == '\t') *c = ' ';
  saved[nsaved_f++] = s;
  saved_write();
  sfx(SFX_SAVED);
  say("Filters saved");
}
static void saved_apply(int k) {
  Saved *s = &saved[k];
  snprintf(query, sizeof query, "%s", s->query);
  snprintf(lf.coll, sizeof lf.coll, "%s", s->coll);
  cfg.kind = s->kind; lf.nsfw_max = s->nsfw; lf.stars_min = s->stars; lf.album = s->album;
}

// ---------- the sheets ----------
enum { LS_NONE, LS_FILTERS, LS_QUICK, LS_BATCH, LS_CATS, LS_SORT, LS_COLLS };
static int lsheet, lsheet_sel, quick_item = -1, delete_armed;
static unsigned delete_armed_at;
static int shown_custom; // (the list is a chosen few, for a slideshow: refiltered once it's done)
// Smart collections: lists that keep themselves up to date, first in the categories' list
static const char *const SMART[] = {"Unseen", "Milked this month", "Most viewed", "Short clips", "New this week"};
#define NSMART 5
static int smart_is(int i, int which, long long since) { // (which: 1.., as smart)
  const LvHot *h = &vault.hot[i];
  const double secs = which == 4 && h->kind == LV_VIDEO ? vault.items[i].duration : 0;
  switch (which) {
    case 1: return views_at(h->view) == 0;
    case 2: return h->view >= 0 && h->view < vault.nviews && lv_time_key(vault.views[h->view].last_like, 14) >= since;
    case 3: return views_at(h->view) >= 3;
    case 4: return h->kind == LV_GIF || (secs > 0 && secs <= 30);
    case 5: return h->added >= since;
  }
  return 1;
}
static int smart_pass(int i) { return smart_is(i, smart, smart_since); }
// The categories: a window opening under their button (✕ or a tap picks, ○ closes). Along its top all of them and the
// smart collections, a tile each with its icon; under these your categories, three across, the ones with the most in them
// first, each with a picture of its own and how many it has. Counted as the Library is set now (Photos, Videos..., the
// filters): one with nothing to show there isn't listed
enum { CS_MOST = 256, CS_W = 900, CS_PAD = 14, CS_GAP = 10, CS_TOP = 78, CS_ROW = 70 };
static struct { int cat, n, cover; float score; } cs_l[CS_MOST];
static int cs_n, cs_all, cs_smart[NSMART], cs_at = -1, cs_reads;
static float cs_scroll, cs_v;
static void cats_list(void) {
  const long long month = days_ago(30), week = days_ago(7);
  const int nc = vault.ncats < CS_MOST ? vault.ncats : CS_MOST;
  for (int c = 0; c < nc; c++) { cs_l[c].cat = c; cs_l[c].n = 0; cs_l[c].cover = -1; cs_l[c].score = 0; }
  cs_all = 0; memset(cs_smart, 0, sizeof cs_smart);
  for (int i = 0; i < vault.n; i++) {
    if (cfg.lmode == 3 ? !(i < comic_n && comic_flag[i] == 2) : !mode_pass(i)) continue; // (Comics: a book once)
    if (!lib_pass(i)) continue;
    const LvHot *h = &vault.hot[i];
    cs_all++;
    for (int s = 1; s <= NSMART; s++) cs_smart[s - 1] += smart_is(i, s, s == 2 ? month : week);
    if (h->cat < 0 || h->cat >= nc) continue;
    // (its picture: one that's liked and looked at, sooner a wide one, of these the newest)
    const float score = 1 + likes_at(h->view) * 3.0f + logf(1 + views_at(h->view)) * 2 + (h->shape >= 3600 ? 3 : 0) + 2.0f * i / vault.n;
    cs_l[h->cat].n++;
    if (score > cs_l[h->cat].score && !(tstate && tstate[i] == 3)) { cs_l[h->cat].score = score; cs_l[h->cat].cover = i; }
  }
  cs_n = 0;
  for (int c = 0; c < nc; c++) {
    if (!cs_l[c].n && c != cat) continue;
    __typeof__(cs_l[0]) x = cs_l[c];
    int j = cs_n++;
    for (; j > 0 && cs_l[j - 1].n < x.n; j--) cs_l[j] = cs_l[j - 1];
    cs_l[j] = x;
  }
  cs_at = vault.n; cs_reads = vault_reads;
}
static int cats_tops(void) { return cfg.lmode == 3 ? 1 : 1 + NSMART; } // (the tiles along the top. Comics are books: no smart ones there)
static void cats_open(void) {
  cats_list();
  lsheet = LS_CATS; cs_scroll = cs_v = 0;
  lsheet_sel = smart && cats_tops() > 1 ? smart : 0;
  if (!smart && cat >= 0) for (int k = 0; k < cs_n; k++) if (cs_l[k].cat == cat) lsheet_sel = cats_tops() + k;
  sfx(SFX_OPEN);
}
static int library_asks(void) { return lsheet != LS_CATS && lsheet != LS_COLLS; } // (0: the window over the page asks for its own pictures)
static const char *cat_count_says(int n, char *o, size_t cap) {
  snprintf(o, cap, cfg.lmode == 3 ? n == 1 ? "%d comic" : "%d comics" : n == 1 ? "%d item" : "%d items", n);
  return o;
}
// (the one that's on: the accent's glass, and a check that's dropped onto its corner)
static void cat_tick(float x, float y, float e) { GROUP(0, 0, cv_back(e), x, y, cv_01(e * 2)); circle(x, y, 10, ACC); icon_sc("check", x, y, 0.62f, TEXT); }
static int size_for(const char *s, int size, int least, int max_w) { while (size > least && text_w(size, s) > max_w) size--; return size; } // (a name that's a little too long: a little smaller, rather than cut)
static void draw_cats_sheet(void) {
  static const char *const TOP_ICON[1 + NSMART] = {"all", "eye_off", "milked", "flame", "clip", "newest"};
  static const unsigned TOP_COL[1 + NSMART] = {0, RGBA(124, 132, 248, 255), RGBA(240, 88, 140, 255), RGBA(246, 146, 60, 255), RGBA(62, 188, 200, 255), RGBA(88, 196, 116, 255)};
  if (cs_at != vault.n || cs_reads != vault_reads) cats_list();
  const int tops = cats_tops(), n = tops + cs_n, rows = (cs_n + 2) / 3, y0 = TOP_FULL + 2, x0 = (W - CS_W) / 2, list = CS_PAD + CS_TOP + 12;
  const int room = H - y0 - 12 - list - CS_PAD, all_h = rows ? rows * (CS_ROW + CS_GAP) - CS_GAP : 26, seen = all_h < room ? all_h : room, ph = list + seen + CS_PAD;
  const float most = fmaxf(0, all_h - seen);
  WINDOW(100 + LS_CATS, GO_UP, x0, y0, CS_W, ph);
  popup_dim(SIDE_DIM, win_up);
  glow_box(x0, y0 + 4, CS_W, ph, 26, 14, RGBA(0, 0, 0, 110));
  rrect(x0, y0, CS_W, ph, 21, SURF);
  if (lsheet_sel >= n) lsheet_sel = n - 1;
  if (lsheet_sel < 0) lsheet_sel = 0;
  Rect ring = {0, 0, 0, 0};
  char l[64];
  // the top: everything, and the smart collections
  const float tw = (CS_W - 2 * CS_PAD - CS_GAP * (tops - 1)) / (float)tops;
  for (int k = 0; k < tops; k++) {
    const float x = x0 + CS_PAD + k * (tw + CS_GAP), y = y0 + CS_PAD, e = win_item(k);
    const int on = k ? smart == k : !smart && cat < 0, num = k ? cs_smart[k - 1] : cs_all;
    const unsigned col = k ? TOP_COL[k] : ACC;
    GROUP(0, (1 - e) * -16, sink(key_of(72, k, 1), touch_on(x, y, tw, CS_TOP)), x + tw / 2, y + CS_TOP / 2, e);
    rrect(x, y, tw, CS_TOP, 14, mix_col(SURF2, col, on ? 0.40f : 0.13f));
    sheen(x, y, tw, CS_TOP, 14, 1, 0.6f, on ? 34 : 14);
    const float big = follow(key_of(72, k, 2), lsheet_sel == k && !touch_mode), cx = x + 29, cy = y + 28;
    SOFT(big > 0 && big < 1);
    circle(cx, cy + 1.5f, 17 + 1.5f * big, RGBA(0, 0, 0, 70));
    circle(cx, cy, 17 + 1.5f * big, col);
    gloss(cx, cy, 17, RGBA(255, 255, 255, 80));
    icon_sc(TOP_ICON[k], cx, cy, 0.86f + 0.08f * big, RGBA(255, 255, 255, 255));
    snprintf(l, sizeof l, "%d", num);
    title_fit(x + 54, y + 36, num ? TEXT : FAINT, 22, l, (int)tw - 62);
    const char *const nm = k ? SMART[k - 1] : tops > 1 ? "Everything" : "All comics";
    text_fit(x + 13, y + 66, on ? TEXT : DIM, size_for(nm, 13, 11, (int)tw - 20), nm, (int)tw - 20);
    if (on) cat_tick(x + tw - 15, y + 15, on_off(key_of(72, k, 3), 1));
    if (lsheet_sel == k) ring = (Rect){x, y, tw, CS_TOP};
    if (hit((int)x, (int)y, (int)tw, CS_TOP)) { lsheet_sel = k; in.pressed |= SCE_CTRL_CROSS; }
  }
  // your categories, three across
  const float cw = (CS_W - 2 * CS_PAD - 2 * CS_GAP) / 3.0f, ly = y0 + list;
  const int over = in.touching && in.down_y > ly && in.down_y < ly + seen;
  if (over && in.moved) { scroll_drag(&cs_scroll, -in.drag_dy, most); cs_v = 0; }
  else if (in.flicked && in.down_y > ly) cs_v = -in.fvy * 1.4f;
  if (!in.touching) {
    if (touch_mode || lsheet_sel < tops) scroll_run(&cs_scroll, &cs_v, most);
    else { // (the chosen one's row kept in sight, with a look at the next)
      const float top = (lsheet_sel - tops) / 3 * (CS_ROW + CS_GAP), a = fminf(most, top + CS_ROW + 24 - seen), b = fmaxf(0, top - 24);
      cs_v = 0;
      if (cs_scroll < a) glide(&cs_scroll, a, 0.28f, 0.4f); else if (cs_scroll > b) glide(&cs_scroll, b, 0.28f, 0.4f);
    }
  }
  int wanted[40], nw = 0;
  {
    CLIP(x0, (int)ly - 6, x0 + CS_W, (int)ly + seen + 6);
    if (!cs_n) text_center(W / 2, ly + 19, DIM, 15, "Nothing here with these filters");
    for (int k = 0; k < cs_n; k++) {
      const float x = x0 + CS_PAD + k % 3 * (cw + CS_GAP), y = ly + k / 3 * (CS_ROW + CS_GAP) - floorf(cs_scroll + 0.5f);
      if (y > ly + seen + 6 || y + CS_ROW < ly - 6) continue;
      const int i = cs_l[k].cover, on = !smart && cs_l[k].cat == cat, cur = lsheet_sel == tops + k, pic = CS_ROW - 12;
      const float e = win_item(tops + (k < 12 ? k : 12)), big = follow(key_of(72, 16 + k % 200, 2), cur && !touch_mode);
      GROUP(0, (1 - e) * -16, sink(key_of(72, 16 + k % 200, 1), over && touch_on(x, y, cw, CS_ROW)), x + cw / 2, y + CS_ROW / 2, e);
      // (its tile, a shade of its picture's own colour)
      unsigned tc, base = i >= 0 && i < vault.n && tint_get(vault.items[i].id, &tc) ? mix_col(SURF2, RGBA(tc >> 16, (tc >> 8) & 255, tc & 255, 255), 0.22f) : SURF2;
      if (on) base = mix_col(SURF2, ACC, 0.40f);
      rrect(x, y, cw, CS_ROW, 14, base);
      sheen(x, y, cw, CS_ROW, 14, 1, 0.6f, on ? 34 : 14);
      // (a small pile: another card shows behind it when there's more than the one)
      const float px = x + 6, py = y + 6, pw = pic * 1.24f;
      if (cs_l[k].n > 1) rrect_round(px + 6 + 2 * big, py + 4, pw, pic - 8, 11, mix_col(base, TEXT, 0.20f));
      vita2d_texture *t = i >= 0 && i < vault.n ? thumb_of(i) : NULL;
      if (t) draw_cover_round(t, px, py, pw, pic, 9, RGBA(255, 255, 255, (int)(255 * thumb_in(i))));
      else if (i >= 0 && i < vault.n && tstate[i] != 3) skeleton(px, py, pw, pic, 9);
      else { rrect(px, py, pw, pic, 9, SURF); icon("folder", px + pw / 2, py + pic / 2, FAINT); }
      if (i >= 0 && i < vault.n && !t) thumb_ask(i, pw, pic, wanted, &nw, 40);
      const float tx = px + pw + 18, room_w = x + cw - tx - (on ? 32 : 12);
      text_fit(tx, y + 32, on || cur ? TEXT : with_alpha(TEXT, 225), size_for(vault.cats[cs_l[k].cat], 17, 14, (int)room_w), vault.cats[cs_l[k].cat], (int)room_w);
      text_fit(tx, y + 52, on ? with_alpha(TEXT, 190) : DIM, 13, cat_count_says(cs_l[k].n, l, sizeof l), (int)room_w);
      if (on) cat_tick(x + cw - 18, y + CS_ROW / 2.0f, on_off(key_of(72, 3, 3), 1));
      if (cur) ring = (Rect){x, y, cw, CS_ROW};
      if (in.tap && in.tap_y >= ly && in.tap_y < ly + seen && hit((int)x, (int)y, (int)cw, CS_ROW)) { lsheet_sel = tops + k; in.pressed |= SCE_CTRL_CROSS; }
    }
    if (lsheet_sel >= tops && ring.w > 0) focus_ring_box(ring.x, ring.y, ring.w, ring.h, 14);
  }
  // (more of them that way: the list fades out at that end)
  if (cs_scroll > 1) grad(x0 + 8, ly - 6, CS_W - 16, 18, SURF, 255, 0, 0);
  if (cs_scroll < most - 1) grad(x0 + 8, ly + seen - 12, CS_W - 16, 18, SURF, 0, 255, 0);
  if (lsheet_sel < tops && ring.w > 0) focus_ring_box(ring.x, ring.y, ring.w, ring.h, 14);
  win_done(26);
  if (nw) ask_thumbs(wanted, nw);
  // the D-pad and the left stick: along the top's tiles, and between the rows, to the one nearest under or over it
  in.pressed |= stick_dirs();
  if (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_DOWN | SCE_CTRL_UP)) {
    int to = lsheet_sel;
    const int k = lsheet_sel - tops;
    if (in.pressed & SCE_CTRL_RIGHT) to++;
    if (in.pressed & SCE_CTRL_LEFT) to--;
    if (in.pressed & SCE_CTRL_DOWN) { if (k < 0) { to = tops + lsheet_sel * 3 / tops; if (to >= n && cs_n) to = n - 1; } else to = to + 3 < n ? to + 3 : k / 3 < (cs_n - 1) / 3 ? n - 1 : n; }
    if (in.pressed & SCE_CTRL_UP) to = k < 0 ? -1 : k < 3 ? (2 * k + 1) * tops / 6 : to - 3;
    if (to < 0 || to >= n) sfx_bump();
    else if (to != lsheet_sel) { lsheet_sel = to; sfx(SFX_TICK); }
  }
  if (in.pressed & SCE_CTRL_CROSS) {
    sfx(SFX_TAB);
    if (lsheet_sel < tops) { smart = lsheet_sel; cat = -1; } else { smart = 0; cat = cs_l[lsheet_sel - tops].cat; }
    refilter(); sel = 0; scroll = 0; lsheet = LS_NONE;
  }
  else if ((in.pressed & SCE_CTRL_CIRCLE) || (in.tap && !(in.tap_x >= x0 && in.tap_x < x0 + CS_W && in.tap_y >= y0 && in.tap_y < y0 + ph))) { sfx(SFX_CLOSE); lsheet = LS_NONE; }
  in.pressed = 0; in.tap = 0;
}

static void lib_after_change(void) { refilter(); if (sel >= nshown) sel = nshown ? nshown - 1 : 0; }

// A sheet's backdrop and body (inside its WINDOW)
static void sheet_frame(int x, int y, int w, int h) {
  popup_dim(SIDE_DIM, win_up);
  rrect(x, y, w, h, 16, SURF);
}
// The chosen row's light, going from one row to the next (key: whose)
// (y: where in its list the row lies; by: how far the list is moved)
static void row_light(int key, float x, float y, float by, float w, float h, float r, unsigned c) {
  const float at = follow_from(key_of(key, x, w), y, y, 0.42f);
  SOFT(at != y);
  rrect(x, at + by, w, h, r, c);
}
static int sheet_row(int k, int x, int y, int w, int rh, const char *name, const char *value) {
  if (k == lsheet_sel) row_light(5, x + 6, y, 0, w - 12, rh - 4, 10, SURF2);
  text(x + 20, y + rh / 2 + 6, TEXT, 17, name);
  if (value && value[0]) text(x + w - 22 - text_w(16, value), y + rh / 2 + 6, ACC, 16, value);
  if (hit(x, y, w, rh)) { lsheet_sel = k; in.pressed |= SCE_CTRL_CROSS; return 1; }
  return 0;
}
static void sheet_close(void) { sfx(SFX_CLOSE); lsheet = LS_NONE; save_edits_now(); }
// The order: the same thin, tall, very rounded strip as the filters, two columns of big coloured
// icons with their names under them in small type (no picture). The one in use has a green check; the
// D-pad's one is drawn bigger. ←→↑↓ move, ✕ or a tap picks, ○ or a tap outside closes.
static void strip_frame(int x, int y, int w, int h) {
  rrect_round(x, y + 4, w, h, 34, RGBA(0, 0, 0, 90));
  rrect_round(x, y, w, h, 34, SURF);
}
static void draw_sort_sheet(void) {
  static const char *const SORT_ICONS[NSORTS] = {"newest", "oldest", "eye", "star", "milked", "shuffle", "sparkle", "eye_off", "history", "hourglass", "stack"}; // (one per order: a missing one was a crash)
  static const unsigned SORT_COL[NSORTS] = {RGBA(240, 84, 84, 255), RGBA(150, 96, 240, 255), RGBA(80, 196, 110, 255), RGBA(244, 170, 60, 255), RGBA(240, 100, 170, 255),
                                            RGBA(70, 150, 232, 255), RGBA(60, 196, 196, 255), RGBA(150, 150, 160, 255), RGBA(206, 150, 96, 255), RGBA(120, 128, 240, 255), RGBA(232, 120, 90, 255)};
  const int cols = 2, cw = 116, ch = 82, pad = 12, rows = (NSORTS + cols - 1) / cols;
  const int w = cols * cw + 2 * pad, h = rows * ch + 2 * pad, x = W - w - 12, y = (H - h) / 2;
  WINDOW(100 + LS_SORT, GO_RIGHT, x, y, w, h);
  popup_dim(SIDE_DIM, win_up);
  strip_frame(x, y, w, h);
  if (lsheet_sel < 0 || lsheet_sel >= NSORTS) lsheet_sel = cfg.sort;
  for (int k = 0; k < NSORTS; k++) {
    float cx = x + pad + (k % cols) * cw, cy = y + pad + (k / cols) * ch;
    const int on = k == lsheet_sel, cur = k == cfg.sort;
    const float ix = cx + cw / 2, iy = cy + 31, e = win_item(k);
    GROUP(0, (1 - e) * 22, 0.7f + 0.3f * e, ix, iy, e); // (they come in one after another as it opens)
    { // (the D-pad's one grows, the one it left shrinks back)
      const float big = follow(key_of(6, k, 0), on), r = 20 + 3 * big;
      SOFT(big > 0 && big < 1);
      circle(ix, iy + 2, r, RGBA(0, 0, 0, 70));
      circle(ix, iy, r, SORT_COL[k]);
      gloss(ix, iy, r, RGBA(255, 255, 255, 90)); // (glass light on top)
      icon_sc(SORT_ICONS[k], ix, iy, 1.2f + 0.15f * big, RGBA(255, 255, 255, 255));
    }
    const float r = on ? 23 : 20;
    if (cur) { circle(ix + r * 0.74f, iy - r * 0.74f, 8, RGBA(90, 214, 120, 255)); icon("check", ix + r * 0.74f, iy - r * 0.74f, RGBA(20, 12, 16, 255)); }
    int nw = text_w(12, SORTS[k]); if (nw > cw - 4) nw = cw - 4;
    text_fit((int)(cx + (cw - nw) / 2), (int)(cy + 70), on ? TEXT : DIM, 12, SORTS[k], cw - 4);
    if (hit((int)cx, (int)cy, cw, ch)) { lsheet_sel = k; in.pressed |= SCE_CTRL_CROSS; }
  }
  win_done(34);
  // (the D-pad: across the two columns, and between rows)
  int nsel = lsheet_sel;
  if (in.pressed & SCE_CTRL_RIGHT) nsel++;
  if (in.pressed & SCE_CTRL_LEFT) nsel--;
  if (in.pressed & SCE_CTRL_DOWN) nsel += cols;
  if (in.pressed & SCE_CTRL_UP) nsel -= cols;
  if (nsel < 0) nsel = 0;
  if (nsel >= NSORTS) nsel = NSORTS - 1;
  if (nsel != lsheet_sel && (in.pressed & (SCE_CTRL_RIGHT | SCE_CTRL_LEFT | SCE_CTRL_DOWN | SCE_CTRL_UP))) { lsheet_sel = nsel; sfx(SFX_TICK); }
  if ((in.pressed & SCE_CTRL_CROSS) && lsheet_sel >= 0 && lsheet_sel < NSORTS) {
    sfx(SFX_TOGGLE);
    cfg.sort = lsheet_sel; chance_seed = rnd(); refilter(); cfg_save(); sel = 0; scroll = 0;
    say(SORTS[cfg.sort]);
    lsheet = LS_NONE;
  } else if ((in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE)) || (in.tap && !(in.tap_x >= x && in.tap_x < x + w && in.tap_y >= y && in.tap_y < y + h))) sheet_close();
}

// Collections: every collection of the vault (books are in Comics) as a card, its cover (the item
// chosen as its cover, else its first) and how many it holds. ✕ or a tap shows it in the Library.
#define NCOLL_MAX 96
static struct { const char *name; int cover, n; } colls[NCOLL_MAX];
static int ncolls, colls_sel, colls_n_at = -1, colls_reads;
static float colls_scroll;
static void colls_list(void) {
  comics_scan();
  ncolls = 0;
  for (int i = 0, k = 0; i < vault.n; i++) {
    const LvItem *it = &vault.items[i];
    if (is_comic(i) || !it->collection[0]) continue;
    if (k >= ncolls || strcmp(colls[k].name, it->collection)) for (k = 0; k < ncolls && strcmp(colls[k].name, it->collection); k++) {} // (often the last one's)
    if (k == ncolls) { if (ncolls == NCOLL_MAX) continue; colls[k].name = it->collection; colls[k].cover = i; colls[k].n = 0; ncolls++; }
    colls[k].n++;
    if (it->cover) colls[k].cover = i;
  }
  colls_n_at = vault.n; colls_reads = vault_reads;
}
static void colls_open(void) {
  colls_list();
  colls_sel = 0; colls_scroll = 0;
  for (int k = 0; k < ncolls; k++) if (lf.coll[0] && !strcmp(colls[k].name, lf.coll)) colls_sel = k;
  lsheet = LS_COLLS;
  sfx(SFX_OPEN);
}
static void draw_colls_sheet(void) {
  if (colls_n_at != vault.n || colls_reads != vault_reads) colls_list(); // (their names are the vault's own)
  const int cols = 4, cw = 196, chh = 150, gap = 16, top = 86;
  const float x0 = (W - (cols * cw + (cols - 1) * gap)) / 2.0f;
  WINDOW(100 + LS_COLLS, GO_BACK, 0, 0, W, H);
  popup_backdrop(120, win_up);
  { GROUP_NONE(); vita2d_draw_rectangle(0, 0, W, H, with_alpha(BG, (int)(235 * win_up))); }
  title(x0, 53, TEXT, 28, "Collections");
  char sub[48]; snprintf(sub, sizeof sub, "%d", ncolls);
  title(x0 + title_w(28, "Collections") + 12, 53, ACC, 20, sub);
  text(W - x0 - text_w(13, "✕ open  ·  ○ close"), 50, FAINT, 13, "✕ open  ·  ○ close");
  if (!ncolls) { text_center(W / 2, H / 2, DIM, 18, "No collections yet: choose some items, then Collection"); }
  // (the chosen card kept in sight)
  int row = colls_sel / cols;
  float want = row * (chh + 38 + gap) - (H - top - (chh + 38)) / 2.0f;
  int rows = (ncolls + cols - 1) / cols;
  float maxs = fmaxf(0, rows * (chh + 38 + gap) - gap - (H - top - 16));
  want = fminf(fmaxf(want, 0), maxs);
  glide(&colls_scroll, want, 0.25f, 0.4f);
  int wanted[24], nw = 0;
  clip_to(0, top - 6, W, H);
  for (int k = 0; k < ncolls; k++) {
    float cx = x0 + (k % cols) * (cw + gap), cy = top + (k / cols) * (chh + 38 + gap) - floorf(colls_scroll + 0.5f);
    if (cy > H || cy + chh + 38 < top - 6) continue;
    const float e0 = win_item(k % 12), e = 1;
    GROUP(0, (1 - e0) * 26, 0.94f + 0.06f * e0, cx + cw / 2, cy + chh / 2, e0);
    int on = k == colls_sel, i = colls[k].cover;
    const float grow = 4 * follow(key_of(7, k, 0), on);
    SOFT(grow > 0 && grow < 4);
    // (a stack: two cards behind the cover, for a collection)
    rrect_round(cx + 10, cy - 8, cw - 20, chh, 12, with_alpha(mix_col(SURF2, ACC, 0.18f), (int)(150 * e)));
    rrect_round(cx + 5, cy - 4, cw - 10, chh, 12, with_alpha(mix_col(SURF2, ACC, 0.30f), (int)(220 * e)));
    rrect_round(cx - grow + 2, cy - grow + 5, cw + 2 * grow, chh + 2 * grow, 12, RGBA(0, 0, 0, (int)(90 * e)));
    vita2d_texture *t = i >= 0 && i < vault.n ? thumb_of(i) : NULL;
    if (t) draw_cover_round(t, cx - grow, cy - grow, cw + 2 * grow, chh + 2 * grow, 12, RGBA(255, 255, 255, (int)(255 * e)));
    else if (i < 0 || i >= vault.n || tstate[i] == 3) blank_card(cx - grow, cy - grow, cw + 2 * grow, chh + 2 * grow, 12, "No picture");
    else skeleton(cx - grow, cy - grow, cw + 2 * grow, chh + 2 * grow, 12);
    thumb_ask(i, cw, chh, wanted, &nw, 24);
    char cnt[24]; snprintf(cnt, sizeof cnt, "%d", colls[k].n);
    int tw = text_w(13, cnt);
    rrect_round(cx + cw - tw - 22 + grow, cy + 8 - grow, tw + 16, 22, 11, RGBA(0, 0, 0, 170));
    text(cx + cw - tw - 14 + grow, cy + 24 - grow, TEXT, 13, cnt);
    text_fit((int)cx + 2, (int)(cy + chh + 26), with_alpha(on ? TEXT : DIM, (int)(255 * e)), 16, colls[k].name, cw - 4);
    if (on) focus_ring_box((int)(cx - grow), (int)(cy - grow), (int)(cw + 2 * grow), (int)(chh + 2 * grow), 12);
    if (hit((int)cx, (int)cy, cw, chh + 34)) { colls_sel = k; in.pressed |= SCE_CTRL_CROSS; }
  }
  clip_off();
  win_done(0);
  if (nw) ask_thumbs(wanted, nw);
  int ns = colls_sel;
  if (in.pressed & SCE_CTRL_RIGHT) ns++;
  if (in.pressed & SCE_CTRL_LEFT) ns--;
  if (in.pressed & SCE_CTRL_DOWN) ns += cols;
  if (in.pressed & SCE_CTRL_UP) ns -= cols;
  if (ns < 0) ns = 0;
  if (ns >= ncolls) ns = ncolls - 1;
  if (ns >= 0 && ns != colls_sel) { colls_sel = ns; sfx(SFX_TICK); }
  if ((in.pressed & SCE_CTRL_CROSS) && colls_sel >= 0 && colls_sel < ncolls) {
    sfx(SFX_OPEN);
    snprintf(lf.coll, sizeof lf.coll, "%s", colls[colls_sel].name);
    if (cfg.lmode == 3) cfg.lmode = 0;
    refilter(); sel = 0; scroll = 0;
    say(colls[colls_sel].name);
    lsheet = LS_NONE;
  } else if (in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE)) sheet_close();
}

// the vault's collections, for cycling through
static int coll_next(int d) {
  // (a small list made each time: collections are few)
  const char *names[64];
  int n = 0;
  for (int i = 0, k = 0; i < vault.n && n < 64; i++) {
    const char *c = vault.items[i].collection;
    if (!c[0] || (k < n && !strcmp(names[k], c))) continue; // (often the last one's)
    for (k = 0; k < n && strcmp(names[k], c); k++) {}
    if (k == n) names[n++] = c;
  }
  int cur = -1;
  for (int k = 0; k < n; k++) if (!strcmp(names[k], lf.coll)) cur = k;
  int nx = cur + d;
  if (nx < -1) nx = n - 1;
  if (nx >= n) nx = -1;
  if (nx < 0) lf.coll[0] = 0; else snprintf(lf.coll, sizeof lf.coll, "%s", names[nx]);
  return n;
}

// The filters: a thin, tall, very rounded strip, two columns of big icons with their names and what
// each is set to. ←→↑↓ move, ✕ (or a tap) the next value, L / R the one before or after, ○ closes.
// (Show, Album and Card size aren't here: the modes at the top and a pinch do those; the tags are the
//  tab at the right edge)
static void draw_filters_sheet(void) {
  if (!saved_loaded) saved_load();
  enum { F_SEARCH, F_NSFW, F_STARS, F_COLL, F_SAVED, F_SAVE, F_RESET, F_N };
  static const char *const IC[F_N] = {"search", "flame", "star", "stack", "bookmark", "save", "eraser"};
  static const char *const NM[F_N] = {"Search", "NSFW level", "Stars", "Collection", "Saved filters", "Save filters", "Clear all"};
  const int cols = 2, cw = 116, ch = 102, pad = 12, rows = (F_N + cols - 1) / cols;
  int w = cols * cw + 2 * pad, h = rows * ch + 2 * pad, x = W - w - 12, y = (H - h) / 2;
  WINDOW(100 + LS_FILTERS, GO_RIGHT, x, y, w, h);
  popup_dim(SIDE_DIM, win_up);
  strip_frame(x, y, w, h);
  if (lsheet_sel < 0 || lsheet_sel >= F_N) lsheet_sel = 0;
  char v[160];
  for (int k = 0; k < F_N; k++) {
    int cx = x + pad + (k % cols) * cw, cy = y + pad + (k / cols) * ch, on = k == lsheet_sel;
    const char *val = "";
    switch (k) {
      case F_SEARCH: val = query[0] ? query : ""; break;
      case F_NSFW: if (lf.nsfw_max) snprintf(v, sizeof v, "up to %d", lf.nsfw_max); else snprintf(v, sizeof v, "Any"); val = v; break;
      case F_STARS: val = lf.stars_min == 0 ? "Any" : lf.stars_min == 1 ? "★ and up" : lf.stars_min == 2 ? "★★ and up" : "★★★"; break;
      case F_COLL: val = lf.coll[0] ? lf.coll : "All"; break;
      case F_SAVED: val = nsaved_f ? "‹ choose ›" : "none yet"; break;
      default: break;
    }
    int lit = (k == F_NSFW && lf.nsfw_max) || (k == F_STARS && lf.stars_min) || (k == F_COLL && lf.coll[0]) || (k == F_SEARCH && query[0]);
    const float e = win_item(k);
    GROUP(0, (1 - e) * 22, 0.7f + 0.3f * e, cx + cw / 2, cy + 38, e); // (one after another, as it opens)
    icon_sc(IC[k], cx + cw / 2, cy + (val[0] ? 32 : 38), 1.45f + 0.2f * follow(key_of(8, k, 0), on), lit || on ? ACC : TEXT); // (the D-pad's one: bigger)
    int nw = text_w(13, NM[k]); if (nw > cw - 12) nw = cw - 12;
    text_fit(cx + (cw - nw) / 2, cy + (val[0] ? 68 : 76), on ? TEXT : DIM, 13, NM[k], cw - 12);
    if (val[0]) { int vw = text_w(12, val); if (vw > cw - 14) vw = cw - 14; text_fit(cx + (cw - vw) / 2, cy + 87, lit ? ACC : FAINT, 12, val, cw - 14); }
    if (hit(cx, cy, cw, ch)) { lsheet_sel = k; in.pressed |= SCE_CTRL_CROSS; }
  }
  win_done(34);
  // (moving: across the two columns, down and up the rows)
  { int s0 = lsheet_sel;
    if (in.pressed & SCE_CTRL_RIGHT) lsheet_sel = lsheet_sel + 1 < F_N ? lsheet_sel + 1 : lsheet_sel;
    if (in.pressed & SCE_CTRL_LEFT) lsheet_sel = lsheet_sel > 0 ? lsheet_sel - 1 : 0;
    if (in.pressed & SCE_CTRL_DOWN) lsheet_sel = lsheet_sel + cols < F_N ? lsheet_sel + cols : lsheet_sel;
    if (in.pressed & SCE_CTRL_UP) lsheet_sel = lsheet_sel - cols >= 0 ? lsheet_sel - cols : lsheet_sel;
    if (s0 != lsheet_sel) sfx(SFX_TICK); }
  int d = (in.pressed & (SCE_CTRL_CROSS | SCE_CTRL_RTRIGGER)) ? 1 : (in.pressed & SCE_CTRL_LTRIGGER) ? -1 : 0;
  static int saved_k = -1;
  if (d) {
    int changed = 1;
    switch (lsheet_sel) {
      case F_SEARCH: changed = 0; if ((in.pressed & SCE_CTRL_CROSS) && !ime_open) ime_start(2, "Search: tags, -not, ~any, artist:*", query, 0); break;
      case F_NSFW: lf.nsfw_max = (lf.nsfw_max + d + 11) % 11; break;
      case F_STARS: lf.stars_min = (lf.stars_min + d + 4) % 4; break;
      case F_COLL:
        if (in.pressed & SCE_CTRL_CROSS) { changed = 0; colls_open(); break; } // (✕: the collections, with their covers; L / R go through them)
        if (!coll_next(d)) { changed = 0; sfx_nope(); say("No collections in this vault"); } break;
      case F_SAVED:
        if (!nsaved_f) { changed = 0; break; }
        saved_k = (saved_k + d + nsaved_f + 1) % (nsaved_f + 1) - 0;
        if (saved_k >= nsaved_f) saved_k = 0;
        saved_apply(saved_k);
        { char m[80]; snprintf(m, sizeof m, "%s", saved[saved_k].name); say(m); }
        break;
      case F_SAVE: changed = 0; if ((in.pressed & SCE_CTRL_CROSS) && !ime_open) ime_start(5, "A name for these filters", "", 0); break;
      case F_RESET: cfg.kind = 0; lf.nsfw_max = lf.stars_min = lf.album = 0; lf.coll[0] = 0; query[0] = 0; cat = -1; break;
    }
    if (changed) { sfx(SFX_TOGGLE); search_changed(); cfg_save(); }
  }
  // (□ removes the saved filter shown)
  if (lsheet_sel == F_SAVED && (in.pressed & SCE_CTRL_SQUARE) && saved_k >= 0 && saved_k < nsaved_f) {
    memmove(&saved[saved_k], &saved[saved_k + 1], (nsaved_f - saved_k - 1) * sizeof *saved);
    nsaved_f--;
    saved_k = -1;
    saved_write();
    sfx(SFX_DELETE);
    say("Saved filter removed");
    in.pressed &= ~SCE_CTRL_SQUARE;
  }
  if ((in.pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_SQUARE)) || (in.tap && !(in.tap_x >= x && in.tap_x < x + w && in.tap_y >= y && in.tap_y < y + h))) sheet_close();
  in.pressed = 0; in.tap = 0;
}

// the tags of what's shown, most common first: ✕ adds one to the search, □ leaves it out
typedef struct { const char *t; int len, count; } TagCount;
static TagCount tcounts[48];
static int ntcounts;
// (counted 3 ms a frame, in a big vault they're hundreds of thousands of words; the last count stands till it's through.
//  tab: a count under way, at: how far down what's shown. The words are the vault's own: nothing of it outlives a vault)
static struct { TagCount *tab; int at, reads; } tags;
static void tags_step(void) {
  enum { CAP = 4096 };
  if (tags.reads != vault_reads) { tags.reads = vault_reads; ntcounts = 0; free(tags.tab); tags.tab = NULL; }
  if (tags.at < 0) { tags.at = 0; free(tags.tab); tags.tab = calloc(CAP, sizeof *tags.tab); }
  TagCount *const tab = tags.tab;
  if (!tab) return;
  const uint64_t till = sceKernelGetProcessTimeWide() + 3000;
  while (tags.at < nshown) {
    if ((tags.at & 7) == 7 && sceKernelGetProcessTimeWide() > till) { live(); return; }
    const char *p = vault.items[shown[tags.at++]].tags;
    while (*p) {
      while (*p == ' ') p++;
      const char *e = p;
      while (*e && *e != ' ') e++;
      int len = (int)(e - p);
      if (len > 0) {
        unsigned long hsh = 5381;
        for (int i = 0; i < len; i++) hsh = hsh * 33 ^ (unsigned char)p[i];
        unsigned at = hsh & (CAP - 1);
        int probes = 0;
        while (tab[at].t && !(tab[at].len == len && !memcmp(tab[at].t, p, len)) && probes++ < CAP) at = (at + 1) & (CAP - 1);
        if (!tab[at].t) { tab[at].t = p; tab[at].len = len; }
        if (tab[at].len == len && !memcmp(tab[at].t, p, len)) tab[at].count++; // (a full table: not someone else's count)
      }
      p = e;
    }
  }
  ntcounts = 0;
  for (int k = 0; k < CAP; k++) {
    if (!tab[k].t) continue;
    int at = ntcounts < 48 ? ntcounts++ : -1;
    if (at < 0) { int low = 0; for (int j = 1; j < 48; j++) if (tcounts[j].count < tcounts[low].count) low = j; if (tab[k].count <= tcounts[low].count) continue; at = low; }
    tcounts[at] = tab[k];
  }
  for (int a = 0; a < ntcounts; a++)
    for (int b = a + 1; b < ntcounts; b++)
      if (tcounts[b].count > tcounts[a].count) { TagCount t = tcounts[a]; tcounts[a] = tcounts[b]; tcounts[b] = t; }
  free(tab); tags.tab = NULL;
}
static void count_tags(void) { tags.at = -1; tags_step(); }
// ---------- the tags sidebar: the arrow at the right edge, or a swipe in from it ----------
// The tags of what's shown, most found first, in big rows: a tap adds one to the search, a swipe left
// on a row (or □) leaves it out; the search's words sit on top, a tap on one takes it away. A swipe
// right on the panel, a tap beside it, ○ or the arrow close it. The tag pointers point into the
// vault's strings: counted again whenever it opens or what's shown changes.
static float side_t, side_scroll; static Spring side_sp;
static int side_open, side_sel, side_counted_n = -1;
static void side_set(int open) {
  if (open == side_open) return;
  side_open = open;
  sfx(open ? SFX_OPEN : SFX_CLOSE);
  if (open) { count_tags(); side_counted_n = nshown; side_sel = 0; side_scroll = 0; chrome_target = 0; }
}
// (before the Library takes the touch: the arrow tab, or a swipe in from the edge)
static int side_gesture(void) {
  if (lsheet != LS_NONE || side_open || selecting) return 0;
  if (hit(W - 44, (TOP + H - BAR) / 2 - 70, 44, 140)) { side_set(1); return 1; }
  if (in.touching && in.down_x > W - 30 && in.down_y > TOP && in.down_y < H - BAR && in.down_x - in.tx > 46 && abs(in.down_x - in.tx) > 2 * abs(in.ty - in.down_y)) { side_set(1); return 1; }
  return 0;
}
static void draw_side_tab(void) {
  if (side_t > 0.01f) return;
  // (a tab at the edge that says what it opens: the tag icon, "Tags", the arrow; centred between the
  //  top bar and the tab bar, the three evenly apart)
  int tx = W - 40, th = 128, ty = (TOP + H - BAR) / 2 - th / 2, tw = 48;
  glass(tx, ty, tw, th, 0);
  icon("tag", tx + 20, ty + 32, ACC);
  text_center(tx + 20, ty + 68, TEXT, 12, "Tags");
  icon("chev_l", tx + 20, ty + 96, DIM);
}
// the search's words: where the k-th starts and its length (-1: no such word)
static int query_word(int k, int *len) {
  const char *p = query;
  for (int i = 0; *p; i++) {
    while (*p == ' ') p++;
    const char *e = p;
    while (*e && *e != ' ') e++;
    if (e == p) break;
    if (i == k) { *len = (int)(e - p); return (int)(p - query); }
    p = e;
  }
  return -1;
}
static void side_changed(void) {
  search_changed();
  side_counted_n = -1; side_sel = 0; side_scroll = 0;
}
static void side_add(int k, int out) {
  if (k < 0 || k >= ntcounts) return;
  char add[100];
  snprintf(add, sizeof add, "%s%.*s", out ? "-" : "", tcounts[k].len > 90 ? 90 : tcounts[k].len, tcounts[k].t);
  size_t ql = strlen(query);
  if (ql + strlen(add) + 2 >= sizeof query) { sfx_nope(); return; }
  if (ql) strcat(query, " ");
  strcat(query, add);
  sfx(out ? SFX_DELETE : SFX_TOGGLE);
  side_changed();
}
static void draw_side(void) {
  side_t = spring(&side_sp, side_open, side_open ? 0.27f : 0.34f, 1, 0.002f);
  if (side_t <= 0) { side_sp = (Spring){0}; side_t = 0; return; }
  if (!side_open) in_none();
  if (side_open && !search_on && side_counted_n != nshown) { count_tags(); side_counted_n = nshown; }
  tags_step();
  const int pw = 340;
  const int x = W - pw;
  vita2d_draw_rectangle(0, 0, W, H, RGBA(0, 0, 0, (int)(SIDE_DIM * side_t)));
  GROUP((1 - side_t) * pw, 0, 1, 0, 0, 1);
  vita2d_draw_rectangle(x, 0, pw, H, SURF);
  vita2d_draw_rectangle(x, 0, 2, H, with_alpha(TEXT, 20));
  icon("tag", x + 28, 30, ACC);
  title(x + 48, 38, TEXT, 22, "Tags");
  // the close arrow
  rrect(x + pw - 58, 10, 48, 40, 20, SURF2);
  icon("chev_r", x + pw - 34, 30, TEXT);
  int closing = hit(x + pw - 62, 6, 56, 48);
  // the search's words, on top: a tap takes one away
  int y = 60, wx = x + 14;
  for (int k = 0; k < 12; k++) {
    int len, at = query_word(k, &len);
    if (at < 0) break;
    char w[80];
    snprintf(w, sizeof w, "%.*s", len > 60 ? 60 : len, query + at);
    int cw = text_w(15, w) + 46;
    if (cw > pw - 28) cw = pw - 28;
    if (wx + cw > x + pw - 14) { wx = x + 14; y += 44; }
    rrect(wx, y, cw, 38, 19, w[0] == '-' ? RGBA(150, 60, 70, 255) : with_alpha(ACC, 150));
    text_fit(wx + 14, y + 25, TEXT, 15, w, cw - 40);
    icon("xmark", wx + cw - 18, y + 19, TEXT);
    if (hit(wx, y, cw, 38)) {
      // (the search again without that word)
      char nq[sizeof query] = "";
      for (int j = 0; ; j++) {
        int l2, a2 = query_word(j, &l2);
        if (a2 < 0) break;
        if (j == k) continue;
        size_t o = strlen(nq);
        if (o + l2 + 2 >= sizeof nq) break;
        if (o) nq[o++] = ' ';
        memcpy(nq + o, query + a2, l2);
        nq[o + l2] = 0;
      }
      snprintf(query, sizeof query, "%s", nq);
      sfx(SFX_CLOSE);
      side_changed();
      in.tap = 0;
      break;
    }
    wx += cw + 8;
  }
  if (query[0]) y += 48;
  else { text_fit(x + 20, y + 16, FAINT, 13, "Tap one to search for it", pw - 40); y += 30; }
  // the rows
  // (dragged and flicked, by fractions of a row; the chosen one kept in sight as the D-pad moves it)
  const int top = y, rh = 50;
  const float view = H - top - 10, max_s = fmaxf(0, ntcounts * rh - view);
  static float side_v; static Spring side_go; static int was_touch, was_sel, side_pad;
  float px = side_scroll * rh;
  const int mine = in.down_x >= x && in.down_y >= top;
  if (in.touching && mine) { if (abs(in.ty - in.down_y) > abs(in.tx - in.down_x)) scroll_drag(&px, -in.drag_dy, max_s); side_v = 0; side_pad = 0; }
  else if (in.flicked && mine && abs(in.ty - in.down_y) > abs(in.tx - in.down_x)) side_v = -in.fvy * 1.6f;
  // (a finger let go: a swipe right on the panel closes it)
  if (!in.touching && was_touch) {
    int dx = in.tx - in.down_x, dy = in.ty - in.down_y;
    // (a swipe on a tag no longer leaves it out: the swipe that opens the pane set it off. □ still does)
    if (dx > 90 && abs(dx) > 2 * abs(dy) && in.down_x >= x) closing = 1;
  }
  was_touch = in.touching;
  if (side_sel != was_sel) { was_sel = side_sel; side_pad = 1; side_v = 0; }
  if (side_pad && !in.touching) {
    const float at = side_sel * rh, to = floorf(fminf(fmaxf(0, at < px ? at : at + rh > px + view ? at + rh - view : px), max_s));
    side_go.x = px; px = spring(&side_go, to, 0.3f, 1, 0.1f);
    if (px == to) side_pad = 0;
  } else if (!in.touching) { scroll_run(&px, &side_v, max_s); side_go.v = 0; }
  side_scroll = px / rh;
  // (the rows go by smoothly, cut off at the words above them)
  const float at = floorf(px + 0.5f);
  CLIP(x, top, W, H);
  SCROLLED(0, at - px);
  for (int k = at > 0 ? (int)at / rh : 0; k < ntcounts; k++) {
    const int ry = top + k * rh - (int)at, off = 0;
    if (ry > H) break;
    if (k == side_sel) row_light(10, x + 10, top + k * rh + 3, -at, pw - 20, rh - 6, 14, SURF2);
    char t[100];
    snprintf(t, sizeof t, "%.*s", tcounts[k].len > 90 ? 90 : tcounts[k].len, tcounts[k].t);
    for (char *c = t; *c; c++) if (*c == '_') *c = ' ';
    char cn[16];
    snprintf(cn, sizeof cn, "%d", tcounts[k].count);
    text_fit(x + 24 + off, ry + 32, TEXT, 17, t, pw - 100);
    text(x + pw - 24 - text_w(14, cn) + off, ry + 31, FAINT, 14, cn);
    if (in.tap_y >= top && hit(x + 10, ry, pw - 20, rh)) { side_sel = k; side_add(k, 0); break; }
  }
  if (!ntcounts && !tags.tab && !search_on) text(x + 24, top + 30, DIM, 15, "No tags on what's shown");
  // buttons: ↑↓ choose, ✕ add, □ leave out, ○ (or the arrow, or a tap beside) close
  if (in.pressed & SCE_CTRL_DOWN) { if (side_sel + 1 < ntcounts) { side_sel++; sfx(SFX_TICK); } }
  if (in.pressed & SCE_CTRL_UP) { if (side_sel > 0) { side_sel--; sfx(SFX_TICK); } }
  if (in.pressed & SCE_CTRL_CROSS) side_add(side_sel, 0);
  // (leaving a tag out: no longer offered, by swipe or by □)
  if (closing || (in.pressed & SCE_CTRL_CIRCLE) || (in.tap && in.tap_x < x)) side_set(0);
  in.pressed = 0; in.tap = 0;
}

// ---------- editing one item (quick actions, the full view's details) ----------
// An item's tags, in the keyboard. It holds 2,048 letters: with more than that, the last of them stay here, and come
// back behind what was typed. The item by its number: another may have come in before it meanwhile
static char *tags_past, tags_uid[24];
static void item_tags_ask(int i) {
  const LvItem *it = &vault.items[i];
  size_t k = strlen(it->tags);
  if (k > 2000) for (k = 2000; k && it->tags[k] != ' ';) k--;
  char *first = strdup(it->tags), *past = strdup(it->tags + k);
  if (first && past) {
    first[k] = 0;
    free(tags_past);
    tags_past = past; past = NULL;
    snprintf(tags_uid, sizeof tags_uid, "%s", it->uid);
    ime_start(4, "Tags (separated by spaces)", first, 0);
  } else no_memory();
  free(first); free(past);
}
static int item_tags_put(const char *typed) {
  char *t = NULL;
  int ok = 0;
  for (int i = 0; i < vault.n && tags_past; i++) {
    if (strcmp(vault.items[i].uid, tags_uid)) continue;
    if ((t = malloc(strlen(typed) + strlen(tags_past) + 2))) {
      sprintf(t, "%s%s%s", typed, typed[0] && tags_past[0] && tags_past[0] != ' ' ? " " : "", tags_past);
      ok = item_put(i, "tags", t);
    } else no_memory();
    break;
  }
  free(t);
  free(tags_past); tags_past = NULL;
  return ok;
}
static void set_int(int i, const char *col, int v) {
  char b[16];
  snprintf(b, sizeof b, "%d", v);
  item_put(i, col, b); // (quality and nsfw only, here)
}
static void set_category(int i, int d) {
  if (vault.ncats < 1) return;
  int c = vault.hot[i].cat;
  for (int tries = 0; tries < vault.ncats; tries++) {
    c = (c + d + vault.ncats) % vault.ncats;
    if (vault.cat_counts[c] > 0 || c == vault.hot[i].cat) break;
  }
  if (c != vault.hot[i].cat) item_put(i, "category", vault.cats[c]);
}
// (the Settings' delete-everything rows only: the first press arms it (3 s), the second does it.
//  An item, or the chosen ones, are deleted at once)
static int delete_confirmed(void) {
  if (delete_armed && frame_no - delete_armed_at < 180) { delete_armed = 0; return 1; }
  delete_armed = 1;
  delete_armed_at = frame_no;
  sfx(SFX_ERROR);
  say("Press again to delete them for good");
  return 0;
}
// the chosen ones, deleted for good (the bar's Delete, the sheet's)
static void library_shrank(void);
static void delete_picked(void) {
  // (the list closed up at once; the index and the files moved by the saving thread: hundreds picked
  //  never hold the screen up)
  if (picked && vault_drop_undo(picked) < 0) return; // (the pill that comes says how many, with its Undo)
  sfx(SFX_DELETE);
  selecting = 0;
  lsheet = LS_NONE;
  library_shrank();
}
// Items left the vault, or came back into it: what's kept of each by its number goes with it to its new one, so
// every picture there is stays (and nothing on the screen has to load again).
// (where each of them is now, by its number before: -1 it's gone. NULL: the list isn't the same one, only shorter or longer)
static int *lib_moves(void) {
  const int n0 = tkeys, n1 = vault.n;
  int *to = tkey ? malloc((n0 + 1) * sizeof *to) : NULL, i = 0, same = 0;
  for (int j = 0; to && j < n0; j++) {
    to[j] = -1;
    if (!tkey[j]) continue;
    if (n1 > n0) while (i < n1 && item_key(i) != tkey[j]) i++; // (the ones back lie in between)
    if (i < n1 && item_key(i) == tkey[j]) { to[j] = i++; same++; }
  }
  if (to && same < (n0 < n1 ? n0 : n1)) { free(to); to = NULL; }
  return to;
}
static void items_moved(const int *to, int n0); // (synced.c)
static void library_shrank(void) {
  pthread_mutex_lock(&mx);
  vgen++;
  nwant = nfar = far_at = nmakes = makes_at = 0;
  big_ask.item = -1;
  big_pref_item = -1; big_pref_bad = -1;
  int *to = lib_moves();
  const int n0 = tkeys, n1 = vault.n;
  signed char *ts = calloc(tcap + 1, 1); // (each has the room it had: a delete can be taken back)
  short *so = malloc((tcap + 1) * sizeof *so);
  volatile unsigned short *zh = calloc(tcap + 1, sizeof *zh);
  unsigned char *fi = calloc(tcap + 1, 1);
  if (to && ts && so && zh && fi) {
    for (int i = 0; i <= tcap; i++) so[i] = -1;
    for (int j = 0; j < n0; j++) if (to[j] >= 0) {
      const int i = to[j];
      ts[i] = tstate[j] == 1 ? (slot_of[j] >= 0 ? 2 : 0) : tstate[j]; // (asked for, and that's dropped: asked again)
      so[i] = slot_of[j]; zh[i] = tsize_h[j]; fi[i] = tfine[j];
    }
    free(tstate); free(slot_of); free((void *)tsize_h); free(tfine);
    tstate = ts; slot_of = so; tsize_h = zh; tfine = fi;
#define MOVED(i) ((i) >= 0 && (i) < n0 ? to[i] : -1)
    for (int k = 0; k < TRAY_PICS; k++) lib_tray.p[k].item = MOVED(lib_tray.p[k].item);
    for (int c = 0; c < 2; c++) { bigc_item[c] = MOVED(bigc_item[c]); bigc_near[c] = -1; }
    big_item = MOVED(big_item); lib_pop_item = MOVED(lib_pop_item);
#undef MOVED
    int w = 0; // (what's shown too: a search may still be going on over it)
    for (int k = 0; k < nshown; k++) if (shown[k] < n0 && to[shown[k]] >= 0) shown[w++] = to[shown[k]];
    nshown = w;
  } else { // (not known, or no memory: all of it from the start)
    free(ts); free(so); free((void *)zh); free(fi);
    for (int i = 0; i <= tcap; i++) { tstate[i] = 0; slot_of[i] = -1; tsize_h[i] = 0; tfine[i] = 0; }
    tray_forget(&lib_tray);
    for (int c = 0; c < 2; c++) bigc_item[c] = -1;
    big_item = -1; lib_pop_item = -1;
    nshown = 0;
  }
  comics_moved(to, n0);
  items_moved(to, n0);
  picks_moved(to, n0);
  const int known = to != NULL && comic_n >= 0;
  free(to);
  item_keys(0);
  pthread_mutex_unlock(&mx);
  for (int c = 0; c < 2; c++) if (bigc_item[c] < 0) { release_tex(bigc_tex[c]); bigc_tex[c] = NULL; }
  stage_drop(&big_in.s); fine_drop(&vfine);
  if (big_item < 0) { release_tex(big_tex); big_tex = NULL; }
  // (only gone ones: what's left is in its order as it was. Not when a book may need another cover, or one's back)
  if (n1 < n0 && known && !comic_due && !book_shelf && !shown_custom) { lhero_build(); lgrid_build(); if (sel >= nshown) sel = nshown ? nshown - 1 : 0; }
  else lib_after_change();
}
static int delete_item(int i) {
  unsigned char *drop = i >= 0 && i < vault.n ? calloc(vault.n + 1, 1) : NULL;
  if (!drop) { sfx(SFX_ERROR); say("It couldn't be deleted"); return -1; }
  drop[i] = 1;
  // (index.csv, then the file into _trash, by the saving thread: the screen goes on)
  const int n = vault_drop_undo(drop); // (a few seconds with an Undo, first)
  free(drop);
  if (n < 0) return -1;
  sfx(SFX_DELETE);
  library_shrank();
  return 0;
}

// the level dial: a half circle; touch along it, or ←/→
static int dial_held(float cx, float cy, float r) { return in.touching && hypotf(in.down_x - cx, in.down_y - cy) < r + 26 && in.down_y < cy + 10; } // (the finger that's down went down on it)
static void level_dial(int i, float cx, float cy, float r, int focus) {
  int lv = vault.items[i].nsfw;
  const float at = follow_from(key_of(21, 1, i), lv, lv, 0.3f); // (its light runs along to a new level)
  {
    SOFT(at != lv);
    for (int k = 1; k <= 10; k++) {
      float a = 3.14159f * (1 - (k - 1) / 9.0f);
      float x = cx + cosf(a) * r, y = cy - sinf(a) * r;
      circle(x, y, 6 + 3 * fmaxf(0, 1 - fabsf(at - k)), mix_col4(with_alpha(TEXT, 50), ACC, cv_01(at - k + 1)));
    }
  }
  char b[8];
  snprintf(b, sizeof b, "%d", lv);
  roll_text(key_of(21, 2, i), cx, cy + 2, focus ? ACC : TEXT, 26, b, 0.5f);
  text_center((int)cx, (int)cy + 20, FAINT, 12, "NSFW level");
  if (dial_held(cx, cy, r) && hypotf(in.tx - cx, in.ty - cy) < r + 60 && in.ty < cy + 10) {
    float a = atan2f(cy - in.ty, in.tx - cx);
    int k = 1 + (int)lroundf((1 - a / 3.14159f) * 9);
    if (k < 1) k = 1;
    if (k > 10) k = 10;
    if (k != lv) { sfx(SFX_TICK); set_int(i, "nsfw", k); }
  }
}
static void stars(int i, float x, float y, int focus) {
  int q = vault.items[i].quality;
  // (a new rating: the stars wiggle, each a moment after the one before, and settle)
  static int s_item = -1, s_q = -1; static unsigned s_at;
  if (s_item != i) { s_item = i; s_q = q; s_at = 0; }
  if (q != s_q) { s_q = q; s_at = frame_no ? frame_no : 1; }
  for (int k = 1; k <= 3; k++) {
    float wy = 0, wx = 0;
    if (s_at) { const float t = run(s_at + (k - 1) * 4, 34); wy = -cv_bump(cv_out2(t)) * 9 * (1 - t); wx = sinf(t * 18.8f) * 2.5f * (1 - t) * (t < 1); }
    SOFT(wx != 0 || wy != 0);
    text(x + (k - 1) * 30 + wx, y + wy, k <= q ? ACC : with_alpha(TEXT, focus ? 120 : 60), 26, "★");
    if (hit((int)x + (k - 1) * 30 - 4, (int)y - 26, 30, 34)) { sfx(SFX_TOGGLE); set_int(i, "quality", k); }
  }
}

// one value for all the ones chosen, and what became of it
static void batch_done(int short_of, const char *done) {
  save_edits_now();
  sfx(short_of ? SFX_ERROR : SFX_DONE);
  char m[200];
  if (short_of) { snprintf(m, sizeof m, "Not enough memory: %d of them stayed as they were", short_of); say(m); }
  else say(done);
  lib_after_change();
}
static void batch_put(const char *col, const char *to, const char *done) {
  int short_of = 0;
  pthread_mutex_lock(&vmx);
  for (int i = 0; i < vault.n; i++) {
    if (!picked || !picked[i]) continue;
    if (lv_item_set(&vault, i, col, to) == 0) edited(); else short_of++;
  }
  pthread_mutex_unlock(&vmx);
  batch_done(short_of, done);
}
// what to do with the ones chosen
static void draw_batch_sheet(void) {
  enum { B_STARS, B_LEVEL, B_CAT, B_TAG, B_HEART, B_COLL, B_SHOW, B_SEND, B_ALL, B_DELETE, B_N };
  static int stars_v = 2, level_v = 5, cat_v = 0;
  int w = 440, x = W / 2 - w / 2, y = 22, rh = 44;
  WINDOW(100 + LS_BATCH, GO_BACK, x, y, w, B_N * rh + 60);
  sheet_frame(x, y, w, B_N * rh + 60);
  char t[80];
  snprintf(t, sizeof t, "%d chosen", npicked);
  title(x + 20, y + 32, TEXT, 20, t);
  char v[96];
  for (int k = 0; k < B_N; k++) {
    int ry = y + 46 + k * rh;
    switch (k) {
      case B_STARS: snprintf(v, sizeof v, "‹ %s ›  ✕ set", stars_v == 1 ? "★" : stars_v == 2 ? "★★" : "★★★"); sheet_row(k, x, ry, w, rh, "Stars", v); break;
      case B_LEVEL: snprintf(v, sizeof v, "‹ %d ›  ✕ set", level_v); sheet_row(k, x, ry, w, rh, "NSFW level", v); break;
      case B_CAT: snprintf(v, sizeof v, "‹ %s ›  ✕ move", vault.ncats ? vault.cats[cat_v % vault.ncats] : "-"); sheet_row(k, x, ry, w, rh, "Category", v); break;
      case B_TAG: sheet_row(k, x, ry, w, rh, "Add a tag…", ""); break;
      case B_HEART: sheet_row(k, x, ry, w, rh, "Mark them as milked", ""); break;
      case B_COLL: sheet_row(k, x, ry, w, rh, "Put them in a collection…", ""); break;
      case B_SHOW: sheet_row(k, x, ry, w, rh, "A slideshow of them", ""); break;
      case B_SEND: sheet_row(k, x, ry, w, rh, "Send them to another Vita\u2026", ""); break;
      case B_ALL: sheet_row(k, x, ry, w, rh, npicked < nshown ? "Choose all shown" : "Choose none", ""); break;
      case B_DELETE: sheet_row(k, x, ry, w, rh, "Delete them", ""); break;
    }
  }
  win_done(16);
  if (in.pressed & (SCE_CTRL_DOWN | SCE_CTRL_UP)) sfx(SFX_TICK);
  if (in.pressed & SCE_CTRL_DOWN) lsheet_sel = (lsheet_sel + 1) % B_N;
  if (in.pressed & SCE_CTRL_UP) lsheet_sel = (lsheet_sel + B_N - 1) % B_N;
  int d = (in.pressed & SCE_CTRL_RIGHT) ? 1 : (in.pressed & SCE_CTRL_LEFT) ? -1 : 0;
  if (d) {
    sfx(SFX_TICK);
    if (lsheet_sel == B_STARS) stars_v = (stars_v - 1 + d + 3) % 3 + 1;
    if (lsheet_sel == B_LEVEL) level_v = (level_v - 1 + d + 10) % 10 + 1;
    if (lsheet_sel == B_CAT && vault.ncats) cat_v = (cat_v + d + vault.ncats) % vault.ncats;
  }
  if (in.pressed & SCE_CTRL_CROSS) {
    if (lsheet_sel == B_TAG) { if (!ime_open) ime_start(6, "A tag for all of them", "", 0); }
    else if (lsheet_sel == B_COLL) { if (!ime_open) ime_start(18, "A collection for all of them", "", 0); }
    else if (lsheet_sel == B_HEART) {
      char now[40];
      now_iso(now, sizeof now);
      int n = 0;
      for (int i = 0; i < vault.n; i++) if (picked && picked[i]) { lv_liked(&vault, &vault.items[i], now); n++; }
      views_save_async();
      sfx_milk();
      char m[48]; snprintf(m, sizeof m, "%d milked", n); say(m);
    }
    else if (lsheet_sel == B_SEND) { if (npicked) { lsheet = LS_NONE; nr_open(0); in.pressed = 0; return; } else sfx_nope(); }
    else if (lsheet_sel == B_ALL) {
      int all = npicked < nshown;
      picks_clear();
      if (all && picked) for (int k = 0; k < nshown; k++) { picked[shown[k]] = 1; npicked++; }
      sfx_toggle(all);
    }
    else if (lsheet_sel == B_SHOW) {
      // (the chosen ones, as the list, for the slideshow: the Library's own back when it ends)
      int n = 0;
      for (int k = 0; k < nshown; k++) if (picked && picked[shown[k]]) shown[n++] = shown[k];
      if (n) {
        nshown = n; shown_custom = 1;
        lgrid_build();
        selecting = 0; picks_clear();
        lsheet = LS_NONE;
        sfx(SFX_SLIDESHOW);
        open_viewer(0, 1);
        in.pressed = 0;
        return;
      }
    }
    else if (lsheet_sel == B_DELETE) {
      delete_picked();
    } else {
      char to[16];
      snprintf(to, sizeof to, "%d", lsheet_sel == B_STARS ? stars_v : level_v);
      if (lsheet_sel != B_CAT) batch_put(lsheet_sel == B_STARS ? "quality" : "nsfw", to, "Done");
      else if (vault.ncats) batch_put("category", vault.cats[cat_v % vault.ncats], "Done");
    }
  }
  if (in.pressed & SCE_CTRL_CIRCLE) sheet_close();
  in.pressed = 0; in.tap = 0;
}
// the collection typed for all the chosen ones (an album: Library > the album filter)
static void batch_collection(const char *name) {
  if (!name || !name[0]) return;
  char m[500]; snprintf(m, sizeof m, "%d put in \u201c%s\u201d", npicked, name);
  batch_put("collection", name, m);
}
// the tag typed for all the chosen ones
static void batch_add_tag(const char *tag) {
  char clean[400];
  snprintf(clean, sizeof clean, "%s", tag);
  lv_utf8_whole(clean);
  for (char *p = clean; *p; p++) if (*p == ' ') *p = '_';
  const size_t n = strlen(clean);
  int short_of = 0;
  if (!n) return;
  LvSearch one;
  lv_search_compile(clean, &one); // (once, not once an item: a thousand chosen were a thousand compiles)
  pthread_mutex_lock(&vmx);
  for (int i = 0; i < vault.n; i++) {
    if (!picked || !picked[i]) continue;
    const char *t = vault.items[i].tags;
    if (lv_search_match(&one, &vault.items[i]) && strstr(t, clean)) continue; // (has it)
    char *nt = malloc(strlen(t) + n + 2);
    if (nt) sprintf(nt, "%s%s%s", t, t[0] ? " " : "", clean);
    if (nt && lv_item_set(&vault, i, "tags", nt) == 0) edited(); else short_of++;
    free(nt);
  }
  pthread_mutex_unlock(&vmx);
  batch_done(short_of, "Tag added");
}

// ---------- in the grid: holding, selecting ----------
static unsigned cross_down_at;
// Returns 1 when ✕ was a short press (open), handling a long hold itself (quick actions).
static int lib_cross(void) {
  if (in.pressed & SCE_CTRL_CROSS) { cross_down_at = frame_no; in.pressed &= ~SCE_CTRL_CROSS; }
  int down = (in.now & SCE_CTRL_CROSS) != 0;
  if (cross_down_at && down && just(cross_down_at, 6) && nshown && !selecting) charge_begin(0);
  if (cross_down_at && down && frame_no - cross_down_at >= 27 && nshown) {
    cross_down_at = 0; charge_end();
    if (!selecting) { sfx(SFX_OPEN); quick_item = shown[sel]; lsheet = LS_QUICK; lsheet_sel = 0; delete_armed = 0; }
    return 0;
  }
  if (cross_down_at && !down) { cross_down_at = 0; charge_end(); return 1; }
  return 0;
}
static int lib_long_press_card(int k) {
  // a finger held still on a card: it's lifted out, with all there is to do to it (held.c)
  if (!selecting) charge_at(k >= 0 && k < nshown);
  if (in.touching && !in.moved && just(in.down_frame, 24) && k >= 0 && k < nshown) {
    charge_end(); touch_used();
    if (selecting) { picked[shown[k]] ^= 1; npicked += picked[shown[k]] ? 1 : -1; sfx_toggle(picked[shown[k]]); return 1; }
    sfx(SFX_OPEN);
    quick_item = shown[k];
    lsheet = LS_QUICK;
    lsheet_sel = 0;
    delete_armed = 0;
    in.moved = 1; // (no tap when it's let go)
    return 1;
  }
  return 0;
}
// (the Library's date labels: which group an item's day falls in, as words: Today, Yesterday, This
//  week, the month, or the month and year)
static void date_group(const char *added, char *out, size_t cap) {
  if (!added) added = "";
  int y = atoi(added), m = strlen(added) >= 7 ? atoi(added + 5) : 0, d = strlen(added) >= 10 ? atoi(added + 8) : 0;
  static struct tm l; static unsigned l_frame = ~0u; // (today: once a frame, not once a card)
  if (l_frame != frame_no) { l_frame = frame_no; lv_local_tm(time(NULL), &l); }
  int ty = l.tm_year + 1900, tm = l.tm_mon + 1, td = l.tm_mday;
  long days_then = y * 372L + m * 31 + d, days_now = ty * 372L + tm * 31 + td; // (near enough for this week)
  if (y < 1900 || m < 1) { snprintf(out, cap, "Earlier"); return; }
  if (days_then == days_now) { snprintf(out, cap, "Today"); return; }
  if (days_now - days_then == 1 || (td == 1 && days_now - days_then <= 3 && m != tm)) { snprintf(out, cap, "Yesterday"); return; }
  if (days_now - days_then < 7 && days_now - days_then > 0) { snprintf(out, cap, "This week"); return; }
  static const char *M[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
  if (y == ty) snprintf(out, cap, "%s", M[m - 1]); else snprintf(out, cap, "%s %d", M[m - 1], y);
}
