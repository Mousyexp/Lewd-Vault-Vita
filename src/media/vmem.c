// The memory videos play in (vmem.h). First of all in the 26 MB of main memory that lies in one piece
// ("PHYCONT"): the H.264 hardware can work in it, the GPU can draw from it, and nothing else in the app
// uses it. So a video leaves the video memory to the pictures, covers and pages, and opens however full
// that is. (It used to take some 40 MB there each time. Once the app had been used for a while that was
// no longer free in one piece, the hardware decoder didn't start, and every video from then on stuttered
// in the system's own player.)
#include "vmem.h"
#include <psp2/gxm.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <string.h>

#ifdef LV_DEBUG
#include <stdio.h>
void lv_log_line(const char *b, int n);
#define LOG(...) do { char lb_[256]; int ln_ = snprintf(lb_, sizeof lb_, __VA_ARGS__); lv_log_line(lb_, ln_); } while (0)
#else
#define LOG(...) do { } while (0)
#endif

#define MB (1024u * 1024u)
// (the frames' blocks: two of 720p in one, four of 480p, one of 1080p. Five of them, 15 MB, leave the
//  decoder of a usual 720p video its 11 in the same piece)
#define SLAB (3 * MB)
#define SLABS 10
#define PIECE_SLABS 5
#define FRAME_STEP 0x40000u // (each frame at a multiple of 256 KB, as those the hardware is known to write to)

typedef struct { SceUID uid; uint8_t *p; uint32_t size; int place, mapped; } Block;
static Block dec, slab[SLABS];
static int nslab;
static volatile int taken;
static volatile uint32_t held; // (all of the blocks' bytes, for whoever hasn't taken the lock: lv_vmem_lacks)
static volatile int64_t given_at; // (when it was last given back: the GPU may be drawing its last frame for a moment yet)

static int64_t now_us(void) { return (int64_t)sceKernelGetProcessTimeWide(); }
static uint32_t up(uint32_t n, uint32_t step) { return (n + step - 1) / step * step; }
static SceKernelFreeMemorySizeInfo left(void) {
  SceKernelFreeMemorySizeInfo i;
  memset(&i, 0, sizeof i);
  i.size = sizeof i;
  if (sceKernelGetFreeMemorySize(&i) < 0) memset(&i, 0, sizeof i);
  return i;
}

// (draw: the GPU will read it)
static int block_new(Block *b, int place, uint32_t size, int draw) {
  size = up(size, place == LV_VM_PIECE ? MB : 0x40000);
  int type = place == LV_VM_PIECE ? SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW : place == LV_VM_VIDEO ? SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW : SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_NC_RW;
  SceUID uid = sceKernelAllocMemBlock(draw ? "lv_pictures" : "lv_avcdec", type, size, NULL);
  if (uid < 0) return 0;
  void *p = NULL;
  if (sceKernelGetMemBlockBase(uid, &p) < 0 || !p || (draw && sceGxmMapMemory(p, size, SCE_GXM_MEMORY_ATTRIB_READ) < 0)) { sceKernelFreeMemBlock(uid); return 0; }
  *b = (Block){uid, p, size, place, draw};
  __sync_add_and_fetch(&held, size);
  LOG("video memory: %u KB %s for %s\n", (unsigned)(size / 1024), place == LV_VM_PIECE ? "in one piece" : place == LV_VM_VIDEO ? "of video memory" : "of main memory", draw ? "pictures" : "the decoder");
  return 1;
}
static void block_free(Block *b) {
  if (!b->p) return;
  if (b->mapped) {
    int64_t wait = given_at + 100000 - now_us(); // (six screens: the last frame drawn from it is long shown)
    if (given_at && wait > 0) sceKernelDelayThread((unsigned)(wait < 100000 ? wait : 100000));
    sceGxmUnmapMemory(b->p);
  }
  sceKernelFreeMemBlock(b->uid);
  __sync_sub_and_fetch(&held, b->size);
  *b = (Block){0};
}
static void slab_drop(int k) { block_free(&slab[k]); slab[k] = slab[--nslab]; slab[nslab] = (Block){0}; }

int lv_vmem_take(int ms) {
  for (int t = 0; __sync_lock_test_and_set(&taken, 1); t += 5) {
    if (t >= ms) return 0;
    sceKernelDelayThread(5000);
  }
  return 1;
}
void lv_vmem_give(void) {
  given_at = now_us();
  __sync_lock_release(&taken);
}

void *lv_vmem_decoder(uint32_t size, int places, uint32_t *got) {
  if (dec.size < size || !(dec.place & places)) {
    block_free(&dec);
    for (int again = 0; again < 2 && !dec.p; again++) {
      if (((places & LV_VM_PIECE) && block_new(&dec, LV_VM_PIECE, size, 0)) || ((places & LV_VM_VIDEO) && block_new(&dec, LV_VM_VIDEO, size, 0))) break;
      while (nslab) slab_drop(nslab - 1); // (a bigger one than usual: the frames, which were there first, make room, and are made again after)
    }
    if (!dec.p) LOG("video memory: no %u KB for the decoder\n", (unsigned)(size / 1024));
  }
  *got = dec.size;
  return dec.p;
}

int lv_vmem_frames(uint8_t **at, int want, int least, uint32_t size, int places) {
  uint32_t each = up(size, FRAME_STEP), one = each > SLAB ? each : SLAB;
  for (int k = nslab - 1; k >= 0; k--) if (slab[k].size < each || !(slab[k].place & places)) slab_drop(k);
  int n = 0, piece = 0;
  for (int k = 0; k < nslab; k++) { n += (int)(slab[k].size / each); piece += slab[k].place == LV_VM_PIECE; }
  if (want > LV_PICS) want = LV_PICS;
  for (int place = LV_VM_PIECE; place <= LV_VM_MAIN; place *= 2) {
    if (!(places & place)) continue;
    while (n < (place == LV_VM_MAIN ? least : want) && nslab < SLABS) {
      // (in video memory: the few it can't do without, as long as the app can still draw; eight where
      //  there's room; more only from what the app doesn't miss: it counts under 32 MB as short)
      if (place == LV_VM_PIECE && piece == PIECE_SLABS) break;
      if (place == LV_VM_VIDEO && (uint32_t)left().size_cdram < one + (n < least ? 9 : n < 8 ? 24 : 40) * MB) break;
      if (!block_new(&slab[nslab], place, one, 1)) break;
      piece += place == LV_VM_PIECE;
      n += (int)(slab[nslab++].size / each);
    }
  }
  n = 0;
  for (int k = 0; k < nslab; k++)
    for (uint32_t o = 0; o + each <= slab[k].size && n < want; o += each) at[n++] = slab[k].p + o;
  return n;
}

int lv_vmem_trim(void) {
  if (__sync_lock_test_and_set(&taken, 1)) return 0;
  int n = 0;
  if (now_us() - given_at > 100000) {
    if (dec.place == LV_VM_VIDEO) { block_free(&dec); n++; }
    for (int k = nslab - 1; k >= 0; k--) if (slab[k].place != LV_VM_PIECE) { slab_drop(k); n++; }
  }
  __sync_lock_release(&taken);
  return n > 0;
}
uint32_t lv_vmem_lacks(uint32_t size) {
  const uint32_t have = held + (uint32_t)left().size_phycont;
  return size > have ? size - have : 0;
}
