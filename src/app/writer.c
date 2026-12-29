// The writer thread: the vault's lists and the app's files saved off the drawing thread.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// ---------- the writer: the vault's lists written to the card off the drawing thread ----------
// The drawing thread only hands over what's to be written; this one makes the text and the day's backup and writes
// it (slow on a memory card, and more so encrypted). The same file asked for twice before it's written is written once,
// the newer. saver_through() waits for all of it (a sync starting, the vault read again: never on the drawing thread),
// saver_flush() a few seconds at most (the app put away or closed).
// What the card doesn't take (it's full, or doesn't answer), or there's no memory for, isn't dropped: it's tried again,
// seconds later at first, then every minute, till it's there (saver_watch): the vault's lists made anew, with whatever has
// changed since, an app file or a log's rows as they were.
// (rows: index.csv's rows as they were when it was asked for; views: a copy of the vault's. Made into their
//  text on the writer thread, not the drawing one: their strings are the vault's, which never change or go
//  while it's open, an edit puts a new one in its place; close_vault has every such text made before it goes.
//  logs: what's to go into the sync's logs before the index that belongs to it)
typedef struct {
  char root[512], name[32]; // (an empty name: root is an app file's whole path, written as it is)
  uint8_t key[32]; int has_key;
  char *data; size_t n;
  char ***rows; int *nc, nrows;
  LvView *views; int nviews;
  char *logs[2];
  unsigned which; // (the vault's number, vault_no)
} SaveJob;
#define JOB_TRASH '\x01' // (its name's first character: files of deleted items; a log's rows alone; what's still not on the card)
#define JOB_LOGS '\x02'
#define JOB_AGAIN '\x03'
static SaveJob *sjobs;
static int nsjobs, capsjobs;
static volatile int saver_busy;
static char saver_root[512]; static int saver_file; // (whose file it's at; an app file, and that its path: smx held)
static pthread_mutex_t smx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t ixmx = PTHREAD_MUTEX_INITIALIZER; // (a vault's lists on the card: written, a row added, read, or in a sync's hands (synced.c). Taken before vmx, never after; the drawing thread never takes it)
static pthread_cond_t scv = PTHREAD_COND_INITIALIZER;
static pthread_cond_t scv_done = PTHREAD_COND_INITIALIZER; // (the saver: a job finished, or all written)
static int saver_started;
static int saver_snap; // (1: the writer is making a text from the vault's strings)
static int saver_index; // (1: it's at an index.csv)
enum { MISS_INDEX = 1, MISS_VIEWS = 2, MISS_FILE = 4, MISS_UNREAD = 8 };
static volatile int misses, unwritten; // (news for saver_watch; and what isn't on the card as it should be, until it is)
static volatile unsigned missed_in;    // (the vault that was)
static void saver_missed(int what, unsigned which) {
  if (what & (MISS_INDEX | MISS_VIEWS)) missed_in = which;
  __atomic_fetch_or(&unwritten, what & ~MISS_UNREAD, __ATOMIC_RELEASE);
  __atomic_fetch_or(&misses, what, __ATOMIC_RELEASE);
}
static void snap_text(SaveJob *j) {
  if (j->rows) j->data = lv_csv_text(j->rows, j->nc, j->nrows);
  else if (j->views) j->data = lv_views_text(j->views, j->nviews);
  else return;
  j->n = j->data ? strlen(j->data) : 0;
  free(j->rows); free(j->nc); free(j->views);
  j->rows = NULL; j->nc = NULL; j->views = NULL;
}
static void job_drop(SaveJob *j) {
  free(j->data); free(j->rows); free(j->nc); free(j->views); free(j->logs[0]); free(j->logs[1]);
  memset(j, 0, sizeof *j);
}
// (more's rows after *to's, more's gone: 1. 0: no memory for that, both as they were)
static int logs_join(char **to, char *more) {
  if (!more) return 1;
  if (*to) {
    const size_t n = strlen(*to), m = strlen(more);
    char *t = realloc(*to, n + m + 1);
    if (!t) return 0;
    memcpy(t + n, more, m + 1);
    free(more);
    more = t;
  }
  *to = more;
  return 1;
}
// Rows that saves have put on an index.csv's end and that the vault in memory doesn't have yet, or hadn't as the
// index.csv next to be written was made ready: they go on the end of that one too, else it'd take them off the card.
typedef struct { unsigned long root; char uid[16], *row; int in; } NewRow; // (in: the vault in memory has it by now)
static NewRow *newrows; // (smx held)
static int nnewrows, capnewrows;
static void rows_drop(unsigned long root, int all) { // (smx held. All of that vault's, or those that are in it)
  int w = 0;
  for (int k = 0; k < nnewrows; k++) {
    if (newrows[k].root == root && (all || newrows[k].in)) free(newrows[k].row);
    else newrows[w++] = newrows[k];
  }
  nnewrows = w;
}
static int row_room(void) { // (room for one more, before it's on the card: with it there and not noted here, the next index.csv would take it off)
  pthread_mutex_lock(&smx);
  if (nnewrows == capnewrows) { NewRow *t = realloc(newrows, (capnewrows + 16) * sizeof *t); if (t) { newrows = t; capnewrows += 16; } }
  const int ok = nnewrows < capnewrows;
  pthread_mutex_unlock(&smx);
  return ok;
}
static void row_new(const char *root, const char *uid, char *row) { // (row_room before it, ixmx held since: one at a time. row: this list's from now on)
  pthread_mutex_lock(&smx);
  newrows[nnewrows] = (NewRow){.root = fnv(root), .row = row};
  snprintf(newrows[nnewrows++].uid, sizeof newrows->uid, "%s", uid);
  pthread_mutex_unlock(&smx);
}
static int rows_onto(SaveJob *j) { // (0: no memory for them, and that index.csv isn't to be written)
  const unsigned long root = fnv(j->root);
  int ok = 1;
  size_t more = 0;
  pthread_mutex_lock(&smx);
  for (int k = 0; k < nnewrows; k++) if (newrows[k].root == root) more += strlen(newrows[k].row);
  char *t = more ? realloc(j->data, j->n + more + 1) : NULL;
  if (t) {
    j->data = t;
    for (int k = 0; k < nnewrows; k++) if (newrows[k].root == root) { const size_t n = strlen(newrows[k].row); memcpy(t + j->n, newrows[k].row, n + 1); j->n += n; }
  } else ok = !more;
  pthread_mutex_unlock(&smx);
  return ok;
}
// What's still to be put on the card: app files, rows for the sync's logs, files for the trash (the writer's own list)
static SaveJob unsaved[24];
static int nunsaved;
static void job_keep(SaveJob *j) {
  if (j->logs[0] || j->logs[1]) {
    for (int k = 0; k < nunsaved; k++) { // (with that vault's others, when there's memory for it)
      if (unsaved[k].name[0] != JOB_LOGS || strcmp(unsaved[k].root, j->root)) continue;
      for (int l = 0; l < 2; l++) if (logs_join(&unsaved[k].logs[l], j->logs[l])) j->logs[l] = NULL;
    }
    if (!j->logs[0] && !j->logs[1]) return;
  }
  if (nunsaved < 24) { unsaved[nunsaved++] = *j; memset(j, 0, sizeof *j); }
}
static void unsaved_drop(const char *path) { // (an app file's: there's a newer one)
  int w = 0;
  for (int k = 0; k < nunsaved; k++) if (!unsaved[k].name[0] && !strcmp(unsaved[k].root, path)) job_drop(&unsaved[k]); else unsaved[w++] = unsaved[k];
  nunsaved = w;
}
static void trash_kept(unsigned which) { // (an index.csv is on the card: the files that waited for it. Another vault's are still in its list, closed as it was)
  int w = 0;
  for (int k = 0; k < nunsaved; k++) {
    if (unsaved[k].name[0] != JOB_TRASH) { unsaved[w++] = unsaved[k]; continue; }
    if (unsaved[k].which == which) lv_trash_lines(unsaved[k].root, unsaved[k].data);
    job_drop(&unsaved[k]);
  }
  nunsaved = w;
}
static void logs_write(SaveJob *j, const uint8_t *key) {
  if ((!j->logs[0] && !j->logs[1]) || lv_logs_put(j->root, key, j->logs) == 0) return;
  SaveJob l = {.has_key = j->has_key, .logs = {j->logs[0], j->logs[1]}, .which = j->which, .name = {JOB_LOGS}};
  memcpy(l.root, j->root, sizeof l.root); memcpy(l.key, j->key, sizeof l.key);
  j->logs[0] = j->logs[1] = NULL;
  job_keep(&l);
  job_drop(&l);
  saver_missed(MISS_FILE, j->which);
}
static int folders_for(const char *path) { // (an app file's, those that aren't there made: the cache's go when it's emptied. 1: one was)
  char p[512];
  int made = 0;
  if (strncmp(path, DATA "/", sizeof DATA)) return 0;
  snprintf(p, sizeof p, "%s", path);
  for (char *s = p + sizeof DATA; (s = strchr(s, '/')); *s++ = '/') { *s = 0; made |= sceIoMkdir(p, 0777) >= 0; }
  return made;
}
static int file_put(SaveJob *j) { // (1: it's on the card)
  if (!j->data) { saver_missed(MISS_FILE, 0); return 0; }
  if (unread(j->root, 0)) { // (what's in it isn't in this one: it couldn't be read as the app started)
    char *t = file_text(j->root), aside_as[600];
    if (t) { free(t); unread(j->root, 1); saver_missed(MISS_UNREAD, 0); return 0; } // (it can now: left as it is, for the next start)
    snprintf(aside_as, sizeof aside_as, "%s.unread", j->root);
    if (rename(j->root, aside_as) == 0) unread(j->root, -1); // (nor now: put beside)
  }
  if (lv_write_all(j->root, NULL, j->data, j->n) == 0) return 1;
  if (folders_for(j->root) && lv_write_all(j->root, NULL, j->data, j->n) == 0) return 1;
  saver_missed(MISS_FILE, 0);
  job_keep(j);
  return 0;
}
static void file_write(SaveJob *j) { // (an app file)
  static int favs_out; // (the favourites on the card aren't the last ones)
  const int favs = !strcmp(j->root, DRIVE_FAV_LOCAL);
  unsaved_drop(j->root);
  // (what Drive has of them is only noted with those here on the card: after a restart, what's new from Drive would
  //  count as taken out here, and go from Drive)
  if (favs_out && !strcmp(j->root, DRIVE_FAV_BASE)) { saver_missed(MISS_FILE, 0); job_keep(j); return; }
  const int ok = file_put(j);
  if (favs) favs_out = !ok;
}
static void job_write(SaveJob *j) {
  const uint8_t *key = j->has_key ? j->key : NULL;
  char p[600];
  if (j->name[0] == JOB_AGAIN) {
    __atomic_fetch_and(&unwritten, ~MISS_FILE, __ATOMIC_RELEASE);
    for (int n = nunsaved; n > 0; n--) {
      SaveJob o = unsaved[0];
      memmove(unsaved, unsaved + 1, --nunsaved * sizeof *unsaved);
      job_write(&o);
    }
    job_drop(j);
    return;
  }
  if (!j->name[0]) { file_write(j); job_drop(j); return; }
  if (j->logs[0] || j->logs[1]) { pthread_mutex_lock(&ixmx); logs_write(j, key); pthread_mutex_unlock(&ixmx); }
  if (j->name[0] == JOB_TRASH) { // (deleted items' files, moved after the index that left them out. That one not on the card yet: with it)
    if ((unwritten & MISS_INDEX) && missed_in == j->which) job_keep(j); else lv_trash_lines(j->root, j->data);
  } else if (j->name[0] != JOB_LOGS) {
    // (never at the same moment as a save's row going on the index's end, or while a sync has the lists)
    const int ix = !strcmp(j->name, "index.csv"), what = ix ? MISS_INDEX : MISS_VIEWS;
    snprintf(p, sizeof p, "%s/%s", j->root, j->name);
    if (j->data) lv_backup_today_root(j->root);
    pthread_mutex_lock(&ixmx);
    const int ok = j->data && (!ix || rows_onto(j)) && lv_write_all(p, key, j->data, j->n) == 0;
    pthread_mutex_unlock(&ixmx);
    if (ok) { __atomic_fetch_and(&unwritten, ~what, __ATOMIC_RELEASE); if (ix) trash_kept(j->which); } else saver_missed(what, j->which);
  }
  job_drop(j);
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
    saver_snap = j.rows || j.views;
    saver_index = !strcmp(j.name, "index.csv");
    memcpy(saver_root, j.root, sizeof saver_root); saver_file = !j.name[0];
    pthread_mutex_unlock(&smx);
    if (j.rows || j.views) { // (the text, made here)
      snap_text(&j);
      pthread_mutex_lock(&smx);
      saver_snap = 0;
      pthread_cond_broadcast(&scv_done);
      pthread_mutex_unlock(&smx);
    }
    job_write(&j);
    pthread_mutex_lock(&smx);
    saver_busy = 0;
    pthread_cond_broadcast(&scv_done); // (whoever waits for everything to be written)
    pthread_mutex_unlock(&smx);
  }
  return NULL;
}
static void saver_start(void) {
  if (saver_started) return;
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 128 * 1024);
  saver_started = pthread_create(&t, &at, saver_main, NULL) == 0;
}
// One more for the writer, everything in it the writer's from now on. The same file asked for twice before it's
// written is written once, the newer (the logs' rows of both). As many may wait as there are: the drawing
// thread doesn't stand still for the card.
static void job_put(SaveJob *j) {
  if (j->data) j->n = strlen(j->data);
  saver_start();
  if (!saver_started) { snap_text(j); job_write(j); return; } // (no thread: written here)
  pthread_mutex_lock(&smx);
  int k = 0;
  while (k < nsjobs && (strcmp(sjobs[k].name, j->name) || strcmp(sjobs[k].root, j->root))) k++;
  if (k < nsjobs) {
    SaveJob *o = &sjobs[k];
    free(o->data); free(o->rows); free(o->nc); free(o->views);
    o->data = NULL; o->rows = NULL; o->nc = NULL; o->views = NULL;
    int apart = 0;
    for (int l = 0; l < 2; l++) if (logs_join(&o->logs[l], j->logs[l])) { j->logs[l] = o->logs[l]; o->logs[l] = NULL; } else apart = 1;
    if (apart) { static unsigned seq; snprintf(o->name, sizeof o->name, "%clogs%u", JOB_LOGS, ++seq); k = nsjobs; } // (no memory to put them together: its rows by themselves)
  }
  if (k == nsjobs) {
    if (nsjobs == capsjobs) {
      SaveJob *t = realloc(sjobs, (capsjobs + 16) * sizeof *t);
      if (t) { sjobs = t; capsjobs += 16; } else while (nsjobs == capsjobs && capsjobs) pthread_cond_wait(&scv_done, &smx);
    }
    if (nsjobs == capsjobs) { pthread_mutex_unlock(&smx); snap_text(j); job_write(j); return; } // (not even room to ask: written here)
    k = nsjobs++;
  }
  sjobs[k] = *j;
  pthread_cond_signal(&scv);
  pthread_mutex_unlock(&smx);
}
// (a file of the vault's; data: malloc'd)
static void vault_job(const char *name, SaveJob *j) {
  snprintf(j->root, sizeof j->root, "%s", vault.root);
  snprintf(j->name, sizeof j->name, "%s", name);
  j->which = vault_no;
  j->has_key = vault.has_key;
  if (vault.has_key) memcpy(j->key, vault.key, 32);
  job_put(j);
}
// An app file (not the vault's): its text queued for the writer
static void file_save(const char *path, MemF *m) {
  SaveJob j = {.data = m->s};
  int bad = m->bad;
  memset(m, 0, sizeof *m);
  if (!bad && !j.data) j.data = strdup(""); // (nothing in it: written empty)
  if (bad || !j.data) { free(j.data); saver_missed(MISS_FILE, 0); return; } // (out of memory making it: the file as it was)
  snprintf(j.root, sizeof j.root, "%s", path);
  kept_put(path, j.data);
  job_put(&j);
}
// Deleted items' files (lv_vault_remove's list), moved to _trash by the writer, after whatever was
// queued before (the index without them): many deleted at once never hold the screen up
static void trash_async(char *lines) {
  if (!lines) return;
  static unsigned seq;
  SaveJob j = {.data = lines, .which = vault_no};
  snprintf(j.root, sizeof j.root, "%s", vault.root);
  snprintf(j.name, sizeof j.name, "%ctrash%u", JOB_TRASH, ++seq); // (never merged with another: each list is its own)
  job_put(&j);
}
// 1: nothing waiting to be written (a file about to be read by another part: the newest is on the card)
static int saver_idle(void) {
  pthread_mutex_lock(&smx);
  int idle = !nsjobs && !saver_busy;
  pthread_mutex_unlock(&smx);
  return idle;
}
// 1: this app file isn't waiting to be written, nor being written (whatever else is)
static int file_settled(const char *path) {
  pthread_mutex_lock(&smx);
  int there = !(saver_busy && saver_file && !strcmp(saver_root, path));
  for (int k = 0; k < nsjobs && there; k++) there = sjobs[k].name[0] || strcmp(sjobs[k].root, path);
  pthread_mutex_unlock(&smx);
  return there;
}
// (and before all that waits: what somebody stands in front of. Nothing else in the queue is about that file)
static void file_first(const char *path) {
  pthread_mutex_lock(&smx);
  for (int k = 1; k < nsjobs; k++) if (!sjobs[k].name[0] && !strcmp(sjobs[k].root, path)) { const SaveJob j = sjobs[k]; memmove(sjobs + 1, sjobs, (size_t)k * sizeof *sjobs); sjobs[0] = j; break; }
  pthread_mutex_unlock(&smx);
}
static int saver_wait(int secs) { // (asleep until everything's written, so many seconds at most. 1: all of it is on the card)
  struct timespec until;
  clock_gettime(CLOCK_REALTIME, &until);
  until.tv_sec += secs;
  pthread_mutex_lock(&smx);
  while (nsjobs || saver_busy) if (pthread_cond_timedwait(&scv_done, &smx, &until) != 0) break;
  const int all = !nsjobs && !saver_busy;
  pthread_mutex_unlock(&smx);
  return all && !__atomic_load_n(&unwritten, __ATOMIC_ACQUIRE);
}
static volatile int put_away; // (one more each time the main loop has put everything on the card for it)
static volatile int woke;     // (the Vita slept, and is back)
static int saver_flush(void) { // (4 s in all each time the app's put away, however many ask: one after another they held the first screen after a sleep up)
  static uint64_t by; static int of = -1;
  const uint64_t now = sceKernelGetProcessTimeWide();
  if (of != put_away || now > by + 6000000) { of = put_away; by = now + 4000000; }
  while (!woke && sceKernelGetProcessTimeWide() < by) if (saver_wait(0) || saver_idle()) break; else sceKernelDelayThread(4000);
  return saver_wait(0);
} // (on the drawing thread: as the app's put away or closed, never else)
static int saver_through(void) { return saver_wait(60); } // (on another)
// views.csv, when it has changed
static void views_save_async(void) {
  if (!loaded_vault || !vault.views_dirty) return;
  // (a copy of them: the text, 100 ms for a big vault, made by the writer)
  SaveJob j = {.views = malloc((vault.nviews + 1) * sizeof *j.views), .nviews = vault.nviews};
  if (!j.views) { saver_missed(MISS_VIEWS, vault_no); return; }
  if (vault.nviews) memcpy(j.views, vault.views, vault.nviews * sizeof *j.views);
  vault.views_dirty = 0;
  vault_job("views.csv", &j);
}
// index.csv, when it has changed (never without its columns)
static int64_t changed_at, synced_until; // (since when the open vault has something new for Google Drive, 0: nothing. And until when what's written came from there: synced.c)
static void vault_changed(void) { if (!changed_at) changed_at = sceKernelGetProcessTimeWide(); }
static void index_save_async(void) {
  if (!loaded_vault || !vault.index_dirty) return;
  if ((int64_t)sceKernelGetProcessTimeWide() > synced_until) vault_changed();
  // (its rows, a pointer each: the text, ~100 ms for a big vault, made by the writer)
  pthread_mutex_lock(&vmx);
  SaveJob j = {.nrows = vault.n + 1};
  j.rows = vault.nhead ? malloc(j.nrows * sizeof *j.rows) : NULL;
  j.nc = malloc(j.nrows * sizeof *j.nc);
  if (j.rows && j.nc) {
    j.rows[0] = vault.head; j.nc[0] = vault.nhead;
    for (int i = 0; i < vault.n; i++) { j.rows[i + 1] = vault.items[i].cells; j.nc[i + 1] = vault.items[i].ncells; }
  }
  pthread_mutex_unlock(&vmx);
  if (!j.rows || !j.nc) { free(j.rows); free(j.nc); saver_missed(MISS_INDEX, vault_no); return; }
  vault.index_dirty = 0;
  pthread_mutex_lock(&smx);
  rows_drop(fnv(vault.root), 0); // (the ones it has by now: in this one, or deleted since)
  pthread_mutex_unlock(&smx);
  lv_logs_take(j.logs); // (the deletions and edits it holds, noted for a sync)
  vault_job("index.csv", &j);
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
// The vault that something was asked for (which: vault_no then), held: 1, vmx the caller's to let go of (ix: and
// ixmx). Closed just now, it's waited for a little: a sync reads it again when it's through.
static int vault_hold(unsigned which, const char **why, int ix) {
  for (int t = 0; t < 300 && worker_run; t++) {
    if (ix) pthread_mutex_lock(&ixmx);
    pthread_mutex_lock(&vmx);
    if (which == vault_no && loaded_vault) return 1;
    pthread_mutex_unlock(&vmx);
    if (ix) pthread_mutex_unlock(&ixmx);
    if (which != vault_no) { *why = "Not saved: another vault was opened"; return 0; }
    sceKernelDelayThread(100 * 1000);
  }
  *why = "Not saved: the vault was closed";
  return 0;
}
// A new item written into the vault: its bytes in data, or its file at n->from, len bytes. 0, or -1 (*why
// says). *reads: index_reads, as it went in. Not the drawing thread's: a video's copy takes up to a minute.
// The vault's held only to look at it, never while the card's written: no picture of the library came
// meanwhile, and the whole app stood still once something was rated or deleted.
static int vault_bring_in(LvNew *n, unsigned which, const uint8_t *data, size_t len, const char *ext, const uint8_t *thumb, size_t tn, int tw, int th,
                          LvAdded *out, int *reads, const char **why) {
  LvBring b = {0};
  LvVault w;
  int r = -1;
  if (!vault_hold(which, why, 0)) return -1;
  lv_vault_light(&vault, &w);
  pthread_mutex_unlock(&vmx);
  long long room = free_room(w.root);
  int moves = n->spare && !lv_key(&w) && !strncmp(n->from, w.root, strcspn(w.root, ":") + 1); // (on the same card, as it is: it takes no more room)
  int fits = room < 0 || moves || room >= (long long)len + 4 * 1024 * 1024;
  if (fits) lv_vault_bring_to(&w, &b);
  lv_vault_light_end(&w);
  if (!fits) *why = "Not enough room on the memory card";
  else if (lv_vault_bring(&b, n, data, len) != 0) *why = "The file could not be written (is the memory card full?)";
  else {
    if (vault_hold(which, why, 1)) {
      lv_vault_light(&vault, &w);
      pthread_mutex_unlock(&vmx);
      n->brought = b.path;
      if (!row_room()) *why = "Not enough memory to save it";
      else if (lv_vault_bring_fits(&w, &b)) {
        r = lv_vault_add_files(&w, n, NULL, len, ext, thumb, tn, tw, th, out, why);
        if (r == 0) {
          row_new(w.root, out->uid, out->row);
          out->row = NULL;
          pthread_mutex_lock(&vmx);
          if (which == vault_no && vault.top < w.top) vault.top = w.top; // (its number's taken, before it's in the list and whatever state.json says)
          pthread_mutex_unlock(&vmx);
        }
        *reads = index_reads;
      } else *why = "Not saved: the vault's password was changed";
      pthread_mutex_unlock(&ixmx);
      lv_vault_light_end(&w);
      n->brought = NULL;
    }
  }
  lv_vault_bring_end(&b);
  return r;
}
// (then, on the drawing thread, vmx held: into the loaded vault, as long as that was read before it went in, *reads.
//  An index.csv made ready without it and not on the card yet has its row put on: rows_onto.
//  Not 0: no memory for it. Its row stays noted: every index.csv written from here on has it all the same)
static int vault_join(const LvNew *n, const LvAdded *a) {
  if (!item_room(vault.n + 1) || lv_vault_add_memory(&vault, n, a) != 0) return -1;
  const unsigned long root = fnv(vault.root);
  pthread_mutex_lock(&smx);
  for (int k = 0; k < nnewrows; k++) if (newrows[k].root == root && !strcmp(newrows[k].uid, a->uid)) newrows[k].in = 1;
  int old = saver_busy && saver_index;
  for (int k = 0; k < nsjobs; k++) old |= !strcmp(sjobs[k].name, "index.csv");
  if (!old) rows_drop(root, 0);
  pthread_mutex_unlock(&smx);
  vault_changed();
  return 0;
}
static int no_memory(void) { sfx(SFX_ERROR); say("Not enough memory for that: nothing was changed"); return -1; }
// The items flagged in drop (one byte an item) out of the vault: the list closed up at once; index.csv,
// then the files' move to _trash, queued for the writer. How many went, or -1: no memory for it, which it has said.
static int vault_drop(const unsigned char *drop) {
  char *tr = NULL;
  pthread_mutex_lock(&vmx);
  int n = drop ? lv_vault_remove(&vault, drop, &tr, NULL) : -1;
  pthread_mutex_unlock(&vmx);
  if (n < 0) return no_memory();
  if (n) { vault_changed(); index_save_async(); trash_async(tr); } else free(tr);
  return n;
}
