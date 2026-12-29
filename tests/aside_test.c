// The jobs and threads begun aside (src/app/aside.c): each done once, however many come at a time and however long one
// takes; a page's threads all there, each with its own number, and none to be had said so.
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define LOG(...) do { } while (0)
static void pin_to_core(int core) { (void)core; }
static int lock_now(pthread_mutex_t *m) { return pthread_mutex_trylock(m) == 0; }
static int refuse; // (so many threads can't be made)
static int made_up_create(pthread_t *t, const pthread_attr_t *a, void *(*f)(void *), void *arg) {
  if (refuse > 0) { refuse--; return 11; }
  return pthread_create(t, a, f, arg);
}
#define pthread_create made_up_create
#include "../src/app/aside.c"
#undef pthread_create

static int done, bad;
static void *quick(void *a) { __atomic_add_fetch(&done, (int)(intptr_t)a, __ATOMIC_ACQ_REL); return NULL; }
static void *slow(void *a) { usleep(20000); return quick(a); }
static int seen[8], with_ok;
static void *numbered(void *a) { __atomic_add_fetch(&seen[(intptr_t)a & 7], 1, __ATOMIC_ACQ_REL); return NULL; }
static void *handed(void *a) { if (a == &with_ok) __atomic_add_fetch(&with_ok, 1, __ATOMIC_ACQ_REL); return NULL; }
static int nones;
static void big_none(void *a) { (void)a; __atomic_add_fetch(&nones, 1, __ATOMIC_ACQ_REL); }
static int now(int *v) { return __atomic_load_n(v, __ATOMIC_ACQUIRE); }
static int comes(int *v, int to) { for (int k = 0; k < 2000 && now(v) != to; k++) usleep(1000); usleep(2000); return now(v) == to; }
static void check(int ok, const char *what) { if (!ok) { printf("FAIL: %s\n", what); bad = 1; } }
static int settled(Threads *t) { for (int k = 0; k < 2000 && __atomic_load_n(&t->state, __ATOMIC_ACQUIRE) == 1; k++) usleep(1000); return __atomic_load_n(&t->state, __ATOMIC_ACQUIRE); }

int main(void) {
  int want = 0;
  refuse = 1; helpers_ready();
  check(helpers.made == 0, "no helper to be had as the app starts: it goes on");
  helpers_ready(); helpers_ready();
  check(helpers.made == HELPERS, "the helpers are there before they're wanted, and no more of them");
  for (int r = 0; r < 3000; r++) {
    if (!aside(r < 300 && r % 9 == 0 ? slow : quick, (void *)1, r % 11 ? 32 : HELPER_KB + 32)) check(0, "a job wasn't taken");
    want++;
    if (r % 5 == 0) usleep(100);
  }
  check(comes(&done, want), "each job done, once");
  pthread_mutex_lock(&helpers.mx);
  check(helpers.made == HELPERS && helpers.idle == HELPERS && !helpers.n, "the helpers stay, and wait");
  pthread_mutex_unlock(&helpers.mx);

  static Threads four = {.what = numbered, .kb = 64, .many = 4};
  threads_begin(&four); threads_begin(&four); // (asked for again while they're being begun: nothing)
  check(settled(&four) == 2 && four.on == 4, "a page's threads are all there");
  threads_begin(&four);
  for (int k = 0; k < 4; k++) check(comes(&seen[k], 1), "each has its own number, and is begun once");
  static Threads one = {.what = handed, .kb = 64, .many = 1, .with = &with_ok};
  threads_begin(&one);
  check(settled(&one) == 2 && comes(&with_ok, 1), "one is given what it's for");

  for (int k = 0; k < 4; k++) seen[k] = 0;
  static Threads two = {.what = numbered, .kb = 64, .many = 2};
  refuse = 1;
  threads_begin(&two);
  check(settled(&two) == -1 && threads_none(&two), "none to be had: it says so");
  threads_begin(&two);
  check(settled(&two) == 2 && !threads_none(&two) && comes(&seen[0], 1) && comes(&seen[1], 1), "asked for again, they're begun");
  int was = now(&done), took = 0;
  for (int k = 0; k < 400; k++) { took += aside_idle(k % 40 ? quick : slow, (void *)1); if (k % 3 == 0) usleep(50); }
  check(took > 0 && comes(&done, was + took), "what a helper that's free takes at once is done, once; the rest is refused");
  check(helpers.made == HELPERS, "and no thread's made for it");
  was = now(&done);
  aside_big(quick, (void *)1, 256, big_none);
  check(comes(&done, was + 1) && !now(&nones), "a job that wants more room is done, once");
  refuse = 1; // (the helper has none to hand)
  aside_big(quick, (void *)1, 256, big_none);
  check(comes(&nones, 1) && now(&done) == was + 1, "no thread for it: it says so, once");
  if (!bad) printf("aside: all passed\n");
  return bad;
}
