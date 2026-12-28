// The decoders' memory (bigmem.c): what the C library gives, and big pieces beside its heap.
#pragma once
#include <stddef.h>
void *lv_malloc(size_t n);
void *lv_memalign(size_t align, size_t n);
int lv_posix_memalign(void **p, size_t align, size_t n);
void *lv_realloc(void *p, size_t n);
void lv_free(void *p);
size_t lv_big_free(void); // (so much of it is left for them now)
void lv_big_spare(int on); // (1: what's decoded is only a preview. More stays free: as much as the app wants (app/memory.c), so that nothing's let go of for it)
