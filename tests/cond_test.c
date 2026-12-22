// The app's condition variables (src/core/cond.c) on semaphores like the Vita's: a signal goes straight to
// the thread asleep the longest, or is kept for the next to come. Threads are held up at random where it
// hurts, just before they fall asleep and just after they've woken another; still no wake-up may be lost
// or spent on the wrong thread, a wait with a time limit ends on time, and a waiting thread sleeps in one go.
// (VitaSDK's own fail the first of these, 2 in 100 lost.)
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "player/vita.h"

static int bad;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); bad = 1; } } while (0)

// ---- the Vita's semaphores, made of the PC's own ----
static __thread unsigned rs;
static unsigned rnd(unsigned n) { if (!rs) rs = (unsigned)(uintptr_t)&rs ^ (unsigned)time(NULL); rs = rs * 1103515245u + 12345u; return (rs >> 16) % n; }
static void held_up(void) { if (rnd(50) == 0) usleep(rnd(300)); }
typedef struct Asleep { struct Asleep *next; int woken; pthread_cond_t cv; } Asleep;
typedef struct { int val, max; Asleep *first, *last; } Sema;
static Sema *sema[4096];
static int nsema, semas, waits; // (made so far, there now; waits for one)
static pthread_mutex_t kernel = PTHREAD_MUTEX_INITIALIZER;
SceUID sceKernelCreateSema(const char *name, SceUInt attr, int val, int max, void *opt) {
  (void)name; (void)attr; (void)opt;
  Sema *s = calloc(1, sizeof *s);
  s->val = val; s->max = max;
  pthread_mutex_lock(&kernel);
  int id = nsema++;
  if (id >= 4096) { printf("FAIL: semaphores made without end\n"); exit(1); }
  sema[id] = s; semas++;
  pthread_mutex_unlock(&kernel);
  return id;
}
int sceKernelDeleteSema(SceUID id) { pthread_mutex_lock(&kernel); free(sema[id]); sema[id] = NULL; semas--; pthread_mutex_unlock(&kernel); return 0; }
int sceKernelSignalSema(SceUID id, int n) {
  int r = 0;
  pthread_mutex_lock(&kernel);
  Sema *s = sema[id];
  if (s->val + n > s->max) r = -1;
  else for (s->val += n; s->val && s->first; s->val--) {
    Asleep *a = s->first;
    if (!(s->first = a->next)) s->last = NULL;
    a->woken = 1;
    pthread_cond_signal(&a->cv);
  }
  pthread_mutex_unlock(&kernel);
  held_up();
  return r;
}
int sceKernelPollSema(SceUID id, int n) {
  pthread_mutex_lock(&kernel);
  int r = sema[id]->val >= n ? (sema[id]->val -= n, 0) : -1;
  pthread_mutex_unlock(&kernel);
  return r;
}
int sceKernelWaitSema(SceUID id, int n, SceUInt *us) {
  struct timespec t;
  clock_gettime(CLOCK_REALTIME, &t);
  if (us) { long long ns = t.tv_nsec + *us * 1000LL; t.tv_sec += ns / 1000000000; t.tv_nsec = ns % 1000000000; }
  held_up();
  int r = 0;
  pthread_mutex_lock(&kernel);
  Sema *s = sema[id];
  waits++;
  if (s->val >= n) s->val -= n;
  else {
    Asleep me = {.cv = PTHREAD_COND_INITIALIZER}, **at;
    if (s->last) s->last->next = &me; else s->first = &me;
    s->last = &me;
    while (!me.woken && r == 0) r = us ? pthread_cond_timedwait(&me.cv, &kernel, &t) : pthread_cond_wait(&me.cv, &kernel);
    if (me.woken) r = 0;
    else {
      Asleep *before = NULL;
      for (at = &s->first; *at != &me; at = &(*at)->next) before = *at;
      *at = me.next;
      if (s->last == &me) s->last = before;
      r = -1;
    }
    pthread_cond_destroy(&me.cv);
  }
  pthread_mutex_unlock(&kernel);
  return r;
}
int sceKernelDelayThread(unsigned us) { return usleep(us); }

// ---- the app's, beside the PC's own ----
typedef struct pthread_cond_t_ *vita_cond_t;
#define pthread_cond_t vita_cond_t
#undef PTHREAD_COND_INITIALIZER
#define PTHREAD_COND_INITIALIZER ((vita_cond_t)-1)
#define pthread_cond_init vita_cond_init
#define pthread_cond_destroy vita_cond_destroy
#define pthread_cond_wait vita_cond_wait
#define pthread_cond_timedwait vita_cond_timedwait
#define pthread_cond_signal vita_cond_signal
#define pthread_cond_broadcast vita_cond_broadcast
#include "../src/core/cond.c"

static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int run, asked, done;
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000.0 + t.tv_nsec / 1e6; }
static struct timespec in_us(long us) {
  struct timespec t;
  clock_gettime(CLOCK_REALTIME, &t);
  long long ns = t.tv_nsec + us * 1000LL;
  t.tv_sec += ns / 1000000000; t.tv_nsec = ns % 1000000000;
  return t;
}
static int soon(int *what, int least) { // (is it there within two seconds?)
  for (double t = now_ms(); now_ms() - t < 2000;) { if (__atomic_load_n(what, __ATOMIC_SEQ_CST) >= least) return 1; usleep(20); }
  return 0;
}

// The Browser's workers: all wait on one condition, each for work of its own kind; only one kind is
// asked for, and right after a broadcast that had nothing for anybody
static void *other_worker(void *a) {
  (void)a;
  pthread_mutex_lock(&mx);
  while (run) pthread_cond_wait(&cv, &mx);
  pthread_mutex_unlock(&mx);
  return NULL;
}
static void *worker(void *a) {
  (void)a;
  pthread_mutex_lock(&mx);
  for (;;) {
    while (run && !asked) pthread_cond_wait(&cv, &mx);
    if (!run) break;
    asked = 0;
    pthread_mutex_unlock(&mx);
    __atomic_add_fetch(&done, 1, __ATOMIC_SEQ_CST);
    pthread_mutex_lock(&mx);
  }
  pthread_mutex_unlock(&mx);
  return NULL;
}
static void workers(int others, int rounds) {
  pthread_t t[8];
  int lost = 0;
  run = 1; done = 0;
  for (int k = 0; k < others; k++) pthread_create(&t[k], NULL, other_worker, NULL);
  pthread_create(&t[others], NULL, worker, NULL);
  for (int k = 0; k < rounds && lost < 3; k++) {
    pthread_mutex_lock(&mx); pthread_cond_broadcast(&cv); pthread_mutex_unlock(&mx);
    pthread_mutex_lock(&mx); asked = 1; pthread_cond_broadcast(&cv); pthread_mutex_unlock(&mx);
    if (!soon(&done, k + 1)) { lost++; do { pthread_cond_broadcast(&cv); usleep(1000); } while (__atomic_load_n(&done, __ATOMIC_SEQ_CST) < k + 1); }
  }
  CHECK(!lost, "with %d others waiting, %d wake-ups lost", others, lost);
  pthread_mutex_lock(&mx); run = 0; pthread_cond_broadcast(&cv); pthread_mutex_unlock(&mx);
  for (int k = 0; k <= others; k++) pthread_join(t[k], NULL);
}

// Things made one at a time, each with one signal, for whoever is waiting. Half of the takers only wait
// for a moment and then go off without looking: a signal must never be spent on one that says its time was up
static int things, taken;
static void *taker(void *a) {
  int hurried = a != NULL;
  pthread_mutex_lock(&mx);
  while (run) {
    int r = 0;
    while (run && !things && r == 0) {
      struct timespec t = in_us(rnd(400));
      r = hurried ? pthread_cond_timedwait(&cv, &mx, &t) : pthread_cond_wait(&cv, &mx);
    }
    if (r == 0 && things) { things--; __atomic_add_fetch(&taken, 1, __ATOMIC_SEQ_CST); }
    else if (r != 0) {
      if (r != ETIMEDOUT) CHECK(0, "a wait ended with %d", r);
      pthread_mutex_unlock(&mx); usleep(rnd(200)); pthread_mutex_lock(&mx);
    }
  }
  pthread_mutex_unlock(&mx);
  return NULL;
}
static void signals(int rounds) {
  pthread_t t[6];
  run = 1; things = taken = 0;
  for (int k = 0; k < 6; k++) pthread_create(&t[k], NULL, taker, k % 2 ? &run : NULL);
  int k = 0;
  for (; k < rounds; k++) {
    pthread_mutex_lock(&mx); things++; pthread_cond_signal(&cv); pthread_mutex_unlock(&mx);
    if (rnd(4) == 0) usleep(rnd(300));
    if (k % 16 == 15 && !soon(&taken, k + 1)) break; // (all taken, with nothing more to wake anybody)
  }
  CHECK(k == rounds, "%d of %d things left lying, everybody asleep", things, k + 1);
  pthread_mutex_lock(&mx); run = 0; pthread_cond_broadcast(&cv); pthread_mutex_unlock(&mx);
  for (int j = 0; j < 6; j++) pthread_join(t[j], NULL);
}

// The one that came first is woken first, one at a time; and a waiting thread sleeps in one go
static int came, turn, order[4];
static void *in_turn(void *a) {
  (void)a;
  pthread_mutex_lock(&mx);
  int me = __atomic_fetch_add(&came, 1, __ATOMIC_SEQ_CST);
  pthread_cond_wait(&cv, &mx);
  order[turn] = me;
  __atomic_add_fetch(&turn, 1, __ATOMIC_SEQ_CST);
  pthread_mutex_unlock(&mx);
  return NULL;
}
static void turns(void) {
  pthread_t t[4];
  came = turn = 0;
  int before = waits;
  for (int k = 0; k < 4; k++) { pthread_create(&t[k], NULL, in_turn, NULL); CHECK(soon(&came, k + 1), "a thread didn't start"); }
  pthread_mutex_lock(&mx); pthread_mutex_unlock(&mx); // (the last of them is in the queue)
  usleep(50000);
  pthread_mutex_lock(&kernel); int woke = waits - before; pthread_mutex_unlock(&kernel);
  CHECK(woke == 4, "four waiting threads went to sleep %d times", woke);
  for (int k = 0; k < 4; k++) {
    pthread_mutex_lock(&mx); int was = turn; pthread_cond_signal(&cv); pthread_mutex_unlock(&mx);
    CHECK(was == k, "a signal woke more than one (%d before the %dth)", was, k + 1);
    CHECK(soon(&turn, k + 1), "signal %d woke nobody", k + 1);
  }
  for (int k = 0; k < 4; k++) { pthread_join(t[k], NULL); CHECK(order[k] == k, "woken %dth: the %dth that came", k + 1, order[k] + 1); }
}

static void time_limits(void) {
  pthread_mutex_lock(&mx);
  double t0 = now_ms();
  struct timespec t = in_us(40000);
  int r = pthread_cond_timedwait(&cv, &mx, &t);
  double took = now_ms() - t0;
  CHECK(r == ETIMEDOUT && took > 38 && took < 1000, "40 ms: %d after %.1f ms", r, took);
  t0 = now_ms();
  t = in_us(-5000000);
  r = pthread_cond_timedwait(&cv, &mx, &t);
  took = now_ms() - t0;
  CHECK(r == ETIMEDOUT && took < 500, "a time long gone: %d after %.1f ms", r, took);
  pthread_mutex_unlock(&mx);
  pthread_cond_signal(&cv); // (nobody waits: not kept for the next)
  pthread_mutex_lock(&mx);
  t = in_us(5000);
  CHECK(pthread_cond_timedwait(&cv, &mx, &t) == ETIMEDOUT, "a signal from before anybody waited woke somebody");
  pthread_mutex_unlock(&mx);
}

int main(void) {
  alarm(120); // (all asleep for good: stopped, a failure)
  setvbuf(stdout, NULL, _IOLBF, 0);
  for (int others = 0; others < 7; others += 2) workers(others, 1500);
  signals(6000);
  turns();
  time_limits();
  CHECK(semas <= 7, "%d semaphores for seven threads at most", semas);
  CHECK(pthread_cond_destroy(&cv) == 0 && semas == 0, "%d semaphores left behind", semas);
  CHECK(pthread_cond_init(&cv, NULL) == 0, "it can't be made again");
  time_limits();
  CHECK(pthread_cond_destroy(&cv) == 0 && semas == 0, "%d semaphores left behind", semas);
  puts(bad ? "cond: FAILED" : "cond: ok");
  return bad;
}
