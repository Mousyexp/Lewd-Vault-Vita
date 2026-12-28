// Pictures compressed for the GPU: near enough to what they were, and every block at a place of its own. And a video's
// pictures made small for that (media/small.h): each pixel the mean of the part of the big one it stands for.
#include "../src/media/blocks.h"
#include "../src/media/small.h"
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
// ---- made small ----
// (a picture as a video might have: slopes, thin lines, spots, two colours that go their own ways)
static double wave(double x, double y, int c, double t) {
  return 128 + 60 * sin((x * (0.021 + 0.007 * c) + y * 0.013) + t) + 40 * sin(x * 0.11 * (c + 1) - y * 0.17 + 2 * t) * (c == 0) + ((int)(x / 7 + y / 11 + t * 9) % 9 == 0 ? 25 : 0);
}
typedef struct { int w, h; uint8_t *y, *u, *v, *uv; } Big;
// (the same picture in ten bits, its colours as wide or as high as it is: it must come out the same but for a hair)
static int other_kinds(const Big *b, int w, int h, const uint8_t *as) {
  const int W = b->w, H = b->h, cw = (W + 1) / 2, ch = (H + 1) / 2;
  int bad = 0;
  uint8_t *work = calloc(1, LV_SMALL_ROOM(W)), *one = malloc((size_t)(w * h * 3));
  for (int way = 1; way < 8; way++) {
    const int deep = way & 1 ? 2 : 0, wide = way >> 1 & 1, high = way >> 2, pw = wide ? W : cw, ph = high ? H : ch, by = deep ? 2 : 1;
    uint8_t *p[3];
    for (int c = 0; c < 3; c++) {
      const int nw = c ? pw : W, nh = c ? ph : H;
      p[c] = malloc((size_t)(nw * nh * by));
      for (int y = 0; y < nh; y++) for (int x = 0; x < nw; x++) {
        const int v = c == 0 ? b->y[y * W + x] : (c == 1 ? b->u : b->v)[(high ? y / 2 : y) * cw + (wide ? x / 2 : x)];
        if (deep) ((uint16_t *)(void *)p[c])[y * nw + x] = (uint16_t)(v << 2 | (x & 3)); else p[c][y * nw + x] = (uint8_t)v;
      }
    }
    const LvWhole s = {.y = p[0], .u = p[1], .v = p[2], .yp = W * by, .cp = pw * by, .w = W, .h = H, .deep = deep, .wide = wide, .high = high};
    const LvSmall d = {one, one + w * h, one + 2 * w * h, w, h};
    lv_small(&s, &d, work);
    for (int c = 0; c < 3; c++) {
      double off = 0;
      for (int j = 0; j < w * h; j++) off += abs(one[c * w * h + j] - as[c * w * h + j]);
      if (off / (w * h) > (c ? 1.5 : 2.5)) { printf("%dx%d to %dx%d, kind %d: plane %d is off by %.2f\n", W, H, w, h, way, c, off / (w * h)); bad = 1; }
      free(p[c]);
    }
  }
  free(work); free(one);
  return bad;
}
static Big big(int w, int h, double t) {
  const int cw = (w + 1) / 2, ch = (h + 1) / 2;
  Big b = {w, h, malloc((size_t)(w * h)), malloc((size_t)(cw * ch)), malloc((size_t)(cw * ch)), malloc((size_t)(cw * ch * 2))};
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) b.y[y * w + x] = (uint8_t)fmin(255, fmax(0, wave(x, y, 0, t)));
  for (int y = 0; y < ch; y++) for (int x = 0; x < cw; x++) { b.u[y * cw + x] = b.uv[(y * cw + x) * 2] = (uint8_t)wave(x * 2, y * 2, 1, t); b.v[y * cw + x] = b.uv[(y * cw + x) * 2 + 1] = (uint8_t)wave(x * 2, y * 2, 2, t); }
  return b;
}
static void let(Big *b) { free(b->y); free(b->u); free(b->v); free(b->uv); }
static double mean(const uint8_t *p, int pw, int ph, double x0, double y0, double x1, double y1) {
  double s = 0, w = 0;
  if (x1 - x0 < 1 || y1 - y0 < 1) return -1;
  for (int y = (int)y0; y < y1 && y < ph; y++) for (int x = (int)x0; x < x1 && x < pw; x++) {
    const double a = (fmin(x1, x + 1) - fmax(x0, x)) * (fmin(y1, y + 1) - fmax(y0, y));
    if (a > 0) { s += a * p[y * pw + x]; w += a; }
  }
  return s / w;
}
static int small(void) {
  static const int is[][4] = {{1280, 720, 256, 144}, {1280, 720, 84, 144}, {640, 360, 256, 144}, {1920, 1080, 256, 144}, {720, 1280, 84, 148}, {854, 480, 340, 192}, {322, 180, 340, 192}, {321, 181, 148, 84}, {3840, 2160, 128, 72}, {720, 1858, 56, 144}, {180, 320, 128, 228}, {16, 16, 48, 48}, {4096, 64, 56, 28}};
  int bad = 0;
  for (unsigned k = 0; k < sizeof is / sizeof *is; k++) {
    const int W = is[k][0], H = is[k][1], w = is[k][2], h = is[k][3], cw = (W + 1) / 2, ch = (H + 1) / 2;
    Big b = big(W, H, k);
    uint8_t *to[3], *work = calloc(1, LV_SMALL_ROOM(W)), *one = malloc((size_t)(w * h * 3));
    for (int how = 0; how < 3; how++) { // (its colours apart; in one; in one and read slowly)
      const LvWhole s = {b.y, how ? b.uv : b.u, how ? NULL : b.v, W, how ? cw * 2 : cw, W, H, how == 2};
      const LvSmall d = {one, one + w * h, one + 2 * w * h, w, h};
      memset(one, 77, (size_t)(w * h * 3));
      for (int c = 0; c < 3; c++) to[c] = one + c * w * h;
      lv_small(&s, &d, work); lv_small(&s, &d, work);
      if (!how && W >= w * 2 && H >= h * 2) bad |= other_kinds(&b, w, h, one);
      const double kx = (double)W / w, ky = (double)H / h, each = fmin(kx, ky), x0 = (W - w * each) / 2, y0 = (H - h * each) / 2;
      double off[3] = {0, 0, 0}, worst = 0;
      long n = 0;
      for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) for (int c = 0; c < 3; c++) {
        const double z = c ? 0.5 : 1, m = mean(c == 0 ? b.y : c == 1 ? b.u : b.v, c ? cw : W, c ? ch : H, (x0 + x * each) * z, (y0 + y * each) * z, (x0 + (x + 1) * each) * z, (y0 + (y + 1) * each) * z), e = fabs(m - to[c][y * w + x]);
        if (m < 0) continue; // (made bigger: between its pixels)
        off[c] += e; if (e > worst) worst = e; n += !c;
      }
      // (read slowly, or a great many to a pixel: only some of its rows are looked at)
      const double most = each > 14 ? 9 : how && each > 3 ? 7 : 1.2;
      if (n && (off[0] / n > most || off[1] / n > most || off[2] / n > most)) { printf("%dx%d to %dx%d, way %d: off by %.2f, %.2f, %.2f in the mean, %.0f at most\n", W, H, w, h, how, off[0] / n, off[1] / n, off[2] / n, worst); bad = 1; }
    }
    // (one colour stays that colour, to the last bit; as RGBA it comes near)
    memset(b.y, 99, (size_t)(W * H)); memset(b.u, 201, (size_t)(cw * ch)); memset(b.v, 14, (size_t)(cw * ch));
    const LvWhole s = {b.y, b.u, b.v, W, cw, W, H, 0};
    const LvSmall d = {one, one + w * h, one + 2 * w * h, w, h};
    lv_small(&s, &d, work);
    for (int j = 0; j < w * h; j++) if (one[j] != 99 || one[w * h + j] != 201 || one[2 * w * h + j] != 14) { printf("%dx%d to %dx%d: one colour isn't, at %d\n", W, H, w, h, j); bad = 1; break; }
    uint8_t *rgba = malloc((size_t)(W * H * 4));
    for (int j = 0; j < W * H; j++) { rgba[j * 4] = 200; rgba[j * 4 + 1] = 100; rgba[j * 4 + 2] = 50; rgba[j * 4 + 3] = 255; }
    const LvWhole r = {rgba, NULL, NULL, W * 4, 0, W, H, 1};
    lv_small(&r, &d, work);
    LvLook *l = lv_look_new(w, h);
    uint8_t px[64];
    lv_look_next(l, one, one + w * h, one + 2 * w * h, 0, 1, 0);
    lv_block_get(lv_look_blocks(l) + (w * h / 32) * 8, px);
    if (abs(px[0] - 200) > 5 || abs(px[1] - 100) > 5 || abs(px[2] - 50) > 5) { printf("%dx%d as RGBA: %d %d %d\n", W, H, px[0], px[1], px[2]); bad = 1; }
    lv_look_free(l); free(rgba); free(one); free(work); let(&b);
  }
  return bad;
}
// ---- one after another, in blocks ----
static int look(void) {
  enum { W = 640, H = 360, w = 256, h = 144, N = 12 };
  int bad = 0;
  LvLook *l = lv_look_new(w, h);
  uint8_t *work = calloc(1, LV_SMALL_ROOM(W)), *one = malloc(w * h * 3), *was = calloc(1, w * h / 2), *tex = malloc(512 * 1024);
  for (int full = 0; full < 4; full++) for (int k = 0; k < N; k++) {
    Big b = big(W, H, k / 3 * 0.02); // (it moves at every third)
    if (k > 8) for (int y = 100; y < 180; y++) memset(b.y + y * W + 200, 20 * k, 130); // (and something appears)
    const LvWhole s = {b.y, b.u, b.v, W, W / 2, W, H, 0};
    const LvSmall d = {one, one + w * h, one + 2 * w * h, w, h};
    lv_small(&s, &d, work);
    memcpy(was, lv_look_blocks(l), w * h / 2);
    const int made = lv_look_next(l, one, d.u, d.v, full & 1, full >> 1, k == 0), all = w * h / 16;
    int n = 0;
    double e = 0;
    for (int j = 0; j < all; j++) {
      const int new = lv_look_changed(l)[j >> 3] >> (j & 7) & 1;
      uint8_t px[64];
      n += new;
      if (!new && memcmp(was + j * 8, lv_look_blocks(l) + j * 8, 8)) { printf("picture %d: block %d isn't as it was\n", k, j); bad = 1; }
      lv_block_get(lv_look_blocks(l) + j * 8, px);
      for (int q = 0; q < 16; q++) {
        const int at = j / (w / 4) * 4 * w + j % (w / 4) * 4 + (q >> 2) * w + (q & 3);
        const double Y = full >> 1 ? one[at] : (one[at] - 16) * 255 / 219., z = full >> 1 ? 1 : 255 / 224., U = (d.u[at] - 128) * z, V = (d.v[at] - 128) * z;
        const double c[3] = {Y + (full & 1 ? 1.5748 : 1.402) * V, Y - (full & 1 ? 0.1873 : 0.3441) * U - (full & 1 ? 0.4681 : 0.7141) * V, Y + (full & 1 ? 1.8556 : 1.772) * U};
        for (int i = 0; i < 3; i++) e += pow(fmin(255, fmax(0, c[i])) - px[q * 4 + i], 2);
        if (px[q * 4 + 3] != 255) { printf("picture %d: block %d has a hole\n", k, j); bad = 1; }
      }
    }
    const double db = 10 * log10(255. * 255 / (e / (w * h * 3)));
    if (n != made || (k == 0 && made != all) || (k == 1 && made != 0) || (k == 9 && (made < 100 || made > all * 9 / 10)) || db < 29) { printf("picture %d of kind %d: %d blocks made, %d said to be, %.1f dB\n", k, full, made, n, db); bad = 1; }
    let(&b);
    // (each of them at its place in the texture)
    const int x = 4 * (k * 13 % 100), y = 4 * (k * 31 % 200);
    memset(tex, 0, 512 * 1024);
    lv_blocks_into(tex, 1024, x, y, lv_look_blocks(l), w, h);
    for (int j = 0; j < all; j++) if (memcmp(tex + lv_block_at((unsigned)(x / 4 + j % (w / 4)), (unsigned)(y / 4 + j / (w / 4)), 256, 256) * 8, lv_look_blocks(l) + j * 8, 8)) { printf("picture %d: block %d isn't at its place\n", k, j); bad = 1; break; }
  }
  lv_look_free(l); free(work); free(one); free(was); free(tex);
  return bad | (lv_look_new(6, 8) != NULL) | (lv_look_new(1028, 8) != NULL);
}
// a video that lies in its file, stood up: each pixel where a quarter turn puts it, and the one way undoes the other
static int turned(void) {
  enum { W = 12, H = 8 };
  uint8_t a[3 * W * H], b[3 * W * H], c[3 * W * H];
  for (int k = 0; k < 3 * W * H; k++) a[k] = (uint8_t)(k * 37 + k / 7);
  const LvSmall lies = {a, a + W * H, a + 2 * W * H, W, H}, up = {b, b + W * H, b + 2 * W * H, H, W}, back = {c, c + W * H, c + 2 * W * H, W, H};
  int bad = 0;
  for (int way = -1; way <= 1; way += 2) {
    memset(b, 0, sizeof b); memset(c, 0, sizeof c);
    lv_small_turn(&lies, &up, way);
    for (int q = 0; q < H; q++) for (int p = 0; p < W; p++) bad |= lies.v[q * W + p] != (way > 0 ? up.v[p * H + H - 1 - q] : up.v[(W - 1 - p) * H + q]);
    lv_small_turn(&up, &back, -way);
    bad |= memcmp(a, c, sizeof a) != 0;
  }
  if (bad) printf("blocks: turned: not where they belong\n");
  return bad;
}
int main(void) {
  int bad = small() | look() | turned();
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
  const double most[4] = {4.5, 5, 18, 95};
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
