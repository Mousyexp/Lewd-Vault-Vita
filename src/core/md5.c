// See md5.h.
#include "md5.h"
#include "lvcrypt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// (each of the 64 steps written out: twice as quick as going round, and a first sync reads gigabytes)
#define F(x, y, z) ((z) ^ ((x) & ((y) ^ (z))))
#define G(x, y, z) ((y) ^ ((z) & ((x) ^ (y))))
#define H(x, y, z) ((x) ^ (y) ^ (z))
#define I(x, y, z) ((y) ^ ((x) | ~(z)))
#define ST(f, a, b, c, d, k, t, r) a += f(b, c, d) + w[k] + t; a = (a << r | a >> (32 - r)) + b
#define FOUR(f, k1, t1, r1, k2, t2, r2, k3, t3, r3, k4, t4, r4) \
  ST(f, a, b, c, d, k1, t1, r1); ST(f, d, a, b, c, k2, t2, r2); ST(f, c, d, a, b, k3, t3, r3); ST(f, b, c, d, a, k4, t4, r4)
static void blocks(LvMd5 *m, const uint8_t *p, size_t n) {
  uint32_t a = m->a, b = m->b, c = m->c, d = m->d, w[16];
  for (; n; n--, p += 64) {
    const uint32_t a0 = a, b0 = b, c0 = c, d0 = d;
    memcpy(w, p, 64); // (little-endian, as the Vita is and the PC)
    FOUR(F, 0, 0xd76aa478, 7, 1, 0xe8c7b756, 12, 2, 0x242070db, 17, 3, 0xc1bdceee, 22);
    FOUR(F, 4, 0xf57c0faf, 7, 5, 0x4787c62a, 12, 6, 0xa8304613, 17, 7, 0xfd469501, 22);
    FOUR(F, 8, 0x698098d8, 7, 9, 0x8b44f7af, 12, 10, 0xffff5bb1, 17, 11, 0x895cd7be, 22);
    FOUR(F, 12, 0x6b901122, 7, 13, 0xfd987193, 12, 14, 0xa679438e, 17, 15, 0x49b40821, 22);
    FOUR(G, 1, 0xf61e2562, 5, 6, 0xc040b340, 9, 11, 0x265e5a51, 14, 0, 0xe9b6c7aa, 20);
    FOUR(G, 5, 0xd62f105d, 5, 10, 0x02441453, 9, 15, 0xd8a1e681, 14, 4, 0xe7d3fbc8, 20);
    FOUR(G, 9, 0x21e1cde6, 5, 14, 0xc33707d6, 9, 3, 0xf4d50d87, 14, 8, 0x455a14ed, 20);
    FOUR(G, 13, 0xa9e3e905, 5, 2, 0xfcefa3f8, 9, 7, 0x676f02d9, 14, 12, 0x8d2a4c8a, 20);
    FOUR(H, 5, 0xfffa3942, 4, 8, 0x8771f681, 11, 11, 0x6d9d6122, 16, 14, 0xfde5380c, 23);
    FOUR(H, 1, 0xa4beea44, 4, 4, 0x4bdecfa9, 11, 7, 0xf6bb4b60, 16, 10, 0xbebfbc70, 23);
    FOUR(H, 13, 0x289b7ec6, 4, 0, 0xeaa127fa, 11, 3, 0xd4ef3085, 16, 6, 0x04881d05, 23);
    FOUR(H, 9, 0xd9d4d039, 4, 12, 0xe6db99e5, 11, 15, 0x1fa27cf8, 16, 2, 0xc4ac5665, 23);
    FOUR(I, 0, 0xf4292244, 6, 7, 0x432aff97, 10, 14, 0xab9423a7, 15, 5, 0xfc93a039, 21);
    FOUR(I, 12, 0x655b59c3, 6, 3, 0x8f0ccc92, 10, 10, 0xffeff47d, 15, 1, 0x85845dd1, 21);
    FOUR(I, 8, 0x6fa87e4f, 6, 15, 0xfe2ce6e0, 10, 6, 0xa3014314, 15, 13, 0x4e0811a1, 21);
    FOUR(I, 4, 0xf7537e82, 6, 11, 0xbd3af235, 10, 2, 0x2ad7d2bb, 15, 9, 0xeb86d391, 21);
    a += a0; b += b0; c += c0; d += d0;
  }
  m->a = a; m->b = b; m->c = c; m->d = d;
}
void lv_md5_init(LvMd5 *m) { m->a = 0x67452301; m->b = 0xefcdab89; m->c = 0x98badcfe; m->d = 0x10325476; m->n = 0; }
void lv_md5_add(LvMd5 *m, const void *data, size_t n) {
  const uint8_t *p = data;
  const size_t have = m->n & 63;
  m->n += n;
  if (have) {
    const size_t t = 64 - have < n ? 64 - have : n;
    memcpy(m->buf + have, p, t);
    p += t; n -= t;
    if (have + t < 64) return;
    blocks(m, m->buf, 1);
  }
  if (n >= 64) { blocks(m, p, n >> 6); p += n & ~(size_t)63; n &= 63; }
  memcpy(m->buf, p, n);
}
void lv_md5_end(const LvMd5 *m, char hex[33]) {
  LvMd5 e = *m;
  const uint64_t bits = e.n * 8;
  uint8_t pad[72] = {0x80};
  const size_t k = 56 - (e.n & 63) + ((e.n & 63) < 56 ? 0 : 64);
  for (int i = 0; i < 8; i++) pad[k + (size_t)i] = (uint8_t)(bits >> (8 * i));
  lv_md5_add(&e, pad, k + 8);
  const uint32_t v[4] = {e.a, e.b, e.c, e.d};
  for (int i = 0; i < 16; i++) {
    const unsigned x = v[i / 4] >> (8 * (i % 4)) & 255;
    hex[2 * i] = "0123456789abcdef"[x >> 4];
    hex[2 * i + 1] = "0123456789abcdef"[x & 15];
  }
  hex[32] = 0;
}
int lv_md5_file(const char *path, char hex[33], volatile int *cancel) {
  const size_t N = 128 * 1024;
  hex[0] = 0;
  uint8_t *b = malloc(N);
  FILE *f = b ? lv_fopen_big(path, "rb") : NULL;
  if (!f) { free(b); return -1; }
  LvMd5 m;
  lv_md5_init(&m);
  size_t n;
  while ((!cancel || !*cancel) && (n = fread(b, 1, N, f)) > 0) { lv_md5_add(&m, b, n); if (lv_file_rest) lv_file_rest(n); }
  const int ok = !ferror(f) && !(cancel && *cancel);
  fclose(f);
  free(b);
  if (ok) lv_md5_end(&m, hex);
  return ok ? 0 : -1;
}
