// The Library's cards decoded before they're wanted (src/app/ahead.c, as it is in the app): the nearest first and each once,
// however many threads; as much memory as they may have and no more, the furthest let go of for a nearer one and never the
// other way; what the page showed first there again when the vault's next opened; and one vault left for another, or for
// itself, at any moment: everything written, nothing of the one in the other, nobody left waiting.
#include <dirent.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "../src/core/shelf.h"
#include "../src/core/lvcrypt.h"
#include "../src/core/card.h"
static int bad;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); bad = 1; } } while (0)
// ---- what of the app it stands on ----
#define flag_set(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELEASE)
#define flag_get(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
typedef struct { uint8_t *rgba; int w, h; } LvPixels;
typedef struct stat SceIoStat;
static volatile unsigned frame_no; static volatile int is_lean, no_heap, video;
static int lean(void) { return is_lean; }
static int heap_room(size_t n) { (void)n; return !no_heap; }
static int lv_video_any(void) { return video; }
static uint64_t sceKernelGetProcessTimeWide(void) { struct timeval t; gettimeofday(&t, NULL); return (uint64_t)t.tv_sec * 1000000 + (uint64_t)t.tv_usec; }
static int sceIoGetstat(const char *p, SceIoStat *s) { return stat(p, s); }
static int sceIoMkdir(const char *p, int m) { return mkdir(p, (mode_t)m); }
enum { HELPER_KB = 128 }; // (aside.c's)
static int aside(void *(*f)(void *), void *arg, int kb) { (void)kb; pthread_t t; return pthread_create(&t, NULL, f, arg) == 0 && pthread_detach(t) == 0; }
#define DATA "lwdata"
#include "../src/app/ahead.c"

static Want want_of(int k, int w, int h) { return (Want){k, 0, 1, (short)w, (short)h, {1000u + (uint64_t)k, (uint32_t)h << 16}}; }
static LvPixels px_of(const Want *w) { LvPixels p = {malloc((size_t)w->w * w->h * 4), w->w, w->h}; memset(p.rgba, (int)w->k.name & 255, 64); return p; }
static void list(int from, int n, int w, int h) { pthread_mutex_lock(&mx); for (int k = 0; k < n; k++) fars[k] = want_of(from + k, w, h); nfar = n; far_at = far_none = 0; far_turn++; pthread_mutex_unlock(&mx); }
static int took[4096]; static volatile int over; static pthread_mutex_t tk = PTHREAD_MUTEX_INITIALIZER;
static void *decoder(void *arg) { // (as pictures.c's do)
  const int me = (int)(intptr_t)arg;
  while (!flag_get(over)) {
    Want w;
    pthread_mutex_lock(&mx);
    doing[me] = (LvShelfKey){0, 0};
    const unsigned turn = far_turn;
    const int is = far_on() ? far_next(&w) : 0;
    if (is > 0) doing[me] = w.k;
    pthread_mutex_unlock(&mx);
    if (is == 0) usleep(100);
    if (is <= 0) continue;
    pthread_mutex_lock(&tk); took[w.item]++; pthread_mutex_unlock(&tk);
    LvPixels p = px_of(&w);
    pthread_mutex_lock(&mx); near_put(&w, &p, 0, turn); pthread_mutex_unlock(&mx);
  }
  return NULL;
}
enum { HANDED = 60000 };
static void *hander(void *arg) { // (as pictures.c's threads hand theirs over: a place looked for first, then a while at it)
  static int next; (void)arg;
  for (;;) {
    pthread_mutex_lock(&mx);
    const int go = ndone < DONE_GO, item = go && next < HANDED ? next++ : -1, none = next >= HANDED;
    pthread_mutex_unlock(&mx);
    if (item < 0) { if (none) return NULL; usleep(1); continue; }
    for (volatile int w = 0; w < item % 7 * 300; w++) {}
    pthread_mutex_lock(&mx); done_put((Done){.item = item, .vgen = ~item}); pthread_mutex_unlock(&mx);
  }
}
static void settle(void) { for (int k = 0, still = 0; k < 4000 && still < 20; k++) { usleep(500); pthread_mutex_lock(&mx); int busy = far_on(); for (int d = 0; d < 4; d++) busy |= doing[d].name != 0; pthread_mutex_unlock(&mx); still = busy ? 0 : still + 1; } }
static int has(int k, int h) { Want w = want_of(k, 1, h); pthread_mutex_lock(&mx); const int r = near_at(w.k, h) >= 0; pthread_mutex_unlock(&mx); return r; }
static size_t held(void) { size_t n = 0; pthread_mutex_lock(&mx); for (int k = 0; k < nnear; k++) n += (size_t)nears[k].px.w * nears[k].px.h * 4; const size_t said = near_bytes; pthread_mutex_unlock(&mx); return n == said ? n : (size_t)-1; }

static volatile int stop_users; static volatile long uses, foreign;
static void *user(void *arg) { // (one that decodes, while vaults come and go)
  unsigned r = (unsigned)(uintptr_t)arg * 77u + 5;
  while (!flag_get(stop_users)) {
    LvShelf *s = shelf_take();
    if (!s) { usleep(200); continue; }
    r = r * 1664525u + 1013904223u;
    const uint64_t name = 1 + (r >> 9) % 40;
    size_t n; void *h; const uint8_t *b = lv_shelf_get(s, (LvShelfKey){name, 7}, &n, &h);
    if (b) { for (size_t k = 1; k < n; k++) if (b[k] != b[0]) { __atomic_add_fetch(&foreign, 1, __ATOMIC_RELAXED); break; } if (n != 3000 + name) foreign++; }
    lv_shelf_done(s, h);
    __atomic_add_fetch(&uses, 1, __ATOMIC_RELAXED);
    shelf_give(s);
  }
  return NULL;
}

int main(void) {
  (void)makes;
  char base[200]; snprintf(base, sizeof base, "%s/lv-ahead-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
  if (!mkdtemp(base) || chdir(base) != 0) return 1;
  mkdir(DATA, 0777);
  pthread_t t[3];
  for (int k = 0; k < 3; k++) pthread_create(&t[k], NULL, decoder, (void *)(intptr_t)k);
  // each of a list once, all of them there
  list(0, 100, 200, 200); settle();
  { int all = 0, twice = 0; for (int k = 0; k < 100; k++) { all += has(k, 200); twice += took[k] > 1; } CHECK(all == 100 && !twice, "%d there, %d made twice", all, twice); }
  CHECK(held() == 100u * 160000, "%zu held", held());
  // the page moved on: only what's new is made; what's there stays
  memset(took, 0, sizeof took); list(50, 100, 200, 200); settle();
  { int again = 0, all = 0; for (int k = 50; k < 100; k++) again += took[k]; for (int k = 50; k < 150; k++) all += has(k, 200); CHECK(!again && all == 100, "%d made again, %d there", again, all); }
  // more of them than there's memory for: the nearest are there, it stays under its share, and those not wanted any more went first
  list(1000, FAR, 600, 280); settle();
  { const size_t one = 600u * 280 * 4, most = NEAR_BYTES / one; int run = 0; while (run < FAR && has(1000 + run, 280)) run++;
    CHECK(held() <= NEAR_BYTES && run >= (int)most - 1, "%zu held, the first %d of them there, room for %zu", held(), run, most); CHECK(!has(60, 200), "one of before is still there"); }
  // a nearer one takes the place of one no list has any more, never of one of this list
  { int before = 0; for (int k = 0; k < FAR; k++) before += has(1000 + k, 280); memset(took, 0, sizeof took); list(1010, FAR, 600, 280); settle(); int all = 0; while (all < FAR && has(1010 + all, 280)) all++; CHECK(all >= before - 1 && held() <= NEAR_BYTES, "%d of %d", all, before); int made_ = 0; for (int k = 0; k < 4096; k++) made_ += took[k]; CHECK(made_ <= 14, "%d made for ten new ones", made_); }
  // memory short: none kept, none made
  is_lean = 1; memset(took, 0, sizeof took); list(2000, 20, 300, 200); settle(); { int all = 0; for (int k = 0; k < 20; k++) all += has(2000 + k, 200); CHECK(!all, "%d made with memory short", all); } is_lean = 0;
  usleep(250000); no_heap = 1; usleep(250000); list(2100, 20, 300, 200); settle(); { int all = 0; for (int k = 0; k < 20; k++) all += has(2100 + k, 200); CHECK(!all, "%d made with the heap full", all); } no_heap = 0; usleep(250000);
  pthread_mutex_lock(&mx); near_free(); pthread_mutex_unlock(&mx); CHECK(!held() && !nnear, "not given back");
  // with a video on nothing's gone on with
  flag_set(far_go, 0); list(3000, 20, 300, 200); usleep(20000); CHECK(!has(3000, 200), "made behind a video"); flag_set(far_go, 1); settle(); CHECK(has(3019, 200), "not gone on with after it");
  flag_set(over, 1); for (int k = 0; k < 3; k++) pthread_join(t[k], NULL);

  // those decoded, handed over: three threads at it, and a drawing thread that never has the time for all it takes
  {
    pthread_t p[WORKERS]; static unsigned char met[HANDED];
    for (int k = 0; k < WORKERS; k++) pthread_create(&p[k], NULL, hander, NULL);
    long came = 0, twice = 0, most = 0, refused = 0;
    const uint64_t t0 = sceKernelGetProcessTimeWide();
    while (came < HANDED && sceKernelGetProcessTimeWide() - t0 < 20000000) {
      Done got[DONE_TAKE];
      pthread_mutex_lock(&mx);
      const int n = ndone < DONE_TAKE ? ndone : DONE_TAKE;
      if (ndone > most) most = ndone;
      done_take(got, n);
      pthread_mutex_unlock(&mx);
      if (!n) continue;
      for (volatile int w = 0; w < (came & 1023 ? 2000 : 200000); w++) {} // (they go on meanwhile)
      if (got[0].item < 0 || got[0].item >= HANDED || got[0].vgen != ~got[0].item || met[got[0].item]++) twice++;
      came++;
      pthread_mutex_lock(&mx);
      if (n > 1 && !done_back(got + 1, n - 1)) refused += n - 1;
      if (ndone > most) most = ndone;
      pthread_mutex_unlock(&mx);
    }
    for (int k = 0; k < WORKERS; k++) pthread_join(p[k], NULL);
    CHECK(came == HANDED && !twice && !refused && !ndone && most <= DONE_MOST, "%ld of %d handed over, %ld wrong, %ld refused, %ld at once", came, HANDED, twice, refused, most);
    CHECK(most > DONE_MOST - WORKERS - DONE_TAKE, "never near full (%ld): nothing's shown", most);
  }

  // what the page showed first: there the next time, whoever's vault it is only
  uint8_t key[32]; for (int k = 0; k < 32; k++) key[k] = (uint8_t)(k + 3);
  shelf_open("ux0:one", key);
  { LvShelf *s = shelf_take(); CHECK(s && !nfar, "the first time"); uint8_t b[5000]; for (uint64_t k = 1; k <= 40; k++) { memset(b, (int)k, sizeof b); lv_shelf_put(s, (LvShelfKey){k, 7}, b, 3000 + (size_t)k); } shelf_give(s); }
  pthread_mutex_lock(&mx); first_n = 6; for (int k = 0; k < 6; k++) first_is[k] = (FirstCard){(uint64_t)k + 1, k == 5 ? KIND_MOVES(200, 160) : 7, (uint16_t)(k == 5 ? 0 : 210), (uint16_t)(k == 5 ? 0 : 230)}; first_new = 1; pthread_mutex_unlock(&mx);
  shelf_shut();
  shelf_open("ux0:two", NULL);
  { LvShelf *s = shelf_take(); CHECK(s && !nfar && !first_n && lv_shelf_has(s, (LvShelfKey){3, 7}) == LV_SHELF_NO, "one vault's in another"); shelf_give(s); }
  shelf_shut();
  shelf_open("ux0:one", key);
  { LvShelf *s = shelf_take(); int here = 0; for (uint64_t k = 1; k <= 5; k++) here += lv_shelf_has(s, (LvShelfKey){k, 7}) == LV_SHELF_HERE;
    CHECK(s && nfar == 5 && first_n == 6 && fars[2].k.name == 3 && fars[2].w == 210 && fars[2].h == 230 && fars[2].item == -1 && here == 5, "%d to decode, %d noted, %d in memory", nfar, first_n, here); shelf_give(s); }
  // vaults left and opened while others are at it
  for (int k = 0; k < 3; k++) pthread_create(&t[k], NULL, user, (void *)(intptr_t)(k + 1));
  const uint64_t t0 = sceKernelGetProcessTimeWide();
  for (int k = 0; k < 60; k++) { shelf_shut(); usleep((unsigned)(k * 37 % 900)); if (k & 1) shelf_open("ux0:one", key); else shelf_open("ux0:two", NULL); usleep((unsigned)(k * 91 % 1500)); }
  const double each = (double)(sceKernelGetProcessTimeWide() - t0) / 60000;
  flag_set(stop_users, 1); for (int k = 0; k < 3; k++) pthread_join(t[k], NULL);
  CHECK(!foreign && uses > 100 && each < 100, "%ld wrong of %ld, %.1f ms each", foreign, uses, each);
  shelf_shut(); shelf_open("ux0:one", key);
  { LvShelf *s = shelf_take(); int all = 0; for (uint64_t k = 1; k <= 40; k++) all += lv_shelf_has(s, (LvShelfKey){k, 7}) != LV_SHELF_NO; CHECK(all == 40, "%d of 40 still there", all); shelf_give(s); }
  shelf_shut(); { int there = 1; for (int k = 0; k < 1000 && there; k++) { usleep(1000); pthread_mutex_lock(&sfmx); there = shelf != NULL; pthread_mutex_unlock(&sfmx); } CHECK(!there, "not left"); }
  if (chdir("/") == 0) { char c[260]; snprintf(c, sizeof c, "rm -rf '%s'", base); if (system(c)) {} }
  printf(bad ? "ahead: FAILED\n" : "ahead: all passed\n");
  return bad;
}
