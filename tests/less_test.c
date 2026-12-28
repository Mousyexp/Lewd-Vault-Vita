// A decoded picture made what the GPU draws (src/media/less.h): every size, its own, half and a quarter of it, eight to twelve
// bits, every shape its colours come in: each pixel the mean of those it stands for, reckoned here one by one; nothing written
// but what's its own; and how often one's halved to be as big as the screen shows it.
#include "../src/media/less.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static int bad;
#define CHECK(ok, ...) do { if (!(ok)) { printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); bad = 1; } } while (0)
static unsigned r = 3;
static unsigned rnd(void) { return (r = r * 1103515245u + 12345u) >> 12; }
static int val(const uint8_t *p, int pitch, int deep, int x, int y) { return deep ? ((const uint16_t *)(const void *)(p + y * pitch))[x] : p[y * pitch + x]; }
static double mean(const uint8_t *p, int pitch, int deep, int x, int y, int bx, int by) {
  double t = 0;
  for (int j = 0; j < 1 << by; j++) for (int i = 0; i < 1 << bx; i++) t += val(p, pitch, deep, (x << bx) + i, (y << by) + j);
  t /= (double)(1 << (bx + by + deep));
  return t > 255 ? 255 : t;
}
static int one(int w, int h, int cw, int ch, int deep, int by, int grey) {
  LvPlanes s = {.cw = cw, .ch = ch, .deep = deep};
  uint8_t *mem[3] = {0};
  for (int k = 0; k < 3; k++) {
    const int pw = k && cw ? (w + 1) / 2 : w, ph = k && ch ? (h + 1) / 2 : h, pitch = (pw << !!deep) + (int)(rnd() % 3) * 16;
    mem[k] = malloc((size_t)pitch * (size_t)ph); // (no more than it has: read beyond it and it's seen, with the sanitizers)
    for (int y = 0; y < ph; y++) for (int x = 0; x < pitch >> !!deep; x++) {
      const unsigned v = (y / 9 + x / 7) % 5 == 0 ? (1u << (8 + deep)) - 1 : rnd() & ((1u << (8 + deep)) - 1);
      if (deep) ((uint16_t *)(void *)(mem[k] + y * pitch))[x] = (uint16_t)v; else mem[k][y * pitch + x] = (uint8_t)v;
    }
    s.p[k] = mem[k]; s.pitch[k] = pitch;
  }
  if (grey) s.p[1] = s.p[2] = NULL;
  int ow, oh, done = 0;
  lv_less_size(&s, w, h, by, &ow, &oh);
  if (lv_less_can(&s, by) && ow >= 2 && oh >= 2) {
    const int pitch = (ow + 15) & ~15, rows = (oh + 15) & ~15;
    const size_t all = (size_t)pitch * (size_t)rows * 3 / 2;
    uint8_t *out = malloc(all + 32);
    memset(out, 0xA5, all + 32);
    lv_less(out, out + pitch * rows, pitch, rows, ow, oh, &s, by);
    double most = 0, lean = 0;
    long n = 0;
    for (int y = 0; y < rows && y <= oh; y++) for (int x = 0; x < pitch; x++) {
      const double d = out[y * pitch + x] - mean(mem[0], s.pitch[0], deep, x < ow ? x : ow - 1, y < oh ? y : oh - 1, by, by);
      if (fabs(d) > most && !(x >= ow && deep)) most = fabs(d);
      if (x < ow && y < oh) { lean += d; n++; }
    }
    const int bw = (ow + 1) / 2, bh = (oh + 1) / 2;
    for (int y = 0; y < rows / 2 && y <= bh; y++) for (int x = 0; x < pitch / 2; x++) for (int q = 0; q < 2; q++) {
      const int got = out[pitch * rows + y * pitch + 2 * x + q];
      if (grey) { CHECK(got == 128, "a colour in black and white: %d", got); continue; }
      const double d = got - mean(mem[q + 1], s.pitch[q + 1], deep, x < bw ? x : bw - 1, y < bh ? y : bh - 1, by + !cw, by + !ch);
      if (fabs(d) > most && !(x >= bw && deep)) most = fabs(d);
    }
    int past = 0;
    for (size_t k = all; k < all + 32; k++) past += out[k] != 0xA5;
    CHECK(most <= (deep ? 0.95 : 0.5) && !past && (!deep || n < 4000 || fabs(lean / (double)n) < 0.05), "%d x %d, colours %d%d, %d bits, halved %d times: off by up to %.2f, by %.3f on the whole; %d written past its end", w, h, cw, ch, 8 + deep, by, most, lean / (double)n, past);
    free(out);
    done = 1;
  }
  for (int k = 0; k < 3; k++) free(mem[k]);
  return done;
}
int main(void) {
  static const int SIZE[][2] = {{2, 2}, {3, 3}, {16, 16}, {17, 9}, {62, 34}, {64, 64}, {130, 70}, {426, 240}, {427, 241}, {854, 480}, {720, 1280}, {1920, 1080}, {1080, 1920}, {1366, 768}, {2560, 1440}, {3840, 2160}};
  int n = 0;
  for (unsigned k = 0; k < sizeof SIZE / sizeof *SIZE; k++) for (int c = 0; c < 4; c++) for (int deep = 0; deep <= 4; deep += deep ? 2 : 2) for (int by = 0; by < 3; by++) {
    if (SIZE[k][0] > 1100 && (c == 2 || deep == 4)) continue; // (the big ones: enough of them)
    if (SIZE[k][0] >> by > 1920) continue;
    n += one(SIZE[k][0], SIZE[k][1], c & 1, c >> 1, deep, by, 0);
    if (c == 3 && k < 8) n += one(SIZE[k][0], SIZE[k][1], 1, 1, deep, by, 1);
  }
  static const struct { int w, h, by; } AS[] = {{640, 360, 0}, {854, 480, 0}, {1280, 720, 0}, {720, 1280, 0}, {1600, 900, 0}, {1920, 1080, 1}, {1080, 1920, 1}, {1920, 1088, 1}, {1440, 1080, 1}, {1080, 1080, 1}, {1920, 800, 1}, {2560, 1440, 1}, {3840, 2160, 2}, {2160, 3840, 2}, {3840, 1600, 2}, {4096, 2160, 2}, {7680, 4320, 2}, {1080, 1350, 1}, {960, 544, 0}};
  for (unsigned k = 0; k < sizeof AS / sizeof *AS; k++) CHECK(lv_less_by(AS[k].w, AS[k].h) == AS[k].by, "%d x %d: halved %d times", AS[k].w, AS[k].h, lv_less_by(AS[k].w, AS[k].h));
  printf("less: %d kinds and sizes%s\n", n, bad ? ": FAILED" : ", ok");
  return bad;
}
