// The system's own player (sceAvPlayer), made up, for player_test.c: what's known of it, and at its worst where
// nothing is. It reads the file by the app's readOffset, whole pieces at a time and ahead of what it plays, on a
// thread of its own; it starts at the key frame before wherever it's sent; it can't be sent anywhere while a read
// of its is still waited for (the call stays in there meanwhile); and it says nothing of any of it.
enum { SYS_AHEAD = 48, SYS_FRAMES = 2 };
static int sys_dumb;      // (it takes it, reads on, and never shows a thing)
static int sys_takes;     // (it opens what it's given)
static int sys_exact;     // (it says it's where it was sent, not at the key frame it starts from)
static int sys_lazy;      // (it reads nothing while it's told to stand still)
static int sys_stale;     // (sent elsewhere, it first hands over two more of those it had ready)
static int sys_piece = 64 * 1024; // (it reads so much at a time)
static struct {
  SceAvPlayerInitData i;
  int on, ready, started, paused, quit, over, reading, eof, jump, jumps, ended, held; // (held: how long the longest call stayed in there, ms)
  int64_t jump_to, clock, since, last; // (its time: `clock` at `since` while it plays)
  AVFormatContext *f; AVIOContext *io; int64_t at, size;
  int vs, as;
  AVCodecContext *c, *a;
  AVPacket *q[SYS_AHEAD]; int nq;
  AVFrame *fr;
  uint8_t *tex[SYS_FRAMES]; int cur;
  pthread_t t;
  pthread_mutex_t m; pthread_cond_t cv;
  int stale; uint64_t ts; int w, h;
  int64_t from[64]; int nfrom; // (where its reads began since it was sent somewhere last)
} sys;
static int sys_io(void *u, uint8_t *b, int n) {
  if (sys.at >= sys.size) return AVERROR_EOF;
  if (n > sys.size - sys.at) n = (int)(sys.size - sys.at);
  if (sys.nfrom < 64) sys.from[sys.nfrom++] = sys.at;
  sys.reading = 1;
  const int r = sys.i.fileReplacement.readOffset(sys.i.fileReplacement.objectPointer, b, (uint64_t)sys.at, (uint32_t)n);
  sys.reading = 0;
  if (r != n && !sys.quit) CHECK(r < 0, "the system player asked for %d bytes at %lld and got %d", n, (long long)sys.at, r);
  if (r <= 0) return AVERROR(EIO);
  sys.at += r;
  return r;
}
static int64_t sys_seek(void *u, int64_t to, int how) {
  if (how & AVSEEK_SIZE) return sys.size;
  how &= ~AVSEEK_FORCE;
  sys.at = how == SEEK_SET ? to : how == SEEK_CUR ? sys.at + to : sys.size + to;
  return sys.at;
}
static int64_t sys_ms(const AVStream *s, int64_t t) { return t == AV_NOPTS_VALUE ? 0 : av_rescale_q(t, s->time_base, MS); }
static int64_t sys_now(void) { return sys.clock + (sys.started && !sys.paused && !sys.ended && sys.since ? (vtime - sys.since) / 1000 : 0); }
static void *sys_main(void *u) {
  int here = 0; // (going on from there: its clock starts with the first picture)
  while (!sys.quit) {
    pthread_mutex_lock(&sys.m);
    while (!sys.quit && !sys.jump && (sys.nq >= SYS_AHEAD || sys.eof || (sys_lazy && sys.paused))) sim_cond_wait(&sys.cv, &sys.m);
    const int jump = sys.jump;
    const int64_t to = sys.jump_to;
    pthread_mutex_unlock(&sys.m);
    if (sys.quit) break;
    if (jump) {
      sys.nfrom = 0;
      avio_flush(sys.f->pb);
      av_seek_frame(sys.f, sys.vs, av_rescale_q(to, MS, sys.f->streams[sys.vs]->time_base), AVSEEK_FLAG_BACKWARD);
      pthread_mutex_lock(&sys.m);
      while (sys.nq) av_packet_free(&sys.q[--sys.nq]);
      avcodec_flush_buffers(sys.c);
      sys.jump = 0; sys.eof = 0; sys.ended = 0; sys.last = -1; here = 1;
      if (sys_exact) { sys.clock = to; sys.since = 0; }
      sim_cond_broadcast(&sys.cv);
      pthread_mutex_unlock(&sys.m);
    }
    AVPacket *p = av_packet_alloc();
    const int r = av_read_frame(sys.f, p);
    pthread_mutex_lock(&sys.m);
    if (r < 0 || sys.jump || sys.nq >= SYS_AHEAD || p->stream_index != sys.vs) { if (r < 0) sys.eof = 1; av_packet_free(&p); }
    else {
      if (here && !sys_exact) { sys.clock = sys_ms(sys.f->streams[sys.vs], p->pts); sys.since = 0; }
      here = 0;
      sys.q[sys.nq++] = p;
    }
    pthread_mutex_unlock(&sys.m);
  }
  sys.over = 1;
  return NULL;
}
SceAvPlayerHandle sceAvPlayerInit(SceAvPlayerInitData *i) {
  if (!sys_takes) return 0;
  CHECK(!sys.on, "two of the system's players at once");
  CHECK(!hw.lib, "the system's player while our own has the hardware");
  memset(&sys, 0, sizeof sys);
  sys.i = *i; sys.on = 1; sys.last = -1;
  pthread_mutex_init(&sys.m, NULL); pthread_cond_init(&sys.cv, NULL);
  return 1;
}
int sceAvPlayerAddSource(SceAvPlayerHandle h, const char *path) {
  if (!sys_takes || sys.i.fileReplacement.open(sys.i.fileReplacement.objectPointer, path) < 0) return -1;
  sys.size = (int64_t)sys.i.fileReplacement.size(sys.i.fileReplacement.objectPointer);
  sys.io = avio_alloc_context(av_malloc((size_t)sys_piece), sys_piece, 0, NULL, sys_io, NULL, sys_seek);
  sys.f = avformat_alloc_context();
  sys.f->pb = sys.io;
  if (avformat_open_input(&sys.f, NULL, NULL, NULL) < 0) return -1;
  sys.vs = av_find_best_stream(sys.f, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
  sys.as = av_find_best_stream(sys.f, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
  if (sys.vs < 0) return -1;
  const AVCodec *c = avcodec_find_decoder(sys.f->streams[sys.vs]->codecpar->codec_id);
  sys.c = avcodec_alloc_context3(c);
  avcodec_parameters_to_context(sys.c, sys.f->streams[sys.vs]->codecpar);
  sys.c->thread_count = 1;
  avcodec_open2(sys.c, c, NULL);
  sys.fr = av_frame_alloc();
  sim_create(&sys.t, NULL, sys_main, NULL);
  if (sys_dumb) return 0;
  sys.i.eventReplacement.eventCallback(sys.i.eventReplacement.objectPointer, SCE_AVPLAYER_STATE_READY, 0, NULL);
  sys.ready = 1;
  return 0;
}
int sceAvPlayerSetLooping(SceAvPlayerHandle h, int on) { return 0; }
int sceAvPlayerStreamCount(SceAvPlayerHandle h) { return sys.as >= 0 ? 2 : 1; }
int sceAvPlayerEnableStream(SceAvPlayerHandle h, uint32_t s) { return 0; }
int sceAvPlayerGetStreamInfo(SceAvPlayerHandle h, uint32_t k, SceAvPlayerStreamInfo *i) {
  const AVStream *s = sys.f->streams[k ? sys.as : sys.vs];
  i->type = k ? SCE_AVPLAYER_AUDIO : SCE_AVPLAYER_VIDEO;
  i->duration = (uint64_t)sys_ms(s, s->duration);
  return 0;
}
int sceAvPlayerStart(SceAvPlayerHandle h) { sys.started = 1; return 0; }
int sceAvPlayerStop(SceAvPlayerHandle h) {
  pthread_mutex_lock(&sys.m);
  sys.quit = 1;
  sim_cond_broadcast(&sys.cv);
  pthread_mutex_unlock(&sys.m);
  for (int k = 0; !sys.over && sys.f && k < 2000; k++) sleep_us(1000);
  CHECK(sys.over || !sys.f, "the system's player can't be stopped: a read of its never ends");
  return 0;
}
int sceAvPlayerClose(SceAvPlayerHandle h) {
  if (!sys.over && sys.f) return -1;
  if (sys.t) pthread_join(sys.t, NULL);
  while (sys.nq) av_packet_free(&sys.q[--sys.nq]);
  if (sys.c) avcodec_free_context(&sys.c);
  if (sys.fr) av_frame_free(&sys.fr);
  if (sys.f) avformat_close_input(&sys.f);
  if (sys.io) { av_freep(&sys.io->buffer); avio_context_free(&sys.io); }
  for (int k = 0; k < SYS_FRAMES; k++) if (sys.tex[k]) sys.i.memoryReplacement.deallocateTexture(sys.i.memoryReplacement.objectPointer, sys.tex[k]);
  sys.i.fileReplacement.close(sys.i.fileReplacement.objectPointer);
  pthread_cond_destroy(&sys.cv); pthread_mutex_destroy(&sys.m);
  sys.on = 0;
  return 0;
}
int sceAvPlayerIsActive(SceAvPlayerHandle h) { return sys.ready && !sys.ended; }
int sceAvPlayerGetAudioData(SceAvPlayerHandle h, SceAvPlayerFrameInfo *f) { return 0; }
int sceAvPlayerGetVideoData(SceAvPlayerHandle h, SceAvPlayerFrameInfo *f) {
  if (!sys.started || sys.paused) return 0;
  if (sys.stale > 0 && sys.tex[sys.cur]) { sys.stale--; f->pData = sys.tex[sys.cur]; f->timeStamp = sys.ts; f->details.video.width = (unsigned)sys.w; f->details.video.height = (unsigned)sys.h; return 1; }
  int got = 0;
  pthread_mutex_lock(&sys.m);
  if (!sys.jump) for (;;) {
    if (sys.fr->width && sys.last < 0) sys.last = sys_ms(sys.f->streams[sys.vs], sys.fr->pts); // (one's in hand)
    if (sys.last >= 0 && sys.fr->width) {
      if (!sys.since) sys.since = vtime;
      if (sys.last > sys_now()) break;
      got = 1;
      const int w = (sys.fr->width + 15) & ~15, hh = (sys.fr->height + 15) & ~15;
      sys.cur = (sys.cur + 1) % SYS_FRAMES;
      if (!sys.tex[sys.cur]) sys.tex[sys.cur] = sys.i.memoryReplacement.allocateTexture(sys.i.memoryReplacement.objectPointer, 256, (uint32_t)(w * hh * 3 / 2));
      if (!sys.tex[sys.cur]) { got = 0; break; }
      for (int y = 0; y < hh; y++) for (int x = 0; x < w; x++) sys.tex[sys.cur][y * w + x] = sys.fr->data[0][y * sys.fr->height / hh * sys.fr->linesize[0] + x * sys.fr->width / w];
      f->pData = sys.tex[sys.cur];
      f->details.video.width = (unsigned)(sys.w = w); f->details.video.height = (unsigned)(sys.h = hh);
      f->timeStamp = sys.ts = (uint64_t)sys.last;
      av_frame_unref(sys.fr);
      sys.last = -1;
      break;
    }
    if (!sys.nq) { if (sys.eof) { sys.clock = sys_now(); sys.ended = 1; } else if (sys.since) { sys.clock = sys_now(); sys.since = 0; } break; } // (nothing to go on with: its clock stands)
    if (avcodec_send_packet(sys.c, sys.q[0]) < 0) {}
    av_packet_free(&sys.q[0]);
    memmove(sys.q, sys.q + 1, (size_t)--sys.nq * sizeof *sys.q);
    sim_cond_broadcast(&sys.cv);
    avcodec_receive_frame(sys.c, sys.fr);
  }
  pthread_mutex_unlock(&sys.m);
  return got;
}
uint64_t sceAvPlayerCurrentTime(SceAvPlayerHandle h) { return (uint64_t)sys_now(); }
static void sys_in(int64_t t) { const int ms = (int)((vtime - t) / 1000); if (ms > sys.held) sys.held = ms; }
int sceAvPlayerJumpToTime(SceAvPlayerHandle h, uint64_t ms) {
  const int64_t t = vtime;
  pthread_mutex_lock(&sys.m);
  sys.jump = 1; sys.jumps++; sys.jump_to = (int64_t)ms;
  sim_cond_broadcast(&sys.cv);
  while (sys.jump && !sys.quit) sim_cond_wait(&sys.cv, &sys.m);
  if (sys.fr) { av_frame_unref(sys.fr); sys.last = -1; }
  if (sys_stale) sys.stale = 2;
  pthread_mutex_unlock(&sys.m);
  sys_in(t);
  return 0;
}
int sceAvPlayerPause(SceAvPlayerHandle h) { if (!sys.paused) { sys.clock = sys_now(); sys.paused = 1; } return 0; }
int sceAvPlayerResume(SceAvPlayerHandle h) {
  if (!sys.paused) return 0;
  sys.paused = 0;
  if (sys.since) sys.since = vtime;
  sim_cond_broadcast(&sys.cv);
  return 0;
}
int sceAvPlayerSetTrickSpeed(SceAvPlayerHandle h, int pct) { return 0; }
