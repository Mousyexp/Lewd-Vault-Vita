// Mutexes and read-write locks (pthread_mutex_*, pthread_rwlock_*) for the Vita, in place of the ones in VitaSDK's pthread
// library, which take a semaphore of the system's for each, waited for or not, and a read-write lock three. A real Vita gives a
// process only so many (Vita3K any number), and OpenSSL has a read-write lock in every connection, certificate, key and session:
// a page that goes to twenty sites at once, as Comics does, used them all up. The library then doesn't say so: its mutex_init
// answers that all is well, and whoever has to wait at such a mutex is let in beside the thread that's in there already. Memory
// ends up in pieces, and the app closes (December 2026: Comics, on every real Vita, never in the emulator).
//
// Here a lock is a number in memory. A mutex gets a semaphore the first time a thread really has to wait at it (few ever do), and
// with none to be had that thread looks again every so often instead. A read-write lock has none at all: OpenSSL holds one for a
// moment only. So none of them can fail, but for a mutex when there's no memory left for it, which pthread_mutex_init then says.
// (Used by all of the app and its libraries: the app's own code is linked first, and the first one counts. Tested on the PC by
//  tests/locks_test.c.)
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
#include <psp2/kernel/threadmgr.h>

#define LOAD(p) __atomic_load_n(p, __ATOMIC_SEQ_CST)
#define SWAP(p, v) __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST)
static int cas(volatile int *p, int was, int is) { return __atomic_compare_exchange_n(p, &was, is, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); }

struct pthread_mutex_t_ {
  volatile int st;           // (0 free; 1 somebody's in; -1 somebody's in, and others may be waiting)
  volatile int sem;          // (theirs; 0: none yet)
  int kind, deep;            // (PTHREAD_MUTEX_...; how often its owner has it)
  volatile int who;          // (its owner, where that counts)
};
static int fresh(pthread_mutex_t *mx, int kind) {
  pthread_mutex_t m = calloc(1, sizeof *m);
  if (!m) return ENOMEM;
  m->kind = kind;
  __atomic_store_n(mx, m, __ATOMIC_RELEASE);
  return 0;
}
int pthread_mutex_init(pthread_mutex_t *mx, const pthread_mutexattr_t *attr) {
  int kind = PTHREAD_MUTEX_NORMAL;
  if (!mx) return EINVAL;
  if (attr) pthread_mutexattr_gettype(attr, &kind);
  return fresh(mx, kind);
}
// (made with PTHREAD_MUTEX_INITIALIZER or one of its like, it's set up when it's first used. There's always one by then: with no
//  memory for it, it's tried again until there is, since a lock that isn't there is worse than a wait)
static pthread_mutex_t of(pthread_mutex_t *mx) {
  pthread_mutex_t m = __atomic_load_n(mx, __ATOMIC_ACQUIRE);
  if (m != PTHREAD_MUTEX_INITIALIZER && m != PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP && m != PTHREAD_ERRORCHECK_MUTEX_INITIALIZER_NP) return m;
  pthread_mutex_t is;
  while (!(is = calloc(1, sizeof *is))) sceKernelDelayThread(1000);
  is->kind = m == PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP ? PTHREAD_MUTEX_RECURSIVE : m == PTHREAD_ERRORCHECK_MUTEX_INITIALIZER_NP ? PTHREAD_MUTEX_ERRORCHECK : PTHREAD_MUTEX_NORMAL;
  if (__atomic_compare_exchange_n(mx, &m, is, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return is;
  free(is); // (another thread was first: m is that one)
  return m;
}
static int sem_of(pthread_mutex_t m) { // (0: there's none to be had)
  const int is = LOAD(&m->sem);
  if (is) return is;
  const int s = sceKernelCreateSema("lv_mutex", 0, 0, 0x7fffffff, NULL);
  if (s <= 0) return 0;
  if (cas(&m->sem, 0, s)) return s;
  sceKernelDeleteSema(s);
  return LOAD(&m->sem);
}
static void wait_for(pthread_mutex_t m) {
  // (its semaphore's there before it's said that somebody waits: whoever lets go sees both. One wake-up too many only has it look again)
  for (;;) {
    const int s = sem_of(m);
    if (!SWAP(&m->st, -1)) return;
    if (!s || sceKernelWaitSema(s, 1, NULL) < 0) sceKernelDelayThread(200);
  }
}
static int mine(pthread_mutex_t m) { return LOAD(&m->who) == sceKernelGetThreadId(); }
static void now_mine(pthread_mutex_t m) { if (m->kind != PTHREAD_MUTEX_NORMAL) { __atomic_store_n(&m->who, sceKernelGetThreadId(), __ATOMIC_SEQ_CST); m->deep = 1; } }
int pthread_mutex_lock(pthread_mutex_t *mx) {
  pthread_mutex_t m = mx ? of(mx) : NULL;
  if (!m) return EINVAL;
  if (m->kind != PTHREAD_MUTEX_NORMAL && LOAD(&m->st) && mine(m)) {
    if (m->kind != PTHREAD_MUTEX_RECURSIVE) return EDEADLK;
    m->deep++;
    return 0;
  }
  if (!cas(&m->st, 0, 1)) wait_for(m);
  now_mine(m);
  return 0;
}
int pthread_mutex_trylock(pthread_mutex_t *mx) {
  pthread_mutex_t m = mx ? of(mx) : NULL;
  if (!m) return EINVAL;
  if (!cas(&m->st, 0, 1)) {
    if (m->kind != PTHREAD_MUTEX_RECURSIVE || !mine(m)) return EBUSY;
    m->deep++;
    return 0;
  }
  now_mine(m);
  return 0;
}
int pthread_mutex_unlock(pthread_mutex_t *mx) {
  pthread_mutex_t m = mx ? of(mx) : NULL;
  if (!m) return EINVAL;
  if (m->kind != PTHREAD_MUTEX_NORMAL) {
    if (!LOAD(&m->st) || !mine(m)) return EPERM;
    if (--m->deep) return 0;
    __atomic_store_n(&m->who, 0, __ATOMIC_SEQ_CST);
  }
  // (looked up beforehand: once it's free, the next one in may be the last there is, and take the lock down behind it)
  int s = LOAD(&m->sem);
  const int was = SWAP(&m->st, 0);
  if (was < 0 && (s || (s = LOAD(&m->sem)))) sceKernelSignalSema(s, 1);
  return was ? 0 : EPERM;
}
int pthread_mutex_destroy(pthread_mutex_t *mx) {
  pthread_mutex_t m = mx ? __atomic_load_n(mx, __ATOMIC_ACQUIRE) : NULL;
  if (!m) return EINVAL;
  if (m != PTHREAD_MUTEX_INITIALIZER && m != PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP && m != PTHREAD_ERRORCHECK_MUTEX_INITIALIZER_NP) {
    if (LOAD(&m->st)) return EBUSY;
    if (m->sem) sceKernelDeleteSema(m->sem);
    free(m);
  }
  *mx = NULL;
  return 0;
}

// ---- read-write locks: the number is what a pthread_rwlock_t holds itself, there's nothing else to them ----
// (0: there's none; FREE, as PTHREAD_RWLOCK_INITIALIZER is; so many readers, from 1 up; WRITER)
#define FREE ((uintptr_t)-1)
#define WRITER ((uintptr_t)1 << 30)
_Static_assert(sizeof(pthread_rwlock_t) == sizeof(uintptr_t), "a read-write lock is one word");
static int turn(pthread_rwlock_t *l, uintptr_t was, uintptr_t is) { return __atomic_compare_exchange_n((uintptr_t *)l, &was, is, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); }
static int rw(pthread_rwlock_t *l, int write, int wait) {
  for (unsigned nap = 20; l;) {
    const uintptr_t v = LOAD((uintptr_t *)l);
    if (!v) break;
    if (v == FREE || (!write && v < WRITER)) { if (turn(l, v, write ? WRITER : v == FREE ? 1 : v + 1)) return 0; continue; }
    if (!wait) return EBUSY;
    sceKernelDelayThread(nap); // (the one that's in may have this very core: it has to get on with it)
    if (nap < 1000) nap *= 2;
  }
  return EINVAL;
}
int pthread_rwlock_init(pthread_rwlock_t *l, const pthread_rwlockattr_t *attr) { (void)attr; if (!l) return EINVAL; __atomic_store_n((uintptr_t *)l, FREE, __ATOMIC_SEQ_CST); return 0; }
int pthread_rwlock_destroy(pthread_rwlock_t *l) { return !l || !LOAD((uintptr_t *)l) ? EINVAL : turn(l, FREE, 0) ? 0 : EBUSY; }
int pthread_rwlock_rdlock(pthread_rwlock_t *l) { return rw(l, 0, 1); }
int pthread_rwlock_wrlock(pthread_rwlock_t *l) { return rw(l, 1, 1); }
int pthread_rwlock_tryrdlock(pthread_rwlock_t *l) { return rw(l, 0, 0); }
int pthread_rwlock_trywrlock(pthread_rwlock_t *l) { return rw(l, 1, 0); }
int pthread_rwlock_unlock(pthread_rwlock_t *l) {
  for (; l;) {
    const uintptr_t v = LOAD((uintptr_t *)l);
    if (!v || v == FREE) break;
    if (turn(l, v, v == WRITER || v == 1 ? FREE : v - 1)) return 0;
  }
  return EINVAL;
}
