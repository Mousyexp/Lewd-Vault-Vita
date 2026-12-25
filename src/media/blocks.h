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
