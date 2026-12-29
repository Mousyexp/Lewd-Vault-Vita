// One picture out of a video that's somewhere else (shot.h).
#include "shot.h"

#include <stdlib.h>
#include <string.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/pixdesc.h>

// ---- read, in as few asks as it takes: each a round trip. One after another they grow; a jump begins small again ----
enum { FIRST = 48 << 10, MOST = 384 << 10 };
typedef struct { LvShotOf *of; uint8_t *b; int64_t at, pos; int n, step; } Far;
static int stopped(const LvShotOf *o) { return o->stop && *o->stop; }
static int far_read(void *p, uint8_t *b, int n) {
  Far *f = p;
  if (stopped(f->of)) return AVERROR_EXIT;
  if (f->pos < f->at || f->pos >= f->at + f->n) {
    const int on = f->n && f->pos == f->at + f->n; // (it goes on where the last one ended)
    f->step = on ? f->step * 2 < MOST ? f->step * 2 : MOST : FIRST;
    if (f->of->took + f->step > f->of->most) return AVERROR(EIO);
    const long got = f->of->part(f->of->u, f->pos, f->b, (size_t)f->step);
    f->of->asks++;
    if (got <= 0) { f->n = 0; return stopped(f->of) ? AVERROR_EXIT : AVERROR_EOF; }
    f->at = f->pos; f->n = (int)got; f->of->took += got;
  }
  const int64_t left = f->at + f->n - f->pos;
  if (n > left) n = (int)left;
  memcpy(b, f->b + (f->pos - f->at), (size_t)n);
  f->pos += n;
  return n;
}
static int64_t far_seek(void *p, int64_t to, int how) {
  Far *f = p;
  if (how & AVSEEK_SIZE) return -1; // (nobody has said)
  how &= ~AVSEEK_FORCE;
  if (how == SEEK_CUR) to += f->pos; else if (how != SEEK_SET) return -1;
  return to < 0 ? -1 : (f->pos = to);
}

// ---- made as big as it's shown, each pixel the mean of those it stands for ----
static int plane_at(const AVFrame *f, int p, int deep, int x, int y) { const uint8_t *r = f->data[p] + (ptrdiff_t)y * f->linesize[p]; return deep ? ((const uint16_t *)r)[x] : r[x]; }
static int mean(const AVFrame *f, int p, int deep, int x0, int x1, int y0, int y1) {
  unsigned long long s = 0; const int n = (x1 - x0) * (y1 - y0);
  for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) s += (unsigned)plane_at(f, p, deep, x, y);
  return (int)((s * 16 / (unsigned)n) >> deep); // (in sixteenths of eight bits)
}
static int clamp(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static int made(const AVFrame *f, int w, int h, LvPixels *out) {
  const AVPixFmtDescriptor *d = av_pix_fmt_desc_get(f->format);
  if (!d || (d->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_BE | AV_PIX_FMT_FLAG_HWACCEL | AV_PIX_FMT_FLAG_FLOAT | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_BITSTREAM))) return -1;
  const int deep = d->comp[0].depth - 8, grey = d->nb_components == 1, cw = grey ? 0 : d->log2_chroma_w, ch = grey ? 0 : d->log2_chroma_h;
  if (deep < 0 || deep > 4 || d->comp[0].shift || d->comp[0].step != (deep ? 2 : 1) || (!grey && (!(d->flags & AV_PIX_FMT_FLAG_PLANAR) || d->comp[1].plane != 1 || d->comp[2].plane != 2))) return -1;
  int fw = f->width, fh = f->height, x0 = 0, y0 = 0;
  if (fw < 16 || fh < 16) return -1;
  double sh = f->sample_aspect_ratio.num > 0 && f->sample_aspect_ratio.den > 0 ? av_q2d(f->sample_aspect_ratio) : 1; // (its pixels needn't be square)
  if (sh < 0.3 || sh > 3.3) sh = 1;
  const double want = (double)w / h / sh;
  if ((double)fw / fh > want) { const int c = (int)(fh * want); x0 = (fw - c) / 2; fw = c; } else { const int c = (int)(fw / want); y0 = (fh - c) / 3; fh = c; } // (heads are nearer its top)
  uint8_t *o = malloc((size_t)w * h * 4);
  if (!o || fw < 2 || fh < 2) { free(o); return -1; }
  const int full = f->color_range == AVCOL_RANGE_JPEG || (d->name && !strncmp(d->name, "yuvj", 4));
  const int hd = f->colorspace == AVCOL_SPC_BT709 || (f->colorspace == AVCOL_SPC_UNSPECIFIED && f->height > 576);
  const double Y = full ? 1 : 255 / 219.0, C = full ? 1 : 255 / 224.0, kr = hd ? 1.5748 : 1.402, kg = hd ? 0.1873 : 0.344136, kh = hd ? 0.4681 : 0.714136, kb = hd ? 1.8556 : 1.772;
  for (int y = 0; y < h; y++) {
    const int sy = y0 + (int)((int64_t)y * fh / h); int ey = y0 + (int)((int64_t)(y + 1) * fh / h); if (ey <= sy) ey = sy + 1;
    for (int x = 0; x < w; x++) {
      const int sx = x0 + (int)((int64_t)x * fw / w); int ex = x0 + (int)((int64_t)(x + 1) * fw / w); if (ex <= sx) ex = sx + 1;
      const double l = (mean(f, 0, deep, sx, ex, sy, ey) / 16.0 - (full ? 0 : 16)) * Y;
      double u = 0, v = 0;
      if (!grey) {
        const int cx = sx >> cw, cy = sy >> ch; int dx = ex >> cw, dy = ey >> ch;
        if (dx <= cx) dx = cx + 1;
        if (dy <= cy) dy = cy + 1;
        u = (mean(f, 1, deep, cx, dx, cy, dy) / 16.0 - 128) * C; v = (mean(f, 2, deep, cx, dx, cy, dy) / 16.0 - 128) * C;
      }
      uint8_t *q = o + ((size_t)y * w + x) * 4;
      q[0] = (uint8_t)clamp((int)(l + kr * v + 0.5)); q[1] = (uint8_t)clamp((int)(l - kg * u - kh * v + 0.5)); q[2] = (uint8_t)clamp((int)(l + kb * u + 0.5)); q[3] = 255;
    }
  }
  *out = (LvPixels){o, w, h};
  return 0;
}

int lv_shot_shows(const LvPixels *p) {
  double s = 0, q = 0; int n = 0;
  for (int y = 0; y < p->h; y += 3) for (int x = 0; x < p->w; x += 3, n++) { const uint8_t *c = p->rgba + ((size_t)y * p->w + x) * 4; const double l = 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2]; s += l; q += l * l; }
  if (!n) return 0;
  const double m = s / n;
  return m > 22 && q / n - m * m > 160;
}
// (nine by eight dabs of light: each whether it's lighter than the one beside it)
uint64_t lv_look_of(const LvPixels *p) {
  double l[8][9]; uint64_t o = 0;
  if (!p->rgba || p->w < 18 || p->h < 16) return 0;
  for (int j = 0; j < 8; j++) for (int i = 0; i < 9; i++) {
    unsigned s = 0, n = 0;
    for (int y = j * p->h / 8; y < (j + 1) * p->h / 8; y++) for (int x = i * p->w / 9; x < (i + 1) * p->w / 9; x++, n++) { const uint8_t *c = p->rgba + ((size_t)y * p->w + x) * 4; s += 77u * c[0] + 150u * c[1] + 29u * c[2]; }
    l[j][i] = s / 256.0 / n;
  }
  for (int j = 0; j < 8; j++) for (int i = 0; i < 8; i++) if (l[j][i] > l[j][i + 1] + 0.75) o |= 1ull << (j * 8 + i); // (a little lighter isn't: what's of one colour stays so in any quality)
  return o ? o : 1; // (0: not looked at)
}

// ---- its picture nearest to `ms` ----
static int one(LvShotOf *of, AVFormatContext *f, AVCodecContext *x, int s, int64_t ms, int w, int h, LvPixels *out) {
  AVPacket *p = av_packet_alloc(); AVFrame *fr = av_frame_alloc();
  int r = -1, sent = 0;
  if (p && fr) {
    if (ms > 0) {
      const AVStream *st = f->streams[s];
      const int64_t at = av_rescale_q(ms, (AVRational){1, 1000}, st->time_base) + (st->start_time != AV_NOPTS_VALUE ? st->start_time : 0);
      av_seek_frame(f, s, at, AVSEEK_FLAG_BACKWARD);
      avcodec_flush_buffers(x);
    }
    for (int k = 0; k < 400 && r < 0 && !stopped(of) && sent < 24 && av_read_frame(f, p) >= 0; k++) {
      if (p->stream_index == s && (sent || (p->flags & AV_PKT_FLAG_KEY))) {
        sent++;
        if (avcodec_send_packet(x, p) >= 0) {
          if (p->flags & AV_PKT_FLAG_KEY && sent == 1) avcodec_send_packet(x, NULL); // (no other's needed: it needn't wait for the next)
          if (avcodec_receive_frame(x, fr) >= 0) r = made(fr, w, h, out);
          if (sent == 1 && r < 0) avcodec_flush_buffers(x);
        }
      }
      av_packet_unref(p);
    }
  }
  av_frame_free(&fr); av_packet_free(&p);
  return r;
}
int lv_shot(LvShotOf *of, int w, int h, LvPixels *out) {
  *out = (LvPixels){0};
  of->took = 0; of->asks = 0;
  Far far = {.of = of, .b = malloc(MOST)};
  uint8_t *b = av_malloc(32 << 10);
  AVIOContext *io = b && far.b ? avio_alloc_context(b, 32 << 10, 0, &far, far_read, NULL, far_seek) : NULL;
  AVFormatContext *f = io ? avformat_alloc_context() : NULL;
  AVCodecContext *x = NULL;
  int r = -1;
  if (!io) av_free(b);
  if (f) {
    f->pb = io; f->flags |= AVFMT_FLAG_CUSTOM_IO; f->probesize = 256 << 10;
    if (avformat_open_input(&f, NULL, NULL, NULL) < 0) f = NULL;
  }
  if (f) {
    int s = av_find_best_stream(f, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    if (s < 0 || f->streams[s]->codecpar->width <= 0) { f->probesize = 512 << 10; f->max_analyze_duration = AV_TIME_BASE; avformat_find_stream_info(f, NULL); s = av_find_best_stream(f, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0); }
    const AVCodecParameters *cp = s >= 0 ? f->streams[s]->codecpar : NULL;
    const AVCodec *c = cp && cp->width > 0 && (int64_t)cp->width * cp->height <= 1920 * 1200 ? avcodec_find_decoder(cp->codec_id) : NULL;
    x = c ? avcodec_alloc_context3(c) : NULL;
    if (x && avcodec_parameters_to_context(x, cp) >= 0) {
      x->thread_count = 1; x->skip_loop_filter = AVDISCARD_ALL; // (it's shown a fifth of its size: what that smooths isn't seen)
      if (avcodec_open2(x, c, NULL) >= 0) {
        for (unsigned k = 0; k < f->nb_streams; k++) if ((int)k != s) f->streams[k]->discard = AVDISCARD_ALL;
        const int64_t long_ = f->duration > 0 ? f->duration / 1000 : f->streams[s]->duration > 0 ? av_rescale_q(f->streams[s]->duration, f->streams[s]->time_base, (AVRational){1, 1000}) : 0;
        static const float AT[] = {0.34f, 0.55f, 0.21f};
        for (int k = 0; k < (of->whole || !long_ ? 1 : 3) && !stopped(of); k++) { // (a black one, a title: another)
          LvPixels px;
          if (one(of, f, x, s, of->whole ? 0 : (int64_t)(long_ * AT[k]), w, h, &px) < 0) { if (r < 0) continue; break; }
          free(out->rgba);
          *out = px; r = 0;
          if (lv_shot_shows(&px)) break;
        }
      }
    }
  }
  avcodec_free_context(&x);
  if (f) avformat_close_input(&f);
  if (io) { av_freep(&io->buffer); avio_context_free(&io); }
  free(far.b);
  if (r < 0) { free(out->rgba); *out = (LvPixels){0}; }
  return r;
}
