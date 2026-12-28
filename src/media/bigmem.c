// The decoders' memory: FFmpeg and dav1d are built to ask here (tools/build-ffmpeg.sh). What's small comes from the
// C heap, as before. A megabyte and more is a block of main memory of its own, beside the heap: a picture of a 4K
// video is 12 MB and its decoder keeps eight of them, and the heap is the app's (app/base.c), 128 MB in all.
// Never the last there is: some stays free for the textures that don't fit in video memory, and past that it's "no
// memory", which both of them can take.
#include "bigmem.h"
#include <malloc.h>
#include <psp2/kernel/sysmem.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define BIG (1u << 20)
#define PAGE 4096u
#define LEFT (24u << 20)
#define LEFT_SPARE (44u << 20)
enum { BLOCKS = 160 };
static struct { void *p; size_t n; SceUID uid; } blk[BLOCKS];
static int nblk;
static pthread_mutex_t bmx = PTHREAD_MUTEX_INITIALIZER;

static size_t main_free(void) {
  SceKernelFreeMemorySizeInfo i;
  memset(&i, 0, sizeof i);
  i.size = sizeof i;
  return sceKernelGetFreeMemorySize(&i) < 0 || i.size_user < 0 ? 0 : (size_t)i.size_user;
}
size_t lv_big_free(void) { const size_t n = main_free(); return n > LEFT ? n - LEFT : 0; }

static volatile int spare;
void lv_big_spare(int on) { spare = on; }

static void *big_new(size_t n) {
  void *p = NULL;
  n = (n + PAGE - 1) & ~(size_t)(PAGE - 1);
  if (main_free() < n + (spare ? LEFT_SPARE : LEFT)) return NULL;
  const SceUID uid = sceKernelAllocMemBlock("lv_decode", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, (SceSize)n, NULL);
  if (uid < 0) return NULL;
  int kept = 0;
  if (sceKernelGetMemBlockBase(uid, &p) >= 0 && p) {
    pthread_mutex_lock(&bmx);
    if (nblk < BLOCKS) { blk[nblk].p = p; blk[nblk].n = n; blk[nblk++].uid = uid; kept = 1; }
    pthread_mutex_unlock(&bmx);
  }
  if (!kept) { sceKernelFreeMemBlock(uid); return NULL; }
  return p;
}
// (how long the block at p is, 0: it's none of them; gone: let go of)
static size_t big_at(void *p, int gone) {
  size_t n = 0;
  SceUID uid = -1;
  if (!p || (uintptr_t)p & (PAGE - 1)) return 0; // (each starts on a page: nearly all of the heap's don't)
  pthread_mutex_lock(&bmx);
  for (int k = 0; k < nblk && !n; k++)
    if (blk[k].p == p) { n = blk[k].n; if (gone) { uid = blk[k].uid; blk[k] = blk[--nblk]; } }
  pthread_mutex_unlock(&bmx);
  if (uid >= 0) sceKernelFreeMemBlock(uid);
  return n;
}

void *lv_memalign(size_t align, size_t n) {
  void *p = n >= BIG && align <= PAGE ? big_new(n) : NULL;
  return p ? p : memalign(align, n);
}
void *lv_malloc(size_t n) { return lv_memalign(16, n); }
int lv_posix_memalign(void **p, size_t align, size_t n) { return (*p = lv_memalign(align, n)) || !n ? 0 : 12; } // (ENOMEM)
void lv_free(void *p) { if (!big_at(p, 1)) free(p); }
void *lv_realloc(void *p, size_t n) {
  const size_t had = big_at(p, 0);
  if (!had) return realloc(p, n);
  if (n && n <= had && n > had / 2) return p;
  void *q = n ? lv_malloc(n) : NULL;
  if (q) memcpy(q, p, n < had ? n : had);
  if (q || !n) lv_free(p);
  return q;
}
