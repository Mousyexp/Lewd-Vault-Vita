#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>
// Videos on the Vita, behind one small API (video.h), two ways:
//
//  * our own player, for everything it can: FFmpeg reads the file (MP4, MKV, WebM, AVI) and decodes
//    the sound (AAC, Opus, Vorbis...); the pictures are decoded ahead of the screen, up to five of
//    them, on a thread of their own:
//      - H.264 by the Vita's hardware (sceAvcdec, as Moonlight's Vita port uses it), straight into
//        textures: the container's length-prefixed packets are turned into start codes here, the
//        stream's SPS and PPS put in front of each key frame. Up to 1280 x 720, either way round.
//      - VP8 and VP9 by libvpx (one thread: its multi-threaded mode hung under test), MPEG-4 Part 2
//        and H.263 (XviD, DivX, old AVIs and 3GPs) by FFmpeg: in software, swscale turning each into
//        RGBA straight in a texture. Up to about 480p plays smoothly; bigger VP9 is more than one
//        Cortex-A9 core decodes in time, so pictures are skipped (the sound keeps going).
//    The sound is the clock: each picture is shown on the screen its time falls on (pace.h).
//
//  * sceAvPlayer, the system's own player, for an MP4 / M4V / MOV ours can't open (or all of them:
//    Settings). Set up the way Vita players proven on hardware do it (SonicMastr's Vita Media Player
//    was the reference): the source is added on a thread of its own (it blocks while the file is
//    probed), the streams are enabled and playback started when the player says it is READY, frames
//    live in GPU memory it maps itself, and the sound port is kept fed (silence between frames).
//
// Either way the file is read through our own reader (lvcrypt.h), so an Untraceable vault's videos
// are decrypted as they play and never written out plain.
#include "video.h"
#include "pace.h"
vita2d_texture *tex_new(unsigned w, unsigned h); // (app/base.c: video memory, else main memory. The drawing thread's only)
#include "../core/lvcrypt.h"
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
#include <malloc.h>
#include <psp2/audioout.h>
#include <psp2/avplayer.h>
#include <psp2/gxm.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/sysmodule.h>
#include <psp2/videodec.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <vpx/vp8dx.h>
#include <vpx/vpx_decoder.h>

// (in the stub library, not in the SDK's header)
int sceAvPlayerStreamCount(SceAvPlayerHandle h);
int sceAvcdecSetDecodeMode(int codec, int mode); // (in the stub library: wiliwili's decoder sets 0x80 before decoding)
int sceAvPlayerEnableStream(SceAvPlayerHandle h, uint32_t stream);
#define SCE_AVPLAYER_STATE_READY 2

#ifdef LV_DEBUG
// (app/base.c's log queue: written by a thread of its own, never waiting here for the memory card; the
//  Test kit's frame times were the worse for each line written in place)
void lv_log_line(const char *b, int n);
#define LOG(...) do { char lb_[256]; int ln_ = snprintf(lb_, sizeof lb_, __VA_ARGS__); lv_log_line(lb_, ln_); } while (0)
#else
#define LOG(...) do { } while (0)
#endif

#define GRAIN 1024 // samples per sound block (21 ms at 48 kHz)
#define PIC_N 8    // (frames for our own player's pictures: the three last shown, which the GPU may still be drawing, and those ahead)
#define VQ_N 600   // (the pictures' packets read ahead of the decoder, at most: twenty seconds at 30 a second)
#define VQ_BYTES (6u << 20) // (...and this much of them)
#define SEEK_UNSEEN_US 500000 // (a seek's pictures before the place asked for are shown once it has taken this long)

// the clock held still (hold)
enum { HOLD_NONE, HOLD_START, HOLD_NET, HOLD_SCRUB };

struct LvVideo {
  unsigned id;
  int sw; // 0: sceAvPlayer, 1: our own player
  LvFile lf;
  uint8_t key[32];
  int has_key;
  volatile int loop;
  int volume;
  volatile int run;
  volatile int paused;
  volatile int speed; // percent: 100, 200, 400 (faster plays without sound)
  int w, h;
  volatile uint64_t duration;
  vita2d_texture tex;  // (sceAvPlayer: points at its frame)
  vita2d_texture *rgb; // (our own: the frame shown)
  int has_frame;

  // ---- sceAvPlayer ----
  SceAvPlayerHandle h_av;
  volatile int ready, failed;
  SceUID add_thread, audio_thread;
  int av_shown; // (its first picture has come: a jump asked before waits for it, seek_to)
  char path[1024];

  // ---- our own player: one thread reads the file and decodes its sound, one decodes the pictures,
  //      one plays the sound. Everything they share is under mx ----
  int sync_ok; // (the lock and its conditions made)
  pthread_mutex_t mx;
  pthread_cond_t cv;  // (the sound's buffer has room; a seek; a pause)
  pthread_cond_t vcv; // (the pictures' packets and frames)
  pthread_t dec_thread, vdec_thread, snd_thread;
  int dec_started, vdec_started, snd_started;
  volatile int dec_done, vdec_done, snd_done;
  AVFormatContext *fmt;
  AVIOContext *io;
  volatile int64_t io_pos;
  int vs, as;
  int64_t t0;                // (the file's own first time, ms: one that doesn't start at 0 plays from there)
  int64_t loop_at, loop_len; // (a looping video is read round and round without a stop, its times going on: where this round started, how long one is)
  volatile int eof;          // (read to the end)
  volatile int ended;        // (...and all of it played)
  int64_t opened_us;         // (when it was opened: a picture that never starts moving is given up on)
  volatile int moved;        // (its time has gone past the start at least once)
  // the sound
  AVCodecContext *actx;
  SwrContext *swr;
  int actx_rate, actx_fmt, actx_ch; // (what its sound comes as: swr's side of it)
  int16_t *ring; // stereo, 48 kHz
  int ring_cap, ring_r, ring_n;
  int64_t ring_end;     // (the time the next sound put there is for, in samples: sound is placed by its own time, sw_sound)
  int snd_slack;        // (how far its times may be off before that's done, in samples)
  int mute;             // (it ran out with pictures still to come: the clock goes on in silence, sw_sound_over)
  volatile int dry;     // (it ran out and more is coming: the clock waits)
  // the clock
  volatile int64_t clock_base_ms; // where it started (a seek moves it)
  volatile uint64_t played;       // samples out since then
  volatile int64_t played_at;     // (when the last block went out: the clock between blocks)
  int64_t wall_start;             // (no sound, or played fast: the wall clock, in microseconds)
  volatile unsigned clock_gen;    // (the clock started again (a seek, a new speed): a block of sound from before isn't counted)
  LvPace pace;                    // (the screen's: the drawing thread's own)
  // a seek
  volatile int64_t seek_to;       // -1: none asked
  volatile int seek_fast;         // (it's a scrub's: the pictures on the way to it are shown)
  volatile unsigned seek_ver;     // (one more each time one is asked...
  unsigned seek_seen;             //  ...and the last the reader started on: a wait for the download ends for a new one)
  volatile int64_t seek_target;   // (where the last one went)
  volatile int vflush;            // (one more each time: the decoder drops what it had)
  int vfast;
  int landed;                     // (pictures decoded since it, from its place on)
  volatile int pos_stale;         // (2: no picture from it shown yet; 1: only some on the way to it: the position is where it goes)
  int64_t ask_at;                 // (when it was asked)
  int64_t scrub_at, scrub_ms, rest_at; // (when the finger dragging the bar was last heard of, where it was, since when it's there)
  volatile int64_t pos_ms;
  // the pictures' packets, and the pictures decoded ahead: each is taken when its time comes on the
  // sound's clock. (Decoded just in time, every slow picture or slow read was a visible hitch)
  AVPacket *vq[VQ_N];
  int vq_r, vq_n;
  size_t vq_bytes;
  int vbusy;                      // (the decoder has a packet in hand)
  vita2d_texture *pic_tex[PIC_N];
  vita2d_texture pic_view[PIC_N]; // (each frame's view at its picture's own size, not its padding)
  int pic_w[PIC_N], pic_h[PIC_N];
  int64_t pic_ms[PIC_N];          // (each picture's time)
  int npic, pooled;               // (frames there are; they're pic_pool's)
  int pic_fail;                   // (screens gone by without memory for one)
  size_t pic_cap;                 // (bytes in each)
  int pic_q[PIC_N], pic_qn;       // (decoded, waiting for their time, in the order shown)
  volatile int pic_front, pic_prev, pic_prev2; // (shown now and the two before: the GPU may still be drawing them, vita2d keeping two frames in flight)
  int pix_w, pix_h;               // (the size of the one shown)
  // ---- H.264 in hardware (sceAvcdec) ----
  int avc;                   // (the pictures are decoded by the Vita's H.264 hardware)
  SceAvcdecCtrl avc_ctl;
  SceUID avc_mem;
  int avc_lib, avc_dec;      // (the library started; the decoder made)
  int avc_w16, avc_h16;
  uint8_t *avc_hdr; int avc_hdr_n, avc_nal; // (SPS and PPS with start codes; the packets' length size: 0 start codes already)
  uint8_t *avc_buf; size_t avc_cap;
  int64_t avc_pts[32]; int avc_npts; // (the times of the frames sent and not yet out: the earliest is the next shown)
  // (the decoder's own time on each picture, once it's proven to match what was sent: before a seek's
  //  first picture, the hardware still hands out the old place's last few, and taking the earliest time
  //  sent for those gave the new place's pictures wrong times, a jumpy start after every seek)
  int64_t avc_stale[32]; int avc_nstale; // (times sent before a seek: a picture carrying one is dropped)
  int avc_pts_trust;                     // (pictures whose own time matched: 8 and it's used; -1 never)
  // ---- in software ----
  vpx_codec_ctx_t vpx;
  int vpx_ok, vp9, vp9_nolf; // (VP8 or VP9; VP9; its loop filter off while it's behind)
  AVCodecContext *vctx;      // (MPEG-4 Part 2, H.263)
  AVFrame *vframe;
  struct SwsContext *sws;
  int sws_w, sws_h, sws_ow, sws_oh, sws_fmt;
  // ---- a file still being downloaded (lv_video_open_growing): reads wait for its bytes ----
  LvGrow *grow;
  // (where in the file its times are, from its index: how far a number of bytes goes)
  int64_t place_pos[256];
  int32_t place_ms[256];
  int nplace;
  SceUID gfd;
  int in_seek;               // (the reader's looking for a place asked for)
  volatile int starved;      // (the reader waiting on the download's next bytes; it reads ahead, so mostly with plenty still to play)
  int64_t spd_at, spd_have;  // (how fast it comes, measured every second and a half...
  int spd_per100;            //  ...in percent of how fast the video plays; 0 not known yet)
  // ---- the clock held still while there's too little to play (sw_hold_*): at the start and after a
  //      seek, until its first picture is decoded and some sound is in; a download the playing caught
  //      up with, until enough is in again ("Buffering"); and while the bar is dragged. Playing each
  //      scrap as it came made stop-start sound and a stuttering picture ----
  volatile int hold;
  int hold_again;            // (it had run dry while playing)
  volatile int buffering;    // (what the screen's told: a hold on the download, or one taking a moment)
  int64_t hold_since, hold_moved, hold_have; // (when it began; when anything last changed, and the download's bytes then)
  int hold_ring, hold_vq, hold_qn;
  unsigned st_nonref, st_stale, st_late, st_under, st_jump; int64_t st_at; // (counts for the log, every 10 s)
};

static void release_now(vita2d_texture *t) { vita2d_wait_rendering_done(); vita2d_free_texture(t); }
void (*lv_video_release_texture)(vita2d_texture *t) = release_now;

static int ext(const char *p, const char *e) {
  const char *d = strrchr(p, '.');
  return d && !strcasecmp(d + 1, e);
}

// ======================= sceAvPlayer =======================

// (the system player's memory, zeroed: it can expect its structures to start empty. Learned from
//  VitaMediaDeck (github.com/spyro-98/VitaMediaDeck, GPL-3.0, src/media/avplayer_init.c), whose crash
//  dumps showed the player reading a function pointer from memory memalign had left as it was)
static void *av_alloc(void *p, uint32_t align, uint32_t size) {
  void *m = memalign(align < 16 ? 16 : align, size);
  if (m) memset(m, 0, size);
  return m;
}
static void avp_free(void *p, void *ptr) { free(ptr); }
// frames in CDRAM (256 KiB aligned blocks), mapped for the GPU to read
static void *av_alloc_tex(void *p, uint32_t align, uint32_t size) {
  if (align < 0x40000) align = 0x40000;
  size = (size + align - 1) & ~(align - 1);
  SceKernelAllocMemBlockOpt opt;
  memset(&opt, 0, sizeof opt);
  opt.size = sizeof opt;
  opt.attr = 0x00000004U; // (the alignment below applies)
  opt.alignment = align;
  SceUID uid = sceKernelAllocMemBlock("lv_frames", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, size, &opt);
  if (uid < 0) return NULL;
  void *base = NULL;
  sceKernelGetMemBlockBase(uid, &base);
  if (sceGxmMapMemory(base, size, SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE) < 0) {
    sceKernelFreeMemBlock(uid);
    return NULL;
  }
  memset(base, 0, size); // (frames start black, not whatever the memory held: no garbage before the first)
  return base;
}
static void av_free_tex(void *p, void *ptr) {
  SceUID uid = sceKernelFindMemBlockByAddr(ptr, 0);
  if (uid < 0) return;
  vita2d_wait_rendering_done(); // (the GPU may still be drawing it)
  sceGxmUnmapMemory(ptr);
  sceKernelFreeMemBlock(uid);
}

static int f_open(void *p, const char *name) {
  LvVideo *v = p;
  if (v->grow) { v->gfd = sceIoOpen(name, SCE_O_RDONLY, 0); return v->gfd >= 0 ? 0 : -1; }
  return lv_open(&v->lf, name, v->has_key ? v->key : NULL) == 0 ? 0 : -1;
}
static int f_close(void *p) {
  LvVideo *v = p;
  if (v->grow) { if (v->gfd >= 0) sceIoClose(v->gfd); v->gfd = -1; return 0; }
  lv_close(&v->lf);
  return 0;
}
static int grow_read(LvVideo *v, uint8_t *buf, int64_t pos, int n, int all);
static int f_read(void *p, uint8_t *buf, uint64_t pos, uint32_t len) {
  LvVideo *v = p;
  return v->grow ? grow_read(v, buf, (int64_t)pos, (int)len, 1) : (int)lv_read_at(&v->lf, pos, buf, len);
}
static uint64_t f_size(void *p) {
  LvVideo *v = p;
  if (!v->grow) return v->lf.len;
  // (the whole size, from the download's answer; until it's known, what's here)
  return v->grow->total > 0 ? (uint64_t)v->grow->total : (uint64_t)v->grow->have;
}

static void av_event(void *p, int32_t id, int32_t src, void *data) {
  LvVideo *v = p;
  if (id == SCE_AVPLAYER_STATE_READY) {
    int n = sceAvPlayerStreamCount(v->h_av);
    for (int k = 0; k < n; k++) {
      SceAvPlayerStreamInfo si;
      if (sceAvPlayerGetStreamInfo(v->h_av, k, &si) != 0) continue;
      if (si.type == SCE_AVPLAYER_VIDEO) { sceAvPlayerEnableStream(v->h_av, k); v->duration = si.duration; }
      else if (si.type == SCE_AVPLAYER_AUDIO) sceAvPlayerEnableStream(v->h_av, k);
    }
    sceAvPlayerStart(v->h_av);
    v->ready = 1;
  }
}

static int av_add_main(SceSize args, void *argp) {
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0 << 1); // (off the drawing thread's core)
  LvVideo *v = *(LvVideo **)argp;
  if (sceAvPlayerAddSource(v->h_av, v->path) < 0) v->failed = 1;
  v->dec_done = 1;
  return sceKernelExitDeleteThread(0);
}

// (the volume: the port at full, the samples scaled here, so it can go past it (up to 150%), clipped)
static void gain_into(int16_t *dst, const int16_t *src, int n, int vol) {
  for (int k = 0; k < n; k++) {
    int x = (int)src[k] * vol / SCE_AUDIO_VOLUME_0DB;
    dst[k] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
  }
}
// (the sound, as VitaMediaDeck plays the system player's: a BGM port (the MAIN port takes 48 kHz
//  only, so 44.1 kHz sound was played wrong), its block set to each frame's own length and the frame
//  played whole, once; nothing output between frames (silence padded in there made gaps the player's
//  clock didn't know about: the sound drifted, stuttered and sounded doubled))
static int av_sound_main(SceSize args, void *argp) {
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0 << 2); // (off the drawing thread's core)
  LvVideo *v = *(LvVideo **)argp;
  int rate = 48000, ch = 2, grain = GRAIN;
  int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, grain, rate, SCE_AUDIO_OUT_MODE_STEREO);
  if (port < 0) port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, grain, rate, SCE_AUDIO_OUT_MODE_STEREO);
  // (three buffers taken in turn: the port is still playing the block before while the next is handed
  //  over, and the one buffer written again at once, as before, could be heard half rewritten: crackle)
  int16_t *gbuf[3] = {NULL, NULL, NULL}; size_t gcap[3] = {0, 0, 0}; int gi = 0;
  if (port >= 0) { int lr[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB}; sceAudioOutSetVolume(port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, lr); }
  while (v->run) {
    SceAvPlayerFrameInfo f;
    if (port >= 0 && v->ready && !v->paused && sceAvPlayerIsActive(v->h_av) && sceAvPlayerGetAudioData(v->h_av, &f) && f.pData) {
      int r = (int)f.details.audio.sampleRate, c = (int)f.details.audio.channelCount;
      if (!r) r = rate;
      if (c != 1 && c != 2) c = 2;
      int n = f.details.audio.size ? (int)(f.details.audio.size / (2 * c)) : GRAIN;
      if (n < 64 || n > 65472) continue; // (the port takes 64 to 65472 samples a block)
      n &= ~63; // (in steps of 64)
      if (r != rate || c != ch || n != grain) {
        if (sceAudioOutSetConfig(port, n, r, c == 1 ? SCE_AUDIO_OUT_MODE_MONO : SCE_AUDIO_OUT_MODE_STEREO) >= 0) { rate = r; ch = c; grain = n; }
        else continue;
      }
      size_t need = (size_t)n * c * sizeof(int16_t);
      if (need > gcap[gi]) { free(gbuf[gi]); gbuf[gi] = memalign(64, need); gcap[gi] = gbuf[gi] ? need : 0; }
      if (gbuf[gi]) { gain_into(gbuf[gi], (const int16_t *)f.pData, n * c, v->volume); sceAudioOutOutput(port, gbuf[gi]); gi = (gi + 1) % 3; }
      else sceAudioOutOutput(port, f.pData);
    } else sceKernelDelayThread(2000);
  }
  if (port >= 0) { sceAudioOutOutput(port, NULL); sceAudioOutReleasePort(port); }
  for (int k = 0; k < 3; k++) free(gbuf[k]);
  v->snd_done = 1;
  return sceKernelExitDeleteThread(0);
}

static int av_open(LvVideo *v) {
  static int loaded;
  if (!loaded) { sceSysmoduleLoadModule(SCE_SYSMODULE_AVPLAYER); loaded = 1; }
  SceAvPlayerInitData init;
  memset(&init, 0, sizeof init);
  init.memoryReplacement.objectPointer = v;
  init.memoryReplacement.allocate = av_alloc;
  init.memoryReplacement.deallocate = avp_free;
  init.memoryReplacement.allocateTexture = av_alloc_tex;
  init.memoryReplacement.deallocateTexture = av_free_tex;
  init.fileReplacement.objectPointer = v;
  init.fileReplacement.open = f_open;
  init.fileReplacement.close = f_close;
  init.fileReplacement.readOffset = f_read;
  init.fileReplacement.size = f_size;
  init.eventReplacement.objectPointer = v;
  init.eventReplacement.eventCallback = av_event;
  // (its threads at the app's own priority, two frames: as played smoothest on the Vita; a frame is
  //  given back only once the GPU has drawn it (main's loop waits for it first). MP4s play through
  //  FFmpeg and the H.264 hardware now; this player is the fallback and Settings' choice)
  init.basePriority = 0xA0;
  init.numOutputVideoFrameBuffers = 2;
  init.autoStart = SCE_FALSE;
  v->h_av = sceAvPlayerInit(&init);
  // (the handle is an address in the player's memory, 0x81000000 up: negative as an int; an error is
  //  one of Sony's codes, 0x80xxxxxx, or none at all)
  if (v->h_av == 0 || ((unsigned)v->h_av >> 24) == 0x80) { LOG("av: init failed %08x\n", (unsigned)v->h_av); v->h_av = 0; return -1; }
  sceAvPlayerSetLooping(v->h_av, v->loop ? SCE_TRUE : SCE_FALSE);
  v->add_thread = sceKernelCreateThread("lv_av_add", av_add_main, 0x10000100, 0x10000, 0, 0, NULL); // (64 KB: the system player reads the file's header on it)
  if (v->add_thread >= 0) sceKernelStartThread(v->add_thread, sizeof v, &v);
  else if (sceAvPlayerAddSource(v->h_av, v->path) < 0) return -1;
  v->audio_thread = sceKernelCreateThread("lv_av_sound", av_sound_main, 0x10000100, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_1, NULL);
  if (v->audio_thread >= 0) sceKernelStartThread(v->audio_thread, sizeof v, &v);
  return 0;
}

static vita2d_texture *av_frame(LvVideo *v) {
  SceAvPlayerFrameInfo f;
  // (taking a new frame gives the last one back to the player, which decodes into it: the GPU must
  //  be done drawing it first, or a later picture shows up where an earlier one was meant: frames
  //  jumping back and forth. lv_video_gpu_idle() is called before each frame's drawing starts)
  // (a frame with no size, or an absurd one, is skipped: drawn, its scale would be infinite and the
  //  GPU would get NaN corners: garbage over the whole screen)
  if (v->ready && sceAvPlayerIsActive(v->h_av) && sceAvPlayerGetVideoData(v->h_av, &f) && f.pData &&
      f.details.video.width >= 16 && f.details.video.height >= 16 && f.details.video.width <= 4096 && f.details.video.height <= 4096) {
    v->w = (int)f.details.video.width;
    v->h = (int)f.details.video.height;
    if (!v->av_shown) { v->av_shown = 1; if (v->seek_to > 0) { sceAvPlayerJumpToTime(v->h_av, (uint64_t)v->seek_to); } v->seek_to = -1; }
    sceGxmTextureInitLinear(&v->tex.gxm_tex, f.pData, SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC1, v->w, v->h, 0);
    sceGxmTextureSetMinFilter(&v->tex.gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetMagFilter(&v->tex.gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
    v->has_frame = 1;
  }
  return v->has_frame ? &v->tex : NULL;
}

// ======================= our own player =======================

static const AVRational MS = {1, 1000};
static int64_t now_us(void) { return (int64_t)sceKernelGetProcessTimeWide(); }
// The bytes at `pos` of a file still being downloaded, up to n: waited for until there are some (all:
// until all n are there, as the system player wants them). 0: past its end; -1: the wait given up
// (closing, or a seek asked for meanwhile, which is done first).
static int grow_read(LvVideo *v, uint8_t *buf, int64_t pos, int n, int all) {
  LvGrow *g = v->grow;
  int64_t have, had = 0;
  for (int waits = 0;; waits++) {
    int over = g->done || g->failed;
    const uint8_t *tail = g->tail;
    __sync_synchronize(); // (the last bytes are counted before it's said to be done; the tail's place before the tail)
    have = g->have;
    int64_t in = pos - g->tail_from;
    if (have <= pos && tail && in >= 0 && in < g->tail_n) { // (its end, fetched ahead when the MP4's index is there)
      if (n > g->tail_n - in) n = (int)(g->tail_n - in);
      memcpy(buf, tail + in, (size_t)n);
      v->starved = 0;
      return n;
    }
    if (over || have >= pos + (all ? n : 1) || !v->run || g->stop || (v->sw && v->seek_ver != v->seek_seen)) break;
    v->starved = 1;
    if (!waits) had = have;
    if (pos > have + 64 * 1024) {
      // (far past what's there, and at this speed more than a second and a half away: brought first)
      // (not on the system player's own threads: their stacks are small)
      if (waits == 20 && v->sw && g->bring && !tail && (pos - have) / 5 > have - had) {
        g->hurry = 0;
        __sync_synchronize();
        if (v->run && !g->stop && !g->done && v->seek_ver == v->seek_seen) g->bring(g, pos, &g->hurry);
        continue;
      }
      if (v->in_seek && waits > 100) { have = 0; break; } // (a WebM's table of times, looked for at the first seek only: nobody brought it, and it goes by the places it has read)
    }
    sceKernelDelayThread(15000);
  }
  v->starved = 0;
  if (!v->run || g->stop) return -1;
  if (have <= pos) return g->done || g->failed || !have ? 0 : -1;
  if (n > have - pos) n = (int)(have - pos);
  int r = sceIoPread(v->gfd, buf, (SceSize)n, (SceOff)pos);
  return r < 0 ? -1 : r;
}
static int io_read(void *p, uint8_t *buf, int n) {
  LvVideo *v = p;
  // (a download still coming: what's there is enough to go on with, waited for only when there's
  //  nothing. Before, each read waited for a whole 64 KB, a third of a second on a slow connection)
  int got = v->grow ? grow_read(v, buf, v->io_pos, n, 0) : (int)lv_read_at(&v->lf, (uint64_t)v->io_pos, buf, (size_t)n);
  if (got <= 0) return AVERROR_EOF;
  v->io_pos += got;
  return got;
}
static int64_t io_seek(void *p, int64_t off, int whence) {
  LvVideo *v = p;
  int64_t len = v->grow ? (v->grow->total > 0 ? v->grow->total : v->grow->done ? v->grow->have : -1) : (int64_t)v->lf.len;
  if (whence & AVSEEK_SIZE) return len;
  whence &= ~AVSEEK_FORCE;
  if (len < 0 && whence == SEEK_END) return -1;
  int64_t to = whence == SEEK_SET ? off : whence == SEEK_CUR ? v->io_pos + off : len + off;
  if (to < 0 || (len >= 0 && to > len)) return -1;
  v->io_pos = to;
  return to;
}

// ---- the clock: the video's time at `t`, in microseconds ----
static int by_sound(const LvVideo *v) { return v->as >= 0 && v->speed == 100; } // (else the wall clock)
static int64_t sw_clock_us(const LvVideo *v, int64_t t) {
  if (by_sound(v)) {
    // (between blocks of sound it moves on too, up to one block (and the screen it's asked for, which is
    //  the next): smooth, not in 21 ms steps)
    int64_t c = v->clock_base_ms * 1000 + (int64_t)(v->played * 125 / 6), pa = v->played_at;
    if (!v->paused && !v->hold && pa && v->played) { int64_t d = t - pa, most = v->dry ? 21333 : 38000; c += d < 0 ? 0 : d > most ? most : d; }
    return c;
  }
  // (the wall clock: stopped where it was while paused or held (lv_video_pause, sw_hold_*), and on from
  //  there after. Before, it ran on through a pause and was only set back once the reader noticed, up
  //  to 40 ms later: frames skipped ahead, then the picture stood still)
  if (v->paused || v->hold) return v->clock_base_ms * 1000;
  return v->clock_base_ms * 1000 + (t - v->wall_start) * v->speed / 100;
}
static int64_t sw_clock(const LvVideo *v) { return sw_clock_us(v, now_us()) / 1000; }
// (how late a picture for `ms` is; 0 while the clock stands still)
static int64_t sw_late(const LvVideo *v, int64_t ms) {
  return v->paused || v->hold || v->seek_to >= 0 ? 0 : sw_clock(v) - ms;
}

// ---- the pictures' packets, waiting for the decoder (all under v->mx) ----
static int vq_full(const LvVideo *v) { return v->vq_n >= VQ_N || (v->vq_bytes >= VQ_BYTES && v->vq_n >= 60); }
static AVPacket *vq_pop(LvVideo *v) {
  AVPacket *p = v->vq[v->vq_r];
  if (++v->vq_r == VQ_N) v->vq_r = 0;
  v->vq_n--; v->vq_bytes -= (size_t)p->size;
  return p;
}
static void vq_drop(LvVideo *v, int n) { while (n-- > 0 && v->vq_n) { AVPacket *p = vq_pop(v); av_packet_free(&p); } }
static int64_t pkt_time(const AVPacket *p, int64_t none) { return p->pts != AV_NOPTS_VALUE ? p->pts : p->dts != AV_NOPTS_VALUE ? p->dts : none; }
// (more than a second behind: on from the last key frame that's due, if one's waiting. The pictures
//  before it would only be skipped or shown late, and the lag went on growing for as long as it played)
static int vq_jump(LvVideo *v) {
  int key = 0;
  int64_t clk = sw_clock(v);
  for (int k = 1; k < v->vq_n; k++) {
    const AVPacket *p = v->vq[(v->vq_r + k) % VQ_N];
    if ((p->flags & AV_PKT_FLAG_KEY) && pkt_time(p, INT64_MAX) <= clk) key = k;
  }
  vq_drop(v, key);
  v->st_jump += key > 0;
  return key > 0;
}
// (a frame no one's using: not waiting to be shown, not shown, not one of the two shown before)
static int pic_free(const LvVideo *v) {
  for (int s = 0; s < v->npic; s++) {
    if (s == v->pic_front || s == v->pic_prev || s == v->pic_prev2) continue;
    int used = 0;
    for (int k = 0; k < v->pic_qn && !used; k++) used = v->pic_q[k] == s;
    if (!used) return s;
  }
  return -1;
}
// The decoder's next packet, waited for (slot: and a free frame for its picture, taken with it).
// NULL: to look round again (closing, or a seek: v->vflush isn't `seen`). *cut: some were jumped over.
// *late: how late it is, ms.
static AVPacket *vq_next(LvVideo *v, int seen, int *slot, int *cut, int64_t *late) {
  AVPacket *p = NULL;
  *cut = 0; *late = 0;
  pthread_mutex_lock(&v->mx);
  v->vbusy = 0;
  while (v->run && v->vflush == seen && !(v->vq_n && (!slot || pic_free(v) >= 0))) pthread_cond_wait(&v->vcv, &v->mx);
  if (v->run && v->vflush == seen) {
    if (sw_late(v, pkt_time(v->vq[v->vq_r], INT64_MAX)) > 10 * v->speed) *cut = vq_jump(v);
    p = vq_pop(v);
    *late = sw_late(v, pkt_time(p, INT64_MAX));
    v->vbusy = 1;
    if (slot) *slot = pic_free(v);
    pthread_cond_broadcast(&v->vcv); // (room in the queue: the reader goes on)
  }
  pthread_mutex_unlock(&v->mx);
  return p;
}
// (a picture decoded into frame s, for `ms`: into the queue, unless a seek came meanwhile)
static void pic_put(LvVideo *v, int seen, int s, int64_t ms, int landed) {
  pthread_mutex_lock(&v->mx);
  if (v->vflush == seen && v->pic_qn < PIC_N) { v->pic_ms[s] = ms; v->pic_q[v->pic_qn++] = s; if (landed) v->landed++; }
  pthread_mutex_unlock(&v->mx);
}

// ---- the sound ----
// (s NULL: silence)
static void ring_put(LvVideo *v, const int16_t *s, int frames) {
  pthread_mutex_lock(&v->mx);
  if (s) v->mute = 0;
  while (frames > 0) {
    while (v->ring_n == v->ring_cap && v->run && v->seek_to < 0 && v->speed == 100) pthread_cond_wait(&v->cv, &v->mx);
    if (!v->run || v->seek_to >= 0 || v->speed != 100) break;
    // (copied in at most two pieces, where the ring wraps round. One sample at a time, each with a
    //  division (the Vita's CPU has no divide instruction: a call each), held the lock the sound thread
    //  waits on many times longer)
    int room = v->ring_cap - v->ring_n;
    int t = frames < room ? frames : room;
    int at = v->ring_r + v->ring_n;
    if (at >= v->ring_cap) at -= v->ring_cap;
    int a = v->ring_cap - at < t ? v->ring_cap - at : t;
    int16_t *d = v->ring + at * 2;
    if (s) { memcpy(d, s, (size_t)a * 4); if (t > a) memcpy(v->ring, s + a * 2, (size_t)(t - a) * 4); }
    else { memset(d, 0, (size_t)a * 4); if (t > a) memset(v->ring, 0, (size_t)(t - a) * 4); }
    v->ring_n += t;
    v->ring_end += t;
    if (s) s += t * 2;
    frames -= t;
  }
  pthread_mutex_unlock(&v->mx);
}
static int snd_setup(LvVideo *v, const AVChannelLayout *in, int fmt, int rate) {
  AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
  return swr_alloc_set_opts2(&v->swr, &stereo, AV_SAMPLE_FMT_S16, 48000, in, fmt, rate, 0, NULL) < 0 || swr_init(v->swr) < 0 ? -1 : 0;
}
// A packet of sound, decoded and put where its own time says. After a seek (and at the start: *tight)
// exactly there: it lands on the pictures' key frame, up to seconds before the place asked for, and the
// sound from there on, played at once, ran behind the picture by as much. Later on, a hole in the
// track is filled with silence: closed up, all the sound after it came that much too early.
static void sw_sound(LvVideo *v, const AVPacket *pkt, AVFrame *af, int16_t *pcm, int *tight) {
  if (avcodec_send_packet(v->actx, pkt) != 0) return;
  while (avcodec_receive_frame(v->actx, af) == 0) {
    // (its rate or channels not what the file said: HE-AAC only shows its own in its first frame. Taken
    //  at the file's word it played at half the speed)
    static const AVRational S48 = {1, 48000};
    if (af->sample_rate != v->actx_rate || af->format != v->actx_fmt || af->ch_layout.nb_channels != v->actx_ch) {
      if (snd_setup(v, &af->ch_layout, af->format, af->sample_rate) != 0) continue;
      v->actx_rate = af->sample_rate; v->actx_fmt = af->format; v->actx_ch = af->ch_layout.nb_channels;
    }
    int n = swr_convert(v->swr, (uint8_t **)&pcm, 48000, (const uint8_t **)af->extended_data, af->nb_samples);
    if (n <= 0) continue;
    const int16_t *s = pcm;
    int64_t bt = af->best_effort_timestamp != AV_NOPTS_VALUE ? af->best_effort_timestamp : af->pts;
    if (bt != AV_NOPTS_VALUE) {
      int64_t at = av_rescale_q(bt, v->fmt->streams[v->as]->time_base, S48) + (v->loop_at - v->t0) * 48;
      pthread_mutex_lock(&v->mx);
      int64_t gap = at - v->ring_end;
      pthread_mutex_unlock(&v->mx);
      int slack = *tight ? 240 : v->snd_slack;
      if (gap < -slack && (*tight || gap > -30 * 48000)) { // (half a minute off or more: its times are wrong, not the sound)
        if (-gap >= n) continue;                           // (all of it from before: the next)
        s -= gap * 2; n += (int)gap;
      } else if (gap > slack && gap < 30 * 48000) ring_put(v, NULL, (int)gap);
      *tight = 0;
    }
    ring_put(v, s, n);
  }
}
// (the sound has run out and none is coming before more pictures are shown: its track is shorter, or
//  has a long hole, or the file keeps it far behind them. The clock goes on in silence then. It waited
//  for sound that only came once those pictures had been shown: the picture froze, for good)
static int sw_sound_over(LvVideo *v) {
  int left = v->vq_n || v->pic_qn || v->vbusy;
  if (v->eof) return v->ring_n || left;
  if (!v->mute && vq_full(v) && v->pic_qn && v->pic_ms[v->pic_q[0]] > sw_clock(v)) v->mute = 1;
  return v->mute && left;
}

// ---- the clock held still ----
// (under v->mx)
static void sw_hold_begin(LvVideo *v, int kind) {
  if (!v->hold && !v->paused && !by_sound(v)) v->clock_base_ms = sw_clock(v); // (the wall clock: stopped where it is)
  v->hold = kind;
  v->hold_since = v->hold_moved = now_us();
  v->hold_ring = v->ring_n; v->hold_vq = v->vq_n; v->hold_qn = v->pic_qn;
  v->hold_have = v->grow ? v->grow->have : 0;
}
static void sw_hold_end(LvVideo *v) {
  if (v->hold && !v->paused) v->wall_start = v->played_at = now_us(); // (on from where it stopped)
  v->hold = HOLD_NONE;
  v->buffering = 0;
}
// Where the times are in the file (at opening, before the threads: the index is theirs after): up to
// 256 places along it, each with how far the file must be there to be played up to it, sound and all.
// None for a file whose index says it of a part only (an MP4 in fragments, a WebM).
static void grow_places(LvVideo *v) {
  AVStream *st = v->fmt->streams[v->vs], *as = v->as >= 0 ? v->fmt->streams[v->as] : NULL;
  int n = avformat_index_get_entries_count(st), m = n < 256 ? n : 256;
  int64_t far = 0, first = st->start_time != AV_NOPTS_VALUE ? av_rescale_q(st->start_time, st->time_base, MS) : 0;
  if (n < 16) return;
  for (int k = 0; k < m; k++) {
    const AVIndexEntry *e = avformat_index_get_entry(st, (int)((int64_t)(n - 1) * k / (m - 1)));
    if (!e) return;
    if (e->pos + e->size > far) far = e->pos + e->size;
    int a = as ? av_index_search_timestamp(as, av_rescale_q(e->timestamp, st->time_base, as->time_base), AVSEEK_FLAG_BACKWARD | AVSEEK_FLAG_ANY) : -1;
    const AVIndexEntry *ae = a >= 0 ? avformat_index_get_entry(as, a) : NULL;
    if (ae && ae->pos + ae->size > far) far = ae->pos + ae->size;
    v->place_pos[k] = far;
    v->place_ms[k] = (int32_t)(av_rescale_q(e->timestamp, st->time_base, MS) - (first > 500 ? first : 0));
  }
  if (v->place_ms[m - 1] >= (int64_t)v->duration * 9 / 10) v->nplace = m;
}
// (how far the file's first `pos` bytes go, in ms. Without an index, by their share of the whole)
static int64_t grow_time(const LvVideo *v, int64_t pos) {
  int64_t total = v->grow->total, dur = (int64_t)v->duration;
  int lo = 0, hi = v->nplace - 1;
  if (hi < 1) return total > 0 && dur ? (int64_t)((double)(pos < total ? pos : total) * (double)dur / (double)total) : 0;
  if (pos < v->place_pos[0]) return 0;
  if (pos >= v->place_pos[hi]) return dur > v->place_ms[hi] ? dur : v->place_ms[hi];
  while (lo + 1 < hi) { int m = (lo + hi) / 2; if (v->place_pos[m] <= pos) lo = m; else hi = m; }
  int64_t a = v->place_pos[lo], b = v->place_pos[hi];
  return v->place_ms[lo] + (b > a ? (int64_t)((double)(pos - a) * (v->place_ms[hi] - v->place_ms[lo]) / (double)(b - a)) : 0);
}
// (how fast the download comes, in percent of how fast it plays: over the last few seconds)
static void grow_speed(LvVideo *v, int64_t t) {
  int64_t have = v->grow->have;
  if (!v->spd_at) { v->spd_at = t; v->spd_have = have; return; }
  if (t - v->spd_at < 1500000 || !v->duration) return;
  int64_t p = (grow_time(v, have) - grow_time(v, v->spd_have)) * 100000 / (t - v->spd_at);
  int now = p > 1000 ? 1000 : p < 1 ? 1 : (int)p;
  v->spd_per100 = v->spd_per100 ? (v->spd_per100 * 2 + now) / 3 : now;
  v->spd_at = t; v->spd_have = have;
}
// (how much of a download there is to play on with, in ms: what's read, and what's on the card past there)
static int64_t grow_ahead(const LvVideo *v, int audio) {
  int64_t ms = audio ? v->ring_n / 48 : (int64_t)(v->vq_n + v->pic_qn) * 33, have = v->grow->have, at = v->io_pos;
  return have > at ? ms + grow_time(v, have) - grow_time(v, at) : ms;
}
// The sound thread's, before each block, under v->mx: a hold begun when a download's caught up with,
// and ended once there's enough to go on with
static void sw_hold_check(LvVideo *v) {
  const LvGrow *g = v->grow;
  int coming = g && !g->done && !g->failed, audio = by_sound(v) && !v->mute;
  int64_t t = now_us();
  if (coming) grow_speed(v, t);
  if (!v->hold) {
    // (nothing left to play and the reader waiting on the download)
    if (coming && v->starved && !v->paused && !v->eof && v->seek_to < 0 && (audio ? v->ring_n < GRAIN : !v->pic_qn && !v->vq_n)) {
      v->hold_again = 1;
      v->landed = v->pic_qn;
      sw_hold_begin(v, HOLD_NET);
    }
    return;
  }
  if (v->hold == HOLD_SCRUB) { // (until the bar's let go of: lv_video_seek, or nothing heard of it any more)
    v->buffering = 0;
    if (t - v->scrub_at < 1500000) return;
    v->hold = coming ? HOLD_NET : HOLD_START;
  }
  if (v->starved || v->paused || v->ring_n != v->hold_ring || v->vq_n != v->hold_vq || v->pic_qn != v->hold_qn || (coming && g->have != v->hold_have)) {
    v->hold_moved = t; v->hold_ring = v->ring_n; v->hold_vq = v->vq_n; v->hold_qn = v->pic_qn; v->hold_have = coming ? g->have : 0;
  }
  // (as much as there's room for, or all there is. The first picture, on the screen: a video opened in
  //  the background began with its sound, before anyone saw it; in software three are ready, as the
  //  first, a key frame, takes as long as several. And some sound, unless there's none for a good while)
  int full = v->eof || vq_full(v) || (audio && v->ring_n >= v->ring_cap - GRAIN), idle = full && !v->vq_n && !v->vbusy;
  int picture = (v->landed >= (v->avc || v->npic < 5 ? 1 : 3) && v->pic_front >= 0 && !v->pos_stale) || idle, pics = v->vq_n + v->pic_qn, enough = full || !audio || v->ring_n >= 200 * 48;
  if (v->hold == HOLD_NET && coming) {
    int need = lv_wait_need_ms(v->hold_again, v->spd_per100, v->duration ? (int64_t)v->duration - sw_clock(v) : 0);
    enough = grow_ahead(v, audio) >= need && (full || (audio ? v->ring_n >= (need < 3000 ? need : 3000) * 48 || pics >= 200 : pics >= 30));
  }
  int over = (picture && enough) || v->failed || t - v->hold_moved > 2000000        // (stuck: played as it is)
          || (v->hold == HOLD_START && t - v->hold_since > 4000000);
  if (over) {
    if (audio && v->ring_n < GRAIN && pics) v->mute = 1; // (pictures and no sound for them: in silence)
    sw_hold_end(v);
  } else v->buffering = (v->hold == HOLD_NET && coming) || t - v->hold_since > 400000;
}

static void *sw_sound_main(void *arg) {
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0 << 2); // (off the drawing thread's core)
  sceKernelChangeThreadPriority(sceKernelGetThreadId(), 0x10000100 - 24); // (the sound first of all: it's the clock; a late block is a stutter)
  LvVideo *v = arg;
  int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, GRAIN, 48000, SCE_AUDIO_OUT_MODE_STEREO);
  // (three blocks taken in turn: the port is still playing the block before while the next is handed
  //  over (sceAudioOutOutput returns once it's queued), and the one block written again at once, as
  //  before, could be heard half rewritten: crackle and stutter in the sound)
  int16_t *mem = memalign(64, 3 * GRAIN * 2 * sizeof(int16_t));
  int cur = 0, was = 0, last[2] = {0, 0};
  unsigned was_gen = 0;
  if (!mem && port >= 0) { sceAudioOutReleasePort(port); port = -1; } // (no memory: the clock goes on, silent)
  if (port >= 0) { int lr[2] = {SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB}; sceAudioOutSetVolume(port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, lr); }
  while (v->run) {
    int16_t *blk = mem ? mem + cur * GRAIN * 2 : NULL;
    int real = 0, n = 0;
    unsigned gen;
    pthread_mutex_lock(&v->mx);
    sw_hold_check(v);
    if (!v->paused && !v->hold && by_sound(v)) {
      real = v->ring_n >= GRAIN || sw_sound_over(v);
      if (!real && !v->dry && v->played) v->st_under++; // (the sound ran dry while playing: a gap heard)
      v->dry = !real;
    } else v->dry = 0;
    gen = v->clock_gen;
    if (real) {
      // (one copy: the ring holds whole blocks (sw_open), so a block seldom wraps; two when it does)
      n = v->ring_n < GRAIN ? v->ring_n : GRAIN;
      int a = v->ring_cap - v->ring_r < n ? v->ring_cap - v->ring_r : n;
      if (blk) { memcpy(blk, v->ring + v->ring_r * 2, (size_t)a * 4); if (a < n) memcpy(blk + a * 2, v->ring, (size_t)(n - a) * 4); }
      v->ring_r += n;
      if (v->ring_r >= v->ring_cap) v->ring_r -= v->ring_cap;
      v->ring_n -= n;
      v->ring_end += GRAIN - n; // (the rest silence, its time gone by all the same)
      pthread_cond_broadcast(&v->cv);
    }
    pthread_mutex_unlock(&v->mx);
#ifdef LV_DEBUG
    {
      int64_t t = now_us();
      if (!v->st_at) v->st_at = t;
      else if (t - v->st_at >= 10000000) {
        if (v->st_nonref || v->st_stale || v->st_late || v->st_under || v->st_jump)
          LOG("video: 10 s: %u non-ref skipped, %u pre-seek dropped, %u late skipped, %u jumps to a key frame, %u sound underruns\n",
              v->st_nonref, v->st_stale, v->st_late, v->st_jump, v->st_under);
        v->st_nonref = v->st_stale = v->st_late = v->st_under = v->st_jump = 0;
        v->st_at = t;
      }
    }
#endif
    if (port >= 0) {
      if (n < GRAIN) memset(blk + n * 2, 0, (size_t)(GRAIN - n) * 4);
      if (n && v->volume != SCE_AUDIO_VOLUME_0DB) gain_into(blk, blk, n * 2, v->volume);
      // (where it stops or starts (a pause, a seek, a wait), faded from one to the other over 5 ms: no pops)
      if ((n > 0) != was || (real && gen != was_gen))
        for (int k = 0; k < 256; k++) for (int c = 0; c < 2; c++) blk[k * 2 + c] = (int16_t)((blk[k * 2 + c] * k + last[c] * (256 - k)) / 256);
      last[0] = blk[GRAIN * 2 - 2]; last[1] = blk[GRAIN * 2 - 1];
      was = n > 0; was_gen = gen;
      sceAudioOutOutput(port, blk);
      cur = (cur + 1) % 3;
    } else sceKernelDelayThread(21000);
    if (real) {
      // (counted on the clock only if it wasn't started again meanwhile (a seek, a new speed): the block
      //  was from before, and counting it put the new clock 21 ms ahead of its sound)
      pthread_mutex_lock(&v->mx);
      if (gen == v->clock_gen) { v->played += GRAIN; v->played_at = now_us(); }
      pthread_mutex_unlock(&v->mx);
    }
  }
  if (port >= 0) { sceAudioOutOutput(port, NULL); sceAudioOutReleasePort(port); }
  free(mem); // (after the port's let go: it may still have been reading the last blocks)
  v->snd_done = 1;
  return NULL;
}

// (the seek asked for, on the reader's thread: 1 done. Where the file can't go there it plays on from
//  where it is: nothing that's waiting has been touched)
static int sw_seek_now(LvVideo *v) {
  pthread_mutex_lock(&v->mx);
  int64_t to = v->seek_to;
  int fast = v->seek_fast;
  v->seek_seen = v->seek_ver;
  pthread_mutex_unlock(&v->mx);
  if (to < 0) return 0;
  v->in_seek = 1;
  int ok = av_seek_frame(v->fmt, -1, (to + v->t0) * 1000, AVSEEK_FLAG_BACKWARD) >= 0 || av_seek_frame(v->fmt, -1, (to + v->t0) * 1000, 0) >= 0;
  v->in_seek = 0;
  if (ok && v->actx) avcodec_flush_buffers(v->actx);
  pthread_mutex_lock(&v->mx);
  if (ok) {
    v->ring_n = 0;
    v->ring_r = 0;
    v->ring_end = to * 48;
    v->mute = 0;
    v->played = 0;
    v->clock_base_ms = to;
    v->wall_start = now_us();
    v->played_at = 0;
    v->clock_gen++;
    v->loop_at = 0;
    vq_drop(v, v->vq_n);
    v->pic_qn = 0;    // (the pictures decoded from before: none of them shown now)
    v->pos_stale = 2; // (the position: where it went, until a picture from there is shown)
    v->seek_target = to;
    v->vfast = fast;
    v->landed = 0;
    v->vflush++;
    v->eof = 0; v->ended = 0;
    // (held until the first picture from there is decoded and some sound is in: both start together.
    //  Before, the sound went on at once while the picture was still being decoded up from its key frame)
    v->hold_again = 0;
    sw_hold_begin(v, fast ? HOLD_SCRUB : v->grow && !v->grow->done && !v->grow->failed ? HOLD_NET : HOLD_START);
  }
  if (v->seek_ver == v->seek_seen) v->seek_to = -1; // (another asked meanwhile: done next, not lost)
  pthread_cond_broadcast(&v->cv);
  pthread_cond_broadcast(&v->vcv);
  pthread_mutex_unlock(&v->mx);
  return ok;
}

// ---------- the frames ----------
// (the H.264 hardware's are kept from one video to the next: ~30 MB that, once the app had been
//  used a while, was no longer free in one piece when a video opened (pictures, covers and pages in
//  it), so the hardware decoder couldn't start and the video stuttered in the slower player that
//  same video had played smoothly in at first. Each frame fits any picture up to 1280 x 736 either
//  way round; one player has them at a time, another makes its own as before)
#define PIC_POOL_BYTES (1280u * 736u * 4u)
#define PIC_SOFT_BYTES (864u * 480u * 4u) // (one for pictures decoded in software: any 480p one, either way round)
static vita2d_texture *pic_pool[PIC_N];
static volatile int pic_pool_busy;
// (make: made now if they aren't there)
static int pic_pool_take(LvVideo *v, int make) {
  if (__sync_lock_test_and_set(&pic_pool_busy, 1)) return 0;
  for (int k = 0; k < PIC_N; k++)
    if (!pic_pool[k] && !(make && (pic_pool[k] = vita2d_create_empty_texture(1280, 736)))) {
      for (int j = 0; j < k; j++) { lv_video_release_texture(pic_pool[j]); pic_pool[j] = NULL; }
      __sync_lock_release(&pic_pool_busy);
      return 0;
    }
  for (int k = 0; k < PIC_N; k++) v->pic_tex[k] = pic_pool[k];
  v->npic = PIC_N;
  v->pic_cap = PIC_POOL_BYTES;
  v->pooled = 1;
  return 1;
}
// (memory short and no player using them: the kept frames let go; the next video makes them again)
int lv_video_pool_trim(void) {
  if (__sync_lock_test_and_set(&pic_pool_busy, 1)) return 0;
  int n = 0;
  for (int k = 0; k < PIC_N; k++) if (pic_pool[k]) { lv_video_release_texture(pic_pool[k]); pic_pool[k] = NULL; n++; }
  __sync_lock_release(&pic_pool_busy);
  return n > 0;
}
static void pics_free(LvVideo *v) {
  if (v->pooled) __sync_lock_release(&pic_pool_busy);
  else for (int k = 0; k < v->npic; k++) lv_video_release_texture(v->pic_tex[k]);
  v->npic = v->pooled = 0;
}
static void pic_view_set(LvVideo *v, int s, int w, int h, int stride) {
  vita2d_texture *view = &v->pic_view[s];
  memset(view, 0, sizeof *view);
  sceGxmTextureInitLinearStrided(&view->gxm_tex, vita2d_texture_get_datap(v->pic_tex[s]), SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, w, h, stride);
  sceGxmTextureSetMinFilter(&view->gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetMagFilter(&view->gxm_tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
  v->pic_w[s] = w; v->pic_h[s] = h;
}
static size_t cdram_left(void) {
  SceKernelFreeMemorySizeInfo i;
  memset(&i, 0, sizeof i);
  i.size = sizeof i;
  return sceKernelGetFreeMemorySize(&i) < 0 ? 0 : (size_t)i.size_cdram;
}
// (for pictures decoded in software: the kept frames when they're there already, or when the picture
//  is too big for its own; else eight smaller ones, fewer when video memory is short)
static void pics_soft(LvVideo *v) {
  size_t need = (size_t)((v->w + 15) & ~15) * (size_t)v->h * 4;
  if (need <= PIC_POOL_BYTES && pic_pool_take(v, need > PIC_SOFT_BYTES)) return;
  v->pic_cap = PIC_SOFT_BYTES;
  while (v->npic < PIC_N && cdram_left() > PIC_SOFT_BYTES + ((v->npic < 4 ? 9u : 24u) << 20)) {
    if (!(v->pic_tex[v->npic] = vita2d_create_empty_texture(864, 480))) break;
    v->npic++;
  }
}

// ---------- H.264 in hardware ----------
// (the stream's SPS and PPS from the container's avcC box, as start-code NAL units)
static int avc_parse_extra(LvVideo *v, const uint8_t *ex, int n) {
  if (n < 7 || ex[0] != 1) { v->avc_nal = 0; return 0; } // (no avcC: start codes already, or nothing)
  v->avc_nal = (ex[4] & 3) + 1;
  v->avc_hdr = malloc((size_t)n * 2 + 64);
  if (!v->avc_hdr) return -1;
  int at = 5, o = 0;
  for (int set = 0; set < 2; set++) {
    if (at >= n) break;
    int cnt = set == 0 ? ex[at++] & 0x1f : ex[at++];
    for (int k = 0; k < cnt && at + 2 <= n; k++) {
      int l = ex[at] << 8 | ex[at + 1];
      at += 2;
      if (at + l > n) break;
      memcpy(v->avc_hdr + o, "\0\0\0\1", 4); o += 4;
      memcpy(v->avc_hdr + o, ex + at, (size_t)l); o += l;
      at += l;
    }
  }
  v->avc_hdr_n = o;
  return 0;
}
// a packet as start-code NAL units (the SPS and PPS first, on a key frame); its length
static size_t avc_annexb(LvVideo *v, const AVPacket *pkt) {
  size_t need = (size_t)pkt->size * 2 + (size_t)v->avc_hdr_n + 64;
  if (need > v->avc_cap) { uint8_t *nb = realloc(v->avc_buf, need); if (!nb) return 0; v->avc_buf = nb; v->avc_cap = need; }
  size_t o = 0;
  if ((pkt->flags & AV_PKT_FLAG_KEY) && v->avc_hdr_n) { memcpy(v->avc_buf, v->avc_hdr, (size_t)v->avc_hdr_n); o = (size_t)v->avc_hdr_n; }
  if (!v->avc_nal) { memcpy(v->avc_buf + o, pkt->data, (size_t)pkt->size); return o + (size_t)pkt->size; }
  for (int at = 0; at + v->avc_nal <= pkt->size;) {
    uint32_t l = 0;
    for (int k = 0; k < v->avc_nal; k++) l = l << 8 | pkt->data[at + k];
    at += v->avc_nal;
    if (l > (uint32_t)(pkt->size - at)) break;
    memcpy(v->avc_buf + o, "\0\0\0\1", 4); o += 4;
    memcpy(v->avc_buf + o, pkt->data + at, l); o += l;
    at += (int)l;
  }
  return o;
}
static int avc_open(LvVideo *v, AVCodecParameters *cp) {
  // (720p at most: 1280 x 720 either way round. Bigger ones aren't offered by the Browser any more; a
  //  Library file that big goes to the system player)
  if (cp->width <= 0 || cp->height <= 0 || (long)cp->width * cp->height > 1280L * 736 || (cp->width > 1280 && cp->height > 1280)) return -1;
  if (avc_parse_extra(v, cp->extradata, cp->extradata_size) != 0) return -1;
  sceSysmoduleLoadModule(SCE_SYSMODULE_AVCDEC);
  v->avc_w16 = (cp->width + 15) & ~15;
  v->avc_h16 = (cp->height + 15) & ~15;
  // (the decode mode wiliwili's Vita decoder (in VitaMediaDeck's FFmpeg) sets before it starts)
  sceAvcdecSetDecodeMode(SCE_VIDEODEC_TYPE_HW_AVCDEC, 0x80);
  SceVideodecQueryInitInfoHwAvcdec init = {sizeof init, (uint32_t)v->avc_w16, (uint32_t)v->avc_h16, 5, 1};
  if (sceVideodecInitLibrary(SCE_VIDEODEC_TYPE_HW_AVCDEC, &init) < 0) {
    // (still started by a player that wasn't closed cleanly: ended, and started again once)
    sceVideodecTermLibrary(SCE_VIDEODEC_TYPE_HW_AVCDEC);
    if (sceVideodecInitLibrary(SCE_VIDEODEC_TYPE_HW_AVCDEC, &init) < 0) { LOG("avc: init failed\n"); return -1; }
  }
  v->avc_lib = 1;
  SceAvcdecQueryDecoderInfo q = {(uint32_t)v->avc_w16, (uint32_t)v->avc_h16, 5};
  SceAvcdecDecoderInfo di;
  memset(&di, 0, sizeof di);
  if (sceAvcdecQueryDecoderMemSize(SCE_VIDEODEC_TYPE_HW_AVCDEC, &q, &di) < 0) return -1;
  uint32_t sz = (di.frameMemSize + 0x3FFFF) & ~0x3FFFFu;
  v->avc_mem = sceKernelAllocMemBlock("lv_avcdec", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, sz, NULL);
  if (v->avc_mem < 0) { LOG("avc: no memory for the decoder (%u)\n", (unsigned)sz); return -1; }
  memset(&v->avc_ctl, 0, sizeof v->avc_ctl);
  sceKernelGetMemBlockBase(v->avc_mem, &v->avc_ctl.frameBuf.pBuf);
  v->avc_ctl.frameBuf.size = sz;
  if (sceAvcdecCreateDecoder(SCE_VIDEODEC_TYPE_HW_AVCDEC, &v->avc_ctl, &q) < 0) { LOG("avc: decoder not made\n"); return -1; }
  v->avc_dec = 1;
  // (the frames: the hardware writes into video memory the GPU then draws)
  if ((size_t)v->avc_w16 * v->avc_h16 * 4 > PIC_POOL_BYTES || !pic_pool_take(v, 1))
    for (; v->npic < PIC_N; v->npic++)
      if (!(v->pic_tex[v->npic] = vita2d_create_empty_texture(v->avc_w16, v->avc_h16))) { LOG("avc: no video memory for frame %d\n", v->npic); return -1; }
  for (int k = 0; k < PIC_N; k++) pic_view_set(v, k, cp->width, cp->height, v->avc_w16 * 4);
  v->avc = 1;
  LOG("avc: %dx%d in hardware, nal %d, header %d bytes\n", cp->width, cp->height, v->avc_nal, v->avc_hdr_n);
  return 0;
}
static void avc_close(LvVideo *v) {
  if (v->avc_dec) sceAvcdecDeleteDecoder(&v->avc_ctl);
  if (v->avc_mem > 0) sceKernelFreeMemBlock(v->avc_mem);
  if (v->avc_lib) sceVideodecTermLibrary(SCE_VIDEODEC_TYPE_HW_AVCDEC);
  free(v->avc_hdr); free(v->avc_buf);
  v->avc_hdr = v->avc_buf = NULL;
  v->avc_dec = v->avc_lib = 0; v->avc_mem = 0;
}
// (a packet whose pictures no other picture is decoded from (each slice's nal_ref_idc 0: most B-frames):
//  one that can be left out with nothing else spoiled. nal: the length size, 0 start codes)
static int avc_nonref(const uint8_t *d, int n, int nal) {
  int vcl = 0;
  for (int at = 0; at < n;) {
    int len;
    if (nal) {
      if (at + nal > n) break;
      uint32_t l = 0;
      for (int k = 0; k < nal; k++) l = l << 8 | d[at + k];
      at += nal;
      if (l == 0 || l > (uint32_t)(n - at)) return 0; // (not as expected: kept)
      len = (int)l;
    } else {
      while (at + 3 <= n && !(d[at] == 0 && d[at + 1] == 0 && d[at + 2] == 1)) at++;
      if (at + 3 > n) break;
      at += 3;
      int e = at;
      while (e + 3 <= n && !(d[e] == 0 && d[e + 1] == 0 && d[e + 2] == 1)) e++;
      len = (e + 3 <= n ? e : n) - at;
      if (len <= 0) continue;
    }
    int h = d[at], type = h & 0x1f, ref = (h >> 5) & 3;
    if (type == 5 || type == 7 || type == 8) return 0; // (a key frame, or the stream's settings)
    if (type >= 1 && type <= 4) { if (ref) return 0; vcl = 1; }
    at += len;
  }
  return vcl;
}
// (the decoder goes on from another place: the times sent from before are kept apart. The hardware
//  still has those pictures and hands them out first)
static void avc_moved(LvVideo *v) {
  for (int q = 0; q < v->avc_npts && v->avc_nstale < 32; q++) v->avc_stale[v->avc_nstale++] = v->avc_pts[q];
  v->avc_npts = 0;
}
// The H.264 hardware's thread: the next packet into a free frame, as long as there is one
static void *avc_decode_main(void *arg) {
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0 << 1); // (off the drawing thread's core, and the sound's)
  sceKernelChangeThreadPriority(sceKernelGetThreadId(), 0x10000100 - 12); // (ahead of the drawing: frames ready before they're due)
  LvVideo *v = arg;
  int seen = v->vflush, errors = 0;
  int64_t skip_until = -1, show_at = 0, last_in = 0, stale_until = 0;
  while (v->run) {
    int slot, cut;
    int64_t late;
    AVPacket *pkt = vq_next(v, seen, &slot, &cut, &late);
    if (!pkt) {
      pthread_mutex_lock(&v->mx);
      // (a seek: decoded from its key frame up to where it went, unseen at first; when that takes a
      //  while, and while the bar's dragged, seen)
      if (v->vflush != seen) { seen = v->vflush; avc_moved(v); skip_until = v->seek_target; show_at = now_us() + (v->vfast ? 0 : SEEK_UNSEEN_US); stale_until = skip_until + 1000; }
      pthread_mutex_unlock(&v->mx);
      continue;
    }
    int64_t pts = pkt_time(pkt, last_in + 33);
    last_in = pts;
    if (cut) { avc_moved(v); stale_until = pts + 1000; }
    // (a picture nothing else needs, too late to be shown, isn't decoded at all: after a seek, before where
    //  it went; at 4x, where the screen skips most anyway; and while the decoding's behind, to catch up)
    if (avc_nonref(pkt->data, pkt->size, v->avc_nal) && (skip_until >= 0 ? pts < skip_until - 40 : v->speed >= 400 || late > 100)) {
      av_packet_free(&pkt);
      v->st_nonref++;
      continue;
    }
    size_t n = avc_annexb(v, pkt);
    av_packet_free(&pkt);
    if (!n) continue;
    SceAvcdecAu au;
    memset(&au, 0, sizeof au);
    au.pts.upper = 0; au.pts.lower = (uint32_t)(pts < 0 ? 0 : pts);
    au.dts.upper = au.dts.lower = 0xFFFFFFFF;
    au.es.pBuf = v->avc_buf; au.es.size = (uint32_t)n;
    SceAvcdecPicture pic;
    memset(&pic, 0, sizeof pic);
    pic.size = sizeof pic;
    pic.info.pts.upper = pic.info.pts.lower = 0xFFFFFFFF; // (none: left so if the hardware doesn't say)
    pic.frame.pixelType = SCE_AVCDEC_PIXELFORMAT_RGBA8888;
    pic.frame.framePitch = (uint32_t)v->avc_w16;
    pic.frame.frameWidth = (uint32_t)v->avc_w16;
    pic.frame.frameHeight = (uint32_t)v->avc_h16;
    pic.frame.pPicture[0] = vita2d_texture_get_datap(v->pic_tex[slot]);
    SceAvcdecPicture *pp = &pic;
    SceAvcdecArrayPicture arr = {0, 1, &pp};
    if (v->avc_npts < 32) v->avc_pts[v->avc_npts++] = pts;
    int r = sceAvcdecDecode(&v->avc_ctl, &au, &arr);
    // (sixty pictures sent, two seconds or so, and not one back: given up on; the screen reopens it in
    //  the system player: lv_video_failed)
    if (r >= 0 && arr.numOfOutput == 0 && v->pic_front < 0) {
      pthread_mutex_lock(&v->mx);
      if (!v->pic_qn && ++errors >= 60) v->failed = 1;
      pthread_mutex_unlock(&v->mx);
    }
    if (r < 0) { LOG("avc: decode error %x at %lld\n", r, (long long)pts); if ((errors += 10) >= 60 && v->pic_front < 0) v->failed = 1; continue; }
    if (arr.numOfOutput <= 0) continue;
    // (its time: the earliest of those sent and not yet out, as frames come out in the order they're shown;
    //  or, once the hardware's own time on its pictures has matched that 8 times, its own: then a picture
    //  from before a seek is known by its time and dropped, and the new place's pictures keep theirs)
    int64_t opts = pts;
    if (v->avc_npts) {
      int m = 0;
      for (int q = 1; q < v->avc_npts; q++) if (v->avc_pts[q] < v->avc_pts[m]) m = q;
      int dq = -1, st = -1;
      if (pic.info.pts.upper == 0) {
        uint32_t got = pic.info.pts.lower;
        if ((uint32_t)(v->avc_pts[m] < 0 ? 0 : v->avc_pts[m]) == got) dq = m;
        for (int q = 0; q < v->avc_npts && dq < 0; q++) if ((uint32_t)(v->avc_pts[q] < 0 ? 0 : v->avc_pts[q]) == got) dq = q;
        for (int q = 0; q < v->avc_nstale && dq < 0 && st < 0; q++) if ((uint32_t)(v->avc_stale[q] < 0 ? 0 : v->avc_stale[q]) == got) st = q;
      }
      if (v->avc_pts_trust < 0) dq = st = -1;
      // (from before the seek: by its time, or, where the hardware doesn't say, by how many were still in
      //  there: they come out first. They took the new place's times instead, and every picture after
      //  them was shown two or three too late, until the next seek)
      if (v->avc_nstale && dq < 0) { v->avc_nstale--; if (st >= 0) v->avc_stale[st] = v->avc_stale[v->avc_nstale]; v->st_stale++; continue; }
      if (v->avc_pts_trust >= 0 && v->avc_pts_trust < 8 && !v->avc_nstale) {
        if (dq >= 0 && v->avc_pts[dq] == v->avc_pts[m]) { if (++v->avc_pts_trust == 8) LOG("avc: the hardware's own picture times are used\n"); }
        else { v->avc_pts_trust = -1; LOG("avc: the hardware's picture times don't match: the earliest sent is used\n"); }
      }
      if (v->avc_pts_trust >= 0 && dq >= 0) m = dq;
      opts = v->avc_pts[m];
      v->avc_pts[m] = v->avc_pts[--v->avc_npts];
      // (times the hardware will never hand back (a picture it dropped) let go, or the list fills)
      if (v->avc_pts_trust >= 8)
        for (int q = 0; q < v->avc_npts;) { if (v->avc_pts[q] < opts - 2000) v->avc_pts[q] = v->avc_pts[--v->avc_npts]; else q++; }
    }
    if (v->avc_nstale && opts > stale_until) v->avc_nstale = 0; // (well past the seek: none of those left to come)
    if (skip_until >= 0 && opts >= skip_until - 40) skip_until = -1;
    if (skip_until >= 0 && now_us() < show_at) continue;
    pic_put(v, seen, slot, opts, skip_until < 0);
  }
  v->vdec_done = 1;
  return NULL;
}

// ---------- in software ----------
// A picture turned into RGBA straight in frame s (video memory, which the GPU draws it from). As it is
// when the frame holds it, the GPU scaling it to the screen for nothing; else scaled down here to fit
// 854 x 480.
static int soft_draw(LvVideo *v, int s, int iw, int ih, int f, const uint8_t *const planes[3], const int strides[3]) {
  if (iw < 2 || ih < 2) return -1;
  // (its width rounded up to sixteens and its height down to twos: FFmpeg's quick conversion (NEON)
  //  takes only those, and 854, the usual 480p, went through the plain one, several times slower. The
  //  decoders' lines go on that far; what's past the picture isn't shown)
  int w = iw, ow = (iw + 15) & ~15, oh = ih & ~1;
  if ((size_t)ow * (size_t)oh * 4 <= v->pic_cap) {
    ih = oh;
    if (strides[0] >= ow && strides[1] >= ow / 2) iw = ow; else ow = iw;
  } else {
    double k = iw * 480.0 > ih * 854.0 ? 854.0 / iw : 480.0 / ih;
    ow = w = (int)(iw * k) & ~1; oh = (int)(ih * k) & ~1;
    if (ow < 2 || oh < 2) return -1;
  }
  if (!v->sws || v->sws_w != iw || v->sws_h != ih || v->sws_fmt != f || v->sws_ow != ow || v->sws_oh != oh) {
    if (v->sws) sws_freeContext(v->sws);
    v->sws = sws_getContext(iw, ih, f, ow, oh, AV_PIX_FMT_RGBA, SWS_FAST_BILINEAR, NULL, NULL, NULL);
    v->sws_w = iw; v->sws_h = ih; v->sws_fmt = f; v->sws_ow = ow; v->sws_oh = oh;
  }
  if (!v->sws) return -1;
  int stride = ((ow + 15) & ~15) * 4;
  uint8_t *dst[1] = {vita2d_texture_get_datap(v->pic_tex[s])};
  int dst_stride[1] = {stride};
  sws_scale(v->sws, planes, strides, 0, ih, dst, dst_stride);
  pic_view_set(v, s, w, oh, stride);
  return 0;
}
// A picture out of the software decoder: into a free frame, waited for, and the queue. While it's a
// little behind most aren't converted, the time going to catching up (still one every 120 ms); when it
// has fallen further back that wasn't enough, the decoding itself being too slow: one every 50 ms then,
// as leaving out more only made a slow picture slower.
typedef struct { int seen; int64_t until, show_at, put_at; } SoftAt; // (the flush it's from; after a seek: where it went, and from when the pictures on the way are shown)
static void soft_picture(LvVideo *v, SoftAt *at, int64_t ms, int w, int h, int f, const uint8_t *const planes[3], const int strides[3]) {
  int64_t t = now_us();
  if (at->until >= 0 && ms >= at->until - 40) at->until = -1;
  if (at->until >= 0 && t < at->show_at) return;
  int s = -1;
  pthread_mutex_lock(&v->mx);
  int64_t late = at->until >= 0 ? 41 : sw_late(v, ms);
  int skip = at->put_at && late > 40 && t - at->put_at < (late > 200 ? 50000 : 120000);
  v->st_late += (unsigned)skip;
  while (!skip && v->run && v->vflush == at->seen && (s = pic_free(v)) < 0) pthread_cond_wait(&v->vcv, &v->mx);
  pthread_mutex_unlock(&v->mx);
  if (s < 0 || !v->run || v->vflush != at->seen) return;
  if (soft_draw(v, s, w, h, f, planes, strides) != 0) return;
  pic_put(v, at->seen, s, ms, at->until < 0);
  at->put_at = now_us();
}
// VP8, VP9, MPEG-4 and H.263: decoded ahead of the screen as the hardware's are, on a thread of their
// own. (On the reader's, one picture at a time and each waited out until its moment, the sound behind it
// in the file wasn't read meanwhile, and stuttered in any video whose sound lies close to its pictures.)
static void *soft_decode_main(void *arg) {
  // (either of the workers' cores, whichever is free, ahead of the app's other work there)
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2);
  sceKernelChangeThreadPriority(sceKernelGetThreadId(), 0x10000100 - 4);
  LvVideo *v = arg;
  SoftAt at = {v->vflush, -1, 0, 0};
  int64_t last = 0;
  while (v->run) {
    int cut;
    int64_t late;
    AVPacket *pkt = vq_next(v, at.seen, NULL, &cut, &late);
    if (!pkt || cut) {
      if (v->vctx) avcodec_flush_buffers(v->vctx);
      if (!pkt) {
        pthread_mutex_lock(&v->mx);
        if (v->vflush != at.seen) at = (SoftAt){v->vflush, v->seek_target, now_us() + (v->vfast ? 0 : SEEK_UNSEEN_US), 0};
        pthread_mutex_unlock(&v->mx);
        continue;
      }
    }
    int64_t t = pkt_time(pkt, last + 33);
    last = t;
    if (v->vctx) {
      // (pictures nothing else is decoded from (B-frames) left undecoded while it's behind, or before
      //  where a seek went, or at 4x; all decoded again once it has caught up)
      if (at.until >= 0 ? t < at.until - 40 : late > 80 || v->speed >= 400) v->vctx->skip_frame = AVDISCARD_NONREF;
      else if (late <= 0) v->vctx->skip_frame = AVDISCARD_DEFAULT;
      // (the end's own packet (sw_read_main): the decoder's last pictures come out)
      int end = pkt->stream_index < 0;
      if ((end || pkt->size) && avcodec_send_packet(v->vctx, end ? NULL : pkt) == 0)
        while (v->run && v->vflush == at.seen && avcodec_receive_frame(v->vctx, v->vframe) == 0) {
          AVFrame *f = v->vframe;
          const uint8_t *const planes[3] = {f->data[0], f->data[1], f->data[2]};
          const int strides[3] = {f->linesize[0], f->linesize[1], f->linesize[2]};
          soft_picture(v, &at, f->best_effort_timestamp != AV_NOPTS_VALUE ? f->best_effort_timestamp : t, f->width, f->height, f->format, planes, strides);
        }
    } else if (pkt->size) {
      // (VP9 more than 80 ms behind: its loop filter (a fifth or more of the decoding) left out until it has
      //  caught up. Slightly blockier meanwhile, against a picture that stutters)
      int lf = v->vp9_nolf ? late > 0 : late > 80;
      if (v->vp9 && lf != v->vp9_nolf && vpx_codec_control(&v->vpx, VP9_SET_SKIP_LOOP_FILTER, lf) == VPX_CODEC_OK) {
        v->vp9_nolf = lf;
        LOG("sw: vp9 loop filter %s at %lld\n", lf ? "off" : "on", (long long)t);
      }
      vpx_codec_err_t de = vpx_codec_decode(&v->vpx, pkt->data, (unsigned)pkt->size, NULL, 0);
      if (de != VPX_CODEC_OK) LOG("sw: vpx error %d at %lld\n", (int)de, (long long)t);
      vpx_codec_iter_t it = NULL;
      vpx_image_t *img;
      while (de == VPX_CODEC_OK && (img = vpx_codec_get_frame(&v->vpx, &it))) {
        int f = img->fmt == VPX_IMG_FMT_I444 ? AV_PIX_FMT_YUV444P : img->fmt == VPX_IMG_FMT_I422 ? AV_PIX_FMT_YUV422P : AV_PIX_FMT_YUV420P;
        const uint8_t *const planes[3] = {img->planes[0], img->planes[1], img->planes[2]};
        const int strides[3] = {img->stride[0], img->stride[1], img->stride[2]};
        soft_picture(v, &at, t, (int)img->d_w, (int)img->d_h, f, planes, strides);
      }
    }
    av_packet_free(&pkt);
  }
  v->vdec_done = 1;
  return NULL;
}

// ---------- the reader ----------
// Reads the file, decodes its sound, and hands the pictures' packets to their decoder; as far ahead as
// there's room for, paused or not (a download goes on filling it meanwhile).
static void *sw_read_main(void *arg) {
  sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0 << 1); // (off the drawing thread's core)
  // (it only reads and decodes the sound: ahead of the app's other workers, and of the pictures decoded
  //  in software, so a busy moment elsewhere doesn't run the sound and the pictures dry)
  sceKernelChangeThreadPriority(sceKernelGetThreadId(), 0x10000100 - 8);
  LvVideo *v = arg;
  AVPacket *pkt = av_packet_alloc();
  AVFrame *af = av_frame_alloc();
  int16_t *pcm = malloc(48000 * 2 * sizeof(int16_t));
  int first = 1, tight = 1, bad = 0;
  int64_t end = 0; // (how far this round's pictures go, ms from its start; 0 none yet)
  while (v->run && pkt && af && pcm) {
    if (v->seek_to >= 0 && !first) { if (sw_seek_now(v)) { tight = 1; end = 0; } continue; }
    int r = av_read_frame(v->fmt, pkt);
    int mine = r >= 0 && (pkt->stream_index == v->vs || (pkt->stream_index == v->as && v->actx));
    if (first && (r < 0 || mine)) {
      // (a file that doesn't start at 0, cut out of a longer one: its first time is 0 here)
      int64_t t = r < 0 ? AV_NOPTS_VALUE : pkt_time(pkt, AV_NOPTS_VALUE);
      if (t != AV_NOPTS_VALUE) t = av_rescale_q(t, v->fmt->streams[pkt->stream_index]->time_base, MS);
      if (t != AV_NOPTS_VALUE && t > 500) v->t0 = t;
      first = 0;
    }
    if (v->seek_to >= 0) { if (r >= 0) av_packet_unref(pkt); continue; } // (what was read, cut short for it perhaps, is from before)
    if (r < 0) {
      if (r != AVERROR_EOF && !v->io->eof_reached && ++bad < 20) continue; // (a damaged part: there may be more after it)
      bad = 0;
      pthread_mutex_lock(&v->mx);
      if (v->as >= 0 && v->speed == 100 && !v->mute && end && v->ring_end / 48 - v->loop_at > end) end = v->ring_end / 48 - v->loop_at; // (its sound's longer)
      pthread_mutex_unlock(&v->mx);
      if (end && !v->duration) v->duration = (uint64_t)end;
      if (v->loop && end > 200) {
        // (looping: from the start again at once, while its end still plays, the times going on from
        //  there. Sought back once it had all played, it stood still for a moment every round)
        if (av_seek_frame(v->fmt, -1, v->t0 * 1000, AVSEEK_FLAG_BACKWARD) >= 0) {
          if (v->actx) avcodec_flush_buffers(v->actx);
          pthread_mutex_lock(&v->mx);
          if (!v->loop_len) v->loop_len = end;
          v->loop_at += v->loop_len;
          pthread_mutex_unlock(&v->mx);
          tight = 1; end = 0;
          continue;
        }
        v->loop = 0; // (it can't: ended, and the screen opens it again)
      }
      pthread_mutex_lock(&v->mx);
      if (v->vctx && v->seek_to < 0 && v->vq_n < VQ_N) { // (the decoder's last pictures: an empty packet, of no stream)
        AVPacket *c = av_packet_alloc();
        if (c) { c->stream_index = -1; v->vq[(v->vq_r + v->vq_n) % VQ_N] = c; v->vq_n++; }
      }
      v->eof = 1;
      pthread_cond_broadcast(&v->vcv);
      while (v->run && v->seek_to < 0) pthread_cond_wait(&v->cv, &v->mx); // (at the end: until a seek)
      pthread_mutex_unlock(&v->mx);
      continue;
    }
    bad = 0;
    if (!mine) { av_packet_unref(pkt); continue; }
    if (pkt->stream_index == v->as) {
      if (v->speed == 100) sw_sound(v, pkt, af, pcm, &tight);
      av_packet_unref(pkt);
      continue;
    }
    // (its times on the player's own scale: ms, the file's own start taken off, the rounds before added)
    AVRational tb = v->fmt->streams[v->vs]->time_base;
    int64_t add = v->loop_at - v->t0, len = av_rescale_q(pkt->duration, tb, MS);
    if (pkt->pts != AV_NOPTS_VALUE) pkt->pts = av_rescale_q(pkt->pts, tb, MS) + add;
    if (pkt->dts != AV_NOPTS_VALUE) pkt->dts = av_rescale_q(pkt->dts, tb, MS) + add;
    int64_t to = pkt_time(pkt, v->loop_at + end) - v->loop_at + (len > 0 && len < 1000 ? len : 33);
    if (to > end) end = to;
    // (read on while there's room, so the sound behind it keeps coming. Moved there, not copied: one
    //  allocation and reference less per picture)
    AVPacket *c = av_packet_alloc();
    if (!c) { av_packet_unref(pkt); continue; }
    av_packet_move_ref(c, pkt);
    pthread_mutex_lock(&v->mx);
    while (vq_full(v) && v->run && v->seek_to < 0) pthread_cond_wait(&v->vcv, &v->mx);
    if (v->run && v->seek_to < 0) { v->vq[(v->vq_r + v->vq_n) % VQ_N] = c; v->vq_n++; v->vq_bytes += (size_t)c->size; c = NULL; pthread_cond_broadcast(&v->vcv); }
    pthread_mutex_unlock(&v->mx);
    if (c) av_packet_free(&c);
  }
  av_packet_free(&pkt);
  av_frame_free(&af);
  free(pcm);
  v->dec_done = 1;
  return NULL;
}

static int sw_open(LvVideo *v) {
  if (v->grow) { v->gfd = sceIoOpen(v->path, SCE_O_RDONLY, 0); if (v->gfd < 0) return -1; } // (still downloading: read as it comes)
  else if (lv_open_direct(&v->lf, v->path, v->has_key ? v->key : NULL) != 0) return -1; // (FFmpeg reads 32-64 KB at a time, buffered itself)
  if (pthread_mutex_init(&v->mx, NULL) != 0) return -1;
  if (pthread_cond_init(&v->cv, NULL) != 0) { pthread_mutex_destroy(&v->mx); return -1; }
  if (pthread_cond_init(&v->vcv, NULL) != 0) { pthread_cond_destroy(&v->cv); pthread_mutex_destroy(&v->mx); return -1; }
  v->sync_ok = 1;
  v->vs = v->as = -1;
  v->seek_to = -1;
  v->pic_front = v->pic_prev = v->pic_prev2 = -1; // (none shown yet)
  uint8_t *iobuf = av_malloc(64 * 1024);
  v->io = iobuf ? avio_alloc_context(iobuf, 64 * 1024, 0, v, io_read, NULL, io_seek) : NULL;
  v->fmt = avformat_alloc_context();
  if (!v->io || !v->fmt) { if (!v->io) av_free(iobuf); return -1; }
  v->fmt->pb = v->io;
  LOG("sw: opening %s (%llu bytes)\n", v->path, (unsigned long long)v->lf.len);
  if (avformat_open_input(&v->fmt, NULL, NULL, NULL) < 0) { LOG("sw: open_input failed\n"); v->fmt = NULL; return -1; }
  LOG("sw: open_input ok\n");
  // (no avformat_find_stream_info: WebM/MKV headers already give the codecs, sizes and duration, and
  // probing would decode frames with decoders this FFmpeg doesn't have)
  LOG("sw: %u streams\n", v->fmt->nb_streams);
  if (v->fmt->duration > 0) v->duration = (uint64_t)(v->fmt->duration / 1000);
  for (unsigned k = 0; k < v->fmt->nb_streams; k++) {
    AVCodecParameters *cp = v->fmt->streams[k]->codecpar;
    if (cp->codec_type == AVMEDIA_TYPE_VIDEO && v->vs < 0 && (cp->codec_id == AV_CODEC_ID_VP9 || cp->codec_id == AV_CODEC_ID_VP8)) {
      vpx_codec_dec_cfg_t cfg = {.threads = 1, .w = (unsigned)cp->width, .h = (unsigned)cp->height};
      vpx_codec_iface_t *ifc = cp->codec_id == AV_CODEC_ID_VP9 ? vpx_codec_vp9_dx() : vpx_codec_vp8_dx();
      if (vpx_codec_dec_init(&v->vpx, ifc, &cfg, 0) == VPX_CODEC_OK) {
        v->vpx_ok = 1;
        v->vp9 = cp->codec_id == AV_CODEC_ID_VP9;
        v->vs = (int)k;
        v->w = cp->width;
        v->h = cp->height;
      }
    } else if (cp->codec_type == AVMEDIA_TYPE_VIDEO && v->vs < 0 && cp->codec_id == AV_CODEC_ID_H264) {
      // (H.264: the Vita's own hardware)
      if (avc_open(v, cp) == 0) { v->vs = (int)k; v->w = cp->width; v->h = cp->height; }
      else LOG("sw: H.264 %dx%d: not in hardware\n", cp->width, cp->height);
    } else if (cp->codec_type == AVMEDIA_TYPE_VIDEO && v->vs < 0 && avcodec_find_decoder(cp->codec_id)) {
      // (MPEG-4 Part 2, H.263 and the like: FFmpeg's own decoder)
      const AVCodec *c = avcodec_find_decoder(cp->codec_id);
      v->vctx = avcodec_alloc_context3(c);
      if (v->vctx && avcodec_parameters_to_context(v->vctx, cp) >= 0 && avcodec_open2(v->vctx, c, NULL) >= 0 && (v->vframe = av_frame_alloc())) { v->vs = (int)k; v->w = cp->width; v->h = cp->height; }
      else if (v->vctx) avcodec_free_context(&v->vctx);
    } else if (cp->codec_type == AVMEDIA_TYPE_AUDIO && v->as < 0) {
      const AVCodec *c = avcodec_find_decoder(cp->codec_id);
      if (!c) continue;
      v->actx = avcodec_alloc_context3(c);
      if (!v->actx) continue;
      v->actx->pkt_timebase = v->fmt->streams[k]->time_base; // (the samples it leaves out at the start: their time taken off with them)
      if (avcodec_parameters_to_context(v->actx, cp) < 0 || avcodec_open2(v->actx, c, NULL) < 0 || snd_setup(v, &v->actx->ch_layout, v->actx->sample_fmt, v->actx->sample_rate) != 0) {
        avcodec_free_context(&v->actx);
        continue;
      }
      v->actx_rate = v->actx->sample_rate; v->actx_fmt = v->actx->sample_fmt; v->actx_ch = v->actx->ch_layout.nb_channels;
      v->as = (int)k;
    }
  }
  // (an MP4 says its length on its streams, not the file's, until probed: taken from the picture's)
  if (!v->duration && v->vs >= 0) {
    AVStream *st = v->fmt->streams[v->vs];
    if (st->duration > 0 && st->time_base.den) v->duration = (uint64_t)(st->duration * 1000 * st->time_base.num / st->time_base.den);
  }
  LOG("sw: video %d audio %d %dx%d\n", v->vs, v->as, v->w, v->h);
  if (v->vs < 0) return -1; // (no picture we can decode: H.264 the hardware turned down, AV1, ...)
  if (v->grow) grow_places(v);
  if (!v->avc) pics_soft(v);
  // (four seconds of sound ahead: an MP4 keeps its sound and picture in chunks of a second or so, and
  //  with one second the reading stopped on a full sound buffer while the pictures after it waited.
  //  A whole number of sound blocks, 188 (4.01 s), so a block is mostly one piece of the ring: one copy)
  v->ring_cap = 188 * GRAIN;
  v->ring = malloc((size_t)v->ring_cap * 2 * sizeof(int16_t));
  if (!v->ring) return -1;
  // (its sound's times: off by up to a tenth of a second they're let be, a player's rounding or a slow
  //  drift. An old AVI's are worked out from bytes and wander: a second there)
  v->snd_slack = !strcmp(v->fmt->iformat->name, "avi") ? 48000 : 4800;
  v->wall_start = now_us();
  v->opened_us = v->wall_start;
  v->run = 1;
  // (it starts held: its first picture decoded and some sound in before the clock goes, more of it for
  //  a download still coming)
  sw_hold_begin(v, v->grow && !v->grow->done && !v->grow->failed ? HOLD_NET : HOLD_START);
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setstacksize(&at, 512 * 1024);
  v->vdec_started = pthread_create(&v->vdec_thread, &at, v->avc ? avc_decode_main : soft_decode_main, v) == 0;
  v->dec_started = v->vdec_started && pthread_create(&v->dec_thread, &at, sw_read_main, v) == 0;
  v->snd_started = v->dec_started && pthread_create(&v->snd_thread, &at, sw_sound_main, v) == 0;
  pthread_attr_destroy(&at);
  return v->snd_started ? 0 : -1; // (all three, or none of it works: the sound's is the clock, and ends the hold)
}

// Waits up to `ms` for a thread to say it's done.
static int wait_flag(volatile int *flag, int ms) {
  for (int t = 0; t < ms && !*flag; t += 5) sceKernelDelayThread(5000);
  return *flag;
}

// 1 when everything was let go; 0 when a thread didn't stop in time (the sound output can block):
// then nothing it might still touch is freed, and the caller keeps the rest too.
static int sw_close(LvVideo *v) {
  v->run = 0;
  if (v->sync_ok) { pthread_mutex_lock(&v->mx); pthread_cond_broadcast(&v->cv); pthread_cond_broadcast(&v->vcv); pthread_mutex_unlock(&v->mx); }
  int vdec_ok = !v->vdec_started || wait_flag(&v->vdec_done, 1500);
  int dec_ok = !v->dec_started || wait_flag(&v->dec_done, 1500);
  int snd_ok = !v->snd_started || wait_flag(&v->snd_done, 500);
  if (v->vdec_started) { if (vdec_ok) pthread_join(v->vdec_thread, NULL); else pthread_detach(v->vdec_thread); }
  if (v->dec_started) { if (dec_ok) pthread_join(v->dec_thread, NULL); else pthread_detach(v->dec_thread); }
  if (v->snd_started) { if (snd_ok) pthread_join(v->snd_thread, NULL); else pthread_detach(v->snd_thread); }
  LOG("sw_close pictures %d reader %d sound %d\n", vdec_ok, dec_ok, snd_ok);
  if (!dec_ok || !snd_ok || !vdec_ok) return 0;
  vq_drop(v, v->vq_n);
  if (v->vpx_ok) vpx_codec_destroy(&v->vpx);
  avc_close(v);
  if (v->vctx) avcodec_free_context(&v->vctx);
  if (v->vframe) av_frame_free(&v->vframe);
  if (v->actx) avcodec_free_context(&v->actx);
  if (v->swr) swr_free(&v->swr);
  if (v->sws) sws_freeContext(v->sws);
  if (v->fmt) avformat_close_input(&v->fmt);
  if (v->io) { av_freep(&v->io->buffer); avio_context_free(&v->io); }
  lv_close(&v->lf);
  if (v->grow && v->gfd >= 0) { sceIoClose(v->gfd); v->gfd = -1; }
  free(v->ring);
  pics_free(v);
  // (kept, one lock and two conditions stayed behind with every video played: the system has only so many)
  if (v->sync_ok) { pthread_cond_destroy(&v->vcv); pthread_cond_destroy(&v->cv); pthread_mutex_destroy(&v->mx); v->sync_ok = 0; }
  return 1;
}

// The picture for the screen being drawn: the one whose time has come, or the one before still. As it
// was decoded, in its frame: nothing copied, and no wait for the GPU, which may still be drawing the
// two before (they're left alone until it's done).
static vita2d_texture *sw_frame(LvVideo *v) {
  if (v->npic < 4 && v->pic_fail < 120) {
    // (video memory was short when it opened: the few it needs made here, in main memory if need be)
    vita2d_texture *t = tex_new(864, 480);
    if (t) { pthread_mutex_lock(&v->mx); v->pic_tex[v->npic++] = t; pthread_cond_broadcast(&v->vcv); pthread_mutex_unlock(&v->mx); }
    else if (++v->pic_fail == 120 && !v->npic) v->failed = 1;
  }
  pthread_mutex_lock(&v->mx);
  // (the time: the screen's own beat, the last blank plus one screen (when this one shows), so the clock
  //  moves on by exactly a screen each time; when drawing got here varied by milliseconds.
  //  Taken as it is while it stands still: paused, held, a seek, the sound late. Not whenever the reader
  //  waited on a download, as before: it reads ahead, so it waits there most of the time with seconds
  //  still to play, and every video playing as it downloaded juddered)
  int64_t t = now_us(), vs = lv_video_vsync_us, on = vs && t - vs < 40000 ? vs + 16683 : t;
  lv_pace_clock(&v->pace, (double)sw_clock_us(v, on) / 1000.0, on, v->speed, v->paused || v->hold || v->seek_to >= 0 || v->dry);
  // (paused too: its clock stands, so only what a seek or a slow decoder still owes comes up)
  int64_t ms[PIC_N];
  for (int k = 0; k < v->pic_qn; k++) ms[k] = v->pic_ms[v->pic_q[k]];
  int pick = lv_pace_pick(&v->pace, ms, v->pic_qn, v->speed);
  if (pick < 0 && v->pic_qn && (v->pic_front < 0 || v->pos_stale == 2)) { pick = 0; v->pace.waiting = 0; } // (the first picture, and the first from a seek: at once)
  if (pick >= 0) {
    int s = v->pic_q[pick];
    v->pic_qn -= pick + 1;
    memmove(v->pic_q, v->pic_q + pick + 1, (size_t)v->pic_qn * sizeof *v->pic_q);
    v->pic_prev2 = v->pic_prev; v->pic_prev = v->pic_front; v->pic_front = s;
    v->pos_ms = v->loop_len > 0 ? v->pic_ms[s] % v->loop_len : v->pic_ms[s];
    if (v->pos_stale) v->pos_stale = v->pic_ms[s] < v->seek_target - 40;
    v->pix_w = v->pic_w[s]; v->pix_h = v->pic_h[s];
    if (v->pos_ms > 0) v->moved = 1;
    v->rgb = &v->pic_view[s];
    v->has_frame = 1;
    pthread_cond_broadcast(&v->vcv); // (a frame free again: the decoder goes on)
  }
  if (v->eof && !v->loop && v->seek_to < 0 && !v->vq_n && !v->pic_qn && !v->vbusy && !(v->ring_n && by_sound(v))) v->ended = 1;
  pthread_mutex_unlock(&v->mx);
  return v->has_frame ? v->rgb : NULL;
}

// ======================= the API =======================
volatile int64_t lv_video_vsync_us;
int lv_video_buffering(const LvVideo *v) { return v && v->sw && v->buffering; }
int lv_video_buffers_itself(const LvVideo *v) { return v && v->sw; }
int lv_video_seeking(const LvVideo *v) { return v && v->sw && (v->seek_to >= 0 || v->pos_stale); }

int lv_video_sys_only; // (Settings › Video player: the system player for MP4s)
static LvVideo *video_new(const char *path, const uint8_t *key, int loop, LvGrow *g, int sw) {
  static unsigned ids;
  LvVideo *v = calloc(1, sizeof *v);
  if (!v) return NULL;
  v->id = __sync_add_and_fetch(&ids, 1);
  snprintf(v->path, sizeof v->path, "%s", path);
  if (key) { memcpy(v->key, key, 32); v->has_key = 1; }
  v->loop = loop;
  v->grow = g;
  if (g) __sync_add_and_fetch(&g->held, 1);
  v->gfd = -1;
  v->volume = SCE_AUDIO_VOLUME_0DB;
  v->speed = 100;
  v->add_thread = v->audio_thread = -1;
  v->run = 1;
  v->seek_to = -1;
  v->sw = sw;
  if ((sw ? sw_open(v) : av_open(v)) == 0) return v;
  LOG("video: %s didn't open in %s\n", path, sw ? "our own player" : "the system player");
  lv_video_close(v);
  return NULL;
}
static int is_mp4(const char *path) { return ext(path, "mp4") || ext(path, "m4v") || ext(path, "mov"); }
// MP4/M4V/MOV: our own player first, when it has FFmpeg's MP4 reader (the app's own build:
// tools/build-ffmpeg.sh), frame by frame on our clock, as VitaMediaDeck plays them; the system player
// only when that can't open it (no FFmpeg of ours, or a picture it can't decode)
static int mp4_ours(void) {
#ifdef LV_FF_MOV
  return !lv_video_sys_only;
#else
  return 0;
#endif
}
static LvVideo *video_open2(const char *path, const uint8_t *key, int loop, LvGrow *g, int ours) {
  int mp4 = is_mp4(path), own = ext(path, "webm") || ext(path, "mkv") || ext(path, "avi");
  LvVideo *v = own || (mp4 && ours) ? video_new(path, key, loop, g, 1) : NULL;
  return v || own || (g && g->stop) ? v : video_new(path, key, loop, g, 0);
}
LvVideo *lv_video_open(const char *path, const uint8_t *key, int loop) { return video_open2(path, key, loop, NULL, mp4_ours()); }
LvVideo *lv_video_open_growing(const char *path, LvGrow *g, int loop, int sys) { return video_open2(path, NULL, loop, g, !sys && mp4_ours()); }
LvVideo *lv_video_open_sys(const char *path, const uint8_t *key, int loop) { return video_open2(path, key, loop, NULL, 0); }

unsigned lv_video_id(const LvVideo *v) { return v ? v->id : 0; }
vita2d_texture *lv_video_frame(LvVideo *v) {
  if (!v) return NULL;
  return v->sw ? sw_frame(v) : av_frame(v);
}
int lv_video_width(const LvVideo *v) { return v ? (v->sw && v->rgb ? v->pix_w : v->w) : 0; }
int lv_video_height(const LvVideo *v) { return v ? (v->sw && v->rgb ? v->pix_h : v->h) : 0; }
int lv_video_failed(const LvVideo *v) {
  if (!v) return 0;
  if (v->failed) return 1;
  // (FFmpeg's way, ten seconds open, not paused, and not one picture yet: not playing. A picture
  //  shown that hasn't moved yet is a slow start, not a failure: handing it to the system player
  //  then lost a video that was about to play)
  if (v->grow && !v->grow->done) return 0; // (still downloading: waiting on it isn't failing)
  return v->sw && v->avc && !v->paused && !v->moved && !v->has_frame && v->opened_us && now_us() - v->opened_us > 10000000;
}
uint64_t lv_video_pos(const LvVideo *v) {
  if (!v) return 0;
  if (v->sw) {
    // (where a seek goes, from when it's asked until a picture from there is shown: the picture's time
    //  until then was still the old place's, and whatever seeks by the position (the A-B loop, the
    //  preview's loop, the Browser's checks) took the seek as not done and went back, again and again)
    LvVideo *w = (LvVideo *)v;
    pthread_mutex_lock(&w->mx);
    int64_t p = w->seek_to >= 0 ? w->seek_to : w->pos_stale ? w->seek_target : w->pos_ms;
    pthread_mutex_unlock(&w->mx);
    return (uint64_t)(p > 0 ? p : 0);
  }
  return v->ready ? sceAvPlayerCurrentTime(v->h_av) : 0;
}
int64_t lv_video_shown(const LvVideo *v) {
  if (!v || !v->has_frame) return -1;
  return v->sw ? v->pos_ms : v->ready ? (int64_t)sceAvPlayerCurrentTime(v->h_av) : -1;
}
uint64_t lv_video_duration(const LvVideo *v) { return v ? v->duration : 0; }
uint64_t lv_video_here(const LvVideo *v) {
  if (!v) return 0;
  if (!v->grow || v->grow->done || !v->duration) return v->duration;
  int64_t ms = grow_time(v, v->grow->have);
  return ms < (int64_t)v->duration ? (uint64_t)(ms > 0 ? ms : 0) : v->duration;
}
int lv_video_ended(const LvVideo *v) {
  if (!v) return 0;
  if (v->sw) return v->ended;
  return v->ready && v->has_frame && !sceAvPlayerIsActive(v->h_av);
}
int lv_video_paused(const LvVideo *v) { return v && v->paused; }
void lv_video_pause(LvVideo *v, int on) {
  if (!v || on == v->paused) return;
  if (v->sw) {
    // (the wall clock stopped where it is, and on from there after, here and at once: the reader did it
    //  when it next came round, the clock running on till then. A hold has it stopped already)
    pthread_mutex_lock(&v->mx);
    if (!v->hold) {
      if (!on) v->wall_start = v->played_at = now_us();
      else if (!by_sound(v)) v->clock_base_ms = sw_clock(v);
    }
    v->paused = on;
    pthread_mutex_unlock(&v->mx);
    return;
  }
  v->paused = on;
  if (v->ready) { if (on) sceAvPlayerPause(v->h_av); else sceAvPlayerResume(v->h_av); }
}
// (under v->mx: the reader woken wherever it waits: on room for sound, or for pictures (a full queue
//  there didn't hear of the seek until the decoder took one))
static void sw_ask(LvVideo *v, int64_t ms, int fast) {
  v->seek_to = ms;
  v->seek_fast = fast;
  v->ask_at = now_us();
  v->seek_ver++;
  if (v->grow) { __sync_synchronize(); v->grow->hurry = 1; }
  v->ended = 0;
  pthread_cond_broadcast(&v->cv);
  pthread_cond_broadcast(&v->vcv);
}
static int64_t seek_in(const LvVideo *v, int64_t ms) {
  if (v->duration && ms > (int64_t)v->duration - 500) ms = (int64_t)v->duration - 500;
  return ms < 0 ? 0 : ms;
}
void lv_video_seek(LvVideo *v, int64_t ms) {
  if (!v) return;
  ms = seek_in(v, ms);
  if (v->sw) {
    pthread_mutex_lock(&v->mx);
    int64_t off = ms - v->seek_target;
    if (v->hold == HOLD_SCRUB && v->seek_to < 0 && off < 20 && off > -20) { // (the bar let go of where it was last: it's on its way there)
      v->hold = v->grow && !v->grow->done && !v->grow->failed ? HOLD_NET : HOLD_START;
      v->hold_since = v->hold_moved = now_us();
    } else sw_ask(v, ms, 0);
    pthread_mutex_unlock(&v->mx);
  }
  else if (v->ready && v->av_shown) sceAvPlayerJumpToTime(v->h_av, (uint64_t)ms);
  else v->seek_to = ms; // (asked before the system player shows anything: done once its first picture is here)
}
// (one at a time: the next is asked for once a picture of the last is up, or it's taking too long.
//  Asked for faster than they could be shown, each cut the one before short, and dragging showed
//  nothing at all)
int lv_video_scrub(LvVideo *v, int64_t ms) {
  if (!v || !v->sw) return 0;
  ms = seek_in(v, ms);
  int64_t t = now_us();
  pthread_mutex_lock(&v->mx);
  if (ms != v->scrub_ms || t - v->scrub_at > 500000) { v->scrub_ms = ms; v->rest_at = t; }
  // (a step of 150 ms or more; at rest, the last bit too)
  int64_t off = ms - v->seek_target, step = t - v->rest_at > 200000 ? 20 : 150;
  if (((v->seek_to < 0 && v->pos_stale < 2) || t - v->ask_at > 1000000) && (off >= step || off <= -step || v->hold != HOLD_SCRUB)) sw_ask(v, ms, 1);
  v->scrub_at = t;
  pthread_mutex_unlock(&v->mx);
  return 1;
}
void lv_video_set_volume(LvVideo *v, int vol) { if (v) v->volume = vol; }
int lv_video_speed(const LvVideo *v) { return v ? v->speed : 100; }
void lv_video_set_speed(LvVideo *v, int pct) {
  if (!v || pct == v->speed || (pct != 100 && pct != 200 && pct != 400)) return;
  if (!v->sw) {
    if (v->ready) sceAvPlayerSetTrickSpeed(v->h_av, pct);
    v->speed = pct;
    return;
  }
  // the clock goes on from where it is, now at the new pace (on the wall clock while it's fast: the
  // sound stops, as the system player's does)
  pthread_mutex_lock(&v->mx);
  int64_t t = sw_clock(v);
  v->ring_n = 0;
  v->ring_r = 0;
  v->played = 0;
  v->played_at = 0;
  v->mute = v->dry = 0;
  v->clock_gen++; // (a block of sound out meanwhile isn't counted on the new clock)
  v->clock_base_ms = t;
  v->wall_start = now_us();
  v->speed = pct;
  // (back to normal speed: sought to where the picture is. While it was fast the reader ran ahead for
  //  the pictures (up to twenty seconds), and the sound read from there on played that far ahead of
  //  the picture)
  if (pct == 100 && v->as >= 0 && v->seek_to < 0) sw_ask(v, v->pos_stale ? v->seek_target : v->pos_ms > 0 ? v->pos_ms : 0, 0);
  pthread_cond_broadcast(&v->cv);
  pthread_cond_broadcast(&v->vcv);
  pthread_mutex_unlock(&v->mx);
}

void lv_video_close(LvVideo *v) {
  if (!v) return;
  LvGrow *g = v->grow;
  v->run = 0;
  if (g) { __sync_synchronize(); g->hurry = 1; }
  if (v->sw) {
    if (!sw_close(v)) return; // (a thread still has it: kept, a small leak rather than a crash)
  } else {
    int ok = 1;
    if (v->audio_thread >= 0) ok &= wait_flag(&v->snd_done, 500);
    if (v->add_thread >= 0) ok &= wait_flag(&v->dec_done, 2000);
    if (v->h_av != 0) { sceAvPlayerStop(v->h_av); sceAvPlayerClose(v->h_av); } // (an address: negative as an int)
    if (!ok) return;
    lv_close(&v->lf);
  }
  free(v);
  if (g) __sync_sub_and_fetch(&g->held, 1);
}
// (the system player hands back a frame that's reused as soon as the next is taken: the GPU done first.
//  Our own keeps the three last shown until it is (sw_frame). No wait, which held every frame of the
//  whole app up)
int lv_video_needs_gpu_sync(const LvVideo *v) { return v != NULL && !v->sw; }
