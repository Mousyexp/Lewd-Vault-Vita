// The Google Drive sync (src/core/drive*.c, lists*.c) on this PC against tests/drive_mock.py, a Drive that's slow, too
// busy, hangs up on it, loses its answers, and is used by other devices too: drive_test http://127.0.0.1:PORT DIR
// [PART...] (the mock's seed is DIR/pc). Each device is a folder with a vault in it, open in an app or not. The waits are
// cut to a hundredth, and what counts as a big file to a sixteenth (tests/run.sh: CHUNK, SMALL).
// "list" for DIR: the parts, a line each (tests/run.sh has each done by itself, with a Drive of its own).
//   LV_TALK=1      what the syncs say is told            LV_ALL=1   what fails does so at every place, not at some
//   days N DEVS CUTS SEED [HOW]    one made-up history: tests/drive_test.c, days()
// The calls for memory, for the card and to Google go through here (-Wl,--wrap=...): the one that's wanted fails, or the
// power goes there.
#define acct system_acct // (unistd.h has one too)
#include <unistd.h>
#undef acct
#include "../src/core/drive.c"
void drv_folders_load(void);
#include "../src/core/fold.h"
#include "../src/core/lists.h"
#include "../src/core/vault.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/wait.h>

// ---- what fails ----
static volatile int mem_at, mem_n, card_at, card_n, card_off, dead_at, dead_n; // (the one asked for that isn't granted; card_off: nor any after it; dead_at: the power goes there)
static volatile int ask_n, wifi_at, wifi_ms; // (requests so far; from the wifi_at-th on there's no Wi-Fi for so many ms)
static volatile uint64_t wifi_back;
static void dies(void) { if (dead_at && __sync_add_and_fetch(&dead_n, 1) == dead_at) _exit(77); }
static int no_memory(void) { return mem_at && __sync_add_and_fetch(&mem_n, 1) == mem_at; }
static int no_card(void) {
  dies();
  if (!card_at) return 0;
  const int n = __sync_add_and_fetch(&card_n, 1);
  return n == card_at || (card_off && n > card_at);
}
#define REAL(r, name, ...) r __real_##name(__VA_ARGS__); r __wrap_##name(__VA_ARGS__)
REAL(void *, malloc, size_t n) { return no_memory() ? NULL : __real_malloc(n); }
REAL(void *, calloc, size_t a, size_t b) { return no_memory() ? NULL : __real_calloc(a, b); }
REAL(void *, realloc, void *p, size_t n) { return no_memory() ? NULL : __real_realloc(p, n); }
REAL(char *, strdup, const char *s) { return no_memory() ? NULL : __real_strdup(s); }
REAL(FILE *, fopen, const char *p, const char *how) { if (no_card()) { errno = EIO; return NULL; } return __real_fopen(p, how); }
REAL(size_t, fwrite, const void *b, size_t s, size_t n, FILE *f) {
  if (dead_at && dead_n + 1 == dead_at) { __real_fwrite(b, s, n / 2, f); fflush(f); }
  if (no_card()) { errno = ENOSPC; return __real_fwrite(b, s, n / 2, f); }
  return __real_fwrite(b, s, n, f);
}
REAL(size_t, fread, void *b, size_t s, size_t n, FILE *f) { if (card_at && no_card()) { errno = EIO; return 0; } return __real_fread(b, s, n, f); }
REAL(int, fclose, FILE *f) { const int bad = no_card(); return __real_fclose(f) | -bad; }
REAL(int, rename, const char *a, const char *b) { if (no_card()) { errno = EIO; return -1; } return __real_rename(a, b); }
REAL(int, remove, const char *p) { if (no_card()) { errno = EIO; return -1; } return __real_remove(p); }
// (with no Wi-Fi nothing's there to answer)
static const char *way(const char *url, char o[2300]) {
  const int n = __sync_add_and_fetch(&ask_n, 1);
  dies();
  if (n == wifi_at) wifi_back = sceKernelGetProcessTimeWide() + (uint64_t)wifi_ms * 1000;
  if (sceKernelGetProcessTimeWide() >= wifi_back) return url;
  snprintf(o, 2300, "http://127.0.0.1:1%s", strchr(url + 8, '/'));
  return o;
}
REAL(int, lv_http_req, LvHttp *h, const char *url, const LvReq *rq, uint8_t **out, size_t *n, size_t max, volatile int *cancel, const char **err) {
  char o[2300];
  return __real_lv_http_req(h, way(url, o), rq, out, n, max, cancel, err);
}
REAL(int, lv_http_req_file, LvHttp *h, const char *url, const LvReq *rq, const char *path, size_t *n, volatile int *cancel, volatile float *progress, const char **err) {
  char o[2300];
  return __real_lv_http_req_file(h, way(url, o), rq, path, n, cancel, progress, err);
}
REAL(int, lv_many_req, LvMany *m, const char *url, const char *referer, const LvReq *rq, const char *path, size_t max, volatile int *cancel, void *tag) {
  char o[2300];
  return __real_lv_many_req(m, way(url, o), referer, rq, path, max, cancel, tag);
}

// ---- the Vita ----
static volatile int64_t extra; // (the waits not waited)
static volatile unsigned waits = 100; // (each is this much shorter than on the Vita)
uint64_t sceKernelGetProcessTimeWide(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000 + (uint64_t)ts.tv_nsec / 1000 + (uint64_t)extra;
}
int sceKernelDelayThread(unsigned us) {
  const unsigned real = sceKernelGetProcessTimeWide() < wifi_back ? 20 : us / waits; // (hours without Wi-Fi go by faster still)
  usleep(real);
  __sync_fetch_and_add(&extra, us - real);
  return 0;
}
int sceKernelGetThreadId(void) { return 1; }
int sceKernelChangeThreadCpuAffinityMask(SceUID t, int mask) { return 0; }
int sceSysmoduleLoadModule(int m) { return 0; }
int sceNetInit(SceNetInitParam *p) { return 0; }
int sceNetCtlInit(void) { return 0; }
int sceNetCtlInetGetState(int *st) { *st = sceKernelGetProcessTimeWide() < wifi_back ? 0 : SCE_NETCTL_STATE_CONNECTED; return 0; }
int sceNetCtlInetGetInfo(int code, SceNetCtlInfo *i) { i->rssi_percentage = 71; return code == SCE_NETCTL_INFO_GET_RSSI_PERCENTAGE ? 0 : -1; }
SceUID sceIoOpen(const char *path, int flags, int mode) { return -1; } // (no certificates: plain HTTP here)
int sceIoClose(SceUID f) { return 0; }
int sceIoRead(SceUID f, void *b, SceSize n) { return -1; }
SceOff sceIoLseek(SceUID f, SceOff at, int whence) { return -1; }
// (the card: this folder, "ux0:data" in it)
static struct { DIR *d; char at[900]; } dirs[32];
SceUID sceIoDopen(const char *path) {
  if (card_at && no_card()) return -5;
  for (int k = 0; k < 32; k++) if (!dirs[k].d) { snprintf(dirs[k].at, sizeof dirs[k].at, "%s", path); return (dirs[k].d = opendir(path)) ? k : -1; }
  return -1;
}
int sceIoDread(SceUID k, SceIoDirent *e) {
  if (card_at && no_card()) return -5;
  struct dirent *x = readdir(dirs[k].d);
  if (!x) return 0;
  char full[1400];
  struct stat st;
  snprintf(full, sizeof full, "%s/%s", dirs[k].at, x->d_name);
  snprintf(e->d_name, sizeof e->d_name, "%s", x->d_name);
  if (stat(full, &st) != 0) return 1;
  struct tm t;
  time_t w = st.st_mtime;
  gmtime_r(&w, &t);
  e->d_stat.st_mode = S_ISDIR(st.st_mode) ? 0010000 : 0020000;
  e->d_stat.st_size = st.st_size;
  e->d_stat.st_mtime = (SceDateTime){.year = (unsigned short)(t.tm_year + 1900), .month = (unsigned short)(t.tm_mon + 1), .day = (unsigned short)t.tm_mday, .hour = (unsigned short)t.tm_hour, .minute = (unsigned short)t.tm_min, .second = (unsigned short)t.tm_sec};
  return 1;
}
int sceIoDclose(SceUID k) { closedir(dirs[k].d); dirs[k].d = NULL; return 0; }
int sceRtcGetTime_t(const SceDateTime *d, time_t *t) {
  struct tm x = {.tm_year = d->year - 1900, .tm_mon = d->month - 1, .tm_mday = d->day, .tm_hour = d->hour, .tm_min = d->minute, .tm_sec = d->second};
  *t = timegm(&x);
  return 0;
}
int sceIoMkdir(const char *path, int mode) { return mkdir(path, (mode_t)mode); }
int sceIoRemove(const char *path) { return remove(path); }
int sceIoRename(const char *a, const char *b) { return rename(a, b); }
int sceIoGetstat(const char *path, SceIoStat *s) { struct stat st; memset(s, 0, sizeof *s); return stat(path, &st) == 0 ? 0 : -1; }
static long long card_room = -1; // (what's free on the card. -1: not known)
int sceIoDevctl(const char *dev, unsigned cmd, const void *in, int inlen, void *out, int outlen) { if (card_room < 0) return -1; ((SceIoDevInfo *)out)->free_size = card_room; return 0; }

// ---- the test ----
static char base[100], dir[300];
static const char *test = "";
static int bad, talk;
#define CHECK(x, ...) do { if (!(x) && bad++ < 25) { fprintf(stderr, "drive: %s: ", test); fprintf(stderr, __VA_ARGS__); fprintf(stderr, " (line %d)\n", __LINE__); } } while (0)
static unsigned seed = 1;
static unsigned rnd(unsigned n) { seed = seed * 1103515245u + 12345u; return (seed >> 8) % n; }
static LvHttp *asker; // (its own way to the mock: what goes wrong is for the sync)
static uint8_t *asked;
static size_t asked_n;
static char *ask_with(const char *body, size_t n, const char *fmt, va_list ap) {
  if (!asker) asker = lv_http_new();
  char url[900];
  const int k = snprintf(url, sizeof url, "%s/debug/", base);
  vsnprintf(url + k, sizeof url - (size_t)k, fmt, ap);
  LvReq rq = {.method = "POST", .body = body, .body_len = n};
  const char *err = "";
  free(asked);
  asked = NULL;
  const int st = body ? __real_lv_http_req(asker, url, &rq, &asked, &asked_n, 64 << 20, NULL, &err) : lv_http_get(asker, url, &asked, &asked_n, 64 << 20, NULL, NULL, &err);
  CHECK(st == 200, "%s: %d %s", url, st, err);
  return asked ? (char *)asked : "";
}
static char *ask(const char *fmt, ...) { va_list ap; va_start(ap, fmt); char *r = ask_with(NULL, 0, fmt, ap); va_end(ap); return r; } // (the mock told or asked something)
static void tell(const char *body, size_t n, const char *fmt, ...) { va_list ap; va_start(ap, fmt); ask_with(body, n, fmt, ap); va_end(ap); }
static int stat_of(const char *s, const char *what) { char k[40]; snprintf(k, sizeof k, "%s ", what); for (const char *l = s; l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) if (!strncmp(l, k, strlen(k))) return atoi(l + strlen(k)); return 0; }
static void fill(uint8_t *b, size_t n, unsigned of) { uint32_t x = of * 2654435761u + 1; for (size_t k = 0; k < n; k++) { x = x * 1664525u + 1013904223u; b[k] = (uint8_t)(x >> 24); } } // (n bytes, their own for each number)
static void folders_of(const char *file) { char p[1300]; snprintf(p, sizeof p, "%s", file); for (char *s = strchr(p + 1, '/'); s; s = strchr(s + 1, '/')) { *s = 0; mkdir(p, 0777); *s = '/'; } }
static void put_file(const char *root, const char *rel, size_t n, unsigned of, int age) { // (age: how old, in seconds)
  char p[1300];
  snprintf(p, sizeof p, "%s/%s", root, rel);
  folders_of(p);
  FILE *f = fopen(p, "wb");
  if (!f) { CHECK(0, "%s couldn't be written", p); return; }
  uint8_t *b = malloc(n + 1);
  fill(b, n, of);
  fwrite(b, 1, n, f);
  free(b);
  fclose(f);
  struct timespec t[2] = {{time(NULL) - age, 0}, {time(NULL) - age, 0}};
  utimensat(AT_FDCWD, p, t, 0);
}
static char *slurp(const char *root, const char *rel, size_t *n) { char p[1300]; snprintf(p, sizeof p, "%s/%s", root, rel); size_t k; return (char *)lv_read_all(p, NULL, n ? n : &k); }
static int is_file(const char *root, const char *rel) { char p[1300]; snprintf(p, sizeof p, "%s/%s", root, rel); return access(p, F_OK) == 0; }
static void gone_dir(const char *p) { char c[700]; snprintf(c, sizeof c, "rm -rf '%s'", p); if (system(c) != 0) CHECK(0, "%s stays", p); }

// ---- a device: a vault on its card, and the app that may have it open ----
typedef struct {
  char root[100];
  LvVault v;
  int open, uses;          // (uses: something's done in it while the sync's at it)
  uint8_t key[32]; int has_key;
  char *places;            // (where its videos were left: resume.json, as the app has it in hand)
  char plays[1300];        // (a file that's open)
  int news[6], brought, unwritten; // (what the app was told; unwritten: the card takes nothing more)
  char edited[40];
} Dev;
#define VITA "ux0:data/vault"
#define STATE_STEP "_app/cache/drive/step"
static Dev dev[4] = {{.root = VITA}, {.root = "ux0:data/vault two"}, {.root = "ux0:data/vault three"}, {.root = "ux0:data/vault four"}};
static const uint8_t *key_of(const Dev *d) { return d->has_key ? d->key : NULL; }
static void path_in(const Dev *d, const char *rel, char *o, size_t cap) { snprintf(o, cap, "%s/%s", d->root, rel); }
static Dev *hand; // (whose edits and deletions aren't written yet: vault.c has one log in hand, as the app has one vault open)
static void turn(Dev *d) { Dev *h = hand; hand = d; if (h && h != d && h->open) CHECK(lv_vault_flush_logs(&h->v) == 0, "a log isn't written"); }
static int flush_it(Dev *d) { // (all it has in hand, onto the card)
  if (!d->open) return 0;
  turn(d);
  if (d->unwritten) return -1;
  char p[300];
  int r = lv_vault_flush_logs(&d->v) | lv_vault_save_index(&d->v) | lv_vault_save_views(&d->v);
  path_in(d, "_app/kv/resume.json", p, sizeof p);
  if (d->places) { folders_of(p); r |= lv_write_all(p, key_of(d), d->places, strlen(d->places)); }
  return r;
}
static void shut(Dev *d) { if (!d->open) return; CHECK(flush_it(d) == 0, "%s isn't written", d->root); lv_vault_free(&d->v); d->open = 0; free(d->places); d->places = NULL; }
static int open_it(Dev *d) {
  const char *why = NULL;
  char p[300];
  size_t n;
  if (d->open) return 1;
  mkdir(d->root, 0777);
  if (lv_card_mend(d->root, key_of(d)) != 0) return 0;
  lv_vault_init(&d->v, d->root);
  if (d->has_key) { d->v.has_key = d->v.untraceable = 1; memcpy(d->v.key, d->key, 32); }
  d->open = lv_vault_load(&d->v, &why) == 0;
  if (!d->open) lv_vault_free(&d->v);
  path_in(d, "_app/kv/resume.json", p, sizeof p);
  d->places = (char *)lv_read_all(p, key_of(d), &n);
  return d->open;
}
static int it_holds(void *u, int on) { (void)on; return ((Dev *)u)->open; }
static int it_flushes(void *u) { return flush_it(u); }
static int it_steps(void *u, int (*f)(void *a, LvVault *v), void *x) {
  Dev *d = u;
  if (!d->open) return 1;
  while (!f(x, &d->v)) {
    if (!d->uses || rnd(4) || !d->v.n || d->edited[0]) continue;
    const int i = (int)rnd((unsigned)d->v.n);
    snprintf(d->edited, sizeof d->edited, "%s", d->v.items[i].id);
    lv_item_set(&d->v, i, "original_name", "Meanwhile");
  }
  return 0;
}
static int it_has_room(void *u, int n) { return 1; }
static void it_hears(void *u, int what, int i, const char *was) { Dev *d = u; CHECK(what >= LV_GREW && what <= LV_CHANGED && i >= -1 && i < d->v.n + (what == LV_SHRANK), "told %d of %d", what, i); d->news[what]++; }
// (where its videos were left: {"item-1":{"t":25,"at":800},…}, as the app keeps it. t 0: let go of, unless its own is a later one)
static char *place_in(char *all, const char *id, int len, long *t, long *at) { // (that one, from its first " on. NULL: it has none)
  for (char *p = all; p && (p = strchr(p, '"')); p = strchr(p, '}')) if (!strncmp(p + 1, id, (size_t)len) && p[len + 1] == '"' && sscanf(p + len + 2, ":{\"t\":%ld,\"at\":%ld}", t, at) == 2) return p;
  return NULL;
}
static void place_it(Dev *d, const char *id, int len, long t, long at) {
  long wt, wat;
  char *o = calloc(1, (d->places ? strlen(d->places) : 2) + (size_t)len + 80), *p = place_in(d->places, id, len, &wt, &wat);
  if (p) { char *e = strchr(p, '}') + 1; if (*e == ',') e++; else if (p[-1] == ',') p--; memmove(p, e, strlen(e) + 1); }
  strcpy(o, d->places ? d->places : "{}");
  if (t > 0) sprintf(o + strlen(o) - 1, "%s\"%.*s\":{\"t\":%ld,\"at\":%ld}}", o[1] == '}' ? "" : ",", len, id, t, at);
  free(d->places);
  d->places = o;
}
static void it_takes(void *u, const char *rel, const char *text) {
  Dev *d = u;
  d->brought++;
  if (strcmp(rel, "_app/kv/resume.json") || !text) return;
  for (const char *p = text; (p = strchr(p, '"')); p = strchr(p, '}')) {
    const int len = (int)strcspn(p + 1, "\"");
    long t = -1, at = -1, wt, wat;
    if (sscanf(p + len + 2, ":{\"t\":%ld,\"at\":%ld}", &t, &at) != 2) { CHECK(0, "what's this: %s", p); return; }
    if (!place_in(d->places, p + 1, len, &wt, &wat) || wat <= at) place_it(d, p + 1, len, t, at);
  }
}
static int it_uses(void *u, const char *path) { const Dev *d = u; return d->plays[0] && !strcmp(path, d->plays); }
static Dev *on_host;
static LvHost host = {NULL, it_holds, it_flushes, it_steps, it_has_room, it_hears, it_takes, it_uses};

// ---- a sync ----
static const char *vaults = "Lewd Vault", *in = "Lewd%20Vault"; // (its folder in Drive; the same for an address)
static void vaults_are(int locked) { vaults = locked ? "Lewd Vault (encrypted)" : "Lewd Vault"; in = locked ? "Lewd%20Vault%20(encrypted)" : "Lewd%20Vault"; }
static void drive_ended(void) { if (worker_started) pthread_join(worker, NULL); worker_started = 0; }
static int one_vita; // (these vaults are on one Vita. Else each is on one of its own, that knows nothing of the others)
static void begin(Dev *d, int flags) {
  if (!one_vita) { remove(DIRP "/folders.txt"); drv_folders_load(); }
  host.u = on_host = d; d->edited[0] = 0; drive_host = &host;
  drive_sync(d->root, vaults, flags, key_of(d));
}
static int sync_ends(void) { while (drive.state == DRV_SYNCING) usleep(300); drive_ended(); if (talk) printf("  %s: %s\n", on_host->root, drive.message); return drive.state == DRV_DONE; }
static int sync_with(Dev *d, int flags) { begin(d, flags); return sync_ends(); }
static double sync_it(Dev *d) { // (it's to go through: how long it took, in seconds)
  const uint64_t t = sceKernelGetProcessTimeWide() - (uint64_t)extra;
  const int ok = sync_with(d, DRIVE_MAKE);
  DriveFail f[DRIVE_FAILS];
  CHECK(ok && !drive.failed, "%s (%d failed%s%s)", drive.message, drive.failed, drive.failed && drive_fails(f) > 0 ? ": " : "", drive.failed ? f[0].path : "");
  CHECK(!drive.all && !drive.bytes_left && drive.done == drive.total, "%d of %d done, %lld bytes left", drive.done, drive.total, (long long)drive.bytes_left);
  return (double)(sceKernelGetProcessTimeWide() - (uint64_t)extra - t) / 1e6;
}
static void did_(int line, int up, int down, int here, int there, int conflicts) {
  if (drive.up == up && drive.down == down && drive.here == here && drive.there == there && drive.conflicts == conflicts) return;
  fprintf(stderr, "drive: %s: up %d down %d deleted here %d there %d conflicts %d, not %d %d %d %d %d (line %d)\n", test, drive.up, drive.down, drive.here, drive.there, drive.conflicts, up, down, here, there, conflicts, line);
  bad++;
}
#define did(...) did_(__LINE__, __VA_ARGS__)
static void says_(int line, const char *what) { if (strstr(drive.message, what)) return; fprintf(stderr, "drive: %s: it says \"%s\", not \"%s\" (line %d)\n", test, drive.message, what, line); bad++; }
#define says(what) says_(__LINE__, what)

// ---- what's there ----
static int ours_alone(const char *rel) { const size_t n = strlen(rel); return !strncmp(rel, "_app/cache", 10) || !strncmp(rel, "_app/backups", 12) || !strncmp(rel, "_trash", 6) || strstr(rel, " (from Drive)") || strstr(rel, " (from Drive 2") || strstr(rel, " (from Drive 3") || (n > 4 && !strcmp(rel + n - 4, ".old")); }
static int a_list(const char *rel) { for (int k = 0; k < LV_LISTS; k++) if (!strcmp(rel, LV_LIST[k])) return k; return -1; }
static int walk_all(const Dev *d, const char *rel, int (*each)(const Dev *d, const char *rel, void *u), void *u) { // (each file of its vault that goes into Drive: how many)
  char p[900];
  int n = 0;
  path_in(d, rel, p, sizeof p);
  DIR *x = opendir(p);
  for (struct dirent *e; x && (e = readdir(x));) {
    if (e->d_name[0] == '.' && (!e->d_name[1] || e->d_name[1] == '.')) continue;
    char r[700];
    struct stat st;
    snprintf(r, sizeof r, "%.400s%s%.280s", rel, rel[0] ? "/" : "", e->d_name);
    path_in(d, r, p, sizeof p);
    if (ours_alone(r) || stat(p, &st) != 0) continue;
    if (S_ISDIR(st.st_mode)) n += walk_all(d, r, each, u); else if (a_list(r) < 0) { n++; if (each) each(d, r, u); }
  }
  if (x) closedir(x);
  return n;
}
typedef struct { char *t; int n, quiet; } Tree; // (Drive's files, "md5 size path\n")
static int in_tree(const Dev *d, const char *rel, void *u) {
  Tree *t = u;
  char p[900], md5[33] = "", want[1000];
  volatile int no = 0;
  path_in(d, rel, p, sizeof p);
  if (lv_md5_file(p, md5, &no) != 0) md5[0] = 0;
  struct stat st;
  snprintf(want, sizeof want, "%s %lld %s\n", md5, stat(p, &st) == 0 ? (long long)st.st_size : -1, rel);
  const int is = strstr(t->t, !strcmp(rel, "_app/kv/resume.json") ? " _app/kv/resume.json\n" : want) != NULL; // (that one may say the same in another order)
  if (!t->quiet) CHECK(is, "%s of %s isn't in Drive as it is here", rel, d->root);
  t->n += is;
  return 0;
}
static char *list_there(int k, const uint8_t *key) { // (that list in Drive, as text)
  size_t n;
  char *t = ask("tree?in=%s", in);
  char want[60];
  snprintf(want, sizeof want, " %s\n", LV_LIST[k]);
  if (!strstr(t, want)) return NULL;
  ask("file?name=%s&in=%s", LV_LIST[k], in);
  n = asked_n;
  uint8_t *b = malloc(n + 1);
  memcpy(b, asked, n);
  b[n] = 0;
  if (n >= 16 && !memcmp(b, "LVX1", 4)) {
    if (!key) { free(b); return NULL; }
    lv_chacha20_xor(key, b + 4, 0, b + 16, n - 16);
    memmove(b, b + 16, n - 16);
    b[n - 16] = 0;
  }
  return (char *)b;
}
static int nobody(void *u, const char *rel, const char *uid) { (void)u; (void)rel; (void)uid; return FOLD_HERE | FOLD_THERE; }
static int same_lists(const Dev *d) { // (its lists say what Drive's do, whatever the order)
  LvFoldIn in = {.file = nobody, .synced = 1};
  LvFolded o;
  char *a[LV_LISTS], *b[LV_LISTS];
  size_t n;
  int ok = 1;
  for (int k = 0; k < LV_LISTS; k++) {
    char p[300];
    path_in(d, LV_LIST[k], p, sizeof p);
    in.ours[k] = a[k] = (char *)lv_read_all(p, key_of(d), &n);
    in.theirs[k] = b[k] = list_there(k, key_of(d));
  }
  if (lv_fold(&in, &o) == 0) {
    for (int k = 0; k < LV_LISTS; k++) {
      const int none = k == LV_VIEWS && !a[k] && b[k] && strchr(b[k], '\n') == strrchr(b[k], '\n'); // (nothing's been looked at: no list, or an empty one)
      const int same = (!o.here[k] && !o.there[k]) || none;
      CHECK(same, "%s of %s doesn't say what Drive's does", LV_LIST[k], d->root);
      if (!same && talk) printf("%s\n--- there:\n%s\n", a[k] ? a[k] : "(none)", b[k] ? b[k] : "(none)");
      ok &= same;
    }
    CHECK(!o.nnum, "%d numbers are there twice", o.nnum);
    lv_fold_free(&o);
  } else CHECK(ok = 0, "the lists can't be put together");
  for (int k = 0; k < LV_LISTS; k++) { free(a[k]); free(b[k]); }
  return ok;
}
static int roots; // (1: two devices may have begun with a vault's folder each at the same moment: the older one is the vault's, on both)
static int same_both(const Dev *d) { // (what's on the card is what's in Drive, nothing's there twice: how many files, the lists aside)
  Tree t = {.t = strdup(ask("tree?in=%s", in))};
  int there = 0;
  for (char *l = t.t; *l; l = strchr(l, '\n') + 1) { char p[900]; sscanf(l, "%*s %*s %899[^\n]", p); there += a_list(p) < 0; }
  const int here = walk_all(d, "", in_tree, &t);
  CHECK(here == there, "%d files on the card of %s, %d in Drive", here, d->root, there);
  if (here != there) for (char *l = t.t; *l; l = strchr(l, '\n') + 1) { char p[900]; sscanf(l, "%*s %*s %899[^\n]", p); if (a_list(p) < 0 && !is_file(d->root, p)) fprintf(stderr, "    %s isn't here\n", p); }
  free(t.t);
  same_lists(d);
  const char *s = ask("stats?in=%s", in);
  const int twice = stat_of(s, "twice");
  CHECK(!twice && !stat_of(s, "folderstwice") && (roots || stat_of(s, "roots") == 1), "%d files are there twice, %d folders, %d vaults", twice, stat_of(s, "folderstwice"), stat_of(s, "roots"));
  if (twice) { // (which: "md5 size id in folder path")
    char *all = strdup(ask("tree?in=%s&ids=1", in)), was[1000] = "";
    for (char *l = strtok(all, "\n"); l; l = strtok(NULL, "\n")) {
      const char *p = strstr(l, " in ");
      if (p && (p = strchr(p + 4, ' '))) { if (!strcasecmp(p, was[0] ? strchr(strstr(was, " in ") + 4, ' ') : "")) fprintf(stderr, "    %s\n    %s\n", was, l); snprintf(was, sizeof was, "%s", l); }
    }
    free(all);
  }
  return here;
}
static void some_files(const char *root, const char *pre, int n, unsigned of) {
  char r[200];
  for (int k = 0; k < n; k++) { snprintf(r, sizeof r, "%s%d/a file's no. %d \u2665.jpg", pre, k % 4, k); put_file(root, r, 300 + (size_t)k * 1777 % 90000, of + (unsigned)k, 100 + k + (int)(of % 9973) * 7); } // (a change shows by its size or its time)
}
static void card_empty(Dev *d) { shut(d); gone_dir(d->root); mkdir(d->root, 0777); }

// ---- what someone does with a vault ----
static const char *now_iso(void) { // (no two alike)
  static char t[40];
  static long long last;
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  long long ms = (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
  if (ms <= last) ms = last + 1;
  last = ms;
  const time_t s = (time_t)(ms / 1000);
  struct tm g;
  gmtime_r(&s, &g);
  snprintf(t, sizeof t, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", g.tm_year + 1900, g.tm_mon + 1, g.tm_mday, g.tm_hour, g.tm_min, g.tm_sec, (int)(ms % 1000));
  return t;
}
static void save_one(Dev *d, int g, size_t n, const char *cat) { // (a new item: its file's bytes are g's own, and its source says so)
  char src[40], name[40], at[40];
  const char *why = "";
  uint8_t th[700], *b = malloc(n);
  snprintf(src, sizeof src, "https://a.test/%d", g);
  snprintf(name, sizeof name, "one of \"ours\", %d", g);
  snprintf(at, sizeof at, "%s", now_iso());
  fill(b, n, (unsigned)g); fill(th, sizeof th, (unsigned)g + 1000000);
  const LvNew it = {.name = name, .category = cat, .kind = "image", .tags = "a_tag another", .source = src, .added = at, .quality = 5, .width = 800, .height = 600};
  CHECK(open_it(d) && lv_vault_add(&d->v, &it, b, n, "jpg", th, sizeof th, 300, 200, &why) == 0, "it can't be saved: %s", why);
  free(b);
}
static int of_g(const Dev *d, int g) { // (that one's place. -1: it isn't there)
  char src[40];
  snprintf(src, sizeof src, "https://a.test/%d", g);
  for (int i = 0; i < d->v.n; i++) if (!strcmp(d->v.items[i].source, src)) return i;
  return -1;
}
static int is_own(const Dev *d, int i, int g) { // (its file's bytes are g's own)
  size_t n = 0;
  uint8_t *b = d->v.items[i].path ? lv_read_all(d->v.items[i].path, key_of(d), &n) : NULL, *w = malloc(n + 1);
  fill(w, n, (unsigned)g);
  const int is = b && n && !memcmp(b, w, n);
  free(b); free(w);
  return is;
}
static void has_own(Dev *d, int g) {
  const int i = open_it(d) ? of_g(d, g) : -1;
  CHECK(i >= 0, "%s doesn't have number %d", d->root, g);
  if (i < 0) return;
  size_t n = 0;
  uint8_t th[700], *t = lv_thumb_bytes(&d->v, &d->v.items[i], &n);
  fill(th, sizeof th, (unsigned)g + 1000000);
  CHECK(is_own(d, i, g), "%s: number %d (%s) hasn't its own file (%s)", d->root, g, d->v.items[i].id, d->v.items[i].path ? d->v.items[i].path : "none");
  CHECK(t && n == sizeof th && !memcmp(t, th, n), "%s: number %d (%s) hasn't its own thumbnail", d->root, g, d->v.items[i].id);
  free(t);
}
static void set_it(Dev *d, int g, const char *column, const char *value) { if (talk) printf("     (number %d: %s = %s)\n", g, column, value); turn(d); CHECK(open_it(d) && of_g(d, g) >= 0 && lv_item_set(&d->v, of_g(d, g), column, value) == 0, "number %d can't be edited", g); }
static void let_go(Dev *d, int g) { turn(d); CHECK(open_it(d) && of_g(d, g) >= 0 && lv_vault_delete(&d->v, of_g(d, g), 1) == 0, "number %d can't be deleted", g); }
static void see_it(Dev *d, int g) { CHECK(open_it(d) && of_g(d, g) >= 0, "number %d isn't there", g); if (of_g(d, g) >= 0) lv_viewed(&d->v, &d->v.items[of_g(d, g)], now_iso()); }
static long long seen_it(Dev *d, int g) { return open_it(d) && of_g(d, g) >= 0 ? lv_views_of(&d->v, &d->v.items[of_g(d, g)]) : -1; }

// ---- the parts ----
static void quiet(void) { ask("stats"); } // (counted from here on)
static char *there_now(void) { return strdup(ask("tree?in=%s", in)); }
static const char *id_there(const char *path, int which) { // (that file's id there; of several with one path the which-th, from 0, by their ids. "": there's none. path ending in /: a folder's)
  static char id[4][40];
  static int at;
  char *o = id[at++ % 4], ids[8][40];
  const size_t n = strlen(path);
  const int dir = path[n - 1] == '/';
  int k = 0;
  for (const char *l = dir ? ask("folders") : ask("tree?in=%s&ids=1", in); l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
    char i[40], up[40];
    int j = 0;
    if (dir) { if (sscanf(l, "%39s %39s %n", i, up, &j) < 2 || !j || strncmp(l + j, path, n - 1) || l[j + (int)n - 1] != '\n') continue; }
    else if (sscanf(l, "%*s %*s %39s in %39s %n", i, up, &j) < 2 || !j || strncmp(l + j, path, n) || l[j + (int)n] != '\n') continue;
    if (k < 8) strcpy(ids[k++], i);
  }
  for (int a = 0; a < k; a++) for (int b = a + 1; b < k; b++) if (strcmp(ids[b], ids[a]) < 0) { char t[40]; strcpy(t, ids[a]); strcpy(ids[a], ids[b]); strcpy(ids[b], t); }
  strcpy(o, which < k ? ids[which] : "");
  return o;
}
static int same_there(char *was) { char *now = there_now(); const int same = !strcmp(was, now); free(was); free(now); return same; }
static void make_vault(Dev *d, const char *password) { // (an empty one)
  char p[300];
  shut(d); gone_dir(d->root);
  d->has_key = password != NULL;
  if (password) lv_derive(password, d->key);
  path_in(d, "_app/key.check", p, sizeof p);
  folders_of(p);
  if (password) CHECK(lv_write_all(p, d->key, "lewd vault: the password is right", 33) == 0, "written");
  path_in(d, "index.csv", p, sizeof p);
  static const char head[] = "\xef\xbb\xbfid,uid,file,original_name,category,kind,nsfw,quality,added,width,height,duration,preview_id,thumb,thumbhash,stream_id,thumb_size,collection,collection_cover,tags,source\r\n";
  CHECK(lv_write_all(p, key_of(d), head, sizeof head - 1) == 0, "written");
  CHECK(open_it(d), "it doesn't open");
}
static void p_basics(void) {
  Dev *a = &dev[0], *b = &dev[1];
  char *s;
  test = "the first time"; // (all that's in Drive comes: small, big, empty, in folders, with odd names)
  sync_it(a);
  int n = same_both(a);
  CHECK(n == 61, "%d files", n);
  did(0, n, 0, 0, 0);
  says("Done: 8 new here");
  CHECK(open_it(a) && a->v.n == 8 && a->v.items[0].path && lv_views_of(&a->v, &a->v.items[0]) > 0, "%d items", a->v.n);

  test = "nothing new";
  for (int open = 0; open < 2; open++) {
    if (open) open_it(a); else shut(a);
    ask("page?n=1000");
    quiet();
    sync_it(a);
    did(0, 0, 0, 0, 0);
    says("Already in step with Google Drive");
    s = ask("stats");
    CHECK(!stat_of(s, "get") && !stat_of(s, "put") && !stat_of(s, "ids") && stat_of(s, "asked") <= 4, "asked for more than the list:\n%s", s);
  }
  ask("page?n=7");

  test = "new here"; // (in folders Drive doesn't have; one's big, one empty; and five that the app saved)
  some_files(VITA, "New ones/more \"quoted\" ", 30, 500);
  put_file(VITA, "big one.mp4", 600000, 77, 50);
  put_file(VITA, "nothing in it.txt", 0, 0, 50);
  for (int g = 1; g <= 5; g++) save_one(a, g, g == 5 ? 700000 : 5000 + 1000 * (size_t)g, g % 2 ? "Photos" : "Clips");
  sync_it(a);
  did(42, 0, 0, 0, 0);
  s = ask("stats");
  CHECK(stat_of(s, "ids") == 1 && stat_of(s, "folder") == 5 && stat_of(s, "start") == 3, "more was asked than it takes:\n%s", s);
  n = same_both(a);

  test = "another device";
  sync_it(b);
  did(0, n, 0, 0, 0);
  CHECK(same_both(b) == n, "not all of it");
  for (int g = 1; g <= 5; g++) has_own(b, g);

  test = "deleted on one side";
  remove(VITA "/New ones/more \"quoted\" 1/a file's no. 1 \u2665.jpg"); remove(VITA "/big one.mp4");
  ask("trash?name=nothing%%20in%%20it.txt");
  let_go(a, 3);
  sync_it(a);
  did(0, 0, 1, 4, 0);
  CHECK(same_both(a) == n - 5, "not five fewer");
  sync_it(b);
  did(0, 0, 5, 0, 0);
  CHECK(same_both(b) == n - 5, "not five fewer there");
  CHECK(open_it(b) && of_g(b, 3) < 0, "it's still listed");
  n -= 5;

  test = "both use it"; // (the same number for two new ones, two details of one item, both looked at it, one deleted what the other edited)
  save_one(a, 11, 4000, "Photos"); save_one(b, 12, 6000, "Photos"); save_one(b, 13, 300000, "Clips");
  set_it(a, 1, "tags", "ours is_new"); set_it(b, 1, "quality", "9");
  see_it(a, 1); see_it(b, 1); see_it(b, 1); see_it(b, 2);
  let_go(b, 4); set_it(a, 4, "tags", "too late");
  sync_it(b);
  did(4, 0, 0, 2, 0);
  a->uses = 1;
  sync_it(a);
  a->uses = 0;
  sync_it(b); sync_it(a);
  for (int k = 0; k < 2; k++) {
    Dev *d = k ? b : a;
    CHECK(same_both(d) == n + 4, "%s: not all of it", d->root);
    for (int g = 11; g <= 13; g++) has_own(d, g);
    CHECK(d->v.n == 14, "%s: %d items", d->root, d->v.n);
    const LvItem *it = &d->v.items[of_g(d, 1)];
    CHECK(!strcmp(it->tags, "ours is_new") && it->quality == 9, "%s: %s, %d", d->root, it->tags, it->quality);
    CHECK(seen_it(d, 1) == 3 && seen_it(d, 2) == 1 && of_g(d, 4) < 0, "%s: looked at %lld and %lld times", d->root, seen_it(d, 1), seen_it(d, 2));
  }
  shut(b);

  test = "changed on both sides"; // (no item's: Drive's comes beside ours)
  put_file(VITA, "notes.txt", 900, 5, 100);
  sync_it(a);
  put_file(VITA, "notes.txt", 950, 6, 10);
  tell("from the PC", 11, "set?name=notes.txt");
  sync_it(a);
  did(1, 0, 0, 0, 1);
  s = slurp(VITA, "notes (from Drive).txt", NULL);
  CHECK(s && !strcmp(s, "from the PC"), "Drive's copy isn't beside it");
  free(s);
  same_both(a);
  remove(VITA "/notes (from Drive).txt");
  test = "gone there, changed here";
  ask("trash?name=notes.txt");
  put_file(VITA, "notes.txt", 990, 7, 5);
  sync_it(a);
  did(1, 0, 0, 0, 0);
  same_both(a);

  test = "a new name"; // (nothing goes again for it, on either side)
  quiet();
  CHECK(rename(VITA "/Videos/a big one.mp4", VITA "/Videos/its new name.mp4") == 0 && rename(VITA "/notes.txt", VITA "/New ones/notes.txt") == 0, "renamed");
  sync_it(a);
  did(0, 0, 0, 0, 0);
  s = ask("stats");
  CHECK(!stat_of(s, "put") && !stat_of(s, "start") && !stat_of(s, "trash") && stat_of(s, "move") == 2, "it went again:\n%s", s);
  same_both(a);
  ask("rename?name=Videos/its%%20new%%20name.mp4&to=Pictures/another.mp4");
  sync_it(a);
  did(0, 0, 0, 0, 0);
  s = ask("stats");
  CHECK(!stat_of(s, "get") && is_file(VITA, "Pictures/another.mp4") && !is_file(VITA, "Videos/its new name.mp4"), "it came again:\n%s", s);
  same_both(a);

  test = "another category"; // (the item's file keeps its place)
  set_it(a, 1, "category", "Elsewhere");
  sync_it(a); sync_it(b);
  did(0, 1, 0, 0, 0); // (notes.txt; the new names are only that)
  has_own(b, 1);
  CHECK(!strcmp(b->v.items[of_g(b, 1)].category, "Elsewhere"), "it's in %s", b->v.items[of_g(b, 1)].category);
  same_both(a); same_both(b);

  test = "another clock"; // (every file's an hour older or younger now: nothing goes for it)
  shut(a);
  { char c[300]; snprintf(c, sizeof c, "find '%s' -type f -exec touch -m -d '2026-12-01 10:00:00' {} +", VITA); CHECK(system(c) == 0, "touched"); }
  sync_it(a); // (all read through, once)
  did(0, 0, 0, 0, 0);
  { char c[300]; snprintf(c, sizeof c, "find '%s' -type f -exec touch -m -d '2026-12-01 11:00:00' {} +", VITA); CHECK(system(c) == 0, "touched"); }
  quiet();
  sync_it(a);
  did(0, 0, 0, 0, 0);
  s = ask("stats");
  CHECK(!stat_of(s, "put") && !stat_of(s, "get"), "it went again:\n%s", s);
}

// What goes wrong with Google and the Wi-Fi: it all gets there just the same, and only once
static void p_wrong(void) {
  Dev *a = &dev[0], *b = &dev[1];
  char t[120], *s;
  test = "before it goes wrong";
  sync_it(a);
  shut(a);
  static const char *const wrong[] = {"429", "rate", "500", "drop", "lost", "401"};
  static const char *const on[] = {"list", "ids", "folder", "put", "get", "trash", "start", "piece", "about", "move", "token"};
  for (int w = 0; w < (int)(sizeof wrong / sizeof *wrong); w++) {
    snprintf(t, sizeof t, "going wrong: %s", wrong[w]);
    test = t;
    char pre[60];
    for (int k = 0; k < (int)(sizeof on / sizeof *on); k++) if (strcmp(on[k], "token") || strcmp(wrong[w], "401")) ask("fault?on=%s&what=%s&n=1&after=%d", on[k], wrong[w], k > 2 && k < 6 ? 1 : 0);
    snprintf(pre, sizeof pre, "Wrong %d/f", w);
    some_files(VITA, pre, 12, 2000 + 100 * (unsigned)w);
    put_file(VITA, "wrong.mp4", 1300000 + (size_t)w, 90 + (unsigned)w, 30 + w);
    save_one(a, 20 + w, 9000, "Photos");
    if (w) { snprintf(pre, sizeof pre, VITA "/Wrong %d", w - 1); gone_dir(pre); let_go(a, 20 + w - 1); }
    token[0] = 0;
    sync_it(a);
    did(15, 0, 0, w ? 14 : 0, 0);
    same_both(a);
    ask("calm");
  }
  test = "an upload in pieces going wrong"; // (what's there of it stays: only the rest goes again)
  static const char *const piece[] = {"part", "gone", "broken", "lost", "500", "drop", "429"};
  for (int w = 0; w < 7; w++) {
    snprintf(t, sizeof t, "an upload's second piece: %s", piece[w]);
    test = t;
    put_file(VITA, "wrong.mp4", 1700000 + (size_t)w, 190 + (unsigned)w, 30 + w);
    ask("fault?on=piece&what=%s&n=1&after=1", piece[w]);
    quiet();
    sync_it(a);
    did(1, 0, 0, 0, 0);
    s = ask("stats");
    const int most = w == 0 ? 5 : w == 1 ? 6 : w == 2 ? 8 : w == 3 ? 4 : 5; // (four pieces, and what was in vain)
    CHECK(stat_of(s, "piece") <= most, "%d pieces, %d at most:\n%s", stat_of(s, "piece"), most, s);
    same_both(a);
    ask("calm");
  }
  test = "a small one that gets there broken";
  ask("fault?on=put&what=broken&n=2");
  some_files(VITA, "Broken/b", 5, 4000);
  sync_it(a);
  did(5, 0, 0, 0, 0);
  same_both(a);
  ask("calm");

  test = "downloads going wrong"; // (all of it on an empty card, a big one cut off half way more than once)
  put_file(VITA, "big two.mp4", 900000, 99, 40);
  sync_it(a);
  const int n = same_both(a);
  quiet();
  ask("fault?on=get&what=rate&n=2&after=5"); ask("fault?on=get&what=cut&n=5&after=9"); ask("fault?on=get&what=500&n=2&after=9"); ask("fault?on=get&what=drop&n=2&after=9"); ask("fault?on=get&what=401&n=1&after=4");
  ask("fault?on=get&what=broken&n=3&after=4");
  sync_it(b);
  did(0, n, 0, 0, 0);
  CHECK(same_both(b) == n, "not all of it");
  ask("calm");
  test = "a big download cut off"; // (it goes on from there)
  put_file(VITA, "big three.mp4", 900000, 98, 40);
  sync_it(a);
  quiet();
  ask("fault?on=get&what=cut&n=2");
  sync_it(b);
  did(0, 1, 0, 0, 0);
  s = ask("stats");
  CHECK(stat_of(s, "bytes") < 1000000 && stat_of(s, "get") == 3, "it wasn't picked up where it broke off: %d bytes in %d goes", stat_of(s, "bytes"), stat_of(s, "get"));
  ask("calm");
  test = "one that Drive takes for harmful"; // (it's the vault's own: it comes all the same)
  put_file(VITA, "harmful.jpg", 9000, 97, 40);
  sync_it(a);
  ask("keep?name=harmful.jpg");
  sync_it(b);
  did(0, 1, 0, 0, 0);
  same_both(b);
  ask("calm");
  test = "one that Drive doesn't give out"; // (all else comes, and it's said)
  some_files(VITA, "Kept back/b", 3, 4100);
  sync_it(a);
  ask("page?n=1000"); ask("keep?name=a%%20file's%%20no.%%201%%20%%e2%%99%%a5.jpg&never=1");
  for (int k = 0; k < 2; k++) {
    CHECK(sync_with(b, 0) && drive.down == 2 - 2 * k && drive.failed == 1, "%d came, %d didn't: %s", drive.down, drive.failed, drive.message);
    says("1 file didn't go through: Drive doesn't give this file out");
    DriveFail f[DRIVE_FAILS];
    CHECK(drive_fails(f) == 1 && strstr(f[0].path, "Kept back/"), "which one isn't said");
  }
  ask("calm");
  sync_it(b);
  did(0, 1, 0, 0, 0);
  same_both(b);
  ask("page?n=7");

  test = "no Wi-Fi for two minutes"; // (it's waited for, wherever it goes)
  const int each = getenv("LV_ALL") != NULL;
  for (int k = 1, over = 0; !over && k < 400 && !bad; k += each ? 1 : k < 12 ? 2 : 9) {
    snprintf(t, sizeof t, "no Wi-Fi from request %d on, for two minutes", k);
    test = t;
    some_files(VITA, "Wi-Fi/w", 4, 6000 + (unsigned)k * 10);
    put_file(VITA, "Wi-Fi.mp4", 1300000, 6001 + (unsigned)k * 10, 5 + k * 7);
    ask_n = 0; wifi_at = k; wifi_ms = 120000;
    sync_it(a);
    over = ask_n < k;
    wifi_at = 0; wifi_back = 0;
    CHECK(drive.up == 5 && !drive.there && !drive.here && !drive.conflicts, "up %d, deleted %d and %d", drive.up, drive.here, drive.there);
  }
  same_both(a);
  test = "no Wi-Fi for hours"; // (it comes to its end; the next one goes on)
  for (int k = 1; k < 60 && !bad; k += each ? 1 : 12) {
    snprintf(t, sizeof t, "no Wi-Fi from request %d on, for hours", k);
    test = t;
    some_files(VITA, "Wi-Fi/w", 4, 7000 + (unsigned)k * 10);
    ask_n = 0; wifi_at = k; wifi_ms = 20 * 3600000;
    const int64_t at = extra;
    const int ok = sync_with(a, 0), over = ask_n < k;
    CHECK(over ? ok : !ok && (double)(extra - at) / 1e6 < 800, "it took %.0f s to give up: %s", (double)(extra - at) / 1e6, drive.message);
    wifi_at = 0; wifi_back = 0;
    extra += 2000000;
    sync_it(a);
    CHECK(!drive.there && !drive.here && !drive.conflicts, "deleted %d and %d", drive.here, drive.there);
    if (over) break;
  }
  same_both(a);

  test = "stopped"; // (part way, then done the next time)
  ask("slow?ms=60");
  some_files(VITA, "Stopped/s", 40, 7000);
  begin(a, 0);
  while (drive.state == DRV_SYNCING && drive.done < 8) usleep(1000);
  drive_cancel();
  uint64_t t0 = sceKernelGetProcessTimeWide() - (uint64_t)extra;
  const int ok = sync_ends();
  double ms = (double)(sceKernelGetProcessTimeWide() - (uint64_t)extra - t0) / 1e3;
  CHECK(ms < 400, "it took %.0f ms to stop", ms);
  CHECK(!ok && !strcmp(drive.message, "Sync stopped"), "%s", drive.message);
  sync_it(a);
  CHECK(drive.up < 40 && drive.up > 0 && !drive.conflicts, "%d up, %d conflicts", drive.up, drive.conflicts);
  same_both(a);

  test = "several at once"; // (a round trip each: 40 up, and 40 down, in less than half of 40 round trips, the lists and all)
  ask("page?n=1000");
  sync_it(b);
  const double none = sync_it(a);
  some_files(VITA, "Many/m", 40, 8000);
  quiet();
  const double up = sync_it(a);
  s = ask("stats");
  CHECK(stat_of(s, "most") >= 3 && stat_of(s, "most") <= 4, "%d at once", stat_of(s, "most"));
  CHECK(up - none < 1.2, "%.2f s for 40 files up", up - none);
  const double down = sync_it(b);
  CHECK(drive.down >= 40 && !drive.up && !drive.conflicts, "%d down", drive.down);
  CHECK(down - none < 1.2, "%.2f s for 40 files down", down - none);
  if (talk) printf("60 ms away: nothing new in %.2f s, 40 small files up in %.2f s more, down in %.2f\n", none, up - none, down - none);
  ask("slow?ms=0");
  same_both(a); same_both(b);
  ask("page?n=7");

  test = "Drive is full";
  ask("fault?on=put&what=full&n=99");
  some_files(VITA, "Full/u", 6, 9000);
  put_file(b->root, "Notes/from the other.txt", 500, 3, 9);
  CHECK(!sync_with(a, 0) && !strcmp(drive.message, FULL), "%s", drive.message);
  CHECK(!drive.up && !drive.here && !drive.there, "up %d, deleted %d and %d", drive.up, drive.here, drive.there);
  ask("calm");
  sync_it(a);
  did(6, 0, 0, 0, 0);
  same_both(a);

  test = "too fast"; // (one at a time then, after a rest)
  ask("fault?on=put&what=429&n=3&after=2");
  some_files(VITA, "Fast/u", 12, 9100);
  sync_it(a);
  did(12, 0, 0, 0, 0);
  ask("calm");
  test = "turned down all the time"; // (it gives up)
  ask("fault?on=all&what=500&n=99999&after=9");
  some_files(VITA, "Fast/v", 12, 9200);
  CHECK(!sync_with(a, 0) || drive.failed, "%s", drive.message);
  CHECK(!drive.here && !drive.there, "deleted %d and %d", drive.here, drive.there);
  ask("calm");
  sync_it(a);
  same_both(a);

  test = "signed out by Google";
  token[0] = 0;
  ask("google?signin=0");
  CHECK(!sync_with(a, 0) && !strcmp(drive.message, SIGNED_OUT) && !drive_signed_in(), "%s", drive.message);
  snprintf(acct.refresh, sizeof acct.refresh, "rt-1");
  test = "a key that Google doesn't know any more";
  ask("google?key=0&signin=1");
  CHECK(!sync_with(a, 0) && !strcmp(drive.message, NO_KEY) && drive_signed_in(), "%s", drive.message);
  test = "the Drive API isn't on";
  ask("google?key=1&api=0");
  CHECK(!sync_with(a, 0) && !strcmp(drive.message, NOT_ON), "%s", drive.message);
  ask("google?api=1");
  sync_it(a);
}
// Untraceable vaults: nothing in Drive can be read without the password, and a Vita can fetch one before it's typed
static void p_locked(void) {
  Dev *a = &dev[0], *b = &dev[1], *c = &dev[2];
  char *s;
  vaults_are(1);
  test = "an Untraceable vault's first time";
  make_vault(a, "one password");
  for (int g = 1; g <= 6; g++) save_one(a, g, g == 6 ? 900000 : 3000, "Photos");
  see_it(a, 2);
  sync_it(a);
  int n = same_both(a);
  CHECK(n == 13, "%d files", n);
  s = there_now();
  for (char *l = s; *l; l = strchr(l, '\n') + 1) {
    char p[300], u[900];
    size_t k = 0;
    sscanf(l, "%*s %*s %299[^\n]", p);
    for (const char *x = p; *x; x++) k += (size_t)snprintf(u + k, sizeof u - k, "%%%02x", (unsigned char)*x);
    ask("file?name=%s&in=%s", u, in);
    CHECK(asked_n > 16 && !memcmp(asked, "LVX1", 4), "%s can be read there", p);
  }
  free(s);

  test = "fetched without its password";
  sync_with(b, 0);
  did(0, n + 3, 0, 0, 0); // (the index, the counts and the state with it)
  CHECK(drive.state == DRV_DONE, "%s", drive.message);
  CHECK(!sync_with(b, 0), "it's synced without its password");
  says("open it first");
  b->has_key = 1; lv_derive("one password", b->key);
  sync_it(b);
  did(0, 0, 0, 0, 0);
  same_both(b);
  for (int g = 1; g <= 6; g++) has_own(b, g);

  test = "fetched, cut off"; // (not opened half: the index is the last to come)
  for (int k = 0; k < 6; k++) {
    card_empty(c);
    c->has_key = 0;
    ask_n = 0; wifi_at = 5 + k * 3; wifi_ms = 20 * 3600000;
    const int ok = sync_with(c, 0), had = drive.down;
    wifi_at = 0; wifi_back = 0;
    CHECK(!ok && !is_file(c->root, "index.csv"), "%d down: %s", had, drive.message);
    CHECK(sync_with(c, 0) && drive.down == n + 3 - had, "%d down after %d: %s", drive.down, had, drive.message);
    c->has_key = 1; memcpy(c->key, b->key, 32);
    sync_it(c);
    did(0, 0, 0, 0, 0);
  }

  test = "both use an Untraceable one";
  save_one(a, 21, 4000, "Photos"); save_one(b, 22, 5000, "Clips"); let_go(a, 1); set_it(b, 2, "tags", "secret");
  sync_it(a); sync_it(b); sync_it(a);
  for (int k = 0; k < 2; k++) { Dev *d = k ? b : a; same_both(d); has_own(d, 21); has_own(d, 22); CHECK(of_g(d, 1) < 0 && !strcmp(d->v.items[of_g(d, 2)].tags, "secret"), "%s isn't in step", d->root); }

  test = "another password";
  make_vault(c, "another password");
  save_one(c, 31, 3000, "Photos");
  s = there_now();
  CHECK(!sync_with(c, DRIVE_MAKE), "it's synced");
  says("made with another password");
  CHECK(same_there(s), "Drive isn't as it was");
  has_own(c, 31);
  CHECK(c->v.n == 1 && !is_file(c->root, "_app/key.check.old"), "%d items", c->v.n);

  test = "a vault that can be read into an Untraceable one";
  make_vault(c, NULL);
  save_one(c, 32, 3000, "Photos");
  s = there_now();
  CHECK(!sync_with(c, DRIVE_MAKE), "it's synced");
  says("is Untraceable, this one isn't");
  CHECK(same_there(s), "Drive isn't as it was");
  has_own(c, 32);

  test = "an Untraceable one into one that can be read";
  vaults_are(0);
  s = there_now();
  CHECK(!sync_with(a, DRIVE_MAKE), "it's synced");
  says("isn't Untraceable, this one is");
  CHECK(same_there(s), "Drive isn't as it was");
  for (int k = 0; k < 4; k++) { shut(&dev[k]); dev[k].has_key = 0; }
}

static int apart(Dev *d, int at) { // (its sync in a process of its own: the pid. at: the power goes there, 0: it doesn't)
  CHECK(!d->open || flush_it(d) == 0, "a list isn't written");
  drive_ended();
  fflush(stdout); fflush(stderr);
  const pid_t p = fork();
  if (p) return p;
  lv_net_reset();
  asker = NULL;
  bad = 0;
  dead_n = 0; dead_at = at;
  sync_with(d, DRIVE_MAKE | DRIVE_SURE);
  dead_at = 0;
  _exit(bad != 0);
}
static void its_end(Dev *d, pid_t p) { // (and what it did is on the card, not here)
  int st = 0;
  waitpid(p, &st, 0);
  CHECK(WIFEXITED(st) && (WEXITSTATUS(st) == 77 || !WEXITSTATUS(st)), "a sync by itself ended with %d", st);
  if (d->open) { lv_vault_free(&d->v); d->open = 0; free(d->places); d->places = NULL; }
}
// What a sync has to make sense of, or to ask about
static void p_sense(void) {
  Dev *a = &dev[0], *b = &dev[1], *c = &dev[2];
  char *s;
  test = "before it";
  sync_it(a);
  for (int g = 1; g <= 40; g++) save_one(a, g, 2000 + 10 * (size_t)g, g % 3 ? "Photos" : "Clips");
  sync_it(a); sync_it(b);
  int n = same_both(b);

  test = "there's nothing there yet";
  s = there_now();
  ask("rename?name=&to=Another%%20name");
  CHECK(!sync_with(c, 0) && !drive.down, "%s", drive.message);
  says("There's no \xe2\x80\x9cLewd Vault\xe2\x80\x9d folder in your Drive yet");
  test = "its folder has another name there"; // (the one it was is the one it is)
  save_one(a, 41, 2000, "Photos");
  sync_it(a);
  did(2, 0, 0, 0, 0);
  ask("rename?name=Another%%20name&to=Lewd%%20Vault");
  sync_it(b);
  did(0, 2, 0, 0, 0);
  n = same_both(b);
  free(s);

  test = "a second folder of that name"; // (someone made it, or a device in the same moment: the older one is the vault's)
  ask("folder?name=Lewd%%20Vault");
  save_one(b, 42, 2000, "Photos");
  sync_it(b); sync_it(a); sync_it(c);
  did(0, n + 2, 0, 0, 0);
  s = ask("stats");
  CHECK(stat_of(s, "roots") == 2 && stat_of(s, "twice") == 0, "not the one there was:\n%s", s);
  ask("folder?name=Lewd%%20Vault&gone=1");
  n = same_both(a);
  card_empty(c);

  test = "a folder that's there twice"; // (what's in either is there)
  tell("beside the others", 17, "add?name=Pictures/in%%20the%%20other.txt&twin=1");
  sync_it(a);
  did(0, 1, 0, 0, 0);
  CHECK(is_file(VITA, "Pictures/in the other.txt"), "it didn't come");
  remove(VITA "/Pictures/in the other.txt");
  sync_it(a);
  did(0, 0, 0, 1, 0);
  ask("folder?name=Pictures&gone=1");

  test = "a folder that the list leaves out"; // (one page of a list may be older than the next: what's in the folder is there all the same)
  put_file(VITA, "Left out/one.txt", 900, 80, 0);
  sync_it(a);
  did(1, 0, 0, 0, 0);
  CHECK(id_there("Left out/", 0)[0], "it isn't there");
  ask("hide?id=%s", id_there("Left out/", 0));
  sync_it(b);
  did(0, 1, 0, 0, 0);
  put_file(b->root, "Left out/two.txt", 900, 81, 0);
  sync_it(b);
  did(1, 0, 0, 0, 0);
  CHECK(!id_there("Left out/", 1)[0], "it's there twice");
  sync_it(a);
  did(0, 1, 0, 0, 0);
  ask("calm");
  sync_it(b); sync_it(a);
  did(0, 0, 0, 0, 0);
  same_both(a); same_both(b);
  test = "two files with one path, and the list tells of one"; // (sent by two devices at once: neither's is gone over)
  for (int k = 0; k < 2; k++) {
    char rel[60], beside[80], at[100];
    snprintf(rel, sizeof rel, "Left out/of two %d.txt", k); snprintf(beside, sizeof beside, "Left out/of two %d (from Drive).txt", k); snprintf(at, sizeof at, "Left%%20out/of%%20two%%20%d.txt", k);
    tell("the PC's own", 12, "add?name=%s", at);
    ask("hide?id=%s", id_there(rel, 0));
    put_file(VITA, rel, 900, 82 + (unsigned)k, 0);
    sync_it(a); // (it doesn't know of the other one, nor does its sync)
    did(1, 0, 0, 0, 0);
    ask("calm");
    CHECK(id_there(rel, 1)[0], "there's only one");
    ask("hide?id=%s", id_there(rel, k)); // (its own one isn't told of; or the other one isn't)
    sync_it(a);
    ask("calm");
    sync_it(a); sync_it(b); sync_it(a);
    did(0, 0, 0, 0, 0);
    char p[400];
    size_t n1, n2;
    path_in(a, rel, p, sizeof p);
    char *one = slurp(VITA, rel, &n1), *two = slurp(VITA, beside, &n2);
    CHECK(one && two && ((n1 == 900 && n2 == 12) || (n1 == 12 && n2 == 900)), "%d: %s", k, one && two ? "not both of them" : "one's gone");
    free(one); free(two);
    same_both(a); same_both(b);
  }
  gone_dir(VITA "/Left out");
  sync_it(a); sync_it(b);
  n = same_both(b);

  test = "someone emptied the folder"; // (nothing goes here for it; it's filled anew when that's asked for)
  ask("empty");
  CHECK(!sync_with(b, 0), "%s", drive.message);
  says("There's no vault in that folder");
  CHECK(walk_all(b, "", NULL, NULL) == n && open_it(b) && b->v.n == 50, "something went");
  sync_it(a);
  did(n, 0, 0, 0, 0);
  CHECK(same_both(a) == n, "not all of it");
  sync_it(b);
  did(0, 0, 0, 0, 0);
  same_both(b);

  test = "most of it was deleted here"; // (it's asked first)
  for (int g = 1; g <= 35; g++) let_go(a, g);
  s = there_now();
  CHECK(!sync_with(a, 0) && drive.ask == 2, "%s (%d)", drive.message, drive.ask);
  says("35 of the 50 items in your Google Drive would be deleted there");
  CHECK(same_there(s), "Drive isn't as it was");
  CHECK(sync_with(a, DRIVE_SURE) && !drive.ask && !drive.failed, "%s", drive.message);
  did(0, 0, 0, 70, 0);
  n = same_both(a);
  test = "and for the other device";
  CHECK(!sync_with(b, 0) && drive.ask == 1, "%s (%d)", drive.message, drive.ask);
  says("35 of this vault's 50 items would be deleted here");
  CHECK(open_it(b) && b->v.n == 50 && walk_all(b, "", NULL, NULL) == n + 70, "something went");
  CHECK(sync_with(b, DRIVE_SURE) && !drive.ask, "%s", drive.message);
  did(0, 0, 70, 0, 0);
  CHECK(same_both(b) == n && is_file(b->root, "_trash"), "not as there");

  test = "most of the files were deleted there"; // (without the lists knowing)
  some_files(VITA, "Heap/h", 200, 300);
  sync_it(a); sync_it(b);
  n = same_both(b);
  ask("empty?pre=Heap/");
  CHECK(!sync_with(b, 0) && drive.ask == 1, "%s (%d)", drive.message, drive.ask);
  says("would be deleted here");
  CHECK(walk_all(b, "", NULL, NULL) == n, "something went");
  CHECK(sync_with(b, DRIVE_SURE), "%s", drive.message);
  did(0, 0, 200, 0, 0);
  sync_with(a, DRIVE_SURE);
  n = same_both(a);

  test = "no room on the card"; // (what's small comes; the next sync brings the rest)
  put_file(b->root, "Room/big.mp4", 3000000, 50, 10); put_file(b->root, "Room/small.jpg", 3000, 51, 10);
  save_one(b, 51, 2000, "Photos"); save_one(b, 52, 2500000, "Photos");
  sync_it(b);
  card_room = 32 * 1024 * 1024 + 1000000; // (32 MB of it stay free)
  CHECK(sync_with(a, 0), "%s", drive.message);
  says("2 files (6 MB) didn't fit on the memory card. All else is in step");
  CHECK(is_file(VITA, "Room/small.jpg") && !is_file(VITA, "Room/big.mp4"), "not what fits");
  has_own(a, 51);
  CHECK(of_g(a, 52) >= 0 && !a->v.items[of_g(a, 52)].path, "it isn't listed");
  CHECK(sync_with(a, 0), "%s", drive.message);
  did(0, 0, 0, 0, 0);
  card_room = -1;
  sync_it(a);
  did(0, 2, 0, 0, 0);
  has_own(a, 52);
  same_both(a);

  test = "where the videos were left"; // (each where it was last)
  open_it(a); open_it(b);
  free(a->places); free(b->places);
  a->places = strdup("{\"item-1\":{\"t\":10,\"at\":500},\"item-2\":{\"t\":77,\"at\":900}}");
  b->places = strdup("{\"item-1\":{\"t\":25,\"at\":800},\"item-3\":{\"t\":5,\"at\":100},\"item-2\":{\"t\":70,\"at\":600}}");
  a->brought = b->brought = 0;
  sync_it(a); sync_it(b); sync_it(a);
  CHECK(a->brought == 1 && b->brought == 1, "told %d and %d times", a->brought, b->brought);
  for (int k = 0; k < 2; k++) {
    const char *t = (k ? b : a)->places;
    CHECK(t && strstr(t, "\"item-1\":{\"t\":25,\"at\":800}") && strstr(t, "\"item-2\":{\"t\":77,\"at\":900}") && strstr(t, "\"item-3\":{\"t\":5,\"at\":100}"), "%d: %s", k, t ? t : "none");
  }
  same_both(a);
  test = "a video that was watched to its end"; // (it doesn't come back from Drive; one that was begun again since is a new one)
  place_it(a, "item-1", 6, 0, 0); place_it(b, "item-3", 6, 60, 2000);
  sync_it(a); sync_it(b); sync_it(a); sync_it(b);
  for (int k = 0; k < 2; k++) CHECK(!strstr((k ? b : a)->places, "item-1\"") && strstr((k ? b : a)->places, "\"item-3\":{\"t\":60,\"at\":2000}") && strstr((k ? b : a)->places, "item-2"), "%d: %s", k, (k ? b : a)->places);
  same_both(a);
  shut(b); // (and one that isn't open; each has let go of one, and begun another one)
  place_it(a, "item-2", 6, 0, 0); place_it(a, "item-4", 6, 44, 3000);
  {
    char p[300];
    path_in(b, "_app/kv/resume.json", p, sizeof p);
    static const char now[] = "{\"item-2\":{\"t\":70,\"at\":3100},\"item-5\":{\"t\":55,\"at\":3000}}";
    CHECK(lv_write_all(p, key_of(b), now, sizeof now - 1) == 0, "%s", p);
  }
  sync_it(a); sync_it(b); sync_it(a); sync_it(b);
  open_it(b);
  for (int k = 0; k < 2; k++) CHECK(strstr((k ? b : a)->places, "\"item-2\":{\"t\":70,\"at\":3100}") && !strstr((k ? b : a)->places, "item-3") && strstr((k ? b : a)->places, "item-4\":{\"t\":44") && strstr((k ? b : a)->places, "item-5\":{\"t\":55"), "%d: %s", k, (k ? b : a)->places);
  same_both(a);

  test = "a file that's open"; // (it's not taken away while it plays, nor written over)
  const int i52 = open_it(b) ? of_g(b, 52) : -1;
  snprintf(b->plays, sizeof b->plays, "%s", i52 >= 0 ? b->v.items[i52].path : "none");
  let_go(a, 52);
  sync_it(a);
  sync_with(b, 0);
  CHECK(access(b->plays, F_OK) == 0, "it went while it played");
  b->plays[0] = 0;
  sync_it(b);
  CHECK(open_it(b) && of_g(b, 52) < 0, "it's still here");
  same_both(b);

  test = "two folders with the vault's name"; // (the list didn't tell of the first one yet as this device looked for it)
  {
    Dev *c = &dev[2];
    char *one = strdup(id_there("Lewd Vault/", 0));
    make_vault(c, NULL);
    save_one(c, 77, 900, "Photos");
    flush_it(c);
    ask("hide?id=%s", one);
    its_end(c, apart(c, 60)); // (and the power goes)
    ask("calm");
    CHECK(id_there("Lewd Vault/", 1)[0], "it made none");
    sync_it(c); sync_it(c);
    CHECK(!id_there("Lewd Vault/", 1)[0] && !strcmp(id_there("Lewd Vault/", 0), one), "there are two still, or the wrong one went");
    same_both(c);
    has_own(c, 77);
    // (and again after a whole sync with its own one)
    make_vault(c, NULL);
    save_one(c, 78, 900, "Photos");
    flush_it(c);
    ask("hide?id=%s", one);
    sync_it(c);
    ask("calm");
    CHECK(id_there("Lewd Vault/", 1)[0], "it made none");
    sync_it(c); sync_it(c);
    CHECK(!id_there("Lewd Vault/", 1)[0] && !strcmp(id_there("Lewd Vault/", 0), one), "there are two still, or the wrong one went");
    same_both(c);
    has_own(c, 78);
    shut(c);
    free(one);
    sync_it(a); sync_it(b);
  }
  same_both(b);

  test = "a file that's just been deleted, and the list tells of it still"; // (it doesn't come again. Fetched out of Drive's trash, it does)
  put_file(VITA, "Notes/short.txt", 700, 95, 0);
  sync_it(a); sync_it(b); sync_it(a);
  char *const it = strdup(id_there("Notes/short.txt", 0));
  remove(VITA "/Notes/short.txt");
  waits = 10;
  ask("lag?ms=700");
  sync_it(a);
  did(0, 0, 0, 1, 0);
  sync_it(a);
  did(0, 0, 0, 0, 0);
  CHECK(!is_file(VITA, "Notes/short.txt"), "it's back");
  usleep(750000);
  ask("untrash?id=%s", it);
  usleep(750000);
  sync_it(a);
  did(0, 1, 0, 0, 0);
  ask("lag?ms=0");
  waits = 100;
  remove(VITA "/Notes/short.txt");
  sync_it(a); sync_it(b);
  free(it);
  same_both(b);

  test = "Drive's lists are a few seconds old"; // (nothing goes twice, nothing goes away, nothing comes back)
  waits = 10; // (Drive's own seconds count here: ours aren't to be over before they are)
  ask("lag?ms=1200");
  save_one(a, 61, 3000, "Photos"); save_one(a, 62, 400000, "Clips"); let_go(a, 41);
  sync_it(a);
  const int up = drive.up, away = drive.there;
  CHECK(up == 4 && away == 2, "%d up, %d away", up, away);
  for (int k = 0; k < 3; k++) { sync_it(a); did(0, 0, 0, 0, 0); has_own(a, 61); has_own(a, 62); CHECK(of_g(a, 41) < 0, "it's back"); }
  sync_it(b);
  save_one(b, 63, 3000, "Photos");
  sync_it(b);
  usleep(1250000);
  sync_it(b); sync_it(a);
  ask("lag?ms=0");
  waits = 100;
  sync_it(b); sync_it(a);
  for (int g = 61; g <= 63; g++) { has_own(a, g); has_own(b, g); }
  CHECK(of_g(a, 41) < 0 && of_g(b, 41) < 0, "it's back");
  same_both(a); same_both(b);

  test = "nothing's known of the last sync"; // (its notes are gone: all's looked at, nothing goes)
  shut(a);
  gone_dir(VITA "/_app/cache/drive");
  sync_it(a);
  did(0, 0, 0, 0, 0);
  same_both(a);

  test = "an earlier version's notes"; // (what was deleted since then is deleted there too, not fetched again)
  shut(a);
  {
    char p[300], line[1000];
    unsigned h = 2166136261u; // (it was kept by the vault's place)
    for (const char *x = a->root; *x; x++) h = (h ^ (unsigned char)*x) * 16777619u;
    snprintf(p, sizeof p, DIRP "/manifest-%08x.txt", h);
    size_t k;
    char *t = slurp(VITA, "_app/cache/drive/synced", &k), *l = t ? strchr(t, '\n') : NULL;
    FILE *f = fopen(p, "wb");
    CHECK(t && l && f, "no notes");
    if (t && l && f) { snprintf(line, sizeof line, "%.*s\n", (int)strcspn(t, "\t\n"), t); fputs(line, f); fputs(l + 1, f); }
    if (f) fclose(f);
    free(t);
    gone_dir(VITA "/_app/cache/drive");
    remove(VITA "/Room/small.jpg");
    sync_it(a);
    did(0, 0, 0, 1, 0);
    CHECK(access(p, F_OK) != 0, "they're still there");
    same_both(a);
    test = "an earlier version's notes of another vault"; // (at the same place: they say nothing of this one)
    s = slurp(VITA, "_app/cache/drive/synced", &k);
    make_vault(a, NULL);
    save_one(a, 71, 3000, "Photos");
    f = fopen(p, "wb");
    if (f && s) fputs(s, f);
    if (f) fclose(f);
    free(s);
    n = walk_all(b, "", NULL, NULL);
    sync_it(a);
    CHECK(drive.up == 2 && !drive.there && !drive.here, "up %d, deleted %d and %d", drive.up, drive.here, drive.there);
    CHECK(same_both(a) == n + 1, "not both of them"); // (Room/small.jpg isn't there any more)
    has_own(a, 71); has_own(a, 61);
  }
  sync_it(b);
  has_own(b, 71);
  same_both(b);

  test = "a folder from the PC with a vault in it"; // (both had it before they knew of each other: nothing goes twice)
  shut(a); shut(b); card_empty(c);
  { char k[400]; snprintf(k, sizeof k, "cp -r '%s/.' '%s/' && rm -rf '%s/_app/cache'", a->root, c->root, c->root); CHECK(system(k) == 0, "copied"); }
  sync_it(c);
  did(0, 0, 0, 0, 0);
  same_both(c);
}
// ---- failing at each place, and the power going ----
// A vault with something of everything to do for a sync: new, changed, deleted, renamed on this device (a) and on another (b, which
// has synced), the same number for two new items
static int round_n;
static void much_to_do(Dev *a, Dev *b) {
  char p[200], q[200];
  const int k = ++round_n, g = 1000 + k * 10;
  for (int j = 0; j < 2; j++) { snprintf(p, sizeof p, "Much %d/of it %d.jpg", k % 3, j); put_file(a->root, p, 2000 + (size_t)k, (unsigned)(g + j) * 7, 50 + k); }
  snprintf(p, sizeof p, "%s/Much %d/of it 1.jpg", a->root, (k + 2) % 3); remove(p); // (one of the last round's)
  put_file(a->root, "Much/big.mp4", 560000 + (size_t)k, (unsigned)g, 40 + k);
  save_one(a, g, 3000, "Photos"); save_one(a, g + 1, 3000, "Clips"); see_it(a, g);
  save_one(b, g + 2, 3000, "Photos"); save_one(b, g + 3, 3000, "Clips"); see_it(b, g + 2); see_it(b, g + 2);
  if (of_g(a, g - 10) >= 0) let_go(a, g - 10);
  if (of_g(b, g - 8) >= 0) let_go(b, g - 8);
  if (of_g(a, g - 9) >= 0) set_it(a, g - 9, "tags", "changed_here");
  if (of_g(b, g - 9) >= 0) set_it(b, g - 9, "quality", "7");
  snprintf(p, sizeof p, "%s/Name/%d.jpg", a->root, k - 1); snprintf(q, sizeof q, "%s/Name/%d.jpg", a->root, k);
  if (k == 1) put_file(a->root, "Name/1.jpg", 5000, 1, 100); else CHECK(rename(p, q) == 0, "%s has no new name", p);
}
static void all_of_it(Dev *a, Dev *b) { // (both synced, nothing in the way: both have all, and all is as it's to be)
  const int k = round_n, g = 1000 + k * 10;
  sync_it(a); sync_it(b); sync_it(a);
  for (int d = 0; d < 2; d++) {
    Dev *x = d ? b : a;
    char p[100];
    for (int j = 0; j < 4; j++) has_own(x, g + j);
    CHECK(seen_it(x, g) == 1 && seen_it(x, g + 2) == 2 && of_g(x, g - 10) < 0 && of_g(x, g - 8) < 0, "%s: looked at %lld and %lld times", x->root, seen_it(x, g), seen_it(x, g + 2));
    if (k > 1 && of_g(x, g - 9) >= 0) CHECK(!strcmp(x->v.items[of_g(x, g - 9)].tags, "changed_here") && x->v.items[of_g(x, g - 9)].quality == 7, "%s: an edit was lost", x->root);
    snprintf(p, sizeof p, "Name/%d.jpg", k);
    CHECK(is_file(x->root, p), "%s doesn't have %s", x->root, p);
    same_both(x);
  }
}
static void show(const char *what) { // (LV_SHOW: the first device's lists, as they are on its card)
  if (!getenv("LV_SHOW")) return;
  printf("== %s: %s\n", test, what);
  static const char *const l[] = {"index.csv", "views.csv", "_app/state.json", "_app/deleted.csv", "_app/numbers.part", "_app/cache/drive/note"};
  for (int k = 0; k < 6; k++) { char *t = slurp(VITA, l[k], NULL); printf("-- %s\n%s\n", l[k], t ? t : "(none)"); free(t); }
  if (system("ls " VITA "/Photos " VITA "/Clips | tail -n 60 | tr '\n' ' '; echo") != 0) printf("no folders\n");
}
static int left_alone(const Dev *d, const char *rel, void *u) { (void)d; (void)rel; (void)u; return 0; }
// (LV_AT=N: from that place on. LV_EACH=N: each Nth of them)
static int place(int first) { const char *e = getenv("LV_AT"); return e ? atoi(e) : first; }
static int step(int most) { const char *e = getenv("LV_EACH"); return e ? atoi(e) : 1 + (int)rnd((unsigned)(most > 1 ? most : 1)); }
static void p_scarce(int card) {
  Dev *a = &dev[0], *b = &dev[1];
  char t[120];
  const int each = getenv("LV_ALL") != NULL;
  test = "before it fails";
  sync_it(a); sync_it(b);
  int last = 0; // (how often it's asked for in a sync: seen the first time round, when nothing fails)
  for (int go = 0, k = 1000000000; !go || (k <= last && bad < 5); k = go++ ? k + (each ? 1 : step(last / (card ? 6 : 20))) : place(each ? 1 : 1 + (int)rnd((unsigned)last / 20 + 1))) {
    much_to_do(a, b);
    sync_it(b);
    if (go % 2) shut(a); else flush_it(a);
    snprintf(t, sizeof t, card == 2 ? "the card gone from its %dth use on" : card ? "the card failing the %dth time" : "no memory the %dth time", k);
    test = t;
    const int here = walk_all(a, "", left_alone, NULL);
    char *was = there_now();
    if (card) { card_n = 0; card_off = card == 2; card_at = k; } else { mem_n = 0; mem_at = k; }
    const int ok = sync_with(a, 0);
    const int over = card ? card_n < k : mem_n < k;
    card_at = mem_at = card_off = 0;
    show(drive.message);
    card_at = mem_at = card_off = 0;
    if (over) last = card ? card_n : mem_n;
    if (over) CHECK(ok && !drive.failed, "%s", drive.message);
    // (whatever it couldn't do, it has said so; and took nothing away that wasn't to go)
    CHECK(ok ? 1 : drive.message[0] && strcmp(drive.message, "Sync stopped"), "it says nothing");
    CHECK(walk_all(a, "", left_alone, NULL) >= here - 3 && drive.here <= 2 && drive.there <= 4, "%d files here, there were %d: %s", walk_all(a, "", left_alone, NULL), here, drive.message);
    free(was);
    if (a->open && !card) CHECK(a->v.n >= 8, "%d items", a->v.n);
    if (go % 4 < 2) shut(a); // (the app goes on with what it has, or it's closed and started anew)
    all_of_it(a, b);
  }
  if (talk || each) printf("it can fail in %d places\n", last);
}
static void p_memory(void) { p_scarce(0); }
static void p_card(void) { const char *e = getenv("LV_CARD"); if (!e || atoi(e) == 1) p_scarce(1); if (!e || atoi(e) == 2) p_scarce(2); } // (once, or from there on)

// The power goes: in the middle of a sync, at one of its writes to the card or its requests, the sync never comes to an end. (It
// runs in a process of its own for that)
static int cut_at(Dev *d, int at, int flags) { // (1: it came to its end before)
  drive_ended();
  fflush(stdout); fflush(stderr);
  const pid_t p = fork();
  if (p == 0) {
    lv_net_reset(); // (the connections are the test's)
    asker = NULL;
    dead_n = 0; dead_at = at;
    const int ok = sync_with(d, flags);
    dead_at = 0;
    _exit(ok ? 0 : 3);
  }
  int st = 0;
  waitpid(p, &st, 0);
  CHECK(WIFEXITED(st) && (WEXITSTATUS(st) == 77 || !WEXITSTATUS(st)), "it ended with %d", st);
  return WIFEXITED(st) && WEXITSTATUS(st) != 77;
}
static void p_power(void) {
  Dev *a = &dev[0], *b = &dev[1];
  char t[120];
  const int each = getenv("LV_ALL") != NULL;
  test = "before the power goes";
  sync_it(a); sync_it(b);
  for (int k = place(1), over = 0; !over && bad < 5; k += each ? 1 : step(20)) {
    much_to_do(a, b);
    sync_it(b);
    CHECK(open_it(a) && flush_it(a) == 0, "a list isn't written");
    snprintf(t, sizeof t, "the power gone at the %dth thing it does", k);
    test = t;
    show("before it");
    over = cut_at(a, k, 0);
    show("after it");
    for (int again = !over && rnd(3) == 0; again >= 0; again--) { // (the app's started anew. Sometimes the power goes once more while it gets over that)
      lv_vault_free(&a->v); a->open = 0; free(a->places); a->places = NULL;
      if (again) { CHECK(open_it(a), "it doesn't open any more"); cut_at(a, 1 + (int)rnd(60), 0); }
    }
    if (k % 2) { CHECK(open_it(a), "it doesn't open any more"); for (int i = 0; i < a->v.n; i++) if (a->v.items[i].path && strncmp(a->v.items[i].source, "https://a.test/", 15) == 0) CHECK(is_own(a, i, atoi(a->v.items[i].source + 15)), "%s has another one's file", a->v.items[i].id); }
    all_of_it(a, b);
  }
}

// ---- made-up days ----
// Two or three devices with one vault: things are saved, edited, looked at and deleted on each, files come, change, get other names
// and go, and each syncs now and then, while Google is busy, the Wi-Fi goes, the power goes, two do it at the same moment, Drive's
// lists lag behind. In the end, when all have synced in peace, all have the same: every item that nobody deleted, with its own file,
// the last edit of each of its details and every look at it; and of every file its last bytes, both where two changed it at once
enum { HOW_WRONG = 1, HOW_POWER = 2, HOW_BOTH = 4, HOW_LAG = 8, HOW_LOCKED = 16, HOW_USED = 32 };
typedef struct { int size, gone, views, quality; char tags[24], cat[24], name[24]; } Thing;
static Thing things[600];
static int nthings;
typedef struct { unsigned of; int size, over; } Bytes; // (what a file was given: over: someone who had it changed or deleted it)
static Bytes bytes_[600];
static int nbytes;
static const char *const PLACES[] = {"Notes/one.txt", "Notes/two.txt", "Clips' own/a.mp4", "Clips' own/b.mp4", "loose.jpg", "Deep/er/still/c.jpg", "Notes/Three \u2665.txt", "Deep/d.jpg"};
enum { NPLACES = sizeof PLACES / sizeof *PLACES };
static int bytes_at(const char *full) { // (which of them that file holds. -1: none)
  struct stat st;
  uint8_t h[8], w[8];
  if (stat(full, &st) != 0) return -1;
  FILE *f = fopen(full, "rb");
  const size_t n = f ? fread(h, 1, sizeof h, f) : 0;
  if (f) fclose(f);
  for (int k = 0; k < nbytes; k++) { fill(w, sizeof w, bytes_[k].of); if (st.st_size == bytes_[k].size && n == sizeof h && !memcmp(h, w, 8)) return k; }
  return -1;
}
static int over_at(const Dev *d, const char *rel) { char p[400]; path_in(d, rel, p, sizeof p); const int k = bytes_at(p); if (k >= 0) bytes_[k].over = 1; return k; }
static int found_it(const Dev *d, const char *rel, void *u) { char p[900]; path_in(d, rel, p, sizeof p); const int k = bytes_at(p); if (k >= 0) ((char *)u)[k] = 1; return 0; }
static void copies_of(const Dev *d, const char *rel, char *seen) { // (the copies kept beside a file: "one (from Drive).txt", "one (from Drive 2).txt")
  char p[900];
  path_in(d, rel, p, sizeof p);
  DIR *x = opendir(p);
  for (struct dirent *e; x && (e = readdir(x));) {
    if (e->d_name[0] == '.' || !strcmp(e->d_name, "_app") || !strcmp(e->d_name, "_trash")) continue;
    char r[700];
    struct stat st;
    snprintf(r, sizeof r, "%.400s%s%.280s", rel, rel[0] ? "/" : "", e->d_name);
    path_in(d, r, p, sizeof p);
    if (stat(p, &st) != 0) continue;
    if (S_ISDIR(st.st_mode)) copies_of(d, r, seen); else if (strstr(r, "(from Drive")) found_it(d, r, seen);
  }
  if (x) closedir(x);
}
static int any_of(Dev *d) { if (!open_it(d) || !d->v.n) return -1; const char *s = d->v.items[rnd((unsigned)d->v.n)].source; return !strncmp(s, "https://a.test/", 15) ? atoi(s + 15) : -1; }
static void thing_done(Dev *d, int what) {
  char p[400], q[400], t[24];
  if (!open_it(d)) { CHECK(0, "%s doesn't open", d->root); return; }
  usleep(1200); // (no two edits in the same thousandth of a second)
  const int g = any_of(d), at = (int)rnd(NPLACES);
  if (talk && what < 13) printf("  %s: %s %s%s\n", d->root, what < 3 ? "saves" : what == 6 ? "deletes" : what < 6 ? "edits" : what < 9 ? "looks at" : what == 11 ? "takes away" : what == 12 ? "renames" : "changes", what < 3 ? "number " : what < 9 ? "number " : PLACES[at], what < 3 ? ({ static char t_[12]; snprintf(t_, sizeof t_, "%d", nthings); t_; }) : what < 9 ? ({ static char t_[12]; snprintf(t_, sizeof t_, "%d", g); t_; }) : "");
  if (what < 3 && nthings < 600) {
    const int n = nthings++;
    things[n] = (Thing){.size = rnd(8) ? 400 + (int)rnd(5000) : 280000 + (int)rnd(500000), .quality = 5};
    strcpy(things[n].tags, "a_tag another"); strcpy(things[n].cat, rnd(2) ? "Photos" : "Clips"); snprintf(things[n].name, sizeof things[n].name, "one of \"ours\", %d", n);
    save_one(d, n, (size_t)things[n].size, things[n].cat);
  } else if (what == 3 && g >= 0) { snprintf(t, sizeof t, "tag%d", (int)rnd(1000)); if (strcmp(t, d->v.items[of_g(d, g)].tags)) { set_it(d, g, "tags", t); strcpy(things[g].tags, t); } }
  else if (what == 4 && g >= 0) { const int q = 1 + (int)rnd(10); if (q != d->v.items[of_g(d, g)].quality) { things[g].quality = q; snprintf(t, sizeof t, "%d", q); set_it(d, g, "quality", t); } } // (the same again is no edit)
  else if (what == 5 && g >= 0) { snprintf(t, sizeof t, rnd(3) ? "Photos" : "Else %d", (int)rnd(3)); if (strcmp(t, d->v.items[of_g(d, g)].category)) { strcpy(things[g].cat, t); set_it(d, g, "category", t); } }
  else if (what == 6 && g >= 0) { let_go(d, g); things[g].gone = 1; }
  else if (what < 9 && g >= 0) { see_it(d, g); things[g].views++; }
  else if (what < 11 && nbytes < 600) { // (another file, or another version of it)
    over_at(d, PLACES[at]);
    const int k = nbytes++;
    bytes_[k] = (Bytes){.of = 500000 + (unsigned)k, .size = rnd(6) ? 200 + (int)rnd(4000) : 270000 + (int)rnd(500000)};
    if (talk) printf("     (bytes no. %d: %s)\n", k, PLACES[at]);
    put_file(d->root, PLACES[at], (size_t)bytes_[k].size, bytes_[k].of, (int)rnd(100000));
  } else if (what == 11) { path_in(d, PLACES[at], p, sizeof p); over_at(d, PLACES[at]); remove(p); }
  else if (what == 12) { // (another name)
    path_in(d, PLACES[at], p, sizeof p); path_in(d, PLACES[rnd(NPLACES)], q, sizeof q);
    if (access(p, F_OK) == 0 && access(q, F_OK) != 0) { folders_of(q); CHECK(rename(p, q) == 0, "no new name"); }
  } else if (what == 13) shut(d);
}
static void brief_of(const char *who, char *index, char *gone) { // (which numbers it has, which it knows to be deleted: "000004=of 2")
  printf("     %s:", who);
  for (int j = 0; j < 2; j++) {
    LvCsv c;
    if (j) printf(" | gone");
    if (!(j ? gone : index)) { printf(" (none)"); continue; }
    lv_csv_parse(j ? gone : index, &c);
    for (int r = 1; r < c.nrows; r++) {
      const char *src = NULL;
      for (int k = 0; !j && k < c.ncells[r]; k++) if (!strncmp(c.rows[r][k], "https://a.test/", 15)) src = c.rows[r][k] + 15;
      printf(" %ld%s%s", strtol(c.rows[r][1], NULL, 10), src ? "=" : "", src ? src : "");
      for (int k = 0; src && k < c.ncells[r] && k < c.ncells[0]; k++) if (!strcmp(c.rows[0][k], "category") || !strcmp(c.rows[0][k], "quality") || !strcmp(c.rows[0][k], "tags")) printf("%c%s", !strcmp(c.rows[0][k], "category") ? '(' : ',', c.rows[r][k]);
      if (src) printf(")");
    }
    lv_csv_free(&c);
  }
  printf("\n");
  free(index); free(gone);
}
static void brief(int devs) { // (LV_SHOW)
  if (!getenv("LV_SHOW")) return;
  for (int k = 0; k < devs; k++) {
    char p[300], q[300];
    size_t n;
    if (dev[k].open) flush_it(&dev[k]);
    path_in(&dev[k], "index.csv", p, sizeof p); path_in(&dev[k], "_app/deleted.csv", q, sizeof q);
    brief_of(dev[k].root, (char *)lv_read_all(p, key_of(&dev[k]), &n), (char *)lv_read_all(q, key_of(&dev[k]), &n));
  }
  brief_of("Drive", list_there(LV_INDEX, key_of(&dev[0])), list_there(LV_DELETED, key_of(&dev[0])));
}
static void going_wrong(void) { // (one thing that will, of what may)
  static const char *const on[] = {"list", "ids", "folder", "put", "get", "trash", "start", "piece", "about", "move", "all"}, *const what[] = {"429", "rate", "500", "drop", "lost", "401", "broken", "cut", "part", "gone"};
  ask("fault?on=%s&what=%s&n=%d&after=%d", on[rnd(11)], what[rnd(10)], 1 + (int)rnd(rnd(4) ? 2 : 12), (int)rnd(12));
}
static void days(int n, int devs, int cuts, unsigned from, int how) {
  char name[120], url[60];
  snprintf(name, sizeof name, "days %d %d %d %u %d", n, devs, cuts, from, how);
  test = name;
  seed = from * 7919 + 13;
  nthings = nbytes = 0;
  roots = 1;
  char folder[40];
  snprintf(folder, sizeof folder, "Days %u-%d", from, how); snprintf(url, sizeof url, "Days%%20%u-%d", from, how);
  vaults = folder; in = url;
  ask("calm");
  ask("page?n=%d", rnd(2) ? 7 : 1000);
  if (how & HOW_LAG) ask("lag?ms=%d", 20 + (int)rnd(180));
  for (int k = 0; k < devs; k++) { // (each has begun a vault of its own, or fetches the first one's)
    Dev *d = &dev[k];
    make_vault(d, how & HOW_LOCKED ? "the same password" : NULL);
    if (k && rnd(3)) { shut(d); gone_dir(d->root); if (how & HOW_LOCKED) { char p[300]; path_in(d, "_app/key.check", p, sizeof p); folders_of(p); lv_write_all(p, d->key, "lewd vault: the password is right", 33); } }
    d->uses = 0;
  }
  if (how & HOW_LOCKED) { its_end(&dev[0], apart(&dev[0], 0)); }
  for (int day = 0; day < n && bad < 5; day++) {
    Dev *d = &dev[rnd((unsigned)devs)], *e = &dev[rnd((unsigned)devs)];
    const int what = (int)rnd(21);
    if (what < 14) { if (d->open || is_file(d->root, "index.csv")) thing_done(d, what); continue; }
    brief(devs);
    if (how & HOW_WRONG && rnd(2)) going_wrong();
    if (how & HOW_WRONG && !rnd(4)) { ask_n = 0; wifi_at = 1 + (int)rnd(30); wifi_ms = rnd(3) ? 1000 + (int)rnd(60000) : 3 * 3600000; }
    if (talk) printf("  -- day %d: %s syncs%s\n", day, d->root, what == 14 && how & HOW_BOTH && d != e ? " while another does" : what == 15 && cuts ? ", and the power goes" : "");
    if (what == 14 && how & HOW_BOTH && d != e) { const pid_t p = apart(e, 0); sync_with(d, DRIVE_MAKE | DRIVE_SURE); its_end(e, p); }
    else if (what == 15 && how & HOW_POWER && cuts > 0) { cuts--; its_end(d, apart(d, 1 + (int)rnd(500))); }
    else if (what == 16 && !rnd(3)) { begin(d, DRIVE_MAKE | DRIVE_SURE); usleep(rnd(20000)); drive_cancel(); sync_ends(); }
    else sync_with(d, DRIVE_MAKE | DRIVE_SURE);
    if (wifi_at) { wifi_at = 0; wifi_back = 0; extra += 2000000; } // (whether there's Wi-Fi is asked once a second)
    if (how & HOW_WRONG) { ask("calm"); if (how & HOW_LAG) ask("lag?ms=%d", 20 + (int)rnd(180)); }
    if (what == 15 && how & HOW_LAG) usleep(210000); // (it isn't on again that soon)
    brief(devs);
  }
  ask("calm");
  usleep(how & HOW_LAG ? 210000 : 0);
  for (int go = 0; go < 3 && bad < 5; go++) for (int k = 0; k < devs; k++) { const int ok = sync_with(&dev[k], DRIVE_MAKE | DRIVE_SURE); CHECK(ok && !drive.failed, "%s in peace: %s", dev[k].root, drive.message); }
  char *seen = calloc(1, 600);
  for (int k = 0; k < devs && bad < 5; k++) {
    Dev *d = &dev[k];
    same_both(d);
    if (!open_it(d)) { CHECK(0, "%s doesn't open", d->root); continue; }
    CHECK(d->v.n == ({ int m = 0; for (int g = 0; g < nthings; g++) m += !things[g].gone; m; }), "%s: %d items", d->root, d->v.n);
    for (int g = 0; g < nthings; g++) {
      const Thing *x = &things[g];
      const int i = of_g(d, g);
      if (x->gone) { CHECK(i < 0, "%s: number %d is back", d->root, g); continue; }
      has_own(d, g);
      if (i < 0) continue;
      const LvItem *it = &d->v.items[i];
      CHECK(!strcmp(it->tags, x->tags) && it->quality == x->quality && !strcmp(it->category, x->cat), "%s: number %d says \"%s\", %d, \"%s\", not \"%s\", %d, \"%s\"", d->root, g, it->tags, it->quality, it->category, x->tags, x->quality, x->cat);
      CHECK(lv_views_of(&d->v, it) == x->views, "%s: number %d was looked at %lld times, not %d", d->root, g, (long long)lv_views_of(&d->v, it), x->views);
    }
    walk_all(d, "", found_it, seen); copies_of(d, "", seen);
  }
  if (how & HOW_BOTH) { // (two that send one file in the same moment: Drive knows no "only if it's still that one". It keeps the first one's version)
    const char *w = ask("was");
    for (int k = 0; k < nbytes; k++) {
      uint8_t h[8];
      char line[40];
      fill(h, sizeof h, bytes_[k].of);
      int n = snprintf(line, sizeof line, "%d ", bytes_[k].size);
      for (int j = 0; j < 8; j++) n += snprintf(line + n, sizeof line - (size_t)n, "%02x", h[j]);
      if (strstr(w, line)) seen[k] = 1;
    }
  }
  for (int k = 0; k < nbytes && bad < 5; k++) CHECK(bytes_[k].over || seen[k], "bytes no. %d of a file are nowhere any more", k);
  free(seen);
  for (int k = 0; k < devs; k++) { shut(&dev[k]); if (bad < 5) gone_dir(dev[k].root); dev[k].has_key = 0; }
  roots = 0;
  vaults_are(0);
}
static void p_days(void) { // (LV_AT: the first; LV_EACH: how many)
  const int all = place(1) + step(1) * (getenv("LV_EACH") ? 1 : 9);
  for (int k = place(1); k < all && bad < 5; k++) { rnd(2); days(25 + k % 30, 2 + k % 2, 2, (unsigned)k, (k * 5) % 32); }
}

typedef struct { const char *name; void (*f)(void); } Part;
// ---- the key, and signing in with it ----
#define ID "123-standin.apps.googleusercontent.com"
#define SECRET "GOCSPX-not-a-key"
static void p_key(void) {
  static const struct { const char *text, *why; } F[] = {
    {ID "\n" SECRET, NULL}, {SECRET "  " ID, NULL}, {"\xEF\xBB\xBF" ID "\r\n" SECRET "\r\n\r\n", NULL}, {ID "\nabcdefghijklmnopqrstuvwx", NULL},
    {"Client ID: " ID "\nClient secret: " SECRET, NULL}, {"client_id=" ID ", client_secret=" SECRET, "There's no Client ID"},
    {"{\"installed\":{\"client_id\":\"" ID "\",\"project_id\":\"a-project-with-a-long-name\",\"auth_uri\":\"https://accounts.google.com/o/oauth2/auth\","
     "\"token_uri\":\"https://oauth2.googleapis.com/token\",\"client_secret\":\"" SECRET "\"}}", NULL},
    {"", "There's no Client ID"}, {"  \n", "There's no Client ID"}, {SECRET, "There's no Client ID"}, {ID, "The Client secret is missing"}, {ID "\n" ID, "The Client secret is missing"},
    {"{\"installed\":{\"client_id\":\"" ID "\",\"project_id\":\"a-project-with-a-long-name\"}}", "The Client secret is missing"},
    {".apps.googleusercontent.com " SECRET, "There's no Client ID"},
  };
  for (int k = 0; k < (int)(sizeof F / sizeof *F); k++) {
    test = F[k].text;
    memset(&acct, 0, sizeof acct);
    const char *why = drive_key_from(F[k].text);
    CHECK(F[k].why ? why && !strncmp(why, F[k].why, strlen(F[k].why)) && !drive_has_key() : !why && !strcmp(acct.id, ID) && strlen(acct.secret) >= strlen(SECRET), "%s: \"%s\", \"%s\"", why ? why : "taken", acct.id, acct.secret);
  }
  test = "one put on the card by hand";
  memset(&acct, 0, sizeof acct);
  remove(DIRP "/account.txt");
  put_file("ux0:data", "LWDV00001/google.txt", 0, 0, 0);
  drive_load();
  CHECK(!drive_has_key() && strstr(drive.message, "google.txt: There's no Client ID"), "%s", drive.message);
  FILE *f = fopen("ux0:data/LWDV00001/google.txt", "w");
  if (f) { fputs(ID "\n" SECRET "\n", f); fclose(f); }
  drive_load();
  CHECK(drive_has_key() && !drive_signed_in(), "%s", drive.message);

  test = "signing in";
  char code[32], url[128], said[300];
  int left, seen = 0, st;
  drive_sign_in();
  while ((st = drive_sign_is(code, url, &left, said)) == DRV_SYNCING || st == DRV_CODE) {
    if (st == DRV_CODE) { seen++; CHECK(!strcmp(code, "WXYZ-ABCD") && !strcmp(url, "https://www.google.com/device") && left > 0 && left <= 1800, "\"%s\" at \"%s\", %d s", code, url, left); }
    else CHECK(!code[0] && !url[0] && !left, "a code before there's one: \"%s\"", code);
    usleep(200);
  }
  drive_ended();
  CHECK(st == DRV_DONE && seen && drive_signed_in() && !code[0], "%s", said);
  memset(&acct, 0, sizeof acct);
  drive_load();
  CHECK(drive_signed_in() && !strcmp(drive_key_id(), ID), "it isn't kept");
  test = "the same key with a new secret";
  CHECK(!drive_key_from(ID " GOCSPX-another-one") && drive_signed_in() && !strcmp(acct.secret, "GOCSPX-another-one"), "signed out by it");
  test = "another key";
  CHECK(!drive_key_from("456-another.apps.googleusercontent.com " SECRET) && !drive_signed_in(), "signed in still");
  test = "a key that Google doesn't know";
  drive_sign_in();
  while (drive.state == DRV_SYNCING || drive.state == DRV_CODE) usleep(200);
  drive_ended();
  CHECK(drive.state == DRV_FAILED && !drive_signed_in(), "%s", drive.message);
  says("Google doesn't know this key: check the Client ID");
  CHECK(!drive_key_from(ID "\n" SECRET), "it isn't taken");
  snprintf(acct.refresh, sizeof acct.refresh, "rt-1");
  test = "while a sync is running";
  begin(&dev[0], DRIVE_MAKE);
  const char *why = drive_key_from("456-another.apps.googleusercontent.com " SECRET);
  CHECK((why && strstr(why, "A sync is running")) || drive.state != DRV_SYNCING, "%s", why ? why : "taken");
  CHECK(sync_ends() && (!why || drive_signed_in()), "%s", drive.message);
}

// ---- syncs that come by themselves, and which vault a folder goes with ----
static void step_older(const Dev *d, int secs) { // (its last whole sync was that much earlier)
  char p[300], *t = slurp(d->root, STATE_STEP, NULL);
  long long at = 0;
  CHECK(t && sscanf(t, "step 1 %lld", &at) == 1, "there's no %s", STATE_STEP);
  if (!t) return;
  path_in(d, STATE_STEP, p, sizeof p);
  FILE *f = fopen(p, "wb");
  if (f) { fprintf(f, "step 1 %lld%s", at - secs, strchr(t, '\n')); fclose(f); }
  free(t);
}
static int just_looks(Dev *d) { // (it finds that there's nothing new, with one question)
  char *was = there_now();
  quiet();
  const int ok = sync_with(d, DRIVE_AUTO) && drive.idle == 1 && drive.quiet;
  const char *s = ask("stats");
  const int one = stat_of(s, "asked") <= 2 && !stat_of(s, "put") && !stat_of(s, "get") && !stat_of(s, "folder");
  if (!ok || !one) fprintf(stderr, "drive: %s: %s (idle %d)\n%s", test, drive.message, drive.idle, s);
  return ok && one && same_there(was);
}
static int syncs(Dev *d) { return sync_with(d, DRIVE_AUTO) && !drive.idle && !drive.failed; } // (there's something: it's done)
static void p_auto(void) {
  Dev *a = &dev[0], *b = &dev[1], *c = &dev[2];
  char root[600], at[20], *s;
  test = "one that was never synced";
  make_vault(c, NULL);
  for (int g = 11; g <= 13; g++) save_one(c, g, 2500, "Photos");
  s = there_now();
  CHECK(!sync_with(c, DRIVE_AUTO) && drive.idle == 2 && same_there(s), "%s", drive.message);
  test = "nothing new";
  sync_it(a);
  for (int g = 1; g <= 5; g++) save_one(a, g, 2000 + 10 * (size_t)g, g % 2 ? "Photos" : "Clips");
  sync_it(a); sync_it(b);
  const int n = a->v.n;
  CHECK(just_looks(a) && just_looks(b), "more than a look");
  shut(a);
  CHECK(just_looks(a), "more than a look, with the vault closed");
  test = "one saved here";
  save_one(a, 6, 3000, "Photos");
  CHECK(syncs(a) && drive.gave[0] == 1 && !drive.got[0], "%s", drive.message);
  CHECK(just_looks(a), "again");
  test = "and it comes to the other device";
  CHECK(syncs(b) && drive.got[0] == 1 && !drive.gave[0], "%s", drive.message);
  has_own(b, 6);
  CHECK(just_looks(b), "again");
  test = "a detail changed here";
  set_it(a, 2, "tags", "by itself");
  CHECK(syncs(a) && drive.gave[1] == 1, "%s", drive.message);
  CHECK(syncs(b) && drive.got[1] == 1 && !strcmp(b->v.items[of_g(b, 2)].tags, "by itself"), "%s", drive.message);
  test = "one deleted there";
  let_go(b, 3);
  sync_it(b);
  CHECK(syncs(a) && drive.got[2] == 1 && of_g(a, 3) < 0, "%s", drive.message);
  CHECK(just_looks(a) && just_looks(b), "again");
  test = "one looked at"; // (that isn't worth it by itself: with the next one, or after an hour)
  see_it(a, 1);
  CHECK(just_looks(a), "at once");
  step_older(a, 3700);
  CHECK(syncs(a), "%s", drive.message);
  CHECK(just_looks(a), "again");
  CHECK(syncs(b) && seen_it(b, 1) == seen_it(a, 1), "%lld times, not %lld", seen_it(b, 1), seen_it(a, 1));
  test = "a file put into the folder by hand"; // (no list tells of it: with the next whole one)
  tell("a page", 6, "add?name=Heap/page.txt");
  CHECK(just_looks(a), "it's been noticed");
  step_older(a, 6 * 3600 + 60);
  CHECK(syncs(a) && drive.down == 1 && is_file(a->root, "Heap/page.txt"), "%s", drive.message);
  CHECK(just_looks(a), "again");
  test = "the clock was put back";
  step_older(a, -7200);
  CHECK(syncs(a) && just_looks(a), "%s", drive.message);
  test = "no way through";
  ask("fault?on=all&what=500&n=99999");
  CHECK(!sync_with(a, DRIVE_AUTO) && !drive.idle && !drive.ask, "%s", drive.message);
  ask("calm");
  CHECK(just_looks(a), "what it knew is gone");
  test = "cut off half-way"; // (then a look isn't enough)
  save_one(a, 7, 3000, "Photos");
  wifi_ms = 1000000000; ask_n = 0; wifi_at = 6;
  sync_with(a, DRIVE_AUTO);
  wifi_at = 0; wifi_back = 0;
  CHECK(!is_file(a->root, STATE_STEP), "it takes itself for whole");
  CHECK(syncs(a) && just_looks(a), "%s", drive.message);
  sync_it(b);
  test = "the folder was deleted in Drive"; // (it isn't filled again by itself)
  ask("folder?name=Lewd%%20Vault&gone=1");
  CHECK(!sync_with(a, DRIVE_AUTO) && drive.idle == 2, "%s", drive.message);
  says("There's no \xe2\x80\x9cLewd Vault\xe2\x80\x9d folder");
  CHECK(open_it(a) && a->v.n == n + 1 && !strstr(ask("folders"), " Lewd Vault\n"), "%d items", a->v.n);
  sync_it(a);
  same_both(a);
  CHECK(just_looks(a), "again");

  test = "another vault of this Vita's";
  one_vita = 1;
  sync_it(a);
  CHECK(drive_goes_with("Lewd Vault", root, sizeof root, at) && !strcmp(root, a->root) && strlen(at) == 16, "it goes with \"%s\", \"%s\"", root, at);
  CHECK(!drive_goes_with("Lewd Vault (encrypted)", root, sizeof root, at) && !root[0], "that one goes with \"%s\"", root);
  drv_folders_load(); // (the app started again)
  s = there_now();
  CHECK(!sync_with(c, DRIVE_MAKE) && drive.ask == 3, "%s (%d)", drive.message, drive.ask);
  says("goes with the vault \xe2\x80\x9cvault\xe2\x80\x9d");
  CHECK(same_there(s) && open_it(c) && c->v.n == 3, "something's been done");
  CHECK(!sync_with(c, DRIVE_AUTO) && drive.idle == 2 && !drive.ask, "%s", drive.message);
  CHECK(sync_with(c, DRIVE_MAKE | DRIVE_SURE) && !drive.ask, "%s", drive.message);
  CHECK(c->v.n == n + 4 && drive_goes_with("Lewd Vault", root, sizeof root, at) && !strcmp(root, c->root), "%d items; it goes with \"%s\"", c->v.n, root);
  CHECK(sync_with(a, DRIVE_MAKE) && !drive.ask && a->v.n == n + 4, "%s", drive.message); // (synced before: there's nothing to ask)
  same_both(a);
  test = "and once that one is gone";
  sync_it(c);
  card_empty(c);
  make_vault(&dev[3], NULL);
  CHECK(sync_with(&dev[3], DRIVE_MAKE) && !drive.ask, "%s", drive.message);
  one_vita = 0;
}
static const Part parts[] = {{"basics", p_basics}, {"key", p_key}, {"auto", p_auto}, {"wrong", p_wrong}, {"locked", p_locked}, {"sense", p_sense}, {"memory", p_memory}, {"card", p_card}, {"power", p_power}, {"days", p_days}};
int main(int argc, char **argv) {
  if (argc == 2 && !strcmp(argv[1], "list")) { for (int k = 0; k < (int)(sizeof parts / sizeof *parts); k++) puts(parts[k].name); return 0; }
  if (argc < 3) return 2;
  setvbuf(stdout, NULL, _IOLBF, 0);
  talk = getenv("LV_TALK") != NULL;
  snprintf(base, sizeof base, "%s", argv[1]); snprintf(dir, sizeof dir, "%s", argv[2]);
  if (chdir(dir) != 0) return 2;
  mkdir("ux0:data", 0777); mkdir("ux0:data/LWDV00001", 0777); mkdir(DIRP, 0777);
  snprintf(DEVICE_URL, sizeof DEVICE_URL, "%s/device/code", base);
  snprintf(TOKEN_URL, sizeof TOKEN_URL, "%s/token", base);
  snprintf(REVOKE_URL, sizeof REVOKE_URL, "%s/revoke", base);
  snprintf(drv_files, sizeof drv_files, "%s/drive/v3/files", base);
  snprintf(drv_upload, sizeof drv_upload, "%s/upload/drive/v3/files", base);
  snprintf(acct.id, sizeof acct.id, "test-client"); snprintf(acct.secret, sizeof acct.secret, "secret"); snprintf(acct.refresh, sizeof acct.refresh, "rt-1");
  drive_favs_state = 1; // (no favourites with these)
  if (argc > 6 && !strcmp(argv[3], "days")) { days(atoi(argv[4]), atoi(argv[5]), atoi(argv[6]), (unsigned)atoi(argv[7]), argc > 8 ? atoi(argv[8]) : 0); if (!bad) printf("ok\n"); return bad != 0; }
  char did_them[200] = "";
  for (int k = 0; k < (int)(sizeof parts / sizeof *parts); k++) {
    int want = argc == 3;
    for (int j = 3; j < argc; j++) want |= !strcmp(argv[j], parts[k].name);
    if (!want) continue;
    const uint64_t t = sceKernelGetProcessTimeWide() - (uint64_t)extra;
    parts[k].f();
    for (int j = 0; j < 4; j++) shut(&dev[j]);
    const size_t n = strlen(did_them);
    snprintf(did_them + n, sizeof did_them - n, "%s%s %.1f s", n ? ", " : "", parts[k].name, (double)(sceKernelGetProcessTimeWide() - (uint64_t)extra - t) / 1e6);
  }
  lv_http_free(asker);
  free(asked);
  lv_net_close();
  if (!bad) printf("drive: ok (%s)\n", did_them);
  return bad != 0;
}
