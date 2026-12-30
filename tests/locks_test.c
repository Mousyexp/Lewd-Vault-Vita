// The app's mutexes and read-write locks (src/core/locks.c), on semaphores like the Vita's, and with none of those left:
// never two threads in at once, nobody left asleep outside, and no semaphore taken by a lock that nobody has to wait at.
// (VitaSDK's own, with the system's semaphores used up, let whoever has to wait straight in: Comics closed by that.)
#include "vita_sema.h"
#include <stdint.h>
#include <string.h>

static int bad;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); bad = 1; } } while (0)
static __thread int me_;
static int threads_;
SceUID sceKernelGetThreadId(void) { if (!me_) me_ = __atomic_add_fetch(&threads_, 1, __ATOMIC_SEQ_CST); return me_; }

// ---- the app's, beside the PC's own ----
typedef struct pthread_mutex_t_ *vita_mutex_t;
typedef struct pthread_rwlock_t_ *vita_rwlock_t;
#define pthread_mutex_t vita_mutex_t
#define pthread_rwlock_t vita_rwlock_t
#undef PTHREAD_MUTEX_INITIALIZER
#undef PTHREAD_RWLOCK_INITIALIZER
#define PTHREAD_MUTEX_INITIALIZER ((vita_mutex_t)-1)
#define PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP ((vita_mutex_t)-2)
#define PTHREAD_ERRORCHECK_MUTEX_INITIALIZER_NP ((vita_mutex_t)-3)
#define PTHREAD_RWLOCK_INITIALIZER ((vita_rwlock_t)(size_t)-1)
#define pthread_mutex_init vita_mutex_init
#define pthread_mutex_destroy vita_mutex_destroy
#define pthread_mutex_lock vita_mutex_lock
#define pthread_mutex_trylock vita_mutex_trylock
#define pthread_mutex_unlock vita_mutex_unlock
#define pthread_rwlock_init vita_rwlock_init
#define pthread_rwlock_destroy vita_rwlock_destroy
#define pthread_rwlock_rdlock vita_rwlock_rdlock
#define pthread_rwlock_wrlock vita_rwlock_wrlock
#define pthread_rwlock_tryrdlock vita_rwlock_tryrdlock
#define pthread_rwlock_trywrlock vita_rwlock_trywrlock
#define pthread_rwlock_unlock vita_rwlock_unlock
#include "../src/core/locks.c"

enum { N = 6 };
static pthread_mutex_t mx;
static pthread_rwlock_t rwl;
static int inside, readers, count, rounds, clashes, together;
static void *mutexed(void *a) {
  const int tries = a != NULL;
  for (int k = 0; k < rounds; k++) {
    if (tries && k % 3 == 0) { while (pthread_mutex_trylock(&mx)) usleep(rnd(30)); }
    else if (pthread_mutex_lock(&mx)) __atomic_add_fetch(&clashes, 1, __ATOMIC_SEQ_CST);
    if (__atomic_add_fetch(&inside, 1, __ATOMIC_SEQ_CST) != 1) __atomic_add_fetch(&clashes, 1, __ATOMIC_SEQ_CST);
    count++; // (not made to be safe by itself: that's the lock's to see to)
    if (rnd(16) == 0) usleep(rnd(60));
    __atomic_sub_fetch(&inside, 1, __ATOMIC_SEQ_CST);
    if (pthread_mutex_unlock(&mx)) __atomic_add_fetch(&clashes, 1, __ATOMIC_SEQ_CST);
    if (rnd(8) == 0) usleep(rnd(40));
  }
  return NULL;
}
static void one_at_a_time(const char *what, pthread_mutex_t from) {
  pthread_t t[N];
  mx = from; inside = count = clashes = 0; rounds = 3000;
  for (int k = 0; k < N; k++) pthread_create(&t[k], NULL, mutexed, k % 2 ? &mx : NULL);
  for (int k = 0; k < N; k++) pthread_join(t[k], NULL);
  CHECK(!clashes && count == N * rounds, "%s: %d times two were in at once, %d of %d counted", what, clashes, count, N * rounds);
  CHECK(!pthread_mutex_destroy(&mx) && !mx, "%s: it can't be taken down", what);
}
static void *shared(void *a) {
  (void)a;
  for (int k = 0; k < rounds; k++) {
    const int write = rnd(4) == 0, tries = rnd(4) == 0;
    int r = tries ? 1 : write ? pthread_rwlock_wrlock(&rwl) : pthread_rwlock_rdlock(&rwl);
    while (r) { r = write ? pthread_rwlock_trywrlock(&rwl) : pthread_rwlock_tryrdlock(&rwl); if (r && r != EBUSY) { __atomic_add_fetch(&clashes, 1, __ATOMIC_SEQ_CST); return NULL; } if (r) usleep(20); }
    if (write) { if (__atomic_add_fetch(&inside, 1, __ATOMIC_SEQ_CST) != 1 || __atomic_load_n(&readers, __ATOMIC_SEQ_CST)) __atomic_add_fetch(&clashes, 1, __ATOMIC_SEQ_CST); }
    else { if (__atomic_add_fetch(&readers, 1, __ATOMIC_SEQ_CST) > 1) together = 1; if (__atomic_load_n(&inside, __ATOMIC_SEQ_CST)) __atomic_add_fetch(&clashes, 1, __ATOMIC_SEQ_CST); }
    if (rnd(8) == 0) usleep(rnd(60));
    __atomic_sub_fetch(write ? &inside : &readers, 1, __ATOMIC_SEQ_CST);
    if (pthread_rwlock_unlock(&rwl)) __atomic_add_fetch(&clashes, 1, __ATOMIC_SEQ_CST);
  }
  return NULL;
}
static void read_and_write(void) {
  pthread_t t[N];
  inside = readers = clashes = together = 0; rounds = 3000;
  CHECK(!pthread_rwlock_init(&rwl, NULL) && rwl == PTHREAD_RWLOCK_INITIALIZER, "one that's been set up isn't as PTHREAD_RWLOCK_INITIALIZER");
  for (int k = 0; k < N; k++) pthread_create(&t[k], NULL, shared, NULL);
  for (int k = 0; k < N; k++) pthread_join(t[k], NULL);
  CHECK(!clashes, "read-write: %d times somebody was in who shouldn't have been", clashes);
  CHECK(together, "read-write: never two readers in at once");
  CHECK(!pthread_rwlock_destroy(&rwl) && !rwl && pthread_rwlock_rdlock(&rwl) == EINVAL && pthread_rwlock_unlock(&rwl) == EINVAL, "read-write: not gone once it's taken down");
}
// What each kind says to its own thread
static void kinds(void) {
  pthread_mutexattr_t at; pthread_mutexattr_init(&at);
  pthread_mutexattr_settype(&at, PTHREAD_MUTEX_RECURSIVE);
  CHECK(!pthread_mutex_init(&mx, &at), "no recursive one");
  for (int k = 0; k < 3; k++) CHECK(!(k == 1 ? pthread_mutex_trylock(&mx) : pthread_mutex_lock(&mx)), "recursive: not again");
  for (int k = 0; k < 3; k++) { CHECK(LOAD(&mx->st), "recursive: free too early"); CHECK(!pthread_mutex_unlock(&mx), "recursive: not let go of"); }
  CHECK(!LOAD(&mx->st) && pthread_mutex_unlock(&mx) == EPERM, "recursive: not free at the end");
  CHECK(!pthread_mutex_destroy(&mx), "recursive: not taken down");
  pthread_mutexattr_settype(&at, PTHREAD_MUTEX_ERRORCHECK);
  CHECK(!pthread_mutex_init(&mx, &at) && !pthread_mutex_lock(&mx) && pthread_mutex_lock(&mx) == EDEADLK && pthread_mutex_trylock(&mx) == EBUSY && pthread_mutex_destroy(&mx) == EBUSY && !pthread_mutex_unlock(&mx) && pthread_mutex_unlock(&mx) == EPERM && !pthread_mutex_destroy(&mx), "error checking");
  mx = PTHREAD_MUTEX_INITIALIZER;
  CHECK(!pthread_mutex_trylock(&mx) && pthread_mutex_trylock(&mx) == EBUSY && !pthread_mutex_unlock(&mx) && !pthread_mutex_destroy(&mx) && pthread_mutex_lock(&mx) == EINVAL, "a plain one");
  mx = PTHREAD_MUTEX_INITIALIZER; CHECK(!pthread_mutex_destroy(&mx), "one never used, taken down");
  vita_rwlock_t l = PTHREAD_RWLOCK_INITIALIZER;
  CHECK(!pthread_rwlock_rdlock(&l) && !pthread_rwlock_tryrdlock(&l) && pthread_rwlock_trywrlock(&l) == EBUSY && pthread_rwlock_destroy(&l) == EBUSY && !pthread_rwlock_unlock(&l) && !pthread_rwlock_unlock(&l) && pthread_rwlock_unlock(&l) == EINVAL && !pthread_rwlock_trywrlock(&l) && pthread_rwlock_tryrdlock(&l) == EBUSY && !pthread_rwlock_unlock(&l), "a read-write one");
}
// As many as OpenSSL has with twenty connections open: they cost the system nothing
static void many(void) {
  enum { M = 4000 };
  static pthread_mutex_t m[M]; static pthread_rwlock_t l[M];
  const int was = nsema;
  for (int k = 0; k < M; k++) { CHECK(!pthread_mutex_init(&m[k], NULL) && !pthread_mutex_lock(&m[k]) && !pthread_mutex_unlock(&m[k]), "mutex %d", k); CHECK(!pthread_rwlock_init(&l[k], NULL) && !pthread_rwlock_wrlock(&l[k]) && !pthread_rwlock_unlock(&l[k]), "read-write lock %d", k); }
  for (int k = 0; k < M; k++) { pthread_mutex_destroy(&m[k]); pthread_rwlock_destroy(&l[k]); }
  CHECK(nsema == was, "%d semaphores for locks nobody waited at", nsema - was);
}
// A thing that goes with whoever lets go of it last, lock and all (memory used after that is the address sanitizer's to see)
typedef struct { pthread_mutex_t mx; int left; } Thing;
static void *lets_go(void *a) {
  Thing *t = a;
  pthread_mutex_lock(&t->mx);
  if (rnd(3) == 0) usleep(rnd(50));
  const int last = !--t->left;
  pthread_mutex_unlock(&t->mx);
  if (last) { pthread_mutex_destroy(&t->mx); free(t); }
  return NULL;
}
static void last_one_out(void) {
  for (int k = 0; k < 300; k++) {
    Thing *x = calloc(1, sizeof *x);
    pthread_t t[4];
    pthread_mutex_init(&x->mx, NULL); x->left = 4;
    for (int j = 0; j < 4; j++) pthread_create(&t[j], NULL, lets_go, x);
    for (int j = 0; j < 4; j++) pthread_join(t[j], NULL);
  }
}

int main(void) {
  alarm(120); // (somebody left asleep outside: the test ends by that)
  kinds();
  many();
  one_at_a_time("mutex", PTHREAD_MUTEX_INITIALIZER);
  one_at_a_time("recursive mutex", PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP);
  read_and_write();
  last_one_out();
  CHECK(semas == 0, "%d semaphores never given back", semas);
  semas_most = 0; // (the system has none left)
  one_at_a_time("mutex, no semaphores left", PTHREAD_MUTEX_INITIALIZER);
  one_at_a_time("error-checking mutex, no semaphores left", PTHREAD_ERRORCHECK_MUTEX_INITIALIZER_NP);
  read_and_write();
  kinds();
  last_one_out();
  if (!bad) printf("locks: ok\n");
  return bad;
}
