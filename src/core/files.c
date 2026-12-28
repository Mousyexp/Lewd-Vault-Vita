// Two threads never get the same open file.
// VitaSDK's C library keeps every open FILE in one list, and gives them out and takes them back with no lock:
// its own (__sfp_lock_acquire) does nothing. Two threads calling fopen at the same moment could both be given the
// same one: the first to close it closed the other's file too, and their memory was let go twice. It was rare (one start
// in some eighty in the emulator, right at the start, where the most files are opened at once), and ended the app.
// The linker hands these three over (--wrap in CMakeLists.txt), for the libraries' files as well. Only the list is
// locked, never the opening itself, which takes the memory card a while.
#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#define REST() sceKernelDelayThread(20)
#else
#include <sched.h>
#define REST() sched_yield()
#endif

void *__real___sfp(void *reent);
void *__wrap___sfp(void *reent);
void __wrap___sfp_lock_acquire(void);
void __wrap___sfp_lock_release(void);

// (a flag, not one of the system's locks: files are opened before anything could have made one. It's held for some
//  tens of instructions; whoever finds it taken lets the others run, so one of a lower priority gets to give it back)
static int taken;
void __wrap___sfp_lock_acquire(void) { while (__atomic_exchange_n(&taken, 1, __ATOMIC_ACQUIRE)) REST(); }
void __wrap___sfp_lock_release(void) { __atomic_store_n(&taken, 0, __ATOMIC_RELEASE); }
// (a free one of the list, marked as taken when it's returned)
void *__wrap___sfp(void *reent) {
  __wrap___sfp_lock_acquire();
  void *f = __real___sfp(reent);
  __wrap___sfp_lock_release();
  return f;
}
