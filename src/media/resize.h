// A picture made smaller, sharp and even: each new pixel is a weighted sum of the old ones round it (a cubic
// curve), where whole old pixels averaged into it were soft, stepped along slanted lines, and thick here and
// thin there when it was only a little smaller. Fed a row at a time, as a decoder gives them: only the few
// rows being mixed are held.
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct LvShrink LvShrink;
// w x h into ow x oh (no bigger than it, either way), written to `out` as its rows come. NULL: no memory.
LvShrink *lv_shrink_new(int w, int h, int ow, int oh, uint8_t *out, size_t ostride);
void lv_shrink_row(LvShrink *s, const uint8_t *rgba); // the next of its rows, RGBA
int lv_shrink_end(LvShrink *s);                       // done with it: how many new rows were made
// A whole one. 0, or -1: no memory.
int lv_shrink(const uint8_t *rgba, size_t stride, int w, int h, uint8_t *out, size_t ostride, int ow, int oh);
