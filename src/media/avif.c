// An AVIF still (some comic sites' newest pages): AV1's first picture in a file like an MP4's. Decoded by the player's own
// FFmpeg (dav1d) and made a JPEG of, a few rows at a time, so all that comes after it (cards, a strip's cut, a page that's
// saved and read on the PC) has a picture it knows. image.c asks here; what's built without this file has no AVIF.
#include "image.h"
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <jpeglib.h>
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libavutil/mem.h>
#include <libavutil/pixdesc.h>

enum { MOST = 40 << 20 }; // (pixels: more than a comic's longest strip)

struct aerr { struct jpeg_error_mgr m; jmp_buf jb; };
static void a_exit(j_common_ptr c) { longjmp(((struct aerr *)c->err)->jb, 1); }
static void a_quiet(j_common_ptr c) { (void)c; }

// (a sample as 0..255, of 8 bits or more; `shift`: how many more)
static inline int at(const uint8_t *row, int x, int shift) { return shift ? ((const uint16_t *)(const void *)row)[x] >> shift : row[x]; }
static uint8_t clip(int v) { return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v; }

static uint8_t *jpeg_of(const AVFrame *f, size_t *n) {
  const AVPixFmtDescriptor *d = av_pix_fmt_desc_get(f->format);
  if (!d || d->flags & (AV_PIX_FMT_FLAG_HWACCEL | AV_PIX_FMT_FLAG_BE | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_BITSTREAM) || (d->nb_components > 1 && !(d->flags & AV_PIX_FMT_FLAG_PLANAR))) return NULL;
  const int grey = d->nb_components < 3, rgb = !!(d->flags & AV_PIX_FMT_FLAG_RGB), shift = d->comp[0].depth - 8, cx = d->log2_chroma_w, cy = d->log2_chroma_h;
  if (shift < 0 || shift > 4) return NULL;
  // (what its numbers mean: all of 0..255 or 16..235, and which of the three ways colour's kept)
  const int full = f->color_range == AVCOL_RANGE_JPEG;
  const int hd = f->colorspace == AVCOL_SPC_BT709, uhd = f->colorspace == AVCOL_SPC_BT2020_NCL || f->colorspace == AVCOL_SPC_BT2020_CL;
  const float kr = hd ? 0.2126f : uhd ? 0.2627f : 0.299f, kb = hd ? 0.0722f : uhd ? 0.0593f : 0.114f, kg = 1 - kr - kb;
  const float ys = full ? 1 : 255 / 219.0f, cs = full ? 1 : 255 / 224.0f, one = 65536;
  const int Y = (int)(ys * one), RV = (int)(2 * (1 - kr) * cs * one), GU = (int)(2 * (1 - kb) * kb / kg * cs * one), GV = (int)(2 * (1 - kr) * kr / kg * cs * one), BU = (int)(2 * (1 - kb) * cs * one), y0 = full ? 0 : 16;
  struct jpeg_compress_struct c;
  struct aerr e;
  unsigned char *o = NULL;
  unsigned long len = 0;
  uint8_t *rows = malloc((size_t)f->width * 3 * 16);
  if (!rows) return NULL;
  c.err = jpeg_std_error(&e.m);
  e.m.error_exit = a_exit; e.m.output_message = a_quiet;
  if (setjmp(e.jb)) { jpeg_destroy_compress(&c); free(o); free(rows); return NULL; }
  jpeg_create_compress(&c);
  jpeg_mem_dest(&c, &o, &len);
  c.image_width = (JDIMENSION)f->width; c.image_height = (JDIMENSION)f->height;
  c.input_components = 3; c.in_color_space = JCS_RGB;
  jpeg_set_defaults(&c);
  jpeg_set_quality(&c, 93, TRUE);
  c.dct_method = JDCT_IFAST;
  c.comp_info[0].h_samp_factor = c.comp_info[0].v_samp_factor = cx || cy || grey ? 2 : 1;
  jpeg_start_compress(&c, TRUE);
  while ((int)c.next_scanline < f->height) {
    JSAMPROW r[16];
    int k = 0;
    for (; k < 16 && (int)c.next_scanline + k < f->height; k++) {
      const int y = (int)c.next_scanline + k;
      const uint8_t *p[3] = {f->data[0] + (ptrdiff_t)y * f->linesize[0]};
      for (int i = 1; i < 3 && !grey; i++) p[i] = f->data[i] + (ptrdiff_t)(rgb ? y : y >> cy) * f->linesize[i];
      uint8_t *to = r[k] = rows + (size_t)k * f->width * 3;
      if (rgb) for (int x = 0; x < f->width; x++, to += 3) { to[0] = (uint8_t)at(p[2], x, shift); to[1] = (uint8_t)at(p[0], x, shift); to[2] = (uint8_t)at(p[1], x, shift); } // (its planes: green, blue, red)
      else for (int x = 0; x < f->width; x++, to += 3) {
        const int l = (at(p[0], x, shift) - y0) * Y + 32768, u = grey ? 0 : at(p[1], x >> cx, shift) - 128, v = grey ? 0 : at(p[2], x >> cx, shift) - 128;
        to[0] = clip((l + RV * v) >> 16); to[1] = clip((l - GU * u - GV * v) >> 16); to[2] = clip((l + BU * u) >> 16);
      }
    }
    jpeg_write_scanlines(&c, r, (JDIMENSION)k);
  }
  jpeg_finish_compress(&c);
  jpeg_destroy_compress(&c);
  free(rows);
  uint8_t *b = realloc(o, len);
  *n = len;
  return b ? b : o;
}

uint8_t *lv_avif_jpeg(const uint8_t *d, size_t n, size_t *out_n);
uint8_t *lv_avif_jpeg(const uint8_t *d, size_t n, size_t *out_n) {
  int w, h;
  size_t from, len;
  *out_n = 0;
  if (!lv_avif_item(d, n, &w, &h, &from, &len) || len < 8 || from > n || len > n - from || (long long)w * h > MOST) return NULL;
  const AVCodec *k = avcodec_find_decoder_by_name("libdav1d");
  if (!k) k = avcodec_find_decoder(AV_CODEC_ID_AV1);
  AVCodecContext *c = k ? avcodec_alloc_context3(k) : NULL;
  AVPacket *p = av_packet_alloc();
  AVFrame *f = av_frame_alloc();
  uint8_t *b = NULL;
  if (c && p && f && av_new_packet(p, (int)len) == 0) {
    memcpy(p->data, d + from, len);
    c->thread_count = 1; // (one picture: more threads would only cost memory)
    c->max_pixels = MOST;
    if (avcodec_open2(c, k, NULL) == 0 && avcodec_send_packet(c, p) == 0) {
      int r = avcodec_receive_frame(c, f);
      if (r == AVERROR(EAGAIN) && avcodec_send_packet(c, NULL) == 0) r = avcodec_receive_frame(c, f);
      if (r == 0 && f->width > 0 && f->height > 0) b = jpeg_of(f, out_n);
    }
  }
  av_frame_free(&f);
  av_packet_free(&p);
  avcodec_free_context(&c);
  return b;
}
