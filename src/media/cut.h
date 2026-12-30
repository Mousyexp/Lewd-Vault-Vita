#pragma once
// Which part of an upright cover a wide picture is cut from, all of its width and `band` of its rows: the first of them.
// Faces are what it's for. They're near the top of a cover, and skin's the colour to go by: of the places from a twentieth to a third
// of the way down, the one with the most of it, one about a sixth of the way down better than the others. (One in black and white,
// or of nothing like skin: that sixth.)
#include "../core/quick.h"
#include <stdint.h>
#define LV_CUT_AT 0.17f
static int lv_cut_from(const uint8_t *rgba, int w, int h, int band) {
  enum { STEPS = 15 };
  const int room = h - band;
  if (room <= 0 || w < 8 || band < 8) return 0;
  float best = -1; int at = (int)(room * LV_CUT_AT);
  for (int s = 0; s < STEPS; s++) {
    const float f = 0.05f + 0.29f * s / (STEPS - 1), off = (f - LV_CUT_AT) / 0.16f;
    const int top = (int)(room * f);
    int skin = 0, all = 0;
    for (int y = top; y < top + band; y += 4) {
      const float mid = 1 - 0.8f * fabsf((y - top) * 2.0f / band - 1); // (what's at its edge is cut through)
      for (int x = w / 10; x < w - w / 10; x += 4, all++) {
        const uint8_t *p = rgba + ((size_t)y * w + x) * 4;
        const int r = p[0], g = p[1], b = p[2];
        if (r > 150 && g > 95 && r - g > 12 && r - g < 90 && g - b > 4 && g - b < 70) skin += (int)(mid * 16);
      }
    }
    const float is = (0.08f + (all ? skin / 16.0f / all : 0)) * (1 - 0.25f * off * off);
    if (is > best) { best = is; at = top; }
  }
  return at;
}
