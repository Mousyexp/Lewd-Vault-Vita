// The Library's kept copies (src/core/shelf.c): what's put there comes back as it was, from memory, from the card, after a
// restart, with the list lost, from a damaged file (or not at all: never as something else); nothing of an Untraceable vault's
// is in the clear, and what is there in the clear goes; the oldest go when there's too much; a screenful is one or two reads;
// several threads at once; and memory or the card failing at every place there is (tests/scarce.h).
#undef malloc
#undef calloc
#undef realloc
#undef strdup
#undef fopen
#undef fread
#undef fwrite
#undef fflush
#undef fclose
#undef rename
#undef remove
#undef mkdir
#undef rmdir
#undef truncate
#undef stat
#undef opendir
#undef readdir
#include "../src/core/shelf.h"
#include "../src/core/lvcrypt.h"
#include <pthread.h>
#include <stdarg.h>

static int bad;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); bad = 1; } } while (0)

// ---- what fails ----
static struct { int on, how; long at, n; int gone; } F; // (how: 0 one call, 1 all for memory from there on, 2 all to the card)
static _Thread_local FILE *dev;
static int fails(int card) {
  if (!F.on || (F.how == 1 && card) || (F.how == 2 && !card)) return 0;
  if (__atomic_add_fetch(&F.n, 1, __ATOMIC_RELAXED) == F.at) { F.gone = F.how != 0; return 1; }
  return F.gone;
}
void *s_malloc(size_t n) { return fails(0) ? NULL : malloc(n); }
void *s_calloc(size_t a, size_t b) { return fails(0) ? NULL : calloc(a, b); }
void *s_realloc(void *p, size_t n) { return fails(0) ? NULL : realloc(p, n); }
char *s_strdup(const char *s) { return fails(0) ? NULL : strdup(s); }
FILE *s_fopen(const char *path, const char *mode) { if (!strncmp(path, "/dev/", 5)) return dev = fopen(path, mode); return fails(1) ? NULL : fopen(path, mode); }
size_t s_fread(void *b, size_t size, size_t n, FILE *f) { return f != dev && fails(1) ? fread(b, size, n / 2, f) : fread(b, size, n, f); }
size_t s_fwrite(const void *b, size_t size, size_t n, FILE *f) { return fails(1) ? fwrite(b, size, n / 2, f) : fwrite(b, size, n, f); }
int s_fflush(FILE *f) { return fails(1) ? EOF : fflush(f); }
int s_fclose(FILE *f) { const int no = f != dev && fails(1); return fclose(f) || no ? EOF : 0; }
int s_rename(const char *a, const char *b) { return fails(1) ? -1 : rename(a, b); }
int s_remove(const char *p) { return fails(1) ? -1 : remove(p); }
int s_mkdir(const char *p, mode_t m) { return fails(1) ? -1 : mkdir(p, m); }
int s_rmdir(const char *p) { return rmdir(p); }
int s_truncate(const char *p, off_t n) { return truncate(p, n); }
int s_stat(const char *p, struct stat *st) { return stat(p, st); }
DIR *s_opendir(const char *p) { return fails(1) ? NULL : opendir(p); }
struct dirent *s_readdir(DIR *d) { return readdir(d); }

// ---- copies made up: what one holds is told by its name alone ----
static size_t size_of(uint64_t name, uint32_t kind) { return 200 + (size_t)((name * 2654435761u ^ kind * 40503u) % 60000); }
static uint8_t byte_of(uint64_t name, uint32_t kind, size_t k) { return (uint8_t)((name + kind) * 31 + k * (1 + name % 7) + (k >> 8)); }
static uint8_t *made(uint64_t name, uint32_t kind, size_t *n) { *n = size_of(name, kind); uint8_t *b = malloc(*n); for (size_t k = 0; k < *n; k++) b[k] = byte_of(name, kind, k); return b; }
static int put(LvShelf *s, uint64_t name, uint32_t kind) { size_t n; uint8_t *b = made(name, kind, &n); const int r = lv_shelf_put(s, (LvShelfKey){name, kind}, b, n); free(b); return r; }
static int is(LvShelf *s, uint64_t name, uint32_t kind) { // (1 there and right, 0 not there, -1 something else)
  size_t n; void *h; const uint8_t *b = lv_shelf_get(s, (LvShelfKey){name, kind}, &n, &h);
  if (!b) return 0;
  int ok = n == size_of(name, kind);
  for (size_t k = 0; ok && k < n; k++) ok = b[k] == byte_of(name, kind, k);
  lv_shelf_done(s, h);
  return ok ? 1 : -1;
}
static char dir[300];
static int files(int64_t *bytes) { int n = 0; *bytes = 0; DIR *d = opendir(dir); struct stat st; for (struct dirent *e; d && (e = readdir(d)); ) { char p[600]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); if (e->d_name[0] != '.' && !stat(p, &st)) { n++; *bytes += st.st_size; } } if (d) closedir(d); return n; }
static void empty(void) { DIR *d = opendir(dir); for (struct dirent *e; d && (e = readdir(d)); ) if (e->d_name[0] != '.') { char p[600]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); remove(p); } if (d) closedir(d); rmdir(dir); }
static int has_text(const uint8_t *t, size_t n) { // (whether those bytes stand in any of the files)
  int yes = 0; DIR *d = opendir(dir);
  for (struct dirent *e; d && (e = readdir(d)); ) { char p[600]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); size_t l; if (e->d_name[0] == '.') continue; FILE *f = fopen(p, "rb"); if (!f) continue; fseek(f, 0, SEEK_END); l = (size_t)ftell(f); rewind(f); uint8_t *b = malloc(l + 1); l = fread(b, 1, l, f); fclose(f); yes |= l >= n && memmem(b, l, t, n) != NULL; free(b); }
  if (d) closedir(d);
  return yes;
}
static void flush_all(LvShelf *s) { while (lv_shelf_flush(s) > 0) { } }

static LvShelf *busy; static volatile int stop_all, wrong;
static void *reader(void *arg) {
  unsigned r = (unsigned)(uintptr_t)arg * 7919u + 1;
  for (int k = 0; k < 1500 && !stop_all; k++) {
    r = r * 1664525u + 1013904223u;
    const uint64_t name = 1 + (r >> 8) % 300;
    if ((r >> 28) < 3) { LvShelfKey w[24]; for (int j = 0; j < 24; j++) w[j] = (LvShelfKey){name + (unsigned)j, 5}; lv_shelf_bring(busy, w, 24, (r >> 27 & 1) ? &stop_all : NULL); }
    else if ((r >> 28) == 3) put(busy, name, 5);
    else if ((r >> 28) == 4) lv_shelf_drop(busy, (LvShelfKey){name, 5});
    else if ((r >> 28) == 5) { if (lv_shelf_waiting(busy) > 400000) lv_shelf_flush(busy); }
    else if (is(busy, name, 5) < 0) wrong++;
  }
  return NULL;
}

int main(void) {
  char base[200]; snprintf(base, sizeof base, "%s/lv-shelf-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
  if (!mkdtemp(base)) return 1;
  snprintf(dir, sizeof dir, "%s/a", base);
  uint8_t key[32]; for (int k = 0; k < 32; k++) key[k] = (uint8_t)(k * 9 + 1);
  int n; int64_t card; size_t mem; unsigned reads;
  for (int keyed = 0; keyed < 2; keyed++) {
    const uint8_t *kp = keyed ? key : NULL;
    LvShelf *s = lv_shelf_open(dir, kp, 64 << 20, 8 << 20);
    CHECK(s && lv_shelf_has(s, (LvShelfKey){1, 5}) == LV_SHELF_NO && is(s, 1, 5) == 0 && lv_shelf_flush(s) == 0, "an empty one");
    for (uint64_t k = 1; k <= 200; k++) put(s, k, 5);
    CHECK(lv_shelf_waiting(s) > 1000000 && lv_shelf_has(s, (LvShelfKey){7, 5}) == LV_SHELF_HERE && is(s, 7, 5) == 1 && is(s, 7, 6) == 0, "before it's written");
    flush_all(s);
    CHECK(!lv_shelf_waiting(s), "still waiting: %zu", lv_shelf_waiting(s));
    lv_shelf_room(s, 0);
    lv_shelf_told(s, &n, &card, &mem, &reads);
    CHECK(n == 200 && !mem && card > 1000000, "%d, %lld on the card, %zu in memory", n, (long long)card, mem);
    CHECK(lv_shelf_has(s, (LvShelfKey){7, 5}) == LV_SHELF_CARD, "not on the card");
    lv_shelf_room(s, 8 << 20);
    // a screenful, made together: one or two reads, not one each
    LvShelfKey w[14]; for (int k = 0; k < 14; k++) w[k] = (LvShelfKey){(uint64_t)(31 + k), 5};
    const unsigned was = reads; lv_shelf_bring(s, w, 14, NULL); lv_shelf_told(s, &n, &card, &mem, &reads);
    CHECK(reads - was <= 3, "%u reads for a screen", reads - was);
    for (int k = 0; k < 14; k++) CHECK(lv_shelf_has(s, w[k]) == LV_SHELF_HERE, "%d isn't here", k);
    lv_shelf_told(s, &n, &card, &mem, &reads);
    { const unsigned r0 = reads; for (int k = 0; k < 14; k++) is(s, w[k].name, 5); lv_shelf_told(s, &n, &card, &mem, &reads); CHECK(reads == r0, "read again"); }
    for (uint64_t k = 1; k <= 200; k++) CHECK(is(s, k, 5) == 1, "%d wrong", (int)k);
    // put anew, let go of; what's looked at meanwhile stays as it was
    { size_t hn; void *h; const uint8_t *b = lv_shelf_get(s, (LvShelfKey){9, 5}, &hn, &h); uint8_t other[300]; memset(other, 3, sizeof other); lv_shelf_put(s, (LvShelfKey){9, 5}, other, sizeof other); lv_shelf_room(s, 0); CHECK(b && hn == size_of(9, 5) && b[hn - 1] == byte_of(9, 5, hn - 1), "gone while it's looked at"); lv_shelf_done(s, h); lv_shelf_room(s, 8 << 20);
      b = lv_shelf_get(s, (LvShelfKey){9, 5}, &hn, &h); CHECK(b && hn == 300 && b[299] == 3, "the new one"); lv_shelf_done(s, h); put(s, 9, 5); }
    lv_shelf_drop(s, (LvShelfKey){12, 5}); CHECK(is(s, 12, 5) == 0, "dropped, and there");
    // a few at a time: not a file each time
    for (uint64_t k = 300; k < 320; k++) { put(s, k, 5); CHECK(lv_shelf_flush(s) == 1, "not written"); }
    int64_t b0; const int nf = files(&b0); CHECK(nf <= 8, "%d files", nf);
    CHECK(lv_shelf_put(s, (LvShelfKey){1, 1}, key, 0) == -1 && lv_shelf_put(s, (LvShelfKey){1, 1}, key, (size_t)3 << 20) == -1, "nothing, or far too much, taken");
    lv_shelf_close(s);
    // after a restart: all there, from the list (the one dropped may be back if that's lost: it's a right copy still); with the list lost, from the batches' own heads
    for (int lost = 0; lost < 3; lost++) {
      char p[400]; snprintf(p, sizeof p, "%s/list.lvs", dir);
      if (lost == 1) remove(p);
      if (lost == 2) { FILE *f = fopen(p, "r+b"); CHECK(f != NULL, "no list"); if (f) { fseek(f, 40, SEEK_SET); fputs("spoilt", f); fclose(f); } }
      s = lv_shelf_open(dir, kp, 64 << 20, 8 << 20);
      int right = 0, odd = 0; for (uint64_t k = 1; k <= 200; k++) { const int r = is(s, k, 5); right += r == 1; odd += r < 0; }
      for (uint64_t k = 300; k < 320; k++) right += is(s, k, 5) == 1;
      CHECK(!odd && (right == 219 || (lost && right == 220) || (lost == 2 && right > 100)), "restart %d: %d right, %d wrong", lost, right, odd);
      lv_shelf_close(s);
      if (lost == 2) { remove(p); }
    }
    // a file with bytes of it changed, and one cut short: what they spoil isn't there, nothing comes back as something else
    s = lv_shelf_open(dir, kp, 64 << 20, 8 << 20);
    { DIR *d = opendir(dir); int k = 0; for (struct dirent *e; (e = readdir(d)); ) { char p[600]; struct stat st; if (e->d_name[0] == '.' || !strcmp(e->d_name, "list.lvs")) continue; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); stat(p, &st); if (k++ & 1) { if (truncate(p, st.st_size * 2 / 3)) { } } else { FILE *f = fopen(p, "r+b"); for (int j = 0; j < 20; j++) { fseek(f, (long)(st.st_size / 21 * (j + 1)), SEEK_SET); fputc(j * 37 + 5, f); } fclose(f); } } closedir(d); }
    { int right = 0, odd = 0; for (uint64_t k = 1; k <= 200; k++) { const int r = is(s, k, 5); right += r == 1; odd += r < 0; } CHECK(!odd && right > 60 && right < 219, "damaged: %d right, %d wrong", right, odd); }
    lv_shelf_close(s);
    if (keyed) { // nothing of it in the clear, and nobody without the key has any of it
      size_t l; uint8_t *b = made(33, 5, &l); CHECK(!has_text(b + 50, 24) && !has_text((const uint8_t *)"LVSH", 4), "in the clear"); free(b);
      s = lv_shelf_open(dir, NULL, 64 << 20, 8 << 20); CHECK(is(s, 33, 5) == 0, "read without the key"); lv_shelf_close(s);
    } else { size_t l; uint8_t *b = made(33, 5, &l); (void)l; free(b); }
    s = lv_shelf_open(dir, kp, 64 << 20, 8 << 20); put(s, 1, 5); put(s, 2, 5); lv_shelf_flush(s); put(s, 3, 5); lv_shelf_empty(s);
    { int64_t b; const int f = files(&b); CHECK(!f && !is(s, 1, 5) && !is(s, 3, 5) && !lv_shelf_waiting(s), "emptied: %d files", f); put(s, 4, 5); lv_shelf_flush(s); CHECK(is(s, 4, 5) == 1, "after it was emptied"); }
    // (the cache cleared: its folder's gone, and the one it was in; what comes after is kept all the same)
    lv_shelf_empty(s); empty(); rmdir(dir); CHECK(rmdir(base) == 0, "the folder isn't empty"); put(s, 5, 5); CHECK(lv_shelf_flush(s) == 1, "not kept once the folders were gone");
    lv_shelf_close(s);
    s = lv_shelf_open(dir, kp, 64 << 20, 8 << 20); CHECK(is(s, 5, 5) == 1, "not there the next time"); lv_shelf_close(s);
    empty();
  }
  // a shelf in the clear, of a vault that has a key since: gone, all of it
  { LvShelf *s = lv_shelf_open(dir, NULL, 64 << 20, 8 << 20); for (uint64_t k = 1; k < 40; k++) put(s, k, 5); flush_all(s); lv_shelf_close(s);
    size_t l; uint8_t *b = made(33, 5, &l); CHECK(has_text(b + 50, 24), "(it was there)");
    s = lv_shelf_open(dir, key, 64 << 20, 8 << 20); CHECK(is(s, 33, 5) == 0 && !has_text(b + 50, 24), "still in the clear"); lv_shelf_close(s); free(b); empty(); }
  // too much of it: the oldest go, and it stays under its share; in memory too
  { LvShelf *s = lv_shelf_open(dir, NULL, 12 << 20, 2 << 20); int64_t b;
    for (uint64_t k = 1; k <= 1500; k++) { put(s, k, 5); if (lv_shelf_waiting(s) > (3u << 20)) lv_shelf_flush(s); }
    flush_all(s); files(&b);
    CHECK(b <= (13 << 20) && is(s, 1500, 5) == 1 && is(s, 1, 5) == 0, "%lld bytes", (long long)b);
    for (uint64_t k = 1200; k <= 1500; k++) is(s, k, 5);
    lv_shelf_told(s, &n, &card, &mem, &reads); CHECK(mem <= (2u << 20) + 80000 && card <= (12 << 20), "%zu in memory, %lld on the card", mem, (long long)card);
    lv_shelf_close(s); s = lv_shelf_open(dir, NULL, 5 << 20, 2 << 20); lv_shelf_told(s, &n, &card, &mem, &reads); CHECK(card <= (5 << 20) && is(s, 1500, 5) == 1, "%lld kept of 5 MB", (long long)card); lv_shelf_close(s); empty(); }
  // several at once
  { busy = lv_shelf_open(dir, key, 32 << 20, 1 << 20); for (uint64_t k = 1; k <= 330; k++) put(busy, k, 5); flush_all(busy);
    pthread_t t[6]; for (int k = 0; k < 6; k++) pthread_create(&t[k], NULL, reader, (void *)(uintptr_t)(k + 1));
    for (int k = 0; k < 6; k++) pthread_join(t[k], NULL);
    CHECK(!wrong, "%d wrong", wrong); lv_shelf_close(busy); empty(); }
  // memory or the card failing at every place: never something else in place of one, and what was written before is there afterwards
#ifndef __SANITIZE_THREAD__ // (one thread, and far too slow there)
  { long places = 0;
    for (int how = 0; how < 3; how++) for (long at = 1; at < 4000; at += how ? 3 : 1) {
      F.on = 0; empty();
      LvShelf *s = lv_shelf_open(dir, key, 64 << 20, 300000); for (uint64_t k = 1; k <= 12; k++) put(s, k, 5); flush_all(s); lv_shelf_close(s);
      F = (typeof(F)){1, how, at, 0, 0};
      int odd = 0;
      s = lv_shelf_open(dir, key, 64 << 20, 300000);
      if (s) {
        LvShelfKey w[12]; for (int k = 0; k < 12; k++) w[k] = (LvShelfKey){(uint64_t)k + 1, 5};
        lv_shelf_bring(s, w, 12, NULL);
        for (uint64_t k = 1; k <= 12; k++) odd += is(s, k, 5) < 0;
        for (uint64_t k = 20; k <= 26; k++) put(s, k, 5);
        lv_shelf_flush(s); lv_shelf_room(s, 0);
        for (uint64_t k = 1; k <= 26; k++) odd += is(s, k, 5) < 0;
        lv_shelf_close(s);
      }
      const int over = F.n < F.at; F.on = 0;
      s = lv_shelf_open(dir, key, 64 << 20, 300000);
      for (uint64_t k = 1; k <= 26; k++) odd += is(s, k, 5) < 0;
      put(s, 40, 5); CHECK(lv_shelf_flush(s) == 1 && is(s, 40, 5) == 1, "%d %ld: not to be used any more", how, at);
      CHECK(!odd, "%d %ld: %d wrong", how, at, odd);
      lv_shelf_close(s); places++;
      if (over) break;
    }
    CHECK(places > 60, "%ld places", places); }
#endif
  empty(); rmdir(base);
  printf(bad ? "shelf: FAILED\n" : "shelf: all passed\n");
  return bad;
}
