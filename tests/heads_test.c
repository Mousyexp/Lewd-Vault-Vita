// The beginnings of the videos on the Browser's cards (src/media/heads.c) on this PC against tests/net/stand_in.py:
// heads_test http://127.0.0.1:PORT DIR
#pragma GCC diagnostic ignored "-Wunused-function"
#define NET_ONLY_HELP
#include "net_test.c"
#include "../src/media/heads.c"

enum { KB = 1024, FIRST = 48 * KB, MOST = 1500 * KB };
static volatile int quit;
static pthread_t th[2];
static volatile int refuse;            // (no memory)
static int memory(size_t n) { return !refuse; }
static volatile int judged_n;
static int judge(int kind, const char *html, char *out, size_t cap, int *size) { // (kind: what its page says; 7: where its file is, too)
  __sync_add_and_fetch(&judged_n, 1);
  if (strcmp(html, "page")) return -1;
  if (kind == 7) size[0] = 720, size[1] = 1280;
  if (kind == 7) snprintf(out, cap, "%s/plain/%d/said", base, 200 * KB);
  return kind == 2 ? -2 : kind == 3 ? -1 : 0;
}
static char page[LV_HEADS + 1][300], file[LV_HEADS + 1][300];
static int ask(int k, int kind, const char *what, int64_t n, int64_t first, int64_t most) { // (kind below 0: it has no page to read)
  snprintf(page[k], sizeof page[k], "%s", at("page", 4));
  if (what) snprintf(file[k], sizeof file[k], "%s", at(what, n)); else file[k][0] = 0;
  const LvHeadWant w = {.name = 1000 + (uint64_t)k, .page = page[k], .read = kind >= 0, .kind = kind, .file = what ? file[k] : NULL, .first = first, .most = most};
  int r = -1;
  for (int t = 0; t < 200 && (r = lv_head_ask(&w, k)) < 0 && (k < LV_HEADS || !t); t++) usleep(100); // (the threads have their lock just then)
  return r;
}
static void wanted(int k, int rank) { while (!heads[k].whole) lv_head_wanted(k, rank, 1); }
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
#define UNTIL(x, ms) ({ const double t0_ = now_ms(); while (!(x) && now_ms() - t0_ < (ms)) usleep(1000); (x); })
static int here_right(int k) { pthread_mutex_lock(&mx); const int ok = !heads[k].g.have || right(heads[k].b, 0, heads[k].g.have); pthread_mutex_unlock(&mx); return ok; }
static int64_t went(const char *u) { // (so many bytes of that file went out)
  char s[400]; uint8_t *b = NULL; size_t n = 0; LvHttp *o = lv_http_new();
  snprintf(s, sizeof s, "%s/sent/0%s", base, u + strlen(base));
  const int64_t r = lv_http_get(o, s, &b, &n, 100, NULL, NULL, NULL) == 200 ? atoll((char *)b) : -1;
  free(b); lv_http_free(o);
  return r;
}
static void all_gone(void) { for (int k = 0; k < LV_HEADS; k++) CHECK(UNTIL(lv_head_drop(k), 3000), "%d isn't let go of", k); CHECK(!held_all, "%lld bytes still held", (long long)held_all); }

static void h_together(void) { // (page and beginning of each, no more than that; the rest once it's asked for; and kept to its place)
  int s[9];
  judged_n = 0;
  for (int k = 0; k < 9; k++) s[k] = ask(k, 0, k % 2 ? "plain" : "slow", 300000 + k, FIRST, MOST);
  for (int k = 0; k < 9; k++) {
    CHECK(lv_head_find(1000 + (uint64_t)k) == s[k] && s[k] >= 0, "no place for %d", k);
    CHECK(UNTIL(lv_head_may(s[k]) == LV_HEAD_MAY && lv_head_ready(s[k]), 5000), "%d: may %d, ready %d, bad %d", k, lv_head_may(s[k]), lv_head_ready(s[k]), lv_head_bad(s[k]));
    CHECK(lv_head_ready(s[k]) == 1 && here_right(s[k]) && heads[s[k]].g.have == FIRST && heads[s[k]].g.total == 300000 + k, "%d: %lld here of %lld", k, (long long)heads[s[k]].g.have, (long long)heads[s[k]].g.total);
  }
  CHECK(judged_n == 9, "%d pages read", judged_n);
  usleep(100000);
  for (int k = 0; k < 9; k++) CHECK(went(file[k]) == FIRST, "%d: %lld bytes were sent", k, (long long)went(file[k]));
  for (int k = 0; k < 5; k++) wanted(s[k], k);
  for (int k = 0; k < 9; k++) {
    CHECK(k < 5 ? UNTIL(lv_head_ready(s[k]) == 2, 5000) : lv_head_ready(s[k]) == 1, "%d: ready %d", k, lv_head_ready(s[k]));
    CHECK(here_right(s[k]) && heads[s[k]].g.have == (k < 5 ? 300000 + k : FIRST) && !lv_head_long(s[k]), "%d: %lld here", k, (long long)heads[s[k]].g.have);
    CHECK(went(file[k]) == heads[s[k]].g.have, "%d: %lld bytes were sent for %lld", k, (long long)went(file[k]), (long long)heads[s[k]].g.have);
  }
  all_gone();
}
static void h_never(void) { // (one that's never shown is said to be, whatever came of it; one whose page says nothing is the other way's; one whose page says where its file is)
  const int a = ask(0, 2, "slow", 300000, FIRST, MOST), b = ask(1, 3, "plain", 300000, FIRST, MOST), c = ask(2, 7, NULL, 0, FIRST, MOST), d = ask(3, 0, "plain", 300000, FIRST, MOST), e = ask(4, -1, "plain", 300000, FIRST, MOST);
  CHECK(!lv_head_may(d) && !lv_head_url(c)[0], "said to be shown before its page was read");
  CHECK(lv_head_may(e) == LV_HEAD_MAY, "one without a page of its own waits for one");
  CHECK(UNTIL(lv_head_may(a) == LV_HEAD_NEVER, 5000), "it may be shown: %d", lv_head_may(a));
  CHECK(UNTIL(lv_head_bad(b), 5000) && lv_head_may(b) == LV_HEAD_ASKED, "a page that says nothing: %d", lv_head_may(b));
  CHECK(UNTIL(lv_head_ready(c), 5000) && lv_head_may(c) == LV_HEAD_MAY && strstr(lv_head_url(c), "said") && here_right(c), "its page's own: %d, %s", lv_head_ready(c), lv_head_url(c));
  CHECK(UNTIL(lv_head_ready(d) && lv_head_ready(e), 5000), "the others");
  int w = 0, h = 0;
  CHECK(lv_head_size(c, &w, &h) && w == 720 && h == 1280, "its page's size: %d x %d", w, h);
  CHECK(!lv_head_size(d, &w, &h) && !lv_head_size(e, &w, &h) && !lv_head_size(b, &w, &h), "a size nobody said");
  for (int k = 0; k < 5; k++) wanted(k, k);
  usleep(150000);
  CHECK(lv_head_ready(a) != 2, "the rest of one that's never shown was fetched");
  all_gone();
}
static void h_read_on(void) { // (a reader that needs more gets it; one that wants its end is told there's no more, soon)
  uint8_t b[20000];
  const int k = ask(0, 0, "moved", 700000, FIRST, MOST);
  CHECK(UNTIL(lv_head_ready(k), 5000), "nothing of it");
  LvGrow *g = lv_head_grow(k);
  int64_t p = 0;
  while (p < 200000) {
    const int n = g->read(g, -1, p, b, sizeof b);
    if (!n) { if (lv_grow_over(g)) break; g->wait(g, p, 500); continue; }
    CHECK(right(b, p, n), "wrong at %lld", (long long)p);
    p += n;
  }
  CHECK(p >= 200000 && !g->failed, "%lld bytes read, failed %d", (long long)p, g->failed);
  CHECK(heads[k].at && strstr(heads[k].at, "plain"), "where it went on to isn't kept: %s", heads[k].at ? heads[k].at : "");
  CHECK(g->here(g, (int64_t[1][2]){{0}}, 1) == 1 && g->reach(g, 0) == g->have && g->reach(g, 650000) == 650000, "what's here of it");
  while (!lv_grow_over(g) && g->reach(g, 699000) == 699000) g->wait(g, 699000, 500);
  CHECK(UNTIL(g->done, 1000) && here_right(k), "its end isn't here: %lld", (long long)g->have);
  // (one that's too long to have here)
  const int l = ask(1, -1, "plain", 9000000, FIRST, MOST);
  wanted(l, 1);
  CHECK(UNTIL(lv_head_ready(l), 5000) && lv_head_long(l), "not said to be long");
  LvGrow *o = lv_head_grow(l);
  const int far = ask(2, -1, "plain", 9000001, FIRST, MOST);
  CHECK(UNTIL(lv_head_ready(far), 5000), "nothing of the third");
  const double t = now_ms();
  lv_head_grow(far)->wait(lv_head_grow(far), 8999000, 500);
  CHECK(lv_head_grow(far)->failed && now_ms() - t < 100, "its end was waited for");
  for (p = 0; p < 9000000;) { const int n = o->read(o, -1, p, b, sizeof b); if (!n) { if (lv_grow_over(o)) break; o->wait(o, p, 500); } p += n; }
  CHECK(p >= MOST - STEP && p <= MOST + STEP && o->failed, "%lld of a long one", (long long)p);
  all_gone();
}
static void h_sites(void) { // (sites that send all of it whatever is asked for, break off, are busy, know nothing of it, or send no size)
  const int whole = ask(0, -1, "slowwhole", 4000000, FIRST, MOST), brief = ask(1, -1, "slowwhole", 400000, FIRST, MOST), cut = ask(2, -1, "cut", 60000, FIRST, MOST), busy1 = ask(3, -1, "busy", 90000, FIRST, MOST),
            missing = ask(4, -1, "missing", 1000, FIRST, MOST), once = ask(5, -1, "moves", 500000, FIRST, MOST), tiny = ask(6, -1, "plain", 5000, FIRST, MOST), none = ask(7, -1, "nosize", 20000, FIRST, MOST);
  for (int k = 0; k < 8; k++) wanted(k, k);
  CHECK(UNTIL(lv_head_ready(whole), 9000) && heads[whole].g.have < 1000000 && here_right(whole), "whole: %lld", (long long)heads[whole].g.have);
  CHECK(UNTIL(lv_head_ready(brief) == 2, 9000) && here_right(brief), "whole, and short: %lld", (long long)heads[brief].g.have);
  CHECK(UNTIL(lv_head_ready(cut) == 2 || lv_head_bad(cut), 9000) && here_right(cut), "broken off: %lld, bad %d", (long long)heads[cut].g.have, lv_head_bad(cut));
  CHECK(UNTIL(lv_head_ready(busy1) == 2 || lv_head_bad(busy1), 9000) && here_right(busy1), "busy: %lld, bad %d", (long long)heads[busy1].g.have, lv_head_bad(busy1));
  CHECK(UNTIL(lv_head_bad(missing), 9000) && !lv_head_ready(missing), "missing: bad %d", lv_head_bad(missing));
  CHECK(UNTIL(lv_head_ready(once) == 2, 9000) && here_right(once), "an address that's good once: %lld, bad %d", (long long)heads[once].g.have, lv_head_bad(once));
  CHECK(UNTIL(lv_head_ready(tiny) == 2, 9000) && here_right(tiny) && heads[tiny].g.have == 5000, "tiny: %lld", (long long)heads[tiny].g.have);
  UNTIL(lv_head_ready(none) == 2 || lv_head_bad(none), 9000);
  CHECK(here_right(none), "without a size");
  all_gone();
}
static void h_stop(void) { // (a video's opened: all of it let go of, soon; and gone on with from where it was)
  int s[6];
  for (int k = 0; k < 6; k++) { s[k] = ask(k, 0, "slow", 1400000, FIRST, MOST); wanted(s[k], k); }
  CHECK(UNTIL(heads[s[0]].slow && heads[s[0]].g.have > 200000, 5000), "its rest doesn't come");
  const double t = now_ms();
  lv_heads_stop(2);
  CHECK(UNTIL(!lv_net_in || ({ int n = 0; pthread_mutex_lock(&mx); for (int k = 0; k < LV_HEADS; k++) n += heads[k].paging || heads[k].coming; pthread_mutex_unlock(&mx); !n; }), 1000) && now_ms() - t < 500, "still at it after %d ms", (int)(now_ms() - t));
  const int64_t was = heads[s[0]].g.have;
  usleep(100000);
  CHECK(heads[s[0]].g.have == was, "it went on");
  lv_heads_stop(0);
  for (int k = 0; k < 6; k++) CHECK(UNTIL(lv_head_ready(s[k]) == 2, 9000) && here_right(s[k]) && lv_head_may(s[k]) == LV_HEAD_MAY, "%d after it: %lld, bad %d", k, (long long)heads[s[k]].g.have, lv_head_bad(s[k]));
  all_gone();
}
static void h_memory(void) { // (none: its other way, no harm done; and one that's held keeps its place)
  refuse = 1;
  const int k = ask(0, -1, "plain", 300000, FIRST, MOST);
  CHECK(UNTIL(lv_head_bad(k), 5000), "no memory, and it isn't said");
  refuse = 0;
  const int o = ask(1, -1, "plain", 300000, FIRST, MOST);
  CHECK(UNTIL(lv_head_ready(o), 5000), "after that");
  lv_head_grow(o)->held = 1;
  CHECK(!lv_head_drop(o) && here_right(o), "gone under its reader");
  lv_head_grow(o)->held = 0;
  // (every place taken: said, and there's room again after)
  int n = 0;
  while (ask(2 + n, -1, "plain", 60000 + n, FIRST, MOST) >= 0 && n < LV_HEADS) n++;
  CHECK(n == LV_HEADS - 2, "%d places", n);
  all_gone();
}
// A clip is closed while its reader waits for what comes after its first bytes: out at once, or each card's next one waited
// for that long, and nothing more is asked for on its account
static void *wakes(void *g) { usleep(20000); ((LvGrow *)g)->wake(g); return NULL; }
static void h_woken(void) {
  const int k = ask(0, 1, "plain", 300000, FIRST, MOST);
  CHECK(k >= 0 && UNTIL(lv_head_ready(k), 5000), "its first bytes");
  LvGrow *g = lv_head_grow(k);
  const int64_t have = g->have;
  g->held = 1;
  pthread_t w;
  pthread_create(&w, NULL, wakes, g);
  const uint64_t t0 = sceKernelGetProcessTimeWide();
  g->wait(g, have, 400);
  const int ms = (int)((sceKernelGetProcessTimeWide() - t0) / 1000);
  pthread_join(w, NULL);
  CHECK(ms >= 15 && ms < 60, "out after %d ms", ms);
  usleep(150000);
  CHECK(g->have == have, "%lld more bytes were fetched", (long long)(g->have - have));
  g->held = 0;
  all_gone();
}
static void *run(void *u) { lv_heads_main(&quit); return u; }
int main(int argc, char **argv) {
  static const struct { const char *name; void (*f)(void); } T[] = {{"together", h_together}, {"never", h_never}, {"read_on", h_read_on}, {"sites", h_sites}, {"stop", h_stop}, {"woken", h_woken}, {"memory", h_memory}};
  if (argc == 2) { for (unsigned k = 0; k < sizeof T / sizeof *T; k++) puts(T[k].name); return 0; }
  snprintf(base, sizeof base, "%s", argv[1]);
  snprintf(dir_of, sizeof dir_of, "%s", argv[2]);
  lv_net_base();
  lv_heads_judge = judge; lv_heads_memory = memory;
  for (int k = 0; k < 2; k++) pthread_create(&th[k], NULL, run, NULL);
  for (unsigned k = 0; k < sizeof T / sizeof *T; k++) {
    if (argc > 3 && strcmp(argv[3], T[k].name)) continue;
    test = T[k].name;
    T[k].f();
  }
  quit = 1;
  for (int k = 0; k < 2; k++) pthread_join(th[k], NULL);
  if (bad) return 1;
  printf("heads: ok\n");
  return 0;
}
