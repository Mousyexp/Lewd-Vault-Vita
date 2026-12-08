// The thumbnail cache, kept in bounds.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- the thumbnail cache kept in bounds ----------
// (DATA/cache: every vault's thumbnails and the Browser's previews. A while after a vault
//  opens, a thread of its own, at a low priority, adds up what's there; past 384 MB the oldest files go,
//  oldest first, until it's under 300 MB. Each vault's tints.txt stays. Nothing waits for it: a thumbnail
//  it took is made again the next time it's wanted)
#define CACHE_CAP (384ll << 20)
#define CACHE_KEEP (300ll << 20)
typedef struct { unsigned long long when; unsigned size; short dir; char name[58]; } CacheEnt;
static int cache_ent_cmp(const void *a, const void *b) {
  unsigned long long x = ((const CacheEnt *)a)->when, y = ((const CacheEnt *)b)->when;
  return x < y ? -1 : x > y;
}
static void *cache_trim_main(void *arg) {
  (void)arg;
  sceKernelDelayThread(25 * 1000000); // (after the opening's own work)
  char dirs[48][80]; int nd = 0;
  { // (the folders: cache/<each vault>, cache/web)
    SceUID d = sceIoDopen(DATA "/cache");
    SceIoDirent e;
    while (d >= 0 && nd < 48 && sceIoDread(d, &e) > 0) {
      if (e.d_name[0] == '.' || !SCE_S_ISDIR(e.d_stat.st_mode) || strlen(e.d_name) > 40) continue;
      snprintf(dirs[nd++], 80, DATA "/cache/%s", e.d_name);
    }
    if (d >= 0) sceIoDclose(d);
  }
  CacheEnt *ent = NULL; int n = 0, cap = 0; long long total = 0;
  for (int k = 0; k < nd; k++) {
    SceUID d = sceIoDopen(dirs[k]);
    SceIoDirent e;
    while (d >= 0 && sceIoDread(d, &e) > 0) {
      if (e.d_name[0] == '.' || SCE_S_ISDIR(e.d_stat.st_mode)) continue;
      total += e.d_stat.st_size;
      if (!strcmp(e.d_name, "tints.txt") || strlen(e.d_name) >= sizeof ent->name) continue;
      if (n == cap) { int nc = cap ? cap * 2 : 1024; CacheEnt *ne = realloc(ent, nc * sizeof *ne); if (!ne) break; ent = ne; cap = nc; }
      const SceDateTime *t = &e.d_stat.st_mtime;
      ent[n].when = ((((((unsigned long long)t->year * 13 + t->month) * 32 + t->day) * 24 + t->hour) * 60 + t->minute) * 60 + t->second) * 1000000ull + t->microsecond;
      ent[n].size = (unsigned)e.d_stat.st_size; ent[n].dir = (short)k;
      snprintf(ent[n].name, sizeof ent[n].name, "%s", e.d_name);
      n++;
    }
    if (d >= 0) sceIoDclose(d);
  }
  if (total > CACHE_CAP && n) {
    qsort(ent, n, sizeof *ent, cache_ent_cmp);
    char p[160]; int gone = 0;
    for (int k = 0; k < n && total > CACHE_KEEP; k++) {
      snprintf(p, sizeof p, "%s/%s", dirs[ent[k].dir], ent[k].name);
      if (sceIoRemove(p) >= 0) { total -= ent[k].size; gone++; }
      if (gone % 64 == 0) sceKernelDelayThread(2000); // (a breath now and then: the card is shared)
    }
    LOG("cache trimmed: %d files, %lld MB left\n", gone, total >> 20);
  }
  free(ent);
  return NULL;
}
static void cache_trim_start(void) {
  static int started; // (once a run: the cache only grows by what this run makes)
  if (started) return;
  started = 1;
  pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 48 * 1024);
  if (pthread_create(&t, &at, cache_trim_main, NULL) == 0) pthread_detach(t);
  pthread_attr_destroy(&at);
}
static void finish_open(void) {
  const char *why = load_why;
  if (load_state != 2) { say(why ? why : "The vault could not be opened"); screen = S_PICK; load_state = 0; return; }
  load_state = 0;
  pthread_mutex_lock(&mx);
  free(tstate);
  tstate = calloc(vault.n + 1, 1);
  free(slot_of);
  slot_of = malloc((vault.n + 1) * sizeof *slot_of);
  free(tsize_w); free(tsize_h);
  tsize_w = calloc(vault.n + 1, sizeof *tsize_w);
  tsize_h = calloc(vault.n + 1, sizeof *tsize_h);
  if (!tstate || !slot_of || !tsize_w || !tsize_h) {
    pthread_mutex_unlock(&mx);
    say("Not enough memory for this vault");
    pthread_mutex_lock(&vmx);
    lv_vault_free(&vault);
    pthread_mutex_unlock(&vmx);
    screen = S_PICK;
    return;
  }
  for (int i = 0; i <= vault.n; i++) slot_of[i] = -1;
  loaded_vault = 1;
  pthread_mutex_unlock(&mx);
  for (int k = 0; k < SLOTS; k++) slots[k].item = -1;
  snprintf(cache_dir, sizeof cache_dir, DATA "/cache/%08lx", fnv(vault.root));
  sceIoMkdir(DATA "/cache", 0777);
  sceIoMkdir(cache_dir, 0777);
  tint_load(cache_dir);
  cache_trim_start(); // (too big: its oldest files go, on a thread of its own, a while from now)
  apply_theme();
  cat = -1;
  query[0] = 0;
  refilter();
  show_opened();
  // (the Browser's threads start when it's first opened, not with the vault)
  scroll = scroll_v = 0;
  sel = 0;
  la_update_stats();
  screen = S_LIBRARY;
}
