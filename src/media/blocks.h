#pragma once
// Pictures as the Vita's GPU reads them by itself, compressed: DXT1 (it calls it UBC1), 4 by 4 pixels in eight
// bytes, an eighth of what they take as RGBA. The blocks lie in the order the GPU wants them ("swizzled").
#include <stddef.h>
#include <stdint.h>

// where block (x, y) of a texture bw by bh blocks lies (powers of two): the bits of y and x in turn, y's first
static inline size_t lv_block_at(unsigned x, unsigned y, unsigned bw, unsigned bh) {
  const unsigned least = bw < bh ? bw : bh;
  size_t at = 0;
  unsigned bit = 0, k = 1;
  for (; k < least; k <<= 1, bit += 2) at |= (size_t)((y & k) != 0) << bit | (size_t)((x & k) != 0) << (bit + 1);
  return at | (size_t)((bw > bh ? x : y) / least) << bit; // (the longer side: one such square after another)
}
// 4 by 4 pixels of RGBA (stride: bytes from one row to the next) as one block
void lv_block_put(uint8_t to[8], const uint8_t *rgba, size_t stride);
// ... and back
void lv_block_get(const uint8_t b[8], uint8_t rgba[64]);

// ---- a video's small pictures, one after another (small.h) ----
struct LvLook;
typedef struct LvLook LvLook; // (the last one, block by block: one that looks the same in the next isn't made again)
LvLook *lv_look_new(int w, int h); // (w and h in fours, up to 1024. NULL: no memory)
void lv_look_free(LvLook *l);
// The next one: YUV, a colour for every pixel, rows without a gap. hd, full: its colours as BT.709 has them (else BT.601), and all the way from 0 to 255 (else 16 to 235).
// anew: all of its blocks. How many were made
int lv_look_next(LvLook *l, const uint8_t *y, const uint8_t *u, const uint8_t *v, int hd, int full, int anew);
const uint8_t *lv_look_blocks(const LvLook *l);  // (its w / 4 * h / 4 blocks, row by row, eight bytes each)
const uint8_t *lv_look_changed(const LvLook *l); // (a bit for each, the lowest first: made this time)
// A picture's blocks into a texture of `side` by `side` pixels, its corner at pixel (x, y): all in fours
void lv_blocks_into(uint8_t *tex, int side, int x, int y, const uint8_t *blocks, int w, int h);
