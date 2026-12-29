// Moving WebP pictures (webpanim.h). A RIFF file: "VP8X" says how big the canvas is, and each "ANMF" is a picture: where it
// goes, how big it is, how long it stands, whether it covers what's under it or lies over it, whether its place is
// cleared after it, and then its own data as a still's (an "ALPH" before it, if it's see-through).
#include "webpanim.h"
#include <stdlib.h>
#include <string.h>
#include <webp/decode.h>

struct LvWebpAnim {
  const uint8_t *b;
  size_t n, at, first; // (the next chunk; the first picture's)
  int w, h;
  int cx, cy, cw, ch;  // (what's cleared before the next: the last one's place, cw 0: nothing)
  uint8_t *px, *over;  // (the canvas; a see-through picture on its way onto it, made when there's one)
};
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static int le24(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16; }
// The next chunk of that name from *at on: its data, *len of it (what's here of it), and *at past it. NULL: none
static const uint8_t *chunk(const uint8_t *b, size_t n, size_t *at, const char *name, size_t *len) {
  while (n >= 8 && *at <= n - 8) {
    const uint8_t *c = b + *at;
    const size_t have = n - *at - 8, l = le32(c + 4), step = l + (l & 1);
    *at = step < have ? *at + 8 + step : n;
    if (memcmp(c, name, 4)) continue;
    *len = l < have ? l : have;
    return c + 8;
  }
  return NULL;
}
int lv_webp_moves(const uint8_t *b, size_t n, int *w, int *h) {
  if (!b || n < 30 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WEBPVP8X", 8) || !(b[20] & 2)) return 0;
  size_t at = 12, l;
  if (!chunk(b, n, &at, "ANMF", &l) || !chunk(b, n, &at, "ANMF", &l)) return 0;
  *w = le24(b + 24) + 1; *h = le24(b + 27) + 1;
  return 1;
}
LvWebpAnim *lv_webpa_open(const uint8_t *b, size_t n) {
  int w, h;
  if (!lv_webp_moves(b, n, &w, &h) || w > 4096 || h > 4096) return NULL;
  LvWebpAnim *a = calloc(1, sizeof *a);
  if (!a || !(a->px = malloc((size_t)w * h * 4))) { free(a); return NULL; }
  a->b = b; a->n = n; a->w = w; a->h = h; a->first = 12;
  lv_webpa_rewind(a);
  return a;
}
static void clear(LvWebpAnim *a, int x, int y, int w, int h) {
  for (int r = 0; r < h; r++) { uint32_t *p = (uint32_t *)(void *)(a->px + ((size_t)(y + r) * a->w + x) * 4); for (int k = 0; k < w; k++) p[k] = 0xff000000u; }
}
void lv_webpa_rewind(LvWebpAnim *a) { a->at = a->first; a->cw = 0; clear(a, 0, 0, a->w, a->h); }
const uint8_t *lv_webpa_px(const LvWebpAnim *a) { return a->px; }
void lv_webpa_close(LvWebpAnim *a) { if (a) { free(a->px); free(a->over); free(a); } }

int lv_webpa_next(LvWebpAnim *a) {
  size_t l = 0;
  const uint8_t *f = chunk(a->b, a->n, &a->at, "ANMF", &l);
  if (!f) return 0;
  if (l <= 16) return -1;
  const int x = le24(f) * 2, y = le24(f + 3) * 2, w = le24(f + 6) + 1, h = le24(f + 9) + 1, ms = le24(f + 12), covers = f[15] >> 1 & 1, goes = f[15] & 1;
  WebPDecoderConfig c;
  if (w > a->w - x || h > a->h - y || !WebPInitDecoderConfig(&c) || WebPGetFeatures(f + 16, l - 16, &c.input) != VP8_STATUS_OK
      || c.input.has_animation || c.input.width != w || c.input.height != h) return -1;
  if (a->cw) { clear(a, a->cx, a->cy, a->cw, a->ch); a->cw = 0; }
  // (what isn't see-through is decoded where it goes. A see-through one comes with its colours already as dark as it's
  //  thin: on black that is what it looks like, and over a picture that much of what's under it is added)
  const int thin = c.input.has_alpha, apart = thin && !covers;
  if (apart && !a->over && !(a->over = malloc((size_t)a->w * a->h * 4))) return -1;
  uint8_t *to = apart ? a->over : a->px + ((size_t)y * a->w + x) * 4;
  const size_t row = (size_t)(apart ? w : a->w) * 4;
  c.output.colorspace = thin ? MODE_rgbA : MODE_RGBA;
  c.output.is_external_memory = 1;
  c.output.u.RGBA.rgba = to; c.output.u.RGBA.stride = (int)row; c.output.u.RGBA.size = row * (size_t)(h - 1) + (size_t)w * 4;
  const VP8StatusCode st = WebPDecode(f + 16, l - 16, &c);
  WebPFreeDecBuffer(&c.output);
  if (st != VP8_STATUS_OK) { if (!apart) clear(a, x, y, w, h); return -1; }
  for (int r = 0; thin && r < h; r++) {
    const uint8_t *s = to + (size_t)r * row;
    uint8_t *d = a->px + ((size_t)(y + r) * a->w + x) * 4;
    for (int k = 0; k < w; k++, s += 4, d += 4) {
      const unsigned left = apart ? 255u - s[3] : 0;
      if (left == 255) continue;
      for (int i = 0; left && i < 3; i++) { const unsigned v = s[i] + (d[i] * left + 127) / 255; d[i] = (uint8_t)(v > 255 ? 255 : v); }
      if (!left && apart) { d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; }
      d[3] = 255;
    }
  }
  if (goes) { a->cx = x; a->cy = y; a->cw = w; a->ch = h; }
  return ms <= 10 ? 100 : ms; // (as browsers show those that say none)
}
