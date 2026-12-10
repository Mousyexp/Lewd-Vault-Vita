// The vault open, what the Library shows, and the storage it takes.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- the vault, and what the library shows ----------
static LvVault vault;
static int loaded_vault;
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
static int64_t *item_bytes; static int item_bytes_n;
static volatile int store_state; // 0 not measured, 1 measuring, 2 done
static volatile int64_t store_vault, store_data;
static volatile int64_t store_kind[3]; // (pictures and GIFs, videos, comic pages: their bytes)
static unsigned char *store_kinds; static int store_kinds_n; // (each item's kind, taken on the drawing thread for the measurer)
static int is_comic(int i);
static int64_t dir_bytes(const char *dir, int depth) {
  DIR *d = opendir(dir);
  if (!d) return 0;
  int64_t t = 0;
  struct dirent *e;
  char p[600];
  while ((e = readdir(d))) {
    if (e->d_name[0] == '.') continue;
    snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    struct stat st;
    if (stat(p, &st) != 0) continue;
    if (S_ISDIR(st.st_mode)) { if (depth < 6) t += dir_bytes(p, depth + 1); }
    else t += st.st_size;
  }
  closedir(d);
  return t;
}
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
static pthread_mutex_t vmx; // (defined below: the vault's lock)
static void *store_main(void *arg) {
  (void)arg;
  // (the files' paths copied first, holding the vault: a save on another thread can move its list
  //  of items in memory meanwhile; read from here it was a crash)
  pthread_mutex_lock(&vmx);
  int n = vault.n;
  char **paths = calloc(n + 1, sizeof *paths);
  for (int i = 0; paths && i < n; i++) paths[i] = vault.items[i].path ? strdup(vault.items[i].path) : NULL;
  pthread_mutex_unlock(&vmx);
  int64_t *b = calloc(n + 1, sizeof *b);
  int64_t sum = 0;
  int64_t kb[3] = {0, 0, 0};
  for (int i = 0; b && paths && i < n; i++) {
    struct stat st;
    if (paths[i] && stat(paths[i], &st) == 0) { b[i] = st.st_size; sum += st.st_size; if (store_kinds && i < store_kinds_n) kb[store_kinds[i] < 3 ? store_kinds[i] : 0] += st.st_size; }
  }
  for (int k = 0; k < 3; k++) store_kind[k] = kb[k];
  for (int i = 0; paths && i < n; i++) free(paths[i]);
  free(paths);
  store_data = dir_bytes(DATA, 0);
  store_vault = sum + (vault.root[0] ? 0 : 0);
  static pthread_mutex_t sm = PTHREAD_MUTEX_INITIALIZER;
  pthread_mutex_lock(&sm);
  int64_t *old = item_bytes; item_bytes = b; item_bytes_n = b ? n : 0;
  pthread_mutex_unlock(&sm);
  (void)old; // (the old table left: a sort may be reading it this moment; small, measured rarely)
  store_state = 2;
  return NULL;
}
static void store_measure(void) {
  if (store_state == 1) return;
  store_state = 1;
  // (each item's kind, for the storage ring: taken here, where the lists are safe to read)
  free(store_kinds); store_kinds = malloc(vault.n + 1); store_kinds_n = store_kinds ? vault.n : 0;
  for (int i = 0; store_kinds && i < vault.n; i++) store_kinds[i] = vault.hot[i].kind == LV_VIDEO ? 1 : is_comic(i) ? 2 : 0;
  pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 256 * 1024);
  if (pthread_create(&t, &at, store_main, NULL) == 0) pthread_detach(t); else store_state = 0;
}
static int64_t bytes_of(int i) { return item_bytes && i >= 0 && i < item_bytes_n ? item_bytes[i] : 0; }
static int lib_pass(int i);
static void lib_prepare(void);
static int mode_pass(int i);
static int lib_books(void);
static int book_shelf, book_inside; // (library_tools.c: the Comics mode's shelf of books, or one book's pages)
static void sort_foryou(void);

static int is_video(const LvItem *it) { return !strcmp(it->kind, "video"); }
static int is_gif(const LvItem *it) { return !strcmp(it->kind, "gif"); }
static int ext_is(const char *path, const char *e1, const char *e2, const char *e3) {
  const char *d = path ? strrchr(path, '.') : NULL;
  if (!d) return 0;
  return !strcasecmp(d + 1, e1) || (e2 && !strcasecmp(d + 1, e2)) || (e3 && !strcasecmp(d + 1, e3));
}
static unsigned rnd_state = 12345;
static unsigned rnd(void) { rnd_state ^= rnd_state << 13; rnd_state ^= rnd_state >> 17; rnd_state ^= rnd_state << 5; return rnd_state; }

// Sorting reads only the compact hot records (vault.h), never the items' strings.
static int sort_mode;
static long long views_at(int32_t view) { return view >= 0 ? vault.views[view].views : 0; }
static long long likes_at(int32_t view) { return view >= 0 ? vault.views[view].likes : 0; }
static int cmp_items(const void *a, const void *b) {
  const LvHot *x = &vault.hot[*(const int *)a], *y = &vault.hot[*(const int *)b];
  long long d = 0;
  switch (sort_mode) {
    case 1: d = y->added - x->added; return d < 0 ? 1 : d > 0 ? -1 : 0;
    case 2: d = views_at(y->view) - views_at(x->view); break;
    case 3: d = (int)y->quality - (int)x->quality; break;
    case 4: d = likes_at(y->view) - likes_at(x->view); break;
    case 7: d = views_at(x->view) - views_at(y->view); break; // (least viewed first)
    case 8: { // (the one looked at last first; never looked at: last)
      const char *lx = x->view >= 0 && vault.views[x->view].last ? vault.views[x->view].last : "";
      const char *ly = y->view >= 0 && vault.views[y->view].last ? vault.views[y->view].last : "";
      int c = strcmp(ly, lx);
      if (c) return c;
      break;
    }
    case 10: { int64_t bx = bytes_of(*(const int *)a), by = bytes_of(*(const int *)b); d = by > bx ? 1 : by < bx ? -1 : 0; break; } // (largest first)
    case 9: { double sx = x->view >= 0 ? vault.views[x->view].seconds : 0, sy = y->view >= 0 ? vault.views[y->view].seconds : 0; d = sy > sx ? 1 : sy < sx ? -1 : 0; break; }
  }
  if (d) return d > 0 ? 1 : -1;
  d = y->added - x->added;
  return d > 0 ? 1 : d < 0 ? -1 : 0;
}
static Grid lgrid;
static int is_cover_in_all(int i); // (library_tools.c)
static float lib_aspect(int k) {
  if (book_shelf || is_cover_in_all(shown[k])) return 0.7f; // (a book: a cover's shape)
  const LvItem *it = &vault.items[shown[k]];
  float a = it->width > 0 && it->height > 0 ? (float)it->width / it->height : 0.75f;
  return a < 0.5f ? 0.5f : a; // (a webtoon's strip: a card, not a sliver; the card shows its top)
}

static int cap_shown;
static void lhero_build(void); // (the hero row over All: after the grid is made, it goes below it)
static void lhero_offset(void);
static int refilter_wanted; // (items came in: the Library filtered again at the next frame)
static int smart; // (a smart collection chosen: library_tools.c)
static int smart_pass(int i);
static int cmp_views_desc(const void *a, const void *b);
#define LIB_SB 0 // (the Library has no scroll bar: no room kept for one at the left)
#define LIB_LX (JMARGIN + LIB_SB)          // (where the Library's page starts across)
#define LIB_AW (W - 2 * JMARGIN - LIB_SB)  // (and how wide it is)
static void lgrid_build(int n, float (*aspect)(int k)) { grid_lpad = LIB_SB; grid_build(&lgrid, n, aspect); grid_lpad = 0; }
static void refilter(void) {
  // (the list's room kept from one filter to the next: grown only when the vault has grown)
  if (!shown || cap_shown < vault.n + 1) {
    int *ns = realloc(shown, (vault.n + 1) * sizeof *shown);
    if (ns) { shown = ns; cap_shown = vault.n + 1; } else { free(shown); shown = NULL; cap_shown = 0; }
  }
  nshown = 0;
  if (!shown) { lgrid_build(0, NULL); return; }
  lib_prepare();
  if (lib_books()) { lgrid_build(nshown, lib_aspect); return; } // (the Comics mode: books, or a book's pages in order)
  for (int i = 0; i < vault.n; i++) {
    if (cat >= 0 && vault.hot[i].cat != cat) continue;
    if (!mode_pass(i) || !lib_pass(i)) continue;
    if (smart && !smart_pass(i)) continue;
    shown[nshown++] = i;
  }
  sort_mode = cfg.sort;
  if (smart == 3) qsort(shown, nshown, sizeof *shown, cmp_views_desc); // (Most viewed: by its views)
  else if (cfg.sort == 6) sort_foryou();
  else if (cfg.sort == 5) {
    for (int k = nshown - 1; k > 0; k--) { int j = rnd() % (k + 1), t = shown[k]; shown[k] = shown[j]; shown[j] = t; }
  } else {
    qsort(shown, nshown, sizeof *shown, cmp_items);
  }
  lgrid_build(nshown, lib_aspect);
  lhero_build();
}

static void now_iso(char *out, size_t cap) {
  time_t t = time(NULL);
  struct tm g;
  gmtime_r(&t, &g);
  strftime(out, cap, "%Y-%m-%dT%H:%M:%S.000Z", &g);
}
