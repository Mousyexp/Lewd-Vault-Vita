// The Vita's own volume, watched (quiet.h).
#include "quiet.h"
#include "../core/threads.h"
#include <psp2/avconfig.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/registrymgr.h>
#include <stdint.h>

int sceAVConfigGetBtVol(int *volume); // (not in the SDK's headers)

static volatile int off, going;
static volatile uint32_t asked; // (when anyone last did, ms)
static uint32_t now_ms(void) { return (uint32_t)(sceKernelGetProcessTimeWide() / 1000); }

// (both libraries are linked so that a Vita without them only says it can't: the sound is as it always was then)
static void look(void) {
  static LvVolumes v = {-1, -1, 0};
  static volatile int in;
  if (__sync_lock_test_and_set(&in, 1)) return;
  int sys = -1, bt = -1;
  if (sceAVConfigGetSystemVol(&sys) < 0 && sceRegMgrGetKeyInt("/CONFIG/SOUND", "main_volume", &sys) < 0) sys = -1;
  if (sceAVConfigGetBtVol(&bt) < 0) bt = -1;
  off = lv_quiet_by(&v, sys, bt);
  __sync_lock_release(&in);
}
static int watch(SceSize n, void *arg) {
  do {
    while (now_ms() - asked < 1000) { look(); sceKernelDelayThread(160000); }
    going = 0; // (asked again just now: it goes on, unless another was started)
  } while (now_ms() - asked < 1000 && !__sync_lock_test_and_set(&going, 1));
  return sceKernelExitDeleteThread(0);
}
void lv_quiet_look(void) { look(); }
int lv_quiet(void) {
  asked = now_ms();
  if (!going && !__sync_lock_test_and_set(&going, 1)) {
    const SceUID t = sceKernelCreateThread("lv_volume", watch, 0x10000100 + 10, 0x1000, 0, SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2, NULL);
    if (t < 0 || sceKernelStartThread(t, 0, NULL) < 0) going = 0;
  }
  return off;
}
