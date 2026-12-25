// Pictures compressed for the GPU: near enough to what they were, and every block at a place of its own.
#include "../src/media/blocks.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static double err(const uint8_t *px) {
  uint8_t b[8], back[64];
  double e = 0;
  lv_block_put(b, px, 16);
  lv_block_get(b, back);
  for (int k = 0; k < 64; k++) { if ((k & 3) == 3) { if (back[k] != 255) return 1e9; } else e += pow(back[k] - px[k], 2); }
  return sqrt(e / 48);
}
int main(void) {
  int bad = 0;
  uint8_t px[64];
  // one colour, two, a slope of colours that go against each other, any at all
  double worst[4] = {0, 0, 0, 0};
  srand(1);
  for (int t = 0; t < 40000; t++) {
    const int kind = t & 3;
    int a[3], b[3];
    for (int c = 0; c < 3; c++) { a[c] = rand() & 255; b[c] = rand() & 255; }
    for (int k = 0; k < 16; k++) for (int c = 0; c < 4; c++) {
      const int u = kind == 0 ? 0 : kind == 1 ? (k * 7 >> 2 & 1) * 6 : (k & 3) + (k >> 2);
      px[k * 4 + c] = c == 3 ? 255 : kind == 3 ? rand() & 255 : (uint8_t)(a[c] + (b[c] - a[c]) * u / 6);
    }
    const double e = err(px);
    if (e > worst[kind]) worst[kind] = e;
  }
  const double most[4] = {4.5, 14, 26, 130};
  for (int k = 0; k < 4; k++) if (worst[k] > most[k]) { printf("kind %d: off by %.1f, at most %.1f\n", k, worst[k], most[k]); bad = 1; }
  // the order: small squares first, y before x (as vitaGL lays them out for the same GPU)
  static const unsigned is[][5] = {{0, 0, 8, 8, 0}, {0, 1, 8, 8, 1}, {1, 0, 8, 8, 2}, {1, 1, 8, 8, 3}, {0, 2, 8, 8, 4}, {2, 0, 8, 8, 8}, {7, 7, 8, 8, 63}, {4, 0, 8, 4, 16}, {0, 4, 4, 8, 16}, {5, 1, 8, 4, 19}};
  for (unsigned k = 0; k < sizeof is / sizeof *is; k++) if (lv_block_at(is[k][0], is[k][1], is[k][2], is[k][3]) != is[k][4]) { printf("block %u, %u of %ux%u at %zu, not %u\n", is[k][0], is[k][1], is[k][2], is[k][3], lv_block_at(is[k][0], is[k][1], is[k][2], is[k][3]), is[k][4]); bad = 1; }
  static const unsigned size[][2] = {{512, 512}, {512, 256}, {64, 512}, {1, 8}};
  for (int s = 0; s < 4; s++) {
    const unsigned w = size[s][0], h = size[s][1];
    uint8_t *there = calloc(w, h);
    for (unsigned y = 0; y < h; y++) for (unsigned x = 0; x < w; x++) { const size_t at = lv_block_at(x, y, w, h); if (at >= (size_t)w * h || there[at]++) { printf("%ux%u: %u, %u isn't alone at %zu\n", w, h, x, y, at); bad = 1; y = h; break; } }
    free(there);
  }
  printf("blocks: %s\n", bad ? "wrong" : "ok");
  return bad;
}
