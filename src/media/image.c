#include "image.h"
#include "resize.h"
#include <png.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <jpeglib.h>
#include <jerror.h>
#include <webp/decode.h>

static void fit(int w, int h, int max_w, int max_h, int *ow, int *oh) {
  double s = 1.0;
  if (w > max_w) s = (double)max_w / w;
  if (h * s > max_h) s = (double)max_h / h;
  *ow = (int)(w * s + 0.5);
  *oh = (int)(h * s + 0.5);
  if (*ow < 1) *ow = 1;
  if (*oh < 1) *oh = 1;
}

// A decoded picture (w x h, freed or handed on) as the ow x oh one asked for: 0, or -1 with no memory for it
static int sized(uint8_t *buf, int w, int h, int ow, int oh, LvPixels *out) {
  if (w != ow || h != oh) {
    uint8_t *o = malloc((size_t)ow * oh * 4);
    int r = o ? lv_shrink(buf, (size_t)w * 4, w, h, o, (size_t)ow * 4, ow, oh) : -1;
    free(buf);
    if (r != 0) { free(o); return -1; }
    buf = o;
  }
  out->rgba = buf; out->w = ow; out->h = oh;
  return 0;
}
// (a card's picture, not one to fill the screen: small enough to take a little longer over each pixel)
static int is_card(int w, int h) { return (long long)w * h < 400 * 300; }

static uint32_t le32(const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }
static int webp(const uint8_t *d, size_t n, int max_w, int max_h, LvPixels *out) {
  WebPDecoderConfig c;
  if (!WebPInitDecoderConfig(&c) || WebPGetFeatures(d, n, &c.input) != VP8_STATUS_OK) return -1;
  if (c.input.has_animation) { // (its first frame: each is in there as a picture without a file's header)
    uint64_t at = 12;
    while (at + 24 < n && memcmp(d + at, "ANMF", 4)) at += 8 + (((uint64_t)le32(d + at + 4) + 1) & ~1ull);
    if (at + 24 >= n) return -1;
    size_t len = le32(d + at + 4);
    d += at + 8; n -= (size_t)at + 8;
    if (len > n) len = n;
    if (len <= 16) return -1;
    d += 16; n = len - 16;
    if (WebPGetFeatures(d, n, &c.input) != VP8_STATUS_OK || c.input.has_animation) return -1;
  }
  int w = c.input.width, h = c.input.height, ow, oh;
  fit(w, h, max_w, max_h, &ow, &oh);
  if (ow <= 0 || oh <= 0 || (long long)ow * oh > 24ll * 1000 * 1000) return -1; // (as for a JPEG: absurd sizes refused, not tried)
  // (its own shrinking is a plain average: good enough far down, soft when it's only a little smaller, as a
  //  comic's page is. So a card is asked for at twice its size and a page whole, and made the size here. A lossy
  //  one is brightness and colour in planes, colour in half as many pixels: twice the size then has all of it)
  const int planes = c.input.format == 1 && !c.input.has_alpha;
  int gw = ow, gh = oh; // (what it's asked for)
  if (planes || is_card(ow, oh)) { gw = ow * 2; gh = oh * 2; }
  if (gw >= w || gh >= h || w * 2 < ow * 3 || (planes && (long long)w * h <= 6000000)) { gw = w; gh = h; } // (planes: ours is quicker than its own)
  if (gw != w || gh != h) { c.options.use_scaling = 1; c.options.scaled_width = gw; c.options.scaled_height = gh; }
  // (a thumbnail doesn't need the finest filtering)
  if (ow * oh < 300 * 300) { c.options.bypass_filtering = 1; c.options.no_fancy_upsampling = 1; }
  c.output.is_external_memory = 1;
  if (planes) {
    const int cw = (gw + 1) / 2, ch = (gh + 1) / 2;
    const size_t ln = (size_t)gw * gh, cn = (size_t)cw * ch;
    uint8_t *b = malloc(ln + 2 * cn), *o = malloc((size_t)ow * oh * 4);
    c.output.colorspace = MODE_YUV;
    c.output.u.YUVA = (WebPYUVABuffer){.y = b, .u = b + ln, .v = b + ln + cn, .y_stride = gw, .u_stride = cw, .v_stride = cw, .y_size = ln, .u_size = cn, .v_size = cn};
    const LvPlane p[3] = {{gw, gh, gw, gh, 16}, {cw, ch, gw / 2.0, gh / 2.0, 8}, {cw, ch, gw / 2.0, gh / 2.0, 8}};
    LvPlanes *s = b && o && WebPDecode(d, n, &c) == VP8_STATUS_OK ? lv_planes_new(3, p, 1, ow, oh, o, (size_t)ow * 4) : NULL;
    for (int y = 0; s && y < gh; y += 16) {
      const int l = gh - y < 16 ? gh - y : 16, cl = ch - y / 2 < 8 ? ch - y / 2 : 8;
      lv_planes_feed(s, (const uint8_t *const[3]){b + (size_t)y * gw, b + ln + (size_t)(y / 2) * cw, b + ln + cn + (size_t)(y / 2) * cw}, (const size_t[3]){gw, cw, cw}, (const int[3]){l, cl, cl});
    }
    free(b);
    if (lv_planes_end(s) != oh) { free(o); return -1; }
    *out = (LvPixels){o, ow, oh};
    return 0;
  }
  c.output.colorspace = MODE_RGBA;
  uint8_t *b = malloc((size_t)gw * gh * 4);
  if (!b) return -1;
  c.output.u.RGBA.rgba = b;
  c.output.u.RGBA.stride = gw * 4;
  c.output.u.RGBA.size = (size_t)gw * gh * 4;
  if (WebPDecode(d, n, &c) != VP8_STATUS_OK) { free(b); return -1; }
  return sized(b, gw, gh, ow, oh, out);
}
static int jpeg(const uint8_t *d, size_t n, const LvComing *of, int max_w, int max_h, LvPixels *out);

// A big PNG made small (a preview, a thumbnail) a row at a time: never the whole picture in memory.
// -2: not this way (interlaced, or no shrinking needed): the whole-picture way below.
typedef struct { const uint8_t *d; size_t n, at; } PngMem;
static void png_mem_read(png_structp p, png_bytep o, png_size_t len) {
  PngMem *m = png_get_io_ptr(p);
  if (m->at + len > m->n) png_error(p, "short");
  memcpy(o, m->d + m->at, len); m->at += len;
}
static int png_small(const uint8_t *d, size_t n, int max_w, int max_h, LvPixels *out) {
  png_structp p = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
  png_infop info = p ? png_create_info_struct(p) : NULL;
  if (!info) { if (p) png_destroy_read_struct(&p, NULL, NULL); return -1; }
  uint8_t *volatile row = NULL, *volatile ob = NULL;
  LvShrink *volatile sh = NULL;
  LvPlanes *volatile ps = NULL;
  if (setjmp(png_jmpbuf(p))) { free(row); lv_shrink_end(sh); lv_planes_end(ps); free(ob); png_destroy_read_struct(&p, &info, NULL); return -1; }
  PngMem m = {d, n, 0};
  png_set_read_fn(p, &m, png_mem_read);
  png_read_info(p, info);
  png_uint_32 w = png_get_image_width(p, info), h = png_get_image_height(p, info);
  int ct = png_get_color_type(p, info), bd = png_get_bit_depth(p, info);
  int ow, oh;
  fit((int)w, (int)h, max_w, max_h, &ow, &oh);
  if (png_get_interlace_type(p, info) != PNG_INTERLACE_NONE || ow >= (int)w || oh >= (int)h || w > 30000 || h > 30000) { png_destroy_read_struct(&p, &info, NULL); return -2; }
  if (bd == 16) png_set_strip_16(p);
  if (ct == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(p);
  if (ct == PNG_COLOR_TYPE_GRAY && bd < 8) png_set_expand_gray_1_2_4_to_8(p);
  if (png_get_valid(p, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(p);
  const int grey = ct == PNG_COLOR_TYPE_GRAY && !png_get_valid(p, info, PNG_INFO_tRNS); // (one plane, a quarter of the work)
  if (!grey) {
    if (ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(p);
    png_set_filler(p, 0xFF, PNG_FILLER_AFTER);
  }
  png_read_update_info(p, info);
  if (png_get_rowbytes(p, info) != (png_size_t)w * (grey ? 1 : 4)) png_error(p, "layout");
  row = malloc((size_t)w * 4);
  ob = malloc((size_t)ow * oh * 4);
  if (grey) ps = lv_planes_new(1, &(LvPlane){(int)w, (int)h, w, h, 1}, 0, ow, oh, ob, (size_t)ow * 4);
  else sh = lv_shrink_new((int)w, (int)h, ow, oh, ob, (size_t)ow * 4);
  if (!row || !ob || (!sh && !ps)) png_error(p, "memory");
  for (png_uint_32 y = 0; y < h; y++) {
    png_read_row(p, row, NULL);
    if (grey) lv_planes_feed(ps, (const uint8_t *const[3]){row}, (const size_t[3]){w}, (const int[3]){1}); else lv_shrink_row(sh, row);
  }
  png_destroy_read_struct(&p, &info, NULL);
  lv_shrink_end(sh); lv_planes_end(ps);
  free(row);
  out->rgba = ob; out->w = ow; out->h = oh;
  return 0;
}
uint8_t *lv_decode_grey(const uint8_t *data, size_t n, int *w, int *h) {
  png_image im;
  memset(&im, 0, sizeof im);
  im.version = PNG_IMAGE_VERSION;
  if (!png_image_begin_read_from_memory(&im, data, n)) return NULL;
  im.format = PNG_FORMAT_GRAY;
  uint8_t *px = im.width <= 4096 && im.height <= 4096 ? malloc(PNG_IMAGE_SIZE(im)) : NULL;
  if (!px || !png_image_finish_read(&im, NULL, px, 0, NULL)) { free(px); png_image_free(&im); return NULL; }
  *w = (int)im.width; *h = (int)im.height;
  return px;
}
static int png(const uint8_t *d, size_t n, int max_w, int max_h, LvPixels *out) {
  { int r = png_small(d, n, max_w, max_h, out); if (r != -2) return r; } // (made small a row at a time when it can be)
  png_image im;
  memset(&im, 0, sizeof im);
  im.version = PNG_IMAGE_VERSION;
  if (!png_image_begin_read_from_memory(&im, d, n)) return -1;
  // (a PNG has no cheap way to decode small: refuse the absurd rather than run out of memory)
  if ((unsigned long long)im.width * im.height > 12ull * 1000 * 1000) { png_image_free(&im); return -1; }
  im.format = PNG_FORMAT_RGBA;
  uint8_t *buf = malloc(PNG_IMAGE_SIZE(im));
  if (!buf || !png_image_finish_read(&im, NULL, buf, 0, NULL)) { free(buf); png_image_free(&im); return -1; }
  int ow, oh;
  fit((int)im.width, (int)im.height, max_w, max_h, &ow, &oh);
  return sized(buf, (int)im.width, (int)im.height, ow, oh, out);
}

// (an AVIF: the JPEG made of it, freed by the caller; NULL, it isn't one or can't be read. There's none where avif.c isn't built in)
extern uint8_t *lv_avif_jpeg(const uint8_t *data, size_t n, size_t *out_n) __attribute__((weak));
static int is_avif(const uint8_t *d, size_t n) { return n >= 16 && !memcmp(d + 4, "ftypavif", 8); }
uint8_t *lv_from_avif(const uint8_t *d, size_t n, size_t *jn) { return is_avif(d, n) && lv_avif_jpeg ? lv_avif_jpeg(d, n, jn) : NULL; }

int lv_decode(const uint8_t *d, size_t n, int max_w, int max_h, LvPixels *out) {
  memset(out, 0, sizeof *out);
  size_t jn;
  uint8_t *j = lv_from_avif(d, n, &jn);
  if (j) { const int r = jpeg(j, jn, NULL, max_w, max_h, out); free(j); return r; }
  if (n >= 12 && !memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WEBP", 4)) return webp(d, n, max_w, max_h, out);
  if (n >= 3 && d[0] == 0xFF && d[1] == 0xD8) return jpeg(d, n, NULL, max_w, max_h, out);
  if (n >= 8 && !memcmp(d, "\x89PNG", 4)) return png(d, n, max_w, max_h, out);
  return -1;
}

int lv_jpeg_flows(const uint8_t *d, size_t n) {
  if (n < 4) return -1;
  if (d[0] != 0xFF || d[1] != 0xD8) return 0;
  for (size_t i = 2; i + 4 <= n;) {
    if (d[i] != 0xFF) return 0;
    const int m = d[i + 1];
    if (m == 0xFF) { i++; continue; }
    if (m == 0xC0 || m == 0xC1) return i + 9 < n ? 1 : -1; // (once lv_image_size can tell its size, too)
    if (m == 0xDA || m == 0xD9 || (m >= 0xC2 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC)) return 0; // (in several goes, or none this reads)
    i += m == 0x01 || (m >= 0xD0 && m <= 0xD8) ? 2 : 2 + ((size_t)d[i + 2] << 8 | d[i + 3]);
  }
  return -1;
}
int lv_decode_coming(const LvComing *c, int max_w, int max_h, LvPixels *out) {
  memset(out, 0, sizeof *out);
  size_t n = 0;
  int flows = -1;
  while (n < c->all && flows != 1) { // (one that doesn't: all of it first)
    const size_t m = c->more(c->u, n);
    if (m <= n) return -1;
    n = m;
    if (flows < 0) flows = lv_jpeg_flows(c->data, n);
  }
  return flows == 1 && n < c->all ? jpeg(c->data, 0, c, max_w, max_h, out) : lv_decode(c->data, n, max_w, max_h, out);
}

struct jerr { struct jpeg_error_mgr m; jmp_buf jb; int cut; }; // (cut: the file ended well before its picture did)
static void jerr_exit(j_common_ptr c) { longjmp(((struct jerr *)c->err)->jb, 1); }
static void jerr_quiet(j_common_ptr c) { (void)c; }
static void jerr_note(j_common_ptr c, int level) { // (of all it could complain about, only this: no more data. The last rows missing is fine, or its last mark)
  if (level >= 0 || !c->is_decompressor || c->err->msg_code != JWRN_JPEG_EOF) return;
  const j_decompress_ptr d = (j_decompress_ptr)c;
  int cut = !d->input_scan_number || ((long long)d->input_iMCU_row + 1) * 50 < (long long)d->total_iMCU_rows * 49;
  // (a progressive one, in a scan's last rows or between two of them: are there finer ones still to come?)
  if (d->progressive_mode && d->coef_bits) for (int k = 0; k < d->num_components && !cut; k++) for (int i = 0; i < DCTSIZE2 && !cut; i++) cut = d->coef_bits[k][i] != 0;
  if (cut) ((struct jerr *)c->err)->cut = 1;
}
static struct jpeg_error_mgr *jerr_new(struct jerr *e) {
  jpeg_std_error(&e->m);
  e->m.error_exit = jerr_exit; e->m.output_message = jerr_quiet; e->m.emit_message = jerr_note;
  e->cut = 0;
  return &e->m;
}

static uint8_t *encode(const LvPixels *p, int quality, int whole, size_t *n) { // (whole: its colour not in half as many pixels)
  struct jpeg_compress_struct c;
  struct jerr e;
  unsigned char *o = NULL;
  unsigned long len = 0;
  c.err = jerr_new(&e);
  if (setjmp(e.jb)) { jpeg_destroy_compress(&c); free(o); return NULL; }
  jpeg_create_compress(&c);
  jpeg_mem_dest(&c, &o, &len);
  c.image_width = (JDIMENSION)p->w; c.image_height = (JDIMENSION)p->h;
  c.input_components = 4; c.in_color_space = JCS_EXT_RGBA;
  jpeg_set_defaults(&c);
  jpeg_set_quality(&c, quality, TRUE);
  c.dct_method = JDCT_IFAST;
  c.comp_info[0].h_samp_factor = c.comp_info[0].v_samp_factor = whole ? 1 : 2;
  jpeg_start_compress(&c, TRUE);
  while (c.next_scanline < c.image_height) {
    JSAMPROW r[16];
    int k = 0;
    for (; k < 16 && (int)c.next_scanline + k < p->h; k++) r[k] = p->rgba + (size_t)((int)c.next_scanline + k) * p->w * 4;
    jpeg_write_scanlines(&c, r, (JDIMENSION)k);
  }
  jpeg_finish_compress(&c);
  jpeg_destroy_compress(&c);
  uint8_t *b = realloc(o, len); // (its buffer was twice as big at times)
  *n = len;
  return b ? b : o;
}
uint8_t *lv_encode_jpeg(const LvPixels *p, int quality, size_t *n) { return encode(p, quality, 0, n); }
uint8_t *lv_encode_card(const LvPixels *p, size_t *n) { return encode(p, 88, 1, n); }

int lv_jpeg_size(const uint8_t *d, size_t n, int *w, int *h) { // (its frame's header, looked for from marker to marker)
  if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) return 0;
  for (size_t i = 2; i + 9 < n;) {
    if (d[i] != 0xFF) { i++; continue; }
    const int m = d[i + 1];
    if (m == 0xFF) { i++; continue; }
    if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7) || !m) { i += 2; continue; }
    if (m == 0xD9 || m == 0xDA) return 0;
    const size_t len = (size_t)d[i + 2] << 8 | d[i + 3];
    if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
      *h = d[i + 5] << 8 | d[i + 6]; *w = d[i + 7] << 8 | d[i + 8];
      return len >= 8 && *w > 0 && *h > 0;
    }
    if (len < 2) return 0;
    i += 2 + len;
  }
  return 0;
}

// (an MP4's boxes: the next one within d[*i, n): its name, and d[*from, *to) is what's in it. One that goes on past n: to n)
static uint32_t be(const uint8_t *b, int k) { uint32_t v = 0; while (k-- > 0) v = v << 8 | *b++; return v; }
static const uint8_t *box(const uint8_t *d, size_t n, size_t *i, size_t *from, size_t *to) {
  if (*i > n || n - *i < 8) return NULL;
  const uint8_t *name = d + *i + 4;
  const uint32_t l = be(d + *i, 4);
  if (l < 8 && l) return NULL; // (1: a size of 64 bits. No still needs one)
  *from = *i + 8;
  *to = !l || l > n - *i ? n : *i + l;
  *i = *to;
  return name;
}
int lv_avif_item(const uint8_t *d, size_t n, int *w, int *h, size_t *from, size_t *len) {
  if (!is_avif(d, n)) return 0;
  size_t i = 0, a, z, meta = 0, end = 0, idat = 0;
  for (const uint8_t *b; !meta && (b = box(d, n, &i, &a, &z)); ) if (!memcmp(b, "meta", 4) && z - a > 4) { meta = a + 4; end = z; }
  if (!meta) return 0;
  unsigned want = 0;
  long long most = 0;
  int found = 0;
  for (int go = 0; go < 2; go++) { // (first which item it is and how big; then where that one is)
    i = meta;
    for (const uint8_t *b; (b = box(d, end, &i, &a, &z)); ) {
      const size_t l = z - a;
      if (!go && !memcmp(b, "pitm", 4) && l >= 6) want = be(d + a + 4, d[a] ? (l >= 8 ? 4 : 2) : 2);
      if (!go && !memcmp(b, "idat", 4)) idat = a;
      if (!go && !memcmp(b, "iprp", 4)) {
        size_t j = a, a2, z2;
        for (const uint8_t *q; (q = box(d, z, &j, &a2, &z2)); ) if (!memcmp(q, "ipco", 4)) {
          size_t m = a2, a3, z3;
          for (const uint8_t *s; (s = box(d, z2, &m, &a3, &z3)); ) if (!memcmp(s, "ispe", 4) && z3 - a3 >= 12) { // (the biggest one's the picture's: a part of it, or how see-through it is, is no bigger)
            const uint32_t pw = be(d + a3 + 4, 4), ph = be(d + a3 + 8, 4);
            if (pw && ph && pw <= 65536 && ph <= 65536 && (long long)pw * ph > most) { most = (long long)pw * ph; *w = (int)pw; *h = (int)ph; }
          }
        }
      }
      if (go && !memcmp(b, "iloc", 4) && l >= 8) {
        const int v = d[a], so = d[a + 4] >> 4, sl = d[a + 4] & 15, sb = d[a + 5] >> 4, si = v ? d[a + 5] & 15 : 0, id = v < 2 ? 2 : 4;
        size_t p = a + 6;
        if (so > 4 || sl > 4 || sb > 4 || si > 4 || v > 2 || z - p < (size_t)id) continue;
        unsigned items = be(d + p, id);
        for (p += id; items && z - p >= (size_t)id + 6 + sb && !found; items--) {
          const unsigned it = be(d + p, id);
          p += id;
          unsigned how = 0;
          if (v) { how = be(d + p, 2) & 15; p += 2; }
          p += 2; // (which file: this one)
          const uint32_t base = be(d + p, sb);
          p += sb;
          if (z - p < 2) break;
          const unsigned parts = be(d + p, 2);
          p += 2;
          const size_t each = (size_t)(si + so + sl);
          if (parts > (z - p) / (each ? each : 1)) break;
          if (it == want && parts == 1 && how < 2 && sl) {
            *from = (size_t)base + be(d + p + si, so) + (how ? idat : 0);
            *len = be(d + p + si + so, sl);
            found = !how || idat;
          }
          p += each * parts;
        }
      }
    }
  }
  return found && most > 0;
}

int lv_image_size(const uint8_t *d, size_t n, int *w, int *h) {
  if (lv_jpeg_size(d, n, w, h)) return 1;
  if (n >= 24 && !memcmp(d, "\x89PNG", 4)) {
    // (big-endian, unsigned: a broken header's top bit made a negative size; PNG allows up to 2^31 - 1,
    //  nothing a Vita can show is near that, so a size past 1 << 20 is taken as not known)
    uint32_t pw = (uint32_t)d[16] << 24 | (uint32_t)d[17] << 16 | (uint32_t)d[18] << 8 | d[19];
    uint32_t ph = (uint32_t)d[20] << 24 | (uint32_t)d[21] << 16 | (uint32_t)d[22] << 8 | d[23];
    if (!pw || !ph || pw > (1u << 20) || ph > (1u << 20)) return 0;
    *w = (int)pw; *h = (int)ph;
    return 1;
  }
  if (n >= 12 && !memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WEBP", 4)) return WebPGetInfo(d, n, w, h) ? 1 : 0;
  size_t from, len;
  return lv_avif_item(d, n, w, h, &from, &len);
}

// ----- libjpeg's memory: its system part (jmemnobs.c's, replaced here) -----
// A progressive JPEG is drawn by several scans over the whole picture, so libjpeg keeps every
// block's coefficients until the last one: for a webtoon's 700 x 23000 strip that's ~50 MB. What
// doesn't fit the budget it's given (max_memory_to_use) it hands to a "backing store" in pieces, a
// band of block rows at a time. Ours keeps them in RAM, compressed: coefficients are mostly zeros, so
// a page of them is a few runs. The decoder then holds one window of rows, plus the compressed rest.
typedef struct backing_store_struct {
  void (*read_backing_store)(j_common_ptr cinfo, struct backing_store_struct *info, void *buffer_address, long file_offset, long byte_count);
  void (*write_backing_store)(j_common_ptr cinfo, struct backing_store_struct *info, void *buffer_address, long file_offset, long byte_count);
  void (*close_backing_store)(j_common_ptr cinfo, struct backing_store_struct *info);
  void *store; // (where jmemnobs.c keeps its FILE *: the struct is libjpeg's, no bigger than that)
} lv_backing_store;
void *jpeg_get_small(j_common_ptr cinfo, size_t n) { (void)cinfo; return malloc(n); }
void jpeg_free_small(j_common_ptr cinfo, void *p, size_t n) { (void)cinfo; (void)n; free(p); }
void *jpeg_get_large(j_common_ptr cinfo, size_t n) { (void)cinfo; return malloc(n); }
void jpeg_free_large(j_common_ptr cinfo, void *p, size_t n) { (void)cinfo; (void)n; free(p); }
size_t jpeg_mem_available(j_common_ptr cinfo, size_t min_bytes_needed, size_t max_bytes_needed, size_t already_allocated) {
  (void)min_bytes_needed;
  long cap = cinfo->mem->max_memory_to_use;
  if (!cap) return max_bytes_needed; // (no budget: all of it in memory, as before)
  return (size_t)cap > already_allocated ? (size_t)cap - already_allocated : 0;
}
long jpeg_mem_init(j_common_ptr cinfo) { (void)cinfo; return 0; }
void jpeg_mem_term(j_common_ptr cinfo) { (void)cinfo; }

#define CS_PAGE 8192 // (bytes of coefficients a compressed page holds)
typedef struct { long npages; uint8_t **pg; uint16_t *len; uint8_t tmp[CS_PAGE], out[CS_PAGE + 8]; size_t held; } Cstore;
static size_t cs_peak; // (the most the compressed pages took: for the log)
// a page of int16s as runs: [zeros][count][that many values], or raw when that's no smaller
static size_t cs_pack(const uint8_t *in, uint8_t *out) {
  const int16_t *v = (const int16_t *)in;
  const int nv = CS_PAGE / 2;
  size_t o = 0;
  for (int i = 0; i < nv;) {
    int z = 0, l = 0;
    while (i + z < nv && !v[i + z]) z++;
    while (i + z + l < nv && v[i + z + l]) l++;
    if (o + 4 + l * 2 >= CS_PAGE) return CS_PAGE; // (raw is smaller)
    uint16_t hz = (uint16_t)z, hl = (uint16_t)l;
    memcpy(out + o, &hz, 2); memcpy(out + o + 2, &hl, 2);
    memcpy(out + o + 4, v + i + z, (size_t)l * 2);
    o += 4 + (size_t)l * 2;
    i += z + l;
  }
  return o;
}
static void cs_unpack(const uint8_t *in, size_t n, uint8_t *out) {
  if (n == CS_PAGE) { memcpy(out, in, CS_PAGE); return; }
  memset(out, 0, CS_PAGE);
  size_t o = 0, i = 0;
  while (i + 4 <= n) {
    uint16_t z, l;
    memcpy(&z, in + i, 2); memcpy(&l, in + i + 2, 2);
    o += (size_t)z * 2;
    if (o + (size_t)l * 2 > CS_PAGE) break;
    memcpy(out + o, in + i + 4, (size_t)l * 2);
    o += (size_t)l * 2;
    i += 4 + (size_t)l * 2;
  }
}
static void cs_fail(j_common_ptr cinfo) { cinfo->err->msg_code = JERR_OUT_OF_MEMORY; cinfo->err->msg_parm.i[0] = 99; cinfo->err->error_exit(cinfo); }
static void cs_read(j_common_ptr cinfo, struct backing_store_struct *info, void *buf, long off, long count) {
  (void)cinfo;
  Cstore *c = info->store;
  uint8_t *b = buf;
  while (count > 0) {
    long p = off / CS_PAGE, at = off % CS_PAGE, take = CS_PAGE - at < count ? CS_PAGE - at : count;
    if (p < c->npages && c->pg[p]) {
      if (at == 0 && take == CS_PAGE) cs_unpack(c->pg[p], c->len[p], b);
      else { cs_unpack(c->pg[p], c->len[p], c->tmp); memcpy(b, c->tmp + at, (size_t)take); }
    } else memset(b, 0, (size_t)take);
    b += take; off += take; count -= take;
  }
}
static void cs_write(j_common_ptr cinfo, struct backing_store_struct *info, void *buf, long off, long count) {
  Cstore *c = info->store;
  const uint8_t *b = buf;
  while (count > 0) {
    long p = off / CS_PAGE, at = off % CS_PAGE, take = CS_PAGE - at < count ? CS_PAGE - at : count;
    if (p >= c->npages) cs_fail(cinfo);
    const uint8_t *src = b;
    if (at || take < CS_PAGE) { // (part of a page: the rest of it as it was)
      if (c->pg[p]) cs_unpack(c->pg[p], c->len[p], c->tmp); else memset(c->tmp, 0, CS_PAGE);
      memcpy(c->tmp + at, b, (size_t)take);
      src = c->tmp;
    }
    size_t n = cs_pack(src, c->out);
    const uint8_t *keep = n == CS_PAGE ? src : c->out;
    if (!c->pg[p] || c->len[p] != n) {
      uint8_t *np = realloc(c->pg[p], n ? n : 1);
      if (!np) cs_fail(cinfo);
      c->held += n - (c->pg[p] ? c->len[p] : 0);
      c->pg[p] = np;
    }
    memcpy(c->pg[p], keep, n);
    c->len[p] = (uint16_t)n;
    if (c->held > cs_peak) cs_peak = c->held;
    b += take; off += take; count -= take;
  }
}
static void cs_close(j_common_ptr cinfo, struct backing_store_struct *info) {
  (void)cinfo;
  Cstore *c = info->store;
  if (!c) return;
  for (long k = 0; k < c->npages; k++) free(c->pg[k]);
  free(c->pg); free(c->len); free(c);
  info->store = NULL;
}
void jpeg_open_backing_store(j_common_ptr cinfo, struct backing_store_struct *info, long total_bytes_needed) {
  Cstore *c = calloc(1, sizeof *c);
  if (!c) cs_fail(cinfo);
  c->npages = (total_bytes_needed + CS_PAGE - 1) / CS_PAGE;
  c->pg = calloc((size_t)c->npages, sizeof *c->pg);
  c->len = calloc((size_t)c->npages, sizeof *c->len);
  if (!c->pg || !c->len) { free(c->pg); free(c->len); free(c); cs_fail(cinfo); }
  info->store = c;
  info->read_backing_store = cs_read;
  info->write_backing_store = cs_write;
  info->close_backing_store = cs_close;
}
// (a progressive JPEG's budget: its window of rows in memory, the rest compressed)
#define JPEG_PROG_BUDGET (1l << 20)
size_t lv_jpeg_store_peak(void) { size_t p = cs_peak; cs_peak = 0; return p; }

// ----- a whole JPEG, made the size wanted as it's read: never all of it in memory -----
#if JPEG_LIB_VERSION >= 70
#define DCT_W(c) ((c)->DCT_h_scaled_size)
#define DCT_H(c) ((c)->DCT_v_scaled_size)
#define DCT_MIN(c) ((c)->min_DCT_v_scaled_size)
#else
#define DCT_W(c) ((c)->DCT_scaled_size)
#define DCT_H(c) ((c)->DCT_scaled_size)
#define DCT_MIN(c) ((c)->min_DCT_scaled_size)
#endif
// (print's four inks, as Adobe's programs write them: how much of each is left out)
static void inks_rgba(uint8_t *p, int n, int adobe) {
  for (; n > 0; n--, p += 4) {
    const int k = adobe ? p[3] : 255 - p[3];
    for (int i = 0; i < 3; i++) p[i] = (uint8_t)((adobe ? p[i] : 255 - p[i]) * k / 255);
    p[3] = 255;
  }
}
typedef struct { // (what's being used: let go in one place, however it ends)
  struct jpeg_decompress_struct c;
  struct jerr e;
  uint8_t *px, *buf;
  LvPlanes *ps;
  LvShrink *sh;
} JRead;
// (its own planes, brightness and colour. How many rows were made)
static int jpeg_planes(JRead *r, int ow, int oh) {
  struct jpeg_decompress_struct *c = &r->c;
  c->out_color_space = c->jpeg_color_space;
  c->raw_data_out = TRUE;
  jpeg_start_decompress(c);
  LvPlane p[3];
  JSAMPROW row[3][8 * MAX_SAMP_FACTOR];
  JSAMPARRAY rows[3] = {row[0], row[1], row[2]};
  size_t at[3] = {0}, stride[3] = {0}, all = 0;
  int left[3];
  const int np = c->num_components;
  for (int k = 0; k < np; k++) {
    const jpeg_component_info *ci = &c->comp_info[k];
    p[k].w = (int)ci->downsampled_width; p[k].h = left[k] = (int)ci->downsampled_height;
    p[k].sw = p[k].w == ow ? ow : (double)c->image_width * ci->h_samp_factor * DCT_W(ci) / (c->max_h_samp_factor * 8);
    p[k].sh = p[k].h == oh ? oh : (double)c->image_height * ci->v_samp_factor * DCT_H(ci) / (c->max_v_samp_factor * 8);
    p[k].step = ci->v_samp_factor * DCT_H(ci);
    stride[k] = (size_t)ci->width_in_blocks * DCT_W(ci); at[k] = all; all += stride[k] * p[k].step;
  }
  if (!(r->buf = malloc(all)) || !(r->ps = lv_planes_new(np, p, 0, ow, oh, r->px, (size_t)ow * 4))) return -1;
  for (int k = 0; k < np; k++) for (int y = 0; y < p[k].step; y++) row[k][y] = r->buf + at[k] + (size_t)y * stride[k];
  const uint8_t *const from[3] = {r->buf + at[0], r->buf + at[1], r->buf + at[2]};
  while (c->output_scanline < c->output_height && jpeg_read_raw_data(c, rows, (JDIMENSION)(c->max_v_samp_factor * DCT_MIN(c)))) {
    if (r->e.cut) return -1; // (half a picture isn't one)
    int have[3] = {0};
    for (int k = 0; k < np; k++) { have[k] = left[k] < p[k].step ? left[k] : p[k].step; left[k] -= have[k]; }
    lv_planes_feed(r->ps, from, stride, have);
  }
  const int done = lv_planes_end(r->ps);
  r->ps = NULL;
  return done;
}
// (any other, as RGBA)
static int jpeg_rgba(JRead *r, int ow, int oh) {
  struct jpeg_decompress_struct *c = &r->c;
  const int inks = c->num_components == 4;
  c->out_color_space = inks ? JCS_CMYK : JCS_EXT_RGBA;
  jpeg_start_decompress(c);
  const int dw = (int)c->output_width, dh = (int)c->output_height, same = dw == ow && dh == oh;
  if (!same && (!(r->buf = malloc((size_t)dw * 4)) || !(r->sh = lv_shrink_new(dw, dh, ow, oh, r->px, (size_t)ow * 4)))) return -1;
  while (c->output_scanline < c->output_height) {
    JSAMPROW to = same ? r->px + (size_t)c->output_scanline * ow * 4 : r->buf;
    if (jpeg_read_scanlines(c, &to, 1) != 1) break;
    if (r->e.cut) return -1;
    if (inks) inks_rgba(to, dw, c->saw_Adobe_marker);
    if (!same) lv_shrink_row(r->sh, to);
  }
  const int done = same ? (int)c->output_scanline : lv_shrink_end(r->sh);
  r->sh = NULL;
  return done;
}
// (a file that's still coming: its bytes as they do. None any more: as jpeg_mem_src says it, a warning and an end)
typedef struct { struct jpeg_source_mgr m; const LvComing *of; size_t n; } JFrom;
static void jfrom_none(j_decompress_ptr c) { (void)c; }
static boolean jfrom_more(j_decompress_ptr c) {
  static const JOCTET END[2] = {0xFF, JPEG_EOI};
  JFrom *s = (JFrom *)c->src;
  const size_t n = s->n < s->of->all ? s->of->more(s->of->u, s->n) : 0;
  if (n > s->n) { s->m.next_input_byte = s->of->data + s->n; s->m.bytes_in_buffer = n - s->n; s->n = n; return TRUE; }
  c->err->msg_code = JWRN_JPEG_EOF;
  c->err->emit_message((j_common_ptr)c, -1);
  s->m.next_input_byte = END; s->m.bytes_in_buffer = 2;
  return TRUE;
}
static void jfrom_skip(j_decompress_ptr c, long n) {
  struct jpeg_source_mgr *m = c->src;
  for (; n > (long)m->bytes_in_buffer; n -= (long)m->bytes_in_buffer, jfrom_more(c)) if (((JFrom *)m)->n >= ((JFrom *)m)->of->all) { n = (long)m->bytes_in_buffer; break; }
  if (n > 0) { m->next_input_byte += n; m->bytes_in_buffer -= (size_t)n; }
}
static int jpeg(const uint8_t *d, size_t n, const LvComing *of, int max_w, int max_h, LvPixels *out) {
  JFrom from = {{NULL, 0, jfrom_none, jfrom_more, jfrom_skip, jpeg_resync_to_restart, jfrom_none}, of, 0};
  JRead r;
  memset(&r, 0, sizeof r);
  r.c.err = jerr_new(&r.e);
  int ok = 0;
  if (!setjmp(r.e.jb)) {
    jpeg_create_decompress(&r.c);
    if (of) r.c.src = &from.m; else jpeg_mem_src(&r.c, (unsigned char *)d, (unsigned long)n);
    jpeg_read_header(&r.c, TRUE);
    const int w = (int)r.c.image_width, h = (int)r.c.image_height;
    if (r.c.progressive_mode && (long long)w * h > 3000000) r.c.mem->max_memory_to_use = JPEG_PROG_BUDGET;
    int ow, oh, den = 1;
    fit(w, h, max_w, max_h, &ow, &oh);
    // the decoder shrinks by 1/2, 1/4, 1/8 for free: the smallest one still at least the size wanted, half
    // again as big for a small one (cheap, and the last step then makes it crisp). Not its 3/8, 5/8, 7/8...:
    // slower than they look, and lettering comes out of them with rims
    const int card = is_card(ow, oh);
    for (int k = 2; k <= 8; k *= 2) {
      const int sw = (w + k - 1) / k, sh = (h + k - 1) / k;
      if (card ? sw * 2 < ow * 3 || sh * 2 < oh * 3 : sw < ow || sh < oh) break;
      den = k;
    }
    r.c.scale_num = 1; r.c.scale_denom = (unsigned)den;
    r.c.dct_method = JDCT_IFAST;
    const int planes = (r.c.num_components == 1 && r.c.jpeg_color_space == JCS_GRAYSCALE) || (r.c.num_components == 3 && r.c.jpeg_color_space == JCS_YCbCr);
    // (absurd even at 1/8: refused, not tried)
    if ((long long)((w + den - 1) / den) * ((h + den - 1) / den) <= 24ll * 1000 * 1000 && (r.px = malloc((size_t)ow * oh * 4))) ok = (planes ? jpeg_planes : jpeg_rgba)(&r, ow, oh) == oh;
    if (ok) *out = (LvPixels){r.px, ow, oh};
  }
  jpeg_destroy_decompress(&r.c);
  lv_planes_end(r.ps); lv_shrink_end(r.sh);
  free(r.buf);
  if (!ok) free(r.px);
  return ok ? 0 : -1;
}

// ----- a band of rows: a slice of a webtoon's strip (700 x 22000 and more), never decoded whole -----
// (JPEG: the rows above are skipped, not turned into pixels; those below never read)
static int jpeg_rows(const uint8_t *d, size_t n, int y0, int y1, int max_w, int max_h, LvPixels *out) {
  struct jpeg_decompress_struct c;
  struct jerr e;
  uint8_t *volatile buf = NULL;
  c.err = jerr_new(&e);
  if (setjmp(e.jb)) { jpeg_destroy_decompress(&c); free(buf); return -1; }
  jpeg_create_decompress(&c);
  jpeg_mem_src(&c, (unsigned char *)d, (unsigned long)n);
  jpeg_read_header(&c, TRUE);
  if (c.progressive_mode) c.mem->max_memory_to_use = JPEG_PROG_BUDGET;
  int w = (int)c.image_width, h = (int)c.image_height;
  if (y1 > h) y1 = h;
  if (y0 < 0) y0 = 0;
  if (y1 <= y0) { jpeg_destroy_decompress(&c); return -1; }
  int ow, oh;
  fit(w, y1 - y0, max_w, max_h, &ow, &oh);
  // (shrunk by the decoder for free, 1/2 to 1/8, while still at least the size wanted)
  int den = 1;
  while (den < 8 && w / (den * 2) >= ow && (y1 - y0) / (den * 2) >= oh) den *= 2;
  c.scale_num = 1; c.scale_denom = den;
  c.out_color_space = JCS_EXT_RGBA;
  c.dct_method = JDCT_IFAST;
  jpeg_start_decompress(&c);
  int dw = (int)c.output_width, sy0 = y0 / den, sy1 = (y1 + den - 1) / den;
  if (sy1 > (int)c.output_height) sy1 = (int)c.output_height;
  int dh = sy1 - sy0;
  if (dh < 1 || !(buf = malloc((size_t)dw * dh * 4))) { jpeg_destroy_decompress(&c); return -1; }
  if (sy0 > 0) jpeg_skip_scanlines(&c, (JDIMENSION)sy0);
  while ((int)c.output_scanline < sy1) {
    JSAMPROW r = buf + (size_t)((int)c.output_scanline - sy0) * dw * 4;
    if (jpeg_read_scanlines(&c, &r, 1) != 1) break;
  }
  jpeg_abort_decompress(&c);
  jpeg_destroy_decompress(&c);
  if (ow > dw) ow = dw;
  if (oh > dh) oh = dh;
  return sized(buf, dw, dh, ow, oh, out);
}
// (WebP: the decoder crops it)
static int webp_rows(const uint8_t *d, size_t n, int y0, int y1, int max_w, int max_h, LvPixels *out) {
  WebPDecoderConfig c;
  if (!WebPInitDecoderConfig(&c) || WebPGetFeatures(d, n, &c.input) != VP8_STATUS_OK) return -1;
  int w = c.input.width, h = c.input.height;
  y0 &= ~1; // (lossy WebP crops at an even row)
  if (y1 > h) y1 = h;
  if (y0 < 0) y0 = 0;
  if (y1 <= y0) return -1;
  int ow, oh;
  fit(w, y1 - y0, max_w, max_h, &ow, &oh);
  c.options.use_cropping = 1;
  c.options.crop_left = 0; c.options.crop_top = y0; c.options.crop_width = w; c.options.crop_height = y1 - y0;
  if (ow != w || oh != y1 - y0) { c.options.use_scaling = 1; c.options.scaled_width = ow; c.options.scaled_height = oh; }
  c.output.colorspace = MODE_RGBA;
  c.output.is_external_memory = 1;
  uint8_t *buf = malloc((size_t)ow * oh * 4);
  if (!buf) return -1;
  c.output.u.RGBA.rgba = buf; c.output.u.RGBA.stride = ow * 4; c.output.u.RGBA.size = (size_t)ow * oh * 4;
  if (WebPDecode(d, n, &c) != VP8_STATUS_OK) { free(buf); return -1; }
  out->rgba = buf; out->w = ow; out->h = oh;
  return 0;
}
// (PNG: read a row at a time, the rows of the band kept)
struct pngsrc { const uint8_t *d; size_t n, at; };
static void png_from_mem(png_structp p, png_bytep to, png_size_t len) {
  struct pngsrc *s = png_get_io_ptr(p);
  if (s->at + len > s->n) png_error(p, "short");
  memcpy(to, s->d + s->at, len);
  s->at += len;
}
static int png_rows(const uint8_t *d, size_t n, int y0, int y1, int max_w, int max_h, LvPixels *out) {
  png_structp p = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
  if (!p) return -1;
  png_infop info = png_create_info_struct(p);
  uint8_t *volatile buf = NULL, *volatile row = NULL;
  struct pngsrc src = {d, n, 0};
  if (!info || setjmp(png_jmpbuf(p))) { png_destroy_read_struct(&p, info ? &info : NULL, NULL); free(buf); free(row); return -1; }
  png_set_read_fn(p, &src, png_from_mem);
  png_read_info(p, info);
  int w = (int)png_get_image_width(p, info), h = (int)png_get_image_height(p, info);
  if (png_get_interlace_type(p, info) != PNG_INTERLACE_NONE) png_error(p, "interlaced"); // (needs it all)
  png_set_expand(p); png_set_strip_16(p); png_set_gray_to_rgb(p); png_set_filler(p, 0xFF, PNG_FILLER_AFTER);
  png_read_update_info(p, info);
  if (y1 > h) y1 = h;
  if (y0 < 0) y0 = 0;
  if (y1 <= y0) png_error(p, "empty");
  int dh = y1 - y0;
  buf = malloc((size_t)w * dh * 4);
  row = malloc((size_t)w * 4);
  if (!buf || !row) png_error(p, "memory");
  for (int y = 0; y < y1; y++) png_read_row(p, y >= y0 ? buf + (size_t)(y - y0) * w * 4 : row, NULL);
  png_destroy_read_struct(&p, &info, NULL);
  free(row);
  int ow, oh;
  fit(w, dh, max_w, max_h, &ow, &oh);
  return sized(buf, w, dh, ow, oh, out);
}
int lv_decode_rows(const uint8_t *d, size_t n, int y0, int y1, int max_w, int max_h, LvPixels *out) {
  memset(out, 0, sizeof *out);
  size_t jn;
  uint8_t *j = lv_from_avif(d, n, &jn);
  if (j) { const int r = lv_decode_rows(j, jn, y0, y1, max_w, max_h, out); free(j); return r; }
  if (n >= 12 && !memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WEBP", 4)) return webp_rows(d, n, y0, y1, max_w, max_h, out);
  if (n >= 3 && d[0] == 0xFF && d[1] == 0xD8) return jpeg_rows(d, n, y0, y1, max_w, max_h, out);
  if (n >= 8 && !memcmp(d, "\x89PNG", 4)) return png_rows(d, n, y0, y1, max_w, max_h, out);
  return -1;
}

// (PNG: one pass, a row at a time, a band handed on as it fills)
static int png_bands(const uint8_t *d, size_t n, int w, int h, int band_h, int max_w, int (*cb)(void *, int, LvPixels *), void *ctx) {
  png_structp p = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
  if (!p) return -1;
  png_infop info = png_create_info_struct(p);
  uint8_t *volatile buf = NULL;
  volatile int done = 0;
  struct pngsrc src = {d, n, 0};
  if (!info || setjmp(png_jmpbuf(p))) { png_destroy_read_struct(&p, info ? &info : NULL, NULL); free(buf); return done ? done : -1; }
  png_set_read_fn(p, &src, png_from_mem);
  png_read_info(p, info);
  if (png_get_interlace_type(p, info) != PNG_INTERLACE_NONE) png_error(p, "interlaced");
  png_set_expand(p); png_set_strip_16(p); png_set_gray_to_rgb(p); png_set_filler(p, 0xFF, PNG_FILLER_AFTER);
  png_read_update_info(p, info);
  for (int k = 0; k * band_h < h; k++) {
    int y0 = k * band_h, dh = y0 + band_h > h ? h - y0 : band_h;
    if (!(buf = malloc((size_t)w * dh * 4))) png_error(p, "memory");
    for (int y = 0; y < dh; y++) png_read_row(p, buf + (size_t)y * w * 4, NULL);
    int ow, oh;
    fit(w, dh, max_w, 1 << 20, &ow, &oh);
    LvPixels px;
    uint8_t *b = buf;
    buf = NULL;
    if (sized(b, w, dh, ow, oh, &px) != 0) break;
    done = k + 1;
    if (cb(ctx, k, &px)) break;
  }
  png_destroy_read_struct(&p, &info, NULL);
  return done ? done : -1;
}
// A tall picture cut into bands of band_h of its rows, top to bottom, each fitted to max_w and given
// to cb (which owns its pixels; non-zero stops). Never the whole strip in memory: a JPEG is read
// once, a row at a time (a progressive one's coefficients mostly compressed, above), a PNG too, a
// WebP a few bands per pass. Returns how many bands, or -1.
int lv_decode_bands(const uint8_t *d, size_t n, int band_h, int max_w, int (*cb)(void *ctx, int k, LvPixels *px), void *ctx) {
  if (band_h < 16) return -1;
  size_t jn;
  uint8_t *j = lv_from_avif(d, n, &jn);
  if (j) { const int r = lv_decode_bands(j, jn, band_h, max_w, cb, ctx); free(j); return r; }
  int w = 0, h = 0;
  if (!lv_image_size(d, n, &w, &h) || w < 1 || h < 1) return -1;
  int nb = (h + band_h - 1) / band_h;
  if (n >= 12 && !memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WEBP", 4)) {
    // (WebP: a few bands at a time, cropped by the decoder, at most BAND_BUDGET of pixels each pass:
    //  each pass decodes from the top again (that's how VP8 works) but never holds the whole strip)
    const size_t BAND_BUDGET = 6u << 20;
    int ow, oh;
    fit(w, band_h, max_w, 1 << 20, &ow, &oh);
    int per = (int)(BAND_BUDGET / ((size_t)ow * oh * 4));
    if (per < 1) per = 1;
    int done = 0;
    for (int k = 0; k < nb; k += per) {
      int y0 = k * band_h, y1 = (k + per) * band_h > h ? h : (k + per) * band_h;
      LvPixels chunk;
      if (webp_rows(d, n, y0, y1, max_w, 1 << 20, &chunk) != 0) return done ? done : -1;
      // (cut at the bands' own rows, scaled as the chunk was)
      for (int b = k; b < k + per && b < nb; b++) {
        int r0 = (int)((long long)(b * band_h - y0) * chunk.h / (y1 - y0));
        int r1 = (int)((long long)((b + 1) * band_h > h ? h - y0 : (b + 1) * band_h - y0) * chunk.h / (y1 - y0));
        if (r1 <= r0) continue;
        LvPixels px = {malloc((size_t)chunk.w * (r1 - r0) * 4), chunk.w, r1 - r0};
        if (!px.rgba) { free(chunk.rgba); return done ? done : -1; }
        memcpy(px.rgba, chunk.rgba + (size_t)r0 * chunk.w * 4, (size_t)chunk.w * (r1 - r0) * 4);
        done = b + 1;
        if (cb(ctx, b, &px)) { free(chunk.rgba); return done; }
      }
      free(chunk.rgba);
    }
    return done ? done : -1;
  }
  if (n >= 8 && !memcmp(d, "\x89PNG", 4)) return png_bands(d, n, w, h, band_h, max_w, cb, ctx);
  if (!(n >= 3 && d[0] == 0xFF && d[1] == 0xD8)) return -1;
  struct jpeg_decompress_struct c;
  struct jerr e;
  uint8_t *volatile buf = NULL;
  volatile int done = 0;
  c.err = jerr_new(&e);
  if (setjmp(e.jb)) { jpeg_destroy_decompress(&c); free(buf); return done ? done : -1; }
  jpeg_create_decompress(&c);
  jpeg_mem_src(&c, (unsigned char *)d, (unsigned long)n);
  jpeg_read_header(&c, TRUE);
  if (c.progressive_mode) c.mem->max_memory_to_use = JPEG_PROG_BUDGET;
  int den = 1;
  while (den < 8 && w / (den * 2) >= max_w) den *= 2;
  c.scale_num = 1; c.scale_denom = den;
  c.out_color_space = JCS_EXT_RGBA;
  c.dct_method = JDCT_IFAST;
  jpeg_start_decompress(&c);
  int dw = (int)c.output_width, oh_all = (int)c.output_height, bh = (band_h + den - 1) / den;
  for (int k = 0; k < nb; k++) {
    int y0 = k * bh, y1 = y0 + bh > oh_all ? oh_all : y0 + bh, dh = y1 - y0;
    if (dh < 1) break;
    if (!(buf = malloc((size_t)dw * dh * 4))) break;
    while ((int)c.output_scanline < y1) {
      JSAMPROW r = buf + (size_t)((int)c.output_scanline - y0) * dw * 4;
      if (jpeg_read_scanlines(&c, &r, 1) != 1) break;
    }
    int ow, oh;
    fit(dw, dh, max_w, 1 << 20, &ow, &oh);
    LvPixels px;
    uint8_t *b = buf;
    buf = NULL;
    if (sized(b, dw, dh, ow, oh, &px) != 0) break;
    done = k + 1;
    if (cb(ctx, k, &px)) break;
  }
  jpeg_abort_decompress(&c);
  jpeg_destroy_decompress(&c);
  return done ? done : -1;
}
