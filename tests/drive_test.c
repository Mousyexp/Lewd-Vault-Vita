// The Google Drive sync (src/core/drive.c) on this PC against tests/drive_mock.py, a Drive that's slow,
// too busy, hangs up on it or loses its answers: drive_test http://127.0.0.1:PORT DIR (the mock's seed is
// DIR/pc, what it holds goes to DIR/drive). The waits are cut to a hundredth, and what counts as a big
// file to a sixteenth.
#define CHUNK (512u * 1024)
#define SMALL (256u * 1024)
#define acct system_acct // (unistd.h has one too)
#include <unistd.h>
#undef acct
#include <dirent.h>
#include <fcntl.h>
#include <stdarg.h>
#include "../src/core/drive.c"

static volatile int64_t extra; // (the waits not waited)
uint64_t sceKernelGetProcessTimeWide(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000 + (uint64_t)ts.tv_nsec / 1000 + (uint64_t)extra;
}
int sceKernelDelayThread(unsigned us) {
  usleep(us / 100);
  __sync_fetch_and_add(&extra, us - us / 100);
  return 0;
}
int sceKernelGetThreadId(void) { return 1; }
int sceKernelChangeThreadCpuAffinityMask(SceUID t, int mask) { return 0; }
int sceSysmoduleLoadModule(int m) { return 0; }
int sceNetInit(SceNetInitParam *p) { return 0; }
int sceNetCtlInit(void) { return 0; }
int sceNetCtlInetGetState(int *st) { *st = SCE_NETCTL_STATE_CONNECTED; return 0; }
SceUID sceIoOpen(const char *path, int flags, int mode) { return -1; } // (no certificates: plain HTTP here)
int sceIoClose(SceUID f) { return 0; }
int sceIoRead(SceUID f, void *b, SceSize n) { return -1; }
SceOff sceIoLseek(SceUID f, SceOff at, int whence) { return -1; }
// ---- the card: this folder ("ux0:data" in it) ----
static struct { DIR *d; char at[900]; } dirs[32];
SceUID sceIoDopen(const char *path) {
  for (int k = 0; k < 32; k++) if (!dirs[k].d) { snprintf(dirs[k].at, sizeof dirs[k].at, "%s", path); return (dirs[k].d = opendir(path)) ? k : -1; }
  return -1;
}
int sceIoDread(SceUID k, SceIoDirent *e) {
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
int sceIoDevctl(const char *dev, unsigned cmd, const void *in, int inlen, void *out, int outlen) { return -1; } // (how much room there is: not known)

// ---- the test ----
static char base[100], dir[300];
static const char *test = "";
static int bad;
#define CHECK(x, ...) do { if (!(x)) { fprintf(stderr, "drive: %s: ", test); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); bad++; } } while (0)
#define VITA "ux0:data/vault"
static char *ask(const char *fmt, ...) { // (the mock told or asked something)
  static LvHttp *h;
  static uint8_t *b;
  if (!h) h = lv_http_new();
  char url[400];
  int n = snprintf(url, sizeof url, "%s/debug/", base);
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(url + n, sizeof url - (size_t)n, fmt, ap);
  va_end(ap);
  size_t got;
  const char *err;
  free(b); b = NULL;
  int st = lv_http_get(h, url, &b, &got, 1 << 20, NULL, NULL, &err);
  CHECK(st == 200, "%s: %d", url, st);
  return b ? (char *)b : "";
}
static int stat_of(const char *s, const char *what) { char k[40]; snprintf(k, sizeof k, "%s ", what); for (const char *l = s; l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) if (!strncmp(l, k, strlen(k))) return atoi(l + strlen(k)); return 0; }
static void put_file(const char *root, const char *rel, size_t n, unsigned seed, int age) { // (n bytes, their own for each seed; age: how old, in seconds)
  char p[1300];
  snprintf(p, sizeof p, "%s/%s", root, rel);
  for (char *s = strchr(p + 1, '/'); s; s = strchr(s + 1, '/')) { *s = 0; mkdir(p, 0777); *s = '/'; }
  FILE *f = fopen(p, "wb");
  if (!f) { CHECK(0, "%s couldn't be written", p); return; }
  uint32_t x = seed * 2654435761u + 1;
  for (size_t k = 0; k < n; k++) { x = x * 1664525u + 1013904223u; fputc((int)(x >> 24), f); }
  fclose(f);
  struct timespec t[2] = {{time(NULL) - age, 0}, {time(NULL) - age, 0}};
  utimensat(AT_FDCWD, p, t, 0);
}
static char *slurp(const char *p, size_t *n) {
  FILE *f = fopen(p, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); rewind(f);
  char *b = malloc(*n + 1);
  *n = fread(b, 1, *n, f);
  fclose(f);
  return b;
}
// (every file of a's is in b's, the same: how many there are. Sync's own leftovers would show)
static int inside(const char *a, const char *b, const char *rel) {
  char p[900], q[2000];
  int n = 0;
  snprintf(p, sizeof p, "%s/%s", a, rel);
  DIR *d = opendir(p);
  for (struct dirent *e; d && (e = readdir(d));) {
    if (e->d_name[0] == '.' && (!e->d_name[1] || e->d_name[1] == '.')) continue;
    char r[700];
    struct stat st;
    snprintf(r, sizeof r, "%.400s%s%.280s", rel, rel[0] ? "/" : "", e->d_name);
    snprintf(p, sizeof p, "%.150s/%.700s", a, r);
    snprintf(q, sizeof q, "%.150s/%.700s", b, r);
    if (stat(p, &st) != 0) continue;
    if (S_ISDIR(st.st_mode)) { n += inside(a, b, r); continue; }
    size_t x = 0, y = 0;
    char *u = slurp(p, &x), *v = slurp(q, &y);
    CHECK(v, "%s isn't in %s", r, b);
    CHECK(!v || (x == y && !memcmp(u, v, x)), "%s isn't the same in %s (%zu and %zu bytes)", r, b, x, y);
    free(u); free(v);
    n++;
  }
  if (d) closedir(d);
  return n;
}
static void gone_dir(const char *p) { char c[700]; snprintf(c, sizeof c, "rm -rf '%s'", p); if (system(c) != 0) CHECK(0, "%s stays", p); }
static int same_both(void) { // (what's on the card is what's in Drive: how many files)
  char d[400];
  snprintf(d, sizeof d, "%s/drive", dir);
  gone_dir(d);
  ask("dump");
  int a = inside(VITA, d, ""), b = inside(d, VITA, "");
  CHECK(a == b, "%d files on the card, %d in Drive", a, b);
  return a;
}
static void drive_ended(void) { if (worker_started) pthread_join(worker, NULL); worker_started = 0; }
static double sync_it(void) {
  uint64_t t = sceKernelGetProcessTimeWide() - (uint64_t)extra;
  drive_sync(VITA, "Lewd Vault", 1);
  while (drive.state == DRV_SYNCING) usleep(2000);
  drive_ended();
  CHECK(drive.state == DRV_DONE && !drive.failed, "%s (%d failed)", drive.message, drive.failed);
  CHECK(!drive.all, "a big file is still said to be on its way");
  return (double)(sceKernelGetProcessTimeWide() - (uint64_t)extra - t) / 1e6;
}
static void did(int up, int down, int here, int there, int conflicts) {
  CHECK(drive.up == up && drive.down == down && drive.here == here && drive.there == there && drive.conflicts == conflicts,
        "up %d down %d deleted here %d there %d conflicts %d, not %d %d %d %d %d", drive.up, drive.down, drive.here, drive.there, drive.conflicts, up, down, here, there, conflicts);
}
static void some_files(const char *root, const char *pre, int n, unsigned seed) {
  char r[200];
  for (int k = 0; k < n; k++) { snprintf(r, sizeof r, "%s%d/a file's no. %d \u2665.jpg", pre, k % 4, k); put_file(root, r, 300 + (size_t)k * 1777 % 90000, seed + (unsigned)k, 100 + k); }
}

int main(int argc, char **argv) {
  if (argc < 3) return 2;
  snprintf(base, sizeof base, "%s", argv[1]); snprintf(dir, sizeof dir, "%s", argv[2]);
  if (chdir(dir) != 0) return 2;
  mkdir("ux0:data", 0777); mkdir("ux0:data/LWDV00001", 0777); mkdir(DIRP, 0777);
  snprintf(DEVICE_URL, sizeof DEVICE_URL, "%s/device/code", base);
  snprintf(TOKEN_URL, sizeof TOKEN_URL, "%s/token", base);
  snprintf(REVOKE_URL, sizeof REVOKE_URL, "%s/revoke", base);
  snprintf(FILES, sizeof FILES, "%s/drive/v3/files", base);
  snprintf(UPLOAD, sizeof UPLOAD, "%s/upload/drive/v3/files", base);
  snprintf(acct.id, sizeof acct.id, "test-client"); snprintf(acct.secret, sizeof acct.secret, "secret"); snprintf(acct.refresh, sizeof acct.refresh, "rt-1");
  drive_favs_state = 1; // (no favourites with these)
  char *s;

  test = "the first time"; // (all that's in Drive comes: small, big, empty, in folders, with odd names)
  sync_it();
  int n = same_both();
  CHECK(n == 47, "%d files", n);
  did(0, n, 0, 0, 0);

  test = "nothing new";
  ask("stats");
  sync_it();
  did(0, 0, 0, 0, 0);
  CHECK(!strcmp(drive.message, "Already in step with Google Drive"), "%s", drive.message);
  s = ask("stats");
  CHECK(!stat_of(s, "get") && !stat_of(s, "put") && !stat_of(s, "ids"), "asked for more than the list:\n%s", s);

  test = "new here"; // (in folders Drive doesn't have; one's big, one empty; and one changed)
  some_files(VITA, "New ones/more \"quoted\" ", 30, 500);
  put_file(VITA, "big one.mp4", 600000, 77, 50);
  put_file(VITA, "nothing in it.txt", 0, 0, 50);
  put_file(VITA, "index.csv", 7000, 78, 20);
  sync_it();
  did(33, 0, 0, 0, 0);
  n = same_both();
  s = ask("stats");
  CHECK(stat_of(s, "twice") == 0, "%d files are there twice", stat_of(s, "twice"));
  CHECK(stat_of(s, "ids") == 1 && stat_of(s, "folder") == 5 && stat_of(s, "start") == 2, "more was asked than it takes:\n%s", s);

  test = "deleted on one side";
  remove(VITA "/New ones/more \"quoted\" 1/a file's no. 1 \u2665.jpg"); remove(VITA "/big one.mp4");
  ask("trash?name=nothing%%20in%%20it.txt");
  sync_it();
  did(0, 0, 1, 2, 0);
  CHECK(same_both() == n - 3, "not three fewer");

  test = "changed on both sides";
  put_file(VITA, "index.csv", 8000, 79, 10);
  ask("trash?name=views.csv"); // (and one gone there that was changed here: it stays)
  put_file(VITA, "views.csv", 300, 80, 10);
  {
    LvReq rq = {.method = "POST", .body = "from the PC", .body_len = 11};
    char u[200];
    uint8_t *b;
    size_t got;
    const char *err;
    snprintf(u, sizeof u, "%s/debug/set?name=index.csv", base);
    CHECK(lv_http_req(http, u, &rq, &b, &got, 1000, NULL, &err) == 200, "it couldn't be changed");
    free(b);
  }
  sync_it();
  did(1, 0, 0, 0, 1);
  s = slurp(VITA "/index (from Drive).csv", &(size_t){0});
  CHECK(s && !strncmp(s, "from the PC", 11), "Drive's copy isn't beside it");
  free(s);
  remove(VITA "/index (from Drive).csv");
  same_both();

  // what goes wrong with Google and the Wi-Fi: it all gets there just the same, and only once
  static const char *const wrong[] = {"429", "rate", "500", "drop", "lost", "401"};
  for (int w = 0; w < (int)(sizeof wrong / sizeof *wrong); w++) {
    char t[80];
    snprintf(t, sizeof t, "going wrong: %s", wrong[w]);
    test = t;
    static const char *const on[] = {"list", "ids", "folder", "put", "get", "trash", "start", "piece"};
    for (int k = 0; k < 8; k++) if (!(!strcmp(wrong[w], "lost") && !strcmp(on[k], "piece"))) ask("fault?on=%s&what=%s&n=1&after=%d", on[k], wrong[w], k > 2 && k < 6 ? 1 : 0);
    char pre[60];
    snprintf(pre, sizeof pre, "Wrong %d/f", w);
    some_files(VITA, pre, 12, 2000 + 100 * (unsigned)w);
    put_file(VITA, "wrong.mp4", 300000 + (size_t)w, 90 + (unsigned)w, 30 + w);
    if (w) { snprintf(pre, sizeof pre, VITA "/Wrong %d", w - 1); gone_dir(pre); }
    sync_it();
    did(13, 0, 0, w ? 12 : 0, 0);
    same_both();
    s = ask("stats");
    CHECK(stat_of(s, "twice") == 0, "%d files are there twice", stat_of(s, "twice"));
    ask("calm");
  }

  test = "downloads going wrong"; // (all of it again on an empty card, a big one cut off half way twice)
  put_file(VITA, "big two.mp4", 900000, 99, 40);
  sync_it();
  n = same_both();
  gone_dir("ux0:data/vault"); gone_dir(DIRP); mkdir(DIRP, 0777);
  ask("stats");
  ask("fault?on=get&what=rate&n=2&after=5"); ask("fault?on=get&what=cut&n=3&after=9"); ask("fault?on=get&what=500&n=2&after=9"); ask("fault?on=get&what=drop&n=2&after=9"); ask("fault?on=get&what=401&n=1&after=4");
  sync_it();
  did(0, n, 0, 0, 0);
  CHECK(same_both() == n, "not all of it");
  ask("calm"); ask("stats");
  remove(VITA "/big two.mp4"); gone_dir(DIRP); mkdir(DIRP, 0777);
  ask("fault?on=get&what=cut&n=2");
  sync_it();
  did(0, 1, 0, 0, 0);
  s = ask("stats");
  CHECK(stat_of(s, "bytes") < 1000000 && stat_of(s, "get") == 3, "a big one wasn't picked up where it broke off: %d bytes in %d goes", stat_of(s, "bytes"), stat_of(s, "get"));
  same_both();

  test = "stopped"; // (part way, then done the next time)
  ask("slow?ms=60");
  some_files(VITA, "Stopped/s", 40, 7000);
  drive_sync(VITA, "Lewd Vault", 1);
  while (drive.state == DRV_SYNCING && drive.done < 8) usleep(1000);
  drive_cancel();
  uint64_t t0 = sceKernelGetProcessTimeWide() - (uint64_t)extra;
  while (drive.state == DRV_SYNCING) usleep(1000);
  double ms = (double)(sceKernelGetProcessTimeWide() - (uint64_t)extra - t0) / 1e3;
  CHECK(ms < 400, "it took %.0f ms to stop", ms);
  CHECK(drive.state == DRV_FAILED && !strcmp(drive.message, "Sync stopped"), "%s", drive.message);
  drive_ended();
  sync_it();
  CHECK(drive.up < 40 && drive.up > 0 && !drive.conflicts, "%d up, %d conflicts", drive.up, drive.conflicts);
  same_both();
  s = ask("stats");
  CHECK(stat_of(s, "twice") == 0, "%d files are there twice", stat_of(s, "twice"));

  test = "several at once"; // (a round trip each: 40 up, and 40 down, in less than half of 40 round trips, the list and all)
  ask("page?n=1000");
  double none = sync_it();
  some_files(VITA, "Many/m", 40, 8000);
  double up = sync_it();
  s = ask("stats");
  CHECK(stat_of(s, "most") >= 3 && stat_of(s, "most") <= 4, "%d at once", stat_of(s, "most"));
  CHECK(up - none < 1.2, "%.2f s for 40 files up", up - none);
  same_both();
  ask("touch?pre=a");
  double down = sync_it();
  CHECK(drive.down >= 40 && !drive.up && !drive.conflicts, "%d down", drive.down);
  down = (down - none) * 40 / (drive.down ? drive.down : 1);
  CHECK(down < 1.2, "%.2f s for 40 files down", down);
  same_both();
  ask("slow?ms=0");

  test = "Drive is full";
  ask("fault?on=put&what=full&n=99");
  some_files(VITA, "Full/u", 6, 9000);
  drive_sync(VITA, "Lewd Vault", 1);
  while (drive.state == DRV_SYNCING) usleep(1000);
  drive_ended();
  CHECK(drive.state == DRV_FAILED && !strcmp(drive.message, FULL), "%s", drive.message);
  ask("calm");
  sync_it(); // (one that had left when it stopped may have got there after all: it isn't sent again)
  CHECK(drive.up > 0 && drive.up <= 6 && !drive.down && !drive.here && !drive.there && !drive.conflicts, "up %d down %d conflicts %d", drive.up, drive.down, drive.conflicts);
  same_both();
  s = ask("stats");
  CHECK(stat_of(s, "twice") == 0, "%d files are there twice", stat_of(s, "twice"));

  test = "signed out";
  drive_sign_out();
  while (drive_side_busy) usleep(1000);
  CHECK(!drive_signed_in() && !strcmp(drive.message, "Signed out of Google Drive"), "%s", drive.message);
  drive_sync(VITA, "Lewd Vault", 1);
  while (drive.state == DRV_SYNCING) usleep(1000);
  CHECK(drive.state == DRV_FAILED && !strcmp(drive.message, "Sign in to Google Drive first"), "%s", drive.message);
  drive_ended();
  lv_net_close();
  if (!bad) printf("drive: ok (60 ms away: nothing new in %.2f s, 40 small files up in %.2f s more, down in %.2f)\n", none, up - none, down);
  return bad != 0;
}
