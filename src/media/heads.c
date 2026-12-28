// See heads.h.
#include "heads.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <psp2/kernel/processmgr.h>

#ifdef LV_DEBUG
void lv_log_line(const char *b, int n);
#define LOG(...) do { char lb_[256]; int ln_ = snprintf(lb_, sizeof lb_, __VA_ARGS__); lv_log_line(lb_, ln_); } while (0)
#else
#define LOG(...) do { } while (0)
#endif

enum { EACH = 4, STEP = 64 * 1024, FAR = 512 * 1024 }; // (at once, by each thread; what's added where a reader runs dry; further on than that nothing's fetched for it)
#define ALL_MOST (10ll << 20)                           // (of all of them together)
typedef struct {
  LvGrow g;                 // (first: it's what a reader has)
  int on;                   // (somebody's place: the drawing thread's word)
  volatile int rank, whole; // (below 0: nobody wants it)
  volatile int may, bad;
  uint64_t name;
  int kind, read, size[2];
  char *page, *file, *at;   // (at: where its address went on to)
  int64_t first, most, goal; // (goal: so much of it is to come for now)
  uint8_t *b; int64_t cap;
  int paging, coming, slow; // (its page, and its bytes, on their way; slow: that's its rest)
  int part, tries;          // (the site sent all of it, though a part was asked for: 0)
  int woken;                // (whoever waits for its bytes is to look up: it's being closed, mostly)
  int64_t was;              // (so much of it was here when more was asked for)
  volatile int cancel;
  uint64_t since;
} Head;
static Head heads[LV_HEADS];
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t work = PTHREAD_COND_INITIALIZER, more = PTHREAD_COND_INITIALIZER;
static volatile int stopped;
static int64_t held_all; // (bytes, of all of them)
int (*lv_heads_judge)(int kind, const char *html, char *url, size_t cap, int *size);
int (*lv_heads_memory)(size_t n);

static int get(const volatile int *p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }
static void set(volatile int *p, int v) { __atomic_store_n(p, v, __ATOMIC_RELEASE); }
static void soon(pthread_cond_t *c, int ms) { // (waited for under mx, ms at most)
  struct timespec t;
  clock_gettime(CLOCK_REALTIME, &t);
  t.tv_nsec += (long)(ms % 1000) * 1000000L; t.tv_sec += ms / 1000;
  if (t.tv_nsec >= 1000000000L) { t.tv_nsec -= 1000000000L; t.tv_sec++; }
  pthread_cond_timedwait(c, &mx, &t);
}
static int ms_since(const Head *h) { return (int)((sceKernelGetProcessTimeWide() - h->since) / 1000); }

// ---- read by a player ----
static Head *of(LvGrow *g) { return (Head *)g; }
static int h_read(LvGrow *g, int fd, int64_t pos, uint8_t *b, int n) {
  Head *h = of(g);
  (void)fd;
  pthread_mutex_lock(&mx);
  int k = pos < g->have && n > 0 ? g->have - pos < n ? (int)(g->have - pos) : n : 0;
  if (k) memcpy(b, h->b + pos, (size_t)k);
  pthread_mutex_unlock(&mx);
  return k;
}
static void h_wait(LvGrow *g, int64_t pos, int ms) {
  Head *h = of(g);
  pthread_mutex_lock(&mx);
  if (pos > g->have + FAR) g->failed = 1; // (its index is at its end, or it's laid out like that: its other way, then)
  for (int been = 0; g->have <= pos && !lv_grow_over(g) && !h->woken && been < ms; been += 40) {
    // (whoever reads is ahead of the pictures, and may have enough for those that are wanted: only after a moment is there more)
    if (been >= 80 && !h->coming && h->goal <= pos + 1) {
      if (pos + STEP > h->most && pos + STEP > 8 * h->first) { g->failed = 1; break; }
      h->goal = pos + STEP;
      pthread_cond_broadcast(&work);
    }
    soon(&more, ms - been < 40 ? ms - been : 40);
    if (been >= 120 && g->have <= pos && !h->coming) break;
  }
  h->woken = 0;
  pthread_mutex_unlock(&mx);
}
static void h_wake(LvGrow *g) { pthread_mutex_lock(&mx); of(g)->woken = 1; pthread_cond_broadcast(&more); pthread_mutex_unlock(&mx); }
static void h_jump(LvGrow *g, int64_t pos) { (void)g; (void)pos; }
static int64_t h_reach(LvGrow *g, int64_t pos) { return pos > g->have ? pos : g->have; }
static int h_here(LvGrow *g, int64_t (*ab)[2], int most) { if (most < 1 || !g->have) return 0; ab[0][0] = 0; ab[0][1] = g->have; return 1; }

// ---- the threads ----
// (its bytes as they come)
static int took_from(void *u, int64_t at, int64_t all, int part, const char *url) {
  Head *h = u;
  int go = 1;
  pthread_mutex_lock(&mx);
  if (at != h->g.have) go = 0; // (it sends no parts, and there's some of it here: or another file by now)
  else {
    h->part = part;
    if (all > 0) h->g.total = all;
    if (url && url[0] && !h->at && strcmp(url, h->file)) h->at = strdup(url);
  }
  if (!go) { h->bad = 1; h->g.failed = 1; pthread_cond_broadcast(&more); }
  pthread_mutex_unlock(&mx);
  return go;
}
static int room_for(Head *h, int64_t n) { // (under mx)
  if (n <= h->cap) return 1;
  int64_t to = h->cap ? h->cap * 2 : h->goal > n ? h->goal : n;
  if (h->g.total > 0 && (to > h->g.total || h->slow)) to = h->g.total;
  if (to < n) to = n;
  if (held_all + to - h->cap > ALL_MOST || (lv_heads_memory && !lv_heads_memory((size_t)to))) return 0;
  uint8_t *b = realloc(h->b, (size_t)to);
  if (!b) return 0;
  held_all += to - h->cap;
  h->b = b; h->cap = to;
  return 1;
}
static int comes(void *u, const uint8_t *b, size_t n) {
  Head *h = u;
  int go = 0;
  pthread_mutex_lock(&mx);
  if (!h->cancel && room_for(h, h->g.have + (int64_t)n)) {
    memcpy(h->b + h->g.have, b, n);
    __sync_synchronize();
    h->g.have += (int64_t)n;
    // (sent whole though a part was asked for: broken off where that ends, unless there's little more of it)
    go = h->part || h->g.have < h->goal || (h->g.total > 0 && h->g.total <= h->most);
    pthread_cond_broadcast(&more);
  }
  pthread_mutex_unlock(&mx);
  return go;
}
static const LvFlow *flow_of(int k) {
  static LvFlow f[LV_HEADS];
  f[k] = (LvFlow){.begins = took_from, .comes = comes, .u = &heads[k]};
  return &f[k];
}
enum { PAGE = 1, BYTES };
// The next thing to ask for (under mx): everyone's page and first bytes, the best placed first, then the rest of each
static int next_of(int *who) {
  int what = 0;
  long best = 1l << 30;
  if (stopped) return 0;
  for (int k = 0; k < LV_HEADS; k++) {
    Head *h = &heads[k];
    if (!h->on || h->rank < 0 || h->bad || h->cancel || h->may < 0) continue;
    if (h->file && !h->coming && !h->g.done && !h->g.failed) {
      const int early = h->g.have < h->goal;
      const long r = early ? h->rank * 2l : 100000l + h->rank;
      if ((early || (h->whole && h->may == LV_HEAD_MAY && h->g.total > 0 && h->g.total <= h->most)) && r < best) { best = r; what = BYTES; *who = k; }
    }
    if (h->read && h->may == LV_HEAD_ASKED && !h->paging && h->rank * 2l + 1 < best) { best = h->rank * 2l + 1; what = PAGE; *who = k; }
  }
  return what;
}
static void broke(Head *h, const LvGot *g, const char *what) { // (under mx: once more, else its other way)
  if (h->cancel) return;
  if (g->again && ++h->tries < 3) return;
  LOG("heads: %s: %d %s\n", what, g->st, g->err);
  h->bad = 1; h->g.failed = 1;
  pthread_cond_broadcast(&more);
}
static void judged(Head *h, const LvGot *g) {
  char url[1200] = "";
  int size[2] = {0, 0};
  const int r = g->st == 200 && g->b && lv_heads_judge ? lv_heads_judge(h->kind, (const char *)g->b, url, sizeof url, size) : -1;
  pthread_mutex_lock(&mx);
  h->paging = 0;
  if (r == -2) { set(&h->may, LV_HEAD_NEVER); h->g.failed = 1; h->cancel = h->coming; }
  else if (r == 0) {
    if (!h->file) h->file = strdup(url);
    if (!h->file) h->bad = 1;
    h->size[0] = size[0]; h->size[1] = size[1];
    set(&h->may, LV_HEAD_MAY);
    LOG("heads: page read, %d ms\n", ms_since(h));
  } else if (g->st == 200) { h->bad = 1; h->g.failed = 1; } // (a page that says nothing: whoever asks for it the other way says why)
  else broke(h, g, "its page");
  pthread_cond_broadcast(&more);
  pthread_mutex_unlock(&mx);
}
static void came(Head *h, const LvGot *g) {
  pthread_mutex_lock(&mx);
  h->coming = h->slow = 0;
  const int ok = g->st == 206 || g->st == 200;
  if (ok && h->g.total <= 0 && g->st == 200) h->g.total = h->g.have;
  if (ok && h->g.have >= h->g.total && h->g.total > 0) h->g.done = 1;
  if (ok && h->g.have > h->was) { h->tries = 0; LOG("heads: %lld of %lld bytes, %d ms\n", (long long)h->g.have, (long long)h->g.total, ms_since(h)); }
  else if (!h->g.done && !h->bad && (h->part || h->g.have < h->goal)) {
    // (the address it went on to is good for a while only: from the one it has, then)
    LvGot once = *g;
    if (h->at && !h->cancel) { free(h->at); h->at = NULL; once.again = 1; }
    broke(h, &once, "its bytes");
  }
  pthread_cond_broadcast(&more);
  pthread_mutex_unlock(&mx);
}
void lv_heads_main(volatile int *quit) {
  LvMany *m = NULL;
  while (!(quit && *quit)) {
    int k = 0, what = 0;
    pthread_mutex_lock(&mx);
    if (!lv_many_running(m)) while (!(what = next_of(&k)) && !(quit && *quit)) soon(&work, 250);
    pthread_mutex_unlock(&mx);
    if (!m) { if (!(m = lv_many_new(EACH))) { sceKernelDelayThread(200000); continue; } lv_many_set_later(m, 1); }
    while (lv_many_room(m)) {
      char *url = NULL;
      int64_t from = 0, to = 0;
      pthread_mutex_lock(&mx);
      what = next_of(&k);
      Head *h = &heads[k];
      if (what == PAGE) { h->paging = 1; url = h->page; }
      if (what == BYTES) {
        from = h->g.have;
        h->slow = from >= h->goal;
        to = h->slow ? 0 : h->goal; // (0: up to its end)
        if (h->g.total > 0 && to >= h->g.total) to = 0;
        h->coming = 1; h->was = from;
        url = h->at ? h->at : h->file;
      }
      pthread_mutex_unlock(&mx);
      if (!what) break;
      // (its page and its addresses stay as they are while something of it is on its way)
      const int ok = what == PAGE ? lv_many_add(m, url, NULL, 3u << 20, &h->cancel, &heads[k].page) : lv_many_flow(m, url, h->page, from, to, flow_of(k), &h->cancel, h);
      if (!ok) { pthread_mutex_lock(&mx); if (what == PAGE) h->paging = 0; else h->coming = 0; h->bad = 1; h->g.failed = 1; pthread_mutex_unlock(&mx); }
    }
    LvGot g;
    if (!lv_many_next(m, 100, &g)) continue;
    int page = 0;
    Head *h = NULL;
    for (int j = 0; j < LV_HEADS; j++) { if (g.tag == &heads[j].page) { h = &heads[j]; page = 1; } else if (g.tag == &heads[j]) h = &heads[j]; }
    if (h && page) judged(h, &g); else if (h) came(h, &g);
    free(g.b);
    pthread_mutex_lock(&mx);
    if (h && !h->paging && !h->coming) h->cancel = 0;
    pthread_cond_broadcast(&work);
    pthread_mutex_unlock(&mx);
  }
  lv_many_free(m);
}

// ---- the drawing thread's ----
int lv_head_find(uint64_t name) { for (int k = 0; k < LV_HEADS; k++) if (heads[k].on && heads[k].name == name) return k; return -1; }
int lv_head_ask(const LvHeadWant *w, int rank) {
  int k = 0;
  while (k < LV_HEADS && heads[k].on) k++;
  if (k == LV_HEADS || !w->name || (!w->file && !w->read) || (w->read && !w->page)) return -1;
  char *page = w->page ? strdup(w->page) : NULL, *file = w->file ? strdup(w->file) : NULL;
  if ((w->page && !page) || (w->file && !file)) { free(page); free(file); return -1; }
  if (pthread_mutex_trylock(&mx)) { free(page); free(file); return -1; }
  heads[k] = (Head){.on = 1, .name = w->name, .kind = w->kind, .read = w->read, .page = page, .file = file, .first = w->first, .most = w->most, .goal = w->first, .rank = rank, .may = w->read ? LV_HEAD_ASKED : LV_HEAD_MAY,
                    .part = 1, .since = sceKernelGetProcessTimeWide(),
                    // (whole: it's read from its start on, and never sent elsewhere)
                    .g = {.whole = 1, .lead = -1, .later = -1, .read = h_read, .wait = h_wait, .wake = h_wake, .jump = h_jump, .reach = h_reach, .here = h_here}};
  pthread_cond_broadcast(&work);
  pthread_mutex_unlock(&mx);
  return k;
}
void lv_head_wanted(int k, int rank, int whole) {
  Head *h = &heads[k];
  h->rank = rank;
  if (whole == h->whole || pthread_mutex_trylock(&mx)) return; // (asked again with the next frame)
  h->whole = whole;
  pthread_cond_broadcast(&work);
  pthread_mutex_unlock(&mx);
}
int lv_head_drop(int k) {
  Head *h = &heads[k];
  int gone = 0;
  if (!h->on) return 1;
  if (pthread_mutex_trylock(&mx)) return 0;
  h->rank = -1; h->whole = 0;
  if (h->slow) h->cancel = 1; // (a first piece is all but here: its connection stays open for the next one)
  if (!h->paging && !h->coming && !h->g.held) {
    free(h->page); free(h->file); free(h->at); free(h->b);
    held_all -= h->cap;
    memset(h, 0, sizeof *h);
    gone = 1;
  }
  pthread_mutex_unlock(&mx);
  return gone;
}
int lv_head_may(int k) { return get(&heads[k].may); }
int lv_head_bad(int k) { return get(&heads[k].bad); }
const char *lv_head_url(int k) { return get(&heads[k].may) == LV_HEAD_MAY && heads[k].file ? heads[k].file : ""; }
int lv_head_size(int k, int *w, int *h) {
  if (get(&heads[k].may) != LV_HEAD_MAY || heads[k].size[0] <= 0 || heads[k].size[1] <= 0) return 0;
  *w = heads[k].size[0]; *h = heads[k].size[1];
  return 1;
}
int lv_head_ready(int k) { const Head *h = &heads[k]; const int done = h->g.done; __sync_synchronize(); return done ? 2 : h->g.have >= h->first; }
int lv_head_long(int k) { return heads[k].g.total > heads[k].most; }
void lv_heads_stop(int how) {
  const int was = stopped;
  stopped = how;
  // (each frame, as long as it's 2: one begun just then is let go of with the next)
  for (int k = 0; k < LV_HEADS && how == 2; k++) if (heads[k].on && (heads[k].paging || heads[k].coming)) heads[k].cancel = 1;
  if (was && !how && !pthread_mutex_trylock(&mx)) { pthread_cond_broadcast(&work); pthread_mutex_unlock(&mx); }
}
LvGrow *lv_head_grow(int k) { return &heads[k].g; }
void lv_head_spoilt(int k) { set(&heads[k].bad, 1); }
