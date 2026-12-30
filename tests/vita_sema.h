// The Vita's semaphores, made of the PC's own, for the tests of what the app builds on them (cond_test.c, locks_test.c).
// Threads are held up at random where it hurts: just before they fall asleep and just after they've woken another
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "player/vita.h"

static __thread unsigned rs;
static unsigned rnd(unsigned n) { if (!rs) rs = (unsigned)(uintptr_t)&rs ^ (unsigned)time(NULL); rs = rs * 1103515245u + 12345u; return (rs >> 16) % n; }
static void held_up(void) { if (rnd(50) == 0) usleep(rnd(300)); }
typedef struct Asleep { struct Asleep *next; int woken; pthread_cond_t cv; } Asleep;
typedef struct { int val, max; Asleep *first, *last; } Sema;
static Sema *sema[4096];
static int nsema = 1, semas, waits, semas_most = 1 << 30; // (made so far, there now; waits for one; and how many the system has)
static pthread_mutex_t kernel = PTHREAD_MUTEX_INITIALIZER;
SceUID sceKernelCreateSema(const char *name, SceUInt attr, int val, int max, void *opt) {
  (void)name; (void)attr; (void)opt;
  Sema *s = calloc(1, sizeof *s);
  s->val = val; s->max = max;
  pthread_mutex_lock(&kernel);
  if (semas >= semas_most) { pthread_mutex_unlock(&kernel); free(s); return (SceUID)0x80020117; } // (none left, as on a real one)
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
