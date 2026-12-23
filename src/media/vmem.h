#pragma once
// The memory videos play in (vmem.c): the H.264 decoder's own block, and the frames the pictures are
// decoded into and drawn from. Kept from one video to the next; one player has it at a time, and the
// Vita's H.264 hardware, of which there's one too, goes with it.
#include <stdint.h>

#define LV_PICS 24 // (frames at most)
// where a block may be: main memory in one piece (nothing else in the app uses it), video memory, main memory
enum { LV_VM_PIECE = 1, LV_VM_VIDEO = 2, LV_VM_MAIN = 4 };

// 1: it's the caller's until given back. Waited for up to ms: the player before may still be closing.
int lv_vmem_take(int ms);
void lv_vmem_give(void);

// ---- for whoever has it ----
// The decoder's block, `size` bytes or more (*got), in one of the places allowed (LV_VM_...): NULL without room
void *lv_vmem_decoder(uint32_t size, int places, uint32_t *got);
// Frames of `size` bytes in at[], in the places allowed (LV_VM_...): `want` of them (LV_PICS at most)
// where there's room to spare, `least` where there isn't. How many there are.
int lv_vmem_frames(uint8_t **at, int want, int least, uint32_t size, int places);

// ---- for anyone ----
// The video memory it holds let go, when no player has it: 1 if there was any
int lv_vmem_trim(void);
// How much more room `size` bytes of it would take in video memory
uint32_t lv_vmem_lacks(uint32_t size);
