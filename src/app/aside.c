// Jobs and threads that the drawing thread doesn't make itself.
// (part of main.c's one translation unit: #included there, in order; see main.c. tests/aside_test.c)
// Something short for another thread, on the other cores, that nobody waits for (kb: the stack it needs). 1: it's begun.
// Three helpers stay for it, there from the app's start; a thread made for each cost the drawing thread its time, every second
// and a half (whether there's Wi-Fi). All busy, or a bigger stack wanted: a thread of its own, as before
enum { HELPERS = 3, HELPER_KB = 128 };
static struct { pthread_mutex_t mx; pthread_cond_t cv; struct { void *(*what)(void *); void *arg; } job[HELPERS]; int n, idle, made; } helpers = {.mx = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER};
static void *helper_main(void *arg) {
  (void)arg;
  pin_to_core(1);
  pthread_mutex_lock(&helpers.mx);
  for (;;) {
    while (!helpers.n) pthread_cond_wait(&helpers.cv, &helpers.mx);
    void *(*const what)(void *) = helpers.job[0].what; void *const with = helpers.job[0].arg;
    helpers.n--; helpers.idle--; memmove(helpers.job, helpers.job + 1, (size_t)helpers.n * sizeof *helpers.job);
    pthread_mutex_unlock(&helpers.mx);
    what(with);
    pthread_mutex_lock(&helpers.mx);
    helpers.idle++;
  }
  return NULL;
}
static void helper_more(void) { // (one more of them; helpers.mx held)
  pthread_t t; pthread_attr_t at;
  pthread_attr_init(&at); pthread_attr_setstacksize(&at, HELPER_KB * 1024);
  if (pthread_create(&t, &at, helper_main, NULL) == 0) { pthread_detach(t); helpers.made++; helpers.idle++; }
  pthread_attr_destroy(&at);
}
static void helpers_ready(void) { // (all of them, as the app starts: the first page that wanted one stood still while it was made)
  pthread_mutex_lock(&helpers.mx);
  while (helpers.made < HELPERS) { const int was = helpers.made; helper_more(); if (helpers.made == was) break; }
  pthread_mutex_unlock(&helpers.mx);
}
static int aside_idle(void *(*what)(void *), void *arg) { // (only if one of them is there for it at once. 0: they're busy)
  int ok = 0;
  if (!lock_now(&helpers.mx)) return 0;
  if (helpers.idle > helpers.n) { helpers.job[helpers.n].what = what; helpers.job[helpers.n].arg = arg; helpers.n++; ok = 1; pthread_cond_signal(&helpers.cv); }
  pthread_mutex_unlock(&helpers.mx);
  return ok;
}
static int aside(void *(*what)(void *), void *arg, int kb) {
  pthread_t t; pthread_attr_t at;
  if (kb <= HELPER_KB) {
    int ok = 0;
    pthread_mutex_lock(&helpers.mx);
    if (helpers.idle <= helpers.n && helpers.made < HELPERS) helper_more();
    if (helpers.idle > helpers.n) { helpers.job[helpers.n].what = what; helpers.job[helpers.n].arg = arg; helpers.n++; ok = 1; pthread_cond_signal(&helpers.cv); }
    pthread_mutex_unlock(&helpers.mx);
    if (ok) return 1;
  }
  pthread_attr_init(&at); pthread_attr_setstacksize(&at, (size_t)kb * 1024);
  const int ok = pthread_create(&t, &at, what, arg) == 0;
  pthread_attr_destroy(&at);
  if (ok) pthread_detach(t);
  return ok;
}
// A job that wants more room than a helper has: its thread is made by a helper, not by who asks. none: called with arg if there
// was no thread to be had (by a helper, or right here)
typedef struct { void *(*what)(void *); void *arg; int kb; void (*none)(void *); } BigJob;
static void *big_main(void *arg) {
  const BigJob b = *(BigJob *)arg;
  free(arg);
  if (!aside(b.what, b.arg, b.kb)) b.none(b.arg);
  return NULL;
}
static void aside_big(void *(*what)(void *), void *arg, int kb, void (*none)(void *)) {
  BigJob *b = malloc(sizeof *b);
  if (b) { *b = (BigJob){what, arg, kb, none}; if (aside(big_main, b, 32)) return; free(b); }
  if (!aside(what, arg, kb)) none(arg);
}
// Threads that stay, a page's own, begun by a helper: making one takes the drawing thread a moment, and a page that opens wanted
// up to ten at once, in its first frame. Each is given `with`, or which of them it is. (state: 1 they're being begun, 2 all
// there, -1 not all: the memory was short; asked for again, it's tried again)
typedef struct { void *(*what)(void *); int kb, many; void *with; volatile int on, state; } Threads;
static void *threads_main(void *arg) {
  Threads *t = arg;
  pthread_t th; pthread_attr_t at;
  pthread_attr_init(&at); pthread_attr_setstacksize(&at, (size_t)t->kb * 1024);
  while (t->on < t->many && pthread_create(&th, &at, t->what, t->with ? t->with : (void *)(intptr_t)t->on) == 0) { pthread_detach(th); __atomic_add_fetch(&t->on, 1, __ATOMIC_ACQ_REL); }
  pthread_attr_destroy(&at);
  if (t->on < t->many) LOG("threads: %d of %d begun\n", t->on, t->many);
  __atomic_store_n(&t->state, t->on < t->many ? -1 : 2, __ATOMIC_RELEASE);
  return NULL;
}
static int threads_none(const Threads *t) { return __atomic_load_n(&t->state, __ATOMIC_ACQUIRE) == -1 && !t->on; } // (and none to be had)
static void threads_begin(Threads *t) {
  if (__atomic_load_n(&t->state, __ATOMIC_ACQUIRE) > 0) return;
  __atomic_store_n(&t->state, 1, __ATOMIC_RELEASE);
  if (!aside(threads_main, t, 32)) threads_main(t);
}
