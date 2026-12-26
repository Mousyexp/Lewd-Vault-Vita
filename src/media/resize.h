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

// The same for a picture in planes, as a JPEG or a WebP keeps it: its brightness, and its colour (blueness, redness),
// mostly in fewer samples. Each is made the new size on its own (bigger too, when colour has fewer), then they're
// turned into RGBA, a row at a time: much less work than RGBA all the way, and the whole picture is never held.
typedef struct LvPlanes LvPlanes;
typedef struct { int w, h; double sw, sh; int step; } LvPlane; // w x h samples; the picture is sw x sh of them (the last one can stand half outside it); step: the most rows of it given at once
// n: 1 (grey) or 3; video: levels from 16 to 235 (WebP), not 0 to 255 (JPEG). NULL: no memory.
LvPlanes *lv_planes_new(int n, const LvPlane *p, int video, int ow, int oh, uint8_t *out, size_t ostride);
void lv_planes_feed(LvPlanes *s, const uint8_t *const at[3], const size_t stride[3], const int rows[3]); // the next rows of each
int lv_planes_end(LvPlanes *s); // done with it: how many new rows were made
