// Whose turn it is on the Vita's cores (src/core/threads.c): a job that holds the drawing up is let go first, and has its own
// place again after; one that chose a place for itself meanwhile keeps that; decoders are left where they are.
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "player/vita.h"
#include "../src/core/threads.c"

static __thread int me;
static int ids, place[64], bad;
static void check(int ok, const char *what) { if (!ok) { printf("FAIL: %s\n", what); bad = 1; } }
SceUID sceKernelGetThreadId(void) { if (!me) { me = __atomic_add_fetch(&ids, 1, __ATOMIC_ACQ_REL); if (!flag_get(place[me])) flag_set(place[me], 160); } return me; }
int sceKernelChangeThreadPriority(SceUID t, int p) { if (t <= 0 || t >= 64 || !flag_get(place[t])) return -1; flag_set(place[t], p >= 0x10000000 ? 160 + (p - LV_PRIO) : p); return 0; }
int sceKernelChangeThreadCpuAffinityMask(SceUID t, int m) { return 0; }
int sceKernelGetThreadInfo(SceUID t, SceKernelThreadInfo *i) { if (t <= 0 || t >= 64 || !flag_get(place[t])) return -1; i->currentPriority = flag_get(place[t]); return 0; }
uint64_t sceKernelGetProcessTimeWide(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000 + (uint64_t)t.tv_nsec / 1000; }
int sceKernelDelayThread(unsigned us) { usleep(us); return 0; }
static int (*watching)(SceSize, void *);
static void *watcher(void *a) { watching(0, NULL); return NULL; }
SceUID sceKernelCreateThread(const char *n, int (*f)(SceSize, void *), int p, int s, int a, int c, void *o) { watching = f; return 60; }
int sceKernelStartThread(SceUID t, SceSize n, void *a) { pthread_t w; return pthread_create(&w, NULL, watcher, NULL); }
int __real_pthread_create(pthread_t *t, const pthread_attr_t *at, void *(*f)(void *), void *arg) { return pthread_create(t, at, f, arg); }

static int stop, own; static int who[4];
static void *works(void *a) { // (its number, and at it until it's told)
  const int k = (int)(intptr_t)a;
  flag_set(who[k], sceKernelGetThreadId());
  while (!flag_get(stop)) { if (k == 2 && flag_get(own)) { sceKernelChangeThreadPriority(sceKernelGetThreadId(), LV_PRIO - 4); flag_set(own, 0); } usleep(500); }
  flag_set(place[who[k]], 0);
  return NULL;
}
static int comes(int k, int to) { for (int n = 0; n < 1000 && flag_get(place[who[k]]) != to; n++) usleep(500); return flag_get(place[who[k]]) == to; }
int main(void) {
  pthread_t t[4];
  sceKernelGetThreadId();
  for (int k = 0; k < 4; k++) {
    if (k == 3) lv_threads_decode(1);
    check(__wrap_pthread_create(&t[k], NULL, works, (void *)(intptr_t)k) == 0, "begun");
    lv_threads_decode(0);
  }
  for (int k = 0; k < 4; k++) { while (!flag_get(who[k])) usleep(200); check(comes(k, k == 3 ? 162 : 168), "each in its own place"); }
  for (int f = 0; f < 5; f++) { lv_draw_begins(); usleep(1500); lv_draw_ends(); usleep(3000); }
  check(comes(0, 168) && !raised[0] && !raised[1], "frames in time: nothing moves");
  lv_draw_begins();
  check(comes(0, 159) && comes(1, 159) && comes(2, 159), "a late frame: the jobs first");
  check(flag_get(place[who[3]]) == 162, "and the decoders where they are");
  flag_set(own, 1);
  check(comes(2, 156), "one chooses its own place");
  lv_draw_ends();
  check(comes(0, 168) && comes(1, 168), "the frame done: back where they were");
  usleep(5000);
  check(flag_get(place[who[2]]) == 156, "what one chose itself stays");
  flag_set(stop, 1);
  for (int k = 0; k < 4; k++) pthread_join(t[k], NULL);
  int left = 0;
  for (int k = 0; k < JOBS; k++) left += job[k] != 0;
  check(!left, "those that ended are forgotten");
  lv_draw_begins(); usleep(20000); lv_draw_ends(); usleep(5000);
  if (!bad) printf("threads: all passed\n");
  return bad;
}
