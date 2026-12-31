// The downloads (src/core/net.c) on this PC against tests/net/stand_in.py, a site that breaks off,
// expires, is busy or sends only whole files: net_test http://127.0.0.1:PORT DIR
// net.c's own waits are cut to a four hundredth.
#include "../src/core/net.c"
#include <fcntl.h>
#include <stdarg.h>
#include <unistd.h>

static volatile int64_t extra; // (the waits not waited)
static volatile int online = 1;
static volatile int back_after = -1; // (offline: that many waits more, then back)
static volatile int nwaits;
uint64_t sceKernelGetProcessTimeWide(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000 + (uint64_t)ts.tv_nsec / 1000 + (uint64_t)extra;
}
int sceKernelDelayThread(unsigned us) {
  nwaits++;
  if (back_after > 0 && --back_after == 0) online = 1;
  usleep(us / 400);
  __sync_fetch_and_add(&extra, us - us / 400);
  return 0;
}
int sceSysmoduleLoadModule(int m) { return 0; }
int sceNetInit(SceNetInitParam *p) { return 0; }
int sceNetCtlInit(void) { return 0; }
int sceNetCtlInetGetState(int *st) { *st = online ? SCE_NETCTL_STATE_CONNECTED : 0; return 0; }
int sceNetCtlInetGetInfo(int code, SceNetCtlInfo *i) { i->rssi_percentage = 71; return code == SCE_NETCTL_INFO_GET_RSSI_PERCENTAGE ? 0 : -1; }
SceUID sceIoOpen(const char *path, int flags, int mode) { return open(path, O_RDONLY); } // (no certificates but t_elsewhere's: plain HTTP here)
int sceIoClose(SceUID f) { return close(f); }
int sceIoRead(SceUID f, void *b, SceSize n) { return (int)read(f, b, n); }
int sceIoPread(SceUID f, void *b, SceSize n, SceOff at) { return (int)pread(f, b, n, (off_t)at); }
SceOff sceIoLseek(SceUID f, SceOff at, int whence) { return lseek(f, at, whence); }

static char base[100], dir_of[200], path[300];
static int bad;
static const char *test;
#define CHECK(x, ...) do { if (!(x)) { fprintf(stderr, "net: %s: ", test); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); bad++; } } while (0)
static uint8_t byte_at(int64_t i) { unsigned o = (unsigned)(i & 65535); return (uint8_t)(o * 167 + (o >> 8) * 31 + 7 + (unsigned)(i >> 16)); }
static int right(const uint8_t *b, int64_t from, int64_t n) { for (int64_t i = 0; i < n; i++) if (b[i] != byte_at(from + i)) { fprintf(stderr, "net: %s: byte %lld is wrong\n", test, (long long)(from + i)); return 0; } return 1; }
static int file_right(int64_t n) {
  FILE *f = fopen(path, "rb");
  if (!f) return 0;
  uint8_t *b = malloc((size_t)n + 2);
  int64_t got = (int64_t)fread(b, 1, (size_t)n + 1, f);
  int ok = got == n && right(b, 0, n);
  if (got != n) fprintf(stderr, "net: %s: %lld bytes in the file, not %lld\n", test, (long long)got, (long long)n);
  free(b); fclose(f);
  return ok;
}
static volatile int cancel, ease;
static volatile int64_t have, total;
static const char *err;
static LvHttp *h;
static char url[300];
static const char *at(const char *what, int64_t n) { static int k; snprintf(url, sizeof url, "%s/%s/%lld/%s%d", base, what, (long long)n, test, k++); return url; }
static const LvReq plain = {.method = NULL};
static int stream(const char *u, int64_t from) { // (into the file, from what's there of it on)
  size_t n = (size_t)from;
  volatile float frac = 0;
  int64_t now, all;
  cancel = 0; nwaits = 0;
  int st = lv_http_req_file(h, u, &plain, path, &n, &cancel, &frac, &err);
  lv_http_progress_bytes(&frac, &now, &all);
  lv_http_progress_reset(&frac);
  have = (int64_t)n; total = all;
  return st;
}
static void here(int64_t n) { // (that much of the file there already, as one let go of leaves it)
  FILE *f = fopen(path, "wb");
  for (int64_t i = 0; f && i < n; i++) fputc(byte_at(i), f);
  if (f) fclose(f);
  have = n; total = 0;
}
enum { N = 3000001 };

static void t_whole(void) {
  CHECK(stream(at("plain", N), 0) == 200 && have == N && total == N && file_right(N), "%lld of %lld, %s", (long long)have, (long long)total, err);
  CHECK(nwaits == 0, "%d waits", nwaits);
  CHECK(stream(at("moved", N), 0) == 200 && have == N && total == N && file_right(N), "after a redirect: %lld of %lld, %s", (long long)have, (long long)total, err);
}
// (a big file handed over as it comes: what `part` was told and given)
typedef struct { int64_t from, at, all, stop, n; int part, began, wrong; char went[300]; } Taken;
static int flow_begins(void *u, int64_t from, int64_t all, int part, const char *went) {
  Taken *k = u;
  k->began++; k->at = from; k->all = all; k->part = part;
  snprintf(k->went, sizeof k->went, "%s", went ? went : "");
  return 1;
}
static int flow_comes(void *u, const uint8_t *b, size_t n) {
  Taken *k = u;
  if (!k->wrong && !right(b, k->at + k->n, (int64_t)n)) k->wrong = 1;
  k->n += (int64_t)n;
  return !k->stop || k->n < k->stop;
}
static volatile int hurry; // (the clock goes a hundred times as fast)
static void *hurries(void *a) { while (hurry) { usleep(1000); __sync_fetch_and_add(&extra, 100000); } return a; }
static LvGot flow(const char *u, int64_t from, int64_t to, Taken *k) {
  LvMany *m = lv_many_new(2);
  LvGot g = {0};
  LvFlow f = {flow_begins, flow_comes, k, &ease};
  CHECK(lv_many_flow(m, u, NULL, from, to, &f, &cancel, k), "not even begun");
  while (!lv_many_next(m, 100, &g)) {}
  CHECK(g.tag == k && !lv_many_running(m), "another one's");
  lv_many_free(m);
  return g;
}
static long opened(void) { // (how many connections the site has seen, the one this is asked on included)
  char a[200];
  uint8_t *b = NULL; size_t n = 0;
  snprintf(a, sizeof a, "%s/opened/0/", base);
  lv_http_get(h, a, &b, &n, 100, NULL, NULL, NULL);
  long r = b ? atol((char *)b) : -1;
  free(b);
  return r;
}
static void t_flow(void) {
  cancel = 0;
  Taken k = {0};
  LvGot g = flow(at("plain", N), 0, 0, &k);
  CHECK(g.st == 206 && k.began == 1 && k.part && k.at == 0 && k.all == N && k.n == N && !k.wrong && !strcmp(k.went, url), "all of it: %d, %lld of %lld, %s", g.st, (long long)k.n, (long long)k.all, g.err);
  // (a part that ends by itself: its connection is the next one's)
  long was = opened();
  k = (Taken){0};
  g = flow(at("plain", N), 1000000, 1200000, &k);
  CHECK(g.st == 206 && k.at == 1000000 && k.all == N && k.n == 200000 && !k.wrong && opened() == was, "a part: %d, %lld from %lld, %ld new connections", g.st, (long long)k.n, (long long)k.at, opened() - was);
  k = (Taken){.stop = 100000};
  g = flow(at("plain", N), 1000000, 0, &k);
  CHECK(g.st == -1 && k.n >= 100000 && k.n < 400000 && !k.wrong && !g.other, "enough of it: %d, %lld", g.st, (long long)k.n);
  k = (Taken){0};
  g = flow(at("moved", N), 5, 0, &k);
  CHECK(g.st == 206 && k.n == N - 5 && !k.wrong && strstr(k.went, "/plain/"), "after a redirect: %d, %lld, went to %s", g.st, (long long)k.n, k.went);
  k = (Taken){0};
  g = flow(at("whole", N), 1000000, 0, &k); // (sends all of it, whatever it's asked for: said so; the first time it breaks off, too)
  CHECK(g.st == -1 && g.again && !k.part && k.at == 0 && k.all == N && k.n == 1200000 && !k.wrong, "a whole file for a part: %d, %lld from %lld", g.st, (long long)k.n, (long long)k.at);
  k = (Taken){0};
  g = flow(at("missing", N), 0, 0, &k);
  CHECK(g.st == 404 && !g.again && !k.began && !k.n, "nothing there: %d, %lld", g.st, (long long)k.n);
  k = (Taken){0};
  const char *u = at("busy", N);
  g = flow(u, 0, 0, &k); // (broken off; then it's busy: never tried again by itself)
  CHECK(g.st == -1 && g.again && k.n == 1200000, "broken off: %d, %lld", g.st, (long long)k.n);
  g = flow(u, 1200000, 0, &k);
  CHECK(g.st == 503 && g.again, "busy: %d", g.st);
  k = (Taken){0};
  g = flow(at("wait", N), 0, 0, &k);
  CHECK(g.st == 429 && g.again && g.wait == 2, "asked to wait: %d, %d s", g.st, g.wait);
}
static void t_eased(void) { // (asked to come slower: half a megabyte a second)
  Taken k = {0};
  ease = 1;
  uint64_t t = sceKernelGetProcessTimeWide();
  LvGot g = flow(at("plain", N), 0, 0, &k);
  t = sceKernelGetProcessTimeWide() - t;
  ease = 0;
  CHECK(g.st == 206 && k.n == N && !k.wrong && t > 5900000 && t < 9000000, "%d, %lld in %d ms", g.st, (long long)k.n, (int)(t / 1000));
}
static void t_held(void) { // (one held back while another comes: nothing of it, and then the rest of it)
  LvMany *m = lv_many_new(2);
  LvGot g;
  Taken a = {0}, b = {0};
  LvFlow fa = {flow_begins, flow_comes, &a, NULL}, fb = {flow_begins, flow_comes, &b, NULL};
  lv_many_flow(m, at("slow", N), NULL, 0, 0, &fa, NULL, &a);
  while (a.n < 200000) lv_many_next(m, 20, &g);
  lv_many_hold(m, &a, 1);
  const int64_t was = a.n;
  CHECK(lv_many_flow(m, at("slow", N), NULL, 0, 1500000, &fb, NULL, &b), "no room for a second");
  while (!lv_many_next(m, 100, &g)) {}
  CHECK(g.tag == &b && g.st == 206 && b.n == 1500000 && !b.wrong, "the other: %d, %lld", g.st, (long long)b.n);
  CHECK(a.n - was <= 300000, "%lld bytes while it was held", (long long)(a.n - was)); // (what was on its way at most)
  lv_many_hold(m, &a, 0);
  while (!lv_many_next(m, 100, &g)) {}
  CHECK(g.tag == &a && g.st == 206 && a.n == N && !a.wrong, "held, and let go on: %d, %lld", g.st, (long long)a.n);
  // (let go of, both: nothing's told of them)
  lv_many_flow(m, at("slow", N), NULL, 0, 0, &fa, NULL, &a);
  lv_many_stop(m, &a);
  CHECK(!lv_many_running(m) && !lv_many_next(m, 0, &g), "still there");
  lv_many_free(m);
}
typedef struct { const char *u; int ok; } Asked;
static void *asks(void *u) { // (another thread's request)
  Asked *a = u;
  LvHttp *hh = lv_http_new();
  uint8_t *b = NULL; size_t n = 0;
  const char *why;
  a->ok = lv_http_get(hh, a->u, &b, &n, 1 << 20, NULL, NULL, &why) == 200 && right(b, 0, (int64_t)n);
  free(b);
  lv_http_free(hh);
  return NULL;
}
static void t_kept(void) { // (connections: kept open, whichever thread's they were; one that's gone without a word given up soon)
  uint8_t *b; size_t n;
  long was = opened();
  for (int k = 0; k < 5; k++) {
    CHECK(lv_http_get(h, at("plain", 20000), &b, &n, 1 << 20, NULL, NULL, &err) == 200 && n == 20000, "%s", err);
    free(b);
    Asked o = {at("plain", 20000), 0};
    pthread_t t;
    pthread_create(&t, NULL, asks, &o);
    pthread_join(t, NULL);
    CHECK(o.ok, "another thread's");
  }
  CHECK(opened() == was, "%ld new connections for ten requests", opened() - was);
  CHECK(lv_net_idle(base) == 1 && lv_net_idle("http://elsewhere.test/") == 0, "%d open to it", lv_net_idle(base));
  CHECK(lv_http_get(h, at("deaf", 100), &b, &n, 1 << 20, NULL, NULL, &err) == 200, "%s", err);
  free(b);
  extra += 5000000;
  pthread_t t;
  hurry = 1;
  pthread_create(&t, NULL, hurries, NULL);
  uint64_t t0 = sceKernelGetProcessTimeWide();
  int st = lv_http_get(h, at("plain", 20000), &b, &n, 1 << 20, NULL, NULL, &err);
  t0 = sceKernelGetProcessTimeWide() - t0;
  hurry = 0;
  pthread_join(t, NULL);
  CHECK(st == 200 && right(b, 0, 20000) && t0 < 16000000, "on a connection that's gone: %d after %d ms, %s", st, (int)(t0 / 1000), err);
  free(b);
  lv_net_close();
  CHECK(lv_net_idle(base) == 0, "closed, and still open");
}
static void t_many(void) { // (several at once: each its own answer, and one that's told to wait does)
  LvMany *m = lv_many_new(3);
  static char u[12][300];
  int n = 0, over = 0, most = 0;
  while (over < 12) {
    while (n < 12 && lv_many_room(m)) { snprintf(u[n], sizeof u[n], "%s", at(n == 7 ? "wait" : n == 9 ? "missing" : "plain", 20000 + n)); CHECK(lv_many_add(m, u[n], NULL, 1 << 20, NULL, u[n]), "not taken"); n++; }
    if (lv_many_running(m) > most) most = lv_many_running(m);
    LvGot g;
    if (!lv_many_next(m, 100, &g)) continue;
    const int k = (int)((char (*)[300])g.tag - u);
    CHECK(k == 9 ? g.st == 404 : g.st == 200 && g.n == (size_t)(20000 + k) && right(g.b, 0, 20000 + k), "%d: %d, %u bytes, %s", k, g.st, (unsigned)g.n, g.err);
    free(g.b);
    over++;
  }
  CHECK(most == 3 && !lv_many_running(m), "%d at once at most", most);
  lv_many_free(m);
}
static void t_waited(void) { // (a place that takes 12 seconds to say anything, asked on a connection from before: waited for when it's known to, on that one)
  uint8_t *b; size_t n;
  lv_net_close();
  CHECK(lv_http_get(h, at("plain", 20000), &b, &n, 1 << 20, NULL, NULL, &err) == 200, "%s", err);
  free(b);
  extra += 3000000; // (it's been idle for that long: given up on after four seconds as a rule)
  LvMany *m = lv_many_new(3);
  const long was = opened();
  extra += 3000000;
  const uint64_t t0 = sceKernelGetProcessTimeWide();
  LvGot g;
  CHECK(lv_many_wait(m, at("thinks", 20000), NULL, 1 << 20, NULL, m), "not taken");
  while (!lv_many_next(m, 100, &g)) {}
  const int ms = (int)((sceKernelGetProcessTimeWide() - t0) / 1000);
  CHECK(g.tag == m && g.st == 200 && g.n == 20000 && right(g.b, 0, 20000), "%d, %u bytes, %s", g.st, (unsigned)g.n, g.err);
  CHECK(ms > 11000 && ms < 15000 && opened() - was <= 1, "after %d ms, %ld new connections", ms, opened() - was);
  free(g.b);
  lv_many_free(m);
}
static void t_later(void) { // (a save's, or a sync's, beside a video being watched: a quarter of a megabyte a second; else at full speed)
  lv_http_set_later(h, 1);
  for (int k = 0; k < 2; k++) {
    lv_net_watching = k;
    uint64_t t = sceKernelGetProcessTimeWide();
    int st = stream(at("plain", N), 0);
    t = sceKernelGetProcessTimeWide() - t;
    CHECK(st == 200 && have == N && file_right(N) && (k ? t > 11900000 && t < 16000000 : t < 4000000), "%s: %d, %lld in %d ms", k ? "beside one" : "alone", st, (long long)have, (int)(t / 1000));
    // (sent, the same: the stand-in says how much came, and whether it's right)
    here(1000000);
    uint8_t *b = NULL; size_t n = 0;
    t = sceKernelGetProcessTimeWide();
    st = lv_http_req(h, at("take", 700000), &(LvReq){.method = "PUT", .body_path = path, .body_off = 300000, .body_n = 700000}, &b, &n, 100, &cancel, &err);
    t = sceKernelGetProcessTimeWide() - t;
    CHECK(st == 200 && b && !strcmp((char *)b, "700000 right") && (k ? t > 2700000 && t < 5000000 : t < 2000000), "sent, %s: %d, '%s' in %d ms", k ? "beside one" : "alone", st, b ? (char *)b : "-", (int)(t / 1000));
    free(b);
  }
  lv_net_watching = 0;
}
static void t_counted(void) { // (what the Wi-Fi check goes by: all that comes and all that's sent, whatever it's for)
  uint8_t *b = NULL, *mem = calloc(1, 200000); size_t n = 0;
  unsigned i = lv_net_in, o = lv_net_out;
  CHECK(stream(at("plain", N), 0) == 200 && lv_net_in - i == (unsigned)N && lv_net_out == o, "came: %u of %d, sent %u", lv_net_in - i, (int)N, lv_net_out - o);
  here(1000000); o = lv_net_out;
  CHECK(lv_http_req(h, at("take", 700000), &(LvReq){.method = "PUT", .body_path = path, .body_off = 300000, .body_n = 700000}, &b, &n, 100, &cancel, &err) == 200 && lv_net_out - o == 700000, "a file sent: %u of 700000", lv_net_out - o);
  free(b); o = lv_net_out;
  CHECK(lv_http_req(h, at("take", 200000), &(LvReq){.body = mem, .body_len = 200000}, &b, &n, 100, &cancel, &err) == 200 && lv_net_out - o == 200000, "from memory: %u of 200000", lv_net_out - o);
  free(b); free(mem);
}
static void t_cut(void) { // (it breaks off three times, two fifths of the rest further each time)
  CHECK(stream(at("cut", N), 0) == 200 && have == N && total == N && file_right(N), "%lld of %lld, %s", (long long)have, (long long)total, err);
}
static void t_rest(void) { // (its start's here from before)
  here(500000);
  CHECK(stream(at("plain", N), have) == 200 && have == N && total == N && file_right(N), "%lld of %lld, %s", (long long)have, (long long)total, err);
  CHECK(nwaits == 0, "%d waits", nwaits);
  here(500000);
  CHECK(stream(at("short", N), have) == 200 && have == N && total == N && file_right(N), "in pieces: %lld of %lld, %s", (long long)have, (long long)total, err); // (a server that never sends more than a little at a time)
}
static void t_whole_only(void) { // (no parts of files there: passed over what's here)
  CHECK(stream(at("whole", N), 0) == 200 && have == N && total == N && file_right(N), "%lld of %lld, %s", (long long)have, (long long)total, err);
  here(500000);
  CHECK(stream(at("whole", N), have) == 200 && have == N && total == N && file_right(N), "the rest: %lld of %lld, %s", (long long)have, (long long)total, err);
}
static void t_answers(void) {
  int st = stream(at("missing", N), 0);
  CHECK(st == 404 && have == 0 && total == 0, "%d, %lld of %lld", st, (long long)have, (long long)total);
  st = stream(at("expired", N), 0); // (what came is kept, and none of the error page is in it)
  CHECK(st == 403 && have == 1200000 && total == N && file_right(1200000), "%d, %lld of %lld", st, (long long)have, (long long)total);
  st = stream(at("busy", N), 0);
  CHECK(st == 200 && have == N && total == N && file_right(N), "busy: %d, %lld of %lld", st, (long long)have, (long long)total);
  st = stream(at("other", N), 0);
  CHECK(st == -2 && have == 0 && total == N, "another file: %d, %lld of %lld", st, (long long)have, (long long)total);
  st = stream(at("nosize", N), 0); // (its length never said, cut off: nothing to tell by)
  CHECK(st == 200 && have == 1200000 && total == 0 && file_right(have), "no length: %d, %lld of %lld", st, (long long)have, (long long)total);
  st = stream(at("dead", N), 0);
  CHECK(st == -1 && have == 1200000 && total == N && file_right(1200000) && nwaits > 250 && nwaits < 400, "for good: %d, %lld of %lld, %d waits", st, (long long)have, (long long)total, nwaits);
}
static void t_offline(void) {
  online = 0; extra += 2000000;
  int st = stream(at("plain", N), 0);
  CHECK(st == -1 && nwaits == 0 && strstr(err, "Offline"), "%d after %d waits, %s", st, nwaits, err);
  // (its start's here, and the Wi-Fi is gone for a minute and a half)
  const char *u = at("plain", N);
  here(500000);
  extra += 2000000; back_after = 900;
  st = stream(u, have);
  CHECK(st == 200 && have == N && file_right(N), "back again: %d, %lld of %lld, %s", st, (long long)have, (long long)total, err);
  here(500000);
  online = 0; extra += 2000000; back_after = -1;
  st = stream(u, have);
  CHECK(st == -1 && have == 500000 && nwaits > 1200 && nwaits < 1700, "gone for good: %d after %d waits", st, nwaits);
  online = 1; extra += 2000000;
}
static void t_cookies(void) { // (a page's cookie goes with its file: on another connection, and after a sleep)
  uint8_t *b; size_t n;
  CHECK(stream(at("cookie", N), 0) == 403, "no cookie, and it came");
  CHECK(lv_http_get(h, at("page", 4), &b, &n, 1000, NULL, NULL, &err) == 200, "%s", err);
  free(b);
  lv_net_close();
  CHECK(stream(at("cookie", N), 0) == 200 && file_right(N), "a new connection: %s", err);
  lv_net_reset();
  here(100000);
  CHECK(stream(at("cookie", N), have) == 200 && file_right(N), "after a sleep: %s", err);
}
static void *cancel_soon(void *a) { usleep(150000); cancel = 1; return NULL; }
static void t_said(void) { // (a search that's sent, "...#lv-json:{...}"; and a site's token, to that site alone and only over https)
  uint8_t *b = NULL;
  size_t n = 0;
  char u[400], say[1200];
  snprintf(u, sizeof u, "%s#lv-json:{\"words\":[\"a#b\"]}", at("said", 0));
  CHECK(lv_http_get(h, u, &b, &n, 4096, NULL, NULL, NULL) == 200 && b && !strcmp((char *)b, "POST|application/json||{\"words\":[\"a#b\"]}"), "%s", b ? (char *)b : "nothing");
  free(b); b = NULL;
  LvMany *m = lv_many_new(4);
  int who = 7;
  CHECK(m && lv_many_add(m, u, NULL, 4096, NULL, &who), "not asked for");
  LvGot g = {0};
  for (int k = 0; k < 200 && !lv_many_next(m, 50, &g); k++) {}
  CHECK(g.st == 200 && g.b && strstr((char *)g.b, "POST|application/json||{") && g.tag == &who, "%d %s", g.st, g.b ? (char *)g.b : "nothing");
  free(g.b);
  lv_many_free(m);
  // (asked for after it, on the same connection: nothing of it left)
  CHECK(lv_http_get(h, at("said", 0), &b, &n, 4096, NULL, NULL, NULL) == 200 && b && !strcmp((char *)b, "GET|||"), "%s", b ? (char *)b : "nothing");
  free(b); b = NULL;
  snprintf(u, sizeof u, "%s#lv-form:words=a+b&page=2", at("said", 0));
  CHECK(lv_http_get(h, u, &b, &n, 4096, NULL, NULL, NULL) == 200 && b && !strcmp((char *)b, "POST|application/x-www-form-urlencoded||words=a+b&page=2"), "%s", b ? (char *)b : "nothing");
  free(b); b = NULL;
  // (no more of a file than its beginning; a site that sends whole ones only sends all of it)
  snprintf(u, sizeof u, "%s#lv-part:5000", at("plain", N));
  CHECK(lv_http_get(h, u, &b, &n, 1u << 20, NULL, NULL, NULL) == 200 && b && n == 5000 && right(b, 0, n), "%u bytes of its beginning", (unsigned)n);
  free(b); b = NULL;
  snprintf(u, sizeof u, "%s#lv-part:5000", at("fromstart", 300000));
  CHECK(lv_http_get(h, u, &b, &n, 64u << 20, NULL, NULL, NULL) == 200 && b && n == 300000 && right(b, 0, n), "%u bytes of a whole one", (unsigned)n);
  free(b); b = NULL;
  lv_http_set_bearer("127.0.0.1", "secret");
  CHECK(lv_http_get(h, at("said", 0), &b, &n, 4096, NULL, NULL, NULL) == 200 && b && !strstr((char *)b, "secret"), "in the clear: %s", b ? (char *)b : "nothing");
  free(b);
  lv_http_set_bearer("api.a.test", "secret");
  CHECK(bearer_to("https://api.a.test/v2/x", say, sizeof say) && !strcmp(say, "Authorization: Bearer secret"), "%s", say);
  CHECK(!bearer_to("http://api.a.test/v2/x", say, sizeof say) && !bearer_to("https://api.a.test.b.test/x", say, sizeof say) && !bearer_to("https://media.a.test/x", say, sizeof say), "told somebody else");
  lv_http_set_bearer(NULL, NULL);
  CHECK(!bearer_to("https://api.a.test/v2/x", say, sizeof say), "still said");
}
static int looked(const char *name) { // (how often its address was asked for over https)
  char u[300];
  uint8_t *b = NULL;
  size_t n = 0;
  snprintf(u, sizeof u, "%s/looked/0/%s", base, name);
  const int k = lv_http_get(h, u, &b, &n, 100, NULL, NULL, NULL) == 200 && b ? atoi((char *)b) : -1;
  free(b);
  return k;
}
static int from_host(const char *how, const char *host, const char *what, const char **err) {
  char u[300];
  uint8_t *b = NULL;
  size_t n = 0;
  snprintf(u, sizeof u, "%s://%s%s/plain/70000/%s", how, host, strrchr(base, ':'), what);
  const int st = lv_http_get(h, u, &b, &n, 1 << 20, NULL, NULL, err);
  CHECK(st != 200 || (n == 70000 && right(b, 0, 70000)), "%s: %u bytes", u, (unsigned)n);
  free(b);
  return st;
}
static void t_elsewhere(void) { // (a host the network's name server doesn't know: its address from elsewhere, over https; its certificate checked as ever)
  uint8_t *b = NULL;
  size_t n = 0;
  char u[300];
  static char pem[640], dns[2][300];
  const char *err = "";
  setenv("no_proxy", "*", 1);
  snprintf(u, sizeof u, "%s/cert/0/x", base);
  CHECK(lv_http_get(h, u, &b, &n, 8000, NULL, NULL, NULL) == 200 && b && n > 100, "no certificate");
  snprintf(pem, sizeof pem, "%s/ca.pem", dir_of);
  FILE *f = fopen(pem, "wb");
  if (f && b) { fwrite(b, 1, n, f); fclose(f); }
  free(b);
  snprintf(cafile, sizeof cafile, "%s", pem);
  ca_tried = 0;
  snprintf(dns[0], sizeof dns[0], "https://127.0.0.1%s/dns-query", strrchr(base, ':'));
  snprintf(dns[1], sizeof dns[1], "https://127.0.0.1:1/dns-query");
  outside[0] = dns[1]; outside[1] = dns[0]; // (the first doesn't answer: the second does)
  CHECK(from_host("http", "far.test", "a", &err) == 200 && looked("far.test") >= 1, "%s", err);
  CHECK(out_by("http://far.test:1") == 0 && out_by((snprintf(u, sizeof u, "http://far.test%s/x", strrchr(base, ':')), u)) == 2, "not kept: %d", out_by(u));
  CHECK(from_host("http", "far.test", "b", &err) == 200, "%s", err);
  outside[0] = dns[0];
  CHECK(from_host("https", "far.test", "c", &err) == 200, "over https: %s", err);
  // (a certificate that isn't its own: never taken, wherever its address is from)
  char said[200];
  const int st = from_host("https", "wrong.test", "d", &err);
  snprintf(said, sizeof said, "%s", err); // (err is this thread's: the next request clears it)
  CHECK(st == -1 && looked("wrong.test") == 1 && !strstr(said, "found"), "%d, asked for %d times: %s", st, looked("wrong.test"), said);
  // (one that's nowhere: said so, and not asked for again for a while)
  CHECK(from_host("http", "gone.test", "e", &err) == -1 && !strcmp(err, "gone.test can't be found: it's gone, or this network blocks it"), "%s", err);
  const int k = looked("gone.test");
  CHECK(k >= 1 && from_host("http", "gone.test", "f", &err) == -1 && looked("gone.test") == k, "%d, then %d", k, looked("gone.test"));
}
static void t_cancel(void) {
  pthread_t t;
  pthread_create(&t, NULL, cancel_soon, NULL);
  uint64_t t0 = sceKernelGetProcessTimeWide();
  int st = stream(at("slow", 60000000), 0);
  CHECK(st == -1 && have > 0 && have < 60000000 && file_right(have) && sceKernelGetProcessTimeWide() - t0 < 1500000, "%d, %lld", st, (long long)have);
  pthread_join(t, NULL);
}
#ifndef NET_ONLY_HELP // (stream_test.c has its own)
// (net_test SITE DIR [its name]: one of them, or all; net_test list: their names)
int main(int argc, char **argv) {
  static const struct { const char *name; void (*f)(void); } T[] = {
    {"whole", t_whole}, {"eased", t_eased}, {"later", t_later}, {"counted", t_counted}, {"cut", t_cut}, {"rest", t_rest}, {"whole_only", t_whole_only}, {"answers", t_answers},
    {"offline", t_offline}, {"cookies", t_cookies}, {"flow", t_flow}, {"held", t_held}, {"kept", t_kept}, {"many", t_many}, {"waited", t_waited}, {"said", t_said}, {"elsewhere", t_elsewhere}, {"cancel", t_cancel}};
  if (argc == 2) { for (unsigned k = 0; k < sizeof T / sizeof *T; k++) puts(T[k].name); return 0; }
  snprintf(base, sizeof base, "%s", argv[1]);
  snprintf(dir_of, sizeof dir_of, "%s", argv[2]);
  snprintf(path, sizeof path, "%s/file", dir_of);
  lv_net_base();
  for (unsigned k = 0; k < sizeof T / sizeof *T; k++) {
    if (argc > 3 && strcmp(argv[3], T[k].name)) continue;
    test = T[k].name;
    h = lv_http_new();
    T[k].f();
    lv_http_free(h);
    remove(path);
  }
  if (bad) return 1;
  printf("net: ok\n");
  return 0;
}
#endif
