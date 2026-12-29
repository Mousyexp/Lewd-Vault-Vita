// A show's name as the show itself writes it: its logo, a picture that's clear round its letters (a PNG or a WebP),
// made to fit a banner. And what a logo has in common with a name lettered here (letter.c).
#pragma once
#include "image.h"

// How its colours lie in a picture: the strongest one of it, 0xRRGGBB, bright enough to letter with; `none`, when it has none to speak of
unsigned lv_tint_of(const uint8_t *rgba, int w, int h, unsigned none);

// Trimmed to its letters, and as large as fits into w x h, at the left and the foot of it: a picture of just that size, clear
// where there's nothing. One too dark for a dark page is given a light rim. -1: it can't be read, it isn't clear
// anywhere (a poster, a photo), or there's next to nothing on it.
int lv_mark(const uint8_t *file, size_t n, int w, int h, LvPixels *out);
// (how wide and high the letters of the last one, or of a lettered one, came out: what's drawn on the clear picture)
void lv_mark_box(const LvPixels *px, int *x, int *y, int *w, int *h);

// ----- for letter.c -----
// A plane of how much each pixel is covered, blurred: three passes of a box r either way. tmp: as large, for its use
void lv_blur(uint8_t *a, int w, int h, int r, uint8_t *tmp);
// A colour laid over (or, under: 1, put below) what's there, as much as `a` says, dx, dy along. px: colour already times its cover
void lv_lay(uint8_t *px, const uint8_t *a, int w, int h, int dx, int dy, unsigned rgb, int much, int under);
void lv_unpremultiply(uint8_t *px, size_t n); // (as it's drawn: each colour whole, beside its cover)
