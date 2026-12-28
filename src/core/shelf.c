#include "shelf.h"
#include "lvcrypt.h"
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { BATCH = 4 << 20, SMALL = 3 << 19, MOST_ONE = 1 << 20, GAP = 48 << 10, READ = 384 << 10, OPEN = 3, ENTRY = 24, HEAD = 12 };
typedef struct { int pins, gone; size_t n; uint8_t b[]; } Blob; // (gone: free once nobody looks at it)
typedef struct { LvShelfKey k; int seg; uint32_t off, len, check; Blob *mem; unsigned used; signed char coming; } Rec; // (seg: which batch, or -1: not written yet)
typedef struct { unsigned no; int64_t bytes; int live; } Seg;
struct LvShelf {
  char dir[300]; uint8_t key[32]; int has_key;
  int64_t most; size_t room, mem, waits;
  pthread_mutex_t mx, io, wr; pthread_cond_t cv; // (mx: all of this; io: the batches read, or taken away; wr: who writes one. wr first, then io, then mx)
  Rec *r; int n, cap; int *at; unsigned atn; // (at: a table of 1 + a record's place, open, atn a power of two)
  Seg *s; int ns, scap; unsigned next, tick, turn, reads;
  struct { LvFile f; unsigned no; unsigned used; } open[OPEN];
};

static uint32_t check_of(const uint8_t *b, size_t n) {
  uint32_t h = 2166136261u ^ (uint32_t)n;
  size_t k = 0;
  for (; k + 4 <= n; k += 4) { uint32_t w; memcpy(&w, b + k, 4); h = (h ^ w) * 16777619u; h = h << 13 | h >> 19; }
  for (; k < n; k++) h = (h ^ b[k]) * 16777619u;
  return h;
}
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put_entry(uint8_t *p, LvShelfKey k, uint32_t off, uint32_t len, uint32_t check) { put32(p, (uint32_t)k.name); put32(p + 4, (uint32_t)(k.name >> 32)); put32(p + 8, k.kind); put32(p + 12, off); put32(p + 16, len); put32(p + 20, check); }

// ---------- which are there (mx held) ----------
static unsigned slot(const LvShelf *s, LvShelfKey k) { return (unsigned)((k.name ^ (k.name >> 29) ^ (uint64_t)k.kind * 0x9E3779B1u) & (s->atn - 1)); }
static int find(const LvShelf *s, LvShelfKey k) {
  if (!s->atn) return -1;
  for (unsigned i = slot(s, k); s->at[i]; i = (i + 1) & (s->atn - 1)) { const Rec *r = &s->r[s->at[i] - 1]; if (r->k.name == k.name && r->k.kind == k.kind) return s->at[i] - 1; }
  return -1;
}
static int table(LvShelf *s) { // (made anew, for as many as there are and half as many more)
  unsigned n = 256;
  while (n < (unsigned)s->n * 3 + 64) n *= 2;
  int *t = calloc(n, sizeof *t);
  if (!t) return 0;
  free(s->at); s->at = t; s->atn = n;
  for (int k = 0; k < s->n; k++) { unsigned i = slot(s, s->r[k].k); while (t[i]) i = (i + 1) & (n - 1); t[i] = k + 1; }
  return 1;
}
static void blob_go(LvShelf *s, Rec *r) { // (its copy in memory let go of)
  Blob *b = r->mem;
  if (!b) return;
  s->mem -= b->n; if (r->seg < 0) s->waits -= b->n;
  r->mem = NULL;
  if (b->pins) b->gone = 1; else free(b);
}
static int seg_at(const LvShelf *s, unsigned no) { for (int k = 0; k < s->ns; k++) if (s->s[k].no == no) return k; return -1; }
static void rec_off(LvShelf *s, Rec *r) { if (r->seg >= 0) { const int k = seg_at(s, (unsigned)r->seg); if (k >= 0) s->s[k].live--; } }
static void rec_go(LvShelf *s, int at) { // (nobody's any more: the last one takes its place)
  Rec *r = &s->r[at];
  rec_off(s, r); blob_go(s, r);
  // (out of the table, those after it moved up)
  unsigned i = slot(s, r->k), j;
  while (s->at[i] != at + 1) i = (i + 1) & (s->atn - 1);
  s->at[i] = 0;
  for (j = (i + 1) & (s->atn - 1); s->at[j]; j = (j + 1) & (s->atn - 1)) {
    const unsigned h = slot(s, s->r[s->at[j] - 1].k);
    if (((j - h) & (s->atn - 1)) >= ((j - i) & (s->atn - 1))) { s->at[i] = s->at[j]; s->at[j] = 0; i = j; }
  }
  const int last = --s->n;
  if (at != last) {
    i = slot(s, s->r[last].k);
    while (s->at[i] != last + 1) i = (i + 1) & (s->atn - 1);
    s->at[i] = at + 1; s->r[at] = s->r[last];
  }
}
static Rec *rec_new(LvShelf *s, LvShelfKey k) { // (NULL: no memory)
  const int was = find(s, k);
  if (was >= 0) { Rec *r = &s->r[was]; rec_off(s, r); blob_go(s, r); r->seg = -1; r->coming = 0; return r; }
  if (s->n == s->cap) { const int c = s->cap ? s->cap * 2 : 256; Rec *r = realloc(s->r, (size_t)c * sizeof *r); if (!r) return NULL; s->r = r; s->cap = c; }
  if ((unsigned)s->n * 2 + 2 > s->atn && !table(s)) return NULL;
  s->r[s->n] = (Rec){.k = k, .seg = -1};
  unsigned i = slot(s, k);
  while (s->at[i]) i = (i + 1) & (s->atn - 1);
  s->at[i] = ++s->n;
  return &s->r[s->n - 1];
}
// (more in memory than there's room for: those not looked at for longest go)
static void shed(LvShelf *s) {
  while (s->mem - s->waits > s->room) {
    Rec *old = NULL;
    for (int k = 0; k < s->n; k++) { Rec *r = &s->r[k]; if (r->mem && r->seg >= 0 && !r->mem->pins && (!old || (int)(r->used - old->used) < 0)) old = r; }
    if (!old) return;
    // (all of about that age in one go: this looks through them all)
    const unsigned to = old->used + (s->tick - old->used) / 8;
    for (int k = 0; k < s->n && s->mem - s->waits > s->room; k++) { Rec *r = &s->r[k]; if (r->mem && r->seg >= 0 && !r->mem->pins && (int)(r->used - to) <= 0) blob_go(s, r); }
  }
}

// ---------- the files (io held) ----------
static void seg_path(const LvShelf *s, unsigned no, char *out, size_t cap) { snprintf(out, cap, "%s/%08x.lvs", s->dir, no); }
static void seg_shut(LvShelf *s, unsigned no) { for (int k = 0; k < OPEN; k++) if (s->open[k].f.f && s->open[k].no == no) lv_close(&s->open[k].f); }
static LvFile *seg_open(LvShelf *s, unsigned no) {
  static const LvFile none;
  int to = 0;
  for (int k = 0; k < OPEN; k++) {
    if (s->open[k].f.f && s->open[k].no == no) { s->open[k].used = ++s->turn; return &s->open[k].f; }
    if (!s->open[k].f.f) { if (s->open[to].f.f) to = k; } else if (s->open[to].f.f && s->open[k].used < s->open[to].used) to = k;
  }
  if (s->open[to].f.f) lv_close(&s->open[to].f);
  s->open[to].f = none;
  char p[340]; seg_path(s, no, p, sizeof p);
  if (lv_open_direct(&s->open[to].f, p, s->has_key ? s->key : NULL) != 0) { s->open[to].f.f = NULL; return NULL; }
  if (s->has_key && !s->open[to].f.enc) { lv_close(&s->open[to].f); s->open[to].f.f = NULL; return NULL; } // (in the clear: nothing of ours)
  s->open[to].no = no; s->open[to].used = ++s->turn;
  return &s->open[to].f;
}
static void seg_gone(LvShelf *s, unsigned no) { // (io and mx held: a batch, and all that's in no other place)
  char p[340]; seg_path(s, no, p, sizeof p);
  for (int k = s->n - 1; k >= 0; k--) if (s->r[k].seg == (int)no) rec_go(s, k);
  const int at = seg_at(s, no);
  if (at >= 0) memmove(&s->s[at], &s->s[at + 1], (size_t)(--s->ns - at) * sizeof *s->s);
  seg_shut(s, no);
  remove(p);
}
// (what's in one, as its head or the list says: `e`, m of them. 0: no memory, or it can't be)
static int seg_known(LvShelf *s, unsigned no, int64_t bytes, const uint8_t *e, uint32_t m) {
  if (s->ns == s->scap) { const int c = s->scap ? s->scap * 2 : 32; Seg *g = realloc(s->s, (size_t)c * sizeof *g); if (!g) return 0; s->s = g; s->scap = c; }
  s->s[s->ns++] = (Seg){no, bytes, 0};
  for (uint32_t k = 0; k < m; k++, e += ENTRY) {
    const LvShelfKey key = {(uint64_t)get32(e + 4) << 32 | get32(e), get32(e + 8)};
    const uint32_t off = get32(e + 12), len = get32(e + 16);
    if (!len || len > MOST_ONE || (int64_t)off + len > bytes) continue;
    Rec *r = rec_new(s, key);
    if (!r) return 0;
    r->seg = (int)no; r->off = off; r->len = len; r->check = get32(e + 20);
    s->s[s->ns - 1].live++;
  }
  return 1;
}
static int seg_read(LvShelf *s, unsigned no) { // (its own head says what's in it: one the list doesn't know)
  uint8_t h[HEAD];
  LvFile *f = seg_open(s, no);
  if (!f || lv_read_at(f, 0, h, HEAD) != HEAD || memcmp(h, "LVSH", 4) || get32(h + 4) != 1) return 0;
  const uint32_t m = get32(h + 8);
  if (m > 65536 || (uint64_t)m * ENTRY + HEAD > f->len) return 0;
  uint8_t *e = malloc((size_t)m * ENTRY + 1);
  const int ok = e && lv_read_at(f, HEAD, e, (size_t)m * ENTRY) == (size_t)m * ENTRY && seg_known(s, no, (int64_t)f->len, e, m);
  free(e);
  return ok;
}
static void list_path(const LvShelf *s, char *out, size_t cap) { snprintf(out, cap, "%s/list.lvs", s->dir); }
static void list_write(LvShelf *s) { // (wr held)
  pthread_mutex_lock(&s->mx);
  size_t n = HEAD + (size_t)s->ns * 12 + (size_t)s->n * ENTRY;
  uint8_t *b = malloc(n), *p = b;
  if (b) {
    memcpy(p, "LVSL", 4); put32(p + 4, 1); put32(p + 8, (uint32_t)s->ns); p += HEAD;
    for (int g = 0; g < s->ns; g++) {
      uint8_t *h = p; uint32_t m = 0;
      p += 12;
      for (int k = 0; k < s->n; k++) if (s->r[k].seg == (int)s->s[g].no) { put_entry(p, s->r[k].k, s->r[k].off, s->r[k].len, s->r[k].check); p += ENTRY; m++; }
      put32(h, s->s[g].no); put32(h + 4, (uint32_t)s->s[g].bytes); put32(h + 8, m);
    }
  }
  pthread_mutex_unlock(&s->mx);
  char path[340]; list_path(s, path, sizeof path);
  if (!b || lv_write_all(path, s->has_key ? s->key : NULL, b, (size_t)(p - b)) != 0) remove(path); // (none: the batches' own heads say)
  free(b);
}
static int by_no(const void *a, const void *b) { const unsigned x = *(const unsigned *)a, y = *(const unsigned *)b; return (x > y) - (x < y); }
static void trim(LvShelf *s) { // (io and mx held)
  int64_t all = 0;
  for (int k = 0; k < s->ns; k++) all += s->s[k].bytes;
  while (s->ns > 1 && all > s->most) { all -= s->s[0].bytes; seg_gone(s, s->s[0].no); }
  for (int k = s->ns - 1; k >= 0; k--) if (s->s[k].live <= 0) seg_gone(s, s->s[k].no);
}

LvShelf *lv_shelf_open(const char *dir, const uint8_t *key, int64_t most, size_t room) {
  LvShelf *s = calloc(1, sizeof *s);
  if (!s) return NULL;
  snprintf(s->dir, sizeof s->dir, "%s", dir);
  if (key) { memcpy(s->key, key, 32); s->has_key = 1; }
  s->most = most; s->room = room; s->next = 1;
  pthread_mutex_init(&s->mx, NULL); pthread_mutex_init(&s->io, NULL); pthread_mutex_init(&s->wr, NULL); pthread_cond_init(&s->cv, NULL);
  mkdir(dir, 0777);
  // (what's there: the batches, and nothing else stays)
  unsigned *no = NULL; int n = 0, cap = 0, was = 0;
  DIR *d = opendir(dir);
  for (struct dirent *e; d && (e = readdir(d)); ) {
    unsigned v; int l = 0;
    if (e->d_name[0] == '.') continue;
    if (sscanf(e->d_name, "%8x.lvs%n", &v, &l) == 1 && l == 12 && !e->d_name[12] && v && v < 0x7FFFFFFFu) {
      if (n == cap) { cap = cap ? cap * 2 : 64; unsigned *g = realloc(no, (size_t)cap * sizeof *g); if (!g) { cap = n; continue; } no = g; }
      no[n++] = v;
    } else if (strcmp(e->d_name, "list.lvs")) { char p[640]; snprintf(p, sizeof p, "%s/%.255s", dir, e->d_name); remove(p); } // (one cut short)
  }
  if (d) closedir(d);
  if (n) qsort(no, (size_t)n, sizeof *no, by_no);
  char path[340]; list_path(s, path, sizeof path);
  size_t ln = 0;
  if (key && n) { // (a list in the clear: the vault has had a password since. None of it stays)
    LvFile f;
    const int r = lv_open_direct(&f, path, key), clear = r == 0 && !f.enc;
    if (r == 0) lv_close(&f);
    if (clear) { for (int k = 0; k < n; k++) seg_gone(s, no[k]); remove(path); n = 0; }
  }
  uint8_t *l = n ? lv_read_all(path, s->has_key ? s->key : NULL, &ln) : NULL;
  const int good = l && ln >= HEAD && !memcmp(l, "LVSL", 4) && get32(l + 4) == 1;
  for (int k = 0; k < n; k++) {
    // (as the list has it, else as its own head does: one written after the list was, or with the list lost)
    int is = 0;
    if (good) {
      size_t at = HEAD;
      for (uint32_t g = get32(l + 8); g && at + 12 <= ln; g--) {
        const uint32_t m = get32(l + at + 8);
        if ((uint64_t)at + 12 + (uint64_t)m * ENTRY > ln) break;
        if (get32(l + at) == no[k]) { is = seg_known(s, no[k], (int64_t)get32(l + at + 4), l + at + 12, m); break; }
        at += 12 + (size_t)m * ENTRY;
      }
    }
    if (!is) { is = seg_read(s, no[k]); was |= is; }
    if (!is) seg_gone(s, no[k]);
    if (no[k] >= s->next) s->next = no[k] + 1;
  }
  free(l); free(no);
  const int ns = s->ns;
  trim(s);
  if (was || ns != s->ns) list_write(s);
  return s;
}
void lv_shelf_close(LvShelf *s) {
  if (!s) return;
  for (int k = 0; k < OPEN; k++) if (s->open[k].f.f) lv_close(&s->open[k].f);
  for (int k = 0; k < s->n; k++) free(s->r[k].mem);
  free(s->r); free(s->at); free(s->s);
  pthread_mutex_destroy(&s->mx); pthread_mutex_destroy(&s->io); pthread_mutex_destroy(&s->wr); pthread_cond_destroy(&s->cv);
  memset(s->key, 0, sizeof s->key);
  free(s);
}

int lv_shelf_has(LvShelf *s, LvShelfKey k) {
  pthread_mutex_lock(&s->mx);
  const int at = find(s, k), r = at < 0 ? LV_SHELF_NO : s->r[at].mem ? LV_SHELF_HERE : LV_SHELF_CARD;
  pthread_mutex_unlock(&s->mx);
  return r;
}
typedef struct { LvShelfKey k; int seg; uint32_t off, len, check; } Want;
static int by_place(const void *a, const void *b) { const Want *x = a, *y = b; return x->seg != y->seg ? (x->seg > y->seg) - (x->seg < y->seg) : (x->off > y->off) - (x->off < y->off); }
static void bring(LvShelf *s, Want *w, int n) { // (some that lie together, and are marked as on their way)
  const uint32_t from = w[0].off, len = w[n - 1].off + w[n - 1].len - from;
  uint8_t *b = malloc(len);
  pthread_mutex_lock(&s->io);
  LvFile *f = b ? seg_open(s, (unsigned)w[0].seg) : NULL;
  size_t got = f ? lv_read_at(f, from, b, len) : 0;
  if (b && got < len) { seg_shut(s, (unsigned)w[0].seg); f = seg_open(s, (unsigned)w[0].seg); if (f) got = lv_read_at(f, from, b, len); } // (what was open before the Vita slept may not be any more)
  s->reads++;
  pthread_mutex_unlock(&s->io);
  for (int k = 0; k < n; k++) {
    const uint8_t *at = b + (w[k].off - from);
    const int whole = b && (size_t)(w[k].off - from) + w[k].len <= got, ok = whole && check_of(at, w[k].len) == w[k].check;
    Blob *o = ok ? malloc(sizeof *o + w[k].len) : NULL;
    if (o) { o->pins = o->gone = 0; o->n = w[k].len; memcpy(o->b, at, w[k].len); }
    pthread_mutex_lock(&s->mx);
    const int i = find(s, w[k].k);
    Rec *r = i >= 0 ? &s->r[i] : NULL;
    if (r) r->coming = 0;
    if (r && r->check == w[k].check && r->len == w[k].len) { // (it may have been put anew meanwhile, or moved to another batch)
      if (o && !r->mem) { r->mem = o; r->used = ++s->tick; s->mem += o->n; o = NULL; }
      else if (b && !ok && !r->mem && r->seg == w[k].seg && r->off == w[k].off) rec_go(s, i); // (it doesn't read as it was written)
    }
    pthread_cond_broadcast(&s->cv);
    pthread_mutex_unlock(&s->mx);
    free(o);
  }
  free(b);
}
void lv_shelf_bring(LvShelf *s, const LvShelfKey *k, int n, const volatile int *stop) {
  Want w[96];
  while (n > 0) {
    const int m = n < 96 ? n : 96;
    int nw = 0;
    pthread_mutex_lock(&s->mx);
    for (int i = 0; i < m; i++) {
      const int at = find(s, k[i]);
      Rec *r = at >= 0 ? &s->r[at] : NULL;
      if (!r || r->mem || r->coming) { if (r) r->used = ++s->tick; continue; }
      r->coming = 1;
      w[nw++] = (Want){r->k, r->seg, r->off, r->len, r->check};
    }
    pthread_mutex_unlock(&s->mx);
    if (nw) qsort(w, (size_t)nw, sizeof *w, by_place);
    for (int i = 0; i < nw; ) {
      int j = i + 1;
      while (j < nw && w[j].seg == w[i].seg && w[j].off - (w[j - 1].off + w[j - 1].len) <= GAP && w[j].off + w[j].len - w[i].off <= READ) j++;
      if (stop && *stop) { // (left: they're not on their way any more)
        pthread_mutex_lock(&s->mx);
        for (int q = i; q < nw; q++) { const int at = find(s, w[q].k); if (at >= 0) s->r[at].coming = 0; }
        pthread_cond_broadcast(&s->cv);
        pthread_mutex_unlock(&s->mx);
        return;
      }
      bring(s, w + i, j - i);
      i = j;
    }
    k += m; n -= m;
  }
  pthread_mutex_lock(&s->mx); shed(s); pthread_mutex_unlock(&s->mx);
}
const uint8_t *lv_shelf_get(LvShelf *s, LvShelfKey k, size_t *n, void **hold) {
  Blob *b = NULL;
  *hold = NULL; *n = 0;
  for (int go = 0; go < 3; go++) { // (it can be let go of again before it's looked at, with next to no room)
    pthread_mutex_lock(&s->mx);
    int at = find(s, k);
    while (at >= 0 && !s->r[at].mem && s->r[at].coming) { pthread_cond_wait(&s->cv, &s->mx); at = find(s, k); }
    if (at >= 0 && s->r[at].mem) { b = s->r[at].mem; b->pins++; s->r[at].used = ++s->tick; }
    pthread_mutex_unlock(&s->mx);
    if (b) { *hold = b; *n = b->n; return b->b; }
    if (at < 0) return NULL;
    lv_shelf_bring(s, &k, 1, NULL);
  }
  return NULL;
}
void lv_shelf_done(LvShelf *s, void *hold) {
  Blob *b = hold;
  if (!b) return;
  pthread_mutex_lock(&s->mx);
  const int go = --b->pins == 0 && b->gone;
  pthread_mutex_unlock(&s->mx);
  if (go) free(b);
}
int lv_shelf_put(LvShelf *s, LvShelfKey k, const void *b, size_t n) {
  if (!n || n > MOST_ONE) return -1;
  Blob *o = malloc(sizeof *o + n);
  if (!o) return -1;
  o->pins = o->gone = 0; o->n = n; memcpy(o->b, b, n);
  const uint32_t check = check_of(o->b, n);
  pthread_mutex_lock(&s->mx);
  Rec *r = rec_new(s, k);
  if (r) { r->mem = o; r->len = (uint32_t)n; r->check = check; r->off = 0; r->used = ++s->tick; s->mem += n; s->waits += n; pthread_cond_broadcast(&s->cv); }
  pthread_mutex_unlock(&s->mx);
  if (!r) free(o);
  return r ? 0 : -1;
}
void lv_shelf_drop(LvShelf *s, LvShelfKey k) {
  pthread_mutex_lock(&s->mx);
  const int at = find(s, k);
  if (at >= 0) rec_go(s, at);
  pthread_cond_broadcast(&s->cv);
  pthread_mutex_unlock(&s->mx);
}
size_t lv_shelf_waiting(LvShelf *s) { pthread_mutex_lock(&s->mx); const size_t n = s->waits; pthread_mutex_unlock(&s->mx); return n; }

typedef struct { LvShelfKey k; uint32_t off, len, check, was; Blob *mem; } Put; // (off: where it goes; was: where it is in the last batch, mem NULL)
int lv_shelf_flush(LvShelf *s) {
  pthread_mutex_lock(&s->wr);
  pthread_mutex_lock(&s->mx);
  if (!s->waits) { pthread_mutex_unlock(&s->mx); pthread_mutex_unlock(&s->wr); return 0; }
  // (the last batch, if it's a small one, goes into the new one: a few cards at a time would make many files)
  const int merge = s->ns && s->s[s->ns - 1].bytes < SMALL ? (int)s->s[s->ns - 1].no : -1;
  const uint32_t old = merge >= 0 ? (uint32_t)s->s[s->ns - 1].bytes : 0;
  int n = 0; size_t bytes = 0;
  Put *w = malloc((size_t)s->n * sizeof *w);
  if (w) for (int go = 0; go < 2; go++) for (int k = 0; k < s->n; k++) { // (the new ones, then those of the last batch)
    Rec *r = &s->r[k];
    if (go ? merge < 0 || r->seg != merge : r->seg >= 0 || !r->mem || bytes + r->len > BATCH) continue;
    w[n++] = (Put){r->k, 0, r->len, r->check, r->off, go ? NULL : r->mem};
    if (!go) r->mem->pins++;
    bytes += r->len;
  }
  const unsigned no = s->next++;
  int ok = w && n > 0;
  if (ok && s->ns == s->scap) { const int c = s->scap ? s->scap * 2 : 32; Seg *g = realloc(s->s, (size_t)c * sizeof *g); if (g) { s->s = g; s->scap = c; } else ok = 0; }
  pthread_mutex_unlock(&s->mx);
  // (put together and written without the lock: whoever wants one of them has it meanwhile, those on the card too. No batch goes but by who has wr)
  uint8_t *was = ok && merge >= 0 ? malloc(old) : NULL;
  if (was) {
    pthread_mutex_lock(&s->io);
    LvFile *f = seg_open(s, (unsigned)merge);
    const int all = f && lv_read_at(f, 0, was, old) == old;
    pthread_mutex_unlock(&s->io);
    if (!all) { free(was); was = NULL; }
  }
  const size_t head = HEAD + (size_t)n * ENTRY;
  uint8_t *b = ok ? malloc(head + bytes) : NULL;
  size_t at = head; int m = 0;
  for (int k = 0; b && k < n; k++) {
    Put *q = &w[k];
    if (q->mem) memcpy(b + at, q->mem->b, q->len);
    else if (!was || (uint64_t)q->was + q->len > old || check_of(was + q->was, q->len) != q->check) continue; // (one of the last batch that doesn't read: left out)
    else memcpy(b + at, was + q->was, q->len);
    q->off = (uint32_t)at;
    put_entry(b + HEAD + (size_t)m++ * ENTRY, q->k, q->off, q->len, q->check);
    at += q->len;
  }
  free(was);
  ok = b && m > 0;
  char p[340]; seg_path(s, no, p, sizeof p);
  if (ok) {
    memset(b + HEAD + (size_t)m * ENTRY, 0, (size_t)(n - m) * ENTRY); // (some left out: the rest stays where it was)
    memcpy(b, "LVSH", 4); put32(b + 4, 1); put32(b + 8, (uint32_t)m);
    ok = lv_write_all(p, s->has_key ? s->key : NULL, b, at) == 0;
    if (!ok) { // (its folder may have been emptied, and gone; the one all of them are in, too)
      char in[sizeof s->dir];
      snprintf(in, sizeof in, "%s", s->dir);
      char *cut = strrchr(in, '/');
      if (cut) { *cut = 0; mkdir(in, 0777); }
      mkdir(s->dir, 0777);
      ok = lv_write_all(p, s->has_key ? s->key : NULL, b, at) == 0;
    }
    if (!ok) remove(p);
  }
  free(b);
  pthread_mutex_lock(&s->io);
  pthread_mutex_lock(&s->mx);
  if (ok) s->s[s->ns++] = (Seg){no, (int64_t)at, 0};
  for (int k = 0; w && k < n; k++) {
    Put *q = &w[k];
    const int i = find(s, q->k);
    Rec *r = i >= 0 ? &s->r[i] : NULL;
    if (r && (q->mem ? r->mem != q->mem || r->seg >= 0 : r->seg != merge || r->off != q->was)) r = NULL; // (let go of, or another one's been put there since)
    if (q->mem && --q->mem->pins == 0 && q->mem->gone) free(q->mem);
    if (!r) continue;
    if (ok && q->off) {
      rec_off(s, r);
      if (r->seg < 0) s->waits -= r->mem->n;
      r->seg = (int)no; r->off = q->off; s->s[s->ns - 1].live++;
    } else if (!ok && q->mem) rec_go(s, i); // (a full card, no memory: they're let go, or they'd pile up)
  }
  free(w);
  if (ok) { if (merge >= 0) seg_gone(s, (unsigned)merge); trim(s); shed(s); }
  pthread_mutex_unlock(&s->mx);
  pthread_mutex_unlock(&s->io);
  if (ok) list_write(s);
  pthread_mutex_unlock(&s->wr);
  return ok ? 1 : -1;
}
void lv_shelf_empty(LvShelf *s) {
  pthread_mutex_lock(&s->wr); pthread_mutex_lock(&s->io); pthread_mutex_lock(&s->mx);
  while (s->ns) seg_gone(s, s->s[s->ns - 1].no);
  while (s->n) rec_go(s, s->n - 1);
  char p[340]; list_path(s, p, sizeof p); remove(p);
  pthread_cond_broadcast(&s->cv);
  pthread_mutex_unlock(&s->mx); pthread_mutex_unlock(&s->io); pthread_mutex_unlock(&s->wr);
}
void lv_shelf_room(LvShelf *s, size_t room) { pthread_mutex_lock(&s->mx); s->room = room; shed(s); pthread_mutex_unlock(&s->mx); }
void lv_shelf_told(LvShelf *s, int *n, int64_t *card, size_t *memory, unsigned *reads) {
  pthread_mutex_lock(&s->mx);
  *n = s->n; *memory = s->mem; *reads = s->reads; *card = 0;
  for (int k = 0; k < s->ns; k++) *card += s->s[k].bytes;
  pthread_mutex_unlock(&s->mx);
}
