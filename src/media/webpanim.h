// Moving WebP pictures: what a GIF is, from sites that don't make GIFs any more. The file is taken apart here (libwebp's
// own part for that isn't in the app) and each picture of it decoded by libwebp, onto a canvas that's never see-through:
// what shows nothing is black, as behind every picture here.
#ifndef LV_WEBPANIM_H
#define LV_WEBPANIM_H
#include <stddef.h>
#include <stdint.h>

typedef struct LvWebpAnim LvWebpAnim;
// 1 when it moves (two pictures or more; those of it that are here), and its size
int lv_webp_moves(const uint8_t *b, size_t n, int *w, int *h);
// The file stays the caller's, there for as long as this is. It takes 4 bytes a pixel, 8 while a see-through picture is put on
LvWebpAnim *lv_webpa_open(const uint8_t *b, size_t n);
// The next picture onto the canvas: how long it stands, in ms. 0: there's none after it; -1: it can't be read
int lv_webpa_next(LvWebpAnim *a);
const uint8_t *lv_webpa_px(const LvWebpAnim *a); // (R, G, B, 255; as wide as it is, no more)
void lv_webpa_rewind(LvWebpAnim *a);             // (next: the first again)
void lv_webpa_close(LvWebpAnim *a);
#endif
