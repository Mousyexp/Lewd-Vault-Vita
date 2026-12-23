// The downloads (src/core/net.c) on this PC against tests/net/stand_in.py, a site that breaks off,
// expires, is busy or sends only whole files: net_test http://127.0.0.1:PORT DIR
// net.c's own waits are cut to a four hundredth.
#include "../src/core/net.c"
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
SceUID sceIoOpen(const char *path, int flags, int mode) { return -1; } // (no certificates: plain HTTP here)
int sceIoClose(SceUID f) { return 0; }
int sceIoRead(SceUID f, void *b, SceSize n) { return -1; }
SceOff sceIoLseek(SceUID f, SceOff at, int whence) { return -1; }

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
static int stream(const char *u, int64_t from) {
  if (!from) have = total = 0;
  cancel = 0; nwaits = 0;
  return lv_http_stream_file(h, u, path, from, 100u << 20, &cancel, NULL, &have, &total, &ease, &err);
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
static void t_eased(void) { // (asked to come slower: half a megabyte a second)
  ease = 1;
  uint64_t t = sceKernelGetProcessTimeWide();
  int st = stream(at("plain", N), 0);
  t = sceKernelGetProcessTimeWide() - t;
  ease = 0;
  CHECK(st == 200 && have == N && file_right(N) && t > 5900000 && t < 9000000, "%d, %lld in %d ms", st, (long long)have, (int)(t / 1000));
}
static void t_later(void) { // (a save's, or a sync's, beside a video being watched: a quarter of a megabyte a second; else at full speed)
  lv_http_set_later(h, 1);
  for (int k = 0; k < 2; k++) {
    lv_net_watching = k;
    uint64_t t = sceKernelGetProcessTimeWide();
    int st = stream(at("plain", N), 0);
    t = sceKernelGetProcessTimeWide() - t;
    CHECK(st == 200 && have == N && file_right(N) && (k ? t > 11900000 && t < 16000000 : t < 1000000), "%s: %d, %lld in %d ms", k ? "beside one" : "alone", st, (long long)have, (int)(t / 1000));
    // (sent, the same: the stand-in says how much came, and whether it's right)
    here(1000000);
    uint8_t *b = NULL; size_t n = 0;
    t = sceKernelGetProcessTimeWide();
    st = lv_http_req(h, at("take", 700000), &(LvReq){.method = "PUT", .body_path = path, .body_off = 300000, .body_n = 700000}, &b, &n, 100, &cancel, &err);
    t = sceKernelGetProcessTimeWide() - t;
    CHECK(st == 200 && b && !strcmp((char *)b, "700000 right") && (k ? t > 2700000 && t < 5000000 : t < 1000000), "sent, %s: %d, '%s' in %d ms", k ? "beside one" : "alone", st, b ? (char *)b : "-", (int)(t / 1000));
    free(b);
  }
  lv_net_watching = 0;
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
  CHECK(st == -2 && have == 1200000 && total == N && file_right(1200000), "another file: %d, %lld of %lld", st, (long long)have, (long long)total);
  st = stream(at("nosize", N), 0); // (its length never said, cut off: nothing to tell by)
  CHECK(st == 200 && have == total && file_right(have), "no length: %d, %lld of %lld", st, (long long)have, (long long)total);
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
static void t_cookies(void) { // (a page's cookie goes with its file: on this connection, a new one, and after a sleep)
  uint8_t *b; size_t n;
  CHECK(stream(at("cookie", N), 0) == 403, "no cookie, and it came");
  CHECK(lv_http_get(h, at("page", 4), &b, &n, 1000, NULL, NULL, &err) == 200, "%s", err);
  free(b);
  lv_http_drop(h);
  CHECK(stream(at("cookie", N), 0) == 200 && file_right(N), "a new connection: %s", err);
  lv_net_reset();
  here(100000);
  CHECK(stream(at("cookie", N), have) == 200 && file_right(N), "after a sleep: %s", err);
}
static void t_part(void) {
  uint8_t *b; size_t n;
  int st = lv_http_get_part(h, at("plain", N), N - 70000, N - 1, &b, &n, NULL, &err);
  CHECK(st == 206 && n == 70000 && right(b, N - 70000, 70000), "%d, %u bytes, %s", st, (unsigned)n, err);
  free(b);
  st = lv_http_get_part(h, at("whole", N), N - 70000, N - 1, &b, &n, NULL, &err);
  CHECK(st != 206 && !b, "a whole file for a part: %d", st);
}
static void *cancel_soon(void *a) { usleep(150000); cancel = 1; return NULL; }
static void t_cancel(void) {
  pthread_t t;
  pthread_create(&t, NULL, cancel_soon, NULL);
  uint64_t t0 = sceKernelGetProcessTimeWide();
  int st = stream(at("slow", 60000000), 0);
  CHECK(st == -1 && have > 0 && have < 60000000 && file_right(have) && sceKernelGetProcessTimeWide() - t0 < 1500000, "%d, %lld", st, (long long)have);
  pthread_join(t, NULL);
}
#ifndef NET_ONLY_HELP // (stream_test.c has its own)
int main(int argc, char **argv) {
  snprintf(base, sizeof base, "%s", argv[1]);
  snprintf(dir_of, sizeof dir_of, "%s", argv[2]);
  snprintf(path, sizeof path, "%s/file", dir_of);
  static const struct { const char *name; void (*f)(void); } T[] = {
    {"whole", t_whole}, {"eased", t_eased}, {"later", t_later}, {"cut", t_cut}, {"rest", t_rest}, {"whole_only", t_whole_only}, {"answers", t_answers},
    {"offline", t_offline}, {"cookies", t_cookies}, {"part", t_part}, {"cancel", t_cancel}};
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
