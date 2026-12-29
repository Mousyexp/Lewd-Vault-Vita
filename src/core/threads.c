// Where the app's threads run, and which goes first. The drawing thread has the first of the three
// cores. Every other one, the libraries' own too (FFmpeg's decoders, curl's lookups), is made through
// here (the linker hands every pthread_create over: --wrap in CMakeLists.txt), so none gets in its way:
//   - the app's jobs (pictures read, lists, saves): on the other two cores, after everything else
//   - FFmpeg's decoders: on all three, ahead of the jobs. On the first they get what the drawing leaves.
//     Those of a video that's being made ready to be played (media/ready.c) after everything else instead
//   - the video player's own few put themselves ahead of the drawing (video.c)
// VitaSDK's pthreads start each one a step AHEAD of the drawing thread and on any core, unless it moves
// away by itself: a job that didn't could stop the picture for as long as it worked. And one made
// without saying how, as the libraries do, gets 32 KB of stack, less than some decoders use.
#include "threads.h"
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

static volatile SceUID decode_from, last_from; // (the thread whose new threads are decoders; and one whose are, but last of all)
void lv_threads_decode(int on) {
  const SceUID me = sceKernelGetThreadId();
  if (on == 1) decode_from = me; else if (decode_from == me) decode_from = 0;
  if (on == 2) last_from = me; else if (last_from == me) last_from = 0;
}

int __real_pthread_create(pthread_t *t, const pthread_attr_t *at, void *(*f)(void *), void *arg);
#ifdef LV_STRICT // (the strict kit looks at how much of its stack each one uses: strict.c)
int lv_strict_create(pthread_t *t, const pthread_attr_t *at, void *(*f)(void *), void *arg);
#define CREATE lv_strict_create
#else
#define CREATE __real_pthread_create
#endif

// ---- no frame waits long for a job ----
// A job that's put off its core while it holds a lock (the heap's own, the vault's) keeps it until it gets a core again, and
// behind the decoders that can take half a second: they work flat out after a skip. If it's the drawing thread that wants
// that lock, the whole app stands still, the picture and all its controls. So whenever a frame has been at it for longer
// than it should, the jobs go before the decoders and the downloads until it's done (not before the player's own threads,
// which only hand out the work).
enum { JOBS = 48, LATE_US = 7000 };
static volatile SceUID job[JOBS];     // (their threads, 0: none)
static SceUID raised[JOBS]; static int was[JOBS]; // (whose place was taken up, and where it was)
static volatile unsigned drawing;     // (since when it's at a frame, in us; 0: it isn't)
static int usual;                     // (the drawing thread's own place, as the system counts them)
static int place_of(SceUID t) {
  SceKernelThreadInfo i;
  memset(&i, 0, sizeof i);
  i.size = sizeof i;
  return sceKernelGetThreadInfo(t, &i) >= 0 ? i.currentPriority : -1;
}
static void jobs_first(int on) {
  for (int k = 0; k < JOBS; k++) {
    const SceUID t = on ? flag_get(job[k]) : raised[k];
    if (t <= 0) continue;
    const int at = place_of(t);
    if (on && at > usual + 2 && sceKernelChangeThreadPriority(t, usual - 1) >= 0) { raised[k] = t; was[k] = at; }
    else if (!on) { if (at == usual - 1) sceKernelChangeThreadPriority(t, was[k]); raised[k] = 0; } // (else it chose one for itself meanwhile)
  }
}
static int late_watch(SceSize n, void *a) {
  (void)n; (void)a;
  for (int up = 0;;) {
    sceKernelDelayThread(up ? 1000 : 3000);
    const unsigned at = flag_get(drawing);
    const int late = at && (unsigned)sceKernelGetProcessTimeWide() - at > LATE_US;
    if (late != up) jobs_first(up = late);
  }
  return 0;
}
void lv_draw_begins(void) {
  static int begun;
  const unsigned t = (unsigned)sceKernelGetProcessTimeWide();
  if (!begun) {
    begun = 1;
    usual = place_of(sceKernelGetThreadId());
    const SceUID w = usual > 0 ? sceKernelCreateThread("lv_late", late_watch, LV_PRIO - 28, 0x2000, 0, SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2, NULL) : -1;
    if (w >= 0) sceKernelStartThread(w, 0, NULL);
  }
  flag_set(drawing, t ? t : 1);
}
void lv_draw_ends(void) { flag_set(drawing, 0); }

typedef struct { void *(*f)(void *); void *arg; int decode; } Start;
static void *start(void *p) {
  Start s = *(Start *)p;
  free(p);
  SceUID me = sceKernelGetThreadId();
  sceKernelChangeThreadCpuAffinityMask(me, SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2 | (s.decode ? SCE_KERNEL_CPU_MASK_USER_0 : 0));
  sceKernelChangeThreadPriority(me, LV_PRIO + (s.decode == 1 ? 2 : s.decode ? 9 : 8));
  int k = JOBS;
  if (!s.decode) for (k = 0; k < JOBS; k++) { SceUID none = 0; if (__atomic_compare_exchange_n(&job[k], &none, me, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) break; }
  void *r = s.f(s.arg);
  if (k < JOBS) flag_set(job[k], 0);
  return r;
}
int __wrap_pthread_create(pthread_t *t, const pthread_attr_t *at, void *(*f)(void *), void *arg) {
  Start *s = malloc(sizeof *s);
  if (!s) return __real_pthread_create(t, at, f, arg);
  const SceUID me = sceKernelGetThreadId();
  *s = (Start){f, arg, decode_from > 0 && decode_from == me ? 1 : last_from > 0 && last_from == me ? 2 : 0};
  pthread_attr_t own;
  if (!at) { pthread_attr_init(&own); pthread_attr_setstacksize(&own, 256 * 1024); }
  int r = CREATE(t, at ? at : &own, start, s);
  if (!at) pthread_attr_destroy(&own);
  if (r != 0) free(s);
  return r;
}
