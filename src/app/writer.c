// The writer thread: the vault's lists and the app's files saved off the drawing thread.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- the writer: the vault's lists written to the card off the drawing thread ----------
// The drawing thread only makes the text (fast, in memory); this thread makes the day's backup and
// writes it (slow on a memory card, and more so encrypted). The same file asked for twice before it's
// written is written once, the newer text. saver_flush() waits for all of it (a vault closing, a sync
// starting, the vault read again).
// (rows: index.csv's rows as they were when it was asked for, to be made into its text on the writer
//  thread, not the drawing one: their strings are the vault's, which never change or go while it's
//  open, an edit puts a new one in its place; close_vault has every such text made before it goes)
typedef struct { char root[512], name[32]; uint8_t key[32]; int has_key; char *data; size_t n; char ***rows; int *nc, nrows; } SaveJob;
static SaveJob sjobs[8]; // (an empty name: root is an app file's whole path, written as it is)
static int nsjobs;
static volatile int saver_busy, saver_failed;
static pthread_mutex_t smx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t ixmx = PTHREAD_MUTEX_INITIALIZER; // (index.csv on the card: written whole, or a row added)
static pthread_cond_t scv = PTHREAD_COND_INITIALIZER;
static pthread_cond_t scv_done = PTHREAD_COND_INITIALIZER; // (the saver: a job finished, room or all written)
static int saver_started;
static int saver_snap; // (1: the writer is making an index's text from the vault's strings)
static int saver_index; // (1: it's at an index.csv)
static void snap_text(SaveJob *j) {
  if (!j->rows) return;
  j->data = lv_csv_text(j->rows, j->nc, j->nrows);
  j->n = j->data ? strlen(j->data) : 0;
  free(j->rows); free(j->nc);
  j->rows = NULL; j->nc = NULL;
}
static void *saver_main(void *arg) {
  pin_to_core(2); // (off the drawing thread's core)
  (void)arg;
  for (;;) {
    pthread_mutex_lock(&smx);
    while (!nsjobs) pthread_cond_wait(&scv, &smx);
    SaveJob j = sjobs[0];
    memmove(sjobs, sjobs + 1, --nsjobs * sizeof *sjobs);
    saver_busy = 1;
    saver_snap = j.rows != NULL;
    saver_index = !strcmp(j.name, "index.csv");
    pthread_mutex_unlock(&smx);
    if (j.rows) { // (the index's text, made here)
      snap_text(&j);
      pthread_mutex_lock(&smx);
      saver_snap = 0;
      pthread_cond_broadcast(&scv_done);
      pthread_mutex_unlock(&smx);
    }
    char p[600];
    if (!j.data) saver_failed = 1; // (no memory for it: the card's copy as it was)
    else if (j.name[0] == '\x01') lv_trash_lines(j.root, j.data); // (deleted items' files, moved after the index that left them out)
    else {
      if (j.name[0]) { lv_backup_today_root(j.root); snprintf(p, sizeof p, "%s/%s", j.root, j.name); }
      else snprintf(p, sizeof p, "%s", j.root);
      // (index.csv: never at the same moment as a save's row going on its end; counted, so that row,
      //  written over here by this older copy, is noticed and written again)
      int ix = !strcmp(j.name, "index.csv");
      if (ix) pthread_mutex_lock(&ixmx);
      if (lv_write_all(p, j.has_key ? j.key : NULL, j.data, j.n) != 0) saver_failed = 1;
      if (ix) { lv_index_writes++; pthread_mutex_unlock(&ixmx); }
    }
    free(j.data);
    memset(j.key, 0, sizeof j.key);
    pthread_mutex_lock(&smx);
    saver_busy = 0;
    pthread_cond_broadcast(&scv_done); // (whoever waits for room, or for everything to be written)
    pthread_mutex_unlock(&smx);
  }
  return NULL;
}
// data: malloc'd, the writer's from now on
static void saver_start(void) {
  if (saver_started) return;
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 128 * 1024);
  saver_started = pthread_create(&t, &at, saver_main, NULL) == 0;
}
static void vault_job(const char *name, char *data, char ***rows, int *nc, int nrows) {
  if (!data && !rows) return;
  saver_start();
  if (!saver_started) {
    { // (no thread: written here, as before)
      if (rows) { SaveJob sj = {.rows = rows, .nc = nc, .nrows = nrows}; snap_text(&sj); if (!(data = sj.data)) { saver_failed = 1; return; } }
      lv_backup_today_root(vault.root);
      char p[600];
      snprintf(p, sizeof p, "%s/%s", vault.root, name);
      if (lv_write_all(p, lv_key(&vault), data, strlen(data)) != 0) saver_failed = 1;
      free(data);
      return;
    }
  }
  pthread_mutex_lock(&smx);
  int k = 0;
  for (; k < nsjobs; k++) if (!strcmp(sjobs[k].name, name) && !strcmp(sjobs[k].root, vault.root)) { free(sjobs[k].data); free(sjobs[k].rows); free(sjobs[k].nc); break; }
  if (k == nsjobs) {
    if (nsjobs == 8) { while (nsjobs == 8) pthread_cond_wait(&scv_done, &smx); k = nsjobs; } // (waits for room, asleep)
    nsjobs++;
  }
  SaveJob *j = &sjobs[k];
  snprintf(j->root, sizeof j->root, "%s", vault.root);
  snprintf(j->name, sizeof j->name, "%s", name);
  j->has_key = vault.has_key;
  if (vault.has_key) memcpy(j->key, vault.key, 32);
  j->data = data;
  j->n = data ? strlen(data) : 0;
  j->rows = rows; j->nc = nc; j->nrows = nrows;
  pthread_cond_signal(&scv);
  pthread_mutex_unlock(&smx);
}
static void save_async(const char *name, char *data) { vault_job(name, data, NULL, NULL, 0); }
// An app file (not the vault's): its text queued for the writer, the same file asked for again
// before it's written written once, the newer text
static void file_save(const char *path, MemF *m) {
  char *data = m->s;
  int bad = m->bad;
  memset(m, 0, sizeof *m);
  if (bad) { free(data); return; } // (out of memory making it: the file as it was)
  if (!data && !(data = strdup(""))) return; // (nothing in it: written empty)
  saver_start();
  if (!saver_started) { lv_write_all(path, NULL, data, strlen(data)); free(data); return; } // (no thread: written here)
  pthread_mutex_lock(&smx);
  int k = 0;
  for (; k < nsjobs; k++) if (!sjobs[k].name[0] && !strcmp(sjobs[k].root, path)) { free(sjobs[k].data); break; }
  if (k == nsjobs) {
    while (nsjobs == 8) pthread_cond_wait(&scv_done, &smx);
    k = nsjobs++;
  }
  SaveJob *j = &sjobs[k];
  snprintf(j->root, sizeof j->root, "%s", path);
  j->name[0] = 0;
  j->has_key = 0;
  j->data = data;
  j->rows = NULL; j->nc = NULL; j->nrows = 0;
  j->n = strlen(data);
  pthread_cond_signal(&scv);
  pthread_mutex_unlock(&smx);
}
// Deleted items' files (lv_vault_remove's list), moved to _trash by the writer, after whatever was
// queued before (the index without them): many deleted at once never hold the screen up
static void trash_async(char *lines) {
  if (!lines) return;
  static unsigned seq;
  char nm[32];
  snprintf(nm, sizeof nm, "\x01trash%u", ++seq); // (never merged with another: each list is its own)
  saver_start();
  if (!saver_started) { lv_trash_lines(vault.root, lines); free(lines); return; }
  pthread_mutex_lock(&smx);
  while (nsjobs == 8) pthread_cond_wait(&scv_done, &smx);
  SaveJob *j = &sjobs[nsjobs++];
  snprintf(j->root, sizeof j->root, "%s", vault.root);
  snprintf(j->name, sizeof j->name, "%s", nm);
  j->has_key = 0;
  j->data = lines;
  j->rows = NULL; j->nc = NULL; j->nrows = 0;
  j->n = strlen(lines);
  pthread_cond_signal(&scv);
  pthread_mutex_unlock(&smx);
}
// 1: nothing waiting to be written (a file about to be read by another part: the newest is on the card)
static int saver_idle(void) {
  pthread_mutex_lock(&smx);
  int idle = !nsjobs && !saver_busy;
  pthread_mutex_unlock(&smx);
  return idle;
}
static void saver_flush(void) {
  // (asleep until everything's written, at most 4 s, rather than looking every 2 ms)
  struct timespec until;
  clock_gettime(CLOCK_REALTIME, &until);
  until.tv_sec += 4;
  pthread_mutex_lock(&smx);
  while (nsjobs || saver_busy) if (pthread_cond_timedwait(&scv_done, &smx, &until) != 0) break;
  pthread_mutex_unlock(&smx);
}
// views.csv, when it has changed
static void views_save_async(void) {
  if (!loaded_vault || !vault.views_dirty) return;
  char *t = lv_views_csv(&vault);
  if (!t) return;
  vault.views_dirty = 0;
  save_async("views.csv", t);
}
// index.csv, when it has changed (never without its columns)
static int index_save_async(void) {
  if (!loaded_vault || !vault.index_dirty) return 0;
  if (!vault.nhead) return -1;
  // (its rows, a pointer each: the text, ~100 ms for a big vault, made by the writer)
  pthread_mutex_lock(&vmx);
  int nrows = vault.n + 1;
  char ***rows = malloc(nrows * sizeof *rows);
  int *nc = malloc(nrows * sizeof *nc);
  if (rows && nc) {
    rows[0] = vault.head; nc[0] = vault.nhead;
    for (int i = 0; i < vault.n; i++) { rows[i + 1] = vault.items[i].cells; nc[i + 1] = vault.items[i].ncells; }
  }
  pthread_mutex_unlock(&vmx);
  if (!rows || !nc) { free(rows); free(nc); return -1; }
  vault.index_dirty = 0;
  lv_vault_flush_logs(&vault); // (the deletions and edits it holds, noted for a sync: small, written now)
  vault_job("index.csv", NULL, rows, nc, nrows);
  return 0;
}
// (the vault's strings about to go: any index text still to be made from them made now)
static void snap_settle(void) {
  pthread_mutex_lock(&smx);
  for (int k = 0; k < nsjobs; k++) snap_text(&sjobs[k]);
  while (saver_snap) pthread_cond_wait(&scv_done, &smx);
  pthread_mutex_unlock(&smx);
}
// Free room where the vault is (its device: ux0:, uma0:...), -1 when unknown.
static long long free_room(const char *root) {
  char dev[16];
  const char *c = strchr(root, ':');
  if (!c || c - root > 10) return -1;
  snprintf(dev, sizeof dev, "%.*s", (int)(c - root + 1), root);
  SceIoDevInfo info;
  memset(&info, 0, sizeof info);
  if (sceIoDevctl(dev, 0x3001, NULL, 0, &info, sizeof info) < 0) return -1;
  return (long long)info.free_size;
}
// The vault that something was asked for (which: vault_no then), held: 1, vmx the caller's to let go of.
// Closed just now, it's waited for a little: a sync reads it again when it's through.
static int vault_hold(unsigned which, const char **why) {
  for (int t = 0; t < 300 && worker_run; t++) {
    pthread_mutex_lock(&vmx);
    if (which == vault_no && loaded_vault) return 1;
    pthread_mutex_unlock(&vmx);
    if (which != vault_no) { *why = "Not saved: another vault was opened"; return 0; }
    sceKernelDelayThread(100 * 1000);
  }
  *why = "Not saved: the vault was closed";
  return 0;
}
// A new item written into the vault: its bytes in data, or its file at n->from, len bytes. 0, or -1 (*why
// says). *reads: vault_reads, as it went in. Not the drawing thread's: a video's copy takes up to a minute.
// That's made without holding the vault: it used to be held throughout, no picture of the library came
// meanwhile, and the whole app stood still once something was rated or deleted.
static int vault_bring_in(LvNew *n, unsigned which, const uint8_t *data, size_t len, const char *ext, const uint8_t *thumb, size_t tn, int tw, int th,
                          LvAdded *out, int *reads, const char **why) {
  LvBring b = {0};
  int r = -1;
  if (!vault_hold(which, why)) return -1;
  long long room = free_room(vault.root);
  int moves = n->spare && !lv_key(&vault) && !strncmp(n->from, vault.root, strcspn(vault.root, ":") + 1); // (on the same card, as it is: it takes no more room)
  int fits = room < 0 || moves || room >= (long long)len + 4 * 1024 * 1024;
  if (fits) lv_vault_bring_to(&vault, &b);
  pthread_mutex_unlock(&vmx);
  if (!fits) *why = "Not enough room on the memory card";
  else if (lv_vault_bring(&b, n, data, len) != 0) *why = "The file could not be written (is the memory card full?)";
  else {
    saver_flush(); // (a rewrite of index.csv waiting to be written goes first: this appends to it)
    if (vault_hold(which, why)) {
      n->brought = b.path;
      if (lv_vault_bring_fits(&vault, &b)) {
        pthread_mutex_lock(&ixmx);
        r = lv_vault_add_files(&vault, n, NULL, len, ext, thumb, tn, tw, th, out, why);
        pthread_mutex_unlock(&ixmx);
        *reads = vault_reads;
      } else *why = "Not saved: the vault's password was changed";
      pthread_mutex_unlock(&vmx);
      n->brought = NULL;
    }
  }
  lv_vault_bring_end(&b);
  return r;
}
// (then, on the drawing thread, vmx held: into the loaded vault. An index.csv made ready without it and not
//  on the card yet would take its row out again there: written once more after that, with it)
static int vault_join(const LvNew *n, const LvAdded *a) {
  if (lv_vault_add_memory(&vault, n, a) != 0) return -1;
  pthread_mutex_lock(&smx);
  int old = saver_busy && saver_index;
  for (int k = 0; k < nsjobs; k++) old |= !strcmp(sjobs[k].name, "index.csv");
  pthread_mutex_unlock(&smx);
  if (old) vault.index_dirty = 1;
  return 0;
}
// The items flagged in drop (one byte an item) out of the vault: the list closed up at once; index.csv,
// then the files' move to _trash, queued for the writer. How many went; *ok 0: the index couldn't be made.
static int vault_drop(const unsigned char *drop, int *ok) {
  char *tr = NULL;
  pthread_mutex_lock(&vmx);
  int n = lv_vault_remove(&vault, drop, &tr);
  pthread_mutex_unlock(&vmx);
  int r = n ? index_save_async() : 0;
  if (n) trash_async(tr); else free(tr);
  if (ok) *ok = r == 0;
  return n;
}
