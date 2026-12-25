// DXT1 (blocks.h). Quick, not the last bit of quality: a video's small pictures, a couple of milliseconds each. The
// two colours a block is mixed from are the ends of the line its pixels lie along, a little in from the furthest.
#include "blocks.h"
#include <string.h>

static unsigned to565(const int *c) { return (unsigned)((c[0] * 31 + 127) / 255) << 11 | (unsigned)((c[1] * 63 + 127) / 255) << 5 | (unsigned)((c[2] * 31 + 127) / 255); }
static void of565(unsigned v, int *c) {
  const int r = (int)(v >> 11), g = (int)(v >> 5 & 63), b = (int)(v & 31);
  c[0] = r << 3 | r >> 2; c[1] = g << 2 | g >> 4; c[2] = b << 3 | b >> 2;
}
void lv_block_put(uint8_t to[8], const uint8_t *rgba, size_t stride) {
  int lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0}, sum[3] = {0, 0, 0}, px[16][3];
  for (int k = 0; k < 16; k++) {
    const uint8_t *p = rgba + (size_t)(k >> 2) * stride + (size_t)(k & 3) * 4;
    for (int c = 0; c < 3; c++) { const int v = px[k][c] = p[c]; if (v < lo[c]) lo[c] = v; if (v > hi[c]) hi[c] = v; sum[c] += v; }
  }
  // (which way the line goes: the colour that varies most, and whether the others rise or fall with it)
  int m = 0;
  for (int c = 1; c < 3; c++) if (hi[c] - lo[c] > hi[m] - lo[m]) m = c;
  int with[3] = {0, 0, 0}, a[3], b[3];
  for (int k = 0; k < 16; k++) for (int c = 0; c < 3; c++) with[c] += (px[k][c] * 16 - sum[c]) / 16 * ((px[k][m] * 16 - sum[m]) / 16);
  for (int c = 0; c < 3; c++) {
    const int in = (hi[c] - lo[c]) >> 4, l = lo[c] + in, h = hi[c] - in;
    a[c] = with[c] < 0 ? l : h; b[c] = with[c] < 0 ? h : l;
  }
  unsigned ca = to565(a), cb = to565(b), pick = 0;
  if (ca < cb) { const unsigned t = ca; ca = cb; cb = t; } // (the greater first: four colours, none of them clear)
  if (ca != cb) {
    of565(ca, a); of565(cb, b);
    const int d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]}, all = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], at0 = b[0] * d[0] + b[1] * d[1] + b[2] * d[2];
    for (int k = 0; k < 16; k++) {
      const int t = (px[k][0] * d[0] + px[k][1] * d[1] + px[k][2] * d[2] - at0) * 6; // (how far along, in sixths of the way)
      pick |= (t >= 5 * all ? 0u : t >= 3 * all ? 2u : t >= all ? 3u : 1u) << (2 * k);
    }
  }
  to[0] = (uint8_t)ca; to[1] = (uint8_t)(ca >> 8); to[2] = (uint8_t)cb; to[3] = (uint8_t)(cb >> 8);
  for (int k = 0; k < 4; k++) to[4 + k] = (uint8_t)(pick >> (8 * k));
}
void lv_block_get(const uint8_t t[8], uint8_t rgba[64]) {
  const unsigned ca = t[0] | (unsigned)t[1] << 8, cb = t[2] | (unsigned)t[3] << 8;
  int c[4][3];
  of565(ca, c[0]); of565(cb, c[1]);
  for (int k = 0; k < 3; k++) {
    c[2][k] = ca > cb ? (2 * c[0][k] + c[1][k]) / 3 : (c[0][k] + c[1][k]) / 2;
    c[3][k] = ca > cb ? (c[0][k] + 2 * c[1][k]) / 3 : 0;
  }
  for (int k = 0; k < 16; k++) {
    const int i = t[4 + (k >> 2)] >> (2 * (k & 3)) & 3;
    for (int j = 0; j < 3; j++) rgba[k * 4 + j] = (uint8_t)c[i][j];
    rgba[k * 4 + 3] = ca <= cb && i == 3 ? 0 : 255;
  }
}
