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
#include <pthread.h>
#include <stdlib.h>

static volatile SceUID decode_from, last_from; // (the thread whose new threads are decoders; and one whose are, but last of all)
void lv_threads_decode(int on) {
  const SceUID me = sceKernelGetThreadId();
  if (on == 1) decode_from = me; else if (decode_from == me) decode_from = 0;
  if (on == 2) last_from = me; else if (last_from == me) last_from = 0;
}

int __real_pthread_create(pthread_t *t, const pthread_attr_t *at, void *(*f)(void *), void *arg);

typedef struct { void *(*f)(void *); void *arg; int decode; } Start;
static void *start(void *p) {
  Start s = *(Start *)p;
  free(p);
  SceUID me = sceKernelGetThreadId();
  sceKernelChangeThreadCpuAffinityMask(me, SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2 | (s.decode ? SCE_KERNEL_CPU_MASK_USER_0 : 0));
  sceKernelChangeThreadPriority(me, LV_PRIO + (s.decode == 1 ? 2 : s.decode ? 9 : 8));
  return s.f(s.arg);
}
int __wrap_pthread_create(pthread_t *t, const pthread_attr_t *at, void *(*f)(void *), void *arg) {
  Start *s = malloc(sizeof *s);
  if (!s) return __real_pthread_create(t, at, f, arg);
  const SceUID me = sceKernelGetThreadId();
  *s = (Start){f, arg, decode_from > 0 && decode_from == me ? 1 : last_from > 0 && last_from == me ? 2 : 0};
  pthread_attr_t own;
  if (!at) { pthread_attr_init(&own); pthread_attr_setstacksize(&own, 256 * 1024); }
  int r = __real_pthread_create(t, at ? at : &own, start, s);
  if (!at) pthread_attr_destroy(&own);
  if (r != 0) free(s);
  return r;
}
