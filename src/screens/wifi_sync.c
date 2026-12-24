// Syncing with the desktop app over Wi-Fi (Settings → Wi-Fi transfer open, paired with the code): the
// requests wifi.c hands over (wf_sync_call), each on its connection's own thread.
//   GET  /sync/state   this vault's logs, counts, places in videos and favourites, for the PC to compare
//   POST /sync/apply   what the PC worked out for here: details changed, items deleted, counts, places,
//                      and its favourites (made one with ours, the list both last agreed on known)
//   GET  /sync/health  what's wrong in this vault: files missing, thumbnails missing, the same item twice
// The vault and the favourites are the drawing thread's to change: what's to be done to them is made ready here
// and done there in small steps (wf_there, wf_sync_tick), the card read and written here or by the writer. It all
// used to be done there: a sync of a few thousand changes held the screen for seconds.
// Items are the same on both sides when added at the same time under the same name (the PC matches them;
// ids here are this vault's). Compiled inside main.c, after favs.c.

#define FAV_PC_BASE DATA "/fav_pc_base.tsv"

static int wf_file_put(const char *path, const char *s) {
  char tmp[300];
  snprintf(tmp, sizeof tmp, "%s.part", path);
  FILE *f = fopen(tmp, "wb");
  if (!f) return -1;
  size_t n = strlen(s);
  int ok = fwrite(s, 1, n, f) == n;
  if (fclose(f) != 0) ok = 0;
  if (!ok) { sceIoRemove(tmp); return -1; }
  sceIoRemove(path);
  return sceIoRename(tmp, path) < 0 ? -1 : 0;
}

// ---------- /sync/state ----------
typedef struct {
  int ok, untraceable, items, has_key, nviews, nplaces;
  char root[512];
  uint8_t key[32];
  char *rows[2]; // (the logs' rows not on the card yet: deletions, details)
  LvView *views; Resume *places; // (copies)
} SyncOut;
static int sync_out_step(void *u) { // (on the drawing thread: what's only in memory)
  SyncOut *o = u;
  if (!loaded_vault) return 1;
  snprintf(o->root, sizeof o->root, "%s", vault.root);
  if ((o->has_key = vault.has_key)) memcpy(o->key, vault.key, sizeof o->key);
  o->untraceable = vault.untraceable;
  o->items = vault.n;
  o->rows[0] = lv_log_rows(1); o->rows[1] = lv_log_rows(0);
  o->views = malloc((vault.nviews + 1) * sizeof *o->views);
  o->places = malloc((nresume + 1) * sizeof *o->places);
  if (!o->views || !o->places) return 1;
  if ((o->nviews = vault.nviews)) memcpy(o->views, vault.views, vault.nviews * sizeof *o->views);
  if ((o->nplaces = nresume)) memcpy(o->places, resumes, nresume * sizeof *o->places);
  o->ok = 1;
  return 1;
}
static void sync_state(WfBuf *b) {
  SyncOut o = {0};
  if (wf_there(sync_out_step, &o) && o.ok) {
    saver_flush(); // (then what was on its way to the card is there: a log's rows are in these or in its file)
    const uint8_t *key = o.has_key ? o.key : NULL;
    char *t = lv_log_text(o.root, key, 0, o.rows[1]);
    wf_bstr(b, "{\"edits\":"); wf_json(b, t); free(t);
    t = lv_log_text(o.root, key, 1, o.rows[0]);
    wf_bstr(b, ",\"deleted\":"); wf_json(b, t); free(t);
    t = lv_views_text(o.views, o.nviews); // (their strings are the vault's: it isn't closed before this thread's through, wf_stop)
    if (!t) b->bad = 1;
    wf_bstr(b, ",\"views\":"); wf_json(b, t); free(t);
    t = file_text(DATA "/favorites.tsv");
    wf_bstr(b, ",\"favs\":"); wf_json(b, t); free(t);
    char num[160];
    wf_bstr(b, ",\"resume\":[");
    for (int k = 0; k < o.nplaces; k++) {
      wf_bstr(b, k ? ",[" : "["); wf_json(b, o.places[k].id);
      snprintf(num, sizeof num, ",%d,%.0f]", o.places[k].t, o.places[k].at);
      wf_bstr(b, num);
    }
    snprintf(num, sizeof num, "],\"untraceable\":%d,\"items\":%d}", o.untraceable ? 1 : 0, o.items);
    wf_bstr(b, num);
  }
  free(o.rows[0]); free(o.rows[1]); free(o.views); free(o.places);
  memset(o.key, 0, sizeof o.key);
}

// ---------- /sync/apply ----------
typedef struct { LvPcSent s; unsigned which; int began, ok, at, places, gone, dropped, favs; } SyncIn;
static int sync_in_step(void *u) { // (on the drawing thread: a few of the changes at a time)
  SyncIn *a = u;
  if (!a->began) { a->began = 1; a->which = vault_no; undo_commit(); }
  if (!loaded_vault || vault_no != a->which) return 1;
  if (lv_pc_apply(&a->s, &vault, 16)) return 0; // (details, each noted in edits.csv here too, and counts: each the larger)
  for (int n = 0; n < 8 && a->at < a->s.nplaces; n++, a->at++) { // (where videos were left: the later wins)
    const LvPcPlace *p = &a->s.place[a->at];
    if (lv_ids_find(&a->s.ids, &vault, p->id) < 0) continue;
    const int k = resume_find(p->id);
    if (k < 0 || resumes[k].at < p->at) a->places += resume_put(p->id, p->t, p->at);
  }
  if (a->at < a->s.nplaces) return 0;
  if (!a->dropped) { // (deleted on the PC: out here too, all at once, noted in deleted.csv)
    a->dropped = 1;
    unsigned char *d = lv_pc_drop(&a->s, &vault);
    if (d) {
      a->gone = vault_drop(d, NULL);
      free(d);
      library_shrank();
      return 0;
    }
  }
  if (a->s.edits) { edited(); refilter_wanted = 1; }
  if (a->s.edits || a->s.counts) save_edits_now();
  if (a->s.counts) views_save_async();
  if (a->places) resume_save();
  a->ok = 1;
  return 1;
}
typedef struct { unsigned ver; char *text; int took; } SyncFavs;
static int sync_favs_step(void *u) { // (which list it is; then, made one with the PC's and still the same here: that instead)
  SyncFavs *f = u;
  if (!f->text) { f->ver = favs_ver; return 1; }
  if (f->ver != favs_ver) return 1;
  MemF m = {.s = strdup(f->text)};
  if (!m.s) return 1;
  favs_read(f->text);
  fav_drop_textures();
  file_save(DATA "/favorites.tsv", &m);
  f->took = 1;
  return 1;
}
// (their favourites and ours made one, knowing the list we last agreed on: that, malloc'd, or NULL)
static char *sync_favs(const char *theirs, int *add, int *rm) {
  char *r = NULL;
  for (int go = 0; go < 4 && !r; go++) { // (one taken in or out here meanwhile: again, with that)
    SyncFavs f = {0};
    if (!wf_there(sync_favs_step, &f)) break;
    saver_flush();
    if (wf_file_put(DATA "/fav_pc_theirs.tsv", theirs) != 0 ||
        lv_favs_merge(DATA "/favorites.tsv", DATA "/fav_pc_theirs.tsv", FAV_PC_BASE, DATA "/fav_pc_merged.tsv", add, rm) != 0) break;
    char *merged = file_text(DATA "/fav_pc_merged.tsv");
    if (!merged || !(f.text = strdup(merged))) { free(merged); break; }
    if (wf_there(sync_favs_step, &f) && f.took) r = merged; else free(merged);
    free(f.text);
  }
  sceIoRemove(DATA "/fav_pc_theirs.tsv");
  sceIoRemove(DATA "/fav_pc_merged.tsv");
  if (r) wf_file_put(FAV_PC_BASE, r);
  return r;
}
static int sync_said_step(void *u) { (void)u; say("Synced with the desktop app"); return 1; }
static void sync_apply(char *in, size_t n, WfBuf *b) {
  SyncIn a = {0};
  int add = 0, rm = 0;
  if (lv_pc_read(&a.s, in, n) == 0 && wf_there(sync_in_step, &a) && a.ok) {
    char *merged = a.s.favs ? sync_favs(a.s.favs, &add, &rm) : NULL;
    saver_flush(); // (told it's done once it's on the card)
    if (a.s.edits || a.gone || a.s.counts || a.places || add || rm) wf_there(sync_said_step, NULL);
    char num[200];
    snprintf(num, sizeof num, "{\"edits\":%d,\"deleted\":%d,\"counts\":%d,\"places\":%d,\"favsAdded\":%d,\"favsRemoved\":%d,\"favs\":", a.s.edits, a.gone, a.s.counts, a.places, add, rm);
    wf_bstr(b, num);
    wf_json(b, merged ? merged : "");
    wf_bstr(b, "}");
    free(merged);
  }
  lv_pc_free(&a.s);
}

// ---------- /sync/health ----------
// What's wrong: files the index lists but the card hasn't, items without a thumbnail, the same
// item twice (same name, same size on the card)
typedef struct { const char *name, *path; int i; } SyncItem;
static int cmp_dupe(const void *x, const void *y) {
  const SyncItem *a = x, *b = y;
  int c = strcmp(a->name, b->name);
  return c ? c : a->i - b->i;
}
static void sync_health(WfBuf *b) {
  int missing = 0, nothumb = 0, dups = 0, m = 0, items;
  WfBuf names = {0};
  // (names and paths copied, holding the vault: sorted and looked for on the card without it)
  pthread_mutex_lock(&vmx);
  if (!loaded_vault) { pthread_mutex_unlock(&vmx); return; }
  items = vault.n;
  size_t len = 0, o = 0;
  for (int i = 0; i < items; i++) { const LvItem *it = &vault.items[i]; if (it->path && it->name[0]) len += strlen(it->name) + strlen(it->path) + 2; }
  SyncItem *l = malloc((items + 1) * sizeof *l);
  char *s = malloc(len + 1);
  for (int i = 0; i < items; i++) {
    const LvItem *it = &vault.items[i];
    if (!it->path) missing++;
    if (!it->thumb[0]) nothumb++;
    if (!l || !s || !it->path || !it->name[0]) continue;
    const size_t nn = strlen(it->name) + 1, np = strlen(it->path) + 1;
    l[m++] = (SyncItem){memcpy(s + o, it->name, nn), memcpy(s + o + nn, it->path, np), i};
    o += nn + np;
  }
  pthread_mutex_unlock(&vmx);
  if (!l || !s) { free(l); free(s); b->bad = 1; return; }
  qsort(l, m, sizeof *l, cmp_dupe);
  for (int k = 1, listed = 0; k < m; k++) {
    SceIoStat sa, sb;
    if (strcmp(l[k - 1].name, l[k].name) || sceIoGetstat(l[k - 1].path, &sa) < 0 || sceIoGetstat(l[k].path, &sb) < 0 || sa.st_size != sb.st_size) continue;
    dups++;
    if (listed++ < 10) { if (names.n) wf_bstr(&names, ","); wf_json(&names, l[k].name); }
  }
  free(l); free(s);
  char num[200];
  snprintf(num, sizeof num, "{\"items\":%d,\"missing\":%d,\"noThumb\":%d,\"twice\":%d,\"twiceNames\":[", items, missing, nothumb, dups);
  wf_bstr(b, num);
  if (names.s) wf_bstr(b, names.s);
  wf_bstr(b, "]}");
  free(names.s);
}

// (each frame, on the drawing thread: the steps a sync's waiting for, three milliseconds of them at most)
static void wf_sync_tick(void) {
  if (!wf_step) return;
  pthread_mutex_lock(&wf_jmx);
  const uint64_t t0 = sceKernelGetProcessTimeWide();
  while (wf_step && sceKernelGetProcessTimeWide() - t0 < 3000)
    if (wf_step(wf_step_u)) { wf_step = NULL; pthread_cond_signal(&wf_jcv); }
  if (wf_step) live(); // (more of them: the next frame soon)
  pthread_mutex_unlock(&wf_jmx);
}
