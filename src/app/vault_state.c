// The vault open, what the Library shows, and the storage it takes.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- the vault, and what the library shows ----------
static LvVault vault;
static int loaded_vault;
static volatile int no_traces; // (that vault, or the last one that was open, is Untraceable: nothing browsed is left on the card, nor what's still on its way as it's locked)
static int *shown, nshown;     // indices into vault.items
static float scroll, scroll_v; // (the Library's)
static int locate_item = -1; static unsigned locate_at; // (a saved item asked for from the Browser; when it was found)
static void lib_locate(const char *page);
static int cat = -1;           // -1: every category
static char query[128];
// (their numbers are kept in config.txt: new ones only ever go on the end)
static const char *SORTS[] = {"Newest", "Oldest", "Most viewed", "Top rated", "Most appreciated", "Shuffle", "For you",
                              "Least viewed", "Recently viewed", "Most time spent", "Largest files"};
#define NSORTS 11
// ----- storage: what the app takes on the card (the vault's files, and its own data: caches, offline
// comics, the video being played), measured on a thread; each item's size kept for "Largest files" -----
static volatile int store_state; // 0 not measured, 1 measuring, 3 measured (store_take), 2 done
static volatile int64_t store_vault, store_data;
static volatile int64_t store_kind[3]; // (pictures and GIFs, videos, comic pages: their bytes)
static int is_comic(int i);
// (a folder's files and folders under it gone; the folder itself kept when keep_top)
static void rm_tree(const char *dir, int depth) {
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *e;
  char p[600];
  while ((e = readdir(d))) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    struct stat st;
    if (stat(p, &st) != 0) continue;
    if (S_ISDIR(st.st_mode)) { if (depth < 8) { rm_tree(p, depth + 1); sceIoRmdir(p); } }
    else remove(p);
  }
  closedir(d);
}
static pthread_mutex_t vmx; static volatile int vgen, vault_reads; // (pictures.c: the vault's lock, and which list of items it is)
static void refilter(void);
// The vault's items gone through on another thread, some at a time, so that the drawing thread never waits long for the
// vault: for (Walk w = {.by = 256}; walk(&w);) with items w.from to w.to - 1 the loop's (vmx held). w.anew: from the
// first one, as it begins or because the list has changed: what the loop has put together so far is for nothing.
// (No way out of the loop but its end.)
typedef struct { int by, from, to, anew, on, vg, reads; } Walk;
static int walk(Walk *w) {
  if (w->on) { pthread_mutex_unlock(&vmx); sceKernelDelayThread(100); } // (whoever waits for it gets it now)
  pthread_mutex_lock(&vmx);
  const int n = loaded_vault ? vault.n : 0;
  w->anew = !w->on || w->vg != vgen || w->reads != vault_reads;
  w->from = w->anew ? 0 : w->to;
  w->to = w->from + w->by < n ? w->from + w->by : n;
  w->on = 1; w->vg = vgen; w->reads = vault_reads;
  if (w->anew || w->from < n) return 1;
  pthread_mutex_unlock(&vmx);
  w->on = 0;
  return 0;
}
typedef struct { uint64_t id; long long b; } SizeOf;
static struct { SizeOf *of; int n, vg, reads; } store_new; // (store_main's; the drawing thread's once store_state is 3)
static void *store_main(void *arg) {
  (void)arg;
  int n = 0, cap = 0;
  char **paths = NULL;
  SizeOf *of = NULL;
  unsigned char *kind = NULL; // (0 pictures and GIFs, 1 videos, 2 comic pages)
  int64_t *b = NULL, kb[3] = {0, 0, 0}, sum = 0;
  for (Walk w = {.by = 128}; walk(&w);) {
    if (w.anew) { while (n > 0) free(paths[--n]); }
    if (w.to > cap) {
      const int c = vault.n + 64;
      char **p = realloc(paths, c * sizeof *p); if (p) paths = p;
      SizeOf *o = realloc(of, c * sizeof *o); if (o) of = o;
      unsigned char *k = realloc(kind, c); if (k) kind = k;
      if (p && o && k) cap = c;
    }
    for (int i = w.from; i < w.to && n < cap; i++, n++) {
      paths[n] = vault.items[i].path ? strdup(vault.items[i].path) : NULL;
      of[n] = (SizeOf){lv_hash64(vault.items[i].id), 0};
      kind[n] = vault.hot[i].kind == LV_VIDEO ? 1 : vault.hot[i].page ? 2 : 0;
    }
    store_new.vg = w.vg; store_new.reads = w.reads;
  }
  if (n && (b = calloc(n, sizeof *b))) lv_card_sizes(paths, n, b, card_rest);
  for (int i = 0; b && i < n; i++) { sum += b[i]; kb[kind[i]] += b[i]; of[i].b = b[i]; }
  for (int k = 0; k < 3; k++) store_kind[k] = kb[k];
  while (n > 0 && !b) free(paths[--n]);
  for (int i = 0; i < n; i++) free(paths[i]);
  free(paths); free(kind); free(b);
  store_data = lv_card_bytes(DATA, card_rest);
  store_vault = sum;
  store_new.of = of; store_new.n = n;
  flag_set(store_state, 3);
  return NULL;
}
static void store_measure(void) {
  if (store_state == 1 || store_state == 3) return;
  store_state = 1;
  if (!aside(store_main, NULL, 256)) store_state = 0;
}
// (each frame: each item's size into its record; both lists are in the vault's order, one gone or come since passed over)
static void store_take(void) {
  if (store_state != 3 || flag_get(store_state) != 3) return;
  const int same = loaded_vault && store_new.vg == vgen && store_new.reads == vault_reads; // (nothing gone since: item for item)
  for (int i = 0; same && i < vault.n && i < store_new.n; i++) vault.items[i].bytes = store_new.of[i].b;
  for (int i = 0, k = 0; !same && loaded_vault && i < vault.n && k < store_new.n; i++) {
    const uint64_t id = lv_hash64(vault.items[i].id);
    int q = k;
    while (q < store_new.n && store_new.of[q].id != id) q++;
    if (q < store_new.n) { vault.items[i].bytes = store_new.of[q].b; k = q + 1; }
  }
  free(store_new.of);
  store_new.of = NULL;
  store_state = 2;
  if (cfg.sort == 10) refilter();
}
static int lib_pass(int i);
static void lib_prepare(void);
static int mode_pass(int i);
static int lib_books(void);
static int book_shelf, book_inside; // (library_tools.c: the Comics mode's shelf of books, or one book's pages)

static int is_video(const LvItem *it) { return !strcmp(it->kind, "video"); }
// (one of these words in a list of tags, whatever they're parted by)
static int tagged(const char *tags, const char *w) {
  const size_t n = strlen(w);
  for (const char *p = tags ? strstr(tags, w) : NULL; p; p = strstr(p + 1, w))
    if ((p == tags || !(isalnum((unsigned char)p[-1]) || strchr("_-(:", p[-1]))) && !(isalnum((unsigned char)p[n]) || (p[n] && strchr("_-):", p[n])))) return 1;
  return 0;
}
static int ends_webp(const char *file) { const size_t n = file ? strlen(file) : 0; return n > 5 && !strcasecmp(file + n - 5, ".webp"); }
// (a WebP that moves is a picture in the vault, as the PC shows it, with the tag that says so: played as a GIF is)
static int is_gif(const LvItem *it) { return !strcmp(it->kind, "gif") || (it->kind[0] == 'i' && ends_webp(it->file) && tagged(it->tags, "animated")); }
static unsigned rnd_state = 12345;
static unsigned rnd(void) { rnd_state ^= rnd_state << 13; rnd_state ^= rnd_state >> 17; rnd_state ^= rnd_state << 5; return rnd_state; }

// ---------- the Library's order ----------
// Each item's place in it is one number, the smallest first; those alike stay as they were. Read from the
// compact hot records (vault.h), never from the items' strings.
typedef struct { int64_t k; int i; } SortKey;
static long long views_at(int32_t view) { return view >= 0 ? vault.views[view].views : 0; }
static long long likes_at(int32_t view) { return view >= 0 ? vault.views[view].likes : 0; }
// (chance: each item's own number, the same until Shuffle or For you is chosen anew. Drawn afresh each time the
//  list was made, a picture deleted or saved used to shuffle all the others)
static unsigned chance_seed;
static unsigned chance_of(int i) {
  uint32_t h = (uint32_t)(uintptr_t)vault.items[i].id * 2654435761u ^ chance_seed;
  h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u;
  return h ^ h >> 16;
}
static int64_t sort_key(int mode, int i) {
  const LvHot *h = &vault.hot[i];
  switch (mode) {
    case 2: return -views_at(h->view);
    case 3: return -(int64_t)h->quality;
    case 4: return -likes_at(h->view);
    case 5: return chance_of(i);
    case 6: { // (For you: what you come back to and like, the stars, a little for what's new, and some chance)
      const float score = likes_at(h->view) * 3.0f + logf(1 + views_at(h->view)) * 2.0f + h->quality * 1.5f + (float)(h->added / 1000000 % 100000) * 0.00002f + (chance_of(i) % 1000) / 250.0f;
      return -(int64_t)(score * 65536);
    }
    case 7: return views_at(h->view); // (least viewed first)
    case 8: return h->view >= 0 ? -lv_time_key(vault.views[h->view].last, 17) : 0; // (the one looked at last first; never looked at: last)
    case 9: return h->view >= 0 ? -(int64_t)(vault.views[h->view].seconds * 1000) : 0;
    case 10: return -vault.items[i].bytes; // (largest first)
  }
  return 0;
}
// a, n of them, in order (b: as much room again; run: n / 16 + 2). Stretches that are in order as they lie are
// taken whole and only merged: a vault's items lie as they came, so by date there's next to nothing to do.
static void keys_sort(SortKey *a, SortKey *b, int *run, int n) {
  int nr = 0;
  for (int at = 0, e; at < n; at = e) {
    e = at + 1;
    if (e < n && a[e].k < a[at].k) {
      while (e < n && a[e].k < a[e - 1].k) e++;
      for (int l = at, r = e - 1; l < r; l++, r--) { const SortKey t = a[l]; a[l] = a[r]; a[r] = t; }
    } else while (e < n && a[e].k >= a[e - 1].k) e++;
    for (const int to = at + 16 < n ? at + 16 : n; e < to; e++) {
      const SortKey x = a[e];
      int j = e;
      for (; j > at && a[j - 1].k > x.k; j--) a[j] = a[j - 1];
      a[j] = x;
    }
    run[nr++] = at;
  }
  run[nr] = n;
  SortKey *from = a, *to = b;
  while (nr > 1) {
    int m = 0;
    for (int r = 0; r < nr; r += 2) {
      int i = run[r], o = i;
      const int ie = run[r + 1], je = r + 1 < nr ? run[r + 2] : ie;
      int j = ie;
      while (i < ie && j < je) to[o++] = from[j].k < from[i].k ? from[j++] : from[i++];
      if (i < ie) memcpy(to + o, from + i, (ie - i) * sizeof *to);
      if (j < je) memcpy(to + o, from + j, (je - j) * sizeof *to);
      run[m++] = run[r];
    }
    run[nr = m] = n;
    SortKey *const t = from; from = to; to = t;
  }
  if (from != a) memcpy(a, from, n * sizeof *a);
}
// What's shown put in the order chosen: by date first (the newest first, or with Oldest the oldest; those of the
// same moment as the vault has them), then by what's asked for
static void sort_shown(int mode) {
  const int n = nshown, old = mode == 1;
  SortKey *a = n > 1 ? malloc(2 * n * sizeof *a + (n / 16 + 2) * sizeof(int)) : NULL;
  if (!a) return;
  SortKey *const b = a + n;
  int *const run = (int *)(b + n);
  for (int k = 0; k < n; k++) { const int i = shown[old ? k : n - 1 - k]; a[k] = (SortKey){old ? vault.hot[i].added : -vault.hot[i].added, i}; }
  keys_sort(a, b, run, n);
  if (!old) for (int l = 0, e; l < n; l = e) {
    for (e = l + 1; e < n && a[e].k == a[l].k; e++) {}
    for (int x = l, y = e - 1; x < y; x++, y--) { const int t = a[x].i; a[x].i = a[y].i; a[y].i = t; }
  }
  if (mode > 1) {
    for (int k = 0; k < n; k++) a[k].k = sort_key(mode, a[k].i);
    keys_sort(a, b, run, n);
  }
  for (int k = 0; k < n; k++) shown[k] = a[k].i;
  free(a);
}
static Grid lgrid;
static int is_cover_in_all(int i); // (library_tools.c)
static float lib_aspect(int k) {
  if (book_shelf || is_cover_in_all(shown[k])) return 0.7f; // (a book: a cover's shape)
  const int a = vault.hot[shown[k]].shape;
  if (!a) return 0.75f;
  // (drawn towards each other: in a row all are as tall, so a wide one had many times a tall one's room. Cut by a
  //  sixth of it at most; a webtoon's strip is a card, not a sliver, and shows its top)
  return fminf(1.6f, fmaxf(0.62f, powf(a / 4096.0f, 0.7f)));
}

static int cap_shown;
static int tcap; // (how many items the lists beside the vault's have room for (item_room, pools.c): never fewer than it has had since it was opened)
static void lhero_build(void); // (what goes in the rows over the grid)
static float lhero_room(void); // (and how much of the page they take)
static int refilter_wanted; // (items came in: the Library filtered again at the next frame)
static int smart; // (a smart collection chosen: library_tools.c)
static int smart_pass(int i);
#define LIB_SB 0 // (the Library has no scroll bar: no room kept for one at the left)
#define LIB_LX (JMARGIN + LIB_SB)          // (where the Library's page starts across)
#define LIB_AW (W - 2 * JMARGIN - LIB_SB)  // (and how wide it is)
static void lgrid_build(void) { grid_lpad = LIB_SB; grid_tpad = lhero_room(); grid_build(&lgrid, nshown, lib_aspect); grid_lpad = grid_tpad = 0; }
static void refilter(void) {
  // (the list's room kept from one filter to the next: grown only when the vault has grown)
  if (!shown || cap_shown < vault.n + 1) {
    const int cap = (tcap > vault.n ? tcap : vault.n) + 1;
    int *ns = realloc(shown, cap * sizeof *shown);
    if (ns) { shown = ns; cap_shown = cap; } else { free(shown); shown = NULL; cap_shown = 0; }
  }
  nshown = 0;
  if (shown) {
    lib_prepare();
    if (!lib_books()) { // (else the Comics mode: books, or a book's pages in order)
      for (int i = 0; i < vault.n; i++) {
        if (cat >= 0 && vault.hot[i].cat != cat) continue;
        if (!mode_pass(i) || !lib_pass(i)) continue;
        if (smart && !smart_pass(i)) continue;
        shown[nshown++] = i;
      }
      sort_shown(smart == 3 ? 2 : cfg.sort); // (Most viewed: by its views)
    }
  }
  lhero_build();
  lgrid_build();
}

static void now_iso(char *out, size_t cap) {
  time_t t = time(NULL);
  struct tm g;
  gmtime_r(&t, &g);
  strftime(out, cap, "%Y-%m-%dT%H:%M:%S.000Z", &g);
}
