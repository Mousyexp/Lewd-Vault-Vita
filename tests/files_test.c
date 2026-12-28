// The list of open files, with eight threads at it: a list like the C library's (nothing locked, the moment between "it's
// free" and "it's taken" made long), and src/core/files.c in front of it. Without it two threads get the same file; with it, never.
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
void *__real___sfp(void *r);
void *__wrap___sfp(void *r);
void __wrap___sfp_lock_acquire(void);
void __wrap___sfp_lock_release(void);

typedef struct Slot { int flags, whose; } Slot;
typedef struct Glue { struct Glue *next; Slot s[4]; } Glue;
static Glue first; static int glues = 1;
#define GET(x) __atomic_load_n(&(x), __ATOMIC_RELAXED)
#define PUT(x, v) __atomic_store_n(&(x), v, __ATOMIC_RELAXED)
void *__real___sfp(void *r) {
  (void)r;
  for (Glue *g = &first;; g = GET(g->next)) {
    for (int k = 0; k < 4; k++) if (!GET(g->s[k].flags)) { for (int y = 0; y < 3; y++) sched_yield(); PUT(g->s[k].flags, 1); return &g->s[k]; }
    if (!GET(g->next)) { Glue *n = calloc(1, sizeof *n); if (!n) abort(); PUT(g->next, n); glues++; } // (more of them, as the library does)
  }
}
static int locked, twice, start;
static void *open_close(void *arg) {
  const int me = (int)(long)arg + 1;
  while (!__atomic_load_n(&start, __ATOMIC_ACQUIRE)) sched_yield();
  for (int k = 0; k < 4000; k++) {
    Slot *s = locked ? __wrap___sfp(NULL) : __real___sfp(NULL);
    PUT(s->whose, me);
    sched_yield();
    if (GET(s->whose) != me) __atomic_add_fetch(&twice, 1, __ATOMIC_RELAXED);
    if (locked) __wrap___sfp_lock_acquire();
    PUT(s->flags, 0);
    if (locked) __wrap___sfp_lock_release();
  }
  return NULL;
}
static int run(int with) {
  pthread_t t[8];
  locked = with; twice = 0; __atomic_store_n(&start, 0, __ATOMIC_RELEASE);
  for (long k = 0; k < 8; k++) if (pthread_create(&t[k], NULL, open_close, (void *)k)) abort();
  __atomic_store_n(&start, 1, __ATOMIC_RELEASE);
  for (int k = 0; k < 8; k++) pthread_join(t[k], NULL);
  return twice;
}
int main(void) {
  int bad = 0;
  if (!run(0)) { printf("FAIL: without the lock nobody got another's file: this test shows nothing\n"); bad++; }
  for (Glue *g = first.next, *n; g; g = n) { n = g->next; free(g); }
  first = (Glue){0}; glues = 1;
  const int n = run(1);
  if (n) { printf("FAIL: with the lock %d times\n", n); bad++; }
  if (glues > 2) { printf("FAIL: eight threads, one file each: %d lots of four made\n", glues); bad++; }
  for (Glue *g = first.next, *m; g; g = m) { m = g->next; free(g); }
  printf(bad ? "files: %d failed\n" : "files: all passed\n", bad);
  return bad != 0;
}
