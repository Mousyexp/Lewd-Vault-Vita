// The video player (src/media/video.c, as it is) on a Vita made of thin air: a screen of 59.94 a second,
// a sound port that plays its blocks one after the other, H.264 "hardware" that takes its time and hands
// pictures out late, a memory card, downloads that come slowly, stop or fail. Time is made up too: it
// moves on only when every thread waits, so a minute of video takes a second, a run is the same every
// time, and threads that wait for each other for good are caught.
// The videos (player_media.sh) carry their own time, in each picture (its number, as black and white
// bars) and in the sound: so what's on the screen is checked against what's heard then.
#define _GNU_SOURCE
#include "../src/core/lvcrypt.h"
#include <dirent.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>

// ======================= time and threads =======================
static pthread_mutex_t G = PTHREAD_MUTEX_INITIALIZER;
typedef struct Wait { struct Wait *next; const void *on; int64_t at; int woken; pthread_cond_t c; } Wait;
static Wait *waits;       // (newest first)
static int running = 1;   // (threads not waiting)
static int64_t vtime = 1000000;
static const char *test = "";
static int bad;
static void fail(const char *f, ...) {
  va_list a;
  va_start(a, f);
  fprintf(stderr, "player: %s: ", test); vfprintf(stderr, f, a); fprintf(stderr, " (at %.3f s)\n", vtime / 1e6);
  va_end(a);
  bad++;
}
#define CHECK(x, ...) do { if (!(x)) fail(__VA_ARGS__); } while (0)
static void advance(void) { // (nobody's running: on to the first who waits for a time)
  Wait **best = NULL;
  for (Wait **p = &waits; *p; p = &(*p)->next) if (!(*p)->on && (!best || (*p)->at <= (*best)->at)) best = p;
  if (!best) { fail("every thread waits for another"); fflush(stderr); _exit(2); }
  Wait *w = *best;
  *best = w->next;
  if (w->at > vtime) vtime = w->at;
  w->woken = 1; running++;
  pthread_cond_signal(&w->c);
}
static void wait_here(Wait *w) {
  w->next = waits; waits = w;
  if (--running == 0) advance();
  while (!w->woken) pthread_cond_wait(&w->c, &G);
}
static void sleep_until(int64_t at) {
  pthread_mutex_lock(&G);
  Wait w = {.at = at, .c = PTHREAD_COND_INITIALIZER};
  if (at > vtime) wait_here(&w);
  pthread_mutex_unlock(&G);
}
static void sleep_us(int64_t us) { sleep_until(vtime + us); }
static int sim_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) {
  pthread_mutex_lock(&G);
  Wait w = {.on = c, .c = PTHREAD_COND_INITIALIZER};
  pthread_mutex_unlock(m);
  wait_here(&w);
  pthread_mutex_unlock(&G);
  return pthread_mutex_lock(m);
}
// (for a time at most: woken before that or not, whoever waits looks again)
static int sim_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *t) { pthread_mutex_unlock(m); sleep_us(5000); return pthread_mutex_lock(m); }
static int sim_cond_broadcast(pthread_cond_t *c) {
  pthread_mutex_lock(&G);
  for (Wait **p = &waits; *p;) {
    Wait *w = *p;
    if (w->on != c) { p = &w->next; continue; }
    *p = w->next;
    w->woken = 1; running++;
    pthread_cond_signal(&w->c);
  }
  pthread_mutex_unlock(&G);
  return 0;
}
typedef struct { void *(*f)(void *); void *arg; } Start;
static int nthreads, nconds; // (made and not ended: nothing left behind)
static void *thread_main(void *p) {
  Start s = *(Start *)p;
  free(p);
  void *r = s.f(s.arg);
  pthread_mutex_lock(&G);
  nthreads--;
  if (--running == 0) advance();
  pthread_mutex_unlock(&G);
  return r;
}
static int sim_create(pthread_t *t, const pthread_attr_t *a, void *(*f)(void *), void *arg) {
  Start *s = malloc(sizeof *s);
  *s = (Start){f, arg};
  pthread_mutex_lock(&G);
  running++; nthreads++;
  pthread_mutex_unlock(&G);
  return pthread_create(t, NULL, thread_main, s);
}
static int sim_cond_init(pthread_cond_t *c, const pthread_condattr_t *a) { nconds++; return pthread_cond_init(c, a); }
static int sim_cond_destroy(pthread_cond_t *c) { nconds--; return pthread_cond_destroy(c); }

// ======================= the machine =======================
static int64_t card_us = 700, card_rate = 9;   // (the memory card: what a read costs, and its MB/s)
static int64_t dec_us = 7000, dec_key_us = 15000, soft_us = 9000; // (a picture decoded: by the hardware, a key one, in software)
static double nolf_as = 1;                     // (how much of that it takes with its edges not smoothed)
static volatile double beside = 1;             // (and how much longer with a download beside it)
static int room[4] = {0, 60 << 20, 26 << 20, 40 << 20}; // (memory left: of video, of main memory in one piece, of main memory)
#define ROOM(type) room[(type) == SCE_KERNEL_MEMBLOCK_TYPE_USER_RW ? 3 : (type)]
static int64_t make_us = 9000, code_us = 9000; // (a video made ready first: a picture decoded for that, and put down again)
static volatile int made_now;                  // (pictures made ready)
static int64_t card_free = 4000000000ll;       // (room on the card)
static int64_t card_takes = -1;                // (so much more can be written to it, whatever it says; -1: all there is)
static int hw_times = 1;                       // (the time the hardware puts on its pictures: 1 each one's own, 0 none, 2 the one of what was sent last)
static int hw_sent;                            // (it hands each picture over as soon as it's decoded, not in the order they're shown)
static int hw_mute;                            // (and nothing at all of the greys it's tried on: avc_steps.h)
static int hw_keeps;                           // (...once this many more have gone in after it)
static int hw_ends = 1, hw_clears = 1;         // (it hands over what it holds when asked: 2 but takes nothing right after that; it forgets it when told)
static int64_t hw_writes_us;                   // (how much later than it says a picture is all there)
static int hw_key_drops;                       // (a key frame in, and what it still held never comes out)
static int hw_nv12 = 3;                        // (it does NV12: 1 in video memory, 2 in main memory in one piece; 0 it says so, -1 it doesn't, and puts it elsewhere)
static int64_t card_stops;                     // (it stops for this long, once, at its next read)
static size_t sim_read_at(LvFile *lf, uint64_t off, void *buf, size_t n) {
  size_t got = lv_read_at(lf, off, buf, n);
  int64_t stop = card_stops;
  card_stops = 0;
  if (stop) sleep_us(stop);
  sleep_us(card_us + (int64_t)got / card_rate);
  return got;
}
static int64_t easy_us;                        // (a made ready one's picture decoded, where that's not as much as any other's: MPEG-4)
static int sim_send_packet(AVCodecContext *c, const AVPacket *p) {
  const int64_t us = easy_us && c->codec_id == AV_CODEC_ID_MPEG4 ? easy_us : soft_us;
  if (c->codec_type == AVMEDIA_TYPE_VIDEO && p) sleep_us((int64_t)((double)us * beside * (c->skip_loop_filter >= AVDISCARD_ALL ? nolf_as : 1)));
  return avcodec_send_packet(c, p);
}
static int sim_make_packet(AVCodecContext *c, const AVPacket *p) { if (p) sleep_us(make_us); return avcodec_send_packet(c, p); }
static int sim_make_frame(AVCodecContext *c, const AVFrame *f) { if (f) { sleep_us(code_us); made_now++; } return avcodec_send_frame(c, f); }
#define pthread_cond_timedwait sim_cond_timedwait
#define pthread_cond_wait sim_cond_wait
#define pthread_cond_broadcast sim_cond_broadcast
#define pthread_cond_init sim_cond_init
#define pthread_cond_destroy sim_cond_destroy
#define pthread_create sim_create
#define lv_read_at sim_read_at
// (a decoder there's only memory for with one picture at a time)
static int one_at_a_time;
static int sim_open2(AVCodecContext *x, const AVCodec *c, AVDictionary **o) { return one_at_a_time && x->codec_type == AVMEDIA_TYPE_VIDEO && x->thread_count != 1 ? AVERROR(ENOMEM) : avcodec_open2(x, c, o); }
#define avcodec_open2 sim_open2
#define avcodec_send_packet sim_send_packet
void lv_threads_decode(int on) {}
#ifdef LV_DEBUG
void lv_log_line(const char *b, int n) { fprintf(stderr, "[%8.3f] %.*s", vtime / 1e6, n, b); }
#endif
static double fps;
#define V_wide 338 // (the pictures of the films it's tried on)
#include "../src/media/video.c"
#undef avcodec_open2
#undef avcodec_send_packet
#undef LOG
#undef HEAD
#define avcodec_send_packet sim_make_packet
#define avcodec_send_frame sim_make_frame
#define now_us ready_now_us // (both have some of a kind)
#define tell ready_tell
#define MS READY_MS
#include "../src/media/ready.c"
#undef avcodec_send_packet
#undef avcodec_send_frame
#undef now_us
#undef tell
#undef MS
#undef MOST
#undef lv_read_at

uint64_t sceKernelGetProcessTimeWide(void) { return (uint64_t)vtime; }
static void hw_ink_dry(int now);
static int room_asked, room_gives; // (how often the app was asked for video memory; how much it finds then)
static int room_was; // (video memory there was before it)
int sceKernelDelayThread(unsigned us) {
  sleep_us(us); hw_ink_dry(0);
  if (lv_video_wants()) { room_asked++; room[1] += room_gives; room_was += room_gives; lv_video_made_room(); }
  return 0;
}
int sceKernelGetThreadId(void) { return 1; }
int sceKernelChangeThreadCpuAffinityMask(SceUID t, int mask) { return 0; }
int sceKernelChangeThreadPriority(SceUID t, int prio) { return 0; }
static struct { int (*f)(SceSize, void *); char arg[16]; SceSize n; int used; } kthreads[16];
static void *kthread_main(void *p) { const int k = (int)(intptr_t)p; kthreads[k].f(kthreads[k].n, kthreads[k].arg); kthreads[k].used = 0; return NULL; }
SceUID sceKernelCreateThread(const char *name, int (*f)(SceSize, void *), int prio, int stack, int attr, int mask, void *opt) {
  for (int k = 0; k < 16; k++) if (!kthreads[k].used) { kthreads[k].used = 1; kthreads[k].f = f; return k; }
  return -1;
}
int sceKernelStartThread(SceUID t, SceSize n, void *arg) {
  pthread_t p;
  memcpy(kthreads[t].arg, arg, n); kthreads[t].n = n;
  sim_create(&p, NULL, kthread_main, (void *)(intptr_t)t);
  return pthread_detach(p);
}
int sceKernelExitDeleteThread(int r) { return r; }
static int semas[8]; // (what's in each, and one more; 0: there's none)
SceUID sceKernelCreateSema(const char *name, SceUInt attr, int val, int max, void *opt) { for (int k = 1; k < 8; k++) if (!semas[k]) { semas[k] = val + 1; return k; } return -1; }
int sceKernelDeleteSema(SceUID s) { semas[s] = 0; return 0; }
int sceKernelSignalSema(SceUID s, int n) { semas[s] += n; return 0; }
int sceKernelWaitSema(SceUID s, int n, SceUInt *us) {
  for (int64_t until = vtime + (us ? *us : 1000000000); semas[s] <= n; sleep_us(1000)) if (vtime >= until) return -1;
  semas[s] -= n;
  return 0;
}
static struct { uint8_t *p; int size, type, mapped; } blocks[24];
static int nblocks;
SceUID sceKernelAllocMemBlock(const char *name, int type, unsigned size, SceKernelAllocMemBlockOpt *opt) {
  CHECK(size % (type == SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW ? 1u << 20 : type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW ? 1u << 18 : 4096u) == 0, "a block of %u bytes", size);
  if (ROOM(type) < (int)size) return -1;
  for (int k = 1; k < 24; k++) if (!blocks[k].p) { ROOM(type) -= (int)size; blocks[k].p = aligned_alloc(4096, size); blocks[k].size = (int)size; blocks[k].type = type; nblocks++; return k; }
  return -1;
}
int sceKernelGetMemBlockBase(SceUID m, void **base) { *base = blocks[m].p; return 0; }
int sceKernelFreeMemBlock(SceUID m) { CHECK(!blocks[m].mapped, "memory freed that the GPU still has"); ROOM(blocks[m].type) += blocks[m].size; free(blocks[m].p); blocks[m].p = NULL; nblocks--; return 0; }
static int block_of(const void *p) { for (int k = 1; k < 24; k++) if (blocks[k].p && (const uint8_t *)p >= blocks[k].p && (const uint8_t *)p < blocks[k].p + blocks[k].size) return k; return 0; }
SceUID sceKernelFindMemBlockByAddr(const void *p, unsigned n) { int b = block_of(p); return b ? b : -1; }
int sceKernelGetFreeMemorySize(SceKernelFreeMemorySizeInfo *i) { i->size_cdram = room[1]; i->size_phycont = room[2]; i->size_user = room[3]; return 0; }
SceUID sceIoOpen(const char *path, int flags, int mode) { return open(path, flags & SCE_O_WRONLY ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY, 0600); }
int sceIoClose(SceUID f) { return close(f); }
int sceIoRead(SceUID f, void *buf, SceSize n) { return (int)read(f, buf, n); }
int sceIoWrite(SceUID f, const void *buf, SceSize n) { return (int)write(f, buf, n); }
int sceIoSyncByFd(SceUID f, int flag) { return 0; }
int sceIoPread(SceUID f, void *buf, SceSize n, SceOff at) { int r = (int)pread(f, buf, n, at); sleep_us(card_us + r / card_rate); return r; }
int sceIoPwrite(SceUID f, const void *buf, SceSize n, SceOff at) {
  if (card_takes >= 0 && (card_takes -= n) < 0) { card_takes = 0; return -1; }
  int r = (int)pwrite(f, buf, n, at);
  sleep_us(card_us + r / card_rate);
  return r;
}
int sceIoRemove(const char *path) { // (not while it's open, as on the Vita)
  struct stat a, b;
  char l[300];
  int used = 0;
  if (stat(path, &a)) return -1;
  DIR *d = opendir("/proc/self/fd");
  for (struct dirent *e; d && (e = readdir(d));) { snprintf(l, sizeof l, "/proc/self/fd/%s", e->d_name); used |= !stat(l, &b) && a.st_ino == b.st_ino && a.st_dev == b.st_dev; }
  if (d) closedir(d);
  return used ? -1 : unlink(path);
}
int sceIoRename(const char *from, const char *to) { return access(to, F_OK) ? rename(from, to) : -1; } // (never over another)
int sceIoMkdir(const char *path, int mode) { return mkdir(path, 0700); }
int sceIoGetstat(const char *path, SceIoStat *st) { struct stat s; if (stat(path, &s)) return -1; memset(st, 0, sizeof *st); st->st_size = s.st_size; return 0; }
int sceIoDevctl(const char *dev, unsigned cmd, const void *in, int inlen, void *out, int outlen) { ((SceIoDevInfo *)out)->free_size = card_free; return 0; }
static DIR *folder[8];
SceUID sceIoDopen(const char *path) { for (int k = 1; k < 8; k++) if (!folder[k]) return (folder[k] = opendir(path)) ? k : -1; return -1; }
int sceIoDread(SceUID d, SceIoDirent *e) { struct dirent *f = readdir(folder[d]); if (f) snprintf(e->d_name, sizeof e->d_name, "%s", f->d_name); return f != NULL; }
int sceIoDclose(SceUID d) { closedir(folder[d]); folder[d] = NULL; return 0; }
int sceIoRmdir(const char *path) { return -1; }
int sceSysmoduleLoadModule(int m) { return 0; }

void vita2d_wait_rendering_done(void) {}
SceGxmContext *vita2d_get_context(void) { return NULL; }
int sceGxmTextureInitLinear(SceGxmTexture *t, const void *p, int fmt, unsigned w, unsigned h, unsigned mips) {
  int nv12 = fmt != SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, b = block_of(p);
  CHECK(w % (nv12 ? 16 : 8) == 0 && w && h && !(nv12 && h & 1) && w <= 4096 && h <= 4096, "a texture of %u x %u", w, h);
  CHECK(b && blocks[b].mapped, "a texture the GPU can't read");
  CHECK((const uint8_t *)p + (size_t)w * h * (nv12 ? 3 : 8) / 2 <= blocks[b].p + blocks[b].size, "a texture past its memory's end");
  *t = (SceGxmTexture){(uint8_t *)(uintptr_t)p, fmt, (int)w, (int)h, (int)w * (nv12 ? 1 : 4)};
  return 0;
}
int sceGxmTextureSetMinFilter(SceGxmTexture *t, int f) { return 0; }
int sceGxmTextureSetMagFilter(SceGxmTexture *t, int f) { return 0; }
int sceGxmTextureSetUAddrMode(SceGxmTexture *t, int m) { return 0; }
int sceGxmTextureSetVAddrMode(SceGxmTexture *t, int m) { return 0; }
static int yuv_is[2] = {-1, -1};
int sceGxmSetYuvProfile(SceGxmContext *c, unsigned index, int profile) { yuv_is[index] = profile; return 0; }
int sceGxmMapMemory(void *p, SceSize n, int attr) { int b = block_of(p); CHECK(b && !blocks[b].mapped, "mapped twice"); blocks[b].mapped = 1; return 0; }
int sceGxmUnmapMemory(void *p) { int b = block_of(p); CHECK(b && blocks[b].mapped, "unmapped, and not mapped"); blocks[b].mapped = 0; return 0; }


// ---- the H.264 hardware: libavcodec, a picture in, at most one out, as late as its B-frames need ----
// (one decoder at a time, its memory in one piece: 5 pictures of 1280 x 720 looked back at take 10.5 MB)
static struct { AVCodecContext *c; AVFrame *f; struct SwsContext *sws; int lib, fmt, refs, made; } hw; // (made: how many decoders)
static struct { uint32_t pts; int grey; } hw_q[20]; static int hw_qn; // (hw_sent: in there, in the order they went in)
static int hw_shut; // (hw_ends 2: until it's made anew)
static int hw_broken, hw_gone; // (every packet refused (1), or taken with nothing back (2), until the decoder's made anew; none can be made)
// (there are three ways to set it up: as games do it, for 1280 x 720 at most, either way round, and two of the system's own)
static int hw_big = 3;   // (which of those two take 1080p: 1 and 2, added up)
static int hw_way, hw_tried[3]; // (the one its library was started by; how often each was)
static int hw_level;     // (the highest it takes, 0 any; below 0: only that one)
static int hw_fulls;     // (every so many-th packet it has no room for yet, the first time it's sent; 0 none)
static int hw_takes_size(int way, unsigned w, unsigned h) { return w * h <= 1280 * 736 ? w <= 1280 && h <= 1280 : w <= 1920 && h <= 1920 && w * h <= 1920 * 1088 && way && hw_big & way; }
static int hw_start(int way, const SceVideodecQueryInitInfoHwAvcdec *i) {
  CHECK(i->size == sizeof *i && i->numOfStreams == 1 && i->horizontal % 16 == 0 && i->vertical % 16 == 0, "the library started with %u, %u streams, %u x %u", i->size, i->numOfStreams, i->horizontal, i->vertical);
  hw_tried[way]++;
  if (hw.lib || hw_gone) return -1;
  if (!hw_takes_size(way, i->horizontal, i->vertical)) return (int)0x80620805;
  hw.lib = 1; hw_way = way;
  return 0;
}
int sceVideodecInitLibrary(int codec, const SceVideodecQueryInitInfoHwAvcdec *i) { return hw_start(0, i); }
int sceVideodecInitLibraryNongameapp(int codec, const SceVideodecQueryInitInfoHwAvcdec *i) { return hw_start(1, i); }
int sceVideodecInitLibraryInternal(int codec, const SceVideodecQueryInitInfoHwAvcdec *i) { return hw_start(2, i); }
int sceVideodecTermLibrary(int codec) { if (hw.c) return -1; hw.lib = 0; return 0; }
int sceAvcdecSetDecodeMode(int codec, int mode) { return 0; }
static int hw_asks(int way, const SceAvcdecQueryDecoderInfo *q, SceAvcdecDecoderInfo *d) {
  if (!hw.lib || way != hw_way || !hw_takes_size(way, q->horizontal, q->vertical)) return (int)0x80620005;
  d->frameMemSize = q->horizontal * q->vertical * 19 / 10 * (q->numOfRefFrames + 1);
  return 0;
}
int sceAvcdecQueryDecoderMemSize(int codec, const SceAvcdecQueryDecoderInfo *q, SceAvcdecDecoderInfo *d) { return hw_asks(0, q, d); }
int sceAvcdecQueryDecoderMemSizeNongameapp(int codec, const SceAvcdecQueryDecoderInfo *q, SceAvcdecDecoderInfo *d) { return hw_asks(1, q, d); }
int sceAvcdecQueryDecoderMemSizeInternal(int codec, const SceAvcdecQueryDecoderInfo *q, SceAvcdecDecoderInfo *d) { return hw_asks(2, q, d); }
static int hw_strict;    // (it goes by the level: more to look back at than that has room for, it turns down)
static int hw_most_refs = 16; // (more to look back at than its level allows: turned down)
static int hw_mbs; // (how many blocks of 16 x 16 its pictures have)
static int hw_make(int way, SceAvcdecCtrl *c, const SceAvcdecQueryDecoderInfo *q) {
  int b = block_of(c->frameBuf.pBuf);
  if (hw.c) return (int)0x80620008;
  if (way != hw_way || !hw_takes_size(way, q->horizontal, q->vertical)) return (int)0x80620005;
  hw_mbs = (int)(q->horizontal * q->vertical / 256);
  if ((int)q->numOfRefFrames > hw_most_refs) return (int)0x80620004;
  if (!hw.lib || !b || blocks[b].type == SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_NC_RW || (hw_nv12 == 1 && blocks[b].type != SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW)) return (int)0x80620007;
  CHECK((uint8_t *)c->frameBuf.pBuf + c->frameBuf.size <= blocks[b].p + blocks[b].size && c->frameBuf.size >= q->horizontal * q->vertical * 19 / 10 * (q->numOfRefFrames + 1), "the decoder's memory too small");
  hw.refs = (int)q->numOfRefFrames;
  hw.made++; hw_broken = 0; hw_qn = 0; hw_shut = 0;
  const AVCodec *h = avcodec_find_decoder(AV_CODEC_ID_H264);
  hw.c = avcodec_alloc_context3(h);
  hw.c->thread_count = 1;
  hw.f = av_frame_alloc();
  return avcodec_open2(hw.c, h, NULL);
}
int sceAvcdecCreateDecoder(int codec, SceAvcdecCtrl *c, const SceAvcdecQueryDecoderInfo *q) { return hw_make(0, c, q); }
int sceAvcdecCreateDecoderNongameapp(int codec, SceAvcdecCtrl *c, const SceAvcdecQueryDecoderInfo *q) { return hw_make(1, c, q); }
int sceAvcdecCreateDecoderInternal(int codec, SceAvcdecCtrl *c, const SceAvcdecQueryDecoderInfo *q) { return hw_make(2, c, q); }
int sceAvcdecDeleteDecoder(SceAvcdecCtrl *c) { avcodec_free_context(&hw.c); av_frame_free(&hw.f); sws_freeContext(hw.sws); hw.sws = NULL; return 0; }
// (one of those: a picture as it was made, its number in thirteen bars or, of the greys, how bright it is)
static int hw_at_once(uint32_t pts, SceAvcdecArrayPicture *out, int grey) {
  SceAvcdecPicture *pic = out->pPicture[0];
  int nv12 = pic->frame.pixelType == SCE_AVCDEC_PIXELFORMAT_YUV420_PACKED_RASTER, w = (int)pic->frame.framePitch, h = (int)pic->frame.frameHeight, n = (int)lround(pts * fps / 1000);
  uint8_t *y = pic->frame.pPicture[0];
  for (int x = 0; x < w; x++) {
    int bar = x * 26 / V_wide / 2, v = grey >= 0 ? grey : bar < 13 && n >> bar & 1 ? 235 : 16;
    if (nv12) for (int r = 0; r < h; r++) y[r * w + x] = (uint8_t)v;
    else for (int r = 0; r < h; r++) memset(y + (r * w + x) * 4, grey >= 0 ? (v - 16) * 255 / 219 : v, 4);
  }
  if (nv12) memset(pic->frame.pPicture[1], 128, (size_t)w * (size_t)h / 2);
  if (hw_times) { pic->info.pts.upper = 0; pic->info.pts.lower = pts; }
  out->numOfOutput = 1;
  return 0;
}
static int hw_next(SceAvcdecArrayPicture *out) {
  const uint32_t pts = hw_q[0].pts; const int grey = hw_q[0].grey;
  memmove(hw_q, hw_q + 1, sizeof *hw_q * (size_t)--hw_qn);
  return hw_at_once(pts, out, grey);
}
static int hw_is_key(const SceAvcdecAu *au) { return au->es.size > 4 && (((const uint8_t *)au->es.pBuf)[4] & 0x1f) == 7; }
#define IN(a) (es >= (a) && es < (a) + sizeof (a))
static int hw_is_four(const uint8_t *es) { return IN(avc_four) || IN(avc_wide) || IN(avc_tall); }
// (a picture said to be there and still being written: seen from hw_writes_us on)
static struct { uint8_t *to, *is; size_t n; int64_t at; } hw_ink;
static void hw_ink_dry(int now) { if (hw_ink.is && (now || vtime >= hw_ink.at)) { memcpy(hw_ink.to, hw_ink.is, hw_ink.n); free(hw_ink.is); hw_ink.is = NULL; } }
static int hw_decode(SceAvcdecCtrl *c, const SceAvcdecAu *au, SceAvcdecArrayPicture *out);
static int hw_write(SceAvcdecCtrl *c, const SceAvcdecAu *au, SceAvcdecArrayPicture *out) {
  if (!hw_writes_us) return hw_decode(c, au, out);
  if (hw_ink.is && vtime < hw_ink.at) sleep_until(hw_ink.at); // (the one before is written first)
  hw_ink_dry(1);
  const __typeof__(out->pPicture[0]->frame) *f = &out->pPicture[0]->frame;
  size_t n = (size_t)f->framePitch * f->frameHeight * (f->pixelType == SCE_AVCDEC_PIXELFORMAT_YUV420_PACKED_RASTER ? 3 : 8) / 2;
  uint8_t *was = malloc(n);
  memcpy(was, f->pPicture[0], n);
  int r = hw_decode(c, au, out);
  if (r < 0 || !out->numOfOutput) { free(was); return r; }
  hw_ink.is = malloc(n); hw_ink.to = f->pPicture[0]; hw_ink.n = n; hw_ink.at = vtime + hw_writes_us;
  memcpy(hw_ink.is, f->pPicture[0], n); memcpy(f->pPicture[0], was, n);
  free(was);
  return r;
}
static int hw_picture(SceAvcdecArrayPicture *out, uint32_t last);
int sceAvcdecDecode(SceAvcdecCtrl *c, const SceAvcdecAu *au, SceAvcdecArrayPicture *out) { return hw_write(c, au, out); }
int sceAvcdecDecodeStop(SceAvcdecCtrl *c, SceAvcdecArrayPicture *out) { return hw_write(c, NULL, out); }
int sceAvcdecDecodeFlush(SceAvcdecCtrl *c) { if (!hw_clears) return 0; hw_qn = 0; hw_shut = 0; avcodec_flush_buffers(hw.c); return 0; }
static int hw_stop(SceAvcdecArrayPicture *out) {
  out->numOfOutput = 0;
  if (!hw_ends) return 0;
  hw_shut = hw_ends == 2;
  if (hw_sent) return hw_qn ? hw_next(out) : 0;
  avcodec_send_packet(hw.c, NULL);
  if (avcodec_receive_frame(hw.c, hw.f) < 0) { avcodec_flush_buffers(hw.c); return 0; }
  return hw_picture(out, 0);
}
static int hw_decode(SceAvcdecCtrl *c, const SceAvcdecAu *au, SceAvcdecArrayPicture *out) {
  if (!au) return hw_stop(out);
  if (hw_shut) { out->numOfOutput = 0; return (int)0x80620009; }
  const uint8_t *es = au->es.pBuf;
  const int steps = es >= avc_steps && es < avc_steps + sizeof avc_steps;
  if (steps && hw_mute) { out->numOfOutput = 0; return 0; }
  if (hw_level && hw_is_key(au) && !hw_is_four(es) && !steps && (hw_level > 0 ? es[7] > hw_level : es[7] != -hw_level)) { out->numOfOutput = 0; return (int)0x80620004; }
  if (hw_strict && hw_is_key(au) && !hw_is_four(es) && !steps && es[7] < hw_strict) { out->numOfOutput = 0; return (int)0x80620004; }
  static int nth, was_full;
  if (hw_fulls && !was_full && ++nth % hw_fulls == 0) { was_full = 1; out->numOfOutput = 0; return (int)0x8062000A; }
  was_full = 0;
  if (hw_sent && (steps || !hw_is_four(es)) && !hw_broken) {
    sleep_us(dec_us);
    if (hw_key_drops && hw_is_key(au)) hw_qn = 0;
    hw_q[hw_qn].pts = au->pts.lower; hw_q[hw_qn++].grey = steps ? AVC_STEPS_AT((int)au->pts.lower / 100 % AVC_STEPS) : -1;
    if (hw_qn <= hw_keeps) { out->numOfOutput = 0; return 0; }
    return hw_next(out);
  }
  AVPacket *p = av_packet_alloc();
  av_new_packet(p, (int)au->es.size);
  memcpy(p->data, au->es.pBuf, au->es.size);
  p->pts = au->pts.lower;
  int key = hw_is_key(au);
  if (key && hw_key_drops) avcodec_flush_buffers(hw.c);
  sleep_us(key ? dec_key_us : dec_us);
  if (hw_broken) { av_packet_free(&p); out->numOfOutput = 0; return hw_broken == 1 ? (int)0x80620004 : 0; }
  int r = avcodec_send_packet(hw.c, p);
  av_packet_free(&p);
  out->numOfOutput = 0;
  if (r < 0) return -1;
  if (avcodec_receive_frame(hw.c, hw.f) < 0) return 0;
  return hw_picture(out, au->pts.lower);
}
static int hw_picture(SceAvcdecArrayPicture *out, uint32_t last) {
  SceAvcdecPicture *pic = out->pPicture[0];
  CHECK(hw.c->refs <= hw.refs, "%d pictures to look back at, and memory for %d", hw.c->refs, hw.refs);
  int nv12 = pic->frame.pixelType == SCE_AVCDEC_PIXELFORMAT_YUV420_PACKED_RASTER, pitch = (int)pic->frame.framePitch, b = block_of(pic->frame.pPicture[0]);
  if (!b || blocks[b].type == SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_NC_RW) return (int)0x80620007;
  if (nv12 && hw_nv12 >= 0 && !(hw_nv12 & (blocks[b].type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW ? 1 : 2))) return (int)0x80620006;
  hw.sws = sws_getCachedContext(hw.sws, hw.f->width, hw.f->height, hw.f->format, hw.f->width, hw.f->height, nv12 ? AV_PIX_FMT_NV12 : AV_PIX_FMT_RGBA, SWS_POINT, NULL, NULL, NULL);
  uint8_t *d[2] = {pic->frame.pPicture[0], pic->frame.pPicture[1]};
  if (hw_nv12 < 0) d[1] = d[0];
  int st[2] = {nv12 ? pitch : pitch * 4, pitch};
  CHECK((int)pic->frame.frameHeight >= hw.f->height && pitch >= hw.f->width, "a picture of %d x %d into a frame of %d x %d", hw.f->width, hw.f->height, pitch, (int)pic->frame.frameHeight);
  CHECK(d[0] + (size_t)pitch * pic->frame.frameHeight * (nv12 ? 3 : 8) / 2 <= blocks[b].p + blocks[b].size, "a picture past its memory's end");
  sws_scale(hw.sws, (const uint8_t *const *)hw.f->data, hw.f->linesize, 0, hw.f->height, d, st);
  if (hw_times) { pic->info.pts.upper = 0; pic->info.pts.lower = hw_times == 2 ? last : (uint32_t)hw.f->pts; }
  out->numOfOutput = 1;
  return 0;
}

// ---- the sound port: a block begins where the one before ends; handing one over waits until then ----
typedef struct { int64_t at, media; int loud; } Block; // (when it's heard; the sound's own time in samples, -1 silence, -2 something else; where it gets loud, -1 nowhere)
static Block *heard; static int nheard, port_open, port_opens; // (open now; how often it was)
static int64_t port_free;
static const void *port_ptr[2]; static uint32_t port_sum[2];
static uint32_t sum_of(const void *b) { uint32_t s = 0; for (int k = 0; k < GRAIN; k++) s = s * 31 + ((const uint32_t *)b)[k]; return s; }
// (the sound: each 64 samples have one value, one more each time, left; 5000 right)
static int64_t media_of(const int16_t *b) {
  int all0 = 1;
  for (int k = 256; k < GRAIN; k++) all0 &= !b[k * 2] && !b[k * 2 + 1];
  if (all0) return -1;
  for (int k = 300; k + 1 < GRAIN; k++)
    if (b[k * 2 + 2] == b[k * 2] + 1 && b[k * 2] > 0) return b[k * 2 + 3] == 5000 ? (int64_t)b[k * 2] * 64 - k - 1 : -2;
  return -2;
}
static int loud_at(const int16_t *b) { for (int k = 0; k < GRAIN; k++) if (abs(b[k * 2]) > 3000) return k; return -1; }
int quiet_now; // (the Vita turned all the way down)
int lv_quiet(void) { return quiet_now; }
void lv_quiet_look(void) {}
static int64_t port_busy_until; static int port_kind; // (another player has the one there is of the first kind)
int sceAudioOutOpenPort(int type, int len, int freq, int mode) {
  CHECK(len == GRAIN && freq == 48000, "an odd sound port");
  if (type == SCE_AUDIO_OUT_PORT_TYPE_MAIN && (vtime < port_busy_until || port_open)) return (int)0x80260005;
  port_open++; port_opens++; port_free = 0; port_ptr[0] = port_ptr[1] = NULL; port_kind = type;
  return 3;
}
int sceAudioOutSetVolume(int port, int ch, int *vol) { return 0; }
int sceAudioOutSetConfig(int port, SceSize len, int freq, int mode) { return 0; }
int sceAudioOutReleasePort(int port) { port_open--; return 0; }
int sceAudioOutOutput(int port, const void *buf) {
  // (the block still playing, and the one before it a moment ago: as they were handed over)
  if (port_ptr[0]) CHECK(sum_of(port_ptr[0]) == port_sum[0], "a block of sound written over while it played");
  if (!buf) { sleep_until(port_free); port_ptr[0] = NULL; return 0; }
  int64_t t = vtime, at = port_free > t ? port_free : t;
  port_ptr[0] = buf; port_sum[0] = sum_of(buf);
  heard = realloc(heard, sizeof *heard * (size_t)(nheard + 1));
  heard[nheard++] = (Block){at, media_of(buf), loud_at(buf)};
  port_free = at + (int64_t)GRAIN * 1000000 / 48000;
  sleep_until(at);
  return 0;
}
// (the sound's time heard at `t`, ms; -1 none)
static double heard_ms(int64_t t) {
  for (int k = nheard - 1; k >= 0 && k > nheard - 400; k--)
    if (heard[k].at <= t) return heard[k].media < 0 || t - heard[k].at > 21400 ? -1 : (double)heard[k].media / 48 + (double)(t - heard[k].at) / 1000;
  return -1;
}

// ======================= the app: a picture asked for on every screen =======================
#define SCREEN 16683.35
typedef struct { int64_t at; int num; int64_t pos; int buf, mix; double much, is; int cut; } Shot; // (when it shows; the picture's number, -1 none; the position said then; the one mixed into it, -1 none, and how much of it; the moment of the video that's seen, ms, made up or not; cut: the next one has nothing to do with it)
static Shot shot[60000]; static int nshot;
static LvVideo *V;
static unsigned rnd = 1;
static int rand_to(int n) { rnd = rnd * 1103515245u + 12345u; return (int)((rnd >> 8) % (unsigned)n); }
static int num_of(const SceGxmTexture *g, int w, int h) { // (w x h: the picture's own size in it)
  int n = 0, px = g->fmt == SCE_GXM_TEXTURE_FORMAT_A8B8G8R8 ? 4 : 1;
  for (int b = 0; b < 13; b++) {
    const uint8_t *p = g->data + h / 2 * g->stride + (b * 2 + 1) * w / 26 * px;
    if (p[0] > 128) n |= 1 << b;
  }
  return n;
}
static struct { SceGxmTexture t; int w, h, n; } was[4]; // (what was drawn on the two screens before this one, mixed in or not)
static void screen_goes_by(void) {
  static int64_t k;
  k = k ? k + 1 : (int64_t)(vtime / SCREEN) + 1;
  while ((double)k * SCREEN <= (double)vtime) k++;
  sleep_until((int64_t)((double)k * SCREEN) + rand_to(500)); // (the wait for the blank wakes a little late)
  lv_video_vsync_us = vtime;
  sleep_us(1000 + rand_to(8000));                            // (what's drawn before the video)
  hw_ink_dry(0);
  if (lv_video_needs_gpu_sync(V)) memset(was, 0, sizeof was); // (main.c waits for the GPU to be done with them)
  vita2d_texture *t = lv_video_frame(V);
  int w = lv_video_width(V), h = lv_video_height(V), n = t ? num_of(&t->gxm_tex, w, h) : -1;
  if (t) CHECK(w <= t->gxm_tex.w && h <= t->gxm_tex.h && w > t->gxm_tex.w - 16 && h > t->gxm_tex.h - 16, "a picture of %d x %d in a frame of %d x %d", w, h, t->gxm_tex.w, t->gxm_tex.h);
  // (those of the two screens before: still as they were, the GPU may be drawing them)
  for (int q = 0; q < 4; q++) if (was[q].t.data) { int now = num_of(&was[q].t, was[q].w, was[q].h); CHECK(now == was[q].n, "picture %d written over by %d while it's shown", was[q].n, now); }
  double much = 0;
  vita2d_texture *m = lv_video_mix(V, &much);
  // (or made up between it and the next one: tween.h)
  double at = 0;
  vita2d_texture *to = NULL;
  const LvTween *w_ = lv_video_between(V, &at, &to);
  if (w_) CHECK(!m && to != t && at > 0 && at < 1 && w_->gw * 8 * w_->by <= w && w_->gh * 8 * w_->by <= h && w_->gw >= 4, "made up: %.2f of the way, a grid of %d x %d", at, w_->gw, w_->gh);
  const int next = w_ ? num_of(&to->gxm_tex, w, h) : -1;
  if (w_) CHECK((next > n && next <= n + 24) || (V->loop && next < 24 && next < n), "made up between %d and %d", n, next);
  CHECK(!m || (t && m != t && much > 0.05 && much < 1), "mixed: %d%%, on %s", (int)(much * 100), t ? "it" : "nothing");
  int mix = m ? num_of(&m->gxm_tex, w, h) : -1;
  was[2] = was[0]; was[3] = was[1];
  memset(was, 0, 2 * sizeof *was);
  if (t) { was[0].t = t->gxm_tex; was[0].w = w; was[0].h = h; was[0].n = n; }
  if (m || w_) { was[1].t = (m ? m : to)->gxm_tex; was[1].w = w; was[1].h = h; was[1].n = m ? mix : next; }
  if (nshot < 60000) shot[nshot++] = (Shot){(int64_t)((double)(k + 1) * SCREEN), n, (int64_t)lv_video_pos(V), lv_video_buffering(V), mix, much, n < 0 ? -1 : (n + at * (w_ ? next - n : 0)) * 1000 / fps, V->tw && V->pic_qn && V->tw->to[V->pic_q[0]] == V->pic_no[V->pic_q[0]] && V->tw->t[V->pic_q[0]].how == LV_TW_CUT};
}
static void play(double secs) { for (int k = (int)(secs * 59.94 + 0.5); k > 0; k--) screen_goes_by(); }
static double pic_ms(int num) { return num * 1000.0 / fps; }
static char dir[512], file[600];
// (a download, grow_it: its speed, bytes a second; when it stops for a while, and fails, and is back again; how long it takes to go
//  elsewhere in the file; whether the site only sends it whole; how much of the processor it takes)
static struct { char from[600]; double rate, stop_at, stop_for, fail_at, back_at, asks, costs; int whole, eased, jumps; LvGrow g; uint8_t *all; volatile int quit, over, woken; volatile int64_t want, read_to; int64_t ab[LV_PIECES][2]; int n; } dl;
static const char *media(const char *name) { snprintf(file, sizeof file, "%s/%s", dir, name); return file; }
static double step;  // (of the file's sound, how many samples a block of it is: fewer where it's played on the screen's beat)
static int open_it(const char *name, double f, int loop) {
  fps = f;
  nshot = nheard = 0;
  room_was = room[1];
  V = lv_video_open(media(name), NULL, loop);
  CHECK(V != NULL, "%s didn't open", name);
  step = V ? GRAIN * 48000.0 / V->per_s : GRAIN;
  return V != NULL;
}
static void close_it(void) {
  lv_video_close(V);
  V = NULL;
  memset(was, 0, sizeof was);
  sleep_us(150000);
  lv_video_pool_trim();
  int mine = dl.all && !dl.over; // (the download's)
  CHECK(nthreads == mine, "%d threads left", nthreads - mine);
  CHECK(nconds == 0, "%d conditions left", nconds);
  CHECK(room[1] == room_was, "%d KB of video memory not given back", (room_was - room[1]) / 1024);
  CHECK(port_open == 0, "the sound port left open");
  CHECK(!hw.lib, "the H.264 hardware left on");
}

// ---- what's asked of what was shown, from screen a to b ----
// How far ahead of the sound heard with it each new picture is, ms (the player counts a block as played
// when it's handed over: 21 ms, the same all the time), and how even the pictures are
typedef struct { double lo, hi, mean; int n, uneven, skipped, back, none; } Look;
static Look look(int a, int b) {
  Look r = {1e9, -1e9, 0, 0, 0, 0, 0, 0};
  double per = 59.94 / fps;
  int run = 0, whole = 0;
  for (int k = a < 1 ? 1 : a; k < b; k++) {
    if (shot[k].num < 0) { r.none++; continue; }
    if (shot[k].num == shot[k - 1].num) { run++; continue; }
    double h = heard_ms(shot[k].at);
    if (h >= 0) { double off = pic_ms(shot[k].num) - h; r.lo = fmin(r.lo, off); r.hi = fmax(r.hi, off); r.mean += off; r.n++; }
    if (shot[k].num < shot[k - 1].num) r.back++;
    else if (shot[k].num > shot[k - 1].num + (per < 1 ? 2 : 1)) r.skipped += shot[k].num - shot[k - 1].num - 1;
    if (whole && (run + 1 < floor(per + 0.01) || run + 1 > ceil(per - 0.01))) r.uneven++;
    run = 0; whole = 1;
  }
  if (r.n) r.mean /= r.n;
  if (getenv("LV_SHOW")) printf("%s: screens %d-%d: %d pictures with sound, %.1f ms ahead (%.1f to %.1f), %d uneven, %d skipped, %d back, %d none\n", test, a, b, r.n, r.mean, r.lo, r.hi, r.uneven, r.skipped, r.back, r.none);
  return r;
}
static double late_by; // (the file's own fault)
static void in_sync(int a, int b, const char *what) {
  Look l = look(a, b);
  l.lo += late_by; l.hi += late_by; l.mean += late_by;
  CHECK(l.n > 0, "%s: no picture with sound to compare", what);
  CHECK(l.mean > 7 && l.mean < 36.5 && l.lo > -2 && l.hi < 44, "%s: pictures %.1f ms ahead of the sound (%.1f to %.1f)", what, l.mean, l.lo, l.hi);
}
static void smooth(int a, int b, int uneven, const char *what) {
  Look l = look(a, b);
  CHECK(!l.none && !l.back && !l.skipped && l.uneven <= uneven, "%s: %d uneven, %d skipped, %d backward, %d screens without one", what, l.uneven, l.skipped, l.back, l.none);
}
// (smooth motion: something new on every screen, and all of it a screen further on than what was there before. most: how many
//  screens may have the same thing on them as the one before, or be further off than that)
static int still_now, off_now;
static void sixty_all(int a, int b, int most, const char *what) {
  still_now = off_now = 0;
  double worst = 0;
  for (int k = a < 1 ? 1 : a; k < b; k++) {
    if (shot[k].cut || shot[k - 1].cut) continue; // (too many of its bars turned at once: the one stays till the other's due, as at any cut)
    const double d = shot[k].is - shot[k - 1].is;
    if (getenv("LV_ODD") && (d < 1 || fabs(d - LV_SCREEN_MS) > 3.5)) printf("  screen %d: %.1f then %.1f (%d %d)\n", k, shot[k - 1].is, shot[k].is, shot[k - 1].num, shot[k].num);
    CHECK(d > -0.01, "%s: from %.1f ms back to %.1f", what, shot[k - 1].is, shot[k].is);
    still_now += d < 1; off_now += fabs(d - LV_SCREEN_MS) > 3.5;
    if (fabs(d - LV_SCREEN_MS) > worst) worst = fabs(d - LV_SCREEN_MS);
  }
  if (getenv("LV_SHOW")) printf("%s: %d screens, %d with nothing new, %d uneven, %.1f ms at worst\n", what, b - a, still_now, off_now, worst);
  CHECK(still_now <= most && off_now <= most, "%s: %d of %d screens with nothing new, %d uneven (%.1f ms at worst)", what, still_now, b - a, off_now, worst);
}
// (without the made-up ones: none stands there for longer than that many screens)
static void held_most(int a, int b, int most, const char *what) {
  int run = 1, longest = 1;
  while (b > a + 1 && shot[b - 1].num == shot[b - 2].num) b--; // (it may be over)
  for (int k = a + 1; k < b; k++) { run = shot[k].num == shot[k - 1].num ? run + 1 : 1; if (run > longest) longest = run; }
  if (getenv("LV_SHOW")) printf("%s: one picture for %d screens at most\n", what, longest);
  CHECK(longest <= most, "%s: one picture for %d screens", what, longest);
}
static int first_shot(int from) { while (from < nshot && shot[from].num < 0) from++; return from; }
// (the sound: no holes, nothing twice, from block a on)
static void sound_whole(int a, const char *what) {
  int gaps = 0, jumps = 0, odd = 0, b = nheard;
  while (b > a && heard[b - 1].media == -1) b--; // (up to its end)
  for (int k = a + 1; k < b; k++) {
    if (heard[k].media == -2) odd++;
    if (heard[k].media >= 0 && heard[k - 1].media >= 0 && fabs((double)(heard[k].media - heard[k - 1].media) - step) > (step == GRAIN ? 0 : 3)) jumps++;
    if (heard[k].media < 0 && heard[k - 1].media >= 0) gaps++;
  }
  CHECK(!gaps && !jumps && !odd, "%s: the sound has %d holes, %d jumps, %d blocks unlike the file's", what, gaps, jumps, odd);
}
static int first_heard(int from) { while (from < nheard && heard[from].media < 0) from++; return from; }

// ---- a download, played as it comes ----
// (media/stream.c, in short: the byte that's waited for first, then what comes after where it's read, then
//  what was left out. The real one is tested by buffer_test.c)
static pthread_mutex_t dl_mx = PTHREAD_MUTEX_INITIALIZER; // (the pieces)
static int64_t dl_reach(LvGrow *g, int64_t pos) {
  int64_t r = pos;
  pthread_mutex_lock(&dl_mx);
  for (int k = 0; k < dl.n; k++) if (pos >= dl.ab[k][0] && pos < dl.ab[k][1]) r = dl.ab[k][1];
  pthread_mutex_unlock(&dl_mx);
  return r;
}
static int dl_here(LvGrow *g, int64_t (*ab)[2], int most) {
  pthread_mutex_lock(&dl_mx);
  const int n = dl.n;
  memcpy(ab, dl.ab, sizeof dl.ab);
  pthread_mutex_unlock(&dl_mx);
  return n;
}
static void dl_add(int64_t a, int64_t b) {
  int k = 0;
  pthread_mutex_lock(&dl_mx);
  while (k < dl.n && dl.ab[k][0] < a) k++;
  memmove(dl.ab + k + 1, dl.ab + k, (size_t)(dl.n - k) * sizeof *dl.ab);
  dl.ab[k][0] = a; dl.ab[k][1] = b; dl.n++;
  int64_t have = 0;
  for (k = 0; k + 1 < dl.n;) {
    if (dl.ab[k][1] < dl.ab[k + 1][0]) { k++; continue; }
    if (dl.ab[k + 1][1] > dl.ab[k][1]) dl.ab[k][1] = dl.ab[k + 1][1];
    dl.n--;
    memmove(dl.ab + k + 1, dl.ab + k + 2, (size_t)(dl.n - k - 1) * sizeof *dl.ab);
  }
  for (k = 0; k < dl.n; k++) have += dl.ab[k][1] - dl.ab[k][0];
  dl.g.have = have;
  pthread_mutex_unlock(&dl_mx);
}
static int dl_read(LvGrow *g, int fd, int64_t pos, uint8_t *b, int n) {
  const int64_t r = dl_reach(g, pos) - pos;
  if (r <= 0) return 0;
  if (n > r) n = (int)r;
  memcpy(b, dl.all + pos, (size_t)n);
  if (!g->look) dl.read_to = pos + n;
  dl.want = -1;
  sleep_us(card_us + n / card_rate);
  return n;
}
static void dl_wait(LvGrow *g, int64_t pos, int ms) {
  if (!g->look && dl_reach(g, pos) == pos) dl.want = dl.read_to = pos;
  for (int t = 0; t < ms / 5 && dl_reach(g, pos) == pos && !lv_grow_over(g) && !dl.woken; t++) sleep_us(5000);
  dl.woken = 0;
}
static void dl_wake(LvGrow *g) { dl.woken = 1; }
static void dl_jump(LvGrow *g, int64_t pos) { dl.read_to = pos; dl.want = pos >= 0 && dl_reach(g, pos) == pos ? pos : -1; }
static void *down_main(void *p) {
  double t0 = (double)vtime, sent = 0;
  int64_t at = 0, until = 0; // (where it's fetching; asked for, and nothing yet, till then)
  dl.want = -1; dl.read_to = 0;
  while (dl.g.have < dl.g.total && !dl.quit) {
    sleep_us(20000);
    double t = ((double)vtime - t0) / 1e6;
    if (dl.stop_for > 0 && t >= dl.stop_at && t < dl.stop_at + dl.stop_for) { t0 += 20000; dl.stop_for -= 0.02; continue; }
    if (dl.fail_at > 0 && t >= dl.fail_at) {
      if (!dl.back_at) { dl.g.failed = 1; break; }
      if (t < dl.back_at) { dl.g.speed = 0; dl.g.failed = 2; sent = t * dl.rate; continue; }
      dl.g.failed = 0; dl.fail_at = 0; // (asked for again, and it goes on)
    }
    if (dl.costs > 0) { // (it takes the processor from the decoding; asked to, it comes at six tenths of its speed, and takes a third)
      if (dl.g.ease) { t0 += 8000; dl.eased++; }
      beside = dl.g.ease ? 1 + dl.costs / 3 : 1 + dl.costs;
    }
    if (!dl.whole) {
      int64_t to = dl.want >= 0 ? dl.want : dl.read_to >= 0 ? dl_reach(&dl.g, dl.read_to) : at;
      if (to >= dl.g.total || dl_reach(&dl.g, to) != to) to = dl_reach(&dl.g, 0); // (what was left out)
      if ((dl.want >= 0 || dl_reach(&dl.g, at) != at || at >= dl.g.total) && (to < at || to > at + (int64_t)(dl.rate * 0.6))) { at = to; until = vtime + (int64_t)(dl.asks * 1e6); dl.jumps++; }
    }
    if (vtime < until) { t0 += 20000; continue; }
    int64_t n = (int64_t)(t * dl.rate - sent);
    sent += (double)n;
    if (at + n > dl.g.total) n = dl.g.total - at;
    if (n > 0) dl_add(at, at + n);
    at += n;
    dl.g.speed = (int)dl.rate;
  }
  if (!dl.g.failed) dl.g.done = 1;
  beside = 1;
  dl.over = 1;
  return NULL;
}
static pthread_t dl_thread;
static int no_opening; // (it's not to open)
static int by_system; // (by the system's player)
static uint64_t grow_name; // (what a made ready one of it is kept by; 0: none is made)
// (speed: of the download, times as fast as it plays; head: bytes there before it's opened)
static void grow_begin(const char *name, double f, double secs, double speed, int64_t head) { // (nothing opened yet)
  size_t n;
  snprintf(dl.from, sizeof dl.from, "%s", media(name));
  dl.all = lv_read_all(dl.from, NULL, &n);
  dl.g = (LvGrow){.total = (int64_t)n, .name = grow_name, .whole = dl.whole, .again = dl.g.again, .read = dl_read, .wait = dl_wait, .wake = dl_wake, .jump = dl_jump, .reach = dl_reach, .here = dl_here, .lead = -1};
  dl.n = dl.jumps = dl.woken = 0;
  dl.rate = (double)n / secs * speed;
  dl.quit = dl.over = 0;
  pthread_create(&dl_thread, NULL, down_main, NULL);
  do sleep_us(20000); while (dl.g.have < head && !dl.g.done && !dl.g.failed);
  fps = f;
}
static int grow_it(const char *name, double f, double secs, double speed, int64_t head, int loop) {
  grow_begin(name, f, secs, speed, head);
  nshot = nheard = 0;
  room_was = room[1];
  V = lv_video_open_growing(dl.from, &dl.g, loop, by_system); // (its file's opened, and read by dl_read)
  step = V ? GRAIN * 48000.0 / V->per_s : GRAIN;
  CHECK(V != NULL || dl.fail_at > 0 || no_opening, "%s didn't open while it came", name);
  return V != NULL;
}
static void grow_end(void) {
  dl.quit = 1;
  if (V) close_it();
  CHECK(!dl.g.held, "%d players still on it", dl.g.held);
  while (!dl.over) sleep_us(10000);
  pthread_join(dl_thread, NULL);
  free(dl.all);
  memset(&dl, 0, sizeof dl);
}
// (the times it stopped to wait, and for how many screens, once it had started)
static int waits_from(int a, int *screens) {
  int n = 0, all = 0;
  while (a < nshot && shot[a].buf) a++;
  for (int k = a; k < nshot; k++) { all += shot[k].buf; n += shot[k].buf && (k == a || !shot[k - 1].buf); }
  if (screens) *screens = all;
  return n;
}

// (what the app has found out about the hardware, forgotten: it finds out again with the next video)
#define avc_as avc_ways[0]
static void hw_unknown(void) { memset(avc_ways, 0, sizeof avc_ways); memset(avc_right, 0, sizeof avc_right); memset(avc_noted, 0, sizeof avc_noted); avc_way = 0; avc_last_us = 0; }

#include "player/system.h"
#include "player/tests.h"

int main(int argc, char **argv) {
  if (argc < 2) return 2;
  snprintf(dir, sizeof dir, "%s", argv[1]);
  av_log_set_level(AV_LOG_ERROR);
  lv_video_smooth = getenv("LV_PLAIN") == NULL; // (the app's own way is without the made-up pictures: tests/run.sh has it both ways)
  tw_sure = 100;                                // (the bars turn all at once, as nothing in a film does)
  int n = (int)(sizeof tests / sizeof *tests), failed = 0, live = 0;
  if (argc > 2) {
    for (int k = 0; k < n; k++) if (!strcmp(tests[k].name, argv[2])) {
      test = tests[k].name;
      rnd = argc > 3 ? (unsigned)atoi(argv[3]) : 1;
      tests[k].f();
      free(heard);
      return bad ? 1 : 0;
    }
    return 2;
  }
  // (each in a process of its own, a few at a time)
  for (int k = 0; k < n || live;) {
    if (k < n && live < 4) {
      if (fork() == 0) { alarm(120); execl("/proc/self/exe", argv[0], argv[1], tests[k].name, NULL); _exit(3); }
      live++; k++;
      continue;
    }
    int st;
    wait(&st);
    live--;
    if (!WIFEXITED(st) || WEXITSTATUS(st)) { failed++; if (!WIFEXITED(st)) fprintf(stderr, "player: one of the tests was stopped by signal %d\n", WTERMSIG(st)); }
  }
  if (!failed) printf("player: ok (%d tests)\n", n);
  return failed ? 1 : 0;
}
