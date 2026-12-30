// The Browser's downloads (src/media/stream.c, src/core/net.c) on this PC against tests/net/stand_in.py:
// stream_test http://127.0.0.1:PORT DIR
#pragma GCC diagnostic ignored "-Wunused-function"
#define NET_ONLY_HELP
#include "net_test.c"
#define CLOSING 600 // (less than the app waits)
#define SILENT 30
#define SILENT_FIRST 3
#define ROLL_LEAST 2 // (a small room will do here)
#define ROOM_LEAST 2
#include "../src/media/stream.c"
#include "../src/media/ahead.h"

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
static int slot_right(int64_t n) { // (its first n bytes are here and right, read the way the app does, and it's no longer than that when it's all of it)
  const int fd = open(lv_stream_path(slot), O_RDONLY);
  uint8_t *b = malloc(300001);
  int ok = fd >= 0 && lv_stream_have(slot) == n && lv_stream_size(slot) >= n;
  if (!ok) fprintf(stderr, "net: %s: %lld here of %lld, not %lld\n", test, (long long)lv_stream_have(slot), (long long)lv_stream_size(slot), (long long)n);
  for (int64_t p = 0; ok && p < n;) {
    const int k = lv_stream_read(slot, fd, p, b, n - p < 300001 ? (int)(n - p) : 300001);
    ok = k > 0 && right(b, p, k);
    p += k;
  }
  free(b);
  if (fd >= 0) close(fd);
  return ok;
}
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
static struct { LvWant w; volatile int cancel; int st, slot, later; int64_t have; char why[LV_WHY]; } beside; // (what a second thread downloads)
static int later_next; // (the next one started there is a save's)
static void *beside_main(void *a) {
  LvHttp *hh = lv_http_new();
  lv_http_set_later(hh, beside.later);
  const char *why = NULL;
  beside.st = lv_stream_get(hh, &beside.w, &beside.cancel, NULL, &beside.slot, &why);
  snprintf(beside.why, sizeof beside.why, "%s", why ? why : "");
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
// (as a player reads: what's here, and what isn't yet is waited for. How long until the first of it came, in ms)
static double reads(LvGrow *g, int fd, int64_t from, int64_t n) {
  uint8_t *b = malloc(65536);
  const double t0 = real_ms();
  double first = -1;
  for (int64_t p = from; p < from + n;) {
    if (real_ms() - t0 > 20000) { CHECK(0, "nothing at %lld for 20 s", (long long)p); break; }
    const int k = g->read(g, fd, p, b, from + n - p < 65536 ? (int)(from + n - p) : 65536);
    if (k < 0) { CHECK(0, "the card failed"); break; }
    if (!k) { g->wait(g, p, 500); continue; }
    if (first < 0) first = real_ms() - t0;
    if (!right(b, p, k)) bad++;
    p += k;
  }
  free(b);
  return first;
}
static int fd_of; // (the one a player's on)
static LvGrow *player(const char *key) { // (on it from now on)
  char p[200];
  LvGrow *g;
  while (!(g = lv_stream_of(key, p, sizeof p))) usleep(1000);
  g->held = 1;
  fd_of = open(p, O_RDONLY);
  return g;
}
static void player_off(LvGrow *g) { g->held = 0; close(fd_of); }
static void ends(pthread_t t, int64_t n, const char *what) { // (all of it's here in the end, and right)
  pthread_join(t, NULL);
  slot = beside.slot;
  CHECK(beside.st == 200 && slot_right(n), "%s: %d, %lld of it, %s", what, beside.st, (long long)beside.have, beside.why);
}
static int spans_now(LvGrow *g, int64_t (*ab)[2]) { int n; while ((n = g->here(g, ab, LV_PIECES)) < 0) usleep(1000); return n; } // (below 0: it can't be said just then)
static void s_jumps(void) { // (gone to where nothing's here: that comes first, what was left out after it)
  enum { M = 13000000 }; // (four seconds of it)
  for (int k = 0; k < 2; k++) { // (and once at a site whose addresses are good one time only)
    char u[300];
    snprintf(u, sizeof u, "%s", at(k ? "moves" : "slow", M));
    pthread_t t = beside_start("a", u);
    LvGrow *g = player("a");
    double a = reads(g, fd_of, 0, 300000);
    g->jump(g, 10000000);
    double b = reads(g, fd_of, 10000000, 500000);
    g->jump(g, -1);
    double c = reads(g, fd_of, 5000000, 500000);
    CHECK(a < 400 && b < 700 && c < 700, "%d: %.0f ms to its start, %.0f to a place far on, %.0f back to one", k, a, b, c);
    int64_t ab[LV_PIECES][2];
    int n = spans_now(g, ab);
    CHECK(n == 3 && ab[0][0] == 0 && ab[1][0] == 5000000 && ab[2][0] == 10000000, "%d pieces here", n);
    player_off(g);
    ends(t, M, "jumps");
    if (!k) CHECK(sent(u) < M + 3000000, "%ld bytes sent for %d", sent(u), M);
    lv_stream_wipe();
  }
}
static void s_index(void) { // (an MP4 whose index comes after everything else: that's the first thing here)
  enum { M = 13000000 };
  char u[300];
  snprintf(u, sizeof u, "%s", at("mp4", M));
  pthread_t t = beside_start("a", u);
  LvGrow *g = player("a");
  usleep(500000); // (its player isn't there yet)
  CHECK(g->reach(g, M - 100000) == M, "not here after half a second");
  double a = reads(g, fd_of, M - 100000, 100000);
  reads(g, fd_of, 24, 300000);
  CHECK(a < 20, "%.0f ms", a);
  player_off(g);
  pthread_join(t, NULL);
  slot = beside.slot;
  CHECK(beside.st == 200 && lv_stream_have(slot) == M && sent(u) < M + 1000000, "%d, %lld, %ld bytes sent", beside.st, (long long)lv_stream_have(slot), sent(u));
  lv_stream_wipe();
}
static void s_mute(void) { // (it goes quiet, and its connection stays open: another one's asked)
  char u[300];
  snprintf(u, sizeof u, "%s", at("mute", N));
  double t0 = real_ms();
  pthread_t t = beside_start("a", u);
  LvGrow *g = player("a");
  g->lead = 0;
  reads(g, fd_of, 0, N);
  t0 = real_ms() - t0;
  player_off(g);
  ends(t, N, "gone quiet");
  CHECK(t0 > 1000 && t0 < 3500, "%.0f ms", t0);
  lv_stream_wipe();
}
static void s_alone(void) { // (a site that turns down a second connection: one at a time)
  enum { M = 9000000 };
  char u[300];
  snprintf(u, sizeof u, "%s", at("one", M));
  pthread_t t = beside_start("a", u);
  LvGrow *g = player("a");
  reads(g, fd_of, 0, 300000);
  g->jump(g, 7000000);
  double a = reads(g, fd_of, 7000000, 300000);
  CHECK(a < 1500, "%.0f ms to a place far on", a);
  player_off(g);
  ends(t, M, "one at a time");
  lv_stream_wipe();
}
static void s_whole(void) { // (a site that sends whole files only: from its start on, and from there again when it was let go of)
  enum { M = 5000000 };
  char u[300];
  snprintf(u, sizeof u, "%s", at("slowwhole", M));
  CHECK(left(want("a", u)), "%s", err);
  pthread_t t = beside_start("a", u);
  LvGrow *g = player("a");
  reads(g, fd_of, 0, 300000);
  CHECK(!g->whole, "said before a part was asked for");
  g->jump(g, 4000000);
  reads(g, fd_of, 4000000, 300000); // (it comes in its turn)
  CHECK(g->whole, "not said");
  int64_t ab[LV_PIECES][2];
  int n = g->here(g, ab, LV_PIECES);
  CHECK(n == 1, "%d pieces here", n);
  player_off(g);
  ends(t, M, "whole files only");
  lv_stream_wipe();
  // (one that sends parts, but all of it when it's asked for from its start, and twice in passing besides)
  snprintf(u, sizeof u, "%s", at("fromstart", M));
  t = beside_start("c", u);
  g = player("c");
  reads(g, fd_of, 0, 300000);
  g->jump(g, 4000000);
  double ms = reads(g, fd_of, 4000000, 300000);
  CHECK(ms < 1200 && !g->whole && g->have < 2500000, "%.0f ms to a place far on, %lld here", ms, (long long)g->have);
  player_off(g);
  ends(t, M, "all of it from its start");
  lv_stream_wipe();
  // (its length never said: what came until it was over is all of it)
  snprintf(u, sizeof u, "%s", at("nosize", N));
  CHECK(get(want("b", u)) == 200 && lv_stream_have(slot) == 1200000 && lv_stream_size(slot) == 1200000, "no length: %lld, %s", (long long)lv_stream_have(slot), err);
  lv_stream_wipe();
}
static void s_breaks(void) { // (cut off again and again; sent a little at a time; busy; the Wi-Fi gone for a while, and for good)
  static const char *const what[] = {"cut", "short", "busy"};
  char u[300];
  for (int k = 0; k < 3; k++) {
    snprintf(u, sizeof u, "%s", at(what[k], N));
    CHECK(get(want(what[k], u)) == 200 && slot_right(N), "%s: %s", what[k], err);
  }
  lv_stream_wipe();
  for (int k = 0; k < 2; k++) {
    snprintf(u, sizeof u, "%s", at("cut", N));
    pthread_t t = beside_start("a", u);
    LvGrow *g = player("a");
    while (g->have < 100000) usleep(200);
    online = 0; back_after = k ? -1 : 600; extra += 2000000;
    pthread_join(t, NULL);
    slot = beside.slot;
    if (!k) CHECK(beside.st == 200 && slot_right(N), "Wi-Fi back again: %d, %s", beside.st, beside.why);
    else CHECK(beside.st == -1 && g->failed && !g->done && lv_stream_have(slot) >= 1200000 && strstr(beside.why, "Offline"), "Wi-Fi gone for good: %d, %lld, %s", beside.st, (long long)lv_stream_have(slot), beside.why);
    online = 1; extra += 2000000;
    player_off(g);
    if (!k) lv_stream_wipe();
  }
  CHECK(get(want("a", u)) == 200 && slot_right(N), "asked for again: %s", err);
  lv_stream_wipe();
}
static void s_about(void) { // (a player that goes everywhere, and one that reads at two places in turn: whatever they do, it's all right in the end)
  enum { M = 9000000 };
  unsigned r = 12345;
  char u[300];
  for (int k = 0; k < 2; k++) {
    snprintf(u, sizeof u, "%s", at(k ? "plain" : "slow", M));
    pthread_t t = beside_start("a", u);
    LvGrow *g = player("a");
    for (int j = 0; j < 40 && !g->done; j++) {
      r = r * 1103515245u + 12345u;
      const int64_t p = (r >> 8) % (M - 200000);
      if (j & 1) g->jump(g, j & 2 ? p : -1);
      reads(g, fd_of, p, 1 + (r >> 4) % 150000);
      if (j % 7 == 3) g->wake(g);
    }
    player_off(g);
    ends(t, M, "everywhere");
    CHECK(sl[slot].nspans == 1 && sent(u) < 5 * M, "%d pieces, %ld bytes sent", sl[slot].nspans, sent(u));
    lv_stream_wipe();
  }
  snprintf(u, sizeof u, "%s", at("slow", M));
  pthread_t t = beside_start("a", u);
  LvGrow *g = player("a");
  double most = 0;
  for (int64_t p = 0; p < 2000000; p += 60000) {
    double a = reads(g, fd_of, p, 60000), b = reads(g, fd_of, 5000000 + p / 8, 7500);
    if (p && a > most) most = a;
    if (p && b > most) most = b;
  }
  pthread_mutex_lock(&bx);
  const int pieces = sl[beside.slot].nspans;
  pthread_mutex_unlock(&bx);
  CHECK(most < 400 && pieces <= 3, "two places in turn: waited %.0f ms, %d pieces", most, pieces);
  player_off(g);
  ends(t, M, "two places");
  lv_stream_wipe();
}
// ---- only a few pictures of each: the cards' moving previews ----
static struct Few { LvWant w; volatile int cancel, taken, enough; int st, slot; char why[LV_WHY]; } fews[3];
static void *few_main(void *a) {
  struct Few *f = a;
  LvHttp *hh = lv_http_new();
  const char *why = NULL;
  lv_http_set_later(hh, 1);
  f->st = lv_stream_get(hh, &f->w, &f->cancel, NULL, &f->slot, &why);
  snprintf(f->why, sizeof f->why, "%s", why ? why : "");
  if (f->st == 200) lv_stream_checked(f->slot, 1);
  lv_http_free(hh);
  return NULL;
}
static pthread_t few_start(int k, const char *key, const char *u, int64_t most) {
  pthread_t t;
  memset(&fews[k], 0, sizeof fews[k]);
  fews[k].w = want(key, u);
  fews[k].w.little = most; fews[k].w.taken = &fews[k].taken; fews[k].w.enough = &fews[k].enough;
  pthread_create(&t, NULL, few_main, &fews[k]);
  return t;
}
static LvGrow *few_reader(const char *key) {
  char p[200];
  LvGrow *g;
  while (!(g = lv_stream_few(key, p, sizeof p))) usleep(1000);
  g->held = 1;
  fd_of = open(p, O_RDONLY);
  return g;
}
static void few_over(int k, pthread_t t) { fews[k].cancel = 1; pthread_join(t, NULL); if (fews[k].slot >= 0) lv_stream_keep(fews[k].slot, 0); }
static void s_few(void) {
  enum { M = 13000000 };
  char u[300];
  // (before anyone reads it: its first piece, and no more. Then a little ahead of who does; let go of, nothing's said to have failed)
  snprintf(u, sizeof u, "%s", at("plain", M));
  pthread_t t = few_start(0, "a", u, 6 * MB);
  usleep(700000);
  LvGrow *g = few_reader("a");
  CHECK(g->have == PIECE && sent(u) < PIECE + 200000 && !lv_net_watching && !lv_stream_busy(), "%lld here before it's read, %ld sent, %d watched", (long long)g->have, sent(u), lv_net_watching);
  reads(g, fd_of, 0, PIECE - AHEAD - 60000);
  usleep(200000);
  CHECK(g->have == PIECE, "%lld here, though there was enough", (long long)g->have);
  double a = reads(g, fd_of, PIECE - AHEAD - 60000, 1800000 - (PIECE - AHEAD - 60000));
  usleep(200000);
  CHECK(g->have == 2 * MB && a < 100, "%lld here", (long long)g->have);
  g->jump(g, 9000000);
  a = reads(g, fd_of, 9000000, 1200000);
  usleep(200000);
  int64_t ab[LV_PIECES][2];
  int n = spans_now(g, ab);
  CHECK(a < 700 && n == 2 && ab[1][0] == 9000000 && ab[1][1] <= 9000000 + 2 * MB + 1000, "%.0f ms to a place far on, %d pieces here, the last up to %lld", a, n, (long long)ab[n - 1][1]);
  few_over(0, t);
  g->held = 0; close(fd_of);
  CHECK(fews[0].st == -1 && !g->failed && !g->done && sent(u) < 4 * MB + 300000, "let go of: %d, failed %d, %ld bytes sent", fews[0].st, g->failed, sent(u));
  // (it's opened to be watched: on from there, one of the others now)
  const long before = sent(u);
  CHECK(get(want("a", u)) == 200 && slot == fews[0].slot && slot_right(M) && sent(u) - before < M - 4 * MB + 1000000, "watched after that: %s, %ld bytes sent", err, sent(u) - before);
  lv_stream_wipe();

  // (as much as was wanted: that's all of it for its reader, and nothing wrong for who plays it then)
  snprintf(u, sizeof u, "%s", at("plain", M));
  t = few_start(0, "a", u, 2 * MB);
  g = few_reader("a");
  reads(g, fd_of, 0, 2 * MB);
  pthread_join(t, NULL);
  CHECK(fews[0].st == 206 && lv_grow_over(g) && g->have == 2 * MB, "the most of it: %d, %lld here, %s", fews[0].st, (long long)g->have, fews[0].why);
  g->held = 0; close(fd_of);
  lv_stream_keep(fews[0].slot, 0);
  g = lv_stream_look("a", NULL, 0);
  CHECK(g && !g->failed && !sl[fews[0].slot].little, "played then, it's said to have failed");
  lv_stream_wipe();

  // (its reader has its pictures: over once that one's gone, and not at the next megabyte. Asked for again, nothing of it comes twice)
  snprintf(u, sizeof u, "%s", at("slow", M));
  t = few_start(0, "a", u, 6 * MB);
  g = few_reader("a");
  CHECK(fews[0].taken, "it's read, and has no place");
  reads(g, fd_of, 0, 200000);
  fews[0].enough = 1;
  reads(g, fd_of, 200000, 200000);
  g->held = 0; close(fd_of);
  uint64_t over = sceKernelGetProcessTimeWide();
  pthread_join(t, NULL);
  over = sceKernelGetProcessTimeWide() - over;
  const int64_t had = g->have;
  CHECK(fews[0].st == 206 && over < 1000000 && had < MB, "its reader's done: %d after %d ms, %lld here", fews[0].st, (int)(over / 1000), (long long)had);
  lv_stream_keep(fews[0].slot, 0);
  t = few_start(1, "a", u, 6 * MB);
  while (!fews[1].taken) usleep(1000);
  g = few_reader("a");
  CHECK(!g->failed && g->have >= had, "asked for again: failed %d, %lld here", g->failed, (long long)g->have);
  reads(g, fd_of, 0, 700000);
  g->held = 0; close(fd_of);
  usleep(300000);
  fews[1].enough = 1;
  pthread_join(t, NULL);
  CHECK(fews[1].st == 206 && fews[1].slot == fews[0].slot && sent(u) < g->have + 700000, "the second time: %d, %ld bytes sent, %lld here", fews[1].st, sent(u), (long long)g->have);
  lv_stream_keep(fews[1].slot, 0);
  lv_stream_wipe();

  // (nobody ever read it)
  t = few_start(0, "a", u, 6 * MB);
  usleep(200000);
  fews[0].enough = 1;
  over = sceKernelGetProcessTimeWide();
  pthread_join(t, NULL);
  over = sceKernelGetProcessTimeWide() - over;
  CHECK(fews[0].st == 206 && over < 1000000, "never read, and enough: %d after %d ms", fews[0].st, (int)(over / 1000));
  lv_stream_keep(fews[0].slot, 0);
  lv_stream_wipe();

  // (a small one: all of it)
  snprintf(u, sizeof u, "%s", at("plain", 300000));
  t = few_start(0, "a", u, 6 * MB);
  pthread_join(t, NULL);
  slot = fews[0].slot;
  CHECK(fews[0].st == 200 && slot_right(300000), "a small one: %d", fews[0].st);
  lv_stream_keep(slot, 0);
  lv_stream_wipe();

  // (its index is at its end: here first, then its start)
  snprintf(u, sizeof u, "%s", at("mp4", M));
  t = few_start(0, "a", u, 6 * MB);
  usleep(700000);
  g = few_reader("a");
  CHECK(g->reach(g, M - 100000) == M && g->have <= MB + 200000, "its index: here up to %lld, %lld in all", (long long)g->reach(g, M - 100000), (long long)g->have);
  g->held = 0; close(fd_of);
  few_over(0, t);
  lv_stream_wipe();

  // (a site that only sends whole files says so, and is held back all the same)
  snprintf(u, sizeof u, "%s", at("slowwhole", M));
  t = few_start(0, "a", u, 6 * MB);
  g = few_reader("a");
  reads(g, fd_of, 0, 200000);
  CHECK(g->whole, "a site of whole files doesn't say so");
  usleep(1500000);
  int64_t was = g->have;
  usleep(500000);
  CHECK(was < 3 * MB && g->have == was, "%lld here, then %lld, with 200,000 of it read", (long long)was, (long long)g->have);
  reads(g, fd_of, 200000, 3 * MB);
  g->held = 0; close(fd_of);
  few_over(0, t);
  lv_stream_wipe();

  // (told to wait: nothing comes until it may go on)
  snprintf(u, sizeof u, "%s", at("slow", M));
  lv_stream_rest(1);
  t = few_start(0, "a", u, 6 * MB);
  usleep(400000);
  CHECK(!there("a") && !sent(u), "it began though it was to wait");
  lv_stream_rest(0);
  g = few_reader("a");
  usleep(50000);
  lv_stream_rest(1);
  usleep(200000);
  was = g->have;
  usleep(400000);
  CHECK(g->have == was, "told to wait, it went from %lld to %lld", (long long)was, (long long)g->have);
  lv_stream_rest(0);
  a = reads(g, fd_of, 0, 900000);
  CHECK(a < 700, "%.0f ms", a);
  g->held = 0; close(fd_of);
  few_over(0, t);
  lv_stream_wipe();
}
static void s_places(void) { // (there are some for them alone: they push each other out, none that was played, and none that's played pushes them out)
  enum { N = FEW };
  static const char *const K[] = {"a", "b", "c", "d"};
  char u[N + 12][300], q[N + 12][8];
  int in[N];
  for (int j = 0; j < N + 12; j++) { snprintf(u[j], sizeof u[j], "%s", at("plain", 90000 + j)); snprintf(q[j], sizeof q[j], "p%d", j); }
  for (int j = 0; j < 4; j++) CHECK(get(want(K[j], u[N + 8 + j])) == 200, "%s", err);
  for (int j = 0; j < N + 2; j++) {
    pthread_join(few_start(0, q[j], u[j], 6 * MB), NULL);
    CHECK(fews[0].st == 200 && (j < N || fews[0].slot == in[j - N]), "%s went to %d", q[j], fews[0].slot);
    in[j % N] = fews[0].slot;
    CHECK(there("a") && there("b") && there("c") && there("d"), "%s pushed out one that was played", q[j]);
    if (j < 2) lv_stream_keep(fews[0].slot, 0);
  }
  for (int j = 0; j < N + 2; j++) CHECK(!lv_stream_few(q[j], NULL, 0) == (j < 2), "%s is%s there", q[j], j < 2 ? "" : "n't");
  // (all of them kept still: there's no place for another, nor for one that's being fetched)
  pthread_join(few_start(0, "t", u[N + 2], 6 * MB), NULL);
  CHECK(fews[0].st == -1 && fews[0].slot == -1 && there("d"), "one too many went to %d", fews[0].slot);
  for (int j = 0; j < N; j++) lv_stream_keep(in[j], 0);
  CHECK(get(want("e", u[N + 2])) == 200 && !there("a") && there("b") && lv_stream_few(q[2], NULL, 0) && lv_stream_few(q[N + 1], NULL, 0), "one that's played went to %d", slot);
  // (one of theirs is played: it's one of the others now, and the one of those longest not wanted makes room for another)
  CHECK(there(q[4]) == 2, "%s is gone", q[4]);
  pthread_join(few_start(0, "v", u[N + 3], 6 * MB), NULL);
  lv_stream_keep(fews[0].slot, 0);
  CHECK(fews[0].st == 200 && there(q[4]) && lv_stream_few(q[3], NULL, 0) && lv_stream_few("v", NULL, 0) && there("b") && !there("c"), "after one of theirs was played: %d", fews[0].st);
  lv_stream_wipe();
  // (no room on the card to speak of: nothing's put out for it)
  CHECK(get(want("a", u[0])) == 200, "%s", err);
  lv_stream_room = room_now;
  room = 90 * MB;
  pthread_join(few_start(0, "p", u[1], 6 * MB), NULL);
  CHECK(fews[0].st == -1 && strstr(fews[0].why, "room") && there("a"), "a full card: %d, %s", fews[0].st, fews[0].why);
  room = -1;
  lv_stream_wipe();
}
// ---- one that comes in pieces (hls.h): those of hls_media.sh, in the folder LV_FILES, locked here as sites lock theirs
static uint8_t *file_all(const char *name, size_t *n) {
  char p[600];
  snprintf(p, sizeof p, "%s/%s", getenv("LV_FILES") ? getenv("LV_FILES") : "/nowhere", name);
  FILE *f = fopen(p, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
  uint8_t *b = malloc(*n + 1);
  *n = fread(b, 1, *n, f); b[*n] = 0;
  fclose(f);
  return b;
}
static void file_put(const char *name, const void *b, size_t n) {
  char p[600], q[640];
  snprintf(p, sizeof p, "%s/%s", getenv("LV_FILES"), name); snprintf(q, sizeof q, "%s.%d", p, (int)getpid());
  FILE *f = fopen(q, "wb");
  fwrite(b, 1, n, f);
  fclose(f);
  rename(q, p);
}
// (NAME.m3u8's pieces locked with a key, as NAME_l.m3u8)
static void lock_it(const char *name) {
  static const uint8_t key[17] = "sixteen letters.";
  char f[80], *o = calloc(1, 8192);
  size_t n;
  snprintf(f, sizeof f, "%s.m3u8", name);
  char *t = (char *)file_all(f, &n);
  int seq = 0;
  strcat(o, "#EXTM3U\n#EXT-X-MEDIA-SEQUENCE:0\n#EXT-X-KEY:METHOD=AES-128,URI=\"the.key\"\n");
  for (char *l = strtok(t, "\n"); l; l = strtok(NULL, "\n")) {
    if (!strncmp(l, "#EXTINF", 7)) { strcat(strcat(o, l), "\n"); continue; }
    if (l[0] == '#') continue;
    uint8_t *b = file_all(l, &n), *e = malloc(n + 32), iv[16] = {0};
    int a = 0, c = 0;
    iv[15] = (uint8_t)seq++;
    EVP_CIPHER_CTX *x = EVP_CIPHER_CTX_new();
    EVP_EncryptInit_ex(x, EVP_aes_128_cbc(), NULL, key, iv);
    EVP_EncryptUpdate(x, e, &a, b, (int)n); EVP_EncryptFinal_ex(x, e + a, &c);
    EVP_CIPHER_CTX_free(x);
    snprintf(f, sizeof f, "l%s", l);
    file_put(f, e, (size_t)(a + c));
    strcat(strcat(o, f), "\n");
    free(b); free(e);
  }
  strcat(o, "#EXT-X-ENDLIST\n");
  snprintf(f, sizeof f, "%s_l.m3u8", name);
  file_put(f, o, strlen(o));
  file_put("the.key", key, 16);
  free(t); free(o);
}
static int pieces_right(void) { // (all of it is here, and it's what hls_test made of the same pieces, the empty packets between them left out)
  size_t n;
  uint8_t *w = file_all("hls_out.ts", &n), *b = malloc(188 * 400);
  const int fd = open(lv_stream_path(slot), O_RDONLY);
  const int64_t size = lv_stream_size(slot);
  size_t at = 0;
  int ok = w && fd >= 0 && size > 0 && lv_stream_have(slot) == size && lv_stream_packed(slot) == (int64_t)n;
  if (!ok) fprintf(stderr, "net: %s: %lld here of %lld, %lld of it packed, not %d\n", test, (long long)lv_stream_have(slot), (long long)size, (long long)lv_stream_packed(slot), (int)n);
  for (int64_t p = 0; ok && p < size;) {
    int k = lv_stream_read(slot, fd, p, b, 188 * 400);
    ok = k > 0;
    for (int i = 0; ok && i < k; i += 188) {
      if (k - i < 188 && p + i < size) { k = i; break; }
      if ((b[i + 1] & 31) == 31 && b[i + 2] == 255) continue;
      ok = at + 188 <= n && !memcmp(b + i, w + at, 188);
      if (!ok) fprintf(stderr, "net: %s: packet %d isn't what it was\n", test, (int)(at / 188));
      at += 188;
    }
    p += k;
  }
  ok = ok && at == n;
  for (int64_t p = 0; ok && p < (int64_t)n;) { const int k = lv_stream_read_packed(slot, fd, p, b, 70001); ok = k > 0 && !memcmp(b, w + p, (size_t)k); p += k; }
  if (fd >= 0) close(fd);
  free(w); free(b);
  return ok;
}
static const char *hls_at(int k, const char *who, const char *name) { static char u[4][300]; static int n; char *s = u[n++ % 4]; snprintf(s, sizeof *u, "%s/hls/%d/%s/%s", base, k, who, name); return s; }
static void *away(void *u) { // (the Wi-Fi goes, and is back 40 s later)
  (void)u;
  usleep(1000000); online = 0; extra += 2000000;
  usleep(60000); extra += 40000000; // (the waits go faster here: no more than that, or it's gone for good)
  online = 1; extra += 2000000;
  return NULL;
}
static void long_one(int k) { // (bigger than there's room for: what's round where it's played is kept, all of it is right, and it plays to its end)
  enum { M = 48000000, W = 16 * 1048576 };
  lv_stream_room = room_now;
  { // (k 0: as it is; 1: its index after everything else; 2: a site whose addresses are good one time only)
    room = SPARE + W;
    char u[300];
    snprintf(u, sizeof u, "%s", at(k == 1 ? "mp4" : k ? "moves" : "plain", M));
    pthread_t t = beside_start("a", u);
    LvGrow *g = player("a");
    char p[200];
    lv_stream_of("a", p, sizeof p);
    struct stat st;
    int64_t most = 0, longest = 0;
    #define LOOK() do { if (g->have > most) most = g->have; if (stat(p, &st) == 0 && st.st_size > longest) longest = st.st_size; } while (0)
    const int64_t first = k == 1 ? 24 : 0, end = k == 1 ? M - 100000 : M;
    if (k == 1) reads(g, fd_of, end, M - end);
    // (a third of it, waited for where there's enough ahead; back a little, far on, back to its start, and from there to its end)
    for (int64_t at = first; at < M / 3; at += 1000000) { reads(g, fd_of, at, 1000000); LOOK(); }
    for (int j = 0; j < 150 && g->reach(g, M / 3) < M / 3 + 7000000; j++) usleep(20000);
    CHECK(g->have <= W + 6 * CHUNK && g->reach(g, M / 3) < M - 8000000, "%lld here, up to %lld: more than there's room for", (long long)g->have, (long long)g->reach(g, M / 3));
    CHECK(g->reach(g, M / 3) > M / 3 + 6000000, "%lld ahead of it", (long long)g->reach(g, M / 3) - M / 3);
    static const int TO[] = {M / 3 - 3000000, 38000000, 200000, 30000000, 31000000, 5000000};
    for (unsigned j = 0; j < sizeof TO / sizeof *TO; j++) {
      g->jump(g, TO[j]);
      const double ms = reads(g, fd_of, TO[j], 2500000);
      CHECK(ms < 900, "%d: %.0f ms to %d", k, ms, TO[j]);
      LOOK();
    }
    g->jump(g, -1);
    for (int64_t at = first; at < end; at += 1000000) { reads(g, fd_of, at, end - at < 1000000 ? end - at : 1000000); LOOK(); }
    if (k == 1) CHECK(reads(g, fd_of, end, M - end) < 20, "its index was let go of");
    CHECK(longest <= W && most <= W + 6 * CHUNK, "%d: its file was %lld bytes long, %lld of it here", k, (long long)longest, (long long)most);
    CHECK(!g->failed && !g->done && !beside.st, "%d: failed %d, done %d, %d", k, g->failed, g->done, beside.st);
    // (sound and pictures read at two places in turn, a little apart: neither's thrown out for the other)
    g->jump(g, 20000000);
    long before = sent(u);
    for (int64_t at = 20000000; at < 30000000; at += 500000) { reads(g, fd_of, at, 500000); reads(g, fd_of, at + 1500000, 200000); }
    CHECK(sent(u) - before < 10000000 + 14000000, "%d: %ld bytes sent for ten million", k, sent(u) - before);
    beside.cancel = 1;
    pthread_join(t, NULL);
    player_off(g);
    CHECK(beside.st == -1, "%d", beside.st);
    // (opened again: on from what's here, and still no more than there's room for)
    t = beside_start("a", u);
    g = player("a");
    reads(g, fd_of, 12000000, 6000000);
    reads(g, fd_of, first, 3000000);
    LOOK();
    CHECK(longest <= W, "%d: opened again: its file was %lld bytes long", k, (long long)longest);
    beside.cancel = 1;
    pthread_join(t, NULL);
    player_off(g);
    lv_stream_wipe();
    #undef LOOK
  }
  room = -1;
}
static void s_long(void) {
  enum { M = 48000000 };
  long_one(0);
  lv_stream_room = room_now;
  // (a site that only ever sends all of it, from its start: played as far as it goes, and then said so)
  room = SPARE + 16 * MB;
  pthread_t t = beside_start("a", at("whole", M));
  LvGrow *g = player("a");
  uint8_t *b = malloc(65536);
  int64_t p = 0;
  for (const double t0 = real_ms(); !g->failed && real_ms() - t0 < 30000;) {
    const int k = g->read(g, fd_of, p, b, 65536);
    if (k > 0) { if (!right(b, p, k)) bad++; p += k; } else g->wait(g, p, 200);
  }
  free(b);
  pthread_join(t, NULL);
  CHECK(g->failed && beside.st == -1 && p > M / 3 && strstr(beside.why, "Too little room"), "%d, up to %lld: %s", beside.st, (long long)p, beside.why);
  player_off(g);
  lv_stream_wipe();
  // (saved while it's played that way: there's no room for all of it, and that's said at once. Afterwards, with room enough: all of it)
  char u[300];
  snprintf(u, sizeof u, "%s", at("plain", M));
  t = beside_start("a", u);
  g = player("a");
  reads(g, fd_of, 20000000, 1000000);
  const char *why = NULL;
  LvHttp *hs = lv_http_new();
  lv_http_set_later(hs, 1);
  cancel = 0;
  const LvWant w = want("a", u);
  double t0 = real_ms();
  int st = lv_stream_get(hs, &w, &cancel, NULL, &slot, &why);
  CHECK(st == -1 && slot == -1 && why && strstr(why, "Too little room") && real_ms() - t0 < 200, "saved beside it: %d, %s", st, why ? why : "");
  reads(g, fd_of, 21000000, 1000000);
  beside.cancel = 1;
  pthread_join(t, NULL);
  player_off(g);
  room = 2000 * MB;
  st = lv_stream_get(hs, &w, &cancel, NULL, &slot, &why);
  CHECK(st == 200 && slot_right(M), "saved after it: %d, %s", st, why ? why : "");
  lv_stream_checked(slot, 1);
  lv_http_free(hs);
  lv_stream_wipe();
  room = -1;
}
static void s_long_index(void) { long_one(1); }
static void s_long_moves(void) { long_one(2); }
static void s_pieces(void) {
  size_t n;
  uint8_t *b = file_all("hls_out.ts", &n);
  free(b);
  if (!b) { printf("stream: a video in pieces: skipped (no FFmpeg here)\n"); return; }
  lock_it("hls_p"); lock_it("hls_s");
  static const char ALL[] = "#EXTM3U\n#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"a\",NAME=\"x\",DEFAULT=YES,URI=\"hls_s%s.m3u8\"\n#EXT-X-STREAM-INF:BANDWIDTH=400000,RESOLUTION=338x180,CODECS=\"avc1.64000d,mp4a.40.2\",AUDIO=\"a\"\nhls_p%s.m3u8\n";
  char t[600];
  snprintf(t, sizeof t, ALL, "", ""); file_put("open.m3u8", t, strlen(t));
  snprintf(t, sizeof t, ALL, "_l", "_l"); file_put("locked.m3u8", t, strlen(t));
  for (int k = 0; k < 2; k++) {
    CHECK(get(want("a", hls_at(0, k ? "b" : "a", k ? "locked.m3u8" : "open.m3u8"))) == 200 && pieces_right(), "%s: %s", k ? "locked" : "open", err);
    LvGrow *g = lv_stream_of("a", NULL, 0);
    int64_t from = -1;
    CHECK(g && g->length > 11900 && g->length < 12100 && g->at && g->at(g, 7000, &from) == g->total / 6 * 3 && from == 6000 && lv_stream_pieces(slot), "it's %d ms, 7 s are in the piece from %d on", g ? (int)g->length : 0, (int)from);
    lv_stream_wipe();
  }
  // (one of them isn't answered three times: the others come meanwhile, and then it does too)
  double t0 = real_ms();
  CHECK(get(want("a", hls_at(3, "c", "locked.m3u8"))) == 200 && pieces_right(), "a silent one: %s", err);
  const double took = real_ms() - t0;
  CHECK(took > 8000 && took < 60000, "a silent one: %.0f ms", took);
  lv_stream_wipe();
  // (every one of them comes slowly, longer than a silent one's waited for: that's no reason to give it up. And nothing comes at all)
  CHECK(get(want("a", hls_at(0, "slow", "open.m3u8"))) == 200 && pieces_right(), "slow ones: %s", err);
  lv_stream_wipe();
  const double t1 = real_ms();
  CHECK(get(want("a", hls_at(0, "dead", "open.m3u8"))) == -1 && strstr(err, "sends nothing") && real_ms() - t1 < 8000, "silent from the start: %s, %.0f ms", err, real_ms() - t1);
  lv_stream_wipe();
  // (longer without Wi-Fi than a silent one's waited for, the next one on its way)
  pthread_t gone;
  pthread_create(&gone, NULL, away, NULL);
  CHECK(get(want("a", hls_at(1, "g", "open.m3u8"))) == 200 && pieces_right(), "the Wi-Fi gone for a while: %s", err);
  pthread_join(gone, NULL);
  lv_stream_wipe();
  // (its address runs out part way: read from its page again, and gone on with; let go of, and gone on with)
  char page[300], u[300];
  snprintf(page, sizeof page, "%s", at("page", 4));
  snprintf(u, sizeof u, "%s", hls_at(1009, "d", "locked.m3u8"));
  LvWant w = {page, page, NULL, find, NULL, NULL, "mp4"};
  found = u; nfind = 0;
  int st = get(w);
  const long long had = lv_stream_have(slot);
  CHECK(st == 403 && had > 0 && had < lv_stream_size(slot), "an address that's run out: %d, %lld bytes", st, had);
  found = hls_at(0, "e", "locked.m3u8"); nfind = 0;
  CHECK(get(w) == 200 && nfind >= 1 && pieces_right(), "gone on with: read %d times, %s", nfind, err);
  lv_stream_wipe();
  // (what isn't one)
  CHECK(get(want("a", hls_at(0, "f", "none.m3u8"))) == 404, "no such list: %s", err);
  file_put("page.m3u8", "<html>no</html>", 15);
  CHECK(get(want("b", hls_at(0, "f", "page.m3u8"))) != 200 && err[0], "a page for a list");
  file_put("wrong.key", "0123456789abcdef", 16);
  snprintf(t, sizeof t, "#EXTM3U\n#EXT-X-KEY:METHOD=AES-128,URI=\"wrong.key\"\n#EXTINF:2,\nlhls_p0.ts\n#EXT-X-ENDLIST\n"); file_put("wrong.m3u8", t, strlen(t));
  CHECK(get(want("c", hls_at(0, "f", "wrong.m3u8"))) != 200 && err[0], "a key that isn't its own");
  lv_stream_wipe();
}
// (as net_test's)
static void s_long_pieces(void) { // (one in pieces, bigger than there's room for: as the same one with room enough)
  size_t n;
  uint8_t *b = file_all("hls_l.m3u8", &n);
  free(b);
  if (!b) { printf("stream: a long video in pieces: skipped (no FFmpeg here)\n"); return; }
  const char *const u = hls_at(0, "l", "hls_l.m3u8");
  CHECK(get(want("w", u)) == 200, "%s", err);
  const int64_t size = lv_stream_size(slot);
  uint8_t *all = malloc((size_t)size);
  const int fd = open(lv_stream_path(slot), O_RDONLY);
  int64_t at = 0;
  for (int k; at < size && (k = lv_stream_read(slot, fd, at, all + at, size - at < MB ? (int)(size - at) : MB)) > 0;) at += k;
  close(fd);
  CHECK(at == size && size > 9 * MB, "%lld of %lld", (long long)at, (long long)size);
  lv_stream_wipe();
  lv_stream_room = room_now;
  room = SPARE + 4 * MB;
  pthread_t t = beside_start("a", u);
  LvGrow *g = player("a");
  char p[200];
  lv_stream_of("a", p, sizeof p);
  static const float FROM[] = {0, .5f, .45f, .9f, .1f, 0};
  b = malloc(MB);
  for (unsigned j = 0; j < sizeof FROM / sizeof *FROM; j++) {
    int64_t pos = (int64_t)((double)size * FROM[j]) / 188 * 188;
    const int64_t to = j + 1 == sizeof FROM / sizeof *FROM ? size : pos + size / 10 < size ? pos + size / 10 : size;
    if (j) g->jump(g, pos);
    for (double t0 = real_ms(); pos < to;) {
      if (real_ms() - t0 > 15000) { CHECK(0, "nothing at %lld for 15 s", (long long)pos); break; }
      const int k = g->read(g, fd_of, pos, b, to - pos < 65536 ? (int)(to - pos) : 65536);
      if (k <= 0) { g->wait(g, pos, 300); continue; }
      CHECK(!memcmp(b, all + pos, (size_t)k), "part %u: not what it was at %lld", j, (long long)pos);
      pos += k; t0 = real_ms();
    }
    struct stat st;
    CHECK(stat(p, &st) == 0 && st.st_size <= 4 * MB, "its file is %lld bytes long", (long long)st.st_size);
  }
  CHECK(!g->failed && !g->done && !beside.st, "failed %d, done %d", g->failed, g->done);
  beside.cancel = 1;
  pthread_join(t, NULL);
  player_off(g);
  lv_stream_wipe();
  room = -1;
  free(all); free(b);
}
int main(int argc, char **argv) {
  static const struct { const char *name; void (*f)(void); } T[] = {{"turns", s_turns}, {"two", s_two}, {"later", s_later}, {"stopped", s_stopped}, {"address", s_address}, {"other", s_other}, {"room", s_room},
    {"jumps", s_jumps}, {"index", s_index}, {"mute", s_mute}, {"alone", s_alone}, {"whole", s_whole}, {"breaks", s_breaks}, {"about", s_about}, {"few", s_few}, {"places", s_places}, {"long", s_long}, {"long_index", s_long_index}, {"long_moves", s_long_moves}, {"long_pieces", s_long_pieces}, {"pieces", s_pieces}};
  if (argc == 2) { for (unsigned k = 0; k < sizeof T / sizeof *T; k++) puts(T[k].name); return 0; }
  snprintf(base, sizeof base, "%s", argv[1]);
  snprintf(dir_of, sizeof dir_of, "%s", argv[2]);
  snprintf(path, sizeof path, "%s/file", dir_of);
  lv_net_base();
  snprintf(path, sizeof path, "%s/play1.webm", dir_of);
  fclose(fopen(path, "w"));
  lv_stream_start(dir_of);
  test = "start";
  CHECK(fopen(path, "r") == NULL, "what an earlier run left is still there");
  snprintf(path, sizeof path, "%s/file", dir_of);
  for (unsigned k = 0; k < sizeof T / sizeof *T; k++) {
    if (argc > 3 && strcmp(argv[3], T[k].name)) continue;
    test = T[k].name; nwaits = 0;
    h = lv_http_new(); T[k].f(); lv_http_free(h);
    CHECK(lv_net_watching == 0, "%d still said to be watched", lv_net_watching); // (however it ended)
  }
  if (bad) return 1;
  printf("stream: ok\n");
  return 0;
}
