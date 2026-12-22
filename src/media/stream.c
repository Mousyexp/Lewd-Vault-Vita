#include "stream.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>

#ifdef LV_DEBUG
void lv_log_line(const char *b, int n);
#define LOG(...) do { char lb_[256]; int ln_ = snprintf(lb_, sizeof lb_, __VA_ARGS__); lv_log_line(lb_, ln_); } while (0)
#else
#define LOG(...) do { } while (0)
#endif

#define SLOTS 4
#define MB (1ll << 20)
#define SPARE (96 * MB)         // (left free on the card)
#define MOST (1536 * MB)        // (of one video)
#define TAIL_MOST (8 * MB)      // (of a file's end, in memory)
#define FOUND_FOR 600000000ull  // (an address read from a page is asked again for ten minutes: some run out)

typedef struct {
  LvGrow g; // (first: a player's download is its slot)
  char path[160];
  char *key, *url, *page, *cookies; // (which video; where its file was found, from which page, and with what cookies)
  uint64_t url_at;
  unsigned used, ver;               // (when it was last wanted; one more with each video put here)
  volatile int busy;                // (a thread's to download)
  int kept, brought;                // (read by so many; its end was asked for, whatever came of it)
  uint8_t *tail;                    // (g.tail's memory)
} Slot;
static Slot sl[SLOTS];
static unsigned turn;
static char dir[120];
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER; // (all but what LvGrow's own notes say)
long long (*lv_stream_room)(void);
int (*lv_stream_memory)(size_t n);

static char *copy(const char *s) { return s && s[0] ? strdup(s) : NULL; }
static void set(char **at, char *s) { free(*at); *at = s; }

// (under mx, no player on it: the video that was there forgotten. Its file stays, to be written over)
static void slot_empty(Slot *q) {
  set(&q->key, NULL); set(&q->url, NULL); set(&q->page, NULL); set(&q->cookies, NULL);
  q->g.tail = NULL;
  free(q->tail);
  q->tail = NULL;
  q->g.have = q->g.total = 0;
  q->g.done = q->g.failed = q->brought = 0;
  q->g.tail_from = q->g.tail_n = 0;
  q->used = 0;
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
int64_t lv_stream_have(int s) { return s >= 0 && s < SLOTS ? sl[s].g.have : 0; }
void lv_stream_keep(int s, int on) { if (s >= 0 && s < SLOTS) { pthread_mutex_lock(&mx); sl[s].kept += on ? 1 : -1; pthread_mutex_unlock(&mx); } }
int lv_stream_busy(void) { for (int k = 0; k < SLOTS; k++) if (sl[k].busy) return 1; return 0; }
LvGrow *lv_stream_of(const char *key, char *path, size_t cap) {
  LvGrow *g = NULL;
  pthread_mutex_lock(&mx);
  int s = slot_of(key);
  if (s >= 0 && sl[s].g.have > 0) { g = &sl[s].g; sl[s].used = ++turn; if (path) snprintf(path, cap, "%s", sl[s].path); }
  pthread_mutex_unlock(&mx);
  return g;
}
int lv_stream_wipe(void) {
  int left = 0;
  pthread_mutex_lock(&mx);
  for (int k = 0; k < SLOTS; k++) {
    if (!slot_free(&sl[k])) left |= sl[k].path[0] != 0;
    else if (sl[k].path[0]) slot_delete(&sl[k]);
  }
  pthread_mutex_unlock(&mx);
  return !left;
}

// The end of a file whose index is there, ahead of the rest (LvGrow.bring): a connection of its own, on
// the thread of the player that waits for it.
static int64_t end_get(LvHttp *h, Slot *q, int64_t from, volatile int *cancel) {
  char *url = NULL, *page = NULL, *cookies = NULL;
  pthread_mutex_lock(&mx);
  unsigned ver = q->ver;
  int64_t total = q->g.total;
  int go = !q->brought && !q->g.tail && q->url && from > 0 && total > from && total - from <= TAIL_MOST;
  if (go) { q->brought = 1; url = copy(q->url); page = copy(q->page); cookies = copy(q->cookies); }
  pthread_mutex_unlock(&mx);
  if (!go || !url || (lv_stream_memory && !lv_stream_memory((size_t)(total - from) + (size_t)(4 * MB)))) { free(url); free(page); free(cookies); return 0; }
  LvHttp *own = h ? NULL : lv_http_new();
  uint8_t *b = NULL;
  size_t n = 0;
  int st = -1;
  if (own) lv_http_add_cookies(own, cookies);
  if (h || own) {
    lv_http_set_referer(h ? h : own, page);
    st = lv_http_get_part(h ? h : own, url, from, total - 1, &b, &n, cancel, NULL);
    if (h) lv_http_set_referer(h, NULL);
  }
  lv_http_free(own);
  LOG("stream: its end, %lld bytes from %lld: %d\n", (long long)(total - from), (long long)from, st);
  pthread_mutex_lock(&mx);
  if (st == 206 && (int64_t)n == total - from && q->ver == ver && !q->tail) {
    q->tail = b; b = NULL;
    q->g.tail_from = from; q->g.tail_n = (int64_t)n;
    __sync_synchronize();
    q->g.tail = q->tail;
  } else {
    n = 0;
    if (*cancel && q->ver == ver) q->brought = 0; // (not wanted just now: maybe later)
  }
  pthread_mutex_unlock(&mx);
  free(b); free(url); free(page); free(cookies);
  return (int64_t)n;
}
static void bring(LvGrow *g, int64_t from, volatile int *cancel) { end_get(NULL, (Slot *)g, from, cancel); }

// Where an MP4's index is when it comes after its pictures: past them, by what its start says (its
// boxes: each says how long it is). 0: before them, or it isn't known.
static int64_t index_after(const char *path, int64_t have, int64_t total) {
  FILE *f = fopen(path, "rb");
  int64_t at = 0, r = 0;
  for (int k = 0; f && k < 16 && at + 16 <= have; k++) {
    uint8_t b[16];
    if (fseeko(f, (off_t)at, SEEK_SET) != 0 || fread(b, 1, 16, f) != 16) break;
    uint64_t n = (uint64_t)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3];
    if (n == 1) { n = 0; for (int i = 8; i < 16; i++) n = n << 8 | b[i]; }
    if (!k && memcmp(b + 4, "ftyp", 4)) break;
    if (!memcmp(b + 4, "moov", 4) || n < 8 || n > (uint64_t)total) break;
    at += (int64_t)n;
    if (!memcmp(b + 4, "mdat", 4)) { r = at; break; }
  }
  if (f) fclose(f);
  return r > have && r < total ? r : 0;
}

// The place for that video: its own (the other thread at it is waited for), else the one longest not
// wanted, emptied. A player still closing there is waited for a little.
static int slot_take(const LvWant *w, volatile int *cancel) {
  char was[sizeof sl[0].path] = "";
  for (int t = 0; t < 60 && !(cancel && *cancel); t++) {
    pthread_mutex_lock(&mx);
    int s = slot_of(w->key);
    if (s >= 0 && sl[s].busy) s = t = -1;
    else if (s < 0) {
      for (int k = 0; k < SLOTS; k++) if (slot_free(&sl[k]) && (s < 0 || sl[k].used < sl[s].used)) s = k;
      if (s >= 0) {
        slot_empty(&sl[s]);
        snprintf(was, sizeof was, "%s", sl[s].path);
        snprintf(sl[s].path, sizeof sl[s].path, "%s/play%d.%s", dir, s, w->ext && w->ext[0] ? w->ext : "mp4");
        sl[s].key = copy(w->key);
        sl[s].page = copy(w->page);
        sl[s].g.bring = bring;
      }
    }
    if (s >= 0) { sl[s].used = ++turn; sl[s].busy = 1; sl[s].g.failed = 0; }
    pthread_mutex_unlock(&mx);
    if (s >= 0 && was[0] && strcmp(was, sl[s].path)) remove(was); // (of another kind: it isn't written over)
    if (s >= 0) return s;
    sceKernelDelayThread(50000);
  }
  return -1;
}
// (how much more may come: as much as the card has room for. Too little: the videos kept from before
//  make room, but not for one only fetched ahead)
static int64_t room_for(const Slot *q, const LvWant *w) {
  for (int k = 0; k <= SLOTS; k++) {
    long long room = lv_stream_room ? lv_stream_room() : -1;
    if (room < 0) return 400 * MB;
    int old = -1;
    if (room < SPARE + (w->upto ? 300 : 200) * MB) {
      if (w->upto) return 0;
      pthread_mutex_lock(&mx);
      for (int i = 0; i < SLOTS; i++) if (&sl[i] != q && sl[i].path[0] && slot_free(&sl[i]) && (old < 0 || sl[i].used < sl[old].used)) old = i;
      if (old >= 0) slot_delete(&sl[old]);
      pthread_mutex_unlock(&mx);
    }
    if (old < 0) return room - SPARE < 16 * MB ? 16 * MB : room - SPARE > MOST ? MOST : room - SPARE;
  }
  return 16 * MB;
}

int lv_stream_get(LvHttp *h, const LvWant *w, volatile int *cancel, volatile float *progress, int *slot, const char **err) {
  char url[2048], alt[2048];
  int s = *slot = slot_take(w, cancel), st = -1, now = 0, gave = 0; // (now: its address was read just now; gave: its other copy is asked for)
  if (s < 0) { if (err) *err = "The video before is still closing"; return -1; }
  Slot *q = &sl[s];
  LvGrow *g = &q->g;
  if (g->done) { st = 200; goto over; }
  int64_t room = room_for(q, w);
  if (room <= 0) { if (err) *err = "No room on the memory card"; goto over; }
  for (int k = 0; k < 4; k++) {
    if (g->total > 0 && g->have >= g->total) { st = 200; break; }
    if (w->upto > 0 && g->have >= w->upto) { st = 206; break; }
    pthread_mutex_lock(&mx);
    if (q->url && w->find && sceKernelGetProcessTimeWide() - q->url_at > FOUND_FOR) set(&q->url, NULL);
    snprintf(url, sizeof url, "%s", q->url ? q->url : "");
    pthread_mutex_unlock(&mx);
    if (!url[0]) {
      now = 1;
      if (!w->find) snprintf(url, sizeof url, "%s", w->file ? w->file : "");
      else if (w->find(h, w->page, url, sizeof url, cancel, err, w->u) != 0) { st = -1; break; }
      if (!url[0]) { if (err) *err = "The video has no address"; st = -1; break; }
      pthread_mutex_lock(&mx);
      set(&q->url, copy(url));
      set(&q->cookies, lv_http_cookies(h));
      q->url_at = sceKernelGetProcessTimeWide();
      pthread_mutex_unlock(&mx);
    }
    int64_t from = g->have, most = from + room < MOST ? from + room : MOST;
    lv_http_set_referer(h, w->page);
    st = lv_http_stream_file(h, url, q->path, from, w->upto, (size_t)most, cancel, progress, &g->have, &g->total, err);
    lv_http_set_referer(h, NULL);
    LOG("stream: slot %d from %lld: %d, %lld of %lld\n", s, (long long)from, st, (long long)g->have, (long long)g->total);
    if (st == 200 || st == 206 || (cancel && *cancel)) break;
    int gone = st == 403 || st == 404 || st == 410;
    if (!gone && st != -2) break; // (cut short: not its address's fault)
    // (its address has run out, by now or while it came: read again from its page, and on from there)
    if (g->have > from + 64 * 1024) k = now = 0;
    if (!now) { pthread_mutex_lock(&mx); set(&q->url, NULL); pthread_mutex_unlock(&mx); continue; }
    if (gone && !from && !gave && w->other && w->other(url, alt, sizeof alt) == 0) {
      gave = 1;
      pthread_mutex_lock(&mx); set(&q->url, copy(alt)); q->url_at = sceKernelGetProcessTimeWide(); pthread_mutex_unlock(&mx);
      continue;
    }
    if (st != -2 || g->held) break;
    g->have = 0; g->total = 0; // (what's there can't be added to: from its start)
  }
  // (fetched ahead, and its index at its end: that too, so it can start from what's here)
  if (st == 206 && g->total > 0) { int64_t at = index_after(q->path, g->have, g->total); if (at) end_get(h, q, at, cancel); }
over:
  pthread_mutex_lock(&mx);
  // (stopped because nobody wants it now: no more comes for the moment, but it isn't failed. A player
  //  just opened on what's there waits for the rest to go on)
  if (st != 200 && st != 206 && !(cancel && *cancel)) g->failed = 1;
  if (st != 200) q->busy = 0;
  pthread_mutex_unlock(&mx);
  return st;
}
void lv_stream_checked(int s, int ok) {
  if (s < 0 || s >= SLOTS) return;
  pthread_mutex_lock(&mx);
  if (ok) { __sync_synchronize(); sl[s].g.done = 1; sl[s].g.hurry = 1; }
  else { sl[s].g.failed = 1; set(&sl[s].key, NULL); sl[s].used = 0; }
  sl[s].busy = 0;
  pthread_mutex_unlock(&mx);
}
