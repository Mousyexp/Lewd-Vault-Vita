// The wide pictures of Episodes and Comics: one made of a poster, and what makes words on one legible.
// Done once to each picture as it comes, on the thread that read it; every card waits for it.
#pragma once
#include "image.h"

// The wide picture (w x h) out of a poster (px, replaced by it): the poster itself pw wide and sharp at the right, its left edge
// running out over `fade` pixels into a dark blur of its own colours. 0, and px as it was: no memory for it.
int lv_wide_made(LvPixels *px, int w, int h, int pw, int fade);

// Darker where words are drawn on it: at the left of an opened card (own: a wide picture as it came, not one made of a poster), at the
// foot of one being watched or of an upright one; the banner runs out into the page's own colour at its left and its foot.
enum { LV_SHADE_CARD, LV_SHADE_WATCHED, LV_SHADE_BANNER, LV_SHADE_TALL };
void lv_wide_shade(LvPixels *px, int what, int own);
