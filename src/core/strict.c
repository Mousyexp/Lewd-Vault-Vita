// The strict test kit (LV_STRICT): what the compiler was told to look at (an address that isn't aligned, or outside its array; a
// null one) is written into the log, once for each place in the code, and the app goes on: the emulator reads and writes there
// all the same, a real Vita may stop at it. These are the functions the checks call (as GCC's own library has them).
#ifdef LV_STRICT
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define PLAIN __attribute__((no_sanitize_undefined, used))
void lv_log_line(const char *b, int n);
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
#else
typedef int lv_strict_none; // (a file with nothing in it isn't C)
#endif
