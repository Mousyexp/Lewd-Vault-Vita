#include "remux.h"
#include <stdlib.h>
#include <string.h>
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/mathematics.h>

#if LIBAVFORMAT_VERSION_MAJOR < 61
typedef uint8_t Out;
#else
typedef const uint8_t Out;
#endif
enum { BUF = 64 * 1024, HEAD = 64, WAITS = 400 };

struct LvRemux {
  LvRemuxRead read; void *u; int64_t size; volatile int *stop;
  int64_t in; int failed;
  AVFormatContext *i, *o;
  AVIOContext *ic, *oc;
  AVStream *vi, *ai;
  AVPacket *p, *held[WAITS]; int nheld, nput; // (the first ones, kept until both their beginnings are known)
  int64_t off; int offs;                      // (what's taken off all its times: µs)
  int64_t last[2];
  int over;
  // the MP4: its first bytes, its pictures and sound up to `data`, and its index after them
  uint8_t head[HEAD], *tail; int64_t data, ntail, ctail;
  int64_t w; int second, ending;              // (where it's written; the second time through; its last bytes are being written)
  uint8_t *buf; size_t nbuf, cbuf; int64_t bat; // (made and not read yet: from byte bat on)
};

static int in_read(void *u, uint8_t *b, int n) {
  LvRemux *r = u;
  if (r->stop && *r->stop) return AVERROR_EXIT;
  const int64_t k = r->in < r->size ? r->read(r->u, r->in, b, (int)(r->size - r->in < n ? r->size - r->in : n)) : 0;
  if (k < 0) { r->failed = 1; return AVERROR(EIO); }
  if (!k) return AVERROR_EOF;
  r->in += k;
  return (int)k;
}
static int64_t in_seek(void *u, int64_t off, int whence) {
  LvRemux *r = u;
  if (whence & AVSEEK_SIZE) return r->size;
  whence &= ~AVSEEK_FORCE;
  const int64_t to = whence == SEEK_SET ? off : whence == SEEK_CUR ? r->in + off : r->size + off;
  if (to < 0 || to > r->size) return -1;
  return r->in = to;
}
static int out_write(void *u, Out *b, int n) {
  LvRemux *r = u;
  for (int k = 0; k < n && r->w + k < HEAD; k++) if (!r->second) r->head[r->w + k] = b[k]; // (its first bytes are gone back to at the end: as they are then)
  if (r->ending && !r->second && r->w >= r->data) {
    const int64_t at = r->w - r->data;
    if (at + n > r->ctail) {
      const int64_t c = (at + n) * 3 / 2 + 4096;
      uint8_t *t = realloc(r->tail, (size_t)c);
      if (!t) { r->failed = 1; return AVERROR(ENOMEM); }
      r->tail = t; r->ctail = c;
    }
    if (at > r->ntail) memset(r->tail + r->ntail, 0, (size_t)(at - r->ntail));
    memcpy(r->tail + at, b, (size_t)n);
    if (at + n > r->ntail) r->ntail = at + n;
  } else if (r->second && !r->ending) {
    if (r->nbuf + (size_t)n > r->cbuf) {
      const size_t c = (r->nbuf + (size_t)n) * 3 / 2;
      uint8_t *t = realloc(r->buf, c);
      if (!t) { r->failed = 1; return AVERROR(ENOMEM); }
      r->buf = t; r->cbuf = c;
    }
    memcpy(r->buf + r->nbuf, b, (size_t)n);
    r->nbuf += (size_t)n;
  }
  r->w += n;
  return n;
}
static int64_t out_seek(void *u, int64_t off, int whence) {
  LvRemux *r = u;
  if (whence & AVSEEK_SIZE) return -1;
  whence &= ~AVSEEK_FORCE;
  if (whence == SEEK_CUR) off += r->w; else if (whence != SEEK_SET) return -1;
  return off < 0 ? -1 : (r->w = off);
}

static void shut(LvRemux *r) {
  for (int k = r->nput; k < r->nheld; k++) av_packet_free(&r->held[k]);
  r->nheld = r->nput = 0;
  av_packet_free(&r->p);
  if (r->i) avformat_close_input(&r->i);
  if (r->ic) { av_freep(&r->ic->buffer); avio_context_free(&r->ic); }
  if (r->o) { avformat_free_context(r->o); r->o = NULL; }
  if (r->oc) { av_freep(&r->oc->buffer); avio_context_free(&r->oc); }
  r->vi = r->ai = NULL;
}
static AVIOContext *io(LvRemux *r, int out) {
  uint8_t *b = av_malloc(BUF);
  AVIOContext *c = b ? avio_alloc_context(b, BUF, out, r, out ? NULL : in_read, out ? out_write : NULL, out ? out_seek : in_seek) : NULL;
  if (!c) av_free(b);
  return c;
}
static AVStream *add(LvRemux *r, const AVStream *s) {
  AVStream *o = avformat_new_stream(r->o, NULL);
  if (!o || avcodec_parameters_copy(o->codecpar, s->codecpar) < 0) return NULL;
  o->codecpar->codec_tag = 0;
  o->time_base = s->time_base;
  o->avg_frame_rate = s->avg_frame_rate;
  return o;
}
// (both files opened, and what comes before the first picture written)
static int begin(LvRemux *r) {
  r->in = r->w = 0; r->over = r->ending = r->failed = 0;
  r->offs = 0; r->off = 0;
  r->last[0] = r->last[1] = INT64_MIN;
  if (!(r->ic = io(r, 0)) || !(r->oc = io(r, 1)) || !(r->i = avformat_alloc_context()) || !(r->p = av_packet_alloc())) return -1;
  r->i->pb = r->ic;
  r->i->skip_estimate_duration_from_pts = 1;
  if (avformat_open_input(&r->i, NULL, NULL, NULL) < 0) return -1;
  r->i->probesize = 4 << 20;
  r->i->max_analyze_duration = 2 * AV_TIME_BASE;
  avformat_find_stream_info(r->i, NULL);
  for (unsigned k = 0; k < r->i->nb_streams; k++) {
    AVStream *s = r->i->streams[k];
    if (s->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !r->vi && s->codecpar->width > 0) r->vi = s;
    else if (s->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && !r->ai && s->codecpar->sample_rate > 0) r->ai = s;
    else s->discard = AVDISCARD_ALL;
  }
  if (!r->vi || avformat_alloc_output_context2(&r->o, NULL, "mp4", NULL) < 0 || !r->o) return -1;
  r->o->pb = r->oc;
  r->o->flags |= AVFMT_FLAG_CUSTOM_IO | AVFMT_FLAG_BITEXACT;
  if (r->ai && avformat_query_codec(r->o->oformat, r->ai->codecpar->codec_id, FF_COMPLIANCE_NORMAL) != 1) { r->ai->discard = AVDISCARD_ALL; r->ai = NULL; }
  if (!add(r, r->vi) || (r->ai && !add(r, r->ai))) return -1;
  return avformat_write_header(r->o, NULL) < 0 ? -1 : 0;
}
static int64_t us(const AVPacket *p, const AVStream *s) { const int64_t t = p->dts != AV_NOPTS_VALUE ? p->dts : p->pts; return t == AV_NOPTS_VALUE ? AV_NOPTS_VALUE : av_rescale_q(t, s->time_base, AV_TIME_BASE_Q); }
static int put(LvRemux *r, AVPacket *p) {
  const int a = p->stream_index != r->vi->index;
  const AVStream *in = a ? r->ai : r->vi, *out = r->o->streams[a];
  const int64_t off = av_rescale_q(r->off, AV_TIME_BASE_Q, in->time_base);
  if (p->dts == AV_NOPTS_VALUE) p->dts = p->pts;
  if (p->dts == AV_NOPTS_VALUE) return 0; // (it doesn't say when it is: nothing to go by)
  if (p->pts == AV_NOPTS_VALUE) p->pts = p->dts;
  p->pts -= off; p->dts -= off;
  av_packet_rescale_ts(p, in->time_base, out->time_base);
  if (p->dts <= r->last[a] && r->last[a] != INT64_MIN) p->dts = r->last[a] + 1; // (a step back where two pieces meet)
  if (p->pts < p->dts) p->pts = p->dts;
  r->last[a] = p->dts;
  p->stream_index = a;
  p->pos = -1;
  return av_write_frame(r->o, p) < 0 ? -1 : 0;
}
// (one more of its packets: 1; 0 it's over; -1 it failed)
static int step(LvRemux *r) {
  if (r->stop && *r->stop) return -1;
  if (!r->offs) { // (both begin somewhere: the earlier of the two is the start)
    int64_t at[2] = {AV_NOPTS_VALUE, r->ai ? AV_NOPTS_VALUE : 0};
    while (r->nheld < WAITS && (at[0] == AV_NOPTS_VALUE || at[1] == AV_NOPTS_VALUE)) {
      AVPacket *p = av_packet_alloc();
      if (!p) return -1;
      if (av_read_frame(r->i, p) < 0) { av_packet_free(&p); break; }
      const int a = p->stream_index == r->vi->index ? 0 : r->ai && p->stream_index == r->ai->index ? 1 : -1;
      if (a < 0) { av_packet_free(&p); continue; }
      if (at[a] == AV_NOPTS_VALUE) at[a] = us(p, a ? r->ai : r->vi);
      r->held[r->nheld++] = p;
    }
    if (at[0] == AV_NOPTS_VALUE) return -1;
    r->off = r->ai && at[1] != AV_NOPTS_VALUE && at[1] < at[0] ? at[1] : at[0];
    r->offs = 1;
  }
  if (r->nput < r->nheld) {
    const int bad = put(r, r->held[r->nput]);
    av_packet_free(&r->held[r->nput++]);
    return bad || r->failed ? -1 : 1;
  }
  const int e = av_read_frame(r->i, r->p);
  if (e < 0) return e == AVERROR_EOF && !r->failed ? 0 : -1;
  const int mine = r->p->stream_index == r->vi->index || (r->ai && r->p->stream_index == r->ai->index);
  const int bad = mine && put(r, r->p) != 0;
  av_packet_unref(r->p);
  return bad || r->failed ? -1 : 1;
}
LvRemux *lv_remux_open(LvRemuxRead read, void *u, int64_t size, volatile int *stop, const char **why) {
  LvRemux *r = calloc(1, sizeof *r);
  const char *none;
  int k = -1;
  if (!why) why = &none;
  *why = "Not enough memory";
  if (!r) return NULL;
  r->read = read; r->u = u; r->size = size; r->stop = stop;
  *why = "The video can't be made into an MP4";
  if (begin(r) == 0) {
    while ((k = step(r)) > 0) {}
    if (k == 0) {
      av_write_frame(r->o, NULL);
      avio_flush(r->oc);
      r->data = r->w;
      r->ending = 1;
      if (av_write_trailer(r->o) < 0) k = -1;
      avio_flush(r->oc);
      if (r->oc->error < 0 || r->failed || r->ntail <= 0 || r->data <= HEAD) k = -1;
    }
  }
  shut(r);
  if (k != 0) { lv_remux_close(r); return NULL; }
  r->second = 1;
  r->bat = -1;
  return r;
}
int64_t lv_remux_size(const LvRemux *r) { return r->data + r->ntail; }
int lv_remux_read(LvRemux *r, int64_t at, uint8_t *b, int n) {
  int got = 0;
  while (got < n && at < r->data + r->ntail) {
    int64_t k;
    if (at < HEAD) { k = HEAD - at < n - got ? HEAD - at : n - got; memcpy(b + got, r->head + at, (size_t)k); }
    else if (at >= r->data) { k = r->data + r->ntail - at < n - got ? r->data + r->ntail - at : n - got; memcpy(b + got, r->tail + (at - r->data), (size_t)k); }
    else {
      if (r->bat < 0 || at < r->bat) { // (from its beginning on, once more)
        shut(r);
        r->nbuf = 0; r->bat = 0;
        if (begin(r) != 0) { r->bat = -1; return -1; }
      }
      while (at >= r->bat + (int64_t)r->nbuf) {
        // (what's been read goes; the next of it is made)
        r->bat += (int64_t)r->nbuf; r->nbuf = 0;
        const int s = r->over ? 0 : step(r);
        if (s < 0) return -1;
        if (!s) { if (r->over) return -1; r->over = 1; av_write_frame(r->o, NULL); }
        if (s && r->oc->buf_ptr - r->oc->buffer < BUF / 2 && !r->nbuf) continue;
        avio_flush(r->oc);
        if (r->failed) return -1;
      }
      int64_t have = r->bat + (int64_t)r->nbuf < r->data ? r->bat + (int64_t)r->nbuf : r->data;
      k = have - at < n - got ? have - at : n - got;
      if (k <= 0) return -1; // (it came to less than it did before)
      memcpy(b + got, r->buf + (at - r->bat), (size_t)k);
    }
    got += (int)k; at += k;
  }
  return got;
}
void lv_remux_close(LvRemux *r) {
  if (!r) return;
  shut(r);
  free(r->tail); free(r->buf);
  free(r);
}
