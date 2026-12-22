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
static volatile int cancel;
static volatile int64_t have, total;
static const char *err;
static LvHttp *h;
static char url[300];
static const char *at(const char *what, int64_t n) { static int k; snprintf(url, sizeof url, "%s/%s/%lld/%s%d", base, what, (long long)n, test, k++); return url; }
static int stream(const char *u, int64_t from, int64_t upto) {
  if (!from) have = total = 0;
  cancel = 0; nwaits = 0;
  return lv_http_stream_file(h, u, path, from, upto, 100u << 20, &cancel, NULL, &have, &total, &err);
}
enum { N = 3000001 };

static void t_whole(void) {
  CHECK(stream(at("plain", N), 0, 0) == 200 && have == N && total == N && file_right(N), "%lld of %lld, %s", (long long)have, (long long)total, err);
  CHECK(stream(at("moved", N), 0, 0) == 200 && have == N && total == N && file_right(N), "after a redirect: %lld of %lld, %s", (long long)have, (long long)total, err);
}
static void t_cut(void) { // (it breaks off three times, two fifths of the rest further each time)
  CHECK(stream(at("cut", N), 0, 0) == 200 && have == N && total == N && file_right(N), "%lld of %lld, %s", (long long)have, (long long)total, err);
}
static void t_parts(void) { // (its start now, the rest later)
  const char *u = at("plain", N);
  CHECK(stream(u, 0, 500000) == 206 && have == 500000 && total == N && file_right(500000), "the start: %lld of %lld, %s", (long long)have, (long long)total, err);
  CHECK(stream(u, have, 900000) == 206 && have == 900000 && total == N && file_right(900000), "a little more: %lld of %lld, %s", (long long)have, (long long)total, err);
  CHECK(stream(u, have, 0) == 200 && have == N && file_right(N), "the rest: %lld of %lld, %s", (long long)have, (long long)total, err);
  CHECK(nwaits == 0, "%d waits", nwaits);
  u = at("plain", 20000);
  CHECK(stream(u, 0, 500000) == 200 && have == 20000 && total == 20000 && file_right(20000), "a small one: %lld of %lld, %s", (long long)have, (long long)total, err);
  u = at("short", N); // (a server that never sends more than a little at a time)
  CHECK(stream(u, 0, 500000) == 206 && have == 500000 && stream(u, have, 0) == 200 && have == N && file_right(N), "in pieces: %lld of %lld, %s", (long long)have, (long long)total, err);
}
static void t_whole_only(void) { // (no parts of files there: passed over what's here)
  const char *u = at("whole", N);
  CHECK(stream(u, 0, 0) == 200 && have == N && total == N && file_right(N), "%lld of %lld, %s", (long long)have, (long long)total, err);
  u = at("whole", N);
  int st = stream(u, 0, 500000);
  CHECK(st == 206 && have >= 500000 && have < 900000 && total == N && file_right(have), "the start: %d, %lld of %lld, %s", st, (long long)have, (long long)total, err);
  CHECK(stream(u, have, 0) == 200 && have == N && file_right(N), "the rest: %lld of %lld, %s", (long long)have, (long long)total, err);
}
static void t_answers(void) {
  int st = stream(at("missing", N), 0, 0);
  CHECK(st == 404 && have == 0 && total == 0, "%d, %lld of %lld", st, (long long)have, (long long)total);
  st = stream(at("expired", N), 0, 0); // (what came is kept, and none of the error page is in it)
  CHECK(st == 403 && have == 1200000 && total == N && file_right(1200000), "%d, %lld of %lld", st, (long long)have, (long long)total);
  st = stream(at("busy", N), 0, 0);
  CHECK(st == 200 && have == N && total == N && file_right(N), "busy: %d, %lld of %lld", st, (long long)have, (long long)total);
  st = stream(at("other", N), 0, 0);
  CHECK(st == -2 && have == 1200000 && total == N && file_right(1200000), "another file: %d, %lld of %lld", st, (long long)have, (long long)total);
  st = stream(at("nosize", N), 0, 0); // (its length never said, cut off: nothing to tell by)
  CHECK(st == 200 && have == total && file_right(have), "no length: %d, %lld of %lld", st, (long long)have, (long long)total);
  st = stream(at("dead", N), 0, 0);
  CHECK(st == -1 && have == 1200000 && total == N && file_right(1200000) && nwaits > 250 && nwaits < 400, "for good: %d, %lld of %lld, %d waits", st, (long long)have, (long long)total, nwaits);
}
static void t_offline(void) {
  online = 0; extra += 2000000;
  int st = stream(at("plain", N), 0, 0);
  CHECK(st == -1 && nwaits == 0 && strstr(err, "Offline"), "%d after %d waits, %s", st, nwaits, err);
  // (its start's here, and the Wi-Fi is gone for a minute and a half)
  online = 1; extra += 2000000;
  const char *u = at("plain", N);
  CHECK(stream(u, 0, 500000) == 206, "%s", err);
  online = 0; extra += 2000000; back_after = 900;
  st = stream(u, have, 0);
  CHECK(st == 200 && have == N && file_right(N), "back again: %d, %lld of %lld, %s", st, (long long)have, (long long)total, err);
  CHECK(stream(u, 0, 500000) == 206, "%s", err);
  online = 0; extra += 2000000; back_after = -1;
  st = stream(u, have, 0);
  CHECK(st == -1 && have == 500000 && nwaits > 1200 && nwaits < 1700, "gone for good: %d after %d waits", st, nwaits);
  online = 1; extra += 2000000;
}
static void t_cookies(void) { // (a page's cookie goes with its file: on this connection, a new one, and after a sleep)
  uint8_t *b; size_t n;
  CHECK(stream(at("cookie", N), 0, 0) == 403, "no cookie, and it came");
  CHECK(lv_http_get(h, at("page", 4), &b, &n, 1000, NULL, NULL, &err) == 200, "%s", err);
  free(b);
  lv_http_drop(h);
  const char *u = at("cookie", N);
  CHECK(stream(u, 0, 100000) == 206, "a new connection: %s", err);
  lv_net_reset();
  CHECK(stream(u, have, 0) == 200 && file_right(N), "after a sleep: %s", err);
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
  int st = stream(at("slow", 60000000), 0, 0);
  CHECK(st == -1 && have > 0 && have < 60000000 && file_right(have) && sceKernelGetProcessTimeWide() - t0 < 1500000, "%d, %lld", st, (long long)have);
  pthread_join(t, NULL);
}
#ifndef NET_ONLY_HELP // (stream_test.c has its own)
int main(int argc, char **argv) {
  snprintf(base, sizeof base, "%s", argv[1]);
  snprintf(dir_of, sizeof dir_of, "%s", argv[2]);
  snprintf(path, sizeof path, "%s/file", dir_of);
  static const struct { const char *name; void (*f)(void); } T[] = {
    {"whole", t_whole}, {"cut", t_cut}, {"parts", t_parts}, {"whole_only", t_whole_only}, {"answers", t_answers},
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
