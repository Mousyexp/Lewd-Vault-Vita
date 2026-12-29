// Pictures to pixels: WebP (the vault's thumbnails and most pictures), JPEG, PNG and AVIF stills, decoded at no
// more than the size they're shown at (decoding a 900 x 1200 thumbnail whole for a 152 px card
// wastes the Vita's time and memory).
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
  uint8_t *rgba; // malloc'd, w * h * 4, rows packed
  int w, h;
} LvPixels;

// Fits inside max_w x max_h (never larger than the picture itself). A JPEG is made that size as it's read: however
// big it is, it's never whole in memory. 0 on success.
int lv_decode(const uint8_t *data, size_t n, int max_w, int max_h, LvPixels *out);
// The same of a file that's still coming, made as it does: a JPEG that can be read from its top down is a picture as
// soon as its last bytes are in. (Any other is waited for first.) more: waits until there are more of its bytes than
// `have`; how many there are then, or 0: it won't come. The bytes there are stay where they are.
typedef struct { const uint8_t *data; size_t all; size_t (*more)(void *u, size_t have); void *u; } LvComing;
int lv_decode_coming(const LvComing *c, int max_w, int max_h, LvPixels *out);
// Whether it's worth it: 1 a JPEG that's read from its top down (its size can be told by now), 0 it isn't one, -1 not known
// from these bytes yet.
int lv_jpeg_flows(const uint8_t *data, size_t n);
// A grey PNG's pixels as they are, a byte each (the app's icons: how much of each pixel is covered).
// malloc'd, w * h, or NULL.
uint8_t *lv_decode_grey(const uint8_t *data, size_t n, int *w, int *h);
// A JPEG of these pixels (saved pictures and their thumbnails: on the Vita a JPEG decodes faster than
// anything else). malloc'd, or NULL.
uint8_t *lv_encode_jpeg(const LvPixels *p, int quality, size_t *n);
// One for the thumbnail cache: its colour kept whole too, not at half the size, so the thin coloured
// lines drawings are full of stay clean on a card.
uint8_t *lv_encode_card(const LvPixels *p, size_t *n);
// A JPEG's size without decoding it: 1 when it is one.
int lv_jpeg_size(const uint8_t *data, size_t n, int *w, int *h);
// A picture's size without decoding it (JPEG, PNG, WebP, AVIF): 1 when known.
int lv_image_size(const uint8_t *data, size_t n, int *w, int *h);
// Rows y0 to y1 of a picture (its own pixels), fitted inside max_w x max_h: a slice of a tall strip,
// without decoding the rest (a webtoon's 700 x 22000 strip whole would be 60 MB). 0 on success.
int lv_decode_rows(const uint8_t *data, size_t n, int y0, int y1, int max_w, int max_h, LvPixels *out);
// A tall picture cut into bands of band_h of its own rows, top to bottom, each fitted to max_w and
// handed to cb (it owns px->rgba; returning non-zero stops). Returns how many bands, or -1.
int lv_decode_bands(const uint8_t *data, size_t n, int band_h, int max_w, int (*cb)(void *ctx, int k, LvPixels *px), void *ctx);
// Where an AVIF's picture is in it (one item, AV1's), and its size: 1, or 0. Its size alone is known from its first few
// kilobytes, too: *from and *len may then be past n.
int lv_avif_item(const uint8_t *data, size_t n, int *w, int *h, size_t *from, size_t *len);
// A JPEG of it (made by avif.c). malloc'd; NULL: it isn't an AVIF, or can't be read.
uint8_t *lv_from_avif(const uint8_t *data, size_t n, size_t *out_n);
// The most a progressive JPEG's compressed coefficients took since the last ask (and reset).
size_t lv_jpeg_store_peak(void);
