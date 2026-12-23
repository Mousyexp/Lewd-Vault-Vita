// The Browser's downloads (src/media/stream.c, src/core/net.c) on this PC against tests/net/stand_in.py:
// stream_test http://127.0.0.1:PORT DIR
#pragma GCC diagnostic ignored "-Wunused-function"
#define NET_ONLY_HELP
#include "net_test.c"
#define CLOSING 600 // (less than the app waits)
#include "../src/media/stream.c"

static char keep[2][300];
static int nfind; static const char *found; // (how often a page was read for its file's address; which it gave)
static int find(LvHttp *hh, const char *page, char *out, size_t cap, volatile int *c, const char **e, void *u) {
  uint8_t *b; size_t n;
  nfind++;
  int st = lv_http_get(hh, page, &b, &n, 1000, c, NULL, e);
  free(b);
  if (st != 200) return -1;
  snprintf(out, cap, "%s", found);
  return 0;
}
static int other(const char *u, char *out, size_t cap) { if (!strstr(u, "/missing/")) return -1; snprintf(out, cap, "%s", keep[0]); return 0; }
static long long room = -1;
static long long room_now(void) { return room; }
static LvWant want(const char *key, const char *file) { return (LvWant){key, NULL, file, NULL, NULL, other, "mp4"}; }
static int slot;
static int get(LvWant w) { cancel = 0; int st = lv_stream_get(h, &w, &cancel, NULL, &slot, &err); if (st == 200) lv_stream_checked(slot, 1); return st; }
static int slot_right(int64_t n) { snprintf(path, sizeof path, "%s", lv_stream_path(slot)); int ok = file_right(n); snprintf(path, sizeof path, "%s/file", dir_of); return ok; }
static int there(const char *key) { char p[200]; LvGrow *g = lv_stream_of(key, p, sizeof p); return !g ? 0 : g->done ? 2 : 1; }
static void *cancel_after(void *key) { LvGrow *g; while (!(g = lv_stream_of(key, NULL, 0)) || g->have < 1000000) usleep(1000); cancel = 1; return NULL; }
static int left(LvWant w) { // (let go of after a megabyte or so: a file that stops there, "hold" or "swap")
  pthread_t t;
  cancel = 0;
  pthread_create(&t, NULL, cancel_after, (void *)w.key);
  int st = lv_stream_get(h, &w, &cancel, NULL, &slot, &err);
  pthread_join(t, NULL);
  return st == -1 && there(w.key) == 1 && lv_stream_have(slot) >= 1000000 && slot_right(lv_stream_have(slot));
}
static double real_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void *closes(void *g) { usleep(150000); ((LvGrow *)g)->held = 0; return NULL; }
static void s_turns(void) { // (four in turn; one a player is on is left alone; the one longest not wanted gives way)
  static char u[5][300], z[300];
  for (int k = 0; k < 5; k++) snprintf(u[k], sizeof u[k], "%s", at("plain", 100000 + k));
  snprintf(z, sizeof z, "%s", at("plain", 90000));
  CHECK(get(want("z", z)) == 200, "%s", err);
  LvGrow *gz = lv_stream_of("z", NULL, 0);
  lv_stream_keep(slot, 1); // (being copied from, all along)
  int sz = slot;
  int sa, sb;
  CHECK(!there("a"), "there before it was asked for");
  CHECK(get(want("a", u[0])) == 200 && slot_right(100000) && there("a") == 2, "%s", err); sa = slot;
  CHECK(get(want("a", u[0])) == 200 && slot == sa, "again: another place");
  CHECK(get(want("b", u[1])) == 200 && slot != sa, "%s", err); sb = slot;
  CHECK(get(want("c", u[2])) == 200 && slot != sa && slot != sb && there("a") && there("b"), "%s", err);
  char p[200];
  LvGrow *g = lv_stream_of("a", p, sizeof p);
  g->held = 1; // (played, and longest not wanted after b and c are looked at again)
  there("b"); there("c");
  CHECK(get(want("d", u[3])) == 200 && slot == sb && there("a") == 2 && !there("b"), "d went to %d", slot);
  CHECK(!lv_stream_wipe() && there("a") == 2 && there("z") == 2 && !there("c") && !there("d"), "a wipe with a player on one");
  CHECK(get(want("b", u[1])) == 200 && get(want("c", u[2])) == 200, "%s", err);
  LvGrow *gb = lv_stream_of("b", p, sizeof p), *gc = lv_stream_of("c", p, sizeof p);
  gb->held = gc->held = 1;
  double t0 = real_ms();
  int st = get(want("e", u[4]));
  CHECK(st == -1 && slot == -1 && real_ms() - t0 >= CLOSING - 1 && strstr(err, "closing"), "all played: %d after %.0f ms, %s", st, real_ms() - t0, err);
  pthread_t t;
  pthread_create(&t, NULL, closes, gb);
  CHECK(get(want("e", u[4])) == 200 && there("e") == 2 && !there("b") && there("c") == 2, "one that closes isn't waited for: %s", err);
  pthread_join(t, NULL);
  g->held = gc->held = 0;
  CHECK(!lv_stream_wipe() && there("z") == 2 && gz->done, "one that's read let go");
  lv_stream_keep(sz, 0);
  CHECK(lv_stream_wipe(), "something left");
}
static long sent(const char *u) { // (how much of that file the site has sent)
  char a[400];
  uint8_t *b = NULL; size_t n = 0;
  volatile int no = 0;
  snprintf(a, sizeof a, "%s/sent/0%s", base, u + strlen(base));
  lv_http_get(h, a, &b, &n, 100, &no, NULL, NULL);
  long r = b ? atol((char *)b) : -1;
  free(b);
  return r;
}
static struct { LvWant w; volatile int cancel; int st, slot, later; int64_t have; } beside; // (what a second thread downloads)
static int later_next; // (the next one started there is a save's)
static void *beside_main(void *a) {
  LvHttp *hh = lv_http_new();
  lv_http_set_later(hh, beside.later);
  beside.st = lv_stream_get(hh, &beside.w, &beside.cancel, NULL, &beside.slot, NULL);
  if (beside.st == 200) lv_stream_checked(beside.slot, 1);
  beside.have = lv_stream_have(beside.slot);
  lv_http_free(hh);
  return a;
}
static pthread_t beside_start(const char *key, const char *u) {
  pthread_t t;
  memset(&beside, 0, sizeof beside);
  beside.w = want(key, u);
  beside.later = later_next;
  later_next = 0;
  pthread_create(&t, NULL, beside_main, NULL);
  while (!there(key)) usleep(5000);
  return t;
}
static void *stop_beside(void *a) { usleep(200000); beside.cancel = 1; return a; }
static void s_two(void) { // (one looked at and one saved at the same time, or the same one)
  enum { M = 2500000 };
  char u[300], v[300];
  snprintf(u, sizeof u, "%s", at("slow", M));
  snprintf(v, sizeof v, "%s", at("slow", M + 1));
  pthread_t t = beside_start("a", u);
  int st = get(want("b", v));
  CHECK(st == 200 && slot_right(M + 1), "another: %d, %s", st, err);
  pthread_join(t, NULL);
  slot = beside.slot;
  CHECK(beside.st == 200 && slot_right(M), "the one beside it: %d", beside.st);
  lv_stream_wipe();
  // (the same: waited for, then there, and downloaded once)
  snprintf(u, sizeof u, "%s", at("slow", M));
  t = beside_start("a", u);
  st = get(want("a", u));
  pthread_join(t, NULL);
  CHECK(st == 200 && beside.st == 200 && slot == beside.slot && slot_right(M) && sent(u) == M, "the same: %d and %d, %ld bytes sent", st, beside.st, sent(u));
  lv_stream_wipe();
  // (the first lets go part way: the second goes on from there)
  snprintf(u, sizeof u, "%s", at("slow", M));
  t = beside_start("a", u);
  pthread_t t2;
  pthread_create(&t2, NULL, stop_beside, NULL);
  st = get(want("a", u));
  pthread_join(t, NULL); pthread_join(t2, NULL);
  long out = sent(u);
  CHECK(st == 200 && beside.st == -1 && slot_right(M) && out >= M && out < M + 1500000, "taken over: %d and %d, %ld bytes sent", st, beside.st, out);
  lv_stream_wipe();
  // (the one waiting lets go: the other isn't stopped by that)
  snprintf(u, sizeof u, "%s", at("slow", M));
  t = beside_start("a", u);
  pthread_create(&t2, NULL, cancel_soon, NULL);
  cancel = 0;
  st = lv_stream_get(h, &(LvWant){"a", NULL, u, NULL, NULL, NULL, "mp4"}, &cancel, NULL, &slot, &err);
  pthread_join(t, NULL); pthread_join(t2, NULL);
  CHECK(st == -1 && beside.st == 200 && there("a") == 2 && !lv_stream_busy(), "the one waiting stopped: %d and %d", st, beside.st);
  lv_stream_wipe();
}
static volatile int seen_most;
static void *see(void *a) { while (!*(volatile int *)a) { if (lv_net_watching > seen_most) seen_most = lv_net_watching; usleep(2000); } return NULL; }
static void s_later(void) { // (a save beside one that's watched gives way to it; by itself, or once that's here, it doesn't)
  enum { M = 2500000 };
  char u[300], v[300];
  volatile int over = 0;
  pthread_t t, t2;
  snprintf(u, sizeof u, "%s", at("slow", M));
  snprintf(v, sizeof v, "%s", at("slow", M + 1));
  seen_most = 0;
  later_next = 1;
  t = beside_start("a", u);
  pthread_create(&t2, NULL, see, (void *)&over);
  usleep(100000);
  CHECK(seen_most == 0, "a save's taken for one that's watched");
  int before = nwaits;
  CHECK(before == 0, "it gives way to nothing: %d waits", before);
  int st = get(want("b", v));
  CHECK(st == 200 && slot_right(M + 1) && seen_most == 1 && lv_net_watching == 0, "%d, %d watched at most, %d now, %s", st, seen_most, lv_net_watching, err);
  CHECK(nwaits > 20, "the save didn't give way: %d waits", nwaits);
  pthread_join(t, NULL);
  over = 1;
  pthread_join(t2, NULL);
  slot = beside.slot;
  CHECK(beside.st == 200 && slot_right(M), "the save: %d", beside.st);
  lv_stream_wipe();
}
static void s_stopped(void) { // (let go of part way: what came is kept, it isn't said to have failed, and nothing of it is sent again)
  char u[300], p[200];
  snprintf(u, sizeof u, "%s", at("hold", N));
  CHECK(left(want("a", u)), "%lld bytes, %s", (long long)lv_stream_have(slot), err);
  LvGrow *g = lv_stream_of("a", p, sizeof p);
  int was = slot;
  CHECK(g && !g->failed && !g->done && !lv_stream_busy(), "failed, or still going");
  long before = sent(u);
  int64_t came = lv_stream_have(slot);
  CHECK(get(want("a", u)) == 200 && slot == was && slot_right(N) && there("a") == 2, "on from there: %lld, %s", (long long)lv_stream_have(slot), err);
  CHECK(sent(u) - before <= N - came + 65536 + 20000, "%ld bytes sent for the last %lld", sent(u) - before, (long long)(N - came)); // (the first answer's last piece, 64 KB, may be counted late; sent again, it'd be a megabyte more)
  CHECK(lv_stream_wipe() && !there("a"), "still there after a wipe");
}
static void s_address(void) { // (an address read from a page: used again, and read again when it has run out)
  char page[300], u[300];
  snprintf(page, sizeof page, "%s", at("page", 4));
  snprintf(u, sizeof u, "%s", at("expired", N));
  snprintf(keep[1], sizeof keep[1], "%s", at("plain", N));
  LvWant w = {page, page, NULL, find, NULL, NULL, "mp4"};
  found = u; nfind = 0;
  int st = get(w);
  CHECK(st == 403 && nfind == 2 && lv_stream_have(slot) == 1200000, "%d, %lld bytes, read %d times", st, (long long)lv_stream_have(slot), nfind);
  found = keep[1]; nfind = 0;
  CHECK(get(w) == 200 && nfind == 1 && slot_right(N), "%lld bytes, read %d times, %s", (long long)lv_stream_have(slot), nfind, err);
  lv_stream_wipe();
  for (int old = 0; old < 2; old++) {
    snprintf(keep[1], sizeof keep[1], "%s", at("hold", N));
    CHECK(left(w), "%lld bytes, %s", (long long)lv_stream_have(slot), err);
    nfind = 0;
    if (old) extra += 700000000;
    CHECK(get(w) == 200 && nfind == old && slot_right(N), "%s address: read %d times, %s", old ? "an old" : "a new", nfind, err);
    lv_stream_wipe();
  }
  // (the page's gone)
  char gone[300];
  snprintf(gone, sizeof gone, "%s", at("missing", 10));
  w.key = w.page = gone;
  st = get(w);
  CHECK(st == -1 && strstr(err, "404"), "%d, %s", st, err);
}
static void s_other(void) {
  char u[300], v[300];
  snprintf(keep[0], sizeof keep[0], "%s", at("plain", 50000));
  snprintf(u, sizeof u, "%s", at("missing", N));
  CHECK(get(want("a", u)) == 200 && slot_right(50000), "its other copy: %s", err);
  // (another file there by now: from its start, but not under a player)
  snprintf(v, sizeof v, "%s", at("other", N));
  int st = get(want("b", v));
  CHECK(st == 200 && slot_right(N + 1000), "another file: %d, %lld, %s", st, (long long)lv_stream_have(slot), err);
  snprintf(v, sizeof v, "%s", at("swap", N));
  CHECK(left(want("c", v)), "%lld bytes, %s", (long long)lv_stream_have(slot), err);
  char p[200]; LvGrow *g = lv_stream_of("c", p, sizeof p);
  int64_t came = g->have;
  g->held = 1;
  st = get(want("c", v));
  CHECK(st == -2 && g->have == came && slot_right(came) && g->failed, "another file under a player: %d, %lld", st, (long long)lv_stream_have(slot));
  g->held = 0;
  lv_stream_wipe();
}
static void s_room(void) {
  char u[3][300];
  for (int k = 0; k < 3; k++) snprintf(u[k], sizeof u[k], "%s", at("plain", N));
  lv_stream_room = room_now;
  room = 2000 * MB;
  CHECK(get(want("a", u[0])) == 200 && get(want("b", u[1])) == 200 && there("a"), "%s", err);
  room = 250 * MB;
  CHECK(get(want("c", u[2])) == 200 && !there("a") && !there("b"), "the old ones still there: %s", err);
  lv_stream_wipe();
  room = -1;
}
static void s_end(void) { // (its index at its end: that part ahead of the rest, for its player)
  char u[300], p[200];
  volatile int no = 0;
  snprintf(u, sizeof u, "%s", at("hold", 5000000));
  CHECK(left(want("a", u)), "%lld bytes, %s", (long long)lv_stream_have(slot), err);
  LvGrow *g = lv_stream_of("a", p, sizeof p);
  CHECK(g && !g->tail, "there before it was asked for");
  g->bring(g, 4900000, &no);
  CHECK(g->tail && g->tail_from == 4900000 && g->tail_n == 100000 && right(g->tail, 4900000, 100000), "%lld bytes from %lld", (long long)g->tail_n, (long long)g->tail_from);
  lv_stream_wipe();
}
int main(int argc, char **argv) {
  (void)argc;
  snprintf(base, sizeof base, "%s", argv[1]);
  snprintf(dir_of, sizeof dir_of, "%s", argv[2]);
  snprintf(path, sizeof path, "%s/file", dir_of);
  static const struct { const char *name; void (*f)(void); } T[] = {{"turns", s_turns}, {"two", s_two}, {"later", s_later}, {"stopped", s_stopped}, {"address", s_address}, {"other", s_other}, {"room", s_room}, {"end", s_end}};
  lv_net_base();
  snprintf(path, sizeof path, "%s/play1.webm", dir_of);
  fclose(fopen(path, "w"));
  lv_stream_start(dir_of);
  test = "start";
  CHECK(fopen(path, "r") == NULL, "what an earlier run left is still there");
  snprintf(path, sizeof path, "%s/file", dir_of);
  for (unsigned k = 0; k < sizeof T / sizeof *T; k++) {
    test = T[k].name; nwaits = 0;
    h = lv_http_new(); T[k].f(); lv_http_free(h);
    CHECK(lv_net_watching == 0, "%d still said to be watched", lv_net_watching); // (however it ended)
  }
  if (bad) return 1;
  printf("stream: ok\n");
  return 0;
}
