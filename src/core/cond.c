// Condition variables (pthread_cond_*) for the Vita, in place of the ones in VitaSDK's pthread library,
// which can lose a wake-up: its sem_post counts the system's semaphore up even when nobody waits for it,
// so the gate inside that holds a thread back from waiting again until the others have woken stays open,
// and it takes the wake-up of one that's only just falling asleep. That one then slept on until the next
// signal (one save in eleven hung like that in the test kit's save test, in Vita3K). It also woke every
// waiting thread 2,000 times a second, to see whether it was cancelled (nothing here cancels a thread,
// nor do the libraries).
//
// Here each waiting thread has a semaphore of its own, and they're woken in the order they came: a signal
// is for one thread, nobody else can take it, and until then that thread sleeps.
// (Used by all of the app and its libraries: the app's own code is linked first, and the first one counts.
//  Tested on the PC by tests/cond_test.c.)
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <time.h>
#include <psp2/kernel/threadmgr.h>

typedef struct Sleeper {
  struct Sleeper *next;  // (in the queue)
  struct Sleeper *other; // (all of this condition's, kept for the next to wait)
  SceUID sem;
  int used;
} Sleeper;
struct pthread_cond_t_ {
  pthread_mutex_t mx; // (the queue's; held for a moment only)
  Sleeper *first, *last, *all;
};

int pthread_cond_init(pthread_cond_t *cv, const pthread_condattr_t *attr) {
  (void)attr;
  pthread_cond_t c = calloc(1, sizeof *c);
  if (!c) return ENOMEM;
  int r = pthread_mutex_init(&c->mx, NULL);
  if (r != 0) { free(c); return r; }
  __atomic_store_n(cv, c, __ATOMIC_RELEASE);
  return 0;
}
int pthread_cond_destroy(pthread_cond_t *cv) {
  pthread_cond_t c = __atomic_load_n(cv, __ATOMIC_ACQUIRE);
  if (!c) return EINVAL;
  if (c != PTHREAD_COND_INITIALIZER) {
    for (Sleeper *s = c->all; s; s = s->other) if (__atomic_load_n(&s->used, __ATOMIC_ACQUIRE)) return EBUSY;
    for (Sleeper *s = c->all, *n; s; s = n) { n = s->other; sceKernelDeleteSema(s->sem); free(s); }
    pthread_mutex_destroy(&c->mx);
    free(c);
  }
  *cv = NULL;
  return 0;
}
// (one made with PTHREAD_COND_INITIALIZER is set up when it's first waited on)
static pthread_cond_t set_up(pthread_cond_t *cv) {
  static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
  pthread_cond_t c = __atomic_load_n(cv, __ATOMIC_ACQUIRE);
  if (c != PTHREAD_COND_INITIALIZER) return c;
  pthread_mutex_lock(&one);
  c = __atomic_load_n(cv, __ATOMIC_ACQUIRE);
  if (c == PTHREAD_COND_INITIALIZER) c = pthread_cond_init(cv, NULL) == 0 ? *cv : NULL;
  pthread_mutex_unlock(&one);
  return c;
}
// Into the queue, with a semaphore no other thread is using. NULL: no memory for it.
static Sleeper *queue_up(pthread_cond_t c) {
  pthread_mutex_lock(&c->mx);
  Sleeper *s = c->all;
  while (s && __atomic_load_n(&s->used, __ATOMIC_ACQUIRE)) s = s->other;
  if (!s && (s = malloc(sizeof *s))) {
    s->sem = sceKernelCreateSema("lv_cond", 0, 0, 1, NULL);
    if (s->sem < 0) { free(s); s = NULL; }
    else { s->other = c->all; c->all = s; }
  }
  if (s) {
    s->used = 1;
    s->next = NULL;
    if (c->last) c->last->next = s; else c->first = s;
    c->last = s;
  }
  pthread_mutex_unlock(&c->mx);
  return s;
}
// Its time is up: out of the queue. 0: it was no longer in it, a signal came at the same moment.
static int leave(pthread_cond_t c, Sleeper *s) {
  pthread_mutex_lock(&c->mx);
  Sleeper *before = NULL, *k = c->first;
  while (k && k != s) { before = k; k = k->next; }
  if (k) {
    if (before) before->next = s->next; else c->first = s->next;
    if (c->last == s) c->last = before;
  } else sceKernelPollSema(s->sem, 1); // (that signal, taken: it's there, given while the queue was held)
  pthread_mutex_unlock(&c->mx);
  return k != NULL;
}
static int wait_until(pthread_cond_t *cv, pthread_mutex_t *mx, const struct timespec *until) {
  pthread_cond_t c = set_up(cv);
  Sleeper *s = c ? queue_up(c) : NULL;
  int r = pthread_mutex_unlock(mx), late = 0;
  if (!s) sceKernelDelayThread(1000); // (no memory for it: the caller looks again in a moment)
  else {
    SceUInt us = 0;
    if (until) { // (at most 71 minutes; nothing here waits that long)
      struct timespec now;
      clock_gettime(CLOCK_REALTIME, &now);
      long long left = (long long)(until->tv_sec - now.tv_sec) * 1000000 + (until->tv_nsec - now.tv_nsec) / 1000;
      us = left < 1 ? 1 : left > 0xffffffffLL ? 0xffffffffu : (SceUInt)left;
    }
    if (r != 0 || sceKernelWaitSema(s->sem, 1, until ? &us : NULL) < 0) late = leave(c, s);
    __atomic_store_n(&s->used, 0, __ATOMIC_RELEASE);
  }
  if (r != 0) return r; // (the caller didn't hold it)
  r = pthread_mutex_lock(mx);
  return r ? r : late && until ? ETIMEDOUT : 0;
}
int pthread_cond_wait(pthread_cond_t *cv, pthread_mutex_t *mx) { return wait_until(cv, mx, NULL); }
int pthread_cond_timedwait(pthread_cond_t *cv, pthread_mutex_t *mx, const struct timespec *until) { return wait_until(cv, mx, until); }

static int wake(pthread_cond_t *cv, int all) {
  pthread_cond_t c = __atomic_load_n(cv, __ATOMIC_ACQUIRE);
  if (!c) return EINVAL;
  if (c == PTHREAD_COND_INITIALIZER) return 0; // (never waited on)
  pthread_mutex_lock(&c->mx);
  while (c->first) {
    Sleeper *s = c->first;
    if (!(c->first = s->next)) c->last = NULL;
    sceKernelSignalSema(s->sem, 1);
    if (!all) break;
  }
  pthread_mutex_unlock(&c->mx);
  return 0;
}
int pthread_cond_signal(pthread_cond_t *cv) { return wake(cv, 0); }
int pthread_cond_broadcast(pthread_cond_t *cv) { return wake(cv, 1); }
