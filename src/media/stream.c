#include "stream.h"
#include "hls.h"
#include "../core/card.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#ifdef LV_DEBUG
void lv_log_line(const char *b, int n);
#define LOG(...) do { char lb_[256]; int ln_ = snprintf(lb_, sizeof lb_, __VA_ARGS__); lv_log_line(lb_, ln_); } while (0)
#else
#define LOG(...) do { } while (0)
#endif

#define MB (1ll << 20)
#define SPARE (96 * MB)         // (left free on the card)
#define MOST (1536 * MB)        // (of one video)
#define FOUND_FOR 600000000ull  // (an address read from a page is asked again for ten minutes: some run out)
#ifndef CLOSING
#define CLOSING 3000            // (ms: how long a player that's closing is waited for)
#endif
#define CHUNK (256 * 1024)      // (written to the card at a time: it's slow at many small writes)
#define EVER INT64_MAX
#ifndef ROOM_LEAST
#define ROOM_LEAST 16           // (MB: that much is always tried)
#endif
#ifndef ROLL_LEAST
#define ROLL_LEAST 64           // (MB: with less room than that a long one isn't begun)
#endif
#define BIG "Too little room on the memory card for it"
#define PIECE (512 * 1024)        // (of one that only a little is wanted of: asked for at a time, its connection staying open)
#define FILL (-2)                 // (a run that's in no file: what a piece of a video left over of its place, hls.h)
#define AHEAD (256 * 1024)      // (and how near its end whoever reads it is when the next one's asked for)
enum { SLOTS = 18, FEW = 14, LINES = 2, CHUNKS = 6, SPANS = 64 }; // (FEW of them are for those only a little is wanted of)

typedef struct { int64_t a, b; } Span;      // (here: the video's bytes a up to b)
typedef struct { int64_t at, n, in; } Run;  // (n of them from `at` on are from `in` on in its file)
typedef struct { uint8_t *b; int64_t at; int n, state; unsigned turn; } Chunk; // (in memory still. state: 0 free, 1 being filled, 2 to be written)
typedef struct {
  LvGrow g; // (first: a player's download is its slot)
  char path[160];
  char *key, *url, *page;           // (which video; where its file was found, and from which page)
  uint64_t url_at;
  unsigned used, ver;               // (when it was last wanted; one more with each video put here)
  volatile int busy;                // (a thread's to download)
  int kept;                         // (read by so many)
  volatile int little;              // (one of the FEW)
  // ---- what's here of it (under bx) ----
  // (its file only ever grows at its end: a hole in it would be filled with noughts by the card first, and
  //  that takes as long as the bytes themselves)
  Span span[SPANS]; int nspans;     // (in order, none touching the next)
  Run *run; int nruns, cruns;       // (in the video's order)
  int64_t flen;                     // (how long its file is)
  Chunk chunk[CHUNKS];
  struct { int64_t pos; uint64_t t; } rd[2]; // (where it's read, the last place first, and when: two in turn where its sound is far from its pictures)
  int64_t want;                     // (the byte that's waited for; -1: none)
  int woken;
  LvHls *hls; uint64_t hls_at;      // (it comes in pieces: where each of them goes, and from which reading of its address (url_at))
  int64_t index;                    // (an MP4's index comes after everything else: from there on; 0: it doesn't, or that isn't known)
  // ---- one there's no room for whole: only what's round where it's played is kept (roll_) ----
  int roll, made;                   // (0: all of it is; its file is `roll` places of CHUNK bytes, `made` of them there so far)
  int64_t base, front;              // (where the first of those is in the file; the video's bytes up to there stay: its index)
  int64_t *spare; int nspare;       // (places let go of, where the next ones go)
  int64_t took; int ntook;          // (one in pieces: what those that came take on the card)
} Slot;
static Slot sl[SLOTS];
static unsigned turn;
static volatile int resting;        // (lv_stream_rest)
static char dir[120];
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER; // (all but what LvGrow's own notes say)
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;   // (a place was let go of)
// (what's here of each: held a moment at a time, never while the card or the network is waited for)
static pthread_mutex_t bx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t news = PTHREAD_COND_INITIALIZER; // (more of one is here)
static int waiting;                                    // (how many wait for that)
long long (*lv_stream_room)(void);
int (*lv_stream_memory)(size_t n);

static char *copy(const char *s) { return s && s[0] ? strdup(s) : NULL; }
static void set(char **at, char *s) { free(*at); *at = s; }
static uint64_t now_us(void) { return sceKernelGetProcessTimeWide(); }
static void soon(pthread_cond_t *c, pthread_mutex_t *m, int ms) { // (waited for, ms at most)
  struct timespec until;
  clock_gettime(CLOCK_REALTIME, &until);
  if ((until.tv_nsec += ms * 1000000L) >= 1000000000L) { until.tv_nsec -= 1000000000L; until.tv_sec++; }
  pthread_cond_timedwait(c, m, &until);
}

// ---------- what's here of a video (all of it under bx) ----------
static int span_of(const Slot *q, int64_t p) { for (int k = 0; k < q->nspans && q->span[k].a <= p; k++) if (p < q->span[k].b) return k; return -1; }
static int64_t reach_of(const Slot *q, int64_t p) { int k = span_of(q, p); return k < 0 ? p : q->span[k].b; } // (how far it's here from p on: p itself, nothing)
static int64_t next_of(const Slot *q, int64_t p) { for (int k = 0; k < q->nspans; k++) if (q->span[k].a > p) return q->span[k].a; return EVER; } // (where some of it is here again after p)
static int span_add(Slot *q, int64_t a, int64_t b) {
  int k = 0, j;
  while (k < q->nspans && q->span[k].b < a) k++;
  if (k == q->nspans || q->span[k].a > b) {
    if (q->nspans == SPANS) return 0;
    memmove(q->span + k + 1, q->span + k, (size_t)(q->nspans - k) * sizeof *q->span);
    q->span[k] = (Span){a, b};
    q->nspans++;
    return 1;
  }
  if (a < q->span[k].a) q->span[k].a = a;
  for (j = k; j < q->nspans && q->span[j].a <= b; j++) if (q->span[j].b > b) b = q->span[j].b;
  q->span[k].b = b;
  memmove(q->span + k + 1, q->span + j, (size_t)(q->nspans - j) * sizeof *q->span);
  q->nspans -= j - k - 1;
  return 1;
}
static void span_cut(Slot *q, int64_t a, int64_t b) { // (these aren't here after all)
  Span was[SPANS];
  int n = q->nspans;
  memcpy(was, q->span, (size_t)n * sizeof *was);
  q->nspans = 0;
  for (int k = 0; k < n; k++) {
    if (was[k].a < a) span_add(q, was[k].a, was[k].b < a ? was[k].b : a);
    if (was[k].b > b) span_add(q, was[k].a > b ? was[k].a : b, was[k].b);
  }
}
static const Run *run_of(const Slot *q, int64_t p) {
  int lo = 0, hi = q->nruns;
  while (lo < hi) { int m = (lo + hi) / 2; if (q->run[m].at <= p) lo = m + 1; else hi = m; }
  return lo > 0 && p < q->run[lo - 1].at + q->run[lo - 1].n ? &q->run[lo - 1] : NULL;
}
static int run_add(Slot *q, int64_t at, int64_t n, int64_t in) {
  int k = q->nruns;
  while (k > 0 && q->run[k - 1].at > at) k--;
  if (!q->roll && k > 0 && q->run[k - 1].at + q->run[k - 1].n == at && q->run[k - 1].in + q->run[k - 1].n == in) { q->run[k - 1].n += n; return 1; }
  if (q->nruns == q->cruns) {
    Run *r = realloc(q->run, (size_t)(q->cruns + 32) * sizeof *r);
    if (!r) return 0;
    q->run = r; q->cruns += 32;
  }
  memmove(q->run + k + 1, q->run + k, (size_t)(q->nruns - k) * sizeof *q->run);
  q->run[k] = (Run){at, n, in};
  q->nruns++;
  return 1;
}
// ---- bigger than there's room for ----
// A film of three hours is one gigabyte, or four: more than many a card has free, and those were turned down ("Too big for
// the Vita"). It plays all the same: its file is as big as there's room for, what comes next is written over what's
// furthest from where it's read, and no more is fetched ahead than fits.
static int64_t roll_room(const Slot *q) { // (so far ahead)
  if (q->hls && q->ntook && lv_hls_places(q->hls) > 0) { // (in pieces: as many of them as fit. Where they are in the video is a lot wider than what they take)
    const int each = (int)((q->took / q->ntook + CHUNK - 1) / CHUNK); // (a piece fills whole places, and its last one isn't full)
    return q->g.total / lv_hls_places(q->hls) * (q->roll / (each > 0 ? each : 1)) * 6 / 10;
  }
  return ((int64_t)q->roll * CHUNK - q->front - (q->index > 0 && q->g.total > q->index ? q->g.total - q->index : 0)) * 6 / 10;
}
static int roll_start(Slot *q, int64_t most) {
  const int n = (int)((most - q->flen) / CHUNK);
  if (n < (int)(MB * ROLL_LEAST / CHUNK) || !(q->spare = malloc((size_t)n * sizeof *q->spare))) return 0;
  q->roll = n; q->made = q->nspare = 0; q->base = q->flen;
  LOG("stream: more than there's room for, %d MB: what's round where it plays\n", (int)((int64_t)n * CHUNK / MB));
  return 1;
}
static int64_t roll_far(const Slot *q, int64_t a, int64_t b) { // (how far those bytes are from where any is read: behind counts double, that's been seen)
  const uint64_t t = now_us();
  int64_t least = EVER;
  for (int k = 0; k < 3; k++) {
    if (k == 2 ? q->want < 0 : !q->rd[k].t || (k && t - q->rd[k].t > 10000000)) continue;
    const int64_t p = k == 2 ? q->want : q->rd[k].pos, d = b <= p ? (p - b) * 2 : a > p ? a - p : 0;
    if (d < least) least = d;
  }
  return least == EVER ? a : least; // (not played yet: from its start)
}
static void run_drop(Slot *q, int64_t a, int64_t b) { // (the runs that start there: gone, their places free)
  int n = 0;
  for (int k = 0; k < q->nruns; k++) {
    const Run r = q->run[k];
    if (r.at < a || r.at >= b) { q->run[n++] = r; continue; }
    if (r.in >= q->base && q->nspare < q->roll) q->spare[q->nspare++] = r.in;
    q->g.have -= r.n;
    span_cut(q, r.at, r.at + r.n);
  }
  q->nruns = n;
}
// (a place in its file for CHUNK bytes more; -1: there's none)
static int64_t roll_place(Slot *q) {
  if (q->nspare) return q->spare[--q->nspare];
  if (q->made < q->roll) return q->base + (int64_t)q->made++ * CHUNK;
  int64_t most = 0, a = 0, b = 0;
  for (int k = 0; k < q->nruns; k++) {
    const Run *r = &q->run[k];
    if (r->in < q->base || r->at < q->front || (q->index > 0 && r->at >= q->index) || (q->hls && span_of(q, r->at) < 0)) continue; // (one that's just being put together: not this one)
    const int64_t d = roll_far(q, r->at, r->at + r->n);
    if (d > most) { most = d; a = r->at; b = a + r->n; }
  }
  if (most < 2 * CHUNK) return -1;
  if (q->hls) { const int k = lv_hls_of(q->hls, a); a = lv_hls_from(q->hls, k); b = lv_hls_from(q->hls, k + 1); } // (all of a piece, or none of it)
  run_drop(q, a, b);
  return q->nspare ? q->spare[--q->nspare] : -1;
}
static void roll_end(Slot *q) { free(q->spare); q->spare = NULL; q->roll = q->made = q->nspare = q->ntook = 0; q->base = q->front = q->took = 0; }

// (read at p: the same place as before, or the other of the two it's read at in turn, or a new one)
static void read_at(Slot *q, int64_t p) {
  if (q->g.look) return;
  const uint64_t t = now_us();
  const int64_t d0 = llabs(p - q->rd[0].pos), d1 = llabs(p - q->rd[1].pos);
  if (q->rd[0].t && d0 > MB && (!q->rd[1].t || d0 > d1 || d1 > MB)) {
    const int64_t was = q->rd[0].pos;
    const uint64_t at = q->rd[0].t;
    q->rd[1].pos = was; q->rd[1].t = at;
  }
  q->rd[0].pos = p; q->rd[0].t = t;
}

// ---- for who reads it (LvGrow's own) ----
static int grow_read(LvGrow *g, int fd, int64_t pos, uint8_t *b, int n) {
  Slot *q = (Slot *)g;
  int got = 0;
  while (got < n) {
    int64_t in = -1;
    int k = 0;
    pthread_mutex_lock(&bx);
    if (!got) read_at(q, pos);
    for (int c = 0; c < CHUNKS && !k; c++) { // (not on the card yet)
      const Chunk *m = &q->chunk[c];
      if (!m->state || pos < m->at || pos >= m->at + m->n) continue;
      k = m->at + m->n - pos < n - got ? (int)(m->at + m->n - pos) : n - got;
      memcpy(b + got, m->b + (pos - m->at), (size_t)k);
    }
    const Run *r = k ? NULL : run_of(q, pos);
    if (r) { k = r->at + r->n - pos < n - got ? (int)(r->at + r->n - pos) : n - got; in = r->in < 0 ? FILL : r->in + (pos - r->at); }
    if (k) q->want = -1;
    pthread_mutex_unlock(&bx);
    if (!k) break;
    if (in >= 0 && (k = sceIoPread(fd, b + got, (SceSize)k, (SceOff)in)) <= 0) return got ? got : -1;
    if (in >= 0 && q->roll) { // (written over meanwhile? Then it's not here)
      pthread_mutex_lock(&bx);
      const Run *const is = run_of(q, pos);
      const int same = is && is->in + (pos - is->at) == in;
      pthread_mutex_unlock(&bx);
      if (!same) break;
    }
    if (in == FILL) lv_hls_empty(b + got, pos, k);
    got += k; pos += k;
  }
  return got;
}
static void grow_wait(LvGrow *g, int64_t pos, int ms) {
  Slot *q = (Slot *)g;
  const uint64_t until = now_us() + (uint64_t)ms * 1000;
  pthread_mutex_lock(&bx);
  if (span_of(q, pos) < 0 && !g->look) { read_at(q, pos); q->want = pos; }
  waiting++;
  for (uint64_t t; span_of(q, pos) < 0 && !lv_grow_over(g) && !q->woken && (t = now_us()) < until;) soon(&news, &bx, (int)((until - t) / 1000) + 1);
  waiting--;
  q->woken = 0;
  pthread_mutex_unlock(&bx);
}
static void grow_wake(LvGrow *g) {
  pthread_mutex_lock(&bx);
  ((Slot *)g)->woken = 1;
  pthread_cond_broadcast(&news);
  pthread_mutex_unlock(&bx);
}
static void grow_jump(LvGrow *g, int64_t pos) {
  Slot *q = (Slot *)g;
  pthread_mutex_lock(&bx);
  q->rd[0].pos = pos; q->rd[0].t = pos >= 0 ? now_us() : 0;
  q->rd[1].t = 0;
  q->want = pos >= 0 && span_of(q, pos) < 0 ? pos : -1;
  if (q->want >= 0) { g->later = -1; g->lead = g->spare = 0; } // (what was said of the place before says nothing here)
  pthread_mutex_unlock(&bx);
}
static int64_t grow_reach(LvGrow *g, int64_t pos) {
  pthread_mutex_lock(&bx);
  const int64_t r = reach_of((Slot *)g, pos);
  pthread_mutex_unlock(&bx);
  return r;
}
static int64_t grow_at(LvGrow *g, int64_t ms, int64_t *from) { // (one that comes in pieces)
  int64_t pos = 0;
  if (from) *from = 0;
  pthread_mutex_lock(&bx);
  const LvHls *p = ((Slot *)g)->hls;
  if (p) { const int k = lv_hls_when(p, ms); pos = lv_hls_from(p, k); if (from) *from = lv_hls_at(p, k); }
  pthread_mutex_unlock(&bx);
  return pos;
}
static int grow_here(LvGrow *g, int64_t (*ab)[2], int most) {
  const Slot *q = (Slot *)g;
  if (pthread_mutex_trylock(&bx) != 0) return -1; // (the drawing thread's: it doesn't wait, and asks again)
  const int n = q->nspans < most ? q->nspans : most;
  for (int k = 0; k < n; k++) { ab[k][0] = q->span[k].a; ab[k][1] = q->span[k].b; }
  pthread_mutex_unlock(&bx);
  return n;
}

// ---------- the places ----------
// (under mx, no player on it: the video that was there forgotten. Its file stays, to be written over)
static void slot_empty(Slot *q) {
  set(&q->key, NULL); set(&q->url, NULL); set(&q->page, NULL);
  pthread_mutex_lock(&bx);
  const LvGrow was = {.read = grow_read, .wait = grow_wait, .wake = grow_wake, .jump = grow_jump, .reach = grow_reach, .here = grow_here, .lead = -1, .later = -1};
  q->g = was;
  lv_hls_free(q->hls);
  q->hls = NULL; q->hls_at = 0;
  free(q->run);
  q->run = NULL;
  q->nruns = q->cruns = q->nspans = 0;
  q->flen = q->index = 0;
  roll_end(q);
  memset(q->rd, 0, sizeof q->rd);
  q->want = -1;
  q->woken = 0;
  pthread_mutex_unlock(&bx);
  q->used = 0;
  q->little = 0;
  q->ver++;
}
// (its file deleted too. Not under mx: a big one takes the card a while, and the drawing thread looks here)
static void slot_delete(Slot *q) {
  char p[sizeof q->path];
  snprintf(p, sizeof p, "%s", q->path);
  slot_empty(q);
  q->path[0] = 0;
  q->busy = 1;
  pthread_mutex_unlock(&mx);
  if (p[0]) remove(p);
  pthread_mutex_lock(&mx);
  q->busy = 0;
  pthread_cond_broadcast(&cv);
}
static int slot_free(const Slot *q) { return !q->g.held && !q->busy && !q->kept; }
static int slot_of(const char *key) {
  for (int k = 0; k < SLOTS; k++) if (sl[k].key && key && !strcmp(sl[k].key, key)) return k;
  return -1;
}
void lv_stream_start(const char *d) {
  static const char *const exts[] = {"mp4", "webm", "m4v", "mov", "mkv"};
  char p[200];
  pthread_mutex_lock(&mx);
  snprintf(dir, sizeof dir, "%s", d);
  for (int k = 0; k < SLOTS; k++) for (int e = 0; e < 5 && !sl[k].key; e++) { snprintf(p, sizeof p, "%s/play%d.%s", dir, k, exts[e]); remove(p); }
  pthread_mutex_unlock(&mx);
}
const char *lv_stream_path(int s) { return s >= 0 && s < SLOTS ? sl[s].path : ""; }
int64_t lv_stream_have(int s) { return s >= 0 && s < SLOTS ? grow_reach(&sl[s].g, 0) : 0; }
int64_t lv_stream_size(int s) { return s >= 0 && s < SLOTS && sl[s].g.total > 0 ? sl[s].g.total : 0; }
int lv_stream_read(int s, int fd, int64_t at, void *b, int n) { return s >= 0 && s < SLOTS ? grow_read(&sl[s].g, fd, at, b, n) : -1; }
void lv_stream_keep(int s, int on) { if (s >= 0 && s < SLOTS) { pthread_mutex_lock(&mx); sl[s].kept += on ? 1 : -1; if (!on) pthread_cond_broadcast(&cv); pthread_mutex_unlock(&mx); } }
int lv_stream_busy(void) { for (int k = 0; k < SLOTS; k++) if (sl[k].busy && !sl[k].little) return 1; return 0; }
void lv_stream_rest(int on) { resting = on; }
// (mx held: let go of. few: for a card's moving preview, else it's to be played: from now on it's one like the others, and
//  that no more of it was fetched than was wanted then says nothing now)
static LvGrow *stream_of(const char *key, char *path, size_t cap, int few) {
  LvGrow *g = NULL;
  int s = slot_of(key);
  if (s >= 0 && sl[s].g.have > 0) {
    g = &sl[s].g; sl[s].used = ++turn;
    if (path) snprintf(path, cap, "%s", sl[s].path);
    if (!few && sl[s].little) { sl[s].little = 0; if (!sl[s].busy) g->failed = 0; }
  }
  pthread_mutex_unlock(&mx);
  return g;
}
LvGrow *lv_stream_of(const char *key, char *path, size_t cap) { pthread_mutex_lock(&mx); return stream_of(key, path, cap, 0); }
LvGrow *lv_stream_look(const char *key, char *path, size_t cap) { return pthread_mutex_trylock(&mx) == 0 ? stream_of(key, path, cap, 0) : NULL; }
LvGrow *lv_stream_few(const char *key, char *path, size_t cap) { return pthread_mutex_trylock(&mx) == 0 ? stream_of(key, path, cap, 1) : NULL; }
int lv_stream_pieces(int s) { return s >= 0 && s < SLOTS && sl[s].hls != NULL; }
int64_t lv_stream_packed(int s) {
  int64_t n = 0;
  if (s < 0 || s >= SLOTS) return 0;
  pthread_mutex_lock(&bx);
  for (int k = 0; k < sl[s].nruns; k++) if (sl[s].run[k].in >= 0) n += sl[s].run[k].n;
  pthread_mutex_unlock(&bx);
  return n;
}
int lv_stream_read_packed(int s, int fd, int64_t at, void *b, int n) {
  int64_t in = -1;
  if (s < 0 || s >= SLOTS) return -1;
  pthread_mutex_lock(&bx);
  for (int k = 0; k < sl[s].nruns; k++) {
    const Run *r = &sl[s].run[k];
    if (r->in < 0) continue;
    if (at < r->n) { in = r->in + at; if (r->n - at < n) n = (int)(r->n - at); break; }
    at -= r->n;
  }
  pthread_mutex_unlock(&bx);
  if (in < 0 || n <= 0) return 0;
  const int k = sceIoPread(fd, b, (SceSize)n, (SceOff)in);
  return k > 0 ? k : -1;
}
int lv_stream_passing(int s) { return s >= 0 && s < SLOTS && sl[s].g.failed == 2; }
int lv_stream_wipe(void) {
  int left = 0;
  pthread_mutex_lock(&mx);
  const unsigned since = turn;
  for (int k = 0; k < SLOTS; k++) {
    if (!slot_free(&sl[k]) || (int)(sl[k].used - since) > 0) left |= sl[k].path[0] != 0; // (or asked for while this was at the others: a player's about to be on it)
    else if (sl[k].path[0]) slot_delete(&sl[k]);
  }
  pthread_mutex_unlock(&mx);
  return !left;
}
// (under mx: a place for another of the FEW, or of the others: one with nothing in it while there are fewer of that kind than
//  there may be, else the one of them that's longest not wanted. -1: they're all in use. Which places those are changes: one
//  of the FEW that's played is one of the others from then on)
static int slot_oldest(int few) {
  int s = -1, are = 0;
  for (int k = 0; k < SLOTS; k++) are += sl[k].key && sl[k].little == few;
  const int full = are >= (few ? FEW : SLOTS - FEW);
  for (int go = full; go < 3 && s < 0; go += 2) // (none empty though there may be one more: the others have more than theirs)
    for (int k = 0; k < SLOTS; k++) if (slot_free(&sl[k]) && (go == 0 ? !sl[k].key : sl[k].key && sl[k].little == (go == 1 ? few : !few)) && (s < 0 || sl[k].used < sl[s].used)) s = k;
  return s;
}
// The place for that video: its own (the other thread at it is waited for), else the one longest not
// wanted, emptied. A player still closing there is waited for a little (it doesn't say when it's done:
// looked at every 50 ms). (all: a save, that has to have all of it. -2: it can't, only what's round where it plays is kept)
static int slot_take(const LvWant *w, int all, volatile int *cancel) {
  char was[sizeof sl[0].path] = "";
  for (int t = 0; t < CLOSING / 50 && !(cancel && *cancel); t++) {
    pthread_mutex_lock(&mx);
    int s = slot_of(w->key);
    if (s >= 0 && sl[s].busy && w->little) { pthread_mutex_unlock(&mx); return -1; } // (it's being fetched whole: later, then)
    if (s >= 0 && all && sl[s].roll) {
      if (!slot_free(&sl[s])) { pthread_mutex_unlock(&mx); return -2; }
      slot_empty(&sl[s]); // (nobody's at it any more: from its start, and all of it)
      s = -1;
    }
    if (s >= 0 && sl[s].busy) s = t = -1;
    else if (s < 0) {
      s = slot_oldest(w->little != 0);
      if (s >= 0) {
        slot_empty(&sl[s]);
        sl[s].little = w->little != 0;
        snprintf(was, sizeof was, "%s", sl[s].path);
        snprintf(sl[s].path, sizeof sl[s].path, "%s/play%d.%s", dir, s, w->ext && w->ext[0] ? w->ext : "mp4");
        sl[s].key = copy(w->key);
        sl[s].g.name = lv_keep_name(w->key, NULL, NULL); // (what's made of it is kept by that)
        sl[s].page = copy(w->page);
      }
    }
    if (s >= 0) {
      sl[s].used = ++turn; sl[s].busy = 1; sl[s].g.failed = 0;
      if (w->little) sl[s].kept++; else sl[s].little = 0;
      if (w->taken) *w->taken = 1;
    }
    else soon(&cv, &mx, 50);
    pthread_mutex_unlock(&mx);
    if (s >= 0 && was[0] && strcmp(was, sl[s].path)) remove(was); // (of another kind: it isn't written over)
    if (s >= 0) return s;
  }
  return -1;
}
// (how much more may come: as much as the card has room for. Too little: the videos kept from before
//  make room)
static int64_t room_for(const Slot *q) {
  for (int k = 0; k <= SLOTS; k++) {
    long long room = lv_stream_room ? lv_stream_room() : -1;
    if (room < 0) return 400 * MB;
    int old = -1;
    if (room < SPARE + 200 * MB) {
      pthread_mutex_lock(&mx);
      for (int i = 0; i < SLOTS; i++) if (&sl[i] != q && sl[i].path[0] && slot_free(&sl[i]) && (old < 0 || sl[i].used < sl[old].used)) old = i;
      if (old >= 0) slot_delete(&sl[old]);
      pthread_mutex_unlock(&mx);
    }
    if (old < 0) return room - SPARE < ROOM_LEAST * MB ? ROOM_LEAST * MB : room - SPARE > MOST ? MOST : room - SPARE;
  }
  return ROOM_LEAST * MB;
}

// ---------- one download ----------
// Up to two lines at once to the site, each bringing one part after another. Mostly there's one: it brings
// what's played next, on and on. A second one:
//   - where the player has gone to, or reads as well (an index at its end, sound far from its pictures), as
//     long as the first is needed where it is;
//   - at the same place, when the first has gone quiet: whichever brings it first;
//   - when one is too slow for the video, or for a save: a piece each in turn, if that brings more.
typedef struct Get Get;
typedef struct {
  Get *t;
  int on, over;           // (under way; it ended because that's enough)
  int beside;             // (a piece ahead of the other's, only to bring more)
  int held, moved;        // (told to wait; it was asked for where the address before went on to)
  int64_t from, pos, stop, to; // (its first byte, the next, where it ends, and where the site ends it by itself)
  uint64_t asked, heard, needed; // (when it was asked for, when anything last came, when its place was last one that's needed)
  Chunk *c;
  LvFlow f;
} Line;
struct Get {
  char *why;                        // (the words of the thread that asks: LV_WHY bytes)
  Slot *q;
  const char *url, *page;
  char *went;             // (where that address went on to: asked there from then on)
  volatile int *cancel;
  LvMany *m;
  Line line[LINES];
  int st;                 // (over: how)
  int passing;            // (a line just turned down in passing)
  int other, full, big, none, alone; // (another file there now; the card's full; it's too big for it; no memory; the site doesn't like two at once)
  int tries;              // (without anything to show for it)
  int refused, anew;      // (a part of it asked for, and it began to send all of it; how often it was tried again after that)
  uint64_t anew_at;       // (and not again before)
  uint64_t due, off;      // (not asked again before; without Wi-Fi since)
  int64_t most;           // (of its bytes there's room for)
  // two for more
  int pair, better, worse; // (1: it's being tried, 2: it does bring more; and what came of it before)
  uint64_t pair_at, pair_no; // (since when; not again before)
  double pair_was;
  // how fast it comes
  uint64_t came, came_at;  // (bytes, and when the last did)
  uint64_t rate_came, rate_at;
  double sum[2], weight[2], gap, up, before;
  uint64_t before_at; int grows, first; // (it still gets faster: a new connection does for its first moments; from asking to the first of it, ms)
  int watched, tight, few; // (few: only a little of it is wanted)
  volatile int *enough;
  uint64_t warm;           // (until then what comes isn't counted: just asked for elsewhere, its connection gets going)
  // the card
  FILE *f;
  pthread_t writer;
  pthread_cond_t work, room; // (with bx)
  int writes, ending;        // (it has a thread of its own; no more will come)
  unsigned turns;
};

// ---- onto the card ----
// (the chunk that has waited longest, under bx: 1 if there was one)
static int write_one(Get *t) {
  Slot *q = t->q;
  Chunk *c = NULL;
  for (int k = 0; k < CHUNKS; k++) if (q->chunk[k].state == 2 && (!c || q->chunk[k].turn < c->turn)) c = &q->chunk[k];
  if (!c) return 0;
  if (!t->full) {
    const int64_t in = q->roll ? roll_place(q) : q->flen;
    pthread_mutex_unlock(&bx);
    const int ok = in >= 0 && (!t->q->roll || fseeko(t->f, (off_t)in, SEEK_SET) == 0) && fwrite(c->b, 1, (size_t)c->n, t->f) == (size_t)c->n;
    pthread_mutex_lock(&bx);
    if (ok && run_add(q, c->at, c->n, in)) { if (in + c->n > q->flen) q->flen = in + c->n; }
    else t->full = 1;
  }
  if (t->full) { span_cut(q, c->at, c->at + c->n); q->g.have -= c->n; } // (it's nowhere now)
  c->state = 0;
  pthread_cond_broadcast(&t->room);
  return 1;
}
static void *write_main(void *arg) {
  Get *t = arg;
  pthread_mutex_lock(&bx);
  while (write_one(t) || !t->ending) {
    int more = 0;
    for (int k = 0; k < CHUNKS; k++) more |= t->q->chunk[k].state == 2;
    if (!more && !t->ending) pthread_cond_wait(&t->work, &bx);
  }
  pthread_mutex_unlock(&bx);
  return NULL;
}
// (what a line has got of its chunk: to be written)
static void line_flush(Line *l) {
  if (!l->c) return;
  pthread_mutex_lock(&bx);
  l->c->state = l->c->n ? 2 : 0;
  l->c->turn = ++l->t->turns;
  l->c = NULL;
  if (l->t->writes) pthread_cond_signal(&l->t->work);
  else while (write_one(l->t)) {}
  pthread_mutex_unlock(&bx);
}
static void drain(Get *t) { // (under bx: until all of them are on the card)
  for (;;) {
    int more = 0;
    for (int k = 0; k < CHUNKS; k++) more |= t->q->chunk[k].state == 2;
    if (!more) return;
    if (t->writes) soon(&t->room, &bx, 50); else write_one(t);
  }
}
static Chunk *chunk_for(Get *t, int64_t at) {
  Slot *q = t->q;
  Chunk *c = NULL;
  pthread_mutex_lock(&bx);
  for (;;) {
    int busy = 0;
    for (int k = 0; k < CHUNKS && !c; k++) { if (q->chunk[k].state) busy++; else if (q->chunk[k].b || (q->chunk[k].b = malloc(CHUNK))) c = &q->chunk[k]; }
    if (c || t->full || (t->cancel && *t->cancel)) break;
    if (!busy) { t->none = 1; break; }
    if (t->writes) soon(&t->room, &bx, 50); else if (!write_one(t)) break;
  }
  if (c) { c->at = at; c->n = 0; c->state = 1; }
  pthread_mutex_unlock(&bx);
  return c;
}

// ---- off the network ----
// (an MP4 whose index comes last can't start without it: told by its first boxes, before its player's even open)
static void index_look(Slot *q, const uint8_t *b, size_t n) {
  uint64_t at = 0;
  while (at + 16 <= n) {
    const uint8_t *p = b + at;
    uint64_t size = (uint64_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
    if (size == 1) for (int k = size = 0; k < 8; k++) size = size << 8 | p[8 + k];
    if (size >= 8 && size < 64 * MB && memcmp(p + 4, "moov", 4) == 0) q->front = (int64_t)(at + size);
    if (size < 8 || size > (1ull << 40) || memcmp(p + 4, "moov", 4) == 0) return;
    at += size;
    if (memcmp(p + 4, "mdat", 4) == 0) { if (q->g.total > (int64_t)at) q->index = (int64_t)at; return; }
  }
}
static int begins(void *u, int64_t at, int64_t all, int part, const char *url) {
  Line *l = u;
  Get *t = l->t;
  LvGrow *g = &t->q->g;
  // (it isn't the length it was: another file by now, not more of this one)
  if (g->total > 0 && all > 0 && all != g->total && g->have) { t->other = 1; return 0; }
  if (all > 0) g->total = all;
  // (all of it, from its start. Asked for from there, that's all right, and says nothing: many a site that sends
  //  parts answers so. Asked for a part, it may still have been in passing (another of its machines, a second
  //  connection it doesn't like): asked again, at the address as it was at first. Three times, and it only
  //  sends it whole: what's coming from its start goes on, or it begins there again)
  if (part) { t->refused = 0; g->whole = 0; }
  else if (l->from > 0) {
    Line *o = NULL;
    if (++t->refused < 3) { t->passing = l->over = 1; return 0; }
    LOG("stream: this site sends no parts\n");
    g->whole = 1;
    for (int k = 0; k < LINES; k++) if (&t->line[k] != l && t->line[k].on && t->line[k].to == EVER) o = &t->line[k];
    if (o) { o->stop = EVER; l->over = 1; return 0; }
    l->from = l->pos = 0; l->stop = l->to = EVER;
  } else {
    if (t->few && l->to != EVER) g->whole = 1; // (its first part was asked for by name)
    l->stop = l->to = EVER;
  }
  if (url && !t->went && strcmp(url, t->url)) t->went = copy(url);
  if (all > t->most && t->watched && !t->few && !g->whole && !t->q->roll) {
    pthread_mutex_lock(&bx);
    drain(t);
    const int ok = roll_start(t->q, t->most);
    pthread_mutex_unlock(&bx);
    if (!ok) { t->big = 1; return 0; }
  }
  return 1;
}
static int comes(void *u, const uint8_t *b, size_t n) {
  Line *l = u;
  Get *t = l->t;
  Slot *q = t->q;
  const uint64_t now = now_us();
  if (!l->heard) { const int ms = (int)((now - l->asked) / 1000); t->first = t->first ? (t->first * 3 + ms) / 4 : ms; }
  l->heard = t->came_at = now;
  t->came += n;
  if (!l->pos && !q->g.whole && !q->index) index_look(q, b, n);
  while (n) {
    pthread_mutex_lock(&bx);
    const int64_t here = reach_of(q, l->pos), next = next_of(q, l->pos);
    pthread_mutex_unlock(&bx);
    if (here > l->pos) { // (here already: passed over, unless it's a lot)
      line_flush(l);
      if (!q->g.whole && here - l->pos > CHUNK / 2) { l->over = 1; return 0; }
      const size_t k = (uint64_t)(here - l->pos) < n ? (size_t)(here - l->pos) : n;
      l->pos += (int64_t)k; b += k; n -= k;
      continue;
    }
    if (l->pos >= l->stop) { l->over = 1; return 0; }
    if (q->g.have >= t->most && (!q->roll || q->g.whole)) { t->big = 1; return 0; }
    if (!l->c && !(l->c = chunk_for(t, l->pos))) return 0;
    int64_t k = CHUNK - l->c->n;
    if (k > (int64_t)n) k = (int64_t)n;
    if (k > next - l->pos) k = next - l->pos;
    if (k > l->stop - l->pos) k = l->stop - l->pos;
    memcpy(l->c->b + l->c->n, b, (size_t)k);
    pthread_mutex_lock(&bx);
    const int ok = span_add(q, l->pos, l->pos + k);
    if (ok) { l->c->n += (int)k; q->g.have += k; }
    if (waiting) pthread_cond_broadcast(&news);
    pthread_mutex_unlock(&bx);
    if (!ok) { l->over = 1; return 0; } // (in too many pieces: plan() sees to that)
    l->pos += k; b += k; n -= (size_t)k;
    if (l->c->n == CHUNK) line_flush(l);
  }
  if (l->pos < l->stop || l->stop == l->to) return 1; // (where it ends by itself its connection stays open)
  l->over = 1;
  return 0;
}
static void line_stop(Line *l) { if (l->on) { lv_many_stop(l->t->m, l); line_flush(l); l->on = 0; } }
// A line asks for what's from `from` on, up to what's here or what the other one brings
static void line_ask(Line *l, int64_t from, int64_t piece) {
  Get *t = l->t;
  const LvGrow *g = &t->q->g;
  line_stop(l);
  pthread_mutex_lock(&bx);
  l->stop = next_of(t->q, from);
  pthread_mutex_unlock(&bx);
  for (int k = 0; k < LINES; k++) {
    Line *o = &t->line[k];
    if (o == l || !o->on || g->whole) continue;
    if (o->pos > from && o->pos < l->stop) l->stop = o->from > from ? o->from : o->pos;
    if (o->pos < from && o->stop > from) o->stop = from;
  }
  if (piece && from + piece < l->stop && (g->total <= 0 || from + piece < g->total - CHUNK)) l->stop = from + piece;
  l->to = l->stop = g->total > 0 && l->stop >= g->total ? EVER : l->stop;
  l->from = l->pos = from;
  l->asked = l->needed = now_us(); l->heard = 0;
  l->held = l->beside = l->over = 0;
  l->moved = t->went != NULL;
  l->f = (LvFlow){begins, comes, l, &t->q->g.ease};
  l->on = lv_many_flow(t->m, t->went ? t->went : t->url, t->page, from, l->to == EVER ? 0 : l->to, &l->f, t->cancel, l);
  if (g->speed > 0 && !t->line[0].heard && !t->line[1].heard) t->warm = l->asked + (uint64_t)(t->first < 150 ? 450 : t->first > 500 ? 1500 : 3 * t->first) * 1000; // (its speed is known: it'll be that again)
}
// (over: what came of it)
static void line_over(Get *t, const LvGot *o, char *why, size_t cap) {
  Line *l = o->tag;
  LvGrow *g = &t->q->g;
  const int64_t got = l->pos - l->from;
  int more = 0;
  line_flush(l);
  l->on = 0;
  for (int k = 0; k < LINES; k++) more |= t->line[k].on && t->line[k].heard;
  if (t->cancel && *t->cancel) return;
  if (t->other || o->other || (o->st == 416 && g->total > 0)) { t->st = -2; snprintf(why, cap, "The site has another file there now"); return; }
  if (t->full) { t->st = -1; snprintf(why, cap, "No room on the memory card"); return; }
  if (t->big && t->few) { t->st = 206; return; } // (as much as was wanted)
  if (t->big || t->none) { t->st = -1; snprintf(why, cap, t->big ? BIG : "Not enough memory"); return; }
  if (t->passing) { t->passing = 0; set(&t->went, NULL); t->due = now_us() + 150000u * (unsigned)t->refused; return; }
  if ((o->st == 200 || o->st == 206 || o->st == 416) && g->total <= 0 && l->to == EVER) { g->total = o->st == 416 ? g->have : l->pos; return; } // (its length was never said: that was all)
  if (l->over) return;
  if (got >= 64 * 1024) t->tries = 0;
  if (o->st == 200 || o->st == 206) { if (got) return; }
  else if (o->st >= 400 && !o->again && l->moved) { set(&t->went, NULL); return; } // (what it went on to has run out: asked again as at first)
  else if ((more || (t->alone && t->tries < 5)) && (!o->again || o->st >= 0)) { // (turned down with the other going: one at a time, then. It may take the site a moment to see that one's gone)
    t->alone = 1;
    t->due = now_us() + (300000u << t->tries++);
    return;
  }
  else if (!o->again) {
    t->st = o->st;
    snprintf(why, cap, "%s", o->err);
    return;
  }
  if (!t->tries && got >= 64 * 1024) { t->tries = 1; return; } // (it came and broke: at once)
  if (t->tries >= (g->have ? 6 : 3)) { t->st = o->st < 0 || o->st >= 400 ? o->st : -1; snprintf(why, cap, "%s", o->err[0] ? o->err : "The site sends nothing"); return; }
  LOG("stream: broke at %lld (%d, %s)\n", (long long)l->pos, o->st, o->err);
  t->due = now_us() + (uint64_t)(o->wait > 0 && o->wait < 30 ? o->wait * 1000 : 500 << t->tries) * 1000;
  t->tries++;
}

// ---- which places are to be fetched now, and by which line ----
static int quiet(const Get *t, const Line *l, uint64_t now) {
  const LvGrow *g = &t->q->g;
  const int ms = !g->held ? 5000 : g->lead < 6000 ? 1500 : g->lead > 24000 ? 6000 : g->lead / 4; // (sooner when there's little left)
  return !l->held && now - (l->heard ? l->heard : l->asked) > (uint64_t)(l->heard ? ms : 1500 + ms) * 1000;
}
static void plan(Get *t) {
  Slot *q = t->q;
  LvGrow *g = &q->g;
  const uint64_t now = now_us();
  if (t->few && resting) { for (int j = 0; j < LINES; j++) if (t->line[j].on && !t->line[j].held) { t->line[j].held = 1; lv_many_hold(t->m, &t->line[j], 1); } return; }
  const int64_t all = g->total > 0 ? g->total : EVER;
  // (a site that only sent it whole, and it's wanted a good way on from there: a part asked for once more, a few times at most)
  if (g->whole && t->anew < 3 && now > t->anew_at) {
    pthread_mutex_lock(&bx);
    const int64_t far = g->held && q->want >= 0 && span_of(q, q->want) < 0 ? q->want - reach_of(q, 0) : 0;
    pthread_mutex_unlock(&bx);
    if (far > 8ll * (g->speed > 0 ? g->speed : CHUNK)) { t->anew++; t->anew_at = now + 20000000; t->refused = 2; g->whole = 0; }
  }
  const int two = !g->whole && g->total > 0 && !t->alone;
  int64_t need[4], gap = 0, far = EVER;
  const int64_t ahead = q->roll ? roll_room(q) : t->few ? AHEAD : EVER; // (no more than that beyond where it's read)
  int n = 0, urgent = 0, on = 0, first = -1, used[LINES] = {0};
  for (int k = 0; k < LINES; k++) on += t->line[k].on;
  pthread_mutex_lock(&bx);
  if (g->whole) need[n++] = 0; // (as it comes)
  else {
    const int few = q->nspans < SPANS - 4; // (else it's in too many pieces: those joined first)
    const int64_t index = q->index && (t->watched || t->few || g->held) ? reach_of(q, q->index) : EVER;
    if (few && g->held && q->want >= 0 && q->want < all && span_of(q, q->want) < 0) { need[n++] = q->want; urgent = 1; }
    else if (few && index < all) { need[n++] = index; urgent = 2; }
    // (where what's here ends, after each place it's read at)
    for (int i = 0; i < 2 && few; i++) {
      if (!g->held || !q->rd[i].t || (i && now - q->rd[i].t > 3000000)) continue;
      const int64_t p = reach_of(q, q->rd[i].pos);
      if (p - q->rd[i].pos > (q->roll && t->line[0].on + t->line[1].on == 0 ? ahead * 7 / 8 : ahead)) continue; // (a new line only once there's some room again)
      if (p < all && (!n || need[n - 1] != p)) need[n++] = p;
    }
    if (!n && !on) { while (span_of(q, gap) >= 0) gap = reach_of(q, gap); if (gap < all && (t->few ? !g->held && gap < PIECE : !q->roll || (!g->held && gap < q->front + ahead / 2))) need[n++] = gap; }
  }
  if (t->few) far = g->held && q->rd[0].t ? q->rd[0].pos + PIECE + AHEAD : PIECE; // (no line goes on beyond that)
  else if (q->roll) {
    far = q->front + ahead / 2;
    for (int i = 0; i < 2; i++) if (q->rd[i].t && (!i || now - q->rd[i].t < 3000000) && q->rd[i].pos + ahead > far) far = q->rd[i].pos + ahead;
  }
  pthread_mutex_unlock(&bx);
  int64_t near = g->speed * 6ll / 10;
  if (near < CHUNK / 2) near = CHUNK / 2;
  for (int i = 0; i < n && i < (two ? LINES : 1); i++) {
    int k = -1, by = -1;
    for (int j = 0; j < LINES; j++) {
      const Line *l = &t->line[j];
      if (l->on && (g->whole || (l->pos <= need[i] && need[i] < l->stop && need[i] - l->pos <= near)) && (k < 0 || l->pos > t->line[k].pos || (l->pos == t->line[k].pos && l->heard > t->line[k].heard))) k = j;
    }
    if (k >= 0) {
      used[k] = 1;
      if (!i) first = k;
      if (!i && urgent == 1 && t->line[k].heard && !t->line[k].held) urgent = 0; // (the reader has caught up with it: it's coming)
      t->line[k].needed = now;
      if (!two || i || !quiet(t, &t->line[k], now)) continue;
    }
    // (a free one, else the one longest not needed)
    for (int j = 0; j < LINES; j++) if (!used[j] && (by < 0 || !t->line[j].on || (t->line[by].on && t->line[j].needed < t->line[by].needed))) by = j;
    if (by < 0 || now < t->due) continue;
    if (k >= 0 && t->line[by].on) { // (it's there already as well, or somewhere else: that can wait)
      const Line *o = &t->line[by];
      if (o->pos <= need[i] && need[i] < o->stop && need[i] - o->pos <= near) { used[by] = 1; used[k] = 0; continue; }
    }
    if (!t->line[by].on && !lv_many_room(t->m)) continue;
    if (t->alone && on) { // (the one before is over first)
      for (int j = 0; j < LINES; j++) line_stop(&t->line[j]);
      t->due = now + 200000;
      return;
    }
    LOG("stream: from %lld on%s\n", (long long)need[i], k >= 0 ? ", the other's gone quiet" : "");
    if (on && k < 0) for (int j = t->pair = 0; j < LINES; j++) t->line[j].beside = 0; // (gone elsewhere)
    line_ask(&t->line[by], need[i], t->few ? PIECE : 0);
    used[by] = 1;
    if (k >= 0) used[k] = 0; // (the quiet one may go elsewhere)
    if (!i && first < 0) first = by;
  }
  // (both at the same place, one having gone quiet, and now they both bring it: the one behind is let go of)
  if (t->line[0].on && t->line[1].on && !g->whole) {
    Line *l = t->line[0].pos < t->line[1].pos || (t->line[0].pos == t->line[1].pos && t->line[0].asked < t->line[1].asked) ? &t->line[0] : &t->line[1], *o = l == &t->line[0] ? &t->line[1] : &t->line[0];
    const uint64_t both = l->asked > o->asked ? l->asked : o->asked;
    if (l->heard > both && o->heard > both && l->pos >= o->from && o->pos - l->pos < near && l->stop > o->pos) { if (first == (int)(l - t->line)) first = (int)(o - t->line); line_stop(l); }
  }
  // (what isn't needed now: held back while something's waited for, or there's little of what is, and let go
  //  of once it's been so for a while)
  const int low = g->held && (g->need <= 0 || g->lead < 5000);
  for (int j = 0; j < LINES; j++) {
    Line *l = &t->line[j];
    if (!l->on) continue;
    pthread_mutex_lock(&bx);
    const int brought = !g->whole && reach_of(q, l->pos) - l->pos > CHUNK / 2;
    pthread_mutex_unlock(&bx);
    if (brought) { line_stop(l); continue; }
    if (!used[j] && n && !l->beside && low && now - l->needed > 3000000) { line_stop(l); continue; }
    // (its sound far from its pictures: the one there's more of waits for the other, too)
    const int64_t later = g->later;
    const int after = low && later >= 0 && t->line[!j].on && t->line[!j].heard && l->pos >= later && !(t->line[!j].pos >= later && t->line[!j].pos < l->pos);
    const int hold = (after && !urgent) || (first >= 0 && j != first && l->heard && l->pos - l->from > CHUNK && (urgent || (low && !used[j] && !l->beside))) || (l->pos > (l->held && q->roll ? far - 2 * MB : far) && !(urgent && j == first));
    if (hold != l->held) { l->held = hold; if (!hold) l->heard = now; lv_many_hold(t->m, l, hold); } // (it wasn't silent, it was told to wait)
  }
  // two for more: a piece each in turn
  on = 0;
  for (int k = 0; k < LINES; k++) on += t->line[k].on;
  if (urgent) return;
  if (!two || n > 1 || t->few || q->roll) { t->pair = 0; return; }
  // (slow: at its speed the rest won't be here in time, or only just. Or it's a save nobody waits behind)
  const int slow = !g->ease && g->speed > 0 && now >= t->due && (g->held && g->need > 0 ? g->spare < -1500 || (g->lead > 4000 && g->spare < 20000 && (g->speed < g->need * 115ll / 100 || (g->spare < 4000 && g->spare + 1500 < g->lead))) : !g->held && !t->watched && !lv_net_watching);
  Line *a = NULL;
  for (int k = 0; k < LINES; k++) if (t->line[k].on && !t->line[k].beside && (!a || used[k])) a = &t->line[k];
  if (slow && !t->pair && low && on == LINES && a && used[a - t->line]) { // (one's still where it was before, for nobody)
    line_stop(&t->line[a == t->line]);
    on--;
  }
  // (a piece: what one brings in two seconds, more when there's time. And enough that it isn't mostly asking)
  int ms = !g->held ? 8000 : g->lead < 3000 ? 2000 : g->lead > 24000 ? 16000 : g->lead * 2 / 3;
  if (ms < 6 * t->first) ms = 6 * t->first;
  int64_t piece = (int64_t)g->speed * ms / (t->pair ? 2000 : 1000);
  piece = (piece < 2 * CHUNK ? 2 * CHUNK : piece > 64 * CHUNK ? 64 * CHUNK : piece) / CHUNK * CHUNK;
  if (!t->pair) {
    if (!slow || on != 1 || !a || now < t->pair_no || a->pos + 2 * piece > (a->stop < all ? a->stop : all)) return;
    if (!t->better && (!a->heard || t->grows || t->weight[0] < 0.6 || now - a->heard > 500000)) return;
    t->pair = 1 + t->better; t->pair_at = now; t->pair_was = g->speed;
    a->stop = a->pos + piece;
    LOG("stream: two at once (%d KB/s, %d needed)\n", g->speed >> 10, g->need >> 10);
  } else if (now < t->due) return;
  else if (t->pair == 1 && (now - t->pair_at > 5000000 || (now - t->pair_at > 2000000 && t->sum[0] / t->weight[0] > 1.35 * t->pair_was))) {
    t->better = t->sum[0] / t->weight[0] > 1.15 * t->pair_was; // (does it bring more?)
    t->pair = t->better * 2;
    LOG("stream: two at once: %d KB/s, not %d%s\n", (int)(t->sum[0] / t->weight[0]) >> 10, (int)t->pair_was >> 10, t->pair ? "" : ": one again");
    if (!t->pair) t->pair_no = now + (60000000ull << (t->worse < 3 ? t->worse++ : 3));
  } else if (g->held && g->lead > 45000 && g->spare > 20000) t->pair = 0;
  if (!t->pair || on == LINES || !lv_many_room(t->m)) return;
  // (after what's here and what's on its way)
  int64_t p = n ? need[0] : 0;
  pthread_mutex_lock(&bx);
  for (int64_t was = -1; was != p;) {
    was = p;
    p = reach_of(q, p);
    for (int k = 0; k < LINES; k++) { const Line *l = &t->line[k]; if (l->on && p >= l->pos && p < l->stop) p = l->stop; }
  }
  pthread_mutex_unlock(&bx);
  if (p >= all) return;
  for (int k = 0; k < LINES; k++) if (!t->line[k].on) { line_ask(&t->line[k], p, piece); t->line[k].beside = on > 0; break; }
}
// How fast it comes, by the last second and the last five, whichever is less; and the longest it said nothing
static void rates(Get *t) {
  LvGrow *g = &t->q->g;
  const uint64_t now = now_us();
  int on = 0;
  for (int k = 0; k < LINES && now >= t->warm; k++) on |= t->line[k].on && t->line[k].heard && !t->line[k].held;
  if (!t->rate_at || !on) { t->rate_at = on ? now : 0; t->rate_came = t->came; return; }
  const double s = (double)(now - t->rate_at) / 1e6;
  if (s < 0.2) return;
  const double v = (double)(t->came - t->rate_came) / s, still = (double)(now - t->came_at) / 1000;
  double least = 0;
  for (int k = 0; k < 2; k++) {
    const double half = k ? 5 : 1, a = s / (s + half * 1.4427); // (near enough to 1 - 2^(-s / half))
    t->sum[k] += (v - t->sum[k]) * a; t->weight[k] += (1 - t->weight[k]) * a;
    const double e = t->sum[k] / t->weight[k];
    if (!k || e < least) least = e;
  }
  // (faster for a second and a half than it was over the last five: that's how fast it is now)
  const double last = t->sum[0] / t->weight[0];
  t->up = last > 1.25 * t->sum[1] / t->weight[1] ? t->up + s : 0;
  if (t->up > 1.5) { t->sum[1] = t->sum[0]; t->weight[1] = t->weight[0]; t->up = 0; }
  // (still getting faster: what it was before says nothing)
  if (t->grows && least < last) least = last;
  if (now - t->before_at >= 1000000) { t->grows = last > 1.2 * t->before; t->before = last; t->before_at = now; }
  t->gap *= 1 - s / 20;
  if (still > t->gap) t->gap = still;
  g->speed = least < 1 ? 1 : least > 1e9 ? 1000000000 : (int)least;
  g->gap = (int)t->gap;
  t->rate_at = now; t->rate_came = t->came;
}
static void watch(Get *t, int yes) { // (what's fetched for later gives way: a save's, a sync's)
  if (yes == t->tight) return;
  t->tight = yes;
  if (yes) __sync_fetch_and_add(&lv_net_watching, 1); else __sync_fetch_and_sub(&lv_net_watching, 1);
}
// (no more of it is wanted, nobody's reading it: 1 once nothing's left on its way that's worth waiting for, else -1)
static int enough(Get *t) {
  const LvGrow *g = &t->q->g;
  int left = 0;
  if (!t->enough || !*t->enough || g->held) return 0;
  for (int j = 0; j < LINES; j++) {
    Line *l = &t->line[j];
    if (l->on && l->heard && !l->held && l->stop - l->pos < (g->speed > 0 ? g->speed * 6ll / 10 : CHUNK)) left = 1; else line_stop(l);
  }
  return left ? -1 : 1;
}
static int all_here(const Slot *q) { return q->g.total > 0 && q->nspans == 1 && !q->span[0].a && q->span[0].b >= q->g.total; }
// Brings what isn't here yet from that address: 200, all of it is here; else what went wrong
static int get_run(Get *t, LvHttp *h, volatile float *progress) {
  Slot *q = t->q;
  LvGrow *g = &q->g;
  t->st = t->other = t->big = t->tries = t->pair = t->refused = t->passing = 0;
  t->due = t->off = t->rate_at = 0;
  t->m = lv_many_new(LINES);
  if (!t->m) { snprintf(t->why, LV_WHY, "Not enough memory"); return -1; }
  lv_many_set_later(t->m, lv_http_later(h));
  while (!t->st) {
    if (t->cancel && *t->cancel) { snprintf(t->why, LV_WHY, "Cancelled"); t->st = -1; break; }
    if (all_here(q)) { t->st = 200; break; }
    if (t->full || t->none) { snprintf(t->why, LV_WHY, "%s", t->full ? "No room on the memory card" : "Not enough memory"); t->st = -1; break; }
    const int over = enough(t);
    if (over > 0) { t->st = 206; break; }
    // (while there's no Wi-Fi it isn't asked for: waited for, two minutes, if any of it is here)
    if (!lv_net_online()) {
      const uint64_t now = now_us();
      if (!t->off) t->off = now;
      if (!g->have || now - t->off > 120000000) { snprintf(t->why, LV_WHY, "Offline: turn on Wi-Fi in the Vita's settings"); t->st = -1; break; }
    } else { t->off = 0; if (!over) plan(t); }
    LvGot o;
    if (!lv_many_running(t->m)) sceKernelDelayThread(20000);
    else if (lv_many_next(t->m, 40, &o)) line_over(t, &o, t->why, LV_WHY);
    rates(t);
    watch(t, t->watched && (!g->held || g->lead < (t->tight ? 20000 : 10000)));
    lv_http_progress_say(progress, g->have, g->total);
  }
  lv_many_free(t->m);
  t->m = NULL;
  for (int k = 0; k < LINES; k++) { line_flush(&t->line[k]); t->line[k].on = 0; }
  set(&t->went, NULL);
  return t->st;
}
// ---------- one that comes in pieces (hls.h) ----------
// A few places of it at a time, the one that's played next first, their pieces over four lines. One that's long in coming
// (some sites have to look for it first, half a minute or more) gives its line to the others, and is asked for again
// every few seconds meanwhile.
enum { PARTS = 28, KEYS = 8, NEXT = 7, MOST_PART = 24 << 20, ASKS = 9, QUIET = 14 }; // (QUIET: how often one's given up and begun again)
#ifndef SILENT
#define SILENT 60       // (seconds without a byte of the next one until that's the end of it; and at its very beginning, where another source may have it)
#define SILENT_FIRST 25
#endif
typedef struct {
  Get *t;
  int st, sound, i;              // (0 nobody's, 1 to be asked for, 2 on its way, 3 here; its sound's or its pictures', which)
  int tries, quiet;              // (how often it went wrong, and how often nothing came at all)
  uint8_t *b; size_t n, cap;
  uint64_t since, asked, heard, due; // (when it was first asked for, or last brought anything; when it was asked for this time, and what this time brought)
  double worth, said;            // (what a byte of it stands for of the file; how much of that has been counted)
  LvFlow f;
} Part;
typedef struct { Part p[PARTS]; struct { const char *url; uint8_t k[16]; } key[KEYS]; int nkeys, none; } Parts;

static int part_begins(void *u, int64_t at, int64_t all, int part, const char *url) {
  Part *p = u;
  (void)at; (void)part; (void)url;
  if (all > MOST_PART) return 0;
  const LvHls *h = p->t->q->hls;
  p->n = 0;
  p->worth = p->sound || all <= 0 ? 0 : (double)(lv_hls_from(h, p->i + 1) - lv_hls_from(h, p->i)) / (double)all;
  return 1;
}
static int part_comes(void *u, const uint8_t *b, size_t n) {
  Part *p = u;
  Get *t = p->t;
  p->since = p->heard = t->came_at = now_us(); // (slow isn't silent)
  if (p->n + n > MOST_PART) return 0;
  if (p->n + n > p->cap) {
    const size_t cap = (p->n + n) * 3 / 2 + 64 * 1024;
    uint8_t *m = realloc(p->b, cap);
    if (!m) { t->none = 1; return 0; }
    p->b = m; p->cap = cap;
  }
  memcpy(p->b + p->n, b, n);
  p->n += n;
  t->came += (uint64_t)((double)n * p->worth);
  p->said += (double)n * p->worth;
  return 1;
}
static void part_off(Get *t, Part *p) { if (p->st == 2) lv_many_stop(t->m, p); free(p->b); *p = (Part){.t = t}; }
static Part *part_of(Parts *a, int sound, int i) { for (int k = 0; k < PARTS; k++) if (a->p[k].st && a->p[k].sound == sound && a->p[k].i == i) return &a->p[k]; return NULL; }
// (its key: asked for once. 1; 0: it can't be had, *st and the words why)
static int part_key(Get *t, LvHttp *h, Parts *a, const Part *p, const uint8_t **key, int *st) {
  const char *const url = lv_hls_locked(t->q->hls, p->sound, p->i), *why = NULL;
  *key = NULL;
  if (!url) return 1;
  for (int k = 0; k < a->nkeys; k++) if (a->key[k].url == url) { *key = a->key[k].k; return 1; }
  uint8_t *b = NULL;
  size_t n = 0;
  *st = lv_http_get(h, url, &b, &n, 4096, t->cancel, NULL, &why);
  if (*st == 200 && n == 16) {
    const int k = a->nkeys < KEYS ? a->nkeys++ : KEYS - 1;
    memcpy(a->key[k].k, b, 16); a->key[k].url = url;
    *key = a->key[k].k;
  } else { snprintf(t->why, LV_WHY, "%s", *st == 200 ? "The site locks its video" : why && why[0] ? why : "The site sends nothing"); if (*st == 200) *st = -1; }
  free(b);
  return *key != NULL;
}
// (all of a place's pieces are here: made one of, and into the file. 1; 0: not yet; -1: it went wrong)
static int place_done(Get *t, Parts *a, int k) {
  Slot *q = t->q;
  const uint8_t *snd[LV_HLS_SNDS]; size_t sn[LV_HLS_SNDS];
  int first;
  const int n = lv_hls_sounds(q->hls, k, &first);
  Part *p = part_of(a, 0, k);
  if (!p || p->st != 3) return 0;
  for (int i = 0; i < n; i++) { const Part *s = part_of(a, 1, first + i); if (!s || s->st != 3) return 0; snd[i] = s->b; sn[i] = s->n; }
  uint8_t *b;
  size_t len;
  const int r = lv_hls_make(q->hls, k, p->b, p->n, snd, sn, &b, &len);
  const int64_t from = lv_hls_from(q->hls, k), wide = lv_hls_from(q->hls, k + 1) - from;
  if (r) { if (r == -1) t->none = 1; else { snprintf(t->why, LV_WHY, "The site sent something that isn't its video"); t->st = -1; } return -1; }
  pthread_mutex_lock(&bx);
  q->took += (int64_t)len; q->ntook++;
  // (as many bytes as these take, all of them would take: more than there's room for?)
  if (!q->roll && t->watched && (q->ntook >= 3 || q->flen + (int64_t)len > t->most) && (double)q->took / q->ntook * lv_hls_places(q->hls) * 1.1 > (double)t->most && !roll_start(q, t->most)) t->big = 1;
  pthread_mutex_unlock(&bx);
  if (t->big || (!q->roll && q->flen + (int64_t)len > t->most)) { free(b); t->big = 1; return -1; }
  int ok = 1;
  if (q->roll) { // (in places of CHUNK bytes, wherever there's one)
    for (size_t o = 0; o < len && ok; o += CHUNK) {
      const size_t l = len - o < CHUNK ? len - o : CHUNK;
      pthread_mutex_lock(&bx);
      const int64_t in = roll_place(q);
      pthread_mutex_unlock(&bx);
      ok = in >= 0 && fseeko(t->f, (off_t)in, SEEK_SET) == 0 && fwrite(b + o, 1, l, t->f) == l;
      pthread_mutex_lock(&bx);
      ok = ok && run_add(q, from + (int64_t)o, (int64_t)l, in);
      if (ok && in + (int64_t)l > q->flen) q->flen = in + (int64_t)l;
      pthread_mutex_unlock(&bx);
    }
  } else ok = fwrite(b, 1, len, t->f) == len;
  free(b);
  t->came += (uint64_t)((double)wide > p->said ? (double)wide - p->said : 0);
  part_off(t, p);
  pthread_mutex_lock(&bx);
  if (!q->roll) { ok = ok && run_add(q, from, (int64_t)len, q->flen); if (ok) q->flen += (int64_t)len; }
  if (ok && wide > (int64_t)len) ok = run_add(q, from + (int64_t)len, wide - (int64_t)len, FILL);
  ok = ok && span_add(q, from, from + wide);
  if (ok) q->g.have += wide; else t->full = 1;
  if (waiting) pthread_cond_broadcast(&news);
  pthread_mutex_unlock(&bx);
  return ok ? 1 : -1;
}
// (which places are next: from the one that's waited for, or read, on, and then what was left out)
static int places_next(Slot *q, int *k, int most) {
  const int all = lv_hls_places(q->hls);
  int n = 0;
  pthread_mutex_lock(&bx);
  const int64_t p = !q->g.held ? 0 : q->want >= 0 && span_of(q, q->want) < 0 ? q->want : q->rd[0].t ? q->rd[0].pos : 0;
  const int from = lv_hls_of(q->hls, p > 0 ? p : 0);
  // (in as many parts as there may be: those joined first)
  const int few = q->nspans < SPANS - 4;
  const int64_t ahead = q->roll ? roll_room(q) : 0;
  for (int i = 0; i < all && n < most; i++) {
    const int c = few && !q->roll ? (from + i) % all : few ? from + i : i;
    if (q->roll && (c >= all || lv_hls_from(q->hls, c + 1) - (p > 0 ? p : 0) > ahead)) break; // (what it's read from on, and no more than there's room for)
    if (span_of(q, lv_hls_from(q->hls, c)) < 0) k[n++] = c;
  }
  pthread_mutex_unlock(&bx);
  return n;
}
static int hls_text(Get *t, LvHttp *h, const char *url, char **txt) {
  const char *why = NULL;
  size_t n = 0;
  const int st = lv_http_get(h, url, (uint8_t **)txt, &n, 4 << 20, t->cancel, NULL, &why);
  if (st != 200 && why != t->why) snprintf(t->why, LV_WHY, "%s", why && why[0] ? why : "The site sends nothing");
  return st;
}
// (its lists read: 200, else what went wrong. A video that's partly here goes on if they say the same as they did)
static int hls_read(Get *t, LvHttp *h) {
  Slot *q = t->q;
  char *txt = NULL, *snd = NULL, (*u)[2048] = calloc(2, sizeof *u);
  int rate = 0, st = u ? hls_text(t, h, t->url, &txt) : -1;
  const char *why = "The site's list of the video's pieces can't be read", *at = t->url;
  LvHls *n = NULL;
  if (st == 200) {
    const int kind = lv_hls_pick(txt, t->url, 720, u[0], u[1], sizeof *u, &rate);
    if (kind > 0) {
      free(txt); txt = NULL;
      at = u[0];
      if ((st = hls_text(t, h, u[0], &txt)) == 200 && u[1][0]) st = hls_text(t, h, u[1], &snd);
    } else if (kind < 0) { snprintf(t->why, LV_WHY, "%s", why); st = -1; }
  }
  if (st == 200 && !(n = lv_hls_new(txt, at, snd, snd ? u[1] : NULL, rate, &why))) { snprintf(t->why, LV_WHY, "%s", why); st = -1; }
  if (st == 200 && q->hls && q->g.have && !lv_hls_same(q->hls, n)) { snprintf(t->why, LV_WHY, "The site has another file there now"); lv_hls_free(n); st = -2; }
  free(txt); free(snd); free(u);
  if (st != 200) return st;
  pthread_mutex_lock(&bx);
  LvHls *const was = q->hls;
  q->hls = n;
  pthread_mutex_unlock(&bx);
  lv_hls_free(was);
  q->hls_at = q->url_at;
  q->g.length = lv_hls_ms(n);
  q->g.at = grow_at;
  __sync_synchronize();
  q->g.total = lv_hls_from(n, lv_hls_places(n));
  return 200;
}
static int hls_run(Get *t, LvHttp *h, volatile float *progress) {
  Slot *q = t->q;
  LvGrow *g = &q->g;
  Parts *a = NULL;
  t->st = t->other = t->big = t->refused = 0;
  t->off = t->rate_at = 0;
  if (t->few) { snprintf(t->why, LV_WHY, "It has no moving preview"); return -1; }
  if (!q->hls || q->hls_at != q->url_at) { const int st = hls_read(t, h); if (st != 200) return st; }
  t->most = q->flen + room_for(q);
  if (!(a = calloc(1, sizeof *a)) || !(t->m = lv_many_new(4))) { free(a); snprintf(t->why, LV_WHY, "Not enough memory"); return -1; }
  for (int k = 0; k < PARTS; k++) a->p[k].t = t;
  lv_many_set_later(t->m, lv_http_later(h));
  for (uint64_t now = now_us(), was = now; !t->st; was = now) {
    now = now_us();
    // (without Wi-Fi, or asleep in between, nobody was silent)
    if (t->off || now - was > 3000000) for (int i = 0; i < PARTS; i++) if (a->p[i].since) a->p[i].since += now - was;
    if (t->cancel && *t->cancel) { snprintf(t->why, LV_WHY, "Cancelled"); t->st = -1; break; }
    if (all_here(q)) { t->st = 200; break; }
    if (t->full || t->none || t->big) { snprintf(t->why, LV_WHY, "%s", t->full ? "No room on the memory card" : t->big ? BIG : "Not enough memory"); t->st = -1; break; }
    int k[NEXT], on = 0;
    const int nk = places_next(q, k, NEXT);
    if (!lv_net_online()) { // (as get_run)
      if (!t->off) t->off = now;
      if (!g->have || now - t->off > 120000000) { snprintf(t->why, LV_WHY, "Offline: turn on Wi-Fi in the Vita's settings"); t->st = -1; break; }
    } else t->off = 0;
    // (what none of these places takes is let go of: gone elsewhere, or the place it was for is done)
    for (int i = 0; i < PARTS; i++) {
      Part *p = &a->p[i];
      int wanted = !p->st;
      for (int j = 0; j < nk && !wanted; j++) { int f; const int n = lv_hls_sounds(q->hls, k[j], &f); wanted = p->sound ? p->i >= f && p->i < f + n : p->i == k[j]; }
      if (!wanted) part_off(t, p);
    }
    // (and what they do is asked for, in the order they're played in: a place's sound, then its pictures)
    for (int j = 0; j < nk; j++) {
      int f;
      const int n = lv_hls_sounds(q->hls, k[j], &f);
      for (int i = 0; i <= n && !t->off; i++) {
        const int sound = i < n, which = sound ? f + i : k[j];
        Part *p = part_of(a, sound, which);
        for (int c = 0; c < PARTS && !p; c++) if (!a->p[c].st) { p = &a->p[c]; p->st = 1; p->sound = sound; p->i = which; }
        // (silent for longer than it should be: the others' turn, then it's asked for again and waited for a little longer)
        if (p && p->st == 2 && now - (p->heard > p->asked ? p->heard : p->asked) > (p->heard ? 8000000u : 4000000u + (p->quiet < 6 ? p->quiet : 6) * 1000000u)) { lv_many_stop(t->m, p); p->st = 1; p->quiet++; p->due = now + 2000000; }
        if (p && !j && p->st < 3 && p->since && (now - p->since > (k[0] > 2 ? SILENT : SILENT_FIRST) * 1000000ull || p->quiet > QUIET)) { snprintf(t->why, LV_WHY, "The site sends nothing"); t->st = -1; }
        if (!p || p->st != 1 || now < p->due || t->st || !lv_many_room(t->m)) continue;
        char url[2048];
        if (!lv_hls_url(q->hls, sound, which, url, sizeof url)) { snprintf(t->why, LV_WHY, "The site's list of the video's pieces can't be read"); t->st = -1; break; }
        t->came -= (uint64_t)p->said < t->came ? (uint64_t)p->said : t->came;
        p->n = 0; p->said = p->worth = 0; p->heard = 0; p->asked = now;
        if (!p->since) p->since = now;
        p->f = (LvFlow){part_begins, part_comes, p, &g->ease};
        if (lv_many_flow(t->m, url, t->page, 0, 0, &p->f, t->cancel, p)) p->st = 2;
      }
    }
    if (t->st) break;
    LvGot o;
    if (!lv_many_running(t->m)) sceKernelDelayThread(20000);
    else if (lv_many_next(t->m, 40, &o)) {
      Part *p = o.tag;
      const uint8_t *key;
      int st = o.st;
      p->st = 1;
      if (t->cancel && *t->cancel) continue;
      if (st == 206) st = 200;
      if (st == 200 && !p->n) st = -1;
      if (st == 200 && !t->none) {
        if (part_key(t, h, a, p, &key, &st)) {
          if (lv_hls_open(q->hls, p->sound, p->i, key, p->b, &p->n) == 0) p->st = 3;
          else { st = -1; snprintf(o.err, sizeof o.err, "The site sent something that isn't its video"); }
        } else { t->st = st; continue; }
      }
      if (p->st == 3) for (int j = 0; j < nk && place_done(t, a, k[j]) >= 0; j++) {}
      else if (!t->none) {
        // (its address has run out, or it's gone: the lists are read again. Else it's asked for again, a little later each time)
        if (!o.again && (st == 401 || st == 403 || st == 404 || st == 410)) { t->st = st; snprintf(t->why, LV_WHY, "%s", o.err); }
        else if (++p->tries >= ASKS) { t->st = st < 0 || st >= 400 ? st : -1; snprintf(t->why, LV_WHY, "%s", o.err[0] ? o.err : "The site sends nothing"); }
        else p->due = now_us() + (uint64_t)(o.wait > 0 && o.wait < 30 ? o.wait * 1000 : 300 << (p->tries < 5 ? p->tries : 5)) * 1000;
      }
    }
    for (int i = 0; i < PARTS; i++) on |= a->p[i].st == 2 && a->p[i].heard;
    t->line[0].on = on; t->line[0].heard = on ? t->came_at : 0;
    rates(t);
    watch(t, t->watched && (!g->held || g->lead < (t->tight ? 20000 : 10000)));
    lv_http_progress_say(progress, g->have, g->total);
  }
  for (int k = 0; k < PARTS; k++) part_off(t, &a->p[k]);
  t->line[0].on = 0;
  lv_many_free(t->m);
  t->m = NULL;
  free(a);
  return t->st;
}

static int get_begin(Get *t) {
  Slot *q = t->q;
  if (q->flen) t->f = fopen(q->path, "r+b");
  if (t->f && fseeko(t->f, (off_t)q->flen, SEEK_SET) != 0) { fclose(t->f); t->f = NULL; }
  if (!t->f && q->flen) { // (what was there of it is gone)
    if (q->g.held) return 0;
    pthread_mutex_lock(&bx);
    q->nruns = q->nspans = 0; q->flen = q->g.have = 0;
    roll_end(q);
    pthread_mutex_unlock(&bx);
  }
  if (!t->f) t->f = fopen(q->path, "wb");
  if (!t->f) return 0;
  setvbuf(t->f, NULL, _IONBF, 0); // (a chunk at a time)
  pthread_cond_init(&t->work, NULL);
  pthread_cond_init(&t->room, NULL);
  for (int k = 0; k < LINES; k++) t->line[k].t = t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 32 * 1024);
  t->writes = pthread_create(&t->writer, &at, write_main, t) == 0; // (the network isn't kept waiting while the card writes. No thread: it writes itself)
  pthread_attr_destroy(&at);
  return 1;
}
static void get_end(Get *t) {
  Slot *q = t->q;
  if (t->writes) {
    pthread_mutex_lock(&bx);
    t->ending = 1;
    pthread_cond_signal(&t->work);
    pthread_mutex_unlock(&bx);
    pthread_join(t->writer, NULL);
  }
  if (fclose(t->f) != 0) t->full = 1;
  pthread_mutex_lock(&bx);
  for (int k = 0; k < CHUNKS; k++) { free(q->chunk[k].b); q->chunk[k].b = NULL; q->chunk[k].state = 0; }
  pthread_mutex_unlock(&bx);
  pthread_cond_destroy(&t->work);
  pthread_cond_destroy(&t->room);
}

int lv_stream_get(LvHttp *h, const LvWant *w, volatile int *cancel, volatile float *progress, int *slot, const char **err) {
  char url[2048], alt[2048];
  const long long room = w->little && lv_stream_room ? lv_stream_room() : -1;
  if (room >= 0 && room < SPARE) { *slot = -1; if (err) *err = "No room on the memory card"; return -1; } // (nothing makes room for a card's picture)
  int s = *slot = slot_take(w, !w->little && lv_http_later(h), cancel), st = -1, now = 0, gave = 0; // (now: its address was read just now; gave: its other copy is asked for)
  if (s < 0) { *slot = -1; if (err) *err = s == -2 ? BIG : "The video before is still closing"; return -1; }
  Slot *q = &sl[s];
  LvGrow *g = &q->g;
  if (g->done) return 200;
  Get t = {.q = q, .cancel = cancel, .watched = !lv_http_later(h), .why = lv_http_why(h)}; // (the asking thread's own words: a save of the same video says its own)
  t.why[0] = 0;
  if (err) *err = t.why;
  t.few = w->little != 0;
  if (t.few) { t.watched = 0; t.enough = w->enough; }
  watch(&t, t.watched);
  t.most = !t.few ? g->have + room_for(q) : g->have < w->little ? w->little : g->have + w->little;
  const int open = get_begin(&t);
  if (!open) snprintf(t.why, LV_WHY, "No room on the memory card");
  for (int k = 0; k < 4 && open; k++) {
    if (all_here(q)) { st = 200; break; }
    pthread_mutex_lock(&mx);
    if (q->url && w->find && now_us() - q->url_at > FOUND_FOR) set(&q->url, NULL);
    snprintf(url, sizeof url, "%s", q->url ? q->url : "");
    pthread_mutex_unlock(&mx);
    if (!url[0]) {
      now = 1;
      if (!w->find) snprintf(url, sizeof url, "%s", w->file ? w->file : "");
      else {
        const char *why = NULL;
        if (w->find(h, w->page, url, sizeof url, cancel, &why, w->u) != 0) {
          if (why != t.why) snprintf(t.why, LV_WHY, "%s", why ? why : "The video's page couldn't be read"); // (said in this very place already, mostly)
          st = -1; break;
        }
      }
      if (!url[0]) { snprintf(t.why, LV_WHY, "The video has no address"); st = -1; break; }
      pthread_mutex_lock(&mx);
      set(&q->url, copy(url));
      q->url_at = now_us();
      pthread_mutex_unlock(&mx);
    }
    const int64_t from = g->have;
    t.url = url; t.page = w->page;
    st = q->hls || lv_hls_is(url) ? hls_run(&t, h, progress) : get_run(&t, h, progress);
    LOG("stream: slot %d from %lld: %d, %lld of %lld\n", s, (long long)from, st, (long long)g->have, (long long)g->total);
    if (st == 200 || (cancel && *cancel)) break;
    int gone = st == 403 || st == 404 || st == 410;
    if (!gone && st != -2) break; // (cut short: not its address's fault)
    // (its address has run out, by now or while it came: read again from its page, and on from there)
    if (g->have > from + 64 * 1024) k = now = 0;
    if (!now) { pthread_mutex_lock(&mx); set(&q->url, NULL); pthread_mutex_unlock(&mx); continue; }
    if (gone && !from && gave < 2 && w->other && w->other(url, alt, sizeof alt) == 0) {
      gave++; // (a smaller one, and one smaller yet)
      pthread_mutex_lock(&mx); set(&q->url, copy(alt)); q->url_at = now_us(); pthread_mutex_unlock(&mx);
      continue;
    }
    if (st != -2 || g->held) break;
    // (what's there can't be added to: from its start)
    pthread_mutex_lock(&bx);
    drain(&t);
    q->nruns = q->nspans = 0; q->flen = q->index = 0;
    roll_end(q);
    g->have = g->total = 0;
    lv_hls_free(q->hls);
    q->hls = NULL;
    pthread_mutex_unlock(&bx);
    fseeko(t.f, 0, SEEK_SET);
  }
  if (open) get_end(&t);
  if (st == 200 && t.full) { st = -1; snprintf(t.why, LV_WHY, "No room on the memory card"); }
  watch(&t, 0);
  pthread_mutex_lock(&mx);
  // (stopped because nobody wants it now: no more comes for the moment, but it isn't failed. A player
  //  just opened on what's there waits for the rest to go on)
  if (st != 200 && !(cancel && *cancel)) { g->speed = g->gap = 0; g->failed = open && !t.full && !t.big && !t.none ? 2 : 1; }
  if (st != 200) { q->busy = 0; pthread_cond_broadcast(&cv); }
  pthread_mutex_unlock(&mx);
  pthread_mutex_lock(&bx);
  pthread_cond_broadcast(&news);
  pthread_mutex_unlock(&bx);
  return st;
}
void lv_stream_checked(int s, int ok) {
  if (s < 0 || s >= SLOTS) return;
  pthread_mutex_lock(&mx);
  if (ok) { __sync_synchronize(); sl[s].g.done = 1; }
  else { sl[s].g.failed = 1; set(&sl[s].key, NULL); sl[s].used = 0; }
  sl[s].busy = 0;
  pthread_cond_broadcast(&cv);
  pthread_mutex_unlock(&mx);
  pthread_mutex_lock(&bx);
  pthread_cond_broadcast(&news);
  pthread_mutex_unlock(&bx);
}
