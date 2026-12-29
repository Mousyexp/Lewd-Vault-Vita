// The strict test kit (LV_STRICT): what the compiler was told to look at (an address that isn't aligned, or outside its array; a
// null one) is written into the log, once for each place in the code, and the app goes on: the emulator reads and writes there
// all the same, a real Vita may stop at it. These are the functions the checks call (as GCC's own library has them).
#ifdef LV_STRICT
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define PLAIN __attribute__((no_sanitize_undefined, used))
void lv_log_line(const char *b, int n);
extern int sceKernelDelayThread(unsigned us);
typedef struct { const char *file; uint32_t line, col; } Loc;
enum { SEEN = 1024 };
static uint32_t seen[SEEN];
PLAIN static void said(const Loc *l, const char *what, unsigned a, unsigned b) {
  uint32_t key = (l->line << 9) ^ l->col;
  for (const char *c = l->file; c && *c; c++) key = key * 31 + (unsigned char)*c;
  if (!key) key = 1;
  for (unsigned k = 0; k < SEEN; k++) {
    uint32_t *const s = &seen[(key + k) % SEEN], none = 0;
    if (__atomic_load_n(s, __ATOMIC_RELAXED) == key) return;
    if (__atomic_compare_exchange_n(s, &none, key, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) break;
    if (none == key || k == SEEN - 1) return;
  }
  char m[200];
  const int n = snprintf(m, sizeof m, "strict: %.90s:%u:%u: %s (%x, %x)\n", l->file ? l->file : "?", (unsigned)l->line, (unsigned)l->col, what, a, b);
  lv_log_line(m, n < (int)sizeof m ? n : (int)sizeof m - 1);
}
typedef struct { Loc at; const void *type; unsigned char align, kind; } Mismatch;
PLAIN void __ubsan_handle_type_mismatch_v1(Mismatch *d, uintptr_t p) {
  said(&d->at, !p ? "a null address" : d->align < 16 && p & ((1u << d->align) - 1) ? "an address that isn't aligned" : "not enough room there", (unsigned)p, 1u << (d->align & 15));
}
PLAIN void __ubsan_handle_out_of_bounds(Loc *d, uintptr_t index) { said(d, "outside its array", (unsigned)index, 0); }
PLAIN void __ubsan_handle_divrem_overflow(Loc *d, uintptr_t a, uintptr_t b) { said(d, "divided by nothing", (unsigned)a, (unsigned)b); }
PLAIN void __ubsan_handle_vla_bound_not_positive(Loc *d, uintptr_t n) { said(d, "an array of no size", (unsigned)n, 0); }
PLAIN void __ubsan_handle_builtin_unreachable(Loc *d) { said(d, "where it never should be", 0, 0); }

// ---- what the GPU's given (the linker sends these calls here: CMakeLists.txt, --wrap). The emulator draws from memory that has been
// given back, or never was the GPU's; a Vita stops. So it's written down: a texture or corners that aren't in memory the GPU has now;
// memory taken from it while a picture that uses it may still be drawn; and a texture it wouldn't take ----
// (declared as the words they're given in: the SDK's own headers aren't needed for that)
enum { MAPS = 512, FRAMES = 2 }; // (so many frames may still be drawing)
typedef struct { uintptr_t at; uint32_t n, used, seq; int uid; } Map;
static Map maps[MAPS], blocks[MAPS];
static volatile int held;
static uint32_t frames, seq, done; // (frames shown; one more with each texture that's set; and up to which all of it is drawn)
PLAIN static void hold(void) { while (__atomic_exchange_n(&held, 1, __ATOMIC_ACQUIRE)) sceKernelDelayThread(20); }
PLAIN static void let_go(void) { __atomic_store_n(&held, 0, __ATOMIC_RELEASE); }
PLAIN static Map *of(Map *l, uintptr_t p) { for (int k = 0; k < MAPS; k++) if (l[k].n && p >= l[k].at && p - l[k].at < l[k].n) return &l[k]; return NULL; }
PLAIN static void note(Map *l, uintptr_t at, uint32_t n, int uid) { for (int k = 0; k < MAPS; k++) if (!l[k].n) { l[k] = (Map){at, n, 0, 0, uid}; return; } }
PLAIN static void word(const char *what, uint32_t line, unsigned a, unsigned b, void *from) { // (line: told apart by that)
  const Loc l = {"the GPU", line, (uint32_t)(uintptr_t)from & 0xFFFFFFu};
  said(&l, what, a, b);
}
extern int __real_sceGxmMapMemory(void *p, unsigned n, unsigned how), __real_sceGxmUnmapMemory(void *p), __real_sceGxmSetFragmentTexture(void *c, unsigned k, const void *t), __real_sceGxmSetVertexStream(void *c, unsigned k, const void *p), __real_sceKernelFreeMemBlock(int uid);
extern int __real_sceGxmDisplayQueueAddEntry(void *a, void *b, const void *c), __real_sceKernelAllocMemBlock(const char *name, unsigned type, unsigned n, void *o), __real_sceGxmTextureInitLinear(void *t, const void *p, unsigned f, unsigned w, unsigned h, unsigned m);
extern int __real_sceGxmTextureInitLinearStrided(void *t, const void *p, unsigned f, unsigned w, unsigned h, unsigned s), __real_sceGxmTextureInitSwizzled(void *t, const void *p, unsigned f, unsigned w, unsigned h, unsigned m);
extern void __real_sceGxmFinish(void *c);
extern void *sceGxmTextureGetData(const void *t); extern unsigned sceGxmTextureGetWidth(const void *t), sceGxmTextureGetHeight(const void *t), sceGxmTextureGetFormat(const void *t);
extern int sceKernelGetMemBlockBase(int uid, void **p);
static int fails(size_t n, int gpu);
PLAIN int __wrap_sceGxmMapMemory(void *p, unsigned n, unsigned how) {
  const int r = __real_sceGxmMapMemory(p, n, how);
  if (r >= 0) { hold(); note(maps, (uintptr_t)p, n, 0); let_go(); } else word("memory the GPU doesn't take", 1, (unsigned)(uintptr_t)p, (unsigned)r, __builtin_return_address(0));
  return r;
}
PLAIN int __wrap_sceGxmUnmapMemory(void *p) {
  hold();
  Map *m = of(maps, (uintptr_t)p);
  const int known = m != NULL, early = m && m->seq > done && m->seq && frames - m->used < FRAMES; const unsigned ago = m ? frames - m->used : 0;
  if (m) *m = (Map){0};
  let_go();
  if (!known) word("taken from the GPU, which didn't have it", 2, (unsigned)(uintptr_t)p, 0, __builtin_return_address(0));
  if (early) word("taken from the GPU while it may still draw from it", 3, (unsigned)(uintptr_t)p, ago, __builtin_return_address(0));
  return __real_sceGxmUnmapMemory(p);
}
PLAIN int __wrap_sceGxmSetFragmentTexture(void *c, unsigned k, const void *t) {
  const uintptr_t p = (uintptr_t)sceGxmTextureGetData(t); const unsigned w = sceGxmTextureGetWidth(t), h = sceGxmTextureGetHeight(t), f = sceGxmTextureGetFormat(t) >> 24;
  const unsigned each = f == 0x0C ? 32 : f == 0x00 || f == 0x95 ? 8 : f == 0x85 ? 4 : 4; // (bits of a pixel, at least: 8888; 8 bits; UBC1)
  const uint32_t n = (uint32_t)((uint64_t)w * h * each / 8);
  hold();
  Map *m = of(maps, p);
  const int whole = m && p + n <= m->at + m->n;
  if (m) { m->used = frames; m->seq = ++seq; }
  let_go();
  if (!whole) word(m ? "a texture that runs out of its memory" : "a texture in memory the GPU hasn't got", 4 + (m != NULL), w << 16 | h, (unsigned)p, __builtin_return_address(0));
  if (p & 15) word("a texture that doesn't begin on 16 bytes", 6, w << 16 | h, (unsigned)p, __builtin_return_address(0));
  const int r = __real_sceGxmSetFragmentTexture(c, k, t);
  if (r < 0) word("a texture it doesn't take", 7, w << 16 | h, (unsigned)r, __builtin_return_address(0));
  return r;
}
PLAIN int __wrap_sceGxmSetVertexStream(void *c, unsigned k, const void *p) {
  hold();
  Map *m = of(maps, (uintptr_t)p);
  if (m) { m->used = frames; m->seq = ++seq; }
  let_go();
  if (!m) word("corners in memory the GPU hasn't got", 8, (unsigned)(uintptr_t)p, 0, __builtin_return_address(0));
  return __real_sceGxmSetVertexStream(c, k, p);
}
PLAIN void __wrap_sceGxmFinish(void *c) { __real_sceGxmFinish(c); hold(); done = seq; let_go(); }
static void stacks_look(void);
PLAIN int __wrap_sceGxmDisplayQueueAddEntry(void *a, void *b, const void *c) { __atomic_add_fetch(&frames, 1, __ATOMIC_RELAXED); stacks_look(); return __real_sceGxmDisplayQueueAddEntry(a, b, c); }
PLAIN static int taken(int r, int line, unsigned w, unsigned h, void *from) { if (r < 0) word("a texture that can't be", (uint32_t)line, w << 16 | h, (unsigned)r, from); return r; }
PLAIN int __wrap_sceGxmTextureInitLinear(void *t, const void *p, unsigned f, unsigned w, unsigned h, unsigned m) { return taken(__real_sceGxmTextureInitLinear(t, p, f, w, h, m), 9, w, h, __builtin_return_address(0)); }
PLAIN int __wrap_sceGxmTextureInitLinearStrided(void *t, const void *p, unsigned f, unsigned w, unsigned h, unsigned s) {
  if (s & 3) word("a texture whose rows aren't as far apart as they must be", 10, w << 16 | h, s, __builtin_return_address(0));
  return taken(__real_sceGxmTextureInitLinearStrided(t, p, f, w, h, s), 11, w, h, __builtin_return_address(0));
}
PLAIN int __wrap_sceGxmTextureInitSwizzled(void *t, const void *p, unsigned f, unsigned w, unsigned h, unsigned m) { return taken(__real_sceGxmTextureInitSwizzled(t, p, f, w, h, m), 12, w, h, __builtin_return_address(0)); }
PLAIN int __wrap_sceKernelAllocMemBlock(const char *name, unsigned type, unsigned n, void *o) {
  if (fails(n, 1)) return (int)0x80024302;
  const int uid = __real_sceKernelAllocMemBlock(name, type, n, o);
  void *p = NULL;
  if (uid >= 0 && sceKernelGetMemBlockBase(uid, &p) >= 0) { hold(); note(blocks, (uintptr_t)p, n, uid); let_go(); }
  return uid;
}
PLAIN int __wrap_sceKernelFreeMemBlock(int uid) {
  int still = 0; unsigned at = 0;
  hold();
  for (int k = 0; k < MAPS; k++) if (blocks[k].n && blocks[k].uid == uid) {
    at = blocks[k].at;
    for (int j = 0; j < MAPS; j++) still |= maps[j].n && maps[j].at >= blocks[k].at && maps[j].at - blocks[k].at < blocks[k].n;
    blocks[k] = (Map){0};
  }
  let_go();
  if (still) word("memory given back that the GPU still has", 13, at, 0, __builtin_return_address(0));
  return __real_sceKernelFreeMemBlock(uid);
}

// ---- memory that can't be had: with "strict.txt" beside the settings, "SECONDS ONE_IN LEAST", so long after the start one in
// ONE_IN of what's asked for, of LEAST bytes or more, isn't given. Whoever goes on as if it had been is written down above ----
static volatile int short_on; static unsigned short_in, short_least, short_turn, short_no; static uint64_t short_at;
extern uint64_t sceKernelGetProcessTimeWide(void);
static void strict_main_stack(void);
PLAIN void lv_strict_begin(const char *path) {
  FILE *f = fopen(path, "r"); unsigned s = 0;
  if (f && fscanf(f, "%u %u %u", &s, &short_in, &short_least) == 3 && short_in) { short_at = sceKernelGetProcessTimeWide() + s * 1000000ull; short_on = 1; }
  if (f) fclose(f);
  char m[100]; const int n = snprintf(m, sizeof m, "strict: at work%s\n", short_on ? ", and memory will be short" : "");
  lv_log_line(m, n);
  strict_main_stack();
}
PLAIN static int fails(size_t n, int gpu) {
  (void)gpu;
  if (!short_on || n < short_least || sceKernelGetProcessTimeWide() < short_at) return 0;
  const unsigned t = __atomic_add_fetch(&short_turn, 1, __ATOMIC_RELAXED) * 2654435761u;
  if ((t >> 8) % short_in) return 0;
  if (__atomic_add_fetch(&short_no, 1, __ATOMIC_RELAXED) % 64 == 1) { char m[80]; const int l = snprintf(m, sizeof m, "strict: not given so far: %u\n", short_no); lv_log_line(m, l); }
  return 1;
}
// ---- memory after it's been given back, before it's been written, and past its end. A Vita's holds whatever was there; the emulator's
// is often still nothing but zeros, or as it was. So what's asked for comes full of A5 (not from calloc), what's given back is
// filled with DD and kept from being used again for a while (then looked at: somebody still wrote there), what's made larger always
// moves, and behind each piece are bytes nobody may touch, looked at when it's given back ----
extern void *__real_malloc(size_t n), *__real_calloc(size_t a, size_t b), *__real_realloc(void *p, size_t n), *__real_memalign(size_t a, size_t n), __real_free(void *p);
extern size_t malloc_usable_size(void *p);
enum { TAIL = 20, LONG = 256 * 1024, KEPT = 1024, KEPT_BYTES = 6 * 1024 * 1024, KEPT_LONG = 64 * 1024 };
#define TAIL_WORD 0x7A11B0B5u
typedef struct { uint32_t n, from, word; } Tail;
static uint8_t mine[1 << 21]; // (a bit for every 16 bytes of 256 MB: which pieces are from here)
static struct { uint8_t *p; uint32_t n, from; } kept[KEPT];
static unsigned kept_at, kept_n; static uint32_t kept_bytes;
static volatile int kept_held;
PLAIN static int marked(const void *p, int to) { // (what it was; to: 1 and 0 set it)
  const uint32_t k = (uint32_t)((uintptr_t)p >> 4) & ((1u << 24) - 1); const uint8_t b = (uint8_t)(1 << (k & 7));
  return (to ? __atomic_fetch_or(&mine[k >> 3], b, __ATOMIC_RELAXED) : __atomic_fetch_and(&mine[k >> 3], (uint8_t)~b, __ATOMIC_RELAXED)) & b;
}
PLAIN static void *given(uint8_t *p, size_t n, int fresh, void *from) {
  if (!p) return NULL;
  const size_t u = malloc_usable_size(p);
  if (u < n + sizeof(Tail)) return p; // (not as it's thought to be: left alone)
  if (fresh) memset(p, 0xA5, n < LONG ? n : LONG);
  memset(p + n, 0xFD, u - n - sizeof(Tail));
  const Tail t = {(uint32_t)n, (uint32_t)(uintptr_t)from, TAIL_WORD ^ (uint32_t)n};
  memcpy(p + u - sizeof t, &t, sizeof t);
  marked(p, 1);
  return p;
}
PLAIN static void past(const uint8_t *p, size_t u, Tail *t) { // (what's behind it: as it was left?)
  memcpy(t, p + u - sizeof *t, sizeof *t);
  int bad = t->word != (TAIL_WORD ^ t->n) || t->n > u;
  for (size_t k = bad ? u : t->n; k < u - sizeof *t; k++) if (p[k] != 0xFD) { bad = 1; break; }
  if (bad) word("memory written past its end (how long it was, who asked for it)", 20, t->n, t->from, (void *)(uintptr_t)(t->from ^ t->n));
}
PLAIN void __wrap_free(void *q) {
  uint8_t *p = q;
  if (!p) return;
  if (!marked(p, 0)) { __real_free(p); return; } // (one of the C library's own)
  const size_t u = malloc_usable_size(p);
  Tail t;
  past(p, u, &t);
  memset(p, 0xDD, u < LONG ? u : LONG);
  if (u > KEPT_LONG) { __real_free(p); return; }
  uint8_t *out[8]; int n = 0;
  while (__atomic_exchange_n(&kept_held, 1, __ATOMIC_ACQUIRE)) sceKernelDelayThread(20);
  while (n < 8 && kept_n && (kept_n == KEPT || kept_bytes + u > KEPT_BYTES)) {
    const unsigned k = (kept_at + KEPT - kept_n) % KEPT;
    for (uint32_t b = 0; b < kept[k].n; b++) if (kept[k].p[b] != 0xDD) { word("memory written after it was given back (who gave it back, where in it)", 21, kept[k].from, b, (void *)(uintptr_t)kept[k].from); break; }
    out[n++] = kept[k].p; kept_bytes -= kept[k].n; kept_n--;
  }
  if (kept_n < KEPT) { kept[kept_at].p = p; kept[kept_at].n = (uint32_t)u; kept[kept_at].from = (uint32_t)(uintptr_t)__builtin_return_address(0); kept_at = (kept_at + 1) % KEPT; kept_n++; kept_bytes += (uint32_t)u; p = NULL; }
  __atomic_store_n(&kept_held, 0, __ATOMIC_RELEASE);
  while (n) __real_free(out[--n]);
  if (p) __real_free(p);
}
PLAIN void *__wrap_malloc(size_t n) { return fails(n, 0) ? NULL : given(__real_malloc(n + TAIL), n, 1, __builtin_return_address(0)); }
PLAIN void *__wrap_calloc(size_t a, size_t b) {
  if (fails(a * b, 0) || (b && a > 0x7fffffffu / b)) return NULL;
  return given(__real_calloc(1, a * b + TAIL), a * b, 0, __builtin_return_address(0));
}
PLAIN void *__wrap_memalign(size_t a, size_t n) { return fails(n, 0) ? NULL : given(__real_memalign(a, n + TAIL), n, 1, __builtin_return_address(0)); }
PLAIN void *__wrap_realloc(void *q, size_t n) {
  if (!q) return __wrap_malloc(n);
  if (n && fails(n, 0)) return NULL;
  if (!marked(q, 1)) { marked(q, 0); return __real_realloc(q, n); }
  if (!n) { __wrap_free(q); return NULL; }
  Tail t;
  past(q, malloc_usable_size(q), &t);
  uint8_t *p = given(__real_malloc(n + TAIL), n, 1, __builtin_return_address(0));
  if (!p) return NULL;
  memcpy(p, q, n < t.n ? n : t.n);
  __wrap_free(q);
  return p;
}

// ---- a Vita's three cores at work, not a PC's: a lock that's only tried is refused one time in six (the drawing thread goes
// without what's behind it then), and the other threads are held up for a moment before one in twenty of those they take, so
// that things happen in other orders than they usually do ----
extern int sceKernelGetThreadId(void);
extern int __real_pthread_mutex_lock(void *m);
static int main_thread; static uint32_t odd_no;
PLAIN static uint32_t odd(void) { uint32_t x = __atomic_add_fetch(&odd_no, 1, __ATOMIC_RELAXED) * 2654435761u; x ^= x >> 15; return x * 2246822519u >> 8; }
PLAIN int lv_strict_refuse(void) { return main_thread && odd() % 6 == 0; }
PLAIN int __wrap_pthread_mutex_lock(void *m) {
  if (main_thread && sceKernelGetThreadId() != main_thread) { const uint32_t o = odd(); if (o % 20 == 0) sceKernelDelayThread(200 + (o >> 8) % 4000); }
  return __real_pthread_mutex_lock(m);
}

// ---- how much of its stack each thread has used: a Vita stops where one runs out ----
#include <pthread.h>
#include <psp2/kernel/threadmgr.h>
enum { STACKS = 96, FILL = 0x57ACF111 };
typedef struct { uint32_t *base; uint32_t words, said; uintptr_t who; volatile int on; } Stack;
static Stack stacks[STACKS];
PLAIN static Stack *stack_mine(uintptr_t who) {
  SceKernelThreadInfo i;
  memset(&i, 0, sizeof i); i.size = sizeof i;
  uint32_t here = 0;
  if (sceKernelGetThreadInfo(sceKernelGetThreadId(), &i) < 0) return NULL;
  uint32_t *const lo = i.stack, *const to = (uint32_t *)(((uintptr_t)&here - 1024) & ~3u);
  if (!lo || to <= lo || (uintptr_t)&here - (uintptr_t)lo > (uintptr_t)i.stackSize) return NULL;
  for (uint32_t *p = lo; p < to; p++) *p = FILL;
  for (int k = 0; k < STACKS; k++) {
    int none = 0;
    if (stacks[k].on || !__atomic_compare_exchange_n(&stacks[k].on, &none, 2, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) continue;
    stacks[k].base = lo; stacks[k].words = (uint32_t)i.stackSize / 4; stacks[k].said = 45; stacks[k].who = who;
    __atomic_store_n(&stacks[k].on, 1, __ATOMIC_RELEASE);
    return &stacks[k];
  }
  return NULL;
}
PLAIN static void stack_look(Stack *s) {
  uint32_t k = 0;
  while (k < s->words && s->base[k] == FILL) k++;
  const uint32_t part = (s->words - k) * 100 / (s->words ? s->words : 1);
  if (part < s->said + 5) return;
  s->said = part;
  char m[120];
  const int n = snprintf(m, sizeof m, "strict: the thread %x has used %u of its stack's %u KB (%u %%)\n", (unsigned)s->who, (unsigned)((s->words - k) / 256), (unsigned)(s->words / 256), (unsigned)part);
  lv_log_line(m, n);
}
PLAIN static void stacks_look(void) { // (one a frame; one that's ending waits until it's been looked at)
  static int at;
  Stack *s = &stacks[at = (at + 1) % STACKS];
  int one = 1;
  if (!__atomic_compare_exchange_n(&s->on, &one, 3, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;
  stack_look(s);
  __atomic_store_n(&s->on, 1, __ATOMIC_RELEASE);
}
PLAIN static void strict_main_stack(void) { main_thread = sceKernelGetThreadId(); stack_mine(1); }
typedef struct { void *(*what)(void *); void *arg; } Begin;
PLAIN static void *begun(void *u) {
  const Begin b = *(Begin *)u;
  __real_free(u);
  Stack *s = stack_mine((uintptr_t)b.what);
  void *const r = b.what(b.arg);
  if (s) {
    for (;;) { int one = 1; if (__atomic_compare_exchange_n(&s->on, &one, 3, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) break; sceKernelDelayThread(50); }
    stack_look(s);
    __atomic_store_n(&s->on, 0, __ATOMIC_RELEASE);
  }
  return r;
}
extern int __real_pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*what)(void *), void *arg);
PLAIN int lv_strict_create(pthread_t *t, const pthread_attr_t *a, void *(*what)(void *), void *arg) { // (threads.c's: every thread goes through there already)
  Begin *b = __real_malloc(sizeof *b);
  if (!b) return __real_pthread_create(t, a, what, arg);
  *b = (Begin){what, arg};
  const int r = __real_pthread_create(t, a, begun, b);
  if (r) __real_free(b);
  return r;
}
#else
typedef int lv_strict_none; // (a file with nothing in it isn't C)
#endif
