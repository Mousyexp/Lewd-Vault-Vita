// A video made ready for the Vita: see ready.h.
#include "ready.h"
#include "../core/lvcrypt.h"
#include "../core/threads.h"
#include "bigmem.h"
#include "less.h"
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
#include <math.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef LV_DEBUG
void lv_log_line(const char *b, int n); // (as video.c's)
#define LOG(...) do { char lb_[256]; int ln_ = snprintf(lb_, sizeof lb_, __VA_ARGS__); lv_log_line(lb_, ln_); } while (0)
#else
#define LOG(...) ((void)0)
#endif

#define MOST LV_SCREENFUL // (a picture's size at most: the screen's)
#define HEAD 16          // (in front of an encrypted file: LVX1 and its nonce)
static const AVRational MS = {1, 1000};

struct LvReady {
  LvGrow g; // (the made one, for its player)
  // what it's made of
  char path[1024];
  uint8_t key[32];
  int has_key;
  LvGrow *in;
  LvFile lf;
  SceUID fd;
  int64_t at; // (where it's read)
  int64_t dur;
  LvLoad load; // (what decoding it takes)
  // what's made
  char to[512];
  uint8_t to_key[32], nonce[12];
  int enc;
  SceUID out;
  int64_t pos, len;     // (where it's written; how long it is)
  volatile int64_t ms;  // (up to where of it the pictures are made)
  int64_t since, was_ms, was_at; // (when that began, and as of when its speed is measured; us)
  double rate;          // (ms of the video a ms of time)
  pthread_t th;
  pthread_mutex_t mx;
  pthread_cond_t cv;
  volatile int stop, over, started;
};

static int64_t now_us(void) { return (int64_t)sceKernelGetProcessTimeWide(); }
static void wait_ms(LvReady *r, int ms) { // (under r->mx)
  struct timespec t;
  clock_gettime(CLOCK_REALTIME, &t);
  t.tv_nsec += (long)(ms % 1000) * 1000000;
  t.tv_sec += ms / 1000 + t.tv_nsec / 1000000000;
  t.tv_nsec %= 1000000000;
  pthread_cond_timedwait(&r->cv, &r->mx, &t);
}

// ---- what a video is like ----
int lv_ready_streams(AVFormatContext **f) {
  const int r = avformat_open_input(f, NULL, NULL, NULL);
  if (r < 0) { *f = NULL; return r; }
  int all = !((*f)->ctx_flags & AVFMTCTX_NOHEADER);
  for (unsigned k = 0; k < (*f)->nb_streams; k++) {
    const AVCodecParameters *cp = (*f)->streams[k]->codecpar;
    all &= cp->codec_type != AVMEDIA_TYPE_VIDEO || (cp->width > 0 && cp->height > 0);
  }
  if (all) return 0;
  (*f)->probesize = 2 << 20;
  (*f)->max_analyze_duration = AV_TIME_BASE;
  avformat_find_stream_info(*f, NULL); // (what it couldn't tell shows in the streams)
  return 0;
}
void lv_ready_spares(LvSpare *s, const AVCodecParameters *cp) {
  const int kind = cp->codec_id == AV_CODEC_ID_H264 ? LV_SPARE_AVC : cp->codec_id == AV_CODEC_ID_HEVC ? LV_SPARE_HEVC : cp->codec_id == AV_CODEC_ID_AV1 ? LV_SPARE_AV1 : LV_SPARE_NONE;
  lv_spare_new(s, kind, cp->extradata, cp->extradata_size);
}
double lv_ready_eased(const AVCodecParameters *cp) {
  switch (cp->codec_id) {
    case AV_CODEC_ID_H264: case AV_CODEC_ID_VP8: return 0.67;
    case AV_CODEC_ID_HEVC: return 0.7;
    case AV_CODEC_ID_AV1: return 0.75;
    case AV_CODEC_ID_VP9: case AV_CODEC_ID_VC1: case AV_CODEC_ID_WMV3: return 0.87;
    default: return 1; // (there is no such smoothing)
  }
}
// (the older kinds, MPEG-1 to 4, WMV, FLV, H.263, Motion JPEG, can be decoded at half or a quarter of their size each way
//  straight away, in about half the time: where that's still all the screen can show (less.h). It comes to the same picture, 50 dB
//  and more of 1080p, but for WMV's second kind: there it's a mess)
int lv_ready_lowres(const AVCodecParameters *cp) {
  if (cp->codec_id == AV_CODEC_ID_WMV2) return 0;
  const AVCodec *c = avcodec_find_decoder(cp->codec_id);
  const int by = lv_less_by(cp->width, cp->height);
  return !c || !c->max_lowres ? 0 : by < c->max_lowres ? by : c->max_lowres;
}
// (whether less.h reads such a picture: its values in planes, eight to twelve bits of them)
int lv_ready_planes(const AVFrame *f, LvPlanes *s) {
  const AVPixFmtDescriptor *p = av_pix_fmt_desc_get(f->format);
  if (!p || p->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_BE | AV_PIX_FMT_FLAG_HWACCEL | AV_PIX_FMT_FLAG_FLOAT | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_BITSTREAM)) return 0;
  const int deep = p->comp[0].depth - 8, grey = p->nb_components == 1;
  if (deep < 0 || deep > 4 || p->comp[0].shift || p->comp[0].step != (deep ? 2 : 1) || p->log2_chroma_w > 1 || p->log2_chroma_h > 1) return 0;
  if (!grey && (p->nb_components < 3 || !(p->flags & AV_PIX_FMT_FLAG_PLANAR) || p->comp[1].plane != 1 || p->comp[2].plane != 2)) return 0;
  *s = (LvPlanes){.p = {f->data[0], grey ? NULL : f->data[1], grey ? NULL : f->data[2]}, .pitch = {f->linesize[0], f->linesize[1], f->linesize[2]}, .cw = grey || p->log2_chroma_w, .ch = grey || p->log2_chroma_h, .deep = deep};
  return 1;
}
// (several pictures at a time take a frame each, beside those they're decoded from: where memory's scarce, one at a time,
//  its parts side by side)
size_t lv_ready_each(const AVCodecParameters *cp) { const int by = lv_ready_lowres(cp); return (size_t)(((cp->width >> by) + 160) & ~63) * (size_t)(((cp->height >> by) + 160) & ~63) * 3 / 2 * (cp->bits_per_raw_sample > 8 ? 2 : 1); }
void lv_ready_threads(AVCodecContext *x, const AVCodecParameters *cp, int lean) {
  const size_t each = lv_ready_each(cp);
  const size_t room = lv_big_free();
  const int fits = (int)(room / (each + 1)) - (cp->codec_id == AV_CODEC_ID_AV1 ? 8 : 5);
  x->thread_count = 3;
  x->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
  if (lean || (each > 6 << 20 && fits < 2)) { x->thread_type = FF_THREAD_SLICE; x->flags |= AV_CODEC_FLAG_LOW_DELAY; }
  else if (each > 6 << 20 && fits < 3 && cp->codec_id != AV_CODEC_ID_AV1) x->thread_count = 2;
  LOG("decode: %d MB free, %d MB a picture: %d at a time\n", (int)(room >> 20), (int)(each >> 20), x->thread_type == FF_THREAD_SLICE ? 1 : x->thread_count);
}

// ---- read ----
static int src_read(void *p, uint8_t *b, int n) {
  LvReady *r = p;
  int got = 0;
  if (r->stop) return AVERROR_EXIT;
  if (!r->in) got = (int)lv_read_at(&r->lf, (uint64_t)r->at, b, (size_t)n);
  else for (;;) {
    const int over = lv_grow_over(r->in);
    __sync_synchronize();
    got = r->in->read(r->in, r->fd, r->at, b, n);
    if (got || over || (r->in->total > 0 && r->at >= r->in->total)) break;
    if (r->stop || r->in->stop) return AVERROR_EXIT;
    r->in->wait(r->in, r->at, 300);
  }
  if (got <= 0) return got < 0 ? AVERROR(EIO) : AVERROR_EOF;
  r->at += got;
  return got;
}
static int64_t src_seek(void *p, int64_t off, int whence) {
  LvReady *r = p;
  const int64_t len = !r->in ? (int64_t)r->lf.len : r->in->total > 0 ? r->in->total : r->in->done ? r->in->have : -1;
  if (whence & AVSEEK_SIZE) return len;
  whence &= ~AVSEEK_FORCE;
  if (len < 0 && whence == SEEK_END) return -1;
  const int64_t to = whence == SEEK_SET ? off : whence == SEEK_CUR ? r->at + off : len + off;
  if (to < 0 || (len >= 0 && to > len)) return -1;
  return r->at = to;
}

// ---- written ----
#if LIBAVFORMAT_VERSION_MAJOR < 61
#define WRITTEN uint8_t // (an older FFmpeg's, on a PC: tests)
#else
#define WRITTEN const uint8_t
#endif
static int out_write(void *p, WRITTEN *b, int n) {
  LvReady *r = p;
  uint8_t tmp[4096];
  for (int k = 0; k < n;) {
    const uint8_t *d = b + k;
    int m = n - k;
    if (r->enc) {
      if (m > (int)sizeof tmp) m = sizeof tmp;
      memcpy(tmp, d, (size_t)m);
      lv_chacha20_xor(r->to_key, r->nonce, (uint64_t)r->pos, tmp, (size_t)m);
      d = tmp;
    }
    const int w = sceIoPwrite(r->out, d, (SceSize)m, r->pos + (r->enc ? HEAD : 0));
    if (w <= 0) return AVERROR(EIO); // (the card's full, or failing)
    r->pos += w;
    k += w;
  }
  if (r->pos > r->len) r->len = r->pos;
  return n;
}
static int64_t out_seek(void *p, int64_t off, int whence) {
  LvReady *r = p;
  if (whence & AVSEEK_SIZE) return r->len;
  whence &= ~AVSEEK_FORCE;
  const int64_t to = whence == SEEK_SET ? off : whence == SEEK_CUR ? r->pos + off : r->len + off;
  return to < 0 ? -1 : (r->pos = to);
}

// ---- and read again by its player (LvGrow) ----
static LvReady *of(LvGrow *g) { return (LvReady *)g; } // (its first member)
static int g_read(LvGrow *g, int fd, int64_t pos, uint8_t *b, int n) {
  LvReady *r = of(g);
  const int64_t have = g->have;
  if (pos >= have || n <= 0) return 0;
  if (n > have - pos) n = (int)(have - pos);
  const int got = sceIoPread(fd, b, (SceSize)n, pos + (r->enc ? HEAD : 0));
  if (got <= 0) return -1;
  if (r->enc) lv_chacha20_xor(r->to_key, r->nonce, (uint64_t)pos, b, (size_t)got);
  return got;
}
static void g_wait(LvGrow *g, int64_t pos, int ms) {
  LvReady *r = of(g);
  pthread_mutex_lock(&r->mx);
  if (g->have <= pos && !lv_grow_over(g)) wait_ms(r, ms);
  pthread_mutex_unlock(&r->mx);
}
static void g_wake(LvGrow *g) { LvReady *r = of(g); pthread_mutex_lock(&r->mx); pthread_cond_broadcast(&r->cv); pthread_mutex_unlock(&r->mx); }
static void g_jump(LvGrow *g, int64_t pos) { (void)g; (void)pos; } // (it's made in its order, whatever is wanted of it)
static int64_t g_reach(LvGrow *g, int64_t pos) { return pos > g->have ? pos : g->have; }
static int g_here(LvGrow *g, int64_t (*ab)[2], int most) { if (most < 1 || !g->have) return 0; ab[0][0] = 0; ab[0][1] = g->have; return 1; }

// (so much of it is there now, up to `ms`: how long all of it will be, and how fast it comes, go by that)
static void tell(LvReady *r, int64_t ms) {
  const int64_t t = now_us();
  pthread_mutex_lock(&r->mx);
  if (ms > r->ms) r->ms = ms;
  if (t - r->was_at > 700000 && r->ms > r->was_ms) {
    const double now = (double)(r->ms - r->was_ms) * 1000 / (double)(t - r->was_at);
    r->rate += (now - r->rate) * (r->rate > 0 ? 0.3 : 1);
    r->was_ms = r->ms; r->was_at = t;
  }
  r->g.have = r->len;
  const double each = r->ms > 0 ? (double)r->len / (double)r->ms : 0; // (bytes a ms)
  if (r->ms > 0 && r->dur > r->ms) r->g.total = (int64_t)(each * (double)r->dur) + 1;
  if (r->g.total <= r->len) r->g.total = r->len + 1;
  if (r->rate > 0) { const double b = r->rate * each * 1000; r->g.speed = b < 1 ? 1 : b > 1e9 ? 1000000000 : (int)b; }
  pthread_cond_broadcast(&r->cv);
  pthread_mutex_unlock(&r->mx);
}

// ---- the pictures ----
typedef struct {
  int w, h, fmt;       // (as they come)
  int tw, th, halves;  // (as they're made: halved so many times, and by sws from there on if that isn't it)
  AVFrame *half[4], *out;
  struct SwsContext *sws;
} Fit;
static void fit_free(Fit *f) {
  for (int k = 0; k < 4; k++) av_frame_free(&f->half[k]);
  av_frame_free(&f->out);
  if (f->sws) sws_freeContext(f->sws);
  memset(f, 0, sizeof *f);
}
static AVFrame *frame_new(int w, int h) {
  AVFrame *f = av_frame_alloc();
  if (!f) return NULL;
  f->width = w; f->height = h; f->format = AV_PIX_FMT_YUV420P;
  if (av_frame_get_buffer(f, 0) < 0) av_frame_free(&f);
  return f;
}
// (the size one of w x h is made: its half, or a quarter, where that's about the screen's, else just so big)
static void fit_size(int w, int h, int *tw, int *th) {
  int a = w, b = h;
  while ((long)a * b > MOST) { a /= 2; b /= 2; }
  if (a < w && (long)a * b < MOST * 6L / 10) {
    const double k = sqrt((double)MOST / ((double)w * h));
    a = (int)(w * k); b = (int)(h * k);
  }
  *tw = a & ~1; *th = b & ~1;
  if (*tw < 16) *tw = 16;
  if (*th < 16) *th = 16;
}
static const AVFrame *fit(Fit *f, const AVFrame *s, int tw, int th) {
  LvPlanes of;
  const int planes = lv_ready_planes(s, &of) && of.p[1];
  if (f->w != s->width || f->h != s->height || f->fmt != s->format) {
    fit_free(f);
    f->w = s->width; f->h = s->height; f->fmt = s->format; f->tw = tw; f->th = th;
    int w = s->width, h = s->height;
    if (planes && lv_less_can(&of, 1))
      for (; f->halves < 4 && w / 4 * 2 >= tw && h / 4 * 2 >= th; f->halves++) {
        w = w / 4 * 2; h = h / 4 * 2; // (even: its colours are half of that again)
        if (!(f->half[f->halves] = frame_new(w, h))) return NULL;
      }
    if (w != tw || h != th || !f->halves) {
      if (!(f->out = frame_new(tw, th))) return NULL;
      f->sws = sws_getContext(w, h, f->halves ? AV_PIX_FMT_YUV420P : s->format, tw, th, AV_PIX_FMT_YUV420P, w > tw * 3 / 2 ? SWS_AREA : SWS_BICUBIC, NULL, NULL, NULL);
      if (!f->sws) return NULL;
    }
  }
  const AVFrame *p = s;
  for (int k = 0; k < f->halves; k++) {
    AVFrame *d = f->half[k];
    if (av_frame_make_writable(d) < 0) return NULL;
    // (the first from what came, whatever kind that is; those after it from the one before)
    if (k) of = (LvPlanes){.p = {p->data[0], p->data[1], p->data[2]}, .pitch = {p->linesize[0], p->linesize[1], p->linesize[2]}, .cw = 1, .ch = 1};
    for (int c = 0; c < 3; c++) {
      const int by = c ? 1 + !of.ch : 1;
      for (int y = 0; y < (c ? d->height / 2 : d->height); y++) lv_less_row(d->data[c] + y * d->linesize[c], of.p[c] + ((ptrdiff_t)y << by) * of.pitch[c], of.pitch[c], c ? d->width / 2 : d->width, c ? 1 + !of.cw : 1, by, of.deep, y);
    }
    p = d;
  }
  if (!f->sws) return p;
  if (av_frame_make_writable(f->out) < 0) return NULL;
  sws_scale(f->sws, (const uint8_t *const *)p->data, p->linesize, 0, p->height, f->out->data, f->out->linesize);
  return f->out;
}

// ---- all of it ----
typedef struct {
  LvReady *r;
  AVIOContext *io;
  AVFormatContext *in, *o;
  AVCodecContext *dec, *enc;
  AVPacket *pkt;
  AVStream *vin, *ain, *vout, *aout;
  Fit fit;
  int64_t last, last_a, flushed, n; // (the last picture's time, and sound's; up to when it's all in the file; how many)
  AVPacket *held[64]; int nheld;    // (sound that came before the first picture, which says how the file begins)
  double step, share;               // (from one picture to the next, ms; how many of them none is decoded from)
  LvSpare spare;
  LvThin thin;                      // (which are left out: every other one, if it takes too long else)
  int64_t un[32]; int nun;          // (those that have to be decoded all the same, their times)
  int lean, starved;                // (as little memory as it takes; there wasn't enough)
} Make;

static int put(Make *m, AVPacket *p, AVStream *st) {
  p->stream_index = st->index;
  p->pos = -1;
  av_packet_rescale_ts(p, MS, st->time_base);
  return av_write_frame(m->o, p);
}
static int put_sound(Make *m, AVPacket *p) {
  int64_t t = p->pts != AV_NOPTS_VALUE ? p->pts : p->dts;
  if (t == AV_NOPTS_VALUE) return 0;
  t = av_rescale_q(t, m->ain->time_base, MS);
  p->duration = av_rescale_q(p->duration, m->ain->time_base, MS);
  if (t < m->last_a) t = m->last_a;
  p->pts = p->dts = m->last_a = t;
  return put(m, p, m->aout);
}
// (the file begun, now that a picture has come and says how big they are)
static int begin(Make *m, const AVFrame *f) {
  LvReady *r = m->r;
  int tw, th;
  fit_size(f->width, f->height, &tw, &th);
  const AVCodec *c = avcodec_find_encoder(AV_CODEC_ID_MPEG4);
  if (!c || !(m->enc = avcodec_alloc_context3(c))) return -1;
  AVCodecContext *e = m->enc;
  e->width = tw; e->height = th;
  e->pix_fmt = AV_PIX_FMT_YUV420P;
  e->time_base = MS;
  e->framerate = m->vin->avg_frame_rate;
  e->sample_aspect_ratio = f->sample_aspect_ratio;
  e->gop_size = 48;
  e->max_b_frames = 0;
  e->flags |= AV_CODEC_FLAG_QSCALE | AV_CODEC_FLAG_GLOBAL_HEADER;
  // (as good as it gets for one that's soon over, a little less for one that would fill the card)
  e->global_quality = FF_QP2LAMBDA * (r->dur > 60000 ? 3 : 2);
  e->dct_algo = FF_DCT_FASTINT;
  e->thread_count = 2; // (two halves of a picture at a time: where the decoding's done sooner, it's this that takes long)
  e->thread_type = FF_THREAD_SLICE;
  // (its colours: said, as what its size would say is no longer so)
  const int hd = f->colorspace == AVCOL_SPC_BT709 || f->colorspace == AVCOL_SPC_BT2020_NCL || (f->colorspace == AVCOL_SPC_UNSPECIFIED && (m->vin->codecpar->width >= 1280 || m->vin->codecpar->height > 576));
  e->colorspace = hd ? AVCOL_SPC_BT709 : AVCOL_SPC_SMPTE170M;
  e->color_range = f->color_range == AVCOL_RANGE_JPEG || f->format == AV_PIX_FMT_YUVJ420P ? AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG;
  lv_threads_decode(2);
  const int no = avcodec_open2(e, c, NULL) < 0;
  lv_threads_decode(0);
  if (no || avformat_alloc_output_context2(&m->o, NULL, "matroska", NULL) < 0 || !m->o) return -1;
  uint8_t *b = av_malloc(64 * 1024);
  if (!b || !(m->o->pb = avio_alloc_context(b, 64 * 1024, 1, r, NULL, out_write, out_seek))) { av_free(b); return -1; }
  m->o->flags |= AVFMT_FLAG_CUSTOM_IO | AVFMT_FLAG_BITEXACT;
  m->o->duration = r->dur * 1000; // (said at its start already, not only once it's whole)
  if (!(m->vout = avformat_new_stream(m->o, NULL)) || avcodec_parameters_from_context(m->vout->codecpar, e) < 0) return -1;
  m->vout->codecpar->codec_tag = 0;
  m->vout->time_base = MS;
  if (m->step > 0) m->vout->avg_frame_rate = (AVRational){(int)(1000000 / m->step / (m->thin.by ? 2 : 1) + 0.5), 1000};
  if (m->ain && avformat_query_codec(m->o->oformat, m->ain->codecpar->codec_id, FF_COMPLIANCE_EXPERIMENTAL) == 1) {
    if (!(m->aout = avformat_new_stream(m->o, NULL)) || avcodec_parameters_copy(m->aout->codecpar, m->ain->codecpar) < 0) return -1;
    m->aout->codecpar->codec_tag = 0;
    m->aout->time_base = MS;
  }
  if (avformat_write_header(m->o, NULL) < 0) return -1;
  int bad = 0;
  for (int k = 0; k < m->nheld; k++) { if (m->aout && !bad && put_sound(m, m->held[k]) < 0) bad = 1; av_packet_free(&m->held[k]); }
  m->nheld = 0;
  LOG("ready: %dx%d into %dx%d%s%s\n", f->width, f->height, tw, th, m->thin.by ? ", every other one" : "", m->aout ? ", with its sound" : "");
  return bad ? -1 : 0;
}
static int coded(Make *m) {
  int e;
  AVPacket *p = m->pkt;
  while (avcodec_receive_packet(m->enc, p) == 0) {
    e = put(m, p, m->vout);
    av_packet_unref(p);
    if (e < 0) return -1;
  }
  // (what's in hand into the file: at once for the first pictures, then twice a second of it)
  if (m->n <= 2 || m->last - m->flushed >= 500) {
    if (av_write_frame(m->o, NULL) < 0) return -1;
    avio_flush(m->o->pb);
    if (m->o->pb->error < 0) return -1;
    m->flushed = m->last;
    tell(m->r, m->last);
  }
  return 0;
}
static int made(Make *m, const AVFrame *f, int64_t t) {
  for (int k = 0; k < m->nun; k++) if (m->un[k] == t) { m->un[k] = m->un[--m->nun]; return 0; }
  if (!m->enc && begin(m, f) != 0) return -1;
  if (t <= m->last) t = m->last + 1;
  const AVFrame *s = fit(&m->fit, f, m->enc->width, m->enc->height);
  AVFrame *e = s ? av_frame_clone(s) : NULL;
  if (!e) return -1;
  e->pts = m->last = t;
  e->pict_type = AV_PICTURE_TYPE_NONE;
  e->quality = m->enc->global_quality;
  e->format = AV_PIX_FMT_YUV420P;
  m->n++;
  const int bad = avcodec_send_frame(m->enc, e) < 0;
  av_frame_free(&e);
  return bad ? -1 : coded(m);
}
static int open_in(Make *m) {
  LvReady *r = m->r;
  r->at = 0;
  uint8_t *b = av_malloc(64 * 1024);
  m->io = b ? avio_alloc_context(b, 64 * 1024, 0, r, src_read, NULL, src_seek) : NULL;
  if (!m->io) { av_free(b); return -1; }
  if (!(m->in = avformat_alloc_context())) return -1;
  m->in->pb = m->io;
  if (lv_ready_streams(&m->in) < 0) return -1;
  m->vin = m->ain = NULL;
  for (unsigned k = 0; k < m->in->nb_streams; k++) {
    AVStream *st = m->in->streams[k];
    if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !m->vin && !(st->disposition & AV_DISPOSITION_ATTACHED_PIC) && avcodec_find_decoder(st->codecpar->codec_id)) m->vin = st;
    else if (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && !m->ain && avcodec_find_decoder(st->codecpar->codec_id)) m->ain = st;
    else st->discard = AVDISCARD_ALL;
  }
  return m->vin ? 0 : -1;
}
static void close_in(Make *m) {
  if (m->in) avformat_close_input(&m->in);
  if (m->io) { av_freep(&m->io->buffer); avio_context_free(&m->io); }
}
static int64_t ms_of(const AVPacket *p, const AVStream *st) { const int64_t t = p->pts != AV_NOPTS_VALUE ? p->pts : p->dts; return t == AV_NOPTS_VALUE ? AV_NOPTS_VALUE : av_rescale_q(t, st->time_base, MS); }
// (its first pictures' packets looked at, before any is decoded: how far apart they are, and how many needn't be)
static void scan(Make *m, AVPacket *p) {
  int n = 0, spare = 0;
  int64_t a = INT64_MAX, b = INT64_MIN;
  const AVRational f = m->vin->avg_frame_rate;
  while (n < 60 && !m->r->stop && av_read_frame(m->in, p) >= 0) {
    if (p->stream_index == m->vin->index) {
      const int64_t t = ms_of(p, m->vin);
      n++;
      spare += lv_spare(&m->spare, p->data, p->size);
      if (t != AV_NOPTS_VALUE) { if (t < a) a = t; if (t > b) b = t; }
    }
    av_packet_unref(p);
  }
  m->share = n ? (double)spare / n : 0;
  m->step = f.num > 0 && f.den > 0 && f.num < 250LL * f.den && f.num > 4LL * f.den ? 1000.0 * f.den / f.num : n > 4 && b > a ? (double)(b - a) / (n - 1) : 0;
}
static int make(Make *m) {
  LvReady *r = m->r;
  AVFrame *f = av_frame_alloc();
  AVPacket *p = av_packet_alloc();
  int ok = 0, bad = 0;
  int64_t next = 0;
  m->pkt = av_packet_alloc();
  if (!f || !p || !m->pkt || open_in(m) != 0) goto out;
  const AVCodecParameters *cp = m->vin->codecpar;
  lv_ready_spares(&m->spare, cp);
  scan(m, p);
  close_in(m);
  if (r->stop || open_in(m) != 0) goto out;
  cp = m->vin->codecpar;
  LvLoad *l = &r->load;
  if (m->step > 0) l->step = m->step;
  l->share = m->share; l->px = (double)cp->width * cp->height; l->dur = (double)r->dur;
  lv_thin_new(&m->thin, l->step, 0);
  m->thin.by = lv_load_half(l);
  LOG("ready: %.1f ms apart, %.0f%% needn't be decoded; about %d s to wait\n", l->step, l->share * 100, l->step > 0 ? (int)(lv_load_wait(l) / 1000) : -1);
  const AVCodec *c = avcodec_find_decoder(cp->codec_id);
  if (!(m->dec = avcodec_alloc_context3(c)) || avcodec_parameters_to_context(m->dec, cp) < 0) goto out;
  m->dec->pkt_timebase = m->vin->time_base;
  lv_ready_threads(m->dec, cp, m->lean);
  // (the smoothing of the blocks' edges, a third of the work: nobody misses it once each picture is half its size or less)
  if (lv_less_by(cp->width, cp->height)) m->dec->skip_loop_filter = AVDISCARD_ALL;
  m->dec->lowres = lv_ready_lowres(cp);
  lv_threads_decode(2);
  const int no = avcodec_open2(m->dec, c, NULL) < 0;
  lv_threads_decode(0);
  if (no) goto out;
  for (int end = 0; !end && !r->stop;) {
    int e = av_read_frame(m->in, p);
    if (e < 0) {
      if (r->stop) break;
      if (e != AVERROR_EOF && !m->io->eof_reached && ++bad < 20) continue; // (a damaged part)
      end = 1;
    }
    if (!end && m->ain && p->stream_index == m->ain->index) {
      e = 0;
      if (m->aout) e = put_sound(m, p);
      else if (!m->enc && m->nheld < 64 && (m->held[m->nheld] = av_packet_clone(p))) m->nheld++;
      av_packet_unref(p);
      if (e < 0) goto out;
      continue;
    }
    if (!end) {
      if (p->stream_index != m->vin->index) { av_packet_unref(p); continue; }
      const int64_t t = ms_of(p, m->vin);
      const int spare = lv_spare(&m->spare, p->data, p->size), what = lv_thin_came(&m->thin, t == AV_NOPTS_VALUE ? next : t, spare);
      if (what == LV_LEAVE_OUT) { av_packet_unref(p); continue; }
      if (what == LV_UNSEEN && t != AV_NOPTS_VALUE) { if (m->nun == 32) memmove(m->un, m->un + 1, (size_t)--m->nun * sizeof *m->un); m->un[m->nun++] = t; }
    }
    e = avcodec_send_packet(m->dec, end ? NULL : p);
    if (!end) av_packet_unref(p);
    while (e != AVERROR(ENOMEM) && !r->stop && (e = avcodec_receive_frame(m->dec, f)) == 0) {
      const int64_t t = f->best_effort_timestamp != AV_NOPTS_VALUE ? av_rescale_q(f->best_effort_timestamp, m->vin->time_base, MS) : next;
      next = t + (m->step > 0 ? (int)(m->step + 0.5) : 33);
      e = made(m, f, t);
      av_frame_unref(f);
      if (e != 0) goto out;
    }
    if (e == AVERROR(ENOMEM)) { LOG("ready: no memory for it\n"); m->starved = 1; goto out; }
  }
  if (r->stop || !m->enc) goto out;
  if (avcodec_send_frame(m->enc, NULL) < 0 || coded(m) != 0 || av_write_trailer(m->o) < 0) goto out;
  avio_flush(m->o->pb);
  ok = m->o->pb->error >= 0;
out:
  for (int k = 0; k < m->nheld; k++) av_packet_free(&m->held[k]);
  m->nheld = 0;
  fit_free(&m->fit);
  if (m->dec) avcodec_free_context(&m->dec);
  if (m->enc) avcodec_free_context(&m->enc);
  if (m->o) { if (m->o->pb) { av_freep(&m->o->pb->buffer); avio_context_free(&m->o->pb); } avformat_free_context(m->o); m->o = NULL; }
  close_in(m);
  av_packet_free(&m->pkt);
  av_packet_free(&p);
  av_frame_free(&f);
  return ok ? 0 : -1;
}
static void *ready_main(void *arg) {
  LvReady *r = arg;
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2);
  sceKernelChangeThreadPriority(sceKernelGetThreadId(), LV_PRIO + 10); // (after everything that plays, and what's shown)
  Make m = {.r = r, .last = -1, .last_a = INT64_MIN, .flushed = INT64_MIN / 2};
  r->since = r->was_at = now_us();
  int ok = make(&m) == 0;
  if (!ok && m.starved && !r->g.have && !r->stop) { // (once more, with as little memory as it takes)
    m = (Make){.r = r, .last = -1, .last_a = INT64_MIN, .flushed = INT64_MIN / 2, .lean = 1};
    r->pos = r->len = 0;
    ok = make(&m) == 0;
  }
  sceIoClose(r->out);
  r->out = -1;
  LOG("ready: %s, %d pictures, %d KB in %d ms\n", ok ? "all of it" : r->stop ? "no longer wanted" : "it couldn't be", (int)m.n, (int)(r->len >> 10), (int)((now_us() - r->since) / 1000));
  pthread_mutex_lock(&r->mx);
  if (ok) { r->g.have = r->g.total = r->len; __sync_synchronize(); r->g.done = 1; }
  else r->g.failed = 1;
  r->over = 1;
  pthread_cond_broadcast(&r->cv);
  pthread_mutex_unlock(&r->mx);
  return NULL;
}

LvReady *lv_ready_start(const char *path, const uint8_t *key, LvGrow *in, const char *to, const uint8_t *to_key, const LvLoad *load) {
  LvReady *r = calloc(1, sizeof *r);
  if (!r) return NULL;
  snprintf(r->path, sizeof r->path, "%s", path);
  snprintf(r->to, sizeof r->to, "%s", to);
  if (key) { memcpy(r->key, key, 32); r->has_key = 1; }
  if (to_key) { memcpy(r->to_key, to_key, 32); r->enc = 1; lv_random(r->nonce, sizeof r->nonce); }
  r->in = in;
  r->load = *load;
  r->dur = (int64_t)load->dur;
  r->fd = r->out = -1;
  r->g = (LvGrow){.lead = -1, .later = -1, .whole = 1, .made = 1, .read = g_read, .wait = g_wait, .wake = g_wake, .jump = g_jump, .reach = g_reach, .here = g_here};
  if (pthread_mutex_init(&r->mx, NULL) != 0) { free(r); return NULL; }
  if (pthread_cond_init(&r->cv, NULL) != 0) { pthread_mutex_destroy(&r->mx); free(r); return NULL; }
  int ok = in ? (r->fd = sceIoOpen(path, SCE_O_RDONLY, 0)) >= 0 : lv_open_direct(&r->lf, path, key) == 0;
  if (ok) ok = (r->out = sceIoOpen(to, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777)) >= 0;
  if (ok && r->enc) {
    uint8_t h[HEAD];
    memcpy(h, "LVX1", 4);
    memcpy(h + 4, r->nonce, 12);
    ok = sceIoPwrite(r->out, h, HEAD, 0) == HEAD;
  }
  if (in) __sync_add_and_fetch(&in->held, 1);
  if (ok) {
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 512 * 1024);
    ok = r->started = pthread_create(&r->th, &a, ready_main, r) == 0;
    pthread_attr_destroy(&a);
  }
  if (!ok) { if (r->out >= 0) sceIoClose(r->out); r->over = 1; r->g.failed = 1; lv_ready_stop(r, 0); return NULL; }
  return r;
}
LvGrow *lv_ready_grow(LvReady *r) { return &r->g; }
int lv_ready_first(LvReady *r, int ms) {
  const int64_t by = now_us() + ms * 1000LL;
  pthread_mutex_lock(&r->mx);
  while (!r->g.have && !r->over && !(r->in && r->in->stop) && now_us() < by) wait_ms(r, 100);
  const int got = r->g.have > 0 ? 1 : r->over || (r->in && r->in->stop) ? -1 : 0;
  pthread_mutex_unlock(&r->mx);
  return got;
}
int lv_ready_share(const LvReady *r) {
  if (r->g.done) return 100;
  const int s = r->dur > 0 ? (int)(r->ms * 100 / r->dur) : 0;
  return s < 0 ? 0 : s > 99 ? 99 : s;
}
int lv_ready_stop(LvReady *r, int ms) {
  const int64_t by = now_us() + ms * 1000LL;
  r->stop = 1;
  if (r->started) {
    if (r->in) r->in->wake(r->in);
    while (!r->over) { if (now_us() >= by) return 0; sceKernelDelayThread(3000); }
    pthread_join(r->th, NULL);
  }
  const int whole = r->g.done;
  if (r->in) { if (r->fd >= 0) sceIoClose(r->fd); __sync_sub_and_fetch(&r->in->held, 1); } else lv_close(&r->lf);
  if (!whole) sceIoRemove(r->to);
  pthread_cond_destroy(&r->cv);
  pthread_mutex_destroy(&r->mx);
  memset(r->key, 0, sizeof r->key);
  memset(r->to_key, 0, sizeof r->to_key);
  free(r);
  return whole ? 2 : 1;
}
