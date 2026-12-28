// The Library's cards before they're wanted.
// (part of main.c's one translation unit: #included there, in order; see main.c)
// A card was read and decoded when it was wanted, or a screen before, one after the other, each from a file of its own: some
// 20 ms, and a screen has fourteen. Now:
//   - their copies lie together on the memory card, a screen's in a read or two (core/shelf.h), and in memory after that;
//   - several threads decode them (pictures.c: worker());
//   - with nothing else to do they go on: the screens before and after the one shown are decoded ahead, some fourteen in all,
//     into memory that's spare (nears), so that a page moved, flung even, finds its cards there and only copies them;
//   - what the Library shows first is noted as it's shown. The next time the vault's opened it's decoded meanwhile, and is
//     there with the page;
//   - and with all that done, the copies still missing are made, a card at a time.
// None of it is another picture than before: the copies are the ones there were, decoded as they were.
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER; // (what's asked of the threads that decode, and what they hand back: here, and in pictures.c)
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static unsigned long fnv(const char *s) {
  unsigned long h = 2166136261u;
  while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; }
  return h;
}
#define SHELF_DIR DATA "/shelf"
enum { SHELF_MOST = 384 << 20, SHELF_ROOM = 20 << 20, NEAR_PICS = 288, NEAR_BYTES = 36 << 20, NEAR_LEAVE = 40 << 20, FAR = 176, FIRST_N = 56 };
// (which of a card's copies: made to a height, h << 16, a video's with its width too; its thumbnail as it is in the vault,
//  one that's no bigger than its cards; what the page shows first; the first moment of what moves on it: loops.c)
#define KIND_RAW 0x80000001u
#define KIND_FIRST 0x80000002u
#define KIND_MOVES(cw, ch) (0xC0000000u | (uint32_t)(cw) << 12 | (uint32_t)(ch))

// ---------- the shelf of the vault that's open ----------
static volatile int cards_old = 1; // (there may be copies as they were before, each in a file: put on the shelf as they're met)
static LvShelf *shelf; static int shelf_users, shelf_leave; // (sfmx)
static pthread_mutex_t sfmx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t sfcv = PTHREAD_COND_INITIALIZER;
static LvShelf *shelf_take(void) { // (not for the drawing thread. NULL: there's none)
  pthread_mutex_lock(&sfmx);
  LvShelf *s = shelf_leave ? NULL : shelf;
  if (s) shelf_users++;
  pthread_mutex_unlock(&sfmx);
  return s;
}
static void shelf_give(LvShelf *s) {
  if (!s) return;
  pthread_mutex_lock(&sfmx);
  if (!--shelf_users && shelf_leave) pthread_cond_broadcast(&sfcv);
  pthread_mutex_unlock(&sfmx);
}
static void shelf_wait(int ms) { // (sfmx held)
  struct timespec until;
  clock_gettime(CLOCK_REALTIME, &until);
  until.tv_nsec += (long)(ms % 1000) * 1000000L; until.tv_sec += ms / 1000 + until.tv_nsec / 1000000000L; until.tv_nsec %= 1000000000L;
  pthread_cond_timedwait(&sfcv, &sfmx, &until);
}
// What the page shows first, as the drawing thread noted it (mx), and what's written of that
typedef struct { uint64_t name; uint32_t kind; uint16_t w, h; } FirstCard;
static FirstCard first_is[FIRST_N]; static int first_n, first_new;
static void first_keep(LvShelf *s) {
  FirstCard f[FIRST_N]; int n = 0;
  pthread_mutex_lock(&mx);
  if (first_new) { n = first_n; memcpy(f, first_is, (size_t)n * sizeof *f); first_new = 0; }
  pthread_mutex_unlock(&mx);
  if (n) lv_shelf_put(s, (LvShelfKey){1, KIND_FIRST}, f, (size_t)n * sizeof *f);
}
static volatile unsigned lib_busy_at; // (when the Library last wanted anything, or moved)
static void *shelf_main(void *arg) {
  (void)arg;
  for (;;) {
    pthread_mutex_lock(&sfmx);
    if (!shelf || !shelf_leave) shelf_wait(shelf ? 500 : 5000);
    while (shelf && shelf_leave && shelf_users) pthread_cond_wait(&sfcv, &sfmx);
    LvShelf *s = shelf; const int leave = s && shelf_leave;
    if (s && !leave) shelf_users++;
    pthread_mutex_unlock(&sfmx);
    if (!s) continue;
    // (written when the page is still and no video has the card; soon if there's much of it)
    const size_t waits = lv_shelf_waiting(s);
    const unsigned still = frame_no - lib_busy_at;
    if (leave || (!lv_video_any() && (still > 240 || (waits > (6u << 20) && still > 30)))) {
      first_keep(s);
      if (leave || lv_shelf_waiting(s)) for (int k = 0; k < 8 && lv_shelf_flush(s) > 0 && (leave || frame_no - lib_busy_at > 30); k++) {}
    }
    if (!leave) { lv_shelf_room(s, lean() || !heap_room(NEAR_LEAVE) ? 3u << 20 : SHELF_ROOM); shelf_give(s); continue; }
    lv_shelf_close(s);
    pthread_mutex_lock(&sfmx);
    shelf = NULL; shelf_leave = 0;
    pthread_cond_broadcast(&sfcv);
    pthread_mutex_unlock(&sfmx);
  }
  return NULL;
}
static void shelf_shut(void) { // (the vault's closed: what's not written yet is, and its key forgotten. Nobody waits for it but who opens the next)
  pthread_mutex_lock(&sfmx);
  if (shelf) { shelf_leave = 1; pthread_cond_broadcast(&sfcv); }
  pthread_mutex_unlock(&sfmx);
}

// ---------- those decoded, on their way to the drawing thread ----------
// (mx for all of it. A thread starts on one only with fewer than DONE_GO there; what the drawing thread has no time left for
//  goes back to the front; and each thread can be at one still, which has its place whatever has come meanwhile. With no
//  places for those, a card's number was written over what lies behind the list: a crash, now and then, as a vault opened)
enum { WORKERS = 3, DONE_GO = 13, DONE_TAKE = 6, DONE_MOST = 24 }; // (WORKERS: pictures.c's threads, the last only decodes ahead)
typedef struct { int item, big, gen, vgen; LvPixels px; int ah, coarse; } Done; // (ah: the height it was asked for at; coarse: tray.c)
static Done done[DONE_MOST];
static volatile int ndone; // (looked at without the lock: none, nothing to take)
static void done_put(Done d) { if (ndone < DONE_MOST) done[ndone++] = d; else free(d.px.rgba); }
static void done_take(Done *got, int n) { // (the first n)
  memcpy(got, done, (size_t)n * sizeof *got);
  memmove(done, done + n, (size_t)(ndone - n) * sizeof *done);
  ndone -= n;
}
static int done_back(const Done *got, int n) { // (0: no room but for those the threads are at)
  if (ndone + n > DONE_MOST - WORKERS) return 0;
  memmove(done + n, done, (size_t)ndone * sizeof *done);
  memcpy(done, got, (size_t)n * sizeof *got);
  ndone += n;
  return 1;
}

// ---------- pictures decoded ahead ----------
// (mx for all of it. name, kind: of its copy; w x h: the size it was made to. In turn: how many a list of those wanted has it as)
typedef struct { int item; unsigned char fine, own; short w, h; LvShelfKey k; } Want; // (item: whose, or -1, known by its copy only; fine: from the picture itself; own: it has one that could be crisper than its thumbnail)
typedef struct { LvShelfKey k; short w, h; unsigned char coarse; LvPixels px; unsigned turn; } Near;
static Near nears[NEAR_PICS]; static int nnear; static size_t near_bytes;
static int near_out; static size_t near_due; // (those being decoded now, and their bytes: their room is theirs already)
static Want fars[FAR]; static int nfar, far_at; static unsigned far_turn; // (what's wanted ahead, the nearest first; how far that's done)
static int far_none; // (there's no room for more of them)
static Want makes[40]; static int nmakes, makes_at; // (those whose copies are made next, for later)
static volatile int far_go = 1; // (the Library's shown, or about to be, and no video's open: near_tick)
static LvShelfKey doing[4];
static int key_is(LvShelfKey a, LvShelfKey b) { return a.name == b.name && a.kind == b.kind; }
static int near_at(LvShelfKey k, int h) { for (int i = 0; i < nnear; i++) if (key_is(nears[i].k, k) && nears[i].h == h) return i; return -1; }
static void near_drop(int i) { near_bytes -= (size_t)nears[i].px.w * nears[i].px.h * 4; free(nears[i].px.rgba); nears[i] = nears[--nnear]; }
static void near_free(void) { // (mx held)
  while (nnear) near_drop(nnear - 1);
  nfar = far_at = far_none = nmakes = makes_at = 0; far_turn++;
}
// (whether the heap has as much to spare besides. Looked at five times a second: adding up what's free in it takes a while)
static int near_heap(void) {
  static uint32_t at; static int ok;
  const uint32_t now = (uint32_t)(sceKernelGetProcessTimeWide() / 1000) | 1;
  if (!at || now - at > 200) { ok = heap_room(NEAR_LEAVE); at = now; }
  return ok;
}
// (room for one more: those no list has had as long, but none this one has. 0: there's none)
static int near_room(size_t need) {
  const size_t most = lean() ? 0 : NEAR_BYTES;
  while (nnear + near_out >= NEAR_PICS || near_bytes + near_due + need > most || !near_heap()) {
    int old = -1;
    for (int i = 0; i < nnear; i++) if (nears[i].turn != far_turn && (old < 0 || (int)(nears[i].turn - nears[old].turn) < 0)) old = i;
    if (old < 0) return 0;
    near_drop(old);
  }
  return 1;
}
static int far_on(void) { return far_at < nfar && !far_none && flag_get(far_go); }
// (the next one to decode ahead: 1. -1: look again, the lock let go of meanwhile; 0: none)
static int far_next(Want *out) {
  for (int step = 0; far_on(); step++) {
    if (step == 24) return -1;
    const Want *f = &fars[far_at++];
    int is = 0;
    for (int d = 0; d < 4; d++) is |= key_is(doing[d], f->k);
    const int at = is ? -1 : near_at(f->k, f->h);
    if (at >= 0) nears[at].turn = far_turn;
    if (is || at >= 0) continue;
    if (!near_room((size_t)f->w * f->h * 4)) { far_none = 1; return 0; }
    near_out++; near_due += (size_t)f->w * f->h * 4;
    *out = *f;
    return 1;
  }
  return 0;
}
// (what far_next gave, decoded, or not: px empty. mx held; px taken)
static void near_put(const Want *f, LvPixels *px, int coarse, unsigned turn) {
  near_out--; near_due -= (size_t)f->w * f->h * 4;
  // (asked for by a list before this one: kept still, if there's room without letting go of anything)
  const size_t n = px->rgba ? (size_t)px->w * px->h * 4 : 0;
  if (!n || near_at(f->k, f->h) >= 0 || !(turn == far_turn ? near_room(n) : nnear + near_out < NEAR_PICS && !lean() && near_bytes + near_due + n <= NEAR_BYTES && near_heap())) free(px->rgba);
  else { nears[nnear++] = (Near){f->k, f->w, f->h, (unsigned char)coarse, *px, turn}; near_bytes += n; }
  px->rgba = NULL;
}

// ---------- the vault about to be opened ----------
// (who reads the vault, before it does: load_main, achievements.c. The shelf of the last one is waited for, if it's still being left)
static void shelf_open(const char *root, const uint8_t *key) {
  static int on;
  char dir[128];
  if (!on) on = aside(shelf_main, NULL, HELPER_KB + 1); // (it never ends: not one of the helpers)
  if (!on) return;
  pthread_mutex_lock(&sfmx);
  while (shelf) { shelf_leave = 1; pthread_cond_broadcast(&sfcv); shelf_wait(200); }
  pthread_mutex_unlock(&sfmx);
  SceIoStat st;
  cards_old = sceIoGetstat(DATA "/cards", &st) >= 0;
  sceIoMkdir(SHELF_DIR, 0777);
  snprintf(dir, sizeof dir, SHELF_DIR "/%08lx", fnv(root));
  LvShelf *s = lv_shelf_open(dir, key, SHELF_MOST, SHELF_ROOM);
  if (!s) return;
  // (what the page showed first the last time: decoded while the vault's read)
  size_t n; void *hold;
  const uint8_t *b = lv_shelf_get(s, (LvShelfKey){1, KIND_FIRST}, &n, &hold);
  FirstCard f[FIRST_N]; LvShelfKey k[FIRST_N];
  int nf = 0;
  if (b && n % sizeof *f == 0 && n <= sizeof f) { nf = (int)(n / sizeof *f); memcpy(f, b, n); }
  lv_shelf_done(s, hold);
  pthread_mutex_lock(&sfmx);
  shelf = s; shelf_leave = 0;
  pthread_mutex_unlock(&sfmx);
  pthread_mutex_lock(&mx);
  near_free();
  first_n = nf; first_new = 0; memcpy(first_is, f, (size_t)nf * sizeof *f);
  for (int i = 0; i < nf; i++) {
    k[i] = (LvShelfKey){f[i].name, f[i].kind};
    if (f[i].kind >> 30 == 3 || f[i].w < 1 || f[i].h < 1 || f[i].w > 1024 || f[i].h > 1024) continue; // (what moves: only read)
    fars[nfar++] = (Want){-1, 0, 1, (short)f[i].w, (short)f[i].h, k[i]};
  }
  if (nfar) pthread_cond_broadcast(&cv);
  pthread_mutex_unlock(&mx);
  if ((s = shelf_take())) { lv_shelf_bring(s, k, nf, NULL); shelf_give(s); }
}
