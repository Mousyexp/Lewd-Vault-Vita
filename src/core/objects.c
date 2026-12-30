// The test kit's count of the system's own objects (semaphores, mutexes, event flags, threads) the app has: a real Vita gives a
// process only so many, and Vita3K any number. An app that runs out of them is given no more locks, and closes. So each one made and
// let go of is counted here (the linker sends the calls: CMakeLists.txt, --wrap), the most there were at once are written into the
// log, and with "objects.txt" beside the settings, "N", no more than N are given, as on a Vita.
#ifdef LV_TESTKIT
#include <stdio.h>
#include <string.h>
void lv_log_line(const char *b, int n);
enum { O_SEMA, O_MUTEX, O_FLAG, O_LWMUTEX, O_THREAD, OS };
static volatile int now_[OS], all_, most_, said_, none_;
static int limit_;
#define COUNT_(k, by) __atomic_add_fetch(&now_[k], by, __ATOMIC_RELAXED)
static void more(int k) {
  COUNT_(k, 1);
  const int n = __atomic_add_fetch(&all_, 1, __ATOMIC_RELAXED);
  if (n > most_) most_ = n;
  if (n < said_ + 32) return;
  said_ = n;
  char m[160];
  const int l = snprintf(m, sizeof m, "objects: %d now (%d semaphores, %d mutexes, %d event flags, %d light mutexes, %d threads)\n", n, now_[O_SEMA], now_[O_MUTEX], now_[O_FLAG], now_[O_LWMUTEX], now_[O_THREAD]);
  lv_log_line(m, l);
}
static void less(int k) { COUNT_(k, -1); __atomic_add_fetch(&all_, -1, __ATOMIC_RELAXED); }
static int full(void) {
  if (!limit_ || all_ < limit_) return 0;
  const int n = __atomic_add_fetch(&none_, 1, __ATOMIC_RELAXED);
  if (n == 1 || n % 256 == 0) { char m[80]; const int l = snprintf(m, sizeof m, "objects: none left at %d, refused %d so far\n", limit_, n); lv_log_line(m, l); }
  return 1;
}
#define NONE_LEFT ((int)0x80020117)
void lv_objects_begin(const char *path) {
  FILE *f = fopen(path, "r"); int n = 0;
  if (f) { if (fscanf(f, "%d", &n) == 1 && n > 0) limit_ = n; fclose(f); }
  char m[80]; const int l = snprintf(m, sizeof m, "objects: %d at the start, %d at most\n", all_, limit_); lv_log_line(m, l);
}
int lv_objects(int *most) { if (most) *most = most_; return all_; }
extern int __real_sceKernelCreateSema(const char *n, unsigned a, int v, int m, void *o), __real_sceKernelDeleteSema(int u);
extern int __real_sceKernelCreateMutex(const char *n, unsigned a, int v, void *o), __real_sceKernelDeleteMutex(int u);
extern int __real_sceKernelCreateEventFlag(const char *n, int a, int b, void *o), __real_sceKernelDeleteEventFlag(int u);
extern int __real_sceKernelCreateLwMutex(void *w, const char *n, unsigned a, int v, const void *o), __real_sceKernelDeleteLwMutex(void *w);
extern int __real_sceKernelCreateThread(const char *n, void *e, int p, unsigned s, unsigned a, int c, const void *o), __real_sceKernelDeleteThread(int u), __real_sceKernelExitDeleteThread(int s);
int __wrap_sceKernelCreateSema(const char *n, unsigned a, int v, int m, void *o) { if (full()) return NONE_LEFT; const int r = __real_sceKernelCreateSema(n, a, v, m, o); if (r >= 0) more(O_SEMA); return r; }
int __wrap_sceKernelDeleteSema(int u) { const int r = __real_sceKernelDeleteSema(u); if (r >= 0) less(O_SEMA); return r; }
int __wrap_sceKernelCreateMutex(const char *n, unsigned a, int v, void *o) { if (full()) return NONE_LEFT; const int r = __real_sceKernelCreateMutex(n, a, v, o); if (r >= 0) more(O_MUTEX); return r; }
int __wrap_sceKernelDeleteMutex(int u) { const int r = __real_sceKernelDeleteMutex(u); if (r >= 0) less(O_MUTEX); return r; }
int __wrap_sceKernelCreateEventFlag(const char *n, int a, int b, void *o) { if (full()) return NONE_LEFT; const int r = __real_sceKernelCreateEventFlag(n, a, b, o); if (r >= 0) more(O_FLAG); return r; }
int __wrap_sceKernelDeleteEventFlag(int u) { const int r = __real_sceKernelDeleteEventFlag(u); if (r >= 0) less(O_FLAG); return r; }
int __wrap_sceKernelCreateLwMutex(void *w, const char *n, unsigned a, int v, const void *o) { if (full()) return NONE_LEFT; const int r = __real_sceKernelCreateLwMutex(w, n, a, v, o); if (r >= 0) more(O_LWMUTEX); return r; }
int __wrap_sceKernelDeleteLwMutex(void *w) { const int r = __real_sceKernelDeleteLwMutex(w); if (r >= 0) less(O_LWMUTEX); return r; }
int __wrap_sceKernelCreateThread(const char *n, void *e, int p, unsigned s, unsigned a, int c, const void *o) { if (full()) return NONE_LEFT; const int r = __real_sceKernelCreateThread(n, e, p, s, a, c, o); if (r >= 0) more(O_THREAD); return r; }
int __wrap_sceKernelDeleteThread(int u) { const int r = __real_sceKernelDeleteThread(u); if (r >= 0) less(O_THREAD); return r; }
int __wrap_sceKernelExitDeleteThread(int s) { less(O_THREAD); return __real_sceKernelExitDeleteThread(s); }
#else
typedef int lv_objects_none; // (a file with nothing in it isn't C)
#endif
